#!/usr/bin/env python3
"""hostrun.py - one reading of RDCUDOS.SYS's first to fourth milestone in QEMU,
or of the interim xHCI core (record 0002, section 4.6).

Test code, not a driver of this project. It takes an installed DOS guest's
disk image, makes a qcow2 overlay of it in the run's folder (qemu-img beside
the QEMU of --qemu), writes the driver, its image and the guest's start files
into the overlay, starts QEMU on the overlay,
headless, with port E9h (QEMU's debug console) captured to a file, waits for
the guest's prompt, types the checks of the reading at the prompt through
QMP, keeps the text screen and a screendump after each, restarts the guest
with Ctrl+Alt+Del, waits for the prompt again, and stops QEMU by its PID.
Then it reads the guest's own output files back from the overlay and writes
result.json in the run's folder.

Every path is an argument; nothing here names a machine. The base image is
only read; the run's disk is the overlay (irqbase.py's DiskView writes the
files into it). Python 3 with pyfatfs.

    python hostrun.py --base DISK.IMG --system msdos622|fd14|msdos71|msdos80 --mem raw|vcpi|high|novcpi
        --driver OUTDIR --run RUNDIR [--port N] [--qemu EXE] [--cpu MODEL]
        [--part 1|2|3|4|5] [--usb kbd|mouse|tablet] [--no-bind]
        [--hc uhci|ohci|ehci|ich9|uhci+ohci|xhci|nec|xhci+uhci|xhci+ich9] [--chain] [--bios-disk]
        [--no-driver] [--scenario main|twin|fat32|unplug|format|format32] [--slots N] [--fc8m]
        [--floppy IMG]
        [--hub] [--ctmouse FILE] [--late] [--winusb DIR]
        [--unplug-after S] [--uas-bps N] [--uas-bps-write N]

--mem: raw     the XMS driver alone (HIMEM.SYS, HIMEMX.EXE), DEVICE=
       vcpi    the XMS driver and a VCPI server (EMM386, JEMM386), DEVICE=
       high    as vcpi, with DOS=HIGH,UMB and DEVICEHIGH=
       novcpi  as vcpi, with VCPI turned off (EMM386's NOVCPI), DEVICE=
--no-dos-high keeps DOS in conventional memory. It uses DOS=UMB with a
memory manager and omits DOS=HIGH in raw mode, where no directive is needed.
--marks (part 5, main) brackets RDCUDOS.SYS with two test drivers and puts
FILES=40 last in CONFIG.SYS (design record 0002, section 4.49).
--part 2 adds the work sequence's checks of the first milestone: the command
typed while the sequence waits 1 s, read against the log.
--part 3 reads the second milestone (design record 0002, section 4.3): QEMU's
piix3-usb-uhci with one device (--usb kbd, mouse or tablet), the controller
and the device found in the log and on the screen, then DOS as in part 1.
With --bind (the default) a USB keyboard is bound to a second display, so
that QMP's keys go to the PS/2 keyboard; --no-bind leaves QEMU's routing,
which sends them to the USB keyboard: the reading of what DOS sees then, at
the prompt, after the driver has taken the controller.
--part 4 reads the third milestone (design record 0002, section 4.4): the
controllers of --hc (uhci: piix3-usb-uhci; ohci: pci-ohci; ehci: usb-ehci
alone; ich9: ICH9's EHCI with its three UHCI companions; uhci+ohci: one of
each), each with a keyboard on a root port, a usb-hub with a mouse behind it,
and a usb-storage stick (enumeration only; the stick a blank image, so that
DOS gives the disk the BIOS made of it no drive letter). On usb-ehci alone,
which QEMU gives no full-speed port, the hub is left out (QEMU refuses it) and
the mouse is on a root port. --chain puts a second hub behind the first, the
mouse behind both. At the prompt, beside DOS's checks, the mouse is unplugged
and plugged again behind its hub and the keyboard at its root port, through
QMP. --bios-disk gives the stick a FAT partition holding a file, and types
DIR on the drive DOS made of the BIOS's disk, after the driver's take-over
(--no-driver: the same without RDCUDOS.SYS, for the comparison).
The interim xHCI core (record 0002, section 4.6) is read by part 4 with --hc
xhci (qemu-xhci), nec (nec-usb-xhci), xhci+uhci (qemu-xhci beside a
piix3-usb-uhci, the keyboard on the UHCI), or xhci+ich9 (qemu-xhci beside
ICH9's EHCI and its three UHCI companions, with all devices on the xHCI).
Each xHCI has 6 USB 2.0 and 4 USB 3.0 ports, which QEMU numbers 1 to 4 for
USB 3.0 and 5 to 10 for USB 2.0. A device on QEMU port n takes root port n
when it is a SuperSpeed device and n is at most 4, else root port 4+n. The
xHCI keyboard is on QEMU port 2 (root port 6, high speed), the hub on 3
(root port 7) with the mouse behind it (7.1), a stick on QEMU port 1 at
SuperSpeed (root port 1) and a second stick on QEMU port 5 at high speed
(root port 9). Both sticks are blank for enumeration unless --bios-disk
formats the first.

--part 5 reads the fourth milestone (design record 0002, section 4.5): USB
sticks (QEMU's usb-storage on images made here, with an MBR and one FAT16 or
FAT32 partition, files of 1 KB, 64 KB and 8 MB on them and on C:) on the
controllers of --hc, by --scenario: main, a stick at boot that SeaBIOS
numbers and DOS gives D:, and a stick plugged in after loading (behind a hub
where the controller takes one), the copies to and from both compared by
FC /B (the 8 MB pair only with --fc8m), CHKDSK, a warm restart with both in;
twin, two sticks at boot with the same first sector; fat32, a FAT32 stick
plugged in after loading; unplug, a stick unplugged during a read and during a
write, DOS's critical error answered F, plugged again; format, FORMAT of a
plugged stick; format32, FORMAT of a FAT32 stick of 64 MB, its boot sector
read on the host afterwards. --system msdos71 is MS-DOS 7.1 on an installed
Windows 98 SE's disk, its MSDOS.SYS set to stop at the prompt (BootGUI=0);
msdos80 is MS-DOS 8.0 started from --floppy (Windows ME's start disk, copied,
its CONFIG.SYS and AUTOEXEC.BAT written there) with an installed Windows ME's
disk as C:; on both a FAT32 stick is read as FreeDOS reads it, with CHKDSK.
Every file written to a stick and every file read from it to
C: is compared with its bytes on the host after QEMU has closed the images.
--slots n adds /R:n. --unplug-after S sets a minimum delay before
deleting the device in the unplug scenario. The trace must show that
a target request is still outstanding at deletion. On OHCI, --driver names the test build (out\\dos\\test),
whose setting RdcUsbOhciOutPackets QEMU's OHCI needs for large writes.
With --hc xhci or nec, part 5 puts the stick the BIOS numbers on QEMU port 1
(a USB 3.0 port: SuperSpeed) and the stick plugged in after loading on QEMU
port 5 (a USB 2.0 port: high speed), with no hub.
With --uas-speed, main also needs NASM and RDCUTRDO.EXE beside the
driver or in the parent of the build's test directory. The
rig reads a raw sector on the target, flushes, safely ejects, and rechecks
the binding, files and raw sector after replug. The unplug scenario
still removes the target while a copy is outstanding. Its UAS LUN 0
uses --uas-bps N for reads (65536-1048576 bytes per second, default
131072) and --uas-bps-write N for writes (32768-1048576 bytes per
second, default 32768). The QEMU throttle has no configured burst.

--part 6 reads the USB keyboard (design record 0003): QEMU's usb-kbd on the
controller of --hc (uhci, ohci, ehci, ich9, xhci, nec), on a root port, or
behind a usb-hub with --hub (not on usb-ehci alone, which does not take
QEMU's full-speed hub: the keyboard is there at high speed on a root port;
on ich9 the keyboard alone stays on the EHCI at high speed), its packets
captured by QEMU (the device's pcap property). The keyboard is not bound to a display, so QEMU sends the keys of
QMP's send-key to it once the guest has set it up, and every command of the
reading is typed on the USB keyboard and checked against the capture and the screen. Read: a line
typed at the prompt, with shifted
characters; COPY CON (DOS inside a function: the INT 16h hook); EDIT (a
program reading the keyboard BIOS); a key held 2 s, its repeats counted;
Caps Lock, Num Lock and Scroll Lock, the output reports read from the packet
capture after QEMU has closed it; Ctrl+Break at PAUSE; the keyboard
unplugged (a line then typed reaches DOS through the PS/2 keyboard, which is
left working) and plugged again; Ctrl+Alt+Del from the USB keyboard and a
line typed after the restart.

--part 7 reads the USB mouse (design record 0003, section 6): QEMU's usb-kbd
and usb-mouse (--usb tablet: usb-tablet) on the controller of --hc, the
keyboard on the first port and the pointer on the second, QEMU's trace of the
keyboard controller's ports kept, and the keyboard's packets captured. MREAD.COM, assembled from m33read.asm
beside this file with NASM (--nasm, else the environment variable NASM), reads
INT 33h in the guest; every command is typed on the USB keyboard. Without
--ctmouse the driver's own INT 33h provider answers; with --ctmouse FILE that
file (CuteMouse, a third-party program, not this repository's) is copied into
the guest and loaded first, so that the BIOS's pointing device is enabled and
the motion goes as PS/2 packets through the keyboard controller. Read: the
reset's answer; the position and the motion counters before and after motion
right and down, then left and up, sent through QMP; the left and the right
button held; a notch of the wheel (its cursor keys in the trace); for a tablet
with the provider, the position against the tablet's own, scaled to the
provider's limits, the tablet's corners, and the corners again with limits
set by MREAD L; the pointer
unplugged and plugged again and moved; the image's count of pointer events
and the shell's mouse flags. --late plugs the pointer in only after the
guest's prompt: SeaBIOS, which finds a USB mouse at boot, serves its pointing
device calls from its own USB driver from then on and throws away what comes
from the keyboard controller's auxiliary port, so a DOS mouse driver gets the
packets only when SeaBIOS found no USB mouse. --winusb DIR loads WINUSB 1.2's
own WINUSB.SYS with its WINUCORE.BIN from DIR in place of this repository's
driver, for the comparison: the motion, the left button and the wheel notch
only, read from MREAD's lines and the keyboard controller's trace, since
WINUSB writes no log to port E9h.
"""

import argparse
from contextlib import contextmanager
import json
from itertools import islice
import tempfile
import os
import rdcukit
import re
import shutil
import socket
import struct
import subprocess
import sys
import time
import warnings

from fncall import USBTREE_NODE_BYTES, complete_invocations, exact_dump, fncall_blocks, nodes_of

warnings.filterwarnings("ignore")
from pyfatfs.PyFatFS import PyFatFS  # noqa: E402

SYSTEMS = {
    "msdos622": dict(config="CONFIG.SYS", autoexec="AUTOEXEC.BAT",
                     xms="DEVICE=C:\\DOS\\HIMEM.SYS", emm="DEVICE=C:\\DOS\\EMM386.EXE NOEMS",
                     novcpi="DEVICE=C:\\DOS\\EMM386.EXE NOEMS NOVCPI",
                     shell="SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", path="C:\\DOS"),
    "fd14": dict(config="FDCONFIG.SYS", autoexec="FDAUTO.BAT",
                 xms="DEVICE=C:\\FREEDOS\\BIN\\HIMEMX.EXE", emm="DEVICE=C:\\FREEDOS\\BIN\\JEMM386.EXE NOEMS",
                 novcpi="DEVICE=C:\\FREEDOS\\BIN\\JEMM386.EXE NOEMS NOVCPI",
                 shell="SHELL=C:\\FREEDOS\\BIN\\COMMAND.COM C:\\FREEDOS\\BIN /E:1024 /P=C:\\FDAUTO.BAT",
                 path="C:\\FREEDOS\\BIN"),
    # MS-DOS 7.1 of an installed Windows 98 SE: its MSDOS.SYS set to start no Windows
    # (BootGUI=0, Logo=0), so that the prompt is MS-DOS mode's
    "msdos71": dict(config="CONFIG.SYS", autoexec="AUTOEXEC.BAT",
                    xms="DEVICE=C:\\WINDOWS\\HIMEM.SYS", emm="DEVICE=C:\\WINDOWS\\EMM386.EXE NOEMS",
                    novcpi="DEVICE=C:\\WINDOWS\\EMM386.EXE NOEMS NOVCPI",
                    shell="SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", path="C:\\WINDOWS;C:\\WINDOWS\\COMMAND",
                    msdos_sys=True),
    # MS-DOS 8.0, which starts only from a floppy (--floppy: Windows ME's start disk, copied),
    # its CONFIG.SYS and AUTOEXEC.BAT written there; C: is an installed Windows ME's disk
    "msdos80": dict(config="CONFIG.SYS", autoexec="AUTOEXEC.BAT",
                    xms="DEVICE=C:\\WINDOWS\\HIMEM.SYS", emm="DEVICE=C:\\WINDOWS\\EMM386.EXE NOEMS",
                    novcpi="DEVICE=C:\\WINDOWS\\EMM386.EXE NOEMS NOVCPI",
                    shell="SHELL=A:\\COMMAND.COM A:\\ /E:1024 /P", path="A:\\;C:\\WINDOWS;C:\\WINDOWS\\COMMAND",
                    floppy=True),
}

# DOSes that mount FAT32 themselves (version 7.10 or later)
FAT32_DOS = ("fd14", "msdos71", "msdos80")


def msdos_sys_prompt(text):
    """an MSDOS.SYS of Windows 9x set to stop at MS-DOS's prompt: BootGUI=0 and Logo=0
    in [Options], every other line kept"""
    out, opts, seen = [], False, set()
    for ln in text.split("\r\n"):
        k = ln.split("=")[0].strip().lower()
        if ln.strip().startswith("["):
            if opts:
                out += [x for x in ("BootGUI=0", "Logo=0") if x.split("=")[0].lower() not in seen]
                seen.update(("bootgui", "logo"))
            opts = ln.strip().lower() == "[options]"
        elif opts and k in ("bootgui", "logo"):
            seen.add(k)
            out.append("BootGUI=0" if k == "bootgui" else "Logo=0")
            continue
        elif opts and ln.startswith(";") and not seen >= {"bootgui", "logo"}:
            # the padding comments end [Options]: the two settings before them
            out += [x for x in ("BootGUI=0", "Logo=0") if x.split("=")[0].lower() not in seen]
            seen.update(("bootgui", "logo"))
        out.append(ln)
    return "\r\n".join(out)


def put_floppy(img, files):
    """files (name: bytes) into the root of a FAT12 floppy image, an entry of the
    same name in any case removed first"""
    fs = PyFatFS(img, offset=0)
    try:
        have = {n.upper(): n for n in fs.listdir("/")}
        for guest, data in files.items():
            name = guest.strip("/")
            if name.upper() in have:
                fs.remove("/" + have[name.upper()])
            with fs.openbin("/" + name, "w") as f:
                f.write(data)
    finally:
        fs.close()

MARK = "RDCU-READY"


BANNER1 = "first milestone"
BANNER2 = "second milestone"
BANNER3 = "third milestone"
BANNER4 = "RDC USB Driver for DOS "
MARK_DRIVERS = ("MARK1", "MARK2")
# the HID core's line for an interface it took: "device N: KIND" up to rdc-usb-class-drivers
# a049a7f, "hid VVVV:PPPP interface N: KIND" since its HID core went onto the class-driver
# contract (its record 0016, step 7b; the class pin 1372957)
HIDDEV = r"(?:device \d+|hid [0-9a-f]{4}:[0-9a-f]{4} interface \d+): "
# DOS's critical error prompt: MS-DOS "Abort, Retry, Fail?", FreeDOS "(A)bort, (I)gnore, (R)etry, (F)ail?"
CRITICAL = r"abort, retry|\(?f\)?ail\?"


# DRAFT wording for the maintainers.
KEYBOARD_CHECK_NOT_RUN = (
    "keyboard check not run: the image no longer logs key events; read a typed key from the screen"
)
FIRST_KEY_NOTICE = "dos: hid: a key event arrived from a keyboard"
LOCK_NOTICE = "dos: hid: lock state given to the core"


def keyboard_check_not_run(result, label, reason=KEYBOARD_CHECK_NOT_RUN):
    result["checks"][label] = False
    result.setdefault("failed_to_run", {})[label] = reason


def print_failed_to_run(result):
    for label, reason in result.get("failed_to_run", {}).items():
        print("FAILED TO RUN: " + label + " - " + reason)


def config_sys(sysname, mem, driver=True, *, no_dos_high=False, marks=False):
    s = SYSTEMS[sysname]
    lines = [s["xms"]]
    if mem in ("vcpi", "high", "novcpi"):
        lines += [s["novcpi" if mem == "novcpi" else "emm"], "DOS=UMB" if no_dos_high else "DOS=HIGH,UMB"]
    elif not no_dos_high:
        lines += ["DOS=HIGH"]
    lines += ["FILES=30", "BUFFERS=20", "LASTDRIVE=Z", s["shell"]]
    if driver:
        device = ("DEVICEHIGH=" if mem == "high" else "DEVICE=") + "C:\\RDCU\\"
        if marks:
            lines.append(device + MARK_DRIVERS[0] + ".SYS")
        lines.append(device + "RDCUDOS.SYS")
        if marks:
            lines += [device + MARK_DRIVERS[1] + ".SYS", "FILES=40"]
    return "\r\n".join(lines) + "\r\n"


def marker_files(nasm, directory):
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "marksys.asm")
    files = {}
    for name in MARK_DRIVERS:
        filename = name + ".SYS"
        output = os.path.join(directory, filename)
        subprocess.check_call([nasm, "-f", "bin", "-DMARK_NAME=" + name, "-o", output, source])
        with open(output, "rb") as f:
            files["/RDCU/" + filename] = f.read()
    return files


def check_marker_order(checks, e9, prompt):
    lines = e9.splitlines()
    first, last = MARK_DRIVERS
    checks["E9: MARK1, RDCUDOS banner, MARK2 in order"] = (
        first in lines and last in lines and
        any(BANNER4 in line for line in lines[lines.index(first) + 1:lines.index(last)])
    )
    checks["DOS prompt reached after MARK2"] = prompt and last in lines


def check_bios_sector_buffer(checks, observed, e9):
    label = "BIOS sector buffer conv at"
    lines = [line for line in e9.splitlines() if "BIOS sector buffer" in line]
    observed["BIOS sector buffer"] = lines
    if any(label in line for line in lines):
        checks[label] = True
    elif any("own (low load)" in line for line in lines):
        return
    elif re.search(r"\bBIOS disk [0-9a-f]{2}h:", e9):
        checks[label] = False
    else:
        lines.append("No BIOS disk was reported in the log.")


def autoexec(sysname):
    s = SYSTEMS[sysname]
    lines = ["@ECHO OFF", "PROMPT $P$G", "PATH " + s["path"], "SET TEMP=C:\\RDCU",
             "ECHO boot>> C:\\RDCU\\BOOTS.TXT", "MEM /C >> C:\\RDCU\\MEMC.TXT",
             "ECHO " + MARK]
    return "\r\n".join(lines) + "\r\n"


# -- the disk image -----------------------------------------------------------

def part_offset(img):
    with open(img, "rb") as f:
        mbr = f.read(512)
    return struct.unpack("<I", mbr[446 + 8:446 + 12])[0] * 512


QEMU_IMG = "qemu-img"


def disk_fmt(img):
    return "qcow2" if img.endswith(".qcow2") else "raw"


def same_file(a, b):
    """a and b name one file: by their resolved paths, or (both existing) by device and
    inode, which a hard link or a symbolic link shares"""
    if os.path.normcase(os.path.realpath(a)) == os.path.normcase(os.path.realpath(b)):
        return True
    try:
        sa, sb = os.stat(a), os.stat(b)
    except OSError:
        return False
    return (sa.st_dev, sa.st_ino) == (sb.st_dev, sb.st_ino) and sa.st_ino != 0


def fresh_run_dir(path, inputs):
    """the run's folder, made here and empty: it must not exist yet, or be an empty folder;
    no input (a base image, a floppy, a CD, the driver's folder) may be it or lie inside
    it, so that nothing the run writes there can be one of them"""
    p = os.path.abspath(path)
    if os.path.lexists(p) and (not os.path.isdir(p) or os.path.islink(p) or os.listdir(p)):
        raise SystemExit("%s: the run folder %s must be new or empty" % (os.path.basename(sys.argv[0]), p))
    os.makedirs(p, exist_ok=True)
    rp = os.path.normcase(os.path.realpath(p))
    for i in inputs:
        if not i:
            continue
        ri = os.path.normcase(os.path.realpath(i))
        if ri == rp or ri.startswith(rp + os.sep) or same_file(i, p):
            raise SystemExit("%s: the input %s lies in the run folder" % (os.path.basename(sys.argv[0]), i))
    return p


def new_output(path, inputs):
    """path checked to be a new file that is none of the inputs (by path or by device and
    inode); the caller then creates it exclusively"""
    for i in inputs:
        if i and same_file(i, path):
            raise SystemExit("%s: the output %s is the input %s" % (os.path.basename(sys.argv[0]), path, i))
    if os.path.lexists(path):
        raise SystemExit("%s: the output %s exists already" % (os.path.basename(sys.argv[0]), path))


def copy_new(src, dst):
    """src copied to dst, which is created exclusively (it must not exist) and must not be
    src under another name"""
    new_output(dst, [src])
    with open(src, "rb") as f, open(dst, "xb") as g:
        shutil.copyfileobj(f, g)


