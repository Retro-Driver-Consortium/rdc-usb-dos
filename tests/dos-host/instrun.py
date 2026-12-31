#!/usr/bin/env python3
"""instrun.py - one reading of the installer and the uninstaller of design record
0009 (RDCUINS.EXE, RDCUUNI.EXE) in QEMU.

Test code, not a driver of this project. It takes an installed DOS guest's disk
image (MS-DOS 6.22 with Windows 3.1 in C:\\WINDOWS), makes a qcow2 overlay of it
in the run's folder with hostrun.py's helpers (the base image only read), writes
the package into C:\\PKG (RDCUDOS.SYS, RDCUCORE.BIN, RDCUMOUS.DRV, RDCUWHL.EXE and
the two programs), starts QEMU headless with a piix3-usb-uhci and port E9h
captured, and types at the prompt through QMP:

  0. before the start, CONFIG.SYS renamed to CONFIGS.RD$ with a journal C:\\RDCUTX.LOG
     naming it, as a power loss between its two renames leaves it; C:\\PKG\\RDCUINS /ALL,
     which must put it back first, after which SYSTEM.INI must be as it was (no /STD, so
     Windows' own mouse driver is kept: roadmap question 133), copied as SYS0.TXT;
  1. C:\\PKG\\RDCUINS /ALL /STD, then CONFIG.SYS, SYSTEM.INI and WIN.INI copied
     to C:\\PKG as CFG1.TXT, SYS1.TXT, WIN1.TXT;
  2. the same run again, the three copied as CFG2.TXT, SYS2.TXT, WIN2.TXT;
  3. Ctrl+Alt+Del, the driver's lines looked for on port E9h, MEM /C kept;
  4. C:\\RDCUSB\\RDCUUNI /Y, then Ctrl+Alt+Del again, port E9h read for a second
     loading.

QEMU is stopped through QMP; then the guest's files are read back from the
overlay and compared with the base image's: CONFIG.SYS, AUTOEXEC.BAT, SYSTEM.INI
and WIN.INI byte for byte after the uninstall; the first and second runs' copies
with each other; no .RDU copy left, C:\\RDCUSB gone, RDCUMOUS.DRV gone from
C:\\WINDOWS\\SYSTEM. result.json and the screens are written in the run's folder.

With --cd (design record 0009, section 4.10) RDCUCD.SYS joins the package and a CD,
an ISO 9660 image written here (pycdlib) holding README.TXT, is QEMU's usb-storage
with media=cdrom on the UHCI. AUTOEXEC.BAT is copied with the others after each run
(AUT1.TXT, AUT2.TXT): CONFIG.SYS must then hold RDCUCD.SYS right after the driver and
LASTDRIVE=Z, AUTOEXEC.BAT MSCDEX's line with /D:RDCUCD01 and /L: of the letter --letter
names. After the restart: RDCUCD.SYS's lines at loading, MSCDEX's letter, DIR of the
CD's letter listing README.TXT and the first reserved letter still hidden (Invalid
drive). Then the installer runs again with the driver loaded, so that the letter is
read from the driver's RDCU_FN_INFO, and AUTOEXEC.BAT must be as the first run wrote it
(AUT3.TXT). After the uninstall no AUTOEXEC.RDU is left, and RDCUCD.SYS is gone.

With --start-windows (roadmap tasks 4.2 and 6.2) the guest has a USB mouse as well, and
after the first restart, with the driver loaded from the installer's line, Windows is
started with WIN and --winflag over what the installer wrote (QEMU's screendumps kept as PNG), the
USB mouse moved (the picture must change) and then the PS/2 mouse (the picture must stay on MS-DOS, where SeaBIOS serves the USB mouse; observed only on FreeDOS), Windows
left by Alt+F4 and Enter, and the prompt waited for. With --windows-from IMG the base's
C:\\WINDOWS is that image's (copied in; for FreeDOS 1.4, whose FDCONFIG.SYS is taken out and
a CONFIG.SYS written as unirun.py does), and with --second-from IMG --second-dir NAME a
second installation is made from that image's C:\\WINDOWS (two installations for the
installer to find and offer, roadmap task 4.3): both are then installed into and put back.

With --group (task 6.5, design record 0009, section 4.11; with --start-windows) RDCUGRP.EXE
and a page MANUALS\\INDEX.TXT written here join the package. WIN.INI after the first run must
hold the request [RdcUsbGroup] RdcUsbGroupItems with the two items and RDCUGRP.EXE in
run=. After Windows has been started and left, PROGMAN.INI, WIN.INI and every *.GRP of
C:\\WINDOWS are copied (PM1.TXT, WINW.TXT, C:\\PKG\\G1): WIN.INI must then hold no request
and run='s entries be the base's (a missing run= and an empty one alike at this point).
After uninstall WIN.INI must equal its original bytes. PROGMAN.INI must have had
a [Groups] line whose group file begins PMCC,
names the group RDC USB at the offset its word at 22 gives, and holds exactly the two
items, read through its item table, each title with its command (case not counted). After the uninstall that group file must be gone, PROGMAN.INI's
[Groups] and [Settings] Order the base's (the whole file byte for byte is observed, not
asserted: Program Manager may write its window back), and no PROGMAN.RDU left. With
--uninstall-item as well (Windows 3.1) the uninstaller is not typed at the prompt: Windows
is started again, the Uninstall item's command run from Program Manager's File, Run
(Alt+F, R) and its question answered with Enter; Windows closes and runs RDCUUNI.EXE
/REBOOT, whose question is answered Y and whose last key restarts the computer. On Windows
3.0 use --item-dos-handoff with --uninstall-item to read the second dialog and
run RDCUUNI at the DOS prompt. With --missing-win-keys the overlay's primary WIN.INI
starts without load= or run=, so restoration also checks that neither key is left.
With --manual
FILE the run stages that file as MANUALS\\INDEX.TXT; it also opens the Read Me command in
Windows and keeps a Notepad screenshot for inspection. The click reading
defaults to the staged manual.txt one level above --driver. A group reading
without clicks or --manual uses a short fixture.

With --untouched-from IMG DIR LABEL (repeatable), that image's C:\\WINDOWS is
copied into C:\\DIR. The numbered menu must offer the path and LABEL on the same
line. The mixed reading answers A, then installs twice with /ALL /STD. At an idle
prompt it compares all directories and file contents of those trees after each
install and after uninstall. Use it for Windows 1.0x, 2.x and WfW.

With --batch-scan the numbered subset, 0, and explicit /W: cases each get a fresh
overlay and a generated fixed IDE FAT16 disk. The script verifies the disk's
marker on D:, the root, second-level and PATH-only Windows paths, and the edits
and restoration for each case. --legacy-only IMG selects one Windows 1 or 2 tree
on a DOS-only base. --undo-edits checks that a later user WIN.INI entry survives
DOS uninstall. --config-only stages the group helper and the real manual, then
checks the setup and uninstall from DOS. Its default manual is manual.txt one
level above --driver. --click-items uses USB double clicks in Program Manager and
checks the Read Me text moves after wheel input. --selfcheck takes no guest
arguments and runs the CLI, fixture and comparison checks offline.

With --wapi (design record 0007, section 15) RDCUWAPI.COM joins the package and the runs
with /STD are made with /WAPI as well: AUTOEXEC.BAT after the first run must hold
C:\\RDCUSB\\RDCUWAPI.COM on its own line before its first line whose command is other than
ECHO or REM (an empty line counted with them), and the second run (and with --cd the
third, without /WAPI) leave it as the first wrote it. After the restart C:\\RDCUSB\\RDCUWAPI
typed again must say it is loaded already; after the uninstall's restart C:\\PKG\\RDCUWAPI
must say the driver does not answer (so it was not loaded at that start), AUTOEXEC.BAT be
the base's byte for byte and no AUTOEXEC.RDU be left. On FreeDOS 1.4, whose start file is
FDAUTO.BAT, the rig makes C:\\AUTOEXEC.BAT of FDAUTO.BAT's text and the SHELL line of the
CONFIG.SYS it writes start that file instead; it takes FDAUTO.BAT out, since the
installer writes that file where it is there.

    python instrun.py --base DISK.IMG --driver OUTDIR --win OUTWIN --inst DIR --run RUNDIR
        [--cd --letter L] [--wapi] [--port N] [--qemu EXE] [--keep-disk] [--system msdos622|fd14]
        [--hc uhci|xhci] [--start-windows] [--winflag FLAG] [--win-wait S] [--windows-from IMG]
        [--second-from IMG --second-dir NAME] [--ram MB] [--group [--manual FILE] [--uninstall-item]]
        [--untouched-from IMG DIR LABEL ...]

--driver holds RDCUDOS.SYS and RDCUCORE.BIN (and RDCUCD.SYS with --cd, RDCUWAPI.COM with --wapi), --win RDCUMOUS.DRV and RDCUWHL.EXE
(and RDCUGRP.EXE with --group),
--inst RDCUINS.EXE and RDCUUNI.EXE. Every path is an argument. Python 3 with
pyfatfs.

With --refuse --winusb DIR --refuse-kind cfg|cfgsw|part (task 4.5-R), stage
WINUSB.SYS and WINUCORE.BIN in C:\\WINUSB. The first two cases load WINUSB from
CONFIG.SYS, with an attached /NOXHCI in cfgsw. The part case sets [boot]
mouse.drv in the Windows 3.1 SYSTEM.INI. Check the refusal screen and exit
code for plain, /ALL and /ALL < NUL setup, and read the stopped guest's disk
for unchanged configuration and absent installation files.
On FreeDOS 1.4, the chain-a, chain-c and chain-w kinds add one CHAIN
target to FDCONFIG.SYS. An empty A: drive stops Setup, a missing C:
file allows installation, and a C: file naming WINUSB.SYS causes
refusal. The CHAIN fixtures need no WINUSB binaries.
"""

import argparse
from contextlib import redirect_stderr
from contextlib import redirect_stdout
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from unittest.mock import patch

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun  # noqa: E402

PROMPT = re.compile(r"^[A-Z]:\\[^>]*>$")    # DOS's prompt, $P$G, with nothing typed after it

DOS_FILES = ("/CONFIG.SYS", "/AUTOEXEC.BAT")
PRIMARY = "/WINDOWS"
REFUSE_FILES = DOS_FILES + tuple(PRIMARY + "/" + name
                                 for name in ("SYSTEM.INI", "WIN.INI", "PROGMAN.INI"))
REFUSE_COMMANDS = {"plain": "", "all": " /ALL", "nul": " /ALL < NUL"}
WINUSB_FILES = ("WINUSB.SYS", "WINUCORE.BIN")
CHAIN_TARGETS = {"chain-a": r"A:\NOPE.SYS", "chain-c": r"C:\NOPE.SYS",
                 "chain-w": r"C:\WCHAIN.SYS"}
CHAIN_WINUSB = b"DEVICE=C:\\WINUSB\\WINUSB.SYS\r\n"
DEEP = "/DEEP/WIN/W31"
SCAN_CASES = ("subset", "none", "explicit")
SCAN_MARKER = b"RDCU installer scan second disk\r\n"
SCAN_GEOMETRY = (32, 16, 63)
USER_EDIT = b"\r\n[BatchUser]\r\nKeep=RDCU installer user edit\r\n"


def windows_mouse_active(log):
    # CBF_WINMBOX is set by RDCUMOUS.DRV, distinct from DOS INT 33h's CBF_MBOX.
    flags = re.findall(r"the shell's mouse flags ([0-9a-f]{4}),", log)
    return bool(flags and int(flags[-1], 16) & 0x2000)


def base_file(img, guest):
    from pyfatfs.PyFatFS import PyFatFS
    fs = PyFatFS(img, offset=hostrun.part_offset(img), read_only=True)
    try:
        if not fs.exists(guest):
            return None
        with fs.openbin(guest, "r") as f:
            return f.read()
    finally:
        fs.close()


def prepare_fd_config(a, fs):
    config = hostrun.config_sys("fd14", "raw", driver=False)
    if a.start_windows and "/S" in a.winflag.upper().split():
        himem = PRIMARY + "/HIMEM.SYS"
        if not fs.isfile(himem):
            # The Windows 3.0 base loads its own HIMEM.SYS from the root.
            source = a.windows_from or a.base
            data = base_file(source, "/HIMEM.SYS")
            if not data:
                raise ValueError("no HIMEM.SYS in the primary Windows tree or at the root of " + source)
            fs.writebytes(himem, data)
        config = config.replace(hostrun.SYSTEMS["fd14"]["xms"], r"DEVICE=C:\WINDOWS\HIMEM.SYS", 1)
    return config


def tree_files(img, top):
    """every file under the folder top of a base image's FAT volume (only read): {path: bytes},
    and the folders"""
    from pyfatfs.PyFatFS import PyFatFS
    fs = PyFatFS(img, offset=hostrun.part_offset(img), read_only=True)
    try:
        return tree_state(fs, top)
    finally:
        fs.close()


def tree_state(fs, top):
    if not fs.isdir(top):
        return {}, []
    return ({path: fs.readbytes(path) for path in sorted(fs.walk.files(top))},
            [top] + sorted(fs.walk.dirs(top)))


def relocate_tree(state, src, dst):
    def moved(path):
        return dst.rstrip("/") + (path[len(src.rstrip("/")):] or "/")

    files, dirs = state
    return ({moved(path).rstrip("/"): data for path, data in files.items()},
            [moved(path).rstrip("/") or "/" for path in dirs])


def write_tree(fs, state):
    files, dirs = state
    for path in dirs:
        fs.makedirs(path, recreate=True)
    for path, data in files.items():
        fs.writebytes(path, data)


def tree_diff(old, new):
    before, old_dirs = old
    after, new_dirs = new
    return {
        "files added": sorted(after.keys() - before.keys()),
        "files removed": sorted(before.keys() - after.keys()),
        "files changed": sorted(path for path in before.keys() & after.keys()
                                if before[path] != after[path]),
        "directories added": sorted(set(new_dirs) - set(old_dirs)),
        "directories removed": sorted(set(old_dirs) - set(new_dirs)),
    }


def scan_chs(lba):
    _, heads, sectors = SCAN_GEOMETRY
    cylinder, offset = divmod(lba, heads * sectors)
    head, sector = divmod(offset, sectors)
    return bytes((head, sector + 1 | (cylinder >> 2) & 0xc0, cylinder & 0xff))


