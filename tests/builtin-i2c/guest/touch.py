#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Readings of an I2C touch screen in DOS in QEMU (design record 0062, section 10).

  touch.py --base DOS.img --work DIR --port N --driver DIR --platform DIR --tpos TPOS.COM
           --qemu QEMU --acpi TABLE.aml [--usb DIR] [--ctmouse CTMOUSE.EXE] [--kind touch|mtouch|mpen]
           [--high] [--rows ROW,ROW...]

The emulator is one with the i2c-hid test device, whose "frame" property puts fingers on the
glass; the table names the device at address 2Ch. DIR of --driver holds RDCULAP.SYS, its image,
the module and RDCULAPC.EXE. The rows, in order:

  corners   a finger at five places: INT 33h's position there
  tap       a tap: one press of the left button, at the finger; twice: two
  hold      a finger held still: one press of the right button
  drag      a finger that moves: the left button held, the position following
  keys      typed while the finger moves: each arrives once
  two       an I2C screen and a USB tablet by turns and together
  calibrate RDCULAPC.EXE against a panel whose X is mirrored and whose Y is short: the corners
            before, the program through its targets, the corners after
  restart   the same corners after Ctrl+Alt+Del: the fit out of RDCULAP.INI
  warm      (--serial, without --usb) a program's INT 19h: the next start takes the port again
  esc       RDCULAPC.EXE left with Esc in the middle: the fit and the file as before
  lone      RDCULAPC.EXE left alone: it ends by itself, about a minute later
  reset     RDCULAPC.EXE /RESET: the raw corners again
  noise     (--serial) bytes that are no reports for 12 seconds, keys typed meanwhile; the port is
            then given up: touches do nothing, and the keyboard goes on
  silence   (--serial) nothing for 20 seconds, then a touch
  windows   --winmouse RDCUMOUS.DRV on a base with Windows 3.x: standard mode, the arrow where the
            finger is, at three places; a menu opened by a tap; and the corners after Windows

A line for each: ok or FAIL and what was read. Exit 1 where one failed."""
import argparse
import os
import shutil
import socket
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "guests"))
import dosvm    # noqa: E402
import fatimg   # noqa: E402

FULL = 4095


class Panel:
    """A serial touch screen of ELO's SmartSet kind at the other end of the line."""
    def __init__(self, port):
        end = time.time() + 30
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), 5)
                break
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.3)
        self.at, self.first = None, True
        self.lock = threading.Lock()
        threading.Thread(target=self.stream, daemon=True).start()

    def send(self, status, x, y):
        p = [0x55, 0x54, status, x & 255, x >> 8, y & 255, y >> 8, 0, 0]
        self.s.sendall(bytes(p + [(0xAA + sum(p)) & 255]))

    def stream(self):
        while True:
            with self.lock:
                try:
                    if self.at:
                        self.send(1 if self.first else 2, *self.at)
                        self.first = False
                except OSError:
                    return
            time.sleep(0.03)

    def touch(self, at):
        with self.lock:
            try:
                if at:
                    self.send(1 if self.first else 2, *at)
                    self.first = False
                elif self.at:
                    self.send(4, *self.at)
                    self.first = True
            except OSError:                     # nobody reads the port any more
                pass
            self.at = at


PLACES = ((400, 400), (3700, 400), (400, 3700), (3700, 3700), (2048, 2048))


