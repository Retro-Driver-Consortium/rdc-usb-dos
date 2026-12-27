#!/usr/bin/env python3
"""Run the Windows UART interrupt entry and DOS vector helpers on i86.Machine.

    python comisrtest.py --nasm EXE --work DIR

The service trap uses the driver's far cdecl frame. DOS and the two PICs
are modeled at their entry points. Each altered source must assemble and
then fail a check or stop the machine. Flag checks cover CF, ZF, SF,
OF, DF and IF. The machine does not keep PF, AF or TF.
Python 3 standard library only.
"""

import argparse
from pathlib import Path
import struct
import subprocess
import sys

import i86


SRC = Path(__file__).resolve().parents[2] / 'src' / 'comm' / 'rdcucomi.asm'
CODE, DATA, SERVICE = 0x1000, 0x2000, 0x3000
DOS = (0xF000, 0x2100)
RETURN = (0x4000, 0x1234)
REGS = dict(zip(i86.NAMES, (0x1234, 0x2345, 0x3456, 0x4567, 0xFFE0, 0x5678, 0x6789, 0x789A)))
SEGS = {'ds': 0x5100, 'es': 0x5200, 'ss': 0x5300}
FLAGS = 0x0EC3
SWEEP_LIMIT = 4
PORTS = ((0x6100, 0xCAFE), (0x6200, 0xBEEF), (0x6100, 0xBABE))


class Failure(Exception):
    pass


def vector(irq):
    return irq + (0x08 if irq < 8 else 0x68)


def mask_port(irq):
    return 0x21 if irq < 8 else 0xA1


def bit(irq):
    return 1 << (irq & 7)


class Checks:
    count = 0

    def eq(self, what, got, want):
        self.count += 1
        if got != want:
            raise Failure('%s: got %r, expected %r' % (what, got, want))


