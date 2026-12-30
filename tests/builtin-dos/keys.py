#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The resident part of an I2C keyboard (src/builtin/dos/rdculapy.inc, design record 0061):
RDCULAP.SYS assembled from its sources, whole, and run on tests/boot/rm386.py beside a model
of the keyboard controller, IRQ 1, the first interrupt controller and a BIOS's INT 09h.

What is run: INIT's filling of the places, the timer's hook, the drain, INT 15h, INT 16h and
the flush before Windows. What is not: the 32-bit image; a test puts the bytes it would write
into the queue.

  python3 -I -B tests/builtin-dos/keys.py --nasm EXE [--winhid DIR --platform DIR]
      --core DIR --gen DIR --work DIR [--alter]

--alter runs the cases on altered copies, each of which must fail. Written new in
rdc-usb-dos."""

import importlib.util
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("together", HERE / "together.py")
together = importlib.util.module_from_spec(spec)
spec.loader.exec_module(together)
from rm386 import Stop, AX, BX, CX, DX, SP, SI, DI, BP, CS, DS, ES, SS  # noqa: E402

LAP, BIOS, INDOS = 0x1000, 0xF000, 0x0800
BIOS09, BIOS15, BIOS16, BIOS08, OLD28 = 0x100, 0x200, 0x300, 0x400, 0x500
PLACES = ("..@ky_at_drain", "..@ky_at_15", "..@ky_at_win", "..@ky_at_enh", "..@ky_at_19", "..@ky_at_08", "..@ky_at_28")


class Cpu(together.Cpu):
    """The 8042 with one byte at a time, IRQ 1 and the 8259's registers."""
    obf = ibf = 0
    command = None
    irq = service = False
    line = True                 # the controller's own interrupt is on
    lag = 0                     # instructions until IRQ 1 comes
    wait = 0
    imr = 0
    reg = 0x0A

    def give(self, byte, aux=0):
        self.byte, self.obf = byte, 1 | aux
        self.irq, self.wait = self.line and not aux, self.lag

    def step(self):
        if self.irq and self.wait:
            self.wait -= 1
        elif self.irq and self.iflag and not self.imr & 2 and not self.service:
            self.irq, self.service = False, True
            self.push(self.flags_word(), 16)
            self.push(self.s[CS], 16)
            self.push(self.ip, 16)
            self.iflag = 0
            self.ip, self.s[CS] = struct.unpack_from("<HH", self.mem, 9 * 4)
            return
        op = self.rd(CS, self.ip, 8)
        if op == 0xF4:                                  # HLT, met with interrupts on
            assert self.iflag, "HLT with interrupts off"
            self.halted()
            self.ip += 1
            return
        if op == 0x67 and bytes(self.rd(CS, self.ip + i, 8) for i in range(5)) == b"\x67\x66\x8D\x14\x08":
            self.put(DX, 32, self.get(AX, 32) + self.get(CX, 32) & 0xFFFFFFFF)     # LEA EDX,[EAX+ECX]
            self.ip += 5
            return
        if op in (0xE4, 0xE6):
            port, out = self.rd(CS, self.ip + 1, 8), op == 0xE6
            if port in (0x20, 0x21, 0x60, 0x64):
                self.ip += 2
                if out:
                    self.write(port, self.get(AX, 8))
                else:
                    self.put(AX, 8, self.read(port))
                return
        super().step()

    def read(self, port):
        if port == 0x64:
            return 0x1C | self.obf | self.ibf
        if port == 0x60:
            self.obf = 0
            return self.byte
        if port == 0x21:
            return self.imr
        return 2 * (self.service if self.reg == 0x0B else self.irq) | self.other

    other = 0                   # further bits of the 8259's answer

    def write(self, port, value):
        if port == 0x64:
            assert not self.obf & 1 and not self.ibf, "a command over a waiting byte"
            self.command = value
            self.commands.append(value)
        elif port == 0x60:
            assert self.command == 0xD2, "a byte to %r" % self.command
            self.command = None
            self.give(value)
        elif port == 0x20 and value == 0x20:
            self.service = False
        elif port == 0x20:
            self.reg = value


