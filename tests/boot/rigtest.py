#!/usr/bin/env python3
"""rigtest.py - the host test of bootrun.py's verdict for --case serve and handover (design
record 0017, sections 10.4 and 10.5, and --v86 of task 15.6): disk_verdict, disk_expect,
logical_lines, order, disk_batch and v86_config_sys run on readings written here, one that is to pass for each of the four kinds of
reading (serve, taken, back, refused) and readings that are each one fault away from one, each
of which must fail its named check; then altered copies of bootrun.py, each of which this test
must fail.

Test code, not a driver of this project. No QEMU is started.

    python rigtest.py run [--module DIR]     the cases (DIR: a folder with an altered bootrun.py)
    python rigtest.py alter --work DIR       each altered copy into DIR, the cases run over it

Python 3 with pyfatfs (bootrun.py imports hostrun.py, which needs it).
"""

import argparse
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

# what the screen and the files of a reading hold, as the source writes the lines (the
# constants are bootrun.py's own, so that a reading is written as the rig reads it)
SRC = bytes((i * 7 + 3) & 0xFF for i in range(65536))
IDE1 = b"RDCU IDE disk 1, read as 81h through RDCUBOOT\r\n"
IDE2 = b"RDCU IDE disk 2, read as 82h through RDCUBOOT\r\n"
# MS-DOS 6.22's CHKDSK C: report as the rig read it from a USB disk, whole, and the lines of it
CHK_OK = (b"\r\nVolume MS-DOS_6    created a test time\r\nVolume Serial Number is 5D75-7527\r\n\r\n"
          b"  267,542,528 bytes total disk space\r\n       81,920 bytes in 2 hidden files\r\n"
          b"        8,192 bytes in 2 directories\r\n    6,586,368 bytes in 136 user files\r\n"
          b"  260,866,048 bytes available on disk\r\n\r\n        4,096 bytes in each allocation unit\r\n"
          b"       65,318 total allocation units on disk\r\n       63,688 available allocation units on disk\r\n\r\n"
          b"      648,192 total bytes memory\r\n      627,056 bytes free\r\n\r\n"
          b"Instead of using CHKDSK, try using SCANDISK.  SCANDISK can reliably detect\r\n"
          b"and fix a much wider range of disk problems.  For more information,\r\n"
          b"type HELP SCANDISK from the command prompt.\r\n\r\n")
# FreeDOS 1.4's CHKDSK 0.9.2 on the FAT32 disk: no report
CHK_FD = b"ChkDsk beta 0.9.2\r\nCopyright 2002, 2003, 2009 Imre Leber under the GNU GPL\r\n\r\nFAT32 not currently supported\r\n"
CHK_BAD = CHK_OK + b"Errors found, F parameter not specified\r\nCorrections will not be written to disk\r\n"
CRLF = bytes((13, 10))
CLOSE_MID = (b"Instead of using CHKDSK, try using SCANDISK.  SCANDISK can reliably detect" + CRLF +
             b"and fix a much wider range of disk problems.  For more information," + CRLF)
# the closing words with no numbers and no volume lines: the substrings of a report, not its lines
CHK_PHRASES = CRLF.join((b"bytes total disk space", b"bytes in 2 hidden files", b"bytes in 2 directories", b"bytes in 136 user files",
                         b"bytes available on disk", b"bytes in each allocation unit", b"total allocation units on disk",
                         b"available allocation units on disk", b"total bytes memory", b"bytes free",
                         b"Instead of using CHKDSK, try using SCANDISK.  SCANDISK can reliably detect",
                         b"and fix a much wider range of disk problems.  For more information,",
                         b"type HELP SCANDISK from the command prompt.")) + CRLF
# a healthy report of a later start: more files, another count of directories
CHK_OK2 = CHK_OK.replace(b"136 user files", b"138 user files").replace(b"2 directories", b"3 directories")


FSCK_OK = (0, "")
# the second stick's file, as bootrun.py puts it on the stick (--stick2; numbered 81h when no
# IDE disk is beside it)
ST2_FILE = b"RDCU second stick, read as 81h through RDCUBOOT\r\n"
# the guest's INT 13h lines (tests/boot/bti13.asm), as bootrun.py reads them from C:\RDCU\I13n.TXT
I13_OWN80 = ("I13 08 80 CF=0 AH=00 DL=02\r\nI13 08 81 CF=0 AH=00 DL=02\r\n"
             "I13 08 82 CF=1 AH=01 DL=82\r\nI13 08 83 CF=1 AH=01 DL=83\r\n"
             "I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1\r\nI13 READ 82 CF=1 AH=01\r\n"
             "I13 READ 83 CF=1 AH=01\r\nI13 WRITE 81 CF=0 AH=00\r\n")
I13_MID = ("I13 08 80 CF=0 AH=00 DL=03\r\nI13 08 81 CF=0 AH=00 DL=03\r\n"
           "I13 08 82 CF=0 AH=00 DL=03\r\nI13 08 83 CF=1 AH=01 DL=83\r\n"
           "I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1\r\nI13 WRITE 81 CF=0 AH=00\r\n"
           "I13 READ 82 CF=0 AH=00 RDCU-MARK-IDE2\r\nI13 WRITE 82 CF=0 AH=00\r\n"
           "I13 READ 83 CF=1 AH=01\r\n")
I13_LEFT = ("I13 08 80 CF=0 AH=00 DL=02\r\nI13 08 81 CF=0 AH=00 DL=02\r\n"
            "I13 08 82 CF=1 AH=01 DL=82\r\nI13 08 83 CF=1 AH=01 DL=83\r\n"
            "I13 READ 81 CF=0 AH=00 RDCU-MARK-ST2\r\nI13 WRITE 81 CF=0 AH=00\r\n"
            "I13 READ 82 CF=1 AH=01\r\nI13 READ 83 CF=1 AH=01\r\n")
# the largest reading: two IDE disks and the second stick, the three kept disks 81h to 83h, so
# the first number with no disk is 84h and the probe reaches it
I13_MAX = ("I13 08 80 CF=0 AH=00 DL=04\r\nI13 08 81 CF=0 AH=00 DL=04\r\n"
           "I13 08 82 CF=0 AH=00 DL=04\r\nI13 08 83 CF=0 AH=00 DL=04\r\n"
           "I13 08 84 CF=1 AH=01 DL=84\r\n"
           "I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1\r\nI13 WRITE 81 CF=0 AH=00\r\n"
           "I13 READ 82 CF=0 AH=00 RDCU-MARK-IDE2\r\nI13 WRITE 82 CF=0 AH=00\r\n"
           "I13 READ 83 CF=0 AH=00 RDCU-MARK-ST2\r\nI13 WRITE 83 CF=0 AH=00\r\n")


def boot(br, extra=()):
    return [br.LDR_BANNER, "extended memory kept: 1600 KB at 2048 KB",
            "RDCUBOOT: the USB disk QEMU HARDDISK, 2047 MB, is drive 80h",
            br.LDR_SERVE, "Starting MS-DOS..."] + list(extra) + ["RDCU-READY"]


def files(starts=1, nide=1, chk=CHK_OK):
    """each start's files, as the batch names them: DIR1.TXT, CPY1.BIN, ID11.TXT (IDE disk 1,
    start 1), CHK1.TXT, and the IDE disk's RDCUW1.BIN"""
    f = {"BOOTS.TXT": b"boot\r\n" * starts}
    for s in range(1, starts + 1):
        f.update({"DIR%d.TXT" % s: b" Directory of C:\\RDCU\r\nSRC64    BIN    65,536\r\n",
                  "COPY%d.TXT" % s: b"        1 file(s) copied\r\n", "CPY%d.BIN" % s: SRC, "CHK%d.TXT" % s: chk})
        for n, m in enumerate((IDE1, IDE2)[:nide]):
            f["ID%d%d.TXT" % (n + 1, s)] = m
            f["IDE%d:RDCUW%d.BIN" % (n + 1, s)] = SRC
    return f


def reading(br, expect):
    """a reading that is to pass, of each kind"""
    crlf = "\r\n"
    if expect == "serve":
        return {"boots": [boot(br)], "e9": "", "marks": 1, "files": files(chk=None), "src": SRC, "ide": [IDE1],
                "system": "msdos622", "fsck": FSCK_OK}
    if expect == "taken":
        e9 = (br.DRV_TAKEN + crlf + "RDCUDOS: drives D: E:" + crlf) * 2
        return {"boots": [boot(br, [br.DRV_TAKEN]), boot(br, [br.DRV_TAKEN])], "e9": e9, "marks": 2,
                "boot_logs": [br.DRV_TAKEN + crlf, br.DRV_TAKEN + crlf],
                "files": files(2), "src": SRC, "ide": [IDE1], "system": "msdos622", "fsck": FSCK_OK}
    if expect == "back":
        e9 = crlf.join((br.DRV_TFAIL, br.DRV_NOTSERVED, br.DRV_BACK, br.DRV_NOTINST)) + crlf
        return {"boots": [boot(br, [br.DRV_BACK])], "e9": e9, "marks": 1, "files": files(chk=CHK_FD),
                "src": SRC, "ide": [IDE1], "system": "fd14", "fsck": FSCK_OK}
    e9 = br.DRV_NOEMB + crlf
    return {"boots": [boot(br, [br.DRV_NOEMB])], "e9": e9, "marks": 1, "files": files(),
            "src": SRC, "ide": [IDE1], "system": "msdos622", "fsck": FSCK_OK}


def takeout_files(starts=1, nide=1, stick2=False, chk=None):
    """each start's files of a --bios reading: as files(), its CHKDSK report (none where the
    loader alone is read), the guest's INT 13h lines, and the second stick's file"""
    f = files(starts=starts, nide=nide, chk=chk)
    for s in range(1, starts + 1):
        f["I13%d.TXT" % s] = b""
        if stick2:
            f["ST%d.TXT" % s] = ST2_FILE
    return f


def kept_disk(br, num, what, mark):
    """one kept BIOS disk as bootrun.py hands it to the verdict: its loader number, its mark
    sector (planted at LBA 2) and the sector the guest writes (at LBA 1)"""
    return {"num": num, "what": what, "mark": mark, "written": br.wrote_sector(num),
            "sector": mark.encode("ascii") + bytes(512 - len(mark))}


def takeout_reading(br, kind):
    """a --bios stock-floppy-first reading that is to pass: the boot stick taken out of the
    BIOS's numbers and the kept disks read and written as the loader numbered them"""
    if kind == "own80":
        nide, stick2, line = 1, False, br.TO_OUT % 0x81
        kept = [kept_disk(br, 0x81, "IDE disk 1", "RDCU-MARK-IDE1")]
        i13 = I13_OWN80
    elif kind == "mid":
        nide, stick2, line = 2, False, br.TO_OUT % 0x82
        kept = [kept_disk(br, 0x81, "IDE disk 1", "RDCU-MARK-IDE1"),
                kept_disk(br, 0x82, "IDE disk 2", "RDCU-MARK-IDE2")]
        i13 = I13_MID
    elif kind == "max":
        # two IDE disks and the second stick: the largest reading, its first absent number 84h
        nide, stick2, line = 2, True, br.TO_OUT % 0x82
        kept = [kept_disk(br, 0x81, "IDE disk 1", "RDCU-MARK-IDE1"),
                kept_disk(br, 0x82, "IDE disk 2", "RDCU-MARK-IDE2"),
                kept_disk(br, 0x83, "the second stick", "RDCU-MARK-ST2")]
        i13 = I13_MAX
    else:
        nide, stick2, line = 0, True, br.TO_OUT % 0x80
        kept = [kept_disk(br, 0x81, "the second stick", "RDCU-MARK-ST2")]
        i13 = I13_LEFT
    return {"boots": [boot(br, [line])], "e9": "", "marks": 1,
            "files": takeout_files(nide=nide, stick2=stick2), "src": SRC,
            "ide": (IDE1, IDE2)[:nide], "system": "msdos622", "fsck": FSCK_OK, "bios": True,
            "stick2": ST2_FILE if stick2 else None, "kept": kept, "i13": [i13]}


