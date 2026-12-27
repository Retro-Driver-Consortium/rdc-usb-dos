#!/usr/bin/env python3
"""optrun.py - one reading of the programming interface's RDCU_FN_SETOPT and
RDCU_FN_FLUSH in QEMU (design record 0007, section 13).

Test code, not a driver of this project. It uses fnrun.py's run (its overlay,
its typing at the prompt and its reading of FNCALL.COM's answers) and
hostrun.py's helpers, both beside this file: a qcow2 overlay over an installed
DOS guest's disk image (only read) made in the run's folder, RDCUDOS.SYS,
RDCUCORE.BIN and FNCALL.COM (assembled here from fncall.asm with NASM, --nasm,
else the environment variable NASM) written into it, QEMU started headless with
port E9h captured. The machine (--hc), as toolrun.py's: piix3-usb-uhci or
pci-ohci with a usb-kbd on port 1 and a usb-hub on port 2, the stick the BIOS
numbers (32 MB, FAT16) on the hub's port 1 and a usb-mouse on its port 3;
usb-ehci with the keyboard on port 1, the stick on 2 and the mouse on 3;
qemu-xhci (6 USB 2.0 and 4 USB 3.0 ports, system management mode off by
hostrun.py's smm_rule) with the keyboard on port 2, a hub
on 3 with the mouse behind it and the stick on port 1. Three more sticks (32
MB, FAT16) are given to QEMU unplugged.

At the prompt, OPT1.BAT (written here) runs FNCALL.COM once for each row of
OPT1, into OPT1.TXT: each option asked, the pointer speed set within, below and
above its bounds and read back by RDCU_FN_INPUT, the log's level held to its
bounds, an option that is none, and RDCU_FN_FLUSH with the one stick. Then the
log's level is set to 2, 4 and 1 in turn by FNCALL, and after each set a
further stick is plugged in through QMP (behind the hub on UHCI and OHCI, on a
root port on EHCI and xHCI) and the storage lines the log gains from the
plug to the stick's drive letter, or for 30 s, are counted; a file of 64 KB is copied to
the stick plugged at level 2. RDCU_FN_FLUSH is called again with every stick
present, and the level set back to 2 (OPT2.TXT). QEMU is stopped, the files
read back from the overlay and judged here: each answer's status and retlen as
record 0007, section 13, gives them; at level 4 more lines than at level 2,
among them lines the level 2 plug did not show, and at level 1 fewer; each flush
answered with the disks present and, in the log, one "the device flushed its
cache" line for each disk it counted; the file read back from its stick's
image on the host. result.json in the run's folder holds the answers, the
counts and the failures. Every path is an argument; nothing here names a
machine. Python 3 with pyfatfs.

    python optrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--hc uhci|ohci|ehci|xhci] [--qemu EXE] [--port N] [--nasm EXE] [--cpu MODEL]

--driver is the build's out/dos (RDCUDOS.SYS and RDCUCORE.BIN; the test build,
out/dos/test, for OHCI).
"""

import argparse
import json
import os
import rdcukit
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from hostrun import Qmp, SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files, get_file  # noqa: E402
from hostrun import make_stick, make_vol, get_vol, gen_data, smm_rule  # noqa: E402
from fnrun import Fn, fncall_blocks  # noqa: E402

ASK = 0xFFFFFFFF
# (label, fn, arg0, arg1, arg2, buflen, no buffer)
OPT1 = [
    ("speed asked", 0x40, 5, ASK, 0, 0, 1),
    ("level asked", 0x40, 4, ASK, 0, 0, 1),
    ("input", 0x15, 0, 0, 0, 0x40, 0),
    ("speed 200", 0x40, 5, 200, 0, 0, 1),
    ("input at 200", 0x15, 0, 0, 0, 0x40, 0),
    ("speed 4096", 0x40, 5, 4096, 0, 0, 1),
    ("speed 0", 0x40, 5, 0, 0, 0, 1),
    ("input at 0", 0x15, 0, 0, 0, 0x40, 0),
    ("speed 100", 0x40, 5, 100, 0, 0, 1),
    ("option 7", 0x40, 7, 1, 0, 0, 1),
    ("option 6 with a buffer", 0x40, 6, 1, 0, 0x10, 0),
    ("level 9", 0x40, 4, 9, 0, 0, 1),
    ("level 0", 0x40, 4, 0, 0, 0, 1),
    ("level 2", 0x40, 4, 2, 0, 0, 1),
    ("flush", 0x41, 0, 0, 0, 0x10, 0),
    ("info", 0x01, 0, 0, 0, 0x6C, 0),
]
# the answers wanted: (status, retlen); None where judged apart
WANT1 = {
    "speed asked": (0, 100), "level asked": (0, 2), "speed 200": (0, 200), "speed 4096": (0, 400),
    "speed 0": (0, 24), "speed 100": (0, 100), "option 7": (9, 0), "option 6 with a buffer": (9, 0),
    "level 9": (0, 4), "level 0": (0, 1), "level 2": (0, 2), "flush": (0, 1), "info": (0, 108),
}
SPEED_AT = {"input": 100, "input at 200": 200, "input at 0": 24}


