#!/usr/bin/env python3
"""toolrun.py - one reading of the DOS tool, RDCUTRDO.EXE, in QEMU (design record 0012,
section 11).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside this
file), as fnrun.py does: a qcow2 overlay over an installed DOS guest's disk image (only
read; qemu-img beside the QEMU of --qemu) made in the run's folder, RDCUDOS.SYS,
RDCUCORE.BIN, RDCUTRDO.EXE, TOOLTEST.EXE and its expected texts written into it, QEMU
started headless with port E9h captured. The machine (--hc): by default a piix3-usb-uhci
with a usb-kbd on port 1 and a usb-hub on port 2; on the hub's port 1 a usb-storage stick
(32 MB, FAT16) that the BIOS numbers at boot and DOS mounts through the BIOS, on its port 3
a usb-mouse; a second stick (32 MB, FAT16) given to QEMU unplugged. pci-ohci has the same
layout. usb-ehci alone takes no full-speed hub: the keyboard, the stick and the mouse sit on
root ports. qemu-xhci (6 USB 2.0 and 4 USB 3.0 ports, system management mode off) has the
keyboard on QEMU port 2, a hub on 3 with the mouse behind it, the stick on port 1 (SuperSpeed)
and the second stick on port 5 (high speed), as hostrun.py's xHCI readings have them.

The device ids the tool gives are read from the screen (RDCUTRDO /T typed at the first
prompt) and handed to the batch files as parameters, so that the views are taken for the
keyboard, the hub, the stick and the mouse wherever the controller numbered them.

STEP1.BAT (written here) runs the tool's views, each redirected to a file of its own:
the status, /T, /U, /H, /I, /P (the partitions read by RDCU_FN_RAWREAD), /L, /D for the
four devices, /D of ids that are none, /E on the keyboard (not storage), /E on the stick
the BIOS numbered (refused), /E Z: (a letter not the driver's), /C, /?, and TOOLTEST.EXE
on the expected texts; each exit code is written to EL.TXT by IF ERRORLEVEL. Then the
second stick is plugged in through QMP, a file of 64 KB copied to its letter, and
STEP2.BAT runs /E by that letter, /T and /U after it; the stick is then removed through
QMP and /T read again (STEP3.BAT). QEMU is stopped, every file read back from the overlay
and judged here against the machine, and the second stick's image read on the host, the
file compared. Every path is an argument; nothing here names a machine.
Python 3 with pyfatfs.

    python toolrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--expected DIR] [--qemu EXE] [--port N] [--cpu MODEL]
        [--hc uhci|ohci|ehci|xhci] [--cache none|smartdrv|smartdrv-late|lbacache]
        [--mode main|nomsc|nouhci|int2f|win|win95|syncfail|unitfail|unplughold|
         unplug2|flushfail|unitflush] [--winexit FILE]
        [--image FILE] [--api-minor 5|8|9|10|11]

--driver is the build's out/dos (RDCUDOS.SYS, RDCUCORE.BIN, RDCUTRDO.EXE and
test/TOOLTEST.EXE; the test build, out/dos/test, for OHCI); --expected the host test's
texts (default tests/dostool/expected). --cache loads SMARTDRV (MS-DOS) or LBACACHE
(FreeDOS) at the end of the start files; with smartdrv the second stick's letter is
given write caching (SMARTDRV E+) before the file is copied; smartdrv-late loads
SMARTDRV.EXE only after the second stick has its letter. --mode:
  main    the readings above
  nomsc   the driver's line has /NOMSC; the views of STEP1 only, no second stick
  nouhci  the driver's line has /NOUHCI (every controller left, with --hc uhci); the
          views that need no device
  int2f   INT 2Fh taken over by HOOK2F.COM (a program that hooks it and answers nothing,
          the bytes written here), then the tool run
  win     Windows 3.1 in standard mode (--base a disk with Windows in C:\\WINDOWS,
          --winexit WINEXIT.EXE, the baseline's program that ends Windows after n
          seconds): the second stick plugged in first, then STEP1 and STEP2 run in a
          DOS box from WIN.INI's run= (as a batch file), Windows left, the stick removed
  win95   Windows 95 (--system win95, --base an installed Windows 95's disk, whose own
          CONFIG.SYS is kept with RDCUDOS.SYS added at its end and HIMEM.SYS put first
          where it has none): the DOS tool's views run in Windows 95's DOS session
          (record 0012, task 4.1: "the status only ... in a DOS session of Windows 95").
          QEMU runs with -icount shift=2 and -rtc base=localtime as Windows 95 needs, COM1
          to a file. WIN.INI's run= starts W95STEP.BAT once Windows is up; it writes the
          status, /T, /U, /H, /I, /P, /L, /C and /? to files of their own, each exit code to
          EL.TXT, and the marker W95STEP-DONE to COM1; Escape is typed on the PS/2 keyboard
          now and then for Windows' new-device boxes. Then QEMU is stopped and the files
          are read back and kept in result.json. The reading is of what the tool says
          there; no expected text is compared.
The failure paths of a removal (record 0012, section 11, reading 3); those but flushfail need the test build's
image with its RdcUsbTestSyncFail set, given by --image (a reading's own build of the test
image: rdcuos.c with RDCU_TEST_BUILD and RDCU_TEST_SYNCFAIL; rdcuej.c says what it does):
  syncfail    RDCU_TEST_SYNCFAIL 1: the second stick plugged in and a file copied to it, /E
              fails and nothing is stopped: the file read back through the letter and another
              written after it; then a second /E, the stick removed and its image read
  unitfail    RDCU_TEST_SYNCFAIL 4: in place of the second stick a usb-bot with two scsi-hd,
              each with a partition and a file copied to it; /E stops the first unit and fails
              on the second, which is still read and written; /E by the second's letter then
              finishes it, the device removed and both images read
  unplughold  RDCU_TEST_SYNCFAIL 0F01h: the second stick taken out through QMP while the
              first step of /E is held 15 s, and plugged in again after it
  unplug2     RDCU_TEST_SYNCFAIL 0F02h: as unplughold, the second pass's step held
  unitflush   RDCU_TEST_SYNCFAIL 0F03h: the device of two units, its own answer failing: the
              first unit's flush of the second pass failed by QEMU's blkdebug, nothing
              stopped, both units still in use, then /E again. The step is held, not failed,
              and blkdebug put over the image meanwhile, with a block written through it,
              since QEMU passes no flush on to an image with nothing written since the last
              one. Not the second unit: QEMU answers REQUEST SENSE on a unit other than 0
              with LOGICAL UNIT NOT SUPPORTED (issue 0011; flushrun.py reads that
              unit)
  flushfail   the build's own image: as syncfail, the device's own answer failing, its first
              flush failed by QEMU's blkdebug
result.json in the run's folder holds the screens, each file's lines, the exit codes,
the driver's lines of the log that name the interface, and the failures.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
if __name__ != "__main__" or "--self-test" not in sys.argv:
    from hostrun import Qmp, SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files, get_file  # noqa: E402
    from hostrun import screen_text, type_text, make_stick, make_vol, get_vol, gen_data, smm_rule, dos_switches  # noqa: E402

# the views of STEP1: (file, the tool's arguments, the role whose id is the argument or None)
# kbd, hub, stk and mouse are the roles; "50" is an id that is none
VIEWS = [("ST", ""), ("T", "/T"), ("U", "/U"), ("H", "/H"), ("I", "/I"), ("P", "/P"), ("L", "/L"),
         ("D1", "/D %1"), ("D2", "/D %2"), ("D3", "/D %3"), ("D4", "/D %4"), ("D5", "/D 50"), ("D99", "/D 99"),
         ("E1", "/E %1"), ("E3", "/E %3"), ("EZ", "/E Z:"), ("C", "/C"), ("Q", "/?")]

ROLES = [("kbd", "Keyboard", "0627"), ("hub", "Hub", "0409"), ("stk", "Mass storage \\(BOT\\)", "46F4"),
         ("mouse", "Mouse", "0627")]
CTLRE = {"uhci": r"UHCI 8086:7020 at 00:03\.0, IRQ 10, served",
         "ohci": r"OHCI [0-9A-F]{4}:[0-9A-F]{4} at 00:[0-9A-F]{2}\.0, IRQ \d+, served",
         "ehci": r"EHCI [0-9A-F]{4}:[0-9A-F]{4} at 00:[0-9A-F]{2}\.0, IRQ \d+, served",
         "xhci": r"xHCI [0-9A-F]{4}:[0-9A-F]{4} at 00:[0-9A-F]{2}\.0, IRQ \d+, served"}

# the modes of a removal's failure paths; the first need --image
IMAGEMODES = ("syncfail", "unitfail", "unplughold", "unplug2", "unitflush")
FAILMODES = IMAGEMODES + ("flushfail",)
# QEMU's blkdebug: the first flush of an image fails with EIO
BLKDEBUG = ('[inject-error]\nevent = "flush_to_disk"\nstate = "1"\niotype = "flush"\nerrno = "5"\n'
            'once = "on"\nimmediately = "on"\n')

# HOOK2F.COM: INT 2Fh given to a handler that passes every call to the vector it found
# but those with AH from C0h up (the multiplex ids the driver and WINUSB take), which it
# returns with the registers as they came, so that no id answers, as a program that put back
# an older vector would leave it; the program stays resident (INT 27h). Assembled by hand:
#   0100 B8 2F 35         mov ax,352Fh
#   0103 CD 21            int 21h
#   0105 89 1E 25 01      mov [0125h],bx      (the old vector, offset)
#   0109 8C 06 27 01      mov [0127h],es      (the old vector, segment)
#   010D B8 2F 25         mov ax,252Fh
#   0110 BA 1A 01         mov dx,011Ah        (the handler)
#   0113 CD 21            int 21h
#   0115 BA 29 01         mov dx,0129h        (the end of the resident part)
#   0118 CD 27            int 27h
#   011A 80 FC C0         cmp ah,0C0h
#   011D 72 01            jb 0120h
#   011F CF               iret
#   0120 2E FF 2E 25 01   jmp far cs:[0125h]
#   0125 00 00 00 00      the old vector
HOOK2F = bytes([0xB8, 0x2F, 0x35, 0xCD, 0x21, 0x89, 0x1E, 0x25, 0x01, 0x8C, 0x06, 0x27, 0x01,
                0xB8, 0x2F, 0x25, 0xBA, 0x1A, 0x01, 0xCD, 0x21, 0xBA, 0x29, 0x01, 0xCD, 0x27,
                0x80, 0xFC, 0xC0, 0x72, 0x01, 0xCF, 0x2E, 0xFF, 0x2E, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00])


def layout(hc):
    """the controller's -device arguments, the devices (role, -device argument) and the
    second stick's port, for QEMU's bus hc0"""
    sticks = lambda port: "usb-storage,id=stk,drive=stick,bus=hc0.0,port=%s" % port
    if hc in ("uhci", "ohci"):
        ctl = ["piix3-usb-uhci,id=hc0" if hc == "uhci" else "pci-ohci,id=hc0"]
        devs = [("kbd", "usb-kbd,id=kbd,bus=hc0.0,port=1"), ("hub", "usb-hub,id=hub,bus=hc0.0,port=2"),
                ("stk", sticks("2.1")), ("mouse", "usb-mouse,id=mouse,bus=hc0.0,port=2.3")]
        return ctl, devs, "2.2"
    if hc == "ehci":
        return ["usb-ehci,id=hc0"], [("kbd", "usb-kbd,id=kbd,bus=hc0.0,port=1"), ("stk", sticks("2")),
                                      ("mouse", "usb-mouse,id=mouse,bus=hc0.0,port=3")], "4"
    return (["qemu-xhci,id=hc0,p2=6,p3=4"],
            [("kbd", "usb-kbd,id=kbd,bus=hc0.0,port=2"), ("hub", "usb-hub,id=hub,bus=hc0.0,port=3"),
             ("stk", sticks("1")), ("mouse", "usb-mouse,id=mouse,bus=hc0.0,port=3.1")], "5")


def roles_for(hc, devs):
    # Only the xHCI core exposes hubs as devices (record 0002, section 4.47).
    return [role for role, _ in devs if role != "hub" or hc == "xhci"]


def errorlevel_lines(name):
    """batch lines that write NAME and the exit code of the program before them to EL.TXT"""
    return ["IF ERRORLEVEL %d IF NOT ERRORLEVEL %d ECHO %s %d>> C:\\RDCU\\EL.TXT" % (k, k + 1, name, k)
            for k in range(0, 6)]


def bat(lines):
    return ("\r\n".join(["@ECHO OFF"] + lines) + "\r\n").encode("ascii")


def ini_put(text, section, key, value):
    """an INI file's text with key=value in [section], the key replaced where it stands"""
    lines = text.replace("\r\n", "\n").split("\n")
    sec = None
    head = None
    for i, ln in enumerate(lines):
        t = ln.strip()
        if t.startswith("["):
            sec = t.lower()
            if sec == "[%s]" % section.lower():
                head = i
        elif sec == "[%s]" % section.lower() and t.split("=", 1)[0].strip().lower() == key.lower():
            lines[i] = "%s=%s" % (key, value)
            return "\r\n".join(lines)
    if head is None:
        raise SystemExit("no [%s] in the INI file" % section)
    lines.insert(head + 1, "%s=%s" % (key, value))
    return "\r\n".join(lines)


