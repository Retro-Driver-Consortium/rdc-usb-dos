"""rm386.py - an interpreter of the 386's real-mode instructions, for the host test of the
loader's boot sector, FAT reader and loader (src/boot; design record 0017, section 10,
steps 1 and 2).

Written new in rdc-usb-dos; test code, not a driver of this project. It runs code in the
first megabyte of a memory of its own, real mode only: segment times 16 plus a 16-bit offset,
wrapped at 1 MB as with the A20 gate off (a20 set: not, the memory given longer by the caller), the operand-size prefix (66h) for the 32-bit
registers, the segment prefixes, REP and REPE/REPNE. The 32-bit address-size prefix (67h),
the protected-mode instructions, the x87 and the instructions not written below stop the run
with Unsupported, so that code changed to use one is not run on a guess. A software interrupt
calls the handler the test gave for its number (a fake BIOS: INT 13h over a disk image,
INT 10h's teletype, INT 16h, INT 18h); one with no handler stops the run. With ivt set, a
software interrupt goes instead through the vector table at 0:0, as the processor's does, and
an address the test lists in traps runs its handler as the service and returns as a BIOS does
(the loader's test: its own INT 15h handler reached through the vector it set, and the fake
BIOS's behind it). IRET and the far CALL and JMP through memory are written. The flags kept are
CF, ZF, SF, OF, DF and IF, as Intel's 80386 Programmer's Reference Manual, chapter 17, gives
them for each instruction here; PF and AF are not kept, and a conditional jump or SETcc on PF
stops the run. DIV and IDIV raise the divide error (DivideError) as the processor does.

For the loader's step 3 (record 0017, section 10.3): an address the test lists in calls runs
its handler in place of a procedure reached by a near CALL, and returns as RET does (the
loader's callcore, whose switch to protected mode is not interpreted: the handler answers as
the image would); and with cpuid set to a table of leaves, EFLAGS' ID bit (bit 21) can be
changed and CPUID answers from the table, as on a processor that has CPUID; without it the bit
stays 0 and CPUID stops the run, as on a 386 without CPUID.

For record 0017, section 7 (task 15.6): SMSW answers msw, which a test sets to 1 to stand for
V86 mode under a memory manager; no other instruction of protected mode is run.
"""

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS, FS, GS = range(6)


class Unsupported(Exception):
    pass


class DivideError(Exception):
    pass


class Halt(Exception):
    pass


class Stop(Exception):
    """Raised by a handler or by a stop address to end the run."""

    def __init__(self, why, value=None):
        Exception.__init__(self, why)
        self.why = why
        self.value = value


MASK = {8: 0xFF, 16: 0xFFFF, 32: 0xFFFFFFFF}
SIGN = {8: 0x80, 16: 0x8000, 32: 0x80000000}


def sx(v, bits):
    v &= (1 << bits) - 1
    return v - (1 << bits) if v >> (bits - 1) else v