class Rig:
    def __init__(self, binary, checks):
        self.check = checks.eq
        self.install, self.remove, self.guard, self.stack, self.top, service, self.detach_all = struct.unpack_from(
            '<7H', binary)
        self.events = []
        self.pending = {}
        self.reassert = None
        self.nested = None
        self.old_eoi = set()
        self.masks = {0x21: 0x51, 0xA1: 0xAA}
        self.isr = {0x20: 0, 0xA0: 0}
        self.read_isr = {0x20: False, 0xA0: False}
        m = self.m = i86.Machine()
        m.put(m.lin(CODE, 0), binary)
        m.put(m.lin(DATA, 0), binary)
        m.port_in = self.pic_in
        m.port_out = self.pic_out
        self.put_vector(0x21, DOS)
        m.traps[m.lin(*DOS)] = self.dos
        m.traps[m.lin(SERVICE, service)] = self.service
        for irq in range(1, 16):
            self.put_vector(vector(irq), self.old(irq))
            m.traps[m.lin(*self.old(irq))] = lambda m, irq=irq: self.chain(m, irq)

    @staticmethod
    def old(irq):
        return (0xC100 + irq, 0x1000 + irq)

    def put_vector(self, n, addr):
        self.m.set16(n * 4, addr[1])
        self.m.set16(n * 4 + 2, addr[0])

    def get_vector(self, n):
        return (self.m.get16(n * 4 + 2), self.m.get16(n * 4))

    def pic_in(self, port):
        self.check('IF during PIC read', self.m.iflag, 0)
        if port in self.masks:
            return self.masks[port]
        self.check('PIC status read port', port in self.isr, True)
        self.check('ISR selected before status read', self.read_isr[port], True)
        self.events.append(('isr', port, self.isr[port]))
        return self.isr[port]

    def pic_out(self, port, value):
        self.check('IF during PIC write', self.m.iflag, 0)
        if port in self.masks:
            self.masks[port] = value
            self.events.append(('mask', port, value))
        else:
            self.check('PIC command port', port in self.isr, True)
            if value in (0x0A, 0x0B):
                self.read_isr[port] = value == 0x0B
                self.events.append(('ocw3', port, value))
            else:
                if value == 0x20:
                    # Fixed priority: the lowest IRQ number in service wins.
                    level = self.isr[port] & -self.isr[port]
                else:
                    self.check('specific EOI command', value & 0xF8, 0x60)
                    level = bit(value)
                    self.check('EOI for an in-service level', self.isr[port] & level, level)
                self.isr[port] &= ~level
                self.events.append(('eoi', port, value))

    def chain(self, m, irq):
        self.events.append(('chain', m.s[i86.CS], m.ip))
        regs = dict(REGS, sp=REGS['sp'] - 6)
        self.check('chain entry registers and interrupt stack pointer',
                   m.r, [regs[k] for k in i86.NAMES])
        self.check('chain entry data and stack segments',
                   [m.s[i86.SEGNAMES.index(k)] for k in SEGS], list(SEGS.values()))
        self.check('chain entry live flags', m.flags(), self.entry_flags & ~0x0200)
        frame = m.lin(m.s[i86.SS], m.r[i86.SP])
        self.check('chain has original interrupt frame',
                   [m.get16(frame + off) for off in (0, 2, 4)],
                   [RETURN[1], RETURN[0], self.entry_flags])
        self.check('guard cleared before chaining', m.mem[m.lin(DATA, self.guard)], 0)
        if irq in self.old_eoi:
            if irq >= 8:
                self.pic_out(0xA0, 0x20)
            self.pic_out(0x20, 0x20)
        return 'iret'

    def dos(self, m):
        fn, n = m.reg8(4), m.reg8(i86.AX)
        self.check('DOS get/set vector function', fn in (0x35, 0x25), True)
        self.check('DOS serial interrupt vector',
                   n in [vector(irq) for irq in range(1, 16)], True)
        irq = n - (8 if n < 0x70 else 0x68)
        self.check('mask set across DOS vector operation', self.masks[mask_port(irq)] & bit(irq),
                   bit(irq))
        self.check('IF across DOS vector operation', m.iflag, 0)
        if fn == 0x35:
            m.s[i86.ES], m.r[i86.BX] = self.get_vector(n)
            self.events.append(('get', n))
        else:
            addr = (m.s[i86.DS], m.r[i86.DX])
            self.put_vector(n, addr)
            self.events.append(('set', n, addr))
        return 'iret'

    def service(self, m):
        ss, sp = m.s[i86.SS], m.r[i86.SP]
        self.check('C data segment', m.s[i86.DS], DATA)
        self.check('C stack segment', ss, DATA)
        self.check('C stack within the reserved space', self.stack <= sp < self.top - 8, True)
        self.check('C called with IF clear', m.iflag, 0)
        self.check('C called with DF clear', m.df, 0)
        self.check('guard held throughout C call', m.mem[m.lin(DATA, self.guard)], 1)
        word = lambda off: m.get16(m.lin(ss, sp + off))
        self.check('far return segment on C stack', word(2), CODE)
        port = (word(6), word(4))
        self.check('far C argument names a port record', port in PORTS, True)
        m.mem[m.lin(*port)] = 0          # rdcu_ur_isr starts by clearing retry_irq
        ready = self.pending.get(port, 0)
        if ready > 0:
            self.pending[port] -= 1
        if ready and self.reassert and port == self.reassert[0]:
            self.pending[self.reassert[1]] = 1
        self.events.append(('call', port, bool(ready)))
        if self.nested is not None:
            irq = self.nested
            self.nested = None
            regs, segs = m.r[:], m.s[:]
            flags, ip = m.flags(), m.ip
            events = self.events[:]
            m.interrupt(vector(irq))
            self.run_to((segs[i86.CS], ip))
            self.check('nested entry neither walks nor acknowledges', self.events, events)
            self.check('nested entry preserves registers, stack and flags',
                       (m.r, m.s, m.flags()), (regs, segs, flags))
            self.check('nested entry leaves guard held', m.mem[m.lin(DATA, self.guard)], 1)
        m.r[i86.AX] = bool(ready)
        m.r[i86.BX], m.r[i86.CX], m.r[i86.DX] = 0x123, 0x234, 0x345
        m.s[i86.ES] = 0x4321
        m.cf = 0
        return 'retf'

    def run_to(self, addr):
        for _ in range(2000):
            if (self.m.s[i86.CS], self.m.ip) == addr:
                return
            self.m.step()
        raise Failure('entry did not return in 2000 instructions')

    def helper(self, entry, irq, port, ok=1, flags=FLAGS, probe=0):
        m = self.m
        regs = dict(REGS, ax=irq, bx=port[1], dx=port[0])
        if entry == self.install:
            regs['cx'] = probe
        m.r[:] = [regs[k] for k in i86.NAMES]
        segs = dict(SEGS, cs=CODE)
        m.s[:] = [segs[k] for k in i86.SEGNAMES]
        m.setflags(flags)
        m.push(RETURN[0])
        m.push(RETURN[1])
        m.ip = entry
        self.run_to(RETURN)
        regs['ax'], segs['cs'] = ok, RETURN[0]
        self.check('helper preserves registers and flags outside AX',
                   (m.r, m.s, m.flags()),
                   ([regs[k] for k in i86.NAMES], [segs[k] for k in i86.SEGNAMES], flags))

    def irq(self, irq, calls, flags=FLAGS, *, chain=False, spurious=False, retry=()):
        before = len(self.events)
        self.entry_flags = flags
        previous_isr = self.isr.copy()
        pic = mask_port(irq) - 1
        if irq >= 8:
            self.isr[0x20] |= bit(2)
        if not spurious:
            self.isr[pic] |= bit(irq)

        want = []
        if irq in (7, 15):
            want += [('ocw3', pic, 0x0B), ('isr', pic, self.isr[pic]), ('ocw3', pic, 0x0A)]
        want += [('call', p, active) for p, active in calls]
        if chain:
            want.append(('chain', *self.old(irq)))
            if irq >= 8:
                want.append(('eoi', 0xA0, 0x20))
            want.append(('eoi', 0x20, 0x20))
        elif not spurious or irq == 15:
            if irq >= 8 and not spurious:
                want.append(('eoi', 0xA0, 0x60 + irq - 8))
            want.append(('eoi', 0x20, 0x62 if irq >= 8 else 0x60 + irq))

        out = self.m.int_call(vector(irq), REGS, SEGS, RETURN, flags=flags, limit=2000)
        self.check('IRQ preserves registers, segments, stack and modeled flags', out,
                   dict(REGS, **SEGS, cs=RETURN[0], flags=flags))
        self.check('only the delivered IRQ and its cascade leave service', self.isr, previous_isr)
        self.check('IRQ status reads, service, EOI count and chain order',
                   self.events[before:], want)
        self.check('both PICs select IRR after the IRQ', self.read_isr, {0x20: False, 0xA0: False})
        self.check('guard cleared after outer IRQ', self.m.mem[self.m.lin(DATA, self.guard)], 0)
        self.check('retry flags match the ports needing a timer drain',
                   [self.m.mem[self.m.lin(*port)] for port in PORTS],
                   [int(port in retry) for port in PORTS])