class Rig:
    def __init__(self, images, wired=True):
        self.code, self.l = images[0]
        self.cpu = cpu = Cpu()
        cpu.commands, cpu.kbc, cpu.sent, cpu.ivt = [], [], [], True
        cpu.mem[LAP << 4:(LAP << 4) + len(self.code)] = self.code
        cpu.stops[LAP, 0xFFFF] = cpu.stops[together.STOP[0], together.STOP[1] + 8] = "returned"
        at = (together.STOP[0] << 4) + together.STOP[1]
        cpu.mem[at:at + 8] = b"\x90" * 8              # the program goes on: IRQ 1 can come
        self.typed, self.order = [], []
        # a BIOS's INT 09h: the byte, INT 15h AH=4Fh, the end of the interrupt
        code = bytes((0x50, 0xE4, 0x60, 0xB4, 0x4F, 0xF9, 0xCD, 0x15, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF))
        cpu.mem[(BIOS << 4) + BIOS09:(BIOS << 4) + BIOS09 + len(code)] = code
        cpu.traps[BIOS, BIOS15] = self.int15
        cpu.traps[BIOS, BIOS16] = self.int16
        cpu.traps[BIOS, BIOS08] = lambda c: None
        cpu.traps[BIOS, OLD28] = lambda c: self.order.append("old28")
        for n, off, below in ((8, BIOS08, "old08"), (9, BIOS09, None), (0x15, BIOS15, "old15"), (0x16, BIOS16, None),
                              (0x28, OLD28, "old28")):
            struct.pack_into("<HH", cpu.mem, n * 4, off, BIOS)
            if below:
                self.put(below, off | BIOS << 16, 4)
        struct.pack_into("<HH", cpu.mem, 0x15 * 4, self.l["int15"], LAP)
        self.put("indos_ptr", 1 | INDOS << 16, 4)
        self.put("rm_seg", LAP, 2)
        struct.pack_into("<HH", cpu.mem, 9 * 4, self.l["int09"], LAP)      # the driver's own, its drain too
        self.put("old09", BIOS09 | BIOS << 16, 4)
        self.put("core_ok", 1)
        cpu.calls[LAP, self.l["callcore"]] = lambda c: c.put(AX, 32, 0)        # the image: nothing to do
        self.put("ux_state", 0)
        self.put("dos_poll", 1)
        self.head = 0
        self.keys = []
        if wired:
            self.near("ky_wire")
            self.put("old16", BIOS16 | BIOS << 16, 4)
            struct.pack_into("<HH", cpu.mem, 0x16 * 4, self.l["int16"], LAP)

    def int15(self, cpu):
        if cpu.get(AX, 16) >> 8 == 0x4F:
            self.typed.append(cpu.get(AX, 8))
            cpu.cf = 1

    def int16(self, cpu):
        fn = cpu.get(AX, 16) >> 8
        self.order.append("bios%02X" % fn)
        if fn in (1, 0x11):
            cpu.zf = 0 if self.keys else 1
        elif fn in (0, 0x10):
            cpu.put(AX, 16, self.keys.pop(0))

    def at(self, name):
        return (LAP << 4) + self.l[name]

    def get(self, name, size=1, more=0):
        return int.from_bytes(self.cpu.mem[self.at(name) + more:][:size], "little")

    def put(self, name, value, size=1, more=0):
        self.cpu.mem[self.at(name) + more:self.at(name) + more + size] = value.to_bytes(size, "little")

    def dos(self, inside):
        self.cpu.mem[INDOS << 4] = 0
        self.cpu.mem[(INDOS << 4) + 1] = inside

    def queue(self, *codes, whose=0xDA):
        base = self.at("cb")
        at = {n: self.offset[n] for n in self.offset}
        for code in codes:
            head = self.cpu.mem[base + at["CB_KQHEAD"]]
            struct.pack_into("<BB", self.cpu.mem, base + at["CB_KQ"] + 2 * head, code, whose)
            self.cpu.mem[base + at["CB_KQHEAD"]] = (head + 1) % 20

    def left(self):
        base = self.at("cb")
        return (self.cpu.mem[base + self.offset["CB_KQHEAD"]] - self.cpu.mem[base + self.offset["CB_KQTAIL"]]) % 20

    def go(self, push, entry, iflag):
        cpu = self.cpu
        cpu.limit = cpu.steps + 300000
        cpu.r[:] = [0x43210000 | 0x1111 * n for n in range(8)]
        for reg, value in self.regs.items():
            cpu.r[reg] = value
        cpu.s[CS], cpu.s[DS], cpu.s[ES], cpu.s[SS], cpu.r[SP] = LAP, 0x7001, 0x7002, 0x4000, 0x1000
        cpu.iflag, cpu.df, cpu.ip = iflag, 1, self.l[entry]
        push(cpu)
        before = cpu.r[:]
        before[SP] = 0x1000
        try:
            cpu.run()
        except Stop as stop:
            assert stop.why == "returned", stop.why
        assert cpu.get(SP, 16) == 0x1000, "the stack"
        assert (cpu.s[DS], cpu.s[ES]) == (0x7001, 0x7002), "a segment"
        self.before = before

    regs = {}

    def near(self, entry, iflag=0):
        """A near call: every register and flag kept, but by INIT's own."""
        if entry == "ky_wire":
            cpu = self.cpu
            cpu.limit, cpu.s[CS], cpu.s[DS], cpu.s[ES], cpu.s[SS], cpu.r[SP] = cpu.steps + 9999, LAP, LAP, LAP, 0x4000, 0x1000
            cpu.ip = self.l[entry]
            cpu.push(0xFFFF, 16)
            try:
                cpu.run()
            except Stop:
                return
        self.go(lambda c: c.push(0xFFFF, 16), entry, iflag)
        assert self.cpu.r == self.before and self.cpu.iflag == iflag and self.cpu.df == 1, "a register or flag"

    def far(self, entry, iflag=0, **regs):
        """As an interrupt: the flags are the caller's."""
        self.regs = {globals()[n.upper()]: v for n, v in regs.items()}

        def push(cpu):
            cpu.push(cpu.flags_word(), 16)
            cpu.push(together.STOP[0], 16)
            cpu.push(together.STOP[1], 16)
            cpu.iflag = 0
        self.go(push, entry, iflag)
        self.regs = {}

    def tick(self, n=1):
        for _ in range(n):
            self.far("int08", 1)
            assert self.cpu.r == self.before and self.cpu.iflag == 1 and self.cpu.df == 1, "the tick changed something"


def hexed(codes):
    return " ".join("%02X" % c for c in codes)


def typed(rig, *codes):
    assert tuple(rig.typed) == codes, "typed %s, not %s" % (hexed(rig.typed), hexed(codes))
    rig.typed.clear()


