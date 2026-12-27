#!/usr/bin/env python3
"""tree12run.py - the USB Tree for Windows 1.0x and 2.x (RDCUTR12.EXE) read in QEMU (design
record 0043, section 7; roadmap task 5.5-R).

Written new in rdc-usb-dos; test code. It adds the scenario "tree12" to readrun.py and runs
readrun.py's main with it, so that every argument of readrun.py holds (--base, --system,
--driver, --run, --hc, --win, --win-wait, --windrv, --ram, --qemu, --steps):

    python tests/dos-host/tree12run.py --base dos-win-w203.img --system msdos622 --driver out/dos \\
        --run RUN --hc uhci --win 2
    python tests/dos-host/tree12run.py --base dos-win-w104.img --system msdos622 --driver out/dos \\
        --run RUN --hc uhci --win 1

--win 1 is Windows 1.04, where MS-DOS 6.22 starts no program until SETVER gives WIN100.BIN a
version of DOS 3 (record 0043, section 2.2): at the prompt `SETVER WIN100.BIN 3.40` is typed
and the machine reset, the driver loaded again, before anything else. --windrv is the folder
of RDCUTR12.EXE (default: win beside --driver). Without --wincmd the command is WIN, typed
in C:\\WINDOWS; without --win-wait 45 seconds are left to Windows.

The guest: a USB keyboard on the controller's second port from boot, and a USB stick (a 32
MB FAT16 volume labelled RDCUTREE holding TREE.TXT) plugged into its first port through
QEMU's monitor at the prompt, so that the BIOS does not take it for a BIOS disk; no USB
mouse (a USB mouse at boot stops Windows 2.03 on xHCI, issue 0004). WIN.INI's run= starts
C:\\RDCU\\RDCUTR12.EXE. The keys in Windows are typed on the USB keyboard; --sticks-only types
them on the PS/2 keyboard instead (the USB keyboard stays in the machine).

In Windows, a screendump at each step: the window with the tree; the stick chosen in the list
from the top (the environment variable TREE12_DOWNS, default 3) and its details; Alt+S, the
name C:\\RDCU\\TREE1.TXT, Enter (the report); Alt+E (the question), Enter, the answer box,
Enter; the report saved again as C:\\RDCU\\TREE2.TXT; the stick taken out through QEMU's
monitor; on xHCI the tree refreshed and saved as C:\\RDCU\\TREE3.TXT; the Tree closed
and Windows left (--steps FILE: a JSON list of readrun.py's steps in place of those closing
keys; KBD "vga1" is the USB keyboard, "" the PS/2 one). On the host: the first two reports
(treerun.py's checks of them: the driver's status, the controller, the stick with its disk,
partition and letter, descriptors, the log, and "safe to remove" in TREE2), removal (the core
log or, on xHCI, the stick absent from TREE3), the stick's file, and whether the prompt came
back.
"""

import hashlib
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H  # noqa: E402
import readrun as R  # noqa: E402
import treerun as T  # noqa: E402


XHCI = ("xhci", "nec")
# The core may deliver generic USB identity strings. Match the enumerated ID and class.
STICK_IN_TREE = re.compile(r"(?mi)^\s*Port \d+: \[Mass storage(?: \([^\]]*\))?\] 46F4:0001\b")


def report_checks(ck, ob, name, text, a, second, keyboard, letter):
    T.report_checks(ck, ob, name, text, a, second)
    ck[name + ": the stick in the tree"] = STICK_IN_TREE.search(text) is not None
    keyboards = re.search(r"(?m)^USB input devices: (\d+) keyboard\(s\)", text)
    ck[name + ": the expected USB keyboard count"] = bool(keyboards) and int(keyboards[1]) == keyboard
    del ck[name + ": the keyboard in the tree"]
    if not second:
        ck[name + ": the stick's drive letter"] = bool(letter) and re.search(
            r"(?m)^\s*\d+\s+" + re.escape(letter) + r": FAT16\b", text
        ) is not None


def report_shows_stick_gone(text):
    tree, log_heading, _ = text.partition("\r\nEvent log\r\n---------\r\n")
    return (bool(log_heading) and tree.startswith("RDC USB report\r\n")
            and re.search(r"(?m)^xHCI controller [0-9A-F]{4}:[0-9A-F]{4} at ", tree) is not None
            and STICK_IN_TREE.search(tree) is None)