def make_disk(base, img, qemu):
    """the run's disk: a qcow2 overlay of the base image (only read) where img
    ends in .qcow2, else a copy; qemu-img is taken from beside qemu. The disk is a new
    file and not the base under another name"""
    global QEMU_IMG
    if disk_fmt(img) == "raw":
        copy_new(base, img)
        return
    q = shutil.which(qemu) or qemu
    QEMU_IMG = os.path.join(os.path.dirname(os.path.abspath(q)), "qemu-img")
    new_output(img, [base])
    open(img, "xb").close()             # claimed exclusively; qemu-img writes the overlay into it
    subprocess.check_call([QEMU_IMG, "create", "-q", "-f", "qcow2", "-b", os.path.abspath(base), "-F", "raw", img])


def _overlay_fs(img, read_only):
    import irqbase                      # its DiskView: the base under the overlay, as pyfatfs's file
    info = json.loads(subprocess.check_output([QEMU_IMG, "info", "--output=json", img]))
    view = irqbase.DiskView(info["full-backing-filename"], img, QEMU_IMG)
    return view, irqbase.fat_on(view, read_only)


def writable(fs, guest):
    """a file kept read-only by its attribute (Windows 9x's MSDOS.SYS) made writable: the
    bit cleared in its directory entry; its hidden and system bits are kept"""
    if not fs.exists(guest):
        return
    e = fs._get_dir_entry(guest)
    if e.attr & 0x01:
        e.attr &= ~0x01
        fs.fs.update_directory_entry(e.get_parent_dir())


def put_files(img, files, *, overlay_dirs=(), remove=()):
    if disk_fmt(img) == "qcow2":
        view, fs = _overlay_fs(img, False)
        try:
            for directory in ("/RDCU", *overlay_dirs):
                if not fs.exists(directory):
                    fs.makedir(directory)
            for guest in remove:
                if fs.exists(guest):
                    fs.remove(guest)
            for guest, data in files.items():
                writable(fs, guest)
                with fs.openbin(guest, "w") as f:
                    f.write(data)
        finally:
            fs.close()
        view.commit(os.path.dirname(os.path.abspath(img)))
        return
    fs = PyFatFS(img, offset=part_offset(img))
    try:
        if not fs.exists("/RDCU"):
            fs.makedir("/RDCU")
        for guest in remove:
            if fs.exists(guest):
                fs.remove(guest)
        for guest, data in files.items():
            with fs.openbin(guest, "w") as f:
                f.write(data)
    finally:
        fs.close()


def get_file(img, guest):
    if disk_fmt(img) == "qcow2":
        view, fs = _overlay_fs(img, True)
        try:
            if not fs.exists(guest):
                return None
            with fs.openbin(guest, "r") as f:
                return f.read()
        finally:
            fs.close()
    fs = PyFatFS(img, offset=part_offset(img), read_only=True)
    try:
        if not fs.exists(guest):
            return None
        with fs.openbin(guest, "r") as f:
            return f.read()
    finally:
        fs.close()


def make_stick(path, mb, with_fs):
    """A disk image for usb-storage: blank, or an MBR with one FAT16 partition
    holding RDCUSTCK.TXT, from sector 63 to the end of the last whole cylinder
    of 255 heads and 63 sectors, the geometry a BIOS gives a disk it reads by
    LBA."""
    size = mb * 1024 * 1024
    if not with_fs:
        with open(path, "wb") as f:
            f.truncate(size)
        return
    from pyfatfs.PyFat import PyFat
    cyls = size // 512 // (255 * 63)
    part_sectors = cyls * 255 * 63 - 63
    fd, tmp = tempfile.mkstemp(suffix=".img")
    os.close(fd)
    with open(tmp, "wb") as f:
        f.truncate(part_sectors * 512)
    pf = PyFat()
    pf.mkfs(tmp, PyFat.FAT_TYPE_FAT16, size=part_sectors * 512, label="RDCUSTICK")
    pf.close()
    with open(tmp, "rb") as f:
        part = bytearray(f.read())
    os.remove(tmp)
    struct.pack_into("<HHI", part, 0x18, 63, 255, 63)  # the geometry, and the partition's start
    part[0x24] = 0x81                                   # the BIOS drive it is expected at
    mbr = bytearray(512)
    last = cyls - 1
    entry = struct.pack("<B3sB3sII", 0x00, bytes([1, 1, 0]), 0x04 if part_sectors < 65536 else 0x06,
                        bytes([254, 63 | ((last >> 2) & 0xC0), last & 0xFF]), 63, part_sectors)
    mbr[446:446 + 16] = entry
    mbr[510] = 0x55
    mbr[511] = 0xAA
    with open(path, "wb") as f:
        f.write(mbr)
        f.write(bytes(62 * 512))
        f.write(part)
    fs = PyFatFS(path, offset=63 * 512)
    try:
        with fs.openbin("/RDCUSTCK.TXT", "w") as f:
            f.write(b"RDCU stick: read through the BIOS's USB disk\r\n")
    finally:
        fs.close()


def gen_data(n, seed):
    """n bytes of a xorshift32 stream, the same for the same seed"""
    x = seed or 1
    out = bytearray(n)
    for i in range(0, n, 4):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        out[i:i + 4] = struct.pack("<I", x)
    return bytes(out[:n])


SIZES = (("1K", 1024, 11), ("64K", 65536, 12), ("8M", 8 * 1024 * 1024, 13))
# LBA 1 lies between the MBR and the first partition. Only the target has this pattern.
UAS_RAW_LBA = 1
UAS_RAW_SECTOR = gen_data(512, 51)
UAS_RAW_FILES = ("RAWPLUG.TXT", "RAWBACK.TXT")
UAS_TREE_FILES = ("TREEPLUG.TXT", "TREEBACK.TXT")
UAS_LUN_MARKERS = (("PLUG.TXT", b"RDCU stick plug\r\n"), ("LUN1.TXT", b"RDCU stick LUN 1\r\n"))



def make_vol(path, mb, fat32, files, label):
    """A stick's image: an MBR with one FAT16 or FAT32 partition from sector 63
    to the end of the last whole cylinder of 255 heads and 63 sectors, holding
    files (name: bytes). No disk signature, so that two such images can have the
    same first sector."""
    from pyfatfs.PyFat import PyFat
    size = mb * 1024 * 1024
    cyls = size // 512 // (255 * 63)
    part_sectors = cyls * 255 * 63 - 63
    with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(path))) as work:
        tmp = os.path.join(work, "part.img")
        with open(tmp, "wb") as f:
            f.truncate(part_sectors * 512)
        pf = PyFat()
        pf.mkfs(tmp, PyFat.FAT_TYPE_FAT32 if fat32 else PyFat.FAT_TYPE_FAT16, size=part_sectors * 512, label=label)
        pf.close()
        with open(tmp, "rb") as f:
            part = bytearray(f.read())
    struct.pack_into("<HHI", part, 0x18, 63, 255, 63)
    ptype = 0x0C if fat32 else (0x04 if part_sectors < 65536 else 0x06)
    mbr = bytearray(512)
    last = cyls - 1
    entry = struct.pack("<B3sB3sII", 0x00, bytes([1, 1, 0]), ptype,
                        bytes([254, 63 | ((last >> 2) & 0xC0), last & 0xFF]), 63, part_sectors)
    mbr[446:446 + 16] = entry
    mbr[510] = 0x55
    mbr[511] = 0xAA
    with open(path, "wb") as f:
        f.write(mbr)
        f.write(bytes(62 * 512))
        f.write(part)
    put_vol(path, files)


def put_vol(path, files, remove=()):
    fs = PyFatFS(path, offset=63 * 512)
    try:
        for n in remove:
            if fs.exists("/" + n):
                fs.remove("/" + n)
        for n, data in files.items():
            with fs.openbin("/" + n, "w") as f:
                f.write(data)
    finally:
        fs.close()


def get_vol(path, name):
    fs = PyFatFS(path, offset=63 * 512, read_only=True)
    try:
        if not fs.exists("/" + name):
            return None
        with fs.openbin("/" + name, "r") as f:
            return f.read()
    finally:
        fs.close()


# -- QMP ----------------------------------------------------------------------

class Qmp:
    def __init__(self, port, timeout=30, reply=5):
        self.reset_at = None
        self.reset_times = []
        t0 = time.time()
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), timeout=5)
                break
            except OSError:
                if time.time() - t0 > timeout:
                    raise
                time.sleep(0.2)
        self.s.settimeout(reply)
        self.f = self.s.makefile("rwb")
        self._read()
        self.cmd("qmp_capabilities")

    def _read(self):
        while True:
            ln = self.f.readline()
            if not ln:
                raise EOFError("QMP closed")
            m = json.loads(ln.decode("utf-8"))
            if "event" in m:
                events = getattr(self, "events", None)
                if events is not None:
                    events.append(m)
                if m["event"] == "RESET":
                    stamp = m["timestamp"]
                    self.reset_at = stamp["seconds"] * 1000000 + stamp["microseconds"]
                    self.reset_times.append(self.reset_at)
                continue
            return m

    def cmd(self, name, /, **args):
        self.f.write((json.dumps({"execute": name, "arguments": args}) + "\r\n").encode("ascii"))
        self.f.flush()
        r = self._read()
        if "error" in r:
            raise RuntimeError("QMP %s: %s" % (name, r["error"]))
        return r.get("return")

    def keys(self, *qcodes, hold_ms=None):
        args = {"keys": [{"type": "qcode", "data": k} for k in qcodes]}
        if hold_ms is not None:
            args["hold-time"] = hold_ms
        self.cmd("send-key", **args)

    def close(self):
        try:
            self.s.close()
        except OSError:
            pass


def free_qmp_port(port):
    """PORT when nothing holds it on the loopback, else a port the system gives as free"""
    # A previous job can still own its queue port after a lost SSH session.
    with socket.socket() as listener:
        if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        try:
            listener.bind(("127.0.0.1", port))
        except OSError:
            listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


QCODE = {" ": ["spc"], "\\": ["backslash"], ":": ["shift", "semicolon"], ".": ["dot"],
         "/": ["slash"], "-": ["minus"], ">": ["shift", "dot"], "\n": ["ret"],
         "=": ["equal"], "+": ["shift", "equal"], ",": ["comma"]}


def usbmon_records(path):
    """QEMU writes classic pcap with Linux usbmon's 64-byte headers (link type 220)."""
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 24 or data[:4] != b"\xd4\xc3\xb2\xa1" or struct.unpack_from("<I", data, 20)[0] != 220:
        raise ValueError("expected a QEMU USB packet capture")
    offset = 24
    while offset < len(data):
        if offset + 16 > len(data):
            raise ValueError("incomplete packet header")
        seconds, usecs, incl, orig = struct.unpack_from("<IIII", data, offset)
        offset += 16
        if not 64 <= incl <= orig or offset + incl > len(data):
            raise ValueError("incomplete USB packet")
        yield seconds * 1000000 + usecs, data[offset:offset + incl]
        offset += incl


def led_reports(path, *, stamped=False):
    """Each successfully completed one-byte SET_REPORT (output, ID 0); stamped: with its time."""
    pending = {}
    reports = []
    try:
        for stamp, rec in usbmon_records(path):
            if rec[9] != 2 or rec[10] & 0x7F:
                continue
            urb = rec[:8]
            # A later transfer may reuse this ID, even after a failed request.
            value = pending.pop(urb, None)
            if rec[8] == ord("S") and len(rec) == 65 and rec[40:48] == b"\x21\x09\x00\x02\x00\x00\x01\x00":
                pending[urb] = rec[64]
            elif value is not None and rec[8] == ord("C") and rec[28:32] == bytes(4):
                reports.append((stamp, value) if stamped else value)
    except (OSError, ValueError):
        return None
    return reports


def key_reports(path, *, reset_at=None, reset_times=()):
    """Return timestamped (usage, pressed, modifiers) events from usb-kbd's boot reports."""
    events = []
    mods = 0
    held = {}
    resets = iter(reset_times if reset_at is None else (reset_at,))
    reset_at = next(resets, None)
    for stamp, rec in usbmon_records(path):
        if reset_at is not None and stamp >= reset_at:
            # The new boot cannot release keys held by the previous one.
            mods, held = 0, {}
            reset_at = next(resets, None)
            while reset_at is not None and reset_at <= stamp:
                reset_at = next(resets, None)
        # usbmon completion, interrupt transfer, endpoint 1 IN, success.
        if rec[8:11] != b"C\x01\x81" or rec[28:32] != bytes(4):
            continue
        report = rec[64:]
        if not report:
            continue
        if len(report) != 8 or report[1] or any(0 < key <= 3 for key in report[2:]):
            raise ValueError("unusable boot keyboard report")
        new_mods = report[0]
        keys = dict.fromkeys(key for key in report[2:] if key)
        for bit in range(8):
            mask = 1 << bit
            if (mods ^ new_mods) & mask:
                events.append((stamp, (0xE0 + bit, bool(new_mods & mask), new_mods)))
        for key in held:
            if key in keys:
                continue
            # A chord can release its modifier before releasing the other key.
            events.append((stamp, (key, False, held[key])))
        for key in keys:
            if key not in held:
                events.append((stamp, (key, True, new_mods)))
            keys[key] = held.get(key, new_mods)
        mods, held = new_mods, keys
    return events


# HID Usage Tables, Keyboard/Keypad Page (07h). Every checked chord has
# one ordinary key, with left-side modifiers where needed.
KEY_USAGE = {chr(ord("a") + i): 0x04 + i for i in range(26)}
KEY_USAGE.update({key: 0x1E + i for i, key in enumerate("1234567890")})
KEY_USAGE.update(ret=0x28, spc=0x2C, minus=0x2D, equal=0x2E, backslash=0x31,
                 semicolon=0x33, dot=0x37, slash=0x38, pause=0x48, delete=0x4C)
KEY_MODIFIER = {"ctrl": 0, "shift": 1, "alt": 2}
LOCK_KEYS = ("caps_lock", "num_lock", "scroll_lock")
LED_BITS = {"caps_lock": 2, "num_lock": 1, "scroll_lock": 4}


class KeyboardInput:
    def __init__(self, q, *, stop=False):
        self.q = q
        self.stop = stop
        self.keys_expected = []

    def keys(self, *qcodes, hold_ms=None):
        mod = 0
        for name in qcodes[:-1]:
            mod |= 1 << KEY_MODIFIER[name]
        key = KEY_USAGE[qcodes[-1]]
        self.keys_expected.extend(((key, True, mod), (key, False, mod)))
        self.q.keys(*qcodes, hold_ms=hold_ms)

    def matches(self, events, *, reset=False):
        expected = self.keys_expected
        if self.stop:
            # Enter may still be held when the command stops USB polling.
            enter = (KEY_USAGE["ret"], True, 0)
            end = max((i + 1 for i, event in enumerate(events) if event == enter), default=len(events))
            events = events[:end]
            expected = expected[:-1]
        keys = [event for event in events if event[0] < 0xE0]
        if reset and keys and keys[-1][1]:
            expected = expected[:-1]
        if keys != expected:
            return False

        # A stroke consumes each modifier make it uses. A held modifier
        # cannot supply a second stroke, and a tap cannot supply a make later.
        held = unused = 0
        for key, down, mask in events:
            if key >= 0xE0:
                bit = 1 << (key - 0xE0)
                if down:
                    held |= bit
                    unused |= bit
                else:
                    if unused & bit:
                        return False
                    held &= ~bit
            elif down:
                if unused != mask:
                    return False
                unused = 0
        return not unused and (reset or not held)


def expected_led_reports(presses):
    states = [0]  # SeaBIOS leaves the three locks clear at the first attach.
    for key in presses:
        states.append(states[-1] ^ LED_BITS[key])
    return states


def type_text(q, text):
    for ch in text:
        if ch.isalnum():
            q.keys(ch.lower())
        else:
            q.keys(*QCODE[ch])
        time.sleep(0.05)


def png_size(data):
    """a PNG's width and height, from its IHDR chunk"""
    return struct.unpack(">II", data[16:24])


def dos_switches(ap, name, text):
    """DOS switches given on the command line refused where a shell has made a
    host path of them (Git Bash turns /R into R:/ and /IRQ into a folder of its
    own): a DOS switch has no ':/' and is not a bare drive such as R:"""
    for tok in text.split():
        if ":/" in tok or re.match(r"^[A-Za-z]:$", tok.rstrip("/")):
            ap.error("%s %r looks like a host path, not a DOS switch; "
                     "the shell converted it (MSYS_NO_PATHCONV=1 keeps it)" % (name, text))


def found(expect, text):
    """expect: one or more strings separated by '|', any of which may appear"""
    return any(e.lower() in text.lower() for e in expect.split("|"))


# (no prompt ends in "=>": FreeDOS's COPY prints "D:\BIG.BIN =>> NUL")
DOS_PROMPT = re.compile(r"[a-z]:(?:\\[^>]*)?(?<!=)>", re.I)
# a line of the log as /S writes it; the core's own lines begin with "usbnt: "
LOG_LINE = re.compile(r"(?:usbnt|dos|shell): ")


def without_log(screen, command):
    """The rows of a screen of a run with /S, with the log's lines taken off the
    prompt and the typed text. A line of the log goes out at the cursor and ends with
    a new line, so one written at the prompt leaves the rest of the typed command on
    the next row, and one that reaches the last column goes on in the next row, which
    is blank where the line ended there. Log
    lines on rows of their own stay: a command may have printed them (RDCUTRDO /L)."""
    if LOG_LINE.search(command):
        raise ValueError("a run with /S cannot tell the command %r from its log" % command)
    out, held, wrapped = [], None, False
    for row in (r.rstrip() for r in screen):
        if not row:
            wrapped = False
            continue
        full = len(row) >= 80           # as it stands on the screen, before it is joined
        if wrapped or (held is not None and LOG_LINE.match(row)):
            wrapped = full
            if held is None:
                out.append((row, True))
            continue
        if held is not None:
            row, held = held + row, None
        prefix = DOS_PROMPT.match(row)
        log = prefix and LOG_LINE.search(row, prefix.end())
        typed = row[prefix.end():log.start()] if log else ""
        if log and command.startswith(typed):
            wrapped = full
            if typed == command:
                out.append((prefix.group() + typed, False))
            else:
                held = prefix.group() + typed
        else:
            own = LOG_LINE.match(row) is not None
            wrapped = own and full
            out.append((row, own))
    if held is not None:
        out.append((held, False))
    while len(out) > 1 and out[-1][1]:
        out.pop()
    return [row for row, _ in out]


def copied(output):
    """COPY's output says that it copied (the data is the host's to compare): MS-DOS's count at the end, or only FreeDOS's
    lines of two names. FreeDOS writes such a line when a copy begins, so an error
    after it is on a row of its own."""
    rows = [row.strip().lower() for row in output or []]
    return bool(rows) and (re.fullmatch(r"[1-9]\d* file\(s\) copied", rows[-1]) is not None
                           or all(re.fullmatch(r"\S+ =>> \S+", row) for row in rows))


def command_output(screen, before, command, prompt=None, *, end=None, label=None, screen_log=False):
    """The rows between the latest command echo and the returned prompt on a single
    screen; None where the command has not been seen to end. screen_log: the run has
    /S, which writes the driver's log on the screen too"""
    rows = [row.rstrip() for row in screen if row.strip()]
    previous = [row.rstrip() for row in before if row.strip()]
    if screen_log:
        rows, previous = without_log(screen, command), without_log(before, command)
    # Discard the surviving part of the screen from before the command.
    history = previous[:-1] if previous and DOS_PROMPT.fullmatch(previous[-1]) else previous
    kept = next((len(history) - i for i in range(len(history))
                 if rows[:len(history) - i] == history[i:]), 0)
    current = rows[kept:] if rows != previous else []
    stop = len(current)
    if end is not None and current and re.search(end, current[-1]):
        stop -= 1
    echo = next((i for i in range(stop - 1, -1, -1)
                 if (prefix := DOS_PROMPT.match(current[i])) and prefix.end() < len(current[i])), None)
    if echo is None or DOS_PROMPT.sub("", current[echo], count=1) != command:
        if label is not None:
            # DRAFT wording for the maintainers.
            print(label + ": echo not on screen: lengthen the screen or shorten the output")
        return None
    if echo == len(current) - 1:
        return None
    if end is None:
        if not DOS_PROMPT.fullmatch(current[-1]):
            return None
        if prompt is not None and current[-1].lower() != prompt.lower():
            return None
        output = current[echo + 1:-1]
        if any(DOS_PROMPT.fullmatch(row) for row in output):
            return None
    else:
        if not re.search(end, current[-1]):
            return None
        output = current[echo + 1:]
    return output


def command_matches(screen, before, command, expect=(), prompt=None, *,
                    pattern=None, end=None, label=None, screen_log=False):
    """Check the latest command echo and its output on a single screen. A check that
    asks for COPY's own words asks that the copy was made."""
    output = command_output(screen, before, command, prompt, end=end, label=label, screen_log=screen_log)
    if output is None:
        return False
    if command.lower().startswith("copy ") and "copied" in "|".join([*expect, pattern or ""]) \
            and not copied(output):
        return False
    if any(re.match(r"bad command or file ?name", row.strip(), re.I) for row in output):
        return False                    # both systems' words for a program not found
    name, _, message = command.partition(" ")
    if name.lower() == "echo" and message:
        if screen_log:
            # a line of the log can begin right after the text
            output = [message if row.lower().startswith(message.lower()) and LOG_LINE.match(row, len(message))
                      else row for row in output]
        if not any(row.lower() == message.lower() for row in output):
            return False
    return (all(found(token, "\n".join(output)) for token in expect)
            and (pattern is None or any(re.search(pattern, row, re.I) for row in output)))


