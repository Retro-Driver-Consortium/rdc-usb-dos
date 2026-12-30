#!/usr/bin/env python3
"""joint.py - the loader of RDCULAP.SYS and the keyboard controller part together, both as
they are in src/builtin/dos, on lapkbc.py's model of the 8042, the interrupt controllers,
the PC's keyboard and the pad (design record 0058, sections 6 and 9).

The loader's handlers (INT 08h, 09h, 15h, 28h, 74h, 19h, callcore and what they call) are
cut from rdculap.asm; the switch into the 32-bit image is a trap here, which makes a core
call of kbc.c. The queue's drain, the delivery of packets and the route checks are stubs:
tests/builtin-dos has them.

    python3 joint.py --nasm EXE --winhid DIR --platform DIR --work DIR [--src DIR]

Linux or WSL, as lapkbc.py. Test code, not a driver of this project; written new in
rdc-usb-dos."""

import argparse
import ctypes
import struct
import subprocess
import sys
from pathlib import Path

import lapkbc as L
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "builtin-dos"))
import stubs as resident  # noqa: E402

i86 = L.i86
MS, TICK, CODE = L.MS, L.TICK, L.CODE
AX, CX, DX, BX, SP, BP, SI, DI = range(8)

OURS = ('int15 int19 int28 say_owed cbx_mode cbx_bios dos_poll busy core_ok handover '
        'apm_left irq0_n old08 old09 old15 old13 old28 old2f old19 old74x call_fn '
        'call_arg call_ret common_ret core_call no_image cb kb_take indos_ptr aq_routes cleanup_mux kb_back keep_watch '
         'cbx_q aq_ask cp_state cp_left cp_had aq_off unhook_tab unhook_end ws_psp resumed ser_call ser_seen ser_note').split()