def want(name, lines, pats, fail):
    for p in pats:
        if not any(re.search(p, ln) for ln in lines):
            fail("%s.TXT: no line matching %r" % (name, p))

def exit_codes(lines, want_el, res, fail):
    el = {}
    for ln in lines:
        m = re.match(r"^(\w+) (\d)\s*$", ln)
        if m:
            el[m.group(1)] = int(m.group(2))
    res["exit codes"] = el
    for k, v in want_el.items():
        if el.get(k) != v:
            fail("exit code of %s: %r, wanted %d" % (k, el.get(k), v))

def judge_tree(name, lines, a, roles, ids, fail, extra=None):
    missing = [role for role in roles if role not in ids]
    if missing:
        fail("%s.TXT: missing screen probe IDs for %s" % (name, ", ".join(missing)))
        return
    ctl = CTLRE[a.hc].rsplit(", ", 1)[0]
    ctl = ctl.replace(" ", " controller ", 1)
    ending = re.sub(r"IRQ [^,]+$", "polled", ctl) if a.no_irq else ctl
    want(name, lines, [r"^USB tree \(device id in brackets\)$"], fail)
    if any(re.match(r"^ +Port \d+:", ln) for ln in lines):
        fail("%s.TXT: unexpected standalone port row" % name)
    # Hidden hubs leave their children at depth 1 with their original port numbers.
    # QEMU's xHCI USB 2 ports follow its four USB 3 ports in the driver's view.
    if a.hc == "xhci":
        tree = [("stk", 1, 1), ("kbd", 6, 1), ("hub", 7, 1), ("mouse", 1, 2), ("extra", 9, 1)]
    elif a.hc == "ehci":
        tree = [("kbd", 1, 1), ("stk", 2, 1), ("mouse", 3, 1), ("extra", 4, 1)]
    else:
        # Equal-port siblings are emitted in device slot order.
        siblings = sorted(("kbd", "stk"), key=lambda role: int(ids[role]))
        tree = [(role, 1, 1) for role in siblings] + [("extra", 2, 1), ("mouse", 3, 1)]
    devices = {role: (ids.get(role, "?"), kind, vid, "55AA" if role == "hub" else "0001")
               for role, kind, vid in ROLES if role in roles}
    if a.mode == "nomsc":
        id_, _, vid, pid = devices["stk"]
        devices["stk"] = id_, "no driver", vid, pid
    if extra is not None:
        devices["extra"] = extra, r"Mass storage \(BOT\)", "46F4", "0001"
    pats = [r"^ +" + ending + "$"]
    for role, port, depth in tree:
        if role in devices:
            id_, kind, vid, pid = devices[role]
            pats.append(r"^\[ *%s\]%sPort %d: \[%s\] %s:%s\b" %
                        (re.escape(id_), " " * (1 + 3 * depth), port, kind, vid, pid))
    rows = [ln for ln in lines if ln.startswith("[") or re.match(r"^ +(?:UHCI|OHCI|EHCI|xHCI) controller ", ln)]
    if len(rows) != len(pats) or any(not re.match(pat, row) for pat, row in zip(pats, rows)):
        fail("%s.TXT: unexpected controller or device order, port or depth" % name)
    safe_id = extra if name == "TS" else None
    marked = [ln for ln in lines if "[safe to remove]" in ln]
    if marked and (len(marked) != 1 or safe_id is None or
                   not re.match(r"^\[ *%s\]" % re.escape(safe_id), marked[0])):
        fail("%s.TXT: unexpected safe-removal marker" % name)


