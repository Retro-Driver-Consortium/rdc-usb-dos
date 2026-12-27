#!/usr/bin/env python3
"""Run one record 0045 guest leg with the usb-xfertest QEMU fixture.

Build the driver and RDCUXFER with Open Watcom and NASM. The default source
build publishes interface 0.9.

    powershell -ExecutionPolicy Bypass -File scripts/build.ps1 -Target src -CoreDir CORE -ClassDir CLASS

Supply its RDCUDOS.SYS and RDCUCORE.BIN directory via --driver, and pass
RDCUXFER.EXE and the separately built guest test XFERTST.EXE. See
docs/testing/dos-host-generic-transfers.md for the manual guest test build.

    python -B tests/dos-host/xferrun.py --system msdos622 --hc uhci
        --base DISK.IMG --driver OUTDIR --tool RDCUXFER.EXE
        --xfertst XFERTST.EXE --qemu CUSTOM-QEMU --run RUNDIR --port 4465
        --mem raw --cpu pentium

Requires Python 3 and pyfatfs. Put any QEMU runtime DLLs on PATH. If the
custom build has no qemu-img beside it, use a qemu-img on PATH or supply
--qemu-img. --dry prints the QEMU arguments and guest batch without creating
an overlay or starting the emulator. Test code, not a driver.
"""

import argparse
import json
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import time

import hostrun


CONTROLLERS = {
    "uhci": ("piix3-usb-uhci,id=hc0", "1", "2.1", "2.2"),
    "ohci": ("pci-ohci,id=hc0", "1", "2", "3"),
    "ehci": ("ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on", "1", "3", "4"),
    "xhci": ("qemu-xhci,id=hc0", "1", "2", "3"),
}
OUT_DATA = bytes((i * 13 + 7) & 255 for i in range(300))
COPY_DATA = hostrun.gen_data(32768, 41)
STICK_LABEL = "XFRSTICK"
DATA_MAX = 65536
TOOL = {
    "LIST": "/LIST",
    "RESET": "/CTRL %XTID% 40h 8 0 0 0",
    "CTRL": "/CTRL %XTID% 80h 6 100h 0 18",
    "IN": "/IN %XTID% 81h 100",
    "OUT": "/OUT %XTID% 02h OUT.BIN",
    "ARM": "/CTRL %XTID% 40h 4 1 0 0",
    "WARM": "/IN %XTID% 81h 16",
    "CLEAR": "/CLEAR %XTID% 81h",
    "QUEUE": "/QUEUE %XTID% 81h 64 8 12",
    "BENCH": "/BENCH %XTID% 81h 1024 8 200",
}
CHECKS = [
    "find-device ident-size ident-eligible open-stale open open-owned renew",
    "vendor-in vendor-out vendor-echo control-no-data control-count descriptor-device "
    "descriptor-config descriptor-string get-status get-config control-forbidden "
    "control-bad-field control-too-long control-timeout-field control-timeout-limit",
    "bulk-ident-limit bulk-reset-stream bulk-in-100 bulk-short bulk-odd bulk-out-zero bulk-out-300 "
    "bulk-out-stats bulk-out-max bulk-in-max bulk-max-stats",
    "interrupt-five interrupt-nak interrupt-arm-halt interrupt-stall interrupt-reset interrupt-after-reset "
    "interrupt-sixteen interrupt-sixty-four",
    "halt-arm-in halt-first-in halt-stall-in halt-reset-in halt-read-again halt-arm-out "
    "halt-stall-out halt-reset-out halt-write-again reset-with-ticket reset-ticket-collected",
    "nak-forever timeout-pending timeout-terminal cancel-request cancel-terminal timeout-recovery",
    "readq-reset-stream readq-depth-eight readq-oldest readq-64-ordered readq-short "
    "readq-arm-halt readq-before-halt readq-stall readq-cancelled-tail readq-after-halt "
    "readq-clear-halt readq-refill",
    "bench-reset-stream bench-in-depth-1 bench-in-depth-1-stats bench-in-depth-8 "
    "bench-in-depth-8-stats bench-out-depth-8 bench-out-stats",
    "lease-default-open lease-default-expired lease-reopen lease-120-open lease-120-alive lease-close lease-closed",
    "close reopen",
    "unplug-ident unplug-ready-and-pending unplug-key unplug-absent unplug-unpublished unplug-pending-nodev "
    "unplug-first-ready unplug-second-ready unplug-retired replug-key replug-ident "
    "replug-old-handle replug-open replug-read",
    "refusal-tree storage-denied class-denied class-io-open class-io-arm class-io-in-flight "
    "class-io-copy class-io-still-pending class-io-cancelled class-io-disarm",
]


