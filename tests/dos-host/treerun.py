#!/usr/bin/env python3
"""treerun.py - the USB Tree for Windows 3.x read in QEMU (design record 0024, section 8;
roadmap task 6.4).

Written new in rdc-usb-dos; test code. It adds the scenario "tree" to readrun.py and runs
readrun.py's main with it, so that every argument of readrun.py holds (--base, --system,
--driver, --run, --hc, --wincmd, --win-wait, --windows-from, --windrv, --ram, --qemu):

    python tests/dos-host/treerun.py --base W31-DISK --system msdos622 --driver out/dos \\
        --run RUN --hc uhci --wincmd "C:\\WINDOWS\\WIN /S" --win-wait 90

--windrv is the folder of RDCUTR16.EXE (default: win beside --driver); TREETEST.EXE is
read from test beside RDCUDOS.SYS. --windows-from IMG: C:\\WINDOWS copied from that base
image into the run's disk (FreeDOS), as readrun.py's win3in does.

The guest: a USB keyboard on the controller's second port from boot, and a USB stick (a 32
MB FAT16 volume labelled RDCUTREE holding TREE.TXT) plugged into its first port through
QEMU's monitor at the prompt, so that the BIOS does not take it for a BIOS disk (the driver
refuses to stop a device a BIOS disk it serves is on); WIN.INI's run= starts
C:\\RDCU\\RDCUTR16.EXE. At the prompt TREETEST.EXE runs first. Windows is started and
every key in it typed on the PS/2 keyboard (in 386 enhanced mode Windows has the USB
controllers). In Windows: the report saved by Alt+S as C:\\RDCU\\TREE1.TXT; in real and
standard mode the stick, the list's entry at the start, stopped by Alt+E, Enter (the
question) and Enter (the answer), the report saved again as C:\\RDCU\\TREE2.TXT, and the
stick taken out through QEMU's monitor; Alt+F4 twice and Enter leave Windows. On the
host: both reports, the stick's file, and whether the prompt came back. A wincmd with
/3 is read as 386 enhanced mode: one report, the driver's status and the line of
record 0024, section 5.
"""

import hashlib
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H  # noqa: E402
import readrun as R  # noqa: E402

STICK_TEXT = "".join("USB Tree reading, line %03d\r\n" % i for i in range(1, 101))
STICK_LABEL = "RDCUTREE"
ENH = "386 enhanced mode; the tree is shown in real and standard mode"


def enhanced(a):
    return "/3" in a.wincmd.upper()


