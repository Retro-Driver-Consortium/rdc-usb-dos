#!/usr/bin/env python3
"""fnrun.py - one reading of the DOS driver's programming interface in QEMU:
the installation check, the public block and RDCU_FN_INFO's answer, and the
call's refusals and RDCU_FN_CDREQ's answer before the CD link (design record
0007, sections 3.1 to 3.5; design record 0011, section 15, step 2).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside
this file): a qcow2 overlay over an installed DOS guest's disk image (only
read; qemu-img beside the QEMU of --qemu) made in the run's folder,
RDCUDOS.SYS, RDCUCORE.BIN and FNINFO.COM (assembled here from fninfo.asm with
NASM, --nasm, else the environment variable NASM, with the repository's
src/include on its include path) written into it, QEMU started headless with
port E9h captured, with piix3-usb-uhci, a usb-kbd on port 1 and a usb-storage
stick (32 MB, FAT16) on port 2 that the BIOS numbers at boot and DOS gives a
letter. At the prompt a batch runs FNINFO twice and captures both outputs.
When the first run allocates the top of the HMA it passes the allocation
to the second run. QEMU is stopped and the files read back from the overlay.
Every path is an argument; nothing here names a
machine. Python 3 with pyfatfs.

    python fnrun.py --base DISK.IMG --system msdos622|fd14 --mem raw|vcpi
        --driver OUTDIR --run RUNDIR [--qemu EXE] [--port N] [--nasm EXE]
        [--cpu MODEL] [--aside] [--cdhigh] [--api-minor 8|9|10|11|12]

The run expects the shipped interface 0.13. Use --api-minor 8 with a build
made with RDCU_API_V09=0 to check the 0.8 refusals.

--cdhigh (MS-DOS 6.22 with --mem vcpi): load RDCUCD.SYS with DEVICEHIGH and
verify its upper memory placement in MEM /C and registration with MSCDEX.

--aside (FreeDOS 1.4 with --mem raw): FNINFO three times, each redirected to a
file of its own: serving (FNINFO.TXT), then after JEMM386 LOAD NOEMS at the
prompt, a VCPI server the driver was not loaded under, so that it stands aside
(record 0002, section 4.17; FNASIDE.TXT), then after JEMM386 UNLOAD, serving
again (FNAGAIN.TXT); the commands typed on the PS/2 keyboard, the USB keyboard
given a display of its own. While it stands aside RDCU_FN_INFO is the shell's answer
from the kept copy, state 2, and every other function RDCU_E_AWAY: FNINFO's, and
RDCU_FN_USBTREE, RDCU_FN_HCS, RDCU_FN_LOG and RDCU_FN_USBEJECT by FNCALL.COM
(FNAWAY.TXT, under a second JEMM386 LOAD after FNAGAIN.TXT), nothing written
into their buffers.

result.json in the run's folder holds the screens, FNINFO.TXT's lines, the
driver's lines of the log that name the interface, and the failures: no
prompt, no "FNINFO: done", or an answer other than the interface's rules give
(the block's signature, the selected version, size 20, the id and segment of the
answer, state 0 with a controller served, the mouse block's layout 0001h;
RDCU_FN_INFO of 108 bytes answered OK with retlen 108, the selected version, the
controller, the keyboard and the stick counted; of 4 bytes OK with retlen 4
and nothing written past them; of 0 bytes RDCU_E_SMALL; code 0013h
(RDCU_FN_TBTREE, interface 0.7) RDCU_E_NODEV, the guest having no Thunderbolt
or USB4 host interface; RDCU_FN_CDREQ OK with the header's status 8102h; AL 02h
FFFFh; the same RDCU_FN_INFO with its request block at xxxx:FFF0 and its
buffer at yyyy:FFF8, answered alike with no byte written where a copy that
wraps at the segment's end would have written; and the same with both in the
HMA, given as segments below FFFFh whose offsets carry past it; codes
00A0h-00AFh in conventional and upper memory; and FFFF:FFE1 refused
with AX=0009h). Interface 0.9 refuses upper-memory generic requests
with BADARG in AX and leaves their blocks untouched. The
cells without --aside try to allocate HMA space for INFO at FFFF:FFE0.

--calls (record 0007, section 12): the stick on port 1 of a usb-hub on the
controller's port 2, a second stick (32 MB, FAT16) given to QEMU unplugged.
After FNINFO, CALLS.BAT (written here) runs FNCALL.COM (fncall.asm) once for
each row of CALLS, with different buffer sizes, no buffer and bad arguments.
FNCALL.TXT brackets two short log reads with full reads in case the oldest line moves.
Then the second stick is plugged into the hub's port 2 through QMP,
a file of 64 KB copied to its letter, FNCALL E (the first storage device, the
stick the BIOS numbered: refused, RDCU_E_DENIED) and FNCALL E 1 (the second:
stopped) run, the tree and the units asked again, into FNEJECT.TXT; QEMU is
stopped and the second stick's image read on the host, the file compared. Each
answer is decoded here and judged by the interface's rules: AX the status, no
byte past what retlen says was written (the buffer is filled with A5h and 16
bytes past buflen are shown), and each structure's fields against the devices
QEMU was given.
"""

import argparse
import json
import os
import rdcukit
import re
import struct
import subprocess
import sys
import time
from types import SimpleNamespace

from fncall import USBTREE_NODE_BYTES as NODE
from fncall import check_completion, fncall_blocks, nodes_of

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
DEFAULT_API_MINOR = 13
sys.path.insert(0, HERE)
if __name__ != "__main__" or "--self-test" not in sys.argv:
    from hostrun import Qmp, SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files, get_file, make_stick  # noqa: E402
    from hostrun import screen_text, type_text, make_vol, get_vol, gen_data  # noqa: E402

# the calls of --calls: (label, fn, arg0, arg1, arg2, buflen, no buffer)
CALLS = [
    ("tree", 0x10, 0, 0, 0, 0x8000, 0),
    ("tree 155", 0x10, 0, 0, 0, 155, 0),
    ("tree nobuf", 0x10, 0, 0, 0, 0x8000, 1),
    ("hcs", 0x14, 0, 0, 0, 0x200, 0),
    ("hcs 31", 0x14, 0, 0, 0, 31, 0),
    ("input", 0x15, 0, 0, 0, 0x40, 0),
    ("input 5", 0x15, 0, 0, 0, 5, 0),
    ("input 0", 0x15, 0, 0, 0, 0, 0),
    ("disks", 0x20, 0, 0, 0, 0x1000, 0),
    ("disks 105", 0x20, 0, 0, 0, 105, 0),
    ("units", 0x22, 0, 0, 0, 0x400, 0),
    ("units 63", 0x22, 0, 0, 0, 63, 0),
    ("biosmap", 0x25, 0, 0, 0, 0x80, 0),
    ("biosmap 72", 0x25, 0, 0, 0, 72, 0),
    ("biosmap nobuf", 0x25, 0, 0, 0, 0x80, 1),
    ("raw 0", 0x21, 0, 0, 1, 0x200, 0),
    ("raw 4 into 1024", 0x21, 0, 0, 4, 0x400, 0),
    ("raw 511", 0x21, 0, 0, 1, 0x1FF, 0),
    ("raw past end", 0x21, 0, 0xFFFFFFF0, 1, 0x200, 0),
    ("raw no disk", 0x21, 9, 0, 1, 0x200, 0),
    ("raw count only", 0x21, 0, 0, 0x80000008, 0, 1),
    ("desc 1", 0x11, 1, 0, 0, 0x1000, 0),
    ("desc 2", 0x11, 2, 0, 0, 0x1000, 0),
    ("desc 3", 0x11, 3, 0, 0, 0x1000, 0),
    ("desc 1 short", 0x11, 1, 0, 0, 20, 0),
    ("desc 7F", 0x11, 0x7F, 0, 0, 0x1000, 0),
    ("desc hc", 0x11, 0x4000, 0, 0, 0x1000, 0),
    ("log", 0x30, 0, 0, 0, 0x4000, 0),
    ("log 256", 0x30, 0, 0, 0, 0x100, 0),
    ("log middle", 0x30, 0, 0, 0, 0x4000, 0),
    ("log 256 retry", 0x30, 0, 0, 0, 0x100, 0),
    ("log after", 0x30, 0, 0, 0, 0x4000, 0),
    ("log nobuf", 0x30, 0, 0, 0, 0x100, 1),
    ("eject 7F", 0x12, 0x7F, 0, 0, 0, 1),
    ("eject 1", 0x12, 1, 0, 0, 0, 1),
    ("tbtree", 0x13, 0, 0, 0, 0x40, 0),
    ("info", 0x01, 0, 0, 0, 0x6C, 0),
]
# the calls of --aside while the driver stands aside: each RDCU_E_AWAY
AWAY = ["10 0 0 0 8000", "14 0 0 0 200", "30 0 0 0 1000", "12 1 0 0 0 1"]


