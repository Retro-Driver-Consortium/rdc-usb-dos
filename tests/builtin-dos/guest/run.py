#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""One reading of the built-in DOS driver in QEMU: the pointer moved and the keyboard typed at
together, through a whole MKTST run (mktst.asm).

  run.py --base DOS.img --work DIR --port N [--driver OUTDIR] --pointer mouse|bios
         --mktst MKTST.COM [--ctmouse CTMOUSE.EXE] [--pad] [--qemu QEMU] [--extra ARGS...]

--config high loads HIMEM.SYS, EMM386 (or JEMM386) with upper memory, and the driver with
DEVICEHIGH; --config low the same with DEVICE. --gestures (with --pad) moves, taps, presses the
pad's buttons and scrolls with two fingers in place of the typing, and prints a line for each.
--restart cad|int19 restarts the PC first and reads the pad's mode where the driver is not yet
loaded again; cad-again restarts and then reads as usual. int19 then goes on in the second
start: the driver loads again, the pointer and the keyboard are read, and a command is typed
at the prompt; --starts N has N restarts by INT 19h in a row before that. --usb DIR loads the
RDCUDOS.SYS of DIR, after the built-in driver's line where there is one; --stacks S gives
STACKS=S, --dos-high DOS=HIGH without a memory manager. --config after loads the memory manager below the driver's line: the keyboard
is read and the driver's line that it is off looked for. --minutes M reads the pointer for M minutes, the
mouse moved --rate times a second, in MKTST runs one after another, each of which must see
it; --busy FILE.COM is run first (busy.asm: it keeps INT 08h busy). --windows r|s|3 starts
the base's Windows in that mode, reads the pointer there by screenshots, types, leaves it and
reads MKTST after it; --windows-now starts it right after the mouse driver, with no pause; Windows 3.0 needs --mem 16 or less for standard mode. A --driver folder that holds
RDCHDRV.SYS is rdc-winhid's own DOS driver, for a comparison.

--usb DIR loads RDCUDOS.SYS and RDCUCORE.BIN after the driver, --usb-first before it. --pointer
none loads no mouse driver, so that INT 33h is RDCUDOS.SYS's. --usb-mouse and --usb-keyboard
put these devices on a UHCI controller, the mouse once the drivers are loaded; keys then come
from the USB keyboard. --both (with --pad
and --usb-mouse) moves and scrolls the pad, then moves and clicks the USB mouse, then both, then
the pad with the USB mouse pulled out, and prints a line for each. --wheel asks for the wheel. --chain prints DOS's device chain, read from
the guest's memory. --winmouse RDCUMOUS.DRV puts that driver in the place of Windows' own mouse
driver; --take TAKE74.COM (with --pad) is a program that takes INT 74h away and gives it back, twice,
and the pad's mode and motion are read each time. --usb-at-power-on puts the USB mouse there
from the start, as most PCs have it. --mouse-driver FILE.COM is loaded in place of CTMOUSE. --twice loads the driver a second time, which is refused, and ANSI.SYS after
it, over the memory the refused one gave back.

With --pad the motion is a finger on the Synaptics model (-device synpad,id=syn0 among the
extra arguments), in an emulator that has it.

