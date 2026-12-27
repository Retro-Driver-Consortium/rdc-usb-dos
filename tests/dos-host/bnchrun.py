#!/usr/bin/env python3
"""bnchrun.py - one reading of the disk read benchmark, RDCUBNCH.EXE, in QEMU (design record
0020, section 7).

Test code, not a driver of this project. It uses toolrun.py's machine and helpers (beside
this file): a qcow2 overlay over an installed DOS guest's disk image (only read), RDCUDOS.SYS,
RDCUCORE.BIN, RDCUTRDO.EXE, RDCUBNCH.EXE and BNCHTEST.EXE written into it, QEMU started
headless with port E9h captured, toolrun.py's layout for --hc: a keyboard, the stick of 32 MB
(FAT16) the BIOS numbers at boot and DOS mounts through the BIOS (D:), a mouse; a second
stick given to QEMU unplugged, of 64 MB with FAT32 on FreeDOS 1.4 and of 32 MB with FAT16 on
MS-DOS 6.22.

BENCH1.BAT (written here) runs, each into a file of its own with its exit code in EL.TXT:
BNCHTEST.EXE (the host test, 16-bit); RDCUTRDO /P (the disks); RDCUBNCH D: /M:8 (the BIOS's
disk through DOS and INT 13h); D: /S:99999999 (a first sector past the drive: INT 25h fails,
then INT 21h 7305h must fail too, also where DOS has no such function); /U:0 /M:16, the same with /N, with /B:127 /M:8, with /M:64
(past the stick's end: its 64,260 sectors, the whole cylinders make_stick gives), /S:64260 (a start at its end) and /U:9 (no such disk); /F:D:\\BENCH.TMP
/M:4 (a file written and read back) and /F on the stick's RDCUSTCK.TXT (there already:
refused); C: /M:8 (the IDE disk, for comparison); /W (WINUSB 1.4's raw write, not known) and
no argument (the usage). Then the second stick is plugged in through QMP, and BENCH2.BAT
reads its letter (/M:4) and its disk raw (/U:1 /M:8) and keeps the driver's log (RDCUTRDO
/L). QEMU is stopped, every file read back and judged here; the stick's image read on the
host: RDCUSTCK.TXT as it was, no BENCH.TMP. Every path is an argument; nothing here names a
machine. Python 3 with pyfatfs.

    python bnchrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --tools OUTDIR
        --run RUNDIR [--hc uhci|ohci|ehci|xhci] [--qemu EXE] [--port N] [--cpu MODEL]

--driver holds RDCUDOS.SYS and RDCUCORE.BIN (the test build's out/dos/test for OHCI, as
toolrun.py has it); --tools the build's out/dos, with RDCUBNCH.EXE, RDCUTRDO.EXE and
test/BNCHTEST.EXE. result.json in the run's folder holds the screens, each file's lines, the
exit codes, every result line with its rate, and the failures.
"""

import argparse
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import toolrun as T  # noqa: E402
from hostrun import SYSTEMS, config_sys, autoexec, get_file, make_vol  # noqa: E402
from pyfatfs.PyFatFS import PyFatFS  # noqa: E402