def config(system, mem, nohid=False):
    text = hostrun.config_sys(system, mem)
    return text.replace("RDCUDOS.SYS\r\n", "RDCUDOS.SYS /NOHID\r\n") if nohid else text


def batch(system, nohid=False):
    test = "XFERTST.EXE all /NOHID" if nohid else "XFERTST.EXE all"
    lines = [
        r"C:",
        r"CD \RDCU",
        f"{test} > XFERTST.TXT",
        "IF ERRORLEVEL 1 ECHO XFERTST>> ERRORS.TXT",
        "SET XTID=",
        "CALL XFERID.BAT",
    ]
    for name, command in TOOL.items():
        lines.extend([
            f"RDCUXFER.EXE {command} > {name}.TXT",
            f"IF ERRORLEVEL 1 ECHO {name}>> ERRORS.TXT",
        ])
    if nohid:
        lines.extend([
            "SET KBID=",
            "CALL KBDID.BAT",
            'IF "%KBID%"=="" GOTO XFRDONE',
            "RDCUXFER.EXE /CTRL %KBID% A1h 1 100h 0 8 > KBDIN.TXT",
            "IF ERRORLEVEL 1 ECHO KBDIN>> ERRORS.TXT",
            ":XFRDONE",
        ])
    lines.append("ECHO XFER-RUN-DONE")
    return hostrun.autoexec(system) + "\r\n".join(lines) + "\r\n"


def fixture(hc):
    return dict(driver="usb-xfertest", id="xt", bus="hc0.0", port=CONTROLLERS[hc][3])


def qemu_args(a, directory):
    controller, keyboard, storage, vendor = CONTROLLERS[a.hc]
    machine = "pc,usb=off,smm=off" if a.hc == "xhci" else "pc,usb=off"
    cmd = [a.qemu, "-machine", machine, "-cpu", a.cpu, "-m", "32",
           "-vga", "std", "-display", "none", "-net", "none", "-serial", "none",
           "-parallel", "none", "-debugcon", f"file:{directory / 'e9.log'}",
           "-qmp", f"tcp:127.0.0.1:{a.port},server=on,wait=off",
           "-drive", f"file={directory / 'disk.qcow2'},format=qcow2,if=none,id=hd0",
           "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
           "-device", "secondary-vga,id=usbkeys", "-device", controller]
    if a.hc == "uhci":
        cmd += ["-device", "usb-hub,id=hub,bus=hc0.0,port=2"]
    if a.hc == "ehci":
        # usb-kbd is full speed and needs a companion on this model.
        cmd += ["-device", "ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on"]
    cmd += ["-device", f"usb-kbd,id=kbd,bus=hc0.0,port={keyboard},display=usbkeys",
            "-drive", f"if=none,id=stick,format=raw,file={directory / 'stick.img'}",
            "-device", f"usb-storage,id=stk,drive=stick,bus=hc0.0,port={storage}",
            "-device", f"usb-xfertest,id=xt,bus=hc0.0,port={vendor}"]
    return cmd


def image_tool(a):
    binary = Path(shutil.which(a.qemu) or a.qemu)
    if a.qemu_img:
        return a.qemu_img
    for name in ("qemu-img", "qemu-img.exe"):
        neighbor = binary.resolve().with_name(name)
        if neighbor.is_file():
            return str(neighbor)
    image = shutil.which("qemu-img")
    if image:
        return str(Path(image).resolve())
    raise RuntimeError("qemu-img is required beside QEMU, on PATH, or via --qemu-img")