def sc_tree(g):
    """the scenario's guest part (see the module's head)"""
    a, ck, ob = g.a, g.ck, g.ob
    windrv = a.windrv or os.path.join(os.path.dirname(os.path.abspath(a.driver)), "win")
    src = a.windows_from or a.base
    winini = H.get_file(src, "/WINDOWS/WIN.INI").decode("cp437")
    put, dirs = R.tree_files(src, "/WINDOWS") if a.windows_from else ({}, [])
    winini = R.ini_set(winini, "windows", "run", "c:\\rdcu\\rdcutr16.exe")
    put["/WINDOWS/WIN.INI"] = winini.encode("cp437")
    tree = open(os.path.join(windrv, "RDCUTR16.EXE"), "rb").read()
    first = {"/RDCU/RDCUTR16.EXE": tree,
             "/RDCU/TREETEST.EXE": open(os.path.join(a.driver, "test", "TREETEST.EXE"), "rb").read()}
    g.r["programs"] = {"RDCUTR16.EXE": {"bytes": len(tree), "sha256": hashlib.sha256(tree).hexdigest()}}
    if a.system == "msdos622":
        cfg = ["DEVICE=C:\\DOS\\HIMEM.SYS", "DOS=HIGH", "FILES=40", "BUFFERS=20", "LASTDRIVE=Z",
               "SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", "DEVICE=C:\\DOS\\SETVER.EXE",
               "DEVICE=C:\\RDCU\\RDCUDOS.SYS" + (" " + a.switches if a.switches else "")]
        first["/CONFIG.SYS"] = ("\r\n".join(cfg) + "\r\n").encode("ascii")
    g.prepare(extra=first)
    if a.system == "msdos622":
        g.r["config"] = cfg
    view, fs = H._overlay_fs(g.disk, False)
    try:
        for d in dirs:
            if not fs.exists(d):
                fs.makedir(d)
        for k, v in put.items():
            H.writable(fs, k)
            with fs.openbin(k, "w") as f:
                f.write(v)
    finally:
        fs.close()
    view.commit(os.path.dirname(os.path.abspath(g.disk)))
    g.r["win.ini run"] = "c:\\rdcu\\rdcutr16.exe"
    stick = os.path.join(g.dir, "stick1.img")
    H.make_vol(stick, 32, False, {"TREE.TXT": STICK_TEXT.encode("ascii")}, STICK_LABEL)
    ctl, ports = R.layout(a.hc, 2)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[1]]
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    if not g.boot():
        return
    ls = R.plug_stick(g, "st1", "sd1", ports[0])
    ob["the stick's letters, plugged in at the prompt"] = ls
    ck["the stick plugged in at the prompt: a letter"] = bool(ls)
    g.cmd(None, "C:\\RDCU\\TREETEST.EXE C:\\RDCU", ["checks, 0 failed"], "TREETEST.EXE at the prompt", timeout=90)
    txt = "\n".join(g.text())
    m = re.search(r"treetest: (\d+) checks, (\d+) failed", txt)
    ob["TREETEST.EXE"] = m.group(0) if m else None
    for _ in range(5):
        g.type(None, "CLS\n")
        time.sleep(3)
        if len([r for r in g.text() if r.strip()]) <= 2:
            break
    g.type(None, a.wincmd + "\n")
    time.sleep(a.win_wait)
    R.png_shot(g, "the tree at the start")

    def alt(key):                       # Alt held first, the key in a report of its own
        g.down(None, "alt")
        time.sleep(0.3)
        g.press(None, key, hold=0.15)
        time.sleep(0.3)
        g.up(None, "alt")
        time.sleep(1)

    def save(path, label):
        alt("s")
        time.sleep(4)
        R.png_shot(g, "the save dialog, " + label)
        g.type(None, path)
        time.sleep(1)
        g.press(None, "ret", hold=0.15)
        time.sleep(8)
        R.png_shot(g, "after the save, " + label)
    save("C:\\RDCU\\TREE1.TXT", "first")
    if not enhanced(a):
        alt("e")
        time.sleep(3)
        R.png_shot(g, "the question of safe removal")
        g.press(None, "ret", hold=0.15)
        time.sleep(8)
        R.png_shot(g, "the answer of safe removal")
        g.press(None, "ret", hold=0.15)
        time.sleep(5)
        R.png_shot(g, "the tree after safe removal")
        save("C:\\RDCU\\TREE2.TXT", "second")
        log = g.log()
        sticks = re.findall(r"(?mi)^usbnt: device (\d+): 46f4:0001\b", log)
        removal = r"(?m)^usbnt: device %s: removed\b" % sticks[-1] if sticks else None
        n0 = len(re.findall(removal, log)) if removal else 0
        g.q.cmd("device_del", id="st1")
        ck["the stick taken out: the driver's log says it went"] = bool(
            removal and g.wait_log(removal, n0 + 1, 30))
        time.sleep(4)
        R.png_shot(g, "the tree after the stick went")

    def prompt(timeout):
        t1 = time.time()
        while time.time() - t1 < timeout:
            if g.prompt_back(g.text()):
                return True
            if g.proc.poll() is not None:
                break
            time.sleep(0.5)
        return False
    alt("f4")                           # the USB Tree closed
    time.sleep(3)
    R.png_shot(g, "the tree closed")
    alt("f4")                           # Program Manager: the box that ends Windows
    time.sleep(3)
    R.png_shot(g, "the box that ends windows")
    g.press(None, "ret", hold=0.15)
    back = prompt(90)
    g.shot("after Windows")
    ck["Windows left: the prompt back"] = back
    g.ending()