def takeout_taken_reading(br):
    """a --bios two-start reading that is to pass (handover): the driver's take-over in each
    start and each start's own INT 13h probe"""
    return {"boots": [boot(br, [br.TO_OUT % 0x81, br.DRV_TAKEN]),
                      boot(br, [br.TO_OUT % 0x81, br.DRV_TAKEN])],
            "e9": (br.DRV_TAKEN + "\r\n") * 2, "marks": 2,
            "files": takeout_files(starts=2, chk=CHK_OK), "src": SRC, "ide": [IDE1],
            "system": "msdos622", "fsck": FSCK_OK, "bios": True, "stick2": None,
            "kept": [kept_disk(br, 0x81, "IDE disk 1", "RDCU-MARK-IDE1")],
            "i13": [I13_OWN80, I13_OWN80]}


def takeout_cases(br):
    """(name, kind, mutation of a passing --bios reading, the check that must fail)"""
    L = br

    def add_line(s):
        return lambda ev: ev["boots"][0].append(s)

    def drop_line(s):
        return lambda ev: ev["boots"][0].remove(s)

    def i13_set(old, new):
        return lambda ev: ev["i13"].__setitem__(0, ev["i13"][0].replace(old, new))

    def i13_drop(s):
        return lambda ev: ev["i13"].__setitem__(0, ev["i13"][0].replace(s + "\r\n", ""))

    def keep(i, key, v):
        return lambda ev: ev["kept"][i].__setitem__(key, v)

    def setf(name, v):
        return lambda ev: ev["files"].__setitem__(name, v)

    K_TO = "the BIOS's USB disk taken out of its numbers"
    K_READY = "no BIOS disk answered \"not ready\""
    K_NOPATH = "no USB disk whose controller the BIOS does not name"
    K_08 = "start 1: INT 13h 08h on 80h: the kept disks and the USB disk"
    return [
        ("no take-out line", "own80", drop_line(br.TO_OUT % 0x81), K_TO),
        ("two take-out lines", "own80", add_line(br.TO_OUT % 0x82), K_TO),
        ("the own-80h line as well", "own80", add_line(br.TO_SELF), K_TO),
        ("an ambiguous disk", "own80", add_line(br.TO_NOTREADY % 0x81), K_READY),
        ("a USB disk the BIOS does not name", "own80", add_line(br.TO_NOPATH % 0x81), K_NOPATH),
        ("08h one short", "own80", i13_set("I13 08 80 CF=0 AH=00 DL=02", "I13 08 80 CF=0 AH=00 DL=01"), K_08),
        ("08h one more", "own80", i13_set("I13 08 80 CF=0 AH=00 DL=02", "I13 08 80 CF=0 AH=00 DL=03"), K_08),
        ("08h on 80h refused", "own80", i13_set("I13 08 80 CF=0 AH=00 DL=02", "I13 08 80 CF=1 AH=01 DL=02"), K_08),
        ("the number past the kept answers a disk", "own80",
         i13_set("I13 08 82 CF=1 AH=01 DL=82", "I13 08 82 CF=0 AH=00 DL=02"), "start 1: INT 13h 08h on 82h: no disk"),
        ("a kept disk's read mark wrong", "own80", i13_set("RDCU-MARK-IDE1", "RDCU-MARK-ST2"),
         "start 1: IDE disk 1 read as 81h: its mark sector"),
        ("a kept disk's read not said", "own80", i13_drop("I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1"),
         "start 1: IDE disk 1 read as 81h: its mark sector"),
        ("a kept disk's write not said", "own80", i13_drop("I13 WRITE 81 CF=0 AH=00"),
         "start 1: IDE disk 1 written as 81h: the write said"),
        ("a kept disk's sector not written", "own80", keep(0, "written", bytes(512)),
         "IDE disk 1 written as 81h: the mark sector on its image"),
        ("a kept disk's mark sector changed", "own80", keep(0, "sector", b"X" + bytes(511)),
         "IDE disk 1's mark sector on its image after the run"),
        ("the second disk's read mark wrong", "mid", i13_set("RDCU-MARK-IDE2", "RDCU-MARK-IDE1"),
         "start 1: IDE disk 2 read as 82h: its mark sector"),
        ("the second disk's write not said", "mid", i13_drop("I13 WRITE 82 CF=0 AH=00"),
         "start 1: IDE disk 2 written as 82h: the write said"),
        ("the second disk's sector not written", "mid", keep(1, "written", b"RDCU-WROTE-81" + bytes(499)),
         "IDE disk 2 written as 82h: the mark sector on its image"),
        ("three disks counted", "mid", i13_set("I13 08 80 CF=0 AH=00 DL=03", "I13 08 80 CF=0 AH=00 DL=04"), K_08),
        ("the first number past the kept not probed", "max",
         i13_drop("I13 08 84 CF=1 AH=01 DL=84"), "start 1: INT 13h 08h on 84h: no disk"),
        ("the first number past the kept answers a disk", "max",
         i13_set("I13 08 84 CF=1 AH=01 DL=84", "I13 08 84 CF=0 AH=00 DL=04"),
         "start 1: INT 13h 08h on 84h: no disk"),
        ("four disks counted one short", "max",
         i13_set("I13 08 80 CF=0 AH=00 DL=04", "I13 08 80 CF=0 AH=00 DL=03"), K_08),
        ("the third kept disk's write not said", "max", i13_drop("I13 WRITE 83 CF=0 AH=00"),
         "start 1: the second stick written as 83h: the write said"),
        ("the second stick's file missing", "left", setf("ST1.TXT", None),
         "the second stick read as 81h: its file on the USB disk in every start"),
        ("the second stick's file differs", "left", setf("ST1.TXT", b"x"),
         "the second stick read as 81h: its file on the USB disk in every start"),
        ("the second stick's read mark wrong", "left", i13_set("RDCU-MARK-ST2", "RDCU-MARK-IDE1"),
         "start 1: the second stick read as 81h: its mark sector"),
        ("the second stick taken out as well", "left", add_line(br.TO_OUT % 0x81), K_TO),
        ("the second stick read as 82h", "left",
         i13_set("I13 READ 81 CF=0 AH=00 RDCU-MARK-ST2", "I13 READ 82 CF=0 AH=00 RDCU-MARK-ST2"),
         "start 1: the second stick read as 81h: its mark sector"),
    ]


def takeout_two_cases(br):
    """(name, mutation of a passing two-start --bios reading, the check that must fail): the
    first start's probe good and a fault in the one after the restart, which the reading must
    still fail (the restart's own probe is judged, not the first start's)"""
    def probe(i, old, new):
        return lambda ev: ev["i13"].__setitem__(i, ev["i13"][i].replace(old, new))

    def drop(i, s):
        return lambda ev: ev["i13"].__setitem__(i, ev["i13"][i].replace(s + "\r\n", ""))

    def probes(v):
        return lambda ev: ev.__setitem__("i13", v)

    def both(*fs):
        def f(ev):
            for g in fs:
                g(ev)
        return f

    K_P = "the guest's INT 13h probe read in every start"
    K_08 = "start 2: INT 13h 08h on 80h: the kept disks and the USB disk"
    K_RD = "start 2: IDE disk 1 read as 81h: its mark sector"
    K_WR = "start 2: IDE disk 1 written as 81h: the write said"
    return [
        ("the restart's probe missing", probes([I13_OWN80]), K_P),
        ("the restart's probe empty", probe(1, I13_OWN80, ""), K_P),
        ("the restart's disk count refused",
         probe(1, "I13 08 80 CF=0 AH=00 DL=02", "I13 08 80 CF=0 AH=00 DL=FF"), K_08),
        ("the restart's disk count one more",
         probe(1, "I13 08 80 CF=0 AH=00 DL=02", "I13 08 80 CF=0 AH=00 DL=03"), K_08),
        ("the restart's DL=FF and read failure",
         both(probe(1, "I13 08 80 CF=0 AH=00 DL=02", "I13 08 80 CF=0 AH=00 DL=FF"),
              probe(1, "I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1", "I13 READ 81 CF=1 AH=01")), K_08),
        ("the restart's read failed",
         probe(1, "I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1", "I13 READ 81 CF=1 AH=01"), K_RD),
        ("the restart's read mark wrong", probe(1, "RDCU-MARK-IDE1", "RDCU-MARK-ST2"), K_RD),
        ("the restart's write not said", drop(1, "I13 WRITE 81 CF=0 AH=00"), K_WR),
        ("the restart's number past the kept answers a disk",
         probe(1, "I13 08 82 CF=1 AH=01 DL=82", "I13 08 82 CF=0 AH=00 DL=02"),
         "start 2: INT 13h 08h on 82h: no disk"),
        ("the first start's probe empty", probe(0, I13_OWN80, ""),
         "start 1: INT 13h 08h on 80h: the kept disks and the USB disk"),
    ]


V86_LINE = "RDCUDOS: V86 mode, VCPI version 1.00: the VCPI switch"


def reading_v86(br, v86):
    """a --v86 reading of the taken kind that is to pass: the driver's V86 report in each start"""
    crlf = "\r\n"
    ev = reading(br, "taken")
    ev["v86"] = v86
    ev["system"] = br.V86_SYSTEM[v86]
    ev["e9"] = (br.DRV_TAKEN + crlf + V86_LINE + crlf + "RDCUDOS: drives D: E:" + crlf) * 2
    ev["boots"] = [boot(br, [br.DRV_TAKEN, V86_LINE]), boot(br, [br.DRV_TAKEN, V86_LINE])]
    return ev


def v86_cases(br):
    """(name, mutation of a passing --v86 reading, the check that must fail)"""
    K_V86 = "the driver loaded in V86 mode by VCPI in every start"
    K_RAW = "no real-mode line of the driver"

    def drop_all(ev):
        ev["e9"] = ev["e9"].replace(V86_LINE + "\r\n", "")
        for b in ev["boots"]:
            b.remove(V86_LINE)

    def drop_second(ev):
        at = ev["e9"].rfind(V86_LINE)
        ev["e9"] = ev["e9"][:at] + ev["e9"][at + len(V86_LINE) + 2:]
        ev["boots"][1].remove(V86_LINE)

    def swap_text(old, new):
        def f(ev):
            ev["e9"] = ev["e9"].replace(old, new)
            ev["boots"] = [[ln.replace(old, new) for ln in b] for b in ev["boots"]]
        return f

    def raw_too(ev):
        ev["e9"] += br.DRV_RAW + "\r\n"
    return [
        ("no V86 line", drop_all, K_V86),
        ("the V86 line in the first start only", drop_second, K_V86),
        ("the raw switch instead of V86", swap_text(V86_LINE, br.DRV_RAW), K_V86),
        ("a version that is no number", swap_text("version 1.00", "version x.yz"), K_V86),
        ("the switch's name changed", swap_text("the VCPI switch", "the raw switch"), K_V86),
        ("a raw-switch line as well", raw_too, K_RAW),
    ]