def judge_topology(tree, fail):
    hc, *devices = tree
    if not (hc["type"] == 1 and hc["id"] == 0x4000 and hc["hctype"] == 1 and hc["vid"] == 0x8086 and
            hc["parent"] == 0 and hc["port"] == 0 and hc["nports"] == 0 and hc["depth"] == 0 and hc["driver"] == 0):
        fail("tree: the first node is not the UHCI controller: %r" % hc)
    # The core hides the hub and reports its children's hub port under the controller.
    if sorted(n["driver"] for n in devices) != [2, 4]:
        fail("tree: expected a keyboard and a BOT storage device")
    if (len({n["id"] for n in devices}) != 2 or
            any(n["type"] != 2 or not 1 <= n["id"] <= 64 or n["parent"] != 0x4000 or
                n["depth"] != 1 or n["port"] != 1 for n in devices)):
        fail("tree: expected two device nodes with distinct IDs on port 1 under the controller")
    for n in devices:
        if n["driver"] == 4 and (n["luns"] != 1 or n["portstatus"] & 0x00800000):
            fail("tree: the stick's node: %r" % n)


def judge_calls(transcript, system, minor, res, fail):
    """FNCALL.TXT against the interface's rules and the machine"""
    check_completion("FNCALL.TXT", transcript, len(CALLS), fail)
    bl = fncall_blocks(transcript.splitlines())
    res = res.setdefault("calls", {})
    if len(bl) != len(CALLS):
        fail("FNCALL.TXT: %d answers for %d calls" % (len(bl), len(CALLS)))
    got = {}
    for row, b in zip(CALLS, bl):
        label, fn, a0, a1, a2, blen, nob = row
        f, g0, g1, g2, gl, ax, st, ret, data = b
        res[label] = dict(ax=ax, status=st, retlen=ret, bytes=len(data))
        if (f, g0, g1, g2, gl) != (fn, a0, a1, a2, blen):
            fail("%s: FNCALL was given %s" % (label, (f, g0, g1, g2, gl)))
        if ax != st:
            fail("%s: AX %04X is not the status %04X" % (label, ax, st))
        written = 0 if st != 0 else (ret & 0xFFFF if fn == 0x22 else ret)
        if fn == 0x21 and (a2 & 0x80000000):
            written = 0
        if any(x != 0xA5 for x in data[written:]):
            fail("%s: bytes written past the %d retlen gives" % (label, written))
        if len(data) != min(blen, 32768) + 16:
            fail("%s: %d bytes shown, not %d" % (label, len(data), min(blen, 32768) + 16))
            continue
        got[label] = b

    def want(label, cond, what):
        if label in got and not cond(got[label]):
            b = got[label]
            fail("%s: %s (AX=%04X retlen=%08X)" % (label, what, b[5], b[7]))

    ok = lambda b: b[6] == 0  # noqa: E731
    # SMALL names the bytes needed; the log, whose need is not fixed, gives 0
    small = lambda n: lambda b: b[6] == 4 and b[7] == n  # noqa: E731
    tree = []
    if "tree" in got:
        b = got["tree"]
        if ok(b) and b[7] == 3 * NODE and len(b[8]) >= b[7]:
            tree = nodes_of(b[8], b[7])
            judge_topology(tree, fail)
        else:
            fail("tree: expected three complete records in a successful reply")
    res["tree's nodes"] = [{k: (hex(v) if isinstance(v, int) and k in ("id", "parent", "portstatus") else v)
                            for k, v in n.items()} for n in tree]
    want("tree 155", small(3 * NODE), "not RDCU_E_SMALL with the bytes needed")
    want("tree nobuf", small(3 * NODE), "not RDCU_E_SMALL")
    want("hcs", lambda b: ok(b) and b[7] == 32 and b[8][0] == 1 and b[8][1] == 0 and b[8][11] == 0 and
         struct.unpack_from("<H", b[8], 6)[0] == 0x8086, "not one UHCI served, its node 0")
    want("hcs 31", small(32), "not RDCU_E_SMALL")
    want("input", lambda b: ok(b) and b[7] == 48 and b[8][0] == 1 and b[8][2] == 1 and b[8][14] == 1 and
         struct.unpack_from("<H", b[8], 4)[0] == 100, "not one keyboard, 100 percent")
    want("input 5", lambda b: ok(b) and b[7] == 5, "not 5 bytes")
    want("input 0", small(48), "not RDCU_E_SMALL")
    want("disks", lambda b: ok(b) and b[7] == 106 and b[8][1] == 3 and b[8][2] == 1 and
         struct.unpack_from("<I", b[8], 12)[0] == 512, "not one USB disk of 512-byte sectors")
    want("disks 105", small(106), "not RDCU_E_SMALL")
    want("units", lambda b: ok(b) and (b[7] & 0xFFFF) % 64 == 0 and (b[7] & 0xFFFF) > 0 and
         2 <= (b[7] >> 16) < 26, "retlen not the units' bytes and a first drive")
    want("units 63", small(262272), "not RDCU_E_SMALL")
    bm = got.get("biosmap")
    want("biosmap", lambda b: ok(b) and b[7] == 108, "not 108 bytes")
    if bm and bm[6] == 0:
        disk = list(bm[8][0:8])
        drives = struct.unpack_from("<8I", bm[8], 72)
        flags = struct.unpack_from("<H", bm[8], 104)[0]
        res["biosmap's disks, drives, flags"] = [disk, ["%08X" % d for d in drives], flags]
        if disk[1] != 1:
            fail("biosmap: BIOS disk 81h is not the driver's disk 0: %r" % disk)
        if system == "msdos622":
            if flags != 1 or not drives[1] & (1 << 3) or not drives[0] & (1 << 2):
                fail("biosmap: MS-DOS: the masks (C: from 80h, D: from 81h) or the flag not known")
        elif flags != 0:
            fail("biosmap: FreeDOS: the masks said known")
    want("biosmap 72", lambda b: ok(b) and b[7] == 72, "not 72 bytes")
    want("biosmap nobuf", small(108), "not RDCU_E_SMALL")
    want("raw 0", lambda b: ok(b) and b[7] == 512 and b[8][510] == 0x55 and b[8][511] == 0xAA, "not the MBR")
    want("raw 4 into 1024", lambda b: ok(b) and b[7] == 1024, "not 2 sectors")
    want("raw 511", small(512), "not RDCU_E_SMALL")
    want("raw past end", lambda b: b[6] == 3 and b[7] == 0, "not RDCU_E_IO")
    want("raw no disk", lambda b: b[6] == 2 and b[7] == 0, "not RDCU_E_NODEV")
    want("raw count only", lambda b: ok(b) and b[7] == 4096, "not 8 sectors counted")
    for i in (1, 2, 3):
        lab = "desc %d" % i
        want(lab, lambda b: (ok(b) and b[8][0] == 18 and b[8][2] == 18 and b[8][3] == 1 and
                             b[7] == 2 + 18 + 2 + (b[8][20] | b[8][21] << 8) + 2) or b[6] == 2,
             "not a device descriptor and its configuration, nor RDCU_E_NODEV")
    want("desc 1 short", small(58), "not RDCU_E_SMALL")
    want("desc 7F", lambda b: b[6] == 2, "not RDCU_E_NODEV")
    want("desc hc", lambda b: b[6] == 2, "not RDCU_E_NODEV")
    # A timer can evict the oldest line between calls. FNCALL prints the text
    # from RDCU_FN_LOG without RDCU_FN_LOGX's record positions, so compare the
    # first line's text as a proxy for identity in the bracketing full reads.
    brackets = [("log", "log 256", "log middle"), ("log middle", "log 256 retry", "log after")]
    snapshots = {}
    for label in ("log", "log 256", "log middle", "log 256 retry", "log after"):
        if label not in got:
            continue
        b = got[label]
        data = bytes(b[8][:b[7]])
        if not ok(b) or not 0 < b[7] <= b[4] or b"\r" in data or not data.endswith(b"\n"):
            fail("%s: not whole LF-only lines" % label)
        else:
            snapshots[label] = data
    compared = False
    for first, label, last in brackets:
        before, short, after = (snapshots.get(k) for k in (first, label, last))
        if before is None or short is None or after is None:
            continue
        if before.partition(b"\n")[0] != after.partition(b"\n")[0]:
            continue
        compared = True
        text = after.decode("ascii", "replace").split("\n")
        res["log's first and last lines"] = [text[0], text[-2]]
        if len(after) <= 100 or b"dos: " not in after:
            fail("%s: no text of the image's" % last)
        # Appended lines can increase the prefix between the two full reads.
        low = before[:before.rfind(b"\n", 0, 256) + 1]
        high = after[:after.rfind(b"\n", 0, 256) + 1]
        if not short.startswith(low) or not high.startswith(short):
            fail("%s: not the oldest whole LF-only lines in 256 bytes" % label)
    if not compared:
        fail("log 256: no short read bracketed by the same oldest line")
    want("log nobuf", small(0), "not RDCU_E_SMALL")
    want("eject 7F", lambda b: b[6] == 2, "not RDCU_E_NODEV")
    id1 = [n for n in tree if n["type"] == 2 and n["id"] == 1]
    if id1 and id1[0]["driver"] not in (4, 5):
        want("eject 1", lambda b: b[6] == 1, "device 1 is not storage: not RDCU_E_BADFN")
    want("tbtree", lambda b: b[6] == 2 and b[7] == 0, "not RDCU_E_NODEV (no Thunderbolt or USB4 host interface)")
    want("info", lambda b: ok(b) and b[7] == 108 and b[8][:2] == bytes((minor, 0)),
         "not version 0.%d" % minor)

