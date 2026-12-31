#!/usr/bin/env python3
"""scrrun.py - Setup in DOS by its full screens, against the same run with /Y (design record
0056): the pages gone through with Enter to the end, and both disks alike afterwards, file by
file.

    python scrrun.py --base RAW --download DIR/rdc-usb-dos-VER --qemu EXE --nasm EXE --run DIR
        [--old DIR] [--switches "/DOS"] [--eat PARAS] [--plain ANSWERS] [--msdos-sys]
        [--qemu-arg=-d --qemu-arg=nochain] [--port N]

The base is a disk with an installed DOS, and Windows 3.x where that is what is asked; only
overlays of it are written. With --old an earlier release is installed first and the disk
started again, so that its driver is loaded. --eat: a resident program with that many
paragraphs before Setup. --plain: Setup must ask in plain text, and these answers, parted by
commas, are typed (an empty one is Enter). --msdos-sys: a Windows 9x disk, started without
its windows. After the run the disk is started once more and the driver must be there.
What it does not judge: how a page looks (the pages are kept as text), and the start disk
maker. Test code, not a driver of this project; written new in rdc-usb-dos."""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import instrun  # noqa: E402
import readrun  # noqa: E402

H = readrun.H
# the account of the run, whose lines name the switches; that the user was asked for the built-in
# part, which /Y does not ask (record 0058, section 8)
OWN_NAMES = {"/RDCUSB/RDCUINS.LOG", "/RDCUSB/RDCULAP.ANS"}
PROMPT = re.compile(r"[A-Z]:\\[^ ]*>$")


class Guest:
    def __init__(self, a, disk, name, port):
        self.dir, self.log, self.vga = Path(a.run), Path(a.run) / (name + ".log"), str(Path(a.run) / (name + ".vga"))
        self.log.unlink(missing_ok=True)
        me = "scrrun-%d-%s" % (os.getpid(), name)
        cmd = [a.qemu, "-name", me, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32", "-vga", "std", "-display", "none",
               "-net", "none", "-serial", "none", "-parallel", "none", "-debugcon", "file:%s" % self.log,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % port,
               "-drive", "file=%s,format=qcow2,if=ide,index=0" % disk, "-device", "piix3-usb-uhci,id=hc0",
               "-device", "usb-mouse,bus=hc0.0"] + a.qemu_arg
        self.p = subprocess.Popen(cmd, stdout=open(self.dir / (name + ".out"), "w"), stderr=subprocess.STDOUT)
        self.q = H.Qmp(port)
        got = self.q.cmd("query-name")
        if got.get("return", got).get("name") != me:
            self.p.kill()               # another guest has the port: not a key to it
            raise RuntimeError("port %d is another guest's" % port)

    def rows(self):
        return [r.strip() for r in H.screen_text(self.q, self.vga) if r.strip()]

    def key(self, *names):
        for down in (True, False):
            self.q.cmd("input-send-event", events=[readrun.kev(n, down) for n in names])
            time.sleep(0.06)

    def type(self, text):
        for ch in text:
            self.key(*readrun.qcodes(ch))

    def prompt(self, limit, what):
        """the DOS prompt as the last row, twice 2 s apart"""
        end, before = time.time() + limit, None
        while time.time() < end:
            r = self.rows()
            if r and PROMPT.search(r[-1]) and r == before:
                return r
            before = r
            time.sleep(2)
        raise RuntimeError("no prompt: %s: %r" % (what, self.rows()[-3:]))

    def cmd(self, line, limit):
        self.type("CLS\n")
        time.sleep(1)
        self.type(line + "\n")
        time.sleep(2)
        return self.prompt(limit, line)

    def question(self, limit):
        """a plain question of Setup's as the last row, twice 2 s apart; None at the DOS prompt"""
        end, before = time.time() + limit, None
        while time.time() < end:
            r = self.rows()
            if r and r == before:
                if PROMPT.search(r[-1]):
                    return None
                if r[-1].endswith(("?", ":")):
                    return r[-1]
            before = r
            time.sleep(2)
        raise RuntimeError("no question: %r" % self.rows()[-3:])

    def close(self):
        try:
            self.q.cmd("quit")
            self.p.wait(20)
        except Exception:
            self.p.kill()


