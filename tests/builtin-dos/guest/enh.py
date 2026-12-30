#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The built-in pad in Windows 3.x 386 enhanced mode, in QEMU (design record 0060): who has the
pad, what reaches Windows, a DOS session and DOS again, the keyboard typed at after each change.

  enh.py --base DOS.img --work DIR --port N --driver OUTDIR --mktst MKTST.COM
         --w3pad W3PAD.EXE --winmouse RDCUMOUS.DRV [--ctmouse CTMOUSE.EXE] [--usb DIR]
         [--novxd] [--model pad|mouse] [--mem MB] [--no1606 NO1606.COM] [--stick]
         [--windowed] [--wheel RDCUWHL.EXE] [--i2c PLATFORM_OUT --acpi SSDT.AML]
         [--qemu QEMU] [--extra ARGS...]

--build OUT builds W3PAD.EXE there (Open Watcom 2, WATCOM) and ends. OUTDIR holds RDCULAP.SYS,
RDCULAP.BIN and RDCULAP.386. --usb DIR loads RDCUDOS.SYS, RDCUCORE.BIN and RDCUENH.386 or
RDCUW30.386 from there, with a USB mouse. --no1606 loads a program that keeps the broadcast
of Windows' end to itself, as a crash does. --stick adds a USB stick, to which W3PAD copies a
file and reads it back over and over, while a full-screen DOS session opens and closes and
while the pad is made to lose its protocol. --windowed has a session put into a window too.
--i2c takes PLATDRV.SYS, PLATCORE.BIN and PLAT.386 from that folder and RDCULAPI.MOD from
OUTDIR, for an emulator with a HID over I2C pad (dw-i2c-pci and i2c-hid) in the place of the
PS/2 one, which the table SSDT.AML names; with --model mouse a PS/2 mouse is beside it.
--wheel loads the wheel helper, and two fingers scroll W3PAD's window.
A test build of the VxD (build-builtin-386.py --steps) tells the length of each
step at port E9h. The base is copied into DIR and never written; the copy goes when the row
has passed."""

import argparse
import os
from pathlib import Path
import random
import re
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "guests"))
import dosvm  # noqa: E402
import fatimg  # noqa: E402

PAD = "/machine/peripheral/syn0"
WORDS = ("thequick", "brownfox", "jumpsover", "lazydogs", "packmybox", "fivedozen")


def build(out):
    w = Path(os.environ["WATCOM"])
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, INCLUDE="%s;%s" % (w / "h" / "win", w / "h"),
               PATH="%s;%s" % (w / "binnt64", os.environ["PATH"]))
    subprocess.check_call([str(w / "binnt64" / "wcc.exe"), "-q", "-ml", "-zw", "-bt=windows", "-ox", "-s",
                           "-wx", "-fo=w3pad.obj", str(HERE / "w3pad.c")], cwd=out, env=env)
    subprocess.check_call([str(w / "binnt64" / "wlink.exe"), "system", "windows", "name", "W3PAD.EXE",
                           "option", "quiet", "file", "w3pad.obj"], cwd=out, env=env)


class Row:
    def __init__(self, q, args):
        self.q, self.args, self.bad, self.words = q, args, [], list(WORDS)
        self.log = args.work / "e9.txt"
        self.at = 0
        self.pc_key = q.key
        self.plugged = False            # the USB mouse, plugged in beside a PS/2 one

    def typed_on_i2c(self, on):
        """The keys go to the keyboard on the second display, or to the PC's own."""
        if self.args.keyboard:
            self.q.key = self.i2c_key if on or self.args.keyboard == "all" else self.pc_key

    def i2c_key(self, combo, wait=0.15):
        names = combo.split("-")
        if combo in ("f2", "f4"):               # the emulated keyboard has not all of them
            return self.pc_key(combo, wait)
        for down, order in ((True, names), (False, names[::-1])):
            for name in order:
                self.i2c_code(name, down)
                time.sleep(0.05)
        time.sleep(wait)

    def i2c_code(self, name, down):
        self.i2c_send(name, down)
        if name in ("shift", "ctrl", "alt"):    # it reports these with the next key alone: one it does not know
            self.i2c_send("f12", down)

    def i2c_send(self, name, down):
        self.q.cmd("input-send-event", device="vga2", events=[
            {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}])

    def keyboard(self, name):
        """What typing words does not show: Shift, a grey key, a key held, the lock lights."""
        def codes():
            return [g for g in self.lines() if re.fullmatch(r"[Kk] \d+", g)]

        def lights():
            return self.q.cmd("qom-get", path="/machine/peripheral/tp", property="leds")

        self.lines()
        self.q.key("shift-a", 0.3)
        got = codes()
        self.check(name + ": Shift and a key", got == ["K 16", "K 65", "k 65", "k 16"], got)
        self.q.key("left", 0.3)
        got = codes()
        # 3.0 tells the prefix as a key of its own, the PC's own keyboard's too
        self.check(name + ": a grey arrow", [g for g in got if g != "k 255"] == ["K 37", "k 37"], got)
        self.i2c_code("b", True)
        time.sleep(1.5)
        self.i2c_code("b", False)
        time.sleep(0.4)
        got = codes()
        self.check(name + ": a key held repeats and ends", got.count("K 66") > 5 and got.count("k 66") == 1
                   and got[-1] == "k 66", len(got))
        if "w30" in str(self.args.base):
            return                      # there Caps Lock ends the PC's own keyboard, without any driver of ours
        before = lights()
        self.q.key("caps_lock", 1.0)
        self.check(name + ": the light of Caps Lock", lights() == before ^ 2, "%s, %s" % (before, lights()))
        self.q.key("caps_lock", 1.0)
        self.check(name + ": and off again", lights() == before, lights())
        self.lines()

    def session_keys(self):
        """Alt+Tab out of a full-screen session and back, then Ctrl+Alt+Del in it."""
        self.q.key("f3", 1.0)
        self.dos_error()
        if not self.text_wait("GO", 60):
            self.check("the second session: MKTST runs", False)
            return
        self.q.key("alt-tab", 1.0)
        self.check("Alt+Tab leaves the session", self.wait("ACTIVE", 20))
        time.sleep(2)
        self.q.key("alt-tab", 1.0)
        # 3.0 does not put the session's text back where it is read, with the PC's own keyboard
        # neither: there only the keys below, which end it, show that it was reached. Nor has
        # 3.0 an answer of its own to Ctrl+Alt+Del.
        if "w30" not in str(self.args.base):
            self.check("Alt+Tab goes back to it", self.text_wait("GO", 20))
            self.q.key("ctrl-alt-delete", 3.0)
            screen = self.q.text(str(self.args.work / "text.bin"))
            self.check("Ctrl+Alt+Del in the session is Windows' own", any("CTRL+ALT+DEL" in x.upper() for x in screen))
            self.q.shot(str(self.args.work / "cad.png"))
            self.q.key("ret", 2.0)      # VKD waits for it inside the call that gave it Del
            screen = self.q.text(str(self.args.work / "text.bin"))
            self.check("Enter answers it", not any("CTRL+ALT+DEL" in x.upper() for x in screen))
        self.lines()
        for name in ("esc", "spc", "spc"):
            if not self.wait("ACTIVE", 2):
                self.q.key(name, 1.0)
        time.sleep(3)
        self.lines()
        self.q.key("a", 0.3)
        self.check("the session ends", "K 65" in self.lines())

    def text_question(self):
        end = time.time() + 40
        while time.time() < end:
            screen = [line for line in self.q.text(str(self.args.work / "text.bin")) if line.strip()]
            if screen and "Fail" in screen[-1]:
                return True
            time.sleep(0.4)
        return False

    def end_at_question(self):
        """Ctrl+Alt+Del and Enter there: Windows ends the session, inside the call VKD made its message from."""
        self.check("DOS's question comes", self.text_question())
        self.q.key("ctrl-alt-delete", 3.0)
        self.lines()
        self.q.key("ret", 1.0)
        self.check("Enter ends the session", self.wait("ACTIVE", 30))
        self.q.shot(str(self.args.work / "ended.png"))
        time.sleep(3)

    def dos_error(self):
        """DOS's own question about drive A:, which has no disk: the machine that shows it is
        inside a call of DOS, which no other machine may enter."""
        if not self.args.dos_error:
            return
        end, answers = time.time() + 60, 0
        if self.args.dos_error == "del" and self.text_question():
            self.q.key("ctrl-alt-delete", 3.0)
            screen = " ".join(self.q.text(str(self.args.work / "text.bin"))).upper()
            self.check("Ctrl+Alt+Del at DOS's question is Windows' own", "CTRL+ALT+DEL" in screen)
            self.q.key("esc", 3.0)
        while time.time() < end and not self.text_wait("GO", 0.1):
            screen = [line for line in self.q.text(str(self.args.work / "text.bin")) if line.strip()]
            if screen and "Fail" in screen[-1] and screen[-1].rstrip().endswith("?") and answers < 5:
                self.q.key("f", 1.5)
                answers += 1
            time.sleep(0.4)
        self.check("DOS's question is answered", self.text_wait("GO", 1) and answers > 0, "%d answers" % answers)

    def lines(self):
        """The lines at port E9h since the last call."""
        data = self.log.read_bytes().decode("latin-1") if self.log.exists() else ""
        new, self.at = data[self.at:], len(data)
        return new.splitlines()

    def wait(self, word, seconds):
        start, end = self.at, time.time() + seconds
        while time.time() < end:
            data = self.log.read_bytes().decode("latin-1") if self.log.exists() else ""
            if word in data[start:]:
                return True
            time.sleep(0.3)
        return False

    def text_wait(self, word, seconds):
        end = time.time() + seconds
        while time.time() < end:
            if any(line.strip() == word for line in self.q.text(str(self.args.work / "text.bin"))):
                return True
            time.sleep(0.4)
        return False

    def check(self, what, good, more=""):
        print("%-6s %s%s" % ("ok" if good else "FAILED", what, ": " + str(more) if more != "" else ""), flush=True)
        if not good:
            self.bad.append(what)

    def pad(self, frame, seconds=0.05):
        if self.args.model == "pad":
            self.q.cmd("qom-set", path=PAD, property="touch", value=frame)
        time.sleep(seconds)

    def ps2(self):
        """The emulator's own mouse commands go to the PS/2 mouse."""
        for line in self.q.hmp("info mice").splitlines():
            if "PS/2" in line:
                self.q.hmp("mouse_set %s" % line.split("#")[1].split(":")[0])

    def i2c_stroke(self, back=False):
        for line in self.q.hmp("info mice").splitlines():
            if "I2C HID" in line:
                self.q.hmp("mouse_set %s" % line.split("#")[1].split(":")[0])

        def event(kind, **data):
            self.q.cmd("input-send-event", events=[{"type": kind, "data": data}])

        event("abs", axis="x", value=16000 if back else 4000)
        event("abs", axis="y", value=16000 if back else 8000)
        event("btn", down=True, button="left")
        time.sleep(0.05)
        for i in range(1, 25):
            at = 25 - i if back else i
            event("abs", axis="x", value=4000 + 500 * at)
            event("abs", axis="y", value=8000 + 300 * at)
            time.sleep(0.04)
        event("btn", down=False, button="left")
        time.sleep(0.4)
        self.ps2()

    def i2c(self, name):
        self.lines()
        self.i2c_stroke()
        got = self.lines()
        self.check(name + ": the I2C pad moves the pointer", len({g for g in got if g.startswith("M ")}) > 3, len(got))
        word = self.words.pop(0)
        self.words.append(word)
        self.q.type(word, 0.1)
        self.i2c_stroke(True)
        got = self.lines()
        keys = "".join(chr(int(g[2:])).lower() for g in got if re.fullmatch(r"K \d+", g))
        self.check(name + ": the keys", keys == word, keys)

    def native(self):
        return self.args.model == "pad" and bool(self.q.cmd("qom-get", path=PAD, property="mode") & 0x80)

    def stroke(self, back=False):
        """A finger over the pad, or the mouse moved."""
        if self.args.model != "pad":
            for _ in range(20):
                self.q.mouse_move(-4 if back else 4, -3 if back else 3)
                time.sleep(0.04)
            return
        a, b = (450, 250) if back else (250, 450)
        self.pad("%d:300" % a, 0.2)
        for i in range(1, 21):
            self.pad("%d:%d" % (a + (b - a) * i // 20, 300 + 6 * (20 - i if back else i)), 0.04)
        self.pad("", 0.5)

    def click(self, button):
        if self.args.model == "pad":
            self.pad("b=%d" % button, 0.3)
            self.pad("", 0.4)
        else:
            self.q.hmp("mouse_button %d" % button)
            time.sleep(0.3)
            self.q.hmp("mouse_button 0")
            time.sleep(0.4)

    def windows(self, name, native):
        """Everything Windows is to get, read from W3PAD's lines."""
        if self.args.model == "pad":
            end = time.time() + 8
            while time.time() < end and self.native() != native:
                time.sleep(0.2)
            self.check(name + ": the pad in its own protocol is %s" % native, self.native() == native)
        self.lines()
        word = self.words.pop(0)
        self.words.append(word)
        self.q.type(word, 0.1)
        self.stroke()
        got = self.lines()
        keys = [chr(int(g[2:])).lower() for g in got if re.fullmatch(r"K \d+", g)]
        ups = [chr(int(g[2:])).lower() for g in got if re.fullmatch(r"k \d+", g)]
        self.check(name + ": the keys, each pressed and let go once", keys == list(word) == ups,
                   "".join(keys) if keys == ups else "%s / %s" % ("".join(keys), "".join(ups)))
        moves = [g for g in got if g.startswith("M ")]
        self.check(name + ": the pointer moves", len(set(moves)) > 3, len(moves))
        # typed while it moves
        for i, char in enumerate(word):
            if self.args.model == "pad":
                self.pad("%d:300" % (250 + 20 * i), 0.03)
            else:
                self.q.mouse_move(3 if i & 1 else -3, 0)
            self.q.key(char, 0.08)
        self.pad("", 0.4)
        got = self.lines()
        keys = "".join(chr(int(g[2:])).lower() for g in got if re.fullmatch(r"K \d+", g))
        self.check(name + ": the keys while it moves", keys == word, keys)
        self.stroke(True)               # away from the scroll bar
        self.lines()
        for button, told in ((1, 1), (2, 2)):
            self.click(button)
            got = [g.split()[:2] for g in self.lines() if g[:1] in "DU"]
            self.check(name + ": button %d down and up" % button, got == [["D", str(told)], ["U", str(told)]], got)
        if self.args.model == "pad":
            self.pad("300:300", 0.08)
            self.pad("", 1.0)
            got = [g.split()[:2] for g in self.lines() if g[:1] in "DU"]
            want = [["D", "1"], ["U", "1"]] if native else []
            self.check(name + ": a tap is %s" % ("a click" if native else "nothing"), got == want, got)
        self.stroke(True)
        if self.args.wheel and native:
            self.lines()
            for back in (False, True):
                self.pad("f=2 400:%d" % (700 if back else 250), 0.3)
                for i in range(1, 19):
                    self.pad("f=2 400:%d" % (700 - 25 * i if back else 250 + 25 * i), 0.05)
                self.pad("", 0.6)
                got = [g for g in self.lines() if g[:1] in "SDU"]
                self.check(name + ": two fingers scroll %s" % ("back" if back else "one way"),
                           len(got) > 1 and len(set(got)) == 1 and got[0].startswith("S"), got[:1] + [len(got)])

    def usb(self, name):
        """The USB mouse, moved and pressed in Windows."""
        if self.args.model != "pad" and not self.plugged:
            self.plugged = True
            self.q.hmp("device_add usb-mouse,id=umouse,bus=usb.0,port=1")
            time.sleep(4)
        mice = self.q.hmp("info mice")
        ps2, usb = (re.search(r"Mouse #(\d+): [^\n]*" + what, mice) for what in ("PS/2", "QEMU HID"))
        if not usb:
            self.check(name + ": the emulator has a USB mouse", False, mice)
            return
        self.q.hmp("mouse_set " + usb.group(1))
        self.lines()
        for i in range(20):
            self.q.mouse_move(6 if i < 10 else -6, 2 if i < 10 else -2)
            time.sleep(0.05)
        self.q.hmp("mouse_button 1")
        time.sleep(0.3)
        self.q.hmp("mouse_button 0")
        time.sleep(0.5)
        got = self.lines()
        self.check(name + ": the USB mouse moves the pointer", len({g for g in got if g.startswith("M ")}) > 3)
        told = [g.split()[:2] for g in got if g[:1] in "DU"]
        self.check(name + ": its button", told == [["D", "1"], ["U", "1"]], told)
        if ps2:
            self.q.hmp("mouse_set " + ps2.group(1))

    def copies(self, name, count, seconds=90):
        """So many more copies to the stick, each read back the same."""
        end = time.time() + seconds
        data = ""
        first = self.at
        while time.time() < end:
            data = self.log.read_bytes().decode("latin-1")[first:]
            if len(re.findall(r"COPY \d+ (?:ok|bad) \d+ \d+", data)) >= count or "bad" in data:
                break
            time.sleep(0.3)
        done = re.findall(r"COPY \d+ (ok|bad) (\d+) (\d+)", data)
        self.check(name, len(done) >= count and all(d[0] == "ok" for d in done),
                   "longest file call %s ms, whole copies %s ms" % (max([int(d[1]) for d in done] or [0]),
                                                                    ", ".join(d[2] for d in done)))
        self.at = first + len(data)

    def in_window(self):
        """A session put into a window with Alt+Enter: Windows has the pointer, it the keys."""
        self.q.key("f3", 1.0)
        self.dos_error()
        if not self.text_wait("GO", 60):
            self.check("the windowed session: MKTST runs", False)
            return
        self.lines()
        self.q.key("alt-ret", 4.0)
        self.stroke()
        got = self.lines()
        self.check("the windowed session: the pointer moves in Windows",
                   len({g for g in got if g.startswith("M ")}) > 3, len(got))
        self.q.shot(str(self.args.work / "window.png"))
        self.q.type("inawindow", 0.15)
        time.sleep(1)
        self.q.shot(str(self.args.work / "window2.png"))
        self.q.key("esc", 1.5)
        at = self.at = len(self.log.read_bytes())
        self.q.key("spc", 1.0)
        self.check("the windowed session: Esc and a key end it", self.wait("ACTIVE", 20))
        self.stroke(True)
        self.at = at
        time.sleep(2)

    def dos(self, name, pointer, native, esc=True):
        """MKTST, at the prompt or in a session."""
        if not self.text_wait("GO", 60):
            self.check(name + ": MKTST runs", False)
            self.q.shot(str(self.args.work / "nogo.png"))
            return
        time.sleep(1)
        if self.args.model == "pad" and native is not None:
            start = time.time()
            while time.time() < start + 10 and self.native() != native:
                time.sleep(0.1)
            self.check(name + ": the pad in its own protocol is %s" % native, self.native() == native,
                       "%.1f s after the prompt" % (time.time() - start + 1))
        word = self.words.pop(0)
        self.words.append(word)
        stroke = self.i2c_stroke if self.args.i2c and not self.args.keyboard else self.stroke
        stroke()
        self.q.type(word, 0.1)
        stroke()
        self.q.key("esc")
        self.text_wait("END", 30)
        screen = self.q.text(str(self.args.work / "text.bin"))
        if self.args.no1606 and self.args.model == "pad" and "after" in name:
            start = time.time()
            while time.time() < start + 10 and not self.native():
                time.sleep(0.1)
            self.check(name + ": the pad comes back while PAUSE waits", self.native(),
                       "%.1f s" % (time.time() - start))
        self.q.key("spc", 0.5)          # what PAUSE waits for
        found = [line for line in screen if re.match(r"(EVENTS|SX|SY|KEYS)=", line)][-4:]
        values = dict(line.split("=", 1) for line in found)
        self.check(name + ": the keys", values.get("KEYS") == word, values.get("KEYS"))
        moved = int(values.get("EVENTS", "0"), 16)
        if pointer is not None:
            self.check(name + ": the pointer %s" % ("moves" if pointer else "is not there"), bool(moved) == pointer, moved)
        else:
            print("       %s: motion seen %d times" % (name, moved))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build", type=Path)
    p.add_argument("--base")
    p.add_argument("--work", type=Path)
    p.add_argument("--port", type=int)
    for name in ("driver", "mktst", "w3pad", "winmouse", "ctmouse", "usb", "no1606", "wheel", "i2c", "acpi"):
        p.add_argument("--" + name, type=Path)
    p.add_argument("--novxd", action="store_true")
    p.add_argument("--stick", action="store_true")
    p.add_argument("--dos-error", nargs="?", const="yes", choices=("yes", "del", "end"),
                   help="each full-screen session first has to answer DOS's question about an empty drive A:")
    p.add_argument("--before", action="store_true", help="DOS read before Windows starts as well")
    p.add_argument("--no-dos-mouse", action="store_true")
    p.add_argument("--model", choices=("pad", "mouse"), default="pad")
    p.add_argument("--mem", type=int, default=16)
    p.add_argument("--qemu")
    p.add_argument("--cpu")
    p.add_argument("--rounds", type=int, default=2)
    p.add_argument("--windowed", action="store_true", help="a DOS session put into a window as well")
    p.add_argument("--keyboard", choices=("all", "windows"),
                   help="every key is typed on a HID over I2C keyboard, or those in Windows alone")
    p.add_argument("--extra", nargs=argparse.REMAINDER, default=[])
    args = p.parse_args()
    if args.build:
        return build(args.build)

    args.work.mkdir(parents=True, exist_ok=True)
    for old in ("e9.txt",):
        (args.work / old).unlink(missing_ok=True)
    disk = str(args.work / "disk.img")
    shutil.copyfile(args.base, disk)
    config = ["DEVICE=C:\\DOS\\HIMEM.SYS", "FILES=30"]
    files = {"/RT/MKTST.COM": args.mktst.read_bytes(), "/RT/W3PAD.EXE": args.w3pad.read_bytes(),
             "/WINDOWS/SYSTEM/RDCUMOUS.DRV": args.winmouse.read_bytes(),
             "/RT/BOX.BAT": b"@ECHO OFF\r\n" + (b"DIR A:\r\n" if args.dos_error else b"")
                            + b"C:\\RT\\MKTST.COM\r\nPAUSE\r\n"}
    for name in ("RDCULAP.SYS", "RDCULAP.BIN", "RDCULAP.386"):
        files["/RT/" + name] = (args.driver / name).read_bytes()
    if args.wheel:
        files["/RT/RDCUWHL.EXE"] = args.wheel.read_bytes()
    if args.i2c:
        for folder, name in ((args.i2c, "PLATDRV.SYS"), (args.i2c, "PLATCORE.BIN"), (args.i2c, "PLAT.386"),
                             (args.driver, "RDCULAPI.MOD")):
            files["/RT/" + name] = (folder / name).read_bytes()
        config.append("DEVICE=C:\\RT\\PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /NORELOC /COM1 /D /M:RDCULAPI")
    config.append("DEVICE=C:\\RT\\RDCULAP.SYS /V" + (" /NOVXD" if args.novxd else "")
                  + (" /I2CKBD" if args.keyboard == "all" else ""))
    if args.usb:
        w30 = "w30" in str(args.base)
        for name in ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUW30.386" if w30 else "RDCUENH.386"):
            files["/RT/" + name] = (args.usb / name).read_bytes()
        config.append("DEVICE=C:\\RT\\RDCUDOS.SYS" + (" /WINVXD:30" if w30 else " /WINVXD:31"))
    auto = ["@ECHO OFF", "PROMPT $P$G", "PATH C:\\WINDOWS;C:\\DOS", "SET TEMP=C:\\DOS"]
    if args.no1606:
        files["/RT/NO1606.COM"] = args.no1606.read_bytes()
        auto.append("C:\\RT\\NO1606.COM")
    if not args.no_dos_mouse:
        files["/RT/CTMOUSE.EXE"] = args.ctmouse.read_bytes()
        auto.append("C:\\RT\\CTMOUSE.EXE /P")
    stick = args.work / "stick.img"
    if args.stick:
        big = random.Random(1).randbytes(900 * 1024)
        files["/RT/BIG.DAT"] = big
        fatimg.mkstick(str(stick), 64, 16, "PADSTICK", ())
    if args.before:
        auto += ["C:\\RT\\MKTST.COM", "PAUSE"]
    for n in range(args.rounds):
        auto += ["ECHO ROUND%d" % n, "CD \\WINDOWS", "WIN /3", "CD \\", "CLS"]
        if args.stick:
            auto.append("COPY C:\\RT\\BIG.DAT D:\\DOS%d.DAT" % n)
        auto += [ "C:\\RT\\MKTST.COM", "PAUSE"]
    ini = fatimg.get(disk, "/WINDOWS/SYSTEM.INI")
    if ini.lower().count(b"mouse.drv=mouse.drv") != 1:
        sys.exit("SYSTEM.INI has no mouse.drv line of Windows' own")
    ini = re.sub(rb"(?i)mouse\.drv=mouse\.drv", b"mouse.drv=rdcumous.drv", ini)
    files["/WINDOWS/SYSTEM.INI"] = ini
    win = fatimg.get(disk, "/WINDOWS/WIN.INI")
    win = re.sub(rb"(?im)^(run|load)=.*$", b"\\1=\r", win)
    files["/WINDOWS/WIN.INI"] = re.sub(rb"(?im)^run=\r?$", b"run=c:\\\\rt\\\\w3pad.exe\r", win, count=1)
    if args.wheel:
        files["/WINDOWS/WIN.INI"] = re.sub(rb"(?im)^load=\r?$", b"load=c:\\\\rt\\\\rdcuwhl.exe\r",
                                           files["/WINDOWS/WIN.INI"], count=1)
    files["/CONFIG.SYS"] = ("\r\n".join(config) + "\r\n").encode("ascii")
    files["/AUTOEXEC.BAT"] = ("\r\n".join(auto) + "\r\n").encode("ascii")
    for name, data in files.items():
        fatimg.put(disk, name, data)

    extra = ["-debugcon", "file:%s" % (args.work / "e9.txt")] + list(args.extra)
    if args.model == "pad":
        extra += ["-device", "synpad,id=syn0,profile=nav50,trace=on"]
    if args.i2c:
        # the emulator takes a colon in that option for a list, so no drive letter
        shutil.copyfile(args.acpi, args.work / "table.aml")
        os.chdir(args.work)
        extra += ["-acpitable", "file=table.aml", "-device", "dw-i2c-pci,id=i2c0,addr=0x15",
                  *(["-device", "secondary-vga,id=vga2"] if args.keyboard else []), "-device",
                  "i2c-hid,id=tp,bus=i2c0.0,address=0x2c,desc-reg=0x20,"
                  + ("display=vga2,power=0,kind=kbd" if args.keyboard else "kind=ptp")]
    if args.usb:
        extra += ["-device", "piix3-usb-uhci,id=usb"]
        # The emulator's BIOS serves its PS/2 calls with a USB mouse it finds at power-on:
        # beside a PS/2 mouse, which needs them, usb() plugs it in later.
        if args.model == "pad":
            extra += ["-device", "usb-mouse,id=umouse,bus=usb.0,port=1"]
    if args.stick:
        extra += ["-drive", "if=none,id=st_d,format=raw,file=%s" % stick,
                  "-device", "usb-storage,id=st,drive=st_d,bus=usb.0,port=2"]
    command = dosvm.qemu_command(disk, args.port, mem=args.mem, extra=extra,
                                 serial=str(args.work / "com1.log") if args.i2c else None)
    if args.cpu:
        command[command.index("-cpu") + 1] = args.cpu
    if args.qemu:
        command[0] = args.qemu
    started = time.time()
    process = dosvm.start(command, str(args.work / "guest"))
    row = None
    try:
        q = dosvm.Qmp(args.port)
        row = Row(q, args)
        serves = args.model == "pad" and not args.novxd
        row.typed_on_i2c(False)
        if args.before:
            row.dos("DOS before Windows", True, None)
        for n in range(args.rounds):
            if not row.wait("SCREEN E", 150):
                row.check("Windows starts in enhanced mode, start %d" % (n + 1), False)
                q.shot(str(args.work / "nowin.png"))
                break
            time.sleep(4)
            row.typed_on_i2c(True)
            if args.i2c:
                row.ps2()
            row.windows("Windows, start %d" % (n + 1), serves)
            q.shot(str(args.work / ("win%d.png" % n)))
            if args.keyboard:
                row.keyboard("Windows, start %d" % (n + 1))
            elif args.i2c:
                row.i2c("Windows, start %d" % (n + 1))
            if args.usb:
                row.usb("Windows, start %d" % (n + 1))
            if args.stick:
                q.key("f4", 0.5)
                row.copies("copies to the stick, start %d" % (n + 1), 2)
            q.key("f3", 1.0)                    # a DOS session, full screen
            if args.dos_error == "end":
                row.end_at_question()
                row.windows("Windows after the session's end", serves)
                break
            row.dos_error()
            row.dos("the DOS session", True if not args.no_dos_mouse else None, None)
            if not row.wait("ACTIVE", 30):
                q.shot(str(args.work / "noback.png"))
            time.sleep(3)
            if args.stick:
                row.copies("copies across the session's two ends", 2)
                if serves:
                    row.lines()
                    q.hmp("o /1 0x64 0xd4")     # a reset of the pad that nobody expects
                    q.hmp("o /1 0x60 0xff")
                    row.stroke()
                    took = row.wait("LAP take", 15)
                    row.check("the pad that lost its protocol is taken again, copies going on", took)
                    row.copies("copies across that", 2)
                q.key("f4", 0.5)
            row.windows("Windows after the session", serves)
            if args.keyboard:
                row.keyboard("Windows after the session")
                row.session_keys()
            elif args.i2c:
                row.i2c("Windows after the session")
            if args.usb:
                row.usb("Windows after the session")
            if args.windowed:
                row.in_window()
                row.windows("Windows after the window", serves)
            row.at = len(row.log.read_bytes())
            q.key("f2", 1.0)
            row.typed_on_i2c(False)
            row.dos("DOS after Windows", None if args.no_dos_mouse else True,
                    True if args.model == "pad" and not args.no1606 else None)
    except Exception as e:
        print("the reading ended: %r" % e)
        if row:
            row.bad.append("exception")
    finally:
        dosvm.kill(process)
    if row:
        steps = [line for line in row.log.read_text("latin-1").splitlines() if line.startswith("LAP ")]
        for line in steps:
            print(line)
    if row and args.stick:
        for n in range(args.rounds):
            try:
                same = fatimg.get(str(stick), "/DOS%d.DAT" % n) == big
            except Exception as e:
                same = repr(e)
            row.check("DOS writes the stick after Windows, end %d" % (n + 1), same is True, "" if same is True else same)
    good = row is not None and not row.bad
    print("%s, %d seconds" % ("PASS" if good else "FAIL", time.time() - started))
    if good:
        for image in (disk, str(stick)):
            if os.path.exists(image):
                os.unlink(image)
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