def sc_tree12(g):
    """the scenario's guest part (see the module's head)"""
    a, ck, ob = g.a, g.ck, g.ob
    w1 = a.win == "1"
    windrv = a.windrv or os.path.join(os.path.dirname(os.path.abspath(a.driver)), "win")
    winini_bytes = H.get_file(a.base, "/WINDOWS/WIN.INI")
    if winini_bytes is None:
        raise FileNotFoundError("WINDOWS/WIN.INI in %s" % a.base)
    winini = winini_bytes.decode("cp437")
    winini = R.ini_set(winini, "windows", "run", "c:\\rdcu\\rdcutr12.exe")
    tree = open(os.path.join(windrv, "RDCUTR12.EXE"), "rb").read()
    g.r["programs"] = {"RDCUTR12.EXE": {"bytes": len(tree), "sha256": hashlib.sha256(tree).hexdigest()}}
    cfg = ["DEVICE=C:\\DOS\\HIMEM.SYS", "DOS=HIGH", "FILES=40", "BUFFERS=20", "LASTDRIVE=Z",
           "SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", "DEVICE=C:\\DOS\\SETVER.EXE",
           "DEVICE=C:\\RDCU\\RDCUDOS.SYS" + (" " + a.switches if a.switches else "")]
    g.prepare(extra={"/RDCU/RDCUTR12.EXE": tree, "/CONFIG.SYS": ("\r\n".join(cfg) + "\r\n").encode("ascii")},
              verify_files=True)
    g.r["config"] = cfg
    ini_data = winini.encode("cp437")
    view, fs = H._overlay_fs(g.disk, False)
    try:
        H.writable(fs, "/WINDOWS/WIN.INI")
        with fs.openbin("/WINDOWS/WIN.INI", "w") as f:
            f.write(ini_data)
    finally:
        fs.close()
    view.commit(os.path.dirname(os.path.abspath(g.disk)))
    g.record_guest_file(os.path.basename(g.disk), "/WINDOWS/WIN.INI", ini_data,
                        H.get_file(g.disk, "/WINDOWS/WIN.INI"))
    g.r["win.ini run"] = "c:\\rdcu\\rdcutr12.exe"
    stick = os.path.join(g.dir, "stick1.img")
    stick_data = T.STICK_TEXT.encode("ascii")
    H.make_vol(stick, 32, False, {"TREE.TXT": stick_data}, T.STICK_LABEL)
    g.record_guest_file("stick1.img", "/TREE.TXT", stick_data, H.get_vol(stick, "TREE.TXT"))
    ctl, ports = R.layout(a.hc, 2)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[1]]
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick], probe_qmp=True)
    if not g.boot():
        return
    if w1:                              # Windows 1.04 on MS-DOS 6.22: SETVER first, then a restart
        g.type(None, "C:\\DOS\\SETVER.EXE WIN100.BIN 3.40\n")
        time.sleep(6)
        R.png_shot(g, "SETVER answer")
        n0 = g.log().count(H.BANNER4)
        g.q.cmd("system_reset")
        time.sleep(6)
        ck["the driver loaded again after the SETVER restart"] = g.wait_log(re.escape(H.BANNER4), n0 + 1, 120)
        txt, ok = g.wait_screen(re.escape(H.MARK), 240, "boot after SETVER")
        ck["prompt after the SETVER restart"] = ok
        if not ok:
            return
        time.sleep(2)
    ls = R.plug_stick(g, "st1", "sd1", ports[0])
    ob["the stick's letters, plugged in at the prompt"] = ls
    ck["the stick plugged in at the prompt: a letter"] = bool(ls)
    kd = None if a.sticks_only else "vga1"
    for _ in range(5):
        g.type(None, "CLS\n")
        time.sleep(3)
        if len([r for r in g.text() if r.strip()]) <= 2:
            break
    g.type(None, "CD \\WINDOWS\n")
    time.sleep(1)
    g.type(None, a.wincmd + "\n")
    time.sleep(a.win_wait)
    R.png_shot(g, "windows started, the tree")

    def key(*k, wait=1.0):
        g.press(kd, *k, hold=0.15)
        time.sleep(wait)

    def alt(k):                         # Alt held first, the key in a report of its own
        g.down(kd, "alt")
        time.sleep(0.3)
        g.press(kd, k, hold=0.15)
        time.sleep(0.3)
        g.up(kd, "alt")
        time.sleep(1)

    def save(path, label):
        alt("s")
        time.sleep(4)
        R.png_shot(g, "the save dialog, " + label)
        key("end")
        key("shift", "home")
        g.type(kd, path)
        time.sleep(1)
        R.png_shot(g, "the name typed, " + label)
        key("ret", wait=8)
        R.png_shot(g, "after the save, " + label)
    downs = int(os.environ.get("TREE12_DOWNS", "3"))
    if w1:
        # The Windows 1.04 list box leaves the selection in place on Home.
        for _ in range(downs + 1):
            key("up", wait=0.7)
    else:
        key("home")
    for _ in range(downs):
        key("down", wait=0.7)
    time.sleep(2)
    R.png_shot(g, "the stick chosen, its details")
    save("C:\\RDCU\\TREE1.TXT", "first")
    alt("e")
    time.sleep(3)
    R.png_shot(g, "the question of safe removal")
    key("ret", wait=8)
    R.png_shot(g, "the answer of safe removal")
    key("ret", wait=5)
    R.png_shot(g, "the tree after safe removal")
    save("C:\\RDCU\\TREE2.TXT", "second")
    if a.hc in XHCI:
        # The xHCI core can drop the stick without a removal line in the log.
        g.q.cmd("device_del", id="st1")
        time.sleep(4)
        alt("r")
    else:
        log = g.log()
        # The core uses its device number in the removal message, without the VID and PID.
        sticks = re.findall(r"(?i)usbnt: device (\d+): 46f4:0001\b", log)
        removal = r"usbnt: device %s: removed\b" % sticks[-1] if sticks else None
        n0 = len(re.findall(removal, log)) if removal else 0
        g.q.cmd("device_del", id="st1")
        ck["the stick taken out: the driver's log says it went"] = bool(
            removal and g.wait_log(removal, n0 + 1, 30))
        time.sleep(4)
    R.png_shot(g, "the tree after the stick went")
    if a.hc in XHCI:
        save("C:\\RDCU\\TREE3.TXT", "after unplug")
    if a.steps and os.path.isfile(a.steps):
        import json
        R.run_steps(g, json.load(open(a.steps)))
    elif w1:
        # Windows 1.04 uses the window's system menu to close a tiled window.
        alt("spc")
        R.png_shot(g, "the tree's system menu")
        key("c")
        key("ret", wait=3)
        R.png_shot(g, "the tree closed")
        alt("s")
        key("e")
        key("ret", wait=2)
        R.png_shot(g, "the box that ends windows")
        key("ret", wait=8)
    else:
        alt("f4")
        time.sleep(3)
        R.png_shot(g, "the tree closed")
        alt("f")
        time.sleep(2)
        key("x", wait=3)
        R.png_shot(g, "the box that ends windows")
        key("ret", wait=8)
    t1 = time.time()
    back = False
    while time.time() - t1 < 90:
        if g.prompt_back(g.text()):
            back = True
            break
        if g.proc.poll() is not None:
            break
        time.sleep(0.5)
    g.shot("after Windows")
    ck["Windows left: the prompt back"] = back
    g.ending()


