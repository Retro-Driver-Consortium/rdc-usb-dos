#!/usr/bin/env python3
"""Read DOS INT 14h against the emulated FT232 (record 0016, sections 13.8 and 13.9).

The fixed APM batch is typed without checking it against a keyboard capture.
The default build publishes API 0.13. Use --api-minor 8 or --allow-08 for an API 0.8 build.
"""
import argparse
import json
from pathlib import Path
import re
import socket
import subprocess
import sys
from threading import Thread
import time

TX = b"RDCU TX\n"
RX = b"RDCU RX\n"
TX2 = b"RDCU T2\n"
RX2 = b"RDCU R2\n"
STOP_EXCHANGES = ((TX, RX), (TX2, RX2))
FTDI_COM2 = "dos: serial: FTDI 0403:6001 port 0 (COM2)"
APM_LEGS = {("msdos622", "uhci"): "ser-ms-uhci-apm", ("fd14", "xhci"): "ser-fd-xhci-apm"}
DONE = "RDCU-SER-DONE"
XFER_CHECK = "RDCUXFER lists the FT232"
# rdcucall.inc's public block signature, API version and block size.
API08_PUBLIC_BLOCK = b"RDCB\x08\x00\x14\x00"
API13_PUBLIC_BLOCK = b"RDCB\x0d\x00\x14\x00"
API12_PUBLIC_BLOCK = b"RDCB\x0c\x00\x14\x00"
API11_PUBLIC_BLOCK = b"RDCB\x0b\x00\x14\x00"
API10_PUBLIC_BLOCK = b"RDCB\x0a\x00\x14\x00"
API09_PUBLIC_BLOCK = b"RDCB\x09\x00\x14\x00"
LEGS = {
    ("msdos622", "uhci", False, None): "ser-ms-uhci",
    ("fd14", "xhci", False, None): "ser-fd-xhci",
    ("msdos622", "xhci", True, None): "ser-ms-xhci-noser",
    ("fd14", "uhci", False, 3): "ser-fd-uhci-com3",
}
VIEW_LEGS = {("msdos622", "xhci"): "ser-ms-xhci-view", ("fd14", "uhci"): "ser-fd-uhci-view"}
VIEW_STEPS = ("VINIT", "VSTART", "VSET", "VSTATUS", "VINFO", "VKEEP", "VRESET", "VEND")
REPORT = re.compile(rb"TX ([0-9A-F]*)\r?\nRX ([0-9A-F]*)\r?\n(OK|TIMEOUT|ERROR) AH=([0-9A-F]{2}) CF=([01])\r?\n")


def serial_report(data):
    match = REPORT.fullmatch(data or b"")
    if not match:
        return None
    sent, received, outcome, status, carry = match.groups()
    if len(sent) % 2 or len(received) % 2:
        return None
    return (bytes.fromhex(sent.decode("ascii")), bytes.fromhex(received.decode("ascii")),
            outcome, int(status, 16), int(carry))


def round_trip(data, sent=TX, received=RX):
    result = serial_report(data)
    return bool(result and result[:3] == (sent, received, b"OK") and not (result[3] & 0x80 or result[4]))


