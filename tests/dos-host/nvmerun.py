#!/usr/bin/env python3
"""nvmerun.py - one reading of an NVMe disk with RDCUDOS.SYS in QEMU (design record 0052,
section 15; roadmap tasks 3.10-R and 10.11-R).

Test code, not a driver of this project. It uses fnrun.py's Fn and hostrun.py's helpers
(beside this file): a qcow2 overlay over an installed DOS guest's disk (only read), on a q35
machine, and one NVMe disk whose raw image is made here: an MBR, a pattern between it and the
partition and after the partition, and one FAT partition holding files. The QEMU of --qemu is
one with usb4-emu's models (usb4-host, usb4-tunnel-port, usb4-device). Every path is an
argument; nothing here names a machine. Python 3 with pyfatfs.

    python nvmerun.py --base DISK.IMG --system msdos622|fd14 --mem raw|vcpi|high --driver OUTDIR
        --run RUNDIR --scenario main|fat32|format|nonvme|direct|pretunnel [--qemu EXE] [--bios DIR] [--port N]
        [--nasm EXE]

main:      the disk (FAT16) behind a USB4 device router; the driver's connection manager makes
           its tunnel, the disk gets a letter; files of 1 KB, 64 KB and 8 MB copied from it and
           to it, each compared by FC /B, CHKDSK, a restart, the compare again.
fat32:     the same on FAT32 (fd14 only).
format:    FORMAT of the disk's letter, then main's writes.
nonvme:    without /NVME: no letter, not one access of the controller by the driver.
direct:    the disk on a hot-plug PCI Express port of the machine itself, there at power on and
           served by the BIOS: the driver gives it no letter and does not touch it, and INT 13h
           reads and writes it as before (I13LBA.COM), after a restart too.
pretunnel: the disk behind a tunnel up since power on, served by the BIOS: as direct.

After QEMU has ended the image is compared with a copy made before: a sector outside the
partition must not have changed; inside it, main and fat32 let change only the clusters of the
files written, their entries in the FATs (every copy the same) and in the root directory, and
the FAT32 information sectors; format lets no data sector change but those of the files written
after it and, on fd14, those FORMAT saves for UNFORMAT, each of which has to be there and hold
what the disk held before (mirror_area). The files are read back. The
controller's registers are traced: a disk the BIOS serves must be set up by the BIOS alone.
"""

import argparse
import json
import os
import rdcukit
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fnrun as F  # noqa: E402
from hostrun import (SYSTEMS, MARK, CRITICAL, Qmp, autoexec, config_sys, gen_data, get_file, get_vol,  # noqa: E402
                     make_disk, make_vol, put_files, screen_text, type_text)

THERE = 100     # added to the seed for the data of the files on the disk before the run
SIZES = (("1K", 1024, 21), ("64K", 65536, 22), ("8M", 8 * 1024 * 1024, 23))
BIOS_SERVED = ("direct", "pretunnel")
LETTER = r"dos: blk: disk\d+ part \d+ -> ([A-Z]):"
PART = 63
# SeaBIOS's accesses from the enable to its first command, then for its two I/O queues
BIOS_READY = ["read 4", "read 0", "read 1c", "doorbells"] + ["read 4", "read 0", "doorbells"] * 2
I13_LBA = 60                        # i13lba.asm writes it


def sector_pattern(lba):
    return (b"NVMe test %010d " % lba * 32)[:512]


