#!/usr/bin/env python3
"""cacherun.py - a stick plugged in after a disk cache was loaded, in QEMU (design record
0002, section 4.9; issue 0008).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside this file):
a qcow2 overlay over an installed DOS guest's disk image (only read; qemu-img beside the
QEMU of --qemu) made in the run's folder, RDCUDOS.SYS, RDCUCORE.BIN, CDSDUMP.COM
(cdsdump.asm) and CDSTEST.COM (cdstest.asm, which includes src/dos/rdcucds.inc), both
assembled here with --nasm, else the environment variable NASM, written into it, QEMU
started headless with port E9h captured. The machine: a piix3-usb-uhci with a usb-kbd on
port 1 and a usb-hub on port 2, a usb-storage stick (32 MB, FAT16) on the hub's port 1 that
the BIOS numbers at boot and DOS mounts through the BIOS, a second stick (32 MB, FAT16)
given to QEMU unplugged.

--cache: none; smartdrv (MS-DOS 6.22's SMARTDRV.EXE loaded by AUTOEXEC.BAT after its
PROMPT, PATH and SET lines); smartdrv-first (the same as AUTOEXEC.BAT's first line);
smartdrv-install (by INSTALL= at the end of CONFIG.SYS, after the driver's line);
smartdrv-late (SMARTDRV.EXE loaded only once the second stick has its letter); lbacache
(FreeDOS's LBACACHE.COM loaded by FDAUTO.BAT). At the first prompt PRE.BAT runs
CDSTEST.COM (CT.TXT, which must say 0 failures) and writes CDSDUMP's tables to PRE.TXT
(and SMARTDRV's report, SDPRE.TXT); the second stick is plugged in through QMP and its
letter read from the log; POST.BAT writes the tables again (POST.TXT), loads SMARTDRV.EXE
for smartdrv-late, gives the letter SMARTDRV's caching (SMARTDRV E+, SDE.TXT), lists the
letter (DIR.TXT), copies a file of 64 KB to it (CP.TXT), commits SMARTDRV's cache
(SMARTDRV /C) where it is loaded, and writes the tables a third time (POST2.TXT); the stick
is removed through QMP and GONE.BAT writes the tables (GONE.TXT) and lists the letter
(GDIR.TXT). The letter's CDS flags must be 0000 before the plug, 4000h after it and 0000
after the removal, and on MS-DOS DIR must then say "Invalid drive specification". QEMU is
stopped, the files read back from the overlay, and the second stick's image read on the
host: the file must be there and the same bytes. Every path is an argument; nothing here
names a machine. Python 3 with pyfatfs.

    python cacherun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--cache none|smartdrv|smartdrv-first|smartdrv-install|smartdrv-late|lbacache]
        [--qemu EXE] [--port N] [--nasm EXE]

result.json in the run's folder holds the screens, each file's lines, the driver's log
lines that name the second stick's letter, and the failures.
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
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from hostrun import Qmp, SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files, get_file  # noqa: E402
from hostrun import screen_text, type_text, make_stick, make_vol, get_vol, gen_data, fresh_run_dir  # noqa: E402

CACHES = ["none", "smartdrv", "smartdrv-first", "smartdrv-install", "smartdrv-late", "lbacache"]
CACHE = {("msdos622", "smartdrv"): "C:\\DOS\\SMARTDRV.EXE", ("msdos622", "smartdrv-first"): "C:\\DOS\\SMARTDRV.EXE",
         ("msdos622", "smartdrv-install"): "C:\\DOS\\SMARTDRV.EXE", ("msdos622", "smartdrv-late"): None,
         ("fd14", "lbacache"): "C:\\FREEDOS\\BIN\\LBACACHE.COM"}


def bat(lines):
    return ("\r\n".join(["@ECHO OFF"] + lines) + "\r\n").encode("ascii")


class Run:
    def __init__(self, a):
        self.a = a
        self.dir = fresh_run_dir(a.run, [a.base, a.driver])
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = {"system": a.system, "cache": a.cache, "events": [], "failures": [], "screens": {}, "files": {}}
        self.proc = None
        self.q = None
        self.t0 = time.time()
        self.n = 0
        self.letter = None

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def event(self, what):
        e = {"host_s": round(time.time() - self.t0, 2), "what": what}
        self.res["events"].append(e)
        print("cacherun: %7.2f s: %s" % (e["host_s"], what))
        sys.stdout.flush()

    def fail(self, what):
        self.res["failures"].append(what)
        self.event("FAILED: " + what)

    def screen(self, label):
        self.n += 1
        rows = screen_text(self.q, os.path.join(self.dir, "s.vga"))
        self.res["screens"]["%02d-%s" % (self.n, label)] = rows
        return rows

    def wait_screen(self, want, timeout):
        t = time.time()
        while time.time() - t < timeout:
            rows = screen_text(self.q, os.path.join(self.dir, "s.vga"))
            if any(re.search(want, r) for r in rows):
                return rows
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        return None

    def cmd(self, text, label, timeout, done):
        self.event("typed: " + text)
        type_text(self.q, text + "\n")
        t = time.time()
        back = False
        while time.time() - t < timeout:
            rows = [r for r in screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
            if time.time() - t > 2 and rows and rows[-1].endswith(">") and any(done in r for r in rows):
                back = True
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        self.screen(label)
        if not back:
            self.fail("no prompt after %s within %d s" % (label, timeout))
        return back

    def files(self):
        a = self.a
        if a.cache != "none" and (a.system, a.cache) not in CACHE:
            raise SystemExit("--cache %s is not for %s" % (a.cache, a.system))
        ax = autoexec(a.system)
        cfg = config_sys(a.system, "raw")
        line = CACHE.get((a.system, a.cache))
        if a.cache == "smartdrv-first":
            ax = ax.replace("@ECHO OFF\r\n", "@ECHO OFF\r\n" + line + "\r\n", 1)
        elif a.cache == "smartdrv-install":
            cfg += "INSTALL=" + line + "\r\n"
        elif line:
            ax = ax.replace("ECHO boot>>", line + "\r\nECHO boot>>")
        nasm = a.nasm or rdcukit.nasm() or "nasm"
        com = os.path.join(self.dir, "CDSDUMP.COM")
        subprocess.check_call([nasm, "-f", "bin", "-o", com, os.path.join(HERE, "cdsdump.asm")])
        tcom = os.path.join(self.dir, "CDSTEST.COM")
        subprocess.check_call([nasm, "-f", "bin", "-I", os.path.join(REPO, "src", "dos") + os.sep,
                               "-o", tcom, os.path.join(HERE, "cdstest.asm")])
        smart = a.system == "msdos622" and a.cache.startswith("smartdrv")
        post = ["C:\\RDCU\\CDSDUMP> C:\\RDCU\\POST.TXT"]
        if a.cache == "smartdrv-late":
            post.append("C:\\DOS\\SMARTDRV.EXE> C:\\RDCU\\SDL.TXT")
        if smart:
            post.append("C:\\DOS\\SMARTDRV %1+> C:\\RDCU\\SDE.TXT")
        post += ["DIR %1:\\> C:\\RDCU\\DIR.TXT",
                 "COPY C:\\RDCU\\F64K.BIN %1:\\F64K.BIN> C:\\RDCU\\CP.TXT"]
        if smart:
            post += ["C:\\DOS\\SMARTDRV /C", "C:\\DOS\\SMARTDRV> C:\\RDCU\\SD.TXT"]
        post += ["C:\\RDCU\\CDSDUMP> C:\\RDCU\\POST2.TXT", "ECHO POST done"]
        pre = ["C:\\RDCU\\CDSTEST> C:\\RDCU\\CT.TXT", "C:\\RDCU\\CDSDUMP> C:\\RDCU\\PRE.TXT"]
        if smart and a.cache != "smartdrv-late":
            pre.append("C:\\DOS\\SMARTDRV> C:\\RDCU\\SDPRE.TXT")
        gone = ["C:\\RDCU\\CDSDUMP> C:\\RDCU\\GONE.TXT", "DIR %1:\\> C:\\RDCU\\GDIR.TXT", "ECHO GONE done"]
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/CDSDUMP.COM": open(com, "rb").read(),
                 "/RDCU/CDSTEST.COM": open(tcom, "rb").read(),
                 "/RDCU/F64K.BIN": gen_data(65536, 12),
                 "/RDCU/PRE.BAT": bat(pre + ["ECHO PRE done"]),
                 "/RDCU/POST.BAT": bat(post),
                 "/RDCU/GONE.BAT": bat(gone),
                 "/" + SYSTEMS[a.system]["config"]: cfg.encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: ax.encode("ascii")}
        make_vol(os.path.join(self.dir, "stick2.img"), 32, False,
                 {"SECOND.TXT": b"RDCU stick: the second\r\n"}, "RDCUSECND")
        return files

    def start(self):
        a = self.a
        stick = os.path.join(self.dir, "stick.img")
        make_stick(stick, 32, True)
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-device", "piix3-usb-uhci,id=hc0",
               "-drive", "if=none,id=stick,format=raw,file=%s" % stick,
               "-drive", "if=none,id=st2,format=raw,file=%s" % os.path.join(self.dir, "stick2.img"),
               "-device", "usb-kbd,id=kbd,bus=hc0.0,port=1", "-device", "usb-hub,id=hub,bus=hc0.0,port=2",
               "-device", "usb-storage,id=stk,drive=stick,bus=hc0.0,port=2.1"]
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        self.q = Qmp(a.port)

    def stop(self):
        if self.q:
            try:
                self.q.cmd("quit")
            except Exception:
                pass
            self.q.close()
        if self.proc:
            try:
                self.proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=15)

    def body(self):
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the boot")
            return
        time.sleep(3)
        self.screen("boot")
        if not self.cmd("C:\\RDCU\\PRE", "pre", 120, "PRE done"):
            return
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", self.log()))
        self.event("the second stick plugged in")
        self.q.cmd("device_add", driver="usb-storage", id="stk2", drive="st2", bus="hc0.0", port="2.2")
        t = time.time()
        got = []
        while time.time() - t < 60 and not got:
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log())[n0:]
            time.sleep(0.5)
        time.sleep(3)
        if not got:
            self.fail("the second stick was given no letter")
            return
        self.letter = got[0]
        self.res["letter"] = self.letter
        if not self.cmd("C:\\RDCU\\POST %s" % self.letter, "post", 240, "POST done"):
            return
        self.event("the second stick removed through QMP")
        self.q.cmd("device_del", id="stk2")
        time.sleep(5)
        self.cmd("C:\\RDCU\\GONE %s" % self.letter, "gone", 120, "GONE done")
        time.sleep(2)

    def flags(self, name):
        """the CDS flags of the second stick's letter in NAME.TXT, or None"""
        for ln in self.res["files"].get(name, []):
            if ln.startswith(self.letter + " "):
                return ln.split()[1]
        return None

    def judge(self):
        for name in ("CT", "PRE", "SDPRE", "POST", "SDL", "SDE", "DIR", "CP", "SD", "POST2", "GONE", "GDIR"):
            out = get_file(self.disk, "/RDCU/%s.TXT" % name)
            if out is not None:
                self.res["files"][name] = out.decode("ascii", "replace").replace("\r\n", "\n").split("\n")
        if not any(re.match(r"^cdstest: \d+ checks, 0 failures$", ln) for ln in self.res["files"].get("CT", [])):
            self.fail("CDSTEST.COM: not 0 failures: %r" % self.res["files"].get("CT"))
        if not self.letter:
            return
        dirl = self.res["files"].get("DIR", [])
        if not any("SECOND" in ln and "TXT" in ln for ln in dirl):
            self.fail("DIR %s: does not list SECOND.TXT" % self.letter)
        for name, want in (("PRE", "0000"), ("POST", "4000"), ("GONE", "0000")):
            if self.flags(name) != want:
                self.fail("%s.TXT: %s: flags %s, not %s" % (name, self.letter, self.flags(name), want))
        if self.a.system == "msdos622" and not any("Invalid drive" in ln for ln in self.res["files"].get("GDIR", []) + self.res["screens"].get(
                "%02d-gone" % self.n, [])):
            self.fail("DIR %s after the removal: no 'Invalid drive specification'" % self.letter)
        data = get_vol(os.path.join(self.dir, "stick2.img"), "F64K.BIN")
        if data is None:
            self.fail("the second stick holds no F64K.BIN on the host")
        elif data != gen_data(65536, 12):
            self.fail("F64K.BIN on the second stick differs (%d bytes)" % len(data))
        else:
            self.event("F64K.BIN on the second stick: the same 65,536 bytes")

    def go(self):
        make_disk(self.a.base, self.disk, self.a.qemu)
        put_files(self.disk, self.files())
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            self.res["log_letters"] = [ln.rstrip() for ln in self.log().split("\n")
                                       if "-> " in ln or "cds" in ln.lower()]
            self.judge()
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--cache", default="none", choices=CACHES)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4851)
    ap.add_argument("--nasm", default="")
    a = ap.parse_args()
    r = Run(a)
    r.go()
    print("cacherun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
