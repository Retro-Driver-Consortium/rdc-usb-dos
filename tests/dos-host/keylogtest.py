"""Exercise keyboard evidence and the guest rigs' exit status without a guest."""

from contextlib import redirect_stdout
from io import BytesIO, StringIO
from pathlib import Path
import struct
import tempfile
import sys
from types import ModuleType, SimpleNamespace
from unittest.mock import mock_open, patch

# Disk access is outside this test. The build host may have no guest disk library.
try:
    import pyfatfs.PyFatFS
except ModuleNotFoundError as exc:
    if exc.name != "pyfatfs":
        raise
    sys.modules["pyfatfs"] = ModuleType("pyfatfs")
    disk = ModuleType("pyfatfs.PyFatFS")
    def disk_access(*args, **kwargs):
        raise AssertionError("disk access in the host test")

    disk.PyFatFS = disk_access
    sys.modules[disk.__name__] = disk

import apmrun
import cdrun
import hostrun
import irqbase
import optrun
import readrun
import rstrun


REASON = "keyboard check not run: the image no longer logs key events; read a typed key from the screen"
OLD_LOG = "dos: hid: key 19 down\ndos: hid: key 19 up\n" * 10
CLI = ["rig", "--base", "base.img", "--system", "fd14", "--driver", "driver", "--run", "run"]


def check_failed(result, label, output):
    assert result["checks"][label] is False, label
    assert result["failed_to_run"][label] == REASON, label
    assert "FAILED TO RUN: " + label + " - " + REASON in output, output


def pcap_record(usecs, report, *, kind=b"C\x01\x81", setup=b"", status=0, orig=None, urb=0):
    header = bytearray(64)
    struct.pack_into("<Q", header, 0, urb)
    header[8:11] = kind
    struct.pack_into("<i", header, 28, status)
    struct.pack_into("<II", header, 32, len(report), len(report) + len(header))
    header[40:40 + len(setup)] = setup
    size = len(header) + len(report)
    return struct.pack("<IIII", 0, usecs, size, orig or size) + header + report


def pcap(records):
    return struct.pack("<IHHIIII", 0xA1B2C3D4, 2, 4, 0, 0, 4160, 220) + b"".join(records)


def boot_report(*keys, mods=0):
    return bytes([mods, 0, *keys, *([0] * (6 - len(keys)))])


def key_strokes(usages):
    return [report for usage in usages for report in (boot_report(usage), boot_report())]


def check_host():
    before = ["C:\\>"]
    rows = ["C:\\>ver", "DOS version", "C:\\>"]
    v, e, r, enter = 0x19, 0x08, 0x15, 0x28
    cases = [
        ("all", (v, e, r, enter), True, False),
        ("missing", (v, r, enter), False, False),
        ("extra", (v, e, r, e, enter), False, False),
        ("order", (e, v, r, enter), False, False),
        ("screen-only", (), False, False),
        ("no-file", None, False, True),
        ("bad-file", None, False, True),
    ]
    with tempfile.TemporaryDirectory() as work:
        for name, usages, good, unavailable in cases:
            path = Path(work) / (name + ".pcap")
            if usages is not None:
                reports = key_strokes(usages)
                # Other rig input before and after this label must not count.
                packets = [pcap_record(i, data) for i, data in enumerate(reports, 21)]
                packets = [pcap_record(19, boot_report(v)), pcap_record(20, boot_report())] + packets
                packets += [pcap_record(45, boot_report(e)), pcap_record(46, boot_report())]
                path.write_bytes(pcap(packets))
            elif name == "bad-file":
                path.write_bytes(b"bad pcap")
            run = hostrun.Run.__new__(hostrun.Run)
            run.a = SimpleNamespace(winusb=False)
            run.result = {"checks": {}}
            run.q = SimpleNamespace(keys=lambda *args, **kwargs: None, reset_at=None)
            run.dir = work
            run.keyboard_pcap = path
            run.keyboard_checks = []
            run.shot = lambda label: rows
            run.log_e9 = lambda: OLD_LOG

            def go():
                run.typed("VER", ["version"], "version")
                run.check_keyboard()

            run.go = go
            with patch.object(sys, "argv", CLI + ["--mem", "raw"]), patch.object(hostrun, "Run", return_value=run), \
                    patch.object(hostrun, "screen_text", side_effect=[before, rows]), \
                    patch.object(hostrun.time, "time_ns", side_effect=[21000, 45000]), \
                    patch.object(run, "wait_key_release"), \
                    patch.object(hostrun.time, "sleep"), redirect_stdout(StringIO()) as output:
                status = hostrun.main()
            label = "version: every key event from the USB keyboard"
            assert run.result["checks"]["version: on the screen"], "capture-screen"
            assert run.result["checks"][label] is good, "capture-" + name
            assert status == int(not good), "capture-exit: " + name
            assert (label in run.result.get("failed_to_run", {})) == unavailable, "capture-unavailable: " + name
            if unavailable:
                assert "FAILED TO RUN: " + label + " - USB keyboard capture:" in output.getvalue(), "capture-reason"


def check_late_release():
    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / "keyboard.pcap"
        run = hostrun.Run.__new__(hostrun.Run)
        run.q = SimpleNamespace(keys=lambda *args, **kwargs: None, reset_at=None)
        run.keyboard_pcap = path
        for release, good in ((400000, True), (None, False)):
            clock = 0
            run.result = {"checks": {}}
            run.keyboard_checks = []
            records = [pcap_record(1, boot_report(0x28))]
            path.write_bytes(pcap(records))

            def sleep(delay):
                nonlocal clock
                clock += round(delay * 1000000)
                if release is not None and clock >= release:
                    path.write_bytes(pcap(records + [pcap_record(release, boot_report())]))

            with patch.object(hostrun.time, "time_ns", side_effect=lambda: (clock + 1) * 1000), \
                    patch.object(hostrun.time, "monotonic", side_effect=lambda: clock / 1000000), \
                    patch.object(hostrun.time, "sleep", side_effect=sleep):
                with run.keyboard_input("return") as keyboard:
                    keyboard.keys("ret")
                run.check_keyboard()
            assert run.result["checks"]["return"] is good, "capture-late-release"
            assert (clock < 500000 if good else 2000000 <= clock <= 2050000), "capture-release-bound"


def check_restart_chord():
    make = boot_report(0x4C, mods=5)
    release = boot_report()
    cases = [
        ("make-only", [(20, make)], True, True),
        ("released", [(20, make), (25, release)], True, True),
        ("screen-only", [], True, False),
        ("after-reset", [(40, make), (45, release)], True, False),
        ("no-reset", [(20, make), (25, release)], False, False),
    ]
    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / "keyboard.pcap"
        run = hostrun.Run.__new__(hostrun.Run)
        run.keyboard_pcap = path
        run.log_e9 = lambda: hostrun.BANNER4
        run.wait_e9 = lambda token, count, timeout: (token, count) == (hostrun.BANNER4, 2)
        for name, reports, reset, good in cases:
            path.write_bytes(pcap(pcap_record(stamp, report) for stamp, report in reports))
            run.result = {"checks": {}}
            run.keyboard_checks = []
            q = run.q = hostrun.Qmp.__new__(hostrun.Qmp)
            q.reset_at = None
            q.reset_times = []
            q.f = BytesIO((b'{"event":"RESET","timestamp":{"seconds":0,"microseconds":30}}\n' if reset else b'')
                          + b'{"return":{}}\n')
            sent = []
            q.keys = lambda *keys, hold_ms: sent.append(keys)
            q.cmd = lambda name: q._read()
            with patch.object(hostrun.time, "time_ns", side_effect=[10000, 60000]):
                assert run.keyboard_restart()
            assert sent == [("ctrl", "alt", "delete")]
            run.check_keyboard()
            assert run.result["checks"]["Ctrl+Alt+Del: USB make before reset"] is good, "capture-restart-" + name
            if name == "make-only":
                path.write_bytes(pcap([pcap_record(20, make), pcap_record(45, boot_report(0x28)),
                                       pcap_record(50, release)]))
                with patch.object(hostrun.time, "time_ns", side_effect=[40000, 60000]), \
                        patch.object(run, "wait_key_release"):
                    with run.keyboard_input("after reset") as keyboard:
                        keyboard.keys("ret")
                run.check_keyboard()
                assert run.result["checks"]["after reset"], "capture-restart-held-state"


