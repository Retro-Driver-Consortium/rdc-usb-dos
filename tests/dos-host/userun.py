#!/usr/bin/env python3
"""userun.py - the assembled download installed by its own Setup and then used, in QEMU: the
keyboard, the mouse, a stick and a CD on one controller in DOS, in Windows 3.x and in DOS again.

Test code, not a driver of this project. The base image (DOS, or DOS with Windows 3.x in
C:\\WINDOWS) is only read. The download is written to C:\\DL, RDCUINS typed at the prompt, the
computer restarted with Ctrl+Alt+Del, and from then on every command typed on the USB keyboard:

  DOS       a file of 2 MB copied to the stick, back from it and compared, one copied off the CD
            and compared with the same on C:
  Windows   (--wincmd) a DOS box on the whole screen: 256 KB copied and compared the same two ways;
            the box closed, the USB mouse moved over Program Manager (the picture changes), Windows
            left by Alt+F4 and Enter on the USB keyboard
  DOS       again as before Windows

The stick is plugged in at the prompt and its files are compared on the host at the end. --expect none
is for a computer with too little memory: the driver says so and does not load, and DOS and Windows
start and end on the PS/2 keyboard. --expect dos: no USB inside Windows, and USB in DOS after it.

    python userun.py --base DISK.IMG --system msdos622 --download DIR --run RUNDIR
        [--hc uhci|ohci|ehci|xhci] [--wincmd "C:\\WINDOWS\\WIN /3"] [--ram MB] [--expect usb|dos|none]
        [--setup "/STD"] [--port N] [--qemu EXE]

result.json, the screens and the pictures are in the run's folder. Python 3 with pyfatfs and pycdlib.
"""
import argparse
import json
import os
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cdrun as C            # noqa: E402
import readrun as R          # noqa: E402

H = R.H
U = "vga1"                                      # the USB keyboard's display
BIG, SMALL = H.gen_data(2 << 20, 41), H.gen_data(256 << 10, 42)
CD_FILE = H.gen_data(1 << 20, 43)
LETTER = r"dos: blk: disk\d+ part \d+ -> ([A-Z]):"


def prepare(g):
    a = g.a
    H.make_disk(a.base, g.disk, a.qemu)
    s = H.SYSTEMS[a.system]
    auto = "/" + s["autoexec"]
    old = (H.get_file(g.disk, auto) or b"").rstrip(b"\x1a\r\n") + b"\r\n"
    g.r["AUTOEXEC of the base"] = old.decode("cp437").split("\r\n")
    files = {auto: old + b"ECHO " + H.MARK.encode("ascii") + b"\r\n",
             "/RDCU/BIG.BIN": BIG, "/RDCU/SMALL.BIN": SMALL, "/RDCU/CDFILE.BIN": CD_FILE}
    if s.get("msdos_sys"):
        files["/MSDOS.SYS"] = H.msdos_sys_prompt(H.get_file(g.disk, "/MSDOS.SYS").decode("cp437")).encode("cp437")
    dirs = []
    for top, _, names in os.walk(a.download):
        rel = os.path.relpath(top, a.download).replace(os.sep, "/").upper()
        at = "/DL" if rel == "." else "/DL/" + rel
        dirs.append(at)
        for n in names:
            if re.fullmatch(r"[A-Za-z0-9_$~-]{1,8}(\.[A-Za-z0-9_$~-]{1,3})?", n):
                with open(os.path.join(top, n), "rb") as f:
                    files[at + "/" + n.upper()] = f.read()
    H.put_files(g.disk, files, overlay_dirs=sorted(dirs))


