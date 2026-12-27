#!/usr/bin/env python3
"""unirun.py - one reading of the uninstaller's folder, question and undo of design
record 0009, sections 5.1 to 5.3 (RDCUUNI.EXE), in QEMU.

Test code, not a driver of this project. It takes an installed DOS guest's disk image
(MS-DOS 6.22, with Windows 3.1 in C:\\WINDOWS or without, or FreeDOS 1.4), makes a qcow2
overlay of it in the run's folder with hostrun.py's helpers (the base image only read),
writes the package into C:\\SRC, a batch file and its inputs into C:\\RD and starts QEMU
headless with a piix3-usb-uhci. On FreeDOS FDCONFIG.SYS is taken out of the overlay and a
CONFIG.SYS written (with AUTOEXEC.BAT, which its SHELL line does not run), since the
installer writes CONFIG.SYS, and all but 2,000 free clusters are marked bad. The batch
file runs the programs, the output of step k in C:\\RD\\Ok.TXT with its exit code (ERR0 or ERR1), and
after each step copies CONFIG.SYS, AUTOEXEC.BAT, SYSTEM.INI and WIN.INI and the listings of
C:\\, C:\\SRC, C:\\RDCUSB and C:\\MYUSB into C:\\RD\\Sk:

  1. nothing installed, RDCUUNI /Y started from C:\\SRC (its files must stay; with --old,
     the code before the change, they are expected to be deleted, and the run ends there);
  2. the installer; 3. the question with its input from NUL; 4. answered "MAYBE" and "N";
  5. /Y /K; 6. the installer again;
  then, CONFIG.SYS read-only, leave.asm fills the disk up to 0, 1, 2 ... free clusters and
  RDCUUNI /Y runs at each, its output in a file whose cluster is there already: nothing may
  change until there is room for every staged file and the journal (F0, F1 ...);
  7. ATTRIB of CONFIG.SYS; 8. the installer; the line taken out by hand, then 9. RDCUUNI /Y
  from C:\\RDCUSB (files kept) and 10. from C:\\SRC (C:\\RDCUSB's deleted);
  11. the installer, the line taken out by hand, an FDCONFIG.SYS naming the driver: from
  C:\\SRC, C:\\RDCUSB kept; 12. FDCONFIG.SYS gone: deleted;
  13. the driver in C:\\MYUSB, its line with no drive and no CONFIG.RDU: at 0 to 3 free
  clusters (B0 to B3) nothing changes and the copy made is taken out again; then C:\\MYUSB's
  deleted;
  14. the installer with C:\\SRC as its folder, RDCUUNI from it with "y" from a file: C:\\SRC's
  deleted; C:\\SRC written again;
  15. RDCUUNI from E:, substituted for C:\\SRC; 16. a line naming E:; 17. a line naming
  \\\\SERVER\\SHARE, with C:\\SERVER\\SHARE and C:\\RDCUSB there; 18. fakeasn.asm answering as
  ASSIGN, a line naming C:\\RDCUSB; in each nothing is deleted; 19. without it, deleted.

Then at the keyboard, the package written to C:\\KBD: the installer, RDCUUNI from C:\\RDCUSB,
its question answered Y. With --cuts N, instead of all of these, the installer runs, and then N
times from that state RDCUUNI is answered Y and QEMU stopped a little later each time, the
guest started again and RDCUUNI /Y run: every file must be as it was before the
installation, and nothing left beside it. QEMU is stopped through QMP, the files are read
back from the overlay and checked; result.json and the screens are in the run's folder.

    python unirun.py --base DISK.IMG --system msdos622|fd14 [--windows] --driver OUTDIR
        --win OUTWIN --inst DIR --leave LEAVE.COM
        --fakeasn FAKEASN.COM [--cuts N] --run RUNDIR [--old] [--port N]
        [--qemu EXE] [--keep-disk]

--driver holds RDCUDOS.SYS, RDCUCORE.BIN and RDCUCD.SYS, --win RDCUMOUS.DRV and
RDCUWHL.EXE, --inst RDCUINS.EXE and RDCUUNI.EXE; LEAVE.COM and FAKEASN.COM are
leave.asm and fakeasn.asm built by NASM (-f bin). Every path is an argument. Python 3 with
pyfatfs.
"""

