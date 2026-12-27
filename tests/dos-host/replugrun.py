#!/usr/bin/env python3
"""replugrun.py - a USB disk the BIOS gave DOS, taken out, changed elsewhere and plugged
in again, in QEMU (design record 0015; design record 0013, D12 and D14; question 391).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside this file):
a qcow2 overlay over an installed DOS guest's disk image (only read), RDCUDOS.SYS and
RDCUCORE.BIN, HOLD.COM (holdfile.asm), I13STAT.COM (i13stat.asm) and DPBMARK.COM, assembled here with
--nasm, else the environment variable NASM, and QEMU headless with port E9h captured. The
machine has one USB controller (--hc) with a usb-storage stick (32 MB, FAT16, a serial
number) that the BIOS numbers 81h and DOS mounts as D:.

--order copy: at the prompt DIR D:, a COPY from D: and a COPY of 8 KB to D: put D:'s FAT
and directory into DOS's buffers (and the cache's); the stick is unplugged through QMP, its image released by
QEMU, saved (unplug.img), changed on the host, saved again (changed.img), and plugged in
again on the same port; then DIR, TYPE and COPY F64K.BIN to D:\\NEW.BIN, DIR.
--order hold: HOLD.COM has written 100 bytes of D:\\OPEN.TXT, in DOS's buffers, when the
stick goes; after the plug a key lets it write 5,000 more and close; then DIR.
--order late: COPY F64K.BIN D:\\LATE.BIN, the stick unplugged as the prompt comes back
(under SMARTDRV the blocks may still be in its write cache); then as copy.

--change none (the control); files (the host adds HOST.BIN, 64 KB, where the next free
clusters are, replaces OLD.TXT with another content and deletes GONE.TXT); deep (the host
adds a 64 KB file to the directory SUB, and nothing in the root, its clusters past those
of the first FAT sector, which FILL.BIN fills); format (a new volume of half the size in
the same place); other (another stick of the same model and serial number, 48 MB).
--event unplug (as above); hub (the stick behind a usb-hub on that port, the hub taken
out and both plugged in again; not on EHCI alone); suspend and standby (APMCALL.COM S or
B, apmcall.asm, the disk left in); handover (WINSIM.COM, winsim.asm: the broadcasts of
Windows' start and end in 386 enhanced mode, the disk left in). With the last three there
is no change; bootswap (the stick taken out while the driver waits for the disks at
loading, before they are matched, another with its serial number and other contents
plugged into its port, and the stick into port 2; the log's lines tell whether it was made
in time); mediaswap (xHCI: the stick is a removable medium in a reader; at loading, before
the match, the medium is taken out of it, the reader left in, and put into a second reader,
with another serial number, on port 2), and the image copied as changed.img is the one in use.
--layout one (the volume above), ext (that volume and an extended partition with two
logical drives, the second changed), two (two primary partitions, the second changed),
f32 (FreeDOS: one FAT32 volume of 500 MB with clusters of 1 KB, whose FAT is nearly
4,000 sectors) or f32over (600 MB): the changed
volume has the letter --letter (default D; two on MS-DOS 6.22 and ext use E or F), and in
place of --change files the host adds HOST.BIN at the volume's far end (three quarters of
its clusters), and nothing else.
--cache none, smartdrv (MS-DOS, its defaults, loaded by AUTOEXEC.BAT) or lbacache
(FreeDOS). --stat XX loads I13STAT.COM, which gives DOS status XX where the driver
answers AAh. --gone-cmds: while the stick is out, DIR D: and a COPY to D: are typed and
DOS's words kept (question 391). --use-gone: one DIR D: typed while it is out.
--mark: after the plug D:'s DPB is marked "not accessed" (DPBMARK.COM,
dpbmark.asm; with --order hold by HOLD.COM itself before it writes on).

After QEMU has closed the images, the final image is compared with changed.img sector by
sector: the sectors that differ, by place (MBR, boot sector, FAT 1, FAT 2, root, data),
the FAT entries of the host's that the guest put back to what they were at the unplug,
whether each of the host's files is still found and the same bytes, and clusters two files
share or files whose chains end early. Every path is an argument; nothing here names a
machine. Python 3 with pyfatfs.

    python replugrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--hc uhci|ohci|ehci|xhci] [--order copy|hold|late] [--change none|files|deep|format|other]
        [--cache none|smartdrv|lbacache] [--stat XX] [--gone-cmds] [--use-gone] [--mark]
        [--event unplug|hub|suspend|standby|handover|bootswap|mediaswap]
        [--layout one|ext|two|f32|f32over] [--letter X]
        [--qemu EXE] [--port N] [--nasm EXE]

result.json in the run's folder holds the screens, the driver's log lines of the disk, and
the comparison. The program's exit code says only whether the run was made.
"""

