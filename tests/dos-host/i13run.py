#!/usr/bin/env python3
"""i13run.py - one reading of the flags INT 13h comes back with under the DOS driver, in
QEMU (design record 0013, section 3.2).

Test code, not a driver of this project. It uses fnrun.py's Fn and hostrun.py's helpers
(beside this file): a qcow2 overlay over an installed DOS guest's disk (only read), with
IRET13.SYS (iret13.asm) loaded before RDCUDOS.SYS and I13FLAG.COM (i13flag.asm) run at the
prompt, its output redirected to a file that is read back from the overlay after QEMU is
stopped. The machine is fnrun.py's: piix3-usb-uhci, a usb-kbd, a stick the BIOS numbers.
--no-driver: the same without RDCUDOS.SYS, what the BIOS and IRET13.SYS give by themselves.
--expect-lost: the driver as it was, the measure: IF lost in the calls that set it. Every
path is an argument; nothing here names a machine. Python 3 with pyfatfs.

    python i13run.py --base DISK.IMG --system msdos622|fd14 --mem raw|vcpi|high
        --driver OUTDIR --run RUNDIR [--qemu EXE] [--port N] [--nasm EXE] [--no-driver]
        [--expect-lost]
"""

import argparse
import json
import os
import rdcukit
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fnrun as F  # noqa: E402
from hostrun import SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files, get_file  # noqa: E402

RE = re.compile(r"(\d+) checks, (\d+) failures\s+(\d+) IF lost, (\d+) IF gained, (\d+) DF, (\d+) result flags, "
                r"(\d+) AX, (\d+) traps")
NAMES = ("checks", "failures", "IF lost", "IF gained", "DF", "result flags", "AX", "traps")


class I13(F.Fn):
    def body(self):
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the boot")
            return
        self.event("prompt")
        time.sleep(3)
        self.screen("boot")
        self.cmd("C:\\RDCU\\I13FLAG > C:\\RDCU\\I13.TXT", "i13flag", 60)
        # the prompt still answers, and the timer still runs: a command that waits for the disk
        self.cmd("DIR C:\\ > C:\\RDCU\\DIR.TXT", "dir", 60)

    def nasm(self, name, out):
        p = os.path.join(self.dir, out)
        subprocess.check_call([self.a.nasm or rdcukit.nasm(), "-f", "bin", "-o", p,
                               os.path.join(HERE, name)])
        with open(p, "rb") as f:
            return f.read()

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        text = config_sys(a.system, a.mem, not a.no_driver)
        own = "DEVICE=C:\\RDCU\\IRET13.SYS\r\n"
        if a.no_driver:
            text += own
        else:
            at = text.index("DEVICEHIGH=C:\\RDCU" if a.mem == "high" else "DEVICE=C:\\RDCU")
            text = text[:at] + own + text[at:]
        files = {"/RDCU/IRET13.SYS": self.nasm("iret13.asm", "IRET13.SYS"),
                 "/RDCU/I13FLAG.COM": self.nasm("i13flag.asm", "I13FLAG.COM"),
                 "/" + SYSTEMS[a.system]["config"]: text.encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        for n in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
            with open(os.path.join(a.driver, n), "rb") as f:
                files["/RDCU/" + n] = f.read()
        put_files(self.disk, files)
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            out = (get_file(self.disk, "/RDCU/I13.TXT") or b"").decode("ascii", "replace")
            self.res["i13.txt"] = out.replace("\r\n", "\n").split("\n")
            m = RE.search(out)
            if not m:
                self.fail("no result of I13FLAG")
            else:
                r = dict(zip(NAMES, (int(x) for x in m.groups())))
                self.res["i13"] = r
                if a.expect_lost:
                    if not r["IF lost"]:
                        self.fail("the measure: IF was not lost")
                elif not a.no_driver and (r["failures"] or not r["traps"]):
                    self.fail("failures: %r" % r)
            if not (get_file(self.disk, "/RDCU/DIR.TXT") or b"").strip():
                self.fail("no DIR after it")
            serving = "RDC USB Driver for DOS " in self.log()
            self.res["driver loaded"] = serving
            if serving == a.no_driver:
                self.fail("the driver loaded: %r" % serving)
            mem = get_file(self.disk, "/RDCU/MEMC.TXT")
            self.res["memc"] = [ln for ln in (mem or b"").decode("ascii", "replace").replace("\r\n", "\n").split("\n")
                                if "RDCU" in ln.upper()]
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--mem", required=True, choices=["raw", "vcpi", "high"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4870)
    ap.add_argument("--nasm", default="")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--no-driver", action="store_true")
    ap.add_argument("--expect-lost", action="store_true")
    a = ap.parse_args()
    a.calls = a.aside = False
    r = I13(a)
    r.go()
    print(json.dumps(r.res.get("i13")))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
