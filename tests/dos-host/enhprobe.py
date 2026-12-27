"""The forwarding readings of enhancedrun.py that need programs in DOS boxes of their own
(vmtest.asm, wincall.c) and, but for pair and pair-off, the images built with --test-hold.

probe-app, probe-dpmi, probe-excl  a Windows program in a DOS call, a DPMI client in a 0300h
    call and an Exclusive DOS program are ended while their read is held in the VxD: the first
    two by Ctrl+Alt+Del, the third by Abort at DOS's question, the stick pulled in the hold
probe-life   three DOS boxes, the second closed while it runs: the VM messages by handle
probe-owner  a DOS box owns Windows' critical section while the pump has to go on
probe-frame  a held read whose return frame wraps in its segment, with Windows short of memory
pair         two DOS boxes take turns through the driver's Strategy and Interrupt, INT 13h and
             INT 2Fh, each looking at its answers after the other has asked
pair-off, pair-decline, pair-never  the same with /NOVXD, with an image that declines the offer
             and with one that leaves it unanswered: no V86 entry is published
pair-held    one box's Strategy, INT 13h and INT 2Fh are held in the VxD, one after the other, while
             the second box repeats the same three with requests of its own without a pause; the first
             gives its time away before each until the second has asked again
pair-busy    one box's read is given up by its caller and its command is still on the bus, QEMU's stick being slow: a read, a write, an
             INT 13h read and a CD request made meanwhile are refused with nothing moved, and the
             same read is taken once the first one's command is done, by the driver's own word. Both sticks
             are the same afterwards in every sector. What the request given up writes into the place of that
             read as it ends is looked for before each try: from that look until the try is answered it is not,
             nor in those from the look at the CD request's place to its answer put there. Other stray writes are
             looked for in the 64 KB that hold the places of all reads, and nowhere else
pair-nest    with STACKS=0,0 and DOS=HIGH a program reads and writes files on the unit and the BIOS disk
             while its timer interrupt calls both on the stack it finds, in DOS and in a DOS box. In DOS
             each way has to be refused at a tick that broke into the driver's own code, once at least in the
             calls for each of the two letters. A call served at such a tick is told, and its bytes are looked at.
             It is judged only where none was refused: the rig sees that the driver's code ran, and not whether
             its call was just over, as it is for a few instructions. So a driver that is now and then not
             busy when it should be, and moves no wrong byte, can pass. In a box all this is told
             and not judged: VMM need not run the box while the VxD serves it.
             Behind the sector that each call reads 3584 bytes more are looked at, and no other stray write is looked for.
             The files of the last round are compared byte by byte; those of the rounds before, which it
             writes over, by a sum of 32 bits (FNV-1a), so that a wrong copy with the same sum is not found.
             They are read back through DOS and the driver, and not from the image: a write that the driver
             took and answered from memory, but lost on the way to the stick, or made to another place, from where it then
             read, is found in the last round alone
probe-exit   Windows ends while a read that its caller gave up is still on the bus: the driver waits for it,
             asks the disks to write their caches and has their answers. One USB disk is there, so that a disk
             left out would show as none asked. That USB stopped is the driver's word: the controller itself is
             looked at in QEMU's trace by input-enum, not here. A stop that began by itself is found by its place in the
             log before the key, but for the few milliseconds between the look at the log and the key. That the bytes of a write are on
             the stick then is for the disk readings, which look at the image. That its caller was given
             the answer alone is the driver's word of what it wrote as the call ended. The caller's buffer is not
             looked at, neither as the call fails nor later, as the read ends with Windows and no program is
             left to look: pair-busy looks at the buffer of such a call. The VM of the call is by the driver's word too:
             that it has a protected-mode program is read from the control block of the VM it was called by, and that it
             was not made while Windows ran is VMM's word, but the log has no other name of Windows' own VM
pair-busy, pair-nest and probe-exit need events to overlap in time. Where they did not, the reading
fails and says under "to be made again" what was not seen; that is no word against the driver. Where a
fault of the driver would look the same, it fails and says so under "to be looked at" instead.
A mark of a program in the log that other lines broke apart is put together, or fails a check of its own. Three breaks in
one mark can hide it from both (readrun.py's broken()): a wait for it then fails with no more said.

Each function that needs enhancedrun.py's own helpers takes that module as E."""

import functools
import hashlib
import re
import struct
import time
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import hostrun as H
import readrun as R

ENDS = ("probe-app", "probe-dpmi", "probe-excl")
TURNS = ("pair", "pair-off", "pair-decline", "pair-never")
PAIRS = (*TURNS, "pair-held", "pair-busy", "pair-nest")
READINGS = {**dict.fromkeys((*ENDS, "probe-life", "probe-owner", "probe-frame", "probe-exit", *PAIRS), ""),
            "pair-off": " /NOVXD"}
# At 0040:00F0 before Windows (src/vxd/rdcuvexe.h).
PROBE = 6
HOLDS = {**{name: PROBE for name in READINGS if name.startswith("probe-")}, "pair-decline": 4, "pair-never": 5,
         "pair-held": PROBE, "pair-busy": PROBE}
PROGRAMS = {name: {"VMT.COM": "vmtest.asm"} for name in READINGS}
PROGRAMS["probe-app"] = {"VMT.COM": "vmtest.asm", "WINCALL.EXE": None}
PROGRAMS["probe-exit"] = {"WINCALL.EXE": None}
PROGRAMS["pair-nest"] = {"VMT.COM": "vmtest.asm", "BOXT.COM": "boxtest.asm"}
PROGRAMS["probe-frame"] = {"VMT.COM": "vmtest.asm", "PAGEPROG.EXE": None}
VMT = r"C:\RDCU\VMT.COM "
# The batch file of each DOS box. L and S name the first sector of SRC.BIN, on the unit and the disk.
BOXES = {
    "probe-app": (("S 3 0 0 %L%",),),
    "probe-dpmi": (("D 1 F",), ("D 2 0",)),
    "probe-excl": (("F 1 F", None, "F 2 0"), ("F 3 0",)),
    "probe-life": (("S 1 0 0 %L%",), ("S 2 0 0 %L%", None), ("S 3 0 0 %L%",)),
    "probe-owner": (("S 1 0 0 %L%", "O 8", "S 2 0 0 %L%"),),
    "probe-frame": ((None, "S 1 F 3 %L%"),),
    **dict.fromkeys(TURNS, (("P A %L% %S%",), ("P B %L% %S%",))),
    "pair-held": (("H A %L% %S%",), ("H B %L% %S%",)),
    "pair-busy": ((None, "B A %L% %S%"),),
    "pair-nest": (("N A %L% %S%",),),
    "probe-exit": (),
}
READ_BYTES = 16384              # vmtest.asm, wincall.c
VMSTAT_EXCLUSIVE, VMSTAT_PM_APP = 1, 0x40
VNE_NUKED = 2                   # EDX at VM_Not_Executeable: destroyed while active
CREATE_VM, VM_TERMINATE, VM_NOT_EXECUTEABLE, DESTROY_VM = 7, 10, 11, 12
# Bytes a second of a slowed stick. After the 16 KB read before it a request waits some 8 and 15
# seconds, inside the 20 that the storage core gives a command's data (record 0010, section 21.3).
SLOW = {"pair-busy": ("sd2", 2048), "probe-exit": ("sd1", 1100)}
EVENT = re.compile(r"^(?:RDCU PROBE ([A-Z]+)((?: [0-9A-F]{8})+)|LEG (INTO|BACK|AFTER|OWNS|FREES|FULL|BLOCK|PAGED)(?: (\d))?)\r?$", re.M)


def needs(reading, version):
    """Why a reading cannot be made on this Windows, or None."""
    if version == 30 and reading in ("probe-app", "probe-dpmi"):
        return "%s ends a program by Ctrl+Alt+Del, which restarts the PC on Windows 3.0" % reading
    return None


def pif(E, data, reading):
    """_DEFAULT.PIF of the DOS boxes; for probe-excl Exclusive and full screen."""
    data = E.background_pif(data)
    if reading != "probe-excl":
        return data
    data, at = bytearray(data), 0x171
    while not data[at:at + 16].startswith(b"WINDOWS 386 3.0"):
        at, = struct.unpack_from("<H", data, at + 16)
    start, = struct.unpack_from("<H", data, at + 18)
    data[start + 16] |= 12
    return bytes(data)


def guest_files(E, a, ini, default_pif):
    files = {"/WINDOWS/_DEFAULT.PIF": pif(E, default_pif, a.reading), "/RDCU/MARKS.COM": E.e9_program("LEG START")}
    for n, lines in enumerate(BOXES[a.reading], 1):
        lines = [r"C:\RDCU\MARKS.COM", *("PAUSE" if line is None else VMT + line for line in lines)]
        files["/RDCU/LEG%d.BAT" % n] = "\r\n".join(("@ECHO OFF", *lines, "EXIT", "")).encode("ascii")
    run = {"probe-frame": r" C:\RDCU\LEG1.BAT C:\RDCU\PAGEPROG.EXE",
           **{name: "".join(r" C:\RDCU\LEG%d.BAT" % (n + 1) for n in range(len(BOXES[name]))) for name in PAIRS}}.get(a.reading, "")
    files["/WINDOWS/WIN.INI"] = R.ini_set(ini, "windows", "run", r"C:\RDCU\G7PROG.EXE" + run).encode("cp437")
    files.update(("/RDCU/" + name, b"") for name in RESULTS.get(a.reading, ()))         # none that the base brought along
    return files


# -- what the log says ----------------------------------------------------------------

def note_exit(g):
    """Told where Windows did not end on the one Enter key, sent some seconds after Alt+F4."""
    if not g.ck["returned to DOS"] and "to be looked at" not in g.ob:
        g.ob["to be looked at"] = "Windows did not end: a fault, unless its question was not on the screen yet as the Enter key came"


def note_torn(g, log):
    """A check of its own where a mark stays broken in the mended log: it may be one that must not be there."""
    name = "each mark of the programs in the log is whole"
    g.ck[name] = g.ck.get(name, True) and not R.broken(log)
    if not g.ck[name]:
        g.ob["marks broken in the log"] = "no word against the driver: the reading is to be made again"
    if "LEG NO MEMORY" in R.mended(log):
        g.ob["to be made again"] = "DOS had too little memory left for the test program, which asked nothing: no word against the driver"


def events(log):
    """[(name, figures)] of the probe's lines and the programs' marks, in order."""
    found = []
    for name, figures, mark, number in EVENT.findall(log):
        found.append((name, [int(word, 16) for word in figures.split()]) if name
                     else (mark, [int(number)] if number else []))
    return found


def lives(seen):
    """The VMs' lives by VMM's messages, each the places of its messages and EDX; and the messages that
    fit no life: a handle given while its VM still lives, or a VM ended that was not made."""
    found, now, odd = [], {}, []
    for at, (name, figures) in enumerate(seen):
        if name != "VM":
            continue
        message, vm, edx = figures
        if message == CREATE_VM:
            if vm in now:
                odd.append(at)
            now[vm] = {"vm": vm, "made": at, "terminate": None, "ended": None, "edx": None, "gone": None}
            found.append(now[vm])
        elif message in (VM_TERMINATE, VM_NOT_EXECUTEABLE, DESTROY_VM):
            life = now.get(vm)
            field = {VM_TERMINATE: "terminate", VM_NOT_EXECUTEABLE: "ended", DESTROY_VM: "gone"}[message]
            if life is None or life[field] is not None or message == DESTROY_VM and life["ended"] is None:
                odd.append(at)
                continue
            life[field] = at
            if message == VM_NOT_EXECUTEABLE:
                life["edx"] = edx
            if message == DESTROY_VM:
                del now[vm]
    return found, odd


def marked(seen, number):
    """The one call of a number: the places and figures of its lines; None unless it was made once."""
    made = [at for at, (name, figures) in enumerate(seen) if name == "CALL" and figures[0] == number]
    if len(made) != 1:
        return None
    found = {"CALL": (made[0], seen[made[0]][1])}
    into = [at for at, line in enumerate(seen[:made[0]]) if line == ("INTO", [number])]
    if len(into) == 1:                  # from here the program does nothing but the call
        found["INTO"] = (into[0], [number])
    for at, (name, figures) in enumerate(seen):
        if at > made[0] and name in ("HOLD", "GO", "DONE", "DROPPED", "END", "RET", "LOST", "BACK", "AFTER") and figures[0] == number:
            found.setdefault(name, (at, figures))
    return found