def scan_disk(path, windows):
    """A fixed IDE disk with one primary FAT16 partition, matching its BIOS CHS."""
    from pyfatfs.PyFat import PyFat
    from pyfatfs.PyFatFS import PyFatFS

    cylinders, heads, sectors = SCAN_GEOMETRY
    if not windows[0] or "/" not in windows[1]:
        raise ValueError("scan fixture needs a nonempty Windows tree at its root")
    start = sectors
    count = cylinders * heads * sectors - start
    with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(path))) as temp:
        volume = os.path.join(temp, "fat16.img")
        with open(volume, "xb") as f:
            f.truncate(count * 512)
        fat = PyFat()
        fat.mkfs(volume, PyFat.FAT_TYPE_FAT16, size=count * 512, label="RDCUSCAN")
        fat.close()
        with open(volume, "r+b") as f:
            f.seek(0x18)
            f.write(struct.pack("<HHI", sectors, heads, start))
            f.seek(0x24)
            f.write(b"\x81")
        mbr = bytearray(512)
        struct.pack_into("<B3sB3sII", mbr, 446, 0, scan_chs(start), 0x04,
                         scan_chs(start + count - 1), start, count)
        mbr[510:] = b"\x55\xaa"
        with open(path, "xb") as out, open(volume, "rb") as src:
            out.write(mbr)
            out.write(bytes((start - 1) * 512))
            shutil.copyfileobj(src, out)
    fs = PyFatFS(path, offset=start * 512)
    try:
        write_tree(fs, windows)
        fs.writebytes("/RDCUSCAN.TXT", SCAN_MARKER)
    finally:
        fs.close()


def scan_disk_state(path):
    return tree_files(path, "/")


def legacy_label(files):
    if PRIMARY + "/WIN100.BIN" in files:
        return "Windows 1.0x"
    if PRIMARY + "/WIN200.BIN" in files and PRIMARY + "/WIN386.EXE" not in files:
        return "Windows 2.x"
    raise ValueError("--legacy-only needs a Windows 1.0x or 2.x image")


def verify_scan_disk(path, expected):
    from pyfatfs.PyFat import PyFat
    from pyfatfs.PyFatFS import PyFatFS

    with open(path, "rb") as f:
        mbr = f.read(512)
        if len(mbr) != 512:
            raise ValueError("truncated scan fixture MBR")
        start, count = struct.unpack_from("<II", mbr, 454)
        f.seek(start * 512)
        bpb = f.read(512)
    cylinders, heads, sectors = SCAN_GEOMETRY
    if len(bpb) != 512:
        raise ValueError("truncated scan fixture BPB")
    bps, spc, reserved, copies, entries, total16, _, spf = struct.unpack_from("<HBHBHHBH", bpb, 11)
    total = total16 or struct.unpack_from("<I", bpb, 32)[0]
    data = total - reserved - copies * spf - (entries * 32 + 511) // 512
    if (mbr[510:] != b"\x55\xaa" or mbr[446] != 0 or mbr[450] != 4 or any(mbr[462:510])
            or mbr[447:450] != scan_chs(start) or mbr[451:454] != scan_chs(start + count - 1)
            or bpb[510:] != b"\x55\xaa" or bpb[36] != 0x81
            or bps != 512 or not spc or not 4085 <= data // spc < 65525 or total != count
            or start != sectors or start + count != cylinders * heads * sectors
            or os.path.getsize(path) != (start + count) * 512
            or struct.unpack_from("<HHI", bpb, 0x18) != (sectors, heads, start)):
        raise ValueError("invalid scan fixture partition or BPB geometry")
    fs = PyFatFS(path, offset=start * 512, read_only=True)
    try:
        if fs.fs.fat_type != PyFat.FAT_TYPE_FAT16 or tree_state(fs, "/") != expected:
            raise ValueError("scan fixture is not FAT16 or its contents differ")
    finally:
        fs.close()


def windows_label(files, top):
    """Identify the supported Windows 3.x fixtures from their USER.EXE."""
    user = files.get(top + "/SYSTEM/USER.EXE", b"")
    version = 0
    for match in re.finditer(rb"\xbd\x04\xef\xfe", user):
        if match.start() + 16 <= len(user):
            minor, major = struct.unpack_from("<HH", user, match.start() + 8)
            if 0 < major < 16 and minor < 256:
                version = major << 8 | minor
                break
    if version < 0x0300 and len(user) >= 64 and user[:2] == b"MZ":
        ne = struct.unpack_from("<H", user, 0x3c)[0]
        if len(user) >= ne + 64 and user[ne:ne + 2] == b"NE":
            version = struct.unpack_from("<H", user, ne + 0x3e)[0]
    if top + "/SYSTEM.INI" in files and top + "/WIN.COM" in files and top + "/WIN.INI" in files:
        if version == 0x0300:
            return ("Windows 3.0 with Multimedia Extensions" if top + "/SYSTEM/MMSYSTEM.DLL" in files
                    else "Windows 3.0")
        if 0x030a <= version < 0x0400:
            return ("Windows for Workgroups 3.11" if top + "/SYSTEM/IFSMGR.386" in files else "Windows 3.1")
    raise ValueError("expected a Windows 3.x fixture at " + top)


def dos_path(path):
    return path[0] + ":" + path[1:].replace("/", "\\")


def menu_entries(screen, numbered):
    header = "Windows installations found:" if numbered else "Windows installations:"
    listing = screen.partition(header)[2]
    indent = r"^[ \t]*(\d+)[ \t]+" if numbered else r"^[ \t]*"
    pattern = indent + r"([A-Z]:\\\S*)[ \t]+(Windows[^\r\n]*)$"
    return [(int(match[0]), match[1].upper(), match[2].strip()) if numbered
            else (None, match[0].upper(), match[1].strip())
            for match in re.findall(pattern, listing, re.MULTILINE | re.IGNORECASE)]


GRPNAME = "RDC USB"
MANUAL = ("RDC USB: the manual's place in the program group reading (a test file)\r\n"
          + "".join("Line %03d - RDC USB installer reading\r\n" % n for n in range(1, 101))).encode("ascii")
ITEMS = [("Read Me", "NOTEPAD.EXE C:\\RDCUSB\\MANUALS\\INDEX.TXT"),
         ("Uninstall", "C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE")]


def ini_lines(data, sec):
    """the lines of an INI file's section that are not empty, stripped"""
    out, cur = [], None
    for ln in (data or b"").decode("latin-1").split("\r\n"):
        t = ln.strip()
        if t.startswith("[") and t.endswith("]"):
            cur = t[1:-1].lower()
            continue
        if cur == sec.lower() and t:
            out.append(t)
    return out


def ini_value(data, sec, key):
    for ln in ini_lines(data, sec):
        k, _, v = ln.partition("=")
        if k.strip().lower() == key.lower():
            return v.strip()
    return None


def refuse_system_ini(data):
    boot = re.search(rb"(?ims)^[ \t]*\[boot\][ \t]*\r?\n(.*?)(?=^[ \t]*\[|\Z)", data)
    if not boot:
        raise ValueError("missing [boot] in SYSTEM.INI")
    section, count = re.subn(rb"(?im)^[ \t]*mouse\.drv[ \t]*=[^\r\n]*",
                             b"mouse.drv=WINMOUSE.DRV", boot[1])
    if count != 1:
        raise ValueError("expected one [boot] mouse.drv in SYSTEM.INI")
    return data[:boot.start(1)] + section + data[boot.end(1):]


def chain_config(fs, cfg, kind):
    target = CHAIN_TARGETS[kind]
    if kind == "chain-w":
        fs.writebytes(target[2:].replace("\\", "/"), CHAIN_WINUSB)
    return cfg + ("CHAIN=" + target + "\r\n").encode("ascii")


def refuse_batch(options, status=5, empty_path=False):
    # Test the status in the same batch, before another external program can change it.
    path = "PATH A:\\;%PATH%\r\n" if empty_path else ""
    match = f"IF ERRORLEVEL {status} " if status else ""
    if not status:
        options += " /Y"            # this one installs: no question at its first change
    # a run at the console would show the full screens, which the rig does not read
    plain = "" if "<" in options else " /PLAIN"
    return (f"@ECHO OFF\r\n{path}C:\\PKG\\RDCUINS{plain}{options}\r\n"
            f"{match}IF NOT ERRORLEVEL {status + 1} GOTO EXPECTED\r\n"
            f"ECHO ERRORLEVEL other than {status}\r\nGOTO END\r\n"
            f":EXPECTED\r\nECHO ERRORLEVEL {status}\r\n:END\r\n").encode("ascii")


def refuse_screen(screen, kind):
    if kind == "chain-a":
        message = f"Cannot read {CHAIN_TARGETS[kind]}. Setup stopped."
    elif kind == "chain-c":
        return any(line.startswith(("RDCUSB is installed.", "RDCUSB is installed (see the warnings above)."))
                   for line in screen.splitlines())
    else:
        if kind == "part":
            part, path = "WINMOUSE.DRV", r"C:\WINDOWS\SYSTEM.INI"
        else:
            part, path = "WINUSB.SYS", CHAIN_TARGETS.get(kind, r"C:\CONFIG.SYS")
        message = (f"Found {part} in {path}. Use WINUSB's UNINUSB.EXE to remove it"
                   " and its Windows parts, then run Setup again.")
    rows = "\n".join(message[i:i + 80].rstrip() for i in range(0, len(message), 80))
    return "\n" + rows + "\n" in "\n" + screen + "\n"


def refuse_artifacts(fs):
    return {"no C:\\RDCUSB": not fs.exists("/RDCUSB"),
            "no C:\\RDCUTX.LOG": not fs.exists("/RDCUTX.LOG"),
            "no .RDU file": not any(path.upper().endswith(".RDU") for path in fs.walk.files("/"))}


def run_entries(data):
    """WIN.INI's [windows] run= as its entries (blanks and commas part them), upper-cased; a
    missing run= and an empty one alike []"""
    v = ini_value(data, "windows", "run") or ""
    return [x.upper() for x in v.replace(",", " ").split()]


def pix_crop(frame, box):
    _, _, rows = frame
    x1, y1, x2, y2 = box
    return tuple(row[3 * x1:3 * x2] for row in rows[y1:y2])


