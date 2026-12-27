#!/usr/bin/env python3
"""toolmore.py - more readings of the DOS tool, RDCUTRDO.EXE, in QEMU (design record 0012,
section 11, readings 4 and 6), each on a machine or with a program of its own.

Test code, not a driver of this project. It is toolrun.py's reading (beside this file) with
another machine, other files and another judgement. Every path is an argument; nothing here
names a machine. Python 3 with pyfatfs.

    python toolmore.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        --nasm EXE --mode rehook|swallow|hide|chk2ft|usbboot|group [--hc uhci|ohci|ehci|xhci]
        [--ours S] [--image FILE] [--want-log RE] [--not-log RE]
        [--want-h RE] [--not-h RE] [--expect-lost] [--expect-hang] [--qemu EXE] [--port N]
        [--cpu MODEL]

--mode:
  rehook   SAVE2F.SYS (save2f.asm) loaded before the driver keeps the INT 2Fh vector, and
           TOOLHOOK P (toolhook.asm) puts it back: the tool run at once, which waits for the
           driver to hook INT 2Fh again, then the status, /T and /H, and TOOLHOOK P and the
           tool again. --expect-lost: a driver that does not hook it again, the measure
  swallow  toolrun.py's HOOK2F.COM, which keeps the driver's id to itself and passes the
           other calls on: the tool says the interface does not answer, and after more than
           64 ticks DOS's own calls of INT 2Fh still end (an INT 2Fh call made, a program
           run). --expect-hang: a driver that hooks INT 2Fh again there, the measure
  hide     as swallow, by TOOLHOOK 4: the installation check and AX 1600h answered by the
           program, every other call passed on to the driver
  chk2ft   CHK2FT.COM (chk2ft.asm): the driver's check, its own lines, case by case
  usbboot  DOS started from a USB disk on the same controller, no IDE disk: /H; /E of the
           disk DOS started from and of the stick the BIOS numbered, refused; /E of a second
           stick, stopped; then with that stick plugged in again and TOOLHOOK 1 to 3 (INT
           21h 3305h failing; naming E:, the driver's letter; RDCU_FN_BIOSMAP failing) /E
           refused, and with TOOLHOOK 0 made
  group    ICH9's EHCI at 00:1d.7 with its three UHCI companions at 00:1d.0 to 00:1d.2 beside a
           qemu-xhci at 00:04.0, a stick on the EHCI and a keyboard on the xHCI; this driver
           with switches from --ours: the tool's
           status, /T, /H and /U (record 0008, section 7, case 4). The four
           selection cases below have built-in checks for the log, status and /H:
             /NOHC:00:1d.0
             /NOHC:00:1D.7
             /hc:00:1d.1
             /HC:00:1d.7 /HC:00:04.0

Every mode: --want-log and --not-log, regular expressions the driver's log must and must not
match; --want-h and --not-h, the same for the tool's /H (each may be given again).
"""

import argparse
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import toolrun as T  # noqa: E402
from hostrun import get_vol, gen_data  # noqa: E402


def nasm(a, name, out):
    subprocess.check_call([a.nasm, "-f", "bin", "-I", os.path.join(T.REPO, "src", "dos") + os.sep, "-o", out, os.path.join(HERE, name)])
    with open(out, "rb") as f:
        return f.read()