def judge(a, roles, ids, letter, text, res, fail):
    expect = lambda name, lines, pats: want(name, lines, pats, fail)  # noqa: E731
    msdos = a.system == "msdos622"
    win = a.mode == "win"
    has_hub = "hub" in roles
    want_el = {"ST": 0, "T": 0, "U": 0, "H": 0, "I": 0, "P": 0, "L": 0, "D1": 0, "D3": 0,
               "D4": 0, "D5": 3, "D99": 3, "E1": 3, "E3": 4, "EZ": 3, "C": 0, "Q": 1, "TT": 0, "ES": 0}
    if has_hub:
        want_el["D2"] = 0
    exit_codes(text("EL"), want_el, res, fail)
    ndev = len(roles) + (1 if win else 0)
    ctl = CTLRE[a.hc]
    if a.no_irq:
        ctl = re.sub(r"IRQ [^,]+,", "polled,", ctl)
    st = text("ST")
    pats = [r"^RDC USB Driver Status \d+(\.\d+){3}$", r"^RDCUDOS \d+(\.\d+){3}$", r"Interface version +0\.%d$" % a.api_minor,
            r"State +serving$", r"Controllers +1 served, 0 not running",
            r"USB devices +%d, of them 1 keyboard\(s\) and 1 pointing device\(s\)" % ndev, ctl,
            r"disk0  USB +QEMU QEMU HARDDISK +31 MB +512-byte sectors  \(also BIOS disk\)"]
    expect("ST", st, pats)
    if not win and any(re.search(r"Port \d+: empty$", ln) for ln in st):
        fail("ST.TXT: the status shows an empty port")
    u = text("U")
    if not win:
        expect("U", u, [r"^Drive letters \(first [D-F]:\)$", r"^  [D-F]:  slot +empty$"])
    h = text("H")
    expect("H", h, [r"^USB controllers on PCI$", r"^  " + ctl + "$", r"^       registers [0-9A-F]{8}$",
                       r"^BIOS disks this driver serves$",
                       r"^  81h  disk0, 31 MB" + (", DOS drives D:$" if msdos else "$")])
    if not msdos:
        expect("H", h, [r"\(the DOS drives mounted from them are not known\)"])
    i = text("I")
    expect("I", i, [r"^USB input devices: 1 keyboard\(s\), 1 pointing device\(s\)$",
                       r"^  \[ *%s\] keyboard" % ids["kbd"], r"^  \[ *%s\] mouse" % ids["mouse"],
                       r"^  Pointer speed:  100 percent$"])
    p = text("P")
    expect("P", p, [r"^disk0: QEMU QEMU HARDDISK, 31 MB$", r"^Partition table: MBR",
                       r"^  1     FAT16, \d+ clusters of", r"^       type 0[46] FAT16"])
    lg = text("L")
    # the image's first lines (core:) are in the ring unless a long run has wrapped it, as Windows' start does
    if len([x for x in lg if re.match(r"^(core|dos|usbnt): ", x)]) < 5 or \
            (not win and not any(x.startswith("core: ") for x in lg)):
        fail("L.TXT: fewer than five of the image's lines")
    if any("\r" in x for x in lg):
        fail("L.TXT: a CR inside a line")
    for d, role in (("D1", "kbd"), ("D2", "hub"), ("D3", "stk"), ("D4", "mouse")):
        if role not in roles:
            continue
        vid = "0x" + dict((r, v) for r, _, v in ROLES)[role]
        x = text(d)
        expect(d, x, [r"^Device descriptor$", r"^  idVendor +" + vid + "$", r"^Configuration descriptor$",
                         r"^Endpoint descriptor$", r"^No BOS descriptor read by the driver\.$", r"^  0000: 12 01"])
        if any("Malformed" in ln or "too short" in ln for ln in x):
            fail("%s.TXT: a descriptor read as malformed" % d)
    expect("D3", text("D3"), [r"bInterfaceClass +0x08 \(Mass Storage\)", r"bInterfaceProtocol +0x50"])
    if has_hub:
        expect("D2", text("D2"), [r"bDeviceClass +0x09 \(Hub\)"])
    for d in ("D5", "D99"):
        expect(d, text(d), [r"^No such device\.$"])
    expect("E1", text("E1"), [r"^Device %s is not a storage device\.$" % ids["kbd"]])
    e3 = text("E3")
    if msdos:
        expect("E3", e3, [r"^Device %s is not stopped: a BIOS disk the driver serves is on it\.$" % ids["stk"]])
    else:
        expect("E3", e3, [r"^Device %s is not stopped: it is a BIOS disk, and DOS's drives on the BIOS disks are "
                             r"not known\.$" % ids["stk"]])
    expect("EZ", text("EZ"), [r"^Z: is not a drive of this driver\.$"])
    expect("C", text("C"), [r"^No USB camera is present\.$"])
    expect("Q", text("Q"), [r"^RDCUTRDO \[/T\]"])
    tt = text("TT")
    expect("TT", tt, [r"^tooltest: \d+ checks, 0 failures$"])
    es = text("ES")
    expect("ES", es, [r"^Device \d+ can be removed safely\.$"])
    m = re.search(r"^Device (\d+) can be removed safely\.$", "\n".join(es), re.M)
    id2 = m.group(1) if m else "?"
    res["the second stick's id"] = id2
    ts = text("TS")
    judge_tree("TS", ts, a, roles, ids, fail, extra=id2)
    expect("TS", ts, [r"^\[ *%s\] +Port \d+: \[Mass storage \(BOT\)\] .*\((FS|HS|SS)\) \[safe to remove\]$" % id2])
    expect("US", text("US"), [r"^  %s:  slot +empty$" % letter])
    # STEP1 runs after the second stick is plugged in for the Windows DOS box.
    for name, lines in (("ST", st), ("T", text("T"))):
        judge_tree(name, lines, a, roles, ids, fail, extra=id2 if win else None)
    tr = text("TR")
    judge_tree("TR", tr, a, roles, ids, fail)
    if any(re.match(r"^\[ *%s\]" % id2, ln) for ln in tr):
        fail("TR.TXT: the removed stick is still in the tree")
    text("UR")
    for n in ("SD1", "SD2", "SD3", "MEMC", "WSTEP", "CP"):
        text(n)
    if a.cache != "none":
        memc = " ".join(res["files"].get("MEMC", []))
        word = "LBACACHE" if a.cache == "lbacache" else "SMARTDRV"
        if a.cache != "smartdrv-late" and word not in memc.upper():
            fail("MEM /C does not list %s" % word)
    if win and "WSTEP done" not in " ".join(res["files"].get("WSTEP", [])):
        fail("the batch file in the DOS box did not finish")


def judge_nomsc(a, roles, ids, text, res, fail):
    """/NOMSC: the stick is seen and described but no disk, no letter, no BIOS disk is served"""
    codes = {"ST": 0, "T": 0, "U": 0, "H": 0, "I": 0, "P": 0, "L": 0, "D1": 0, "D3": 0, "D4": 0,
             "D5": 3, "D99": 3, "E1": 3, "E3": 3, "EZ": 3, "C": 0, "Q": 1, "TT": 0}
    if "hub" in roles:
        codes["D2"] = 0
    exit_codes(text("EL"), codes, res, fail)
    files = {name: text(name) for name in codes}
    for name in ("T", "ST"):
        judge_tree(name, files[name], a, roles, ids, fail)
    if "stk" not in ids:
        return
    expect = lambda name, lines, pats: want(name, lines, pats, fail)  # noqa: E731
    st = files["ST"]
    expect("ST", st, [r"State +serving$", r"Switches +/NOMSC$", r"Controllers +1 served, 0 not running",
                         r"USB devices +%d, of them 1 keyboard\(s\) and 1 pointing device\(s\)$" % len(roles),
                         r"Disks +0, drive letters 2 from E:, CD drives 0", r"^\[ *%s\] +Port \d+: \[no driver\] 46F4:0001"
                         % ids["stk"]])
    if any(re.match(r"^  disk\d", ln) for ln in st):
        fail("ST.TXT: a disk with /NOMSC")
    expect("H", files["H"], [r"^BIOS disks this driver serves$", r"^  none$"])
    expect("U", files["U"], [r"^  E:  slot +empty$", r"^  F:  slot +empty$"])
    expect("D3", files["D3"], [r"bInterfaceClass +0x08 \(Mass Storage\)"])
    expect("E3", files["E3"], [r"^Device %s is not a storage device\.$" % ids["stk"]])
    expect("C", files["C"], [r"^No USB camera is present\.$"])
    expect("TT", files["TT"], [r"^tooltest: \d+ checks, 0 failures$"])


