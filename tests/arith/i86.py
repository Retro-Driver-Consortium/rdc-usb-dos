"""i86.py - a small interpreter of 8086 code, for the host test of the 16-bit
arithmetic helpers (src/sound/rdcuar16.asm; design record 0005, section 4).

Written new in rdc-usb-dos; test code, not a driver of this project. It runs a
flat binary in a code segment of its own, with a stack segment, and only the
instructions the helpers are written with, each operand a register or an
immediate: an instruction outside that set, or a memory operand, stops the run
with an error, so that a helper changed to use one is not run on a guess. The
flags it keeps are CF, ZF, SF and OF, as the 8086 sets them for each
instruction here (Intel's 8086 Family User's Manual, the instruction set
reference: ADD, ADC, SUB, SBB, CMP, NEG, INC, DEC, the logical instructions,
MUL, DIV); a conditional jump on PF, AF or another flag it does not keep stops
the run. DIV raises the divide error as the processor does, by an exception
here (DivideError).

Machine, below, is the same 8086 with its first megabyte and its segment
registers, for code that reads and writes memory: the host test of INT 14h,
tests/arith/ser14test.py (design record 0016, section 12.6). CPU is unchanged.
"""

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
NAMES = ['ax', 'cx', 'dx', 'bx', 'sp', 'bp', 'si', 'di']


class Unsupported(Exception):
    pass


class DivideError(Exception):
    pass