def case_places(images):
    """Without a keyboard nothing calls the part, and a key's byte passes as before."""
    rig = Rig(images, False)
    for name in PLACES:
        assert rig.get(name, 3) == 0x909090, name
    assert rig.get("..@ky_at_keys", 2) == 0x9090 and rig.get("hdr_end", 2) == rig.l["resident_end"]
    row = rig.get("..@ky_at_unhook", 4)         # a row that is there already
    assert any(rig.get("unhook_tab", 4, 4 * n) == row for n in range(4))
    rig.far("int15", ax=0x4F1E)
    typed(rig, 0x1E)
    assert not rig.get("ky_head")
    rig.queue(0x1E)
    rig.tick(2)                         # the pad's own drain has no route here
    assert rig.left() == 1 and not rig.cpu.commands and not rig.get("ky_last"), "the part runs"
    rig = Rig(images)
    for name in PLACES:
        assert rig.get(name) == 0xE8, name
    offset, handler = struct.unpack("<HH", rig.cpu.mem[rig.at("..@ky_at_unhook"):][:4])
    assert (offset, handler) == (rig.l["old16"], 0xFFFF - rig.l["int16"])
    assert rig.get("hdr_end", 2) == rig.l["ky_end"]


def case_plain(images):
    """A tick's burst lets six bytes go, each after the BIOS has had the one before; the rest later."""
    rig = Rig(images)
    rig.queue(0x1E, 0x9E, 0xE0, 0x48, 0xE0, 0xC8, 0x30, 0xB0)
    rig.tick()
    typed(rig, 0x1E, 0x9E, 0xE0, 0x48, 0xE0, 0xC8, 0x30, 0xB0)
    rig.put("core_ok", 0)              # without the drain after INT 09h: six by the burst, one more
    rig.queue(0x1E, 0x9E, 0xE0, 0x48, 0xE0, 0xC8, 0x30, 0xB0)
    rig.tick()
    typed(rig, 0x1E, 0x9E, 0xE0, 0x48, 0xE0, 0xC8, 0x30)
    rig.tick()
    typed(rig, 0xB0)
    assert not rig.left() and not rig.get("ky_head") and not rig.get("ky_last"), "its own bytes count as another's"


def case_held_back(images):
    """What stops a key from being begun."""
    for what in ("mask", "bios", "c2", "full", "aux", "service"):
        rig = Rig(images)
        rig.queue(0x1E)
        cpu = rig.cpu
        if what == "mask":
            cpu.imr = 2
        elif what == "bios":
            rig.put("cbx_bios", 1)
        elif what == "c2":
            rig.put("ky_c2", 1)
        elif what in ("full", "aux"):
            cpu.imr, cpu.byte, cpu.obf = 0, 0x55, 0x21 if what == "aux" else 1
        else:
            cpu.service = True
        rig.near("ky_drain")
        assert not cpu.commands and rig.left() == 1, what
    rig = Rig(images)
    rig.queue(0x1E)
    rig.put("handover", 1)
    rig.near("ky_drain")
    assert not rig.cpu.commands, "keys written while Windows starts"
    rig.put("replay_drain", 1)
    rig.near("ky_drain")
    assert rig.cpu.commands == [0xD2]


def case_foreign_prefix(images):
    """Another keyboard's E0 or E1 has begun: no key between it and its rest."""
    for first, rest in ((0xE0, (0x48,)), (0xE1, (0x1D, 0x45))):
        rig = Rig(images)
        rig.queue(0x1E)
        rig.far("int15", ax=0x4F00 | first)
        rig.near("ky_drain")
        assert not rig.cpu.commands, "a key inside another keyboard's code"
        for byte in rest:
            rig.far("int15", ax=0x4F00 | byte)
        rig.near("ky_drain")
        assert rig.cpu.commands == [0xD2], "still held after the rest"
    rig = Rig(images)
    rig.queue(0x1E)
    rig.far("int15", ax=0x4FE0)
    rig.tick(2)
    assert not rig.cpu.commands
    rig.tick()
    assert rig.cpu.commands == [0xD2], "the rest never comes, and the keys stay out"
    # what the core put back of the PC's own keyboard goes on after its own E0h
    rig = Rig(images)
    rig.queue(0xE0, 0x1D, whose=0xD2)
    rig.tick()
    typed(rig, 0xE0, 0x1D)
    # its own key begun: the rest goes on, whatever INT 15h showed of the first byte
    rig = Rig(images)
    rig.cpu.imr = 0
    rig.queue(0xE0, 0x48)
    rig.near("ky_drain", 1)
    rig.near("ky_drain", 1)
    typed(rig, 0xE0, 0x48)
    # but not before the BIOS has shown the first
    rig = Rig(images)
    rig.queue(0xE0, 0x48)
    rig.near("ky_drain")
    rig.cpu.irq, rig.cpu.service, rig.cpu.obf = False, True, 0      # port 60h read, no INT 15h yet
    rig.near("ky_drain")
    assert rig.left() == 1 and rig.get("ky_last") == 0xE0, "the second byte over the first one's INT 15h"
    # releases from E1h up begin nothing, nor does another writer's E0 or E1
    for first, whose in ((0xF9, 0xDA), (0xE4, 0xDA), (0xE0, 0xD2), (0xE1, 0xD2)):
        rig = Rig(images)
        rig.queue(first, whose=whose)
        rig.queue(0x9E)
        rig.near("ky_drain")
        assert rig.cpu.commands == [0xD2] and not rig.get("ky_left") and not rig.get("ky_skip"), hex(first)