class Tool:
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.run)
        os.makedirs(self.dir, exist_ok=True)
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = {"system": a.system, "cpu": a.cpu, "hc": a.hc, "mode": a.mode, "cache": a.cache,
                    "events": [], "failures": [], "screens": {}, "files": {}}
        self.letter = self.letter2 = ""
        self.drive2 = "st2"
        self.units = a.mode in ("unitfail", "unitflush")        # a device of two logical units
        self.first = a.mode == "unitflush"                      # the first of them fails
        self.hold = {"unplughold": 1, "unplug2": 2}.get(a.mode, 0)      # the step held
        self.proc = None
        self.q = None
        self.t0 = None
        self.n = 0
        self.ctl, self.devs, self.port2 = layout(a.hc)
        self.roles = roles_for(a.hc, self.devs)
        self.ids = {}

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def event(self, what):
        e = {"host_s": round(time.time() - self.t0, 2), "what": what}
        self.res["events"].append(e)
        print("toolrun: %7.2f s: %s" % (e["host_s"], what))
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

    def cmd(self, text, label, timeout, done=None):
        """text typed; True once the prompt is back (and, where done is given, that text is
        on the screen), False (recorded) at the timeout"""
        self.event("typed: " + text)
        type_text(self.q, text + "\n")
        t = time.time()
        back = False
        while time.time() - t < timeout:
            rows = [r for r in screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
            if time.time() - t > 2 and rows and rows[-1].endswith(">") and \
                    (done is None or any(done in r for r in rows)):
                back = True
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        rows = self.screen(label)
        if back:
            self.event("prompt back: " + label)
        else:
            self.fail("no prompt after %s within %d s" % (label, timeout))
        return back

    def drive(self, ident, img, fails):
        """the -drive argument of an image; with fails, its flush failed by QEMU's blkdebug"""
        img = os.path.join(self.dir, img)
        if fails and self.a.mode == "unitflush":       # blkdebug is put over it later (body_fail)
            return ("if=none,id=%s,driver=raw,node-name=%sraw,file.driver=file,file.filename=%s,werror=report"
                    % (ident, ident, img))
        if not fails:
            return "if=none,id=%s,format=raw,file=%s" % (ident, img)
        conf = os.path.join(self.dir, "blkdebug.conf")
        with open(conf, "w") as f:
            f.write(BLKDEBUG)
        return ("if=none,id=%s,driver=raw,file.driver=blkdebug,file.config=%s,file.image.driver=file,"
                "file.image.filename=%s,werror=report" % (ident, conf, img))

    def adjust(self, cmd):
        """the QEMU command line before it is run (toolmore.py's machines change it)"""
        if self.a.mode == "win95":
            cmd[cmd.index("-serial") + 1] = "file:" + os.path.join(self.dir, "com1.log")
            cmd += ["-icount", "shift=2", "-rtc", "base=localtime"]
            # QEMU sends QMP's keys to the usb-kbd, which Windows 95 does not serve once the
            # driver has handed the controllers over; bound to the display, the usb-kbd
            # leaves them to the PS/2 keyboard. The VGA stays where -vga std puts it, 00:02.0
            i = cmd.index("-vga")
            cmd[i:i + 2] = ["-vga", "none", "-device", "VGA,id=vga0,addr=02.0"]
            k = [j for j, c in enumerate(cmd) if c.startswith("usb-kbd,")]
            for j in k:
                cmd[j] += ",display=vga0"
        return cmd

    def start(self):
        a = self.a
        stick = os.path.join(self.dir, "stick.img")
        make_stick(stick, 32, True)
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        for c in self.ctl:
            cmd += ["-device", c]
        cmd += ["-drive", "if=none,id=stick,format=raw,file=%s" % stick,
                "-drive", self.drive("st2", "stick2.img", a.mode in ("flushfail", "unitflush"))]
        if self.units:
            cmd += ["-drive", self.drive("st3", "stick3.img", False)]
        for _, d in self.devs:
            cmd += ["-device", d]
        cmd = smm_rule(self.adjust(cmd))
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_cmd"] = cmd
        self.t0 = time.time()
        self.q = Qmp(a.port)
        if a.no_irq:
            self.clear_line()

    def clear_line(self):
        """--no-irq: the controller's interrupt line register (3Ch) written 0 from the monitor, the
        machine stopped and port CF8h put back, again and again until the driver has begun its log:
        a controller with no interrupt line, which SeaBIOS never leaves"""
        dev, fn = self.a.no_irq.split(".")
        addr = 0x8000003C | int(dev, 16) << 11 | int(fn) << 8
        hmp = lambda s: self.q.cmd("human-monitor-command", **{"command-line": s})
        n, t0 = 0, time.time()
        while time.time() - t0 < 120 and not (os.path.exists(self.e9) and os.path.getsize(self.e9)):
            self.q.cmd("stop")
            was = hmp("i /w 0xcf8")
            m = re.search(r"=\s*(0x[0-9a-fA-F]+)", was)
            hmp("o /w 0xcf8 0x%x" % addr)
            hmp("o /b 0xcfc 0")
            hmp("o /w 0xcf8 %s" % m.group(1))
            self.q.cmd("cont")
            n += 1
            time.sleep(0.3)
        self.res["the interrupt line cleared"] = n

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

    def read_ids(self):
        """the ids of the keyboard, hub, stick and mouse, from the tree on the screen"""
        self.cmd("C:\\RDCU\\RDCUTRDO /T", "tree", 120)
        rows = list(self.res["screens"].values())[-1]
        for role, word, _ in ROLES:
            if role == "stk" and self.a.mode == "nomsc":
                word = "no driver"      # the driver leaves the stick alone: the tree says so
            for r in rows:
                m = re.match(r"^\[\s*(\d+)\]\s+Port \d+: \[%s\] " % word, r)
                if m:
                    self.ids[role] = m.group(1)
                    break
        self.res["ids"] = dict(self.ids)
        for role in self.roles:
            if role not in self.ids:
                self.fail("the tree on the screen shows no %s" % role)
        return all(role in self.ids for role in self.roles)

    def params(self):
        """the batch parameters %1 to %4: the ids of the keyboard, hub (the keyboard's where
        there is none), stick and mouse"""
        i = self.ids
        return " ".join([i["kbd"], i.get("hub", i["kbd"]), i["stk"], i["mouse"]])

    def plug2(self):
        """the second stick plugged in; its letter, or None (recorded)"""
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", self.log()))
        self.event("the second stick plugged in")
        self.q.cmd("device_add", driver="usb-storage", id="stk2", drive=self.drive2, bus="hc0.0", port=self.port2)
        t = time.time()
        got = []
        while time.time() - t < 60 and not got:
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log())[n0:]
            time.sleep(0.5)
        time.sleep(3)
        self.res["the second stick's letters"] = got
        if not got:
            self.fail("the second stick was given no letter")
            return None
        self.letter = got[0]
        return self.letter

    def plug_units(self):
        """the device of two logical units plugged in (QEMU attaches a hot-plugged usb-bot when
        its units are there); both letters given, or False (recorded)"""
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", self.log()))
        self.event("the device of two units plugged in")
        self.q.cmd("device_add", driver="usb-bot", id="bot", bus="hc0.0", port=self.port2)
        self.q.cmd("device_add", driver="scsi-hd", id="lun0", drive="st2", bus="bot.0", lun=0)
        self.q.cmd("device_add", driver="scsi-hd", id="lun1", drive="st3", bus="bot.0", lun=1)
        self.q.cmd("qom-set", path="/machine/peripheral/bot", property="attached", value=True)
        t = time.time()
        got = []
        while time.time() - t < 60 and len(got) < 2:
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log())[n0:]
            time.sleep(0.5)
        time.sleep(3)
        self.res["the units' letters"] = got
        if len(got) != 2:
            self.fail("the two units were not given two letters")
            return False
        self.letter, self.letter2 = got
        return True

    def body_fail(self):
        """the failure paths of a removal (record 0012, section 11, reading 3)"""
        if self.units:
            if not self.plug_units():
                return
            self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % self.letter2, "copy2", 120)
        elif not self.plug2():
            return
        if not self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % self.letter, "copy", 120):
            return
        if self.hold:
            held = r"test: device \d+: step %d \(slot \d+\) held 15 s" % self.hold
            t = time.time()
            self.event("typed: C:\\RDCU\\F1")
            type_text(self.q, "C:\\RDCU\\F1 %s %s\n" % (self.letter, self.letter2))
            while time.time() - t < 60 and not re.search(held, self.log()):
                time.sleep(0.2)
            if not re.search(held, self.log()):
                self.fail("no step held")
                return
            time.sleep(3)
            if re.search(r"made after the hold", self.log()):
                self.fail("the hold ended before the stick was taken out")
            self.event("the second stick removed through QMP while its synchronisation is held")
            self.q.cmd("device_del", id="stk2")     # QEMU drops its drive with it: given again for the next plug
            if not self.wait_screen("F1 done", 300):
                self.fail("F1 did not finish")
                return
            self.screen("f1")
            self.q.cmd("blockdev-add", **{"node-name": "st2b", "driver": "raw", "file": {
                "driver": "file", "filename": os.path.join(self.dir, "stick2.img")}})
            self.drive2 = "st2b"
            if not self.plug2():
                return
        elif self.a.mode == "unitflush":
            self.event("typed: C:\\RDCU\\F1")
            type_text(self.q, "C:\\RDCU\\F1 %s %s\n" % (self.letter, self.letter2))
            t = time.time()
            while time.time() - t < 60 and "step 3 (slot 1) held 15 s" not in self.log():
                time.sleep(0.2)
            self.event("blkdebug put over the first unit's image, and a block written through it by QEMU")
            self.q.cmd("blockdev-add", **{"node-name": "st2dbg", "driver": "blkdebug", "image": "st2raw", "inject-error": [
                {"event": "none", "iotype": "flush", "errno": 5, "once": False, "immediately": True}]})
            self.q.cmd("qom-set", path="/machine/peripheral/lun0", property="drive", value="st2dbg")
            self.q.cmd("human-monitor-command", **{"command-line": 'qemu-io -d /machine/peripheral/lun0 "write -P 0 10240 512"'})
            if "made after the hold" in self.log():
                self.fail("the hold ended before the block was written")
            if not self.wait_screen("F1 done", 300):
                self.fail("F1 did not finish")
                return
            time.sleep(1)
            self.screen("f1")
            self.q.cmd("qom-set", path="/machine/peripheral/lun0", property="drive", value="st2raw")
        elif not self.cmd("C:\\RDCU\\F1 %s %s" % (self.letter, self.letter2), "f1", 300, done="F1 done"):
            return
        # the second /E: by the second unit's letter where there are two, else by the stick's
        last = self.letter2 if self.units and not self.first else self.letter
        if not self.cmd("C:\\RDCU\\STEP2 %s" % last, "step2", 300, done="STEP2 done"):
            return
        self.event("the device removed through QMP")
        self.q.cmd("device_del", id="bot" if self.units else "stk2")
        time.sleep(5)
        self.cmd("C:\\RDCU\\STEP3", "step3", 300, done="STEP3 done")
        time.sleep(2)

    def f1(self):
        """F1.BAT's lines (%1 the first letter, %2 the second unit's): the /E that fails, the
        tree and the letters after it, and what can still be read and written"""
        out = ["C:\\RDCU\\RDCUTRDO /E %1:> C:\\RDCU\\EF.TXT"] + errorlevel_lines("EF") + \
              ["C:\\RDCU\\RDCUTRDO /T> C:\\RDCU\\TF.TXT", "C:\\RDCU\\RDCUTRDO /U> C:\\RDCU\\UF.TXT"]
        if not self.hold:
            d = "%2" if self.units and not self.first else "%1"
            out += ["COPY %s:\\F64K.BIN C:\\RDCU\\BACK.BIN" % d, "COPY C:\\RDCU\\F32K.BIN %s:\\F32K.BIN" % d]
        if self.units and not self.first:
            # a hidden letter: no file is seen on it, and DOS asks nothing
            out += ["IF EXIST %1:\\F64K.BIN ECHO seen> C:\\RDCU\\VIS.TXT"]
        return out + ["ECHO F1 done"]

    def judge_fail(self):
        """the failure paths: no "safe" line and no mark after the /E that fails, exit 3, and the
        state each path leaves"""
        units = self.units
        self.exit_codes({"EF": 3, "ES": 0})
        ef, tf, uf = self.text("EF"), self.text("TF"), self.text("UF")
        log = self.log()
        self.res["test lines"] = [ln.rstrip() for ln in log.split("\n")
                                  if "test: device" in ln or "flush its cache" in ln or "was not stopped" in ln or
                                  "removed safely" in ln or "it can be removed" in ln]
        if any("safely" in ln for ln in ef):
            self.fail("EF.TXT: can be removed safely, after a removal that failed")
        if not tf or any("safe to remove" in ln for ln in tf):
            self.fail("TF.TXT: absent, or a node marked safe to remove")
        one, two = self.letter, self.letter2
        es = self.text("ES")
        self.want("ES", es, [r"^Device \d+ can be removed safely\.$"])
        m = [x for x in [re.match(r"^Device (\d+) can be removed", ln) for ln in es] if x]
        id2 = m[0].group(1) if m else "?"
        mark = r"^\[ *%s\] +Port \d+: \[Mass storage \(BOT\)\] .*\((FS|HS|SS)\)" % id2
        empty = r"^  %s:  slot +empty$"
        data, data2 = gen_data(65536, 12), gen_data(32768, 13)
        self.want("TS", self.text("TS"), [mark + r" \[safe to remove\]$"])
        self.want("US", self.text("US"), [empty % one] + ([empty % two] if units else []))
        tr = self.text("TR")
        if not tr or any(re.match(r"^\[ *%s\]" % id2, ln) for ln in tr):
            self.fail("TR.TXT: absent, or the removed device still in the tree")
        imgs = {"stick2.img": ["F64K.BIN"]}
        if self.hold:
            self.want("EF", ef, [r"^Device \d+ went before it was stopped; data not yet on it may be lost\.$"])
            self.want("UF", uf, [empty % one])
            if len([ln for ln in tf if "Mass storage" in ln]) != 1:
                self.fail("TF.TXT: the stick taken out is still in the tree")
            if "made after the hold" not in log:
                self.fail("the log does not show the step made after the hold")
        else:
            self.want("EF", ef, [r"^Flush failed; the device may still have unwritten data\.$",
                                 r"^Do not remove it: part of it may be stopped\. /E again stops the rest\.$"])
            self.want("TF", tf, [mark + " -> " + ("%s: %s:$" % (one, two) if self.first else "%s:$" % (two if units else one))])
            used = two if units and not self.first else one
            if not any(re.match(r"^  %s:  " % used, ln) for ln in uf) or any(re.match(empty % used, ln) for ln in uf):
                self.fail("UF.TXT: %s: is not in use" % used)
            if units and not self.first:
                self.want("UF", uf, [empty % one])
                if any(ln.strip() for ln in self.text("VIS")):
                    self.fail("VIS.TXT: the stopped unit's file is seen through %s:" % one)
            if get_file(self.disk, "/RDCU/BACK.BIN") != data:
                self.fail("the file read back through %s: after the failed removal is not the one copied" % used)
            if units:
                imgs["stick3.img"] = ["F64K.BIN"]
            imgs["stick3.img" if units and not self.first else "stick2.img"] = ["F64K.BIN", "F32K.BIN"]
            # the units stopped before the failed step: none, or the first alone
            before, sep, _ = log.partition("failed as RdcUsbTestSyncFail asks" if not self.a.mode.endswith("flush") and self.a.mode != "flushfail" else
                                           "the device did not flush its cache")
            ready = len(re.findall(r"slot \d+: removed safely", before))
            if not sep or ready != (1 if units and not self.first else 0):
                self.fail("the log: the failed step %s, %d units stopped before it" % ("logged" if sep else "absent", ready))
        for img, names in sorted(imgs.items()):
            for n in names:
                if get_vol(os.path.join(self.dir, img), n) != (data if n == "F64K.BIN" else data2):
                    self.fail("%s on %s read on the host is not the one copied" % (n, img))
        self.res["files read on the host"] = imgs

    def body(self):
        a = self.a
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the boot")
            return
        self.event("prompt")
        time.sleep(3)
        self.screen("boot")
        if a.mode == "nouhci":
            self.cmd("C:\\RDCU\\NOHC", "nohc", 600, done="NOHC done")
            return
        if a.mode == "int2f":
            self.cmd("C:\\RDCU\\HOOK2F", "hook2f", 60)
            t = time.time()
            self.cmd("C:\\RDCU\\INT2F", "int2f", 300, done="INT2F done")
            self.res["the tool's three runs took (s)"] = round(time.time() - t, 1)
            return
        if not self.read_ids():
            return
        if a.mode in FAILMODES:
            return self.body_fail()
        p = self.params()
        if a.mode == "nomsc":
            self.cmd("C:\\RDCU\\STEP1 %s" % p, "step1", 1200, done="STEP1 done")
            return
        if a.mode == "win":
            if not self.plug2():
                return
            if not self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % self.letter, "copy", 120):
                return
            self.event("Windows started")
            if not self.cmd("C:\\RDCU\\WINRUN %s %s" % (p, self.letter), "windows", 1200, done="WIN-LEFT"):
                return
            self.res["win_screen"] = True
            self.event("the second stick removed through QMP")
            self.q.cmd("device_del", id="stk2")
            time.sleep(5)
            self.cmd("C:\\RDCU\\STEP3", "step3", 300, done="STEP3 done")
            time.sleep(2)
            return
        if not self.cmd("C:\\RDCU\\STEP1 %s" % p, "step1", 1200, done="STEP1 done"):
            return
        if not self.plug2():
            return
        if a.cache in ("smartdrv", "smartdrv-late") and a.system == "msdos622" and not a.no_smart_step:
            self.cmd("C:\\RDCU\\SMART", "smartdrv", 120, done="SMART done")
        if not a.cache.startswith("smartdrv"):
            self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % self.letter, "copy", 120)
        if not self.cmd("C:\\RDCU\\STEP2 %s" % self.letter, "step2", 300, done="STEP2 done"):
            return
        self.event("the second stick removed through QMP")
        self.q.cmd("device_del", id="stk2")
        time.sleep(5)
        self.cmd("C:\\RDCU\\STEP3", "step3", 300, done="STEP3 done")
        time.sleep(2)

    def step1(self):
        """STEP1.BAT's lines: the views, the roles' parameters %1 to %4"""
        s1 = []
        for name, args in VIEWS:
            if name == "D2" and "hub" not in self.roles:
                continue
            s1.append("C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", name))
            s1 += errorlevel_lines(name)
        s1.append("C:\\RDCU\\TOOLTEST C:\\RDCU> C:\\RDCU\\TT.TXT")
        s1 += errorlevel_lines("TT")
        return s1

    def step2(self, letter):
        # with SMARTDRV the file is copied inside this batch file, so that its write-behind has
        # not been committed by a return to the prompt when /E runs
        cp = ["COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN> C:\\RDCU\\CP.TXT" % letter] if self.a.cache.startswith("smartdrv") else []
        return cp + ["C:\\RDCU\\RDCUTRDO /E %s:> C:\\RDCU\\ES.TXT" % letter] + errorlevel_lines("ES") + \
               ["C:\\RDCU\\RDCUTRDO /T> C:\\RDCU\\TS.TXT", "C:\\RDCU\\RDCUTRDO /U> C:\\RDCU\\US.TXT"]

    def files(self, a):
        expdir = a.expected or os.path.join(REPO, "tests", "dostool", "expected")
        cfg = config_sys(a.system, "raw")
        if a.switches:
            cfg = cfg.replace("RDCUDOS.SYS\r\n", "RDCUDOS.SYS %s\r\n" % a.switches)
        ax = autoexec(a.system)
        cache = {("msdos622", "smartdrv"): "C:\\DOS\\SMARTDRV.EXE", ("msdos622", "smartdrv-late"): "REM",
                 ("fd14", "lbacache"): "C:\\FREEDOS\\BIN\\LBACACHE.COM"}.get((a.system, a.cache))
        if a.cache != "none" and not cache:
            raise SystemExit("--cache %s is not for %s" % (a.cache, a.system))
        if cache and cache != "REM":
            ax = ax.replace("ECHO boot>>", cache + "\r\nECHO boot>>")
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(a.image or os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/RDCUTRDO.EXE": open(os.path.join(a.driver, "RDCUTRDO.EXE"), "rb").read(),
                 "/RDCU/TOOLTEST.EXE": open(os.path.join(a.driver, "test", "TOOLTEST.EXE"), "rb").read(),
                 "/RDCU/F64K.BIN": gen_data(65536, 12),
                 "/RDCU/F32K.BIN": gen_data(32768, 13),
                 "/RDCU/F1.BAT": bat(self.f1()),
                 "/" + SYSTEMS[a.system]["config"]: cfg.encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: ax.encode("ascii")}
        for n in sorted(os.listdir(expdir)):
            if n.upper().endswith(".TXT"):
                files["/RDCU/" + n.upper()] = open(os.path.join(expdir, n), "rb").read()
        s1 = self.step1()
        s2 = self.step2("%1")
        s3 = ["C:\\RDCU\\RDCUTRDO /T> C:\\RDCU\\TR.TXT", "C:\\RDCU\\RDCUTRDO /U> C:\\RDCU\\UR.TXT",
              "ECHO STEP3 done"]
        files.update({"/RDCU/STEP1.BAT": bat(s1 + ["ECHO STEP1 done"]),
                      "/RDCU/STEP2.BAT": bat(s2 + ["ECHO STEP2 done"]),
                      "/RDCU/STEP3.BAT": bat(s3)})
        # SMART.BAT: the second stick's letter given write caching, SMARTDRV's report before and after
        # (smartdrv-late loads SMARTDRV.EXE here, after the stick, instead of at the start)
        files["/RDCU/SMART.BAT"] = bat(["C:\\DOS\\SMARTDRV%s> C:\\RDCU\\SD1.TXT" % (".EXE" if a.cache == "smartdrv-late" else ""),
                                        "C:\\DOS\\SMARTDRV E+> C:\\RDCU\\SD2.TXT", "C:\\DOS\\SMARTDRV> C:\\RDCU\\SD3.TXT",
                                        "ECHO SMART done"])
        # the views that need no device (every controller left)
        nohc = []
        for name, args in [("ST", ""), ("T", "/T"), ("U", "/U"), ("H", "/H"), ("I", "/I"), ("P", "/P"), ("L", "/L"),
                           ("D1", "/D 1"), ("E1", "/E 1"), ("EZ", "/E Z:")]:
            nohc.append("C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", name))
            nohc += errorlevel_lines(name)
        files["/RDCU/NOHC.BAT"] = bat(nohc + ["ECHO NOHC done"])
        # INT2F.BAT: the tool with INT 2Fh taken over, three runs; HOOK2F.COM's bytes
        i2 = []
        for name, args in [("ST", ""), ("T", "/T"), ("H", "/H")]:
            i2.append("C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", name))
            i2 += errorlevel_lines(name)
        files["/RDCU/INT2F.BAT"] = bat(i2 + ["ECHO INT2F done"])
        files["/RDCU/HOOK2F.COM"] = HOOK2F
        if a.mode == "win":
            if not a.winexit:
                raise SystemExit("--mode win needs --winexit")
            files["/RDCU/WINEXIT.EXE"] = open(a.winexit, "rb").read()
            # the views and the removal run in a DOS box from WIN.INI's run=, with the ids and the letter
            files["/RDCU/WSTEP.BAT"] = bat(s1 + self.step2("%5") + ["ECHO WSTEP done> C:\\RDCU\\WSTEP.TXT"])
            files["/RDCU/WINRUN.BAT"] = bat(["ECHO C:\\RDCU\\WSTEP.BAT %1 %2 %3 %4 %5 > C:\\RDCU\\WSTEPW.BAT",
                                              "C:\\WINDOWS\\WIN /S", "ECHO WIN-LEFT"])
        make_vol(os.path.join(self.dir, "stick2.img"), 32, False,
                 {"SECOND.TXT": b"RDCU stick: the second\r\n"}, "RDCUSECND")
        if self.units:
            make_vol(os.path.join(self.dir, "stick3.img"), 32, False,
                     {"THIRD.TXT": b"RDCU stick: the second unit\r\n"}, "RDCUUNIT2")
        return files

    def text(self, name):
        out = get_file(self.disk, "/RDCU/%s.TXT" % name)
        lines = out.decode("ascii", "replace").replace("\r\n", "\n").split("\n") if out else []
        self.res["files"][name] = lines
        if out and b"\n" in out.replace(b"\r\n", b""):
            self.fail("%s.TXT has a line end that is not CR LF" % name)
        return lines

    def want(self, name, lines, pats):
        want(name, lines, pats, self.fail)

    def exit_codes(self, want_el):
        exit_codes(self.text("EL"), want_el, self.res, self.fail)

    def judge_simple(self, names, want_el):
        """a mode that has no fixed expectations of its own yet: the files and the exit
        codes kept in result.json, the exit codes held to want_el"""
        self.exit_codes(want_el)
        for n in names:
            self.text(n)

    def judge(self):
        a = self.a
        if a.mode in FAILMODES:
            return self.judge_fail()
        if a.mode == "nouhci":
            return self.judge_nouhci()
        if a.mode == "int2f":
            return self.judge_int2f()
        if a.mode == "nomsc":
            return judge_nomsc(a, self.roles, self.ids, self.text, self.res, self.fail)
        judge(a, self.roles, self.ids, self.letter, self.text, self.res, self.fail)
        back = get_vol(os.path.join(self.dir, "stick2.img"), "F64K.BIN")
        self.res["the file on the second stick, read on the host"] = \
            "the same 65,536 bytes" if back == gen_data(65536, 12) else "absent" if back is None else \
            "different (%d bytes)" % len(back)
        if back != gen_data(65536, 12):
            self.fail("the file on the second stick read on the host is not the one copied")

    def judge_nouhci(self):
        """every controller left: the driver does not stay resident ("RDCUDOS: not installed"), so
        every view says it is not loaded, exit 1"""
        names = ["ST", "T", "U", "H", "I", "P", "L", "D1", "E1", "EZ"]
        self.judge_simple(names, dict((n, 1) for n in names))
        for n in names:
            self.want(n, self.res["files"][n], [r"^RDCUDOS\.SYS is not loaded\.$"])
        if "RDCUDOS: not installed" not in self.log():
            self.fail("the driver's log does not say that it is not installed")

    def judge_int2f(self):
        """INT 2Fh with no id answering: the driver's header is in the device chain, the tool waits
        about six seconds a run and says so, exit 1"""
        self.judge_simple(["ST", "T", "H"], {"ST": 1, "T": 1, "H": 1})
        for n in ("ST", "T", "H"):
            self.want(n, self.res["files"][n],
                      [r"^RDCUDOS\.SYS is loaded but its interface does not answer: a program has put back INT 2Fh\.$"])
        took = self.res.get("the tool's three runs took (s)", 0)
        if took < 15:
            self.fail("the three runs took %s s: no wait of about six seconds each" % took)

    def go(self):
        a = self.a
        if a.mode == "win95":
            return self.go95()
        make_disk(a.base, self.disk, a.qemu)
        put_files(self.disk, self.files(a))
        if a.mode == "win":
            self.win_ini()
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            log = self.log().split("\n")
            self.res["interface_lines"] = [ln.rstrip() for ln in log if "interface" in ln or "eject" in ln]
            self.judge()
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)

    def com1(self):
        try:
            with open(os.path.join(self.dir, "com1.log"), "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def files95(self, a):
        """Windows 95: the base's CONFIG.SYS with the driver added, the tool, and W95STEP.BAT"""
        old = get_file(self.disk, "/CONFIG.SYS") or b""
        if old and not old.endswith(b"\r\n"):
            old += b"\r\n"
        if b"HIMEM" not in old.upper():
            old = b"DEVICE=C:\\WINDOWS\\HIMEM.SYS\r\n" + old
        cfg = old + b"DEVICE=C:\\RDCU\\RDCUDOS.SYS" + ((" " + a.switches).encode("ascii") if a.switches else b"") + b"\r\n"
        views = [("ST", ""), ("T", "/T"), ("U", "/U"), ("H", "/H"), ("I", "/I"), ("P", "/P"), ("L", "/L"),
                 ("C", "/C"), ("Q", "/?")]
        lines = ["@ECHO OFF", "ECHO W95STEP-START> COM1", "VER> C:\\RDCU\\VER.TXT"]
        for name, args in views:
            lines.append("C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", name))
            lines += errorlevel_lines(name)
        lines += ["ECHO W95STEP done> C:\\RDCU\\W95DONE.TXT", "ECHO W95STEP-DONE> COM1"]
        return {"/CONFIG.SYS": cfg,
                "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                "/RDCU/RDCUCORE.BIN": open(a.image or os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                "/RDCU/RDCUTRDO.EXE": open(os.path.join(a.driver, "RDCUTRDO.EXE"), "rb").read(),
                "/RDCU/W95STEP.BAT": bat(lines)}

    def go95(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        files = self.files95(a)
        put_files(self.disk, files)
        make_vol(os.path.join(self.dir, "stick2.img"), 32, False, {"SECOND.TXT": b"RDCU stick: the second\r\n"}, "RDCUSECND")
        txt = (get_file(self.disk, "/WINDOWS/WIN.INI") or b"").decode("cp437")
        put_files(self.disk, {"/WINDOWS/WIN.INI": ini_put(txt, "windows", "run", "C:\\RDCU\\W95STEP.BAT").encode("cp437")})
        self.res["config"] = files["/CONFIG.SYS"].decode("ascii", "replace").split("\r\n")
        self.start()
        try:
            done, t = False, time.time()
            n = 0
            while time.time() - t < a.win95_wait:
                if self.proc.poll() is not None:
                    self.fail("QEMU ended")
                    break
                if "W95STEP-DONE" in self.com1():
                    done = True
                    break
                time.sleep(5)
                if time.time() - t > 120 and n * 45 < time.time() - t - 120:
                    n += 1
                    # Windows' boxes for hardware it has not seen (the USB controller) are
                    # cancelled, Escape on the PS/2 keyboard (adjust() binds the usb-kbd aside)
                    self.q.cmd("send-key", keys=[{"type": "qcode", "data": "esc"}])
            self.event("the marker W95STEP-DONE %s after %d s" % ("seen" if done else "not seen", time.time() - t))
            self.res["seconds to the marker"] = round(time.time() - t, 1) if done else None
            if not done:
                self.fail("no W95STEP-DONE on COM1 within %d s" % a.win95_wait)
            else:
                time.sleep(5)
            path = os.path.join(self.dir, "windows95.png")
            self.q.cmd("screendump", filename=path, format="png")
            time.sleep(1)
        finally:
            self.stop()
            log = self.log().split("\n")
            self.res["interface_lines"] = [ln.rstrip() for ln in log if "interface" in ln or "eject" in ln]
            self.res["driver lines at loading and at Windows start"] = [
                ln.rstrip() for ln in log if "RDCUDOS" in ln or "hand" in ln.lower() or "stop" in ln.lower()][:40]
            self.res["com1"] = self.com1().strip().split("\n")
            for name in ("VER", "ST", "T", "U", "H", "I", "P", "L", "C", "Q", "EL", "W95DONE"):
                self.text(name)
            if not self.res["files"].get("ST"):
                self.fail("ST.TXT, the tool's status in the DOS session, is empty or not there")
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)

    def win_ini(self):
        """WIN.INI's run= made to start the batch file and then the program that ends Windows"""
        txt = get_file(self.disk, "/WINDOWS/WIN.INI").decode("cp437")
        new = ini_put(txt, "windows", "run", "C:\\RDCU\\WSTEPW.BAT C:\\RDCU\\WINEXIT.EXE")
        put_files(self.disk, {"/WINDOWS/WIN.INI": new.encode("cp437")})