def check_key_reports():
    shift = 2
    ctrl = 1
    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / "keyboard.pcap"
        records = [
            pcap_record(1, boot_report(4), kind=b"S\x01\x81"),
            pcap_record(2, boot_report(4), kind=b"C\x03\x81"),
            pcap_record(3, boot_report(4), kind=b"C\x01\x01"),
            pcap_record(4, boot_report(4), status=-121),
            pcap_record(5, b"", kind=b"C\x02\x00", orig=65),
            pcap_record(6, boot_report(mods=shift)),
            pcap_record(7, boot_report(0x33, mods=shift)),
            pcap_record(8, boot_report(0x33)),
            pcap_record(9, boot_report()),
            pcap_record(10, boot_report(0x15)),
            pcap_record(11, boot_report(0x15)),  # idle report during a hold
            pcap_record(12, boot_report()),
            pcap_record(13, boot_report(0x48, mods=ctrl)),
            pcap_record(14, boot_report()),
        ]
        path.write_bytes(pcap(records))
        events = hostrun.key_reports(path)
        assert events == [
            (6, (0xE1, True, shift)), (7, (0x33, True, shift)),
            (8, (0xE1, False, 0)), (9, (0x33, False, shift)),
            (10, (0x15, True, 0)), (12, (0x15, False, 0)),
            (13, (0xE0, True, ctrl)), (13, (0x48, True, ctrl)),
            (14, (0xE0, False, 0)), (14, (0x48, False, ctrl)),
        ], "capture-reports"
        sent = []
        keys = hostrun.KeyboardInput(SimpleNamespace(keys=lambda *qcodes, hold_ms: sent.append((qcodes, hold_ms))))
        with patch.object(hostrun.time, "sleep"):
            hostrun.type_text(keys, ":")
        keys.keys("r", hold_ms=2000)
        keys.keys("ctrl", "pause")
        assert sent == [(("shift", "semicolon"), None), (("r",), 2000), (("ctrl", "pause"), None)]
        observed = [event for _, event in events]
        assert keys.matches(observed), "capture-chords"
        wrong_mod = [(k, down, 0 if k == 0x48 else mods) for k, down, mods in observed if k != 0xE0]
        assert not keys.matches(wrong_mod), "capture-modifier-mask"
        assert not keys.matches([event for event in observed if event[0] != 0xE1]), "capture-modifier-edge"

        keys = hostrun.KeyboardInput(SimpleNamespace(keys=lambda *args, **kwargs: None))
        keys.keys("shift", "semicolon")
        keys.keys("shift", "dot")
        combined = [boot_report(0x33, mods=shift), boot_report(), boot_report(0x37, mods=shift), boot_report()]
        shared = [boot_report(0x33, mods=shift), boot_report(mods=shift), boot_report(0x37, mods=shift),
                  boot_report(), boot_report(mods=shift), boot_report()]
        for reports, good in ((combined, True), (shared, False)):
            path.write_bytes(pcap(pcap_record(i, report) for i, report in enumerate(reports)))
            events = [event for _, event in hostrun.key_reports(path)]
            assert keys.matches(events) is good, "capture-stroke-modifiers"

        for bad in (boot_report(1), b"\0" * 7):
            path.write_bytes(pcap([pcap_record(1, bad)]))
            try:
                hostrun.key_reports(path)
            except ValueError:
                pass
            else:
                assert False, "capture-unusable-report"


def check_capture_topologies():
    a = SimpleNamespace(hc="uhci", hub=True, usb="tablet", late=True)
    six = hostrun.topology6(a, "run")
    assert six["devices"][-1].endswith(",pcap=" + six["pcaps"][0]), "capture-part6"
    assert six["replug"]["pcap"] == six["pcaps"][1], "capture-replug"
    for a.late in (True, False):
        seven = hostrun.topology7(a, "run")
        assert seven["devices"][0].endswith(",pcap=" + seven["pcaps"][0]), "capture-part7"
        assert len(seven["devices"]) == (1 if a.late else 2)


def check_led_reports():
    with tempfile.TemporaryDirectory() as work:
        paths = [Path(work) / name for name in ("kbd.pcap", "kbd2.pcap")]
        setup = b"\x21\x09\x00\x02\x00\x00\x01\x00"
        expected = [0, 2, 3, 7, 5, 4, 0]
        changed = [0, 2, 3, 7, 4, 5, 0]
        run = hostrun.Run.__new__(hostrun.Run)
        run.disk = "disk"
        run.topo = {"pcaps": paths}
        cases = [(expected, 0, 0, True), (changed, 0, 0, False), (expected[:-1], 0, 0, False),
                 (expected + [0], 0, 0, False), (None, 0, 0, False),
                 (expected, -32, 0, False), (expected, -104, 0, False), (expected, 0, 100, False)]
        for observed, status, wrong_id, good in cases:
            run.result = {"checks": {}, "lock_presses": ["caps_lock", "num_lock", "scroll_lock"] * 2}
            paths[1].write_bytes(pcap([]))
            if observed is None:
                paths[0].unlink()
            else:
                records = []
                for i, value in enumerate(observed):
                    records.append(pcap_record(2 * i, bytes([value]), kind=b"S\x02\x00", setup=setup, urb=i))
                    records.append(pcap_record(2 * i + 1, b"", kind=b"C\x02\x00", urb=i + (wrong_id if i == 2 else 0),
                                               status=status if i == 2 else 0))
                paths[0].write_bytes(pcap(records))
            with patch.object(hostrun, "get_file", return_value=b"LINE1 VIA USB\r\n"):
                run.after_quit6()
            label = "the lights: each lock state reached the keyboard in the order typed"
            reason = "completion" if status else "urb-id" if wrong_id else "order"
            assert run.result["checks"][label] is good, "capture-led-" + reason
            assert (label in run.result.get("failed_to_run", {})) == (observed is None), "capture-led-unavailable"

        # QEMU reuses ID zero for each control transfer on this keyboard.
        # Even a completed control OUT with the same length needs the LED setup.
        get_report = b"\xA1\x01\x00\x01\x00\x00\x08\x00"
        set_idle = b"\x21\x0A\x00\x00\x00\x00\x00\x00"
        other_out = b"\x40\x01\x00\x00\x00\x00\x01\x00"
        for status in (0, -32):
            records = []
            for i, value in enumerate(expected):
                t = 8 * i
                records.extend([
                    pcap_record(t, bytes([value]), kind=b"S\x02\x00", setup=setup),
                    pcap_record(t + 1, b"", kind=b"C\x02\x00", status=status if i == 2 else 0),
                    pcap_record(t + 2, b"", kind=b"S\x02\x80", setup=get_report),
                    pcap_record(t + 3, bytes(8), kind=b"C\x02\x80"),
                    pcap_record(t + 4, b"", kind=b"S\x02\x00", setup=set_idle),
                    pcap_record(t + 5, b"", kind=b"C\x02\x00"),
                    pcap_record(t + 6, bytes([value]), kind=b"S\x02\x00", setup=other_out),
                    pcap_record(t + 7, b"", kind=b"C\x02\x00"),
                ])
            paths[0].write_bytes(pcap(records))
            run.result = {"checks": {}, "lock_presses": ["caps_lock", "num_lock", "scroll_lock"] * 2}
            with patch.object(hostrun, "get_file", return_value=b"LINE1 VIA USB\r\n"):
                run.after_quit6()
            assert run.result["checks"][label] is (status == 0), "capture-led-zero-id"


def echo_screens(marker):
    command = "C:\\>echo " + marker.lower()
    prompt = "C:\\>"
    return [
        ([command], False),
        ([command, marker], False),
        ([marker, command, prompt], False),
        ([command, marker, "", prompt], True),
    ]


def check_unplugged_ps2():
    for rows, completed in echo_screens("PS2.STILL"):
        run = hostrun.Run.__new__(hostrun.Run)
        run.q = None
        run.dir = "run"
        run.result = {"checks": {}}
        run.shot = lambda label: rows
        with patch.object(hostrun, "type_text"), patch.object(hostrun, "screen_text", side_effect=[["C:\\>"], rows]), \
                patch.object(hostrun.time, "time", side_effect=iter(range(4))), patch.object(hostrun.time, "sleep"):
            ok = run.typed("ECHO PS2.STILL", ["PS2.STILL"], "unplugged", usb=None, timeout=2)
        assert ok == completed, rows
        assert run.result["checks"]["unplugged: on the screen"] == completed
        assert "failed_to_run" not in run.result


