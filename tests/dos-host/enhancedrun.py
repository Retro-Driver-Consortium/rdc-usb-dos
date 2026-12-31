#!/usr/bin/env python3
"""Read the Phase 7 hand-over in QEMU.

Use readrun.py's keyboard routing and DOS checks on a new qcow2 overlay.
The DOS log gives the stop and restart. QMP reads the resident RDHO block
before, during and after Windows to see the offer reach Prepared, then be revoked.
The Windows test program records Program Manager and its mode on the IDE disk.
Trace and skip-C legs use TCG and keep QEMU's exception headers and log tail. The
register samples are saved before the rig sends the Windows exit keys.
F1 and F3 use marker-free VxDs from --vxd/fixed with the default DOS pair.
--reading adds the loader-media and /WIN comparisons using a diagnostic DOS
pair and the same Program Manager witness. --windows selects the base version.
--reading transfer uses the images of scripts/build-win386.py --test-hold, whose hold 7
keeps the offer Prepared so that no controller is touched. It checks two Windows starts
and exits, the DOS XMS block from its lock to its release, the marks DOS wrote into it and
where the VxD mapped it, by the PC's page tables. A start that declines, as with little
memory (--ram 4), passes where DOS is left as it was.
Use --dos fd14 --windows-base with the FreeDOS base and a Windows install source
for transfer or for a driver-free control of the same overlay.
--reading input-poison starts Windows twice with the probe images of
scripts/build-win386.py --poison and the normal DOS pair and checks the probe's
lines (docs/testing/enh-second-start.md). input-normal is its control, with the
normal images. input-box types and points in a DOS box, input-box-off is the
control of its keys and screens with /NOVXD and the PS/2 keyboard, input-crit answers
DOS's critical error prompt with the USB keyboard, in DOS and in a DOS box, input-enum leaves Windows
while a new device is enumerated (a stop or reset that Windows' own work made and the end overtook
is not told from the end's). disk-reset restarts the PC from inside Windows,
disk-hma needs DOS's buffers in the high memory area, disk-start starts a program
from the stick as Windows starts, disk-late plugs in a second stick while Windows runs,
disk-smart ends with a Windows program that writes and ends Windows at once, so that SMARTDRV still owes the
writes as Windows ends, and the file has to be whole at the end, wherever SMARTDRV wrote the rest: how much of it
was left to DOS is told. What it owed as Windows started is told and not judged. disk-smart-bios is the same for a stick that is a BIOS disk. disk-irq-shared, disk-irq-refused and
disk-irq-depth are disk-irq on a line with a second device, on one that VPICD refuses (hold 11), and with the
interrupt procedure's entries, exits and depth counted. disk-bios has the stick as a BIOS disk, which INT 13h is to serve in DOS and in a DOS box, and which is
away once Windows has ended (docs/roadmap.md, 7.4-R and question 409): INT 13h is asked by the first program after
Windows and once more later, the letter by a COPY typed some seconds after the prompt is back and by two later ones. What
the letter gives before the first COPY, and either of them between the looks, is not seen,
nor how much a COPY read before DOS told its error. A mark of BOXT.COM or of its box
that other lines broke at three places can be missed (readrun.py's broken()), and a wait for it then fails. disk-paged reads
and writes a buffer whose pages are out of memory, by the PC's page tables, as each request
begins (disk-paged-c is its control on the IDE disk; both need the --test-hold images).
input-held holds the right mouse button while the pointer changes owner between Windows and a DOS
box, and input-held-refused does so with the release refused at first (enhheld.py).
The start- readings are enhstart.py's: other ways to start Windows, what is missing or wrong at its start,
the driver's copy of the offer, an excluded controller, and DOS or Windows on other disks.
input-callback moves the mouse while a Windows program is inside DOS and the BIOS, with the
same images and WINCALL.EXE, and checks that Windows is given keys from global events alone. input-hold-fence has a controller that neither the halt nor
the fence stops.
input-box needs MREAD.COM (m33read.asm) and disk-hma, disk-bios and disk-paged
need BOXT.COM (boxtest.asm) beside --probe; disk-swap and disk-paged need
PAGEPROG.EXE there, and disk-irq needs KWAIT.COM (kwait.asm). A .COM that is not there is assembled when NASM is found.
The probe- and pair readings are enhprobe.py's: what is ended inside a disk call, the
messages of the VMs' lives, the pump while a DOS box owns the critical section, a wrapped return
frame, and two DOS boxes in turns. All but pair and pair-off need the images of
scripts/build-win386.py --test-hold.
Each result names by SHA-256 the driver's files, the test programs and the rig's scripts it was made
with: it counts for that build alone. A .COM beside --probe is taken before its source.
--hub puts the USB devices of an input or disk reading behind QEMU's hub. With
--hc ehci it adds the companion controllers, which that hub needs.
--ram selects guest memory and --smm selects system management mode.
--dock (design record 0034, section 4.5; --hc xhci --reading disk; /PCIHP is added) runs on q35: the
xHCI controller is not there at boot, it is plugged into a PCI Express root port at the DOS prompt, with the
keyboard and the stick on it. --builtin adds a second xHCI that is there at boot, the computer's own, and
puts the keyboard on that one. Windows then has to serve both, and DOS both again after it. No tunnel, no
connection manager and no surprise removal is in this.
--no-driver starts W1, W3 or W3N without RDCUDOS, an RDCU VxD or the USB stick.
--no-usb-kbd omits the USB keyboard on a --no-driver run.
--hotplug-kbd adds the USB keyboard at the DOS prompt on a --leg run, including
a --no-driver control. It cannot be combined with --no-usb-kbd.
Hotplug is the default for --hc xhci and nec, with the driver and without. Use
--bios-kbd to attach the keyboard before the BIOS starts: --leg W3 on these controllers is
then read as the stop below, and passes where it shows it. Compare such runs with the same
--smm on or off, since auto depends on where the keyboard is.

On QEMU's xHCI with a USB keyboard at boot and system management mode off,
the DOS prompt came back without Program Manager on Windows 3.0, both with
and without the driver. On stopping runs with the driver, its log has no
1606h entry. The DOS call trace records Windows calling 1606h. The cause
is not established.
--selfcheck exercises the checks without QEMU or an installed guest.
"""

import argparse
from collections import Counter, deque
from contextlib import contextmanager, nullcontext
from datetime import datetime
import hashlib
from io import BytesIO
import itertools
import json
import os
from pathlib import Path
import random
import re
import runpy
import struct
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
from unittest.mock import DEFAULT, Mock, call, mock_open, patch

import enhheld as B
import enhprobe as P
import enhstart as S
import rdcukit
import readrun as R
import hostrun as H

PACKAGE = runpy.run_path(str(Path(__file__).resolve().parents[2] / "scripts/rdcu-package.py"))


OFFER_VERSION = PACKAGE["read_layout"](13)["RDHO_VERSION"]
OFFER_SIZES = {PACKAGE["read_layout"](13)["RDHO_SIZE"]}


def offer_offsets(data):
    for hit in re.finditer(b"RDHO", data):
        at = hit.start()
        if at + 8 <= len(data):
            size, version = struct.unpack_from("<HH", data, at + 4)
            if version == OFFER_VERSION and size in OFFER_SIZES:
                yield at, size


def offer_header(settings_count):
    layout = PACKAGE["read_layout"](settings_count)
    return b"RDHO" + struct.pack("<HH", layout["RDHO_SIZE"], OFFER_VERSION)


LIMIT = 0xA0000
LEGS = {
    "W1": (31, "RDCUENH.386", "/WINVXD:31"),
    "W2": (31, "RDCUENH.386", "/WINVXD:31 /NOVXD"),
    "W3": (30, "RDCUW30.386", "/WINVXD:30"),
    "W2D": (31, "RDCUENH.386", "/WINVXD:31 /NOVXD"),
    "W3N": (30, None, "/WINVXD:30 /NOVXD"),
    "W1T": (31, "RDCUENH.386", "/WINVXD:31"),
    "W3T": (30, "RDCUW30.386", "/WINVXD:30"),
    "E1": (31, "RDCUENH.386", "/WINVXD:31"),
    "E1K": (31, "RDCUENH.386", "/WINVXD:31"),
    "E3": (30, "RDCUW30.386", "/WINVXD:30"),
    "E3K": (30, "RDCUW30.386", "/WINVXD:30"),
    "F1": (31, "RDCUENH.386", "/WINVXD:31"),
    "F3": (30, "RDCUW30.386", "/WINVXD:30"),
}
PLAIN_WINDOWS_LEGS = ("W1", "W3", "W3N")
FIXED_LEGS = ("F1", "F3")
NO_OFFER = ("W2", "W2D", "W3N")
TRACE_LEGS = ("W1T", "W3T", "E1", "E3")
SKIPC_LEGS = ("E1K", "E3K")
DOS_TRACE_LEGS = ("E1", "E3", "E3K")
DIAGNOSTIC_LEGS = TRACE_LEGS + SKIPC_LEGS
TRACE_MARKERS = re.compile(r"RDCUVXD: [SBbpEecDVAPkr](?=\r?$)", re.M)
STARTUP_WAIT = 25
INT_LOG_LIMIT = 4 * 1024 * 1024
CPU_EXCEPTION = re.compile(rb"^\s*\d+:\s+v=([0-9a-f]+) e=([0-9a-f]+) i=([01])"
                           rb".*?\bIP=([0-9a-f]+):([0-9a-f]+)", re.I)
FIRST_UD = re.compile(rb"^\S+ check_exception old: 0x[0-9a-f]+ new 0x6\b")
UD_BEFORE, UD_AFTER = 400, 40
EXEC_RANGE = "0x2000..0x12000"
CPU_RESET = re.compile(rb"^CPU Reset \(CPU \d+\)")
HARDWARE_INT = re.compile(rb"^Servicing hardware INT=0x([0-9a-f]+)\b", re.I)
CPU_DUMP_ROW = re.compile(rb"^(?:[ER](?:[ABCD]X|[SD]I|[BS]P|IP)=|R(?:[89]|1[0-5])\s*=|"
                          rb"ES |CS |SS |DS |FS |GS |LDT|TR |GDT|IDT|"
                          rb"CR[0-9]|DR[0-9]|CCS|EFER|FCW|FPR|XMM|YMM|MXCSR|SMM|K[0-7] )")
SYSTEM_INI = "/WINDOWS/SYSTEM.INI"
STICK_TEXT = "G7 DATA ON USB STORAGE"
WITNESS = "/RDCU/G7PROG.TXT"
LETTER = r"dos: blk: disk\d+ part \d+ -> ([A-Z]):"
RESTART = r"dos: apm: the controllers started afresh: [1-9]\d* in \d+ ms"
STOP = r"dos: apm: the controllers stopped in \d+ ms"
LOADER_REFUSAL = "Windows not started: loader is on a drive served by RDCUDOS"
CONFLICT = "RDCUDOS: /WIN and /NOVXD cannot be used together"
PCI_PROBE = "HO19 PROBE PCI"
PCI_WRITE = "HO19 CFGWRITE"
APM_CALL = "HO19 APM"
INPUT_OFF = "HO19 INPUT OFF"
READINGS = {
    "loader-served": "",
    "loader-clear": "",
    "win": " /WIN",
    "novxd": " /NOVXD",
    "both": " /WIN /NOVXD",
    "neither": "",
    "transfer": "",
    "input": "",
    "input-off": " /NOVXD",
    "input-ini-off": "",
    "input-ini-on": "",
    "input-hold-stop": "",
    "input-hold-fail": "",
    "input-hold-late": "",
    "input-hold-decline": "",
    "input-hold-never": "",
    "input-hold-fence": "",
    "input-poison": "",
    "input-normal": "",
    "input-box": "",
    "input-box-off": " /NOVXD",
    "input-crit": "",
    "input-dead": "",
    "input-enum": "",
    "input-memory": "",
    "input-callback": "",
    "disk": "",
    "disk-pull": "",
    "disk-two": "",
    "disk-late": "",
    "disk-close": "",
    "disk-smart": "",
    "disk-smart-bios": "",
    "disk-swap": "",
    "disk-irq": " /IRQ",
    "disk-irq-shared": " /IRQ",
    "disk-irq-refused": " /IRQ",
    "disk-irq-depth": " /IRQ",
    "disk-reset": "",
    "disk-hma": "",
    "disk-start": "",
    "disk-bios": "",
    "disk-paged": "",
    "disk-paged-c": "",
    "disk-cd": "",
    "disk-cd-close": "",
    "disk-cd-two": "",
    "disk-cd-empty": "",
    "disk-cd-dvd": "",
    "disk-cd-shsu": "",
    "disk-cd-mci": "",
    "disk-cd-mci-ide": "",
    "disk-cd-plain": "",
    **P.READINGS,
    **B.READINGS,
    **S.READINGS,
}
TWO_STARTS = ("input-poison", "input-normal")
# Read through the way the default image starts in (rows 7.4-R and 7.5-R): the memory behind the driver
# does not hold its large buffer, so its INIT reads its files through the 4K one in its image.
SMALL_INIT = ("disk", "disk-bios", "win", "novxd", "neither")       # both is refused before the driver reads a file
BOX_READINGS = ("input-box", "input-box-off")
# What a test build of the images holds back (rdcuvexe.h), by the number written at 0040:00F0.
HOLDS = {"input-hold-stop": 1, "input-hold-fail": 2, "input-hold-late": 3, "input-hold-decline": 4,
         "input-hold-never": 5, "input-hold-fence": 8}
# Of the readings that are no reading of a hold itself: the offer that stays Prepared, and the probe.
READING_HOLDS = {"disk-hma": P.PROBE, "transfer": 7, "disk-paged": P.PROBE, "disk-paged-c": P.PROBE, "input-callback": P.PROBE,
                 "disk-irq-refused": 11, "disk-irq-depth": P.PROBE}
INPUT_READINGS = ("input", "input-off", "input-ini-off", "input-ini-on", *HOLDS, *TWO_STARTS, *BOX_READINGS, "input-crit", "input-dead", "input-enum",
                  "input-memory", "input-callback", *B.READINGS)
IRQ_READINGS = ("disk-irq", "disk-irq-shared", "disk-irq-refused", "disk-irq-depth")
# SMARTDRV holds writes for a letter by DOS's device driver, and for a BIOS disk's by INT 13h.
SMART = ("disk-smart", "disk-smart-bios")
BIOS_READINGS = ("disk-bios", "disk-smart-bios")        # the stick is BIOS disk 81h
DISK_READINGS = ("disk", "disk-pull", "disk-two", "disk-late", "disk-close", *SMART, "disk-swap", *IRQ_READINGS,
                 "disk-reset", "disk-hma", "disk-start", "disk-bios", "disk-paged", "disk-paged-c")
# The programs a reading takes from beside --probe, with the source of each that NASM can make.
PROGRAMS = {**dict.fromkeys(BOX_READINGS, {"MREAD.COM": "m33read.asm"}), "disk-hma": {"BOXT.COM": "boxtest.asm"},
            "disk-bios": {"BOXT.COM": "boxtest.asm"},
            "disk-paged": {"BOXT.COM": "boxtest.asm", "PAGEPROG.EXE": None}, "disk-swap": {"PAGEPROG.EXE": None},
            "disk-paged-c": {"BOXT.COM": "boxtest.asm", "PAGEPROG.EXE": None},
            **dict.fromkeys(IRQ_READINGS, {"KWAIT.COM": "kwait.asm"}), "input-callback": {"WINCALL.EXE": None},
            "disk-start": {"BOXT.COM": "boxtest.asm"}, **dict.fromkeys(SMART, {"WINCALL.EXE": None}),
            **dict.fromkeys(("input-hold-stop", "input-hold-fail", "input-hold-fence"), {"BOXT.COM": "boxtest.asm"}),
            **P.PROGRAMS, **B.PROGRAMS, **S.PROGRAMS}
COPIED = ["1 file(s) copied"]  # looked for as it stands (hostrun.found), not as a pattern
ENUM_EVENTS = ("usb_set_addr", "usb_set_config")
ENUM_STOPS = ("usb_uhci_schedule_stop", "usb_uhci_reset")     # the controller stopped or reset
ENUM_START = "usb_uhci_schedule_start"
CD_READINGS = ("disk-cd", "disk-cd-close", "disk-cd-two", "disk-cd-empty", "disk-cd-dvd",
               "disk-cd-shsu", "disk-cd-mci", "disk-cd-mci-ide", "disk-cd-plain")
LONG_COPY = ("disk-pull", "disk-close")
DISK_BYTES = 1500000
PULL_TIMES = 8               # a file long enough to pull the stick inside its copy
PAGING = {"disk-swap": "D:", "disk-paged": "C:", "disk-paged-c": "C:"}        # the drive of Windows' swap file
QEMU_USB_MOUSE = "QEMU HID Mouse"
QEMU_USB_TABLET = "QEMU HID Tablet"
WINDOWS = {"w30": 30, "w31": 31, "wfw311": 31}
BOOT_LOADER = ("/WINDOWS/WIN.COM", "/WINDOWS/SYSTEM/WIN386.EXE")
TRANSFER_LOCK = r"^RDXMS LOCK ([0-9]+) ([0-9]+) ([0-9]+)\r?$"
TRANSFER_FREE = r"^RDXMS FREE ([0-9]+)\r?$"
TRANSFER_PUBLICATION = r"^DMA OK\r?$"
TRANSFER_RESTART = "RDXMS RESTART 1606h"
TRANSFER_WRITE_EVENTS = {
    "usb_uhci_mmio_writew": "uhci",
    "usb_ohci_mem_write": "ohci",
    "usb_ohci_mem_port_write": "ohci",
    "usb_ohci_mem_write_unaligned": "ohci",
    "usb_ohci_mem_write_bad_offset": "ohci",
}
TRACE_TIMESTAMP = re.compile(r"^\d{4}-\d{2}-\d{2}T\S+ ")
TRANSFER_E9 = re.compile(r"^memory_region_ops_write .* addr 0xe9 value 0x([0-9a-f]{1,2})"
                         r" size 1 name 'isa-debugcon'$")
TRANSFER_POOL = r"^RDHO" + r" ([0-9A-F]{8})" * 4 + r"\r?$"
TRANSFER_HEAP = 128
# 512 KB, and the larger pieces taken where Windows has room; 128 pages more for each xHCI
TRANSFER_HEAPS = (TRANSFER_HEAP, 192, 256)
TRANSFER_DMA = 1024 * 1024      # RDHO_DMA_BYTES (rdcuho.h)
PAGE_BYTES = 4096
WITNESS_DOS = r"C:\RDCU\G7PROG.TXT"


def identity(shell, contract):
    start, = (at for at, _ in offer_offsets(shell)
              if shell[at + 16:at + 20] == struct.pack("<I", contract))
    return shell[start:start + 8], shell[start + 16:start + 52]


def snapshots(memory, match):
    """The aligned conventional-memory copies with this build's contract and package."""
    header, stamp = match
    size = struct.unpack_from("<H", header, 4)[0]
    # The result ends the block (src/include/rdcuho.h).
    result = size - struct.calcsize("<IB3xIi16I")
    found = {}
    for hit in re.finditer(re.escape(header), memory):
        at = hit.start()
        if at < 0x500 or at % 4 or at + size > len(memory) or at + size > LIMIT:
            continue
        if memory[at + 16:at + 52] != stamp:
            continue
        generation, state, target = struct.unpack_from("<IBB", memory, at + 8)
        echoed, phase, entry, reason = struct.unpack_from("<IB3xIi", memory, at + result)
        terminal = memory[at + result + 5]
        rows = list(struct.unpack_from("<16I", memory, at + result + 16))
        tables, tables_bytes, dma_phys, dma_bytes = struct.unpack_from("<4I", memory, at + 64)
        found[at] = dict(tables=tables, tables_bytes=tables_bytes, pci_count=memory[at + 58], unit_count=memory[at + 59], bios_count=memory[at + 60],
                         dma_phys=dma_phys, dma_bytes=dma_bytes, generation=generation, state=state, target=target, echoed=echoed,
                         phase=phase, terminal=terminal, entry=entry, reason=reason, rows=rows,
                         eligible=struct.unpack_from("<H", memory, at + 84)[0])
    return found


def pci_inventory(block, tables):
    """The PCI rows of an offer, from the DOS core's tables: 16 bytes of head, then the rows."""
    signature, _, version, generation = struct.unpack_from("<4sHHI", tables, 0)
    block["tables match the offer"] = (signature, version, generation) == (
        b"RDHT", OFFER_VERSION, block["generation"])
    block["pci"] = [dict(bdf=bdf, kind=kind, disposition=disposition, vendor=vendor,
                         device=device, class_code=cls, subclass=sub, interface=iface,
                         revision=revision, bars=bars)
                    for bdf, kind, disposition, vendor, device, cls, sub, iface, revision, *bars in
                    (struct.unpack_from("<HBBHHBBBB6I", tables, 16 + 48 * row)
                     for row in range(min(block["pci_count"], 16)))]


BIOS_ROWS, BIOS_ROW = 1664, struct.Struct("<BB3H2IQ3I")     # record 0010, section 19.8
UNIT_ROWS, UNIT_ROW = 960, struct.Struct("<4B2IQ2IB3x3I")


def irq_inventory(block, tables):
    """The line and the owner of each controller's row, and whether DOS was told /IRQ (RDHO_SW_IRQ)."""
    block["irq"] = [tuple(tables[16 + 48 * row + 40:][:2]) for row in range(min(block["pci_count"], 16))]
    block["irq asked"] = bool(struct.unpack_from("<I", tables, 16 + 48 * 16 + 8)[0] & 4)


def unit_inventory(block, tables):
    """DOS's units of an offer: the letter's number, and what it held at the stop."""
    block["units"] = [dict(letter=letter, present=bool(state & 1), start=start, sectors=sectors, serial=serial)
                      for letter, _, state, _, _, _, start, sectors, serial, *_ in
                      (UNIT_ROW.unpack_from(tables, UNIT_ROWS + UNIT_ROW.size * row) for row in range(block["unit_count"]))]


def bios_inventory(block, tables):
    """The BIOS disks of an offer that DOS served at its stop."""
    block["bios"] = [dict(drive=drive, cylinders=cylinders, heads=heads, sectors=sectors, capacity=capacity)
                     for drive, state, cylinders, heads, sectors, _, _, capacity, *_ in
                     (BIOS_ROW.unpack_from(tables, BIOS_ROWS + BIOS_ROW.size * row) for row in range(min(block["bios_count"], 8)))
                     if state == 1]


def pci_functions(g):
    """The USB controllers in the PC's own configuration space, as rows of an offer have them, read
    through its ports with the guest stopped."""
    def read(register, address):
        g.hmp("o/w 0xcf8 0x%08x" % (0x80000000 | address << 8 | register))
        return int(g.hmp("i/w 0xcfc").split("=")[1], 16)

    rows = []
    g.q.cmd("stop")
    try:
        kept = int(g.hmp("i/w 0xcf8").split("=")[1], 16)
        for bus, device, function in re.findall(r"Bus\s+(\d+), device\s+(\d+), function (\d+):", g.hmp("info pci")):
            bdf = int(bus) << 8 | int(device) << 3 | int(function)
            identity, kind = read(0, bdf), read(8, bdf)
            if kind >> 16 == 0x0C03:
                rows.append(dict(bdf=bdf, vendor=identity & 0xFFFF, device=identity >> 16, class_code=0x0C,
                                 subclass=3, interface=kind >> 8 & 0xFF, kind=kind >> 12 & 0xF,
                                 revision=kind & 0xFF, bars=[read(at, bdf) for at in range(0x10, 0x28, 4)]))
        g.hmp("o/w 0xcf8 0x%08x" % kept)
    finally:
        g.q.cmd("cont")
    return rows


def inventory_verdict(blocks, functions, disposition):
    """Whether the one offer has a row for each USB controller of the PC, no other, and each with
    this disposition (RDHO_RELEASED 1, RDHO_CANDIDATE 3)."""
    offers = [block for block in blocks.values() if block["generation"]]
    key = lambda row: row["bdf"]
    return (len(offers) == 1 and bool(functions) and bool(offers[0].get("tables match the offer")) and
            offers[0]["pci_count"] == len(functions) and
            sorted(offers[0]["pci"], key=key) == sorted((dict(row, disposition=disposition) for row in functions), key=key))


def revoked(block):
    return block is not None and not any(block[k] for k in ("generation", "state", "echoed", "phase", "entry"))


def accepted_offer(block, version, phase):
    return (block is not None and block["state"] == 1 and block["target"] == (1 if version == 30 else 2)
            and block["generation"] != 0 and block["generation"] == block["echoed"]
            and block["phase"] == phase and block["reason"] == block["entry"] == 0 and not any(block["rows"]))


def offer_phase(version):
    # Both images take the offer (record 0010, section 22.7).
    return 2


def check_transfer(before, during, after, leg):
    if leg in NO_OFFER:
        resident = any(b["target"] == 0 and revoked(b) and revoked(during.get(at))
                       and revoked(after.get(at)) for at, b in before.items())
        return {"resident block stayed revoked": resident and all(revoked(b) for b in during.values())}
    version = LEGS[leg][0]
    phase = offer_phase(version)
    check = "1605h offer reached Prepared without controller activity"
    seen = [at for at, b in during.items() if accepted_offer(b, version, phase)]
    if len(seen) != 1:
        return {check: False, "1606h revoked and cleared the same block": False}
    at = seen[0]
    return {check: revoked(before.get(at)),
            "1606h revoked and cleared the same block": revoked(after.get(at))}


def running_offer(block, version):
    """A live image's offer: Running, a V86 entry with a segment published, rows started."""
    return (block is not None and block["state"] == 1 and block["target"] == (1 if version == 30 else 2)
            and block["generation"] != 0 and block["generation"] == block["echoed"]
            and block["phase"] == 3 and block["reason"] == 0 and block["entry"] >> 16 != 0
            and 2 in block["rows"] and set(block["rows"]) <= {0, 2})


def exit_reported(block, started):
    """After 1606h, what DOS itself requires (src/dos/rdcuwin.inc): a safe terminal
    result, and each row that was started released cleanly with its line proved."""
    return (block is not None and not any(block[k] for k in ("generation", "state", "echoed", "entry", "reason"))
            and block["phase"] == 4 and block["terminal"] == 1
            and block["rows"] == [0x103 if row == 2 else 0 for row in started])


def never_offered(block):
    """A refused start: nothing published. The other result words are DOS's scratch until
    publication (src/dos/rdcuwin.inc, the XMS move and its mark)."""
    return block is not None and not any(block[k] for k in ("generation", "state", "phase"))


def check_live(before, during, after, version):
    """check_transfer for the images that serve USB in Windows."""
    running = "1605h offer reached Running with a published entry"
    released = "1606h revoked the same block after a clean release"
    seen = [at for at, b in during.items() if running_offer(b, version)]
    if len(seen) != 1:
        return {running: False, released: False}
    at = seen[0]
    return {running: revoked(before.get(at)), released: exit_reported(after.get(at), during[at]["rows"])}


def capture(g, name, match):
    path = Path(g.dir, re.sub(r"[^\w .-]", " ", name) + ".mem")
    g.q.cmd("pmemsave", val=0, size=LIMIT, filename=str(path))
    memory = path.read_bytes()
    blocks = snapshots(memory, match)
    path.unlink()
    for block in blocks.values():
        if block["generation"] and block["tables"]:
            g.q.cmd("pmemsave", val=block["tables"], size=BIOS_ROWS + 8 * BIOS_ROW.size, filename=str(path))
            tables = path.read_bytes()
            pci_inventory(block, tables)
            bios_inventory(block, tables)
            unit_inventory(block, tables)
            irq_inventory(block, tables)
            path.unlink()
    g.ob[name] = blocks
    return blocks


def startup_delta(shell):
    """Locate the SIS relative to its RDHO block in the unrelocated shell."""
    block, = (at for at, _ in offer_offsets(shell))
    # Match the unrelocated SIS pointers. The path lies between
    # the structure and the hand-over block.
    matches = []
    for hit in re.finditer(rb"\x03(?=\x00{5})", shell[:block]):
        at = hit.start()
        sis = struct.pack("<BBIHHHHI", 3, 0, 0, at + 18, 0, block, 0, 0)
        if shell[at:at + len(sis)] == sis:
            matches.append(block - at)
    if len(matches) != 1:
        raise ValueError("Cannot uniquely locate the DOS startup information structure")
    return matches[0]


def direct_vxd(ini, name):
    """Insert one device line while keeping the other VxDs in [386Enh]."""
    section = re.search(rb"^\s*\[386Enh\][^\r\n]*\r?$", ini, re.I | re.M)
    if not section:
        raise ValueError("SYSTEM.INI has no [386Enh] section")
    end = section.end()
    line = b"device=C:\\RDCU\\" + name.encode("ascii")
    return ini[:end].rstrip(b"\r") + b"\r\n" + line + b"\r\n" + ini[end:].removeprefix(b"\n")


def check_control_ini(ini):
    if ini is None:
        raise ValueError("the control has no SYSTEM.INI")
    for line in ini.splitlines():
        entry = re.match(rb'\s*device\s*=\s*(?:"([^"]+)"|([^;\s"]+))', line, re.I)
        if entry:
            name = re.split(rb"[\\/:]", entry[1] or entry[2])[-1]
            if re.fullmatch(rb"rdcu[^\\/:]*\.(?:386|vxd)", name, re.I):
                raise ValueError("SYSTEM.INI has an active RDCU VxD entry: " + line.decode("cp437").strip())


def input_dirs(leg, driver, vxd, trace_dos=None, trace_vxd=None, skipc_vxd=None):
    if leg in DOS_TRACE_LEGS:
        driver = trace_dos or driver / "trace"
    if leg in SKIPC_LEGS:
        vxd = skipc_vxd or vxd / "skipc"
    elif leg in TRACE_LEGS:
        vxd = trace_vxd or vxd / "trace"
    elif leg in FIXED_LEGS:
        vxd /= "fixed"
    elif (vxd / "default").is_dir():
        vxd /= "default"
    return driver, vxd


def win_trace(text):
    lines = [line for line in text.splitlines() if line.startswith("RDCUWIN: ")]
    observations = {f"DOS trace includes {event}": any(line.startswith("RDCUWIN: " + event)
                                                      for line in lines)
                    for event in ("1605h entry", "1605h return", "1606h entry")}
    observations["DOS trace includes a returned SIS"] = any(
        line.startswith("RDCUWIN: 1605h return SIS returned ") for line in lines)
    generations = re.findall(r"^RDCUWIN: 1606h entry generation=([0-9A-F]{8}) ", text, re.M)
    observations["DOS trace includes a live offer at 1606h entry"] = any(
        int(generation, 16) for generation in generations)
    return lines, observations


def record_win_trace(g, log):
    if g.a.leg in DOS_TRACE_LEGS or (g.a.reading and g.a.reading != "both"):
        g.r["win_trace"], observations = win_trace(log)
        g.ob.update(observations)


def int_log(path, limit=INT_LOG_LIMIT):
    """Read the full log once and retain the exception headers and log tail."""
    summary = dict(first_protected_mode_exception=None, last_cpu_reset=None,
                   exception_counts={})
    if not path.is_file():
        return summary
    counts = Counter()
    reset = []
    reset_open = False
    candidate = None
    irq_vector = None
    # The lines around the first invalid-opcode check, kept because the tail of a
    # storm of them holds no address (a boot that never reaches the prompt).
    recent = deque(maxlen=UD_BEFORE)
    first_ud, after_ud = path.with_name("qemu-first-ud.txt"), None
    with path.open("rb") as raw, path.with_name("qemu-exceptions.txt").open("wb") as headers:
        for line in raw:
            if after_ud is None and FIRST_UD.match(line):
                first_ud.write_bytes(b"".join(recent))
                after_ud = UD_AFTER
            if after_ud:
                with first_ud.open("ab") as out:
                    out.write(line)
                after_ud -= 1
            recent.append(line)
            # QEMU identifies a hardware delivery on the line before its event dump.
            previous_irq, irq_vector = irq_vector, None
            if CPU_RESET.match(line):
                reset, reset_open, candidate = [line], True, None
                continue
            if reset_open:
                if CPU_DUMP_ROW.match(line):
                    reset.append(line)
                    continue
                reset_open = False
            if irq := HARDWARE_INT.match(line):
                irq_vector = int(irq[1], 16)
                candidate = None
                continue
            event = CPU_EXCEPTION.match(line)
            if event:
                vector, code, software, cs, eip = (int(field, 16) for field in event.groups())
                candidate = None
                if vector < 0x20 and not software and vector != previous_irq:
                    headers.write(line)
                    counts[f"0x{vector:02x}"] += 1
                    if summary["first_protected_mode_exception"] is None:
                        candidate = dict(vector=vector, error_code=code, cs=cs, eip=eip,
                                         v86=b"v86=1" in line)
            elif line.startswith(b"check_exception"):
                candidate = None
            elif candidate is not None:
                if flags := re.search(rb"\bEFL=([0-9a-f]+)", line, re.I):
                    candidate["v86"] |= bool(int(flags[1], 16) & (1 << 17))
                if control := re.search(rb"\bCR0=([0-9a-f]+).*\bCR2=([0-9a-f]+)", line, re.I):
                    cr0, cr2 = (int(field, 16) for field in control.groups())
                    if not candidate.pop("v86") and cr0 & 1:
                        candidate.update(cr0=cr0, cs_eip=f"{candidate['cs']:04x}:{candidate['eip']:08x}")
                        if candidate["vector"] == 0x0e:
                            candidate["cr2"] = cr2
                        summary["first_protected_mode_exception"] = candidate
                    candidate = None
        size = raw.tell()
        if size > limit:
            raw.seek(size - limit)
            tail = raw.read()
    if size > limit:
        path.write_bytes(tail)
    summary["last_cpu_reset"] = b"".join(reset).decode("ascii", errors="replace") or None
    summary["exception_counts"] = dict(sorted(counts.items()))
    return summary


def final_memory(g, registers, read=None):
    """The stack around SS:SP and the first interrupt vectors, as words, at the end of a reading."""
    ss = re.search(r"\bSS\s*=\s*([0-9a-fA-F]{4})", registers)
    esp = re.search(r"\bESP=([0-9a-fA-F]{8})", registers)
    lines = []
    if ss and esp:
        at = ((int(ss[1], 16) << 4) + max(0, (int(esp[1], 16) & 0xFFFF) - 64)) & 0xFFFFF
        lines.append("stack from SS:SP-64 (0x%x)" % at)
        lines.append((read or monitor_read)(g, "xp/80xh 0x%x" % at))
    lines.append("vectors 00h to 3Fh")
    lines.append((read or monitor_read)(g, "xp/128xw 0"))
    return "\n".join(lines) + "\n"


MEMORY_LINE = re.compile(r"^dos: memory for Windows: free XMS (\d+) KB, largest block (\d+) KB; needed (\d+) KB: "
                         r"Windows (\d+), its USB driver (\d+), margin (\d+): (enough|too little, no hand-over)", re.M)


def memory_figures(log):
    """Each start's line of the DOS driver on the memory it left Windows (record 0010, section 22.7)."""
    names = ("free XMS KB", "largest block KB", "needed KB", "for Windows KB", "for the VxD KB", "margin KB")
    return [dict(zip(names, map(int, line[:6])), enough=line[6] == "enough") for line in MEMORY_LINE.findall(log)]


def memory_verdict(log):
    """Whether the last start had enough. None without a line."""
    figures = memory_figures(log)
    return figures[-1]["enough"] if figures else None


def driver_times(log):
    """The diagnostic VxD's own figures (record 0010, section 22.7), None where it wrote none. The timer's
    largest count is a floor of its period, not the period; a pass and a section with interrupts off are this driver's own."""
    clock = re.findall(r"USB clock ([0-9A-F]{8}) counter ([0-9A-F]{8}) passes ([0-9A-F]{8}) in ms ([0-9A-F]{8})"
                       r" longest gap ([0-9A-F]{8})", log)
    times = re.findall(r"USB times: timer counts ([0-9A-F]{8}) pass us ([0-9A-F]{8})"
                       r" interrupts off us ([0-9A-F]{8})", log)
    if not clock or not times:
        return None
    kind, counter, passes, span, gap = (int(n, 16) for n in clock[-1])
    timer, longest, off = (int(n, 16) for n in times[-1])
    return {"clock": "Get_System_Time" if kind else "VTD_Get_Real_Time", "counter ticks a millisecond": counter,
            "pump passes": passes, "over ms": span, "longest gap between passes ms": gap,
            "largest timer count seen ms": round(timer / 1193.182, 2), "longest pump pass us": longest,
            "longest section with interrupts off us": off}


def processor_counter(g):
    """Whether the processor QEMU runs has a time stamp counter (CPUID 1, EDX bit 4), asked of QEMU itself."""
    try:
        path = g.q.cmd("query-cpus-fast")[0]["qom-path"]
        return g.q.cmd("qom-get", path=path, property="tsc")
    except (RuntimeError, OSError, EOFError):
        return None


def counter_verdict(stated, log):
    """(checks, record) of a 486 reading: how it knows that there is no time stamp counter. QEMU's answer
    is of its processor model; the Windows driver's own figure, from inside the guest, is there only with
    a diagnostic image that reached its stop."""
    taken = [int(n, 16) for n in re.findall(r"USB clock [0-9A-F]{8} counter ([0-9A-F]{8})", log)]
    checks = {"no time stamp counter in QEMU's processor": stated is False}
    if taken:
        checks["the Windows driver found no time stamp counter"] = not any(taken)
    return checks, {"QEMU's processor has one": stated,
                    "counter ticks a millisecond in the Windows driver's log": taken or "not logged"}


def monitor_read(g, command):
    try:
        return g.hmp(command)
    except (RuntimeError, OSError, EOFError) as exc:
        return str(exc)


def register_sample(raw):
    fields = {name.lower(): int(value, 16) for name, value in re.findall(
        r"\b(EIP|EFL|CR[023]|CS|SS|DS)\s*=\s*([0-9a-fA-F]+)\b", raw)}
    for name, label in (("gdtr", "GDT"), ("idtr", "IDT")):
        match = re.search(rf"\b{label}=\s*([0-9a-fA-F]+)\s+([0-9a-fA-F]+)", raw)
        if match:
            fields[name] = dict(base=int(match[1], 16), limit=int(match[2], 16))
    if "efl" in fields:
        fields["eflags"] = fields.pop("efl")
    if "cr0" in fields:
        fields["protected_mode"] = bool(fields["cr0"] & 1) and not bool(fields.get("eflags", 0) & (1 << 17))
    if "cs" in fields and "eip" in fields:
        fields["cs_eip"] = f"{fields['cs']:04x}:{fields['eip']:08x}"
    return fields


def segment_descriptors(g, first, registers):
    if not first.get("protected_mode"):
        return {}
    result = {}
    for name in ("cs", "ss", "ds"):
        if name not in first:
            continue
        selector = first[name]
        offset = selector & ~7
        table = "LDT" if selector & 4 else "GDT"
        bounds = first.get("gdtr")
        if table == "LDT":
            # The hidden LDTR cache reports the LDT's linear base and limit.
            match = re.search(r"\bLDT=\s*[0-9a-fA-F]+\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)", registers)
            bounds = dict(base=int(match[1], 16), limit=int(match[2], 16)) if match else None
        entry = result[name] = dict(selector=selector, table=table)
        if not selector & ~3:
            entry["error"] = "null selector"
        elif bounds is None or offset + 7 > bounds["limit"]:
            entry["error"] = "descriptor table missing or selector out of bounds"
        else:
            address = bounds["base"] + offset
            command = "x" if first["cr0"] & (1 << 31) else "xp"
            entry.update(address=address, bytes=monitor_read(g, f"{command}/8xb 0x{address:x}"))
    return result


def sample_pm(g, trigger, marker):
    start = time.monotonic()
    samples = []
    descriptors = {}
    for index in range(5):
        if index:
            time.sleep(max(0, start + index * 0.3 - time.monotonic()))
        elapsed = time.monotonic() - start
        raw = monitor_read(g, "info registers")
        parsed = register_sample(raw)
        samples.append(dict(seconds=round(elapsed, 3), registers=raw, **parsed))
        if index == 0:
            descriptors = segment_descriptors(g, parsed, raw)
    name = "pm-registers.json"
    path = Path(g.dir, name)
    readings = dict(trigger=trigger, marker=marker, samples=samples, descriptors=descriptors)
    path.write_text(json.dumps(readings, indent=1) + "\n", encoding="ascii")
    g.r["pm_registers"] = name


def wait_windows(g, mark):
    """Capture once at a stalled checkpoint while keeping the startup allowance."""
    deadline = time.monotonic() + STARTUP_WAIT
    newest = None
    sampled = False
    changed = time.monotonic()
    while True:
        now = time.monotonic()
        markers = list(TRACE_MARKERS.finditer(g.log()[mark:]))
        if markers:
            last = markers[-1]
            if (last.start(), last.group()) != newest:
                newest = (last.start(), last.group())
                changed = now
        stalled = newest and newest[1][-1] not in "cr" and now - changed >= 2
        if not sampled and (now >= deadline or stalled):
            sample_pm(g, "startup wait expired" if now >= deadline else "VxD marker stalled",
                      newest[1] if newest else None)
            sampled = True
        if time.monotonic() >= deadline:
            break
        time.sleep(0.1)


def diagnostics(g, label, blocks, delta):
    """Save HMP readings and a screen before the rig can disturb a hung VMM."""
    folder = Path(g.dir)
    registers = {command: monitor_read(g, command) for command in ("info registers", "info cpus")}
    memory = {}
    for at in sorted(blocks):
        # HMP xp uses guest physical addresses even when VMM enables paging.
        for name, address in (("SIS", at - delta), ("RDHO", at)):
            key = "%s at 0x%x" % (name, address)
            memory[key] = monitor_read(g, "xp/64xb 0x%x" % address)
    screenshot = label + ".png"
    tail = label + "-e9-tail.txt"
    (folder / tail).write_text("\n".join(g.log().splitlines()[-80:]) + "\n", encoding="ascii", errors="replace")
    try:
        g.q.cmd("screendump", filename=str(folder / screenshot), format="png")
    except (RuntimeError, OSError, EOFError) as exc:
        screenshot = {"error": str(exc)}

    for suffix, readings in (("registers", registers), ("block", memory)):
        (folder / (label + "-" + suffix + ".json")).write_text(
            json.dumps(readings, indent=1) + "\n", encoding="ascii")
    return dict(timeout_registers=registers, timeout_block=memory,
                timeout_screenshot=screenshot, timeout_e9_tail=tail)


def started(a, autoexec):
    """AUTOEXEC.BAT, with SMARTDRV ahead of the prompt where --smartdrv asks for it."""
    if not getattr(a, "smartdrv", False):
        return autoexec
    return autoexec.replace("ECHO " + H.MARK, "C:\\DOS\\SMARTDRV.EXE\r\nECHO " + H.MARK)


def hold_of(a):
    return {**HOLDS, **P.HOLDS, **B.HOLDS, **S.HOLDS, **READING_HOLDS}.get(getattr(a, "reading", None))


def prepare_guest(g, shell, core, vxd, name):
    a = g.a
    H.make_disk(a.base, g.disk, a.qemu)
    windows_base = getattr(a, "windows_base", None)
    windows_files = {}
    if windows_base:
        source = H.PyFatFS(windows_base, offset=H.part_offset(windows_base), read_only=True)
        try:
            windows_files = {path: source.readbytes(path) for path in source.walk.files("/WINDOWS")}
        finally:
            source.close()
    ini_data = windows_files.get("/WINDOWS/WIN.INI") if windows_base else H.get_file(g.disk, "/WINDOWS/WIN.INI")
    ini = ini_data.decode("cp437")
    ini = R.ini_set(ini, "windows", "run", r"C:\RDCU\G7PROG.EXE")
    ini = R.ini_set(ini, "windows", "load", "")
    system = getattr(a, "dos", "msdos622")
    config = H.config_sys(system, getattr(a, "mem", "raw"), driver=not a.no_driver)
    if not a.no_driver:
        config = config.replace("RDCUDOS.SYS", "RDCUDOS.SYS " + a.switches)
    if getattr(a, "reading", None) == "pair-nest":     # hardware interrupts stay on the stack they find
        config = config.replace("FILES=30", "STACKS=0,0\r\nFILES=30")
    dos_files = H.SYSTEMS[system]
    files = {"/" + dos_files["config"]: config.encode("ascii"),
             "/" + dos_files["autoexec"]: started(a, H.autoexec(system)).encode("ascii"),
             "/WINDOWS/WIN.INI": ini.encode("cp437"),
             "/RDCU/G7PROG.EXE": Path(a.probe).read_bytes(),
             WITNESS: b""}  # A marker inherited from the base proves nothing about this start.
    if not a.no_driver:
        files["/RDCU/RDCUDOS.SYS"] = shell
        files["/RDCU/RDCUCORE.BIN"] = core
    if name is not None:
        # The SIS points beside RDCUDOS.SYS.
        for folder in ("/WINDOWS/SYSTEM/", "/RDCU/"):
            files[folder + name] = vxd
    if getattr(a, "reading", None) in INPUT_READINGS:
        system_ini = H.get_file(g.disk, SYSTEM_INI).decode("cp437")
        system_ini = R.ini_set(system_ini, "boot", "mouse.drv", "rdcumous.drv")
        files[SYSTEM_INI] = system_ini.encode("cp437")
        files["/WINDOWS/SYSTEM/RDCUMOUS.DRV"] = mouse_driver(a).read_bytes()
    files.update({"/RDCU/" + name: data for name, data in getattr(a, "programs", {}).items()})
    if getattr(a, "reading", None) in (*BOX_READINGS, "input-crit"):
        files["/WINDOWS/WIN.INI"] = R.ini_set(
            ini, "windows", "run", r"C:\RDCU\G7PROG.EXE C:\RDCU\LEG.BAT").encode("cp437")
        files.update(crit_files() if a.reading == "input-crit" else box_files())
    if getattr(a, "reading", None) == "input-callback":
        files["/RDCU/LOCAL.BIN"] = callback_file()
    if getattr(a, "reading", None) in B.READINGS:
        files.update(B.guest_files(sys.modules[__name__]))
    hold = hold_of(a)
    if hold:
        files["/RDCU/HOLD.COM"] = (bytes.fromhex("b840008ec026c606f000") + bytes((hold,))
                                   + bytes.fromhex("cd20"))
    if getattr(a, "reading", None) in ("input-ini-off", "input-ini-on"):
        value = 0 if a.reading == "input-ini-off" else 30 if a.version == 30 else 31
        files["/RDCU/RDCUSBD.INI"] = b"[RdcUsb]\r\nRdcUsbDosWinVxd=%d\r\n" % value
    if getattr(a, "reading", None) in DISK_READINGS:
        two = a.reading == "disk-two"
        ini = R.ini_set(ini, "windows", "run", ("D:" if a.reading == "disk-start" else r"C:\RDCU") +
                        r"\G7PROG.EXE C:\RDCU\LEG.BAT" + (r" C:\RDCU\LEG2.BAT" if two else "") +
                        (r" C:\RDCU\PAGEPROG.EXE" if a.reading in PAGING else ""))
        if two or a.reading == "disk-close":
            files["/WINDOWS/_DEFAULT.PIF"] = background_pif(H.get_file(g.disk, "/WINDOWS/_DEFAULT.PIF"))
        if a.reading in PAGING:
            system_ini = H.get_file(g.disk, SYSTEM_INI).decode("cp437")
            files[SYSTEM_INI] = R.ini_set(system_ini, "386Enh", "PagingFile",
                                          PAGING[a.reading] + r"\WIN386.SWP").encode("cp437")
        files["/WINDOWS/WIN.INI"] = ini.encode("cp437")
        if a.reading == "disk-paged-c":
            files["/SRC.BIN"] = disk_data(1)
        files.update(disk_files(a.reading in LONG_COPY, two, {
            "disk-late": (r"C:\RDCU\MARKL.COM", "PAUSE", r"COPY /B %s\LATE.BIN C:\RDCU\LATE.BIN > NUL" % LATE_DRIVE,
                          r"COPY /B C:\RDCU\LOCAL.BIN %s\LATEOUT.BIN > NUL" % LATE_DRIVE),
            "disk-paged": (r"C:\RDCU\BOXT.COM P %U%",),
            "disk-paged-c": (r"C:\RDCU\BOXT.COM P %U%",),
            }.get(a.reading, ())))
        if a.reading == "disk-late":
            files["/RDCU/MARKL.COM"] = e9_program("LEG LATE")
        if a.reading in SMART:
            files["/RDCU/OWED.BIN"] = disk_data(5)      # no other file's bytes, as in disk_files
            files["/RDCU/OWEDW.BIN"] = disk_data(7)[:OWED_BYTES]
        if a.reading == "disk-bios":
            files["/RDCU/LEG.BAT"] = bios_leg()
            files["/RDCU/WINBIOS.BAT"] = WIN_BIOS
            files.update(("/RDCU/" + name, b"") for name in I13_FILES)      # none that the base brought along
    if getattr(a, "reading", None) in CD_READINGS:
        files.update(cd_files(a, config, started(a, H.autoexec(system)), ini))
        if a.reading in ("disk-cd-two", "disk-cd-close"):
            files["/WINDOWS/_DEFAULT.PIF"] = background_pif(H.get_file(g.disk, "/WINDOWS/_DEFAULT.PIF"))
    if getattr(a, "reading", None) == "win":
        files["/WINDOWS/WIN.INI"] = R.ini_set(
            ini, "windows", "run", r"C:\RDCU\G7PROG.EXE C:\RDCU\LEG.BAT").encode("cp437")
        files.update(win_files())
    if getattr(a, "reading", None) in P.READINGS:
        files.update(P.guest_files(sys.modules[__name__], a, ini, H.get_file(g.disk, "/WINDOWS/_DEFAULT.PIF")))
    if getattr(a, "reading", None) in S.READINGS:
        changed, config = S.guest_files(sys.modules[__name__], a, ini, config, name, vxd,
                                        identity(shell, int.from_bytes(core[44:48], "little"))[1][4:], H.get_file(g.disk, SYSTEM_INI))
        files.update(changed)
        files["/" + dos_files["config"]] = config.encode("ascii")
        if a.reading == "start-foreign":
            g.ob["the driver's file as changed, by SHA-256"] = hashlib.sha256(changed["/RDCU/" + name]).hexdigest()
        g.driver_files = {"RDCUDOS.SYS": shell, "RDCUCORE.BIN": core, **({name: vxd} if name else {})}
    removed = [path for path, data in files.items() if data is None]
    given = {path: data for path, data in files.items() if data is not None}
    if a.leg == "W2D":
        given[SYSTEM_INI] = files[SYSTEM_INI] = direct_vxd(H.get_file(g.disk, SYSTEM_INI), name)
    if windows_base:
        directories = set()
        for path in windows_files:
            parts = path.split("/")
            directories.update("/".join(parts[:i]) for i in range(2, len(parts)))
        H.put_files(g.disk, {**windows_files, **given}, overlay_dirs=sorted(directories))
    else:
        H.put_files(g.disk, given, **({"remove": removed} if removed else {}))
    g.r["config"] = config.splitlines()
    if name is not None:
        g.ck["matching VxD copies in SYSTEM and beside DOS driver"] = all(
            H.get_file(g.disk, folder + name) == files[folder + name] for folder in ("/WINDOWS/SYSTEM/", "/RDCU/"))
    if a.leg == "W2D":
        g.ck["direct VxD entry written on the overlay"] = H.get_file(g.disk, SYSTEM_INI) == files[SYSTEM_INI]


def copy_windows_to_stick(disk, stick):
    """Keep the loader's supporting files at the same relative paths on USB."""
    source = H.PyFatFS(disk, offset=H.part_offset(disk), read_only=True)
    try:
        target = H.PyFatFS(stick, offset=H.part_offset(stick))
        try:
            for path in source.walk.files("/WINDOWS"):
                target.makedirs(path.rsplit("/", 1)[0], recreate=True)
                target.writebytes(path, source.readbytes(path))
            for path in BOOT_LOADER:
                if target.readbytes(path) != source.readbytes(path):
                    raise ValueError("USB loader copy differs from the IDE copy: " + path)
        finally:
            target.close()
    finally:
        source.close()


def check_reading(reading, version, before, during, after, log):
    stops = len(re.findall(STOP, log))
    starts = len(re.findall(RESTART, log))
    checks = {}
    if reading in ("win", "both", "loader-served"):
        checks["no DOS controller stop or restart"] = (
            stops == starts == 0 and APM_CALL not in log and not re.search(R.HO_TAKE, log))
    else:
        checks["one DOS controller stop and fresh restart"] = (
            stops == starts == 1 and bool(re.search(R.HO_TAKE, log))
            and re.search(STOP, log).start() < re.search(RESTART, log).start())
    if reading in ("win", "both"):
        checks["no DOS PCI configuration data writes"] = PCI_WRITE not in log
    if reading == "both":
        checks["no DOS probe, banner or hand-over hook"] = all(
            marker not in log for marker in ("HO19 ", H.BANNER4, "RDCUWIN: "))
        # DOS can leave the discarded INIT image in conventional memory.
        checks["no live RDHO offer"] = all(
            revoked(block) for blocks in (before, during, after) for block in blocks.values())
        return checks

    if reading in ("novxd", "loader-served"):
        unoffered = never_offered if reading == "loader-served" else revoked
        checks["the resident block stayed revoked"] = bool(before) and all(
            unoffered(blocks.get(at)) for at in before for blocks in (before, during, after))
        checks["no SIS offered"] = "1605h return SIS returned" not in log
        if reading == "loader-served":
            checks["1605h refused for the served loader drive"] = (
                "shell: " + LOADER_REFUSAL in log and "1605h return refused CX=0001" in log
                and not re.search(R.HO_GIVE, log) and not re.search(LETTER, log))
        else:
            checks["1605h used the compatibility path"] = "1605h return stopped CX=0000" in log
        return checks

    checks.update(check_live(before, during, after, version))
    checks["1605h returned a SIS"] = "1605h return SIS returned CX=0000" in log
    if reading == "win":
        # From DOS's return on, the letters are the enhanced mode driver's.
        start, end = log.find("1605h return SIS returned"), log.find("1606h entry")
        checks["the stick had a DOS letter from Windows"] = (
            0 <= start < end and re.search(LETTER, log[start:end]) is not None)
        checks["DOS input hooks off at INIT and 1606h"] = (
            log.count(INPUT_OFF) == 2 and "HO19 INPUT ON" not in log
            and log.index(INPUT_OFF) < log.find("1605h entry")
            < log.find("1606h entry") < log.rindex(INPUT_OFF))
    return checks


def pool_pages(g, startup, base):
    """(physical address by the PC's own page tables, first dword) of each page of the pool: the
    addresses under the place the VxD mapped it to, and what physical memory holds at base."""
    line = re.findall(r"^RDMAP ([0-9A-F]{8})\r?$", startup, re.M)
    if len(line) != 1 or not base:
        return []
    path = Path(g.dir, "pool.mem")
    g.q.cmd("stop")
    try:
        where = [P.physical(g, int(line[0], 16) + at) for at in range(0, TRANSFER_DMA, PAGE_BYTES)]
        g.q.cmd("pmemsave", val=base, size=TRANSFER_DMA, filename=str(path))
    finally:
        g.q.cmd("cont")
    memory = path.read_bytes()
    path.unlink()
    return [(at, *struct.unpack_from("<I", memory, PAGE_BYTES * n)) for n, at in enumerate(where)]


def register_windows(g, startup):
    """(offered address, length, physical address of each page of it) of each register window, by the
    PC's own page tables at the place the VxD mapped it to."""
    found = re.findall(r"^RDWIN AT ([0-9A-F]{8})\r?\nRDWIN OF ([0-9A-F]{8})\r?\nRDWIN LEN ([0-9A-F]{8})\r?$", startup, re.M)
    g.q.cmd("stop")
    try:
        return [(int(phys, 16), int(size, 16), [P.physical(g, int(at, 16) + page) for page in
                                                range(0, int(size, 16), PAGE_BYTES)]) for at, phys, size in found]
    finally:
        g.q.cmd("cont")


def windows_verdict(windows, functions):
    """Each controller with a register window in memory has it mapped, page by page, where its base
    register is. A UHCI has ports and none."""
    return sorted(phys for phys, _, _ in windows) == sorted(row["bars"][0] & ~15 for row in functions if row["kind"]) and all(
        size >= 256 and pages and pages == [phys + PAGE_BYTES * n for n in range(len(pages))] for phys, size, pages in windows)


def pool_verdict(pages, base):
    """DOS wrote a mark through the XMS handle into each page, before Windows: the page's physical
    address and the same few low bits (src/dos/rdcuwin.inc). While the offer is only Prepared
    nothing else is written there, so physical memory still shows them."""
    whole = len(pages) == TRANSFER_DMA // PAGE_BYTES
    return {"each page of the pool is mapped to the physical page that DOS locked": whole and all(
                at == base + PAGE_BYTES * n for n, (at, _) in enumerate(pages)),
            "each of those pages holds the mark DOS wrote through the XMS handle": whole and
                0 <= pages[0][1] - base < PAGE_BYTES and all(
                mark == pages[0][1] + PAGE_BYTES * n for n, (_, mark) in enumerate(pages))}


CLOCK_STALL = 200               # ms, src/vxd/rdcuvxd.c at hold 7


def clock_verdict(startup, version):
    """The VxD's clock with no controller started: the kind it chose, Get_System_Time (1) on Windows
    3.0 and VTD_Get_Real_Time (0) on 3.1x, and that it went on by a stall's length in the stall."""
    figures = [re.findall(r"^RDCU TEST CLOCK %s ([0-9A-F]{8})\r?$" % name, startup, re.M) for name in ("KIND", "MS")]
    kinds, spans = ([int(value, 16) for value in found] for found in figures)
    # A timer tick of 55 ms either way, and what a busy PC adds.
    return kinds == [1 if version == 30 else 0] and len(spans) == 1 and CLOCK_STALL - 60 <= spans[0] <= 10 * CLOCK_STALL


SERVED_RAM = 16                 # MB: with any one controller and either Windows the driver has enough


def clock_refused(startup, version):
    """Windows 3.0's clock can fail the driver's check at one start and pass it at the next
    (src/vxd/rdcuvxfr.c): a decline that says so is right with any memory."""
    return version == 30 and "RDCU CLOCK CHECK FAILED" in startup


def must_serve(a):
    """Nothing may be declined here for want of memory: HIMEM alone, no larger pool of the DOS driver's
    and no cache. With another set-up the memory left may fall short, and declining is as right."""
    return a.ram >= SERVED_RAM and a.mem == "raw" and a.pool is None and not a.smartdrv


def transfer_outcome(startup, during, version):
    """"prepared": the VxD took the offer. "declined": DOS made none for want of memory, or the
    VxD refused it. None: neither."""
    if any(accepted_offer(block, version, offer_phase(version)) for block in during.values()):
        return "prepared"
    offers = [block for block in during.values() if block["generation"]]
    if re.search(R.HO_GIVE, startup) and (declined(during) or not offers and memory_verdict(startup) is False):
        return "declined"
    return None


def declined_cycle(startup, exit_log, after):
    """A declined start leaves DOS as it was: no memory kept, the controller started again."""
    log = startup + exit_log
    locks, frees = (re.findall(line, log, re.M) for line in (TRANSFER_LOCK, TRANSFER_FREE))
    entry, restarted = exit_log.find(TRANSFER_RESTART), re.search(RESTART, exit_log)
    return {"the XMS block taken for Windows was freed": [lock[2] for lock in locks] == frees,
            "no offer is left": bool(after) and all(not block["generation"] and not block["dma_bytes"]
                                                    for block in after.values()),
            "DOS started its controller after 1606h": 0 <= entry and bool(restarted) and entry < restarted.start()}


def transfer_cycle(before, during, after, version, ram, startup, exit_log):
    leg = "W3" if version == 30 else "W1"
    checks = check_transfer(before, during, after, leg)
    live = [(at, block) for at, block in during.items()
            if accepted_offer(block, version, offer_phase(version))]
    at, block = live[0] if len(live) == 1 else (None, {})
    locks = list(re.finditer(TRANSFER_LOCK, startup, re.M))
    pools = list(re.finditer(TRANSFER_POOL, startup, re.M))
    publications = list(re.finditer(TRANSFER_PUBLICATION, startup, re.M))
    frees = list(re.finditer(TRANSFER_FREE, exit_log, re.M))
    raw, reserved, handle = map(int, locks[0].groups()) if len(locks) == 1 else (0, 0, 0)
    contiguous, heap, base, size = (tuple(int(value, 16) for value in pools[0].groups())
                                     if len(pools) == 1 else (0, 0, 0, 0))
    stopped = re.search(R.HO_GIVE, startup)
    restart_entry = re.search(r"^" + TRANSFER_RESTART + r"\r?$", exit_log, re.M)
    restarted = re.search(RESTART, exit_log)
    checks["one lock and RDHO record before exit"] = (
        len(locks) == len(pools) == 1 and bool(stopped)
        and locks[0].start() < stopped.start() < pools[0].start()
        and not re.search(TRANSFER_FREE, startup, re.M)
        and len(re.findall(r"^RDHO\b", startup, re.M)) == 1
        and not re.search(r"^RDHO\b", exit_log, re.M))
    checks["DMA publication confirmed after the RDHO record"] = (
        len(pools) == len(publications) == 1 and pools[0].end() < publications[0].start()
        and not re.search(TRANSFER_PUBLICATION, exit_log, re.M))
    checks["observed contiguous grant is in bounds"] = 0 < contiguous <= min(4096, ram * 256)
    xhci = sum(row["kind"] == 3 and block.get("eligible", 0) >> at & 1
               for at, row in enumerate(block.get("pci", ())))
    # below 8 MB, Windows cannot have the 4 MB free that a larger one asks for
    checks["fixed heap pages"] = heap - TRANSFER_HEAP * xhci in (TRANSFER_HEAPS if ram >= 8 else (TRANSFER_HEAP,))
    checks["aligned XMS range matches offer and lies inside DOS lock"] = (
        size == block.get("dma_bytes") == TRANSFER_DMA and base == block.get("dma_phys")
        and raw >= 0x100000 and reserved == TRANSFER_DMA + PAGE_BYTES and handle > 0
        and base == (raw + PAGE_BYTES - 1) // PAGE_BYTES * PAGE_BYTES
        and base + size <= raw + reserved <= ram * 1024 * 1024)
    checks["same XMS handle freed before DOS controller restart"] = (
        len(frees) == 1 and handle > 0 and int(frees[0][1]) == handle and bool(restart_entry) and bool(restarted)
        and frees[0].start() < restart_entry.start() < restarted.start()
        and not re.search(TRANSFER_LOCK, exit_log, re.M)
        and all(not after.get(at, {}).get(key, -1) for key in ("dma_phys", "dma_bytes")))
    return checks, dict(contiguous_pages=contiguous, heap_pages=heap, xms_base=base, xms_bytes=size,
                        locked_base=raw, reserved_bytes=reserved, xms_handle=handle,
                        generation=block.get("generation"))


def transfer_writes(trace, controller):
    """Read controller events and E9 boundaries in their recorded order. A declined start has
    the same two boundaries, and no write between them either."""
    counts, outside = [], [0]
    current = None
    e9 = bytearray()
    for line in trace:
        line = TRACE_TIMESTAMP.sub("", line, count=1)
        event = line.split(None, 1)
        kind = TRANSFER_WRITE_EVENTS.get(event[0]) if event else None
        if kind:
            if current is not None:
                current[kind] += 1
            elif kind == controller:
                outside[-1] += 1
            continue
        byte = TRANSFER_E9.match(line)
        if not byte:
            continue
        value = int(byte[1], 16)
        if value != 10:
            e9.append(value)
            continue
        message = e9.rstrip(b"\r")
        e9.clear()
        if message.endswith(R.HO_GIVE.encode("ascii")):
            if current is not None:
                return False, counts
            current = dict(uhci=0, ohci=0)
        elif message.endswith(TRANSFER_RESTART.encode("ascii")):
            if current is None:
                return False, counts
            counts.append(current)
            current = None
            outside.append(0)
    # Writes on the selected controller outside the windows prove its trace is live.
    valid = current is None and len(counts) == 2 and all(outside)
    return valid, counts


def record_transfer_writes(g):
    try:
        with (Path(g.dir) / "kbc.trace").open(encoding="ascii", errors="replace") as trace:
            valid, counts = transfer_writes(trace, g.a.hc)
    except FileNotFoundError:
        valid, counts = False, []
    g.ob["controller register writes between hand-over and restart"] = counts
    g.ck["controller trace captured both hand-overs and restarts"] = valid
    for cycle in (1, 2):
        g.ck[f"WIN {cycle} zero controller register writes before restart"] = (
            valid and not any(counts[cycle - 1].values()))


def quiet_usb_window(events, start, end):
    # A quiet window needs a live capture on both sides.
    return (any(stamp < start for stamp, _ in events)
            and any(stamp >= end for stamp, _ in events)
            and not any(start <= stamp < end for stamp, _ in events))


def record_witness_keyboard(g):
    label = "WIN 1 witness cleared: no key event from a USB keyboard"
    if "witness keyboard window" not in g.ob:
        return
    try:
        events = H.key_reports(Path(g.dir, "kbd.pcap"))
    except (OSError, ValueError) as exc:
        H.keyboard_check_not_run(g.r, label, str(exc))
    else:
        g.ck[label] = quiet_usb_window(events, *g.ob["witness keyboard window"])


def program_manager_marks(a):
    marks = {"PROGMAN ENHANCED 3.0" if a.version == 30 else "PROGMAN ENHANCED 3.10"}
    if a.windows == "wfw311":
        marks.add("PROGMAN ENHANCED 3.11")
    return marks


def witness_checks(a, mark):
    """What G7PROG.EXE left: Program Manager's version, then the file Windows ran the probe from.
    WIN.INI's run= starts each of its words by itself, so that a DOS box beside the probe shows
    nothing about the drive the probe is on: its own path does."""
    lines = (mark or b"").decode("ascii", errors="replace").splitlines()
    checks = {"Program Manager reached in the selected enhanced mode":
              1 <= len(lines) <= 2 and lines[0] in program_manager_marks(a)}
    drive = {"disk-start": "D:", "disk-cd": CD_LETTER}.get(a.reading)
    if drive:
        checks["Windows ran the probe from " + drive] = (
            [line.upper() for line in lines[1:]] == ["FROM %s\\G7PROG.EXE" % drive])
    return checks


def read_transfer(g, match, delta, usb, port):
    if not g.boot(timeout=90):
        return
    letters = R.plug_stick(g, "st1", "sd1", port)
    g.ck["USB storage has one DOS letter before Windows"] = len(letters) == 1
    if len(letters) != 1:
        g.r.update(diagnostics(g, "storage-timeout", (), delta))
        return
    command = f"TYPE {letters[0]}:\\STICK.TXT"
    if not g.cmd(usb, command, [STICK_TEXT], "USB keyboard and stick before Windows", usb=True):
        return
    g.ob["transfer demand"] = []
    for cycle in (1, 2):
        label = f"WIN {cycle}"
        before = capture(g, label + " before", match)
        functions = pci_functions(g)
        g.type(None, "C:\\RDCU\\HOLD.COM\n")
        time.sleep(1)
        log = g.log()
        mark = len(log)
        stops = len(re.findall(R.HO_GIVE, log))
        starts = len(re.findall(RESTART, log))
        g.type(None, "CLS\n")
        time.sleep(1)
        g.type(None, "C:\\WINDOWS\\WIN /3\n")
        stopped = g.wait_log(R.HO_GIVE, stops + 1, 120)
        g.ck[label + " stopped DOS USB"] = stopped
        if not stopped:
            g.r.update(diagnostics(g, label + " handover-timeout", before, delta))
            return
        wait_windows(g, mark)
        during = capture(g, label + " inside Windows", match)
        startup = g.log()[mark:]
        outcome = g.ob[label + " outcome"] = transfer_outcome(startup, during, g.a.version)
        g.ck[label + " the driver took the offer or declined"] = outcome is not None
        if must_serve(g.a):
            g.ck[label + " a PC with this much memory is served, or its clock was refused"] = (
                outcome == "prepared" or clock_refused(startup, g.a.version))
        if outcome == "prepared":
            g.ck[label + " the offer's table is the PC's USB controllers, released by DOS"] = inventory_verdict(
                during, functions, 1)
            g.ck[label + " the test hold kept the offer Prepared"] = (
                re.findall(HOLD_LINE % r"(\d)", startup, re.M) == [str(READING_HOLDS["transfer"])])
            g.ck[label + " the driver's clock is this Windows' and goes on"] = clock_verdict(startup, g.a.version)
            base = next(block["dma_phys"] for block in during.values()
                        if accepted_offer(block, g.a.version, offer_phase(g.a.version)))
            windows = g.ob[label + " register windows"] = register_windows(g, startup)
            g.ck[label + " each register window is mapped to its controller"] = windows_verdict(windows, functions)
            pages = pool_pages(g, startup, base)
            g.ck.update({label + " " + name: passed for name, passed in pool_verdict(pages, base).items()})
        if outcome is None:
            g.ob[label + " pre-exit DOS text"] = [row for row in g.text() if row.strip()]
            g.ob[label + " pre-exit diagnostics"] = diagnostics(
                g, label + " offer-not-observed", before.keys() | during.keys(), delta)
            if g.prompt_back(g.ob[label + " pre-exit DOS text"]):
                # The loader already returned. Exit keystrokes cannot close Windows.
                g.ob[label + " loader returned before Windows exit"] = True
                g.ck[label + " returned to DOS"] = False
                return
        exit_mark = mark + len(startup)
        g.press(None, "alt", "f4")
        time.sleep(3)
        g.press(None, "ret")
        # After a declined start DOS's words follow the prompt.
        back = (wait_prompt_and_words if outcome == "declined" else wait_prompt)(g, R.HO_TAKE, exit_mark)
        g.ck[label + " returned to DOS"] = back
        if not back:
            g.r.update(diagnostics(g, label + " exit-timeout", before.keys() | during.keys(), delta))
            return
        g.ck[label + " DOS controller restarted"] = g.wait_log(RESTART, starts + 1, 40)
        after = capture(g, label + " after", match)
        if outcome == "declined":
            checks, figures = declined_cycle(startup, g.log()[exit_mark:], after), dict(generation=None)
        else:
            checks, figures = transfer_cycle(before, during, after, g.a.version, g.a.ram,
                                            startup, g.log()[exit_mark:])
        g.ck.update({label + " " + key: value for key, value in checks.items()})
        figures["start"] = cycle
        g.ob["transfer demand"].append(figures)
        g.ob[label + " DOS stop and restart log"] = R.ho_lines(g, mark)
        if cycle == 1:
            # Read the first marker in DOS before clearing it for the second start.
            g.cmd(None, "TYPE " + WITNESS_DOS, [], label + " witness command")
            rows = g.text()
            g.ck[label + " Program Manager witness"] = any(
                row.strip() in program_manager_marks(g.a) for row in rows)
            clear_start = time.time_ns() // 1000
            g.type(None, "DEL " + WITNESS_DOS + "\n")
            if not g.cmd(None, "IF NOT EXIST " + WITNESS_DOS + " ECHO WITNESS.CLEARED",
                         ["WITNESS.CLEARED"], label + " witness cleared"):
                return
            g.ob["witness keyboard window"] = (clear_start, time.time_ns() // 1000)
            g.ck["second WIN attempted"] = False
        else:
            g.ck["second WIN attempted"] = True
            if outcome == "prepared":
                g.ck["fresh offer generation on second WIN"] = (
                    bool(figures["generation"])
                    and figures["generation"] != g.ob["transfer demand"][0]["generation"])
        g.cmd(usb, command, [STICK_TEXT], label + " USB keyboard and stick after Windows", usb=True)
    g.ending()


MOTION = ((60, 40), (60, 40), (-90, 30))        # of usb_motion, in counts of the mouse


def pointer_path(boxes):
    """Whether the three changed areas are one pointer's way through MOTION. Each area runs from
    the pointer's place before the step to the one after it, and the pointer's own size past
    that. Windows moves it one to four times the counts, each step from where the last ended."""
    if len(boxes) != 3 or not all(boxes):
        return False
    one, two, three = boxes
    wide, high = one[2] - two[0], one[3] - two[1]       # the pointer at its second place
    if not (6 <= wide <= 40 and 6 <= high <= 40):
        return False
    places = [one[:2], two[:2], (two[2] - wide, two[3] - high), (three[0], three[3] - high)]
    if abs(three[2] - two[2]) > 2 or abs(three[1] - places[2][1]) > 2:
        return False
    return all(abs(count) <= (after - before) * (1 if count > 0 else -1) <= 4 * abs(count)
               for step, start, end in zip(MOTION, places, places[1:])
               for count, before, after in zip(step, start, end))


def put_bytes(g):
    """The bytes put into the keyboard controller as from its keyboard or mouse (commands D2h and
    D3h): how the DOS driver gives keys, and what the driver in Windows must not do."""
    return sum(map(len, g.trace()[:2]))


POINTER = 12, 20                # the size of Windows' arrow


def cursor_box(before, after, place=None):
    """The bounding box of the pixels that differ between two binary PPM screens; place: only
    where the arrow is drawn for that place of the tablet, of 32767 each way."""
    def picture(path):
        data = path.read_bytes()
        head = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
        return int(head[1]), int(head[2]), data[head.end():]

    (width, height, one), (width2, height2, two) = picture(before), picture(after)
    if (width, height) != (width2, height2):
        return None
    row = 3 * width
    down, across = range(height), range(width)
    if place:
        left, top = (round(at * (size - 1) / 32767) for at, size in zip(place, (width, height)))
        down, across = down[top:top + POINTER[1]], across[left:left + POINTER[0]]
    rows = [y for y in down if one[y * row:(y + 1) * row] != two[y * row:(y + 1) * row]]
    columns = [x for x in across if any(
        one[y * row + 3 * x:y * row + 3 * x + 3] != two[y * row + 3 * x:y * row + 3 * x + 3] for y in rows)]
    return (columns[0], rows[0], columns[-1] + 1, rows[-1] + 1) if columns else None


def screen(g, name):
    for suffix in ("png", "ppm"):
        g.q.cmd("screendump", filename=str(Path(g.dir, f"{name}.{suffix}")), format=suffix)
    time.sleep(0.5)
    return Path(g.dir, name + ".ppm")


def read_input(g, match, delta, usb):
    """A USB mouse and keyboard inside enhanced mode, both ways out and in again. The normal and
    the probe images log nothing of their work, so their two readings go without those lines."""
    quiet = g.a.reading in TWO_STARTS
    if not g.boot(timeout=90):
        return
    for cycle in (1, 2):
        label = f"WIN {cycle}"
        mark = len(g.log())
        stops = len(re.findall(R.HO_GIVE, g.log()))
        starts = len(re.findall(RESTART, g.log()))
        before = capture(g, label + " before", match)
        if not g.cmd(usb, "ECHO USB.KEYS.%d" % cycle, ["USB.KEYS.%d" % cycle],
                     label + " USB keyboard in DOS before Windows", usb=True):
            return
        g.type(None, "CLS\n")
        time.sleep(1)
        g.type(None, "C:\\WINDOWS\\WIN /3\n")
        if not g.wait_log(R.HO_GIVE, stops + 1, 120):
            g.ck[label + " stopped DOS USB"] = False
            return
        wait_windows(g, mark)
        log = g.log()[mark:]
        if not quiet:
            for line in ("USB running in Windows", "USB controller started"):
                g.ck[f"{label} log: {line}"] = line in log
        during = capture(g, label + " inside Windows", match)
        g.ck[label + " offer is running"] = any(
            block["phase"] == 3 and block.get("tables match the offer")
            for block in during.values() if block["generation"])
        shots = [screen(g, f"win{cycle}-start")]
        ps2, put = ps2_events(g), put_bytes(g)
        boxes = usb_motion(g, label, cycle, shots)
        g.ck[label + " the pointer moved with the USB mouse, each way and as far"] = pointer_path(boxes)
        # Leave Windows with the USB keyboard alone.
        exit_mark = len(g.log())
        g.press(usb, "alt", "f4")
        time.sleep(3)
        shots.append(screen(g, f"win{cycle}-exit"))
        g.ck[label + " the USB keyboard opened the exit box"] = bool(cursor_box(shots[-2], shots[-1]))
        # QEMU gives these keys and this motion to the USB devices alone. The keyboard controller
        # could carry them only if the driver put them there. Any other access is Windows' own.
        g.ob[label + " PS/2 port accesses during USB input"] = ps2_events(g) - ps2
        g.ck[label + " no key or motion was put into the keyboard controller"] = put_bytes(g) == put
        g.press(usb, "ret")
        back = wait_prompt(g, R.HO_TAKE, exit_mark)
        if not back:
            g.ck[label + " returned to DOS by the USB keyboard"] = False
            g.press(None, "ret")
            if not wait_prompt(g, R.HO_TAKE, exit_mark):
                g.r.update(diagnostics(g, label + " exit-timeout", before.keys() | during.keys(), delta))
                return
        else:
            g.ck[label + " returned to DOS by the USB keyboard"] = True
        after = capture(g, label + " after", match)
        g.ob[label + " exit log"] = g.log()[exit_mark:].splitlines()[-40:]
        if not quiet:
            g.ck[label + " USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
            g.ck[label + " log has no failure, late pass or time-out"] = not re.search(
                r"cut off|did not start|ran out|served late", g.log()[mark:])
            g.ob[label + " driver times"] = driver_times(g.log()[exit_mark:])
            g.ck[label + " the longest gap, pass and interrupts-off span are recorded"] = (
                g.ob[label + " driver times"] is not None)
        g.ck[label + " DOS controller restarted"] = g.wait_log(RESTART, starts + 1, 40)
        if quiet and cycle == 1:
            # The marker of the first start, before it is cleared for the second.
            g.cmd(None, "TYPE " + WITNESS_DOS, [], label + " witness command")
            g.ck[label + " Program Manager witness"] = any(
                row.strip() in program_manager_marks(g.a) for row in g.text())
        if not g.cmd(usb, "ECHO USB.BACK.%d" % cycle, ["USB.BACK.%d" % cycle],
                     label + " USB keyboard in DOS after Windows", usb=True):
            return
        # DOS's driver puts the same keyboard's keys there, so the trace shows such bytes.
        g.ck[label + " the trace shows bytes put into the keyboard controller"] = put_bytes(g) > put
        if cycle == 1:
            g.type(None, "DEL " + WITNESS_DOS + "\n")
            g.cmd(None, "IF NOT EXIST " + WITNESS_DOS + " ECHO WITNESS.CLEARED", ["WITNESS.CLEARED"],
                  label + " witness cleared")
    if g.a.reading == "input-poison":
        checks, g.ob["probe lines"] = poison_verdict(g.log())
        g.ck.update(checks)
    elif quiet:
        g.ck["no probe line from the normal images"] = not re.search(PROBE_LINE, g.log(), re.M)
    g.ending()


# ---- input-poison: the second start (record 0010, section 20.9; docs/testing/enh-second-start.md).
PROBE_LINE = r"^RDCUVXD: ([ZF])((?: [0-9A-F]{8})+)\r?$"


def poison_verdict(log):
    """The probe's lines of two sessions: Z at each start and F at each exit."""
    events = [match[1] or ("give" if re.fullmatch(R.HO_GIVE, match[0]) else "take")
              for match in re.finditer("%s|%s|%s" % (PROBE_LINE, R.HO_GIVE, R.HO_TAKE), log, re.M)]
    lines = [(kind, [int(value, 16) for value in values.split()])
             for kind, values in re.findall(PROBE_LINE, log, re.M)]
    order = "Z at each start and F at each exit, inside Windows"
    checks = {order: events == ["give", "Z", "F", "take"] * 2 and [len(values) for _, values in lines] == [5, 1] * 2}
    names = ("the first start found no pattern", "nothing was left after the clear",
             "the same uninitialized data cleared and filled each time",
             "the file's data was read again at the second start")
    if not checks[order]:
        return {**checks, **dict.fromkeys(names, False)}, dict(events=events, lines=lines)
    (first, after1, size, stale1, kept1), (filled,), (left, after2, size2, stale2, kept2), (filled2,) = (
        values for _, values in lines)
    checks[names[0]] = first == 0 and stale1 == 0
    checks[names[1]] = after1 == after2 == kept1 == kept2 == 0      # kept: dwords that are not zero
    checks[names[2]] = size == size2 == filled == filled2 > 0 and left <= size
    checks[names[3]] = stale2 == 0
    # Whether the loader clears the memory is what the reading asks, so it is no pass or failure.
    return checks, dict(events=events, lines=lines, dwords=size, left_from_the_first_session=left)


def poison_selfcheck():
    def text(first=(0, 0, 0x812, 0, 0), left=(0x800, 0, 0x812, 0, 0), filled=0x812):
        def line(kind, *values):
            return "RDCUVXD: " + kind + "".join(" %08X" % value for value in values) + "\r\n"
        give = R.HO_GIVE + "\r\n"
        take = "shell: Windows ended: the USB controllers started afresh\r\n"
        return (give + line("Z", *first) + line("F", filled) + take +
                give + line("Z", *left) + line("F", filled) + take)

    checks, seen = poison_verdict(text())
    assert all(checks.values()) and seen["left_from_the_first_session"] == 0x800
    checks, seen = poison_verdict(text(left=(0, 0, 0x812, 0, 0)))
    assert all(checks.values()) and seen["left_from_the_first_session"] == 0
    for changed, name in (
            (text(first=(1, 0, 0x812, 0, 0)), "the first start found no pattern"),
            (text(left=(0x800, 1, 0x812, 0, 1)), "nothing was left after the clear"),
            # A clear too narrow: no whole pattern is left, but bytes of it are.
            (text(left=(0x800, 0, 0x812, 0, 0x812)), "nothing was left after the clear"),
            (text(first=(0, 0, 0x812, 0, 1)), "nothing was left after the clear"),
            (text(left=(0x800, 0, 0x811, 0, 0)), "the same uninitialized data cleared and filled each time"),
            (text(filled=0x811), "the same uninitialized data cleared and filled each time"),
            (text(left=(0x813, 0, 0x812, 0, 0)), "the same uninitialized data cleared and filled each time"),
            (text(left=(0x800, 0, 0x812, 1, 0)), "the file's data was read again at the second start")):
        assert [key for key, passed in poison_verdict(changed)[0].items() if not passed] == [name], changed
    good = text()
    # The images from before the last field cannot say what a narrow clear left.
    assert not any(poison_verdict(text((0, 0, 0x812, 0), (0x800, 0, 0x812, 0)))[0].values())
    fill = "RDCUVXD: F 00000812\r\n"
    for changed in ("", good.replace(fill, "", 1), good + fill, good.replace(" 00000812\r", "\r", 1),
                    good.replace(fill + "shell", "shell", 1).replace("afresh\r\n", "afresh\r\n" + fill, 1)):
        assert not any(poison_verdict(changed)[0].values()), changed


def ps2_events(g):
    try:
        with (Path(g.dir) / "kbc.trace").open("rb") as trace:
            return sum(b"pckbd_" in line for line in trace)
    except FileNotFoundError:
        return 0


def usb_motion(g, label, cycle, shots):
    """The same motion on QEMU's USB mouse, and the screen areas each step changed."""
    g.ob[label + " mouse"] = g.hmp("info mice")
    g.ck[label + " QEMU sends motion to the USB mouse"] = g.choose(QEMU_USB_MOUSE)
    for step, (x, y) in enumerate(MOTION):
        for _ in range(5):
            g.hmp("mouse_move %d %d" % (x // 5, y // 5))
            time.sleep(0.05)
        time.sleep(1)
        shots.append(screen(g, f"win{cycle}-move{step + 1}"))
    boxes = [cursor_box(a, b) for a, b in zip(shots, shots[1:])]
    g.ob[label + " changed screen areas"] = boxes
    return boxes


def disk_data(seed, times=1):
    """Bytes that repeat nowhere, so that a sector in the wrong place shows."""
    return random.Random(seed).randbytes(times * DISK_BYTES)


def e9_program(text):
    """A .COM that writes one line to port E9h."""
    code = bytes.fromhex("be0d01ac84c07404e6e9ebf7c3")       # si = 10Dh; lodsb; out; ret at zero
    return code + text.encode("ascii") + b"\r\n\0"


def background_pif(data):
    """_DEFAULT.PIF for DOS boxes in windows that run in the background and may be closed."""
    data = bytearray(data)
    at = 0x171
    while at != 0xFFFF:
        name = bytes(data[at:at + 16])
        following, start, _ = struct.unpack_from("<HHH", data, at + 16)
        if name.startswith(b"WINDOWS 386 3.0"):
            flags, = struct.unpack_from("<I", data, start + 16)
            struct.pack_into("<I", data, start + 16, flags & ~8 | 3)
            return bytes(data)
        at = following
    raise ValueError("_DEFAULT.PIF has no 386 enhanced section")


def disk_files(pull, two=False, first=()):
    """The batch file a DOS box runs in Windows. U names the stick, set before WIN. first: the
    lines a reading adds before the copies. The same work in plain DOS before it writes other bytes:
    Windows' file takes the same clusters, where a sector it did not write would else be right."""
    lines = (
        "@ECHO OFF", r"C:\RDCU\MARKS.COM", *first,
        r"COPY /B %U%\SRC.BIN C:\RDCU\IN.BIN > C:\RDCU\R1.TXT",
        r"C:\RDCU\MARKW.COM",
        r"COPY /B C:\RDCU\LOCAL.BIN %U%\OUT.BIN > C:\RDCU\R2.TXT", r"C:\RDCU\MARKC.COM",
        r"FC /B C:\RDCU\LOCAL.BIN %U%\OUT.BIN > C:\RDCU\R3.TXT",
        r"C:\RDCU\MARKD.COM", "EXIT")
    plain = ("@ECHO OFF", r"C:\RDCU\MARKS.COM", r"COPY /B %U%\SRC.BIN C:\RDCU\IN.BIN > NUL",
             r"C:\RDCU\MARKW.COM", r"COPY /B C:\RDCU\PLAIN.BIN %U%\OUT.BIN > NUL",
             r"C:\RDCU\MARKC.COM", r"FC /B C:\RDCU\PLAIN.BIN %U%\OUT.BIN > NUL",
             r"C:\RDCU\MARKD.COM", r"DEL C:\RDCU\IN.BIN", r"DEL %U%\OUT.BIN")
    second = {} if not two else {
        "/RDCU/LEG2.BAT": "\r\n".join((
            "@ECHO OFF", r"C:\RDCU\MARK2.COM",
            r"COPY /B C:\RDCU\LOCAL2.BIN %U%\OUT2.BIN > C:\RDCU\R4.TXT",
            r"C:\RDCU\MARKE.COM", "EXIT", "")).encode("ascii"),
        "/RDCU/LOCAL2.BIN": disk_data(3, PULL_TIMES // 2),
        "/RDCU/MARK2.COM": e9_program("LEG SECOND"),
        "/RDCU/MARKE.COM": e9_program("LEG SECOND ENDED")}
    return {**second, "/RDCU/LEG.BAT": ("\r\n".join(lines) + "\r\n").encode("ascii"),
            "/RDCU/DOSLEG.BAT": ("\r\n".join(plain) + "\r\n").encode("ascii"),
            "/RDCU/LOCAL.BIN": disk_data(2, PULL_TIMES if pull else 1),
            "/RDCU/PLAIN.BIN": disk_data(4),
            "/RDCU/MARKS.COM": e9_program("LEG START"),
            "/RDCU/MARKW.COM": e9_program("LEG WRITE"),
            "/RDCU/MARKC.COM": e9_program("LEG COMPARE"),
            "/RDCU/MARKD.COM": e9_program("LEG DONE")}


def box_wait(reading):
    """How long the DOS box of a disk reading may take to reach its first mark. Beside the
    paging program it starts only as fast as Windows pages."""
    return 600 if reading in PAGING else 120


LATE_DRIVE = "E:"               # of disk-late's second stick: the next of the letters kept


def late_stick(g, usb):
    """A second stick plugged in while Windows runs takes a letter that DOS had kept with no disk."""
    if not g.wait_log("LEG LATE", 1, 60):
        return
    time.sleep(2)
    g.ck["a stick plugged in while Windows runs has the next letter"] = (
        [letter + ":" for letter in R.plug_stick(g, "st2", "sd2", g.late_port)] == [LATE_DRIVE])
    g.press(usb, "spc")


def work_drive(reading, stick):
    """The drive the batch files work on: the stick's, the IDE disk for disk-paged-c."""
    return "C:" if reading == "disk-paged-c" else stick


def disk_times(g, turn, where, skip=False):
    """The seconds between the batch file's marks, of its first or second run."""
    times = g.ob.setdefault("seconds in " + where, {})
    marks = ("LEG START", "LEG WRITE", "LEG COMPARE", "LEG DONE")[1 if skip else 0:]
    began = None
    for mark, part in zip(marks, ("read", "write", "compare", None)[1 if skip else 0:]):
        if not g.wait_log(mark, turn, 300):
            return False
        now = time.monotonic()
        if began is not None:
            times[name] = round(now - began, 1)
        began, name = now, part
    return True


def stick_written(g):
    """The bytes QEMU has been given to write to the stick so far."""
    return next(row["stats"]["wr_bytes"] for row in g.q.cmd("query-blockstats") if row.get("device") == "sd1")


OWED_BYTES = 131072             # wincall.c


def sectors_owed(image):
    """How many sectors of OWEDW.BIN the stick does not have yet, wherever they are to go: no other
    file has one of them."""
    data = disk_data(7)[:OWED_BYTES]
    there = {image[at:at + 512] for at in range(0, len(image), 512)}
    return sum(data[at:at + 512] not in there for at in range(0, OWED_BYTES, 512))


COPY_STEP = 32768               # bytes that only the copy's own data gives the stick in one look


def copy_goes_on(g, until=0):
    """Waits until the copy writes to the stick from one look to the next, and says whether it did and
    is far from its end, before what is done next. A copy that a question of DOS has stopped writes
    nothing. until: what the stick had been given at the box's start of the copy."""
    looks, deadline = [stick_written(g)], time.monotonic() + 30
    while time.monotonic() < deadline:
        time.sleep(0.25)
        looks.append(stick_written(g))
        if looks[-1] - looks[-2] >= COPY_STEP:
            break
    g.ob.setdefault("bytes written to the stick at the looks at its copy", []).append(looks[-6:])
    return looks[-1] - looks[-2] >= COPY_STEP and looks[-1] - until < PULL_TIMES * DISK_BYTES * 9 // 10


def answer_pull(g, mark):
    """DOS asks: F fails the call, and the batch file goes on to its next line. Once its second
    question is answered, Windows 3.0 makes the box an icon, and a box without background
    execution stands still there. It does the same with a floppy taken out of the PC's own drive
    and no VxD of ours, so there Alt+Tab goes back to the box, as a user would: to Program
    Manager first, then to the box. Only this is helped, once: a box that leaves the screen
    earlier, stays away or does it again, or does it in another Windows, fails the reading.
    Windows 3.0 puts attribute bytes (07h) in every other character of the box it goes back to,
    with the floppy and no driver too. A question written after that is whole, and only the
    blank rest of its line has them."""
    keys, strayed, in_copy = [], False, False
    for turn in range(20):
        time.sleep(4)
        # Looked at after the wait, so that the key goes to what is on the screen now.
        away = windowed(g, "disk-asked")
        waiting = not away and crit_state([row.replace("\x07", " ") for row in g.text()])[1]
        if "LEG DONE" in g.log()[mark:]:
            break
        if away:
            screen(g, "disk-icon-%d" % turn)
            strayed = g.a.version != 30 or keys not in (["f"] * 2, ["f"] * 2 + ["alt+tab"])
            if strayed:
                break
            g.press(None, "alt", "tab")
            keys.append("alt+tab")
        elif waiting:
            in_copy |= "LEG COMPARE" not in g.log()[mark:]      # not FC's question, which comes after the copy
            g.press(None, "f")
            keys.append("f")
        if turn in (0, 2, 19):
            time.sleep(2)
            screen(g, "disk-failed-%d" % turn)
    g.ob["keys that answered the pull"] = keys
    g.ck["DOS asked about the pulled stick in the copy"] = in_copy
    g.ck["the DOS box left the screen only as Windows 3.0 parks it"] = not strayed


def read_disk(g, usb, port, reading, in_dos=lambda label: None, leaving=nullcontext):
    """A stick DOS mounted, read and written by a DOS box inside Windows, then by DOS again.
    in_dos is called at the prompt before Windows and after it, leaving is held while Windows ends."""
    pull, broken = reading == "disk-pull", reading in LONG_COPY
    if not g.boot(timeout=90):
        return
    if getattr(g.a, "dock", False) and not dock_up(g, usb):
        return
    if reading in BIOS_READINGS:
        # DOS numbered the disk itself and calls it through INT 13h.
        g.ck["the stick is BIOS disk 81h, served by the driver"] = bool(re.search(BIOS_DISK, g.log()))
        letters = ["D"]
    else:
        mapped = len(R.letters_since(g, 0))
        letters = R.plug_stick(g, "st1", "sd1", port)
        g.ck["the stick has one letter before Windows"] = len(letters) == 1 and not mapped
        if len(letters) != 1:
            return
    hub_check(g, 2)
    drive = letters[0] + ":"
    g.cmd(usb, "TYPE %s\\STICK.TXT" % drive, [STICK_TEXT], "the stick read before Windows", usb=True)
    # disk-paged-c is the control of disk-paged: the same work on the IDE disk, so that no
    # call reaches USB.
    work = work_drive(reading, drive)
    g.type(None, "SET U=%s\n" % work)
    if reading == "disk-swap":
        g.ck["the stick is the drive SYSTEM.INI names"] = drive == "D:"
    if reading == "disk-start":
        g.ck["the stick is the drive WIN.INI names"] = drive == "D:"
    if reading == "disk-start":
        g.type(None, "C:\\RDCU\\BOXT.COM C\n")
        g.wait_log("LEG CDS ", 1, 20)
    if hold_of(g.a):
        g.type(None, "C:\\RDCU\\HOLD.COM\n")
        time.sleep(1)
    if reading == "disk-hma":
        g.cmd(None, "C:\\RDCU\\BOXT.COM B", ["BUFFERS IN THE HMA"], "DOS's disk buffers in the high memory area")
    if reading == "disk-bios":
        first = Path(g.dir, "stick1.img").read_bytes().find(disk_data(1)[:512])
        g.type(None, "SET L=%08X\n" % (first // 512))
        g.cmd(None, "C:\\RDCU\\BOXT.COM I D %08X" % (first // 512), [], "INT 13h in DOS before Windows")
    if reading in SMART:
        # Write-behind for the stick, so that writes are owed when Windows starts and ends.
        g.cmd(None, "C:\\DOS\\SMARTDRV.EXE %s+" % drive[0], [], "SMARTDRV caches the stick")
        g.cmd(None, "C:\\DOS\\SMARTDRV.EXE", ["%s:       yes           yes" % drive[0]], "SMARTDRV's table, writes cached")
    # The same work in plain DOS, to judge the time Windows takes.
    g.type(None, "C:\\RDCU\\DOSLEG.BAT\n")
    g.ck["the same work in plain DOS ended"] = disk_times(g, 1, "plain DOS")
    in_dos("before Windows")
    time.sleep(3)
    if reading in SMART:         # owed by SMARTDRV as Windows starts, and looked at in the end
        g.cmd(None, "COPY /B C:\\RDCU\\OWED.BIN %s\\BEFORE.BIN" % drive, COPIED,
              "DOS writes the stick just before Windows", timeout=90)
    g.type(None, "CLS\n")
    time.sleep(1)
    mark = len(g.log())
    g.type(None, "C:\\RDCU\\WINBIOS.BAT\n" if reading == "disk-bios" else "C:\\WINDOWS\\WIN /3" + ("" if reading == "disk-start" else "\n"))
    owed_from = stick_written(g) if reading in SMART else 0
    if reading == "disk-start":
        # Windows is started by the first look, so the looks have the whole of its start. The
        # first LEG START was plain DOS's.
        flags = letter_flags(g, drive[0], "LEG START", 2, begin=lambda: g.press(None, "ret"))
        g.ob["DOS's flags of the stick's letter while Windows started"] = dict(looks=len(flags), values=sorted(set(flags)))
        g.ck["the stick's letter stayed valid while Windows started"] = len(flags) >= LETTER_LOOKS and all(
            value & CDS_VALID for value in flags)
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    if reading in SMART:         # SMARTDRV decides when it writes, so this is told and not judged
        g.ob["bytes written to the stick from WIN to the hand-over"] = stick_written(g) - owed_from
    g.ck["the DOS box ran"] = g.wait_log("LEG START", 2, box_wait(reading))
    if g.a.reading in IRQ_READINGS:
        g.irq_offer = capture(g, "the offer with /IRQ", g.match)
    if reading == "disk-late":
        g.ck["the stick before it is D:"] = drive == "D:"
        late_stick(g, usb)
    if reading in ("disk", "disk-bios"):
        offers = [block for block in capture(g, "inside Windows", g.match).values()
                  if running_offer(block, g.a.version) and block.get("tables match the offer")]
        g.ck["one offer is running, and its tables are its own"] = len(offers) == 1
        if getattr(g.a, "dock", False):
            g.ck["the offer's DMA block is 2 MB, the dock's"] = [block["dma_bytes"] for block in offers] == [2 * TRANSFER_DMA]
        g.ob["offered BIOS disks"] = [row for block in offers for row in block.get("bios", ())]
        if reading == "disk":
            units = g.ob["offered units"] = [row for block in offers for row in block.get("units", ())]
            g.ck["the offer's unit is the stick's letter and volume"] = units_verdict(
                units, ord(drive[0]) - ord("A"), Path(g.dir, "stick1.img").read_bytes())
    if reading in PAGED:
        paged_buffer(g, usb, mark)
    writing = g.wait_log("LEG WRITE", 2, box_wait(reading) if reading in PAGING else 180)
    before_copy = stick_written(g) if broken and writing else 0
    if not broken:
        disk_times(g, 2, "Windows", skip=writing)
    if broken and writing:
        g.ck["the copy went on until it was cut off"] = copy_goes_on(g, before_copy)
    if pull and writing:
        # With the PC standing still, so that nothing comes between the look and the pull.
        g.q.cmd("stop")
        g.ck["DOS had asked nothing before the stick was pulled"] = not crit_state(g.text())[1]
        g.q.cmd("device_del", id="st1")
        g.q.cmd("cont")
        g.ck["the stick was pulled during the copy"] = len(re.findall("LEG COMPARE", g.log())) < 2
        time.sleep(4)
        screen(g, "disk-pulled")
        answer_pull(g, mark)
    if reading == "disk-close" and writing:
        g.press(None, "alt", "spc")
        time.sleep(0.3)
        g.press(None, "c")
        time.sleep(1.5)                 # the box runs on behind Windows' question until it is answered
        screen(g, "disk-closed")
        g.ck["the copy still went on behind Windows' question"] = copy_goes_on(g, before_copy)
        g.ck["the box was closed during its copy"] = len(re.findall("LEG COMPARE", g.log())) < 2
        g.press(None, "ret")            # a question about the running program, if there is one
        time.sleep(5)
        # Windows does not end while a DOS box runs, so "returned to DOS" shows this one was closed.
        finished = True
    else:
        finished = g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 2, 60 if pull else 300)
    if reading == "disk-two":
        g.ck["the second DOS box finished"] = g.wait_log("LEG SECOND ENDED", 1, 300)
        order = re.findall(r"^LEG .*?\r?$", g.log()[mark:], re.M)
        order = g.ob["order of the two boxes"] = [line.strip() for line in order]
        at = {line: i for i, line in enumerate(order)}
        g.ck["the work of the two boxes overlapped"] = (
            at.get("LEG SECOND", 99) < at.get("LEG COMPARE", -1) and at.get("LEG WRITE", 99) < at.get("LEG SECOND ENDED", -1))
    if reading in PAGING:
        g.ck["the paging program finished"] = g.wait_log("LEG PAGED", 1, 600)
    screen(g, "disk-end")
    log = g.log()[mark:]
    g.ob["Windows log"] = [line for line in log.splitlines() if not (TRACE_MARKERS.match(line)
                                                            or line.startswith("LEG BLOCK"))][-60:]
    g.ck["no failure logged inside Windows"] = not re.search(r"cut off|did not start|ran out|served late", log)
    if reading == "disk-hma":
        g.ck.update(high_verdict(log))
    if not finished:
        return
    time.sleep(4)
    if reading == "disk-reset":
        restart_inside(g, usb, drive, mark)
        return
    exit_mark = len(g.log())
    if reading in SMART:                # a Windows program writes, and ends Windows with that
        P.run(g, r"C:\RDCU\WINCALL.EXE W")
        g.ck["a Windows program wrote the stick and ended Windows"] = g.wait_log("LEG QUIT", 1, 60)
        g.q.cmd("stop")                 # the PC stands still while the stick is looked at
        g.ob["sectors of the file not on the stick as Windows was told to end"] = owed = sectors_owed(
            Path(g.dir, "stick1.img").read_bytes())
        g.q.cmd("cont")
    else:
        g.press(usb, "alt", "f4")
        time.sleep(3)
        screen(g, "disk-exit")
    with leaving(g):
        if reading not in SMART:
            g.press(usb, "ret")
        g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    if reading not in SMART:
        P.note_exit(g)
    g.ob["exit log"] = g.log()[exit_mark:].splitlines()[-40:]
    g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    if reading in SMART:                # else the reading did not have what it is about, and is made again
        g.ck["SMARTDRV still owed sectors of the file as Windows was told to end"] = owed > 0
        # SMARTDRV is a DOS program and stays: for a letter that is there again it may write the rest in
        # DOS, and nothing is lost. How much that was is told. A BIOS disk is away then, so that its rest is lost.
        g.ob["sectors of the file not on the stick as DOS was back"] = sectors_owed(Path(g.dir, "stick1.img").read_bytes())
    if reading == "disk-close":
        g.ck["the closed box did not end its work"] = "LEG COMPARE" not in g.log()[mark:]
    if broken or not g.ck["returned to DOS"]:
        g.ending()
        return
    if reading == "disk-bios":          # some seconds after BOXT.COM's look at the number, and again below
        g.ck["the letter DOS had for the BIOS disk is lost once DOS's prompt is back and a command is typed"] = lost_letter(g, True)
    g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
    time.sleep(8)
    if reading == "disk-bios":
        # A disk after the driver's own stop and fresh start is not served again under the number
        # and letters it had (question 409): it comes back as a new stick.
        told = len(re.findall(AWAY, g.log()[:exit_mark]))
        g.ck["the BIOS disk is told as away after Windows"] = g.wait_log(AWAY, told + 1, 60)
        g.cmd(None, "C:\\RDCU\\BOXT.COM I A %08X" % (first // 512), [], "INT 13h in DOS after Windows")
        g.ck["the letter DOS had for the BIOS disk is lost after Windows"] = lost_letter(g)
        g.ck["the probe of INT 13h had no error"] = "LEG BUFFER ERROR" not in R.mended(g.log())
        letters = re.findall(LETTER, g.log()[exit_mark:]) or ["E"]
        g.cmd(usb, "TYPE %s:\\STICK.TXT" % letters[-1], [STICK_TEXT], "the stick read as a new one after Windows", usb=True)
        g.ending()
        return
    if reading == "disk-smart-bios":
        # What SMARTDRV still held for D: as Windows ended has no disk to go to any more (question 409).
        told = len(re.findall(AWAY, g.log()[:exit_mark]))
        g.ck["the BIOS disk is told as away after Windows"] = g.wait_log(AWAY, told + 1, 60)
        time.sleep(8)                   # longer than SMARTDRV holds a write
        rows = g.ob["screen after SMARTDRV's time"] = [row for row in g.text() if row.strip()]
        g.ck["SMARTDRV had nothing left to write for the disk that is away"] = not (
            crit_state(rows)[1] or re.search("serious disk error|write fault|not ready", " ".join(rows), re.I))
        g.ending()
        return
    g.cmd(usb, "TYPE %s\\STICK.TXT" % drive, [STICK_TEXT], "the stick read after Windows", usb=True)
    if reading in SMART:
        g.cmd(None, "C:\\DOS\\SMARTDRV.EXE /C", [], "SMARTDRV writes what it owes", timeout=60)
    g.cmd(None, "FC /B C:\\RDCU\\LOCAL.BIN %s\\OUT.BIN" % work_drive(reading, drive), ["no differences"],
          "DOS finds the file written in Windows the same", timeout=90)
    g.cmd(None, "COPY /B C:\\RDCU\\LOCAL.BIN %s\\AGAIN.BIN" % drive, COPIED,
          "DOS writes the stick after Windows", timeout=90)
    if reading in SMART:
        g.cmd(None, "C:\\DOS\\SMARTDRV.EXE /C", [], "SMARTDRV writes the new file", timeout=60)
    in_dos("after Windows")
    g.ending()


LETTER_LOOKS = 5                # from the hand-over to the first program, which takes seconds
PAGED = ("disk-paged", "disk-paged-c")
PAGED_PIECE = 59904             # boxtest.asm


def buffer_pages(log):
    """The pages that BOXT.COM's buffer fills whole, as (address in its VM's memory, offset in the
    buffer), and the VM's handle: the one VM that Windows made. None where the log does not say."""
    segment = re.findall(r"^LEG SEGMENT ([0-9A-F]{4})\r?$", log, re.M)
    made = [figures[1] for name, figures in P.events(log) if name == "VM" and figures[0] == P.CREATE_VM]
    if len(segment) != 1 or len(made) != 1:
        return None
    start = int(segment[0], 16) << 4
    first = -(-start // PAGE_BYTES) * PAGE_BYTES
    return [(at, at - start) for at in range(first, start + PAGED_PIECE - PAGE_BYTES + 1, PAGE_BYTES)], made[0]


def watch_buffer(g, pages, vm):
    """How many of the pages are out of memory at one moment, with the guest stopped, and whether
    each that is in memory holds the buffer's bytes. The address is VMM's own of the VM's memory
    (CB_High_Linear, the second dword of its control block), by which the driver copies too."""
    wanted, out, same = disk_data(1), 0, []
    g.q.cmd("stop")
    try:
        high = int(re.search(r":\s*0x([0-9a-f]+)", g.hmp("x/1xw 0x%x" % (vm + 4)))[1], 16)
        for at, offset in pages:
            where = P.physical(g, high + at)
            if where is None:
                out += 1
                continue
            got = re.findall(r"0x([0-9a-f]{2})\b", g.hmp("xp/16xb 0x%x" % where).split(":", 1)[1])
            same.append(bytes(int(byte, 16) for byte in got) == wanted[offset:offset + 16])
    finally:
        g.q.cmd("cont")
    return out, same


def paged_buffer(g, usb, mark=0):
    """BOXT.COM's three steps. After it has filled its buffer and after each use of it,
    PAGEPROG.EXE is waited for until it has gone through more memory than the PC has (a
    "LEG BLOCK" a megabyte), and then until the PC's page tables show pages of the buffer as not
    in memory. The key that lets the request go is pressed then: nothing touches the buffer
    between that look and the request, which is the next thing BOXT.COM does. Where the
    pages came back all the same before the look during the hold, the paged-out buffer was not
    shown, and the reading has to be made again: it is no fault of the driver."""
    g.ck["the paging program filled the memory"] = g.wait_log("LEG FULL", 1, 300)
    looks = g.ob["pages of the buffer out of memory at each look"] = {}
    seen, during = [], None

    def look(found, step):
        out, same = watch_buffer(g, *found)
        looks.setdefault("use %d" % step, []).append(out)
        seen.extend(same)
        return out

    for step in (1, 2):
        if not g.wait_log("LEG BUFFER [%d-3E]" % step, 1, 120) or "LEG BUFFER ERROR" in R.mended(g.log()):
            break
        log = R.mended(g.log())
        found = buffer_pages(log[mark:])
        if found:
            look(found, step)               # just used: in memory, so the bytes show it is the buffer
        told = re.search("LEG BUFFER [%d-3E]" % step, log)     # as wait_log above reads it
        gone = len(re.findall("LEG BLOCK", log[:told.start() if told else len(log)]))
        g.ck["more memory than the PC has was gone through before use %d of the buffer" % step] = (
            g.wait_log("LEG BLOCK", gone + g.a.ram + 1, 300))
        away, deadline = 0, time.monotonic() + 120
        while found and not away and time.monotonic() < deadline:
            away = look(found, step)
            if not away:
                time.sleep(0.5)
        g.ck["pages of the buffer were out of memory as use %d began" % step] = away > 0
        g.press(usb, "spc")
        # The probe holds a request of the read before anything of it is copied to the buffer.
        if step == 2 and g.a.reading == "disk-paged":
            held = g.wait_log(P.line_of("HOLD", 1), 1, 120)
            # Only the pages that this very request writes to.
            spans = [figures for name, figures in P.events(g.log()[mark:]) if name == "SPAN"]
            filled = found and spans and [
                page for page in found[0] if page[0] + PAGE_BYTES > spans[0][0] and page[0] < sum(spans[0])]
            away = look((filled, found[1]), step) if held and filled else 0
            during = away > 0 and P.line_of("GO", 1) not in g.log()
    g.ck["the pages looked at are the buffer's"] = bool(seen) and all(seen)
    g.ck["the buffer written and read without an error after the memory was gone through"] = (
        g.wait_log("LEG BUFFER [3E]", 1, 120) and "LEG BUFFER ERROR" not in R.mended(g.log()))
    if during is not None:
        # The driver takes any read of the buffer as far as the hold, whether the pages are there or not.
        g.ob["DOS's errors answered with a retry"] = re.findall(r"LEG BUFFER RETRY (\d)", g.log())
        g.ck["pages of the buffer were out of memory while the driver had the read"] = during


def restart_inside(g, usb, drive, mark):
    """Ctrl+Alt+Del in Windows, twice as its own text asks: the PC restarts without INT 2Fh
    1606h, and DOS serves the stick again."""
    banners = len(re.findall(H.BANNER4, g.log()))
    by = None
    for name, keyboard in (("USB", usb), ("PS/2", None)):
        for turn in (1, 2):
            g.press(keyboard, "ctrl", "alt", "delete")
            time.sleep(3)
            screen(g, "restart-%s-%d" % (name.replace("/", "")[:3].lower(), turn))
        if g.wait_log(H.BANNER4, banners + 1, 60):
            by = name
            break
    g.ob["restarted by the keyboard"] = by
    # Either keyboard's restart is one from inside Windows. Which it was is only recorded.
    g.ck["Ctrl+Alt+Del in Windows restarted the PC"] = by is not None
    if by is None:
        return
    log = g.log()[mark:]
    g.ob["log of the restart"] = log.splitlines()[-60:]
    g.ck["no 1606h before the restart"] = restart_verdict(log)
    g.ck["prompt after the restart"] = g.wait_screen(re.escape(H.MARK), 120, "restart")[1]
    if not g.ck["prompt after the restart"]:
        return
    time.sleep(8)
    g.cmd(usb, "TYPE %s\\STICK.TXT" % drive, [STICK_TEXT], "USB keyboard and stick after the restart", usb=True)
    g.cmd(None, "FC /B C:\\RDCU\\LOCAL.BIN %s\\OUT.BIN" % drive, ["no differences"],
          "DOS finds the file written in Windows the same", timeout=90)
    g.ending()


def restart_verdict(log):
    """The log from Windows' start on: the hand-over, then the DOS driver's banner, and no 1606h
    between. The diagnostic shell writes a line at each broadcast before it does anything: that of
    1605h shows that it does, so that a missing one of 1606h is no 1606h."""
    given, banner = re.search(R.HO_GIVE, log), re.search(H.BANNER4, log)
    if not (given and banner and given.start() < banner.start()):
        return False
    before = log[:banner.start()]
    return "RDCUWIN: 1605h entry" in before and not re.search(R.HO_TAKE + "|RDCUWIN: 1606h entry", before)


I13_FILES = ("I13D.BIN", "I13W.BIN", "I13B.BIN", "I13A.BIN")
I13_SECTORS = 64
I13_LENGTHS = (26, 30)          # of 48h's answer in the 30 bytes that boxtest.asm gives it
BIOS_DISK = r"BIOS disk 81h is slot \d+"


I13_HEAD = struct.Struct("<10HQ3H")     # boxtest.asm: CF and answers, 48h's sectors and their size, 42h's count, 48h's length
AWAY = r"BIOS disk 81h: slot \d+ has its disk's identity, but it was away"


# INT 13h is asked by the program that DOS runs next after Windows, with no key in between.
WIN_BIOS = b"@ECHO OFF\r\nC:\\WINDOWS\\WIN /3\r\nC:\\RDCU\\BOXT.COM I B %L%\r\n"


def bios_leg():
    """The DOS box of disk-bios: INT 13h alone, with the marks of the other disk readings. A copy
    from a drive that is not served would stand at DOS's question."""
    return "\r\n".join(("@ECHO OFF", r"C:\RDCU\MARKS.COM", r"C:\RDCU\BOXT.COM I W %L%", r"C:\RDCU\MARKW.COM",
                        r"C:\RDCU\MARKC.COM", r"C:\RDCU\MARKD.COM", "EXIT", "")).encode("ascii")


def i13_record(raw):
    """(words, (sectors, their size) where 48h's answer has one of its lengths, sectors moved by 42h, bytes read) of one record of BOXT.COM, None unless it is whole."""
    if len(raw or b"") != I13_HEAD.size + 512 * (1 + I13_SECTORS):
        return None
    *words, sectors, size, moved, length = I13_HEAD.unpack_from(raw)
    return words, (sectors, size) if length in I13_LENGTHS else None, moved, raw[I13_HEAD.size:]


def i13_verdict(files, sector, rows, total):
    """BOXT.COM's records of BIOS disk 81h: DOS before Windows, a DOS box, DOS right after Windows and
    some time later. sector: the stick's first, and total how many it has, before the PC was started.
    rows: the served BIOS disks of the running offer (bios_inventory).

    The roadmap (7.4-R) has the disk read in a DOS box, as DOS reads it, and away once Windows has
    ended (question 409): both reads then say 80h, the disk is not there, and move nothing. The
    count of disks that function 08h gives in DL is no part of the geometry, and the resident part
    goes on telling the geometry it saved, which has to be the offered one. Right after Windows the restart
    may still hold INT 13h: busy, AAh, is an answer there too, but never a sector.
    AL of a read by 02h is how many sectors were moved, as the driver has it (rdcui13.inc, rdcuvdsk.c). That of
    42h has no meaning, whose count is in its packet: it is not judged. BOXT.COM itself ends with an error where the reads wrote
    behind their sectors, to the end of the segment, where a later call changed what an earlier one read, or 48h wrote within 256 bytes before or behind its buffer: a stray write
    elsewhere is not looked for. The
    capacity is held against the stick's image. The geometry is the PC's BIOS's own, taken before
    DOS starts, so only that it fits the disk is known here apart from the driver."""
    data = sector + disk_data(1)[:512 * I13_SECTORS]
    dos, box, back, after = records = [i13_record(files.get(name)) for name in I13_FILES]
    checks = {"INT 13h was asked in all four places": all(records)}
    names = ("INT 13h in DOS before Windows: the sectors read are the stick's",
             "the offered geometry and capacity are INT 13h's in DOS",
             "INT 13h in a DOS box: the sectors read are the stick's",
             "the geometry and capacity told in a DOS box are the offered ones",
             "both reads of the BIOS disk are refused right after Windows",
             "both reads of the BIOS disk say in DOS after Windows that it is not there",
             "the size still told for it is the offered one",
             "the offered capacity is the stick's own, and the geometry fits it",
             "the size told for it right after Windows is the offered one, or the disk is busy")
    def served(record):
        words, _, moved, got = record
        return not (words[4] or words[6]) and words[5] == 1 and words[7] >> 8 == 0 and moved == I13_SECTORS and got == data

    def refused(record):
        words, _, moved, got = record
        return bool(words[4] and words[6]) and words[5] == 0x8000 and words[7] >> 8 == 0x80 and moved == 0 and got == b"\xE5" * len(got)

    def held(record):
        """Right after Windows: not there, or busy, where the packet's count is as it was asked, or none."""
        words, _, moved, got = record
        # AL of a busy answer is the count of sectors moved, or as it was asked: one.
        return bool(words[4] and words[6]) and words[5] in (0x8000, 0xAA00, 0xAA01) and (
            words[7] >> 8 == 0x80 and moved == 0 or
            words[7] >> 8 == 0xAA and moved in (0, I13_SECTORS)) and got == b"\xE5" * len(got)

    rows = [(row["cylinders"], row["heads"], row["sectors"], row["capacity"]) for row in rows if row["drive"] == 0x81]

    def shaped(record):
        """Function 08h's answer is one without an error, and the offered geometry."""
        words, _, _, _ = record
        cx, dx = words[2:4]
        return not (words[0] or words[1] >> 8) and [row[:3] for row in rows] == [
            ((cx >> 8 | (cx & 0xC0) << 2) + 1, (dx >> 8) + 1, cx & 0x3F)]

    def sized(record):
        """Function 48h's: as many sectors as offered, of 512 bytes."""
        words, size, _, _ = record
        return not (words[8] or words[9] >> 8) and [(row[3], 512) for row in rows] == [size]

    def told(record):
        """Right after Windows: each of the two answers whole, or busy."""
        words, _, _, _ = record
        busy = [bool(words[at]) and words[at + 1] >> 8 == 0xAA for at in (0, 8)]
        return bool(rows) and (busy[0] or shaped(record)) and (busy[1] or sized(record))

    # A record that is missing fails its own checks alone.
    served, refused, held, shaped, sized, told = (lambda record, holds=holds: record is not None and holds(record)
                                                  for holds in (served, refused, held, shaped, sized, told))
    checks.update(zip(names, (served(dos), shaped(dos) and sized(dos), served(box), shaped(box) and sized(box),
                              held(back), refused(after), shaped(after) and sized(after),
                              len(rows) == 1 and rows[0][3] == total and 0 < rows[0][0] * rows[0][1] * rows[0][2] <= total, told(back))))
    return checks, "served" if served(box) else "refused" if refused(box) else "neither: %s" % (box and box[0])


def lost_letter(g, begun=False):
    """The letter DOS gave the BIOS disk: a file of 1.5 MB, more than DOS keeps in its buffers, cannot
    be read by it, now or some seconds later. DOS says that the drive is not ready, where F ends the
    command, or that there is no such drive. The words, and the command on the first line of a cleared
    screen, are MS-DOS 6.22's, the one DOS of this rig: any other answer fails, to be looked at. begun: once, as the controllers
    start afresh. INT 13h may then be busy, AAh, for which DOS has its general failure. An answer that comes later than a
    minute after the command fails the check, though it may be the right one, and the screens told may not have it."""
    lost, words = [], "not ready|general failure" if begun else "not ready"
    for _ in range(1 if begun else 2):
        g.type(None, "CLS\n")
        time.sleep(1)
        command = "COPY /B D:\\SRC.BIN NUL"
        g.type(None, command + "\n")
        gone = lambda: any(re.match("invalid drive specification", row.strip(), re.I) for row in g.text())
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline and not (crit_state(g.text())[1] or gone()):
            time.sleep(0.5)
        rows = [row for row in g.text() if row.strip()]
        g.ob.setdefault("screens of the lost letter", []).append(rows)
        # On a screen that has this command alone, its first line the command itself.
        lost.append(bool(rows) and rows[0].lower().endswith(">" + command.lower()) and (gone() or crit_state(rows)[1] and any(
            re.match(r"(%s) reading drive D\b" % words, row.strip(), re.I) for row in rows)))
        for _ in range(6):
            if not crit_state(g.text())[1]:
                break
            g.press(None, "f")
            time.sleep(4)
        # Ten seconds for the prompt: else the next command would not be typed at one.
        lost.append(any(g.prompt_back(g.text()) or time.sleep(0.5) for _ in range(20)))
        if not lost[-1]:
            g.ob["to be looked at"] = "DOS's prompt was not back ten seconds after its answer for the lost letter, which is under its screens"
        time.sleep(5)
    return all(lost)


def high_verdict(log):
    """The VxD's own word on the requests whose data was in the high memory area, 1 MB and up in
    the caller's V86 memory: DOS's buffers there, read into and written from in Windows."""
    seen = [figures for name, figures in P.events(log) if name == "HIGH"]
    whole = all(0x100000 <= linear < 0x10FFF0 for _, linear in seen)
    return {"a request from Windows %s DOS's buffers in the high memory area" % what: whole and any(
                command in commands for command, _ in seen) for what, commands in (("read into", (4,)), ("wrote from", (8, 9)))}


def units_verdict(units, letter, image):
    """The offer's units that hold a disk: one, the stick's letter, with the place, the size and the
    serial number of the volume in the stick's image. And the next letter kept for a stick that comes later,
    as the reading disk-late plugs in while Windows runs."""
    start, sectors = struct.unpack_from("<2I", image, 446 + 8)
    serial, = struct.unpack_from("<I", image, 512 * start + 0x27)      # FAT16's
    return any(not unit["present"] and unit["letter"] == letter + 1 for unit in units) and [
        unit for unit in units if unit["present"]] == [dict(letter=letter, present=True, start=start, sectors=sectors, serial=serial)]


CDS_ENTRY, CDS_FLAGS, CDS_VALID = 0x58, 0x43, 0x4000    # DOS's table of drives, DOS 4 on


def letter_flags(g, drive, until, count, timeout=240, begin=lambda: None):
    """DOS's flags of a drive letter, looked at about ten times a second from now to the count-th of
    the log's lines until. begin is called after the first look. Empty where that line never came or
    was there already."""
    where = re.findall(r"^LEG CDS ([0-9A-F]{4}):([0-9A-F]{4})\r?$", g.log(), re.M)
    if not where:
        return []
    at = (int(where[-1][0], 16) << 4) + int(where[-1][1], 16) + CDS_ENTRY * (ord(drive) - ord("A")) + CDS_FLAGS
    seen, deadline = [], time.monotonic() + timeout
    while len(re.findall(until, g.log())) < count:
        if time.monotonic() >= deadline or g.proc.poll() is not None:
            return []
        seen.append(int(re.search(r":\s*0x([0-9a-f]+)", g.hmp("xp/1hx 0x%x" % at))[1], 16))
        if len(seen) == 1:
            begin()
        time.sleep(0.1)
    return seen


def small_init(log):
    """By the line that the diagnostic shell writes at its start, once for each start of the PC."""
    return set(re.findall(r"^RDCUINIT: (\w+) buffer", log, re.M)) == {"4K"}


def build_selfcheck():
    """Each file is recorded as it is now, a program as it was put into the guest."""
    with tempfile.TemporaryDirectory() as folder:
        probe = Path(folder, "G7PROG.EXE")
        probe.write_bytes(b"one")
        a = SimpleNamespace(reading="pair", programs={"VMT.COM": b"made"}, windrv=folder, driver=folder, probe=str(probe))
        first = build_record(a, b"shell", b"core", None, None)
        assert first["VMT.COM"] == hashlib.sha256(b"made").hexdigest() and first["RDCUDOS.SYS"] == hashlib.sha256(b"shell").hexdigest()
        assert {"RDCUCORE.BIN", "G7PROG.EXE", "enhancedrun.py", "enhprobe.py", "hostrun.py", "readrun.py"} < set(first) and "RDCUMOUS.DRV" not in first
        probe.write_bytes(b"two")
        Path(folder, "RDCUMOUS.DRV").write_bytes(b"driver")
        Path(folder, "MCICDA.DRV").write_bytes(b"mci")
        assert "MCICDA.DRV" not in build_record(a, b"shell", b"core", None, None)
        a.reading = "disk-cd-mci"
        second = build_record(a, b"shell", b"core", b"vxd", "RDCUENH.386")
        assert "MCICDA.DRV" in second
        assert second["G7PROG.EXE"] != first["G7PROG.EXE"] and {"RDCUMOUS.DRV", "RDCUENH.386"} < set(second)


def cut_selfcheck():
    """A copy cut off: neither told as done nor whole. One that had ended shows nothing of a cut."""
    whole = disk_data(2, PULL_TIMES)
    names = ["no copy was reported as done that is not whole", "the copy had not ended when it was cut off",
             "what is left of the copy is right"]
    for out, told, failed in ((whole[:4096], b"", []), (None, b"", []), (whole, b"", names[1:2]), (bytes(4096), b"", names[2:]),
                              (whole, b"        1 file(s) copied", names[1:2]), (whole[:4096], b"        1 file(s) copied", names[:2])):
        guest = SimpleNamespace(dir="run", disk="disk", a=SimpleNamespace(ram=16), ck={}, ob={}, log=lambda: "")
        with patch.object(H, "get_file", lambda disk, name: told if name == "/RDCU/R2.TXT" else None), \
             patch.object(H, "get_vol", lambda image, name: out if name == "OUT.BIN" else None):
            compare_disks(guest, "disk-close")
        assert [name for name in names if not guest.ck[name]] == failed


def copy_selfcheck():
    cut_selfcheck()
    for written, passed in (((0, 512, 70000), True), ((9000, 9000), False), ((0, 512, 1024, 1536), False),
                            ((PULL_TIMES * DISK_BYTES - 65536, PULL_TIMES * DISK_BYTES), False)):
        looks, clock = iter(written), itertools.count()
        guest = SimpleNamespace(ob={}, q=Mock(**{"cmd.side_effect": lambda name: [
            {"device": "ide0-hd0", "stats": {"wr_bytes": 1 << 40}},
            {"device": "sd1", "stats": {"wr_bytes": next(looks, written[-1])}}]}))
        with patch.object(time, "sleep"), patch.object(time, "monotonic", side_effect=lambda: next(clock)):
            assert copy_goes_on(guest) is passed, written
    drives = [dict(device="cd_i", tray_open=False), dict(device="cd_d", tray_open=True), dict(device="ide0-hd0")]
    assert [tray_open(SimpleNamespace(cd_id=name, q=Mock(**{"cmd.return_value": drives}))) for name in ("cd_d", "cd_i")] == [
        True, False]


def served_selfcheck():
    plain = dict(ram=16, mem="raw", pool=None, smartdrv=False)
    assert must_serve(SimpleNamespace(**plain))
    for change in (dict(ram=8), dict(mem="vcpi"), dict(pool=4096), dict(smartdrv=True)):
        assert not must_serve(SimpleNamespace(**{**plain, **change}))
    assert clock_refused("RDCU CLOCK CHECK FAILED\r\n", 30)
    assert not clock_refused("RDCU CLOCK CHECK FAILED\r\n", 31) and not clock_refused("", 30)


def disk_selfcheck():
    served_selfcheck()
    data = disk_data(7)[:OWED_BYTES]
    assert sectors_owed(bytes(1024) + data + bytes(512)) == 0 and sectors_owed(disk_data(5)[:512 * 99]) == 256
    assert sectors_owed(data[512 * 9:]) == 9
    build_selfcheck()
    copy_selfcheck()
    assert small_init("RDCUINIT: 4K buffer\r\n")
    for log in ("", "RDCUINIT: 16K buffer\r\n", "RDCUINIT: 4K buffer\r\nRDCUINIT: 16K buffer\r\n"):
        assert not small_init(log)
    high = lambda *rows: "".join(P.say("HIGH", *row) for row in rows)
    read, wrote = high_verdict("")
    for log, failed in ((high((4, 0x100A00), (8, 0x100C10)), []), (high((4, 0x100A00)), [wrote]),
                        (high((9, 0x100A00)), [read]), (high((4, 0x100A00), (12, 0x100C10)), [wrote]), ("", [read, wrote]), (high((4, 0x9000), (8, 0x100C10)), [read, wrote])):
        assert [name for name, passed in high_verdict(log).items() if not passed] == failed
    image = bytearray(512 * 64)
    struct.pack_into("<2I", image, 446 + 8, 63, 64197)
    struct.pack_into("<I", image, 512 * 63 + 0x27, 0x12345678)
    unit, empty = (dict(letter=n, present=n == 3, start=63 * (n == 3), sectors=64197 * (n == 3),
                        serial=0x12345678 * (n == 3)) for n in (3, 4))
    assert units_verdict([unit, empty], 3, image)
    for units in ([], [empty], [unit], [unit, dict(empty, letter=5)], [dict(unit, letter=4)], [dict(unit, start=64)], [dict(unit, sectors=1)],
                  [dict(unit, serial=1)], [unit, dict(unit, letter=4)]):
        assert not units_verdict(units, 3, image)
    log = ["LEG CDS 0C40:0010\r\nLEG START\r\n"]
    looks = iter((0x4000, 0x4000, 0, 0x4000))

    def monitor(line):
        assert line == "xp/1hx 0x%x" % (0xC410 + 3 * CDS_ENTRY + CDS_FLAGS)
        value = next(looks)
        log.append("LEG START\r\n" if value == 0 else "")     # the look is still counted
        return "0000c55b: 0x%04x\r\n" % value
    guest = SimpleNamespace(log=lambda: "".join(log), hmp=monitor, proc=Mock(**{"poll.return_value": None}))
    with patch.object(time, "sleep"):
        begun = Mock()
        assert letter_flags(guest, "D", "LEG START", 2, begin=lambda: begun(log.count("LEG START\r\n"))) == [
            0x4000, 0x4000, 0]
        begun.assert_called_once_with(0)
        assert letter_flags(guest, "D", "LEG START", 2) == []           # the end was there before the first look
        guest.proc.poll.return_value = 1
        assert letter_flags(guest, "D", "LEG START", 9) == []           # and here it never came
    image = b"first sector".ljust(512, b"\0")
    good = (I13_HEAD.pack(0, 0, 0x033F, 0xFE02, 0, 1, 0, 0, 0, 0, 64260, 512, 64, 26) + image +
            disk_data(1)[:512 * I13_SECTORS])
    away = I13_HEAD.pack(0, 0, 0x033F, 0xFE02, 1, 0x8000, 1, 0x8000, 0, 0, 64260, 512, 0, 26) + b"\xE5" * (len(good) - I13_HEAD.size)
    row = dict(drive=0x81, cylinders=4, heads=255, sectors=63, capacity=64260)
    files = {"I13D.BIN": good, "I13W.BIN": good, "I13B.BIN": away, "I13A.BIN": away}
    checks, box = i13_verdict(files, image, [row], 64260)
    assert all(checks.values()) and box == "served"
    assert not any(i13_verdict({}, image, [row], 64261)[0].values())
    before, offered, inside, shape, prompt, after, still, own, soon = list(checks)[1:]
    told = lambda record, at, word: record[:2 * at] + struct.pack("<H", word) + record[2 * at + 2:]
    for changed, rows, failing, box in (
            ({"I13W.BIN": away}, [row], [inside], "refused"), ({"I13A.BIN": good}, [row], [after], "served"),
            # Refused, yet a sector of the disk is in the buffer; no error told, yet nothing read.
            ({"I13W.BIN": away[:I13_HEAD.size] + good[I13_HEAD.size:]}, [row], [inside], "neither"),
            ({"I13W.BIN": good[:I13_HEAD.size] + away[I13_HEAD.size:]}, [row], [inside], "neither"),
            ({"I13A.BIN": away[:I13_HEAD.size] + good[I13_HEAD.size:]}, [row], [after], "served"),
            ({"I13A.BIN": good[:I13_HEAD.size] + away[I13_HEAD.size:]}, [row], [after], "served"),
            ({"I13A.BIN": told(away, 5, 0xAA00)}, [row], [after], "served"),                # busy: it may come back
            ({"I13A.BIN": told(away, 7, 0xAA00)}, [row], [after], "served"),
            ({"I13A.BIN": told(away, 2, 0x023F)}, [row], [still], "served"),
            ({"I13A.BIN": told(away, 10, 64259)}, [row], [still], "served"),
            ({"I13A.BIN": told(away, 0, 1)}, [row], [still], "served"), ({"I13A.BIN": told(away, 8, 1)}, [row], [still], "served"),
            ({"I13A.BIN": told(away, 15, 1)}, [row], [after], "served"),                    # a sector said to be moved
            ({"I13A.BIN": told(away, 5, 0x8001)}, [row], [after], "served"),
            ({"I13W.BIN": told(good, 15, 63)}, [row], [inside], "neither"),
            ({"I13W.BIN": told(good, 5, 0)}, [row], [inside], "neither"),
            ({"I13W.BIN": told(good, 16, 16)}, [row], [shape], "served"),                   # too short an answer of 48h
            *(({"I13W.BIN": told(good, 16, length)}, [row], [shape], "served") for length in (27, 29, 31)),
            ({"I13W.BIN": told(good, 16, 30)}, [row], [], "served"),
            ({"I13W.BIN": None}, [row], ["INT 13h was asked in all four places", inside, shape], "neither"),
            ({"I13W.BIN": good[:-1] + bytes([good[-1] ^ 1])}, [row], [inside], "neither"),
            ({"I13W.BIN": told(good, 2, 0x023F)}, [row], [shape], "served"),                # a cylinder fewer
            ({"I13W.BIN": told(good, 3, 0xFE01)}, [row], [], "served"),                     # another count of disks
            ({"I13W.BIN": told(good, 3, 0xFD02)}, [row], [shape], "served"),
            ({"I13W.BIN": told(good, 0, 1)}, [row], [shape], "served"),                     # CF from 08h
            ({"I13W.BIN": told(good, 9, 0x0100)}, [row], [shape], "served"),                # an error in AH alone
            ({"I13W.BIN": told(good, 10, 64259)}, [row], [shape], "served"),
            ({"I13W.BIN": told(good, 14, 2048)}, [row], [shape], "served"),
            ({"I13D.BIN": good[:-1] + bytes([good[-1] ^ 1])}, [row], [before], "served"),
            ({}, [], [offered, shape, still, own, soon], "served"), ({}, [{**row, "drive": 0x80}], [offered, shape, still, own, soon], "served"),
            ({"I13B.BIN": told(told(told(away, 5, 0xAA01), 7, 0xAA00), 15, 64)}, [row], [], "served"),    # held as it starts afresh
            ({"I13B.BIN": told(away, 15, 64)}, [row], [prompt], "served"),
            ({"I13B.BIN": told(told(told(away, 5, 0xAA01), 7, 0xAA00), 15, 63)}, [row], [prompt], "served"),
            ({"I13B.BIN": good}, [row], [prompt], "served"), ({"I13B.BIN": told(away, 5, 0x0400)}, [row], [prompt], "served"),
            ({"I13B.BIN": away[:-512] + good[-512:]}, [row], [prompt], "served"),           # one sector moved for a moment
            ({"I13B.BIN": None}, [row], ["INT 13h was asked in all four places", prompt, soon], "served"),
            ({"I13B.BIN": told(told(told(told(away, 0, 1), 1, 0xAA00), 8, 1), 9, 0xAA00)}, [row], [], "served"),    # busy for both
            *(({"I13B.BIN": told(away, at, word)}, [row], [soon], "served")
              for at, word in ((0, 1), (1, 0xAA00), (2, 0x023F), (8, 1), (10, 64259), (14, 2048))),
            *(({}, [{**row, field: row[field] + 1}], [offered, shape, still, own, soon], "served")
              for field in ("cylinders", "heads", "sectors", "capacity"))):
        got, seen = i13_verdict({**files, **changed}, image, rows, 64260)
        failed = [name for name, passed in got.items() if not passed]
        assert failed == failing and seen.startswith(box), (failing, failed, seen)
    # The offer and INT 13h wrong together.
    assert [name for name, passed in i13_verdict(files, image, [row], 64259)[0].items() if not passed] == [own]
    assert [name for name, passed in i13_verdict(files, image, [row], 65536)[0].items() if not passed] == [own]
    ask = "Abort, Retry, Fail?"
    away, read = ["Not ready reading drive D", ask], ["        1 file(s) copied", "C:\\>"]
    for screens, lost, pressed in (((away, away), True, 2), ((["Invalid drive specification", "C:\\>"],) * 2, True, 0),
                                   ((["Not ready reading drive C", ask],) * 2, False, 2),
                                   ((["General failure reading drive D", ask],) * 2, False, 2), ((read, read), False, 0),
                                   ((away, read), False, 1)):       # away at first alone
        guest = Mock(ob={}, **{"prompt_back.side_effect": lambda rows: rows[-1].endswith(">")})
        ended = [0]
        guest.press.side_effect = lambda *_: ended.__setitem__(0, 1)

        def typed(_, line):
            ended[0] = 0
        guest.type.side_effect = typed
        guest.text.side_effect = lambda: ["C:\\>copy /b d:\\src.bin nul"] + screens[
            (guest.type.call_count - 1) // 2] + ["C:\\>"] * ended[0]
        with patch.object(time, "sleep"), patch.object(time, "monotonic", side_effect=itertools.count()):
            assert lost_letter(guest) is lost, screens
        assert guest.press.call_count == pressed
    for screen_rows, lost in ((["General failure reading drive D", ask], True), (away, True), (read, False), (["General failure reading drive C", ask], False)):
        guest = Mock(ob={}, **{"prompt_back.return_value": True})
        guest.text.side_effect = lambda: ["C:\\>copy /b d:\\src.bin nul"] + (screen_rows if not guest.press.called else ["C:\\>"])
        with patch.object(time, "sleep"), patch.object(time, "monotonic", side_effect=itertools.count()):
            assert lost_letter(guest, True) is lost, screen_rows
    leg = bios_leg()
    assert leg.index(b"MARKS") < leg.index(b"BOXT.COM I W") < leg.index(b"MARKW") < leg.index(b"MARKD") and b"COPY" not in leg
    take = "shell: Windows ended: the USB controllers started afresh\r\n"
    begun = "RDCUWIN: 1605h entry CX=0000 ES:BX=0000:0000\r\n"
    entry = "RDCUWIN: 1606h entry generation=00000001 phase=03 target=02\r\n"
    assert restart_verdict(begun + R.HO_GIVE + "\r\n" + H.BANNER4)
    assert restart_verdict(begun + R.HO_GIVE + "\r\n" + H.BANNER4 + "\r\n" + entry + take)
    for log in ("", begun + R.HO_GIVE, begun + H.BANNER4, begun + H.BANNER4 + R.HO_GIVE,
                begun + R.HO_GIVE + "\r\n" + take + H.BANNER4,
                begun + R.HO_GIVE + "\r\n" + entry + H.BANNER4,       # a 1606h that ended before its last line
                R.HO_GIVE + "\r\n" + H.BANNER4):                      # a shell that writes no such line
        assert not restart_verdict(log), log
    leg = disk_files(False, first=("FIRST LINE",))["/RDCU/LEG.BAT"].split(b"\r\n")
    files = disk_files(False)
    assert b"LOCAL.BIN" in files["/RDCU/LEG.BAT"] and b"LOCAL.BIN" not in files["/RDCU/DOSLEG.BAT"]
    plain, local = files["/RDCU/PLAIN.BIN"], files["/RDCU/LOCAL.BIN"]
    assert len(plain) == len(local) and not any(plain[at:at + 512] == local[at:at + 512] for at in range(0, len(local), 512))
    assert leg[1:4] == [b"C:\\RDCU\\MARKS.COM", b"FIRST LINE", b"COPY /B %U%\\SRC.BIN C:\\RDCU\\IN.BIN > C:\\RDCU\\R1.TXT"]
    for raw, failed in ((b"RDCUHAND", set()), (b"WIN386  SWP", {"no swap file was made on the stick"}),
                        (b"\xE5IN386  SWP", {"no swap file was made on the stick"}),
                        (b"RDCUPAGE\1\0\0\0", {"no page of the program is on the stick"})):
        checks, pages = swap_verdict(raw)
        assert {name for name, passed in checks.items() if not passed} == failed and pages == (b"PAGE" in raw)
    returned, running = "RDCUWIN: 1605h return SIS returned CX=0000\r\n", "USB running in Windows\r\n"
    assert refused_at_start(returned + (REFUSED + "\r\n") * 2 + running) == 2
    for log in (returned + running, REFUSED + "\r\n" + returned + running, returned + running + REFUSED, returned + REFUSED, ""):
        assert not refused_at_start(log)
    for reading, drive in (("disk-start", "D:"), ("disk-cd", "K:"), ("disk", None)):
        a = SimpleNamespace(reading=reading, version=31, windows="w31")
        reached, ran = "Program Manager reached in the selected enhanced mode", "Windows ran the probe from %s" % drive
        good = b"PROGMAN ENHANCED 3.10\r\nFROM " + (drive or "C:").encode("ascii") + b"\\G7PROG.EXE\r\n"
        assert witness_checks(a, good) == {reached: True, **({ran: True} if drive else {})}
        assert not any(witness_checks(a, None).values()) and not any(witness_checks(a, b"").values())
        assert not witness_checks(a, good.replace(b"3.10", b"3.0"))[reached]
        if drive:
            for other in (good.replace(b"FROM " + drive.encode("ascii"), b"FROM C:"), good.split(b"FROM")[0]):
                assert witness_checks(a, other) == {reached: True, ran: False}
    page = b"PAGED 24 MB of 33000 KB, 9 turns, wrong pages 0\r\n"
    assert paged_enough(page, 16) and not paged_enough(page, 32) and not paged_enough(None, 16)
    assert not paged_enough(page, 24)       # as much as the PC has is not more
    paged_selfcheck(page)
    paging_gate_selfcheck()


def paging_gate_selfcheck():
    """No key is pressed on time alone: each use of the buffer waits for its own pass."""
    for passed in (True, False):
        # 30 blocks before each mark of the buffer; 20 more already logged when the host looks.
        log = "".join("LEG BLOCK\r\n" * 30 + "LEG BUFFER %d\r\n" % step for step in (1, 2))
        log += "LEG BLOCK\r\n" * 20
        guest = SimpleNamespace(a=SimpleNamespace(ram=16, reading="disk-paged-c"), ck={}, log=lambda: log, press=Mock(),
                                ob={}, wait_log=Mock(side_effect=lambda pattern, count, timeout:
                                                     passed or pattern != "LEG BLOCK"))
        with patch.object(time, "sleep"):
            paged_buffer(guest, "vga1")
        waited = [entry.args[1] for entry in guest.wait_log.call_args_list if entry.args[0] == "LEG BLOCK"]
        assert waited == [30 + 17, 60 + 17], waited
        assert [ok for name, ok in guest.ck.items() if name.startswith("more memory than")] == [passed] * 2
        assert guest.press.call_count == 2
        # Without the VM and the segment nothing was seen to be out of memory.
        assert not guest.ck["pages of the buffer were out of memory as use 1 began"]
        assert not guest.ck["the pages looked at are the buffer's"]
    residency_selfcheck()


def residency_selfcheck():
    """The pages are the buffer's, and a request counts only with some of them out of memory."""
    vm, high, segment = 0x80022000, 0xC1000000, 0x2345
    log = (P.say("VM", P.CREATE_VM, vm, 0) + P.say("SPAN", 0x23450, PAGED_PIECE) + "LEG SEGMENT %04X\r\nLEG BUFFER 1\r\nLEG BUFFER 2\r\nLEG BUFFER 3\r\n" % segment)
    pages, found = buffer_pages(log)
    assert found == vm and len(pages) == 13 and pages[0] == (0x24000, 0x24000 - 0x23450)
    assert all(not at % PAGE_BYTES and 0 <= offset <= PAGED_PIECE - PAGE_BYTES for at, offset in pages)
    assert buffer_pages(log + P.say("VM", P.CREATE_VM, vm + 4096, 0)) is None and buffer_pages("") is None

    held = "pages of the buffer were out of memory while the driver had the read"

    def run(out, start=0x23450, late=False, retried=0, log=log):
        """out: the looks from which on a page is out of memory, for ever; None: never. late: the
        hold is over by the look."""
        looks = [0]

        def monitor(line):
            address = int(line.split()[-1], 16)
            if line.startswith("x/1xw"):
                assert address == vm + 4
                looks[0] += 1
                return "80022004: 0x%08x\r\n" % high
            if line.startswith("gva2gpa"):
                lost = out is not None and looks[0] >= out and address == high + 0x25000
                return "Unmapped\r\n" if lost else "gpa: 0x%x\r\n" % (address - high)
            at = address - start
            return "%x:%s\r\n" % (address, "".join(" 0x%02x" % byte for byte in disk_data(1)[at:at + 16]))

        clock = [0]
        guest = SimpleNamespace(a=SimpleNamespace(ram=16, reading="disk-paged"), ck={}, ob={}, press=Mock(), q=Mock(),
                                log=lambda: log + (P.line_of("GO", 1) if late else "") + (
                                    "\r\nLEG BUFFER RETRY %d\r\n" % retried if retried else ""),
                                hmp=monitor, wait_log=Mock(return_value=True))
        with patch.object(time, "sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0] + 10)), \
             patch.object(time, "monotonic", side_effect=lambda: clock[0]):
            paged_buffer(guest, "vga1")
        assert [entry.args[0] for entry in guest.q.cmd.call_args_list] == ["stop", "cont"] * looks[0]
        return {name for name, passed in guest.ck.items() if not passed}

    assert not run(3)
    # A buffer that stays in memory the whole time, which passed before.
    assert run(None) == {held, *("pages of the buffer were out of memory as use %d began" % step for step in (1, 2))}
    assert run(3, late=True) == run(3, late=True, retried=2) == {held} and not run(3, retried=2)
    assert "pages of the buffer were out of memory as use 2 began" in run(None, retried=2)
    # The page that is away, 25000h, is not one of the request's; the mark was taken by another request.
    assert run(3, log=log.replace(P.say("SPAN", 0x23450, PAGED_PIECE), P.say("SPAN", 0x26000, 0x4000))) == {held}
    # A request that only touches the page, on neither end a whole one.
    assert not run(3, log=log.replace(P.say("SPAN", 0x23450, PAGED_PIECE), P.say("SPAN", 0x24650, 0x1000)))
    assert run(3, log=log.replace(P.say("SPAN", 0x23450, PAGED_PIECE), "")) == {held}
    assert run(3, 0x23460) == {"the pages looked at are the buffer's"}


def paged_selfcheck(page):
    """disk-paged-c works on the IDE disk and is judged there; the paging readings' DOS box is
    given longer than the others'."""
    assert work_drive("disk-paged-c", "D:") == "C:" and work_drive("disk-paged", "D:") == "D:"
    assert box_wait("disk-paged") == box_wait("disk-paged-c") == 600 and box_wait("disk") == 120
    piece = 59904
    local = {"/OUT.BIN": disk_data(2), "/RDCU/IN.BIN": disk_data(1), "/PAGED.BIN": disk_data(1)[:piece],
             "/RDCU/PAGEIN.BIN": disk_data(1)[piece:2 * piece], "/RDCU/PAGE.TXT": page,
             "/RDCU/R3.TXT": b"FC: no differences encountered\r\n"}
    # The stick holds only what was on it before Windows: the control wrote nothing to it.
    stick = {"SRC.BIN": disk_data(1), "STICK.TXT": (STICK_TEXT + "\r\n").encode("ascii")}
    for reading, passed in (("disk-paged-c", True), ("disk-paged", False)):
        guest = SimpleNamespace(dir="run", disk="disk", a=SimpleNamespace(ram=16), ck={}, ob={}, log=lambda: "")
        with patch.object(H, "get_file", lambda disk, name: local.get(name)), \
             patch.object(H, "get_vol", lambda image, name: stick.get(name)):
            compare_disks(guest, reading)
        assert guest.ck["written in Windows: every byte the same"] == passed
        assert guest.ck["written from the buffer after the paging: every byte the same"] == passed
        assert guest.ck["read into the buffer after the paging: every byte the same"]


def paged_enough(text, ram):
    """PAGEPROG.EXE filled at least the PC's whole memory, so that Windows had to page."""
    filled = re.match(rb"PAGED (\d+) MB ", text or b"")
    return bool(filled) and int(filled[1]) > ram


REFUSED = "RDCUWIN: drive request refused"        # the diagnostic shell, at each request of a drive it cannot serve


def refused_at_start(log):
    """How many requests of the stick's drive were refused between the hand-over and the driver's
    start in Windows; None without these two. Windows opens its swap file there (record 0010,
    section 9), and only disk-swap's Windows is given a file on that drive: every reading records
    the count, and that of disk-paged-c, whose Windows is given the same line with the IDE disk, has to
    be 0 for the count of disk-swap to be the swap file's."""
    begun, served = log.find("RDCUWIN: 1605h return"), log.find("USB running in Windows")
    return log[begun:served].count(REFUSED) if 0 <= begun < served else None


def swap_verdict(raw):
    """Whether the stick holds a swap file, there or deleted, or a page of PAGEPROG.EXE's."""
    pages = len(set(re.findall(rb"RDCUPAGE(....)", raw, re.S)))
    return {"no swap file was made on the stick": not re.search(rb"[W\xE5]IN386  SWP", raw),
            "no page of the program is on the stick": not pages}, pages


def compare_disks(g, reading):
    """After QEMU has ended: the files byte for byte, on both images."""
    stick, broken = os.path.join(g.dir, "stick1.img"), reading in LONG_COPY
    g.ob["requests of the stick refused while Windows' devices started"] = refused_at_start(g.log())

    def worked(name):
        """A file the DOS box wrote to the drive of its work."""
        return H.get_file(g.disk, "/" + name) if work_drive(reading, "U:") == "C:" else H.get_vol(stick, name)

    if reading == "disk-bios":
        P.note_torn(g, g.log())         # also where a wait for a mark was given up
        checks, g.ob["BIOS disk 81h in a DOS box"] = i13_verdict(
            {name: H.get_file(g.disk, "/RDCU/" + name) for name in I13_FILES}, g.first_sector,
            g.ob.get("offered BIOS disks", ()), g.stick_sectors)
        g.ck.update(checks)
        g.ck["the source on the stick is unchanged"] = H.get_vol(stick, "SRC.BIN") == disk_data(1)
        return
    for name in ("R1.TXT", "R2.TXT", "R3.TXT"):
        text = H.get_file(g.disk, "/RDCU/" + name)
        g.ob[name] = text.decode("cp437", "replace")[-300:] if text is not None else None
    g.ck["read in Windows: every byte the same"] = H.get_file(g.disk, "/RDCU/IN.BIN") == disk_data(1)
    g.ck["the source on the stick is unchanged"] = H.get_vol(stick, "SRC.BIN") == disk_data(1)
    g.ck["the small file on the stick is unchanged"] = (
        H.get_vol(stick, "STICK.TXT") == (STICK_TEXT + "\r\n").encode("ascii"))
    if reading in SMART:
        g.ck["written in DOS just before Windows: every byte the same"] = H.get_vol(stick, "BEFORE.BIN") == disk_data(5)
        g.ck["written as Windows was told to end, and whole after SMARTDRV's last write in Windows or DOS: every byte the same"] = H.get_vol(stick, "OWEDW.BIN") == disk_data(7)[:OWED_BYTES]
    if reading == "disk-late":
        second = os.path.join(g.dir, "stick2.img")
        g.ck["read from the late stick: every byte the same"] = H.get_file(g.disk, "/RDCU/LATE.BIN") == disk_data(6)
        g.ck["written to the late stick: every byte the same"] = H.get_vol(second, "LATEOUT.BIN") == disk_data(2)
        g.ck["the late stick's file is unchanged"] = H.get_vol(second, "LATE.BIN") == disk_data(6)
    if reading == "disk-two":
        g.ck["written by the second box: every byte the same"] = (
            H.get_vol(stick, "OUT2.BIN") == disk_data(3, PULL_TIMES // 2))
    if reading in PAGING:
        text = H.get_file(g.disk, "/RDCU/PAGE.TXT")
        g.ob["PAGE.TXT"] = text.decode("ascii", "replace") if text is not None else None
        whole = bool(text) and bool(re.match(rb"PAGED [1-9]\d* MB .*, wrong pages 0\r\n", text))
        g.ck["every page came back the same" if reading == "disk-paged" else
             "the memory Windows gave the program came back the same"] = whole
    if reading in ("disk-paged", "disk-paged-c"):
        g.ck["more memory was filled than the PC has"] = paged_enough(text, g.a.ram)
        piece = PAGED_PIECE
        g.ck["written from the buffer after the paging: every byte the same"] = (
            worked("PAGED.BIN") == disk_data(1)[:piece])
        g.ck["read into the buffer after the paging: every byte the same"] = (
            H.get_file(g.disk, "/RDCU/PAGEIN.BIN") == disk_data(1)[piece:2 * piece])
    if reading == "disk-swap":
        # USB drives answer "not ready" until Windows has started, so it can open no swap file
        # there (record 0010). A deleted file would leave its entry and its pages on the stick.
        # With no other swap file Windows has nowhere to page, and the reading does not show paging:
        # that is disk-paged's.
        checks, g.ob["pages found on the stick"] = swap_verdict(Path(stick).read_bytes())
        g.ck.update(checks)
        # Where Windows paged instead is its own affair, so this is told and not judged.
        g.ob["more memory was filled than the PC has"] = paged_enough(text, g.a.ram)
        g.ck["the drive was asked for while Windows' devices started, and refused"] = bool(refused_at_start(g.log()))
    if broken:
        told, whole = "1 file" in (g.ob["R2.TXT"] or ""), H.get_vol(stick, "OUT.BIN") == disk_data(2, PULL_TIMES)
        g.ck["no copy was reported as done that is not whole"] = whole or not told
        g.ck["the copy had not ended when it was cut off"] = not told and not whole
        if reading == "disk-close":             # DOS closes the file of an ended program with what it holds
            g.ck["what is left of the copy is right"] = disk_data(2, PULL_TIMES).startswith(H.get_vol(stick, "OUT.BIN") or b"")
        if reading == "disk-pull":
            g.ck["DOS said that the copy failed"] = "0 file(s) copied" in (g.ob["R2.TXT"] or "")
    else:
        g.ck["written in Windows: every byte the same"] = worked("OUT.BIN") == disk_data(2)
        if reading not in ("disk-reset", "disk-smart-bios"):    # which end at the restart, and with the disk away
            g.ck["written in DOS after Windows: every byte the same"] = H.get_vol(stick, "AGAIN.BIN") == disk_data(2)
        g.ck["compared in Windows: no differences"] = "no differences" in (g.ob["R3.TXT"] or "")


# ---- disk-cd: a CD in Windows. RDCUCD.SYS stands beside the DOS driver and CDT.COM
# (cdtest.asm) beside the probe; the base image has the MSCDEX of its MS-DOS 6.22.
CD_LETTER = "K:"
CD_AUDIO = "P 00000000 00000096"


def cd_discs(reading="disk-cd"):
    """The files of the two discs."""
    first = {"README.TXT": b"RDCU CD: the first disc\r\n", "SRC.BIN": disk_data(11)}
    if reading == "disk-cd-close":
        first["SRC.BIN"] = disk_data(11, PULL_TIMES)
    if reading == "disk-cd-two":
        first["SRC.BIN"], first["TWO.BIN"] = disk_data(11, 4), disk_data(12, 4)
    if reading == "disk-cd-dvd":
        # More than a CD holds, so that QEMU's drive reports a DVD; the files read lie above it.
        first["AAA.BIN"] = bytes(750 << 20)
    second = {"README.TXT": b"RDCU CD: the second disc\r\n", "NEW.BIN": disk_data(12)}
    if reading == "disk-cd-empty":
        # What the drive holds when it is plugged in again: nothing of it was read before.
        return (first, second, {"README.TXT": b"RDCU CD: the third disc\r\n", "THIRD.BIN": disk_data(13)})
    return (first, second)


def tray_open(g):
    """QEMU's own word on the drive, whatever the driver told DOS."""
    return next(row.get("tray_open") for row in g.q.cmd("query-block") if row["device"] == g.cd_id)


def cd_how(a):
    """(on the IDE bus, SHSUCDX for MSCDEX, the requests written to port E9h by CDSPY.SYS)."""
    reading = getattr(a, "reading", "disk-cd")
    return (reading == "disk-cd-mci-ide" or getattr(a, "cd_ide", False),
            reading == "disk-cd-shsu" or getattr(a, "cd_shsu", False), getattr(a, "cd_spy", False))


def cd_lines(reading):
    """The batch files of the CD readings other than the first: {name: lines}."""
    def cdt(args, name):
        return r"C:\RDCU\CDT.COM %s %s > C:\RDCU\%s.TXT" % (CD_LETTER[0], args, name)
    mark = lambda name: r"C:\RDCU\%s.COM" % name
    if reading == "disk-cd-close":
        return {"LEG": ("@ECHO OFF", mark("MARKS"), r"COPY /B K:\SRC.BIN C:\RDCU\IN.BIN > C:\RDCU\R1.TXT",
                        mark("MARKC"), "EXIT")}
    if reading == "disk-cd-two":
        return {"LEG": ("@ECHO OFF", mark("MARKS"), r"COPY /B K:\SRC.BIN C:\RDCU\IN.BIN > C:\RDCU\R1.TXT",
                        mark("MARKD"), "EXIT"),
                "LEG2": ("@ECHO OFF", mark("MARK2"), r"COPY /B K:\TWO.BIN C:\RDCU\IN2.BIN > C:\RDCU\R2.TXT",
                         mark("MARKE"), "EXIT")}
    if reading == "disk-cd-empty":
        return {"LEG": ("@ECHO OFF", mark("MARKS"), r"DIR K:\ > C:\RDCU\D1.TXT", mark("MARKC"), "PAUSE",
                        cdt("I 06", "C1"), cdt("I 0A", "C2"), mark("MARKW"), "PAUSE",
                        r"DIR K:\ > C:\RDCU\D2.TXT", r"COPY /B K:\NEW.BIN C:\RDCU\NEW.BIN > C:\RDCU\R1.TXT",
                        mark("MARK2"), "PAUSE", cdt("I 06", "C3"), cdt("I 0A", "C4"), mark("MARKE"), "PAUSE",
                        cdt("I 06", "C5"), r"DIR K:\ > C:\RDCU\D3.TXT",
                        r"COPY /B K:\THIRD.BIN C:\RDCU\THIRD.BIN > C:\RDCU\R2.TXT", mark("MARKD"), "EXIT")}
    return {}


def cd_files(a, config, autoexec, ini):
    """The guest's files: the CD device after the driver, MSCDEX, and the DOS box's work. The
    probe is named on the CD alone, and its mark names the file it was run from (witness_checks)."""
    reading = getattr(a, "reading", "disk-cd")
    def cdt(args, name):
        return r"C:\RDCU\CDT.COM %s %s > C:\RDCU\%s.TXT" % (CD_LETTER[0], args, name)
    lines = (
        "@ECHO OFF", r"C:\RDCU\MARKS.COM", r"DIR K:\ > C:\RDCU\D1.TXT",
        r"COPY /B K:\SRC.BIN C:\RDCU\IN.BIN > C:\RDCU\R1.TXT",
        r"FC /B K:\SRC.BIN C:\RDCU\IN.BIN > C:\RDCU\R2.TXT",
        cdt("I 06", "C1"), cdt("I 08", "C2"), cdt("I 0A", "C3"), cdt(CD_AUDIO, "C4"),
        cdt("O 01 01", "C5"), cdt("O 00", "C6"), cdt("O 01 00", "C7"),
        r"C:\RDCU\MARKC.COM", "PAUSE", r"DIR K:\ > C:\RDCU\D2.TXT",
        r"COPY /B K:\NEW.BIN C:\RDCU\NEW.BIN > C:\RDCU\R3.TXT",
        cdt("O 00", "C8"), cdt("I 06", "C9"), r"C:\RDCU\MARKD.COM", "EXIT")
    lines = [line.replace("K:", CD_LETTER) for line in lines]
    batches = cd_lines(reading) or {"LEG": lines}
    batches = {name: [line.replace("K:", CD_LETTER) for line in rows] for name, rows in batches.items()}
    config += "DEVICE=C:\\RDCU\\RDCUCD.SYS\r\n"
    boot = autoexec.split("\r\n")
    ide, shsu, spy = cd_how(a)
    device = "IDECD01" if ide else "RDCUCD01"
    if ide:
        # A control: the CD on the IDE bus with UDVD2.SYS, so that no USB serves it.
        config += "DEVICE=C:\\RDCU\\UDVD2.SYS /D:IDECD01\r\n"
    boot.insert(next(i for i, line in enumerate(boot) if line.startswith("ECHO " + H.MARK)),
                r"C:\RDCU\SHSUCDX.COM /D:%s,%s" % (device, CD_LETTER[0]) if shsu else
                r"C:\DOS\MSCDEX.EXE /D:%s /L:%s" % (device, CD_LETTER[0]))
    if spy:
        # CDSPY.SYS stands between the redirector and the driver and writes each request.
        config += "DEVICE=C:\\RDCU\\CDSPY.SYS %s\r\n" % device
        boot = [line.replace("/D:" + device, "/D:SPYCD01") if "CDX" in line.upper() or "MSCDEX" in line else line
                for line in boot]
    run = {"disk-cd-two": r"C:\RDCU\LEG.BAT C:\RDCU\LEG2.BAT", "disk-cd-mci": r"C:\RDCU\MCIT.EXE",
           "disk-cd-mci-ide": r"C:\RDCU\MCIT.EXE"}
    ini = R.ini_set(ini, "windows", "run", CD_LETTER + r"\G7PROG.EXE " + run.get(reading, r"C:\RDCU\LEG.BAT"))
    extra = {"/RDCU/%s.BAT" % name: ("\r\n".join(rows) + "\r\n").encode("ascii")
             for name, rows in batches.items()}
    if spy:
        extra["/RDCU/CDSPY.SYS"] = Path(a.probe).with_name("CDSPY.SYS").read_bytes()
    if shsu:
        extra["/RDCU/SHSUCDX.COM"] = Path(a.probe).with_name("SHSUCDX.COM").read_bytes()
    if ide:
        extra["/RDCU/UDVD2.SYS"] = Path(a.probe).with_name("UDVD2.SYS").read_bytes()
    if reading in ("disk-cd-mci", "disk-cd-mci-ide"):
        extra["/RDCU/MCIT.EXE"] = Path(a.probe).with_name("MCIT.EXE").read_bytes()
        extra["/WINDOWS/SYSTEM/MCICDA.DRV"] = Path(a.probe).with_name("MCICDA.DRV").read_bytes()
    return {"/CONFIG.SYS": config.encode("ascii"), "/AUTOEXEC.BAT": "\r\n".join(boot).encode("ascii"),
            "/WINDOWS/WIN.INI": ini.encode("cp437"),
            "/RDCU/RDCUCD.SYS": Path(a.driver, "RDCUCD.SYS").read_bytes(),
            "/RDCU/CDT.COM": Path(a.probe).with_name("CDT.COM").read_bytes(),
            **extra,
            "/RDCU/MARKS.COM": e9_program("LEG START"), "/RDCU/MARKC.COM": e9_program("LEG CHANGE"),
            "/RDCU/MARKW.COM": e9_program("LEG WRITE"), "/RDCU/MARK2.COM": e9_program("LEG SECOND"),
            "/RDCU/MARKE.COM": e9_program("LEG SECOND ENDED"), "/RDCU/MARKD.COM": e9_program("LEG DONE")}


# What ends a command of the drive: its answer, its cancelling, a reset.
CD_ENDS = ("usb_msd_cmd_complete", "usb_msd_cmd_cancel", "usb_msd_reset")
CD_TRACE = ("scsi_req_parsed", "scsi_req_parsed_lba", *CD_ENDS)
CD_CAPACITY = 360000            # sectors of 2048 bytes: the most an 80 minute CD holds
SCSI_READ = re.compile(rb"scsi_req_parsed_lba .*?\bcommand (40|168|190) lba (\d+)")


def iso_extent(path, name):
    """(first sector, sectors) of a file of an image cdrun.mkiso wrote."""
    import pycdlib
    iso = pycdlib.PyCdlib()
    iso.open(path)
    try:
        record = iso.get_record(iso_path="/%s;1" % name)
        return record.extent_location(), (record.get_data_length() + 2047) // 2048
    finally:
        iso.close()


def trace_bytes(g):
    try:
        return (Path(g.dir) / "kbc.trace").read_bytes()
    except FileNotFoundError:
        return b""


def cd_reads(trace):
    """The first sector of each read the drive was asked for, in order, and that of the read
    still unended at the end, or None. The drive takes one command at a time."""
    reads, outstanding = [], None
    for line in trace.splitlines():
        asked = SCSI_READ.search(line)
        if asked:
            outstanding = int(asked[2])
            reads.append(outstanding)
        elif any(name.encode("ascii") + b" " in line for name in CD_ENDS):
            outstanding = None
    return reads, outstanding


SCSI_LENGTH = re.compile(rb"scsi_req_parsed target .*?\blength (\d+)")


def cd_ranges(trace):
    """(first sector, sectors) of each read, in order: the length is the command's, traced
    just ahead of its first sector."""
    ranges, length = [], 0
    for line in trace.splitlines():
        size = SCSI_LENGTH.search(line)
        if size:
            length = int(size[1])
        asked = SCSI_READ.search(line)
        if asked:
            ranges.append((int(asked[2]), max(1, length // 2048)))
    return ranges


def within(sector, extent):
    return sector is not None and extent[0] <= sector < extent[0] + extent[1]


def cd_overlap(ranges, one, two):
    """Each file's reading began before the whole of the other had been asked for: request by
    request, not by the marks around the two COPY commands, which overlap also where one
    waits for the other. A sector asked for again counts for nothing."""
    def span(extent):
        needed, first = set(range(extent[0], extent[0] + extent[1])), None
        for i, (sector, count) in enumerate(ranges):
            part = needed.intersection(range(sector, sector + count))
            if part:
                first = i if first is None else first
                needed -= part
                if not needed:
                    return first, i
        return None

    first, second = span(one), span(two)
    return bool(first and second) and first[0] < second[1] and second[0] < first[1]


def cd_asked(trace, extent):
    """How many reads of the file the drive was asked for."""
    return sum(within(sector, extent) for sector in cd_reads(trace)[0])


CD_RATE = 600000                # slow enough that a copy still runs when the box is closed
CD_HELD_RATE = 16384            # one read of the drive takes seconds


def cd_rate(g, rate):
    g.q.cmd("block_set_io_throttle", device=g.cd_id, bps=rate, bps_rd=0, bps_wr=0, iops=0, iops_rd=0,
            iops_wr=0)


CD_CLOSING_READS = 3            # of the hundreds that the file takes, at seconds each while the drive is slow


def closed_soon(held, asked):
    return held is not None and held <= asked <= held + CD_CLOSING_READS


def press_with_read_held(g, extent, press, timeout=60):
    """Slow the drive so far that a read lasts for seconds, wait for one of the file that stays
    unanswered, and press(). The count of the file's reads asked for by then, or None where
    none was held across the key; press() is called either way. The drive stays slow: the caller restores it
    once the keys have had their effect. That the box closed during that read is shown by
    the copy asking for hardly more (cd_asked)."""
    cd_rate(g, CD_HELD_RATE)
    deadline = time.monotonic() + timeout
    held = None
    while True:
        trace = trace_bytes(g)[g.cd_from:]
        if within(cd_reads(trace)[1], extent):
            time.sleep(0.3)
            if trace_bytes(g)[g.cd_from:] == trace:
                held = cd_asked(trace, extent)
                break
        if time.monotonic() >= deadline:
            break
        time.sleep(0.05)
    press()
    # Sent within that read: up to the key the drive had neither answered it nor been asked another.
    # QEMU writes the key into the same trace, so their order is known; what ends the read after the
    # key is the closing box's or the drive's doing.
    since = trace_bytes(g)[g.cd_from:][len(trace):]
    key = next((match for match in PS2_DOWN.finditer(since) if int(match[1]) == ENTER_CODE), None)
    before = since[:key.start()] if key else since
    ran_on = any(name.encode("ascii") in before for name in CD_ENDS) or bool(SCSI_READ.search(before))
    return held if key and not ran_on else None


def change_disc(g, path):
    drive = getattr(g, "cd_id", "cd_d")
    try:
        g.q.cmd("eject", device=drive, force=True)
        time.sleep(2)
        g.q.cmd("blockdev-change-medium", device=drive, filename=path, format="raw",
                **{"read-only-mode": "read-only"})
    except RuntimeError as error:
        g.ob["the disc not changed"] = str(error)
        return False
    time.sleep(4)
    return True


def read_cd(g, usb, ctl, ports):
    """A CD that MSCDEX has before Windows, read by Windows and in a DOS box, its disc changed
    there and ejected, and read by DOS again."""
    import cdrun as C
    g.a.cd = "storage"
    reading = g.a.reading
    discs = []
    for n, files in enumerate(cd_discs(reading), 1):
        discs.append(os.path.join(g.dir, "cd%d.iso" % n))
        C.mkiso(discs[-1], {**files, "G7PROG.EXE": Path(g.a.probe).read_bytes()}, "RDCUCD")
    if reading == "disk-cd-dvd":
        extent = g.ob["SRC.BIN's first sector and sectors"] = iso_extent(discs[0], "SRC.BIN")
        g.ck["the file read lies beyond a CD's capacity"] = extent[0] >= CD_CAPACITY
        g.cd_sectors = os.path.getsize(discs[0]) // 2048
    if reading in ("disk-cd-close", "disk-cd-two"):
        g.cd_extents = [iso_extent(discs[0], name) for name in
                        (("SRC.BIN",) if reading == "disk-cd-close" else ("SRC.BIN", "TWO.BIN"))]
    g.start(["secondary-vga,id=vga1"] + ctl +
            ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]] +
            C.cd_devices(g.a, ports[1], "cd_d", "cd0"),
          extra=["-drive", C.cd_drive("cd_d", discs[0]) + (
              # slow enough that a copy is still running when the box is closed, or beside another
              ",throttling.bps-total=%d" % CD_RATE if reading in ("disk-cd-close", "disk-cd-two") else "")] +
          (["-drive", "if=ide,index=2,id=cd_i,media=cdrom,readonly=on,file=%s" % discs[0]]
           if cd_how(g.a)[0] else []))
    if not g.boot(timeout=120):
        return
    g.cd_id = "cd_i" if cd_how(g.a)[0] else "cd_d"
    g.cmd(usb, "TYPE %s\\README.TXT" % CD_LETTER, ["the first disc"], "the CD read before Windows", usb=True)
    if reading == "disk-cd-plain":
        # No Windows: what the redirector answers across a change of disc in plain DOS.
        g.cmd(None, "DIR %s\\" % CD_LETTER, ["SRC"], "the first disc listed in DOS")
        g.ck["the disc changed"] = change_disc(g, discs[1])
        g.cmd(None, "DIR %s\\" % CD_LETTER, ["NEW"], "the second disc listed in DOS")
        g.cmd(usb, "TYPE %s\\README.TXT" % CD_LETTER, ["the second disc"], "the second disc read in DOS",
              usb=True)
        g.ending()
        return
    if reading in ("disk-cd", "disk-cd-dvd", "disk-cd-shsu"):
        g.cmd(None, "C:\\RDCU\\CDT.COM %s %s > C:\\RDCU\\C0.TXT" % (CD_LETTER[0], CD_AUDIO), [],
              "an audio request in DOS")
    g.type(None, "CLS\n")
    time.sleep(1)
    mark = len(g.log())
    g.cd_from = len(trace_bytes(g))         # the reads from here on are Windows'
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    if reading not in ("disk-cd", "disk-cd-dvd", "disk-cd-shsu"):
        cd_other(g, usb, ports, discs, mark)
        return
    g.ck["the DOS box ran"] = g.wait_log("LEG START", 1, 120)
    g.ck["the DOS box read the first disc"] = g.wait_log("LEG CHANGE", 1, 300)
    screen(g, "cd-change")
    if g.ck["the DOS box read the first disc"]:
        g.ck["the drive stayed closed while its door was locked"] = tray_open(g) is False
        g.ck["the disc changed inside Windows"] = change_disc(g, discs[1])
        g.press(None, "spc")
    g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 1, 300)
    g.ck["the drive's tray opened at the eject"] = tray_open(g) is True
    screen(g, "cd-end")
    cd_ending(g, usb, discs, mark)


def cd_other(g, usb, ports, discs, mark):
    """The CD readings with work of their own inside Windows."""
    reading = g.a.reading
    if reading in ("disk-cd-mci", "disk-cd-mci-ide"):
        g.ck["the MCI program ran"] = g.wait_log("MCI DONE", 1, 300)
        screen(g, "cd-mci")
        cd_ending(g, usb, discs, mark)
        return
    g.ck["the DOS box ran"] = g.wait_log("LEG START", 1, 180)
    if reading == "disk-cd-close":
        time.sleep(4)
        g.press(None, "alt", "spc")
        time.sleep(0.3)
        g.press(None, "c")
        time.sleep(5)
        screen(g, "cd-closed")
        # Enter answers Windows' question and closes the box, while a read of the file is held.
        g.cd_held = press_with_read_held(g, g.cd_extents[0], lambda: g.press(None, "ret"))
        g.ck["a read of the file was unanswered when the closing key was pressed"] = g.cd_held is not None
        time.sleep(5)
        cd_rate(g, CD_RATE)
    if reading == "disk-cd-two":
        g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 1, 600)
        g.ck["the second DOS box finished"] = g.wait_log("LEG SECOND ENDED", 1, 600)
        trace = trace_bytes(g)[g.cd_from:]
        g.ob["reads of the two files"] = [cd_asked(trace, extent) for extent in g.cd_extents]
        g.ck["the reads of the two files were interleaved"] = cd_overlap(cd_ranges(trace), *g.cd_extents)
    if reading == "disk-cd-empty":
        def step(seen, act, label):
            g.ck[label] = g.wait_log(seen, 1, 300)
            if g.ck[label]:
                time.sleep(2)
                act()
                time.sleep(6)
                g.press(None, "spc")

        def eject():
            g.q.cmd("eject", device="cd_d", force=True)

        def insert():
            g.q.cmd("blockdev-change-medium", device="cd_d", filename=discs[1], format="raw",
                    **{"read-only-mode": "read-only"})

        def pull():
            g.q.cmd("device_del", id="cd0")
            # The DOS box waits at PAUSE: the drive is gone before it asks again. An attached
            # drive with no disc and its tray open can answer as a missing one does.
            deadline = time.monotonic() + 10
            while re.search(r"ID: cd0\b", g.hmp("info usb")) and time.monotonic() < deadline:
                time.sleep(0.2)
            g.ck["the drive left QEMU's USB bus"] = not re.search(r"ID: cd0\b", g.hmp("info usb"))

        def plug():
            g.ob["drive_add"] = g.hmp("drive_add 0 if=none,id=cd_e,media=cdrom,readonly=on,file=%s" % discs[2])
            g.q.cmd("device_add", driver="usb-storage", id="cd1", drive="cd_e", bus="hc0.0", port=ports[1])
            time.sleep(8)

        step("LEG CHANGE", eject, "the disc was taken out")
        step("LEG WRITE", insert, "a disc was put in")
        step("LEG SECOND", pull, "the drive was pulled")
        step("LEG SECOND ENDED", plug, "the drive was plugged in again")
        g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 1, 300)
    screen(g, "cd-end")
    cd_ending(g, usb, discs, mark)


def cd_ending(g, usb, discs, mark):
    reading = g.a.reading
    log = g.log()[mark:]
    g.ob["Windows log"] = [line for line in log.splitlines() if not TRACE_MARKERS.match(line)][-60:]
    g.ck["no failure logged inside Windows"] = not re.search(r"cut off|did not start|ran out|served late|given up", log)
    # Windows ends only where no DOS box runs: a closed box needs no mark of its end.
    if reading != "disk-cd-close" and not g.ck.get("the DOS box finished", g.ck.get("the MCI program ran")):
        return
    time.sleep(4)
    exit_mark = len(g.log())
    g.press(usb, "alt", "f4")
    time.sleep(3)
    screen(g, "cd-exit")
    g.press(usb, "ret")
    g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    g.ob["exit log"] = g.log()[exit_mark:].splitlines()[-40:]
    g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    if reading == "disk-cd-close":
        # The mark after the COPY: a copy that ran to its end writes it.
        g.ck["the closed box did not end its work"] = "LEG CHANGE" not in g.log()[mark:]
        # Windows acts on the key a moment later, and the box may ask for the next part or two until then.
        # One that lived on would ask for all the rest.
        asked = g.ob["reads of the file by the key, and in all"] = [
            g.cd_held, cd_asked(trace_bytes(g)[g.cd_from:], g.cd_extents[0])]
        g.ck["the copy went on no further than the closing took"] = closed_soon(*asked)
    if not g.ck["returned to DOS"]:
        return
    g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
    time.sleep(4)
    if reading in ("disk-cd", "disk-cd-dvd", "disk-cd-shsu"):
        g.ck["the first disc back"] = change_disc(g, discs[0])
        g.cmd(usb, "TYPE %s\\README.TXT" % CD_LETTER, ["the first disc"], "the CD read after Windows", usb=True)
        g.cmd(None, "FC /B %s\\SRC.BIN C:\\RDCU\\IN.BIN" % CD_LETTER, ["no differences"],
              "DOS finds the file read in Windows the same", timeout=120)
    elif reading in ("disk-cd-close", "disk-cd-two"):
        g.cmd(usb, "TYPE %s\\README.TXT" % CD_LETTER, ["the first disc"], "the CD read after Windows", usb=True)
    g.ending()


def cd_answer(text):
    """The status word and the control block of a CDT.COM line, None without one."""
    found = re.search(rb"CDT \w ST=([0-9A-F]{4})(?: CB=((?:[0-9A-F]{2} ?){11}))?", text or b"")
    return found and (int(found[1], 16), bytes.fromhex((found[2] or b"").decode("ascii")))


def cd_verdict(files, reading="disk-cd", sectors=None):
    """The checks of what the DOS box left, by file name; None where there is no file."""
    first, second = cd_discs()
    status = {name: cd_answer(files.get(name + ".TXT")) or (None, b"") for name in ("C%d" % n for n in range(10))}
    drive = [int.from_bytes(status[name][1][1:5], "little") for name in ("C1", "C9")]

    def listed(name, disc, other):
        text = files.get(name) or b""
        return all(part in text for part in disc.split()) and not re.search(rb"\b%s\b" % other.split()[0], text)

    dvd = {}
    if reading == "disk-cd-dvd":
        dvd["the volume size is the DVD image's"] = (
            status["C2"][0] == 0x0100 and sectors is not None and sectors > CD_CAPACITY and
            int.from_bytes(status["C2"][1][1:5], "little") == sectors)
    return {
        **dvd,
        "the first disc listed in Windows": listed("D1.TXT", b"SRC BIN", b"NEW BIN"),
        "read in Windows: every byte the same": files.get("IN.BIN") == first["SRC.BIN"],
        "compared in Windows: no differences": b"no differences" in (files.get("R2.TXT") or b""),
        "device status and volume size answered": (
            status["C1"][0] == status["C2"][0] == 0x0100 and not drive[0] & 0x0801 and
            int.from_bytes(status["C2"][1][1:5], "little") * 2048 > len(first["SRC.BIN"])),
        "the disc's tracks answered": status["C3"][0] == 0x0100 and status["C3"][1][1:3] == b"\1\1",
        "an audio request answered as in DOS": status["C0"][0] is not None and status["C4"] == status["C0"],
        "the locked door refuses an eject": [status[n][0] for n in ("C5", "C6", "C7")] == [0x0100, 0x8102, 0x0100],
        "the second disc listed after the change": listed("D2.TXT", b"NEW BIN", b"SRC BIN"),
        "read from the second disc: every byte the same": files.get("NEW.BIN") == second["NEW.BIN"],
        "ejected in Windows, the drive says so": (
            status["C8"][0] == status["C9"][0] == 0x0100 and drive[1] & 0x0800 != 0),
    }


def cd_other_verdict(reading, files):
    """The checks of what the other CD readings left."""
    first, second, *third = cd_discs(reading)
    text = lambda name: files.get(name) or b""
    answer = lambda name: cd_answer(files.get(name)) or (0, b"")
    if reading == "disk-cd-close":
        return {"the copy was cut short": len(text("IN.BIN")) < len(first["SRC.BIN"]),
                "no copy was reported as done": b"1 file" not in text("R1.TXT"),
                "what is left of the copy is right": first["SRC.BIN"].startswith(text("IN.BIN"))}
    if reading == "disk-cd-two":
        return {"the first box read every byte the same": files.get("IN.BIN") == first["SRC.BIN"],
                "the second box read every byte the same": files.get("IN2.BIN") == first["TWO.BIN"]}
    if reading == "disk-cd-empty":
        device = lambda name: int.from_bytes(answer(name)[1][1:5], "little")
        # 0x0100 answers also for a drive that is not there: bit 0 (door open) and bit 11 (no
        # disc) of the device status tell the states apart.
        no_disc = lambda name: answer(name)[0] == 0x0100 and device(name) & 0x800
        no_drive = lambda name: answer(name)[0] == 0x0100 and device(name) & 0x801 == 0x801
        with_disc = lambda name: answer(name)[0] == 0x0100 and len(answer(name)[1]) == 11 and not device(name) & 0x801
        return {
            "the disc listed before it was taken out": b"SRC" in text("D1.TXT"),
            "no disc: the device status says so": bool(no_disc("C1.TXT")),
            "no disc: the tracks are refused": bool(answer("C2.TXT")[0] & 0x8000),
            "the disc put in is listed": b"NEW" in text("D2.TXT"),
            "read from the disc put in: every byte the same": files.get("NEW.BIN") == second["NEW.BIN"],
            "drive gone: the device status says so": bool(no_drive("C3.TXT")),
            "drive gone: the tracks are refused": bool(answer("C4.TXT")[0] & 0x8000),
            "the drive plugged in again has its disc": bool(with_disc("C5.TXT")) and b"THIRD" in text("D3.TXT"),
            "read from the drive plugged in again: every byte the same":
                files.get("THIRD.BIN") == third[0]["THIRD.BIN"],
        }
    if reading in ("disk-cd-mci", "disk-cd-mci-ide"):
        rows = [line.split("|") for line in text("MCI.TXT").decode("cp437", "replace").splitlines()]
        said = {}
        for row in rows:
            if len(row) == 3:
                said.setdefault(row[0], (row[1], row[2].strip()))
        ok = lambda cmd: said.get(cmd, ("x", ""))[0] == "0"
        return {"MCI opened the drive": ok("open cdaudio wait"),
                "MCI finds the disc": said.get("status cdaudio media present wait") == ("0", "true"),
                "MCI reads one track": said.get("status cdaudio number of tracks wait") == ("0", "1"),
                "MCI closed the drive": ok("close cdaudio wait")}
    return {}


def compare_cd(g):
    """After QEMU has ended: the files the DOS box left."""
    if g.a.reading not in ("disk-cd", "disk-cd-dvd", "disk-cd-shsu"):
        names = ["D1.TXT", "D2.TXT", "D3.TXT", "IN.BIN", "IN2.BIN", "NEW.BIN", "THIRD.BIN", "R1.TXT", "MCI.TXT",
                 *("C%d.TXT" % n for n in range(1, 6))]
        files = {name: H.get_file(g.disk, "/RDCU/" + name) for name in names}
        g.ob["the DOS box's texts"] = {name: data.decode("cp437", "replace")[-900:] for name, data in files.items()
                                       if name.endswith(".TXT") and data is not None}
        g.ck.update(cd_other_verdict(g.a.reading, files))
        return
    names = ["D1.TXT", "D2.TXT", "IN.BIN", "NEW.BIN", "R1.TXT", "R2.TXT", "R3.TXT", *("C%d.TXT" % n for n in range(10))]
    files = {name: H.get_file(g.disk, "/RDCU/" + name) for name in names}
    g.ob["the DOS box's texts"] = {name: text.decode("cp437", "replace")[-300:] for name, text in files.items()
                                   if name.endswith(".TXT") and text is not None}
    g.ck.update(cd_verdict(files, g.a.reading, getattr(g, "cd_sectors", None)))


def cd_selfcheck():
    def answer(kind, status, block=b""):
        block = b" CB=" + b"".join(b"%02X " % byte for byte in block.ljust(11, b"\0")) if kind in b"IO" else b""
        return b"CDT %s ST=%04X%s\r\n" % (kind, status, block)

    first, second = cd_discs()
    good = {
        "D1.TXT": b"README   TXT   25\r\nSRC      BIN  1,500,000\r\n", "D2.TXT": b"README   TXT   26\r\nNEW      BIN  1,500,000\r\n",
        "IN.BIN": first["SRC.BIN"], "NEW.BIN": second["NEW.BIN"], "R2.TXT": b"FC: no differences encountered\r\n",
        "C0.TXT": answer(b"P", 0x8108), "C4.TXT": answer(b"P", 0x8108),
        "C1.TXT": answer(b"I", 0x0100, b"\x06\x06\x02"), "C2.TXT": answer(b"I", 0x0100, b"\x08\x80\x03"),
        "C3.TXT": answer(b"I", 0x0100, b"\x0A\x01\x01"), "C5.TXT": answer(b"O", 0x0100, b"\1\1"),
        "C6.TXT": answer(b"O", 0x8102), "C7.TXT": answer(b"O", 0x0100, b"\1"), "C8.TXT": answer(b"O", 0x0100),
        "C9.TXT": answer(b"I", 0x0100, b"\x06\x07\x0A"),
    }
    assert all(cd_verdict(good).values()), cd_verdict(good)
    assert not any(cd_verdict({}).values())
    stale = bytearray(good["IN.BIN"])
    stale[-1] ^= 1
    for name, text, check in (
            ("IN.BIN", bytes(stale), "read in Windows: every byte the same"),
            ("NEW.BIN", good["IN.BIN"], "read from the second disc: every byte the same"),
            ("D2.TXT", good["D1.TXT"], "the second disc listed after the change"),
            ("D1.TXT", b"File not found\r\n", "the first disc listed in Windows"),
            ("R2.TXT", b"0000: 01 02\r\n", "compared in Windows: no differences"),
            ("C1.TXT", answer(b"I", 0x0100, b"\x06\x07\x0A"), "device status and volume size answered"),
            ("C2.TXT", answer(b"I", 0x8102), "device status and volume size answered"),
            ("C3.TXT", answer(b"I", 0x8102), "the disc's tracks answered"),
            ("C4.TXT", answer(b"P", 0x8102), "an audio request answered as in DOS"),
            ("C0.TXT", None, "an audio request answered as in DOS"),
            ("C6.TXT", answer(b"O", 0x0100), "the locked door refuses an eject"),
            ("C8.TXT", answer(b"O", 0x8102), "ejected in Windows, the drive says so"),
            ("C9.TXT", good["C1.TXT"], "ejected in Windows, the drive says so")):
        failed = [name for name, passed in cd_verdict({**good, name: text}).items() if not passed]
        assert failed == [check], (name, failed)
    cd_evidence_selfcheck(good, answer)
    with tempfile.TemporaryDirectory() as folder:
        for name in ("RDCUCD.SYS", "CDT.COM", "G7PROG.EXE"):
            Path(folder, name).write_bytes(name.encode("ascii"))
        a = SimpleNamespace(driver=Path(folder), probe=str(Path(folder, "G7PROG.EXE")))
        files = cd_files(a, H.config_sys("msdos622", "raw"), H.autoexec("msdos622"), "[windows]\r\nrun=\r\n")
    config, boot = files["/CONFIG.SYS"].split(b"\r\n"), files["/AUTOEXEC.BAT"].split(b"\r\n")
    assert config.index(b"DEVICE=C:\\RDCU\\RDCUDOS.SYS") < config.index(b"DEVICE=C:\\RDCU\\RDCUCD.SYS")
    mscdex = [i for i, line in enumerate(boot) if b"MSCDEX" in line]
    assert len(mscdex) == 1 and boot[mscdex[0] + 1].startswith(b"ECHO " + H.MARK.encode("ascii"))
    assert files["/RDCU/CDT.COM"] == b"CDT.COM" and files["/RDCU/RDCUCD.SYS"] == b"RDCUCD.SYS"
    assert b"run=K:\\G7PROG.EXE C:\\RDCU\\LEG.BAT" in files["/WINDOWS/WIN.INI"]
    leg = files["/RDCU/LEG.BAT"]
    assert leg.index(b"MARKC") < leg.index(b"PAUSE") < leg.index(b"NEW.BIN") < leg.index(b"MARKD")
    guest = Mock(a=SimpleNamespace(), ob={})
    with patch("time.sleep"):
        assert change_disc(guest, "two.iso")
        assert [entry.args[0] for entry in guest.q.cmd.call_args_list] == ["eject", "blockdev-change-medium"]
        guest.q.cmd.side_effect = RuntimeError("no medium")
        assert not change_disc(guest, "two.iso") and guest.ob["the disc not changed"] == "no medium"


def cd_evidence_selfcheck(good, answer):
    """The CD readings' checks against what passes without the behaviour they name."""
    # A CD-sized volume, and files that match: not the DVD reading.
    size = "the volume size is the DVD image's"
    assert size not in cd_verdict(good) and not cd_verdict(good, "disk-cd-dvd", 390000)[size]
    big = {**good, "C2.TXT": answer(b"I", 0x0100, b"\x08" + struct.pack("<I", 390000))}
    assert all(cd_verdict(big, "disk-cd-dvd", 390000).values())
    # More than a CD, yet less than the image: the file at its end would be outside it.
    assert not cd_verdict(big, "disk-cd-dvd", 390800)[size] and not cd_verdict(big, "disk-cd-dvd")[size]

    def asked(lba, command=40):
        return b"scsi_req_parsed_lba target 0 lun 0 tag 1 command %d lba %d\n" % (command, lba)

    done = b"usb_msd_cmd_complete status 0, tag 0x1\n"
    one, two = (100, 50), (200, 50)
    assert cd_reads(asked(100) + done + asked(120)) == ([100, 120], 120)
    assert cd_reads(asked(100) + done) == ([100], None) and cd_reads(asked(100, 37)) == ([], None)
    assert within(120, one) and not within(150, one) and not within(None, one)
    length = lambda size: b"scsi_req_parsed target 0 lun 0 tag 1 command 40 dir 1 length %d\n" % size
    assert cd_ranges(length(32768) + asked(100) + done + length(2048) + asked(132)) == [(100, 16), (132, 1)]
    one, two = (100, 48), (200, 48)
    part = lambda *sectors: [(sector, 16) for sector in sectors]
    # One COPY after the other: the marks around them overlap all the same.
    assert not cd_overlap(part(100, 116, 132, 200, 216, 232), one, two)
    assert not cd_overlap(part(200, 216, 232, 100, 116, 132), one, two)
    assert not cd_overlap(part(100, 116, 132), one, two)
    # A part asked for again, inside what was read or at its end, is no overlap.
    assert not cd_overlap(part(100, 116, 132, 200, 216, 232, 124, 132), one, two)
    assert cd_overlap(part(100, 200, 116, 216, 132, 232), one, two)
    assert cd_overlap(part(132, 200, 100, 216, 116, 232), one, two)    # out of order, together
    one, two = (100, 50), (200, 50)
    assert cd_reads(asked(100) + b"usb_msd_cmd_cancel tag 0x1\n")[1] is None
    assert cd_reads(asked(100) + b"usb_msd_reset \n")[1] is None
    assert cd_asked(asked(100) + done + asked(116) + asked(200), one) == 2
    pending = asked(100) + done + asked(116)
    enter = b"ps2_keyboard_event 000001 lnx 28 down 1 modifier 0x0 modifiers 0x0 set 2 xlate 1\n"
    for trace, later, held in ((pending, pending + enter, 2), (asked(100) + done, asked(100) + done + enter, None),
                               (pending, pending + done + enter, None),            # answered before the key
                               (pending, pending + enter + done, 2),               # and after it
                               (pending, pending + b"usb_msd_cmd_cancel tag 0x1\n" + enter, None),
                               (pending, pending, None),                           # the key never came
                               (pending, pending + enter.replace(b"lnx 28", b"lnx 46"), None),
                               (pending, pending + enter + b"usb_msd_cmd_cancel tag 0x1\n", 2),
                               (pending, pending + asked(132) + enter, None),
                               (asked(100) + b"usb_msd_cmd_cancel tag 0x1\n",) * 2 + (None,)):
        guest = SimpleNamespace(q=Mock(), cd_id="cd_d", cd_from=0)
        pressed = Mock()
        with patch.object(sys.modules[__name__], "trace_bytes",
                          lambda g: later if pressed.called else trace), patch.object(time, "sleep"):
            assert press_with_read_held(guest, one, pressed, timeout=0) == held, trace
        pressed.assert_called_once_with()
        assert [entry.kwargs["bps"] for entry in guest.q.cmd.call_args_list] == [CD_HELD_RATE]

    assert closed_soon(5, 5) and closed_soon(5, 5 + CD_CLOSING_READS)
    assert not closed_soon(5, 6 + CD_CLOSING_READS) and not closed_soon(None, 5)
    source = cd_discs("disk-cd-close")[0]["SRC.BIN"]
    cut = {"IN.BIN": source[:65536]}
    assert all(cd_other_verdict("disk-cd-close", cut).values())
    ran_on = {"IN.BIN": source, "R1.TXT": b"        1 file(s) copied\r\n"}
    assert list(cd_other_verdict("disk-cd-close", ran_on).values()) == [False, False, True]
    assert list(cd_other_verdict("disk-cd-close", {"IN.BIN": bytes(4096)}).values()) == [True, True, False]

    first, second, third = cd_discs("disk-cd-empty")
    status = lambda word: answer(b"I", 0x0100, b"\x06" + struct.pack("<I", word))
    replug = {"D1.TXT": b"SRC", "D2.TXT": b"NEW", "D3.TXT": b"THIRD", "NEW.BIN": second["NEW.BIN"],
              "THIRD.BIN": third["THIRD.BIN"], "C1.TXT": status(0x0A06), "C2.TXT": answer(b"I", 0x8102),
              "C3.TXT": status(0x0807), "C4.TXT": answer(b"I", 0x8102), "C5.TXT": status(0x0216)}
    assert all(cd_other_verdict("disk-cd-empty", replug).values())
    for name, text, check in (
            ("C3.TXT", status(0x0216), "drive gone: the device status says so"),
            ("C3.TXT", status(0x0A06), "drive gone: the device status says so"),
            ("C5.TXT", status(0x0807), "the drive plugged in again has its disc"),
            ("D3.TXT", b"NEW", "the drive plugged in again has its disc"),
            ("THIRD.BIN", None, "read from the drive plugged in again: every byte the same"),
            ("THIRD.BIN", second["NEW.BIN"], "read from the drive plugged in again: every byte the same")):
        failed = [key for key, passed in cd_other_verdict("disk-cd-empty", {**replug, name: text}).items()
                  if not passed]
        assert failed == [check], (name, failed)


# ---- disk-irq: the disk reading with /IRQ given (record 0010, section 22.11). QEMU's one USB
# controller has its PCI line alone, so DOS gives the line to Windows, and Windows uses it.
IRQ_DOS_LIVE = r"^dos: irq: line unmasked, delivered\D*(\d+)"
IRQ_CLAIMED = r"^dos: figures [^:\r\n]*: irq: line %s, .*\bclaimed (\d+)\r?$"   # the driver's count, every 128 passes
IRQ_LEAST = 100              # 3,000,000 bytes read and written, and the keys, raise far more
# DOS serves the line only while no program is inside DOS (record 0004, section 17): at the prompt
# and in a copy it masks the line and polls. KWAIT B waits outside DOS, so a key there is an interrupt.
IRQ_KEYS, IRQ_DOS_LEAST = 30, 20


PIC_WRITE = re.compile(r"^memory_region_ops_write .* addr 0x(20|21|a0|a1) value 0x([0-9a-f]+) size 1 name 'pic'$")
PIC_READ = re.compile(r"^memory_region_ops_read .* addr 0x(21|a1) value 0x([0-9a-f]+) size 1 name 'pic'$")
# The shell's line stands right before it lets its own driver look at the controllers again, after
# every other handler of the broadcast has returned: the next read of the mask is the driver's.
IRQ_ENDED, IRQ_TAKEN = "USB interrupts served, ended: ", TRANSFER_RESTART


def mask_verdict(trace, line, masks):
    """The line's bit in the interrupt controllers at each write to them, from the driver's own end
    of the line to the DOS driver's own first read of the mask at 1606h. trace: QEMU's lines of
    port reads and writes from before the exit, port E9h's among them. masks: both mask registers as the trace
    began. The bit must stay set. An initialization (ICW1) clears the register: the next mask
    must set the bit again, and no end of interrupt may come before it."""
    chip, bit = line >> 3, 1 << (line & 7)
    mask, left, bare = list(masks), [0, 0], [False, False]      # left: ICWs still to come
    e9, inside, seen, faults, writes = bytearray(), False, [], [], 0
    port = 0xA1 if chip else 0x21
    for text in trace:
        text = TRACE_TIMESTAMP.sub("", text.rstrip(), count=1)
        if byte := TRANSFER_E9.match(text):
            value = int(byte[1], 16)
            if value != 10:
                e9.append(value)
                continue
            message = e9.decode("ascii", "replace")
            e9.clear()
            if IRQ_ENDED in message:
                seen.append("ended")
                inside = True
                if bare[chip] or not mask[chip] & bit:
                    faults.append("open at the driver's end")
            elif inside and IRQ_TAKEN in message:
                seen.append("1606h")
            continue
        read = PIC_READ.match(text)
        if read and inside and seen[-1] == "1606h" and int(read[1], 16) == port:
            seen.append("read")
            inside = False
            if not int(read[2], 16) & bit:
                faults.append("open when DOS read it")
            continue
        write = PIC_WRITE.match(text)
        if not write:
            continue
        to, value = int(write[1], 16), int(write[2], 16)
        which = to >> 7
        writes += inside
        if not to & 1:
            if value & 0x10:                    # ICW1: 2, 3 unless single, 4 if asked for
                mask[which], bare[which] = 0, True
                left[which] = 1 + (not value & 2) + (value & 1)
            elif inside and which == chip and bare[which] and not value & 0x18 and value & 0x20:
                faults.append("an interrupt ended before the mask was set again")
        elif left[which]:
            left[which] -= 1
        else:
            mask[which], bare[which] = value, False
            if inside and which == chip and not value & bit:
                faults.append("unmasked by %02X" % value)
    whole = seen == ["ended", "1606h", "read"]
    checks = {"the trace runs from the driver's end of the line to DOS's read of the mask": whole,
              "the line stayed masked through every write to the interrupt controllers in between": whole and not faults}
    return checks, dict(line=line, writes=writes, faults=faults)


@contextmanager
def port_writes(g):
    """QEMU's trace of the port reads and writes while Windows ends; for the whole run it would be too large."""
    shown = g.ob["interrupt controllers before the exit"] = g.hmp("info pic")
    found = {int(n): int(mask, 16) for n, mask in re.findall(r"pic([01]):.*?imr=([0-9a-f]+)", shown)}
    g.pic_masks = [found.get(0, 0), found.get(1, 0)]
    g.pic_from = len(trace_bytes(g))
    for way in ("read", "write"):
        g.hmp("trace-event memory_region_ops_%s on" % way)
    try:
        yield
    finally:
        for way in ("read", "write"):
            g.hmp("trace-event memory_region_ops_%s off" % way)


def irq_verdict(log, hc):
    """The checks of the log of a reading with /IRQ: DOS, Windows and DOS again."""
    given, taken = re.search(R.HO_GIVE, log), re.search(R.HO_TAKE, log)
    start = given.start() if given else len(log)
    end = taken.start() if taken else len(log)
    dos = [re.findall(IRQ_DOS_LIVE, part, re.M) for part in (log[:start], log[end:])]
    windows = re.findall(r"^USB interrupts on IRQ (\d+)\r?$", log[start:end], re.M)
    ended = [int(n) for n in re.findall(r"USB interrupts served, ended: (\d+)\r?$", log[start:end], re.M)]
    checks = {"DOS used the controller's line before Windows": len(dos[0]) >= 1,
              "DOS used it again after Windows": dos[1][:1] == dos[0][:1] != []}
    # A line unmasked is not yet an interrupt served: a disk works by polling as well. The count
    # goes on from before Windows.
    before, after = (([0] + [int(n) for n in re.findall(IRQ_CLAIMED % (dos[0] or [r"\d+"])[-1], part, re.M)])[-1]
                     for part in (log[:start], log[end:]))
    checks["DOS served interrupts before Windows"] = before >= IRQ_DOS_LEAST
    checks["DOS served interrupts after Windows"] = after - before >= IRQ_DOS_LEAST
    if hc in ("xhci", "nec"):
        checks["the xHCI stayed polled in Windows"] = not windows and not ended
    else:
        checks["Windows used the same line, once"] = len(windows) == 1 and windows == dos[0][-1:]
        checks["the line was not given up in Windows"] = "USB interrupts given up" not in log
        checks["the controller's interrupts were served in Windows"] = len(ended) == 1 and ended[0] >= IRQ_LEAST
    return checks


def keys_outside_dos(g, usb, label):
    """Keys of the USB keyboard while KWAIT B waits outside DOS, then the driver's figures of them."""
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\RDCU\\KWAIT B\n")
    begun = g.wait_screen("KWAIT BEGUN", 20, "keys outside DOS")[1]
    time.sleep(2)
    if begun:
        for _ in range(IRQ_KEYS):
            g.press(usb, "a")
            time.sleep(0.15)
        g.press(usb, "esc")
    g.ck["keys outside DOS " + label] = begun and g.wait_screen("KWAIT ENDED", 20, "keys ended")[1]
    # MS-DOS puts its own stacks before the driver's handler (STACKS=): what stands there.
    line = (re.findall(IRQ_DOS_LIVE, g.log(), re.M) or ["11"])[-1]
    at = 4 * (int(line) + (0x68 if int(line) > 7 else 8))
    found = re.findall(r"0x([0-9a-f]+)", monitor_read(g, "xp /2xh 0x%x" % at).split(":", 1)[-1])
    if len(found) == 2:
        off, seg = (int(word, 16) for word in found)
        g.ob["the line's handler " + label] = ["%04X:%04X" % (seg, off)] + [
            monitor_read(g, "xp /%dxb 0x%x" % (size, where)).split() for size, where in
            ((16, seg * 16 - 16), (32, seg * 16 + off))]
    # The figures come every 128 passes; two of them, so that one was begun after the keys.
    count = len(re.findall(IRQ_CLAIMED % r"\d+", g.log(), re.M))
    g.wait_log("(?m)" + IRQ_CLAIMED % r"\d+", count + 2, 60)


def read_irq(g, usb, port):
    """The disk reading with /IRQ. Its control, polled throughout, is the disk reading itself."""
    reading = g.a.reading

    def in_dos(label):
        keys_outside_dos(g, usb, label)
        if label == "before Windows" and hold_of(g.a):
            g.type(None, "C:\\RDCU\\HOLD.COM\n")

    if reading == "disk-irq-shared":
        g.ob["PCI functions and their lines"] = irq_lines(g.hmp("info pci"))
    read_disk(g, usb, port, "disk", in_dos, port_writes)
    log = g.log()
    if reading in ("disk-irq-shared", "disk-irq-refused"):
        if reading == "disk-irq-shared":        # as the BIOS has written them by now
            g.ob["PCI functions and their lines"] = irq_lines(g.hmp("info pci"))
        offers = [block for block in getattr(g, "irq_offer", {}).values() if block["generation"]]
        g.ck.update(polled_verdict(reading, log, g.ob.get("PCI functions and their lines", {}), offers))
        g.ob["interrupt lines"] = [line for line in log.splitlines() if line.startswith(("dos: irq:", "USB interrupts"))][-40:]
        return
    line = re.findall(r"^USB interrupts on IRQ (\d+)\r?$", log, re.M)
    if g.a.hc not in ("xhci", "nec"):           # a controller polled in Windows gives no line there
        trace = trace_bytes(g)[g.pic_from:].decode("ascii", "replace").splitlines() if hasattr(g, "pic_from") else []
        checks, g.ob["the line's mask from its end to DOS's read"] = mask_verdict(
            trace, int(line[0]) if line else 0, getattr(g, "pic_masks", (0, 0)))
        g.ck.update(checks)
    g.ob["interrupt lines"] = [line for line in log.splitlines()
                               if line.startswith(("dos: irq:", "USB interrupts"))][-40:]
    g.ck.update(irq_verdict(log, g.a.hc))
    if reading == "disk-irq-depth":
        g.ck.update(depth_verdict(log))


def irq_lines(shown):
    """{PCI class name: its interrupt line} of QEMU's list."""
    found = {}
    for part in re.split(r"(?m)^\s*Bus\s+", shown)[1:]:
        name, line = re.search(r":\s*\r?\n\s*([A-Za-z ]+):", part), re.search(r"IRQ (\d+)", part)
        if name and line:
            found[name[1].strip()] = int(line[1])
    return found


def polled_verdict(reading, log, lines, offers):
    """A line that Windows did not get, or was not offered: USB is polled there, and DOS has it as before.
    offers: the blocks of the running offer, with each controller's line and owner."""
    given, taken = re.search(R.HO_GIVE, log), re.search(R.HO_TAKE, log)
    if not (given and taken):
        return {"Windows was started and ended": False}
    inside = log[given.start():taken.start()]
    checks = {"USB was polled in Windows: no line was used there": not re.search("USB interrupts (on IRQ|served, ended)", inside) and
              "USB controller started" in inside}
    if reading == "disk-irq-shared":
        controller = lines.get("USB controller")
        checks["the controller shares its line with the other device"] = controller is not None and (
            lines.get("Ethernet controller") == controller)
        checks["the driver asked for no line in Windows"] = "USB interrupts" not in inside
        checks["DOS was told /IRQ and offered the controller without a line"] = len(offers) == 1 and (
            offers[0]["irq asked"] and offers[0]["irq"] == [(0, 0)])
        return checks
    dos = re.findall(IRQ_DOS_LIVE, log[:given.start()], re.M)
    refused = re.findall(r"^USB interrupts refused by VPICD, polling, IRQ (\d+)\r?$", inside, re.M)
    # DOS's own checks of disk-irq: the line before Windows and after it, and the interrupts served on it.
    checks.update((name, passed) for name, passed in irq_verdict(log, "xhci").items() if name.startswith("DOS "))
    checks["the line DOS gave was refused, once"] = refused == dos[-1:] != [] and inside.count("RDCU TEST HOLD 11") == 1
    return checks


def depth_verdict(log):
    """The hardware procedure's own counts, told as its line ends."""
    counts = [re.findall(r"^RDIRQ %s ([0-9A-F]{8})\r?$" % name, log, re.M) for name in ("ENTERED", "LEFT", "DEEPEST")]
    names = ("each entry of the interrupt procedure had its exit", "it was never entered inside itself")
    if any(len(count) != 1 for count in counts):
        return dict.fromkeys(names, False)
    entered, left, deepest = (int(count[0], 16) for count in counts)
    served = [int(n) for n in re.findall(r"USB interrupts served, ended: (\d+)\r?$", log, re.M)]
    return dict(zip(names, (entered == left >= IRQ_LEAST and len(served) == 1 and served[0] <= entered, deepest == 1)))


def mask_selfcheck():
    """The line's mask followed through the port writes; a moment's opening is found."""
    def say(message):
        return ["memory_region_ops_write cpu 0 mr 0x1 addr 0xe9 value 0x%x size 1 name 'isa-debugcon'" % byte
                for byte in message.encode("ascii") + b"\r\n"]

    def out(*writes):
        return ["0000-00-00T00:00:00.000000Z memory_region_ops_write cpu 0 mr 0x2 addr 0x%x value 0x%x size 1 name 'pic'" % write
                for write in writes]

    end, taken = say("USB interrupts served, ended: 4321"), say(TRANSFER_RESTART)
    eoi = out((0xA0, 0x20), (0x20, 0x20))
    # Windows gives the controllers DOS's vectors again: ICW1 to ICW4, then the mask.
    again = out((0x20, 0x11), (0x21, 8), (0x21, 4), (0x21, 1), (0xA0, 0x11), (0xA1, 0x70), (0xA1, 2), (0xA1, 1),
                (0x21, 0xB8), (0xA1, 0x9E))
    before = eoi + out((0xA1, 0x9E))
    look = lambda value, port=0xA1: ["memory_region_ops_read cpu 0 mr 0x2 addr 0x%x value 0x%x size 1 name 'pic'" % (port, value)]
    good = before + end + eoi + again + eoi + taken + look(0xB8, 0x21) + look(0x9E) + out((0xA1, 0x96))
    names = ("the trace runs from the driver's end of the line to DOS's read of the mask",
             "the line stayed masked through every write to the interrupt controllers in between")

    def failed(trace, line=11, masks=(0xB8, 0x96)):
        checks, seen = mask_verdict(trace, line, masks)
        assert list(checks) == list(names)
        return [name for name, passed in checks.items() if not passed], seen["faults"]

    assert failed(good) == ([], [])
    assert mask_verdict(good, 11, (0xB8, 0x96))[1]["writes"] == 14
    # Opened and closed again before DOS looks: the end states are the same as in good.
    assert failed(before + end + out((0xA1, 0x96), (0xA1, 0x9E)) + taken + look(0x9E)) == ([names[1]], ["unmasked by 96"])
    # A look of another handler of the broadcast, and the line opened after it.
    entry = say("RDCUWIN: 1606h entry generation=00000001") + look(0x9E)
    assert failed(before + end + entry + taken + look(0x9E)) == ([], [])
    assert failed(before + end + entry + out((0xA1, 0x96)) + taken + look(0x96))[1] == ["unmasked by 96", "open when DOS read it"]
    # Opened after the broadcast began, before DOS looks; and a trace that ends before the look.
    assert failed(before + end + taken + out((0xA1, 0x96)) + look(0x96))[1] == ["unmasked by 96", "open when DOS read it"]
    assert failed(before + end + taken) == (list(names), [])
    assert failed(eoi + end + taken + look(0x96))[1] == ["open at the driver's end", "open when DOS read it"]
    # Initialized and an interrupt taken before the mask, or no mask at all.
    assert failed(before + end + again[4:8] + out((0xA0, 0x20)) + again[8:] + taken + look(0x9E))[1] == [
        "an interrupt ended before the mask was set again"]
    assert failed(before + end + again[:8] + taken + look(0))[1] == ["open when DOS read it"]
    assert failed(before + end) == (list(names), []) and failed([]) == (list(names), [])
    # A line of the first controller, whose bit another's mask does not hold.
    assert failed(good, line=5) == ([], [])
    assert failed(before + end + out((0x21, 0x98)) + taken + look(0x98, 0x21), line=5)[1] == [
        "unmasked by 98", "open when DOS read it"]


def irq_selfcheck():
    mask_selfcheck()
    live = "dos: irq: line unmasked, delivered line 11, controllers switched on 1\r\n"
    used, ended = "USB interrupts on IRQ 11\r\n", "USB interrupts served, ended: 4321\r\n"
    give, take = "HO GIVE\r\n", "HO TAKE\r\n"

    def figure(claimed, line=11):
        return ("dos: figures every 128 passes: irq: switched on 1, refused 0\r\n"
                "dos: figures every 128 passes: irq: line %d, state 3, taken 9, calls 9, claimed %d\r\n" % (line, claimed))

    early, late = live + figure(0) + figure(40), live + figure(40) + figure(90)
    with patch.multiple(R, HO_GIVE="HO GIVE", HO_TAKE="HO TAKE"):
        assert all(irq_verdict(early + give + used + ended + take + late, "ehci").values())
        assert all(irq_verdict(early + give + take + late, "xhci").values())
        for log, hc, check in (
                (live + give + take + live, "uhci", "Windows used the same line, once"),
                (live + give + used.replace("11", "10") + ended + take + live, "uhci", "Windows used the same line, once"),
                (live + give + used + "USB interrupts given up, polling, IRQ 11\r\n" + ended + take + live, "ohci",
                 "the line was not given up in Windows"),
                (live + give + used + ended.replace("4321", "7") + take + live, "ohci",
                 "the controller's interrupts were served in Windows"),
                (live + give + used + ended + take, "ehci", "DOS used it again after Windows"),
                (live + give + used + ended + take + late, "ehci", "DOS served interrupts before Windows"),
                (live + figure(1) + give + used + ended + take + late, "ehci", "DOS served interrupts before Windows"),
                (live + figure(40, 10) + give + used + ended + take + late, "ehci", "DOS served interrupts before Windows"),
                (early + give + used + ended + take + live, "ehci", "DOS served interrupts after Windows"),
                (early + give + used + ended + take + live + figure(41), "ehci", "DOS served interrupts after Windows"),
                (early + give + used + ended + take + live + figure(41) + figure(43), "ehci", "DOS served interrupts after Windows"),
                (give + used + ended + take + live, "ehci", "DOS used the controller's line before Windows"),
                (live + give + used + ended + take + live, "nec", "the xHCI stayed polled in Windows")):
            assert irq_verdict(log, hc)[check] is False, (hc, check)
        started = "USB controller started\n"
        refused = "RDCU TEST HOLD 11\nUSB interrupts refused by VPICD, polling, IRQ 11\n"
        whole = early + give + refused + started + take + late
        only = P.only
        refusal = lambda text: polled_verdict("disk-irq-refused", text, {}, [])
        only(refusal(whole))
        polled, before, again, served, serves, was_refused = refusal(whole)
        only(refusal(whole.replace(started, started + used + ended)), polled)
        only(refusal(whole.replace(started, "")), polled)
        only(refusal(early + give + refused + started + take), again, serves)
        only(refusal(early + give + refused + started + take + live), serves)       # the line there, and nobody serving it
        for wrong in (refused.replace("IRQ 11", "IRQ 10"), refused * 2, "", refused.replace("RDCU TEST HOLD 11\n", "")):
            only(refusal(whole.replace(refused, wrong)), was_refused)
        plain, shares = give + started + take, {"USB controller": 11, "Ethernet controller": 11, "IDE controller": 14}
        unowned = [{"irq asked": True, "irq": [(0, 0)]}]
        sharing = lambda text, lines=shares, offers=unowned: polled_verdict("disk-irq-shared", text, lines, offers)
        only(sharing(plain))
        polled, both, asked, offered = sharing(plain)
        only(sharing(plain, {**shares, "Ethernet controller": 10}), both)
        only(sharing(plain, {}), both)
        only(sharing(give + used + started + ended + take), polled, asked)
        for offers in ([], [{"irq asked": False, "irq": [(0, 0)]}], [{"irq asked": True, "irq": [(11, 1)]}]):
            only(sharing(plain, offers=offers), offered)
        assert not any(sharing(started).values())
    tables = bytearray(16 + 48 * 16 + 20)
    tables[16 + 48 * 16 + 8] = 4
    tables[16 + 48 + 40], tables[16 + 48 + 41] = 11, 1
    block = dict(pci_count=2)
    irq_inventory(block, tables)
    assert block["irq"] == [(0, 0), (11, 1)] and block["irq asked"]
    shown = ("  Bus  0, device   1, function 1:\r\n    IDE controller: PCI device 8086:7010\r\n      BAR4: I/O at 0xc0c0 [0xc0cf].\r\n"
             "  Bus  0, device   8, function 0:\r\n    USB controller: PCI device 8086:7020\r\n      IRQ 11, pin A\r\n"
             "  Bus  0, device  12, function 0:\r\n    Ethernet controller: PCI device 10ec:8139\r\n      IRQ 11, pin A\r\n")
    assert irq_lines(shown) == {"USB controller": 11, "Ethernet controller": 11}
    depth = lambda entered, left, deepest: "RDIRQ ENTERED %08X\nRDIRQ LEFT %08X\nRDIRQ DEEPEST %08X\n" % (entered, left, deepest)
    paired, once = depth_verdict(ended + depth(4400, 4400, 1))
    P.only(depth_verdict(ended + depth(4400, 4400, 1)))
    for wrong, failed in ((depth(4400, 4399, 1), [paired]), (depth(4400, 4400, 2), [once]), (depth(4000, 4000, 1), [paired]),
                          (depth(0, 0, 0), [paired, once]), ("", [paired, once])):
        P.only(depth_verdict(ended + wrong), *failed)


def declined(blocks):
    """The one offer of a start that the VxD took up and refused."""
    offers = [block for block in blocks.values() if block["generation"]]
    return len(offers) == 1 and offers[0]["phase"] == 1 and offers[0]["echoed"] == offers[0]["generation"]


def read_input_off(g, match, usb):
    """The control of read_input: with /NOVXD the same motion and keys do nothing. input-memory
    reads the same where DOS makes no offer on a PC with too little memory (--ram)."""
    if not g.boot(timeout=90):
        return
    if not g.cmd(usb, "ECHO USB.KEYS.1", ["USB.KEYS.1"], "USB keyboard in DOS before Windows", usb=True):
        return
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    wait_windows(g, mark)
    g.ck["no USB inside Windows"] = "USB running in Windows" not in g.log()[mark:]
    shots = [screen(g, "win1-start")]
    if g.a.reading == "input-memory":
        g.ck["DOS made no offer for want of memory"] = memory_verdict(g.log()[mark:]) is False
    boxes = usb_motion(g, "control", 1, shots)
    g.ck["the pointer did not move"] = not any(boxes)
    g.press(usb, "alt", "f4")
    time.sleep(3)
    shots.append(screen(g, "win1-usb-keys"))
    g.ck["the USB keyboard did nothing"] = cursor_box(shots[-2], shots[-1]) is None
    exit_mark = len(g.log())
    g.press(None, "alt", "f4")
    time.sleep(3)
    shots.append(screen(g, "win1-exit"))
    g.ck["the PS/2 keyboard opened the exit box"] = bool(cursor_box(shots[-2], shots[-1]))
    g.press(None, "ret")
    if g.a.reading in ("input-memory",):
        g.ck["returned to DOS"] = wait_prompt_and_words(g, R.HO_TAKE, exit_mark)
    else:
        g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    if g.a.reading in ("input-memory",):
        g.ob["screen after Windows"] = g.text()
        if g.a.reading == "input-memory":
            g.ck["DOS says why Windows had no USB"] = "too little extended memory" in " ".join(" ".join(g.text()).split())
        g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
        g.cmd(usb, "ECHO USB.BACK.1", ["USB.BACK.1"], "USB keyboard in DOS after Windows", usb=True)
    g.ending()


# ---- input-dead: a controller that stops answering while Windows runs (section 22.3).
def pci_command(g, write=None):
    """The first USB controller's PCI Command register, through the configuration ports;
    written first where write is given."""
    where = re.search(r"Bus\s+(\d+), device\s+(\d+), function (\d+):\s*USB controller", g.hmp("info pci"))
    assert where, "no USB controller in info pci"
    bus, device, function = (int(n) for n in where.groups())
    g.hmp("o/w 0xcf8 0x%08x" % (0x80000000 | bus << 16 | device << 11 | function << 8 | 4))
    if write is not None:
        g.hmp("o/h 0xcfc 0x%04x" % write)
    return int(g.hmp("i/h 0xcfc").split("=")[1], 16)


def kill_controller(g):
    """Turn the controller's I/O and memory decode off, so that every register reads all ones and
    no write reaches it. Bus mastering stays as it is: clearing it is the driver's to do."""
    return pci_command(g, pci_command(g) & ~3)


def read_dead(g, usb):
    """The controller stops answering inside Windows: Windows goes on with the PS/2 keyboard, the
    stop at its end cannot prove a halt and cuts the controller off, and DOS keeps USB off and
    says so. For --hc uhci alone: its ports read all ones with the decode off, where QEMU's
    memory-mapped controllers read zeros."""
    if not g.boot(timeout=90):
        return
    if not g.cmd(usb, "ECHO USB.KEYS.1", ["USB.KEYS.1"], "USB keyboard in DOS before Windows", usb=True):
        return
    mark = len(g.log())
    resets = len(g.q.reset_times)
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    wait_windows(g, mark)
    g.ck["the controller started in Windows"] = g.wait_log("USB controller started", 1, 30)
    time.sleep(3)
    g.ob["command register after"] = "0x%04x" % kill_controller(g)
    g.ck["bus mastering on when the controller stops answering"] = bool(pci_command(g) & 4)
    # Reports the controller can no longer deliver, so that a transfer is pending on it.
    for _ in range(5):
        g.press(usb, "shift")
        time.sleep(1)
    g.ck["the core saw the controller gone"] = g.wait_log("controller gone", 1, 60)
    exit_mark = len(g.log())
    g.press(None, "alt", "f4")
    time.sleep(3)
    g.press(None, "ret")
    # DOS's log takes nothing more once USB is off: the words are read on the screen. The line
    # waited for is the resident part's own, written by the diagnostic shell these readings use.
    g.ck["returned to DOS"] = wait_prompt_and_words(g, "RDCUWIN: 1606h entry", exit_mark)
    g.ck["the controller was cut off"] = "USB controller cut off from memory" in g.log()[exit_mark:]
    g.ck["bus mastering off after Windows"] = not pci_command(g) & 4
    g.ob["screen after Windows"] = g.text()
    g.ck["DOS says USB is off"] = "USB is off until the PC is restarted" in " ".join(" ".join(g.text()).split())
    g.cmd(None, "ECHO PS2.AFTER", ["PS2.AFTER"], "PS/2 keyboard in DOS after Windows")
    g.ck["the PC did not restart"] = len(g.q.reset_times) == resets
    g.ending()


# ---- input-hold-*: a test build holds one thing back (rdcuvexe.h, sections 22.1 and 22.3).
HOLD_LINE = r"^RDCU TEST HOLD %s\r?$"
STOP_LIMIT_MS = (10000, 12000)          # RDCU_STOP_MS, and what one late look may add


def left_unanswered(blocks):
    """The one offer of a start that the VxD neither took nor refused."""
    offers = [block for block in blocks.values() if block["generation"]]
    return len(offers) == 1 and offers[0]["phase"] == 0


def hold_checks(what, log):
    """What the log of a test build's Windows session shows of one hold, from the WIN command
    on: that the hold was made, and its results after that moment and only once."""
    number = HOLDS["input-hold-" + what]
    made = list(re.finditer(HOLD_LINE % r"(\d)", log, re.M))
    held = len(made) == 1 and int(made[0][1]) == number
    checks = {"the test hold was made once": held}
    after = made[0].end() if held else len(log)

    def once(line):
        found = [m.start() for m in re.finditer(line, log)]
        return len(found) == 1 and found[0] >= after

    if what == "late":
        # The image logs the first late pass alone.
        checks["the late warning is logged, after the hold"] = once("USB was served late, going on")
    if what == "stop":
        gave_up = re.findall(r"^RDCU TEST HOLD 1 gave up after ms ([0-9A-F]{8})\r?$", log[after:], re.M)
        checks["the stop gave up at its limit, by the guest's clock"] = (
            len(gave_up) == 1 and STOP_LIMIT_MS[0] <= int(gave_up[0], 16) <= STOP_LIMIT_MS[1])
        checks["the time-out is logged once, after the hold"] = once("USB stop ran out of time")
        checks["no clean stop is logged"] = not re.search(r"^USB stopped\r?$", log, re.M)
        at = [re.compile(r"^%s\r?$" % line, re.M).search(log, after) for line in (
            "RDCU TEST HOLD 1 gave up after ms [0-9A-F]{8}", "USB stop ran out of time",
            "USB controller cut off from memory")]
        checks["the limit, the time-out and the cut-off follow in that order"] = (
            all(at) and at[0].start() < at[1].start() < at[2].start())
    if what in ("stop", "fail"):
        checks["the controller is cut off once, after the hold"] = once("USB controller cut off from memory")
    if what == "fence":
        checks["the fence that is not proved is told once, after the hold"] = once(
            "USB controller NOT cut off from memory")
        checks["no cut-off is told"] = "USB controller cut off from memory" not in log
    if what in USB_OFF:
        # The shell writes a line where it takes the block and one where it frees it.
        checks["DOS did not free the memory the controller was given"] = (
            len(re.findall(TRANSFER_LOCK, log, re.M)) == 1 and not re.search(TRANSFER_FREE, log, re.M))
    return checks


USB_OFF = {"stop": 4, "fail": 4, "fence": 5}       # RDHO_FENCED, RDHO_UNFENCED: what each row is to say


def retained(blocks, row, lock):
    """The resident block after an exit that was not clean: the answer Retain, each controller's
    row the given one, and the memory as DOS locked it before Windows (lock: its log line)."""
    ended = [block for block in blocks.values() if block["phase"] == 4]
    return (len(ended) == 1 and ended[0]["terminal"] == 2 and set(ended[0]["rows"]) - {0} == {row} and
            ended[0]["dma_bytes"] == TRANSFER_DMA and bool(lock) and
            ended[0]["dma_phys"] == -(-int(lock[1]) // PAGE_BYTES) * PAGE_BYTES)


def read_hold(g, match, usb):
    """With the images built with --test-hold, what no guest or QEMU model brings about by itself.
    A reading of such a build, not of a shipped image."""
    what = g.a.reading[len("input-hold-"):]
    if not g.boot(timeout=90):
        return
    if not g.cmd(usb, "ECHO USB.KEYS.1", ["USB.KEYS.1"], "USB keyboard in DOS before Windows", usb=True):
        return
    g.type(None, "C:\\RDCU\\HOLD.COM\n")
    time.sleep(1)
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    wait_windows(g, mark)
    usb_off = what in USB_OFF
    if what in ("decline", "never"):
        time.sleep(5)
        g.ck["no USB inside Windows"] = "USB running in Windows" not in g.log()[mark:]
        blocks = capture(g, "inside Windows", match)
        if what == "decline":
            g.ck["the VxD declined the offer"] = declined(blocks)
        else:
            g.ck["the VxD left the offer unanswered"] = left_unanswered(blocks)
    else:
        g.ck["USB running in Windows"] = g.wait_log("USB controller started", 1, 60)
    if what == "fail":
        g.ck["the controller was cut off while Windows runs"] = g.wait_log(
            "USB controller cut off from memory", 1, 90)
    if what == "fence":
        g.ck["the failed fence is told while Windows runs"] = g.wait_log(
            "USB controller NOT cut off from memory", 1, 90)
    if what == "late":
        g.ck["the late pass is logged"] = g.wait_log("USB was served late, going on", 1, 90)
        time.sleep(3)
    exit_mark = len(g.log())
    keys = usb if what == "late" or what == "stop" else None
    g.press(keys, "alt", "f4")
    time.sleep(3)
    screen(g, "hold-exit")
    began = time.monotonic()
    g.press(keys, "ret")
    if what == "stop":
        g.ck["the stop ran out of time"] = g.wait_log("USB stop ran out of time", 1, 90)
        g.ob["seconds from the exit to the limit"] = round(time.monotonic() - began, 1)
        g.ck["the controller was cut off"] = g.wait_log("USB controller cut off from memory", 1, 30)
    words = {**dict.fromkeys(USB_OFF, "USB is off until the PC is restarted"),
             "decline": "USB was not available while Windows 3.0 ran" if g.a.version == 30 else None,
             "never": "Windows ended before its USB driver started", "late": None}[what]
    if words:
        g.ck["returned to DOS"] = wait_prompt_and_words(g, "RDCUWIN: 1606h entry", exit_mark)
    else:
        g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    g.ob["screen after Windows"] = g.text()
    if words:
        g.ck["DOS says why"] = words in " ".join(" ".join(g.text()).split())
    if what == "late":
        g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    g.ck.update(hold_checks(what, g.log()[mark:]))
    if usb_off:
        mastering = bool(pci_command(g) & 4)
        if what == "fence":     # the controller can still write to memory: what the block is kept for
            g.ck["the controller is still a bus master after Windows"] = mastering
        else:
            g.ck["bus mastering off after Windows"] = not mastering
        lock = re.search(TRANSFER_LOCK, g.log()[mark:], re.M)
        g.ck["the hand-over block says that the memory is kept, and why"] = retained(
            capture(g, "after Windows", match), USB_OFF[what], lock)
        g.cmd(None, "C:\\RDCU\\BOXT.COM X %04X" % int(lock[3] if lock else 0),
              ["XMS LOCKS 0001 KB %04X" % (int(lock[2] if lock else 0) // 1024)],
              "the memory is still allocated and locked, asked of the XMS driver")
        before = g.text()
        g.type(usb, "ECHO USB.OFF\n")
        time.sleep(3)
        g.ck["the USB keyboard does nothing in DOS"] = g.text() == before
        g.cmd(None, "ECHO PS2.AFTER", ["PS2.AFTER"], "PS/2 keyboard in DOS after Windows")
        g.ck["DOS did not start the controllers again"] = not re.search(RESTART, g.log()[exit_mark:])
    else:
        g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
        g.cmd(usb, "ECHO USB.BACK.1", ["USB.BACK.1"], "USB keyboard in DOS after Windows", usb=True)
    g.ending()


# ---- input-box: a DOS box, full screen and in a window (record 0010, sections 7 and 8.3).
BOX_TEXT = ("full screen", "CAPS LOCK", "after caps", "after alt tab", "in a window", "full again")
BOX_TABLET = (24000, 8000)      # of QEMU's 0 to 32767, for the DOS box
DESK_TABLET = ((8000, 8000), (24000, 20000))
M33_ROW = r"M33 B=([0-9A-F]{4}) X=([0-9A-F]{4}) Y=([0-9A-F]{4}) MX=([0-9A-F]{4}) MY=([0-9A-F]{4})"
BOX_MOVE = 5, 3                 # sent eight times over
BOX_STEPS = 7                   # four full screen, two in a window, one full screen again


def box_files():
    lines = ["@ECHO OFF", r"C:\RDCU\MARKS.COM", r"COPY CON C:\RDCU\TYPED.TXT", r"C:\RDCU\MARKC.COM",
             r"C:\RDCU\MREAD.COM RF", r"C:\RDCU\MREAD.COM WF"]
    for step in range(1, BOX_STEPS + 1):        # with the third, the presses and releases counted meanwhile
        lines += [r"C:\RDCU\MARK%d.COM" % step, "PAUSE", r"C:\RDCU\MREAD.COM %sF" % ("P" if step == 3 else "")]
    lines += [r"C:\RDCU\MARKD.COM", "EXIT"]
    return {"/RDCU/LEG.BAT": ("\r\n".join(lines) + "\r\n").encode("ascii"),
            "/RDCU/MARKS.COM": e9_program("LEG START"), "/RDCU/MARKC.COM": e9_program("LEG TYPED"),
            "/RDCU/MARKD.COM": e9_program("LEG DONE"),
            **{"/RDCU/MARK%d.COM" % step: e9_program("LEG POINTER %d" % step) for step in range(1, BOX_STEPS + 1)}}


def picture_size(path):
    with open(path, "rb") as picture:
        head = re.match(rb"P6\s+(\d+)\s+(\d+)\s", picture.read(64))
    return int(head[1]), int(head[2])


def windowed(g, name):
    """Whether Windows' 640 by 480 desktop is on the screen, not a text screen."""
    return picture_size(screen(g, name)) == (640, 480)


def tap_with(g, usb, held, key, before=lambda: None):
    """Alt+Tab as a hand makes it: the key inside the time the other is held. before: called right before the key."""
    g.down(usb, held)
    time.sleep(0.2)
    before()
    g.press(usb, key)
    time.sleep(0.4)
    g.up(usb, held)
    time.sleep(3)


def microseconds():
    return time.time_ns() // 1000           # the clock of QEMU's capture files


def lights(events, marks):
    """The lock lights: each lamp lit by its key's first press and put out by its second.
    events: (time, value) of the reports; marks: the times around the four presses."""
    def last(until):
        return next((value for stamp, value in reversed(events or ()) if stamp < until), None)

    def reported(since, until):
        return any(since <= stamp < until for stamp, _ in events or ())

    checks = {}
    for name, lamp, (on, off, end) in (("Caps Lock, pressed on the USB keyboard", 2, marks[:3]),
                                       ("Num Lock, pressed on the PS/2 keyboard", 1, marks[3:])):
        lit, out = last(off), last(end)
        checks[name + ": the USB keyboard's light on, then off"] = (
            reported(on, off) and reported(off, end) and bool(lit & lamp) and not out & lamp)
    return checks


def box_text():
    return ("\r\n".join(BOX_TEXT) + "\r\n").encode("ascii")


def changed_at(before, after, place):
    """Whether the screen changed where the pointer is drawn for a place of the tablet."""
    return cursor_box(before, after, place) is not None


def box_verdict(typed, m33):
    """What the DOS box left: the typed text and MREAD.COM's lines."""
    signed = lambda word: word - 0x10000 if word & 0x8000 else word
    rows = [[int(field, 16) for field in row] for row in re.findall(M33_ROW, (m33 or b"").decode("ascii", "replace"))]
    checks = {"the text typed in the DOS box, its Caps Lock line in capitals":
              typed == box_text(),
              "INT 33h counted the one press and the one release of the button":
              re.findall(rb"M33 PRESS=([0-9A-F]{4}) RELEASE=([0-9A-F]{4})", m33 or b"") == [(b"0001", b"0001")],
              "INT 33h answered each time": len(rows) == 2 + BOX_STEPS}
    names = ("the USB mouse moved the DOS box's pointer", "the left button held is seen in the DOS box",
             "the button let go and one notch of the wheel are seen", "the tablet's place is the DOS box's pointer",
             "in a window INT 33h gives the DOS box none of the pointer that Windows moves",
             "full screen again the USB mouse moves the DOS box's pointer from where it was")
    if len(rows) != 2 + BOX_STEPS:
        return {**checks, **dict.fromkeys(names, False)}
    _, start, moved, held, wheel, tablet, window, inside, again = rows
    checks[names[0]] = moved[1] > start[1] and moved[2] > start[2] and signed(moved[3]) > 0 and signed(moved[4]) > 0
    checks[names[1]] = held[0] & 7 == 1
    checks[names[2]] = wheel[0] & 7 == 0 and wheel[0] >> 8 == 1       # away from the user counts up (src/dos/rdcukq.c, mb_dz)
    checks[names[3]] = (abs(tablet[1] - BOX_TABLET[0] * 639 / 32767) <= 1 and
                        abs(tablet[2] - BOX_TABLET[1] * 199 / 32767) <= 1)
    # In a window the mouse is Windows' (record 0010, section 8.3): the place stays, no motion, no button.
    checks[names[4]] = all(row[0] & 7 == 0 and row[1:3] == tablet[1:3] and row[3:] == [0, 0]
                           for row in (window, inside))
    # What was moved in the window does not come later: only this step's own motion.
    checks[names[5]] = (again[1] > inside[1] and again[2] > inside[2] and
                        again[3:] == [8 * count for count in BOX_MOVE])
    return checks


def tablet_box(box, size, near=24, cursor=40):
    """Whether the changed area runs from the pointer's one place to its other."""
    if box is None:
        return False
    (left, top), (right, bottom) = (
        [place * (length - 1) / 32767 for place, length in zip(point, size)] for point in DESK_TABLET)
    return (abs(box[0] - left) <= near and abs(box[1] - top) <= near and
            -near <= box[2] - right <= cursor and -near <= box[3] - bottom <= cursor)


def type_in_box(g, usb):
    """The six lines, the keys between them, and the times around the lock keys."""
    marks = []

    def lock(keyboard, key):
        marks.append(microseconds())
        g.press(keyboard, key)
        time.sleep(2)

    g.ck["the DOS box fills the screen"] = not windowed(g, "box-start")
    g.type(usb, BOX_TEXT[0] + "\n")
    lock(usb, "caps_lock")
    g.type(usb, BOX_TEXT[1].lower() + "\n")
    lock(usb, "caps_lock")
    marks.append(microseconds())
    g.type(usb, BOX_TEXT[2] + "\n")
    lock(None, "num_lock")
    lock(None, "num_lock")
    marks.append(microseconds())
    screen(g, "box-typed")
    tap_with(g, usb, "alt", "tab")
    g.ck["Alt+Tab leaves the DOS box"] = windowed(g, "box-away")
    tap_with(g, usb, "alt", "tab")
    g.ck["Alt+Tab comes back to it"] = not windowed(g, "box-back")
    g.type(usb, BOX_TEXT[3] + "\n")
    tap_with(g, usb, "alt", "ret")
    g.ck["Alt+Enter puts the DOS box in a window"] = windowed(g, "box-window")
    g.type(usb, BOX_TEXT[4] + "\n")
    screen(g, "box-window-typed")
    tap_with(g, usb, "alt", "ret")
    g.ck["Alt+Enter gives it the screen again"] = not windowed(g, "box-full")
    g.ob["text screen after Alt+Enter"] = [row for row in g.text() if row.strip()]
    g.type(usb, BOX_TEXT[5] + "\n")
    g.press(usb, "ctrl", "z")
    g.press(usb, "ret")
    return marks


def point_in_box(g, usb):
    """MREAD.COM reads INT 33h after each thing done with the USB pointers: four full screen, two
    in a window, where the pointer is to be Windows' own, and one full screen again."""
    g.ck["QEMU sends motion to the USB mouse"] = g.choose(QEMU_USB_MOUSE)

    def let_go():
        g.button("left", False)
        g.notch("wheel-up")

    shots = []

    def in_window():
        tap_with(g, usb, "alt", "ret")
        g.ck["the DOS box is in a window for the mouse"] = windowed(g, "box-mouse-window")
        g.place(*DESK_TABLET[0])
        shots.append(screen(g, "box-mouse-1"))

    def move_in_window():
        g.place(*DESK_TABLET[1])
        shots.append(screen(g, "box-mouse-2"))
        g.place(*DESK_TABLET[0])
        shots.append(screen(g, "box-mouse-3"))
        # There and back: the two places change, and at the end both are as they were.
        g.ck["the USB pointer moves Windows' pointer beside the DOS box's window"] = all(
            changed_at(*shots[:2], place) and not changed_at(shots[0], shots[2], place) for place in DESK_TABLET)

    def full_again():
        tap_with(g, usb, "alt", "ret")
        g.ck["the DOS box has the screen again after the mouse"] = not windowed(g, "box-mouse-full")
        g.choose(QEMU_USB_MOUSE)
        g.move(*BOX_MOVE)

    for step, act in enumerate((lambda: g.move(*BOX_MOVE), lambda: g.button("left", True), let_go,
                                lambda: g.place(*BOX_TABLET), in_window, move_in_window, full_again), 1):
        if not g.wait_log("LEG POINTER %d" % step, 1, 30):
            break
        time.sleep(1)
        act()
        g.press(usb, "spc")
    g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 1, 60)


def read_box(g, usb):
    """Keys, lock lights, wheel and tablet in a DOS box, the tablet in Windows, and a key and a
    button held while Windows ends."""
    if not g.boot(timeout=90):
        return
    hub_check(g, 3)
    if not g.cmd(usb, "ECHO USB.KEYS.1", ["USB.KEYS.1"], "USB keyboard in DOS before Windows", usb=True):
        return
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    g.ck["the DOS box ran"] = g.wait_log("LEG START", 1, 120)
    if not g.ck["the DOS box ran"]:
        return
    time.sleep(8)
    g.ob["lock key times"] = type_in_box(g, usb)
    g.ck["the typing ended by Ctrl+Z"] = g.wait_log("LEG TYPED", 1, 30)
    if not g.ck["the typing ended by Ctrl+Z"]:
        screen(g, "box-not-ended")
        return
    point_in_box(g, usb)
    if not g.ck["the DOS box finished"]:
        screen(g, "box-not-finished")
        return
    time.sleep(6)
    g.place(*DESK_TABLET[0])
    shots = [screen(g, "tablet-1")]
    g.place(*DESK_TABLET[1])
    shots.append(screen(g, "tablet-2"))
    g.choose(QEMU_USB_MOUSE)
    g.move(5, 5, 4)
    shots.append(screen(g, "tablet-then-mouse"))
    boxes = g.ob["changed screen areas"] = [cursor_box(a, b) for a, b in zip(shots, shots[1:])]
    g.ck["the tablet put Windows' pointer at its place"] = tablet_box(boxes[0], picture_size(shots[0]))
    g.ck["the mouse moved it on from there"] = after_tablet(boxes, picture_size(shots[0]))
    log = g.log()[mark:]
    g.ob["Windows log"] = [line for line in log.splitlines() if not (TRACE_MARKERS.match(line)
                                                            or line.startswith("LEG BLOCK"))][-60:]
    g.ck["no failure logged inside Windows"] = not re.search(r"cut off|did not start|ran out|served late", log)
    hold_at_exit(g, usb)
    g.ending()


# ---- input-crit: DOS's critical error prompt, from the empty drive A: QEMU's PC has.
CRIT_TEXT = "typed after the answer"
CRIT_ROW = r"abort, retry, (?:ignore, )?fail\?"


def crit_files():
    lines = ("@ECHO OFF", r"C:\RDCU\MARKS.COM", "DIR A:", r"C:\RDCU\MARKC.COM",
             r"COPY CON C:\RDCU\TYPED.TXT", r"C:\RDCU\MARKD.COM", "EXIT")
    return {"/RDCU/LEG.BAT": ("\r\n".join(lines) + "\r\n").encode("ascii"),
            "/RDCU/MARKS.COM": e9_program("LEG START"), "/RDCU/MARKC.COM": e9_program("LEG ANSWERED"),
            "/RDCU/MARKD.COM": e9_program("LEG DONE")}


def crit_state(rows):
    """How many critical error prompts the screen shows, and whether the last one waits."""
    rows = [row for row in rows if row.strip(" \0")]
    return (sum(bool(re.search(CRIT_ROW, row, re.I)) for row in rows),
            bool(rows) and bool(re.search(CRIT_ROW + r"\s*$", rows[-1], re.I)))


def wait_crit(g, wanted, timeout):
    """The screen's prompts once wanted(count, waiting) holds, None if it does not in time."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and g.proc.poll() is None:
        state = crit_state(g.text())
        if wanted(*state):
            return state
        time.sleep(0.3)
    return None


def answer_crit(g, usb, where):
    """R, which must bring the prompt again, then F until none waits, on the USB keyboard alone. A
    key it does not deliver fails its check, and the PS/2 keyboard answers so that the rest is read."""
    first = wait_crit(g, lambda count, waiting: waiting, 60)
    g.ck[where + ": DOS asks about the empty drive"] = first is not None
    if first is None:
        g.shot(where + " no prompt")
        return False
    g.shot(where + " prompt")
    time.sleep(3)               # waiting in the handler, where only its own idle calls run
    g.press(usb, "r")
    again = wait_crit(g, lambda count, waiting: waiting and count > first[0], 30)
    g.ck[where + ": R on the USB keyboard tries again"] = again is not None
    failed = None
    count = (again or first)[0]
    for _ in range(6):
        g.press(usb, "f")
        after = wait_crit(g, lambda now, waiting, count=count: not waiting or now > count, 30)
        if after is None:
            break
        time.sleep(2)           # another call of the same command may ask again
        count, waiting = crit_state(g.text())
        if not waiting:
            failed = True
            break
    g.ck[where + ": F on the USB keyboard ends it"] = failed is not None
    g.shot(where + " answered")
    if failed is None:
        for _ in range(6):
            if not crit_state(g.text())[1]:
                break
            g.press(None, "f")
            time.sleep(4)
    return True


def crit_in_dos(g, usb, where):
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(usb, "DIR A:\n")
    answer_crit(g, usb, where)
    return g.cmd(usb, "ECHO USB.KEYS", ["USB.KEYS"], where + " USB keyboard after the answer", usb=True)


def read_crit(g, usb):
    """The prompt in DOS, in a DOS box of Windows and in DOS again."""
    if not g.boot(timeout=90):
        return
    hub_check(g, 2)
    if not crit_in_dos(g, usb, "DOS before Windows"):
        return
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    g.ck["the DOS box ran"] = g.wait_log("LEG START", 1, 120)
    g.ck["USB runs in Windows"] = g.wait_log("USB controller started", 1, 30)
    if not g.ck["the DOS box ran"]:
        return
    answer_crit(g, usb, "DOS box")
    g.ck["the DOS box went on after the answer"] = g.wait_log("LEG ANSWERED", 1, 60)
    if not g.ck["the DOS box went on after the answer"]:
        screen(g, "crit-stopped")
        return
    time.sleep(2)
    g.type(usb, CRIT_TEXT + "\n")
    g.press(usb, "ctrl", "z")
    g.press(usb, "ret")
    g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 1, 60)
    if not g.ck["the DOS box finished"]:
        screen(g, "crit-not-finished")
        return
    log = g.log()[mark:]
    g.ob["Windows log"] = [line for line in log.splitlines() if not (TRACE_MARKERS.match(line)
                                                            or line.startswith("LEG BLOCK"))][-60:]
    g.ck["no failure logged inside Windows"] = not re.search(r"cut off|did not start|ran out|served late", log)
    time.sleep(6)
    exit_mark = len(g.log())
    g.press(usb, "alt", "f4")
    time.sleep(3)
    g.press(usb, "ret")
    g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    if not g.ck["returned to DOS"]:
        return
    g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
    time.sleep(4)
    crit_in_dos(g, usb, "DOS after Windows")
    g.ending()


def crit_selfcheck():
    asked = "Abort, Retry, Fail?"
    assert crit_state([]) == (0, False) and crit_state(["C:\\>DIR A:", "", asked, "\0\0"]) == (1, True)
    assert crit_state([asked + "r", "Not ready reading drive A", asked]) == (2, True)
    assert crit_state([asked + "f", "Fail on INT 24", "C:\\>"]) == (1, False)
    leg = crit_files()["/RDCU/LEG.BAT"]
    assert leg.index(b"MARKS") < leg.index(b"DIR A:") < leg.index(b"MARKC") < leg.index(b"COPY CON") < leg.index(b"MARKD")

    def answered(taken, prompts=2):
        """A DOS that asks prompts times after R, and takes the keys of the keyboards in taken."""
        shown, left, clock = [asked], [prompts], [0]
        guest = Mock(ck={}, ob={})
        guest.proc.poll.return_value = None
        guest.text.side_effect = lambda: list(shown)

        def press(keyboard, key):
            if keyboard not in taken or not shown[-1].endswith("?"):
                return
            shown[-1] += key
            left[0] -= key == "f"
            shown.append(asked if left[0] > 0 else "C:\\>")

        guest.press.side_effect = press
        with patch.object(time, "sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)), \
             patch.object(time, "monotonic", side_effect=lambda: clock[0]):
            assert answer_crit(guest, "vga1", "x")
        return guest, shown

    guest, shown = answered(("vga1",))
    assert all(guest.ck.values()) and shown[-1] == "C:\\>" and None not in [e.args[0] for e in guest.press.call_args_list]
    guest, shown = answered((None,))
    assert [name for name, passed in guest.ck.items() if not passed] == [
        "x: R on the USB keyboard tries again", "x: F on the USB keyboard ends it"] and shown[-1] == "C:\\>"


def read_box_off(g):
    """The control of read_box: with /NOVXD the same keys from the PS/2 keyboard. What the DOS box's
    screen shows after Alt+Tab and Alt+Enter is then Windows' and the emulator's own."""
    if not g.boot(timeout=90):
        return
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    g.ck["the DOS box ran"] = g.wait_log("LEG START", 1, 120)
    if not g.ck["the DOS box ran"]:
        return
    time.sleep(8)
    type_in_box(g, None)
    for step in range(1, BOX_STEPS + 1):
        if not g.wait_log("LEG POINTER %d" % step, 1, 30):
            break
        time.sleep(1)
        g.press(None, "spc")
    g.ck["the DOS box finished"] = g.wait_log("LEG DONE", 1, 60)
    if not g.ck["the DOS box finished"]:
        return
    time.sleep(6)
    exit_mark = len(g.log())
    g.press(None, "alt", "f4")
    time.sleep(3)
    g.press(None, "ret")
    g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    g.ending()


def after_tablet(boxes, size):
    """A short relative move after the tablet: a small change near the tablet's last place."""
    box = boxes[1]
    if box is None:
        return False
    left, top = (place * (length - 1) / 32767 for place, length in zip(DESK_TABLET[1], size))
    return (abs(box[0] - left) <= 24 and abs(box[1] - top) <= 24 and
            box[2] - box[0] < 150 and box[3] - box[1] < 150)


def hold_at_exit(g, usb):
    """X on the USB keyboard and the USB mouse's left button stay down from the exit box until
    DOS serves USB again. The PS/2 keyboard answers the box."""
    exit_mark = len(g.log())
    g.press(usb, "alt", "f4")
    time.sleep(3)
    screen(g, "box-exit")
    g.button("left", True)
    g.down(usb, "x")
    time.sleep(1)
    g.press(None, "ret")
    g.ck["Windows ended with a key and a button held"] = g.wait_log(R.HO_TAKE, 1, 90)
    g.ob["exit log"] = g.log()[exit_mark:].splitlines()[-40:]
    g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
    time.sleep(4)
    # Both still down: DOS has had no report of them since its fresh start, for QEMU's devices
    # report changes alone. What it shows now came over from Windows.
    rows = g.ob["DOS with the key still down"] = [row for row in g.text() if row.strip()]
    g.ck["no key came over from Windows, looked at while it was still held"] = g.prompt_back(rows)
    g.press(None, "ctrl", "c")
    time.sleep(1)
    g.ck["no button came over from Windows, asked while it was still held"] = g.mread(
        None, "the mouse in DOS, the button still held").get("b") == 0
    g.up(usb, "x")
    g.button("left", False)
    time.sleep(2)
    rows = g.ob["DOS after the key was let go"] = g.text()
    time.sleep(2)
    g.ck["the held key does not go on typing in DOS"] = g.text() == rows
    g.press(None, "ctrl", "c")
    time.sleep(1)
    g.cmd(usb, "ECHO USB.BACK.1", ["USB.BACK.1"], "USB keyboard in DOS after Windows", usb=True)
    g.ck["no button is held in DOS after Windows"] = g.mread(
        usb, "the mouse in DOS after Windows", usb=True).get("b") == 0


def compare_box(g):
    """After QEMU has ended: the box's files and the keyboard's lock lights."""
    typed, m33 = (H.get_file(g.disk, "/RDCU/" + name) for name in ("TYPED.TXT", "M33.TXT"))
    g.ob["TYPED.TXT"], g.ob["M33.TXT"] = (text.decode("cp437", "replace") if text is not None else None
                                          for text in (typed, m33))
    g.ck.update(box_verdict(typed, m33))
    events = g.ob["lock light reports"] = H.led_reports(Path(g.dir, "kbd.pcap"), stamped=True)
    marks = g.ob.get("lock key times", ())
    if len(marks) == 6:
        g.ck.update(lights(events, marks))
    else:
        g.ck["the lock keys were pressed"] = False


def box_selfcheck():
    typed = b"full screen\r\nCAPS LOCK\r\nafter caps\r\nafter alt tab\r\nin a window\r\nfull again\r\n"

    def m33(counted=(1, 1), **changed):
        rows = dict(reset=(0, 320, 100, 0, 0), wheel_call=(0, 320, 100, 0, 0), moved=(0, 360, 112, 40, 24),
                    held=(1, 360, 112, 0, 0), wheel=(0x0100, 360, 112, 0, 0), tablet=(0, 468, 48, 108, 0xFFC0),
                    window=(0, 468, 48, 0, 0), inside=(0, 468, 48, 0, 0), again=(0, 508, 72, 40, 24))
        rows.update(changed)
        text = "".join(("M33 PRESS=%04X RELEASE=%04X\r\n" % counted if name == "wheel" else "") +
                       "M33 B=%04X X=%04X Y=%04X MX=%04X MY=%04X\r\n" % row for name, row in rows.items() if row)
        return ("M33 RESET AX=FFFF BX=0003\r\n" + text).encode("ascii")

    assert all(box_verdict(typed, m33()).values()), box_verdict(typed, m33())
    assert not any(box_verdict(None, None).values())
    for text, rows, failed in (
            (typed.replace(b"CAPS LOCK", b"caps lock"), m33(), "the text typed in the DOS box, its Caps Lock line in capitals"),
            (typed.replace(b"in a window\r\n", b""), m33(), "the text typed in the DOS box, its Caps Lock line in capitals"),
            *((typed, m33(counted), "INT 33h counted the one press and the one release of the button")
              for counted in ((0, 1), (1, 0), (2, 1))),
            (typed, m33(moved=(0, 320, 100, 0, 0)), "the USB mouse moved the DOS box's pointer"),
            (typed, m33(held=(0, 360, 112, 0, 0)), "the left button held is seen in the DOS box"),
            (typed, m33(wheel=(0xFF00, 360, 112, 0, 0)), "the button let go and one notch of the wheel are seen"),
            (typed, m33(wheel=(0x0101, 360, 112, 0, 0)), "the button let go and one notch of the wheel are seen"),
            (typed, m33(wheel=(0, 360, 112, 0, 0)), "the button let go and one notch of the wheel are seen"),
            # The pointer that Windows moves told to the DOS box too, at once or later; none when it has the screen again.
            *((typed, m33(inside=row), "in a window INT 33h gives the DOS box none of the pointer that Windows moves")
              for row in ((0, 468, 48, 5, 0), (1, 468, 48, 0, 0))),
            *((typed, m33(again=row), "full screen again the USB mouse moves the DOS box's pointer from where it was")
              for row in ((0, 468, 48, 0, 0), (0, 639, 199, 90, 80)))):
        assert [name for name, passed in box_verdict(text, rows).items() if not passed] == [failed], failed
    assert not box_verdict(typed, m33(tablet=(0, 360, 112, 0, 0)))["the tablet's place is the DOS box's pointer"]
    assert not box_verdict(typed, m33(tablet=None))["INT 33h answered each time"]

    caps, num = lights([], (1, 2, 3, 4, 5, 6))
    marks = (10, 20, 30, 40, 50, 60)
    good = [(5, 0), (12, 2), (22, 0), (42, 1), (52, 0)]
    assert all(lights(good, marks).values())
    assert not any(lights(None, marks).values()) and not any(lights([(5, 2)], marks).values())
    for events, failed in ((good[:1] + good[2:], [caps]), (good[:2] + good[3:], [caps]),
                           (good[:3] + good[4:], [num]), (good[:4], [num]),
                           ([(5, 0), (12, 4)] + good[2:], [caps])):
        assert [name for name, passed in lights(events, marks).items() if not passed] == failed, events
    size = 640, 480
    first, small = (156, 117, 480, 310), (468, 292, 500, 330)
    assert tablet_box(first, size) and after_tablet([first, small], size)
    for box in (None, small, (100, 117, 480, 310), (156, 117, 640, 480), (156, 117, 440, 310)):
        assert not tablet_box(box, size), box
    for box in (None, first, (156, 117, 190, 150), (468, 292, 639, 330)):
        assert not after_tablet([first, box], size), box
    files = box_files()
    leg = files["/RDCU/LEG.BAT"]
    assert leg.count(b"MREAD.COM") == 2 + BOX_STEPS and leg.count(b"PAUSE") == BOX_STEPS
    assert files["/RDCU/MARK4.COM"].endswith(b"LEG POINTER 4\r\n\0")


# ---- input-enum: Windows ended while a new device is enumerated (record 0010, section 22.1).
ENUM_TURNS = 12
ENUM_LIVE = 1.0                 # seconds from an address to its configuration, which a device that answers needs far less of
ENUM_MICE = 6                   # behind a new hub: enumeration has to outlast the time from the Enter key to the stop
ENUM_PERIOD = 0.21              # seconds from one mouse's address to the next one's, until a turn has shown it
ENUM_INSIDE = 0.008             # the end aimed at: this long after an address, about half way to the configuration
ENUM_LEAST = 0.05               # the first mouse's address is seen in the trace, and the key sent, within this


def enumerating(turn):
    """Whether the stop met the new devices' enumeration: Windows had addressed a mouse behind
    the new hub before it stopped the controller, and had not configured the device that it had
    addressed last. The mouse is known by an address given after the hub was configured: a hub that Windows
    addressed anew after that would be taken for one, and so would the hub itself where an older device was given a new address
    and configured with it at that time: QEMU's trace names a device by its address alone. The hub alone shows nothing of the mice, and a stop between two devices is
    no stop inside an enumeration. It has to follow the Enter key by QEMU's own trace, and the controller
    must not have been started again before the driver said "USB stopped": else the stop was one within Windows'
    work, and not its end. A stop or reset by that work which the end itself overtook, before the controller was
    started again, is not told from the end's. Nor is DOS's own reset, where the driver said "USB stopped" with the
    controller still running and DOS was quicker than the look at the log, a few milliseconds, or said it in the few
    between the look at the log's length and the Enter key. Nor is a device given up within the last second told from one under way.
    All times are of this PC's clock, which must not be set while the reading runs. A stop said later than a minute after
    the key fails its turn's check of a clean stop, though DOS may come back after it: the run's e9.log shows it, the turn's exit log may not."""
    return bool(turn["keyed"] and turn["stayed stopped"] and turn["addressed"] and turn["unfinished"]) and not turn["configured"]


def enum_delay(turns):
    """The next time of the Enter key, in seconds after the first mouse's address: such that the
    stop, which follows the key by about the time it took in the turns before, falls just after the
    address of a later mouse."""
    took = sorted(turn["key to stop"] for turn in turns if (turn.get("key to stop") or 0) > 0)
    if not took:
        return ENUM_LEAST
    period = next((turn["period"] for turn in reversed(turns) if (turn.get("period") or 0) > 0), ENUM_PERIOD)
    delay = ENUM_INSIDE - took[len(took) // 2]
    while delay < ENUM_LEAST:
        delay += period
    return delay


def enum_reaches(turns):
    """Whether an end can be aimed inside the enumeration at all: a key sent as early as it can
    be still stops the controller before Windows addresses the last mouse."""
    took = sorted(turn["key to stop"] for turn in turns if (turn.get("key to stop") or 0) > 0)
    period = next((turn["period"] for turn in reversed(turns) if (turn.get("period") or 0) > 0), ENUM_PERIOD)
    return not took or ENUM_LEAST + took[len(took) // 2] <= (ENUM_MICE - 1) * period + ENUM_INSIDE


def trace_whole(g):
    """QEMU's trace to the end of a line: one that is being written is waited for."""
    for _ in range(200):
        trace = trace_bytes(g)
        if not trace or trace.endswith(b"\n"):
            break
        time.sleep(0.005)
    return trace


def trace_mark(g):
    """Where the next whole line of the trace begins."""
    return trace_whole(g).rfind(b"\n") + 1


def trace_time(line):
    return datetime.fromisoformat(line.split(None, 1)[0].decode("ascii")).timestamp()


def enum_marks(g, launched, offset):
    """(when Windows gave each new device its address, when it stopped the controller or None),
    from QEMU's trace, whose clock is this machine's. The first is the hub, by the address it was configured with."""
    trace = trace_bytes(g)
    old = set(re.findall(rb"usb_set_addr dev (\d+)", trace[launched:offset]))
    given, hub = {}, False
    for line in trace[offset:].splitlines(keepends=True):
        if not line.endswith(b"\n"):
            break                       # still being written
        if any(name.encode("ascii") in line for name in ENUM_STOPS):
            return list(given.values()), trace_time(line)
        device = re.search(rb"usb_set_addr dev (\d+)", line)
        if device and device[1] not in old:
            if not hub:
                given.clear()
            given.setdefault(device[1], trace_time(line))
        done = re.search(rb"usb_set_config dev (\d+), config [1-9]\d*, ret 0\b", line)
        hub = hub or bool(done and done[1] in given)
    return list(given.values()), None


def enum_entered(g, offset):
    """When QEMU's PS/2 keyboard was given the Enter key, in the trace from offset and before the
    controller's stop, else None."""
    for line in trace_bytes(g)[offset:].splitlines(keepends=True):
        if not line.endswith(b"\n") or any(name.encode("ascii") in line for name in ENUM_STOPS):
            return None
        if [int(code) for code in PS2_DOWN.findall(line)] == [ENTER_CODE]:
            return trace_time(line)
    return None


def enum_ended(g, mark, timeout=60):
    """When the driver's "USB stopped" was seen in the log from mark on, by the clock of QEMU's trace,
    or None. Looked for often, since DOS starts the controller again soon after."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and g.proc.poll() is None:
        if "USB stopped" in g.log()[mark:]:
            return time.time()
        time.sleep(0.005)
    return None


def enum_stayed(g, offset, ended):
    """Whether the controller's first stop after offset came before ended, when the driver's word was seen, and
    the controller was not started again between the two. Where DOS was quicker than the look at the log
    it was, and the turn does not count."""
    stopped = False
    for line in trace_whole(g)[offset:].splitlines(keepends=True):
        if not line.endswith(b"\n"):
            return False                # it may be the start
        if b"usb_uhci_" in line and trace_time(line) > ended:
            break
        if any(name.encode("ascii") in line for name in ENUM_STOPS):
            stopped = True
        elif stopped and ENUM_START.encode("ascii") in line:
            return False
    return stopped


def enum_key(g, launched, offset, delay, timeout=20):
    """The Enter key that ends Windows, delay seconds after the first mouse behind the new hub has
    its address: when it was sent and how long the log was right before, or None where no mouse was addressed or Windows stopped first.
    By the PS/2 keyboard: Windows' driver reads no USB key while it enumerates, so that such a key
    ends Windows only after the last mouse."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        given, stopped = enum_marks(g, launched, offset)
        if stopped is not None:
            return None
        if len(given) >= 2:             # the hub is the first
            time.sleep(max(0, given[1] + delay - time.time()))
            if enum_marks(g, launched, offset)[1] is not None:
                return None
            sent, told = time.time(), len(g.log())
            g.press(None, "ret")
            return sent, told
        time.sleep(0.005)
    return None


def enum_since(g, launched, offset, plugged):
    """(addresses, configurations, whether the device addressed last, within the last second and after another was configured, had not been asked to take a configuration yet) of new devices in QEMU's trace from offset, where they were
    attached, to the controller's next stop or reset: nothing but Windows' driver ran in
    between. An address Windows had given out since it was started (launched) is an old
    device's: QEMU's trace names a device by its address alone, Windows gives a number in
    use to no other and does not address a running device again. A configuration counts where
    it succeeded and is not 0, once a device. None as well where the stop came before the last
    device was attached (plugged): the count would miss devices that were not there.
    None where the trace shows no stop."""
    trace = trace_bytes(g)
    old = set(re.findall(rb"usb_set_addr dev (\d+)", trace[launched:offset]))
    addresses, configured, last = set(), set(), None        # last: the address given last behind the hub, until its device is done with
    at = offset
    for line in trace[offset:].splitlines(keepends=True):
        if any(name.encode("ascii") in line for name in ENUM_STOPS):
            return (len(addresses), len(configured), last is not None and 0 <= trace_time(line) - addressed <= ENUM_LIVE) if at >= plugged else None
        at += len(line)
        given = re.search(rb"usb_set_addr dev (\d+)", line)
        if given and given[1] not in old:
            addresses.add(given[1])
            last, addressed = given[1] if configured else None, trace_time(line)       # the hub is configured first
        done = re.search(rb"usb_set_config dev (\d+), config [1-9]\d*, ret 0\b", line)
        if done and done[1] in addresses:
            configured.add(done[1])
        # Configured, or refused to be: either way its enumeration is over.
        tried = re.search(rb"usb_set_config dev (\d+), config [1-9]", line)
        if tried and tried[1] == last:
            last = None
    return None


def read_enum(g, usb, port):
    """A hub with mice plugged in around the end of Windows, until one end falls inside their enumeration."""
    if not g.boot(timeout=90):
        return
    hub_check(g, 1)
    turns = g.ob["ends of Windows"] = []
    for cycle in range(1, ENUM_TURNS + 1):
        label = f"WIN {cycle}"
        mark = len(g.log())
        if not g.cmd(usb, "ECHO USB.KEYS.%d" % cycle, ["USB.KEYS.%d" % cycle],
                     label + " USB keyboard in DOS before Windows", usb=True):
            return
        g.type(None, "CLS\n")
        time.sleep(1)
        launched = trace_mark(g)
        g.type(None, "C:\\WINDOWS\\WIN /3\n")
        if not g.wait_log(R.HO_GIVE, cycle, 120):
            g.ck[label + " stopped DOS USB"] = False
            return
        wait_windows(g, mark)
        g.ck[label + " USB ran in Windows"] = "USB running in Windows" in g.log()[mark:]
        g.press(usb, "alt", "f4")
        time.sleep(3)
        delay = enum_delay(turns)
        start = trace_mark(g)
        g.q.cmd("device_add", driver="usb-hub", id="late", bus="hc0.0", port=port)
        for n in range(1, ENUM_MICE + 1):
            g.q.cmd("device_add", driver="usb-mouse", id="late%d" % n, bus="hc0.0", port="%s.%d" % (port, n))
        plugged = trace_mark(g)
        sent = enum_key(g, launched, start, delay)
        g.ck[label + " Enter was sent while Windows ran, after the first new mouse's address"] = sent is not None
        if sent is None:                # neither is a matter of timing
            g.ob["to be looked at"] = "the controller was stopped or reset before the key that ends Windows" if (
                enum_marks(g, launched, start)[1] is not None) else "Windows' driver gave no mouse behind the new hub an address"
            return
        ended = enum_ended(g, sent[1])          # not one that was said before the key
        g.ck[label + " USB stopped cleanly"] = ended is not None
        # No stop after the plug: nothing of Windows' was met, and the next end tries again.
        addresses, configs, unfinished = enum_since(g, launched, start, plugged) or (0, 0, False)
        addressed, configured = addresses >= 2, configs > ENUM_MICE      # the hub and every mouse
        given, stopped = enum_marks(g, launched, start)
        entered = enum_entered(g, start)
        steps = sorted(b - a for a, b in zip(given[1:], given[2:]))
        turns.append({"delay": round(delay, 3), "key to stop": None if stopped is None or entered is None else round(stopped - entered, 3),
                      "keyed": entered is not None,
                      "stayed stopped": ended is not None and enum_stayed(g, start, ended),
                      "period": round(steps[len(steps) // 2], 3) if steps else None,
                      "after the last address": round(stopped - given[-1], 3) if given and stopped is not None else None,
                      "addresses": addresses, "configurations": configs,
                      "addressed": addressed, "configured": configured, "unfinished": unfinished})
        g.ob[label + " exit log"] = g.log()[mark:].splitlines()[-40:]
        g.ck[label + " returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, mark))
        if not g.ck[label + " returned to DOS"]:
            g.ob["to be looked at"] = ("Windows did not end: a fault, unless its question was not on the screen yet, three seconds "
                                       "after Alt+F4, as the Enter key came")
            return
        g.ck[label + " DOS controller restarted"] = g.wait_log(RESTART, cycle, 40)
        time.sleep(4)
        if not g.cmd(usb, "ECHO USB.BACK.%d" % cycle, ["USB.BACK.%d" % cycle],
                     label + " USB keyboard in DOS after Windows", usb=True):
            return
        if enumerating(turns[-1]):
            break
        for n in range(ENUM_MICE, 0, -1):
            g.q.cmd("device_del", id="late%d" % n)
        g.q.cmd("device_del", id="late")
        time.sleep(3)
    g.ck["one end of Windows fell inside the new device's enumeration"] = enumerating(turns[-1])
    if not enumerating(turns[-1]):
        if enum_reaches(turns):
            g.ob["to be made again"] = "no stop that ended Windows was seen between a new device's address and its configuration"
        else:                           # not chance: every turn's end comes after the last mouse
            g.ob["to be looked at"] = "from the Enter key to the stop Windows takes longer than the new mice's enumeration"
    g.ending()


def clock_tries_failed(log):
    """The tries of the core's check of Get_System_Time that failed: three make a check fail, and three
    such checks a declined offer. A try that passed is told by the same line."""
    return len(re.findall(r"vxd: clock: Get_System_Time (?:checked|stood) .*: failed", log))


def copied_selfcheck():
    """COPY's answer as MS-DOS 6.22 shows it is taken, and no other."""
    command = r"copy /b c:\rdcu\local.bin d:\again.bin"
    tried = "vxd: clock: Get_System_Time checked (%d of 3): 100 counts, 100 values seen, longest step 1, 9 reads: %s\r\n"
    assert clock_tries_failed(tried % (1, "passed")) == 0 and clock_tries_failed(tried % (1, "failed") + tried % (2, "passed")) == 1
    assert clock_tries_failed("vxd: clock: Get_System_Time stood still, or stepped other than by 1 or 2 in five windows, "
                              "while the stalls' rate was taken (1 of 3): failed\r\n") == 1
    for answer, passed in (("        1 file(s) copied", True), ("        0 file(s) copied", False),
                           ("Write fault error writing drive D", False)):
        assert H.command_matches(["C:\\>" + command, answer, "", "C:\\>"], ["C:\\>"], command, COPIED) is passed, answer


def hold_selfcheck():
    lock = "RDXMS LOCK 6610944 1052672 43272"

    def failed(what, *lines):
        lines = (lock, *lines) if what != "fence" else lines
        return {name for name, passed in hold_checks(what, "".join(line + "\r\n" for line in lines)).items()
                if not passed}

    mark = "RDCU TEST HOLD %d"
    late = "USB was served late, going on"
    assert not failed("late", mark % 3, late)
    # A late pass before the hold, a second one, or the wrong hold.
    assert failed("late", late, mark % 3) == {"the late warning is logged, after the hold"}
    assert failed("late", late, mark % 3, late) == {"the late warning is logged, after the hold"}
    assert "the test hold was made once" in failed("late", late)
    assert "the test hold was made once" in failed("late", mark % 2, late)

    limit, cut = "USB stop ran out of time", "USB controller cut off from memory"
    gave_up = lambda ms: "RDCU TEST HOLD 1 gave up after ms %08X" % ms
    assert not failed("stop", mark % 1, gave_up(10040), limit, cut)
    by_clock = "the stop gave up at its limit, by the guest's clock"
    assert failed("stop", mark % 1, gave_up(3000), limit, cut) == {by_clock}
    assert failed("stop", mark % 1, gave_up(60000), limit, cut) == {by_clock}
    order = "the limit, the time-out and the cut-off follow in that order"
    assert failed("stop", mark % 1, limit, cut) == {by_clock, order}
    assert failed("stop", limit, mark % 1, gave_up(10040), cut) == {"the time-out is logged once, after the hold",
                                                                    order}
    assert failed("stop", mark % 1, cut, gave_up(10040), limit) == {order}
    assert failed("stop", mark % 1, limit, cut, gave_up(10040)) == {order}
    # A part of the line ahead of the others is not the line.
    assert failed("stop", mark % 1, "RDCU TEST HOLD 1 gave up", limit, cut, gave_up(10040)) == {order}
    assert failed("stop", mark % 1, gave_up(10040), limit, cut, "USB stopped") == {"no clean stop is logged"}
    assert not failed("fail", mark % 2, cut)
    assert failed("fail", mark % 2, cut, "RDXMS FREE 43272") == {"DOS did not free the memory the controller was given"}
    assert failed("fail", cut, mark % 2) == {"the controller is cut off once, after the hold"}
    assert not failed("decline", mark % 4) and not failed("never", mark % 5)
    assert failed("decline") == {"the test hold was made once"}

    unfenced = "USB controller NOT cut off from memory"
    kept = "DOS did not free the memory the controller was given"
    assert not failed("fence", lock, mark % 8, unfenced)
    assert failed("fence", lock, mark % 8, unfenced, "RDXMS FREE 43272") == {kept}      # freed under a running controller
    assert failed("fence", mark % 8, unfenced) == {kept}                                # a shell that writes no such line
    assert failed("fence", lock, mark % 8, cut) == {
        "the fence that is not proved is told once, after the hold", "no cut-off is told"}
    assert failed("fence", lock, unfenced, mark % 8) == {"the fence that is not proved is told once, after the hold"}
    block = dict(phase=4, terminal=2, rows=[5] + [0] * 15, dma_phys=0x64E000, dma_bytes=TRANSFER_DMA)
    locked = re.search(TRANSFER_LOCK, lock, re.M)
    assert retained({0x800: block}, 5, locked) and not retained({0x800: block}, 4, locked)
    assert not retained({}, 5, locked) and not retained({0x800: block}, 5, None)
    for changed in (dict(phase=3), dict(terminal=1), dict(rows=[0x103] + [0] * 15), dict(rows=[0] * 16),
                    dict(rows=[5, 4] + [0] * 14), dict(dma_bytes=0), dict(dma_phys=0), dict(dma_phys=0x64F000)):
        assert not retained({0x800: {**block, **changed}}, 5, locked), changed

    offers = lambda phase: {0x800: dict(generation=7, echoed=7 if phase else 0, phase=phase)}
    assert left_unanswered(offers(0)) and not left_unanswered(offers(1)) and not left_unanswered({})
    assert declined(offers(1)) and not declined(offers(0))


def witness_selfcheck():
    """The PS/2 keyboard's witness: a command on the screen that the PS/2 keyboard was not
    given keys for does not pass."""
    check = "PS/2 keyboard now: the command's keys went to the PS/2 keyboard"
    swapped = PS2_WIN_KEYS[:-2] + [30, 28]          # a key missing, another in its place
    for given, passed in (([], False), (PS2_WIN_KEYS[1:], False), (PS2_WIN_KEYS, True), (swapped, False),
                          (PS2_WIN_KEYS + [28], False)):
        guest = SimpleNamespace(ck={}, ob={}, press=Mock(), cmd=Mock(), type=Mock(), log=Mock(return_value=""))
        with patch.object(R, "typed_blind", return_value=False), patch.object(time, "sleep"), \
             patch.object(sys.modules[__name__], "ps2_keys", Mock(side_effect=([1], [1] + given))):
            observe_usb_keyboard(guest, "vga1", "now")
        assert guest.ck[check] is passed, given
    with tempfile.TemporaryDirectory() as folder:
        guest = SimpleNamespace(dir=folder)
        assert ps2_keys(guest) == []
        key = b"ps2_keyboard_event 000001 lnx 18 down %d modifier 0x0 modifiers 0x0 set 2 xlate 1\n"
        Path(folder, "kbc.trace").write_bytes((key % 1 + key % 0) * 3 + b"pckbd_kbd_read_data 0x12\n")
        assert ps2_keys(guest) == [18, 18, 18]
    assert reading_trace("win") == reading_trace("both") == ("ps2_keyboard_event",)
    assert {*ENUM_EVENTS, *ENUM_STOPS, ENUM_START, "ps2_keyboard_event"} == set(reading_trace("input-enum"))
    assert reading_trace("disk-cd-two") == CD_TRACE == reading_trace("disk-cd-close")[:-1] and not reading_trace("disk")


def enum_selfcheck():
    def turn(addressed, configured, unfinished, keyed=True, stayed=True):
        return {"addressed": addressed, "configured": configured, "unfinished": unfinished, "keyed": keyed, "stayed stopped": stayed}

    assert enumerating(turn(True, False, True)) and not enumerating(turn(True, False, True, False))
    assert not enumerating(turn(True, True, False)) and not enumerating(turn(False, False, False))
    assert not enumerating(turn(True, False, True, stayed=False))       # started again by Windows' own work
    assert not enumerating(turn(False, False, True))            # the hub alone
    assert not enumerating(turn(True, False, False))            # between two mice
    near = lambda value, wanted: abs(value - wanted) < 1e-6
    assert enum_delay([]) == ENUM_LEAST == enum_delay([{"key to stop": None, "period": 0.3}])
    # The stop 0.1 s after the key: at 0.118 s it falls 8 ms after the next address.
    assert near(enum_delay([{"key to stop": 0.1, "period": None}]), ENUM_PERIOD + ENUM_INSIDE - 0.1)
    assert near(enum_delay([{"key to stop": 0.1, "period": 0.3}, {"key to stop": 0.2, "period": None},
                            {"key to stop": 0.9, "period": None}]), 0.3 + ENUM_INSIDE - 0.2)
    assert near(enum_delay([{"key to stop": 0.1, "period": -3.0}]), ENUM_PERIOD + ENUM_INSIDE - 0.1)      # the clock was set back
    assert near(enum_delay([{"key to stop": 0.5, "period": 0.2}]), 0.6 + ENUM_INSIDE - 0.5)
    # Figures of runs with Windows 3.1 and 3.11: 0.7 s from the key to the stop, a mouse each 0.215 s.
    measured = [{"key to stop": 0.73, "period": 0.215}]
    aimed = (enum_delay(measured) + 0.73 - ENUM_INSIDE) / 0.215
    assert enum_reaches([]) and enum_reaches(measured) and near(aimed, round(aimed)) and 0 < aimed <= ENUM_MICE - 1
    assert not enum_reaches([{"key to stop": 1.5, "period": 0.215}])
    with tempfile.TemporaryDirectory() as folder:
        guest = SimpleNamespace(dir=folder)
        assert enum_since(guest, 0, 0, 0) is None
        tenths = itertools.count(100)

        def stamped(lines):
            return "".join("2000-01-01T00:00:%04.1fZ %s\n" % (next(tenths) / 10, line) for line in lines.splitlines())

        before = stamped("usb_set_addr dev 2\nusb_uhci_schedule_stop \n")      # DOS's, before Windows
        new = stamped("usb_set_addr dev 3\nusb_set_config dev 3, config 1, ret 0\n"
               "usb_set_config dev 3, config 1, ret 0\nusb_set_config dev 4, config 0, ret 0\n"
               "usb_set_config dev 4, config 1, ret -3\nusb_set_configuration other\nusb_set_addr dev 4\n")
        after = stamped("usb_uhci_reset \nusb_set_addr dev 5\n")                  # DOS's, after Windows
        trace = Path(folder, "kbc.trace")
        trace.write_bytes((before + new).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before)) is None   # no stop shown: nothing counted
        trace.write_bytes((before + new + after).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before + new)) == (2, 1, True)
        tenths = itertools.count(300)       # given up long before the stop, without a configuration
        idle = stamped("usb_uhci_schedule_stop \n")
        trace.write_bytes((before + new + idle).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before + new)) == (2, 1, False)
        tenths = itertools.count(100)       # the clock set back before the stop
        trace.write_bytes((before + new + stamped("usb_uhci_schedule_stop \n")).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before + new)) == (2, 1, False)
        tenths = itertools.count(110)
        done = new + stamped("usb_set_config dev 4, config 1, ret 0\n")
        trace.write_bytes((before + done + after).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before + done)) == (2, 2, False)
        refused = new + stamped("usb_set_config dev 4, config 1, ret -3\n")
        trace.write_bytes((before + refused + after).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before + refused)) == (2, 1, False)
        trace.write_bytes((before + new + after).encode("ascii"))
        assert enum_since(guest, 0, len(before + new), len(before + new)) == (0, 0, False)     # plugged in too late
        assert enum_since(guest, 0, len(before), len(before + new + after)) is None     # stopped mid-plug
        # A configuration of a device that was given no address since is not the hub's.
        kept = stamped("usb_set_addr dev 5\nusb_set_config dev 9, config 1, ret 0\nusb_set_addr dev 6\n")
        trace.write_bytes((before + kept + after).encode("ascii"))
        assert (enum_since(guest, 0, len(before), len(before + kept)) or (0, 0))[:2] == (2, 0)
        # Windows' keyboard, at address 3 since its start, addressed and configured again.
        old = stamped("usb_set_addr dev 3\n")
        trace.write_bytes((old + new + after).encode("ascii"))
        assert enum_since(guest, 0, len(old), len(old + new)) == (1, 0, False)
        # Two addresses before any configuration: the second may be the hub's too.
        both = stamped("usb_set_addr dev 5\nusb_set_addr dev 6\nusb_set_config dev 5, config 1, ret 0\n")
        trace.write_bytes((before + both + after).encode("ascii"))
        assert enum_since(guest, 0, len(before), len(before + both)) == (2, 1, False)
        # The key goes after the second new device, the first mouse, and never after the stop.
        line = "2000-01-01T00:00:%02dZ usb_set_addr dev %d\n"
        at = trace_time((line % (3, 5)).encode("ascii"))
        hub = line % (2, 4) + "2000-01-01T00:00:02Z usb_set_config dev 4, config 1, ret 0\n"
        for text, wanted in ((line % (1, 3) + hub + line % (3, 5), at + 0.25),
                             (line % (1, 3) + line % (1, 6) + hub + line % (3, 5), at + 0.25),      # the hub addressed twice
                             (line % (1, 3) + line % (2, 4) + line % (3, 5), None),                 # and never configured
                             (line % (1, 3) + hub, None),
                             (line % (1, 3) + hub + (line % (3, 5))[:-1], None),
                             (line % (1, 3) + hub + "2000-01-01T00:00:03Z usb_uhci_schedule_stop \n"
                              + line % (4, 5), None)):
            trace.write_bytes(text.encode("ascii"))
            guest.press, guest.log, clock = Mock(), lambda: "log", [at + 0.01]
            nap = lambda seconds: clock.__setitem__(0, clock[0] + seconds)
            with patch.object(time, "sleep", side_effect=nap), patch.object(time, "time", side_effect=lambda: clock[0]), \
                 patch.object(time, "monotonic", side_effect=lambda: clock[0]):
                sent = enum_key(guest, 0, len(line % (1, 3)), 0.25)
            assert sent == wanted or wanted is not None and near(sent[0], wanted) and sent[1] == 3, (text, sent)
            assert guest.press.call_args_list == ([call(None, "ret")] if wanted else [])
        with patch.object(sys.modules[__name__], "enum_marks", side_effect=(([1.0, 2.0], None), ([1.0, 2.0], 3.0))), patch.object(time, "sleep"):
            assert enum_key(guest, 0, 0, 0.25) is None and not guest.press.called       # stopped in the delay
        assert enum_marks(guest, 0, len(line % (1, 3))) == ([at - 1], at)
        # The Enter key's press before the stop: not its release, not another key, and not after the stop.
        key = "2000-01-01T00:00:02Z ps2_keyboard_event 000001 lnx %d down %d modifier 0x0 modifiers 0x0 set 2 xlate 1\n"
        stop = "2000-01-01T00:00:03Z usb_uhci_schedule_stop \n"
        for text, wanted in ((key % (28, 1) + stop, at - 1), (stop + key % (28, 1), None), (key % (28, 0) + stop, None),
                             (key % (56, 1) + stop, None), ((key % (28, 1))[:-1], None), ("", None)):
            trace.write_bytes((key % (28, 1) + text).encode("ascii"))
            assert enum_entered(guest, len(key % (28, 1))) == wanted, text
        began = "2000-01-01T00:00:%02dZ usb_uhci_schedule_start \n"
        for text, wanted in ((stop, True), (stop + began % 4, False), (stop + began % 6, True), (began % 2 + stop, True),
                             (stop + stop + began % 5, False), (stop + (began % 4)[:-1], False), ("", False),
                             (stop.replace(":03Z", ":06Z"), False)):         # DOS's own, after the driver's word
            trace.write_bytes((began % 4 + text).encode("ascii"))
            with patch.object(time, "sleep"):
                assert enum_stayed(guest, len(began % 4), at + 2) is wanted, text
        logs = iter(("USB stopped\n", "USB stopped\n", "USB stopped\nUSB stopped\n"))
        guest.log, guest.proc = (lambda: next(logs)), Mock(**{"poll.return_value": None})
        with patch.object(time, "sleep"), patch.object(time, "time", return_value=5.0):
            assert enum_ended(guest, len("USB stopped\n")) == 5.0
        for text, wanted in (("", 0), ("a\nb\n", 4), ("a\n2000-01-", 2)):
            trace.write_bytes(text.encode("ascii"))
            with patch.object(time, "sleep"):
                assert trace_mark(guest) == wanted
        guest.proc.poll.return_value = 1
        assert enum_ended(guest, 0) is None


# ---- input-callback: the mouse driver's callback while the System VM is inside DOS or the BIOS
# (record 0010, section 20.8), by the counts of the probe images (src/win386/rdcuvinb.c).
CALLBACKS_LEAST = 5             # in each half of the reads, of the hundreds that a minute gives room for


def callback_file():
    """LOCAL.BIN as WINCALL.EXE checks it: each byte says its place in its block, and the block."""
    return b"".join(bytes((i ^ i >> 8 ^ block * 37) & 0xFF for i in range(P.READ_BYTES)) for block in range(64))


def counted_apart(log):
    """What the probe counts apart (rdcuvinb.c), the last count of each kind: RF alone cleared or
    set, in V86 (CBRF, CBRFS) and in protected mode (CBRFP, CBRFSP), and a V86 client's saved IOPL
    raised (CBIOPL)."""
    seen = dict.fromkeys(("CBRF", "CBRFP", "CBRFS", "CBRFSP", "CBIOPL"), 0)
    for name, figures in P.events(log):
        if name in seen and figures:
            seen[name] = figures[0]
    return seen


def callback_verdict(log):
    """The probe's last counts: callbacks run from protected mode, from V86 mode, not run or not in
    protected mode, and with the registers or the mode not put back. A V86-mode System VM is one in
    a call of DOS or the BIOS, which here is the read of a Windows program that goes on reading."""
    counts = [figures for name, figures in P.events(log) if name == "MOUSE"]
    keys = [figures for name, figures in P.events(log) if name == "KEYS"]
    begun, over = log.find("LEG READS"), log.find("LEG AFTER L")
    during = [figures for name, figures in P.events(log[begun:over] if 0 <= begun < over else "") if name == "MOUSE"]
    last = counts[-1] if counts else [0, 0, 1, 1]
    # By the places in the log: the driver writes a line at each callback and its pump one a second.
    text = log[begun:over] if 0 <= begun < over else ""
    marks = [(match.start(), int(match[1], 16)) for match in re.finditer(
        r"^RDCU PROBE (?:MOUSE [0-9A-F]{8} ([0-9A-F]{8})|PUMP).*$", text, re.M) if match[1]]
    seconds = [match.start() for match in re.finditer("^RDCU PROBE PUMP", text, re.M)]
    middle = seconds[len(seconds) // 2] if seconds else 0
    halves = [[count for at, count in marks if (at < middle) == first] for first in (True, False)]
    checks = {"callbacks came while the System VM was inside DOS or the BIOS":
                  bool(during) and all(half and half[-1] - half[0] >= CALLBACKS_LEAST for half in halves),
              "every callback ran in protected mode": bool(counts) and last[2] == 0,
              "the registers and the mode were put back after each": bool(counts) and last[3] == 0,
              "every read of the program was whole": 0 <= begun < over and "LEG FAILED" not in log,
              "Windows had the USB mouse's button pressed and let go":
                  [bool(int(n)) for n in re.findall(r"^LEG BUTTON ([01])", text, re.M)] == [True, False],
              "every key was given to Windows from a global event": bool(keys) and keys[-1][0] > 0 and keys[-1][1] == 0}
    return checks, dict(zip(("from protected mode", "from V86 mode", "not run in protected mode", "not put back"), last))


def callback_selfcheck():
    assert counted_apart(P.say("CBRFSP", 1) + P.say("CBRFSP", 2) + P.say("CBIOPL", 7)) == {
        "CBRF": 0, "CBRFP": 0, "CBRFS": 0, "CBRFSP": 2, "CBIOPL": 7}
    def log(*counts, end="LEG AFTER L\r\n", keys=(12, 0), button="LEG BUTTON 1\r\nLEG BUTTON 0\r\n"):
        """Four seconds of reads, one row of counts at each second's begin and end."""
        rows = [P.say("PUMP", 90, 1000, 1, 0) + P.say("MOUSE", *row) for row in counts]
        return P.say("MOUSE", 3, 0, 0, 0) + "LEG READS\r\n" + button + "".join(rows) + end + P.say("KEYS", *keys)

    good = (4, 1, 0, 0), (5, 10, 0, 0), (6, 20, 0, 0), (9, 40, 0, 0)
    changed = lambda *row: log(*good[:3], row)
    names = list(callback_verdict(log(*good))[0])
    for shown, failed in ((log(*good), []), (log(*((n, 0, 0, 0) for n in range(4, 90, 20))), names[:1]),
                          (changed(9, 40, 1, 0), names[1:2]), (changed(9, 40, 0, 1), names[2:3]),
                          (log(*good, keys=(12, 1)), names[5:]), (log(*good, keys=(0, 0)), names[5:]),
                          (log(*good, button=""), names[4:5]), (log(*good, button="LEG BUTTON 1\r\n"), names[4:5]),
                          (log(*good, end="LEG FAILED\r\n"), [names[0], *names[3:5]]), ("", names),
                          # A burst, and nothing in the second half.
                          (log(good[0], good[3], good[3], good[3]), names[:1]),
                          # V86-mode callbacks, but none while the program read.
                          (log() + P.say("MOUSE", 9, 40, 0, 0), names[:1])):
        assert [name for name, passed in callback_verdict(shown)[0].items() if not passed] == failed, shown
    local = callback_file()
    assert len(local) == 64 * P.READ_BYTES and local[:3] == b"\0\1\2" and local[P.READ_BYTES + 256] == 1 ^ 37


def read_callback(g, usb):
    """The USB mouse moved without a pause while a Windows program reads a file of the IDE disk."""
    if not g.boot(timeout=90):
        return
    if not g.cmd(usb, "ECHO USB.KEYS.1", ["USB.KEYS.1"], "USB keyboard in DOS before Windows", usb=True):
        return
    g.type(None, "C:\\RDCU\\HOLD.COM\n")
    time.sleep(1)
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    wait_windows(g, mark)
    g.ck["USB running in Windows"] = g.wait_log("USB controller started", 1, 60)
    g.ck["QEMU sends motion to the USB mouse"] = g.choose(QEMU_USB_MOUSE)
    # Text in a Windows control, a dialog's line, as well: the program runs only where each letter came.
    P.run(g, r"C:\RDCU\WINCALL.EXE L F", usb)
    g.ck["the command typed with the USB keyboard in a Windows dialog ran"] = g.wait_log("LEG READS", 1, 60)
    over = lambda: re.search("LEG AFTER L|LEG FAILED", g.log()[mark:])

    def shake(seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline and not over():
            for count in (4, -4):
                g.hmp("mouse_move %d 0" % count)
                time.sleep(0.05)

    shake(10)
    # The pointer drawn on its way while the reads go on, not only afterwards.
    boxes = usb_motion(g, "during the reads", 1, [screen(g, "callback-reads")])
    g.ck["the pointer moves with the USB mouse during the reads, each way and as far"] = not over() and pointer_path(boxes)
    for x, y in MOTION:                         # back to where it was
        for _ in range(5):
            g.hmp("mouse_move %d %d" % (-x // 5, -y // 5))
            time.sleep(0.05)
    for down in (True, False):                  # Windows' own state of the button, as WINCALL.EXE asks it
        g.button("left", down)
        g.wait_log("LEG BUTTON %d" % down, 1, 20)
    shake(240)                                  # a minute by Windows' clock
    time.sleep(3)
    boxes = usb_motion(g, "after the reads", 2, [screen(g, "callback-start")])
    g.ck["the pointer moves with the USB mouse afterwards, each way and as far"] = pointer_path(boxes)
    exit_mark = len(g.log())
    g.press(usb, "alt", "f4")
    time.sleep(3)
    g.press(usb, "ret")
    g.ck["returned to DOS"] = bool(wait_prompt(g, R.HO_TAKE, exit_mark))
    g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    g.ck["DOS controller restarted"] = g.wait_log(RESTART, 1, 40)
    checks, g.ob["callbacks"] = callback_verdict(g.log()[mark:])
    g.ob["differences counted apart"] = counted_apart(g.log()[mark:])
    g.ck.update(checks)
    g.ending()


# ---- the wiring: --hub, and the files a reading takes from beside the probe.
def wiring(a, count):
    """The controller, with --hub QEMU's hub on it, and count ports for full-speed devices."""
    if not getattr(a, "hub", False):
        return R.layout(a.hc, count)
    if a.hc == "ehci":          # the hub is a full-speed device, for a companion controller
        ctl, root = H.ich9_controllers(), "1"
    else:
        ctl, (root,) = R.layout(a.hc, 1)
    return ctl + ["usb-hub,id=hub1,bus=hc0.0,port=" + root], ["%s.%d" % (root, i + 1) for i in range(count)]


def behind_hub(text):
    """The names of the devices QEMU lists on a hub's port."""
    return [name for port, name in re.findall(r"Port ([\d.]+), Speed [\d.]+ Mb/s, Product ([^,\r\n]*)", text) if "." in port]


DOCK_PORT = "pcie-root-port,id=rp0,bus=pcie.0,chassis=1,slot=1"
BUILTIN = "qemu-xhci,id=hcb,p2=6,p3=4"          # --builtin: the computer's own beside the dock's
# QEMU's default on q35 hands a root port's hot plug to ACPI; the driver drives the slot itself.
DOCK_MACHINE = ["-global", "ICH9-LPC.acpi-pci-hotplug-with-bridge-support=off"]


def dock_controller(ctl):
    """The controller's -device string as device_add's arguments, on the root port."""
    driver, *props = ctl.split(",")
    return dict({k: int(v) if v.isdigit() else v for k, v in (p.split("=", 1) for p in props)}, driver=driver, bus="rp0")


def dock_up(g, usb):
    """The controller plugged in at the DOS prompt, then the keyboard on it."""
    ctl, ports = wiring(g.a, 2)
    count = len(re.findall(H.HIDDEV + "keyboard", g.log()))
    g.q.cmd("device_add", **dock_controller(ctl[0]))
    time.sleep(8)
    bus = "hcb.0" if getattr(g.a, "builtin", False) else "hc0.0"
    g.q.cmd("device_add", driver="usb-kbd", id="kbd", bus=bus, port=ports[0], display=usb)
    served = g.ck["a keyboard is served in DOS with the controller plugged in"] = g.wait_log(H.HIDDEV + "keyboard", count + 1, 60)
    return served


def hub_check(g, count):
    if getattr(g.a, "hub", False):
        names = g.ob["devices behind the hub"] = behind_hub(g.hmp("info usb"))
        g.ck["the USB devices are behind the hub"] = len(names) >= count


def load_programs(a):
    """The programs of the reading by name, each from beside the probe or made by NASM."""
    found = {}
    for name, source in PROGRAMS.get(a.reading, {}).items():
        path = Path(a.probe).with_name(name)
        source = source and Path(__file__).with_name(source)
        if path.is_file() or not (source and source.is_file()):
            found[name] = path.read_bytes()
            continue
        with tempfile.TemporaryDirectory() as folder:
            subprocess.check_call([rdcukit.nasm(), "-f", "bin", "-o", str(Path(folder, name)), str(source)])
            found[name] = Path(folder, name).read_bytes()
    return found


def build_record(a, shell, core, vxd, name):
    """The SHA-256 of all that a result is about: the driver's files, the test programs as they were
    put into the guest, and the rig's own scripts. A result counts for the build with these files."""
    ran = {"RDCUDOS.SYS": shell, "RDCUCORE.BIN": core, name: vxd, **a.programs}
    drivers = [mouse_driver(a)] if a.windrv else []
    if a.driver:
        drivers.append(Path(a.driver) / "RDCUCD.SYS")
    if a.reading in CD_READINGS:
        drivers += [Path(a.probe).with_name(file) for file in (
            "CDT.COM", "CDSPY.SYS", "MCIT.EXE", "MCICDA.DRV", "SHSUCDX.COM", "UDVD2.SYS")]
    here = Path(__file__).resolve().parent
    if a.reading in CD_READINGS:                # imported only when its reading begins
        drivers.append(here / "cdrun.py")
    scripts = {Path(module.__file__).resolve() for module in list(sys.modules.values()) if getattr(module, "__file__", None)}
    for path in (*drivers, Path(a.probe), Path(__file__), *sorted(path for path in scripts if path.parent == here)):
        if path.is_file():
            ran[path.name] = path.read_bytes()
    return {str(file): hashlib.sha256(data).hexdigest() for file, data in ran.items() if data is not None}


def mouse_driver(a):
    """RDCUMOUS.DRV beside the VxD, else beside the DOS driver or the probe: a kit has it once."""
    folders = Path(a.windrv), Path(a.driver), Path(a.probe).parent
    return next((folder / "RDCUMOUS.DRV" for folder in folders if (folder / "RDCUMOUS.DRV").is_file()),
                folders[0] / "RDCUMOUS.DRV")


def wiring_selfcheck():
    for hc, controllers, ports in (("uhci", 1, ["1.1", "1.2", "1.3"]), ("ohci", 1, ["1.1", "1.2", "1.3"]),
                                   ("ehci", 4, ["1.1", "1.2", "1.3"]), ("xhci", 1, ["2.1", "2.2", "2.3"])):
        devices, given = wiring(SimpleNamespace(hc=hc, hub=True), 3)
        assert given == ports and len(devices) == controllers + 1
        assert devices[-1] == "usb-hub,id=hub1,bus=hc0.0,port=" + ports[0][0]
        assert wiring(SimpleNamespace(hc=hc, hub=False), 2) == R.layout(hc, 2)
    listed = ("  Device 0.1, Port 1, Speed 12 Mb/s, Product QEMU USB Hub, ID: hub1\r\n"
              "  Device 0.2, Port 1.1, Speed 12 Mb/s, Product QEMU USB Keyboard, ID: kbd\r\n")
    guest = Mock(a=SimpleNamespace(hub=True), ck={}, ob={})
    guest.hmp.return_value = listed
    hub_check(guest, 1)
    assert guest.ck == {"the USB devices are behind the hub": True}
    hub_check(guest, 2)
    assert guest.ck == {"the USB devices are behind the hub": False}
    with tempfile.TemporaryDirectory() as folder:
        for name in ("one", "two"):
            Path(folder, name).mkdir()
        a = SimpleNamespace(reading="disk-swap", probe=str(Path(folder, "G7PROG.EXE")),
                            windrv=Path(folder, "one"), driver=Path(folder, "two"))
        assert mouse_driver(a) == Path(folder, "one", "RDCUMOUS.DRV")
        Path(folder, "two", "RDCUMOUS.DRV").write_bytes(b"")
        assert mouse_driver(a).parent.name == "two"
        Path(folder, "one", "RDCUMOUS.DRV").write_bytes(b"")
        assert mouse_driver(a).parent.name == "one"
        try:
            load_programs(a)
        except OSError:
            pass
        else:
            raise AssertionError("a missing PAGEPROG.EXE was accepted")
        Path(folder, "PAGEPROG.EXE").write_bytes(b"pages")
        assert load_programs(a) == {"PAGEPROG.EXE": b"pages"}
        a.reading = "input-box"
        Path(folder, "MREAD.COM").write_bytes(b"mouse")
        assert load_programs(a) == {"MREAD.COM": b"mouse"}
        a.reading = "disk"
        assert load_programs(a) == {}


def wait_prompt(g, pattern, mark, timeout=90):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and g.proc.poll() is None:
        if (pattern is None or re.search(pattern, g.log()[mark:])) and g.prompt_back(g.text()):
            return True
        time.sleep(0.5)
    return False


def prompt_then_words(txt):
    """DOS's words after Windows follow the prompt (record 0010, section 22.7: written at DOS's
    next idle point, on a new line, the prompt not written again)."""
    rows = [r.strip() for r in txt if r.strip()]
    last = next((i for i in range(len(rows) - 1, -1, -1) if rows[i].endswith(">")), None)
    return (last is not None and last + 1 < len(rows)
            and rows[last + 1].startswith(("USB was not available", "RDCUDOS:")))


def wait_prompt_and_words(g, pattern, mark, timeout=90):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and g.proc.poll() is None:
        if (pattern is None or re.search(pattern, g.log()[mark:])) and prompt_then_words(g.text()):
            time.sleep(1)           # the words are written a character at a time
            return True
        time.sleep(0.5)
    return False


def reading_trace(reading):
    """QEMU's trace events a reading judges, beside the keyboard controller's."""
    if reading == "input-enum":
        return (*ENUM_EVENTS, *ENUM_STOPS, ENUM_START, "ps2_keyboard_event")
    if reading == "disk-cd-close":
        return (*CD_TRACE, "ps2_keyboard_event")        # the order of the closing key and the read
    if reading == "disk-cd-two":
        return CD_TRACE
    if reading in ("win", "both"):
        return ("ps2_keyboard_event",)
    if reading in S.TRACED:
        return ("memory_region_ops_write", *TRANSFER_WRITE_EVENTS, "ps2_keyboard_event")
    return ()


PS2_DOWN = re.compile(rb"ps2_keyboard_event \S+ lnx (\d+) down 1\b")
# Linux's key codes, as QEMU's trace gives them, of "ECHO PS2.WIN" and Enter.
ENTER_CODE = 28
PS2_WIN_KEYS = [18, 46, 35, 24, 57, 25, 31, 3, 52, 17, 23, 49, ENTER_CODE]


def ps2_keys(g):
    """The keys QEMU has given its PS/2 keyboard as pressed, in order."""
    return [int(code) for code in PS2_DOWN.findall(trace_bytes(g))]


def observe_usb_keyboard(g, usb, phase):
    mark = len(g.log())
    seen = R.typed_blind(g, usb, "ECHO USB.WIN", "USB keyboard " + phase)
    logged = g.log()[mark:].count(H.FIRST_KEY_NOTICE)
    # SeaBIOS legacy USB can deliver the keystrokes through INT 16h when
    # RDCUDOS leaves the controller alone. The driver logs the first key arrival.
    g.ob["USB keyboard " + phase] = dict(seen=seen, logged=logged)
    g.ck["no driver-logged USB keyboard events " + phase] = logged == 0
    g.press(None, "ctrl", "c")
    # The images log no key event, so the witness is QEMU's: it gives each key to one keyboard,
    # and the PS/2 keyboard shows that it was given each of this command's. The screen is cleared
    # first, so that the count holds the command alone.
    g.type(None, "CLS\n")
    time.sleep(1)
    before = len(ps2_keys(g))
    g.cmd(None, "ECHO PS2.WIN", ["PS2.WIN"], "PS/2 keyboard " + phase, cls=False)
    given = g.ob["PS/2 keys " + phase] = ps2_keys(g)[before:]
    g.ck["PS/2 keyboard %s: the command's keys went to the PS/2 keyboard" % phase] = given == PS2_WIN_KEYS


def win_files():
    """The DOS box of the /WIN reading: a file of the stick, which DOS never served, read in Windows."""
    lines = ("@ECHO OFF", r"C:\RDCU\MARKS.COM", "PAUSE", r"COPY /B D:\STICK.TXT C:\RDCU\WSTICK.TXT > NUL",
             r"C:\RDCU\MARKD.COM", "EXIT", "")
    return {"/RDCU/LEG.BAT": "\r\n".join(lines).encode("ascii"), "/RDCU/WSTICK.TXT": b"",
            "/RDCU/MARKS.COM": e9_program("LEG START"), "/RDCU/MARKD.COM": e9_program("LEG DONE")}


def read_comparison(g, match, delta, usb, port):
    a = g.a
    reading = a.reading
    disabled = reading in ("win", "both")
    if reading == "both":
        boot, ok = g.wait_screen(re.escape(H.MARK), 90, "boot")
        g.ck["prompt after boot"] = ok
        g.ck["switch conflict shown at INIT"] = (
            CONFLICT in "\n".join(boot) and CONFLICT in g.log())
    else:
        ok = g.boot(timeout=90)
        g.ck["DOS reached the PCI probe"] = PCI_PROBE in g.log()
    if not ok:
        return

    letters = R.plug_stick(g, "st1", "sd1", port, wait=10 if disabled else 40)
    g.ck["USB storage has the expected DOS letter count"] = len(letters) == (0 if disabled else 1)
    if not g.ck["USB storage has the expected DOS letter count"]:
        return
    if disabled:
        observe_usb_keyboard(g, usb, "before Windows")
    else:
        command = "TYPE %s:\\STICK.TXT" % letters[0]
        g.cmd(usb, command, [STICK_TEXT], "USB keyboard and stick before Windows", usb=True)
    before = capture(g, "before Windows", match)
    functions = g.ob["USB controllers in configuration space"] = pci_functions(g)

    g.type(None, "CLS\n")
    time.sleep(1)
    loader = letters[0] if reading == "loader-served" else "C"
    # The current drive stays C:, so that a refusal can come only from the place of WIN.COM itself.
    mark = len(g.log())
    launch = loader + ":\\WINDOWS\\WIN /3"
    g.ob["Windows command"] = launch
    g.type(None, launch + "\n")
    if reading == "loader-served":
        if not wait_prompt(g, re.escape("shell: " + LOADER_REFUSAL), mark, timeout=45):
            g.ck["loader refusal returned to DOS"] = False
            g.r.update(diagnostics(g, "loader-refusal-timeout", before, delta))
            return
        shown = g.shot("loader refusal")
        g.ck["loader refusal shown on the DOS screen"] = (
            "RDCUDOS: " + LOADER_REFUSAL in "\n".join(shown))
        after = capture(g, "after refusal", match)
        g.cmd(usb, command, [STICK_TEXT], "USB keyboard and stick after refusal", usb=True)
        g.ck.update(check_reading(reading, a.version, before, after, after, g.log()[mark:]))
    else:
        if reading != "both" and not g.wait_log("RDCUWIN: 1605h return", 1, 120):
            g.ck["1605h returned"] = False
            g.r.update(diagnostics(g, "handover-timeout", before, delta))
            return
        wait_windows(g, mark)
        during = capture(g, "inside Windows", match)
        preexit = diagnostics(g, "before-exit", before.keys() | during.keys(), delta)
        if reading in ("win", "neither", "loader-clear"):
            g.ck["the offer's table is the PC's USB controllers, each " + (
                "a candidate" if reading == "win" else "released by DOS")] = inventory_verdict(
                during, functions, 3 if reading == "win" else 1)
        if reading == "win":
            g.ck["the DOS box ran"] = g.wait_log("LEG START", 1, 120)
            g.ck["the stick is drive D: in Windows"] = (
                g.wait_log(LETTER, 1, 40) and re.findall(LETTER, g.log()[mark:]) == ["D"])
            g.press(None, "spc")
            g.ck["the DOS box finished its copy from the stick"] = g.wait_log("LEG DONE", 1, 60)
            screen(g, "win-stick-read")
            time.sleep(3)
        g.press(None, "alt", "f4")
        time.sleep(3)
        g.press(None, "ret")
        ended = None if reading == "both" else "RDCUWIN: 1606h entry"
        back = wait_prompt(g, ended, mark)
        g.ck["Windows returned to the DOS prompt"] = back
        if not back:
            g.r.update(preexit)
            return
        after = capture(g, "after Windows", match)
        if disabled:
            observe_usb_keyboard(g, usb, "after Windows")
            # Between the broadcasts the enhanced mode driver serves the stick and logs its letter.
            outside = re.sub(r"(?s)RDCUWIN: 1605h return SIS returned.*?RDCUWIN: 1606h entry", "", g.log())
            g.ck["USB stick stayed unmounted in DOS"] = re.search(LETTER, outside) is None
        else:
            g.ck["same stick letter assigned after Windows"] = (
                g.wait_log(LETTER, 2, 40) and re.findall(LETTER, g.log()[mark:]) == letters)
            g.cmd(usb, command, [STICK_TEXT], "USB keyboard and stick after Windows", usb=True)
        log = g.log() if disabled else g.log()[mark:]
        g.ck.update(check_reading(reading, a.version, before, during, after, log))
    g.ob["DOS stop and restart log"] = R.ho_lines(g, mark)
    g.ending()


def expected_stop(a):
    """The leg that is read as the stop of issue 0020 (docs/testing/enh-xhci-legs.md)."""
    return bool(a.leg == "W3" and a.bios_kbd and a.hc in ("xhci", "nec") and not a.no_driver)


def leg_verdict(before, during, after, leg):
    """The offer of a --leg run. The images serve USB in Windows, so theirs reaches Running. The legs
    without one, and the skip-C images, whose driver code never runs, keep check_transfer."""
    if leg in NO_OFFER + SKIPC_LEGS:
        return check_transfer(before, during, after, leg)
    return check_live(before, during, after, LEGS[leg][0])


def read_plain_windows(g):
    g.shot("plain DOS before Windows")
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    time.sleep(STARTUP_WAIT)
    g.q.cmd("screendump", filename=str(Path(g.dir, "after-launch.png")), format="png")
    g.ob["control launch DOS text"] = [row for row in g.shot("after launch") if row.strip()]
    g.press(None, "alt", "f4")
    time.sleep(3)
    g.press(None, "ret")
    g.ck["Windows returned to the DOS prompt"] = wait_prompt(g, None, 0, timeout=40)


def read_guest(g, match, delta):
    a = g.a
    ctl, ports = wiring(a, 3 if getattr(a, "reading", None) in ("input-box", "disk-late", *P.PAIRS) else 2)
    g.late_port = ports[-1]
    usb = "vga1"
    if getattr(a, "reading", None) in INPUT_READINGS:
        keyboard = "usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]
        devs = ["usb-mouse,id=mouse,bus=hc0.0,port=%s" % ports[1]]
        if a.reading == "input-box":
            keyboard += ",pcap=" + str(Path(g.dir, "kbd.pcap"))
            devs.append("usb-tablet,id=tablet,bus=hc0.0,port=%s" % ports[2])
        elif a.reading == "input-enum":
            devs = []           # its mouse comes as Windows ends
        g.start(["secondary-vga,id=vga1"] + ctl + [keyboard] + devs)
        if a.reading in ("input-off", "input-ini-off", "input-memory"):
            read_input_off(g, match, usb)
        elif a.reading in HOLDS:
            read_hold(g, match, usb)
        elif a.reading == "input-box-off":
            read_box_off(g)
        elif a.reading == "input-crit":
            read_crit(g, usb)
        elif a.reading == "input-dead":
            read_dead(g, usb)
        elif a.reading == "input-callback":
            read_callback(g, usb)
        elif a.reading in B.READINGS:
            B.read(sys.modules[__name__], g, usb)
        elif a.reading == "input-box":
            read_box(g, usb)
        elif a.reading == "input-enum":
            read_enum(g, usb, ports[1])
        else:
            read_input(g, match, delta, usb)
        return
    if getattr(a, "reading", None) in CD_READINGS:
        read_cd(g, usb, ctl, ports)
        return
    if getattr(a, "reading", None) in S.READINGS:
        ctl = S.devices(a, ctl)
    if getattr(a, "reading", None) == "disk-irq-shared":
        # Four slots apart on one bus, both by pin A: the PC's bridge gives them one line.
        ctl = [ctl[0] + ",addr=0x8", *ctl[1:], "rtl8139,id=nic1,addr=0xc"]
    dock = getattr(a, "dock", False)
    devs = ["secondary-vga,id=vga1"] + ([DOCK_PORT] if dock else ctl)
    if dock and getattr(a, "builtin", False):
        devs.append(BUILTIN)
    # With QEMU's xHCI, a USB keyboard at boot and SMM off, Windows 3.0
    # returned to DOS without Program Manager, with the driver and with none.
    # The DOS driver's log on those stopping runs has no 1606h entry.
    # The cause is unknown. Windows started when the keyboard joined after boot.
    hotplug_kbd = a.hotplug_kbd or bool(
        a.leg and a.hc in ("xhci", "nec") and not a.bios_kbd and not a.no_usb_kbd
    )
    if not (a.no_usb_kbd or hotplug_kbd or dock):
        keyboard = "usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]
        if getattr(a, "reading", None) == "transfer":
            keyboard += ",pcap=" + str(Path(g.dir, "kbd.pcap"))
        devs.append(keyboard)
    extra = list(DOCK_MACHINE) if dock else []
    if not a.no_driver:
        stick = os.path.join(g.dir, "stick1.img")
        content = {"STICK.TXT": (STICK_TEXT + "\r\n").encode("ascii")}
        if getattr(a, "reading", None) in (*DISK_READINGS, *P.READINGS, *S.READINGS):
            content["SRC.BIN"] = disk_data(1)
        if getattr(a, "reading", None) == "disk-start":
            content["G7PROG.EXE"] = Path(a.probe).read_bytes()
        if getattr(a, "reading", None) in (*BIOS_READINGS, *P.PAIRS, *S.BIOS_STICK):      # there when the BIOS numbers its disks
            devs.append("usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s,bootindex=9" % ports[1])
        H.make_vol(stick, 32, False, content, "RDCUHAND")
        if getattr(a, "reading", None) == "disk-bios":
            with open(stick, "rb") as image:
                g.first_sector = image.read(512)        # before the guest can change it
            g.stick_sectors = os.path.getsize(stick) // 512
        if getattr(a, "reading", None) == "loader-served":
            copy_windows_to_stick(a.base, stick)
        extra += ["-drive", "if=none,id=sd1,format=raw,file=%s" % stick]
        if getattr(a, "reading", None) in S.READINGS:
            second = os.path.join(g.dir, "disk2.img")
            S.media(sys.modules[__name__], g, stick, second, g.driver_files)
            if a.reading == "start-second":
                extra += ["-drive", "if=none,id=hd1,format=raw,file=%s" % second]
                devs.append("ide-hd,drive=hd1,bus=ide.0,unit=1")
        if getattr(a, "reading", None) == "disk-late":  # plugged in while Windows runs
            second = os.path.join(g.dir, "stick2.img")
            H.make_vol(second, 32, False, {"LATE.BIN": disk_data(6)}, "RDCULATE")
            extra += ["-drive", "if=none,id=sd2,format=raw,file=%s" % second]
        if getattr(a, "reading", None) in P.PAIRS:      # DOS has the BIOS disk's letter: a unit of the driver's too
            second = os.path.join(g.dir, "stick2.img")
            H.make_vol(second, 32, False, {"SRC.BIN": disk_data(2)}, "RDCUTWO")
            extra += ["-drive", "if=none,id=sd2,format=raw,file=%s" % second]
    if a.leg in DIAGNOSTIC_LEGS:
        events = "int,cpu_reset,guest_errors"
        if a.leg in DOS_TRACE_LEGS and not a.trace_dos:
            # The DOS trace image itself: the code blocks run inside the driver's own memory,
            # so the lines kept before the first invalid opcode say where it came from.
            events += ",exec,nochain"
            extra += ["-dfilter", EXEC_RANGE]
        extra += ["-accel", "tcg", "-d", events, "-D", str(Path(g.dir, "qemu-int.log"))]
    g.start(devs, extra=extra, **({"usb_disk": ports[1]} if getattr(a, "reading", None) in S.BOOTS else {}))
    if getattr(a, "reading", None) in IRQ_READINGS:
        read_irq(g, usb, ports[1])
        return
    if getattr(a, "reading", None) in DISK_READINGS:
        read_disk(g, usb, ports[1], a.reading)
        if dock:
            g.ck["no controller ran out of DMA memory"] = "USB memory for the controllers ran out" not in g.log()
        return
    if getattr(a, "reading", None) in P.READINGS:
        P.read(sys.modules[__name__], g, match, usb, ports)
        return
    if getattr(a, "reading", None) in S.READINGS:
        S.read(sys.modules[__name__], g, match, usb, ports)
        return
    if getattr(a, "reading", None) == "transfer":
        read_transfer(g, match, delta, usb, ports[1])
        return
    if getattr(a, "reading", None):
        read_comparison(g, match, delta, usb, ports[1])
        return
    booted = g.boot(timeout=90)
    if a.no_driver:
        g.ck.pop("the driver's banner", None)
    if not booted:
        return
    if hotplug_kbd:
        if not a.no_driver:
            pattern = H.HIDDEV + "keyboard"
            count = len(re.findall(pattern, g.log()))
        g.q.cmd("device_add", driver="usb-kbd", id="kbd", bus="hc0.0", port=ports[0], display=usb)
        attached = True
        if not a.no_driver:
            attached = g.wait_log(pattern, count + 1, 40)
        else:                           # no driver to say so: QEMU lists what is on the bus
            attached = "QEMU USB Keyboard" in g.hmp("info usb")
        g.ck["USB keyboard attached after boot"] = attached
        time.sleep(2)
        if not attached:
            return
    if a.no_driver:
        read_plain_windows(g)
        return
    letters = R.plug_stick(g, "st1", "sd1", ports[1])
    g.ck["USB storage has one DOS letter before Windows"] = len(letters) == 1
    if len(letters) != 1:
        return
    command = "TYPE %s:\\STICK.TXT" % letters[0]
    g.cmd(usb, command, [STICK_TEXT], "USB keyboard and stick before Windows", usb=True)
    before = capture(g, "before Windows", match)
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    g.ck["1605h stopped DOS USB"] = g.wait_log(R.HO_GIVE, 1, 120)
    if not g.ck["1605h stopped DOS USB"]:
        if a.leg in DIAGNOSTIC_LEGS:
            sample_pm(g, "handover wait expired", None)
        g.r.update(diagnostics(g, "handover-timeout", before, delta))
        return
    wait_windows(g, mark)
    if expected_stop(a):
        # Issue 0020: read as the stop it is, each part of it.
        g.ck["the DOS prompt came back by itself"] = wait_prompt(g, None, mark, timeout=60)
        g.ob["screen after the stop"] = [row for row in g.shot("after the stop") if row.strip()]
        # The diagnostic shell writes a line as each broadcast comes to it, before anything else.
        log = g.log()[mark:]
        g.ck["no 1606h entry in the driver's log"] = ("RDCUWIN: 1605h entry" in log and
                                                      not re.search(R.HO_TAKE + "|RDCUWIN: 1606h entry", log))
        stands = [block for block in capture(g, "after the stop", match).values()
                  if block["state"] == 1 and block["generation"]]
        g.ck["the offer of 1605h still stands"] = len(stands) == 1
        g.ending()
        return
    try:
        during = capture(g, "inside Windows", match)
    except (RuntimeError, OSError, EOFError):
        g.r.update(diagnostics(g, "startup-sample-failed", before, delta))
        g.ck["resident block sampled before exit"] = False
        return
    # Whether Windows returns is only known after the exit keys. Preserve
    # this reading first, while the VMM is still in its original state.
    preexit = diagnostics(g, "before-exit", before.keys() | during.keys(), delta)
    back = False
    # Where the images serve USB, its keyboard ends Windows; nothing else would show that it works there.
    keyboard = usb if a.leg in ("W1", "W3") else None
    try:
        g.press(keyboard, "alt", "f4")
        time.sleep(3)
        g.press(keyboard, "ret")
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline and g.proc.poll() is None:
            if re.search(R.HO_TAKE, g.log()[mark:]) and g.prompt_back(g.text()):
                back = True
                break
            time.sleep(0.5)
    finally:
        g.ck["1606h returned to the DOS prompt"] = back
        if not back:
            g.r.update(preexit)
    if not back:
        return
    after = capture(g, "after Windows", match)
    g.ck.update(leg_verdict(before, during, after, a.leg))
    g.ck["controller started afresh"] = g.wait_log(RESTART, 1, 40)
    g.ck["same stick letter assigned after Windows"] = g.wait_log(LETTER, 2, 40) and re.findall(LETTER, g.log()[mark:]) == letters
    g.cmd(usb, command, [STICK_TEXT], "USB keyboard and stick after Windows", usb=True)
    g.ob["DOS stop and restart log"] = R.ho_lines(g, mark)
    g.ending()


def selfcheck():
    ap = argument_parser()
    required = ["--base", "base", "--driver", "dos", "--vxd", "vxd", "--probe", "probe",
                "--run", "run", "--qemu", "qemu", "--port", "1234", "--leg", "W3"]
    defaults = ap.parse_args(required)
    assert STARTUP_WAIT == 25
    assert defaults.ram is None
    assert defaults.smm == "auto"
    assert defaults.no_driver is False
    assert ap.parse_args(required + ["--no-driver"]).no_driver is True
    reading = required[:-2] + ["--reading", "neither", "--windows", "w30"]
    transfer = required[:-2] + ["--reading", "transfer", "--windows", "w30"]
    assert ap.parse_args(reading + ["--smm", "off"]).smm == "off"
    assert defaults.no_usb_kbd is False
    assert defaults.dock is False
    assert dock_controller(R.layout("xhci", 2)[0][0]) == dict(driver="qemu-xhci", id="hc0", p2=6, p3=4, bus="rp0")
    assert defaults.hotplug_kbd is False
    assert defaults.bios_kbd is False
    for argv, message in ((required + ["--ram", "0"], "--ram must be positive"),
                          (required + ["--ram", "-1"], "--ram must be positive"),
                          (required + ["--smm", "bad"], "argument --smm: invalid choice"),
                          (required + ["--hc", "bad"], "argument --hc: invalid choice"),
                          (required + ["--cpu", "bad"], "argument --cpu: invalid choice"),
                          (required + ["--ram", "bad"], "argument --ram: invalid int value"),
                          (required + ["--reading", "win"], "not allowed with argument --leg"),
                          (required[:-2], "one of the arguments --leg --reading is required"),
                          (required + ["--bios-kbd", "--hotplug-kbd"],
                           "argument --hotplug-kbd: not allowed with argument --bios-kbd"),
                          (reading + ["--no-driver"], "--no-driver is only for --leg W1, W3, W3N"),
                          (transfer, "--reading transfer and --trace-controller-writes require each other"),
                          (reading + ["--trace-controller-writes"],
                           "--reading transfer and --trace-controller-writes require each other"),
                          *((required[:-1] + [leg, "--no-driver"],
                             "--no-driver is only for --leg W1, W3, W3N")
                            for leg in ("W3T", "E3", "F1", "F3", "W2D", "W2", "W1T", "E1", "E1K", "E3K")),
                          (reading + ["--hc", "xhci"], "readings use UHCI; transfer also supports OHCI"),
                          (reading[:-2], "select a Windows version; WfW 3.11 supports loader and transfer readings"),
                          (reading[:-1] + ["wfw311"], "WfW 3.11 supports loader and transfer readings"),
                          (required + ["--windows", "w30"], "--windows is for --reading"),
                          (required + ["--dos", "fd14"],
                           "--dos fd14 and --windows-base require transfer or a driver-free control"),
                          (required + ["--no-driver", "--dos", "fd14"],
                           "--windows-base is required on fd14 only"),
                          (required + ["--no-usb-kbd"], "--no-usb-kbd requires --no-driver"),
                          (required + ["--hotplug-kbd", "--no-driver", "--no-usb-kbd"],
                           "--hotplug-kbd cannot be used with --no-usb-kbd"),
                          (reading + ["--hub"], "--hub is for the input and disk readings, without disk-irq"),
                          (required + ["--hub"], "--hub is for the input and disk readings, without disk-irq"),
                          (required[:-2] + ["--reading", "disk-irq", "--windows", "w31", "--hub"],
                           "--hub is for the input and disk readings, without disk-irq"),
                          *((required[:-2] + ["--reading", name, "--windows", "w30"],
                             name + " is read on Windows 3.1 and WfW 3.11")
                            for name in TWO_STARTS),
                          *((required[:-2] + ["--reading", "input-memory", "--windows", "w31", *ram],
                             "input-memory reads a PC on which DOS makes no offer for want of memory: give --ram 8")
                            for ram in ((), ("--ram", "16"))),
                          (reading + ["--hotplug-kbd"], "--hotplug-kbd requires --leg"),
                          (required + ["--hc", "xhci", "--hotplug-kbd", "--bios-kbd"],
                           "argument --bios-kbd: not allowed with argument --hotplug-kbd"),
                          (required + ["--hc", "xhci", "--no-driver", "--bios-kbd", "--no-usb-kbd"],
                           "--bios-kbd requires --leg and a USB keyboard"),
                          (reading + ["--bios-kbd"], "--bios-kbd requires --leg and a USB keyboard")):
        with patch.object(sys, "argv", ["enhancedrun.py"] + argv), patch.object(sys, "stderr") as stderr, \
             patch.object(Path, "read_bytes", side_effect=AssertionError("read input for invalid arguments")) as read_input:
            try:
                main()
            except SystemExit as exc:
                assert exc.code == 2
            else:
                raise AssertionError("invalid arguments accepted: %s" % argv)
        read_input.assert_not_called()
        assert message in stderr.write.call_args.args[0]

    module = sys.modules[__name__]
    package_id = struct.pack("<I", 0x2F) + b"v" * 32
    offer_id = offer_header(12), package_id
    dos_shell = struct.pack("<BBIHHHHI", 3, 0, 0, 18, 0, 256, 0, 0).ljust(256, b"\0")
    dos_shell += offer_header(12).ljust(16, b"\0") + package_id
    dos_shell += " ".join((PCI_PROBE, APM_CALL, INPUT_OFF, "RDCUWIN: 1605h entry", "RDCUWIN: 1606h entry",
                           "RDCUINIT: 4K buffer")).encode("ascii")
    core = b"\0" * 44 + package_id[:4] + PCI_WRITE.encode("ascii")
    vxd_image = package_id[4:]
    launch = call.type(None, "C:\\WINDOWS\\WIN /3\n")
    launch_keys = [call.press(None, "alt", "f4"), call.press(None, "ret")]
    command_start = R.Guest.start
    boot_guest = R.Guest.boot

    def run_main(args, witness=b"PROGMAN ENHANCED 3.0\r\n", booted=True, back=True,
                 log="", attached=True, comparison_blocks=(), returned_1605=True,
                 system_ini=b"[386Enh]\r\n", expected_error=None, functions=(),
                 stick_read=(STICK_TEXT + "\r\n").encode("ascii")):
        guest = Mock(dir="run", disk="overlay.qcow2", e9="e9.log", serial_reading=False,
                     floppy=None, r={}, ck={}, ob={})
        guest.log.return_value = log
        guest.shot.return_value = []
        guest.wait_screen.return_value = ([H.MARK], booted)
        guest.wait_log.side_effect = lambda pattern, *_: (
            returned_1605 if pattern == "RDCUWIN: 1605h return" else attached)
        guest.prompt_back.return_value = back
        guest.hmp.return_value = "Port 2, Speed 12 Mb/s, Product QEMU USB Keyboard, ID: kbd" if attached else ""
        guest.proc.poll.return_value = None
        guest.q.cmd.side_effect = lambda name, **_: (
            [{"qom-path": "cpu0"}] if name == "query-cpus-fast" else False if name == "qom-get" else DEFAULT)
        guest.start.side_effect = command_start.__get__(guest)
        guest.boot.side_effect = boot_guest.__get__(guest)
        if comparison_blocks:
            guest.log.return_value = log[:log.index("RDCUWIN: 1605h entry")]

            def type_command(device, command):
                if call.type(device, command) == launch:
                    guest.log.return_value = log

            guest.type.side_effect = type_command
        inputs = {"RDCUDOS.SYS": dos_shell, "RDCUCORE.BIN": core, "RDCUW30.386": vxd_image,
                  "RDCUENH.386": vxd_image, "probe": b"probe"}
        if "--no-driver" in args:
            inputs = {"probe": b"probe"}
        files = {"/WINDOWS/WIN.INI": b"[windows]\r\n", SYSTEM_INI: system_ini}
        clock = [0]

        def fake_guest(args):
            guest.a = args
            return guest

        def sleep(seconds):
            clock[0] += seconds

        source_files = {**files, "/WINDOWS/WIN.COM": b"retail fixture",
                        "/WINDOWS/SYSTEM/FILE.DRV": b"nested fixture"}
        source = Mock()
        source.walk.files.return_value = list(source_files)
        source.readbytes.side_effect = source_files.__getitem__

        def read_file(disk, name):
            return witness if name == WITNESS else stick_read if name == "/RDCU/WSTICK.TXT" else files[name]

        def put_files(disk, staged, *, overlay_dirs=()):
            if "--windows-base" in args:
                assert overlay_dirs == ["/WINDOWS", "/WINDOWS/SYSTEM"]
            files.update(staged)

        def invoke_main(stderr):
            try:
                status = main()
            except SystemExit as exc:
                assert expected_error is not None and exc.code == 2
                assert expected_error in stderr.write.call_args.args[0]
                status = exc.code
            else:
                assert expected_error is None
            return status

        with patch.object(sys, "argv", ["enhancedrun.py"] + args), patch.object(sys, "stderr") as stderr, \
             patch.object(R, "Guest", side_effect=fake_guest), \
             patch.object(Path, "read_bytes", autospec=True, side_effect=lambda path: b"" if path.suffix == ".py" else inputs[path.name]), \
             patch.multiple(H, make_disk=Mock(), part_offset=Mock(return_value=512),
                            put_files=Mock(side_effect=put_files)), \
             patch.object(H, "PyFatFS", return_value=source) as open_source, \
             patch.object(H, "get_file", side_effect=read_file), patch.object(H, "make_vol") as make_vol, \
             patch.object(R, "plug_stick", return_value=[]) as plug_stick, \
             patch.object(R, "open", mock_open(), create=True), \
             patch.object(R.subprocess, "Popen", return_value=guest.proc), \
             patch.object(H, "Qmp", return_value=guest.q), patch.object(time, "sleep", side_effect=sleep) as delay, \
             patch.object(time, "monotonic", side_effect=lambda: clock[0]), patch("builtins.print"), \
             patch.object(module, "read_comparison", wraps=read_comparison) as comparison, \
             patch.object(module, "capture", side_effect=comparison_blocks) as capture_block, \
             patch.object(module, "wait_windows") as wait_windows_start, \
             patch.multiple(module, diagnostics=Mock(return_value={}),
                            pci_functions=Mock(return_value=list(functions))), \
             patch.object(module, "ps2_keys", side_effect=[PS2_WIN_KEYS * n for n in range(20)]), \
             patch.object(R, "typed_blind", return_value=True) as typed_blind:
            guest.attach_mock(delay, "sleep")
            guest.attach_mock(plug_stick, "plug_stick")
            guest.attach_mock(make_vol, "make_vol")
            guest.attach_mock(capture_block, "capture_block")
            guest.attach_mock(wait_windows_start, "wait_windows_start")
            guest.attach_mock(typed_blind, "typed_blind")
            status = invoke_main(stderr)
            if "--windows-base" in args and expected_error is None:
                open_source.assert_called_once_with("win-source", offset=512, read_only=True)
                source.close.assert_called_once_with()
        return status, guest, files, comparison

    def check_command(guest, controller, ram, smm_off, boot_port, cpu="pentium"):
        cmd = guest.r["qemu_cmd"]
        assert cmd[cmd.index("-cpu") + 1] == cpu
        assert cmd[cmd.index("-m") + 1] == str(ram)
        assert cmd[cmd.index("-machine") + 1] == ("pc,usb=off,smm=off" if smm_off else "pc,usb=off")
        usb_devices = [cmd[i + 1] for i, arg in enumerate(cmd) if arg == "-device"
                       and (",id=hc0" in cmd[i + 1] or cmd[i + 1].startswith("usb-kbd,"))]
        expected = [controller]
        if boot_port is not None:
            expected.append(f"usb-kbd,id=kbd,bus=hc0.0,port={boot_port},display=vga1")
        assert usb_devices == expected

    def check_config(files, switches):
        driver = [line for line in files["/CONFIG.SYS"].splitlines() if b"RDCUDOS.SYS" in line]
        assert driver == ([b"DEVICE=C:\\RDCU\\RDCUDOS.SYS " + switches] if switches else [])

    def check_attach(guest, port):
        additions = [event for event in guest.q.cmd.call_args_list if event.args[0] == "device_add"]
        assert additions == ([call("device_add", driver="usb-kbd", id="kbd", bus="hc0.0",
                                   port=port, display="vga1")] if port else [])
        if port:
            calls = guest.mock_calls
            add = calls.index(call.q.cmd(*additions[0].args, **additions[0].kwargs))
            assert calls.index(call.boot(timeout=90)) < add
            return add

    for leg, ram, selector in (("W3", 16, b"/D /WINVXD:30"), ("W1", 32, b"/D /WINVXD:31")):
        for flags, controller, memory, smm_off, boot_port, hot_port, stick_port in (
            ([], "piix3-usb-uhci,id=hc0", ram, False, "1", None, "2"),
            (["--hc", "xhci"], "qemu-xhci,id=hc0,p2=6,p3=4", ram, False, None, "2", "3"),
            (["--hc", "nec"], "nec-usb-xhci,id=hc0,p2=6,p3=4", ram, False, None, "2", "3"),
            (["--hc", "ohci"], "pci-ohci,id=hc0", ram, False, "1", None, "2"),
            (["--hc", "ehci"], "usb-ehci,id=hc0", ram, False, "1", None, "2"),
            (["--ram", "64", "--smm", "off"], "piix3-usb-uhci,id=hc0", 64, True, "1", None, "2"),
            (["--hc", "xhci", "--bios-kbd", "--smm", "on"],
             "qemu-xhci,id=hc0,p2=6,p3=4", ram, False, "2", None, "3"),
            (["--hc", "nec", "--bios-kbd"], "nec-usb-xhci,id=hc0,p2=6,p3=4", ram, True, "2", None, "3"),
            (["--hc", "xhci", "--bios-kbd", "--smm", "auto"],
             "qemu-xhci,id=hc0,p2=6,p3=4", ram, True, "2", None, "3"),
        ):
            _, guest, files, _ = run_main(required[:-1] + [leg] + flags)
            check_command(guest, controller, memory, smm_off, boot_port)
            check_config(files, selector)
            add = check_attach(guest, hot_port)
            stick = call.plug_stick(guest, "st1", "sd1", stick_port)
            assert stick in guest.mock_calls
            if hot_port:
                wait = call.wait_log(H.HIDDEV + "keyboard", 1, 40)
                assert add < guest.mock_calls.index(wait) < guest.mock_calls.index(stick)

    _, guest, _, _ = run_main(required + ["--cpu", "486"])
    check_command(guest, "piix3-usb-uhci,id=hc0", 16, False, "1", cpu="486")
    assert guest.ck["no time stamp counter in QEMU's processor"]
    fits, short = MEMORY_SAMPLES
    assert memory_figures(fits)[0]["free XMS KB"] == 3660 and memory_verdict(fits) is True
    assert memory_verdict(short) is False and memory_verdict("dos: apm: the stop asked\n") is None
    assert memory_verdict(short + fits) is True and len(memory_figures(short + fits)) == 2
    assert started(Mock(smartdrv=True), "PATH C:\\DOS\r\nECHO " + H.MARK + "\r\n").splitlines()[1:] == [
        r"C:\DOS\SMARTDRV.EXE", "ECHO " + H.MARK]
    clock_line = "USB clock 00000001 counter %s passes 00000010\n"
    figures = ("USB clock 00000000 counter 002DDFFD passes 000004E9 in ms 000002BC longest gap 0000000A\n"
               "USB times: timer counts 00005D37 pass us 00002328 interrupts off us 00000FA0\nUSB stopped\n")
    read = driver_times(figures)
    assert read["largest timer count seen ms"] == 20.0 and read["longest pump pass us"] == 9000
    assert read["longest section with interrupts off us"] == 4000 and read["longest gap between passes ms"] == 10
    assert read["clock"] == "VTD_Get_Real_Time" and read["pump passes"] == 1257
    assert driver_times(figures.split("USB times")[0]) is None and driver_times("USB stopped\n") is None
    for stated, log, verdict in ((False, "", [True]), (True, "", [False]), (None, "", [False]),
                                 (False, clock_line % "00000000", [True, True]),
                                 (False, clock_line % "0000A2C3", [True, False])):
        assert list(counter_verdict(stated, log)[0].values()) == verdict

    status, guest, _, _ = run_main(required + ["--hc", "xhci"], booted=False, log=H.BANNER4)
    assert status == 1
    assert guest.ck["prompt after boot"] is False
    check_command(guest, "qemu-xhci,id=hc0,p2=6,p3=4", 16, False, None)
    check_attach(guest, None)
    guest.plug_stick.assert_not_called()
    guest.type.assert_not_called()

    for attached in (True, False):
        _, guest, files, _ = run_main(required + ["--hotplug-kbd"], log="device 1: keyboard\n", attached=attached)
        check_command(guest, "piix3-usb-uhci,id=hc0", 16, False, None)
        check_config(files, b"/D /WINVXD:30")
        add = check_attach(guest, "1")
        expected = [call.wait_log(H.HIDDEV + "keyboard", 2, 40), call.sleep(2)]
        if attached:
            expected.append(call.plug_stick(guest, "st1", "sd1", "2"))
        assert guest.mock_calls[add + 1:add + 1 + len(expected)] == expected
        assert guest.ck["USB keyboard attached after boot"] is attached
        if not attached:
            guest.plug_stick.assert_not_called()

    for flags, controller, smm_off, port, witness, booted, back, expected_status in (
        ([], "piix3-usb-uhci,id=hc0", False, "1", b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        ([], "piix3-usb-uhci,id=hc0", False, "1", b"PROGMAN ENHANCED 3.10\r\n", True, True, 1),
        ([], "piix3-usb-uhci,id=hc0", False, "1", b"PROGMAN ENHANCED 3.0\r\n", True, False, 1),
        ([], "piix3-usb-uhci,id=hc0", False, "1", b"PROGMAN ENHANCED 3.0\r\n", False, False, 1),
        # On the xHCI the control attaches the keyboard where the driver's leg does.
        (["--hc", "xhci"], "qemu-xhci,id=hc0,p2=6,p3=4", False, None, b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hc", "nec"], "nec-usb-xhci,id=hc0,p2=6,p3=4", False, None, b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hc", "xhci", "--smm", "off"], "qemu-xhci,id=hc0,p2=6,p3=4", True, None,
         b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hc", "xhci", "--bios-kbd"], "qemu-xhci,id=hc0,p2=6,p3=4", True, "2", b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hc", "xhci", "--no-usb-kbd"], "qemu-xhci,id=hc0,p2=6,p3=4", False, None,
         b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hc", "nec", "--no-usb-kbd"], "nec-usb-xhci,id=hc0,p2=6,p3=4", False, None,
         b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hc", "xhci", "--hotplug-kbd"], "qemu-xhci,id=hc0,p2=6,p3=4", False, None,
         b"PROGMAN ENHANCED 3.0\r\n", True, True, 0),
        (["--hotplug-kbd"], "piix3-usb-uhci,id=hc0", False, None, b"", True, True, 1),
        (["--hotplug-kbd"], "piix3-usb-uhci,id=hc0", False, None, b"", False, False, 1),
    ):
        status, guest, files, _ = run_main(required + ["--no-driver"] + flags, witness, booted, back)
        assert status == expected_status
        check_command(guest, controller, 16, smm_off, port)
        check_config(files, None)
        assert set(files) == {"/CONFIG.SYS", "/AUTOEXEC.BAT", "/WINDOWS/WIN.INI",
                              SYSTEM_INI, "/RDCU/G7PROG.EXE", WITNESS}
        hot = "--hotplug-kbd" in flags or "--hc" in flags and not {"--bios-kbd", "--no-usb-kbd"} & set(flags)
        assert guest.ob["machine"]["usb_keyboard"] == (
            "after boot" if hot else "none" if "--no-usb-kbd" in flags else "at boot")
        if booted and hot:
            hot_port = "2" if "--hc" in flags else "1"
            add = check_attach(guest, hot_port)
            assert guest.mock_calls[add + 1:add + 4] == [
                call.hmp("info usb"), call.sleep(2), call.shot("plain DOS before Windows")]
            assert guest.ck["USB keyboard attached after boot"]
            guest.wait_log.assert_not_called()
        else:
            check_attach(guest, None)
        guest.make_vol.assert_not_called()
        guest.plug_stick.assert_not_called()
        assert "the driver's banner" not in guest.ck
        assert guest.ck["prompt after boot"] is booted
        if booted:
            assert guest.ck["Windows returned to the DOS prompt"] is back
            assert guest.type.call_args_list == [call(None, "CLS\n"), launch]
            assert guest.press.call_args_list == launch_keys
            at_launch = guest.mock_calls.index(launch)
            screenshot = call.q.cmd("screendump", filename=str(Path("run", "after-launch.png")), format="png")
            assert guest.mock_calls[at_launch + 1:at_launch + 7] == [
                call.sleep(25), screenshot, call.shot("after launch"), launch_keys[0], call.sleep(3), launch_keys[1]]
        else:
            guest.type.assert_not_called()
            guest.press.assert_not_called()
            guest.shot.assert_not_called()
            guest.q.cmd.assert_not_called()

    status, guest, _, _ = run_main(required + ["--no-driver", "--hc", "xhci"], attached=False)
    assert status == 1 and guest.ck["USB keyboard attached after boot"] is False
    guest.type.assert_not_called()

    control = ["--base", "base", "--probe", "probe", "--run", "run",
               "--qemu", "qemu", "--port", "1234", "--leg", "W1", "--no-driver"]
    clean_ini = (b"[386Enh]\r\n; device=C:\\RDCU\\RDCUW30.386\r\n"
                 b"device=C:\\OTHER\\OTHER.386\r\n")
    for witness, expected_status in ((b"PROGMAN ENHANCED 3.10\r\n", 0),
                                     (b"", 1), (b"PROGMAN ENHANCED 3.0\r\n", 1)):
        status, guest, files, _ = run_main(control, witness, system_ini=clean_ini)
        assert status == expected_status
        check_command(guest, "piix3-usb-uhci,id=hc0", 32, False, "1")
        assert files[SYSTEM_INI] == clean_ini
        assert "the driver's banner" not in guest.ck
        assert guest.type.call_args_list == [call(None, "CLS\n"), launch]

    status, _, _, _ = run_main(control + ["--windows", "wfw311"], b"PROGMAN ENHANCED 3.11\r\n")
    assert status == 0
    run_main(control + ["--windows", "w30"], expected_error="--windows version does not match")
    fd_control = control + ["--dos", "fd14", "--windows-base", "win-source"]
    status, guest, files, _ = run_main(fd_control, b"")
    assert status == 1 and guest.ck["Windows returned to the DOS prompt"]
    assert not guest.ck["Program Manager reached in the selected enhanced mode"]
    assert files["/FDCONFIG.SYS"] == H.config_sys("fd14", "raw", driver=False).encode("ascii")
    assert files["/WINDOWS/WIN.COM"] == b"retail fixture" and files[WITNESS] == b""
    assert "/RDCU/RDCUDOS.SYS" not in files and "/RDCU/RDCUENH.386" not in files

    status, guest, _, _ = run_main(required[:-1] + ["W3N", "--no-driver"])
    assert status == 0
    assert guest.type.call_args_list == [call(None, "CLS\n"), launch]

    for entry in (b"device=C:\\RDCU\\RDCUW30.386",
                  b'  DeViCe = "D:/Windows Dos/System/rdcuenh.386" ; inherited',
                  b"DEVICE=rdcu95.VXD"):
        _, guest, _, _ = run_main(control, system_ini=clean_ini + entry,
                                  expected_error="SYSTEM.INI has an active RDCU VxD entry")
        guest.start.assert_not_called()

    # Bypass CLI validation to exercise the leg guard independently.
    args = ap.parse_args(reading)
    args.hc = "xhci"
    guest = Mock(a=args, dir="run")
    with patch.object(H, "make_vol"), patch.object(module, "read_comparison") as comparison:
        read_guest(guest, offer_id, 256)
    assert guest.start.call_args.args[0] == [
        "secondary-vga,id=vga1", "qemu-xhci,id=hc0,p2=6,p3=4", "usb-kbd,id=kbd,bus=hc0.0,port=2,display=vga1"]
    comparison.assert_called_once_with(guest, offer_id, 256, "vga1", "3")
    guest.q.cmd.assert_not_called()

    for leg in ("W1", "W3", "W3N", "E3"):
        args = ap.parse_args(required[:-1] + [leg])
        guest = Mock(a=args, dir="run", r={})
        guest.boot.return_value = False
        with patch.object(H, "make_vol"):
            read_guest(guest, None, None)
        extra = guest.start.call_args.kwargs["extra"]
        expected = ["-drive", "if=none,id=sd1,format=raw,file=" + str(Path("run", "stick1.img"))]
        if leg == "E3":
            expected += ["-dfilter", EXEC_RANGE, "-accel", "tcg", "-d", "int,cpu_reset,guest_errors,exec,nochain",
                         "-D", str(Path("run", "qemu-int.log"))]
        assert extra == expected

    assert re.search(RESTART, "dos: apm: the controllers started afresh: 1 in 270 ms")
    assert re.search(RESTART, "dos: apm: the controllers started afresh: 12 in 0 ms")
    assert not re.search(RESTART, "dos: apm: the controllers started afresh: 0 in 270 ms")

    ini = (b"[boot]\r\ndevice=other.drv\r\n[386Enh]\r\n"
           b"device=*vkd\r\ndevice=*vmd\r\n[standard]\r\n")
    for leg in LEGS:
        _, name, selector = LEGS[leg]
        guest_files = {"/WINDOWS/WIN.INI": b"[windows]\r\n", SYSTEM_INI: ini,
                       WITNESS: b"PROGMAN ENHANCED 3.10\r\n"}
        guest = SimpleNamespace(a=SimpleNamespace(base="base", qemu="qemu", leg=leg,
                                                  switches=selector, driver="dos", probe="probe", no_driver=False),
                                disk="overlay", dir="run", r={}, ck={})
        with patch.object(H, "make_disk") as make_disk, \
             patch.object(Path, "read_bytes", return_value=b"binary"), \
             patch.object(H, "get_file", side_effect=lambda disk, path: guest_files.get(path)) as get_file, \
             patch.object(H, "put_files", side_effect=lambda disk, files: guest_files.update(files)) as put_files:
            prepare_guest(guest, b"shell", b"core", b"vxd" if name else None, name)
        make_disk.assert_called_once_with("base", "overlay", "qemu")
        assert put_files.call_args.args[0] == "overlay"
        assert all(call.args[0] == "overlay" for call in get_file.call_args_list)
        assert guest_files["/RDCU/RDCUCORE.BIN"] == b"core"
        assert guest_files[WITNESS] == b"", "a stale Program Manager witness survived staging"
        assert all(guest.ck.values())
        assert (" /NOVXD" in selector) == (leg in NO_OFFER)
        if leg == "W2D":
            assert guest_files[SYSTEM_INI] == ini.replace(
                b"[386Enh]\r\n", b"[386Enh]\r\ndevice=C:\\RDCU\\RDCUENH.386\r\n")
        else:
            assert guest_files[SYSTEM_INI] == ini
        if leg == "W3N":
            assert not any(path.endswith(".386") for path in guest_files)
        else:
            assert guest_files["/RDCU/" + name] == guest_files["/WINDOWS/SYSTEM/" + name] == b"vxd"

    assert LEGS["W3N"] == (30, None, "/WINVXD:30 /NOVXD")
    assert LEGS["W1T"] == LEGS["W1"] == LEGS["F1"]
    assert LEGS["W3T"] == LEGS["W3"] == LEGS["F3"]
    assert TRACE_MARKERS.findall("dos: ready\r\nRDCUVXD: S\r\nRDCUVXD: b\nRDCUVXD: Z\n") == [
        "RDCUVXD: S", "RDCUVXD: b"]
    assert TRACE_MARKERS.findall("RDCUVXD: p\r\nRDCUVXD: E\nRDCUVXD: e\nRDCUVXD: c\n"
                                 "RDCUVXD: k\nRDCUVXD: r\n") == [
        "RDCUVXD: p", "RDCUVXD: E", "RDCUVXD: e", "RDCUVXD: c", "RDCUVXD: k", "RDCUVXD: r"]
    for leg, dos, vxd in (("W1", "dos", "win"), ("W1T", "dos", "win/trace"),
                          ("E1", "dos/trace", "win/trace"), ("E1K", "dos", "win/skipc"),
                          ("E3", "dos/trace", "win/trace"), ("E3K", "dos/trace", "win/skipc")):
        assert input_dirs(leg, Path("dos"), Path("win")) == (Path(dos), Path(vxd))
    assert input_dirs("E3K", Path("dos"), Path("win"), Path("d"), skipc_vxd=Path("v")) == (Path("d"), Path("v"))
    with patch.object(Path, "is_dir", return_value=True):
        assert input_dirs("W1", Path("dos"), Path("win")) == (Path("dos"), Path("win/default"))
        for leg in FIXED_LEGS:
            assert input_dirs(leg, Path("dos"), Path("win")) == (Path("dos"), Path("win/fixed"))
    lines, observations = win_trace("RDCUWIN: 1605h entry CX=0000 ES:BX=1234:5678\r\n"
                                    "RDCUVXD: p\nRDCUWIN: 1605h return SIS returned CX=0000 ES:BX=1234:ABCD\n")
    assert lines == ["RDCUWIN: 1605h entry CX=0000 ES:BX=1234:5678",
                     "RDCUWIN: 1605h return SIS returned CX=0000 ES:BX=1234:ABCD"]
    assert observations == {"DOS trace includes 1605h entry": True, "DOS trace includes 1605h return": True,
                            "DOS trace includes 1606h entry": False, "DOS trace includes a returned SIS": True,
                            "DOS trace includes a live offer at 1606h entry": False}
    assert win_trace("RDCUWIN: 1606h entry generation=00000001 phase=00 target=01\n")[1][
        "DOS trace includes a live offer at 1606h entry"]

    for reading in ("win", "both", "neither", "novxd"):
        guest = SimpleNamespace(a=SimpleNamespace(leg=None, reading=reading), r={}, ob={})
        with patch(__name__ + ".win_trace", wraps=win_trace) as trace:
            record_win_trace(guest, "RDCUWIN: 1605h entry CX=0000\n")
        if reading == "both":
            trace.assert_not_called()
            assert not guest.r and not guest.ob
        else:
            trace.assert_called_once()
            assert guest.r["win_trace"] and guest.ob["DOS trace includes 1605h entry"]

    for boot, log, expected in (([CONFLICT], CONFLICT, True),
                                ([], CONFLICT, False),
                                ([CONFLICT], "", False)):
        guest = SimpleNamespace(a=SimpleNamespace(reading="both"), ck={},
                                wait_screen=Mock(return_value=(boot + [H.MARK], True)),
                                log=Mock(return_value=log))
        with patch.object(R, "plug_stick", return_value=["D"]):
            read_comparison(guest, None, None, None, None)
        assert guest.ck["switch conflict shown at INIT"] == expected, (boot, log)

    for phase in ("before Windows", "after Windows"):
        for seen, logged in ((True, 0), (False, 0), (False, 1)):
            prior = H.FIRST_KEY_NOTICE + "\n"
            guest = SimpleNamespace(ck={}, ob={}, press=Mock(), cmd=Mock(), type=Mock(),
                                    log=Mock(side_effect=[prior, prior + prior * logged]))
            with patch.object(R, "typed_blind", return_value=seen), patch.object(time, "sleep"), \
                 patch.object(sys.modules[__name__], "ps2_keys", Mock(side_effect=([], PS2_WIN_KEYS))):
                observe_usb_keyboard(guest, "vga1", phase)
            assert guest.ob["USB keyboard " + phase] == dict(seen=seen, logged=logged)
            assert guest.ck["no driver-logged USB keyboard events " + phase] == (logged == 0)
            guest.cmd.assert_called_once_with(None, "ECHO PS2.WIN", ["PS2.WIN"], "PS/2 keyboard " + phase,
                                              cls=False)

    rm_fault = b"     0: v=06 e=0000 i=0 cpl=0 IP=f000:00008913 pc=000f8913 SP=0000:0000\n"
    vm_fault = b"     1: v=0d e=0000 i=0 cpl=3 IP=0a63:000005f1 pc=0000ac21 SP=0000:0000\n"
    pm_fault = b"     2: v=0e e=0002 i=0 cpl=0 IP=0028:8002036e pc=8002036e SP=0030:00000000\n"
    pm_double = b"     3: v=08 e=0000 i=0 cpl=0 IP=0028:8002036e pc=8002036e SP=0030:00000000\n"
    software = b"     4: v=10 e=0000 i=1 cpl=0 IP=f000:00008913 pc=000f8913 SP=0000:0000\n"
    hardware = b"     5: v=08 e=0000 i=0 cpl=0 IP=f000:00008913 pc=000f8913 SP=0000:0000\n"
    reset = (b"CPU Reset (CPU 0)\nEAX=00000000 EBX=00000000\nESI=00000000 EDI=00000000\n"
             b"R9 =0000000000000000 R10=0000000000000000\n"
             b"EIP=0000fff0 EFL=00000002\nCR0=00000010 CR2=00000000 CR3=00000000\n")
    canned = (b"CPU Reset (CPU 0)\nEIP=00000000\n" + rm_fault + b"CR0=00000010 CR2=00000000\n" +
              vm_fault + b"EIP=000005f1 EFL=00020202\nCR0=80000013 CR2=12345678\n" +
              b"Servicing hardware INT=0x08\n" + pm_fault + b"EIP=8002036e EFL=00000002\nCR0=80000013 CR2=85c910f8 CR3=00013000\n" +
              b"check_exception old: 0xe new 0xd\n" + pm_double +
              b"CR0=80000013 CR2=85c910f8\nTriple fault\n" + reset +
              software + b"Servicing hardware INT=0x08\n" + hardware)
    raw, headers, log_path = BytesIO(canned), BytesIO(), Mock()
    log_path.is_file.return_value = True
    log_path.open.return_value = nullcontext(raw)
    log_path.with_name.return_value.open.return_value = nullcontext(headers)
    parsed = int_log(log_path, limit=48)
    assert parsed == dict(first_protected_mode_exception=dict(vector=14, error_code=2, cs=0x28,
                                                              eip=0x8002036e, cs_eip="0028:8002036e",
                                                              cr0=0x80000013, cr2=0x85c910f8),
                          last_cpu_reset=reset.decode("ascii"),
                          exception_counts={"0x06": 1, "0x08": 1, "0x0d": 1, "0x0e": 1})
    assert headers.getvalue() == rm_fault + vm_fault + pm_fault + pm_double
    assert FIRST_UD.match(b"0.000000 check_exception old: 0xffffffff new 0x6\n")
    assert not FIRST_UD.match(b"check_exception old: 0xe new 0xd\n")
    log_path.write_bytes.assert_called_once_with(canned[-48:])

    hmp_regs = ("EIP=8002036e EFL=00000202\r\nCS =0028 00000000 ffffffff 00cf9b00\r\n"
                "SS =0030 00000000 ffffffff 00cf9300\r\nDS =0000 00000000 ffffffff 00cf9300\r\n"
                "GDT=     0000a000 000003ff\r\nIDT=     0000b000 000007ff\r\n"
                "CR0=80000013 CR2=85c910f8 CR3=00013000 CR4=00000000\r\n")
    memory = final_memory(SimpleNamespace(hmp=lambda command: command),
                          "ESP=0000690b\r\nSS =029b 000029b0 0000ffff 00009300\r\n")
    assert "xp/80xh 0x927b" in memory and "xp/128xw 0" in memory
    regs = register_sample(hmp_regs)
    assert regs == dict(eip=0x8002036e, eflags=0x202, cs=0x28, ss=0x30, ds=0,
                        gdtr=dict(base=0xa000, limit=0x3ff), idtr=dict(base=0xb000, limit=0x7ff),
                        cr0=0x80000013, cr2=0x85c910f8, cr3=0x13000,
                        protected_mode=True, cs_eip="0028:8002036e")
    assert not register_sample(hmp_regs.replace("00000202", "00020202"))["protected_mode"]
    monitor = Mock(side_effect=lambda command: hmp_regs if command == "info registers" else command)
    g = SimpleNamespace(dir="run", r={}, hmp=monitor)
    with patch.object(time, "sleep") as pause, patch.object(time, "monotonic", return_value=10),          patch.object(Path, "write_text") as keep:
        sample_pm(g, "VxD marker stalled", "RDCUVXD: p")
    assert pause.call_count == 4
    saved = json.loads(keep.call_args.args[0])
    assert len(saved["samples"]) == 5 and saved["samples"][0]["cs_eip"] == "0028:8002036e"
    assert saved["descriptors"]["cs"]["bytes"] == "x/8xb 0xa028"
    assert saved["descriptors"]["ss"]["bytes"] == "x/8xb 0xa030"
    assert saved["descriptors"]["ds"]["error"] == "null selector"
    assert g.r == {"pm_registers": "pm-registers.json"}
    regs["cr0"] &= ~(1 << 31)
    assert segment_descriptors(g, regs, hmp_regs)["cs"]["bytes"] == "xp/8xb 0xa028"

    for marker, expected_trigger in (("p", "VxD marker stalled"), ("k", "VxD marker stalled"),
                                     ("c", "startup wait expired"),
                                     ("r", "startup wait expired"), (None, "startup wait expired")):
        clock = [0]
        def markers():
            prefix = "RDCUVXD: c\nRDCUVXD: r\n" if marker == "k" else ""
            return "old\n" + prefix + (f"RDCUVXD: {marker}\n" if marker and clock[0] >= 1 else "")
        g = SimpleNamespace(log=markers)
        def advance(seconds):
            clock[0] += seconds
        with patch.object(time, "sleep", side_effect=advance), patch.object(time, "monotonic", side_effect=lambda: clock[0]),              patch.object(sys.modules[__name__], "sample_pm") as sample:
            wait_windows(g, len("old\n"))
        sample.assert_called_once_with(g, expected_trigger, "RDCUVXD: " + marker if marker else None)

    shell = bytearray(0x800)
    sis, block = 0x78C, 0x800
    struct.pack_into("<BBIHHHHI", shell, sis, 3, 0, 0, sis + 18, 0, block, 0, 0)
    shell += offer_header(8)
    assert startup_delta(shell) == 116

    integrated = bytearray(0x800) + offer_header(8)
    sis, decoy = 0x500, 0x600
    struct.pack_into("<BBIHHHHI", integrated, sis, 3, 0, 0, sis + 18, 0, block, 0, 0)
    struct.pack_into("<BBIHHHHI", integrated, decoy, 3, 0, 0, decoy + 18, 0, block - 1, 0, 0)
    assert startup_delta(integrated) == 0x300
    missing = bytearray(integrated)
    missing[sis] = 0
    ambiguous = bytearray(integrated)
    struct.pack_into("<H", ambiguous, decoy + 10, block)
    for invalid in (missing, ambiguous):
        try:
            startup_delta(invalid)
        except ValueError:
            pass
        else:
            raise AssertionError("accepted a missing or ambiguous SIS")

    g = SimpleNamespace(dir="run", hmp=Mock(side_effect=lambda command: command),
                        q=Mock(), log=lambda: "RDCUVXD: S\r\n")
    with patch.object(Path, "write_text") as write:
        summary = diagnostics(g, "before-exit", [0x62D0], 114)
    assert summary["timeout_registers"] == {"info registers": "info registers", "info cpus": "info cpus"}
    assert summary["timeout_block"] == {"SIS at 0x625e": "xp/64xb 0x625e", "RDHO at 0x62d0": "xp/64xb 0x62d0"}
    assert {call.args[0] for call in write.call_args_list} == {
        "RDCUVXD: S\n", json.dumps(summary["timeout_registers"], indent=1) + "\n",
        json.dumps(summary["timeout_block"], indent=1) + "\n"}
    assert summary["timeout_e9_tail"] == "before-exit-e9-tail.txt"
    assert summary["timeout_screenshot"] == "before-exit.png"
    g.q.cmd.assert_called_once_with("screendump", filename=str(Path("run/before-exit.png")), format="png")

    for handover in (True, False):
        g = Mock(a=SimpleNamespace(leg="W1", hc="xhci", no_driver=False, no_usb_kbd=False,
                                   hotplug_kbd=False, bios_kbd=True),
                 dir="run", r={}, ck={})
        g.wait_log.return_value = handover
        g.proc.poll.return_value = 1
        g.log.return_value = ""
        steps = Mock()
        g.press = steps.press
        steps.diagnostics.return_value = summary
        with patch.object(H, "make_vol"), patch.object(R, "plug_stick", return_value=["E"]), \
             patch.object(sys.modules[__name__], "capture", return_value={0x62D0: {}}), \
             patch.object(sys.modules[__name__], "diagnostics", steps.diagnostics), \
             patch.object(sys.modules[__name__], "wait_windows"), patch.object(time, "sleep"):
            read_guest(g, b"package", 114)
        assert "qemu-xhci,id=hc0,p2=6,p3=4" in g.start.call_args.args[0]
        assert steps.mock_calls[0].args[1] == ("before-exit" if handover else "handover-timeout")
        assert steps.press.call_count == (2 if handover else 0)
        assert g.r == summary
        commands = [entry for entry in g.mock_calls if entry[0] in ("cmd", "type")]
        assert commands[-2:] == [call.type(None, "CLS\n"), call.type(None, "C:\\WINDOWS\\WIN /3\n")]

    # The expected stop of issue 0020: the prompt back, no 1606h. Program Manager's file is main's.
    entered = "RDCUWIN: 1605h entry CX=0000\r\n"
    stands, taken_back = ({0x800: dict(generation=n, state=n)} for n in (1, 0))
    for back, log, offers, failed in (
            (True, entered, stands, set()), (False, entered, stands, {"the DOS prompt came back by itself"}),
            (True, entered, taken_back, {"the offer of 1605h still stands"}),
            # A 1606h that came to the shell and went no further, and a shell that writes no such lines.
            *((True, log, stands, {"no 1606h entry in the driver's log"}) for log in (
                entered + "RDCUWIN: 1606h entry generation=00000001", "",
                entered + "shell: Windows ended: the USB controllers started afresh"))):
        g = Mock(a=SimpleNamespace(leg="W3", hc="xhci", no_driver=False, no_usb_kbd=False, hotplug_kbd=False,
                                   bios_kbd=True), dir="run", r={}, ck={}, ob={})
        g.wait_log.return_value, g.shot.return_value = True, []
        g.log.side_effect = lambda: log if call.type(None, "C:\\WINDOWS\\WIN /3\n") in g.mock_calls else ""
        with patch.object(H, "make_vol"), patch.object(R, "plug_stick", return_value=["E"]), \
             patch.object(module, "capture", return_value=offers), patch.object(module, "wait_prompt", return_value=back), \
             patch.object(module, "wait_windows"), patch.object(time, "sleep"):
            read_guest(g, b"package", 114)
        assert {name for name, passed in g.ck.items() if not passed} == failed
        g.press.assert_not_called()
    for changed in (dict(leg="W1"), dict(hc="uhci"), dict(bios_kbd=False), dict(no_driver=True)):
        assert not expected_stop(SimpleNamespace(**{**dict(leg="W3", hc="xhci", bios_kbd=True, no_driver=False), **changed}))

    # The resident block: 168 bytes, its result at byte 88.
    header = offer_header(12)
    stamp = struct.pack("<I", 0x2F) + bytes(range(32))
    match = header, stamp
    size = struct.unpack_from("<H", header, 4)[0]
    assert size == 168
    result = 88
    at = 0x800
    mem = bytearray(0x1000 + size)
    mem[at:at + 8] = header
    mem[at + 16:at + 52] = stamp
    before = snapshots(mem, match)
    assert set(before) == {at} and not snapshots(mem, (header, b"x" * 36))
    for leg in NO_OFFER:
        assert all(check_transfer(before, before, before, leg).values())
    struct.pack_into("<IBB", mem, at + 8, 7, 1, 2)
    struct.pack_into("<IB", mem, at + result, 7, 2)
    struct.pack_into("<4I", mem, at + 64, 0x400000, 0x700, 0x601000, TRANSFER_DMA)
    during = snapshots(mem, match)
    assert during[at]["dma_phys"] == 0x601000 and during[at]["dma_bytes"] == TRANSFER_DMA
    assert all(check_transfer(before, during, before, "W1").values())
    assert not all(check_transfer(before, during, during, "W1").values())
    for leg in NO_OFFER:
        assert not all(check_transfer(before, during, before, leg).values())
    for leg in ("W1T", "F1"):
        assert all(check_transfer(before, during, before, leg).values())
    assert not all(check_transfer(before, during, before, "W3").values())
    struct.pack_into("<B", mem, at + 13, 1)
    windows30_legs = ("W3", "W3T", "E3", "E3K", "F3")
    struct.pack_into("<B", mem, at + result + 4, 1)
    for leg in windows30_legs:
        assert not all(check_transfer(before, snapshots(mem, match), before, leg).values())
    struct.pack_into("<B", mem, at + result + 4, 2)
    for leg in windows30_legs:
        assert all(check_transfer(before, snapshots(mem, match), before, leg).values())
    struct.pack_into("<I", mem, at + result, 6)
    assert not all(check_transfer(before, snapshots(mem, match), before, "W3").values())
    struct.pack_into("<I", mem, at + result, 7)
    struct.pack_into("<I", mem, at + result + 16, 3)
    assert not all(check_transfer(before, snapshots(mem, match), before, "W3").values())

    struct.pack_into("<I", mem, at + result + 16, 0)
    struct.pack_into("<B", mem, at + result + 4, 2)
    struct.pack_into("<B", mem, at + 13, 2)
    struct.pack_into("<B", mem, at + 58, 1)
    offered = snapshots(mem, match)
    tables = bytearray(16 + 16 * 48)
    struct.pack_into("<4sHHI", tables, 0, b"RDHT", len(tables), OFFER_VERSION, 7)
    struct.pack_into("<HBBHHBBB", tables, 16, 0x0a, 0, 3, 0x8086, 0x7020, 0x0c, 3, 0)
    pci_inventory(offered[at], tables)
    assert offered[at]["tables match the offer"] and offered[at]["pci"][0]["bdf"] == 0x0a
    start = "RDCUWIN: 1605h entry CX=0000\n"
    sis = "RDCUWIN: 1605h return SIS returned CX=0000\n"
    exit_ = "RDCUWIN: 1606h entry generation=00000007\n"
    stop = "dos: apm: the controllers stopped in 25 ms; kept 1\n"
    restart = ("dos: apm: the controllers started afresh: 1 in 270 ms\n"
               "shell: Windows ended: the USB controllers started afresh\n")
    accepted = start + stop + sis + exit_ + restart
    live = {at: dict(offered[at], phase=3, entry=0x029B0010, rows=[2] + [0] * 15)}
    left = {at: dict(offered[at], generation=0, state=0, echoed=0, phase=4, terminal=1, entry=0,
                     rows=[0x103] + [0] * 15)}
    for reading in ("loader-clear", "neither"):
        assert all(check_reading(reading, 31, before, live, left, accepted).values())
        assert not all(check_reading(reading, 31, before, live, left, accepted.replace(stop, "")).values())
        for wrong in (offered, {at: dict(live[at], phase=2)}, {at: dict(live[at], entry=0)}, {at: dict(live[at], entry=0x10)},
                      {at: dict(live[at], rows=[0] * 16)}, {at: dict(live[at], rows=[2, 4] + [0] * 14)}):
            assert not all(check_reading(reading, 31, before, wrong, left, accepted).values())
        for wrong in (before, live, {at: dict(left[at], phase=3)}, {at: dict(left[at], entry=1)}, {at: dict(left[at], terminal=2)},
                      {at: dict(left[at], rows=[3] + [0] * 15)}, {at: dict(left[at], rows=[0, 0x103] + [0] * 14)},
                      {at: dict(left[at], rows=[2] + [0] * 15)}, {at: dict(left[at], rows=[0x103, 4] + [0] * 14)}):
            assert not all(check_reading(reading, 31, before, live, wrong, accepted).values())
    refused = start + "shell: " + LOADER_REFUSAL + "\nRDCUWIN: 1605h return refused CX=0001\n"
    assert all(check_reading("loader-served", 31, before, before, before, refused).values())
    scratch = {at: dict(before[at], echoed=4, entry=0x029B, reason=0x100000, rows=[0x74EFC4] + [0] * 15)}
    assert all(check_reading("loader-served", 31, before, scratch, scratch, refused).values())
    for key in ("generation", "state", "phase"):
        assert not all(check_reading("loader-served", 31, before, before,
                                     {at: dict(before[at], **{key: 1})}, refused).values())
    assert not all(check_reading("novxd", 31, before, before, scratch, accepted).values())
    assert not all(check_reading("loader-served", 31, before, before, before, refused + APM_CALL).values())
    assert not all(check_reading("loader-served", 31, before, before, before,
                                 refused.replace("loader is", "companion image is")).values())
    compatibility = accepted.replace(sis, "RDCUWIN: 1605h return stopped CX=0000\n")
    assert all(check_reading("novxd", 31, before, before, before, compatibility).values())
    assert not all(check_reading("novxd", 31, before, offered, before, compatibility).values())
    served = "dos: blk: disk0 part 0 -> D:\n"
    win_only = f"RDCUINIT: 4K buffer\n{PCI_PROBE}\n{INPUT_OFF}\n{start}{sis}{served}{exit_}{INPUT_OFF}\n"
    assert all(check_reading("win", 31, before, live, left, win_only).values())
    assert not all(check_reading("win", 31, before, live, left, win_only.replace(served, "")).values())
    assert not all(check_reading("win", 31, before, live, left,
                                 win_only.replace(served, "").replace(sis, served + sis)).values())
    live30 = {at: dict(live[at], target=1)}
    assert all(check_reading("win", 30, before, live30, left, win_only).values())
    declined30 = {at: dict(live30[at], phase=1)}
    declined31 = {at: dict(live[at], phase=1)}
    for version, wrong in ((30, declined30), (31, declined31)):
        rejected = check_reading("win", version, before, wrong, left, win_only)
        assert not rejected["1605h offer reached Running with a published entry"]
    functions = [dict(row, disposition=None) for row in offered[at]["pci"]]
    for row in functions:
        del row["disposition"]
    assert inventory_verdict(live, functions, 3) and not inventory_verdict(live, functions, 1)
    second = dict(functions[0], bdf=0x20, device=0x7112)
    assert not inventory_verdict(live, functions + [second], 3)         # a controller the offer leaves out
    assert not inventory_verdict(live, [second], 3) and not inventory_verdict(live, [], 3)
    for key, value in (*dict.fromkeys(("kind", "vendor", "device", "class_code", "interface", "revision"), 1).items(),
                       ("bars", [0, 0, 0, 0, 0xC021, 0])):
        assert not inventory_verdict(live, [dict(functions[0], **{key: value})], 3), key
    # The offer of a --leg run: the images serve USB in Windows.
    for leg, during_leg in (("W1", live), ("W3", live30)):
        assert all(leg_verdict(before, during_leg, left, leg).values())
        assert not any(leg_verdict(before, {at: dict(during_leg[at], phase=2, entry=0, rows=[0] * 16)}, before, leg).values())
        assert not all(leg_verdict(before, during_leg, before, leg).values())
    assert all(leg_verdict(before, before, before, "W2").values())

    for version, windows, name, witness, blocks, wrong_phase in (
        (30, "w30", "RDCUW30.386", b"PROGMAN ENHANCED 3.0\r\n", live30, declined30),
        (31, "w31", "RDCUENH.386", b"PROGMAN ENHANCED 3.10\r\n", live, declined31),
    ):
        argv = required[:-2] + ["--reading", "win", "--windows", windows]
        status, guest, files, comparison = run_main(argv, witness, log=H.BANNER4 + "\n" + win_only,
                                                    comparison_blocks=(before, blocks, left), functions=functions)
        assert status == 0, [name for name, passed in guest.ck.items() if not passed]
        assert guest.a.version == version
        check_command(guest, "piix3-usb-uhci,id=hc0", 16 if version == 30 else 32, False, "1")
        check_config(files, f"/D /WINVXD:{version} /WIN".encode("ascii"))
        assert sorted(path for path in files if path.endswith(".386")) == ["/RDCU/" + name, "/WINDOWS/SYSTEM/" + name]
        assert files["/RDCU/" + name] == files["/WINDOWS/SYSTEM/" + name] == vxd_image
        comparison.assert_called_once_with(guest, offer_id, 256, "vga1", "2")
        guest.plug_stick.assert_called_once_with(guest, "st1", "sd1", "2", wait=10)
        before_keys = call.typed_blind(guest, "vga1", "ECHO USB.WIN", "USB keyboard before Windows")
        after_keys = call.typed_blind(guest, "vga1", "ECHO USB.WIN", "USB keyboard after Windows")
        calls = guest.mock_calls
        assert calls.index(before_keys) < calls.index(launch) < calls.index(launch_keys[-1]) < calls.index(after_keys)
        assert guest.press.call_args_list == [call(None, "ctrl", "c"), call(None, "spc"), *launch_keys, call(None, "ctrl", "c")]
        assert calls.index(call.wait_log("LEG START", 1, 120)) < calls.index(call.press(None, "spc")) < calls.index(
            call.wait_log("LEG DONE", 1, 60)) < calls.index(launch_keys[0])
        # A letter alone, whose reads come to nothing, and a controller the table does not have.
        for changed, failed in ((dict(stick_read=b""), "the stick's file read in Windows: every byte the same"),
                                (dict(functions=functions + [second]),
                                 "the offer's table is the PC's USB controllers, each a candidate")):
            status, other, _, _ = run_main(argv, witness, log=H.BANNER4 + "\n" + win_only,
                                           comparison_blocks=(before, blocks, left), **{"functions": functions, **changed})
            assert status == 1 and [name for name, passed in other.ck.items() if not passed] == [failed]
        for phase in ("before Windows", "after Windows"):
            assert guest.ck["no driver-logged USB keyboard events " + phase]
        assert guest.ck["USB storage has the expected DOS letter count"]
        assert guest.ck["USB stick stayed unmounted in DOS"]
        assert guest.ck["Windows returned to the DOS prompt"]
        check_attach(guest, None)

        status, guest, _, _ = run_main(argv, witness, log=H.BANNER4 + "\n" + win_only + served,
                                       comparison_blocks=(before, blocks, left))
        assert status == 1
        assert guest.ck["USB stick stayed unmounted in DOS"] is False

        status, guest, _, _ = run_main(argv, witness, log=H.BANNER4 + "\n" + win_only,
                                       comparison_blocks=(before, wrong_phase, left))
        assert status == 1
        assert guest.ck["1605h offer reached Running with a published entry"] is False

        status, guest, _, _ = run_main(argv, witness, log=H.BANNER4 + "\n" + win_only,
                                       comparison_blocks=(before, blocks, left), returned_1605=False)
        assert status == 1
        assert guest.ck["1605h returned"] is False
        guest.capture_block.assert_called_once_with(guest, "before Windows", offer_id)
        guest.wait_windows_start.assert_not_called()
        guest.press.assert_called_once_with(None, "ctrl", "c")

    for extra in (APM_CALL, restart, PCI_WRITE):
        assert not all(check_reading("win", 31, before, live, left, win_only + extra).values())
    assert not all(check_reading("win", 31, before, live, left, win_only.replace(INPUT_OFF, "")).values())
    assert all(check_reading("both", 31, {}, {}, {}, "").values())
    assert all(check_reading("both", 31, before, {}, {}, CONFLICT).values())
    for extra in (PCI_PROBE, PCI_WRITE, INPUT_OFF, "HO19 INPUT ON", H.BANNER4, start):
        assert not all(check_reading("both", 31, {}, {}, {}, extra).values())
    for phases in ((offered, {}, {}), ({}, offered, {}), ({}, {}, offered)):
        assert not check_reading("both", 31, *phases, CONFLICT)["no live RDHO offer"]
    assert quiet_usb_window([(9, None), (20, None)], 10, 20)
    assert not quiet_usb_window([(9, None), (10, None), (20, None)], 10, 20)
    assert not quiet_usb_window([(9, None)], 10, 20)
    assert not quiet_usb_window([(20, None)], 10, 20)
    transfer_selfcheck()
    cd_selfcheck()
    irq_selfcheck()
    poison_selfcheck()
    disk_selfcheck()
    pull_selfcheck()
    motion_selfcheck()
    callback_selfcheck()
    inventory_selfcheck()
    box_selfcheck()
    crit_selfcheck()
    enum_selfcheck()
    copied_selfcheck()
    hold_selfcheck()
    witness_selfcheck()
    ending_selfcheck()
    wiring_selfcheck()
    readings_selfcheck()
    P.selfcheck(sys.modules[__name__])
    B.selfcheck(sys.modules[__name__])
    S.selfcheck(sys.modules[__name__])
    print("enhancedrun selfcheck passed")


MEMORY_SAMPLES = tuple(
    "dos: memory for Windows: free XMS %d KB, largest block %d KB; needed 3524 KB: Windows 1024, its USB driver 2372, "
    "margin 128: %s\n" % (free, free, word) for free, word in ((3660, "enough"), (1612, "too little, no hand-over")))


def pull_selfcheck():
    """answer_pull goes back once to a box Windows 3.0 parks at its second F, and helps no other box."""
    def answered(version, parks=(2,), needed=2, returns=True, desktop=False, asks=99, compared=False):
        """parks: the answers that make the box an icon. needed: the answers it ends after. asks:
        the questions it asks before it hangs."""
        guest, state = Mock(), dict(answers=0, away=2 * desktop)
        guest.a, guest.ob, guest.ck = SimpleNamespace(version=version), {}, {}
        guest.log.side_effect = lambda: "LEG WRITE\n" + "LEG COMPARE\n" * compared + "LEG DONE\n" * (state["answers"] >= needed and not state["away"])
        guest.text.side_effect = lambda: [
            "Abort, Retry, Ignore, Fail?" + " \x07" * (state["answers"] >= 2)] if state["answers"] < asks else ["", ""]

        def press(_, *keys):
            if keys == ("alt", "tab"):
                state["away"] -= returns and state["away"] > 0
            else:
                assert not state["away"] and state["answers"] < asks    # F only where a question waits
                state["answers"] += 1
                state["away"] = 2 * (state["answers"] in parks)         # Program Manager comes first

        guest.press.side_effect = press
        with patch.object(time, "sleep"), patch.object(sys.modules[__name__], "screen"), patch.object(
                sys.modules[__name__], "picture_size",
                side_effect=lambda _: (640, 480) if state["away"] else (720, 400)):
            answer_pull(guest, 0)
        keys = guest.ob["keys that answered the pull"]
        assert keys == ["+".join(entry.args[1:]) for entry in guest.press.call_args_list]
        return "LEG DONE" in guest.log(), all(guest.ck.values()), keys

    back = ["f"] * 2 + ["alt+tab"] * 2
    assert answered(30) == (True, True, back)
    assert answered(30, needed=3) == (True, True, back + ["f"])
    assert answered(30, parks=()) == answered(31, parks=()) == (True, True, ["f"] * 2)
    assert answered(30, returns=False) == (False, False, back)          # it does not come back
    assert answered(30, needed=99, asks=3) == (False, True, back + ["f"])       # it comes back and hangs
    assert answered(31, parks=(), needed=99, asks=1) == (False, True, ["f"])
    assert answered(30, parks=(2, 3), needed=4) == (False, False, back + ["f"])
    assert answered(31, parks=(), compared=True) == (True, False, ["f"] * 2)        # FC's questions alone
    assert answered(30, needed=0) == (True, False, [])          # the copy ended with no question
    assert answered(30, parks=(1,)) == (False, False, ["f"])
    assert answered(30, desktop=True) == (False, False, [])     # another program's screen from the start
    assert answered(31) == (False, False, ["f"] * 2)


# What usb_motion's steps changed on the screen in the guest: the arrow is 12 by 20.
MOTION_SEEN = [(320, 240, 452, 340), (440, 320, 572, 420), (380, 400, 572, 480)]


def motion_selfcheck():
    """A pointer that moves the other way, too little, too much, or not each time is no pass."""
    assert pointer_path(MOTION_SEEN)

    def areas(*steps, start=(320, 240)):
        places = [start]
        for x, y in steps:
            places.append((places[-1][0] + x, places[-1][1] + y))
        return [(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]) + 12, max(a[1], b[1]) + 20)
                for a, b in zip(places, places[1:])]

    assert areas((120, 80), (120, 80), (-180, 60)) == MOTION_SEEN
    assert pointer_path(areas((60, 40), (60, 40), (-90, 30)))
    for steps in (((-120, -80), (-120, -80), (180, -60)), ((-120, 80), (-120, 80), (180, 60)),
                  ((120, -80), (120, -80), (-180, -60)), ((120, 80), (120, 80), (180, 60)), ((80, 120), (80, 30), (60, -180)),
                  ((30, 20), (30, 20), (-45, 15)), ((280, 80), (10, 80), (-180, 60)), ((120, 80), (0, 0), (-180, 60))):
        assert not pointer_path(areas(*steps)), steps
    assert not pointer_path([None, *MOTION_SEEN[1:]]) and not pointer_path([(1, 1, 9, 9)] * 3)
    with tempfile.TemporaryDirectory() as folder:
        def picture(name, *arrows):
            data = bytearray(640 * 480 * 3)
            for x, y in arrows:
                for row in range(20):
                    at = 3 * ((y + row) * 640 + x)
                    data[at:at + 36] = b"\xFF" * 36
            Path(folder, name).write_bytes(b"P6\n640 480\n255\n" + data)
            return Path(folder, name)

        one, two = ((round(place[0] * 639 / 32767), round(place[1] * 479 / 32767)) for place in DESK_TABLET)
        first, second, still = picture("a", one), picture("b", two), picture("c", one, (300, 300))
        assert cursor_box(first, second) == (one[0], one[1], two[0] + 12, two[1] + 20)
        assert all(changed_at(first, second, place) for place in DESK_TABLET)
        assert not any(changed_at(first, still, place) for place in DESK_TABLET)        # something else moved
        assert not any(changed_at(first, first, place) for place in DESK_TABLET)


def readings_selfcheck():
    """Each reading of its own, run to its end on a guest that answers as asked: the steps, the
    order of its keys and the checks it leaves."""
    module = sys.modules[__name__]
    offer = {0x800: dict(generation=7, echoed=7, phase=3, state=1, target=2, reason=0, entry=0x12340000, rows=[2])}
    offer[0x800]["tables match the offer"] = True

    def run(reading, call, log="", windows=(), offers=offer, **changed):
        guest = Mock(dir="run", ck={}, ob={}, r={}, **changed)
        guest.a = SimpleNamespace(reading=reading, hub=False, ram=16, version=31, windows="w31")
        written = []
        guest.log.side_effect = lambda: written.append(     # it grows as it is read
            log(len(written)) if callable(log) else log) or "".join(written)
        guest.text.return_value = ["PROGMAN ENHANCED 3.10", "C:\\>"]
        guest.hmp.return_value = ""
        guest.mread.return_value = {"b": 0}
        guest.wait_screen.return_value = ([], True)
        with patch.object(time, "sleep"), patch.object(R, "plug_stick", return_value=["D"]), \
             patch.object(R, "letters_since", return_value=[]), \
             patch.object(Path, "read_bytes", return_value=bytes(1024) + disk_data(1)[:512]), \
             patch.multiple(module, wait_windows=Mock(), wait_prompt=Mock(return_value=True), screen=Mock(),
                            capture=Mock(return_value=offers), ps2_events=Mock(side_effect=range(99)),
                            put_bytes=Mock(side_effect=(0, 0, 1, 1, 1, 2)), buffer_pages=Mock(return_value=([(0, 0)], 1)),
                            watch_buffer=Mock(return_value=(1, [True])), letter_flags=Mock(return_value=[0x4000] * 9),
                            changed_at=Mock(side_effect=(True, False) * 2),
                            usb_motion=Mock(side_effect=lambda g, label, cycle, shots:
                                            shots.append("moved") or MOTION_SEEN),
                            cursor_box=Mock(return_value=(468, 292, 500, 330)), disk_times=Mock(return_value=True),
                            lost_letter=Mock(return_value=True), stick_written=Mock(return_value=0), windowed=Mock(side_effect=windows), picture_size=Mock(return_value=(640, 480)),
                            enum_since=Mock(side_effect=((ENUM_MICE + 1, ENUM_MICE + 1, False), (2, 1, True))),
                            enum_key=Mock(return_value=(1.0, 0)), enum_ended=Mock(return_value=1.2), enum_stayed=Mock(return_value=True), enum_entered=Mock(return_value=1.0), enum_marks=Mock(return_value=([0.5, 0.6], 1.1)), trace_bytes=Mock(return_value=b"")):
            call(guest)
        return guest

    def keys(guest):
        return [entry.args for entry in guest.press.call_args_list]

    # The quiet readings: no line of the driver is asked for, the probe's lines only of its images.
    for reading, probe in (("input-poison", True), ("input-normal", False)):
        guest = run(reading, lambda g: read_input(g, None, 0, "vga1"))
        assert not any("log:" in name or "cleanly" in name for name in guest.ck)
        failed = {name for name, passed in guest.ck.items() if not passed}
        assert guest.ck["WIN 1 Program Manager witness"] and "WIN 2 returned to DOS by the USB keyboard" in guest.ck
        assert bool(failed) is probe and ("no probe line from the normal images" in guest.ck) is not probe
    assert not run("input-normal", lambda g: read_input(g, None, 0, "vga1"), "RDCUVXD: F 00000001\r\n").ck[
        "no probe line from the normal images"]

    stop = "USB stopped\r\n"
    # The normal reading's own lines: the figures of the driver, and no failure to the end of the exit.
    figures = ("USB clock 00000000 counter 002DDFFD passes 000004E9 in ms 000002BC longest gap 0000000A\n"
               "USB times: timer counts 00005D37 pass us 00002328 interrupts off us 00000FA0\n")
    whole = "USB running in Windows\nUSB controller started\n" + figures + stop
    recorded = "WIN %d the longest gap, pass and interrupts-off span are recorded"
    for log, failed in ((whole, set()), (whole.replace("USB times", "x"), {recorded % 1, recorded % 2}),
                        (whole + "USB was served late, going on\n",
                         {"WIN %d log has no failure, late pass or time-out" % n for n in (1, 2)})):
        guest = run("input", lambda g: read_input(g, None, 0, "vga1"), log)
        assert {name for name, passed in guest.ck.items() if not passed} == failed, guest.ck

    guest = run("input-box", lambda g: read_box(g, "vga1"), stop, (False, True, False, True, False, True, False))
    assert {name for name, passed in guest.ck.items() if not passed} == {"the tablet put Windows' pointer at its place"}
    assert len(guest.ob["lock key times"]) == 6
    typed = "".join(entry.args[1] for entry in guest.type.call_args_list if entry.args[0] == "vga1")
    assert typed.split("\n")[:6] == [line.lower() for line in BOX_TEXT]
    held = guest.mock_calls.index(call.down("vga1", "x"))
    assert held < guest.mock_calls.index(call.wait_log(R.HO_TAKE, 1, 90)) < guest.mock_calls.index(call.up("vga1", "x"))
    asked = guest.mock_calls.index(call.mread(None, "the mouse in DOS, the button still held"))
    assert held < asked < guest.mock_calls.index(call.up("vga1", "x"))
    assert not run("input-box", lambda g: read_box(g, "vga1"), stop, (True, False, True, False, True, False, True)).ck[
        "Alt+Tab leaves the DOS box"]
    # A button that DOS shows before the device has told it of one came over from Windows.
    carried = run("input-box", lambda g: read_box(g, "vga1"), stop, (False, True, False, True, False, True, False),
                  **{"mread.side_effect": ({"b": 1}, {"b": 0})})
    assert not carried.ck["no button came over from Windows, asked while it was still held"]
    assert carried.ck["no button is held in DOS after Windows"]

    guest = run("input-box-off", lambda g: read_box_off(g), windows=(False, True, False, True, False))
    assert all(guest.ck.values()) and keys(guest).count((None, "spc")) == BOX_STEPS, guest.ck
    assert all(entry.args[0] is None for entry in (*guest.type.call_args_list, *guest.press.call_args_list,
                                                   *guest.down.call_args_list))

    with patch.object(module, "answer_crit", return_value=True) as answer:
        guest = run("input-crit", lambda g: read_crit(g, "vga1"), "USB stopped\r\n")
    assert all(guest.ck.values()), guest.ck
    assert [entry.args[2] for entry in answer.call_args_list] == ["DOS before Windows", "DOS box", "DOS after Windows"]
    assert call.type("vga1", CRIT_TEXT + "\n") in guest.mock_calls

    counted = "LEG READS\r\nLEG BUTTON 1\r\nLEG BUTTON 0\r\n" + "".join(P.say("PUMP", 90, 1000, 1, 0) + P.say("MOUSE", 3, count, 0, 0)
                                         for count in (0, 20, 30, 50)) + "LEG AFTER L\r\n" + P.say("KEYS", 9, 0)
    for looks in (3, 25):               # the reads ended before the pointer's way, and after it
        seconds, (reads, ended) = itertools.count(), counted.split("LEG AFTER L")
        grown = {0: "", 1: reads, looks: "LEG AFTER L" + ended}
        with patch.object(time, "monotonic", side_effect=lambda: next(seconds)):
            guest = run("input-callback", lambda g: read_callback(g, "vga1"),
                        lambda n: grown.get(n, stop if n > looks else ""))
        assert [name for name, passed in guest.ck.items() if not passed] == (
            [] if looks > 3 else ["the pointer moves with the USB mouse during the reads, each way and as far"]), guest.ck
    assert guest.mock_calls.index(call.type(None, "C:\\RDCU\\HOLD.COM\n")) < guest.mock_calls.index(
        call.type(None, "C:\\WINDOWS\\WIN /3\n")) < guest.mock_calls.index(call.type("vga1", "C:\\RDCU\\WINCALL.EXE L F\n"))

    guest = run("input-enum", lambda g: read_enum(g, "vga1", "2"), "USB running in Windows\r\n")
    assert all(guest.ck.values()), guest.ck
    assert [turn["configured"] for turn in guest.ob["ends of Windows"]] == [True, False]
    assert [entry.args[0] for entry in guest.q.cmd.call_args_list] == (
        ["device_add"] * (1 + ENUM_MICE) + ["device_del"] * (1 + ENUM_MICE) + ["device_add"] * (1 + ENUM_MICE))

    fits, short = MEMORY_SAMPLES
    for line, passed in ((short, True), (fits, False), ("", False)):
        guest = run("input-memory", lambda g: read_input_off(g, None, "vga1"), line)
        assert guest.ck["DOS made no offer for want of memory"] is passed and "DOS controller restarted" in guest.ck

    for reading, asked in (("disk-hma", "BOXT.COM B"), ("disk-start", None), ("disk-bios", None), ("disk-smart-bios", "SMARTDRV.EXE D+"),
                           ("disk-paged", None)):
        guest = run(reading, lambda g: read_disk(g, "vga1", "2", reading), stop + "BIOS disk 81h is slot 0\r\n" +
                    P.say("HIGH", 4, 0x100A00) + P.say("HIGH", 8, 0x100A00) + P.say("SPAN", 0, 2 * PAGE_BYTES))
        assert all(guest.ck.values()), (reading, guest.ck)
        # The probe of the --test-hold images works only where it was asked for before Windows.
        assert ("C:\\RDCU\\HOLD.COM\n" in [entry.args[1] for entry in guest.type.call_args_list]) is (
            reading in ("disk-hma", "disk-paged")), reading
        assert asked is None or any(asked in entry.args[1] for entry in guest.cmd.call_args_list), reading
        assert keys(guest).count(("vga1", "spc")) == (2 if reading == "disk-paged" else 0)
        for mark in ("LEG START", "LEG WRITE"):
            waited = 600 if reading == "disk-paged" else 120 if mark == "LEG START" else 180
            assert call.wait_log(mark, 2, waited) in guest.mock_calls, (reading, mark)
    for letter in "EF":
        def late(g):
            with patch.object(R, "plug_stick", side_effect=(["D"], [letter])) as plugged:
                read_disk(g, "vga1", "2", "disk-late")
            assert plugged.call_args.args[1:] == ("st2", "sd2", g.late_port)
        guest = run("disk-late", late, stop)
        assert [name for name, passed in guest.ck.items() if not passed] == (
            [] if letter == "E" else ["a stick plugged in while Windows runs has the next letter"])
    assert not run("disk-bios", lambda g: read_disk(g, "vga1", "2", "disk-bios"), stop).ck[
        "the stick is BIOS disk 81h, served by the driver"]
    guest = run("disk-paged", lambda g: read_disk(g, "vga1", "2", "disk-paged"), stop + "LEG BUFFER ERROR\r\n")
    assert not guest.ck["the buffer written and read without an error after the memory was gone through"]

    restarted = "RDCUWIN: 1605h entry CX=0000\r\n" + R.HO_GIVE + "\r\n" + H.BANNER4 + "\r\n"
    for usb_works in (True, False):
        # The log is asked for the second start's banner once after each keyboard's keys.
        answers = iter((usb_works, True))
        guest = run("disk-reset", lambda g: read_disk(g, "vga1", "2", "disk-reset"), restarted,
                    **{"wait_log.side_effect": lambda pattern, *_: next(answers) if pattern == H.BANNER4 else True})
        assert guest.ck["no 1606h before the restart"] and guest.ck["Ctrl+Alt+Del in Windows restarted the PC"]
        assert all(guest.ck.values()), guest.ck
        assert guest.ob["restarted by the keyboard"] == ("USB" if usb_works else "PS/2")
        assert keys(guest).count(("vga1", "ctrl", "alt", "delete")) == 2
        assert keys(guest).count((None, "ctrl", "alt", "delete")) == (0 if usb_works else 2)
        assert ("vga1", "alt", "f4") not in keys(guest) and "returned to DOS" not in guest.ck


def transfer_selfcheck():
    guest = Mock(a=SimpleNamespace(version=31, ram=16, mem="raw", pool=None, smartdrv=False), ck={}, ob={})
    guest.log.return_value = ""
    guest.text.return_value = ["ERROR: Unsupported MS-DOS version.", "C:\\>"]
    guest.prompt_back.return_value = True
    with patch.object(R, "plug_stick", return_value=["D"]), \
         patch.object(sys.modules[__name__], "capture", return_value={}), \
         patch.object(sys.modules[__name__], "wait_windows"), \
         patch.object(sys.modules[__name__], "diagnostics", return_value={}), \
         patch.object(sys.modules[__name__], "pci_functions", return_value=[]), \
         patch.object(time, "sleep"):
        read_transfer(guest, None, 0, "vga1", "2")
    assert guest.ob["WIN 1 loader returned before Windows exit"]
    assert not guest.ck["WIN 1 returned to DOS"]
    guest.press.assert_not_called()

    at = 0x800
    version = 31
    result = dict(generation=7, echoed=7, state=1, target=2, phase=2, reason=0,
                  entry=0, rows=[0] * 16, dma_phys=0x201000, dma_bytes=TRANSFER_DMA)
    empty = {at: dict(result, generation=0, echoed=0, state=0, target=0, phase=0,
                      dma_phys=0, dma_bytes=0)}
    live = {at: result}
    lock = "RDXMS LOCK 2097168 1052672 3\r\n"
    stop = "shell: Windows starts in 386 enhanced mode: the USB controllers handed over\n"
    pool = "RDHO 00000100 00000080 00201000 00100000\r\n"
    free = "RDXMS FREE 3\n"
    restart = TRANSFER_RESTART + "\r\ndos: apm: the controllers started afresh: 1 in 27 ms\n"
    published = "DMA OK\r\n"
    startup, exit_log = lock + stop + pool + published, free + restart
    checks, figures = transfer_cycle(empty, live, empty, version, 4, startup, exit_log)
    assert all(checks.values()), checks
    assert figures["contiguous_pages"] == 256 and figures["locked_base"] == 0x200010
    for larger in ("000000C0", "00000100"):     # the larger working memory
        assert all(transfer_cycle(empty, live, empty, version, 16, startup.replace("00000080", larger),
                                  exit_log)[0].values())
        assert not transfer_cycle(empty, live, empty, version, 4, startup.replace("00000080", larger),
                                  exit_log)[0]["fixed heap pages"]
    with_xhci = {at: dict(result, pci=[dict(kind=3), dict(kind=3)], eligible=1)}     # the second left out
    for pages, taken in (("00000180", True), ("00000080", False), ("00000200", False)):
        checks = transfer_cycle(empty, with_xhci, empty, version, 16, startup.replace("00000080", pages),
                                exit_log)[0]
        assert checks["fixed heap pages"] is taken
    live30 = {at: dict(result, target=1)}
    assert all(transfer_cycle(empty, live30, empty, 30, 4, startup, exit_log)[0].values())
    for windows, block in ((30, live30), (31, live)):
        for changed_startup, changed_exit in (
            (lock + stop + pool, exit_log),
            (startup + published, exit_log),
            (lock + stop + published + pool, exit_log),
            (lock + stop + pool, published + exit_log),
        ):
            checks, _ = transfer_cycle(empty, block, empty, windows, 4, changed_startup, changed_exit)
            assert not checks["DMA publication confirmed after the RDHO record"]

    base, mark = 0x201000, 0x201123
    pages = [(base + PAGE_BYTES * n, mark + PAGE_BYTES * n) for n in range(256)]
    assert all(pool_verdict(pages, base).values()) and not any(pool_verdict([], base).values())
    mapped, marked = pool_verdict(pages, base)
    for changed, failed in (
            ([*pages[:7], (0x900000, pages[7][1]), *pages[8:]], [mapped]),      # one page mapped elsewhere
            ([*pages[:7], (None, pages[7][1]), *pages[8:]], [mapped]),
            ([(at + PAGE_BYTES, word) for at, word in pages], [mapped]),
            ([*pages[:7], (pages[7][0], 0), *pages[8:]], [marked]),             # not the memory of the XMS handle
            ([(at, word + PAGE_BYTES) for at, word in pages], [marked]),
            ([(at, word - PAGE_BYTES) for at, word in pages], [marked]), (pages[:-1], [mapped, marked])):
        assert [name for name, passed in pool_verdict(changed, base).items() if not passed] == failed
    with tempfile.TemporaryDirectory() as folder:
        memory = b"".join(struct.pack("<I", word).ljust(PAGE_BYTES, b"\0") for _, word in pages)
        guest = SimpleNamespace(dir=folder, q=Mock(), hmp=lambda line: "gpa: 0x%x\r\n" % (int(line.split()[1], 16) - 0xC0000000 + base))
        guest.q.cmd.side_effect = lambda name, **given: (
            Path(given["filename"]).write_bytes(memory) if name == "pmemsave" and given["val"] == base else None)
        assert pool_pages(guest, startup + "RDMAP C0000000\n", base) == pages
        assert [entry.args[0] for entry in guest.q.cmd.call_args_list] == ["stop", "pmemsave", "cont"]
        assert pool_pages(guest, startup, base) == []

    clock = "RDCU TEST CLOCK MS %08X\nRDCU TEST CLOCK KIND %08X\n"
    assert clock_verdict(clock % (200, 0), 31) and clock_verdict(clock % (165, 1), 30)
    for log, windows in ((clock % (200, 1), 31), (clock % (200, 0), 30), (clock % (0, 0), 31), ("", 31),
                         (clock % (9999, 0), 31), (clock % (200, 0) * 2, 31)):
        assert not clock_verdict(log, windows)
    ohci, uhci = dict(kind=1, bars=[0xFEBF1000, 0]), dict(kind=0, bars=[0, 0])
    guest = SimpleNamespace(q=Mock(), hmp=lambda line: "gpa: 0x%x\r\n" % (int(line.split()[1], 16) - 0xC0000000))
    shown = "RDWIN AT %08X\nRDWIN OF FEBF1000\nRDWIN LEN 00001000\n"
    with patch.object(P, "physical", lambda g, at: at - 0x01000000):
        right, wrong = (register_windows(guest, shown % at) for at in (0xFFBF1000, 0xFFBF2000))
    assert right == [(0xFEBF1000, 4096, [0xFEBF1000])]
    assert windows_verdict(right, [ohci]) and windows_verdict([], [uhci]) and windows_verdict(right, [uhci, ohci])
    for windows, functions in ((wrong, [ohci]), ([], [ohci]), (right, [uhci]), (right * 2, [ohci]),
                               ([(0xFEBF1000, 4096, [None])], [ohci])):
        assert not windows_verdict(windows, functions)

    # A start that serves, one that declines and is left as it was, and one that is neither.
    fits, short = MEMORY_SAMPLES
    refused = {at: dict(result, phase=1)}
    assert transfer_outcome(startup, live, 31) == "prepared"
    assert transfer_outcome(short + stop, empty, 31) == transfer_outcome(startup, refused, 31) == "declined"
    for log, during in ((fits + stop, empty), (short, empty), (stop, empty), ("", {}),
                        (short + stop, {at: dict(result, phase=0)})):
        assert transfer_outcome(log, during, 31) is None
    assert all(declined_cycle(short + stop, restart, empty).values())
    assert all(declined_cycle(startup, exit_log, empty).values())
    for begun, ended, block, failed in (
            (startup, restart, empty, "the XMS block taken for Windows was freed"),
            (startup, exit_log, live, "no offer is left"), (short + stop, TRANSFER_RESTART, empty, "DOS started its controller after 1606h"),
            (short + stop, restart, {}, "no offer is left")):
        assert [name for name, passed in declined_cycle(begun, ended, block).items() if not passed] == [failed]

    def trace_e9(message):
        return "".join(f"memory_region_ops_write cpu 0 mr 1234 addr 0xe9 "
                       f"value 0x{byte:x} size 1 name 'isa-debugcon'\n"
                       for byte in message.encode("ascii"))

    hand_over = trace_e9(stop)
    resume = trace_e9(TRANSFER_RESTART + "\r\n")
    uhci = "usb_uhci_mmio_writew addr 0x0000, val 0x0002\n"
    ohci = "usb_ohci_mem_write 4 HcControl 0x4 1 <- 0x0\n"
    for controller, write in (("uhci", uhci), ("ohci", ohci)):
        trace = write + hand_over + resume + write + hand_over + resume + write

        def passes(candidate):
            valid, counts = transfer_writes(candidate.splitlines(), controller)
            return valid and all(not any(cycle.values()) for cycle in counts)

        assert passes(trace)
        timestamp = "-".join(("0000", "00", "00")) + "T00:00:00.000000Z "
        assert passes("".join(timestamp + line for line in trace.splitlines(keepends=True)))
        assert not passes(trace.replace(resume, uhci + resume, 1))
        assert not passes(trace.replace(resume, ohci + resume, 1))
        assert not passes(trace.replace(resume, "", 1))
        assert not passes(trace.replace(hand_over, "", 1))
        assert not passes(trace.replace(write, ""))
        assert not passes(trace[:-len(write)])
        assert not passes(trace + resume)

    for changed_startup, changed_exit in (
        (lock + stop, exit_log),
        (startup + pool, exit_log),
        (pool + stop + lock, exit_log),
        (startup.replace("00000100", "00001001"), exit_log),
        (startup.replace("00000080", "0000007F"), exit_log),
        (startup.replace("00201000", "00201001"), exit_log),
        (startup.replace("2097168", "2097169").replace("00201000", "00202000"), exit_log),
        (startup.replace("1052672", "1048576"), exit_log),
        (startup.replace("00100000", "000FF000"), exit_log),
        (startup, restart),
        (startup, free.replace("3", "4") + restart),
        (startup, restart + free),
        (startup, free + free + restart),
        (startup, free),
        (startup, exit_log.replace(TRANSFER_RESTART, "")),
    ):
        assert not all(transfer_cycle(empty, live, empty, version, 4, changed_startup, changed_exit)[0].values())
    # A page-aligned offer and VxD record can agree while escaping the raw lock.
    wrong_base = {at: dict(result, dma_phys=0x202000)}
    assert not all(transfer_cycle(empty, wrong_base, empty, version, 4,
                                  startup.replace("00201000", "00202000"), exit_log)[0].values())
    uncleared = {at: dict(empty[at], dma_phys=0x201000, dma_bytes=TRANSFER_DMA)}
    assert not all(transfer_cycle(empty, live, uncleared, version, 4, startup, exit_log)[0].values())
    stale = {at: dict(result, echoed=6)}
    assert not all(transfer_cycle(empty, stale, empty, version, 4, startup, exit_log)[0].values())


def capture_then_stop(g, a):
    """What is read of the machine before it stops, then the end of QEMU: the processor's time
    stamp count is returned where one is asked for. A reading of it that fails is noted: QEMU
    is stopped and the run still judged."""
    def noted(what, read):
        try:
            return read()
        except Exception as error:          # a closed QMP raises EOFError, not only OSError
            g.ob["not read before the stop: " + what] = "%s: %s" % (type(error).__name__, error)

    def exception_state():
        # Where the CPU is when the reading ends, kept even if Windows never started.
        final = g.hmp("info registers")
        Path(g.dir, "final-registers.txt").write_text(final + "\n", encoding="ascii", errors="replace")
        Path(g.dir, "final-memory.txt").write_text(final_memory(g, final, lambda g, command: g.hmp(command)),
                                                   encoding="ascii", errors="replace")

    def memory():
        # what a start that hangs has in memory
        Path(g.dir, "ram-registers.txt").write_text(g.hmp("info registers") + "\n",
                                                    encoding="ascii", errors="replace")
        g.q.cmd("pmemsave", val=0, size=a.ram << 20, filename=str(Path(g.dir, "ram.img")))

    try:
        if a.leg in DIAGNOSTIC_LEGS and g.q:
            noted("the final registers", exception_state)
        stated = noted("the time stamp count", lambda: processor_counter(g)) if a.cpu == "486" and g.q else None
        if a.keep_ram and g.q:
            noted("the memory", memory)
    finally:
        # stop waits for QEMU to exit before we read the disk or truncate its log.
        g.stop()
    return stated


def inventory_selfcheck():
    """The USB controllers as the configuration ports give them, the guest stopped meanwhile."""
    space = {(0x00, 0): 0x12378086, (0x00, 8): 0x06000002, (0x0A, 0): 0x70208086, (0x0A, 8): 0x0C030001,
             (0x20, 0): 0x24CD8086, (0x20, 8): 0x0C032010, (0x0A, 0x20): 0xC001, (0x20, 0x10): 0xFEBF1000}
    port = [0x80000840]
    written = []

    def monitor(line):
        if line == "info pci":
            return ("  Bus  0, device   0, function 0:\r\n    Host bridge: PCI device 8086:1237\r\n"
                    "  Bus  0, device   1, function 2:\r\n    USB controller: PCI device 8086:7020\r\n"
                    "  Bus  0, device   4, function 0:\r\n    USB controller: PCI device 8086:24cd\r\n")
        if line.startswith("o/w 0xcf8 "):
            port[0] = int(line.split()[-1], 16)
            written.append(port[0])
            return ""
        if line == "i/w 0xcf8":
            return "portl[0x0cf8] = 0x%08x\r\n" % port[0]
        assert line == "i/w 0xcfc" and port[0] >> 31
        return "portl[0x0cfc] = 0x%08x\r\n" % space.get((port[0] >> 8 & 0xFFFF, port[0] & 0xFF), 0)

    guest = SimpleNamespace(q=Mock(), hmp=monitor)
    rows = pci_functions(guest)
    assert rows == [dict(bdf=0x0A, vendor=0x8086, device=0x7020, class_code=12, subclass=3, interface=0, kind=0,
                         revision=1, bars=[0, 0, 0, 0, 0xC001, 0]),
                    dict(bdf=0x20, vendor=0x8086, device=0x24CD, class_code=12, subclass=3, interface=0x20, kind=2,
                         revision=0x10, bars=[0xFEBF1000, 0, 0, 0, 0, 0])]
    assert written[-1] == 0x80000840 and [entry.args[0] for entry in guest.q.cmd.call_args_list] == ["stop", "cont"]
    tables = bytearray(BIOS_ROWS + 8 * BIOS_ROW.size)
    BIOS_ROW.pack_into(tables, BIOS_ROWS + BIOS_ROW.size, 0x81, 1, 4, 255, 63, 7, 8, 64260, 9, 10, 11)   # not counted
    BIOS_ROW.pack_into(tables, BIOS_ROWS, 0x81, 1, 4, 255, 63, 7, 8, 64260, 9, 10, 11)
    block = dict(bios_count=1)
    bios_inventory(block, tables)
    assert block["bios"] == [dict(drive=0x81, cylinders=4, heads=255, sectors=63, capacity=64260)]


def ending_selfcheck():
    a = SimpleNamespace(keep_ram=True, ram=16, leg="E1", cpu="486")
    for error in (None, RuntimeError("gone"), EOFError("QMP closed"), OSError("full"), ValueError("other")):
        order = Mock()
        guest = SimpleNamespace(dir="run", q=order.q, ob={}, stop=order.stop, hmp=Mock(return_value=""))
        order.q.cmd.side_effect = error
        with patch.object(sys.modules[__name__], "final_memory", side_effect=error, return_value=""), \
             patch.object(sys.modules[__name__], "processor_counter", side_effect=error, return_value=7), \
             patch.object(Path, "write_text"):
            assert capture_then_stop(guest, a) == (None if error else 7)
        assert order.mock_calls[-1] == call.stop() and order.stop.call_count == 1
        assert order.q.cmd.call_count == 1 and len(guest.ob) == (3 if error else 0)
    # The registers: a monitor that fails is noted, not written into the file.
    guest = SimpleNamespace(dir="run", q=Mock(), ob={}, stop=Mock(),
                            hmp=Mock(side_effect=RuntimeError("no monitor")))
    with patch.object(Path, "write_text") as written:
        capture_then_stop(guest, SimpleNamespace(keep_ram=True, ram=16, leg=None, cpu="pentium"))
    assert list(guest.ob) == ["not read before the stop: the memory"]
    written.assert_not_called()
    # The same where the registers were read and the stack then is not.
    guest = SimpleNamespace(dir="run", q=Mock(), ob={}, stop=Mock(),
                            hmp=Mock(side_effect=("SS =0030 ESP=00001000", RuntimeError("no monitor"))))
    with patch.object(Path, "write_text") as written:
        capture_then_stop(guest, SimpleNamespace(keep_ram=False, ram=16, leg="E1", cpu="pentium"))
    assert list(guest.ob) == ["not read before the stop: the final registers"] and written.call_count == 1


def argument_parser():
    ap = argparse.ArgumentParser(description=__doc__)
    for name in ("base", "probe", "run", "qemu"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--driver")
    ap.add_argument("--vxd")
    ap.add_argument("--trace-vxd", type=Path, help="trace VxDs (default: --vxd/trace)")
    ap.add_argument("--skipc-vxd", type=Path, help="skip-C VxDs (default: --vxd/skipc)")
    ap.add_argument("--trace-dos", type=Path, help="trace DOS SYS and its CORE (default: --driver/trace)")
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--leg", choices=LEGS)
    mode.add_argument("--reading", choices=READINGS)
    ap.add_argument("--no-driver", action="store_true",
                    help="boot W1, W3 or W3N without RDCUDOS, an RDCU VxD or the USB stick")
    ap.add_argument("--no-usb-kbd", action="store_true",
                    help="omit the USB keyboard on a --no-driver run (incompatible with --hotplug-kbd)")
    keyboard = ap.add_mutually_exclusive_group()
    ap.add_argument("--dock", action="store_true",
                    help="--reading disk on q35: the xHCI controller plugged into a root port at the DOS prompt")
    ap.add_argument("--builtin", action="store_true",
                    help="--dock: a second xHCI there at boot, with the keyboard")
    keyboard.add_argument("--hotplug-kbd", action="store_true",
                          help="add the USB keyboard at the DOS prompt on a --leg run, including --no-driver")
    keyboard.add_argument("--bios-kbd", action="store_true",
                          help="attach the USB keyboard at boot, overriding the xhci/nec default "
                               "(redundant on uhci, ohci and ehci)")
    ap.add_argument("--windows", choices=WINDOWS, help="installed Windows version for a reading or control")
    ap.add_argument("--dos", choices=("msdos622", "fd14"), default="msdos622")
    ap.add_argument("--windows-base", help="read-only Windows install source for transfer or a control on fd14")
    ap.add_argument("--trace-controller-writes", action="store_true",
                    help="require zero traced UHCI and OHCI register writes during transfer")
    ap.add_argument("--hc", choices=("uhci", "ohci", "ehci", "xhci", "nec"), default="uhci")
    ap.add_argument("--hub", action="store_true",
                    help="the USB devices of an input or disk reading behind a hub (with ehci: and companions)")
    ap.add_argument("--mem", choices=("raw", "vcpi", "high"), default="raw",
                    help="raw: HIMEM alone; vcpi: with EMM386; high: the driver in upper memory too")
    ap.add_argument("--smm", choices=("auto", "on", "off"), default="auto")
    ap.add_argument("--cd-ide", action="store_true", help="CD readings: the drive on the IDE bus (a control)")
    ap.add_argument("--cd-shsu", action="store_true", help="CD readings: SHSUCDX.COM for MSCDEX")
    ap.add_argument("--keep-ram", action="store_true",
                    help="keep the guest's whole memory and registers when a check fails")
    ap.add_argument("--cd-spy", action="store_true", help="CD readings: every CD request written by CDSPY.SYS")
    ap.add_argument("--cpu", choices=("pentium", "486"), default="pentium")
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--check-inputs", action="store_true", help="read-only preflight, no QEMU")
    ap.add_argument("--ram", type=int, metavar="MB")
    ap.add_argument("--pool", type=int, metavar="KB",
                    help="the DOS driver's /POOL:n, which changes the memory left for Windows in small steps")
    ap.add_argument("--smartdrv", action="store_true", help="AUTOEXEC.BAT starts SMARTDRV, as Windows' Setup has it")
    return ap


def main():
    if sys.argv[1:] == ["--selfcheck"]:
        selfcheck()
        return 0
    ap = argument_parser()
    a = ap.parse_args()
    if a.builtin and not a.dock:
        ap.error("--builtin requires --dock")
    if a.dock:
        if a.reading != "disk" or a.hc != "xhci":
            ap.error("--dock requires --reading disk and --hc xhci")
        a.machine = "q35"
    if a.hotplug_kbd and a.no_usb_kbd:
        ap.error("--hotplug-kbd cannot be used with --no-usb-kbd")
    if a.no_driver and a.leg not in PLAIN_WINDOWS_LEGS:
        ap.error("--no-driver is only for --leg " + ", ".join(PLAIN_WINDOWS_LEGS))
    if a.hotplug_kbd and not a.leg:
        ap.error("--hotplug-kbd requires --leg")
    if a.bios_kbd and (not a.leg or a.no_usb_kbd):
        ap.error("--bios-kbd requires --leg and a USB keyboard")
    if a.no_usb_kbd and not a.no_driver:
        ap.error("--no-usb-kbd requires --no-driver")
    if a.ram is not None and a.ram <= 0:
        ap.error("--ram must be positive")
    if a.pool is not None and (a.pool <= 0 or a.no_driver):
        ap.error("--pool must be positive, and is the driver's")
    if a.smartdrv and a.dos != "msdos622":
        ap.error("--smartdrv is for MS-DOS 6.22")
    transfer = a.reading == "transfer"
    given = a.reading in INPUT_READINGS + DISK_READINGS + CD_READINGS + tuple(P.READINGS) + tuple(S.READINGS)
    if a.hub and (a.reading not in INPUT_READINGS + DISK_READINGS or a.reading in IRQ_READINGS):
        ap.error("--hub is for the input and disk readings, without disk-irq")
    if transfer != a.trace_controller_writes:
        ap.error("--reading transfer and --trace-controller-writes require each other")
    if (a.dos == "fd14" or a.windows_base) and not (transfer or a.no_driver):
        ap.error("--dos fd14 and --windows-base require transfer or a driver-free control")
    if bool(a.windows_base) != (a.dos == "fd14"):
        ap.error("--windows-base is required on fd14 only")
    if a.reading:
        if a.hc != "uhci" and not given and not (transfer and a.hc == "ohci"):
            ap.error("readings use UHCI; transfer also supports OHCI")
        if a.windows is None or (a.windows == "wfw311" and not (transfer or given or a.reading.startswith("loader-"))):
            ap.error("select a Windows version; WfW 3.11 supports loader and transfer readings")
        version = WINDOWS[a.windows]
        if version == 30 and a.reading in TWO_STARTS:
            ap.error("%s is read on Windows 3.1 and WfW 3.11" % a.reading)
        if P.needs(a.reading, version) or S.needs(a.reading, version):
            ap.error(P.needs(a.reading, version) or S.needs(a.reading, version))
        if a.reading in S.TRACED and a.hc != "uhci":
            ap.error(a.reading + " counts the writes to a UHCI controller: --hc uhci")
        _, name, selector = LEGS["W3" if version == 30 else "W1"]
        selector += READINGS[a.reading]
        if a.reading in ("input-ini-off", "input-ini-on"):
            selector = ""                   # the settings file selects the companion, or none
        if a.reading in ("novxd", "both", "input-off", "input-box-off", "pair-off", "start-abort-off", "start-boot-plain"):
            name = None
    else:
        version, name, selector = LEGS[a.leg]
        if a.windows is not None:
            if not a.no_driver:
                ap.error("--windows is for --reading or --no-driver")
            if WINDOWS[a.windows] != version:
                ap.error("--windows version does not match the control leg")
    a.version = version
    a.system, a.scenario = a.dos, "phase7"
    a.switches = "/D " + selector + (" /POOL:%d" % a.pool if a.pool else "")
    if a.dock:
        a.switches += " /PCIHP"
    if a.ram is None:
        a.ram = 16 if version == 30 else 32
    if a.reading == "input-memory" and must_serve(a):
        ap.error("input-memory reads a PC on which DOS makes no offer for want of memory: give --ram 8")
    a.key_scale, a.qemu_arg = 1, ()
    a.trace = (("memory_region_ops_write", *TRANSFER_WRITE_EVENTS) if transfer else
               reading_trace(a.reading))
    a.programs = {}
    a.cdrom = a.ctmouse = a.dos4gw = a.cwsdpmi = a.hdpmi32 = a.djgpp_exe = a.hxrt = a.floppy = ""
    shell = core = vxd = match = delta = None
    if a.no_driver:
        name = a.windrv = None
    else:
        if a.driver is None or a.vxd is None:
            ap.error("driver runs require --driver and --vxd")
        a.driver, a.windrv = input_dirs(a.leg, Path(a.driver), Path(a.vxd), a.trace_dos, a.trace_vxd, a.skipc_vxd)
        try:
            shell = (a.driver / "RDCUDOS.SYS").read_bytes()
            core = (a.driver / "RDCUCORE.BIN").read_bytes()
            vxd = (a.windrv / name).read_bytes() if name is not None else None
        except OSError as exc:
            ap.error(str(exc))
        if a.reading in ("disk-cd-close", "disk-cd-two", "disk-cd-empty") and a.cd_ide:
            ap.error("%s works on the USB drive: not with --cd-ide" % a.reading)
        if a.reading in ("disk-irq-shared", "disk-irq-refused", "disk-irq-depth") and a.hc not in ("uhci", "ohci"):
            ap.error(a.reading + " needs a controller with a line of its own function: --hc uhci or ohci")
        if a.reading in ("disk-irq-refused", "disk-irq-depth") and version == 30:
            ap.error("Windows 3.0 takes no line: %s is read on Windows 3.1 and WfW 3.11" % a.reading)
        if a.reading == "input-enum" and a.hc != "uhci":
            ap.error("input-enum reads the UHCI controller's stop in QEMU's trace: --hc uhci")
        hold = hold_of(a)
        marker = b"RDCU PROBE " if hold == P.PROBE else b"RDCU TEST HOLD %d" % (hold or 0)
        if hold and marker not in vxd:
            ap.error("%s needs the images of a --test-hold build that has its hold, %d" % (a.reading, hold))
        if (a.reading in ("input-dead", "pair-never", "disk-reset", *IRQ_READINGS, *HOLDS, *S.READINGS) or expected_stop(a)
                ) and b"RDCUWIN: 1606h entry" not in shell or (
                a.reading == "disk-swap" and REFUSED.encode("ascii") not in shell or
                a.reading in SMALL_INIT and b"RDCUINIT: 4K buffer" not in shell):
            ap.error((a.reading or a.leg) + " waits for a line the diagnostic shell writes: give --driver the "
                     "images of a --transfer-test build")
        try:
            a.programs = load_programs(a)
            if a.reading in INPUT_READINGS:
                ran = b"\xB8\x44\x52" in mouse_driver(a).read_bytes()      # mov ax, 5244h (rdcumous.asm)
                if a.reading == "input-callback" and not ran:
                    ap.error("input-callback needs the RDCUMOUS.DRV of a build with RDCU_TEST_TRANSFER")
        except (OSError, subprocess.CalledProcessError) as exc:
            ap.error(str(exc))
        if a.reading in TWO_STARTS and bool(PACKAGE["diagnostic_writes"](vxd)) != (a.reading == "input-poison"):
            ap.error("input-poison needs the probe images in --vxd, input-normal the normal ones")
        match = identity(shell, int.from_bytes(core[44:48], "little"))
        _, stamp = match
        if len(stamp) != 36 or (vxd is not None and vxd.count(stamp[4:]) != 1):
            ap.error("the DOS shell and the selected VxD have different package IDs")
        # Every driver leg installs this DOS core. The contract is at +44 in src/dos/rdcuent.asm.
        if core[44:48] != stamp[:4]:
            ap.error("the DOS shell and core have different contracts")
        if transfer:
            if any(marker not in shell for marker in
                   (b"RDXMS LOCK ", b"RDXMS FREE ", TRANSFER_RESTART.encode("ascii"),
                    b"RDCUWIN: 1605h entry")):
                ap.error("transfer needs the diagnostic kit with DOS broadcast, XMS and restart markers")
            image_id = b"RDCU DOS identity\0" + core[44:48] + core[56:128]
            if core[:4] != b"RDCI" or len(core) < 128 or shell.count(image_id) != 1:
                ap.error("the transfer shell and DOS core have different image identities")
        if a.reading and not (transfer or given) and (any(marker.encode("ascii") not in shell for marker in
                              (PCI_PROBE, APM_CALL, INPUT_OFF, "RDCUWIN: 1605h entry"))
                          or PCI_WRITE.encode("ascii") not in core):
            ap.error("the comparison needs the DOS PCI, APM, input and broadcast diagnostics")
        delta = startup_delta(shell)
    if a.check_inputs:
        probe = Path(a.probe).read_bytes()
        if probe[:2] != b"MZ" or probe[struct.unpack_from("<I", probe, 0x3c)[0]:][:2] != b"NE":
            ap.error("the Program Manager witness is not a Windows NE executable")
        if a.windows_base:
            dos = H.PyFatFS(a.base, offset=H.part_offset(a.base), read_only=True)
            try:
                if not dos.exists("/FREEDOS/BIN/HIMEMX.EXE"):
                    ap.error("the FreeDOS base is missing HIMEMX")
            finally:
                dos.close()
        source = a.windows_base or a.base
        img = H.PyFatFS(source, offset=H.part_offset(source), read_only=True)
        try:
            expected = ("/WINDOWS/WIN.COM", "/WINDOWS/PROGMAN.EXE",
                        "/WINDOWS/SYSTEM", "/WINDOWS/WIN.INI", SYSTEM_INI)
            if not a.windows_base:
                expected += ("/DOS/HIMEM.SYS",)
            if a.reading or a.windows_base:
                expected += BOOT_LOADER[1:]
            if not all(img.exists(path) for path in expected):
                ap.error("the DOS base is missing a required Windows or XMS file")
            if a.reading in CD_READINGS and not (
                    img.exists("/DOS/MSCDEX.EXE") and Path(a.driver, "RDCUCD.SYS").is_file() and
                    Path(a.probe).with_name("CDT.COM").is_file()):
                ap.error("the CD reading needs MSCDEX on the base, RDCUCD.SYS and CDT.COM")
            if a.no_driver or a.leg == "W2D":
                with img.openbin(SYSTEM_INI, "r") as ini:
                    try:
                        if a.no_driver:
                            check_control_ini(ini.read())
                        else:
                            direct_vxd(ini.read(), name)
                    except ValueError as exc:
                        ap.error(str(exc))
        finally:
            img.close()
        print("guest inputs checked for " + (a.leg or f"{a.reading} on {a.windows}"))
        return 0
    g = R.Guest(a)
    g.match, g.delta = match, delta
    g.r["leg"] = a.leg or a.reading
    g.r["what ran, by SHA-256"] = build_record(a, shell, core, vxd, name)
    if a.leg:
        # What a comparison of two legs has to hold the same.
        g.ob["machine"] = dict(controller=a.hc, ram_mb=a.ram, smm=a.smm, usb_keyboard=(
            "none" if a.no_usb_kbd else "after boot" if a.hotplug_kbd or
            a.hc in ("xhci", "nec") and not a.bios_kbd else "at boot"))
    if a.windows:
        g.r["windows"] = a.windows
    if a.no_driver:
        g.ob["control setup"] = dict(dos=a.dos, controller=a.hc, ram_mb=a.ram)
    if transfer:
        g.ob["transfer setup"] = dict(dos=a.dos, windows=a.windows, controller=a.hc, ram_mb=a.ram)
    if a.leg in DIAGNOSTIC_LEGS:
        g.r["diagnostic_accelerator"] = "tcg"
    if a.leg in SKIPC_LEGS:
        g.ob["skip-C interpretation"] = {
            "Program Manager reached": "the critical-init C call is implicated",
            "black screen persists": "investigate the loader or VxD entry outside the C call",
        }
    try:
        prepare_guest(g, shell, core, vxd, name)
        if a.no_driver:
            try:
                check_control_ini(H.get_file(g.disk, SYSTEM_INI))
            except ValueError as exc:
                ap.error(str(exc))
        read_guest(g, match, delta)
    finally:
        stated = capture_then_stop(g, a)
        if transfer:
            record_transfer_writes(g)
            record_witness_keyboard(g)
            if not all(g.ck.values()):
                g.ob["transfer E9 tail"] = g.log().splitlines()[-35:]
        if a.reading in DISK_READINGS and g.q:
            compare_disks(g, a.reading)
        if a.reading in CD_READINGS and g.q:
            compare_cd(g)
        if a.reading in P.READINGS and g.q:
            P.compare(sys.modules[__name__], g)
        if a.reading in B.READINGS and g.q:
            B.compare(sys.modules[__name__], g)
        if a.reading in S.READINGS and g.q:
            S.compare(sys.modules[__name__], g)
        if a.reading == "input-box" and g.q:
            compare_box(g)
        if a.reading == "win" and g.q:
            g.ck["the stick's file read in Windows: every byte the same"] = (
                H.get_file(g.disk, "/RDCU/WSTICK.TXT") == (STICK_TEXT + "\r\n").encode("ascii"))
        if a.reading == "input-crit" and g.q:
            typed = H.get_file(g.disk, "/RDCU/TYPED.TXT")
            g.ob["TYPED.TXT"] = typed.decode("cp437", "replace") if typed is not None else None
            g.ck["the text typed in the DOS box after the answer"] = typed == (CRIT_TEXT + "\r\n").encode("ascii")
        if a.reading == "input-box-off" and g.q:
            typed = H.get_file(g.disk, "/RDCU/TYPED.TXT")
            g.ck["the text typed in the DOS box, its Caps Lock line in capitals"] = typed == box_text()
        mark = H.get_file(g.disk, WITNESS) if g.q else None
        g.ob["Program Manager witness"] = mark.decode("ascii", errors="replace") if mark else None
        if a.reading == "loader-served" or expected_stop(a):
            g.ck["Program Manager witness stayed empty"] = mark == b""
        elif a.reading in S.READINGS:
            g.ck.update(S.witness(sys.modules[__name__], a, mark))
        elif a.reading != "disk-cd-plain":          # plain DOS: Windows is never started
            g.ck.update(witness_checks(a, mark))
        log = g.log()
        if a.cpu == "486":
            checks, g.r["time stamp counter"] = counter_verdict(stated, log)
            g.ck.update(checks)
        g.r["vxd_markers"] = TRACE_MARKERS.findall(log)
        g.r["driver times"] = driver_times(log)
        if a.reading in SMALL_INIT:
            g.ck["the DOS driver started through its 4K buffer"] = small_init(log)
        g.r["memory for Windows"] = memory_figures(log)
        if a.version == 30:
            g.r["clock tries failed"] = clock_tries_failed(log)
        record_win_trace(g, log)
        if a.leg in DIAGNOSTIC_LEGS:
            g.r.update(int_log(Path(g.dir, "qemu-int.log")))
        g.finish()
        if a.keep_ram and all(g.ck.values()):
            Path(g.dir, "ram.img").unlink(missing_ok=True)
    printed = ("what ran, by SHA-256", "checks", "observed", "vxd_markers", "win_trace", "pm_registers",
               "first_protected_mode_exception", "exception_counts", "last_cpu_reset", "diagnostic_accelerator",
               "time stamp counter", "driver times", "memory for Windows", "clock tries failed")
    print(json.dumps({key: value for key, value in g.r.items()
                      if key in printed or key.startswith("timeout_")}, indent=1))
    return 0 if all(g.ck.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