class Fn:
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.run)
        os.makedirs(self.dir, exist_ok=True)
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = {"system": a.system, "mem": a.mem, "cpu": a.cpu, "events": [], "failures": [], "screens": {}}
        self.proc = None
        self.q = None
        self.t0 = None
        self.n = 0

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def event(self, what):
        e = {"host_s": round(time.time() - self.t0, 2), "what": what}
        self.res["events"].append(e)
        print("fnrun: %7.2f s: %s" % (e["host_s"], what))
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

    def cmd(self, text, label, timeout):
        """text typed; True once the prompt is back, False (recorded) at the timeout"""
        self.event("typed: " + text)
        type_text(self.q, text + "\n")
        t = time.time()
        back = False
        while time.time() - t < timeout:
            rows = [r for r in screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
            if time.time() - t > 2 and rows and rows[-1].endswith(">"):
                back = True
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.25)
        self.screen(label)
        if back:
            self.event("prompt back: " + label)
        else:
            self.fail("no prompt after %s within %d s" % (label, timeout))
        return back

    def start(self):
        a = self.a
        stick = os.path.join(self.dir, "stick.img")
        make_stick(stick, 32, True)
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-device", "piix3-usb-uhci,id=uhci",
               "-device", "usb-kbd,id=kbd,bus=uhci.0,port=1" + (",display=vga1" if a.aside else ""),
               "-drive", "if=none,id=stick,format=raw,file=%s" % stick,
               "-device", "usb-storage,id=stk,drive=stick,bus=uhci.0,port=2"]
        if a.calls:
            # the stick behind a hub, and a second stick given to QEMU unplugged
            i = cmd.index("usb-storage,id=stk,drive=stick,bus=uhci.0,port=2")
            cmd[i - 1:i + 1] = ["-device", "usb-hub,id=hub,bus=uhci.0,port=2",
                                "-device", "usb-storage,id=stk,drive=stick,bus=uhci.0,port=2.1"]
            cmd += ["-drive", "if=none,id=st2,format=raw,file=%s" % os.path.join(self.dir, "stick2.img")]
        if a.aside:
            # the USB keyboard given a display of its own, created before it, so that
            # QMP's keys reach the PS/2 keyboard: while the driver stands aside the USB
            # keyboard is not served
            i = cmd.index("piix3-usb-uhci,id=uhci") - 1
            cmd[i:i] = ["-device", "secondary-vga,id=vga1"]
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_cmd"] = cmd
        self.t0 = time.time()
        self.q = Qmp(a.port)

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

    def body(self):
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the boot")
            return
        self.event("prompt")
        time.sleep(3)
        self.screen("boot")
        if not self.a.aside:
            if not self.cmd("C:\\RDCU\\FNPAIR", "fninfo-pair", 60):
                return
            self.cmd("TYPE C:\\RDCU\\FNAGAIN.TXT", "fninfo-screen", 60)
            if self.a.calls:
                self.calls()
            return
        if not self.cmd("C:\\RDCU\\FNINFO > C:\\RDCU\\FNINFO.TXT", "fninfo-file", 60):
            return
        if not self.cmd("C:\\FREEDOS\\BIN\\JEMM386 LOAD NOEMS", "jemm-load", 60):
            return
        if not self.cmd("C:\\RDCU\\FNINFO > C:\\RDCU\\FNASIDE.TXT", "fninfo-aside", 60):
            return
        self.cmd("C:\\RDCU\\FNINFO", "fninfo-aside-screen", 60)
        if not self.cmd("C:\\FREEDOS\\BIN\\JEMM386 UNLOAD", "jemm-unload", 60):
            return
        self.cmd("C:\\RDCU\\FNINFO > C:\\RDCU\\FNAGAIN.TXT", "fninfo-again", 60)
        # the other functions while standing aside, in a second load of JEMM386 after
        # FNAGAIN: FNINFO's call in the HMA, at the free space INT 2Fh 4A01h gives,
        # was read to overwrite FreeDOS's buffer of its own output file after JEMM386's
        # unload once more files had been written before it
        if not self.cmd("C:\\FREEDOS\\BIN\\JEMM386 LOAD NOEMS", "jemm-load-2", 60):
            return
        for i, c in enumerate(AWAY):
            self.cmd("C:\\RDCU\\FNCALL %s %s C:\\RDCU\\FNAWAY.TXT" % (c, ">" if i == 0 else ">>"), "away-%d" % i, 60)
        self.cmd("C:\\FREEDOS\\BIN\\JEMM386 UNLOAD", "jemm-unload-2", 60)

    def calls(self):
        """--calls: every function of interface 0.3, then a stick stopped for its removal"""
        if not self.cmd("C:\\RDCU\\CALLS", "calls", 600):
            return
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", self.log()))
        self.event("the second stick plugged into the hub's port 2")
        self.q.cmd("device_add", driver="usb-storage", id="stk2", drive="st2", bus="uhci.0", port="2.2")
        t = time.time()
        got = []
        while time.time() - t < 60 and not got:
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log())[n0:]
            time.sleep(0.5)
        time.sleep(3)
        self.res["second stick's letters"] = got
        if not got:
            self.fail("the second stick was given no letter")
            return
        L = got[0]
        self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % L, "copy", 120)
        self.cmd("C:\\RDCU\\FNCALL E > C:\\RDCU\\FNEJECT.TXT", "eject-first", 120)
        self.cmd("C:\\RDCU\\FNCALL E 1 >> C:\\RDCU\\FNEJECT.TXT", "eject-second", 120)
        self.cmd("C:\\RDCU\\FNCALL 10 0 0 0 8000 >> C:\\RDCU\\FNEJECT.TXT", "tree-after", 120)
        self.cmd("C:\\RDCU\\FNCALL 22 0 0 0 400 >> C:\\RDCU\\FNEJECT.TXT", "units-after", 120)
        time.sleep(2)

    def judge_eject(self, transcript):
        """FNEJECT.TXT: the first storage device refused, the second stopped, its node marked"""
        check_completion("FNEJECT.TXT", transcript, 4, self.fail)
        lines = transcript.splitlines()
        text = "\n".join(lines)
        self.res["fneject"] = [ln for ln in lines if not ln.startswith("  ")]
        ej = re.findall(r"^EJECT: AX=([0-9A-F]{4}) status=([0-9A-F]{4}) retlen=([0-9A-F]{8})$", text, re.M)
        dv = re.findall(r"device=([0-9A-F]{4})$", text, re.M)
        if len(ej) != 2:
            self.fail("FNEJECT.TXT: %d ejects, not 2" % len(ej))
            return
        if ej[0][0] != "0008":
            self.fail("the stick the BIOS numbered: AX=%s, not RDCU_E_DENIED (0008)" % ej[0][0])
        if ej[1][0] != "0000":
            self.fail("the second stick: AX=%s, not RDCU_E_OK" % ej[1][0])
        bl = fncall_blocks(lines)
        if len(bl) != 2:
            self.fail("FNEJECT.TXT: %d answers after the ejects, not 2" % len(bl))
            return
        tree = nodes_of(bl[0][8], bl[0][7])
        marked = [n for n in tree if n["type"] == 2 and n["portstatus"] & 0x00800000]
        self.res["nodes marked safe to remove"] = ["%04X" % n["id"] for n in marked]
        if len(dv) == 2 and [("%04X" % n["id"]) for n in marked] != [dv[1]]:
            self.fail("after the eject: the nodes marked %r, not the second stick's %s" %
                      (["%04X" % n["id"] for n in marked], dv[1]))
        f, g0, g1, g2, gl, ax, st, ret, data = bl[1]
        units = [data[i * 64:(i + 1) * 64] for i in range((ret & 0xFFFF) // 64)] if st == 0 else []
        self.res["units after the eject: state bytes"] = ["%02X" % u[1] for u in units]

    def judge(self, name, lines, aside):
        """the answers against the interface's rules: serving, or standing aside"""
        text = "\n".join(lines)
        st = "02" if aside else "00"

        def want(label, pattern):
            m = re.search(pattern, text, re.M)
            if not m:
                self.fail("%s: %s: no line matching %s" % (name, label, pattern))
            return m
        if "FNINFO: done" not in text:
            self.fail("%s: no 'FNINFO: done'" % name)
        minor = self.a.api_minor
        # FNINFO seeds its block with FFFFh and EEEEEEEEh before each call.
        upper = ("AX=0009 status=FFFF retlen=%d" % 0xEEEEEEEE
                 if minor >= 9 else "AX=0001 status=0001 retlen=0")
        m = want("the id", r"^id=([0-9A-F]{2}) DX=%04X$" % minor)
        # the block as the installation check left it: while standing aside its state is
        # that of the last call or check, so it is read again after the call below
        b = want("the block", r"^block: version=%04X size=20 id=([0-9A-F]{2}) state=0[02] mouse=\+([0-9A-F]{4}) "
                 r"layout=0001 segment=([0-9A-F]{4}) reserved=00000000$" % minor)
        if m and b and m.group(1) != b.group(1):
            self.fail("%s: the block's id %s is not the answer's %s" % (name, b.group(1), m.group(1)))
        if m and int(m.group(1), 16) < 0xC0:
            self.fail("%s: the id %s is below C0h" % (name, m.group(1)))
        want("INFO 108", r"^INFO 108: AX=0000 status=0000 retlen=108$")
        want("INFO's first line", r"^version=%04X state=%s first drive=[C-Z] contract=%08X$" % (minor, st, self.contract))
        want("the block's state after the call", r"^block state after the call=%s$" % st)
        # the hub of --calls is not among them: the core presents no hub (record 0002, section 4.47)
        want("the controller counted", r"^controllers served=1 left=0 devices=2 disks=1 units=[1-9]$")
        want("the keyboard counted", r"^keyboards=1 pointers=0 CD drives=0$")
        want("the build", r"^build='RDCUDOS \d+(\.\d+){3}'$")
        want("the call at a segment's end", r"^WRAP: AX=0000 status=0000 retlen=108 same=1 low=1$")
        # in the HMA (DOS=HIGH): MS-DOS gives its free space by INT 2Fh 4A01h; where a DOS
        # does not, the line says none and nothing is judged
        h = re.search(r"^HMA: (none|at ([0-9A-F]{4}):FFF0 AX=(.*))$", text, re.M)
        if not h:
            self.fail("%s: no HMA line" % name)
        elif h.group(1) == "none":
            self.res.setdefault("notes", []).append("%s: no free HMA space reported" % name)
            if self.a.system == "msdos622":
                self.fail("%s: MS-DOS 6.22 with DOS=HIGH reported no free HMA space" % name)
        else:
            if h.group(3) != "0000 status=0000 retlen=108 same=1":
                self.fail("%s: the call in the HMA: AX=%s" % (name, h.group(3)))
            self.res.setdefault("hma_checks", {})[name] = [
                bool(want("HMA code %04Xh" % fn, r"^HMA %04Xh: %s$" % (fn, upper)))
                for fn in range(0xA0, 0xB0)
            ]
        if not self.a.aside:
            edge = want("result of HMA edge allocation", r"^(FFFF:FFE0: .*|HMA edge: unavailable)$")
            if edge and edge.group(1).startswith("FFFF:"):
                result = bool(want("INFO at the HMA edge",
                                   r"^FFFF:FFE0: AX=0000 status=0000 retlen=108$"))
            elif edge:
                result = "allocation unavailable"
                if self.a.system == "msdos622":
                    self.fail("%s: MS-DOS 6.22 with DOS=HIGH did not cover FFFF:FFE0" % name)
            else:
                result = False
            self.res.setdefault("hma_edge", {})[name] = result
        want("INFO 4", r"^INFO 4: AX=0000 status=0000 retlen=4 bytes: %02X 00 %s [0-9A-F]{2} EE EE $" %
             (minor, st))
        want("INFO 0", r"^INFO 0: AX=0004 status=0004 retlen=108$")
        if aside:
            want("code 0013h", r"^code 0013h: AX=0007 status=0007 retlen=0$")
            want("CDREQ", r"^CDREQ: AX=0007 status=0007 retlen=0 header status=0000$")
        else:
            want("code 0013h", r"^code 0013h: AX=0002 status=0002 retlen=0$")
            want("CDREQ", r"^CDREQ: AX=0000 status=0000 retlen=0 header status=8102$")
        want("AL 02h", r"^AL 02h: AX=FFFF$")
        if aside and minor >= 10:
            want("serial PORTS", r"^PORTS: AX=0007 status=0007 retlen=0$")
            want("serial RATE", r"^RATE: AX=0007 status=0007 retlen=0$")
        elif minor >= 10:
            want("serial PORTS", r"^PORTS: AX=0000 status=0000 retlen=(0|32|64)$")
            want("serial RATE", r"^RATE: (AX=0000 status=0000 retlen=[1-9][0-9]*|AX=0002 status=0002 retlen=0)$")
        else:
            for label in ("PORTS", "RATE"):
                want("serial " + label, r"^%s: AX=0001 status=0001 retlen=0$" % label)
        # Discovery answers on the installation's own ID. This slice publishes no
        # staging segment, so a leg expects DX zero unless it allocates staging.
        if minor < 12:
            stage = "0000"
        elif getattr(self.a, "staging", False):
            stage = r"(?!0000)[0-9A-F]{4}"
        else:
            stage = "0000"
        own = m.group(1) if m else r"[0-9A-F]{2}"
        discovery = own + "FF 4452 5543 " if minor >= 12 else "FFFF 0000 0000 "
        want("staging discovery", "^AL 04h: " + discovery + stage + "$")
        for fn in range(0x82, 0x90):
            if fn == 0x83 and minor >= 12:
                want("XFER outside staging",
                     r"^code 0083h: AX=0009 status=FFFF retlen=4008636142$")
            else:
                st = 7 if aside and 8 < minor < 12 and fn != 0x82 else 1
                want("serial reserved %04Xh" % fn,
                     r"^code %04Xh: AX=%04X status=%04X retlen=0$" % (fn, st, st))
        if getattr(self, "serial_d4", False):
            want("D4 staging discovery refused", r"^D4 AL 04h: FFFF 0000 0000 0000$")
            for fn in range(0x80, 0x90 if minor == 8 or minor >= 12 else 0x83):
                want("D4 code %04Xh" % fn, r"^D4 code %04Xh: AX=0001 status=0001 retlen=0$" % fn)
        generic = []
        for fn in range(0xA0, 0xB0):
            status = (7 if aside else 9) if minor >= 9 and fn < 0xAA else 1
            generic.append(want("generic code %04Xh" % fn,
                                r"^code %04Xh: AX=%04X status=%04X retlen=0$" % (fn, status, status)))
        generic.append(want("request past end of HMA", r"^FFFF:FFE1: AX=0009$"))
        self.res.setdefault("generic_checks", {})[name] = [bool(match) for match in generic]
        if self.a.mem == "vcpi" or "UMB at " in text:
            umb = [
                want("allocated UMB", r"^UMB at [C-E][0-9A-F]{3}$"),
                want("INFO in UMB", r"^UMB INFO: AX=0000 status=0000 retlen=108$"),
                want("CDREQ in UMB", r"^UMB CDREQ: AX=%s status=%s retlen=0 header status=%s$" %
                     (("0007", "0007", "0000") if aside else ("0000", "0000", "8102"))),
            ]
            for fn in range(0xA0, 0xB0):
                umb.append(want("UMB code %04Xh" % fn, r"^UMB %04Xh: %s$" % (fn, upper)))
            self.res.setdefault("umb_checks", {})[name] = [bool(match) for match in umb]
        else:
            want("no UMB", r"^UMB: none$")

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        com = os.path.join(self.dir, "FNINFO.COM")
        edge = [] if a.aside else ["-DFNINFO_HMA_EDGE"]
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", *edge,
                               "-I" + os.path.join(REPO, "src", "include") + os.sep, "-o", com,
                               os.path.join(HERE, "fninfo.asm")])
        fc = os.path.join(self.dir, "FNCALL.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin",
                               "-I" + os.path.join(REPO, "src", "include") + os.sep, "-o", fc,
                               os.path.join(HERE, "fncall.asm")])
        extra = {"/RDCU/FNCALL.COM": open(fc, "rb").read()}
        if not a.aside:
            bat = ["@ECHO OFF",
                   "C:\\RDCU\\FNINFO > C:\\RDCU\\FNINFO.TXT",
                   "IF ERRORLEVEL 2 GOTO REUSE",
                   "C:\\RDCU\\FNINFO > C:\\RDCU\\FNAGAIN.TXT",
                   "GOTO END",
                   ":REUSE",
                   "C:\\RDCU\\FNINFO /R > C:\\RDCU\\FNAGAIN.TXT",
                   ":END"]
            extra["/RDCU/FNPAIR.BAT"] = ("\r\n".join(bat) + "\r\n").encode("ascii")
        if a.calls:
            bat = ["@ECHO OFF"]
            for i, (label, fn, a0, a1, a2, blen, nob) in enumerate(CALLS):
                bat.append("C:\\RDCU\\FNCALL %X %X %X %X %X%s %s C:\\RDCU\\FNCALL.TXT" %
                           (fn, a0, a1, a2, blen, " 1" if nob else "", ">" if i == 0 else ">>"))
            extra.update({"/RDCU/CALLS.BAT": ("\r\n".join(bat) + "\r\n").encode("ascii"),
                          "/RDCU/F64K.BIN": gen_data(65536, 12)})
            make_vol(os.path.join(self.dir, "stick2.img"), 32, False,
                     {"SECOND.TXT": b"RDCU stick: the second\r\n"}, "RDCUSECND")
        with open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb") as image:
            core = image.read()
        self.contract = int.from_bytes(core[44:48], "little")
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": core,
                 "/RDCU/FNINFO.COM": open(com, "rb").read(),
                 "/" + SYSTEMS[a.system]["config"]: config_sys(a.system, a.mem).encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        if a.cdhigh:
            files["/RDCU/RDCUCD.SYS"] = open(os.path.join(a.driver, "RDCUCD.SYS"), "rb").read()
            files["/" + SYSTEMS[a.system]["config"]] += b"DEVICEHIGH=C:\\RDCU\\RDCUCD.SYS\r\n"
            boot = "/" + SYSTEMS[a.system]["autoexec"]
            marker = ("ECHO " + MARK).encode("ascii")
            files[boot] = files[boot].replace(
                marker, b"C:\\DOS\\MSCDEX.EXE /D:RDCUCD01 > C:\\RDCU\\MSCDEX.TXT\r\n" + marker)
        wapi = os.path.join(a.driver, "RDCUWAPI.COM")
        self.serial_d4 = os.path.isfile(wapi)
        if self.serial_d4:
            with open(wapi, "rb") as program:
                files["/RDCU/RDCUWAPI.COM"] = program.read()
            boot = "/" + SYSTEMS[a.system]["autoexec"]
            marker = ("ECHO " + MARK).encode("ascii")
            files[boot] = files[boot].replace(marker, b"C:\\RDCU\\RDCUWAPI.COM\r\n" + marker)
        files.update(extra)
        put_files(self.disk, files)
        try:
            self.start()
            self.body()
        finally:
            self.stop()
            log = self.log().split("\n")
            self.res["interface_lines"] = [ln.rstrip() for ln in log if "interface" in ln]
            self.res["init"] = [ln.rstrip() for ln in log if "core: init:" in ln]
            runs = [("FNINFO.TXT", False)]
            if a.aside:
                runs.append(("FNASIDE.TXT", True))
            runs.append(("FNAGAIN.TXT", False))
            for name, aside in runs:
                out = get_file(self.disk, "/RDCU/" + name)
                lines = out.decode("ascii", "replace").replace("\r\n", "\n").split("\n") if out else []
                self.res[name.lower()] = lines
                if lines:
                    self.judge(name, lines, aside)
                else:
                    self.fail("no " + name)
            if a.aside:
                out = get_file(self.disk, "/RDCU/FNAWAY.TXT")
                transcript = (out or b"").decode("ascii", "replace")
                check_completion("FNAWAY.TXT", transcript, len(AWAY), self.fail)
                bl = fncall_blocks(transcript.splitlines())
                self.res["fnaway"] = [dict(fn="%04X" % b[0], ax="%04X" % b[5], retlen=b[7]) for b in bl]
                if len(bl) != len(AWAY):
                    self.fail("FNAWAY.TXT: %d answers for %d calls" % (len(bl), len(AWAY)))
                for b in bl:
                    if b[5] != 7 or b[6] != 7 or b[7] != 0 or any(x != 0xA5 for x in b[8]):
                        self.fail("standing aside: function %04X answered AX=%04X retlen=%d, or wrote" %
                                  (b[0], b[5], b[7]))
            if a.calls:
                for name, fn in (("FNCALL.TXT", lambda text: judge_calls(text, a.system, a.api_minor, self.res, self.fail)),
                                 ("FNEJECT.TXT", self.judge_eject)):
                    out = get_file(self.disk, "/RDCU/" + name)
                    if out:
                        fn(out.decode("ascii", "replace"))
                    else:
                        self.fail("no " + name)
                back = get_vol(os.path.join(self.dir, "stick2.img"), "F64K.BIN")
                self.res["the file on the second stick, read on the host"] = \
                    "the same 65,536 bytes" if back == gen_data(65536, 12) else "absent" if back is None else \
                    "different (%d bytes)" % len(back)
                if back != gen_data(65536, 12):
                    self.fail("the file on the second stick read on the host is not the one copied")
            mem = get_file(self.disk, "/RDCU/MEMC.TXT")
            self.res["memc"] = [ln for ln in (mem or b"").decode("ascii", "replace").replace("\r\n", "\n").split("\n")
                                if "RDCU" in ln.upper()]
            if a.cdhigh:
                mscdex = get_file(self.disk, "/RDCU/MSCDEX.TXT")
                self.res["mscdex"] = (mscdex or b"").decode("ascii", "replace").splitlines()
                high = any(re.match(r"^\s*RDCUCD\s+.*?\s+0\s+\(0K\)\s+[1-9][0-9,]*\s+\(", ln)
                           for ln in self.res["memc"])
                mounted = any(re.search(r"Drive [A-Z]:.*RDCUCD01", ln, re.I)
                              for ln in self.res["mscdex"])
                self.res["cdhigh_checks"] = [high, mounted]
                if not high or not mounted:
                    self.fail("RDCUCD.SYS did not load high and register with MSCDEX")
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def call_fixture(minor):
    # Status, lengths and topology from an MS-DOS UHCI run. The result records
    # decoded fields, so build the hex dumps (including untouched guard bytes).
    replies = {
        'tree': (0, 468),
        'tree 155': (4, 3 * NODE),
        'tree nobuf': (4, 3 * NODE),
        'hcs': (0, 32),
        'hcs 31': (4, 32),
        'input': (0, 48),
        'input 5': (0, 5),
        'input 0': (4, 48),
        'disks': (0, 106),
        'disks 105': (4, 106),
        'units': (0, 262272),
        'units 63': (4, 262272),
        'biosmap': (0, 108),
        'biosmap 72': (0, 72),
        'biosmap nobuf': (4, 108),
        'raw 0': (0, 512),
        'raw 4 into 1024': (0, 1024),
        'raw 511': (4, 512),
        'raw past end': (3, 0),
        'raw no disk': (2, 0),
        'raw count only': (0, 4096),
        'desc 1': (0, 58),
        'desc 2': (0, 56),
        'desc 3': (2, 0),
        'desc 1 short': (4, 58),
        'desc 7F': (2, 0),
        'desc hc': (2, 0),
        'log': (0, 492),
        'log 256': (0, 244),
        'log nobuf': (4, 0),
        'eject 7F': (2, 0),
        'eject 1': (1, 0),
        'tbtree': (2, 0),
        'info': (0, 108),
    }
    tree = bytearray(3 * NODE)
    nodes = [
        (1, 0, 0, 0, 16384, 0, 32902, 28704, 0, 1, 0, 0),
        (2, 1, 1, 1, 1, 16384, 1575, 1, 2, 1, 33554443, 0),
        (2, 1, 1, 1, 2, 16384, 18164, 1, 4, 1, 33554443, 1),
    ]
    for i, (type_, depth, speed, port, id_, parent, vid, pid, kind, hc, portstatus, luns) in enumerate(nodes):
        off = i * NODE
        struct.pack_into("<4B4H", tree, off, type_, depth, speed, port, id_, parent, vid, pid)
        struct.pack_into("<BB", tree, off + 21, kind, hc)
        struct.pack_into("<I", tree, off + 28, portstatus)
        tree[off + 49] = luns
    # The first lines from the same run, including the first that does not fit.
    log = (
        b'core: init: entered by the raw switch, time stamp counter 3195433 kHz (calibration: 2 readings, the last two 7 per mille apart); pool 3932160 bytes at linear 80108000, physical 01108000\n'
        b'dos: mixer: 0 settings record(s) from C:\\RDCU\\RDCUSND.VOL\n'
        b'dos: blk: the control block at linear 00005670 (segment 02a3, offset 2c40), DOS 6.22, first drive E:, units asked 2 (the default, growing)\n'
        b'shell: entry 0: longest call so far 87726112 ticks, 27453 us\n'
        b'RDCUDOS: XMS driver version 3.00, revision 3.10\n'
    )
    assert len(log) > 256 and log[243:244] == b"\n" and b"\n" not in log[244:256]
    payloads = {
        "tree": tree,
        "hcs": bytes.fromhex("01 00 00 00 00 00 86 80"),
        "input": bytes.fromhex("01 00 01 00 64 00 00 00 00 00 00 00 00 00 01"),
        "disks": bytes.fromhex("00 03 01") + bytes(9) + struct.pack("<I", 512),
        "biosmap": b"\0\1" + bytes(70) + struct.pack("<8IH", 4, 8, 0, 0, 0, 0, 0, 0, 1),
        "raw 0": bytes(510) + b"\x55\xAA",
        "log": log, "log 256": log[:244], "info": bytes((minor, 0)),
    }
    for i, size in ((1, 58), (2, 56)):
        payloads["desc %d" % i] = b"\x12\0\x12\1" + bytes(16) + bytes([size - 24])
    blocks = {}
    for label, fn, a0, a1, a2, blen, nob in CALLS:
        key = "log" if label in ("log middle", "log after") else label.removesuffix(" retry")
        st, ret = replies[key]
        data = bytearray(b"\xA5" * (min(blen, 32768) + 16))
        if st == 0 and not nob:
            n = ret & 0xFFFF if fn == 0x22 else ret
            data[:n] = payloads.get(key, b"").ljust(n, b"\0")
        blocks[label] = [fn, a0, a1, a2, blen, st, st, ret, data]
    return blocks