def check_dir_output():
    command = r"DIR C:\RDCU\RDCUDOS.SYS"
    prompt = "C:\\>"
    listing = "RDCUDOS  SYS"
    old = [listing, prompt]
    old_echo = [prompt + command.lower(), listing, prompt]
    full = ["Directory of C:\\RDCU"] + ["OTHER%d  SYS" % n for n in range(22)]
    cases = [
        ([prompt], [prompt + command.lower()], False),
        (old, [listing, prompt + command.lower()], False),
        ([prompt], [prompt + command.lower(), "File not found", prompt], False),
        (old, [listing, prompt + command.lower(), "File not found", prompt], False),
        ([prompt], [prompt + command.lower(), listing], False),
        ([prompt], [prompt + command.lower(), listing, prompt], True),
        ([prompt], [prompt + command, listing, prompt], False),
        ([prompt], [prompt + command.lower() + " /p", listing, prompt], False),
        ([prompt], [prompt + command.lower(), prompt, listing, prompt], False),
        (old, old, False),
        (old_echo, old_echo[:-1] + ["File not found", prompt], False),
        ([prompt, "", ""], [listing, prompt, ""], False),
        ([prompt], [prompt + r"dir c:\rdcu\other.sys", listing, prompt], False),
        (old_echo, old_echo[:-1] + [prompt + "dir other.sys", listing, prompt], False),
        ([prompt] + [""] * 24, full + [listing, prompt], False),
        ([prompt] + [""] * 24, full + [prompt + command[:-1].lower(), prompt], False),
        (old + [""] * 23, full + [listing, prompt], False),
    ]
    for before, rows, completed in cases:
        for cls in (hostrun.Run, readrun.Guest):
            rig = cls.__new__(cls)
            rig.q = None
            rig.dir = "run"
            rig.result = rig.r = {"checks": {}}
            rig.ck = rig.r["checks"]
            rig.proc = SimpleNamespace(poll=lambda: 0)
            rig.shot = lambda label: rows
            typed = []

            def screen(*args):
                return rows if typed else before

            rig.text = screen
            rig.type = lambda dev, text: typed.append(text)
            with patch.object(hostrun, "type_text", side_effect=rig.type), \
                    patch.object(hostrun, "screen_text", side_effect=screen), \
                    patch.object(hostrun.time, "time", side_effect=iter(range(5))), \
                    patch.object(hostrun.time, "sleep"), redirect_stdout(StringIO()) as output:
                if cls is hostrun.Run:
                    ok = rig.typed(command, ["RDCUDOS"], "directory", usb=None, timeout=2)
                else:
                    ok = rig.cmd(None, command, ["RDCUDOS"], "directory", cls=False, timeout=2)
            assert typed == [command + "\n"]
            assert ok == completed, (cls.__name__, before, rows)
            assert rig.ck["directory: on the screen"] == completed
            if len(rows) == 25 and rows[-2].lower() == listing.lower():
                assert "echo not on screen: lengthen the screen or shorten the output" in output.getvalue()


def check_silent_command():
    root = "C:\\>"
    rdcu = r"C:\RDCU>"
    cd = r"CD \RDCU"
    resident = "CWSDPMI -p"
    cases = [
        (cd, root, rdcu, [root + cd.lower()], False),
        (cd, root, rdcu, [root + cd.lower(), root], False),
        (cd, root, rdcu, [root + cd.lower(), rdcu], True),
        (resident, rdcu, None, [rdcu + resident.lower()], False),
        (resident, rdcu, None, [rdcu + resident.lower(), rdcu], True),
    ]
    for command, before, prompt, rows, completed in cases:
        guest = readrun.Guest.__new__(readrun.Guest)
        guest.r = {"checks": {}, "screens": {}}
        guest.ck = guest.r["checks"]
        guest.type = lambda dev, text: None
        guest.shot = lambda label: rows
        screens = iter(([before], rows))
        guest.text = lambda: next(screens)
        guest.proc = SimpleNamespace(poll=lambda: None)
        with patch.object(readrun.time, "time", side_effect=iter(range(5))), patch.object(readrun.time, "sleep"):
            ok = guest.cmd(None, command, [], command, timeout=2, cls=False, prompt=prompt)
        assert ok == completed, rows
        assert guest.ck[command + ": on the screen"] == completed


def check_reader():
    for mode in ("source", "ps2", "com1", "usb-echo", "wrong-echo", "pending"):
        rows, completed = echo_screens("READING42")[0 if mode == "pending" else -1]
        guest = readrun.Guest.__new__(readrun.Guest)
        guest.r = {"checks": {}, "screens": {}}
        guest.ck = guest.r["checks"]
        guest.ob = {}
        typed = []
        guest.type = lambda dev, text: typed.append((dev, text))
        guest.log = lambda: OLD_LOG
        guest.shot = lambda label: rows
        guest.stop = guest.finish = lambda: None
        guest.proc = SimpleNamespace(poll=lambda: 0)
        guest.text = lambda: (
            rows if typed[-1][1].endswith("\n")
            else ["C:\\>echo " + ("stale42" if mode == "wrong-echo" else "reading42")]
        ) if typed else ["C:\\>"]

        def body(g):
            source = "vga1" if mode != "ps2" and mode != "source" else None
            usb = False if mode == "source" else True if mode in ("usb-echo", "wrong-echo", "pending") else None
            assert g.cmd(source, "ECHO READING42", ["READING42"], "typing", usb=usb, cls=False) == completed

        with patch.object(sys, "argv", CLI + ["--scenario", "log"]), \
                patch.dict(readrun.SCENARIOS, log=(body, None)), \
                patch.object(readrun, "Guest", return_value=guest), redirect_stdout(StringIO()) as output:
            status = readrun.main()
        assert guest.ck["typing: on the screen"] == completed
        assert status == int(mode in ("source", "wrong-echo", "pending")), "readrun exit status for " + mode
        if mode == "source":
            check_failed(guest.r, "typing: no key event from a USB keyboard", output.getvalue())
        else:
            assert "failed_to_run" not in guest.r
        if mode in ("usb-echo", "wrong-echo", "pending"):
            assert guest.ck["typing: typed command echoed at the prompt"] == (mode != "wrong-echo")
            assert typed == [("vga1", "ECHO READING42"), ("vga1", "\n")]
        else:
            assert typed == [(None if mode in ("source", "ps2") else "vga1", "ECHO READING42\n")]


def check_screen_serial_echo():
    notice = "usbnt: dos: hid: a key event arrived from a keyboard"
    long = "usbnt: " + "x" * (80 - len("C:\\>") - 7)
    assert len("C:\\>" + long) == 80
    prompt = "C:\\>"
    command = "echo usb.kbd.log"
    cases = echo_screens("USB.KBD.LOG") + [
        ([prompt + notice, command, "USB.KBD.LOG", prompt], True),
        ([prompt + long, "the rest of it", command, "USB.KBD.LOG", prompt], True),
        ([prompt + long, "", command, "USB.KBD.LOG", prompt], True),
        ([prompt + long, "y" * 80, "the rest of it", command, "USB.KBD.LOG", prompt], True),
        ([prompt + command, "USB.KBD.LOG", prompt, ("usbnt: " + "x" * 80)[:80], "the rest of it"], True),
        ([prompt + "echo " + notice, "usb" + ("usbnt: " + "x" * 80)[:75], ".kbd.log", "USB.KBD.LOG", prompt], True),
        ([prompt + "ec" + notice, command[2:], "USB.KBD.LOG", prompt], True),
        ([prompt + notice, "shell: another line", command, "USB.KBD.LOG", prompt], True),
        ([prompt + command + notice, "USB.KBD.LOG", prompt], True),
        ([prompt + command, "USB.KBD.LOG" + notice, prompt], True),
        ([prompt + command, "USB.KBD" + notice, prompt], False),
        ([prompt + command, "USB.KBD", "another row usbnt: USB.KBD.LOG", prompt], False),
        ([prompt + command, "USB.KBD.LOG", prompt + notice], True),
        ([prompt + command, "USB.KBD.LOG", prompt, notice], True),
        ([prompt + "rem dos: note", prompt + command, "USB.KBD.LOG", prompt], True),
        ([prompt + notice, command + " x", "USB.KBD.LOG", prompt], False),
        ([prompt + notice, "USB.KBD.LOG", prompt], False),
        ([prompt + "dir" + notice, command, "USB.KBD.LOG", prompt], False),
        ([prompt + "another: text", command, "USB.KBD.LOG", prompt], False),
        ([notice, command, "USB.KBD.LOG", prompt], False),
        ([prompt + notice, command], False),
        ([prompt + notice, command, "shell: USB.KBD.LOG", prompt], False),
    ]
    for rows, completed in cases:
        guest = readrun.Guest.__new__(readrun.Guest)
        guest.a = SimpleNamespace(switches="/S /COM1", no_xms=False, hc="xhci")
        guest.dir = "run"
        guest.r = {"checks": {}, "screens": {}}
        guest.ck = guest.r["checks"]
        guest.ob = {}
        guest.prepare = guest.ending = guest.stop = guest.finish = lambda: None
        guest.start = lambda *args, **kwargs: None
        guest.wait_screen = lambda *args: (["usbnt: host controller", "C:\\>"], True)
        guest.log = lambda: readrun.H.BANNER4 + "\nXMS driver version\nself-test passed\nat segment"
        guest.shot = lambda label: rows
        guest.text = lambda: [prompt]
        typed = []
        guest.type = lambda dev, text: typed.append((dev, text))
        serial = (b"usbnt: host controller\ndos: log: /S\ndos: log: /COM1\n"
                  b"dos: setting RdcUsbDebugLevel = 2 (the core's default)\n")
        with patch.object(readrun.time, "sleep"), patch.object(readrun.H, "make_vol"), \
                patch.object(readrun.H, "gen_data"), patch("builtins.open", mock_open(read_data=serial)), \
                patch.object(readrun, "Guest", return_value=guest), redirect_stdout(StringIO()), \
                patch.object(sys, "argv", CLI + ["--scenario", "log", "--switches", "/S /COM1"]):
            status = readrun.main()
        assert typed == [("vga1", "ECHO USB.KBD.LOG\n")]
        assert guest.ck["/S: the line typed is on the screen"] == completed, "serial-screen-echo"
        assert status == int(not completed), "readrun exit status for /S /COM1"


