#!/usr/bin/env python3
"""winsetrun.py - SETUP.EXE of the assembled download started in Windows 3.x (design record
0053, section 8) in QEMU, driven by the steps of docs/using/dos-driver-install.md, "Installing
from Windows 3.x", and nothing else.

Test code, not a driver of this project. It takes an installed DOS guest's disk image with
Windows 3.0, 3.1 or 3.11 in C:\\WINDOWS, makes a qcow2 overlay of it in the run's folder (the
base image only read), writes the whole download into C:\\DL and starts Windows. SETUP.EXE is
started by Program Manager's File, Run. --case:

  full     install in SETUP.EXE's window, a restart, Windows started and left; the same again, an update; then Remove,
           everything: CONFIG.SYS, AUTOEXEC.BAT and C:\\WINDOWS byte for byte as before, but for
           PROGMAN.INI, whose groups alone are compared
  cancel   Cancel in the main window, in the summary and, on Windows 3.0, where the command is
           shown: no file of the disk changed or added
  part     install in the window, then the built-in part ticked and, again, not ticked
  diskfull the disk with --leave KB free, too few even for the copy into C:\\RDCUSB: a new
           installation stops on its last page, Windows goes on, and every start file is as it was
  badkit   the download without its WIN1-3 folder: as diskfull
  letter   a RAM disk after the driver: the CD letter Setup suggests, from DOS and from
           Windows; then a removal beside another product's PLATDRV.SYS line
  upgrade  an earlier download, --old, installed first, then this one over it, then removed
  dosprompt  C:\\DL\\SETUP.EXE /SHOW typed at the prompt: RDCUINS answers, nothing changes

What a run judges is the disk: the two start files line by line, the root's names, C:\\WINDOWS
and the download file by file, C:\\RDCUSB's files byte for byte against the download, WIN.INI's
and PROGMAN.INI's lines, the group file Program Manager made, and what Setup says in DOS. What
it does NOT judge, and no result of it claims: which window a picture shows and what it says
(a person reads the pictures; on Windows 3.0 also the command the window names); that a key
reached the screen it was meant for (a case whose keys went astray fails on the disk, except
cancel, which shows only that nothing changed); when the file of choices is written; that the
PC restarted after a removal; DOS's exit status of SETUP.EXE; why a copy failed on the full
disk; that the base image is the Windows --windows says; on Windows 3.0, that nothing starts
Windows by itself after a failure (the rig types WIN at the first prompt).

Which enhanced mode images Setup installs, and what it does to Windows for them, goes by each
row of scripts/enhgate.txt (--gate names another copy); a download whose Setup disagrees with
the file is refused. With the row of the guest's Windows open the rig expects what Setup does
on a PC with a PS/2 mouse and no serial or bus one named by a DOS mouse driver, as QEMU's is:
the line's /WINVXD: selector, RDCUMOUS.DRV as SYSTEM.INI's mouse driver with the old one
saved, the wheel helper in WIN.INI's load= (which the base must have empty), Windows for
Workgroups 3.11 edited too; it does not judge that the mouse moves in Windows.

    python winsetrun.py --base DISK.IMG --download DIR/rdc-usb-dos-<ver> --windows 30|31|311
        --run RUNDIR [--gate FILE] [--winflag /S] [--case full] [--leave KB] [--port N] [--qemu EXE]
        [--keep-disk] [--check-inputs]

result.json, the screens and the pictures of each window are in the run's folder. The pictures
are looked at by a person: the rig reads no text in Windows. On Windows 3.0 the rig types the
command the guide names and does not read the one the window shows, so a run counts only with the
picture of that window ("... command") read against it. Python 3 with pyfatfs.
"""

import argparse
import json
import os
import re
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun  # noqa: E402
import instrun  # noqa: E402

CASES = ("full", "cancel", "diskfull", "badkit", "dosprompt", "part", "letter", "upgrade")
# what the last page holds where a case stops for its own reason
FAILURES = {"diskfull": rb"Cannot copy C:\\DL\\[!-~]+ to C:\\",
            "badkit": rb"the folder C:\\[!-~]*WIN1-3 is missing"}
START = ("/CONFIG.SYS", "/AUTOEXEC.BAT")
COMMAND = "C:\\DL\\DOS\\RDCUINS /CHOICES"
REMOVE = "C:\\RDCUSB\\RDCUUNI /Y /REBOOT"
CHOICES = "/RDCUSET.INI"
# the group's items (src/installer/rdcusetu.c, grp_make), with the whole download
GROUP = "RDC USB"
ITEMS = (("Read Me", "NOTEPAD.EXE C:\\RDCUSB\\MANUALS\\INDEX.TXT"), ("USB Tree", "C:\\RDCUSB\\RDCUTR16.EXE"),
         ("Volume Control", "C:\\RDCUSB\\RDCUMIX.EXE"), ("Camera", "C:\\RDCUSB\\RDCUCAM.EXE"),
         ("Uninstall", "C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE"))
# Setup's own files beside them, and the DOS driver's mark of its settings file where it is there
OWN = {"RDCUINS.INI", "RDCUINS.LOG"}
MAY = {"RDCUSBD.CRC", "RDCULAP.ANS"}   # the latter where the download has the built-in part
# what the rig appends to the settings file before the update: it has to stay
SEED = b"; rig: the user's own line\r\n"
# the files of the download's list that Setup copies only with /COMM, which no case gives
COMM_ONLY = {"RDCUCOMM.DRV", "RDCUCSV.EXE"}
# the enhanced mode images, which Setup copies for an open row of scripts/enhgate.txt alone,
# and each Windows' own
IMAGES = {"30": "RDCUW30.386", "31": "RDCUENH.386", "311": "RDCUENH.386"}
SELECTOR = {"30": 30, "31": 31, "311": 31}
GATE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "scripts", "enhgate.txt")
MOUSEDRV = b"rdcumous.drv"
MOUSEDESC = b"USB mouse with wheel (RDC)"
WHEEL = b"C:\\RDCUSB\\RDCUWHL.EXE"


def staged_copy(screen):
    """1 where Setup says a copy from the download into its folder failed, by the staged name it
    gives that copy (rdcuedit.c, f_stage: a base of under eight takes the extension's letter)"""
    return any(to == (name if len(name) == 8 else name + ext[0]) for name, ext, to in re.findall(
        r"(?m)^ *Cannot copy C:\\DL\\(?:DOS|WIN1-3)\\([^\\ .]+)\.([^\\ .]+) to C:\\RDCUSB\\([^\\ .]+)\.\$\$\$", screen))


def open_images(path):
    """the images whose rows of the gate file are open"""
    rows = {}
    with open(path, "rb") as f:
        for line in f.read().decode("ascii").splitlines():
            words = line.split()
            if words and not words[0].startswith("#"):
                if len(words) < 3 or words[2] not in ("open", "closed"):
                    raise SystemExit("%s: a row that is neither open nor closed: %s" % (path, line))
                if words[0] in rows:
                    raise SystemExit("%s: two rows for %s" % (path, words[0]))
                rows[words[0]] = words[2]
    if set(rows) != set(IMAGES.values()):
        raise SystemExit("%s: not one row for each image" % path)
    return {name for name, state in rows.items() if state == "open"}


# the mark of the sound part an image holds; the settings a new installation writes off where
# the part is not chosen (design record 0055, section 2): no Thunderbolt controller in this PC,
# and programs' own transfers never chosen unasked; the Bluetooth bridge's VxD
SOUND_PART = b"RDCUPART:SOUND:1"
PARTS_OFF = (b"RdcUsbDosNoTb", b"RdcUsbDosNoXfer")
BT_VXD = "RDCUBTB.386"


