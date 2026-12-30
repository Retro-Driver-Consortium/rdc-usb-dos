"""A dock in plain DOS (design record 0034, section 4.5): an xHCI controller on a PCI Express root port with a
keyboard and a stick on it, on a PC with no other USB controller. Run by hand or by a queue job, not by
scripts\\build.ps1.

hot: the driver loads with /PCIHP, the controller is plugged in at the DOS prompt, taken out again by the slot's
attention button and plugged in a second time with a stick of other contents; before the button a file is written
to the stick. After the run the sticks' images must hold their files unchanged, and that file, with both FAT
copies alike; a critical error fails the run. eject: as hot, but the stick is first removed safely (RDCUTRDO /E)
and must stay without a letter until the controller has gone. reserve: the same, the root port given a memory window at boot.
refuse: the stick's cache flush fails (QEMU's blkdebug), so the button's stop must be refused, twice: the slot
keeps its power, the controller stays and the stick goes on reading. once: the first flush alone fails: the first
press refused, the second takes the controller out. two: two controllers as two functions of one card, the
failing stick on the second: the press refused, the first controller (stopped before) started again. win: Windows 3.1 in 386 enhanced mode (--vxd; the start disk on a PIIX IDE controller, on q35's AHCI it does not
start), the button pressed while it runs: after Windows the press is forgotten, the stick reads, and a press in
DOS takes the controller out.
cold: everything is there at power-on, /PCIHP given. coldplain: everything is there at power-on, no switch.

Passes: the USB keyboard types, the stick gets a letter and a file copied from it is the same (in hot and reserve,
before and after the replug). No Thunderbolt tunnel and no surprise removal. Uses the helpers of cdrun.py's guest
(readrun.Guest). --switches gives RDCUDOS.SYS more switches (/D for the log of a failed start)."""
import argparse, os, re, struct, sys, time
import cdrun as C
R, H = C.R, C.H

TEXT = "RDCU-DOCK-STICK"
# no two sectors alike; the second presence's stick holds other bytes under the same names
DATA, DATA2, NEW = H.gen_data(128 * 1024, 21), H.gen_data(128 * 1024, 22), H.gen_data(128 * 1024, 23)


def files(data):
    return {"STICK.TXT": TEXT.encode("ascii") + b"\r\n", "BIG.BIN": data}


def fats_agree(img):
    """both copies of the stick's FAT are the same"""
    with open(img, "rb") as f:
        f.seek(63 * 512)
        boot = f.read(512)
        size, reserved, count = struct.unpack_from("<H", boot, 11)[0], struct.unpack_from("<H", boot, 14)[0], boot[16]
        sectors = struct.unpack_from("<H", boot, 22)[0] or struct.unpack_from("<I", boot, 36)[0]
        fats = []
        for i in range(count):
            f.seek(63 * 512 + (reserved + i * sectors) * size)
            fats.append(f.read(sectors * size))
    return count == 2 and sectors > 0 and fats[0] == fats[1]


def stick_as(img, expected):
    """the stick holds the files expected, byte for byte, and no other"""
    fs = H.PyFatFS(img, offset=H.part_offset(img), read_only=True)
    try:
        names = sorted(n.upper() for n in fs.listdir("/"))
        return names == sorted(expected) and all(fs.readbytes("/" + n) == d for n, d in expected.items())
    finally:
        fs.close()