def cases(br):
    """(name, expect, mutation of a passing reading, the check that must fail); a mutation
    takes the reading and changes it in place"""
    L = br

    def setf(name, v):
        return lambda ev: ev["files"].__setitem__(name, v)

    def drop_line(i, s):
        return lambda ev: ev["boots"][i].remove(s)

    def e9_drop(s, n=1):
        def f(ev):
            ev["e9"] = ev["e9"].replace(s + "\r\n", "", n)
        return f

    def drop_log(i, s):
        def f(ev):
            ev["boot_logs"][i] = ev["boot_logs"][i].replace(s + "\r\n", "")
        return f

    def first_start_twice(ev):
        ev["boot_logs"][0] += ev["boot_logs"][1]
        ev["boot_logs"][1] = ""
        ev["boots"][1].remove(L.DRV_TAKEN)

    def first_log_twice(ev):
        ev["boot_logs"][0] += ev["boot_logs"][1]
        ev["boot_logs"][1] = ""

    def add_line(i, s):
        return lambda ev: ev["boots"][i].insert(1, s)

    def e9_add(s):
        def f(ev):
            ev["e9"] += s + "\r\n"
        return f

    def both(*fs):
        def f(ev):
            for g in fs:
                g(ev)
        return f

    def wrong_disk(ev):
        b = ev["boots"][0]
        b[b.index("RDCUBOOT: the USB disk QEMU HARDDISK, 2047 MB, is drive 80h")] = \
            "RDCUBOOT: the USB disk QEMU HARDDISK, 2047 MB, is drive 81h"

    def swap_e9(ev):
        ev["e9"] = ev["e9"].replace(L.DRV_BACK, "@@").replace(L.DRV_NOTSERVED, L.DRV_BACK).replace("@@", L.DRV_NOTSERVED)

    def one_boot(ev):
        ev["boots"] = ev["boots"][:1]

    def marks(n):
        return lambda ev: ev.__setitem__("marks", n)

    other = bytes(len(SRC))
    K_DIR = "DIR of C:\\RDCU written in every start"
    K_CPY = "the 64 KB copy on the USB disk equal to its source in every start"
    K_IDR = "IDE disk 1 read as 81h: its file on the USB disk in every start"
    K_IDW = "IDE disk 1 written as 81h: the 64 KB file on its image in every start"
    K_CHK = "CHKDSK of C: whole, nothing found, in every start"
    K_FSCK = br.HOST_FSCK_CHECK

    def ms(ev):
        ev["system"] = "msdos622"

    def fsck(v):
        return lambda ev: ev.__setitem__("fsck", v)

    # the report cut after the end of each of its lines that holds a count of bytes
    cut_ends, at = [], 0
    for ln in CHK_OK.split(b"\n"):
        at += len(ln) + 1
        if b"bytes" in ln:
            cut_ends.append(at)
    return [
        ("no banner", "serve", drop_line(0, L.LDR_BANNER), "the loader's banner in every start"),
        ("the image's disk at 81h", "serve", wrong_disk, "the image's USB disk named drive 80h in every start"),
        ("no serving line", "serve", drop_line(0, L.LDR_SERVE), "the loader serving it as drive 80h in every start"),
        ("the loader stopped", "serve", add_line(0, L.LDR_FAILS[0]), "no failure line of the loader"),
        ("a core exception", "serve", add_line(0, L.LDR_FAILS[1] + "0E 0000"), "no failure line of the loader"),
        ("no USB disk", "serve", add_line(0, "RDCUBOOT: no USB disk of 512-byte sectors with a start sector within 15 s"),
         "no failure line of the loader"),
        ("no mark", "serve", marks(0), "DOS at the end of its AUTOEXEC.BAT 1 time(s)"),
        ("two marks", "serve", marks(2), "DOS at the end of its AUTOEXEC.BAT 1 time(s)"),
        ("two starts counted", "serve", setf("BOOTS.TXT", b"boot\r\nboot\r\n"), "BOOTS.TXT counts 1 start(s)"),
        ("no DIR", "serve", setf("DIR1.TXT", b" Directory of C:\\RDCU\r\n"), K_DIR),
        ("the copy differs", "serve", setf("CPY1.BIN", other), K_CPY),
        ("no copy", "serve", setf("CPY1.BIN", None), K_CPY),
        ("the IDE file differs", "serve", setf("ID11.TXT", IDE2), K_IDR),
        ("the IDE write differs", "serve", setf("IDE1:RDCUW1.BIN", other), K_IDW),
        ("the first start's copy differs", "taken", setf("CPY1.BIN", other), K_CPY),
        ("the second start's copy missing", "taken", setf("CPY2.BIN", None), K_CPY),
        ("the first start's DIR missing", "taken", setf("DIR1.TXT", None), K_DIR),
        ("the first start's IDE read differs", "taken", setf("ID11.TXT", IDE2), K_IDR),
        ("the first start's IDE write missing", "taken", setf("IDE1:RDCUW1.BIN", None), K_IDW),
        ("the first start's CHKDSK found errors", "taken", setf("CHK1.TXT", CHK_BAD), K_CHK),
        ("a driver line", "serve", e9_add(L.DRV_TAKEN), "no line of the driver"),
        ("one start only", "taken", both(one_boot, marks(1)), "the machine started 2 time(s)"),
        ("one mark only", "taken", marks(1), "DOS at the end of its AUTOEXEC.BAT 2 time(s)"),
        ("the second start's banner", "taken", drop_line(1, L.LDR_BANNER), "the loader's banner in every start"),
        ("the second start's serving line", "taken", drop_line(1, L.LDR_SERVE),
         "the loader serving it as drive 80h in every start"),
        ("one take-over", "taken", both(e9_drop(L.DRV_TAKEN), drop_line(1, L.DRV_TAKEN), drop_log(1, L.DRV_TAKEN)),
         "the driver took drive 80h over in every start"),
        ("both take-overs in the first start", "taken", first_start_twice,
         "the driver took drive 80h over in every start"),
        ("a third take-over", "taken", e9_add(L.DRV_TAKEN), "the driver took drive 80h over in every start"),
        ("two take-overs in the first start's log", "taken", first_log_twice,
         "the driver took drive 80h over in every start"),
        ("the driver's banner where the loader serves", "serve", e9_add(L.DRV_BANNER), "no line of the driver"),
        ("one start counted", "taken", setf("BOOTS.TXT", b"boot\r\n"), "BOOTS.TXT counts 2 start(s)"),
        ("CHKDSK found errors", "taken", setf("CHK2.TXT", CHK_BAD), K_CHK),
        ("no CHKDSK", "taken", setf("CHK2.TXT", None), K_CHK),
        ("CHKDSK not run", "taken", setf("CHK1.TXT", b"Bad command or file name\r\n"), K_CHK),
        ("CHKDSK's report cut", "taken", setf("CHK1.TXT", b"\r\nVolume DOS622\r\n"), K_CHK),
        ("MS-DOS's report without its whole line", "taken", setf("CHK1.TXT", CHK_FD), K_CHK),
        ("CHKDSK not found after the undo", "back", both(ms, setf("CHK1.TXT", b"File not found\r\n")), K_CHK),
        ("CHKDSK's help after the undo, a count in it", "back",
         both(ms, setf("CHK1.TXT", b"Usage: CHKDSK [drive:] (sectors of 512 bytes)\r\n")), K_CHK),
        ("FreeDOS's report taken for MS-DOS's", "back", both(ms, setf("CHK1.TXT", CHK_FD)), K_CHK),
        ("the report's closing lines cut", "taken", setf("CHK1.TXT", CHK_OK[:CHK_OK.index(b"Instead")]), K_CHK),
        ("the report's last line cut", "taken", setf("CHK2.TXT", CHK_OK[:CHK_OK.index(b"type HELP")]), K_CHK),
        ("the report's tail not whole", "taken", setf("CHK1.TXT", CHK_OK[:-10]), K_CHK),
        ("the report followed by another line", "taken", setf("CHK1.TXT", CHK_OK + b"one line more\r\n"), K_CHK),
        ("both middle lines of the closing text cut", "taken", setf("CHK1.TXT", CHK_OK.replace(CLOSE_MID, b"")), K_CHK),
        ("a line of the middle cut", "taken", setf("CHK1.TXT", CHK_OK.replace(b"        4,096 bytes in each allocation unit" + CRLF, b"")), K_CHK),
        ("the phrases without their totals", "taken", setf("CHK1.TXT", CHK_PHRASES), K_CHK),
        ("a line twice", "taken", setf("CHK1.TXT", CHK_OK.replace(b"      627,056 bytes free" + CRLF, b"      627,056 bytes free" + CRLF + b"      627,056 bytes free" + CRLF)), K_CHK),
        ("a line before the report", "taken", setf("CHK1.TXT", b"one line before" + CRLF + CHK_OK), K_CHK),
        ("a finding in a report of the right lines", "taken", setf("CHK1.TXT", CHK_OK.replace(b"Volume MS-DOS_6    created", b"Volume lost    created")), K_CHK),
        ("a word more on a line", "taken", setf("CHK1.TXT", CHK_OK.replace(b"627,056 bytes free", b"627,056 bytes free of it")), K_CHK),
        ("a word before a line", "taken", setf("CHK1.TXT", CHK_OK.replace(b"      627,056 bytes free", b"about 627,056 bytes free")), K_CHK),
        ("a usage word in the volume line", "taken", setf("CHK1.TXT", CHK_OK.replace(b"Volume MS-DOS_6", b"Volume usage")), K_CHK),
        ("commas for the numbers", "taken", setf("CHK1.TXT", CHK_OK.replace(b"267,542,528", b",,,").replace(b"6,586,368", b",")), K_CHK),
        ("a finding in the middle of the report", "taken", setf("CHK1.TXT", CHK_OK.replace(b"  260,866", b"Errors found\r\n  260,866")), K_CHK),
        ("a lost cluster in the middle", "taken", setf("CHK1.TXT", CHK_OK.replace(b"  260,866", b"3 lost allocation units\r\n  260,866")), K_CHK),
        ("a usage line in the middle", "taken", setf("CHK1.TXT", CHK_OK.replace(b"  260,866", b"Usage: CHKDSK\r\n  260,866")), K_CHK),
        ("a not found line in the middle", "taken", setf("CHK1.TXT", CHK_OK.replace(b"  260,866", b"File not found\r\n  260,866")), K_CHK),
        ("a syntax line in the middle", "taken", setf("CHK1.TXT", CHK_OK.replace(b"  260,866", b"Syntax\r\n  260,866")), K_CHK),
        ("the host's fsck.fat finding with exit 0", "taken", fsck((0, "Dirty bit is set")), K_FSCK),
        ("the host's fsck.fat exit 1 with clean output", "taken", fsck((1, "fsck.fat 4.2")), K_FSCK),
        ("the host's fsck.fat exit 1", "taken", fsck((1, "Dirty bit is set")), K_FSCK),
        ("the host's fsck.fat exit 1 after the undo", "back", fsck((1, "x")), K_FSCK),
        ("the host's fsck.fat exit 1 after the refusal", "refused", fsck((1, "x")), K_FSCK),
        ("the host's fsck.fat exit 1, FreeDOS", "back", fsck((1, "x")), K_FSCK),
        ("the host's fsck.fat exit 1, serve", "serve", fsck((2, "x")), K_FSCK),
    ] + [("the report cut after its line %d of bytes" % (i + 1), "taken", setf("CHK1.TXT", CHK_OK[:end]), K_CHK)
         for i, end in enumerate(cut_ends)] + [
        ("the stop not said", "taken", e9_add(L.DRV_NOSTOP), "no refusal of the stop"),
        ("the stop refused", "taken", e9_add(L.DRV_REFUSED), "no refusal of the stop"),
        ("the terminal line", "taken", e9_add(L.DRV_LOST), "no terminal line"),
        ("not installed", "taken", e9_add(L.DRV_NOTINST), "the driver installed"),
        ("not served", "taken", e9_add(L.DRV_NOTSERVED), "the driver installed"),
        ("a take-over said though INIT failed", "back", e9_add(L.DRV_TAKEN), "no take-over said where INIT fails"),
        ("no test failure", "back", e9_drop(L.DRV_TFAIL), "the test build's failure after the stop"),
        ("served", "back", e9_drop(L.DRV_NOTSERVED), "drive 80h not served by the driver"),
        ("not served again", "back", both(e9_drop(L.DRV_BACK), drop_line(0, L.DRV_BACK)), "drive 80h served by the loader again"),
        ("installed", "back", e9_drop(L.DRV_NOTINST), "the driver not installed"),
        ("out of order", "back", swap_e9, "the lines in their order"),
        ("the terminal line after the undo", "back", e9_add(L.DRV_LOST), "no terminal line"),
        ("memory taken", "refused", both(e9_drop(L.DRV_NOEMB), drop_line(0, L.DRV_NOEMB)), "the driver refused its memory"),
        ("asked the loader", "refused", e9_add(L.DRV_TAKEN), "the loader never asked"),
        ("served again after the refusal", "refused", e9_add(L.DRV_BACK), "the loader never asked"),
    ]