def case_pause(images):
    """Pause is sent outside DOS and left out inside it: nothing there would end it."""
    pause = (0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5)
    rig = Rig(images)
    rig.queue(*pause)
    rig.queue(0x1E)
    rig.tick(3)
    typed(rig, *pause, 0x1E)
    rig = Rig(images)
    rig.queue(*pause)
    rig.queue(0x1E)
    rig.dos(1)
    rig.tick(3)
    typed(rig, 0x1E)
    rig = Rig(images)                   # nor after a release above E0h
    rig.queue(0xF9, *pause, 0x1E)
    rig.dos(1)
    rig.tick(3)
    typed(rig, 0xF9, 0x1E)
    # only a tick's burst sends it, and only where the ticks in the BIOS's wait can poll
    rig = Rig(images)
    rig.queue(*pause)
    rig.near("ky_drain", 1)
    rig.near("ky_drain", 1)
    assert not rig.cpu.commands and rig.left() == 6, "from outside the burst"
    for name in ("irq_onstk", "busy"):
        rig = Rig(images)
        rig.queue(*pause)
        rig.put(name, 1)
        rig.near("ky_tick")
        assert not rig.cpu.commands and rig.left() == 6, name
        rig.put(name, 0)
        rig.near("ky_tick")
        typed(rig, *pause)
    # the burst itself lets the BIOS have the last byte before anything else runs
    rig = Rig(images)
    rig.queue(0x1E, 0x9E, 0x30, *pause)
    rig.near("ky_tick")
    typed(rig, 0x1E, 0x9E, 0x30, *pause)
    # DOS entered between its bytes: the rest is left out
    rig = Rig(images)
    rig.queue(*pause, 0x1E)
    rig.put("ky_go", 1)
    rig.near("ky_drain")
    rig.dos(1)
    rig.put("ky_go", 0)
    rig.tick(4)
    typed(rig, 0xE1, 0x1E)
    # pressed again while the BIOS waits, inside a burst: not sent, and what follows is
    rig = Rig(images)
    rig.queue(*pause, 0x1E)
    rig.put("ky_bursting", 1)
    rig.near("ky_tick", 0)
    rig.near("ky_drain", 1)
    typed(rig, 0x1E)
    # a burst a program has jumped out of ends after a second, but not while the BIOS waits
    for flag, sent in ((0, pause), (8, ())):
        rig = Rig(images)
        rig.put("ky_bursting", 1)
        rig.cpu.mem[0x418] = flag
        rig.tick(20)
        rig.queue(*pause)
        rig.tick(2)
        typed(rig, *sent)
    # as Windows starts
    rig = Rig(images)
    rig.queue(*pause, 0xAA)
    rig.put("handover", 1)
    rig.near("ky_flush")
    typed(rig, 0xAA)
    rig = Rig(images)                   # with a tick inside the flush
    rig.queue(0x1E, 0x9E, *pause, 0xAA)
    rig.put("handover", 1)
    rig.put("ky_bursting", 1)
    first = rig.int15

    def tick_inside(cpu):
        first(cpu)
        rig.put("ky_go", 0)             # as ky_tick leaves it
    rig.cpu.traps[BIOS, BIOS15] = tick_inside
    rig.near("ky_flush")
    typed(rig, 0x1E, 0x9E, 0xAA)


def case_nobody_takes(images):
    """The controller's own interrupt is off: the BIOS's handler is called for the byte."""
    rig = Rig(images)
    rig.cpu.line = False
    rig.queue(0x1E)
    rig.tick()
    typed(rig)
    rig.tick()
    typed(rig)
    rig.tick()
    typed(rig, 0x1E)
    assert not rig.get("ky_head") and not rig.get("ky_last"), "its own byte counts as another's"
    rig.tick(3)
    typed(rig)
    rig = Rig(images)                   # held down: each repeat is written inside the INT 09h before
    rig.cpu.line = False
    rig.queue(0x1E, 0x1E, 0x1E, 0x9E, 0x30)
    rig.tick(16)
    typed(rig, 0x1E, 0x1E, 0x1E, 0x9E, 0x30)
    assert not rig.get("ky_head") and not rig.cpu.obf
    rig = Rig(images)                   # no Pause this way: its wait could begin inside DOS
    rig.cpu.line = False
    rig.queue(0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5, 0x1E, 0x9E, 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5, 0x30)
    rig.tick(20)
    typed(rig, 0xE1, 0x1E, 0x9E, 0x30)
    for what in ("service", "request", "aux", "mask", "timer"):
        rig = Rig(images)
        cpu = rig.cpu
        cpu.line = False
        rig.queue(0x1E)
        rig.tick()
        if what == "service":
            cpu.service = True
        elif what == "request":
            cpu.irq, cpu.wait = True, 1 << 30
        elif what == "aux":
            cpu.obf = 0x21
        elif what == "timer":
            cpu.other = 1
        else:
            cpu.imr = 2
        rig.tick(4)
        typed(rig)


def case_log(images):
    """What another keyboard types is kept for the image, in a ring of sixteen."""
    rig = Rig(images)
    for n in range(20):
        rig.far("int15", ax=0x4F02 + n)
    assert rig.get("ky_head") == 20
    log = rig.cpu.mem[rig.at("ky_log"):][:16]
    assert list(log[:4]) == [0x12, 0x13, 0x14, 0x15] and log[4] == 0x06
    typed(rig, *range(2, 22))


def case_shown_twice(images):
    """A program that shows a byte of ours again in the same INT 09h is no second keyboard; the
    same byte by an interrupt of its own is."""
    rig = Rig(images)
    # shown again by the BIOS's own INT 09h: its code asks twice
    code = bytes((0x50, 0xE4, 0x60, 0xB4, 0x4F, 0xF9, 0xCD, 0x15, 0xB4, 0x4F, 0xF9, 0xCD, 0x15,
                  0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF))
    at = (BIOS << 4) + BIOS09
    rig.cpu.mem[at:at + len(code)] = code
    rig.queue(0x1E, 0x9E, 0x30)
    rig.tick(2)
    assert not rig.get("ky_head"), "its own byte, shown twice, is another keyboard's"
    typed(rig, 0x1E, 0x1E, 0x9E, 0x9E, 0x30, 0x30)
    rig.cpu.give(0x30)                              # and now the firmware's
    rig.cpu.mem[at:at + 14] = bytes((0x50, 0xE4, 0x60, 0xB4, 0x4F, 0xF9, 0xCD, 0x15, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF))
    rig.tick()
    assert rig.get("ky_head") == 1, "the firmware's byte after the same one of ours is missed"


