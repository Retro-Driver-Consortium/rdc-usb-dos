#!/usr/bin/env python3
"""ser14test.py - the host test of INT 14h for the USB serial ports (src/dos/rdcui14.inc;
design record 0016, section 8, step 3; rdc-usb-function-drivers' design record 0013,
section 8, its compatibility tests).

Written new in rdc-usb-dos; test code, not a driver of this project. The include is
assembled by NASM between this test's stub (its data the shell's flags and request
blocks, rdcu_gate and rdcu_req_run trapped) and run on the 8086 machine of i86.py, the
handler reached through the vector table by INT 14h as a program makes it. The image is
a fake request loop: each call of rdcu_req_run is one pass of a fake worker that checks
the request block, takes the port's changed fields as the upper edge's operations
(logged), moves the transmit ring to the device and the device's bytes into the receive
ring, and moves the BIOS tick on. The cases: the compatibility list of the class
record's section 8, the ring's wrap with the counts across FFFFh, the order of the
pointers' writes (each ring count written whole, after the bytes it covers; the settings
counted after they are written; nothing written in the image's fields), the BIOS's
time-out (40:7Ch, midnight, the count set back), the gate and the calls with the image
entered, the real 386 request loop and its timer refusal, the COM numbers (question 411),
and then the altered copies, including S2 to S6 of design record 0016, section 1.1,
each of which must fail.

    python ser14test.py --nasm EXE --work DIR

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import copy
import json
from pathlib import Path
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import i86  # noqa: E402
sys.path.insert(0, os.path.join(HERE, '..', 'boot'))
import rm386  # noqa: E402

SRC = os.path.normpath(os.path.join(HERE, '..', '..', 'src', 'dos', 'rdcui14.inc'))

STUB = """; written by tests/arith/ser14test.py; not tracked
        bits 16
        org 0
        dw int14, ser_area, ser_setup, old14, req_ser, ser_rq, s14_in, s14_fid
        dw busy, api_busy, req_dos, req_i13, rdcu_gate, rdcu_req_run, ser_area_end
        dw in13, ho_on, rst_on, stop_run, ho_pass, stop_gen, s14_tab, s14_open
        dw s14_wait_check, s14_pass.window
old14:  dd 0
busy            db 0
api_busy        db 0
                align 4
req_dos         dd 0
req_i13         dd 0
in13            db 0
ho_on           db 0
rst_on          db 0
stop_run        db 0
stop_gen        dw 0
s14_stops       dw 0
ho_pass         db 0
lol_ptr dw 10h, 600h
st_irq0 dd 0
wcb_answer:      iret                    ; the sound bridge's INT 2Fh answer has its own fixtures (shellapi.py)
vm_adopt:        iret                    ; a V86 monitor's hand-over: shellapi.py
w30x_xms:        iret                    ; the XMS entry given to DOSX.EXE: shellapi.py
dos_safe: clc
          ret