class CPU:
    def __init__(self, code):
        self.code = bytes(code)
        self.r = [0] * 8
        self.ip = 0
        self.stack = bytearray(0x10000)
        self.cf = self.zf = self.sf = self.of = 0
        self.steps = 0

    # ---- the stack (SS is the stack segment; CS the code)
    def push(self, v):
        self.r[SP] = (self.r[SP] - 2) & 0xFFFF
        sp = self.r[SP]
        self.stack[sp] = v & 0xFF
        self.stack[(sp + 1) & 0xFFFF] = (v >> 8) & 0xFF

    def pop(self):
        sp = self.r[SP]
        v = self.stack[sp] | (self.stack[(sp + 1) & 0xFFFF] << 8)
        self.r[SP] = (sp + 2) & 0xFFFF
        return v

    def fetch8(self):
        if self.ip >= len(self.code):
            raise Unsupported('ran past the code at %04X' % self.ip)
        b = self.code[self.ip]
        self.ip += 1
        return b

    def fetch16(self):
        lo = self.fetch8()
        return lo | (self.fetch8() << 8)

    # ---- flags
    def szf(self, v):
        self.zf = int(v == 0)
        self.sf = (v >> 15) & 1

    def alu(self, op, a, b):
        """op 0 ADD, 1 OR, 2 ADC, 3 SBB, 4 AND, 5 SUB, 6 XOR, 7 CMP; returns the result
        (CMP's too; the caller does not store it)."""
        if op in (0, 2):
            c = self.cf if op == 2 else 0
            full = a + b + c
            v = full & 0xFFFF
            self.cf = int(full > 0xFFFF)
            self.of = int(((a ^ v) & (b ^ v) & 0x8000) != 0)
        elif op in (3, 5, 7):
            c = self.cf if op == 3 else 0
            full = a - b - c
            v = full & 0xFFFF
            self.cf = int(full < 0)
            self.of = int(((a ^ b) & (a ^ v) & 0x8000) != 0)
        else:
            v = {1: a | b, 4: a & b, 6: a ^ b}[op]
            self.cf = self.of = 0
        self.szf(v)
        return v

    def cond(self, cc):
        t = {
            0x0: lambda: self.of, 0x1: lambda: not self.of,
            0x2: lambda: self.cf, 0x3: lambda: not self.cf,
            0x4: lambda: self.zf, 0x5: lambda: not self.zf,
            0x6: lambda: self.cf or self.zf, 0x7: lambda: not (self.cf or self.zf),
            0x8: lambda: self.sf, 0x9: lambda: not self.sf,
            0xC: lambda: self.sf != self.of, 0xD: lambda: self.sf == self.of,
            0xE: lambda: self.zf or self.sf != self.of,
            0xF: lambda: not self.zf and self.sf == self.of,
        }
        if cc not in t:
            raise Unsupported('a jump on a flag not kept (condition %X)' % cc)
        return bool(t[cc]())

    def modrm_regs(self):
        m = self.fetch8()
        if m >> 6 != 3:
            raise Unsupported('a memory operand at %04X' % (self.ip - 2))
        return (m >> 3) & 7, m & 7

    # ---- one instruction
    def step(self):
        start = self.ip
        op = self.fetch8()
        r = self.r
        self.steps += 1
        if op < 0x40 and (op & 7) in (1, 3):
            # ALU r/m16, r16 (d=0) or r16, r/m16 (d=1), register operands only
            reg, rm = self.modrm_regs()
            kind = op >> 3
            dst, src = (rm, reg) if (op & 2) == 0 else (reg, rm)
            v = self.alu(kind, r[dst], r[src])
            if kind != 7:
                r[dst] = v
        elif op == 0x85:
            reg, rm = self.modrm_regs()
            self.alu(4, r[rm], r[reg])
        elif op in (0x89, 0x8B):
            reg, rm = self.modrm_regs()
            if op == 0x89:
                r[rm] = r[reg]
            else:
                r[reg] = r[rm]
        elif 0x40 <= op <= 0x4F:
            i = op & 7
            cf = self.cf
            r[i] = self.alu(0 if op < 0x48 else 5, r[i], 1)
            self.cf = cf
        elif 0x50 <= op <= 0x57:
            # PUSH SP pushes SP as it is after the decrement on the 8086; not used here
            if op == 0x54:
                raise Unsupported('PUSH SP')
            self.push(r[op & 7])
        elif 0x58 <= op <= 0x5F:
            r[op & 7] = self.pop()
        elif 0x70 <= op <= 0x7F:
            d = self.fetch8()
            d = d - 0x100 if d & 0x80 else d
            if self.cond(op & 0xF):
                self.ip = (self.ip + d) & 0xFFFF
        elif op == 0x83:
            m = self.fetch8()
            if m >> 6 != 3:
                raise Unsupported('a memory operand at %04X' % start)
            kind, rm = (m >> 3) & 7, m & 7
            imm = self.fetch8()
            imm = (imm | 0xFF00) if imm & 0x80 else imm
            v = self.alu(kind, r[rm], imm)
            if kind != 7:
                r[rm] = v
        elif 0x91 <= op <= 0x97:
            i = op & 7
            r[AX], r[i] = r[i], r[AX]
        elif op == 0x90:
            pass
        elif 0xB8 <= op <= 0xBF:
            r[op & 7] = self.fetch16()
        elif op == 0xE8:
            d = self.fetch16()
            self.push(self.ip)
            self.ip = (self.ip + d) & 0xFFFF
        elif op == 0xC3:
            self.ip = self.pop()
        elif op == 0xCB:
            self.ip = self.pop()
            self.cs = self.pop()
            return 'retf'
        elif op == 0xEB:
            d = self.fetch8()
            d = d - 0x100 if d & 0x80 else d
            self.ip = (self.ip + d) & 0xFFFF
        elif op == 0xE9:
            self.ip = (self.ip + self.fetch16()) & 0xFFFF
        elif op == 0xF7:
            m = self.fetch8()
            if m >> 6 != 3:
                raise Unsupported('a memory operand at %04X' % start)
            kind, rm = (m >> 3) & 7, m & 7
            if kind == 0:
                self.alu(4, r[rm], self.fetch16())
            elif kind == 2:
                r[rm] = (~r[rm]) & 0xFFFF
            elif kind == 3:
                v = r[rm]
                r[rm] = self.alu(5, 0, v)
                self.cf = int(v != 0)
            elif kind == 4:
                p = r[AX] * r[rm]
                r[AX], r[DX] = p & 0xFFFF, p >> 16
                self.cf = self.of = int(r[DX] != 0)
            elif kind == 6:
                dvs = r[rm]
                n = (r[DX] << 16) | r[AX]
                if dvs == 0 or n // dvs > 0xFFFF:
                    raise DivideError('DIV %s at %04X' % (NAMES[rm], start))
                r[AX], r[DX] = n // dvs, n % dvs
            else:
                raise Unsupported('F7 /%d at %04X' % (kind, start))
        else:
            raise Unsupported('opcode %02X at %04X' % (op, start))
        return None

    def far_call(self, entry, regs, limit=100000):
        """Run from entry as a far call: the registers given (a dict of names) set,
        the return address pushed, until the RETF that pops it. Returns the registers
        as a dict."""
        self.r = [0] * 8
        for k, v in regs.items():
            self.r[NAMES.index(k)] = v & 0xFFFF
        if 'sp' not in regs:
            self.r[SP] = 0xFFF0
        sp0 = self.r[SP]
        self.cs = 0
        self.push(0x5A5A)       # the caller's CS
        self.push(0xA5A5)       # the caller's IP
        self.ip = entry
        n = 0
        while True:
            if self.step() == 'retf':
                break
            n += 1
            if n > limit:
                raise Unsupported('no RETF in %d instructions' % limit)
        if self.ip != 0xA5A5 or self.cs != 0x5A5A or self.r[SP] != sp0:
            raise Unsupported('returned to %04X:%04X with SP %04X, not to the caller with SP %04X'
                              % (self.cs, self.ip, self.r[SP], sp0))
        return dict(zip(NAMES, self.r))