def settings_want(shipped):
    """RDCUSBD.INI as a new installation on a PC with no Thunderbolt leaves it"""
    for key in PARTS_OFF:
        old = b";" + key + b"=0\r\n"
        if shipped.count(old) != 1:
            raise SystemExit("the settings file has no one line " + old.decode("ascii").strip())
        shipped = shipped.replace(old, key + b"=1\r\n")
    return shipped


def section_end(want, name):
    """where a line goes to be the last of section name"""
    at = next(i for i, x in enumerate(want) if x.lower() == b"[" + name.lower() + b"]")
    return next((i for i in range(at + 1, len(want)) if want[i].startswith(b"[")), len(want))


def system_want(before, bluetooth=False, sound=False):
    """SYSTEM.INI's lines once RDCUMOUS.DRV is the mouse driver: the two values replaced, the
    old ones saved in [RdcUsb]; before them the Bluetooth bridge's line and, where the image
    holds the sound part, the sound driver's three keys (design record 0055, section 3.1)"""
    want, old, section = [], {}, b""
    for line in lines(before):
        if line.startswith(b"["):
            section = line.strip(b"[] \t").lower()
        elif section in (b"boot", b"boot.description") and re.match(rb"(?i)[ \t]*mouse\.drv[ \t]*=", line):
            old[section] = line.split(b"=", 1)[1].strip()
            line = b"mouse.drv=" + (MOUSEDRV if section == b"boot" else MOUSEDESC)
        want.append(line)
    saved = []
    if bluetooth:
        want.insert(section_end(want, b"386Enh"), b"device=C:\\RDCUSB\\" + BT_VXD.encode("ascii"))
        saved.append(b"RdcUsbBtVxd=" + BT_VXD.encode("ascii"))
    if sound:
        for key, note in ((b"wave", b"RdcUsbOldWave="), (b"midi", b"RdcUsbOldMidi="), (b"aux", b"RdcUsbOldAux=")):
            want.insert(section_end(want, b"drivers"), key + b"=rdcusnd.drv")
            saved.append(note)
    return want + [b"[RdcUsb]"] + saved + [b"RdcUsbOldMouse=" + old.get(b"boot", b""),
                                           b"RdcUsbOldMouseDesc=" + old.get(b"boot.description", b"")]


def wheel_want(before):
    """WIN.INI's lines with the wheel helper: an empty load= takes it, its section follows"""
    want = [b"load=" + WHEEL if re.match(rb"(?i)load[ \t]*=[ \t]*$", x) else x for x in before]
    return want + [b"[RdcUsbWheel]", b"RdcUsbWheelLines=3", b"RdcUsbWheelInvert=0"]


def manifest(download):
    """the download's version and files, {name: bytes}, each held to the size and CRC-32 that
    dos/RDCUDIST.TXT lists"""
    with open(os.path.join(download, "dos", "RDCUDIST.TXT"), "rb") as f:
        rows = [row.split() for row in f.read().decode("ascii").splitlines()]
    files = {}
    for folder, name, size, crc in rows[1:-1]:
        with open(os.path.join(download, "dos" if folder == "DOS" else folder, name), "rb") as f:
            data = f.read()
        if len(data) != int(size) or zlib.crc32(data) != int(crc, 16):
            raise SystemExit("%s is not as RDCUDIST.TXT lists it" % name)
        files[name] = (folder, data)
    return rows[0][2], files


def fingerprint(data):
    """a file's size and CRC-32 as Setup records them"""
    return b"%d %08X" % (len(data), zlib.crc32(data))


def sections(data):
    """{section: {KEY: value}} of an INI file"""
    got, at = {}, None
    for line in (data or b"").splitlines():
        if line.startswith(b"["):
            at = got.setdefault(line.strip(b"[] ").decode("latin-1"), {})
        elif at is not None and b"=" in line:
            key, value = line.split(b"=", 1)
            at[key.decode("latin-1").upper()] = value.strip()
    return got


def group_file(grp):
    """(name, [(item, command)]) of a Program Manager group file: the name's offset at 22, the
    count at 32, the items' offsets after it, each item's icon position at its offsets 0 and 2,
    its name and command named at its offsets 18 and 20. The items are given as the window shows
    them, row by row: the file holds the item added last first. None where the file is not such a
    file"""
    def word(at):
        return int.from_bytes(grp[at:at + 2], "little")

    def text(at):
        return grp[at:].split(b"\0")[0].decode("latin-1")

    if grp[:4] != b"PMCC":
        return None
    def place(at):
        x, y = (word(i) - 0x10000 if word(i) & 0x8000 else word(i) for i in (at, at + 2))
        return y, x

    items = sorted((word(34 + 2 * i) for i in range(word(32)) if word(34 + 2 * i)), key=place)
    return text(word(22)), [(text(word(at + 18)), text(word(at + 20)).upper()) for at in items]


def group_items(grp):
    """(name, the items) of a group file of Windows 3.0, each item as everything it holds but
    where it lies in the file: its command, name, icon file and number, its place in the window
    and the icon's own bytes. None where the file is not such a file, whole: each name and icon lies after
    the item table and within the group's length at offset 6, which is the file's"""
    def word(at):
        return int.from_bytes(grp[at:at + 2], "little")

    def part(at, size, low=0):
        if (size and at < low) or at + size > len(grp):
            raise ValueError
        return grp[at:at + size]

    def text(at):
        end = grp.find(b"\0", at)
        if end < 0 or at < table:
            raise ValueError
        return grp[at:end]

    try:
        if part(0, 34)[:4] != b"PMCC" or word(6) != len(grp):
            return None
        table = 34 + 2 * word(32)
        part(34, table - 34)
        items = []
        for at in (word(34 + 2 * i) for i in range(word(32))):
            if not at:
                continue
            if at < table:
                return None
            part(at, 24)
            icon = tuple(part(word(at + where), word(at + size), table)
                         for size, where in ((6, 12), (8, 14), (10, 16)))
            items.append((text(word(at + 18)), text(word(at + 20)), text(word(at + 22)), word(at + 4), part(at, 4)) + icon)
        return text(word(22)), sorted(items)
    except ValueError:
        return None


# the two groups Windows 3.0's Program Manager writes again on its own; Setup names neither
SAVED_30 = ("/WINDOWS/ACCESSOR.GRP", "/WINDOWS/GAMES.GRP")


def same_group(path, old, new, named):
    """one of SAVED_30, named by Program Manager, written again with nothing of an item changed
    (Windows 3.0 keeps no working folder or shortcut key)"""
    a, b = group_items(old or b""), group_items(new or b"")
    return (path.upper() in SAVED_30 and ("C:" + path.upper().replace("/", "\\")).encode("ascii") in named
            and a is not None and a == b)


def rewrite(fs, path, data):
    """an existing file given other contents: as a new file, since pyfatfs cannot open a file of
    more than one cluster to write it from its start ("FREE_CLUSTER mark found")"""
    fs.remove(path)
    fs.writebytes(path, data)


def one_empty_line_more(old, new):
    """1 where new is old with exactly one empty line put in"""
    x, y = old.splitlines(True), new.splitlines(True)
    return len(y) == len(x) + 1 and any(v == b"\r\n" and y[:i] + y[i + 1:] == x for i, v in enumerate(y))


def lines(data):
    """the lines of an INI file that hold anything"""
    # a DOS end mark, which an edit keeps at the end, is no line
    return [line.rstrip() for line in (data or b"").rstrip(b"\x1a").splitlines() if line.strip()]


def config_want(before, selector=0):
    """CONFIG.SYS after Setup: the two drivers after the last DEVICE line, LASTDRIVE=Z at the end;
    the driver's line names the enhanced mode image where one is installed for this Windows"""
    old = (before or b"").splitlines()
    at = max([i for i, x in enumerate(old) if re.match(rb"(?i)[ \t]*device(high)?[ \t]*=", x)], default=-1)
    driver = b"DEVICE=C:\\RDCUSB\\RDCUDOS.SYS" + (b" /WINVXD:%d" % selector if selector else b"")
    return (old[:at + 1] + [driver, b"DEVICE=C:\\RDCUSB\\RDCUCD.SYS"]
            + old[at + 1:] + [b"LASTDRIVE=Z"])