import argparse
import hashlib
import json
import os
import rdcukit
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hostrun as H  # noqa: E402
from hostrun import Qmp, MARK, config_sys, autoexec, make_disk, put_files, SYSTEMS  # noqa: E402
from hostrun import screen_text, make_vol, put_vol, gen_data, fresh_run_dir  # noqa: E402

CTL = {"uhci": "piix3-usb-uhci,id=hc0", "ohci": "pci-ohci,id=hc0", "ehci": "usb-ehci,id=hc0",
       "xhci": "qemu-xhci,id=hc0,p2=6,p3=4"}
PORT = "1"
CACHE = {"smartdrv": "C:\\DOS\\SMARTDRV.EXE", "lbacache": "C:\\FREEDOS\\BIN\\LBACACHE.COM"}
PROMPT = r"^C:\\[^>]*>_?$"
F64 = gen_data(65536, 12)
HOSTBIN = gen_data(65536, 77)
DEEPBIN = gen_data(65536, 78)
OLD1 = b"old text, as at boot\r\n"
OLD2 = b"NEW TEXT, WRITTEN ELSEWHERE\r\n"
FILL = gen_data(700 * 2048, 5)          # more than the first FAT sector's clusters


class Vol:
    """a FAT16 or FAT32 volume at sector start, read from a whole image's bytes"""

    def __init__(self, b, start=63):
        self.b = b
        self.start = start
        p = self.start * 512
        self.spc = b[p + 13]
        rsv, self.nfat, self.nroot = struct.unpack_from("<HBH", b, p + 14)
        self.fatsz = struct.unpack_from("<H", b, p + 22)[0]
        self.f32 = self.fatsz == 0
        if self.f32:
            self.fatsz = struct.unpack_from("<I", b, p + 36)[0]
        self.fat0 = self.start + rsv
        self.root = self.fat0 + self.nfat * self.fatsz
        self.data = self.root + (self.nroot * 32 + 511) // 512
        tot = struct.unpack_from("<H", b, p + 19)[0] or struct.unpack_from("<I", b, p + 32)[0]
        self.nclus = (tot - (self.data - self.start)) // self.spc
        self.end = self.start + tot

    def place(self, lba):
        for lim, n in ((1, "mbr"), (self.start, "gap"), (self.fat0, "boot"), (self.fat0 + self.fatsz, "fat1"),
                       (self.root, "fat2"), (self.data, "root"), (self.end, "data")):
            if lba < lim:
                return n
        return "after"

    def fat(self, n=0):
        o = (self.fat0 + n * self.fatsz) * 512
        if self.f32:
            return struct.unpack_from("<%dI" % min(self.nclus + 2, self.fatsz * 128), self.b, o)
        return struct.unpack_from("<%dH" % min(self.nclus + 2, self.fatsz * 256), self.b, o)

    def clus(self, c):
        o = (self.data + (c - 2) * self.spc) * 512
        return self.b[o:o + self.spc * 512]

    def chain(self, f, c):
        out = []
        while 2 <= c < len(f) and len(out) <= len(f):
            out.append(c)
            c = f[c]
        return out, c >= (0x0FFFFFF8 if self.f32 else 0xFFF8)

    def files(self):
        """path: (chain, it ended, size, first cluster, a directory)"""
        f = self.fat()
        out = {}

        def walk(raw, pre, depth):
            for i in range(0, len(raw), 32):
                e = raw[i:i + 32]
                if e[0] == 0:
                    break
                if e[0] == 0xE5 or e[11] & 0x08:
                    continue
                n = e[:8].decode("cp437").strip()
                x = e[8:11].decode("cp437").strip()
                if n in (".", ".."):
                    continue
                c, sz = struct.unpack_from("<HI", e, 26)
                if self.f32:
                    c |= struct.unpack_from("<H", e, 20)[0] << 16
                ch, ok = self.chain(f, c) if c else ([], True)
                out[pre + n + ("." + x if x else "")] = (ch, ok, sz, c, bool(e[11] & 0x10))
                if e[11] & 0x10 and depth < 4:
                    walk(b"".join(self.clus(k) for k in ch), pre + n + "\\", depth + 1)
        if self.f32:
            self.rootch = self.chain(f, struct.unpack_from("<I", self.b, self.start * 512 + 44)[0])[0]
            walk(b"".join(self.clus(k) for k in self.rootch), "", 0)
        else:
            self.rootch = []
            walk(self.b[self.root * 512:self.data * 512], "", 0)
        return out

    def content(self, path):
        e = self.files().get(path)
        if e is None:
            return None
        return b"".join(self.clus(k) for k in e[0])[:e[2]]

    def check(self):
        fs = self.files()
        own, bad = {k: "the root" for k in self.rootch}, []
        for p, (ch, ok, sz, c, d) in fs.items():
            need = (sz + self.spc * 512 - 1) // (self.spc * 512)
            if not d and (len(ch) != need or (sz and not ok)):
                bad.append("%s: %d clusters for %d bytes%s" % (p, len(ch), sz, "" if ok else ", the chain does not end"))
            for k in ch:
                if k in own:
                    bad.append("%s and %s share cluster %d" % (own[k], p, k))
                    break
                own[k] = p
        f = self.fat()
        lost = [k for k in range(2, len(f)) if f[k] and f[k] != 0xFFF7 and k not in own]
        if lost:
            bad.append("%d clusters in no file" % len(lost))
        if self.fat(0) != self.fat(1):
            bad.append("the two FATs differ")
        return bad


