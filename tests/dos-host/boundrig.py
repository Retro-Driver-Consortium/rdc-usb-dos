#!/usr/bin/env python3
"""Build and check the disposable DOS work-bound guest fixtures (record 0002, section 4.47.10).

The build uses the objects and link response of a completed DOS test build.
It recompiles local source copies into a separate fixture directory.
The guest runners are hostrun.py (sweeps) and loadrun.py (failed INIT).
"""

import argparse
import os
from pathlib import Path, PureWindowsPath
import re
import struct
import subprocess
import tempfile
from types import SimpleNamespace

TYPES = {"uhci": "HCC_UHCI", "ohci": "HCC_OHCI", "ehci": "HCC_EHCI", "xhci": "HCC_XHCI"}
REPO = Path(__file__).resolve().parents[2]
TEST_OBJECTS = {"rdcuusb": "rdcuusbt.obj", "rdcuhcc": "rdcuhcct.obj"}

# rdcuhost.h, RdcuCtlBiosReturn. UHCI has no firmware notification protocol.
RELINQUISHED = {1, 2, 3}
BIOS_NO_PROTOCOL = 4
NOT_OWED = {7, 8}
BIOS_REFUSED = 9


def replace(source, old, new):
    if source.count(old) != 1:
        raise ValueError("fixture source anchor changed: " + old)
    return source.replace(old, new)


def fixture_sources(mode):
    dos = REPO / "src/dos"
    body = (dos / "rdcuusbc.c").read_text(encoding="ascii")
    hcc = (dos / "rdcuhcc.c").read_text(encoding="ascii")
    end = "    if (booted || usb_none) send_text(arg);"
    if mode == "sweep":
        hcc = replace(hcc, "        h->not_before = nb;\n", r"""        if (h->cancel == RDCU_CANCEL_NONE && h->work_last != RDCU_WORK_PARKED) {
            h->work_last = RDCU_WORK_PASS_DONE;
            nb = h->work_at;
        }
        h->not_before = nb;
""")
        body = replace(body, end, r"""    {
        static u32 reports;
        if (booted && arg == RDCU_TA_HOOK && shell && !(shell->poll_from & 0xFF) &&
            (ret & RDCU_TR_RAN) && w.state == W_IDLE && w.sweep_due && reports < 16) {
            reports++;
            rdcu_log("S2B irq0 sweeps ");
            rdcu_logu(w.sweeps);
            rdcu_log("\n");
        }
    }
""" + end)
    else:
        body = replace(body, end, """    if (booted && arg == RDCU_TA_BOOT && w.state == W_IDLE)
        ret |= RDCU_TR_NOUSB;
""" + end)
        anchor = "        if (h->work_last == RDCU_WORK_IDLE || unload || rdcu_ms() - t0 >= STOP_WORK_MS) break;"
        force = (r"""            if (h->type == %s) {
                h->work_last = RDCU_WORK_PARKED;
                rdcu_log("S2B injected ");
                rdcu_logx(h->bdf);
                rdcu_log("\n");
            }
""" % TYPES[mode] if mode in TYPES else "")
        hcc = replace(hcc, anchor, "        if (unload) {\n" + force + r"""            rdcu_log("S2B unload probe ");
            rdcu_logx(h->bdf);
            rdcu_log(h->work_last == RDCU_WORK_IDLE ? " idle\n" : " non-idle\n");
        }
""" + anchor)
        fence = "        h->bios_outcome = RDCU_BIOS_REFUSED;"
        hcc = replace(hcc, fence + "\n        h->state = HCC_STUCK;", fence + r"""
        if (unload) {
            if (!gone) {
                rdcu_log("S2B bus mastering ");
                rdcu_logx(h->bdf);
                rdcu_log(rdcu_pci_found(h->bdf, 4) & 4 ? " on\n" : " off\n");
            }
            rdcu_log("S2B bios ");
            rdcu_logx(h->bdf);
            rdcu_log(" skipped ");
            rdcu_logx(h->bios_outcome);
            rdcu_log("\n");
        }
        h->state = HCC_STUCK;""")
        result = "            h->bios_outcome = out;"
        hcc = replace(hcc, result, result + r"""
            rdcu_log("S2B bios ");
            rdcu_logx(h->bdf);
            rdcu_log(" ");
            rdcu_logx((u32)r);
            rdcu_log(" ");
            rdcu_logx(h->bios_outcome);
            rdcu_log("\n");""")
        before_destroy = ("            !h->dma_kept && !hcc_psw[i].state.Pending) {\n"
                          "            rdcu_cls_ctl(h, RDCU_NULL);\n")
        destroy = "            RdcuCtlDestroy(h->ctl);"
        hcc = replace(hcc, before_destroy + destroy, before_destroy + r"""            rdcu_log("S2B destroy ");
            rdcu_logx(h->bdf);
            rdcu_log("\n");
""" + destroy)
    return body, hcc