rdcu_gate:      ret
rdcu_ho_dma_retry: ret
rdcu_ho_notice: ret
RDCU_ROUTE_DOS  equ 0
ho_route        dw 0                    ; the block route (rdcuwin.inc)
ho_gone         db 0                    ; 1606h seen (rdcuwin.inc)
ho_winver       dw 0                    ; 1605h's DI (rdcuwin.inc)
rdcu_req_run:
.serial:        ret
%include "rdcuapi.inc"
%include "rdcui14.inc"
"""
HDR = ('int14', 'ser_area', 'ser_setup', 'old14', 'req_ser', 'ser_rq', 's14_in', 's14_fid',
       'busy', 'api_busy', 'req_dos', 'req_i13', 'rdcu_gate', 'rdcu_req_run', 'ser_area_end',
       'in13', 'ho_on', 'rst_on', 'stop_run', 'ho_pass', 'stop_gen', 's14_tab', 's14_open',
       's14_wait_check', 's14_window')

CSEG, SSEG, BSEG = 0x1000, 0x2000, 0x3000
RET = (0x0070, 0x0100)
CHAIN = (0xF000, 0x1400)
V16, V10, V29 = (0xF000, 0x1600), (0xF000, 0x1000), (0xF000, 0x2900)
SER_N, SER_RX, SER_TX = 2, 512, 256
TA_SER = 12
# the port block's offsets (rdcui14.inc)
COM, FE, SEQ, BAUD, DATA, PAR, STOP, MCR, BRK, FLOW, PTX, PRX = 0, 1, 2, 4, 8, 9, 10, 11, 12, 13, 14, 15
TXWR, RXRD, LSRACK, MSRACK, TXPURGE_END = 16, 18, 20, 24, 28
PRESENT, GEN, DONESEQ, TXRD, RXWR, TXBUSY, MSR, LSRCNT = 32, 33, 34, 36, 38, 40, 41, 42
RXOFF, TXOFF, MSRCNT = 48, 50, 52
SETTINGS = range(4, 16)
BIOS_RATES = [110, 150, 300, 600, 1200, 2400, 4800, 9600]
FOSSIL_RATES = [19200, 38400, 300, 600, 1200, 2400, 4800, 9600]


class Stop(Exception):
    pass


def lin(seg, off):
    return (seg << 4) + off


class Dev:
    def __init__(self):
        self.inbound = []       # bytes the device has sent, which the core holds
        self.out = []           # bytes the device received
        self.ops = []           # the upper edge's operations, as the fake worker took them
        self.sent_mcr = []      # the lines applied when each byte went out
        self.stall = False      # the device takes nothing
        self.busy_stuck = False


class Rig:
    def __init__(self, binary, hdr):
        self.hdr = hdr
        m = self.m = i86.Machine()
        m.put(lin(CSEG, 0), binary)
        self.area = lin(CSEG, hdr['ser_area'])
        self.pb = [self.area + 16 + 64 * i for i in range(SER_N)]
        self.dev = [Dev() for _ in range(SER_N)]
        self.gate_closed = False
        self.refuse = False
        self.on_pass = None
        self.passes = 0
        self.tick_step = 1
        self.errs = []
        self.chained = None
        self.int_calls = []
        self.applied = [None] * SER_N
        self.seen_purge = [(0, 0)] * SER_N
        m.set16(0x14 * 4, hdr['int14'])
        m.set16(0x14 * 4 + 2, CSEG)
        oa = lin(CSEG, hdr['old14'])
        m.set16(oa, CHAIN[1])
        m.set16(oa + 2, CHAIN[0])
        for n, v in ((0x16, V16), (0x10, V10), (0x29, V29)):
            m.set16(n * 4, v[1])
            m.set16(n * 4 + 2, v[0])
        m.traps[lin(*CHAIN)] = self.t_chain
        m.traps[lin(*V16)] = self.t_int16
        m.traps[lin(*V10)] = self.t_int10
        m.traps[lin(*V29)] = self.t_int29
        m.traps[lin(CSEG, hdr['rdcu_gate'])] = self.t_gate
        m.traps[lin(CSEG, hdr['rdcu_req_run'])] = self.t_run
        self.set_tick(0x1000)
        self.key = None

    # ---- memory helpers
    def b(self, p, off):
        return self.m.mem[self.pb[p] + off]

    def w(self, p, off):
        return self.m.get16(self.pb[p] + off)

    def setb(self, p, off, v):
        self.m.mem[self.pb[p] + off] = v & 0xFF

    def setw(self, p, off, v):
        self.m.set16(self.pb[p] + off, v)

    def tick(self):
        return int.from_bytes(self.m.mem[0x46C:0x470], 'little')

    def set_tick(self, v):
        self.m.mem[0x46C:0x470] = (v & 0xFFFFFFFF).to_bytes(4, 'little')

    def attach(self, p):
        self.setb(p, PRESENT, 1)
        self.setb(p, GEN, self.b(p, GEN) + 1)

    def remove(self, p):
        self.setb(p, PRESENT, 0)
        self.setb(p, GEN, self.b(p, GEN) + 1)

    def set_msr(self, p, new):
        """The device's lines changed to new (bits 4 to 7), as the image reports it:
        the lines, and a count for each change of CTS, DSR and DCD and each end of RI."""
        old = self.b(p, MSR)
        for i, bit in enumerate((0x10, 0x20, 0x40, 0x80)):
            if bit == 0x40:
                hit = (old & bit) and not (new & bit)
            else:
                hit = (old ^ new) & bit
            if hit:
                self.event(p, MSRCNT + i, MSRACK + i)
        self.setb(p, MSR, new)

    def event(self, p, cnt, ack):
        """One event on a channel, as the image keeps it: the count moved on only where
        the handler has answered it (the count equals its copy), else left pending."""
        if self.b(p, cnt) == self.b(p, ack):
            self.setb(p, cnt, self.b(p, cnt) + 1)

    def line_error(self, p, bits):
        """The device reported line errors (02h overrun, 04h parity, 08h framing, 10h break)."""
        for i in range(4):
            if bits & (2 << i):
                self.event(p, LSRCNT + i, LSRACK + i)

    def ring(self, p, which):
        return self.area + self.w(p, RXOFF if which == 'rx' else TXOFF)

    # ---- traps
    def t_chain(self, m):
        self.chained = (list(m.r), list(m.s), m.flags())
        return 'iret'

    def t_int16(self, m):
        self.int_calls.append(('16', m.reg8(i86.AX + 4)))
        if m.reg8(4) == 1:
            m.zf = int(self.key is None)
            if self.key is not None:
                m.r[i86.AX] = self.key
            # INT 16h AH=01h answers in ZF: the IRET's flags are the caller's, so the
            # handler's own return keeps ZF, as a BIOS's RETF 2 does
            f = m.get16(lin(m.s[i86.SS], m.r[i86.SP]) + 4)
            m.set16(lin(m.s[i86.SS], m.r[i86.SP]) + 4, (f & ~0x40) | (m.zf << 6))
        else:
            m.r[i86.AX] = self.key or 0
        return 'iret'

    def t_int10(self, m):
        self.int_calls.append(('10', m.reg8(4), m.r[i86.DX], m.reg8(0), m.r[i86.BX]))
        if m.reg8(4) == 3:
            m.r[i86.DX] = 0x0C22
        return 'iret'

    def t_int29(self, m):
        self.int_calls.append(('29', m.reg8(0)))
        return 'iret'

    def t_gate(self, m):
        m.cf = int(self.gate_closed)
        return 'ret'

    def t_run(self, m):
        h = self.hdr
        rq = lin(CSEG, h['ser_rq'])
        rs = lin(CSEG, h['req_ser'])

        def err(what):
            self.errs.append('the request: ' + what)
        if not m.iflag:
            err('rdcu_req_run called with interrupts off')
        if m.r[i86.CX] != TA_SER or m.hi[i86.CX] != 0:
            err('ECX %04X%04X, not the serial kind' % (m.hi[i86.CX], m.r[i86.CX]))
        if m.r[i86.SI] != h['req_ser']:
            err('SI %04X, not req_ser' % m.r[i86.SI])
        if int.from_bytes(m.mem[rs:rs + 4], 'little') != 1:
            err('req_ser not published')
        m.set16(rs, 0)
        if int.from_bytes(m.mem[rs + 4:rs + 8], 'little') != rq:
            err('req_ser +4 not ser_rq\'s linear address')
        if int.from_bytes(m.mem[rq + 8:rq + 12], 'little') != self.area:
            err('ser_rq +8 not the area\'s linear address')
        if m.get16(rq) != 1 or m.get16(rq + 2) != 0xFFFF:
            err('ser_rq op %04X status %04X' % (m.get16(rq), m.get16(rq + 2)))
        p = m.mem[rq + 4]
        if p >= SER_N:
            err('port %d' % p)
            return 'ret'
        if self.gate_closed:
            return 'ret'
        t = self.tick() + self.tick_step
        if t >= 0x1800B0:
            t = 0
            self.m.mem[0x470] = 1
        self.set_tick(t)
        self.passes += 1
        if self.passes > 20000:
            raise Stop('more than 20000 passes in a case')
        if self.on_pass:
            self.on_pass(self, p)
        if self.refuse:
            return 'ret'
        self.serve(p)
        m.set16(rq + 2, 0)
        return 'ret'

    def serve(self, p):
        """The fake worker's pass for port p; its writes are not logged (the image's)."""
        mem = self.m.mem
        d = self.dev[p]
        if self.w(p, SEQ) != self.w(p, DONESEQ):
            op = {k: self.b(p, o) for k, o in (('data', DATA), ('parity', PAR), ('stop', STOP),
                                                 ('mcr', MCR), ('brk', BRK), ('flow', FLOW))}
            op['baud'] = int.from_bytes(mem[self.pb[p] + BAUD:self.pb[p] + BAUD + 4], 'little')
            op['open'] = self.b(p, FE) & 1
            op['purge'] = (self.b(p, PTX), self.b(p, PRX))
            d.ops.append(op)
            self.applied[p] = op
            self.setw(p, DONESEQ, self.w(p, SEQ))
            ptx, prx = self.seen_purge[p]
            if op['purge'][0] != ptx:
                self.setw(p, TXRD, self.w(p, TXPURGE_END))
            if op['purge'][1] != prx:
                d.inbound = []
            self.seen_purge[p] = op['purge']
        if not self.b(p, PRESENT) & 1:
            return
        if not d.stall:
            rd, wr = self.w(p, TXRD), self.w(p, TXWR)
            n = (wr - rd) & 0xFFFF
            base = self.ring(p, 'tx')
            for k in range(n):
                d.out.append(mem[base + ((rd + k) & (SER_TX - 1))])
                d.sent_mcr.append(self.applied[p]['mcr'] if self.applied[p] else None)
            self.setw(p, TXRD, wr)
        self.setb(p, TXBUSY, 1 if d.busy_stuck else 0)
        rd, wr = self.w(p, RXRD), self.w(p, RXWR)
        room = SER_RX - ((wr - rd) & 0xFFFF)
        k = min(room, len(d.inbound))
        base = self.ring(p, 'rx')
        for i in range(k):
            mem[base + ((wr + i) & (SER_RX - 1))] = d.inbound[i]
        d.inbound = d.inbound[k:]
        self.setw(p, RXWR, wr + k)

    def nested(self, ah, al=0, dx=0):
        """INT 14h from inside a pass (an interrupt between the image's calls), on a
        stack of its own; the machine's state put back after it."""
        m = self.m
        keep = (list(m.r), list(m.hi), list(m.s), m.ip, m.flags(), m.wlog, m.rlog, m.start, m.segov)
        m.wlog, m.rlog = [], []
        m.r[i86.SP] = 0x8000
        before = self.passes
        out = m.int_call(0x14, dict(ax=(ah << 8) | al, dx=dx), {}, ret=(0x0070, 0x0200), flags=0x0002,
                         limit=100000)
        made = self.passes - before
        m.r, m.hi, m.s, m.ip = keep[0], keep[1], keep[2], keep[3]
        m.setflags(keep[4])
        m.wlog, m.rlog, m.start, m.segov = keep[5], keep[6], keep[7], keep[8]
        return out, made

    # ---- the setup at INIT and a call
    def setup(self, bios=(0, 0, 0, 0), first=0):
        m = self.m
        for i, v in enumerate(bios):
            m.set16(0x400 + 2 * i, v)
        m.mem[self.area + 6] = first
        before = bytes(m.mem[0x400:0x412])
        m.s[i86.CS], m.ip = CSEG, 0xFFF0
        m.s[i86.SS], m.r[i86.SP] = SSEG, 0xFFF0
        m.push(0xFFF0)
        m.ip = self.hdr['ser_setup']
        regs = list(m.r)
        regs[i86.SP] += 2
        segs = list(m.s)
        n = 0
        while m.ip != 0xFFF0:
            m.step()
            n += 1
            if n > 100000:
                raise Stop('ser_setup ran on')
        if list(m.r) != regs or list(m.s) != segs:
            self.errs.append('ser_setup changed a register')
        if bytes(m.mem[0x400:0x412]) != before:
            self.errs.append('ser_setup wrote the BIOS data area')
        return [self.b(p, COM) for p in range(SER_N)]

    def call(self, ah, al=0, dx=0, bx=0x1111, cx=0x2222, di=0x3333, si=0x4444, bp=0x5555,
             es=BSEG, ds=0x4000, flags=0x0202, limit=600000):
        m = self.m
        m.r[i86.SP] = 0xFFF0
        m.s[i86.SS] = SSEG
        m.wlog = []
        m.rlog = []
        self.chained = None
        regs = dict(ax=(ah << 8) | al, bx=bx, cx=cx, dx=dx, si=si, di=di, bp=bp)
        m.hi[i86.CX] = 0xA5A5
        out = m.int_call(0x14, regs, {'es': es, 'ds': ds}, ret=RET, flags=flags, limit=limit)
        self.last_in = dict(regs, es=es, ds=ds, flags=flags)
        return out


# ---------------------------------------------------------------------------

def assemble(nasm, work, src_text, name, stub=STUB, header=HDR, real_timer=False):
    d = os.path.join(work, name)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'rdcui14.inc'), 'w', newline='') as f:
        f.write(src_text)
    if not real_timer:
        stub += """
ho_owed db 0
v86_owed db 0
v86_st db 0
RDCU_E_TIMER equ 2
rdcu_timed: ret
"""
    include = os.path.join(os.path.dirname(SRC), '..', 'include')
    with open(os.path.join(d, 'stub.asm'), 'w', newline='') as f:
        f.write(stub.replace('\n', '\r\n'))
    out = os.path.join(d, 'ser14.bin')
    r = subprocess.run([nasm, '-f', 'bin', '-I' + d + os.sep, '-I' + include + os.sep, '-o', out,
                        os.path.join(d, 'stub.asm')], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError('nasm: ' + r.stdout + r.stderr)
    data = open(out, 'rb').read()
    hdr = {n: data[2 * i] | data[2 * i + 1] << 8 for i, n in enumerate(header)}
    return data, hdr


class Suite:
    def __init__(self, binary, hdr, quiet=False):
        self.binary, self.hdr = binary, hdr
        self.checks = 0
        self.fails = 0
        self.failed_checks = set()
        self.quiet = quiet
        self.case = ''

    def check(self, what, got, want):
        self.checks += 1
        if got != want:
            self.fails += 1
            self.failed_checks.add((self.case, what))
            if not self.quiet:
                print('FAIL %s: %s: %r, expected %r' % (self.case, what, got, want))

    def ok(self, what, cond):
        self.check(what, bool(cond), True)

    def rig(self, bios=(0x3F8, 0, 0, 0), first=0, present=(1, 1)):
        r = Rig(self.binary, self.hdr)
        coms = r.setup(bios, first)
        for p in range(SER_N):
            if present[p]:
                r.attach(p)
        r.coms = coms
        return r

    def call(self, r, fn, port=0, **kw):  # noqa: C901
        """INT 14h on port index port (its COM number's DX), with the rules every call
        is held to checked: the registers a function does not answer in kept, the
        caller's flags back, the order of the pointers' writes, nothing written in the
        image's fields."""
        dx = kw.pop('dx', r.coms[port] - 1)
        p_before = [bytes(r.m.mem[r.pb[p]:r.pb[p] + 64]) for p in range(SER_N)]
        try:
            out = r.call(fn, dx=dx, **kw)
        except (i86.Unsupported, Stop) as e:
            self.check('function %02Xh ran to its end' % fn, str(e), None)
            return None
        for e in r.errs:
            self.check('the fake loop', e, None)
        r.errs = []
        ins = r.last_in
        answers = {0x00: 'ax', 0x01: 'ax', 0x02: 'ax', 0x03: 'ax', 0x04: 'ax bx', 0x05: 'ax bx',
                   0x07: 'ax dx', 0x08: 'ax', 0x0B: 'ax', 0x0C: 'ax', 0x0D: 'ax', 0x0E: 'ax', 0x10: 'ax',
                   0x12: 'dx', 0x16: 'ax', 0x18: 'ax', 0x19: 'ax', 0x1B: 'ax'}.get(fn, '')
        if fn > 0x1B:
            answers = 'ax'
        if r.chained is not None:
            answers = ''
        for k in ('ax', 'bx', 'cx', 'dx', 'si', 'di', 'bp', 'es', 'ds'):
            if k not in answers.split():
                self.check('function %02Xh: %s kept' % (fn, k), out[k], ins[k] if k in ins else ins['dx'])
        self.check('function %02Xh: the caller\'s flags' % fn, out['flags'] & 0x0EC1, ins['flags'] & 0x0EC1)
        self.check('function %02Xh: the upper half of ECX kept' % fn, r.m.hi[i86.CX], 0xA5A5)
        if r.chained is None:
            self.pointer_order(r, fn, p_before)
        return out

    def pointer_order(self, r, fn, before):
        m = r.m
        area0, area1 = r.area, lin(CSEG, self.hdr['ser_area_end'])
        for a, size, v, ip, n in m.wlog:
            if not (area0 <= a < area1):
                continue
            off = a - area0
            if off < 16:
                self.check('a write in the area\'s header at +%d' % off, 'written', None)
                continue
            if off < 16 + 64 * SER_N:
                po = (off - 16) % 64
                if po >= PRESENT:
                    self.check('a write in the image\'s field +%d' % po, 'written', None)
                if po in (SEQ, TXWR, RXRD, TXPURGE_END) and size != 2:
                    self.check('the word at +%d written whole' % po, size, 2)
                if po in (SEQ + 1, TXWR + 1, RXRD + 1, TXPURGE_END + 1):
                    self.check('the word at +%d written whole' % (po - 1), 'half', None)
        for p in range(SER_N):
            base = r.pb[p]
            txr = r.ring(p, 'tx')
            rxr = r.ring(p, 'rx')
            pending = set()
            last_seq = -1
            last_set = -1
            purge_end = None
            rxrd = int.from_bytes(before[p][RXRD:RXRD + 2], 'little')
            txwr = int.from_bytes(before[p][TXWR:TXWR + 2], 'little')
            for i, (a, size, v, ip, n) in enumerate(m.wlog):
                if txr <= a < txr + SER_TX:
                    pending.add(a - txr)
                elif rxr <= a < rxr + SER_RX:
                    self.check('a write in the receive ring', 'written', None)
                elif a == base + TXWR:
                    k = (v - txwr) & 0xFFFF
                    txrd = int.from_bytes(before[p][TXRD:TXRD + 2], 'little')
                    if k <= SER_TX:
                        want = set((txwr + j) & (SER_TX - 1) for j in range(k))
                        self.check('port %d: the bytes a count publishes written before it' % p,
                                   sorted(want - pending), [])
                        pending -= want
                    else:
                        self.check('port %d: the transmit count %04X after %04X, read count %04X'
                                   % (p, v, txwr, txrd), 'written', None)
                    txwr = v
                elif a == base + TXPURGE_END:
                    purge_end = v
                    last_set = i
                elif a == base + PTX:
                    self.check("purge boundary published before the purge count", purge_end, txwr)
                    last_set = i
                elif a == base + SEQ:
                    last_seq = i
                elif base + 4 <= a < base + 16:
                    last_set = i
            if pending:
                self.check('port %d: transmit bytes written after the last count' % p, sorted(pending), [])
            fossil05 = fn == 0x05 and before[p][FE] & 2 and not before[p][BRK]
            if last_set >= 0 and not fossil05:
                self.ok('port %d: the settings counted after they were written' % p, last_seq > last_set)
            if fossil05 and last_seq >= 0:
                self.check('port %d: 05h counted a change' % p, 'counted', None)
            if fn in (0x02, 0x18):
                got = [(a, n) for a, s_, v, ip, n in (m.rlog or []) if rxr <= a < rxr + SER_RX]
                for a, size, v, ip, n in m.wlog:
                    if a == base + RXRD:
                        k = (v - rxrd) & 0xFFFF
                        want = set(rxr + ((rxrd + j) & (SER_RX - 1)) for j in range(k))
                        have = set(x for x, order in got if order < n)
                        self.ok('port %d: every byte read before the read count passed it' % p,
                                want <= have)
                        rxrd = v

    # ------------------------------------------------------------------
    def run(self):
        for name in sorted(n for n in dir(self) if n.startswith('t_')):
            self.case = name[2:]
            getattr(self, name)()
        return self.fails

    def t_01_signature(self):
        r = self.rig()
        base = lin(CSEG, self.hdr['int14'])
        self.check('the word at offset 6', r.m.get16(base + 6), 0x1954)
        self.check('the byte at offset 8', r.m.mem[base + 8], 0x1B)
        self.check('the vector', (r.m.get16(0x50), r.m.get16(0x52)), (self.hdr['int14'], CSEG))

    def t_02_numbers(self):
        for bios, first, want in (((0, 0, 0, 0), 0, [1, 2]), ((0x3F8, 0, 0, 0), 0, [2, 3]),
                                  ((0x3F8, 0x2F8, 0, 0), 0, [3, 4]),
                                  ((0x3F8, 0x2F8, 0x3E8, 0x2E8), 0, [5, 6]),
                                  ((0, 0x2F8, 0, 0), 0, [1, 3]), ((0, 0, 0, 0), 3, [3, 4]),
                                  ((0, 0, 0, 0x2E8), 3, [3, 5]), ((0x3F8, 0, 0, 0), 1, [2, 3]),
                                  ((0, 0, 0, 0), 7, [7, 8])):
            r = Rig(self.binary, self.hdr)
            got = r.setup(bios, first)
            self.check('the numbers for %r /COM:%d' % (bios, first), got, want)
            for e in r.errs:
                self.check('ser_setup', e, None)

    def t_03_finit(self):
        r = self.rig()
        o = self.call(r, 0x04, 0)
        self.check('04h: AX', o['ax'], 0x1954)
        self.check('04h: BX', o['bx'], 0x051B)
        self.check('04h: FOSSIL mode', r.b(0, FE), 3)
        self.check('04h: DTR and RTS applied', r.applied[0]['mcr'], 3)
        o = self.call(r, 0x04, 0, dx=0)
        self.check('04h on COM1, the BIOS\'s: chained', r.chained is not None, True)
        self.ok('04h on COM1: AX not 1954h', o['ax'] != 0x1954)

    def t_04_rates(self):
        for code in range(8):
            r = self.rig()
            self.call(r, 0x00, 0, al=(code << 5) | 3)
            self.check('BIOS mode, code %d' % code, r.applied[0]['baud'], BIOS_RATES[code])
        r = self.rig()
        self.call(r, 0x04, 0)
        for code in range(8):
            self.call(r, 0x00, 0, al=(code << 5) | 3)
            self.check('FOSSIL mode, code %d' % code, r.applied[0]['baud'], FOSSIL_RATES[code])
        self.call(r, 0x05, 0)
        for code in (0, 1):
            self.call(r, 0x00, 0, al=(code << 5) | 3)
            self.check('after 05h, code %d' % code, r.applied[0]['baud'], BIOS_RATES[code])
        for al, want in ((0x03, (8, 0, 0)), (0x02, (7, 0, 0)), (0x00, (5, 0, 0)),
                         (0x07, (8, 0, 2)), (0x0B, (8, 1, 0)), (0x13, (8, 0, 0)),
                         (0x1B, (8, 2, 0)), (0x04, (5, 0, 1)), (0x05, (6, 0, 2))):
            self.call(r, 0x00, 0, al=al)
            a = r.applied[0]
            self.check('00h AL %02X: data, parity, stop' % al, (a['data'], a['parity'], a['stop']), want)

    def recv_timeout(self, r, port=0, fossil=False):
        before = r.passes
        o = self.call(r, 0x02, port)
        return o, r.passes - before

    def t_05_recv(self):
        r = self.rig()
        o, n = self.recv_timeout(r)
        self.check('02h BIOS, nothing: AH bit 7', o['ax'] & 0x8000, 0x8000)
        self.ok('02h BIOS, nothing: the time-out, one second (%d passes)' % n, 17 <= n <= 19)
        to = 0x47C + r.coms[0] - 1
        r.m.mem[to] = 3
        o, n = self.recv_timeout(r)
        self.ok('02h BIOS, its byte at 40:7Ch 3: %d passes' % n, 53 <= n <= 55)
        r.m.mem[0x47C] = 3
        r.m.mem[to] = 0
        o, n = self.recv_timeout(r)
        self.ok('02h BIOS, another port\'s byte 3 and its own 0: %d passes' % n, 17 <= n <= 19)
        r.m.mem[0x47C] = 0
        r.dev[0].inbound = [0x41]
        o = self.call(r, 0x02, 0)
        self.check('02h BIOS, a byte: AX', o['ax'], 0x0041)
        # FOSSIL: waits past the BIOS's time-out until a byte is fed
        self.call(r, 0x04, 0)

        def feed(rr, p):
            if rr.passes == 60:
                rr.dev[0].inbound = [0x5A]
        r.on_pass = feed
        r.passes = 0
        o = self.call(r, 0x02, 0)
        self.check('02h FOSSIL, a byte at the 60th pass: AX', o['ax'], 0x005A)
        self.check('02h FOSSIL: the passes', r.passes, 60)

    def t_06_send_full(self):
        for fossil in (False, True):
            r = self.rig()
            if fossil:
                self.call(r, 0x04, 0)
            r.dev[0].stall = True
            r.m.put(lin(BSEG, 0), bytes(range(256)))
            o = self.call(r, 0x19, 0, cx=256, di=0)
            self.check('19h fills the ring: AX', o['ax'], 256)
            tx = r.w(0, TXWR)
            if not fossil:
                n0 = r.passes
                o = self.call(r, 0x01, 0, al=0x77)
                self.check('01h BIOS, ring full: AH bit 7', o['ax'] & 0x8000, 0x8000)
                self.check('01h BIOS, ring full: AL kept', o['ax'] & 0xFF, 0x77)
                self.check('01h BIOS, ring full: nothing put', r.w(0, TXWR), tx)
                self.ok('01h BIOS, ring full: the time-out', 17 <= r.passes - n0 <= 19)
            else:
                def go(rr, p):
                    if rr.passes == 40:
                        rr.dev[0].stall = False
                r.on_pass = go
                r.passes = 0
                o = self.call(r, 0x01, 0, al=0x77)
                self.check('01h FOSSIL, ring full: no bit 7', o['ax'] & 0x8000, 0)
                self.check('01h FOSSIL: AL the modem status, bit 3 set', o['ax'] & 0x08, 0x08)
                self.check('01h FOSSIL: the byte out after the ring', r.dev[0].out[-1:], [0x77])
                self.check('01h FOSSIL: the passes', r.passes >= 40, True)

    def t_07_status(self):
        r = self.rig()
        o = self.call(r, 0x03, 0)
        self.check('03h idle: AH', o['ax'] >> 8, 0x60)
        self.check('03h idle: AL', o['ax'] & 0xFF, 0x00)
        r.setb(0, MSR, 0x10)  # the image's CDC initial state, before SERIAL_STATE
        o = self.call(r, 0x03, 0)
        self.check('03h, initial CDC CTS has no delta', o['ax'] & 0xFF, 0x10)
        r.setb(0, MSR, 0)
        r.set_msr(0, 0xB0)
        o = self.call(r, 0x03, 0)
        self.check('03h, CTS DSR DCD come: AL', o['ax'] & 0xFF, 0xBB)
        o = self.call(r, 0x03, 0)
        self.check('03h again: the deltas gone', o['ax'] & 0xFF, 0xB0)
        r.set_msr(0, 0xF0)
        self.call(r, 0x03, 0)
        r.set_msr(0, 0xB0)
        o = self.call(r, 0x03, 0)
        self.check('03h, RI ended: TERI', o['ax'] & 0xFF, 0xB4)
        r.set_msr(0, 0x30)
        o = self.call(r, 0x03, 0)
        self.check('03h, DCD dropped: DDCD', o['ax'] & 0xFF, 0x38)
        r.line_error(0, 0x0A)
        o = self.call(r, 0x03, 0)
        self.check('03h, an overrun and a framing error: AH', o['ax'] >> 8, 0x6A)
        o = self.call(r, 0x03, 0)
        self.check('03h, the errors answered once', o['ax'] >> 8, 0x60)
        r.line_error(0, 0x02)
        r.line_error(0, 0x04)
        r.line_error(0, 0x02)
        o = self.call(r, 0x03, 0)
        self.check('03h, an overrun then a parity error then an overrun: AH', o['ax'] >> 8, 0x66)
        o = self.call(r, 0x03, 0)
        self.check('03h again: none', o['ax'] >> 8, 0x60)
        r.dev[0].inbound = [1]
        self.call(r, 0x0C, 0)
        o = self.call(r, 0x03, 0)
        self.check('03h, a byte waiting: AH bit 0', o['ax'] >> 8 & 1, 1)
        r.dev[0].busy_stuck = True
        r.dev[0].stall = True
        self.call(r, 0x0B, 0, al=1)
        o = self.call(r, 0x03, 0)
        self.check('03h, a byte queued: AH bits 5 and 6', o['ax'] >> 8 & 0x60, 0x20)
        r.m.put(lin(BSEG, 0), bytes(255))
        self.call(r, 0x19, 0, cx=255, di=0)
        o = self.call(r, 0x03, 0)
        self.check('03h, the ring full: AH bits 5 and 6', o['ax'] >> 8 & 0x60, 0)
        # FOSSIL mode
        r = self.rig()
        self.call(r, 0x04, 0)
        r.set_msr(0, 0x80)
        o = self.call(r, 0x03, 0)
        self.check('03h FOSSIL: AL bit 3 always', o['ax'] & 0xFF, 0x88)
        o = self.call(r, 0x03, 0)
        self.check('03h FOSSIL again: AL', o['ax'] & 0xFF, 0x88)
        r.line_error(0, 0x02)
        r.line_error(0, 0x1C)
        o = self.call(r, 0x03, 0)
        self.check('03h FOSSIL, an overrun then the other errors: AH only FSC-0015\'s bits', o['ax'] >> 8, 0x62)
        o = self.call(r, 0x03, 0)
        self.check('03h FOSSIL again: no overrun', o['ax'] >> 8, 0x60)
        r.remove(0)
        r.set_msr(0, 0x00)
        o = self.call(r, 0x03, 0)
        self.check('03h FOSSIL, no device: AL', o['ax'] & 0xFF, 0x08)
        # a change and its change back between two calls, and an RI pulse, both seen once
        r = self.rig()
        self.call(r, 0x03, 0)
        r.set_msr(0, 0x10)
        r.set_msr(0, 0x00)
        o = self.call(r, 0x03, 0)
        self.check('03h, CTS on and off between calls: DCTS', o['ax'] & 0xFF, 0x01)
        r.set_msr(0, 0x40)
        r.set_msr(0, 0x00)
        o = self.call(r, 0x03, 0)
        self.check('03h, an RI pulse between calls: TERI', o['ax'] & 0xFF, 0x04)
        o = self.call(r, 0x03, 0)
        self.check('03h again: nothing', o['ax'] & 0xFF, 0x00)
        # as many changes as a byte counts, between two calls, CTS back where it was: a
        # count moved on at every event would be back at the answer's copy and lose them
        ack = r.b(0, MSRACK)
        for k in range(256):
            r.set_msr(0, 0x10 if k % 2 == 0 else 0x00)
        self.check('256 changes of CTS: the channel one past the answer', r.b(0, MSRCNT), (ack + 1) & 0xFF)
        o = self.call(r, 0x03, 0)
        self.check('03h, 256 changes of CTS between calls: DCTS, CTS off', o['ax'] & 0xFF, 0x01)
        o = self.call(r, 0x03, 0)
        self.check('03h again: no change', o['ax'] & 0xFF, 0x00)
        ack = r.b(0, LSRACK)
        for k in range(256):
            r.line_error(0, 0x02)
        self.check('256 overruns: the channel one past the answer', r.b(0, LSRCNT), (ack + 1) & 0xFF)
        o = self.call(r, 0x03, 0)
        self.check('03h, 256 overruns between calls: once', o['ax'] >> 8 & 0x1E, 0x02)
        o = self.call(r, 0x03, 0)
        self.check('03h again: none', o['ax'] >> 8 & 0x1E, 0)
        r.set_msr(0, 0x00)
        self.call(r, 0x03, 0)
        # no device: no lines and no changes, and none left over for later
        r.set_msr(0, 0x80)
        r.remove(0)
        o = self.call(r, 0x03, 0)
        self.check('03h BIOS, no device, DCD changed: AL', o['ax'] & 0xFF, 0x00)
        r.attach(0)
        o = self.call(r, 0x03, 0)
        self.check('03h, the device back: DCD, no change left over', o['ax'] & 0xFF, 0x80)

    def t_08_chain(self):
        for fossil in (False, True):
            r = self.rig()
            if fossil:
                self.call(r, 0x04, 0)
            for dx, fn in ((0, 0x00), (0, 0x04), (0, 0x02), (3, 0x03), (0x0101, 0x00), (0x00FF, 0x03),
                           (r.coms[1] + 4, 0x01)):
                self.call(r, fn, 0, dx=dx, al=0x5A, flags=0x0ED3)
                self.ok('DX %04X function %02Xh: chained' % (dx, fn), r.chained is not None)
                if r.chained:
                    regs, segs, flags = r.chained
                    self.check('DX %04X: live flags at chain' % dx, flags & 0x0EC1, 0x0CD3 & 0x0EC1)
                    self.check('DX %04X: the registers as they came' % dx,
                               (regs[i86.AX], regs[i86.BX], regs[i86.CX], regs[i86.DX], regs[i86.SI],
                                regs[i86.DI], regs[i86.BP], segs[i86.ES], segs[i86.DS]),
                               ((fn << 8) | 0x5A, 0x1111, 0x2222, dx, 0x4444, 0x3333, 0x5555, BSEG, 0x4000))
            # a number the BIOS's table claims now
            r.m.set16(0x400 + 2 * (r.coms[0] - 1), 0x2F8)
            self.call(r, 0x03, 0)
            self.ok('a number the table claims now: chained', r.chained is not None)
            r.m.set16(0x400 + 2 * (r.coms[0] - 1), 0)
            r.m.mem[r.area + 5] = 1
            self.call(r, 0x03, 0)
            self.ok('/NOSER: chained', r.chained is not None)
        r = self.rig()
        r.m.set16(lin(CSEG, self.hdr['old14']), 0)
        r.m.set16(lin(CSEG, self.hdr['old14']) + 2, 0)
        out = self.call(r, 0x03, dx=0x1234, al=0x5A, flags=0x0ED3)
        self.check('no previous vector: unsupported port', None if out is None else out['ax'], 0x805A)
        self.check('no previous vector: no chain', r.chained, None)

    def t_09_wrap(self):
        r = self.rig()
        for p, off in ((0, 0xFFF0), (0, 0x00FD)):
            r.setw(0, TXWR, off)
            r.setw(0, TXRD, off)
            r.setw(0, RXRD, off)
            r.setw(0, RXWR, off)
            data = bytes((i * 7 + 3) & 0xFF for i in range(700))
            r.dev[0].out = []
            r.m.put(lin(BSEG, 0x100), data)
            sent = 0
            while sent < len(data):
                o = self.call(r, 0x19, 0, cx=min(200, len(data) - sent), di=0x100 + sent)
                if o is None or o['ax'] == 0:
                    break
                sent += o['ax']
            self.call(r, 0x08, 0)
            self.check('19h across the wrap from %04X: the device\'s bytes' % off, bytes(r.dev[0].out), data)
            r.dev[0].inbound = list(data)
            got = b''
            for _ in range(20):
                self.call(r, 0x0C, 0)
                o = self.call(r, 0x18, 0, cx=300, di=0x2000)
                if o is None:
                    break
                got += bytes(r.m.mem[lin(BSEG, 0x2000):lin(BSEG, 0x2000) + o['ax']])
                if len(got) >= len(data):
                    break
            self.check('18h across the wrap from %04X: the bytes' % off, got, data)
        # 01h and 02h one byte at a time across the wrap
        r = self.rig()
        r.setw(0, TXWR, 0xFFFE)
        r.setw(0, TXRD, 0xFFFE)
        r.setw(0, RXRD, 0xFFFE)
        r.setw(0, RXWR, 0xFFFE)
        for i in range(600):
            self.call(r, 0x01, 0, al=i & 0xFF)
        self.check('01h one by one: the device\'s bytes', r.dev[0].out, [i & 0xFF for i in range(600)])
        r.dev[0].inbound = [(i * 3) & 0xFF for i in range(600)]
        got = [self.call(r, 0x02, 0)['ax'] & 0xFF for _ in range(600)]
        self.check('02h one by one: the bytes', got, [(i * 3) & 0xFF for i in range(600)])

    def t_10_unsupported(self):
        r = self.rig()
        for ah in (0x1C, 0x7F, 0xFF):
            o = self.call(r, ah, 0)
            self.check('function %02Xh: AX' % ah, o['ax'], 0xFFFF)

    def t_11_removal(self):
        for fossil in (False, True):
            for again in (False, True):
                r = self.rig()
                if fossil:
                    self.call(r, 0x04, 0)

                def go(rr, p, again=again):
                    if rr.passes == 5:
                        rr.remove(0)
                        if again:
                            rr.attach(0)
                r.on_pass = go
                r.passes = 0
                o = self.call(r, 0x02, 0)
                what = '02h %s, %s at the 5th pass' % ('FOSSIL' if fossil else 'BIOS',
                                                       'out and in again' if again else 'taken out')
                self.check(what + ': AH bit 7', (o or {}).get('ax', 0) & 0x8000, 0x8000)
                self.check(what + ': ended there', r.passes, 5)
        r = self.rig(present=(0, 1))
        o = self.call(r, 0x01, 0, al=0x41)
        self.check('01h, no device: AH bit 7', o['ax'] & 0x8000, 0x8000)
        self.check('01h, no device: nothing put', r.w(0, TXWR), 0)
        o = self.call(r, 0x0B, 0, al=0x41)
        self.check('0Bh, no device: AX', o['ax'], 0)
        o = self.call(r, 0x19, 0, cx=10, di=0)
        self.check('19h, no device: AX', o['ax'], 0)

    def t_12_sessions(self):
        # a BIOS call, then 04h
        r = self.rig()
        self.call(r, 0x00, 0, al=(2 << 5) | 3)
        self.call(r, 0x0F, 0, al=0x02)
        r.dev[0].stall = True
        self.call(r, 0x0B, 0, al=0x31)
        r.dev[0].inbound = [1, 2, 3]
        self.call(r, 0x0C, 0)
        self.call(r, 0x06, 0, al=0)
        ops = len(r.dev[0].ops)
        o = self.call(r, 0x04, 0)
        self.check('BIOS then 04h: AX', o['ax'], 0x1954)
        self.check('BIOS then 04h: the transmit ring empty', r.w(0, TXWR), r.w(0, TXRD))
        self.check('BIOS then 04h: the receive ring empty', r.w(0, RXRD), r.w(0, RXWR))
        a = r.applied[0]
        self.check('BIOS then 04h: the flow control cleared', a['flow'], 0)
        self.check('BIOS then 04h: DTR raised, RTS as it was', a['mcr'], 3)
        self.check('BIOS then 04h: the rate kept', a['baud'], 300)
        self.check('BIOS then 04h: both purges counted', a['purge'], (1, 1))
        self.check('BIOS then 04h: one operation', len(r.dev[0].ops), ops + 1)
        # 04h then 04h
        self.call(r, 0x00, 0, al=(0 << 5) | 3)
        o = self.call(r, 0x04, 0)
        self.check('04h then 04h: AX', o['ax'], 0x1954)
        self.check('04h then 04h: the rate kept', r.applied[0]['baud'], 19200)
        # 05h: the lines left, nothing counted or sent
        ops, out, passes, seq = len(r.dev[0].ops), len(r.dev[0].out), r.passes, r.w(0, SEQ)
        o = self.call(r, 0x05, 0)
        self.check('05h: BIOS mode, the session open', r.b(0, FE), 1)
        self.check('05h: DTR and RTS as they were', r.b(0, MCR), 3)
        self.check('05h: no operation', len(r.dev[0].ops), ops)
        self.check('05h: no pass', r.passes, passes)
        self.check('05h: nothing counted', r.w(0, SEQ), seq)
        self.check('05h: no byte to the device', len(r.dev[0].out), out)
        r.dev[0].stall = False
        o = self.call(r, 0x01, 0, al=0x42)
        self.check('then 01h on the same session: sent', r.dev[0].out[-1:], [0x42])
        self.check('then 01h: no operation', len(r.dev[0].ops), ops)
        self.call(r, 0x04, 0)
        self.call(r, 0x0F, 0, al=1)
        self.call(r, 0x1A, 0, al=1)
        seq = r.w(0, SEQ)
        self.call(r, 0x05, 0)
        self.check('05h with break: one change', r.w(0, SEQ), seq + 1)
        self.check('05h with break: break ends', r.applied[0]['brk'], 0)
        self.check('05h with break: flow kept', r.applied[0]['flow'], 1)
        self.call(r, 0x00, 0, al=0xE3)
        self.check('00h in BIOS mode: flow cleared', r.applied[0]['flow'], 0)
        # 04h, 05h, 04h
        o = self.call(r, 0x04, 0)
        self.check('04h after 05h: AX', o['ax'], 0x1954)
        self.check('04h after 05h: FOSSIL mode', r.b(0, FE), 3)
        # a session opened by a send raises DTR before the byte goes (S3)
        r = self.rig()
        self.call(r, 0x01, 0, al=0x41)
        self.check('the first call a send: the lines when it went', r.dev[0].sent_mcr, [3])
        # 0Fh's bits kept apart (S5)
        for al, want in ((0x01, 0x01), (0x08, 0x08), (0x02, 0x02), (0x0B, 0x0B), (0xF2, 0x02), (0x04, 0)):
            self.call(r, 0x0F, 0, al=al)
            self.check('0Fh AL %02X: the flow control' % al, r.applied[0]['flow'], want)

    def t_13_info(self):
        r = self.rig()
        al = (5 << 5) | (3 << 3) | (1 << 2) | 2
        self.call(r, 0x00, 0, al=al)
        r.dev[0].stall = True
        self.call(r, 0x0B, 0, al=1)
        r.dev[0].inbound = [9, 9]
        self.call(r, 0x0C, 0)
        r.m.put(lin(BSEG, 0x40), b'\xEE' * 32)
        o = self.call(r, 0x1B, 0, cx=40, di=0x40)
        buf = bytes(r.m.mem[lin(BSEG, 0x40):lin(BSEG, 0x40) + 20])
        self.check('1Bh: AX', o['ax'], 19)
        self.check('1Bh: size and version', buf[0:4], b'\x13\x00\x05\x00')
        self.check('1Bh: the name', (buf[4] | buf[5] << 8, buf[6] | buf[7] << 8), (self.hdr['s14_fid'], CSEG))
        self.check('1Bh: the rings', [buf[i] | buf[i + 1] << 8 for i in (8, 10, 12, 14)],
                   [SER_RX, SER_RX - 2, SER_TX, SER_TX - 1])
        self.check('1Bh: 80 by 25', buf[16:18], b'\x50\x19')
        self.check('1Bh: the line as set (S4)', buf[18], al)
        self.check('1Bh: nothing past 19 bytes', buf[19], 0xEE)
        r.m.put(lin(BSEG, 0x40), b'\xEE' * 32)
        o = self.call(r, 0x1B, 0, cx=10, di=0x40)
        self.check('1Bh, CX 10: AX', o['ax'], 10)
        self.check('1Bh, CX 10: byte 10 untouched', r.m.mem[lin(BSEG, 0x4A)], 0xEE)
        self.call(r, 0x04, 0)
        self.call(r, 0x00, 0, al=0x03)
        self.call(r, 0x1B, 0, cx=19, di=0x40)
        self.check('1Bh FOSSIL, 19200 8N1', r.m.mem[lin(BSEG, 0x40) + 18], 0x03)
        self.call(r, 0x00, 0, al=0xE3)
        self.call(r, 0x05, 0)
        self.call(r, 0x1B, 0, cx=19, di=0x40)
        self.check('1Bh BIOS mode, 9600 8N1', r.m.mem[lin(BSEG, 0x40) + 18], 0xE3)

    def t_14_timeout(self):
        r = self.rig()
        r.set_tick(0x1800B0 - 5)
        o, n = self.recv_timeout(r)
        self.ok('02h across midnight: %d passes' % n, 17 <= n <= 19)
        o, n = self.recv_timeout(r, 1)
        self.ok('02h on the second port (COM3, its byte 0): %d passes' % n, 17 <= n <= 19)

        def back(rr, p):
            if rr.passes == 4:
                rr.set_tick(rr.tick() - 1000)
        r.on_pass = back
        r.set_tick(50000)
        r.passes = 0
        o = self.call(r, 0x02, 0)
        self.ok('02h, the count set back: %d passes' % r.passes, 17 <= r.passes <= 20)
        for start, to in ((50000, 10000), (0x10005, 0x0FFF0), (0x2FFFF, 0x10000)):
            def jump(rr, p, to=to):
                if rr.passes == 4:
                    rr.set_tick(to)
            r.on_pass = jump
            r.set_tick(start)
            r.passes = 0
            self.call(r, 0x02, 0)
            self.ok('02h, the count set from %X to %X: %d passes' % (start, to, r.passes),
                    17 <= r.passes <= 20)
        # forward across the low word's wrap: elapsed ticks counted, no early end
        r.on_pass = None
        r.set_tick(0x1FFF8)
        o, n = self.recv_timeout(r)
        self.ok('02h across a low word\'s wrap: %d passes' % n, 17 <= n <= 19)
        r.on_pass = None
        r = self.rig(bios=(0, 0, 0, 0), first=5)
        o, n = self.recv_timeout(r)
        self.ok('02h on COM5 (no BIOS byte): %d passes' % n, 17 <= n <= 19)

    def t_15b_windows(self):
        """Windows' driver runs the worker (SAF_WIN): the handler serves as in DOS, waits,
        and asks the stopped image for no pass."""
        for fossil in (False, True):
            r = self.rig()
            if fossil:
                self.call(r, 0x04, 0)
            r.m.mem[lin(CSEG, self.hdr['ho_on'])] = 1
            r.m.mem[lin(CSEG, self.hdr['ser_area']) + 5] |= 4
            r.refuse = True                     # a pass asked for would fail the call
            looks = []

            def worker(m, r=r, looks=looks):
                looks.append(m.iflag)
                if len(looks) == 3:             # the VxD's worker fills the ring during the wait
                    base = r.ring(0, 'rx')
                    r.m.mem[base + r.w(0, RXWR) % SER_RX] = 0x66
                    r.setw(0, RXWR, r.w(0, RXWR) + 1)
                if len(looks) > 6:
                    raise Stop('still waiting')
                m.cf = 0
                return 'ret'
            r.m.traps[lin(CSEG, self.hdr['s14_wait_check'])] = worker
            window, held = lin(CSEG, self.hdr['s14_window']), []
            inside = lin(CSEG, self.hdr['s14_in'])
            step = r.m.step

            def watch(r=r, step=step, held=held):
                if r.m.lin(r.m.s[1], r.m.ip) == window:
                    held.append((bool(r.m.iflag), r.m.mem[inside]))
                step()
            r.m.step = watch
            n0 = r.passes
            what = 'served by Windows, %s' % ('FOSSIL' if fossil else 'BIOS')
            try:
                o = self.call(r, 0x02, 0)
                self.check(what + ': 02h waits for the byte', o['ax'] & 0xFF, 0x66)
                self.check(what + ': 02h AH bit 7', o['ax'] & 0x8000, 0)
            except Stop as stop:
                self.ok(what + ': 02h waits: %s' % stop, False)
            self.check(what + ': passes', r.passes - n0, 0)
            # interrupts open in the wait, and no call counted while they are
            self.check(what + ': the window', (bool(held), set(held)), (True, {(True, 0)}))
            slot = lin(CSEG, self.hdr['req_ser'])
            self.ok(what + ': no request published', not any(addr == slot for addr, *_ in r.m.wlog))

    def t_15_nowait(self):
        for name, count in (('busy', 1), ('api_busy', 1), ('req_dos', 1), ('req_i13', 1),
                            ('in13', 1), ('ho_on', 1), ('rst_on', 1), ('stop_run', 1),
                            ('stop_run', 2), ('gate', 1), ('refused', 1)):
            for fossil in (False, True):
                r = self.rig()
                if fossil:
                    self.call(r, 0x04, 0)
                if name == 'gate':
                    r.gate_closed = True
                elif name == 'refused':
                    r.refuse = True
                else:
                    r.m.mem[lin(CSEG, self.hdr[name])] = count
                stopping = name in ('ho_on', 'rst_on', 'stop_run')
                if stopping:
                    r.m.mem[lin(CSEG, self.hdr['ho_pass'])] = 1
                # A missing guard must fail without waiting forever in FOSSIL mode.
                if stopping or name == 'in13':
                    r.refuse = True
                n0 = r.passes
                o = self.call(r, 0x02, 0)
                what = '%s=%d, %s' % (name, count, 'FOSSIL' if fossil else 'BIOS')
                self.check(what + ': 02h AH bit 7', o['ax'] & 0x8000, 0x8000)
                self.check(what + ': passes', r.passes - n0, 1 if name == 'refused' else 0)
                if stopping or name == 'in13':
                    slot = lin(CSEG, self.hdr['req_ser'])
                    self.ok(what + ': no request published', not any(
                        addr == slot for addr, *_ in r.m.wlog))
                # the rings still served
                base = r.ring(0, 'rx')
                r.m.mem[base + r.w(0, RXWR) % SER_RX] = 0x66
                r.setw(0, RXWR, r.w(0, RXWR) + 1)
                o = self.call(r, 0x02, 0)
                self.check(what + ': 02h from the ring', o['ax'] & 0xFF, 0x66)
                o = self.call(r, 0x08, 0)
                o = self.call(r, 0x01, 0, al=0x31)
                self.check(what + ': 01h put', r.w(0, TXWR), 1)

    def t_delayed_tx_purge(self):
        r = self.rig()
        r.setw(0, TXRD, 0xFFFE)
        r.setw(0, TXWR, 0xFFFE)
        r.refuse = True
        self.call(r, 0x0B, 0, al=0x41)
        self.call(r, 0x09, 0)
        self.check("09h saves the boundary while the worker is delayed", r.w(0, TXPURGE_END), 0xFFFF)
        self.check("0Bh still accepts a byte after 09h", self.call(r, 0x0B, 0, al=0x42)['ax'], 1)
        r.refuse = False
        self.call(r, 0x08, 0)
        self.check("the delayed purge leaves the later byte for transmission", r.dev[0].out, [0x42])

    def t_16_other(self):
        r = self.rig()
        o = self.call(r, 0x07, 0)
        self.check('07h: AX DX', (o['ax'], o['dx']), (0x121C, 55))
        self.call(r, 0x06, 0, al=0)
        self.check('06h 0: DTR dropped', r.applied[0]['mcr'], 2)
        self.call(r, 0x06, 0, al=1)
        self.check('06h 1: DTR raised', r.applied[0]['mcr'], 3)
        self.call(r, 0x1A, 0, al=1)
        self.check('1Ah 1: a break', r.applied[0]['brk'], 1)
        self.call(r, 0x1A, 0, al=0)
        self.check('1Ah 0: no break', r.applied[0]['brk'], 0)
        o = self.call(r, 0x05, 0, al=0)
        self.check('05h BIOS mode, AL 0: BL the lines', o['bx'] & 0xFF, 3)
        self.call(r, 0x05, 0, al=1, bx=0x0001)
        self.check('05h BIOS mode, AL 1: the lines set', r.applied[0]['mcr'], 1)
        r.dev[0].stall = True
        self.call(r, 0x0B, 0, al=1)
        self.call(r, 0x09, 0)
        self.check('09h: the transmit ring empty', r.w(0, TXWR), r.w(0, TXRD))
        self.check('09h: counted', r.applied[0]['purge'][0], 1)
        r.dev[0].inbound = [1, 2, 3]
        self.call(r, 0x0C, 0)
        r.dev[0].inbound = [4]
        self.call(r, 0x0A, 0)
        self.check('0Ah: the receive ring empty', r.w(0, RXRD), r.w(0, RXWR))
        self.check('0Ah: the core\'s bytes dropped', r.dev[0].inbound, [])
        o = self.call(r, 0x0C, 0)
        self.check('0Ch, none: AX', o['ax'], 0xFFFF)
        r.dev[0].inbound = [0x99]
        o = self.call(r, 0x0C, 0)
        self.check('0Ch, one: AX', o['ax'], 0x0099)
        o = self.call(r, 0x0C, 0)
        self.check('0Ch again: not taken', o['ax'], 0x0099)
        r.dev[0].stall = False
        o = self.call(r, 0x0B, 0, al=0x44)
        self.check('0Bh: AX', o['ax'], 1)
        self.check('0Bh: sent', r.dev[0].out[-1:], [0x44])
        # the functions that name no port: chained by DX while no port is in FOSSIL mode,
        # served whatever DX holds once one is (question 845)
        self.call(r, 0x11, 0, dx=0x0205)
        self.ok('11h, DX 0205h, no port in FOSSIL mode: chained', r.chained is not None)
        self.call(r, 0x04, 1)
        r.key = None
        o = self.call(r, 0x0D, 0, dx=0x0100)
        self.ok('0Dh, DX 0100h, a port in FOSSIL mode: served', r.chained is None)
        self.check('0Dh, no key: AX', o['ax'], 0xFFFF)
        r.key = 0x1E61
        o = self.call(r, 0x0D, 0)
        self.check('0Dh, a key: AX', o['ax'], 0x1E61)
        o = self.call(r, 0x0E, 0)
        self.check('0Eh: AX', o['ax'], 0x1E61)
        o = self.call(r, 0x10, 0, al=1)
        self.check('10h: AX', o['ax'], 0)
        r.int_calls = []
        self.call(r, 0x11, 0, dx=0x0205)
        self.check('11h through INT 10h', r.int_calls[-1][:3], ('10', 2, 0x0205))
        r.ops_before = None
        o = self.call(r, 0x12, 0)
        self.check('12h: DX', o['dx'], 0x0C22)
        self.call(r, 0x13, 0, al=0x41)
        self.check('13h through INT 29h', r.int_calls[-1], ('29', 0x41))
        self.call(r, 0x15, 0, al=0x42)
        self.check('15h through INT 10h', r.int_calls[-1][:4], ('10', 0x0E, r.int_calls[-1][2], 0x42))
        o = self.call(r, 0x16, 0)
        self.check('16h: AX', o['ax'], 0xFFFF)
        self.call(r, 0x14, 0)
        self.call(r, 0x17, 0)
        # 08h: until all was sent, and the device's going ends it
        r.dev[0].stall = True
        self.call(r, 0x0B, 0, al=0x45)

        def go(rr, p):
            if rr.passes == 10:
                rr.dev[0].stall = False
        r.on_pass = go
        r.passes = 0
        o = self.call(r, 0x08, 0)
        self.check('08h, success: AX kept', o['ax'], 0x0800)
        self.check('08h: sent', r.dev[0].out[-1:], [0x45])
        self.check('08h: the passes', r.passes, 10)
        r.dev[0].stall = True
        r.dev[0].busy_stuck = True
        self.call(r, 0x0B, 0, al=0x46)

        def gone(rr, p):
            if rr.passes == 7:
                rr.remove(0)
        r.on_pass = gone
        r.passes = 0
        o = self.call(r, 0x08, 0)
        self.check('08h, the device taken out: AH bit 7', o['ax'], 0x8800)
        self.check('08h, the device taken out: ended', r.passes, 7)

    def t_17_replaced(self):
        # the device taken out and another put in during one pass: the wait ends, and the
        # new device's room or bytes are not used by the old call
        r = self.rig()
        r.dev[0].stall = True
        r.m.put(lin(BSEG, 0), bytes(256))
        self.call(r, 0x19, 0, cx=256, di=0)
        tx = r.w(0, TXWR)

        def swap_tx(rr, p):
            if rr.passes == 5:
                rr.remove(0)
                rr.attach(0)
                rr.dev[0].stall = False
        r.on_pass = swap_tx
        r.passes = 0
        o = self.call(r, 0x01, 0, al=0x77)
        self.check('01h, the device replaced at a pass that made room: AH bit 7', o['ax'] & 0x8000, 0x8000)
        self.check('01h, the device replaced: nothing put', r.w(0, TXWR), tx)
        self.check('01h, the device replaced: ended there', r.passes, 5)
        for fossil in (False, True):
            r = self.rig()
            if fossil:
                self.call(r, 0x04, 0)

            def swap_rx(rr, p):
                if rr.passes == 5:
                    rr.remove(0)
                    rr.attach(0)
                    rr.dev[0].inbound = [0x55]
            r.on_pass = swap_rx
            r.passes = 0
            rd = r.w(0, RXRD)
            o = self.call(r, 0x02, 0)
            what = '02h %s, the device replaced at a pass that brought a byte' % ('FOSSIL' if fossil else 'BIOS')
            self.check(what + ': AH bit 7', o['ax'] & 0x8000, 0x8000)
            self.check(what + ': the byte left in the ring', r.w(0, RXRD), rd)

    def t_18_break(self):
        r = self.rig()
        self.call(r, 0x1A, 0, al=1)
        self.call(r, 0x04, 0)
        self.check('a break, then 04h: ended', r.applied[0]['brk'], 0)
        self.call(r, 0x1A, 0, al=1)
        ops = len(r.dev[0].ops)
        self.call(r, 0x05, 0)
        self.check('a break, then 05h: ended', r.applied[0]['brk'], 0)
        self.check('a break, then 05h: one operation', len(r.dev[0].ops), ops + 1)
        self.check('a break, then 05h: DTR and RTS as they were', r.applied[0]['mcr'], 3)
        self.check('a break, then 05h: BIOS mode', r.b(0, FE), 1)

    def t_19_portless(self):
        r = self.rig()
        o = self.call(r, 0x07, 0, dx=0x1234)
        self.ok('07h, DX 1234h, no port in FOSSIL mode: chained', r.chained is not None)
        self.call(r, 0x04, 0)
        o = self.call(r, 0x07, 0, dx=0x1234)
        self.ok('07h, DX 1234h, a port in FOSSIL mode: served', r.chained is None)
        self.check('07h, DX 1234h: AX DX', (o['ax'], o['dx']), (0x121C, 55))
        o = self.call(r, 0x16, 0, dx=0x4321, al=1)
        self.ok('16h, DX 4321h: served', r.chained is None)
        self.check('16h, DX 4321h: AX', o['ax'], 0xFFFF)
        o = self.call(r, 0x03, 0, dx=0x1234)
        self.ok('03h, DX 1234h: chained, it names a port', r.chained is not None)

    def t_20_flags(self):
        # the caller's flags come back as they went in, whatever they were
        for flags in (0x0EC3, 0x0402, 0x0A83):
            r = self.rig()
            r.dev[0].inbound = list(range(40))
            self.call(r, 0x0C, 0, flags=flags)
            for fn, kw in ((0x00, {'al': 0xE3}), (0x01, {'al': 1}), (0x02, {}),
                           (0x18, {'cx': 8, 'di': 0}), (0x19, {'cx': 8, 'di': 0}),
                           (0x1B, {'cx': 19, 'di': 0x100}), (0x03, {}), (0x04, {}), (0x05, {}),
                           (0x1C, {})):
                o = self.call(r, fn, 0, flags=flags, **kw)
            self.check('flags %04X: 18h read its bytes forwards' % flags,
                       bytes(r.m.mem[lin(BSEG, 0):lin(BSEG, 8)]), bytes(range(1, 9)))

    def t_21_nested(self):
        # INT 14h from inside a pass: answered from the rings, no pass, no wait
        r = self.rig()
        got = []

        def inner(rr, p):
            if rr.passes == 3 and not got:
                got.append(rr.nested(0x02, dx=rr.coms[0] - 1))
                base = rr.ring(0, 'rx')
                rr.m.mem[base + rr.w(0, RXWR) % SER_RX] = 0x61
                rr.setw(0, RXWR, rr.w(0, RXWR) + 1)
                got.append(rr.nested(0x02, dx=rr.coms[0] - 1))
                got.append(rr.nested(0x01, al=0x62, dx=rr.coms[0] - 1))
        r.on_pass = inner
        r.passes = 0
        o = self.call(r, 0x02, 0)
        self.check('nested 02h, nothing: AH bit 7, no pass', (got[0][0]['ax'] & 0x8000, got[0][1]), (0x8000, 0))
        self.check('nested 02h, a byte: AX, no pass', (got[1][0]['ax'], got[1][1]), (0x0061, 0))
        self.check('nested 01h: no pass', got[2][1], 0)
        self.check('the outer 02h: it times out on its own', o['ax'] & 0x8000, 0x8000)
        self.check("the nested 01h's byte sent at the outer's next pass", r.dev[0].out, [0x62])
        self.check('nested: s14_in back to 0', r.m.mem[lin(CSEG, self.hdr['s14_in'])], 0)


# ---- the altered copies of design record 0016, section 1.1, each of which must fail


# JSON lines fixtures. Values are integers unless a byte string is given as
# hex. Deltas assign final values; all unlisted area bytes must stay as found.
# The default snapshot is an open, attached COM1 at 9600 8N1 with DTR and RTS
# high, empty rings, and zero event and change counts. Calls in a vector share
# the same area, device, clock and caller memory.
FIXTURES = Path(HERE).parent / 'dos-host'
PORT_FIELDS = {
    'fe': (FE, 1), 'seq': (SEQ, 2), 'baud': (BAUD, 4),
    'data': (DATA, 1), 'parity': (PAR, 1), 'stop': (STOP, 1),
    'mcr': (MCR, 1), 'brk': (BRK, 1), 'flow': (FLOW, 1),
    'ptx': (PTX, 1), 'prx': (PRX, 1), 'txend': (TXPURGE_END, 2),
    'txwr': (TXWR, 2), 'txrd': (TXRD, 2), 'rxwr': (RXWR, 2), 'rxrd': (RXRD, 2),
    'present': (PRESENT, 1), 'gen': (GEN, 1), 'done': (DONESEQ, 2),
    'txbusy': (TXBUSY, 1), 'msr': (MSR, 1), 'linegen': (30, 2), 'lineack': (46, 2),
    'lsrack': (LSRACK, 4), 'msrack': (MSRACK, 4), 'lsrcnt': (LSRCNT, 4), 'msrcnt': (MSRCNT, 4),
}
REGISTERS = frozenset('ax bx cx dx si di bp ds es ss sp'.split())
REG_WORD = {'bl': 'bx'}
MODES = ('BIOS', 'FOSSIL')


def fixture_rows(suffix):
    with (FIXTURES / ('rdcui14.' + suffix)).open(encoding='ascii') as f:
        return [json.loads(line) for line in f]


def function_key(code, mode, count):
    return (f'{code:02X}' if code < count else '>1B', mode)


def vector_coverage(table_rows, vectors, count):
    table = {(row['code'], row['mode']): row for row in table_rows}
    required = {function_key(code, mode, count) for code in range(count + 1) for mode in MODES}
    if len(table) != len(table_rows) or table.keys() != required:
        raise ValueError('function rows missing, unexpected or repeated: %s' %
                         sorted(required.symmetric_difference(table)))
    for key, row in table.items():
        # FSC-0015 revision 5, functions 04h, 10h, 14h and 16h.
        code = row['code']
        if code in ('10', '14', '16') and 'al' not in row['read']:
            raise ValueError('missing AL input for %s %s' % key)
        if code == '04' and row.get('documented_operands') != ['bx=4F50h', 'es:cx']:
            raise ValueError('missing BX=4F50h with ES:CX for %s %s' % key)
        answered = {REG_WORD.get(r, r) for r in row['answered']}
        preserved = set(row['preserved'])
        if 'bl' in row['answered']:
            preserved.remove('bh')
        if (answered | preserved != REGISTERS
                or answered.intersection(preserved) or row['flags'] != 'preserve'):
            raise ValueError('invalid register or flag contract for %s %s' % key)
    covered = set()
    names = set()
    for vector in vectors:
        name = vector['case']
        if name in names or not vector['steps']:
            raise ValueError('repeated or empty vector: ' + name)
        names.add(name)
        if 'dos: n/a' in vector:
            if not vector['dos: n/a'].strip():
                raise ValueError('DOS exception needs a reason: ' + name)
            continue
        for step in vector['steps']:
            key = function_key(step['code'], step.get('mode', vector['mode']), count)
            if key not in table:
                raise ValueError('unknown function or mode in ' + name)
            covered.add(key)
    if covered != required:
        raise ValueError('missing DOS vectors: %s' % sorted(required - covered))
    return table


def port_patch(memory, base, fields):
    for name, value in fields.items():
        off, size = PORT_FIELDS[name]
        memory[base + off:base + off + size] = value.to_bytes(size, 'little')


def ring_patch(memory, base, changes):
    for offset, value in changes:
        memory[base + offset] = value


def vector_rig(suite, vector):
    initial = vector['initial']
    r = suite.rig(bios=(0, 0, 0, 0), first=initial.get('first', 0))
    m = r.m.mem
    port_patch(m, r.pb[0], dict(fe=3 if vector['mode'] == 'FOSSIL' else 1, mcr=3))
    port_patch(m, r.pb[0], initial.get('port', {}))
    for direction in ('tx', 'rx'):
        ring_patch(m, r.ring(0, direction), initial.get(direction, []))
    r.set_tick(initial.get('tick', 0x1000))
    m[0x47c] = initial.get('timeout', 0)
    r.key = initial.get('key')
    r.refuse = initial.get('refuse', False)
    r.dev[0].stall = initial.get('stall', False)
    r.dev[0].busy_stuck = initial.get('busy_stuck', False)
    if 'bios_claim' in initial:
        r.m.set16(0x400, initial['bios_claim'])
    caller = bytes.fromhex(initial.get('caller', ''))
    m[lin(BSEG, 0x3333):lin(BSEG, 0x3333) + len(caller)] = caller
    return r


def vector_events(r, p, event):
    port_patch(r.m.mem, r.pb[p], event.get('port', {}))
    if 'inbound' in event:
        r.dev[p].inbound.extend(event['inbound'])
    if event.get('resume_tx'):
        r.dev[p].busy_stuck = False
    if 'stop_gen' in event:
        r.m.set16(lin(CSEG, r.hdr['stop_gen']), event['stop_gen'])


def caller_reply(r, spec):
    # @name is the relocated four-byte far pointer from the 1Bh reply.
    before, token, after = spec.partition('@name')
    if not token:
        return bytes.fromhex(before)
    offset = r.hdr['s14_fid']
    pointer = offset.to_bytes(2, 'little') + CSEG.to_bytes(2, 'little')
    if after.startswith('[:3]'):
        pointer, after = pointer[:3], after[4:]
    return bytes.fromhex(before) + pointer + bytes.fromhex(after)


def vector_call(suite, r, step, row, api):
    fn = step['code']
    call = step['call']
    m = r.m
    end = lin(CSEG, r.hdr['ser_area_end'])
    before = [bytes(m.mem[p:p + 64]) for p in r.pb]
    expected = bytearray(m.mem[r.area:end])
    delta = dict(step['delta'])
    if api:
        delta.update(step.get('abi_1_delta', {}))
    port_patch(expected, r.pb[0] - r.area, delta)
    for direction, changes in (('tx', step['ring_writes']), ('rx', step.get('rx_delta', []))):
        ring_patch(expected, r.ring(0, direction) - r.area, changes)

    start = r.passes
    dev = r.dev[0]
    sent, operations = len(dev.out), len(dev.ops)
    interrupt = len(r.int_calls)
    scheduled = {int(at): action for at, action in step.get('events', {}).items()}

    def on_pass(rig, p):
        vector_events(rig, p, scheduled.pop(rig.passes - start, {}))

    r.on_pass = on_pass
    try:
        out = r.call(fn, **call)
    except (i86.Unsupported, Stop) as exc:
        suite.check('call completed', str(exc), None)
        return
    suite.check('scheduled worker events left', scheduled, {})
    suite.check('fake worker errors', r.errs, [])
    r.errs.clear()
    suite.check('chain', r.chained is not None, step.get('chained', False))
    if r.chained:
        suite.check('live chain flags', r.chained[2] & 0x0EC1, r.last_in['flags'] & 0x0CC1)
    else:
        suite.pointer_order(r, fn, before)
    answers = step['registers']
    allowed = {REG_WORD.get(reg, reg) for reg in row['answered']}
    suite.ok('expected replies name output registers', answers.keys() <= allowed)
    for reg in REGISTERS:
        value = r.last_in.get(reg, {'ss': SSEG, 'sp': 0xFFF0}.get(reg))
        suite.check(reg, out[reg], answers.get(reg, value))
    if 'bl' in row['answered']:
        suite.check('bh preserved', out['bx'] >> 8, r.last_in['bx'] >> 8)
    suite.check('flags', out['flags'] & 0x0EC1, r.last_in['flags'] & 0x0EC1)
    suite.check('upper ECX', m.hi[i86.CX], 0xA5A5)
    suite.check('worker passes', r.passes - start, step['passes'])
    suite.check('worker operations', [dict(op, purge=list(op['purge'])) for op in dev.ops[operations:]],
                step['worker'])
    suite.check('bytes sent', dev.out[sent:], step['sent'])
    suite.check('BIOS and console calls', [list(regs) for regs in r.int_calls[interrupt:]], step['interrupts'])
    if 'tick' in step:
        suite.check('BIOS ticks', r.tick(), step['tick'])

    writes = [(a, size, value) for a, size, value, _, _ in m.wlog]
    tx = r.ring(0, 'tx')
    suite.check('TX ring writes', [[a - tx, v] for a, _, v in writes if tx <= a < tx + SER_TX],
                step['ring_writes'])
    for name in ('rxrd', 'txwr'):
        off = PORT_FIELDS[name][0]
        count = sum(a == r.pb[0] + off for a, _, _ in writes)
        moved = name in delta and delta[name] != int.from_bytes(before[0][off:off + 2], 'little')
        # Explicit purges publish their RX boundary even if already empty.
        if name == 'rxrd' and fn in (4, 10):
            moved = True
        suite.check(name + ' publications', count, int(moved))
    # Report changed offsets rather than dumping both rings.
    suite.check('area delta', [(i, value) for i, value in enumerate(m.mem[r.area:end]) if value != expected[i]], [])
    es, di = r.last_in['es'], r.last_in['di']
    caller = caller_reply(r, step['caller'])
    suite.check('caller writes', [(a, n, v) for a, n, v in writes if a >= lin(BSEG, 0)],
                [(lin(es, (di + i) & 0xffff), 1, value) for i, value in enumerate(caller)])
    if '@name' in step['caller']:
        name = lin(CSEG, r.hdr['s14_fid'])
        suite.check('relocated name', bytes(m.mem[name:name + 24]), b'RDCUDOS USB serial port\0')


def vector_run(binary, header, rows, vectors, api, quiet=False):
    # Count the entries of the assembled table using its bounding labels.
    count, extra = divmod(header['s14_open'] - header['s14_tab'], 2)
    if extra or binary[header['int14'] + 6:header['int14'] + 9] != bytes((0x54, 0x19, count - 1)):
        raise ValueError('assembled dispatcher table and entry signature disagree')
    table = vector_coverage(rows, vectors, count)
    suite = Suite(binary, header, quiet=quiet)
    for vector in vectors:
        if 'dos: n/a' in vector:
            continue
        r = vector_rig(suite, vector)
        for i, step in enumerate(vector['steps']):
            mode = step.get('mode', vector['mode'])
            suite.case = '%s step %d' % (vector['case'], i + 1)
            suite.check('initial mode', bool(r.b(0, FE) & 2), mode == 'FOSSIL')
            row = table[function_key(step['code'], mode, count)]
            vector_call(suite, r, step, row, api)
    return suite


def check_vector_rejections(binary, header, rows, vectors):
    broken = copy.deepcopy(vectors)
    broken[0]['steps'][0]['registers']['ax'] ^= 1
    if not vector_run(binary, header, rows, broken, 0, quiet=True).fails:
        raise AssertionError('corrupted expected AX passed')
    for short_rows, short_vectors in ((rows[2:], vectors),
                                      (rows, [v for v in vectors if v['case'] != 'bios-14'])):
        try:
            vector_run(binary, header, short_rows, short_vectors, 0, quiet=True)
        except ValueError:
            continue
        raise AssertionError('missing function row or vector passed')
    print('ser14 vectors: corrupted AX, missing function row and missing mode coverage rejected')



ALTERATIONS = [
    *[('pass while ' + flag + ' is set',
       '        cmp byte [' + flag + '], 0' + comment + '\n        jne .nw\n', '')
      for flag, comment in (('in13', '             ; the previous BIOS disk handler is still active'),
                            ('stop_run', ''),)],
    ('pass while rst_on is set', '.nho:   cmp byte [rst_on], 0\n        jne .nw\n', '.nho:\n'),
    ('pass while ho_on is set',
     '        cmp byte [ho_on], 0\n        je .nho\n        test byte [ser_area+SA_FLAGS], SAF_WIN\n        jz .nw\n', ''),
    ('a wait not made where Windows serves the ports',
     '        je .nho\n        test byte [ser_area+SA_FLAGS], SAF_WIN\n        jz .nw\n.nho:',
     '        je .nho\n        jmp .nw\n.nho:'),
    ('a pass asked of the stopped image',
     '        jz .image\n        call s14_wait_check\n', '        jmp .image\n        call s14_wait_check\n'),
    ('live flags clobbered at chain', '.forward:\n        popf\n',
     '.forward:\n        add sp, 2\n'),
    ('chain through vector zero', '        mov ah, 80h                     ; no BIOS handler for this port\n        iret\n',
     '        jmp far [cs:old14]\n'),
    ("S2: a FOSSIL receive's wait not ended by the device's going",
     "s14_wait:\n        call s14_pass\n        jc .r\n        call s14_wait_live\n",
     "s14_wait:\n        call s14_pass\n"),
    ("05h clears flow while ending a break",
     "        and byte [si+SP_FE], ~SPF_FOSSIL\n",
     "        and byte [si+SP_FE], ~SPF_FOSSIL\n        mov byte [si+SP_FLOW], 0\n"),
    ("00h in BIOS mode keeps flow",
     "        mov byte [si+SP_FLOW], 0       ; BIOS initialisation releases a FOSSIL hold\n",
     ""),
    ("S3: the session's lines not counted at its open",
     "        or byte [si+SP_MCR], 3\n        inc word [si+SP_SEQ]\n",
     "        or byte [si+SP_MCR], 3\n"),
    ("S4: the information's line always 9,600 8N1",
     "        call s14_code\n        mov [ss:bx+18], al\n",
     "        mov byte [ss:bx+18], 0E3h\n"),
    ("S5: the two directions of XON and XOFF one bit",
     "        and al, 0Bh\n        mov [si+SP_FLOW], al\n",
     "        and al, 0Bh\n        test al, 09h\n        jz .z\n        or al, 09h\n"
     ".z:     mov [si+SP_FLOW], al\n"),
    ("S6: 04h empties no ring",
     "        call s14_rxpurge\n        call s14_txpurge\n        mov byte [si+SP_FLOW], 0\n",
     "        mov byte [si+SP_FLOW], 0\n"),
    # and the order of the pointers' writes, which the record's step 3 tests as well
    ("O1: the transmit count written before its byte",
     "        mov [ser_area+bx], al\n        inc word [si+SP_TXWR]\n",
     "        inc word [si+SP_TXWR]\n        mov [ser_area+bx], al\n"),
    ("O2: the receive count written before its byte is read",
     "        mov al, [ser_area+bx]\n        inc word [si+SP_RXRD]\n",
     "        inc word [si+SP_RXRD]\n        mov al, [ser_area+bx]\n"),
    ("O3: a setting counted before it is written",
     "        mov [si+SP_BRK], al\n        jmp s14_changed\n",
     "        inc word [si+SP_SEQ]\n        mov [si+SP_BRK], al\n        jmp s14_pass\n"),
    ("O4: the block's write count written in two halves",
     "        mov [cs:si+SP_TXWR], bx\n",
     "        mov [cs:si+SP_TXWR], bl\n        mov [cs:si+SP_TXWR+1], bh\n"),
    ("O7: purge boundary published after its count",
     "        mov [si+SP_TXPURGE_END], ax\n%if RDCU_API_V09\n        push dx\n",
     "        inc byte [si+SP_PURGETX]\n        mov [si+SP_TXPURGE_END], ax\n"
     "        dec byte [si+SP_PURGETX]\n%if RDCU_API_V09\n        push dx\n"),
    ("O6: the transmit count moved past the ring and put back before the byte",
     "        and bx, SER_TX - 1\n        add bx, [si+SP_TXOFF]\n        mov [ser_area+bx], al\n",
     "        push word [si+SP_TXWR]\n        add word [si+SP_TXWR], 257\n        pop word [si+SP_TXWR]\n"
     "        and bx, SER_TX - 1\n        add bx, [si+SP_TXOFF]\n        mov [ser_area+bx], al\n"),
    ("O5: the block's write count published before its bytes, and written again after them",
     "        mov bx, [cs:si+SP_TXWR]\n        mov ax, [bp+F_DI]\n",
     "        mov bx, [cs:si+SP_TXWR]\n        push bx\n        add bx, cx\n"
     "        mov [cs:si+SP_TXWR], bx\n        pop bx\n        mov ax, [bp+F_DI]\n"),
]



# The vector step and check that each altered copy must fail.
ALTERATION_CHECKS = {
    'S2': ('fossil-replaced-in-receive step 1', 'ax'),
    'S3': ('bios-first-send step 1', 'worker operations'),
    'S4': ('fossil-1b step 1', 'caller writes'),
    'S5': ('fossil-0f step 1', 'worker operations'),
    'S6': ('fossil-04 step 1', 'worker operations'),
    'O1': ('bios-01 step 1', 'port 0: the bytes a count publishes written before it'),
    'O2': ('bios-02 step 1', 'port 0: every byte read before the read count passed it'),
    'O3': ('bios-1a step 1', 'port 0: the settings counted after they were written'),
    'O4': ('bios-19 step 1', 'the word at +16 written whole'),
    'O5': ('bios-19 step 1', 'port 0: the bytes a count publishes written before it'),
    'O6': ('bios-01 step 1', 'txwr publications'),
    'O7': ('bios-09 step 1', 'purge boundary published before the purge count'),
}


# Run the shell's own request loop and timer on the 386, with only the
# gate and the call below the timer faked. The existing ring cases use i86.
REAL_DEFS = """
RDCU_E_TIMER equ 2
RDCU_TA_IRQ equ 9
RDCU_TA_START equ 6
RDCU_TA_API_STOP equ 18
RDCU_TR_STOPPED equ 16
have_tsc db 0
ho_owed db 0
v86_owed db 0
v86_st db 0
v86_i67 dd 0
gate_vcpi_vec dd 0
st_calls times 4 dd 0
st_last times 4 dd 0
st_max times 4 dd 0
st_refused dd 0
st_khz dd 0
st_long1 times 4 dd 0
st_long5 times 4 dd 0
st_total dq 0
st_t0 dd 0
st_thr1 dd 0
st_thr5 dd 0
rdcu_log_max:
rdcu_req_aside: ret
callcore: ret
int14_call: int 14h
returned: hlt
"""

REAL_HDR = ('rdcu_timed', 'callcore', 'rdcu_req_aside', 'int14_call', 'returned', 's14_pass', 'rdcu_req_run.serial',
            'rdcu_req_run.ser_check')


def assemble_real(nasm, work, source, resident, name, api):
    timed = resident[resident.index('%ifndef RDCU_API_V09'):resident.index('; The faster poll')]
    loop = resident[resident.index('\nrdcu_req_run:'):resident.index('; Suspend under APM')]
    stub = STUB.replace('old14:  dd', '        dw ' + ', '.join(REAL_HDR) + '\nold14:  dd')
    stub = stub.replace('rdcu_req_run:\n.serial:        ret\n',
                        f'%define RDCU_API_V09 {api}\n' + REAL_DEFS + timed + loop)
    return assemble(nasm, work, source.replace('\n', '\r\n'), name, stub, HDR + REAL_HDR, real_timer=True)


class RequestMachine(rm386.CPU):
    def __init__(self, code, h):
        super().__init__()
        self.h = h
        self.s[rm386.CS] = self.s[rm386.DS] = CSEG
        self.s[rm386.SS] = SSEG
        self.mem[lin(CSEG, 0):lin(CSEG, len(code))] = code
        self.ivt = True
        self.mem[0x50:0x54] = h['int14'].to_bytes(2, 'little') + CSEG.to_bytes(2, 'little')
        self.calls = {(CSEG, h['rdcu_gate']): self.gate,
                      (CSEG, h['callcore']): self.core,
                      (CSEG, h['rdcu_req_aside']): self.aside}
        self.closed = False
        self.before_tick = None
        self.on_work = None
        self.attempts = 0
        self.work = 0
        self.asides = 0
        self.slot = h['req_ser']
        self.rq = h['ser_rq']
        self.events = []
        self.published = []
        self.timer_if = []
        self.run_near('ser_setup')
        for p in range(2):
            self.wr(rm386.CS, h['ser_area'] + 16 + p * 64 + PRESENT, 8, 1)

    def rd(self, seg, off, bits):
        if self.lin(seg, off) in (0x46C, 0x46E):
            assert not self.iflag, 'BIOS tick read with interrupts enabled'
        if self.lin(seg, off) == lin(CSEG, self.slot):
            assert not self.iflag, 'serial state read with interrupts enabled'
        return super().rd(seg, off, bits)

    def wr(self, seg, off, bits, v):
        addr = self.lin(seg, off)
        if addr == lin(CSEG, self.slot):
            assert not self.iflag, 'serial state written with interrupts enabled'
            if v == 1:
                self.published.append(self.contents()[4])
        if lin(CSEG, self.rq) <= addr < lin(CSEG, self.rq + 12):
            assert self.state() != 2, 'ser_rq written while the image owns it'
        super().wr(seg, off, bits, v)

    def state(self):
        return super().rd(rm386.CS, self.slot, 32)

    def contents(self):
        addr = lin(CSEG, self.rq)
        return bytes(self.mem[addr:addr + 12])

    def complete(self, status=0):
        # The fake image publishes the answer first, then state 3.
        super().wr(rm386.CS, self.rq + 2, 16, status)
        self.wr(rm386.CS, self.slot, 32, 3)

    def step(self):
        if self.ip == self.h['rdcu_timed']:
            self.timer_if.append(self.iflag)
            self.attempts += 1
            if self.iflag:
                # A BIOS tick can arrive before rdcu_timed masks interrupts.
                tick = int.from_bytes(self.mem[0x46C:0x470], 'little') + 1
                self.mem[0x46C:0x470] = tick.to_bytes(4, 'little')
                if self.before_tick:
                    self.iflag = 0
                    self.before_tick(self)
                    self.iflag = 1
        super().step()

    def gate(self, _):
        self.cf = int(self.closed)

    def aside(self, _):
        self.asides += 1
        self.cf = 1
        self.zf = 0

    def core(self, _):
        assert not self.iflag, 'image entered with interrupts enabled'
        assert self.r[rm386.AX] == 2, 'image called outside its timer entry'
        self.work += 1
        if self.on_work:
            self.on_work(self)

    def run_near(self, name, flags=0x202):
        self.set_flags_word(flags)
        self.put(rm386.SP, 16, 0xFFF0)
        self.ip = self.h[name]
        if name != 'int14_call':
            self.push(self.h['returned'], 16)
        self.stops[(CSEG, self.h['returned'])] = 'returned'
        self.limit = self.steps + 12000
        try:
            self.run()
        except rm386.Stop as e:
            assert e.why == 'returned', e.why

    def int14(self, fn, port=0, al=0):
        self.put(rm386.AX, 16, fn << 8 | al)
        self.put(rm386.DX, 16, port)
        self.run_near('int14_call', 0xEC3)
        assert self.flags_word() & 0xEC3 == 0xEC3, 'INT 14h changed the caller flags'
        return self.get(rm386.AX, 16)

    def pass_once(self):
        self.put(rm386.SI, 16, self.h['ser_area'] + 16)
        self.put(rm386.BP, 16, 0xF000)
        self.run_near('s14_pass', 2)
        assert not self.iflag, 's14_pass returned with interrupts enabled'
        return self.cf


def request_cases(code, h, api):
    def closed(m):
        m.closed = True

    def before_first_timer(m):
        m.before_tick = closed
        assert m.pass_once() == 1 and m.attempts == 1 and not m.work
        assert m.state() == 0 and m.contents()[2:4] == b'\xff\xff'

    def taken_then_resumed(m, old_status=0):
        def worker(r):
            port = r.contents()[4]
            r.events.append((r.state(), port))
            if r.work == 1:
                r.wr(rm386.CS, r.slot, 32, 2)
            else:
                r.complete(old_status if r.work == 2 else 0)

        m.on_work = worker
        m.before_tick = lambda r: closed(r) if r.attempts == 2 else None
        assert m.int14(0x0C) == 0xFFFF and m.attempts == 2
        assert m.state() == 2, 'the refused call freed a taken slot'
        old = m.contents()
        assert m.int14(0x0C, 1) == 0xFFFF and m.attempts == 3
        assert m.state() == 2 and m.contents() == old
        m.closed = False
        m.int14(0x0C, 1)
        assert m.events == [(1, 0), (2, 0), (1, 1)], m.events
        assert m.state() == 0 and m.contents()[4] == 1

    def done_as_gate_closes(m):
        def finish(r):
            r.closed = True
            r.complete()

        m.before_tick = finish
        assert m.pass_once() == 0 and m.attempts == 1 and not m.work
        assert m.state() == 0 and m.contents()[2:4] == b'\0\0'

    def wait_refused(m, fn, fossil):
        port = h['ser_area'] + 16
        if fossil:
            m.wr(rm386.CS, port + FE, 8, 3)
        if fn == 0x01:
            m.wr(rm386.CS, port + TXWR, 16, SER_TX)
        what = '%02Xh in %s mode' % (fn, 'FOSSIL' if fossil else 'BIOS')
        m.mem[0x47C] = 1
        taken = []

        def take(r):
            assert r.state() == 1
            r.wr(rm386.CS, r.slot, 32, 2)
            taken.append(r.contents())

        def between(r):
            assert r.attempts <= 2, what + ' retried after the gate refused'
            if r.attempts == 2:
                assert r.state() == 2
                closed(r)

        m.on_work = take
        m.before_tick = between
        assert m.int14(fn) & 0x8000, what + ' returned without AH bit 7'
        assert m.attempts == 2 and m.work == 1, what + ' missed the gate refusal'
        assert m.state() == 2 and [m.contents()] == taken, what + ' changed the taken request'

    def parked(m, fn, fossil=False, finish=23):
        port = h['ser_area'] + 16
        m.wr(rm386.CS, port + FE, 8, 3 if fossil else 1)
        if fn == 0x01:
            m.wr(rm386.CS, port + TXWR, 16, SER_TX)
            m.wr(rm386.CS, port + TXBUSY, 8, 1)
        old = []

        def worker(r):
            if r.work == 1:
                assert r.state() == 1
                r.wr(rm386.CS, r.slot, 32, 2)
                old.append(r.contents())
            if r.attempts < finish:
                return
            if r.attempts == finish:
                assert r.state() == 2 and r.contents() == old[0]
                if fn == 0x01:
                    r.wr(rm386.CS, port + TXRD, 16, 1)
                if fn == 0x02:
                    off = r.rd(rm386.CS, port + RXOFF, 16)
                    r.wr(rm386.CS, h['ser_area'] + off, 8, 0x6B)
                    r.wr(rm386.CS, port + RXWR, 16, 1)
            r.complete()

        m.on_work = worker
        ax = m.int14(fn)
        what = '%02Xh, %s, completion tick %d' % (fn, 'FOSSIL' if fossil else 'BIOS', finish)
        if not fossil and fn in (1, 2) and finish > 18:
            assert m.attempts == 18 and ax & 0x8000, what + ': missed the deadline'
            assert m.state() == 2 and m.contents() == old[0], what + ': lost the slot'
            m.int14(0x0C, 1)
            assert m.attempts == finish + 1 and m.state() == 0 and m.contents()[4] == 1
        else:
            assert m.attempts == finish and m.state() == 0 and not ax & 0x8000, what
            if fn == 1:
                assert m.rd(rm386.CS, port + TXWR, 16) == SER_TX + 1, what
            if fn == 2:
                assert ax & 0xFF == 0x6B, what

    def gone_while_parked(m, fn, fossil, replaced):
        port = h['ser_area'] + 16
        m.wr(rm386.CS, port + FE, 8, 3 if fossil else 1)
        m.wr(rm386.CS, port + TXWR, 16, SER_TX)
        old = []

        def worker(r):
            if r.work == 1:
                r.wr(rm386.CS, r.slot, 32, 2)
                old.append(r.contents())
            elif r.work == 2:
                field = GEN if replaced else PRESENT
                r.wr(rm386.CS, port + field, 8, 1 if replaced else 0)

        m.on_work = worker
        ax = m.int14(fn)
        what = '%02Xh, FOSSIL %d, replaced %d' % (fn, fossil, replaced)
        assert m.attempts == 2 and m.state() == 2, what + ': wait survived removal'
        assert [m.contents()] == old and m.published == [0], what
        assert fn == 8 or ax & 0x8000, what

    def numbered_attachment(m, fn, stop, full):
        port = h['ser_area'] + 16
        if full:
            m.wr(rm386.CS, port + TXWR, 16, SER_TX)
        m.wr(rm386.CS, port + FE, 8, 3 if fn == 1 and full else 1)

        def worker(r):
            if stop:
                r.wr(rm386.CS, h['stop_gen'], 16, 1)
            else:
                r.wr(rm386.CS, port + GEN, 8, 1)
            r.wr(rm386.CS, port + LSRCNT, 8, 1)
            r.wr(rm386.CS, port + MSRCNT, 8, 1)
            r.wr(rm386.CS, port + RXWR, 16, 1)
            r.complete()

        m.on_work = worker
        ax = m.int14(fn, al=0x53)
        label = 'numbered %02Xh post-pass %s' % (fn, 'stop' if stop else 'replacement')
        assert m.attempts == 1, label + ' did not run'
        assert not m.rd(rm386.CS, port + LSRACK, 8), label + ' acknowledged line events'
        assert not m.rd(rm386.CS, port + MSRACK, 8), label + ' acknowledged modem events'
        if fn == 0x0c:
            assert ax == 0xffff, label + ' peeked at a later byte'
        if fn == 1 and not full:
            assert ax == 0x0053 and m.rd(rm386.CS, port + TXWR, 16) == 1, (
                label + ' lost the already accepted byte')
        if fn == 2 or full:
            assert ax & 0x8000, label + ' lost the timeout'

    def stopped_tx(m, fn, fossil, when):
        port = h['ser_area'] + 16
        m.wr(rm386.CS, port + FE, 8, 3 if fossil else 1)
        m.wr(rm386.CS, port + TXWR, 16, SER_TX)
        stopped = when in ('before', 'already parked')
        m.wr(rm386.CS, port + TXBUSY, 8, 2 if stopped else 1)
        old = []
        if when == 'already parked':
            m.iflag = 0
            m.wr(rm386.CS, m.slot, 32, 2)
            old.append(m.contents())

        def worker(r):
            if r.work == 1:
                r.wr(rm386.CS, r.slot, 32, 2)
                old.append(r.contents())
            if r.work == 2:
                r.wr(rm386.CS, port + TXBUSY, 8, 2)
                if when == 'done':
                    # The halt wins the wait even if the pass also frees space.
                    r.wr(rm386.CS, port + TXRD, 16, 1)
                    r.complete()
            if r.work == 3:
                r.complete()
                assert False, 'stopped TX let another timer run'

        m.on_work = worker
        ax = m.int14(fn)
        assert m.attempts == (0 if stopped else 2), 'stopped TX did not end the wait'
        assert m.rd(rm386.CS, port + TXWR, 16) == SER_TX, 'full-ring send accepted after halt'
        assert fn == 8 or ax & 0x8000, 'stopped transmit missed AH bit 7'
        if when in ('parked', 'already parked'):
            assert m.state() == 2 and [m.contents()] == old, 'stopped TX changed the taken request'
        else:
            assert m.state() == 0

    def recv_with_stopped_tx(m, fossil, when):
        port = h['ser_area'] + 16
        m.wr(rm386.CS, port + FE, 8, 3 if fossil else 1)
        if when == 'before':
            m.wr(rm386.CS, port + TXBUSY, 8, 2)

        def worker(r):
            if r.work == 1:
                r.wr(rm386.CS, r.slot, 32, 2)
            if r.work == 2:
                r.wr(rm386.CS, port + TXBUSY, 8, 2)
            if r.work == 3:
                off = r.rd(rm386.CS, port + RXOFF, 16)
                r.wr(rm386.CS, h['ser_area'] + off, 8, 0x6B)
                r.wr(rm386.CS, port + RXWR, 16, 1)
                r.complete()

        m.on_work = worker
        assert m.int14(2) == 0x6B and m.attempts == 3, 'receive waited for its byte despite TX halt'

    def retired_at_deadline(m):
        # The old port's answer has no bearing on this BIOS receive.
        m.iflag = 0
        m.wr(rm386.CS, m.rq + 4, 8, 1)
        m.wr(rm386.CS, m.slot, 32, 2)
        m.on_work = lambda r: r.complete() if r.attempts == 18 else None
        assert m.int14(2) & 0x8000
        assert m.attempts == 18 and m.state() == 0 and not m.published, 'published after deadline'
        assert m.contents()[4] == 1

    def unclaimed_at_deadline(m):
        assert m.int14(2) & 0x8000
        assert m.attempts == 18 and m.state() == 0 and m.published == [0], 'unclaimed request left behind'

    def send_with_room(m, finish):
        port = h['ser_area'] + 16

        def worker(r):
            assert r.rd(rm386.CS, port + TXWR, 16) == 1, 'pass started before publishing the byte'
            off = r.rd(rm386.CS, port + TXOFF, 16)
            assert r.rd(rm386.CS, h['ser_area'] + off, 8) == 0x5A, 'wrong byte in the transmit ring'
            if r.work == 1:
                r.wr(rm386.CS, r.slot, 32, 2)
            if r.work == finish:
                r.wr(rm386.CS, port + TXRD, 16, 1)
                r.complete()

        m.on_work = worker
        assert m.int14(1, al=0x5A) & 0x80FF == 0x5A, 'wrong BIOS answer for the accepted byte'
        assert m.attempts == min(finish, 18) and m.published == [0], 'wrong send pass length'
        assert m.state() == (0 if finish < 18 else 2)

    def tx_status(m):
        port = h['ser_area'] + 16
        m.wr(rm386.CS, port + FE, 8, 3)
        m.wr(rm386.CS, port + TXWR, 16, SER_TX)
        m.wr(rm386.CS, port + TXBUSY, 8, 1)
        assert m.int14(3) & 0x6000 == 0, 'full in-flight payload reported room or all sent'
        assert m.int14(0x0B) == 0, 'nonblocking write reused an in-flight slot'
        m.wr(rm386.CS, port + TXRD, 16, SER_TX)
        assert m.int14(3) & 0x6000 == 0x2000, 'flow-only transfer reported all sent'
        m.wr(rm386.CS, port + TXBUSY, 8, 0)
        assert m.int14(3) & 0x6000 == 0x6000, 'completed transfer left transmitter busy'
        m.wr(rm386.CS, port + TXBUSY, 8, 2)
        assert m.int14(3) & 0x6000 == 0x2000, 'a stopped empty ring reported all sent'
        assert m.int14(8) == 0x0800 and m.attempts == 0, 'flush waited on a stopped empty ring'

    def legacy(m, kind):
        def worker(r):
            r.events.append(r.rd(rm386.CS, h['req_dos'], 32))
            r.wr(rm386.CS, h['req_dos'], 32, 2 if r.work == 1 else 3)

        m.on_work = worker

        def between(r):
            # A refusal after take remains in the legacy loop.
            r.closed = r.attempts == 2

        m.before_tick = between
        m.r = [0x12345678, kind, 0x1234ABCD, 0x23456789,
               0xFFF0, 0x3456789A, 0x56780000 | h['req_dos'], 0x6789ABCD]
        regs = list(m.r)
        m.run_near('rdcu_req_run', 0xE83)
        assert m.attempts == 3 and m.events == [1, 2] and m.asides == 0
        assert m.rd(rm386.CS, h['req_dos'], 32) == 0
        assert m.r == regs and m.flags_word() & 0xEC3 == 0x642
        m.closed = True
        m.run_near('rdcu_req_run', 0xE43)
        assert m.attempts == 3 and m.asides == 1
        assert m.r == regs and m.flags_word() & 0xEC3 == 0xE03

    def retired_on_resume(m):
        taken_then_resumed(m, old_status=0xFFFF)

    def request_flags(m):
        m.iflag = 0
        m.wr(rm386.CS, m.slot, 32, 1)
        m.put(rm386.SI, 16, m.slot)
        m.r[rm386.CX] = TA_SER
        m.before_tick = closed
        m.run_near('rdcu_req_run.serial', 0xEC3)
        assert m.flags_word() & 0xEC3 == 0xEC3, 'the serial loop changed the caller flags'

    cases = [before_first_timer, taken_then_resumed, retired_on_resume, done_as_gate_closes,
             request_flags]
    cases += [lambda m, fn=fn, fossil=fossil: wait_refused(m, fn, fossil)
              for fn in (0x01, 0x02) for fossil in (False, True)]
    cases += [lambda m, fn=fn, fossil=fossil, finish=finish: parked(m, fn, fossil, finish)
              for fn in (1, 2) for fossil, finish in ((False, 23), (True, 23), (False, 18))]
    cases += [lambda m, fn=fn, fossil=fossil, replaced=replaced: gone_while_parked(m, fn, fossil, replaced)
              for fn in (1, 2, 8) for fossil in (False, True) for replaced in (False, True)]
    cases += [lambda m, fn=fn, fossil=fossil, when=when: stopped_tx(m, fn, fossil, when)
              for fn in (1, 8) for fossil in (False, True) for when in ('before', 'already parked', 'parked', 'done')]
    cases += [lambda m, fossil=fossil, when=when: recv_with_stopped_tx(m, fossil, when)
              for fossil in (False, True) for when in ('before', 'parked')]
    cases += [lambda m, fn=fn, stop=stop, full=full: numbered_attachment(m, fn, stop, full)
              for fn, full in ((1, False), (1, True), (2, False), (0x0c, False))
              for stop in (False, True)]
    cases += [retired_at_deadline, unclaimed_at_deadline, tx_status,
              lambda m: send_with_room(m, 5), lambda m: send_with_room(m, 23)]
    cases.append(lambda m: parked(m, 0x00))
    cases += [lambda m, kind=kind: legacy(m, kind) for kind in (2, 3, 7)]
    if api:
        cases.append(lambda m: legacy(m, 19))
    errors = []
    for case in cases:
        m = RequestMachine(code, h)
        try:
            case(m)
            assert all(m.timer_if), 'timer called with interrupts already off'
        except (AssertionError, rm386.Unsupported) as e:
            errors.append('%s: %s' % (case.__name__, e or 'unexpected result'))
    return len(cases), errors


REQUEST_ALTERATIONS = (
    ('the request loop ignores -1', 'resident', '        je .ser_stop\n', ''),
    ('the request loop frees a taken slot', 'resident',
     '        jne .ser_end                    ; the image still owns a taken request\n', ''),
    ('the next call rewrites a taken request', 'source',
     '        jne .held\n.new:', '.new:'),
    ('a wait ignores a refused pass', 'source',
     's14_wait:\n        call s14_pass\n        jc .r\n',
     's14_wait:\n        call s14_pass\n'),
    ('a parked BIOS wait ignores the deadline', 'source',
     '        je s14_toover\n', ''),
    ('a parked BIOS wait checks the deadline before completion', 'resident',
     '        cmp dword [cs:si], 3\n        je .ser_free\n',
     '        test di, di\n        jz .state\n'
     '        call di\n        jc .ser_end\n'
     '.state: cmp dword [cs:si], 3\n        je .ser_free\n'),
    ('FOSSIL mode uses a BIOS deadline', 'source',
     '        jnz .out\n        dec byte [bp+L_TIMED]\n',
     '        dec byte [bp+L_TIMED]\n'),
    ('a parked wait ignores absence', 'source',
     '        cmp ax, [bp+L_PRESENT]\n',
     '        cmp ah, [bp+L_GEN]\n'),
    ('a parked wait ignores replacement', 'source',
     '        cmp ax, [bp+L_PRESENT]\n',
     '        cmp al, [bp+L_PRESENT]\n'),
    ('an old pass retires at the deadline and a new request is published', 'source',
     '.new:   call s14_wait_check\n        jc .out\n',
     '.new:\n'),
    ('a timed out unclaimed request stays published', 'resident',
     '        jnc .ser_next\n.ser_stop:', '        jnc .ser_next\n        jmp .ser_end\n.ser_stop:'),
    ('BIOS send drops the deadline once the byte is accepted', 'source',
     '.ok:    mov byte [bp+L_TXWAIT], 0\n        call s14_kick\n',
     '.ok:    mov byte [bp+L_TIMED], 0\n        call s14_kick\n'),
    ('BIOS send skips the pass when it has room', 'source',
     '.ok:    mov byte [bp+L_TXWAIT], 0\n        call s14_kick\n',
     '.ok:    mov byte [bp+L_TXWAIT], 0\n'),
    ('the transmit wait ignores the stopped bit', 'source',
     '        test byte [si+SP_TXBUSY], SPT_HALTED\n        jz .ok\n', '        jmp .ok\n'),
)


def absent_empty_flush(code, header):
    for fossil in (False, True):
        m = RequestMachine(code, header)
        port = header['ser_area'] + 16
        m.wr(rm386.CS, port + FE, 8, 3 if fossil else 1)
        m.wr(rm386.CS, port + PRESENT, 8, 0)
        ax = m.int14(8, al=0x5A)
        assert m.attempts == 0, 'absent empty flush entered the timer'
        expected = 0x085A if fossil else 0x885A
        assert ax == expected, '%s absent empty flush returned AX=%04X' % (
            'FOSSIL' if fossil else 'BIOS', ax)


def check_requests(nasm, work, source):
    resident = open(os.path.join(os.path.dirname(SRC), 'rdcures.inc'), encoding='ascii').read()
    n = fails = 0
    presence = '        call s14_gone\n        jc .fail\n'
    assert source.count(presence) == 1
    for api in (0, 1):
        binary, header = assemble_real(nasm, work, source, resident, 'real%d' % api, api)
        absent_empty_flush(binary, header)
        binary_copy, header_copy = assemble_real(nasm, work, source.replace(presence, ''), resident,
                                                 'absent-empty-copy%d' % api, api)
        try:
            absent_empty_flush(binary_copy, header_copy)
        except AssertionError as exc:
            assert str(exc) == 'BIOS absent empty flush returned AX=085A', str(exc)
            print('ser14 API 0.%d: absent empty flush altered copy refused (%s)' % (8 + api, exc))
        else:
            print('FAIL absent empty flush altered copy passed')
            fails += 1
        count, errors = request_cases(binary, header, api)
        n += count + 2
        fails += len(errors)
        for error in errors:
            print('FAIL request loop API %d: %s' % (api, error))
    print('ser14: %d request loop scenarios on the 386, %d failures' % (n, fails))
    rejected = 0
    for i, (what, target, old, new) in enumerate(REQUEST_ALTERATIONS):
        text = source if target == 'source' else resident
        assert text.count(old) == 1, what
        altered = text.replace(old, new)
        binary, header = assemble_real(nasm, work, altered if target == 'source' else source,
                                       altered if target == 'resident' else resident, 'request%d' % i, 0)
        _, errors = request_cases(binary, header, 0)
        if errors:
            rejected += 1
            print('request loop altered copy refused: %s (%s)' % (what, errors[0]))
        else:
            print('FAIL request loop altered copy passed: %s' % what)
    print('ser14: %d request loop altered copies, %d refused' % (len(REQUEST_ALTERATIONS), rejected))
    return fails + len(REQUEST_ALTERATIONS) - rejected


def line_generation(nasm, work, src):
    def run(code, flag, name):
        binary, header = assemble(nasm, work, code, name,
                                  stub="%%define RDCU_API_V09 %d\n" % flag + STUB)
        rig = Rig(binary, header)
        assert rig.setup((0, 0, 0, 0), 8) == [8, 9], "COM8 and COM9 assigned"
        assert rig.setup((0x3F8, 0x2F8, 0x3E8, 0x2E8), 0) == [5, 6], "BIOS claims COM1 through COM4"
        assert not rig.errs, "COM assignment leaves BIOS data intact"
        rig.setup((0, 0, 0, 0), 8)
        rig.attach(0)
        generation, ack = 30, 46
        rig.setw(0, generation, 0xFFFF)
        rig.setw(0, ack, 0xFFFF)
        rig.call(0, dx=7, al=0xE3)
        assert rig.w(0, generation) == (0 if flag else 0xFFFF), "00h publishes across wrap"
        rig.call(0, dx=7, al=0xE3)
        assert rig.w(0, generation) == (0 if flag else 0xFFFF), "00h coalesces before acknowledgement"
        assert rig.w(0, ack) == 0xFFFF, "00h leaves acknowledgement to the image"
        rig.setw(0, ack, rig.w(0, generation))
        rig.call(0, dx=7, al=0xE3)
        assert rig.w(0, generation) == (1 if flag else 0xFFFF), "same-line 00h publishes after acknowledgement"
        rig.call(0, dx=0, al=0xE3)
        assert rig.chained and rig.w(0, generation) == (1 if flag else 0xFFFF), "BIOS chain leaves generation alone"
        rig.call(4, dx=7)
        rig.call(3, dx=7)
        rig.call(0x1B, dx=7, cx=19, di=0x40)
        assert rig.m.mem[lin(BSEG, 0x40) + 18] == 0xE3, "FOSSIL info reports the handler line"
        assert rig.w(0, generation) == (1 if flag else 0xFFFF), "non-line functions preserve generation"

    run(src, 0, 'line-08')
    run(src, 1, 'line-10')
    altered = src.replace('        jne .pending\n        inc word [si+SP_LINEGEN]',
                          '        inc word [si+SP_LINEGEN]')
    try:
        run(altered, 1, 'line-uncoalesced')
    except AssertionError as exc:
        if str(exc) != "00h coalesces before acknowledgement":
            raise
        print("ser14: uncoalesced generation rejected (%s)" % exc)
        return 0
    print("FAIL uncoalesced generation passed")
    return 1


def ownership_cases(nasm, work, source, name='owner', stop_on=None, broadcast_edit=None,
                    walk_edit=None, four_ports=False):
    port_index = 3 if four_ports else 0
    if four_ports:
        source = source.replace('SER_N           equ 2', 'SER_N           equ 4')
    with open(os.path.join(os.path.dirname(SRC), 'rdcucall.inc')) as f:
        call = f.read()
    front = call[call.index('xfer_front:'):call.index('%endif', call.index('xfer_front:'))]
    extra = ('xfer_front', 'stage_seg', 's14_owners', 's14_serial', 's14_stops', 'SO_BYTES', 'SO_CONTROL',
             'rdcu_timed', 'dos_safe', 's14_pending', 'ho_owed', 'callcore',
             'int08', 'rdcu_int2f', 'st_irq0', 'win_on', 'old2f', 'arena_unsafe', 's14_ceiling', 's14_walk_ptr', 'lol_ptr', 's14_template', 'arena_end', 's14_psp', 'apm_stop_body', 'v86_owed', 'v86_st', 'rdcu_tick_past', 's14_code_template', 's14_code_end', 's14_code_ptr', 's14_code_ready')
    stub = STUB.replace('old14:  dd', 'dw ' + ', '.join(extra) + '\nold14:  dd')
    stub = stub.replace('dos_safe: clc', 'dos_safe: cmp byte [cs:arena_unsafe], 1\n          cmc')
    stub += """
stage_seg dw 3200h
res_end dw ser_area_end
api_ptr dw 0, 3200h
irq_onstk db 0
core_ok db 1
arena_unsafe db 0
win_on db 0
wcb_win db 0
old2f dw 0200h, 0f000h
old08 dw 0200h, 0f000h
mx_id db 0
polls_on db 0
usb_rtcon db 0
rtc_let db 0
rtc_left db 0
fp_mine db 0
st_fp_on dd 0
ho_switches db 0
RDHO_SW_WIN equ 8
e9_rtc3 equ 0
rdcu_mx:
    iret
rdcu_ho_refuse:
    stc
rdcu_ho_give:
rdcu_ho_publish:
rdcu_ho_revoke:
rdcu_ho_take:
rdcu_in13_reset:
rdcu_rtc_stop:
rtc_snap:
rtc_settle:
rtc_yield:
usb_rtc_on:
rtc_took:
rtc_log:
ptr_check_reader:
ptr_expire:
ptr_stop:
rdcu_ho_letters:
chk2f:
sd_service:
do_poll:
    ret
st_unsafe dd 0
st_poll_from db 0
apm_stoparg db 3
apm_newstop db 0
apm_late db 0
apm_calls dd 0
apm_tk dd 0
RDCU_TA_NEWSTOP equ 100h
RDCU_TA_SLOWOK equ 200h
RDCU_TR_FLUSHING equ 200h
APM_TICKS equ 92
e9_apm7 equ 0
e9_apm8 equ 0
e9_apm9 equ 0
e9_apm10 equ 0
rdcu_tick_past:
    mov eax, APM_TICKS
rdcu_tick_start:
e9_str:
e9_dec:
    ret
"""
    with open(os.path.join(os.path.dirname(SRC), 'rdcures.inc')) as f:
        resident = f.read()
    timed = resident[resident.index('%ifndef RDCU_API_V09'):resident.index('; The faster poll')]
    broadcasts = resident[resident.index('rdcu_int2f:'):resident.index('; INT 2Fh 1606h in 386')]
    if broadcast_edit:
        broadcasts = broadcast_edit(broadcasts)
    with open(os.path.join(os.path.dirname(SRC), 'rdcudos.asm')) as f:
        shell = f.read()
    irq0 = shell[shell.index('int08:'):shell.index('; DOS idle:')]
    irq0 += 'a20_tick: clc\na20_shut: ret\n'     # shellvec.py has them
    stop_body = resident[resident.index('apm_stop_body:'):resident.index('; Only the suspend/standby')]
    with open(os.path.join(os.path.dirname(SRC), 'rdcuarwa.inc')) as f:
        walk = f.read()
    if walk_edit:
        walk = walk_edit(walk)
    with open(os.path.join(os.path.dirname(SRC), 'rdcuscod.inc')) as f:
        resident_code = f.read()
    code, h = assemble(nasm, work, source, name, '%define RDCU_API_V09 1\n' +
                       stub + REAL_DEFS + timed + front + broadcasts + irq0 + stop_body +
                       walk + '\narena_end:\n' + resident_code, HDR + extra, real_timer=True)
    m = rm386.CPU()
    m.s[rm386.CS] = m.s[rm386.DS] = CSEG
    m.s[rm386.SS] = SSEG
    m.mem[lin(CSEG, 0):lin(CSEG, len(code))] = code
    m.stops[CSEG, 0xffff] = 'returned'
    port = lin(CSEG, h['ser_area'] + 16 + 64 * port_index)
    m.mem[port + COM] = port_index + 1
    m.mem[port + PRESENT] = 1
    m.mem[port + GEN] = 7
    m.mem[port + FE] = 3
    m.mem[port + MCR] = 1
    m.mem[port + BRK:port + FLOW + 1] = bytes((1, 9))
    arena = 0x600e
    import struct
    struct.pack_into('<HH', m.mem, lin(CSEG, h['lol_ptr']), 0x10, 0x600)
    struct.pack_into('<H', m.mem, arena, 0x610)
    struct.pack_into('<H', m.mem, lin(CSEG, h['s14_ceiling']), 0xa000)
    struct.pack_into('<H', m.mem, lin(CSEG, h['s14_walk_ptr']) + 2, 0x3200)
    struct.pack_into('<HH', m.mem, lin(CSEG, h['s14_psp']), 0, 0x650)
    struct.pack_into('<H', m.mem, 0x6500, 0x611)
    code_segment = 0x3400
    template = code[h['s14_code_template']:h['s14_code_end']]
    m.mem[lin(code_segment, 0):lin(code_segment, len(template))] = template
    m.mem[lin(CSEG, h['s14_code_template']):lin(CSEG, h['s14_code_end'])] = bytes([0xCC]) * len(template)
    struct.pack_into('<H', m.mem, lin(CSEG, h['s14_code_ptr']) + 2, code_segment)
    m.mem[lin(CSEG, h['s14_code_ready'])] = 1
    template = code[h['s14_template']:h['arena_end']]
    m.mem[0x32ca0:0x32ca0 + len(template)] = template
    m.mem[0x6100:0x6105] = bytes((ord('Z'), 0x11, 6, 0x20, 0))
    stage = 0x32000

    watch_write = None
    publications_seen = set()
    reply_writes = []

    def request(op, token=0, arg=0, flags=0, fields=(), worker=None, port_index=port_index):
        import struct
        struct.pack_into('<HH7I', m.mem, stage, 0x83, 0, port_index, op, arg, 96, 0, 0x32000020, 0)
        m.mem[stage + 32:stage + 128] = bytes(96)
        struct.pack_into('<I', m.mem, stage + 32, token)
        struct.pack_into('<H', m.mem, stage + 54, 0x611 if op == 1 else 0)
        struct.pack_into('<H', m.mem, stage + 72, flags)
        for offset, data in fields:
            m.mem[stage + 32 + offset:stage + 32 + offset + len(data)] = data
        m.s[rm386.DS] = CSEG
        m.put(rm386.BX, 16, 0)
        m.put(rm386.SP, 16, 0x1000)
        m.push(0xffff, 16)
        m.iflag = False
        m.ip = h['xfer_front']
        if worker is not None:
            m.calls[CSEG, h['rdcu_timed']] = worker
        saved_write = m.wr

        def probe(seg, offset, bits, value):
            address = m.lin(seg, offset)
            boundary = {
                port + SEQ: 'settings', port + PTX: 'TX purge', port + PRX: 'RX purge',
                port + TXWR: 'TX count', port + RXRD: 'RX count', stage + 2: 'request status',
                stage + 20: 'result length', stage + 84: 'result payload',
            }.get(address)
            if boundary is not None:
                publications_seen.add(boundary)
                if boundary.startswith(("request", "result")):
                    reply_writes.append(boundary)
                need("masked " + boundary + " publication", not m.iflag)
            writer = watch_write if watch_write is not None else saved_write
            writer(seg, offset, bits, value)

        m.wr = probe
        try:
            m.run()
        except rm386.Stop as stop:
            assert stop.why == 'returned', stop
        finally:
            m.calls.pop((CSEG, h['rdcu_timed']), None)
            del m.wr
        status = m.get(rm386.AX, 16)
        size = struct.unpack_from('<I', m.mem, stage + 20)[0]
        return status, size, bytes(m.mem[stage + 84:stage + 128])

    owner = lin(CSEG, h['s14_owners'] + h['SO_BYTES'] * port_index)
    m.mem[owner + 32:owner + 40] = bytes(range(1, 9))
    m.mem[owner + 40:owner + 47] = bytes((1, 0, 2, 0, 3, 0, 7))
    errors = []
    def need(label, condition):
        if not condition:
            if stop_on is not None and label.startswith(stop_on):
                raise AssertionError(label)
            errors.append(label)

    m.mem[owner + 47] = 8  # SETTINGS_FAILED from the old owner
    result = request(1, flags=1)
    if result[:2] != (0, 96):
        return ['fresh take returned AX=%d, retlen=%d' % result[:2]]
    cookie = int.from_bytes(result[2][:4], 'little')
    need('TRANSFER publishes payload before length and status',
         reply_writes == ['result payload', 'result length', 'request status'])
    need('first cookie', cookie == 0x107)
    if four_ports:
        struct.pack_into('<H', m.mem, lin(CSEG, h['ser_area'] + 14), 0x3300)
        m.mem[port + 58:port + 60] = m.mem[port + 56:port + 58]
        m.mem[port + DONESEQ:port + DONESEQ + 2] = m.mem[port + SEQ:port + SEQ + 2]
        m.mem[port + 62:port + 64] = m.mem[port + PTX:port + PRX + 1]
        m.mem[owner + 47] = 4
        m.mem[owner + h['SO_CONTROL']] = 1  # initial DCB staged
        rx, = struct.unpack_from('<H', m.mem, port + RXOFF)
        m.mem[lin(CSEG, h['ser_area'] + rx)] = ord('Q')
        m.mem[0x33000] = 0x89
        m.mem[0x33000 + 3 * SER_RX] = 0x86
        struct.pack_into('<H', m.mem, port + RXWR, 1)
        received = request(0, cookie, flags=1, fields=((30, struct.pack('<HHH', 0x4a0, 0x3200, 1)),))
        need('TRANSFER last of four ports uses its sideband',
             received[:2] == (0, 96) and received[2][20:22] == b'\1\0' and
             m.mem[stage + 0x4a0:stage + 0x4a2] == b'Q\x86')
        return errors
    need('open DOS baseline', bytes(m.mem[port + FE:port + FE + 1]) == b'\x05' and
         bytes(m.mem[port + MCR:port + PRX + 1]) == bytes((1, 0, 0, 1, 1)))
    need('accepted purge counts', result[2][30] == 3 and result[2][36:40] == bytes((1, 1, 0, 0)))
    need('TAKE returns the channel baseline', result[2][10:18] == bytes(m.mem[owner + 32:owner + 40]))
    first = request(0, cookie, flags=3,
                    fields=((4, bytes.fromhex('80250000080000000100')),))
    need('first settings reply after TAKE hides the old failure',
         first[:2] == (0, 96) and not first[2][30] & 8)
    m.mem[owner + 47] = 0
    serial = lin(CSEG, h['s14_serial'])
    need('COMM acknowledgement baseline', m.mem[owner + 16:owner + 32] ==
         m.mem[owner + 32:owner + 40] * 2)
    need('lease hold', request(4, cookie)[:2] == (0, 96) and m.mem[owner + 14] == 1)
    state = bytes(m.mem[owner:owner + 32])
    need('status is read-only', request(3, cookie)[:2] == (0, 96) and
         m.mem[owner:owner + 32] == state)

    m.mem[owner + 32:owner + 40] = bytes((9, 2, 9, 4, 5, 9, 7, 9))
    m.mem[owner + 40:owner + 48] = bytes((1, 0, 2, 0, 0, 0, 11, 4))
    m.mem[port + TXWR:port + TXWR + 2] = b'\x03\0'
    status = request(3, cookie)[2]
    need('status after take hides stale TX counts and flow',
         status[22:28] == bytes(6) and status[29] == 0)
    need('status gates the pending reset', status[30] == 0)
    m.mem[port + 58:port + 60] = m.mem[port + 56:port + 58]
    status = request(3, cookie)[2]
    need('status reads aggregate events, queue counts and flow',
         status[8:10] == bytes((5, 10)) and status[22:28] == bytes((1, 0, 2, 0, 3, 0)) and
         status[29:31] == bytes((11, 4)))
    m.mem[owner + 47] = 8
    need('status distinguishes failure from an applied reset', request(3, cookie)[2][30] == 8)
    m.mem[owner + 47] = 4
    need('status reads explicit gate release', request(3, cookie)[2][30] == 4)
    m.mem[owner + 47] = 0

    def word(value):
        return value.to_bytes(2, 'little')

    def set_word(offset, value):
        m.mem[port + offset:port + offset + 2] = word(value)

    def span(offset, count):
        return word(offset) + word(0x3200) + word(count)

    tx = lin(CSEG, int.from_bytes(m.mem[port + TXOFF:port + TXOFF + 2], 'little')
             + h['ser_area'])
    m.mem[stage + 160:stage + 164] = b'abcd'
    set_word(TXWR, 0xffff)
    set_word(TXRD, 0xff01)
    fields = ((24, span(160, 4)),)
    blocked = request(0, cookie, flags=1, fields=fields)
    need('TRANSFER pending initial DCB', blocked[:2] == (0, 96) and
         blocked[2][18:22] == bytes(4) and m.mem[port + TXWR:port + TXWR + 2] == word(0xffff))
    set_word(DONESEQ, int.from_bytes(m.mem[port + SEQ:port + SEQ + 2], 'little'))
    m.mem[port + 62:port + 64] = m.mem[port + PTX:port + PRX + 1]
    m.mem[owner + 47] = 4
    set_word(SEQ, 0xffff)
    set_word(DONESEQ, 0xffff)
    dcb = ((4, bytes.fromhex('8025000008000000ffff')),)
    staged = request(0, cookie, flags=3, fields=dcb)
    need('TRANSFER settings publication wraps', staged[:2] == (0, 96) and
         staged[2][28] & 4 and staged[2][32:36] == word(0) + word(0xffff))
    latest = ((4, bytes.fromhex('004b0000080000000000')),)
    waiting = request(0, cookie, flags=3, fields=latest)
    need('TRANSFER keeps one settings publication outstanding',
         not waiting[2][28] & 4 and waiting[2][32:36] == staged[2][32:36])
    set_word(DONESEQ, 0)
    staged = request(0, cookie, flags=3, fields=latest)
    need('TRANSFER stages the latest caller count after wrap',
         staged[2][28] & 4 and staged[2][32:36] == word(1) + word(0) and
         m.mem[port + 4:port + 8] == latest[0][1][:4])
    set_word(DONESEQ, 1)
    again = request(0, cookie, flags=3, fields=latest + ((12, word(1)),))
    need('TRANSFER stages an identical DCB with a new count',
         again[2][28] & 4 and again[2][32:36] == word(2) + word(1))
    set_word(DONESEQ, 2)
    line = m.mem[port + 30:port + 32]
    manual = request(0, cookie, flags=3, fields=((12, word(0xffff)), (50, b'\x01')))
    need('TRANSFER manual operation stages separately and keeps line generation',
         manual[2][28] & 4 and manual[2][32:36] == word(3) + word(2) and
         m.mem[owner + 51] == 1 and m.mem[port + 30:port + 32] == line)
    set_word(DONESEQ, 3)
    publications = []
    write = m.wr

    def check_tx_write(seg, offset, bits, value):
        address = m.lin(seg, offset)
        if address == port + TXWR:
            publications.append((bits, m.iflag, m.mem[tx + 255], m.mem[tx]))
        write(seg, offset, bits, value)

    watch_write = check_tx_write
    sent = request(0, cookie, flags=1, fields=fields)
    watch_write = None
    need('TRANSFER count publishes once with IF clear after TX bytes',
         publications == [(16, False, ord('a'), ord('b'))])
    need('TRANSFER accepts a prefix once across TXWR wrap', sent[:2] == (0, 96) and
         sent[2][18:22] == word(2) + word(0) and
         m.mem[tx + 255] == ord('a') and m.mem[tx] == ord('b') and
         m.mem[port + TXWR:port + TXWR + 2] == word(1))
    set_word(TXRD, 0xff03)

    def change_caller_frame(machine):
        machine.mem[stage + 4:stage + 8] = bytes((1, 0, 0, 0))
        machine.mem[stage + 56:stage + 62] = span(160, 2)

    sent = request(0, cookie, fields=((24, span(162, 2)),), worker=change_caller_frame)
    need('TRANSFER resumes at the unaccepted suffix', sent[:2] == (0, 96) and
         sent[2][18:20] == word(2) and m.mem[tx:tx + 3] == b'bcd')
    stale_entries = []
    stale = request(0, cookie ^ 0x100, fields=fields,
                    worker=lambda machine: stale_entries.append(machine.ip))
    need('TRANSFER rejects stale token before movement', stale[:2] == (5, 96) and
         stale[2][18:22] == bytes(4) and not stale_entries)

    rx = lin(CSEG, h['ser_area'] +
             int.from_bytes(m.mem[port + RXOFF:port + RXOFF + 2], 'little'))
    set_word(RXRD, 0xffff)
    set_word(RXWR, 1)
    m.mem[rx + SER_RX - 1] = ord('x')
    m.mem[rx] = ord('y')
    rx_fields = ((30, span(0x4a0, 1024)),)
    received = request(0, cookie, flags=1, fields=rx_fields)
    need('TRANSFER RX wraps and writes unknown attribution as zero',
         received[2][20:22] == word(2) and
         m.mem[stage + 0x4a0:stage + 0x4a4] == b'x\0y\0')

    set_word(RXWR, 2)
    m.mem[rx + 1] = ord('z')
    received = request(0, cookie, flags=1, fields=((30, span(0xc9e, 1)),))
    need('TRANSFER RX at the top of its span',
         received[2][20:22] == word(1) and m.mem[stage + 0xc9e:stage + 0xca0] == b'z\0')

    before_associated = bytes(m.mem)
    sideband = 0x33000
    sideband_segment = lin(CSEG, h['ser_area'] + 14)
    m.mem[sideband_segment:sideband_segment + 2] = word(sideband >> 4)
    set_word(RXRD, 0xffff)
    set_word(RXWR, 1)
    m.mem[sideband + SER_RX - 1] = 0x82
    m.mem[sideband] = 0x89
    received = request(0, cookie, flags=1, fields=rx_fields)
    need('TRANSFER RX wraps with each associated status intact',
         received[2][20:22] == word(2) and
         m.mem[stage + 0x4a0:stage + 0x4a4] == b'x\x82y\x89')

    m.mem[:] = before_associated
    m.mem[owner + 32:owner + 40] = bytes((10, 2, 10, 4, 6, 10, 7, 10))
    ack = request(0, cookie, flags=1, fields=((36, bytes((10, 2, 9, 4))),
                                              (46, bytes((5, 9, 7, 9)))))
    need('TRANSFER acknowledges only the last returned channel',
         ack[2][8:10] == bytes((5, 11)) and
         m.mem[owner + 16:owner + 24] == bytes((1, 2, 9, 4, 5, 9, 7, 9)))
    saved = bytes(m.mem)
    snapshot = bytes(m.mem[owner:owner + 64])
    status = request(3, cookie)
    need('STATUS leaves the accepted mirror unchanged',
         m.mem[owner + 16:owner + 24] == snapshot[16:24])
    m.mem[owner + 32] += 1
    request(0, cookie, flags=1, fields=((36, status[2][10:11]),))
    need('TRANSFER accepts the last channel returned by STATUS',
         m.mem[owner + 16] == status[2][10])
    m.mem[:] = saved

    saved = bytes(m.mem)
    before = bytes(m.mem[port:port + 64]), bytes(m.mem[owner:owner + 64])
    unsolicited = []
    bad = request(0, cookie, flags=0x10e, fields=dcb + fields,
                  worker=lambda machine: unsolicited.append(machine.ip))
    need('fresh-token replay is refused before worker and controls',
         bad[:2] == (9, 0) and not unsolicited and
         before == (bytes(m.mem[port:port + 64]), bytes(m.mem[owner:owner + 64])))

    m.mem[:] = saved
    ptx = m.mem[port + PTX]
    prx = m.mem[port + PRX]
    purge = request(0, cookie, flags=5)
    need('TRANSFER TX purge accepts its own channel',
         purge[2][30] & 3 == 1 and m.mem[port + PTX] == (ptx + 1) & 255 and
         m.mem[port + PRX] == prx)
    purge = request(0, cookie, flags=13)
    need('TRANSFER RX purge can proceed with TX still outstanding',
         purge[2][30] & 3 == 2 and m.mem[port + PTX] == (ptx + 1) & 255 and
         m.mem[port + PRX] == (prx + 1) & 255)

    saved = bytes(m.mem)
    set_word(RXWR, 4)
    set_word(TXRD, int.from_bytes(m.mem[port + TXWR:port + TXWR + 2], 'little'))
    m.mem[port + 62] = m.mem[port + PTX]
    held = request(0, cookie, flags=1, fields=rx_fields + fields)
    need('TRANSFER does not read ahead of an outstanding RX purge',
         held[2][18:22] == word(4) + word(0) and
         m.mem[port + RXRD:port + RXRD + 2] == word(2))
    m.mem[port + 63] = m.mem[port + PRX]
    received = request(0, cookie, flags=1, fields=rx_fields + ((42, word(8) + word(3)),))
    free = int.from_bytes(m.mem[owner + 62:owner + 64], 'little')
    used = 4 - int.from_bytes(m.mem[port + RXRD:port + RXRD + 2], 'little')
    need('TRANSFER debits returned pairs against USER free space',
         received[2][20:22] == word(2) and free - used == 1)

    m.mem[:] = saved
    request_state = lin(CSEG, h['req_ser'])
    pending = lin(CSEG, h['s14_pending'])
    calls = []

    def leave_taken(machine):
        calls.append(machine.mem[request_state])
        machine.mem[request_state] = 2

    m.mem[pending] = 2
    idle = request(0, cookie, flags=1)
    need('TRANSFER idle ring-only call preserves the other wake',
         m.mem[pending] == 2 and not idle[2][28] & 2)
    parked = request(0, cookie, worker=leave_taken)
    need('TRANSFER leaves TAKEN and preserves other wakes',
         calls == [1] and m.mem[request_state] == 2 and m.mem[pending] == 3 and
         parked[2][28] & 3 == 2)
    request(0, cookie, worker=leave_taken)
    need('TRANSFER does not overwrite TAKEN', calls == [1])
    m.mem[request_state] = 3
    request(0, cookie, worker=lambda machine: calls.append(machine.mem[request_state]))
    need('TRANSFER reclaims DONE and withdraws an untaken NEW',
         calls == [1, 1] and m.mem[request_state] == 0)

    def unsafe(machine):
        machine.cf = True

    m.calls[CSEG, h['dos_safe']] = unsafe
    request(0, cookie, worker=leave_taken)
    m.calls.pop((CSEG, h['dos_safe']))
    need('TRANSFER unsafe DOS leaves the request slot free', calls == [1, 1])

    refused_entries = []
    m.calls[CSEG, h['rdcu_gate']] = unsafe
    m.calls[CSEG, h['callcore']] = lambda machine: refused_entries.append(machine.ip)
    refused = request(0, cookie)
    need('TRANSFER refused worker gate withdraws NEW and leaves work due',
         not refused_entries and m.mem[request_state] == 0 and refused[2][28] & 3 == 2)
    m.calls.pop((CSEG, h['rdcu_gate']))
    m.calls.pop((CSEG, h['callcore']))

    m.mem[lin(CSEG, h['ho_owed'])] = 1
    entries = []

    def admit(machine):
        machine.cf = False

    def enter(machine):
        entries.append(machine.get(rm386.BX, 32))
        machine.put(rm386.AX, 32, 0)

    m.calls[CSEG, h['rdcu_gate']] = admit
    m.calls[CSEG, h['callcore']] = enter
    request(0, cookie)
    need('TRANSFER spends the worker entry on the owed start',
         entries == [6] and m.mem[request_state] == 0 and m.mem[pending] == 3)
    m.calls.pop((CSEG, h['rdcu_gate']))
    m.calls.pop((CSEG, h['callcore']))

    def nested_int14(machine, dx, label, contest=None):
        nested = rm386.CPU()
        nested.mem = machine.mem
        nested.s[rm386.CS], nested.s[rm386.SS] = 0x5000, 0x2100
        nested.ip = 0xfe
        nested.ivt = True
        nested.put(rm386.SP, 16, 0x1000)
        nested.put(rm386.AX, 16, 0x163)
        nested.put(rm386.DX, 16, dx)
        nested.mem[0x50:0x54] = word(h['int14']) + word(CSEG)
        nested.mem[0x500fe:0x50100] = b'\xcd\x14'
        nested.stops[0x5000, 0x100] = 'returned'
        prior = bytes(machine.mem[owner:owner + 144]), bytes(machine.mem[port:port + 128])
        if contest is not None:
            row = contest * 72
            expected = bytearray(prior[0])
            expected[row + 14] |= 2
            addr = lin(CSEG, h['st_irq0'])
            expected[row + 64:row + 68] = machine.mem[addr:addr + 4]
            prior = bytes(expected), prior[1]
        try:
            nested.run()
        except rm386.Stop as stop:
            assert stop.why == 'returned', stop
        need(label, nested.get(rm386.AX, 16) == 0x8008 and
             prior == (bytes(machine.mem[owner:owner + 144]), bytes(machine.mem[port:port + 128])))

    def nested_during_transfer(machine):
        nested_int14(machine, 0, 'TRANSFER nested owned port answers unavailable', contest=0)
        nested_int14(machine, 4, 'TRANSFER nested unowned port answers unavailable')
        block = port + 64 + FE
        m.mem[block] |= 4
        m.mem[owner + 72:owner + 76] = word(0x207) + word(0)
        nested_int14(machine, 4, 'TRANSFER contests second owned port', contest=1)
        m.mem[owner + 72:owner + 144] = bytes(72)
        m.mem[block] &= ~4
        guard = lin(CSEG, h['s14_in'])
        m.mem[guard] = 1
        saved_owner = bytes(m.mem[owner:owner + 72])
        saved_port = bytes(m.mem[port:port + 64])
        m.mem[owner + 68] = 1
        nested_int14(machine, 0, 'ordinary nested numbered leaves loss pending')
        m.mem[owner:owner + 72] = saved_owner
        m.mem[port:port + 64] = saved_port
        m.mem[guard] = 0x80

    m.mem[port + 64 + COM] = 5
    m.mem[port + 64 + PRESENT] = 1
    m.mem[port + 64 + FE] = 1
    request(0, cookie, worker=nested_during_transfer)
    m.mem[port + 64 + COM] = 0
    m.mem[port + 64 + PRESENT] = 0
    m.mem[port + 64 + FE] = 0

    def numbered(fn, expected, dx=0, chained=False, timer=False):
        import struct
        struct.pack_into('<HH', m.mem, 0x50, h['int14'], CSEG)
        struct.pack_into('<HH', m.mem, lin(CSEG, h['old14']), 0x1400, 0xf000)
        m.stops[0x5000, 0x100] = 'returned'
        m.stops[0xf000, 0x1400] = 'chained'
        m.stops[CSEG, h['rdcu_req_run']] = 'worker'
        m.s[rm386.CS], m.ip = 0x5000, 0xfe
        m.s[rm386.ES], m.s[rm386.DS] = BSEG, BSEG
        m.mem[0x500fe:0x50100] = bytes((0xcd, 0x14))
        m.ivt = True
        m.r[:] = [0x12340000 | i * 0x111 for i in range(8)]
        m.put(rm386.AX, 16, (fn << 8) | 0x63)
        m.put(rm386.DX, 16, dx)
        m.put(rm386.SP, 16, 0x1000)
        m.set_flags_word(0xec3)
        regs = m.r[:]
        segs = m.s[:]
        mem = bytes(m.mem[:lin(SSEG, 0)])
        above_stack = bytes(m.mem[lin(SSEG, 0x1000):])
        stop_reason = None
        try:
            m.run()
        except rm386.Stop as stop:
            stop_reason = stop.why
        regs[rm386.AX] = 0x12340000 | expected
        if timer:
            regs[rm386.DX] = 0x12340037
        if chained:
            regs[rm386.SP] -= 6
            segs[rm386.CS] = 0xf000
        need('numbered %02X registers and flags' % fn,
             stop_reason == ('chained' if chained else 'returned') and
             m.r == regs and m.s == segs and m.flags_word() == (0xcc3 if chained else 0xec3))
        if not (chained or timer):
            expected_mem = bytearray(mem)
            expected_mem[owner + 14] |= 2
            need('numbered %02X writes' % fn, m.mem[:lin(SSEG, 0)] == expected_mem and
                 m.mem[lin(SSEG, 0x1000):] == above_stack)
        else:
            need('no contest for chained or portless call', m.mem[owner + 14] == 1)
        m.s[rm386.CS] = CSEG

    replies = {0: 0x8008, 1: 0x8008, 2: 0x8063, 3: 0x8008, 0x0b: 0,
               0x0c: 0xffff, 0x10: 0, 0x16: 0xffff, 0x18: 0, 0x19: 0, 0x1b: 0,
               0x1c: 0xffff, 0xff: 0xffff}
    for mode in (5, 7):
        m.mem[port + FE] = mode
        for fn in list(range(0x1d)) + [0xff]:
            numbered(fn, replies.get(fn, (fn << 8) | 0x63))
    m.mem[port + FE] = 5
    request(4, cookie)
    before_lease = bytes(m.mem[owner:owner + 72])
    need('lease rejects an invalid argument without changing the owner',
         request(4, cookie, arg=2)[:2] == (9, 0) and m.mem[owner:owner + 72] == before_lease)
    need('lease rejects a stale token without changing the owner',
         request(4, cookie + 256, arg=1)[:2] == (5, 96) and m.mem[owner:owner + 72] == before_lease)
    contender = request(1, flags=1)
    need('valid competing take contests without replacing the owner',
         contender[:2] == (5, 96) and contender[2][28] == 32 and m.mem[owner + 14] == 3)
    need('renew clears contest and hold', request(4, cookie, arg=1)[:2] == (0, 96) and
         m.mem[owner + 14] == 0)
    request(4, cookie)
    numbered(3, 0x363, dx=8, chained=True)
    m.mem[0x400:0x402] = bytes((0xf8, 3))
    numbered(3, 0x363, chained=True)
    m.mem[0x400:0x402] = bytes(2)
    m.mem[port + 64 + FE] = 3
    numbered(7, 0x121c, timer=True)
    m.mem[port + 64 + FE] = 0
    # Run the actual timer and broadcast entries with a chained IRET.
    def lifecycle_interrupt(machine, vector, ax=0, dx=0, cx=0, reads=None, steps=None, predecessor=None):
        irq = rm386.CPU()
        irq.mem = machine.mem
        irq.s[rm386.CS], irq.s[rm386.SS] = 0x5000, 0x2100
        irq.ip = 0xfe
        irq.ivt = True
        irq.put(rm386.SP, 16, 0x1000)
        irq.put(rm386.AX, 16, ax)
        irq.put(rm386.DX, 16, dx)
        irq.put(rm386.CX, 16, cx)
        irq.set_flags_word(0x0a47)
        if reads is not None:
            read = irq.rd
            def trace_read(seg, off, bits):
                if seg == rm386.ES and off < 5:
                    reads.append(irq.s[seg])
                return read(seg, off, bits)
            irq.rd = trace_read
        if steps is not None:
            step = irq.step
            def trace_step():
                steps.append(irq.iflag)
                step()
            irq.step = trace_step
        target = h[{8: 'int08', 0x14: 'int14', 0x2f: 'rdcu_int2f'}[vector]]
        irq.mem[4 * vector:4 * vector + 4] = word(target) + word(CSEG)
        irq.mem[0x500fe:0x50100] = bytes((0xcd, vector))
        predecessor = predecessor or b'\xcf'
        irq.mem[0xf0200:0xf0200 + len(predecessor)] = predecessor
        irq.stops[0x5000, 0x100] = 'returned'
        try:
            irq.run()
        except rm386.Stop as stop:
            assert stop.why == 'returned', stop
        return irq

    def controller_stop(stopped, interrupt=None):
        stop_cpu = rm386.CPU()
        stop_cpu.mem = m.mem
        stop_cpu.s[rm386.CS] = stop_cpu.s[rm386.DS] = CSEG
        stop_cpu.s[rm386.SS] = 0x2300
        stop_cpu.ip = h['apm_stop_body']
        stop_cpu.put(rm386.SP, 16, 0x1000)
        stop_cpu.push(0xffff, 16)
        stop_cpu.stops[CSEG, 0xffff] = 'returned'

        def image_stop(machine):
            need('actual stop marker is published under the mask', not machine.iflag)
            machine.put(rm386.AX, 32, 16 if stopped in (True, 'fenced') else 0 if stopped else 0xffffffff)
            if stopped in (True, 'intermediate'):
                m.mem[port + PRESENT] = 0
                m.mem[port + GEN] += 1

                m.mem[owner + 69] = 1
        if interrupt:
            def at_wait(cpu):
                stop_cpu.calls.pop((CSEG, h['rdcu_tick_past']))
                interrupt()
                cpu.put(rm386.AX, 32, 92)
            stop_cpu.calls[CSEG, h['rdcu_tick_past']] = at_wait
        stop_cpu.calls[CSEG, h['rdcu_timed']] = image_stop
        try:
            stop_cpu.run()
        except rm386.Stop as stop:
            assert stop.why == 'returned', stop

    snapshot = bytes(m.mem)
    tick = lin(CSEG, h['st_irq0'])
    mcb = 0x6100
    for event in ('release', 'numbered', 'tick', 0x1605, 0x1606, 'timeout'):
        m.mem[:] = snapshot

        def during_stop():
            if event == 'release':
                need('intermediate stop release reports AWAY', request(2, cookie)[:2] == (7, 96))
            elif event == 'numbered':
                lifecycle_interrupt(m, 0x14, ax=0x0300)
                need('intermediate stop numbered entry consumes the edge', not any(m.mem[owner:owner + 4]))
            elif event == 'tick':
                lifecycle_interrupt(m, 8)
            elif isinstance(event, int):
                lifecycle_interrupt(m, 0x2f, ax=event, dx=1)

        controller_stop('intermediate', during_stop)
        reply = request(3, cookie)
        if isinstance(event, int):
            need('intermediate stop broadcast keeps closed baseline',
                 m.mem[owner + 14] & 4 and not any(m.mem[owner:owner + 4]))
        else:
            need('intermediate stop ' + event + ' remains AWAY after timeout', reply[:2] == (7, 96))
            m.mem[owner + 15] = 1
            m.mem[port + PRESENT] = 1
            m.mem[port + GEN] += 1
            need('intermediate stop ' + event + ' permits confirmed restart',
                 request(1, cookie, flags=0x81)[:2] == (0, 96))

    m.mem[:] = snapshot
    unsafe_arena = lin(CSEG, h['arena_unsafe'])

    def live():
        return int.from_bytes(m.mem[owner:owner + 4], 'little') == cookie

    def timer_at(value):
        m.mem[tick:tick + 4] = ((value - 1) & 0xffffffff).to_bytes(4, 'little')
        lifecycle_interrupt(m, 8)

    for label, offset, data, held in (
        ('owned root', 0, b'Z', True),
        ('freed root', 1, b'\0\0', False),
        ('reused root', 1, word(0x701), False),
        ('corrupt signature', 0, b'?', True),
        ('invalid extent', 3, word(0xffff), True),
        ('oversized terminal', 1, word(0) + word(0x9a00), True),
        ('coalesced root', -16, b'Z' + word(0) + word(0x21), False),
        ('arena unsafe', 0, b'Z', True),
        ('arena bound', 0, b'M', True),
        ('invalid parent adds no death', 0, b'Z', True),
    ):
        m.mem[:] = snapshot
        request(4, cookie)
        request(1, flags=1)
        m.mem[mcb + offset:mcb + offset + len(data)] = data
        if label == 'coalesced root':
            m.mem[arena:arena + 2] = word(0x60f)
        if label == 'arena unsafe':
            m.mem[unsafe_arena] = 1
        if label == 'arena bound':
            m.mem[arena:arena + 2] = word(0x700)
            m.mem[0x7000:0x8010] = (b'M' + bytes(15)) * 257
        if label == 'invalid parent adds no death':
            m.mem[0x6126:0x6128] = word(0x701)
        timer_at(0xfffffff0)
        need('liveness ' + label, live() and bool(m.mem[owner + 14] & 1) == held)
        timer_at(75)
        need('liveness ' + label + ' at tick 91', live())
        before_purge = bytes(m.mem[port + PTX:port + PRX + 1])
        timer_at(76)
        need('liveness ' + label + ' at tick 92', live() == held)
        if not held:
            need('expiry publishes both purges',
                 m.mem[port + PTX:port + PRX + 1] == bytes((v + 1) & 255 for v in before_purge))

    for landing in (0x9000, 0xa000, 0xc800, 0xf000):
        m.mem[:] = snapshot
        request(4, cookie)
        request(1, flags=1)
        if landing == 0x9000:
            m.mem[lin(CSEG, h['s14_ceiling']):lin(CSEG, h['s14_ceiling']) + 2] = word(landing)
        m.mem[mcb:mcb + 5] = b'M' + word(0) + word(landing - 0x611)
        m.mem[landing << 4] = ord('Z')
        reads = []
        lifecycle_interrupt(m, 8, reads=reads)
        need('arena link does not read %04X' % landing,
             landing not in reads and bool(m.mem[owner + 14] & 1))
    m.mem[:] = snapshot
    request(4, cookie)
    request(1, flags=1)
    m.mem[owner + 8:owner + 10] = word(0xc800)
    timer_at(100)
    need('unverified upper arena leaves contender held', m.mem[owner + 14] == 3)
    m.mem[:] = snapshot
    request(4, cookie)
    request(1, flags=1)
    m.mem[mcb:mcb + 4096] = (b'M' + bytes(15)) * 256
    steps = []
    lifecycle_interrupt(m, 8, steps=steps)
    need('IRQ0 arena slice fits the instruction budget', len(steps) <= 600)

    def arena_result():
        cpu = rm386.CPU()
        cpu.mem = m.mem
        cpu.s[rm386.CS], cpu.s[rm386.DS], cpu.s[rm386.SS] = 0x3200, CSEG, 0x2100
        cpu.ip = 0xca0
        cpu.put(rm386.SP, 16, 0x1000)
        cpu.put(rm386.DX, 16, 0x611)
        cpu.push(CSEG, 16)
        cpu.push(0xffff, 16)
        cpu.stops[CSEG, 0xffff] = 'returned'
        try:
            cpu.run()
        except rm386.Stop as stop:
            assert stop.why == 'returned', stop
        return cpu.get(rm386.AX, 16), bool(cpu.cf)

    for label, header, expected in (
        ('owned', b'Z' + word(0x611) + word(16), (0, False)),
        ('free', b'Z' + word(0) + word(16), (9, True)),
        ('foreign', b'Z' + word(0x701) + word(16), (9, True)),
        ('invalid extent', b'Z' + word(0x611) + word(0x9a00), (5, True)),
        ('oversized terminal', b'Z' + word(0) + word(0x9a00), (5, True)),
        ('corrupt header', b'?' + word(0) + word(16), (5, True)),
    ):
        m.mem[:] = snapshot
        m.mem[mcb:mcb + len(header)] = header
        need('arena classification ' + label, arena_result() == expected)

    m.mem[:] = snapshot
    m.mem[mcb:mcb + 5] = b'M' + word(0x611) + word(16)
    end_of_root = mcb + 17 * 16
    m.mem[end_of_root:end_of_root + 11 * 16] = (b'M' + bytes(15)) * 10 + b'Z' + bytes(15)
    for _ in range(4):
        need('multi-slice TAKE waits for verification', arena_result() == (5, True))
    m.mem[mcb + 1:mcb + 3] = word(0)
    need('multi-slice TAKE still awaits the terminal block', arena_result() == (5, True))
    need('multi-slice TAKE rechecks a root freed behind the cursor', arena_result() == (5, True))

    # The terminal block is twelve headers away. Two complete passes
    # are needed after an arena change, and the expiry starts at proof.
    for edit in ('none', 'head', 'PSP', 'count'):
        m.mem[:] = snapshot
        request(4, cookie)
        timer_at(99)
        request(1, flags=1)
        m.mem[mcb:mcb + 12 * 16] = (b'M' + bytes(15)) * 11 + b'Z' + bytes(15)
        timer_at(100)
        need('resumable arena saves a cursor', m.mem[owner + 70:owner + 72] == word(0x614))
        timer_at(100)
        need('nested IRQ0 cannot spend the same tick twice',
             m.mem[owner + 70:owner + 72] == word(0x614))
        if edit == 'head':
            m.mem[arena:arena + 2] = word(0x611)
        elif edit == 'PSP':
            m.mem[0x6500:0x6502] = word(0x700)
        elif edit == 'count':
            m.mem[mcb + 3:mcb + 5] = word(1)
        proof = None
        for turn in range(101, 112):
            timer_at(turn)
            if not (m.mem[owner + 14] & 1):
                proof = turn
                break
        need('resumable arena qualifies ' + edit,
             proof == {'none': 105, 'head': 106, 'PSP': 106, 'count': 108}[edit])
        if proof is not None:
            timer_at(proof + 91)
            need('resumable proof retains contest at tick 91', live())
            timer_at(proof + 92)
            need('resumable proof expires at tick 92', not live())

    # Alternate unsafe and safe ticks during both passes. The unsafe
    # ticks may neither inspect the arena nor erase the saved evidence.
    m.mem[:] = snapshot
    request(4, cookie)
    request(1, flags=1)
    m.mem[mcb:mcb + 12 * 16] = (b'M' + bytes(15)) * 11 + b'Z' + bytes(15)
    for turn in range(100, 111):
        m.mem[unsafe_arena] = turn & 1
        cursor = bytes(m.mem[owner + 70:owner + 72])
        reads = []
        m.mem[tick:tick + 4] = (turn - 1).to_bytes(4, 'little')
        lifecycle_interrupt(m, 8, reads=reads)
        if turn & 1:
            need('DOS busy preserves arena cursor', bytes(m.mem[owner + 70:owner + 72]) == cursor)
            need('DOS busy skips arena headers', not any(0x610 <= seg <= 0x61b for seg in reads))
        need('arena proof survives busy ticks', bool(m.mem[owner + 14] & 1) == (turn < 110))
    m.mem[unsafe_arena] = 1
    timer_at(201)
    need('busy after proof retains contest at tick 91', live())
    timer_at(202)
    need('busy after proof expires at tick 92', not live())

    # Without a qualified PSP, repeated slices cannot qualify a chain.
    m.mem[:] = snapshot
    m.mem[mcb:mcb + 12 * 16] = (b'M' + bytes(15)) * 11 + b'Z' + bytes(15)
    psp = lin(CSEG, h['s14_psp'])
    m.mem[psp + 2:psp + 4] = word(0)
    for _ in range(6):
        need('multi-slice walk without PSP stays unknown', arena_result() == (5, True))

    # On the terminal slice of a matching second pass, the early
    # root's old header is still in the hash but its owner has changed.
    for owned in (False, True):
        m.mem[:] = snapshot
        m.mem[mcb:mcb + 5] = b'M' + word(0x611 if owned else 0) + word(16)
        m.mem[end_of_root:end_of_root + 11 * 16] = (b'M' + bytes(15)) * 10 + b'Z' + bytes(15)
        for _ in range(5):
            need('terminal recheck waits for both passes', arena_result() == (5, True))
        m.mem[mcb + 1:mcb + 3] = word(0 if owned else 0x611)
        need('terminal rechecks ' + ('live' if owned else 'dead') + ' root',
             arena_result() == (5, True))

    # An unknown primary chain cannot be turned into death by a
    # forged parent in video, the EMS frame, or ROM.
    for landing in (0xa000, 0xc800, 0xf000):
        m.mem[:] = snapshot
        request(4, cookie)
        request(1, flags=1)
        m.mem[mcb] = ord('?')
        m.mem[0x6126:0x6128] = word(landing + 1)
        reads = []
        before = bytes(m.mem[owner + 64:owner + 68])
        lifecycle_interrupt(m, 8, reads=reads)
        need('unknown primary retains hold and contest', live() and
             m.mem[owner + 14] == 3 and bytes(m.mem[owner + 64:owner + 68]) == before)
        need('unknown primary does not dereference parent', landing not in reads)

    # The preceding handler changes general registers and DX. The local
    # refusal depends on the caller's mode and the broadcast's returned CX.
    chain = bytes.fromhex('b81111bb2222b90000ba4444be5555bf6666bd7777cf')
    for ax in (0x1605, 0x1606):
        for mode in (0, 1):
            m.mem[:] = snapshot
            irq = lifecycle_interrupt(m, 0x2f, ax=ax, dx=mode, predecessor=chain)
            registers = (rm386.AX, rm386.BX, rm386.CX, rm386.DX, rm386.SI, rm386.DI, rm386.BP)
            expected_cx = int(ax == 0x1605 and mode == 0)
            need('Windows chain outputs and local refusal %04X mode %d' % (ax, mode),
                 [irq.get(reg, 16) for reg in registers]
                 == [0x1111, 0x2222, expected_cx, mode, 0x5555, 0x6666, 0x7777]
                 and irq.flags_word() == 0x0a43 and not live())

    for ax in (0x1605, 0x1606):
        for dx in (0, 1):
            for win in (0, 1):
                for held in (False, True):
                    m.mem[:] = snapshot
                    request(4, cookie, arg=int(not held))
                    m.mem[lin(CSEG, h['win_on'])] = win
                    before_purge = bytes(m.mem[port + PTX:port + PRX + 1])
                    irq = lifecycle_interrupt(m, 0x2f, ax=ax, dx=dx, cx=int(ax == 0x1605))
                    label = '%04X DX=%d win_on=%d held=%d' % (ax, dx, win, held)
                    need(label + ' clears owner', not live() and
                         not m.mem[port + FE] and m.mem[owner + 8:owner + 10] == bytes(2) and
                         not m.mem[owner + 14])
                    need(label + ' publishes both purges',
                         m.mem[port + PTX:port + PRX + 1] == bytes((v + 1) & 255 for v in before_purge))
                    need(label + ' preserves mode and refuses stale token',
                         irq.get(rm386.DX, 16) == dx and request(3, cookie)[0] != 0)

    for ax in (0x1605, 0x1606):
        m.mem[:] = snapshot

        def end_during_pass(machine):
            lifecycle_interrupt(machine, 0x2f, ax=ax, dx=1)
            machine.mem[request_state] = 3
            machine.mem[lin(CSEG, h['ser_rq']) + 2:lin(CSEG, h['ser_rq']) + 4] = bytes(2)

        result = request(0, cookie, worker=end_during_pass)
        need('%04X reentry before commit ends owner' % ax, result[0] != 0 and not live())
        reply = bytearray(44)
        reply[4:7] = bytes((1, 7, 2))
        reply[28] = 32
        need('%04X serviced TRANSFER has a terminal BUSY reply' % ax,
             result == (5, 96, bytes(reply)))
        m.mem[request_state] = 0
        result = request(1, worker=end_during_pass)
        need('%04X during fresh TAKE prevents commitment' % ax,
             result[:2] == (5, 96) and not any(m.mem[owner:owner + 4]))

    m.mem[:] = snapshot
    request(4, cookie, arg=1)
    timer_at(100)
    request(1, flags=1)
    timer_at(180)
    request(1, flags=1)
    timer_at(191)
    need('unheld contest at tick 91', live())
    timer_at(192)
    need('unheld contest at tick 92', not live())
    m.mem[:] = snapshot
    request(4, cookie, arg=1)
    timer_at(100)
    request(1, flags=1)
    timer_at(191)
    request(4, cookie, arg=1)
    timer_at(192)
    need('renew before expiry preserves ownership', live())

    m.mem[:] = snapshot
    for mode in ('wrong owner', 'unsafe arena'):
        m.mem[:] = snapshot
        request(2, cookie)
        if mode == 'wrong owner':
            m.mem[mcb + 1:mcb + 3] = word(0x701)
        else:
            m.mem[unsafe_arena] = 1
        refused = request(1, flags=1)
        want = (9, 0) if mode == 'wrong owner' else (5, 96)
        need('fresh take ' + mode, refused[:2] == want and not live())
        if mode == 'unsafe arena':
            need('unsafe arena BUSY shows visible slot without mismatch',
                 refused[2][4:7] == m.mem[port + PRESENT:port + GEN + 1] + bytes((2,)) and refused[2][28] == 0)
    m.mem[:] = snapshot
    m.mem[lin(CSEG, h['ho_on'])] = 1
    need('out-of-range port during handover is absent', request(3, cookie, port_index=2)[:2] == (2, 96))
    need('unassigned port during handover is absent', request(3, cookie, port_index=1)[:2] == (2, 96))
    m.mem[:] = snapshot
    before = bytes(m.mem[port:port + 64])
    stale = request(2, cookie + 256, flags=1)
    need('stale release', stale[:2] == (5, 96) and stale[2][28] == 32 and
         m.mem[port:port + 64] == before)
    need('release', request(2, cookie, flags=1)[:2] == (0, 96))
    need('closed DOS baseline', not m.mem[port + FE] and not m.mem[port + MCR] and
         m.mem[owner + 8:owner + 10] == bytes(2) and m.mem[owner + 14] == 0)

    m.mem[serial:serial + 4] = (0xffffff00).to_bytes(4, 'little')
    m.mem[owner + 72:owner + 76] = (0x208).to_bytes(4, 'little')
    result = request(1, flags=1)
    need('wrap allows a retained serial with a different generation',
         int.from_bytes(result[2][:4], 'little') == 0x207)
    request(2, 0x207, flags=1)
    m.mem[serial:serial + 4] = (0x100).to_bytes(4, 'little')
    m.mem[owner + 72:owner + 76] = (0x207).to_bytes(4, 'little')
    result = request(1, flags=1)
    need('wrap skips an exact retained token', int.from_bytes(result[2][:4], 'little') == 0x307)
    cookie = 0x307
    controller_stop(False)
    need('refused stop leaves ownership intact', request(3, cookie)[:2] == (0, 96))
    controller_stop('fenced')
    need('fenced without detach leaves the token live', request(3, cookie)[:2] == (0, 96))
    controller_stop(True)
    terminal = request(3, cookie)
    need('stop ends the token', terminal[:2] == (7, 96) and m.mem[owner:owner + 4] == bytes(4))
    # The image-side fixtures establish this publication through a real
    # detach and restart. Here deliver the image marker to the shell.
    m.mem[owner + 15] = 1
    m.mem[port + GEN] += 1
    m.mem[port + PRESENT] = 1
    terminal = request(3, cookie)
    need('status reports ready for stopped token', terminal[:2] == (7, 96) and terminal[2][28] == 8)
    saved_stop = bytes(m.mem)
    for ax in (0x1605, 0x1606):
        for when in ('before readiness', 'after readiness', 'during TAKE'):
            m.mem[:] = saved_stop

            def end_stopped(machine):
                lifecycle_interrupt(machine, 0x2f, ax=ax, dx=1)

            if when == 'before readiness':
                m.mem[owner + 15] = 0
                m.mem[port + PRESENT] = 0
                end_stopped(m)
                m.mem[owner + 15] = 1
                m.mem[port + PRESENT] = 1
            elif when == 'after readiness':
                end_stopped(m)
            response = request(1, cookie, flags=0x80 if when == 'during TAKE' else 0x81,
                               worker=end_stopped if when == 'during TAKE' else None)
            need('%04X ends stopped session %s' % (ax, when),
                 response[:2] == (5, 96) and not any(m.mem[owner:owner + 4]) and
                 request(1, cookie, flags=0x81)[:2] == (5, 96))
    m.mem[:] = saved_stop
    for root_case in ('wrong owner', 'unsafe arena'):
        m.mem[:] = saved_stop
        if root_case == 'wrong owner':
            m.mem[mcb + 1:mcb + 3] = word(0x701)
        else:
            m.mem[unsafe_arena] = 1
        response = request(1, cookie, flags=0x81)
        need('conditional re-take ' + root_case,
             response[:2] == ((9, 0) if root_case == 'wrong owner' else (5, 96)))
    m.mem[:] = saved_stop
    m.mem[owner + 68] = 1
    gone = request(3, cookie)
    need('physical removal after recorded stop gives sticky ABSENT', gone[:2] == (2, 96)
         and request(3, cookie)[:2] == (2, 96))
    m.mem[:] = saved_stop
    for blocked in ('ho_owed', 'stop_run', 'ho_on', 'rst_on', 'v86_owed', 'v86_st'):
        def gate_closes(machine):
            machine.mem[lin(CSEG, h[blocked])] = 2 if blocked == 'v86_st' else 1
            machine.mem[request_state] = 3
        result = request(1, cookie, flags=0x80, worker=gate_closes)
        need('conditional re-take rechecks ' + blocked + ' after the pass',
             result[:2] == (7, 96) and not any(m.mem[owner:owner + 4]))
        m.mem[:] = saved_stop
    def removal_during_retake(machine):
        machine.mem[owner + 68] = 1
        machine.mem[request_state] = 3
    lost = request(1, cookie, flags=0x80, worker=removal_during_retake)
    need('conditional re-take loses readiness when removed in the pass',
         lost[:2] == (2, 96) and not lost[2][28] & 8)
    m.mem[:] = saved_stop
    retake = request(1, cookie, flags=0x81)
    need('conditional re-take', retake[:2] == (0, 96) and retake[2][:4] == bytes((9, 4, 0, 0)))
    cookie = 0x409
    deferred = request(0, cookie, flags=0x103, fields=dcb)
    need('deferred re-take replay retains authorization',
         deferred[:2] == (0, 96) and not deferred[2][28] & 4 and m.mem[owner + 50] & 2)
    set_word(DONESEQ, int.from_bytes(m.mem[port + SEQ:port + SEQ + 2], 'little'))
    line = m.mem[port + 30:port + 32]
    old_replay = request(0, 0x307, flags=0x103, fields=dcb)
    replay = request(0, cookie, flags=0x103, fields=dcb)
    need('TRANSFER replay requires the new token and preserves the line generation',
         old_replay[:2] == (5, 96) and replay[:2] == (0, 96) and replay[2][28] & 4 and
         m.mem[port + 30:port + 32] == line and not m.mem[port + BRK])
    saved = bytes(m.mem)
    before = bytes(m.mem[port:port + 64]), bytes(m.mem[owner:owner + 64])
    duplicate = request(0, cookie, flags=0x10f, fields=dcb + fields)
    need('consumed re-take replay is refused before guarded effects',
         duplicate[:2] == (9, 0) and
         before == (bytes(m.mem[port:port + 64]), bytes(m.mem[owner:owner + 64])))
    m.mem[:] = saved
    m.mem[port + PTX:port + PRX + 1] = bytes((254, 254))
    m.mem[port + 60:port + 64] = bytes((254, 253, 0, 0))
    before = bytes(m.mem[port:port + 64])
    late = request(2, 0x307, flags=1)
    need('late ended release leaves new owner intact', late[0] != 0 and
         m.mem[port:port + 64] == before)
    release = request(2, cookie, flags=1)
    need('reset reserves a count behind a captured purge and coalesces the other',
         release[:2] == (0, 96) and release[2][36:38] == bytes((255, 254)))
    # An old reset 0001h is captured while the latest uncaptured
    # publication sits one short of the applied count.
    m.mem[owner + 48:owner + 50] = bytes((1, 0))
    m.mem[port + 56:port + 60] = bytes((255, 255, 0, 0))
    m.mem[port + 60:port + 64] = bytes((255, 253, 254, 0))
    new_owner = request(1, flags=1)
    need('TX wraps independently while RX coalesces',
         new_owner[2][36:38] == bytes((0, 254)))
    need('reset must not lap its acknowledgement',
         m.mem[port + 56:port + 60] == bytes((255, 255, 0, 0)))
    new_token = int.from_bytes(new_owner[2][:4], 'little')
    need('new owner after release', new_owner[:2] == (0, 96))
    m.mem[port + PTX:port + PRX + 1] = bytes((254, 255))
    m.mem[port + 60:port + 64] = bytes((253, 255, 0, 254))
    m.mem[port + 56:port + 60] = bytes((254, 255, 0, 0))
    second_wrap = request(2, new_token, flags=1)
    need('RX wraps independently while TX coalesces',
         second_wrap[2][36:38] == bytes((254, 0)))
    need('uncaptured reset keeps the count before the acknowledgement in reserve',
         m.mem[port + 56:port + 60] == bytes((254, 255, 0, 0)))
    m.mem[owner + 48:owner + 50] = bytes((254, 255))
    retaken = request(1, flags=1)
    new_token = int.from_bytes(retaken[2][:4], 'little')
    need('reset behind a captured snapshot takes the reserved count',
         retaken[:2] == (0, 96) and m.mem[port + 56:port + 60] == bytes((255, 255, 0, 0)))
    m.mem[port + GEN] += 2
    away = request(3, new_token)
    need('generation change reports removal on the ended token',
         away[:2] == (2, 96) and away[2][6] == 1 and m.mem[owner:owner + 4] == bytes(4))
    for kind in ('replacement', 'removal', 'stop'):
        before = bytes(m.mem[owner:owner + 64])
        entered = []
        bad = request(1, fields=fields, worker=lambda machine: entered.append(machine.ip))
        need('TAKE refuses transfer operands',
             bad == (9, 0, bytes(44)) and not entered and
             m.mem[owner:owner + 64] == before)
        taken = request(1, flags=1)
        new_token = int.from_bytes(taken[2][:4], 'little')
        set_word(DONESEQ, int.from_bytes(m.mem[port + SEQ:port + SEQ + 2], 'little'))
        request(0, new_token, flags=3, fields=dcb)
        set_word(DONESEQ, int.from_bytes(m.mem[port + SEQ:port + SEQ + 2], 'little'))
        m.mem[port + 58:port + 60] = m.mem[port + 56:port + 58]
        m.mem[port + 62:port + 64] = m.mem[port + PTX:port + PRX + 1]
        m.mem[owner + 47] = 4
        set_word(RXRD, 0)
        set_word(RXWR, 1)
        rd = m.mem[port + RXRD:port + RXRD + 2]
        m.mem[stage + 0x4a0:stage + 0x4a2] = b'UV'
        def change_port(machine):
            if kind != 'removal':
                machine.mem[port + GEN] += 2
            if kind != 'replacement':
                machine.mem[port + PRESENT] = 0
            if kind == 'removal':
                machine.mem[owner + 68] = 1
            if kind == 'stop':
                machine.mem[owner + 69] = 1
                machine.mem[lin(CSEG, h['s14_stops'])] += 1
            machine.mem[request_state] = 3

        snapshot = bytes(m.mem[port + PTX:port + PRX + 1]), bytes(m.mem[owner + 16:owner + 24])
        gone = request(0, new_token, flags=12, fields=rx_fields + fields, worker=change_port)
        need('TRANSFER %s during the pass leaves RX unconsumed' % kind,
             gone[:2] == (7 if kind == 'stop' else 2, 96) and
             gone[2][4] == (1 if kind == 'replacement' else 0) and
             gone[2][6] == (0 if kind == 'stop' else 1) and
             (snapshot == (bytes(m.mem[port + PTX:port + PRX + 1]),
                           bytes(m.mem[owner + 16:owner + 24])) if kind != 'replacement' else
              bytes(m.mem[port + PTX:port + PRX + 1]) ==
              bytes((n + 1) & 255 for n in snapshot[0])) and
             gone[2][18:22] == bytes(4) and
             int.from_bytes(m.mem[owner:owner + 4], 'little') == 0 and
             m.mem[port + RXRD:port + RXRD + 2] == (word(1) if kind == 'replacement' else rd) and
             m.mem[stage + 0x4a0:stage + 0x4a2] == b'UV')
        m.mem[port + PRESENT] = 1
    snapshot = bytes(m.mem)
    need('conditional re-take rejects a different ended token',
         request(1, 0xface, flags=0x81)[:2] == (5, 96))
    m.mem[:] = snapshot
    for kind in ('complete stop', 'stop with removal'):
        def stop_during_take(machine):
            controller_stop(True)
            if kind == 'stop with removal':
                machine.mem[owner + 68] = 1
            else:
                # This port has no detach marker. The full-stop epoch
                # must fence a TAKE that was already in progress.
                machine.mem[owner + 69] = 0
            machine.mem[owner + 15] = 1
            machine.mem[port + GEN] += 1
            machine.mem[port + PRESENT] = 1
            machine.mem[request_state] = 3
        taken = request(1, worker=stop_during_take)
        need('fresh TAKE rechecks ' + kind + ' before commitment',
             taken[:2] == ((7, 96) if kind == 'complete stop' else (2, 96)) and
             not any(m.mem[owner:owner + 4]))
        m.mem[:] = snapshot
    for mode in ('present', 'removed', 'simultaneous stop and removal'):
        m.mem[:] = snapshot
        taken = request(1, flags=1)
        token = int.from_bytes(taken[2][:4], 'little')
        if mode != 'present':
            m.mem[owner + 68] = 1
            if mode == 'simultaneous stop and removal':
                controller_stop(True)
            lifecycle_interrupt(m, 0x14, ax=0x0300)
            need('numbered consumes ' + mode + ' before owned reply',
                 not any(m.mem[owner:owner + 4]) and request(3, token)[:2] == (2, 96))
        else:
            request(2, token)
            def take_pass(machine):
                nested_int14(machine, 0, 'TAKE excludes nested numbered entry')
                machine.mem[lin(CSEG, h['ser_rq']) + 2:lin(CSEG, h['ser_rq']) + 4] = bytes(2)
                machine.mem[request_state] = 3
            m.mem[request_state] = 0
            taken = request(1, worker=take_pass)
            need('TAKE returns the optional pass result', taken[:2] == (0, 96) and
                 taken[2][28] & 1)
    need('TRANSFER masks all publication boundaries',
         publications_seen ==
         {'settings', 'TX purge', 'RX purge', 'TX count', 'RX count',
          'request status', 'result length', 'result payload'})
    return errors


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--nasm', default='nasm')
    ap.add_argument('--work', required=True)
    a = ap.parse_args()
    fails = i86.self_test() + i86.machine_self_test()
    src = open(SRC, newline='').read().replace('\r\n', '\n')
    data, hdr = assemble(a.nasm, a.work, src.replace('\n', '\r\n'), 'asis')
    s = Suite(data, hdr)
    s.run()
    fails += s.fails
    print('ser14: %d checks on the 8086 machine, %d failures' % (s.checks, s.fails))
    rows, vectors = fixture_rows('tbl'), fixture_rows('vec')
    for api in (0, 1):
        code, labels = (data, hdr) if not api else assemble(
            a.nasm, a.work, src, 'vectors-10', stub='%define RDCU_API_V09 1\n' + STUB)
        reading = vector_run(code, labels, rows, vectors, api)
        fails += reading.fails
        print('ser14 vectors ABI %d: %d checks, %d failures' % (api, reading.checks, reading.fails))
    print('ser14 vectors: %d DOS cases, %d tagged exclusions' % (
        sum('dos: n/a' not in v for v in vectors), sum('dos: n/a' in v for v in vectors)))
    check_vector_rejections(data, hdr, rows, vectors)
    refused = 0
    for i, (what, old, new) in enumerate(ALTERATIONS):
        if src.count(old) != 1:
            print('FAIL altered copy %s: its text occurs %d times' % (what, src.count(old)))
            fails += 1
            continue
        d, h = assemble(a.nasm, a.work, src.replace(old, new).replace('\n', '\r\n'), 'alter%d' % i)
        expected = ALTERATION_CHECKS.get(what.partition(':')[0])
        if expected is not None:
            reading = vector_run(d, h, rows, vectors, 0, quiet=True)
            if expected in reading.failed_checks:
                refused += 1
                print('altered copy refused (%s / %s): %s' % (*expected, what))
            else:
                print('FAIL altered copy %s: expected %s / %s, got %s' %
                      (what, *expected, sorted(reading.failed_checks)))
                fails += 1
            continue
        t = Suite(d, h, quiet=True)
        t.run()
        if t.fails:
            refused += 1
            print('altered copy refused (%d of %d checks failed): %s' % (t.fails, t.checks, what))
        else:
            print('FAIL altered copy passed: %s' % what)
            fails += 1
    print('ser14: %d altered copies, %d refused' % (len(ALTERATIONS), refused))
    fails += check_requests(a.nasm, a.work, src)
    fails += line_generation(a.nasm, a.work, src)
    stride = '        shr bx, 1                      ; 32 status paragraphs per 64-byte port block'
    assert src.count(stride) == 1
    last = 'TRANSFER last of four ports uses its sideband'
    last_errors = ownership_cases(a.nasm, a.work, src, 'four-port-status', four_ports=True)
    altered_errors = ownership_cases(a.nasm, a.work, src.replace(stride, '        xor bx, bx'),
                                     'four-port-status-altered', four_ports=True)
    if last_errors or altered_errors != [last]:
        print('ser14 ownership: FAIL last-port status stride', last_errors, altered_errors)
        fails += 1
    else:
        print('ser14 ownership: four-port sideband stride checked')
    errors = ownership_cases(a.nasm, a.work, src)
    for error in errors:
        print('ser14 ownership: FAIL ' + error)
    fails += len(errors)
    alterations = (
        ('pending reset leaks the old settings failure',
         '        and dl, ~(RDCU_SERXFER_GATE_INITIAL_RELEASED | RDCU_SERXFER_GATE_SETTINGS_FAILED)',
         '        and dl, ~RDCU_SERXFER_GATE_INITIAL_RELEASED',
         'first settings reply after TAKE hides the old failure'),
        ('nested unowned dispatch', '        jmp s14_owned.reply\n.normal:',
         '        jmp .ours\n.normal:',
         'TRANSFER nested unowned port answers unavailable'),
        ('owned dispatch', '.owned: jmp s14_owned', '.owned: jmp short .ours', 'numbered 00'),
        ('second writer', '        or byte [bx+SO_BITS], SO_CONTEST',
         '        inc byte [cs:ser_area+SA_PORTS+SP_SEQ]\n'
         '        or byte [bx+SO_BITS], SO_CONTEST', 'numbered 00 writes'),
        ('stale token', '        cmp edx, [bx+SO_LIVE]\n        jne .mismatch',
         '        cmp edx, [bx+SO_LIVE]\n        nop', 'stale release'),
        ('lease clear', '        mov word [bx+SO_ROOT], 0\n        mov byte [bx+SO_BITS], 0',
         '        mov word [bx+SO_ROOT], 0', 'closed DOS baseline'),
        ('reset flow', '        mov word [si+SP_BRK], 0', '        mov byte [si+SP_BRK], 0',
         'open DOS baseline'),
        ('reset laps', '        inc ax\n        cmp ax, [si+SP_RESETACK]\n        je .reset_counted\n',
         '        inc ax\n', 'reset must not lap'),
        ('reset spends its reserve', '        dec cx\n.reset_limit:', '.reset_limit:',
         'uncaptured reset keeps'),
        ('reset ignores the captured count', '        cmp ax, [bx+SO_RESETTAKEN]\n        je .reset_limit\n',
         '', 'reset behind a captured snapshot'),
        ('take hides the channel baseline', '.open:  mov byte [si+SP_FE], SPF_OPEN | SPF_OWNED\n        call .channels\n',
         '.open:  mov byte [si+SP_FE], SPF_OPEN | SPF_OWNED\n', 'TAKE returns the channel baseline'),
        ('status exposes old transmit state', '        jne .status_pending\n', '',
         'status after take hides stale TX counts and flow'),
        ('status trusts the acknowledgement',
         '        and dl, ~(RDCU_SERXFER_GATE_INITIAL_RELEASED | RDCU_SERXFER_GATE_SETTINGS_FAILED)',
         '        and dl, ~RDCU_SERXFER_GATE_SETTINGS_FAILED',
         'status gates the pending reset'),
        ('status events from the channels alone', '        cmp ah, [bx+SO_MIRROR]\n',
         '        cmp ah, 9\n', 'status reads aggregate events'),
        ('TRANSFER stale token',
         '        cmp edx, [bx+SO_LIVE]\n        jne .mismatch',
         '        cmp edx, [bx+SO_LIVE]\n        nop', 'TRANSFER rejects stale token'),
        ('TRANSFER count before bytes',
         '        mov di, [bp+RDCU_SERXFER_TX_OFF]\n        jcxz .tx_done\n.tx:',
         '        mov di, [bp+RDCU_SERXFER_TX_OFF]\n        jcxz .tx_done\n'
         '        mov ax, dx\n        add ax, cx\n        mov [si+SP_TXWR], ax\n.tx:',
         'TRANSFER count publishes'),
        ('TRANSFER replay accepted prefix',
         '        mov di, [bp+RDCU_SERXFER_TX_OFF]\n        jcxz .tx_done',
         '        mov di, RDCU_SERXFER_STAGE_TX\n        jcxz .tx_done',
         'TRANSFER resumes at the unaccepted suffix'),
        ('TRANSFER ignores replacement',
         '        cmp al, [bx+SO_GEN]\n        je .close',
         '        cmp al, [bx+SO_GEN]\n        jmp .close',
         'TRANSFER replacement during the pass'),
        ('TRANSFER acknowledges wrong channel',
         '        cmp ch, [bx+SO_LAST]\n        jne .keep_ack',
         '        cmp ch, [bx+SO_LAST]\n        nop',
         'TRANSFER acknowledges only the last returned channel'),
        ('wrap compares serials alone', '.scan:  mov cl, [bp+RDCU_SERXFER_GENERATION]\n',
         '.scan:\n', 'wrap allows a retained serial'),
    )
    alterations += (
        ('DOS busy discards partial evidence',
         '        jc .unknown                    ; defer the walk with its evidence intact\n'
         '        call far [s14_walk_ptr]',
         '        jnc .enter\n        mov word [bx+SO_CURSOR], 0\n        jmp .unknown\n'
         '.enter: call far [s14_walk_ptr]',
         'DOS busy preserves arena cursor'),
        ('unknown arena means dead', '        cmp al, RDCU_E_BADARG\n        jne .advance',
         '        cmp al, RDCU_E_BADARG\n        je .advance', 'unknown primary retains hold'),
        ('early contest expiry', "        cmp eax, 92", "        cmp eax, 91",
         'liveness freed root at tick 91'),
        ('late contest expiry', "        cmp eax, 92", "        cmp eax, 93",
         'liveness freed root at tick 92'),
        ('stop hides physical removal', "        test al, al\n        jnz .lost",
         "        test al, al\n        jnz .stop", 'physical removal after recorded stop'),
        ('numbered skips lifecycle evidence', "        call s14_numbered\n",
         "", 'numbered consumes removed before owned reply'),
        ('lost readiness remains in the reply',
         ".visible:\n        and byte [bp+RDCU_SERXFER_WORK], ~RDCU_SERXFER_WORK_READY",
         ".visible:", 'conditional re-take loses readiness when removed in the pass'),
        ('fresh take ignores stop epoch', "        cmp di, [s14_stops]\n        jne .away",
         "        cmp di, [s14_stops]\n        nop", 'fresh TAKE rechecks complete stop'),
        ('removal only applies to live owners', "        mov [bx+SO_REASON], al\n        jmp short .end",
         "        jmp short .end", 'physical removal after recorded stop'),
    )
    for old, new, label in (
        ("cmp bx, [s14_ceiling]", "cmp bx, 0xffff", "arena link does not read A000"),
        ("mov cx, S14_ARENA_STEPS", "mov cx, 256", "IRQ0 arena slice fits"),
        ("        mov eax, [cs:di+WA_HASH]\n        cmp eax, [cs:di+WA_PREVHASH]\n"
         "        jne .verify\n        mov ax, [cs:di+WA_COUNT]\n"
         "        cmp ax, [cs:di+WA_PREVCOUNT]\n        jne .verify",
         "        cmp word [cs:di+WA_PREVCOUNT], 0\n        je .verify", "resumable arena qualifies count"),
        ("        cmp [es:1], dx\n        je .forget",
         "        cmp [es:1], dx", "terminal rechecks dead root"),
        ("        ; The root may have changed after the verifying slice passed it.",
         "        jmp short .affirm", "terminal rechecks live root"),
        ("        cmp word [cs:di+WA_PSP], 0\n        je .forget",
         "        cmp word [cs:di+WA_PSP], 0", "multi-slice walk without PSP stays unknown"),
        ("        cmp word [es:3], 16\n        jb .next",
         "        cmp word [es:3], 16\n        jbe .next", "arena classification owned"),
    ):
        def change_walk(body):
            assert body.count(old) == 1
            return body.replace(old, new)
        try:
            ownership_cases(a.nasm, a.work, src, 'arena-' + label.replace(' ', '-'),
                            label, walk_edit=change_walk)
        except AssertionError as error:
            if str(error).startswith(label):
                print('ser14 ownership: altered copy refused (' + label + ')')
            else:
                raise
        else:
            print('ser14 ownership: FAIL altered copy ' + label)
            fails += 1
    for ax, marker in ((0x1605, '.start: push dx'), (0x1606, '.end:   push dx')):
        for kind in ('skip', 'lose TX purge', 'lose RX purge', 'keep owner'):
            label = '%04X DX=0 win_on=0 held=0 %s' % (
                ax, 'publishes both purges' if kind.startswith('lose ') else 'clears owner')
            stub = ''
            if kind != 'skip':
                operation = {'lose TX purge': 'dec byte [cs:ser_area+SA_PORTS+SP_PURGETX]',
                             'lose RX purge': 'dec byte [cs:ser_area+SA_PORTS+SP_PURGERX]',
                             'keep owner': 'or byte [cs:ser_area+SA_PORTS+SP_FE], SPF_OWNED'}[kind]
                stub = '        call s14_session_end\n        ' + operation + '\n'
            def alter_broadcast(body):
                a = body.index(marker)
                return body[:a] + body[a:].replace('        call s14_session_end\n', stub, 1)
            try:
                ownership_cases(a.nasm, a.work, src, 'broadcast-%x-%s' % (ax, kind.replace(' ', '-')),
                                label, alter_broadcast)
            except AssertionError as exc:
                if not str(exc).startswith(label):
                    raise
                print('ser14 ownership: altered copy refused (%04X %s)' % (ax, kind))
            else:
                print('ser14 ownership: FAIL altered copy %04X %s' % (ax, kind))
                fails += 1
    for i, (label, old, new, expected) in enumerate(alterations):
        assert src.count(old) == 1, label
        try:
            altered = src.replace(old, new)
            if label == 'TRANSFER count before bytes':
                altered = altered.replace('        mov [si+SP_TXWR], dx\n.tx_done:', '.tx_done:')
            ownership_cases(a.nasm, a.work, altered, 'owner-alter%d' % i, expected)
        except AssertionError as exc:
            if not str(exc).startswith(expected):
                raise
            print('ser14 ownership: altered copy refused (%s)' % label)
        else:
            print('ser14 ownership: FAIL altered copy %s' % label)
            fails += 1
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
