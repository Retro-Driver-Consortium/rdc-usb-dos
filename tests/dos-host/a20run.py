#!/usr/bin/env python3
"""a20run.py - A20OFF.COM (a20off.asm) run in a guest: A20 closed at 20 timer interrupts
while the BIOS has a USB keyboard to poll (docs/design/0066).

    python a20run.py --qemu DIR --nasm EXE --disk RAW --work DIR [--hc xhci,ehci,ohci,uhci]
                     [--driver VERSION] [--port N]

RAW is a DOS disk whose AUTOEXEC.BAT ends with the line RDCU-READY and which loads HIMEM.SYS
and, with --driver, the driver of that version with the report on port E9h; it is never
written. Each leg must show A20 closed before the interrupts with port 92h's bit set, closed after at
least 15 of the 20 (a call of DOS from the timer opens it), and the program's end. Test code, not a driver of this project; written new in rdc-usb-dos."""

import argparse
import os
import re
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import readrun  # noqa: E402

H = readrun.H
HC = {"xhci": "qemu-xhci", "ehci": "usb-ehci", "ohci": "pci-ohci", "uhci": "piix3-usb-uhci"}


def leg(a, hc):
    work = Path(a.work)
    disk, log = work / ("a20-%s.qcow2" % hc), work / ("a20-%s.log" % hc)
    for f in (disk, log):
        f.unlink(missing_ok=True)
    com = work / "A20OFF.COM"
    subprocess.run([a.nasm, "-f", "bin", "-o", str(com),
                    str(Path(__file__).resolve().parent / "a20off.asm")], check=True)
    H.QEMU_IMG = str(Path(a.qemu) / "qemu-img.exe")
    subprocess.run([H.QEMU_IMG, "create", "-q", "-f", "qcow2", "-b", os.path.abspath(a.disk),
                    "-F", "raw", str(disk)], check=True)
    H.put_files(str(disk), {"/A20OFF.COM": com.read_bytes()})
    p = subprocess.Popen(
        [str(Path(a.qemu) / "qemu-system-i386.exe"), "-machine", "pc,usb=off,smm=off", "-cpu", "pentium",
         "-m", "32", "-vga", "std", "-display", "none", "-net", "none", "-serial", "none",
         "-parallel", "none", "-debugcon", "file:" + str(log),
         "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
         "-drive", "file=%s,format=qcow2,if=none,id=hd0" % disk, "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0",
         "-device", "secondary-vga,id=vga1", "-device", HC[hc] + ",id=hc0",
         "-device", "usb-kbd,id=kbd,bus=hc0.0,display=vga1"])
    try:
        q = H.Qmp(a.port)

        def rows():
            return [x.strip() for x in H.screen_text(q, str(disk) + ".vga") if x.strip()]

        def until(what, limit):
            end = time.time() + limit
            while time.time() < end:
                r = rows()
                if what(r):
                    return r
                time.sleep(0.5)
            return rows()
        r = until(lambda r: any("RDCU-READY" in x for x in r) and r[-1].endswith(">"), 90)
        time.sleep(3)
        for ch in "cls\n\\a20off\n":
            for down in (True, False):
                q.cmd("input-send-event", events=[readrun.kev(x, down) for x in readrun.qcodes(ch)])
                time.sleep(0.06)
            if ch == "\n":
                time.sleep(1)
        r = until(lambda r: any("PROGRAM ENDED" in x for x in r), 20)
        said = log.read_bytes().decode("latin-1") if log.exists() else ""
        loaded = re.findall(r"RDC USB Driver for DOS (\S+)", said)
        ok = "A20 OFF BEFORE" in r and any(re.match(r"(1[5-9]|20) OF 20 TICKS LEFT", x) for x in r) and "PORT 92H SAYS ON" in r and "A20 PROGRAM ENDED" in r
        drv = any(a.driver in x for x in loaded) if a.driver else not loaded
        print("%s: %s | driver %s | %s" % (hc, "PASS" if ok and drv else "FAIL", loaded or "none", " / ".join(r[-5:])))
        q.cmd("quit")
        p.wait(20)
        return ok and drv
    finally:
        if p.poll() is None:
            p.kill()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--qemu", required=True)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--disk", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--hc", default="xhci,ehci,ohci,uhci")
    ap.add_argument("--driver", default="")
    ap.add_argument("--port", type=int, default=6500)
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    return 0 if all([leg(a, hc) for hc in a.hc.split(",")]) else 1


if __name__ == "__main__":
    sys.exit(main())