def run_boot_probe(br, check):
    import struct
    from pathlib import Path
    from tempfile import TemporaryDirectory
    from unittest.mock import patch

    import rm386 as rm

    sector = bytes(range(256)) * 2
    common = ["bootrun.py", "--bs", "x", "--run", "x", "--case", "serve", "--hc", "ehci",
              "--uas-model", "usb-uas", "--system", "fd14", "--host-fsck-deferred"]
    for edd in (False, True):
        args = common + (["--probe-edd"] if edd else [])
        with patch.object(sys, "argv", args), patch.object(br, "run_disk", side_effect=lambda a: a):
            a = br.main()
        check("boot probe: explicit EDD selection %s" % edd, a.probe_edd is edd and a.host_fsck_deferred)
        with TemporaryDirectory() as tmp:
            com = Path(tmp) / "BTI13.COM"
            br.assemble_probe(a.nasm, str(com), True, a.probe_edd, False)
            program = com.read_bytes()
        for failed in (False, True):
            c = rm.CPU()
            c.ip = 0x100
            for seg in (rm.CS, rm.DS, rm.SS, rm.ES):
                c.s[seg] = 0x2000
            c.put(rm.SP, 16, 0xFFFE)
            load = c.lin(rm.CS, c.ip)
            c.mem[load:load + len(program)] = program
            calls, out = [], bytearray()

            def bios(cpu):
                ax = cpu.get(rm.AX, 16)
                dx = cpu.get(rm.DX, 16)
                if edd:
                    dap = cpu.lin(rm.DS, cpu.get(rm.SI, 16))
                    size, reserved, count, off, seg, lba = struct.unpack_from("<BBHHHQ", cpu.mem, dap)
                    calls.append((ax >> 8, dx & 0xFF, size, reserved, count, seg, lba))
                else:
                    off, seg = cpu.get(rm.BX, 16), cpu.s[rm.ES]
                    calls.append((ax, dx, cpu.get(rm.CX, 16), seg))
                addr = ((seg << 4) + off) & 0xFFFFF
                if not failed:
                    cpu.mem[addr:addr + len(sector)] = sector
                cpu.cf = failed
                cpu.put(rm.AX, 16, 0x0400 if failed else 0)

            def dos(cpu):
                ax = cpu.get(rm.AX, 16)
                dx = cpu.get(rm.DX, 16)
                if ax >> 8 == 9:
                    start = cpu.lin(rm.DS, dx)
                    end = cpu.mem.index(ord("$"), start)
                    out.extend(cpu.mem[start:end])
                elif ax >> 8 == 2:
                    out.append(dx & 0xFF)
                else:
                    raise rm.Stop("DOS exit", ax)

            c.ints.update({0x13: bios, 0x21: dos})
            try:
                c.run()
            except rm.Stop as stop:
                status = stop.why, stop.value
            expected_call = (0x42, 0x80, 16, 0, 1, 0x2000, 0) if edd else (0x0201, 0x80, 1, 0x2000)
            expected = b"I13 SECTOR 80 CF=1 AH=04" if failed else (
                b"I13 SECTOR 80 CF=0 AH=00 " + sector.hex().upper().encode("ascii"))
            check("boot probe: EDD %s, BIOS error %s" % (edd, failed),
                  calls == [expected_call] and status == ("DOS exit", 0x4C00) and out == expected + CRLF)


