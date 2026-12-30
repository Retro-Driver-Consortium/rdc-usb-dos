#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""RDCUDOS.SYS and RDCULAP.SYS together (design record 0058, section 6): both assembled from
their sources, whole, and run in tests/boot/rm386.py's real mode with one vector table.

What is run: lap_join's walk of DOS's device chain and its call of lap_entry; then the
built-in driver's reports and relay through INT 2Fh into the shell's pointer calls, IRQ 12
and INT 15h C2h down the chain. What is not: the two 32-bit images, INIT around lap_join,
DOS. A test sets the variables an image would write.

  python3 -I -B tests/builtin-dos/together.py --nasm EXE [--winhid DIR --platform DIR]
      --core DIR --gen DIR --work DIR [--alter]

Without --winhid and --platform the checkouts scripts/build-builtin.py finds are taken.

--gen holds the package identity scripts/rdcu-package.py writes. --alter runs the cases on
altered copies of the sources, each of which must fail. Written new in rdc-usb-dos."""

import argparse
import importlib.util
from pathlib import Path
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "dos-host"))
sys.path.insert(0, str(ROOT / "tests" / "boot"))
from shellapi import HmaCpu  # noqa: E402
from rm386 import Stop, AX, BX, CX, DX, SP, BP, SI, DI, CS, DS, ES, SS  # noqa: E402

DOS_SEG, LAP_LOW, LAP_HIGH = 0x2000, 0x1000, 0xD000
LOL, CON, BIOS = (0x0080, 0x0026), (0x0070, 0x0000), 0xF000
STOP = (0x0600, 0x0000)
CLIENT = (0x0700, 0x0000)
NAME = "together"             # keys.py runs its own cases through main()
AUX, ROUTE, COUNT, REPORTS = "AUX_COMMITTED", "ROUTE", "COUNT", "REPORTS"
CBF_AUXBIOS, CBF_MBOX = 0x0800, 0x1000
KB_STOOD, KB_CLOSED, KB_SHUT = 0x01, 0x08, 0x10


def number(text, name):
    return re.search(r"^#define\s+%s\s+(\d+)UL" % name, text, re.M)[1]


def assemble(nasm, source, folders, defines, out):
    names = out.with_suffix(".map")
    subprocess.run([nasm, "-f", "bin", *["-I%s/" % f for f in folders], *defines, "--before",
                    "[map symbols %s]" % names.as_posix(), "-o", str(out), str(source)], check=True)
    symbols = {}
    for row in names.read_text().splitlines():
        cols = row.split()
        if len(cols) == 3 and cols[0] == cols[1]:
            symbols.setdefault(cols[2], int(cols[0], 16))
    return out.read_bytes(), symbols


def both(args, lapsrc, dossrc, work):
    work.mkdir(parents=True, exist_ok=True)
    winapi = (args.platform / "src/common/winusb9x/winapi.h").read_text(encoding="ascii")
    options = ["-D%s=%s" % (n, re.search(r"^\s*#\s*define[ \t]+%s[ \t]+(\w+)" % n, winapi, re.M)[1])
               for n in ("OPT_NOKBC", "OPT2_NOPS2", "OPT2_NOTP")]
    lap = assemble(args.nasm, lapsrc / "rdculap.asm",
                   (lapsrc, args.winhid / "src/include", args.platform / "src/host/9x/inc", args.gen),
                   options + ["-DEVENT_RING"], work / "RDCULAP.SYS")
    host = (args.core / "src/include/rdcuhost.h").read_text(encoding="ascii")
    contract = int(number(host, "RDCU_CONTRACT_MAJOR")) << 16 | int(number(host, "RDCU_CONTRACT_MINOR"))
    dos = assemble(args.nasm, dossrc / "rdcudos.asm", (dossrc, ROOT / "src/include", args.gen),
                   ["-DRDCU_CONTRACT=0x%08X" % contract, "-DRDCU_API_V09=1",
                    "-DRDHO_CORE_SETTING_COUNT=" + number(host, "RDCU_SET_COUNT")], work / "RDCUDOS.SYS")
    return lap, dos


def offsets():
    text = (ROOT / "src/dos/rdcuptr.inc").read_text(encoding="ascii")
    return {n: int(v) for n, v in re.findall(r"^RDCU_PTR_RES_(\w+)\s+equ\s+(\d+)", text, re.M)}


class Cpu(HmaCpu):
    """The mask bits written are kept, and the 8042's status is a test's."""
    status, data, count, high, once = 0x1C, 0, 0xFFFF, False, False
    entry = None                # lap_entry's address, and the interrupt flag it was met with
    met = ()

    def step(self):
        if (self.s[CS], self.ip) == self.entry:
            self.met += (self.iflag,)
        op = self.rd(CS, self.ip, 8)
        if op == 0xE6 and self.rd(CS, self.ip + 1, 8) == 0xE9:                  # the log's port
            self.ip += 2
            return
        if op in (0xE4, 0xE6) and self.rd(CS, self.ip + 1, 8) in (0x60, 0x64):
            port = self.rd(CS, self.ip + 1, 8)
            self.kbc.append((port, op == 0xE6))
            if op == 0xE4:
                self.put(AX, 8, self.status if port == 0x64 else self.data)
                if port == 0x60 and self.once:
                    self.status = 0x1C          # taken
            else:
                self.sent.append((port, self.get(AX, 8)))
            self.ip += 2
            return
        if op in (0xE4, 0xE6) and self.rd(CS, self.ip + 1, 8) in (0x40, 0x43):  # the timer chip
            if op == 0xE6:
                self.count, self.high = self.count - 2000, False
            else:
                self.put(AX, 8, self.count >> (8 if self.high else 0) & 0xFF)
                self.high = not self.high
            self.ip += 2
            return
        if op == 0x9F:                                                  # LAHF
            self.put(AX, 16, self.get(AX, 16) & 0xFF | (self.flags_word() & 0xFF) << 8)
            self.ip += 1
            return
        if op == 0xCA:                                                  # RETF n
            drop = self.rd(CS, self.ip + 1, 16)
            self.ip = self.pop(16)
            self.s[CS] = self.pop(16)
            self.put(SP, 16, self.get(SP, 16) + drop)
            return
        code = bytes(self.rd(CS, self.ip + i, 8) for i in range(5))
        if code[:4] == bytes((0x67, 0x8D, 0x64, 0x24)):         # LEA SP,[ESP+n], int15's return
            self.put(SP, 16, self.get(SP, 16) + code[4])
            self.ip += 5
            return
        super().step()


class Rig:
    def __init__(self, images, lapseg=LAP_LOW, linked=True):
        (lap, self.l), (dos, self.d) = images
        self.res, self.lapseg = offsets(), lapseg
        self.cpu = cpu = Cpu()
        cpu.kbc, cpu.sent = [], []
        cpu.ivt = True
        cpu.mem[DOS_SEG << 4:(DOS_SEG << 4) + len(dos)] = dos
        cpu.mem[lapseg << 4:(lapseg << 4) + len(lap)] = lap
        cpu.stops[STOP] = cpu.stops[DOS_SEG, 0xFFFF] = cpu.stops[lapseg, 0xFFFF] = "returned"
        struct.pack_into("<H", cpu.mem, 0x413, 640)
        # DOS's list of lists, the NUL device in it, then this driver and CON
        self.nul = (LOL[0] << 4) + LOL[1] + 0x22
        self.con = (CON[0] << 4) + CON[1]
        self.link(self.nul, (lapseg, 0) if linked else CON)
        self.link(lapseg << 4, CON)
        self.link(self.con, (0xFFFF, 0xFFFF))
        cpu.mem[self.con + 10:self.con + 18] = b"CON     "
        self.put("d", "lol_ptr", LOL[1], 2)
        self.put("d", "lol_ptr", LOL[0], 2, 2)
        self.put("d", "mx_id", 0xC1)
        self.put("d", "core_ok", 1)
        self.put("d", "c2_on", 1)
        self.put("d", "cb", 0x0616, 2, 8)              # DOS 6.22
        self.put("d", "drv_lin", DOS_SEG << 4, 4)
        self.near(DOS_SEG, self.d["api_bounds"])
        self.put("l", "rm_seg", lapseg, 2)
        self.put("l", "hdr_entry", lapseg, 2, 2)
        self.put("l", "core_ok", 1)
        self.put("l", "dos_poll", 1)
        self.put("l", "kb_flags", 0x08)         # the controller's transaction was made
        # the vectors, this driver's below RDCUDOS.SYS's as they load
        self.bios = []
        for n, below in ((0x15, "old15"), (0x2F, "old2f"), (0x74, "old74")):
            stop = (BIOS, n)
            cpu.traps[stop] = lambda c, n=n: self.called(c, n)
            self.put("l", below, stop[1], 2)
            self.put("l", below, stop[0], 2, 2)
        for n, ours, theirs, below in ((0x15, "int15", "int15", "old15"), (0x2F, "int2f", "rdcu_int2f", "old2f"),
                                       (0x74, "int74", "int74", "old74")):
            self.put("d", below, self.l[ours], 2)
            self.put("d", below, lapseg, 2, 2)
            struct.pack_into("<HH", cpu.mem, n * 4, self.d[theirs], DOS_SEG)
        self.under = {n: struct.pack("<HH", self.l[ours], lapseg) for n, ours in ((0x15, "int15"), (0x74, "int74"))}

    def called(self, cpu, n):
        """The BIOS's own service: done, without an error."""
        self.bios.append(n)
        cpu.cf = 0

    def link(self, at, to):
        struct.pack_into("<HH", self.cpu.mem, at, to[1], to[0])

    def at(self, which, name, more=0):
        return ((DOS_SEG if which == "d" else self.lapseg) << 4) + getattr(self, which)[name] + more

    def get(self, which, name, size=1, more=0):
        return int.from_bytes(self.cpu.mem[self.at(which, name, more):][:size], "little")

    def put(self, which, name, value, size=1, more=0):
        self.cpu.mem[self.at(which, name, more):self.at(which, name, more) + size] = value.to_bytes(size, "little")

    def ptr(self, name, size=1, more=0):
        return self.get("d", "ptr_res", size, self.res[name] + more)

    def run(self):
        try:
            self.cpu.run()
        except Stop as stop:
            assert stop.why == "returned", stop.why

    def near(self, seg, entry):
        cpu = self.cpu
        cpu.limit = cpu.steps + 400000
        cpu.s[CS] = cpu.s[DS] = seg
        cpu.s[SS], cpu.r[SP], cpu.ip = 0x4000, 0x1000, entry
        cpu.push(0xFFFF, 16)
        self.run()

    def pad(self):
        self.put("l", "cbx_mode", 1)

    def join(self):
        """lap_join; what it leaves has to be as it was."""
        cpu = self.cpu
        cpu.iflag = 1
        cpu.r[:] = [0x43210000 | 0x1111 * n for n in range(8)]
        cpu.s[ES] = 0x7777
        cpu.kbc.clear()
        cpu.entry = (self.lapseg, self.l["lap_entry"])
        over = {n: bytes(cpu.mem[n * 4:n * 4 + 4]) for n in self.under}
        for n, vector in self.under.items():            # RDCUDOS.SYS hooks after it has asked
            cpu.mem[n * 4:n * 4 + 4] = vector
        self.near(DOS_SEG, self.d["lap_join"])
        for n, vector in over.items():
            cpu.mem[n * 4:n * 4 + 4] = vector
        assert cpu.met in ((), (0,)), "the entry was met with interrupts on, or twice"
        assert cpu.iflag == 1 and cpu.df == 0, "the interrupt or direction flag"
        assert (cpu.s[DS], cpu.s[ES], cpu.s[SS], cpu.get(SP, 16)) == (DOS_SEG, 0x7777, 0x4000, 0x1000), "segments, stack"
        assert not cpu.kbc, "the keyboard controller was touched"
        return self.ptr(AUX), self.ptr(ROUTE), self.get("d", "lap_client")

    def entry(self, stack):
        """lap_entry alone, by a far call: AX, and every other register kept."""
        cpu = self.cpu
        cpu.iflag, cpu.df = 0, 1
        cpu.r[:] = [0x43210000 | 0x1111 * n for n in range(8)]
        cpu.r[AX] = 0xC1C1
        cpu.s[CS], cpu.s[DS], cpu.s[ES], cpu.s[SS] = self.lapseg, 0x7001, 0x7002, 0x4000
        cpu.r[SP], cpu.ip = 0x1000, self.l["lap_entry"]
        cpu.mem[0x40000:0x41000] = bytes([0xA5]) * 0x1000
        cpu.push(STOP[0], 16)
        cpu.push(STOP[1], 16)
        before = cpu.r[:]
        self.run()
        assert cpu.r[1:4] + cpu.r[5:] == before[1:4] + before[5:] and cpu.get(SP, 16) == 0x1000, "a register"
        assert (cpu.s[DS], cpu.s[ES]) == (0x7001, 0x7002), "a segment"
        assert (cpu.iflag, cpu.df) == (0, 1), "a flag"
        low = next(n for n in range(0x1000) if cpu.mem[0x40000 + n] != 0xA5)
        assert low == 0x1000 - stack, "%d bytes of stack" % (0x1000 - low)
        return cpu.get(AX, 16)

    def tick(self, ticks=1):
        """The built-in driver's part of a timer tick, the BIOS's count moved."""
        for _ in range(ticks):
            count = struct.unpack_from("<I", self.cpu.mem, 0x46C)[0]
            struct.pack_into("<I", self.cpu.mem, 0x46C, count + 1)
            self.put("l", "irq0_n", self.get("l", "irq0_n", 4) + 1, 4)
            self.cpu.iflag = 0
            self.near(self.lapseg, self.l["ux_tick"])

    def motion(self, dx, buttons=0, wheel=0):
        cb = self.at("l", "cb")
        struct.pack_into("<hhbB", self.cpu.mem, cb + 304, dx, 0, wheel, buttons)
        self.cpu.mem[cb + 311] |= 0x80

    def reports(self):
        """The reports waiting for RDCUDOS.SYS's image, oldest first: (dx, wheel, buttons)."""
        out, tail = [], self.ptr("TAIL")
        for n in range(self.ptr(COUNT)):
            raw = self.get("d", "ptr_res", 16, self.res[REPORTS] + 16 * ((tail + n) % 4)).to_bytes(16, "little")
            dx, _, _, _, wheel, buttons = struct.unpack_from("<hhHHbB", raw)
            out.append((dx, wheel, buttons))
        return out

    def flags(self):
        return self.get("l", "cb", 4, 12)

    def client(self):
        """A mouse driver has given the BIOS its handler and enabled the device."""
        self.packets = []

        def handler(cpu):
            sp = cpu.get(SP, 16)
            self.packets.append(tuple(cpu.mem[(cpu.s[SS] << 4) + sp + 4 + 2 * i] for i in (3, 2, 1)))
            cpu.ip = cpu.pop(16)
            cpu.s[CS] = cpu.pop(16)
        self.cpu.far = {CLIENT: handler}
        self.put("l", "cbx_fn", CLIENT[1], 2)
        self.put("l", "cbx_fn", CLIENT[0], 2, 2)
        self.put("l", "cb", self.flags() | CBF_AUXBIOS, 4, 12)
        # the far call into the client
        seg, off = CLIENT
        self.cpu.mem[(seg << 4) + off] = 0xF4
        step = self.cpu.step

        def stepping():
            if (self.cpu.s[CS], self.cpu.ip) in self.cpu.far:
                self.cpu.steps += 1
                self.cpu.far[self.cpu.s[CS], self.cpu.ip](self.cpu)
            else:
                step()
        self.cpu.step = stepping