def self_test():
    """The interpreter's own checks, of the flag rules the helpers rest on. Returns the
    number of failures, each printed."""
    fails = 0

    def run(code, regs):
        c = CPU(bytes(code) + b'\xCB')
        out = c.far_call(0, regs)
        return c, out

    def check(what, got, want):
        nonlocal fails
        if got != want:
            print('FAIL i86 self-test %s: %r, expected %r' % (what, got, want))
            fails += 1

    # add ax,bx with a carry out, then adc dx,cx takes it
    c, o = run([0x01, 0xD8, 0x11, 0xCA], {'ax': 0xFFFF, 'bx': 1, 'dx': 1, 'cx': 2})
    check('add/adc', (o['ax'], o['dx'], c.cf), (0, 4, 0))
    # sub with a borrow, sbb takes it
    c, o = run([0x29, 0xD8, 0x19, 0xCA], {'ax': 0, 'bx': 1, 'dx': 5, 'cx': 1})
    check('sub/sbb', (o['ax'], o['dx'], c.cf), (0xFFFF, 3, 0))
    # neg sets CF for a non-zero operand, and not for zero
    c, o = run([0xF7, 0xD8], {'ax': 5})
    check('neg 5', (o['ax'], c.cf), (0xFFFB, 1))
    c, o = run([0xF7, 0xD8], {'ax': 0})
    check('neg 0', (o['ax'], c.cf), (0, 0))
    # mul and div
    c, o = run([0xF7, 0xE3], {'ax': 0xFFFF, 'bx': 0xFFFF})
    check('mul', (o['dx'], o['ax']), (0xFFFE, 0x0001))
    c, o = run([0xF7, 0xF3], {'dx': 0x0001, 'ax': 0x0000, 'bx': 0x0003})
    check('div', (o['ax'], o['dx']), (0x5555, 0x0001))
    try:
        run([0xF7, 0xF3], {'dx': 1, 'ax': 0, 'bx': 1})
        check('div overflow', 'no error', 'DivideError')
    except DivideError:
        pass
    try:
        run([0xF7, 0xF3], {'bx': 0})
        check('div by 0', 'no error', 'DivideError')
    except DivideError:
        pass
    # cmp and the unsigned and signed jumps: cmp ax,bx, then a jump over inc cx
    for a, b, cc, taken in ((2, 1, 0x7, True), (1, 2, 0x7, False), (1, 1, 0x7, False),
                            (0xFFFF, 1, 0xF, False), (1, 0xFFFF, 0xF, True),
                            (0xFFFF, 1, 0x2, False), (1, 0xFFFF, 0x2, True)):
        c = CPU(bytes([0x39, 0xD8, 0x70 | cc, 0x01, 0x41, 0xCB]))
        o = c.far_call(0, {'ax': a, 'bx': b, 'cx': 0})
        check('cmp %04X,%04X j%X' % (a, b, cc), o['cx'] == 0, taken)
    # inc keeps CF
    c = CPU(bytes([0x01, 0xC0, 0x40, 0xCB]))     # add ax,ax (CF 1), inc ax
    o = c.far_call(0, {'ax': 0x8000})
    check('inc keeps CF', (o['ax'], c.cf), (1, 1))
    # a memory operand and an unknown opcode are refused
    for code in ([0x8B, 0x07], [0x0F, 0xAF, 0xC3]):
        try:
            run(code, {})
            check('refusal of %s' % bytes(code).hex(), 'run', 'Unsupported')
        except Unsupported:
            pass
    return fails


# ---- the machine with a memory: for the host test of INT 14h (src/dos/rdcui14.inc;
# design record 0016, section 8, step 3)

ES, CS, SS, DS = range(4)
SEGNAMES = ['es', 'cs', 'ss', 'ds']


