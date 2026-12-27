#!/usr/bin/env python3
"""trfsrun.py - the full-screen USB Tree for DOS (RDCUTRFS.EXE) read in QEMU (design record
0043, section 7; roadmap task 4.9-R).

Written new in rdc-usb-dos; test code. It adds the scenarios "trfs" (the default) and
"trfs-mouse" to readrun.py, so that every argument of readrun.py holds (--base, --system,
--driver, --run, --hc, --ram, --qemu):

    python tests/dos-host/trfsrun.py --base dos622.img --system msdos622 --driver out/dos \\
        --run RUN --hc uhci
    python tests/dos-host/trfsrun.py --base fd14.img --system fd14 --driver out/dos \\
        --run RUN --hc xhci

--windrv is not used; RDCUTRFS.EXE is read from beside RDCUDOS.SYS (--driver). The guest: no
USB keyboard (every key typed on the PS/2 keyboard), and a USB stick (a 32 MB FAT16 volume
labelled RDCUTREE holding TREE.TXT) plugged into the controller's first port through QEMU's
monitor at the prompt, so that the BIOS does not take it for a BIOS disk.

At the prompt, in C:\\RDCU: RDCUTRFS started (a screendump: the tree); Home and Down keys to the
stick (counted from the rows of the screen; its details with the drive letter); Up to the
controller's branch, Left (folded: its mark [+], the devices gone from the list), Enter
(unfolded); the stick chosen again; L (the log); S and Enter (the report RDCUTREE.TXT in the
current folder); E and Y (the stick stopped; the answer box) and a key; the stick taken out through QEMU's monitor with the
Tree open (its row gone, on the Tree's own refresh and after R); Q. Then RDCUTRFS /50
(50 rows) and Q, RDCUTRFS /M (monochrome) and Q. Every step is checked on the text screen and
kept as a screendump; on the host the report (treerun.py's checks of a report), the stick's
file, and whether the prompt came back after each Q.

For the mouse leg add --scenario trfs-mouse --ctmouse CTMOUSE.EXE. CuteMouse answers INT 33h
for QEMU's built-in PS/2 mouse. Click the controller's row to select it, click it again to
fold, click once more to unfold, then click the details pane and check that Down leaves
the tree selection in place. Q returns to the prompt.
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
from tree12run import report_checks  # noqa: E402

# the Tree's title as the build makes it: the version from its one definition
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "installer", "rdcuver.h"),
          encoding="ascii") as _f:
    TITLE = "RDC USB Tree " + re.search(r'^#define RDCU_PKG_VERSION "([^"]+)"', _f.read(), re.M).group(1)


STICK_ROW = r"^.{0,18}\b\d+:\s+(?:USB Mass storage|QEMU USB HARDDRIVE)\b"
KEYS_ROW = "Arrows move  Enter fold"
# The colour attributes for TU_A_TEXT, TU_A_SEL and TU_A_SELDIM in rdcutrui.c.
TEXT_ATTR, SELECT_ATTR, DIM_ATTR = 0x17, 0x30, 0x70


def vga_of(g, n=25):
    """the VGA text cells, including attributes, for the first n rows of 80 columns"""
    path = os.path.join(g.dir, "poll50.vga")
    if os.path.exists(path):
        os.remove(path)
    g.q.cmd("pmemsave", val=0xB8000, size=160 * n, filename=path)
    for _ in range(50):
        if os.path.exists(path) and os.path.getsize(path) == 160 * n:
            with open(path, "rb") as f:
                return f.read()
        time.sleep(0.05)
    raise RuntimeError("QEMU did not save %d rows of VGA text memory" % n)


def rows_of(g, n=25):
    """the screen's text, also past row 25 for /50"""
    data = vga_of(g, n)
    return [data[r * 160:(r + 1) * 160:2].decode("cp437").rstrip() for r in range(n)]


def selected_as(g, row, attr):
    # The cursor and the device colour mark are away from column zero.
    return vga_of(g)[row * 160 + 1] == attr