class Guest:
    def __init__(self, args):
        self.args = args
        self.failed = 0
        self.panel = lambda x, y: (x, y)
        args.work.mkdir(parents=True, exist_ok=True)
        disk = str(args.work / "disk.img")
        shutil.copyfile(args.base, disk)
        os.chmod(disk, 0o666)
        files = {"/RT/TPOS.COM": args.tpos.read_bytes(), "/RT/WARM.COM": b"\xCD\x19"}
        for folder, names in ((args.platform, ("PLATDRV.SYS", "PLATCORE.BIN", "PLAT.386")),
                              (args.driver, ("RDCULAP.SYS", "RDCULAP.BIN", "RDCULAPI.MOD", "RDCULAPC.EXE"))):
            for name in names:
                if (folder / name).is_file():
                    files["/RT/" + name] = (folder / name).read_bytes()
        free = False
        try:
            files["/RT/HIMEM.SYS"] = fatimg.get(disk, "/DOS/HIMEM.SYS")
            files["/RT/EMM386.EXE"] = fatimg.get(disk, "/DOS/EMM386.EXE")
        except Exception:
            free = True
            files["/RT/HIMEM.SYS"] = fatimg.get(disk, "/FREEDOS/BIN/HIMEMX.EXE")
            files["/RT/EMM386.EXE"] = fatimg.get(disk, "/FREEDOS/BIN/JEMM386.EXE")
        device = "DEVICEHIGH" if args.high else "DEVICE"
        config = ["DEVICE=C:\\RT\\HIMEM.SYS", "FILES=30"]
        if args.high:
            config += ["DEVICE=C:\\RT\\EMM386.EXE" + ("" if free else " RAM"), "DOS=HIGH,UMB"]
        if args.serial:
            config += [device + "=C:\\RT\\RDCULAP.SYS " + args.serial]
        else:
            config += [device + "=C:\\RT\\PLATDRV.SYS /NOPS2 /NOTP /NOKBC /NOSMB /NORELOC /COM1 /D /M:RDCULAPI",
                       device + "=C:\\RT\\RDCULAP.SYS /V"]
        if args.usb:
            for name in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
                files["/RT/" + name] = (args.usb / name).read_bytes()
            config.append(device + "=C:\\RT\\RDCUDOS.SYS")
        auto = ["@ECHO OFF", "PROMPT $P$G", "CD \\RT"]
        if args.ctmouse:
            files["/RT/CTMOUSE.EXE"] = args.ctmouse.read_bytes()
            auto.append("C:\\RT\\CTMOUSE.EXE /P")
        auto += ["MEM /C /P" if args.mem_list else "PAUSE", "TPOS"]
        for name in ("CONFIG.SYS", "FDCONFIG.SYS"):
            files["/" + name] = ("\r\n".join(config) + "\r\n").encode()
        for name in ("AUTOEXEC.BAT", "FDAUTO.BAT"):
            files["/" + name] = ("\r\n".join(auto) + "\r\n").encode()
        if args.winmouse:
            files["/WINDOWS/SYSTEM/RDCUMOUS.DRV"] = args.winmouse.read_bytes()
            ini = fatimg.get(disk, "/WINDOWS/SYSTEM.INI")
            if ini.count(b"mouse.drv=mouse.drv") != 1:
                sys.exit("SYSTEM.INI has no mouse.drv line of Windows' own")
            files["/WINDOWS/SYSTEM.INI"] = ini.replace(b"mouse.drv=mouse.drv", b"mouse.drv=rdcumous.drv")
            files["/RT/W.BAT"] = (b"@ECHO OFF\r\nSET TEMP=C:\\DOS\r\nPATH C:\\WINDOWS;C:\\DOS\r\nCD \\WINDOWS\r\n"
                                  b"WIN /%s\r\nCD \\RT\r\n" % args.win_mode.encode())
        for name, data in files.items():
            fatimg.put(disk, name, data)
        self.disk = disk
        extra = ["-L", str(Path(args.qemu).parent / "pc-bios"), "-device", "piix3-usb-uhci,id=usb"]
        if args.serial:
            extra += ["-chardev", "socket,id=line,host=127.0.0.1,port=%d,server=on,wait=off" % (args.port + 1),
                      "-serial", "chardev:line"]
        else:
            extra += ["-acpitable", "file=" + args.acpi, "-device", "dw-i2c-pci,id=i2c0,addr=0x15",
                      "-device", "i2c-hid,id=tp,bus=i2c0.0,address=0x2c,kind=%s,desc-reg=0x20" % args.kind]
        command = dosvm.qemu_command(disk, args.port, mem=args.mem, serial=str(args.work / "com1.log"), extra=extra)
        command[0] = args.qemu
        self.process = dosvm.start(command, str(args.work / "guest"))
        self.q = dosvm.Qmp(args.port)
        self.scratch = str(args.work / "text.bin")
        self.line = Panel(args.port + 1) if args.serial else None

    def start(self):
        """What the driver said, and past the pause."""
        if self.wait("ress any key", 120) or self.args.mem_list:
            print("\n".join("     | " + t for t in self.text() if "RDCU" in t or self.args.mem_list and t))
            self.q.key("spc", 0.5)
            for _ in range(4 if self.args.mem_list else 0):
                print("\n".join("     | " + t for t in self.text() if t))
                self.q.key("spc", 1)

    def text(self):
        return self.q.text(self.scratch)

    def wait(self, word, seconds):
        end = time.time() + seconds
        while time.time() < end:
            if any(word in line for line in self.text()):
                return True
            time.sleep(0.3)
        return False

    def frame(self, *fingers):
        """Fingers at places of the picture, through the panel's fault."""
        if self.line:
            self.line.touch(self.panel(*fingers[0]) if fingers else None)
            return
        if self.args.kind == "touch":           # its one finger is the emulator's mouse
            for line in self.q.hmp("info mice").splitlines():
                if "I2C HID" in line:
                    self.q.hmp("mouse_set " + line.split("#")[1].split(":")[0])
            if fingers:
                x, y = self.panel(*fingers[0])
                self.q.mouse_abs(x * 0x7FFF // FULL, y * 0x7FFF // FULL)
            self.q.mouse_button("left", bool(fingers))
            return
        text = ";".join("%d:1:%d:%d" % ((i,) + self.panel(x, y)) for i, (x, y) in enumerate(fingers))
        self.q.cmd("qom-set", path="/machine/peripheral/tp", property="frame", value=text)

    def values(self):
        line = self.text()[0]
        if not line.startswith("TPOS"):
            return None
        return {f.split("=")[0]: int(f.split("=")[1], 16) for f in line[5:].split()}

    def said(self, row, good, text):
        self.failed += not good
        print("%s %s: %s" % ("ok  " if good else "FAIL", row, text), flush=True)

    # INT 33h's text screen: 640 by 200
    def near(self, v, x, y, slack=14):
        return abs(v["X"] - x * 639 // FULL) <= slack and abs(v["Y"] - y * 199 // FULL) <= slack // 2

    def tap(self, x, y, seconds=0.1):
        self.frame((x, y))
        time.sleep(seconds)
        self.frame()
        time.sleep(0.9)

    def places(self, row, right=True):
        got, good = [], True
        for x, y in PLACES:
            self.frame((x, y))
            time.sleep(0.4)
            v = self.values()
            self.frame()
            time.sleep(0.8)
            got.append("%d,%d>%d,%d" % (x, y, v["X"], v["Y"]))
            good = good and self.near(v, x, y)
        self.said(row, good == right, " ".join(got))

    def corners(self):
        self.places("corners")

    def do_tap(self):
        a = self.values()
        self.tap(1000, 3000)
        b = self.values()
        self.tap(3000, 1000)
        self.tap(3000, 1000)
        c = self.values()
        good = b["L"] - a["L"] == 1 and c["L"] - b["L"] == 2 and c["R"] == a["R"] and not c["B"]
        good = good and self.near({"X": c["LX"], "Y": c["LY"]}, 3000, 1000)
        self.said("tap", good, "left %d then %d, right %d, last at %d,%d" % (
            b["L"] - a["L"], c["L"] - b["L"], c["R"] - a["R"], c["LX"], c["LY"]))

    def hold(self):
        a = self.values()
        self.tap(1500, 1500, 1.4)
        b = self.values()
        left, right = b["L"] - a["L"], b["R"] - a["R"]
        self.said("hold", (left, right) == ((1, 0) if self.line else (0, 1)) and not b["B"],
                  "left %d, right %d" % (b["L"] - a["L"], b["R"] - a["R"]))

    def drag(self):
        a = self.values()
        seen = set()
        for i in range(30):
            self.frame((600 + 100 * i, 2000))
            time.sleep(0.05)
            seen.add(self.values()["B"])
        time.sleep(0.3)
        b = self.values()
        self.frame()
        time.sleep(0.6)
        c = self.values()
        good = b["B"] == 1 and c["B"] == 0 and c["L"] - a["L"] == 1 and self.near(b, 3500, 2000) and seen <= {0, 1}
        self.said("drag", good, "held %d at %d,%d, then %d; presses %d" % (b["B"], b["X"], b["Y"], c["B"], c["L"] - a["L"]))

    def keys(self):
        want = "the quick brown fox 0123456789"
        before = self.text()[1][5:]
        for i, ch in enumerate(want):
            self.frame((500 + 90 * i, 1000 + 40 * i))
            self.q.key(dosvm.KEYMAP.get(ch, ch), 0.06)
        self.frame()
        time.sleep(0.5)
        got = self.text()[1][5 + len(before):]
        self.said("keys", got.strip() == want, repr(got))

    def noise(self):
        want = "still typing here"
        before = self.text()[1][5:]
        a = self.values()
        start = time.time()
        while time.time() - start < 12:
            for ch in want:
                with self.line.lock:
                    try:
                        self.line.s.sendall(bytes(range(1, 60)))
                    except OSError:             # nobody reads the port any more
                        time.sleep(0.05)
                if len(self.text()[1][5 + len(before):]) < len(want):
                    self.q.key(dosvm.KEYMAP.get(ch, ch), 0.06)
        time.sleep(1)
        self.tap(1000, 1000)
        b = self.values()
        got = self.text()[1][5 + len(before):].strip()
        self.said("noise", got == want and (a["X"], a["L"]) == (b["X"], b["L"]) and not b["B"],
                  "%r, at %d,%d before and %d,%d after a touch" % (got, a["X"], a["Y"], b["X"], b["Y"]))
        self.q.type("on", 0.1)
        self.said("keyboard", self.text()[1].endswith("on"), repr(self.text()[1][-6:]))

    def silence(self):
        time.sleep(20)
        self.places("silence")

    def two(self):
        if not self.args.usb:
            return
        self.q.cmd("device_add", driver="usb-tablet", id="ut", bus="usb.0")
        time.sleep(4)
        for line in self.q.hmp("info mice").splitlines():
            if "Tablet" in line:
                self.q.hmp("mouse_set " + line.split("#")[1].split(":")[0])
        self.q.mouse_abs(8000, 8000)
        time.sleep(0.5)
        a = self.values()
        self.frame((3000, 3000))
        time.sleep(0.5)
        b = self.values()
        self.frame()
        time.sleep(0.8)
        c = self.values()
        self.q.mouse_abs(16000, 8000)
        time.sleep(0.5)
        d = self.values()
        self.q.mouse_button("left", True)       # one holds a button, the other taps
        time.sleep(0.3)
        self.tap(1000, 1000)
        e = self.values()
        self.q.mouse_button("left", False)
        time.sleep(0.4)
        f = self.values()
        self.q.cmd("device_del", id="ut")
        time.sleep(1.5)
        self.tap(3000, 3000)
        g = self.values()
        good = (self.near(a, 1000, 1000) and self.near(b, 3000, 3000) and self.near(c, 3000, 3000)
                and self.near(d, 2000, 1000) and e["B"] == 1 and f["B"] == 0 and not c["B"] and g["B"] == 0
                and self.near({"X": g["LX"], "Y": g["LY"]}, 3000, 3000))
        self.said("two", good, " ".join("%d,%d/%d" % (v["X"], v["Y"], v["B"]) for v in (a, b, c, d, e, f, g)))

    def command(self, text):
        """Out of TPOS to the prompt, and a line typed there."""
        self.q.key("esc", 0.6)
        self.q.type("cls\n", 0.08)
        self.q.type(text + "\n", 0.08)

    def tpos(self):
        self.q.type("cls\n", 0.08)
        self.q.type("tpos\n", 0.08)
        return self.wait("TPOS", 10)

    def target(self):
        """Where the program's mark stands, in the panel's units."""
        for y, line in enumerate(self.text()):
            for x, ch in enumerate(line):
                if ch == "+":
                    return (2 * x + 1) * FULL // 160, (2 * y + 1) * FULL // 50
        return None

    def through(self, targets=5):
        last = None
        for i in range(targets):
            end = time.time() + 15
            while time.time() < end:
                at = self.target()
                if at and at != last:
                    break
                time.sleep(0.2)
            else:
                return i
            last = at
            time.sleep(0.4)
            if i == 1:
                self.q.shot(str(self.args.work / "target.png"))
            self.frame(at)
            time.sleep(1.2)
            self.frame()
        return targets

    def calibrate(self):
        self.panel = lambda x, y: (FULL - x, 300 + y * 3300 // FULL)
        self.places("panel", False)
        self.command("rdculapc")
        n = self.through()
        done = self.wait("saved", 10)
        self.q.shot(str(self.args.work / "calibrated.png"))
        lines = [t for t in self.text() if t]
        self.said("calibrate", n == 5 and done, "targets %d, %r" % (n, lines[-3:]))
        self.tpos()
        self.places("calibrated")
        self.do_tap()

    def warm(self):
        self.command("warm")
        up = self.wait("ress any key", 60)
        self.said("warm", up and self.wait("RDCULAP: touch screen on COM", 1), repr([t for t in self.text() if t][-3:]))

    def restart(self):
        self.q.key("ctrl-alt-delete", 0.5)
        time.sleep(6)
        self.start()
        up = self.wait("TPOS", 120)
        time.sleep(3)
        self.places("restart" if up else "restart, no prompt")

    def esc(self):
        self.command("rdculapc")
        n = self.through(2)
        self.q.key("esc", 1.0)
        good = self.wait("RT>", 5)
        lines = [t for t in self.text() if t]
        self.said("esc", n == 2 and good, repr(lines[-3:]))
        self.tpos()
        self.places("after esc")

    def lone(self):
        self.command("rdculapc")
        self.through(1)
        start = time.time()
        good = self.wait("RT>", 100)
        spent = time.time() - start
        self.said("lone", good and 50 < spent < 80, "left after %d s" % spent)
        self.tpos()
        self.places("after lone")

    def reset(self):
        self.command("rdculapc /reset")
        if self.wait("+", 1) or self.wait("ouch", 3):
            self.tap(2000, 2000, 0.8)
        time.sleep(1)
        self.said("reset", self.wait("RT>", 5), repr([t for t in self.text() if t][-3:]))
        self.tpos()
        self.places("after reset", False)
        self.panel = lambda x, y: (x, y)
        self.places("after reset, a good panel")


    def picture(self, name):
        """The screen as (width, height, rows of RGB bytes)."""
        path = str(self.args.work / (name + ".ppm"))
        self.q.cmd("screendump", filename=path)
        data = open(path, "rb").read()
        head = data.split(b"\n", 3)
        width, height = map(int, head[1].split())
        return width, height, head[3]

    @staticmethod
    def changed(a, b):
        """The pixels that differ."""
        width, height = a[0], a[1]
        if (width, height) != (b[0], b[1]):
            return None
        out = []
        for y in range(height):
            one, two = (p[2][y * width * 3:(y + 1) * width * 3] for p in (a, b))
            if one != two:
                out += [(x, y) for x in range(width) if one[3 * x:3 * x + 3] != two[3 * x:3 * x + 3]]
        return out

    def windows(self):
        self.command("w")
        time.sleep(self.args.windows_wait)
        if self.args.win_mode == "3":
            self.tap(500, 3500)                 # it reaches nobody
            self.q.shot(str(self.args.work / "win.png"))
            return self.leave()
        spots = ((500, 3500), (3500, 3000), (2100, 3800))
        shots = []
        for i, (x, y) in enumerate(spots):
            self.frame((x, y))
            time.sleep(0.4)
            self.frame()                        # a tap that moves nothing under the arrow
            time.sleep(1.2)
            shots.append(self.picture("win-%d" % i))
        good, text = shots[0][0] >= 640, []
        for i in (1, 2):
            diff = self.changed(shots[i - 1], shots[i])
            around = []
            for x, y in (spots[i - 1], spots[i]):
                px, py = x * shots[0][0] // FULL, y * shots[0][1] // FULL
                around.append([d for d in diff or () if -4 <= d[0] - px <= 24 and -4 <= d[1] - py <= 28])
            text.append("%d of %d+%d changed pixels at the two places" % (len(diff or ()), len(around[0]), len(around[1])))
            good = good and all(around) and len(around[0]) + len(around[1]) >= len(diff) * 9 // 10
        self.said("windows", good, "; ".join(text))
        self.q.shot(str(self.args.work / "win.png"))
        if self.args.menu:
            x, y = map(int, self.args.menu.split(","))
            before = self.picture("win-3")
            self.tap(x, y)
            diff = self.changed(before, self.picture("win-4"))
            below = [d for d in diff if d[1] > y * before[1] // FULL + 14 and d[0] < x * before[0] // FULL + 250]
            self.said("menu", len(below) > 3000, "%d pixels below its name" % len(below))
            self.q.shot(str(self.args.work / "menu.png"))
            self.q.key("esc", 0.5)
            self.q.key("esc", 0.5)
        self.leave()

    def leave(self):
        self.q.key("alt-f4", 2)
        self.q.key("ret", 1)
        back = self.wait("RT>", 30)
        time.sleep(4)
        self.said("windows left", back, "prompt")
        self.tpos()
        self.places("after windows")
        self.do_tap()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("base", "qemu", "acpi"):
        p.add_argument("--" + name, required=True)
    for name in ("work", "driver", "platform", "tpos"):
        p.add_argument("--" + name, required=True, type=Path)
    p.add_argument("--port", required=True, type=int)
    p.add_argument("--usb", type=Path)
    p.add_argument("--ctmouse", type=Path)
    p.add_argument("--winmouse", type=Path)
    p.add_argument("--mem-list", action="store_true", help="MEM /C /P's list in the log")
    p.add_argument("--win-mode", default="S", help="3: 386 enhanced mode, where no touch is looked for")
    p.add_argument("--menu", help="X,Y: a menu's name in Windows, in the panel's units, to be tapped")
    p.add_argument("--serial", help="the switch /SERIAL:... in place of the I2C device; the kind is the controller")
    p.add_argument("--mem", type=int, default=32)
    p.add_argument("--windows-wait", type=float, default=40)
    p.add_argument("--kind", default="mtouch")
    p.add_argument("--high", action="store_true")
    p.add_argument("--rows", default="corners,tap,hold,drag,keys,two")
    args = p.parse_args()
    guest = Guest(args)
    try:
        guest.start()
        if not guest.wait("TPOS", 120):
            guest.said("start", False, repr([t for t in guest.text() if t][-8:]))
            return 1
        time.sleep(4)
        for row in args.rows.split(","):
            getattr(guest, {"tap": "do_tap"}.get(row, row))()
        guest.q.shot(str(args.work / "end.png"))
        guest.q.hmp("quit")
    finally:
        dosvm.kill(guest.process)
    return 1 if guest.failed else 0


if __name__ == "__main__":
    sys.exit(main())