def our_letters(log):
    """the letters the driver's block units have: those it names at loading and those it gave a disk"""
    ours = set()
    for count, first in re.findall(r"dos: blk: (\d+) unit\(s\) from ([A-Z]):", log):
        ours.update(chr(ord(first) + i) for i in range(int(count)))
    ours.update(re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", log))
    return {c.lower() for c in ours}


def empty_units_own(errors, letters):
    """every one of the error screens is "Not ready" of one of letters"""
    for e in errors:
        seen = re.findall(r"^(.*?)\s*(?:error )?(?:reading|writing) drive ([a-z])", "\n".join(e[1:]).lower(), re.M)
        if not seen or not all(what.startswith("not ready") and d in letters for what, d in seen):
            return False
    return True


def judge(g):
    """after the run, from the guest's disk and the sticks' images"""
    read = lambda name: H.get_file(g.disk, "/RDCU/" + name)
    for label, name in g.outputs:
        out = (read(name) or b"").decode("cp437")
        g.ob[label] = out.splitlines()
        if label.startswith("copy"):
            g.ck[label + ": its output has no error"] = bool(out.strip()) and not re.search(BAD, out, re.I)
    for n in g.copies:
        g.ck["the copy %d on C: equal to the stick's file" % n] = read("BIG%d.BIN" % n) == (DATA if n == 1 else DATA2)
    for i, (img, expected) in enumerate(sorted(g.sticks.items())):
        g.ck["stick %d holds its files unchanged, and what was written" % (i + 1)] = stick_as(img, expected)
        g.ck["stick %d: both FAT copies agree" % (i + 1)] = fats_agree(img)
    if g.removed:
        g.ck["the stick left in the dock stays stopped"] = "safe to remove" in (read(g.removed) or b"").decode("cp437")
    if g.old:
        letter, back, rows = g.old
        out = (read("DIR.TXT") or b"").decode("cp437").lower() + "\n".join(rows).lower()
        own = empty_units_own(g.empty, {letter})
        g.ck["the old letter lists nothing after safe removal"] = (
            back and own and (bool(g.empty) or "invalid drive" in out) and
            "directory of" not in out and "volume in drive" not in out)
    ours = our_letters(g.log())
    for i, (letter, errors) in enumerate(g.search):
        g.ob["search %d's critical errors" % (i + 1)] = errors
        # only an empty unit of the driver's: not the letter that turned out to hold the stick
        g.ck["search %d: no critical error but an empty unit of the driver's" % (i + 1)] = empty_units_own(
            errors, ours - {(letter or "").lower()})
    g.ob["critical errors"] = g.errors
    g.ob["critical errors of the emptied letter"] = g.empty
    g.ck["no critical error but the emptied letter's own"] = not g.errors


BAD = r"error|not ready|not found|invalid|denied|insufficient|abort|fail"


def typed(g, command, label, errors, timeout=60):
    """a command typed on the PS/2 keyboard, until DOS is back at its prompt: (returned, the screen's rows).
    A critical error waits for its answer, so none can scroll off unread: each one's rows go to errors and it
    is answered F. Messages a command does not let be redirected stay on the screen, returned here."""
    g.type(None, "CLS\n")
    time.sleep(1.0)
    g.type(None, command + "\n")
    end, head, asked = time.time() + timeout, command.lower()[:24], 0
    while time.time() < end:
        rows = [r.rstrip() for r in g.text() if r.strip()]
        if rows and re.search(R.CRIT_OPEN, rows[-1], re.I):
            errors.append([label] + rows[-8:])
            asked += 1
            g.type(None, "F")
            time.sleep(2)
            if asked > 6:
                break
            continue
        if len(rows) > 1 and H.DOS_PROMPT.fullmatch(rows[-1]) and any(head in r.lower() for r in rows[:-1]):
            return True, rows
        time.sleep(0.4)
    g.shot(label)
    return False, [r.rstrip() for r in g.text() if r.strip()]


def redirected(g, command, label, timeout=120):
    """a command whose output goes to a file on C:, read and judged after the run"""
    name = "OUT%d.TXT" % len(g.outputs)
    g.outputs.append((label, name))
    g.ck[label + ": back at the prompt"] = typed(g, command + " > C:\\RDCU\\" + name, label, g.errors, timeout)[0]
    return name


def dock(g, stick, n, plug):
    """the n-th presence of the dock: what serves it, the copy, the typing; the stick's letter"""
    round_ = "" if n == 1 else ", plugged in again"
    drive = "sd%d" % n
    cold = g.a.variant.startswith("cold")
    mark = len(g.log())
    if not cold and g.a.variant in ("refuse", "once"):
        g.q.cmd("blockdev-add", **{"driver": "raw", "node-name": drive, "file": {
            "driver": "blkdebug", "image": {"driver": "file", "filename": stick.replace("\\", "/")},
            "inject-error": [{"event": "none", "iotype": "flush", "errno": 5, "once": g.a.variant == "once"}]}})
    elif not cold:
        g.q.cmd("human-monitor-command", **{"command-line": "drive_add 0 if=none,id=%s,format=raw,file=%s"
                                           % (drive, stick.replace("\\", "/"))})
    if plug and g.a.variant == "two":
        # function 1 first: QEMU shows a multifunction card to the slot when function 0 arrives
        g.q.cmd("device_add", driver="qemu-xhci", id="hc1", bus="rp0", addr="00.1", p2=6, p3=4)
        g.q.cmd("device_add", driver="qemu-xhci", id="hc0", bus="rp0", addr="00.0", multifunction=True, p2=6, p3=4)
        time.sleep(15)
    elif plug:
        g.q.cmd("device_add", driver="qemu-xhci", id="hc0", bus="rp0", p2=6, p3=4)
        time.sleep(10)
    if not cold:
        g.q.cmd("device_add", driver="usb-kbd", id="kbd", bus="hc0.0", port="1", display="vga1")
    g.ck["a keyboard on the dock is served" + round_] = g.wait_log(H.HIDDEV + "keyboard", n, 60)
    if not cold:
        g.q.cmd("device_add", driver="usb-storage", id="st%d" % n, drive=drive, bus="hc0.0", port="2")
    if g.a.variant == "two":
        g.q.cmd("blockdev-add", **{"driver": "raw", "node-name": "bad", "file": {
            "driver": "blkdebug", "image": {"driver": "file", "filename": g.bad.replace("\\", "/")},
            "inject-error": [{"event": "none", "iotype": "flush", "errno": 5, "once": False}]}})
        g.q.cmd("device_add", driver="usb-storage", id="stbad", drive="bad", bus="hc1.0", port="2")
        time.sleep(10)
    time.sleep(15)
    g.ob["driver's lines" + round_] = [l.strip() for l in g.log()[mark:].split("\n")
                                       if "RDCUDOS:" in l or "storage:" in l or "blk:" in l or "xhci" in l.lower() or
                                       "pcihp:" in l and "dos:" in l][:40]
    searched = []                       # the search's critical errors, judged apart: an empty unit answers one
    letter = next((d for d in "DEFGH" if any(TEXT in r for r in typed(
        g, "TYPE %s:\\STICK.TXT" % d, "stick at " + d + round_, searched, 30)[1])), None)
    g.search.append((letter, searched))
    g.ck["the stick on the dock has a letter and reads" + round_] = letter is not None
    if letter:
        redirected(g, "COPY /B %s:\\BIG.BIN C:\\RDCU\\BIG%d.BIN" % (letter, n), "copy from the stick" + round_)
        g.copies.append(n)
    g.cmd("vga1", "ECHO DOCK.KEYS.%d" % n, ["DOCK.KEYS.%d" % n], "typed on the dock's keyboard" + round_, usb=True)
    return letter


def take_out(g):
    """the slot's attention button: True once the driver has taken the controller out and QEMU has removed it"""
    g.q.events = []
    g.q.cmd("device_del", id="hc0")
    g.ck["the attention button: the controller stopped and taken out"] = g.wait_log(
        r"dos: pcihp: xHCI at [0-9A-Fa-f]+, its stop asked: taken out", 1, 90)
    # the slot's power-off ends QEMU's removal, after the driver's answer
    deleted = False
    end = time.time() + 90
    while not deleted and time.time() < end:
        g.q.cmd("query-status")
        deleted = any(e["event"] == "DEVICE_DELETED" and e["data"].get("device") == "hc0" for e in g.q.events)
        time.sleep(1)
    g.ck["QEMU removed the controller"] = deleted
    g.ck["the driver was told the controller has gone"] = g.wait_log(
        r"dos: pcihp: gone 01:00\.0 [^\n]*generation %s\)" % (r"\d+" if g.a.variant == "once" else "1"), 1, 60)
    return deleted


def refused(g, letter, n, function="0"):
    """the n-th press whose stop is refused: the slot on, the controller there, the stick reading"""
    round_ = ", press %d" % n
    g.q.events = []
    g.q.cmd("device_del", id="hc0")
    g.ck["the stop refused for the flush" + round_] = g.wait_log(
        r"dos: pcihp: stop refused: 01:00\.%s: data not written to a disk" % function, n, 90)
    g.ck["the slot stays on" + round_] = g.wait_log(r"dos: pcihp: the slot stays on 01:00\.0", n, 30)
    time.sleep(20)
    g.q.cmd("query-status")
    g.ck["QEMU keeps the controller" + round_] = not any(e["event"] == "DEVICE_DELETED" and
                                                         e["data"].get("device") == "hc0" for e in g.q.events)
    searched = []
    g.ck["the stick still reads after it" + round_] = any(
        TEXT in r for r in typed(g, "TYPE %s:\\STICK.TXT" % letter, "stick after press %d" % n, searched, 30)[1])
    g.ck["no critical error after it" + round_] = not searched


def written(g, letter, img):
    """a file written to the stick: QEMU passes a flush on, and blkdebug fails it, only after a write"""
    redirected(g, "COPY /B C:\\RDCU\\NEW.BIN %s:\\OUT.BIN" % letter, "copy to " + letter)
    g.sticks[img] = dict(g.sticks[img], **{"OUT.BIN": NEW})


def windows(g):
    """Windows 3.1 in 386 enhanced mode started and ended, the button pressed while it runs"""
    mark = len(g.log())
    g.type(None, "C:\\WINDOWS\\WIN\n")
    time.sleep(90)
    g.ob["screen in Windows"] = [r.rstrip() for r in g.text() if r.strip()][:10]
    g.q.cmd("screendump", filename=os.path.join(g.dir, "windows.ppm").replace("\\", "/"))
    g.ck["Windows had the controllers when the button was pressed"] = g.wait_log(
        r"dos: pcihp: stopped: the controllers it started to be removed", 1, 1)
    # whether Windows still runs at the press: without it the press is one in DOS
    g.ck["Windows still ran when the button was pressed"] = "Windows ended" not in g.log()[mark:]
    try:
        g.q.cmd("device_del", id="hc0")
        g.ob["press in Windows"] = "sent"
    except Exception as e:
        g.ob["press in Windows"] = repr(e)
    time.sleep(20)
    for keys in (("alt", "f4"), ("ret",)):
        g.q.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in keys])
        time.sleep(3)
    time.sleep(40)
    g.ob["driver's lines around Windows"] = [l.strip() for l in g.log()[mark:].split("\n")
                                             if "pcihp:" in l or "RDCUDOS:" in l or "blk:" in l][:40]


