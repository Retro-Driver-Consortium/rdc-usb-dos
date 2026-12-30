#!/usr/bin/env python3
"""doxrun.py - RDCUDOX.SYS (design record 0053, section 12) in QEMU: a whole run, and a start of the
PC from the disk as it was after each of that run's writes.

Test code. The base is an installed DOS (hostrun.py's systems msdos622 and fd14). The rig puts an
old set of files, a staged new one, a request in CONFIG.SYS and the program with its plan on an
overlay. The plan is written here a second time, apart from rdcudoxp.c. RDCUDOS.SYS is a stub that
says "old" or "new" to port E9h, and so does a program of AUTOEXEC.BAT.

The first run's writes are kept in order by QEMU's blklogwrites. The disk is then built again from
its start with the first N of them, for every N where a file, a name or a size differs from N - 1,
and started: DOS must reach its prompt with the whole new version, or with the whole old one: a run
that was cut off while it swapped is taken back by the next. A write of several sectors is cut between them too.

    python doxrun.py --base DISK.IMG --system msdos622|fd14 --program RDCUDOX.SYS --nasm NASM
        --run DIR --port N [--qemu EXE] [--case update|remove]
        [--mem raw|vcpi|high] [--usb] [--cuts all|none|N,M...] [--loader RDCUBOOT.BIN --bs RDCUBS.BIN --core-file RDCUCORE.BIN [--hc HC]] [--menu] [--pad N] [--fail write|read]
"""
import argparse
import collections
import json
import os
import struct
import subprocess
import sys
import time
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun  # noqa: E402

NONE = 0xFFFFFFFF
PUT, DEL, GROUP = 1, 2, 3
SAME = 1
# numbers of rdcudox.c's fp_names, read from the source's order below
KIND = {"FK_DIR": "C:\\RDCUSB\\", "FK_MAN": "C:\\RDCUSB\\MANUALS\\", "FK_WIN": "C:\\WINT\\",
        "FK_SYS": "C:\\WINT\\SYSTEM\\", "FK_ROOT": "C:\\"}
HERE = os.path.dirname(os.path.abspath(__file__))


def crc(b):
    return zlib.crc32(b) & 0xFFFFFFFF


def names(src):
    import re
    text = open(src, encoding="ascii").read()
    text = text[text.index("fp_names[] = {"):text.index("fp_nnames = ")]
    return re.findall(r'\{ "([^"]+)", (FK_\w+) \}', text)


def derive(path, ext):
    head, name = path.rsplit("\\", 1)
    b, e = name.split(".")
    if name == "AUTOEXEC.RDU":
        b = "AUTOEXER"
    return "%s\\%s.%s" % (head, b + e[0] if len(b) < 8 else b, ext)


def body(seed, n):
    out = bytearray()
    i = 0
    while len(out) < n:
        out += b"%s %06d\r\n" % (seed.encode(), i)
        i += 1
    return bytes(out[:n])