def check_printed_log():
    # A program's own output can be lines of the log; they are still its output.
    rows = ["C:\\>rdcutrdo /l", "dos: log: /S", "shell: restart: none", "C:\\>"]
    assert hostrun.command_output(rows, ["C:\\>"], "rdcutrdo /l", screen_log=True) == rows[1:3]
    assert hostrun.command_matches(rows, ["C:\\>"], "rdcutrdo /l", ["dos: log: /S"], screen_log=True)


def check_no_screen_log():
    # Without /S no log line is on the screen, so a word that looks like one is typed text.
    prompt = "C:\\>"
    rows = [prompt + "verdos: typo", prompt]
    assert not hostrun.command_matches(rows, [prompt], "ver"), "version-echo"
    rows = [prompt + "echo dos: ready", "dos: readyusbnt: a line", prompt]
    assert not hostrun.command_matches(rows, [prompt], "echo dos: ready")
    rows = [prompt + "echo dos: ready", "dos: ready", prompt]
    assert hostrun.command_matches(rows, [prompt], "echo dos: ready")
    try:
        hostrun.command_matches(rows, [prompt], "echo dos: ready", screen_log=True)
    except ValueError:
        pass
    else:
        raise AssertionError("a command like a line of the log taken in a run with /S")


def check_missing_program():
    prompt = "C:\\>"
    for said in ("Bad command or file name", 'Bad command or filename - "power".'):
        assert not hostrun.command_matches([prompt + "power", said, prompt], [prompt], "power"), "missing-program"
    assert hostrun.command_matches([prompt + "power", "Power status", prompt], [prompt], "power")


def check_copied():
    command = "copy d:\\big.bin nul"
    prompt = "C:\\>"
    cases = [
        (["        1 file(s) copied"], True),
        (["d:\\big.bin =>> nul"], True),
        (["File not found"], False),
        (["File not found - D:\\BIG.BIN", "        0 file(s) copied"], False),
        (["d:\\big.bin =>> nul", "Error reading file"], False),
        (["Error =>> access denied"], False),
        ([], False),
    ]
    for output, done in cases:
        rows = ["        1 file(s) copied", prompt + command] + output + [prompt]
        before = ["        1 file(s) copied", prompt]
        assert hostrun.copied(hostrun.command_output(rows, before, command)) == done, "copy-result: %r" % (output,)
        for check in (dict(expect=["copied|=>>"]), dict(pattern="copied|=>>")):
            assert hostrun.command_matches(rows, before, command, **check) == done, "copy-command: %r" % (output,)
    assert not hostrun.copied(hostrun.command_output([prompt + command, "        1 file(s) copied"],
                                                     [prompt], command))


def check_v86_guard():
    """the guard's own rounds, with the file read and with COPY failing at once"""
    prompt = "C:\\>"
    failure = "Error reading from drive D: DOS area: general failure"
    for answer, read, error, refused, after in (
            ("d:\\big.bin =>> nul", True, failure, True, []),
            ("File not found", False, "Error reading from drive C: DOS area: general failure", False, []),
            ("d:\\big.bin =>> nul", True, "General failure reading drive D", True, []),
            ("d:\\big.bin =>> nul", True, "Error writing to drive D: DOS area: general failure", False, []),
            ("d:\\big.bin =>> nul", True, ["Error reading from drive D: DOS area: sector not found",
                                         "Error reading from drive E: DOS area: general failure"], False, []),
            ("d:\\big.bin =>> nul", True, ["Error reading from drive D: DOS area: sector not found",
                                         "general failure"], False, []),
            ("d:\\big.bin =>> nul", True, ["Error reading from drive D: DOS area:", "general failure"], False, []),
            # DOS answers the question and copies all the same
            ("d:\\big.bin =>> nul", True, "General failure reading drive D", False, ["        1 file(s) copied"]),
            ("d:\\big.bin =>> nul", True, "Error writing to drive D: write protected", False, [])):
        guest = readrun.Guest.__new__(readrun.Guest)
        guest.a = SimpleNamespace(hc="uhci", guard="load", boot_wait=1)
        guest.dir = "run"
        guest.r = {"checks": {}, "screens": {"boot": ["RDCUDOS: drives E:"]}}
        guest.ck = guest.r["checks"]
        guest.ob = {}
        guest.prepare = guest.ending = lambda: None
        guest.start = lambda *args, **kwargs: None
        guest.boot = guest.wait_log = lambda *args: True
        guest.log = lambda: "BIOS disk 81h is slot 0"
        state = {"rows": [prompt], "aside": False}
        stale = ["General failure reading drive D", prompt]     # above the echo: not this COPY's

        def typed(dev, text):
            line = text.rstrip("\n").lower()
            if line == "cls":
                state["rows"] = [prompt]
            elif line.startswith("echo "):
                out = [] if state["aside"] else [line[5:]]
                state["rows"] = [prompt + line] + out + [prompt] if out else [prompt]
            elif line.startswith("copy "):
                state["rows"] = stale + [prompt + line] + (
                    ([error] if isinstance(error, str) else error) + ["(A)bort, (I)gnore, (R)etry, (F)ail?"]
                    if state["aside"] else [answer, prompt])
            elif line == "f":
                state["rows"] = stale + [prompt + "copy d:\\big.bin nul"] + after + [prompt]
            elif line in (g.lower() for g in (readrun.GUARD_ON["load"], readrun.GUARD_OFF["load"])):
                state["aside"] = line == readrun.GUARD_ON["load"].lower()

        guest.type = typed
        guest.text = lambda: state["rows"]
        guest.shot = lambda label: state["rows"]
        with patch.object(readrun.H, "make_vol"), patch.object(readrun.time, "sleep"), \
                patch.object(readrun.time, "time", side_effect=iter(range(1000))), \
                patch.object(readrun, "plug_stick", return_value=["E"]), \
                patch.object(readrun, "dir_kind", side_effect=lambda *args: (
                    "critical" if state["aside"] else "listed", [])), redirect_stdout(StringIO()):
            readrun.sc_v86guard(guest)
        for when in ("before", "after"):
            assert guest.ck[when + ": the BIOS stick's file read through INT 13h"] == read, "bios-copy: %r" % ((when, answer),)
            assert guest.ck[when + ": the prompt answers"]
        assert guest.ck["standing aside: the BIOS stick's file not read (INT 13h not ready)"] == refused, "bios-read-refusal"


