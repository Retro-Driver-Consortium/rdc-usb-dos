#!/usr/bin/env python3
"""wapitest.py - the host test of RDCUWAPI.COM (src/dostools/rdcuwapi.asm; design record
0007, section 14): WINUSB's programming interface on INT 2Fh D4h answered for RDCUDOS.SYS.

Test code, not a driver of this project; written new in rdc-usb-dos. The program is
assembled by NASM as the build assembles it and its bytes are run, from its loading to its
resident calls, on the 16-bit interpreter of shellvec.py, with the few instructions more
that the program uses (the string instructions with REP, a shift by CL, LOOP, JCXZ, INC
and DEC of a register, a far jump through memory, INT through the vector table). DOS
(INT 21h), the driver's interface, WINUSB and the end of the INT 2Fh chain are models
written here, at F000h, where shellvec.py's hooks run in place of code: a model answers by
the registers and memory as the program leaves them and returns by IRET. An instruction
outside the interpreter's set stops the run.

    python wapitest.py --nasm EXE --work DIR

What is held: the refusals at loading (WINUSB or another program on D4h, the program
already there, no driver, a driver whose interface or signature is another's), the scan
passing over ids that answer otherwise, the vector, the environment, the size kept; the
installation answer and the shadow block; each call's translation (WINF_INFO, WINF_UNITS'
retlen, WINF_SETOPT 4, the statuses), the calls passed through as they are, the refresh of
the shadow after a call and not after a transfer; a call within a call; the caller's
registers and stack pointer given back, its stack written below the interrupt's frame by one
word for a call and five within a call; each resident call to the driver made on the
program's own stack (the first refresh, at loading, runs on the stack DOS gave it). Then
altered copies of the source, each of which must fail. Python 3, standard library only;
exit code 1 on any failure.
"""

import argparse
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
SRC = os.path.join(REPO, "src", "dostools", "rdcuwapi.asm")
INC = os.path.join(REPO, "src", "include")
sys.path.insert(0, HERE)

from shellvec import CPU, Bad, Stop, First, AX, CX, DX, BX, SP, BP, SI, DI, ES, CS, SS, DS, IF, DF  # noqa: E402

PSP = 0x1000            # the program's segment
ENV = 0x0900            # its environment
DSEG = 0x2000           # the model driver's segment
BLK = 0x6000            # the model driver's bridge block (record 0035, section 14.7)
CALLER = 0x3000         # a caller's segment: its stack, its request block and its buffers
CSP = 0x0800            # the caller's stack pointer
BACK = 0xFFF0           # F000h:FFF0h, the caller's return: not a hook, so the run ends there
DRV_ID = 0xC3
PB_OFF = 0x0040
UNIT_BYTES = 64
INFO_BYTES = 108
WA = 0x4157             # RDCU_WAPI_CX
BUILD = b"RDCUDOS 0.0 build abcdefghijklmn"    # 32 bytes, none of them 0


class XCPU(CPU):
    def __init__(self):
        CPU.__init__(self, b"")
        self.cseg = PSP

    def lw(self, a):
        return self.m[a] | self.m[a + 1] << 8

    def step(self):
        at = self.ip
        ovr = None
        rep = False
        op = self.fb()
        while op in (0x26, 0x2E, 0x36, 0x3E, 0xF3):
            if op == 0xF3:
                rep = True
            else:
                ovr = op >> 3 & 3
            op = self.fb()
        r = self.r
        if op in (0xA4, 0xA5, 0xAA, 0xAB):
            if self.f & DF:
                raise Bad("a string instruction with DF set at %04X" % at)
            w = op & 1
            n = r[CX] if rep else 1
            for _ in range(n):
                if op < 0xA8:
                    src = DS if ovr is None else ovr
                    v = self.rw(src, r[SI]) if w else self.rb(src, r[SI])
                    r[SI] = (r[SI] + 1 + w) & 0xFFFF
                else:
                    v = r[AX] if w else r[AX] & 0xFF
                if w:
                    self.ww(ES, r[DI], v)
                else:
                    self.wb(ES, r[DI], v)
                r[DI] = (r[DI] + 1 + w) & 0xFFFF
            if rep:
                r[CX] = 0
            self.steps += 1
            return
        if rep:
            raise Bad("REP before %02X at %04X" % (op, at))
        if op == 0xFC:
            self.f &= ~DF
        elif op == 0xFD:
            self.f |= DF
        elif op == 0xD3:
            reg, seg, x = self.ea(ovr)
            if reg not in (4, 5) or seg is not None:
                raise Bad("D3 /%d at %04X" % (reg, at))
            n = r[CX] & 0x1F
            v = r[x]
            if n and reg == 5:
                cf = v >> (n - 1) & 1
                v >>= n
            elif n:
                cf = v >> (16 - n) & 1 if n <= 16 else 0
                v = v << n & 0xFFFF
            if n:
                self.f = self.f & ~0x8C5 | cf | (0 if v else 0x40)
            r[x] = v
        elif op == 0xE2:
            d = self.fb()
            r[CX] = (r[CX] - 1) & 0xFFFF
            if r[CX]:
                self.ip = (self.ip + (d - 256 if d & 128 else d)) & 0xFFFF
        elif op == 0xE3:
            d = self.fb()
            if r[CX] == 0:
                self.ip = (self.ip + (d - 256 if d & 128 else d)) & 0xFFFF
        elif 0x40 <= op <= 0x4F:
            c = self.f & 1
            v = self.alu(5 if op & 8 else 0, r[op & 7], 1, 1)
            r[op & 7] = v
            self.f = self.f & ~1 | c
        elif op == 0xFF and (self.rb(CS, self.ip) >> 3 & 7) == 5:
            reg, seg, x = self.ea(ovr)
            self.ip, self.s[CS] = self.rw(seg, x), self.rw(seg, x + 2)
        elif op == 0xCD:
            n = self.fb()
            self.interrupt(n)
        else:
            self.ip = at
            CPU.step(self)
            return
        self.steps += 1

    def interrupt(self, n):
        self.push(self.flags())
        self.push(self.s[CS])
        self.push(self.ip)
        self.f &= ~(IF | 0x100)
        self.ip, self.s[CS] = self.lw(n * 4), self.lw(n * 4 + 2)

    def iret(self):
        self.ip, self.s[CS] = self.pop(), self.pop()
        self.setflags(self.pop())

    def lin(self, seg, off):
        return self.s[seg] * 16 + (off & 0xFFFF)