def assemble_fncall(nasm):
    from pathlib import Path
    from tempfile import TemporaryDirectory

    with TemporaryDirectory() as tmp:
        com = Path(tmp) / "FNCALL.COM"
        subprocess.check_call([nasm or rdcukit.nasm(), "-f", "bin", "-I" + os.path.join(REPO, "src", "include") + os.sep,
                               "-o", str(com), os.path.join(HERE, "fncall.asm")])
        return com.read_bytes()


def probe_fncall(program, installed):
    sys.path.insert(0, os.path.join(REPO, "tests", "boot"))
    import rm386

    cpu = rm386.CPU()
    cpu.limit = 10000
    cpu.ip = 0x100
    cpu.r[rm386.SP] = 0xFFFE
    cpu.mem[0x81:0x84] = b" 1\r"
    cpu.mem[cpu.ip:cpu.ip + len(program)] = program
    # Emulate only discovery and one successful empty reply (rdcuapi.inc).
    cpu.mem[0x50:0x54] = b"RDCB"

    def multiplex(c):
        if installed and c.get(rm386.AX, 16) == 0xC000:
            c.put(rm386.AX, 16, 0xC0FF)
            c.put(rm386.BX, 16, 0x4452)
            c.put(rm386.CX, 16, 0x5543)
            c.put(rm386.DI, 16, 0x50)
        elif installed and c.get(rm386.AX, 16) == 0xC001:
            req = c.get(rm386.BX, 16)
            c.wr(rm386.ES, req + 2, 16, 0)
            c.wr(rm386.ES, req + 20, 32, 0)
            c.put(rm386.AX, 16, 0)

    cpu.ints[0x2F] = multiplex
    output = bytearray()

    def dos(c):
        ax = c.get(rm386.AX, 16)
        if ax >> 8 == 0x4C:
            raise rm386.Stop("DOS exit", ax & 0xFF)
        if ax >> 8 != 0x40 or c.get(rm386.BX, 16) != 1:
            raise ValueError("unexpected DOS call %04X" % ax)
        dx, count = c.get(rm386.DX, 16), c.get(rm386.CX, 16)
        output.extend(c.mem[c.lin(rm386.DS, dx):c.lin(rm386.DS, dx) + count])
        c.put(rm386.AX, 16, count)
        c.cf = 0

    cpu.ints[0x21] = dos
    try:
        cpu.run()
    except rm386.Stop as stop:
        return stop.why, stop.value, bytes(output)