B = "C:\\RDCU\\RDCUBNCH"
# BENCH1's runs: (file, arguments, the exit code wanted, the patterns its text must hold)
RUNS = [
    ("D", "D: /M:8", 0, [r"^Reading 8 MB from D: in 64-sector blocks\.\.\.$", r"^DOS drive: 8192 KB in \d+\.\d\d s = \d+ KB/s"]),
    ("DS", "D: /S:99999999", 3, [r"^read error at sector 99999999$"]),
    ("U", "/U:0 /M:16", 0, [r"^Reading 16 MB from disk0 \(.*\) in 64-sector blocks\.\.\.$",
                             r"^Raw disk: 16384 KB in \d+\.\d\d s = \d+ KB/s"]),
    ("UN", "/U:0 /M:16 /N", 0, [r"in 64-sector blocks \(device only\)\.\.\.$", r"^Raw disk: 16384 KB in "]),
    ("UB", "/U:0 /M:8 /B:127", 0, [r"in 127-sector blocks\.\.\.$", r"^Raw disk: 8192 KB in "]),
    ("UE", "/U:0 /M:64", 0, [r"^The disk ends at sector 64260\.$", r"^Raw disk: 32130 KB in "]),
    ("US", "/U:0 /S:64260", 3, [r"^Sector 64260 is past the disk's end \(64260 sectors\)\.$"]),
    ("U9", "/U:9", 3, [r"^No disk 9; RDCUTRDO /P lists the disks\.$"]),
    ("F", "/F:D:\\BENCH.TMP /M:4", 0, [r"^File write: 4096 KB in ", r"^File read: 4096 KB in "]),
    ("FE", "/F:D:\\RDCUSTCK.TXT", 3, [r"^Cannot create D:\\RDCUSTCK\.TXT: it is there already, or DOS refused it\.$"]),
    ("C", "C: /M:8", 0, [r"^Reading 8 MB from C: in 64-sector blocks( by INT 21h 7305h)?\.\.\.$", r"^DOS drive: 8192 KB in "]),
    ("W", "/W", 1, [r"^Not understood: /W$", r"^usage: RDCUBNCH d:"]),
    ("Q", "", 1, [r"^usage: RDCUBNCH d:"]),
]
BANNER = r"^RDC USB Disk Read Benchmark \d+\.\d+\.\d+\.\d+$"
RATE = re.compile(r"^(DOS drive|Raw disk|File write|File read): (\d+) KB in (\d+)\.(\d\d) s = (\d+) KB/s \((\d+)\.(\d\d) MB/s\)$")
STICK_TEXT = b"RDCU stick: read through the BIOS's USB disk\r\n"


def el_lines(name):
    return ["IF ERRORLEVEL %d IF NOT ERRORLEVEL %d ECHO %s %d>> C:\\RDCU\\EL.TXT" % (k, k + 1, name, k)
            for k in range(0, 6)]