def absent_handler(_machine):
    raise Failure('IRQ reached the absent handler')


def suite(binary):
    checks = Checks()
    first, second, third = PORTS

    for irq in (4, 10):
        p, n = mask_port(irq), vector(irq)
        r = Rig(binary, checks)
        original = r.masks[p] & ~bit(irq)
        r.masks[p] = original | bit(irq)
        r.helper(r.install, irq, first, probe=0x100 | original)
        r.check('probe install leaves the IRQ masked', r.masks[p], original | bit(irq))
        r.masks[p] = original
        r.old_eoi.add(irq)
        r.irq(irq, [(first, False)], chain=True)
        if irq == 4:
            r.masks[p] |= bit(irq)
            r.helper(r.install, irq, second, probe=0x100 | original)
            r.check('shared probe install leaves the IRQ masked', r.masks[p], original | bit(irq))
            r.masks[p] = original
            r.irq(irq, [(first, False), (second, False)], chain=True)
            r.helper(r.remove, irq, second)
        r.helper(r.remove, irq, first)
        r.check('probe close restores the pre-probe mask', r.masks[p], original)
        r.check('probe close restores the old vector', r.get_vector(n), r.old(irq))

    irq, p, n = 4, mask_port(4), vector(4)
    for old_offset in (0, 0x1234):
        r = Rig(binary, checks)
        r.masks[p] &= ~bit(irq)
        initial = r.masks[p]
        old = (0, old_offset)
        r.put_vector(n, old)
        r.m.traps[r.m.lin(*old)] = absent_handler
        r.helper(r.install, irq, first)
        r.pending[first] = 1
        r.irq(irq, [(first, True)])
        r.irq(irq, [(first, False)])

        for operation, helper in (('last close', r.remove),
                                  ('detach-all with port open', r.detach_all)):
            r.events.clear()
            r.helper(helper, irq, first)
            r.check(operation + ' restores the exact zero-segment vector', r.get_vector(n), old)
            r.check(operation + ' restores the vector while masked', r.events,
                    [('mask', p, initial | bit(irq)), ('set', n, old), ('mask', p, initial)])
            r.helper(r.install, irq, first)

        r.helper(r.remove, irq, first)
        r.helper(r.detach_all, 0, first)
        r.check('detach-all after close leaves the exact zero-segment vector', r.get_vector(n), old)
        r.check('detach-all after close leaves no driver code vectors',
                [i for i in range(256) if r.get_vector(i)[0] == CODE], [])

    for irq in (4, 12):
        for originally_masked in (False, True):
            r = Rig(binary, checks)
            p = mask_port(irq)
            if originally_masked:
                r.masks[p] |= bit(irq)
            else:
                r.masks[p] &= ~bit(irq)
                r.old_eoi.add(irq)
            r.helper(r.install, irq, first)

            # Keep a lower-priority level in service through both deliveries.
            # On a slave IRQ, exercise the same condition on the master too.
            background = (0x20, 0xA0) if irq >= 8 else (0x20,)
            for pic in background:
                r.isr[pic] |= bit(6)
            r.pending[first] = 1
            for ready in (True, False):
                r.irq(irq, [(first, ready)], flags=FLAGS & ~0x200,
                      chain=not originally_masked)
            for pic in reversed(background):
                r.pic_out(pic, 0x66)
            r.check('no ISR bits left after the background IRQs finish',
                    r.isr, {0x20: 0, 0xA0: 0})

    for irq in range(1, 16):
        for originally_masked in (False, True):
            r = Rig(binary, checks)
            p, n, b = mask_port(irq), vector(irq), bit(irq)
            other = 0xA1 if p == 0x21 else 0x21
            if irq >= 8 and originally_masked:
                r.masks[other] |= bit(2)
            other_mask = r.masks[other]
            initial = (r.masks[p] & ~b) | (b if originally_masked else 0)
            r.masks[p] = initial
            if not originally_masked:
                r.old_eoi.add(irq)
            r.helper(r.install, irq, PORTS[0])
            active = r.get_vector(n)
            r.check('installed code segment', active[0], CODE)
            order = [('mask', p, initial | b), ('get', n), ('set', n, active),
                     ('mask', p, initial & ~b)]
            if irq >= 8:
                order.append(('mask', other, other_mask & ~bit(2)))
            r.check('first installation order', r.events, order)
            if irq >= 8:
                r.check('slave install unmasks master IRQ 2', r.masks[0x21] & bit(2), 0)
            if irq not in (3, 4):
                before = r.events[:]
                r.helper(r.install, irq, PORTS[1], ok=0)
                r.check('reject sharing other IRQs', r.events, before)
            r.pending[PORTS[0]] = 1
            r.irq(irq, [(PORTS[0], True)], flags=0x0002 if originally_masked else FLAGS,
                  chain=not originally_masked)
            r.irq(irq, [(PORTS[0], False)], flags=0x0002 if originally_masked else FLAGS,
                  chain=not originally_masked)
            if irq in (7, 15):
                # An unrelated ISR bit is insufficient to make IRQ 7 or 15 genuine.
                r.isr[p - 1] |= bit(1)
                r.pending[PORTS[0]] = 1
                r.irq(irq, [], flags=FLAGS & ~0x200, spurious=True)
                r.check('spurious entry leaves UART pending', r.pending[PORTS[0]], 1)
                r.pic_out(p - 1, 0x61)
                r.check('no ISR bits left after the background IRQ finishes',
                        r.isr, {0x20: 0, 0xA0: 0})

            # Other software may change a neighboring line while this IRQ is owned.
            r.masks[p] ^= 1 << ((irq + 1) & 7)
            open_mask = r.masks[p]
            r.events.clear()
            r.helper(r.remove, irq, PORTS[0], flags=0x0403)
            restored = (open_mask & ~b) | (initial & b)
            order = [('mask', p, open_mask | b), ('set', n, r.old(irq)), ('mask', p, restored)]
            if irq >= 8:
                order.append(('mask', other, other_mask))
            r.check('last removal order', r.events, order)
            r.check('old vector restored', r.get_vector(n), r.old(irq))
            r.check('old mask bit restored, other mask bits kept', r.masks,
                    {p: restored, other: other_mask})
            r.events.clear()
            r.helper(r.remove, irq, PORTS[0], ok=0)
            r.check('second removal has no effects', r.events, [])
            newer = (0xFA00, 0x2000 + irq)
            r.put_vector(n, newer)
            r.helper(r.install, irq, PORTS[0])
            r.helper(r.remove, irq, PORTS[0])
            r.check('reopen restores newly saved vector', r.get_vector(n), newer)

    for irq in (3, 4):
        for p, q in ((first, second), (first, third)):
            r = Rig(binary, checks)
            r.masks[0x21] &= ~bit(irq)
            r.old_eoi.add(irq)
            r.helper(r.install, irq, p)
            before = r.events[:]
            r.helper(r.install, irq, p, ok=0)
            r.helper(r.install, irq, q)
            r.helper(r.install, irq, next(port for port in PORTS if port not in (p, q)), ok=0)
            r.check('sharing leaves vector and mask alone', r.events, before)

            for ready in ((True, True), (True, False), (False, True), (False, False)):
                r.pending = dict(zip((p, q), ready))
                calls = list(zip((p, q), ready))
                if any(ready):
                    calls += [(p, False), (q, False)]
                r.irq(irq, calls, chain=True)
            # Work on the later port can leave the already visited first port pending.
            r.reassert = (q, p)
            r.pending = {q: 1}
            r.irq(irq, [(p, False), (q, True), (p, True), (q, False),
                        (p, False), (q, False)], chain=True)
            r.pending = {p: SWEEP_LIMIT - 1}
            r.irq(irq, [(p, True), (q, False)] * (SWEEP_LIMIT - 1)
                  + [(p, False), (q, False)], chain=True)
            r.pending = {q: -1}
            r.irq(irq, [(p, False), (q, True)] + [(p, True), (q, True)] * (SWEEP_LIMIT - 1),
                  chain=True, retry=(p, q))
            r.check('the first UART remains asserted at the cap', r.pending[p], 1)
            r.reassert = None
            r.pending = {p: 1, q: 1}
            r.nested = irq
            r.irq(irq, [(p, True), (q, True), (p, False), (q, False)], chain=True)

            before = r.events[:]
            r.helper(r.remove, irq, q)
            r.check('removing second leaves first hooked', r.events, before)
            r.irq(irq, [(p, False)], chain=True)
            r.helper(r.install, irq, q)
            before = r.events[:]
            r.helper(r.remove, irq, p)
            r.check('removing first leaves second hooked', r.events, before)
            r.irq(irq, [(q, False)], chain=True)
            r.helper(r.remove, irq, q)
            r.check('last shared close restores the vector', r.get_vector(vector(irq)), r.old(irq))

        # Exercise the sweep limit when the entry sends its own EOI and IRETs.
        r = Rig(binary, checks)
        r.masks[0x21] |= bit(irq)
        r.helper(r.install, irq, first)
        r.helper(r.install, irq, second)
        r.pending = {first: -1, second: -1}
        r.irq(irq, [(first, True), (second, True)] * SWEEP_LIMIT,
              retry=(first, second))

    r = Rig(binary, checks)
    r.old_eoi.update((3, 12))
    r.helper(r.install, 3, first)
    r.helper(r.install, 4, second)
    r.helper(r.install, 12, third)
    r.pending = {first: 1, second: 1, third: 1}
    r.irq(4, [(second, True)])
    r.irq(12, [(third, True)], chain=True)
    r.irq(3, [(first, True)], chain=True)
    r.helper(r.remove, 4, second)
    r.irq(3, [(first, False)], chain=True)
    r.irq(12, [(third, False)], chain=True)

    for lines in ((10, 13), (2, 13), (13, 2)):
        for close_order in (lines, lines[::-1]):
            r = Rig(binary, checks)
            initial = r.masks[0x21] | bit(2)
            r.masks[0x21] = initial
            for irq, port in zip(lines, PORTS):
                r.helper(r.install, irq, port)
                r.check('cascade unmasked during each open', r.masks[0x21] & bit(2), 0)
            r.masks[0x21] ^= bit(5)
            irq, last = close_order
            r.helper(r.remove, irq, PORTS[lines.index(irq)])
            r.check('cascade unmasked until last user closes', r.masks[0x21] & bit(2), 0)
            r.helper(r.remove, last, PORTS[lines.index(last)])
            r.check('last close restores cascade and keeps neighboring bits',
                    r.masks[0x21], initial ^ bit(5))

    r = Rig(binary, checks)
    for irq, port in ((0, first), (16, first), (0x1004, first), (4, (0, first[1]))):
        r.helper(r.install, irq, port, ok=0)
        r.helper(r.remove, irq, port, ok=0)
    r.check('invalid input leaves hardware alone', r.events, [])
    r = Rig(binary, checks)
    r.masks[0x21] |= bit(2) | bit(4)
    expected_masks = r.masks.copy()
    for irq, port in ((4, first), (4, second), (9, third), (2, third), (15, first)):
        r.helper(r.install, irq, port)
    r.helper(r.detach_all, 0, first)
    for irq in (2, 4, 9, 15):
        r.check('unload restores IRQ vector %d' % irq, r.get_vector(vector(irq)), r.old(irq))
    r.check('unload restores both PIC masks and cascade', r.masks, expected_masks)
    before = len(r.events)
    r.helper(r.detach_all, 0, first)
    r.check('repeated unload has no installed slots', len(r.events), before)
    for port in (first, second):
        r.helper(r.install, 4, port)
    r.helper(r.remove, 4, first)
    r.helper(r.remove, 4, second)
    r.check('unload clears both shared records', r.get_vector(vector(4)), r.old(4))
    return checks.count