def run(g):
    a = g.a
    cold = a.variant.startswith("cold")
    extra = {"/RDCU/NEW.BIN": NEW}
    if a.variant == "eject":
        extra["/RDCU/RDCUTRDO.EXE"] = open(os.path.join(a.driver, "RDCUTRDO.EXE"), "rb").read()
    if a.variant == "win":
        extra["/RDCU/RDCUENH.386"] = open(a.vxd, "rb").read()
    g.prepare(extra=extra)
    stick = os.path.join(g.dir, "dockstick.img")
    H.make_vol(stick, 32, False, files(DATA), "RDCUDOCK")
    g.sticks[stick] = files(DATA)
    if a.variant == "two":
        g.bad = os.path.join(g.dir, "badstick.img")
        H.make_vol(g.bad, 32, False, {"STICK2.TXT": TEXT.encode("ascii") + b"\r\n"}, "RDCUBAD")
        g.sticks[g.bad] = {"STICK2.TXT": TEXT.encode("ascii") + b"\r\n"}
    devices = ["secondary-vga,id=vga1"]
    if cold:
        devices += ["qemu-xhci,id=hc0,bus=rp0,p2=6,p3=4", "usb-kbd,id=kbd,bus=hc0.0,port=1,display=vga1",
                    "usb-storage,id=st1,drive=sd1,bus=hc0.0,port=2"]
        g.a.qemu_arg += ["-drive", "file=%s,format=raw,if=none,id=sd1" % stick.replace("\\", "/")]
    g.start(devices)
    ok = g.wait_screen(H.MARK, 300, "boot")[1]
    g.ck["prompt after boot"] = bool(ok)
    letter = dock(g, stick, 1, not cold)
    if cold or letter is None:
        return
    if a.variant == "two":
        other = next((d for d in "DEFGH" if d != letter and any(TEXT in r for r in typed(
            g, "TYPE %s:\\STICK2.TXT" % d, "second stick at " + d, [], 30)[1])), None)
        g.ck["the second controller's stick reads"] = other is not None
        if other:
            written(g, other, g.bad)
        written(g, letter, stick)
        refused(g, letter, 1, "1")
        g.ck["the controller stopped before the refusal started again"] = g.wait_log(
            r"dos: pcihp: xHCI at [0-9A-Fa-f]+, its stop asked: taken out", 1, 1) and g.ck.get(
            "the stick still reads after it, press 1", False)
        if other:
            g.ck["the refusing controller's stick still reads"] = any(TEXT in r for r in typed(
                g, "TYPE %s:\\STICK2.TXT" % other, "second stick after", [], 30)[1])
        return
    if a.variant == "win":
        mark = len(g.log())
        windows(g)
        time.sleep(30)
        since = g.log()[mark:]
        g.ck["Windows ended"] = "shell: Windows ended" in since
        g.ck["the press made under Windows forgotten"] = "made while the hot plug was stopped: forgotten" in since
        g.ck["no stop asked after Windows"] = "its stop asked" not in since
        searched = []
        letter = next((d for d in "DEFGH" if any(TEXT in r for r in typed(
            g, "TYPE %s:\\STICK.TXT" % d, "stick after Windows at " + d, searched, 30)[1])), None)
        g.search.append((letter, searched))
        g.ck["after Windows the stick has a letter and reads"] = letter is not None
        if letter:
            take_out(g)
        return
    if a.variant in ("refuse", "once"):
        written(g, letter, stick)
        refused(g, letter, 1)
        if a.variant == "once":
            take_out(g)
        else:
            refused(g, letter, 2)
        return
    if a.variant == "eject":
        # removed safely and left in the running controller: it stays stopped
        redirected(g, "C:\\RDCU\\RDCUTRDO /E %s:" % letter, "safe removal of the stick", 60)
        g.ck["safe removal: the driver stopped the stick"] = g.wait_log("it can be removed", 1, 30)
        mark = len(g.log())
        time.sleep(30)
        g.removed = redirected(g, "C:\\RDCU\\RDCUTRDO", "the driver's state after safe removal", 60)
        # DOS's answer for the old letter: unknown to it, or kept with no disk (its critical error)
        back, rows = typed(g, "DIR %s: > C:\\RDCU\\DIR.TXT" % letter, "the old letter", g.empty)
        g.old = (letter.lower(), back, rows)
        g.ck["no disk given a letter after safe removal"] = " -> " not in g.log()[mark:]
    else:
        # written and the button pressed straight after, with no safe removal first
        redirected(g, "COPY /B C:\\RDCU\\NEW.BIN %s:\\OUT.BIN" % letter, "copy to the stick")
        g.sticks[stick]["OUT.BIN"] = NEW
    if not take_out(g):
        return
    time.sleep(10)
    second = os.path.join(g.dir, "dockstick2.img")
    H.make_vol(second, 32, False, files(DATA2), "RDCUDOCK")
    g.sticks[second] = files(DATA2)
    dock(g, second, 2, True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    for k in ("base", "system", "driver", "run"):
        ap.add_argument("--" + k, required=True)
    ap.add_argument("--vxd", default="", help="win: RDCUENH.386 of the same build as --driver")
    ap.add_argument("--port", type=int, default=4940)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--nasm", default="")
    ap.add_argument("--switches", default="")
    ap.add_argument("--bios", default="", help="QEMU's firmware folder (-L)")
    ap.add_argument("--variant", default="hot", choices=["hot", "reserve", "eject", "cold", "coldplain", "refuse", "once", "two", "win"])
    a = ap.parse_args()
    a.scenario, a.mem, a.hc, a.cpu, a.ram, a.cdsw, a.smm = "dock", "raw", "xhci", "pentium", 32, "", "auto"
    for k in ("cdrom", "ctmouse", "windrv", "dos4gw", "cwsdpmi", "hdpmi32", "djgpp_exe", "hxrt", "floppy"):
        setattr(a, k, "")
    a.failbios, a.trace, a.key_scale = None, [], 1.0
    a.qemu_arg = ["-machine", "q35", "-global", "ICH9-LPC.acpi-pci-hotplug-with-bridge-support=off",
                  "-device", "pcie-root-port,id=rp0,chassis=1,slot=1" +
                  (",mem-reserve=8M,pref64-reserve=8M" if a.variant == "reserve" else "")]
    if a.bios:
        a.qemu_arg += ["-L", a.bios]
    # prepare() writes these on the driver's line and result.json records them
    a.switches = " ".join(s for s in ("" if a.variant == "coldplain" else "/PCIHP", a.switches) if s)
    if a.variant == "win":
        a.switches += " /WINVXD:31"
        popen = R.subprocess.Popen

        def on_piix(cmd, *args, **kw):
            for i, x in enumerate(cmd):
                if x.startswith("ide-hd,drive=hd0,bus=ide.0"):
                    cmd = cmd[:i - 1] + ["-device", "piix3-ide,id=pide,addr=0x3", "-device",
                                         x.replace("bus=ide.0", "bus=pide.0")] + cmd[i + 1:]
                    break
            return popen(cmd, *args, **kw)

        R.subprocess.Popen = on_piix
    g = C.CdGuest(a)
    g.copies, g.outputs, g.errors, g.empty, g.search, g.sticks, g.removed, g.old = [], [], [], [], [], {}, None, None
    try:
        run(g)
    finally:
        g.stop()
        try:
            judge(g)
        except Exception as e:
            g.ck["judged"] = False
            g.ob["judge"] = repr(e)
        g.finish()
    print("\n".join("%s %s" % ("PASS" if v else "FAIL", k) for k, v in g.ck.items()))
    print("\n".join(l for l in g.log().split("\n")
                    if ("pcihp:" in l and "dos:" in l) or "xhci" in l.lower() and "figures" not in l))
    return 0 if g.ck and all(g.ck.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