def case_restart(images):
    """INT 19h: the flags of our own Shift, Ctrl and Alt go, another keyboard's stay."""
    for mods, before, after in ((0, (0x6F, 0xF7, 0x1E), (0x6F, 0xF7, 0x1E)), (2, (0x23, 0, 0x13), (0x21, 0, 0x13)),
                                (4, (0x64, 0x01, 0x14), (0x60, 0x00, 0x10)), (8, (0x0A, 0x02, 0x08), (0x02, 0, 0))):
        rig = Rig(images)
        rig.put("ky_mods", mods)
        mem = rig.cpu.mem
        mem[0x417], mem[0x418], mem[0x496] = before
        rig.near("ky_bye")
        assert (mem[0x417], mem[0x418], mem[0x496]) == after, mods
        rig.put("handover", 1)
        mem[0x417] = 0x0F
        rig.near("ky_bye")
        assert mem[0x417] == 0x0F, "a DOS box of Windows restarts"
    rig = Rig(images)
    rig.queue(0x2A, 0x1E)
    rig.near("ky_bye")
    rig.tick(3)
    assert not rig.left() and not rig.get("ky_wrote"), "a Shift goes down after the flags were cleared"
    rig = Rig(images)                               # a key is cut after its E0h
    rig.queue(0xE0, 0x48)
    rig.put("ky_left", 1)
    rig.put("ky_skip", 1)
    rig.cpu.mem[0x496] = 0x12
    rig.near("ky_bye")
    assert rig.cpu.mem[0x496] == 0x10 and not rig.get("ky_left") and not rig.get("ky_skip"), "the next key is an E0h key"


def case_c2(images):
    """A pointing call the pad's part passes on: no key is written while it runs."""
    rig = Rig(images)
    seen = []

    def bios(cpu):
        seen.append((rig.get("ky_c2"), cpu.get(AX, 16)))
        cpu.put(AX, 16, 0x0055)
        cpu.cf = 1
    rig.cpu.traps[BIOS, BIOS15] = bios
    rig.put("kb_state", 0x08)
    rig.far("int15", 1, ax=0xC203)
    assert seen == [(1, 0xC203)] and rig.get("ky_c2") == 0, seen
    assert rig.cpu.get(AX, 16) == 0x0055 and rig.cpu.cf == 1 and rig.cpu.iflag == 1, "the answer"


def case_int16(images):
    """A program that waits for a key inside DOS gets the devices read once a tick."""
    rig = Rig(images)
    rig.put("ky_p28", 1)
    rig.dos(1)
    halts = []

    def halted():
        halts.append(1)
        rig.put("irq0_n", rig.get("irq0_n", 4) + 1, 4)
        if len(halts) == 3:
            rig.keys.append(0x1E61)
    rig.cpu.halted = halted
    rig.put("irq0_n", 5, 4)
    rig.far("int16", 1, ax=0x0000)
    assert rig.cpu.get(AX, 16) == 0x1E61 and len(halts) == 3
    assert rig.order.count("old28") == 4 and rig.order[-1] == "bios00", rig.order
    rig.order.clear()
    rig.far("int16", 1, ax=0x1100)
    rig.far("int16", 1, ax=0x1100)
    assert rig.cpu.zf == 1 and rig.order.count("old28") == 0, "read twice in one tick"
    rig.put("irq0_n", 90, 4)
    rig.far("int16", 1, ax=0x0100)
    assert rig.order[-2:] == ["old28", "bios01"]
    # outside DOS the timer reads; inside INT 13h nobody does
    for name, inside, in13 in (("outside", 0, 0), ("INT 13h", 1, 1)):
        rig.order.clear()
        rig.dos(inside)
        rig.put("in13", in13)
        rig.put("irq0_n", rig.get("irq0_n", 4) + 9, 4)
        rig.far("int16", 1, ax=0x0100)
        assert rig.order == ["bios01"], name
    rig.far("int16", 1, ax=0x0305, bx=0x0214)
    assert (rig.get("ky_tm", 2), rig.get("ky_tmn"), rig.order[-1]) == (0x0214, 1, "bios03")


def case_flush(images):
    """Before Windows' enhanced mode: what waits goes to the BIOS; what cannot leaves no Shift."""
    rig = Rig(images)
    rig.put("handover", 1)
    rig.cpu.lag = 5
    rig.cpu.mem[0x417:0x419] = bytes((0x62, 0))
    rig.queue(0xAA, 0xE0, 0x9D, 0x9E)
    rig.near("ky_flush")
    typed(rig, 0xAA, 0xE0, 0x9D, 0x9E)
    assert not rig.left() and rig.cpu.mem[0x417] == 0x62, "another keyboard's Shift is its own"
    assert not rig.get("replay_drain")
    rig = Rig(images)
    rig.put("handover", 1)
    rig.cpu.imr = 2                     # nothing goes
    rig.cpu.mem[0x417:0x419] = bytes((0x6F, 0xF7))
    rig.cpu.mem[0x496] = 0x1E
    rig.queue(0xAA, 0x9D)
    rig.near("ky_flush")
    assert rig.left() == 2
    assert bytes(rig.cpu.mem[0x417:0x419]) == bytes((0x60, 0xF0)) and rig.cpu.mem[0x496] == 0x10, "a modifier stays down"
    assert not rig.get("replay_drain") and not rig.get("ky_left")
    rig = Rig(images)                   # all went, but the image had more than the queue holds
    rig.cpu.mem[0x417] = 0x02
    rig.put("ky_more", 1)
    rig.near("ky_flush")
    assert not rig.cpu.mem[0x417]