def autoexec_want(before):
    """AUTOEXEC.BAT after Setup: MSCDEX before the first SMARTDRV or WIN, else at the end. The
    guests' one hard disk is C:, so D: is the first free letter; two are reserved: F:"""
    old = (before or b"").splitlines()
    at = next((i for i, x in enumerate(old) if re.match(
        rb"(?i)[ \t]*@?[ \t]*((lh|loadhigh)[ \t]+)?(\S*[\\:])?(smartdrv|win)(\.(exe|com|bat))?([ \t/]|$)", x)),
        len(old))
    return old[:at] + [b"C:\\DOS\\MSCDEX.EXE /D:RDCUCD01 /L:F"] + old[at:]


def leave_room(fat, kb):
    """the overlay's disk with kb KB free: the free clusters past that marked bad, which DOS
    leaves alone, so that no file is added. (left, taken)"""
    values = fat.FAT_CLUSTER_VALUES[fat.fat_type]
    free = [i for i, v in enumerate(fat.fat) if i >= 2 and v == values["FREE_CLUSTER"]]
    keep = kb * 1024 // fat.bytes_per_cluster
    for i in free[keep:]:
        fat.fat[i] = values["BAD_CLUSTER"]
    fat.flush_fat()
    return len(free[:keep]), len(free[keep:])