def readings(leg, boot, log, files, wire, com1, api09):
    checks = {}
    loading = "RDCUDOS: USB serial ports as COM"
    if leg == "ser-ms-xhci-noser":
        checks["no serial loading line"] = loading not in boot and loading not in log
        checks["no serial attach line"] = "dos: serial:" not in log
        checks["INT 14h belongs to the BIOS"] = bool(
            re.fullmatch(rb"INT14 F000:[0-9A-F]{4}\r?\n", files.get("VEC", b"")))
        result = serial_report(files.get("BIOS"))
        checks["BIOS rejects COM2 with carry set or AH bit 7"] = bool(result and (result[4] or result[3] & 0x80))
        checks["no bytes on the USB serial socket"] = not wire
        if api09:
            checks[XFER_CHECK] = bool(re.search(
                rb"(?m)^Device \d+ VID 0403 PID 6001[ \t]*\r?$", files.get("XFER", b"")))
        return checks

    if leg in APM_LEGS.values():
        first = log.find(FTDI_COM2)
        stop = re.search(r"^dos: apm: the controllers stopped in \d+ ms; kept 0\r?$", log, re.M)
        start = re.search(r"^dos: apm: the controllers started afresh: [1-9]\d* in \d+ ms\r?$",
                          log, re.M)
        checks["controller stopped and started afresh"] = bool(stop and start and stop.end() < start.start())
        # The attach can be logged during the start, before its summary.
        checks["FTDI returned on COM2"] = bool(stop and 0 <= first < stop.start() and
                                               FTDI_COM2 in log[stop.end():])
        reports = files.get("APM", b"").splitlines(keepends=True)
        for i, (sent, reply) in enumerate(STOP_EXCHANGES):
            checks["suspend round trip %d" % (i + 1)] = (
                len(reports) == 6 and round_trip(b"".join(reports[i*3:i*3+3]), sent, reply))
        checks["socket received both suspend test lines in order"] = wire == TX + TX2
        return checks

    com = 3 if leg == "ser-fd-uhci-com3" else 2
    checks["loading line names COM%d COM%d" % (com, com + 1)] = (
        loading + "%d COM%d" % (com, com + 1) in boot + "\n" + log)
    checks["FTDI attaches on COM%d" % com] = (
        "dos: serial: FTDI 0403:6001 port 0 (COM%d)" % com in log)
    checks["BIOS line round trip"] = round_trip(files.get("BIOS"))
    if com == 2:
        checks["FOSSIL line round trip"] = round_trip(files.get("FOSSIL"))
        com1_report = serial_report(files.get("COM1"))
        checks["COM1 sends through the BIOS handler"] = bool(com1_report and com1_report[0] == TX and com1 == TX)
    checks["socket received each complete test line"] = wire == TX * (2 if com == 2 else 1)
    return checks


def view_batch():
    # The rig reserves the first UART, so the first USB slot is COM2.
    tool, probe = r"C:\RDCU\RDCUSERP", r"C:\RDCU\SERTEST"
    commands = (probe + " I 1", tool, tool + " /RATE COM2 115200",
                probe + " T 1", probe + " N 1", tool, probe + " C 1", tool)
    lines = ["@ECHO OFF"]
    for step, command in zip(VIEW_STEPS, commands):
        path = r"C:\RDCU\%s.TXT" % step
        lines += [command + " > " + path, "IF ERRORLEVEL 1 GOTO BAD",
                  "ECHO EXIT 0 >> " + path]
    lines += ["GOTO DONE", ":BAD", "ECHO SERIAL VIEW COMMAND FAILED", ":DONE", "ECHO " + DONE]
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def view_readings(log, files, wire):
    def row(step, rate):
        return bool(re.search(rb"(?m)^COM2\s+present, open\s+FOSSIL\s+" +
                              str(rate).encode("ascii") + rb"\s+0403:6001\s+FTDI\r?$", files[step]))

    status = re.search(rb"(?m)^AX ([0-9A-F]{4}) CF=0\r?$", files["VSTATUS"])
    checks = {step + " exited zero": [x.rstrip() for x in files[step].splitlines()[-1:]] == [b"EXIT 0"]
              for step in VIEW_STEPS}
    checks.update({
        "FTDI attaches to the first USB slot on COM2": FTDI_COM2 in log,
        "initial 9600 FOSSIL line": row("VSTART", 9600),
        "set acknowledges 115200": (
            b"COM2 configured rate: 115200 bps (takes effect when the port is next updated)."
            in files["VSET"].splitlines()),
        "INT 14h CTS and empty transmitter": bool(status and int(status[1], 16) & 0x6010 == 0x6010),
        "FOSSIL still reports 9600 8N1": b"INFO E3" in files["VINFO"].splitlines(),
        "status and info preserve the override": row("VKEEP", 115200),
        "INT 14h initialization cancels the override": row("VEND", 4800),
        "no bytes on the USB serial socket": not wire,
    })
    return checks