def life_of(found, call):
    """The life in which a call was made, None for the System VM's."""
    at, figures = call["CALL"]
    return next((life for life in found if life["vm"] == figures[1] and life["made"] < at
                 and (life["ended"] is None or at < life["ended"])), None)


def completed(call):
    """The call came back to its VM, which saw what was written."""
    return (bool(call) and "END" in call and call["END"][1][2] == 1 and call["END"][1][3] > 0
            and "RET" in call and call["END"][0] < call["RET"][0] and call["RET"][1][2] != 0)


def end_verdict(reading, log):
    """The log of Windows up to its exit. A program that came back from its call before Windows ended
    it ("the program ended inside its call" fails) did not show the end inside a call: that run is
    made again, and is no fault of the driver where nothing else fails."""
    seen = events(log)
    found, odd = lives(seen)
    calls = {n: marked(seen, n) for n in (1, 2, 3)}
    one = calls[1]
    if not one:
        return {"the call to be ended was made once": False}
    own, over = life_of(found, one), one.get("END") or one.get("LOST")
    checks = {"the call to be ended was made once": True, "it was held": "HOLD" in one,
              "the request ended": over is not None and ("DROPPED" in one or "GO" in one and "DONE" in one and
                                                         one["GO"][0] < one["DONE"][0])}
    late = [figures for name, figures in seen if name in ("END", "LOST") and figures[4] or name == "LATE"]
    for number in {figures[0] for name, figures in seen if name == "CALL"}:
        call = marked(seen, number)
        life = life_of(found, call) if call else None
        if life and life["ended"] is not None and "END" in call and call["END"][0] > life["ended"] and call["END"][1][2]:
            late.append(call["END"][1])         # its stack would be read and its registers set
        # RET has the value by which the callback then really returned the call, or left it.
        if life and life["ended"] is not None and "RET" in call and call["RET"][0] > life["ended"] and call["RET"][1][2]:
            late.append(call["RET"][1])
    checks["nothing was written to a VM that had ended"] = not late and not odd
    checks["the callback's last step was seen"] = "END" not in one or "RET" in one
    # Its next instructions after the call write BACK.
    checks["the program ended inside its call"] = "INTO" in one and not {"BACK", "AFTER"} & one.keys()
    status, last = one["CALL"][1][2], calls[2 if reading == "probe-dpmi" else 3]
    same = completed(calls[2]) and "AFTER" in calls[2]
    if reading == "probe-app":
        checks["the call was a Windows program's"] = bool(status & VMSTAT_PM_APP) and own is None and not any(
            name == "VM" and figures[1] == one["CALL"][1][1] for name, figures in seen)
        checks["the same program goes on when it is not ended"] = same and calls[2]["CALL"][1][1] == one["CALL"][1][1]
    elif reading == "probe-dpmi":
        checks["the call was a DPMI client's in a DOS box"] = bool(status & VMSTAT_PM_APP) and own is not None
        checks["the box's VM was destroyed"] = own is not None and own["gone"] is not None
        checks["VMM says that it was ended early"] = own is not None and bool((own["edx"] or 0) & VNE_NUKED)
        checks["the same program goes on when it is not ended"] = same
    else:
        checks["the call was an Exclusive DOS program's"] = bool(status & VMSTAT_EXCLUSIVE) and own is not None
        checks["its VM lives on and has the same program served"] = (
            same and own is not None and life_of(found, calls[2]) is own)
    other = life_of(found, last) if last else None
    checks["another VM is served afterwards"] = (
        completed(last) and "AFTER" in last and other is not None and other is not own
        and over is not None and last["CALL"][0] > over[0]
        and (own is None or own["gone"] is None or last["CALL"][0] > own["gone"]))
    return checks


def end_order(log):
    """When the VM of the call to be ended ended, None where it lives on. Windows decides it: while
    the callback has the critical section VMM may put the end off until the call has returned. Only an
    end with the request still out shows the guard of the late writes at work."""
    seen = events(log)
    call = marked(seen, 1)
    life = life_of(lives(seen)[0], call) if call else None
    if not life or life["ended"] is None:
        return None
    done = min((call[name][0] for name in ("DONE", "DROPPED") if name in call), default=len(seen))
    return "with its request still out" if life["ended"] < done else (
        "after its request, inside the call" if "RET" not in call or life["ended"] < call["RET"][0] else "after its call had returned")


def life_verdict(log):
    seen = events(log)
    found, odd = lives(seen)
    calls = [marked(seen, n) for n in (1, 2, 3)]
    own = [life_of(found, call) if call else None for call in calls]
    whole = all(life and life["gone"] is not None for life in own)
    checks = {
        "the three boxes' calls came from three VMs": whole and len({id(life) for life in own}) == 3
                                                      and all(map(completed, calls)),
        # lives() finds a message under any handle but the one its VM was made with
        "EBX names the box at VM_Not_Executeable and at Destroy_VM": whole and not odd,
        "VM_Not_Executeable comes before Destroy_VM": whole and not odd and all(
            life["ended"] < life["gone"] for life in own),
        "no handle was given again before its Destroy_VM": whole and not odd and own[1]["made"] > own[0]["ended"]
                                                           and own[2]["made"] > own[1]["ended"],
        "EDX is 0 for a box that ended by itself, after VM_Terminate": whole and all(
            life["edx"] == 0 and life["terminate"] is not None and life["terminate"] < life["ended"]
            for life in (own[0], own[2])),
        "EDX has VNE_Nuked for the box that was closed, without VM_Terminate": whole and bool(own[1]["edx"] & VNE_NUKED)
                                                                            and own[1]["terminate"] is None}
    return checks


PUMP_LINES = 5                  # of the eight seconds
PUMP_LEAST = 20                 # passes a second: a look at the controllers is due each 10 ms


def owner_verdict(log):
    seen = events(log)
    calls = marked(seen, 1), marked(seen, 2)
    owns = [at for at, (name, _) in enumerate(seen) if name == "OWNS"]
    frees = [at for at, (name, _) in enumerate(seen) if name == "FREES"]
    if not all(calls) or len(owns) != 1 or len(frees) != 1 or not owns[0] < frees[0]:
        return {"the box owned the critical section once, between its two calls": False}
    vm = calls[0]["CALL"][1][1]
    lines = [figures for name, figures in seen[owns[0]:frees[0]] if name == "PUMP"]
    before = [figures for name, figures in seen[:owns[0]] if name == "PUMP"]
    # The first line may count from before the mark, so it is not judged.
    held = lines[1:]
    return {
        "the box owned the critical section once, between its two calls":
            calls[0]["CALL"][0] < owns[0] and frees[0] < calls[1]["CALL"][0] and
            life_of(lives(seen)[0], calls[0]) is not None and calls[1]["CALL"][1][1] == vm,
        # The first line's owner too: the passes judged begin at that look.
        "VMM names the box as the owner all the time": len(held) >= PUMP_LINES and all(
            line[2] == vm and line[3] for line in lines),
        "it was not the owner before": any(line[2] != vm or not line[3] for line in before),
        "the pump went on meanwhile": len(held) >= PUMP_LINES and all(
            line[0] * 1000 >= PUMP_LEAST * line[1] for line in held),
        "both calls ended": all(map(completed, calls))}


FRAME_LOOKS = 8


def frame_places(call):
    """The linear addresses of the two words of a call's far return, and the words."""
    _, (_, _, _, memory, stack, back) = call["CALL"]
    ss, sp = stack >> 16, stack & 0xFFFF
    return ([memory + (ss << 4) + sp, memory + (ss << 4) + (sp + 2 & 0xFFFF)], [back & 0xFFFF, back >> 16], sp)


def frame_verdict(log, samples):
    """samples: [(physical addresses or None, words)] with the guest stopped, all inside the hold."""
    seen = events(log)
    call = marked(seen, 1)
    if not call:
        return {"the call was made once": False}
    places, words, sp = frame_places(call)
    names = [name for name, _ in seen[:call["CALL"][0]]]
    after = [name for name, _ in seen[call["CALL"][0]:]]
    returned = [name for name, _ in seen[call["BACK"][0]:]] if "BACK" in call else []
    taken = [figures for name, figures in seen if name == "TAKEN"]
    return {
        "the call was made once": True,
        "its return frame wraps in its segment": sp == 0xFFFE,
        # The paging program reads its memory back a megabyte at a time, and frees it after that.
        "Windows' memory was filled before the call and still when it had returned":
            "FULL" in names and "BLOCK" in returned,
        # More than were free, so that VMM had to take pages from others.
        "more fixed pages than were free were taken while the frame waited":
            len(taken) == 1 and taken[0][0] > taken[0][1] and "TAKEN" in after,
        "both words of the frame were in memory, at one place, at every look": len(samples) >= FRAME_LOOKS and all(
            None not in where and where == samples[0][0] and
            [at & 0xFFF for at in where] == [place & 0xFFF for place in places] for where, _ in samples),
        "they held the return address at every look": bool(samples) and all(got == words for _, got in samples),
        "the call returned by it": completed(call) and "AFTER" in call}


# -- the two boxes -----------------------------------------------------------------------

STEPS, AREA = 7, 1536
CD_BLOCK = 11
READ, BIOS, CD = 0, 1, 2
UNTOUCHED = 0xFFFF
# Each step of vmtest.asm's two tables: kind and what the box must find. READ: status before and after
# Interrupt, count, and the sectors from SRC.BIN's first. BIOS: AH, carry, sectors. CD: AX, the
# header's status, and the whole control block.
ANSWERS = {
    "A": ((READ, 0x0100, 2, (0, 2)), (READ, 0x8103, None, None), (READ, 0x810C, 0, None),
          (BIOS, 0, 0, (8, 1)), (BIOS, 1, 1, None),
          (CD, 0, 0x0100, struct.pack("<BL", 6, 0x0817)), (CD, 4, UNTOUCHED, b"\x06")),
    "B": ((READ, 0x0100, 3, (40, 3)), (READ, 0x0100, 1, (80, 1)), (READ, 0x0100, 1, (20, 1)),
          (BIOS, 1, 1, None), (BIOS, 0, 0, (100, 2)),
          (CD, 0, 0x8102, b"\x07"), (CD, 0, 0x0100, b"\x09\xFF")),
}
# Without a V86 entry: every packet not ready with nothing moved, INT 13h AAh but for what is
# refused without the disk, and the interface away with the CD's header not touched.
CLOSED = {
    "A": ((READ, 0x8102, 0, None), (READ, 0x8102, None, None), (READ, 0x8102, 0, None),
          (BIOS, 0xAA, 1, None), (BIOS, 1, 1, None), (CD, 7, UNTOUCHED, b"\x06"), (CD, 7, UNTOUCHED, b"\x06")),
    "B": ((READ, 0x8102, 0, None), (READ, 0x8102, 0, None), (READ, 0x8102, 0, None),
          (BIOS, 1, 1, None), (BIOS, 0xAA, 1, None), (CD, 7, UNTOUCHED, b"\x07"), (CD, 7, UNTOUCHED, b"\x09")),
}


def step_answer(record, data, wanted, sources):
    kind, before, after, count, ax, carry, status = struct.unpack_from("<7H", record)
    if kind != wanted[0]:
        return False
    if kind == CD:
        return (ax, after) == wanted[1:3] and status == ax and data == wanted[3].ljust(CD_BLOCK, b"\0").ljust(AREA, b"\xE5")
    sectors, source = wanted[3], sources[wanted[0]]
    filled = source[512 * sectors[0]:512 * sum(sectors)] if sectors else b""
    if data != filled.ljust(AREA, b"\xE5"):
        return False
    if kind == BIOS:
        return (ax >> 8, carry) == wanted[1:3] and (not sectors or count == sectors[1])
    return before == after == wanted[1] and (wanted[2] is None or count == wanted[2])