def started(images, on=1, answered=1, line="", p28=0x0D00, bios=None):
    """ky_start as INIT calls it; the lines it prints."""
    rig = Rig(images, False)
    cpu, said = rig.cpu, []

    def int21(cpu):
        fn = cpu.get(AX, 16) >> 8
        if fn == 0x09:
            at = (cpu.s[DS] << 4) + cpu.get(DX, 16)
            said.append(bytes(cpu.mem[at:cpu.mem.index(b"$", at)]).decode("ascii"))
        elif fn == 0x35:
            off, seg = struct.unpack_from("<HH", cpu.mem, cpu.get(AX, 8) * 4)
            cpu.put(BX, 16, off)
            cpu.s[ES] = seg
        elif fn == 0x25:
            struct.pack_into("<HH", cpu.mem, cpu.get(AX, 8) * 4, cpu.get(DX, 16), cpu.s[DS])
    cpu.traps[BIOS, 0x600] = int21
    struct.pack_into("<HH", cpu.mem, 0x21 * 4, 0x600, BIOS)
    for at, data in (bios or {}).items():
        cpu.mem[at:at + len(data)] = data
    rig.put("ky_on", on)
    rig.put("quiet", 0)
    rig.put("ring_answered", answered)
    rig.put("platform_seg", 0x0D00, 2)
    rig.put("old28", 0x0100 | p28 << 16, 4)
    raw = line.encode("ascii") + b"\0"
    cpu.mem[rig.at("optline"):rig.at("optline") + len(raw)] = raw
    cpu.limit = cpu.steps + 3000000
    cpu.s[CS] = cpu.s[DS] = cpu.s[ES] = LAP
    cpu.s[SS], cpu.r[SP], cpu.ip = 0x4000, 0x1000, rig.l["ky_start"]
    cpu.push(0xFFFF, 16)
    try:
        cpu.run()
    except Stop as stop:
        assert stop.why == "returned", stop.why
    assert cpu.get(SP, 16) == 0x1000
    return rig, said


def case_start(images):
    """In force, or refused in one line; refused, nothing of it stays."""
    for on, answered, word in ((0, 1, None), (2, 1, "no keyboard controller"), (3, 1, "/NOKBC"), (1, 0, "PLATDRV.SYS above")):
        rig, said = started(images, on, answered)
        assert len(said) == (word is not None) and (not word or word in said[0]), said
        assert not rig.get("ky_on") and rig.get("hdr_end", 2) == rig.l["resident_end"] and rig.get("..@ky_at_08") == 0x90
        assert struct.unpack_from("<HH", rig.cpu.mem, 0x16 * 4) == (BIOS16, BIOS), "INT 16h"
    rig, said = started(images)
    assert not said and rig.get("ky_on") == 1 and rig.get("ky_p28") == 1 and rig.get("..@ky_at_08") == 0xE8
    assert struct.unpack_from("<HH", rig.cpu.mem, 0x16 * 4) == (rig.l["int16"], LAP)
    assert rig.get("old16", 4) == BIOS16 | BIOS << 16
    assert rig.get("cb", 1, 15) & 8 and rig.get("kb_flags") & 0x20
    rig, said = started(images, p28=0x0E00)
    assert len(said) == 1 and "directly above" in said[0] and not rig.get("ky_p28") and rig.get("ky_on") == 1


def mark(*parts):
    word = 0
    for byte in b"".join(parts):
        word = ((word << 1 | word >> 15) + byte) & 0xFFFF
    return word


def case_mark(images):
    """The BIOS's mark: the date, and SMBIOS's first structure of type 0 where it lies below 1 MB."""
    date = b"01/02/03"
    other = bytes((1, 6, 0, 0, 5, 5)) + b"PC\0\0"
    first = bytes((0, 5, 0, 0, 1)) + b"Maker\0V1.2\0\0"
    table = other + first + bytes((127, 4, 0, 0, 0, 0))

    def smbios(at, length=None, good=True, table_at=0xE8004):
        entry = bytearray(0x1F)
        entry[:4], entry[5] = b"_SM_", 0x1F
        struct.pack_into("<HI", entry, 0x16, len(table) if length is None else length, table_at)
        entry[4] = (-sum(entry) + (0 if good else 1)) & 0xFF
        return {0xFFFF5: date, at: bytes(entry), 0xE8004: table}
    whole, plain = mark(date, first), mark(date)
    for what, bios, want in (("date", {0xFFFF5: date}, plain), ("SMBIOS", smbios(0xF0450), whole),
                             ("bad sum", smbios(0xF0450, good=False), plain), ("not on a paragraph", smbios(0xF0458), plain),
                             ("above 1 MB", smbios(0xF0450, table_at=0x7FF00000), plain),
                             ("cut short", smbios(0xF0450, length=len(other) + 9), plain)):
        for line, silent in (("/I2CKBD:%04X /V" % want, True), ("/V /I2CKBD:%04X" % (want ^ 1), False), ("/I2CKBD /V", True)):
            rig, said = started(images, line=line, bios=bios)
            assert (not said) == silent, (what, line, said)
            assert silent or "BIOS" in said[0]
            assert rig.get("ky_on") == 1, "the switch stays in force"


def case_say(images):
    """The line about the let-go, once."""
    rig = Rig(images)
    put = []
    rig.cpu.traps[BIOS, 0x700] = lambda c: put.append(c.get(AX, 8))
    struct.pack_into("<HH", rig.cpu.mem, 0x10 * 4, 0x700, BIOS)
    rig.put("ky_note", 1)
    rig.near("ky_say")
    rig.near("ky_say")
    assert bytes(put).count(b"/I2CKBD") == 1 and not rig.get("ky_note"), bytes(put)