def case_no_header(images):
    rig = Rig(images, linked=False)
    assert rig.join() == (0, 0, 0), "alone: its own routes"
    assert rig.get("d", "lap_seg", 2) == 0


def case_no_header_but_an_answer(images):
    rig = Rig(images, linked=False)
    rig.put("d", "lap_seen", 1)
    assert rig.join() == (2, 0, 0), "an INT 2Fh id answered for the driver: the port is not known to be free"


def case_endless_chain(images):
    rig = Rig(images, linked=False)
    rig.link(rig.con, CON)
    assert rig.join() == (0, 0, 0), "a PC without the driver loses its own routes"
    rig.put("d", "lap_seen", 1)
    assert rig.join() == (2, 0, 0), "a chain without an end, and the driver answers"


def case_dos_before_3_1(images):
    """DOS 3.0 and 2.x have another list: no walk, and nothing taken from the PC's mouse."""
    for version in (0x0300, 0x0214, 0x0309):
        rig = Rig(images)
        rig.pad()
        rig.put("d", "cb", version, 2, 8)
        assert rig.join() == (0, 0, 0), "a walk was made"
        assert rig.get("l", "ux_state") == 0
        rig.put("d", "lap_seen", 1)
        assert rig.join() == (2, 0, 0)


def case_long_chain(images):
    """The driver behind 200 other headers is found, and not one with half its name."""
    rig = Rig(images)
    at = rig.nul
    for n in range(200):
        seg = 0x5000 + 2 * n
        rig.link(at, (seg, 0))
        at = seg << 4
        rig.cpu.mem[at + 10:at + 18] = b"RDCUXXXX"
    rig.link(at, (rig.lapseg, 0))
    rig.pad()
    assert rig.join() == (1, 1, 0)


def case_unknown_mark(images):
    rig = Rig(images)
    rig.pad()
    rig.cpu.mem[(rig.lapseg << 4) + 21] = ord("2")
    assert rig.join() == (2, 0, 0), "a mark this driver does not know"
    assert rig.get("l", "ux_state") == 0, "it was called"


def case_answers(images):
    for lapseg in (LAP_LOW, LAP_HIGH):
        for name, pad, core, state, ae, a7, answer, joined in (
                ("the pad is ours", 1, 1, 0, 0, 0, 1, 1),
                ("... within a second of a trip", 1, 1, 0x02, 0, 0, 1, 1),
                ("... with an AEh owed", 1, 1, 0, 1, 0, 1, 1),
                ("a plain mouse", 0, 1, 0, 0, 0, 0, 2),
                ("stood down", 1, 1, KB_STOOD, 0, 0, 2, 2),
                ("a failed start, the port off", 0, 0, KB_CLOSED | KB_SHUT, 0, 0, 2, 2),
                ("a failed start, AEh owed", 0, 0, KB_CLOSED, 1, 0, 2, 2),
                ("a failed start, A7h written and not taken", 0, 0, KB_CLOSED, 0, 2, 2, 2),
                ("a failed start, all paid", 0, 0, KB_CLOSED, 0, 0, 0, 2)):
            rig = Rig(images, lapseg)
            for field, value in (("cbx_mode", pad), ("core_ok", core), ("kb_state", state), ("kb_ae", ae), ("kb_a7", a7)):
                rig.put("l", field, value)
            assert rig.join() == (answer, answer & 1, 0), name
            assert rig.get("l", "ux_state") == joined, name + ": the state"
            assert rig.get("l", "ux_peer") == 0xC1 and rig.get("d", "lap_seg", 2) == lapseg, name
            assert bool(rig.flags() & 0x01000000) == (answer != 1), name + ": the port may be taken later"
            assert rig.get("l", "ux_seg", 2) == (DOS_SEG if answer == 1 else 0xFFFF), name + ": the segment"


def mouse33(rig, first=0x90):
    """A DOS mouse driver's INT 33h."""
    rig.cpu.mem[0x9100] = first
    struct.pack_into("<HH", rig.cpu.mem, 0x33 * 4, 0x0100, 0x0900)


def case_entry_keeps_registers(images):
    for lapseg in (LAP_LOW, LAP_HIGH):
        rig = Rig(images, lapseg)
        assert rig.entry(12) == 0
        rig.pad()
        assert rig.entry(18) == 1
        rig.client()
        assert rig.entry(18) == 1
        mouse33(rig)
        assert rig.entry(18) == 0x101