def prepare(a, disk, stick):
    hostrun.make_vol(str(stick), 32, False, {}, STICK_LABEL)
    # make_disk takes the directory of its tool argument and uses qemu-img
    # there for overlay creation and the later FAT reads.
    hostrun.make_disk(a.base, str(disk), image_tool(a))
    system = hostrun.SYSTEMS[a.system]
    files = {
        "/" + system["config"]: config(a.system, a.mem, a.nohid).encode("ascii"),
        "/" + system["autoexec"]: batch(a.system, a.nohid).encode("ascii"),
        "/RDCU/RDCUDOS.SYS": (Path(a.driver) / "RDCUDOS.SYS").read_bytes(),
        "/RDCU/RDCUCORE.BIN": (Path(a.driver) / "RDCUCORE.BIN").read_bytes(),
        "/RDCU/RDCUXFER.EXE": Path(a.tool).read_bytes(),
        "/RDCU/XFERTST.EXE": Path(a.xfertst).read_bytes(),
        "/RDCU/OUT.BIN": OUT_DATA,
        "/RDCU/XFERCOPY.BIN": COPY_DATA,
        "/RDCU/XFERID.BAT": b"@REM XFERTST writes this after the readings\r\n",
    }
    for name in (*TOOL, "XFERTST", "ERRORS"):
        files[f"/RDCU/{name}.TXT"] = b""
    if a.nohid:
        files["/RDCU/KBDID.BAT"] = b"@REM XFERTST writes the keyboard's tree ID\r\n"
        files["/RDCU/KBDIN.TXT"] = b""
    hostrun.put_files(str(disk), files)


def log_text(path):
    try:
        return path.read_bytes().decode("ascii", "replace")
    except FileNotFoundError:
        return ""


def wait_until(proc, timeout, test):
    end = time.monotonic() + timeout
    while time.monotonic() < end and proc.poll() is None:
        if test():
            return True
        time.sleep(0.2)
    return False


def run_guest(a, directory, cmd, result):
    e9 = directory / "e9.log"
    vga = str(directory / "screen.vga")
    failures = result["failures"]
    screens = result["screens"]
    qmp = None
    with (directory / "qemu.out.txt").open("wb") as output:
        proc = subprocess.Popen(cmd, stdout=output, stderr=subprocess.STDOUT)
        try:
            qmp = hostrun.Qmp(a.port)
            result["usb_before"] = qmp.cmd("human-monitor-command", **{"command-line": "info usb"})
            done = False

            def reached(marker):
                nonlocal done
                rows = hostrun.screen_text(qmp, vga)
                done = any(row.strip() == "XFER-RUN-DONE" for row in rows)
                if done or marker in log_text(e9).splitlines():
                    screens[marker] = rows
                    return True
                return False

            for marker, action in (("UNPLUG-NOW", "device_del"), ("REPLUG-NOW", "device_add")):
                if not wait_until(proc, 420 if action == "device_del" else 70, lambda: reached(marker)) or done:
                    failures.append(f"guest did not reach {marker}")
                    break
                if action == "device_del":
                    qmp.cmd(action, id="xt")
                    if not wait_until(proc, 10, lambda: "Transfer Test Device" not in
                                      qmp.cmd("human-monitor-command", **{"command-line": "info usb"})):
                        failures.append("QMP did not detach xt")
                else:
                    qmp.cmd(action, **fixture(a.hc))
                result["events"].append(marker)
                qmp.keys("spc")

            def finished():
                rows = hostrun.screen_text(qmp, vga)
                if any(row.strip() == "XFER-RUN-DONE" for row in rows):
                    screens["done"] = rows
                    return True
                return False

            if not wait_until(proc, 180, finished):
                failures.append("guest batch did not finish")
            screens["last"] = hostrun.screen_text(qmp, vga)
            result["usb_after"] = qmp.cmd("human-monitor-command", **{"command-line": "info usb"})
        finally:
            if qmp:
                try:
                    qmp.cmd("quit")
                except (EOFError, OSError, RuntimeError):
                    pass
                qmp.f.close()
                qmp.close()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=10)
    result["debugcon"] = log_text(e9)