class Machine(L.Machine):
    """The 386 instructions the loader uses beside the model's: 32-bit operands with 16-bit
    addressing, MOVZX, PUSH and POP of FS and GS, REPNE SCASW, and a far call through
    memory."""
    fs = gs = 0

    def get32(self, i):
        return self.r[i] | (self.hi[i] << 16)

    def set32(self, i, v):
        self.r[i], self.hi[i] = v & 0xFFFF, (v >> 16) & 0xFFFF

    def ld32(self, ea):
        if ea[0] == 'r':
            return self.get32(ea[1])
        return self.rd(ea[1], 2) | (self.rd(ea[1] + 2, 2) << 16)

    def st32(self, ea, v):
        if ea[0] == 'r':
            self.set32(ea[1], v)
        else:
            self.wr(ea[1], 2, v)
            self.wr(ea[1] + 2, 2, v >> 16)

    def push32(self, v):
        self.push(v >> 16)
        self.push(v)

    def pop32(self):
        v = self.pop()
        return v | (self.pop() << 16)

    def alu32(self, kind, a, b):
        m, top = 0xFFFFFFFF, 0x80000000
        if kind in (0, 2):
            full = a + b + (self.cf if kind == 2 else 0)
            self.cf, v = int(full > m), full & m
            self.of = int(((a ^ v) & (b ^ v) & top) != 0)
        elif kind in (3, 5, 7):
            full = a - b - (self.cf if kind == 3 else 0)
            self.cf, v = int(full < 0), full & m
            self.of = int(((a ^ b) & (a ^ v) & top) != 0)
        else:
            v = {1: a | b, 4: a & b, 6: a ^ b}[kind]
            self.cf = self.of = 0
        self.zf, self.sf = int(v == 0), v >> 31
        return v

    def imm32(self):
        return self.fetch16() | (self.fetch16() << 16)

    def step(self):
        a = self.lin(self.s[i86.CS], self.ip)
        if a in self.traps:
            return super().step()
        ip0, over, wide = self.ip, None, False
        op = self.fetch8()
        while op in (0x26, 0x2E, 0x36, 0x3E, 0x66):
            if op == 0x66:
                wide = True
            else:
                over = {0x26: i86.ES, 0x2E: i86.CS, 0x36: i86.SS, 0x3E: i86.DS}[op]
            op = self.fetch8()
        self.segov, self.start = over, ip0
        if op == 0x0F:
            b = self.fetch8()
            if b in (0xB6, 0xB7):
                reg, ea = self.modrm()
                v = self.ld(ea, 1 if b == 0xB6 else 2)
                if wide:
                    self.set32(reg, v)
                else:
                    self.r[reg] = v
                return
            if b in (0xA0, 0xA8):
                self.push(self.fs if b == 0xA0 else self.gs)
                return
            if b in (0xA1, 0xA9):
                if b == 0xA1:
                    self.fs = self.pop()
                else:
                    self.gs = self.pop()
                return
        elif op == 0xF2 and self.mem[self.lin(self.s[i86.CS], self.ip)] == 0xAF:
            self.ip = (self.ip + 1) & 0xFFFF
            base, want = self.s[i86.ES] * 16, self.r[AX].to_bytes(2, 'little')
            while self.r[CX]:
                a = base + self.r[DI]
                got = bytes(self.mem[a:a + 2])
                self.r[CX] -= 1
                self.r[DI] = (self.r[DI] + 2) & 0xFFFF
                self.zf = int(got == want)
                if self.zf:
                    break
            return
        elif op in (0xC4, 0xC5) and not wide:
            reg, ea = self.modrm()
            self.r[reg] = self.rd(ea[1], 2)
            self.s[i86.ES if op == 0xC4 else i86.DS] = self.rd(ea[1] + 2, 2)
            return
        elif op == 0xFF and not wide:
            mod = self.mem[self.lin(self.s[i86.CS], self.ip)]
            if (mod >> 3) & 7 == 3:
                _, ea = self.modrm()
                off, seg = self.rd(ea[1], 2), self.rd(ea[1] + 2, 2)
                self.push(self.s[i86.CS])
                self.push(self.ip)
                self.s[i86.CS], self.ip = seg, off
                return
        elif wide:
            if op < 0x40 and (op & 7) in (1, 3, 5):
                kind = op >> 3
                if op & 7 == 5:
                    v = self.alu32(kind, self.get32(AX), self.imm32())
                    if kind != 7:
                        self.set32(AX, v)
                    return
                reg, ea = self.modrm()
                if op & 7 == 1:
                    v = self.alu32(kind, self.ld32(ea), self.get32(reg))
                    if kind != 7:
                        self.st32(ea, v)
                else:
                    v = self.alu32(kind, self.get32(reg), self.ld32(ea))
                    if kind != 7:
                        self.set32(reg, v)
                return
            if op in (0x81, 0x83):
                kind, ea = self.modrm()
                if op == 0x81:
                    imm = self.imm32()
                else:
                    imm = self.fetch8()
                    imm |= 0xFFFFFF00 if imm & 0x80 else 0
                v = self.alu32(kind, self.ld32(ea), imm)
                if kind != 7:
                    self.st32(ea, v)
                return
            if op in (0x89, 0x8B):
                reg, ea = self.modrm()
                if op == 0x89:
                    self.st32(ea, self.get32(reg))
                else:
                    self.set32(reg, self.ld32(ea))
                return
            if op in (0xA1, 0xA3):
                off = self.fetch16()
                seg = self.s[over if over is not None else i86.DS]
                ea = ('m', self.lin(seg, off), off)
                if op == 0xA1:
                    self.set32(AX, self.ld32(ea))
                else:
                    self.st32(ea, self.get32(AX))
                return
            if op == 0x85:
                reg, ea = self.modrm()
                self.alu32(4, self.ld32(ea), self.get32(reg))
                return
            if op == 0xA9:
                self.alu32(4, self.get32(AX), self.imm32())
                return
            if op == 0xC1:
                kind, ea = self.modrm()
                n, v = self.fetch8() & 31, self.ld32(ea)
                if kind not in (4, 5):
                    raise i86.Unsupported('shift /%d at %04X' % (kind, ip0))
                if n:
                    self.cf = (v >> (32 - n if kind == 4 else n - 1)) & 1
                    v = (v << n if kind == 4 else v >> n) & 0xFFFFFFFF
                    self.zf, self.sf, self.of = int(v == 0), v >> 31, 0
                    self.st32(ea, v)
                return
            if op == 0xC7:
                _, ea = self.modrm()
                self.st32(ea, self.imm32())
                return
            if op == 0x8F:
                _, ea = self.modrm()
                self.st32(ea, self.pop32())
                return
            if op == 0xFF:
                kind, ea = self.modrm()
                if kind in (0, 1):
                    cf = self.cf
                    self.st32(ea, self.alu32(0 if kind == 0 else 5, self.ld32(ea), 1))
                    self.cf = cf
                    return
                if kind == 6:
                    self.push32(self.ld32(ea))
                    return
            if 0xB8 <= op <= 0xBF:
                self.set32(op & 7, self.imm32())
                return
            if 0x50 <= op <= 0x57:
                self.push32(self.get32(op & 7))
                return
            if 0x58 <= op <= 0x5F:
                self.set32(op & 7, self.pop32())
                return
            if op == 0x60:
                sp = self.get32(SP)
                for i in range(8):
                    self.push32(sp if i == SP else self.get32(i))
                return
            if op == 0x61:
                for i in (DI, SI, BP, SP, BX, DX, CX, AX):
                    v = self.pop32()
                    if i != SP:
                        self.set32(i, v)
                return
        if wide:
            raise i86.Unsupported("32-bit %02X at %04X" % (op, ip0))
        self.ip = ip0
        return super().step()