def fixture_hid_source():
    hid = (REPO / "src/dos/rdcuhid.c").read_text(encoding="ascii")
    anchor = "static int key_event_logged;\n"
    hid = replace(hid, anchor, anchor + """
/* Bypass the DOS log ring so a full ring cannot cut a counter update. */
static void fixture_hid_events(void)
{
    const char *prefix = "\\nS2B HID events ";
    u32 total = h.makes + h.breaks;
    int shift;
    while (*prefix) outb(0xE9, (u8)*prefix++);
    for (shift = 28; shift >= 0; shift -= 4)
        outb(0xE9, (u8)"0123456789ABCDEF"[(total >> shift) & 15]);
    outb(0xE9, '\\n');
}
""")
    hid = replace(hid, "    key_event_logged = 0;\n",
                  "    key_event_logged = 0;\n    fixture_hid_events();\n")
    return replace(hid, "        key_in(Events[i].Usage, brk);\n    }\n",
                   "        key_in(Events[i].Usage, brk);\n    }\n    if (Count) fixture_hid_events();\n")


def object_row(rows, basename):
    matches = []
    for i, row in enumerate(rows):
        fields = row.strip().split(None, 1)
        if len(fields) == 2 and fields[0].lower() == "file":
            path = fields[1].strip("'\"")
            if PureWindowsPath(path).name.lower() == basename:
                matches.append((i, path))
    if len(matches) != 1:
        why = "missing" if not matches else "duplicate"
        raise ValueError("coret.lnk: %s file row for %s (found %d, expected 1)" %
                         (why, basename, len(matches)))
    return matches[0]


def rewrite_response(response, objects):
    rows = response.splitlines()
    for basename in objects.values():
        i, _ = object_row(rows, basename)
        rows[i] = "file " + basename
    rows[1] = "name RDCUCORE.BIN"
    rows[3] = "option nodefaultlibs, quiet, map=core.map"
    return "\n".join(rows) + "\n"


def build_api(shell, requested):
    # 0.8 is the comparison profile; 0.11, 0.12 and the 0.13 default are the enabled profile.
    versions = re.findall(rb"RDCB([\x08\x0b\x0c\x0d])\x00\x14\x00", shell)
    if len(versions) != 1:
        raise ValueError("RDCUDOS.SYS must contain one API 0.8, 0.11, 0.12 or 0.13 public block")
    minor = versions[0][0]
    api = str(int(minor != 8))
    if requested is not None and requested != api:
        raise ValueError("--api disagrees with the supplied RDCUDOS.SYS (API 0.%d)" % minor)
    return api