class Volume:
    """the FAT volume of an image at sector PART: its areas, and which clusters are free"""

    def __init__(self, path):
        with open(path, "rb") as f:
            self.sectors = os.fstat(f.fileno()).st_size // 512
            f.seek(PART * 512)
            b = f.read(512)
            self.spc = b[13]
            self.reserved, self.nfat = struct.unpack("<HB", b[14:17])
            self.root_ents = struct.unpack("<H", b[17:19])[0]
            tot16, fat16 = struct.unpack("<H", b[19:21])[0], struct.unpack("<H", b[22:24])[0]
            self.total = tot16 or struct.unpack("<I", b[32:36])[0]
            self.fat32 = fat16 == 0
            self.fatsz = fat16 or struct.unpack("<I", b[36:40])[0]
            self.root = struct.unpack("<I", b[44:48])[0] if self.fat32 else 0
            self.rootdir = self.reserved + self.nfat * self.fatsz
            self.data = self.rootdir + (self.root_ents * 32 + 511) // 512
            f.seek((PART + self.reserved) * 512)
            self.fats = [f.read(self.fatsz * 512) for _ in range(self.nfat)]
            self.fat = self.fats[0]
            self.clusters = (self.total - self.data) // self.spc
            if self.fat32:
                root = b""
                for c in self.chain(self.root):
                    f.seek((PART + self.data + (c - 2) * self.spc) * 512)
                    root += f.read(self.spc * 512)
            else:
                f.seek((PART + self.rootdir) * 512)
                root = f.read(self.root_ents * 32)
            self.dir = {}
            for i in range(0, len(root), 32):
                if root[i] == 0:
                    break
                if root[i] != 0xE5:
                    self.dir[root[i:i + 11]] = root[i:i + 32]

    def entry(self, cluster):
        if self.fat32:
            return struct.unpack_from("<I", self.fat, cluster * 4)[0] & 0x0FFFFFFF
        return struct.unpack_from("<H", self.fat, cluster * 2)[0]

    def raw(self, cluster):
        """a FAT entry with FAT32's four reserved bits"""
        size = 4 if self.fat32 else 2
        return self.fat[cluster * size:(cluster + 1) * size]

    def chain(self, c):
        out = []
        while 2 <= c < self.clusters + 2 and c not in out[-1:]:
            out.append(c)
            if len(out) > self.clusters:
                raise ValueError("a chain that does not end")
            c = self.entry(c)
        return out

    def file_chain(self, name):
        """the clusters of a file of the root directory, by its 11 characters"""
        e = self.dir[name]
        high = struct.unpack_from("<H", e, 20)[0] if self.fat32 else 0
        return self.chain(high << 16 | struct.unpack_from("<H", e, 26)[0])


MIRROR_MARK = b"AMSESLIFVASRORIMESAEP"


def mirror_area(before, after):
    """what FreeDOS's FORMAT saves for UNFORMAT near the volume's end, built from the image before
    FORMAT: a map (the name, then for each sector saved its old and its new place), the sectors in the
    map's order (the boot sector, the last FAT, the root directory), and a sector that names the map's
    place. {sector: its 512 bytes}, or {} when that last sector is not where FORMAT puts it on a
    volume of this size and cluster size, the 21st from the end; the caller compares every one of
    them with the image"""
    old = Volume(before)
    source = [0] + list(range(old.reserved + (old.nfat - 1) * old.fatsz, old.data))
    size = 84 + 8 * len(source) + 4
    count = (size + 511) // 512
    with open(before, "rb") as b, open(after, "rb") as f:
        last = old.total - 21
        f.seek((PART + last) * 512)
        if f.read(512)[4:4 + len(MIRROR_MARK)] != MIRROR_MARK:
            return {}
        first = last - len(source) - count
        m = b"D:\\MIRROR.FIL".ljust(84, b"\0")
        for i, s in enumerate(source):
            m += struct.pack("<II", s, first + count + i)
        m += bytes(4)
        # FORMAT writes the map through a buffer of one sector: the end of the last is the one before's
        m += m[len(m) - 512:][:count * 512 - len(m)]
        out = {PART + first + i: m[i * 512:(i + 1) * 512] for i in range(count)}
        for i, s in enumerate(source):
            b.seek((PART + s) * 512)
            out[PART + first + count + i] = b.read(512)
        out[PART + last] = (struct.pack("<I", first) + MIRROR_MARK).ljust(512, b"\0")
        return out


def name11(name):
    base, ext = name.split(".")
    return (base.ljust(8) + ext.ljust(3)).encode("ascii")


def entry_kept(e):
    """a directory entry without the date of its last access, which a read may set"""
    return e[:18] + e[20:]