def start(g):
    a = g.a
    iso, stick = (os.path.join(g.dir, n) for n in ("cd.iso", "stick.img"))
    C.mkiso(iso, {"CDFILE.BIN": CD_FILE}, "RDCUCD")
    H.make_vol(stick, 32, False, {"FIRST.TXT": b"RDCU stick\r\n"}, "RDCUUSE")
    if a.hc == "uhci":                          # two ports: the rest behind a hub
        ports = ["1", "2.1", "2.2", "2.3"]
        ctl = ["piix3-usb-uhci,id=hc0", "usb-hub,id=hub1,bus=hc0.0,port=2"]
    elif a.hc == "ohci":
        ports = ["1", "2", "3.1", "3.2"]
        ctl = ["pci-ohci,id=hc0", "usb-hub,id=hub1,bus=hc0.0,port=3"]
    elif a.hc == "ehci":
        ports, ctl = ["1", "2", "3", "4"], ["usb-ehci,id=hc0"]
    else:
        ports, ctl = ["2", "3", "5", "1"], ["qemu-xhci,id=hc0,p2=6,p3=4"]
    g.start(["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0],
             "usb-mouse,id=mouse,bus=hc0.0,port=%s" % ports[1], "usb-storage,id=cd1,drive=cd0,bus=hc0.0,port=%s" % ports[2]],
            extra=["-drive", C.cd_drive("cd0", iso), "-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    return ports[3], stick


def restart(g, label):
    """Ctrl+Alt+Del on the PS/2 keyboard, then the mark of a new start"""
    n = len(g.q.reset_times)
    g.press(None, "ctrl", "alt", "delete")
    t0 = time.time()
    while time.time() - t0 < 60 and len(g.q.reset_times) == n:
        time.sleep(0.5)
        g.q.cmd("query-status")
    time.sleep(3)
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, label)
    g.ck[label + ": the prompt"] = ok and len(g.q.reset_times) > n
    time.sleep(3)
    return g.ck[label + ": the prompt"]


def copies(g, L, cd, name, tag, k):
    """name copied to the stick, back and compared; the CD's file copied off it and compared"""
    dev = U
    ok = g.cmd(dev, "COPY C:\\RDCU\\%s.BIN %s:\\%s%d.BIN" % (name, L, name[:5], k), ["copied|=>>"], tag + ": a file copied to the stick", 240)
    ok &= g.cmd(dev, "COPY %s:\\%s%d.BIN C:\\RDCU\\BACK%d.BIN" % (L, name[:5], k, k), ["copied|=>>"], tag + ": the file copied back", 240)
    ok &= g.cmd(dev, "FC /B C:\\RDCU\\%s.BIN C:\\RDCU\\BACK%d.BIN" % (name, k), ["no differences"], tag + ": compared", 240)
    if cd:
        g.cmd(dev, "COPY %s:\\CDFILE.BIN C:\\RDCU\\CD%d.BIN" % (cd, k), ["copied|=>>"], tag + ": a file copied off the CD", 240)
        g.cmd(dev, "FC /B C:\\RDCU\\CDFILE.BIN C:\\RDCU\\CD%d.BIN" % k, ["no differences"], tag + ": the CD's file compared", 240)
    if ok:
        g.r["on_stick"]["%s%d.BIN" % (name[:5], k)] = name


def plug(g, port):
    n0 = len(re.findall(LETTER, g.log()))
    g.q.cmd("device_add", driver="usb-storage", id="st1", drive="sd1", bus="hc0.0", port=port)
    return next_letter(g, n0)


def next_letter(g, n0):
    t0 = time.time()
    while time.time() - t0 < 60:
        got = re.findall(LETTER, g.log())[n0:]
        if got:
            time.sleep(3)
            return got[0]
        time.sleep(0.3)
    return None


def mouse_moves(g):
    """the USB mouse moved in Windows: the picture is another one"""
    names = [n for n in g.mice()[0] if "PS/2" not in n and "tablet" not in n.lower()]
    g.ob["the mouse chosen"] = bool(names) and g.choose(names[0])
    if not g.ob["the mouse chosen"]:
        return False
    g.move(-40, -40, 10)
    first = R.png_shot(g, "pointer first")
    time.sleep(3)
    if R.png_shot(g, "pointer still") != first:     # something else on the picture changes by itself
        return False
    g.move(20, 15, 10)
    second = R.png_shot(g, "pointer moved")
    return first != second


def prompt_back(g):
    """DOS's prompt; where the driver's notice after a Windows without USB stands below it, Enter
    is pressed for a new one"""
    rows = [x for x in g.text() if x.strip()]
    if rows and rows[-1].strip() == "served again now.":
        g.ob["the notice after Windows"] = rows[-2:]
        g.type(None, "\n")
        return False
    return g.prompt_back(rows)


def first_start(g):
    """Windows' first start after Setup, in which the program group is made and Program Manager comes
    to the front, over a DOS box as well: started and left, so that the next one is an ordinary one"""
    g.type(None, "CD \\\n")                    # enhanced mode of 3.0 ends at once from another folder
    time.sleep(1)
    g.type(None, "CLS\n")
    time.sleep(1)
    g.q.cmd("query-status")
    starts = len(g.q.reset_times)
    g.type(None, g.a.wincmd + "\n")
    time.sleep(100)
    width, height = struct.unpack(">II", R.png_shot(g, "first start")[16:24])
    g.ck["Windows' first start: its desktop"] = (width, height) != (720, 400)
    n0 = len(re.findall(LETTER, g.log()))
    g.press(None, "alt", "f4")
    time.sleep(3)
    g.press(None, "ret")
    t0, back = time.time(), False
    while time.time() - t0 < 120 and not back:
        time.sleep(0.5)
        back = prompt_back(g)
    g.q.cmd("query-status")
    g.ck["Windows' first start and its end"] = back and len(g.q.reset_times) == starts
    if back and "/3" in g.a.wincmd and g.a.expect != "none":
        next_letter(g, n0)
    time.sleep(8)
    return back


def windows(g, L, cd):
    a, ck = g.a, g.ck
    usb = a.expect == "usb"
    if not R.windows_box(g):
        return False
    slow, g.one_by_one = g.one_by_one, False
    if usb:
        ck["in Windows: the USB keyboard types"] = g.cmd(U, "ECHO USB.IN.WINDOWS", ["USB.IN.WINDOWS"], "in Windows: a line on the USB keyboard")
        g.one_by_one = slow
        copies(g, L, cd, "SMALL", "in Windows", 2)
        g.one_by_one = False
        g.type(U, "EXIT\n")
    else:
        g.cmd(None, "ECHO PS2.IN.WINDOWS", ["PS2.IN.WINDOWS"], "in Windows: a line on the PS/2 keyboard")
        if L:
            # nothing serves the letter in this Windows; what DOS answers is noted
            g.type(None, "CLS\n")
            time.sleep(1)
            g.ob["in Windows, DIR of the stick"] = R.dir_kind(g, None, L, "in Windows: DIR of the stick")
            ck["in Windows: the stick is not served"] = g.ob["in Windows, DIR of the stick"][0] in ("invalid", "critical")
        g.type(None, "EXIT\n")
    time.sleep(60)                              # Program Manager makes the group at the first start
    if usb:
        ck["in Windows: the USB mouse moves the pointer"] = mouse_moves(g)
    R.png_shot(g, "Windows")
    k = U if usb else None
    n0 = len(re.findall(LETTER, g.log()))
    g.press(k, "alt", "f4")
    time.sleep(3)
    g.press(k, "ret")
    t0, back = time.time(), False
    while time.time() - t0 < 120 and not back:
        time.sleep(0.5)
        back = prompt_back(g)
    g.shot("after Windows")
    g.q.cmd("query-status")
    ck["Windows left: the prompt back"] = back and len(g.q.reset_times) == g.r["resets before Windows"]
    if not back:
        R.png_shot(g, "no prompt")
        return False
    if L and "/3" in a.wincmd:                  # the controllers started afresh: the stick again
        g.ob["the stick's letter after Windows"] = next_letter(g, n0)
    time.sleep(8)
    return True


def body(g):
    a, ck, ob = g.a, g.ck, g.ob
    prepare(g)
    port, stick = start(g)
    if not g.boot():
        return
    del ck["the driver's banner"]               # not installed yet
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, ("C:\\DL\\DOS\\RDCUINS /Y " + a.setup).strip() + "\n")
    ck["Setup says it is installed"] = g.wait_screen(r"RDCUSB is installed", 400, "Setup")[1]
    time.sleep(5)
    if not restart(g, "after Setup"):
        return
    ck["the driver starts"] = (H.BANNER4 + a.version) in g.log()
    if a.expect == "none":
        ob["the start's screen"] = [x for x in g.text() if x.strip()]
        ck["the driver says it cannot load"] = "cannot allocate extended memory" in g.log() + " ".join(g.text())
        if a.wincmd and first_start(g):
            windows(g, None, None)
        g.cmd(None, "ECHO THE.END", ["THE.END"], "DOS goes on")
        return
    m = [x for x in g.text() if re.search(r"Drive ([A-Z]): = Driver RDCUCD01", x)]
    cd = re.search(r"Drive ([A-Z]):", m[0]).group(1) if m else None
    ob["the CD's letter"] = cd
    ck["MSCDEX gives the CD a letter"] = bool(cd)
    L = plug(g, port)
    ob["the stick's letter"] = L
    ck["the stick has a letter"] = bool(L)
    if not L:
        return
    g.cmd(U, "ECHO USB.IN.DOS", ["USB.IN.DOS"], "a line on the USB keyboard")
    copies(g, L, cd, "BIG", "in DOS", 1)
    if a.wincmd:
        if not first_start(g) or not windows(g, L, cd):
            return
        g.cmd(U, "ECHO USB.AFTER.WINDOWS", ["USB.AFTER.WINDOWS"], "a line on the USB keyboard after Windows")
        copies(g, L, cd, "BIG", "after Windows", 3)
    ck["no exception"] = "EXCEPTION" not in g.log()