def check_timed_answer():
    """the timed suspend is this command's own: its answer and APMFAKE.SYS's lines"""
    prompt = "C:\\>"
    row = "APM Q BX=0000 CX=0001 DX=0000 SI=%s DI=0000"
    made_at, back = "apmfake: the timed suspend made from the timer\n", "apmfake: the timed suspend returned CF="
    # the worker's line inside the shell's one for the BIOS's return
    served = ("shell: APM: 5307h, state 02\nshell: APM: the controllers stopped; calls 3, ticks 1\n"
              "dos: UHCI at 0000C000 after the stop: halted, PCI command 00000005\n"
              "shell: APM: back from the BIOS, CF=0dos: apm: the controllers stopped in 2 ms; kept 0\n"
              " AH=00\n")
    start = ("dos: UHCI at 0000C000: started, polled\n"
             "dos: apm: the controllers started afresh: 1 in 3 ms\n")
    end = back + "0 AH=00\n"
    whole = made_at + served + end + start
    for si, log, made in (
            ("8000", whole, True), ("8000", made_at + served + start + end, True),
            ("0000", whole, False),
            ("8001", made_at + back + "1 AH=60\n", False),         # refused
            ("8000", made_at + end, False),                        # the driver's hook passed by
            ("8000", made_at + served + end, False),               # never started again
            ("8000", made_at + end + start, False),
            ("8000", made_at + end + served + start, False),       # another suspend's
            ("8000", start + made_at + served + end, False),       # started before the stop
            ("8000", start + whole, True),
            ("8000", whole.replace("afresh: 1 in", "afresh: 0 in"), False),
            ("8000", whole.replace(": started, polled", ": not started"), False),
            ("8000", made_at + end + whole, False),                # two attempts
            ("8000", whole + made_at + end, False),
            ("8000", whole.replace(end, back + "0 AH=53\n"), False),   # not the answer asked
            ("D300", whole.replace(end, back + "0 AH=53\n"), False),   # not the BIOS's
            ("D300", whole.replace("AH=00", "AH=53"), True),
            ("D300", whole, False),
            ("8000", whole.replace("BIOS, CF=0", "BIOS, CF=1"), False),
            ("8000", whole.replace(end, back + "01 AH=00\n"), False),
            ("8000", whole + end, False),                          # two returns
            ("8000", made_at + served + back + "1 AH=00\n" + start, False),
            ("8000", made_at + served + back + "1 AH=60\n" + end + start, False),
            ("8000", served + start, False), ("8000", "", False)):  # an earlier answer kept
        old = [prompt + "c:\\rdcu\\apmcall q", row % ("0000" if si[0] in "8D" else "8000"), "APM END", prompt]
        rig = apmrun.Apm.__new__(apmrun.Apm)
        rig.a = SimpleNamespace(core=False, ps2=True)
        rig.usb_down = True
        rig.q = None
        rig.controllers = ["UHCI at 0000C000"]
        rig.timed_copies = []
        rig.proc = SimpleNamespace(poll=lambda: None)
        rig.stick_rw = lambda *args: None
        rig.res = {"checks": {}, "steps": {}}
        state = {"rows": old, "reads": 0}

        def typed(q, text):
            line = text.rstrip("\n").lower()
            if line != "cls":           # the CLS before the command is missed
                state["rows"] = old + [prompt + line, "APM END", row % si, "APM END", prompt]

        def read_log():
            # the start's lines, at the log's end, come only some reads after the program's end
            if state["rows"] == old:
                return ""
            state["reads"] += 1
            return log if state["reads"] > 6 or not log.endswith(start) else log[:-len(start)]

        rig.log = read_log
        served_by = rig.timed_served

        def judged(*args):
            # nothing after the log that was judged may be read again
            answer = served_by(*args)
            state["reads"] = -1000
            return answer

        rig.timed_served = judged
        rig.screen = lambda: state["rows"]
        rig.keep = lambda label: state["rows"]
        with patch.object(hostrun, "type_text", side_effect=typed), patch.object(apmrun.time, "sleep"), \
                patch.object(apmrun.time, "time", side_effect=iter(range(1000))), redirect_stdout(StringIO()):
            q, _ = rig.timed_copy("copy", "TCOPYW.BAT")
            assert q["timed_made"] == (si[0] in "8D"), "apm-batch-answer"
            assert rig.res["checks"]["copy: the timed suspend was made from the timer"] == made, "apm-batch-suspend: %r" % (log,)
            assert rig.res["checks"]["copy: the batch ran to its end"]
            state.update(rows=old, reads=0)
            rig.timed()
        assert rig.res["steps"]["timed suspend at the prompt, the answer"]["fake"]["timed_made"] == (si[0] in "8D"), "apm-prompt-answer"
        assert rig.res["checks"]["timed at the prompt: made, CF=0"] == made, log
        if made:
            assert rig.res["checks"]["timed at the prompt: the image's stop and start"], "apm-prompt-cycle: %r" % (log,)


def check_timed_cycle():
    """the timed suspend at the prompt: one whole cycle in the log, the worker's line
    inside the shell's one for the BIOS's return"""
    prompt = "C:\\>"
    cycle = ("shell: APM: the controllers stopped; calls 3, ticks 1\n"
             "dos: UHCI at 0000C000 after the stop: halted, PCI command 00000005\n"
             "shell: APM: back from the BIOS, CF=0dos: apm: the controllers stopped in 2 ms; kept 0\n"
             " AH=53\n"
             "dos: UHCI at 0000C000: started, polled\n"
             "dos: apm: the controllers started afresh: 1 in 3 ms\n")
    for log, whole in ((cycle, True), (cycle.replace(": started, polled", ": not started"), False)):
        rig = apmrun.Apm.__new__(apmrun.Apm)
        rig.controllers = ["UHCI at 0000C000"]
        rig.res = {"checks": {}, "steps": {"timed suspend armed at the prompt": {},
                                           "timed suspend at the prompt, the answer": {}}}
        logs = [""]
        rig.log = lambda: logs.pop() if logs else log
        rig.cmd = lambda *args, **kwargs: (True, [], ["APM Q BX=0000 CX=0001 DX=0000 SI=8000 DI=0000", "APM END"])
        rig.stick_rw = rig.timed_copy = lambda *args: None
        with patch.object(apmrun.time, "sleep"), patch.object(apmrun.time, "time", side_effect=iter(range(1000))):
            rig.timed()
        assert rig.res["checks"]["timed at the prompt: the image's stop and start"] == whole, "apm-wrapped-cycle: %r" % (log,)


def check_cd_copy():
    """a copy that cannot be read on the host fails the CD run"""
    def get_file(disk, name):
        if answer is None:
            raise OSError("not found")
        return answer

    for answer, good in ((None, False), (b"other", False), (cdrun.BIG, True)):
        guest = SimpleNamespace(a=SimpleNamespace(scenario="basic"), disk="disk", log=lambda: "",
                                r={"checks": {}}, ob={})
        guest.ck = guest.r["checks"]
        with patch.object(cdrun.H, "get_file", side_effect=get_file):
            cdrun.after(guest)
        assert guest.ck.get("the copy read on the host equal to its source") is good, "cd-copy-result"
        assert ("the copy on the host" in guest.ob) == (answer is None)


def check_cd_options():
    """The CD harness gives its guest, which is readrun.py's, every option that class reads."""
    class Ready(Exception):
        pass

    command = ["cdrun.py", "--scenario", "basic", "--base", "b", "--system", "fd14", "--driver", "d", "--run", "r"]
    with patch.object(sys, "argv", command), \
            patch.object(cdrun.H, "fresh_run_dir", side_effect=Ready):
        try:
            cdrun.main()
        except Ready:
            return
        except AttributeError as exc:
            assert False, "cd-options: " + str(exc)
    assert False, "cd-options: no guest was made"


def check_batch_end():
    row = "APM Q BX=0000 CX=0001 DX=0000 SI=8000 DI=0000"
    ended = apmrun.Apm.batch_ended
    assert ended(["APM END", "        1 file(s) copied", row, "APM END"])
    assert not ended(["APM END", "        1 file(s) copied", row])
    assert not ended([row, "        1 file(s) copied", "APM END"])
    assert not ended(["APM END", "        1 file(s) copied"])
    assert not ended(["APM END", row, "Error"]), "apm-stale-end"
    assert not ended(None)


def check_batch_key():
    for answer in ("X", "Y"):
        guest = SimpleNamespace(r={"screens": {}}, ck={}, ob={})
        guest.wait_screen = lambda *args: ([], True)
        pressed = []
        guest.press = lambda dev, key: pressed.append((dev, key))
        rows = ["BATCH.USBKEY." + ("GOT" if answer == "X" else "NONE")]
        guest.text = lambda: rows
        guest.shot = lambda label: rows
        guest.stop = guest.finish = lambda: None
        with patch.object(readrun.time, "time", side_effect=iter(range(0, 150))), \
                patch.object(readrun.time, "sleep"), patch.object(sys, "argv", CLI + ["--scenario", "dosmode", "--batch"]), \
                patch.dict(readrun.SCENARIOS, dosmode=(lambda g: readrun.dosmode_batch_key(g, "vga1"), None)), \
                patch.object(readrun, "Guest", return_value=guest), redirect_stdout(StringIO()):
            status = readrun.main()
        assert status == int(answer != "X"), "dosmode batch exit status for CHOICE " + answer
        assert pressed and set(pressed) == {("vga1", "x")}
        assert guest.ck["the batch: CHOICE read X from the USB keyboard on the screen"] == (answer == "X")
        assert ("the batch's CHOICE answer" in guest.r["screens"]) == (answer == "X")