def check_object_api(response, link_dir, api):
    _, name = object_row(response.splitlines(), "rdcuapid.obj")
    path = link_dir / name
    try:
        data = path.read_bytes()
    except OSError as e:
        raise ValueError("cannot read retained API object %s: %s" % (path, e)) from e
    # Both builds export rdcu_api_xfer_tick. The serial exchange builds export
    # rdcu_api_large_refuse (rdcuapid.c), which also uses the 0.9 host layout.
    if b"rdcu_api_xfer_tick" not in data:
        raise ValueError("cannot determine API of retained object %s" % path)
    minor = 12 if b"rdcu_api_large_refuse" in data else 8
    if str(int(minor == 12)) != api:
        raise ValueError("retained object %s uses API 0.%d but RDCUDOS.SYS uses API 0.%d" %
                         (path, minor, 12 if api == "1" else 8))


def build(a):
    shell = (a.driver / "RDCUDOS.SYS").read_bytes()
    api = build_api(shell, a.api)
    out = a.out.resolve()
    obj = a.obj.resolve()
    objects = dict(TEST_OBJECTS)
    if a.mode == "clean":
        objects["rdcuhid"] = "rdcuhid.obj"
    response = rewrite_response((obj / "coret.lnk").read_text(encoding="ascii"), objects)
    check_object_api(response, out, api)
    out.mkdir()
    kit = a.watcom.resolve()
    dos = REPO / "src/dos"
    cc = kit / "binnt64/wcc386.exe"
    link = kit / "binnt64/wlink.exe"
    env = dict(os.environ, WATCOM=str(kit), INCLUDE=str(kit / "h"), TEMP=str(out), TMP=str(out))
    flags = ["-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-wx", "-we", "-zp4", "-ei",
             "-DRDCU_ON_CONTRACT", "-DRDCU_TEST_BUILD", "-DRDCU_API_V09=" + api]
    includes = [out, dos, a.core / "src/include", a.core / "src/common",
                REPO / "src/common", REPO / "src/include"]
    body, hcc = fixture_sources(a.mode)
    units = {"rdcuusbc.c": body, "rdcuhcc.c": hcc,
             "rdcuusb.c": (dos / "rdcuusb.c").read_text(encoding="ascii")}
    if a.mode == "clean":
        class_dir = a.class_dir or a.core.resolve().with_name("rdc-usb-function-drivers")
        includes += [class_dir / "src/basic/hid", class_dir / "src/include",
                     class_dir / "src/common", REPO / "src/adapt"]
        units["rdcuhid.c"] = fixture_hid_source()
    for name, source in units.items():
        (out / name).write_text(source, encoding="ascii", newline="\r\n")
    for stem, basename in objects.items():
        subprocess.run([cc, *flags, *("-I" + str(p.resolve()) for p in includes),
                        "-fo=" + str(out / basename), str(out / (stem + ".c"))],
                       cwd=out, env=env, check=True)
    rsp = out / "core.lnk"
    rsp.write_text(response, encoding="ascii")
    subprocess.run([link, "@" + rsp.name], cwd=out, env=env, check=True)
    image = out / "RDCUCORE.BIN"
    data = image.read_bytes()
    pad = struct.unpack_from("<I", data, 8)[0] - 0x80004000 - len(data)
    if pad not in range(16) or b"S2B " not in data:
        raise ValueError("invalid fixture image")
    with image.open("ab") as f:
        f.write(bytes(pad))
    normal = a.driver / "RDCUCORE.BIN"
    if b"S2B " in normal.read_bytes():
        raise ValueError("fixture diagnostic found in the shipped image")
    (out / "RDCUDOS.SYS").write_bytes(shell)


def sweep_ok(log):
    counts = re.findall(r"^S2B irq0 sweeps (\d+)$", log, re.M)
    return len(counts) >= 2 and all(1 <= int(n) <= 2 for n in counts)