def after(g):
    stick = os.path.join(g.dir, "stick.img")
    for n, src in sorted(g.r["on_stick"].items()):
        want = {"BIG": BIG, "SMALL": SMALL}[src]
        try:
            got = H.get_vol(stick, n)
        except Exception as e:
            got = None
            g.r.setdefault("host_errors", {})[n] = str(e)
        g.ck["host: %s on the stick holds its bytes" % n] = got == want


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622"])
    ap.add_argument("--download", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--port", type=int, default=4950)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--ram", type=int, default=32)
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--wincmd", default="")
    ap.add_argument("--setup", default="", help="switches for RDCUINS after /Y")
    ap.add_argument("--expect", default="usb", choices=["usb", "dos", "none"])
    ap.add_argument("--smm", default="auto", choices=["auto", "on", "off"])
    a = ap.parse_args()
    for k in ("cdrom", "ctmouse", "windrv", "dos4gw", "cwsdpmi", "hdpmi32", "djgpp_exe", "hxrt", "floppy", "driver", "switches", "nasm"):
        setattr(a, k, "")
    a.scenario, a.mem, a.failbios, a.trace, a.qemu_arg, a.key_scale = "use", "raw", None, [], [], 1.0
    a.version = re.search(r"rdc-usb-dos-([0-9.]+)", os.path.basename(os.path.normpath(a.download))).group(1)
    g = R.Guest(a)
    g.r["on_stick"] = {}
    try:
        body(g)
    except Exception as e:
        g.ck["the reading reached its end"] = False
        g.r["stopped by"] = repr(e)
        print("stopped:", repr(e))
    finally:
        g.stop()
        try:
            after(g)
        finally:
            g.finish()
    print(json.dumps({"checks": g.ck, "observed": g.ob}, indent=1))
    return 0 if g.ck and all(g.ck.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
