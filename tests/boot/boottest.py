"""boottest.py - the host test of the loader's boot sector and FAT reader (src/boot/rdcubs.asm,
src/boot/rdcubfat.inc; design record 0017, section 10, step 1).

Written new in rdc-usb-dos; test code, not a driver of this project. Each case makes a FAT12
or FAT16 file system in memory (a floppy, or a partition after 63 hidden sectors), puts the
boot sector built from rdcubs.asm into it with the file system's own BPB merged in, as the
maker is to do (record 0017, section 9), and runs it on rm386.py's interpreter beside this
file, with a fake BIOS: INT 13h over the image (reset, the CHS read, and where the case gives
them the EDD check and packet read; a floppy's read that crosses its track or a 64 KB boundary
of memory is refused as such BIOSes refuse it), INT 10h's teletype, INT 16h and INT 18h. The
boot sector passes a case when it jumps to 0800:0000 with the file whole at 8000h, DL its drive
and the BPB in place, or, for a case that must fail, shows its line, waits for the key and
calls INT 18h. The FAT reader is run the same way through fattest.asm beside this file, which
reads the file in 64 KB parts and reports each.

Usage (python 3, standard library only):
    python boottest.py run BS.BIN FATTEST.BIN          every case
    python boottest.py alter --nasm NASM --repo ROOT --work DIR [--jobs N | --serial]
        each altered copy of rdcubs.asm and rdcubfat.inc below assembled and run: each must
        fail at least one case, and the copies as they are must pass all; the copies run over
        N worker processes (DOSJ takes precedence, default 4; --serial or --jobs 1 one by one), their
        output in the copies' order, the same output and exit code either way
The exit code is 0 when every check passes.
"""

import argparse
import os
import random
import shutil
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import rm386  # noqa: E402
import altpar  # noqa: E402

SEC = 512


# ---------------------------------------------------------------- the file system
class Disk:
    """A disk of sectors held sparse (absent sectors read as zeros)."""

    def __init__(self, total, spt, heads, drive, edd):
        self.total, self.spt, self.heads, self.drive, self.edd = total, spt, heads, drive, edd
        self.sec = {}
        self.fail = {}          # lba -> number of reads of it still to fail (-1: always)
        self.reads = []
        self.resets = 0

    def get(self, lba):
        return self.sec.get(lba, bytes(SEC))

    def put(self, lba, data):
        assert len(data) == SEC
        self.sec[lba] = bytes(data)