def sc_tree12_after(g):
    """the reports and the stick read on the host"""
    a, ck, ob = g.a, g.ck, g.ob
    try:
        r1 = H.get_file(g.disk, "/RDCU/TREE1.TXT")
        r2 = H.get_file(g.disk, "/RDCU/TREE2.TXT")
        r3 = H.get_file(g.disk, "/RDCU/TREE3.TXT") if a.hc in XHCI else None
        st = H.get_file(os.path.join(g.dir, "stick1.img"), "/TREE.TXT")
    except Exception as e:
        g.r["host_error"] = str(e)
        ck["host: the run's disk read"] = False
        return
    letters = ob.get("the stick's letters, plugged in at the prompt", [])
    letter = letters[-1] if letters else ""
    for n, b, second in (("TREE1.TXT", r1, False), ("TREE2.TXT", r2, True)):
        ck[n + ": saved"] = b is not None
        if b is None:
            continue
        with open(os.path.join(g.dir, n), "wb") as f:
            f.write(b)
        report_checks(ck, ob, n, b.decode("cp437"), a, second, 1, letter)
    if a.hc in XHCI:
        ck["the stick taken out: TREE3.TXT no longer lists it"] = (
            r3 is not None and report_shows_stick_gone(r3.decode("cp437")))
        if r3 is not None:
            with open(os.path.join(g.dir, "TREE3.TXT"), "wb") as f:
                f.write(r3)
    ck["the stick's file as written before"] = st == T.STICK_TEXT.encode("ascii")


if __name__ == "__main__":
    R.SCENARIOS["tree12"] = (sc_tree12, sc_tree12_after)
    if "--scenario" not in sys.argv:
        sys.argv[1:1] = ["--scenario", "tree12"]
    if "--wincmd" not in sys.argv:
        sys.argv[1:1] = ["--wincmd", "WIN"]
    if "--win-wait" not in sys.argv:
        sys.argv[1:1] = ["--win-wait", "45"]
    sys.exit(R.main())