import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun  # noqa: E402
import instrun  # noqa: E402
import irqbase  # noqa: E402

PKG = [("driver", ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUCD.SYS")), ("win", ("RDCUMOUS.DRV", "RDCUWHL.EXE")),
       ("inst", ("RDCUINS.EXE", "RDCUUNI.EXE"))]


def shrink(disk, keep):
    """a FAT32 volume's free clusters but the first keep marked bad in each FAT, and its
    FSInfo's count made keep, so that filling the disk takes FreeDOS no long walk"""
    info = json.loads(subprocess.check_output([hostrun.QEMU_IMG, "info", "--output=json", disk]))
    view = irqbase.DiskView(info["full-backing-filename"], disk, hostrun.QEMU_IMG)

    def at(off, n):
        view.seek(off)
        return bytes(view.read(n))

    def put(off, data):
        view.seek(off)
        view.write(data)
    vol = int.from_bytes(at(446 + 8, 4), "little") * 512
    b = at(vol, 512)
    res, nfat = struct.unpack_from("<HB", b, 14)
    tot, spf = struct.unpack_from("<II", b, 32)
    spc, inf = b[13], struct.unpack_from("<H", b, 48)[0]
    n = min((tot - res - nfat * spf) // spc + 2, spf * 128)
    fat = list(struct.unpack("<%dI" % (spf * 128), at(vol + res * 512, spf * 512)))
    for c in range(2, n):
        if not fat[c] & 0x0FFFFFFF:
            if keep:
                keep -= 1
            else:
                fat[c] = 0x0FFFFFF7
    data = struct.pack("<%dI" % len(fat), *fat)
    for k in range(nfat):
        put(vol + (res + k * spf) * 512, data)
    free = sum(1 for c in range(2, n) if not fat[c] & 0x0FFFFFFF)
    put(vol + inf * 512 + 488, struct.pack("<II", free, 0xFFFFFFFF))
    view.commit(os.path.dirname(os.path.abspath(disk)))
    view.close()


class Uni(instrun.Inst):
    def batch(self):
        a = self.a
        ins = "C:\\SRC\\RDCUINS /ALL /STD"
        src = "C:\\SRC\\RDCUUNI"
        out = ["@ECHO OFF", "CD \\RD"]

        def step(k, cmd, redirect=""):
            out.append("ECHO %s > C:\\RD\\O%s.TXT" % (k, k))
            out.append("%s %s >> C:\\RD\\O%s.TXT" % (cmd, redirect, k))
            out.append("IF ERRORLEVEL 1 ECHO ERR1 >> C:\\RD\\O%s.TXT" % k)
            out.append("IF NOT ERRORLEVEL 1 ECHO ERR0 >> C:\\RD\\O%s.TXT" % k)
            out.append("CALL C:\\RD\\SNAP.BAT %s" % k)

        def full(k, n):
            out.append("ECHO %s > C:\\RD\\O%s.TXT" % (k, k))
            out.append("C:\\RD\\LEAVE %d" % n)
            out.append("%s /Y >> C:\\RD\\O%s.TXT" % (src, k))
            out.append("IF ERRORLEVEL 1 ECHO ERR1 >> C:\\RD\\O%s.TXT" % k)
            out.append("IF NOT ERRORLEVEL 1 ECHO ERR0 >> C:\\RD\\O%s.TXT" % k)
            out.append("DEL C:\\FILL?.BIN")
            out.append("CALL C:\\RD\\SNAP.BAT %s" % k)

        def by_hand():
            out.append("COPY /Y C:\\RD\\ORIG.SYS C:\\CONFIG.SYS > NUL")
        step("1", src + " /Y" if not a.old else src)
        if not a.old:
            step("2", ins)
            step("3", src, "< NUL")
            step("4", src, "< C:\\RD\\NO.TXT")
            step("5", src + " /Y /K")
            step("6", ins)
            out.append("ATTRIB +R C:\\CONFIG.SYS")
            self.room = 7 if a.windows else 4
            for n in range(self.room):
                full("F%d" % n, n)
            step("7", "ATTRIB C:\\CONFIG.SYS")
            out.append("ATTRIB -R C:\\CONFIG.SYS")
            step("8", ins)
            by_hand()
            step("9", "C:\\RDCUSB\\RDCUUNI /Y")
            step("10", src + " /Y")
            out.append(ins + " > NUL")
            by_hand()
            out.append("COPY /Y C:\\RD\\FDC.SYS C:\\FDCONFIG.SYS > NUL")
            step("11", src + " /Y")
            out.append("DEL C:\\FDCONFIG.SYS")
            step("12", src + " /Y")
            out += ["MD C:\\MYUSB", "COPY /Y C:\\SRC\\*.* C:\\MYUSB > NUL",
                    "COPY /Y C:\\RD\\ROOT.SYS C:\\CONFIG.SYS > NUL"]
            for n in range(4):
                full("B%d" % n, n)
            step("13", src + " /Y")
            by_hand()
            out.append("DEL C:\\CONFIG.RDU")
            out.append("C:\\SRC\\RDCUINS C:\\SRC /NOWIN > NUL")
            step("14", src, "< C:\\RD\\YES.TXT")
            out += ["MD C:\\SRC", "COPY /Y C:\\KBD\\*.* C:\\SRC > NUL"]

            def line(f):
                out.append("IF EXIST C:\\CONFIG.RDU DEL C:\\CONFIG.RDU")
                out.append("COPY /Y C:\\RD\\%s C:\\CONFIG.SYS > NUL" % f)
            subst = "SUBST" if a.system == "msdos622" else "SWSUBST"
            out.append(subst + " E: C:\\SRC")
            line("ORIG.SYS")
            step("15", "E:\\RDCUUNI /Y")
            line("SUB.SYS")
            step("16", "C:\\KBD\\RDCUUNI /Y")
            out.append("DIR /B E:\\ > C:\\RD\\SUBST.TXT")
            out.append(subst + " E: /D")
            for d in ("C:\\RDCUSB", "C:\\SERVER", "C:\\SERVER\\SHARE"):
                out.append("MD " + d)
                out.append("COPY /Y C:\\KBD\\*.* %s > NUL" % d)
            line("UNC.SYS")
            step("17", src + " /Y")
            out.append("DIR /B C:\\SERVER\\SHARE > C:\\RD\\SHARE.TXT")
            line("RDCUSB.SYS")
            out.append("C:\\RD\\FAKEASN")
            step("18", src + " /Y")
            out.append("C:\\RD\\FAKEASN")
            line("RDCUSB.SYS")
            step("19", src + " /Y")
            line("ORIG.SYS")
        out.append("ECHO ALL STEPS DONE")
        return "\r\n".join(out) + "\r\n"

    SNAP = "\r\n".join([
        "@ECHO OFF", "MD C:\\RD\\S%1",
        "IF EXIST C:\\CONFIG.SYS COPY C:\\CONFIG.SYS C:\\RD\\S%1 > NUL",
        "IF EXIST C:\\AUTOEXEC.BAT COPY C:\\AUTOEXEC.BAT C:\\RD\\S%1 > NUL",
        "IF EXIST C:\\WINDOWS\\SYSTEM.INI COPY C:\\WINDOWS\\SYSTEM.INI C:\\RD\\S%1 > NUL",
        "IF EXIST C:\\WINDOWS\\WIN.INI COPY C:\\WINDOWS\\WIN.INI C:\\RD\\S%1 > NUL",
        "IF EXIST C:\\WINDOWS\\SYSTEM\\RDCUMOUS.DRV DIR /B C:\\WINDOWS\\SYSTEM\\RDCUMOUS.DRV > C:\\RD\\S%1\\MOUSE.TXT",
        "DIR /B /A C:\\ > C:\\RD\\S%1\\ROOT.TXT",
        "DIR /B C:\\SRC > C:\\RD\\S%1\\SRC.TXT",
        "DIR /B C:\\RDCUSB > C:\\RD\\S%1\\RDCUSB.TXT",
        "DIR /B C:\\MYUSB > C:\\RD\\S%1\\MYUSB.TXT"]) + "\r\n"

    def go(self):
        a = self.a
        c = self.res["checks"]
        hostrun.make_disk(a.base, self.disk, a.qemu)
        pkg = {}
        for d, names in PKG:
            for nm in names:
                with open(os.path.join(getattr(a, d), nm), "rb") as f:
                    pkg[nm] = f.read()
        with open(a.leave, "rb") as f:
            leave = f.read()
        with open(a.fakeasn, "rb") as f:
            fakeasn = f.read()
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            def put(g, data):
                with fs.openbin(g, "w") as f:
                    f.write(data if isinstance(data, bytes) else data.encode("ascii"))

            def get(g):
                with fs.openbin(g, "r") as f:
                    return f.read()
            for d in ("/SRC", "/KBD", "/RD"):
                fs.makedir(d)
                if d != "/RD":
                    for nm, data in pkg.items():
                        put(d + "/" + nm, data)
            if a.system == "fd14":
                fs.remove("/FDCONFIG.SYS")
                put("/CONFIG.SYS", hostrun.config_sys("fd14", "raw", driver=False))
                put("/AUTOEXEC.BAT", "@ECHO OFF\r\nPROMPT $P$G\r\nPATH C:\\FREEDOS\\BIN\r\n")
            cfg = get("/CONFIG.SYS")
            orig = {"CONFIG.SYS": cfg, "AUTOEXEC.BAT": get("/AUTOEXEC.BAT")}
            if a.windows:
                orig["SYSTEM.INI"] = get("/WINDOWS/SYSTEM.INI")
                orig["WIN.INI"] = get("/WINDOWS/WIN.INI")
            put("/RD/ORIG.SYS", cfg)
            put("/RD/ROOT.SYS", cfg + b"DEVICE=\\MYUSB\\RDCUDOS.SYS /Q\r\n")
            put("/RD/SUB.SYS", cfg + b"DEVICE=E:\\RDCUDOS.SYS\r\n")
            put("/RD/UNC.SYS", cfg + b"DEVICE=\\\\SERVER\\SHARE\\RDCUDOS.SYS\r\n")
            put("/RD/RDCUSB.SYS", cfg + b"DEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n")
            put("/RD/FAKEASN.COM", fakeasn)
            put("/RD/FDC.SYS", "12?DEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n")
            put("/RD/NO.TXT", "MAYBE\r\nN\r\n")
            put("/RD/YES.TXT", "y\r\n")
            put("/RD/SNAP.BAT", self.SNAP)
            put("/RD/RUN.BAT", self.batch())
            put("/RD/LEAVE.COM", leave)
        finally:
            fs.close()
        view.commit(self.dir)
        if a.system == "fd14":
            shrink(self.disk, 2000)
        if a.cuts:
            return self.cut_runs(orig)
        self.start()
        try:
            c["prompt at the start"] = self.wait("C:\\>", 120, "boot")
            time.sleep(3)
            hostrun.type_text(self.q, "C:\\RD\\RUN.BAT\n")
            c["the steps run to their end"] = self.wait("ALL STEPS DONE", 600, "steps")
            if not a.old:
                self.cmd("CD \\", ">", 10, "cd")
                self.cmd("C:\\KBD\\RDCUINS /ALL /Y /STD", "is installed", 120, "keyboard: install")
                self.cmd("C:\\RDCUSB\\RDCUUNI", "Continue (Y/N)?", 60, "keyboard: the list and the question")
                hostrun.type_text(self.q, "Y\n")
                c["keyboard: answered Y, uninstalled"] = self.wait("is uninstalled", 60, "keyboard: after Y")
            time.sleep(5)
            self.q.keys("ctrl", "alt", "delete")
            time.sleep(5)
            c["prompt after the restart"] = self.wait("C:\\>", 120, "boot2")
            time.sleep(3)
        finally:
            self.stop()
        self.check(orig)
        with open(os.path.join(self.dir, "result.json"), "w") as f:
            json.dump(self.res, f, indent=1)
        if not a.keep_disk:
            for p in os.listdir(self.dir):
                if p.endswith(".qcow2"):
                    os.remove(os.path.join(self.dir, p))
        bad = [k for k, v in c.items() if not v]
        print("%d checks, %d failed" % (len(c), len(bad)))
        for k in bad:
            print("FAILED:", k)
        return 1 if bad else 0

    def cut_runs(self, orig):
        a = self.a
        c = self.res["checks"]
        self.start()
        try:
            self.wait("C:\\>", 120, "boot")
            time.sleep(3)
            self.cmd("C:\\SRC\\RDCUINS /ALL /Y /STD", "is installed", 120, "install")
            self.cmd("C:\\RD\\FAKEASN", "C:\\>", 20, "the disk cache written")
            time.sleep(8)
        finally:
            self.stop()
        base = self.disk + ".base"
        os.rename(self.disk, base)
        self.res["cuts"] = []
        for n in range(a.cuts):
            shutil.copyfile(base, self.disk)
            self.start()
            try:
                self.wait("C:\\>", 120, "cut boot")
                time.sleep(3)
                self.cmd("C:\\SRC\\RDCUUNI", "Continue (Y/N)?", 60, "cut question")
                hostrun.type_text(self.q, "Y\n")
                time.sleep(0.03 * n)
                self.shot("cut %d" % n)
            finally:
                self.stop()
            left = self.left()
            self.start()
            try:
                self.wait("C:\\>", 120, "again boot")
                time.sleep(3)
                ok = self.cmd("C:\\SRC\\RDCUUNI /Y", "is uninstalled|Nothing to remove", 60, "cut %d again" % n)
                time.sleep(6)
                self.q.keys("ctrl", "alt", "delete")
                time.sleep(6)
            finally:
                self.stop()
            after = self.left()
            self.res["cuts"].append({"delay": 0.03 * n, "left by the cut": left[0], "after the next run": after[0]})
            c["cut %d: the next run done, every file as it was, nothing left" % n] = ok and after[1] == orig and \
                not [x for x in after[0] if not x.endswith(".RDU")]
        os.remove(base)
        with open(os.path.join(self.dir, "result.json"), "w") as f:
            json.dump(self.res, f, indent=1)
        os.remove(self.disk)
        bad = [k for k, v in c.items() if not v]
        print("%d checks, %d failed" % (len(c), len(bad)))
        for k in bad:
            print("FAILED:", k)
        for x in self.res["cuts"]:
            print(x)
        return 1 if bad else 0

    def left(self):
        view, fs = hostrun._overlay_fs(self.disk, True)
        try:
            r = []
            for d in ("/", "/WINDOWS"):
                if fs.exists(d):
                    r += [x for x in fs.listdir(d) if x[-4:] in (".$$$", ".RD$", ".ST$", ".STG", ".RDU", ".U$0")
                          or x == "RDCUTX.LOG"]
            o = {}
            for g in ("CONFIG.SYS", "AUTOEXEC.BAT", "SYSTEM.INI", "WIN.INI"):
                p = ("/WINDOWS/" if g.endswith(".INI") else "/") + g
                if fs.exists(p):
                    with fs.openbin(p, "r") as f:
                        o[g] = f.read()
            return r, o
        finally:
            fs.close()

    def check(self, orig):
        a = self.a
        c = self.res["checks"]
        view, fs = hostrun._overlay_fs(self.disk, True)
        try:
            def rd(g):
                if not fs.exists(g):
                    return None
                with fs.openbin(g, "r") as f:
                    return f.read()

            def out(k):
                t = (rd("/RD/O%s.TXT" % k) or b"").decode("latin-1")
                self.res.setdefault("out", {})[k] = t.split("\r\n")
                return t

            def snap(k):
                return {g: rd("/RD/S%s/%s" % (k, g)) for g in orig}

            def names(k, d):
                return [x.strip().upper() for x in (rd("/RD/S%s/%s.TXT" % (k, d)) or b"").decode("latin-1").split("\n")]

            def mouse(k):
                return b"RDCUMOUS" in (rd("/RD/S%s/MOUSE.TXT" % k) or b"")

            def clean(k):
                return not [x for x in names(k, "ROOT") if x.endswith((".$$$", ".RD$", ".ST$", ".STG", ".U$0")) or x == "RDCUTX.LOG"]
            npkg = sum(len(n) for _, n in PKG)
            src_all = sum(x.startswith("RDCU") for x in names("1", "SRC")) == npkg
            o = out("1")
            if a.old:
                c["1 the code before: C:\\SRC's files deleted"] = "7 files deleted" in o and not any(
                    x.startswith("RDCU") for x in names("1", "SRC"))
                return
            c["1 nothing installed: said, exit 0, C:\\SRC's files kept"] = (
                "Nothing to remove." in o and "The files in C:\\SRC are kept." in o and "ERR0" in o and src_all)
            inst = snap("2")
            c["2 installed"] = "is installed" in out("2") and inst["CONFIG.SYS"] != orig["CONFIG.SYS"] and \
                "RDCUDOS.SYS" in names("2", "RDCUSB")
            for k, what in (("3", "the input from NUL"), ("4", "MAYBE, then N")):
                o = out(k)
                c["%s %s: nothing changed, exit 1" % (k, what)] = "Nothing changed." in o and "ERR1" in o and \
                    snap(k) == inst and names(k, "RDCUSB") == names("2", "RDCUSB") and names(k, "ROOT") == names("2", "ROOT")
            c["4 MAYBE is asked again"] = "Please answer Y or N." in out("4")
            o = out("5")
            c["5 /Y /K: no question, the files put back, C:\\RDCUSB's kept"] = "Continue" not in o and "ERR0" in o and \
                snap("5") == orig and "RDCUDOS.SYS" in names("5", "RDCUSB")
            inst = snap("6")
            c["6 installed again"] = "is installed" in out("6") and "RDCUDOS.SYS" in names("6", "RDCUSB")
            done = None
            fails = []
            for n in range(self.room):
                k = "F%d" % n
                o = out(k)
                if "is uninstalled" in o:
                    done = n
                    c["F%d enough room: uninstalled, every file as it was" % n] = "ERR0" in o and snap(k) == orig and \
                        clean(k) and not [x for x in names(k, "ROOT") if x in ("RDCUSB", "CONFIG.RDU", "AUTOEXEC.RDU")]
                    c["F%d RDCUMOUS.DRV gone" % n] = not mouse(k)
                    break
                fails.append("journal" if "Cannot write the journal" in o else "staged" if "disk full?" in o else "other")
                c["F%d no room: nothing changed, exit 1" % n] = "Nothing changed." in o and "ERR1" in o and \
                    snap(k) == inst and clean(k) and names(k, "RDCUSB") == names("6", "RDCUSB") and \
                    (not a.windows or mouse(k))
            self.res["full disk"] = {"failed at": fails, "room for it": done}
            c["the full disk was read at a staged file, at the journal, and with room enough"] = \
                done is not None and "staged" in fails and "journal" in fails and "other" not in fails
            line = [x for x in out("7").split("\r\n") if "CONFIG.SYS" in x.upper()]
            c["7 CONFIG.SYS is still read-only"] = bool(line) and "R" in line[0].upper().split("CONFIG")[0].split("C:")[0].replace("[", "")
            c["8 installed"] = "is installed" in out("8")
            o = out("9")
            c["9 the line taken out by hand, from C:\\RDCUSB: its files kept"] = "The files in C:\\RDCUSB are kept." in o and \
                "RDCUDOS.SYS" in names("9", "RDCUSB") and snap("9") == orig
            o = out("10")
            c["10 then from C:\\SRC: C:\\RDCUSB's deleted, C:\\SRC's kept"] = "RDCUSB" not in names("10", "ROOT") and \
                sum(x.startswith("RDCU") for x in names("10", "SRC")) == npkg
            out("11")
            c["11 FDCONFIG.SYS names the driver: C:\\RDCUSB kept"] = "RDCUDOS.SYS" in names("11", "RDCUSB") and snap("11") == orig
            out("12")
            c["12 FDCONFIG.SYS gone: C:\\RDCUSB's deleted"] = "RDCUSB" not in names("12", "ROOT")
            root = orig["CONFIG.SYS"] + b"DEVICE=\\MYUSB\\RDCUDOS.SYS /Q\r\n"
            for n in range(4):
                k = "B%d" % n
                o = out(k)
                c["%s no CONFIG.RDU and no room: CONFIG.SYS as it was, no copy left" % k] = "Nothing changed." in o and \
                    "ERR1" in o and snap(k) == dict(orig, **{"CONFIG.SYS": root}) and clean(k) and \
                    "CONFIG.RDU" not in names(k, "ROOT") and "RDCUDOS.SYS" in names(k, "MYUSB")
            c["B the note, the copy, its journal, the swap's journal: each without room"] = "RDCUTX.ST$" in out("B0") and \
                "Cannot write backup" in out("B1") and "Cannot write backup" in out("B2") and \
                "Cannot write the journal" in out("B3") and "backup" not in out("B3")
            out("13")
            c["13 a line with no drive: C:\\MYUSB's deleted, C:\\SRC's kept"] = "MYUSB" not in names("13", "ROOT") and \
                snap("13") == orig and sum(x.startswith("RDCU") for x in names("13", "SRC")) == npkg
            o = out("14")
            c["14 CONFIG.SYS loads from C:\\SRC, y from a file: C:\\SRC's deleted"] = "is uninstalled" in o and \
                not any(x.startswith("RDCU") for x in names("14", "SRC")) and snap("14") == orig
            o = out("15")
            c["15 from a substituted drive: the folder's true name kept"] = "The files in C:\\SRC are kept." in o and \
                sum(x.startswith("RDCU") for x in names("15", "SRC")) == npkg
            o = out("16")
            c["16 a line naming a substituted drive: nothing deleted"] = "The files in E:\\ are kept." in o and \
                "is uninstalled" in o and snap("16") == orig and \
                sum(x.startswith("RDCU") for x in names("16", "SRC")) == npkg
            c["15, 16 the drive was substituted"] = (rd("/RD/SUBST.TXT") or b"").count(b"RDCU") == npkg
            o = out("17")
            share = (rd("/RD/SHARE.TXT") or b"").decode("latin-1")
            c["17 a network's path: nothing deleted"] = "The files in \\\\SERVER\\SHARE are kept." in o and \
                "is uninstalled" in o and share.count("RDCU") == npkg and \
                sum(x.startswith("RDCU") for x in names("17", "RDCUSB")) == npkg
            o = out("18")
            c["18 ASSIGN resident: nothing deleted"] = "The files in C:\\RDCUSB are kept." in o and \
                sum(x.startswith("RDCU") for x in names("18", "RDCUSB")) == npkg
            out("19")
            c["19 ASSIGN gone: C:\\RDCUSB's deleted"] = "RDCUSB" not in names("19", "ROOT")
            for g, data in orig.items():
                p = ("/WINDOWS/" if g.endswith(".INI") else "/") + g
                c["at the end %s as it was, byte for byte" % g] = rd(p) == data
            c["at the end no copy, journal or folder left"] = not any(
                fs.exists(p) for p in ("/CONFIG.RDU", "/AUTOEXEC.RDU", "/RDCUTX.LOG", "/CONFIGS.$$$", "/CONFIGS.RD$", "/RDCUSB"))
        finally:
            fs.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=("msdos622", "fd14"))
    ap.add_argument("--windows", action="store_true", help="Windows 3.1 is in C:\\WINDOWS")
    ap.add_argument("--driver", required=True)
    ap.add_argument("--win", required=True)
    ap.add_argument("--inst", required=True)
    ap.add_argument("--leave", required=True)
    ap.add_argument("--fakeasn", required=True)
    ap.add_argument("--cuts", type=int, default=0, help="QEMU stopped that many times during the uninstall")
    ap.add_argument("--run", required=True)
    ap.add_argument("--old", action="store_true", help="the code before the change: step 1 alone")
    ap.add_argument("--port", type=int, default=4491)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--keep-disk", action="store_true")
    sys.exit(Uni(ap.parse_args()).go())


if __name__ == "__main__":
    main()