class FS:
    """A FAT12 or FAT16 file system, its type by its cluster count (Microsoft's FAT
    specification: below 4085 clusters FAT12)."""

    def __init__(self, disk, hidden, clusters=None, spc=1, rootents=224, rsvd=1, nfats=2,
                 media=0xF8, total=None, spf=None, label=None):
        self.d, self.hidden, self.spc, self.rootents = disk, hidden, spc, rootents
        self.rsvd, self.nfats, self.media = rsvd, nfats, media
        self.rootsecs = (rootents * 32 + SEC - 1) // SEC
        if total is not None:
            self.total, self.spf = total, spf
            self.n = (total - rsvd - nfats * spf - self.rootsecs) // spc
        else:
            self.n = clusters
            ent = 1.5 if clusters < 4085 else 2
            self.spf = int(((clusters + 2) * ent + SEC - 1) // SEC)
            self.total = rsvd + nfats * self.spf + self.rootsecs + clusters * spc
        self.f16 = self.n >= 4085
        self.label = label if label is not None else (b"FAT16   " if self.f16 else b"FAT12   ")
        self.fat = [0] * (self.n + 2)
        self.fat[0] = (0xFF00 | media) if self.f16 else (0xF00 | media)
        self.fat[1] = 0xFFFF if self.f16 else 0xFFF
        self.dirents = []
        self.data = {}
        self.fatbase = hidden + rsvd
        self.rootbase = self.fatbase + nfats * self.spf
        self.database = self.rootbase + self.rootsecs

    def eoc(self):
        return 0xFFFF if self.f16 else 0xFFF

    def add(self, name, data, clusters=None, attr=0x20, eoc=None):
        """A file of the root directory; its clusters as given, else the first free run."""
        if clusters is None:
            need = (len(data) + self.spc * SEC - 1) // (self.spc * SEC)
            clusters = []
            c = 2
            while len(clusters) < need:
                if self.fat[c] == 0 and c not in self.data:
                    clusters.append(c)
                c += 1
        for i, c in enumerate(clusters):
            nxt = clusters[i + 1] if i + 1 < len(clusters) else (eoc or self.eoc())
            self.fat[c] = nxt
        cb = self.spc * SEC
        for i, c in enumerate(clusters):
            self.data[c] = data[i * cb:(i + 1) * cb]
        first = clusters[0] if clusters else 0
        self.dirents.append(self.entry(name, attr, first, len(data)))
        return clusters

    def entry(self, name, attr, first, size):
        assert len(name) == 11
        return name + bytes([attr]) + bytes(14) + struct.pack("<HI", first, size)

    def raw_entry(self, e):
        self.dirents.append(e)

    def bpb(self, bps=SEC, spc=None, drive=0):
        """bytes 0Bh to 3Dh of the boot sector: the BPB and the extended BPB"""
        tot16 = self.total if self.total < 0x10000 else 0
        tot32 = 0 if tot16 else self.total
        b = struct.pack("<HBHBHHBHHHII", bps, self.spc if spc is None else spc, self.rsvd,
                        self.nfats, self.rootents, tot16, self.media, self.spf, self.d.spt,
                        self.d.heads, self.hidden, tot32)
        b += struct.pack("<BBBI", drive, 0, 0x29, 0x12345678) + b"NO NAME    " + self.label
        assert len(b) == 0x3E - 0x0B
        return b

    def write(self, boot, **bpbargs):
        """the boot sector (its code with this file system's BPB merged in), the FATs, the
        root directory and the data"""
        bs = bytearray(boot)
        bs[0x0B:0x3E] = self.bpb(**bpbargs)
        self.d.put(self.hidden, bs)
        raw = bytearray(self.spf * SEC)
        for i, v in enumerate(self.fat):
            if self.f16:
                struct.pack_into("<H", raw, 2 * i, v)
            else:
                o = i * 3 // 2
                if i & 1:
                    raw[o] = (raw[o] & 0x0F) | ((v << 4) & 0xF0)
                    raw[o + 1] = (v >> 4) & 0xFF
                else:
                    raw[o] = v & 0xFF
                    raw[o + 1] = (raw[o + 1] & 0xF0) | ((v >> 8) & 0x0F)
        for k in range(self.nfats):
            for s in range(self.spf):
                chunk = raw[s * SEC:(s + 1) * SEC]
                if any(chunk):
                    self.d.put(self.fatbase + k * self.spf + s, chunk)
        root = b"".join(self.dirents)
        assert len(root) <= self.rootents * 32
        for s in range((len(root) + SEC - 1) // SEC):
            self.d.put(self.rootbase + s, root[s * SEC:(s + 1) * SEC].ljust(SEC, b"\0"))
        for c, blob in self.data.items():
            blob = blob.ljust(self.spc * SEC, b"\0")
            for s in range(self.spc):
                self.d.put(self.database + (c - 2) * self.spc + s, blob[s * SEC:(s + 1) * SEC])


# ---------------------------------------------------------------- the fake BIOS
class Bios:
    def __init__(self, cpu, disk):
        self.cpu, self.d = cpu, disk
        self.text = ""
        self.keys = 0
        self.events = []
        cpu.ints[0x13] = self.int13
        cpu.ints[0x10] = self.int10
        cpu.ints[0x16] = self.int16
        cpu.ints[0x18] = self.int18

    def ret(self, ah, cf):
        c = self.cpu
        c.put(4, 8, ah)
        c.cf = int(cf)

    def read(self, lba, n, seg, off):
        c, d = self.cpu, self.d
        if lba + n > d.total or n == 0:
            return 0x04
        if lba + n > getattr(d, "limit", d.total):
            self.events.append("a read past the volume at %d" % lba)
        if d.drive < 0x80:
            phys = (seg << 4) + off
            if (phys >> 16) != ((phys + n * SEC - 1) >> 16):
                return 0x09                     # DMA across a 64 KB boundary
        for i in range(n):
            left = d.fail.get(lba + i, 0)
            if left:
                if left > 0:
                    d.fail[lba + i] = left - 1
                return 0x80 if d.drive >= 0x80 else 0x04
        for i in range(n):
            data = d.get(lba + i)
            base = ((seg << 4) + off + i * SEC) & 0xFFFFF
            c.mem[base:base + SEC] = data
            d.reads.append(lba + i)
        return 0

    def int13(self, c):
        ah = c.get(4, 8)
        dl = c.get(2, 8)
        d = self.d
        if dl != d.drive:
            self.events.append("int13 %02Xh for drive %02Xh" % (ah, dl))
            return self.ret(0x01, 1)
        if ah == 0x00:
            d.resets += 1
            return self.ret(0, 0)
        if ah == 0x02:
            n = c.get(0, 8)
            cl, ch, dh = c.get(1, 8), c.get(5, 8), c.get(6, 8)
            cyl = ch | ((cl & 0xC0) << 2)
            s = cl & 0x3F
            h = dh
            if s == 0 or s > d.spt or h >= d.heads:
                return self.ret(0x01, 1)
            if s - 1 + n > d.spt:
                return self.ret(0x01 if d.drive >= 0x80 else 0x04, 1)   # across the track
            lba = (cyl * d.heads + h) * d.spt + s - 1
            e = self.read(lba, n, c.s[rm386.ES], c.get(3, 16))
            if not e:
                c.put(0, 8, n)
            return self.ret(e, e != 0)
        if ah == 0x41:
            if not d.edd or c.get(3, 16) != 0x55AA:
                return self.ret(0x01, 1)
            c.put(3, 16, 0xAA55)
            c.put(1, 16, 0x0001)
            return self.ret(0x21, 0)
        if ah == 0x42:
            if not d.edd:
                return self.ret(0x01, 1)
            p = c.lin(rm386.DS, c.get(6, 16))
            size, _, n, off, seg, lba = struct.unpack_from("<BBHHHQ", c.mem, p)
            if size < 16 or n > 127:
                return self.ret(0x01, 1)
            e = self.read(lba, n, seg, off)
            return self.ret(e, e != 0)
        raise rm386.Unsupported("INT 13h function %02Xh" % ah)

    def int10(self, c):
        if c.get(4, 8) != 0x0E:
            raise rm386.Unsupported("INT 10h function %02Xh" % c.get(4, 8))
        if c.get(7, 8) != 0:
            self.events.append("teletype on page %d" % c.get(7, 8))
        self.text += chr(c.get(0, 8))

    def int16(self, c):
        if c.get(4, 8) != 0x00:
            raise rm386.Unsupported("INT 16h function %02Xh" % c.get(4, 8))
        self.keys += 1
        self.events.append("key")
        c.put(0, 16, 0x1C0D)

    def int18(self, c):
        self.events.append("int18")
        raise rm386.Stop("int18")


# ---------------------------------------------------------------- the runs
def boot_run(bs_disk_sector, disk):
    """the boot sector at 0:7C00h; the outcome and the CPU"""
    c = rm386.CPU()
    for i in range(0x8000, 0xA0000, 4):
        c.mem[i:i + 4] = b"\xde\xad\xbe\xef"
    c.mem[0x7C00:0x7E00] = bs_disk_sector
    c.s = [0] * 6
    c.ip = 0x7C00
    c.put(2, 8, disk.drive)
    c.put(rm386.SP, 16, 0x7C00)
    c.iflag = 0
    b = Bios(c, disk)
    c.stops[(0x0800, 0x0000)] = "loaded"
    try:
        c.run()
    except rm386.Stop as e:
        return e.why, c, b
    except (rm386.Unsupported, rm386.Halt, rm386.DivideError) as e:
        return "error: %s" % e, c, b
    return "ran out", c, b


def fat_run(harness, disk, name):
    c = rm386.CPU()
    c.mem[0x7C00:0x7E00] = disk.get(disk.boot_lba)
    prog = bytearray(harness)
    prog[3:14] = name
    c.mem[0x10000:0x10000 + len(prog)] = prog
    c.s = [0x1000, 0x1000, 0, 0x1000, 0, 0]
    c.ip = 0
    c.put(2, 8, disk.drive)
    c.put(rm386.SP, 16, 0x7BF0)
    b = Bios(c, disk)
    got = bytearray()

    def part(cpu):
        n = cpu.get(1, 32)
        if n > 0x10000:
            raise rm386.Stop("part of %d bytes" % n)
        got.extend(cpu.mem[0x30000:0x30000 + n])

    def end(cpu):
        raise rm386.Stop("end", cpu.get(0, 8))

    c.ints[0xF1] = part
    c.ints[0xF2] = end
    try:
        c.run()
    except rm386.Stop as e:
        if e.why == "end":
            return e.value, bytes(got), b
        return "stop: %s" % e.why, bytes(got), b
    except (rm386.Unsupported, rm386.Halt, rm386.DivideError) as e:
        return "error: %s" % e, bytes(got), b
    return "ran out", bytes(got), b


# ---------------------------------------------------------------- the cases
NAME = b"RDCUBOOTBIN"
CORE = b"RDCUCOREBIN"


def blob(n, seed):
    r = random.Random(seed)
    return bytes(r.getrandbits(8) for _ in range(n))


def floppy(kind, edd=False):
    """720 KB and 1.44 MB as DOS formats them"""
    if kind == 720:
        d = Disk(1440, 9, 2, 0x00, edd)
        fs = FS(d, 0, total=1440, spf=3, spc=2, rootents=112, media=0xF9)
    else:
        d = Disk(2880, 18, 2, 0x00, edd)
        fs = FS(d, 0, total=2880, spf=9, spc=1, rootents=224, media=0xF0)
    d.boot_lba = 0
    return d, fs


def partition(clusters, spc, edd, rootents=512):
    """a FAT16 or FAT12 partition of a hard disk after 63 hidden sectors, 16 heads and 63
    sectors a track"""
    probe = FS(Disk(1, 63, 16, 0x80, edd), 63, clusters=clusters, spc=spc, rootents=rootents)
    total = 63 + probe.total + 63
    d = Disk(total, 63, 16, 0x80, edd)
    fs = FS(d, 63, clusters=clusters, spc=spc, rootents=rootents)
    mbr = bytearray(SEC)
    struct.pack_into("<BBBBBBBBII", mbr, 0x1BE, 0x80, 1, 1, 0, 0x06 if fs.f16 else 0x01,
                     0xFE, 0xFF, 0xFF, 63, fs.total)
    mbr[510:512] = b"\x55\xaa"
    d.put(0, mbr)
    d.boot_lba = 63
    return d, fs


def cases():
    """(label, builder, expect): builder() gives the disk with the file system written;
    expect: "ok" with the file's bytes, or a failure (boot sector: "line"; reader: its
    code 1, 2, 3 or 4)"""
    out = []

    def add(label, make, data, bexp, fexp, name=NAME):
        out.append((label, make, data, bexp, fexp, name))

    loader = blob(20 * 1024 + 123, 1)
    core = blob(330 * 1024 + 77, 2)

    def mk(kind, files, edd=False, pre=None, fixup=None, bpbargs=None):
        def make(bs):
            d, fs = floppy(kind, edd) if isinstance(kind, int) else kind()
            if pre:
                pre(fs)
            for f in files:
                fs.add(*f[:2], **(f[2] if len(f) > 2 else {}))
            fs.write(bs, drive=d.drive, **(bpbargs or {}))
            if fixup:
                fixup(d, fs)
            return d, fs
        return make

    # floppies, contiguous
    for kind in (720, 1440):
        for edd in (False, True):
            add("fd%d %s contiguous" % (kind, "edd" if edd else "chs"),
                mk(kind, [(NAME, loader), (CORE, core)], edd), loader, "ok", "ok")
            add("fd%d %s the core" % (kind, "edd" if edd else "chs"),
                mk(kind, [(NAME, loader), (CORE, core)], edd), core, "ok", "ok", CORE)

    # 1.44 MB: the file in the third root sector, past deleted, long-name, label and
    # directory entries; its clusters across the FAT12 entry that spans two FAT sectors
    # (cluster 341 at byte 511), fragmented and out of order
    def crowd(fs):
        fs.raw_entry(fs.entry(b"RDCUBOOT   ", 0x08, 0, 0))        # a volume label
        for i in range(30):
            e = bytearray(fs.entry(b"FILE%04d   " % i, 0x20, 0, 0))
            if i % 3 == 0:
                e[0] = 0xE5
            if i % 5 == 1:
                e[11] = 0x0F
            fs.raw_entry(bytes(e))
    frag = list(range(339, 345)) + [700, 699, 698] + list(range(1200, 1300, 3))
    frag = frag[:(len(loader) + 511) // 512]
    for edd in (False, True):
        add("fd1440 %s crowded root, fragmented across the spanning entry" %
            ("edd" if edd else "chs"),
            mk(1440, [(NAME, loader, {"clusters": frag})], edd, pre=crowd), loader, "ok", "ok")
    big = list(range(2840, 2700, -1)) + list(range(400, 1000))
    assert len(frag) * 512 >= len(loader) and len(big) * 512 >= len(core)
    big = big[:(len(core) + 511) // 512]
    add("fd1440 chs the core fragmented, descending runs",
        mk(1440, [(CORE, core, {"clusters": big})]), core, "ok", "ok", CORE)
    def shadow(fs):
        fs.raw_entry(fs.entry(NAME, 0x10, 5, 0))
        fs.raw_entry(fs.entry(NAME, 0x08, 0, 0))
    add("fd1440 chs a directory and a label of the name first",
        mk(1440, [(NAME, loader)], pre=shadow), loader, None, "ok")
    # two files on alternate clusters, so that each FAT12 entry shares its bytes with the
    # other file's: the nibbles of a neighbour in use
    n41 = (len(loader) + 511) // 512
    for edd in (False, True):
        add("fd1440 %s two files on alternate clusters" % ("edd" if edd else "chs"),
            mk(1440, [(b"OTHER   BIN", blob(n41 * 512, 3),
                       {"clusters": [601 + 2 * i for i in range(n41)]}),
                      (NAME, loader, {"clusters": [600 + 2 * i for i in range(n41)]})], edd),
            loader, "ok", "ok")
    add("fd1440 chs end mark 0FF8h", mk(1440, [(NAME, loader, {"eoc": 0xFF8})]), loader, "ok", "ok")

    # FAT16 partitions, each cluster size, and the FAT12/FAT16 boundary
    for spc in (1, 2, 4, 8, 16, 32, 64):
        for edd in (False, True):
            n = 4085 + spc * 7
            mk_part = (lambda n=n, spc=spc, edd=edd: partition(n, spc, edd))

            def scatter(fs, spc=spc):
                cl = fs.n + 1
                return [cl - 3 * i for i in range((len(core) + spc * 512 - 1) // (spc * 512))]

            def make(bs, mk_part=mk_part, scatter=scatter):
                d, fs = mk_part()
                fs.add(NAME, loader)
                fs.add(CORE, core, clusters=scatter(fs))
                fs.write(bs, drive=d.drive)
                return d, fs
            lab = "fat16 spc %d %s" % (spc, "edd" if edd else "chs")
            add(lab, make, loader, "ok", "ok")
            add(lab + " the core scattered", make, core, "ok", "ok", CORE)
    for n, label in ((4084, "fat12 4084 clusters"), (4085, "fat16 4085 clusters")):
        def make(bs, n=n):
            d, fs = partition(n, 1, True)
            fs.add(NAME, loader, clusters=[n + 1 - 2 * i for i in range(41)])
            fs.add(CORE, core)
            fs.write(bs, drive=d.drive)
            return d, fs
        add(label, make, loader, "ok", "ok")
        add(label + " the core", make, core, "ok", "ok", CORE)

    # read errors: one that the second try gets past, one that never does
    def flaky(d, fs):
        d.fail[fs.database + 3] = 1
        d.fail[fs.fatbase] = 1
        d.fail[fs.rootbase] = 1
        d.fail[fs.database + 400] = 1   # past sector 255: a try again must keep the sector's number
    add("fd1440 a read that fails once", mk(1440, [(NAME, loader), (CORE, core)], fixup=flaky),
        loader, "ok", "ok")
    add("fd1440 the core, a read that fails once",
        mk(1440, [(NAME, loader), (CORE, core)], fixup=flaky), core, "ok", "ok", CORE)

    for edd in (False, True):
        def flakyhd(bs, edd=edd):
            d, fs = partition(5000, 4, edd)
            fs.add(NAME, loader)
            fs.add(CORE, core)
            fs.write(bs, drive=d.drive)
            flaky(d, fs)
            return d, fs
        lab = "fat16 %s a read that fails once" % ("edd" if edd else "chs")
        add(lab, flakyhd, loader, "ok", "ok")
        add(lab + ", the core", flakyhd, core, "ok", "ok", CORE)

    def dead(d, fs):
        d.fail[fs.database + 5] = -1
        d.fail[fs.database + 50] = -1
    add("fd1440 a data sector never read", mk(1440, [(NAME, loader), (CORE, core)], fixup=dead),
        None, "line", 3)
    add("fd1440 the core, a data sector never read",
        mk(1440, [(CORE, core, {"clusters": list(range(30, 30 + 661))})], fixup=dead),
        None, "line", 3, CORE)

    def deadfat(d, fs):
        d.fail[fs.fatbase + 1] = -1
        d.fail[fs.fatbase + 2] = -1
    add("fd1440 a FAT sector never read",
        mk(1440, [(NAME, loader, {"clusters": list(range(500, 541))})], fixup=deadfat),
        None, "line", 3)

    # no file, an empty one, a chain with a free cluster, one cut short, a bad cluster
    add("fd1440 no file", mk(1440, [(b"OTHER   BIN", loader)]), None, "line", 2)
    add("fd1440 an empty file", mk(1440, [(NAME, b"")]), None, "line", 0)

    def freehole(bs):
        d, fs = floppy(1440)
        cl = fs.add(NAME, loader)
        fs.fat[cl[10]] = 0
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fd1440 a free cluster in the chain", freehole, None, "line", 4)

    def shortchain(bs):
        d, fs = floppy(1440)
        cl = fs.add(NAME, loader)
        fs.fat[cl[20]] = fs.eoc()
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fd1440 a chain that ends before the size", shortchain, None, "short", 4)

    def badclu(bs):
        d, fs = floppy(1440)
        cl = fs.add(NAME, loader)
        fs.fat[cl[20]] = 0xFF7
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fd1440 a bad cluster's mark in the chain", badclu, None, "short", 4)

    def badclu16(bs):
        d, fs = partition(5000, 2, True)
        cl = fs.add(NAME, loader)
        fs.fat[cl[5]] = 0xFFF7
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fat16 a bad cluster's mark in the chain", badclu16, None, "short", 4)

    # the bad cluster's mark before the last cluster, on file systems of the most clusters
    # each type has, so that the cluster of that number lies just past the file system and
    # can be read: taken as the next cluster it would end the file whole, wrong; 65,526
    # clusters, more than FAT16 has, put 0FFF7h inside the count: the last cluster taken is
    # 0FFF6h (B21)
    for n, mark in ((4084, 0xFF7), (65524, 0xFFF7), (65526, 0xFFF7)):
        def lastbad(bs, n=n, mark=mark):
            d, fs = partition(n, 1, True)
            cl = fs.add(NAME, loader)
            fs.fat[cl[-2]] = mark
            if mark < len(fs.fat):
                fs.fat[mark] = fs.eoc()     # the chain whole through it: only the cap tells
            fs.write(bs, drive=d.drive)
            assert fs.database + mark - 2 < d.total
            return d, fs
        add("%d clusters, the bad cluster's mark before the last" % n, lastbad, None, "short", 4)

    # clusters outside the volume and chains that loop (B21, B22): the reader refuses each
    # with code 4 before it reads a sector past the volume. The boot sector is not given them:
    # a chain that loops, or leaves the volume, is its limit (question 679). A 1.44 MB floppy
    # has 2,847 clusters, 2 to 2,848, and FAT room for 3,072 entries.
    def chained(change, kind=1440, data=loader, first=None):
        def make(bs):
            d, fs = floppy(kind) if isinstance(kind, int) else kind()
            cl = fs.add(NAME, data)
            change(fs, cl)
            if first is not None:
                e = bytearray(fs.dirents[-1])
                struct.pack_into("<H", e, 0x1A, first(fs))
                fs.dirents[-1] = bytes(e)
            fs.write(bs, drive=d.drive)
            return d, fs
        return make

    def setfat(i, v):
        def change(fs, cl):
            fs.fat[cl[i]] = v(fs, cl) if callable(v) else v
        return change

    def nothing(fs, cl):
        pass
    add("fd1440 the first cluster 1", chained(nothing, first=lambda fs: 1), None, None, 4)
    add("fd1440 the first cluster past the volume",
        chained(nothing, first=lambda fs: fs.n + 2), None, None, 4)
    add("fd1440 the first cluster far past the volume (0FF0h)",
        chained(nothing, first=lambda fs: 0xFF0), None, None, 4)
    add("fd1440 cluster 1 in the chain", chained(setfat(7, 1)), None, None, 4)
    add("fd1440 the cluster just past the volume in the chain",
        chained(setfat(7, lambda fs, cl: fs.n + 2)), None, None, 4)
    add("fd1440 a cluster past the volume, in the FAT's room, in the chain",
        chained(setfat(7, lambda fs, cl: 3000)), None, None, 4)

    def lastok(fs, cl):
        # the file's last cluster the volume's last: in the volume, read
        fs.fat[cl[-2]] = fs.n + 1
        fs.fat[fs.n + 1] = fs.eoc()
        fs.data[fs.n + 1] = fs.data.pop(cl[-1])
        fs.fat[cl[-1]] = 0
    add("fd1440 the volume's last cluster in the chain", chained(lastok), loader, None, "ok")

    def last16(bs):
        d, fs = partition(5000, 2, True)
        cl = fs.add(NAME, loader)
        fs.fat[cl[3]] = fs.n + 2
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fat16 the cluster just past the volume in the chain", last16, None, None, 4)

    def pastrun(bs):
        # the file's clusters run to the volume's last and on, in the same run, into the one
        # past it, which the disk holds (63 sectors follow the partition)
        d, fs = partition(5000, 1, True)
        k = (len(loader) + 511) // 512
        fs.fat.append(0)
        fs.add(NAME, loader, clusters=list(range(fs.n + 3 - k, fs.n + 3)))
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fat16 a run of clusters past the volume's last", pastrun, None, None, 4)
    add("fd1440 a chain that loops back", chained(setfat(20, lambda fs, cl: cl[3])),
        None, None, 4)
    add("fd1440 a cluster that is its own next", chained(setfat(9, lambda fs, cl: cl[9])),
        None, None, 4)
    add("fd1440 the last cluster's next the first, no end mark",
        chained(setfat(-1, lambda fs, cl: cl[0])), None, None, 4)
    add("fd1440 a chain longer than the file",
        chained(setfat(-1, lambda fs, cl: 2000), data=loader), None, None, 4)

    def coreloop(bs):
        d, fs = floppy(1440)
        cl = fs.add(CORE, core)
        fs.fat[cl[-1]] = cl[200]
        fs.write(bs, drive=d.drive)
        return d, fs
    add("fd1440 the core, its last cluster's next inside the file", coreloop, None, None, 4, CORE)

    # BPBs the reader refuses (the boot sector is not given them: the maker refuses them)
    add("fd1440 a BPB of 1024-byte sectors", mk(1440, [(NAME, loader)], bpbargs={"bps": 1024}),
        None, None, 1)
    add("fd1440 a BPB of 0 sectors a cluster", mk(1440, [(NAME, loader)], bpbargs={"spc": 0}),
        None, None, 1)

    def total(n):
        def fix(d, fs):
            s = bytearray(d.get(d.boot_lba))
            struct.pack_into("<H", s, 0x13, n)
            d.put(d.boot_lba, bytes(s))
        return fix
    # 1 + 2 * 9 + 14 = 33 sectors before the data: 33 leaves none, 20 less than none (B21)
    add("fd1440 a BPB whose total ends before the data", mk(1440, [(NAME, loader)], fixup=total(20)),
        None, None, 1)
    add("fd1440 a BPB whose total ends at the data", mk(1440, [(NAME, loader)], fixup=total(33)),
        None, None, 1)
    add("fd720 a BPB of less than a cluster after the data",
        mk(720, [(NAME, loader)], fixup=lambda d, fs: total(fs.database + 1)(d, fs)), None, None, 1)
    return out


def run_all(bs, harness, verbose=True):
    fails = 0
    checks = 0
    for label, make, data, bexp, fexp, name in cases():
        d, fs = make(bs)
        d.limit = fs.hidden + fs.total          # a read past the volume is an event, a fault
        # the boot sector (only for its own file, and for BPBs it is given)
        if name == NAME and bexp is not None:
            checks += 1
            why, c, b = boot_run(d.get(d.boot_lba), d)
            bad = None
            if bexp != "ok":
                # the sector follows a damaged chain where it leads, past the volume too: its
                # limit (question 679), which the loader's reader does not share
                b.events = [e for e in b.events if not e.startswith("a read past the volume")]
            if bexp == "ok":
                if why != "loaded":
                    bad = "ended %s, shown %r" % (why, b.text)
                elif c.mem[0x8000:0x8000 + len(data)] != data:
                    bad = "the file at 8000h differs"
                elif c.get(2, 8) != d.drive:
                    bad = "DL %02Xh" % c.get(2, 8)
                elif c.mem[0x7C0B:0x7C3E] != d.get(d.boot_lba)[0x0B:0x3E]:
                    bad = "the BPB at 0:7C0Bh changed"
                elif b.events:
                    bad = "events %r" % b.events
            elif bexp in ("line", "short"):
                if bexp == "short" and why == "loaded":
                    # a chain cut short cannot be told from a whole one by the sector, which
                    # holds no size: the loader's own check of its length is the guard
                    # (record 0017, section 10.1); what was read must be the chain's
                    pass
                elif why != "int18" or b.text != "No RDCUBOOT.BIN" or b.events != ["key", "int18"]:
                    bad = "ended %s, shown %r, events %r" % (why, b.text, b.events)
            if bad:
                fails += 1
            if verbose or bad:
                print("%s boot sector: %s%s" % ("FAIL" if bad else "ok  ", label,
                                                ": " + bad if bad else ""))
        # the FAT reader
        checks += 1
        d, fs = make(bs)
        d.limit = fs.hidden + fs.total
        code, got, b = fat_run(harness, d, name)
        bad = None
        if fexp == "ok":
            if code != 0:
                bad = "ended %r" % (code,)
            elif got != data:
                bad = "read %d bytes, the file has %d%s" % (
                    len(got), len(data), "" if len(got) != len(data) else ", differing")
        elif code != fexp:
            bad = "ended %r, not %r" % (code, fexp)
        if b.events:
            bad = (bad + "; " if bad else "") + "events %r" % b.events
        if bad:
            fails += 1
        if verbose or bad:
            print("%s FAT reader:  %s%s" % ("FAIL" if bad else "ok  ", label,
                                            ": " + bad if bad else ""))
    print("boottest: %d checks, %d failed" % (checks, fails))
    return fails


# ---------------------------------------------------------------- the altered copies
ALTER = [
    ("rdcubs.asm", "        jb nofile ", "        jb run ", "B9 undone: an empty file runs"),
    ("rdcubs.asm", "        int 18h", "        int 19h", "B5: not the BIOS's next device"),
    ("rdcubs.asm", "        int 16h", "        nop\n        nop", "B5: no key waited for"),
    ("rdcubs.asm", "        loop .l", "        nop\n        nop", "the line not shown whole"),
    ("rdcubs.asm", "        shr ax, 4", "        shr ax, 3", "an odd FAT12 entry misread"),
    ("rdcubs.asm", ".even:  and ah, 0Fh", ".even:  and ah, 1Fh", "a FAT12 entry's top nibble"),
    ("rdcubs.asm", "'6'", "'7'", "FAT16 by the label not seen"),
    ("rdcubs.asm", "        mov di, 4 ", "        mov di, 1 ", "a failed read not tried again"),
    ("rdcubs.asm", "        add di, 32", "        add di, 64", "every other entry skipped"),
    ("rdcubfat.inc", "        jb .bad ", "        jb .done ", "B10 undone: a file cut short"),
    ("rdcubfat.inc", "        cmp eax, [lastclus]             ; past the volume: the bad cluster's mark too (B11)\n"
     "        jbe .x", "        cmp eax, [lastclus]\n        jmp .x",
     "B11 and B21 undone in fat_next: an entry past the volume taken"),
    ("rdcubfat.inc", "        cmp eax, [lastclus]\n        ja .past", "        nop\n        nop",
     "B21: a first cluster past the volume taken"),
    ("rdcubfat.inc", "        test eax, eax                   ; one that loops has none (B22)\n        jz .done",
     "        jmp .done", "B22 undone: no end mark asked for at the size"),
    ("rdcubfat.inc", "        mov eax, 0FFFFFFFFh\n        jmp .x", "        mov eax, 1\n        jmp .x",
     "a FAT sector not read taken as a damaged FAT"),
    ("rdcubfat.inc", "        je .err\n.bad:", "        nop\n        nop\n.bad:",
     "a FAT sector not read at the size taken as a damaged FAT"),
    ("rdcubfat.inc", "        jbe .bad                        ; no data area (B21)", "        nop\n        nop",
     "B21: a BPB with no data area"),
    ("rdcubfat.inc", "        test eax, eax                   ; fewer sectors than a cluster (B21)\n        jz .bad",
     "        nop\n        nop", "B21: a BPB of less than a cluster of data"),
    ("rdcubfat.inc", "        inc edx\n        cmp edx, 0FFF6h", "        add edx, 2\n        cmp edx, 0FFF6h",
     "B21: the last cluster one too many"),
    ("rdcubfat.inc", "        cmp edx, 0FFF6h                 ; 0FFF7h and above are marks, never a cluster\n"
     "        jbe .last", "        jmp .last", "B21: no cap at 0FFF6h"),
    ("rdcubfat.inc", "        jne .bad", "        nop\n        nop", "B12: 1024-byte sectors"),
    ("rdcubfat.inc", "        je .bad", "        nop\n        nop", "B12: no sectors a cluster"),
    ("rdcubfat.inc", ".ev:    and ax, 0FFFh", ".ev:    and ax, 1FFFh", "a FAT12 neighbour's nibble"),
    ("rdcubfat.inc", "        shr ax, 4", "        shr ax, 3", "an odd FAT12 entry misread"),
    ("rdcubfat.inc", "        push dx                         ; the count: the reset's drive number goes in DL\n"
     "        xor ah, ah\n        mov dl, [bootdrv]\n        int 13h\n        pop dx\n",
     "        xor ah, ah\n        mov dl, [bootdrv]\n        int 13h\n",
     "B14 undone: the count lost at a retry"),
    ("rdcubfat.inc", "        push ax\n        push dx                         ; the count: the reset's drive number goes in DL\n"
     "        xor ah, ah\n        mov dl, [bootdrv]\n        int 13h\n        pop dx\n        pop ax\n",
     "        push dx\n        xor ah, ah\n        mov dl, [bootdrv]\n        int 13h\n        pop dx\n",
     "the sector's number lost at a retry, the count kept"),
    ("rdcubfat.inc", "        cmp eax, 4085", "        cmp eax, 4086", "the FAT16 boundary"),
    ("rdcubfat.inc", "        cmp dx, 64", "        cmp dx, 200", "EDD reads above 127"),
    ("rdcubfat.inc", "        sub bx, dx ", "        nop\n        nop\n        nop ",
     "a CHS read across its track"),
    ("rdcubfat.inc", "        test byte [es:di+11], 18h", "        test byte [es:di+11], 00h",
     "a label or a directory taken as the file"),
    ("rdcubfat.inc", "        cmp edx, [clusbytes]", "        cmp edx, 0",
     "a part longer than 64 KB"),
]


def assemble(nasm, src, out, inc=None):
    cmd = [nasm, "-f", "bin", "-o", out]
    if inc:
        cmd += ["-I", inc.rstrip("/\\") + os.sep]
    cmd.append(src)
    work = os.path.dirname(os.path.abspath(out))
    p = altpar.run(cmd, cwd=work,
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode != 0:
        raise SystemExit("nasm failed for %s:\n%s" % (src, p.stdout.decode("ascii", "replace")))


def alter_one(item):
    """one copy, in a folder of its own (a worker process runs it); returns 1 when it is not as it must be"""
    i, alt, nasm, repo, work_root = item
    srcdir = os.path.join(repo, "src", "boot")
    harness = os.path.join(repo, "tests", "boot", "fattest.asm")
    rc = 0
    work = os.path.join(work_root, "a%02d" % i)
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work)
    for f in ("rdcubs.asm", "rdcubfat.inc"):
        shutil.copy(os.path.join(srcdir, f), work)
    what = "as they are"
    if alt:
        f, old, new, what = alt
        p = os.path.join(work, f)
        t = open(p, "rb").read().decode("ascii").replace("\r\n", "\n")
        if t.count(old) != 1:
            print("FAIL altered copy %d (%s): %r found %d times" % (i, what, old, t.count(old)))
            return 1
        open(p, "wb").write(t.replace(old, new).encode("ascii"))
    try:
        assemble(nasm, os.path.join(work, "rdcubs.asm"), os.path.join(work, "bs.bin"))
        assemble(nasm, harness, os.path.join(work, "fat.bin"), inc=work)
    except SystemExit as e:
        if alt is None:
            raise
        print("ok   altered copy %d (%s): does not assemble" % (i, what))
        return 0
    bs = open(os.path.join(work, "bs.bin"), "rb").read()
    fh = open(os.path.join(work, "fat.bin"), "rb").read()
    if alt is not None and len(bs) != 512:
        print("ok   altered copy %d (%s): the sector is %d bytes" % (i, what, len(bs)))
        return 0
    fails = run_all(bs, fh, verbose=False)
    if alt is None and fails:
        print("FAIL the copies as they are fail %d checks" % fails)
        rc = 1
    elif alt is not None:
        print("%s altered copy %d (%s): %d checks failed" % (
            "ok  " if fails else "FAIL", i, what, fails))
        if not fails:
            rc = 1
    shutil.rmtree(work)
    return rc


def run_alter(args):
    repo = os.path.abspath(args.repo)
    work = os.path.abspath(args.work)
    nasm = os.path.abspath(args.nasm) if os.path.isfile(args.nasm) else args.nasm
    items = [(i, alt, nasm, repo, work) for i, alt in enumerate([None] + ALTER)]
    # a copy is Python code (the 386 interpreter), so the copies run in worker processes; their
    # output and exit codes come back in the order of the copies
    rcs = altpar.run_ordered(alter_one, items, altpar.jobs_from(args), processes=True,
                             suite="boottest alter",
                             name=lambda item: f"{item[0]:03d} ({item[1][3]})" if item[1] else None)
    if rcs is None:
        return 130
    rc = 1 if any(rcs) else 0
    print("boottest alter: %d altered copies, %s" % (len(ALTER), "each failing" if rc == 0 else "FAILED"))
    return rc


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    r = sub.add_parser("run")
    r.add_argument("bs")
    r.add_argument("harness")
    a = sub.add_parser("alter")
    a.add_argument("--nasm", required=True)
    a.add_argument("--repo", required=True)
    a.add_argument("--work", required=True)
    altpar.add_arguments(a)
    args = ap.parse_args()
    if args.cmd == "run":
        bs = open(args.bs, "rb").read()
        if len(bs) != 512 or bs[510:] != b"\x55\xaa":
            print("FAIL %s is not a 512-byte sector ending 55AAh" % args.bs)
            return 1
        return 1 if run_all(bs, open(args.harness, "rb").read()) else 0
    if args.cmd == "alter":
        return run_alter(args)
    ap.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())
