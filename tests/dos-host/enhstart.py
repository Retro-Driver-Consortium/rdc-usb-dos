"""The readings of enhancedrun.py that differ in how Windows is started, in what it is given at its
start and in what has to be left after it. Each ends in DOS with a file of the stick read by the USB
keyboard's command and another written to it.

start-again        a session in 386 enhanced mode, then WIN with nothing after it, in the mode it takes
start-standard     WIN /S: the DOS driver goes on serving
start-real         WIN /R, of Windows 3.0
start-missing      the enhanced mode driver's file is nowhere
start-foreign      it is of another build: its package differs from the DOS driver's
start-alone        Windows loads the driver from SYSTEM.INI, and RDCUDOS.SYS is not there
start-abort        Windows gives up after its broadcast: KRNL386.EXE is an empty file. start-abort-off
                   is its control, with /NOVXD
start-quit         the first Windows program ends Windows at once
start-preflight    the driver's preparation fails after its last step (hold 10), and DOS takes USB
                   back; start-preflight-win the same with /WIN, where USB stays off
start-tables       the driver's copy of the offer, and the settings its cores are started with, are
                   those DOS wrote, with values of the settings file that are no defaults
start-excluded     a second controller of another type, excluded by /NOOHCI, and
start-skipped      by its place with /NOHC: nobody writes to it from the broadcast on
start-companion    the driver's file is on a stick that is BIOS disk 81h: Windows is refused
start-loader       WIN.COM is on such a stick: Windows is refused
start-second       Windows is on a second IDE disk, and C: has none of its programs
start-boot         DOS itself was started from the USB disk: Windows is refused
start-boot-win     the same with /WIN: the disk's controller is not Windows', and the disk is still read
start-boot-plain   its control, without the driver

Each function that needs enhancedrun.py's own helpers takes that module as E."""

import re
import struct
import time
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import enhprobe as P
import hostrun as H
import readrun as R

READINGS = {
    **dict.fromkeys(("start-again", "start-standard", "start-real", "start-missing", "start-foreign", "start-alone",
                     "start-abort", "start-quit", "start-preflight", "start-tables", "start-companion", "start-loader",
                     "start-second", "start-boot", "start-boot-plain"), ""),
    "start-abort-off": " /NOVXD", "start-preflight-win": " /WIN", "start-excluded": " /NOOHCI",
    "start-skipped": " /NOHC:00:09.0", "start-boot-win": " /WIN"}
HOLDS = {"start-alone": P.PROBE, "start-tables": P.PROBE, "start-preflight": 10, "start-preflight-win": 10}
PROGRAMS = {name: {"WINCALL.EXE": None} for name in READINGS}
BOOTS = ("start-boot", "start-boot-win", "start-boot-plain")
NO_DOS_DRIVER = ("start-alone", "start-boot-plain")
BIOS_STICK = ("start-companion", "start-loader")
TWO_CONTROLLERS = ("start-excluded", "start-skipped")
TRACED = ("start-preflight", "start-preflight-win", *TWO_CONTROLLERS)
OTHER_DEVICE = 9                        # the PCI device of the second controller, as /NOHC: names it
REFUSALS = {
    "start-companion": "Windows not started: companion image is on a drive served by RDCUDOS",
    "start-loader": "Windows not started: loader is on a drive served by RDCUDOS",
    "start-boot": "Windows is not started: it would start from the USB disk this driver serves"}
REFUSED_LOG = {**{name: "shell: " + words for name, words in REFUSALS.items()},
               "start-boot": "shell: Windows not started (CX set): DOS started from BIOS disk 80h, which this driver serves"}
# contract 0.51's RDCU_SET_*: what start-tables gives them, and what it leaves alone.
SETTINGS = {0: ("RdcUsbXhciCommandTimeoutMs", 7000), 3: ("RdcUsbHubMultiTt", 1), 4: ("RdcUsbUsb3Hubs", 0),
            5: ("RdcUsbVendorConfig", 0), 9: ("RdcUsbIsoQueueMs", 160), 10: ("RdcUsbXhciPacketAlign", 2),
            11: ("RdcUsbXhciDoorbellReadback", 0), 12: ("RdcUsbIsoBeforeInterrupt", 0)}
SPEED = 150
HELD_QUEUE_MS = 128                     # RDCU_VXD_ISO_QUEUE_MS: 160 is above it
DEBUG_LEVEL = 2, 3                      # the entry, and what /D sets
SETTINGS_AT, SETTINGS_HEAD, ENTRY = 16 + 48 * 16, struct.Struct("<3IH2B2H"), struct.Struct("<3I")     # RDHO_TABLES
EXCLUDED, RELEASED, LEFT_OFF = range(3)         # RDHO_PCI's disposition


def needs(reading, version):
    if reading == "start-real" and version != 30:
        return "start-real is WIN /R, which Windows 3.0 alone has"
    return None


# -- what the guest is given ---------------------------------------------------------------

def foreign(vxd, stamp):
    """The driver's file with one bit of its package's identity changed."""
    at = vxd.index(stamp)
    return vxd[:at] + bytes([vxd[at] ^ 1]) + vxd[at + 1:]


def guest_files(E, a, ini, config, name, vxd, stamp, system_ini):
    """Files of the guest in place of prepare_guest's own; None: the guest has none by that name."""
    reading = a.reading
    files = {"/RDCU/LOCAL.BIN": E.disk_data(2)}
    files.update(("/RDCU/READ%d.BIN" % n, None) for n in (1, 2))
    both = ["/WINDOWS/SYSTEM/%s" % name, "/RDCU/%s" % name] if name else []
    if reading == "start-missing":
        files.update(dict.fromkeys(both))
    elif reading == "start-foreign":
        files.update(dict.fromkeys(both, foreign(vxd, stamp)))
    elif reading == "start-alone":
        files[E.SYSTEM_INI] = E.direct_vxd(system_ini, name)
    elif reading in ("start-abort", "start-abort-off"):
        files["/WINDOWS/SYSTEM/KRNL386.EXE"] = b""
    elif reading == "start-second":
        files.update(dict.fromkeys(("/WINDOWS/WIN.COM", "/WINDOWS/PROGMAN.EXE", "/WINDOWS/SYSTEM/WIN386.EXE",
                                    "/WINDOWS/SYSTEM/KRNL386.EXE", "/WINDOWS/SYSTEM/USER.EXE", "/WINDOWS/SYSTEM/GDI.EXE")))
    elif reading == "start-quit":
        files["/WINDOWS/WIN.INI"] = R.ini_set(ini, "windows", "run", r"C:\RDCU\WINCALL.EXE").encode("cp437")
    elif reading == "start-tables":
        files["/RDCU/RDCUSBD.INI"] = "".join(["[RdcUsb]\r\n", *("%s=%d\r\n" % row for row in SETTINGS.values()),
                                              "RdcUsbDosPointerSpeed=%d\r\n" % SPEED]).encode("ascii")
    if reading in NO_DOS_DRIVER:
        config = "\r\n".join(line for line in config.split("\r\n") if "RDCUDOS.SYS" not in line)
    if reading == "start-companion":
        config = config.replace("C:\\RDCU\\RDCUDOS.SYS", "D:\\RDCU\\RDCUDOS.SYS")
    return files, config