def smm_rule(cmd, smm="auto"):
    """QEMU without system management mode where the machine has an xHCI with a
    USB keyboard, mouse or tablet from boot: SeaBIOS polls such a device through
    that mode at every timer tick, and QEMU emulating the processor itself can
    stop there, with this driver or with none (docs/testing/test-plan.md,
    "Emulators"; roadmap question 88). smm "on" leaves the machine as it is, for
    a reading of that stop itself; "off" takes the mode out of any machine."""
    devs = [cmd[i + 1] for i, c in enumerate(cmd[:-1]) if c == "-device"]
    xhci = any(d.startswith(("qemu-xhci", "nec-usb-xhci")) for d in devs)
    hid = any(d.startswith(("usb-kbd", "usb-mouse", "usb-tablet")) for d in devs)
    if smm == "off" or (smm == "auto" and xhci and hid):
        i = cmd.index("-machine") + 1
        if "smm=" not in cmd[i]:
            cmd[i] += ",smm=off"
    return cmd


def screen_text(q, path):
    q.cmd("pmemsave", val=0xB8000, size=4000, filename=path)
    for _ in range(50):
        if os.path.exists(path) and os.path.getsize(path) == 4000:
            break
        time.sleep(0.05)
    with open(path, "rb") as f:
        b = f.read()
    rows = []
    for r in range(25):
        rows.append(bytes(b[(r * 80 + c) * 2] for c in range(80)).decode("cp437").rstrip())
    return rows


# -- the reading --------------------------------------------------------------

class KeyboardCapture:
    @contextmanager
    def keyboard_input(self, label, *, until_reset=False):
        expected = KeyboardInput(self.q)
        path = self.keyboard_pcap
        start = time.time_ns() // 1000
        yield expected
        if until_reset:
            # Drain QMP events queued while waiting for the banner. Reset can
            # stop USB polling before the chord's releases reach the guest.
            try:
                self.q.cmd("query-status")
            except (OSError, EOFError):
                pass
            end = self.q.reset_at or start
        else:
            self.wait_key_release(path, start, expected)
            end = time.time_ns() // 1000
        self.keyboard_checks.append((path, label, start, end, expected, until_reset))

    def keyboard_reports(self, path):
        return key_reports(path, reset_at=self.q.reset_at)

    def wait_key_release(self, path, start, expected, timeout=2):
        # The screen can answer on the make, before the next USB poll sees
        # the release. A live read can also end in the middle of a packet.
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                events = self.keyboard_reports(path)
            except (OSError, ValueError):
                pass
            else:
                if expected.matches([event for stamp, event in events if start <= stamp]):
                    return
            time.sleep(0.05)

    def check_keyboard(self, result):
        # QEMU stamps usbmon records with the host's wall clock. Read each file
        # after QEMU closes it for the verdict on each window.
        captures = {}
        for path, label, start, end, expected, until_reset in self.keyboard_checks:
            if path not in captures:
                try:
                    captures[path] = self.keyboard_reports(path)
                except (OSError, ValueError) as exc:
                    captures[path] = str(exc)
            events = captures[path]
            if isinstance(events, str):
                keyboard_check_not_run(result, label, "USB keyboard capture: " + events)
            else:
                window = [event for stamp, event in events if start <= stamp < end]
                result["checks"][label] = expected.matches(window, reset=until_reset)