def pair_verdict(reading, files, sources):
    """files: PAIRA.BIN and PAIRB.BIN by letter. sources: SRC.BIN of the driver's unit, and of the BIOS disk."""
    table = ANSWERS if reading == "pair" else CLOSED
    size, head = STEPS * 8 + STEPS * 16 + STEPS * AREA, STEPS * 8
    whole = all(len(files.get(box) or b"") == size for box in "AB")
    checks = {"both boxes ended their steps": whole}
    if not whole:
        return checks
    order = files["B"][:head]           # box B has the last turn
    vms = {box: {order[i + 1] for i in range(0, head, 2) if order[i] == ord(box)} for box in "AB"}
    checks["the boxes took turns: both asked before either looked at its answer"] = order[::2] == b"AB" * (2 * STEPS)
    checks["the boxes are two VMs"] = all(len(vms[box]) == 1 for box in "AB") and vms["A"] != vms["B"] and 1 not in (
        vms["A"] | vms["B"])            # 1 is the System VM's
    names = ("Strategy and Interrupt",) * 3 + ("INT 13h",) * 2 + ("INT 2Fh",) * 2
    for box in "AB":
        raw = files[box]
        for name in dict.fromkeys(names):
            checks["box %s, %s: its own answers" % (box, name)] = all(
                step_answer(raw[head + 16 * n:], raw[head + 16 * STEPS + AREA * n:][:AREA], table[box][n], sources)
                for n in range(STEPS) if names[n] == name)
    return checks


HELD_STEPS = 3
# As ANSWERS, of vmtest.asm's two tables of H.
HELD_ANSWERS = {
    "A": ((READ, 0x0100, 2, (0, 2)), (BIOS, 0, 0, (8, 1)), (CD, 0, 0x0100, struct.pack("<BL", 6, 0x0817))),
    "B": ((READ, 0x0100, 3, (40, 3)), (BIOS, 0, 0, (100, 2)), (CD, 0, 0x8102, b"\x07")),
}


def held_verdict(log, files, sources):
    """files: PAIRA.BIN, how many calls box B began before each of box A's, A's three records and their data; PAIRB.BIN, box B's rounds, those with
    other answers than its first, and the first's records and data. Also what A counted of the
    calls B began while each of its own was out. The driver writes INSIDE where VMM lets another VM's
    call into the critical section while a marked call has it (record 0010, section 21.3)."""
    size = HELD_STEPS * (16 + AREA)
    a, b = files.get("A") or b"", files.get("B") or b""
    checks = {"both boxes ended their steps": len(a) == size + 2 * HELD_STEPS and len(b) == size + 4}
    if not checks["both boxes ended their steps"]:
        return checks, None
    between, a = struct.unpack_from("<%dH" % HELD_STEPS, a), a[2 * HELD_STEPS:]
    seen = events(log)
    calls = [marked(seen, number) for number in range(1, HELD_STEPS + 1)]
    checks["each of the three calls was held, and came back"] = all(
        completed(call) and "HOLD" in call and "GO" in call and call["HOLD"][0] < call["GO"][0] < call["END"][0]
        for call in calls)
    vms = {figures[1] for name, figures in seen if name == "VM" and figures[0] == CREATE_VM}
    checks["they are one box's, and the other is another VM"] = (
        all(calls) and len({call["CALL"][1][1] for call in calls}) == 1 and len(vms) == 2 and
        calls[0]["CALL"][1][1] in vms)
    rounds, wrong = struct.unpack_from("<2H", b)
    # Box A gives its time away before each of its calls until the other has begun three more.
    checks["the second box asked before each of the held calls"] = min(between) >= HELD_STEPS
    checks["none of its answers changed"] = wrong == 0
    checks["no call of the second box was let in while one of the first was held"] = not any(
        name == "INSIDE" for name, _ in seen)
    for box, raw in (("A", a), ("B", b[4:])):
        for n, name in enumerate(("Strategy and Interrupt", "INT 13h", "INT 2Fh")):
            checks["box %s, %s: its own answers" % (box, name)] = step_answer(
                raw[16 * n:], raw[16 * HELD_STEPS + AREA * n:][:AREA], HELD_ANSWERS[box][n], sources)
    return checks, dict(rounds=rounds, calls_begun_before=list(between), calls_begun_during=[struct.unpack_from("<H", a, 16 * n + 14)[0]
                                                           for n in range(HELD_STEPS)])


# -- a request given up, and calls inside calls --------------------------------------------

RESULTS = {"pair-busy": ("PAIRA.BIN",),
           "pair-nest": ("PAIRP.BIN", "PAIRA.BIN", *("NEST%s%s.BIN" % (box, name) for box in "PA" for name in "DE"))}
# The seven steps of vmtest.asm's table_y, as ANSWERS.
BUSY_ANSWERS = ((READ, 0x810B, 0, None), (READ, 0x8102, 0, None), (READ, 0x8102, 0, None), (BIOS, 0xAA, 1, None),
                (CD, 0, 0x8102, b"\x06"), (READ, 0x0100, 1, (40, 1)), (BIOS, 0, 0, (100, 2)))
BUSY_NAMES = ("the read is given up as failed, with nothing moved", "a read meanwhile is refused as not ready, with nothing moved",
              "a write meanwhile is refused as not ready, with nothing moved", "an INT 13h read meanwhile is refused by AAh, with nothing moved",
              "a CD request meanwhile is refused as not ready", "the same read is served once the driver is free",
              "so is an INT 13h read")


def in_order(log, *lines):
    """Whether each line is in the log, once, and after the one before it."""
    places = [[match.start() for match in re.finditer("^%s\\b.*$" % line, log, re.M)] for line in lines]
    return all(len(place) == 1 for place in places) and sorted(places) == places


def calls_of(log, number):
    """The VMs that the call of a number names as it is taken and as it ends, one line of each; None otherwise."""
    lines = [[figures for name, figures in events(log) if name == wanted and figures[:1] == [number]] for wanted in ("CALL", "END")]
    return [found[0][1] for found in lines] if all(len(found) == 1 and len(found[0]) > 1 for found in lines) else None


def of_the_box(log):
    """Whether calls 1 and 2 are the DOS box's: the one VM made while Windows ran, alive from before the first
    call's line to after the second's."""
    seen = events(log)
    at = [n for n, (name, figures) in enumerate(seen) if name in ("CALL", "END") and figures[:1] in ([1], [2])]
    made, ended = ([(n, figures[1]) for n, (name, figures) in enumerate(seen) if name == "VM" and len(figures) == 3 and figures[0] in messages]
                   for messages in ((CREATE_VM,), (VM_TERMINATE, VM_NOT_EXECUTEABLE, DESTROY_VM)))
    return len(made) == 1 and len(at) == 4 and calls_of(log, 1) == calls_of(log, 2) == [made[0][1]] * 2 and (
        made[0][0] < at[0] and all(n > at[-1] for n, _ in ended))


def of_windows(log):
    """Whether call 1 is a Windows program's, as end_verdict has it: by the status that the driver read from the VM's
    own control block, a VM with a protected-mode program, which was not made while Windows ran."""
    vms, status = calls_of(log, 1), [figures[2:3] for name, figures in events(log) if name == "CALL" and figures[:1] == [1]]
    return bool(vms) and vms[0] == vms[1] and any(word & VMSTAT_PM_APP for word in status[0]) and not any(
        name == "VM" and figures[1:2] == vms[:1] for name, figures in events(log))


def answer_alone(log):
    """Of a request given up nothing went to its VM but the three fields of the answer in the packet."""
    ends = [figures for name, figures in events(log) if name == "END" and figures[:1] == [1]]
    return len(ends) == 1 and ends[0][2:] == [1, 3, 0]


def busy_verdict(log, raw, sources):
    checks = {"the refused calls were made while the request given up still ran": in_order(
        log, line_of("CALL", 1), line_of("END", 1), "LEG BUSY", line_of("DONE", 1)),
              # The program's own mark comes after its answer. CALL is the driver's word as it takes the read.
              "the driver took the read made again only after that request's command was done": in_order(
        log, line_of("DONE", 1), line_of("CALL", 2), line_of("DONE", 2), line_of("END", 2), "LEG OVER", "LEG PAIR A"),
              "its caller was given its answer alone": answer_alone(log),
              "the reads given up and made again are the DOS box's": of_the_box(log)}
    whole = len(raw or b"") == STEPS * (16 + AREA)
    for n, (name, wanted) in enumerate(zip(BUSY_NAMES, BUSY_ANSWERS)):
        checks[name] = whole and step_answer(raw[16 * n:], raw[16 * STEPS + AREA * n:][:AREA], wanted, sources)
    # The packet of a refused INT 13h call keeps the count that was asked, or has none. SRC.BIN's own bytes,
    # which the refused write would have changed, are looked at in compare().
    checks[BUSY_NAMES[3]] &= whole and struct.unpack_from("<H", raw, 16 * 3 + 6)[0] <= 1
    return checks


OUTER = ("the BIOS disk's letter", "the driver's letter", "others")      # DOS's calls that a tick broke into
WAYS = ("INT 13h", "Strategy and Interrupt")
NEST_LEAST = 20                 # of each way on DOS's own stack: the program goes on until it has them


KEY = "the last round's key"             # each byte of a round's copies is changed by it, other bytes in each round
INSIDE = "refused and served inside the driver's own code, in the calls for"
NEST_WORDS = struct.Struct("<29H2I")


@functools.lru_cache(maxsize=None)
def file_sum(data):
    """FNV-1a of 32 bits, as VMT.COM has it."""
    total = 0x811C9DC5
    for byte in data:
        total = (total ^ byte) * 0x01000193 & 0xFFFFFFFF
    return total


def nest_verdict(where, raw, sources):
    """The counts of VMT N: its timer interrupt's calls. sources: the unit's file and the BIOS disk's."""
    names = ["%s: %s" % (where, name) for name in (
        "the program ended", "disk calls were made on DOS's own stack, by INT 13h", "disk calls were made on DOS's own stack, by Strategy and Interrupt",
        "each call was served or refused as busy", "no sector and no count was wrong, and a refusal moved nothing",
        "the sectors and the sums they are compared with are the sticks' own",
        "in each round the copies had the sums of their sources")]
    overlap = where + ": calls of each way were refused inside the driver's own code, in DOS's calls for each letter"
    if where == "DOS":
        names.append(overlap)
    if len(raw or b"") != NEST_WORDS.size + 1024:
        return dict.fromkeys(names, False), None
    words = NEST_WORDS.unpack_from(raw)
    *ways, other, wrong, last, driver, left, bios_busy, unit_busy = words[:15]
    # Of each letter's calls, and of others, the ones of the two ways refused and served inside the driver's own code.
    inside = {name: {way: words[15 + 2 * n + k:27:6] for k, way in enumerate(WAYS)} for n, name in enumerate(OUTER)}
    ways = ways[:4], ways[4:]
    seen = {way: dict(zip(("asked", "on DOS's stack", "served there", "refused there"), counts))
            for way, counts in zip(WAYS, ways)}
    return (dict(zip(names, (True, *(on >= NEST_LEAST and served > 0 for _, on, served, _ in ways),
                             other == 0 and all(served + refused == on for _, on, served, refused in ways), wrong == 0,
                             raw[NEST_WORDS.size:] == sources[BIOS][512 * 8:][:512] + sources[READ][512 * 40:][:512] and
                             words[29:] == (file_sum(sources[BIOS]), file_sum(sources[READ])), words[27] == 0,
                             *[all(refused for name in OUTER[:2] for refused, _ in inside[name].values())] * (where == "DOS")))),
            {**seen, "refused on any stack, by INT 13h and by Strategy and Interrupt": [bios_busy, unit_busy],
             INSIDE: inside, "other answers": other, "wrong sectors or counts": wrong, "wrong copies": words[27], KEY: words[28], "last other answer": last, "ticks in the driver's own code": driver,
             "refusals by AAh that left the packet's count": left})