def point_at(g, row, col):
    # Park the relative pointer at the top left. In text mode CuteMouse draws its
    # software cursor in a single VGA cell. Compare with the parked screen so the
    # rig can aim by the cursor's cell even when CuteMouse scales the motion.
    g.move(-64, -32, steps=16)
    parked = vga_of(g)
    y, x = 0, 0
    for _ in range(20):
        dx = max(-64, min(64, (col - x) * 4))
        dy = max(-64, min(64, (row - y) * 8))
        g.move(dx, dy, steps=1)
        data = vga_of(g)
        cells = [i // 2 for i in range(2, len(parked), 2)
                 if data[i:i + 2] != parked[i:i + 2]]
        if len(cells) > 1:
            break
        y, x = divmod(cells[0], 80) if cells else (0, 0)
        if y == row and abs(x - col) <= 4:
            return True
    return False


def mouse_skip(g, why):
    print("SKIP trfs-mouse: " + why)
    g.ob["mouse leg skipped"] = why
    g.ck["mouse: the clicks could be driven"] = False


def mouse_steps(g, ci, si, leave, key):
    ck = g.ck

    def click(label, row=None, col=None):
        if row is not None and not point_at(g, row, col):
            mouse_skip(g, "could not locate the CuteMouse text cursor at row %d, column %d" % (row, col))
            R.png_shot(g, "the mouse target could not be reached")
            return False
        g.button("left", True)
        g.button("left", False)
        R.png_shot(g, label)
        return True

    # The first device is selected at startup. The controller is a different
    # row with children, so the same target can then be clicked to test folding.
    ck["mouse: the stick starts selected"] = (
        selected_as(g, si, SELECT_ATTR) and selected_as(g, ci, TEXT_ATTR))
    if click("mouse: the controller chosen", ci, 8):
        ck["mouse: the selection moves to the controller"] = (
            selected_as(g, ci, SELECT_ATTR) and selected_as(g, si, TEXT_ATTR))
        click("mouse: the controller folded")
        folded = rows_of(g)
        ck["mouse: a second click folds the controller"] = "[+]" in folded[ci] and find(folded, STICK_ROW) < 0
        click("mouse: the controller unfolded")
        unfolded = rows_of(g)
        ck["mouse: another click unfolds the controller"] = "[+]" not in unfolded[ci] and find(unfolded, STICK_ROW) == si
        if click("mouse: the details pane chosen", ci, 48):
            # draw() dims the selected row when the details have the keys.
            ck["mouse: the details pane takes focus"] = selected_as(g, ci, DIM_ATTR)
            key("down")
            ck["mouse: Down leaves the controller selected"] = selected_as(g, ci, DIM_ATTR)
            R.png_shot(g, "mouse: Down in the details pane")
    leave("mouse leg")


def find(rows, pat):
    for i, r in enumerate(rows):
        if re.search(pat, r):
            return i
    return -1