def case_enhanced(images):
    """No start of 386 enhanced mode without a keyboard that types in it."""
    def start(rig, version=0x030A):
        said = []
        shown = [0x12]                  # WIN.COM's picture

        def int10(cpu):
            fn = cpu.get(AX, 16) >> 8
            if fn == 0:
                shown[0] = cpu.get(AX, 8)
            elif fn == 0x0F:
                cpu.put(AX, 16, 0x5000 | shown[0])
                cpu.put(BX, 16, 0)
            else:
                assert shown[0] == 3 or not rig.get("..@ky_at_enh") == 0xE8, "a line nobody can read"
                said.append(cpu.get(AX, 8))
        rig.cpu.traps[BIOS, 0x700] = int10
        struct.pack_into("<HH", rig.cpu.mem, 0x10 * 4, 0x700, BIOS)
        rig.put("core_ok", 1)
        rig.put("cbx_bios", 1)          # refused behind the place, without a word, and dos_poll set
        rig.put("dos_poll", 0)
        rig.far("int2f", 1, ax=0x1605, cx=0, dx=0, di=version)
        told = b"enhanced mode" in bytes(said)
        assert rig.cpu.get(CX, 16) == 1 and not rig.get("handover")
        assert rig.get("dos_poll") == (0 if told else 1), "told, and the start went on"
        return told
    def with_keyboard():
        rig = Rig(images)
        rig.put("cb", rig.get("cb", 1, 15) | 8, 1, 15)
        return rig
    assert start(with_keyboard()), "Windows without a keyboard"
    assert not start(Rig(images)), "the keyboard was let go"
    assert not start(with_keyboard(), 0x0400), "Windows 95"
    rig = with_keyboard()
    # answers, a release, and a laptop's keys for sound, light, sleep and power; F1, Shift
    for byte in (0xFA, 0xFE, 0xFF, 0x9C, 0xE0, 0x30, 0xE0, 0x2E, 0xE0, 0x20, 0xE0, 0x5E, 0x3B, 0x2A, 0x6E, 0x0E, 0x33):
        rig.far("int15", ax=0x4F00 | byte)
    assert start(rig), "no key to type on, and it counts as a keyboard"
    for byte in (0x01, 0x02, 0x0B, 0x10, 0x1C, 0x1E, 0x26, 0x32, 0x39):
        other = with_keyboard()
        other.far("int15", ax=0x4F00 | byte)
        assert not start(other), "%02X" % byte
    rig.far("int15", ax=0x4F1E)
    assert not start(rig), "another keyboard has typed"
    assert not start(Rig(images, False)), "without the switch"