class WinSet(instrun.Inst):
    def enhanced(self):
        """1 where this Windows' own row is open"""
        return IMAGES[self.a.windows] in self.a.open

    def saved_again(self, label, path, old, new):
        """1 where the change of a group file is the one accepted on Windows 3.0 (same_group),
        and then the run's record names it"""
        ok = self.a.windows == "30" and same_group(path, old, new, [g for _, g in self.groups(self.before[2])])
        if ok:
            self.res.setdefault(label + ": groups Windows saved again, accepted", []).append(path)
        return ok

    def check(self, what, ok):
        self.res["checks"][what] = bool(ok)
        return bool(ok)

    def must(self, what, ok):
        if not self.check(what, ok):
            self.png("stopped at " + re.sub(r"[^A-Za-z0-9 ]", "", what)[:40])
            self.shot("stopped: " + what)
            raise RuntimeError(what)

    def physical(self, at, size):
        path = os.path.join(self.dir, "m%d.bin" % at)
        if os.path.exists(path):
            os.remove(path)
        self.q.cmd("pmemsave", val=at, size=size, filename=path)
        for _ in range(100):
            if os.path.exists(path) and os.path.getsize(path) == size:
                break
            time.sleep(0.05)
        with open(path, "rb") as f:
            return f.read()

    def shot(self, label):
        """the text the machine shows: the BIOS's video mode and displayed page; nothing in a
        graphics mode, whatever text memory still holds"""
        self.n += 1
        bda = self.physical(0x449, 7)
        rows = [""] * 25
        if bda[0] in (2, 3, 7):
            page = int.from_bytes(bda[5:7], "little")
            raw = self.physical((0xB0000 if bda[0] == 7 else 0xB8000) + page, 4000)
            rows = [bytes(raw[(r * 80 + c) * 2] for c in range(80)).decode("cp437").rstrip() for r in range(25)]
        self.res["screens"]["%02d %s" % (self.n, label)] = rows
        self.last_screen = "\n".join(rows)
        return self.last_screen

    def fresh(self, command, secs, label):
        """command typed on a cleared screen, done at the next prompt: the screen from the
        command to that prompt, or "" """
        if not self.cmd(command, None, secs, label):
            return ""
        rows = [x for x in self.last_screen.split("\n") if x.strip()]
        return "\n".join(rows) if rows and command.split()[0] in rows[0] else ""

    def prepare(self):
        a = self.a
        hostrun.make_disk(a.base, self.disk, a.qemu)
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            for whole, at, top, names in [(d, at, top, names) for d, at in ((a.download, "/DL"), (a.old, "/OL")) if d
                                          for top, _, names in os.walk(d)]:
                rel = os.path.relpath(top, whole).replace(os.sep, "/").upper()
                if rel.split("/")[0] == "WIN1-3" and a.case == "badkit":
                    continue
                dst = at if rel == "." else at + "/" + rel
                fs.makedirs(dst, recreate=True)
                for name in names:
                    if re.fullmatch(r"[A-Za-z0-9_$~-]{1,8}(\.[A-Za-z0-9_$~-]{1,3})?", name):
                        with open(os.path.join(top, name), "rb") as f:
                            fs.writebytes(dst + "/" + name.upper(), f.read())
            if not fs.exists("/DL/SETUP.EXE"):
                raise SystemExit("the download has no SETUP.EXE at its top")
            self.version, self.files = manifest(a.download)
            for name, (folder, data) in self.files.items():
                if folder != "DOS" and a.case == "badkit":
                    continue
                path = "/DL/%s/%s" % (folder.upper(), name)
                if not fs.exists(path) or fs.readbytes(path) != data:
                    raise SystemExit("the disk's %s is not the download's" % path)
            with open(os.path.join(a.download, "SETUP.EXE"), "rb") as f:
                if fs.readbytes("/DL/SETUP.EXE") != f.read():
                    raise SystemExit("the disk's SETUP.EXE is not the download's")
            if a.case == "diskfull":
                self.res["free clusters left, and taken"] = leave_room(fs.fs, a.leave)
            if a.case == "badkit" and fs.exists("/DL/WIN1-3"):
                raise SystemExit("the bad download still has WIN1-3")
            self.before = self.state(fs)
        finally:
            fs.close()
        view.commit(self.dir)

    @staticmethod
    def state(fs):
        files = {p: fs.readbytes(p) if fs.exists(p) else None for p in START}
        root = sorted(n.upper() for n in fs.listdir("/"))
        return files, root, instrun.tree_state(fs, "/WINDOWS"), instrun.tree_state(fs, "/DL")

    def now(self):
        """the disk's state while DOS is at its prompt or QEMU has ended"""
        _, fs = hostrun._overlay_fs(self.disk, True)
        try:
            ini = fs.readbytes("/RDCUSB/RDCUINS.INI") if fs.exists("/RDCUSB/RDCUINS.INI") else None
            return self.state(fs), ini
        finally:
            fs.close()

    def graphics(self):
        """Windows' screen, not DOS's text of 720 by 400"""
        w, h = self.rgb()[:2]
        return h in (350, 480, 600) and w in (640, 800)

    def still(self, secs, graphic):
        """the wanted kind of screen, the same picture for five seconds but for a caret"""
        end, last, since = time.time() + secs, None, time.time()
        while time.time() < end:
            frame = self.rgb()
            if last is None or frame[:2] != last[:2] or not instrun.same_text(last[2], frame[2]):
                last, since = frame, time.time()
            elif time.time() - since > 5 and self.graphics() == graphic:
                return True
            time.sleep(1)
        return False

    def windows(self, label):
        self.must(label + ": the prompt", self.idle(240, label))
        # enhanced mode of 3.0 returns to the prompt when started from another current folder
        self.type_dos("CD \\\n")
        self.must(label + ": the root folder", self.idle(60, label))
        self.type_dos(("C:\\WINDOWS\\WIN " + self.a.winflag).rstrip() + "\n")
        self.must(label + ": Windows started", self.still(self.a.win_wait, True))
        self.png(label)

    def leave_windows(self, label):
        self.close_window("Program Manager")
        time.sleep(2)
        self.gui_key("ret")
        self.must(label + ": Windows left", self.idle(90, label))

    def setup(self, label):
        """File, Run, C:\\DL\\SETUP.EXE: its main window"""
        closed = self.program_run("C:\\DL\\SETUP.EXE")
        # the search for Windows comes before the window: a picture that has not changed yet is
        # still Program Manager's, unless the window came at once
        end = time.time() + 60
        while time.time() < end and instrun.same_text(closed[2], self.rgb()[2]):
            time.sleep(0.5)
        self.must(label + ": SETUP.EXE's window", self.still(90, True))
        self.png(label + " main window")

    def key(self, label, *keys):
        before = self.rgb()
        self.gui_key(*keys)
        after = self.gui_changed(before, label)
        time.sleep(1)
        self.png(label)
        return after

    def says(self, texts, secs, label):
        end = time.time() + secs
        while time.time() < end:
            self.shot(label)
            if any(t in self.last_screen for t in texts):
                return True
            time.sleep(1)
        return False

    def dos_part(self, label, command, *done):
        """what follows the last button: Windows 3.1 closes and the work begins; on 3.0 the
        command is shown, Windows closes and the user types it"""
        if self.a.windows == "30":
            self.gui_key("ret")
            time.sleep(2)
            self.png(label + " command")
            self.gui_key("ret")
            self.must(label + ": Windows 3.0 closed", self.idle(90, label))
            self.type_dos(command + "\n")
        else:
            self.gui_key("ret")
        self.must(label + ": " + " or ".join(done), self.says(done, 300, label))

    def restart(self, label, asks="Press a key to restart", answer="\n"):
        self.must(label + ": asks before the restart", self.wait(asks, 60, label))
        at = len(self.e9text())
        hostrun.type_text(self.q, answer)
        time.sleep(8)
        self.must(label + ": the prompt after the restart", self.idle(300, label + " restart"))
        self.must(label + ": a new start, not the old screen", asks not in self.last_screen)
        return self.e9text()[at:]

    def last_page(self, label):
        """the summary's button of a new installation, made in the window: its last page, once
        the picture has stood still"""
        self.gui_key("ret")
        time.sleep(60)
        # the progress bar stands for longer than still() asks while a large file is copied: the
        # page is taken for reached once the picture has stood for half a minute more
        end, stood = time.time() + 600, False
        while not stood and time.time() < end and self.still(int(end - time.time()), True):
            frame = self.rgb()
            time.sleep(30)
            stood = instrun.same_text(frame[2], self.rgb()[2])
        self.must(label + ": Setup's last page", stood)
        self.png(label + " last page")

    def in_window(self, label, removal=False):
        """a new installation to its restart. 3.1 and 3.11: Restart now; 3.0, which has none:
        Close, Windows left and the machine started again"""
        self.last_page(label)
        at = len(self.e9text())
        if self.a.windows == "30":
            self.gui_key("ret")
            time.sleep(3)
            self.leave_windows(label + " Windows")
            self.stop()
            self.start()
        else:
            self.gui_key("ret")
        time.sleep(10)
        self.must(label + ": the prompt after the restart", self.idle(300, label + " restart"))
        log = self.e9text()
        # after a removal no driver writes: what was added, even where that is nothing
        return log[at:] if removal or len(log) > at else log

    def sound_question(self, label):
        """Windows 3.0, where the sound part is ticked and another sound driver is set, asks
        between the parts window and the summary whether to replace it: no"""
        if self.a.windows == "30" and self.a.winflag.upper() != "/R":
            self.key(label + " sound question", "n")

    def install(self, label, window=False):
        self.windows(label + " Windows")
        self.setup(label)
        self.key(label + " parts", "ret")
        self.key(label + " summary", "ret")
        self.sound_question(label)
        if window:
            log = self.in_window(label)
        else:
            # where an update is the DOS Setup's: the two closing lines whole, the second naming
            # the folder Setup installed into
            self.dos_part(label, COMMAND, "To remove it, run C:\\RDCUSB\\RDCUUNI.EXE.")
            self.check(label + ": Setup says it is installed, with no warning",
                       re.search(r"(?m)^RDCUSB is installed\. Restart the computer to load it\.[ \t]*$",
                                 self.last_screen))
            log = self.restart(label, "Restart the computer now?", "1")
        self.check(label + ": the driver loads at the restart", hostrun.BANNER4 in log)
        # the banner comes before the core starts: the driver is asked whether it stayed
        answer = self.fresh("C:\\RDCUSB\\RDCUTRDO /H", 90, label + ": RDCUTRDO back at the prompt")
        self.check(label + ": the driver answers after the restart",
                   "RDC USB Driver Status " in answer and "BIOS disks this driver serves" in answer
                   and not any(t in answer for t in ("is not loaded", "does not answer", "interface version",
                                                     "did not start", "not enough memory")))
        self.stop()
        # in the window the group is asked for and made at once
        self.installed(label, window)
        self.start()

    def installed(self, label, windows_ran):
        """the whole disk as the package installed has it. windows_ran: Windows has been started
        since Setup, so the group is made and WIN.INI's request is gone"""
        state, ini = self.now()
        files, root, win, dl = state
        cfg, aut = (files[p] or b"" for p in START)
        self.res[label + ": start files"] = [cfg.decode("latin-1"), aut.decode("latin-1")]
        self.check(label + ": CONFIG.SYS is the one expected", cfg.splitlines() == config_want(
            self.before[0][START[0]], SELECTOR[self.a.windows] if self.enhanced() else 0))
        self.check(label + ": AUTOEXEC.BAT is the one expected", aut.splitlines() == autoexec_want(self.before[0][START[1]]))
        self.res[label + ": root"] = root
        self.check(label + ": the root holds the folder and the two kept originals more",
                   set(root) == set(self.before[1]) | {"RDCUSB", "CONFIG.RDU", "AUTOEXEC.RDU"})
        closed = set(IMAGES.values()) - self.a.open
        expected = {n: d for n, (folder, d) in self.files.items()
                    if folder != "MANUALS" and n not in COMM_ONLY | closed | {"RDCUDOX.SYS"}}
        expected["RDCUSBD.INI"] = settings_want(expected["RDCUSBD.INI"])
        # the manual's pages have a folder of their own
        pages = {n: d for n, (folder, d) in self.files.items() if folder == "MANUALS"}
        # Windows for Workgroups 3.11 is written to for the enhanced mode driver alone
        touched = self.a.windows != "311" or self.enhanced()
        originals = dict(zip(START, ("/CONFIG.RDU", "/AUTOEXEC.RDU")))
        if touched:
            originals["/WINDOWS/WIN.INI"] = "/WINDOWS/WIN.RDU"
        if self.enhanced():
            originals["/WINDOWS/SYSTEM.INI"] = "/WINDOWS/SYSTEM.RDU"
        _, fs = hostrun._overlay_fs(self.disk, True)
        try:
            have = {n.upper() for n in fs.listdir("/RDCUSB")} if fs.isdir("/RDCUSB") else set()
            paged = {n.upper(): fs.readbytes("/RDCUSB/MANUALS/" + n) for n in fs.listdir("/RDCUSB/MANUALS")} \
                if fs.isdir("/RDCUSB/MANUALS") else {}
            have.discard("MANUALS")
            wrong = [n for n, d in expected.items()
                     if n not in have or fs.readbytes("/RDCUSB/" + n) != d + (self.seed if n == "RDCUSBD.INI" else b"")]
            before = {p: v for p, v in self.before[0].items()}
            windows = {k.upper(): v for k, v in self.before[2][0].items()}
            for name in ("/WINDOWS/WIN.INI", "/WINDOWS/SYSTEM.INI"):
                before[name] = windows.get(name)
            kept = [p for p, rdu in originals.items() if not fs.exists(rdu) or fs.readbytes(rdu) != before[p]]
            note = fs.readbytes("/RDCUSB/RDCUSBD.CRC") if "RDCUSBD.CRC" in have else b""
            written = {p: fs.readbytes(p) for p in list(originals) + ["/RDCUSB/RDCUUNI.EXE"] if fs.exists(p)}
        finally:
            fs.close()
        # an update in the window goes by size and CRC-32, and RDCUBOOT.BIN, which ends in its own
        # CRC-32, has the same one in every build of its size: the earlier one stays (a known fault)
        if label == "upgrade" and wrong == ["RDCUBOOT.BIN"] and self.old_boot == (
                len(expected["RDCUBOOT.BIN"]), zlib.crc32(expected["RDCUBOOT.BIN"])):
            self.res["upgrade: the earlier RDCUBOOT.BIN stayed (known)"] = True
            wrong = []
        extra = sorted(have - set(expected) - OWN - MAY)
        self.res[label + ": C:\\RDCUSB missing or other, and more"] = [wrong, extra]
        self.check(label + ": C:\\RDCUSB holds the download's files and Setup's two, byte for byte",
                   not wrong and not extra and OWN <= have)
        self.check(label + ": the manual's pages are in MANUALS, byte for byte", bool(pages) and paged == pages)
        self.check(label + ": the kept originals are the files as before", not kept)
        self.check(label + ": the settings file's note is of the file Setup installed",
                   note.strip() == b"RDCUINI 1 " + fingerprint(expected["RDCUSBD.INI"]))
        state_file = sections(ini)
        self.res[label + ": RDCUINS.INI"] = (ini or b"").decode("latin-1")
        setup = state_file.get("RdcUsbSetup", {})
        self.check(label + ": the state names the version and the Windows",
                   setup.get("RDCUSBSETUPVERSION") == self.version.encode("ascii")
                   and [v for k, v in setup.items() if k.startswith("RDCUSBSETUPWINDOWS")]
                   == ([b"C:\\WINDOWS"] if touched else []))
        marks = state_file.get("RdcUsbOriginals", {})
        self.check(label + ": the state marks the kept originals as Setup's",
                   all(marks.get(("C:" + p.replace("/", "\\")).upper()) == b"taken" for p in originals))
        records = state_file.get("RdcUsbWritten", {})
        # Windows has written WIN.INI again once it has run
        stale = [p for p, data in written.items() if not (windows_ran and p.endswith("WIN.INI"))
                 and records.get(("C:" + p.replace("/", "\\")).upper()) != fingerprint(data)]
        self.res[label + ": records not of the file"] = stale
        self.check(label + ": the state records what Setup wrote",
                   not stale and records.get("C:\\LASTDRIVE.Z") == b"0 00000000")
        self.check(label + ": the download on the disk is untouched", dl == self.before[3])
        self.windows_installed(label, windows_ran, win)

    def windows_installed(self, label, windows_ran, win):
        old = {k.upper(): v for k, v in self.before[2][0].items()}
        new = {k.upper(): v for k, v in win[0].items()}
        touched = self.a.windows != "311" or self.enhanced()
        added = sorted(set(new) - set(old))
        groups = [p for p in added if p.endswith(".GRP")]
        changed = sorted(p for p in set(old) & set(new)
                         if old[p] != new[p] and p not in ("/WINDOWS/PROGMAN.INI", "/WINDOWS/WIN.INI")
                         and not self.saved_again(label, p, old[p], new[p])
                         and not (self.enhanced() and p == "/WINDOWS/SYSTEM.INI"))
        mouse = {"/WINDOWS/SYSTEM.RDU", "/WINDOWS/SYSTEM/RDCUMOUS.DRV"} if self.enhanced() else set()
        # the sound driver of each Windows, copied where the image holds the sound part; 3.0's
        # takes no other's place unasked, so SYSTEM.INI of 3.0 does not name it
        sound = self.enhanced() and SOUND_PART in self.files[IMAGES[self.a.windows]][1]
        if sound:
            driver = "RDCUBEEP.DRV" if self.a.windows == "30" else "RDCUSND.DRV"
            mouse.add("/WINDOWS/SYSTEM/" + driver)
            self.check(label + ": %s is in SYSTEM, the download's" % driver,
                       new.get("/WINDOWS/SYSTEM/" + driver) == self.files[driver][1])
        # Windows' temporary swap file, which its own restart leaves until it next runs
        if label in ("install", "update", "upgrade"):
            added = [p for p in added if p != "/WINDOWS/WIN386.SWP"]
        if self.enhanced():
            self.check(label + ": RDCUMOUS.DRV is in SYSTEM, the download's",
                       new.get("/WINDOWS/SYSTEM/RDCUMOUS.DRV") == self.files["RDCUMOUS.DRV"][1])
            self.check(label + ": SYSTEM.INI is the one expected",
                       lines(new.get("/WINDOWS/SYSTEM.INI")) == system_want(
                           old.get("/WINDOWS/SYSTEM.INI"), BT_VXD in self.files,
                           sound and self.a.windows != "30"))
        self.res[label + ": C:\\WINDOWS added, changed"] = [added, changed]
        self.check(label + ": nothing else in C:\\WINDOWS is changed or gone",
                   not changed and not set(old) - set(new) and self.before[2][1] == win[1]
                   and set(added) - set(groups) == ({"/WINDOWS/WIN.RDU"} if touched else set()) | mouse)
        # WIN.INI asks for the group until Windows has started, and is then as it was; the
        # update's Setup may ask again
        was = lines(old.get("/WINDOWS/WIN.INI"))
        if self.enhanced():
            was = wheel_want(was)
        request = [b"run=C:\\RDCUSB\\RDCUGRP.EXE" if re.match(rb"(?i)run[ \t]*=[ \t]*$", x) else x for x in was]
        request += [b"[RdcUsbGroup]", b"RdcUsbGroupItems=" + ";".join(
            "%s|%s" % item for item in ITEMS).encode("ascii")]
        now = lines(new.get("/WINDOWS/WIN.INI"))
        self.res[label + ": WIN.INI differs"] = sorted(x.decode("latin-1") for x in set(now) ^ set(was))
        self.check(label + ": WIN.INI is the one expected", now == (was if windows_ran or not touched else request))
        named = self.groups(win)
        before = self.groups(self.before[2])
        more = [g for g in named if g not in before]
        self.check(label + ": the groups PROGMAN.INI named are still named",
                   "/WINDOWS/PROGMAN.INI" in new and all(g in named for g in before))
        if not touched or not windows_ran:
            self.check(label + ": no group more", not more and not groups)
            return
        made = [group_file(new[p]) for p in groups
                if more and more[0][1] == ("C:" + p.replace("/", "\\")).encode("ascii")]
        self.res[label + ": the new group"] = made
        self.check(label + ": Program Manager has the one group, with its items",
                   len(more) == 1 and len(groups) == 1
                   and made == [(GROUP, [(n, c.upper()) for n, c in ITEMS])])

    def started_alone(self, label):
        """one start of Windows on its own: what Setup asked Windows to do is done"""
        self.windows(label + " Windows")
        self.leave_windows(label + " Windows")
        self.stop()
        self.installed(label, True)
        self.start()

    def full(self):
        self.install("install", window=True)
        self.started_alone("after the install")
        # an update that copies nothing is told: a tool taken away has to come back, and a line
        # of the user's in the settings file has to stay
        self.stop()
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            fs.remove("/RDCUSB/RDCUBNCH.EXE")
            # the images and Windows' mouse driver made older by a byte Windows does not read:
            # the update has to copy them again
            older = ["/RDCUSB/" + name for name in sorted(self.a.open)]
            if self.enhanced():
                older.append("/WINDOWS/SYSTEM/RDCUMOUS.DRV")
            for path in older:
                rewrite(fs, path, fs.readbytes(path) + b"\0")
            rewrite(fs, "/RDCUSB/RDCUSBD.INI", fs.readbytes("/RDCUSB/RDCUSBD.INI") + SEED)
            self.seed = SEED
        finally:
            fs.close()
        view.commit(self.dir)
        self.start()
        # made in the window too: put in place at the next start by RDCUDOX.SYS, which restarts
        # the PC once more by itself. Windows 3.0 in real mode (WIN /R) is the DOS Setup's
        in_dos = self.a.windows == "30" and self.a.winflag.upper() == "/R"
        self.install("update", window=not in_dos)
        self.started_alone("after the update")
        self.stop()
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            # as the installation left it: a file the user changed is kept by the removal
            rewrite(fs, "/RDCUSB/RDCUSBD.INI", settings_want(self.files["RDCUSBD.INI"][1]))
            self.seed = b""
        finally:
            fs.close()
        view.commit(self.dir)
        self.start()
        self.windows("remove Windows")
        self.setup("remove")
        self.key("remove choice", "alt", "r")
        self.key("remove summary", "ret")
        # in the window as well; what was to go is gone after the restart
        if in_dos:
            self.dos_part("remove", REMOVE, "It stays in memory until the computer is restarted.")
            self.check("remove: Setup says it is uninstalled, with no warning",
                       re.search(r"(?m)^RDCUSB is uninstalled\.[ \t]*$", self.last_screen))
            log = self.restart("remove")
        else:
            log = self.in_window("remove", removal=True)
        self.check("remove: no driver loads at the restart", hostrun.BANNER4 not in log)
        self.windows("Windows after the removal")
        self.leave_windows("Windows after the removal")
        self.stop()
        self.unchanged("after the removal", removed=True, turned=not in_dos)

    def part(self):
        """a change of the built-in part's lines, made in the window: the part ticked, then not"""
        self.install("install", window=True)
        for label, want in (("part added", True), ("part removed", False)):
            self.windows(label + " Windows")
            self.setup(label)
            self.key(label + " parts", "ret")
            # the box "Built-in touch pad, touch screen and keyboard"
            self.key(label + " tick", "alt", "u")
            self.key(label + " summary", "ret")
            self.sound_question(label)
            self.in_window(label)
            # RDCUDOX.SYS restarts the PC once more by itself
            time.sleep(20)
            self.must(label + ": the prompt", self.idle(300, label))
            self.stop()
            _, fs = hostrun._overlay_fs(self.disk, True)
            try:
                lines = fs.readbytes("/CONFIG.SYS").decode("latin-1").upper().splitlines()
            finally:
                fs.close()
            self.res[label + ": CONFIG.SYS"] = lines
            on = [x for x in lines if not x.lstrip().startswith(";")]
            self.check(label + ": the part's line " + ("loads" if want else "does not load"),
                       sum("RDCULAP.SYS" in x for x in on) == int(want))
            self.check(label + ": the driver's line is its own again",
                       any("RDCUDOS.SYS" in x for x in on) and not any("RDCUDOX" in x for x in on))
            self.start()

    def edited(self, change):
        """CONFIG.SYS and AUTOEXEC.BAT given to change and written back, the guest stopped for it"""
        self.stop()
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            old = [fs.readbytes(p) for p in START]
            for path, data in zip(START, change(*old)):
                rewrite(fs, path, data)
        finally:
            fs.close()
        view.commit(self.dir)
        self.start()

    def letter(self):
        """a RAM disk whose driver loads after RDCUDOS.SYS (design record 0009, section 4.10): the
        letter Setup suggests for MSCDEX lies past it, from DOS and from Windows, and MSCDEX has it
        at the next start. Then a line of another product's module that loads PLATDRV.SYS from
        Setup's folder: the removal keeps the two files that driver reads"""
        self.must("the prompt", self.idle(240, "boot"))
        self.must("installed from DOS", self.cmd("C:\\DL\\DOS\\RDCUINS /Y", "RDCUSB is installed", 300, "install"))
        seen = re.findall(r"File (\d+) of (\d+)", "\n".join("\n".join(v) for v in self.res["screens"].values()))
        self.res["files named while they are copied"] = seen[:3] + seen[-3:]
        self.check("Setup shows the file it copies", len(set(seen)) > 2 and len({m for _, m in seen}) == 1)
        self.must("the prompt after it", self.idle(60, "after the install"))

        # Setup puts the driver's line behind the RAM disk's again, so each part starts from this
        disk = b"DEVICE=C:\\DOS\\RAMDRIVE.SYS 512 /E\r\n"

        def ram(cfg, aut):
            cfg = cfg.replace(disk, b"")
            at = cfg.index(b"DEVICE=C:\\RDCUSB\\RDCUCD.SYS")
            return cfg[:at] + disk + cfg[at:], re.sub(rb" /L:[A-Z]", b"", aut)

        def suggested(label):
            aut = self.now()[0][0][START[1]]
            self.res[label + ": AUTOEXEC.BAT"] = aut.decode("latin-1")
            self.check(label + ": the letter after the RAM disk's", b"/D:RDCUCD01 /L:G\r\n" in aut)

        self.edited(ram)
        self.must("the prompt with the RAM disk", self.idle(300, "RAM disk"))
        text = self.fresh("DIR F:", 60, "DIR of the RAM disk")
        self.check("the RAM disk is F:, after the driver's D: and E:", "MS-RAMDRIVE" in text.upper())
        self.must("Setup again from DOS", self.cmd("C:\\DL\\DOS\\RDCUINS /Y", "RDCUSB is installed", 300, "update in DOS"))
        self.must("the prompt after the update", self.idle(60, "after the update"))
        suggested("from DOS")
        self.edited(ram)
        label = "from Windows"
        self.windows(label + " Windows")
        self.setup(label)
        self.key(label + " parts", "ret")
        self.key(label + " summary", "ret")
        self.sound_question(label)
        # with the driver's line to be moved Setup closes Windows and does the work in DOS
        self.dos_part(label, COMMAND, "To remove it, run C:\\RDCUSB\\RDCUUNI.EXE.")
        self.restart(label, "Restart the computer now?", "1")
        self.must("the prompt after the update from Windows", self.idle(300, "after Windows' update"))
        suggested("from Windows")
        text = self.fresh("DIR D:", 60, "DIR of the RAM disk again")
        self.check("the RAM disk before the driver now: D:", "MS-RAMDRIVE" in text.upper())
        self.type_dos("CLS\n")
        time.sleep(1)
        self.type_dos("DIR G:\n")
        end, asked = time.time() + 60, 0
        while time.time() < end and asked < 6:
            time.sleep(2)
            last = [x for x in self.shot("DIR of the CD's letter").split("\n") if x.strip()][-1:]
            if last and re.search(r"Fail\?\s*$", last[0]):
                asked += 1
                self.type_dos("F")
            elif last and last[0].strip().endswith(">"):
                break
        self.res["DIR G:"] = self.last_screen.split("\n")[:8]
        self.check("G: is the CD drive's, which is not there", asked > 0 and "Invalid drive" not in self.last_screen.split("Fail?")[0])
        self.must("the prompt before the removal", self.idle(60, "before the removal"))

        def theirs(cfg, aut):
            return cfg + b"DEVICE=C:\\RDCUSB\\PLATDRV.SYS /M:THEIRS\r\n", aut

        self.edited(theirs)
        # the driver has no module of that name and says so at the start
        self.must("the prompt with the other product's line", self.idle(300, "other's line"))
        self.fresh("C:\\RDCUSB\\RDCUUNI /Y", 180, "removal")
        self.res["the removal's words"] = self.last_screen.split("\n")
        self.must("the prompt after the removal", self.idle(60, "after the removal"))
        self.stop()
        _, fs = hostrun._overlay_fs(self.disk, True)
        try:
            left = sorted(n.upper() for n in fs.listdir("/RDCUSB")) if fs.exists("/RDCUSB") else []
            cfg, aut = fs.readbytes(START[0]), fs.readbytes(START[1])
        finally:
            fs.close()
        self.check("AUTOEXEC.BAT holds no line of ours", b"RDCU" not in aut.upper() and lines(aut) == lines(self.before[0][START[1]]))
        self.res["left in C:\\RDCUSB"], self.res["CONFIG.SYS after the removal"] = left, cfg.decode("latin-1")
        self.check("PLATDRV.SYS and the two files it reads are kept",
                   {"PLATDRV.SYS", "PLATCORE.BIN", "PLAT.386"} <= set(left))
        self.check("the driver itself is gone", not {"RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUCD.SYS"} & set(left))
        self.check("the other product's line is kept, ours are gone",
                   b"PLATDRV.SYS /M:THEIRS" in cfg and b"RDCUDOS" not in cfg and b"RDCUCD" not in cfg)

    def upgrade(self):
        """an earlier download (--old) installed from DOS, a line of the user's in its settings
        file, then this one over it, from Windows or, with --from-dos, from DOS; at last removed"""
        old = re.search(r"rdc-usb-dos-([0-9.]+)$", os.path.basename(os.path.normpath(self.a.old))).group(1)
        self.must("the prompt", self.idle(240, "boot"))
        with open(os.path.join(self.a.old, "dos", "RDCUBOOT.BIN"), "rb") as f:
            boot = f.read()
        self.old_boot = len(boot), zlib.crc32(boot)
        self.must("the earlier one installed", self.cmd("C:\\OL\\DOS\\RDCUINS /Y", "RDCUSB is installed", 300, "old install"))
        self.must("the prompt after it", self.idle(60, "after the old install"))
        self.stop()
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            shipped = fs.readbytes("/RDCUSB/RDCUSBD.INI")
            rewrite(fs, "/RDCUSB/RDCUSBD.INI", shipped + SEED)
        finally:
            fs.close()
        self.seed = SEED
        view.commit(self.dir)
        self.start()
        self.must("the prompt with the earlier driver", self.idle(300, "old driver"))
        self.check("the earlier driver loads", hostrun.BANNER4 + old in self.e9text())
        if self.a.from_dos:
            self.must("the upgrade from DOS", self.cmd("C:\\DL\\DOS\\RDCUINS /Y", "RDCUSB is installed", 300, "upgrade"))
            self.must("the prompt after the upgrade", self.idle(60, "after the upgrade"))
            self.res["Setup's last screen"] = self.last_screen.split("\n")
            self.stop()
            self.installed("upgrade", False)
            self.start()
            self.must("the prompt with this driver", self.idle(300, "new driver"))
        else:
            self.install("upgrade", window=True)
            self.must("the prompt with this driver", self.idle(300, "new driver"))
        self.check("this driver loads", hostrun.BANNER4 + self.version in self.e9text())
        answer = self.fresh("C:\\RDCUSB\\RDCUTRDO /H", 90, "RDCUTRDO back at the prompt")
        self.check("this driver answers", "RDC USB Driver Status " in answer and "BIOS disks this driver serves" in answer)
        self.windows("Windows after the upgrade")
        self.leave_windows("Windows after the upgrade")
        self.stop()
        if self.a.from_dos:
            self.installed("upgrade, after Windows", True)
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            rewrite(fs, "/RDCUSB/RDCUSBD.INI", settings_want(self.files["RDCUSBD.INI"][1]))
            self.seed = b""
        finally:
            fs.close()
        view.commit(self.dir)
        self.start()
        self.must("removed", self.cmd("C:\\RDCUSB\\RDCUUNI /Y", "RDCUSB is uninstalled", 300, "removal"))
        self.must("the prompt after the removal", self.idle(60, "after the removal"))
        self.stop()
        self.unchanged("after the removal", removed=True)

    @staticmethod
    def groups(tree):
        """the group files that PROGMAN.INI names in its [Groups] section"""
        text = {k.upper(): v for k, v in tree[0].items()}.get("/WINDOWS/PROGMAN.INI") or b""
        section = re.search(rb"(?ims)^\[Groups\][ \t]*\r?$(.*?)(?=^\[|\Z)", text)
        return sorted((k.upper(), v.strip().upper()) for k, v in re.findall(
            rb"(?im)^(Group\d+)=(.*)$", section.group(1) if section else b""))

    def unchanged(self, label, root_may=frozenset(), removed=False, turned=False):
        """the disk as before the case, but for Program Manager's own window settings and, after
        a failure, the names in root_may"""
        after, _ = self.now()
        self.res["root " + label] = after[1]
        start = after[0]
        if turned:
            # a removal in the window turns the lines of ours off, each by its first letter, and
            # keeps the original of CONFIG.SYS
            off = re.compile(rb"(?im)^;(evice|astdrive)\b[^\r\n]*\r\n")
            self.check(label + ": a line of ours was turned off", bool(off.search(start[START[0]] or b"")))
            start = dict(start, **{START[0]: off.sub(b"", start[START[0]] or b"")})
            root_may = root_may | {"CONFIG.RDU"}
        self.check(label + ": the start files as before", start == self.before[0])
        self.check(label + ": the root's names as before",
                   set(self.before[1]) <= set(after[1]) and set(after[1]) - set(self.before[1]) <= set(root_may))
        self.check(label + ": the download on the disk is untouched", after[3] == self.before[3])
        if "RDCUSB" in root_may:
            # the folder of a copy that stopped: no file of the package, none staged
            _, fs = hostrun._overlay_fs(self.disk, True)
            try:
                left = sorted(n.upper() for n in fs.listdir("/RDCUSB")) if fs.isdir("/RDCUSB") else []
            finally:
                fs.close()
            self.res[label + ": C:\\RDCUSB holds"] = left
            self.check(label + ": nothing but Setup's state and account is left in C:\\RDCUSB", set(left) <= OWN)
        diff = instrun.tree_diff(self.before[2], after[2])
        was = {k.upper(): v for k, v in self.before[2][0].items()}
        now = {k.upper(): v for k, v in after[2][0].items()}
        diff["files changed"] = [p for p in diff["files changed"] if not str(p).upper().endswith("/PROGMAN.INI")
                                 and not self.saved_again(label, str(p), was.get(str(p).upper()),
                                                         now.get(str(p).upper()))]
        a, b = was.get("/WINDOWS/WIN.INI") or b"", now.get("/WINDOWS/WIN.INI") or b""
        if a != b:
            x, y = a.splitlines(True), b.splitlines(True)
            self.res["WIN.INI " + label] = {
                "bytes": [len(a), len(b)], "only before": [v.decode("latin-1") for v in x if v not in y],
                "only after": [v.decode("latin-1") for v in y if v not in x]}
        # once Windows has run, WIN.INI is not as Setup last wrote it: the removal takes its lines
        # out and keeps the original beside it (record 0048, section 10.3): exactly that file
        if removed and (self.a.windows != "311" or self.enhanced()):
            old = {k.upper(): v for k, v in self.before[2][0].items()}
            new = {k.upper(): v for k, v in after[2][0].items()}
            self.check(label + ": WIN.RDU keeps WIN.INI as before",
                       new.get("/WINDOWS/WIN.RDU") == old.get("/WINDOWS/WIN.INI"))
            diff["files added"] = [p for p in diff["files added"] if str(p).upper() != "/WINDOWS/WIN.RDU"]
        # a section Windows' own profile calls take out leaves its empty line behind: after a
        # removal WIN.INI may hold that one empty line more, and nothing else (WIN.RDU is held
        # byte for byte)
        if removed and one_empty_line_more(a, b):
            diff["files changed"] = [p for p in diff["files changed"] if str(p).upper() != "/WINDOWS/WIN.INI"]
        self.res["Windows " + label] = {k: [str(x) for x in v] for k, v in diff.items()}
        self.check(label + ": C:\\WINDOWS as before", not any(diff.values()))
        self.res["groups " + label] = [g.decode("latin-1") for _, g in self.groups(after[2])]
        self.check(label + ": PROGMAN.INI names the groups it named", self.groups(after[2]) == self.groups(self.before[2]))

    def cancel(self):
        self.windows("cancel Windows")
        self.setup("cancel 1")
        self.key("cancel in the main window", "esc")
        self.setup("cancel 2")
        self.key("cancel parts", "ret")
        self.key("cancel summary", "ret")
        self.sound_question("cancel")
        self.key("back to the parts window", "esc")
        self.key("back to the main window", "esc")
        # the command window: 3.0 in real mode alone, where nothing is done in the window
        if self.a.windows == "30" and self.a.winflag.upper() == "/R":
            self.key("cancel parts again", "ret")
            self.key("cancel summary again", "ret")
            self.key("cancel command", "ret")
            self.key("command cancelled", "esc")
        self.key("closed", "esc")
        self.leave_windows("cancel")
        self.stop()
        self.unchanged("after the cancels")

    def choices(self):
        """the file of choices as it is now, b"" where there is none"""
        _, fs = hostrun._overlay_fs(self.disk, True)
        try:
            return fs.readbytes(CHOICES) if fs.exists(CHOICES) else b""
        finally:
            fs.close()

    def failed(self):
        """a new installation that cannot be made, in the window: its last page names the cause
        of this case, Windows goes on and the disk is as before. The disk alone says nothing of
        a program that ended in an error before the page"""
        self.windows("failure Windows")
        self.setup("failure")
        self.key("failure parts", "ret")
        self.key("failure summary", "ret")
        self.sound_question("failure")
        self.last_page("failure")
        # the cause as the page holds it, with the run's paths in it, which no text of the
        # program's own image has: read out of the machine's memory
        cause = FAILURES[self.a.case]
        memory = self.physical(0, self.a.ram << 20)
        os.remove(os.path.join(self.dir, "m0.bin"))
        # twice: the engine's kept lines, and the copy the open page's box holds, which a program
        # that ended after printing its cause never made
        self.check("failure: the last page names its cause",
                   len(re.findall(cause + rb"[!-~ \r\n]*?\r\n", memory)) >= 2)
        self.gui_key("ret")             # Close
        time.sleep(3)
        self.png("failure closed")
        self.leave_windows("after the failure")
        self.stop()
        # the folder of a copy that stopped may be there; a download refused before the first
        # change leaves nothing
        may = set() if self.a.case == "badkit" else {"RDCUSB"}
        self.unchanged("after the failure", may)
        self.check("no file of choices is left", not self.choices())

    def dosprompt(self):
        self.must("the prompt", self.idle(240, "boot"))
        self.must("SETUP /SHOW back at the prompt",
                  self.cmd("C:\\DL\\SETUP /SHOW >C:\\A.TXT", None, 60, "SETUP /SHOW back at the prompt"))
        self.must("RDCUINS /SHOW back at the prompt",
                  self.cmd("C:\\DL\\DOS\\RDCUINS /SHOW >C:\\B.TXT", None, 60, "RDCUINS /SHOW back at the prompt"))
        self.stop()
        _, fs = hostrun._overlay_fs(self.disk, True)
        try:
            a, b = (fs.readbytes(p) if fs.exists(p) else b"" for p in ("/A.TXT", "/B.TXT"))
        finally:
            fs.close()
        self.res["SETUP /SHOW"] = a.decode("latin-1")
        self.check("SETUP.EXE /SHOW at the prompt is RDCUINS /SHOW",
                   a == b and b"Journal: none" in a.splitlines())
        said = a.splitlines()
        want = [b"This Setup: version " + self.version.encode("ascii"), b"Installed: none", b"Folder: C:\\RDCUSB",
                b"Windows recorded as set up: none", b"Originals kept (.RDU):", b"DOS driver lines:", b"C:\\RDCUSB\\RDCUSBD.INI not found"]
        self.res["/SHOW lines not said"] = [x.decode("ascii") for x in want if x not in said]
        self.check("/SHOW says the clean machine's state", not self.res["/SHOW lines not said"])
        self.unchanged("after /SHOW", {"A.TXT", "B.TXT"})

    def go(self):
        self.seed = b""
        try:
            self.prepare()
            self.start()
            {"full": self.full, "cancel": self.cancel, "dosprompt": self.dosprompt,
             "diskfull": self.failed, "badkit": self.failed, "part": self.part, "letter": self.letter, "upgrade": self.upgrade}[self.a.case]()
        except (Exception, SystemExit) as exc:  # the rig's own faults too: a result is written
            self.check("the case ran to its end", False)
            self.res["stopped"] = str(exc)
        try:
            self.stop()
        except Exception as exc:
            self.check("the guest stopped", False)
            self.res["stop"] = str(exc)
        with open(os.path.join(self.dir, "result.json"), "w") as f:
            json.dump(self.res, f, indent=1, default=str)
        if not self.a.keep_disk and os.path.exists(self.disk):
            os.remove(self.disk)
        bad = [k for k, v in self.res["checks"].items() if not v]
        print("%s on Windows %s: %d checks, %d failed" % (self.a.case, self.a.windows, len(self.res["checks"]), len(bad)))
        for k in bad:
            print("FAILED:", k)
        if self.a.case in ("letter", "upgrade"):
            print(json.dumps({k: v for k, v in self.res.items() if k != "screens"}, indent=1, default=str))
        return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--download", required=True)
    ap.add_argument("--windows", required=True, choices=("30", "31", "311"))
    ap.add_argument("--run", required=True)
    ap.add_argument("--winflag", default="")
    ap.add_argument("--gate", default=GATE, help="scripts/enhgate.txt of the download's build")
    ap.add_argument("--case", default="full", choices=CASES)
    ap.add_argument("--old", default="", help="upgrade: the earlier download's folder")
    ap.add_argument("--from-dos", action="store_true", help="upgrade: made by RDCUINS at the prompt")
    ap.add_argument("--leave", type=int, default=300, help="diskfull: the KB left free")
    ap.add_argument("--win-wait", type=int, default=240)
    ap.add_argument("--port", type=int, default=4497)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--keep-disk", action="store_true")
    ap.add_argument("--check-inputs", action="store_true", help="look at the inputs and stop")
    a = ap.parse_args()

    missing = [p for p in (a.base, os.path.join(a.download, "SETUP.EXE"),
                           os.path.join(a.download, "dos", "RDCUINS.EXE")) if not os.path.isfile(p)]
    if missing:
        ap.error("not there: " + ", ".join(missing))
    # what instrun.py's Inst reads
    dos = os.path.join(a.download, "dos")
    a.open = open_images(a.gate)
    # a Setup carries the name of each image it installs, and of no other (rdcupkg.h: the name
    # is empty in a build whose row is closed, which the release check holds)
    with open(os.path.join(dos, "RDCUINS.EXE"), "rb") as f:
        setup = f.read()
    carried = {name for name in IMAGES.values() if name.encode("ascii") in setup}
    if carried != a.open:
        ap.error("the download's Setup installs %s, the gate file has %s open" %
                 (sorted(carried) or "no image", sorted(a.open) or "none"))
    for name, value in dict(driver=dos, inst=dos, win=None, second_from="", legacy_only="", manual="",
                            winusb="", untouched_from=[], windows_from="", second_dir="WIN2", system="msdos622",
                            hc="uhci", ram=32, start_windows=False).items():
        setattr(a, name, value)
    # with both rows closed Setup installs nothing from WIN1-3 and does not miss the folder
    if a.case == "badkit" and not a.open:
        ap.error("--case badkit needs a download with a row open")
    if a.check_inputs:
        print("inputs OK")
        return 0
    return WinSet(a).go()


if __name__ == "__main__":
    sys.exit(main())