class Machine:
    """DOS, the driver and the rest of the INT 2Fh chain, as models; the program loaded"""

    def __init__(self, com, d4=None, ids=None, info_bytes=INFO_BYTES):
        c = self.c = XCPU()
        self.com = com
        c.m[PSP * 16 + 0x100:PSP * 16 + 0x100 + len(com)] = com
        c.m[PSP * 16 + 0x2C:PSP * 16 + 0x2E] = struct.pack("<H", ENV)
        for n, ip in ((0x21, 0x0021), (0x2F, 0x002F)):
            c.m[n * 4:n * 4 + 4] = struct.pack("<HH", ip, 0xF000)
        c.hook[0x0021] = self.dos
        c.hook[0x002F] = self.chain
        self.d4 = d4                        # what else answers D4h: None, "winusb", "other", "face",
                                            # "driver" (its bridge block), "usbwin" (a block not the driver's)
        if d4 in ("driver", "usbwin", "nomagic"):
            blk = BLK * 16
            c.m[blk:blk + 2304] = bytes(2304)
            struct.pack_into("<LHHH", c.m, blk, 0x42430000 if d4 == "nomagic" else 0x42433357, 0x0120, 2048, 0)
            struct.pack_into("<HH", c.m, blk + 34, 0x1234 if d4 == "usbwin" else DSEG, 0xD4)
            c.m[blk + 2272:blk + 2276] = b"WBRG"
        # the ids that answer: {id: (AL, BX, CX, DX, signature, block major)}
        self.ids = {DRV_ID: (0xFF, 0x4452, 0x5543, 0x0004, b"RDCB", 0)} if ids is None else ids
        self.info_bytes = info_bytes
        self.out = b""
        self.end = None
        self.freed = []
        self.asked = []                     # (AX, BX, CX) of every INT 2Fh call the chain's end saw
        self.vm = 0                         # the virtual machine INT 2Fh 1683h names; 0: not answered
        self.audio = True                   # WINAUDIO answers D500h
        self.calls = []                     # the driver's calls: (fn, request linear, SS, SP, request copy)
        self.units = [(1, 0x01), (2, 0x01), (2, 0x00)]  # (type, state) of each unit
        self.first = 3
        self.status = {}                    # fn: the status the driver answers, where not OK
        self.retlen = {}                    # fn: the retlen the driver answers
        self.level = 2
        self.clobber = True                 # the model driver changes every register but AX
        self.nested = None                  # a call to make from within the driver's next call
        self.nested_out = None
        self.overlong = False
        self.untouched = set()              # fns refused with RDCU_E_BUSY in AX alone, the block untouched               # the units' retlen past the buffer, nothing written

    # ---- DOS
    def dos(self):
        c = self.c
        ah, al = c.r[AX] >> 8, c.r[AX] & 0xFF
        if ah == 0x09:
            a = c.lin(DS, c.r[DX])
            e = c.m.index(b"$", a)
            self.out += bytes(c.m[a:e])
        elif ah == 0x35:
            c.r[BX], c.s[ES] = c.lw(al * 4), c.lw(al * 4 + 2)
        elif ah == 0x25:
            c.m[al * 4:al * 4 + 4] = struct.pack("<HH", c.r[DX], c.s[DS])
        elif ah == 0x49:
            self.freed.append(c.s[ES])
            c.f &= ~1
        elif ah in (0x31, 0x4C):
            self.end = (ah, al, c.r[DX])
            c.ip, c.s[CS] = BACK, 0xF000
            return
        else:
            raise Bad("INT 21h AH %02X" % ah)
        c.iret()

    # ---- the end of the INT 2Fh chain: the driver, WINUSB, other programs
    def chain(self):
        c = self.c
        ah, al = c.r[AX] >> 8, c.r[AX] & 0xFF
        self.asked.append((c.r[AX], c.r[BX], c.r[CX]))
        if c.r[AX] == 0x1683 and self.vm:
            c.r[BX] = self.vm
        if c.r[AX] == 0xD500 and self.audio:
            c.r[AX], c.r[BX], c.r[DI], c.s[ES] = 0xD5FF, 0x1234 if self.audio == "other" else 0x3357, 0x0BAD, 0x0BAD
        if ah == 0xD4 and self.d4 and al == 0:
            if self.d4 == "other":
                c.r[AX] = c.r[AX] & 0xFF00 | 0xFF
                c.r[BX] = 0x1234
            else:
                c.r[AX] = c.r[AX] & 0xFF00 | 0xFF
                c.r[BX] = 0x3357
                if self.d4 == "face":
                    c.r[CX] = WA
                c.s[ES], c.r[DI] = BLK if self.d4 in ("driver", "usbwin", "nomagic") else 0x5000, 0
        elif ah in self.ids and al == 0:
            a, b, cx, dx, sig, major = self.ids[ah]
            c.r[AX] = c.r[AX] & 0xFF00 | a
            c.r[BX], c.r[CX], c.r[DX] = b, cx, dx
            pb = DSEG * 16 + PB_OFF
            c.m[pb:pb + 20] = sig + struct.pack("<HHBBHHH", major << 8 | 4, 20, ah, 0, 20, 1, DSEG) + b"\0" * 4
            c.s[ES], c.r[DI] = DSEG, PB_OFF
        elif ah == DRV_ID and al == 1 and DRV_ID in self.ids:
            self.call()
        c.iret()

    def call(self):
        c = self.c
        q = c.lin(ES, c.r[BX])
        fn, = struct.unpack_from("<H", c.m, q)
        a0, a1, a2, buflen, retlen, buf, rsv = struct.unpack_from("<7L", c.m, q + 4)
        self.calls.append((fn, q, c.s[SS], c.r[SP], bytes(c.m[q:q + 32])))
        if self.nested is not None:
            n, self.nested = self.nested, None
            self.nested_out = call2f(self, *n, keep=True, sp=0x0600)
        if fn in self.untouched:
            c.r[AX] = 5
            if self.clobber:
                for i in (BX, CX, DX, SI, DI, BP):
                    c.r[i] = 0xDEAD
                c.s[DS] = c.s[ES] = 0xBEEF
            return
        st = self.status.get(fn, 0)
        rl = self.retlen.get(fn, 0)
        b = (buf >> 16) * 16 + (buf & 0xFFFF)
        if st == 0:
            if fn == 0x0001:
                info = bytearray(INFO_BYTES)
                struct.pack_into("<HBB", info, 0, 0x0004, 0, self.first)
                info[56:88] = BUILD
                info[88:96] = bytes([2, 1, 5, 3, len(self.units), 1, 2, 0])
                struct.pack_into("<LL", info, 96, 0x12345678, 0x9ABCDEF0)
                info[104] = 2
                n = min(buflen, self.info_bytes)
                c.m[b:b + n] = info[:n]
                rl = n
            elif fn == 0x0022 and self.overlong:
                rl = 25 * UNIT_BYTES | self.first << 16
            elif fn == 0x0022:
                n = len(self.units) * UNIT_BYTES
                if buflen < n:
                    st = 4
                else:
                    for i, (t, s) in enumerate(self.units):
                        u = bytearray(UNIT_BYTES)
                        u[0], u[1], u[2], u[3] = t, s, i, i + 1
                        u[53:64] = b"LABEL%06d" % i
                        c.m[b + i * UNIT_BYTES:b + (i + 1) * UNIT_BYTES] = u
                    rl = n | self.first << 16
            elif fn == 0x0040 and a0 == 4:
                if a1 != 0xFFFFFFFF:
                    self.level = a1
                rl = self.level
        struct.pack_into("<H", c.m, q + 2, st)
        struct.pack_into("<L", c.m, q + 20, rl)
        c.r[AX] = st
        if self.clobber:
            for i in (BX, CX, DX, SI, DI, BP):
                c.r[i] = 0xDEAD
            c.s[DS] = c.s[ES] = 0xBEEF

    # ---- the program
    def load(self):
        c = self.c
        c.s[CS] = c.s[DS] = c.s[ES] = c.s[SS] = PSP
        c.r[SP] = 0xFFFE
        c.push(0)
        c.steps = 0
        r = c.run(0x100, PSP)
        if r != BACK or c.s[CS] != 0xF000:
            raise Bad("the loading did not end at DOS: %r" % r)
        return self.end


def call2f(mc, ax, bx=0x1111, cx=0x2222, dx=0x3333, es=CALLER, keep=False, sp=CSP, df=False):
    """INT 2Fh from a caller at CALLER:CSP with its registers; the registers back"""
    c = mc.c
    saved = (list(c.r), list(c.s), c.ip, c.f) if keep else None
    c.r[AX], c.r[BX], c.r[CX], c.r[DX] = ax, bx, cx, dx
    c.r[SI], c.r[DI], c.r[BP] = 0x4444, 0x5555, 0x6666
    c.s[DS], c.s[ES], c.s[SS] = 0x7777, es, CALLER
    c.r[SP] = sp
    c.s[CS], c.ip = 0xF000, BACK
    c.f = 2 | IF | (DF if df else 0)
    if not keep:
        c.steps = 0
    c.interrupt(0x2F)
    while True:
        if c.s[CS] == 0xF000:
            if c.ip == BACK:
                break
            if c.ip not in c.hook:
                raise Bad("a jump to F000:%04X" % c.ip)
            c.hook[c.ip]()
            continue
        if c.steps > 200000:
            raise Bad("no end")
        c.step()
    res = dict(ax=c.r[AX], bx=c.r[BX], cx=c.r[CX], dx=c.r[DX], si=c.r[SI], di=c.r[DI], bp=c.r[BP],
               ds=c.s[DS], es=c.s[ES], ss=c.s[SS], sp=c.r[SP], f=c.f)
    if keep:
        c.r[:], c.s[:], c.ip, c.f = saved[0], saved[1], saved[2], saved[3]
    return res


