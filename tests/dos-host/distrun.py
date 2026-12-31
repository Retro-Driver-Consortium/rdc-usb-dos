#!/usr/bin/env python3
"""distrun.py - one reading of Setup and the uninstaller from the assembled download
(design record 0048, section 10.8; roadmap tasks 4.10 to 4.16 and 12.10) in QEMU.

Test code, not a driver of this project. It takes an installed DOS guest's disk image
(MS-DOS 6.22 with Windows 3.1 in C:\\WINDOWS, or FreeDOS 1.4 with that folder copied in
from --windows-from and its own FDCONFIG.SYS and FDAUTO.BAT as they are), makes a qcow2
overlay of it in the run's folder with hostrun.py's helpers (the base image only read),
writes the download's DOS and WIN1-3 folders into C:\\DL, its DOS folder alone into
C:\\CUT and an earlier build's files into C:\\OLD, and runs one batch file for each step.
The output of step k goes to C:\\RD\\Ok.TXT with its exit code. After each step, with DOS at
its prompt and QEMU paused, every file of C: outside C:\\RD is read from a copy of the overlay;
"as it was" is every file and folder of them as before step 01:

  01 C:\\CUT\\DOS\\RDCUINS /Y: the WIN1-3 folder missing, refused with 1, nothing changed;
  02 C:\\DL\\DOS\\RDCUINS /Y /Q with a setting of the user's: installed from the download with
     Windows, 0;
  03 C:\\DL\\DOS\\RDCUINS /SHOW: 0, nothing changed;
  03R C:\\DL\\DOS\\RDCUINS /Y over the same version: 0, all as step 02 left it, with the user's
     setting, but for the log and the state file;
  04 lines and keys of another program added after Setup's, then RDCUUNI /Y: only this
     package's lines go; the start files are then put back;
  05 the earlier build's Setup with /ALL and one setting of the user's;
  06 C:\\DL\\DOS\\RDCUINS /Y over it: upgraded, the version and Windows recorded, 0;
  07 the state file naming version 9.9.9.9, RDCUINS /Y: refused with 6, nothing changed;
  08 the state file put back, RDCUUNI /Y: everything as it was, 0;
  09 C:\\DL\\DOS\\RDCUINS /Y /COMM /WAPI: RDCUCOMM.DRV and RDCUCSV.EXE in SYSTEM, comm.drv set,
     RDCUWAPI.COM's line in the batch file DOS starts with;
  10 RDCUUNI /Y: everything as it was, 0;
  11 C:\\DL\\DOS\\RDCUINS /Y again; on MS-DOS Windows is then started and left, so that the
     program group is made, on FreeDOS it is not started; then Ctrl+Alt+Del;
  12 RDCUUNI /Y after that restart: everything as it was, and Windows as its session left it.

The verdict is Setup's and the uninstaller's. How the driver itself behaved (its loading at
the restart, MSCDEX's drive letter, RDCUTRDO /T and, on MS-DOS, Windows started once more
while it is still in memory, both after step 12) is in result.json as "driver", not judged.

A step that does not end stops the reading, which then fails. result.json and the screens
are in the run's folder.

    python distrun.py --base DISK.IMG --system msdos622|fd14 [--windows-from IMG]
        --download DIR/rdc-usb-dos-<ver> --old DIR --run RUNDIR [--port N] [--qemu EXE]
        [--timeout SECONDS] [--keep-disk] [--check-inputs]

--old is an earlier download (its folders DOS and WIN1-3), or holds an earlier build's dos output (RDCUINS.EXE, RDCUUNI.EXE, RDCUDOS.SYS and what
goes beside them). The earlier Setup must be from before versions were recorded and must
know the start files of the DOS it runs on: FDCONFIG.SYS on FreeDOS. Every path
is an argument. Python 3 with pyfatfs.
"""

import argparse
import json
import os
import re
import shutil
import sys
import tempfile
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun  # noqa: E402
import instrun  # noqa: E402

START = ("/CONFIG.SYS", "/AUTOEXEC.BAT", "/FDCONFIG.SYS", "/FDAUTO.BAT")
INIS = ("/WINDOWS/SYSTEM.INI", "/WINDOWS/WIN.INI", "/WINDOWS/PROGMAN.INI")
IMAGES = ("RDCUENH.386", "RDCUW30.386")
# what the download must hold, whatever its own list says
NAMES = IMAGES + (
    "PLAT.386", "PLATCORE.BIN", "PLATDRV.SYS", "RDCUBTB.386", "RDCUENHB.386", "RDCUW30B.386", "RDCULAP.386",
    "RDCULAP.BIN", "RDCULAP.SYS", "RDCULAPC.EXE", "RDCULAPI.MOD",
    "OEMSETUP.INF", "RDCUATST.EXE", "RDCUBEEP.DRV", "RDCUBNCH.EXE", "RDCUBOOT.BIN", "RDCUCAM.EXE",
    "RDCUCD.SYS", "RDCUCOMM.DRV", "RDCUCORE.BIN", "RDCUCSV.EXE", "RDCUDOS.SYS", "RDCUDOX.SYS",
    "RDCUGRP.EXE", "RDCUINS.EXE", "RDCUMIX.EXE", "RDCUMKB.EXE", "RDCUMOUS.DRV",  "RDCUSBD.INI",
    "RDCUSERP.EXE", "RDCUSND.DRV", "RDCUTR12.EXE", "RDCUTR16.EXE", "RDCUTRDO.EXE", "RDCUTRFS.EXE",
    "RDCUUNI.EXE", "RDCUWAPI.COM", "RDCUWHL.EXE", "RDCUXFER.EXE")