def self_test(work):
    batch = view_batch()
    assert b"RDCUSERP /RATE COM2 115200" in batch
    assert batch.count(b"IF ERRORLEVEL 1 GOTO BAD") == len(VIEW_STEPS)
    view_files = dict.fromkeys(VIEW_STEPS, b"EXIT 0 \r\n")
    for step, rate in (("VSTART", 9600), ("VKEEP", 115200), ("VEND", 4800)):
        view_files[step] = b"COM2  present, open  FOSSIL  %d  0403:6001  FTDI\r\nEXIT 0\r\n" % rate
    view_files["VSET"] = (b"COM2 configured rate: 115200 bps (takes effect when the port is next updated)."
                          b"\r\nEXIT 0\r\n")
    view_files["VSTATUS"] = b"AX 6018 CF=0\r\nEXIT 0\r\n"
    view_files["VINFO"] = b"INFO E3\r\nEXIT 0\r\n"
    assert all(view_readings(FTDI_COM2, view_files, b"").values())
    view_files["VSTATUS"] = b"AX 6008 CF=0\r\nEXIT 0\r\n"
    assert not view_readings(FTDI_COM2, view_files, b"")["INT 14h CTS and empty transmitter"]
    ok = b"TX " + TX.hex().upper().encode("ascii") + b"\r\nRX " + RX.hex().upper().encode("ascii") + b"\r\nOK AH=60 CF=0\r\n"
    timeout = b"TX \r\nRX \r\nTIMEOUT AH=80 CF=0\r\n"
    carry_set = b"TX \r\nRX \r\nTIMEOUT AH=00 CF=1\r\n"
    no_error = b"TX \r\nRX \r\nTIMEOUT AH=00 CF=0\r\n"
    for leg in LEGS.values():
        off = leg == "ser-ms-xhci-noser"
        override = leg == "ser-fd-uhci-com3"
        com = 3 if override else 2
        boot = "" if off else "RDCUDOS: USB serial ports as COM%d COM%d" % (com, com + 1)
        log = "" if off else "dos: serial: FTDI 0403:6001 port 0 (COM%d)" % com
        files = ({"BIOS": timeout, "VEC": b"INT14 F000:E000\r\n",
                  "XFER": b"Device 2 VID 0403 PID 6001\r\n"} if off else
                 {"BIOS": ok, "FOSSIL": ok, "COM1": ok})
        wire = b"" if off else TX * (1 if override else 2)
        assert all(readings(leg, boot, log, files, wire, TX, off).values()), leg
        bad = dict(files, BIOS=b"TX B\r\nRX \r\nOK AH=00 CF=0\r\n")
        assert not all(readings(leg, boot, log, bad, wire, TX, off).values()), leg
        assert not all(readings(leg, boot, log, files, wire + b"?", TX, off).values()), leg
        if off:
            for reply in (timeout, carry_set):
                reply_files = dict(files, BIOS=reply)
                assert all(readings(leg, boot, log, reply_files, b"", TX, off).values()), reply
                assert not all(readings(leg, boot, log, reply_files, TX, TX, off).values()), reply
            assert not all(readings(leg, boot, log, dict(files, BIOS=no_error), b"", TX, off).values())
    stop = "dos: apm: the controllers stopped in 4 ms; kept 0"
    start = "dos: apm: the controllers started afresh: 1 in 6 ms"
    again = "\n".join((FTDI_COM2, stop, FTDI_COM2, start))
    ok2 = ok.replace(TX.hex().upper().encode("ascii"), TX2.hex().upper().encode("ascii"))
    ok2 = ok2.replace(RX.hex().upper().encode("ascii"), RX2.hex().upper().encode("ascii"))
    for leg in APM_LEGS.values():
        assert all(readings(leg, "", again, {"APM": ok + ok2}, TX + TX2, b"", False).values())
        assert not all(readings(leg, "", again, {"APM": ok * 2}, TX + TX2, b"", False).values())
        assert not all(readings(leg, "", again, {"APM": ok + ok2}, TX2 + TX, b"", False).values())
        for bad_log in (again.replace(stop, ""), again.replace(start, ""),
                        again.replace(FTDI_COM2, "", 1), again.replace(FTDI_COM2, "FTDI COM3")):
            assert not all(readings(leg, "", bad_log, {"APM": ok + ok2}, TX + TX2, b"", False).values())
        assert b"SERTEST S 1 > C:\\RDCU\\APM.TXT" in guest_batch(leg, False)
    from unittest.mock import Mock
    connection = Mock(recv=Mock(side_effect=[TX[:3], TX[3:] + TX2, b""]))
    peer = SerialSocket(connection, STOP_EXCHANGES)
    peer.exchange()
    assert [c.args[0] for c in connection.sendall.call_args_list] == [RX, RX2]
    assert peer.wire == TX + TX2 and not peer.extra and not peer.failed
    dispatch_test(timeout, ok + ok2, again, work)
    print("serrun: six synthetic legs, with bad reports and socket data rejected")
    return 0