class Test:
    def __init__(self, com, first=False):
        self.com = com
        self.first = first
        self.checks = 0
        self.fails = []
        # the resident part's end: the stack's top, as `mov sp, stack_top` after push cs, pop ss has it
        k = com.index(b"\x0E\x17\xBC")
        self.top = com[k + 3] | com[k + 4] << 8
        # the shadow follows the stack on a paragraph, last of the resident part
        self.res = ((self.top + 15) & ~15) + 2048
        self.init = 0x103 + struct.unpack_from("<h", com, 1)[0] if com[0] == 0xE9 else 0x102 + struct.unpack_from("<b", com, 1)[0]

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def run(self):
        for f in (self.windows, self.refusals, self.reuse, self.loading, self.answer, self.info, self.passed, self.unused, self.levels,
                  self.others, self.generic, self.within, self.kept, self.direction, self.busy, self.edges):
            try:
                f()
            except First:
                return
            except (Bad, Stop, IndexError, ValueError, KeyError, struct.error) as e:
                self.fails.append("%s: stopped: %r" % (f.__name__, e))
                if self.first:
                    return

    def loaded(self, **kw):
        m = Machine(self.com, **kw)
        end = m.load()
        self.chk(end is not None and end[0] == 0x31, "loaded: kept resident (%r, %r)" % (end, m.out))
        return m

    # -- the refusals at loading
    def refusals(self):
        for d4, code, word in (("winusb", 1, b"D4h"), ("other", 1, b"D4h"), ("face", 3, b"already")):
            m = Machine(self.com, d4=d4)
            end = m.load()
            self.chk(end is not None and end[:2] == (0x4C, code), "%s on D4h: exit %r, want %d" % (d4, end, code))
            self.chk(word in m.out, "%s on D4h: the message %r" % (d4, m.out))
            self.chk(m.c.lw(0x2F * 4 + 2) == 0xF000, "%s on D4h: INT 2Fh hooked" % d4)
            self.chk(not m.freed, "%s on D4h: the environment freed" % d4)
            self.chk(m.asked and m.asked[0] == (0xD400, 0, 0), "%s on D4h: asked with BX and CX 0: %r" % (d4, m.asked[:1]))
        cases = (
            ("no driver", {}),
            ("another major in DH", {DRV_ID: (0xFF, 0x4452, 0x5543, 0x0104, b"RDCB", 0)}),
            ("another signature", {DRV_ID: (0xFF, 0x4452, 0x5543, 0x0004, b"RDCX", 0)}),
            ("another major in the block", {DRV_ID: (0xFF, 0x4452, 0x5543, 0x0004, b"RDCB", 1)}),
            ("CU not answered", {DRV_ID: (0xFF, 0x4452, 0x0000, 0x0004, b"RDCB", 0)}),
            ("AL not FFh", {DRV_ID: (0x01, 0x4452, 0x5543, 0x0004, b"RDCB", 0)}),
        )
        for what, ids in cases:
            m = Machine(self.com, ids=ids)
            end = m.load()
            self.chk(end is not None and end[:2] == (0x4C, 2), "%s: exit %r, want 2" % (what, end))
            self.chk(b"RDCUDOS.SYS" in m.out, "%s: the message %r" % (what, m.out))
            self.chk(m.c.lw(0x2F * 4 + 2) == 0xF000, "%s: INT 2Fh hooked" % what)
            asked = [a >> 8 for a, b, cx in m.asked[1:] if a & 0xFF == 0]
            self.chk(asked == list(range(0xC0, 0x100)), "%s: the ids asked %r" % (what, asked[:4]))
            self.chk(all(b == 0 and cx == 0 for a, b, cx in m.asked), "%s: an id asked with BX or CX set" % what)

    # -- the loading: the scan, the vector, the environment, the size kept
    def loading(self):
        ids = {0xC1: (0xFF, 0x1234, 0x5678, 0, b"RDCB", 0),
               0xC2: (0xFF, 0x4452, 0x5543, 0x0104, b"RDCB", 1),
               DRV_ID: (0xFF, 0x4452, 0x5543, 0x0004, b"RDCB", 0),
               0xC4: (0xFF, 0x4452, 0x5543, 0x0004, b"RDCB", 0)}
        m = self.loaded(ids=ids)
        c = m.c
        self.chk(m.end[1] == 0, "loaded: exit code %d" % m.end[1])
        want = (self.res + 15) >> 4
        self.chk(m.end[2] == want, "loaded: %d paragraphs kept, want %d (the stack's top %04X)" % (m.end[2], want, self.top))
        self.chk(self.init >= self.top, "the transient part (%04X) before the resident end (%04X)" % (self.init, self.top))
        self.chk(m.freed == [ENV], "loaded: the environment freed: %r" % m.freed)
        self.chk(c.lw(PSP * 16 + 0x2C) == 0, "loaded: the PSP's environment word not 0")
        self.chk(c.lw(0x2F * 4 + 2) == PSP, "loaded: INT 2Fh not this program's")
        self.chk(b"RDCUWAPI" in m.out and b"not loaded" not in m.out, "loaded: the message %r" % m.out)
        asked = [a >> 8 for a, b, cx in m.asked[1:] if a & 0xFF == 0]
        self.chk(asked == [0xC0, 0xC1, 0xC2, DRV_ID], "loaded: the scan %r" % asked)
        self.chk([x[0] for x in m.calls] == [0x0022], "loaded: the units asked at loading: %r" % [x[0] for x in m.calls])
        # another id reached through the chain, the registers as they came
        r = call2f(m, 0x1100, 0x0101, 0x0202, 0x0303)
        self.chk(m.asked[-1] == (0x1100, 0x0101, 0x0202), "another id: not passed down the chain: %r" % (m.asked[-1],))
        self.chk((r["ax"], r["bx"], r["cx"], r["dx"], r["sp"], r["ss"]) == (0x1100, 0x0101, 0x0202, 0x0303, CSP, CALLER),
                 "another id: registers %r" % r)

    # -- the driver's own D4h answer (record 0035, section 14.7): its block becomes the shadow
    def reuse(self):
        own = self.loaded()
        m = self.loaded(d4="driver")
        self.chk(m.end[2] + 128 == own.end[2], "the reused block: %r paragraphs kept, %r with its own shadow"
                 % (m.end[2], own.end[2]))
        r = call2f(m, 0xD400, 0, 0)
        self.chk((r["ax"] & 0xFF, r["bx"], r["cx"], r["es"], r["di"]) == (0xFF, 0x3357, WA, BLK, 0),
                 "the reused block's answer %r" % r)
        sh = self.shadow(m, r)
        self.chk(tuple(sh[16:20]) == (3, 3, 1, 2), "the reused block's units %r" % (tuple(sh[16:20]),))
        self.chk(struct.unpack_from("<HH", sh, 34) == (DSEG, 0xD4) and sh[344:352] == b"\xff" * 8,
                 "the reused block's header %r" % sh[34:38])
        blk = bytes(m.c.m[BLK * 16 + 2272:BLK * 16 + 2304])
        self.chk(blk == b"WBRG" + bytes(28), "the bridge's part of the block touched %r" % blk)
        q = self.req(m, 0x0020, at=0x0100)
        call2f(m, 0xD401, 0x0100, sp=0x0300)
        fn, _, ss, sp, _ = m.calls[-1]
        self.chk(ss == PSP and self.top - 1024 <= sp < self.top,
                 "the driver called on the caller's stack %04X:%04X" % (ss, sp))
        for d4 in ("usbwin", "nomagic"):
            m = Machine(self.com, d4=d4)
            end = m.load()
            self.chk(end is not None and end[:2] == (0x4C, 1) and b"D4h" in m.out,
                     "%s block taken: %r %r" % (d4, end, m.out))
            self.chk(m.c.lw(0x2F * 4 + 2) == 0xF000, "%s block: INT 2Fh hooked" % d4)

    def shadow(self, m, r):
        return bytes(m.c.m[r["es"] * 16 + r["di"]:r["es"] * 16 + r["di"] + 2048])

    # -- the installation answer and the shadow block
    def windows(self):
        # whom 00h answers while Windows runs: none for Windows' own machine
        for dx, vm, answered, what in ((0, 1, False, "Windows' own machine"), (0, 2, True, "a DOS box"),
                                       (0, 0, True, "before Windows' machines run"),
                                       (1, 0, False, "standard mode")):
            m = self.loaded()
            call2f(m, 0x1605, 0x1111, 0, dx)
            m.vm = vm
            r = call2f(m, 0xD400, 0, 0)
            self.chk((r["ax"] & 0xFF == 0xFF and r["cx"] == WA) if answered else
                     (r["ax"], r["bx"], r["cx"], r["dx"], r["es"], r["di"]) == (0xD400, 0, 0, 0x3333, CALLER, 0x5555),
                     "00h while Windows runs, %s: %r" % (what, r))
            call2f(m, 0x1606, 0x1111, 0, dx)
            m.vm = 1
            r = call2f(m, 0xD400, 0, 0)
            self.chk(r["cx"] == WA, "00h after Windows: %r" % r)
        for dx, vm in ((0, 1), (1, 0)):
            m = self.loaded()
            m.audio, m.vm = False, vm
            call2f(m, 0x1605, 0x1111, 0, dx)
            r = call2f(m, 0xD400, 0, 0)
            self.chk(r["cx"] == WA and r["es"] == PSP, "00h while Windows runs without WINAUDIO, DX %d: %r" % (dx, r))
        m = self.loaded()
        m.audio, m.vm = "other", 1
        call2f(m, 0x1605, 0x1111, 0, 0)
        self.chk(call2f(m, 0xD400, 0, 0)["cx"] == WA, "00h where another program answers D500h")
        m = self.loaded()
        call2f(m, 0x1605, 0x1111, 1, 0)      # refused by another program
        m.vm = 1
        self.chk(call2f(m, 0xD400, 0, 0)["cx"] == WA, "00h after a refused start of Windows")

    def answer(self):
        m = self.loaded()
        n0 = len(m.calls)
        r = call2f(m, 0xD400, 0, 0)
        self.chk(r["ax"] & 0xFF == 0xFF and r["bx"] == 0x3357 and r["cx"] == WA,
                 "00h: AL %02X BX %04X CX %04X" % (r["ax"] & 0xFF, r["bx"], r["cx"]))
        self.chk(r["ax"] >> 8 == 0xD4, "00h: AH %02X" % (r["ax"] >> 8))
        self.chk(r["es"] == PSP, "00h: ES %04X" % r["es"])
        self.chk((r["dx"], r["si"], r["bp"], r["ds"], r["ss"], r["sp"]) == (0x3333, 0x4444, 0x6666, 0x7777, CALLER, CSP),
                 "00h: registers not kept %r" % r)
        sh = self.shadow(m, r)
        magic, ver, size = struct.unpack_from("<LHH", sh, 0)
        self.chk((magic, ver, size) == (0x42433357, 0x0120, 2048), "the shadow's header %08X %04X %d" % (magic, ver, size))
        self.chk(struct.unpack_from("<L", sh, 12)[0] == 0x000A, "the shadow's flags %r" % sh[12:16])
        self.chk(struct.unpack_from("<HH", sh, 34) == (DSEG, 0xD4), "the shadow's segment and id %r" % (sh[34:38],))
        self.chk(sh[344:352] == b"\xff" * 8 and sh[328:344] == b"\0" * 16, "the shadow's controllers %r" % sh[328:352])
        self.chk(tuple(sh[16:20]) == (3, 3, 1, 2), "the shadow's units, first drive, fixed, slots %r" % (tuple(sh[16:20]),))
        for i in range(3):
            u = sh[448 + 64 * i:512 + 64 * i]
            self.chk(u[2] == i and u[53:64] == b"LABEL%06d" % i, "the shadow's unit %d" % i)
        fresh = m.calls[n0:]
        self.chk([x[0] for x in fresh] == [0x0022], "00h: the units asked %r" % [x[0] for x in fresh])
        if fresh:
            fn, q, ss, sp, blk = fresh[0]
            self.chk(ss == PSP and self.top - 1024 <= sp < self.top, "00h: the driver called on SS:SP %04X:%04X" % (ss, sp))
            buflen, = struct.unpack_from("<L", blk, 16)
            self.chk(buflen == 24 * 64, "00h: the units' buffer %d" % buflen)
        # the units change, and the call fails: none
        m.units = [(2, 0x01)]
        m.first = 5
        sh = self.shadow(m, call2f(m, 0xD400, 0, 0))
        self.chk(tuple(sh[16:20]) == (1, 5, 0, 1), "one unit: %r" % (tuple(sh[16:20]),))
        m.status[0x0022] = 7
        sh = self.shadow(m, call2f(m, 0xD400, 0, 0))
        self.chk(tuple(sh[16:20]) == (0, 5, 0, 0), "the units' call refused: %r" % (tuple(sh[16:20]),))
        del m.status[0x0022]
        m.units = [(1, 1)] * 25
        sh = self.shadow(m, call2f(m, 0xD400, 0, 0))
        self.chk(sh[16] == 0, "25 units, the buffer short: %d" % sh[16])
        m.overlong = True
        sh = self.shadow(m, call2f(m, 0xD400, 0, 0))
        self.chk(sh[16] == 24, "a retlen of 25 units: %d" % sh[16])

    def req(self, m, fn, a0=0, a1=0, a2=0, buflen=0, buf=None, at=0x0100, seg=CALLER, bseg=CALLER):
        q = seg * 16 + at
        b = 0 if buf is None else bseg << 16 | buf
        m.c.m[q:q + 32] = struct.pack("<HH7L", fn, 0xEEEE, a0, a1, a2, buflen, 0xCCCCCCCC, b, 0)
        return q

    def call(self, m, fn, df=False, **kw):
        q = self.req(m, fn, **kw)
        r = call2f(m, 0xD401, kw.get("at", 0x0100), es=kw.get("seg", CALLER), df=df)
        st, = struct.unpack_from("<H", m.c.m, q + 2)
        rl, = struct.unpack_from("<L", m.c.m, q + 20)
        return r, st, rl, q

    # -- WINF_INFO
    def info(self):
        m = self.loaded()
        b = CALLER * 16 + 0x0400
        m.c.m[b:b + 80] = b"\xAA" * 80
        n0 = len(m.calls)
        r, st, rl, q = self.call(m, 0x0001, buflen=64, buf=0x0400)
        self.chk(st == 0 and r["ax"] == 0 and rl == 56, "INFO: status %d AX %04X retlen %d" % (st, r["ax"], rl))
        w = bytes(m.c.m[b:b + 64])
        ver, mode, flags = struct.unpack_from("<HHL", w, 0)
        self.chk((ver, mode, flags) == (0x0120, 1, 5), "INFO: version %04X mode %d flags %X" % (ver, mode, flags))
        self.chk(tuple(w[8:16]) == (3, 3, 3, 2, 5, 2, 0, 0), "INFO: the counts %r" % (tuple(w[8:16]),))
        self.chk(struct.unpack_from("<LL", w, 16) == (0x12345678, 0x9ABCDEF0), "INFO: the pool and the time")
        self.chk(w[24:55] == BUILD[:31] and w[55] == 0, "INFO: the build %r" % w[24:56])
        self.chk(w[56:64] == b"\xAA" * 8, "INFO: past 56 bytes written")
        mine = m.calls[n0]
        fn, q2, ss, sp, blk = mine
        _, _, _, _, _, buflen, _, buf, _ = struct.unpack("<HH7L", blk[:32])
        self.chk(fn == 1 and buflen == 108 and buf >> 16 == PSP and q2 != q, "INFO: the driver's own call %r" % (blk,))
        for bl, bf in ((55, 0x0400), (100, None)):
            m.c.m[b:b + 80] = b"\xAA" * 80
            r, st, rl, q = self.call(m, 0x0001, buflen=bl, buf=bf)
            self.chk(st == 4 and r["ax"] == 4 and rl == 0, "INFO buflen %d buf %r: status %d retlen %d" % (bl, bf, st, rl))
            self.chk(bytes(m.c.m[b:b + 80]) == b"\xAA" * 80, "INFO buflen %d: written" % bl)
        r, st, rl, q = self.call(m, 0x0001, buflen=56, buf=0x0400)
        self.chk(st == 0 and rl == 56, "INFO buflen 56: status %d" % st)
        m.status[0x0001] = 7
        r, st, rl, q = self.call(m, 0x0001, buflen=64, buf=0x0400)
        self.chk(st == 6 and r["ax"] == 6 and rl == 0, "INFO refused: status %d AX %d retlen %d" % (st, r["ax"], rl))
        del m.status[0x0001]
        m.info_bytes = 104
        r, st, rl, q = self.call(m, 0x0001, buflen=64, buf=0x0400)
        self.chk(st == 0 and m.c.m[b + 13] == 0, "INFO of interface 0.1: the CD drives %d" % m.c.m[b + 13])

    # -- the calls passed as they are, the statuses, the refresh
    def passed(self):
        m = self.loaded()
        di = call2f(m, 0xD400, 0, 0)["di"]
        n0 = len(m.calls)
        r, st, rl, q = self.call(m, 0x0022, buflen=4096, buf=0x0400)
        self.chk(st == 0 and rl == 3 * 64, "UNITS: status %d retlen %08X" % (st, rl))
        self.chk(m.calls[n0][1] == q, "UNITS: not the caller's block")
        for fn, drv_st, want in ((0x0020, 0, 0), (0x0020, 2, 2), (0x0020, 5, 5), (0x0011, 7, 6), (0x0012, 8, 3),
                                 (0x0012, 9, 3), (0x0012, 10, 3), (0x0012, 11, 3), (0x0012, 12, 3),
                                 (0x0012, 13, 3), (0x0012, 14, 3), (0x0030, 1, 1), (0x0041, 3, 3), (0x0024, 1, 1)):
            m.status[fn] = drv_st
            m.retlen[fn] = 0x00012345
            n0 = len(m.calls)
            r, st, rl, q = self.call(m, fn, a0=7, a1=8, a2=9, buflen=512, buf=0x0400)
            self.chk(st == want and r["ax"] == want, "%04X driver %d: status %d AX %d, want %d" % (fn, drv_st, st, r["ax"], want))
            first = m.calls[n0] if len(m.calls) > n0 else None
            self.chk(first is not None and first[1] == q, "%04X: not the caller's block" % fn)
            if first:
                self.chk(first[4][:4] == struct.pack("<HH", fn, 0xEEEE) and first[4][4:16] == struct.pack("<3L", *given(fn, 7, 8, 9)),
                         "%04X: the block changed before the driver %r" % (fn, first[4]))
            self.chk(rl == (0 if drv_st == 5 else 0x00012345), "%04X: retlen %08X" % (fn, rl))
            self.chk([x[0] for x in m.calls[n0 + 1:]] == [0x0022], "%04X: the shadow's refresh %r" % (fn, [x[0] for x in m.calls[n0:]]))
            del m.status[fn]
        for fn in (0x0021, 0x0023):
            n0 = len(m.calls)
            self.call(m, fn, a0=0, a1=0, a2=1, buflen=512, buf=0x0400)
            self.chk([x[0] for x in m.calls[n0:]] == [fn], "%04X: a call beside the caller's %r" % (fn, [x[0] for x in m.calls[n0:]]))
        m.units = [(1, 1)]
        self.call(m, 0x0020, buflen=512, buf=0x0400)
        sh = self.shadow(m, dict(es=PSP, di=di))
        self.chk(sh[16] == 1, "the shadow after a call: %d units" % sh[16])

    def generic(self):
        m = self.loaded()
        sentinels = b"\xA5" * 32
        target = CALLER * 16 + 0x0400
        m.c.m[target:target + len(sentinels)] = sentinels
        for fn in list(range(0x0070, 0x0090)) + list(range(0x00A0, 0x00B0)):
            n0 = len(m.calls)
            q = self.req(m, fn, a0=7, a1=8, a2=9, buflen=32, buf=0x0400)
            request = struct.pack("<HH7L", fn, 1, 7, 8, 9, 32, 0, CALLER << 16 | 0x0400, 0)
            r = call2f(m, 0xD401, 0x0100)
            forwarded = [call[0] for call in m.calls[n0:] if call[0] == fn]
            self.chk(not forwarded, "%04X: forwarded %r" % (fn, forwarded))
            unrelated = [call[0] for call in m.calls[n0:] if call[0] != fn]
            self.chk(not unrelated, "%04X: unrelated calls forwarded %r" % (fn, unrelated))
            self.chk(r["ax"] == 1 and bytes(m.c.m[q:q + 32]) == request,
                     "%04X: WINE_BADFN in AX and status, only retlen cleared" % fn)
            self.chk(bytes(m.c.m[target:target + len(sentinels)]) == sentinels,
                     "%04X: payload untouched" % fn)
        for fn in (0x006F, 0x0090, 0x009F, 0x00B0):
            n0 = len(m.calls)
            self.call(m, fn)
            self.chk(len(m.calls) > n0 and m.calls[n0][0] == fn, "%04X: adjacent code forwarded" % fn)

        for fn in (0x0070, 0x0080, 0x0082, 0x0083, 0x00AF):
            q = self.req(m, fn, at=0x0200)
            m.nested = (0xD401, 0x0200)
            n0 = len(m.calls)
            self.call(m, 0x0020)
            reply = m.nested_out
            self.chk(reply is not None and reply["ax"] == 1 and
                     struct.unpack_from("<H", m.c.m, q + 2)[0] == 1 and
                     struct.unpack_from("<L", m.c.m, q + 20)[0] == 0,
                     "%04X: nested generic call refused with WINE_BADFN" % fn)
            self.chk(all(x[1] != q for x in m.calls[n0:]), "%04X: nested call forwarded" % fn)

    # -- what a WINUSB program leaves in the arguments its function does not take
    def unused(self):
        m = self.loaded()
        junk = (0x11112222, 0x33334444, 0x55556666)
        for fn in sorted(READ) + [0x24, 0x0131]:
            if fn == 0x01:
                continue                    # WINF_INFO is this program's own call
            q = self.req(m, fn, *junk, buflen=64, buf=0x0400)
            m.c.m[q + 28:q + 32] = struct.pack("<L", 0x77778888)
            before = bytes(m.c.m[q:q + 32])
            n0 = len(m.calls)
            call2f(m, 0xD401, 0x0100)
            mine = [x for x in m.calls[n0:] if x[0] == fn]
            want = list(given(fn, *junk)) + [0 if fn in READ else 0x77778888]
            got = list(struct.unpack_from("<3L", mine[0][4], 4)) + [struct.unpack_from("<L", mine[0][4], 28)[0]] if mine else None
            self.chk(got == want, "%04X: the driver given %r, want %r" % (fn, got, want))
            after = bytes(m.c.m[q:q + 32])
            self.chk(after[4:20] == before[4:20] and after[28:] == before[28:], "%04X: the caller's arguments changed" % fn)
        n0 = len(m.calls)
        q = self.req(m, 0x0040, a0=4, a1=1, a2=0x55556666)
        m.c.m[q + 28:q + 32] = struct.pack("<L", 0x77778888)
        call2f(m, 0xD401, 0x0100)
        blk = m.calls[n0][4]
        self.chk(blk[12:16] == b"\0" * 4 and blk[28:32] == b"\0" * 4, "SETOPT 4: arg2 or rsv given to the driver")
        # a bad argument of the sound and option calls is WINUSB's bad function still
        for fn, want in ((0x0040, 1), (0x0051, 1), (0x0052, 1), (0x0054, 1), (0x0056, 1), (0x0058, 1),
                         (0x0030, 1), (0x0012, 3), (0x0064, 3), (0x0090, 3)):
            m.status[fn] = 9
            r, st, rl, q = self.call(m, fn, a0=5, a1=1)
            self.chk(st == want and r["ax"] == want, "%04X BADARG: status %d AX %d, want %d" % (fn, st, r["ax"], want))
            del m.status[fn]

    # -- WINF_SETOPT 4: the levels
    def levels(self):
        m = self.loaded()
        for give, want in ((0, 1), (1, 2), (2, 3), (3, 4), (7, 4), (0x10000, 4), (0x80000000, 4), (0xFFFFFFFE, 4)):
            m.level = 2
            n0 = len(m.calls)
            r, st, rl, q = self.call(m, 0x0040, a0=4, a1=give)
            got = struct.unpack_from("<L", m.calls[n0][4], 8)[0] if len(m.calls) > n0 else None
            self.chk(got == want, "SETOPT 4 %X: the driver given %r, want %d" % (give, got, want))
            self.chk(st == 0 and rl == want - 1, "SETOPT 4 %X: status %d retlen %d" % (give, st, rl))
            self.chk(struct.unpack_from("<L", m.c.m, q + 8)[0] == give, "SETOPT 4 %X: the caller's arg1 changed" % give)
            self.chk(m.calls[n0][1] != q if len(m.calls) > n0 else False, "SETOPT 4: the caller's block given")
        m.level = 3
        n0 = len(m.calls)
        r, st, rl, q = self.call(m, 0x0040, a0=4, a1=0xFFFFFFFF)
        got = struct.unpack_from("<L", m.calls[n0][4], 8)[0]
        self.chk(got == 0xFFFFFFFF and m.level == 3 and rl == 2 and st == 0, "SETOPT 4 asked: %X level %d retlen %d" % (got, m.level, rl))
        m.status[0x0040] = 7
        r, st, rl, q = self.call(m, 0x0040, a0=4, a1=1)
        self.chk(st == 6 and rl == 0 and r["ax"] == 6, "SETOPT 4 refused: status %d retlen %d" % (st, rl))
        del m.status[0x0040]
        n0 = len(m.calls)
        m.retlen[0x0040] = 150
        r, st, rl, q = self.call(m, 0x0040, a0=5, a1=150)
        self.chk(m.calls[n0][1] == q and rl == 150, "SETOPT 5: not passed as it is (retlen %d)" % rl)
        n0 = len(m.calls)
        r, st, rl, q = self.call(m, 0x0040, a0=0x10004, a1=1)
        self.chk(m.calls[n0][1] == q, "SETOPT 10004h: not passed as it is")

    # -- the other functions
    def others(self):
        m = self.loaded()
        for al in (0x02, 0x03, 0x04, 0x80, 0xFF):
            n0, a0 = len(m.calls), len(m.asked)
            r = call2f(m, 0xD400 | al, 0x0101, 0x0202, 0x0303)
            self.chk(r["ax"] == 0xFFFF and (r["bx"], r["cx"], r["dx"], r["es"]) == (0x0101, 0x0202, 0x0303, CALLER),
                     "D4h AL %02X: %r" % (al, r))
            self.chk(len(m.calls) == n0 and len(m.asked) == a0, "D4h AL %02X: a call made" % al)

    # -- a call within a call
    def within(self):
        m = self.loaded()
        q2 = self.req(m, 0x0020, buflen=512, buf=0x0600, at=0x0200)
        m.nested = (0xD401, 0x0200)
        n0 = len(m.calls)
        r, st, rl, q = self.call(m, 0x0020, buflen=512, buf=0x0400)
        o = m.nested_out
        self.chk(o is not None and o["ax"] == 5, "within a call: AX %r" % (o and o["ax"]))
        self.chk(struct.unpack_from("<H", m.c.m, q2 + 2)[0] == 5, "within a call: the inner status")
        self.chk(all(x[1] != q2 for x in m.calls[n0:]), "within a call: the inner call reached the driver")
        self.chk(st == 0, "within a call: the outer status %d" % st)
        m.nested = (0xD400, 0, 0)
        n0 = len(m.calls)
        self.call(m, 0x0020, buflen=512, buf=0x0400)
        o = m.nested_out
        self.chk(o is not None and o["ax"] & 0xFF == 0xFF and o["bx"] == 0x3357 and o["es"] == PSP,
                 "00h within a call: %r" % o)
        self.chk([x[0] for x in m.calls[n0:]] == [0x0020, 0x0022], "00h within a call: %r" % [x[0] for x in m.calls[n0:]])
        # within a call, a request across a segment's end and in the HMA: the busy status at the
        # block's own address, nothing at the wrapped one, every register but AX kept, no more
        # than five words of the caller's stack below the interrupt's frame
        c = m.c
        for seg, at in ((CALLER, 0xFFFE), (0xFFFF, 0x7FF0)):
            q3 = self.req(m, 0x0020, buflen=512, buf=0x0400, at=at, seg=seg)
            wrap = seg * 16
            c.m[wrap:wrap + 0x10] = b"\x5A" * 0x10
            lo, hi = CALLER * 16 + 0x0600 - 0x100, CALLER * 16 + 0x0600 - 6 - 10
            c.m[lo:hi] = b"\x5A" * (hi - lo)
            m.nested = (0xD401, at, 0x2222, 0x3333, seg)
            self.call(m, 0x0020, buflen=512, buf=0x0400)
            o = m.nested_out
            self.chk(struct.unpack_from("<H", c.m, q3 + 2)[0] == 5, "within a call at %04X:%04X: the status" % (seg, at))
            self.chk(bytes(c.m[wrap:wrap + 0x10]) == b"\x5A" * 0x10, "within a call at %04X:%04X: written at the wrap" % (seg, at))
            self.chk(o is not None and (o["ax"], o["bx"], o["cx"], o["dx"], o["si"], o["di"], o["bp"], o["ds"], o["es"], o["ss"], o["sp"]) ==
                     (5, at, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777, seg, CALLER, 0x0600) and o["f"] & IF,
                     "within a call at %04X:%04X: registers %r" % (seg, at, o))
            self.chk(bytes(c.m[lo:hi]) == b"\x5A" * (hi - lo), "within a call at %04X:%04X: the caller's stack past five words" % (seg, at))
        # and after it, a call again
        r, st, rl, q = self.call(m, 0x0020, buflen=512, buf=0x0400)
        self.chk(st == 0, "after a call within a call: status %d" % st)

    # -- every register and the caller's stack
    def kept(self):
        m = self.loaded()
        c = m.c
        # below the interrupt's frame, the one word of PUSH CS before POP SS, and no more
        lo, hi = CALLER * 16 + CSP - 0x200, CALLER * 16 + CSP - 8
        for fn in (0x0001, 0x0020, 0x0022, 0x0040):
            c.m[lo:hi] = b"\x5A" * (hi - lo)
            n0 = len(m.calls)
            r, st, rl, q = self.call(m, fn, a0=4, a1=1, buflen=512, buf=0x0400)
            self.chk((r["bx"], r["cx"], r["dx"], r["si"], r["di"], r["bp"], r["ds"], r["es"]) ==
                     (0x0100, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777, CALLER), "%04X: registers %r" % (fn, r))
            self.chk(r["ss"] == CALLER and r["sp"] == CSP, "%04X: SS:SP %04X:%04X" % (fn, r["ss"], r["sp"]))
            self.chk(r["f"] & IF, "%04X: the caller's IF" % fn)
            self.chk(bytes(c.m[lo:hi]) == b"\x5A" * (hi - lo), "%04X: the caller's stack written" % fn)
            for x in m.calls[n0:]:
                self.chk(x[2] == PSP and self.top - 1024 <= x[3] < self.top, "%04X: the driver called on %04X:%04X" % (fn, x[2], x[3]))


    # -- the caller's DF set: nothing written backwards, DF given back
    def direction(self):
        m = self.loaded()
        c = m.c
        # the code from the first stack switch to the request block (the stack and the buffers
        # before it): as the file has it
        code = self.com.index(b"\x0E\x17\xBC")
        end = self.top - 0x100 - 1024 - 156 - 1
        res = self.com[code:end]
        r = call2f(m, 0xD400, 0, 0, df=True)
        self.chk(r["f"] & DF, "00h with DF: DF not given back")
        self.chk(bytes(c.m[PSP * 16 + 0x100 + code:PSP * 16 + 0x100 + end]) == res, "00h with DF: the code written")
        for fn in (0x0001, 0x0020, 0x0040):
            r, st, rl, q = self.call(m, fn, df=True, a0=4, a1=1, buflen=64, buf=0x0400)
            self.chk(r["f"] & DF and st == 0, "%04X with DF: DF %r status %d" % (fn, bool(r["f"] & DF), st))
            self.chk(bytes(c.m[PSP * 16 + 0x100 + code:PSP * 16 + 0x100 + end]) == res, "%04X with DF: the code written" % fn)

    # -- the driver's busy answer, AX alone and the block untouched
    def busy(self):
        m = self.loaded()
        for fn in (0x0020, 0x0022, 0x0040):
            m.untouched = {fn}
            r, st, rl, q = self.call(m, fn, a0=5, a1=1, buflen=512, buf=0x0400)
            self.chk(st == 5 and r["ax"] == 5 and rl == 0, "%04X busy: status %d AX %d retlen %08X" % (fn, st, r["ax"], rl))
        m.untouched = {0x0040}
        r, st, rl, q = self.call(m, 0x0040, a0=4, a1=1)
        self.chk(st == 5 and rl == 0, "SETOPT 4 busy: status %d retlen %08X" % (st, rl))
        m.untouched = {0x0001}
        b = CALLER * 16 + 0x0400
        m.c.m[b:b + 64] = b"\xAA" * 64
        r, st, rl, q = self.call(m, 0x0001, buflen=64, buf=0x0400)
        self.chk(st == 5 and rl == 0 and bytes(m.c.m[b:b + 64]) == b"\xAA" * 64, "INFO busy: status %d, written" % st)
        m.untouched = {0x0022}
        sh = self.shadow(m, call2f(m, 0xD400, 0, 0))
        self.chk(sh[16] == 0, "the units busy: %d units" % sh[16])
        m.untouched = set()

    # -- a request and a buffer across a segment's end, and in the HMA
    def edges(self):
        m = self.loaded()
        c = m.c
        bseg = 0x5000
        for fn, a0, a1 in ((0x0001, 0, 0), (0x0020, 0, 0), (0x0040, 4, 1), (0x0040, 5, 150)):
            for g in (CALLER * 16, bseg * 16):
                c.m[g:g + 0x40] = b"\x5A" * 0x40
            m.retlen[0x0040] = 150
            r, st, rl, q = self.call(m, fn, a0=a0, a1=a1, buflen=64, buf=0xFFE0, at=0xFFF0, bseg=bseg)
            self.chk(st == 0, "%04X at CALLER:FFF0: status %d" % (fn, st))
            for g in (CALLER * 16, bseg * 16):
                self.chk(bytes(c.m[g:g + 0x40]) == b"\x5A" * 0x40, "%04X at FFF0: written at %05X, past a segment's start" % (fn, g))
            if fn == 0x0001:
                w = bytes(c.m[bseg * 16 + 0xFFE0:bseg * 16 + 0xFFE0 + 56])
                self.chk(struct.unpack_from("<HH", w, 0) == (0x0120, 1) and w[24:55] == BUILD[:31],
                         "INFO across a segment's end: %r" % w[:8])
        for at in (0x0010, 0x7FF0):
            r, st, rl, q = self.call(m, 0x0001, buflen=64, buf=0x0100, at=at, seg=0xFFFF, bseg=0xFFFF)
            w = bytes(c.m[0xFFFF0 + 0x100:0xFFFF0 + 0x100 + 4])
            self.chk(st == 0 and rl == 56 and w == struct.pack("<HH", 0x0120, 1), "INFO in the HMA at FFFF:%04X: status %d %r" % (at, st, w))


