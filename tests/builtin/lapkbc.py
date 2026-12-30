#!/usr/bin/env python3
"""lapkbc.py - the built-in driver's keyboard controller part (src/builtin/dos/rdculapk.inc,
rdculapj.inc, rdculapk.c) on a model of the 8042, the two 8259s, the PC's keyboard and the
pad (design record 0058, sections 6, 9 and 10).

The assembly runs on tests/arith/i86.py; rdc-winhid's controller layer (kbc.c, with the
option that reads no keyboard byte) is compiled for the host beside it. Every run is made
once without a fault to count its port accesses, then once more for every access and every
fault, the fault put in before that access is made. After every run: every byte the
keyboard sent reached the BIOS once, in order, and within the stated time, unless the run
is one record 0058 names as outside the rule; and no byte of the BIOS's was taken as a
command's data, the keyboard is not left disabled, its command byte bits are unchanged.

    python3 lapkbc.py --nasm EXE --winhid DIR --work DIR [--jobs N] [--src DIR]

Linux or WSL: Python 3 standard library, gcc and NASM. Test code, not a driver of this
project; written new in rdc-usb-dos."""

import argparse
import ctypes
import multiprocessing
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / 'arith'))
import i86  # noqa: E402

CODE, STACK = 0x1000, 0x3000
RET, DOSPRINT = 0xFF00, 0xFF10
MS = 1193                       # input clocks of the timer chip in a millisecond
TICK = 65536
RUN_LIMIT = 1000 * MS           # a key's time while the machine runs
START_LIMIT = 10000 * MS        # and in a start

NAMES = ('int08 int09 old09 int74 reader kbk_open kbk_close kbk_standdown kbk_write kbw_tick kbw_irq12 '
         'kbw_pass kbw_enter kbw_leave kbi_start kbi_end kbk_shared old74 clk_begin '
         'clk_step image_end kbi_start_at kb_ae kb_a7').split()


class Stop(Exception):
    pass


class Machine(i86.Machine):
    """The 386's near conditional jumps beside the 8086."""

    def step(self):
        a = self.lin(self.s[i86.CS], self.ip)
        if self.mem[a] == 0x0F and 0x80 <= self.mem[a + 1] <= 0x8F and a not in self.traps:
            cc = self.mem[a + 1] & 0xF
            d = self.mem[a + 2] | (self.mem[a + 3] << 8)
            self.ip = (self.ip + 4) & 0xFFFF
            if self.cond(cc):
                self.ip = (self.ip + d) & 0xFFFF
            return
        super().step()