class Machine:
    """The 8086 with its first megabyte and its four segment registers, real mode, for
    code that reads and writes memory: the instructions below and no others, each
    stopping the run with Unsupported where it is not written (the 32-bit registers
    only as far as MOV r32, imm32, which a caller of rdcu_req_run makes; PUSHA, POPA
    and the shifts by an immediate of the 80186). The flags kept are CF, ZF, SF, OF,
    DF and IF, as for CPU above; PF and AF are not kept, and a jump on PF stops the
    run. INT n goes through the vector table at 0:0. An address listed in traps (its
    linear address) runs the test's handler in place of the code there; the handler
    answers 'ret', 'retf' or 'iret' and the machine returns as that instruction would.
    Byte I/O uses port_in(port) and port_out(port, byte) callbacks when supplied.
    Every write to memory is logged (wlog: the linear address, the size, the value,
    the offset of the instruction, a number that orders every access logged) and, with
    rlog a list, every read the same way."""

    def __init__(self):
        self.mem = bytearray(0x100000)
        self.r = [0] * 8
        self.hi = [0] * 8               # the 32-bit registers' upper words
        self.s = [0] * 4
        self.ip = 0
        self.cf = self.zf = self.sf = self.of = self.df = 0
        self.iflag = 0
        self.traps = {}
        self.port_in = self.port_out = None
        self.wlog = []
        self.rlog = None
        self.order = 0
        self.steps = 0
        self.start = 0
        self.segov = None

    # ---- memory
    def lin(self, seg, off):
        return ((seg << 4) + (off & 0xFFFF)) & 0xFFFFF

    def rd(self, a, size):
        v = self.mem[a] if size == 1 else self.mem[a] | (self.mem[(a + 1) & 0xFFFFF] << 8)
        if self.rlog is not None:
            self.order += 1
            self.rlog.append((a, size, v, self.start, self.order))
        return v

    def wr(self, a, size, v):
        v &= 0xFF if size == 1 else 0xFFFF
        self.order += 1
        self.wlog.append((a, size, v, self.start, self.order))
        self.mem[a] = v & 0xFF
        if size == 2:
            self.mem[(a + 1) & 0xFFFFF] = v >> 8

    def put(self, a, data):
        self.mem[a:a + len(data)] = bytes(data)

    def get16(self, a):
        return self.mem[a] | (self.mem[a + 1] << 8)

    def set16(self, a, v):
        self.mem[a] = v & 0xFF
        self.mem[a + 1] = (v >> 8) & 0xFF

    # ---- the stack
    def push(self, v):
        self.r[SP] = (self.r[SP] - 2) & 0xFFFF
        self.wr(self.lin(self.s[SS], self.r[SP]), 2, v)

    def pop(self):
        v = self.rd(self.lin(self.s[SS], self.r[SP]), 2)
        self.r[SP] = (self.r[SP] + 2) & 0xFFFF
        return v

    def fetch8(self):
        b = self.mem[self.lin(self.s[CS], self.ip)]
        self.ip = (self.ip + 1) & 0xFFFF
        return b

    def fetch16(self):
        lo = self.fetch8()
        return lo | (self.fetch8() << 8)

    # ---- registers and flags
    def reg8(self, i):
        return (self.r[i & 3] >> (8 if i & 4 else 0)) & 0xFF

    def set8(self, i, v):
        k = i & 3
        if i & 4:
            self.r[k] = (self.r[k] & 0x00FF) | ((v & 0xFF) << 8)
        else:
            self.r[k] = (self.r[k] & 0xFF00) | (v & 0xFF)

    def flags(self):
        return (0x0002 | self.cf | (self.zf << 6) | (self.sf << 7) | (self.iflag << 9)
                | (self.df << 10) | (self.of << 11))

    def setflags(self, f):
        self.cf, self.zf, self.sf = f & 1, (f >> 6) & 1, (f >> 7) & 1
        self.iflag, self.df, self.of = (f >> 9) & 1, (f >> 10) & 1, (f >> 11) & 1

    def szf(self, v, size):
        self.zf = int(v == 0)
        self.sf = (v >> (size * 8 - 1)) & 1

    def alu(self, op, a, b, size):
        m = 0xFF if size == 1 else 0xFFFF
        top = 0x80 if size == 1 else 0x8000
        if op in (0, 2):
            c = self.cf if op == 2 else 0
            full = a + b + c
            v = full & m
            self.cf = int(full > m)
            self.of = int(((a ^ v) & (b ^ v) & top) != 0)
        elif op in (3, 5, 7):
            c = self.cf if op == 3 else 0
            full = a - b - c
            v = full & m
            self.cf = int(full < 0)
            self.of = int(((a ^ b) & (a ^ v) & top) != 0)
        else:
            v = {1: a | b, 4: a & b, 6: a ^ b}[op]
            self.cf = self.of = 0
        self.szf(v, size)
        return v

    def cond(self, cc):
        return CPU.cond(self, cc)

    # ---- ModR/M, 16-bit addressing: (the reg field, ('r', n) or ('m', linear, offset))
    def modrm(self):
        m = self.fetch8()
        mod, reg, rm = m >> 6, (m >> 3) & 7, m & 7
        if mod == 3:
            return reg, ('r', rm)
        r = self.r
        base = [r[BX] + r[SI], r[BX] + r[DI], r[BP] + r[SI], r[BP] + r[DI],
                r[SI], r[DI], r[BP], r[BX]][rm]
        seg = SS if rm in (2, 3, 6) else DS
        if mod == 0 and rm == 6:
            base = self.fetch16()
            seg = DS
        elif mod == 1:
            d = self.fetch8()
            base += d - 0x100 if d & 0x80 else d
        elif mod == 2:
            base += self.fetch16()
        if self.segov is not None:
            seg = self.segov
        base &= 0xFFFF
        return reg, ('m', self.lin(self.s[seg], base), base)

    def ld(self, ea, size):
        if ea[0] == 'r':
            return self.reg8(ea[1]) if size == 1 else self.r[ea[1]]
        return self.rd(ea[1], size)

    def st(self, ea, size, v):
        if ea[0] == 'r':
            if size == 1:
                self.set8(ea[1], v)
            else:
                self.r[ea[1]] = v & 0xFFFF
        else:
            self.wr(ea[1], size, v)

    def segbase(self):
        return self.s[self.segov if self.segov is not None else DS]

    def interrupt(self, n):
        self.push(self.flags())
        self.push(self.s[CS])
        self.push(self.ip)
        self.iflag = 0
        self.ip = self.get16(n * 4)
        self.s[CS] = self.get16(n * 4 + 2)

    def do_ret(self, how):
        if how == 'ret':
            self.ip = self.pop()
        elif how == 'retf':
            self.ip = self.pop()
            self.s[CS] = self.pop()
        elif how == 'iret':
            self.ip = self.pop()
            self.s[CS] = self.pop()
            self.setflags(self.pop())
        else:
            raise Unsupported('a trap answered %r' % (how,))

    def shift(self, kind, v, n, size):
        if kind not in (4, 5):
            raise Unsupported('shift /%d at %04X' % (kind, self.start))
        n &= 0x1F
        if n == 0:
            return v
        bits = size * 8
        m = (1 << bits) - 1
        if kind == 4:
            self.cf = (v >> (bits - n)) & 1 if n <= bits else 0
            v = (v << n) & m
            self.of = ((v >> (bits - 1)) & 1) ^ self.cf
        else:
            self.cf = (v >> (n - 1)) & 1
            self.of = (v >> (bits - 1)) & 1
            v = v >> n
        self.szf(v, size)
        return v

    def jrel8(self):
        d = self.fetch8()
        return (self.ip + (d - 0x100 if d & 0x80 else d)) & 0xFFFF

    # ---- one instruction
    def step(self):
        self.start = self.ip
        a = self.lin(self.s[CS], self.ip)
        if a in self.traps:
            self.do_ret(self.traps[a](self))
            return
        self.steps += 1
        self.segov = None
        rep = o32 = False
        while True:
            op = self.fetch8()
            if op in (0x26, 0x2E, 0x36, 0x3E):
                self.segov = {0x26: ES, 0x2E: CS, 0x36: SS, 0x3E: DS}[op]
            elif op == 0xF3:
                rep = True
            elif op == 0x66:
                o32 = True
            else:
                break
        r = self.r
        if o32:
            if 0xB8 <= op <= 0xBF:
                v = self.fetch16() | (self.fetch16() << 16)
                r[op & 7] = v & 0xFFFF
                self.hi[op & 7] = v >> 16
                return
            if 0x50 <= op <= 0x57 and op != 0x54:
                self.push(self.hi[op & 7])
                self.push(r[op & 7])
                return
            if 0x58 <= op <= 0x5F and op != 0x5C:
                r[op & 7] = self.pop()
                self.hi[op & 7] = self.pop()
                return
            raise Unsupported('a 32-bit operand at %04X' % self.start)
        if rep and op != 0xA4:
            raise Unsupported('REP before %02X at %04X' % (op, self.start))
        if op < 0x40 and (op & 7) < 6:
            kind, form = op >> 3, op & 7
            if form < 4:
                size = 1 if form in (0, 2) else 2
                reg, ea = self.modrm()
                rv = self.reg8(reg) if size == 1 else r[reg]
                mv = self.ld(ea, size)
                if form < 2:
                    v = self.alu(kind, mv, rv, size)
                    if kind != 7:
                        self.st(ea, size, v)
                else:
                    v = self.alu(kind, rv, mv, size)
                    if kind != 7:
                        self.st(('r', reg), size, v)
            elif form == 4:
                v = self.alu(kind, self.reg8(AX), self.fetch8(), 1)
                if kind != 7:
                    self.set8(AX, v)
            else:
                v = self.alu(kind, r[AX], self.fetch16(), 2)
                if kind != 7:
                    r[AX] = v
        elif op in (0x06, 0x0E, 0x16, 0x1E):
            self.push(self.s[op >> 3])
        elif op in (0x07, 0x17, 0x1F):
            self.s[op >> 3] = self.pop()
        elif 0x40 <= op <= 0x4F:
            i = op & 7
            cf = self.cf
            r[i] = self.alu(0 if op < 0x48 else 5, r[i], 1, 2)
            self.cf = cf
        elif 0x50 <= op <= 0x57:
            if op == 0x54:
                raise Unsupported('PUSH SP')
            self.push(r[op & 7])
        elif 0x58 <= op <= 0x5F:
            r[op & 7] = self.pop()
        elif op == 0x60:
            sp = r[SP]
            for i in range(8):
                self.push(sp if i == SP else r[i])
        elif op == 0x61:
            for i in (DI, SI, BP, SP, BX, DX, CX, AX):
                v = self.pop()
                if i != SP:
                    r[i] = v
        elif 0x70 <= op <= 0x7F:
            t = self.jrel8()
            if self.cond(op & 0xF):
                self.ip = t
        elif op in (0x80, 0x81, 0x83):
            size = 1 if op == 0x80 else 2
            kind, ea = self.modrm()
            if op == 0x81:
                imm = self.fetch16()
            else:
                imm = self.fetch8()
                if op == 0x83 and imm & 0x80:
                    imm |= 0xFF00
            v = self.alu(kind, self.ld(ea, size), imm, size)
            if kind != 7:
                self.st(ea, size, v)
        elif op in (0x84, 0x85):
            size = op - 0x83
            reg, ea = self.modrm()
            self.alu(4, self.ld(ea, size), self.reg8(reg) if size == 1 else r[reg], size)
        elif op in (0x86, 0x87):
            size = op - 0x85
            reg, ea = self.modrm()
            a1 = self.ld(ea, size)
            a2 = self.reg8(reg) if size == 1 else r[reg]
            self.st(ea, size, a2)
            self.st(('r', reg), size, a1)
        elif 0x88 <= op <= 0x8B:
            size = 1 if op in (0x88, 0x8A) else 2
            reg, ea = self.modrm()
            if op <= 0x89:
                self.st(ea, size, self.reg8(reg) if size == 1 else r[reg])
            else:
                self.st(('r', reg), size, self.ld(ea, size))
        elif op == 0x8C:
            reg, ea = self.modrm()
            if reg > 3:
                raise Unsupported('MOV from segment register %d' % reg)
            self.st(ea, 2, self.s[reg])
        elif op == 0x8D:
            reg, ea = self.modrm()
            if ea[0] != 'm':
                raise Unsupported('LEA of a register at %04X' % self.start)
            r[reg] = ea[2]
        elif op == 0x8E:
            reg, ea = self.modrm()
            if reg > 3 or reg == CS:
                raise Unsupported('MOV to segment register %d' % reg)
            self.s[reg] = self.ld(ea, 2)
        elif op == 0x8F:
            kind, ea = self.modrm()
            if kind != 0 or ea[0] != 'm':
                raise Unsupported('8F /%d at %04X' % (kind, self.start))
            self.wr(ea[1], 2, self.pop())
        elif op == 0x90:
            pass
        elif 0x91 <= op <= 0x97:
            i = op & 7
            r[AX], r[i] = r[i], r[AX]
        elif op == 0x9A:
            ip, cs = self.fetch16(), self.fetch16()
            self.push(self.s[CS])
            self.push(self.ip)
            self.s[CS], self.ip = cs, ip
        elif op == 0x9C:
            self.push(self.flags())
        elif op == 0x9D:
            self.setflags(self.pop())
        elif 0xA0 <= op <= 0xA3:
            size = 1 if op in (0xA0, 0xA2) else 2
            a = self.lin(self.segbase(), self.fetch16())
            if op <= 0xA1:
                self.st(('r', AX), size, self.rd(a, size))
            else:
                self.wr(a, size, self.reg8(AX) if size == 1 else r[AX])
        elif op == 0xA4:
            n = r[CX] if rep else 1
            while n:
                v = self.rd(self.lin(self.segbase(), r[SI]), 1)
                self.wr(self.lin(self.s[ES], r[DI]), 1, v)
                d = -1 if self.df else 1
                r[SI] = (r[SI] + d) & 0xFFFF
                r[DI] = (r[DI] + d) & 0xFFFF
                n -= 1
                if rep:
                    r[CX] = n
        elif op == 0xA8:
            self.alu(4, self.reg8(AX), self.fetch8(), 1)
        elif op == 0xA9:
            self.alu(4, r[AX], self.fetch16(), 2)
        elif 0xB0 <= op <= 0xB7:
            self.set8(op & 7, self.fetch8())
        elif 0xB8 <= op <= 0xBF:
            r[op & 7] = self.fetch16()          # the 32-bit register's upper half kept
        elif op in (0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3):
            size = 1 if op in (0xC0, 0xD0, 0xD2) else 2
            kind, ea = self.modrm()
            if op in (0xC0, 0xC1):
                n = self.fetch8()
            elif op in (0xD0, 0xD1):
                n = 1
            else:
                n = r[CX] & 0xFF
            self.st(ea, size, self.shift(kind, self.ld(ea, size), n, size))
        elif op == 0xC3:
            self.ip = self.pop()
        elif op in (0xC6, 0xC7):
            size = op - 0xC5
            kind, ea = self.modrm()
            if kind != 0:
                raise Unsupported('%02X /%d at %04X' % (op, kind, self.start))
            self.st(ea, size, self.fetch8() if size == 1 else self.fetch16())
        elif op == 0xCB:
            self.do_ret('retf')
        elif op == 0xCD:
            self.interrupt(self.fetch8())
        elif op == 0xCF:
            self.do_ret('iret')
        elif op == 0xE3:
            t = self.jrel8()
            if r[CX] == 0:
                self.ip = t
        elif op in (0xE4, 0xE6, 0xEC, 0xEE):
            port = self.fetch8() if op in (0xE4, 0xE6) else r[DX]
            if op in (0xE4, 0xEC) and self.port_in is not None:
                self.set8(AX, self.port_in(port))
            elif op in (0xE6, 0xEE) and self.port_out is not None:
                self.port_out(port, self.reg8(AX))
            else:
                raise Unsupported('I/O on port %04X at %04X' % (port, self.start))
        elif op == 0xE8:
            d = self.fetch16()
            self.push(self.ip)
            self.ip = (self.ip + d) & 0xFFFF
        elif op == 0xE9:
            d = self.fetch16()
            self.ip = (self.ip + d) & 0xFFFF
        elif op == 0xEB:
            self.ip = self.jrel8()
        elif op == 0xF5:
            self.cf ^= 1
        elif op in (0xF8, 0xF9):
            self.cf = op - 0xF8
        elif op in (0xFA, 0xFB):
            self.iflag = op - 0xFA
        elif op == 0xFC:
            self.df = 0
        elif op in (0xF6, 0xF7):
            size = op - 0xF5
            kind, ea = self.modrm()
            v = self.ld(ea, size)
            if kind == 0:
                self.alu(4, v, self.fetch8() if size == 1 else self.fetch16(), size)
            elif kind == 2:
                self.st(ea, size, ~v)
            elif kind == 4 and size == 1:
                p = self.reg8(AX) * v
                r[AX] = p & 0xFFFF
                self.cf = self.of = int(p > 0xFF)
            else:
                raise Unsupported('%02X /%d at %04X' % (op, kind, self.start))
        elif op in (0xFE, 0xFF):
            size = op - 0xFD
            kind, ea = self.modrm()
            if kind in (0, 1):
                cf = self.cf
                self.st(ea, size, self.alu(0 if kind == 0 else 5, self.ld(ea, size), 1, size))
                self.cf = cf
            elif kind == 2 and size == 2:
                t = self.ld(ea, 2)
                self.push(self.ip)
                self.ip = t
            elif kind == 5 and size == 2 and ea[0] == 'm':
                ip, cs = self.rd(ea[1], 2), self.rd((ea[1] + 2) & 0xFFFFF, 2)
                self.ip, self.s[CS] = ip, cs
            elif kind == 6 and size == 2:
                self.push(self.ld(ea, 2))
            else:
                raise Unsupported('%02X /%d at %04X' % (op, kind, self.start))
        else:
            raise Unsupported('opcode %02X at %04X' % (op, self.start))

    def int_call(self, n, regs, segs, ret=(0x0070, 0x0100), flags=0x0202, limit=2000000):
        """INT n as a program makes it: the registers (a dict of names) and the segments
        set, the flags, CS and IP pushed, the vector taken; run until the IRET to the
        return address. Returns the registers and segments as a dict, with 'flags'."""
        for k, v in regs.items():
            self.r[NAMES.index(k)] = v & 0xFFFF
        for k, v in segs.items():
            self.s[SEGNAMES.index(k)] = v & 0xFFFF
        self.s[CS], self.ip = ret
        self.setflags(flags)
        sp0 = self.r[SP]
        self.interrupt(n)
        k = 0
        while not (self.s[CS] == ret[0] and self.ip == ret[1]):
            self.step()
            k += 1
            if k > limit:
                raise Unsupported('no IRET in %d instructions' % limit)
        if self.r[SP] != sp0:
            raise Unsupported('SP %04X after the IRET, not %04X' % (self.r[SP], sp0))
        out = dict(zip(NAMES, self.r))
        out.update(zip(SEGNAMES, self.s))
        out['flags'] = self.flags()
        return out