class Bench(T.Tool):
    def files(self, a):
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/RDCUTRDO.EXE": open(os.path.join(a.tools, "RDCUTRDO.EXE"), "rb").read(),
                 "/RDCU/RDCUBNCH.EXE": open(os.path.join(a.tools, "RDCUBNCH.EXE"), "rb").read(),
                 "/RDCU/BNCHTEST.EXE": open(os.path.join(a.tools, "test", "BNCHTEST.EXE"), "rb").read(),
                 "/" + SYSTEMS[a.system]["config"]: config_sys(a.system, "raw").encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        b1 = ["C:\\RDCU\\BNCHTEST> C:\\RDCU\\BT.TXT"] + el_lines("BT")
        b1 += ["C:\\RDCU\\RDCUTRDO /P> C:\\RDCU\\P.TXT"] + el_lines("P")
        for name, args, _, _ in RUNS:
            b1 += ["%s %s> C:\\RDCU\\%s.TXT" % (B, args, name) if args else "%s> C:\\RDCU\\%s.TXT" % (B, name)]
            b1 += el_lines(name)
        b2 = ["%s %%1: /M:4> C:\\RDCU\\E2.TXT" % B] + el_lines("E2")
        b2 += ["%s /U:1 /M:8> C:\\RDCU\\U1.TXT" % B] + el_lines("U1")
        b2 += ["C:\\RDCU\\RDCUTRDO /P> C:\\RDCU\\P2.TXT", "C:\\RDCU\\RDCUTRDO /L> C:\\RDCU\\L.TXT"]
        files["/RDCU/BENCH1.BAT"] = T.bat(b1 + ["ECHO BENCH1 done"])
        files["/RDCU/BENCH2.BAT"] = T.bat(b2 + ["ECHO BENCH2 done"])
        fat32 = a.system == "fd14"
        make_vol(os.path.join(self.dir, "stick2.img"), 64 if fat32 else 32, fat32,
                 {"SECOND.TXT": b"RDCU stick: the second\r\n"}, "RDCUSECND")
        self.res["second stick"] = "64 MB FAT32" if fat32 else "32 MB FAT16"
        return files

    def body(self):
        if not self.wait_screen(T.MARK, 240):
            self.fail("no prompt after the boot")
            return
        self.event("prompt")
        time.sleep(3)
        self.screen("boot")
        if not self.cmd("C:\\RDCU\\BENCH1", "bench1", 1800, done="BENCH1 done"):
            return
        if not self.plug2():
            return
        self.cmd("C:\\RDCU\\BENCH2 %s" % self.letter, "bench2", 900, done="BENCH2 done")
        time.sleep(2)

    def lines(self, name):
        out = get_file(self.disk, "/RDCU/%s.TXT" % name)
        ls = out.decode("ascii", "replace").replace("\r\n", "\n").split("\n") if out else []
        self.res["files"][name] = ls
        return ls

    def judge(self):
        el = {}
        for ln in self.lines("EL"):
            m = re.match(r"^(\w+) (\d+)\s*$", ln)
            if m:
                el[m.group(1)] = int(m.group(2))
        self.res["exit codes"] = el
        bt = self.lines("BT")
        if not any(re.match(r"^bnchtest: \d+ checks, 0 failures$", x) for x in bt) or el.get("BT") != 0:
            self.fail("BNCHTEST.EXE: %r, exit %r" % (bt[-2:], el.get("BT")))
        rates = {}
        for name, _, want, pats in RUNS:
            ls = self.lines(name)
            if not ls or not re.match(BANNER, ls[0]):
                self.fail("%s: no banner" % name)
            for p in pats:
                if not any(re.search(p, x) for x in ls):
                    self.fail("%s: no line %r" % (name, p))
            if el.get(name) != want:
                self.fail("%s: exit %r, wanted %d" % (name, el.get(name), want))
            if any("7305h" in x for x in ls):
                self.res.setdefault("read by INT 21h 7305h", []).append(name)
            for x in ls:
                m = RATE.match(x)
                if m:
                    rates.setdefault(name, []).append(x)
        for name in ("E2", "U1"):
            ls = self.lines(name)
            for x in ls:
                if RATE.match(x):
                    rates.setdefault(name, []).append(x)
            if el.get(name) != 0 or name not in rates:
                self.fail("%s: exit %r, lines %r" % (name, el.get(name), ls))
        self.res["the second stick read by"] = "INT 21h 7305h" if any("7305h" in x for x in self.res["files"]["E2"]) \
            else "INT 25h"
        self.res["rates"] = rates
        for n in ("P", "P2", "L"):
            self.lines(n)
        log = self.log()
        self.res["log errors"] = [x.rstrip() for x in log.split("\n") if re.search(r"error|fail|timeout", x, re.I)][:40]
        # the stick's image: its file as it was, no file of the benchmark left
        fs = PyFatFS(os.path.join(self.dir, "stick.img"), offset=63 * 512, read_only=True)
        try:
            names = [n.upper() for n in fs.listdir("/")]
            with fs.openbin("/RDCUSTCK.TXT", "r") as f:
                same = f.read() == STICK_TEXT
        finally:
            fs.close()
        self.res["stick files"] = names
        if "BENCH.TMP" in names:
            self.fail("BENCH.TMP left on the stick")
        if not same:
            self.fail("RDCUSTCK.TXT changed")

    def go(self):
        a = self.a
        T.make_disk(a.base, self.disk, a.qemu)
        T.put_files(self.disk, self.files(a))
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            self.judge()
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--tools", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4851)
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    a = ap.parse_args()
    a.mode, a.cache, a.no_irq, a.image, a.switches, a.expected = "main", "none", "", "", "", ""
    r = Bench(a)
    r.go()
    print("bnchrun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