def parse_guest(files, hc, failures):
    lines = files.get("XFERTST.TXT", "").splitlines()
    ok = [line[3:] for line in lines if line.startswith("OK ")]
    bad = [line for line in lines if line.startswith("FAIL ")]
    skipped = {line[5:] for line in lines if line.startswith("SKIP ")}
    copy_diagnostics = [line for line in lines if line.startswith("COPY ")]
    for line in bad:
        if line.startswith("FAIL class-io-copy:") and copy_diagnostics:
            line += " | " + " | ".join(copy_diagnostics)
        failures.append(line)
    summary = [line for line in lines if line.startswith("XFERTST: done")]
    if summary != [f"XFERTST: done {len(ok)} ok {len(bad)} fail"]:
        failures.append("missing or inconsistent XFERTST summary")
    if [line for line in lines if line.startswith("CASE ")] != [f"CASE {i}" for i in range(1, 13)]:
        failures.append("XFERTST did not report all twelve cases")
    allowed_skips = {"four-opens"}
    if "interface-09" not in ok:
        allowed_skips.update(("readq", "bench"))
    required = {"interface-09", "allocate-64k", "tool-id", "bulk-over-limit"}
    bulk = [re.fullmatch(r"BULK max_transfer=(\d+) length=(\d+)", line)
            for line in lines if line.startswith("BULK ")]
    if len(bulk) != 1 or not bulk[0]:
        failures.append("missing or invalid guest bulk limit report")
    else:
        limit, length = map(int, bulk[0].groups())
        if limit <= 0 or length != min(limit, DATA_MAX):
            failures.append(f"incorrect guest bulk length {length} for limit {limit}")
        if limit >= DATA_MAX:
            allowed_skips.add("bulk-over-limit")
            required.remove("bulk-over-limit")
            if "bulk-over-limit" not in skipped or "bulk-over-limit" in ok:
                failures.append("guest did not skip the unrepresentable over-limit transfer")
    long_interrupt = [re.fullmatch(r"INTLONG72 status (\d+) actual (\d+)", line)
                      for line in lines if line.startswith("INTLONG72")]
    if len(long_interrupt) != 1 or not long_interrupt[0]:
        failures.append("missing or invalid guest 72-byte interrupt report")
    else:
        status, actual = map(int, long_interrupt[0].groups())
        if (status, actual) != (0, 72):
            failures.append(f"guest 72-byte interrupt read on {hc}: expected status 0 actual 72, "
                            f"got status {status} actual {actual}")
    if skipped - allowed_skips:
        failures.append("unexpected skips: " + ", ".join(sorted(skipped - allowed_skips)))
    accepted_skips = skipped & allowed_skips
    for i, checks in enumerate(CHECKS, 1):
        names = checks.split()
        if (i == 7 and "readq" in accepted_skips) or (i == 8 and "bench" in accepted_skips):
            names = names[:1]
        required.update(names)
    missing = required.difference(ok)
    if missing:
        failures.append("missing successful guest checks: " + ", ".join(sorted(missing)))
    if ok.count("case-open") != 9 or ok.count("case-close") != 11:
        # Cases 1 and 12 open internally, case 9 closes internally.
        failures.append("missing successful case open or close")
    speed = {"uhci": 1, "ohci": 1, "ehci": 2, "xhci": 2}[hc]
    device = re.search(r"^DEVICE id (\d+) speed (\d+) depth (\d+) port (\d+) parent (\d+)$",
                       files.get("XFERTST.TXT", ""), re.MULTILINE)
    if not device or int(device[2]) != speed:
        failures.append(f"guest did not report the expected USB speed {speed}")
    if "bench" not in accepted_skips:
        for direction, depth in (("in", 1), ("in", 8), ("out", 8)):
            pattern = rf"BENCH {direction} depth {depth}: 200 transfers, 204800 bytes, [1-9]\d* ms"
            if not any(re.fullmatch(pattern, line) for line in lines):
                failures.append(f"missing guest benchmark totals for {direction} at depth {depth}")
    return skipped


def hex_data(text):
    return bytes(int(byte, 16) for line in text.splitlines()
                 if re.fullmatch(r"[0-9A-F]{2}(?: [0-9A-F]{2})*", line)
                 for byte in line.split())