def sc_trfs(g):
    """the scenario's guest part (see the module's head)"""
    a, ck, ob = g.a, g.ck, g.ob
    mouse_leg = a.scenario == "trfs-mouse"
    prog = open(os.path.join(a.driver, "RDCUTRFS.EXE"), "rb").read()
    g.r["programs"] = {"RDCUTRFS.EXE": {"bytes": len(prog), "sha256": hashlib.sha256(prog).hexdigest()}}
    g.prepare(extra={"/RDCU/RDCUTRFS.EXE": prog}, verify_files=True)
    stick = os.path.join(g.dir, "stick1.img")
    stick_data = T.STICK_TEXT.encode("ascii")
    H.make_vol(stick, 32, False, {"TREE.TXT": stick_data}, T.STICK_LABEL)
    g.record_guest_file("stick1.img", "/TREE.TXT", stick_data, H.get_vol(stick, "TREE.TXT"))
    ctl, ports = R.layout(a.hc, 2)
    g.start(["secondary-vga,id=vga1"] + ctl,
            extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick], probe_qmp=True)
    if not g.boot():
        return
    if mouse_leg:
        if not a.ctmouse:
            mouse_skip(g, "--ctmouse CTMOUSE.EXE is required for the PS/2 mouse")
            return
        if not g.choose("QEMU PS/2 Mouse"):
            mouse_skip(g, "QEMU's monitor could not select QEMU PS/2 Mouse")
            return
        if not g.cmd(None, "C:\\RDCU\\CTMOUSE", ["installed"], "CuteMouse loaded"):
            mouse_skip(g, "CuteMouse did not report installation in DOS")
            return
    ls = R.plug_stick(g, "st1", "sd1", ports[0])
    ob["the stick's letters, plugged in at the prompt"] = ls
    ck["the stick plugged in at the prompt: a letter"] = bool(ls)
    letter = ls[-1] if ls else "?"

    def key(*k, wait=0.6):
        g.press(None, *k, hold=0.12)
        time.sleep(wait)

    def clear():
        for _ in range(5):
            g.type(None, "CLS\n")
            time.sleep(2)
            if len([r for r in g.text() if r.strip()]) <= 2:
                break

    def prompt(timeout=30):
        t1 = time.time()
        while time.time() - t1 < timeout:
            if g.prompt_back(g.text()):
                return True
            time.sleep(0.5)
        return False

    def leave(label):
        key("q", wait=2)
        back = prompt()
        R.png_shot(g, "the prompt after Q, " + label)
        ck["Q: the prompt back, " + label] = back
        return back

    clear()
    g.type(None, "CD \\RDCU\n")
    time.sleep(1)
    g.type(None, "C:\\RDCU\\RDCUTRFS\n")
    time.sleep(6)
    R.png_shot(g, "the tree")
    rows = rows_of(g)
    ck["the tree: the title row"] = TITLE in rows[0]
    hct = {"uhci": "UHCI", "ohci": "OHCI", "ehci": "EHCI", "xhci": "xHCI", "nec": "xHCI"}[a.hc]
    ci = find(rows, r"%s controller" % hct)
    si = find(rows, STICK_ROW)
    ob["rows of the controller and of the stick (0 is the title)"] = [ci, si]
    ck["the tree: the controller and the stick listed"] = ci > 0 and si > ci
    ck["the tree: the keys on the last row"] = KEYS_ROW in rows[24]
    if ci <= 0 or si <= ci:
        leave("first run")
        g.ending()
        return
    if mouse_leg:
        mouse_steps(g, ci, si, leave, key)
        g.ending()
        return
    key("home")
    for _ in range(max(si - 1, 0)):
        key("down", wait=0.4)
    time.sleep(2)
    R.png_shot(g, "the stick chosen, its details")
    det = "\n".join(r[33:] for r in rows_of(g))
    ck["the stick's details: its ids"] = "46F4" in det.upper() and "0001" in det
    ck["the stick's details: its drive letter"] = re.search(
        r"Drive letters:\s+" + re.escape(letter) + r":", det
    ) is not None
    key("tab")
    for _ in range(2):
        key("pgdn")
        det += "\n" + "\n".join(r[33:] for r in rows_of(g))
    ck["the stick's details: its partition"] = re.search(r"(?i)FAT16", det) is not None
    ck["the stick's details: its descriptors"] = "Device descriptor" in det
    R.png_shot(g, "the stick's descriptors")
    key("tab")
    for _ in range(max(si - ci, 0)):
        key("up", wait=0.4)
    key("left", wait=2)
    R.png_shot(g, "the controller's branch folded")
    rf = rows_of(g)
    ck["fold: the mark [+] on the controller"] = ci > 0 and "[+]" in rf[ci]
    ck["fold: the devices gone from the list"] = find(rf, STICK_ROW) < 0
    key("ret", wait=2)
    R.png_shot(g, "the controller's branch unfolded")
    ru = rows_of(g)
    ck["unfold: the mark [+] gone"] = ci > 0 and "[+]" not in ru[ci]
    ck["unfold: the stick listed again"] = find(ru, STICK_ROW) > 0
    for _ in range(max(si - ci, 0)):
        key("down", wait=0.4)
    time.sleep(1)
    key("l", wait=2)
    R.png_shot(g, "the log")
    rl = "\n".join(rows_of(g))
    ck["the log: the driver's lines"] = "dos:" in rl
    key("tab", wait=1)
    key("s", wait=1)
    R.png_shot(g, "the name asked")
    ck["save: the name asked on the last row"] = "Save the report as" in "\n".join(rows_of(g))
    key("ret", wait=6)
    R.png_shot(g, "the report saved")
    ck["save: the message on the last row"] = re.search(r"(?i)report", rows_of(g)[24] or "") is not None
    key("e", wait=2)
    R.png_shot(g, "the question of safe removal")
    rq = "\n".join(rows_of(g))
    ck["safe removal: the question"] = "Prepare" in rq and "for removal" in rq
    key("y", wait=8)
    R.png_shot(g, "the answer of safe removal")
    ra = "\n".join(rows_of(g))
    ob["the answer box"] = [r.strip() for r in ra.split("\n") if "removed" in r or "not stopped" in r or "Device" in r][:4]
    ck["safe removal: the answer says it can be removed"] = "can now be removed safely" in ra
    key("ret", wait=4)
    R.png_shot(g, "the tree after safe removal")
    rs = "\n".join(rows_of(g))
    ck["safe removal: the stick marked safe to remove"] = re.search(r"(?i)safe to remove", rs) is not None
    # the stick taken out with the Tree open: the driver sees it gone and the Tree, on its own
    # refresh and then by hand, shows the controller without it
    gone = r"(?m)^(?:usbnt: device \d+: removed\b|slot \d+: device removed)"
    n0 = len(re.findall(gone, g.log()))
    g.q.cmd("device_del", id="st1")
    ck["the stick taken out with the Tree open: the driver's log says the device removed"] = g.wait_log(gone, n0 + 1, 30)
    time.sleep(4)
    R.png_shot(g, "the tree after the stick went")
    rw = rows_of(g)
    ck["the stick taken out: the stick row gone on the Tree's own refresh"] = find(rw, STICK_ROW) < 0
    key("r", wait=3)
    R.png_shot(g, "the tree refreshed after the stick went")
    rr = rows_of(g)
    ck["the stick taken out: the stick row gone after R"] = find(rr, STICK_ROW) < 0
    ck["the stick taken out: the controller still listed"] = find(rr, r"%s controller" % hct) > 0
    ck["the stick taken out: the Tree still running (title and keys rows)"] = (
        TITLE in rr[0] and KEYS_ROW in rr[24])
    leave("first run")
    g.type(None, "C:\\RDCU\\RDCUTRFS /50\n")
    time.sleep(6)
    R.png_shot(g, "RDCUTRFS /50")
    r50 = rows_of(g, 50)
    ck["/50: 50 rows used (the keys row on row 50)"] = KEYS_ROW in r50[49] and TITLE in r50[0]
    leave("/50")
    clear()
    g.type(None, "C:\\RDCU\\RDCUTRFS /M\n")
    time.sleep(6)
    R.png_shot(g, "RDCUTRFS /M")
    ck["/M: the tree drawn"] = TITLE in rows_of(g)[0]
    leave("/M")
    g.shot("at the end")
    g.ending()


