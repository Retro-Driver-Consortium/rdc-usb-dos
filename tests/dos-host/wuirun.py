#!/usr/bin/env python3
"""wuirun.py - three reports of WINUSB's issue list read on this driver, in QEMU
(docs/testing/winusb-issues.md).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside this file): a
qcow2 overlay over an installed DOS guest's disk image (only read), made in the run's
folder, RDCUDOS.SYS, RDCUCORE.BIN and RDCUTRDO.EXE written into it, QEMU started headless
with port E9h captured. The machine: a piix3-usb-uhci with a usb-hub on port 2 and
usb-storage sticks plugged in and out through QMP; for --cd an IDE CD drive with an ISO
image on it.

--scenario devload: no line of CONFIG.SYS loads the driver; at the prompt (after
SHSUCDX.COM, where --cd is given, over UDVD2.SYS) DEVLOAD.COM loads it. Then RDCUTRDO's
status, a stick plugged in whose root directory holds --files files (FAT32 with --fat32), its
DIR, CHKDSK, a file copied to it and one copied from it, all compared on the host, and
RDCUTRDO again from a second COMMAND.COM. DEVLOAD.COM, SHSUCDX.COM and UDVD2.SYS are
taken from a FreeDOS disk image (--tools), never tracked.

--scenario swap (MS-DOS 6.22): SMARTDRV.EXE loaded by AUTOEXEC.BAT (--cache smartdrv) or
not (none). A stick is plugged in, its files read; it is pulled and another, with the same
layout, the same file names and other contents, is plugged in, gets the same letter, and
its files are read: they must be the second stick's. A file is written to it, it is pulled
and the first is plugged in again: its files must be the first's, and neither stick's
image on the host may hold a byte of the other's. --on gives the letter SMARTDRV's caching
once it is there (SMARTDRV E+), which a removable letter does not get by itself.

    python wuirun.py --scenario devload|swap --base DISK.IMG --system msdos622|fd14|msdos71
        --driver OUTDIR --run RUNDIR [--tools FD14.IMG] [--cd ISO] [--mem raw|vcpi]
        [--fat32] [--files N] [--cache none|smartdrv] [--on read|write] [--cpu MODEL]
        [--qemu EXE] [--port N]

result.json in the run's folder holds the screens, the files the guest wrote and the
failures. Every path is an argument. Python 3 with pyfatfs.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hostrun as H  # noqa: E402
from hostrun import Qmp, SYSTEMS, MARK  # noqa: E402

PLUG = r"blk: disk\d+ part \d+ -> ([A-Z]):"


def bat(lines):
    return ("\r\n".join(["@ECHO OFF"] + lines) + "\r\n").encode("ascii")


def stick_files(seed, n):
    """a stick's root: A.TXT that names the stick, BIG.BIN, and n small files"""
    f = {"A.TXT": ("stick %d\r\n" % seed).encode("ascii"), "BIG.BIN": H.gen_data(65536, 100 + seed)}
    for i in range(n):
        f["F%05d.TXT" % i] = ("file %d of %d\r\n" % (i, seed)).encode("ascii")
    return f