def bios_results(log):
    rows = re.findall(r"^S2B bios ([0-9A-F]+) (skipped|[0-9A-F]+) ([0-9A-F]+)\r?$", log, re.M)
    results = []
    for bdf, status, outcome in rows:
        row = {"bdf": bdf, "status": None if status == "skipped" else int(status, 16),
               "outcome": int(outcome, 16)}
        if row["outcome"] == BIOS_NO_PROTOCOL:
            row["outcome_text"] = "UHCI reset and halt without firmware notification"
        results.append(row)
    return results


def firmware_handback(returns):
    return bool(returns) and all(row["status"] == 0 and row["outcome"] in RELINQUISHED
                                 for row in returns)


def hid_event_count(log):
    prefix = "S2B HID events "
    total = None
    lines = log.split("\n")
    for line in lines[:-1]:
        line = line.removesuffix("\r")
        if line.startswith("S2B HID"):
            match = re.fullmatch(prefix + r"([0-9A-F]{8})", line)
            if match is None:
                return None
            count = int(match[1], 16)
            if (total is None and count != 0) or (total is not None and count <= total):
                return None
            total = count
        elif total is not None and re.fullmatch(r"dos: log: [0-9]+ line\(s\) cut, the buffer was full", line):
            return None
    tail = lines[-1]
    if tail and (prefix.startswith(tail) or tail.startswith("S2B HID")):
        return None
    return total


def bios_keyboard_evidence(before_log, after_log, seen, error):
    before = hid_event_count(before_log)
    after = hid_event_count(after_log) if after_log.startswith(before_log) else None
    return {
        "command_echo": seen, "monitor_error": error,
        "driver_key_events": after - before if before is not None and after is not None else None,
    }


def bios_keyboard_checks(keyboard):
    events = keyboard["driver_key_events"]
    return {
        "missing fixture HID event counter": events is not None,
        "no DOS response to the BIOS USB keyboard": keyboard["command_echo"],
        "the DOS driver handled the USB keyboard input": events in (None, 0),
    }


def unload_checks(log, n, injected, require_firmware=False):
    log = "\n".join(log.splitlines())
    probes = re.findall(r"^S2B unload probe ([0-9A-F]+) (idle|non-idle)$", log, re.M)
    injected_at = re.findall(r"^S2B injected ([0-9A-F]+)$", log, re.M)
    drops = re.findall(r"^S2B destroy ([0-9A-F]+)$", log, re.M)
    fences = re.findall(r"^S2B bus mastering ([0-9A-F]+) (on|off)$", log, re.M)
    idle = sorted(bdf for bdf, answer in probes if answer == "idle")
    kept = sorted(bdf for bdf, answer in probes if answer == "non-idle")
    bios = bios_results(log)
    returned = [row for row in bios if row["status"] is not None]
    skipped = [row for row in bios if row["status"] is None]
    clean_outcomes = RELINQUISHED | {BIOS_NO_PROTOCOL} | NOT_OWED
    verdict = {
        "single cancelled probe per controller": len(probes) == len(dict(probes)) == n,
        "non-idle replies only on injected controllers": len(kept) == int(injected) and kept == injected_at,
        "only idle controllers destroyed": sorted(drops) == idle,
        "successful BIOS return for each idle controller": sorted(row["bdf"] for row in returned) == idle
        and all(row["status"] == 0 and row["outcome"] in clean_outcomes for row in returned),
        "BIOS return skipped and refused for each kept controller": sorted(row["bdf"] for row in skipped) == kept
        and all(row["outcome"] == BIOS_REFUSED for row in skipped),
        "bus mastering disabled for the kept controller": sorted(fences) == [(bdf, "off") for bdf in kept],
        "expected XMS result": ("XMS block is kept, allocated and locked" in log) == injected,
        "expected halt and fence result": ("halted, fenced and kept" in log) == injected,
    }
    if require_firmware:
        verdict["firmware protocol hand-back"] = firmware_handback(returned)
    return verdict