def self_test():
    from types import SimpleNamespace

    with open(os.path.join(HERE, "toolrun-fixture.json"), encoding="ascii") as f:
        fixtures = json.load(f)
    # Keep only the output lines needed by the judge. Each captured TR matches its T.
    wrong = []
    count = 0

    def check(label, args, ids, letter, files, failure=None):
        nonlocal count
        count += 1
        res = {"files": files}
        bad = []
        roles = roles_for(args.hc, layout(args.hc)[1])
        read = lambda name: files.get(name, [])  # noqa: E731
        if args.mode == "nomsc":
            judge_nomsc(args, roles, ids, read, res, bad.append)
        else:
            judge(args, roles, ids, letter, read, res, bad.append)
        if (failure is None and bad) or (failure is not None and not any(ln.startswith(failure) for ln in bad)):
            wrong.append((label, bad))

    for hc, fixture in fixtures.items():
        a = SimpleNamespace(hc=hc, system=fixture["system"], mode="main", cache="none", no_irq=False,
                            api_minor=8)
        ids, letter = fixture["ids"], fixture["letter"]
        good = fixture["files"]
        good["TR"] = good["T"]
        check(hc, a, ids, letter, good)
        if hc == "uhci":
            api09 = SimpleNamespace(**vars(a))
            api09.api_minor = 9
            status09 = [ln.replace("0.8", "0.9") if ln.lstrip().startswith("Interface version") else ln
                        for ln in good["ST"]]
            check("UHCI API 0.9", api09, ids, letter, dict(good, ST=status09))
            check("UHCI API 0.9 expected, 0.8 reported", api09, ids, letter, good, "ST.TXT:")
        check(hc + " missing final tree", a, ids, letter, dict(good, TR=[]), "TR.TXT:")
        check(hc + " final tree missing a survivor", a, ids, letter, dict(good, TR=good["TR"][:-1]), "TR.TXT:")
        check(hc + " controller-only tree", a, ids, letter, dict(good, T=good["T"][:3]), "T.TXT:")
        check(hc + " extra port count", a, ids, letter,
              dict(good, T=[ln + ", 0 ports" if " controller " in ln else ln for ln in good["T"]]), "T.TXT:")
        for name in ("T", "ST", "TS"):
            ports = [re.sub(r"Port \d+:", "Port 31:", ln) if name != "TS" or "[safe to remove]" in ln else ln
                     for ln in good[name]]
            check(hc + " wrong device ports in " + name, a, ids, letter,
                  dict(good, **{name: ports}), name + ".TXT:")
        check(hc + " stopped stick without safe-removal marker", a, ids, letter,
              dict(good, TS=[ln.removesuffix(" [safe to remove]") for ln in good["TS"]]), "TS.TXT:")
        for name in ("TS", "ST", "T", "TR"):
            marked = [ln + " [safe to remove]" if re.match(r"^\[ *%s\]" % ids["stk"], ln) else ln
                      for ln in good[name]]
            check(hc + " BIOS disk marked safe to remove in " + name, a, ids, letter,
                  dict(good, **{name: marked}), name + ".TXT: unexpected safe-removal marker")
        if hc == "xhci":
            check("xHCI mouse outside the hub", a, ids, letter,
                  dict(good, T=[ln.replace("       Port", "    Port") if "[Mouse]" in ln else ln
                                for ln in good["T"]]), "T.TXT:")
            check("xHCI mouse before its hub", a, ids, letter,
                  dict(good, T=good["T"][:-2] + good["T"][-2:][::-1]), "T.TXT:")
        check(hc + " stick still present", a, ids, letter,
              dict(good, TR=good["TS"]), "TR.TXT: the removed stick")
        nomsc = dict(good)
        nomsc["EL"] = ["E3 3" if ln == "E3 4" else ln for ln in good["EL"] if not ln.startswith("ES ")]
        nomsc["T"] = [ln.replace("[Mass storage (BOT)]", "[no driver]") for ln in good["T"]]
        nomsc["ST"] = [ln for ln in good["ST"] if "disk0" not in ln and not ln.startswith("[")]
        nomsc["ST"] += ["  Switches              /NOMSC", "  Disks                 0, drive letters 2 from E:, CD drives 0"]
        nomsc["ST"] += [ln for ln in nomsc["T"] if ln.startswith("[")]
        nomsc["H"] = ["BIOS disks this driver serves", "  none"]
        nomsc["U"] = ["  E:  slot   empty", "  F:  slot   empty"]
        nomsc["E3"] = ["Device %s is not a storage device." % ids["stk"]]
        nomsc_args = SimpleNamespace(**vars(a))
        nomsc_args.mode = "nomsc"
        check(hc + " /NOMSC", nomsc_args, ids, letter, nomsc)
        check(hc + " /NOMSC with wrong status tree ports", nomsc_args, ids, letter,
              dict(nomsc, ST=[re.sub(r"Port \d+:", "Port 31:", ln) for ln in nomsc["ST"]]),
              "ST.TXT: unexpected controller or device order, port or depth")
        if hc == "uhci":
            check("UHCI /NOMSC without a keyboard ID", nomsc_args,
                  {role: ident for role, ident in ids.items() if role != "kbd"}, letter, nomsc,
                  "T.TXT: missing screen probe IDs for kbd")
        check(hc + " /NOMSC with wrong device count", nomsc_args, ids, letter,
              dict(nomsc, ST=[re.sub(r"USB devices +\d+", "USB devices 5", ln) for ln in nomsc["ST"]]), "ST.TXT:")
        if hc == "xhci":
            check("xHCI /NOMSC without D2 exit status", nomsc_args, ids, letter,
                  dict(nomsc, EL=[ln for ln in nomsc["EL"] if not ln.startswith("D2 ")]), "exit code of D2:")
        check(hc + " /NOMSC without camera diagnostic", nomsc_args, ids, letter, dict(nomsc, C=[]), "C.TXT:")
        if hc == "uhci":
            swapped = dict(good, E1=[ln.replace("Device 1", "Device 10") for ln in good["E1"]],
                           I=[ln.replace("[  1]", "[ 10]") for ln in good["I"]])
            for name in ("T", "TR", "ST", "TS"):
                rows = list(good[name])
                kbd = next(i for i, ln in enumerate(rows) if "[Keyboard]" in ln)
                stk = next(i for i, ln in enumerate(rows) if "[Mass storage (BOT)]" in ln)
                rows[kbd], rows[stk] = rows[stk], rows[kbd].replace("[  1]", "[ 10]")
                swapped[name] = rows
            check("UHCI stick presented before keyboard on the same port", a, dict(ids, kbd="10"), letter, swapped)
            hub = next(ln for ln in fixtures["xhci"]["files"]["T"] if "[Hub]" in ln).replace("[  3]", "[  5]")
            check("unexpected hub", a, ids, letter, dict(good, T=good["T"] + [hub]), "T.TXT:")
            polled = dict(good)
            for name in ("T", "TR", "ST", "TS", "H"):
                polled[name] = [ln.replace("IRQ 10", "polled") for ln in good[name]]
            a.no_irq = True
            check("polled", a, ids, letter, polled)
            check("polled with extra port count", a, ids, letter,
                  dict(polled, T=[ln.replace(", polled", ", polled, 0 ports") for ln in polled["T"]]), "T.TXT:")
    for label, bad in wrong:
        print("toolrun self-test: wrong answer for %s: %r" % (label, bad))
    print("toolrun self-test: %d cases, %d wrong" % (count, len(wrong)))
    return 1 if wrong else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true", help="judge saved transcripts without a guest")
    ap.add_argument("--base")
    ap.add_argument("--system", choices=["msdos622", "fd14", "win95"])
    ap.add_argument("--driver")
    ap.add_argument("--api-minor", type=int, choices=(5, 8, 9, 10, 11), default=11,
                    help="use 8 for a flag-off build or 5 for the original fixture")
    ap.add_argument("--run")
    ap.add_argument("--expected", default="")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4841)
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--cache", default="none", choices=["none", "smartdrv", "smartdrv-late", "lbacache"])
    ap.add_argument("--switches", default="", help="the driver's switches in CONFIG.SYS")
    ap.add_argument("--mode", default="main", choices=["main", "nomsc", "nouhci", "int2f", "win", "win95"] + list(FAILMODES))
    ap.add_argument("--no-irq", default="", help="DEV.FN of the controller, its interrupt line register kept 0 until the driver loads")
    ap.add_argument("--image", default="", help="RDCUCORE.BIN in place of the one in --driver")
    ap.add_argument("--winexit", default="")
    ap.add_argument("--win95-wait", type=int, default=2400, help="win95: seconds to wait for the batch file's marker")
    ap.add_argument("--no-smart-step", action="store_true", help="--cache smartdrv: no SMARTDRV E+ after the plug")
    a = ap.parse_args()
    if a.self_test:
        sys.exit(self_test())
    if not (a.base and a.system and a.driver and a.run):
        ap.error("--base, --system, --driver and --run are required")
    dos_switches(ap, "--switches", a.switches)
    if (a.mode == "win95") != (a.system == "win95"):
        raise SystemExit("--mode win95 and --system win95 go together")
    if a.mode in IMAGEMODES and not a.image:
        raise SystemExit("--mode %s needs --image" % a.mode)
    if a.mode == "nomsc" and not a.switches:
        a.switches = "/NOMSC"
    if a.mode == "nouhci" and not a.switches:
        a.switches = "/NOUHCI"
    r = Tool(a)
    r.go()
    print("toolrun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