def pattern(start, size):
    return bytes((i * 13 + 7) & 255 for i in range(start, start + size))


def judge_nohid(files, failures):
    if "OK keyboard-id" not in files.get("XFERTST.TXT", "").splitlines():
        failures.append("XFERTST did not find the unbound boot keyboard in the USB tree")
    if re.search(r"^Device \d+ VID 0627 PID 0001$", files.get("LIST.TXT", ""), re.MULTILINE):
        failures.append("LIST.TXT: boot keyboard appears in the eligible-device list")
    # OPEN must fail before the tool prints the device header or any report bytes.
    if ("KBDIN" not in files.get("ERRORS.TXT", "").split() or
            files.get("KBDIN.TXT", "").splitlines() != ["USB request failed (status 8, detail 0)"]):
        failures.append("KBDIN.TXT: expected only a DENIED diagnostic and a failed exit status")


def judge_tool(files, hc, skipped, failures):
    errors = set(files.get("ERRORS.TXT", "").split())
    if "OK interface-09" in files.get("XFERTST.TXT", "").splitlines():
        skipped = skipped - {"readq", "bench"}
    for name in TOOL:
        skip = {"QUEUE": "readq", "BENCH": "bench"}.get(name)
        tool_text = files.get(f"{name}.TXT", "")
        if skip in skipped:
            if name not in errors or "USB request failed (status 14, detail 0)" not in tool_text:
                failures.append(f"{name}: expected UNSUPPORTED as reported by XFERTST")
        elif skip and re.search(r"USB request failed \(status 14, detail \d+\)", tool_text):
            failures.append(f"{name}: tool reported UNSUPPORTED")
        elif name in errors:
            failures.append(f"{name}: tool exited with an error")
    if "XFERTST" in errors:
        failures.append("XFERTST exited with an error")

    def expect(name, condition, description):
        if not condition:
            failures.append(f"{name}.TXT: {description}")

    def output(name):
        return files.get(f"{name}.TXT", "")

    ids = re.findall(r"^Device (\d+) VID 46F4 PID 00B6$", output("LIST"), re.MULTILINE)
    expect("LIST", len(ids) == 1, "expected the fixture in the eligible-device list")
    for name in TOOL:
        if name != "LIST" and ids:
            expect(name, f"Device {ids[0]} VID 46F4 PID 00B6" in output(name).splitlines(),
                   "fixture ID does not match LIST")
    bcd = "10 01" if hc in ("uhci", "ohci") else "00 02"
    desc = bytes.fromhex(f"12 01 {bcd} 00 00 00 40 F4 46 B6 00 00 01 01 02 03 01")
    for name, payload in (("CTRL", desc), ("IN", pattern(0, 100)), ("WARM", pattern(100, 16))):
        expect(name, hex_data(output(name)) == payload, "wrong hex payload")
        expect(name, f"{len(payload)} bytes transferred" in output(name).splitlines(), "wrong byte count")
    for name, size in (("RESET", 0), ("ARM", 0), ("OUT", 300)):
        expect(name, f"{size} bytes transferred" in output(name).splitlines(), "wrong byte count")
    expect("CLEAR", "Endpoint halt cleared" in output("CLEAR").splitlines(), "clear-halt confirmation missing")
    if "readq" not in skipped:
        expect("QUEUE", hex_data(output("QUEUE")) == pattern(116, 768), "wrong queued payload")
        counts = re.findall(r"^(\d+) bytes transferred$", output("QUEUE"), re.MULTILINE)
        expect("QUEUE", counts == ["64"] * 12 + ["768"], "wrong per-read or total byte count")
    if "bench" not in skipped:
        depths = re.findall(r"^200 transfers, 204800 bytes, [1-9]\d* ms, peak depth ([1-8])$",
                            output("BENCH"), re.MULTILINE)
        expect("BENCH", bool(depths), "wrong totals, elapsed time or peak depth")
        if depths and hc in CONTROLLERS:
            expect("BENCH", all(int(depth) >= 2 for depth in depths),
                   f"{hc.upper()} requires a peak depth of at least 2")