def check_apm():
    v, e, r, enter = 0x19, 0x08, 0x15, 0x28
    cases = [
        ("all", (v, e, r, enter), True, True),
        ("missing", (v, r, enter), True, False),
        ("extra", (v, e, r, e, enter), True, False),
        ("unreadable", None, True, False),
        ("stale-screen", (v, e, r, enter), False, True),
        ("usb_down", None, True, None),
        ("core", None, True, None),
        ("ps2", None, True, None),
    ]
    label = "version: typed on the USB keyboard"
    clear = "version clear screen: typed on the USB keyboard"
    with tempfile.TemporaryDirectory() as work:
        for module, cls in ((apmrun, apmrun.Apm), (rstrun, rstrun.Rst)):
            for name, usages, completed, usb_ok in cases:
                if (name == "ps2" and cls is apmrun.Apm) or (name == "core" and cls is rstrun.Rst):
                    continue
                assertion = module.__name__ + "-capture-" + name
                rig = cls.__new__(cls)
                rig.a = SimpleNamespace(core=name == "core", ps2=name == "ps2")
                rig.usb_down = name == "usb_down"
                rig.dir = work
                rig.keyboard_pcap = Path(work) / (assertion + ".pcap")
                rig.keyboard_checks = []
                rig.res = {"checks": {}, "steps": {}}
                rig.q = SimpleNamespace(keys=lambda *args, **kwargs: None, reset_at=None,
                                        cmd=lambda name: None, close=lambda: None, reset_times=[])
                rig.log = lambda: OLD_LOG + "an APM line"
                stale = ["C:>dir", "DOS version", "C:>"]
                rows = ["C:>ver", "DOS version", "C:>"] if completed else stale
                screens = iter((stale, rows))
                rig.screen = lambda: next(screens)
                rig.keep = lambda label: rows

                def wait(timeout):
                    if usages is not None:
                        reports = key_strokes((0x06, 0x0F, 0x16, enter))  # CLS
                        packets = [pcap_record(i, data) for i, data in enumerate(reports, 2)]
                        packets += [pcap_record(i, data) for i, data in enumerate(key_strokes(usages), 21)]
                        rig.keyboard_pcap.write_bytes(pcap(packets))
                    elif name == "unreadable":
                        rig.keyboard_pcap.write_bytes(b"bad pcap")

                def go():
                    rig.cmd("VER", "version", "version")
                    assert label not in rig.res["checks"] and clear not in rig.res["checks"], assertion
                    rig.stop()

                rig.proc = SimpleNamespace(poll=lambda: 0, wait=wait)
                rig.go = go
                args = CLI + (["--ps2"] if name == "ps2" else ["--core", "other.bin"] if name == "core" else [])
                with patch.object(apmrun.time, "sleep"), \
                        patch.object(rig, "wait_key_release", side_effect=lambda *args: None), \
                        patch.object(sys, "argv", args), patch.object(module, cls.__name__, return_value=rig), \
                        redirect_stdout(StringIO()) as output:
                    # End the input window after all synthetic packets.
                    with patch.object(hostrun.time, "time_ns", side_effect=[1000, 20000, 20000, 40000]):
                        try:
                            status = module.main()
                        except SystemExit as exc:
                            status = exc.code
                assert rig.res["checks"]["version: version"] is completed, assertion
                assert status == int(not completed or usb_ok is False), assertion
                if usb_ok is None:
                    assert label not in rig.res["checks"] and clear not in rig.res["checks"], assertion
                else:
                    assert rig.res["checks"].get(label) is usb_ok, assertion
                    assert rig.res["checks"].get(clear) is (usages is not None), assertion
                if name == "unreadable":
                    reason = "USB keyboard capture: expected a QEMU USB packet capture"
                    assert rig.res["failed_to_run"][label] == reason, assertion
                    assert "FAILED TO RUN: " + label + " - " + reason in output.getvalue(), assertion
                else:
                    assert "failed_to_run" not in rig.res, assertion


def check_apm_capture_device():
    with tempfile.TemporaryDirectory() as work:
        for cls, ps2 in ((apmrun.Apm, False), (rstrun.Rst, False), (rstrun.Rst, True)):
            args = SimpleNamespace(run=work, system="fd14", mem="raw", hc="ehci", cpu="pentium",
                                   fake=False, power=False, powerloss=False, timed=False, core=None,
                                   host_contract=False, legsup=None, ps2=ps2, stacks0=False, only_int19=False,
                                   no_driver=False, k_then_b=False, resume_restart=False, qemu="qemu", port=4470)
            rig = cls(args)
            with patch.object(apmrun.subprocess, "Popen", return_value=SimpleNamespace(pid=1)) as launch, \
                    patch.object(hostrun, "Qmp"), patch("builtins.open", mock_open()):
                rig.start()
            cmd = launch.call_args.args[0]
            keyboard = "usb-kbd,id=kbd0,bus=hc0.0,port=1"
            if ps2:
                assert keyboard + ",display=vga1" in cmd, "rstrun-capture-ps2-device"
                assert "secondary-vga,id=vga1" in cmd, "rstrun-capture-ps2-device"
            else:
                assert keyboard + ",pcap=" + str(Path(work) / "kbd.pcap") in cmd, "apm-capture-device"


def check_rst_chord():
    make = boot_report(0x4C, mods=5)
    release = boot_report()
    cases = [
        ("make-only", [(20, make)], (30,), True),
        ("after-reset", [(40, make), (45, release)], (30,), False),
        ("between-resets", [(40, make), (45, release)], (30, 50), False),
        ("held-before-earlier-reset", [(5, make), (20, make)], (8, 30), True),
    ]
    label = "Ctrl+Alt+Del: typed on the USB keyboard"
    with tempfile.TemporaryDirectory() as work:
        for name, reports, resets, good in cases:
            assertion = "rstrun-chord-" + name
            rig = rstrun.Rst.__new__(rstrun.Rst)
            rig.a = SimpleNamespace(core=False, ps2=False)
            rig.usb_down = False
            rig.keyboard_pcap = Path(work) / "keyboard.pcap"
            rig.keyboard_pcap.write_bytes(pcap(pcap_record(stamp, report) for stamp, report in reports))
            rig.keyboard_checks = []
            rig.res = {"checks": {}}
            rig.wait_rows = lambda want, timeout: want == hostrun.MARK
            q = rig.q = hostrun.Qmp.__new__(hostrun.Qmp)
            q.reset_at = None
            q.reset_times = []
            q.f = BytesIO(b"".join(
                ('{"event":"RESET","timestamp":{"seconds":0,"microseconds":%d}}\n' % stamp).encode("ascii")
                for stamp in resets) + b'{"return":{}}\n')
            sent = []
            q.keys = lambda *keys, hold_ms: sent.append(keys)
            q.cmd = lambda name: q._read()
            with patch.object(rstrun.time, "sleep"), patch.object(hostrun.time, "time_ns", side_effect=[10000, 60000]), \
                    patch.object(rig, "wait_key_release"):
                assert rig.restart_from_keyboard(), assertion
            assert sent == [("ctrl", "alt", "delete")], assertion
            rig.check_keyboard(rig.res)
            assert rig.res["checks"].get(label) is good, assertion