def keyboard_runner_self_test(clean):
    import io
    import sys
    from contextlib import redirect_stdout
    from types import ModuleType
    from unittest.mock import patch

    try:
        import loadrun
    except ModuleNotFoundError as exc:
        if exc.name != "pyfatfs":
            raise
        # The simulation replaces disk I/O, so the build needs no FAT library.
        fat = ModuleType("pyfatfs.PyFatFS")
        fat.PyFatFS = None
        with patch.dict(sys.modules, {"pyfatfs": ModuleType("pyfatfs"), fat.__name__: fat}):
            import loadrun

    baseline = clean + "S2B HID events 00000000\nS2B HID events 00000002\n"
    expected = ["spc" if ch == " " else "ret" if ch == "\n" else ch
                for ch in "echo rdcu bios key ok\n"]
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        driver = root / "driver"
        driver.mkdir()
        (driver / "RDCUCORE.BIN").write_bytes(bytes(8) + struct.pack("<I", 0x8000400C))
        (driver / "RDCUDOS.SYS").write_bytes(b"")
        args = argparse.Namespace(driver=driver, base=None, qemu="qemu", system="msdos622",
                                  mem="raw", unwind="clean", quiet=False, cpu="pentium",
                                  hc="ohci", bios_usb_keyboard=True, wait=10, old=False)

        def run(name, boot_log=baseline, during="", late="", exit_code=0):
            inputs = []
            log = root / name / "e9.log"

            def start(cmd, **_):
                assert "usb-kbd,id=kbd,bus=hc0.0,port=1,display=usbkeys" in cmd
                log.write_text(boot_log, encoding="ascii", newline="\n")
                return SimpleNamespace(poll=lambda: None, wait=lambda **_: exit_code)

            def command(name, **kwargs):
                if name == "quit":
                    with log.open("a", encoding="ascii", newline="\n") as f:
                        f.write(late)
                else:
                    assert name == "input-send-event" and kwargs["device"] == "usbkeys"
                    event, = kwargs["events"]
                    assert event["type"] == "key" and event["data"]["key"]["type"] == "qcode"
                    inputs.append((event["data"]["key"]["data"], event["data"]["down"]))

            def screen(*_):
                rows = [loadrun.MARK, "not installed", "C:\\>"]
                if len(inputs) == len(expected) * 2:
                    rows.append("rdcu bios key ok")
                    with log.open("a", encoding="ascii", newline="\n") as f:
                        f.write(during)
                return rows

            monitor = SimpleNamespace(cmd=command, close=lambda: None)
            with patch.multiple(loadrun, make_disk=lambda _, disk, qemu: Path(disk).touch(),
                                put_files=lambda *_: None, Qmp=lambda _: monitor,
                                screen_text=screen), \
                 patch.object(loadrun.subprocess, "Popen", new=start), \
                 patch.object(loadrun.time, "sleep"), redirect_stdout(io.StringIO()):
                result = loadrun.run_case(args, work, name, 0)
            assert inputs == [(key, down) for key in expected for down in (True, False)], name
            assert result["bios_usb_keyboard"]["command_echo"], name
            return result

        result = run("unchanged")
        assert result["bios_usb_keyboard"]["passed"] and not result["failures"]
        counter_failure = "missing fixture HID event counter"
        input_failure = "the DOS driver handled the USB keyboard input"
        increase = "S2B HID events 00000005\n"
        for name, failure, output in (
                ("missing", counter_failure, {"boot_log": clean}),
                ("failed-capture", counter_failure, {"exit_code": 1}),
                ("increase", input_failure, {"during": increase}),
                ("late-increase", input_failure, {"late": increase}),
                ("cut", counter_failure, {"during": "dos: log: 1 line(s) cut, the buffer was full\n"}),
                ("partial", counter_failure, {"during": "S2B HID events 0000"}),
                ("short-line", counter_failure, {"during": "S2B HID events 0000\n"})):
            result = run(name, **output)
            assert not result["bios_usb_keyboard"]["passed"] and result["failures"] == [failure], name


