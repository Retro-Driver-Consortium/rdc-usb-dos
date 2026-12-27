#!/usr/bin/env python3
"""Read and write a FAT stick on plain QEMU xHCI, with or without /NOROUTE.

The stick is plugged in after DOS starts from an overlay. --selfcheck
checks the CONFIG.SYS variants and FAT evidence checks without QEMU.
"""

import argparse
import json
from pathlib import Path
import re
import subprocess
import time

import hostrun as H


READ_DATA = H.gen_data(65536, 101)
WRITE_DATA = H.gen_data(65536, 102)
DONE = "PSW-IO-DONE"
BATCH = (
    "@ECHO OFF\r\n"
    "COPY /B %1\\IN.BIN C:\\RDCU\\BACK.BIN\r\n"
    "IF ERRORLEVEL 1 GOTO FAIL\r\n"
    "COPY /B C:\\RDCU\\SEND.BIN %1\\OUT.BIN\r\n"
    "IF ERRORLEVEL 1 GOTO FAIL\r\n"
    "ECHO " + DONE + "\r\n"
    "GOTO END\r\n"
    ":FAIL\r\n"
    "ECHO PSW-IO-FAILED\r\n"
    ":END\r\n"
)


def arguments(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--selfcheck", action="store_true")
    ap.add_argument("--system", choices=("msdos622", "fd14"))
    ap.add_argument("--mode", choices=("default", "noroute"))
    ap.add_argument("--base", type=Path)
    ap.add_argument("--driver", type=Path)
    ap.add_argument("--run", type=Path, required=True)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4871)
    a = ap.parse_args(argv)
    if not a.selfcheck and (not all((a.system, a.mode, a.base, a.driver))
                            or not 1 <= a.port <= 65535):
        ap.error("a guest run needs --system, --mode, --base, --driver and a valid port")
    return a


def config(system, mode):
    return H.config_sys(system, "raw").replace(
        "RDCUDOS.SYS\r\n", "RDCUDOS.SYS" + (" /NOROUTE" if mode == "noroute" else "") + "\r\n")


def drive_letter(log):
    match = re.search(r"dos: blk: disk\d+ part \d+ -> ([D-Z]):", log)
    return match[1] if match else None


def evidence(read_back, written):
    return {"DOS read the USB fixture byte for byte": read_back == READ_DATA,
            "DOS wrote the expected bytes to the USB stick": written == WRITE_DATA}


def xhci_writes(trace):
    return [int(offset, 16) for offset in re.findall(
        r"pci_cfg_write\s+.*?\b00:03\.0\s+@0x([\da-f]+)\b", trace, re.IGNORECASE)]


def selfcheck(run):
    run = Path(H.fresh_run_dir(run, []))
    for system in ("msdos622", "fd14"):
        default = config(system, "default")
        assert default.count("RDCUDOS.SYS\r\n") == 1 and "/NOROUTE" not in default
        assert config(system, "noroute").replace(" /NOROUTE\r\n", "\r\n") == default
    assert drive_letter("dos: blk: disk0 part 0 -> D:") == "D"
    assert drive_letter("dos: blk: disk0 part 0 -> C:") is None
    assert drive_letter("no disk") is None
    assert xhci_writes("pci_cfg_write qemu-xhci 00:03.0 @0xd8 <- 0x1") == [0xd8]
    assert BATCH.count("IF ERRORLEVEL 1 GOTO FAIL") == 2
    stick = run / "stick.img"
    H.make_vol(stick, 32, False, {"IN.BIN": READ_DATA}, "RDCUPSW")
    assert not any(evidence(None, H.get_vol(stick, "OUT.BIN")).values())
    H.put_vol(stick, {"OUT.BIN": WRITE_DATA})
    assert all(evidence(H.get_vol(stick, "IN.BIN"), H.get_vol(stick, "OUT.BIN")).values())
    assert not any(evidence(WRITE_DATA, READ_DATA).values())
    print("pswplain: both DOS configurations, letter detection and FAT evidence checks passed")


def wait_for(proc, timeout, check):
    end = time.monotonic() + timeout
    while proc.poll() is None and time.monotonic() < end:
        result = check()
        if result:
            return result
        time.sleep(0.25)
    return None