LAYOUTS = {"one": (32, [(4, 63, None)]),
           "ext": (48, [(4, 63, 20000), ("L", 21231, 20097), ("L", 42399, 40257)]),
           "two": (48, [(4, 63, 20000), (4, 21000, 60000)]),
           "f32": (500, [(0x0C, 63, None)]), "f32over": (600, [(0x0C, 63, None)])}


def mkvol(b, start, count, f32):
    """a FAT volume made in the image's bytes: FAT16 with clusters of 1 KB (and more than
    4,084 of them), or FAT32 with clusters of 1 KB"""
    spc, rsv = 2, 32 if f32 else 1
    per = 128 if f32 else 256
    fsz = (count // spc + 2 + per - 1) // per
    if f32:
        bs = struct.pack("<3s8sHBHBHHBHHHII", b"\xEB\x58\x90", b"MSDOS5.0", 512, spc, rsv, 2, 0, 0, 0xF8, 0, 63, 255,
                         start, count)
        bs += struct.pack("<IHHIHH12sBBBI11s8s", fsz, 0, 0, 2, 1, 6, bytes(12), 0x81, 0, 0x29, 0x12345678,
                          b"RDCUSTICK  ", b"FAT32   ")
    else:
        bs = struct.pack("<3s8sHBHBHHBHHHII", b"\xEB\x3C\x90", b"MSDOS5.0", 512, spc, rsv, 2, 512,
                         count if count < 65536 else 0, 0xF8, fsz, 63, 255, start, 0 if count < 65536 else count)
        bs += struct.pack("<BBBI11s8s", 0x81, 0, 0x29, 0x12345678, b"RDCUSTICK  ", b"FAT16   ")
    bs += bytes(510 - len(bs)) + b"\x55\xAA"
    o = start * 512
    b[o:o + 512] = bs
    if f32:
        nc = (count - rsv - 2 * fsz) // spc
        info = b"RRaA" + bytes(480) + b"rrAa" + struct.pack("<II", nc - 1, 3) + bytes(14) + b"\x55\xAA"
        b[o + 512:o + 1024] = info
        b[o + 6 * 512:o + 7 * 512] = bs
    for i in range(2):
        f = o + (rsv + i * fsz) * 512
        e = struct.pack("<III", 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF) if f32 else b"\xF8\xFF\xFF\xFF"
        b[f:f + len(e)] = e


def make_layout(path, name):
    """an image of LAYOUTS: the partition table, the logical drives' tables 63 sectors
    before each, every volume made. The changed volume's start is the last one's"""
    mb, parts = LAYOUTS[name]
    b = bytearray(mb * 1024 * 1024)
    total = len(b) // 512
    logical = [(st, n) for t, st, n in parts if t == "L"]
    k = 0

    def chs(lba):                       # the geometry SeaBIOS gives a disk of this size: MS-DOS finds
        c = min(lba // (16 * 63), 1023)     # the logical drives by it
        return bytes([lba // 63 % 16, lba % 63 + 1 | (c >> 2 & 0xC0), c & 0xFF])

    def ent(tab, i, t, st, n, at):      # st as the table has it, at its place on the disk
        struct.pack_into("<B3sB3sII", b, tab * 512 + 446 + i * 16, 0, chs(at), t, chs(at + n - 1), st, n)
        b[tab * 512 + 510:tab * 512 + 512] = b"\x55\xAA"
    for t, st, n in parts:
        n = n or total - st
        if t != "L":
            ent(0, k, t, st, n, st)
            k += 1
        mkvol(b, st, n, t == 0x0C)
    if logical:
        base = logical[0][0] - 63
        ent(0, k, 0x05, base, logical[-1][0] + logical[-1][1] - base, base)
        for i, (st, n) in enumerate(logical):
            ent(st - 63, 0, 4, 63, n, st)
            if i + 1 < len(logical):
                nst, nn = logical[i + 1]
                ent(st - 63, 1, 0x05, nst - 63 - base, nn + 63, nst - 63)
    with open(path, "wb") as f:
        f.write(b)
    return parts[-1][1]


def add_far(path, start, name, data):
    """a file put into the volume's root, its clusters from three quarters of the volume on"""
    with open(path, "rb") as f:
        b = bytearray(f.read())
    v = Vol(bytes(b), start)
    first = v.nclus * 3 // 4 + (0 if name == "HOST.BIN" else 1000)
    n = (len(data) + v.spc * 512 - 1) // (v.spc * 512)
    w, eoc, fmt = (4, 0x0FFFFFFF, "<I") if v.f32 else (2, 0xFFFF, "<H")
    for i in range(n):
        for c in range(v.nfat):
            struct.pack_into(fmt, b, (v.fat0 + c * v.fatsz) * 512 + (first + i) * w, first + i + 1 if i + 1 < n else eoc)
    o = (v.data + (first - 2) * v.spc) * 512
    b[o:o + len(data)] = data
    d = v.data * 512 if v.f32 else v.root * 512
    while b[d]:
        d += 32
    stem, _, ext = name.partition(".")
    b[d:d + 32] = struct.pack("<8s3sB8sHHHHI", stem.ljust(8).encode(), ext.ljust(3).encode(), 0x20, bytes(8),
                              first >> 16, 0, 0x21, first & 0xFFFF, len(data))
    if v.f32:
        i = start * 512 + 512 + 488
        struct.pack_into("<I", b, i, struct.unpack_from("<I", b, i)[0] - n)
    with open(path, "wb") as f:
        f.write(b)


class Run:
    def __init__(self, a):
        self.a = a
        self.dir = fresh_run_dir(a.run, [a.base, a.driver])
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.img = os.path.join(self.dir, "stick.img")
        self.res = {k: getattr(a, k) for k in ("system", "hc", "order", "change", "cache", "stat", "mark", "layout", "letter", "event")}
        self.res.update(events=[], failures=[], screens={}, critical=[], serious=[])
        self.proc = self.q = None
        self.t0 = time.time()
        self.n = 0
        self.held = False
        self.port = PORT + ".1" if a.event == "hub" else PORT

    def event(self, what):
        e = {"host_s": round(time.time() - self.t0, 2), "what": what}
        self.res["events"].append(e)
        print("replugrun: %7.2f s: %s" % (e["host_s"], what.encode("ascii", "replace").decode("ascii")))
        sys.stdout.flush()

    def fail(self, what):
        self.res["failures"].append(what)
        self.event("FAILED: " + what)

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def rows(self):
        return screen_text(self.q, os.path.join(self.dir, "s.vga"))

    def keep(self, label):
        self.n += 1
        r = [x for x in self.rows() if x.strip()]
        self.res["screens"]["%02d-%s" % (self.n, label)] = r
        return r

    def cmd(self, text, label, timeout=90, wait=PROMPT):
        """text typed after CLS; each critical error answered F and kept"""
        H.type_text(self.q, "cls\n")
        time.sleep(1)
        self.event("typed: " + text)
        H.type_text(self.q, text + "\n")
        return self.until(label, timeout, wait)

    def until(self, label, timeout, wait):
        t, crit = time.time(), 0
        while time.time() - t < timeout:
            r = [x for x in self.rows() if x.strip()]
            last = r[-1].rstrip(" _") if r else ""
            if re.search(r"(abort, retry.*fail|\(f\)ail)\?$", last.lower()):
                crit += 1
                self.res["critical"].append([label, r[-2:]])
                self.event("critical error: " + " / ".join(r[-2:]))
                self.q.keys("f")
                time.sleep(1.5)
                if crit > 40:
                    break
                continue
            if any("serious disk error" in x.lower() for x in r):
                self.res["serious"].append([label, r[-8:]])
                self.event("SMARTDRV: a serious disk error")
                if label.startswith("gone"):
                    self.keep(label)
                    self.held = True    # nothing more is typed until the disk is back
                    return False
                self.q.keys("r")
                time.sleep(5)
                if len(self.res["serious"]) > 4:
                    raise RuntimeError("SMARTDRV's retries do not end")
                continue
            if time.time() - t > 2 and re.search(wait, last):
                self.keep(label)
                return True
            if self.proc.poll() is not None:
                break
            time.sleep(0.4)
        self.keep(label)
        self.fail("no end of %s within %d s" % (label, timeout))
        return False

    def files(self):
        a = self.a
        ax = autoexec(a.system)
        extra = []
        if a.cache != "none":
            extra.append(CACHE[a.cache])
        if a.stat:
            extra.append("C:\\RDCU\\I13STAT " + a.stat)
        if extra:
            ax = ax.replace("ECHO boot>>", "\r\n".join(extra) + "\r\nECHO boot>>")
        nasm = a.nasm or rdcukit.nasm() or "nasm"
        files = {"/RDCU/F64K.BIN": F64, "/RDCU/F8K.BIN": F64[:8192],
                 "/" + SYSTEMS[a.system]["config"]: config_sys(a.system, "raw").encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: ax.encode("ascii")}
        for src, com in (("holdfile.asm", "HOLD.COM"), ("i13stat.asm", "I13STAT.COM"),
                         ("dpbmark.asm", "DPBMARK.COM"), ("apmcall.asm", "APMCALL.COM"),
                         ("winsim.asm", "WINSIM.COM")):
            out = os.path.join(self.dir, com)
            subprocess.check_call([nasm, "-f", "bin", "-I", HERE + os.sep, "-o", out, os.path.join(HERE, src)])
            files["/RDCU/" + com] = open(out, "rb").read()
        for n in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
            files["/RDCU/" + n] = open(os.path.join(a.driver, n), "rb").read()
            self.res[n] = hashlib.sha256(files["/RDCU/" + n]).hexdigest()
        return files

    def in_sub(self, name, data):
        fs = H.PyFatFS(self.img, offset=63 * 512)
        try:
            if not fs.exists("/SUB"):
                fs.makedir("/SUB")
            if name:
                with fs.openbin("/SUB/" + name, "w") as f:
                    f.write(data)
        finally:
            fs.close()

    def first_volume(self):
        self.vstart = 63
        if self.a.layout != "one":
            self.vstart = make_layout(self.img, self.a.layout)
            add_far(self.img, self.vstart, "OLD.TXT", OLD1)
            return
        make_vol(self.img, 32, False, {"OLD.TXT": OLD1, "GONE.TXT": b"to be deleted elsewhere\r\n"}, "RDCUSTICK")
        self.in_sub(None, None)
        if self.a.change == "deep":
            put_vol(self.img, {"FILL.BIN": FILL})

    def change(self):
        c = self.a.change
        if self.a.layout != "one":
            if c == "files":
                add_far(self.img, self.vstart, "HOST.BIN", HOSTBIN)
            return
        kw = {"HOST.BIN": HOSTBIN, "OLD.TXT": OLD2}
        tmp = os.path.join(self.dir, "new.img")
        if c == "files":
            put_vol(self.img, kw, remove=("GONE.TXT",))
        elif c == "deep":
            self.in_sub("DEEP.BIN", DEEPBIN)
        elif c == "format":             # a smaller volume in the same place, the disk's size kept
            make_vol(tmp, 16, False, kw, "RDCUNEW")
            with open(tmp, "r+b") as f:
                f.truncate(32 * 1024 * 1024)
            os.replace(tmp, self.img)
        elif c == "other":
            make_vol(tmp, 48, False, kw, "RDCUOTHER")
            os.replace(tmp, self.img)

    def unplug(self):
        n = self.log().count("the disk is gone")
        self.event("unplugged")
        if self.a.event in ("suspend", "standby", "handover"):
            shutil.copyfile(self.img, os.path.join(self.dir, "unplug.img"))
            self.cmd({"suspend": "C:/RDCU/APMCALL S", "standby": "C:/RDCU/APMCALL B",
                      "handover": "C:/RDCU/WINSIM"}[self.a.event].replace("/", chr(92)), "event", 60)
            return
        self.q.cmd("device_del", id="stk")
        if self.a.event == "hub":
            self.q.cmd("device_del", id="hub")
        t = time.time()
        while time.time() - t < 30 and self.log().count("the disk is gone") == n:
            time.sleep(0.2)
        for _ in range(40):
            try:
                self.q.cmd("blockdev-del", **{"node-name": "st"})
                break
            except RuntimeError:
                time.sleep(0.25)
        shutil.copyfile(self.img, os.path.join(self.dir, "unplug.img"))

    def replug(self):
        if self.a.event in ("suspend", "standby", "handover"):
            t = time.time()
            while time.time() - t < 20 and self.log().count("a disk, QEMU") < 2:
                time.sleep(0.2)
            time.sleep(4)
            shutil.copyfile(self.img, os.path.join(self.dir, "changed.img"))
            self.res["served_again"] = self.log().count("BIOS disk 81h is slot") > 1
            return
        self.change()
        shutil.copyfile(self.img, os.path.join(self.dir, "changed.img"))
        self.q.cmd("blockdev-add", driver="raw",
                   **{"node-name": "st", "file": {"driver": "file", "filename": self.img}})
        n = self.log().count("its INT 13h calls are served here")
        if self.a.event == "hub":
            self.q.cmd("device_add", driver="usb-hub", id="hub", bus="hc0.0", port=PORT)
        self.q.cmd("device_add", driver="usb-storage", id="stk", drive="st", bus="hc0.0", port=self.port,
                   serial="RDCUSTK1")
        self.event("plugged in again")
        t = time.time()
        while time.time() - t < 12 and self.log().count("its INT 13h calls are served here") == n:
            time.sleep(0.2)
        self.res["served_again"] = self.log().count("its INT 13h calls are served here") > n
        time.sleep(4)

    def start(self):
        a = self.a
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32", "-vga", "std", "-display", "none",
               "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0", "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port, "-device", CTL[a.hc],
               "-blockdev", "driver=raw,node-name=st,file.driver=file,file.filename=%s" % self.img,
               "-device", "usb-storage,id=stk,drive=st,bus=hc0.0,port=%s,serial=RDCUSTK1,bootindex=9%s" % (
                   self.port, ",removable=on" if a.event == "mediaswap" else "")]
        if a.event == "hub":
            i = cmd.index("-blockdev")
            cmd[i:i] = ["-device", "usb-hub,id=hub,bus=hc0.0,port=%s" % PORT]
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        for n in range(6):              # a loaded host: the greeting can take longer than the socket waits
            try:
                self.q = Qmp(a.port, 60)
                break
            except OSError:
                if n == 5 or self.proc.poll() is not None:
                    raise
        self.q.s.settimeout(120)

    def own_letters(self):
        """the letters the driver gave the disk that came back changed"""
        return re.findall(r"disk\d+ part \d+ -> ([A-Z]):", self.log())

    def bootswap(self):
        other = os.path.join(self.dir, "other.img")
        make_vol(other, 32, False, {"OTHER.TXT": b"another stick"}, "RDCUOTHER")
        t = time.time()
        while time.time() - t < 240 and not re.search(r"blk: slot 0: a disk", self.log()):
            time.sleep(0.02)
        self.q.cmd("device_del", id="stk")
        for _ in range(200):
            try:
                self.q.cmd("blockdev-del", **{"node-name": "st"})
                break
            except RuntimeError:
                time.sleep(0.02)
        for node, img in (("ot", other), ("st", self.img)):
            self.q.cmd("blockdev-add", driver="raw", **{"node-name": node, "file": {"driver": "file", "filename": img}})
        self.q.cmd("device_add", driver="usb-storage", id="ots", drive="ot", bus="hc0.0", port="1", serial="RDCUSTK1")
        t = time.time()
        while time.time() - t < 20 and self.log().count("a disk, QEMU") < 2:
            time.sleep(0.02)
        self.q.cmd("device_add", driver="usb-storage", id="stk", drive="st", bus="hc0.0", port="2", serial="RDCUSTK1")
        self.event("swapped at the boot wait")
        for n in ("unplug.img", "changed.img"):
            shutil.copyfile(self.img, os.path.join(self.dir, n))

    def mediaswap(self):
        t = time.time()
        while time.time() - t < 240 and not re.search(r"blk: slot 0: a disk", self.log()):
            time.sleep(0.02)
        dev = [x["qdev"] for x in self.q.cmd("query-block") if x.get("inserted", {}).get("node-name") == "st"][0]
        self.q.cmd("blockdev-open-tray", id=dev, force=True)
        self.q.cmd("blockdev-remove-medium", id=dev)
        self.q.cmd("device_add", driver="usb-storage", id="rdb", drive="st", bus="hc0.0", port="2", serial="RDCURDRB",
                   removable=True)
        self.event("the medium in the second reader")
        for n in ("unplug.img", "changed.img"):
            shutil.copyfile(self.img, os.path.join(self.dir, n))

    def body(self):
        a = self.a
        L = a.letter
        if a.event == "bootswap":
            self.bootswap()
        if a.event == "mediaswap":
            self.mediaswap()
        t = time.time()
        while time.time() - t < 240 and not any(MARK in r for r in self.rows()):
            time.sleep(1)
        time.sleep(4)
        self.keep("boot")
        if a.event in ("bootswap", "mediaswap"):
            self.res["served_again"] = "BIOS disk 81h is slot" in self.log()
            self.res["swap_seen"] = "seen since the driver's start" in self.log()
            self.cmd("DIR D:", "dir1", 120)
            self.cmd("COPY C:/RDCU/F64K.BIN D:/NEW.BIN".replace("/", chr(92)), "copy1", 180)
            for x in self.own_letters():
                self.cmd("DIR %s:" % x, "own-" + x, 120)
            return
        if "BIOS disk 81h is slot" not in self.log():
            self.fail("81h not served")
            return
        self.cmd("DIR %s:" % L, "dir0")
        self.cmd("COPY %s:\\OLD.TXT C:\\RDCU\\O.TXT" % L, "read0")
        self.cmd("COPY C:\\RDCU\\F8K.BIN %s:\\WARM.BIN" % L, "warm0")
        if a.order == "hold":
            self.cmd("C:\\RDCU\\HOLD %s:\\OPEN.TXT" % L, "hold0", 60, "^HOLD$")
            time.sleep(1)
        elif a.order == "late":
            self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\LATE.BIN" % L, "late0", 120)
        elif a.cache == "smartdrv":
            time.sleep(8)               # its write cache empty
        self.unplug()
        if a.gone_cmds:
            self.cmd("DIR %s:" % L, "gone-dir", 120)
            self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\G.BIN" % L, "gone-copy", 180)
            if not self.held:
                self.cmd("DIR C:\\RDCU", "gone-c", 60)
        elif a.use_gone:
            self.cmd("DIR %s:" % L, "gone-dir", 120)
        elif a.order == "late":
            time.sleep(10)              # SMARTDRV's write-behind comes due
            self.keep("gone")
        self.replug()
        if self.held:
            self.until("retry", 60, PROMPT)
        if a.order == "hold":
            self.q.keys("m" if a.mark else "spc")
            self.until("hold1", 120, PROMPT)
        elif a.mark:
            self.cmd("C:\\RDCU\\DPBMARK", "mark")
        self.cmd("DIR %s:" % L, "dir1", 120)
        self.cmd("DIR %s:\\SUB" % L, "sub1", 120)
        self.cmd("TYPE %s:\\OLD.TXT" % L, "type1", 120)
        self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\NEW.BIN" % L, "copy1", 180)
        self.cmd("DIR %s:" % L, "dir2", 120)
        if not self.res["served_again"]:
            for x in self.own_letters():
                self.cmd("DIR %s:" % x, "own-" + x, 120)     # the letter of its own it got instead
        if a.cache == "smartdrv":
            self.cmd("C:\\DOS\\SMARTDRV /C", "smartdrv-c", 120)
        time.sleep(8 if a.cache != "none" else 3)
        self.keep("end")

    def stop(self):
        if self.q:
            try:
                self.q.cmd("quit")
            except Exception:
                pass
            self.q.close()
        if self.proc:
            try:
                self.proc.wait(timeout=20)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=15)

    def judge(self):
        p = os.path.join(self.dir, "changed.img")
        if not os.path.exists(p):
            return
        with open(os.path.join(self.dir, "unplug.img"), "rb") as f:
            old = f.read()
        with open(p, "rb") as f:
            cb = f.read()
        with open(self.img, "rb") as f:
            fb = f.read()
        vo, vc, vf = [Vol(x, self.vstart) for x in (old, cb, fb)]
        places, stale, same = {}, {}, 0
        for i in range(len(cb) // 512):
            if i % 2048 == 0 and cb[i * 512:(i + 2048) * 512] == fb[i * 512:(i + 2048) * 512]:
                same = i + 2048         # a megabyte the same
            s = fb[i * 512:i * 512 + 512]
            if i < same or cb[i * 512:i * 512 + 512] == s:
                continue
            places[vc.place(i)] = places.get(vc.place(i), 0) + 1
            if s == old[i * 512:i * 512 + 512]:
                stale[vc.place(i)] = stale.get(vc.place(i), 0) + 1
        fo, fc, ff = vo.fat(), vc.fat(), vf.fat()
        n = min(len(fo), len(fc), len(ff))
        back = [k for k in range(n) if fc[k] != fo[k] and ff[k] == fo[k]]
        over = [k for k in range(n) if fc[k] != fo[k] and ff[k] != fc[k]]
        hc, hf = vc.files(), vf.files()
        r = {"sectors_differ": places, "sectors_as_at_unplug": stale, "host_fat_entries_put_back": len(back),
             "host_fat_entries_changed": len(over), "host_files": {}, "check_changed": vc.check(), "check_final": vf.check(),
             "final_files": {k: v[2] for k, v in hf.items()}}
        for path in hc:
            if not hc[path][4]:
                c = vf.content(path)
                r["host_files"][path] = "gone" if c is None else "same" if c == vc.content(path) else "differs"
        for path in ("NEW.BIN", "LATE.BIN"):
            if path in hf:
                r["guest_" + path] = "same" if vf.content(path) == F64 else "differs"
        # the clusters of the host's files that no longer hold their data, whatever the directory says
        r["host_clusters_overwritten"] = sum(
            1 for e in hc.values() if not e[4] for k in e[0]
            if vc.clus(k) != fb[(vc.data + (k - 2) * vc.spc) * 512:(vc.data + (k - 1) * vc.spc) * 512])
        self.res["compare"] = r

    def go(self):
        make_disk(self.a.base, self.disk, self.a.qemu)
        put_files(self.disk, self.files())
        self.first_volume()
        try:
            self.start()
            self.body()
        except Exception as e:
            self.fail("exception: %r" % e)
        finally:
            self.stop()
            self.res["log"] = [x.rstrip() for x in self.log().split("\n")
                               if re.search(r"dos: blk: .*(slot|BIOS disk|disk\d|changed|refus)", x)][-40:]
            try:
                self.judge()
            finally:
                with open(os.path.join(self.dir, "result.json"), "w") as f:
                    json.dump(self.res, f, indent=1)
                for n in ("disk.qcow2", "stick.img", "unplug.img", "changed.img", "s.vga"):
                    if not self.a.keep_disks and os.path.exists(os.path.join(self.dir, n)):
                        os.remove(os.path.join(self.dir, n))
        c = self.res.get("compare", {})
        print(json.dumps({k: c.get(k) for k in ("sectors_differ", "sectors_as_at_unplug", "host_fat_entries_put_back",
                                                "host_files", "check_final", "host_clusters_overwritten",
                                                "guest_NEW.BIN")}))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--hc", default="uhci", choices=sorted(CTL))
    ap.add_argument("--order", default="copy", choices=["copy", "hold", "late"])
    ap.add_argument("--change", default="files", choices=["none", "files", "deep", "format", "other"])
    ap.add_argument("--cache", default="none", choices=["none", "smartdrv", "lbacache"])
    ap.add_argument("--event", default="unplug", choices=["unplug", "hub", "suspend", "standby", "handover", "bootswap", "mediaswap"])
    ap.add_argument("--layout", default="one", choices=sorted(LAYOUTS))
    ap.add_argument("--letter", default="D")
    ap.add_argument("--stat", default="")
    ap.add_argument("--mark", action="store_true")
    ap.add_argument("--gone-cmds", action="store_true")
    ap.add_argument("--use-gone", action="store_true")
    ap.add_argument("--keep-disks", action="store_true")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4861)
    ap.add_argument("--nasm", default="")
    a = ap.parse_args()
    r = Run(a)
    r.go()
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