ALTERED = (
    ('unload skips the shared record', '        mov word [si+S_SECOND+2], 0\n        call remove_last',
     '        nop\n        call remove_last'),
    ('unload skips IRQ 15', '        inc di\n        cmp di, 16',
     '        inc di\n        cmp di, 15'),
    ('register', '        pop bp\n        pop di', '        pop ax\n        pop di'),
    ('segment', '        pop es\n        pop ds', '        pop ax\n        pop ds'),
    ('driver DS', '        mov ds, ax\n        cmp byte', '        nop\n        cmp byte'),
    ('flags', '        add sp, 6                       ; saved live flags and chain target\n'
     '        iret',
     '        add sp, 6\n        push bp\n        mov bp, sp\n        and word [bp+6], 0FBFFh\n'
     '        pop bp\n        iret'),
    ('call IF', 'irq_entry:\n        cli', 'irq_entry:\n        sti'),
    ('call DF', '        push cx\n        cld', '        push cx\n        nop'),
    ('master EOI', '        out PIC_MASTER, al\n        ret', '        nop\n        ret'),
    ('duplicate EOI', '        out PIC_MASTER, al\n        ret', '        out PIC_MASTER, al\n'
     '        out PIC_MASTER, al\n        ret'),
    ('slave EOI', '        out PIC_SLAVE, al', '        out PIC_MASTER, al'),
    ('cascade EOI', '        mov al, PIC_CASCADE', '        mov al, 1'),
    ('early EOI', '        call slot\n        call walk', '        call slot\n'
     '        call acknowledge\n        call walk'),
    ('skip shared port', '        mov bx, S_SECOND\n        call service',
     '        mov bx, S_SECOND\n        xor ax, ax'),
    ('idle line chains without checking the saved mask',
     '        call slot\n        call walk\n        test ax, ax\n        jz .finish_walk',
     '        call slot\n        call walk\n        test ax, ax\n        jz .chain'),
    ('unmasked line sends EOI before chaining', '.finish_walk:\n',
     '.finish_walk:\n        call acknowledge\n'),
    ('unmasked line skips chain and sends its own EOI', '        jne .chain', '        nop'),
    ('masked line always chains', '        jne .acknowledge', '        jne .chain'),
    ('unmasked line chains to an absent handler',
     '        cmp word [si+S_OLD+2], 0\n        jne .chain', '        jmp .chain'),
    ('last close writes the wrong saved offset', '.last:\n        call remove_last',
     '.last:\n        mov word [si+S_OLD], 1\n        call remove_last'),
    ('detach-all writes the wrong saved offset',
     '        mov word [si+S_SECOND+2], 0\n        call remove_last',
     '        mov word [si+S_SECOND+2], 0\n        mov word [si+S_OLD], 1\n        call remove_last'),
    ('detach-all repoints a closed slot into driver code',
     '        cmp word [si+S_FIRST+2], 0\n        je .advance',
     '        cmp word [si+S_FIRST+2], 0\n        jne .remove\n'
     '        cmp word [si+S_FIRST], 0\n        je .advance\n'
     '        mov [si+S_OLD+2], cs\n.remove:'),
    ('chain live flags', '        popf_if\n        retf\n\nrestore_stack:',
     '        popf_if\n        cld\n        retf\n\nrestore_stack:'),
    ('chain registers', '        mov [bp+20], ax', '        mov [bp+16], ax\n        mov [bp+20], ax'),
    ('no rescan', '        mov bp, SWEEP_LIMIT-1', '        jmp .finish_walk'),
    ('ignore idle rescan', '        jz .finish_walk\n        dec bp', '        nop\n        dec bp'),
    ('no sweep limit', '        jnz .rescan', '        jmp .rescan'),
    ('masked line skips both retries', '        jnz .rescan\n        mov bx, S_FIRST',
     '        jnz .rescan\n        cmp byte [si+S_MASK], 0\n        jne .finish_walk\n'
     '        mov bx, S_FIRST'),
    ('retry first port missing', '        mov bx, S_FIRST\n        call request_retry', '        nop'),
    ('retry second port missing', '        mov bx, S_SECOND\n        call request_retry', '        nop'),
    ('wrong retry byte', '        mov byte [es:bx+UR_RETRY_IRQ], 1',
     '        mov byte [es:bx+UR_RETRY_IRQ+1], 1'),
    ('cascade stays masked', '        mov [cascade_mask], ah\n        and al, ~PIC_CASCADE_BIT & 0FFh',
     '        mov [cascade_mask], ah\n        nop'),
    ('cascade not restored', '        mov ah, [cascade_mask]', '        xor ah, ah'),
    ('cascade restored too early', '        jz .restore_cascade', '        jmp .restore_cascade'),
    ('spurious ignored', '        jnz .active', '        jmp .active'),
    ('wrong PIC checked', '        mov dx, PIC_SLAVE\n        cmp di, 15',
     '        mov dx, PIC_MASTER\n        cmp di, 15'),
    ('ISR selected after return', '        mov al, PIC_READ_IRR', '        mov al, PIC_READ_ISR'),
    ('wrong ISR bit', '        test ah, 80h', '        test ah, 02h'),
    ('spurious IRQ 7 acknowledged', '        cmp di, 15\n        jne .return',
     '        cmp di, 15\n        nop'),
    ('spurious IRQ 15 not acknowledged', '        call acknowledge_cascade', '        nop'),
    ('guard bypass', '        jne .return                    ; the active entry owns the EOI and stack',
     '        nop'),
    ('guard never clears', '        mov byte [in_irq], 0', '        nop'),
    ('wrong stack segment', '        mov ss, ax', '        mov ss, bx'),
    ('wrong stack pointer', '        mov sp, irq_stack_end', '        mov sp, irq_stack'),
    ('wrong restored stack', '        mov sp, cx', '        mov sp, bx'),
    ('wrong record offset', '        push word [si+bx]\n', '        push word [si]\n'),
    ('wrong record segment', '        push word [si+bx+2]\n', '        push word [si+2]\n'),
    ('wrong DOS function', '        mov ah, 35h', '        mov ah, 36h'),
    ('wrong DOS vector', '        add al, 60h', '        add al, 61h'),
    ('release the mask inside probe install', '        jnz .cascade\n', '        nop\n'),
    ('install unmask too early', '        or al, ch\n        out dx, al\n        mov al, ah',
     '        out dx, al\n        mov al, ah'),
    ('wrong saved vector', '        mov [si+S_OLD], bx', '        mov [si+S_OLD], ax'),
    ('wrong restored mask', '        or al, [si+S_MASK]', '        or al, 0'),
    ('drop neighboring mask bits', '        or al, [si+S_MASK]', '        mov al, [si+S_MASK]'),
    ('unmask missing', '        and al, ch\n        out dx, al\n.cascade:',
     '        nop\n        out dx, al\n.cascade:'),
    ('close first drops the second', '        mov [si+S_FIRST+2], ax', '        nop'),
)