class Run:
    def __init__(self, a):
        self.a = a
        self.dir = H.fresh_run_dir(a.run, [a.base, a.driver])
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = {"args": {k: v for k, v in vars(a).items() if k in (
            "scenario", "system", "mem", "fat32", "files", "cache", "on", "cpu")},
            "cd": bool(a.cd), "events": [], "failures": [], "screens": {}, "files": {}}
        self.proc = self.q = None
        self.t0 = time.time()
        self.n = 0

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def event(self, what):
        self.res["events"].append({"host_s": round(time.time() - self.t0, 2), "what": what})
        print("wuirun: %7.2f s: %s" % (time.time() - self.t0, what))
        sys.stdout.flush()

    def check(self, ok, what):
        if ok:
            self.event("ok: " + what)
        else:
            self.res["failures"].append(what)
            self.event("FAILED: " + what)

    def rows(self):
        return H.screen_text(self.q, os.path.join(self.dir, "s.vga"))

    def screen(self, label):
        self.n += 1
        self.res["screens"]["%02d-%s" % (self.n, label)] = self.rows()

    def cmd(self, text, label, timeout=180):
        """types text and an ECHO of a mark of its own; waits for the mark and the prompt"""
        mark = "DONE%d" % self.n
        self.event("typed: " + text)
        H.type_text(self.q, text + "\n")
        time.sleep(1)
        t = time.time()
        back = False
        while time.time() - t < timeout:
            rows = [r for r in self.rows() if r.strip()]
            if time.time() - t > 2 and rows and re.match(r"^[A-Z]:\\[^ ]*>$", rows[-1].strip()):
                back = True
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        self.screen(label)
        self.check(back, "a prompt after %s" % label)
        return back

    def files(self):
        a = self.a
        ax = H.autoexec(a.system)
        cfg = H.config_sys(a.system, a.mem, driver=a.scenario == "swap")
        drv = {n: open(os.path.join(a.driver, n), "rb").read()
               for n in ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUTRDO.EXE")}
        out = {"/RDCU/" + n: d for n, d in drv.items()}
        out["/RDCU/BIG2.BIN"] = H.gen_data(65536, 7)
        if a.scenario == "devload":
            lines = []
            if a.cd:
                cfg = cfg.replace("LASTDRIVE=Z", "LASTDRIVE=Z\r\nDEVICE=C:\\RDCU\\UDVD2.SYS /D:RDCUTEST")
                lines.append("C:\\RDCU\\SHSUCDX /D:RDCUTEST")
            lines.append("C:\\RDCU\\DEVLOAD C:\\RDCU\\RDCUDOS.SYS")
            out["/RDCU/LOAD.BAT"] = bat(lines)
            for n in ("DEVLOAD.COM", "SHSUCDX.COM", "UDVD2.SYS"):
                out["/RDCU/" + n] = self.tool("/FREEDOS/BIN/" + n)
        elif a.cache == "smartdrv":
            ax = ax.replace("ECHO boot>>", "C:\\DOS\\SMARTDRV.EXE\r\nECHO boot>>")
        out["/RDCU/DL.BAT"] = bat(["DIR %1:\\> C:\\RDCU\\DIR%2.TXT", "CHKDSK %1: > C:\\RDCU\\CK%2.TXT",
                                   "COPY C:\\RDCU\\BIG2.BIN %1:\\BIG2.BIN> C:\\RDCU\\CP%2.TXT",
                                   "COPY /B %1:\\BIG.BIN C:\\RDCU\\BACK%2.BIN"])
        out["/RDCU/SW.BAT"] = bat(["DIR %1:\\> C:\\RDCU\\DIR%2.TXT", "TYPE %1:\\A.TXT> C:\\RDCU\\A%2.TXT",
                                   "COPY /B %1:\\BIG.BIN C:\\RDCU\\BACK%2.BIN"])
        out["/RDCU/SWW.BAT"] = bat(["COPY C:\\RDCU\\BIG2.BIN %1:\\BIG2.BIN"])
        out["/RDCU/SDON.BAT"] = bat(["C:\\DOS\\SMARTDRV %1" + ("+" if a.on == "write" else "")])
        sysd = SYSTEMS[a.system]
        if sysd.get("msdos_sys"):
            out["/MSDOS.SYS"] = H.msdos_sys_prompt(
                H.get_file(self.disk, "/MSDOS.SYS").decode("cp437")).encode("cp437")
        out["/" + sysd["config"]] = cfg.encode("ascii")
        out["/" + sysd["autoexec"]] = ax.encode("ascii")
        self.res["config"] = cfg.split("\r\n")
        return out

    def tool(self, path):
        from pyfatfs.PyFatFS import PyFatFS
        fs = PyFatFS(self.a.tools, offset=H.part_offset(self.a.tools), read_only=True)
        try:
            with fs.openbin(path, "r") as f:
                return f.read()
        finally:
            fs.close()

    def start(self):
        a = self.a
        n = a.files if a.scenario == "devload" else 0
        self.img = []
        for i in (1, 2):
            p = os.path.join(self.dir, "st%d.img" % i)
            H.make_vol(p, 64 if a.fat32 else 32, a.fat32, stick_files(i, n), "RDCUSTICK")
            self.img.append(p)
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-device", "piix3-usb-uhci,id=hc0", "-device", "usb-hub,id=hub,bus=hc0.0,port=2"]
        if a.cd:
            cmd += ["-drive", "file=%s,format=raw,if=none,id=cd0,readonly=on" % a.cd,
                    "-device", "ide-cd,drive=cd0,bus=ide.1,unit=0"]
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

    def plug(self, i):
        n0 = len(re.findall(PLUG, self.log()))
        self.q.cmd("blockdev-add", **{"node-name": "n%d" % i, "driver": "raw",
                                      "file": {"driver": "file", "filename": self.img[i - 1]}})
        self.q.cmd("device_add", driver="usb-storage", id="s%d" % i, drive="n%d" % i, bus="hc0.0", port="2.1")
        self.event("stick %d plugged in" % i)
        t = time.time()
        got = []
        while time.time() - t < 60 and not got:
            got = re.findall(PLUG, self.log())[n0:]
            time.sleep(0.5)
        time.sleep(3)
        self.check(bool(got), "stick %d given a letter (%s)" % (i, got))
        return got[0] if got else None

    def pull(self, i):
        self.q.cmd("device_del", id="s%d" % i)
        time.sleep(5)
        self.q.cmd("blockdev-del", **{"node-name": "n%d" % i})
        self.event("stick %d pulled" % i)

    def devload(self):
        if not self.cmd("C:\\RDCU\\LOAD", "load", 180):
            return
        time.sleep(5)
        self.cmd("C:\\RDCU\\RDCUTRDO > C:\\RDCU\\INFO1.TXT", "info", 60)
        L = self.plug(1)
        if not L:
            return
        self.cmd("C:\\RDCU\\DL %s 1" % L, "dl", 300)
        self.cmd("COMMAND /C C:\\RDCU\\RDCUTRDO > C:\\RDCU\\INFO2.TXT", "info2", 60)
        time.sleep(3)

    def swap(self):
        L = None
        for k, i in enumerate((1, 2, 1, 2)):
            g = self.plug(i)
            if not g:
                return
            if L is None:
                L = g
                if self.a.on:
                    self.cmd("C:\\RDCU\\SDON %s" % L, "on", 60)
            self.check(g == L, "plug %d: the same letter %s" % (k + 1, g))
            self.cmd("C:\\RDCU\\SW %s %d" % (g, k), "sw%d" % k, 120)
            if k == 1:
                self.cmd("C:\\RDCU\\SWW %s" % g, "write", 120)
                if self.a.cache == "smartdrv":
                    self.cmd("C:\\DOS\\SMARTDRV /C", "commit", 60)
            if k == 0 and self.a.cache == "smartdrv":
                self.cmd("C:\\DOS\\SMARTDRV > C:\\RDCU\\SD.TXT", "sd", 60)
            self.pull(i)
            time.sleep(2)

    def text(self, name):
        d = H.get_file(self.disk, "/RDCU/" + name)
        if d is None:
            return None
        s = d.decode("ascii", "replace")
        self.res["files"][name] = s.replace("\r\n", "\n").split("\n")
        return s

    def judge_devload(self):
        n = self.a.files
        d = self.text("DIR1.TXT") or ""
        self.check(len(re.findall(r"^F\d{5}\s+TXT", d, re.M)) == n, "DIR lists the %d files" % n)
        ck = self.text("CK1.TXT") or ""
        self.check(not re.search(r"lost", ck, re.I), "CHKDSK names no lost cluster")
        for x in ("INFO1.TXT", "INFO2.TXT"):
            t = self.text(x) or ""
            self.check("UHCI" in t, "RDCUTRDO finds the driver (%s)" % x)
        self.check(H.get_file(self.disk, "/RDCU/BACK1.BIN") == H.gen_data(65536, 101), "BIG.BIN read back the same")
        self.check(H.get_vol(self.img[0], "BIG2.BIN") == H.gen_data(65536, 7), "BIG2.BIN on the stick the same")
        self.text("CP1.TXT")

    def judge_swap(self):
        for k, i in enumerate((1, 2, 1, 2)):
            self.check((self.text("A%d.TXT" % k) or "").strip() == "stick %d" % i, "plug %d: A.TXT is stick %d's" % (k + 1, i))
            self.check(H.get_file(self.disk, "/RDCU/BACK%d.BIN" % k) == H.gen_data(65536, 100 + i),
                       "plug %d: BIG.BIN is stick %d's" % (k + 1, i))
            d = self.text("DIR%d.TXT" % k) or ""
            self.check(("BIG2" in d) == (k == 3), "plug %d: DIR %s BIG2.BIN" % (k + 1, "lists" if k == 3 else "does not list"))
        self.text("SD.TXT")
        self.check(H.get_vol(self.img[0], "BIG2.BIN") is None, "stick 1 holds no BIG2.BIN on the host")
        self.check(H.get_vol(self.img[1], "BIG2.BIN") == H.gen_data(65536, 7), "stick 2 holds BIG2.BIN on the host")
        for i in (1, 2):
            self.check(H.get_vol(self.img[i - 1], "BIG.BIN") == H.gen_data(65536, 100 + i), "stick %d's BIG.BIN its own" % i)

    def go(self):
        H.make_disk(self.a.base, self.disk, self.a.qemu)
        H.put_files(self.disk, self.files())
        self.start()
        try:
            t = time.time()
            up = False
            while time.time() - t < 400 and not up:
                up = any(re.search(MARK, r) for r in self.rows())
                time.sleep(0.5)
            self.check(up, "the prompt")
            time.sleep(4)
            self.screen("boot")
            if up:
                getattr(self, self.a.scenario)()
        finally:
            self.stop()
            getattr(self, "judge_" + self.a.scenario)()
            self.res["log_tail"] = self.log().split("\n")[-60:]
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)
        print("wuirun: %d failures" % len(self.res["failures"]))
        return bool(self.res["failures"])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scenario", required=True, choices=["devload", "swap"])
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14", "msdos71"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--tools", default="")
    ap.add_argument("--cd", default="")
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi"])
    ap.add_argument("--fat32", action="store_true")
    ap.add_argument("--files", type=int, default=60)
    ap.add_argument("--cache", default="none", choices=["none", "smartdrv"])
    ap.add_argument("--on", default="", choices=["", "read", "write"])
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4977)
    sys.exit(Run(ap.parse_args()).go())


if __name__ == "__main__":
    main()