class SerialSocket:
    def __init__(self, connection, exchanges=((TX, RX), (TX, RX))):
        self.connection = connection
        self.exchanges = iter(exchanges)
        self.wire = bytearray()
        self.extra = False
        self.failed = False
        self.stopping = False   # set just before QEMU is asked to quit
        self.thread = Thread(target=self.exchange)

    def exchange(self):
        # Only the fixed test lines can generate a reply, and there are at most two.
        pending = bytearray()
        expected = next(self.exchanges, None)
        try:
            while True:
                chunk = self.connection.recv(64)
                if not chunk:
                    return
                pending.extend(chunk)
                while b"\n" in pending and expected and not self.extra:
                    line, _, rest = pending.partition(b"\n")
                    pending = bytearray(rest)
                    if line + b"\n" != expected[0]:
                        self.extra = True
                    else:
                        self.wire.extend(expected[0])
                        self.connection.sendall(expected[1])
                        expected = next(self.exchanges, None)
                if pending and (not expected or not expected[0].startswith(pending)):
                    self.extra = True
                if self.extra:
                    pending.clear()
        except (ConnectionResetError, ConnectionAbortedError):
            # QEMU closes its end at quit; on Windows that can arrive as a reset.
            # Before the quit a reset means the device went away.
            if not self.stopping:
                self.failed = True
        except OSError:
            self.failed = True
        finally:
            if pending:
                self.extra = True


    def finish(self):
        self.thread.join(timeout=5)
        self.connection.close()
        self.thread.join(timeout=5)
        return not self.failed and not self.extra and not self.thread.is_alive()


def socket_args(listener, port):
    return ["-chardev", "socket,id=bridge,host=127.0.0.1,port=%d,server=off" % listener.getsockname()[1],
            "-device", "usb-serial,id=ft232,bus=hc0.0,port=%s,chardev=bridge" % port]


def guest_batch(leg, api09):
    ser = "C:\\RDCU\\SERTEST"
    out = " > C:\\RDCU\\"
    if leg == "ser-ms-xhci-noser":
        commands = [ser + " V" + out + "VEC.TXT", ser + " B 1" + out + "BIOS.TXT"]
        if api09:
            commands.append("C:\\RDCU\\RDCUXFER /LIST" + out + "XFER.TXT")
    elif leg in APM_LEGS.values():
        commands = [ser + " S 1" + out + "APM.TXT"]
    elif leg == "ser-fd-uhci-com3":
        commands = [ser + " B 2" + out + "BIOS.TXT"]
    else:
        commands = [ser + " B 1" + out + "BIOS.TXT", ser + " F 1" + out + "FOSSIL.TXT",
                    ser + " B 0" + out + "BIOS0.TXT"]
    return ("\r\n".join(["@ECHO OFF", *commands, "ECHO " + DONE]) + "\r\n").encode("ascii")