def between(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


def source(src):
    text = resident.places((src / 'rdculap.asm').read_text(encoding='ascii'))
    head = text.split('; device header', 1)[0]
    data = between(text, 'hdr:    dd -1', '; CF set on an 8086/80186')
    call = between(text, '\ncallcore:', '; 16-bit protected-mode')
    a = call.index('..@cc_switch:')
    b = call.index('.unavailable:', a)
    call = (call[:a] + '..@cc_switch:\n        cmp byte [cs:no_image], 0\n'
            '        jne .unavailable\n        jmp core_call\n' + call[b:])
    parts = [
        head,
        between(text, 'kb_open:\n', '; callcore: EAX'),
        call,
        between(text, 'common_ret:\n', '; A20 must be on'),
        between(text, '\nint15:\n', '; DOS discovery and inherited'),
        between(text, '\nint08:\n', '; packets of the core'),
        'int2f:\n' + between(text, '.wsnotice:\n', '.wsmessage db'),
        between(text, 'indos_ptr       dd 0', '; Also retained by inert'),
        data,
    ]
    stubs = """
int2f.wxresume:                         ; what 1606h does; tests/builtin-dos/routes.py runs it
        inc byte [cs:resumed]
        mov byte [cs:handover], 0
        mov byte [cs:dos_poll], 1
        ret
resumed db 0
win30enh db 0
keys_first:
strategy:
interrupt:
.asked:
rm_real:
kq_drain:
aux_deliver:
publish_routes:
resume_dos:
probe15:
ring_idle_retry:
        ret
irq12_route:                            ; this driver's own vector, or a proved one
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, cs
        cmp [74h*4+2], ax
        pop ds
        pop eax
        jne cp_known
        clc
        ret
core_call:
        hlt
no_image db 0
ser_seen db 0                           ; stands for ser_restart
ser_note:
        mov byte [cs:ser_seen], 1
        ret
a20_enable:
        clc
        ret
a20_restore:
        ret
cleanup_mux:
        iret
print:  ret
msg_no_take db 0
kb_take:
old74x:
reader: ret
clk_m3  db 0
clk_begin:
        ret
clk_step:
        ret
peer_block:
%include "rdculapk.inc"
resident_end:
%include "rdculapj.inc"
initbuf:                                ; init_fits asks for the file's end
is386:  ret
image_end:
"""
    body = '\n'.join(parts)
    return body.replace('%include "hidid.inc"', '') + stubs


def build(args, src):
    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    lib = L.build(args, src)[1]                 # kbc.c's library, with lapkbc's own names
    L.NAMES = L.NAMES + [n for n in OURS if n not in L.NAMES]
    text = source(src)
    table = ('entries:\n        dw %s\n'
             % ', '.join('kbi_start' if n == 'kbi_start_at' else 'old74' if n == 'old74' else n
                         for n in L.NAMES))
    marker = '; ---------------------------------------------------------------------------\n'
    text = text.replace(marker, marker + table, 1) if marker in text else table + text
    (work / 'joint.asm').write_text(text, encoding='ascii')
    w, p = Path(args.winhid) / 'src', Path(args.platform) / 'src'
    subprocess.run([args.nasm, '-f', 'bin', '-DOPT_NOKBC=0x400', '-DOPT2_NOPS2=0x400',
                    '-DOPT2_NOTP=0x1000', '-I%s/' % src, '-I%s/include/' % w,
                    '-I%s/host/9x/inc/' % p, '-o', str(work / 'joint.bin'),
                    str(work / 'joint.asm')], check=True)
    return (work / 'joint.bin').read_bytes(), lib


class Model(L.Model):
    asking = False          # the image allows the question (rdculapd.c, aux_chain)
    steps = 1500000         # of a handler, before it is said not to return
    old_ms = 100            # the old INT 08h's time, in microseconds

    def __init__(self, image, lib):
        L.Machine, keep = Machine, L.Machine
        try:
            super().__init__(image, lib)
        finally:
            L.Machine = keep
        L.current = self
        self.image = image
        lib.host_reset()
        m = self.m
        self.screen = ''
        self.core_calls = []
        self.core_command = None
        m.traps[CODE * 16 + self.at['core_call']] = self.core_call
        m.traps[0xF0000 + 0x300] = self.old08
        m.traps[0xF0000 + 0x400] = self.old_iret
        m.traps[0xF0000 + 0x500] = self.video
        m.set16(0x10 * 4, 0x500)
        m.set16(0x10 * 4 + 2, 0xF000)
        for name, off in (('old08', 0x300), ('old09', 0x800), ('old13', 0x400),
                          ('old15', 0x600), ('old28', 0x400), ('old2f', 0x400),
                          ('old19', 0x700)):
            self.set(name, off, 2)
            self.set(name, 0xF000, 2, 2)
        m.traps[0xF0000 + 0x600] = self.bios15
        m.set16(0x413, 640)
        self.set('indos_ptr', 0x801, 2)                 # DOS's flags, both clear
        self.set('indos_ptr', 0x0300, 2, 2)
        for name, v in (('core_ok', 1), ('dos_poll', 1)):
            self.set(name, v)
        self.vectors = {8: 'int08', 9: 'int09', 0x15: 'int15', 0x19: 'int19', 0x28: 'int28',
                        0x74: 'int74'}
        for n, name in self.vectors.items():
            if name:
                m.set16(n * 4, self.at[name])
                m.set16(n * 4 + 2, CODE)

    def set(self, name, v, size=1, off=0):
        a = CODE * 16 + self.at[name] + off
        self.m.mem[a:a + size] = v.to_bytes(size, 'little')

    def get(self, name, size=1, off=0):
        a = CODE * 16 + self.at[name] + off
        return int.from_bytes(self.m.mem[a:a + size], 'little')

    # ---- traps
    def old08(self, m):
        """The handler below ours: it ends the interrupt and takes its time."""
        m.port_out(0x20, 0x20)
        for _ in range(self.old_ms * MS // 1000 // 8 + 1):
            self.t += 8
            self.update()
        return 'iret'

    def old_iret(self, m):
        return 'iret'

    bios_fail = bios_event = 0

    def bios15(self, m):
        flags = m.lin(m.s[i86.SS], m.r[SP] + 4)
        m.mem[flags] = (m.mem[flags] & 0xFE) | self.bios_fail
        if self.bios_event:
            m.r[BX] = self.bios_event
        return 'iret'

    def video(self, m):
        if m.r[AX] >> 8 == 0x0E:
            self.screen += chr(m.r[AX] & 0xFF)
        else:
            m.r[AX] = 3
        return 'iret'

    def core_call(self, m):
        """The image: the loader's frame is left, the call made through kbc.c."""
        self.core_calls.append((self.get('call_fn', 4), self.get('call_arg', 4)))
        if self.core_command is not None:
            base = CODE * 16 + self.at['kbk_shared']
            shared = (ctypes.c_ubyte * 6).in_dll(self.lib, 'host_shared')
            shared[:] = m.mem[base:base + 6]
            self.lib.host_command(self.core_command)
            m.mem[base + 3:base + 6] = bytes(shared[3:6])
        if self.asking and self.get('cp_state') == 0:
            self.set('aq_ask', 1)
        self.set('call_ret', 0, 4)
        m.ip = self.at['common_ret']
        m.push(m.ip)
        return 'ret'

    def int_(self, name, **regs):
        """A software interrupt made to the handler 'name', flags returned."""
        m = self.m
        saved = (m.s[i86.CS], m.ip, m.iflag, list(m.r))
        for k, v in regs.items():
            m.r[i86.NAMES.index(k)] = v
        sp = m.r[SP]
        m.s[i86.CS], m.ip = CODE, L.RET
        m.iflag = 1
        m.push(m.flags())
        m.push(CODE)
        m.push(L.RET)
        m.iflag = 0
        m.ip = self.at[name]
        n = 0
        while not (m.r[SP] == sp and m.ip == L.RET and m.s[i86.CS] == CODE):
            if m.s[i86.CS] == 0xF000 and m.ip == 0x700:
                m.r[SP] = sp
                break
            self.one()
            n += 1
            if n > self.steps:
                raise L.Stop('%s did not return' % name)
        cf = m.cf
        m.s[i86.CS], m.ip, m.iflag = saved[0], saved[1], saved[2]
        m.r = saved[3]
        return cf

    def arm(self, ours=True):
        """CONFIG.SYS: the start through the real controller part, then the pad streaming
        (ours: in its own protocol, its bytes queued for the core)."""
        L.core_begin(self)
        if not L.start(self):
            raise L.Stop('the start failed')
        self.stream = False
        self.idle(100)
        if ours:
            self.set('cbx_mode', 1)


def mouse(md, rate, seconds):
    """A plain mouse moved: 'rate' reports of three bytes a second."""
    period = 1193182 // rate
    md.pq += [(md.t + n * period + k * 900, 0x08)
              for n in range(int(rate * seconds)) for k in range(3)]


def check(md, what, good):
    if not good:
        md.bad.append(what)


# ---- the cases

def bios_mouse(md):
    """A plain mouse left to the BIOS, moved at rates off the nominal ones while the handler
    below INT 08h takes its time: nothing trips."""
    md.arm(ours=False)
    for rate, us in ((91, 300), (111, 300), (200, 100)):
        md.old_ms = us
        mouse(md, rate, 14)
        md.idle(14500)
        check(md, 'tripped at %d reports a second (state %02X)' % (rate, md.flag(1)),
              not md.flag(1) & 3)
        if md.bad:
            return


def queued_pad(md):
    """The pad in its own protocol: IRQ 12 queues its bytes and nothing trips."""
    md.arm()
    md.stream = True
    md.idle(2000)
    md.stream = False
    check(md, 'tripped (state %02X)' % md.flag(1), not md.flag(1) & 3)


def no_image(md):
    """A memory manager loaded after the driver: the image cannot be entered. Within two
    seconds the driver stands down, and says so once at DOS's idle call."""
    md.arm()
    md.set('no_image', 1)
    md.stream = True
    md.idle(2000)
    check(md, 'not stood down (state %02X)' % md.flag(1), md.flag(1) & 1)
    md.int_('int28')
    md.int_('int28')
    check(md, 'the line is said %d times' % md.screen.count('built-in pad off'),
          md.screen.count('built-in pad off') == 1)


def no_image_bios_mouse(md):
    """The same with a pad left to the BIOS: it keeps working, and nothing is said."""
    md.arm(ours=False)
    md.set('no_image', 1)
    mouse(md, 80, 2)
    md.idle(2500)
    md.int_('int28')
    check(md, 'stood down (state %02X)' % md.flag(1), not md.flag(1) & 1 and not md.screen)


def int19(md):
    """INT 19h: every vector that pointed here goes back, IRQ 12's mask as found and the port off, so
    that a pad left streaming cannot fill the controller's buffer under the next system. So do
    the copies another program has saved, as MS-DOS's stacks do, at odd addresses too and
    across two of the pieces the search is made in."""
    md.arm()
    md.core_command = None
    saved = {0x13298: 8, 0x132A1: 9, 0x0FEFE: 0x74, 0x9FFF7: 0x15, 0x9FFFC + 0: 0x28}
    for a, n in saved.items():
        md.m.mem[a:a + 4] = md.m.mem[n * 4:n * 4 + 4]
    near = bytes(md.m.mem[0x24:0x26]) + struct.pack('<H', CODE + 1)
    md.m.mem[0x14000:0x14004] = near            # another segment: not ours
    md.int_('int19')
    md.stream = md.stubborn = True
    for n in (8, 0x15, 0x28, 0x74):
        check(md, 'INT %02Xh still points at the driver' % n, md.m.get16(n * 4 + 2) != CODE)
    for a, n in saved.items():
        check(md, 'the copy of INT %02Xh at %05X is not put back' % (n, a),
              md.m.mem[a:a + 4] == md.m.mem[n * 4:n * 4 + 4])
    check(md, 'another segment\'s pointer is changed', bytes(md.m.mem[0x14000:0x14004]) == near)
    check(md, 'IRQ 12 is left masked: the BIOS had it open', not md.imr2 & 0x10)
    check(md, 'the pad\'s port is on', md.ccb & 0x20)


def int19_other_handler(md):
    """INT 19h with a program's INT 74h handler over the driver's, which reads port 60h
    whatever is there; an IRQ 12 latched, IRQ 1 masked and a Shift's release waiting."""
    md.arm()
    md.typing = False
    md.idle(100)
    other_handler(md, eats=True)
    md.imr1 |= 2
    md.kq.append((0xAA, md.t, 'key'))
    md.sent.append(0xAA)
    md.kbd_start(True)
    md.t += 2 * MS
    md.update()
    md.irr12 = True
    md.int_('int19')
    check(md, 'IRQ 12 is still latched', not md.irr12)
    check(md, 'the program\'s vector is changed', md.m.get16(0x74 * 4 + 2) == 0x1800)
    md.imr1 &= ~2
    md.idle(100)
    check(md, 'the release is lost', md.got[-1:] == [0xAA])


def int19_in_a_dos_box(md):
    """INT 19h in a DOS box of Windows' enhanced mode: the box's own vectors go back. What
    lies in the memory every box shares stays, and the controller is Windows'."""
    md.arm()
    md.typing = False
    md.idle(100)
    kept = bytes(md.m.mem[0x24:0x28])
    md.m.mem[0x13298:0x1329C] = kept
    md.m.mem[0x202:0x206] = kept            # halves of two vectors of others
    md.set('handover', 1)
    md.set('ser_call', md.at['ser_note'], 2)
    n = len(md.sigs)
    md.int_('int19')
    for vector in (8, 9, 0x15, 0x28, 0x74):
        check(md, 'INT %02Xh still points at the driver' % vector, md.m.get16(vector * 4 + 2) != CODE)
    check(md, 'two vectors of others are changed', bytes(md.m.mem[0x202:0x206]) == kept)
    check(md, 'another box\'s chain is changed', bytes(md.m.mem[0x13298:0x1329C]) == kept)
    check(md, 'ports used: %r' % md.sigs[n:][:3], not any(s[1] for s in md.sigs[n:]))
    check(md, 'the serial port is put back, which is Windows\'', not md.get('ser_seen'))
    md.set('handover', 0)
    # no handler's offset stands in the driver's own table as it is
    size = md.at['unhook_end'] - md.at['unhook_tab']
    table = {md.get('unhook_tab', 2, k) for k in range(2, size, 4)}
    check(md, 'the table can match itself', size == 44 and
          not table & {md.at[name] for name in ('int08', 'int09', 'int15', 'int19', 'int28', 'int74')})


def int19_masked(md):
    """A PC that had IRQ 12 masked before the driver has it masked at INT 19h again. Bytes
    like a pointer that reach past 640 KB, into the display's memory, stay as they are."""
    md.imr2 |= 0x10
    md.arm()
    md.set('ser_call', md.at['ser_note'], 2)
    across = bytes(md.m.mem[0x24:0x28])
    md.m.mem[0x9FFFD:0xA0001] = across
    empty = bytes([0xFF, 0xFF, CODE & 255, CODE >> 8])      # the serial screen's row, not filled
    md.m.mem[0x30000:0x30004] = empty
    md.int_('int19')
    check(md, 'the display\'s memory is written', bytes(md.m.mem[0x9FFFD:0xA0001]) == across)
    check(md, 'an empty row is used', bytes(md.m.mem[0x30000:0x30004]) == empty)
    check(md, 'IRQ 12 is left open', md.imr2 & 0x10)
    check(md, 'the serial port is not put back', md.get('ser_seen'))


def int19_busy(md):
    """INT 19h while the controller is slow to take a command: the watch stays until the
    keyboard is on and the pad's port off."""
    md.arm()
    md.stuck_until = md.excuse = md.t + 700 * MS
    md.int_('int19')
    check(md, 'the port is on', md.ccb & 0x20)


def int19_in_service(md):
    """INT 19h from a timer hook, IRQ 0 in service and an IRQ 12 latched: that IRQ is ended
    before its handler goes."""
    md.arm()
    md.isr0 = True
    md.irr12 = True
    md.int_('int19')
    check(md, 'IRQ 12 is still latched', not md.irr12 and not md.isr12)


def int19_no_port(md):
    """INT 19h in a driver that stays with its timer hook alone, the controller still busy
    with a key's ADh: the AEh is sent before the hooks go, and nothing else is; the hook a
    failed start leaves on INT 2Fh goes too."""
    md.typing = False
    md.ibf = [0x64, 0xAD, md.t + 4]
    md.stuck_until = md.excuse = md.t + 400 * MS
    md.call('kbi_start')
    cf = md.call('kbi_end', ax=1)[0]
    check(md, 'the driver unloads with an AEh owed', cf)
    md.set('core_ok', 0)
    md.set('keep_watch', 1)
    md.m.set16(0x2F * 4, md.at['cleanup_mux'])
    md.m.set16(0x2F * 4 + 2, CODE)
    masks = md.imr1, md.imr2
    n = len(md.sigs)
    md.int_('int19')
    sent = [s[2] for s in md.sigs[n:] if s[0] == 0x64 and s[1]]
    check(md, 'sent %r' % sent, sent == [0xAE])
    md.idle(100)
    check(md, 'the keyboard is off', not md.ccb & 0x10)
    check(md, 'INT 2Fh still points at the driver', md.m.get16(0x2F * 4 + 2) != CODE)
    check(md, 'the interrupt masks are changed', (md.imr1, md.imr2) == masks)


def int19_trip(md):
    """INT 19h within the second after a trip, its last tick pending: the port stays off."""
    md.arm()
    md.m.mem[CODE * 16 + md.at['kbk_shared'] + 1] |= 2
    md.set('kb_back', 1)
    md.irr0 = True
    md.int_('int19')
    md.idle(20)
    check(md, 'the port is on', md.ccb & 0x20)


def int19_cascade(md):
    """The second interrupt controller's line masked by a program, an IRQ 12 latched."""
    md.arm()
    md.imr1 |= 4
    md.irr12 = True
    md.int_('int19')
    check(md, 'IRQ 12 is still latched', not md.irr12)
    check(md, 'the first controller\'s mask is changed', md.imr1 & 4)


def int19_key(md):
    """A key waits at INT 19h and the controller stands still at any of its steps: a BIOS
    that gives its AEh up, in the last window as well, leaves nothing behind."""
    for variant, fault, name in (('biosad', 'stuck5', 5), ('biosgive', 'stuck30', 30)):
        for at in range(60):
            one = Model(md.image, md.lib)
            one.variant.add(variant)
            one.biosad = True
            one.arm()
            one.typing = False
            one.idle(50)
            one.m.iflag = 0
            one.kq.append((0xAA, one.t, 'key'))         # a Shift let go, and nothing after
            one.sent.append(0xAA)
            one.kbd_start(True)
            one.update()
            one.fault = (one.accesses + at, fault)
            one.int_('int19')
            one.stuck_until, one.fault = 0, None    # what the BIOS loses from here is not ours
            one.idle(700)
            md.bad += one.bad
            if one.ccb & 0x10:
                md.bad.append('%s, %s at step %d: the keyboard is off' % (variant, fault, at))
    L.current = md


def int19_dead(md):
    """A controller that takes nothing for 12 seconds, a key's ADh in it, IRQ 0 masked: INT
    19h goes on after ten, and the keyboard is on once the controller is back."""
    md.arm()
    md.typing = False
    md.idle(50)
    md.imr1 |= 1
    md.ibf = [0x64, 0xAD, md.t + 4]
    t = md.t
    md.stuck_until = md.excuse = t + 12000 * MS
    md.steps = 20000000
    md.int_('int19')
    if md.t - t > 10500 * MS:
        md.bad.append('INT 19h went on after %d ms' % ((md.t - t) // MS))
    md.bad = [b for b in md.bad if not b.startswith('AE written')]
    md.idle(2500)
    check(md, 'the keyboard is off after the controller is back', not md.ccb & 0x10)


def int19_ebda(md):
    """The BIOS has kept the last kilobyte for its own data: nothing in it is changed, and a
    pointer that ends just below it is."""
    md.arm()
    md.m.set16(0x413, 639)
    like = bytes(md.m.mem[0x24:0x28])
    md.m.mem[0x9FC00:0x9FC04] = like
    md.m.mem[0x9FBFC:0x9FC00] = like
    md.int_('int19')
    check(md, 'the BIOS\'s data is changed', bytes(md.m.mem[0x9FC00:0x9FC04]) == like)
    check(md, 'the last pointer is not put back', md.m.mem[0x9FBFC:0x9FC00] == md.m.mem[0x24:0x28])


def int19_latched(md):
    """An IRQ 12 latched at INT 19h is ended before its handler goes: unmasked later, with
    a key waiting, it does not reach the BIOS."""
    md.arm()
    md.imr2 |= 0x10
    md.irr12 = True
    md.int_('int19')
    check(md, 'IRQ 12 is still latched', not md.irr12)


def apm(md, ax, bx, cx):
    md.arm()
    md.set('aq_routes', 1)
    md.int_('int15', ax=ax, bx=bx, cx=cx)
    md.core_calls = []
    md.idle(300)
    check(md, 'the pad is not set up again: %r' % md.core_calls[:4],
          (4, 4) in md.core_calls and md.core_calls.count((4, 4)) == 1)


def apm_suspend(md):
    """APM's 5307h returns after the resume: the pad is set up again."""
    apm(md, 0x5307, 1, 2)


def apm_resume_event(md):
    """A resume event from 530Bh does the same."""
    md.bios_event = 3
    apm(md, 0x530B, 0, 0)


def apm_refused(md):
    """A suspend the BIOS refuses, and a route that is another's: nothing is touched."""
    md.arm()
    md.set('aq_routes', 1)
    md.bios_fail = 1
    md.int_('int15', ax=0x5307, bx=1, cx=2)
    md.core_calls = []
    md.idle(300)
    check(md, 'a refused suspend sets the pad up again', (4, 4) not in md.core_calls)
    md.bios_fail = 0
    md.set('aq_routes', 2)
    md.int_('int15', ax=0x5307, bx=1, cx=2)
    md.idle(300)
    check(md, 'the pad is taken from another owner', (4, 4) not in md.core_calls
          and not md.imr2 & 0x10 and not md.ccb & 0x20)


def other_handler(md, eats=False):
    """Another program's INT 74h handler over the driver's, which says nothing of itself."""
    below = bytes(md.m.mem[0x74 * 4:0x74 * 4 + 4])
    code = b'\x50\xE4\x60\xB0\x20\xE6\xA0\xE6\x20\x58\xCF' if eats else b'\x2E\xFF\x2E\x05\x00' + below
    md.m.mem[0x18000:0x18000 + len(code)] = code
    md.m.set16(0x74 * 4, 0)
    md.m.set16(0x74 * 4 + 2, 0x1800)


def question(md):
    """The pad is asked whether its bytes come through another program's handler, while the
    PC's keyboard types without a pause: every key arrives, and in time, whatever the
    controller, the pad or the BIOS does at any step of it, and at any place of the keys
    against the tick. The answer comes, or half a second goes by; no step of it waits."""
    faults = [(v, None, at) for v in L.VARIANTS for at in range(0, 55, 5)]
    faults += [(v, f, at) for v in ((), ('bioswait',), ('fast',)) for at in range(0, 34)
               for f in ('key', 'keys', 'stuck5', 'stuck30', 'slow3', 'pad_byte', 'pad_ignore', 'pad_late',
                         'pad_stream', 'mask12', 'bios_ae', 'led')]
    faults += [((), 'stuck300', at) for at in range(34)]
    for variant, fault, at in faults:
        one = Model(md.image, md.lib)
        one.variant |= set(variant)
        one.biosad = bool(one.variant & {'biosad', 'bioswait', 'biosgive'})
        one.arm()
        other_handler(one)
        one.idle(170)                           # three ticks without a byte of the pad
        one.set('cbx_q', 0, 64)
        one.asking = True
        if fault:
            one.fault = (one.accesses + at, fault)
        else:
            one.next_key += at * MS
        one.max_off = 0
        n = len(one.sigs)
        one.idle(1000)
        name = '%s, %s at %d: ' % ('+'.join(variant) or 'plain', fault, at)
        sent = [s[2] for s in one.sigs[n:] if s[1] and s[0] in (0x60, 0x64)]
        if not fault:
            check(one, 'asked %d times' % sent.count(0xD4), sent.count(0xD4) == 1)
            check(one, 'not proved (state %d)' % one.get('cp_state'), one.get('cp_state') == 2)
            check(one, 'the answer was kept', 0xFA not in one.get('cbx_q', 64).to_bytes(64, 'little'))
        check(one, 'interrupts off for %d ms' % (one.max_off // MS), one.max_off < 30 * MS)
        one.asking = one.stream = one.stubborn = False
        one.typing = False
        one.idle(1200)
        L.judge(one)
        md.bad += [name + b for b in one.bad if fault not in ('stuck30', 'stuck300') or 'came after' not in b][:2]
    L.current = md


def question_eaten(md):
    """The other handler keeps the answer: lost, half a second later, and no key with it."""
    for at in range(0, 55, 5):
        one = Model(md.image, md.lib)
        one.arm()
        one.next_key += at * MS
        other_handler(one, eats=True)
        one.asking = True
        one.idle(800)
        md.bad += one.bad
        check(md, 'state %d' % one.get('cp_state'), one.get('cp_state') == 3)
        one.typing = False
        one.idle(1200)
        L.judge(one)
        md.bad += one.bad
    L.current = md


def reports_on_again(md):
    """A program has switched the pad's reports off; the core sets the pad up again."""
    md.arm()
    md.set('aq_off', 1)
    md.idle(200)
    check(md, 'cleared by a poll that wrote nothing', md.get('aq_off'))
    md.core_command = 0xF4
    md.idle(120)
    md.core_command = None
    check(md, 'not cleared by a set-up', not md.get('aq_off'))


CASES = (question, question_eaten, reports_on_again, int19_other_handler, int19_in_a_dos_box, bios_mouse, queued_pad, no_image, no_image_bios_mouse, int19, int19_masked, int19_busy, int19_in_service, int19_no_port,
         int19_trip, int19_cascade, int19_ebda, int19_key, int19_dead,
         int19_latched, apm_suspend, apm_resume_event, apm_refused)


def win_gone(md):
    """Windows ended without a 1606h: at the prompt the pad is taken again, after two answers
    at least a second apart, and only there."""
    md.arm()
    md.idle(100)
    md.set('cbx_mode', 0)
    md.set('handover', 1)
    md.set('dos_poll', 0)
    md.set('ws_psp', 0x1234, 2)
    for psp, enhanced, what in ((0x1234, False, "in Windows' loader"), (0x500, True, 'in Windows')):
        md.psp, md.enhanced = psp, enhanced
        for _ in range(5):
            md.int_('int28')
            md.idle(1100)
        check(md, 'the pad taken %s' % what, md.get('resumed') == 0)
    md.enhanced = False
    asked = md.asked
    for _ in range(8):
        md.int_('int28')
        md.idle(50)
    check(md, 'asked more than once a second', md.asked - asked <= 1)
    check(md, 'one answer is enough', md.get('resumed') == 0)
    md.idle(1000)
    md.int_('int28')
    check(md, 'the pad is not taken at the prompt', md.get('resumed') == 1)
    md.idle(1200)
    md.int_('int28')
    check(md, 'taken again and again', md.get('resumed') == 1)


CASES = CASES + (win_gone,)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--nasm', default='nasm')
    ap.add_argument('--winhid', required=True)
    ap.add_argument('--platform', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--src', default=str(L.REPO / 'src' / 'builtin' / 'dos'))
    ap.add_argument('--case', action='append')
    args = ap.parse_args()
    image, lib = build(args, Path(args.src))
    fails = n = 0
    for case in CASES:
        if args.case and case.__name__ not in args.case:
            continue
        n += 1
        md = Model(image, lib)
        try:
            case(md)
            md.typing = False
            md.idle(1200)
            L.judge(md)
        except (L.Stop, i86.Unsupported) as e:
            md.bad.append(str(e))
        if md.bad:
            fails += 1
            print('FAIL case %s: %s' % (case.__name__, '; '.join(md.bad[:3])))
        else:
            print('ok case %s' % case.__name__, flush=True)
    print('%d cases, %d failures' % (n, fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