class Model:
    def __init__(self, image, lib, fault=None, variant=()):
        self.lib = lib
        self.t = 0
        self.fault = fault              # (access number, name)
        self.variant = set(variant)
        self.biosad = bool(self.variant & {'biosad', 'bioswait', 'biosgive'})
        self.accesses = 0
        self.sigs = []                  # (port, out, value) of each access
        self.bad = []
        self.outside = None             # why the run is outside the rule
        # the 8042
        self.ccb = 0x45                 # IRQ 1, system flag, aux disabled off, translation
        self.ccb0 = self.ccb
        self.ibf = None                 # [port, byte, taken at]
        self.obf = None                 # (byte, kind)
        self.last60 = 0
        self.pending = None
        self.reply_at = None
        self.stuck_until = 0
        self.held = 0                   # how long the last byte waited to be taken
        self.reply_delay = 20
        self.reply_bad = None           # one wrong reply to 20h
        self.slow = 4                   # input clocks until a byte is taken
        # the keyboard
        self.kq = []                    # (byte, queued at, kind)
        self.kwire = None               # (byte, queued at, kind, arrives at)
        self.obf_since = 0
        self.sent, self.got = [], []
        self.code = 0
        self.next_key = 7 * MS
        self.typing = True
        self.excuse = 0
        # the pad
        self.pad_mode = 'ok'
        self.stream = False
        self.stubborn = False
        self.pq = []                    # (at, byte)
        self.next_stream = 0
        self.padded = 0
        # the 8259s
        self.imr1, self.imr2 = 0xB8, 0xEF       # IRQ 12 open, as SeaBIOS has it
        self.irr0 = self.irr1 = self.irr12 = False
        self.isr0 = self.isr1 = self.isr2 = self.isr12 = False
        self.stuck12 = False
        self.hold12 = False             # IRQ 12 asked for and not given to the processor
        self.line1 = self.line12 = False
        self.read_isr = False
        self.next_tick = TICK // 3
        # the processor and the image
        self.m = Machine()
        self.m.put(CODE * 16, image)
        self.at = {n: struct.unpack_from('<H', image, 2 * i)[0] for i, n in enumerate(NAMES)}
        m = self.m
        m.s[i86.CS], m.s[i86.DS], m.s[i86.ES], m.s[i86.SS] = CODE, 0x0100, 0x0200, STACK
        m.r[i86.SP] = 0xF000
        m.iflag = 1
        m.port_in, m.port_out = self.port_in, self.port_out
        m.traps[CODE * 16 + self.at['clk_begin']] = self.clk_begin
        m.traps[CODE * 16 + self.at['clk_step']] = self.clk_step
        m.traps[0xF0000 + 0x100] = self.bios_irq12
        m.traps[0xF0000 + 0x200] = self.dos_print
        m.traps[0xF0000 + 0x800] = self.bios_irq1
        m.traps[0xF0000 + 0x900] = self.int2f
        self.enhanced = False
        self.asked = 0
        self.psp = 0x1234
        for n, off, seg in ((8, self.at['int08'], CODE), (9, self.at['int09'], CODE),
                            (0x74, self.at['int74'], CODE), (0x21, 0x200, 0xF000),
                            (0x2F, 0x900, 0xF000)):
            m.set16(n * 4, off)
            m.set16(n * 4 + 2, seg)
        m.set16(CODE * 16 + self.at['old09'], 0x800)
        m.set16(CODE * 16 + self.at['old09'] + 2, 0xF000)
        m.set16(CODE * 16 + self.at['old74'], 0x100)
        m.set16(CODE * 16 + self.at['old74'] + 2, 0xF000)
        self.printed = False
        self.max_off = 0
        self.off_since = None

    # ---- traps
    def clk_begin(self, m):
        m.r[i86.BX] = self.t & 0xFFFF
        m.r[i86.DX] = m.hi[i86.DX] = 0
        return 'ret'

    def clk_step(self, m):
        d = (self.t - m.r[i86.BX]) & 0xFFFF
        v = (m.r[i86.DX] | (m.hi[i86.DX] << 16)) + d
        m.r[i86.DX], m.hi[i86.DX] = v & 0xFFFF, (v >> 16) & 0xFFFF
        m.r[i86.BX] = self.t & 0xFFFF
        return 'ret'

    def bios_irq12(self, m):
        """The BIOS's IRQ 12 handler: it reads port 60h whatever is there."""
        kind = self.obf[1] if self.obf else None
        if kind in ('key', 'ack'):
            self.bad.append('the BIOS IRQ 12 handler read a keyboard byte')
        self.read60()
        self.isr12 = self.isr2 = False
        return 'iret'

    def int2f(self, m):
        """INT 2Fh 1600h: 386 enhanced mode's version, or 0. It lets interrupts in and keeps
        no register."""
        self.asked += 1
        assert m.r[i86.AX] == 0x1600
        for r in (i86.BX, i86.CX, i86.DX, i86.SI, i86.DI):
            m.r[r] = 0x5A5A
        m.r[i86.AX] = 0x0A03 if self.enhanced else 0x1600
        return 'iret'

    def dos_print(self, m):
        if m.r[i86.AX] >> 8 == 0x62:    # the program that runs
            m.r[i86.BX] = self.psp
            return 'iret'
        self.printed = True
        return 'iret'

    def flag(self, key):
        return self.m.mem[CODE * 16 + self.at['kbk_shared'] + key]

    # ---- the devices
    def key(self, now=False):
        self.code = self.code % 0x35 + 1
        for c, later in ((self.code, 0), (self.code | 0x80, 0)):
            self.kq.append((c, self.t + later, 'key'))
            self.sent.append(c)
        if now:
            self.kbd_start(True)

    def kbd_start(self, now=False):
        if self.kwire is None and self.kq and not self.ccb & 0x10 and self.obf is None:
            b, at, kind = self.kq.pop(0)
            self.kwire = (b, at, kind, self.t + (0 if now else 1200))

    def update(self):
        t = self.t
        if self.typing and t >= self.next_key:
            self.key()
            self.next_key = t + (43 * MS if 'fast' not in self.variant else 11 * MS)
        if self.ibf and t >= self.ibf[2] and t >= self.stuck_until:
            port, v, at = self.ibf
            self.held_since, self.held = at, t - at
            self.ibf = None
            self.take(port, v)
        if self.reply_at is not None and t >= self.reply_at:
            if self.obf and self.obf[1] == 'key':
                self.bad.append('the command byte overwrote a keyboard byte')
            self.load(self.ccb if self.reply_bad is None else self.reply_bad, 'reply')
            self.reply_bad = None
            self.reply_at = None
        self.kbd_start()
        if self.obf is None:
            pad = bool(self.pq and self.pq[0][0] <= t and not self.ccb & 0x20)
            strm = self.stream and not self.ccb & 0x20 and t >= self.next_stream
            key = self.kwire is not None and self.kwire[3] <= t
            if key and not ((pad or strm) and self.padded < 2):
                b, at, kind, _ = self.kwire
                self.kwire = None
                self.padded = 0
                self.load(b, kind, at)
            elif pad:
                self.padded += 1
                self.load(self.pq.pop(0)[1], 'aux')
            elif strm:
                self.padded += 1
                self.next_stream = t if 'full' in self.variant else t + 2 * MS
                self.load(0x08, 'aux')
        self.lines()

    def load(self, v, kind, at=None):
        self.obf = (v, kind, self.t if at is None else at)

    def lines(self):
        l1 = bool(self.obf and self.obf[1] != 'aux' and self.ccb & 1)
        l12 = bool(self.obf and self.obf[1] == 'aux' and self.ccb & 2)
        if l1 != self.line1:
            self.line1, self.irr1 = l1, l1
        if l12 != self.line12:
            self.line12, self.irr12 = l12, l12
        if self.t >= self.next_tick:
            self.irr0 = True
            self.next_tick += TICK

    def take(self, port, v):
        """The controller takes the byte in its input buffer."""
        if port == 0x64:
            self.pending = v if v in (0x60, 0xD2, 0xD3, 0xD4) else None
            if v == 0xA7:
                self.ccb |= 0x20
            elif v == 0xA8:
                self.ccb &= ~0x20
            elif v == 0xAD:
                self.ccb |= 0x10
            elif v == 0xAE:
                self.ccb &= ~0x10
            elif v == 0x20:
                if self.t - self.held_since > 100 * MS:
                    self.outside = 'a command byte that comes after 100 ms'
                if self.reply_delay is not None:
                    self.reply_at = self.t + self.reply_delay
            return
        cmd, self.pending = self.pending, None
        if cmd == 0x60:
            self.ccb = v
        elif cmd == 0xD4:
            self.ccb &= ~0x20           # a byte to the pad puts its port on
            self.to_pad(v)
        elif cmd == 0xD2:
            self.load(v, 'key')
        elif cmd == 0xD3:
            self.load(v, 'aux')
        else:
            self.ccb &= ~0x10           # a byte to the keyboard puts it on
            self.kq.insert(0, (0xFA, self.t, 'ack'))

    def to_pad(self, v):
        if self.pad_mode == 'dead' or self.pad_mode == 'ignore':
            return
        d = 150 * MS if self.pad_mode == 'late' else MS
        if v == 0xFF:
            self.stream = self.stubborn
            self.pq += [(self.t + d, 0xFA), (self.t + d + 30 * MS, 0xAA),
                        (self.t + d + 30 * MS, 0x00)]
        else:
            if v == 0xF4:
                self.stream = True
            elif v == 0xF5 and not self.stubborn:
                self.stream = False
            self.pq.append((self.t + d, 0xFA))

    # ---- faults
    def inject(self, name):
        t = self.t
        if name == 'key':
            self.key(now=True)
        elif name == 'keys':
            for _ in range(3):
                self.key(now=True)
        elif name in ('stuck5', 'stuck30', 'stuck300', 'dead'):
            n = {'stuck5': 5 * MS, 'stuck30': 30 * MS, 'stuck300': 300 * MS,
                 'dead': 1 << 40}[name]
            self.stuck_until = t + n
            self.excuse = t + n
            if 'biosgive' in self.variant and name != 'dead':
                # one key now, its four writes over 300 ms before the controller is back,
                # and no other: no later AEh of the BIOS's puts the keyboard on again
                self.key(now=True)
                self.stuck_until = self.excuse = t + n + 300 * MS
                self.next_key = self.stuck_until + 500 * MS
            if name == 'dead':
                self.outside = 'the controller takes no command'
                if self.biosad:         # its handlers would wait 100 ms for every key: the
                    self.typing = False     # code they interrupt would never go on
            elif name != 'stuck5' and 'led' not in self.variant:
                pass
        elif name == 'slow3':
            self.slow = 3 * MS
        elif name == 'bad_reply':
            self.reply_bad = 0x30
        elif name == 'reply_late':
            self.reply_delay = 50 * MS
        elif name == 'reply_never':
            self.reply_delay = None
        elif name == 'reply_toolate':
            self.reply_delay = 150 * MS
            self.outside = 'a command byte that comes after 100 ms'
        elif name == 'pad_byte':
            self.pq.insert(0, (t, 0x55))
        elif name == 'pad_stream':
            self.stream = self.stubborn = True
        elif name in ('pad_ignore', 'pad_late', 'pad_dead'):
            self.pad_mode = name[4:]
        elif name == 'isr12':
            self.stuck12 = self.isr12 = self.isr2 = True
        elif name == 'hold12':
            self.hold12 = True
        elif name == 'mask12':
            self.imr2 |= 0x10
        elif name == 'bios_ae':
            self.bios_write(0x64, 0xAE)
        elif name == 'led':
            self.bios_write(0x60, 0xED)
        else:
            raise ValueError(name)

    def bios_write(self, port, v):
        """A write of the BIOS's: it waits for the input buffer up to 100 ms (65,536 reads of
        the status), then writes over what is there. The BIOS of the variant 'biosgive'
        gives its byte up then, that of 'biosad' at once, without a wait."""
        start = self.t
        end = start + (0 if 'biosad' in self.variant else 100 * MS)
        while self.ibf is not None and self.t < end:
            self.t += 2
            self.update()
        if self.ibf is not None and self.variant & {'biosad', 'biosgive'}:
            return
        busy = max(self.held, self.t - start)
        if port == 0x60 and self.pending is not None and busy <= 20 * MS:
            # beyond 20 ms record 0058 names it: the keyboard has to work on all the same
            self.bad.append('a byte of the BIOS was taken as the data of command %02X'
                            % self.pending)
        self.ibf = [port, v, self.t + 4]

    # ---- ports, as the driver sees them
    def access(self):
        if self.fault and self.accesses == self.fault[0]:
            if self.fault[1] in ('bios_ae', 'led'):
                self.bios_due = self.fault[1]   # the BIOS runs where interrupts are on
            else:
                self.inject(self.fault[1])
        self.accesses += 1

    bios_due = None

    def port_in(self, port):
        self.t += 2
        if port == 0x80:
            self.update()
            return 0xFF
        self.access()
        self.update()
        v = self.answer(port)
        self.sigs.append((port, 0, v, self.m.start))
        return v

    def answer(self, port):
        if port == 0x64:
            st = 0x04
            if self.obf:
                st |= 0x01 | (0x20 if self.obf[1] == 'aux' else 0)
            if self.ibf:
                st |= 0x02
            return st
        if port == 0x60:
            if self.obf and self.obf[1] in ('key', 'ack'):
                self.bad.append('the driver read a keyboard byte (%02X) at CS:%04X'
                                % (self.obf[0], self.m.start))
            v = self.read60()
            return v
        if port == 0x21:
            return self.imr1
        if port == 0xA1:
            return self.imr2
        if port == 0xA0:
            return (0x10 if self.isr12 else 0) if self.read_isr else (0x10 if self.irr12 else 0)
        raise i86.Unsupported('IN %02X' % port)

    def port_out(self, port, v):
        self.t += 2
        self.access()
        self.update()
        self.sigs.append((port, 1, v, self.m.start))
        st = self.flag(1)
        if port == 0x64 and v in (0xA8, 0xD4) and st & 1 and not st & 0x80:
            self.bad.append('%02X sent after the stand-down: the pad\'s port put on' % v)
        if port in (0x60, 0x64):
            if self.ibf is not None:
                self.bad.append('%02X written to port %02X with the input buffer full'
                                % (v, port))
            self.ibf = [port, v, self.t + self.slow]
        elif port == 0x20:
            if self.isr0:
                self.isr0 = False
            elif self.isr1:
                self.isr1 = False
            else:
                self.isr2 = self.stuck12
        elif port == 0xA0:
            if v == 0x20:
                self.isr12 = self.stuck12
            else:
                self.read_isr = v == 0x0B
        elif port in (0x40, 0x43):
            pass                        # the clock's ideal here: clk_begin and clk_step
        elif port == 0x21:
            self.imr1 = v
        elif port == 0xA1:
            self.imr2 = v
        else:
            raise i86.Unsupported('OUT %02X' % port)
        self.lines()

    def read60(self):
        if self.obf:
            self.last60 = self.obf[0]
            self.obf = None
            self.lines()
        return self.last60

    # ---- the BIOS's IRQ 1
    def bios_irq1(self, m):
        kind = self.obf[1] if self.obf else None
        at = self.obf[2] if self.obf else 0
        if self.biosad:
            self.bios_write(0x64, 0xAD)
        v = self.read60()
        self.t += 20
        if kind == 'key':
            self.got.append(v)
            late = self.t - max(at, self.excuse)
            limit = START_LIMIT if self.starting else RUN_LIMIT
            if late > limit:
                self.bad.append('key %02X came after %d ms' % (v, late // MS))
            if 'led' in self.variant and v == 0x05:
                self.bios_write(0x60, 0xED)
        elif kind != 'ack':
            self.bad.append('the BIOS read %02X, which no key sent (%s)' % (v, kind))
        if self.biosad:
            self.t += 8
            self.update()
            self.bios_write(0x64, 0xAE)
        self.isr1 = False               # its end of interrupt
        return 'iret'

    starting = False

    # ---- the processor
    def deliver(self):
        """One interrupt, if one is due and the flag lets it, by its vector."""
        if not self.m.iflag:
            return False
        if self.bios_due and self.ibf is None:
            self.inject(self.bios_due)
            self.bios_due = None
        if self.irr0 and not self.isr0 and not self.imr1 & 1:
            self.irr0, self.isr0 = False, True
            self.m.interrupt(8)
            return True
        if self.isr0 or self.isr1:
            return False
        if self.irr1 and not self.imr1 & 2:
            self.irr1, self.isr1 = False, True
            self.m.interrupt(9)
            return True
        if self.irr12 and not self.hold12 and not self.imr2 & 0x10 and not self.imr1 & 4 and not self.isr2 and not self.isr12:
            self.irr12, self.isr12, self.isr2 = False, True, True
            self.m.interrupt(0x74)
            return True
        return False

    def one(self):
        m = self.m
        a = m.lin(m.s[i86.CS], m.ip)
        sti = m.mem[a] == 0xFB and not m.iflag
        m.step()
        self.t += 1
        self.update()
        if m.iflag:
            if self.off_since is not None:
                self.max_off = max(self.max_off, self.t - self.off_since)
                self.off_since = None
        elif self.off_since is None:
            self.off_since = self.t
        if not sti and not (m.ip == RET and m.s[i86.CS] == CODE):
            self.deliver()              # the code interrupted goes on first

    def call(self, name, iflag=1, **regs):
        m = self.m
        saved = (m.s[i86.CS], m.ip, m.iflag, list(m.r))
        for k, v in regs.items():
            m.r[i86.NAMES.index(k)] = v
        sp = m.r[i86.SP]
        m.s[i86.CS], m.ip, m.iflag = CODE, RET, iflag
        m.push(RET)
        m.ip = self.at[name]
        n = 0
        while not (m.ip == RET and m.s[i86.CS] == CODE and m.r[i86.SP] == sp):
            self.one()
            n += 1
            if n > 1500000:
                raise Stop('%s did not return' % name)
        out = (m.cf, m.zf, m.r[i86.AX])
        m.s[i86.CS], m.ip, m.iflag = saved[0], saved[1], saved[2]
        m.r = saved[3]
        return out

    def idle(self, ms):
        m = self.m
        end = self.t + ms * MS
        m.s[i86.CS], m.ip, m.iflag = CODE, RET, 1
        while self.t < end:
            self.update()
            if self.deliver():
                n = 0
                while not (m.ip == RET and m.s[i86.CS] == CODE):
                    self.one()
                    n += 1
                    if n > 1500000:
                        raise Stop('an interrupt handler did not return')
                continue
            due = [end, self.next_tick]
            if self.typing:
                due.append(self.next_key)
            if self.ibf:
                due.append(max(self.ibf[2], self.stuck_until))
            if self.reply_at is not None:
                due.append(self.reply_at)
            if self.obf is None:
                if self.kwire:
                    due.append(self.kwire[3])
                if not self.ccb & 0x20:
                    if self.pq:
                        due.append(self.pq[0][0])
                    if self.stream:
                        due.append(self.next_stream)
            later = [d for d in due if d > self.t]
            self.t = min(later) if later else self.t + MS

    # ---- the core: one call, as README.md has the loader make it
    def core(self, what, *args):
        self.call('kbw_enter', iflag=0)
        base = CODE * 16 + self.at['kbk_shared']
        shared = (ctypes.c_ubyte * 6).in_dll(self.lib, 'host_shared')
        shared[:] = self.m.mem[base:base + 6]
        self.off_since = None
        t0 = self.t
        r = what(*args)
        self.core_off = max(getattr(self, 'core_off', 0), self.t - t0)
        self.m.mem[base + 3] = shared[3]
        self.m.mem[base + 4] = shared[4]
        self.m.mem[base + 5] = shared[5]
        self.call('kbw_leave', iflag=0)
        return r

    core_off = 0


INB = ctypes.CFUNCTYPE(ctypes.c_uint8, ctypes.c_uint16)
OUTB = ctypes.CFUNCTYPE(None, ctypes.c_uint16, ctypes.c_uint8)
DELAY = ctypes.CFUNCTYPE(None, ctypes.c_uint32)
current = None


def _delay(us):
    current.t += us * MS // 1000 + 1
    current.update()


CALLBACKS = (INB(lambda p: current.port_in(p)), OUTB(lambda p, v: current.port_out(p, v)),
             DELAY(_delay))


# ---- the scenarios: the loader's and the core's order of calls

def command(md, c):
    """One command to the pad, asked again with interrupts on where a keyboard byte was in
    the way (kbc.c refuses then)."""
    for _ in range(4):
        r = md.core(md.lib.host_command, c)
        if r != -1:
            break
        md.idle(5)
    return r


def core_begin(md):
    """The core takes up the shared block, as ent_init does."""
    md.lib.host_reset()
    base = CODE * 16 + md.at['kbk_shared']
    shared = (ctypes.c_ubyte * 6).in_dll(md.lib, 'host_shared')
    shared[:] = md.m.mem[base:base + 6]
    md.lib.kbk_core_init(0)


def start(md, fail=False):
    """CONFIG.SYS: the budget, the transaction, the core's probe, the streaming."""
    md.starting = True
    lib = md.lib
    if md.call('kbi_start')[0]:
        md.call('kbi_end', ax=1)
        md.starting = False
        return False
    cf, _, al = md.call('kbk_open', bx=1)
    ok = not cf
    if ok:
        core_begin(md)
        ok = command(md, 0xFF) == 0
    if ok:
        md.idle(60)                     # the reset's answer, taken by later calls
        md.imr2 &= ~0x10
        md.idle(1)
        ok = command(md, 0xF4) == 0
    if fail or not ok:
        silent = md.pad_mode == 'ok' and not md.stream and ok
        md.call('kbk_close', cx=1 if silent else 0)
        md.call('kbi_end', ax=1)
    else:
        md.imr2 &= ~0x10
        md.call('kbi_end', ax=0)
    md.starting = False
    md.started = ok and not fail
    return md.started


def sc_start(md):
    start(md)
    md.idle(700)


def sc_nopad(md):
    md.pad_mode = 'dead'
    start(md)
    md.idle(500)


def sc_refused(md):
    start(md, fail=True)
    md.idle(300)


def sc_masked(md):
    """Another program masks IRQ 12 while the pad streams: the watch, three times, the
    stand-down, and then a BIOS client that turns the port on."""
    start(md)
    md.idle(100)
    md.imr2 |= 0x10
    md.stream = md.stubborn = True
    md.idle(4500)
    bios_client(md)


def bios_client(md):
    cf = md.call('kbw_pass', ax=0xC200, bx=0x0100)[0]
    if cf:
        md.stream = True
        md.bios_write(0x64, 0xA8)
        md.ccb |= 2
        md.imr2 &= ~0x10
        md.idle(300)


def sc_poll(md):
    """The core sets the pad up again while the machine runs, the pad streaming."""
    start(md)
    md.stream = True
    md.idle(200)
    for c in (0xF5, 0xFF, 0xF4):
        command(md, c)
        md.idle(90)
    md.idle(300)


def sc_down(md):
    start(md)
    md.stream = md.stubborn = True
    md.idle(100)
    md.call('kbk_standdown', iflag=1)
    md.idle(200)
    command(md, 0xF4)
    md.idle(200)
    bios_client(md)


def sc_windows(md):
    """1605h gives the port back, a BIOS client uses it, 1606h takes it again."""
    start(md)
    md.stream = True
    md.idle(100)
    md.stream = False
    md.call('kbk_close', cx=1, iflag=0)
    md.idle(100)
    bios_client(md)
    md.stream = False
    md.idle(100)
    cf = md.call('kbk_open', bx=1, iflag=0)[0]
    if not cf:
        command(md, 0xF4)
        md.imr2 &= ~0x10
    md.idle(300)


def sc_drain(md):
    """The queue drain: a pass is made with interrupts off and both buffers empty."""
    start(md)
    md.idle(50)
    for cmd, data in ((0xD4, 0xF4), (0xD4, 0xF2), (0xD4, 0xF4)):
        m = md.m
        for _ in range(50):
            m.iflag = 0
            md.update()
            if md.obf is None and md.ibf is None:
                if not md.call('kbk_write', iflag=0, ax=cmd << 8 | data)[0]:
                    break
            md.idle(3)
        md.idle(40)
    md.idle(300)


SCENARIOS = {'start': sc_start, 'nopad': sc_nopad, 'refused': sc_refused,
             'masked': sc_masked, 'poll': sc_poll, 'down': sc_down,
             'windows': sc_windows, 'drain': sc_drain}
FAULTS = ('key', 'keys', 'stuck5', 'stuck30', 'stuck300', 'dead', 'reply_late',
          'reply_never', 'reply_toolate', 'pad_byte', 'pad_stream', 'pad_ignore', 'pad_late',
          'pad_dead', 'isr12', 'hold12', 'mask12', 'bios_ae', 'led', 'slow3', 'bad_reply')
VARIANTS = ((), ('biosad',), ('bioswait',), ('biosgive',), ('led',), ('fast',))


def run(image, lib, scenario, fault=None, variant=()):
    global current
    md = current = Model(image, lib, fault, variant)
    lib.host_reset()
    try:
        SCENARIOS[scenario](md)
        md.typing = False
        md.idle(1200)
        if not md.outside and md.excuse + 1100 * MS > md.t:
            md.idle(1100 + (md.excuse - md.t) // MS)
        end = md.t + RUN_LIMIT          # a key sent in the run's last moment is on its way
        while md.t < end and (md.kq or md.kwire or md.obf and md.obf[1] == 'key'):
            md.idle(5)
        judge(md)
    except (Stop, i86.Unsupported) as e:
        md.bad.append(str(e))
    if md.outside:
        md.bad = [b for b in md.bad if 'did not return' in b]
    return md


def judge(md):
    bad = md.bad
    if md.got != md.sent:
        n = next((i for i, (a, b) in enumerate(zip(md.got, md.sent)) if a != b),
                 min(len(md.got), len(md.sent)))
        bad.append('keys: %d sent, %d read, the first difference at %d'
                   % (len(md.sent), len(md.got), n))
    if md.ccb & 0x10:
        bad.append('the keyboard is left disabled')
    if (md.ccb ^ md.ccb0) & 0xC5:
        bad.append('the command byte %02X, %02X before' % (md.ccb, md.ccb0))
    if md.core_off > 210 * MS and not md.stuck_until:
        bad.append('a call into the core held interrupts off for %d ms' % (md.core_off // MS))


def build(args, src):
    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    table = 'entries:\n        dw %s\n' % ', '.join(
        n if n != 'kbi_start_at' else 'kbi_start' for n in NAMES)
    text = (HERE / 'lapkbc.asm').read_text().replace('; INT 08h:', table + '; INT 08h:', 1)
    (work / 'stub.asm').write_text(text)
    subprocess.run([args.nasm, '-f', 'bin', '-I%s/' % src, '-o', str(work / 'stub.bin'),
                    str(work / 'stub.asm')], check=True)
    w = Path(args.winhid) / 'src'
    subprocess.run(['gcc', '-shared', '-fPIC', '-O1', '-std=gnu99', '-D__cdecl=',
                    '-DRDCH_DOS_RESIDENT', '-include', 'string.h', '-I%s/core/ps2/dos9x' % w,
                    '-I%s/dos/core' % w, '-I%s/core/host' % w, '-I%s/include' % w,
                    '-I%s' % src, '-o', str(work / 'kbc.so'), str(HERE / 'kbchost.c')],
                   check=True)
    return (work / 'stub.bin').read_bytes(), load(work / 'kbc.so')


def load(path):
    lib = ctypes.CDLL(str(Path(path).resolve()))
    lib.host_init(*CALLBACKS)
    return lib


shared_state = {}


def worker(stub, so):
    """A worker that was not forked loads the image and the library itself."""
    if 'built' not in shared_state:
        shared_state['built'] = (Path(stub).read_bytes(), load(so))


def one_job(job):
    image, lib = shared_state['built']
    scenario, variant, fault = job
    md = run(image, lib, scenario, fault, variant)
    return job, md.bad[:3], bool(md.outside)


def positions(sigs):
    """Every access that is a step of its own: of the accesses made by the same instruction
    with the same answer after the same access, the first three, then every 200th (the
    polls of a wait, and the pad's stream byte after byte)."""
    seen, out = {}, []
    for k, sig in enumerate(sigs):
        key = (sig, sigs[k - 1][:3] if k else None)
        n = seen[key] = seen.get(key, 0) + 1
        if n <= 3 or not n % 200:
            out.append(k)
    return out


def sweep(image, lib, jobs, scenarios=tuple(SCENARIOS), faults=FAULTS, stride=1,
          stop_early=False, swept=((),), verbose=False,\
          part=(0, 1), files=None):
    """Every scenario without a fault, then with every fault at every access."""
    shared_state['built'] = (image, lib)
    todo, base_fail = [], []
    for s in scenarios:
        for v in VARIANTS:
            md = run(image, lib, s, None, v)
            if md.bad:
                base_fail.append(((s, v, None), md.bad[:3]))
            if v in swept:
                todo += [(s, v, (k, f)) for k in positions(md.sigs)[::stride] for f in faults]
    if base_fail and stop_early:
        return base_fail, 0, 0, 0
    fails, outside, n = base_fail, 0, 0
    todo = todo[part[0]::part[1]]
    if files:
        ctx = multiprocessing.get_context('spawn')
        pool = ctx.Pool(jobs, worker, files)
    else:
        pool = multiprocessing.get_context('fork').Pool(jobs)
    with pool:
        for job, bad, out in pool.imap_unordered(one_job, todo, chunksize=16):
            n += 1
            outside += out
            if verbose and not n % 1000:
                print('%d of %d runs, %d failed' % (n, len(todo), len(fails)), flush=True)
            if bad:
                if verbose and len(fails) < 60:
                    print('FAIL', job, '; '.join(bad), flush=True)
                fails.append((job, bad))
                if stop_early:
                    pool.terminate()
                    break
    places = len({(j[0], j[1], j[2][0]) for j in todo})
    return fails, places, n, outside


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--nasm', default='nasm')
    ap.add_argument('--winhid')
    ap.add_argument('--work')
    ap.add_argument('--prebuilt', nargs=2, metavar=('STUB', 'LIB'),
                    help='the assembled stub and the compiled library, made elsewhere')
    ap.add_argument('--part', default='0/1', help='I/N: the I-th of N parts of the runs')
    ap.add_argument('--src', default=str(REPO / 'src' / 'builtin' / 'dos'))
    ap.add_argument('--jobs', type=int, default=2)
    ap.add_argument('--stride', type=int, default=1)
    ap.add_argument('--only', action='append', help='a scenario')
    ap.add_argument('--variant', action='append', choices=['biosad', 'bioswait', 'biosgive', 'led', 'fast'],
                    help='sweep the faults under this variant instead of the plain one')
    args = ap.parse_args()
    if args.prebuilt:
        image, lib = Path(args.prebuilt[0]).read_bytes(), load(args.prebuilt[1])
    else:
        image, lib = build(args, args.src)
    scen = tuple(args.only) if args.only else tuple(SCENARIOS)
    swept = tuple((v,) for v in args.variant) if args.variant else ((),)
    fails, places, n, outside = sweep(image, lib, args.jobs, scen, stride=args.stride,
                                      swept=swept, verbose=True,
                                      part=tuple(map(int, args.part.split('/'))),
                                      files=args.prebuilt)
    for job, bad in sorted(fails, key=repr)[:20]:
        print('FAIL', job, '; '.join(bad))
    at = {name: struct.unpack_from('<H', image, 2 * i)[0] for i, name in enumerate(NAMES)}
    print('resident %d bytes (rdculapk.inc), INIT %d bytes (rdculapj.inc)'
          % (at['kbi_start'] - at['kbk_shared'], at['clk_begin'] - at['kbi_start']))
    print('%d fault positions, %d runs, %d of them outside the rule, %d failed'
          % (places, n, outside, len(fails)))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