def read_results(disk, stick, result, nohid=False):
    files = result["files"]
    failures = result["failures"]
    names = (*TOOL, "XFERTST", "ERRORS")
    if nohid:
        names += ("KBDIN",)
    for name in names:
        filename = f"{name}.TXT"
        data = hostrun.get_file(str(disk), f"/RDCU/{filename}")
        if data is None:
            failures.append(f"missing {filename}")
        else:
            files[filename] = data.decode("ascii", "replace").replace("\r\n", "\n").rstrip("\x1a")
    skipped = parse_guest(files, result["hc"], failures)
    result["class_copy_diagnostics"] = [line for line in files.get("XFERTST.TXT", "").splitlines()
                                        if line.startswith("COPY ")]
    result["skipped"] = sorted(skipped)
    judge_tool(files, result["hc"], skipped, failures)
    if nohid:
        judge_nohid(files, failures)
    copied = hostrun.get_vol(str(stick), "XFERCOPY.BIN")
    result["class_copy_bytes"] = len(copied) if copied is not None else None
    if copied != COPY_DATA:
        detail = " | ".join(result["class_copy_diagnostics"]) or "no guest copy diagnostic"
        failures.append(f"USB stick does not contain the expected copy | {detail}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--system", required=True, choices=("msdos622", "fd14"))
    ap.add_argument("--hc", required=True, choices=CONTROLLERS)
    ap.add_argument("--base", required=True, help="installed raw DOS disk image")
    ap.add_argument("--driver", required=True, help="directory with the native 0.9 shell and core")
    ap.add_argument("--tool", required=True, help="RDCUXFER.EXE")
    ap.add_argument("--xfertst", required=True, help="XFERTST.EXE")
    ap.add_argument("--qemu", required=True, help="custom QEMU with usb-xfertest")
    ap.add_argument("--qemu-img", help="qemu-img in a QEMU tools directory")
    ap.add_argument("--run", required=True, help="new or empty run directory")
    ap.add_argument("--port", type=int, default=4465)
    ap.add_argument("--mem", choices=("raw", "vcpi"), default="raw")
    ap.add_argument("--cpu", choices=("pentium",), default="pentium")
    ap.add_argument("--nohid", action="store_true", help="load /NOHID and check boot keyboard transfer refusal")
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()
    if not 1 <= a.port <= 65535:
        ap.error("--port must be in 1..65535")
    directory = Path(a.run).resolve()
    cmd = qemu_args(a, directory)
    command = subprocess.list2cmdline(cmd) if sys.platform == "win32" else shlex.join(cmd)
    if a.dry:
        print(command)
        if a.nohid:
            print(config(a.system, a.mem, a.nohid).replace("\r\n", "\n"), end="")
        print(batch(a.system, a.nohid).replace("\r\n", "\n"), end="")
        return 0

    hostrun.fresh_run_dir(directory, [a.base, a.driver, a.tool, a.xfertst, a.qemu, a.qemu_img])
    disk = directory / "disk.qcow2"
    stick = directory / "stick.img"
    result = {"system": a.system, "hc": a.hc, "mem": a.mem, "cpu": a.cpu, "qemu_cmd": cmd,
              "fixture": fixture(a.hc), "events": [], "screens": {}, "files": {}, "failures": []}
    if a.nohid:
        result["nohid"] = True
    (directory / "qemu.cmd.txt").write_text(command + "\n", encoding="ascii")
    (directory / "autoexec.bat").write_bytes(batch(a.system, a.nohid).encode("ascii"))
    try:
        prepare(a, disk, stick)
        try:
            run_guest(a, directory, cmd, result)
        except (OSError, EOFError, RuntimeError, subprocess.SubprocessError) as e:
            result["failures"].append(f"QEMU: {e}")
        read_results(disk, stick, result, a.nohid)
    except Exception as e:
        result["failures"].append(f"{type(e).__name__}: {e}")
    finally:
        (directory / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="ascii")
    for why in result["failures"]:
        print(why if why.startswith("FAIL ") else f"FAIL {why}")
    print(directory / "result.json")
    return int(bool(result["failures"]))


if __name__ == "__main__":
    sys.exit(main())