def run_guest(a, leg):
    # The build's synthetic checks do not require an emulator or disk dependencies.
    import hostrun as H
    import rdcukit

    apm = leg in APM_LEGS.values()
    view = leg in VIEW_LEGS.values()

    class Run(H.Run):
        def __init__(self):
            self.a = a
            self.a.winusb = False
            self.proc = self.q = None
            self.dir = Path(H.fresh_run_dir(a.run, [a.base, a.driver]))
            self.disk = str(self.dir / "disk.qcow2")
            self.e9 = self.dir / "e9.log"
            self.keyboard_pcap = self.dir / "kbd.pcap"
            self.keyboard_checks = []
            self.result = dict(system=a.system, hc=a.hc, leg=leg, checks={})

        def shot(self, label):
            # Read the screen for the verdict without saving typed content.
            return H.screen_text(self.q, str(self.dir / "poll.vga"))

        def prepare(self):
            driver = (a.driver / "RDCUDOS.SYS").read_bytes()
            if API13_PUBLIC_BLOCK in driver:
                minor = 13
            elif API12_PUBLIC_BLOCK in driver:
                minor = 12
            elif API11_PUBLIC_BLOCK in driver:
                minor = 11
            elif API10_PUBLIC_BLOCK in driver:
                minor = 10
            elif API09_PUBLIC_BLOCK in driver:
                minor = 9
            elif API08_PUBLIC_BLOCK in driver:
                minor = 8
            else:
                raise ValueError("driver has no supported API public block")
            if a.api_minor is not None and a.api_minor != minor:
                raise ValueError("driver publishes API 0.%d, expected 0.%d" % (minor, a.api_minor))
            if minor == 8 and a.api_minor is None and not a.allow_08:
                raise ValueError("API 0.8 requires --api-minor 8 or --allow-08")
            if view and minor < 10:
                raise ValueError("the serial view requires API 0.10")
            self.check_xfer = a.noser and minor >= 9
            if a.noser and not self.check_xfer:
                self.result["skipped"] = {XFER_CHECK: "requires an API 0.9 public block"}
            source = Path(__file__).with_name("sertest.asm")
            program = self.dir / "SERTEST.COM"
            subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", str(program), str(source)])
            config = H.config_sys(a.system, "raw").rstrip("\r\n")
            if a.noser:
                config += " /NOSER"
            elif a.com:
                config += " /COM:%d" % a.com
            system = H.SYSTEMS[a.system]
            files = {
                "/" + system["config"]: (config + "\r\n").encode("ascii"),
                "/" + system["autoexec"]: H.autoexec(a.system).encode("ascii"),
                "/RDCU/RDCUDOS.SYS": driver,
                "/RDCU/RDCUCORE.BIN": (a.driver / "RDCUCORE.BIN").read_bytes(),
                "/RDCU/SERTEST.COM": program.read_bytes(),
                "/RDCU/SERLEG.BAT": view_batch() if view else guest_batch(leg, self.check_xfer),
            }
            if self.check_xfer:
                files["/RDCU/RDCUXFER.EXE"] = (a.driver / "RDCUXFER.EXE").read_bytes()
            if view:
                files["/RDCU/RDCUSERP.EXE"] = (a.driver / "RDCUSERP.EXE").read_bytes()
            H.make_disk(a.base, self.disk, a.qemu)
            H.put_files(self.disk, files)

        def boot_and_read(self, listener):
            controller = {"uhci": "piix3-usb-uhci", "xhci": "qemu-xhci"}[a.hc]
            keyboard = "usb-kbd,id=kbd,bus=hc0.0,port=1"
            if not apm:
                keyboard += ",pcap=" + str(self.keyboard_pcap)
            cmd = [a.qemu, "-S", "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32",
                   "-vga", "std", "-display", "none", "-net", "none", "-parallel", "none",
                   "-serial", "file:" + str(self.dir / "com1.dat"),
                   "-drive", "file=%s,format=qcow2,if=ide,index=0" % self.disk, "-boot", "c",
                   "-debugcon", "file:" + str(self.e9),
                   "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
                   "-device", controller + ",id=hc0",
                   "-device", keyboard,
                   *socket_args(listener, 2)]
            if view:
                trace = subprocess.run([a.qemu, "-trace", "help"], capture_output=True, text=True)
                self.trace_event = next((event for event in trace.stdout.split()
                                         if event == "usb_serial_set_baud"), None)
                self.result["baud_trace"] = self.trace_event or "unavailable"
                if self.trace_event:
                    cmd += ["-trace", "enable=%s,file=%s" %
                            (self.trace_event, self.dir / "baud.trace")]
            H.smm_rule(cmd)
            checks = self.result["checks"]
            self.q = None
            serial = None
            screen = []
            with (self.dir / "qemu.out.txt").open("wb") as out:
                self.proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT)
                try:
                    connection, _ = listener.accept()
                    # The listener's accept time-out must not limit the exchange.
                    connection.settimeout(None)
                    serial = SerialSocket(connection, STOP_EXCHANGES) if apm else SerialSocket(connection)
                    serial.thread.start()
                    self.q = H.Qmp(a.port)
                    if apm:
                        # Wake a BIOS suspend while the command's screen is polled.
                        qmp_cmd = self.q.cmd

                        def cmd(name, **args):
                            if name == "pmemsave" and qmp_cmd("query-status")["status"] == "suspended":
                                qmp_cmd("system_wakeup")
                            return qmp_cmd(name, **args)

                        self.q.cmd = cmd
                    self.q.cmd("cont")
                    screen, checks["prompt after boot"] = self.wait_screen(H.MARK, 180, "boot")
                    if checks["prompt after boot"]:
                        self.typed("C:\\RDCU\\SERLEG.BAT", [DONE], "serial batch", usb=not apm,
                                   timeout=90 if apm else 60)
                finally:
                    if serial:
                        serial.stopping = True
                    if self.q:
                        try:
                            self.q.cmd("quit")
                        except (OSError, EOFError, RuntimeError):
                            pass
                        self.q.close()
                    try:
                        checks["QEMU stopped cleanly"] = self.proc.wait(timeout=15) == 0
                    except subprocess.TimeoutExpired:
                        checks["QEMU stopped cleanly"] = False
                        self.proc.kill()
                        self.proc.wait(timeout=15)
                    if serial:
                        checks["socket exchange completed"] = serial.finish()
            if self.q and not apm:
                self.check_keyboard()
            return "\n".join(screen), bytes(serial.wire) if serial else b""

        def go(self):
            self.prepare()
            with socket.socket() as listener:
                listener.bind(("127.0.0.1", 0))
                listener.listen(1)
                listener.settimeout(30)
                boot, wire = self.boot_and_read(listener)
            if view:
                files = {step: H.get_file(self.disk, "/RDCU/" + step + ".TXT") or b""
                         for step in VIEW_STEPS}
                self.result["checks"].update(view_readings(self.log_e9(), files, wire))
                self.result["view_output"] = {step: data.decode("ascii", "replace")
                                              for step, data in files.items()}
                if self.trace_event:
                    trace = (self.dir / "baud.trace").read_text(encoding="ascii", errors="replace")
                    rates = [int(rate) for rate in re.findall(
                        r"usb_serial_set_baud[^\r\n]*?\b(\d+)\s*(?:bps)?\s*$", trace, re.M)]
                    self.result["baud_trace_rates"] = rates
                    self.result["checks"]["trace sees the requested baud"] = any(
                        abs(rate - 115200) <= 1152 for rate in rates)
                return
            names = ("APM",) if apm else ("BIOS", "FOSSIL", "COM1", "VEC")
            if self.check_xfer:
                names += ("XFER",)
            # DOS opens the COM1 device for any name COM1.*, so that report is BIOS0.TXT.
            files = {name: H.get_file(self.disk, "/RDCU/" + ("BIOS0" if name == "COM1" else name) + ".TXT") or b""
                     for name in names}
            com1 = self.dir / "com1.dat"
            self.result["checks"].update(readings(leg, boot, self.log_e9(), files, wire,
                                                  com1.read_bytes() if com1.is_file() else b"", self.check_xfer))

    run = Run()
    try:
        run.go()
    except (OSError, EOFError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        run.result["checks"]["rig completed"] = False
        print("serrun: %s" % exc, file=sys.stderr)
    finally:
        # The USB capture and polling screen are needed only for the checks.
        for path in (run.keyboard_pcap, run.dir / "poll.vga"):
            if path.exists():
                path.unlink()
        (run.dir / "result.json").write_text(json.dumps(run.result, indent=1) + "\n", encoding="ascii")
    checks = run.result["checks"]
    print("%d of %d checks" % (sum(bool(v) for v in checks.values()), len(checks)))
    for label, passed in checks.items():
        if not passed:
            print("FAILED: " + label)
    for label, reason in run.result.get("skipped", {}).items():
        print("SKIPPED: %s (%s)" % (label, reason))
    H.print_failed_to_run(run.result)
    return 0 if checks and all(checks.values()) and not run.result.get("failed_to_run") else 1


def dispatch_test(timeout_report, apm_report, apm_log, work):
    from contextlib import ExitStack, nullcontext, redirect_stderr, redirect_stdout
    from io import StringIO
    from itertools import count
    from tempfile import TemporaryDirectory
    from types import ModuleType
    from unittest.mock import Mock, patch

    fat = ModuleType("pyfatfs.PyFatFS")
    fat.PyFatFS = None
    with patch.dict(sys.modules, {"pyfatfs": ModuleType("pyfatfs"), fat.__name__: fat}):
        import hostrun as H

    work.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="serrun-", dir=work) as folder:
        root = Path(folder)
        driver = root / "driver"
        driver.mkdir()
        (driver / "RDCUCORE.BIN").write_bytes(b"core")
        (driver / "RDCUXFER.EXE").write_bytes(b"tool")
        reports = {"BIOS": timeout_report, "VEC": b"INT14 F000:E000\r\n",
                   "XFER": b"Device 2 VID 0403 PID 6001\r\n"}
        for case, version in (("enabled", 13), ("serial exchange", 12), ("serial minor", 10), ("rejected 0.8", 8), ("pinned 0.8", 8), ("allowed 0.8", 8),
                              ("missing", 9),
                              ("exit error", 9), ("forced shutdown", 9),
                              ("apm", 9), ("missing tool", 9)):
            if case == "missing tool":
                (driver / "RDCUXFER.EXE").unlink()
            api09 = version >= 9 and case != "apm"
            (driver / "RDCUDOS.SYS").write_bytes(b"RDCB" + bytes((version, 0, 20, 0)))
            apm = case == "apm"
            leg = APM_LEGS["fd14", "xhci"] if apm else LEGS["msdos622", "xhci", True, None]
            args = argparse.Namespace(run=root / case, base=root / "base.img", driver=driver,
                                      system="fd14" if apm else "msdos622", hc="xhci", noser=not apm, com=None,
                                      qemu="qemu", port=4460, nasm="nasm",
                                      api_minor=8 if case == "pinned 0.8" else None,
                                      allow_08=case == "allowed 0.8")
            keys = []
            events = []

            def send_keys(*codes, hold_ms=None):
                keys.append(codes)
                stamp = time.time_ns() // 1000
                mod = 0
                for code in codes[:-1]:
                    mod |= 1 << H.KEY_MODIFIER[code]
                    events.append((stamp, (0xE0 + H.KEY_MODIFIER[code], True, mod)))
                usage = H.KEY_USAGE[codes[-1]]
                events.extend(((stamp, (usage, True, mod)), (stamp, (usage, False, mod))))
                for code in reversed(codes[:-1]):
                    mod &= ~(1 << H.KEY_MODIFIER[code])
                    events.append((stamp, (0xE0 + H.KEY_MODIFIER[code], False, mod)))

            qmp = Mock(reset_at=None, keys=send_keys)
            listener = Mock()
            listener.getsockname.return_value = ("127.0.0.1", 12345)
            chunks = [TX + TX2, b""] if apm else [b""]
            listener.accept.return_value = (Mock(recv=Mock(side_effect=chunks)), None)

            def screen(q, path):
                if keys and keys[-1] == ("ret",):
                    return [H.MARK, r"C:\>c:\rdcu\serleg.bat", DONE, "C:\\>"]
                return [H.MARK, "C:\\>"]

            with ExitStack() as stack:
                stack.enter_context(patch.dict(sys.modules, {"hostrun": H}))
                stack.enter_context(redirect_stdout(StringIO()))
                err = stack.enter_context(redirect_stderr(StringIO()))
                stack.enter_context(patch.object(socket, "socket",
                                                return_value=nullcontext(listener)))
                stack.enter_context(patch.object(subprocess, "check_call",
                                                 side_effect=lambda cmd: Path(cmd[4]).write_bytes(b"test")))
                qemu = stack.enter_context(patch.object(subprocess, "Popen"))
                proc = qemu.return_value
                proc.wait.return_value = 1 if case == "exit error" else 0
                if case == "forced shutdown":
                    proc.wait.side_effect = [subprocess.TimeoutExpired(args.qemu, 15), 0]
                guest_reports = (dict(reports, XFER=b"Device 1 VID 1234 PID 5678\r\n")
                                 if case == "missing" else reports)
                if apm:
                    guest_reports = {"APM": apm_report}
                    stack.enter_context(patch.object(H.Run, "log_e9", return_value=apm_log))
                for name, fake in (("Qmp", Mock(return_value=qmp)), ("make_disk", Mock()),
                                   ("put_files", Mock()), ("screen_text", screen),
                                   ("get_file", Mock(side_effect=lambda disk, path:
                                                     guest_reports.get(Path(path).stem))),
                                   ("key_reports", Mock(return_value=events))):
                    stack.enter_context(patch.object(H, name, fake))
                stack.enter_context(patch.object(H.time, "sleep", return_value=None))
                stack.enter_context(patch.object(H.time, "time_ns", side_effect=count(step=1000)))
                rc = run_guest(args, leg)
                result = json.loads((args.run / "result.json").read_text(encoding="ascii"))
                if case == "rejected 0.8":
                    assert rc == 1 and not qemu.called and not H.put_files.called, result
                    assert "--api-minor 8 or --allow-08" in err.getvalue(), err.getvalue()
                    continue
                if case == "missing tool":
                    assert rc == 1 and not qemu.called and not H.put_files.called, result
                    continue
                qemu.assert_called_once()
                assert keys and keys[-1] == ("ret",), (result, err.getvalue())
                assert result["checks"]["serial batch: on the screen"], result
                if apm:
                    assert rc == 0, result
                    assert not any("pcap=" in arg for arg in qemu.call_args.args[0])
                    H.key_reports.assert_not_called()
                    assert "serial batch: every key event from the USB keyboard" not in result["checks"]
                    continue
                assert result["checks"]["serial batch: every key event from the USB keyboard"], result
                files = H.put_files.call_args.args[1]
                assert (b"RDCUXFER /LIST" in files["/RDCU/SERLEG.BAT"]) == api09
                assert ("/RDCU/RDCUXFER.EXE" in files) == api09
                clean = case not in ("exit error", "forced shutdown")
                assert result["checks"]["QEMU stopped cleanly"] == clean, result
                if case == "forced shutdown":
                    proc.kill.assert_called_once_with()
                    assert proc.wait.call_count == 2
                else:
                    proc.kill.assert_not_called()
                assert rc == (0 if clean and case != "missing" else 1), result
                assert not result.get("failed_to_run"), result
                if api09:
                    assert result["checks"][XFER_CHECK] == (case != "missing"), result
                    assert XFER_CHECK not in result.get("skipped", {}), result
                else:
                    assert XFER_CHECK not in result["checks"], result
                    assert result["skipped"][XFER_CHECK], result
    print("serrun: USB and capture-free APM batch dispatch, API 0.8 admission, API 0.12 and 0.13 listings and QEMU shutdown verdicts")

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--self-test", action="store_true")
    p.add_argument("--work", type=Path, help="directory for self-test output")
    p.add_argument("--base", type=Path)
    p.add_argument("--driver", type=Path)
    p.add_argument("--run", type=Path)
    p.add_argument("--system", choices=("msdos622", "fd14"))
    p.add_argument("--hc", choices=("uhci", "xhci"))
    p.add_argument("--noser", action="store_true")
    p.add_argument("--apm", action="store_true", help="read serial before and after an APM suspend")
    p.add_argument("--view", action="store_true", help="read RDCUSERP and the INT 14h line")
    p.add_argument("--com", type=int, choices=(3,))
    p.add_argument("--qemu", default="qemu-system-i386")
    p.add_argument("--port", type=int, default=4460)
    p.add_argument("--nasm")
    p.add_argument("--api-minor", type=int, choices=(8, 9, 10, 11, 12, 13), help="require this API minor version")
    p.add_argument("--allow-08", action="store_true", help="also accept an API 0.8 driver")
    a = p.parse_args()
    if a.self_test:
        if a.work is None:
            p.error("--self-test requires --work")
        return self_test(a.work)
    if a.view:
        if a.apm or a.noser or a.com:
            p.error("--view requires the default serial ports and no suspend")
        leg = VIEW_LEGS.get((a.system, a.hc))
    elif a.apm:
        if a.noser or a.com:
            p.error("--apm requires the default serial ports")
        leg = APM_LEGS.get((a.system, a.hc))
    else:
        leg = LEGS.get((a.system, a.hc, a.noser, a.com))
    if not (leg and a.base and a.driver and a.run):
        p.error("choose a supported serial leg and supply --base, --driver and --run")
    return run_guest(a, leg)


if __name__ == "__main__":
    sys.exit(main())