def fninfo_example(minor):
    """Construct a serving FNINFO transcript for either build profile."""
    lines = f"""id=C0 DX={minor:04X}
block: version={minor:04X} size=20 id=C0 state=00 mouse=+0120 layout=0001 segment=0800 reserved=00000000
INFO 108: AX=0000 status=0000 retlen=108
version={minor:04X} state=00 first drive=E contract=0000002D
block state after the call=00
controllers served=1 left=0 devices=2 disks=1 units=2
keyboards=1 pointers=0 CD drives=0
build='RDCUDOS 0.1.0.0'
WRAP: AX=0000 status=0000 retlen=108 same=1 low=1
HMA: at FFFF:FFF0 AX=0000 status=0000 retlen=108 same=1
FFFF:FFE0: AX=0000 status=0000 retlen=108
INFO 4: AX=0000 status=0000 retlen=4 bytes: {minor:02X} 00 00 45 EE EE\x20
INFO 0: AX=0004 status=0004 retlen=108
code 0013h: AX=0002 status=0002 retlen=0
CDREQ: AX=0000 status=0000 retlen=0 header status=8102
AL 02h: AX=FFFF
AL 04h: C0FF 4452 5543 0000
FFFF:FFE1: AX=0009
UMB at C800
UMB INFO: AX=0000 status=0000 retlen=108
UMB CDREQ: AX=0000 status=0000 retlen=0 header status=8102""".splitlines()
    if minor == 8:
        lines = [line.replace("C0FF 4452 5543", "FFFF 0000 0000") for line in lines]
        lines.extend(label + ": AX=0001 status=0001 retlen=0" for label in ("PORTS", "RATE"))
    else:
        lines.extend(("PORTS: AX=0000 status=0000 retlen=64", "RATE: AX=0000 status=0000 retlen=9600"))
    lines.append("D4 AL 04h: FFFF 0000 0000 0000")
    for fn in range(0x80, 0x90):
        lines.append("D4 code %04Xh: AX=0001 status=0001 retlen=0" % fn)
    for fn in range(0x82, 0x90):
        lines.append("code 0083h: AX=0009 status=FFFF retlen=4008636142" if fn == 0x83 and minor >= 12
                     else "code %04Xh: AX=0001 status=0001 retlen=0" % fn)
    for fn in range(0xA0, 0xB0):
        status = "0009" if minor >= 9 and fn < 0xAA else "0001"
        lines.append("code %04Xh: AX=%s status=%s retlen=0" % (fn, status, status))
        for region in ("UMB", "HMA"):
            reply = ("AX=0009 status=FFFF retlen=4008636142" if minor >= 9
                     else "AX=0001 status=0001 retlen=0")
            lines.append("%s %04Xh: %s" % (region, fn, reply))
    return lines + ["FNINFO: done"]