def run_cases(br):
    import copy
    import contextlib
    import io
    n = fails = 0

    def check(name, ok):
        nonlocal n, fails
        n += 1
        if not ok:
            fails += 1
            print("FAIL %s" % name)

    from types import SimpleNamespace
    from unittest.mock import Mock, call, patch

    if os.path.dirname(os.path.abspath(br.__file__)) == HERE:
        run_boot_probe(br, check)

    for model in ("usb-uas", "usb-uas-storejet"):
        a = SimpleNamespace(hc="xhci", uas_model=model)
        _, devices = br.boot_storage(a)
        options = br.device_options(devices)
        auto = model == "usb-uas-storejet"
        check(model + " boot has exactly one LUN",
              len(devices) == (1 if auto else 2) and
              sum("drive=stick" in option for option in options) == 1)
        q = Mock()
        br.hotplug_boot_storage(q, devices)
        expected = [call("device_add", **device) for device in devices]
        expected.append(call("qom-set", path="/machine/peripheral/st0", property="attached", value=True))
        check(model + " boot hotplug adds all devices before attaching", q.cmd.call_args_list == expected)

    # what a reading is to show
    check("expect: serve", br.disk_expect("serve", False, 32) == "serve")
    check("expect: taken at 32 MB", br.disk_expect("handover", False, 32) == "taken")
    check("expect: refused at 4 MB", br.disk_expect("handover", False, 4) == "refused")
    check("expect: back", br.disk_expect("handover", True, 32) == "back")
    # the screen's lines: a line of 81 characters wraps to the next row
    rows = [br.LDR_SERVE[:80], br.LDR_SERVE[80:], "", "C:\\>"] + [""] * 21
    check("wrap: the 81-character line joined", br.LDR_SERVE in br.logical_lines(rows))
    check("wrap: the next line its own", "C:\\>" in br.logical_lines(rows))
    rows = ["A" * 79, "B"] + [""] * 23
    check("wrap: a line of 79 characters not joined", br.logical_lines(rows) == ["A" * 79, "B"])
    # the order of lines
    check("order: in order", br.order("A x B x C", ("A", "B", "C")))
    check("order: out of order", not br.order("B x A", ("A", "B")))
    check("order: one line twice", not br.order("A x B", ("A", "B", "A")))
    check("order: missing", not br.order("A x B", ("A", "C")))
    # the batch file
    bat = br.disk_batch("msdos622", "serve", 2)
    lines = bat.split("\r\n")
    check("batch: CRLF, ends with the mark", lines[-2] == "ECHO RDCU-READY" and lines[-1] == "")
    check("batch: no CHKDSK where no driver", "CHKDSK" not in bat)
    check("batch: CHKDSK with the driver", "CHKDSK C: > C:\\RDCU\\CHK%S%.TXT" in br.disk_batch("msdos622", "taken", 1))
    check("batch: no CHKDSK for FreeDOS (its CHKDSK reads no FAT32)", "CHKDSK" not in br.disk_batch("fd14", "taken", 1))
    check("batch: CHKDSK after the undo and after the refusal",
          all("CHKDSK C: > C:\\RDCU\\CHK%S%.TXT" in br.disk_batch("msdos622", e, 1) for e in ("back", "refused")))
    check("batch: the start's number before the count", lines.index("IF EXIST C:\\RDCU\\BOOTS.TXT SET S=2") <
          lines.index("ECHO boot>> C:\\RDCU\\BOOTS.TXT") and
          lines.index("IF NOT EXIST C:\\RDCU\\BOOTS.TXT SET S=1") < lines.index("ECHO boot>> C:\\RDCU\\BOOTS.TXT"))
    check("batch: the start counted first", lines.index("ECHO boot>> C:\\RDCU\\BOOTS.TXT") < lines.index("DIR C:\\RDCU > C:\\RDCU\\DIR%S%.TXT"))
    check("batch: the copy named by its start", "COPY C:\\RDCU\\SRC64.BIN C:\\RDCU\\CPY%S%.BIN > C:\\RDCU\\COPY%S%.TXT" in lines)
    check("batch: both IDE disks read", "COPY D:\\RDCUIDE.TXT C:\\RDCU\\ID1%S%.TXT >> C:\\RDCU\\COPY%S%.TXT" in lines
          and "COPY E:\\RDCUIDE.TXT C:\\RDCU\\ID2%S%.TXT >> C:\\RDCU\\COPY%S%.TXT" in lines)
    check("batch: both IDE disks written", "COPY C:\\RDCU\\SRC64.BIN D:\\RDCUW%S%.BIN >> C:\\RDCU\\COPY%S%.TXT" in lines
          and "COPY C:\\RDCU\\SRC64.BIN E:\\RDCUW%S%.BIN >> C:\\RDCU\\COPY%S%.TXT" in lines)
    # a new start opened before the snapshot that shows it is kept
    check("start: the mark gone opens a start", br.next_start([["a"]], True, False) == ([["a"], []], False))
    check("start: the mark still there", br.next_start([["a"]], True, True) == ([["a"]], True))
    check("start: no mark yet", br.next_start([["a"]], False, False) == ([["a"]], False))
    # CHKDSK's reports
    check("chkdsk: MS-DOS's whole report", br.chkdsk_ok("msdos622", CHK_OK.decode()))
    check("chkdsk: a healthy report with other counts of files", br.chkdsk_ok("msdos622", CHK_OK2.decode()))
    check("chkdsk: a report of a volume of another name", br.chkdsk_ok("msdos622", CHK_OK.replace(b"MS-DOS_6   ", b"NO NAME").decode()))
    check("chkdsk: FreeDOS's report is no report", not br.chkdsk_ok("fd14", CHK_FD.decode()))
    check("chkdsk: a whole report of another system", not br.chkdsk_ok("fd14", CHK_OK.decode()))
    check("fsck: asked for each reading", all(br.HOST_FSCK_CHECK in br.disk_verdict(e, reading(br, e)) for e in ("serve", "taken", "back", "refused")))
    check("fsck: FreeDOS reading has no CHKDSK check", "CHKDSK of C: whole, nothing found, in every start" not in br.disk_verdict("back", reading(br, "back")))
    def host_check(*steps, partition_size=512, valid=True, info=None):
        mbr = bytearray(512)
        mbr[510:] = b"\x55\xAA"
        if valid:
            mbr[450] = 6
            mbr[454:462] = bytes((1, 0, 0, 0, 1, 0, 0, 0))
        raw = io.BytesIO(mbr + bytes(partition_size))
        with patch.object(br.subprocess, "run", side_effect=steps) as run, \
             patch.object(br, "open", create=True, side_effect=(raw, io.BytesIO())), \
             patch.object(br.os, "remove"):
            result = br.host_fsck("stick.qcow2", None, "run", info)
        return result, run.call_count

    def wsl(rc, output):
        return subprocess.CompletedProcess([], rc, output)

    no_checker, calls = host_check(None, wsl(1, b"fsck.fat is missing or not executable in WSL\n"))
    ev = reading(br, "taken")
    ev["fsck"] = no_checker
    ck = br.disk_verdict("taken", ev)
    check("fsck: missing checker fails the overall reading by default",
          calls == 2 and ck.get(br.HOST_FSCK_CHECK) is False and not all(ck.values()))
    for deferred, state, exit_code, leg in ((False, "incomplete", 1, "FAIL"), (True, "deferred", 3, "INCOMPLETE")):
        ev["host_fsck_deferred"] = deferred
        res = {"checks": br.disk_verdict("taken", ev)}
        a = SimpleNamespace(case="handover", system="msdos622", hc="ehci")
        out, saved = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), patch.object(br, "open", create=True) as output:
            output.return_value.__enter__.return_value = saved
            br.report_host_fsck(res, no_checker, deferred)
            rc = br.finish_disk_run(a, "taken", "run", res)
        record = json.loads(saved.getvalue())
        check("fsck: unavailable result and exit with deferral %s" % deferred,
              rc == exit_code and record["ok"] is False and record["incomplete"] is deferred
              and record["state"] == leg
              and record["checks"][br.HOST_FSCK_CHECK] == ("DEFERRED" if deferred else False)
              and record.get("host_fsck") == state and record["fsck"]["status"] == "NOT RUN"
              and record["fsck"]["reason"] == no_checker[1]
              and ('"host_fsck": "%s"' % state) in out.getvalue()
              and (br.FSCK_DEFERRED if deferred else "INCOMPLETE: " + br.HOST_FSCK_CHECK)
              in out.getvalue()
              and (": %s {" % leg) in out.getvalue()
              and (("INCOMPLETE: every check true but %s" % br.HOST_FSCK_CHECK) in out.getvalue()) is deferred)
    # a deferred host fsck never passes a leg: not true, the leg INCOMPLETE, exit 3
    ck = br.disk_verdict("taken", ev)
    check("fsck: deferred check reads DEFERRED, not true", ck.get(br.HOST_FSCK_CHECK) == "DEFERRED")
    check("fsck: deferred leg is INCOMPLETE", br.leg_state(ck) == "INCOMPLETE" and br.LEG_EXIT["INCOMPLETE"] == 3)
    check("fsck: leg states", br.leg_state({}) == "FAIL" and br.leg_state({"a": True}) == "PASS"
          and br.leg_state({"a": True, br.HOST_FSCK_CHECK: True}) == "PASS"
          and br.leg_state({"a": False, br.HOST_FSCK_CHECK: "DEFERRED"}) == "FAIL"
          and br.leg_state({"a": "DEFERRED", br.HOST_FSCK_CHECK: True}) == "FAIL"
          and br.leg_state({"a": 1, br.HOST_FSCK_CHECK: True}) == "FAIL"
          and br.leg_state({br.HOST_FSCK_CHECK: False}) == "FAIL"
          and br.leg_state({br.HOST_FSCK_CHECK: "DEFERRED"}) == "INCOMPLETE")
    for deferred in (False, True):
        res = {"checks": {"a": True, br.HOST_FSCK_CHECK: "DEFERRED" if deferred else True}}
        out, saved = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), patch.object(br, "open", create=True) as output:
            output.return_value.__enter__.return_value = saved
            rc = br.finish_disk_run(SimpleNamespace(case="serve", system="fd14", hc="ehci"), "serve", "run", res)
        record = json.loads(saved.getvalue())
        check("fsck: finish with deferral %s" % deferred,
              (rc, record["ok"], record["incomplete"]) == ((3, False, True) if deferred else (0, True, False)))
    for name in ("CHK2.TXT", "CPY2.BIN", "IDE1:RDCUW2.BIN"):
        bad = copy.deepcopy(ev)
        del bad["files"][name]
        check("fsck: deferred checker still requires " + name, not all(br.disk_verdict("taken", bad).values()))

    for label, (result, calls), count, reason in (
            ("missing WSL", host_check(None, FileNotFoundError("wsl")), 2, "starting WSL"),
            ("no distribution", host_check(None, wsl(1, "No WSL distribution".encode("utf-16-le"))),
             2, "No WSL distribution"),
            ("WSL absent", host_check(None, wsl(1, b"The Windows Subsystem for Linux is not installed.\n")),
             2, "is not installed"),
            ("checker exec failure", host_check(None, wsl(126, b"bootrun fsck.fat started\nsh: cannot execute fsck.fat\n")),
             2, "cannot execute fsck.fat")):
        check("fsck: " + label + " is NOT RUN with a reason",
              calls == count and result[0] is None and reason in result[1]
              and br.fsck_verdict(result) == "incomplete" and br.fsck_verdict(result, True) == "deferred")

    for label, (result, calls), count, reason in (
            ("conversion failure", host_check(subprocess.CalledProcessError(1, "convert", output=b"bad image")),
             1, "bad image"),
            ("conversion timeout", host_check(subprocess.TimeoutExpired("convert", 1)), 1, "converting the USB overlay timed out"),
            ("invalid partition", host_check(None, valid=False), 1, "no valid first MBR partition"),
            ("truncated partition", host_check(None, partition_size=0), 1, "extends beyond the converted image"),
            ("unreadable partition", host_check(None, wsl(1, b"USB partition is unreadable in WSL: /part.img\n")),
             2, "USB partition is unreadable in WSL"),
            ("unexpected WSL exit", host_check(None, wsl(1, b"unexpected failure\n")), 2, "unexpected failure")):
        ev["fsck"] = result
        overall = br.disk_verdict("taken", ev)
        check("fsck: " + label + " fails even with deferral",
              calls == count and reason in result[1] and br.fsck_verdict(result, True) == "fail"
              and overall.get(br.HOST_FSCK_CHECK) is False and not all(overall.values()))

    clean = b"bootrun fsck.fat started\nfsck.fat 4.2\npart.img: 1464 files, 3772/261557 clusters\n"
    hint = b"Free cluster summary wrong (257891 vs. really 257873)\nAuto-correcting.\nLeaving filesystem unchanged.\n"
    # the FSInfo hint: accepted on FreeDOS 1.4 only (fd_ok), never on MS-DOS 6.22
    for rc, output, ms_ok, fd_ok in ((0, clean, True, True), (2, clean, False, False), (1, clean, False, False),
                                     (0, clean + b"Dirty bit is set.\n", False, False),
                                     (1, clean + hint, False, True),
                                     (1, clean + hint + b"FATs differ.\n", False, False),
                                     (0, clean + hint + b"FATs differ.\n", False, False),
                                     (1, clean + b"Auto-correcting.\n", False, False)):
        result, calls = host_check(None, wsl(rc, output))
        ev["fsck"] = result
        fd = reading(br, "back")
        fd["fsck"] = result
        check("fsck: checker output %r, exit %d" % (output, rc),
              calls == 2 and result[0] == rc
              and (br.fsck_verdict(result, True, "msdos622") == "ok") is ms_ok
              and (br.fsck_verdict(result, True, "fd14") == "ok") is fd_ok
              and (br.fsck_verdict(result, True) == "ok") is ms_ok
              and (br.leg_state(br.disk_verdict("taken", ev)) == "PASS") is ms_ok
              and (br.leg_state(br.disk_verdict("back", fd)) == "PASS") is fd_ok)
    # the partition checked, its hash kept for the link from the overlay to the run
    info = {}
    result, calls = host_check(None, wsl(0, clean), info=info)
    import hashlib
    check("fsck: the checked partition's LBA, size and SHA-256 kept",
          result[0] == 0 and info == {"partition_lba": 1, "partition_sectors": 1,
                                      "partition_sha256": hashlib.sha256(bytes(512)).hexdigest()})
    # a saved overlay checked later (fsckover.py): tied to its run, its verdict written in
    base = "1fb2d50e" * 8
    run_res = {"host_fsck": "deferred", "system": "msdos622", "checks": {"a": True, br.HOST_FSCK_CHECK: "DEFERRED"},
               "overlay": {"base_sha256": base}}
    chain = [{"format": "qcow2"}, {"format": "raw", "filename": "disk.img"}]
    log = "sha256 %s dos622.img\r\nsha256 %s qemu.exe\r\n" % (base, "0" * 64)
    check("saved: the run's overlay accepted", br.saved_link_refusal(run_res, chain, base) is None
          and br.saved_link_refusal(run_res, chain, base, log) is None)
    for name, res2, chain2, sha2, log2 in (
            ("a run whose fsck was not deferred", dict(run_res, host_fsck="ok"), chain, base, None),
            ("a run that failed its fsck", dict(run_res, host_fsck="fail"), chain, base, None),
            ("a run of no known system", dict(run_res, system=None), chain, base, None),
            ("a run with no base hash", dict(run_res, overlay={}), chain, base, None),
            ("a run with no base hash and no base file", dict(run_res, overlay={}), chain, None, None),
            ("another base image", run_res, chain, "4aabb08c" * 8, None),
            ("no base file", run_res, chain, None, None),
            ("an overlay over two images", run_res, chain + [{"format": "raw"}], base, None),
            ("a raw image, not an overlay", run_res, chain[1:], base, None),
            ("a qcow2 base", run_res, [{"format": "qcow2"}, {"format": "qcow2"}], base, None),
            ("a log without the base hash", run_res, chain, base, "sha256 %s dos622.img\r\n" % ("0" * 64)),
            ("a log naming the hash in another line", run_res, chain, base, "base %s\r\n" % base)):
        check("saved: %s refused" % name, br.saved_link_refusal(res2, chain2, sha2, log2) is not None)
    saved = {"overlay": "stick.qcow2", "base_sha256": base}
    part = "ab" * 32
    for name, system, fs, info2, want, state in (
            ("clean", "msdos622", (0, "fsck.fat 4.2\npart.img: 1 files, 1/2 clusters"), {}, None, "PASS"),
            ("a finding", "msdos622", (1, "Dirty bit is set."), {}, None, "FAIL"),
            ("the hint on MS-DOS", "msdos622", (1, hint.decode()), {}, None, "FAIL"),
            ("the hint on FreeDOS", "fd14", (1, hint.decode()), {}, None, "PASS"),
            ("a fault", "fd14", (-1, "converting the USB overlay: bad"), {}, None, "FAIL"),
            ("the run's partition", "fd14", (0, ""), {"partition_sha256": part}, part, "PASS"),
            ("no checker", "fd14", (None, "no WSL"), {}, None, None),
            ("another partition", "fd14", (0, ""), {"partition_sha256": "cd" * 32}, part, None),
            ("no partition extracted", "fd14", (0, ""), {}, part, None)):
        res2 = copy.deepcopy(run_res)
        res2["system"] = system
        if want:
            res2["overlay"]["partition_sha256"] = want
        before = copy.deepcopy(res2)
        got, why = br.apply_saved_fsck(res2, fs, info2, saved)
        if state is None:
            ok = got is None and why and res2 == before
        else:
            ok = (got == state and why is None and res2["state"] == state and res2["ok"] is (state == "PASS")
                  and res2["incomplete"] is False and res2["host_fsck"] == ("ok" if state == "PASS" else "fail")
                  and res2["checks"][br.HOST_FSCK_CHECK] is (state == "PASS") and res2["checks"]["a"] is True
                  and res2["fsck"]["checked"] == "saved overlay"
                  and res2["fsck_saved"]["base_sha256"] == base
                  and res2["fsck_saved"]["link"] == ("partition SHA-256" if want else "base image SHA-256"))
        check("saved: %s" % name, ok)
    res2 = copy.deepcopy(run_res)
    res2["checks"]["a"] = False
    check("saved: a clean fsck does not pass a failed leg",
          br.apply_saved_fsck(res2, (0, ""), {}, saved)[0] == "FAIL" and res2["ok"] is False)
    check("expect: refused at 10 MB", br.disk_expect("handover", False, 10) == "refused")
    check("expect: taken at 11 MB", br.disk_expect("handover", False, 11) == "taken")
    check("chkdsk: an empty report", not br.chkdsk_ok("fd14", ""))
    for t in ("C:\\RDCU\\CPY%S%.BIN", "C:\\RDCU\\ID1%S%.TXT", "D:\\RDCUW%S%.BIN", "E:\\RDCUW%S%.BIN"):
        d = "IF EXIST %s DEL %s" % (t, t)
        check("batch: %s deleted before its copy" % t, d in lines and
              lines.index(d) < min(i for i, ln in enumerate(lines) if ln.startswith("COPY ") and t in ln))
    check("batch: FreeDOS's path", "PATH C:\\FREEDOS\\BIN" in br.disk_batch("fd14", "serve", 0))
    check("batch: no IDE disk", "D:" not in br.disk_batch("msdos622", "serve", 0))
    # --bios stock-floppy-first: the batch, the take-out lines and the guest's INT 13h calls
    check("batch: the guest's INT 13h program run with --bios",
          "C:\\RDCU\\BTI13.COM > C:\\RDCU\\I13%S%.TXT" in br.disk_batch("msdos622", "serve", 1, bios=True))
    check("batch: drive 80h probe with --uas-model",
          "C:\\RDCU\\BTI13.COM > C:\\RDCU\\I13%S%.TXT" in br.disk_batch("msdos622", "taken", 0, uas=True))
    check("batch: no INT 13h program without --bios or --uas-model", "BTI13" not in br.disk_batch("msdos622", "serve", 1))
    check("batch: the second stick read where no IDE disk is beside it",
          "COPY D:\\RDCUS2.TXT C:\\RDCU\\ST%S%.TXT >> C:\\RDCU\\COPY%S%.TXT" in
          br.disk_batch("msdos622", "serve", 0, stick2=True))
    check("batch: the second stick read after the IDE disks",
          "COPY E:\\RDCUS2.TXT C:\\RDCU\\ST%S%.TXT >> C:\\RDCU\\COPY%S%.TXT" in
          br.disk_batch("msdos622", "serve", 1, stick2=True))
    sb = br.disk_batch("msdos622", "serve", 0, stick2=True)
    check("batch: the second stick's file deleted before its copy",
          "IF EXIST C:\\RDCU\\ST%S%.TXT DEL C:\\RDCU\\ST%S%.TXT" in sb and
          sb.index("IF EXIST C:\\RDCU\\ST%S%.TXT DEL C:\\RDCU\\ST%S%.TXT") < sb.index("COPY D:\\RDCUS2.TXT"))
    check("takeout: a disk taken out", br.takeout_outcomes([br.TO_OUT % 0x82]) == (0, [0x82], [], []))
    check("takeout: the own 80h, an ambiguous disk and one with no path",
          br.takeout_outcomes([br.TO_SELF, br.TO_NOTREADY % 0x81, br.TO_NOPATH % 0x82]) == (1, [], [0x81], [0x82]))
    check("takeout: no line, nothing", br.takeout_outcomes([]) == (0, [], [], []))
    calls = br.i13_calls(I13_OWN80)
    check("i13: 08h on 80h", calls["08"].get(0x80) == (0, 0, 2))
    check("i13: the read's text", calls["read"].get(0x81) == (0, 0, "RDCU-MARK-IDE1"))
    check("i13: a read refused", calls["read"].get(0x82) == (1, 1, ""))
    check("i13: the write", calls["write"].get(0x81) == (0, 0))
    check("i13: another line ignored", br.i13_calls("I13 nonsense\r\n") == {"08": {}, "read": {}, "write": {}})
    check("wrote: the sector of drive 81h", br.wrote_sector(0x81) == b"RDCU-WROTE-81" + bytes(499))
    check("wrote: the sector is 512 bytes", len(br.wrote_sector(0xFF)) == 512)
    # --v86: CONFIG.SYS of each DOS
    sysnames = br.V86_SYSTEM
    check("v86: one option for each system", sysnames == {"emm386": "msdos622", "jemm": "fd14"})
    cm = br.v86_config_sys("emm386", True).split("\r\n")
    check("v86: MS-DOS's lines, HIMEM.SYS before EMM386.EXE RAM",
          cm[:3] == ["DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE RAM", "DOS=HIGH,UMB"])
    check("v86: MS-DOS's driver last, CRLF to the end", cm[-2] == "DEVICE=C:\\RDCU\\RDCUDOS.SYS" and cm[-1] == "")
    check("v86: MS-DOS: VCPI not turned off", "NOVCPI" not in "".join(cm))
    for case in ("load", "nofile", "loader", "measure", "core", "serve"):
        check("v86: refused for --case %s" % case, br.v86_refusal("emm386", case, "msdos622") is not None)
    check("v86: refused for another system", br.v86_refusal("emm386", "handover", "fd14") is not None
          and br.v86_refusal("jemm", "handover", "msdos622") is not None)
    check("v86: fitting options not refused", br.v86_refusal("emm386", "handover", "msdos622") is None
          and br.v86_refusal("jemm", "handover", "fd14") is None and br.v86_refusal(None, "core", "fd14") is None)
    save, got = sys.argv, None
    try:
        sys.argv = ["bootrun.py", "--bs", "x", "--run", "x", "--case", "core", "--v86", "emm386"]
        try:
            br.main()
        except SystemExit as e:
            got = str(e.code)
    finally:
        sys.argv = save
    check("v86: main refuses --case core before it reads anything", got is not None and "--v86 emm386 needs" in got)
    check("v86: MS-DOS without the driver", "RDCUDOS" not in br.v86_config_sys("emm386", False))
    cj = br.v86_config_sys("jemm", True).split("\r\n")
    check("v86: FreeDOS's JEMMEX alone, then DOS=HIGH,UMB", cj[:2] == ["DEVICE=C:\\FREEDOS\\BIN\\JEMMEX.EXE", "DOS=HIGH,UMB"])
    check("v86: FreeDOS has neither HIMEMX nor JEMM386", "HIMEMX" not in "".join(cj) and "JEMM386" not in "".join(cj))
    check("v86: FreeDOS's driver last", cj[-2] == "DEVICE=C:\\RDCU\\RDCUDOS.SYS" and cj[-1] == "")
    for v, nmgr in (("emm386", 2), ("jemm", 1)):
        plain = br.hostrun.config_sys(br.V86_SYSTEM[v], "none", True).split("\r\n")[2:]
        check("v86: %s: the rest of CONFIG.SYS as the plain legs have it" % v, br.v86_config_sys(v, True).split("\r\n")[nmgr + 1:] == plain)
    # the readings that are to pass
    for v in ("emm386", "jemm"):
        ev = reading_v86(br, v)
        ck = br.disk_verdict("taken", ev)
        bad = [k for k, x in ck.items() if not x]
        check("v86 %s: passes%s" % (v, (" (failed: %s)" % "; ".join(bad)) if bad else ""), not bad and len(ck) > 8)
        check("v86 %s: its two checks asked" % v, "the driver loaded in V86 mode by VCPI in every start" in ck
              and "no real-mode line of the driver" in ck)
        for name, mut, key in v86_cases(br):
            ev = copy.deepcopy(reading_v86(br, v))
            mut(ev)
            ck = br.disk_verdict("taken", ev)
            check("v86 %s: %s fails" % (v, name), key in ck and ck[key] is False)
    check("v86: no check of it without the option", "the driver loaded in V86 mode by VCPI in every start" not in br.disk_verdict("taken", reading(br, "taken")))
    # The core-only path has no UAS probe evidence.
    save, run_loader = sys.argv, br.run_loader
    try:
        br.run_loader = lambda args: "accepted without probe evidence"
        for hc in ("ehci", "xhci"):
            sys.argv = ["bootrun.py", "--bs", "x", "--run", "x", "--case", "core",
                        "--hc", hc, "--uas-model", "bridge"]
            errors = io.StringIO()
            with contextlib.redirect_stderr(errors):
                try:
                    br.main()
                    refused = False
                except SystemExit as e:
                    refused = e.code == 2 and "--uas-model needs" in errors.getvalue()
            check("core: %s refuses UAS without probe evidence" % hc, refused)
    finally:
        sys.argv, br.run_loader = save, run_loader
    # A normal DOS boot and file copy can succeed through BOT or without an INT 13h probe.
    uas = ("dos: storage: descriptor c0330/9/0 if 0 alt 0 subclass 06 protocol 50 endpoints 2\n"
           "dos: storage: descriptor c0330/9/0 if 0 alt 1 subclass 06 protocol 62 endpoints 4\n"
           "dos: storage: probe c0330/9/0 device 1234:0000 speed 2 descriptors 2 bound 0/1/62\n")
    sector = bytes(range(256)) * 2
    direct = "I13 SECTOR 80 CF=0 AH=00 " + sector.hex() + "\n"
    for e in ("serve", "taken"):
        want = 2 if e == "taken" else 1
        log = uas + (br.DRV_BANNER + "\n" + uas if e == "taken" else "")
        ev = reading(br, e)
        ev.update(uas_location="c0330/9/0", boot_logs=[log] * want, sector80=sector,
                  i13=[direct] * want)
        check("UAS %s: target and drive 80h sector pass" % e, all(br.disk_verdict(e, ev).values()))
        for name, changed in (
            ("BOT loader", log.replace("0/1/62", "0/0/50", 1)),
            ("wrong loader port", log.replace("/9/0", "/5/0", 3)),
            ("unadvertised alternate", log.replace("bound 0/1/62", "bound 0/2/62", 1)),
            ("SuperSpeed loader", log.replace("speed 2", "speed 3", 1)),
        ):
            bad = dict(ev, boot_logs=[log] * (want - 1) + [changed])
            check("UAS %s: %s rejected" % (e, name), not all(br.disk_verdict(e, bad).values()))
        for name, changed in (
            ("missing sector", ""),
            ("wrong drive", direct.replace("SECTOR 80", "SECTOR 81")),
            ("failed read", direct.replace("CF=0", "CF=1")),
            ("wrong sector", direct.replace(sector.hex(), (sector[:-1] + b"\x00").hex())),
        ):
            bad = dict(ev, i13=[direct] * (want - 1) + [changed])
            check("UAS %s: %s rejected" % (e, name), not all(br.disk_verdict(e, bad).values()))
        if e == "taken":
            for name, changed in (
                ("BOT driver", uas.replace("0/1/62", "0/0/50")),
                ("missing driver bind", ""),
            ):
                bad = dict(ev, boot_logs=[log, uas + br.DRV_BANNER + "\n" + changed])
                check("UAS hand-over: %s rejected" % name, not all(br.disk_verdict(e, bad).values()))
    # the readings that are to pass
    for e in ("serve", "taken", "back", "refused"):
        ck = br.disk_verdict(e, reading(br, e))
        bad = [k for k, v in ck.items() if not v]
        check("%s: passes%s" % (e, (" (failed: %s)" % "; ".join(bad)) if bad else ""), not bad and len(ck) > 8)
    ev = reading(br, "serve")
    ev["files"] = files(nide=2, chk=None)
    ev["ide"] = [IDE1, IDE2]
    ck = br.disk_verdict("serve", ev)
    check("serve with two IDE disks: passes", all(ck.values()) and "IDE disk 2 written as 82h: the 64 KB file on its image in every start" in ck)
    ev["files"]["IDE2:RDCUW1.BIN"] = None
    check("serve with two IDE disks: the second not written", not br.disk_verdict("serve", ev)["IDE disk 2 written as 82h: the 64 KB file on its image in every start"])
    # the --bios readings that are to pass
    for kind in ("own80", "mid", "left", "max"):
        ck = br.disk_verdict("serve", takeout_reading(br, kind))
        bad = [k for k, v in ck.items() if not v]
        check("takeout %s: passes%s" % (kind, (" (failed: %s)" % "; ".join(bad)) if bad else ""),
              not bad and "the BIOS's USB disk taken out of its numbers" in ck)
    ck = br.disk_verdict("serve", takeout_reading(br, "mid"))
    check("takeout mid: the kept disks counted and the next number no disk",
          ck.get("start 1: INT 13h 08h on 80h: the kept disks and the USB disk") is True and
          ck.get("start 1: INT 13h 08h on 83h: no disk") is True)
    ck = br.disk_verdict("serve", takeout_reading(br, "max"))
    check("takeout max: three kept disks counted, the USB disk, and 84h no disk",
          ck.get("start 1: INT 13h 08h on 80h: the kept disks and the USB disk") is True and
          ck.get("start 1: INT 13h 08h on 84h: no disk") is True)
    check("takeout max: the second stick read as 83h",
          ck.get("the second stick read as 83h: its file on the USB disk in every start") is True)
    ck = br.disk_verdict("serve", takeout_reading(br, "left"))
    check("takeout left: the second stick's file", ck.get("the second stick read as 81h: its file on the USB disk in every start") is True)
    # each fault, its check failing
    for name, e, mut, key in cases(br):
        ev = copy.deepcopy(reading(br, e))
        mut(ev)
        ck = br.disk_verdict(e, ev)
        check("%s: %s fails" % (e, name), key in ck and ck[key] is False)
    for name, kind, mut, key in takeout_cases(br):
        ev = copy.deepcopy(takeout_reading(br, kind))
        mut(ev)
        ck = br.disk_verdict("serve", ev)
        check("%s: %s fails" % (kind, name), key in ck and ck[key] is False)
    # the two-start --bios reading: each start's own probe judged
    ck = br.disk_verdict("taken", takeout_taken_reading(br))
    bad = [k for k, v in ck.items() if not v]
    check("takeout two starts: passes%s" % ((" (failed: %s)" % "; ".join(bad)) if bad else ""), not bad)
    check("takeout two starts: each start's probe judged",
          ck.get("start 1: INT 13h 08h on 80h: the kept disks and the USB disk") is True and
          ck.get("start 2: INT 13h 08h on 80h: the kept disks and the USB disk") is True)
    for name, mut, key in takeout_two_cases(br):
        ev = copy.deepcopy(takeout_taken_reading(br))
        mut(ev)
        ck = br.disk_verdict("taken", ev)
        check("two starts: %s fails" % name, key in ck and ck[key] is False)
    # --stick2: RDCUBOOT.CFG as the loader reads it decides whether the reading may run
    check("cfg: a switch alone", br.cfg_options("/NOXHCI") == {"/NOXHCI"})
    check("cfg: lower case", br.cfg_options("/noxhci") == {"/NOXHCI"})
    check("cfg: after another switch's number", br.cfg_options("/WAIT:5 /NOXHCI") == {"/WAIT:", "/NOXHCI"})
    check("cfg: no space before the slash", br.cfg_options("X/NOXHCI") == {"/NOXHCI"})
    check("cfg: CR and LF after it", br.cfg_options("/NOXHCI\r\n") == {"/NOXHCI"})
    check("cfg: two switches beside each other", br.cfg_options("/NOXHCI/NOUHCI") == {"/NOXHCI", "/NOUHCI"})
    check("cfg: a switch after a number's name", br.cfg_options("/DISK:1/NOXHCI") == {"/DISK:", "/NOXHCI"})
    check("cfg: /S before a slash", br.cfg_options("/S/NOXHCI") == {"/S", "/NOXHCI"})
    check("cfg: text after ';' is a comment", br.cfg_options("; /NOXHCI") == set())
    check("cfg: a commented switch with no newline after it", br.cfg_options("x ; y /NOXHCI") == set())
    check("cfg: the comment ends at the line's end", br.cfg_options("; x\n/NOXHCI") == {"/NOXHCI"})
    check("cfg: a switch cut by a comment", br.cfg_options("/NOX;HCI\n") == set())
    check("cfg: a switch with a suffix", br.cfg_options("/NOXHCIX") == set())
    check("cfg: a switch with a suffix that holds another", br.cfg_options("/NOXHCINOEHCI") == set())
    check("cfg: /S not found in /STICK", br.cfg_options("/STICK") == set())
    check("cfg: a switch beyond 4,096 bytes", br.cfg_options("X" * 4096 + "/NOXHCI") == set())
    check("cfg: a switch cut at 4,096 bytes", br.cfg_options("X" * 4090 + " /NOXHCI") == set())
    check("cfg: a switch within 4,096 bytes", br.cfg_options("X" * 4080 + "/NOXHCI") == {"/NOXHCI"})
    check("cfg: text after a NUL", br.cfg_options("/NOXHCI\x00/NOUHCI") == {"/NOXHCI"})
    check("cfg: no file", br.cfg_options(None) == set())
    check("stick2: the second stick's switch and not the boot stick's",
          br.stick2_refusal("ehci", "xhci", "/NOXHCI") is None)
    check("stick2: a commented switch refused", br.stick2_refusal("ehci", "xhci", "; /NOXHCI") is not None)
    check("stick2: a suffixed switch refused", br.stick2_refusal("ehci", "xhci", "/NOXHCIX") is not None)
    check("stick2: a switch beyond 4,096 bytes refused",
          br.stick2_refusal("ehci", "xhci", "X" * 4096 + "/NOXHCI") is not None)
    check("stick2: a switch cut at 4,096 bytes refused",
          br.stick2_refusal("ehci", "xhci", "X" * 4090 + " /NOXHCI") is not None)
    check("stick2: the boot stick's switch as well refused",
          br.stick2_refusal("ehci", "xhci", "/NOXHCI /NOEHCI") is not None)
    check("stick2: a suffix holding both names refused",
          br.stick2_refusal("ehci", "xhci", "/NOXHCINOEHCI") is not None)
    check("stick2: no configuration refused", br.stick2_refusal("ehci", "xhci", None) is not None)
    check("stick2: an empty configuration refused", br.stick2_refusal("ehci", "xhci", "") is not None)
    check("stick2: the other controller's switch", br.stick2_refusal("xhci", "ehci", "/NOEHCI") is None)
    print("rigtest: %d checks, %d failed" % (n, fails))
    return 1 if fails else 0


