#!/usr/bin/env python3
"""mkbrun.py - one reading of RDCUMKB.EXE, the maker of the start floppy or partition, and of
the installer's offer, in QEMU (design record 0017, sections 9 and 10.7; roadmap task 15.5).

Test code, not a driver of this project. It uses toolrun.py's and hostrun.py's helpers
(tests/dos-host): a qcow2 overlay over an installed DOS guest's disk image (only read) as the
first IDE disk, the package written into it, QEMU started headless with port E9h captured and
no USB, the keys typed through QMP. The disks the maker works on are made here, by the rig,
not by DOS: a 1.44 MB FAT12 floppy and a second IDE disk of 130 cylinders of 16 heads and 63
sectors, its MBR a primary FAT16 partition (type 06h, its label RDCUPRIM) and an extended
partition holding one logical FAT16 drive (RDCULOGI). Selected boot sectors and package files are
compared on the host, as described below.

  --case floppy   MKB1.BAT: MKBTEST.EXE (the host test, 16-bit); RDCUMKB A: /Y; the same again
                  (the second run); RDCUMKB A: with its input at its end (the answer no);
                  RDCUMKB C: /Y (DOS's own drive, refused); RDCUMKB Q: /Y (no such drive).
                  QEMU stopped; on the host the floppy's sector 0 must be the merge of its old
                  one with RDCUBS.BIN as built (its BPB kept, FAT12 written), RDCUBOOT.SAV the
                  old sector, RDCUBOOT.BIN and RDCUCORE.BIN the package's. Then QEMU started from
                  the floppy: RDCUBOOT's banner must show (what the loader does after it is the
                  loader's reading, not this one's: its lines are kept). At DOS's prompt again,
                  MKB2.BAT: RDCUMKB A: /U /Y. On the host the floppy's sector 0 must be the old
                  one, its three files gone. With --bpb dos30 the floppy's BPB is DOS 3.0's (code
                  from 1Eh on): the made sector must have 0 in 1Eh to 23h (B20), and the undo give
                  every byte back.
  --case part     PART1.BAT: VOL D: and E: (the letters checked by the labels); RDCUMKB D: /Y;
                  RDCUMKB E: /Y (a logical drive, refused); RDCUMKB C: /Y (refused). On the
                  host: the second disk's MBR unchanged, D:'s sector the merge (FAT16 written),
                  RDCUBOOT.SAV, E:'s sector unchanged. QEMU again, PART2.BAT: RDCUMKB D: /U /Y;
                  on the host D:'s sector as it was, its files gone. The partition is not
                  started (record 0017, section 10.2: read with step 4).
  --case install  C:\\PKG\\RDCUINS /NOWIN /PLAIN typed: the offer answered Y, the drive D:, the
                  maker's question Y; then C:\\RDCUSB\\RDCUUNI typed: its list must name D: as
                  made by RDCUMKB.EXE and kept, answered N. On the host D:'s sector the merge,
                  RDCUBOOT.SAV there, RDCUMKB.EXE in C:\\RDCUSB.

    python mkbrun.py --case floppy|part|install --base DISK.IMG --system msdos622|fd14
        --tools OUTDIR --run RUNDIR [--bpb dos4|dos30] [--qemu EXE] [--port N] [--cpu MODEL]

--tools is the build's out/dos: RDCUMKB.EXE, RDCUBOOT.BIN, RDCUCORE.BIN, RDCUINS.EXE,
RDCUUNI.EXE, RDCUDOS.SYS, test/MKBTEST.EXE and test/RDCUBS.BIN. result.json in the run's folder
holds the screens, each file's lines, the exit codes and the failures. Python 3 with pyfatfs.
"""

import argparse
import json
import os
import re
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "dos-host"))
import toolrun as T  # noqa: E402
from hostrun import SYSTEMS, MARK, Qmp, config_sys, autoexec, get_file, type_text, smm_rule  # noqa: E402
from pyfatfs.PyFatFS import PyFatFS  # noqa: E402