def media(E, g, stick, second, files):
    """The stick, and for start-second the other disk, as the reading has them. files: the driver's by name."""
    a = g.a
    if a.reading == "start-companion":
        fs = H.PyFatFS(stick, offset=H.part_offset(stick))
        try:
            fs.makedir("/RDCU")
            for name, data in files.items():
                fs.writebytes("/RDCU/" + name, data)
        finally:
            fs.close()
    elif a.reading == "start-loader":
        E.copy_windows_to_stick(a.base, stick)
    elif a.reading == "start-second":
        H.make_vol(second, 32, False, {}, "RDCUWIN")
        E.copy_windows_to_stick(a.base, second)
        H.put_vol(second, {"WINDOWS/WIN.INI": H.get_file(g.disk, "/WINDOWS/WIN.INI")})


def devices(a, ctl):
    """The controller and, for the readings of two, an OHCI with a mouse."""
    if a.reading not in TWO_CONTROLLERS:
        return ctl
    return ctl + ["pci-ohci,id=hc1,addr=0x%x" % OTHER_DEVICE, "usb-mouse,id=mouse1,bus=hc1.0,port=1"]


# -- the verdicts --------------------------------------------------------------------------

BEGUN, ENDED = "RDCUWIN: 1605h return SIS returned", "RDCUWIN: 1606h entry"
ENTERED = "RDCUWIN: 1605h entry"


def register_writes(E, trace, begun=BEGUN):
    """How often each type of controller was written to from the line begun to 1606h, and outside
    that, by QEMU's own trace, port E9h's lines in it; None unless there was one such span."""
    inside, outside, spans, now = dict(uhci=0, ohci=0), dict(uhci=0, ohci=0), 0, False
    e9 = bytearray()
    for line in trace:
        line = E.TRACE_TIMESTAMP.sub("", line, count=1)
        event = line.split(None, 1)
        kind = E.TRANSFER_WRITE_EVENTS.get(event[0]) if event else None
        if kind:
            (inside if now else outside)[kind] += 1
            continue
        byte = E.TRANSFER_E9.match(line)
        if not byte:
            continue
        if int(byte[1], 16) != 10:
            e9.append(int(byte[1], 16))
            continue
        message = e9.decode("ascii", "replace")
        e9.clear()
        if message.startswith(begun):
            spans += 1
            now = True
        elif message.startswith(ENDED) and now:
            now = False
    return (inside, outside) if spans == 1 and not now else None


def mode_of(log, number):
    """The mode in which Windows ran WINCALL.EXE number, by its own flags."""
    modes = re.findall(r"^LEG MODE %d (ENHANCED|STANDARD|REAL)\r?$" % number, log, re.M)
    return modes[0] if len(modes) == 1 else None


def undisturbed(E, log):
    """DOS kept its controllers through a start that is not one in 386 enhanced mode."""
    return not re.search("%s|%s|%s|%s|USB running in Windows" % (R.HO_GIVE, BEGUN, E.STOP, E.RESTART), log)


def expected_dispositions(functions, reading):
    """What the offer says of each controller."""
    other = lambda row: reading in TWO_CONTROLLERS and row["bdf"] == OTHER_DEVICE << 3
    return [dict(row, disposition=EXCLUDED if other(row) else RELEASED) for row in functions]


def held_rows(rows):
    """What every core but xHCI's is started with: the same with the sound's queue held down."""
    return [(n, min(value, HELD_QUEUE_MS) if n == 9 else value, 1) for n, value, _ in rows]