def exit_verdict(log, key=0):
    """log: from Windows' start to DOS's prompt, and key how long it was before the key that ends Windows. DRAIN is
    the driver's word as its stop begins and finds the request out: never before that key, by its place in the log as it was written. FLUSHED 1: each
    disk asked said that its cache is written."""
    raw, log = log, R.mended(log)
    stopped, back = log.find("USB stopped", key), re.search(R.HO_TAKE, log)
    return {"DOS had the controllers back only after USB had stopped": 0 <= stopped < (back.start() if back else -1),
            "the read was given up, and still ran as USB was to stop": in_order(
                log, line_of("CALL", 1), line_of("END", 1), "LEG GIVEN UP 1", line_of("DRAIN", 1)),
            "its caller was given its answer alone": answer_alone(log),
            "the read given up is a Windows program's": of_windows(log),
            "the stop waited for it, then asked the disks to write their caches, had their answers and stopped USB": raw.find(line_of("DRAIN")) >= key and all(in_order(
                text, line_of("DRAIN", 1), line_of("DONE", 1), line_of("FLUSH"),
                r".*before the stop: \d+ disk\(s\) asked for their cache", line_of("FLUSHED", 1), "USB stopped") for text in (log, log[key:])) and
                re.findall(r"^RDCU PROBE FLUSHED ([0-9A-F]+)", log, re.M) == ["00000001"] and re.findall(r"before the stop: (\d+) disk\(s\) asked for their cache", log) == ["1"]}


def keyed(source, counts):
    """What a copy of source has to be after the last round."""
    key = counts[KEY] if counts else 0
    return source.translate(bytes(byte ^ key for byte in range(256))) if 0 < key < 256 else None


def nest_unseen(counts):
    """(way, letter, calls served) where no call was refused inside the driver's own code. counts: DOS's."""
    return [(way, name, served) for name in OUTER[:2] for way, (refused, served) in counts[INSIDE][name].items() if not refused]


def told(seen):
    """Whether both programs told their counts, and no answer was a wrong one: such a run has failed by its
    own checks, and nothing is said of what it did not meet."""
    return all(counts and not counts["other answers"] and not counts["wrong sectors or counts"] and not counts["wrong copies"] for counts in seen)


def missed(reading, log, seen=(), key=0):
    """What has to overlap in time and did not, or None. seen: the counts of pair-nest, DOS's first.
    None among them: that program wrote none. key: how long the log was before the key that ends Windows, for probe-exit."""
    done = log.find(line_of("DONE", 1))
    if reading == "pair-busy" and 0 <= done < max(log.find("LEG BUSY"), 0):
        return "the slowed read ended before the program said that its four calls were made"
    if reading == "probe-exit" and 0 <= done < key and line_of("DRAIN") not in log:
        return "the slowed read ended before the key that ends Windows was pressed"
    if reading == "pair-nest" and told(seen) and not doubtful(reading, log, seen):
        if any(way["on DOS's stack"] < NEST_LEAST for counts in seen for way in list(counts.values())[:2]):
            return "too few ticks came on DOS's own stack"
        if any(not way["served there"] for counts in seen for way in list(counts.values())[:2]):
            return "no call on DOS's own stack found the driver free"
        if seen and nest_unseen(seen[0]):
            return "in DOS no tick broke into the driver's own code for " + "; ".join(
                "%s in the calls for %s" % (way, name) for way, name, _ in nest_unseen(seen[0]))
    return None


def doubtful(reading, log, seen=(), key=0):
    """What a fault of the driver and an overlap that was missed would both show, or None: it is not
    simply to be made again. As missed(), but for pair-busy seen has the status of the last try."""
    done = log.find(line_of("DONE", 1))
    if reading == "probe-exit" and done >= key and line_of("DRAIN") not in log and done >= 0:
        return ("the slowed read ended after the key that ends Windows, and no stop said that it found it out: a fault, "
                "unless the stop had not begun by then, which the log does not tell")
    if reading == "pair-nest" and seen and told(seen):
        served = [(way, name) for way, name, count in nest_unseen(seen[0]) if count]
        if served:
            return "in DOS each call at a tick in the driver's own code was served, a fault unless its call was over each time: " + "; ".join(
                "%s in the calls for %s" % pair for pair in served)
    if reading == "pair-busy" and (free := log.find("LEG OVER")) >= 0 and not 0 <= log.find(line_of("CALL", 2)) < free and (
            seen == (BUSY_ANSWERS[1][1],)):
        return "each try of the read made again was refused, for a minute: a fault, unless the slowed read had not ended by the last try"
    return None


# -- the guest ---------------------------------------------------------------------------

def run(g, line, keyboard=None):
    """A program started by Program Manager's File, Run, from the PS/2 keyboard or another."""
    g.press(keyboard, "alt", "f")
    time.sleep(1)
    g.press(keyboard, "r")
    time.sleep(1.5)
    g.type(keyboard, line + "\n")


def line_of(name, number=None):
    return "RDCU PROBE %s%s" % (name, "" if number is None else " %08X" % number)


RAN_ON = ("GO", "DONE", "REFUSED")              # the hold ended by itself, or never was
CUT_OFF = ("DROPPED", "END", "LOST")            # how a request ends that the keys end


def press_in_hold(g, number, *presses):
    """Each of presses (keys, or what else to do), two seconds apart, inside the hold of the call.
    The request may be cut off as soon as the first of them is there, before the log is looked at
    again: that is what they are for. It may not have ended in any way before that."""
    def ended(names):
        return any(line_of(name, number) in g.log() for name in names)

    held = g.wait_log(line_of("HOLD", number), 1, 120)
    inside = held
    if held:
        for turn, keys in enumerate(presses):
            time.sleep(2)
            inside = inside and not ended(RAN_ON if turn else RAN_ON + CUT_OFF)
            keys() if callable(keys) else g.press(None, *keys)
    g.ck["the ending keys were pressed while the call was held"] = inside and not ended(RAN_ON)
    g.wait_log(line_of("GO", number), 1, 60)
    time.sleep(5)


def abort_program(E, g, port):
    """The held read fails once its stick is gone, and DOS asks inside the program's call: Abort.
    Then the stick is there again for the same box."""
    asked = E.wait_crit(g, lambda count, waiting: waiting, 60)
    g.ck["DOS asks about the read"] = asked is not None
    for _ in range(4):                          # DOS may ask again for the closing of the file
        if not E.crit_state(g.text())[1]:
            break
        g.press(None, "a")
        time.sleep(4)
    g.hmp("drive_add 0 if=none,id=sd1b,format=raw,file=%s" % Path(g.dir, "stick1.img").as_posix())
    g.q.cmd("device_add", driver="usb-storage", id="st1b", drive="sd1b", bus="hc0.0", port=port)
    time.sleep(10)
    g.press(None, "spc")


def read_ends(E, g, reading, port):
    if reading == "probe-app":
        run(g, r"C:\RDCU\WINCALL.EXE 1 F")
        press_in_hold(g, 1, ("ctrl", "alt", "delete"), ("ret",))
    elif reading == "probe-dpmi":
        run(g, r"C:\RDCU\LEG1.BAT")
        press_in_hold(g, 1, ("ctrl", "alt", "delete"), ("ret",))
    else:
        run(g, r"C:\RDCU\LEG1.BAT")
        press_in_hold(g, 1, lambda: g.q.cmd("device_del", id="st1"))
        abort_program(E, g, port)
        g.wait_log("LEG AFTER 2", 1, 60)
    E.screen(g, "probe-ended")
    time.sleep(10)                              # a program that lives on would say so by now
    if reading == "probe-app":
        run(g, r"C:\RDCU\WINCALL.EXE 2 0")
        g.wait_log("LEG AFTER 2", 1, 60)
        time.sleep(3)
    run(g, r"C:\RDCU\LEG1.BAT" if reading == "probe-app" else r"C:\RDCU\LEG2.BAT")
    g.wait_log("LEG AFTER %d" % (2 if reading == "probe-dpmi" else 3), 1, 90)


def read_life(E, g):
    for number in (1, 2, 3):
        run(g, r"C:\RDCU\LEG%d.BAT" % number)
        if not g.wait_log("LEG AFTER %d" % number, 1, 90):
            E.screen(g, "probe-box-%d" % number)
            return
        time.sleep(3)
        if number == 2:                         # it waits at PAUSE: closed as disk-close closes one
            g.press(None, "alt", "spc")
            time.sleep(0.5)
            g.press(None, "c")
            time.sleep(2)
            E.screen(g, "probe-closed")
            g.press(None, "ret")
            time.sleep(3)
        g.wait_log(line_of("VM", DESTROY_VM), number, 30)
        time.sleep(2)


def physical(g, linear):
    found = re.search(r"gpa:\s*(0x[0-9a-f]+)", g.hmp("gva2gpa 0x%x" % linear))
    return int(found[1], 16) if found else None


def frame_sample(g, places):
    """The guest stopped, so that nothing can page between the figures."""
    g.q.cmd("stop")
    try:
        where = [physical(g, place) for place in places]
        words = [None if at is None else int(re.search(r":\s*0x([0-9a-f]+)", g.hmp("xp/1hx 0x%x" % at))[1], 16)
                 for at in where]
    finally:
        g.q.cmd("cont")
    return where, words


def read_frame(E, g):
    g.ck["the paging program filled the memory"] = g.wait_log("LEG FULL", 1, 300)
    g.wait_log("LEG BLOCK", g.a.ram + 1, 300)
    g.press(None, "spc")
    g.samples = []
    if g.wait_log(line_of("HOLD", 1), 1, 120):
        call = marked(events(g.log()), 1)
        deadline = time.monotonic() + 60
        while call and time.monotonic() < deadline:
            time.sleep(0.5)
            sample = frame_sample(g, frame_places(call)[0])
            if line_of("GO", 1) in g.log() or g.proc.poll() is not None:
                break                           # taken too late to belong to the wait
            g.samples.append(sample)
    g.ob["the frame's places and words"] = [[repr(where), repr(words)] for where, words in g.samples]
    g.wait_log("LEG AFTER 1", 1, 90)
    g.ck["the paging program finished"] = g.wait_log("LEG PAGED", 1, 600)
    seen = events(g.log())
    names = [name for name, _ in seen]
    if "HOLD" in names and "GO" in names:
        g.ob["megabytes the paging program went through in the wait"] = names[names.index("HOLD"):names.index("GO")].count("BLOCK")


def slow_stick(g, reading, slow=True):
    drive, rate = SLOW[reading]
    g.q.cmd("block_set_io_throttle", device=drive, bps=rate if slow else 0, bps_rd=0, bps_wr=0, iops=0, iops_rd=0, iops_wr=0)


def stick_sums(g):
    return [hashlib.sha256(Path(g.dir, name).read_bytes()).hexdigest() for name in ("stick1.img", "stick2.img")]


def again(g, *args, **more):
    """What missed() and doubtful() say of a reading, told with it."""
    for name, why in (("to be made again", missed(*args, **more)), ("to be looked at", doubtful(*args, **more))):
        if why:
            g.ob[name] = why


def nest_in_dos(g):
    """The same in DOS, with files of its own."""
    g.cmd(None, "C:\\RDCU\\BOXT.COM B", ["BUFFERS IN THE HMA"], "DOS and its buffers in the high memory area")
    g.cmd(None, "C:\\RDCU\\VMT.COM N P %L% %S%", [], "disk calls inside DOS's own, in DOS", timeout=1800)
    g.ck["the program in DOS ended"] = g.wait_log("LEG PAIR P", 1, 5)