SEC = 512
HEADS, SPT = 16, 63
CYLS = 130
PRIM = (63, 50 * HEADS * SPT - 63)                      # the primary partition: start, sectors
EXT = (50 * HEADS * SPT, (CYLS - 50) * HEADS * SPT)     # the extended partition
LOGI = (EXT[0] + 63, EXT[1] - 63)                       # its logical drive (hidden 63, from the EBR)
BANNER = "RDC USB Boot "


def chs(lba):
    c, r = divmod(lba, HEADS * SPT)
    h, s = divmod(r, SPT)
    c = min(c, 1023)
    return bytes([h, ((c >> 2) & 0xC0) | (s + 1), c & 0xFF])


def entry(status, ptype, start, count):
    return bytes([status]) + chs(start) + bytes([ptype]) + chs(start + count - 1) + struct.pack("<II", start, count)


def boot_sector(kind, spc, rsvd, nfats, roots, total, media, spf, spt, heads, hidden, drive, label, fstype):
    s = bytearray(SEC)
    s[0:3] = b"\xEB\x3C\x90"
    s[3:11] = b"MSDOS5.0"
    tot16 = total if total < 65536 else 0
    struct.pack_into("<HBHBHHBHHH", s, 0x0B, SEC, spc, rsvd, nfats, roots, tot16, media, spf, spt, heads)
    if kind == "dos30":
        struct.pack_into("<H", s, 0x1C, hidden)
        for i in range(0x1E, 0x1FE):           # another system's boot code from 1Eh on
            s[i] = 0x90 + (i % 7)
        s[0x1E:0x20] = b"\xFA\x33"
    else:
        struct.pack_into("<II", s, 0x1C, hidden, 0 if tot16 else total)
        struct.pack_into("<BBBI", s, 0x24, drive, 0, 0x29, 0x1234ABCD)
        s[0x2B:0x36] = label.ljust(11).encode("ascii")
        s[0x36:0x3E] = fstype.encode("ascii")
        s[0x3E:0x40] = b"\xCD\x18"            # INT 18h: this disk is not a system disk
    s[510:512] = b"\x55\xAA"
    return bytes(s)


def fat_fs(img, base, f16, rsvd, nfats, spf, media, sector):
    """the boot sector, the FATs (their first entries) and an empty root directory at base"""
    with open(img, "r+b") as f:
        f.seek(base * SEC)
        f.write(sector)
        first = bytes([media, 0xFF, 0xFF, 0xFF]) if f16 else bytes([media, 0xFF, 0xFF])
        for k in range(nfats):
            f.seek((base + rsvd + k * spf) * SEC)
            f.write(first)


def make_floppy(path, kind):
    with open(path, "wb") as f:
        f.truncate(2880 * SEC)
    s = boot_sector(kind, 1, 1, 2, 224, 2880, 0xF0, 9, 18, 2, 0, 0, "RDCUFLOPPY", "FAT12   ")
    fat_fs(path, 0, False, 1, 2, 9, 0xF0, s)
    return s


def make_hdb(path):
    with open(path, "wb") as f:
        f.truncate(CYLS * HEADS * SPT * SEC)
    mbr = bytearray(SEC)
    mbr[0x1BE:0x1CE] = entry(0x00, 0x06, PRIM[0], PRIM[1])
    mbr[0x1CE:0x1DE] = entry(0x00, 0x05, EXT[0], EXT[1])
    mbr[510:512] = b"\x55\xAA"
    ebr = bytearray(SEC)
    ebr[0x1BE:0x1CE] = entry(0x00, 0x06, 63, LOGI[1])
    ebr[0x1CE] = 0
    ebr[510:512] = b"\x55\xAA"
    # the EBR's entry carries the CHS of the absolute sectors
    ebr[0x1BF:0x1C2] = chs(LOGI[0])
    ebr[0x1C3:0x1C6] = chs(LOGI[0] + LOGI[1] - 1)
    with open(path, "r+b") as f:
        f.write(mbr)
        f.seek(EXT[0] * SEC)
        f.write(ebr)
    p = boot_sector("dos4", 4, 1, 2, 512, PRIM[1], 0xF8, 50, SPT, HEADS, PRIM[0], 0x80, "RDCUPRIM", "FAT16   ")
    fat_fs(path, PRIM[0], True, 1, 2, 50, 0xF8, p)
    lg = boot_sector("dos4", 4, 1, 2, 512, LOGI[1], 0xF8, 80, SPT, HEADS, 63, 0x80, "RDCULOGI", "FAT16   ")
    fat_fs(path, LOGI[0], True, 1, 2, 80, 0xF8, lg)
    return bytes(mbr), p, lg