def tables_verdict(dos, copy, core, xhci):
    """dos: the tables where DOS wrote them, copy: the driver's, core: the settings its core was started with,
    xhci: whether that is the xHCI's."""
    names = ("the driver's copy of the offer is DOS's, byte for byte",
             "the offer has the values of the settings file and of the switch",
             "the cores are started with the same values")
    if not dos or len(dos) < SETTINGS_AT + SETTINGS_HEAD.size or dos[:4] != b"RDHT":
        return dict.fromkeys(names, False)
    _, _, ownership, speed, level, _, _, count = SETTINGS_HEAD.unpack_from(dos, SETTINGS_AT)
    rows = [ENTRY.unpack_from(dos, SETTINGS_AT + SETTINGS_HEAD.size + ENTRY.size * n) for n in range(count)]
    values = {row[0]: row[1] for row in rows}
    wanted = {**{n: value for n, (_, value) in SETTINGS.items()}, DEBUG_LEVEL[0]: DEBUG_LEVEL[1]}
    given = [ENTRY.unpack_from(core, ENTRY.size * n) for n in range(len(core or b"") // ENTRY.size)]
    return dict(zip(names, (
        dos == copy,
        [row[0] for row in rows] == list(range(count)) and speed == SPEED and level == DEBUG_LEVEL[1] and
        bool(ownership & 8) and {n: values.get(n) for n in wanted} == wanted,
        count > max(wanted) and given == ([(n, value, 1) for n, value, _ in rows] if xhci else held_rows(rows)))))


def quit_verdict(log):
    return {"a Windows program ended Windows with the controller just started, and USB stopped cleanly": P.in_order(
        log, "USB running in Windows", "USB controller started", "LEG QUIT", "USB stopped", ENDED)}


def abort_verdict(E, reading, log):
    """start-abort had an offer, and start-abort-off none; both went through Windows' two broadcasts."""
    steps = [re.search(pattern, log) for pattern in (ENTERED, E.STOP, "RDCUWIN: 1605h return stopped CX=0000", ENDED, E.RESTART)]
    places = [step.start() if step else -1 for step in steps]
    offered = BEGUN in log
    return {"the start was given up between Windows' two broadcasts": -1 not in places and places == sorted(places) and
                len(re.findall(ENTERED, log)) == 1,
            "the start had an offer" if reading == "start-abort" else "the start had no offer":
                offered is (reading == "start-abort")}


def witness(E, a, mark):
    """What G7PROG.EXE left: it writes in 386 enhanced mode alone. start-quit has none."""
    if a.reading == "start-quit":
        return {}
    if a.reading in (*REFUSALS, "start-standard", "start-real", "start-abort", "start-abort-off"):
        return {"Program Manager never ran in 386 enhanced mode": not mark}
    if a.reading == "start-missing":            # Windows may start without the file or not
        return {}
    return E.witness_checks(a, mark)


# -- the guest -------------------------------------------------------------------------------

def linear_bytes(g, linear, size):
    """size bytes at a linear address of the VMM, by the PC's own page tables. The guest is stopped."""
    path, data = Path(g.dir, "linear.mem"), b""
    while size:
        piece = min(size, 4096 - (linear & 4095))
        where = P.physical(g, linear)
        if where is None:
            return None
        g.q.cmd("pmemsave", val=where, size=piece, filename=str(path))
        data += path.read_bytes()
        path.unlink()
        linear, size = linear + piece, size - piece
    return data


def read_tables(g, blocks, log):
    offers = [block for block in blocks.values() if block["generation"]]
    places = [re.findall(r"^%s ([0-9A-F]{8})\r?$" % name, log, re.M) for name in ("RDTAB AT", "RDSET AT")]
    if len(offers) != 1 or any(len(place) != 1 for place in places):
        return None, None, None
    size, path = offers[0]["tables_bytes"], Path(g.dir, "tables.mem")
    g.q.cmd("stop")
    try:
        g.q.cmd("pmemsave", val=offers[0]["tables"], size=size, filename=str(path))
        dos = path.read_bytes()
        path.unlink()
        return dos, linear_bytes(g, int(places[0][0], 16), size), linear_bytes(g, int(places[1][0], 16), 13 * ENTRY.size)
    finally:
        g.q.cmd("cont")


def settle(E, g, mark, timeout=90):
    """Waits until Windows is there or DOS is back. A text screen that stands for ten seconds and is
    no prompt asks for a key and gets Enter, five times at most. Says which it was."""
    E.wait_windows(g, mark)
    before, since, seen, deadline = None, time.monotonic(), g.ob.setdefault("what stood on the screen", []), time.monotonic() + timeout
    while time.monotonic() < deadline and g.proc.poll() is None:
        if E.windowed(g, "start-look"):
            return "Windows"
        rows = [row.rstrip() for row in g.text() if row.strip()]
        if rows != before:
            before, since = rows, time.monotonic()
        elif E.prompt_then_words(rows) or g.prompt_back(rows) and time.monotonic() - since >= 5:
            return "DOS"
        elif rows and time.monotonic() - since >= 10:
            if len(seen) == 5:
                break
            seen.append(rows[-8:])
            g.press(None, "ret")
            before, since = None, time.monotonic()
        time.sleep(1)
    return None


def leave(E, g, pattern):
    """Windows ended from the PS/2 keyboard, and DOS's prompt or words after it."""
    begun = len(g.log())
    g.press(None, "alt", "f4")
    time.sleep(3)
    E.screen(g, "start-exit-%d" % begun)
    g.press(None, "ret")
    deadline = time.monotonic() + 90
    while time.monotonic() < deadline and g.proc.poll() is None:
        if pattern is None or re.search(pattern, g.log()[begun:]):
            rows = g.text()
            if g.prompt_back(rows) or E.prompt_then_words(rows):
                return True
        time.sleep(0.5)
    return False


def windows_program(E, g, number):
    """WINCALL.EXE reads and writes the stick inside Windows, in any mode, and tells the mode."""
    P.run(g, r"C:\RDCU\WINCALL.EXE %d 0" % number)
    g.ck["a Windows program read and wrote the stick, start %d" % number] = g.wait_log("LEG AFTER %d" % number, 1, 90)
    time.sleep(3)
    return mode_of(g.log(), number)


def in_dos(E, g, usb, where, name=None):
    """The stick in DOS, by the USB keyboard's command; name: a file written to it as well."""
    ok = g.cmd(usb, "TYPE D:\\STICK.TXT", [E.STICK_TEXT], "USB keyboard and stick " + where, usb=True)
    if ok and name:
        g.cmd(None, "COPY /B C:\\RDCU\\LOCAL.BIN D:\\" + name, E.COPIED, "DOS writes the stick " + where, timeout=90)
        g.dos_files.append(name)
    return ok


def begin(g, command):
    """Types a command on a clean screen; the length of the log before it."""
    g.type(None, "CLS\n")
    time.sleep(1)
    mark = len(g.log())
    g.type(None, command + "\n")
    return mark


def read(E, g, match, usb, ports):
    a, reading = g.a, g.a.reading
    g.dos_files = []
    driver = reading not in NO_DOS_DRIVER
    booted = g.boot(timeout=180)
    if not driver:
        g.ck.pop("the driver's banner", None)
    if not booted:
        return
    if reading in BOOTS:
        read_boot(E, g, match, usb)
        return
    serves = driver and " /WIN" not in a.switches
    if reading in BIOS_STICK:
        g.ck["the stick is BIOS disk 81h, served by the driver"] = bool(re.search(E.BIOS_DISK, g.log()))
    elif driver:
        letters = R.plug_stick(g, "st1", "sd1", ports[1], wait=40 if serves else 10)
        letter = "E" if reading == "start-second" else "D"
        g.ck["the stick has the letter it is to have before Windows"] = letters == ([letter] if serves else [])
        if not g.ck["the stick has the letter it is to have before Windows"]:
            return
    if reading == "start-second":
        g.cmd(usb, "TYPE E:\\STICK.TXT", [E.STICK_TEXT], "USB keyboard and stick before Windows", usb=True)
    elif serves:
        in_dos(E, g, usb, "before Windows")
    functions = g.ob["USB controllers before Windows"] = E.pci_functions(g)
    before = E.capture(g, "before Windows", match) if driver else {}
    if reading in HOLDS:
        g.type(None, "C:\\RDCU\\HOLD.COM\n")
        time.sleep(1)
    if reading in REFUSALS:
        refused(E, g, match, usb, before)
        return
    command = {"start-standard": "C:\\WINDOWS\\WIN /S", "start-real": "C:\\WINDOWS\\WIN /R",
               "start-second": "D:\\WINDOWS\\WIN /3"}.get(reading, "C:\\WINDOWS\\WIN /3")
    mark = begin(g, command)
    if reading == "start-quit":
        g.ck["returned to DOS"] = bool(E.wait_prompt(g, R.HO_TAKE, mark, timeout=180))
        g.ck.update(quit_verdict(g.log()[mark:]))
        g.ck["DOS controller restarted"] = g.wait_log(E.RESTART, 1, 40)
        time.sleep(8)
        in_dos(E, g, usb, "after Windows", "AFTER.BIN")
        g.ending()
        return
    outcome = g.ob["the start led to"] = settle(E, g, mark)
    during = E.capture(g, "inside Windows", match) if driver else {}
    enhanced = reading not in ("start-standard", "start-real")
    if reading in ("start-abort", "start-abort-off"):
        g.ck["Windows gave up, and DOS is back"] = outcome == "DOS"
        g.ck.update(abort_verdict(E, reading, g.log()[mark:]))
        g.ob["USB was running in Windows when it gave up"] = "USB running in Windows" in g.log()[mark:]
        if reading == "start-abort-off":
            g.ck["no USB inside Windows"] = "USB running in Windows" not in g.log()[mark:]
    elif reading == "start-missing":
        g.ck["Windows started without the file, or DOS is back"] = outcome is not None
        g.ck["no USB inside Windows"] = "USB running in Windows" not in g.log()[mark:]
        g.ck["the offer was made and left unanswered"] = outcome == "DOS" or E.left_unanswered(during)
    else:
        g.ck["Windows started"] = outcome == "Windows"
    if outcome is None:
        E.screen(g, "start-stuck")
        return
    if outcome == "Windows":
        inside(E, g, reading, mark, during, functions)
        g.ck["returned to DOS"] = leave(E, g, ENDED if driver and enhanced else None)
        if not g.ck["returned to DOS"]:
            return
    log = g.log()[mark:]
    if reading == "start-missing":
        rows = " ".join(" ".join(g.text()).split())
        g.ck["DOS says that the driver never started"] = "Windows ended before its USB driver started" in rows
    if not enhanced:
        g.ck["DOS kept its controllers all the time"] = undisturbed(E, log)
        g.ob["Windows' broadcasts"] = re.findall(r"^RDCUWIN: .*?\r?$", log, re.M)
        if reading == "start-standard" and a.version != 30:     # what 3.0 sends is told and not judged
            g.ck["the broadcast of standard mode went by"] = "RDCUWIN: 1605h return chained" in log
        g.ck["Windows ran in the mode asked for"] = mode_of(log, 1) == ("STANDARD" if reading == "start-standard" else "REAL")
    elif reading == "start-preflight-win":
        g.ob["screen after Windows"] = g.text()
        time.sleep(15)
        whole = g.log()
        g.ck["USB stays off after Windows: no controller started, no stick mounted"] = not re.search(
            "%s|%s|%s" % (E.STOP, E.RESTART, E.LETTER), whole)
        E.observe_usb_keyboard(g, usb, "after Windows")
    elif driver:
        g.ck["DOS controller restarted"] = g.wait_log(E.RESTART, 1, 40)
        g.ck["DOS stopped its controllers once"] = len(re.findall(E.STOP, log)) == 1
    if driver:
        g.ck["the controllers' identities and windows are as they were"] = E.pci_functions(g) == functions
    if serves:
        time.sleep(8)
        if reading == "start-second":
            g.cmd(usb, "TYPE E:\\STICK.TXT", [E.STICK_TEXT], "USB keyboard and stick after Windows", usb=True)
        else:
            in_dos(E, g, usb, "after Windows", "AFTER.BIN")
    if reading == "start-again" and all(g.ck.values()):
        again(E, g, match, usb)
    g.ending()


def inside(E, g, reading, mark, during, functions):
    """What is looked at with Windows' desktop there."""
    offers = [block for block in during.values() if block["generation"]]
    log = g.log()[mark:]
    if reading in ("start-foreign", "start-preflight", "start-preflight-win"):
        g.ck["the driver declined the offer"] = E.declined(during)
        g.ck["no USB inside Windows"] = "USB running in Windows" not in log
        if reading != "start-foreign":
            g.ck["the preparation was made to its last step, and failed there"] = (
                re.findall(E.HOLD_LINE % r"(\d+)", log, re.M) == ["10"])
            g.ck["the controllers' windows are as DOS left them"] = E.pci_functions(g) == functions
    elif reading == "start-alone":
        time.sleep(5)
        log = g.log()[mark:]
        g.ck["the driver was loaded: it tells of the VMs' lives"] = any(name == "VM" for name, _ in P.events(log))
        g.ck["the driver started nothing"] = not re.search("^USB |^RDTAB |^RDMAP ", log, re.M)
        g.ck["the controllers' windows are as they were"] = E.pci_functions(g) == functions
    elif reading == "start-missing":
        pass
    elif reading in ("start-standard", "start-real"):
        windows_program(E, g, 1)
    else:                                       # USB is served in Windows
        g.ck["USB running in Windows"] = g.wait_log("USB controller started", 1, 60)
        g.ck["one offer is running"] = len(offers) == 1 and E.running_offer(offers[0], g.a.version)
        if reading != "start-second":           # there the stick is E:, which the program does not know
            windows_program(E, g, 1)
        if reading in (*TWO_CONTROLLERS, "start-tables") and offers:
            key = lambda row: row["bdf"]
            g.ck["the offer says of each controller what is to become of it"] = (
                len(functions) == 1 + (reading in TWO_CONTROLLERS) and bool(offers[0].get("tables match the offer")) and
                sorted(offers[0]["pci"], key=key) == sorted(expected_dispositions(functions, reading), key=key))
        if reading in TWO_CONTROLLERS:
            g.ck["one controller was started in Windows"] = g.log()[mark:].count("USB controller started") == 1
        if reading == "start-tables":
            g.ck.update(tables_verdict(*read_tables(g, during, log), g.a.hc in ("xhci", "nec")))
        if reading == "start-again":
            g.first_generation = offers[0]["generation"] if offers else None
            g.ck["the driver's route is Windows' while it runs"] = route(g, during) == [2]
            g.ck["the first start was in 386 enhanced mode"] = mode_of(g.log(), 1) == "ENHANCED"


def route(g, blocks):
    """The word by which the resident part chooses its way at each request: 0 to DOS's core, 1 closed, 2 or
    more to Windows. It stands right before the startup structure (src/dos/rdcuwin.inc, ho_route)."""
    return [int(re.search(r":\s*0x([0-9a-f]+)", g.hmp("xp/1hx 0x%x" % (at - g.delta - 2)))[1], 16) for at in blocks]


def again(E, g, match, usb):
    """WIN alone, after a session in 386 enhanced mode."""
    stops, starts = (len(re.findall(pattern, g.log())) for pattern in (E.STOP, E.RESTART))
    g.ck["the driver's route is DOS's before the second start"] = route(g, E.capture(g, "before the second start", match)) == [0]
    mark = begin(g, "C:\\WINDOWS\\WIN")
    g.ck["the second start led to Windows"] = settle(E, g, mark) == "Windows"
    # The resident part's own word as each broadcast came, before it did anything for it.
    g.ck["the driver's route was DOS's as each start's broadcast came"] = re.findall(
        r"^RDCUWIN: route at 1605h ([0-9A-F]{4})\r?$", g.log(), re.M) == ["0000"] * 2
    if not g.ck["the second start led to Windows"]:
        E.screen(g, "start-stuck")
        return
    mode = g.ob["mode of WIN without a switch"] = windows_program(E, g, 2)
    offers = [block for block in E.capture(g, "inside the second start", match).values() if block["generation"]]
    enhanced = mode == "ENHANCED"
    if enhanced:
        g.ck["the second start has an offer of its own, running"] = (
            len(offers) == 1 and E.running_offer(offers[0], g.a.version) and
            offers[0]["generation"] != g.first_generation and "USB running in Windows" in g.log()[mark:])
    g.ck["returned to DOS from the second start"] = leave(E, g, ENDED if enhanced else None)
    if not g.ck["returned to DOS from the second start"]:
        return
    if enhanced:
        g.ck["DOS controller restarted after the second start"] = g.wait_log(E.RESTART, starts + 1, 40)
        g.ck["DOS stopped its controllers once more"] = len(re.findall(E.STOP, g.log())) == stops + 1
    else:
        g.ck["DOS kept its controllers through the second start"] = (
            mode in ("STANDARD", "REAL") and not offers and undisturbed(E, g.log()[mark:]))
    time.sleep(8)
    in_dos(E, g, usb, "after the second start", "AGAIN.BIN")


def refused(E, g, match, usb, before):
    """Windows is not started, DOS says why, and goes on with its disks."""
    reading = g.a.reading
    command = {"start-loader": "D:\\WINDOWS\\WIN /3"}.get(reading, "C:\\WINDOWS\\WIN /3")
    words = REFUSALS[reading]
    mark = begin(g, command)
    g.ck["DOS is back without Windows"] = E.wait_prompt(g, re.escape(REFUSED_LOG[reading]), mark, timeout=60)
    g.ob["screen after the refusal"] = g.text()
    g.ck["DOS says why Windows is not started"] = "RDCUDOS: " + words in " ".join(" ".join(g.text()).split())
    log = g.log()[mark:]
    g.ck["the broadcast was refused"] = "1605h return refused CX=0001" in log
    g.ck["DOS kept its controllers all the time"] = undisturbed(E, log)
    after = E.capture(g, "after the refusal", match)
    g.ck["nothing was offered"] = bool(before) and all(E.never_offered(after.get(at)) for at in before)
    if reading != "start-boot":
        in_dos(E, g, usb, "after the refusal", "AFTER.BIN")
        g.ending()


def read_boot(E, g, match, usb):
    """DOS from a USB disk. The disk is C:, and its files are the witness that it is still there."""
    reading = g.a.reading
    log = g.log()
    functions = E.pci_functions(g)

    def disk(where, name):
        g.cmd(usb if reading == "start-boot" else None, "COPY /B C:\\RDCU\\LOCAL.BIN C:\\RDCU\\" + name,
              E.COPIED, "the disk DOS was started from, " + where, timeout=120, usb=reading == "start-boot" or None)
        g.dos_files.append("RDCU/" + name)

    if reading == "start-boot":
        g.ck["DOS was started from BIOS disk 80h, served by the driver"] = bool(re.search(r"BIOS disk 80h is slot \d+", log))
    disk("before Windows", "BEFORE.BIN")
    if reading == "start-boot":
        refused(E, g, match, usb, E.capture(g, "before Windows", match))
        disk("after the refusal", "AFTER.BIN")
        g.ending()
        return
    mark = begin(g, "C:\\WINDOWS\\WIN /3")
    outcome = g.ob["the start led to"] = settle(E, g, mark)
    g.ck["Windows started"] = outcome == "Windows"
    if outcome != "Windows":
        E.screen(g, "start-stuck")
        return
    if reading == "start-boot-win":
        offers = [block for block in E.capture(g, "inside Windows", match).values() if block["generation"]]
        g.ob["offered controllers"] = [block.get("pci") for block in offers]
        # Its controller may be told as left off or as excluded, never as Windows' to start.
        g.ck["the controller of the disk DOS was started from is not Windows' to start"] = all(
            row["disposition"] in (EXCLUDED, LEFT_OFF) for block in offers for row in block.get("pci", ())) and (
            bool(offers) or "1605h return" in g.log()[mark:])
        g.ck["the driver started no controller"] = "USB controller started" not in g.log()[mark:]
    g.ck["returned to DOS"] = leave(E, g, ENDED if reading == "start-boot-win" else None)
    if g.ck["returned to DOS"]:
        g.ck["the controllers' identities and windows are as they were"] = E.pci_functions(g) == functions
        disk("after Windows", "AFTER.BIN")
    g.ending()


def compare(E, g):
    """After QEMU has ended: the files, and the writes to the controllers."""
    reading, stick, source = g.a.reading, str(Path(g.dir, "stick1.img")), E.disk_data(1)
    names = getattr(g, "dos_files", [])
    for name in names:
        got = H.get_file(g.disk, "/" + name) if reading in BOOTS else H.get_vol(stick, name)
        g.ck["%s written in DOS: every byte the same" % name] = got == E.disk_data(2)
    if reading not in (*BOOTS, "start-alone"):
        g.ck["the source on the stick is unchanged"] = H.get_vol(stick, "SRC.BIN") == source
    for number in (1, 2):
        if "a Windows program read and wrote the stick, start %d" % number in g.ck:
            g.ck["read %d in Windows: every byte the stick's" % number] = (
                H.get_file(g.disk, "/RDCU/READ%d.BIN" % number) == P.read_file(source, False))
            g.ck["written %d in Windows: every byte the same" % number] = (
                H.get_vol(stick, "WROTE%d.BIN" % number) == source[:P.READ_BYTES])
    if reading in TRACED:
        try:
            with Path(g.dir, "kbc.trace").open(encoding="ascii", errors="replace") as trace:
                # An excluded controller is left alone by DOS's own stop as well.
                counts = register_writes(E, trace, ENTERED if reading in TWO_CONTROLLERS else BEGUN)
        except FileNotFoundError:
            counts = None
        g.ob["controller register writes in Windows, and outside it"] = counts
        g.ck.update(writes_verdict(reading, counts))


def writes_verdict(reading, counts):
    live = "the trace has the span from the offer to the end of Windows, and the controllers' writes"
    if reading in TWO_CONTROLLERS:
        quiet = "nothing wrote to the excluded controller in Windows"
        if counts is None:
            return {live: False, quiet: False}
        inside, outside = counts                # the BIOS wrote to it at the PC's start
        return {live: inside["uhci"] > 0 and outside["ohci"] > 0, quiet: inside["ohci"] == 0}
    quiet = "no controller was written to in Windows"
    if counts is None:
        return {live: False, quiet: False}
    inside, outside = counts
    return {live: outside["uhci"] > 0, quiet: not any(inside.values())}


# -- the self-check --------------------------------------------------------------------------

def selfcheck(E):
    verdicts_selfcheck(E)
    files_selfcheck(E)
    steps_selfcheck(E)


def tables(changed=None, count=13, speed=SPEED, level=3, ownership=8):
    raw = bytearray(2288 + 12 * 5)
    struct.pack_into("<4s", raw, 0, b"RDHT")
    SETTINGS_HEAD.pack_into(raw, SETTINGS_AT, 0, 0, ownership, speed, level, 0, 7, count)
    values = {**{n: 0 for n in range(13)}, **{n: value for n, (_, value) in SETTINGS.items()}, 2: 3, **(changed or {})}
    for n in range(13):
        ENTRY.pack_into(raw, SETTINGS_AT + SETTINGS_HEAD.size + ENTRY.size * n, n, values[n], 0)
    rows = [(n, values[n], 1) for n in range(13)]
    return bytes(raw), b"".join(ENTRY.pack(*row) for row in rows), b"".join(ENTRY.pack(*row) for row in held_rows(rows))


def verdicts_selfcheck(E):
    only = P.only
    good, cores, held = tables()
    copied, offered, given = tables_verdict(good, good, cores, True)
    for core, other, xhci in ((cores, held, True), (held, cores, False)):
        only(tables_verdict(good, good, core, xhci))
        only(tables_verdict(good, good, other, xhci), given)            # the other kind's table
        only(tables_verdict(good, good[:-1] + b"\1", core, xhci), copied)
        only(tables_verdict(good, None, core, xhci), copied)
        for changed in ({0: 5000}, {4: 1}, {2: 2}, {12: 1}):    # a default in place of the file's value, and /D lost
            dos, *wrong = tables(changed)
            only(tables_verdict(dos, dos, wrong[not xhci], xhci), offered)
            only(tables_verdict(good, good, wrong[not xhci], xhci), given)
        for changed in (dict(speed=100), dict(level=2), dict(ownership=0)):
            dos = tables(**changed)[0]
            only(tables_verdict(dos, dos, core, xhci), offered)
        only(tables_verdict(good, good, None, xhci), given)
    only(tables_verdict(None, None, None, True), copied, offered, given)

    def say(text):
        return ["memory_region_ops_write cpu 0 mr 0x1 addr 0xe9 value 0x%x size 1 name 'isa-debugcon'" % byte
                for byte in text.encode("ascii") + b"\r\n"]
    uhci, ohci = "usb_uhci_mmio_writew addr 0x0, val 0x1", "2024-01-01T00:00:00.000000Z usb_ohci_mem_write x 0x4 0x0"
    start, end = say(BEGUN + " CX=0000"), say(ENDED + " generation=1")
    trace = [uhci, ohci, *start, uhci, uhci, *end, uhci]
    assert register_writes(E, trace) == (dict(uhci=2, ohci=0), dict(uhci=2, ohci=1))
    assert register_writes(E, [uhci, *start, uhci]) is None and register_writes(E, trace + start + end) is None
    assert register_writes(E, [uhci]) is None
    # Written to by DOS's own stop, before the offer returns.
    entry = say(ENTERED + " CX=0000")
    assert register_writes(E, [ohci, *entry, ohci, uhci, *trace[2:]], ENTERED) == (dict(uhci=3, ohci=1), dict(uhci=1, ohci=1))
    stopped, restarted = "dos: apm: the controllers stopped in 9 ms\n", "dos: apm: the controllers started afresh: 1 in 9 ms\n"
    aborted = ENTERED + " CX=0000\n" + stopped + BEGUN + " CX=0000\nRDCUWIN: 1605h return stopped CX=0000\n" + ENDED + "\n" + restarted
    both, offered = abort_verdict(E, "start-abort", aborted)
    only(abort_verdict(E, "start-abort", aborted))
    only(abort_verdict(E, "start-abort", aborted.replace(BEGUN + " CX=0000\n", "")), offered)
    only(abort_verdict(E, "start-abort-off", aborted.replace(BEGUN + " CX=0000\n", "")))
    only(abort_verdict(E, "start-abort-off", aborted), *list(abort_verdict(E, "start-abort-off", ""))[1:])
    for wrong in (aborted.replace(ENDED + "\n", ""), aborted.replace(restarted, ""), aborted.replace(ENTERED, "x")):
        only(abort_verdict(E, "start-abort", wrong), both)
    live, quiet = writes_verdict("start-excluded", (dict(uhci=2, ohci=0), dict(uhci=1, ohci=1)))
    only(writes_verdict("start-excluded", (dict(uhci=2, ohci=0), dict(uhci=1, ohci=1))))
    only(writes_verdict("start-excluded", (dict(uhci=2, ohci=1), dict(uhci=1, ohci=1))), quiet)
    only(writes_verdict("start-skipped", (dict(uhci=0, ohci=0), dict(uhci=1, ohci=1))), live)
    only(writes_verdict("start-skipped", (dict(uhci=2, ohci=0), dict(uhci=1, ohci=0))), live)
    only(writes_verdict("start-excluded", None), live, quiet)
    live, quiet = writes_verdict("start-preflight", (dict(uhci=0, ohci=0), dict(uhci=1, ohci=0)))
    only(writes_verdict("start-preflight", (dict(uhci=0, ohci=0), dict(uhci=1, ohci=0))))
    only(writes_verdict("start-preflight-win", (dict(uhci=1, ohci=0), dict(uhci=1, ohci=0))), quiet)
    only(writes_verdict("start-preflight", (dict(uhci=0, ohci=0), dict(uhci=0, ohci=0))), live)

    assert mode_of("LEG MODE 1 STANDARD\r\nLEG MODE 2 REAL\r\n", 2) == "REAL"
    assert mode_of("", 1) is None and mode_of("LEG MODE 1 REAL\r\n" * 2, 1) is None
    kept = "RDCUWIN: 1605h entry CX=0000\r\nRDCUWIN: 1605h return chained CX=0000\r\n"
    assert undisturbed(E, kept)
    for line in ("shell: Windows starts in 386 enhanced mode: the USB controllers handed over", BEGUN, "USB running in Windows",
                 "dos: apm: the controllers stopped in 12 ms", "dos: apm: the controllers started afresh: 1 in 12 ms"):
        assert not undisturbed(E, kept + line)
    quits = "USB running in Windows\nUSB controller started\nLEG QUIT\r\nUSB stopped\n" + ENDED + " generation=1\r\n"
    assert all(quit_verdict(quits).values())
    for wrong in (quits.replace("USB controller started\n", "").replace("USB stopped", "USB controller started\nUSB stopped"), quits.replace("LEG QUIT\r\n", ""), quits.replace("USB stopped\n", ""), quits.replace("USB running", "x")):
        assert not any(quit_verdict(wrong).values())
    rows = [dict(bdf=0x20, kind=0), dict(bdf=OTHER_DEVICE << 3, kind=1)]
    assert [row["disposition"] for row in expected_dispositions(rows, "start-excluded")] == [RELEASED, EXCLUDED]
    assert [row["disposition"] for row in expected_dispositions(rows, "start-tables")] == [RELEASED, RELEASED]


def files_selfcheck(E):
    config = "DEVICE=C:\\DOS\\HIMEM.SYS\r\nDEVICE=C:\\RDCU\\RDCUDOS.SYS /D\r\n"
    ini, system = "[windows]\r\nrun=\r\n", b"[386Enh]\r\ndevice=*vkd\r\n"
    stamp = bytes(range(32))
    vxd = b"head" + stamp + b"tail"
    for reading in READINGS:
        files, changed = guest_files(E, SimpleNamespace(reading=reading), ini, config, "RDCUENH.386", vxd, stamp, system)
        assert ("RDCUDOS" in changed) is (reading not in NO_DOS_DRIVER)
        assert ("D:\\RDCU\\RDCUDOS.SYS" in changed) is (reading == "start-companion")
        both = [files.get(folder + "RDCUENH.386", b"") for folder in ("/RDCU/", "/WINDOWS/SYSTEM/")]
        assert both == ([None] * 2 if reading == "start-missing" else [foreign(vxd, stamp)] * 2 if reading == "start-foreign" else [b""] * 2)
        assert (b"RDCUENH" in files.get(E.SYSTEM_INI, b"")) is (reading == "start-alone")
        assert needs(reading, 30) is None and (needs(reading, 31) is None) is (reading != "start-real")
        ctl = devices(SimpleNamespace(reading=reading), ["piix3-usb-uhci,id=hc0"])
        assert len(ctl) == (3 if reading in TWO_CONTROLLERS else 1)
    assert foreign(vxd, stamp) != vxd and stamp not in foreign(vxd, stamp) and len(foreign(vxd, stamp)) == len(vxd)
    assert "/NOHC:00:%02X.0" % OTHER_DEVICE in READINGS["start-skipped"]


def steps_selfcheck(E):
    """Each reading run to its end on a guest that answers as it should."""
    give, take = "shell: Windows starts in 386 enhanced mode: the USB controllers handed over\r\n", (
        ENDED + " generation=00000001\r\nshell: Windows ended: the USB controllers started afresh\r\n")
    stop, restart = "dos: apm: the controllers stopped in 9 ms\r\n", "dos: apm: the controllers started afresh: 1 in 9 ms\r\n"
    live = "USB running in Windows\nUSB controller started\n"
    sent = ENTERED + " CX=0000\r\nRDCUWIN: route at 1605h 0000\r\n" + stop + give + BEGUN + " CX=0000\r\nRDCUWIN: 1605h return stopped CX=0000\r\n"
    session = lambda number, inside: (sent + inside + "LEG MODE %d ENHANCED\r\nLEG AFTER %d\r\n" % (number, number),
                                      "USB stopped\n" + take + restart)
    row = dict(bdf=0x20)
    other = dict(bdf=OTHER_DEVICE << 3)
    offer = lambda **given: {0: {**dict(generation=1, echoed=1, state=1, target=2, phase=3, reason=0, entry=0x12340000, rows=[2],
                                        **{"tables match the offer": True}, pci=[dict(row, disposition=RELEASED)]), **given}}
    declined = offer(phase=1)
    revoked = {0: dict(generation=0, state=0, phase=0, echoed=0, entry=0)}
    for reading in READINGS:
        inside, after = session(1, live)
        blocks, outcome = offer(), "Windows"
        if reading in ("start-standard", "start-real"):
            inside, after, blocks = "RDCUWIN: 1605h return chained\r\nLEG MODE 1 %s\r\nLEG AFTER 1\r\n" % ("STANDARD" if reading == "start-standard" else "REAL"), "", {}
        elif reading in ("start-foreign", "start-preflight", "start-preflight-win"):
            inside, blocks = give + ("RDCU TEST HOLD 10\n" if "preflight" in reading else ""), declined
            after = take + restart
            inside = stop + inside
            if reading == "start-preflight-win":
                inside, after = "RDCU TEST HOLD 10\n", ENDED + "\r\n"
        elif reading == "start-missing":
            inside, after, blocks = stop + give, take + restart, offer(phase=0)
        elif reading == "start-alone":
            inside, after = P.say("VM", 7, 1, 0), ""
        elif reading.startswith("start-abort"):
            inside, after, outcome = sent.replace(BEGUN, "x") if reading.endswith("off") else sent, "", "DOS"
            inside += (live if reading == "start-abort" else "") + take + restart
        elif reading == "start-quit":
            inside = stop + give + live + "LEG QUIT\r\n" + after
        elif reading in REFUSALS:
            inside, after, blocks = REFUSED_LOG[reading] + "\r\nRDCUWIN: 1605h return refused CX=0001\r\n", "", revoked
        elif reading in ("start-boot-win", "start-boot-plain"):
            inside, after = "RDCUWIN: 1605h return stopped\r\n", ENDED + "\r\n"
            blocks = offer(pci=[dict(row, disposition=LEFT_OFF)])
        elif reading in TWO_CONTROLLERS:
            blocks = offer(pci=[dict(row, disposition=RELEASED), dict(other, disposition=EXCLUDED)])
        again = session(2, live)
        logs = ["BIOS disk 81h is slot 0\r\nBIOS disk 80h is slot 0\r\n", inside, after, *again]
        shown = [1]
        guest = Mock(dir="run", ck={}, ob={}, a=SimpleNamespace(reading=reading, version=31, windows="w31", switches=READINGS[reading], hc="uhci"))

        def typed(device, text):
            if "\\WIN" in text and "WINCALL" not in text:
                shown[0] += 1

        def pressed(device, *keys):
            if keys == ("ret",):
                shown[0] += 1
        guest.type.side_effect, guest.press.side_effect = typed, pressed
        guest.log.side_effect = lambda: "".join(logs[:shown[0]])
        guest.wait_log.side_effect = lambda pattern, count, timeout: len(re.findall(pattern, guest.log())) >= count
        guest.text.return_value = ["RDCUDOS: %s" % REFUSALS.get(reading, "Windows ended before its USB driver started"), "C:\\>"]
        guest.cmd.return_value, guest.proc.poll.return_value = True, None
        functions = [row, other] if reading in TWO_CONTROLLERS else [row]
        generations = iter(range(1, 9))
        guest.hmp.side_effect = lambda line: "0: 0x%04x\r\n" % (0 if shown[0] in (1, 3) else 2)
        guest.delta = 0

        def guest_blocks(*_):
            now = next(generations)
            return {at: {**block, "generation": block["generation"] and now, "echoed": block["echoed"] and now} for at, block in blocks.items()}
        with patch.object(time, "sleep"), patch.object(R, "plug_stick", return_value=(
                [] if reading == "start-preflight-win" else ["E" if reading == "start-second" else "D"])), \
             patch.object(P, "run"), patch.dict(globals(), settle=Mock(return_value=outcome),
                                                read_tables=Mock(return_value=(tables()[0], tables()[0], tables()[2]))), \
             patch.multiple(E, screen=Mock(), capture=Mock(side_effect=guest_blocks), pci_functions=Mock(return_value=functions),
                            wait_prompt=Mock(side_effect=lambda g, pattern, mark, timeout=90: bool(re.search(pattern, g.log()[mark:]))),
                            observe_usb_keyboard=Mock()):
            read(E, guest, None, "vga1", ["1", "2"])
        assert all(guest.ck.values()), (reading, [name for name, passed in guest.ck.items() if not passed])
        commands = [entry.args[1] for entry in guest.type.call_args_list]
        assert ("C:\\RDCU\\HOLD.COM\n" in commands) is (reading in HOLDS), reading
        assert len(guest.dos_files) == (2 if reading in ("start-again", *BOOTS) else
                                        0 if reading in ("start-alone", "start-preflight-win", "start-second") else 1), reading
        assert commands.count("C:\\WINDOWS\\WIN\n") == (reading == "start-again")

    prompt, asks = ["C:\\>"], ["Cannot find a device file", "Press a key to continue"]
    for screens, wanted, presses in (([None], "Windows", 0), ([prompt], "DOS", 0), ([asks, None], "Windows", 1),
                                     ([asks, asks, prompt], "DOS", 2), ([asks] * 9, None, 5),
                                     ([["C:\\>", "RDCUDOS: Windows ended before its USB driver"]], "DOS", 0)):
        clock, at = [0], [0]
        guest = Mock(ob={}, **{"proc.poll.return_value": None})
        guest.text.side_effect = lambda: screens[at[0]]
        guest.prompt_back.side_effect = lambda rows: rows[-1].endswith(">")
        guest.press.side_effect = lambda *_: at.__setitem__(0, at[0] + 1)
        with patch.object(time, "sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)), \
             patch.object(time, "monotonic", side_effect=lambda: clock[0]), \
             patch.multiple(E, wait_windows=Mock(), windowed=Mock(side_effect=lambda g, name: screens[at[0]] is None)):
            assert settle(E, guest, 0) == wanted, screens
        assert guest.press.call_count == presses