def read(E, g, match, usb, ports):
    reading = g.a.reading
    pairs = reading in PAIRS
    if not g.boot(timeout=90):
        return
    if pairs:
        g.ck["the stick is BIOS disk 81h, served by the driver"] = bool(re.search(E.BIOS_DISK, g.log()))
        g.ck["the second stick has the driver's first letter"] = R.plug_stick(g, "st2", "sd2", ports[2]) == ["E"]
    else:
        g.ck["the stick is drive D:"] = R.plug_stick(g, "st1", "sd1", ports[1]) == ["D"]
        if not g.ck["the stick is drive D:"]:
            return
    g.cmd(usb, "TYPE D:\\STICK.TXT", [E.STICK_TEXT], "the stick read before Windows", usb=True)
    first = [Path(g.dir, name).read_bytes().find(E.disk_data(seed)[:512]) // 512 for name, seed in
             (("stick2.img" if pairs else "stick1.img", 2 if pairs else 1), ("stick1.img", 1))]
    if reading == "pair-busy":
        g.sticks = stick_sums(g)
    g.type(None, "SET L=%X\n" % (first[0] - 63))        # hostrun.py puts the partition at sector 63
    g.type(None, "SET S=%X\n" % first[1])
    if pairs:
        g.type(None, VMT + "R\n")
        time.sleep(2)
    if reading == "pair-nest":
        nest_in_dos(g)
    if reading in (*ENDS, "probe-exit"):        # its absence at the end is judged
        g.type(None, "IF EXIST C:\\RDCU\\READ1.BIN DEL C:\\RDCU\\READ1.BIN\n")
        time.sleep(1)
        g.cmd(None, "IF NOT EXIST C:\\RDCU\\READ1.BIN ECHO NONE.LEFT", ["NONE.LEFT"], "no READ1.BIN of an earlier run is there")
    if reading in HOLDS:
        g.type(None, "C:\\RDCU\\HOLD.COM\n")
    time.sleep(1)
    g.type(None, "CLS\n")
    time.sleep(1)
    mark = len(g.log())
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    if pairs:
        if reading == "pair-busy":
            g.wait_log("LEG START", 1, 120)
            time.sleep(3)
            slow_stick(g, reading)
            g.press(None, "spc")
        ended = all(g.wait_log("LEG PAIR " + box, 1, 1800 if reading == "pair-nest" else 600) for box in "AB"[:len(BOXES[reading])])
        g.ck["the boxes finished"] = ended
        if reading == "pair-busy":
            slow_stick(g, reading, False)
        blocks = E.capture(g, "inside Windows", match)
        # At the end. That there was none before shows in each answer: the shell looks for it each time.
        served = reading in ("pair", "pair-held", "pair-busy", "pair-nest")
        if reading != "pair-off":               # which makes no offer
            g.ck["a V86 entry is published only where USB is served"] = bool(blocks) and any(
                block["entry"] for block in blocks.values()) == served
        if HOLDS.get(reading, PROBE) != PROBE:
            g.ck["the test hold was made once"] = re.findall(r"^RDCU TEST HOLD (\d)\r?$", g.log()[mark:], re.M) == [str(HOLDS[reading])]
            g.ck["the VxD " + ("declined the offer" if reading == "pair-decline" else "left the offer unanswered")] = (
                E.declined(blocks) if reading == "pair-decline" else E.left_unanswered(blocks))
        if served:
            g.ck["USB running in Windows"] = "USB running in Windows" in g.log()[mark:]
        else:
            g.ck["no USB inside Windows"] = "USB running in Windows" not in g.log()[mark:]
    else:
        E.wait_windows(g, mark)
        g.ck["USB running in Windows"] = g.wait_log("USB controller started", 1, 60)
        if reading in ENDS:
            read_ends(E, g, reading, ports[1])
        elif reading == "probe-life":
            read_life(E, g)
        elif reading == "probe-frame":
            read_frame(E, g)
        elif reading == "probe-exit":
            slow_stick(g, reading)
            run(g, r"C:\RDCU\WINCALL.EXE 1 0 4")
            g.wait_log("LEG GIVEN UP 1", 1, 60)
        else:
            run(g, r"C:\RDCU\LEG1.BAT")
            g.wait_log("LEG AFTER 2", 1, 120)
    time.sleep(1 if reading == "probe-exit" else 4)     # its read goes on for some 15 seconds
    E.screen(g, "probe-end")
    log = g.log()[mark:]
    if reading in ("pair-held", "pair-busy"):
        g.held_log = R.mended(log)
    if reading in ("pair-busy", "pair-nest"):
        note_torn(g, g.log())
    if not pairs and reading != "probe-exit":
        if reading in ENDS:
            g.ob["the VM of the call ended"] = end_order(log)
        g.ck.update(end_verdict(reading, log) if reading in ENDS else life_verdict(log) if reading == "probe-life"
                    else owner_verdict(log) if reading == "probe-owner" else frame_verdict(log, g.samples))
        g.ob["probe lines"] = [line for line in log.splitlines() if line.startswith(("RDCU PROBE", "LEG"))
                               and "PUMP" not in line and "BLOCK" not in line][-80:]
    g.ck["no program failed"] = "LEG FAILED" not in R.mended(log)
    exit_mark = len(g.log())
    g.press(None, "alt", "f4")
    time.sleep(3)
    key = len(g.log()) - mark
    g.press(None, "ret")
    if reading == "probe-exit":
        g.wait_log(line_of("DONE", 1), 1, 60)
        slow_stick(g, reading, False)
    if reading == "pair-never":
        g.ck["returned to DOS"] = E.wait_prompt_and_words(g, "RDCUWIN: 1606h entry", exit_mark)
    else:
        g.ck["returned to DOS"] = bool(E.wait_prompt(g, R.HO_TAKE, exit_mark))
    note_exit(g)
    if not pairs or served:
        g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    if g.ck["returned to DOS"]:
        g.ck["DOS controller restarted"] = g.wait_log(E.RESTART, 1, 40)
    if reading == "probe-exit":
        log = g.log()[mark:]
        note_torn(g, log)
        g.ck.update(exit_verdict(log, key))
        log = R.mended(log)
        again(g, reading, log, key=key)
        if g.ck["returned to DOS"]:
            time.sleep(8)
            g.cmd(usb, "TYPE D:\\STICK.TXT", [E.STICK_TEXT], "the stick read after Windows", usb=True)
    g.ending()


def compare(E, g):
    """After QEMU has ended: what the programs wrote."""
    reading, source = g.a.reading, E.disk_data(1)
    if reading in PAIRS:
        files, sources = {box: H.get_file(g.disk, "/RDCU/PAIR%s.BIN" % box) for box in "AB"}, (E.disk_data(2), source)
        if reading == "pair-held":
            checks, g.ob["the second box"] = held_verdict(getattr(g, "held_log", ""), files, sources)
            g.ck.update(checks)
        elif reading == "pair-busy":
            g.ck.update(busy_verdict(getattr(g, "held_log", ""), files["A"], sources))
            # Nothing writes to them in this reading but the write that is refused.
            g.ck["no sector of either stick was changed"] = getattr(g, "sticks", None) == stick_sums(g)
            # seen: the one figure that unpack_from gives, the status of the last try.
            again(g, reading, getattr(g, "held_log", ""), struct.unpack_from("<H", (files["A"] or b"").ljust(16 * STEPS, b"\0"), 16 * 5 + 4))
        elif reading == "pair-nest":
            counts = []
            for where, box in (("DOS", "P"), ("DOS box", "A")):
                checks, g.ob["disk calls inside DOS's own, " + where] = nest_verdict(
                    where, H.get_file(g.disk, "/RDCU/PAIR%s.BIN" % box), sources)
                g.ck.update(checks)
                counts.append(g.ob["disk calls inside DOS's own, " + where])
                first, second = keyed(source, counts[-1]), keyed(E.disk_data(2), counts[-1])
                read_from = lambda name: H.get_file(g.disk, "/RDCU/NEST%s%s.BIN" % (box, name))
                g.ck[where + ": read from the BIOS disk's letter: every byte the same"] = first is not None and read_from("D") == first
                g.ck[where + ": read from the driver's letter: every byte the same"] = second is not None and read_from("E") == second
                g.ck[where + ": written to the driver's letter: every byte the same"] = (
                    first is not None and H.get_vol(str(Path(g.dir, "stick2.img")), "NEST%sW.BIN" % box) == first)
                g.ck[where + ": written to the BIOS disk's letter: every byte the same"] = (
                    second is not None and H.get_vol(str(Path(g.dir, "stick1.img")), "NEST%sV.BIN" % box) == second)
            again(g, reading, "", counts)
        else:
            g.ck.update(pair_verdict(reading, files, sources))
    else:
        numbers = {"probe-app": (2, 3), "probe-dpmi": (2,), "probe-excl": (2, 3), "probe-life": (1, 2, 3),
                   "probe-owner": (1, 2), "probe-frame": (1,), "probe-exit": ()}[reading]
        for number in numbers:
            raw = H.get_file(g.disk, "/RDCU/READ%d.BIN" % number) or b""
            by_driver = reading in ("probe-life", "probe-owner", "probe-frame") or (reading, number) == ("probe-app", 3)
            g.ck["read %d: every byte the stick's" % number] = raw == read_file(source, by_driver)
        if reading in (*ENDS, "probe-exit"):
            g.ck["the ended program wrote no file"] = H.get_file(g.disk, "/RDCU/READ1.BIN") is None
        if reading == "probe-app":
            g.ck["written to the stick by a Windows program: every byte the same"] = (
                H.get_vol(str(Path(g.dir, "stick1.img")), "WROTE2.BIN") == source[:READ_BYTES])
    if reading in PAIRS:
        g.ck["the source on the second stick is unchanged"] = H.get_vol(str(Path(g.dir, "stick2.img")), "SRC.BIN") == E.disk_data(2)
    g.ck["the source on the stick is unchanged"] = H.get_vol(str(Path(g.dir, "stick1.img")), "SRC.BIN") == source