COMM = ("RDCUCOMM.DRV", "RDCUCSV.EXE")      # copied into Windows' SYSTEM only, with /COMM
HELPER = ("RDCUDOX.SYS",)     # written by an update made in Windows alone
SETTINGS = "RDCUSBD.INI"
# what Setup makes in its folder besides the package's files
OWN = ("RDCUINS.INI", "RDCUINS.LOG", "RDCUSBD.CRC", "RDCUSBD.RDU")
OLD_NAMES = ("RDCUINS.EXE", "RDCUUNI.EXE", "RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUSBD.INI")
SETUP = "C:\\DL\\DOS\\RDCUINS"
REMOVE = "C:\\RDCUSB\\RDCUUNI"
STAGED = (".$$$", ".RD$", ".ST$", ".STG", ".SS$", ".SSG", ".PS$", ".PSG", ".U$0")
DEVICE = re.compile(rb"(?im)^[0-9]*[?!]?[ \t]*DEVICE(?:HIGH)?[ \t]*=[ \t]*C:\\RDCUSB\\RDCUDOS\.SYS(?=[ \t\r;]|$)")
# the lines Setup adds to a start file; the bases have none of them
# (on FreeDOS plain too, with no menu's choices before them: record 0009, section 4.2.1)
ADDED = re.compile(rb"(?i)DEVICE=C:\\RDCUSB\\RDCU(DOS|CD)\.SYS(?: /WINVXD:\d+)?|LASTDRIVE=Z|C:\\RDCUSB\\RDCUWAPI\.COM"
                   rb"|C:\\DOS\\MSCDEX\.EXE /D:RDCUCD01 /L:[A-Z]")
PAIR = re.compile(r"(;?)\s*(RdcUsb\w+)\s*=\s*(.*)", re.I)
USER = ("RdcUsbDosPointerSpeed", "150")     # the user's setting under the earlier build
SET = " /SET:%s=%s" % USER
OLD_SETUP = "C:\\OLD\\RDCUINS /ALL" + SET + " < NUL"
LIVE = ("LIV", [], "C:\\DL\\DOS\\RDCUTRDO /T")
CD_LETTER = b"F"        # the bases have C: alone, and the driver keeps two letters by default
GROUP = [("Read Me", "NOTEPAD.EXE C:\\RDCUSB\\MANUALS\\INDEX.TXT"), ("USB Tree", "C:\\RDCUSB\\RDCUTR16.EXE"),
         ("Volume Control", "C:\\RDCUSB\\RDCUMIX.EXE"), ("Camera", "C:\\RDCUSB\\RDCUCAM.EXE"),
         ("Uninstall", "C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE")]
LOADED = "the interface on INT 2Fh: multiplex id"      # in the log once the driver is resident
# the sections Setup adds to a Windows file, with their keys, and the one key it changes there
WIN_EDITS = (b"windows", b"run", {b"rdcusbgroup": [b"rdcusbgroupitems"]})
SYS_EDITS = (b"boot", b"comm.drv", {b"rdcusbcomm": [b"rdcusbcommhelper", b"rdcusboldcomm"]})
THIRD_SYS = b"REM third party line\r\n"
THIRD_INI = b"[ThirdParty]\r\nKey=1\r\n"
NEWER = b"[RdcUsbSetup]\r\nRdcUsbSetupVersion=9.9.9.9\r\n"


def dos(path):
    return "C:" + path.replace("/", "\\")


def rdu(path):
    """The name of the original Setup keeps of path."""
    return path.rsplit(".", 1)[0] + ".RDU"


def lines_of(data):
    """The lines that are not empty, in their order."""
    return [l for l in (data or b"").replace(b"\x1a", b"").split(b"\r\n") if l.strip()]


def parted(data, sec, key):
    """The lines of an INI file but for key's in sec and the RdcUsb sections; how many lines
    set key there; and those sections, {name: its keys, sorted}. All names in small letters."""
    rest, sets, ours, cur = [], 0, {}, b""
    for l in lines_of(data):
        m = re.match(rb"\s*\[\s*(.*?)\s*\]", l)
        name = l.partition(b"=")[0].strip().lower()
        if m:
            cur = m[1].lower()
            if cur.startswith(b"rdcusb"):
                ours.setdefault(cur, [])
                continue
        elif cur in ours:
            ours[cur] = sorted(ours[cur] + [name])
            continue
        elif cur == sec and name == key:
            sets += 1
            continue
        rest.append(l)
    return rest, sets, ours


def only_edited(old, new, edits):
    """new is old with the package's sections, each key once, and the one key set anew."""
    sec, key, ours = edits
    before = parted(old, sec, key)
    return parted(new, sec, key) == (before[0], max(before[1], 1), ours)


def package(download):
    """The files RDCUDIST.TXT lists, {name: bytes}, each held to its size and CRC-32."""
    built, pages = {}, 0
    with open(os.path.join(download, "dos", "RDCUDIST.TXT"), "rb") as f:
        lines = f.read().decode("ascii").splitlines()
    for line in lines:
        m = re.fullmatch(r"(DOS|WIN1-3) (\S+) (\d+) ([0-9A-F]{8})", line)
        if not m:
            pages += bool(re.match(r"MANUALS \S+ \d+ [0-9A-F]{8}$", line))
            continue
        with open(os.path.join(download, m[1].lower(), m[2]), "rb") as f:
            data = f.read()
        if len(data) != int(m[3]) or zlib.crc32(data) != int(m[4], 16):
            raise SystemExit("%s is not as RDCUDIST.TXT lists it" % m[2])
        built[m[2]] = data
    end = re.fullmatch(r"END (\d+) [0-9A-F]{8}", lines[-1]) if lines else None
    if not end or int(end[1]) != len(built) + pages or built.keys() != set(NAMES):
        raise SystemExit("RDCUDIST.TXT does not list the download's files; missing or not known here: "
                         + ", ".join(sorted(built.keys() ^ set(NAMES))))
    return built