def assemble(nasm, work, source, fmt, output, *options):
    # Relative filenames also work when WSL runs the Windows NASM kit.
    include = '-I' + str(SRC.parents[1] / 'include') + '/'
    subprocess.run([nasm, '-w+error', '-f', fmt, include, *options, '-o', output, source],
                   cwd=work, check=True)
    return (work / output).read_bytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nasm', required=True)
    parser.add_argument('--work', required=True, type=Path)
    args = parser.parse_args()
    nasm = str(Path(args.nasm).resolve()) if Path(args.nasm).is_file() else args.nasm
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    if i86.self_test() + i86.machine_self_test():
        return 1
    source = SRC.read_text(encoding='ascii')
    (work / SRC.name).write_bytes(SRC.read_bytes())
    obj = assemble(nasm, work, SRC.name, 'obj', 'rdcucomi.obj')
    binary = assemble(nasm, work, SRC.name, 'bin', 'rdcucomi.bin', '-DRDCU_COM_FLAT')
    count = suite(binary)
    for name, old, new in ALTERED:
        if source.count(old) != 1:
            raise Failure('altered copy %s must match exactly one span' % name)
        (work / 'altered.asm').write_text(source.replace(old, new), encoding='ascii')
        altered = assemble(nasm, work, 'altered.asm', 'bin', 'altered.bin', '-DRDCU_COM_FLAT')
        try:
            suite(altered)
        except (Failure, i86.Unsupported):
            continue
        raise Failure('altered copy survived: ' + name)
    print('COMM ISR: %d checks, 0 failures, %d altered copies refused; '
          'OMF %d bytes, flat %d bytes' % (count, len(ALTERED), len(obj), len(binary)))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (Failure, i86.Unsupported, subprocess.CalledProcessError) as exc:
        sys.exit('FAIL COMM ISR: %s' % exc)