# the arguments the driver reads of each function WINUSB has too (1 arg0, 2 arg1,
# 4 arg2; rdcuapi.c's args_read); it wants every other one and rsv 0
READ = {0x01: 0, 0x10: 0, 0x11: 1, 0x12: 1, 0x13: 0, 0x14: 0, 0x15: 0, 0x20: 0, 0x21: 7, 0x22: 0, 0x23: 0,
        0x25: 0, 0x30: 0, 0x40: 3, 0x41: 0, 0x42: 7, 0x50: 0, 0x51: 7, 0x52: 7, 0x53: 7, 0x54: 3, 0x56: 1,
        0x58: 3, 0x60: 0, 0x61: 1, 0x62: 3, 0x63: 1, 0x64: 3}


def given(fn, *args):
    return [a if READ.get(fn, 7) & (1 << i) else 0 for i, a in enumerate(args)]


def assemble(src, nasm, work, name):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".com")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write(src)
    subprocess.check_call([nasm, "-f", "bin", "-I" + INC + os.sep, "-o", out, asm])
    with open(out, "rb") as f:
        return f.read()


def alter(src, old, new, nth=None):
    n = src.count(old)
    assert n, old
    if nth is None:
        assert n == 1, (old, n)
        return src.replace(old, new)
    assert nth < n, (old, nth, n)
    bits = src.split(old)
    return old.join(bits[:nth + 1]) + new + old.join(bits[nth + 1:])