def pairs(data):
    """The settings [RdcUsb] names, and those it sets, not commented out: [(name, value)]."""
    found = [m for m in (PAIR.fullmatch(l) for l in instrun.ini_lines(data, "RdcUsb")) if m]
    return {m[2] for m in found}, [(m[2], m[3]) for m in found if not m[1]]


def near(a, b):
    """Two pictures alike but for one small mark: a caret, or a clock's figures."""
    if a[:2] != b[:2]:
        return False
    box = instrun.changed_box(a, b, (0, 0) + a[:2])
    return box is None or box[2] - box[0] <= 48 and box[3] - box[1] <= 48


def released(old):
    """1 where --old is a whole earlier download, which records its version"""
    return os.path.isdir(os.path.join(old, "win1-3"))


def old_dos(old):
    """the folder of --old with its Setup and driver"""
    return os.path.join(old, "dos") if released(old) else old


class State:
    """Every file of C: outside C:\\RD with its bytes, its time and its read-only, hidden,
    system and archive bits, and the folders."""
    def __init__(self, fs):
        self.files, self.times, self.bits = {}, {}, {}
        self.dirs = set()
        for n in fs.listdir("/"):
            top, paths = "/" + n, ["/" + n]
            if n.upper() == "RD":
                continue
            if fs.isdir(top):
                paths = list(fs.walk.files(top))
                self.dirs |= {top.upper()} | {p.upper() for p in fs.walk.dirs(top)}
            for p in paths:
                self.add(fs, p)

    def add(self, fs, p):
        e = fs._get_dir_entry(p)
        self.files[p.upper()] = fs.readbytes(p)
        self.times[p.upper()] = (e.wrtdate, e.wrttime)
        self.bits[p.upper()] = e.attr & 0x27

    def changed(self, was, but="\0"):
        """The files and folders that are not as in was, those under but left out."""
        names = {p for p in self.files.keys() | was.files.keys()
                 if (self.files.get(p), self.bits.get(p)) != (was.files.get(p), was.bits.get(p))}
        return {p for p in names | (self.dirs ^ was.dirs) if not p.startswith(but + "/") and p != but}

    def wrote(self, was):
        """The files of was written since, also with the bytes they had."""
        return {p for p, t in was.times.items() if self.times.get(p) != t}

    def same(self, was):
        """No file written, not even with the bytes it had."""
        return not self.changed(was) and self.times == was.times

    def left(self):
        return [p for p in self.files if p.endswith(STAGED) or p.startswith("/RDCUTX.")]