def sc_trfs_after(g):
    """the report and the stick read on the host"""
    a, ck, ob = g.a, g.ck, g.ob
    try:
        r1 = H.get_file(g.disk, "/RDCU/RDCUTREE.TXT") if a.scenario == "trfs" else None
        st = H.get_file(os.path.join(g.dir, "stick1.img"), "/TREE.TXT")
    except Exception as e:
        g.r["host_error"] = str(e)
        ck["host: the run's disk read"] = False
        return
    if a.scenario == "trfs":
        ck["RDCUTREE.TXT: saved"] = r1 is not None
    if r1 is not None:
        with open(os.path.join(g.dir, "RDCUTREE.TXT"), "wb") as f:
            f.write(r1)
        letters = ob.get("the stick's letters, plugged in at the prompt", [])
        report_checks(ck, ob, "RDCUTREE.TXT", r1.decode("cp437"), a, False, 0, letters[-1] if letters else "")
    ck["the stick's file as written before"] = st == T.STICK_TEXT.encode("ascii")


if __name__ == "__main__":
    R.SCENARIOS["trfs"] = (sc_trfs, sc_trfs_after)
    R.SCENARIOS["trfs-mouse"] = (sc_trfs, sc_trfs_after)
    if "--scenario" not in sys.argv:
        sys.argv[1:1] = ["--scenario", "trfs"]
    if "--wincmd" not in sys.argv:
        sys.argv[1:1] = ["--wincmd", "NONE"]
    sys.exit(R.main())