class More(T.Tool):
    def __init__(self, a):
        self.more = a.mode
        a.mode = "main"
        T.Tool.__init__(self, a)
        self.res["mode"] = self.more
        if self.more == "usbboot":
            # the boot disk on a root port of its own, the rest after it
            ctl, devs, port2 = T.layout(a.hc)
            if a.hc in ("uhci", "ohci"):
                devs = [("boot", "usb-storage,id=boot,drive=hd0,bus=hc0.0,port=1,bootindex=0")] + \
                    [(r, d.replace("bus=hc0.0,port=1", "bus=hc0.0,port=2.4")) for r, d in devs if r == "hub"] + \
                    [(r, d.replace("bus=hc0.0,port=1", "bus=hc0.0,port=2.4")) for r, d in devs if r != "hub"]
                devs = [(r, d) for r, d in devs]
            else:
                port = "5" if a.hc == "ehci" else "4"
                devs = [("boot", "usb-storage,id=boot,drive=hd0,bus=hc0.0,port=%s,bootindex=0" % port)] + devs
            self.ctl, self.devs, self.port2 = ctl, devs, port2
            # two devices of one name: told apart by the storage slot's BIOS disk, read from /H
            self.roles = [r for r, _ in devs if r != "boot"]
        if self.more == "group":
            self.ctl = ["ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on",
                        "ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on",
                        "ich9-usb-uhci2,masterbus=hc0.0,firstport=2,addr=1d.1,multifunction=on",
                        "ich9-usb-uhci3,masterbus=hc0.0,firstport=4,addr=1d.2,multifunction=on",
                        "qemu-xhci,id=hc1,p2=6,p3=4,addr=04.0"]
            self.devs = [("stk", "usb-storage,id=stk,drive=stick,bus=hc0.0,port=1"),
                         ("kbd", "usb-kbd,id=kbd,bus=hc1.0,port=1")]

    def adjust(self, cmd):
        if self.more == "usbboot":
            i = cmd.index("ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0")
            del cmd[i - 1:i + 1]
        return cmd

    def files(self, a):
        f = T.Tool.files(self, a)
        cfg = "/" + T.SYSTEMS[a.system]["config"]
        text = f[cfg].decode("ascii")
        line = "DEVICE=C:\\RDCU\\RDCUDOS.SYS"
        assert line in text
        if self.more in ("rehook", "usbboot", "hide"):
            f["/RDCU/TOOLHOOK.COM"] = nasm(a, "toolhook.asm", os.path.join(self.dir, "toolhook.com"))
        if self.more == "rehook":
            f["/RDCU/SAVE2F.SYS"] = nasm(a, "save2f.asm", os.path.join(self.dir, "save2f.sys"))
            text = text.replace(line, "DEVICE=C:\\RDCU\\SAVE2F.SYS\r\n" + line)
            b = ["C:\\RDCU\\TOOLHOOK P"]
            for n, args in (("R1", ""), ("R2", "/T"), ("R3", "/H")):
                b += ["C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", n)] + T.errorlevel_lines(n)
            b += ["C:\\RDCU\\TOOLHOOK P", "C:\\RDCU\\RDCUTRDO > C:\\RDCU\\R4.TXT"] + T.errorlevel_lines("R4")
            f["/RDCU/REHOOK.BAT"] = T.bat(b + ["ECHO REHOOK done"])
        if self.more == "chk2ft":
            f["/RDCU/CHK2FT.COM"] = nasm(a, "chk2ft.asm", os.path.join(self.dir, "chk2ft.com"))
        if self.more in ("swallow", "hide"):
            b = ["C:\\RDCU\\RDCUTRDO > C:\\RDCU\\R1.TXT"] + T.errorlevel_lines("R1") + \
                ["C:\\RDCU\\RDCUTRDO > C:\\RDCU\\R2.TXT"] + T.errorlevel_lines("R2") + \
                ["MEM > C:\\RDCU\\MEMX.TXT", "DIR C:\\RDCU > C:\\RDCU\\DIRX.TXT"]
            f["/RDCU/SWALLOW.BAT"] = T.bat(b + ["ECHO SWALLOW done"])
            # a call no one answers: mov ax,0B7FFh / int 2Fh / mov ax,4C00h / int 21h
            f["/RDCU/CALL2F.COM"] = bytes([0xB8, 0xFF, 0xB7, 0xCD, 0x2F, 0xB8, 0x00, 0x4C, 0xCD, 0x21])
        if self.more == "usbboot":
            b = []
            for n, args in (("ST", ""), ("H", "/H"), ("U", "/U"), ("EB", "/E %1"), ("EK", "/E %2")):
                b += ["C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", n)] + T.errorlevel_lines(n)
            f["/RDCU/BOOT1.BAT"] = T.bat(b + ["ECHO BOOT1 done"])
            b = []
            for n in "1", "2", "3", "0":
                b += ["C:\\RDCU\\TOOLHOOK " + n, "C:\\RDCU\\RDCUTRDO /E %%1:> C:\\RDCU\\G%s.TXT" % n] + \
                    T.errorlevel_lines("G" + n)
            f["/RDCU/BOOT2.BAT"] = T.bat(b + ["ECHO BOOT2 done"])
        if self.more == "group":
            text = text.replace(line, line + (" " + a.ours if a.ours else ""))
            b = []
            for n, args in (("ST", ""), ("T", "/T"), ("H", "/H"), ("U", "/U")):
                b += ["C:\\RDCU\\RDCUTRDO %s> C:\\RDCU\\%s.TXT" % (args + " " if args else "", n)] + T.errorlevel_lines(n)
            f["/RDCU/GR1.BAT"] = T.bat(b + ["ECHO GR1 done"])
        f[cfg] = text.encode("ascii")
        return f

    # -- the readings -----------------------------------------------------
    def body(self):
        if not self.wait_screen(T.MARK, 240):
            self.fail("no prompt after the boot")
            self.screen("boot")
            return
        self.event("prompt")
        time.sleep(3)
        self.screen("boot")
        getattr(self, "body_" + self.more)()

    def body_rehook(self):
        self.cmd("C:\\RDCU\\REHOOK", "rehook", 300, done="REHOOK done")

    def body_chk2ft(self):
        self.cmd("C:\\RDCU\\CHK2FT > C:\\RDCU\\CH.TXT", "chk2ft", 60)

    def judge_chk2ft(self):
        self.want("CH", self.text("CH"), [r"^90 checks, 0 failures$"])

    def body_hide(self):
        self.body_swallow("C:\\RDCU\\TOOLHOOK 4")

    def judge_hide(self):
        self.judge_swallow()

    def body_swallow(self, hook="C:\\RDCU\\HOOK2F"):
        self.cmd(hook, "hook2f", 60)
        if not self.cmd("C:\\RDCU\\SWALLOW", "swallow", 120, done="SWALLOW done"):
            return
        time.sleep(10)                  # more than 64 ticks twice
        self.ended = self.cmd("C:\\RDCU\\CALL2F", "call2f", 30)

    def ids_of_storage(self):
        """the storage devices of the tree, in its order: (id, port)"""
        rows = list(self.res["screens"].values())[-1]
        return [m.groups() for m in (re.match(r"^\[\s*(\d+)\]\s+Port (\d+): \[Mass storage", r) for r in rows) if m]

    def body_usbboot(self):
        if not self.cmd("C:\\RDCU\\RDCUTRDO /T", "tree", 120):
            return
        st = self.ids_of_storage()
        self.res["storage"] = st
        if len(st) != 2:
            self.fail("the tree shows %d storage devices, not two" % len(st))
            return
        hub = self.a.hc in ("uhci", "ohci")
        rows = list(self.res["screens"].values())[-1]
        # the boot disk: on the root (hub layouts: not indented; ehci port 5; xhci the later SuperSpeed port)
        if hub:
            root = [m.group(1) for m in (re.match(r"^\[\s*(\d+)\]    Port \d+: \[Mass storage", r) for r in rows) if m]
            boot = root[0]
        else:
            boot = max(st, key=lambda x: int(x[1]))[0]
        stick = [i for i, _ in st if i != boot][0]
        self.res["boot"], self.res["stick"] = boot, stick
        self.boot, self.stick = boot, stick
        if not self.cmd("C:\\RDCU\\BOOT1 %s %s" % (boot, stick), "boot1", 300, done="BOOT1 done"):
            return
        if not self.plug2():
            return
        self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % self.letter, "copy", 120)
        if not self.cmd("C:\\RDCU\\STEP2 %s" % self.letter, "step2", 300, done="STEP2 done"):
            return
        self.event("the second stick removed through QMP")
        self.q.cmd("device_del", id="stk2")
        time.sleep(5)
        self.q.cmd("blockdev-add", **{"node-name": "st2b", "driver": "raw", "file": {
            "driver": "file", "filename": os.path.join(self.dir, "stick2.img")}})
        self.drive2 = "st2b"
        if not self.plug2():
            return
        self.cmd("C:\\RDCU\\BOOT2 %s" % self.letter, "boot2", 300, done="BOOT2 done")

    # -- the judgement ----------------------------------------------------
    def body_group(self):
        self.cmd("C:\\RDCU\\GR1", "gr1", 300, done="GR1 done")

    def judge_group(self):
        self.exit_codes({"ST": 0, "T": 0, "H": 0, "U": 0})
        status = self.text("ST")
        self.text("T")
        self.text("U")

        companions = [("UHCI", "00:1D." + fn) for fn in "012"]
        ehci = ("EHCI", "00:1D.7")
        xhci = ("xHCI", "00:04.0")
        group = companions + [ehci]
        cases = {
            "/NOHC:00:1D.0": {},
            "/NOHC:00:1D.7": dict.fromkeys(group, "/NOHC"),
            "/HC:00:1D.1": {xhci: "not named by /HC"},
            "/HC:00:1D.7 /HC:00:04.0": {},
        }
        switches = " ".join(self.a.ours.upper().split())
        if switches not in cases:
            return
        left = cases[switches]

        # The status counts running controllers. /H also lists controllers left
        # by a switch, with the reason and the one-based parent row number.
        served = len(group) + 1 - len(left)
        self.want("ST", status, [r"^  Controllers +%d served, 0 not running$" % served])

        row = re.compile(r"^  (UHCI|OHCI|EHCI|xHCI) [0-9A-Fa-f]{4}:[0-9A-Fa-f]{4}"
                         r" at ([0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}\.[0-7]), IRQ \d+, (.+)$")
        h = self.text("H")
        controllers = []
        for i, line in enumerate(h):
            match = row.fullmatch(line)
            if match:
                kind, bdf, state = match.groups()
                registers = h[i + 1] if i + 1 < len(h) else ""
                controllers.append(((kind, bdf.upper()), state, registers))

        if len(controllers) != len(group) + 1:
            self.fail("H.TXT: expected five controller rows, found %d" % len(controllers))
        rows = {hc: (number, state, registers)
                for number, (hc, state, registers) in enumerate(controllers, 1)}
        for hc in group + [xhci]:
            _, state, _ = rows.get(hc, (None, None, ""))
            expected = "left by a switch (%s)" % left[hc] if hc in left else "served"
            if state != expected:
                self.fail("H.TXT: %s at %s expected %s, found %r" % (*hc, expected, state))
        parent = rows.get(ehci, (None, None, ""))[0]
        for hc in companions:
            _, _, registers = rows.get(hc, (None, None, ""))
            if parent is None or not registers.endswith(", companion of controller %d" % parent):
                self.fail("H.TXT: %s at %s does not name 00:1D.7 as its EHCI" % hc)

        # Use the screen lines mirrored in the log, which give the refusal
        # reason once per controller. The group expansion is visible in /H.
        screen = re.compile(r"^dos: screen: RDCUDOS: (\S+) at "
                            r"([0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}\.[0-7]): left alone \((.+)\)$")
        refusals = []
        for line in self.log().splitlines():
            if line.startswith("dos: screen: RDCUDOS: ") and ": left alone" in line:
                match = screen.fullmatch(line)
                if match:
                    kind, bdf, reason = match.groups()
                    refusals.append(((kind, bdf.upper()), reason))
                else:
                    refusals.append(line)
        if len(refusals) != len(left) or any(item not in refusals for item in left.items()):
            self.fail("the log: expected controller refusals %r, found %r" % (list(left.items()), refusals))

    def judge(self):
        for n in ("MEMC",):
            self.text(n)
        getattr(self, "judge_" + self.more)()
        log = self.log().replace("\r\n", "\n").split("\n")
        h = self.text("H")
        for p in self.a.want_log:
            if not any(re.search(p, ln) for ln in log):
                self.fail("the log: no line matching %r" % p)
        for p in self.a.not_log:
            if any(re.search(p, ln) for ln in log):
                self.fail("the log: a line matching %r" % p)
        if self.a.want_h:
            self.want("H", h, self.a.want_h)
        for p in self.a.not_h:
            if any(re.search(p, ln) for ln in h):
                self.fail("H.TXT: a line matching %r" % p)

    def judge_rehook(self):
        names = ("R1", "R2", "R3", "R4")
        if self.a.expect_lost:
            self.exit_codes(dict((n, 1) for n in names))
            for n in names:
                self.want(n, self.text(n), [r"a program has put back INT 2Fh\.$"])
            return
        self.exit_codes(dict((n, 0) for n in names))
        for n in ("R1", "R4"):
            self.want(n, self.text(n), [r"State +serving$", T.CTLRE[self.a.hc]])
        self.want("R2", self.text("R2"), [r"\[Mass storage \(BOT\)\]"])
        self.want("R3", self.text("R3"), [T.CTLRE[self.a.hc]])
        rows = "\n".join(list(self.res["screens"].values())[-1])
        if rows.count("INT 2Fh put back") != 2:
            self.fail("TOOLHOOK P did not say twice that INT 2Fh was put back")

    def judge_swallow(self):
        self.exit_codes({"R1": 1, "R2": 1} if not self.a.expect_hang else {})
        for n in ("R1", "R2"):
            x = self.text(n)
            if not self.a.expect_hang:
                self.want(n, x, [r"a program has put back INT 2Fh\.$"])
        ended = getattr(self, "ended", False)
        self.res["the call no one answers ended"] = ended
        if self.a.expect_hang:
            self.res["failures"] = [x for x in self.res["failures"] if "no prompt after" not in x]
            if ended:
                self.fail("the measure: the call ended")
        elif not ended:
            self.fail("the call no one answers did not end")

    def judge_usbboot(self):
        msdos = self.a.system == "msdos622"
        boot, stick = getattr(self, "boot", "?"), getattr(self, "stick", "?")
        self.exit_codes({"ST": 0, "H": 0, "U": 0, "EB": 4, "EK": 4, "ES": 0, "G1": 4, "G2": 4, "G3": 4, "G0": 0})
        h = self.text("H")
        self.text("ST")
        self.text("U")
        self.want("H", h, [r"^  80h  disk\d" + (", .*DOS drives C:$" if msdos else ""),
                           r"^  81h  disk\d" + (", .*DOS drives D:$" if msdos else "")])
        if not msdos:
            self.want("H", h, [r"\(the DOS drives mounted from them are not known\)"])
        dont = r"^Device %s is not stopped: "
        if msdos:
            self.want("EB", self.text("EB"), [dont % boot + r"it holds the drive DOS started from\.$"])
            self.want("EK", self.text("EK"), [dont % stick + r"a BIOS disk the driver serves is on it\.$"])
        else:
            for n, i in (("EB", boot), ("EK", stick)):
                self.want(n, self.text(n), [dont % i + r"it is a BIOS disk, and DOS's drives on the BIOS disks are not known\.$"])
        es = self.text("ES")
        self.want("ES", es, [r"^Device \d+ can be removed safely\.$"])
        self.want("TS", self.text("TS"), [r"\[safe to remove\]$"])
        self.want("US", self.text("US"), [r"^  %s:  slot +empty$" % (self.letter or "?")])
        self.want("G1", self.text("G1"), [dont % r"\d+" + r"the drive DOS started from is not known \(INT 21h 3305h failed\)\.$"])
        self.want("G2", self.text("G2"), [dont % r"\d+" + r"it holds the drive DOS started from\.$"])
        self.want("G3", self.text("G3"), [dont % r"\d+" + r"the boot disk could not be told apart \(RDCU_FN_BIOSMAP failed\)\.$"])
        self.want("G0", self.text("G0"), [r"^Device \d+ can be removed safely\.$"])
        self.host_file()

    def host_file(self):
        if get_vol(os.path.join(self.dir, "stick2.img"), "F64K.BIN") != gen_data(65536, 12):
            self.fail("the file on the second stick read on the host is not the one copied")



def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--nasm", default="nasm")
    ap.add_argument("--mode", required=True, choices=["rehook", "swallow", "hide", "chk2ft", "usbboot", "group"])
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--ours", default="/NOUHCI")
    ap.add_argument("--image", default="", help="RDCUCORE.BIN in place of the one in --driver")
    ap.add_argument("--want-log", action="append", default=[])
    ap.add_argument("--not-log", action="append", default=[])
    ap.add_argument("--want-h", action="append", default=[])
    ap.add_argument("--not-h", action="append", default=[])
    ap.add_argument("--expect-lost", action="store_true")
    ap.add_argument("--expect-hang", action="store_true")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4841)
    ap.add_argument("--cpu", default="pentium")
    ap.set_defaults(expected="", cache="none", switches="", winexit="", no_smart_step=False, no_irq="")
    a = ap.parse_args()
    r = More(a)
    r.go()
    print("toolmore: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