CASES = sorted((n[5:], f) for n, f in globals().items() if n.startswith("case_"))
PART = "rdculapy.inc"
ALTERED = [
    ("rdculap.asm", "        KY_PLACE ..@ky_at_08 ", "        call ky_tick\n        KY_PLACE ..@ky_at_08 ", "the part is called without a keyboard"),
    ("rdculapz.inc", "        dw ..@ky_at_15, ky_seen\n", "", "a place is not filled"),
    (PART, "        or al, [cs:ky_c2]\n", "", "keys during a BIOS pointing call passed on"),
    (PART, "        jnz .x                          ; a program waits", "        nop                             ; a program waits", "keys while IRQ 1 is masked"),
    (PART, "        jnz .x                          ; IRQ 1 in service", "        nop                             ; IRQ 1 in service", "a key while a byte's interrupt runs"),
    (PART, "        jb .x\n        mov byte [cs:ky_pre], 0 ", "        nop\n        mov byte [cs:ky_pre], 0 ", "a key inside another keyboard's code"),
    (PART, "        cmp al, KY_REST\n        jb .x", "        jmp .x", "a prefix without its rest keeps the keys out"),
    (PART, "        jc .never\n", "", "Pause inside DOS"),
    (PART, "        je .port\n        jc .x\n        mov byte [cs:ky_skip], 6\n", "        jmp .port\n        mov byte [cs:ky_skip], 6\n", "Pause whenever it comes"),
    (PART, "        or al, [cs:busy]\n", "", "Pause while no tick can poll"),
    (PART, ".shown: cmp byte [cs:ky_left], 4 ", ".shown: cmp byte [cs:ky_left], 9 ", "Pause goes on inside DOS"),
    (PART, ".went:  dec cl\n        jnz .more\n", ".went:  jmp .more\n", "a burst without an end"),
    (PART, ".once:  mov byte [cs:ky_go], 2 ", ".once:  mov byte [cs:ky_go], 0 ", "Pause pressed again blocks the keys"),
    (PART, ".byte:  mov byte [cs:ky_go], 2 ", ".byte:  mov byte [cs:ky_go], 0 ", "Pause as Windows starts"),
    (PART, "        cmp cl, KY_OURS\n        jne .free ", "        cmp cl, KY_OURS\n        nop ", "a put-back byte waits behind its own E0h"),
    (PART, "        inc byte [cs:ky_wrote]\n", "", "a held key blocks the controller"),
    (PART, "        mov byte [cs:ky_byhand], 1\n", "", "Pause through the INT 09h by hand"),
    (PART, "        cmp al, 18\n        jb .once\n", "        jmp .once\n", "a burst left by a jump stays"),
    (PART, "        test byte [18h], 08h\n", "        test byte [18h], 00h\n", "a second burst while the BIOS waits"),
    (PART, "        cmp cx, 0E100h | KY_OURS\n        jne .one\n", "        cmp ch, 0E1h\n        jb .one\n", "a release of E1h and above begins a key"),
    (PART, "        jnz .x\n.shown:", ".shown:", "a second byte over the first one's INT 15h"),
    (PART, "        mov al, [cs:ky_wrote]\n        int 09h ", "        mov al, [cs:ky_wrote]\n        mov byte [cs:ky_last], 0\n        int 09h ", "the byte handed to INT 09h counts as another's"),
    (PART, "        or al, [cs:ky_more]\n", "", "releases that stayed out are not looked at"),
    ("rdculapz.inc", "        mov word [hdr_end], ky_end\n", "", "DOS gets the part back while it runs"),
    ("rdculapz.inc", ".say:   mov byte [ky_on], 0\n", ".say:\n", "refused and still in force"),
    ("rdculapz.inc", "        cmp ax, [old28+2]\n", "        cmp ax, ax\n", "any driver's INT 28h is taken for the platform's"),
    ("rdculapz.inc", "        test al, al\n        jz .found\n", "        jmp .found\n", "a bad SMBIOS entry is believed"),
    ("rdculapz.inc", "        mov cx, bx\n        sub cx, di\n", "        mov cx, 5\n", "the mark leaves the BIOS's strings out"),
    (PART, "        mov byte [cs:ky_skip], 6\n", "        mov byte [cs:ky_skip], 1\n", "half of a Pause is sent"),
    (PART, "KY_STUCK        equ 2 ", "KY_STUCK        equ 0 ", "INT 09h is called at once"),
    (PART, "        int 09h ", "        nop ", "a byte nobody takes blocks the keys"),
    (PART, "        jnz .burst                      ; the BIOS's handler ends", "        nop                             ; the BIOS's handler ends", "INT 09h inside another interrupt"),
    (PART, "        jnz .burst                      ; IRQ 1 is on its way", "        nop                             ; IRQ 1 is on its way", "INT 09h beside IRQ 1"),
    (PART, "        and al, 21h\n        cmp al, 01h\n", "        and al, 01h\n        cmp al, 01h\n", "INT 09h for a pad's byte"),
    (PART, "        mov [cs:ky_shown], al\n        jmp short .code\n", "        mov byte [cs:ky_last], 0\n", "its own bytes are taken for another's"),
    (PART, "        and bx, KY_LOG - 1\n", "        and bx, KY_LOG * 2 - 1\n", "the log runs over its end"),
    (PART, "        inc byte [cs:ky_c2]\n", "", "a pointing call passed on is not marked"),
    (PART, "        cmp al, [cs:ky_t16]\n        mov", "        cmp al, al\n        mov", "INT 16h does not read the devices"),
    (PART, "        pop ax\n        je .x\n        call dos_safe", "        pop ax\n        call dos_safe", "INT 16h reads them at every call"),
    (PART, "        call dos_safe\n        jnc .x\n", "", "INT 16h reads them outside DOS too"),
    (PART, "        inc ah                          ; 00h", "        nop                             ; 00h", "the wait for a key is the BIOS's"),
    (PART, "        mov [cs:ky_tm], bx\n", "", "the repeat's setting is lost"),
    (PART, "        mov byte [cs:replay_drain], 1\n", "", "nothing is flushed for Windows"),
    (PART, "        and byte [17h], 0F0h\n", "", "a Shift stays down for Windows"),
    (PART, "        mov ax, 0003h\n        int 10h\n", "", "the refusal is told under WIN.COM's picture"),
    (PART, "        add sp, 2\n        jmp int2f.wsveto\n", "        ret\n", "told, and Windows starts"),
    (PART, ".types: mov byte [cs:ky_other], 1\n", ".types:\n", "another keyboard's typing is not looked at"),
    (PART, "        cmp byte [cs:ky_pre], 0         ; a letter, a digit, Enter, Space or Esc going down shows\n        jne .code ", "        cmp byte [cs:ky_pre], 0\n        nop ", "the key after E0h is taken for a letter"),
    (PART, "ky_typing       db 01h, 0Bh, 10h", "ky_typing       db 01h, 0Bh, 0Eh", "any key is taken for a keyboard to type on"),
    (PART, ".again: cmp al, [cs:ky_shown] ", ".again: cmp al, al\n        cmp ah, 0 ", "a byte shown twice is another keyboard's"),
    (PART, "        mov byte [cs:ky_shown], 0\n.old:\n", ".old:\n", "the firmware's byte after ours is not seen"),
    (PART, "        jae .code\n        mov bx, ky_typing\n", "        mov bx, ky_typing\n", "FFh from the port is taken for a key"),
    (PART, "        mov [cs:cb+CB_KQTAIL], al\n        mov byte [cs:ky_skip], 0\n", "        mov byte [cs:ky_skip], 0\n", "a Shift that waits goes down after INT 19h's clearing"),
    (PART, "        and ah, 0FCh  ", "        and ah, 0FFh  ", "the BIOS still waits for the rest of an E0h key"),
    (PART, "        mov byte [cs:ky_left], 0\n.whole:", ".whole:", "the next key goes on with the one cut"),
    (PART, "        and [17h], ah\n", "", "a Shift stays down for the next system"),
    (PART, "        or ah, 0F3h ", "        or ah, 0F0h ", "the E0h marks of the BIOS are touched"),
    (PART, "        jz .all\n", "        nop\n", "another keyboard's Shift is taken"),
]


def offsets(folder):
    """CB_* as the assembly names them."""
    import re
    text = "\n".join(p.read_text(encoding="ascii") for p in folder.iterdir() if p.suffix in (".asm", ".inc"))
    return {n: int(re.search(r"^%s\s+equ\s+(\d+)" % n, text, re.M)[1]) for n in ("CB_KQHEAD", "CB_KQTAIL", "CB_KQ")}


if __name__ == "__main__":
    Rig.offset = offsets(together.ROOT / "src/builtin/dos")
    together.NAME, together.CASES = "keys", CASES
    together.ALTERED = [("lap",) + row for row in ALTERED]
    sys.exit(together.main())