def sector(path, lba):
    with open(path, "rb") as f:
        f.seek(lba * SEC)
        return f.read(SEC)


def merged(disk, code, fat16, floppy):
    """the sector RDCUMKB is to write (design record 0017, section 10.7), as rdcumkbs.c's mkb_merge"""
    out = bytearray(disk)
    out[0:3] = code[0:3]
    if disk[0x26] != 0x29:
        if disk[0x26] != 0x28:
            out[0x24] = 0x00 if floppy else 0x80
            out[0x25] = 0
            out[0x27:0x2B] = b"\0\0\0\0"
            if struct.unpack_from("<H", disk, 0x13)[0]:
                out[0x20:0x24] = b"\0\0\0\0"
            if floppy:
                out[0x1E:0x20] = b"\0\0"
        out[0x26] = 0x29
        out[0x2B:0x36] = b"NO NAME    "
    out[0x36:0x3E] = b"FAT16   " if fat16 else b"FAT12   "
    out[0x3E:] = code[0x3E:]
    return bytes(out)


def files_on(path, offset):
    fs = PyFatFS(path, offset=offset, read_only=True)
    try:
        names = {}
        for n in fs.listdir("/"):
            if fs.getinfo("/" + n).is_dir:
                continue
            with fs.openbin("/" + n, "r") as f:
                names[n.upper()] = f.read()
        return names
    finally:
        fs.close()


def el(name):
    return T.errorlevel_lines(name)