def layout(hc):
    """the controller's -device arguments, the devices, and the three further sticks' ports"""
    stick = "usb-storage,id=stk,drive=stick,bus=hc0.0,port=%s"
    if hc in ("uhci", "ohci"):
        return (["piix3-usb-uhci,id=hc0" if hc == "uhci" else "pci-ohci,id=hc0"],
                ["usb-kbd,id=kbd,bus=hc0.0,port=1", "usb-hub,id=hub,bus=hc0.0,port=2", stick % "2.1",
                 "usb-mouse,id=mouse,bus=hc0.0,port=2.3"], ["2.2", "2.4", "2.5"])
    if hc == "ehci":
        return (["usb-ehci,id=hc0"],
                ["usb-kbd,id=kbd,bus=hc0.0,port=1", stick % "2", "usb-mouse,id=mouse,bus=hc0.0,port=3"],
                ["4", "5", "6"])
    return (["qemu-xhci,id=hc0,p2=6,p3=4"],
            ["usb-kbd,id=kbd,bus=hc0.0,port=2", "usb-hub,id=hub,bus=hc0.0,port=3", stick % "1",
             "usb-mouse,id=mouse,bus=hc0.0,port=3.1"], ["4", "5", "6"])


def fncall_line(row, i, name):
    label, fn, a0, a1, a2, blen, nob = row
    return "C:\\RDCU\\FNCALL %X %X %X %X %X%s %s C:\\RDCU\\%s" % (fn, a0, a1, a2, blen, " 1" if nob else "",
                                                               ">" if i == 0 else ">>", name)

# Block-layer messages, mass-storage interfaces and slots, and SCSI diagnostics.
STORAGE_LINE = re.compile(r"^\s*(?:dos: (?:blk|storage):|(?:usbnt: )?(?:msc |slot \d+:|scsi t\d+ op ))")