# altered copies of bootrun.py: (search text, replacement, what it undoes); each must make
# the cases above fail
ALTER = [
    ('    hostrun.add_storage_devices(q, devices)\r\n',
     '    for device in devices:\r\n        q.cmd("device_add", **device)\r\n', "the bridge attach step"),
    ('    return controller, hostrun.storage_devices(disk)',
     '    devices = hostrun.storage_devices(disk)\r\n'
     '    if disk.get("auto_lun"):\r\n        devices.append(dict(driver="scsi-hd", **disk["scsi"][0]))\r\n'
     '    return controller, devices', "the auto-LUN boot disk"),
    ('        if len(r) < 80:\r\n', '        if len(r) < 79:\r\n', "the row's width"),
    ('    return "refused" if mem <= 10 else "taken"', '    return "refused" if mem < 10 else "taken"', "memory of 10 MB refused"),
    ('    return "refused" if mem <= 10 else "taken"', '    return "refused" if mem <= 11 else "taken"', "memory of 11 MB taken"),
    ('    if undo:\r\n        return "back"', '    if False:\r\n        return "back"', "the undo"),
    ('    want = 2 if expect == "taken" else 1\r\n\r\n    def shown', '    want = 1\r\n\r\n    def shown', "two starts for taken"),
    ('not any(f in ln for f in LDR_FAILS for ln in seen)', 'not any(f in ln for f in LDR_FAILS[:1] for ln in seen)', "the loader's failures"),
    ('all(files.get("CPY%d.BIN" % s) == ev["src"] for s in starts)', 'files.get("CPY%d.BIN" % want) == ev["src"]', "the copy of every start"),
    ('all(files.get("ID%d%d.TXT" % (n + 1, s)) == mark for s in starts)', 'files.get("ID%d1.TXT" % (n + 1)) is not None', "the IDE file compared"),
    ('all(files.get("IDE%d:RDCUW%d.BIN" % (n + 1, s)) == ev["src"] for s in starts)', 'files.get("IDE%d:RDCUW%d.BIN" % (n + 1, want)) is not None', "the IDE write compared"),
    ('    if len(got) != len(CHKDSK_MS_REPORT):\r\n        return False\r\n', '', "the report's number of lines"),
    ('    if not all(re.fullmatch(pat, ln) for pat, ln in zip(CHKDSK_MS_REPORT, got)):\r\n        return False\r\n', '', "each line matching its pattern"),
    ('re.fullmatch(pat, ln)', 're.match(pat, ln)', "a line matched whole"),
    ('    if system not in CHKDSK_IN_GUEST:\r\n        return False\r\n    got', '    got', "no other system's report"),
    ('r"type help scandisk from the command prompt\\.")', 'r"[0-9,]+ bytes free")', "the report's closing line"),
    ('    return not any(w in " ".join(got) for w in CHKDSK_BAD)', '    return True', "CHKDSK's findings in a whole report"),
    ('return "deferred" if deferred else "incomplete"', 'return "deferred"', "unavailable fsck fails by default"),
    ('rc == 0 and all(t == "Leaving filesystem unchanged." for t in lines)', 'rc == 0', "fsck findings fail even with exit zero"),
    ('rc == 0 and all(t == "Leaving filesystem unchanged." for t in lines)',
     'all(t == "Leaving filesystem unchanged." for t in lines)', "fsck's exit code"),
    ('system in FSINFO_HINT_SYSTEMS and all(t in hints or t in allowed for t in lines)',
     'system in FSINFO_HINT_SYSTEMS', "FSInfo hint cannot mask findings"),
    ('rc == 1 and hints and system in FSINFO_HINT_SYSTEMS and', 'rc == 1 and hints and', "FSInfo hint only on FreeDOS"),
    ('return True if v == "ok" else FSCK_DEFERRED_VALUE if v == "deferred" else False',
     'return v in ("ok", "deferred")', "a deferred fsck is not true"),
    ('    if all(v is True for v in checks.values()):\r\n        return "PASS"',
     '    if all(checks.values()):\r\n        return "PASS"', "a pass needs every check true"),
    ('LEG_EXIT = {"PASS": 0, "FAIL": 1, "INCOMPLETE": 3}', 'LEG_EXIT = {"PASS": 0, "FAIL": 1, "INCOMPLETE": 0}',
     "the incomplete exit"),
    ('    res["state"], res["ok"], res["incomplete"] = state, state == "PASS", state == "INCOMPLETE"\r\n    with open(',
     '    res["state"], res["ok"], res["incomplete"] = state, state != "FAIL", state == "INCOMPLETE"\r\n    with open(',
     "ok only for a pass"),
    ('        return (None if missing_wsl else -1), reason',
     '        return (None if missing_wsl or step == "converting the USB overlay" else -1), reason',
     "a failed conversion is a fault"),
    ('        return -1, "%s timed out" % step',
     '        return (None if step == "converting the USB overlay" else -1), "%s timed out" % step',
     "a conversion timeout is a fault"),
    ('info.update(partition_lba=off, partition_sectors=n, partition_sha256=h.hexdigest())',
     'info.update(partition_lba=off, partition_sectors=n)', "the partition hash recorded"),
    ('    if res.get("host_fsck") != "deferred":\r\n', '    if False:\r\n', "only a deferred run completed"),
    ('    if res.get("system") not in hostrun.SYSTEMS:', '    if False:', "a known system"),
    ('    if not want:\r\n        return "the run\'s result records no base', '    if False:\r\n        return "the run\'s result records no base',
     "a recorded base hash"),
    ('    if len(chain) != 2 or chain[0].get("format") != "qcow2" or chain[1].get("format") != "raw":',
     '    if False:', "one qcow2 over one raw base"),
    ('    if base_sha256 != want:', '    if False:', "the base image hash"),
    ('    if log_text is not None and not re.search(', '    if False and not re.search(', "the log's base hash"),
    ('    if rc is None:\r\n        return None, "host fsck NOT RUN', '    if False:\r\n        return None, "host fsck NOT RUN',
     "no checker leaves it incomplete"),
    ('    if want and rc != -1 and info.get("partition_sha256") != want:', '    if False:', "the partition hash"),
    ('    res.setdefault("checks", {})[HOST_FSCK_CHECK] = v == "ok"',
     '    res.setdefault("checks", {})[HOST_FSCK_CHECK] = True', "the saved verdict written"),
    ('              "not found", "usage", "syntax")', '              )', "a command that did not run"),
    ('    if up and not have:\r\n        return boots + [[]], False', '    if up:\r\n        return boots + [[]], False', "a new start only with the mark gone"),
    ('"IF EXIST C:\\\\RDCU\\\\BOOTS.TXT SET S=2", ', '', "the second start's number"),
    ('"DIR C:\\\\RDCU > C:\\\\RDCU\\\\DIR%S%.TXT"', '"DIR C:\\\\RDCU > C:\\\\RDCU\\\\DIR1.TXT"', "DIR named by its start"),
    ('all(in_start(i, DRV_TAKEN) for i in range(want))', 'any(in_start(i, DRV_TAKEN) for i in range(want))',
     "a take-over in every start"),
    ('e9.count(DRV_TAKEN) <= want', 'True', "no take-over more than one a start"),
    ('log.count(DRV_TAKEN) <= 1', 'True', "one take-over in a start's log"),
    ('(DRV_BANNER, DRV_TAKEN, DRV_NOSTOP', '(DRV_TAKEN, DRV_NOSTOP', "the driver's banner where the loader serves"),
    ('order(e9, (DRV_TFAIL, DRV_NOTSERVED, DRV_BACK, DRV_NOTINST))', 'True', "the undo's order"),
    ('ck["no take-over said where INIT fails"] = not shown(DRV_TAKEN)',
     'ck["no take-over said where INIT fails"] = True', "no take-over where INIT fails"),
    ('log.partition(DRV_BANNER)', 'log.partition(DRV_TAKEN)', "the driver's part from its banner"),
    ('        at = text.find(s, at + 1)', '        at = text.find(s)', "the order's search"),
    ('not shown(DRV_TAKEN) and not shown(DRV_BACK)', 'not shown(DRV_BACK)', "the loader never asked"),
    ('ln.startswith(IMG_DISK[0]) and ln.endswith(IMG_DISK[1])', 'ln.startswith(IMG_DISK[0])', "drive 80h of the image's line"),
    ('in_boots(LDR_SERVE) == len(boots)', 'in_boots(LDR_SERVE) > 0', "the serving line in every start"),
    ('all(any(LDR_BANNER in ln for ln in b) for b in boots)', 'any(any(LDR_BANNER in ln for ln in b) for b in boots)', "the banner in every start"),
    ('ck["no line of the driver"] = not any(shown(m) for m in (DRV_BANNER', 'ck["no line of the driver"] = True or (shown(m) for m in (DRV_BANNER', "no driver in serve"),
    ('btxt.count("boot") == want', 'btxt.count("boot") >= 1', "the starts counted"),
    ('ck["drive 80h served by the loader again"] = shown(DRV_BACK)', 'ck["drive 80h served by the loader again"] = True', "served again"),
    ('ck["no terminal line"] = not shown(DRV_LOST)', 'ck["no terminal line"] = True', "the terminal line"),
    ('not shown(DRV_REFUSED) and not shown(DRV_NOSTOP)', 'not shown(DRV_REFUSED)', "the stop not said"),
    ('all(b"SRC64" in (files.get("DIR%d.TXT" % s) or b"").upper()', 'all(True', "DIR"),
    ('ev["marks"] == want', 'ev["marks"] >= 1', "the marks counted"),
    ('ck["the driver installed"] = not shown(DRV_NOTINST) and not shown(DRV_NOTSERVED)',
     'ck["the driver installed"] = not shown(DRV_NOTINST)', "not served after the take-over"),
    ('ck["the driver refused its memory"] = shown(DRV_NOEMB)', 'ck["the driver refused its memory"] = True', "the memory refused"),
    ('ck["the test build\'s failure after the stop"] = shown(DRV_TFAIL)', 'ck["the test build\'s failure after the stop"] = True', "the test build's line"),
    ('    if expect != "serve" and sysname in CHKDSK_IN_GUEST:\r\n        L.append("CHKDSK', '    if expect == "taken" and sysname in CHKDSK_IN_GUEST:\r\n        L.append("CHKDSK', "CHKDSK where the driver is loaded"),
    ('    if expect != "serve" and sysname in CHKDSK_IN_GUEST:\r\n        L.append("CHKDSK', '    if expect != "serve":\r\n        L.append("CHKDSK', "CHKDSK only for MS-DOS"),
    ('        L.append("IF EXIST %s DEL %s" % (t, t))', '        pass', "the targets deleted first"),
    ('"DEVICE=C:\\\\DOS\\\\EMM386.EXE RAM"', '"DEVICE=C:\\\\DOS\\\\EMM386.EXE NOVCPI"', "EMM386 with RAM (VCPI on)"),
    ('    if case != "handover" or system != V86_SYSTEM[v86]:', '    if False:', "--v86 refused outside handover"),
    ('    why = v86_refusal(a.v86, a.case, a.system)\r\n    if why:\r\n        raise SystemExit("bootrun.py: " + why)\r\n', '', "--v86 refused before the cases"),
    ('"DEVICE=C:\\\\DOS\\\\HIMEM.SYS", ', '', "HIMEM.SYS before EMM386"),
    ('"jemm": ["DEVICE=C:\\\\FREEDOS\\\\BIN\\\\JEMMEX.EXE"]}', '"jemm": ["DEVICE=C:\\\\FREEDOS\\\\BIN\\\\JEMM386.EXE"]}', "JEMMEX alone"),
    ('        lines.append("DEVICE=C:\\\\RDCU\\\\RDCUDOS.SYS")', '        lines.insert(0, "DEVICE=C:\\\\RDCU\\\\RDCUDOS.SYS")', "the driver after the manager"),
    ('["DOS=HIGH,UMB", "FILES=30"', '["DOS=HIGH", "FILES=30"', "UMBs of the manager"),
    ('    if ev.get("v86"):\r\n', '    if False:\r\n', "the V86 checks"),
    ('pat.search(ln) for ln in b))) == want', 'pat.search(ln) for ln in b))) >= 1', "the V86 report in every start"),
    ('ck["no real-mode line of the driver"] = not shown(DRV_RAW)', 'ck["no real-mode line of the driver"] = True', "the raw switch refused"),
    ('[0-9A-Fa-f]+\\.[0-9A-Fa-f]+: the VCPI switch"', '.*"', "the report's whole line"),
    ('"%s:\\\\RDCUW%%S%%.BIN" % chr(ord("D") + n) for n in range(nide)]', '"%s:\\\\RDCUW%%S%%.BIN" % chr(ord("E") + n) for n in range(nide)]', "the IDE disks' letters"),
    ('all(o[0] + len(o[1]) == 1 for o in outcomes)',
     'all(o[0] + len(o[1]) >= 1 for o in outcomes)', "one take-out line"),
    ('ck["no BIOS disk answered \\"not ready\\""] = not any(o[2] for o in outcomes)',
     'ck["no BIOS disk answered \\"not ready\\""] = False', "the ambiguity line"),
    ('ck["no USB disk whose controller the BIOS does not name"] = not any(o[3] for o in outcomes)',
     'ck["no USB disk whose controller the BIOS does not name"] = False', "the no-path line"),
    ('n80 is not None and n80[0] == 0 and n80[2] == len(kept) + 1',
     'n80 is not None and n80[0] == 0 and n80[2] >= 1', "the count at 08h"),
    ('nxt = 0x80 + len(kept) + 1', 'nxt = 0x80 + len(kept)', "the first number past the kept"),
    ('call is not None and call[0] == 1 and call[1] == 1', 'call is not None and call[0] == 0 and call[1] == 1',
     "the number past the kept"),
    ('rd is not None and rd[0] == 0 and rd[2] == k["mark"]', 'rd is not None and rd[0] == 0', "the mark read"),
    ('k["written"] == wrote_sector(num)', 'k["written"] == wrote_sector(num + 1)', "the written sector"),
    ('k["sector"][:len(k["mark"])] == k["mark"].encode("ascii")', 'k["sector"] == k["mark"].encode("ascii")',
     "the mark sector on the image"),
    ('all(files.get("ST%d.TXT" % s) == ev["stick2"] for s in starts)',
     'all(files.get("ST%d.TXT" % s) is not None for s in starts)', "the second stick's file"),
    ('len(probes) == want and all(probes)', 'len(probes) == want', "every start's probe read"),
    ('calls = i13_calls(probes[s - 1]) if s <= len(probes) else i13_calls("")',
     'calls = i13_calls(probes[0])', "each start's own probe"),
    ('        for s in starts:\r\n            tag = "start %d: " % s',
     '        for s in starts[:1]:\r\n            tag = "start %d: " % s', "a probe for each start"),
    ('    b = bytearray(text.encode("ascii")[:4096].split(b"\\x00")[0].upper())',
     '    b = bytearray(text.encode("ascii").upper())', "the loader's 4,096 bytes and its NUL"),
    ('        if b[i] != ord(";"):\r\n            i += 1\r\n            continue',
     '        i += 1\r\n        continue', "the comments"),
    ('                    if nb[-1] == ord(":") or nxt <= 0x20 or nxt == ord("/"):',
     '                    if True:', "a switch matched whole"),
    ('    if no2 in opts and no1 not in opts:', '    if True:', "the configuration checked"),
]