def report_checks(ck, ob, name, text, a, second):
    """one report's checks"""
    lines = text.split("\r\n")
    ob[name + ": lines"] = len(lines)
    ck[name + ": the heading"] = lines[:1] == ["RDC USB report"]
    ck[name + ": the driver's status (its interface version)"] = re.search(r"Interface version\s+\d+\.\d+", text) is not None
    hct = {"uhci": "UHCI", "ohci": "OHCI", "ehci": "EHCI", "xhci": "xHCI", "nec": "xHCI"}[a.hc]
    if enhanced(a):
        ck[name + ": 386 enhanced mode's line"] = ENH in text
        ck[name + ": no tree while Windows has the controllers"] = "QEMU USB HARDDRIVE" not in text
        return
    ck[name + ": the controller in the tree"] = re.search(r"(?m)^%s controller [0-9A-F]{4}:[0-9A-F]{4} at " % hct, text) is not None
    tree = text.partition("\r\nEvent log\r\n---------\r\n")[0]
    ck[name + ": the stick in the tree"] = re.search(
        r"(?mi)^[ \t]*Port \d+: \[Mass storage \(BOT\)\] 46F4:0001\b", tree) is not None
    ck[name + ": the keyboard in the tree"] = re.search(
        r"(?mi)^[ \t]*Port \d+: \[Keyboard\] 0627:0001\b", tree) is not None
    if not second:                      # a stopped device's disk is no longer the driver's
        ck[name + ": the stick's volume label"] = STICK_LABEL in text
        ck[name + ": a partition of the stick"] = re.search(r"(?i)FAT16", text) is not None
    ck[name + ": decoded descriptors"] = "Device descriptor" in text and "Configuration descriptor" in text
    ck[name + ": the log"] = "\r\nEvent log\r\n---------\r\n" in text and len(text.split("Event log", 1)[-1].strip()) > 20
    safe = re.search(r"State:\s+safe to remove", text) is not None
    if second:
        ck[name + ": the stick safe to remove"] = safe
    else:
        ck[name + ": nothing safe to remove yet"] = not safe


def sc_tree_after(g):
    """the reports and the stick read on the host"""
    a, ck, ob = g.a, g.ck, g.ob
    try:
        r1 = H.get_file(g.disk, "/RDCU/TREE1.TXT")
        r2 = None if enhanced(a) else H.get_file(g.disk, "/RDCU/TREE2.TXT")
        st = H.get_file(os.path.join(g.dir, "stick1.img"), "/TREE.TXT")
    except Exception as e:
        g.r["host_error"] = str(e)
        ck["host: the run's disk read"] = False
        return
    ck["the TREETEST.EXE line: 0 failed"] = bool(ob.get("TREETEST.EXE")) and ob["TREETEST.EXE"].endswith(" 0 failed")
    for n, b, second in (("TREE1.TXT", r1, False), ("TREE2.TXT", r2, True)):
        if n == "TREE2.TXT" and enhanced(a):
            continue
        ck[n + ": saved"] = b is not None
        if b is None:
            continue
        with open(os.path.join(g.dir, n), "wb") as f:
            f.write(b)
        report_checks(ck, ob, n, b.decode("cp437"), a, second)
    ck["the stick's file as written before"] = st == STICK_TEXT.encode("ascii")


if __name__ == "__main__":
    R.SCENARIOS["tree"] = (sc_tree, sc_tree_after)
    if "--scenario" not in sys.argv:
        sys.argv[1:1] = ["--scenario", "tree"]
    sys.exit(R.main())