def self_test():
    for minor in (8, 11, 12, 13):
        shell = b"RDCB" + bytes((minor, 0, 20, 0))
        api = str(int(minor != 8))
        assert build_api(shell, None) == api
        assert build_api(shell, api) == api
        for data, requested in ((shell, str(1 - int(api))), (b"", None), (shell * 2, None)):
            try:
                build_api(data, requested)
            except ValueError:
                pass
            else:
                raise AssertionError("accepted an inconsistent fixture API")
    good = "S2B irq0 sweeps 1\nS2B irq0 sweeps 2\n"
    assert sweep_ok(good)
    assert not sweep_ok(good.replace("sweeps 2", "sweeps 3"))
    assert not sweep_ok(good.splitlines()[0])
    header = ["format raw bin", "name old.bin", "option offset=0x80004000",
              "option nodefaultlibs, quiet, map=old.map"]
    for prefix, quote in (("obj\\dos\\", ""), ("obj/dos/", ""), ("obj with spaces/", "'")):
        files = ["file %s%s%s%s" % (quote, prefix, obj, quote) for obj in TEST_OBJECTS.values()]
        other = "file rdcufrmt.obj"
        rows = rewrite_response("\n".join(header + files + [other]), TEST_OBJECTS).splitlines()
        assert rows[4:] == ["file rdcuusbt.obj", "file rdcuhcct.obj", other]
        for i, basename in enumerate(TEST_OBJECTS.values()):
            for why, bad in (("missing", [files[1 - i]]), ("duplicate", files + [files[i]])):
                try:
                    rewrite_response("\n".join(header + bad), TEST_OBJECTS)
                except ValueError as e:
                    assert "coret.lnk: %s file row for %s" % (why, basename) in str(e)
                else:
                    raise AssertionError("accepted a %s row for %s" % (why, basename))
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        out = root / "fixture"
        retained = root / "rdcuapid.obj"
        response = "\n".join(header + ["file " + obj for obj in TEST_OBJECTS.values()] +
                             ["file '%s'" % retained])
        (root / "coret.lnk").write_text(response, encoding="ascii")
        for minor, shell_minor in ((8, 12), (12, 8)):
            data = b"rdcu_api_xfer_tick_"
            if minor == 12:
                data += b"\0rdcu_api_large_refuse_"
            retained.write_bytes(data)
            check_object_api(response, out, str(int(minor == 12)))
            (root / "RDCUDOS.SYS").write_bytes(b"RDCB" + bytes((shell_minor, 0, 20, 0)))
            try:
                build(SimpleNamespace(driver=root, obj=root, out=out, api=None, mode="sweep"))
            except ValueError as e:
                assert "uses API 0.%d but RDCUDOS.SYS uses API 0.%d" % (minor, shell_minor) in str(e)
                assert not out.exists()
            else:
                raise AssertionError("accepted mismatched driver and retained objects")
    clean = "S2B unload probe 20 idle\nS2B bios 20 0 1\nS2B destroy 20\n"
    mixed = ("S2B injected 2A\nS2B unload probe 2A non-idle\nS2B unload probe 18 idle\n"
             "S2B bios 18 0 4\nS2B destroy 18\nS2B bios 2A skipped 9\n"
             "S2B bus mastering 2A off\nhalted, fenced and kept\nXMS block is kept, allocated and locked\n")
    for outcome in (1, 2, 3):
        protocol = clean.replace("bios 20 0 1", "bios 20 0 %d" % outcome)
        assert all(unload_checks(protocol, 1, False, require_firmware=True).values())
    uhci = clean.replace("bios 20 0 1", "bios 20 0 4")
    assert bios_results(uhci)[0]["outcome_text"] == "UHCI reset and halt without firmware notification"
    assert all(unload_checks(uhci, 1, False).values())
    assert not unload_checks(uhci, 1, False, require_firmware=True)["firmware protocol hand-back"]

    baseline = clean + "S2B HID events 00000000\r\nS2B HID events 00000002\r\n"
    later = baseline + "another fixture line\n"
    keyboard = bios_keyboard_evidence(baseline, later, True, None)
    assert keyboard["driver_key_events"] == 0
    assert all(bios_keyboard_checks(keyboard).values())
    assert not all(bios_keyboard_checks(bios_keyboard_evidence(baseline, later, False, None)).values())
    keyboard = bios_keyboard_evidence(baseline, later + "S2B HID events 0000000A\r\n", True, None)
    assert keyboard["driver_key_events"] == 8
    assert not all(bios_keyboard_checks(keyboard).values())
    for before, after in ((clean, later), (baseline, clean), (clean, mixed)):
        keyboard = bios_keyboard_evidence(before, after, True, None)
        assert keyboard["driver_key_events"] is None
        assert not bios_keyboard_checks(keyboard)["missing fixture HID event counter"]
    for bad in ("S2B HID events 0000\n", "S2B HID events 00000005", "S2B HID events 00000001\n",
                "S2B HID events 0000000Z\n", "S2B HI"):
        assert hid_event_count(baseline + bad) is None
    limited = clean.replace("bios 20 0 1", "bios 20 0 8")
    assert all(unload_checks(limited, 1, False).values())
    assert not all(unload_checks(limited, 1, False, require_firmware=True).values())
    assert all(unload_checks(mixed.replace("\n", "\r\n"), 2, True).values())
    for line in mixed.splitlines(keepends=True):
        assert not all(unload_checks(mixed.replace(line, "", 1), 2, True).values())
    for extra in ("unload probe 2A idle", "destroy 2A", "bios 2A 0 1", "bios 18 0 4", "bus mastering 2A on"):
        assert not all(unload_checks(mixed + "S2B " + extra + "\n", 2, True).values())
    for failed in ("FFFFFFFA 1", "FFFFFFFA 5", "0 5", "0 6", "0 9", "skipped 9"):
        assert not all(unload_checks(clean.replace("bios 20 0 1", "bios 20 " + failed), 1, False).values())
    assert not all(unload_checks(mixed.replace("skipped 9", "skipped 0"), 2, True).values())
    for mode in ("sweep", "clean", *TYPES):
        body, hcc = fixture_sources(mode)
        assert "S2B " in body + hcc
        assert ('rdcu_log("S2B injected ")' in hcc) == (mode in TYPES)
    hid = fixture_hid_source()
    assert hid.count("fixture_hid_events();") == 2
    emitter = hid[hid.index("static void fixture_hid_events"):hid.index("static void key_out")]
    assert "outb(0xE9," in emitter and "rdcu_log" not in emitter
    keyboard_runner_self_test(clean)
    print("boundrig: API match, response rewrite, fixture sources and verdict checks passed")


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = p.add_subparsers(dest="action", required=True)
    make = sub.add_parser("build")
    make.add_argument("--mode", choices=("sweep", "clean", *TYPES), required=True)
    for name in ("out", "obj", "driver", "core", "watcom"):
        make.add_argument("--" + name, type=Path, required=True)
    make.add_argument("--class-dir", type=Path,
                      help="class headers for the clean fixture (default: sibling of --core)")
    make.add_argument("--api", choices=("0", "1"),
                      help="assert the API flag of the supplied build (default: read the shell)")
    check = sub.add_parser("sweep-log")
    check.add_argument("log", type=Path)
    sub.add_parser("self-test")
    a = p.parse_args()
    if a.action == "build":
        try:
            build(a)
        except ValueError as e:
            p.error(str(e))
    elif a.action == "self-test":
        self_test()
    elif not sweep_ok(a.log.read_text(encoding="ascii", errors="replace")):
        p.error("expected multiple bounded IRQ0 returns with immediately due work")


if __name__ == "__main__":
    main()