class Dist(instrun.Inst):
    windows_edited = True               # Setup edits this Windows' WIN.INI and records it
    windows_name = "Windows 3.1"

    def __init__(self, a):
        self.version = re.search(r"rdc-usb-dos-([0-9.]+)$", os.path.basename(os.path.normpath(a.download))).group(1)
        self.built = package(a.download)
        old = re.search(r"rdc-usb-dos-([0-9.]+)$", os.path.basename(os.path.normpath(a.old)))
        if released(a.old) and not old:
            raise SystemExit("--old: an earlier download's folder is named rdc-usb-dos-<version>")
        self.old_version = old and old.group(1)
        self.cfg = "/FDCONFIG.SYS" if a.system == "fd14" else "/CONFIG.SYS"
        self.states, self.said, self.code = {}, {}, {}
        super().__init__(a)

    def plan(self):
        """The steps before the restart: (name, commands before it, the command judged or None)."""
        return [
            ("01", [], "C:\\CUT\\DOS\\RDCUINS /Y"),
            ("02", [], SETUP + " /Y /Q" + SET),
            ("03", [], SETUP + " /SHOW"),
            ("03R", [], SETUP + " /Y"),
            ("04", ["TYPE C:\\RD\\THIRD.SYS >> " + dos(self.cfg),
                    "TYPE C:\\RD\\THIRD.INI >> C:\\WINDOWS\\WIN.INI"], REMOVE + " /Y"),
            ("04B", self.back(), None),
            # an earlier Setup offers the start disk maker unless its input is redirected
            ("05", [], OLD_SETUP),
            ("06", [], SETUP + " /Y"),
            ("06B", ["COPY C:\\RDCUSB\\RDCUINS.INI C:\\RD\\KEEP.INI > NUL",
                     "COPY /Y C:\\RD\\NEWER.INI C:\\RDCUSB\\RDCUINS.INI > NUL"], None),
            ("07", [], SETUP + " /Y"),
            ("08", ["COPY /Y C:\\RD\\KEEP.INI C:\\RDCUSB\\RDCUINS.INI > NUL"], REMOVE + " /Y"),
            # the originals an earlier build took are kept (record 0048, section 10.3): the user's to delete
            ("08B", ["DEL C:\\*.RDU", "DEL C:\\WINDOWS\\*.RDU"], None),
            ("09", [], SETUP + " /Y /COMM /WAPI"),
            ("10", [], REMOVE + " /Y"),
            ("11", [], SETUP + " /Y"),
        ]

    def back(self):
        return ["COPY /Y C:\\RD\\ORIG\\%s %s > NUL" % (p.rsplit("/", 1)[1], dos(p)) for p in self.kept] + [
            "DEL C:\\*.RDU", "DEL C:\\WINDOWS\\*.RDU"]

    @staticmethod
    def batch(k, before, cmd):
        out = ["@ECHO OFF"] + before
        if cmd:
            out.append("%s > C:\\RD\\O%s.TXT" % (cmd, k))
            # the highest first: IF ERRORLEVEL n is true from n up
            out += ["IF ERRORLEVEL %d GOTO E%d" % (n, n) for n in range(7, -1, -1)]
            for n in range(7, -1, -1):
                out += [":E%d" % n, "ECHO ERR%d >> C:\\RD\\O%s.TXT" % (n, k), "GOTO DONE"]
        out += [":DONE", "ECHO STEP %s ENDED" % k]
        return ("\r\n".join(out) + "\r\n").encode("ascii")

    def prepare(self):
        a = self.a
        hostrun.make_disk(a.base, self.disk, a.qemu)
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            if a.windows_from:
                instrun.write_tree(fs, instrun.tree_files(a.windows_from, instrun.PRIMARY))

            def folder(src, dst):
                fs.makedirs(dst, recreate=True)
                for name in sorted(os.listdir(src)):
                    path = os.path.join(src, name)
                    if os.path.isfile(path) and re.fullmatch(r"[A-Z0-9_]{1,8}\.[A-Z0-9]{1,3}", name):
                        with open(path, "rb") as f:
                            fs.writebytes(dst + "/" + name, f.read())
            folder(os.path.join(a.download, "dos"), "/DL/DOS")
            folder(os.path.join(a.download, "win1-3"), "/DL/WIN1-3")
            folder(os.path.join(a.download, "dos"), "/CUT/DOS")
            if released(a.old):
                folder(old_dos(a.old), "/OLD/DOS")
                folder(os.path.join(a.old, "win1-3"), "/OLD/WIN1-3")
            else:
                folder(a.old, "/OLD")
            for d in ("/RD", "/RD/ORIG"):
                fs.makedir(d)
            self.kept = [p for p in START + INIS if fs.exists(p)]
            if self.cfg not in self.kept or not set(INIS) <= set(self.kept):
                raise SystemExit("the base has no %s or no Windows in C:\\WINDOWS" % self.cfg)
            for p in self.kept:
                data = fs.readbytes(p)
                # the reading adds lines at their end
                if b"\x1a" in data:
                    raise SystemExit("the base's %s has an end-of-file mark" % p)
                fs.writebytes("/RD/ORIG/" + p.rsplit("/", 1)[1], data)
                # the archive bit, which COPY sets when it puts them back
                e = fs._get_dir_entry(p)
                e.attr |= 0x20
                fs.fs.update_directory_entry(e.get_parent_dir())
            for name, data in (("THIRD.SYS", THIRD_SYS), ("THIRD.INI", THIRD_INI), ("NEWER.INI", NEWER)):
                fs.writebytes("/RD/" + name, data)
            for k, before, cmd in self.plan() + [LIVE, self.last()]:
                if cmd == OLD_SETUP and released(a.old):
                    cmd = "C:\\OLD\\DOS\\RDCUINS /Y" + SET + " < NUL"
                fs.writebytes("/RD/S%s.BAT" % k, self.batch(k, before, cmd))
        finally:
            fs.close()
        view.commit(self.dir)

    def last(self):
        return ("12", [], REMOVE + " /Y")

    def start(self):
        self.a.qmp_secs = 120           # a busy host answers late
        super().start()

    def look(self, k):
        """State k of the disk, with DOS at its prompt and QEMU paused, and what step k said."""
        if not self.ready("state " + k):
            raise RuntimeError("no prompt after step " + k)
        self.q.cmd("stop")
        try:
            # the disk writes through, so what DOS completed is in the file
            with tempfile.TemporaryDirectory(dir=self.dir) as temp:
                disk = os.path.join(temp, "copy.qcow2")
                shutil.copyfile(self.disk, disk)
                _, fs = hostrun._overlay_fs(disk, True)
                try:
                    self.states[k] = State(fs)
                    said = "/RD/O%s.TXT" % k
                    self.said[k] = fs.readbytes(said).decode("latin-1") if fs.exists(said) else ""
                finally:
                    fs.close()
        finally:
            self.q.cmd("cont")
        m = re.findall(r"^ERR(\d)", self.said[k], re.M)
        self.code[k] = int(m[0]) if len(m) == 1 else None

    def step(self, k):
        if not self.cmd("C:\\RD\\S%s.BAT" % k, "STEP %s ENDED" % k, self.a.timeout, "step %s ends" % k):
            raise RuntimeError("step %s did not end" % k)
        self.look(k)

    def restart(self, label):
        """Ctrl+Alt+Del, QEMU's reset seen, and the prompt of the new start."""
        before, resets = len(self.e9text()), len(self.q.reset_times)
        self.q.keys("ctrl", "alt", "delete")
        end = time.time() + 60
        while time.time() < end and len(self.q.reset_times) == resets:
            time.sleep(1)
            self.q.cmd("query-status")          # reads the events that came before its answer
        if len(self.q.reset_times) == resets:
            raise RuntimeError("no reset at " + label)
        time.sleep(15)
        self.res["checks"][label + ": the prompt"] = self.idle(240, label)
        if not self.res["checks"][label + ": the prompt"]:
            raise RuntimeError("no prompt after " + label)
        took = re.search(r"Drive ([A-Z]): = Driver RDCUCD01 unit 0", self.last_screen)
        self.res["driver"] = {"resident after the restart": LOADED in self.e9text()[before:],
                              "MSCDEX's letter": took[1] if took else None}

    def picture(self, secs, good):
        """The first picture that good() takes, looked for every 2 seconds, or None."""
        end = time.time() + secs
        while time.time() < end:
            time.sleep(2)
            f = self.rgb()
            if good(f):
                return f
        return None

    def windows_session(self, k):
        """Windows started and left. Program Manager is known by what it does: Alt+F4 brings its
        question, Esc gives the desktop back, and the answer ends Windows. No error screen does so."""
        c = self.res["checks"]
        self.cmd("CD \\WINDOWS", "C:\\WINDOWS>", 30, "CD to Windows")
        self.cmd("CLS", None, 30, "CLS before Windows")
        text = self.rgb()               # the empty screen with the prompt, in text mode
        if not self.ready("WIN"):
            raise RuntimeError("no prompt for WIN")
        self.type_dos("WIN\n")
        seen, end = [], time.time() + 420

        def steady(f):
            seen.append(f)
            last = seen[-5:]
            return f[:2] != text[:2] and f[1] >= 480 and len(last) == 5 and all(near(f, x) for x in last)
        asks = back = None
        while not back and time.time() < end:       # a steady picture can still be the logo
            seen.clear()
            desktop = self.picture(end - time.time(), steady)
            self.png("steady picture")
            if not desktop:
                break
            self.gui_key("alt", "f4")
            asks = self.picture(20, lambda f: f[:2] == desktop[:2] and not near(f, desktop))
            self.png("asked to end")
            self.gui_key("esc")
            back = asks and self.picture(20, lambda f: near(f, desktop))
        c[self.windows_name + " shows its desktop, and Program Manager answers"] = bool(asks and back)
        if not (asks and back):
            self.shot("Windows did not come up")
            raise RuntimeError("no Program Manager")
        if self.windows_edited:         # RDCUGRP.EXE, which run= starts, makes the group item by item
            time.sleep(60)
            desktop = self.rgb()
            self.png("before the end")
        self.gui_key("alt", "f4")
        self.picture(20, lambda f: not near(f, desktop))
        self.gui_key("ret")
        # the text page can hold an old prompt under a picture: the screen itself must be as before WIN
        c["Windows left: text mode and the prompt back"] = \
            bool(self.picture(120, lambda f: f[:2] == text[:2])) and self.cmd("CLS", None, 60, "CLS after Windows") and \
            bool(self.picture(20, lambda f: near(f, text)))
        self.png("after Windows")
        if not c["Windows left: text mode and the prompt back"]:
            raise RuntimeError("Windows did not end")
        if k:
            self.look(k)

    def driver_seen(self):
        """What the driver, in memory until the next restart, does after the last removal: only
        recorded. The states and the verdict are already taken."""
        checks, self.res["checks"] = self.res["checks"], {}
        try:
            self.step(LIVE[0])
            self.res["driver"]["RDCUTRDO /T"] = {"exit code": self.code["LIV"], "said": self.said["LIV"].split("\r\n")}
            if self.cfg == "/CONFIG.SYS":
                self.windows_session(None)
        except Exception as e:
            self.res["driver"]["stopped by"] = repr(e)
        finally:
            self.res["driver"]["seen"], self.res["checks"] = self.res["checks"], checks
            self.states.pop("LIV", None)

    def go(self):
        c = self.res["checks"]
        self.prepare()
        self.start()
        try:
            if not self.idle(240, "boot"):
                raise RuntimeError("no prompt at the start")
            time.sleep(8)
            self.look("00")
            for k, _, _ in self.plan():
                self.step(k)
            # before the driver is ever loaded: Windows' session is not its test
            if self.cfg == "/CONFIG.SYS":
                self.windows_session("W")
            self.restart("restart")
            self.step(self.last()[0])
            c["the reading reached its end"] = True
            self.driver_seen()
        except Exception as e:
            c["the reading reached its end"] = False
            self.res["stopped by"] = repr(e)
            print("stopped:", repr(e))
        finally:
            self.stop()
        if c["the reading reached its end"]:
            self.check()
        base = self.states.get("00")
        self.res["said"] = {k: v.split("\r\n") for k, v in self.said.items()}
        self.res["exit codes"] = self.code
        self.res["changed"] = {k: sorted(s.changed(base)) for k, s in self.states.items()} if base else {}
        self.res["start files"] = {k: {p: s.files[p].decode("latin-1") for p in START + INIS if p in s.files}
                                   for k, s in self.states.items()}
        with open(os.path.join(self.dir, "result.json"), "w") as f:
            json.dump(self.res, f, indent=1)
        if not self.a.keep_disk:
            os.remove(self.disk)
        bad = [k for k, v in c.items() if not v]
        print("%d checks, %d failed" % (len(c), len(bad)))
        for k in bad:
            print("FAILED:", k)
        return 1 if bad else 0

    # -- the checks -------------------------------------------------------------
    def untouched(self, k):
        """No file written but the start files and, where Setup edits Windows or the reading put
        its INI files back, those."""
        return self.states[k].wrote(self.states["00"]) <= set(self.kept if self.windows_edited else START)

    def as_before(self, k, what):
        c, s = self.res["checks"], self.states[k]
        c[what + ": no other file written"] = self.untouched(k)
        c[what + ": exit 0"] = self.code[k] == 0
        c[what + ": every file and folder as it was"] = not s.changed(self.states["00"])

    def shown(self, k, before):
        c, said = self.res["checks"], self.said[k]
        c[k + " /SHOW: exit 0, nothing written"] = self.code[k] == 0 and self.states[k].same(self.states[before])
        c[k + " /SHOW: this Setup, the installed version, the journal"] = \
            "This Setup: version " + self.version in said and \
            "Installed: version " + self.version in said and "Journal: none" in said

    def installed(self, k, what, comm=False, user=False):
        """The whole installation; comm: with /COMM and /WAPI, user: with the user's setting."""
        c, s, base = self.res["checks"], self.states[k], self.states["00"]
        c[what + ": exit 0, no staged file left"] = self.code[k] == 0 and not s.left()
        folder = {p[len("/RDCUSB/"):]: d for p, d in s.files.items() if p.startswith("/RDCUSB/")}
        want = {n: d for n, d in self.built.items() if n not in COMM + HELPER}
        c[what + ": every file of the package, each the download's"] = \
            want.keys() <= folder.keys() and all(folder[n] == d for n, d in want.items() if n != SETTINGS)
        text, sample = folder.get(SETTINGS, b""), want[SETTINGS]
        if user:
            names, sets = pairs(text)
            c[what + ": the user's setting kept, no other one set, the sample's all named"] = \
                sets == [USER] and pairs(sample)[0] <= names
        else:
            c[what + ": the settings file whole"] = b"[RdcUsb]" in text and lines_of(text) == lines_of(sample)
        c[what + ": no other file in the folder"] = folder.keys() <= want.keys() | set(OWN)
        self.start_files(s, what, comm)
        ini = folder.get("RDCUINS.INI", b"")
        c[what + ": the version recorded, and in the log"] = \
            instrun.ini_value(ini, "RdcUsbSetup", "RdcUsbSetupVersion") == self.version and \
            ("RDCUINS " + self.version).encode() in folder.get("RDCUINS.LOG", b"")
        edited = [p for p in START if p in base.files]
        if self.windows_edited:
            edited.append("/WINDOWS/WIN.INI")
            c[what + ": C:\\WINDOWS recorded"] = \
                (instrun.ini_value(ini, "RdcUsbSetup", "RdcUsbSetupWindows1") or "").upper() == "C:\\WINDOWS"
            win = s.files.get("/WINDOWS/WIN.INI")
            items = [tuple(i.split("|")) for i in (instrun.ini_value(win, "RdcUsbGroup", "RdcUsbGroupItems") or "").split(";")]
            c[what + ": the program group asked for, with every item"] = \
                "C:\\RDCUSB\\RDCUGRP.EXE" in instrun.run_entries(win) and \
                items == GROUP
            c[what + ": nothing else in WIN.INI changed or added"] = \
                only_edited(base.files["/WINDOWS/WIN.INI"], win, WIN_EDITS)
            c[what + ": nothing else in run="] = [e for e in instrun.run_entries(win) if "RDCUGRP" not in e] == \
                instrun.run_entries(base.files["/WINDOWS/WIN.INI"])
        if comm:
            edited.append("/WINDOWS/SYSTEM.INI")
            ini = s.files.get("/WINDOWS/SYSTEM.INI")
            c[what + ": the communications driver before it recorded, and the helper"] = \
                instrun.ini_value(ini, "RdcUsbComm", "RdcUsbCommHelper") == "1" and \
                (instrun.ini_value(ini, "RdcUsbComm", "RdcUsbOldComm") or "").endswith(
                    "comm.drv=" + instrun.ini_value(base.files["/WINDOWS/SYSTEM.INI"], "boot", "comm.drv"))
            c[what + ": nothing else in SYSTEM.INI changed or added"] = \
                only_edited(base.files["/WINDOWS/SYSTEM.INI"], s.files.get("/WINDOWS/SYSTEM.INI"), SYS_EDITS)
        new = {"/WINDOWS/SYSTEM/" + n for n in COMM} if comm else set()
        c[what + ": nothing else changed"] = \
            s.changed(base, "/RDCUSB") <= set(edited) | {rdu(p) for p in edited} | new and self.untouched(k)
        c[what + ": the original of each edited file kept, whole"] = all(
            s.files.get(rdu(p), None if s.files.get(p) != base.files[p] else base.files[p]) == base.files[p]
            for p in edited)

    def start_files(self, s, what, wapi):
        """Setup's lines once each in the files DOS starts with, every other line as it was."""
        c, base = self.res["checks"], self.states["00"]
        aut = "/FDAUTO.BAT" if self.cfg == "/FDCONFIG.SYS" else "/AUTOEXEC.BAT"
        # the FreeDOS base has its own LASTDRIVE line, and no MSCDEX.EXE
        msdos = self.cfg == "/CONFIG.SYS"
        want = {self.cfg: [b"RDCUDOS.SYS", b"RDCUCD.SYS"] + ([b"LASTDRIVE=Z"] if msdos else []),
                aut: ([b"RDCUWAPI.COM"] if wapi else []) + (
                    [b"MSCDEX.EXE /D:RDCUCD01 /L:" + CD_LETTER] if msdos else [])}
        for p, names in want.items():
            lines = lines_of(s.files.get(p))
            added = [l.upper() for l in lines if ADDED.fullmatch(l)]
            c["%s: Setup's lines in %s, once each" % (what, p[1:])] = \
                len(added) == len(names) and all(sum(n in l for l in added) == 1 for n in names)
            if p == self.cfg:
                # after every other DEVICE line, whatever menu choices it has, the CD's right after the driver's
                at = [i for i, l in enumerate(lines) if ADDED.fullmatch(l) and b"RDCUSB" in l.upper()]
                devices = [i for i, l in enumerate(lines)
                           if i not in at and re.match(rb"(?i)[0-9]*[?!]?\s*DEVICE(HIGH)?\??\s*=", l)]
                right = len(at) == 2 and b"RDCUDOS.SYS" in lines[at[0]].upper() and at[1] == at[0] + 1 and \
                    bool(devices) and max(devices) < at[0]
            else:
                # before anything that could load, jump or not return
                at = max([i for i, l in enumerate(lines) if ADDED.fullmatch(l)], default=0)
                right = all(ADDED.fullmatch(l) or re.match(rb"(?i)@?(ECHO|REM)\b", l) for l in lines[:at])
            c["%s: Setup's lines in %s at their place" % (what, p[1:])] = right
            c["%s: every other line of %s as it was" % (what, p[1:])] = \
                [l for l in lines if not ADDED.fullmatch(l)] == lines_of(base.files.get(p))

    def old_installed(self, k):
        """The earlier build is really there: its own driver, and no version recorded."""
        c, s = self.res["checks"], self.states[k]
        with open(os.path.join(old_dos(self.a.old), "RDCUDOS.SYS"), "rb") as f:
            driver = f.read()
        if released(self.a.old):
            self.was = instrun.ini_value(s.files.get("/RDCUSB/RDCUINS.INI", b""), "RdcUsbSetup", "RdcUsbSetupVersion")
            c[k + " the earlier version installs and records itself"] = \
                self.code[k] == 0 and s.files.get("/RDCUSB/RDCUDOS.SYS") == driver and \
                driver != self.built["RDCUDOS.SYS"] and self.was == self.old_version and self.was != self.version and \
                pairs(s.files.get("/RDCUSB/" + SETTINGS))[1] == [USER] and \
                len(DEVICE.findall(s.files.get(self.cfg, b""))) == 1
            return
        c[k + " the earlier build installs, with no version recorded"] = \
            self.code[k] == 0 and s.files.get("/RDCUSB/RDCUDOS.SYS") == driver and \
            driver != self.built["RDCUDOS.SYS"] and "/RDCUSB/RDCUINS.INI" not in s.files and \
            pairs(s.files.get("/RDCUSB/" + SETTINGS))[1] == [USER] and \
            len(DEVICE.findall(s.files.get(self.cfg, b""))) == 1

    def upgraded(self, k):
        self.installed(k, k + " upgraded", user=True)
        if released(self.a.old):
            self.res["checks"][k + " the upgrade names the earlier version"] = str(self.was) in self.said[k]
            return
        self.res["checks"][k + " the upgrade says the earlier build had no version"] = \
            "made before versions were recorded" in self.said[k]

    def rerun(self, k, before):
        """Setup over its own version: only its log and its state file may differ."""
        self.installed(k, k + " run again", user=True)
        self.res["checks"][k + " run again: nothing else changed"] = \
            self.states[k].changed(self.states[before]) <= {"/RDCUSB/RDCUINS.LOG", "/RDCUSB/RDCUINS.INI"}

    def removed_old(self, k, old):
        """As it was, but for the originals the earlier build took at step old, each whole."""
        c, s, base = self.res["checks"], self.states[k], self.states["00"]
        if released(self.a.old):
            return self.as_before(k, k + " removed after the upgrade")
        kept = {rdu(p): base.files[p] for p in self.kept if rdu(p) in self.states[old].files}
        c[k + " removed after the upgrade: exit 0"] = self.code[k] == 0
        c[k + " removed after the upgrade: as it was, the earlier build's originals kept whole"] = \
            rdu(self.cfg) in kept and s.changed(base) == kept.keys() and self.untouched(k) and \
            all(s.files.get(p) == d for p, d in kept.items())

    def check(self):
        c, st, said, code, base = self.res["checks"], self.states, self.said, self.code, self.states["00"]
        c["01 WIN1-3 missing: exit 1, the folder named, nothing written"] = \
            code["01"] == 1 and "WIN1-3 is missing" in said["01"] and st["01"].same(base)
        self.installed("02", "02 installed from the download", user=True)
        c["02 /Q: no routine line, the outcome printed"] = "is installed" in said["02"] and \
            "Installing to" not in said["02"] and "files copied" not in said["02"]
        self.shown("03", "02")
        self.rerun("03R", "03")
        c["03 /SHOW: Windows"] = re.search(r"C:\\WINDOWS: set up", said["03"], re.I) is not None
        s, edited = st["04"], {self.cfg: THIRD_SYS, "/WINDOWS/WIN.INI": THIRD_INI}
        c["04 removed after another program's edits: exit 0, nothing else left or changed"] = \
            code["04"] == 0 and s.changed(base) <= edited.keys() | {rdu(p) for p in edited} and \
            all(s.files.get(rdu(p)) == base.files[p] for p in edited)
        c["04 the other program's lines are left, and every line of the user's, in their order"] = all(
            lines_of(s.files.get(p)) == lines_of(base.files[p] + b"\r\n" + d) for p, d in edited.items())
        c["the rig: everything put back before 05 and before 09"] = \
            not st["04B"].changed(base) and not st["08B"].changed(base)
        self.old_installed("05")
        self.upgraded("06")
        c["07 a downgrade: exit 6, the version named, nothing written"] = \
            code["07"] == 6 and "Version 9.9.9.9 is installed" in said["07"] and st["07"].same(st["06B"]) and \
            st["06B"].changed(st["06"]) == {"/RDCUSB/RDCUINS.INI"} and \
            st["07"].files["/RDCUSB/RDCUINS.INI"] == NEWER
        self.removed_old("08", "05")
        self.installed("09", "09 /COMM from the download", comm=True)
        s = st["09"]
        c["09 RDCUCOMM.DRV and RDCUCSV.EXE the download's in SYSTEM, [boot] comm.drv set"] = \
            all(s.files.get("/WINDOWS/SYSTEM/" + n) == self.built[n] for n in COMM) and \
            (instrun.ini_value(s.files["/WINDOWS/SYSTEM.INI"], "boot", "comm.drv") or "").upper() == COMM[0]
        c["09, 10 nothing said of an interrupted run"] = \
            "interrupted" not in said["09"] and "interrupted" not in said["10"]
        self.as_before("10", "10 removed after /COMM")
        self.installed("11", "11 installed for the restart")
        if "W" in st:
            self.group_gone("W", "12")
        else:
            self.as_before("12", "12 removed after the restart")

    def group_gone(self, w, k):
        """The program group made in Windows' session (state w) and taken out again by step k."""
        c, base, s, ran = self.res["checks"], self.states["00"], self.states[k], self.states[w]
        made = {p: instrun.grp_info(d) for p, d in ran.files.items() if p.endswith(".GRP") and p not in base.files}
        group = next(iter(made.values()), None) if len(made) == 1 else None
        pm, win = "/WINDOWS/PROGMAN.INI", "/WINDOWS/WIN.INI"
        c["the program group made in Windows, with every item, and named in PROGMAN.INI"] = \
            bool(group) and group["name"] == instrun.GRPNAME and \
            sorted((t, cmd.upper()) for t, cmd in group["items"]) == sorted(GROUP) and \
            any(l.upper().endswith(next(iter(made)).rsplit("/", 1)[1]) for l in instrun.ini_lines(ran.files[pm], "Groups"))
        asked = parted(ran.files[win], b"windows", b"run")
        c["the group's request gone from WIN.INI once it is made, run= as it was"] = \
            not asked[2] and instrun.run_entries(ran.files[win]) == instrun.run_entries(base.files[win])
        c[k + " removed after the restart: exit 0"] = self.code[k] == 0
        c[k + " every file and folder outside Windows as it was"] = not s.changed(base, "/WINDOWS")
        since = {p for p in s.changed(ran) | s.wrote(ran) if p.startswith("/WINDOWS")}
        c[k + " no other file of Windows changed or written since its session"] = \
            since <= {pm, win, rdu(win)} | made.keys() and not made.keys() & s.files.keys() and \
            s.files.get(rdu(win), base.files[win]) == base.files[win]
        c[k + " no other line of PROGMAN.INI changed since the session"] = \
            [l for l in lines_of(s.files[pm]) if not l.startswith(b"Order")] == \
            [l for l in lines_of(ran.files[pm]) if not l.startswith(b"Order")
             and not any(l.upper().endswith(p.rsplit("/", 1)[1].encode()) for p in made)]
        c[k + " the group out of PROGMAN.INI, the user's groups in their order"] = \
            instrun.ini_lines(s.files[pm], "Groups") == instrun.ini_lines(base.files[pm], "Groups") and \
            instrun.ini_value(s.files[pm], "Settings", "Order") == instrun.ini_value(base.files[pm], "Settings", "Order")
        now, then = parted(s.files[win], b"windows", b"run"), parted(ran.files[win], b"windows", b"run")
        c[k + " WIN.INI's lines as the session left them, none of the package's"] = \
            now[0] == then[0] and now[1] <= 1 and not now[2] and \
            instrun.run_entries(s.files[win]) == instrun.run_entries(base.files[win])