class Image:
    """the first partition's FAT16 or FAT32 of a raw image, with sectors laid over it"""

    def __init__(self, path):
        self.f = open(path, "rb")
        self.over = {}
        self.part = struct.unpack("<I", self.sector(0)[454:458])[0]
        b = self.sector(self.part)
        self.spc, rsv, fats = b[13], *struct.unpack("<HB", b[14:17])
        nroot = struct.unpack("<H", b[17:19])[0]
        size16 = struct.unpack("<H", b[22:24])[0]
        self.fat32 = not size16
        size = size16 or struct.unpack("<I", b[36:40])[0]
        self.fat = self.part + rsv
        self.root = self.fat + fats * size
        self.nroot = (nroot * 32 + 511) // 512
        self.data = self.root + self.nroot
        self.rootc = struct.unpack("<I", b[44:48])[0]

    def sector(self, n):
        if n in self.over:
            return self.over[n]
        self.f.seek(n * 512)
        return self.f.read(512)

    def chain(self, c):
        while 2 <= c < 0xFFFFFF0:
            yield c
            if self.fat32:
                c = struct.unpack("<I", self.sector(self.fat + c // 128)[c % 128 * 4:][:4])[0] & 0xFFFFFFF
            else:
                c = struct.unpack("<H", self.sector(self.fat + c // 256)[c % 256 * 2:][:2])[0]
                if c >= 0xFFF0:
                    c |= 0xFFF0000

    def sectors(self, c, size):
        out = []
        for k in self.chain(c):
            out += [self.data + (k - 2) * self.spc + i for i in range(self.spc)]
            if len(out) * 512 >= size:
                break
        return out[:(size + 511) // 512]

    def folder(self, c):
        if c == 0 and not self.fat32:
            d = b"".join(self.sector(self.root + i) for i in range(self.nroot))
        else:
            d = b"".join(self.sector(s) for s in self.sectors(c or self.rootc, 1 << 22))
        out = {}
        for k in range(0, len(d), 32):
            e = d[k:k + 32]
            if not e[0]:
                break
            if e[0] == 0xE5 or e[11] & 8:
                continue
            nm = e[:8].decode("latin-1").rstrip()
            if e[8:11].strip():
                nm += "." + e[8:11].decode("latin-1").rstrip()
            hi = struct.unpack("<H", e[20:22])[0] if self.fat32 else 0
            lo, size = struct.unpack("<HI", e[26:32])
            out[nm] = (hi << 16 | lo, size)
        return out

    def root_entry(self, name):
        """the sector and the place in it of a file's entry in the root folder"""
        b, e = name.split(".")
        key = (b.ljust(8) + e.ljust(3)).encode()
        secs = self.sectors(self.rootc, 1 << 22) if self.fat32 else range(self.root, self.root + self.nroot)
        for s in secs:
            d = self.sector(s)
            for k in range(0, 512, 32):
                if d[k:k + 11] == key and not d[k + 11] & 8:
                    return s, k
        return None

    def find(self, path):
        c = 0
        parts = path[3:].split("\\")
        for p in parts[:-1]:
            d = self.folder(c)
            if p not in d:
                return None
            c = d[p][0]
        return self.folder(c).get(parts[-1])

    def read(self, path):
        e = self.find(path)
        if e is None:
            return None
        b = b"".join(self.sector(s) for s in self.sectors(*e))
        return b[:e[1]] if len(b) >= e[1] else b + b"?short"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    for n in ("base", "system", "program", "nasm", "run"):
        ap.add_argument("--" + n, required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--case", default="update", choices=("update", "remove"))
    ap.add_argument("--mem", default="raw", choices=("raw", "vcpi", "high"))
    ap.add_argument("--usb", action="store_true")
    ap.add_argument("--cuts", default="all")
    ap.add_argument("--loader", help="RDCUBOOT.BIN: the disk is a USB disk that this loader serves, from a floppy")
    ap.add_argument("--bs", help="RDCUBS.BIN, for --loader")
    ap.add_argument("--core-file", help="RDCUCORE.BIN, for --loader")
    ap.add_argument("--hc", default="uhci", choices=("uhci", "ohci", "ehci", "xhci"), help="for --loader")
    ap.add_argument("--menu", action="store_true", help="a menu, a line of the driver's in each choice (MS-DOS)")
    ap.add_argument("--pad", type=int, default=0, help="CONFIG.SYS at least this long")
    ap.add_argument("--damage", help="the program's file: N the byte there wrong, N- all from there on zero")
    ap.add_argument("--fail", choices=("write", "read"))
    ap.add_argument("--source", default=os.path.join(HERE, "..", "..", "src", "installer", "rdcudox.c"))
    a = ap.parse_args()
    a.run = hostrun.fresh_run_dir(a.run, [a.base, a.program])
    j = lambda n: os.path.join(a.run, n).replace("\\", "/")  # noqa: E731
    sysd = hostrun.SYSTEMS[a.system]
    fdos = a.system == "fd14"
    cfgname = "C:\\" + sysd["config"]
    autname = "C:\\" + sysd["autoexec"]

    def stub(say, com):
        subprocess.check_call([a.nasm, "-f", "bin", "-dSAY='%s'" % say, "-o", j("s.bin"),
                               os.path.join(HERE, "doxstub.asm")] + (["-dCOM"] if com else []))
        return open(j("s.bin"), "rb").read()

    # the files: path -> (old, new); None: not there
    remove = a.case == "remove"
    d, w = "C:\\RDCUSB\\", "C:\\WINT\\"
    shell = sysd["shell"]
    aut = "@ECHO OFF\r\nPATH %s\r\nC:\\DOXT\\%s\r\n"
    files = {
        d + "RDCUDOS.SYS": (stub("[driver old]", 0) + body("old", 9000), stub("[driver new]", 0) + body("new", 12000)),
        d + "RDCUCD.SYS": (stub("[cd old]", 0), stub("[cd new]", 0)),
        d + "RDCUSB.TXT": (body("text old", 900), None),
        d + "RDCUCORE.BIN": (body("core old", 70000), body("core new", 60000)),
        d + "RDCUENH.386": (None, body("enh new", 30000)),
        d + "RDCUSBD.INI": (body("ini old", 3000), body("ini new", 3100)),
        d + "MANUALS\\INDEX.TXT": (body("man old", 800), body("man new", 900)),
        w + "SYSTEM\\RDCUMOUS.DRV": (body("mouse old", 4360), body("mouse new", 4400)),
        w + "SYSTEM.INI": (body("system old", 1700), body("system new", 1800)),
        autname: ((aut % (sysd["path"], "OLD")).encode(), (aut % (sysd["path"], "NEW")).encode()),
    }
    files[autname[:-3] + "RDU"] = (body("autoexec before", 91), None)
    if remove:
        files = {k: (v if not k.startswith(d) and "RDCU" not in k else (v[0], None)) for k, v in files.items()
                 if v[0] is not None}
    texts = {d + "RDCUSBD.INI", w + "SYSTEM.INI", autname}

    line = [("DEVICEHIGH=" if a.mem == "high" else "DEVICE=") + d + "RDCUDOS.SYS /Q",
            "DEVICE=" + d + "RDCUCD.SYS /D:RDCUCD01"]
    head = [sysd["xms"]]
    if a.mem != "raw":
        head.append(sysd["emm"])
    if a.mem == "high":
        head.append("DOS=HIGH,UMB")
    rest = ["LASTDRIVE=Z"] + ["REM a line of the user's own, number %02d" % i for i in range(14)] + ["FILES=30", shell]
    while a.pad and len("\r\n".join(head + line + rest)) < a.pad:
        rest.insert(1, "REM more of the user's own lines")
    if a.menu:
        # each choice holds the driver's lines alone, so that a removal leaves it without a line;
        # Setup writes LASTDRIVE=Z before the first block (cfg_lastdrive)
        rest.remove("LASTDRIVE=Z")
        text = (["LASTDRIVE=Z", "[MENU]", "MENUITEM=ONE", "MENUITEM=TWO", "MENUDEFAULT=TWO,1", "[COMMON]"] + head +
                ["[ONE]"] + line + ["[TWO]"] + line + ["[COMMON]"] + rest)
    else:
        text = head + line + rest
    old = ("\r\n".join(text) + "\r\n").encode()
    there = old.replace(b"RDCUDOS.SYS", b"RDCUDOX.SYS")
    new = old
    if remove:
        new = b"\r\n".join(b";" + x[1:] if b"RDCU" in x or x.startswith(b"LASTDRIVE") else x for x in there.split(b"\r\n"))

    # the plan, as rdcudox.h has it
    table = names(a.source)
    number = {KIND[k] + n: i for i, (n, k) in enumerate(table)}
    ents = b""
    n = 0
    for path, (o, new_b) in files.items():
        act = PUT if new_b is not None else DEL
        flags = SAME if path in texts else 0
        ents += struct.pack("<6B4I", number[path], 0, act, flags, 0x20, 0, NONE if new_b is None else len(new_b),
                            crc(new_b or b""), NONE if o is None else len(o), crc(o or b""))
        n += 1
    progman = b"[Settings]\r\nOrder= 1 2\r\n[Groups]\r\nGroup1=C:\\WINT\\MAIN.GRP\r\nGroup2=C:\\WINT\\RDCUSB.GRP\r\n"
    if remove:
        ents += struct.pack("<6B4I", number[w + "PROGMAN.INI"], 0, GROUP, 0, 0x20, number[w + "RDCUSB.GRP"], 0, 0, 0, 0)
        ents += struct.pack("<6B4I", number[w + "RDCUSB.GRP"], 0, DEL, 2, 0x20, 0, NONE, 0, 5, crc(b"group"))
        n += 2
    prog = bytearray(open(a.program, "rb").read())
    at = prog.index(b"RDCUPLAN\0\0")
    form = "<8sHHIII8B64s1024s"
    flips = 16 * 7              # no line of the built-in part changes
    psize = struct.calcsize(form) + 22 * 240 + flips + 4
    icrc = crc(bytes(prog[:at] + prog[at + psize + 2:]))
    plan = struct.pack(form, b"RDCUPLAN", 2, n, at, len(prog), icrc, ord("C"), fdos, remove, remove,
                       3 if remove else 0, 0x21, 0, 0, d[:-1].encode(), w[:-1].encode())
    plan += ents.ljust(22 * 240, b"\0") + bytes(flips)
    plan += struct.pack("<I", crc(plan))
    assert len(plan) == psize, (len(plan), psize)
    prog[at:at + psize + 2] = plan + b"\0\0"

    if a.damage:
        k = int(a.damage.rstrip("-"))
        if a.damage.endswith("-"):
            prog[k:] = bytes(len(prog) - k)
        else:
            prog[k] ^= 0x55
    group = bytearray(b"PMCC" + bytes(18) + struct.pack("<H", 38) + bytes(8) + struct.pack("<3H", 2, 46, 146) + b"RDC USB\0" + bytes(200))
    for k, c in ((46, b"C:\\RDCUSB\\RDCUGRP.EXE /U C:\\RDCUSB\\RDCUUNI.EXE"), (146, b"C:\\RDCUSB\\RDCUMIX.EXE")):
        group[k + 20:k + 24 + len(c)] = struct.pack("<HH", k + 24, 0) + c
    put = {"C:\\DOXT\\OLD.COM": stub("[prompt old]", 1), "C:\\DOXT\\NEW.COM": stub("[prompt new]", 1),
           cfgname: there, d + "RDCUDOX.SYS": bytes(prog)}
    if remove:
        put[w + "PROGMAN.INI"] = progman
        put[w + "RDCUSB.GRP"] = bytes(group)
    for path, (o, new_b) in files.items():
        if o is not None:
            put[path] = o
        if new_b is not None:
            put[derive(path, "$$$")] = new_b
    disk = os.path.join(a.run, "disk.qcow2")
    hostrun.make_disk(a.base, disk, a.qemu)
    slash = lambda p: p[2:].replace("\\", "/")  # noqa: E731
    dirs = ["/DOXT", "/RDCUSB", "/RDCUSB/MANUALS", "/WINT", "/WINT/SYSTEM"]
    hostrun.put_files(disk, {slash(p): b for p, b in put.items()}, overlay_dirs=dirs)
    raw = os.path.join(a.run, "start.raw")
    subprocess.check_call([hostrun.QEMU_IMG, "convert", "-O", "raw", disk, raw])
    os.remove(disk)
    # CONFIG.SYS is read-only, and stays so
    img = Image(raw)
    sec, at_ = img.root_entry(sysd["config"])
    img.f.close()
    with open(raw, "r+b") as f:
        f.seek(sec * 512 + at_ + 11)
        f.write(b"\x21")

    floppy = None
    if a.loader:
        sys.path.insert(0, os.path.join(HERE, "..", "boot"))
        import bootrun
        fl = os.path.join(a.run, "floppy")
        os.makedirs(fl)
        floppy = bootrun.start_floppy(argparse.Namespace(make720=1440, image=None, loader=a.loader, bs=a.bs,
                                                         core_file=a.core_file, cfg=None), fl, {})

    def version(img, which):
        """the live files are the old (0) or the new (1) version, whole"""
        return all(img.read(p) == v[which] for p, v in files.items())

    def config(img):
        c = img.read(cfgname)
        if c is None:
            return "none"
        return {there: "asked", old: "old", new: "new"}.get(c, "?")     # an update: old is new

    def picture(img):
        """every name and content the run can change"""
        c = img.read(cfgname)
        out = [None if c is None else crc(c), img.find(cfgname)]
        for p in list(files) + ([w + "PROGMAN.INI", w + "RDCUSB.GRP"] if remove else []):
            for q in (p, derive(p, "$$$"), derive(p, "RD$")):
                b = img.read(q)
                out.append(None if b is None else crc(b))
        b = img.read(d + "RDCUDOX.SYS")
        out.append(None if b is None else crc(b))
        return tuple(out)

    def start(back, tag, log=None, want=1, limit=300):
        """starts the PC on an overlay of back; what port E9h said until DOS's prompt"""
        over = os.path.join(a.run, tag + ".qcow2")
        subprocess.check_call([hostrun.QEMU_IMG, "create", "-q", "-f", "qcow2", "-b", back, "-F", "raw", over])
        e9 = j(tag + ".e9")
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32" if a.loader else "16", "-vga", "std",
               "-display", "none", "-blockdev", "driver=file,node-name=f,filename=" + over.replace("\\", "/"),
               "-blockdev", "driver=qcow2,node-name=q,file=f"]
        top = "q"
        if log:
            open(log, "wb").close()
            cmd += ["-blockdev", "driver=file,node-name=lf,filename=" + log,
                    "-blockdev", "driver=blklogwrites,node-name=l,file=q,log=lf,log-sector-size=512"]
            top = "l"
        if tag == "fail":
            cmd += ["-blockdev", "driver=blkdebug,node-name=b,image=q,inject-error.0.event=none,inject-error.0.iotype=%s,"
                    "inject-error.0.errno=5,inject-error.0.sector=%d" % (a.fail, bad_sector)]
            top = "b"
        if a.loader:
            ctl = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci", "xhci": "qemu-xhci"}[a.hc]
            cmd += ["-drive", "if=floppy,index=0,format=raw,file=" + floppy.replace("\\", "/"), "-device", ctl + ",id=u",
                    "-device", "usb-storage,bus=u.0,drive=%s" % top]
        elif a.usb:
            cmd += ["-device", "piix3-usb-uhci,id=u", "-device", "usb-storage,bus=u.0,drive=%s,bootindex=0" % top]
        else:
            cmd += ["-device", "ide-hd,drive=%s,bus=ide.0" % top]
        cmd += ["-boot", "a" if a.loader else "c", "-debugcon", "file:" + e9, "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
                "-nic", "none"]
        proc = subprocess.Popen(cmd)
        said, asked, text, k = "", 0, "", 0
        try:
            q = hostrun.Qmp(a.port)
            t = time.time()
            while time.time() - t < limit:
                time.sleep(1)
                said = open(e9, "rb").read().decode("latin-1")
                k += 1
                rows = [r for r in hostrun.screen_text(q, os.path.abspath(j("%s-%03d.scr" % (tag, k)))) if r.strip()]
                os.remove(j("%s-%03d.scr" % (tag, k)))
                new_text = "\n".join(rows)
                if a.loader and "RDCUBOOT" in new_text and new_text != text:
                    with open(j(tag + ".boot"), "a", encoding="utf-8") as f:
                        f.write("--- %d s\n%s\n" % (time.time() - t, new_text))
                if new_text != text and ("USB DOS" in new_text or "RDCUDOX" in new_text):
                    with open(j(tag + ".txt"), "a", encoding="utf-8") as f:
                        f.write("--- %d s\n%s\n" % (time.time() - t, new_text))
                text = new_text
                # a key where the program asks for one; a start after a cut must not need it
                if rows and "Press a key" in "\n".join(rows[-3:]) and asked < 3 and tag == "fail":
                    asked += 1
                    q.keys("spc")
                    time.sleep(3)
                if "[prompt" not in said and time.time() - t > limit - 5:
                    with open(j(tag + ".txt"), "a", encoding="utf-8") as f:
                        f.write("--- no prompt\n%s\n" % text)
                if "[prompt" in said:
                    time.sleep(3)
                    break
            q.cmd("quit")
            proc.wait(30)
        except Exception as e:
            print(tag, "stopped:", e)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(30)
        end = os.path.join(a.run, tag + ".raw")
        subprocess.check_call([hostrun.QEMU_IMG, "convert", "-O", "raw", over, end])
        os.remove(over)
        img = Image(end)
        r = {"said": said.replace("\n", " ").strip(), "asked": asked, "old": version(img, 0), "new": version(img, 1),
             "config": config(img), "left": [p for p in [d + "RDCUDOX.SYS"] +
                                             [derive(p, x) for p in files for x in ("$$$", "RD$")]
                                             if img.find(p)]}
        e = img.root_entry(sysd["config"])
        r["attr"] = img.sector(e[0])[e[1] + 11] if e else None
        if remove:
            pm = img.read(w + "PROGMAN.INI")
            r["group"] = b"RDCUSB" in pm or img.find(w + "RDCUSB.GRP") is not None
        img.f.close()
        os.remove(end)
        return r

    def back(r):
        """a cut: the whole old version, with the old CONFIG.SYS"""
        return r["old"] and r["config"] == ("old" if remove else "new") and "[prompt old]" in r["said"] and \
            "[driver old][cd old]" in r["said"].replace(" [", "[") and "new]" not in r["said"] and \
            (r["attr"] == 0x21 or (fdos and r["attr"] == 0x20)) and not (remove and not r["group"])

    def good(r, cut=0):
        # FreeDOS writes the attributes the file was opened with as it closes it: a cut before they
        # are given back a second time leaves CONFIG.SYS whole and not read-only
        ok = r["new"] and r["config"] == "new" and "[prompt new]" in r["said"] and \
            (r["attr"] == 0x21 or (cut and fdos and r["attr"] == 0x20))
        if remove:
            ok = ok and "[driver" not in r["said"] and "[cd" not in r["said"] and not r["group"]
        else:
            ok = ok and "[driver new][cd new]" in r["said"].replace(" [", "[") and "old]" not in r["said"]
        return ok

    result = {"case": a.case, "mem": a.mem, "system": a.system, "usb": a.usb, "cuts": []}
    bad = 0
    if a.damage:
        r = start(raw, "damage")
        result["damage"] = r
        seen = open(j("damage.txt"), encoding="utf-8").read() if os.path.exists(j("damage.txt")) else ""
        ok = "is damaged, so USB does not work" in seen and "Run RDCUINS" in seen and "[driver" not in r["said"] and \
            "[prompt old]" in r["said"] and r["old"] and r["config"] == "asked"
        bad += not ok
        print("damage:", "ok" if ok else "FAILED", json.dumps(r), seen[-600:])
    elif a.fail:
        img = Image(raw)
        p = cfgname if a.fail == "write" else derive(d + "RDCUCORE.BIN", "$$$")
        bad_sector = img.sectors(*img.find(p))[0 if a.fail == "write" else 20]
        img.f.close()
        r = start(raw, "fail")
        result["fail"] = r
        print("fail:", json.dumps(r))
        seen = open(j("fail.txt"), encoding="utf-8").read() if os.path.exists(j("fail.txt")) else ""
        if a.fail == "read":        # before the change is decided: the old version goes on
            bad += not (r["old"] and "[driver old]" in r["said"] and "[driver new]" not in r["said"] and
                        "was not changed" in seen and r["config"] == ("old" if remove else "new"))
        else:                       # CONFIG.SYS cannot be written: DOS goes on without the driver
            bad += not ("Cannot " in seen and "[driver" not in r["said"] and "[prompt" in r["said"])
    else:
        log = j("writes.log")
        r = start(raw, "whole", log=log)
        result["whole"] = r
        ok = good(r) and not r["left"] and not r["asked"]
        bad += not ok
        print("whole:", "ok" if ok else "FAILED", json.dumps(r))
        # the writes, sector by sector
        data = open(log, "rb").read()
        count = struct.unpack("<Q", data[16:24])[0]
        pos, writes = 512, []
        for i in range(count):
            s, c, flags, _ = struct.unpack("<QQQQ", data[pos:pos + 32])
            pos += 512
            for k in range(c):
                writes.append((s + k, data[pos + k * 512:pos + k * 512 + 512]))
            pos += c * 512
        img = Image(raw)
        prev, points = picture(img), []
        for i, (s, b) in enumerate(writes):
            img.over[s] = b
            p = picture(img)
            if p != prev:
                points.append(i + 1)
            prev = p
        img.f.close()
        result["writes"], result["points"] = len(writes), points
        result["sectors"] = [s - img.part for s, _ in writes]
        print("%d sector writes, %d pictures of the disk" % (len(writes), len(points)))
        if a.cuts == "none":
            points = []
        elif a.cuts != "all":
            points = [int(x) for x in a.cuts.split(",")]
        cut = os.path.join(a.run, "cut.raw")
        done = 0
        os.replace(raw, cut)
        for m in points:
            with open(cut, "r+b") as f:
                for s, b in writes[done:m]:
                    f.seek(s * 512)
                    f.write(b)
            done = m
            r = start(cut, "cut%03d" % m)
            r["back"] = back(r)
            ok = (good(r, 1) or r["back"]) and all("DOX" in x for x in r["left"])
            r["n"], r["ok"] = m, ok
            result["cuts"].append(r)
            bad += not ok
            print("cut after write %d: %s %s" % (m, "ok" if ok else "FAILED", json.dumps(r)))
            sys.stdout.flush()
        n = [r["back"] for r in result["cuts"]]
        # in the order of the writes: taken back from the note that the swap begins to the one that it is done
        if n and a.cuts == "all":
            k = n.index(True) if True in n else len(n)
            ok = k < len(n) and not n[-1] and n[k:] == sorted(n[k:], reverse=True)
            bad += not ok
            print("cuts taken back: %d of %d, %s" % (sum(n), len(n), "ok" if ok else "FAILED"))
    with open(os.path.join(a.run, "result.json"), "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1)
    for x in ("start.raw", "cut.raw"):
        if os.path.exists(os.path.join(a.run, x)):
            os.remove(os.path.join(a.run, x))
    print("doxrun: %s, %d failed" % ("FAILED" if bad else "ok", bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