class CPU:
    def __init__(self):
        self.mem = bytearray(0x100000)
        self.r = [0] * 8
        self.s = [0] * 6
        self.ip = 0
        self.cf = self.zf = self.sf = self.of = self.df = 0
        self.iflag = 1
        self.ints = {}
        self.stops = {}
        self.ivt = False        # INT n through the vector table at 0:0 (see traps)
        self.traps = {}         # (cs, ip) -> a handler run as an interrupt's service
        self.calls = {}         # (cs, ip) -> a handler run as a near procedure's body
        self.cpuid = None       # {leaf: (eax, ebx, ecx, edx)}: a processor with CPUID
        self.idf = 0            # EFLAGS' ID bit, kept only with cpuid
        self.a20 = False        # the A20 gate on: addresses to 10FFEFh
        self.msw = 0            # SMSW's answer: 0 real mode, 1 V86 mode (PE set)
        self.steps = 0
        self.limit = 50000000

    # ---- memory
    def lin(self, seg, off):
        return ((self.s[seg] << 4) + (off & 0xFFFF)) & (0x1FFFFF if self.a20 else 0xFFFFF)

    def rd(self, seg, off, bits):
        v = 0
        for i in range(bits // 8):
            v |= self.mem[self.lin(seg, off + i)] << (8 * i)
        return v

    def wr(self, seg, off, bits, v):
        for i in range(bits // 8):
            self.mem[self.lin(seg, off + i)] = (v >> (8 * i)) & 0xFF

    # ---- registers
    def get(self, n, bits):
        if bits == 8:
            return (self.r[n & 3] >> (8 if n & 4 else 0)) & 0xFF
        return self.r[n] & MASK[bits]

    def put(self, n, bits, v):
        if bits == 8:
            sh = 8 if n & 4 else 0
            n &= 3
            self.r[n] = (self.r[n] & ~(0xFF << sh) & 0xFFFFFFFF) | ((v & 0xFF) << sh)
        elif bits == 16:
            self.r[n] = (self.r[n] & 0xFFFF0000) | (v & 0xFFFF)
        else:
            self.r[n] = v & 0xFFFFFFFF

    # ---- the stack
    def push(self, v, bits):
        self.put(SP, 16, self.get(SP, 16) - bits // 8)
        self.wr(SS, self.get(SP, 16), bits, v)

    def pop(self, bits):
        v = self.rd(SS, self.get(SP, 16), bits)
        self.put(SP, 16, self.get(SP, 16) + bits // 8)
        return v

    # ---- fetch
    def f8(self):
        b = self.mem[self.lin(CS, self.ip)]
        self.ip = (self.ip + 1) & 0xFFFF
        return b

    def f16(self):
        return self.f8() | (self.f8() << 8)

    def f32(self):
        return self.f16() | (self.f16() << 16)

    def fimm(self, bits):
        return {8: self.f8, 16: self.f16, 32: self.f32}[bits]()

    # ---- flags
    def flags_word(self):
        return (self.cf | 2 | (self.zf << 6) | (self.sf << 7) | (self.iflag << 9) |
                (self.df << 10) | (self.of << 11) | (self.idf << 21))

    def set_flags_word(self, v):
        self.cf = v & 1
        self.zf = (v >> 6) & 1
        self.sf = (v >> 7) & 1
        self.iflag = (v >> 9) & 1
        self.df = (v >> 10) & 1
        self.of = (v >> 11) & 1
        if self.cpuid is not None:
            self.idf = (v >> 21) & 1

    def szf(self, v, bits):
        v &= MASK[bits]
        self.zf = int(v == 0)
        self.sf = int(bool(v & SIGN[bits]))

    def alu(self, op, a, b, bits):
        """0 ADD 1 OR 2 ADC 3 SBB 4 AND 5 SUB 6 XOR 7 CMP: the result (CMP's too)"""
        m, sg = MASK[bits], SIGN[bits]
        if op in (0, 2):
            c = self.cf if op == 2 else 0
            full = a + b + c
            v = full & m
            self.cf = int(full > m)
            self.of = int(bool((a ^ v) & (b ^ v) & sg))
        elif op in (3, 5, 7):
            c = self.cf if op == 3 else 0
            full = a - b - c
            v = full & m
            self.cf = int(full < 0)
            self.of = int(bool((a ^ b) & (a ^ v) & sg))
        else:
            v = {1: a | b, 4: a & b, 6: a ^ b}[op] & m
            self.cf = self.of = 0
        self.szf(v, bits)
        return v

    def cond(self, c):
        if c in (0xA, 0xB):
            raise Unsupported("a jump on PF at %04X:%04X" % (self.s[CS], self.ip))
        t = [self.of, not self.of, self.cf, not self.cf, self.zf, not self.zf,
             self.cf or self.zf, not (self.cf or self.zf), self.sf, not self.sf, None, None,
             self.sf != self.of, self.sf == self.of, self.zf or self.sf != self.of,
             not self.zf and self.sf == self.of][c]
        return bool(t)

    # ---- ModRM, 16-bit addressing
    def modrm(self):
        b = self.f8()
        mod, reg, rm = b >> 6, (b >> 3) & 7, b & 7
        if mod == 3:
            return mod, reg, ("r", rm)
        base = [lambda: self.r[BX] + self.r[SI], lambda: self.r[BX] + self.r[DI],
                lambda: self.r[BP] + self.r[SI], lambda: self.r[BP] + self.r[DI],
                lambda: self.r[SI], lambda: self.r[DI], lambda: self.r[BP],
                lambda: self.r[BX]]
        seg = SS if rm in (2, 3, 6) else DS
        if mod == 0 and rm == 6:
            off = self.f16()
            seg = DS
        else:
            off = base[rm]() & 0xFFFF
            if mod == 1:
                off += sx(self.f8(), 8)
            elif mod == 2:
                off += self.f16()
        if self.seg is not None:
            seg = self.seg
        return mod, reg, ("m", seg, off & 0xFFFF)

    def ld(self, ea, bits):
        if ea[0] == "r":
            return self.get(ea[1], bits)
        return self.rd(ea[1], ea[2], bits)

    def st(self, ea, bits, v):
        if ea[0] == "r":
            self.put(ea[1], bits, v)
        else:
            self.wr(ea[1], ea[2], bits, v)

    # ---- the run
    def run(self):
        while True:
            key = (self.s[CS], self.ip)
            if key in self.stops:
                raise Stop(self.stops[key])
            if key in self.traps:
                self.trap(self.traps[key])
                continue
            if key in self.calls:
                self.steps += 1
                self.calls[key](self)
                self.ip = self.pop(16)
                continue
            self.steps += 1
            if self.steps > self.limit:
                raise Stop("step limit")
            self.step()

    def trap(self, h):
        """A fake BIOS's service reached through the vector table: the handler sets the
        registers and CF (and ZF), and returns as a BIOS does, the flags it set kept and
        the rest as the caller's INT left them."""
        self.steps += 1
        h(self)
        cf, zf = self.cf, self.zf
        self.ip = self.pop(16)
        self.s[CS] = self.pop(16)
        self.set_flags_word(self.pop(16))
        self.cf, self.zf = cf, zf

    def step(self):
        start = (self.s[CS], self.ip)
        self.seg = None
        osz = 16
        rep = None
        while True:
            op = self.f8()
            if op == 0x66:
                osz = 32
            elif op == 0x67:
                raise Unsupported("address-size prefix at %04X:%04X" % start)
            elif op in (0x26, 0x2E, 0x36, 0x3E):
                self.seg = (op >> 3) & 3
            elif op == 0x64:
                self.seg = FS
            elif op == 0x65:
                self.seg = GS
            elif op in (0xF2, 0xF3):
                rep = op
            else:
                break
        try:
            self.exec(op, osz, rep)
        except Unsupported as e:
            raise Unsupported("%s (opcode %02X at %04X:%04X)" % (e, op, start[0], start[1]))

    def exec(self, op, osz, rep):
        W = osz
        if op < 0x40 and (op & 7) < 6:
            alu = op >> 3
            form = op & 7
            if form < 4:
                bits = 8 if form in (0, 2) else W
                mod, reg, ea = self.modrm()
                if form < 2:
                    v = self.alu(alu, self.ld(ea, bits), self.get(reg, bits), bits)
                    if alu != 7:
                        self.st(ea, bits, v)
                else:
                    v = self.alu(alu, self.get(reg, bits), self.ld(ea, bits), bits)
                    if alu != 7:
                        self.put(reg, bits, v)
            else:
                bits = 8 if form == 4 else W
                v = self.alu(alu, self.get(AX, bits), self.fimm(bits), bits)
                if alu != 7:
                    self.put(AX, bits, v)
            return
        if op in (0x06, 0x0E, 0x16, 0x1E):
            self.push(self.s[op >> 3], W)
            return
        if op in (0x07, 0x17, 0x1F):
            self.s[op >> 3] = self.pop(W) & 0xFFFF
            return
        if op == 0x0F:
            return self.exec0f(W)
        if 0x40 <= op <= 0x4F:
            n = op & 7
            cf = self.cf
            self.put(n, W, self.alu(0 if op < 0x48 else 5, self.get(n, W), 1, W))
            self.cf = cf
            return
        if 0x50 <= op <= 0x57:
            n = op & 7
            v = self.get(n, W)
            self.push(v, W)
            return
        if 0x58 <= op <= 0x5F:
            self.put(op & 7, W, self.pop(W))
            return
        if op == 0x60:
            sp = self.get(SP, W)
            for n in range(8):
                self.push(sp if n == SP else self.get(n, W), W)
            return
        if op == 0x61:
            for n in reversed(range(8)):
                v = self.pop(W)
                if n != SP:
                    self.put(n, W, v)
            return
        if op == 0x68:
            self.push(self.fimm(W), W)
            return
        if op == 0x6A:
            self.push(sx(self.f8(), 8) & MASK[W], W)
            return
        if op in (0x69, 0x6B):
            mod, reg, ea = self.modrm()
            a = sx(self.ld(ea, W), W)
            b = sx(self.fimm(W), W) if op == 0x69 else sx(self.f8(), 8)
            self.imul_set(reg, a * b, W)
            return
        if 0x70 <= op <= 0x7F:
            d = sx(self.f8(), 8)
            if self.cond(op & 0xF):
                self.ip = (self.ip + d) & 0xFFFF
            return
        if op in (0x80, 0x81, 0x83):
            bits = 8 if op == 0x80 else W
            mod, reg, ea = self.modrm()
            imm = self.fimm(bits) if op != 0x83 else sx(self.f8(), 8) & MASK[bits]
            v = self.alu(reg, self.ld(ea, bits), imm, bits)
            if reg != 7:
                self.st(ea, bits, v)
            return
        if op in (0x84, 0x85):
            bits = 8 if op == 0x84 else W
            mod, reg, ea = self.modrm()
            self.alu(4, self.ld(ea, bits), self.get(reg, bits), bits)
            return
        if op in (0x86, 0x87):
            bits = 8 if op == 0x86 else W
            mod, reg, ea = self.modrm()
            a = self.ld(ea, bits)
            self.st(ea, bits, self.get(reg, bits))
            self.put(reg, bits, a)
            return
        if 0x88 <= op <= 0x8B:
            bits = 8 if op in (0x88, 0x8A) else W
            mod, reg, ea = self.modrm()
            if op < 0x8A:
                self.st(ea, bits, self.get(reg, bits))
            else:
                self.put(reg, bits, self.ld(ea, bits))
            return
        if op == 0x8C:
            mod, reg, ea = self.modrm()
            self.st(ea, 16 if ea[0] == "m" else W, self.s[reg])
            return
        if op == 0x8D:
            mod, reg, ea = self.modrm()
            if ea[0] != "m":
                raise Unsupported("LEA of a register")
            self.put(reg, W, ea[2])
            return
        if op in (0xC4, 0xC5):              # LES, LDS: a far pointer from memory
            mod, reg, ea = self.modrm()
            if ea[0] != "m" or W != 16:
                raise Unsupported("LES or LDS of a register or a 32-bit operand")
            off = self.rd(ea[1], ea[2], 16)
            self.s[ES if op == 0xC4 else DS] = self.rd(ea[1], (ea[2] + 2) & 0xFFFF, 16)
            self.put(reg, 16, off)
            return
        if op == 0x8E:
            mod, reg, ea = self.modrm()
            if reg == CS:
                raise Unsupported("MOV CS")
            self.s[reg] = self.ld(ea, 16)
            return
        if op == 0x8F:
            mod, reg, ea = self.modrm()
            self.st(ea, W, self.pop(W))
            return
        if op == 0x90:
            return
        if 0x91 <= op <= 0x97:
            n = op & 7
            a = self.get(AX, W)
            self.put(AX, W, self.get(n, W))
            self.put(n, W, a)
            return
        if op == 0x98:
            if W == 16:
                self.put(AX, 16, sx(self.get(AX, 8), 8))
            else:
                self.put(AX, 32, sx(self.get(AX, 16), 16))
            return
        if op == 0x99:
            self.put(DX, W, MASK[W] if self.get(AX, W) & SIGN[W] else 0)
            return
        if op == 0x9C:
            self.push(self.flags_word(), W)
            return
        if op == 0x9D:
            self.set_flags_word(self.pop(W))
            return
        if 0xA0 <= op <= 0xA3:
            bits = 8 if op in (0xA0, 0xA2) else W
            off = self.f16()
            seg = self.seg if self.seg is not None else DS
            if op < 0xA2:
                self.put(AX, bits, self.rd(seg, off, bits))
            else:
                self.wr(seg, off, bits, self.get(AX, bits))
            return
        if op in (0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF):
            return self.string(op, W, rep)
        if op in (0xA8, 0xA9):
            bits = 8 if op == 0xA8 else W
            self.alu(4, self.get(AX, bits), self.fimm(bits), bits)
            return
        if 0xB0 <= op <= 0xB7:
            self.put(op & 7, 8, self.f8())
            return
        if 0xB8 <= op <= 0xBF:
            self.put(op & 7, W, self.fimm(W))
            return
        if op in (0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3):
            bits = 8 if op in (0xC0, 0xD0, 0xD2) else W
            mod, reg, ea = self.modrm()
            if op in (0xC0, 0xC1):
                n = self.f8()
            elif op in (0xD0, 0xD1):
                n = 1
            else:
                n = self.get(CX, 8)
            self.st(ea, bits, self.shift(reg, self.ld(ea, bits), n & 31, bits))
            return
        if op == 0xC2:
            n = self.f16()
            self.ip = self.pop(16)
            self.put(SP, 16, self.get(SP, 16) + n)
            return
        if op == 0xC3:
            self.ip = self.pop(16)
            return
        if op in (0xC6, 0xC7):
            bits = 8 if op == 0xC6 else W
            mod, reg, ea = self.modrm()
            if reg != 0:
                raise Unsupported("C6/C7 /%d" % reg)
            self.st(ea, bits, self.fimm(bits))
            return
        if op == 0xCB:
            self.ip = self.pop(16)
            self.s[CS] = self.pop(16)
            return
        if op == 0xCD:
            n = self.f8()
            if self.ivt:
                self.push(self.flags_word(), 16)
                self.push(self.s[CS], 16)
                self.push(self.ip, 16)
                self.iflag = 0
                self.ip = self.mem[n * 4] | (self.mem[n * 4 + 1] << 8)
                self.s[CS] = self.mem[n * 4 + 2] | (self.mem[n * 4 + 3] << 8)
                return
            h = self.ints.get(n)
            if h is None:
                raise Unsupported("INT %02Xh with no handler" % n)
            h(self)
            return
        if op == 0xCF:
            self.ip = self.pop(16)
            self.s[CS] = self.pop(16)
            self.set_flags_word(self.pop(16))
            return
        if op in (0xE0, 0xE1, 0xE2):
            d = sx(self.f8(), 8)
            c = (self.get(CX, 16) - 1) & 0xFFFF
            self.put(CX, 16, c)
            go = c != 0 and (op == 0xE2 or (op == 0xE1 and self.zf) or (op == 0xE0 and not self.zf))
            if go:
                self.ip = (self.ip + d) & 0xFFFF
            return
        if op == 0xE3:
            d = sx(self.f8(), 8)
            if self.get(CX, 16) == 0:
                self.ip = (self.ip + d) & 0xFFFF
            return
        if op == 0xE8:
            d = sx(self.f16(), 16)
            self.push(self.ip, 16)
            self.ip = (self.ip + d) & 0xFFFF
            return
        if op == 0xE9:
            d = sx(self.f16(), 16)
            self.ip = (self.ip + d) & 0xFFFF
            return
        if op == 0xEA:
            ip = self.f16()
            self.s[CS] = self.f16()
            self.ip = ip
            return
        if op == 0xEB:
            d = sx(self.f8(), 8)
            self.ip = (self.ip + d) & 0xFFFF
            return
        if op == 0xF4:
            raise Halt("HLT at %04X:%04X" % (self.s[CS], (self.ip - 1) & 0xFFFF))
        if op == 0xF5:
            self.cf ^= 1
            return
        if op in (0xF6, 0xF7):
            return self.group3(8 if op == 0xF6 else W)
        if op in (0xF8, 0xF9):
            self.cf = op & 1
            return
        if op in (0xFA, 0xFB):
            self.iflag = op & 1
            return
        if op in (0xFC, 0xFD):
            self.df = op & 1
            return
        if op in (0xFE, 0xFF):
            bits = 8 if op == 0xFE else W
            mod, reg, ea = self.modrm()
            if reg in (0, 1):
                cf = self.cf
                self.st(ea, bits, self.alu(0 if reg == 0 else 5, self.ld(ea, bits), 1, bits))
                self.cf = cf
                return
            if op == 0xFF and reg == 2:
                t = self.ld(ea, 16)
                self.push(self.ip, 16)
                self.ip = t
                return
            if op == 0xFF and reg == 4:
                self.ip = self.ld(ea, 16)
                return
            if op == 0xFF and reg in (3, 5) and ea[0] == "m":
                ip = self.rd(ea[1], ea[2], 16)
                cs = self.rd(ea[1], ea[2] + 2, 16)
                if reg == 3:
                    self.push(self.s[CS], 16)
                    self.push(self.ip, 16)
                self.s[CS], self.ip = cs, ip
                return
            if op == 0xFF and reg == 6:
                self.push(self.ld(ea, W), W)
                return
            raise Unsupported("FE/FF /%d" % reg)
        raise Unsupported("opcode")

    def imul_set(self, reg, full, bits):
        v = full & MASK[bits]
        self.put(reg, bits, v)
        self.cf = self.of = int(sx(v, bits) != full)
        self.szf(v, bits)

    def shift(self, kind, v, n, bits):
        m = MASK[bits]
        if n == 0:
            return v
        if kind == 0:      # ROL
            n %= bits
            v = ((v << n) | (v >> (bits - n))) & m if n else v
            self.cf = v & 1
            self.of = int(bool(v & SIGN[bits])) ^ self.cf
            return v
        if kind == 1:      # ROR
            n %= bits
            v = ((v >> n) | (v << (bits - n))) & m if n else v
            self.cf = int(bool(v & SIGN[bits]))
            self.of = int(bool(v & SIGN[bits])) ^ int(bool(v & (SIGN[bits] >> 1)))
            return v
        if kind in (4, 6):  # SHL
            self.cf = int(bool((v << (n - 1)) & SIGN[bits]))
            r = (v << n) & m
            self.of = int(bool(r & SIGN[bits])) ^ self.cf
        elif kind == 5:    # SHR
            self.cf = (v >> (n - 1)) & 1
            self.of = int(bool(v & SIGN[bits]))
            r = v >> n
        elif kind == 7:    # SAR
            s = sx(v, bits)
            self.cf = (s >> (n - 1)) & 1
            self.of = 0
            r = (s >> n) & m
        else:
            raise Unsupported("RCL/RCR")
        self.szf(r, bits)
        return r

    def group3(self, bits):
        mod, reg, ea = self.modrm()
        m = MASK[bits]
        v = self.ld(ea, bits)
        if reg == 0:
            self.alu(4, v, self.fimm(bits), bits)
        elif reg == 2:
            self.st(ea, bits, ~v & m)
        elif reg == 3:
            r = self.alu(5, 0, v, bits)
            self.cf = int(v != 0)
            self.st(ea, bits, r)
        elif reg in (4, 5):
            a = self.get(AX, bits)
            if reg == 4:
                full = a * v
            else:
                full = sx(a, bits) * sx(v, bits)
            if bits == 8:
                self.put(AX, 16, full & 0xFFFF)
                hi = (full >> 8) & 0xFF
                lo = full & 0xFF
            else:
                self.put(AX, bits, full & m)
                self.put(DX, bits, (full >> bits) & m)
                hi = (full >> bits) & m
                lo = full & m
            if reg == 4:
                self.cf = self.of = int(hi != 0)
            else:
                self.cf = self.of = int(sx(lo, bits) != full)
        elif reg in (6, 7):
            if bits == 8:
                num = self.get(AX, 16)
            else:
                num = (self.get(DX, bits) << bits) | self.get(AX, bits)
            if v == 0:
                raise DivideError("divide by zero at %04X:%04X" % (self.s[CS], self.ip))
            if reg == 6:
                q, r = divmod(num, v)
                if q > m:
                    raise DivideError("quotient too large at %04X:%04X" % (self.s[CS], self.ip))
            else:
                n2 = sx(num, 2 * bits)
                d2 = sx(v, bits)
                q = abs(n2) // abs(d2)
                if (n2 < 0) != (d2 < 0):
                    q = -q
                r = n2 - q * d2
                if not -(1 << (bits - 1)) <= q < (1 << (bits - 1)):
                    raise DivideError("quotient too large")
                q &= m
                r &= m
            if bits == 8:
                self.put(AX, 8, q)
                self.put(4, 8, r)     # AH
            else:
                self.put(AX, bits, q)
                self.put(DX, bits, r)
        else:
            raise Unsupported("F6/F7 /%d" % reg)

    def string(self, op, W, rep):
        bits = 8 if op in (0xA4, 0xA6, 0xAA, 0xAC, 0xAE) else W
        step = -(bits // 8) if self.df else bits // 8
        src = self.seg if self.seg is not None else DS
        kind = {0xA4: "movs", 0xA5: "movs", 0xA6: "cmps", 0xA7: "cmps", 0xAA: "stos",
                0xAB: "stos", 0xAC: "lods", 0xAD: "lods", 0xAE: "scas", 0xAF: "scas"}[op]
        while True:
            if rep is not None and self.get(CX, 16) == 0:
                return
            si, di = self.get(SI, 16), self.get(DI, 16)
            if kind == "movs":
                self.wr(ES, di, bits, self.rd(src, si, bits))
            elif kind == "cmps":
                self.alu(7, self.rd(src, si, bits), self.rd(ES, di, bits), bits)
            elif kind == "stos":
                self.wr(ES, di, bits, self.get(AX, bits))
            elif kind == "lods":
                self.put(AX, bits, self.rd(src, si, bits))
            else:
                self.alu(7, self.get(AX, bits), self.rd(ES, di, bits), bits)
            if kind in ("movs", "cmps", "lods"):
                self.put(SI, 16, si + step)
            if kind in ("movs", "cmps", "stos", "scas"):
                self.put(DI, 16, di + step)
            if rep is None:
                return
            self.put(CX, 16, self.get(CX, 16) - 1)
            if kind in ("cmps", "scas"):
                if rep == 0xF3 and not self.zf:
                    return
                if rep == 0xF2 and self.zf:
                    return

    def exec0f(self, W):
        op = self.f8()
        if 0x80 <= op <= 0x8F:
            d = sx(self.fimm(W), W)
            if self.cond(op & 0xF):
                self.ip = (self.ip + d) & 0xFFFF
            return
        if 0x90 <= op <= 0x9F:
            mod, reg, ea = self.modrm()
            self.st(ea, 8, int(self.cond(op & 0xF)))
            return
        if op in (0xA0, 0xA8):
            self.push(self.s[FS if op == 0xA0 else GS], W)
            return
        if op in (0xA1, 0xA9):
            self.s[FS if op == 0xA1 else GS] = self.pop(W) & 0xFFFF
            return
        if op == 0x01:
            # SMSW (0F 01 /4), the one instruction of the group run here: the machine status
            # word, msw, its bit 0 PE (set: V86 mode under a memory manager, as SMSW shows it
            # there; record 0017, section 7)
            mod, reg, ea = self.modrm()
            if reg != 4:
                raise Unsupported("0F 01 /%d" % reg)
            self.st(ea, 16 if mod != 3 else W, self.msw)
            return
        if op == 0xA2:
            if self.cpuid is None:
                raise Unsupported("CPUID on a processor without it")
            r = self.cpuid.get(self.get(AX, 32), (0, 0, 0, 0))
            for n, v in zip((AX, BX, CX, DX), r):
                self.put(n, 32, v)
            return
        if op == 0xA3:                # BT in the IRQ vector preflight
            _, reg, ea = self.modrm()
            bit = self.get(reg, W)
            if bit >= W:
                raise Unsupported("BT index outside the operand")
            self.cf = (self.ld(ea, W) >> bit) & 1
            return
        if op == 0xAF:
            mod, reg, ea = self.modrm()
            self.imul_set(reg, sx(self.get(reg, W), W) * sx(self.ld(ea, W), W), W)
            return
        if op in (0xB6, 0xB7, 0xBE, 0xBF):
            mod, reg, ea = self.modrm()
            sb = 8 if op in (0xB6, 0xBE) else 16
            v = self.ld(ea, sb)
            if op >= 0xBE:
                v = sx(v, sb) & MASK[W]
            self.put(reg, W, v)
            return
        raise Unsupported("0F %02X" % op)