def self_test(nasm):
    wrong = []
    count = 0

    def check(label, change=None, missing=None, truncated=False, failure=None,
              minor=8, reply_minor=8):
        nonlocal count
        count += 1
        blocks = call_fixture(reply_minor)
        if change:
            change(blocks)
        lines = []
        for key, (*header, data) in blocks.items():
            lines.append("FN %04X %08X %08X %08X %08X: AX=%04X status=%04X retlen=%08X" % tuple(header))
            lines.extend("  %04X: %s" % (i, " ".join("%02X" % b for b in data[i:i + 32]))
                         for i in range(0, len(data), 32))
            if key != missing:
                lines.append("FNCALL: done")
        bad = []
        transcript = "\r\n".join(lines) + ("" if truncated else "\r\n")
        judge_calls(transcript, "msdos622", minor, {}, bad.append)
        if (failure is None and bad) or (failure is not None and not any(ln.startswith(failure) for ln in bad)):
            wrong.append((label, bad))

    def empty_tree(blocks):
        tree = blocks["tree"]
        tree[7] = 0
        tree[8][:3 * NODE] = b"\xA5" * (3 * NODE)

    check("UHCI 0.8")
    check("UHCI 0.13", minor=DEFAULT_API_MINOR, reply_minor=DEFAULT_API_MINOR)
    check("0.8 INFO with 0.13 selected", minor=DEFAULT_API_MINOR, failure="info: not version 0.13")
    check("empty successful tree", empty_tree, failure="tree: expected three complete records")
    check("non-device storage row", lambda b: b["tree"][8].__setitem__(2 * NODE, 4), failure="tree: expected two device nodes")
    check("missing completion marker", missing="info", failure="FNCALL.TXT: expected one")
    check("completion marker without CRLF", truncated=True, failure="FNCALL.TXT: expected one")
    check("short log with CR", lambda b: b["log 256"][8].__setitem__(1, 13), failure="log 256:")
    def short_log(blocks):
        short = blocks["log 256"]
        n = short[8].index(10) + 1
        short[8][n:short[7]] = b"\xA5" * (short[7] - n)
        short[7] = n

    check("short log leaving a whole line out", short_log, failure="log 256:")
    check("short log with wrong earlier text",
          lambda b: b["log 256"][8].__setitem__(b["log 256"][8].index(10) + 1, ord("X")), failure="log 256:")
    for label in ("log 256", "log 256 retry"):
        check(label + " alone has a corrupt first line",
              lambda b: b[label][8].__setitem__(0, ord("X")), failure=label + ":")

    def log_evicted(blocks, twice=False, same_first=False):
        full = blocks["log"]
        original = bytes(full[8][:full[7]])
        first, lf, after = original.partition(b"\n")

        def reply(label, data):
            block = blocks[label]
            block[7] = len(data)
            block[8][:] = data.ljust(len(block[8]), b"\xA5")

        if same_first:
            reply("log", first + lf + b"dos: earlier record\n" + original)
            after = original
        reply("log 256", after[:after.rfind(b"\n", 0, 256) + 1])
        reply("log middle", after)
        if twice:
            after = after.partition(b"\n")[2]
        reply("log 256 retry", after[:after.rfind(b"\n", 0, 256) + 1])
        reply("log after", after)

    check("oldest log line evicted before the short call", log_evicted)
    check("oldest log line evicted in both pairs", lambda b: log_evicted(b, twice=True),
          failure="log 256: no short read bracketed")
    # Without record positions, the first bracket mistakes the repeated line
    # for the same record and rejects a valid short read after the eviction.
    check("eviction leaves identical oldest line text", lambda b: log_evicted(b, same_first=True),
          failure="log 256: not the oldest whole LF-only lines in 256 bytes")

    def check_fninfo(label, changed_line=None, old_reply=None, failure=None, minor=DEFAULT_API_MINOR):
        nonlocal count
        count += 1
        lines = fninfo_example(minor)
        if changed_line is not None:
            assert changed_line in lines
            lines[lines.index(changed_line)] = old_reply
        bad = []
        run = SimpleNamespace(a=SimpleNamespace(system="msdos622", mem="vcpi", aside=False,
                                               api_minor=minor),
                              contract=0x2D, res={}, fail=bad.append, serial_d4=True)
        Fn.judge(run, "FNINFO.TXT", lines, False)
        if failure is None:
            expected = {"generic_checks": [True] * 17, "umb_checks": [True] * 19,
                        "hma_checks": [True] * 16, "hma_edge": True}
            for key, result in expected.items():
                if run.res.get(key) != {"FNINFO.TXT": result}:
                    bad.append("%s: %r" % (key, run.res.get(key)))
        if (failure is None and bad) or (failure is not None and
                                         (len(bad) != 1 or not bad[0].startswith(failure))):
            wrong.append((label, bad))

    check_fninfo("default 0.13 FNINFO")
    check_fninfo("comparison 0.8 FNINFO", minor=8)
    for label, reply in (("wrong staging multiplex ID", "C1FF 4452 5543 0000"),
                         ("unexpected staging segment", "C0FF 4452 5543 3100")):
        check_fninfo(label, "AL 04h: C0FF 4452 5543 0000", "AL 04h: " + reply,
                     "FNINFO.TXT: staging discovery:")
    check_fninfo("0.8 serves XFER",
                 "code 0083h: AX=0001 status=0001 retlen=0",
                 "code 0083h: AX=0009 status=FFFF retlen=4008636142",
                 "FNINFO.TXT: serial reserved 0083h:", minor=8)
    check_fninfo("D4 serves XFER",
                 "D4 code 0083h: AX=0001 status=0001 retlen=0",
                 "D4 code 0083h: AX=0000 status=0000 retlen=96",
                 "FNINFO.TXT: D4 code 0083h:")
    check_fninfo("D4 discovers staging",
                 "D4 AL 04h: FFFF 0000 0000 0000",
                 "D4 AL 04h: D4FF 4452 5543 3100",
                 "FNINFO.TXT: D4 staging discovery refused:")
    check_fninfo("0.8 conventional answer",
                 "code 00A0h: AX=0009 status=0009 retlen=0",
                 "code 00A0h: AX=0001 status=0001 retlen=0",
                 "FNINFO.TXT: generic code 00A0h:")
    for region in ("UMB", "HMA"):
        check_fninfo("0.8 %s answer" % region,
                     "%s 00A0h: AX=0009 status=FFFF retlen=4008636142" % region,
                     "%s 00A0h: AX=0001 status=0001 retlen=0" % region,
                     "FNINFO.TXT: %s code 00A0h:" % region)

    count += 2
    program = assemble_fncall(nasm)
    reason, status, out = probe_fncall(program, True)
    bad = []
    check_completion("FNCALL.COM", out.decode("ascii"), 1, bad.append)
    if (reason, status) != ("DOS exit", 0) or bad:
        wrong.append(("assembled call completion", (reason, status, bad)))
    result = probe_fncall(program, False)
    if result != ("DOS exit", 1, b"FNCALL: no driver\r\n"):
        wrong.append(("no driver diagnostic and exit status", result))
    for label, bad in wrong:
        print("fnrun self-test: wrong answer for %s: %r" % (label, bad))
    print("fnrun self-test: %d cases, %d wrong" % (count, len(wrong)))
    return 1 if wrong else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true", help="judge written answers without a guest")
    ap.add_argument("--base")
    ap.add_argument("--system", choices=["msdos622", "fd14"])
    ap.add_argument("--mem", choices=["raw", "vcpi"])
    ap.add_argument("--driver")
    ap.add_argument("--api-minor", type=int, choices=(8, 9, 10, 11, 12, 13), default=DEFAULT_API_MINOR, help="use 8 for a flag-off build")
    ap.add_argument("--run")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4840)
    ap.add_argument("--nasm", default="")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--aside", action="store_true", help="FreeDOS: JEMM386 loaded at the prompt, the driver standing aside")
    ap.add_argument("--calls", action="store_true", help="every function of interface 0.3, and a stick stopped (record 0007, section 12)")
    ap.add_argument("--cdhigh", action="store_true", help="MS-DOS VCPI: load RDCUCD.SYS high and run MSCDEX")
    a = ap.parse_args()
    if a.self_test:
        sys.exit(self_test(a.nasm))
    if not (a.base and a.system and a.mem and a.driver and a.run):
        ap.error("--base, --system, --mem, --driver and --run are required")
    if a.cdhigh and (a.system != "msdos622" or a.mem != "vcpi"):
        ap.error("--cdhigh requires --system msdos622 --mem vcpi")
    r = Fn(a)
    r.go()
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