def past_the_end(vol, written):
    """the sectors of the files written that lie past each file's last byte: nothing writes them"""
    out = set()
    for n in written:
        size = struct.unpack_from("<I", vol.dir[n], 28)[0]
        lbas = [PART + vol.data + (c - 2) * vol.spc + i for c in vol.file_chain(n) for i in range(vol.spc)]
        out |= set(lbas[(size + 511) // 512:])
    return out


def wrong_sectors(old, new, diff, written):
    """of the sectors diff inside the volume, those the writing of the files written (their 11
    characters) does not change; and what is wrong in the FATs and the root directory"""
    wrong, bad = [], []
    own = {c for n in written for c in new.file_chain(n)}
    allowed = own | set(new.chain(new.root) if new.fat32 else [])
    past = past_the_end(new, written)
    for lba in diff:
        s = lba - PART
        if s < old.reserved:
            if not (old.fat32 and s in (1, 7)):     # the information sector and its copy
                wrong.append(lba)
        elif s >= old.data and (lba in past or (s - old.data) // old.spc + 2 not in allowed):
            wrong.append(lba)
    if any(f != new.fat for f in new.fats):
        bad.append("the copies of the FAT differ")
    for c in range(2, old.clusters + 2):
        if old.raw(c) != new.raw(c) and (c not in allowed or (c in own and old.entry(c) != 0)):
            bad.append("the FAT entry of cluster %d changed" % c)
        elif old.fat32 and (old.raw(c)[3] ^ new.raw(c)[3]) & 0xF0:
            bad.append("the reserved bits of cluster %d's FAT entry changed" % c)
    # entry 0 as it was, entry 1 but for the flags of a clean unmount and of a disk error, and the
    # bytes past the last cluster's entry
    size, flags = (4, 0x0C000000) if old.fat32 else (2, 0xC000)
    was, now = (int.from_bytes(v.fat[:2 * size], "little") for v in (old, new))
    if (was ^ now) & ~(flags << 8 * size):
        bad.append("a reserved FAT entry changed")
    if old.fat[(old.clusters + 2) * size:] != new.fat[(old.clusters + 2) * size:]:
        bad.append("the FAT past its last cluster changed")
    for n, e in old.dir.items():
        if n not in new.dir or entry_kept(new.dir[n]) != entry_kept(e):
            bad.append("the entry of %r changed" % n)
    if set(new.dir) - set(old.dir) != set(written):
        bad.append("the entries made: %r" % sorted(set(new.dir) - set(old.dir)))
    return wrong, bad


def changed(before, after):
    """the sectors that differ between two images"""
    out, at = [], 0
    with open(before, "rb") as f, open(after, "rb") as g:
        while True:
            a, b = f.read(1 << 20), g.read(1 << 20)
            if len(a) != len(b):
                raise ValueError("the image's size changed")
            if not a:
                return out
            if a != b:
                out += [at + i // 512 for i in range(0, len(a), 512) if a[i:i + 512] != b[i:i + 512]]
            at += len(a) // 512


class Nvme(F.Fn):
    def __init__(self, a):
        super().__init__(a)
        self.img = os.path.join(self.dir, "nvme.img")
        self.before = os.path.join(self.dir, "nvme-before.img")
        self.trace = os.path.join(self.dir, "trace.log")
        self.res["scenario"] = a.scenario
        self.written = {}
        self.probes = 0

    def image(self):
        a = self.a
        fat32 = a.scenario == "fat32"
        mb = 512 if fat32 else 96
        # other data than the files written get: those take these files' clusters after FORMAT, and a
        # write that did not reach the disk, or an entry that names these clusters, is seen
        make_vol(self.img, mb, fat32, {"N%s.BIN" % t: gen_data(n, s + THERE) for t, n, s in SIZES}, "NVMEDISK")
        with open(self.img, "r+b") as f:
            end = PART + struct.unpack("<I", f.read(512)[446 + 12:446 + 16])[0]
            total = mb * 2048
            for lba in list(range(1, PART)) + list(range(end, total)):
                f.seek(lba * 512)
                f.write(sector_pattern(lba))
        self.end = end
        shutil.copyfile(self.img, self.before)

    def start(self):
        a = self.a
        cmd = [a.qemu, "-machine", "q35", "-cpu", a.cpu, "-m", "64", "-vga", "std", "-display", "none",
               "-net", "none", "-serial", "none", "-parallel", "none",
               "-global", "ICH9-LPC.acpi-pci-hotplug-with-bridge-support=off",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,bootindex=0",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-drive", "if=none,id=nvd,format=raw,file=%s" % self.img,
               "-trace", "pci_nvme_mmio_*", "-trace", "pci_nvme_err_*", "-trace", "usb4_tunnel_*",
               "-D", self.trace]
        if getattr(self, "boot_ide", False):
            k = cmd.index("ide-hd,drive=hd0,bus=ide.0,bootindex=0")
            cmd[k] = "ide-hd,drive=hd0,bus=pide.0,bootindex=0"
            cmd[k - 1:k - 1] = ["-device", "piix3-ide,id=pide,addr=0x3"]
        if a.bios:
            cmd += ["-L", a.bios]
        if a.scenario == "direct":
            cmd += ["-device", "pcie-root-port,id=rp0,bus=pcie.0,addr=0x7,chassis=3,slot=3",
                    "-device", "nvme,id=nv0,bus=rp0,drive=nvd,serial=RDCNVME1"]
        force = ",x-force-tunnel=on" if a.scenario == "pretunnel" else ""
        dev = "" if a.scenario == "direct" else ",nvme-drive=nvd,nvme-serial=RDCNVME1"
        cmd += ["-device", "usb4-tunnel-port,id=tp0,bus=pcie.0,addr=0x6,chassis=1,slot=1" + dev + force,
                "-device", "usb4-host,id=u4,bus=pcie.0,addr=0x4,profile=usb4-generic,tunnel-port=tp0"]
        if a.scenario != "direct":
            cmd += ["-device", "usb4-device,id=enc0,bus=u4.0,port=1,drive=nvd,serial=RDCNVME1"]
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        with open(os.path.join(self.dir, "qemu.out.txt"), "wb") as out:
            self.proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT)
        self.res["qemu_cmd"] = cmd
        self.t0 = time.time()
        self.q = Qmp(a.port)

    def check(self, ok, what):
        self.res.setdefault("checks", {})[what] = bool(ok)
        if not ok:
            self.fail(what)

    def boot(self, label):
        if not self.wait_screen(MARK, 300):
            self.screen(label + "-no-prompt")
            self.fail(label + ": no prompt")
            return False
        self.event(label + ": prompt")
        time.sleep(3)
        self.screen(label)
        return True

    def same(self, a, b, label):
        """FC /B of two guest files: no difference"""
        self.cmd("CLS", "cls", 30)
        self.cmd("FC /B %s %s" % (a, b), label, 600)
        rows = list(self.res["screens"].values())[-1]
        self.check(any("no differences" in r.lower() for r in rows), label + ": FC finds no difference")

    def format(self, letter):
        type_text(self.q, "CLS\n")
        time.sleep(1)
        type_text(self.q, "FORMAT %s:\n" % letter)
        t = time.time()
        answered, done = [], False
        while time.time() - t < 900:
            rows = [r for r in screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
            last = rows[-1].lower() if rows else ""
            if re.search(CRITICAL, last, re.I):
                answer = "F"
            elif "(yes/no)" in last:
                answer = "YES\n"
            elif "(y/n)" in last and "another" in last:
                answer = "N\n"
            elif "(y/n)" in last or "proceed" in last:
                answer = "Y\n"
            elif "press enter" in last or "and press" in last or ("volume label" in last and last[-1:] != ">"):
                answer = "\n"
            elif last.endswith(">") and time.time() - t > 5:
                done = True
                break
            else:
                time.sleep(0.5)
                continue
            answered.append(answer.strip() or "enter")
            type_text(self.q, answer)
            time.sleep(2)
        rows = self.screen("format")
        self.res["format"] = answered
        self.check(done and "F" not in answered and any("complete" in r.lower() for r in rows), "FORMAT completed")

    def body(self):
        a = self.a
        if not self.boot("boot"):
            return
        letters = re.findall(LETTER, self.log())
        self.res["letters"] = letters
        if a.scenario == "nonvme":
            self.check(not letters, "without /NVME: no letter given")
            self.cmd("DIR C:\\RDCU", "dir", 60)
            return
        if a.scenario in BIOS_SERVED:
            self.bios("after the driver's start")
            # a tunnel up since power on is not up after the machine's reset
            if a.scenario == "direct" and self.restart():
                self.bios("after the restart")
            self.check(not re.findall(LETTER, self.log()), "the disk the BIOS serves is given no letter by the driver")
            return
        self.check(letters, "the NVMe disk has a letter")
        if not letters:
            return
        letter = letters[0]
        self.cmd("DIR %s:" % letter, "dir", 60)
        if a.scenario == "format":
            self.format(letter)
        else:
            for t, _, _ in SIZES:
                self.cmd("COPY /B %s:\\N%s.BIN C:\\RDCU\\R%s.BIN" % (letter, t, t), "read-" + t, 600)
                self.same("C:\\RDCU\\N%s.BIN" % t, "C:\\RDCU\\R%s.BIN" % t, "read " + t)
        for t, n, s in SIZES:
            self.cmd("COPY /B C:\\RDCU\\F%s.BIN %s:\\W%s.BIN" % (t, letter, t), "write-" + t, 600)
            self.written["W%s.BIN" % t] = (n, s)
            self.same("C:\\RDCU\\F%s.BIN" % t, "%s:\\W%s.BIN" % (letter, t), "write " + t)
        self.cmd("CLS", "cls", 30)
        self.cmd("CHKDSK %s:" % letter, "chkdsk", 300)
        rows = " ".join(list(self.res["screens"].values())[-1]).lower()
        if (self.a.system, self.a.scenario) == ("fd14", "fat32") and "fat32 not currently supported" in rows:
            self.res["chkdsk"] = "this system's CHKDSK does not take FAT32; the host's compare of the FATs stands"
        else:
            self.check("total" in rows and not re.search(r"lost|cross-?linked|error", rows), "CHKDSK finds no error")
        n = len(letters)
        if not self.restart():
            return
        again = re.findall(LETTER, self.log())[n:]
        self.res["letters after the restart"] = again
        letter = again[0] if again else "D"
        self.same("C:\\RDCU\\F8M.BIN", "%s:\\W8M.BIN" % letter, "after the restart")

    at_restart = 0

    def restart(self):
        self.event("Ctrl+Alt+Del")
        type_text(self.q, "CLS\n")
        time.sleep(2)
        self.at_restart = len(self.log())       # what the log holds of the restart itself is after this
        self.q.keys("ctrl", "alt", "delete")
        time.sleep(8)
        return self.boot("restart")

    def bios(self, label):
        """INT 13h on the disk the BIOS serves: read and written, its data as in the image"""
        self.cmd("CLS", "cls", 30)
        self.probes += 1
        self.cmd("C:\\RDCU\\I13LBA %d" % self.probes, "i13", 60)
        rows = list(self.res["screens"].values())[-1]
        self.check(any("I13 DONE" in r for r in rows), "INT 13h serves the disk " + label)

    @staticmethod
    def boots(lines):
        """the register accesses of each boot, a run of one access as one, a doorbell's only told
        as such; and the first boot's, both without the one read of CC (14h) the survey makes"""
        got = []
        for ln in lines:
            m = re.search(r"mmio_(read|write) addr 0x([0-9a-f]+)(.*)", ln)
            if m is None:
                what = "start" if "start_success" in ln else "" if "doorbell" in ln else ln
            elif int(m.group(2), 16) >= 0x1000:
                what = "doorbells"
            else:
                what = m.group(1) + " " + m.group(2) + (m.group(3) if m.group(1) == "write" else "")
            if what == "read 8" and (not got or "start" in got[-1]):
                got.append([])              # VS, the BIOS's first access
            if what and (not got or got[-1][-1:] != [what] or what == "read 14"):
                got[-1:] = [(got[-1] if got else []) + [what]]
        for b in got:
            if b[-3:] == ["doorbells", "read 14", "doorbells"]:
                del b[-2:]
            elif b[-2:] == ["doorbells", "read 14"]:
                del b[-1]
        return got, got[0] if got else []

    @staticmethod
    def doorbells(lines):
        """whether every doorbell is the BIOS's: a queue's tail and then its head one on, a command
        at a time, from 0 at each start; one written by another breaks the count. A limit: a
        whole command put into the BIOS's own queue, whose memory the driver never learns, and
        completed there would not be told from the BIOS's."""
        def follows(old, new):
            # to 0 only at the end of a queue: 64 entries or more, a power of two
            return new == old + 1 or (new == 0 and old >= 63 and (old + 1) & old == 0)

        at = {}
        for ln in lines:
            if "start_success" in ln:
                if any(waits for _, _, waits in at.values()):
                    return False
                at = {}
            m = re.search(r"doorbell_(sq|cq) .qid (\d+) new_(?:tail|head) (\d+)", ln)
            if m is None:
                continue
            q, value = int(m.group(2)), int(m.group(3))
            tail, head, waits = at.get(q, (0, 0, False))
            if m.group(1) == "sq":
                if waits or not follows(tail, value):
                    return False
                at[q] = value, head, True
            else:
                if not waits or not follows(head, value):
                    return False
                at[q] = tail, value, False
        return not any(waits for _, _, waits in at.values())

    def judge(self):
        """the image, with QEMU ended: no sector changed that DOS's writes do not change"""
        a = self.a
        diff = changed(self.before, self.img)
        self.res["sectors changed"] = len(diff)
        outside = [s for s in diff if s < PART or s >= self.end]
        if a.scenario in BIOS_SERVED:
            self.check(diff == [I13_LBA], "only the sector INT 13h wrote changed")
            # before the driver takes or grants anything, INIT reads the BIOS's disks by INT 13h and
            # logs each sector's CRC-32: the reading before the driver's start
            with open(self.before, "rb") as f:
                head = f.read(4096)
                boots = []
                for part in self.log().split("RDC USB Driver for DOS ")[1:]:
                    boots.append({})
                    for s, crc in re.findall(r"BIOS disk 81h: sector (\d+), CRC-32 ([0-9a-f]{8})", part):
                        f.seek(int(s) * 512)
                        boots[-1][int(s)] = boots[-1].get(int(s), True) and "%08x" % zlib.crc32(f.read(512)) == crc
            self.res["read before the driver's start"] = boots
            self.check(len(boots) == self.probes and all({0, PART} <= set(b) and all(b.values()) for b in boots),
                       "INT 13h read what the image holds before the driver's start, each boot")
            for i in range(1, self.probes + 1):
                self.check(get_file(self.disk, "/RDCU/I13%d.BIN" % i) == head + b"%d" % i * 512,
                           "INT 13h read what the image holds, and what it wrote (%d)" % i)
            with open(self.img, "rb") as f:
                f.seek(I13_LBA * 512)
                self.check(f.read(512) == b"%d" % self.probes * 512, "the last write of INT 13h is on the disk")
            outside = [s for s in outside if s != I13_LBA]
        self.check(not outside, "no sector outside the partition changed")
        if outside:
            self.res["outside"] = outside[:32]
        if a.scenario == "nonvme":
            self.check(not diff, "not one sector changed")
        elif a.scenario == "format":
            vol = Volume(self.img)
            # the layout is judged against the one the image was made with, before it says which
            # sectors are data
            old = Volume(self.before)
            self.check(all(getattr(vol, k) == getattr(old, k) for k in
                           ("spc", "reserved", "nfat", "root_ents", "total", "fatsz", "fat32", "root")),
                       "FORMAT kept the volume's layout")
            self.check({n for n, e in vol.dir.items() if not e[11] & 8} == {name11(n) for n in self.written},
                       "FORMAT emptied the root directory: only the files written after it are there")
            own = {c for n in self.written for c in vol.file_chain(name11(n))}
            past = past_the_end(vol, [name11(n) for n in self.written])
            bad = [s for s in diff if s >= PART + old.data and
                   (s in past or (s - PART - old.data) // old.spc + 2 not in own)]
            self.check(vol.total <= self.end - PART, "the volume FORMAT made is within the partition")
            saved = mirror_area(self.before, self.img) if a.system == "fd14" else {}
            if a.system == "fd14":
                self.check(saved, "what FORMAT saves for UNFORMAT is at the volume's end")
            with open(self.img, "rb") as f:
                left = []
                for s in sorted(set(bad) | set(saved)):
                    f.seek(s * 512)
                    if f.read(512) != saved.get(s):
                        left.append(s)
            self.res["saved by FORMAT for UNFORMAT"] = len(saved)
            self.res["changed wrongly"] = left[:32]
            self.check(not left, "no other data than FORMAT's and the files'")
        elif a.scenario not in BIOS_SERVED:
            wrong, bad = wrong_sectors(Volume(self.before), Volume(self.img), [s for s in diff if s not in outside],
                                       [name11(n) for n in self.written])
            self.res["changed wrongly"] = wrong[:32] + bad[:32]
            self.check(not wrong, "no sector changed but those of the files written")
            self.check(not bad, "no FAT or directory entry changed but those of the files written")
            for t, n, s in SIZES:
                self.check(get_vol(self.img, "N%s.BIN" % t) == gen_data(n, s + THERE), "N%s.BIN as it was" % t)
        for name, (n, s) in self.written.items():
            self.check(get_vol(self.img, name) == gen_data(n, s), "%s read back on the host" % name)
        with open(self.trace, encoding="ascii", errors="replace") as f:
            lines = [ln.strip() for ln in f if "pci_nvme_" in ln]
        self.res["trace"] = {k: sum(k in ln for ln in lines) for k in
                             ("mmio_start_success", "mmio_stopped", "mmio_shutdown_set", "mmio_shutdown_cleared", "err_")}
        if a.scenario == "nonvme":
            self.check(not lines, "without /NVME: the controller not accessed")
        elif a.scenario in BIOS_SERVED:
            got, want = self.boots(lines)
            self.res["register accesses"] = got
            self.check(self.doorbells(lines), "no command but the BIOS's given to the controller")
            self.check(len(got) == self.probes and all(b == want for b in got) and want.count("start") == 1 and
                       want[want.index("start") + 1:] == BIOS_READY,
                       "each boot of the BIOS sets the controller up the same way, the survey reads CC once at most, "
                       "and nothing else reads or writes a register of it")
        else:
            # the driver logs clean only when the controller reported its shutdown complete
            self.check(any("mmio_shutdown_set" in ln for ln in lines) and
                       re.search(r"dos: nvme: \S+ \(generation \d+\): clean", self.log()[self.at_restart:]),
                       "the controller shut down at the restart, and reported it complete")

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        self.image()
        text = config_sys(a.system, a.mem)
        if a.scenario != "nonvme":
            text = text.replace("RDCUDOS.SYS", "RDCUDOS.SYS /NVME")
        files = {"/" + SYSTEMS[a.system]["config"]: text.encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        for t, n, s in SIZES:
            files["/RDCU/F%s.BIN" % t] = gen_data(n, s)
            files["/RDCU/N%s.BIN" % t] = gen_data(n, s + THERE)
        if a.scenario in BIOS_SERVED:
            com = os.path.join(self.dir, "I13LBA.COM")
            subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", com, os.path.join(HERE, "i13lba.asm")])
            with open(com, "rb") as f:
                files["/RDCU/I13LBA.COM"] = f.read()
        for n in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
            with open(os.path.join(a.driver, n), "rb") as f:
                files["/RDCU/" + n] = f.read()
        put_files(self.disk, files)
        self.start()
        try:
            self.body()
        except Exception as e:
            self.fail("stopped by %r" % e)
        finally:
            self.stop()
            log = self.log()
            self.check("RDC USB Driver for DOS " in log, "the driver loaded")
            self.judge()
            self.res["nvme log"] = [ln for ln in log.splitlines() if "nvme" in ln.lower() or "pcihp" in ln]
            mem = get_file(self.disk, "/RDCU/MEMC.TXT")
            self.res["memc"] = [ln for ln in (mem or b"").decode("ascii", "replace").splitlines() if "RDCU" in ln.upper()]
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)
            if not a.keep:
                os.remove(self.before)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi", "high"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--scenario", default="main", choices=["main", "fat32", "format", "nonvme", "direct", "pretunnel"])
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--bios", default="", help="QEMU's folder of firmware (-L)")
    ap.add_argument("--nasm", default="")
    ap.add_argument("--port", type=int, default=4870)
    ap.add_argument("--cpu", default="pentium3")
    ap.add_argument("--keep", action="store_true", help="keep the image's copy made before the run")
    a = ap.parse_args()
    if a.scenario == "fat32" and a.system != "fd14":
        ap.error("fat32 needs a DOS that mounts FAT32")
    r = Nvme(a)
    r.go()
    print(json.dumps({"checks": r.res.get("checks"), "failures": r.res["failures"]}, indent=1))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