def screens(g, res):
    """Setup's pages, each answered with Enter, "Restart later" at the last"""
    pages, last, since, seen = [], None, time.time(), False
    while time.time() - since < 240:
        r = g.rows()
        if r and PROMPT.search(r[-1]) and seen:
            break
        if r and r[0].startswith("RDC USB for DOS Setup"):
            seen = True
            key = tuple(r)
            if key != last:
                last, since = key, time.time()
                time.sleep(1.5)
                continue                # a page that still changes
            if key not in pages:
                pages.append(key)
            if "Restart later" in r:
                time.sleep(2)
                g.key("down")
                time.sleep(0.5)
            if "Do not turn off the computer." not in " ".join(r):
                g.key("ret")
        time.sleep(1.5)
    res["pages"] = [list(p) for p in pages]
    return seen, any("Setup is complete." in p for p in pages)


def tree(disk):
    view, fs = H._overlay_fs(str(disk), True)
    try:
        return instrun.tree_state(fs, "/")
    finally:
        fs.close()


def overlay(a, back, to):
    Path(to).unlink(missing_ok=True)
    subprocess.check_call([H.QEMU_IMG, "create", "-q", "-f", "qcow2", "-b", os.path.abspath(back), "-F", "raw", str(to)])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for n in ("base", "download", "qemu", "nasm", "run"):
        ap.add_argument("--" + n, required=True)
    ap.add_argument("--old")
    ap.add_argument("--switches", default="")
    ap.add_argument("--eat", type=int, default=0)
    ap.add_argument("--plain")
    ap.add_argument("--msdos-sys", action="store_true")
    ap.add_argument("--qemu-arg", action="append", default=[])
    ap.add_argument("--port", type=int, default=6500)
    a = ap.parse_args()
    os.makedirs(a.run, exist_ok=False)
    H.QEMU_IMG = os.path.join(os.path.dirname(shutil.which(a.qemu) or a.qemu), "qemu-img")
    ver = re.search(r"rdc-usb-dos-([0-9.]+)$", os.path.normpath(a.download)).group(1)
    res, ck = {}, {}
    files = {}
    for top, src in (("DL", a.download), ("OL", a.old)):
        for r, _, ns in os.walk(src or ""):
            for n in ns:
                p = os.path.join(r, n)
                files["/%s/%s" % (top, os.path.relpath(p, src).replace("\\", "/").upper())] = Path(p).read_bytes()
    for eat, name in ((0, "MEMFREE.COM"), (a.eat, "MEMEAT.COM")):
        out = os.path.join(a.run, name)
        subprocess.check_call([a.nasm, "-f", "bin", "-DEAT=%d" % eat, "-o", out,
                               str(Path(__file__).resolve().parent / "memfree.asm")])
        files["/" + name] = Path(out).read_bytes()
    first = Path(a.run) / "first.qcow2"
    overlay(a, a.base, first)
    if a.msdos_sys:
        view, fs = H._overlay_fs(str(first), True)
        text = fs.readbytes("/MSDOS.SYS").decode("latin-1")
        fs.close()
        text = re.sub(r"(?im)^Logo=.*\r?\n", "", text)
        # with the start picture QEMU's text screen has gaps afterwards
        text = re.sub(r"(?im)^BootGUI=[^\r\n]*", "BootGUI=0\r\nLogo=0", text)
        files["/MSDOS.SYS"] = text.encode("latin-1")
        assert "BootGUI=0" in text
        # Setup asks for this line there: Windows' own CONFIG.SYS is empty
        files["/CONFIG.SYS"] = b"DEVICE=C:\\WINDOWS\\HIMEM.SYS\r\nDOS=HIGH\r\nFILES=30\r\n"
    dirs = sorted({d for f in files for d in ("/" + "/".join(f.split("/")[1:k]) for k in range(2, f.count("/") + 1))})
    H.put_files(str(first), files, overlay_dirs=dirs)
    try:
        if a.old:
            g = Guest(a, first, "old", a.port)
            try:
                g.prompt(300, "first start")
                r = g.cmd("C:\\OL\\DOS\\RDCUINS /Y " + a.switches, 400)
                ck["the earlier version installed"] = any("RDCUSB is installed" in x for x in r)
                time.sleep(5)
            finally:
                g.close()
        disks = {}
        for how in ("yes", "screens"):
            disks[how] = Path(a.run) / (how + ".qcow2")
            shutil.copyfile(first, disks[how])
            g = Guest(a, disks[how], how, a.port)
            try:
                g.prompt(300, "start")
                time.sleep(4)
                if a.eat:
                    g.cmd("C:\\MEMEAT", 30)
                free = [x for x in g.cmd("C:\\MEMFREE", 30) if x.startswith("FREE")]
                res["free memory before Setup, " + how] = free
                if a.old:
                    was = re.search(r"rdc-usb-dos-([0-9.]+)$", os.path.normpath(a.old)).group(1)
                    ck["the earlier version is another, and loads, " + how] = was != ver and (
                        "RDC USB Driver for DOS " + was) in g.log.read_text("latin-1")
                    ck["the earlier driver is loaded, " + how] = re.search(
                        r"after the boot wait: hid: \d+ keyboard\(s\), 1 pointer\(s\)", g.log.read_text("latin-1")) is not None
                line = "C:\\DL\\DOS\\RDCUINS " + a.switches
                if how == "yes":
                    r = g.cmd(line + " /Y", 400)
                    ck["/Y: installed"] = any("RDCUSB is installed" in x for x in r)
                elif a.plain is None:
                    g.type("CLS\n")
                    time.sleep(1)
                    g.type(line + "\n")
                    ck["the full screens appear"], ck["Setup is complete"] = screens(g, res)
                    g.prompt(60, "after Setup")
                else:
                    g.type("CLS\n")
                    time.sleep(1)
                    g.type(line + "\n")
                    time.sleep(3)
                    asked = res["questions"] = []
                    for x in a.plain.split(","):
                        asked.append(g.question(240))
                        if asked[-1] is None:
                            break
                        g.type(x + "\n")
                        time.sleep(3)
                    ck["plain text: each answer had its question"] = None not in asked
                    r = g.prompt(400, "plain")
                    ck["plain: installed"] = any("RDCUSB is installed" in x for x in r)
                time.sleep(5)
            finally:
                g.close()
        one, two = tree(disks["yes"]), tree(disks["screens"])
        d = instrun.tree_diff(one, two)
        for k in ("files changed", "files added"):
            d[k] = [x for x in d[k] if x.upper() not in OWN_NAMES]
        res["the disks differ in"] = {k: v for k, v in d.items() if v}
        ck["both disks alike, file by file"] = not res["the disks differ in"]
        ck["the driver is this download's"] = two[0].get("/RDCUSB/RDCUDOS.SYS") == files["/DL/DOS/RDCUDOS.SYS"]
        g = Guest(a, disks["screens"], "after", a.port)
        try:
            g.prompt(300, "the start after Setup")
            time.sleep(3)
            log = g.log.read_text("latin-1")
            ck["the driver starts"] = ("RDC USB Driver for DOS " + ver) in log
            ck["the driver found the mouse"] = re.search(
                r"after the boot wait: hid: \d+ keyboard\(s\), 1 pointer\(s\)", log) is not None
        finally:
            g.close()
    except Exception as e:                              # noqa: BLE001
        ck["the reading reached its end"] = False
        res["stopped by"] = repr(e)
    res = {"checks": ck, "observed": res}
    text = json.dumps(res, indent=1)
    (Path(a.run) / "result.json").write_text(text)
    print(text)
    return 0 if ck and all(ck.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