class CaptureGuest:
    """A clock, a USB capture and the guest's response to each typed command."""

    def __init__(self, cls, work, commands):
        self.now = 1.0
        self.reports = []
        self.commands = iter(commands)
        self.rows = ["C:>"]
        self.transcript = OLD_LOG
        self.retry = None
        self.retry_release = False
        self.release_pending = False
        self.enter_release_delay = None
        self.enter_release_at = None
        self.enter_release_log = ""
        self.error = None
        self.drop_make = False
        rig = self.rig = cls.__new__(cls)
        rig.a = SimpleNamespace(core=None, ps2=False, hc="uhci", host_contract=False, mask_owed=False,
                                stacks0=False, legsup=None, only_int19=False, k_then_b=False, resume_restart=False)
        rig.usb_down = False
        rig.keyboard_checks = []
        rig.keyboard_pcap = Path(work) / "fixture.pcap"
        rig.res = {"checks": {}, "steps": {}, "restarts": {}}
        rig.q = SimpleNamespace(keys=self.keys, cmd=lambda *args, **kwargs: None, reset_times=[])
        rig.log = lambda: self.transcript
        rig.screen = lambda: self.rows
        rig.keep = lambda label: rig.screen()
        rig.proc = SimpleNamespace(poll=lambda: 0)
        rig.prompt_or_not = lambda: False
        rig.prompt_back = lambda timeout: True
        rig.syncs = lambda: 0
        rig.sport = "2"
        rig.stick_rw = lambda *args: None
        rig.timed_copies = []
        self.sleeps = []

    def report(self, data):
        self.reports.append(pcap_record(self.stamp(), data))
        self.rig.keyboard_pcap.write_bytes(pcap(self.reports))

    def keys(self, *codes, hold_ms=None):
        usage = hostrun.KEY_USAGE[codes[-1]]
        mods = sum(1 << hostrun.KEY_MODIFIER[code] for code in codes[:-1])
        release = True
        if usage == hostrun.KEY_USAGE["ret"]:
            self.rows, tail, release = next(self.commands)
            self.transcript += tail
            if not release and self.enter_release_delay is not None:
                self.enter_release_at = self.now + self.enter_release_delay
        if not self.drop_make or release:
            self.report(boot_report(usage, mods=mods))
        if self.error:
            raise self.error
        if self.retry is not None and codes == ("r",) and self.rows[-1].endswith("?"):
            self.rows = next(self.retry)
            self.release_pending = self.retry_release
            self.retry_release = False
            release = False
        if release:
            self.now += 0.001
            self.report(boot_report())

    def stamp(self):
        return int(self.now * 1000000)

    def sleep(self, seconds):
        self.sleeps.append(seconds)
        if self.enter_release_at is not None and self.now + seconds >= self.enter_release_at:
            end = self.now + seconds
            self.now = self.enter_release_at
            self.report(boot_report())
            self.transcript += self.enter_release_log
            self.enter_release_at = None
            self.now = end
        elif self.release_pending and seconds >= 1:
            self.now += 1
            self.report(boot_report())
            self.now += seconds - 1
            self.release_pending = False
        else:
            self.now += seconds

    def run(self, call):
        with patch.multiple(hostrun.time, time=lambda: self.now, monotonic=lambda: self.now,
                            time_ns=lambda: self.stamp() * 1000, sleep=self.sleep):
            call()
        self.rig.check_keyboard(self.rig.res)
        return self.rig.res["checks"]


STOP_KEY = ("\nshell: restart: stopping for a restart\n"
            "dos: apm: the stop asked\n"
            "dos: apm: before the stop: 1 disk(s) flushed\n"
            "shell: restart: stopped; the gate closed\n")
STOP_INT19 = STOP_KEY.replace("stopping for a restart", "INT 19h")
CLS = (["C:>"], "", True)


def check_stop_paths():
    with tempfile.TemporaryDirectory() as work:
        for which in ("measure", "normal", "k-then-b"):
            for case in ("confirmed", "unconfirmed", "missing-make", "full", "late"):
                label = "K then B" if which == "k-then-b" else "INT 19h"
                command = r"C:\RDCU\KB" if which == "k-then-b" else r"C:\RDCU\RTCSTOP B"
                stopped = (STOP_KEY + "shell: restart: INT 19h after the stop: the gate closed for good\n"
                           if which == "k-then-b" else STOP_INT19)
                if case in ("unconfirmed", "full"):
                    stopped = ""
                commands = [CLS, (["C:>" + command.lower()], stopped, case == "full")]
                if which == "normal":
                    commands = [CLS, ([r"C:>c:\rdcu\rtcstop k", "STOP END", "C:>"],
                                      STOP_KEY + "shell: restart: none followed in 18 ticks: the gate open, the start owed\n"
                                      "dos: apm: the controllers started afresh: 1 in 1 ms\n", True),
                                CLS, ([r"C:>copy c:\rdcu\f64k.bin d:\w4.bin", "1 file(s) copied", "C:>"],
                                      "", True), CLS] + commands
                back = which == "normal" and case in ("confirmed", "late")
                if back:
                    commands += [CLS, (["C:>ver", "DOS version", "C:>"], "", True)]
                guest = CaptureGuest(rstrun.Rst, work, commands)
                rig = guest.rig
                if back:
                    rig.a.stacks0 = True
                    rig.prompt_or_not = lambda: True

                    def stick_rw(tag, n):
                        if tag == "after INT 19h":
                            rig.cmd("VER", "DOS version", tag + " VER")

                    rig.stick_rw = stick_rw
                    if case == "late":
                        guest.enter_release_delay = 20
                rig.restart_from_keyboard = lambda: True  # exercised with QMP events in check_rst_chord
                guest.drop_make = case == "missing-make"
                call = {"measure": rig.only_int19, "normal": rig.body, "k-then-b": rig.k_then_b}[which]
                checks = guest.run(call)
                assertion = "rst-" + which + "-" + case
                assert checks.get(label + ": typed on the USB keyboard") is (case != "missing-make"), assertion
                assert checks.get(label + " clear screen: typed on the USB keyboard") is True, assertion
                if back:
                    assert checks["INT 19h: the prompt again"] and not rig.q.reset_times, "rst-stacks0-prompt"
                    assert checks["after INT 19h VER: DOS version"], "rst-stacks0-command"
                    assert checks.get("after INT 19h VER clear screen: typed on the USB keyboard") is True, \
                        "rst-stacks0-" + case
                    assert checks.get("after INT 19h VER: typed on the USB keyboard") is True, "rst-stacks0-" + case
                    if case == "late":
                        assert guest.enter_release_at is None, "rst-stacks0-late-delivery"


def check_mask_owed_paths():
    apm_stop = ("\ndos: apm: the stop asked\n"
                "dos: apm: the controllers stopped in 1 ms; kept 1\n"
                "shell: APM: the controllers stopped; calls 1, ticks 1\n"
                "shell: APM: back from the BIOS, CF=0 AH=00\n"
                "dos: apm: the controllers started afresh: 0 in 1 ms\n"
                "its interrupt mask was not proven\n")
    apm_rows = [r"C:>c:\rdcu\apmcall s", "APM S CF=0 AX=0000 BX=0000 CX=0000 IF=1", "APM END", "C:>"]
    ver = (["C:>ver", "DOS version", "C:>"], "", True)
    with tempfile.TemporaryDirectory() as work:
        for confirmed in (True, False):
            guest = CaptureGuest(apmrun.Apm, work, [CLS, (apm_rows, apm_stop if confirmed else "", False),
                                                    CLS, (apm_rows, "", True), CLS, ver])
            checks = guest.run(guest.rig.owed_flow)
            assert checks.get("owed suspend 1: typed on the USB keyboard") is True, "apm-owed-stop"
            assert "owed suspend 2: typed on the USB keyboard" not in checks, "apm-owed-down"
            for recovered in (True, False):
                loading = "\n" + rstrun.LOADING + "\n" + ("device 2: keyboard\n" if recovered else "")
                note = STOP_KEY + "contained at the host, no BIOS hand-back\n" if confirmed else ""
                note += "shell: restart: none followed in 18 ticks: the gate open, the start owed\n"
                commands = [CLS, ([r"C:>c:\rdcu\rtcstop k", "STOP END", "C:>"], note, False),
                            CLS, ver, CLS, CLS, ([r"C:>c:\rdcu\rtcstop b"], STOP_INT19, False)]
                guest = CaptureGuest(rstrun.Rst, work, commands)
                rig = guest.rig
                rig.a.mask_owed = True

                def restart():
                    guest.report(boot_report())
                    guest.transcript += loading
                    return True

                rig.restart_from_keyboard = restart
                checks = guest.run(lambda: rig.owed_body(rstrun.LOADING))
                assert checks.get("not made: typed on the USB keyboard") is True, "rst-owed-stop"
                assert "owed VER: typed on the USB keyboard" not in checks, "rst-owed-down"
                for label in ("INT 19h clear screen", "INT 19h"):
                    assert checks.get(label + ": typed on the USB keyboard") is (True if recovered else None), \
                        "rst-owed-recovery"