def case_mouse_driver_between(images):
    rig = Rig(images)
    rig.pad()
    rig.client()
    assert rig.join() == (1, 1, 0), "a client of the BIOS alone leaves the PC without INT 33h"
    for first, given in ((0xCF, 0), (0x90, 1)):
        rig = Rig(images)
        rig.pad()
        rig.client()
        mouse33(rig, first)
        assert rig.join() == (1, 1, given), "INT 33h is left to the mouse driver, not to an IRET"
    rig = Rig(images)
    rig.client()
    assert rig.join() == (0, 0, 0), "without the pad INT 33h stays as it was"


def case_reports(images):
    """Motion, buttons and wheel reach the shell's ring; the source has the flags it may have."""
    for lapseg in (LAP_LOW, LAP_HIGH):
        for name, pad, state, flags in (("the pad", 1, 0, 5), ("I2C beside a plain mouse", 0, 0, 4),
                                        ("I2C with the port shut", 0, KB_SHUT, 4)):
            rig = Rig(images, lapseg)
            rig.put("l", "cbx_mode", pad)
            rig.put("l", "kb_state", state)
            rig.join()
            rig.motion(7, 1, -1)
            rig.tick()
            assert rig.get("l", "ux_token", 4) != 0, name + ": no registration"
            assert slot_flags(rig) == flags, name + ": the source's flags"
            assert rig.reports()[-1] == (7, -1, 1), "%s: %r" % (name, rig.reports())
            assert not rig.cpu.mem[rig.at("l", "cb") + 311] & 0x80, "the mailbox is free again"


def slot_flags(rig):
    text = (ROOT / "src/dos/rdcuptr.inc").read_text(encoding="ascii")
    return rig.ptr("SLOT", 1, int(re.search(r"^RDCU_PTR_SLOT_FLAGS\s+equ\s+(\d+)", text, re.M)[1]))


def case_no_id_no_calls(images):
    rig = Rig(images)
    rig.pad()
    rig.put("d", "mx_id", 0)
    assert rig.join() == (1, 1, 0)
    rig.cpu.traps[BIOS, 0x2F] = lambda c: (_ for _ in ()).throw(AssertionError("INT 2Fh was called"))
    rig.motion(3)
    rig.tick(3)