class Maker(T.Tool):
    def __init__(self, a):
        a.hc, a.mode, a.cache, a.no_irq = "uhci", "main", "none", ""
        super().__init__(a)
        self.res["case"] = a.case
        self.res["bpb"] = a.bpb
        self.floppy = os.path.join(self.dir, "floppy.img")
        self.hdb = os.path.join(self.dir, "hdb.img")
        self.boot_a = False
        t = lambda n: open(os.path.join(a.tools, n), "rb").read()
        self.pkg = {n: t(n) for n in ("RDCUMKB.EXE", "RDCUBOOT.BIN", "RDCUCORE.BIN")}
        self.code = t(os.path.join("test", "RDCUBS.BIN"))
        self.mkbtest = t(os.path.join("test", "MKBTEST.EXE"))
        self.inst = {n: t(n) for n in ("RDCUINS.EXE", "RDCUUNI.EXE", "RDCUDOS.SYS")}

    def start(self):
        a = self.a
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=%d" % (1 if self.boot_a else 0),
               "-drive", "file=%s,format=raw,if=none,id=hd1" % self.hdb,
               "-device", "ide-hd,drive=hd1,bus=ide.0,unit=1,cyls=%d,heads=%d,secs=%d" % (CYLS, HEADS, SPT),
               "-drive", "file=%s,format=raw,if=none,id=fd0" % self.floppy,
               # the floppy first by its controller's bootindexA, as hostrun.py starts MS-DOS 8.0:
               # QEMU's floppy device has no bootindex of its own, and refuses one
               "-device", "floppy,drive=fd0,unit=0",
               *(["-global", "isa-fdc.bootindexA=0"] if self.boot_a else []),
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        cmd = smm_rule(cmd)
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "a") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "ab"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res.setdefault("qemu_cmd", []).append(cmd)
        if self.t0 is None:
            self.t0 = time.time()
        self.q = Qmp(a.port)

    def stop(self):
        super().stop()
        self.q = None
        self.proc = None

    def lines(self, name):
        out = get_file(self.disk, "/RDCU/%s.TXT" % name)
        ls = out.decode("ascii", "replace").replace("\r\n", "\n").split("\n") if out else []
        self.res["files"][name] = ls
        return ls

    def codes(self):
        c = {}
        for ln in self.lines("EL"):
            m = re.match(r"^(\w+) (\d+)\s*$", ln)
            if m:
                c[m.group(1)] = int(m.group(2))
        self.res["exit codes"] = c
        return c

    def want(self, name, pats, code, codes):
        ls = self.lines(name)
        for p in pats:
            if not any(re.search(p, x) for x in ls):
                self.fail("%s: no line %r" % (name, p))
        if codes.get(name) != code:
            self.fail("%s: exit %r, wanted %d" % (name, codes.get(name), code))

    def boot_to_prompt(self, label):
        self.start()
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the start (%s)" % label)
            return False
        self.event("prompt: " + label)
        time.sleep(2)
        return True

    def run_bat(self, name, timeout):
        return self.cmd("C:\\RDCU\\%s" % name, name.lower(), timeout, done="%s done" % name)

    def setup(self):
        a = self.a
        T.make_disk(a.base, self.disk, a.qemu)
        old_fd = make_floppy(self.floppy, a.bpb)
        mbr, prim, logi = make_hdb(self.hdb)
        self.old = {"floppy": old_fd, "mbr": mbr, "prim": prim, "logi": logi}
        files = {"/RDCU/" + n: d for n, d in self.pkg.items()}
        files["/RDCU/MKBTEST.EXE"] = self.mkbtest
        files["/" + SYSTEMS[a.system]["config"]] = config_sys(a.system, "raw", driver=False).encode("ascii")
        files["/" + SYSTEMS[a.system]["autoexec"]] = autoexec(a.system).encode("ascii")
        m = "C:\\RDCU\\RDCUMKB"
        files["/RDCU/MKB1.BAT"] = T.bat(
            ["C:\\RDCU\\MKBTEST> C:\\RDCU\\MT.TXT"] + el("MT") +
            ["%s A: /Y> C:\\RDCU\\M1.TXT" % m] + el("M1") +
            ["%s A: /Y> C:\\RDCU\\M2.TXT" % m] + el("M2") +
            ["%s A:< NUL> C:\\RDCU\\M3.TXT" % m] + el("M3") +
            ["%s C: /Y> C:\\RDCU\\MC.TXT" % m] + el("MC") +
            ["%s Q: /Y> C:\\RDCU\\MQ.TXT" % m] + el("MQ") +
            ["DIR A:> C:\\RDCU\\DA.TXT", "ECHO MKB1 done"])
        files["/RDCU/MKB2.BAT"] = T.bat(["%s A: /U /Y> C:\\RDCU\\U1.TXT" % m] + el("U1") +
                                        ["DIR A:> C:\\RDCU\\DU.TXT", "ECHO MKB2 done"])
        files["/RDCU/PART1.BAT"] = T.bat(
            ["VOL D:> C:\\RDCU\\VD.TXT", "VOL E:> C:\\RDCU\\VE.TXT"] +
            ["%s D: /Y> C:\\RDCU\\P1.TXT" % m] + el("P1") +
            ["%s E: /Y> C:\\RDCU\\PE.TXT" % m] + el("PE") +
            ["%s C: /Y> C:\\RDCU\\PC.TXT" % m] + el("PC") + ["ECHO PART1 done"])
        files["/RDCU/PART2.BAT"] = T.bat(["%s D: /U /Y> C:\\RDCU\\PU.TXT" % m] + el("PU") + ["ECHO PART2 done"])
        if a.case == "install":
            files.update({"/PKG/" + n: d for n, d in self.pkg.items()})
            files.update({"/PKG/" + n: d for n, d in self.inst.items()})
        T.put_files(self.disk, files)

    # ---- floppy
    def floppy_case(self):
        if not self.boot_to_prompt("first"):
            return
        self.run_bat("MKB1", 600)
        self.stop()
        codes = self.codes()
        mt = self.lines("MT")
        if not any(re.match(r"^mkbtest: \d+ checks, 0 failures$", x) for x in mt) or codes.get("MT") != 0:
            self.fail("MKBTEST.EXE: %r, exit %r" % (mt[-2:], codes.get("MT")))
        self.want("M1", [r"^A:, a floppy of FAT12, is to be made a start floppy", r"^Done\. Start the computer from A:"], 0, codes)
        self.want("M2", [r"RDCUBOOT\.SAV kept", r"^Done\."], 0, codes)
        self.want("M3", [r"^Nothing changed\.$"], 1, codes)
        self.want("MC", [r"^C: is the drive DOS started from: nothing changed$"], 1, codes)
        self.want("MQ", [r"^Q: is not a local DOS drive: nothing changed$"], 1, codes)
        self.lines("DA")
        made = sector(self.floppy, 0)
        want = merged(self.old["floppy"], self.code, False, True)
        self.res["floppy sector after"] = made.hex()
        if made != want:
            self.fail("the floppy's sector 0 is not the merge of its old one with RDCUBS.BIN")
        if self.a.bpb == "dos30" and made[0x1E:0x24] != b"\0" * 6:
            self.fail("B20: 1Eh to 23h not made 0 on a DOS 3.0 floppy")
        fl = files_on(self.floppy, 0)
        self.res["floppy files"] = sorted(fl)
        if fl.get("RDCUBOOT.SAV") != self.old["floppy"]:
            self.fail("RDCUBOOT.SAV is not the old sector")
        for n in ("RDCUBOOT.BIN", "RDCUCORE.BIN"):
            if fl.get(n) != self.pkg[n]:
                self.fail("%s on the floppy is not the package's" % n)
        # started from the floppy: the loader's banner
        self.boot_a = True
        self.start()
        rows = self.wait_screen(re.escape(BANNER), 120)
        self.screen("started from the floppy")
        if rows:
            self.event("the loader's banner")
        else:
            self.fail("no %r after starting from the floppy" % BANNER)
        rows = self.wait_screen(MARK, 240)
        self.res["DOS's prompt after the loader"] = bool(rows)
        self.screen("after the loader")
        self.stop()
        self.res["e9 after the loader"] = self.log()[-2000:]
        self.boot_a = False
        if not self.boot_to_prompt("for the undo"):
            return
        self.run_bat("MKB2", 300)
        self.stop()
        codes = self.codes()
        self.want("U1", [r"^Done\. A: has its own boot sector again\.$"], 0, codes)
        self.lines("DU")
        if sector(self.floppy, 0) != self.old["floppy"]:
            self.fail("the floppy's sector 0 is not the old one after the undo")
        fl = files_on(self.floppy, 0)
        self.res["floppy files after the undo"] = sorted(fl)
        if set(fl) & {"RDCUBOOT.BIN", "RDCUCORE.BIN", "RDCUBOOT.SAV"}:
            self.fail("files left on the floppy after the undo: %r" % sorted(fl))

    # ---- partition
    def check_letters(self):
        vd = " ".join(self.lines("VD")).upper()
        ve = " ".join(self.lines("VE")).upper()
        if "RDCUPRIM" not in vd or "RDCULOGI" not in ve:
            self.fail("D: and E: are not the primary and the logical drive (VOL: %r, %r)" % (vd, ve))

    def part_case(self):
        if not self.boot_to_prompt("first"):
            return
        self.run_bat("PART1", 600)
        self.stop()
        codes = self.codes()
        self.check_letters()
        self.want("P1", [r"^D:, a primary partition of FAT16, is to be made a start partition", r"make it active with FDISK"], 0, codes)
        self.want("PE", [r"^E: is not a primary FAT12 or FAT16 partition of a BIOS hard disk: nothing changed$"], 1, codes)
        self.want("PC", [r"^C: is the drive DOS started from: nothing changed$"], 1, codes)
        self.check_made()
        if sector(self.hdb, LOGI[0]) != self.old["logi"]:
            self.fail("the logical drive's sector changed")
        if not self.boot_to_prompt("for the undo"):
            return
        self.run_bat("PART2", 300)
        self.stop()
        codes = self.codes()
        self.want("PU", [r"^Done\. D: has its own boot sector again\.$"], 0, codes)
        if sector(self.hdb, PRIM[0]) != self.old["prim"]:
            self.fail("D:'s sector is not the old one after the undo")
        if sector(self.hdb, 0) != self.old["mbr"]:
            self.fail("the second disk's MBR changed")
        fl = files_on(self.hdb, PRIM[0] * SEC)
        if set(fl) & {"RDCUBOOT.BIN", "RDCUCORE.BIN", "RDCUBOOT.SAV"}:
            self.fail("files left on D: after the undo: %r" % sorted(fl))

    def check_made(self):
        if sector(self.hdb, 0) != self.old["mbr"]:
            self.fail("the second disk's MBR changed")
        made = sector(self.hdb, PRIM[0])
        self.res["D: sector after"] = made.hex()
        if made != merged(self.old["prim"], self.code, True, False):
            self.fail("D:'s sector is not the merge of its old one with RDCUBS.BIN")
        fl = files_on(self.hdb, PRIM[0] * SEC)
        self.res["D: files"] = sorted(fl)
        if fl.get("RDCUBOOT.SAV") != self.old["prim"]:
            self.fail("RDCUBOOT.SAV on D: is not the old sector")
        for n in ("RDCUBOOT.BIN", "RDCUCORE.BIN"):
            if fl.get(n) != self.pkg[n]:
                self.fail("%s on D: is not the package's" % n)

    # ---- the installer's offer
    def answer(self, prompt, text, timeout):
        rows = self.wait_screen(prompt, timeout)
        if not rows:
            self.screen("no " + prompt)
            self.fail("no %r on the screen" % prompt)
            return False
        self.event("typed: " + text)
        type_text(self.q, text + "\n")
        return True

    def install_case(self):
        if not self.boot_to_prompt("first"):
            return
        type_text(self.q, "C:\\PKG\\RDCUINS /NOWIN /PLAIN\n")
        ok = self.answer(r"Continue \(Y/N\)\?", "Y", 120) and \
            self.answer(r"Make one now \(Y/N\)\?", "Y", 300) and \
            self.answer(r"The drive to make it on", "D:", 60) and \
            self.answer(r"is to be made a start partition", "Y", 120)
        rows = self.wait_screen(r"Restart the computer to load it", 300) if ok else None
        self.screen("after the installer")
        if not rows:
            self.fail("the installer did not end")
        else:
            type_text(self.q, "C:\\RDCUSB\\RDCUUNI\n")
            rows = self.wait_screen(r"Continue \(Y/N\)\?", 300)
            self.screen("the uninstaller's list")
            if not rows or not any("D: starts RDCUBOOT, made by RDCUMKB.EXE, and is kept" in r for r in rows):
                self.fail("the uninstaller's list does not name D:")
            if rows:
                type_text(self.q, "N\n")
                if not self.wait_screen(r"^Nothing changed\.", 60):
                    self.fail("the uninstaller did not stop at N")
                self.screen("the uninstaller's answer")
        self.stop()
        self.check_made()
        if get_file(self.disk, "/RDCUSB/RDCUMKB.EXE") != self.pkg["RDCUMKB.EXE"]:
            self.fail("RDCUMKB.EXE not installed into C:\\RDCUSB")

    def go(self):
        try:
            self.setup()
            {"floppy": self.floppy_case, "part": self.part_case, "install": self.install_case}[self.a.case]()
        except Exception as e:      # recorded: a reading that stopped is a failed one
            self.fail("the rig stopped: %r" % (e,))
        finally:
            if self.proc:
                self.stop()
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--case", required=True, choices=["floppy", "part", "install"])
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--tools", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--bpb", default="dos4", choices=["dos4", "dos30"])
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4861)
    ap.add_argument("--cpu", default="pentium")
    a = ap.parse_args()
    r = Maker(a)
    r.go()
    print("mkbrun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