def machine_self_test():
    """Machine's own checks, of the instructions INT 14h's test rests on, each against
    what the 8086 (and, for the 32-bit register, the 386) does. Returns the number of
    failures, each printed."""
    fails = 0

    def check(what, got, want):
        nonlocal fails
        if got != want:
            print('FAIL i86 Machine self-test %s: %r, expected %r' % (what, got, want))
            fails += 1

    def run(code, regs=None, segs=None, flags=0x0202, setup=None):
        m = Machine()
        m.put(0x10000, bytes(code) + b'\xCF')      # the code at 1000:0000, IRET at its end
        m.set16(0x80 * 4, 0)
        m.set16(0x80 * 4 + 2, 0x1000)
        m.s[SS], m.r[SP] = 0x2000, 0xFFF0
        if setup:
            setup(m)
        out = m.int_call(0x80, regs or {}, segs or {}, flags=flags)
        return m, out

    # MOV r16, imm16 keeps the 32-bit register's upper half; MOV r32, imm32 sets both
    m, o = run([0xB9, 0x34, 0x12], setup=lambda m: m.hi.__setitem__(CX, 0xBEEF))
    check('mov cx keeps the upper half', (m.hi[CX], o['cx']), (0xBEEF, 0x1234))
    m, o = run([0x66, 0xB9, 0x0C, 0, 0, 0], setup=lambda m: m.hi.__setitem__(CX, 0xBEEF))
    check('mov ecx', (m.hi[CX], o['cx']), (0, 12))
    # [bp+d] is in SS, [bx+d] in DS, a prefix overrides
    def mem(m):
        m.mem[0x20000 + 0x10] = 0x11
        m.mem[0x30000 + 0x10] = 0x22
        m.mem[0x40000 + 0x10] = 0x33
    m, o = run([0x8A, 0x46, 0x10, 0x8A, 0x67, 0x10, 0x2E, 0x8A, 0x4F, 0x10],
               {'bp': 0, 'bx': 0}, {'ds': 0x3000}, setup=mem)
    check('[bp] SS, [bx] DS', (o['ax'] & 0xFF, o['ax'] >> 8), (0x11, 0x22))
    check('cs: prefix', o['cx'] & 0xFF, m.mem[0x10010])
    # PUSHA and POPA in the processor's order, SP pushed as it was
    m, o = run([0x60, 0x5F, 0x5E, 0x5D, 0x5B, 0x5B, 0x5A, 0x59, 0x58],
               {'ax': 1, 'cx': 2, 'dx': 3, 'bx': 4, 'bp': 6, 'si': 7, 'di': 8})
    check('pusha', (o['di'], o['si'], o['bp'], o['bx'], o['dx'], o['cx'], o['ax']),
          (8, 7, 6, 4, 3, 2, 1))
    # REP MOVSB from DS:SI to ES:DI, CX counted down
    def src(m):
        m.put(0x30000, b'abcdef')
    m, o = run([0xFC, 0xF3, 0xA4], {'si': 0, 'di': 0, 'cx': 6}, {'ds': 0x3000, 'es': 0x4000}, setup=src)
    check('rep movsb', (bytes(m.mem[0x40000:0x40006]), o['cx'], o['si'], o['di']), (b'abcdef', 0, 6, 6))
    # SHR and SHL by CL and by 1, CF the last bit out
    m, o = run([0xD3, 0xE8, 0xD1, 0xE3, 0x9C, 0x5A], {'ax': 0x8001, 'cx': 4, 'bx': 0x8000})
    check('shr ax,cl; shl bx,1', (o['ax'], o['bx'], o['dx'] & 1), (0x0800, 0, 1))
    # SUB/SBB across 32 bits, the borrow kept
    m, o = run([0x2B, 0xC3, 0x1B, 0xD1, 0x9C, 0x5E], {'ax': 0, 'dx': 0, 'bx': 1, 'cx': 0})
    check('sub/sbb borrow', (o['ax'], o['dx'], o['si'] & 1), (0xFFFF, 0xFFFF, 1))
    # NOT r/m8 and MUL r/m8
    m, o = run([0xF6, 0xD0, 0xB4, 0x12, 0xB0, 0x10, 0xF6, 0xE4], {'ax': 0})
    check('mul ah', o['ax'], 0x120)
    # IRET puts the caller's flags back
    m, o = run([0xF9, 0xFA], flags=0x0602)
    check('iret flags', o['flags'] & 0x0601, 0x0600)
    # POP r/m16 and INC/DEC of memory keep CF
    def w(m):
        m.set16(0x30000 + 4, 0xFFFF)
    m, o = run([0xF9, 0xFF, 0x06, 4, 0, 0x9C, 0x5A], {}, {'ds': 0x3000}, setup=w)
    check('inc word [4] keeps CF', (m.get16(0x30004), o['dx'] & 1, (o['dx'] >> 6) & 1), (0, 1, 1))
    # Both forms of byte IN and OUT, keeping AH and flags.
    ports = []
    def io(m):
        m.port_in = lambda port: port >> 8 or port
        m.port_out = lambda port, value: ports.append((port, value))
    m, o = run([0xEC, 0xEE, 0xE4, 0x21, 0xE6, 0x20], {'ax': 0xAB00, 'dx': 0x1234}, setup=io)
    check('IN and OUT with DX and immediate ports',
          (o['ax'], o['flags'], ports), (0xAB21, 0x0202, [(0x1234, 0x12), (0x20, 0x21)]))
    try:
        run([0xEC])
        check('I/O needs a port callback', 'ran', 'Unsupported')
    except Unsupported:
        pass
    # Far CALL crosses segments and RETF resumes directly after the call.
    def far_code(m):
        m.put(0x30040, bytes([0x5B, 0x59, 0x51, 0x53, 0xCB]))
    m, o = run([0x9A, 0x40, 0, 0, 0x30, 0xB8, 0x34, 0x12], setup=far_code)
    check('CALL far and RETF', (o['ax'], o['bx'], o['cx']), (0x1234, 5, 0x1000))
    # Check live IF after CLI and STI, before IRET restores the caller's flags.
    m, o = run([0xFB, 0x9C, 0x58, 0xFA, 0x9C, 0x5B])
    check('STI; CLI', (o['ax'] & 0x200, o['bx'] & 0x200), (0x200, 0))
    # PUSH DS, PUSH ES, POP DS, POP ES use the current stack.
    m, o = run([0x1E, 0x06, 0x1F, 0x07], segs={'ds': 0x3000, 'es': 0x4000})
    check('segment push and pop', (o['ds'], o['es']), (0x4000, 0x3000))
    # an instruction not written is refused
    try:
        run([0x0F, 0xA2])
        check('refusal of CPUID', 'run', 'Unsupported')
    except Unsupported:
        pass
    return fails