def check_apm_recovery_release():
    rows = [r"C:>c:\rdcu\apmcall s", "APM S CF=0 AX=0000 BX=0000 CX=0000 IF=1", "APM END", "C:>"]
    with tempfile.TemporaryDirectory() as work:
        guest = CaptureGuest(apmrun.Apm, work, [CLS, (rows, "", False),
                                                CLS, (["C:>ver", "DOS version", "C:>"], "", True)])
        guest.enter_release_delay = 4
        guest.enter_release_log = "\ndos: apm: the controllers started afresh: 1 in 1 ms\n"
        rig = guest.rig

        def suspend():
            rig.apm("S", "suspend")
            rig.cmd("VER", "DOS version", "after suspend")

        checks = guest.run(suspend)
        assert checks.get("suspend: typed on the USB keyboard") is True, "apm-recovery-release"
        assert checks["suspend: the image's start made"], "apm-recovery-start"
        assert checks.get("after suspend clear screen: typed on the USB keyboard") is True, "apm-recovery-next"
        assert checks.get("after suspend: typed on the USB keyboard") is True, "apm-recovery-next"
        _, _, start, end, _, _ = rig.keyboard_checks[1]
        reports = list(hostrun.usbmon_records(rig.keyboard_pcap))
        next_start = rig.keyboard_checks[2][2]
        assert any(end + 2000000 < stamp < next_start and rec[64:] == boot_report()
                   for stamp, rec in reports if stamp >= start), "apm-recovery-late-delivery"


def check_batch_retry_capture():
    command = r"C:\RDCU\TCOPYW.BAT"
    prompt = ["C:>" + command.lower(), "Abort, Retry, Fail?"]
    done = ["C:>" + command.lower(), "APM Q BX=0000 CX=0001 DX=0000 SI=8000 DI=0000", "APM END", "C:>"]
    with tempfile.TemporaryDirectory() as work:
        guest = CaptureGuest(apmrun.Apm, work, [CLS, (prompt, "", True)])
        guest.retry = iter((prompt, done))
        guest.retry_release = True
        guest.rig.timed_served = lambda *args: (True, "")
        checks = guest.run(lambda: guest.rig.timed_copy("timed copy", "TCOPYW.BAT"))
        assert checks.get("timed copy: typed on the USB keyboard") is True, "apm-copy-capture"
        assert checks.get("timed copy retry 1: typed on the USB keyboard") is True, "apm-retry-capture"
        assert checks.get("timed copy retry 2: typed on the USB keyboard") is False, "apm-retry-capture"
        assert checks["timed copy: the batch ran to its end"]
        assert guest.rig.res["steps"]["timed copy"]["critical_error_prompts"] == 2
        assert guest.sleeps.count(3) == 2 and guest.rig.res["steps"]["timed copy"]["seconds"] < 6.2, "apm-retry-time"


def check_interrupted_capture():
    with tempfile.TemporaryDirectory() as work:
        for cls in (apmrun.Apm, rstrun.Rst):
            for where in ("typing", "screen"):
                error = RuntimeError(where)
                guest = CaptureGuest(cls, work, [CLS, (["C:>ver", "DOS version", "C:>"], "", True)])
                rig = guest.rig
                if where == "screen":
                    def fail_screen(label):
                        raise error

                    rig.keep = fail_screen
                else:
                    keys = guest.keys

                    def fail_on_v(*codes, **kwargs):
                        if codes == ("v",):
                            guest.error = error
                        keys(*codes, **kwargs)

                    rig.q.keys = fail_on_v
                try:
                    guest.run(lambda: rig.cmd("VER", "version", "version"))
                except RuntimeError as raised:
                    assert raised is error
                else:
                    assert False, "capture-interrupted"
                rig.check_keyboard(rig.res)
                label = "version: typed on the USB keyboard"
                assert rig.res["checks"].get(label) is False, "capture-interrupted"
                assert "incomplete" in rig.res["failed_to_run"][label], "capture-interrupted"


def check_attachments():
    guest = readrun.Guest.__new__(readrun.Guest)
    guest.r = {"checks": {}}
    guest.ck = guest.r["checks"]
    guest.floppy = False
    guest.wait_screen = lambda *args: ([], True)
    attached = [
        "usbnt: device 2: keyboard",
        "hid 0627:0001 interface 0: keyboard",
        "hid 0627:0001 interface 1: mouse",
        "hid 056a:0000 interface 0: absolute pointer",
    ]
    guest.log = lambda: OLD_LOG + "\n".join(attached)
    with patch.object(readrun.time, "sleep"):
        assert guest.boot()
    assert guest.r["attach_lines"] == attached


def check_options():
    assignment = "dos: blk: disk1 part 0 -> D:\n"
    storage = "msc 0627:0001 interface 0: mass storage\n"
    trace = "scsi t1 op 25 len 8 -> srb 00 scsi 00 sense 0/00 xfer 8\n"
    old_key = "dos: hid: key 19 down\n"

    def level_answer(level):
        return [0x40, 4, level, 0, 0, 0, 0, level, bytes([0xA5] * 16)]

    answers = [level_answer(2), level_answer(4), level_answer(1),
               [0x41, 0, 0, 0, 16, 0, 0, 4, bytes([0xA5] * 32)], level_answer(2)]
    for extra in ("", trace):
        opt = optrun.Opt.__new__(optrun.Opt)
        opt.res = {"levels": {}}
        opt.flushes = [0, 1, 1, 5]
        opt.event = lambda message: None
        opt.q = SimpleNamespace(cmd=lambda *args, **kwargs: None)
        failures = []
        opt.fail = failures.append
        with patch.object(optrun.time, "sleep"):
            for level, new in ((1, assignment), (2, assignment + storage),
                               (4, assignment + storage + old_key + extra)):
                lines = iter(("", assignment, new))
                opt.log = lambda: next(lines)
                assert opt.plug(level, 1, level) == "D"
        with patch.object(optrun, "fncall_blocks", return_value=answers):
            opt.judge2([])
        assert opt.res["levels"]["4"]["text"] == [assignment.strip(), storage.strip()] + (
            [trace.strip()] if extra else []
        )
        assert failures == ([] if extra else [
            "level 4 wrote 2 lines at a plug, level 2 2: not more",
            "level 4 wrote no line that level 2 did not",
        ])


def check_restart_replay():
    for test, restart in (
            ("a Ctrl+Alt+Del in the keyboard intercept made",
             "Ctrl+Alt+Del in the keyboard intercept: stopping the controllers"),
            ("stopping for a restart", "stopping for a restart")):
        transcript = "\n".join([
            "shell: APM: resume event 0003, no stop of this driver before it: the controllers stopped and started afresh",
            "dos: apm: the stop asked",
            "dos: apm: before the stop: 1 disk(s) flushed",
            "dos: apm: the controllers stopped in 1 ms",
            "dos: apm: no BIOS hand-back: the start follows at once",
            "shell: test: " + test + " in the resume event's stop, case 2",
            "shell: restart: " + restart,
            "dos: apm: a restart after a stop made with no BIOS hand-back",
            "shell: restart: stopped; the gate closed",
            "shell: restart: none followed in 18 ticks: the gate open, the start owed",
            "dos: apm: the BIOS hand-back made after the stop, for the restart, in 1 ms (0)",
            "dos: apm: the controllers started afresh: 1 in 1 ms",
        ])
        result = '{"restarts": {"resume event": {"syncs": [0, 1]}}}'
        with patch("builtins.open", side_effect=[StringIO(transcript), StringIO(result)]), \
                redirect_stdout(StringIO()) as output:
            ok = rstrun.recheck_resume("run")
        assert ok, output.getvalue()
        assert "case 2:" in output.getvalue()


if __name__ == "__main__":
    check_host()
    check_late_release()
    check_restart_chord()
    check_key_reports()
    check_capture_topologies()
    check_led_reports()
    check_unplugged_ps2()
    check_dir_output()
    check_silent_command()
    check_reader()
    check_screen_serial_echo()
    check_printed_log()
    check_no_screen_log()
    check_missing_program()
    check_copied()
    check_v86_guard()
    check_cd_copy()
    check_cd_options()
    check_batch_end()
    check_timed_cycle()
    check_timed_answer()
    check_apm()
    check_apm_capture_device()
    check_rst_chord()
    check_stop_paths()
    check_mask_owed_paths()
    check_apm_recovery_release()
    check_batch_retry_capture()
    check_interrupted_capture()
    check_batch_key()
    check_options()
    check_attachments()
    check_restart_replay()
    assert irqbase.Tail is apmrun.Tail
    assert rstrun.test_case("shell: test: stopping for a restart in the resume event's stop, case 2") == "2"
    assert rstrun.test_case("shell: test: stopping for a restart after the resume event's start was refused, case 3") == "3"
    print("OK: capture and screen evidence affect the rig exit status")