def changed_box(before, after, box, color=None):
    x1, y1, x2, y2 = box
    color = bytes(color) if color is not None else None
    points = []
    for y, (a, b) in enumerate(zip(pix_crop(before, box), pix_crop(after, box)), y1):
        if a != b:
            points.extend((x1 + i // 3, y) for i in range(0, len(b), 3)
                          if a[i:i + 3] != b[i:i + 3] and (color is None or b[i:i + 3] == color))
    if not points:
        return None
    xs, ys = zip(*points)
    return min(xs), min(ys), min(x2, max(xs) + 1), min(y2, max(ys) + 1)


def same_text(before, after):
    """Allow a blinking text caret, a narrow vertical mark."""
    if len(before) != len(after) or any(len(a) != len(b) for a, b in zip(before, after)):
        return False
    xs, ys = [], []
    for y, (a, b) in enumerate(zip(before, after)):
        if a != b:
            for x in range(0, len(a), 3):
                if a[x:x + 3] != b[x:x + 3]:
                    xs.append(x // 3)
                    ys.append(y)
    return not xs or max(xs) - min(xs) <= 1 and max(ys) - min(ys) < 24


def scroll_shift(before, after):
    """Require several inked rows to move together, with an unchanged margin."""
    if same_text(before, after):
        return None
    for n in range(1, min(120, len(before) // 2)):
        old, new = before[n:], after[:-n]
        inked = sum(a == b and len(set(a)) > 1 for a, b in zip(old, new))
        if inked >= 12 and same_text(old, new):
            return n
    return None


def caption_positions(left, right):
    """Locate two selected captions in the same Program Manager group."""
    w, h = left[:2]
    if right[:2] != (w, h):
        raise RuntimeError("Program Manager changed screen size during selection")
    top, bottom = 38, h - 4
    columns = [x for x in range(4, w - 4)
               if any(a[3 * x:3 * x + 3] != b[3 * x:3 * x + 3]
                      for a, b in zip(left[2][top:bottom], right[2][top:bottom]))]
    if len(columns) < 2:
        raise RuntimeError("Program Manager selection did not move")
    first, second = max(zip(columns, columns[1:]), key=lambda pair: pair[1] - pair[0])
    labels = [changed_box(left, right, (lo, top, hi, bottom))
              for lo, hi in ((4, first + 1), (second, w - 4))]
    if any(box is None or not 5 <= box[2] - box[0] <= 96
           or not 5 <= box[3] - box[1] <= 24 or box[1] < 55 for box in labels):
        raise RuntimeError("could not identify both Program Manager captions")
    return [((x1 + x2) // 2, y1 - 17) for x1, y1, x2, _ in labels]


def grp_info(b):
    """a Program Manager group file of Windows 3.0 or 3.1: its name (at the offset its word at
    22 gives), the slots of its item table (the word at 32, the table's words from 34), and
    each item's title and command (the offsets at 18 and 20 of the item), every offset held
    to the file; None where it is not such a file"""
    def w(o):
        return b[o] | (b[o + 1] << 8) if 0 <= o and o + 1 < len(b) else None

    def sz(o):
        if o is None or not 34 <= o < len(b):
            return None
        e = b.find(b"\0", o)
        return b[o:e].decode("latin-1") if e > 0 else None
    if not b or len(b) < 34 or b[:4] != b"PMCC":
        return None
    slots = w(32)
    items = []
    for i in range(slots):
        it = w(34 + 2 * i)
        if it is None:
            return None
        if it == 0:
            continue
        t, c = sz(w(it + 18)), sz(w(it + 20))
        if t is None or c is None:
            return None
        items.append((t, c))
    return {"name": sz(w(22)), "slots": slots, "items": items}


class Inst:
    def __init__(self, a, scan_case=None):
        self.a = a
        self.scan_case = scan_case
        directory = os.path.join(a.run, scan_case) if scan_case else a.run
        self.dir = hostrun.fresh_run_dir(directory, input_paths(a))
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = {"checks": {}, "screens": {}}
        self.q = self.proc = None
        self.n = self.png_count = 0
        self.cdargs = []
        self.pics = {}
        self.scan_image = os.path.join(self.dir, "scan-d.img") if scan_case else None
        self.primary = DEEP if scan_case else PRIMARY
        self.second = "/" + a.second_dir.upper()
        self.expected_menu = {}
        self.original_trees = {}

    def e9text(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("latin-1")
        except OSError:
            return ""

    def shot(self, label):
        self.n += 1
        txt = hostrun.screen_text(self.q, os.path.join(self.dir, "s%02d.bin" % self.n))
        self.res["screens"]["%02d %s" % (self.n, label)] = txt
        self.last_screen = "\n".join(txt)
        return self.last_screen

    def wait(self, expect, secs, label):
        t0 = time.time()
        while time.time() - t0 < secs:
            if hostrun.found(expect, self.shot(label)):
                return True
            time.sleep(0.2)
        return False

    def idle(self, secs, label):
        """the command interpreter waiting at its prompt: the screen's last line
        that is not empty is the prompt alone (a line typed after it, or a
        program still running, leaves something else there)"""
        t0 = time.time()
        while time.time() - t0 < secs:
            lines = [ln.strip() for ln in self.shot(label).split("\n") if ln.strip()]
            if lines and PROMPT.match(lines[-1]):
                return True
            time.sleep(1)
        return False

    def ready(self, label):
        """keys typed only to a waiting prompt: the BIOS keeps 15 keys, and those
        typed beyond them while a program still runs are lost (FreeDOS's MEM /C
        runs for seconds); with no prompt within 60 s a failed check, and nothing
        is typed"""
        if self.idle(60, label + " (prompt before)"):
            return True
        self.res["checks"]["a prompt before typing: " + label] = False
        return False

    def cmd(self, text, expect, secs, label):
        """text typed at the prompt; done when expect is on the screen, or, with
        expect None, when the prompt is back; not typed, and failed, with no prompt"""
        if not self.ready(label):
            self.res["checks"][label] = False
            return False
        hostrun.type_text(self.q, "CLS\n")
        time.sleep(1)
        if not self.ready(label):
            self.res["checks"][label] = False
            return False
        self.type_dos(text + "\n")
        ok = self.idle(secs, label) if expect is None else self.wait(expect, secs, label)
        self.res["checks"][label] = ok
        return ok

    def type_dos(self, text):
        special = {",": ("comma",), ";": ("semicolon",), "_": ("shift", "minus"),
                   "*": ("shift", "8")}
        for ch in text:
            if ch in special or ch.isupper():
                keys = special.get(ch, ("shift", ch.lower()))
                self.q.keys(*keys)
                time.sleep(0.05)
            else:
                hostrun.type_text(self.q, ch)

    def choose_windows(self, command, selection):
        c = self.res["checks"]
        if not self.cmd(command, "Set up which of them?", 120, "numbered menu"):
            return False
        entries = menu_entries(self.last_screen, True)
        names = {path: label for _, path, label in entries}
        c["numbered menu lists every path and kind once"] = (
            bool(entries) and names == self.expected_menu and len(entries) == len(names)
            and [number for number, _, _ in entries] == list(range(1, len(entries) + 1)))
        for path, kind in self.expected_menu.items():
            c[path + " offered as " + kind] = [label for _, name, label in entries if name == path] == [kind]
        if not c["numbered menu lists every path and kind once"]:
            return False
        numbers = {path: str(number) for number, path, _ in entries}
        if not isinstance(selection, str) and not all(path in numbers for path in selection):
            c["numbered selection contains only offered paths"] = False
            return False
        answer = selection if isinstance(selection, str) else ",".join(numbers[path] for path in selection)
        self.res["menu answer"] = answer
        self.type_dos(answer + "\n")
        if selection == "0":
            c["0 chose the DOS driver only"] = self.wait("No Windows chosen", 120, "DOS only")
        if not self.agree():
            return False
        c["numbered selection installed"] = self.wait("is installed", 120, "numbered selection installed")
        return c["numbered selection installed"]

    def agree(self):
        """Setup's question before its first change (design record 0053, section 6)"""
        c = self.res["checks"]
        c["Setup asked before its first change"] = self.wait("Continue (Y/N)?", 120, "Setup's question")
        if c["Setup asked before its first change"]:
            self.type_dos("Y\n")
        return c["Setup asked before its first change"]

    def set_scan_path(self, step):
        self.cmd("TYPE D:\\RDCUSCAN.TXT", SCAN_MARKER.decode("ascii").strip(), 30,
                 step + ": generated fixed disk is D:")
        if not self.res["checks"][step + ": generated fixed disk is D:"]:
            return False
        path = dos_path("C" + self.primary)
        spellings = path + ";" + path.lower()
        if not self.cmd("C:\\PKG\\SCANPATH.BAT", None, 20, step + ": save and set PATH"):
            return False
        key = step + ": PATH contains both spellings"
        self.cmd("PATH", spellings, 20, key)
        self.res["checks"][key] &= spellings in self.last_screen
        return self.res["checks"][key]

    def restore_scan_path(self, step):
        self.cmd("C:\\PKG\\OLDPATH.BAT", None, 20, "restore PATH after " + step)

    def snapshot(self, label):
        """Read a private copy while DOS is at its prompt and QEMU is paused."""
        if not self.ready(label):
            raise RuntimeError("cannot read the installed files before DOS is idle")
        self.q.cmd("stop")
        try:
            if self.q.cmd("query-status")["running"]:
                raise RuntimeError("QEMU did not pause for the disk snapshot")
            # Both disks use writethrough, so completed DOS writes are visible
            # before copying, and the guest cannot issue more while paused.
            with tempfile.TemporaryDirectory(dir=self.dir) as temp:
                disk = os.path.join(temp, "copy.qcow2")
                shutil.copyfile(self.disk, disk)
                _, fs = hostrun._overlay_fs(disk, True)
                try:
                    trees = {path: tree_state(fs, path[1:]) for path in self.original_trees
                             if path.startswith("C")}
                    trees["C/RDCUSB"] = tree_state(fs, "/RDCUSB")
                    files = {path: fs.readbytes(path) if fs.exists(path) else None
                             for path in DOS_FILES}
                finally:
                    fs.close()
                if self.scan_image:
                    scan = os.path.join(temp, "scan-d.img")
                    shutil.copyfile(self.scan_image, scan)
                    trees["D/"] = scan_disk_state(scan)
                return trees, files
        finally:
            self.q.cmd("cont")

    def compare_tree(self, label, path, expected, actual):
        diff = tree_diff(expected, actual)
        key = label + ": " + dos_path(path) + " whole tree"
        self.res["checks"][key] = bool(expected[1]) and not any(diff.values())
        self.res.setdefault("tree differences", {})[key] = diff

    def check_installed(self, label, selected, pkg):
        trees, files = self.snapshot(label)
        c = self.res["checks"]
        cfg = (files["/CONFIG.SYS"] or b"").upper().splitlines()
        device = rb"[ \t]*DEVICE[ \t]*=[ \t]*C:\\RDCUSB\\RDCUDOS\.SYS(?=[ \t;]|$)"
        c[label + ": CONFIG.SYS loads C:\\RDCUSB\\RDCUDOS.SYS once"] = (
            sum(bool(re.match(device, line)) for line in cfg) == 1)
        expected_pkg = {"/RDCUSB/" + path.rsplit("/", 1)[1]: data for path, data in pkg.items()}
        # the CRC-32 Setup writes beside the settings file is its own, not a package file
        if trees.get("C/RDCUSB"):
            trees["C/RDCUSB"][0].pop("/RDCUSB/RDCUSBD.CRC", None)
        c[label + ": installed package paths and bytes"] = (
            bool(expected_pkg) and trees.get("C/RDCUSB") == (expected_pkg, ["/RDCUSB"]))
        c[label + ": all selected trees have baselines"] = selected <= self.original_trees.keys()
        for path, old in self.original_trees.items():
            state = trees[path]
            if path not in selected:
                self.compare_tree(label, path, old, state)
                continue
            live, original = state[0], old[0]
            top = path[1:].rstrip("/")
            system = live.get(top + "/SYSTEM.INI")
            win = live.get(top + "/WIN.INI")
            c[label + ": " + dos_path(path) + " mouse driver path and bytes"] = (
                (ini_value(system, "boot", "mouse.drv") or "").upper() == "RDCUMOUS.DRV"
                and "/PKG/RDCUMOUS.DRV" in pkg
                and live.get(top + "/SYSTEM/RDCUMOUS.DRV") == pkg["/PKG/RDCUMOUS.DRV"])
            c[label + ": " + dos_path(path) + " wheel helper and settings"] = (
                re.split(r"[\s,]+", (ini_value(win, "windows", "load") or "").upper())
                .count("C:\\RDCUSB\\RDCUWHL.EXE") == 1
                and ini_value(win, "RdcUsbWheel", "RdcUsbWheelLines") == "3"
                and ini_value(win, "RdcUsbWheel", "RdcUsbWheelInvert") == "0")
            c[label + ": " + dos_path(path) + " original INI backups"] = all(
                top + "/" + name + ".INI" in original
                and live.get(top + "/" + name + ".RDU") == original[top + "/" + name + ".INI"]
                for name in ("SYSTEM", "WIN"))
            diff = tree_diff(old, state)
            key = label + ": " + dos_path(path) + " only the expected files changed"
            c[key] = diff == {
                "files added": sorted(top + name for name in ("/SYSTEM.RDU", "/SYSTEM/RDCUMOUS.DRV", "/WIN.RDU")),
                "files removed": [], "files changed": [top + "/SYSTEM.INI", top + "/WIN.INI"],
                "directories added": [], "directories removed": []}
            self.res.setdefault("tree differences", {})[key] = diff
            if self.a.group:
                self.group_request(win, label)
        return trees, files

    def start(self):
        a = self.a
        hc = "qemu-xhci,id=uhci" if a.hc == "xhci" else "piix3-usb-uhci,id=uhci"
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", str(a.ram), "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=ide,index=0,cache=writethrough" % self.disk, "-boot", "c",
               "-device", hc] + self.cdargs + (
               ["-device", "usb-mouse,id=ptr,bus=uhci.0"] if a.start_windows else []) + [
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        if self.scan_image:
            cyls, heads, secs = SCAN_GEOMETRY
            cmd += ["-drive", "file=%s,format=raw,if=none,id=scan_d,cache=writethrough" % self.scan_image,
                    "-device", "ide-hd,drive=scan_d,bus=ide.0,unit=1,cyls=%d,heads=%d,secs=%d,bios-chs-trans=none"
                    % (cyls, heads, secs)]
        cmd = hostrun.smm_rule(cmd) + os.environ.get("RDCU_QEMU_ARGS", "").split()      # such as "-d nochain"
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        with open(os.path.join(self.dir, "qemu.out.txt"), "wb") as output:
            self.proc = subprocess.Popen(cmd, stdout=output, stderr=subprocess.STDOUT)
        secs = getattr(a, "qmp_secs", None)
        self.q = hostrun.Qmp(a.port, secs, reply=secs) if secs else hostrun.Qmp(a.port)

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
                subprocess.call(["taskkill", "/PID", str(self.proc.pid), "/F"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                self.proc.wait(timeout=15)
        self.q = self.proc = None

    def hmp(self, line):
        return self.q.cmd("human-monitor-command", **{"command-line": line})

    def png(self, label):
        """a screendump kept as PNG under the step's label; its bytes"""
        self.png_count += 1
        path = os.path.join(self.dir, "w%02d-%s.png" % (self.png_count, label.replace(" ", "-")))
        self.q.cmd("screendump", filename=path, format="png")
        for _ in range(60):
            if os.path.exists(path) and os.path.getsize(path) > 0:
                break
            time.sleep(0.05)
        time.sleep(0.3)
        with open(path, "rb") as f:
            self.pics[label] = f.read()
        return self.pics[label]

    def pointer(self, name):
        pattern = r"^\s*(\*)?\s*Mouse #(\d+): " + re.escape(name) + r"(?: \(absolute\))?\s*$"
        match = re.search(pattern, self.hmp("info mice"), re.M)
        if not match:
            return False
        if self.hmp("mouse_set " + match[2]).strip():
            return False
        active = re.search(pattern, self.hmp("info mice"), re.M)
        return bool(active and active[1] and active[2] == match[2])

    def relative(self, dx, dy):
        self.q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": dx}},
                                               {"type": "rel", "data": {"axis": "y", "value": dy}}])
        time.sleep(0.15)

    def button(self, name, down):
        self.q.cmd("input-send-event", events=[{"type": "btn", "data": {"button": name, "down": down}}])

    def move(self, name, dx, dy):
        """QEMU's pointer NAME chosen and moved 8 times by dx, dy"""
        if not self.pointer(name):
            return False
        for _ in range(8):
            self.relative(dx, dy)
        time.sleep(1.5)
        return True

    def rgb(self):
        path = os.path.join(self.dir, "frame.ppm")
        self.q.cmd("screendump", filename=path, format="ppm")
        with open(path, "rb") as f:
            magic = f.readline().strip()
            w, h = map(int, f.readline().split())
            depth = f.readline().strip()
            pixels = f.read()
        if magic != b"P6" or depth != b"255" or len(pixels) != 3 * w * h:
            raise ValueError("unexpected QEMU PPM screen format")
        return w, h, [pixels[i:i + 3 * w] for i in range(0, len(pixels), 3 * w)]

    def park_pointer(self):
        if not self.pointer("QEMU HID Mouse"):
            raise RuntimeError("could not select the QEMU USB mouse")
        w, h = self.rgb()[:2]
        for _ in range((max(w, h) + 119) // 120 + 2):
            self.relative(-120, -120)

    def aim_pointer(self, target):
        self.park_pointer()
        origin = self.rgb()
        w, h = origin[:2]
        # A frame can show neither the parked arrow nor the client cursor.
        # Wait for both changes before aiming from the observed position.
        self.relative(48, 48)
        for _ in range(5):
            current = self.rgb()
            corner = changed_box(origin, current, (0, 0, 18, 18))
            box = changed_box(origin, current, (18, 18, w, h))
            if corner and max(corner[:2]) <= 4 and box:
                break
            time.sleep(0.05)
        else:
            return False
        for _ in range(40):
            if not box or box[2] - box[0] > 32 or box[3] - box[1] > 32:
                return False
            dx, dy = target[0] - box[0], target[1] - box[1]
            if max(abs(dx), abs(dy)) <= 4:
                return True
            # Windows accelerates the guest's relative mouse reports.
            self.relative(*(max(-32, min(32, round(delta / 2))) for delta in (dx, dy)))
            box = changed_box(origin, self.rgb(), (18, 18, w, h))
        return False

    def click_icon(self, target, label):
        self.res["checks"][label + ": USB pointer reached the icon"] = ok = self.aim_pointer(target)
        if not ok:
            raise RuntimeError("could not aim the USB pointer at " + label)
        self.png("USB pointer on " + label)
        for _ in range(2):
            self.button("left", True)
            time.sleep(0.06)
            self.button("left", False)
            time.sleep(0.06)

    def gui_key(self, *keys):
        self.q.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in keys],
                   **{"hold-time": 40})
        time.sleep(0.15)

    def gui_type(self, text):
        # Paths and the English captions used here only need this DOS key map.
        for ch in text:
            self.gui_key(*(("shift", ch.lower()) if ch.isupper() else
                           (ch,) if ch.isalnum() else hostrun.QCODE[ch]))

    def gui_changed(self, before, label, region=None):
        # Keep the pointer parked. A caret blink is not a menu or dialog.
        old = pix_crop(before, region) if region else before[2]
        for _ in range(25):
            frame = self.rgb()
            new = pix_crop(frame, region) if region else frame[2]
            if frame[:2] != before[:2] or not same_text(old, new):
                return frame
            time.sleep(0.2)
        self.png(label + " (no change)")
        raise RuntimeError(label + " did not appear")

    def gui_menu(self, *keys, label):
        before = self.rgb()
        self.gui_key(*keys)
        return self.gui_changed(before, label)

    def maximize_window(self, label):
        menu = self.gui_menu("alt", "spc", label=label + " system menu")
        self.gui_key("x")
        time.sleep(0.5)
        # Maximize can already be disabled, in which case dismiss the menu.
        if self.rgb() == menu:
            self.gui_key("esc")

    def close_window(self, label):
        self.gui_menu("alt", "spc", label=label + " system menu")
        self.gui_key("c")

    def group_icons(self):
        """The fresh group is active. Find each icon above its selected caption."""
        self.park_pointer()
        self.maximize_window("Program Manager")
        self.png("Program Manager before caption checks")
        self.gui_key("left")
        left = self.rgb()
        self.gui_key("right")
        right = self.rgb()
        self.icons = {}
        for index, pos in enumerate(caption_positions(left, right)):
            self.gui_key("left" if index == 0 else "right")
            for title, _ in ITEMS:
                if self.caption_is(title):
                    self.icons[title] = pos
                    break
        if len(self.icons) != len(ITEMS):
            raise RuntimeError("could not identify the Read Me and Uninstall captions")
        self.res["group icon positions"] = self.icons
        self.group_image = right
        self.png("RDC USB group with both items")

    def caption_is(self, title):
        """Compare the description to text typed in the same Properties field."""
        if self.a.item_dos_handoff:
            # Windows 3.0 exposes Properties in File and has no Alt+Enter shortcut.
            before = self.rgb()
            self.gui_menu("alt", "f", label="Program Manager File menu")
            self.gui_key("p")
            self.gui_changed(before, "Program Manager item Properties")
        else:
            self.gui_menu("alt", "ret", label="Program Manager item Properties")
        self.gui_key("tab")       # Move the caret away from the description.
        original = self.rgb()
        self.gui_key("shift", "tab")
        self.gui_key("home")
        self.gui_key("shift", "end")
        self.gui_type(title + " X")
        self.gui_key("tab")
        changed = self.rgb()
        self.gui_key("shift", "tab")
        self.gui_key("home")
        self.gui_key("shift", "end")
        self.gui_type(title)
        self.gui_key("tab")
        expected = self.rgb()
        self.gui_key("esc")      # The description changes are only references.
        return (not same_text(changed[2], expected[2])
                and same_text(original[2], expected[2]))

    def find_group_again(self):
        self.park_pointer()
        self.maximize_window("Program Manager")
        # Match the 32-pixel icon images from the first start, above their captions.
        if len(getattr(self, "icons", {})) != len(ITEMS):
            return False
        boxes = [(x - 16, y - 16, x + 16, y + 16) for x, y in self.icons.values()]
        for _ in range(16):
            current = self.rgb()
            if all(pix_crop(current, box) == pix_crop(self.group_image, box) for box in boxes):
                self.png("RDC USB group located")
                return True
            self.gui_key("ctrl", "f6")
            time.sleep(0.3)
        return False

    def program_run(self, command):
        menu = self.gui_menu("alt", "f", label="Program Manager File menu")
        self.gui_key("r")
        dialog = self.gui_changed(menu, "Program Manager Run dialog")
        self.gui_type(command)
        typed = self.gui_changed(dialog, "Program Manager command field")
        self.gui_key("ret")
        return self.gui_changed(typed, "Program Manager Run command result")

    def open_manual(self):
        untitled = self.program_run("NOTEPAD.EXE")
        menu = self.gui_menu("alt", "f", label="Notepad File menu")
        self.gui_key("o")
        dialog = self.gui_changed(menu, "Notepad Open dialog")
        self.gui_type(ITEMS[0][1].split(" ", 1)[1])
        typed = self.gui_changed(dialog, "Notepad filename field")
        self.gui_key("ret")
        opened = self.gui_changed(typed, "Notepad with the staged manual")
        if same_text(untitled[2], opened[2]):
            raise RuntimeError("Notepad returned to the untitled document")
        self.png("Notepad after opening the manual")
        return opened

    def click_read_me(self):
        # Open the staged manual once as a reference for the title and the body.
        # The observed Read Me action below is a separate USB double click.
        self.park_pointer()
        self.group_icons()
        self.open_manual()
        self.maximize_window("Notepad")
        reference = self.rgb()
        rw, rh = reference[:2]
        reading = (15, 75, rw // 2, rh - 30)
        # Verify the staged manual is scrollable before scoring USB wheel input.
        self.gui_key("ctrl", "end")
        time.sleep(0.3)
        top = pix_crop(reference, reading)
        scrollable = (sum(1 for row in top if len(set(row)) > 1) >= 12
                      and not same_text(top, pix_crop(self.rgb(), reading)))
        self.res["checks"]["the staged manual extends beyond the Notepad viewport"] = scrollable
        self.png("Notepad manual reference")
        if not scrollable:
            raise RuntimeError("the reference did not show a scrollable manual in Notepad")
        self.close_window("Notepad")
        if not self.find_group_again():
            raise RuntimeError("Program Manager did not return to the RDC USB group")
        self.click_icon(self.icons["Read Me"], "Read Me")
        time.sleep(5)
        self.park_pointer()
        self.maximize_window("Notepad")
        self.png("Read Me clicked opens Notepad")
        opened = self.rgb()
        w, h = opened[:2]
        title = (25, 4, w - 40, 19)
        body = (15, 55, w - 23, h - 24)
        before = pix_crop(opened, body)
        c = self.res["checks"]
        c["Read Me click opens the staged manual in Notepad"] = (
            opened[:2] == reference[:2]
            and pix_crop(opened, title) == pix_crop(reference, title)
            and same_text(before, pix_crop(reference, body))
            and sum(1 for row in before if len(set(row)) > 1) >= 12)
        if not c["Read Me click opens the staged manual in Notepad"]:
            raise RuntimeError("the clicked item did not match Notepad with the staged manual")
        # Keep the cursor to the right of the measured text.
        body = (15, 75, w // 2, h - 30)
        if not self.aim_pointer((3 * w // 4, (h + 55) // 2)):
            raise RuntimeError("could not position the USB pointer in the Notepad client area")
        before = pix_crop(self.rgb(), body)
        self.png("manual text before wheel")
        for _ in range(2):
            self.button("wheel-down", True)
            self.button("wheel-down", False)
            time.sleep(0.9)
        self.png("manual text after wheel")
        shift = scroll_shift(before, pix_crop(self.rgb(), body))
        c["USB wheel moved the manual text up inside Notepad"] = shift is not None
        self.res["manual text shift in pixels"] = shift
        self.close_window("Notepad")
        if not self.find_group_again():
            raise RuntimeError("Program Manager did not return after the Read Me click")

    def start_windows(self, label):
        directory = dos_path("C" + self.primary)
        if not self.cmd("CD " + directory, directory + ">", 30, label + ": change directory"):
            return False
        if not self.ready(label):
            return False
        command = ("WIN " + self.a.winflag).rstrip()
        self.res["wincmd"] = directory + ">" + command
        log_start = len(self.e9text())
        self.type_dos(command + "\n")
        end = time.monotonic() + self.a.win_wait
        while time.monotonic() < end:
            # A Windows 3.0 failure can return to DOS with the splash still in VGA graphics mode.
            if windows_mouse_active(self.e9text()[log_start:]):
                self.res["checks"][label + ": Windows mouse mailbox active"] = True
                self.png(label)
                return True
            time.sleep(0.5)
        self.res["checks"][label + ": Windows mouse mailbox active"] = False
        self.png(label + " (startup failed)")
        self.shot(label + " (startup failed, DOS text buffer)")
        return False

    def windows_over(self):
        """Windows started over what the installer wrote, the pointers moved, Windows left."""
        a, c = self.a, self.res["checks"]
        t0 = time.time()
        if not self.start_windows("windows started"):
            return
        ok = self.move("QEMU HID Mouse", 15, 8)
        c["the USB mouse is one of QEMU's pointers"] = ok
        self.png("after the USB mouse moved")
        c["the USB mouse moved the pointer: the picture changed"] = \
            self.pics["after the USB mouse moved"] != self.pics["windows started"]
        self.move("QEMU PS/2 Mouse", -15, -8)
        self.png("after the PS2 mouse moved")
        # a USB mouse present at boot is the one SeaBIOS serves: it gives no PS/2 mouse then
        # (docs/testing/dos-host-win3-mouse.md), so the picture is to stay as it was
        stayed = self.pics["after the PS2 mouse moved"] == self.pics["after the USB mouse moved"]
        if a.system == "msdos622":
            c["the PS/2 mouse not served beside a USB mouse present at boot: the picture stayed"] = stayed
        else:   # FreeDOS 1.4 loads CTMOUSE, a DOS mouse driver: observed, not asserted
            self.res["the PS/2 mouse moved: the picture stayed"] = stayed
        if a.click_items:
            self.click_read_me()
        elif a.manual:
            self.open_manual()
            self.png("read me in Notepad")
            self.close_window("Notepad")
        before = self.rgb()
        self.close_window("Program Manager")
        w, h = before[:2]
        self.gui_changed(before, "Program Manager exit confirmation",
                         (w // 3, h // 3, w * 2 // 3, h * 2 // 3))
        self.png("the box that asks before ending")
        self.gui_key("ret")
        c["Windows left: the prompt back"] = self.idle(90, "after Windows")
        self.res["windows seconds (start to prompt back)"] = round(time.time() - t0, 1)
        if not c["Windows left: the prompt back"]:
            self.png("after Windows, no prompt")

    def item_uninstall(self):
        """Activate Uninstall in Program Manager and follow the DOS handoff."""
        a, c = self.a, self.res["checks"]
        if not self.start_windows("windows started again"):
            return
        if a.click_items:
            c["found the RDC USB group after restarting Windows"] = self.find_group_again()
            if not c["found the RDC USB group after restarting Windows"]:
                return
            self.click_icon(self.icons["Uninstall"], "Uninstall")
        else:
            self.program_run(ITEMS[1][1])
        time.sleep(5)
        self.png("the uninstall item asks")
        self.q.keys("ret")
        if a.item_dos_handoff:
            time.sleep(4)
            self.png("Windows 3.0 asks to run uninstall in DOS")
            self.q.keys("ret")
            c["Windows 3.0 left for the DOS uninstaller"] = self.idle(90, "DOS handoff")
            if not c["Windows 3.0 left for the DOS uninstaller"]:
                return
            if self.cmd("C:\\RDCUSB\\RDCUUNI /Y", "is uninstalled", 120, "uninstall at the DOS prompt"):
                c["DOS prompt before the uninstall's restart"] = self.idle(60, "DOS prompt after uninstall")
                if c["DOS prompt before the uninstall's restart"]:
                    self.q.keys("ctrl", "alt", "delete")
                    return True
            return
        c["Windows closed and the uninstaller asks"] = self.wait("(Y/N)", 120, "the uninstaller from Windows")
        if not c["Windows closed and the uninstaller asks"]:
            return
        first = self.n
        hostrun.type_text(self.q, "y\n")
        c["the uninstaller from Windows done: it asks for a key to restart"] = \
            self.wait("Press a key to restart", 120, "uninstalled from Windows")
        c["the uninstaller from Windows: is uninstalled"] = any(
            "is uninstalled" in line for rows in list(self.res["screens"].values())[first:] for line in rows)
        if c["the uninstaller from Windows done: it asks for a key to restart"]:
            hostrun.type_text(self.q, "\n")
            return True

    def copies(self, n):
        for src, dst in (("C:\\CONFIG.SYS", "CFG"), (dos_path("C" + self.primary + "/SYSTEM.INI"), "SYS"),
                         (dos_path("C" + self.primary + "/WIN.INI"), "WIN"), ("C:\\AUTOEXEC.BAT", "AUT")):
            # FreeDOS starts from FDAUTO.BAT, not copied here; with --wapi from AUTOEXEC.BAT
            if dst == "AUT" and self.a.system == "fd14" and not self.a.wapi:
                continue
            self.cmd("COPY %s C:\\PKG\\%s%d.TXT" % (src, dst, n), "=>>" if self.a.system == "fd14" else "copied", 20, "copy %s%d" % (dst, n))

    def group_request(self, win1, label=None):
        c = self.res["checks"]
        prefix = label + ": " if label else ""
        spec = ";".join("%s|%s" % it for it in ITEMS)
        c[prefix + "WIN.INI after the installation: the request with the two items"] = \
            ini_value(win1, "RdcUsbGroup", "RdcUsbGroupItems") == spec
        run1 = ini_value(win1, "windows", "run") or ""
        self.res["installed WIN.INI run="] = run1
        c[prefix + "WIN.INI after the installation: RDCUGRP.EXE in run="] = \
            "C:\\RDCUSB\\RDCUGRP.EXE" in run1.upper().split()

    def group_checks(self, rd, fs, orig):
        """the program group (design record 0009, section 4.11)"""
        self.group_request(rd("/PKG/WIN1.TXT"))
        c = self.res["checks"]
        if self.a.config_only:
            return
        winw = rd("/PKG/WINW.TXT")
        c["WIN.INI after Windows: the request gone"] = winw is not None and \
            "[rdcusbgroup]" not in winw.decode("latin-1").lower()
        c["WIN.INI after Windows: run='s entries as the base's"] = winw is not None and \
            run_entries(winw) == run_entries(orig[self.primary + "/WIN.INI"])
        pm1 = rd("/PKG/PM1.TXT")
        self.res["PROGMAN.INI after Windows: [Groups] and Order"] = ini_lines(pm1, "Groups") + \
            ["Order=%s" % ini_value(pm1, "Settings", "Order")]
        found = None
        for ln in ini_lines(pm1, "Groups"):
            v = ln.partition("=")[2].strip()
            nm = v.replace("/", "\\").split("\\")[-1].upper()
            info = grp_info(rd("/PKG/G1/" + nm))
            if info and info["name"] and info["name"].upper() == GRPNAME:
                found = (v, nm, info)
        c["PROGMAN.INI after Windows: a [Groups] line whose file is the group RDC USB"] = found is not None
        if found:
            v, nm, info = found
            self.res["the group's file"] = v
            self.res["the group file's items (title, command)"] = info["items"]
            c["the group holds exactly the two items, each title with its command"] = \
                sorted((t.upper(), x.upper()) for t, x in info["items"]) == \
                sorted((t.upper(), x.upper()) for t, x in ITEMS)
            if self.a.click_items:
                c["group item table lists Read Me followed by Uninstall"] = (
                    [(t.upper(), x.upper()) for t, x in info["items"]]
                    == [(t.upper(), x.upper()) for t, x in ITEMS])
            c["after the uninstall: the group file %s deleted" % nm] = not fs.exists(self.primary + "/" + nm)
        pm = rd(self.primary + "/PROGMAN.INI")
        base = orig[self.primary + "/PROGMAN.INI"]
        c["after the uninstall: PROGMAN.INI's [Groups] as the base's"] = \
            ini_lines(pm, "Groups") == ini_lines(base, "Groups")
        c["after the uninstall: PROGMAN.INI's Order as the base's"] = \
            ini_value(pm, "Settings", "Order") == ini_value(base, "Settings", "Order")
        self.res["after the uninstall: PROGMAN.INI byte for byte as the base's (observed)"] = pm == base
        if pm != base:
            self.res["after the uninstall: PROGMAN.INI"] = (pm or b"").decode("latin-1")
        c["after the uninstall: no PROGMAN.RDU, PROGMANI.$$$ or PROGMANI.RD$ left"] = not any(
            fs.exists(self.primary + "/" + n) for n in ("PROGMAN.RDU", "PROGMANI.$$$", "PROGMANI.RD$"))

    def run_refusal(self):
        a = self.a
        c = self.res["checks"]
        kind = a.refuse_kind
        chain = kind in CHAIN_TARGETS
        empty = kind == "chain-a"
        installs = kind == "chain-c"
        status = 1 if empty else 0 if installs else 5
        commands = {"all": " /ALL"} if chain else REFUSE_COMMANDS
        package = ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUMOUS.DRV",
                   "RDCUWHL.EXE", "RDCUINS.EXE", "RDCUUNI.EXE")
        self.res.update(system=a.system, refuse_kind=kind)
        self.res["commands"] = {name: r"C:\PKG\RDCUINS" + options
                                for name, options in commands.items()}
        hostrun.make_disk(a.base, self.disk, a.qemu)
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            if a.windows_from:
                write_tree(fs, tree_files(a.windows_from, PRIMARY))
            if windows_label(tree_state(fs, PRIMARY)[0], PRIMARY) != "Windows 3.1":
                raise ValueError("--refuse requires Windows 3.1 at C:\\WINDOWS")
            fs.makedir("/PKG")
            for folder, names in ((a.driver, package[:2]), (a.win, package[2:4]),
                                  (a.inst, package[4:])):
                for name in names:
                    with open(os.path.join(folder, name), "rb") as source:
                        fs.writebytes("/PKG/" + name, source.read())
            if not chain:
                fs.makedir("/WINUSB")
                for name in WINUSB_FILES:
                    with open(os.path.join(a.winusb, name), "rb") as source:
                        fs.writebytes("/WINUSB/" + name, source.read())
            for name, options in commands.items():
                fs.writebytes("/PKG/RF" + name.upper() + ".BAT", refuse_batch(options, status, empty))

            if a.system == "fd14":
                if fs.exists("/FDCONFIG.SYS"):
                    fs.remove("/FDCONFIG.SYS")
                if not fs.exists("/AUTOEXEC.BAT"):
                    fs.writebytes("/AUTOEXEC.BAT", fs.readbytes("/FDAUTO.BAT"))
                config = prepare_fd_config(a, fs).replace(r"/P=C:\FDAUTO.BAT", r"/P=C:\AUTOEXEC.BAT")
                cfg = config.encode("ascii")
            else:
                cfg = fs.readbytes("/CONFIG.SYS")
            if b"WINUSB.SYS" in cfg.upper():
                raise ValueError("CONFIG.SYS already mentions WINUSB.SYS")
            if chain:
                fd_config = chain_config(fs, cfg, kind)
                fs.writebytes("/FDCONFIG.SYS", fd_config)
                c["no WINUSB and no NOPE.SYS in the fixture"] = not (
                    fs.exists("/WINUSB") or fs.exists("/NOPE.SYS") or b"WINUSB" in fd_config.upper())
                if kind == "chain-w":
                    c["WCHAIN.SYS holds the WINUSB directive"] = fs.readbytes("/WCHAIN.SYS") == CHAIN_WINUSB
                if empty:
                    self.cdargs = ["-device", "floppy,id=emptyA,unit=0,drive-type=144"]
            elif kind == "part":
                path = self.primary + "/SYSTEM.INI"
                fs.writebytes(path, refuse_system_ini(fs.readbytes(path)))
            else:
                line = br"DEVICE=C:\WINUSB\WINUSB.SYS"
                if kind == "cfgsw":
                    line += b"/NOXHCI"
                cfg = cfg.removesuffix(b"\x1a")
                cfg += (b"" if cfg.endswith(b"\n") else b"\r\n") + line + b"\r\n"
            fs.writebytes("/CONFIG.SYS", cfg)
            if chain and not installs:
                volume_before = tree_state(fs, "/")
            elif not chain:
                before = {path: fs.readbytes(path) for path in REFUSE_FILES}
            c["clean refusal fixture before boot"] = all(refuse_artifacts(fs).values())
        finally:
            fs.close()
        view.commit(self.dir)

        try:
            self.start()
            if empty:
                qtree = self.hmp("info qtree")
                floppy = qtree.partition('dev: floppy, id "emptyA"')[2].split("dev:", 1)[0]
                blocks = self.q.cmd("query-block")
                c["empty floppy drive A:"] = bool(re.search(r"\bunit = 0\b", floppy)) and all(
                    "inserted" not in dev for dev in blocks
                    if re.search(r"floppy|emptyA", dev.get("device", "") + dev.get("qdev", ""), re.I))
            for name in commands:
                label = "Setup " + name
                command = "C:\\PKG\\RF" + name.upper() + ".BAT"
                returned_key = label + ": returned to DOS"
                if name == "plain":
                    menu = self.cmd(command, "Set up which of them?", 120, label + ": Windows menu")
                    c[label + ": Windows 3.1 offered"] = menu and (
                        (1, r"C:\WINDOWS", "Windows 3.1") in menu_entries(self.last_screen, True))
                    if menu:
                        self.type_dos("A\n")
                    returned = self.idle(120, label)
                    c[returned_key] = returned
                else:
                    returned = self.cmd(command, None, 120, returned_key)
                c[f"{label}: ERRORLEVEL equals {status}"] = returned and (
                    f"ERRORLEVEL {status}" in self.last_screen.splitlines())
                c[label + ": expected Setup message"] = returned and refuse_screen(self.last_screen, kind)
            if chain:
                c["no DOS critical-error prompt"] = not any(
                    re.search(hostrun.CRITICAL, "\n".join(lines), re.I)
                    for lines in self.res["screens"].values())
        finally:
            self.stop()
            _, fs = hostrun._overlay_fs(self.disk, True)
            try:
                if chain:
                    c["FDCONFIG.SYS kept with its CHAIN line"] = fs.readbytes("/FDCONFIG.SYS") == fd_config
                    if not installs:
                        diff = tree_diff(volume_before, tree_state(fs, "/"))
                        self.res["volume_diff"] = diff
                        self.res["compared_file_count"] = len(volume_before[0])
                        c["every file and directory preserved, with all file bytes identical"] = not any(diff.values())
                        c.update(refuse_artifacts(fs))
                    else:
                        c["missing target stays missing"] = not fs.exists("/NOPE.SYS")
                        c["CONFIG.SYS loads RDCUDOS.SYS"] = (
                            br"DEVICE=C:\RDCUSB\RDCUDOS.SYS" in fs.readbytes("/CONFIG.SYS").upper())
                        c["installed package matches staged files"] = all(
                            fs.isfile("/RDCUSB/" + name) and
                            fs.readbytes("/RDCUSB/" + name) == fs.readbytes("/PKG/" + name) for name in package)
                else:
                    for path, original in before.items():
                        key = dos_path("C" + path) + " byte-identical to starting copy"
                        c[key] = fs.isfile(path) and fs.readbytes(path) == original
                    c.update(refuse_artifacts(fs))
            finally:
                fs.close()

    def run_guest(self):
        a = self.a
        if a.refuse:
            self.run_refusal()
            return
        c = self.res["checks"]
        hostrun.make_disk(a.base, self.disk, a.qemu)
        pkg = {}
        drv = ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUSBD.INI") + (("RDCUCD.SYS",) if a.cd else ()) + \
            (("RDCUWAPI.COM",) if a.wapi else ())
        if a.cd:
            import pycdlib
            iso = pycdlib.PyCdlib()
            iso.new(interchange_level=1, vol_ident="RDCUINST")
            text = b"RDCU installer CD reading\r\n"
            iso.add_fp(io.BytesIO(text), len(text), "/README.TXT;1")
            isop = os.path.join(self.dir, "cd.iso")
            iso.write(isop)
            iso.close()
            self.cdargs = ["-drive", "if=none,id=cd_d,media=cdrom,readonly=on,file=%s" % isop,
                           "-device", "usb-storage,bus=uhci.0,drive=cd_d"]
        wnames = ("RDCUMOUS.DRV", "RDCUWHL.EXE") + (("RDCUGRP.EXE",) if a.group else ())
        if a.group:
            if a.manual:
                with open(a.manual, "rb") as f:
                    pkg["/PKG/MANUALS/INDEX.TXT"] = f.read()
            else:
                pkg["/PKG/MANUALS/INDEX.TXT"] = MANUAL
        for d, names in ((a.driver, drv), (a.win, wnames),
                         (a.inst, ("RDCUINS.EXE", "RDCUUNI.EXE"))):
            for nm in names:
                with open(os.path.join(d, nm), "rb") as f:
                    pkg["/PKG/" + nm] = f.read()
        files_to_restore = list(DOS_FILES)
        primary_win = self.primary + "/WIN.INI"
        primary_sys = self.primary + "/SYSTEM.INI"
        primary_pm = self.primary + "/PROGMAN.INI"
        if not (a.legacy_only or self.scan_case):
            files_to_restore += [primary_sys, primary_win]
        orig = {}
        trees = []          # (image, source top, the folder in the guest)
        if a.windows_from or self.scan_case:
            trees.append((a.windows_from or a.base, PRIMARY, self.primary))
        if a.second_from:
            trees.append((a.second_from, PRIMARY, self.second))
        if a.second_from and not self.scan_case:
            files_to_restore += [self.second + "/SYSTEM.INI", self.second + "/WIN.INI"]
        untouched = {}
        for img, name, label in a.untouched_from:
            dst = "/" + name.upper()
            trees.append((img, "/WINDOWS", dst))
            untouched[dst] = label
        if a.legacy_only:
            files, dirs = tree_files(a.legacy_only, PRIMARY)
            label = legacy_label(files)
            untouched[PRIMARY] = label
            trees.append((a.legacy_only, PRIMARY, PRIMARY))
        self.expected_menu.update({dos_path("C" + dst): label for dst, label in untouched.items()})
        copied = {}
        for img, src, dst in trees:
            copied[dst] = relocate_tree(tree_files(img, src), src, dst)
            if not copied[dst][0]:
                raise ValueError("no Windows files in %s:%s" % (img, src))
            for g, d in copied[dst][0].items():
                orig[g] = d
        view, fs = hostrun._overlay_fs(self.disk, False)
        try:
            fs.makedir("/PKG")
            if a.group:
                fs.makedir("/PKG/MANUALS")
            for guest, data in pkg.items():
                with fs.openbin(guest, "w") as f:
                    f.write(data)
            if self.scan_case:
                path = dos_path("C" + self.primary)
                fs.writebytes("/PKG/SCANPATH.BAT",
                              ("@ECHO OFF\r\nSET RDCUOLDPATH=%%PATH%%\r\nSET PATH=%s;%s;C:\\DOS\r\n"
                               % (path, path.lower())).encode("ascii"))
                fs.writebytes("/PKG/OLDPATH.BAT", b"@ECHO OFF\r\nSET PATH=%RDCUOLDPATH%\r\nSET RDCUOLDPATH=\r\n")
                if fs.isdir(PRIMARY):
                    fs.removetree(PRIMARY)
            if a.legacy_only and fs.isdir(PRIMARY):
                raise ValueError("--legacy-only needs a DOS-only base")
            for state in copied.values():
                write_tree(fs, state)
            if a.system == "fd14":
                cfgtext = prepare_fd_config(a, fs)
            if a.undo_edits:
                fs.writebytes("/PKG/USER.TXT", USER_EDIT)
                win_path = dos_path("C" + primary_win)
                fs.writebytes("/PKG/USEREDIT.BAT",
                              ("@ECHO OFF\r\nCOPY /B %s+C:\\PKG\\USER.TXT C:\\PKG\\USRWIN.TXT\r\n"
                               "COPY /Y C:\\PKG\\USRWIN.TXT %s\r\nDEL C:\\PKG\\USRWIN.TXT\r\n"
                               % (win_path, win_path)).encode("ascii"))
            if a.missing_win_keys:
                path = primary_win
                with fs.openbin(path, "r") as f:
                    data = f.read()
                if any(x in data.replace(b"\r\n", b"") for x in (b"\r", b"\n")):
                    raise ValueError("--missing-win-keys requires CRLF in WIN.INI")
                lines, in_windows = [], False
                for line in data.split(b"\r\n"):
                    clean = line.strip().lower()
                    if clean.startswith(b"["):
                        in_windows = clean == b"[windows]"
                    if in_windows and clean.partition(b"=")[0].strip() in (b"load", b"run"):
                        continue
                    lines.append(line)
                orig[path] = b"\r\n".join(lines)
                with fs.openbin(path, "w") as f:
                    f.write(orig[path])
            for dst in list(untouched) + ([] if a.legacy_only else [self.primary]) + (
                    [self.second] if a.second_from else []):
                state = tree_state(fs, dst)
                if not state[0]:
                    raise ValueError("missing or empty Windows fixture at " + dst)
                key = "C" + dst
                self.original_trees[key] = state
                if dst not in untouched and (self.scan_case or untouched):
                    label = windows_label(state[0], dst)
                    if label.startswith("Windows for Workgroups"):
                        raise ValueError("use --untouched-from for " + label)
                    self.expected_menu[dos_path(key)] = label
                for name in files_to_restore + ([primary_pm] if a.group else []):
                    if name.startswith(dst + "/"):
                        orig[name] = state[0].get(name)
            if a.system == "fd14":
                # FreeDOS reads FDCONFIG.SYS before CONFIG.SYS: taken out, a CONFIG.SYS written
                if fs.exists("/FDCONFIG.SYS"):
                    fs.remove("/FDCONFIG.SYS")
                if a.wapi:
                    # the installer writes FDAUTO.BAT where it is there, else AUTOEXEC.BAT: FreeDOS
                    # started with an AUTOEXEC.BAT of FDAUTO.BAT's text, and FDAUTO.BAT taken out
                    with fs.openbin("/FDAUTO.BAT", "r") as f:
                        orig["/AUTOEXEC.BAT"] = f.read()
                    with fs.openbin("/AUTOEXEC.BAT", "w") as f:
                        f.write(orig["/AUTOEXEC.BAT"])
                    fs.remove("/FDAUTO.BAT")
                    assert "/P=C:\\FDAUTO.BAT" in cfgtext
                    cfgtext = cfgtext.replace("/P=C:\\FDAUTO.BAT", "/P=C:\\AUTOEXEC.BAT")
                with fs.openbin("/CONFIG.SYS", "w") as f:
                    f.write(cfgtext.encode("ascii"))
            # an interrupted run's state (design record 0009, section 4.4): CONFIG.SYS left
            # under its rollback name by a power loss between its two renames, and the
            # journal naming it; DOS starts without CONFIG.SYS, and the installer's first
            # act is to put it back
            with fs.openbin("/CONFIG.SYS", "r") as f:
                cfgdata = f.read()
            orig["/CONFIG.SYS"] = cfgdata
            fs.remove("/CONFIG.SYS")
            with fs.openbin("/CONFIGS.RD$", "w") as f:
                f.write(cfgdata)
            # the journal as the installer writes it, of this version (2), whose rollback
            # name is CONFIGS.RD$: the header, the record (the live name, the replacement's
            # and the original's size and CRC-32), the trailer. A journal of version 1, in
            # the earlier names (CONFIG.RD$), is the host test's (insttest.c, upgrade)
            crc = zlib.crc32(cfgdata) & 0xFFFFFFFF
            body = b"RDCUTX 2 00000000\n" + (
                "F\tC:\\CONFIG.SYS\t%d\t%08X\t%d\t%08X\n" % (len(cfgdata), crc, len(cfgdata), crc)).encode("ascii")
            with fs.openbin("/RDCUTX.LOG", "w") as f:
                f.write(body + ("END\t1\t%08X\n" % (zlib.crc32(body) & 0xFFFFFFFF)).encode("ascii"))
            c["CONFIG.SYS staged under its rollback name before the first boot"] = (
                not fs.exists("/CONFIG.SYS") and fs.readbytes("/CONFIGS.RD$") == cfgdata)
        finally:
            fs.close()
        view.commit(self.dir)
        if self.scan_case:
            source = copied[self.second]
            windows = relocate_tree(source, self.second, "/")
            scan_disk(self.scan_image, windows)
            expected = ({**windows[0], "/RDCUSCAN.TXT": SCAN_MARKER}, windows[1])
            key = "generated D: FAT16 partition and root contents verified"
            c[key] = False
            verify_scan_disk(self.scan_image, expected)
            c[key] = True
            self.original_trees["D/"] = expected
            self.expected_menu["D:\\"] = self.expected_menu[dos_path("C" + self.second)]
        for g in files_to_restore:
            if g not in orig:
                orig[g] = base_file(a.base, g)
        try:
            self.start()
            if a.system == "fd14":
                # with no CONFIG.SYS FreeDOS's command interpreter asks for the date and the time
                if self.wait("Enter new date", 60, "boot1 date"):
                    hostrun.type_text(self.q, "\n")     # Enter keeps the date it shows
                    if self.wait("Enter new time", 20, "boot1 time"):
                        hostrun.type_text(self.q, "\n")
            c["prompt at the first start"] = self.idle(120, "boot1")
            c["no driver before the installation"] = (
                c["prompt at the first start"] and "RDCUDOS" not in self.e9text())
            install = "C:\\PKG\\RDCUINS /PLAIN"
            supported = {"C" + self.primary}
            if a.second_from:
                supported.add("C" + self.second)
            if self.scan_case:
                if not self.set_scan_path("before setup"):
                    return
                if self.scan_case == "explicit":
                    selected = {"C" + self.primary}
                    path = dos_path("C" + self.primary)
                    listed = self.cmd(install + " /W:" + path + " /STD", "Windows installations:",
                                      120, "explicit Windows selection")
                    c["explicit selection lists only the deep Windows path"] = (
                        listed and menu_entries(self.last_screen, False) == [(None, path, self.expected_menu[path])]
                        and "Set up which of them?" not in self.last_screen)
                    c["explicit selection installed"] = installed = (
                        listed and self.agree() and self.wait("is installed", 120, "explicit selection installed"))
                else:
                    selected = {"D/", "C" + self.second} if self.scan_case == "subset" else set()
                    installed = self.choose_windows(install + " /STD",
                                                    sorted(map(dos_path, selected)) if selected else "0")
                if not installed:
                    return
                self.check_installed(self.scan_case, selected, pkg)
                self.restore_scan_path("setup")
            elif a.legacy_only:
                if not self.choose_windows(install, [dos_path("C" + PRIMARY)]):
                    return
                self.check_installed("legacy setup", set(), pkg)
            else:
                if untouched:
                    if not self.choose_windows(install, "A"):
                        return
                    self.check_installed("A without /STD", set(), pkg)
                elif not self.cmd(install + " /ALL /Y", "is installed", 120, "install without /STD"):
                    return
                self.cmd("COPY %s C:\\PKG\\SYS0.TXT" % dos_path("C" + primary_sys),
                         "=>>" if a.system == "fd14" else "copied", 20, "copy SYS0")
                wsw = " /WAPI" if a.wapi else ""
                self.cmd(install + " /ALL /Y /STD" + wsw, "is installed", 120, "install 1")
                first = self.check_installed("first /STD", supported, pkg)
                self.copies(1)
                self.cmd(install + " /ALL /Y /STD" + wsw, "is installed", 120, "install 2")
                second = self.check_installed("second /STD", supported, pkg)
                c["second /STD left installed trees and DOS startup files unchanged"] = first == second
                self.copies(2)
            c["the interrupted run's CONFIG.SYS put back first"] = any(
                "CONFIG.SYS put back from C:\\CONFIGS.RD$" in ln for v in self.res["screens"].values() for ln in v)
            self.q.keys("ctrl", "alt", "delete")
            time.sleep(5)
            c["prompt after the restart"] = self.idle(180, "boot2")
            if a.cd:  # AUTOEXEC.BAT's line echoes a prompt before MSCDEX has answered
                self.wait("Drive %s:" % a.letter.upper(), 30, "boot2 mscdex")
            e9 = self.e9text()
            c["the driver loaded from the installer's line"] = "RDCUDOS" in e9 and ("UHCI" in e9 or "xHCI" in e9)
            loads = e9.count("RDCUDOS")
            boot2 = "\n".join(ln for v in self.res["screens"].values() for ln in v)
            if a.wapi:
                c["RDCUWAPI.COM loaded at the start: typed again, it is loaded already"] = self.cmd(
                    "C:\\RDCUSB\\RDCUWAPI", "RDCUWAPI: already loaded", 30, "RDCUWAPI typed again")
            if a.cd:
                L = a.letter.upper()
                c["RDCUCD.SYS loaded: its device's units"] = "device RDCUCD01" in boot2
                c["MSCDEX gave the CD drive %s:" % L] = ("Drive %s: = Driver RDCUCD01 unit 0" % L) in boot2
                self.cmd("DIR %s:\\" % L, "README", 60, "dir of the CD")
                c["DIR %s: lists the CD's README.TXT" % L] = self.res["checks"]["dir of the CD"]
                first = chr(ord(L) - 2)
                self.cmd("DIR %s:" % first, "Invalid drive", 30, "the first reserved letter")
                c["%s:, the first reserved letter, still hidden: no CD there" % first] = \
                    self.res["checks"]["the first reserved letter"]
                self.cmd("C:\\PKG\\RDCUINS /ALL /Y /STD", "is installed", 120, "install 3, the driver loaded")
                self.cmd("COPY C:\\AUTOEXEC.BAT C:\\PKG\\AUT3.TXT", "copied", 20, "copy AUT3")
            if a.start_windows:
                self.windows_over()
                if not c.get("Windows left: the prompt back"):
                    return
            if a.group and not a.config_only:
                top = dos_path("C" + self.primary)
                self.cmd("COPY %s\\PROGMAN.INI C:\\PKG\\PM1.TXT" % top, None, 20, "copy PM1")
                self.cmd("COPY %s\\WIN.INI C:\\PKG\\WINW.TXT" % top, None, 20, "copy WINW")
                self.cmd("MD C:\\PKG\\G1", None, 20, "md G1")
                self.cmd("COPY %s\\*.GRP C:\\PKG\\G1" % top, None, 30, "copy the group files")
            self.cmd("MEM /C > C:\\PKG\\MEM.TXT", None, 60, "mem")
            if self.scan_case and not self.set_scan_path("before removal"):
                return
            if a.undo_edits:
                self.cmd("C:\\PKG\\USEREDIT.BAT", None, 30, "append a user entry to installed WIN.INI")
                edited, _ = self.snapshot("before removal with user edits")
                win = edited["C" + self.primary][0].get(primary_win)
                c["user entry and RDC entries both present before removal"] = (
                    ini_value(win, "BatchUser", "Keep") == "RDCU installer user edit"
                    and "C:\\RDCUSB\\RDCUWHL.EXE" in (ini_value(win, "windows", "load") or "").upper())
            if a.uninstall_item:
                if not self.item_uninstall():
                    return
            else:
                self.cmd("C:\\RDCUSB\\RDCUUNI /Y", "is uninstalled", 120, "uninstall")
                if self.scan_case:
                    self.restore_scan_path("removal")
                if self.ready("uninstall completed"):
                    self.q.keys("ctrl", "alt", "delete")
            time.sleep(5)
            c["prompt after the uninstall's restart"] = self.idle(180, "boot3")
            time.sleep(3)
            c["no driver after the uninstall"] = self.e9text().count("RDCUDOS") == loads
            self.cmd("MEM /C > C:\\PKG\\MEMEND.TXT", None, 60, "mem after reboot")
            if a.wapi:
                c["RDCUWAPI.COM not loaded after the uninstall: the package's copy finds no driver"] = self.cmd(
                    "C:\\PKG\\RDCUWAPI", "RDCUDOS.SYS does not answer", 30, "RDCUWAPI after the uninstall")
            c["DOS is idle before reading the restored files"] = self.idle(60, "final disk read")
        finally:
            self.stop()
        view, fs = hostrun._overlay_fs(self.disk, True)
        try:
            def rd(g):
                if not fs.exists(g):
                    return None
                with fs.openbin(g, "r") as f:
                    return f.read()
            for g in files_to_restore:
                if not (a.undo_edits and g == primary_win):
                    c["%s as it was, byte for byte" % g] = rd(g) == orig[g]
            if a.undo_edits:
                original = orig[primary_win]
                win = rd(primary_win)
                c["WIN.INI retains the user entry and removes the RDC edits"] = (
                    (win or b"").replace(USER_EDIT.strip(b"\r\n"), b"").strip(b"\r\n")
                    == original.strip(b"\r\n")
                    and ini_value(win, "BatchUser", "Keep") == "RDCU installer user edit")
                c["WIN.RDU holds the original WIN.INI bytes"] = rd(self.primary + "/WIN.RDU") == original
            for path, state in self.original_trees.items():
                if path == "D/":
                    self.compare_tree("after uninstall", path, state, scan_disk_state(self.scan_image))
                elif not (a.start_windows and path == "C" + self.primary):
                    if a.undo_edits and path == "C" + self.primary:
                        original, dirs = state
                        state = ({**original, primary_win: win,
                                  self.primary + "/WIN.RDU": original[primary_win]}, dirs)
                    self.compare_tree("after uninstall", path, state, tree_state(fs, path[1:]))
            if not (self.scan_case or a.legacy_only):
                sys0 = rd("/PKG/SYS0.TXT")
                c["setup without /STD left SYSTEM.INI as it was"] = sys0 is not None and sys0 == orig[primary_sys]
                for k in ("CFG", "SYS", "WIN") + (("AUT",) if a.cd or a.wapi else ()):
                    one, two = rd("/PKG/%s1.TXT" % k), rd("/PKG/%s2.TXT" % k)
                    c["%s: the second run left it as the first wrote it" % k] = one is not None and one == two
            if a.cd:
                cfg1 = (rd("/PKG/CFG1.TXT") or b"").decode("latin-1").split("\r\n")
                aut1 = (rd("/PKG/AUT1.TXT") or b"").decode("latin-1").split("\r\n")
                k = [i for i, ln in enumerate(cfg1) if ln.upper().endswith("\\RDCUDOS.SYS")]
                c["CONFIG.SYS: RDCUCD.SYS right after the driver"] = bool(k) and k[0] + 1 < len(cfg1) and \
                    cfg1[k[0] + 1] == "DEVICE=C:\\RDCUSB\\RDCUCD.SYS"
                c["CONFIG.SYS: LASTDRIVE=Z"] = "LASTDRIVE=Z" in cfg1
                want = "C:\\DOS\\MSCDEX.EXE /D:RDCUCD01 /L:%s" % a.letter.upper()
                c["AUTOEXEC.BAT: %s" % want] = want in aut1
                c["the run with the driver loaded left AUTOEXEC.BAT as the first wrote it"] = \
                    rd("/PKG/AUT3.TXT") is not None and rd("/PKG/AUT3.TXT") == rd("/PKG/AUT1.TXT")
                self.res["installed AUTOEXEC.BAT"] = "\r\n".join(aut1)
                c["no AUTOEXEC.RDU left, RDCUCD.SYS gone"] = not fs.exists("/AUTOEXEC.RDU") and \
                    not fs.exists("/RDCUSB/RDCUCD.SYS")
            if a.wapi:
                aut1 = (rd("/PKG/AUT1.TXT") or b"").decode("latin-1").split("\r\n")
                lead = 0
                for ln in aut1:
                    w = ln.strip().lstrip("@").strip().split()
                    if w and w[0].upper() not in ("ECHO", "REM"):
                        break
                    lead += 1
                c["AUTOEXEC.BAT: C:\\RDCUSB\\RDCUWAPI.COM after its leading ECHO and REM lines"] = \
                    lead < len(aut1) and aut1[lead] == "C:\\RDCUSB\\RDCUWAPI.COM"
                c["AUTOEXEC.BAT: one line of RDCUWAPI.COM"] = \
                    sum(1 for ln in aut1 if "RDCUWAPI" in ln.upper()) == 1
                c["no AUTOEXEC.RDU left, RDCUWAPI.COM gone"] = not fs.exists("/AUTOEXEC.RDU") and \
                    not fs.exists("/RDCUSB/RDCUWAPI.COM")
                self.res["installed AUTOEXEC.BAT"] = "\r\n".join(aut1)
            self.res["installed CONFIG.SYS"] = (rd("/PKG/CFG1.TXT") or b"").decode("latin-1")
            self.res["installed SYSTEM.INI [boot] and [RdcUsb]"] = [
                ln for ln in (rd("/PKG/SYS1.TXT") or b"").decode("latin-1").split("\r\n")
                if "mouse.drv" in ln or "RdcUsb" in ln]
            self.res["installed WIN.INI load= and [RdcUsbWheel]"] = [
                ln for ln in (rd("/PKG/WIN1.TXT") or b"").decode("latin-1").split("\r\n")
                if ln.lower().startswith("load=") or "RdcUsb" in ln]
            mem = (rd("/PKG/MEM.TXT") or b"").decode("latin-1")
            self.res["MEM /C, the driver's line"] = [ln.strip() for ln in mem.split("\r\n") if "RDCU" in ln.upper()]
            mem_end = rd("/PKG/MEMEND.TXT")
            c["MEM /C shows RDCUDOS only before removal"] = (
                re.search(r"(?im)^\s*RDCUDOS\b", mem) is not None
                and bool(mem_end) and re.search(rb"(?im)^\s*RDCUDOS\b", mem_end) is None)
            c["no journal, staged or rollback files in the boot root"] = not any(
                fs.exists(p) for p in ("/RDCUTX.LOG", "/CONFIGS.$$$", "/CONFIGS.RD$", "/CONFIGR.$$$",
                                       "/CONFIGR.RD$", "/CONFIG.RU$", "/AUTOEXEC.$$$", "/AUTOEXEC.RD$",
                                       "/AUTOEXER.$$$", "/AUTOEXER.RD$", "/CONFIG.RDU", "/AUTOEXEC.RDU"))
            for path in self.original_trees:
                if not path.startswith("C"):
                    continue
                dst = path[1:]
                c[dos_path(path) + ": no mouse or installer residue"] = not any(
                    fs.exists(dst + "/" + name)
                    for name in ("SYSTEM/RDCUMOUS.DRV", "SYSTEM.RDU", "SYSTEMI.$$$", "SYSTEMI.RD$",
                                 "SYSTEMR.$$$", "SYSTEMR.RD$", "WINI.$$$", "WINI.RD$", "WINR.$$$", "WINR.RD$",
                                 "PROGMAN.RDU", "PROGMANI.$$$", "PROGMANI.RD$")
                    + (() if a.undo_edits else ("WIN.RDU",)))
            c["C:\\RDCUSB removed"] = not fs.exists("/RDCUSB")
            if a.group:
                self.group_checks(rd, fs, orig)
        finally:
            fs.close()

    def go(self):
        c = self.res["checks"]
        try:
            self.run_guest()
        except Exception as exc:
            c["reading completed"] = False
            self.res["error"] = str(exc)
            print("FAILED:", exc, file=sys.stderr)
        self.res["e9"] = self.e9text().splitlines()
        with open(os.path.join(self.dir, "result.json"), "w") as f:
            json.dump(self.res, f, indent=1)
        if not self.a.keep_disk:
            for path in (self.disk, self.scan_image):
                if path and os.path.isfile(path):
                    os.remove(path)
        return report_checks(c)


def report_checks(checks):
    bad = [name for name, ok in checks.items() if not ok]
    print("%d checks, %d failed" % (len(checks), len(bad)))
    for name in bad:
        print("FAILED:", name)
    return int(bool(bad))


def input_paths(a):
    return [a.base, a.driver, a.inst, a.win, a.windows_from, a.second_from, a.legacy_only, a.manual, a.winusb,
            *(img for img, _, _ in a.untouched_from)]


def parse_args(argv):
    ap = argparse.ArgumentParser()
    for name in ("base", "driver", "win", "inst", "run"):
        ap.add_argument("--" + name)
    ap.add_argument("--port", type=int, default=4471)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--keep-disk", action="store_true")
    ap.add_argument("--cd", action="store_true", help="RDCUCD.SYS in the package and a USB CD (record 0009, 4.10)")
    ap.add_argument("--letter", default="F", help="with --cd: MSCDEX's /L: the installer must write")
    ap.add_argument("--wapi", action="store_true",
                    help="RDCUWAPI.COM in the package, /WAPI given, its line read (record 0007, section 15)")
    ap.add_argument("--system", default="msdos622", choices=("msdos622", "fd14"))
    ap.add_argument("--hc", default="uhci", choices=("uhci", "xhci"))
    ap.add_argument("--ram", type=int, default=32, help="the guest's memory, MB")
    ap.add_argument("--start-windows", action="store_true",
                    help="Windows started over the installation, a USB mouse in the machine (tasks 4.2, 6.2)")
    ap.add_argument("--winflag", default="/S", help="with --start-windows: WIN's switch (/S standard mode, /R real mode, /3 or none)")
    ap.add_argument("--win-wait", type=int, default=75, help="with --start-windows: seconds left to Windows to start")
    ap.add_argument("--windows-from", default="", help="a base image whose C:\\WINDOWS is copied into the run's disk")
    ap.add_argument("--second-from", default="", help="a base image whose C:\\WINDOWS is copied to --second-dir (task 4.3)")
    ap.add_argument("--second-dir", default="WIN30", help="the folder of the second installation")
    ap.add_argument("--group", action="store_true",
                    help="with --start-windows: RDCUGRP.EXE and MANUALS\\INDEX.TXT, the program group read (task 6.5)")
    ap.add_argument("--uninstall-item", action="store_true",
                    help="with --group: the uninstaller run from Windows by the Uninstall item's command")
    ap.add_argument("--item-dos-handoff", action="store_true", help="Windows 3.0's Uninstall item returns to DOS")
    ap.add_argument("--missing-win-keys", action="store_true", help="start with no load= or run= in the primary WIN.INI")
    ap.add_argument("--manual", help="real manual to stage as MANUALS\\INDEX.TXT and open with --group")
    ap.add_argument("--untouched-from", action="append", nargs=3, default=[],
                    metavar=("IMG", "DIR", "LABEL"), help="add a Windows tree and verify no file changes")
    ap.add_argument("--batch-scan", action="store_true", help="run three independent discovery and selection cases")
    ap.add_argument("--legacy-only", metavar="IMG", help="select the sole Windows 1 or 2 tree from IMG")
    ap.add_argument("--undo-edits", action="store_true", help="add a user WIN.INI entry before DOS uninstall")
    ap.add_argument("--config-only", action="store_true", help="check Windows setup and group request from DOS")
    ap.add_argument("--click-items", action="store_true", help="activate the group items with the USB mouse")
    ap.add_argument("--refuse", action="store_true", help="check Setup's WINUSB refusal or CHAIN handling")
    ap.add_argument("--refuse-kind", choices=("cfg", "cfgsw", "part", *CHAIN_TARGETS))
    ap.add_argument("--winusb", metavar="DIR", help="directory holding WINUSB.SYS and WINUCORE.BIN")
    ap.add_argument("--selfcheck", action="store_true", help="validate the CLI, FAT fixtures and evidence offline")
    a = ap.parse_args(argv)
    if a.selfcheck:
        if argv != ["--selfcheck"]:
            ap.error("--selfcheck takes no guest arguments")
        return a
    for name in ("base", "driver", "win", "inst", "run"):
        if not getattr(a, name):
            ap.error("--" + name + " is required")
    if a.refuse:
        if not a.refuse_kind:
            ap.error("--refuse needs --refuse-kind")
        if a.refuse_kind in CHAIN_TARGETS:
            if a.system != "fd14" or a.winusb:
                ap.error("CHAIN readings use FreeDOS 1.4 without --winusb")
        elif not a.winusb:
            ap.error("WINUSB refusal readings need --winusb")
        if (a.batch_scan or a.legacy_only or a.undo_edits or a.config_only or a.start_windows
                or a.group or a.cd or a.wapi or a.missing_win_keys or a.second_from or a.untouched_from):
            ap.error("--refuse uses one Windows 3.1 tree and the DOS package without optional modes")
        if a.system == "fd14" and not a.windows_from:
            ap.error("FreeDOS refusal readings need --windows-from")
    elif a.winusb or a.refuse_kind:
        ap.error("--winusb and --refuse-kind need --refuse")
    if a.config_only:
        if a.start_windows:
            ap.error("--config-only cannot start Windows")
        a.group = True
    if (a.config_only or a.click_items) and not a.manual:
        a.manual = os.path.join(os.path.dirname(os.path.normpath(a.driver)), "manual.txt")
    if a.manual and not (a.group and (a.start_windows or a.config_only)):
        ap.error("--manual needs --group with --start-windows or --config-only")
    if a.uninstall_item and not (a.group and a.start_windows):
        ap.error("--uninstall-item needs --group and --start-windows")
    if a.item_dos_handoff and not a.uninstall_item:
        ap.error("--item-dos-handoff needs --uninstall-item")
    if a.click_items and not (a.start_windows and a.group and a.uninstall_item):
        ap.error("--click-items needs --start-windows, --group and --uninstall-item")
    if sum(bool(flag) for flag in (a.batch_scan, a.legacy_only, a.undo_edits, a.config_only)) > 1:
        ap.error("select one of --batch-scan, --legacy-only, --undo-edits or --config-only")
    a.second_dir = a.second_dir.replace("\\", "/")
    if a.batch_scan and (not a.second_from or a.second_dir.upper() != "DOS/WIN30"):
        ap.error("--batch-scan needs --second-from and --second-dir DOS/WIN30")
    if (a.batch_scan or a.legacy_only) and (a.start_windows or a.group or a.cd or a.wapi or a.missing_win_keys):
        ap.error("scan and legacy-only readings use the DOS package without optional modes")
    if a.legacy_only and (a.windows_from or a.second_from or a.untouched_from):
        ap.error("--legacy-only requires a single Windows tree")
    if a.undo_edits and (a.start_windows or a.group):
        ap.error("--undo-edits uses DOS setup and uninstall")
    if a.system == "fd14" and (a.batch_scan or a.config_only) and not a.windows_from:
        ap.error("FreeDOS scan and config readings need --windows-from")
    seen = {"WINDOWS", "PKG", "RDCUSB"}
    if a.second_from:
        if (not re.fullmatch(r"[A-Za-z0-9_]{1,8}(?:/[A-Za-z0-9_]{1,8})?", a.second_dir)
                or a.second_dir.split("/")[0].upper() in seen):
            ap.error("--second-dir needs a distinct DOS folder up to two levels deep")
        seen.add(a.second_dir.split("/")[0].upper())
    if a.batch_scan:
        seen.add("DEEP")
    for _, name, _ in a.untouched_from:
        if not re.fullmatch(r"[A-Za-z0-9_]{1,8}", name) or name.upper() in seen:
            ap.error("--untouched-from needs a unique guest root folder name (1 to 8 characters)")
        seen.add(name.upper())
    hostrun.dos_switches(ap, "--winflag", a.winflag)
    return a


def selfcheck():
    runs = 0
    for system in ("msdos622", "fd14"):
        fd = system == "fd14"
        dos = "fd14.img" if fd else "dos622.img"
        w31, w30 = "dos-win-w31.img", "dos-win-w30.img"
        w104, w203, wfw = "dos-win-w104.img", "dos-win-w203.img", "dos-win-wfw311.img"
        primary, base30 = (dos, dos) if fd else (w31, w30)
        import31 = ["--windows-from", w31] if fd else []
        import30 = ["--windows-from", w30] if fd else []
        old = ["--untouched-from", w104, "WIN104", "Windows 1.0x",
               "--untouched-from", w203, "WIN203", "Windows 2.x",
               "--untouched-from", wfw, "WFW311", "Windows for Workgroups 3.11"]
        second = ["--second-from", w30, "--second-dir", "DOS/WIN30"]
        group = ["--start-windows", "--group", "--uninstall-item", "--click-items"]
        handoff = ["--item-dos-handoff"]
        cases = [
            ("mixed", primary, import31 + second + old + ["--missing-win-keys"], "missing_win_keys"),
            ("scan", primary, import31 + second + old + ["--batch-scan"], "batch_scan"),
            ("old1", dos, ["--legacy-only", w104], "legacy_only"),
            ("old2", dos, ["--legacy-only", w203], "legacy_only"),
            ("undo-edits", primary, import31 + ["--missing-win-keys", "--undo-edits"], "undo_edits"),
            ("w30r", base30, import30 + ["--ram", "16", "--winflag=/R"] + group + handoff, "click_items"),
            ("w30s", base30, import30 + ["--ram", "16", "--winflag=/S"] + group + handoff, "click_items"),
            ("w31s", primary, import31 + ["--winflag=/S"] + group + ["--missing-win-keys"], "click_items"),
        ]
        if fd:
            cases += [
                ("w30-config", dos, import30 + ["--ram", "16", "--config-only"], "config_only"),
                ("w31-config", dos, import31 + ["--config-only"], "config_only"),
            ]
        for name, base, options, mode in cases:
            args = parse_args(["--system", system, "--base", base, "--run", "run/" + name,
                               "--driver", "stage/dos", "--inst", "stage/dos", "--win", "stage/win",
                               "--qemu", "qemu-system-i386", "--port", "4471"] + options)
            assert getattr(args, mode) and args.base == base and args.system == system, name
            if name in ("mixed", "scan"):
                assert args.second_dir == "DOS/WIN30" and len(args.untouched_from) == 3, name
            if args.config_only:
                assert args.group and os.path.normpath(args.manual) == os.path.normpath("stage/manual.txt"), name
            if args.click_items:
                assert os.path.normpath(args.manual) == os.path.normpath("stage/manual.txt"), name
                assert args.item_dos_handoff == name.startswith("w30"), name
                assert args.winflag == ("/R" if name == "w30r" else "/S"), name
            if fd:
                himem = "/WINDOWS/HIMEM.SYS"
                files = {himem: b"Windows 3.1 HIMEM"} if name == "w31s" else {}
                fs = argparse.Namespace(isfile=files.__contains__, writebytes=files.__setitem__)
                with patch(__name__ + ".base_file", return_value=b"Windows 3.0 HIMEM") as read:
                    config = prepare_fd_config(args, fs)
                original = hostrun.config_sys("fd14", "raw", driver=False)
                if name in ("w30s", "w31s"):
                    first, _, rest = original.partition("\r\n")
                    assert first == r"DEVICE=C:\FREEDOS\BIN\HIMEMX.EXE", name
                    assert config == "DEVICE=C:\\WINDOWS\\HIMEM.SYS\r\n" + rest, name
                else:
                    assert config == original and files == {}, name
                if name == "w30s":
                    read.assert_called_once_with(w30, "/HIMEM.SYS")
                    assert files == {himem: b"Windows 3.0 HIMEM"}, name
                else:
                    read.assert_not_called()
            print("OK: %s %s arguments" % (system, name))
            runs += 1
    screen = ("Windows installations found:\n  1  D:\\                      Windows 3.0\n"
              "  2  C:\\DEEP\\WIN\\W31           Windows 3.1\nSet up which of them? Numbers")
    assert menu_entries(screen, True) == [
        (1, "D:\\", "Windows 3.0"), (2, "C:\\DEEP\\WIN\\W31", "Windows 3.1")]
    assert menu_entries("Windows installations:\n  C:\\DEEP\\WIN\\W31   Windows 3.1\n", False) == [
        (None, "C:\\DEEP\\WIN\\W31", "Windows 3.1")]
    base_args = ["--base", "dos.img", "--run", "run", "--driver", "dos", "--win", "win", "--inst", "dos"]
    for system in ("msdos622", "fd14"):
        import31 = ["--windows-from", "w31.img"] if system == "fd14" else []
        for kind in ("cfg", "cfgsw", "part"):
            args = parse_args(base_args + ["--system", system, "--refuse", "--winusb", "winusb",
                                           "--refuse-kind", kind] + import31)
            assert args.refuse and args.refuse_kind == kind and "winusb" in input_paths(args)
            print("OK: %s refusal %s arguments" % (system, kind))
            runs += 1
    assert refuse_system_ini(b"[other]\r\nmouse.drv=other\r\n[boot]\r\n; keep\r\n"
                             b" Mouse.Drv = MOUSE.DRV\r\n[386Enh]\r\nmouse.drv=enh\r\n") == (
        b"[other]\r\nmouse.drv=other\r\n[boot]\r\n; keep\r\n"
        b"mouse.drv=WINMOUSE.DRV\r\n[386Enh]\r\nmouse.drv=enh\r\n")
    batch = refuse_batch(REFUSE_COMMANDS["nul"]).splitlines()
    assert batch[1:3] == [br"C:\PKG\RDCUINS /ALL < NUL", b"IF ERRORLEVEL 5 IF NOT ERRORLEVEL 6 GOTO EXPECTED"]
    chain_message = (r"Found WINUSB.SYS in C:\WCHAIN.SYS. Use WINUSB's UNINUSB.EXE to remove it"
                     " and its Windows parts, then run Setup again.")
    for kind, target, status, message in (
            ("chain-a", br"A:\NOPE.SYS", 1, r"Cannot read A:\NOPE.SYS. Setup stopped."),
            ("chain-c", br"C:\NOPE.SYS", 0, "RDCUSB is installed."),
            ("chain-w", br"C:\WCHAIN.SYS", 5, chain_message)):
        args = parse_args(base_args + ["--system", "fd14", "--refuse-kind", kind, "--refuse",
                                       "--windows-from", "w31.img"])
        assert args.refuse_kind == kind and not args.winusb
        files = {}
        fs = argparse.Namespace(writebytes=files.__setitem__)
        assert chain_config(fs, b"REM start\r\n", kind) == b"REM start\r\nCHAIN=" + target + b"\r\n"
        assert files == ({"/WCHAIN.SYS": b"DEVICE=C:\\WINUSB\\WINUSB.SYS\r\n"} if kind == "chain-w" else {})
        batch = refuse_batch(" /ALL", status, kind == "chain-a").splitlines()
        lower_bound = f"IF ERRORLEVEL {status} " if status else ""
        assert f"{lower_bound}IF NOT ERRORLEVEL {status + 1} GOTO EXPECTED".encode("ascii") in batch
        assert (br"PATH A:\;%PATH%" in batch) == (kind == "chain-a")
        screen = "\n".join(message[i:i + 80].rstrip() for i in range(0, len(message), 80)) + "\nC:\\>"
        assert refuse_screen(screen, kind)
        assert not refuse_screen("Cannot read C:\\OTHER.SYS. Setup stopped.", kind)
        if kind == "chain-w":
            assert not refuse_screen(screen.replace("WCHAIN.SYS", "CONFIG.SYS"), kind)
        print("OK: fd14 %s fixture, exit status and screen" % kind)
        runs += 1
    msg = ("Found WINMOUSE.DRV in C:\\WINDOWS\\SYSTEM.INI. Use WINUSB's UNINUSB.EXE to remove it "
           "and its Windows parts, then run Setup again.")
    screen = msg[:80].rstrip() + "\n" + msg[80:] + "\nERRORLEVEL 5\nC:\\>"
    assert refuse_screen(screen, "part")
    assert not refuse_screen(screen, "cfg") and not refuse_screen(screen.replace("again.", "later."), "part")
    for invalid in (["--batch-scan"], ["--click-items"], ["--config-only", "--start-windows"],
                    ["--legacy-only", "old.img", "--windows-from", "win.img"], ["--refuse"],
                    ["--refuse-kind", "cfg"], ["--winusb", "winusb"],
                    ["--refuse", "--refuse-kind", "chain-a", "--windows-from", "win.img"],
                    ["--refuse", "--refuse-kind", "chain-c", "--system", "fd14",
                     "--windows-from", "win.img", "--winusb", "winusb"],
                    ["--undo-edits", "--batch-scan"],
                    ["--second-from", "win.img", "--second-dir", "DOS/../WIN30"]):
        with redirect_stderr(io.StringIO()):
            try:
                parse_args(base_args + invalid)
            except SystemExit as exc:
                assert exc.code == 2, invalid
            else:
                raise AssertionError("accepted incompatible arguments: %r" % invalid)
    with tempfile.TemporaryDirectory(dir=os.getcwd()) as temp:
        def fake_guest(run):
            for path in (run.disk, run.scan_image):
                if path:
                    with open(path, "wb") as f:
                        f.write(b"fake disk")
            run.res["checks"]["guest check"] = True

        def read_result(*parts):
            with open(os.path.join(temp, *parts, "result.json")) as f:
                return json.load(f)

        args = parse_args(base_args)
        with patch.object(Inst, "run_guest", fake_guest), redirect_stdout(io.StringIO()) as output:
            for keep in (False, True):
                name = "keep" if keep else "discard"
                args.run = os.path.join(temp, name)
                args.keep_disk = keep
                assert run_reading(args) == 0
                assert read_result(name)["checks"] == {"guest check": True}
                assert os.path.exists(os.path.join(args.run, "disk.qcow2")) == keep
            args.keep_disk = False
            args.batch_scan = True
            args.run = os.path.join(temp, "scan")
            assert run_reading(args) == 0
            summary = read_result("scan")
            assert summary["cases"] == {case: case + "/result.json" for case in SCAN_CASES}
            assert summary["checks"] == {case + ": guest check": True for case in SCAN_CASES}
            for case in SCAN_CASES:
                assert read_result("scan", case)["checks"] == {"guest check": True}
                assert not os.path.exists(os.path.join(args.run, case, "scan-d.img"))
            assert output.getvalue().splitlines()[-1] == "3 checks, 0 failed"

            def failed_case(run):
                fake_guest(run)
                if run.scan_case == SCAN_CASES[0]:
                    raise RuntimeError("fake scan error")

            args.run = os.path.join(temp, "failed-scan")
            with patch.object(Inst, "run_guest", failed_case), redirect_stderr(io.StringIO()):
                assert run_reading(args) == 1
            failed = read_result("failed-scan")
            assert failed["checks"][SCAN_CASES[0] + ": reading completed"] is False
            assert len(failed["cases"]) == len(SCAN_CASES)

    rig = Inst.__new__(Inst)
    keys = []
    rig.q = argparse.Namespace(keys=lambda *key: keys.append(key))
    with patch.object(time, "sleep"):
        rig.type_dos("COPY C:\\WINDOWS\\*.GRP C:\\PKG\\G1\n")
    assert ("shift", "8") in keys and keys[-1] == ("ret",)

    rig.a = argparse.Namespace(winflag="/S", win_wait=10)
    rig.primary = PRIMARY
    rig.res = {"checks": {}}
    calls = []
    rig.cmd = lambda command, *args: calls.append(command) or True
    rig.ready = lambda label: True
    rig.type_dos = calls.append
    rig.png = calls.append
    rig.shot = calls.append
    old = "the shell's mouse flags 3000,\n"
    for flag in ("0000", "3000"):
        calls.clear()
        clock = iter((0, 1, 11))
        logs = iter((old, old + "the shell's mouse flags " + flag + ",\n"))
        rig.e9text = lambda: next(logs)
        with patch.object(time, "monotonic", lambda: next(clock)), patch.object(time, "sleep"):
            assert rig.start_windows("start") == (flag == "3000")
        assert calls[:2] == ["CD C:\\WINDOWS", "WIN /S\n"]
        assert rig.res["checks"]["start: Windows mouse mailbox active"] == (flag == "3000")
    assert not windows_mouse_active("the shell's mouse flags 1000,")

    calls.clear()
    assert 80 <= len(MANUAL.splitlines()) and len(MANUAL) < 8192
    rig.gui_key = lambda *key: calls.append(key)
    rig.gui_type = calls.append
    rig.png = lambda label: None
    rig.program_run = lambda command: calls.append(command) or (4, 1, [b"a" * 12])
    rig.gui_menu = lambda *keys, label: "file menu"
    manual = (4, 1, [b"b" * 12])
    rig.gui_changed = lambda frame, label: manual if label == "Notepad with the staged manual" else label
    assert rig.open_manual() == manual
    assert calls == ["NOTEPAD.EXE", ("o",), "C:\\RDCUSB\\MANUALS\\INDEX.TXT", ("ret",)]
    calls.clear()
    rig.gui_changed = lambda *args: (_ for _ in ()).throw(RuntimeError("no Open dialog"))
    try:
        rig.open_manual()
    except RuntimeError as exc:
        assert str(exc) == "no Open dialog"
    else:
        raise AssertionError("continued without the Notepad Open dialog")
    assert calls == ["NOTEPAD.EXE", ("o",)]

    windows = ({"/WINDOWS/WIN.COM": b"fixture\x00", "/WINDOWS/SYSTEM/USER.EXE": b"user"},
               ["/WINDOWS", "/WINDOWS/EMPTY", "/WINDOWS/SYSTEM"])
    root = relocate_tree(windows, "/WINDOWS", "/")
    assert root == ({"/WIN.COM": b"fixture\x00", "/SYSTEM/USER.EXE": b"user"}, ["/", "/EMPTY", "/SYSTEM"])
    with tempfile.TemporaryDirectory(dir=os.getcwd()) as temp:
        path = os.path.join(temp, "scan-d.img")
        try:
            scan_disk(path, ({}, ["/"]))
        except ValueError:
            assert not os.path.exists(path)
        else:
            raise AssertionError("the scan fixture accepted an empty Windows tree")
        scan_disk(path, root)
        expected = ({**root[0], "/RDCUSCAN.TXT": SCAN_MARKER}, root[1])
        verify_scan_disk(path, expected)
        state = scan_disk_state(path)
        assert not any(tree_diff(expected, state).values())
        from pyfatfs.PyFatFS import PyFatFS
        fs = PyFatFS(path, offset=hostrun.part_offset(path))
        try:
            fs.writebytes("/WIN.COM", b"different")
            fs.remove("/SYSTEM/USER.EXE")
            fs.removedir("/EMPTY")
            fs.makedir("/NEW")
            fs.writebytes("/NEW/FILE", b"")
        finally:
            fs.close()
        assert tree_diff(expected, scan_disk_state(path)) == {
            "files added": ["/NEW/FILE"], "files removed": ["/SYSTEM/USER.EXE"],
            "files changed": ["/WIN.COM"], "directories added": ["/NEW"],
            "directories removed": ["/EMPTY"]}
        try:
            verify_scan_disk(path, expected)
        except ValueError:
            pass
        else:
            raise AssertionError("the fixture verifier accepted changed contents")
    # Use the same checks against positive and deliberately broken observations.
    rig = Inst.__new__(Inst)
    rig.res = {"checks": {}}
    rig.expected_menu = {}
    rig.last_screen = "Set up which of them?"
    rig.cmd = lambda *args: True
    assert not rig.choose_windows("RDCUINS /STD", "0")
    assert not rig.res["checks"].pop("numbered menu lists every path and kind once")
    rig.a = argparse.Namespace(group=False)
    rig.original_trees = {"C/WINDOWS": windows}
    cfg = {"/CONFIG.SYS": b" DEVICE = C:\\RDCUSB\\RDCUDOS.SYS /D\r\n", "/AUTOEXEC.BAT": None}
    package = {"/PKG/RDCUDOS.SYS": b"driver"}
    installed = {"/RDCUSB/RDCUDOS.SYS": b"driver"}
    rig.snapshot = lambda _: ({"C/WINDOWS": windows, "C/RDCUSB": (installed, ["/RDCUSB"])}, cfg)
    rig.check_installed("valid", set(), package)
    assert all(rig.res["checks"].values())
    rig.check_installed("empty", set(), {})
    assert rig.res["checks"]["empty: installed package paths and bytes"] is False
    installed["/RDCUSB/EXTRA"] = b"extra"
    rig.check_installed("extra", {"C/WINDOWS"}, package)
    assert rig.res["checks"]["extra: installed package paths and bytes"] is False
    assert not rig.res["checks"]["extra: C:\\WINDOWS original INI backups"]
    assert not rig.res["checks"]["extra: C:\\WINDOWS mouse driver path and bytes"]
    rows = tuple(bytes((i, 0, 255)) * 8 for i in range(48))
    assert scroll_shift(rows, rows[3:] + rows[:3]) == 3
    assert scroll_shift(rows, rows[-3:] + rows[:-3]) is None
    assert scroll_shift(rows, rows) is None

    static = (100, 100, [bytes(300)] * 100)
    def caption(x):
        ink = bytes(3 * x) + b"\xff" * 36 + bytes(300 - 3 * x - 36)
        return (100, 100, static[2][:60] + [ink] * 10 + static[2][70:])

    assert caption_positions(caption(10), caption(64)) == [(16, 43), (70, 43)]
    try:
        caption_positions(static, static)
    except RuntimeError as exc:
        assert str(exc) == "Program Manager selection did not move"
    else:
        raise AssertionError("accepted an unchanged Program Manager screen")

    corner = (100, 100, [b"\xff" * 3 + bytes(297)] + static[2][1:])
    moved = (100, 100, static[2][:40] + [bytes(120) + b"\xff" * 3 + bytes(177)] + static[2][41:])
    rig.park_pointer = lambda: None
    rig.relative = lambda dx, dy: None
    rig.rgb = lambda: corner
    assert not rig.aim_pointer((40, 40))
    frames = iter((corner, moved))
    rig.rgb = lambda: next(frames)
    assert rig.aim_pointer((40, 40))
    frames = iter((corner, static, moved))
    assert rig.aim_pointer((40, 40))
    frames = iter((corner,) + (static,) * 5)
    assert not rig.aim_pointer((40, 40))
    print("OK: %d reading commands, FreeDOS CONFIG.SYS, result paths and cleanup, Windows startup, "
          "Notepad dialog, "
          "menus, FAT16 and tree comparisons, package, pointer and wheel checks" % runs)
    return 0


def run_reading(a):
    if a.selfcheck:
        return selfcheck()
    if a.batch_scan:
        directory = hostrun.fresh_run_dir(a.run, input_paths(a))
        summary = {"checks": {}, "cases": {}}
        for case in SCAN_CASES:
            print("Scan case:", case, flush=True)
            run = Inst(a, case)
            run.go()
            summary["cases"][case] = case + "/result.json"
            summary["checks"].update({case + ": " + key: value
                                      for key, value in run.res["checks"].items()})
        with open(os.path.join(directory, "result.json"), "w") as f:
            json.dump(summary, f, indent=1)
        return report_checks(summary["checks"])
    return Inst(a).go()


def main():
    return run_reading(parse_args(sys.argv[1:]))


if __name__ == "__main__":
    sys.exit(main())