def read_file(source, by_driver):
    """READt.BIN of a whole read: the status and the sectors, or DOS's count twice."""
    return struct.pack("<2H", *((0x0100, READ_BYTES // 512) if by_driver else (READ_BYTES,) * 2)) + source[:READ_BYTES]


# -- the self-check ----------------------------------------------------------------------

def say(name, *figures):
    return "RDCU PROBE " + name + "".join(" %08X" % figure for figure in figures) + "\n"


def box_log(vm, number, status=0, held=False, after=True, memory=0xC1000000, stack=0x20000100):
    return ("LEG INTO %d\r\n" % number + say("CALL", number, vm, status, memory, stack, 0x12340567) +
            (say("HOLD", number) + say("GO", number, 900, 15000) if held else "") + say("DONE", number) +
            say("END", number, vm, 1, 3, 0) + say("RET", number, vm, 1) + ("LEG BACK %d\r\nLEG AFTER %d\r\n" % (number, number) if after else ""))


def vm_log(vm, body, edx=0, terminate=True):
    return (say("VM", 7, vm, 0) + body + (say("VM", 10, vm, 0) if terminate else "") +
            say("VM", 11, vm, edx) + say("VM", 12, vm, 0))


def only(checks, *failed):
    """Exactly the named checks fail."""
    got = [name for name, passed in checks.items() if not passed]
    assert sorted(got) == sorted(failed), got


def verdicts_selfcheck():
    system, box, other = 0x80011000, 0x80022000, 0x80033000
    app = box_log(system, 1, 0x40, True, False) + box_log(system, 2, 0x40) + vm_log(box, box_log(box, 3))
    only(end_verdict("probe-app", app))
    only(end_verdict("probe-app", app.replace("LEG AFTER 2\r\n", "")), "the same program goes on when it is not ended")
    for wrong in (app.replace(say("END", 1, system, 1, 3, 0), say("END", 1, system, 1, 3, 0) + "LEG BACK 1\r\n"),
                  app.replace("LEG INTO 1\r\n", "")):
        only(end_verdict("probe-app", wrong), "the program ended inside its call")
    only(end_verdict("probe-app", app.replace(say("DONE", 1), "")), "the request ended")
    only(end_verdict("probe-app", app.replace(say("GO", 1, 900, 15000) + say("DONE", 1), say("DROPPED", 1))))
    only(end_verdict("probe-app", app.replace(say("GO", 1, 900, 15000) + say("DONE", 1), say("REFUSED", 1))), "the request ended")
    only(end_verdict("probe-app", app + say("VM", 11, system, 2)), "the call was a Windows program's",
         "nothing was written to a VM that had ended")
    only(end_verdict("probe-app", box_log(system, 1, 0, True, False) + app[app.index("LEG INTO 2"):]),
         "the call was a Windows program's")

    held = "LEG INTO 1\r\n" + say("CALL", 1, box, 0x40, 0xC1000000, 0x20000100, 0x12340567) + say("HOLD", 1)
    go, killed = say("GO", 1, 900, 15000) + say("DONE", 1), say("VM", 11, box, 2)
    gone, control = say("VM", 12, box, 0), vm_log(other, box_log(other, 2, 0x40))
    make = say("VM", 7, box, 0)
    left = say("END", 1, box, 0, 0, 0) + say("RET", 1, box, 0)
    ways = (make + held + killed + go + left + gone + control,       # ended inside its call
            make + held + go + say("END", 1, box, 1, 3, 0) + say("RET", 1, box, 1) + killed + gone + control,       # as its call returned
            make + held + killed + go + gone + say("LOST", 1, box, 0, 0, 0) + control)      # it never came back
    for log in ways:
        only(end_verdict("probe-dpmi", log))
    assert list(map(end_order, ways)) == ["with its request still out", "after its call had returned", "with its request still out"]
    assert end_order(app) is None and end_order(make + held + go + killed + left + gone + control) == (
        "after its request, inside the call")
    only(end_verdict("probe-dpmi", ways[0].replace(say("END", 1, box, 0, 0, 0), say("END", 1, box, 1, 0, 0))),
         "nothing was written to a VM that had ended")
    # Found ended by C, but returned all the same: only the last step shows it.
    only(end_verdict("probe-dpmi", ways[0].replace(say("RET", 1, box, 0), say("RET", 1, box, 1))),
         "nothing was written to a VM that had ended")
    only(end_verdict("probe-dpmi", ways[0].replace(say("RET", 1, box, 0), "")), "the callback's last step was seen")
    only(end_verdict("probe-dpmi", ways[0].replace(go, go + say("LATE", box))), "nothing was written to a VM that had ended")
    only(end_verdict("probe-dpmi", ways[0].replace(left, "")), "the request ended",
         "another VM is served afterwards")
    # Its VM was destroyed under it, and the callback returned the call all the same.
    only(end_verdict("probe-dpmi", ways[2] + say("RET", 1, box, 1)), "nothing was written to a VM that had ended")
    only(end_verdict("probe-dpmi", ways[2] + say("RET", 1, box, 0)))
    for edx in (0, 1):
        only(end_verdict("probe-dpmi", ways[0].replace(killed, say("VM", 11, box, edx))), "VMM says that it was ended early")
    only(end_verdict("probe-dpmi", make + held + go + say("END", 1, box, 1, 3, 0) + say("RET", 1, box, 1) + control), "the box's VM was destroyed",
         "VMM says that it was ended early")
    only(end_verdict("probe-dpmi", ways[0].replace(control, "")), "the same program goes on when it is not ended",
         "another VM is served afterwards")
    only(end_verdict("probe-dpmi", control), "the call to be ended was made once")

    one, two = box_log(box, 1, 1, True, False), box_log(box, 2, 1)
    excl = vm_log(box, one + two) + vm_log(other, box_log(other, 3, 1))
    only(end_verdict("probe-excl", excl))
    only(end_verdict("probe-excl", vm_log(box, box_log(box, 1, 0, True, False) + two) + vm_log(other, box_log(other, 3))),
         "the call was an Exclusive DOS program's")
    only(end_verdict("probe-excl", vm_log(box, one) + vm_log(box, two) + vm_log(other, box_log(other, 3))),
         "its VM lives on and has the same program served")
    only(end_verdict("probe-excl", vm_log(box, one + two + box_log(box, 3))), "another VM is served afterwards")

    boxes = [vm_log(box, box_log(box, 1)), vm_log(other, box_log(other, 2), 2, False), vm_log(box, box_log(box, 3))]
    log = "".join(boxes)                        # the third has the first's handle again, after its end
    only(life_verdict(log))
    first = "EDX is 0 for a box that ended by itself, after VM_Terminate"
    only(life_verdict(log.replace(say("VM", 11, box, 0), say("VM", 11, box, 2), 1)), first)
    only(life_verdict(log.replace(say("VM", 11, other, 2), say("VM", 11, other, 1))),
         "EDX has VNE_Nuked for the box that was closed, without VM_Terminate")
    only(life_verdict(boxes[0] + vm_log(other, box_log(other, 2)) + boxes[2]),
         "EDX has VNE_Nuked for the box that was closed, without VM_Terminate")
    for wrong in (log.replace(say("VM", 12, box, 0), "", 1),                                    # given again too early
                  log.replace(say("VM", 11, box, 0) + say("VM", 12, box, 0), say("VM", 12, box, 0) + say("VM", 11, box, 0), 1),
                  log.replace(say("VM", 11, other, 2), say("VM", 11, box, 2)), boxes[0] + boxes[1], ""):
        assert not life_verdict(wrong)["no handle was given again before its Destroy_VM"]
        assert not life_verdict(wrong)["EBX names the box at VM_Not_Executeable and at Destroy_VM"]

    pump = lambda vm, claims, passes=100, lines=8: say("PUMP", passes, 1000, vm, claims) * lines
    owner = lambda idle, busy: vm_log(box, box_log(box, 1) + idle + "LEG OWNS\r\n" + busy + "LEG FREES\r\n" + box_log(box, 2))
    names = list(owner_verdict(owner(pump(system, 0, lines=1), pump(box, 1))))
    only(owner_verdict(owner(pump(system, 0, lines=1), pump(box, 1))))
    only(owner_verdict(owner(pump(system, 0, lines=1), pump(system, 1))), names[1])
    only(owner_verdict(owner(pump(system, 0, lines=1), pump(box, 0))), names[1])
    only(owner_verdict(owner(pump(box, 1, lines=1), pump(box, 1))), names[2])
    only(owner_verdict(owner(pump(system, 0, lines=1), pump(box, 1, 5))), names[3])
    only(owner_verdict(owner(pump(system, 0, lines=1), pump(box, 1, lines=5))), names[1], names[3])
    only(owner_verdict(box_log(box, 1) + box_log(box, 2)), names[0])

    call = say("CALL", 1, box, 0, 0xC1000000, 0x3000FFFE, 0x12340567) + say("TAKEN", 1024, 40) + say("HOLD", 1)
    done = say("GO", 1, 900, 15000) + say("END", 1, box, 1, 3, 0) + say("RET", 1, box, 1) + "LEG BACK 1\r\nLEG AFTER 1\r\n"
    log = "LEG FULL\r\n" + call + done + "LEG BLOCK\r\nLEG PAGED\r\n"
    sample = ([0x123FFE, 0x456000], [0x0567, 0x1234])
    assert frame_places(marked(events(log), 1)) == ([0xC103FFFE, 0xC1030000], sample[1], 0xFFFE)
    only(frame_verdict(log, [sample] * 8))
    names = list(frame_verdict(log, [sample] * 8))
    only(frame_verdict(log.replace("3000FFFE", "30000100"), [sample] * 8), names[1], names[4])
    only(frame_verdict("LEG FULL\r\nLEG BLOCK\r\nLEG PAGED\r\n" + call + done, [sample] * 8), names[2])
    only(frame_verdict(log.replace("LEG BLOCK\r\n", "").replace(say("GO", 1, 900, 15000), "LEG BLOCK\r\n" + say("GO", 1, 900, 15000)),
                       [sample] * 8), names[2])
    only(frame_verdict(log.replace(say("TAKEN", 1024, 40), say("TAKEN", 32, 40)), [sample] * 8), names[3])
    only(frame_verdict(log, [sample] * 7), names[4])
    only(frame_verdict(log, [sample] * 7 + [([0x123FFE, 0x789000], sample[1])]), names[4])
    only(frame_verdict(log, [sample] * 7 + [([0x123FFE, None], [0x0567, None])]), names[4], names[5])
    only(frame_verdict(log, [sample] * 7 + [(sample[0], [0x0567, 0])]), names[5])
    only(frame_verdict(log.replace("LEG AFTER 1\r\n", ""), [sample] * 8), names[6])


def pair_files(table, sources):
    files = {}
    for box in "AB":
        records = data = b""
        for kind, *wanted, rest in table[box]:
            sectors = rest if kind != CD else None
            filled = sources[kind][512 * sectors[0]:512 * sum(sectors)] if sectors else rest.ljust(CD_BLOCK, b"\0") if rest else b""
            data += filled.ljust(AREA, b"\xE5")
            words = {READ: (kind, wanted[0], wanted[0], wanted[1] or 0, 0, 0, 0),
                     BIOS: (kind, 0, 0, sectors[1] if sectors else 0, wanted[0] << 8, wanted[1], 0),
                     CD: (kind, 0, wanted[1], 0, wanted[0], 0, wanted[0])}[kind]
            records += struct.pack("<8H", *words, 0)
        files[box] = b"A\2B\3" * (2 * STEPS) + records + data
    return files


def held_selfcheck(source):
    first, second = 0x80022000, 0x80033000

    def files_of(rounds=500, wrong=0, between=(3, 4, 3)):
        files = {}
        for box in "AB":
            records = data = b""
            for kind, *wanted, rest in HELD_ANSWERS[box]:
                sectors = rest if kind != CD else None
                data += (source[kind][512 * sectors[0]:512 * sum(sectors)] if sectors else
                         rest.ljust(CD_BLOCK, b"\0")).ljust(AREA, b"\xE5")
                words = {READ: (kind, wanted[0], wanted[0], wanted[1], 0, 0, 0), BIOS: (kind, 0, 0, sectors and sectors[1], 0, 0, 0),
                         CD: (kind, 0, wanted[1], 0, wanted[0], 0, wanted[0])}[kind]
                records += struct.pack("<8H", *words, 3 if box == "A" else 0)
            files[box] = (struct.pack("<2H", rounds, wrong) if box == "B" else struct.pack("<3H", *between)) + records + data
        return files

    log = (say("VM", CREATE_VM, first, 0) + say("VM", CREATE_VM, second, 0) + "".join(
        say("CALL", n, first, 0, 0xC1000000, 0, 0) + say("HOLD", n) + say("GO", n, 300, 4000) + say("DONE", n) +
        say("END", n, first, 1, 3, 0) + say("RET", n, first, 1) for n in (1, 2, 3)))
    good = files_of()
    checks, box = held_verdict(log, good, source)
    only(checks)
    assert box == dict(rounds=500, calls_begun_before=[3, 4, 3], calls_begun_during=[3, 3, 3])
    held, one, again, same, alone = list(checks)[1:6]
    only(held_verdict(log.replace(say("GO", 2, 300, 4000), say("INSIDE", second) + say("GO", 2, 300, 4000)), good, source)[0], alone)
    only(held_verdict(log, files_of(wrong=1), source)[0], same)
    only(held_verdict(log, files_of(between=(9, 0, 9)), source)[0], again)
    only(held_verdict(log.replace(say("HOLD", 2), ""), good, source)[0], held)          # a call that was not outstanding
    only(held_verdict(log.replace(say("END", 3, first, 1, 3, 0), ""), good, source)[0], held)
    only(held_verdict(log.replace(say("CALL", 2, first, 0, 0xC1000000, 0, 0), say("CALL", 2, 5, 0, 0xC1000000, 0, 0)),
                      good, source)[0], one)
    only(held_verdict(log.replace(say("VM", CREATE_VM, second, 0), ""), good, source)[0], one)
    only(held_verdict(log, {"A": good["A"]}, source)[0], "both boxes ended their steps")
    # Each answer of A with a byte of B's in its data, and with another status.
    for n, name in enumerate(("Strategy and Interrupt", "INT 13h", "INT 2Fh")):
        for at in (6 + 16 * HELD_STEPS + AREA * n, 6 + 16 * n + (4 if n != 1 else 8)):
            raw = bytearray(good["A"])
            raw[at] ^= 1
            raw[at + 1] ^= 1
            only(held_verdict(log, {**good, "A": bytes(raw)}, source)[0], "box A, %s: its own answers" % name)
    swapped = {"A": good["A"][:6] + good["B"][4:], "B": good["B"][:4] + good["A"][6:]}
    assert not any(passed for name, passed in held_verdict(log, swapped, source)[0].items() if "its own answers" in name)


def busy_selfcheck(source):
    records = data = b""
    for kind, *wanted, rest in BUSY_ANSWERS:
        data += (source[kind][512 * rest[0]:512 * sum(rest)] if kind != CD and rest else
                 rest.ljust(CD_BLOCK, b"\0") if kind == CD else b"").ljust(AREA, b"\xE5")
        words = {READ: (kind, wanted[0], wanted[0], wanted[1], 0, 0, 0), BIOS: (kind, 0, 0, rest[1] if rest and kind == BIOS else 0, wanted[0] << 8, wanted[1], 0),
                 CD: (kind, 0, wanted[1], 0, wanted[0], 0, wanted[0])}[kind]
        records += struct.pack("<8H", *words, 0)
    good = records + data
    log = (say("VM", CREATE_VM, 5, 0) + say("CALL", 1, 5, 0, 0, 0, 0) + "USB disk: a request was given up\n" + say("END", 1, 5, 1, 3, 0) +
           "LEG BUSY\r\n" + say("DONE", 1) + say("CALL", 2, 5, 0, 0, 0, 0) + say("DONE", 2) + say("END", 2, 5, 1, 4, 0) +
           "LEG OVER\r\nLEG PAIR A\r\n")
    checks = busy_verdict(log, good, source)
    only(checks)
    ran, taken, alone, whose, *names = checks
    assert names == list(BUSY_NAMES)
    # Refusals after the request had ended show nothing about one that is under way.
    late = log.replace(say("DONE", 1), "").replace("LEG BUSY", say("DONE", 1) + "LEG BUSY")
    only(busy_verdict(late, good, source), ran)
    assert missed("pair-busy", late) and not missed("pair-busy", log) and not missed("pair-busy", "")
    refused = "".join(line for line in log.splitlines(True) if " 00000002" not in line)      # no try was taken
    for never, words in ((refused.replace(say("DONE", 1), ""), True), (refused.replace(say("DONE", 1), "") + say("DONE", 1), True),
                         (refused, True), (log, False), (late, False), ("", False)):
        assert bool(doubtful("pair-busy", never, (0x8102,))) is words and (not words or not missed("pair-busy", never)), never
        assert not doubtful("pair-busy", never, (0x810C,))          # another answer than busy is a wrong one
    only(busy_verdict(log.replace(say("CALL", 1, 5, 0, 0, 0, 0), ""), good, source), ran, whose)
    # Either call another VM's, by one of its lines or by both, Windows' own among them, or one that names none.
    for number, answer in ((1, (1, 3, 0)), (2, (1, 4, 0))):
        taking, ending = (say(name, number, 5, *rest) for name, rest in (("CALL", (0, 0, 0, 0)), ("END", answer)))
        for wrong in (log.replace(taking, taking.replace("00000005", "00000006")), log.replace(ending, ending.replace("00000005", "00000006")),
                      log.replace(taking, taking.replace("00000005", "00000006")).replace(ending, ending.replace("00000005", "00000006")),
                      log.replace(taking, say("CALL", number))):
            only(busy_verdict(wrong, good, source), whose)
    made = say("VM", CREATE_VM, 5, 0)
    for wrong in (log.replace(made, ""), log.replace(made, "RDCU PROBE VM 00000007\n"), log.replace(made, "") + made,
                  log.replace(made, made + say("VM", VM_NOT_EXECUTEABLE, 5, 0)), made + log, say("VM", CREATE_VM, 6, 0) + log):
        only(busy_verdict(wrong, good, source), whose)
    only(busy_verdict(log + say("VM", VM_TERMINATE, 5, 0) + say("VM", DESTROY_VM, 5, 0), good, source))
    for wrong in (log.replace(say("DONE", 1), ""), log + say("DONE", 1)):
        only(busy_verdict(wrong, good, source), ran, taken)
    # The read made again was taken, or answered, before the first one had ended, whose end still comes before the program's mark.
    first, second = log.replace(say("DONE", 1), "|").split("|")
    for before in (say("CALL", 2, 5, 0, 0, 0, 0), say("DONE", 2), say("END", 2, 5, 1, 4, 0)):
        only(busy_verdict(first + second.replace(before, before + say("DONE", 1)), good, source), taken)
    only(busy_verdict(log.replace(say("CALL", 2, 5, 0, 0, 0, 0), ""), good, source), taken, whose)     # not told by the driver
    only(busy_verdict(log.replace(say("END", 1, 5, 1, 3, 0), say("END", 1, 5, 1, 4, 0)), good, source), alone)
    only(busy_verdict("", good, source), ran, taken, alone, whose)
    only(busy_verdict(log, good[:-1], source), *names)
    for count, failed in ((1, []), (2, [names[3]])):
        raw = bytearray(good)
        struct.pack_into("<H", raw, 16 * 3 + 6, count)
        only(busy_verdict(log, bytes(raw), source), *failed)
    for n in range(3):                              # a count of sectors with a refusal
        raw = bytearray(good)
        raw[16 * n + 6] = 1
        only(busy_verdict(log, bytes(raw), source), names[n])
    for n, name in enumerate(names):
        raw = bytearray(good)
        raw[16 * STEPS + AREA * n] ^= 1                 # a byte moved, or a wrong one
        only(busy_verdict(log, bytes(raw), source), name)
        raw = bytearray(good)
        raw[16 * n + (4 if BUSY_ANSWERS[n][0] != BIOS else 10)] ^= 1    # another status, or the carry
        only(busy_verdict(log, bytes(raw), source), name)

    # A mark broken apart by the driver's lines or another program's mark, at any of its bytes and at two of them, is whole again.
    other = "USB controller started\n"
    for mark, line in (("LEG BUSY\r\n", say("DONE", 1)), ("LEG RIGHT AGAIN\r\n", say("BUTTONS", 0, 2) + other), ("LEG RIGHT 1\r\n", "LEG POINTER 2\r\n")):
        for at in range(1, len(mark)):
            assert R.mended("x\n" + mark[:at] + line + mark[at:] + "y\n") == "x\n" + mark + line + "y\n", at
            for to in range(at + 1, len(mark)):
                assert R.mended(mark[:at] + line + mark[at:to] + other + mark[to:]) == mark + line + other, (at, to)
        assert R.mended(mark + line + mark) == mark + line + mark and not R.broken(mark + line + mark)
    for torn, whole in ((log, True), ("LEG BU" + say("DONE", 1) + "SY\r\n", True), ("LEG BU" + say("DONE", 1) + "LEG OVER\r\n", False),
                        ("LEG BU" + say("DONE", 1), False), ("LEG BUqueue full\nSY\r\n", False),
                        ("Ldevice 2: keyboard\r\nEG hid 1234:5678 interface 0: mouse\r\nRIGHT AGAIN\r\n", False),
                        *((mark[:at] + "Late word\n" + mark[at:], False) for mark in ("LEG RIGHT AGAIN\r\n",) for at in range(1, 14))):
        guest = SimpleNamespace(ob={}, ck={})
        for ended in (True, False):
            guest = SimpleNamespace(ob={}, ck={"returned to DOS": ended})
            note_exit(guest)
            assert bool(guest.ob) is not ended
        guest = SimpleNamespace(ob={}, ck={})
        note_torn(guest, "LEG NO MEMORY\r\n")
        assert list(guest.ob) == ["to be made again"] and all(guest.ck.values())
        guest = SimpleNamespace(ob={}, ck={})
        note_torn(guest, torn)
        assert list(guest.ck.values()) == [whole] and bool(guest.ob) is not whole, torn

    kept = source[BIOS][512 * 8:512 * 9] + source[READ][512 * 40:512 * 41]
    sums = file_sum(source[BIOS]), file_sum(source[READ])
    assert file_sum(b"") == 0x811C9DC5 and file_sum(b"a") == 0xE40C292C and sums[0] != sums[1]
    nest = lambda *words, where="DOS", kept=kept, sums=sums: nest_verdict(where, NEST_WORDS.pack(*words, *sums) + kept, source)[0]
    # Refused inside the driver's code in the calls for D:, for E: and others, by each way, and served there.
    head = (90, 40, 30, 10, 90, 41, 41, 0, 0, 0, 0, 7, 10, 20, 9)
    good = head + (5, 3, 4, 2, 0, 0) + (0, 1, 0, 0, 3, 0) + (0, 20)
    assert NEST_WORDS.size == 2 * len(good) + 8 == 66
    assert keyed(b"\0\x14A", {KEY: 20}) == b"\x14\0U" and keyed(b"A", None) is keyed(b"A", {KEY: 0}) is None
    only(nest(*good))
    ended, bios, unit, answered, right, own, copied, overlap = nest(*good)
    only(nest(*good, kept=kept[512:] + kept[:512]), own)
    for wrong in (sums[::-1], (sums[0], sums[1] ^ 1)):          # a source read wrong before the ticks
        only(nest(*good, sums=wrong), own)
    only(nest(*good, kept=source[BIOS][512 * 9:512 * 10] + kept[512:]), own)        # a neighbour, the same at each tick
    counts = lambda words, where="DOS": nest_verdict(where, NEST_WORDS.pack(*words, *sums) + kept, source)[1]
    said = lambda *seen: (bool(missed("pair-nest", "", seen)), bool(doubtful("pair-nest", "", seen)))
    assert said(counts(good), counts(good)) == said(counts(good), counts(head + (0,) * 14)) == said() == (False, False)
    for at in range(4):                 # one way in one letter's calls: no tick there, or each call served
        refused = [5, 3, 4, 2, 9, 9]
        refused[at] = 0
        for served, words in ((0, (True, False)), (2, (False, True))):
            wrong = head + (*refused, *(served if n == at else 0 for n in range(6)), 0, 20)
            only(nest(*wrong), overlap)
            only(nest(*wrong, where="DOS box"))         # told there
            assert said(counts(wrong), counts(good)) == words, wrong
    changed = lambda at, word: good[:at] + (word,) + good[at + 1:]
    empty = head + (0,) * 14
    assert said(counts(empty), counts(good)) == (True, False)
    for seen in ((None, counts(empty)), (counts(empty), None), *((counts(empty[:at] + (1,) + empty[at + 1:]), counts(good)) for at in (8, 9, 27))):
        assert said(*seen) == (False, False), seen      # one program's counts missing, or a wrong answer
    only(nest(90, NEST_LEAST - 1, 10, 9, *good[4:]), bios)
    assert said(counts(good), counts((90, NEST_LEAST - 1, 10, 9, *good[4:]))) == (True, False)
    assert said(counts((90, 40, 0, 40, *good[4:]))) == (True, False)
    only(nest(90, 40, 0, 40, *good[4:]), bios)
    only(nest(*good[:4], 90, NEST_LEAST - 1, 19, 0, *good[8:]), unit)
    only(nest(*changed(8, 1)), answered)
    only(nest(*changed(3, 9)), answered)
    only(nest(*changed(9, 1)), right)
    only(nest(*changed(27, 1)), copied)
    only(nest_verdict("DOS", b"", source)[0], ended, bios, unit, answered, right, own, copied, overlap)
    only(nest_verdict("DOS", struct.pack("<17H", *good[:17]) + kept, source)[0], ended, bios, unit, answered, right, own, copied, overlap)    # an older VMT.COM

    before = say("CALL", 1, 5, VMSTAT_PM_APP, 0, 0, 0) + say("END", 1, 5, 1, 3, 0) + "LEG BACK 1\r\nLEG GIVEN UP 1\r\n"
    flush = say("FLUSH") + "dos: blk: before the stop: 1 disk(s) asked for their cache\n" + say("FLUSHED", 1)
    taken = "shell: Windows ended: the start owed\r\n"
    log = before + say("DRAIN", 1) + say("DONE", 1) + flush + "USB stopped\n" + taken
    after, out, alone, whose, waits = exit_verdict(log)
    only(exit_verdict(log.replace(taken, "").replace(say("FLUSHED", 1), say("FLUSHED", 1) + taken)), after)
    only(exit_verdict(log.replace(taken, "")), after)
    only(exit_verdict(taken + log, len(taken + before)), after)         # once before the key too
    only(exit_verdict(log))
    only(exit_verdict(log, len(before)))
    only(exit_verdict(log, len(before) + 1), waits)     # the stop began before the key
    torn = before + "LEG RIG" + say("DRAIN", 1) + "HT 0\r\n" + log[len(before + say("DRAIN", 1)):]
    only(exit_verdict(torn, len(before + "LEG RIG")))
    only(exit_verdict(torn, len(before + "LEG RIGRD")), waits)          # and its line broke a mark apart
    for twice in (say("DONE", 1), say("FLUSH")):
        only(exit_verdict(twice + log, len(twice + before)), waits)
    only(exit_verdict(say("VM", CREATE_VM, 5, 0) + log), whose)          # a DOS box's
    for wrong in ("00000000", ""):              # no Windows program's, or a line cut short
        only(exit_verdict(log.replace(say("CALL", 1, 5, VMSTAT_PM_APP, 0, 0, 0), ("RDCU PROBE CALL 00000001 00000005 " + wrong).rstrip() + "\n")), whose)
    assert not missed("probe-exit", log) and not doubtful("probe-exit", log)
    ended = before + say("DONE", 1) + flush + "USB stopped\n" + taken          # it had ended as the stop began
    only(exit_verdict(ended), out, waits)
    at = ended.index(say("DONE", 1))
    for key, words in ((at + 1, (True, False)), (at, (False, True)), (0, (False, True))):      # before the key, and after it
        assert (bool(missed("probe-exit", ended, key=key)), bool(doubtful("probe-exit", ended, key=key))) == words, key
    asked = "dos: blk: before the stop: 1 disk(s) asked for their cache\n"
    for wrong in (log.replace(flush, ""),               # the old request's end taken for the flush's
                  log.replace(say("FLUSHED", 1), say("FLUSHED", 0)), log.replace("1 disk(s)", "0 disk(s)"),
                  log.replace(say("FLUSHED", 1), say("FLUSHED", 1) + say("FLUSHED", 0)),
                  log.replace("1 disk(s)", "2 disk(s)"), log.replace(asked, asked + asked.replace("1 disk", "2 disk")),       # there is one
                  log.replace(asked, "") + asked, log.replace(asked, ""),           # told after USB stopped, or never
                  log.replace(say("DONE", 1), "") + say("DONE", 1)):
        only(exit_verdict(wrong), waits)
    only(exit_verdict(log.replace("LEG GIVEN UP 1\r\n", "")), out)
    only(exit_verdict(log.replace(say("END", 1, 5, 1, 3, 0), say("END", 1, 5, 1, 4, 0))), alone)


def pair_selfcheck(source):
    for reading, table in (("pair", ANSWERS), *((name, CLOSED) for name in TURNS[1:])):
        files = pair_files(table, source)
        checks = pair_verdict(reading, files, source)
        only(checks)
        assert len(checks) == 9
        for step in range(STEPS):               # any step of one box with the other's answer
            name = "Strategy and Interrupt" if step < 3 else "INT 13h" if step < 5 else "INT 2Fh"
            raw, given = bytearray(files["A"]), files["B"]
            at, area = STEPS * 8 + 16 * step, STEPS * 24 + AREA * step
            raw[at:at + 16], raw[area:area + AREA] = given[at:at + 16], given[area:area + AREA]
            if raw == files["A"]:
                continue
            only(pair_verdict(reading, {**files, "A": bytes(raw)}, source), "box A, %s: its own answers" % name)
        raw = bytearray(files["B"])
        raw[STEPS * 8 + 6] ^= 1                 # the count of a transfer
        only(pair_verdict(reading, {**files, "B": bytes(raw)}, source), "box B, Strategy and Interrupt: its own answers")
        raw = bytearray(files["B"])
        raw[STEPS * 24 + AREA - 1] ^= 1         # a byte past the sectors asked for
        only(pair_verdict(reading, {**files, "B": bytes(raw)}, source), "box B, Strategy and Interrupt: its own answers")
        raw = files["B"]
        only(pair_verdict(reading, {**files, "B": b"A\2A\2B\3B\3" * STEPS + raw[STEPS * 8:]}, source),
             "the boxes took turns: both asked before either looked at its answer")
        only(pair_verdict(reading, {**files, "B": b"A\2B\2" * (2 * STEPS) + raw[STEPS * 8:]}, source), "the boxes are two VMs")
        only(pair_verdict(reading, {"A": files["A"]}, source), "both boxes ended their steps")
    # One stick's sectors for the other's.
    assert not all(pair_verdict("pair", pair_files(ANSWERS, source[::-1]), source).values())
    assert not all(pair_verdict("pair", pair_files(CLOSED, source), source).values())
    assert not all(pair_verdict("pair-off", pair_files(ANSWERS, source), source).values())


def steps_selfcheck(E):
    """Each reading run to its end on a guest whose log grows by a line of the driver at each wait."""
    system, box, other = 0x80011000, 0x80022000, 0x80033000
    pump = say("PUMP", 100, 1000, system, 0) + "LEG OWNS\r\n" + say("PUMP", 100, 1000, box, 1) * 8 + "LEG FREES\r\n"
    call = say("CALL", 1, box, 0, 0xC1000000, 0x3000FFFE, 0x12340567) + say("TAKEN", 1024, 40) + say("HOLD", 1)
    held = "LEG INTO 1\r\n" + say("CALL", 1, box, 0x40, 0xC1000000, 0x20000100, 0x12340567) + say("HOLD", 1)
    logs = {
        "probe-app": box_log(system, 1, 0x40, True, False) + box_log(system, 2, 0x40) + vm_log(box, box_log(box, 3)),
        "probe-dpmi": say("VM", 7, box, 0) + held + say("GO", 1, 900, 15000) + say("DONE", 1) + say("END", 1, box, 1, 3, 0) +
                      say("RET", 1, box, 1) + say("VM", 11, box, 2) + say("VM", 12, box, 0) + vm_log(other, box_log(other, 2, 0x40)),
        "probe-excl": vm_log(box, box_log(box, 1, 1, True, False) + box_log(box, 2, 1)) + vm_log(other, box_log(other, 3, 1)),
        "probe-life": vm_log(box, box_log(box, 1)) + vm_log(other, box_log(other, 2), 2, False) + vm_log(box, box_log(box, 3)),
        "probe-owner": vm_log(box, box_log(box, 1) + pump + box_log(box, 2)),
        "probe-frame": "LEG FULL\r\n" + "LEG BLOCK\r\n" * 17 + call + say("GO", 1, 900, 15000) + say("END", 1, box, 1, 3, 0) +
                       say("RET", 1, box, 1) + "LEG BACK 1\r\nLEG AFTER 1\r\nLEG BLOCK\r\nLEG PAGED\r\n",
        **dict.fromkeys(PAIRS, "LEG PAIR A\r\nLEG PAIR B\r\n")}
    logs["pair-decline"] = "RDCU TEST HOLD 4\n" + logs["pair-decline"]
    logs["pair-never"] = "RDCU TEST HOLD 5\n" + logs["pair-never"]
    logs["pair-nest"], logs["pair-busy"] = "LEG PAIR A\r\n", "LEG START\r\nLEG PAIR A\r\n"
    logs["probe-exit"] = (say("CALL", 1, system, VMSTAT_PM_APP, 0, 0, 0) + say("END", 1, system, 1, 3, 0) + "LEG GIVEN UP 1\r\n" +
                          say("DRAIN", 1) + say("DONE", 1) + say("FLUSH") +
                          "before the stop: 1 disk(s) asked for their cache\n" + say("FLUSHED", 1))
    for reading in ("pair", "pair-held", "pair-nest", "pair-busy"):
        logs[reading] = "USB running in Windows\r\n" + logs[reading]
    for reading, inside in logs.items():
        full = "BIOS disk 81h is slot 0\r\n|" + "LEG PAIR P\r\n|" * (reading == "pair-nest") + R.HO_GIVE + "\r\nUSB controller started\r\n|" + "|".join(inside.splitlines(True)) + "|USB stopped\r\nshell: Windows ended: the start owed\r\n"
        parts, shown = full.split("|"), [1]
        guest = Mock(dir="run", ck={}, ob={}, a=SimpleNamespace(reading=reading, ram=16, version=31))

        def wait_log(pattern, count, timeout):
            while len(re.findall(pattern, "".join(parts[:shown[0]]))) < count and shown[0] < len(parts):
                shown[0] += 1
            return True

        def press(device, *keys):
            if keys == ("alt", "f4"):           # probe-exit: the stop and the end of the read come after the last key
                shown[0] = len(parts) - 6 * (reading == "probe-exit")
            elif keys == ("ret",) and reading == "probe-exit":
                shown[0] = len(parts)

        def command(name, **_):                 # the hold ends after nine looks
            if name == "cont" and guest.q.cmd.call_count >= 18:
                shown[0] = len(parts) - 1
        guest.q.cmd.side_effect, guest.proc.poll.return_value = command, None
        guest.wait_log.side_effect, guest.press.side_effect = wait_log, press
        guest.log.side_effect = lambda: "".join(parts[:shown[0]])
        guest.hmp.side_effect = lambda line: ("gpa: 0x%x\r\n" % (int(line.split()[1], 16) & 0xFFFFF) if "gva2gpa" in line else
                                              "0000: 0x%04x\r\n" % (0x0567 if line.endswith("ffe") else 0x1234))
        offers = {0: dict(generation=7, echoed=7, phase=1 if reading == "pair-decline" else 0,
                          entry=0xF0001234 if reading in ("pair", "pair-held", "pair-busy", "pair-nest") else 0)}
        with patch.object(time, "sleep"), patch.object(R, "plug_stick", return_value=["E" if reading in PAIRS else "D"]), \
             patch.object(Path, "read_bytes", return_value=bytes(200 * 512) + E.disk_data(1)[:512] + E.disk_data(2)[:512]), \
             patch.multiple(E, wait_windows=Mock(), screen=Mock(), wait_crit=Mock(return_value=(1, True)),
                            crit_state=Mock(side_effect=((1, True), (1, False))), wait_prompt=Mock(return_value=True),
                            wait_prompt_and_words=Mock(return_value=True), capture=Mock(return_value=offers)):
            read(E, guest, None, "vga1", ["1", "2", "3"])
        assert all(guest.ck.values()), (reading, [name for name, passed in guest.ck.items() if not passed])
        typed = [entry.args[1] for entry in guest.type.call_args_list]
        assert ("SET L=8A\n" if reading in PAIRS else "SET L=89\n") in typed and "SET S=C8\n" in typed
        assert ("C:\\RDCU\\HOLD.COM\n" in typed) is (reading in HOLDS) and (VMT + "R\n" in typed) is (reading in PAIRS)
        keys = [entry.args[1:] for entry in guest.press.call_args_list]
        assert keys.count(("a",)) == (reading == "probe-excl")
        assert keys.count(("ctrl", "alt", "delete")) == (reading in ("probe-app", "probe-dpmi"))
    # The log after each key: what the keys bring about counts, what came before them does not.
    hold = say("HOLD", 1)
    for before, after, passed in (("", say("DROPPED", 1) + say("END", 1, 2, 0, 0, 0), True), ("", say("LOST", 1, 2, 0, 0, 0), True),
                                  ("", "", True), ("", say("GO", 1, 2, 3), False), (say("GO", 1, 2, 3), "", False),
                                  (say("DROPPED", 1), "", False), (say("END", 1, 2, 1, 3, 0), "", False)):
        shown = [hold + before]
        guest = Mock(ck={}, **{"wait_log.return_value": True})
        guest.log.side_effect = lambda: shown[0]
        guest.press.side_effect = lambda *_: shown.__setitem__(0, hold + before + after)
        with patch.object(time, "sleep"):
            press_in_hold(guest, 1, ("ctrl", "alt", "delete"), ("ret",))
        assert guest.ck == {"the ending keys were pressed while the call was held": passed}, (before, after)


def files_selfcheck(E):
    entry = b"WINDOWS 386 3.0\0" + struct.pack("<3H", 0xFFFF, 0x190, 104)
    default = bytes(0x171) + entry
    default = default.ljust(0x190, b"\0") + bytes(16) + struct.pack("<I", 8) + bytes(84)
    for reading, flags in (("probe-life", 3), ("probe-excl", 15)):
        assert struct.unpack_from("<I", pif(E, default, reading), 0x1A0)[0] == flags
    for reading in READINGS:
        files = guest_files(E, SimpleNamespace(reading=reading), "[windows]\r\nrun=\r\n", default)
        assert len([name for name in files if name.startswith("/RDCU/LEG")]) == len(BOXES[reading])
        assert all(raw.endswith(b"\r\nEXIT\r\n") for name, raw in files.items() if name.endswith(".BAT"))
        named = re.findall(rb"C:\\RDCU\\(LEG\d\.BAT)", files["/WINDOWS/WIN.INI"])
        assert len(named) == (len(BOXES[reading]) if reading in PAIRS else reading == "probe-frame"), reading
        assert (needs(reading, 30) is None) is (reading not in ("probe-app", "probe-dpmi"))
        assert needs(reading, 31) is None


def selfcheck(E):
    verdicts_selfcheck()
    pair_selfcheck((E.disk_data(2), E.disk_data(1)))
    busy_selfcheck((E.disk_data(2), E.disk_data(1)))
    held_selfcheck((E.disk_data(2), E.disk_data(1)))
    files_selfcheck(E)
    steps_selfcheck(E)