def case_buttons_go_when_the_image_is_out_of_reach(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.motion(1, 1)
    rig.tick()
    rig.put("l", "missing", 1)
    rig.put("l", "kb_state", KB_STOOD)
    rig.tick()
    assert rig.reports()[-1][2] == 0, "a button stays down"


def case_irq12_and_int15(images):
    """With the pad here, IRQ 12 goes down to its reader and RDCUDOS.SYS answers no C2h."""
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.near(rig.lapseg, rig.l["irq12_route"])
    assert rig.cpu.cf == 0, "the walk does not reach the reader through RDCUDOS.SYS"
    rig.near(rig.lapseg, rig.l["live_routes"])
    assert rig.cpu.cf == 0, "INT 15h through RDCUDOS.SYS"
    rig.near(DOS_SEG, soft(rig, 0x74))
    assert 0x74 not in rig.bios, "IRQ 12 without a byte reached the BIOS"
    rig.bios.clear()
    rig.cpu.r[AX], rig.cpu.r[BX] = 0xC200, 0x0100
    rig.near(DOS_SEG, soft(rig, 0x15))
    assert rig.bios == [0x15] and rig.flags() & CBF_AUXBIOS, "the enable is this driver's and the BIOS's"
    for iflag in (0, 1):
        rig.cpu.r[AX], rig.cpu.iflag, rig.cpu.cf = 0xC206, iflag, 1
        rig.near(DOS_SEG, soft(rig, 0x15))
        assert (rig.cpu.iflag, rig.cpu.cf) == (iflag, 0), "the caller's interrupt flag, or the result"
    assert not rig.get("d", "cb", 2, 12) & CBF_AUXBIOS, "RDCUDOS.SYS took the client"
    rig = Rig(images)                   # another program's IRQ 12 handler: not accepted
    rig.near(rig.lapseg, rig.l["irq12_route"])
    assert rig.cpu.cf == 1, "an unknown handler was taken for the reader"


def soft(rig, number_):
    """An INT and a near return, in free memory of the shell's segment."""
    at = 0xFFF8
    rig.cpu.mem[(DOS_SEG << 4) + at:(DOS_SEG << 4) + at + 3] = bytes((0xCD, number_, 0xC3))
    return at


def case_relay(images):
    """A USB mouse reaches a client of the BIOS's calls through this driver, once, and a
    button held goes up when the client's relay ends."""
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.put("l", "aq_cbgen", 1)
    rig.tick(3)
    assert rig.ptr(ROUTE) == 3, "no relay"
    rig.packets.clear()
    head = rig.get("d", "c2_head")
    rig.put("d", "c2q", 0x05 << 8 | 0x09, 4, 4 * head)
    rig.put("d", "c2_head", (head + 1) % 8)
    rig.tick(2)
    assert rig.packets == [(0x09, 5, 0)], rig.packets
    assert not rig.reports(), "the same motion in the mailbox"
    rig.put("l", "aq_cbgen", 2)
    rig.tick(2)
    assert rig.get("l", "ux_held") == 0
    # and without the pad's port there is no relay: RDCUDOS.SYS serves the client itself
    rig = Rig(images)
    rig.join()
    rig.client()
    rig.tick(3)
    assert rig.ptr(ROUTE) == 0 and not rig.packets


def relayed(rig, status=0x09, x=5):
    """A packet of the USB mouse in the relay's ring, as the image puts it there."""
    head = rig.get("d", "c2_head")
    rig.put("d", "c2q", x << 8 | status, 4, 4 * head)
    rig.put("d", "c2_head", (head + 1) % 8)


def above(rig, header):
    """A program's INT 74h handler over all: with the sharing header and passing on, or one
    that reads port 60h."""
    seg, below = 0x0900, bytes(rig.cpu.mem[0x74 * 4:0x74 * 4 + 4])
    code = b"\xEB\x10" + below + b"KB" + bytes(10) + b"\x2E\xFF\x2E\x02\x00" if header else b"\x90\xE4\x60\xCF"
    rig.cpu.mem[seg << 4:(seg << 4) + len(code)] = code
    struct.pack_into("<HH", rig.cpu.mem, 0x74 * 4, 0, seg)


def case_relay_under_another_handler(images):
    """No INT 74h goes into a handler that says nothing of where it leads, key or no key: it
    may read port 60h. And INT 33h keeps the pointer there. A sharing header is followed."""
    for header in (False, True):
        rig = Rig(images)
        rig.pad()
        rig.join()
        rig.client()
        above(rig, header)
        for status in (0x1C, 0x1D):
            rig.cpu.status = status
            rig.tick(3)
            if header:
                relayed(rig)
                rig.tick(2)
                assert (0x09, 5, 0) in rig.packets
            else:
                assert rig.ptr(ROUTE) == 1, "a relay whose packets cannot be delivered"
            assert (0x60, False) not in rig.cpu.kbc, "a key was at risk"


def case_a_handler_between_the_drivers(images):
    """A mouse driver loaded between the two has IRQ 12: RDCUDOS.SYS chains to it, not to us."""
    rig = Rig(images)
    rig.pad()
    rig.client()
    code = bytes((0x90, 0xE4, 0x60, 0xCF))              # it reads port 60h and passes nothing on
    rig.cpu.mem[0x9000:0x9000 + 4] = code
    rig.under[0x74] = struct.pack("<HH", 0, 0x900)
    rig.put("d", "old74", 0, 2)
    rig.put("d", "old74", 0x900, 2, 2)
    mouse33(rig)
    assert rig.join() == (1, 1, 1)
    assert rig.get("l", "ux_seg", 2) == 0xFFFF
    assert rig.get("l", "ux_seg15", 2) == DOS_SEG, "INT 15h, which nobody else has, is not believed"
    rig.near(rig.lapseg, rig.l["irq12_route"])
    assert rig.cpu.cf == 1, "the route is believed"
    rig.cpu.status = 0x1D
    rig.tick(3)
    relayed(rig)
    rig.tick(3)
    assert (0x60, False) not in rig.cpu.kbc and not rig.packets, "a key was at risk"


def case_client_leaves_after_a_stand_down(images):
    """No packet goes to a handler that a program has taken back."""
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(3)
    rig.put("l", "kb_state", KB_STOOD | 0x04)
    rig.cpu.r[AX], rig.cpu.r[BX] = 0xC200, 0x0000
    rig.near(DOS_SEG, soft(rig, 0x15))
    assert not rig.flags() & CBF_AUXBIOS, "the disable was not seen"
    rig.packets.clear()
    relayed(rig)
    rig.tick(3)
    assert not rig.packets, "a packet to a handler switched off"


def case_relay_start_refused_for_a_while(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.put("d", "ptr_res", 4, 1, rig.res["ROUTE"])     # a Windows reader: START is busy
    rig.tick(5)
    rig.put("d", "ptr_res", 1, 1, rig.res["ROUTE"])
    rig.tick(3)
    assert rig.ptr(ROUTE) == 3, "the relay does not begin any more"


def case_an_old_packet_is_not_delivered_while_the_core_is_busy(images):
    rig = joined_pad(images)
    rig.tick(3)
    relayed(rig)
    rig.cpu.status = 0x1D                       # a key waits: the packet is read and kept
    rig.tick(1)
    assert rig.get("l", "ux_have")
    rig.put("l", "busy", 1)
    rig.tick(12)
    rig.cpu.status = 0x1C
    rig.tick(1)
    assert (0x09, 5, 0) not in rig.packets, "an old button press"


def case_an_old_packet_is_dropped(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(3)
    rig.packets.clear()
    rig.put("l", "bios_irq_depth", 1)                   # nothing can be delivered
    relayed(rig)
    rig.tick(12)
    rig.put("l", "bios_irq_depth", 0)
    rig.tick(4)
    assert (0x09, 5, 0) not in rig.packets, "a press half a second old"
    relayed(rig, 0x08, 6)
    rig.tick(3)
    assert (0x08, 6, 0) in rig.packets, "nothing comes after it"


def case_windows_reader_before_a_dos_client(images):
    for standard in (0x00020000, 0):            # standard mode, real mode
        rig = Rig(images)
        rig.pad()
        rig.join()
        rig.client()
        rig.put("l", "cb", rig.flags() | standard, 4, 12)
        rig.put("d", "ptr_res", 4, 1, rig.res["ROUTE"])
        rig.tick(2)
        rig.motion(6)
        rig.tick(2)
        assert (6, 0, 0) in rig.reports(), "the pad does not reach Windows' mouse driver"


def case_no_key_during_a_pointing_call(images):
    """While the BIOS talks to the pad, neither of the USB driver's drains writes a key byte."""
    for pad, state in ((1, 0), (0, KB_SHUT)):
        rig = Rig(images)
        rig.put("l", "cbx_mode", pad)
        rig.put("l", "kb_state", state)
        rig.join()
        held = []
        rig.cpu.traps[BIOS, 0x15] = lambda c: (held.append(rig.get("d", "kbc_hold")), setattr(c, "cf", 1))
        rig.cpu.r[AX], rig.cpu.r[BX] = 0xC200, 0x0000
        rig.near(DOS_SEG, soft(rig, 0x15))
        assert held == [1] and rig.get("d", "kbc_hold") == 0, held
        assert rig.cpu.cf == 1, "the BIOS's answer is lost"


def case_no_relay_without_usb_packets(images):
    """/NOKBC or /NOHID on the USB driver's line: a relay would only show a button held."""
    rig = Rig(images)
    rig.put("d", "c2_on", 0)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(5)
    assert rig.ptr(ROUTE) == 1 and not rig.packets


def case_relay_while_the_bios_reads_the_pad(images):
    """The pad a plain mouse again, for Windows' own driver or another handler: the USB mouse
    goes on beside it."""
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(3)
    rig.put("l", "cbx_mode", 0)
    rig.tick(3)
    assert rig.ptr(ROUTE) == 3, "the relay ends"
    relayed(rig)
    rig.tick(2)
    assert (0x09, 5, 0) in rig.packets


def case_only_int15_hooked_between(images):
    """A program between the two that has INT 15h alone: IRQ 12 is still known to come here."""
    rig = Rig(images)
    rig.pad()
    rig.under[0x15] = struct.pack("<HH", 0, 0x900)
    rig.join()
    assert rig.get("l", "ux_seg", 2) == DOS_SEG and rig.get("l", "ux_seg15", 2) == 0xFFFF
    rig.near(rig.lapseg, rig.l["irq12_route"])
    assert rig.cpu.cf == 0, "the pad's bytes would go to the BIOS"


def case_a_new_client_has_no_old_button(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(3)
    relayed(rig)
    rig.tick(2)
    assert rig.get("l", "ux_held") == 1
    rig.cpu.r[AX], rig.cpu.r[BX] = 0xC207, 0x0010
    rig.cpu.s[ES] = 0x0800
    rig.near(DOS_SEG, soft(rig, 0x15))
    assert rig.get("l", "ux_held") == 0, "the new handler is told of a button pressed for the old"


def case_int33_taken_by_another_driver(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    for vector, own in (((self_int33(rig), DOS_SEG), True), ((0x10, 0x0A00), False)):
        struct.pack_into("<HH", rig.cpu.mem, 0x33 * 4, *vector)
        rig.near(rig.lapseg, rig.l["publish_routes"])
        assert bool(rig.flags() & 0x04000000) == own, "whose INT 33h is"


def self_int33(rig):
    return rig.d["int33"]


def case_relay_after_a_new_token(images):
    """APM, or Windows refused: RDCUDOS.SYS drops the source, and the relay comes back."""
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(2)
    for turn in range(3):
        rig.near(DOS_SEG, rig.d["ptr_stop"])
        assert rig.ptr(ROUTE) == 1
        rig.tick(12)                            # the renewal, every nine ticks, finds it gone
        assert rig.ptr(ROUTE) == 3, "no relay after a new token"
        rig.packets.clear()
        relayed(rig)
        rig.tick(2)
        assert (0x09, 5, 0) in rig.packets


def case_native_button_let_go_at_a_client(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.tick(3)
    rig.put("l", "aq_delivered", 1)
    rig.put("l", "missing", 1)
    rig.put("l", "kb_state", KB_STOOD)
    rig.packets.clear()
    rig.tick(2)
    assert (0x08, 0, 0) in rig.packets, "the client still has the button down"


def case_native_button_let_go_without_a_mailbox(images):
    """Alone, or beside a USB driver without a multiplex id: the client is let go all the same."""
    for joined in (False, True):
        rig = Rig(images)
        rig.pad()
        if joined:
            rig.join()
            rig.put("l", "ux_peer", 0)
        else:
            rig.cpu.mem[0x1D0:0x1D4] = rig.under[0x74]
        rig.client()
        rig.tick(2)
        assert not rig.packets
        rig.put("l", "aq_delivered", 1)
        rig.tick(2)
        assert not rig.packets, "let go with the image at work"
        rig.put("l", "missing", 1)
        rig.put("l", "kb_state", KB_STOOD)
        rig.tick(3)
        assert rig.packets == [(0x08, 0, 0)], rig.packets


def case_watch_after_a_start_that_never_opened_the_port(images):
    """RDCUDOS.SYS leaves the pad's bytes alone then: one that nobody reads is the watch's."""
    rig = Rig(images)
    for field, value in (("core_ok", 0), ("kb_state", 0), ("kb_ae", 1), ("kb_flags", 0x10)):
        rig.put("l", field, value)
    assert rig.join() == (2, 0, 0)
    rig.put("l", "kb_ae", 0)                    # paid since
    rig.cpu.status, rig.cpu.once = 0x3D, True
    for _ in range(12):
        cp(rig, "kbw_tick")
    assert (0x60, False) in rig.cpu.kbc, "the byte blocks the keyboard"


def case_status_shows_the_usb_buttons(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    for held, native, shown in ((1, 0, 4), (2, 0, 1), (0, 1, 4), (0, 2, 1), (1, 2, 5), (0, 0, 0)):
        rig.put("l", "ux_held", held)
        rig.put("l", "aq_delivered", native)
        rig.cpu.r[AX], rig.cpu.r[BX] = 0xC206, 0x0000
        rig.near(DOS_SEG, soft(rig, 0x15))
        assert rig.cpu.get(BX, 16) & 5 == shown, "function 06h does not show the buttons"


def case_windows_reader(images):
    """Windows' standard mode: the core is told of a mouse driver that reads RDCUDOS.SYS's
    mailbox, and only then keeps the pad."""
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.tick(2)
    assert not rig.flags() & 0x02000000
    rig.put("l", "cb", rig.flags() | 0x00020000, 4, 12)
    rig.tick(2)
    assert not rig.flags() & 0x02000000, "Windows' own mouse driver was taken for a reader"
    rig.put("d", "ptr_res", 4, 1, rig.res["ROUTE"])
    rig.tick(2)
    assert rig.flags() & 0x02000000, "the reader is not seen"
    rig.put("d", "ptr_res", 1, 1, rig.res["ROUTE"])
    rig.tick(2)
    assert not rig.flags() & 0x02000000, "the reader's end is not seen"


def case_high_memory_only_the_drivers(images):
    """A pointer into the driver's segment past its resident part is refused, loaded high."""
    rig = Rig(images, LAP_HIGH)
    rig.pad()
    rig.join()
    end = rig.get("l", "hdr_end", 2)
    for offset, good in ((end - 32, True), (end - 31, False), (0xFFE0, False), (0x0100, True)):
        cpu = rig.cpu
        cpu.r[AX], cpu.r[BX], cpu.r[CX] = LAP_HIGH << 16 | offset, 0, 32
        cpu.r[BP] = 640 << 10
        rig.near(DOS_SEG, rig.d["ptr_span"])
        assert cpu.cf == (0 if good else 1), "offset %04X" % offset


def case_every_id_asked(images):
    """RDCULAP.SYS on a higher id than the first free one is seen, and the first is taken."""
    rig = Rig(images, linked=False)
    rig.put("d", "mx_id", 0)
    rig.put("l", "mplex", 0xC7)
    rig.cpu.mem[0x2F * 4:0x2F * 4 + 4] = struct.pack("<HH", rig.l["int2f"], rig.lapseg)
    rig.near(DOS_SEG, rig.d["rdcu_mx_find"])
    assert rig.get("d", "mx_id") == 0xC0 and rig.get("d", "lap_seen") == 1
    assert rig.join() == (2, 0, 0)


def case_usb_driver_first(images):
    """Loaded after RDCUDOS.SYS: the scan refuses, says which refusal it is, and nothing has
    touched the controller."""
    rig = Rig(images)
    rig.put("d", "old2f", 0x2F, 2)
    rig.put("d", "old2f", BIOS, 2, 2)
    rig.cpu.kbc.clear()
    rig.near(rig.lapseg, rig.l["scan_residents"])
    assert rig.cpu.cf == 1 and rig.get("l", "usb_first") == 1 and not rig.cpu.kbc
    rig.cpu.mem[0x2F * 4:0x2F * 4 + 4] = struct.pack("<HH", 0x2F, BIOS)
    rig.put("l", "usb_first", 0)
    rig.near(rig.lapseg, rig.l["scan_residents"])
    assert rig.cpu.cf == 0 and rig.get("l", "usb_first") == 0, "alone it is not refused"


def case_not_joined(images):
    rig = Rig(images)
    rig.pad()
    rig.motion(4)
    rig.tick(2)
    assert rig.ptr(COUNT) == 0 and rig.get("l", "ux_token", 4) == 0, "it speaks without having been asked"


EATS = b"\x50\x90\xE4\x60\xB0\x20\xE6\xA0\xE6\x20\x58\xCF"          # it reads port 60h, passes nothing on


def passing(rig, after=True):
    """A program's INT 74h handler that says nothing of itself: it calls the one before it and
    then does its own work, a mark here."""
    seg, below = 0x0900, bytes(rig.cpu.mem[0x74 * 4:0x74 * 4 + 4])
    code = b"\x9C\x2E\xFF\x1E\x10\x00\x2E\xFE\x06\x14\x00\xCF" + bytes(4) + below + b"\0"
    rig.cpu.mem[seg << 4:(seg << 4) + len(code)] = code
    struct.pack_into("<HH", rig.cpu.mem, 0x74 * 4, 0, seg)
    return lambda: rig.cpu.mem[(seg << 4) + 20]


def eating(rig, seg=0x0A00):
    rig.cpu.mem[seg << 4:(seg << 4) + len(EATS)] = EATS
    struct.pack_into("<HH", rig.cpu.mem, 0x74 * 4, 0, seg)


def joined_pad(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    return rig


def irq12(rig, byte=None):
    """IRQ 12, with a byte of the pad or with none waiting."""
    rig.cpu.status, rig.cpu.data = (0x1C, 0) if byte is None else (0x3D, byte)
    rig.cpu.kbc.clear()
    rig.put("l", "busy", 1)                     # no call into the image
    rig.near(DOS_SEG, soft(rig, 0x74))
    rig.put("l", "busy", 0)
    rig.cpu.status = 0x1C


def cp(rig, name):
    rig.cpu.iflag = 0
    rig.near(rig.lapseg, rig.l[name])


def ticks(rig, count):
    for _ in range(count):
        cp(rig, "cp_tick")


def known(rig):
    cp(rig, "irq12_route")
    return not rig.cpu.cf


def chain(rig):
    cp(rig, "publish_routes")
    return rig.get("l", "aq_chain")


def ask(rig):
    """The core's word that the pad may be asked; what is written to the controller."""
    rig.put("l", "aq_ask", 1)
    rig.cpu.sent.clear()
    cp(rig, "cp_after")
    assert not rig.get("l", "aq_ask")
    return rig.cpu.sent


def case_touch_proves(images):
    """A byte of the pad that comes through an unknown handler proves the way: it is read here,
    and the USB mouse is relayed down the same way, the handler's own work after it done."""
    rig = joined_pad(images)
    mark = passing(rig)
    ticks(rig, 1)
    assert not known(rig) and chain(rig) == 1
    irq12(rig)
    rig.put("l", "kb_flags", 0)                 # nor where the watch does not end it itself
    irq12(rig)
    rig.put("l", "kb_flags", 0x08)
    rig.bios.clear()
    assert not known(rig), "an IRQ 12 without a byte proves nothing"
    irq12(rig, 0x80)
    assert known(rig) and chain(rig) == 0 and rig.get("l", "cbx_head") == 1, "the first byte"
    assert 0x74 not in rig.bios, "the BIOS had a byte of the pad's protocol"
    rig.tick(3)
    assert rig.ptr(ROUTE) == 3, "no relay"
    done = mark()
    relayed(rig)
    rig.tick(2)
    assert (0x09, 5, 0) in rig.packets and mark() > done


def case_question(images):
    """The pad is asked once, by F4h, and the answer is nobody's packet byte."""
    rig = joined_pad(images)
    mark = passing(rig)
    ticks(rig, 3)
    assert ask(rig) == [(0x64, 0xD4), (0x60, 0xF4)], rig.cpu.sent
    assert chain(rig) == 2 and not known(rig), "used before the answer"
    assert ask(rig) == [], "asked twice"
    irq12(rig, 0xFA)
    assert known(rig) and chain(rig) == 0 and mark() == 1
    assert rig.get("l", "cbx_head") == 0 and 0x74 not in rig.bios and not rig.get("l", "aq_loss"), "the answer was kept"
    ticks(rig, 20)
    assert known(rig) and ask(rig) == [], "asked again"


def case_no_answer(images):
    """A handler that keeps the bytes: known half a second after the question, said to the
    core, and no software INT 74h ever goes there."""
    rig = joined_pad(images)
    eating(rig)
    ticks(rig, 3)
    assert ask(rig)
    irq12(rig, 0xFA)
    ticks(rig, 8)
    assert chain(rig) == 2
    ticks(rig, 1)
    assert chain(rig) == 3 and not known(rig)
    assert ask(rig) == [], "asked twice for one vector"
    rig.tick(3)
    assert rig.ptr(ROUTE) == 1, "a relay whose packets cannot be delivered"
    # another vector is asked again, and the old one too when it comes back
    old = bytes(rig.cpu.mem[0x1D0:0x1D4])
    eating(rig, 0x0B00)
    ticks(rig, 1)
    assert chain(rig) == 1
    rig.cpu.mem[0x1D0:0x1D4] = old
    ticks(rig, 1)
    assert chain(rig) == 1 and ask(rig)


def case_not_asked(images):
    """Where the pad is at work, a byte waits, IRQ 12 is masked, or the port is not ours."""
    for name, change in (
            ("a byte a tick ago", lambda r: (r.put("l", "kb_taken_n", 9), ticks(r, 1))),
            ("a key waits", lambda r: setattr(r.cpu, "status", 0x1D)),
            ("a byte of the pad waits", lambda r: setattr(r.cpu, "status", 0x3D)),
            ("the controller is busy", lambda r: setattr(r.cpu, "status", 0x1E)),
            ("IRQ 12 masked", lambda r: r.cpu.pic_mask.__setitem__(0xA1, 0x10)),
            ("the second controller masked", lambda r: r.cpu.pic_mask.__setitem__(0x21, 0x04)),
            ("a trip", lambda r: r.put("l", "kb_state", 0x02)),
            ("stood down", lambda r: r.put("l", "kb_state", KB_STOOD)),
            ("closed", lambda r: r.put("l", "kb_state", KB_CLOSED)),
            ("packets on their way", lambda r: r.put("l", "auxdeliv", 1))):
        rig = joined_pad(images)
        passing(rig)
        ticks(rig, 3)
        change(rig)
        assert ask(rig) == [], name
        assert not rig.get("l", "cp_left"), name


def case_masked_while_asked(images):
    """IRQ 12 held off when the time is over: not the handler's fault."""
    rig = joined_pad(images)
    passing(rig)
    ticks(rig, 3)
    assert ask(rig)
    rig.cpu.pic_mask[0xA1] = 0x10
    ticks(rig, 9)
    assert chain(rig) == 1


def case_touch_with_the_question(images):
    """A packet that began with the question: none of its bytes is taken for the answer or
    decoded; the core is told of the loss."""
    rig = joined_pad(images)
    passing(rig)
    ticks(rig, 3)
    assert ask(rig)
    for byte in (0x80, 0xFA, 0x10, 0xFA):
        irq12(rig, byte)
    assert rig.get("l", "cbx_head") == 0 and rig.get("l", "aq_loss") == 2, "not counted as lost"
    assert chain(rig) == 2 and not known(rig), "used before the time is over"
    ticks(rig, 9)
    assert known(rig)
    irq12(rig, 0x80)
    assert 0x74 not in rig.bios


def case_proof_withdrawn(images):
    """The watch had to clear a byte; the vector changed; a handler no longer passes on."""
    rig = joined_pad(images)
    passing(rig)
    irq12(rig, 0x80)
    rig.put("l", "kb_state", 0x02)
    ticks(rig, 1)
    assert not known(rig), "after a trip"
    rig.put("l", "kb_state", 0)
    irq12(rig, 0x80)
    assert known(rig)
    old = bytes(rig.cpu.mem[0x1D0:0x1D4])
    eating(rig)
    assert not known(rig), "another vector"
    ticks(rig, 1)
    rig.cpu.mem[0x1D0:0x1D4] = old
    assert not known(rig), "the old vector is another program's by now"
    irq12(rig, 0x80)
    rig.tick(3)
    rig.cpu.mem[0x9000:0x9000 + len(EATS)] = EATS
    relayed(rig)
    rig.tick(3)
    assert not known(rig), "a packet that did not come through"


def case_no_software_interrupt_within_an_irq12(images):
    """A packet read while an IRQ 12 is handled goes at the next tick."""
    rig = joined_pad(images)
    mark = passing(rig)
    irq12(rig, 0x80)
    rig.tick(3)
    done = mark()
    relayed(rig)
    rig.put("l", "in_irq12", 1)
    rig.tick(2)
    assert mark() == done and (0x09, 5, 0) not in rig.packets
    rig.put("l", "in_irq12", 0)
    rig.tick(1)
    assert (0x09, 5, 0) in rig.packets
    # and the handler itself says so while its work goes on
    rig = joined_pad(images)
    met = []
    step = rig.cpu.step

    def stepping():
        if (rig.cpu.s[CS], rig.cpu.ip) == (rig.lapseg, rig.l["ux_tick"]):
            met.append(rig.get("l", "in_irq12"))
        step()
    rig.cpu.step = stepping
    rig.cpu.status, rig.cpu.data = 0x3D, 0x80
    rig.put("l", "indos_ptr", 0x0900, 2)
    rig.put("l", "indos_ptr", 0x0050, 2, 2)
    at = (rig.lapseg << 4) + rig.l["callcore"]
    rig.cpu.mem[at] = 0xC3                      # no call into the image
    rig.near(DOS_SEG, soft(rig, 0x74))
    assert met == [1] and not rig.get("l", "in_irq12"), met


def case_interrupt_left_by_the_watch(images):
    """The watch read a byte, or the driver stood down: the IRQ 12 left latched is ended by
    this driver, not by the handler above, which would read a key."""
    for state, wanted in ((0x02, True), (KB_STOOD, True), (KB_STOOD | 0x04, False), (0, False)):
        rig = joined_pad(images)
        eating(rig)
        ticks(rig, 1)
        rig.put("l", "kb_state", state)
        met, step = [], rig.cpu.step

        def stepping():
            if rig.cpu.iflag:
                met.append(bytes(rig.cpu.mem[0x1D0:0x1D4]))
            step()
        rig.cpu.step = stepping
        ticks(rig, 1)
        assert bool(met) == wanted, "state %02X" % state
        assert set(met) <= {struct.pack("<HH", rig.l["int74"], rig.lapseg)}


def case_no_byte_goes_missing_in_the_way(images):
    """With a key waiting no INT 74h is made; the packet goes later."""
    rig = joined_pad(images)
    mark = passing(rig)
    irq12(rig, 0x80)
    rig.tick(3)
    done = mark()
    relayed(rig)
    rig.cpu.status = 0x1D
    rig.tick(3)
    assert mark() == done and (0x09, 5, 0) not in rig.packets
    rig.cpu.status = 0x1C
    rig.tick(2)
    assert (0x09, 5, 0) in rig.packets


def case_pad_packets_down_a_proved_way(images):
    """The pad's packets of a poll reach the client inside the other handler, whose own work
    after them moves its pointer; directly where the way is seen."""
    for proved in (True, False):
        rig = joined_pad(images)
        mark = passing(rig) if proved else lambda: 0
        if proved:
            irq12(rig, 0x80)
        done = mark()
        rig.put("l", "cbx_pk", 0x000709, 4)
        rig.put("l", "cbx_ph", 1)
        rig.packets.clear()
        cp(rig, "cp_deliver")
        assert rig.packets == [(9, 7, 0)], rig.packets
        assert mark() == done + proved and not rig.get("l", "auxdeliv") and not rig.get("l", "ux_synth")
        assert not rig.cpu.pic_mask.get(0xA1, 0) & 0x10, "IRQ 12 left masked"


def case_settle(images):
    """A BIOS call of a program ends an open question: with its answer, or in 25 ms."""
    for waiting in (False, True):
        rig = joined_pad(images)
        eating(rig)
        ticks(rig, 3)
        assert ask(rig)
        rig.cpu.status, rig.cpu.data = (0x3D, 0xFA) if waiting else (0x1C, 0)
        rig.cpu.kbc.clear()
        rig.cpu.r[AX], rig.cpu.r[BX] = 0xC200, 0x0100
        rig.cpu.once, drained, step = True, [], rig.cpu.step

        def stepping():
            if rig.cpu.iflag and rig.get("l", "cp_window"):
                drained.append(bytes(rig.cpu.mem[0x1D0:0x1D4]))
            step()
        rig.cpu.step = stepping
        rig.near(DOS_SEG, soft(rig, 0x15))
        rig.cpu.once, rig.cpu.step = False, step
        assert rig.bios[-1] == 0x15 and not rig.get("l", "cp_left")
        assert ((0x60, False) in rig.cpu.kbc) == waiting, "the answer is left for the program's own command"
        assert not waiting or drained[0] == struct.pack("<HH", rig.l["int74"], rig.lapseg), "its interrupt is left latched"
        assert chain(rig) == 1


def starting(rig, answers, timer=True):
    """1605h's wait for the proof, each poll a tick; the pad's answer comes, or does not."""
    polls = []
    step = rig.cpu.step

    def stepping():
        if (rig.cpu.s[CS], rig.cpu.ip) == (rig.lapseg, rig.l["do_poll"]):
            rig.cpu.ip = rig.cpu.pop(16)
            polls.append(1)
            kept = rig.cpu.r[:], rig.cpu.s[:], rig.cpu.ip, rig.cpu.iflag, rig.cpu.limit
            rig.cpu.count -= 60000              # nearly a tick by the timer chip
            rig.cpu.step = step
            if timer:
                rig.put("l", "irq0_n", rig.get("l", "irq0_n", 4) + 1, 4)
                ticks(rig, 1)
            sent = ask(rig) if rig.get("l", "cp_state") == 0 else []
            if sent and answers:
                irq12(rig, 0xFA)
            rig.cpu.step = stepping
            rig.cpu.r[:], rig.cpu.s[:], rig.cpu.ip, rig.cpu.iflag, rig.cpu.limit = kept
            return
        step()
    rig.cpu.step = stepping
    cp(rig, "cp_prove")
    rig.cpu.step = step
    return len(polls)


def case_windows_right_after_a_mouse_driver(images):
    """Windows' start waits for the proof, half a second and not for ever; what was known then
    holds for the handler Windows' standard mode puts over all, once."""
    rig = joined_pad(images)
    passing(rig)
    assert 1 <= starting(rig, True) <= 6 and known(rig)
    rig.put("l", "cb", rig.flags() | 0x00020000, 4, 12)
    passing(rig)
    struct.pack_into("<HH", rig.cpu.mem, 0x1D0, 0x10, 0x08FF)           # the same code, another vector
    ticks(rig, 1)
    assert known(rig), "the USB mouse is dead until the pad is touched"
    struct.pack_into("<HH", rig.cpu.mem, 0x1D0, 0x20, 0x08FE)
    ticks(rig, 1)
    assert not known(rig), "believed twice"
    rig = joined_pad(images)
    eating(rig)
    assert 9 <= starting(rig, False) <= 42 and not known(rig)
    rig.put("l", "cb", rig.flags() | 0x00020000, 4, 12)
    eating(rig, 0x0B00)
    ticks(rig, 1)
    assert not known(rig), "nothing was known"
    rig = joined_pad(images)                    # IRQ 0 masked: no tick, and an end all the same
    eating(rig)
    assert starting(rig, False, False) < 60
    rig = joined_pad(images)                    # the way is seen: no wait at all
    assert starting(rig, True) == 0


def case_latched_interrupt(images):
    """After the core has made the pad a mouse, an IRQ 12 left over does not reach a handler
    that reads port 60h whatever is there."""
    for waiting in (False, True):
        rig = joined_pad(images)
        eating(rig)
        ticks(rig, 3)
        assert ask(rig)
        ticks(rig, 9)
        vector = bytes(rig.cpu.mem[0x1D0:0x1D4])
        rig.put("l", "cp_had", 1)
        rig.put("l", "cbx_mode", 0)
        rig.cpu.status = 0x3D if waiting else 0x1D
        met = []
        step = rig.cpu.step

        def stepping():
            if rig.cpu.iflag and not met:
                met.append(bytes(rig.cpu.mem[0x1D0:0x1D4]))
                rig.cpu.push(0x202, 16)
                rig.cpu.push(rig.cpu.s[CS], 16)
                rig.cpu.push(rig.cpu.ip, 16)
                rig.cpu.iflag = 0
                rig.cpu.ip, rig.cpu.s[CS] = struct.unpack("<HH", met[0])
            step()
        rig.cpu.step = stepping
        rig.cpu.kbc.clear()
        cp(rig, "cp_after")
        rig.cpu.step = step
        assert met == ([] if waiting else [struct.pack("<HH", rig.l["int74"], rig.lapseg)]), met
        assert (0x60, False) not in rig.cpu.kbc, "a key was taken"
        assert bytes(rig.cpu.mem[0x1D0:0x1D4]) == vector and not rig.get("l", "cp_window")
        assert chain(rig) == 3


def case_latched_interrupt_of_a_stand_down(images):
    """The watch reads the last byte itself and stands down for good: the handlers are passed
    to at once, and the interrupt of that byte is still ended at this driver's own."""
    rig = joined_pad(images)
    eating(rig)
    rig.put("l", "kb_age2", 0, 2)               # the third time within a minute
    rig.cpu.status, rig.cpu.once = 0x3D, True
    mask, met, step = rig.cpu.pic_mask, [], rig.cpu.step
    mask.update({0x21: 0x04, 0xA1: 0x13})       # the line between the controllers masked too

    def stepping():
        """IRQ 12 is asked for until it is taken; both masks have to let it through."""
        rig.cpu.pic_isr[0xA0] = 0 if met else 0x10
        if rig.cpu.iflag and not met and not mask[0x21] & 4 and not mask[0xA1] & 0x10:
            met.append(bytes(rig.cpu.mem[0x1D0:0x1D4]))
            assert mask[0xA1] == 0x03, "another line is let through"
            mask[0xA1] |= 0x20                  # a handler let in with it masks its own line
            rig.cpu.push(0x202, 16)
            rig.cpu.push(rig.cpu.s[CS], 16)
            rig.cpu.push(rig.cpu.ip, 16)
            rig.cpu.iflag = 0
            rig.cpu.ip, rig.cpu.s[CS] = struct.unpack("<HH", met[0])
            rig.cpu.io_accesses.clear()
        step()
    rig.cpu.step = stepping
    for _ in range(12):
        cp(rig, "kbw_tick")
        cp(rig, "cp_tick")
    assert rig.get("l", "kb_state") & 5 == 5, "not stood down"
    assert met == [struct.pack("<HH", rig.l["int74"], rig.lapseg)], "the interrupt is left to another handler"
    assert 0x20 in rig.cpu.io_accesses, "the interrupt is not ended"
    assert (mask[0x21], mask[0xA1]) == (0x04, 0x33) and not rig.get("l", "kb_latch"), "the masks"


def case_interrupt_not_taken_yet(images):
    """An IRQ 12 that did not come within the window stays this driver's to end."""
    for mask in (0x00, 0x10):
        rig = joined_pad(images)
        rig.cpu.pic_mask[0xA1] = mask | 1
        rig.put("l", "kb_latch", 1)
        rig.cpu.pic_isr[0xA0] = 0x10
        for _ in range(3):
            cp(rig, "cp_tick")
            assert rig.get("l", "kb_latch"), "given up"
            assert rig.cpu.pic_mask[0xA1] == mask | 1, "the mask is not as it was"
        rig.cpu.pic_isr[0xA0] = 0
        cp(rig, "cp_tick")
        assert not rig.get("l", "kb_latch") and rig.cpu.pic_mask[0xA1] == mask | 1, "the mask"


def case_no_drain_within_our_own_interrupt(images):
    for busy in ("ux_synth", "cp_window"):
        rig = joined_pad(images)
        rig.put("l", "kb_latch", 1)
        rig.put("l", busy, 1)
        rig.cpu.io_accesses.clear()
        cp(rig, "cp_tick")
        assert not rig.cpu.io_accesses and rig.get("l", "kb_latch"), "IRQ 12 is let in"


def case_button_let_go_without_a_registration(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    struct.pack_into("<HH", rig.cpu.mem, 0x2F * 4, 0x2F, BIOS)      # no answer to INT 2Fh
    rig.put("l", "aq_delivered", 1)
    rig.put("l", "missing", 1)
    rig.put("l", "kb_state", KB_STOOD)
    rig.tick(3)
    assert not rig.get("l", "ux_token", 4), "it is registered"
    assert rig.packets[:1] == [(0x08, 0, 0)], rig.packets


def case_a_set_up_cut_short(images):
    """The core cannot finish it beside another owner: the port stays off."""
    rig = Rig(images)
    rig.put("l", "aq_owes", 1)
    assert rig.join() == (2, 0, 0)
    assert rig.get("l", "kb_give_up") == 1, "it does not stand down"


def case_no_relay_before_the_last_one_ended(images):
    rig = Rig(images)
    rig.pad()
    rig.join()
    rig.client()
    rig.put("l", "ux_zero", 1)
    rig.put("l", "cbx_bios", 1)                 # nothing can be given to the client now
    rig.tick(3)
    assert not rig.get("l", "ux_relay"), "a relay is started over a release"
    rig.put("l", "cbx_bios", 0)
    rig.tick(4)
    assert rig.get("l", "ux_relay") and rig.packets[0] == (0x08, 0, 0), rig.packets


def case_mask_at_the_handover(images):
    """IRQ 12 is put back as found at the entry: open again where the attempt masked it, and
    never masked where a client may have opened it."""
    for flags, found, now, after in ((0x08, 0, 0x10, 0), (0x08, 0x10, 0x10, 0x10), (0x08, 0x10, 0, 0), (0x10, 0, 0x10, 0x10)):
        rig = Rig(images)
        rig.put("l", "kb_flags", flags)
        rig.put("l", "irq12_found", found)
        rig.cpu.pic_mask[0xA1] = now
        assert rig.join() == (0, 0, 0)
        assert rig.cpu.pic_mask[0xA1] == after, (flags, found, now)


def case_button_let_go_past_an_unknown_handler(images):
    """The pad is gone for good and the way of IRQ 12 was never seen: the client itself."""
    rig = joined_pad(images)
    rig.client()
    eating(rig)
    rig.tick(3)
    rig.put("l", "aq_delivered", 1)
    rig.tick(2)
    assert not rig.packets
    rig.put("l", "missing", 1)
    rig.put("l", "kb_state", KB_STOOD)
    rig.tick(3)
    assert rig.packets == [(0x08, 0, 0)], rig.packets
    rig = joined_pad(images)                    # a relay's button, the image still at work
    rig.client()
    eating(rig)
    rig.tick(3)
    rig.put("l", "ux_gen", rig.get("l", "aq_cbgen"))
    rig.put("l", "ux_zero", 1)
    rig.tick(2)
    assert not rig.packets
    rig.put("l", "kb_state", KB_STOOD)
    rig.tick(2)
    assert rig.packets == [(0x08, 0, 0)], rig.packets


CASES = [(n[5:], f) for n, f in sorted(globals().items()) if n.startswith("case_")]


def run_cases(images, show=True):
    failed = []
    for name, case in CASES:
        try:
            case(images)
        except Exception as error:      # an altered copy may run anywhere
            failed.append("%s: %s: %s" % (name, type(error).__name__, error))
            if not show:
                return failed           # one is enough of an altered copy
            print(NAME + ": " + failed[-1])
    return failed


# file, the text, what replaces it (once), what the copy does
ALTERED = [
    ("dos", "rdcublt.inc", ".more:  loop .next\n", ".more:  jmp short .next\n", "the walk has no bound"),
    ("dos", "rdcublt.inc", ".more:  loop .next\n", ".more:  loop .next\n        jmp short .shut\n", "an endless chain costs a PC without the driver its mouse"),
    ("dos", "rdcublt.inc", ".more:  loop .next\n", ".more:  loop .next\n        jmp short .x\n", "an endless chain counts as no driver"),
    ("dos", "rdcublt.inc", "        jb .end\n", "", "an old DOS's list is walked"),
    ("dos", "rdcublt.inc", ".end:   cmp byte [lap_seen], 0\n", ".end:   cmp al, al\n", "the INT 2Fh answer is not looked at"),
    ("dos", "rdcublt.inc", "'LP01'\n        jne .shut", "'LP01'\n        jne .x", "an unknown mark counts as no driver"),
    ("dos", "rdcublt.inc", "        add di, 22h\n", "        add di, 24h\n", "the walk begins elsewhere"),
    ("dos", "rdcublt.inc", "        cli\n        call far", "        call far", "the entry is called with interrupts on"),
    ("dos", "rdcublt.inc", "        mov [lap_seg], es\n", "", "its segment is not kept"),
    ("dos", "rdcublt.inc", ".have:  mov [lap_client], ah\n", ".have:\n", "the mouse driver between is not seen"),
    ("dos", "rdcucall.inc", "RDCU_PTR_RES_AUX_COMMITTED], 1\n        jne ptr_dispatch.denied\n.capture", "RDCU_PTR_RES_AUX_COMMITTED], 0\n        jne ptr_dispatch.denied\n.capture", "the pad's source is refused"),
    ("lap", "rdculapq.inc", "        and al, 0FBh\n        out 21h, al\n        push bx\n", "        push bx\n", "a masked line keeps the interrupt"),
    ("lap", "rdculapq.inc", "        and al, 10h\n        mov [kb_latch], al\n", "        mov byte [kb_latch], 0\n", "an interrupt still asked for is given up"),
    ("lap", "rdculapq.inc", "        and al, 0EFh\n        or al, bh\n", "        and al, 0EFh\n", "IRQ 12 is left open"),
    ("lap", "rdculapq.inc", "        cmp byte [cp_window], 0         ; within cp_drain's own window\n        jne .r\n", "", "a tick within the window drains too"),
    ("lap", "rdculapx.inc", "        and al, 0EFh\n        out 0A1h, al\n        xor al, al\n", "        xor al, al\n", "IRQ 12 stays masked after the handover"),
    ("lap", "rdculapx.inc", "        test byte [cs:kb_state], KB_STOOD ;", "        cmp byte [cs:missing], 0 ;", "a relay's button stays down past an unknown handler"),
    ("lap", "rdculapx.inc", "        push cs\n        call ux_irq\n", "        add sp, 2\n", "the button stays down past an unknown handler"),
    ("lap", "rdculapx.inc", "        mov byte [kb_give_up], 1\n        jmp short .shut\n", "", "a set-up goes on beside another owner"),
    ("lap", "rdculapx.inc", ".start: cmp byte [ux_zero], 0           ; the last relay's buttons are let go first\n        jne .r\n", ".start:\n", "a relay over a release"),
    ("lap", "rdculapx.inc", "        or al, [cs:aq_delivered]\n        test al, 1\n", "        test al, 1\n", "function 06h without the pad's buttons"),
    ("lap", "rdculapq.inc", "        cmp byte [ux_synth], 0          ; a handler above let the tick in within an INT 74h of\n        jne .r ", "        nop ", "a drain within our own INT 74h"),
    ("lap", "rdculapx.inc", "        call ux_letgo                   ; with a registration or without one\n", "", "no release without a registration"),
    ("lap", "rdculapx.inc", "        or byte [kb_flags], KBF_TOUCHED\n", "", "a port never opened is not watched"),
    ("lap", "rdculapk.inc", "        or byte [cs:kb_latch], 1        ; its IRQ 12 may still be asked for (cp_tick)\n", "", "a stand-down leaves its interrupt"),
    ("lap", "rdculapx.inc", "        je .alone\n        cmp byte [cs:ux_peer]", "        je .r\n        cmp byte [cs:ux_peer]", "alone, a client's button stays down"),
    ("lap", "rdculap.asm", "        mov byte [usb_first], 1\n", "", "the wrong order is not named"),
    ("lap", "rdculapx.inc", "        mov [ux_seg], bx\n.bios", ".bios", "the walks end at RDCUDOS.SYS"),
    ("lap", "rdculapx.inc", "        or byte [cb+CB_FLAGS+3], CBF_NOPORT\n", "", "the port may be taken later"),
    ("lap", "rdculapx.inc", "KB_STOOD | KB_SHUT\n        jnz .shut", "KB_STOOD\n        jnz .shut", "a port left off is given away"),
    ("lap", "rdculapx.inc", "        or bl, [kb_a7]\n", "", "an A7h owed is not told"),
    ("lap", "rdculapx.inc", "        or dl, 1\n", "", "the source does not say it has the port"),
    ("lap", "rdculapx.inc", "        jne .flags\n", "", "a source without the port claims it"),
    ("lap", "rdculapx.inc", "        mov byte [cb+CB_MB_BTN], 0\n", "", "a button stays down"),
    ("lap", "rdculapx.inc", "        cmp byte [cs:ux_peer], 0        ; RDCUDOS found no multiplex id: no calls\n        je .alone\n", "", "INT 2Fh with no id"),
    ("lap", "rdculapx.inc", "        call irq12_route                ; no relay before its packets are known to come through:\n        jc .r ", "        call irq12_route\n        nop ", "a relay with no way for its packets"),
    ("lap", "rdculap.asm", "        mov byte [cs:ux_held], 0        ; the relay's", "        nop                             ; the relay's", "a new client has the old one's button"),
    ("lap", "rdculapx.inc", "        test word [cb+CB_FLAGS], CBF_AUXBIOS\n        jnz .std\n", "", "Windows' real mode reader is not seen"),
    ("lap", "rdculapx.inc", "        jne .bios\n        mov [ux_seg], bx\n.bios:", "        jne .r\n        mov [ux_seg], bx\n.bios:", "INT 15h is not looked at"),
    ("lap", "rdculapx.inc", "        mov dword [ux_serial], 0\n", "", "the relay's serials go on over a new token"),
    ("lap", "rdculapx.inc", "        mov byte [aq_delivered], 0\n", "", "a client keeps the pad's button"),
    ("lap", "rdculap.asm", "        call ux_status\n", "", "function 06h without the USB buttons"),
    ("lap", "rdculapx.inc", "        cmp ax, UX_E_AWAY\n        jne .none\n", "        jmp short .none\n", "a Windows reader is never seen"),
    ("lap", "rdculapx.inc", "        and byte [cb+CB_FLAGS+3], ~CBF_PEERWIN\n.kept", ".kept", "a Windows reader's end is not seen"),
    ("dos", "rdcudos.asm", ".held:  inc byte [cs:kbc_hold]\n", ".held:  test byte [cs:kbc_hold], 1\n", "keys during a pointing call"),
    ("dos", "rdcucall.inc", "        cmp byte [c2_on], 0             ; /NOKBC", "        cmp al, al\n        jmp short $+4                   ; /NOKBC", "a relay with /NOKBC"),
    ("lap", "rdculapx.inc", "        ; Where the BIOS reads the pad,", "        test byte [cbx_mode], 1\n        jz .off\n        ; Where the BIOS reads the pad,", "no USB mouse while the BIOS reads the pad"),
    ("dos", "rdcucall.inc", "        jbe .placed\n", "        jmp short .placed\n", "all of the driver's segment is taken"),
    ("dos", "rdcuinit.inc", "        cmp cx, 'LP'                    ; RDCULAP.SYS (rdcublt.inc)\n        jne .next\n        mov byte [cs:lap_seen], 1\n", "", "the scan does not note the driver"),
    ("lap", "rdculapx.inc", "        jne .bios\n", "", "the caller's chain is believed unseen"),
    ("lap", "rdculapx.inc", "        mov ax, int74\n        cmp [es:74h*4], eax\n        jne .bios\n", "        mov ax, int15\n        cmp [es:15h*4], eax\n        jne .r\n", "IRQ 12 is judged by INT 15h"),
    ("lap", "rdculap.asm", "        jne near .chain                 ; the relay's", "        jmp .chain                      ; the relay's", "a client is lost sight of after a stand-down"),
    ("lap", "rdculapx.inc", "        jnz .r                          ; refused: the same serial again\n        inc dword [ux_serial]\n", "        pushf\n        inc dword [ux_serial]\n        popf\n        jnz .r\n", "a refused start uses its serial up"),
    ("lap", "rdculapx.inc", "        cmp ax, UX_RENEW_TICKS\n        jb .r\n        mov bl", "        jmp .r\n        mov bl", "an old packet is kept"),
    ("lap", "rdculapx.inc", "        jnz .mbox                       ; a Windows", "        nop                             ; a Windows", "a DOS client comes before Windows"),
    ("lap", "rdculap.asm", "        cmp ax, [cs:ux_dos]\n        jne .mouse\n", "", "any INT 33h is agreed to"),
    ("lap", "rdculapq.inc", "        mov byte [cs:cp_state], CP_NEW\n        ; Windows' standard", "        ; Windows' standard", "a new vector is believed with the old one's proof"),
    ("lap", "rdculapq.inc", "        jne .pass\n        call cp_look\n", "        nop\n        call cp_look\n", "an IRQ 12 without a byte proves"),
    ("lap", "rdculapq.inc", "        jne .other\n        cmp byte [cp_first], 0\n        je .other\n", "        jne .other\n", "FAh within a packet is the answer"),
    ("lap", "rdculapq.inc", "        call aq_lose\n", "", "the loss is not told"),
    ("lap", "rdculapq.inc", "        mov byte [cp_left], 0\n        jmp short .taken\n", "        mov byte [cp_left], 0\n        jmp short .pass\n", "the answer goes on"),
    ("lap", "rdculapq.inc", "        jne .latched\n        mov byte [cp_state], CP_NEW\n", "        jne .latched\n", "a trip leaves the proof"),
    ("lap", "rdculapq.inc", ".latched:                               ; and its interrupt is not for the handler above\n        push eax\n        call cp_drain\n        pop eax\n", ".latched:\n", "the watch's interrupt goes to the other handler"),
    ("lap", "rdculapx.inc", "        cmp byte [bx], 0CFh\n        je .none33\n", "", "an empty INT 33h counts as a mouse driver"),
    ("lap", "rdculapq.inc", "        jnz .end\n        mov al, CP_LOST\n", "        mov al, CP_LOST\n", "a masked IRQ 12 is the handler's fault"),
    ("lap", "rdculapq.inc", "        mov byte [cp_quiet], 0\n", "", "asked while the pad is at work"),
    ("lap", "rdculapq.inc", "        call cp_masked\n        jnz .latch\n", "", "asked with IRQ 12 masked"),
    ("lap", "rdculapq.inc", "KB_STOOD | KB_TRIP | KB_CLOSED\n        jnz .latch\n", "KB_STOOD | KB_TRIP | KB_CLOSED\n", "asked with the port off"),
    ("lap", "rdculapq.inc", "        mov byte [cp_state], CP_NEW     ; not sent: at a later poll\n        mov byte [cp_left], 0\n", "", "a question not sent counts as asked"),
    ("lap", "rdculapq.inc", "        cmp al, 21h                     ; a byte that is there is the handler's\n        je .x\n", "", "a byte of the pad goes to the BIOS"),
    ("lap", "rdculapq.inc", "        mov ax, int74\n        mov [es:74h*4], eax\n", "", "the latched interrupt goes to the other handler"),
    ("lap", "rdculapq.inc", "        cmp byte [cs:cp_way], 0\n        je .direct\n", "        jmp short .direct\n", "a poll's packets miss the driver's own work"),
    ("lap", "rdculapq.inc", ".end:   mov byte [cs:cp_left], 0\n", ".end:\n", "the question stays open over a BIOS call"),
    ("lap", "rdculapq.inc", "        in al, 60h\n        call kbw_taken\n", "        mov al, 0FAh\n        call kbw_taken\n", "the answer is left in the controller"),
    ("lap", "rdculapx.inc", "        or al, [cs:in_irq12]\n", "", "a software INT 74h within an IRQ 12"),
    ("lap", "rdculap.asm", "        inc byte [cs:in_irq12]\n", "", "the handling of an IRQ 12 is not marked"),
    ("lap", "rdculapq.inc", ".known: mov byte [cs:cp_std], 1\n", ".known:\n", "Windows' own handler ends the proof"),
    ("lap", "rdculapq.inc", "        mov byte [cs:cp_std], 0\n        mov byte [cs:cp_state], CP_PROVED\n", "        mov byte [cs:cp_state], CP_PROVED\n", "every handler in Windows is believed"),
    ("lap", "rdculapq.inc", "        cmp edx, CP_START\n        jb .look\n", "        jmp .look\n", "Windows' start waits for ever"),
    ("lap", "rdculapx.inc", "        cmp ax, UX_RENEW_TICKS\n        jae .none\n", "", "an old packet is delivered while the core is busy"),
    ("dos", "rdcudos.asm", "        mov [bp+8], ah\n", "        or byte [bp+9], 2\n", "a C2h call returns with interrupts on"),
    ("lap", "rdculapq.inc", "        call cp_drain                   ; the interrupt it", "        nop                             ; the interrupt it", "the answer's interrupt goes to the other handler"),
    ("lap", "rdculapx.inc", "        test al, 01h\n        jnz .none\n", "", "an INT 74h with a key waiting"),
    ("lap", "rdculapx.inc", "        mov byte [cs:cp_state], CP_NEW  ; the proof", "        nop                             ; the proof", "a handler that stopped passing on is believed"),
    ("lap", "rdculapx.inc", "        mov byte [cs:auxdeliv], 0       ; aux", "        nop                             ; aux", "the pad's packets are not delivered"),
    ("lap", "rdculap.asm", "        mov byte [cs:cp_way], 0\n        cmp byte [cs:cp_left], 0\n        jne .foreign\n", "        mov byte [cs:cp_way], 0\n", "the way is used while the answer is awaited"),
    ("lap", "rdculapx.inc", "        push bx\n        push ds\n        push cs\n        pop ds\n        mov [ux_peer], ah\n", "        push ds\n        push ds\n        push cs\n        pop ds\n        mov [ux_peer], ah\n", "BX is not kept"),
]


def alter(args):
    if run_cases(both(args, ROOT / "src/builtin/dos", ROOT / "src/dos", args.work)):
        return 1                        # an altered copy's failure says nothing then
    lapdir, dosdir = ROOT / "src/builtin/dos", ROOT / "src/dos"
    kept = 0
    for number_, (which, name, old, new, what) in enumerate(ALTERED):
        folder = args.work / ("alter%02d" % number_)
        source = lapdir if which == "lap" else dosdir
        copy = folder / "src"
        copy.mkdir(parents=True, exist_ok=True)
        for path in source.iterdir():
            if path.suffix in (".asm", ".inc"):
                (copy / path.name).write_bytes(path.read_bytes())
        text = (copy / name).read_bytes().decode("ascii").replace("\r\n", "\n")
        if text.count(old) != 1:
            print(NAME + ": altered copy %d (%s): its text is there %d times" % (number_, what, text.count(old)))
            kept += 1
            continue
        (copy / name).write_bytes(text.replace(old, new).encode("ascii"))
        images = both(args, copy if which == "lap" else lapdir, copy if which == "dos" else dosdir, folder)
        failed = run_cases(images, False)
        if failed:
            print(NAME + ": altered copy %d (%s) fails as it must: %s" % (number_, what, failed[0][:90]))
        else:
            print(NAME + ": altered copy %d (%s) PASSES" % (number_, what))
            kept += 1
    print(NAME + ": %d altered copies, %d not failed as they must" % (len(ALTERED), kept))
    return kept


def main():
    parser = argparse.ArgumentParser()
    for name in ("nasm",):
        parser.add_argument("--" + name, required=True)
    for name in ("winhid", "platform", "core", "gen", "work"):
        parser.add_argument("--" + name, type=lambda p: Path(p).resolve(), required=name in ("core", "gen", "work"))
    parser.add_argument("--alter", action="store_true")
    args = parser.parse_args()
    if not args.winhid or not args.platform:
        spec = importlib.util.spec_from_file_location("buildbuiltin", ROOT / "scripts" / "build-builtin.py")
        build = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(build)
        for name, repository in (("winhid", "rdc-winhid"), ("platform", "rdc-platform-drivers")):
            commit = build.pin(ROOT / "src" / "dos" / (name + ".commit"))
            setattr(args, name, build.checkout(repository, getattr(args, name), "RDCU_" + name.upper(), repository, commit))
    if args.alter:
        return 1 if alter(args) else 0
    failed = run_cases(both(args, ROOT / "src/builtin/dos", ROOT / "src/dos", args.work))
    print(NAME + ": %d cases, %d failed" % (len(CASES), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