def alter(work):
    src = open(os.path.join(HERE, "bootrun.py"), "rb").read().decode("ascii")
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    bad = 0
    for i, (old, new, what) in enumerate(ALTER):
        if src.count(old) != 1:
            print("ALTER %d (%s): its search text is found %d times" % (i, what, src.count(old)))
            bad += 1
            continue
        d = os.path.join(work, "a%02d" % i)
        os.makedirs(d)
        with open(os.path.join(d, "bootrun.py"), "wb") as f:
            f.write(src.replace(old, new).encode("ascii"))
        r = subprocess.run([sys.executable, "-B", os.path.abspath(__file__), "run", "--module", d],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        if r.returncode == 0:
            print("ALTER %d (%s): NOT caught" % (i, what))
            bad += 1
        else:
            first = next((ln for ln in out.splitlines() if ln.startswith(("FAIL", "Traceback"))), "?")
            print("ALTER %d (%s): caught (%s)" % (i, what, first))
    print("rigtest alter: %d altered copies, %d not caught" % (len(ALTER), bad))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("what", choices=["run", "alter"])
    ap.add_argument("--module")
    ap.add_argument("--work")
    a = ap.parse_args()
    if a.what == "alter":
        if not a.work:
            raise SystemExit("rigtest.py alter --work DIR")
        return alter(a.work)
    sys.path.insert(0, os.path.join(HERE, "..", "dos-host"))
    sys.path.insert(0, HERE)
    if a.module:
        sys.path.insert(0, os.path.abspath(a.module))
    import bootrun
    if a.module and os.path.dirname(os.path.abspath(bootrun.__file__)) != os.path.abspath(a.module):
        raise SystemExit("rigtest.py: bootrun.py was not taken from %s" % a.module)
    return run_cases(bootrun)


if __name__ == "__main__":
    sys.exit(main())