class Run(KeyboardCapture):
    def __init__(self, a):
        self.a = a
        self.dir = fresh_run_dir(a.run, [a.base, a.floppy, a.driver, a.winusb, a.ctmouse])
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.shots = 0
        self.result = {"system": a.system, "mem": a.mem, "part": a.part, "checks": {}, "screens": {}}
        if a.part == 3:
            self.result["usb"] = a.usb
            self.result["bind"] = a.bind
        if a.part == 4:
            self.result.update(hc=a.hc, chain=a.chain, stick_formatted=a.bios_disk, driver=not a.no_driver,
                               bind=a.bind, cpu=a.cpu)
            self.topo = topology(a)
        if a.part == 5:
            self.result.update(hc=a.hc, scenario=a.scenario, cpu=a.cpu, driver=not a.no_driver)
            self.topo = topology5(a)
        if a.part == 6:
            self.result.update(hc=a.hc, hub=a.hub, cpu=a.cpu)
            self.topo = topology6(a, self.dir)
        if a.part == 7:
            self.result.update(hc=a.hc, usb=a.usb, cpu=a.cpu, ctmouse=bool(a.ctmouse), late=a.late)
            self.topo = topology7(a, self.dir)
            a.trace_kbc = True
        if a.part in (6, 7):
            self.keyboard_pcap = self.topo["pcaps"][0]
            self.keyboard_checks = []
        self.proc = None
        self.q = None
        self.written = set()
        self.read_back = set()

    def log_e9(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def shot(self, label):
        self.shots += 1
        n = "%02d-%s" % (self.shots, label.replace(":", ""))
        txt = screen_text(self.q, os.path.join(self.dir, n + ".vga"))
        with open(os.path.join(self.dir, n + ".txt"), "w", newline="\r\n", encoding="ascii", errors="replace") as f:
            f.write("\n".join(txt) + "\n")
        try:
            self.q.cmd("screendump", filename=os.path.join(self.dir, n + ".png"), format="png")
        except RuntimeError:
            pass
        self.result["screens"][label] = txt
        return txt

    def wait_screen(self, want, timeout, label):
        t0 = time.time()
        while time.time() - t0 < timeout:
            txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            if any(want in r for r in txt):
                return self.shot(label), True
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        return self.shot(label + "-timeout"), False

    def gone_n(self):
        # a device's removal in the log: rdc-usb-core's line at contract 0.38 ("usbnt: device
        # N: removed", design record 0042), or the earlier cores' ": gone, from"
        return len(re.findall(r": gone, from|usbnt: device \d+: removed", self.log_e9()))

    def wait_gone(self, count, timeout, since=None, fig=None):
        # or, where the core logs no removal line (its xHCI part at contract 0.38), the HID
        # figures' count of the kind dropped (fig) in a figure line after the unplug (since)
        t0 = time.time()
        while time.time() - t0 < timeout:
            if self.gone_n() >= count:
                return True
            if fig and re.search(fig, self.log_e9()[since:]):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.05)
        return False

    def wait_e9(self, want, count, timeout):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if self.log_e9().count(want) >= count:
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.05)
        return False

    def command(self, text, expect, label, timeout=30, *, echo=None, keyboard=None):
        poll = os.path.join(self.dir, "poll.vga")
        before = screen_text(self.q, poll)
        echo = text.lower() if echo is None else echo

        def matches(txt, label=None):
            return command_matches(txt, before, echo, expect, label=label)

        type_text(self.q if keyboard is None else keyboard, text + "\n")
        t0 = time.time()
        while time.time() - t0 < timeout:
            txt = screen_text(self.q, poll)
            if matches(txt):
                break
            time.sleep(0.5)
        ok = matches(self.shot(label), label)
        self.result["checks"][label] = ok
        return ok

    def start(self):
        a = self.a
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=%s,if=ide,index=0" % (self.disk, disk_fmt(self.disk)), "-boot", "c",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        if a.part == 3:
            cmd += ["-device", "piix3-usb-uhci,id=uhci"]
            cmd += ["-device", self.usb_device()]
            if a.usb == "kbd" and a.bind:
                cmd[-2:-2] = ["-device", "secondary-vga,id=vga1"]
        if a.part == 5:
            i = cmd.index("file=%s,format=%s,if=ide,index=0" % (self.disk, disk_fmt(self.disk)))
            cmd[i] = "file=%s,format=%s,if=none,id=hd0" % (self.disk, disk_fmt(self.disk))
            cmd[i + 1:i + 1] = ["-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0"]
            if getattr(self, "floppy", None):   # MS-DOS 8.0: started from the floppy, C: after it
                cmd[i + 2] = "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=1"
                cmd += ["-drive", "if=floppy,index=0,format=raw,file=%s" % self.floppy,
                        "-global", "isa-fdc.bootindexA=0"]
            for c in self.topo["controllers"]:
                cmd += ["-device", c]
            for s in self.topo["sticks"]:
                cmd += stick_drive_args(s)
                if len(s.get("scsi", ())) == 2:
                    cmd += ["-drive", "if=none,id=%s,format=raw,file=%s" % (s["scsi"][1]["drive"], s["lun1_img"])]
            for d in self.topo["at_boot"]:
                cmd += ["-device", d]
        cmd += unplug_trace_args(a, self.dir)
        if a.part in (6, 7):
            if a.trace_kbc:
                cmd += ["-trace", "pckbd_kbd_read_data", "-trace", "pckbd_kbd_write_command", "-trace", "pckbd_kbd_write_data",
                        "-D", os.path.join(self.dir, "kbc.trace"), "-msg", "timestamp=on",
                        "-chardev", "file,id=sbios,path=%s" % os.path.join(self.dir, "seabios.log"),
                        "-device", "isa-debugcon,iobase=0x402,chardev=sbios"]
            for c in self.topo["controllers"]:
                cmd += ["-device", c]
            for d in self.topo["devices"]:
                cmd += ["-device", d]
        if a.part == 4:
            # the IDE disk first in SeaBIOS's boot order, so that a stick with a
            # partition table is not tried first; the stick after it
            i = cmd.index("file=%s,format=%s,if=ide,index=0" % (self.disk, disk_fmt(self.disk)))
            cmd[i] = "file=%s,format=%s,if=none,id=hd0" % (self.disk, disk_fmt(self.disk))
            cmd[i + 1:i + 1] = ["-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0"]
            if a.bind:
                cmd += ["-device", "secondary-vga,id=vga1"]
            for c in self.topo["controllers"]:
                cmd += ["-device", c]
            self.stick = os.path.join(self.dir, "stick.img")
            make_stick(self.stick, 32, a.bios_disk)
            cmd += ["-drive", "if=none,id=stick,format=raw,file=%s" % self.stick]
            if "stick2" in self.topo["by_role"]:
                make_stick(os.path.join(self.dir, "stick2.img"), 32, False)
                cmd += ["-drive", "if=none,id=stick2,format=raw,file=%s" % os.path.join(self.dir, "stick2.img")]
            for d in self.topo["devices"]:
                cmd += ["-device", d["qdev"]]
        smm_rule(cmd, a.smm)
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.result["qemu_pid"] = self.proc.pid
        self.result["qemu_cmd"] = cmd
        self.q = Qmp(a.port)

    def usb_device(self):
        a = self.a
        dev = {"kbd": "usb-kbd", "mouse": "usb-mouse", "tablet": "usb-tablet"}[a.usb]
        s = "%s,id=usbdev,bus=uhci.0,port=1" % dev
        if a.usb == "kbd" and a.bind:
            s += ",display=vga1"
        return s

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
            self.result["qemu_exit"] = self.proc.returncode

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        drv = not (a.part >= 4 and a.no_driver)
        if a.part == 5:
            self.make_sticks()
        names = ("WINUSB.SYS", "WINUCORE.BIN") if a.winusb else ("RDCUDOS.SYS", "RDCUCORE.BIN")
        config = config_sys(a.system, a.mem, drv, no_dos_high=a.no_dos_high, marks=a.marks)
        if a.part == 5 and a.slots:
            config = config.replace("RDCUDOS.SYS", "RDCUDOS.SYS /R:%d" % a.slots)
        config = config.replace("RDCUDOS.SYS", names[0])
        files = {"/RDCU/" + names[0]: open(os.path.join(a.winusb or a.driver, names[0]), "rb").read(),
                 "/RDCU/" + names[1]: open(os.path.join(a.winusb or a.driver, names[1]), "rb").read(),
                 "/" + SYSTEMS[a.system]["config"]: config.encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        if a.marks:
            files.update(marker_files(a.nasm or rdcukit.nasm(), self.dir))
        if a.part == 7:
            com = os.path.join(self.dir, "MREAD.COM")
            subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", com,
                                   os.path.join(os.path.dirname(os.path.abspath(__file__)), "m33read.asm")])
            files["/RDCU/MREAD.COM"] = open(com, "rb").read()
            if a.ctmouse:
                files["/RDCU/CTMOUSE.EXE"] = open(a.ctmouse, "rb").read()
        if a.part == 5:
            for tag, n, seed in SIZES:
                files["/RDCU/F%s.BIN" % tag] = gen_data(n, seed)
            if self.uas_main():
                td = os.path.dirname(os.path.abspath(__file__))
                include = os.path.join(td, "..", "..", "src", "include")
                com = os.path.join(self.dir, "FNCALL.COM")
                subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-I" + include + os.sep,
                                       "-o", com, os.path.join(td, "fncall.asm")])
                with open(com, "rb") as f:
                    files["/RDCU/FNCALL.COM"] = f.read()
                driver_dir = os.path.abspath(a.driver)
                tool = os.path.join(driver_dir, "RDCUTRDO.EXE")
                if not os.path.isfile(tool) and os.path.basename(driver_dir).lower() == "test":
                    tool = os.path.join(os.path.dirname(driver_dir), "RDCUTRDO.EXE")
                with open(tool, "rb") as f:
                    files["/RDCU/RDCUTRDO.EXE"] = f.read()
        sysd = SYSTEMS[a.system]
        if a.system == "msdos71":
            files["/RDCU/SD.BAT"] = (b"@ECHO OFF\r\nSCANDISK %1: /CHECKONLY\r\n"
                                     b"IF ERRORLEVEL 1 ECHO SD.EXIT.NONZERO\r\nIF NOT ERRORLEVEL 1 ECHO SD.EXIT.ZERO\r\n")
        if sysd.get("msdos_sys"):
            files["/MSDOS.SYS"] =msdos_sys_prompt(get_file(self.disk, "/MSDOS.SYS").decode("cp437")).encode("cp437")
        if sysd.get("floppy"):
            if not a.floppy:
                raise SystemExit("hostrun.py: --system %s needs --floppy" % a.system)
            self.floppy = os.path.join(self.dir, "floppy.img")
            copy_new(a.floppy, self.floppy)     # a new file, never the floppy given (fresh_run_dir, same_file)
            os.chmod(self.floppy, 0o666)
            put_floppy(self.floppy, {k: files.pop(k) for k in ("/" + sysd["config"], "/" + sysd["autoexec"])})
        put_files(self.disk, files)
        self.result["config"] = config.split("\r\n")
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            if a.part == 5:
                self.after_quit()
            if a.part in (6, 7):
                self.check_keyboard()
            if a.part == 6:
                self.after_quit6()
            self.result["e9"] = self.log_e9().split("\n")
            for n in ("BOOTS.TXT", "MEMC.TXT"):
                b = get_file(self.disk, "/RDCU/" + n)
                self.result[n] = b.decode("cp437").split("\r\n") if b is not None else None
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.result, f, indent=1)

    def body(self):
        a = self.a
        if a.part == 6:
            return self.part6()
        if a.part == 7:
            return self.part7()
        if a.part == 5:
            return self.part5()
        if a.part >= 4:
            return self.part4()
        refuse = a.mem == "novcpi"
        banner = BANNER4      # the driver has one banner, the fourth milestone's since that merge
        txt, ok = self.wait_screen(MARK, 180, "boot1")
        self.result["checks"]["prompt after boot"] = ok
        if not ok:
            return
        e9 = self.log_e9()
        self.result["checks"]["banner"] = banner in e9
        self.result["checks"]["self-test passed"] = "self-test passed" in e9
        self.result["checks"]["XMS view"] = "holds the pattern" in e9 and "does NOT" not in e9
        if refuse:
            self.result["checks"]["refused without VCPI"] = "V86 mode without VCPI" in e9
        if a.part == 2 and not refuse:
            self.part2()
        notsc = "USB not started: no time stamp counter" in e9
        if a.part >= 3 and notsc:
            self.result["checks"]["USB refused without a counter, on the screen"] = (
                any("USB not started" in r for r in txt) and "not installed" in e9)
        elif a.part >= 3 and not refuse:
            self.part3_boot(e9, txt)
            if not a.bind and a.usb == "kbd":
                self.part3_unbound()
                return
        self.command("DIR C:\\RDCU", ["RDCUDOS", "RDCUCORE"], "dir")
        self.command("COPY C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["copied|=>>"], "copy")
        self.command("FC /B C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["no differences"], "fc")
        self.command("MEM", ["memory"], "mem")
        if a.part >= 3 and not refuse and not notsc:
            self.part3_prompt()
        # the warm restart
        self.q.keys("ctrl", "alt", "delete")
        time.sleep(3)
        _, ok = self.wait_screen(MARK, 180, "boot2")
        self.result["checks"]["prompt after the warm restart"] = ok
        banners = self.log_e9().count(banner)
        self.result["checks"]["banner after the warm restart"] = banners >= 2
        if ok:
            self.command("DIR C:\\RDCU", ["BOOTS", "MEMC"], "dir2")
            if a.part >= 3 and not refuse and not notsc:
                e9 = self.log_e9()
                self.result["checks"]["the device found again after the warm restart"] = (
                    e9.count("dos: screen: RDCUDOS: USB device") >= 2)
                time.sleep(3)
                self.command("MEM", ["memory"], "mem2")
                self.result["figures"] = [ln for ln in self.log_e9().split("\n") if "dos: figures" in ln]
            if a.part == 2 and not refuse:
                ok2 = self.wait_e9("core: work: round 1: finished", 2, 60)
                self.result["checks"]["sequence after the warm restart"] = ok2

    def part3_boot(self, e9, txt):
        """The second milestone at loading: the controller, the device, the summary."""
        c = self.result["checks"]
        c["UHCI found"] = "found UHCI at" in e9
        c["UHCI as the BIOS left it, logged"] = " as found: legacy support" in e9
        c["the worker's boot wait ended"] = "figures after the boot wait" in e9
        c["a device enumerated"] = re.search(r"dos: device \d+: [0-9a-f]{4}:[0-9a-f]{4}, USB", e9) is not None
        c["the device's summary on port E9h"] = "dos: screen: RDCUDOS: USB device" in e9
        c["the device's line on the screen"] = any("USB device" in r for r in txt)
        c["no breach of the waits"] = "served inline" not in e9
        c["the work stack's bottom intact"] = "overflow" not in e9
        self.result["usb_lines"] = [ln for ln in e9.split("\n") if ln.startswith("dos:") or
                                    ln.startswith("found ") or ln.startswith("device ") or
                                    ln.startswith("uhci") or ln.startswith("RDCUDOS")]

    def part3_prompt(self):
        """At the prompt: the worker's passes go on from the timer and idle entries
        (its figures every 128 passes, about 13 s), and the device unplugged and
        plugged again by QMP is seen gone and enumerated again."""
        c = self.result["checks"]
        c["the worker's passes go on at the prompt"] = self.wait_e9("figures every 128 passes", 1, 40)
        n = self.log_e9().count("dos: screen: RDCUDOS: USB device")
        self.q.cmd("device_del", id="usbdev")
        c["the device unplugged, seen gone"] = self.wait_e9("gone", 1, 20)
        time.sleep(1)
        opts = dict(p.split("=", 1) for p in self.usb_device().split(",")[1:])
        self.q.cmd("device_add", driver=self.usb_device().split(",")[0], **opts)
        c["the device plugged again, enumerated again"] = self.wait_e9(
            "dos: screen: RDCUDOS: USB device", n + 1, 30)
        self.shot("after-replug")
        self.command("DIR C:\\RDCU", ["RDCUDOS", "RDCUCORE"], "dir-after-replug")

    def part3_unbound(self):
        """QEMU's keys sent to the USB keyboard, which the driver has taken: what DOS
        shows at the prompt, then QEMU stopped (no restart can be typed)."""
        before = self.shot("unbound-before")
        type_text(self.q, "VER\n")
        time.sleep(5)
        after = self.shot("unbound-after")
        self.result["unbound"] = {"screen_changed": before != after,
                                  "ver_seen": any("version" in r.lower() for r in after[-8:])}

    # -- the USB keyboard (design record 0003) ------------------------------

    def check_keyboard(self):
        super().check_keyboard(self.result)

    def keyboard_restart(self):
        b0 = self.log_e9().count(BANNER4)
        with self.keyboard_input("Ctrl+Alt+Del: USB make before reset", until_reset=True) as keyboard:
            keyboard.keys("ctrl", "alt", "delete")
            return self.wait_e9(BANNER4, b0 + 1, 120)

    def typed(self, text, expect, label, usb=True, timeout=30, *, echo=None):
        """Type a command and check the screen."""
        if usb and not self.a.winusb:
            with self.keyboard_input(label + ": every key event from the USB keyboard") as keyboard:
                ok = self.command(text, expect, label, timeout, echo=echo, keyboard=keyboard)
        else:
            ok = self.command(text, expect, label, timeout, echo=echo)
        self.result["checks"][label + ": on the screen"] = ok
        del self.result["checks"][label]
        return ok

    def part6(self):
        a, q = self.a, self.q
        ck = self.result["checks"]
        txt, ok = self.wait_screen(MARK, 240, "boot1")
        ck["prompt after boot"] = ok
        if not ok:
            return
        e9 = self.log_e9()
        ck["banner"] = BANNER4 in e9
        ck["self-test passed"] = "self-test passed" in e9
        ck["the HID core attached the keyboard"] = re.search(HIDDEV + "keyboard", e9) is not None
        ck["no exception"] = "EXCEPTION" not in e9
        self.result["attach_lines"] = [ln for ln in e9.split("\n") if re.search(HIDDEV + "(keyboard|mouse)|dos: hid:", ln)][:20]
        time.sleep(2)
        # a line at the prompt, with shifted characters
        self.typed("ECHO USB:KBD.OK-1", ["USB:KBD.OK-1"], "a line typed at the prompt")
        self.typed("DIR C:\\RDCU\\RDCUDOS.SYS", ["RDCUDOS"], "a path typed at the prompt")
        # COPY CON: DOS inside a function, the keys through the INT 16h hook
        command = "COPY CON C:\\RDCU\\K.TXT"
        before = screen_text(q, os.path.join(self.dir, "poll.vga"))
        with self.keyboard_input("COPY CON: every key event from the USB keyboard") as keyboard:
            type_text(keyboard, command + "\n")
            time.sleep(1.5)
            type_text(keyboard, "LINE1 VIA USB\n")
            time.sleep(1.0)
            keyboard.keys("ctrl", "z")
            time.sleep(0.5)
            keyboard.keys("ret")
            time.sleep(4)
        txt = self.shot("copy-con")
        ck["COPY CON: ended by Ctrl+Z, the prompt back"] = command_matches(
            txt, before, command.lower(), ["^Z"], label="COPY CON")
        # a program that reads the keyboard BIOS
        with self.keyboard_input("EDIT: every key event from the USB keyboard") as keyboard:
            type_text(keyboard, "EDIT C:\\RDCU\\E.TXT\n")
            txt, ok = self.wait_screen("File", 30, "edit-started")
            if ok:
                time.sleep(3)
                type_text(keyboard, "ZQXJ")
                time.sleep(2)
                txt = self.shot("edit-typed")
                ck["EDIT: the letters typed shown"] = any("zqxj" in r.lower() for r in txt)
                keyboard.keys("alt", "f")
                time.sleep(1.5)
                keyboard.keys("x")
                time.sleep(2)
                keyboard.keys("n")                   # not saved
                time.sleep(2)
                keyboard.keys("ret")
                time.sleep(1)
                txt = self.shot("edit-left")
                ck["EDIT: left, the prompt back"] = any(r.rstrip().endswith(">") for r in txt[-6:] if r.strip())
            else:
                ck["EDIT: started"] = False
        # a key held 2 s: the repeats on the prompt's line
        with self.keyboard_input("a key held 2 s: one USB make and release") as keyboard:
            keyboard.keys("r", hold_ms=2000)
            time.sleep(3.5)
        txt = self.shot("held")
        line = [r for r in txt if r.strip()][-1]
        reps = len(line) - len(line.rstrip("r"))
        self.result["held"] = {"hold_ms": 2000, "on_screen": reps}
        ck["a key held 2 s: repeated (10 or more on the screen)"] = reps >= 10
        q.keys("ctrl", "c")
        time.sleep(1.5)
        # the lock keys: the BIOS's state to the keyboard's lights
        lock_presses = self.result["lock_presses"] = []
        for key in LOCK_KEYS:
            q.keys(key)
            lock_presses.append(key)
            time.sleep(2.5)
        label = "Caps Lock on: letters in capitals"
        ok = self.typed("ECHO capsq", ["CAPSQ"], label, echo="ECHO CAPSQ")
        ck[label + ": on the screen"] = ok and "CAPSQ" in self.result["screens"][label]
        for key in LOCK_KEYS:
            q.keys(key)
            lock_presses.append(key)
            time.sleep(2.5)
        self.result["lock_notices"] = self.log_e9().count(LOCK_NOTICE)
        ck["the lock state given to the core 7 times (the first, and six keys)"] = self.result["lock_notices"] == 7
        # Ctrl+Pause at PAUSE: WINUSB's bytes (roadmap question 84), Pause's sequence whatever is
        # held, which does not interrupt; PAUSE goes on at the next key
        type_text(q, "PAUSE\n")
        txt, ok = self.wait_screen("any key", 15, "pause")
        time.sleep(1)
        with self.keyboard_input("Ctrl+Break: USB usage 48h with Ctrl") as keyboard:
            keyboard.keys("ctrl", "pause")
            time.sleep(3)
        txt = self.shot("ctrl-break")
        rows = [r for r in txt if r.strip()]
        at = max([i for i, r in enumerate(rows) if "any key" in r] or [0])     # PAUSE's line and what follows
        waiting = not any("^C" in r or r.rstrip().endswith(">") for r in rows[at:])
        q.keys("ret")
        time.sleep(2)
        txt = self.shot("ctrl-break-then-a-key")
        ck["Ctrl+Pause at PAUSE: no ^C, as WINUSB; the prompt at the next key"] = ok and waiting and \
            any(r.rstrip().endswith(">") for r in txt[-6:] if r.strip())
        # the keyboard unplugged: the PS/2 keyboard is left working; plugged again
        gone0, at_del = self.gone_n(), len(self.log_e9())
        q.cmd("device_del", id="kbd")
        ck["unplug: the device gone in the log"] = self.wait_gone(gone0 + 1, 40, at_del, r"hid: 0 keyboard\(s\)")
        time.sleep(2)
        self.typed("ECHO PS2.STILL", ["PS2.STILL"], "unplugged: a line typed on the other keyboard, the keyboard controller's",
                   usb=None)
        att0 = len(re.findall(HIDDEV + "keyboard", self.log_e9()))
        q.cmd("device_add", **self.topo["replug"])
        t0 = time.time()
        while time.time() - t0 < 30 and len(re.findall(HIDDEV + "keyboard", self.log_e9())) <= att0:
            time.sleep(0.2)
        ck["plugged again: attached by the HID core"] = len(re.findall(HIDDEV + "keyboard", self.log_e9())) > att0
        time.sleep(3)
        self.keyboard_pcap = self.topo["pcaps"][1]
        self.typed("ECHO REPLUG.OK", ["REPLUG.OK"], "plugged again: a line typed")
        # the figures, then Ctrl+Alt+Del from the USB keyboard
        self.wait_e9("hid: ", self.log_e9().count("hid: ") + 1, 1)
        ok = self.keyboard_restart()
        ck["Ctrl+Alt+Del: the driver's banner again"] = ok
        if ok:
            t0 = time.time()
            while time.time() - t0 < 240:
                txt = screen_text(q, os.path.join(self.dir, "poll.vga"))
                if any(MARK in r for r in txt) and self.log_e9().count("the boot wait ended") >= 2:
                    break
                time.sleep(1)
            self.shot("boot2")
            ck["prompt after the restart"] = any(MARK in r for r in txt)
            time.sleep(3)
            self.typed("ECHO BOOT2.OK", ["BOOT2.OK"], "after the restart: a line typed")
        fig = re.findall(r"figures [^:]*: hid: [^\n]*", self.log_e9())
        self.result["hid_figures"] = fig[-6:]
        ring = re.findall(r"ring full (\d+)", self.log_e9())
        ck["the waiting key events never more than the ring"] = bool(ring) and all(x == "0" for x in ring)
        full = re.findall(r"queue full (\d+)", self.log_e9())
        ck["the queue never full"] = bool(full) and all(x == "0" for x in full) and "key queue full" not in self.log_e9()
        ck["no exception at the end"] = "EXCEPTION" not in self.log_e9()

    def after_quit6(self):
        """after QEMU has closed its files: the keyboard's output reports in the
        packet captures, and COPY CON's file"""
        ck = self.result["checks"]
        reps = []
        for n in self.topo["pcaps"]:
            r = led_reports(n)
            self.result.setdefault("led_reports", {})[os.path.basename(n)] = r
            reps += r or []
        self.result["led_reports_all"] = reps
        if "lock_presses" in self.result:
            label = "the lights: each lock state reached the keyboard in the order typed"
            first = self.result["led_reports"][os.path.basename(self.topo["pcaps"][0])]
            if first is None:
                keyboard_check_not_run(self.result, label, "the first USB keyboard capture is missing or unusable")
            else:
                ck[label] = first == expected_led_reports(self.result["lock_presses"])
        ck["the lights: Caps Lock, Num Lock and Scroll Lock each seen set and clear"] = \
            all(any(v & bit for v in reps) and any(not (v & bit) for v in reps) for bit in (1, 2, 4))
        b = get_file(self.disk, "/RDCU/K.TXT")
        self.result["K.TXT"] = b.decode("cp437") if b is not None else None
        ck["COPY CON: the file holds the line typed"] = b is not None and b.rstrip(b"\x1a").upper() == b"LINE1 VIA USB\r\n"

    # -- the USB mouse (design record 0003, section 6) -----------------------

    def kbc_writes(self):
        """the keyboard controller's trace so far: the data bytes written after
        command D2h (keyboard) and after D3h (auxiliary)"""
        d2, d3, pend = [], [], None
        try:
            with open(os.path.join(self.dir, "kbc.trace"), "r", errors="replace") as f:
                for ln in f:
                    m = re.search(r"pckbd_kbd_write_(command|data) (0x[0-9a-fA-F]+)", ln)
                    if not m:
                        continue
                    v = int(m.group(2), 16)
                    if m.group(1) == "command":
                        pend = v if v in (0xD2, 0xD3) else None
                    elif pend is not None:
                        (d2 if pend == 0xD2 else d3).append(v)
                        pend = None
        except OSError:
            pass
        return d2, d3

    def mread(self, label, reset=False, limits=False, press=False):
        """MREAD typed on the USB keyboard; its line read from the screen"""
        cmd = "C:\\RDCU\\MREAD R" if reset else "C:\\RDCU\\MREAD L" if limits else \
            "C:\\RDCU\\MREAD P" if press else "C:\\RDCU\\MREAD"
        self.typed(cmd, ["M33 B="], label)
        txt = self.result["screens"][label]
        out = {}
        for r in txt:
            m = re.search(r"M33 RESET AX=([0-9A-F]{4}) BX=([0-9A-F]{4})", r)
            if m:
                out["reset_ax"], out["reset_bx"] = int(m.group(1), 16), int(m.group(2), 16)
            m = re.search(r"M33 PRESS=([0-9A-F]{4}) RELEASE=([0-9A-F]{4})", r)
            if m:
                out["press"], out["release"] = int(m.group(1), 16), int(m.group(2), 16)
            m = re.search(r"M33 B=([0-9A-F]{4}) X=([0-9A-F]{4}) Y=([0-9A-F]{4}) MX=([0-9A-F]{4}) MY=([0-9A-F]{4})", r)
            if m:
                v = [int(x, 16) for x in m.groups()]
                sg = lambda w: w - 0x10000 if w & 0x8000 else w
                out.update(b=v[0], x=v[1], y=v[2], mx=sg(v[3]), my=sg(v[4]))
        self.result["mread"][label] = out
        type_text(self.q, "CLS\n")
        time.sleep(1.5)
        return out

    def move(self, dx, dy, steps=8):
        if self.a.usb == "tablet":
            self.place(self.abs_x + dx * 400, self.abs_y + dy * 400)
            return
        for _ in range(steps):
            ev = []
            if dx:
                ev.append({"type": "rel", "data": {"axis": "x", "value": dx}})
            if dy:
                ev.append({"type": "rel", "data": {"axis": "y", "value": dy}})
            self.q.cmd("input-send-event", events=ev)
            time.sleep(0.12)
        time.sleep(1.0)

    def place(self, x, y):
        """the tablet put at a position of QEMU's 0 to 32767 on each axis"""
        self.abs_x = max(0, min(32767, x))
        self.abs_y = max(0, min(32767, y))
        self.q.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": self.abs_x}},
                                                {"type": "abs", "data": {"axis": "y", "value": self.abs_y}}])
        time.sleep(1.0)

    def at_tablet(self, r):
        """the provider's position is the tablet's within the limits of the
        reset, 0 to 639 and 0 to 199, to one step (design record 0003, section 6.1)"""
        want = (self.abs_x * 639 / 32767.0, self.abs_y * 199 / 32767.0)
        return "x" in r and abs(r["x"] - want[0]) <= 1 and abs(r["y"] - want[1]) <= 1

    def button(self, name, down):
        self.q.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": name}}])
        time.sleep(1.0)

    def part7(self):
        a, q = self.a, self.q
        ck = self.result["checks"]
        self.result["mread"] = {}
        self.abs_x = self.abs_y = 16000
        ptr = HIDDEV + "(mouse|tablet|pointer|absolute pointer|touch|digitizer)" if a.usb != "mouse" else HIDDEV + "mouse"
        txt, ok = self.wait_screen(MARK, 240, "boot1")
        ck["prompt after boot"] = ok
        if not ok:
            return
        e9 = self.log_e9()
        if a.winusb:
            return self.part7_winusb()
        ck["banner"] = BANNER4 in e9
        ck["the HID core attached the keyboard"] = re.search(HIDDEV + "keyboard", e9) is not None
        ck["the HID core attached the pointer"] = re.search(ptr, e9) is not None
        self.result["attach_lines"] = [ln.strip() for ln in e9.split("\n") if re.search(r"usbnt: device \d+: ", ln)][:12]
        time.sleep(2)
        if a.late:
            # the pointer plugged in only now: SeaBIOS has then no USB mouse of its own, and
            # its pointing device calls go to the keyboard controller's auxiliary port
            q.cmd("device_add", **dict(self.topo["replug"], id="ptr"))
            t0 = time.time()
            while time.time() - t0 < 30 and re.search(ptr, self.log_e9()) is None:
                time.sleep(0.2)
            ck["the HID core attached the pointer"] = re.search(ptr, self.log_e9()) is not None
            time.sleep(2)
        if a.ctmouse:
            self.typed("C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded")
            self.result["ctmouse_screen"] = [r for r in self.result["screens"]["the DOS mouse driver loaded"] if r.strip()][-6:]
            type_text(q, "CLS\n")
            time.sleep(1.5)
        if a.usb == "tablet":
            self.move(0, 0)
        r0 = self.mread("the reset and the first reading", reset=True)
        ck["INT 33h reset: a mouse installed (AX FFFF)"] = r0.get("reset_ax") == 0xFFFF
        self.move(5, 3)
        r1 = self.mread("after motion right and down")
        ck["motion right and down: X and Y greater"] = "x" in r0 and "x" in r1 and r1["x"] > r0["x"] and r1["y"] > r0["y"]
        ck["motion right and down: the counters positive"] = r1.get("mx", 0) > 0 and r1.get("my", 0) > 0
        self.move(-5, -3)
        r2 = self.mread("after motion left and up")
        ck["motion left and up: X and Y smaller"] = "x" in r2 and "x" in r1 and r2["x"] < r1["x"] and r2["y"] < r1["y"]
        ck["motion left and up: the counters negative"] = r2.get("mx", 0) < 0 and r2.get("my", 0) < 0
        if a.usb == "tablet" and not a.ctmouse:
            # the provider's position is the tablet's, scaled to the limits (record 0003, section 6.1)
            ck["the provider: the position is the tablet's within the limits"] = self.at_tablet(r2)
            ck["the provider: the counters are the change of position"] = (
                "x" in r2 and r2.get("mx") == r2["x"] - r1["x"] and r2.get("my") == r2["y"] - r1["y"])
            self.place(0, 0)
            ra = self.mread("the tablet at the top left")
            self.place(32767, 32767)
            rb = self.mread("the tablet at the bottom right")
            ck["the provider: the tablet's corners are the limits' (0,0 and 639,199)"] = (
                (ra.get("x"), ra.get("y")) == (0, 0) and (rb.get("x"), rb.get("y")) == (639, 199))
            # limits a client set (functions 07h and 08h): 100 to 299 and 50 to 149
            self.mread("limits set by the reader", limits=True)
            self.place(16384, 16384)
            rm = self.mread("limits set, the tablet in the middle")
            self.place(0, 0)
            rd = self.mread("limits set, the tablet at the top left")
            self.place(32767, 32767)
            rc = self.mread("limits set, the tablet at the bottom right")
            ck["the provider: within limits a client set, the middle and the corners (200,100; 100,50; 299,149)"] = (
                "x" in rm and abs(rm["x"] - 200) <= 1 and abs(rm["y"] - 100) <= 1
                and (rd.get("x"), rd.get("y")) == (100, 50) and (rc.get("x"), rc.get("y")) == (299, 149))
            self.mread("the reset again", reset=True)
            self.place(16000, 16000)
            self.mread("the tablet back in the middle")
        self.button("left", True)
        r3 = self.mread("the left button held")
        self.button("left", False)
        self.button("right", True)
        r4 = self.mread("the right button held")
        self.button("right", False)
        r5 = self.mread("the buttons let go")
        ck["the left button held: bit 0"] = r3.get("b") == 1
        ck["the right button held: bit 1"] = r4.get("b") == 2
        ck["the buttons let go: none"] = r5.get("b") == 0
        # a click between two INT 33h calls, counted by functions 05h and 06h (design record 0003,
        # section 6.7, the third defect: the press latched in the mailbox and consumed)
        self.mread("the press counts cleared", press=True)
        self.button("left", True)
        time.sleep(0.4)
        self.button("left", False)
        time.sleep(0.6)
        rp = self.mread("a click between two calls", press=True)
        ck["a click between two INT 33h calls: one press and one release (functions 05h and 06h)"] = \
            (rp.get("press"), rp.get("release")) == (1, 1)
        # a notch of the wheel away from the user: as cursor keys (Up) unless a client took the wheel
        d2a, d3a = self.kbc_writes()
        self.button("wheel-up", True)
        self.button("wheel-up", False)
        time.sleep(2)
        q.keys("ctrl", "c")
        time.sleep(1.5)
        type_text(q, "CLS\n")
        time.sleep(1.5)
        d2b, d3b = self.kbc_writes()
        new = d2b[len(d2a):]
        ups = sum(1 for i in range(len(new) - 1) if new[i] == 0xE0 and new[i + 1] == 0x48)
        self.result["wheel"] = {"up_makes_in_the_trace": ups}
        ck["a wheel notch: three Up key strokes through the keyboard controller"] = ups == 3
        # the pointer unplugged and plugged again
        gone0, at_del = self.gone_n(), len(self.log_e9())
        att0 = len(re.findall(ptr, self.log_e9()))
        q.cmd("device_del", id="ptr")
        ck["unplug: the pointer gone in the log"] = self.wait_gone(gone0 + 1, 40, at_del, r"keyboard\(s\), 0 pointer\(s\)")
        time.sleep(2)
        q.cmd("device_add", **self.topo["replug"])
        t0 = time.time()
        while time.time() - t0 < 30 and len(re.findall(ptr, self.log_e9())) <= att0:
            time.sleep(0.2)
        ck["plugged again: attached by the HID core"] = len(re.findall(ptr, self.log_e9())) > att0
        time.sleep(3)
        r6 = self.mread("before motion after the plug")
        self.move(5, 3)
        r7 = self.mread("after motion after the plug")
        ck["plugged again: motion right and down seen"] = "x" in r6 and "x" in r7 and r7["x"] > r6["x"] and r7["y"] > r6["y"]
        # the figures: wait for a line of them after the last motion
        n0 = self.log_e9().count("pointer events")
        self.wait_e9("pointer events", n0 + 1, 40)
        e9 = self.log_e9()
        fig = re.findall(r"pointer events (\d+), absolute (\d+), the shell's mouse flags ([0-9a-f]{4})", e9)
        self.result["pointer_figures"] = fig[-1] if fig else None
        d2, d3 = self.kbc_writes()
        self.result["aux_bytes_in_the_trace"] = len(d3)
        ck["pointer events counted by the image"] = bool(fig) and int(fig[-1][0]) > 0
        if a.ctmouse:
            ck["with a DOS mouse driver: the BIOS's pointing device seen enabled (flag 0800)"] = bool(fig) and int(fig[-1][2], 16) & 0x0800 != 0
            # record 0003, section 6.6: the driver calls the handler of INT 15h C207h itself
            pk = re.findall(r"packets for the pointing device's handler (\d+)", e9)
            self.result["packets_for_the_handler"] = int(pk[-1]) if pk else None
            ck["with a DOS mouse driver: packets to its handler from the driver, no byte through the "
               "keyboard controller (D3h)"] = bool(pk) and int(pk[-1]) > 0 and len(d3) == 0
            ck["with a DOS mouse driver: the provider not reset (flag 1000 clear)"] = bool(fig) and int(fig[-1][2], 16) & 0x1000 == 0
        else:
            ck["the provider: reset by the reader (flag 1000)"] = bool(fig) and int(fig[-1][2], 16) & 0x1000 != 0
            ck["the provider: no byte to the auxiliary port (D3h)"] = len(d3) == 0
        ck["the queue never full"] = "key queue full" not in e9
        ck["no exception"] = "EXCEPTION" not in e9

    def part7_winusb(self):
        """--winusb: the same motion, button and wheel notch with WINUSB 1.2's
        own driver loaded in place of this repository's, for the comparison;
        WINUSB writes no log to port E9h, so only what MREAD prints and the
        keyboard controller's trace are read, and the plug is waited for by
        time"""
        a, q = self.a, self.q
        ck = self.result["checks"]
        time.sleep(2)
        if a.late:
            q.cmd("device_add", **dict(self.topo["replug"], id="ptr"))
            time.sleep(10)
        if a.ctmouse:
            self.typed("C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded")
            self.result["ctmouse_screen"] = [r for r in self.result["screens"]["the DOS mouse driver loaded"] if r.strip()][-6:]
            type_text(q, "CLS\n")
            time.sleep(1.5)
        if a.usb == "tablet":
            self.move(0, 0)
        r0 = self.mread("the reset and the first reading", reset=True)
        ck["INT 33h reset: a mouse installed (AX FFFF)"] = r0.get("reset_ax") == 0xFFFF
        self.move(5, 3)
        r1 = self.mread("after motion right and down")
        ck["motion right and down: X and Y greater"] = "x" in r0 and "x" in r1 and r1["x"] > r0["x"] and r1["y"] > r0["y"]
        ck["motion right and down: the counters positive"] = r1.get("mx", 0) > 0 and r1.get("my", 0) > 0
        self.move(-5, -3)
        r2 = self.mread("after motion left and up")
        ck["motion left and up: X and Y smaller"] = "x" in r2 and "x" in r1 and r2["x"] < r1["x"] and r2["y"] < r1["y"]
        ck["motion left and up: the counters negative"] = r2.get("mx", 0) < 0 and r2.get("my", 0) < 0
        self.button("left", True)
        r3 = self.mread("the left button held")
        self.button("left", False)
        ck["the left button held: bit 0"] = r3.get("b") == 1
        d2a, d3a = self.kbc_writes()
        self.button("wheel-up", True)
        self.button("wheel-up", False)
        time.sleep(2)
        q.keys("ctrl", "c")
        time.sleep(1.5)
        type_text(q, "CLS\n")
        time.sleep(1.5)
        d2b, d3b = self.kbc_writes()
        new = d2b[len(d2a):]
        ups = sum(1 for i in range(len(new) - 1) if new[i] == 0xE0 and new[i + 1] == 0x48)
        self.result["wheel"] = {"up_makes_in_the_trace": ups}
        ck["a wheel notch: three Up key strokes through the keyboard controller"] = ups == 3
        self.result["aux_bytes_in_the_trace"] = len(d3b)

    # -- the third milestone ----------------------------------------------

    def devlines(self, e9=None):
        """the client of every device's lines: (index, hc, path, speed)"""
        e9 = self.log_e9() if e9 is None else e9
        return re.findall(r"dos: device (\d+): on (\w+) [0-9a-f:.]+ port ([0-9.]+), depth \d+, (\w+) speed", e9)

    def seen(self, role, e9=None, after=0):
        """how many times the device of a role was enumerated (by its place and
        its class line), from the log's offset after"""
        e9 = (self.log_e9() if e9 is None else e9)[after:]
        d = self.topo["by_role"][role]
        n = 0
        # the host's screen line, the same on every controller:
        # "dos: screen: RDCUDOS: USB device 0627:0001 on UHCI port 2.1, full speed, ..."
        for m in re.finditer(r"RDCUDOS: USB device [0-9a-f]+:[0-9a-f]+ on (\w+) port ([0-9.]+), [\w+]+ speed", e9):
            if m.group(2) == d["path"] and m.group(1) in d["hcs"]:
                n += 1
        # a hub has no screen line on UHCI, OHCI and EHCI; the core's own line names it
        for m in re.finditer(r"usbnt: device \d+: [0-9a-f]+:[0-9a-f]+ class 09, [\w+]+ speed, (\w+) port (\d+) depth", e9):
            if m.group(2) == d["path"] and m.group(1) in d["hcs"]:
                n += 1
        return n

    def part4(self):
        a = self.a
        c = self.result["checks"]
        txt, ok = self.wait_screen(MARK, 240, "boot1")
        c["prompt after boot"] = ok
        if not ok:
            return
        if a.no_driver:
            self.bios_disk("no driver")
            return
        e9 = self.log_e9()
        c["banner"] = BANNER4 in e9
        c["self-test passed"] = "self-test passed" in e9
        c["XMS view"] = "holds the pattern" in e9 and "does NOT" not in e9
        if "USB not started" in e9:
            c["USB started"] = False
            self.result["usb_lines"] = [ln for ln in e9.split("\n") if "dos:" in ln or "RDCUDOS" in ln]
            return
        for t in self.topo["types"]:
            c["%s found and started" % t] = ("dos: %s at" % t) in e9 and (": started" in e9) and \
                ("failed to start" not in e9)
            c["%s on the screen" % t] = any(("RDCUDOS: %s at" % t) in r for r in txt)
        if a.cpu == "486":
            c["the PIT clock"] = "the PIT clock" in e9 and "dos: pit: mode" in e9
        # the devices: those of the boot wait on the screen, the rest in the log
        # once the hubs have been serviced at the prompt
        for role in self.topo["by_role"]:
            t0 = time.time()
            while time.time() - t0 < 30 and self.seen(role) < 1:
                time.sleep(0.5)
            c["%s enumerated at %s" % (role, self.topo["by_role"][role]["path"])] = self.seen(role) >= 1
        e9 = self.log_e9()
        c["no breach of the waits"] = "served inline" not in e9
        c["the work stack's bottom intact"] = "overflow" not in e9
        if self.topo["stick_high"]:
            st = self.topo["by_role"]["stick"]["path"]
            c["the stick at high speed"] = re.search(
                r"RDCUDOS: USB device [0-9a-f]+:[0-9a-f]+ on EHCI port %s, high speed" % re.escape(st), e9) is not None
        for role, d in self.topo["by_role"].items():
            if d.get("speed"):
                c["%s at %s speed" % (role, d["speed"])] = re.search(
                    r"RDCUDOS: USB device [0-9a-f]+:[0-9a-f]+ on xHCI port %s, %s speed" %
                    (re.escape(d["path"]), d["speed"]), e9) is not None
        if "xHCI" in self.topo["types"]:
            c["xHCI registers as found and after the start, logged"] = (
                re.search(r"dos: xHCI at [0-9a-f]+ as found: version", e9) is not None and
                re.search(r"dos: xHCI at [0-9a-f]+ after the start: version", e9) is not None)
            c["no DMA page shortage"] = "no pages left" not in e9 and "the heap is full" not in e9
        self.result["boot_screen"] = [r for r in txt if "RDCUDOS" in r]
        if a.bios_disk:
            self.bios_disk("after the take-over")
        if not a.bind:
            self.part3_unbound()
            return
        self.command("DIR C:\\RDCU", ["RDCUDOS", "RDCUCORE"], "dir")
        self.command("COPY C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["copied|=>>"], "copy")
        self.command("FC /B C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["no differences"], "fc")
        self.command("MEM", ["memory"], "mem")
        c["the worker's passes go on at the prompt"] = self.wait_e9("figures every 128 passes", 1, 60)
        self.hotplug()
        # the warm restart
        n1 = len(self.devlines())
        self.q.keys("ctrl", "alt", "delete")
        time.sleep(3)
        _, ok = self.wait_screen(MARK, 240, "boot2")
        c["prompt after the warm restart"] = ok
        e9 = self.log_e9()
        c["banner after the warm restart"] = e9.count(BANNER4) >= 2
        if ok:
            self.command("DIR C:\\RDCU", ["BOOTS", "MEMC"], "dir2")
            b2 = e9.rfind(BANNER4)
            for t in self.topo["types"]:
                c["%s found again after the warm restart" % t] = ("dos: %s at" % t) in e9[b2:] and ": started" in e9[b2:]
            t0 = time.time()
            while time.time() - t0 < 30 and not all(self.seen(r, after=b2) for r in self.topo["by_role"]):
                time.sleep(0.5)
            for role in self.topo["by_role"]:
                c["%s enumerated again after the warm restart" % role] = self.seen(role, after=b2) >= 1
            time.sleep(3)
            self.command("MEM", ["memory"], "mem2")
        self.result["figures"] = [ln for ln in self.log_e9().split("\n") if "dos: figures" in ln]
        self.result["usb_lines"] = [ln for ln in self.log_e9().split("\n") if ln.startswith("dos:") or
                                    ln.startswith("found ") or ln.startswith("device ") or
                                    ln.startswith("uhci") or ln.startswith("ohci") or ln.startswith("ehci") or
                                    ln.startswith("xhci") or ln.startswith("RDCUDOS") or ln.startswith("usbnt")]

    def replug(self, role, label):
        """a device unplugged and plugged again by QMP, seen gone and enumerated again"""
        c = self.result["checks"]
        d = self.topo["by_role"][role]
        before = len(self.log_e9())
        self.q.cmd("device_del", id=d["id"])
        gone = False
        # the earlier cores' line names the port; rdc-usb-core at contract 0.38 logs
        # "usbnt: device N: removed" (design record 0042), the only device removed here, and
        # its xHCI part none, where the HID figures' count of this device's kind falls to 0
        q = d.get("qdev", "")
        fig = r"hid: 0 keyboard\(s\)" if "usb-kbd" in q else \
            r"keyboard\(s\), 0 pointer\(s\)" if ("usb-mouse" in q or "usb-tablet" in q) else None
        t0 = time.time()
        while time.time() - t0 < 30 and not gone:
            new = self.log_e9()[before:]
            gone = re.search(r"dos: device \d+: gone, from \w+ port %s\b" % re.escape(d["path"]), new) is not None \
                or re.search(r"usbnt: device \d+: removed", new) is not None \
                or (fig is not None and re.search(fig, new) is not None)
            time.sleep(0.3)
        c["%s unplugged, seen gone" % label] = gone
        time.sleep(1)
        parts = d["qdev"].split(",")
        opts = dict(x.split("=", 1) for x in parts[1:])
        self.q.cmd("device_add", driver=parts[0], **opts)
        t0 = time.time()
        while time.time() - t0 < 30 and self.seen(role, after=before) < 1:
            time.sleep(0.3)
        c["%s plugged again, enumerated again" % label] = self.seen(role, after=before) >= 1

    def hotplug(self):
        roles = self.topo["by_role"]
        if "mouse" in roles and "." in roles["mouse"]["path"]:
            self.replug("mouse", "the mouse behind the hub")
        if "keyboard" in roles:
            self.replug("keyboard", "the keyboard at its root port")
        self.shot("after-replug")
        self.command("DIR C:\\RDCU", ["RDCUDOS", "RDCUCORE"], "dir-after-replug")

    def bios_disk(self, when):
        """DIR on the drive DOS made of the BIOS's USB disk: what DOS shows, and
        how long it takes; a critical error answered with F (Fail) until the
        prompt is back"""
        def tail(txt, n):
            rows = [r for r in txt if r.strip()]
            return rows[-n:]

        def prompt_after_dir(txt):
            rows = [r for r in txt if r.strip()]
            k = max([i for i, r in enumerate(rows) if "DIR D:" in r.upper()] or [-1])
            return k >= 0 and k < len(rows) - 1 and rows[-1].rstrip().endswith(">")

        self.shot("bios-disk-before-%s" % when.replace(" ", "-"))
        type_text(self.q, "DIR D:\n")
        t0 = time.time()
        state = "timeout"
        while time.time() - t0 < 180:
            txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            if re.search(CRITICAL,"\n".join(tail(txt, 3)), re.I):
                state = "critical error"
                break
            if prompt_after_dir(txt):
                state = "listed" if any("RDCUSTCK" in r for r in txt) else "prompt"
                break
            if self.proc.poll() is not None:
                state = "QEMU exited"
                break
            time.sleep(0.5)
        t = round(time.time() - t0, 1)
        shot = self.shot("bios-disk-%s" % when.replace(" ", "-"))
        res = {"when": when, "state": state, "seconds": t, "screen": tail(shot, 12)}
        if state == "critical error":
            answers = 0
            t1 = time.time()
            while time.time() - t1 < 300 and answers < 20:
                s2 = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
                if re.search(CRITICAL,"\n".join(tail(s2, 2)), re.I):
                    type_text(self.q, "F")
                    answers += 1
                    time.sleep(2)
                elif tail(s2, 1) and tail(s2, 1)[0].rstrip().endswith(">"):
                    break
                time.sleep(0.5)
            res["fail_answers"] = answers
            res["after_fail_seconds"] = round(time.time() - t1, 1)
            res["after_fail"] = tail(self.shot("bios-disk-after-fail"), 12)
        self.result.setdefault("bios_disk_reads", []).append(res)
        ok = state in ("listed", "prompt") or (state == "critical error" and res.get("after_fail") and
                                                res["after_fail"][-1].rstrip().endswith(">"))
        self.result["checks"]["DOS answers after DIR D: (%s)" % when] = bool(ok)
        if ok and state == "critical error":
            # DOS may have made D: the current drive; go back to C:
            type_text(self.q, "C:\n")
            time.sleep(2)

    # -- the fourth milestone ---------------------------------------------

    def make_sticks(self):
        """Each stick's image in the run's folder, with its files: the three sizes
        (S1K.BIN, S64K.BIN, S8M.BIN, the same bytes as C:\\RDCU\\F*.BIN) and a
        name file; the twins share every sector but their root directory's and FAT's"""
        files = {"S%s.BIN" % t: gen_data(n, seed) for t, n, seed in SIZES}
        for s in self.topo["sticks"]:
            s["img"] = os.path.join(self.dir, "stick-%s.img" % s["drive"])
            if s["role"] == "twinb":
                continue
            f = dict(files)
            f[s["role"].upper()[:8] + ".TXT"] = ("RDCU stick %s\r\n" % s["role"]).encode("ascii")
            make_vol(s["img"], s["mb"], s["fat32"], f, "RDCU" + s["role"].upper()[:7])
            if s["role"] == "plug" and getattr(self.a, "scenario", None) == "unplug":
                s["copy_ranges"] = unplug_copy_ranges(s["img"])
            if s["role"] == "plug" and self.uas_main():
                with open(s["img"], "r+b") as f:
                    f.seek(UAS_RAW_LBA * len(UAS_RAW_SECTOR))
                    f.write(UAS_RAW_SECTOR)
            if len(s.get("scsi", ())) == 2:
                s["lun1_img"] = os.path.join(self.dir, s["drive"] + "1.img")
                marker, contents = UAS_LUN_MARKERS[1]
                make_vol(s["lun1_img"], 16, False, {marker: contents}, "RDCULUN1")
        for s in self.topo["sticks"]:
            if s["role"] == "twinb":
                a = self.topo["by_role"]["twina"]
                copy_new(a["img"], s["img"])
                put_vol(s["img"], {"TWINB.TXT": b"RDCU stick twinb\r\n"}, remove=["TWINA.TXT"])
        with open(self.topo["sticks"][0]["img"], "rb") as f:
            first = f.read(512)
        self.result["first_sectors_equal"] = all(open(s["img"], "rb").read(512) == first
                                                 for s in self.topo["sticks"])

    def cmd5(self, text, expect, label, timeout=60, critical_ok=False):
        """CLS, then the command; its screen checked for every expected string
        and the prompt back; a critical error answered F and the check failed
        (unless critical_ok); the seconds from typing to the prompt kept"""
        type_text(self.q, "CLS\n")
        time.sleep(1.0)
        t0 = time.time()
        type_text(self.q, text + "\n")
        t_typed = time.time()
        crit = 0
        while time.time() - t0 < timeout:
            txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            rows = [r for r in txt if r.strip()]
            joined = "\n".join(txt)
            if rows and re.search(CRITICAL, rows[-1], re.I):
                crit += 1
                self.shot(label + "-critical-%d" % crit)
                type_text(self.q, "F")
                time.sleep(2)
                if crit > 20:
                    break
                continue
            if rows and rows[-1].rstrip().endswith(">") and len(rows) > 1 and \
                    all(found(e, joined) for e in expect):
                break
            if rows and rows[-1].rstrip().endswith(">") and len(rows) > 1 and time.time() - t_typed > 3 and \
                    not any(text.split()[0].upper() in r.upper() for r in rows[-1:]):
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.3)
        secs = round(time.time() - t_typed, 1)
        txt = self.shot(label)
        joined = "\n".join(txt)
        ok = all(found(e, joined) for e in expect) and (crit == 0 or critical_ok)
        self.result["checks"][label] = ok
        self.result.setdefault("times", {})[label] = secs
        if crit:
            self.result.setdefault("critical", {})[label] = crit
        return ok

    def letters(self, after=0):
        """the drive letters the driver gave, from its log: (letter, partition line)"""
        return re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log_e9()[after:])

    def uas_main(self):
        return (getattr(self.a, "uas_speed", None) is not None and self.a.scenario == "main" and
                not getattr(self.a, "uas_refused", False))

    def uas_raw_read(self, disk, name, label):
        self.result.setdefault("uas_raw_disks", {})[name] = disk
        return self.cmd5(r"C:\RDCU\FNCALL 21 %X %X 1 200 > C:\RDCU\%s" % (disk, UAS_RAW_LBA, name), [], label)

    def uas_capture(self, name):
        answer = get_file(self.disk, "/RDCU/" + name)
        transcript = answer.decode("ascii", "replace") if answer else ""
        rows = transcript.splitlines()
        blocks = fncall_blocks(rows) if complete_invocations(transcript, 1) else []
        if len(blocks) != 1:
            self.result.setdefault("uas_capture_errors", {})[name] = "missing or incomplete FNCALL"
            return None
        fn, arg0, arg1, arg2, cap, ax, status, size, data = blocks[0]
        # FNCALL dumps the whole supplied buffer and its 16-byte A5 guard.
        if not (0 < size <= cap <= 32768 and len(data) == cap + 16 and
                exact_dump(rows[1:-1], cap + 16) and data[size:] == b"\xA5" * (cap + 16 - size)):
            self.result.setdefault("uas_capture_errors", {})[name] = (
                "invalid FNCALL dump (AX=%04X status=%04X retlen=%X, %d bytes)" %
                (ax, status, size, len(data)))
            return None
        return fn, arg0, arg1, arg2, cap, ax, status, size, data[:size]

    def uas_raw_compare(self):
        disks = self.result.get("uas_raw_disks", {})
        for name in UAS_RAW_FILES:
            disk = disks.get(name)
            capture = self.uas_capture(name) if disk is not None else None
            self.result["checks"]["host: %s target raw sector equal" % name] = (
                capture == (0x21, disk, UAS_RAW_LBA, 1, 512, 0, 0, 512, UAS_RAW_SECTOR))

    def uas_tree_capture(self, name, letters):
        self.result.setdefault("uas_tree_letters", {})[name] = sorted(letters)
        self.cmd5(r"C:\RDCU\FNCALL 10 0 0 0 4000 > C:\RDCU\%s" % name, [], "capture " + name, 180)

    def uas_tree_compare(self):
        _, port = self.uas_location()
        hctype = {"uhci": 1, "ohci": 2, "ehci": 3, "xhci": 4}[self.a.hc]  # RDCU_HCT_
        driver = 5 if self.a.uas_speed in ("high", "super") else 4  # RDCU_UD_UAS or RDCU_UD_BOT
        luns = len(self.topo["by_role"]["plug"]["scsi"])
        captures = self.result.get("uas_tree_letters", {})
        for name in UAS_TREE_FILES:
            capture = self.uas_capture(name) if name in captures else None
            matches = []
            if capture is not None:
                fn, arg0, arg1, arg2, cap, ax, status, size, data = capture
                if ((fn, arg0, arg1, arg2, cap, ax, status) == (0x10, 0, 0, 0, 0x4000, 0, 0)
                        and size % USBTREE_NODE_BYTES == 0
                        and all(kind in (1, 2, 3) for kind in data[::USBTREE_NODE_BYTES])):
                    # rdcuapi.h RDCU_UN_HC, RDCU_UN_DEV and RDCU_UN_PORT.
                    nodes = nodes_of(data, size)
                    parents = {n["id"] for n in nodes if n["type"] == 1 and n["hctype"] == hctype}
                    matches = [n for n in nodes if n["type"] == 2 and n["depth"] == 1 and
                               n["parent"] in parents and n["port"] == port]
            node = matches[0] if len(matches) == 1 else None
            self.result.setdefault("uas_tree_nodes", {})[name] = node
            self.result["checks"]["host: %s target tree node matches" % name] = (
                node is not None and node["driver"] == driver and node["luns"] == luns
                and sorted(node["letters"]) == captures[name])

    def uas_safe_cycle(self, before, letter):
        checks = self.result["checks"]
        volumes = [entry for entry in self.uas_lun_volumes(before) if entry[2] == letter]
        checks["safe removal: target disk index known"] = len(volumes) == 1
        if not checks["safe removal: target disk index known"]:
            return False
        slot, disk, _ = volumes[0]
        letters = [entry["letter"] for entry in self.result.get("uas_luns", ())] or [letter]
        self.uas_tree_capture(UAS_TREE_FILES[0], letters)
        if not self.uas_raw_read(disk, UAS_RAW_FILES[0], "safe removal: raw read"):
            return False

        label = "safe removal: caches flushed"
        ok = self.cmd5(r"C:\RDCU\FNCALL 41 0 0 0 0 1", ["AX=0000 status=0000"], label)
        screen = "".join(self.result["screens"].get(label, ()))
        flush = re.search(r"FN 0041 00000000 00000000 00000000 00000000: "
                          r"AX=0000 status=0000 retlen=0000([0-9A-F]{4})", screen)
        checks[label] = bool(ok and flush and int(flush[1], 16) > 0)
        if not checks[label]:
            return False

        eject = len(self.log_e9())
        label = "safe removal: target ejected"
        ok = self.cmd5(r"C:\RDCU\RDCUTRDO /E %s:" % letter, ["can be removed safely."], label, 120)
        reply = re.search(r"^Device (\d+) can be removed safely\.$",
                          "\n".join(self.result["screens"].get(label, ())), re.M)
        eject_log = self.log_e9()[eject:]
        dev_index = int(reply[1]) - 1 if reply else -1
        checks[label] = bool(ok and dev_index >= 0 and
                             "device %d: slot %d flushed its cache" % (dev_index, slot) in eject_log and
                             "device %d: slot %d stopped" % (dev_index, slot) in eject_log and
                             "slot %d: the disk is gone" % slot in eject_log)
        if not checks[label]:
            return False

        target = self.topo["by_role"]["plug"]
        self.q.cmd("device_del", id=target["id"])
        time.sleep(1)
        before = len(self.log_e9())
        letters = self.plug("plug")
        self.uas_probe(before, "safe replug")
        if len(target.get("scsi", ())) == 2:
            luns = self.uas_identify_luns(before, "safe replug: ", critical_ok=True)
            letters = [entry["letter"] for entry in luns] if luns else []
        elif len(letters) != 1:
            letters = []
        letter = letters[0] if letters else None
        volumes = [entry for entry in self.uas_lun_volumes(before) if entry[2] == letter]
        checks["safe replug: target disk has a letter and index"] = len(volumes) == 1
        if not checks["safe replug: target disk has a letter and index"]:
            return False

        self.cmd5("DIR %s:" % letter, [], "safe replug: stale DOS buffers", critical_ok=True)
        self.cmd5("DIR %s:" % letter, ["PLUG     TXT"], "safe replug: target marker")
        self.uas_tree_capture(UAS_TREE_FILES[1], letters)
        self.cmd5(r"COPY %s:\S64K.BIN C:\RDCU\SAFE64K.BIN" % letter, ["copied|=>>"], "safe replug: read 64K")
        self.cmd5(r"FC /B C:\RDCU\F64K.BIN C:\RDCU\SAFE64K.BIN", ["no differences"],
                  "safe replug: read 64K compared")
        return self.uas_raw_read(volumes[0][1], UAS_RAW_FILES[1], "safe replug: raw read")

    def uas_lun_volumes(self, before):
        """Pair each new slot registration with the letter assigned by blk_register."""
        volumes = set()
        slot = None
        for line in self.log_e9()[before:].splitlines():
            new_slot = re.search(r"dos: blk: slot (\d+): a disk,", line)
            if new_slot:
                slot = int(new_slot[1])
            part = re.search(r"dos: blk: disk(\d+) part \d+ -> ([A-Z]):", line)
            if slot is not None and part:
                volumes.add((slot, int(part[1]), part[2]))
        return sorted(volumes)

    def uas_identify_luns(self, before, label, critical_ok=False):
        """Resolve the two LUNs by their root markers before choosing a DOS letter."""
        volumes = self.uas_lun_volumes(before)
        checks = self.result["checks"]
        separate = len(volumes) == 2 and all(len(set(column)) == 2 for column in zip(*volumes))
        checks[label + "two UAS LUNs have separate slots and letters"] = separate
        evidence = []
        if not separate:
            return None

        for slot, disk, letter in volumes:
            directory = label + "UAS directory %s" % letter
            # The first command after replug may meet a stale DOS buffer.
            if critical_ok:
                self.cmd5("DIR %s:" % letter, [], directory + " after replug", critical_ok=True)
            self.cmd5("DIR %s:" % letter, [], directory)
            rows = self.result["screens"].get(directory, [])
            matches = []
            for lun, (marker, _) in enumerate(UAS_LUN_MARKERS):
                name, ext = marker.split(".")
                if any(re.match(r"^\s*%s\s+%s(?:\s|$)" % (name, ext), row, re.I) for row in rows):
                    matches.append(lun)
            if len(matches) == 1:
                evidence.append(dict(lun=matches[0], slot=slot, disk=disk, letter=letter))
        evidence.sort(key=lambda entry: entry["lun"])
        distinct = [entry["lun"] for entry in evidence] == [0, 1]
        checks[label + "both UAS LUN markers found on separate letters"] = distinct
        return evidence if distinct else None

    def uas_lun_io(self, before, critical_ok=False):
        """Preserve read and write evidence for each identified LUN."""
        evidence = self.uas_identify_luns(before, "", critical_ok)
        self.result["uas_luns"] = evidence or []
        if not evidence:
            return None

        for entry in evidence:
            lun, letter = entry["lun"], entry["letter"]
            marker = UAS_LUN_MARKERS[lun][0]
            local = "C:\\RDCU\\LUN%d.BIN" % lun
            remote = "%s:\\UASWR.TXT" % letter
            label = "UAS LUN %d" % lun
            entry["read"] = self.cmd5("COPY %s:\\%s %s" % (letter, marker, local), ["copied|=>>"], label + " read")
            entry["write"] = self.cmd5("COPY %s %s" % (local, remote), ["copied|=>>"], label + " write")
            entry["compare"] = self.cmd5("FC /B %s %s" % (local, remote), ["no differences"], label + " compared")
        return evidence[0]["letter"]

    def uas_lun_compare(self):
        """Check bytes on C: and on each backing image after guest shutdown."""
        entries = self.result.get("uas_luns", ())
        if not entries:
            return
        stick = self.topo["by_role"]["plug"]
        for entry in entries:
            lun = entry["lun"]
            img = stick["lun1_img"] if lun else stick["img"]
            expected = UAS_LUN_MARKERS[lun][1]
            for kind, read in (
                ("read", lambda: get_file(self.disk, "/RDCU/LUN%d.BIN" % lun)),
                ("write", lambda: get_vol(img, "UASWR.TXT")),
            ):
                try:
                    entry["host_" + kind] = read() == expected
                except Exception as exc:
                    entry["host_" + kind] = False
                    entry["host_" + kind + "_error"] = str(exc)
                self.result["checks"]["host: UAS LUN %d %s equal" % (lun, kind)] = entry["host_" + kind]

    def uas_location(self):
        target = self.topo["by_role"]["plug"]
        core_class = {"uhci": 0xc0300, "ohci": 0xc0310, "ehci": 0xc0320, "xhci": 0xc0330}[self.a.hc]
        # QEMU numbers USB 2.0 root port 5 after the four SuperSpeed ports.
        port = 9 if self.a.hc == "xhci" and target["port"] == "5" else int(target["port"])
        return core_class, port

    def uas_probe(self, before, label, refused=False):
        speed = getattr(self.a, "uas_speed", None)
        if speed is None:
            return
        location = "%x/%d/0" % self.uas_location()
        probe = re.compile(r"^dos: storage: probe " + location +
                           r" device [\da-f]{4}:[\da-f]{4} speed (?P<speed>\d+) descriptors (?P<count>\d+) "
                           r"(?P<outcome>unbound|bound (?P<ifn>\d+)/(?P<alt>\d+)/(?P<protocol>[\da-f]{2}))"
                           r"(?P<no_streams> \(SuperSpeed UAS streams unavailable\))?[ \t]*\r?$", re.M)
        descriptors = re.compile(r"^dos: storage: descriptor " + location +
                                 r" if (\d+) alt (\d+) subclass ([\da-f]{2})"
                                 r" protocol ([\da-f]{2}) endpoints (\d+)[ \t]*\r?$", re.M)
        deadline = time.monotonic() + 40 if refused else None
        while True:
            log = self.log_e9()[before:]
            probes = list(probe.finditer(log))
            if probes or deadline is None or time.monotonic() >= deadline:
                break
            time.sleep(0.3)
        match = probes[0] if len(probes) == 1 else None
        rows = descriptors.findall(log[:match.start()]) if match else []
        self.result.setdefault("uas_probes", {})[label] = dict(
            probe=match[0].strip() if match else None, descriptors=rows)
        checks = self.result["checks"]
        checks[label + ": target negotiated USB speed"] = (
            match is not None and match["speed"] == {"full": "1", "high": "2", "super": "3"}[speed])
        checks[label + ": complete target storage descriptors"] = (
            match is not None and len(rows) == int(match["count"]) and
            len(rows) == len({(ifn, alt) for ifn, alt, _, _, _ in rows}))
        uas = [(ifn, alt) for ifn, alt, subclass, protocol, endpoints in rows
               if (subclass, protocol, endpoints) == ("06", "62", "4")]
        if refused:
            checks[label + ": target logged SuperSpeed stream refusal"] = match is not None and match["no_streams"] is not None
        if refused:
            checks[label + ": UAS-only descriptors"] = bool(uas) and all(
                (ifn, alt) in uas or (protocol == "ff" and endpoints == "0")
                for ifn, alt, _, protocol, endpoints in rows)
            checks[label + ": target completed unbound probe"] = match is not None and match["outcome"] == "unbound"
            return

        selected = match.group("ifn", "alt", "protocol") if match is not None else (None, None, None)
        ifn, alt, protocol = selected
        want = "62" if speed in ("high", "super") else "50"
        checks[label + ": target bound expected transport"] = protocol == want
        if want == "62":
            valid_alt = (ifn, alt) in uas
        else:
            valid_alt = ((ifn, alt, "06", "50", "2") in rows and
                         any(ui == ifn and ua != alt for ui, ua in uas))
        checks[label + ": target selected advertised alternate"] = valid_alt

    def copies(self, L, tag):
        """the three sizes read from the stick (to C:\\RDCU\\R<tag><size>.BIN, kept for
        the host's comparison) and written to it (W<size>.BIN), each compared by FC /B
        in the guest, the 8 MB pair only with --fc8m (MS-DOS's FC takes minutes on it
        under TCG); every copy is compared on the host after QEMU closes the images"""
        for t, n, seed in SIZES:
            to = 120 if n < 1000000 else 1800
            r = "R%s%s.BIN" % (tag[0].upper(), t)
            self.cmd5("COPY %s:\\S%s.BIN C:\\RDCU\\%s" % (L, t, r), ["copied|=>>"], "%s read %s" % (tag, t), to)
            self.read_back.add((r, t))
            if n < 1000000 or self.a.fc8m:
                self.cmd5("FC /B C:\\RDCU\\F%s.BIN C:\\RDCU\\%s" % (t, r), ["no differences"],
                          "%s read %s compared" % (tag, t), to)
            self.cmd5("COPY C:\\RDCU\\F%s.BIN %s:\\W%s.BIN" % (t, L, t), ["copied|=>>"], "%s write %s" % (tag, t), to)
            if n < 1000000 or self.a.fc8m:
                self.cmd5("FC /B C:\\RDCU\\F%s.BIN %s:\\W%s.BIN" % (t, L, t), ["no differences"],
                          "%s write %s compared" % (tag, t), to)

    def restore_drive(self, s):
        # device_del can take a drive with its front end.
        command = "drive_add 0 if=none,id=%s,format=raw,file=%s" % (s["drive"], s["img"])
        reply = self.q.cmd("human-monitor-command", **{"command-line": command})
        if reply.strip() not in ("", "OK"):
            raise RuntimeError("drive_add %s: %s" % (s["drive"], reply.strip()))

    def add_scsi_stick(self, s):
        devices = storage_devices(s)
        bridge = devices[0]

        def restore(device):
            if device is bridge:
                if not s.get("auto_lun") or any(
                        block["device"] == s["drive"] for block in self.q.cmd("query-block")):
                    return False
                self.restore_drive(s)
            else:
                disk = device["drive"]
                if disk == s["drive"] and "uas_bps" in s:
                    # A named blockdev survives device_del and retains the throttle.
                    return False
                self.restore_drive(s if disk == s["drive"] else dict(drive=disk, img=s["lun1_img"]))
            return True

        add_storage_devices(self.q, devices, restore)

    def plug(self, role):
        s = self.topo["by_role"][role]
        before = len(self.log_e9())
        if not s.get("scsi"):
            parts = s["qdev"].split(",")
            opts = dict(x.split("=", 1) for x in parts[1:])
            try:
                self.q.cmd("device_add", driver=parts[0], **opts)
            except RuntimeError:
                self.restore_drive(s)
                self.q.cmd("device_add", driver=parts[0], **opts)
        else:
            self.add_scsi_stick(s)
        t0 = time.time()
        while time.time() - t0 < 40:
            ls = self.letters(before)
            if ls and (len(s.get("scsi", ())) != 2 or len(self.uas_lun_volumes(before)) >= 2):
                time.sleep(1)
                return self.letters(before)
            time.sleep(0.3)
        return []

    def host_compare(self):
        """after QEMU closed the images: each W*.BIN written to a stick against the bytes"""
        res = {}
        for s in self.topo["sticks"]:
            for t, n, seed in SIZES:
                key = "%s W%s.BIN" % (s["role"], t)
                if key not in self.written:
                    continue
                try:
                    got = get_vol(s["img"], "W%s.BIN" % t)
                except Exception as e:   # a damaged volume is a failure, reported
                    got = None
                    res[key + " error"] = str(e)
                res[key] = got == gen_data(n, seed)
        for r, t in sorted(self.read_back):
            n, seed = [(n, seed) for tt, n, seed in SIZES if tt == t][0]
            try:
                got = get_file(self.disk, "/RDCU/" + r)
            except Exception as e:
                got = None
                res["C: %s error" % r] = str(e)
            res["C: %s" % r] = got == gen_data(n, seed)
        self.result["host_compare"] = res
        for k, v in res.items():
            if not k.endswith("error"):
                self.result["checks"]["host: %s equal" % k] = v

    def part5(self):
        a = self.a
        c = self.result["checks"]
        self.written = set()
        try:
            if getattr(self, "floppy", None):
                self.startup_menu()
            txt, ok = self.wait_screen(MARK, 300, "boot1")
            c["prompt after boot"] = ok
            e9 = self.log_e9()
            if a.marks:
                check_marker_order(c, e9, ok)
            if a.scenario == "main" and a.mem == "high" and not a.no_driver and BANNER4 in e9:
                check_bios_sector_buffer(c, self.result.setdefault("observed", {}), e9)
            if not ok:
                return
            c["banner"] = BANNER4 in e9
            c["self-test passed"] = "self-test passed" in e9
            c["the storage core registered"] = "dos: blk: the storage core:" in e9
            self.result["boot_screen"] = [r for r in txt if "RDCUDOS" in r]
            if getattr(a, "uas_refused", False):
                self.sc_uas_refused()
            else:
                getattr(self, "sc_" + a.scenario)()
        finally:
            e9 = self.log_e9()
            c["no breach of the waits"] = "served inline" not in e9
            c["the work stack's bottom intact"] = "overflow" not in e9
            self.result["figures"] = [ln for ln in e9.split("\n") if "dos: figures" in ln]
            self.result["blk_lines"] = [ln for ln in e9.split("\n") if "dos: blk:" in ln or "msc" in ln[:8] or
                                        "RDCUDOS:" in ln]

    def after_quit(self):
        if self.a.part == 5:
            self.host_compare()
            self.uas_lun_compare()
            if self.uas_main():
                self.uas_raw_compare()
                self.uas_tree_compare()
            if self.a.scenario == "format32":
                with open(self.topo["by_role"]["plug"]["img"], "rb") as f:
                    f.seek(63 * 512)
                    bs = f.read(512)
                self.result["format32_boot_sector"] = dict(oem=bs[3:11].decode("ascii", "replace"),
                                                           fat16_type=bs[0x36:0x3E].decode("ascii", "replace"),
                                                           fat32_type=bs[0x52:0x5A].decode("ascii", "replace"),
                                                           sectors_per_cluster=bs[13])
                self.result["checks"]["host: the formatted volume is FAT32"] = bs[0x52:0x5A] == b"FAT32   "

    def sc_main(self):
        """Copy on the BIOS stick and a hot-plugged stick. For the UAS matrix,
        safely remove and replug the target before the warm restart."""
        c = self.result["checks"]
        e9 = self.log_e9()
        c["the BIOS's disk 81h served"] = re.search(r"BIOS disk 81h is slot \d+", e9) is not None
        L = "D"
        self.cmd5("DIR %s:" % L, ["BIOS     TXT"], "bios dir")
        self.copies(L, "bios")
        self.written.update("bios W%s.BIN" % t for t, n, s in SIZES)
        before = len(self.log_e9())
        ls = self.plug("plug")
        self.uas_probe(before, "plug")
        if len(self.topo["by_role"]["plug"].get("scsi", ())) == 2:
            P = self.uas_lun_io(before)
        else:
            P = ls[0] if ls else None
        c["the plugged stick got a letter"] = P is not None
        if P:
            self.result["plug_letter"] = P
            marker = self.cmd5("DIR %s:" % P, ["PLUG     TXT"], "plug dir")
            self.copies(P, "plug")
            self.written.update("plug W%s.BIN" % t for t, n, s in SIZES)
            self.cmd5("CHKDSK %s:" % P, ["bytes|total"], "plug chkdsk", 180)
            if self.uas_main() and not (marker and self.uas_safe_cycle(before, P)):
                return
        # The BIOS numbers the original BOT sticks on restart. A UAS fixture
        # can instead get a letter from the driver.
        restart = len(self.log_e9())
        self.q.keys("ctrl", "alt", "delete")
        time.sleep(3)
        _, ok = self.wait_screen(MARK, 300, "boot2")
        c["prompt after the warm restart"] = ok
        e9 = self.log_e9()[restart:]
        c["banner after the warm restart"] = BANNER4 in e9
        if ok:
            c["after the restart: 81h served"] = re.search(r"BIOS disk 81h is slot", e9) is not None
            self.uas_probe(restart, "restart")
            self.cmd5("DIR D:", ["BIOS     TXT", "W8M      BIN"], "restart dir D")
            if P:
                bios82 = re.search(r"BIOS disk 82h is slot \d+ .*: its INT 13h calls are served here", e9) is not None
                if not self.topo["by_role"]["plug"].get("scsi"):
                    c["after the restart: 82h served"] = bios82
                letters = set(self.letters(restart))
                if bios82:
                    # DOS already mounted this BIOS partition. The driver skips it in its letter log.
                    letters.add("E")
                matches = []
                for letter in sorted(letters):
                    label = "restart marker %s" % letter
                    if self.cmd5("DIR %s:" % letter, [], label):
                        rows = self.result["screens"].get(label, [])
                        if any(re.match(r"^\s*PLUG\s+TXT(?:\s|$)", row, re.I) for row in rows):
                            matches.append(letter)
                c["after the restart: plugged stick identified by its marker"] = len(matches) == 1
                if len(matches) == 1:
                    letter = matches[0]
                    self.result["restart_plug_letter"] = letter
                    self.cmd5("DIR %s:" % letter, ["PLUG     TXT", "W8M      BIN"], "restart dir %s" % letter)
                    self.cmd5("COPY %s:\\S64K.BIN C:\\RDCU\\T64K.BIN" % letter, ["copied|=>>"],
                              "restart %s read 64K" % letter)
                    self.cmd5("FC /B C:\\RDCU\\F64K.BIN C:\\RDCU\\T64K.BIN", ["no differences"],
                              "restart %s read 64K compared" % letter)
            self.cmd5("MEM", ["memory"], "mem")

    def sc_twin(self):
        """two sticks at boot with the same first sector: each its own BIOS disk"""
        c = self.result["checks"]
        e9 = self.log_e9()
        c["the twins' first sectors are the same"] = self.result.get("first_sectors_equal", False)
        c["81h served"] = re.search(r"BIOS disk 81h is slot \d+", e9) is not None
        c["82h served"] = re.search(r"BIOS disk 82h is slot \d+", e9) is not None
        c["no ambiguous match"] = "ambiguous" not in e9
        self.cmd5("DIR D:", ["TWINA    TXT"], "twin dir D")
        self.cmd5("DIR E:", ["TWINB    TXT"], "twin dir E")
        for L, role in (("D", "twina"), ("E", "twinb")):
            t, n, seed = SIZES[1]
            self.cmd5("COPY C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % L, ["copied|=>>"], "%s write 64K" % role)
            self.cmd5("FC /B C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % L, ["no differences"], "%s write 64K compared" % role)
            r = "R%s64K.BIN" % role[-1].upper()
            self.cmd5("COPY %s:\\S64K.BIN C:\\RDCU\\%s" % (L, r), ["copied|=>>"], "%s read 64K" % role)
            self.cmd5("FC /B C:\\RDCU\\F64K.BIN C:\\RDCU\\%s" % r, ["no differences"], "%s read 64K compared" % role)
            self.read_back.add((r, "64K"))
            self.written.add("%s W64K.BIN" % role)
        self.cmd5("DIR D:", ["TWINA    TXT", "W64K     BIN"], "twin dir D after")
        self.cmd5("DIR E:", ["TWINB    TXT", "W64K     BIN"], "twin dir E after")

    def sc_fat32(self):
        """a FAT32 stick plugged in after loading: FreeDOS reads and writes it;
        MS-DOS 6.22 gets the placeholder"""
        c = self.result["checks"]
        ls = self.plug("plug")
        c["the stick got a letter"] = bool(ls)
        if not ls:
            return
        P = ls[0]
        self.result["plug_letter"] = P
        if self.a.system in FAT32_DOS:
            self.cmd5("DIR %s:" % P, ["PLUG     TXT"], "fat32 dir")
            self.copies(P, "fat32")
            self.written.update("plug W%s.BIN" % t for t, n, s in SIZES)
            if self.a.system != "fd14":     # MS-DOS 7.1 and 8.0: their CHKDSK on the FAT32 volume,
                self.cmd5("CHKDSK %s:" % P, ["bytes|total"], "fat32 chkdsk", 180)
                # and SCANDISK, which locks the volume and reads it by the FAT32 calls
                # (INT 21h 7305h, the generic IOCTL's category 48h); MS-DOS 8.0's start disk has none
                if self.a.system == "msdos71":
                    self.scandisk(P)
        else:
            self.cmd5("DIR %s:" % P, ["FAT32"], "fat32 placeholder dir", critical_ok=True)
            self.cmd5("COPY C:\\RDCU\\F1K.BIN %s:\\W1K.BIN" % P, [], "fat32 placeholder write", critical_ok=True)
            self.result["placeholder_write"] = self.result["screens"].get("fat32 placeholder write")

    def sc_uas_refused(self):
        before = len(self.log_e9())
        self.add_scsi_stick(self.topo["by_role"]["plug"])
        self.uas_probe(before, "refused plug", refused=True)
        time.sleep(2)
        self.result["checks"]["UAS-only disk got no letter"] = not self.letters(before)
        self.result["checks"]["UAS-only disk got no slot"] = not re.search(
            r"dos: blk: slot \d+: a disk,", self.log_e9()[before:])

    def unplug_trace(self):
        try:
            with open(os.path.join(self.dir, "uas-unplug.trace"), encoding="ascii", errors="replace") as trace:
                return trace.read()
        except FileNotFoundError:
            return ""

    def unplug_pending_io(self, target, direction, start, baseline):
        bot = getattr(self.a, "uas_speed", None) not in ("high", "super")   # streams or not, UAS
        streams = getattr(self.a, "uas_speed", None) == "super"
        electrical = not bot and direction == "write"
        ranges = target["copy_ranges"][direction]
        min_blocks = UAS_UNPLUG_MIN_WRITE_BLOCKS if electrical and "uas_bps" in target else 1
        detach_path = "/machine/peripheral/" + target["id"]
        earliest = time.monotonic() + getattr(self.a, "unplug_after", 0)
        deadline = earliest + 20
        seen_copy = False
        next_screen = 0
        sampled = set()
        observation = {}
        copy_finished = False
        before_delay = set()
        skipped = {}
        qmp_error = None
        after = []
        while time.monotonic() < deadline:
            now = time.monotonic()
            trace = self.unplug_trace()[start:]
            pending = pending_storage_io(trace, direction, ranges, bot=bot, observation=observation,
                                         min_blocks=min_blocks, streams=streams)
            if not bot:
                # A tag can be used again. The command's trace line identifies
                # the individual request and keeps retries in copy order.
                if now < earliest:
                    before_delay.update(observation["completed"])
                else:
                    next_pending = min((key[2] for key in observation["pending"]), default=float("inf"))
                    completed = observation["completed"] - before_delay - skipped.keys()
                    for key in sorted(completed, key=lambda key: key[2]):
                        if key[2] >= next_pending:
                            break
                        skipped[key] = None
                        if len(skipped) == UAS_UNPLUG_ATTEMPTS:
                            break
                    if len(skipped) == UAS_UNPLUG_ATTEMPTS:
                        break
            if pending and now >= earliest:
                sampled = observation["pending"]
                try:
                    if electrical:
                        self.q.cmd("qom-set", path=detach_path, property="attached", value=False)
                    else:
                        self.q.cmd("device_del", id=target["id"])
                    # QMP stop and screen capture can let the backend retire
                    # the sampled request. Capture only after issuing detach.
                    try:
                        after = screen_text(self.q, os.path.join(self.dir, "unplug-%s-after.vga" % direction))
                    finally:
                        if electrical:
                            self.q.cmd("device_del", id=target["id"])
                    self.result.setdefault("unplug_after", {})[direction] = after
                except (RuntimeError, OSError, EOFError) as error:
                    qmp_error = error
                break
            if bot and now >= next_screen:
                screen = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
                seen_copy |= any(re.search(r">\s*COPY\b", row, re.I) for row in screen)
                if copy_ended(screen, seen_copy):
                    copy_finished = True
                    break
                next_screen = time.monotonic() + 0.25
            time.sleep(0.001 if electrical else 0.01)
        # The same sampled request must span QMP entry and port detach.
        device = target["id"] if sampled else None
        while True:
            full_trace = self.unplug_trace()
            pending_storage_io(full_trace[start:], direction, ranges, device, str(target["port"]),
                               bot=bot, observation=observation, min_blocks=min_blocks, streams=streams)
            if not sampled or qmp_error is not None or observation["detached"] or time.monotonic() >= deadline:
                break
            time.sleep(0.01)
        cut = sampled & observation["at_detach"]
        critical_before = any(re.search(CRITICAL, row, re.I) for row in baseline)
        success = False
        if qmp_error is not None:
            cause = "QMP unplug failed: %s" % qmp_error
        elif critical_before:
            cause = "critical-error prompt present before COPY"
        elif cut and not copy_active(after):
            cause = "COPY not active on the screen immediately after detach"
        elif cut:
            success = True
            cause = "matching request pending at detach"
            if direction == "read" and not bot:
                if cut & observation["read_ready"]:
                    cause += " (READ READY seen before detach)"
                else:
                    cause += " (READ READY not seen before detach)"
        elif sampled:
            cause = ("matching request sampled but completed before detach"
                     if observation["detached"] and sampled <= observation["completed"] else
                     "deletion issued without proof of pending I/O at detach")
        elif len(skipped) == UAS_UNPLUG_ATTEMPTS:
            cause = "matching request limit reached before deletion"
        elif observation["completed"]:
            cause = "matching request completed before a pending sample"
        elif not observation["matched"]:
            if not bot:
                screen = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
                copy_finished = copy_ended(screen, any(re.search(r">\s*COPY\b", row, re.I) for row in screen))
            cause = ("COPY ended before any matching request" if copy_finished
                     else "no matching request in the trace")
        else:
            cause = "matching request seen but deletion was not issued"
        retries = ["request %d (dev %s tag %#x) completed at sample, %s" %
                   (number, addr, tag, "retrying next request" if number < UAS_UNPLUG_ATTEMPTS
                    else "retry limit reached")
                   for number, (addr, tag, _) in enumerate(skipped, 1)]
        cause = "; ".join([cause, *retries])
        self.result.setdefault("unplug_trigger", {})[direction] = cause
        if not success:
            self.print_unplug_failure(direction, cause, full_trace)
        elif retries:
            print("%s: %s" % (direction, cause))
        return success

    def print_unplug_failure(self, direction, cause, trace):
        print("%s: %s" % (direction, cause))
        lines = trace.splitlines()
        for event in ("usb_uas_command", "usb_uas_write_ready", "usb_uas_scsi_complete",
                      "scsi_disk_new_request", "usb_port_detach"):
            print("%s lines: %d" % (event, sum(event in line for line in lines)))
        print("Last 30 trace lines:")
        for line in lines[-30:]:
            print(line)
        print("First 40 lines of qemu.cmd.txt:")
        try:
            with open(os.path.join(self.dir, "qemu.cmd.txt"), encoding="ascii", errors="replace") as command:
                for line in islice(command, 40):
                    print(line.rstrip("\r\n"))
        except OSError as error:
            print("qemu.cmd.txt unavailable: %s" % error)

    def sc_unplug(self):
        """a stick unplugged during a read (a file open) and during a write: DOS's
        critical error, Fail, the prompt, the driver and DOS intact; plugged again"""
        c = self.result["checks"]
        s = self.topo["by_role"]["plug"]
        for what, cmd in (("read", "COPY /B %s:\\S8M.BIN NUL"), ("write", "COPY C:\\RDCU\\F8M.BIN %s:\\W8M.BIN")):
            before = len(self.log_e9())
            ls = self.plug("plug")
            self.uas_probe(before, what + " plug")
            c["%s: the stick got a letter" % what] = bool(ls)
            if not ls:
                return
            if len(s.get("scsi", ())) == 2:
                luns = self.uas_identify_luns(before, what + ": ", critical_ok=what == "write")
                if luns is None:
                    return
                P = luns[0]["letter"]
            else:
                P = ls[0]
            type_text(self.q, "CLS\n")
            time.sleep(1)
            baseline = screen_text(self.q, os.path.join(self.dir, "unplug-%s-before.vga" % what))
            self.result.setdefault("unplug_before", {})[what] = baseline
            trace_start = len(self.unplug_trace())
            type_text(self.q, cmd % P)
            before = len(self.log_e9())
            # Avoid type_text's inter-key delay after starting the copy.
            self.q.keys("ret")
            pending = self.unplug_pending_io(s, what, trace_start, baseline)
            c["%s: target LUN 0 I/O pending at deletion" % what] = pending
            if not pending:
                return
            t0 = time.time()
            crit = 0
            back = False
            while time.time() - t0 < 240:
                txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
                rows = [r for r in txt if r.strip()]
                if rows and re.search(CRITICAL, rows[-1], re.I):
                    crit += 1
                    self.shot("unplug-%s-critical-%d" % (what, crit))
                    type_text(self.q, "F")
                    time.sleep(2)
                    continue
                if rows and rows[-1].rstrip().endswith(">") and time.time() - t0 > 2:
                    # the prompt, and still the prompt 3 s later with no critical error between
                    time.sleep(3)
                    rows2 = [r for r in screen_text(self.q, os.path.join(self.dir, "poll.vga")) if r.strip()]
                    if rows2 and rows2[-1].rstrip().endswith(">") and \
                            not re.search(CRITICAL, rows2[-1], re.I):
                        back = True
                        break
                    continue
                time.sleep(0.3)
            self.shot("unplug-%s-after" % what)
            self.result.setdefault("unplug", {})[what] = dict(critical=crit, prompt=back,
                                                              seconds=round(time.time() - t0, 1))
            c["%s: unplugged, DOS's critical error" % what] = crit > 0
            c["%s: Fail, the prompt back" % what] = back
            c["%s: the disk seen gone" % what] = "the disk is gone" in self.log_e9()[before:]
            if what == "read":
                type_text(self.q, "C:\n")
                time.sleep(1)
            # DOS writes back its buffers of the stick at the next command and meets the stick
            # gone (its critical error, answered F); the command after that is the check
            self.cmd5("DIR C:\\RDCU", [], "%s: DOS's buffers of the stick" % what, critical_ok=True)
            self.cmd5("DIR C:\\RDCU", ["RDCUDOS"], "%s: DOS intact" % what)
        # plugged again: the letter and the stick read
        before = len(self.log_e9())
        ls = self.plug("plug")
        self.uas_probe(before, "final replug")
        if len(s.get("scsi", ())) == 2:
            P = self.uas_lun_io(before, critical_ok=True)
        else:
            P = ls[0] if ls else None
        c["plugged again: a letter"] = P is not None
        if P:
            # DOS's buffers of the failed write meet the changed medium first: its "Invalid disk
            # change" answered F is the expected path, kept in the result
            self.cmd5("DIR %s:" % P, ["PLUG     TXT"], "plugged again: dir", critical_ok=True)
            self.cmd5("COPY %s:\\S64K.BIN C:\\RDCU\\T64K.BIN" % P, ["copied|=>>"], "plugged again: read 64K")
            self.cmd5("FC /B C:\\RDCU\\F64K.BIN C:\\RDCU\\T64K.BIN", ["no differences"],
                      "plugged again: read 64K compared")

    def scandisk(self, P):
        """SCANDISK /CHECKONLY from C:\\RDCU\\SD.BAT, which prints its exit code's class after it
        (SD.EXIT.ZERO or SD.EXIT.NONZERO): on C: first, the IDE disk's FAT32 volume through the
        BIOS (the measure), then on the stick P; a screen that stays the same for 9 s (a box or
        the summary waiting) kept as a screendump and answered X (Exit), each answer counted"""
        c = self.result["checks"]
        for L, tag in (("C", "fat32 scandisk C: (the measure)"), (P, "fat32 scandisk")):
            type_text(self.q, "CLS\n")
            time.sleep(1.0)
            type_text(self.q, "C:\\RDCU\\SD %s\n" % L)
            t0, out, last, same, answers = time.time(), None, None, 0, 0
            while time.time() - t0 < 900:
                time.sleep(3)
                txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
                joined = "\n".join(txt)
                if "SD.EXIT.ZERO" in joined or "SD.EXIT.NONZERO" in joined:
                    out = "SD.EXIT.ZERO" in joined
                    break
                same = same + 1 if joined == last else 0
                last = joined
                if same >= 3 and answers < 6:
                    answers += 1
                    self.shot("%s waits %d" % (tag, answers))
                    if "Log file generated" in joined:
                        # its log, page by page, then OK
                        for k in range(3):
                            self.q.keys("pgdn")
                            time.sleep(2)
                            self.shot("%s log %d" % (tag, k + 2))
                        self.q.keys("ret")
                    elif "View Log" in joined and answers == 1:
                        type_text(self.q, "v")
                    else:
                        type_text(self.q, "x")
                    same = 0
            self.result.setdefault("times", {})[tag] = round(time.time() - t0, 1)
            self.result.setdefault("scandisk_answers", {})[tag] = answers
            self.shot(tag)
            c["%s: ended" % tag] = out is not None
            c["%s: exit code 0" % tag] = out is True

    def startup_menu(self):
        """Windows ME's start disk, as its CD carries it, first shows its boot sector's menu
        (1. Boot from Hard Disk, the default after a few seconds; 2. Boot from CD-ROM); 2 starts
        MS-DOS 8.0 from the floppy"""
        t0 = time.time()
        while time.time() - t0 < 60:
            txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            if any("Boot from CD-ROM" in r for r in txt):
                type_text(self.q, "2")
                self.result["checks"]["the start disk's menu answered 2"] = True
                time.sleep(1)
                self.shot("startup menu answered")
                return
            if self.proc.poll() is not None:
                break
            time.sleep(0.2)
        self.result["checks"]["the start disk's menu answered 2"] = False

    def sc_format32(self):
        """FORMAT of a FAT32 stick of 64 MB plugged in after loading (MS-DOS 7.1 and 8.0),
        as sc_format; the volume's boot sector read on the host after QEMU has closed it; on
        MS-DOS 7.1 SCANDISK of the volume FORMAT made and the driver wrote"""
        self.sc_format()
        P = self.result.get("plug_letter")
        if P and self.a.system == "msdos71":
            self.scandisk(P)

    def sc_format(self):
        """FORMAT of a stick plugged in after loading, answered as it asks; then a
        file written and read back"""
        c = self.result["checks"]
        ls = self.plug("plug")
        c["the stick got a letter"] = bool(ls)
        if not ls:
            return
        P = ls[0]
        self.result["plug_letter"] = P
        type_text(self.q, "CLS\n")
        time.sleep(1)
        type_text(self.q, "FORMAT %s:\n" % P)
        t0 = time.time()
        answered = []
        done = False
        while time.time() - t0 < 900:
            txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            rows = [r for r in txt if r.strip()]
            last = rows[-1].lower() if rows else ""     # the line the cursor is on
            if re.search(CRITICAL, last, re.I):
                answered.append("F")
                self.shot("format-critical-%d" % len(answered))
                type_text(self.q, "F")
            elif "(yes/no)" in last:                    # FreeDOS's FORMAT wants the word
                answered.append("YES")
                type_text(self.q, "YES\n")
            elif "(y/n)" in last and "another" in last:
                answered.append("N")
                type_text(self.q, "N\n")
            elif "(y/n)" in last or "proceed" in last:
                answered.append("Y")
                type_text(self.q, "Y\n")
            elif "press enter" in last or "and press" in last:
                answered.append("enter")
                type_text(self.q, "\n")
            elif "volume label" in last and not rows[-1].rstrip().endswith(">"):
                answered.append("label")
                type_text(self.q, "\n")
            elif rows and rows[-1].rstrip().endswith(">") and time.time() - t0 > 5:
                done = True
                break
            else:
                time.sleep(0.5)
                continue
            time.sleep(2)
        shot = self.shot("format")
        self.result["format"] = dict(answers=answered, seconds=round(time.time() - t0, 1), done=done,
                                     screen=[r for r in shot if r.strip()][-14:])
        c["FORMAT ended at the prompt"] = done and "F" not in answered
        c["FORMAT complete"] = any("complete" in r.lower() for r in shot)
        self.cmd5("DIR %s:" % P, ["file|bytes"], "format dir")
        self.cmd5("COPY C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % P, ["copied|=>>"], "format write 64K")
        self.cmd5("FC /B C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % P, ["no differences"], "format write 64K compared")
        self.written.add("plug W64K.BIN")
        self.cmd5("CHKDSK %s:" % P, ["bytes|total"], "format chkdsk", 180)

    def part2(self):
        """The work sequence: the command typed while the sequence waits 1 s."""
        e9 = self.log_e9()
        n = e9.count("core: work: round")
        # wait for the next round's 1 s wait to begin, then type VER at once
        before = e9.count("sleep 1000 ms: begins")
        ok = self.wait_e9("sleep 1000 ms: begins", before + 1, 90)
        self.result["checks"]["a 1 s wait began at the prompt"] = ok
        if not ok:
            return
        t_type = time.time()
        type_text(self.q, "VER\n")
        txt = None
        seen = False
        while time.time() - t_type < 5:
            txt = screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            if any(("version" in r.lower()) for r in txt[-8:]):
                seen = True
                break
            time.sleep(0.05)
        t_seen = time.time() - t_type
        ended = self.log_e9().count("sleep 1000 ms: ended")
        self.shot("ver-during-wait")
        self.result["part2"] = {"ver_output_seen_s": round(t_seen, 3), "ver_seen": seen,
                                "wait_ended_count_when_seen": ended, "rounds_before": n}
        self.result["checks"]["VER answered while waiting"] = seen
        done = self.wait_e9("sleep 1000 ms: ended", before + 1, 30)
        self.result["checks"]["the 1 s wait ended"] = done
        self.wait_e9("core: work: round", n + 1, 60)


UAS_UNPLUG_ATTEMPTS = 8
UAS_UNPLUG_EVENTS = ("usb_uas_command", "usb_uas_read_ready", "usb_uas_write_ready",
                     "usb_uas_scsi_complete", "usb_uas_reset", "qmp_enter_device_del",
                     "qmp_enter_qom_set", "usb_port_detach",
                     "usb_msd_cmd_submit", "usb_msd_cmd_complete", "usb_msd_cmd_cancel", "usb_msd_reset",
                     "scsi_disk_new_request")


def unplug_trace_args(args, run_dir):
    if args.part == 5 and args.scenario == "unplug":
        return [item for event in UAS_UNPLUG_EVENTS for item in ("-trace", event)] + [
            "-D", os.path.join(run_dir, "uas-unplug.trace")]
    return []


def unplug_copy_ranges(path):
    """Half-open LBA extents for S8M.BIN and the new W8M.BIN's data."""
    with PyFatFS(path, offset=63 * 512, read_only=True) as volume:
        fat = volume.fs
        bpb = fat.bpb_header
        assert bpb["BPB_BytsPerSec"] == 512 and not volume.exists("/W8M.BIN")
        sectors = bpb["BPB_SecPerClus"]
        total = bpb["BPB_TotSec16"] or bpb["BPB_TotSec32"]
        clusters = (total - fat.first_data_sector) // sectors

        def extents(numbers):
            runs = []
            for cluster in numbers:
                start = 63 + fat.get_data_cluster_address(cluster) // 512
                if runs and runs[-1][1] == start:
                    runs[-1] = runs[-1][0], start + sectors
                else:
                    runs.append((start, start + sectors))
            return runs

        source = fat.root_dir.get_entry("S8M.BIN")
        return dict(read=extents(sorted(fat.get_cluster_chain(source.get_cluster()))),
                    write=extents(cluster for cluster in range(2, clusters + 2) if fat.fat[cluster] == 0))


def pending_storage_io(trace, direction, ranges, device=None, port=None, bot=False, observation=None,
                       min_blocks=1, streams=False):
    """Match the one USB disk's LUN 0 CDB to each transport submission."""
    commands = {}
    pending = set()
    unplug_pending = set()
    unplug_seen = False
    detached = False
    electrical = not bot and direction == "write"
    completed = set()
    matched = set()
    read_ready = set()

    def verdict(proven, at_detach=frozenset()):
        if observation is not None:
            observation.update(pending=pending, completed=completed, matched=matched,
                               detached=detached, at_detach=at_detach, read_ready=read_ready)
        return proven

    submit = None
    opcode = 0x28 if direction == "read" else 0x2A
    for index, line in enumerate(trace.splitlines()):
        if device is not None:
            # Electrical detach precedes device_del. Take the snapshot at the
            # QOM request so cleanup cannot prove that the write was pending.
            delete = ("qmp_enter_device_del" in line and
                      re.search(r'"id"\s*:\s*"' + re.escape(device) + r'"', line))
            if electrical:
                if delete:
                    unplug_seen = False
                _, marker, args = line.partition("qmp_enter_qom_set ")
                unplug = (marker and
                          re.search(r'"path"\s*:\s*"/machine/peripheral/' + re.escape(device) + r'"', args) and
                          re.search(r'"property"\s*:\s*"attached"', args) and
                          re.search(r'"value"\s*:\s*false\b', args))
            else:
                unplug = delete
            if unplug:
                unplug_pending = pending.copy()
                unplug_seen = True
        if unplug_seen and re.search(r"usb_port_detach bus \d+, port " + re.escape(port) + r"\s*$", line):
            detached = True
            at_detach = pending & unplug_pending
            return verdict(bool(at_detach), at_detach)
        cdb = re.search(r"scsi_disk_new_request Command: lun=0 tag=(0x[0-9a-f]+) data="
                        r"([0-9a-f]{2}(?: [0-9a-f]{2})*)\s*$", line, re.I)
        if cdb and submit is not None and int(cdb[1], 16) == submit[1]:
            data = bytes.fromhex(cdb[2])
            if len(data) == 10 and data[0] == opcode:
                lba = int.from_bytes(data[2:6], "big")
                blocks = int.from_bytes(data[7:9], "big")
                if blocks >= min_blocks and any(lo <= lba and lba + blocks <= hi for lo, hi in ranges):
                    if bot:
                        commands[submit[:2]] = submit
                        pending.add(submit)
                        matched.add(submit)
                    else:
                        request = (*submit, index)
                        commands[submit] = request
                        matched.add(request)
                        # A read can already be waiting for its backend; a
                        # write over streams has no WRITE READY to wait for.
                        if not electrical or streams:
                            pending.add(request)
            submit = None
        if bot:
            cbw = re.search(r"usb_msd_cmd_submit lun (\d+), tag (0x[0-9a-f]+), flags (0x[0-9a-f]+)", line, re.I)
            if cbw:
                key = None, int(cbw[2], 16)
                request = commands.pop(key, None)
                pending.discard(request)
                unplug_pending.discard(request)
                submit = ((*key, index) if cbw[1] == "0"
                          and bool(int(cbw[3], 16) & 0x80) == (direction == "read") else None)
            retired = re.search(r"usb_msd_cmd_(?:complete|cancel) .*?tag (0x[0-9a-f]+)", line, re.I)
            if retired:
                key = None, int(retired[1], 16)
                request = commands.pop(key, None)
                if request in pending:
                    completed.add(request)
                pending.discard(request)
                unplug_pending.discard(request)
                if submit is not None and submit[:2] == key:
                    submit = None
            if "usb_msd_reset" in line:
                commands.clear()
                pending.clear()
                unplug_pending.clear()
                submit = None
            continue
        event = re.search(r"usb_uas_(\w+) dev (\d+)(?:, tag (0x[0-9a-f]+))?", line, re.I)
        if event is None:
            continue
        name, addr, tag = event.groups()
        key = addr, int(tag, 16) if tag is not None else None
        if name in ("command", "scsi_complete"):
            request = commands.pop(key, None)
            if request is not None:
                if name == "scsi_complete":
                    completed.add(request)
                pending.discard(request)
                unplug_pending.discard(request)
            if name == "command":
                submit = key if re.search(r", lun 0,", line) else None
            elif submit == key:
                submit = None
        elif name == "read_ready" and direction == "read" and key in commands:
            read_ready.add(commands[key])
        elif name == "write_ready" and electrical and key in commands:
            pending.add(commands[key])
        elif name == "reset":
            commands = {key: request for key, request in commands.items() if key[0] != addr}
            pending = {key for key in pending if key[0] != addr}
            unplug_pending = {key for key in unplug_pending if key[0] != addr}
            if submit is not None and submit[0] == addr:
                submit = None
    return verdict(device is None and bool(pending))


def copy_active(screen):
    """Require a COPY echo with no returned prompt or completion."""
    if any(re.search(r"\b(?:file\(s\)|files?) copied\b", row, re.I) for row in screen):
        return False
    for index, row in enumerate(screen):
        prompt = DOS_PROMPT.match(row)
        if prompt is not None and re.match(r"\s*COPY\s", row[prompt.end():], re.I):
            return not any(DOS_PROMPT.match(line) for line in screen[index + 1:])
    return False


def copy_ended(screen, seen_copy):
    rows = [row for row in screen if row.strip()]
    if not rows:
        return False
    # A prompt showing the COPY command itself is still a running copy.
    return bool(re.search(CRITICAL, rows[-1], re.I) or (seen_copy and rows[-1].rstrip().endswith(">")) or
                any(re.search(r"\b(?:file\(s\)|files?) copied\b", row, re.I) for row in rows))


UAS_UNPLUG_CHUNK = 4096
UAS_UNPLUG_MIN_WRITE_BLOCKS = 32
UAS_BPS_DEFAULT = 131072
UAS_BPS_RANGE = range(65536, 1048577)
UAS_BPS_WRITE_DEFAULT = 32768
UAS_BPS_WRITE_RANGE = range(32768, 1048577)


def stick_drive_args(stick):
    drive, image = stick["drive"], stick["img"]
    if "uas_bps" not in stick:
        return ["-drive", "if=none,id=%s,format=raw,file=%s" % (drive, image)]
    # The throttle can admit a whole first request after idle. Split above it
    # so even that guest write must wait for its later chunks.
    return ["-object", "throttle-group,id=uas-unplug,x-bps-read=%d,x-bps-write=%d"
            ",x-bps-read-max=0,x-bps-write-max=0" %
            (stick["uas_bps"], stick.get("uas_bps_write", UAS_BPS_WRITE_DEFAULT)),
            "-blockdev", json.dumps({"driver": "file", "filename": image,
                                      "node-name": drive + "-file", "cache": {"direct": True}}),
            "-blockdev", "driver=raw,node-name=%s-raw,file=%s-file" % (drive, drive),
            "-blockdev", "driver=throttle,node-name=%s-rate,throttle-group=uas-unplug,file=%s-raw" % (drive, drive),
            "-blockdev", "driver=blkdebug,node-name=%s,image=%s-rate,max-transfer=%d" %
            (drive, drive, UAS_UNPLUG_CHUNK)]


def storage_devices(stick):
    driver, *props = stick["qdev"].split(",")
    devices = [dict(driver=driver, **dict(p.split("=", 1) for p in props))]
    if not stick.get("auto_lun"):
        devices.extend(dict(disk, driver="scsi-hd") for disk in stick["scsi"])
    return devices


def add_storage_devices(q, devices, restore=None):
    bridge = devices[0]
    added = False
    try:
        for device in devices:
            try:
                q.cmd("device_add", **device)
            except RuntimeError:
                if restore is None or not restore(device):
                    raise
                q.cmd("device_add", **device)
            added = True
        if bridge["driver"] != "usb-storage":
            q.cmd("qom-set", path="/machine/peripheral/" + bridge["id"],
                  property="attached", value=True)
    except RuntimeError:
        if added:
            q.cmd("device_del", id=bridge["id"])
        raise


def scsi_stick(stick, driver, luns):
    """Describe the USB SCSI bridge and its LUNs for the run."""
    auto_lun = driver == "usb-uas-storejet"
    if auto_lun and luns != 1:
        raise SystemExit("usb-uas-storejet creates one LUN and requires --uas-luns 1")
    stick["qdev"] = "%s,id=%s,bus=hc0.0,port=%s" % (driver, stick["id"], stick["port"])
    if auto_lun:
        stick["qdev"] += ",drive=" + stick["drive"]
        stick["auto_lun"] = True
    stick["scsi"] = [dict(id="%s-lun%d" % (stick["id"], lun), bus=stick["id"] + ".0",
                          channel=0, **{"scsi-id": 0}, lun=lun,
                          drive=stick["drive"] + ("1" if lun else ""))
                     for lun in range(luns)]


def ich9_controllers():
    return ["ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on",
            "ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on",
            "ich9-usb-uhci2,masterbus=hc0.0,firstport=2,addr=1d.1,multifunction=on",
            "ich9-usb-uhci3,masterbus=hc0.0,firstport=4,addr=1d.2,multifunction=on"]


def topology5(a):
    """The fourth milestone's controllers and sticks for --hc and --scenario:
    the -device strings of the sticks present at boot (SeaBIOS gives them drive
    numbers after the IDE disk), and of the stick plugged in after the driver
    loaded, behind a hub where the controller takes one (EHCI alone does not)."""
    ctl, hub = [], None
    if a.hc == "uhci":
        ctl = ["piix3-usb-uhci,id=hc0"]
        roots, hub = ["1", "2"], "2"
    elif a.hc == "ohci":
        ctl = ["pci-ohci,id=hc0"]
        roots, hub = ["1", "2", "3"], "2"
    elif a.hc == "ehci":
        ctl = ["usb-ehci,id=hc0"]
        roots = ["1", "2", "3", "4"]
    elif a.hc == "ich9":
        ctl = ich9_controllers()
        roots, hub = ["1", "3", "4"], "2"
    elif a.hc in ("xhci", "nec"):
        # the interim xHCI core (section 4.6), 6 USB 2.0 and 4 USB 3.0 ports: QEMU
        # port 1 is a USB 3.0 port, a stick there SuperSpeed (root port 1); port 5
        # a USB 2.0 port, a stick there high speed (root port 9); no hub, so that
        # the stick plugged in after loading is at high speed
        model = "nec-usb-xhci" if a.hc == "nec" else "qemu-xhci"
        ctl = ["%s,id=hc0,p2=6,p3=4" % model]
        if getattr(a, "uas_refused", False):
            ctl[0] += ",streams=off"        # a controller with no streams
        roots = ["1", "5"]
    at_boot, sticks = [], []
    sc = a.scenario
    if getattr(a, "uas_speed", None):
        if a.hc not in ("ehci", "xhci", "uhci", "ohci") or sc not in ("main", "unplug"):
            raise SystemExit("UAS fixtures use part 5 main or unplug with one controller")
        speeds = {"ehci": ("high",), "xhci": ("high", "super"), "uhci": ("full",), "ohci": ("full",)}
        if a.uas_speed not in speeds[a.hc]:
            raise SystemExit("No requested USB speed on this controller")
        port = "5" if a.hc == "xhci" and a.uas_speed == "high" else "1"
        if sc == "main":
            roots = ["2" if port == "1" else "1", port]
            hub = None
        else:
            roots = [port]
    # the sticks: (drive id, role, at boot, port, MB, FAT32)
    if sc == "main":
        plan = [("sb", "bios", True, roots[0], 32, False),
                # not the BIOS stick's size, in whole cylinders: at SuperSpeed that keeps a drive with
                # both alternates on Bulk-Only (record 0046, section 9.4)
                ("sp", "plug", False, (hub + ".1") if hub else roots[1],
                 40 if a.uas_speed == "super" else 32, False)]
    elif sc == "twin":
        plan = [("sa", "twina", True, roots[0], 32, False), ("sc", "twinb", True, roots[1], 32, False)]
    elif sc == "fat32":
        plan = [("sp", "plug", False, roots[1] if not hub else hub + ".1", 64, True)]
    elif sc in ("unplug", "format"):
        plan = [("sp", "plug", False, roots[0], 32, False)]
    elif sc == "format32":
        plan = [("sp", "plug", False, roots[0], 64, True)]
    else:
        raise SystemExit("hostrun.py: no scenario %s" % sc)
    bootindex = 9
    for drive, role, boot, port, mb, f32 in plan:
        s = dict(drive=drive, role=role, boot=boot, port=port, mb=mb, fat32=f32, id="dev" + drive)
        s["qdev"] = "usb-storage,id=%s,drive=%s,bus=hc0.0,port=%s" % (s["id"], drive, port)
        if boot:
            s["qdev"] += ",bootindex=%d" % bootindex
            bootindex += 1
        if role == "plug" and getattr(a, "uas_speed", None):
            scsi_stick(s, a.uas_model, a.uas_luns)
            if sc == "unplug" and a.uas_speed == "high" and not s.get("auto_lun"):
                s["uas_bps"] = getattr(a, "uas_bps", UAS_BPS_DEFAULT)
                s["uas_bps_write"] = getattr(a, "uas_bps_write", UAS_BPS_WRITE_DEFAULT)
        sticks.append(s)
    if hub and any("." in s["port"] for s in sticks):
        at_boot.append("usb-hub,id=hub1,bus=hc0.0,port=%s" % hub)
    at_boot += [s["qdev"] for s in sticks if s["boot"]]
    return dict(controllers=ctl, sticks=sticks, at_boot=at_boot, by_role={s["role"]: s for s in sticks})


def topology6(a, rundir):
    """--part 6: one usb-kbd on --hc, on a root port or behind a usb-hub, with
    QEMU's packet capture of it; and device_add's arguments to plug it again"""
    hub = a.hub
    if hub and a.hc == "ehci":
        raise SystemExit("--part 6: usb-ehci alone does not take QEMU's hub; use --hc ich9 --hub")
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        root = "2"
    elif a.hc == "ich9":
        ctl = ich9_controllers()
        root = "1"
    elif a.hc in ("uhci", "ohci", "ehci"):
        ctl = [{"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci"}[a.hc] + ",id=hc0"]
        root = "1"
    else:
        raise SystemExit("--part 6 takes --hc uhci, ohci, ehci, ich9, xhci or nec")
    devs = []
    port = root
    if hub:
        devs.append("usb-hub,id=hub1,bus=hc0.0,port=%s" % root)
        port = root + ".1"
    p1, p2 = os.path.join(rundir, "kbd.pcap"), os.path.join(rundir, "kbd2.pcap")
    devs.append("usb-kbd,id=kbd,bus=hc0.0,port=%s,pcap=%s" % (port, p1))
    return dict(controllers=ctl, devices=devs, pcaps=[p1, p2],
                replug=dict(driver="usb-kbd", id="kbd2", bus="hc0.0", port=port, pcap=p2))


def topology7(a, rundir):
    """--part 7: a usb-kbd and a usb-mouse (or usb-tablet) on --hc, on root
    ports; and device_add's arguments to plug the pointer again"""
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        kp, pp = "2", "3"
    elif a.hc in ("uhci", "ohci", "ehci"):
        ctl = [{"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci"}[a.hc] + ",id=hc0"]
        kp, pp = "1", "2"
    else:
        raise SystemExit("--part 7 takes --hc uhci, ohci, ehci, xhci or nec")
    dev = "usb-tablet" if a.usb == "tablet" else "usb-mouse"
    pcap = os.path.join(rundir, "kbd.pcap")
    devices = ["usb-kbd,id=kbd,bus=hc0.0,port=%s,pcap=%s" % (kp, pcap)]
    if not a.late:
        devices.append("%s,id=ptr,bus=hc0.0,port=%s" % (dev, pp))
    return dict(controllers=ctl, pcaps=[pcap], devices=devices,
                replug=dict(driver=dev, id="ptr2", bus="hc0.0", port=pp))


def topology(a):
    """QEMU's controllers and devices for --hc: their -device strings, each
    device's place (its root port and hub ports, as the image's lines give it)
    and the controller types its line may name"""
    kb_disp = ",display=vga1" if a.bind else ""
    ctl, devs, types = [], [], []
    if a.hc == "uhci":
        ctl = ["piix3-usb-uhci,id=hc0"]
        types = ["UHCI"]
        kb, hub, st = ("hc0.0", "1", ["UHCI"]), ("hc0.0", "2", ["UHCI"]), ("hc0.0", "2.2", ["UHCI"])
    elif a.hc == "ohci":
        ctl = ["pci-ohci,id=hc0"]
        types = ["OHCI"]
        kb, hub, st = ("hc0.0", "1", ["OHCI"]), ("hc0.0", "2", ["OHCI"]), ("hc0.0", "3", ["OHCI"])
    elif a.hc == "ehci":
        ctl = ["usb-ehci,id=hc0"]
        types = ["EHCI"]
        kb, hub, st = ("hc0.0", "1", ["EHCI"]), None, ("hc0.0", "3", ["EHCI"])
    elif a.hc == "ich9":
        ctl = ich9_controllers()
        types = ["EHCI", "UHCI"]
        # full-speed devices go to the companion of their port: ports 1 and 2 are
        # the first companion's 1 and 2; the stick stays on EHCI's port 3
        kb, hub, st = ("hc0.0", "1", ["UHCI", "EHCI"]), ("hc0.0", "2", ["UHCI", "EHCI"]), ("hc0.0", "3", ["EHCI"])
    elif a.hc == "uhci+ohci":
        ctl = ["piix3-usb-uhci,id=hc0", "pci-ohci,id=hc1"]
        types = ["UHCI", "OHCI"]
        kb, hub, st = ("hc0.0", "1", ["UHCI"]), ("hc1.0", "1", ["OHCI"]), ("hc1.0", "2", ["OHCI"])
    elif a.hc in ("xhci", "nec", "xhci+uhci", "xhci+ich9"):
        return xhci_topology(a, kb_disp)
    devs.append(dict(role="keyboard", id="kbd", qdev="usb-kbd,id=kbd,bus=%s,port=%s%s" % (kb[0], kb[1], kb_disp),
                     path=kb[1], hcs=kb[2]))
    if hub is not None:
        devs.append(dict(role="hub", id="hub1", qdev="usb-hub,id=hub1,bus=%s,port=%s" % (hub[0], hub[1]),
                         path=hub[1], hcs=hub[2]))
        mpath = hub[1] + ".1"
        if a.chain:
            devs.append(dict(role="hub2", id="hub2", qdev="usb-hub,id=hub2,bus=%s,port=%s" % (hub[0], mpath),
                             path=mpath, hcs=hub[2]))
            mpath = mpath + ".1"
        devs.append(dict(role="mouse", id="mouse", qdev="usb-mouse,id=mouse,bus=%s,port=%s" % (hub[0], mpath),
                         path=mpath, hcs=hub[2]))
    else:
        devs.append(dict(role="mouse", id="mouse", qdev="usb-mouse,id=mouse,bus=hc0.0,port=2", path="2", hcs=kb[2]))
    devs.append(dict(role="stick", id="stickdev",
                     qdev="usb-storage,id=stickdev,drive=stick,bus=%s,port=%s,bootindex=9" % (st[0], st[1]),
                     path=st[1], hcs=st[2]))
    return dict(controllers=ctl, devices=devs, types=types, by_role={d["role"]: d for d in devs},
                stick_high="EHCI" in st[2] and len(st[2]) == 1)


def xhci_topology(a, kb_disp):
    """xHCI configurations (record 0002, section 4.6): QEMU port n of the
    xHCI is root port n for a SuperSpeed device when n <= p3, else p3 + n"""
    model = "nec-usb-xhci" if a.hc == "nec" else "qemu-xhci"
    ctl = ["%s,id=xh,p2=6,p3=4" % model]
    types = ["xHCI"]
    if a.hc == "xhci+ich9":
        ctl.extend(ich9_controllers())
        types.extend(["EHCI", "UHCI"])
    devs = []
    if a.hc == "xhci+uhci":
        ctl.append("piix3-usb-uhci,id=hc0")
        types.append("UHCI")
        devs.append(dict(role="keyboard", id="kbd", qdev="usb-kbd,id=kbd,bus=hc0.0,port=1%s" % kb_disp,
                         path="1", hcs=["UHCI"]))
    else:
        devs.append(dict(role="keyboard", id="kbd", qdev="usb-kbd,id=kbd,bus=xh.0,port=2%s" % kb_disp,
                         path="6", hcs=["xHCI"], speed="high"))
    devs.append(dict(role="hub", id="hub1", qdev="usb-hub,id=hub1,bus=xh.0,port=3", path="7", hcs=["xHCI"]))
    devs.append(dict(role="mouse", id="mouse", qdev="usb-mouse,id=mouse,bus=xh.0,port=3.1", path="7.1",
                     hcs=["xHCI"], speed="full"))
    devs.append(dict(role="stick", id="stickdev", qdev="usb-storage,id=stickdev,drive=stick,bus=xh.0,port=1,bootindex=9",
                     path="1", hcs=["xHCI"], speed="super"))
    devs.append(dict(role="stick2", id="stick2dev", qdev="usb-storage,id=stick2dev,drive=stick2,bus=xh.0,port=5",
                     path="9", hcs=["xHCI"], speed="high"))
    return dict(controllers=ctl, devices=devs, types=types, by_role={d["role"]: d for d in devs},
                stick_high=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=sorted(SYSTEMS))
    ap.add_argument("--mem", required=True, choices=["raw", "vcpi", "high", "novcpi"])
    ap.add_argument("--no-dos-high", action="store_true", help="keep DOS in conventional memory (keep UMBs with a memory manager)")
    ap.add_argument("--marks", action="store_true", help="part 5 main: load MARK1.SYS and MARK2.SYS around RDCUDOS.SYS")
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--port", type=int, default=4810)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--part", type=int, default=1)
    ap.add_argument("--usb", default="kbd", choices=["kbd", "mouse", "tablet"])
    ap.add_argument("--bind", dest="bind", action="store_true", default=True)
    ap.add_argument("--no-bind", dest="bind", action="store_false")
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "ich9", "uhci+ohci", "xhci", "nec",
                                                     "xhci+uhci", "xhci+ich9"])
    ap.add_argument("--chain", action="store_true")
    ap.add_argument("--bios-disk", action="store_true")
    ap.add_argument("--no-driver", action="store_true")
    ap.add_argument("--scenario", default="main", choices=["main", "twin", "fat32", "unplug", "format", "format32"])
    ap.add_argument("--floppy", default="", help="--system msdos80: the start floppy's image (copied; only read)")
    ap.add_argument("--slots", type=int, default=0, help="part 5: RDCUDOS.SYS /R:n")
    ap.add_argument("--fc8m", action="store_true", help="part 5: FC /B of the 8 MB files in the guest too")
    ap.add_argument("--hub", action="store_true", help="part 6: the keyboard behind a usb-hub")
    ap.add_argument("--ctmouse", default="", help="part 7: a DOS mouse driver's file (CuteMouse) to copy in and load")
    ap.add_argument("--winusb", default="",
                    help="part 7: a folder with WINUSB 1.2's WINUSB.SYS and WINUCORE.BIN, loaded in place of this "
                         "repository's driver, for the comparison")
    ap.add_argument("--late", action="store_true",
                    help="part 7: the pointer plugged in after the guest's prompt, not present at boot")
    ap.add_argument("--nasm", default="", help="NASM for the guest probes (else the environment variable NASM)")
    ap.add_argument("--trace-kbc", action="store_true",
                    help="part 6: QEMU's trace of the keyboard controller's ports into kbc.trace, and SeaBIOS's log into seabios.log")
    ap.add_argument("--smm", default="auto", choices=["auto", "on", "off"],
                    help="QEMU's system management mode: auto, off for an xHCI with a USB keyboard, mouse or "
                         "tablet from boot; on, the machine as it is; off, never")
    ap.add_argument("--unplug-after", type=float, default=0,
                    help="part 5, scenario unplug: minimum delay before deleting a device with pending I/O")
    ap.add_argument("--uas-speed", choices=["full", "high", "super"],
                    help="part 5: attach the hot-plug target through a USB SCSI bridge at this speed")
    ap.add_argument("--uas-model", default="usb-uas", help="QEMU USB SCSI bridge model")
    ap.add_argument("--uas-bps", type=int, default=UAS_BPS_DEFAULT, metavar="65536-1048576",
                    help="UAS unplug LUN 0: cap read bytes per second (default %(default)s)")
    ap.add_argument("--uas-bps-write", type=int, default=UAS_BPS_WRITE_DEFAULT, metavar="32768-1048576",
                    help="UAS unplug LUN 0: cap write bytes per second (default %(default)s)")
    ap.add_argument("--uas-luns", type=int, choices=[1, 2], default=1)
    ap.add_argument("--uas-refused", action="store_true", help="part 5: expect the UAS-only SuperSpeed disk to stay unbound")
    a = ap.parse_args()
    if a.marks and (a.part != 5 or a.scenario != "main" or a.no_driver or a.winusb):
        ap.error("--marks requires --part 5 --scenario main with RDCUDOS.SYS loaded")
    if a.uas_bps not in UAS_BPS_RANGE:
        ap.error("--uas-bps must be between 65536 and 1048576")
    if a.uas_bps_write not in UAS_BPS_WRITE_RANGE:
        ap.error("--uas-bps-write must be between 32768 and 1048576")
    if a.uas_speed and a.part != 5:
        ap.error("--uas-speed requires --part 5")
    if a.uas_model == "usb-uas":
        if a.uas_speed == "full":
            ap.error("usb-uas has no full-speed descriptors. Use --uas-model usb-uas-storejet.")
    if a.uas_model == "usb-uas-storejet":
        if a.uas_luns != 1:
            ap.error("usb-uas-storejet creates one LUN and requires --uas-luns 1")
        if a.uas_refused:
            ap.error("usb-uas-storejet offers Bulk-Only and binds with it. "
                     "Use --uas-model usb-uas with --uas-refused.")
    if a.uas_refused and (a.uas_speed != "super" or a.hc != "xhci"):
        ap.error("--uas-refused requires --hc xhci --uas-speed super")
    r = Run(a)
    r.go()
    print(json.dumps(r.result["checks"], indent=1))
    for line in r.result.get("observed", {}).get("BIOS sector buffer", ()):
        print(line)
    print_failed_to_run(r.result)
    return 0 if all(r.result["checks"].values()) else 1


if __name__ == "__main__":
    sys.exit(main())