class Opt(Fn):
    def __init__(self, a):
        a.aside = False
        a.calls = False
        Fn.__init__(self, a)
        self.res["hc"] = a.hc
        self.res["levels"] = {}

    def start(self):
        a = self.a
        ctl, devs, self.ports = layout(a.hc)
        stick = os.path.join(self.dir, "stick.img")
        make_stick(stick, 32, True)
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        for d in ctl:
            cmd += ["-device", d]
        cmd += ["-drive", "if=none,id=stick,format=raw,file=%s" % stick]
        for d in devs:
            cmd += ["-device", d]
        for k in (2, 3, 4):
            cmd += ["-drive", "if=none,id=st%d,format=raw,file=%s" % (k, os.path.join(self.dir, "stick%d.img" % k))]
        cmd = smm_rule(cmd)
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_cmd"] = cmd
        self.t0 = time.time()
        self.q = Qmp(self.a.port)

    def plug(self, k, port, level):
        """stick k plugged in at the log's level: the log's new lines to its letter, or 30 s"""
        before = self.log()
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", before))
        n1 = len(re.findall(r"dos: blk: disk\d+: no free drive letter", before))
        self.event("stick %d plugged into port %s at level %d" % (k, port, level))
        self.q.cmd("device_add", driver="usb-storage", id="stk%d" % k, drive="st%d" % k, bus="hc0.0", port=port)
        t = time.time()
        got = []
        noletter = 0
        while time.time() - t < 30 and not got and not noletter:
            lg = self.log()
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", lg)[n0:]
            noletter = len(re.findall(r"dos: blk: disk\d+: no free drive letter", lg)) - n1
            time.sleep(0.5)
        time.sleep(3)
        new = self.log()[len(before):].replace("\r", "").split("\n")
        # The DOS block layer and the storage core report the stick and its SCSI commands.
        new = [ln for ln in new if STORAGE_LINE.match(ln)]
        self.res["levels"][str(level)] = {"stick": k, "letter": got[0] if got else None,
                                          "disk_without_letter": bool(noletter), "lines": len(new), "text": new}
        if not got and not noletter:
            self.fail("stick %d plugged at level %d was given neither a letter nor the line that none is free "
                      "within 30 s" % (k, level))
        return got[0] if got else None

    def body(self):
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the boot")
            return
        self.event("prompt")
        time.sleep(3)
        self.screen("boot")
        self.flushes = [len(re.findall(r"the device flushed its cache", self.log()))]
        if not self.cmd("C:\\RDCU\\OPT1", "opt1", 300):
            return
        self.flushes.append(len(re.findall(r"the device flushed its cache", self.log())))
        letter2 = None
        for i, (k, level) in enumerate(((2, 2), (3, 4), (4, 1))):
            if not self.cmd("C:\\RDCU\\FNCALL 40 4 %X 0 0 1 %s C:\\RDCU\\OPT2.TXT" % (level, ">" if i == 0 else ">>"),
                            "level-%d" % level, 60):
                return
            got = self.plug(k, self.ports[i], level)
            if k == 2:
                letter2 = got
        if letter2:
            self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % letter2, "copy", 120)
        f0 = len(re.findall(r"the device flushed its cache", self.log()))
        self.cmd("C:\\RDCU\\FNCALL 41 0 0 0 10 >> C:\\RDCU\\OPT2.TXT", "flush-all", 120)
        self.flushes += [f0, len(re.findall(r"the device flushed its cache", self.log()))]
        self.cmd("C:\\RDCU\\FNCALL 40 4 2 0 0 1 >> C:\\RDCU\\OPT2.TXT", "level-back", 60)
        time.sleep(2)

    def judge1(self, lines):
        bl = fncall_blocks(lines)
        res = self.res.setdefault("opt1", {})
        if len(bl) != len(OPT1):
            self.fail("OPT1.TXT: %d answers for %d calls" % (len(bl), len(OPT1)))
        for row, b in zip(OPT1, bl):
            label, fn, a0, a1, a2, blen, nob = row
            f, g0, g1, g2, gl, ax, st, ret, data = b
            res[label] = dict(ax=ax, status=st, retlen=ret)
            if (f, g0, g1, g2, gl) != (fn, a0, a1, a2, blen):
                self.fail("%s: FNCALL was given %s" % (label, (f, g0, g1, g2, gl)))
            if ax != st:
                self.fail("%s: AX %04X is not the status %04X" % (label, ax, st))
            if label in WANT1 and (st, ret) != WANT1[label]:
                self.fail("%s: status %d retlen %d, not %r" % (label, st, ret, WANT1[label]))
            if label in SPEED_AT:
                sp = data[4] | data[5] << 8 if len(data) >= 6 else None
                res[label]["speed"] = sp
                if st != 0 or sp != SPEED_AT[label]:
                    self.fail("%s: the speed field %r, not %d" % (label, sp, SPEED_AT[label]))
            if len(data) != blen + 16:  # the buffer and the 16 guard bytes FNCALL dumps after it
                self.fail("%s: %d buffer bytes dumped, not %d" % (label, len(data), blen + 16))
            if fn in (0x40, 0x41) and not nob and any(x != 0xA5 for x in data):
                self.fail("%s: the buffer was written" % label)
            if fn == 0x01:
                version = int.from_bytes(data[:2], "little") if len(data) >= 2 else None
                res[label]["version"] = version
                if version != self.a.api_minor:
                    self.fail("info: expected version 0.%d, got minor %r" % (self.a.api_minor, version))
        if self.flushes[1] - self.flushes[0] != 1:
            self.fail("OPT1's flush: %d 'flushed its cache' lines, not 1" % (self.flushes[1] - self.flushes[0]))

    def judge2(self, lines):
        bl = fncall_blocks(lines)
        self.res["opt2"] = [dict(fn="%04X" % b[0], arg0=b[1], arg1=b[2], status=b[6], retlen=b[7]) for b in bl]
        want = [(0x40, 0, 2), (0x40, 0, 4), (0x40, 0, 1), (0x41, None, None), (0x40, 0, 2)]
        if len(bl) != len(want):
            self.fail("OPT2.TXT: %d answers, not %d" % (len(bl), len(want)))
            return
        args = [(0x40, 4, 2), (0x40, 4, 4), (0x40, 4, 1), (0x41, 0, 0), (0x40, 4, 2)]
        for (fn, st, ret), (afn, a0, a1), b in zip(want, args, bl):
            blen = 0x10 if afn == 0x41 else 0
            if b[:5] != [afn, a0, a1, 0, blen]:
                self.fail("OPT2: FNCALL was given %r, not %r" % (b[:5], [afn, a0, a1, 0, blen]))
            if len(b[8]) != blen + 16:
                self.fail("OPT2: function %04X: %d buffer bytes dumped, not %d" % (b[0], len(b[8]), blen + 16))
            if b[5] != b[6]:
                self.fail("OPT2: function %04X: AX %04X is not the status %04X" % (b[0], b[5], b[6]))
            if fn == 0x40 and (b[6], b[7]) != (st, ret):
                self.fail("OPT2: level %d: status %d retlen %d" % (ret, b[6], b[7]))
            if any(x != 0xA5 for x in b[8]):
                self.fail("OPT2: function %04X wrote the buffer" % b[0])
        fl = bl[3]
        present = 1 + sum(1 for v in self.res["levels"].values() if v["letter"] or v["disk_without_letter"])
        self.res["flush with every stick"] = dict(status=fl[6], flushed=fl[7] & 0xFFFF, failed=fl[7] >> 16,
                                                  sticks_present=present,
                                                  log_lines=self.flushes[3] - self.flushes[2])
        if fl[6] != 0 or fl[7] != present:
            self.fail("the flush with %d sticks: status %d retlen %08X" % (present, fl[6], fl[7]))
        if self.flushes[3] - self.flushes[2] != (fl[7] & 0xFFFF):
            self.fail("the flush: %d 'flushed its cache' lines for %d counted" %
                      (self.flushes[3] - self.flushes[2], fl[7] & 0xFFFF))
        lv = self.res["levels"]
        if all(k in lv for k in ("1", "2", "4")):
            n1, n2, n3 = lv["1"]["lines"], lv["2"]["lines"], lv["4"]["lines"]
            strip = lambda ln: re.sub(r"[0-9A-Fa-f]+", "#", ln)  # noqa: E731
            only3 = sorted(set(strip(x) for x in lv["4"]["text"]) - set(strip(x) for x in lv["2"]["text"]))
            self.res["lines at level 4 not in level 2's sample (numbers as #)"] = only3[:60]
            if not n3 > n2:
                self.fail("level 4 wrote %d lines at a plug, level 2 %d: not more" % (n3, n2))
            if not only3:
                self.fail("level 4 wrote no line that level 2 did not")
            if not n1 < n2:
                self.fail("level 1 wrote %d lines at a plug, level 2 %d: not fewer" % (n1, n2))

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        fc = os.path.join(self.dir, "FNCALL.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin",
                               "-I" + os.path.join(REPO, "src", "include") + os.sep, "-o", fc,
                               os.path.join(HERE, "fncall.asm")])
        bat = ["@ECHO OFF"] + [fncall_line(r, i, "OPT1.TXT") for i, r in enumerate(OPT1)]
        for k in (2, 3, 4):
            make_vol(os.path.join(self.dir, "stick%d.img" % k), 32, False,
                     {"STICK%d.TXT" % k: b"RDCU stick\r\n"}, "RDCUSTK%d" % k)
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/FNCALL.COM": open(fc, "rb").read(),
                 "/RDCU/OPT1.BAT": ("\r\n".join(bat) + "\r\n").encode("ascii"),
                 "/RDCU/F64K.BIN": gen_data(65536, 12),
                 "/" + SYSTEMS[a.system]["config"]: config_sys(a.system, "raw").encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        put_files(self.disk, files)
        self.flushes = [0, 0, 0, 0]
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            log = self.log().split("\n")
            self.res["interface_lines"] = [ln.rstrip() for ln in log if "dos: interface:" in ln]
            for name, fn in (("OPT1.TXT", self.judge1), ("OPT2.TXT", self.judge2)):
                out = get_file(self.disk, "/RDCU/" + name)
                lines = out.decode("ascii", "replace").replace("\r\n", "\n").split("\n") if out else []
                if lines:
                    fn(lines)
                else:
                    self.fail("no " + name)
            back = get_vol(os.path.join(self.dir, "stick2.img"), "F64K.BIN")
            self.res["the file on stick 2, read on the host"] = \
                "the same 65,536 bytes" if back == gen_data(65536, 12) else "absent" if back is None else \
                "different (%d bytes)" % len(back)
            if back != gen_data(65536, 12):
                self.fail("the file on stick 2 read on the host is not the one copied")
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--api-minor", type=int, choices=(8, 9, 10, 11, 12, 13), default=13, help="use 8 for a flag-off build")
    ap.add_argument("--run", required=True)
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4850)
    ap.add_argument("--nasm", default="")
    ap.add_argument("--cpu", default="pentium")
    a = ap.parse_args()
    a.mem = "raw"
    r = Opt(a)
    r.go()
    print("optrun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