Without --driver the reading is the control: the same guest with no built-in driver. The base
is copied into DIR and never written."""

import argparse
from pathlib import Path
import shutil
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "guests"))
import dosvm  # noqa: E402
import fatimg  # noqa: E402

TYPED = "thequickbrownfoxjumpsoverthelazydog0123456789"


PAD = "/machine/peripheral/syn0"


def touch(q, frame):
    q.cmd("qom-set", path=PAD, property="touch", value=frame)


PHASES = ("before", "stroke", "tap", "left", "right", "scroll")


def gestures(q):
    def frame(text, seconds):
        touch(q, text)
        time.sleep(seconds)

    def mark():
        frame("", 1.0)
        q.key("comma", 0.5)

    q.key("comma", 0.5)         # the first line: what came before the gestures
    frame("250:400", 0.3)
    for i in range(1, 21):
        frame("%d:400" % (250 + 10 * i), 0.05)
    time.sleep(0.3)
    mark()
    frame("300:400", 0.08)
    mark()
    frame("b=1", 0.3)
    mark()
    frame("b=2", 0.3)
    mark()
    frame("f=2 400:250", 0.3)
    for i in range(1, 21):
        frame("f=2 400:%d" % (250 + 25 * i), 0.05)
    mark()


BOTH = ("before", "pad", "pad scroll", "usb", "together", "usb pulled")


def choose_mouse(q, usb):
    """The emulator gives motion to one mouse at a time."""
    for line in q.hmp("info mice").splitlines():
        if ("HID Mouse" in line) == usb and "#" in line:
            q.hmp("mouse_set %s" % line.split("#")[1].split(":")[0])


def both(q):
    def usb(n):
        for _ in range(n):
            q.mouse_move(5, 3)
            time.sleep(0.04)

    def mark():
        touch(q, "")
        time.sleep(1.0)
        q.key("comma", 0.5)

    def stroke(usb_too=False):
        touch(q, "250:400")
        time.sleep(0.3)
        for i in range(1, 21):
            touch(q, "%d:400" % (250 + 10 * i))
            time.sleep(0.05)
            if usb_too:                 # the pad moves along X, the USB mouse along Y
                q.mouse_move(0, 3)
        time.sleep(0.3)

    choose_mouse(q, False)
    q.key("comma", 0.5)
    stroke()
    mark()
    touch(q, "f=2 400:250")
    time.sleep(0.3)
    for i in range(1, 21):
        touch(q, "f=2 400:%d" % (250 + 25 * i))
        time.sleep(0.05)
    mark()
    choose_mouse(q, True)
    usb(20)
    q.hmp("mouse_button 1")
    time.sleep(0.3)
    q.hmp("mouse_button 0")
    mark()
    stroke(True)
    mark()
    q.cmd("device_del", id="um")      # the USB mouse pulled out: the pad goes on
    time.sleep(1.0)
    choose_mouse(q, False)
    stroke()
    mark()


def take(q):
    """Another program's INT 74h handler, on and off by Scroll Lock, twice; keys typed all the
    while. True where the pad is a plain mouse under it, comes back once, and then stays one."""
    def mode():
        return bool(q.cmd("qom-get", path=PAD, property="mode") & 0x80)

    def stroke():
        touch(q, "250:400")
        time.sleep(0.3)
        for i in range(1, 21):
            touch(q, "%d:400" % (250 + 10 * i))
            time.sleep(0.05)
        touch(q, "")
        time.sleep(0.5)

    q.key("comma", 0.5)
    stroke()
    good = mode()
    print("at first: the pad in its own protocol: %s" % mode())
    for n, back in enumerate((True, False)):
        q.key("scroll_lock", 0.2)
        start = time.time()
        while mode() and time.time() - start < 5:
            time.sleep(0.02)
        print("taken: a plain mouse after %.2f s: %s" % (time.time() - start, not mode()))
        good = good and not mode()
        q.type("abcdefgh"[4 * n:4 * n + 4], 0.1)
        stroke()
        q.key("scroll_lock", 2.5)
        print("given back: the pad in its own protocol: %s" % mode())
        good = good and mode() == back
        q.key("comma", 0.5)             # what the taker let through does not count
        stroke()
        q.key("comma", 0.5)
    return good


def both_ok(phases, args):
    """Each device moves the pointer by itself, the USB button is pressed once, a scroll is
    counted where the wheel was asked for, and no scroll types an arrow key."""
    if len(phases) != len(BOTH):
        return False
    got = [{f.split("=")[0]: int(f.split("=")[1], 16) for f in line[3:].split()} for line in phases]
    pad, scroll, usb, together, pulled = got[1:]
    ok = (pad["E"] and pad["SX"] and usb["E"] and usb["SX"] and usb["SY"] and usb["L"] == 1
          and pulled["E"] and pulled["SX"]
          and not pad["L"] and together["SX"] and together["SY"] and not any(g["B"] for g in got))
    if args.wheel:
        ok = ok and scroll["W"] and not pad["W"] and not usb["W"]
    return bool(ok and not any(g["U"] or g["D"] for g in got))


def headers(q, args):
    """DOS's device chain from the guest's memory: the NUL device's header is looked for by
    its name; its first field leads to the driver loaded last. Its address, and of each
    header after it the segment, the offset, the name and the eight bytes after that."""
    path = args.work / "low.bin"
    q.cmd("memsave", val=0, size=0x100000, filename=str(path))
    memory = path.read_bytes()
    at = memory.find(b"NUL     ", 0x700) - 10
    out, nul = [], at
    for _ in range(64):
        off, seg = (int.from_bytes(memory[at + i:at + i + 2], "little") for i in (0, 2))
        if off == 0xFFFF:
            return nul, out
        at = seg * 16 + off
        out.append((seg, off, memory[at + 10:at + 18], memory[at + 18:at + 26]))
    out.append((0, 0, b"no end", b""))
    return nul, out


def chain(q, args):
    nul, found = headers(q, args)
    print("NUL's header at %05X" % nul)
    for seg, off, name, after in found:
        print("  %04X:%04X %r %s" % (seg, off, name, after.hex()))
    print("the chain ends after %d headers" % len(found))


def vectors(args):
    """INT 15h, 33h and 74h in the memory chain() has saved, each followed as far as sharing
    headers lead, with the first bytes of the handler where that ends."""
    memory = (args.work / "low.bin").read_bytes()
    for number in (0x15, 0x33, 0x74):
        off, seg = (int.from_bytes(memory[number * 4 + i:number * 4 + i + 2], "little") for i in (0, 2))
        way = []
        for _ in range(8):
            at = seg * 16 + off
            way.append("%04X:%04X" % (seg, off))
            if memory[at] != 0xEB or memory[at + 6:at + 8] != b"KB":
                break
            off, seg = (int.from_bytes(memory[at + 2 + i:at + 4 + i], "little") for i in (0, 2))
        print("INT %02Xh %s, then %s" % (number, " > ".join(way), memory[at:at + 24].hex()))


def windows(q, args, wait):
    """Windows up: the pointer moved and the screen compared, a key typed, Windows left."""
    def move(sign):
        if args.pad:
            touch(q, "")
            time.sleep(0.3)
            for i in range(20):
                touch(q, "%d:%d" % (300 + sign * 12 * i, 400 + sign * 8 * i))
                time.sleep(0.05)
            touch(q, "")
        else:
            for _ in range(20):
                q.mouse_move(sign * 6, sign * 4)
                time.sleep(0.05)

    def shot(name):
        time.sleep(2)
        if args.pad:
            print("%s: the pad in its own protocol: %s"
                  % (name, bool(q.cmd("qom-get", path=PAD, property="mode") & 0x80)))
        path = args.work / (name + ".png")
        q.shot(str(path))
        return path.read_bytes()

    time.sleep(args.windows_wait)
    if args.usb_mouse:
        choose_mouse(q, False)
    first = shot("win-before")
    move(1)
    second = shot("win-moved")
    move(-1)
    move(-1)
    third = shot("win-back")
    print("windows: the screen %s with the pointer moved, %s moved back"
          % ("changes" if first != second else "does not change",
             "changes" if second != third else "does not change"))
    usb = True
    if args.usb_mouse:
        choose_mouse(q, True)
        for _ in range(20):
            q.mouse_move(6, 4)
            time.sleep(0.05)
        fourth = shot("win-usb")
        choose_mouse(q, False)
        usb = third != fourth
        if args.windows == "3":                 # its USB devices need RDCUENH.386, not here
            usb = True
            print("windows: the USB mouse is not judged in enhanced mode")
        else:
            print("windows: the screen %s with the USB mouse moved" % ("changes" if usb else "does not change"))
    closed = shot("win-closed")
    q.key("alt-f", 1.0)         # Program Manager, File
    menu = shot("win-menu") != closed
    q.key("esc", 0.5)
    q.key("esc", 0.5)
    menu = menu and shot("win-escaped") == closed       # nothing else has changed the screen
    print("windows: the File menu %s" % ("opens and closes" if menu else "does not answer the keyboard"))
    q.key("alt-f4", 1.5)
    q.key("ret", 1.0)
    return first != second and second != third and usb and menu


def long_run(q, args, wait, look):
    """MKTST after MKTST, the mouse moved at args.rate a second all the while."""
    results = []
    end = time.time() + 60 * args.minutes
    scratch = str(args.work / "text.bin")
    while time.time() < end:
        if not wait("GO", 90):
            print("no GO")
            return False
        start, n = time.time(), 0
        while time.time() - start < 35:
            q.mouse_move(3 if n & 64 else -2, 2 if n & 32 else -1)
            n += 1
            time.sleep(max(0, start + n / args.rate - time.time()))
        q.key("a", 0.3)
        q.key("esc", 0.3)
        if not wait("END", 60):
            print("no END")
            return False
        screen = "\n".join(q.text(scratch))
        values = dict(line.split("=", 1) for line in screen.split("\n") if "=" in line)
        results.append((int(values.get("EVENTS", "0"), 16), values.get("KEYS", ""),
                        n / (time.time() - start)))
        print("run %d: events %d, keys %r, moves a second %.1f" % ((len(results),) + results[-1]),
              flush=True)
        q.type("cls\n", 0.05)
        q.type("c:\\rt\\mktst%s\n" % (" b" if args.pointer == "bios" else ""), 0.05)
    # every run sees as much as the best: a pointer switched off part of the time is short
    most = max(events for events, _, _ in results)
    return all(events > max(10, 0.9 * most) and keys == "a" for events, keys, _ in results)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--base", required=True)
    p.add_argument("--work", required=True, type=Path)
    p.add_argument("--port", required=True, type=int)
    p.add_argument("--driver", type=Path)
    p.add_argument("--pointer", choices=("mouse", "bios", "none"), required=True)
    p.add_argument("--usb", type=Path)
    p.add_argument("--mouse-driver", type=Path)
    p.add_argument("--winmouse", type=Path)
    p.add_argument("--take", type=Path)
    for name in ("usb-first", "usb-mouse", "usb-keyboard", "both", "wheel", "chain", "twice", "usb-at-power-on", "windows-now"):
        p.add_argument("--" + name, action="store_true")
    p.add_argument("--mktst", required=True, type=Path)
    p.add_argument("--ctmouse", type=Path)
    p.add_argument("--qemu")
    p.add_argument("--pad", action="store_true")
    p.add_argument("--config", choices=("plain", "low", "high", "after"), default="plain")
    p.add_argument("--minutes", type=float, default=0)
    p.add_argument("--rate", type=float, default=91)
    p.add_argument("--busy", type=Path)
    p.add_argument("--windows", choices=("r", "s", "3"))
    p.add_argument("--mem", type=int, default=32)
    p.add_argument("--windows-wait", type=float, default=40)
    p.add_argument("--gestures", action="store_true")
    p.add_argument("--restart", choices=("cad", "int19", "fe", "cad-again"))
    p.add_argument("--starts", type=int, default=1)
    p.add_argument("--stacks")
    p.add_argument("--dos-high", action="store_true")
    p.add_argument("--extra", nargs=argparse.REMAINDER, default=[])
    args = p.parse_args()
    if args.gestures and args.both:
        p.error("--gestures and --both each have a verdict of their own")

    args.work.mkdir(parents=True, exist_ok=True)
    disk = str(args.work / "disk.img")
    shutil.copyfile(args.base, disk)
    config = ["DEVICE=C:\\RT\\HIMEM.SYS", "FILES=30"]
    files = {"/RT/MKTST.COM": args.mktst.read_bytes()}
    base_dos = "/DOS/HIMEM.SYS"

    def first_of(*paths):
        """The first of the files the base holds (MS-DOS, Windows 98's MS-DOS 7.1, FreeDOS)."""
        for path in paths[:-1]:
            try:
                return fatimg.get(disk, path)
            except Exception:
                pass
        return fatimg.get(disk, paths[-1])

    files["/RT/HIMEM.SYS"] = first_of(base_dos, "/WINDOWS/HIMEM.SYS", "/FREEDOS/BIN/HIMEMX.EXE")
    if args.config != "plain":
        try:
            files["/RT/EMM386.EXE"] = first_of("/DOS/EMM386.EXE", "/WINDOWS/EMM386.EXE")
            manager = "DEVICE=C:\\RT\\EMM386.EXE RAM"
        except Exception:
            files["/RT/EMM386.EXE"] = fatimg.get(disk, "/FREEDOS/BIN/JEMM386.EXE")
            manager = "DEVICE=C:\\RT\\EMM386.EXE"
        if args.config != "after":
            config[1:1] = [manager, "DOS=HIGH,UMB"]
    if args.driver:
        sys_name, core = "RDCULAP.SYS", "RDCULAP.BIN"
        if (args.driver / "RDCHDRV.SYS").is_file():
            sys_name, core = "RDCHDRV.SYS", "RDCHCORE.BIN"
        # what the folder has: a package without its image, or with a module, is a reading too;
        # RDCULAP.386 is offered to Windows at 1605h
        for name in (sys_name, core, "RDCULAPI.MOD", "RDCULAP.386"):
            if (args.driver / name).is_file():
                files["/RT/" + name] = (args.driver / name).read_bytes()
        verb = "DEVICEHIGH" if args.config == "high" else "DEVICE"
        config.append("%s=C:\\RT\\%s /V" % (verb, sys_name))
    if args.twice:
        files["/RT/ANSI.SYS"] = first_of("/DOS/ANSI.SYS", "/WINDOWS/COMMAND/ANSI.SYS",
                                         "/FREEDOS/BIN/NANSI.SYS")
        config += [config[-1], "DEVICE=C:\\RT\\ANSI.SYS"]
    if args.usb:
        for name in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
            files["/RT/" + name] = (args.usb / name).read_bytes()
        config.insert(len(config) - (1 if args.usb_first else 0),
                      "%s=C:\\RT\\RDCUDOS.SYS" % ("DEVICEHIGH" if args.config == "high" else "DEVICE"))
    if args.stacks:
        config.append("STACKS=" + args.stacks)
    if args.dos_high:
        config.insert(1, "DOS=HIGH")
    if args.config == "after":
        config.append(manager)
    auto = ["@ECHO OFF", "PROMPT $P$G"]
    if args.restart in ("int19", "fe"):
        # INT 19h; or the controller's reset, FEh to port 64h
        files["/RT/REBOOT.COM"] = (b"\xcd\x19" if args.restart == "int19"
                                   else b"\xb0\xfe\xe6\x64\xf4\xeb\xfd")
        auto += ["IF NOT EXIST C:\\RT\\S%d GOTO R%d" % (n, n) for n in range(args.starts)]
        auto.append("GOTO SECOND")
        for n in range(args.starts):
            auto += [":R%d" % n, "ECHO x>C:\\RT\\S%d" % n, "CLS", "C:\\RT\\REBOOT.COM"]
        auto += [":SECOND", "ECHO SECONDSTART"]
    if args.busy:
        files["/RT/BUSY.COM"] = args.busy.read_bytes()
        auto.append("C:\\RT\\BUSY.COM")
    if args.take:
        files["/RT/TAKE74.COM"] = args.take.read_bytes()
    if args.config != "plain" and not args.usb:     # its lines would push the driver's off the screen
        auto.append("MEM /C")
    if args.pointer == "mouse":
        if args.mouse_driver:
            files["/RT/MOUSE.COM"] = args.mouse_driver.read_bytes()
            auto.append("C:\\RT\\MOUSE.COM")
        else:
            files["/RT/CTMOUSE.EXE"] = args.ctmouse.read_bytes()
            auto.append("C:\\RT\\CTMOUSE.EXE /P")
    if args.take:
        auto.append("C:\\RT\\TAKE74.COM")
    if args.windows:
        auto += ([] if args.windows_now else ["PAUSE"]) + ["SET TEMP=C:\\DOS", "PATH C:\\WINDOWS;C:\\DOS", "C:", "CD \\WINDOWS",
                 "WIN /%s" % args.windows.upper(), "CD \\", "ECHO BACK"]
    if args.winmouse:
        files["/WINDOWS/SYSTEM/RDCUMOUS.DRV"] = args.winmouse.read_bytes()
        ini = fatimg.get(disk, "/WINDOWS/SYSTEM.INI")
        if ini.count(b"mouse.drv=mouse.drv") != 1:
            sys.exit("SYSTEM.INI has no mouse.drv line of Windows' own")
        files["/WINDOWS/SYSTEM.INI"] = ini.replace(b"mouse.drv=mouse.drv", b"mouse.drv=rdcumous.drv")
    auto.append("C:\\RT\\MKTST.COM" + (" B" if args.pointer == "bios" else " W" if args.wheel else ""))
    auto.append("ECHO FIN")
    for name in ("CONFIG.SYS", "FDCONFIG.SYS"):
        files["/" + name] = ("\r\n".join(config) + "\r\n").encode("ascii")
    for name in ("AUTOEXEC.BAT", "FDAUTO.BAT"):
        files["/" + name] = ("\r\n".join(auto) + "\r\n").encode("ascii")
    for name, data in files.items():
        fatimg.put(disk, name, data)

    extra = list(args.extra)
    if args.usb or args.usb_mouse or args.usb_keyboard:    # without a controller RDCUDOS.SYS goes
        extra += ["-device", "piix3-usb-uhci,id=usb"]
    if args.usb_keyboard:
        extra += ["-device", "usb-kbd,bus=usb.0"]
    if args.usb_at_power_on:
        extra += ["-device", "usb-mouse,id=um,bus=usb.0"]
    if args.restart == "cad":
        extra += ["-action", "reboot=shutdown,shutdown=pause"]
    command = dosvm.qemu_command(disk, args.port, mem=args.mem, extra=extra)
    if args.qemu:
        command[0] = args.qemu
    started = time.time()
    process = dosvm.start(command, str(args.work / "guest"))
    seen = []
    result = 1
    try:
        q = dosvm.Qmp(args.port)
        scratch = str(args.work / "text.bin")

        def look():
            screen = q.text(scratch)
            for line in screen:
                if line and line not in seen:
                    seen.append(line)
            return screen

        def wait(word, seconds, whole=True):
            """A line of the screen that is the word, or, with whole False, has it."""
            end = time.time() + seconds
            while time.time() < end:
                lines = look()
                if word in lines or not whole and any(word in line for line in lines):
                    return True
                time.sleep(0.5)
            return False

        def restarted():
            mode = q.cmd("qom-get", path=PAD, property="mode")
            print("pad mode after the restart was asked for: %d" % mode)
            log = (args.work / "guest.qemu.log").read_text(errors="replace").splitlines()
            print("\n".join(line for line in log[-20:]))
            return 0 if not mode & 0x80 else 1      # not absolute: the pad as a mouse

        if args.restart in ("int19", "fe"):
            # the pad's mode as the second start begins, where the driver is not yet loaded
            # again; then the second start's own line, after which the reading goes on
            end = time.time() + 90 + 30 * args.starts
            gone = False
            checked = args.restart == "fe"      # no code of the driver runs at that reset
            banners = ("Starting MS-DOS", "FreeDOS kernel")
            first = True
            while time.time() < end:
                screen = "\n".join(q.text(scratch))
                banner = any(word in screen for word in banners)
                if args.pad and args.driver and not checked:
                    mode = q.cmd("qom-get", path=PAD, property="mode")
                    first = first and mode == 0
                    gone = gone or (not first and not banner)
                    if gone and banner:
                        result = restarted()
                        checked = True
                        if result:
                            break
                if "SECONDSTART" in screen:
                    judged = args.pad and args.driver and args.restart == "int19"
                    result = result if judged else 0
                    break
                time.sleep(0.1)
            else:
                print("no second start seen")
                result = 1
            if result:
                print("\n".join(q.text(scratch)))
                q.shot(str(args.work / "end.png"))
                q.hmp("quit")
                return result
        if args.restart in ("cad", "cad-again") and wait("GO", 90):
            time.sleep(2)
            print("pad mode before: %d" % q.cmd("qom-get", path=PAD, property="mode"))
            q.key("ctrl-alt-delete", 0.5)
            if args.restart == "cad":
                end = time.time() + 30
                while time.time() < end and q.status() == "running":
                    time.sleep(0.2)
                print("guest state: %s" % q.status())
                result = restarted() if q.status() != "running" else 1
                q.hmp("quit")
                return result
            while "GO" in q.text(scratch):
                time.sleep(0.2)
            seen.clear()
        if args.usb_mouse and not args.usb_at_power_on:
            # plugged in once the drivers are there: SeaBIOS gives the BIOS's pointing calls to
            # a USB mouse it has seen itself, and the PS/2 device then gets none of them
            end = time.time() + (15 if args.windows_now else 60)
            while time.time() < end and not (args.usb and wait("RDCUDOS: drives", 0.1, False)
                                             or wait("GO", 0.1) or wait("Press any key", 0.1, False)):
                pass
            q.cmd("device_add", driver="usb-mouse", id="um", bus="usb.0")
        windows_ok = None
        if args.windows:
            if not args.windows_now:
                wait("Press any key", 60, False)        # the start's lines, before Windows covers them
                time.sleep(1)
                q.key("ret", 0.5)
            windows_ok = windows(q, args, wait)
        if args.minutes:
            ok = long_run(q, args, wait, look)
            look()
            q.shot(str(args.work / "end.png"))
            q.hmp("quit")
            print("\n".join(seen))
            print("%s, %d seconds" % ("PASS" if ok else "FAIL", time.time() - started))
            return 0 if ok else 1
        taken = ended = False
        if not wait("GO", 90):
            print("no GO: the guest did not reach MKTST")
        elif args.take:
            time.sleep(1)
            taken = take(q)
            q.key("esc")
            ended = wait("END", 60)
        elif args.gestures or args.both:
            time.sleep(1)
            if args.chain:
                chain(q, args)
                vectors(args)
            (both if args.both else gestures)(q)
            if args.both:
                q.type("aBc", 0.1)       # a Shift press and release
            if args.pad:
                print("pad mode: %d" % q.cmd("qom-get", path=PAD, property="mode"))
            q.key("esc")
            ended = wait("END", 60)
        else:
            time.sleep(1)
            if args.chain:
                chain(q, args)
                vectors(args)
            for i, char in enumerate(TYPED):
                if args.pad:
                    step = i % 8
                    if not step:
                        touch(q, "")
                        time.sleep(0.25)
                        touch(q, "250:300")
                        time.sleep(0.05)
                    for part in range(1, 4):
                        at = step * 3 + part
                        touch(q, "%d:%d" % (250 + 20 * at, 300 + 12 * at))
                        time.sleep(0.03)
                else:
                    for _ in range(3):
                        q.mouse_move(5, 3)
                        time.sleep(0.03)
                q.type(char, 0.1)
            if args.pad:
                touch(q, "")
                for name in ("mode", "commands", "resets", "modesets"):
                    print("pad %s: %s" % (name, q.cmd("qom-get", path=PAD, property=name)))
            time.sleep(1)
            q.key("esc")
            wait("END", 60)
        if args.restart in ("int19", "fe") or args.config == "after":
            q.type("echo alive\n", 0.1)
            alive = wait("alive", 20)
            print("a command typed at the prompt: %s" % alive)
        if args.usb:
            print("the mouse that moved: %s" % " ".join(
                line for line in q.hmp("info mice").split("\r\n") if line.startswith("*")))
        q.shot(str(args.work / "end.png"))
        screen = look()
        values = dict(line.split("=", 1) for line in screen if "=" in line)
        events = int(values.get("EVENTS", "0"), 16)
        sx, sy = int(values.get("SX", "0"), 16), int(values.get("SY", "0"), 16)
        keys = values.get("KEYS", "")
        if args.config == "after" and "END" in screen:
            # the driver's line comes in the middle of what is typed: taken out again
            first = next(i for i, line in enumerate(screen) if line.startswith("KEYS="))
            typed = screen[first:screen.index("END")]
            keys = "".join(line for line in typed if "RDCULAP" not in line
                           and not line.startswith("CONFIG.SYS"))[5:]
        phases = [line for line in seen if line[:1] == "M" and " E=" in line[:5]]
        if args.both:
            for name, line in zip(BOTH, phases):
                print("%-10s %s" % (name, line[3:]))
        if args.gestures:
            for name, line in zip(PHASES, phases):
                print("%-10s %s" % (name, line[3:]))
        if args.take:
            for line in phases:
                print(line)
            # the odd lines are strokes with the vector given back: the pointer moves
            strokes = [line for line in phases[2::2]]
            ok = (taken and ended and keys == "abcdefgh" and len(phases) == 5
                  and not any(" SX=0000" in line for line in strokes))
        else:
            ok = len(phases) == len(PHASES) if args.gestures else ended and keys == "aBc" and both_ok(phases, args) if args.both else (
            events > 0 and sx != 0 and sy != 0 and keys == TYPED)
        print("events %d, sum x %04X y %04X, keys %s" % (events, sx, sy,
              "as typed" if keys == TYPED else repr(keys)))
        if windows_ok is not None:
            print("windows pointer: %s" % ("moved" if windows_ok else "DEAD"))
            ok = ok and windows_ok
        if args.config == "after":
            said = any("built-in pad off" in line for line in seen)
            print("the line that the pad is off: %s" % said)
            ok = said and keys == TYPED and windows_ok is not False     # no pointer is owed here
        # the BIOS serves a USB mouse and keyboard too, where the driver is not there
        there = []
        if args.windows:                        # which has covered the start's lines
            there = [name for _, _, name, _ in headers(q, args)[1]]
        for given, line in ((args.usb, "RDCUDOS: drives"), (args.driver, "put RDCULAP.SYS before RDCUDOS" if args.usb_first
                             else "RDCULAP: built-in")):
            name = b"RDCULAP$" if given is args.driver else b"\x02RDCUSB "
            if given and not any(line in text for text in seen) and name not in there:
                print("NOT LOADED: no line %r on the screen" % line)
                ok = False
        if args.restart in ("int19", "fe") or args.config == "after":
            ok = ok and alive
        result = 0 if ok else 1
        q.hmp("quit")
    finally:
        dosvm.kill(process)
    (args.work / "screen.txt").write_text("\n".join(seen) + "\n", encoding="ascii", errors="replace")
    print("\n".join(seen))
    print("%s, %d seconds" % ("PASS" if not result else "FAIL", time.time() - started))
    return result


if __name__ == "__main__":
    sys.exit(main())