def altered(src):
    return [
        ("the System VM answered", alter(src, "        cmp bx, 1                       ; the System VM\n", "        cmp bx, 7\n")),
        ("DOS boxes not answered", alter(src, "        cmp bx, 1                       ; the System VM\n", "        cmp bx, bx\n")),
        ("standard mode answered", alter(src, "        je .audio\n        push ax\n", "        je .say\n        push ax\n")),
        ("another program's D500h answer taken", alter(src, "        cmp bx, WIN_ANSWER_BX\n.noaud:", ".noaud:")),
        ("ES not kept", alter(src, ".noaud: pop es\n        pop di\n", ".noaud: pop di\n        pop di\n")),
        ("WINAUDIO always taken for loaded", alter(src, "        cmp al, 0FFh\n        jne .noaud\n        cmp bx, WIN_ANSWER_BX\n", "        cmp al, al\n")),
        ("Windows' end not seen", alter(src, "        mov byte [cs:wwin], 0\n", "")),
        ("a refused start taken", alter(src, "        jnz .wret\n", "")),
        ("unused arguments given to the driver", alter(src, ".pass:  call hide                       ; the caller's block, without what the driver wants 0\n", ".pass:\n")),
        ("arguments not given back", alter(src, "        call unhide\n", "")),
        ("rsv given to the driver", alter(src, "        putaway RDCU_REQ_RSV, 12, 8\n", "")),
        ("SETOPT 4: arg2 given to the driver", alter(src, "        mov [rq+RDCU_REQ_ARG2], ax\n", "")),
        ("BADARG not mapped back", alter(src, "        je .badarg\n", "")),
        ("every BADARG a bad function", alter(src, "        cmp word [es:bx+RDCU_REQ_FN], 0030h\n        jb .io\n", "")),
        ("WINUSB generic calls forwarded", alter(src, "        cmp ax, 0070h\n        jb .pass\n", "        cmp ax, 0080h\n        jb .pass\n")),
        ("native serial calls forwarded", alter(src, "        cmp ax, 008Fh\n", "        cmp ax, 0083h\n        je .pass\n        cmp ax, 008Fh\n")),
        ("native generic calls forwarded", alter(src, "        cmp ax, RDCU_FN_USB_OPEN\n        jb .pass\n", "        jmp .pass\n")),
        ("native block ends before reserved functions", alter(src, "        cmp ax, RDCU_USB_RESERVED_LAST\n", "        cmp ax, RDCU_FN_USB_CANCEL\n")),
        ("nested generic call answers BUSY", alter(src, "        jc .busy_reply\n", "")),
        ("refusal can refresh the underlying driver", alter(src, "        jc .refused\n", "")),
        ("WINUSB on D4h not refused", alter(src, "        or al, al\n        jz .free\n", "        jmp .free\n")),
        ("the program again not told apart", alter(src, "        cmp cx, RDCU_WAPI_CX\n        jne .theirs\n", "")),
        ("the major in DH not checked", alter(src, "        cmp dh, RDCU_API_MAJOR\n        jne .next\n", "")),
        ("the signature not checked", alter(src, "        cmp word [es:di+RDCU_PB_SIG+2], 4243h\n        jne .next\n", "")),
        ("the environment kept", alter(src, "        mov ah, 49h\n        int 21h\n", "")),
        ("the stack's top not kept", alter(src, "        mov dx, (res_end - $$ + 100h + 15) >> 4", "        mov dx, (res_end - $$ + 100h - 16) >> 4")),
        ("no marker in CX", alter(src, "        mov cx, RDCU_WAPI_CX\n        les di, [cs:shp]\n", "        les di, [cs:shp]\n")),
        ("no refresh at 00h", alter(src, "        call refresh\n", "", 0)),
        ("the caller's stack used for a call", alter(src, "        mov sp, stack_top\n", "", 1)),
        ("no busy mark in a call", alter(src, ".c0:    mov byte [cs:busy], 1\n", ".c0:\n")),
        ("DS not kept across a call", alter(src, "        pop ds\n        pop bp\n        pop di\n        pop si\n        pop dx\n        pop cx\n        pop bx\n        mov ss",
                                            "        add sp, 2\n        pop bp\n        pop di\n        pop si\n        pop dx\n        pop cx\n        pop bx\n        mov ss")),
        ("UNITS' retlen as the driver gives it", alter(src, "        mov word [es:bx+RDCU_REQ_RETLEN+2], 0   ; the first drive", "        nop ; the first drive")),
        ("RDCU_E_AWAY given as it is", alter(src, "        jb .s1\n", "        jbe .s1\n")),
        ("RDCU_E_AWAY as WINE_BUSY", alter(src, ".away:  mov ax, RDCU_E_NOCORE", ".away:  mov ax, RDCU_E_BUSY")),
        ("RDCU_E_DENIED given as it is", alter(src, ".io:    mov ax, RDCU_E_IO\n        jmp .s0\n", ".io:    jmp .s1\n")),
        ("INFO: 56 bytes taken as short", alter(src, "        cmp word [es:bx+RDCU_REQ_BUFLEN], WI_BYTES\n        jb .put",
                                                "        cmp word [es:bx+RDCU_REQ_BUFLEN], WI_BYTES\n        jbe .put")),
        ("INFO: the build's 32nd byte copied", alter(src, "        mov cx, 31\n", "        mov cx, 32\n")),
        ("INFO: the counts' places", alter(src, "        mov al, [ib+RDCU_INFO_HCSERVED]", "        mov al, [ib+RDCU_INFO_HCLEFT]")),
        ("INFO: a buffer of 0 written", alter(src, "        jz .put                         ; no buffer\n", "")),
        ("INFO: the driver's fields not cleared", alter(src, "        rep stosw                       ; a field an earlier", "        nop ; a field an earlier")),
        ("SETOPT 4: the level as given", alter(src, "        inc ax\n", "")),
        ("SETOPT 4: retlen in the core's numbers", alter(src, "        sub cx, 1\n        sbb dx, 0\n", "")),
        ("SETOPT 4: asking sets", alter(src, "        cmp cx, 0FFFFh\n        je .ask\n", "")),
        ("SETOPT 4: a high word taken as small", alter(src, "        or dx, dx\n        jnz .top\n", "")),
        ("refresh after a read", alter(src, "        cmp ax, RDCU_FN_RAWREAD         ; the transfers: no call more than the caller's\n        je .x\n", "")),
        ("the slots not counted", alter(src, "        inc dh\n", "")),
        ("the units past 24 taken", alter(src, "        jbe .set\n        mov ax, WIN_MAXUNITS\n", "        jmp .set\n")),
        ("no CLD in refresh", alter(src, "        cld                             ; the caller's DF", "        nop ; the caller's DF")),
        ("the driver's AX not put into the block", alter(src, "        mov [es:bx+RDCU_REQ_STATUS], ax\n        cmp ax, RDCU_E_BUSY\n", "        cmp ax, RDCU_E_BUSY\n")),
        ("retlen kept on a busy answer", alter(src, "        jne .r\n        mov word [es:bx+RDCU_REQ_RETLEN], 0\n", "        jmp .r\n        mov word [es:bx+RDCU_REQ_RETLEN], 0\n")),
        ("the request not normalised", alter(src, "        call norm                       ; the block's address, so that no access wraps\n", "")),
        ("INFO's buffer not normalised", alter(src, "        call norm                       ; so that the 56 bytes do not wrap\n", "")),
        ("the request not normalised within a call", alter(src, "        mov ax, es\n        call norm\n        mov es, ax\n", "")),
        ("the HMA's offset wrong", alter(src, "        add bx, 10h\n        mov ax, 0FFFFh\n", "        mov ax, 0FFFFh\n")),
        ("the driver's segment not checked in its block", alter(src, "        cmp [es:di+CB_DRVSEG], ax\n        jne .taken\n", "")),
        ("the driver's magic not checked in its block", alter(src, "        cmp word [es:di+CB_MAGIC], WIN_MAGIC_LO\n        jne .taken\n", "")),
        ("the reused block keeps its own shadow", alter(src, "        mov byte [reuse], 1\n", "")),
        ("the shadow not the driver's block", alter(src, "        mov [shp], di\n        mov [shp+2], es\n", "")),
        ("function 03h passed to the driver", alter(src, "        cmp al, RDCU_AL_CALL\n        je .call\n",
                                                    "        cmp al, RDCU_AL_CALL\n        je .call\n        cmp al, 03h\n        je .ck1\n")),
    ]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    with open(SRC, encoding="ascii", newline="") as f:
        src = f.read().replace("\r\n", "\n")
    t = Test(assemble(src, a.nasm, a.work, "rdcuwapi"))
    t.run()
    for f in t.fails[:20]:
        print("FAIL " + f)
    print("wapitest: %d checks, %d failures" % (t.checks, len(t.fails)))
    bad = len(t.fails)
    alts = altered(src)
    for what, s in alts:
        forwarding = what == "native serial calls forwarded"
        x = Test(assemble(s, a.nasm, a.work, "altered"), not forwarding)
        x.run()
        expected = ["0083: forwarded [131]",
                    "0083: unrelated calls forwarded [34]",
                    "0083: WINE_BADFN in AX and status, only retlen cleared",
                    "0083: nested generic call refused with WINE_BADFN"]
        refused = x.fails == expected if what == "native serial calls forwarded" else bool(x.fails)
        if not refused:
            print("FAIL altered copy %s gave %r" % (what, x.fails))
            bad += 1
    print("wapitest: %d altered copies, each refused" % len(alts) if not bad else "wapitest: failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