def reading(a):
    run = Path(H.fresh_run_dir(a.run, [a.base, a.driver]))
    disk, stick, log = (run / name for name in ("disk.qcow2", "stick.img", "e9.log"))
    screen = run / "screen.bin"
    checks = {}
    result = {"system": a.system, "mode": a.mode, "checks": checks}
    proc = qmp = None
    try:
        H.make_disk(a.base, str(disk), a.qemu)
        system = H.SYSTEMS[a.system]
        H.put_files(str(disk), {
            "/" + system["config"]: config(a.system, a.mode).encode("ascii"),
            "/" + system["autoexec"]: H.autoexec(a.system).encode("ascii"),
            "/RDCU/RDCUDOS.SYS": (a.driver / "RDCUDOS.SYS").read_bytes(),
            "/RDCU/RDCUCORE.BIN": (a.driver / "RDCUCORE.BIN").read_bytes(),
            "/RDCU/SEND.BIN": WRITE_DATA,
            "/RDCU/PSWIO.BAT": BATCH.encode("ascii"),
        })
        H.make_vol(stick, 32, False, {"IN.BIN": READ_DATA}, "RDCUPSW")
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=ide" % disk, "-boot", "c",
               "-device", "qemu-xhci,id=hc0,bus=pci.0,addr=0x3,p2=6,p3=4",
               "-drive", "file=%s,format=raw,if=none,id=stick" % stick,
               "-debugcon", "file:%s" % log, "-trace", "pci_cfg_write",
               "-D", str(run / "pci.log"),
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        result["qemu_args"] = cmd
        with (run / "qemu.out.txt").open("wb") as output:
            proc = subprocess.Popen(cmd, stdout=output, stderr=subprocess.STDOUT)
        (run / "qemu.pid").write_text(str(proc.pid) + "\n", encoding="ascii")
        qmp = H.Qmp(a.port)

        def screen_has(mark):
            return any(mark == row.strip() for row in H.screen_text(qmp, str(screen)))

        checks["DOS booted"] = bool(wait_for(proc, 180, lambda: screen_has(H.MARK)))
        if checks["DOS booted"]:
            result["pci"] = qmp.cmd("human-monitor-command", **{"command-line": "info pci"})
            start = log.stat().st_size
            qmp.cmd("device_add", driver="usb-storage", id="usb-stick", drive="stick", bus="hc0.0", port="5")
            letter = wait_for(proc, 60, lambda: drive_letter(
                log.read_bytes()[start:].decode("ascii", errors="replace")))
            result["drive"] = letter
            checks["hot-plugged xHCI stick received a DOS drive"] = bool(letter)
            if letter:
                H.type_text(qmp, "C:\\RDCU\\PSWIO %s:\n" % letter)
                checks["DOS completed both copies"] = wait_for(
                    proc, 120, lambda: DONE if screen_has(DONE) else
                    "failed" if screen_has("PSW-IO-FAILED") else None) == DONE
    except (OSError, RuntimeError, EOFError, subprocess.SubprocessError) as exc:
        result["error"] = str(exc)
    finally:
        if qmp:
            try:
                qmp.cmd("quit")
            except (EOFError, OSError, RuntimeError):
                pass
            qmp.f.close()
            qmp.close()
        if proc:
            try:
                proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                result["error"] = "QEMU did not stop cleanly"
        pci_trace = run / "pci.log"
        offsets = xhci_writes(pci_trace.read_text(encoding="ascii", errors="replace")) if pci_trace.exists() else []
        checks["PCI trace recorded xHCI writes"] = bool(offsets)
        checks["no xHCI routing register writes"] = not any(
            0xd0 <= offset < 0xd4 or 0xd8 <= offset < 0xdc for offset in offsets)
        if checks.get("DOS completed both copies"):
            checks.update(evidence(H.get_file(str(disk), "/RDCU/BACK.BIN"), H.get_vol(stick, "OUT.BIN")))
        result["passed"] = bool(checks) and all(checks.values()) and "error" not in result
        (run / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="ascii")
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    args = arguments()
    if args.selfcheck:
        selfcheck(args.run)
    else:
        raise SystemExit(reading(args))