def parse(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=("msdos622", "fd14"))
    ap.add_argument("--windows-from", default="")
    ap.add_argument("--download", required=True)
    ap.add_argument("--old", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--timeout", type=int, default=600, help="seconds a step may take")
    ap.add_argument("--port", type=int, default=4493)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--keep-disk", action="store_true")
    ap.add_argument("--check-inputs", action="store_true", help="look at the inputs and stop")
    a = ap.parse_args(argv)
    if a.system == "fd14" and not a.windows_from:
        ap.error("fd14 needs --windows-from")
    # what instrun.py's Inst reads
    for name, value in dict(driver=old_dos(a.old), inst=os.path.join(a.download, "dos"), win=None, second_from="",
                            legacy_only="", manual="", winusb="", untouched_from=[], second_dir="WIN2",
                            hc="uhci", ram=32, start_windows=False).items():
        setattr(a, name, value)
    return ap, a


def main(reading=Dist):
    ap, a = parse()
    need = [a.base, os.path.join(a.download, "dos", "RDCUDIST.TXT")]
    need += [os.path.join(a.download, "win1-3", n) for n in IMAGES]
    need += [os.path.join(old_dos(a.old), n) for n in OLD_NAMES] + ([a.windows_from] if a.windows_from else [])
    missing = [p for p in need if not os.path.isfile(p)]
    if missing:
        ap.error("not there: " + ", ".join(missing))
    package(a.download)
    if a.check_inputs:
        print("inputs OK")
        return 0
    return reading(a).go()


if __name__ == "__main__":
    sys.exit(main())
