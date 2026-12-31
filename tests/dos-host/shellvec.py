#!/usr/bin/env python3
"""shellvec.py - the host test of routines of RDCUDOS.SYS: A20 opened and put back by
port 92h, the flags INT 13h's counting hook gives its caller, and the processor tested at
INIT (design record 0013, sections 3.1 to 3.3); A20 at the BIOS's timer (record 0066); the bound of the boot loop at INIT (design
record 0002, sections 4.3 and 4.45); and the resident part's three waits on the BIOS tick,
the APM stop's bound, the test of a resume after this driver's own suspend and the gate
after a Ctrl+Alt+Del (design record 0002, sections 4.15 and 4.46; design record 0019).

Test code, not a driver of this project; written new in rdc-usb-dos. The routines are the
driver's own: the lines of src/dos/rdcudos.asm from one label to another are written to a
work folder and assembled by NASM between this test's stubs, with src/dos/rdcu386.inc
whole, and the bytes are run by the interpreter below, one megabyte of memory and the
16-bit instructions those lines are assembled to. An instruction outside that set stops the
run. The processor is a model of FLAGS bits 12 to 15 (an 8086 reads them 1, a 286 in real
mode 0; a 386 holds bits 12 to 14, in V86 mode bit 14 with bits 12 and 13 as the monitor has
them), and the 8086 and the 286 stop the run at any byte that begins an instruction of a 386.

The boot loop's lines, from src/dos/rdcuinit.inc, are assembled between stubs of their own
and run by rm386.py's interpreter of the 386's real mode (tests/boot), since they use the
32-bit registers. The stub's timer entry answers "booted", "USB not started" or never, and
each of its calls moves the BIOS tick at 0:046Ch on (or every second call does), set back
to 0 at midnight (1800B0h ticks) with 0:0470h set, as the BIOS does; cases start just
before midnight, and two have the count set back or forward by a program. A wait that never
ends must take its bound's calls exactly (182, about 10 s, less what a program set forward),
and the line, the units and the flags must be those the routine gives.
An IRQ plan must hook the vectors once, set irq_kept before the next timer call and
continue the boot. A repeated plan follows the ordinary wait path.

The resident part's lines, from src/dos/rdcures.inc (the tick count read and counted,
apm_stop_body, rdcu_apm15, rdcu_rst_gate and apm_resume), are assembled between a third stub and run
the same way: the stop's timer entry answers "stopped", "refused" or never, with the tick
moved on at each call. The first accepted stop call carries NEWSTOP, with refused
calls retried with NEWSTOP still set. The gate is called once a tick after its count
was started. A resume event comes a given number of ticks after the end of this driver's
own suspend.
Each runs across midnight, at its first tick, at its bound's last tick and the one before
it, and with the count set back or forward by a program: the stop must end at its bound's
call exactly and be late, the gate open at its 18th tick and owe the start, and a resume
within 91 ticks be taken as this driver's own, one at 91 or later, or an hour later on the
same 16-bit count, as a suspend not seen. The suspend and resume paths measure the
serial fence during the nested stop, in the BIOS and at the start (record 0016, section 13.7).

    python shellvec.py --nasm EXE --work DIR

The test is run on the lines as they are, then on altered copies of them, each of which must
fail. Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOS = os.path.normpath(os.path.join(HERE, "..", "..", "src", "dos"))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "boot")))
sys.path.insert(0, os.path.dirname(HERE))
import altpar  # noqa: E402
import rm386  # noqa: E402

CF, PF, AF, ZF, SF, TF, IF, DF, OF = 0x1, 0x4, 0x10, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800
ARITH = CF | PF | AF | ZF | SF | OF
AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS = range(4)

STUB = """
%define RDCU_API_V09 0
        bits 16
        org 0
        jmp stop                        ; offset 0, never run
t_strategy      dw strategy
t_interrupt     dw interrupt
t_int13         dw int13
t_enable        dw a20_enable
t_restore       dw a20_restore
t_msg           dw msg_no386
t_at386         dw at386
t_discard       dw cpu_386
t_kq_drain      dw kq_drain
t_kq_head       dw kq_head
t_kq_stop       dw stop
t_tick          dw tick
t_old08         dw old08
reqptr          dd 0
                times 3 dd 0            ; the pairs broken into (rdcudos.asm, req_keep)
old13           dd 0
xmsentry        dd 0
in13            db 0
a20_local       db 0
a20_p92         db 0
irq_onstk       db 0
apm_noxms       db 0
rq_onstk        db 0
old08           dd 0                    ; INIT's route word (init_fits)
rq_ss           dw 0
rq_sp           dw 0
ho_route        dw 0                    ; the DOS route (rdcuwin.inc)
ho_winver       dw 0                    ; 1605h's DI (rdcuwin.inc)
RDCU_ROUTE_DOS  equ 0
RDHO_RESULT.v86_entry equ 0
ho_result       dd 0                    ; no V86 entry (rdcuwin.inc)
rdcu_vxd_here:  cmp byte [cs:ho_result], 0    ; ZF: no driver in Windows to call
                ret
msg_no386       db '$'
stop:   hlt
rdcu_req_nready: hlt                    ; the closed route's answer, not run here
        align 2
                times 256 db 0
rq_stack_top:
cb:
kq_head         db 0
kq_tail         db 0
KQLEN           equ 20
kq              times KQLEN dw 0
CB_KQHEAD       equ kq_head - cb
CB_KQTAIL       equ kq_tail - cb
CB_KQ           equ kq - cb
kbc_hold        db 0
kq_e0           db 0
"""

# the boot loop's stub: the names it uses beside its own; the table at offset 0
BOOT_STUB = """
        bits 16
        cpu 386
        org 0
%define DRVNAME         'RDCUDOS'
RDCU_E_TIMER    equ 2
CB_NUNITS       equ 0
CB_SLOTREQ      equ 2
t_boot          dw rdcu_usbboot
t_calls         dw boot_calls
t_cb            dw cb
t_stop          dw stop
t_ldr           dw ldr_on
t_more          dw ldr_bootmore
t_irq           dw irq_kept
cb              db 0EEh, 0EEh, 0, 0
sum_buf         db 'SUMMARY', 0
irq_kept        db 0
ldr_on          db 0                    ; the loader's state (record 0017, section 10.5), set by the case: 2 stopped for this driver
ldr_bootmore:   hlt                     ; the hand-off's target: a stop of the interpreter, not run (its own 1092-tick wait is
                                        ; in the real routine, which this model does not assemble)
rdcu_timed:     int 0F0h
                ret
rdcu_irq_hook:  int 0F4h
                ret
print:          int 0F1h
                ret
rp_eol:         int 0F2h
                ret
rp_chr:         int 0F3h
                ret
stop:           hlt
"""
MIDNIGHT = 0x1800B0             # the BIOS's ticks in a day, 0:046Ch set back to 0 there
BOUND = 182                     # rdcuinit.inc: about 10 s of BIOS ticks

# the resident waits' stub: the names their lines use beside their own; the table at 0
RES_STUB = """
%define RDCU_API_V09 0
        bits 16
        cpu 386
        org 0
RDCU_E_TIMER    equ 2
RDCU_TA_STOP    equ 5
RDCU_TA_STOPNH  equ 8
RDCU_TA_STOPAPM equ 11
RDCU_TA_NEWSTOP equ 0100h
RDCU_TA_SLOWOK  equ 0200h
RDCU_TR_STOPPED equ 16
RDCU_TR_FLUSHING equ 0200h
APM_TICKS       equ 91
RST_TICKS       equ 18
t_tab           dw apm_stop_body, rdcu_rst_gate, apm_resume, gstart, stop
                dw apm_late, apm_calls, apm_tick, apm_mine, rst_on, ho_owed, rst_n, apm_stoparg, irqgate, rst_tk, stop_run
                dw rdcu_apm15, apm_start_body, stop_gen
old15           dw bios15, 1000h
core_ok         db 1
polls_on        db 1
win_on          db 0
wcb_win db 0
apm_stoparg     db RDCU_TA_STOP
apm_newstop     db 0
stop_run        db 0
stop_gen        dw 0
apm_late        db 0
apm_mine        db 0
rst_on          db 0
ho_owed         db 0
apm_ev          dw 0
                align 4
apm_calls       dd 0
apm_tick        dd 0
apm_tk          dd 0, 0
rst_n           dd 0
rst_tk          dd 0, 0
e9_apm1         db 'suspend ', 0
e9_apm2         db 'BIOS carry ', 0
e9_apm3         db ' AH ', 0
e9_apm4         db 'event ', 0
e9_apm5         db 'own', 0
e9_apm6         db 'not seen', 0
e9_apm7         db 'late', 0
e9_apm8         db 'stopped', 0
e9_apm9         db ' calls ', 0
e9_apm10        db ' ticks', 0
e9_apm12        db 'refused', 0
e9_crlf         db 13, 10, 0
e9_rs5          db 'open', 0
rdcu_timed:     int 0F0h
                ret
e9_str:         int 0F1h
                ret
apm_evlog:      int 0F1h
                ret
e9_dec:         int 0F2h
                ret
e9_hex2:
e9_chr:         ret
apm_run15:      int 0F3h
                pushad
                call si
                cli
                popad
                ret
bios15:         int 0F4h
                iret
rdcu_mask_screen:
                ret
irqgate:        call rdcu_rst_gate
                iret
gstart:         mov bx, rst_tk
                call rdcu_tick_start
                ret
stop:           hlt
apm_start_body: int 0F5h
                ret
"""
RST_TICKS = 18                  # rdcures.inc: about 1 s
APM_TICKS = 91                  # rdcures.inc: about 5 s


def cut(lines, first, last):
    """The lines from the one that is FIRST to the one before the first after it that is LAST."""
    a = lines.index(first)
    return lines[a:lines.index(last, a)]


def sources():
    with open(os.path.join(DOS, "rdcudos.asm"), encoding="ascii", newline="") as f:
        lines = f.read().replace("\r\n", "\n").split("\n")
    with open(os.path.join(DOS, "rdcu386.inc"), encoding="ascii", newline="") as f:
        inc = f.read().replace("\r\n", "\n")
    # the request entry up to the first instruction after PUSHAD, where the run ends
    entry = cut(lines, "strategy:", ".notinit:")
    n = entry.index("        pushad")
    entry = entry[:n + 1] + ["at386:  hlt"]
    # Strategy's and Interrupt's keeping of a broken-into pair's request
    entry += cut(lines, "req_keep:", "rdcu_req_nready:")
    # INIT's first question (record 0002, section 4.56): no end given here, initfits.py has the rest
    entry += cut(lines, "        cpu 8086", "msg_noroom      db DRVNAME, ': not loaded, too little upper memory: use DEVICE= on this line,', 13, 10")
    entry += ["        cpu default", "msg_noroom db '$'", "initbuf:"]
    with open(os.path.join(DOS, "rdcuinit.inc"), encoding="ascii", newline="") as f:
        init = f.read().replace("\r\n", "\n").split("\n")
    with open(os.path.join(DOS, "rdcures.inc"), encoding="ascii", newline="") as f:
        res = f.read().replace("\r\n", "\n").split("\n")
    stop = res.index("apm_stop_body:")
    parts = {
        "ticks": "\n".join(cut(res, "; the BIOS's tick count in EAX, read whole in one access (record 0002, section 4.46)",
                                "; the routine at CS:SI run on the request stack, or on the stack in use where a")),
        # apm_stop_body to its RET
        "apmstop": "\n".join(res[stop:res.index("        ret", stop) + 1]),
        "rstgate": "\n".join(cut(res, "rdcu_rst_gate:", "                align 4")),
        "resume": "\n".join(cut(res, "apm_resume:", "apm_evlog:")),
        "apm15": "\n".join(cut(res, "rdcu_apm15:", "apm_resume:")),
        "call15": "\n".join(cut(res, "call15:", "; apm_run with the XMS driver not called for A20 (a20_enable), since the APM call")),
        "suspend_body": "\n".join(cut(res, "apm_suspend_body:", "; The image leaves a NUL-terminated report in resident memory, for the BIOS")),
        "boot": "\n".join(cut(init, "RDCU_TA_BOOT    equ 1                   ; rdcutest.h",
                               "; EAX: the init entry's result")),
        "entry": "\n".join(entry),
        "drain": "\n".join(cut(lines, "kq_drain:", "")),
        "a20": "\n".join(cut(lines, "a20_check:                      ; CF clear when A20 is enabled", "        bits 32")),
        "tick": "\n".join(["tick:"] + cut(
            lines, "        call a20_tick                   ; record 0066: a BIOS that goes by port 92h's bit alone",
            ".chained:") + [".chained:", "        iret"]),
        "int13": "\n".join(int13(lines)),
        "inc": inc,
    }
    return parts


def int13(lines):
    a = lines.index("int13:")
    # its own conditional lines are kept: the trace is not assembled here, as in the build;
    # the routine ends at the next blank line
    b = a
    while lines[b] != "":
        b += 1
    return lines[a:b]


class Bad(Exception):
    pass


class Stop(Exception):
    pass


class First(Exception):
    pass


class CPU:
    """kind: '8086', '286', '386' or 'v86' (a 386 in V86 mode, IOPL 3)"""

    def __init__(self, code, kind="386"):
        self.m = bytearray(0x110000)
        self.kind = kind
        self.cseg = 0x1000
        self.m[self.cseg * 16:self.cseg * 16 + len(code)] = code
        self.r = [0] * 8
        self.s = [0, self.cseg, 0, 0]
        self.ip = 0
        self.f = 2
        self.hi = 0x3000 if kind == "v86" else 0
        self.ports = {}
        self.outs = []
        self.ints = []
        self.hook = {}
        self.a20 = True
        self.steps = 0
        self.limit = 100000

    # memory: A20 off folds the second megabyte's first 64 KB onto the first
    def lin(self, seg, off):
        a = self.s[seg] * 16 + (off & 0xFFFF)
        return a if self.a20 else a & ~0x100000

    def rb(self, seg, off):
        return self.m[self.lin(seg, off)]

    def wb(self, seg, off, v):
        self.m[self.lin(seg, off)] = v & 0xFF

    def rw(self, seg, off):
        return self.rb(seg, off) | self.rb(seg, off + 1) << 8

    def ww(self, seg, off, v):
        self.wb(seg, off, v)
        self.wb(seg, off + 1, v >> 8)

    def push(self, v):
        self.r[SP] = (self.r[SP] - 2) & 0xFFFF
        self.ww(SS, self.r[SP], v)

    def pop(self):
        v = self.rw(SS, self.r[SP])
        self.r[SP] = (self.r[SP] + 2) & 0xFFFF
        return v

    def flags(self):
        low = self.f & 0x0FFF | 2
        if self.kind == "8086":
            return low | 0xF000
        if self.kind == "286":
            return low
        return low | self.hi

    def setflags(self, v):
        self.f = v & 0x0FFF | 2
        if self.kind == "386":
            self.hi = v & 0x7000
        elif self.kind == "v86":
            self.hi = 0x3000 | v & 0x4000

    def fb(self):
        v = self.rb(CS, self.ip)
        self.ip = (self.ip + 1) & 0xFFFF
        return v

    def fw(self):
        return self.fb() | self.fb() << 8

    def g8(self, i):
        return self.r[i & 3] >> (8 if i & 4 else 0) & 0xFF

    def s8(self, i, v):
        sh = 8 if i & 4 else 0
        self.r[i & 3] = self.r[i & 3] & ~(0xFF << sh) & 0xFFFF | (v & 0xFF) << sh

    def ea(self, ovr):
        m = self.fb()
        mod, reg, rm = m >> 6, m >> 3 & 7, m & 7
        if mod == 3:
            return reg, None, rm
        if mod == 0 and rm == 6:
            return reg, DS if ovr is None else ovr, self.fw()
        r = self.r
        base = [r[BX] + r[SI], r[BX] + r[DI], r[BP] + r[SI], r[BP] + r[DI], r[SI], r[DI], r[BP], r[BX]][rm]
        seg = SS if rm in (2, 3, 6) else DS
        if mod == 1:
            d = self.fb()
            base += d - 256 if d & 128 else d
        elif mod == 2:
            base += self.fw()
        return reg, seg if ovr is None else ovr, base & 0xFFFF

    def get(self, seg, x, w):
        if seg is None:
            return self.r[x] if w else self.g8(x)
        return self.rw(seg, x) if w else self.rb(seg, x)

    def put(self, seg, x, w, v):
        if seg is None:
            if w:
                self.r[x] = v & 0xFFFF
            else:
                self.s8(x, v)
        elif w:
            self.ww(seg, x, v)
        else:
            self.wb(seg, x, v)

    def alu(self, op, a, b, w):
        top, full = (0x8000, 0xFFFF) if w else (0x80, 0xFF)
        c = self.f & CF if op in (2, 3) else 0
        fl = 0
        if op in (0, 2):
            t = a + b + c
            v = t & full
            fl |= CF if t > full else 0
            fl |= OF if (a ^ v) & (b ^ v) & top else 0
            fl |= AF if (a ^ b ^ v) & 16 else 0
        elif op in (3, 5, 7):
            t = a - b - c
            v = t & full
            fl |= CF if t < 0 else 0
            fl |= OF if (a ^ b) & (a ^ v) & top else 0
            fl |= AF if (a ^ b ^ v) & 16 else 0
        else:
            v = {1: a | b, 4: a & b, 6: a ^ b}[op]
        fl |= 0 if v else ZF
        fl |= SF if v & top else 0
        fl |= PF if bin(v & 0xFF).count("1") % 2 == 0 else 0
        self.f = self.f & ~ARITH | fl
        return v

    def near386(self, op):
        # the bytes that begin an instruction, or a prefix, the 8086 or the 286 has not
        if op in (0x64, 0x65, 0x66, 0x67, 0x0F):
            return True
        return self.kind == "8086" and (0x60 <= op <= 0x6F or op in (0xC0, 0xC1, 0xC8, 0xC9))

    def step(self):
        at = self.ip
        self.steps += 1
        if self.steps > self.limit:
            raise Bad("no end")
        ovr = None
        op = self.fb()
        while op in (0x26, 0x2E, 0x36, 0x3E):
            ovr = op >> 3 & 3
            op = self.fb()
        if self.kind in ("8086", "286") and self.near386(op):
            raise Bad("%s: an instruction it has not at %04X" % (self.kind, at))
        r = self.r
        if op < 0x40 and op & 7 < 4:
            reg, seg, x = self.ea(ovr)
            w = op & 1
            if op & 2:
                v = self.alu(op >> 3, self.get(None, reg, w), self.get(seg, x, w), w)
                if op >> 3 != 7:
                    self.put(None, reg, w, v)
            else:
                v = self.alu(op >> 3, self.get(seg, x, w), self.get(None, reg, w), w)
                if op >> 3 != 7:
                    self.put(seg, x, w, v)
        elif op < 0x40 and op & 7 in (4, 5):
            w = op & 1
            v = self.alu(op >> 3, self.get(None, 0, w), self.fw() if w else self.fb(), w)
            if op >> 3 != 7:
                self.put(None, 0, w, v)
        elif op == 0x0F and self.fw() == 0xE001:    # SMSW AX
            r[AX] = 0x0011 if self.kind == "v86" else 0x0010
        elif op in (0x06, 0x0E, 0x16, 0x1E):
            self.push(self.s[op >> 3])
        elif op in (0x07, 0x17, 0x1F):
            self.s[op >> 3] = self.pop()
        elif 0x50 <= op <= 0x57:
            self.push(r[op & 7])
        elif 0x58 <= op <= 0x5F:
            r[op & 7] = self.pop()
        elif op == 0x66 and self.rb(CS, self.ip) == 0x60:
            self.fb()                       # PUSHAD: only the 386's way goes here
            for i in range(16):
                self.push(0)
        elif op == 0x66 and ovr is not None:
            # cmp dword [x], imm8: XMS entry there or not
            if self.fb() != 0x83:
                raise Bad("66 at %04X" % at)
            reg, seg, x = self.ea(ovr)
            if reg != 7:
                raise Bad("66 83 at %04X" % at)
            v = self.rw(seg, x) | self.rw(seg, x + 2) << 16
            self.f = self.f & ~ZF | (ZF if v == self.fb() else 0)
        elif 0x70 <= op <= 0x7F or (op == 0x0F and 0x80 <= self.rb(CS, self.ip) <= 0x8F):
            if op == 0x0F:
                op = self.fb()
                d = self.fw()
            else:
                d = self.fb()
                d = d - 256 if d & 128 else d
            f = self.f
            s = bool(f & SF) != bool(f & OF)
            t = [f & OF, f & CF, f & ZF, f & (CF | ZF), f & SF, f & PF, s, s or f & ZF][op >> 1 & 7]
            if bool(t) != bool(op & 1):
                self.ip = (self.ip + d) & 0xFFFF
        elif op in (0x80, 0x81, 0x83):
            reg, seg, x = self.ea(ovr)
            w = op & 1
            if op == 0x81:
                b = self.fw()
            else:
                b = self.fb()
                if op == 0x83 and b & 128:
                    b |= 0xFF00
            v = self.alu(reg, self.get(seg, x, w), b, w)
            if reg != 7:
                self.put(seg, x, w, v)
        elif op in (0x84, 0x85):
            reg, seg, x = self.ea(ovr)
            self.alu(4, self.get(seg, x, op & 1), self.get(None, reg, op & 1), op & 1)
        elif op in (0xA8, 0xA9):
            self.alu(4, self.get(None, 0, op & 1), self.fw() if op & 1 else self.fb(), op & 1)
        elif 0x88 <= op <= 0x8B:
            reg, seg, x = self.ea(ovr)
            w = op & 1
            if op & 2:
                self.put(None, reg, w, self.get(seg, x, w))
            else:
                self.put(seg, x, w, self.get(None, reg, w))
        elif op == 0x86:
            reg, seg, x = self.ea(ovr)
            v = self.get(seg, x, 0)
            self.put(seg, x, 0, self.g8(reg))
            self.s8(reg, v)
        elif op == 0x8C:
            reg, seg, x = self.ea(ovr)
            self.put(seg, x, 1, self.s[reg])
        elif op == 0x8E:
            reg, seg, x = self.ea(ovr)
            self.s[reg] = self.get(seg, x, 1)
        elif op in (0xA0, 0xA1):
            self.put(None, 0, op & 1, self.get(DS if ovr is None else ovr, self.fw(), op & 1))
        elif op in (0xA2, 0xA3):
            self.put(DS if ovr is None else ovr, self.fw(), op & 1, self.get(None, 0, op & 1))
        elif 0xB0 <= op <= 0xB7:
            self.s8(op & 7, self.fb())
        elif 0xB8 <= op <= 0xBF:
            r[op & 7] = self.fw()
        elif op == 0xC4:
            reg, seg, x = self.ea(ovr)
            r[reg], self.s[ES] = self.rw(seg, x), self.rw(seg, x + 2)
        elif op in (0xC6, 0xC7):
            reg, seg, x = self.ea(ovr)
            self.put(seg, x, op & 1, self.fw() if op & 1 else self.fb())
        elif op == 0xC3:
            self.ip = self.pop()
        elif op in (0xCA, 0xCB):
            n = self.fw() if op == 0xCA else 0
            self.ip, self.s[CS] = self.pop(), self.pop()
            r[SP] = (r[SP] + n) & 0xFFFF
        elif op == 0xCD:
            n = self.fb()
            self.ints.append((n, r[AX], self.s[DS], r[DX]))
        elif op == 0xCF:
            self.ip, self.s[CS] = self.pop(), self.pop()
            self.setflags(self.pop())
        elif op == 0x90:
            pass
        elif op == 0x9C:
            self.push(self.flags())
        elif op == 0x9D:
            self.setflags(self.pop())
        elif op == 0xD1:
            reg, seg, x = self.ea(ovr)
            if reg != 4:
                raise Bad("D1 /%d at %04X" % (reg, at))
            v = self.get(seg, x, 1)
            v = self.alu(0, v, v, 1)  # SHL by one has the flags of doubling
            self.put(seg, x, 1, v)
        elif op == 0xD3:                    # SHR by CL, below 16
            reg, seg, x = self.ea(ovr)
            if reg != 5 or not 0 < self.g8(1) < 16:
                raise Bad("D3 /%d at %04X" % (reg, at))
            v = self.get(seg, x, 1) >> self.g8(1) - 1
            self.put(seg, x, 1, v >> 1)
            self.f = self.f & ~(CF | ZF) | v & 1 | (0 if v >> 1 else ZF)
        elif op == 0xE0:
            d = self.fb()
            r[CX] = (r[CX] - 1) & 0xFFFF
            if r[CX] and not self.f & ZF:
                self.ip = (self.ip + (d - 256 if d & 128 else d)) & 0xFFFF
        elif op == 0x6A:                    # PUSH imm8, sign-extended
            d = self.fb()
            self.push(d | 0xFF00 if d & 128 else d)
        elif op == 0xF6 and self.rb(CS, self.ip) >> 3 & 7 == 0:     # TEST r/m8, imm8
            reg, seg, x = self.ea(ovr)
            self.alu(4, self.get(seg, x, 0), self.fb(), 0)
        elif op == 0x0F and self.rb(CS, self.ip) == 0xBA:           # BTR r/m16, imm8
            self.fb()
            reg, seg, x = self.ea(ovr)
            if reg != 6:
                raise Bad("0F BA /%d at %04X" % (reg, at))
            v, bit = self.get(seg, x, 1), self.fb() & 15
            self.f = self.f & ~CF | v >> bit & 1
            self.put(seg, x, 1, v & ~(1 << bit))
        elif op == 0xE4:
            p = self.fb()
            self.s8(0, self.ports[p](None))
        elif op == 0xE6:
            p = self.fb()
            self.outs.append((p, self.g8(0)))
            self.ports[p](self.g8(0))
        elif op == 0xE8:
            d = self.fw()
            self.push(self.ip)
            self.ip = (self.ip + d) & 0xFFFF
        elif op == 0xE9:
            d = self.fw()
            self.ip = (self.ip + d) & 0xFFFF
        elif op == 0xEB:
            d = self.fb()
            self.ip = (self.ip + (d - 256 if d & 128 else d)) & 0xFFFF
        elif op == 0xF4:
            raise Stop(at)
        elif op in (0xF8, 0xF9):
            self.f = self.f & ~CF | op & 1
        elif op in (0xFA, 0xFB):
            self.f = self.f & ~IF | (IF if op & 1 else 0)
        elif op == 0xF7:
            reg, seg, x = self.ea(ovr)
            if reg != 2:
                raise Bad("F7 /%d at %04X" % (reg, at))
            self.put(seg, x, 1, ~self.get(seg, x, 1) & 0xFFFF)
        elif op in (0xFE, 0xFF):
            reg, seg, x = self.ea(ovr)
            if reg < 2:
                c = self.f & CF
                v = self.alu(5 if reg else 0, self.get(seg, x, op & 1), 1, op & 1)
                self.put(seg, x, op & 1, v)
                self.f = self.f & ~CF | c
            elif op == 0xFF and reg == 3:
                o, g = self.rw(seg, x), self.rw(seg, x + 2)
                self.push(self.s[CS])
                self.push(self.ip)
                self.s[CS], self.ip = g, o
            else:
                raise Bad("%02X /%d at %04X" % (op, reg, at))
        else:
            raise Bad("byte %02X at %04X" % (op, at))

    def run(self, ip, seg=None):
        """From CS:IP until a HLT (Stop's address returned) or CS F000h (the caller's, or a
        handler, which self.hook names: a function run in place of the code there)."""
        self.s[CS], self.ip = self.cseg if seg is None else seg, ip
        while True:
            if self.s[CS] == 0xF000:
                if self.ip not in self.hook:
                    return self.ip
                self.hook[self.ip]()
                continue
            try:
                self.step()
            except Stop as e:
                return -e.args[0]


class Test:
    def __init__(self, codes, first=False):
        self.code, self.bcode, self.rcode = codes
        self.first = first          # an altered copy: its first failure ends the run
        self.checks = 0
        self.fails = []

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def sym(self, n):
        names = ["strategy", "interrupt", "int13", "enable", "restore", "msg", "at386", "discard", "kq_drain", "kq_head", "kq_stop",
                 "tick", "old08"]
        # after the JMP at offset 0: its length is 2 or 3 bytes
        base = 2 if self.code[0] == 0xEB else 3
        a = base + 2 * names.index(n)
        return self.code[a] | self.code[a + 1] << 8

    def find(self, name):
        names = ["reqptr", "old13", "xmsentry", "in13", "a20_local", "a20_p92", "irq_onstk", "apm_noxms", "rq_onstk"]
        off = {"reqptr": 0, "old13": 4, "xmsentry": 8, "in13": 12, "a20_local": 13, "a20_p92": 14, "irq_onstk": 15,
               "apm_noxms": 16, "rq_onstk": 17}
        assert name in names
        # the three kept request pointers stand behind reqptr
        return (2 if self.code[0] == 0xEB else 3) + 26 + off[name] + (12 if off[name] else 0)

    def cpu(self, kind="386"):
        c = CPU(self.code, kind)
        c.s[SS], c.r[SP] = 0x3000, 0x0800
        c.s[DS], c.s[ES] = 0x4444, 0x5555
        return c

    def var(self, c, name):
        return c.cseg * 16 + self.find(name)

    def kq_timeout(self):
        for cmd, data in ((0xD2, 0x9E), (0xD3, 0xF5)):
            c = self.cpu()
            head = self.sym("kq_head")
            tail = head + 1
            c.wb(CS, tail, 19)
            c.ww(CS, head + 2 + 2 * 19, cmd << 8 | data)
            status = 0
            hold_ibf = True
            reads = 0
            data_writes = []
            clear_after = 0

            def command(value):
                nonlocal status, reads, clear_after
                if value is None:
                    reads += 1
                    if status & 2 and clear_after:
                        clear_after -= 1
                        if not clear_after:
                            status = 0
                    return status
                if hold_ibf:
                    status = 2

            c.ports[0x64] = command
            c.ports[0x60] = lambda value: data_writes.append((status, c.rb(CS, tail)))

            def drain():
                c.push(self.sym("kq_stop"))
                c.run(self.sym("kq_drain"))

            drain()
            self.chk(reads == 4001 and c.outs == [(0x64, cmd)], "kq: bounded IBF wait")
            self.chk(not data_writes and c.rb(CS, tail) == 19, "kq: data and tail held")
            drain()
            self.chk(c.outs == [(0x64, cmd)] and c.rb(CS, tail) == 19, "kq: IBF still set")
            hold_ibf = False
            status = 0
            drain()
            self.chk(c.outs == [(0x64, cmd), (0x64, cmd), (0x60, data)] and
                     c.rb(CS, tail) == 0, "kq: retry sends the entry once")
            self.chk(data_writes == [(0, 19)], "kq: retry holds tail through data write")
            drain()
            self.chk(len(c.outs) == 3 and c.rb(CS, tail) == 0, "kq: queue empty after retry")

            c.wb(CS, tail, 19)
            c.outs.clear()
            data_writes.clear()
            reads = 0
            hold_ibf = True
            clear_after = 4000
            drain()
            self.chk(reads == 4001 and c.outs == [(0x64, cmd), (0x60, data)] and
                     c.rb(CS, tail) == 0, "kq: IBF clear on last poll sends the entry once")
            self.chk(data_writes == [(0, 19)], "kq: last poll holds tail through data write")

    def kq_mixed_timeout(self):
        cases = (
            ("D3h timeout on mouse dx", (0xD21E, 0xD308, 0xD301, 0xD302, 0xD29E)),
            ("D2h timeout between mouse bytes", (0xD21E, 0xD308, 0xD29E, 0xD301, 0xD302)),
        )
        for name, entries in cases:
            name = "mixed queue: " + name
            c = self.cpu()
            head = self.sym("kq_head")
            tail = head + 1
            c.wb(CS, head, 2)
            c.wb(CS, tail, 17)
            for i, entry in enumerate(entries):
                c.ww(CS, head + 2 + 2 * ((17 + i) % 20), entry)
            status = 0
            hold_ibf = False
            data_writes = []

            def command(value):
                nonlocal status
                if value is None:
                    return status
                if hold_ibf:
                    status = 2

            c.ports[0x64] = command
            c.ports[0x60] = lambda value: data_writes.append((status, c.rb(CS, tail)))

            def drain():
                c.push(self.sym("kq_stop"))
                c.run(self.sym("kq_drain"))

            expected = []
            for i, entry in enumerate(entries):
                slot = (17 + i) % 20
                cmd, data = entry >> 8, entry & 0xFF
                if i == 2:
                    hold_ibf = True
                    drain()
                    expected.append((0x64, cmd))
                    self.chk(c.outs == expected and c.rb(CS, tail) == slot and
                             c.rw(CS, head + 2 + 2 * slot) == entry, name + " holds the entry")
                    drain()
                    self.chk(c.outs == expected and c.rb(CS, tail) == slot, name + " stays busy")
                    hold_ibf = False
                    status = 0
                drain()
                expected.extend(((0x64, cmd), (0x60, data)))
                self.chk(c.outs == expected and c.rb(CS, tail) == (slot + 1) % 20,
                         name + " writes and advances once")
            drain()
            self.chk(c.outs == expected and c.rb(CS, tail) == 2, name + " empties the queue")
            self.chk(data_writes == [(0, (17 + i) % 20) for i in range(len(entries))],
                     name + " holds each tail through its data write")

    # -- D1: every byte written to port 92h with bit 0 clear
    def a20(self):
        for first in sorted(set(range(16)) | {x * 16 + y for x in (5, 10, 15) for y in range(16)}):
            for works in (True, False):
                for way in ("irq", "xms", "xmsfail"):
                    c = self.cpu()
                    port = [first]
                    c.a20 = bool(first & 2) and works

                    def p92(v, port=port, c=c, works=works, first=first):
                        # a machine whose port reads bit 0 as the first read had it, whatever is written
                        if v is None:
                            return port[0]
                        port[0] = v & 0xFE | first & 1
                        c.a20 = bool(v & 2) and works
                    c.ports[0x92] = p92
                    xms = []

                    def xcall(c=c, xms=xms, way=way):
                        ah = c.r[AX] >> 8
                        xms.append(ah)
                        c.r[AX] = 0 if way == "xmsfail" else 1
                        c.a20 = ah == 5 and way != "xmsfail"
                        c.ip, c.s[CS] = c.pop(), c.pop()
                    c.hook[0x0100] = xcall
                    c.m[self.var(c, "xmsentry"):self.var(c, "xmsentry") + 4] = b"\x00\x01\x00\xF0"
                    c.m[self.var(c, "irq_onstk")] = 1 if way == "irq" else 0
                    was = c.a20
                    c.push(0x0000)          # the CALL's return: HLT through a far jump is not needed, the
                    c.m[c.cseg * 16 + 0x0000] = 0xF4
                    c.run(self.sym("enable"))
                    cf = c.f & CF
                    used = first != 0xFF
                    if was:
                        want = 0
                    elif used and works:
                        want = 0
                    else:
                        want = 1 if way != "xms" else 0
                    self.chk(bool(cf) == bool(want), "a20_enable first %02X works %s %s: CF %d" % (first, works, way, cf))
                    self.chk(c.a20 or bool(want), "a20_enable first %02X works %s %s: A20 not on" % (first, works, way))
                    if not cf:
                        c.push(0x0000)
                        c.run(self.sym("restore"))
                        self.chk(c.a20 == was, "a20_restore first %02X works %s %s" % (first, works, way))
                    self.chk(all(p == 0x92 and not v & 1 for p, v in c.outs), "port 92h first %02X works %s %s: bit 0 written"
                             % (first, works, way))
                    self.chk(all((v ^ first) & 0xFC == 0 for p, v in c.outs), "port 92h first %02X: bits 2 to 7" % first)
                    if not was and used:
                        self.chk(len(c.outs) == 2 and c.outs[0][1] & 2 and not (c.outs[1][1] ^ first) & 2,
                                 "port 92h first %02X works %s %s: the writes" % (first, works, way))
                    else:
                        self.chk(not c.outs, "port 92h first %02X: written at all" % first)

    # -- record 0066: the BIOS's timer called with A20 off while port 92h says on
    def a20_timer(self):
        # joined: a gate either of the two opens; apart: the last write decides (an emulator's)
        for first in (0x00, 0x02, 0x03, 0x92, 0xFF):
            for line in (True, False):
                for works in (True, False):
                    for kbc in ("ready", "slow", "busy", "stops") if first == 0x02 and not line else ("ready", "busy"):
                        for mode in ("386", "v86"):
                            for shuts in (False, True):
                                self.tick_one(first, line, works, kbc, mode, shuts)
        # a gate the BIOS keeps in step with the port's bit: the driver writes nothing
        for first, line in ((0x02, True), (0x00, False), (0x00, True)):
            c = self.tick_one(first, line, True, "ready", "386", False)
            self.chk(not c.outs, "tick, port 92h %02X, A20 %s: written" % (first, line))

        # a20_enable and a20_restore in the same state: off again, the port's bit as it was
        for first in (0x02, 0x92):
            c = self.cpu()
            c.a20 = False
            port = [first]

            def p92(v, c=c, port=port):
                if v is None:
                    return port[0]
                port[0] = v
                c.a20 = bool(v & 2)

            def p60(v, c=c):
                c.a20 = bool(v & 2)
            c.ports.update({0x92: p92, 0x64: lambda v: 0x1C, 0x60: p60})
            c.m[c.cseg * 16] = 0xF4
            c.push(0)
            c.run(self.sym("enable"))
            self.chk(c.a20 and not c.f & CF, "a20_enable, bit set, A20 off: not on")
            c.push(0)
            c.run(self.sym("restore"))
            self.chk(not c.a20 and port[0] & 2, "a20_restore, bit set, A20 off: left on")

    def tick_one(self, first, line, works, kbc, mode, shuts):
        w = "tick, port 92h %02X, A20 %s, port works %s, controller %s, %s, BIOS shuts %s" % (
            first, line, works, kbc, mode, shuts)
        c = self.cpu(mode)
        c.limit = 400000
        c.a20 = line
        port, last, seen, wait = [first], [None], [], [0]

        def p92(v):
            if v is None:
                return port[0]
            port[0] = v
            if works:
                c.a20 = bool(v & 2)

        def p64(v):
            if v is None:
                wait[0] -= 1
                return 0x1E if kbc == "busy" or wait[0] >= 0 else 0x1C
            self.chk(wait[0] <= 0, w + ": port 64h while busy")
            last[0] = v
            wait[0] = {"slow": 9000, "stops": 1 << 20}.get(kbc, 0)

        def p60(v):
            self.chk(v is not None and last[0] == 0xD1, w + ": port 60h without the command")
            self.chk(wait[0] <= 0, w + ": port 60h while busy")
            c.a20 = bool(v & 2)
            wait[0] = 9000 if kbc == "slow" else 0
            self.chk(v & 1, w + ": the reset line pulled")
        c.ports.update({0x92: p92, 0x64: p64, 0x60: p60})

        def bios():
            seen.append((c.a20, list(c.r), c.f & IF))
            if shuts:
                c.a20 = False
            c.ip, c.s[CS] = c.pop(), c.pop()
            c.setflags(c.pop())
        c.hook[0x0200] = bios
        at = c.cseg * 16 + self.sym("old08")
        c.m[at:at + 4] = b"\x00\x02\x00\xF0"
        regs = [0x1111, 0x2222, 0x3333, 0x4545, c.r[SP], 0x5555, 0x6666, 0x7777]
        c.r = list(regs)
        c.f = 2 | IF | CF
        c.push(c.flags())
        c.push(c.cseg)
        c.push(0)
        c.m[c.cseg * 16] = 0xF4
        c.f &= ~IF
        word = bytes(c.m[0x500:0x502])
        c.run(self.sym("tick"))
        act = mode == "386" and not line and first & 2 and first != 0xFF and works
        self.chk(len(seen) == 1, w + ": the BIOS called %d times" % len(seen))
        self.chk(seen[0][0] == (line or bool(act)), w + ": A20 at the BIOS")
        self.chk(seen[0][1][:SP] + seen[0][1][SP + 1:] == regs[:SP] + regs[SP + 1:] and not seen[0][2],
                 w + ": registers at the BIOS")
        self.chk(c.r == regs and c.f & IF and c.f & CF, w + ": registers or flags after")
        self.chk(bytes(c.m[0x500:0x502]) == word, w + ": the test word")
        after = False if shuts else (act and kbc in ("busy", "stops")) or line
        self.chk(c.a20 == bool(after), w + ": A20 after")
        self.chk(port[0] & 2 == first & 2, w + ": port 92h's bit after")
        self.chk(all(p != 0x92 or not v & 1 for p, v in c.outs), w + ": bit 0 written")
        kb = [(p, v) for p, v in c.outs if p != 0x92]
        want = {"busy": 0, "stops": 1}.get(kbc, 3) if act and not shuts else 0
        self.chk(kb == [(0x64, 0xD1), (0x60, 0xDD), (0x64, 0xFF)][:want],
                 w + ": the keyboard controller's writes %r" % kb)
        if act or mode == "386" and not line and first & 2 and first != 0xFF:
            self.chk([v for p, v in c.outs if p == 0x92] == [first & 0xFE], w + ": port 92h's writes")
        else:
            self.chk(not c.outs, w + ": something written")
        return c

    # -- D2: the caller's own flags, with the older handler's result flags
    def int13(self):
        callers = [2 | x | y | z | w for x in (0, IF) for y in (0, DF) for z in (0, TF) for w in (0, ARITH)]
        results = [0, CF, ZF, CF | ZF, SF, OF, PF, AF, ARITH, ARITH & ~CF]
        for fl in callers:
            for res in results:
                for way in ("iret", "retf", "retfsti", "iretdf"):
                    for n in (0, 1, 255):
                        c = self.cpu()
                        regs = [0x1111, 0x2222, 0x3333, 0x4444, 0x0800, 0x5555, 0x6666, 0x7777]
                        c.r = list(regs)
                        seen = []

                        def old(c=c, way=way, res=res, seen=seen):
                            seen.append((list(c.r), c.f, c.m[self.var(c, "in13")]))
                            if way == "iretdf":
                                c.ip, c.s[CS] = c.pop(), c.pop()
                                c.setflags(c.pop() & ~ARITH | res | DF)
                            elif way == "iret":
                                c.ip, c.s[CS] = c.pop(), c.pop()
                                c.setflags(c.pop() & ~ARITH | res)
                            else:
                                c.ip, c.s[CS] = c.pop(), c.pop()
                                c.pop()
                                c.f = c.f & ~ARITH | res
                                if way == "retfsti":
                                    c.f |= IF
                            c.r[AX] = 0x00A5
                            c.r[CX] = 0x1234
                        c.hook[0x0100] = old
                        c.m[self.var(c, "old13"):self.var(c, "old13") + 4] = b"\x00\x01\x00\xF0"
                        c.m[self.var(c, "in13")] = n
                        c.push(fl)          # the INT's frame
                        c.push(0xF000)
                        c.push(0x0200)
                        c.setflags(fl & ~(IF | TF))
                        end = c.run(self.sym("int13"))
                        w = "int13 fl %04X res %04X %s n %d" % (fl, res, way, n)
                        self.chk(end == 0x0200, w + ": returned elsewhere")
                        self.chk(c.r[SP] == 0x0800 and c.s[SS] == 0x3000, w + ": the stack")
                        self.chk(c.f & ~ARITH & 0xFFF == fl & ~ARITH & 0xFFF, w + ": flags %04X" % c.f)
                        self.chk(c.f & ARITH == res, w + ": result %04X" % c.f)
                        self.chk(c.r[AX] == 0x00A5 and c.r[CX] == 0x1234, w + ": AX, CX")
                        self.chk([c.r[i] for i in (DX, BX, BP, SI, DI)] == [regs[i] for i in (DX, BX, BP, SI, DI)],
                                 w + ": registers")
                        self.chk(len(seen) == 1 and not seen[0][1] & IF, w + ": the handler's IF")
                        self.chk(seen and seen[0][2] == (n + 1) & 0xFF, w + ": the count inside")
                        # issue 0006: never below 0
                        self.chk(c.m[self.var(c, "in13")] == (0 if n == 255 else n), w + ": the count after")

    # -- D3: the processor at INIT
    def entry(self):
        for kind in ("8086", "286", "386", "v86"):
            for nested in (0, 1):
                for fl in (2, 2 | IF, 2 | IF | DF | ARITH, 2 | CF):
                    for cmd in (0, 4):
                        c = self.cpu(kind)
                        regs = [0x1111, 0x2222, 0x3333, 0x4444, 0x0800, 0x5555, 0x6666, 0x7777]
                        c.r = list(regs)
                        c.setflags(fl | (0x3000 if kind == "v86" else 0))
                        hi = c.flags() & 0xF000
                        pkt = 0x60000
                        c.m[pkt:pkt + 64] = bytes([0xEE] * 64)
                        c.m[pkt + 2] = cmd
                        c.s[ES], c.r[BX] = 0x6000, 0
                        regs[BX] = 0
                        c.push(0xF000)
                        c.push(0x0200)
                        c.run(self.sym("strategy"))
                        c.m[self.var(c, "rq_onstk")] = nested
                        c.push(0xF000)
                        c.push(0x0200)
                        if cmd:             # INIT's part is gone
                            a = c.cseg * 16 + self.sym("discard")
                            c.m[a:a + 256] = b"\xF4" * 256
                        w = "INIT %s nested %d fl %04X cmd %d" % (kind, nested, fl, cmd)
                        less = kind in ("8086", "286")
                        if less and cmd:
                            continue        # no other request comes: INIT answered no units
                        try:
                            end = c.run(self.sym("interrupt"))
                        except Bad as e:
                            self.chk(False, w + ": " + str(e))
                            continue
                        if less:
                            self.chk(end == 0x0200, w + ": returned elsewhere")
                            self.chk(c.m[pkt + 3] | c.m[pkt + 4] << 8 == 0x810C, w + ": the status")
                            self.chk(c.m[pkt + 13] == 0, w + ": the units")
                            self.chk(c.m[pkt + 14:pkt + 18] == bytes([0, 0, 0, 0x10]), w + ": the end address")
                            self.chk(all(c.m[pkt + i] == 0xEE for i in list(range(5, 13)) + list(range(18, 64))), w + ": the packet")
                            self.chk(c.r == regs, w + ": registers %r" % c.r)
                            self.chk(c.s == [0x6000, 0xF000, 0x3000, 0x4444], w + ": segments %r" % c.s)
                            self.chk(c.flags() & 0xFFF == fl & 0xFFF, w + ": flags %04X" % c.flags())
                            self.chk(c.ints == [(0x21, 0x0900 | regs[AX] & 0xFF, c.cseg, self.sym("msg"))],
                                     w + ": the message %r" % c.ints)
                            self.chk(c.m[self.var(c, "rq_onstk")] == nested, w + ": rq_onstk")
                        else:
                            # the HLT after PUSHAD, every register as DOS gave it, FLAGS bits 12 to 15 as they were
                            self.chk(end == -self.sym("at386"), w + ": not at PUSHAD")
                            self.chk([c.r[i] for i in (0, 1, 2, 3, 5, 6, 7)] == [regs[i] for i in (0, 1, 2, 3, 5, 6, 7)],
                                     w + ": registers")
                            self.chk(c.s == [0x6000, 0x1000, c.s[SS], 0x4444], w + ": segments")
                            self.chk(c.rw(SS, c.r[SP] + 32) == 0x6000 and c.rw(SS, c.r[SP] + 34) == 0x4444, w + ": ES and DS kept")
                            self.chk(c.flags() & 0xF000 == hi, w + ": FLAGS bits 12 to 15 %04X" % c.flags())
                            self.chk(not c.ints, w + ": a message")

    # -- the boot loop's bound (record 0002, section 4.45)
    def boot_run(self, answer, at, tick0, every, jump, slotreq, ldr=0, plans=()):
        """answer: "booted" or "nousb" from call AT on, else never; the tick moved on at every
        EVERY-th call of the timer entry; JUMP (call, ticks): the count set to that many before
        that call's own step, as by a program setting the time; LDR: the loader's state (0, or 2
        where it is stopped for this driver, whose bound's end is then a jump to ldr_bootmore);
        PLANS: calls which answer IRQ_PLAN instead of the ordinary timer result"""
        c = rm386.CPU()
        c.limit = 300000            # about ten times the most a case here takes
        base = 0x1000
        c.mem[base * 16:base * 16 + len(self.bcode)] = self.bcode

        def word(n):
            return self.bcode[n] | self.bcode[n + 1] << 8

        def rd32(a):
            return int.from_bytes(c.mem[a:a + 4], "little")

        def wr32(a, v):
            c.mem[a:a + 4] = (v & 0xFFFFFFFF).to_bytes(4, "little")
        boot, calls, cb, stop = word(0), word(2), word(4), word(6)
        cba = base * 16 + cb
        c.mem[base * 16 + word(8)] = ldr
        c.mem[cba + 2] = slotreq
        wr32(0x46C, tick0)
        c.s = [0x5555, base, 0x3000, base, 0, 0]
        c.put(rm386.SP, 16, 0x0800)
        c.push(stop, 16)
        c.ip = boot
        c.stops = {(base, stop): "returned", (base, word(10)): "handoff"}
        seen = {"n": 0, "text": "", "eol": 0, "chr": "", "hooks": [], "kept": []}
        irq_kept = base * 16 + word(12)

        def timed(c):
            seen["n"] += 1
            n = seen["n"]
            seen["kept"].append(c.mem[irq_kept])
            if jump and jump[0] == n:
                wr32(0x46C, jump[1])
            if n % every == 0:
                t = rd32(0x46C) + 1
                if t >= MIDNIGHT:
                    t = 0
                    c.mem[0x470] = 1
                wr32(0x46C, t)
            if c.get(rm386.AX, 32) != 2 or c.get(rm386.BX, 32) != 1:
                raise rm386.Stop("the timer entry's arguments")
            r = 0
            if n in plans:
                r = 128                 # RDCU_TR_IRQ_PLAN
            elif at is not None and n >= at:
                r = 4 if answer == "booted" else 8
            c.put(rm386.AX, 32, r)

        def hook(c):
            seen["hooks"].append((seen["n"], c.mem[irq_kept]))

        def prn(c):
            a = c.s[rm386.DS] * 16 + c.get(rm386.DX, 16)
            e = c.mem.index(b"$", a)
            seen["text"] += c.mem[a:e].decode("ascii")

        def eol(c):
            seen["eol"] += 1

        def chr_(c):
            seen["chr"] += chr(c.get(rm386.AX, 8))
        c.ints = {0xF0: timed, 0xF1: prn, 0xF2: eol, 0xF3: chr_, 0xF4: hook}
        try:
            c.run()
        except rm386.Stop as e:
            if e.why not in ("returned", "handoff"):
                return None, "stopped: %s after %d calls" % (e.why, seen["n"])
            seen["handoff"] = e.why == "handoff"
        except (rm386.Unsupported, IndexError, ValueError) as e:
            return None, "stopped: %r" % e
        return {"handoff": seen.get("handoff", False), "calls": rd32(base * 16 + calls), "n": seen["n"], "cf": c.cf, "text": seen["text"],
                "eol": seen["eol"], "chr": seen["chr"], "es": c.s[rm386.ES], "sp": c.get(rm386.SP, 16),
                "nunits": c.mem[cba], "slotreq": c.mem[cba + 2], "f470": c.mem[0x470],
                "hooks": seen["hooks"], "kept": seen["kept"], "irq_kept": c.mem[irq_kept]}, None

    def usbboot(self):
        settle = "RDCUDOS: USB still settling after 10 s; it goes on in the background"
        cases = [
            # what, the answer and its call, the tick at the start, a tick every n calls,
            # the count set by a program, the calls of the timer entry expected
            ("booted at the third call", "booted", 3, 0x1000, 1, None, 3),
            ("USB not started at the second call", "nousb", 2, 0x1000, 1, None, 2),
            ("booted across midnight", "booted", 30, MIDNIGHT - 10, 1, None, 30),
            ("never", None, None, 0x1000, 1, None, BOUND),
            ("never, from 0", None, None, 0, 1, None, BOUND),
            ("never, the tick every second call", None, None, 0x1000, 2, None, 2 * BOUND),
            ("never, across midnight", None, None, MIDNIGHT - 20, 1, None, BOUND),
            ("never, midnight at the first call", None, None, MIDNIGHT - 1, 1, None, BOUND),
            ("never, midnight at the bound's last call", None, None, MIDNIGHT - BOUND, 1, None, BOUND),
            ("never, midnight one call before the bound", None, None, MIDNIGHT - BOUND + 1, 1, None, BOUND),
            ("never, across midnight, the tick every second call", None, None, MIDNIGHT - 7, 2, None, 2 * BOUND),
            ("never, the count set back by a program", None, None, 0x5000, 1, (50, 0x10), BOUND),
            ("never, the count set forward 100 ticks by a program", None, None, 0x5000, 1, (50, 0x5000 + 149),
             BOUND - 100),
        ]
        # the loader stopped for this driver (ldr_on 2, record 0017, section 10.5): the bound's end is
        # a jump to ldr_bootmore, with no settling line and the units as they were; an answer
        # before the bound ends the loop as ever, with no jump
        hand = [
            ("handed on", None, None, 0x1000, 1, None, BOUND),
            ("handed on, from 0", None, None, 0, 1, None, BOUND),
            ("handed on, the tick every second call", None, None, 0x1000, 2, None, 2 * BOUND),
            ("handed on, across midnight", None, None, MIDNIGHT - 20, 1, None, BOUND),
            ("handed on, midnight at the bound's last call", None, None, MIDNIGHT - BOUND, 1, None, BOUND),
            ("handed on, the count set back by a program", None, None, 0x5000, 1, (50, 0x10), BOUND),
            ("booted at the third call, no hand-on", "booted", 3, 0x1000, 1, None, 3),
            ("USB not started at the second call, no hand-on", "nousb", 2, 0x1000, 1, None, 2),
        ]
        for what, answer, at, tick0, every, jump, want in hand:
            for slotreq in (0x83, 0x02):
                got, err = self.boot_run(answer, at, tick0, every, jump, slotreq, 2)
                w = "usbboot, loader stopped, %s, slots %02X" % (what, slotreq)
                self.chk(err is None, w + ": " + str(err))
                if err is not None:
                    continue
                self.chk(got["n"] == want and got["calls"] == want,
                         w + ": %d calls of the timer entry (%d counted), not %d" % (got["n"], got["calls"], want))
                self.chk(got["handoff"] == (answer is None), w + ": the hand-on %s" % got["handoff"])
                self.chk(got["es"] == 0x5555, w + ": ES")
                crossed = jump is None and tick0 + want // every >= MIDNIGHT
                self.chk(got["f470"] == (1 if crossed else 0), w + ": 0:0470h %d" % got["f470"])
                if answer is None:
                    self.chk(got["text"] == "" and got["eol"] == 0 and got["chr"] == "",
                             w + ": a line %r" % got["text"])
                    self.chk(got["nunits"] == 0xEE and got["slotreq"] == slotreq,
                             w + ": the units changed %02X %02X" % (got["nunits"], got["slotreq"]))
                else:
                    self.chk(got["chr"] == "SUMMARY" and got["text"] == "" and got["eol"] == 0,
                             w + ": the summary %r %r" % (got["chr"], got["text"]))
        for what, answer, at, tick0, every, jump, want in cases:
            for slotreq in (0x83, 0x02):
                got, err = self.boot_run(answer, at, tick0, every, jump, slotreq)
                w = "usbboot %s, slots %02X" % (what, slotreq)
                self.chk(err is None, w + ": " + str(err))
                if err is not None:
                    continue
                self.chk(got["n"] == want and got["calls"] == want,
                         w + ": %d calls of the timer entry (%d counted), not %d" % (got["n"], got["calls"], want))
                self.chk(got["es"] == 0x5555 and got["sp"] == 0x0800 and not got["handoff"], w + ": ES, the stack or a hand-on")
                # 0:0470h is the BIOS's, for DOS's date: never cleared by the driver
                crossed = jump is None and tick0 + want // every >= MIDNIGHT
                self.chk(got["f470"] == (1 if crossed else 0), w + ": 0:0470h %d" % got["f470"])
                if answer is None:
                    self.chk(got["text"] == settle and got["eol"] == 1 and got["chr"] == "",
                             w + ": the line %r" % got["text"])
                    self.chk(got["cf"] == 0, w + ": CF set")
                    self.chk(got["slotreq"] == slotreq & 0x7F and got["nunits"] == slotreq & 0x7F,
                             w + ": the units %02X %02X" % (got["nunits"], got["slotreq"]))
                else:
                    self.chk(got["chr"] == "SUMMARY" and got["text"] == "" and got["eol"] == 0,
                             w + ": the summary %r %r" % (got["chr"], got["text"]))
                    self.chk(got["cf"] == (1 if answer == "nousb" else 0), w + ": CF %d" % got["cf"])
                    self.chk(got["slotreq"] == slotreq and got["nunits"] == 0xEE, w + ": the units changed")

        irq_cases = [
            ((), 3, 3),                         # no plan, no hook
            ((2,), 3, 3),                       # hook before the third call
            ((2, 3), 4, 4),                     # a repeated plan does not rehook
            ((BOUND,), BOUND + 1, BOUND + 1),     # the new plan continues at the bound
            ((2, BOUND), None, BOUND),           # a repeated plan observes the bound
        ]
        for plans, at, want in irq_cases:
            got, err = self.boot_run("booted", at, 0x1000, 1, None, 0x83, plans=plans)
            w = "usbboot IRQ plans at %s" % (plans,)
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(got["calls"] == got["n"] == want, w + ": timer calls")
            hooks = [(plans[0], 0)] if plans else []
            self.chk(got["hooks"] == hooks, w + ": hook calls %r" % got["hooks"])
            kept = [int(bool(plans) and n > plans[0]) for n in range(1, want + 1)]
            self.chk(got["kept"] == kept and got["irq_kept"] == int(bool(plans)),
                     w + ": irq_kept at the timer entry or on return")
            self.chk(got["cf"] == 0 and not got["handoff"], w + ": boot result")
            if at is None:
                self.chk(got["text"] == settle and got["eol"] == 1 and got["chr"] == "",
                         w + ": settling line")
            else:
                self.chk(got["chr"] == "SUMMARY" and got["text"] == "" and got["eol"] == 0,
                         w + ": boot summary")

    # -- the resident part's waits on the BIOS tick (record 0002, section 4.46)
    def res_cpu(self, tick0):
        class ResidentCPU(rm386.CPU):
            def step(self):
                if self.rd(rm386.CS, self.ip, 8) == 0xCA:  # RETF with an interrupt's flags discarded
                    self.f8()
                    discard = self.f16()
                    self.ip = self.pop(16)
                    self.s[rm386.CS] = self.pop(16)
                    self.put(rm386.SP, 16, self.get(rm386.SP, 16) + discard)
                else:
                    super().step()

        c = ResidentCPU()
        c.limit = 200000
        base = 0x1000
        c.mem[base * 16:base * 16 + len(self.rcode)] = self.rcode
        c.base = base
        c.tab = [self.rcode[2 * i] | self.rcode[2 * i + 1] << 8 for i in range(19)]
        c.s = [0x5555, base, 0x3000, 0x4444, 0, 0]
        c.put(rm386.SP, 16, 0x0800)
        c.seen = {"n": 0, "log": [], "dec": [], "run": [], "bios": [], "start": [], "stop": []}
        self.wr32(c, 0x46C, tick0)

        def e9(c):
            a = base * 16 + c.get(rm386.SI, 16)
            c.seen["log"].append(c.mem[a:c.mem.index(0, a)].decode("ascii"))

        def dec(c):
            c.seen["dec"].append(c.get(rm386.AX, 32))

        def run15(c):
            c.seen["run"].append(c.get(rm386.SI, 16))
        def bios15(c):
            c.seen["bios"].append(self.stop_count(c))

        def start(c):
            c.seen["start"].append(self.stop_count(c))

        c.ints = {0xF1: e9, 0xF2: dec, 0xF3: run15, 0xF4: bios15, 0xF5: start}
        return c

    @staticmethod
    def rd32(c, a):
        return int.from_bytes(c.mem[a:a + 4], "little")

    @staticmethod
    def wr32(c, a, v):
        c.mem[a:a + 4] = (v & 0xFFFFFFFF).to_bytes(4, "little")

    def tick(self, c):
        """the BIOS's timer tick: 0:046Ch on by one, back to 0 at midnight with 0:0470h set"""
        t = self.rd32(c, 0x46C) + 1
        if t >= MIDNIGHT:
            t = 0
            c.mem[0x470] = 1
        self.wr32(c, 0x46C, t)

    def res_call(self, c, at, regs=None, interrupt=False):
        """the routine at AT called to its RET (the stub's HLT after it), with REGS set;
        None, or why it stopped"""
        stop = c.tab[4]
        c.ip = at
        c.put(rm386.SP, 16, 0x0800)
        if interrupt:
            c.push(c.flags_word(), 16)
            c.push(c.base, 16)
            c.iflag = 0
        c.push(stop, 16)
        for r, v in (regs or {}).items():
            c.put(r, 32, v)
        c.stops = {(c.base, stop): "returned"}
        c.steps = 0
        try:
            c.run()
        except rm386.Stop as e:
            if e.why != "returned":
                return "stopped: %s after %d calls" % (e.why, c.seen["n"])
        except (rm386.Unsupported, IndexError, ValueError) as e:
            return "stopped: %r" % e
        if c.get(rm386.SP, 16) != 0x0800 or c.s[rm386.ES] != 0x5555 or c.s[rm386.DS] != 0x4444:
            return "the stack, ES or DS not as they were"
        return None

    @staticmethod
    def stop_count(c):
        return c.mem[c.base * 16 + c.tab[15]]

    def apm_timer(self, c, late=False):
        c.seen["stop"].append(self.stop_count(c))
        self.tick(c)
        c.put(rm386.AX, 32, 0xFFFFFFFF if late else 16)

    def suspend_call(self, tick, late):
        c = self.res_cpu(tick)
        c.ints[0xF0] = lambda cpu: self.apm_timer(cpu, late)
        err = self.res_call(c, c.tab[16], {rm386.AX: 0x5307, rm386.BX: 1, rm386.CX: 2},
                            interrupt=True)
        return c, err

    def suspend(self):
        for late in (False, True):
            w = "refused suspend" if late else "returning suspend"
            c, err = self.suspend_call(0x1000, late)
            self.chk(err is None, w + ": " + str(err))
            self.chk(c.seen["stop"] == [2] * (APM_TICKS if late else 1),
                     w + ": both fences must cover every stop call")
            self.chk(c.seen["bios"] == ([] if late else [1]), w + ": BIOS call fence")
            self.chk(c.seen["start"] == [1], w + ": fence during start")
            self.chk(self.stop_count(c) == 0, w + ": stop_run left set")
            self.chk(c.cf == int(late) and (not late or c.get(rm386.AX, 16) >> 8 == 0x60),
                     w + ": return status")

    def apmstop(self):
        cases = [
            # what, the answer and its first call, the tick at the start, the count set by a
            # program before a call's own tick (call, ticks), the calls expected
            ("stopped at the third call", "stopped", 3, 0x1000, None, 3),
            ("stopped across midnight", "stopped", 30, MIDNIGHT - 10, None, 30),
            ("never", None, None, 0x1000, None, APM_TICKS),
            ("refused at every call", "refused", 1, 0x1000, None, APM_TICKS),
            ("refused twice, accepted on the third call, then stopped", "retry", 5, 0x1000, None, 5),
            ("never, across midnight", None, None, MIDNIGHT - 20, None, APM_TICKS),
            ("never, midnight at the first call", None, None, MIDNIGHT - 1, None, APM_TICKS),
            ("never, midnight at the bound's last call", None, None, MIDNIGHT - APM_TICKS, None, APM_TICKS),
            ("never, midnight one call before the bound", None, None, MIDNIGHT - APM_TICKS + 1, None, APM_TICKS),
            ("a flush of 300 calls, then stopped", "flushing", 302, 0x1000, None, 302),
            ("a flush of 300 calls, then never", "flushing", None, 0x1000, None, 300 + APM_TICKS),
            ("refused, across midnight", "refused", 1, MIDNIGHT - 5, None, APM_TICKS),
            ("never, the count set back by a program", None, None, 0x5000, (20, 0x10), APM_TICKS),
            ("never, the count set forward 50 ticks by a program", None, None, 0x5000, (20, 0x5000 + 69),
             APM_TICKS - 50),
        ]
        for what, answer, at, tick0, jump, want in cases:
            w = "apm stop %s" % what
            c = self.res_cpu(tick0)
            c.mem[c.base * 16 + c.tab[12]] = 11      # apm_stoparg: a suspend's

            def timed(c, answer=answer, at=at, jump=jump):
                if c.mem[c.base * 16 + c.tab[15]] != 1 or not c.iflag:
                    raise rm386.Stop("stop_run must cover the interruptible stop calls")
                c.seen["n"] += 1
                n = c.seen["n"]
                if jump and jump[0] == n:
                    self.wr32(c, 0x46C, jump[1])
                self.tick(c)
                first = n == 1 or answer == "refused" or (answer == "retry" and n <= 3)
                arg = 11 | (0x300 if first else 0)
                if c.get(rm386.AX, 32) != 2 or c.get(rm386.BX, 32) != arg:
                    raise rm386.Stop("the timer entry's arguments (EBX %03X, expected %03X)"
                                     % (c.get(rm386.BX, 32), arg))
                r = 0
                if answer == "refused" or (answer == "retry" and n < 3):
                    r = 0xFFFFFFFF
                elif at is not None and n >= at:
                    r = 16
                elif answer == "flushing" and n <= 300:
                    r = 0x200
                c.put(rm386.AX, 32, r)
            c.ints[0xF0] = timed
            err = self.res_call(c, c.tab[0])
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(not c.mem[c.base * 16 + c.tab[15]], w + ": stop_run left set")
            late = c.mem[c.base * 16 + c.tab[5]]
            calls = self.rd32(c, c.base * 16 + c.tab[6])
            self.chk(c.seen["n"] == want and calls == want,
                     w + ": %d calls of the timer entry (%d counted), not %d" % (c.seen["n"], calls, want))
            stopped = answer in ("stopped", "retry") or at == 302
            self.chk(late == (0 if stopped else 1), w + ": apm_late %d" % late)
            self.chk(c.seen["log"] == ["stopped" if stopped else "late", " calls ", " ticks"],
                     w + ": the lines %r" % c.seen["log"])
            # the ticks logged are those counted: the calls, and what a program set forward
            ticks = want + 50 if jump is not None and jump[1] > 0x5000 else want
            if answer == "flushing":
                ticks -= 300            # counted from the flush's last answer
            self.chk(c.seen["dec"] == [want, ticks], w + ": logged %r" % c.seen["dec"])

    def rstgate(self):
        cases = [
            # what, the tick at the stop's end, the count set by a program before a tick's
            # own step (tick, count), the tick at which the gate opens
            ("from 1000h", 0x1000, None, RST_TICKS),
            ("from 0", 0, None, RST_TICKS),
            ("across midnight", MIDNIGHT - 5, None, RST_TICKS),
            ("midnight at the first tick", MIDNIGHT - 1, None, RST_TICKS),
            ("midnight at the bound's last tick", MIDNIGHT - RST_TICKS, None, RST_TICKS),
            ("midnight one tick before the bound", MIDNIGHT - RST_TICKS + 1, None, RST_TICKS),
            ("across the low word's carry", 0x1FFF8, None, RST_TICKS),
            ("the count set back by a program", 0x5000, (5, 0x10), RST_TICKS),
            ("the count set forward 10 ticks by a program", 0x5000, (5, 0x5000 + 14), RST_TICKS - 10),
        ]
        for what, tick0, jump, want in cases:
            w = "restart gate %s" % what
            c = self.res_cpu(tick0)
            err = self.res_call(c, c.tab[3], {rm386.AX: 0x13572468})
            if err is None and c.get(rm386.AX, 32) != 0x13572468:
                err = "EAX not kept"
            self.chk(err is None, w + ": the start: " + str(err))
            if err is not None:
                continue
            on, owed, n = c.base * 16 + c.tab[9], c.base * 16 + c.tab[10], c.base * 16 + c.tab[11]
            c.mem[on] = 1
            opened = None
            for k in range(1, 4 * RST_TICKS):
                if jump and jump[0] == k:
                    self.wr32(c, 0x46C, jump[1])
                self.tick(c)
                err = self.res_call(c, c.tab[1], {rm386.AX: 0x12345678, rm386.BX: 0x9ABCDEF0})
                if err is not None:
                    break
                if c.get(rm386.AX, 32) != 0x12345678 or c.get(rm386.BX, 32) != 0x9ABCDEF0:
                    err = "EAX or EBX not kept"
                    break
                if not c.cf:
                    opened = k
                    break
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(opened == want, w + ": opened at tick %s, not %d" % (opened, want))
            self.chk(c.mem[on] == 0 and c.mem[owed] == 1 and c.seen["log"] == ["open"],
                     w + ": rst_on %d, ho_owed %d, %r" % (c.mem[on], c.mem[owed], c.seen["log"]))
            self.chk(self.rd32(c, n) == want - 1, w + ": %d calls refused" % self.rd32(c, n))
            # closed for good after INT 19h: a call refused, and counted
            c.mem[on] = 2
            err = self.res_call(c, c.tab[1])
            self.chk(err is None and c.cf == 1 and self.rd32(c, n) == want,
                     w + ": after INT 19h: the gate open")

    def rstrace_run(self, k):
        """one call of the gate after its first tick, with interrupts enabled; at step K (or
        the first step after it where IF lets it in) a timer tick enters the gate again: the
        steps run, whether it was entered again, and the CPU"""
        c = self.res_cpu(0x1000)
        err = self.res_call(c, c.tab[3])
        if err is not None:
            return None, False, c, err
        c.mem[c.base * 16 + c.tab[9]] = 1
        self.tick(c)
        stop, irq = c.tab[4], c.tab[13]
        c.ip = c.tab[1]
        c.put(rm386.SP, 16, 0x0800)
        c.push(stop, 16)
        c.iflag = 1
        n, injected = 0, False
        while not (c.ip == stop and c.get(rm386.SP, 16) == 0x0800):
            if n >= 5000:
                return n, injected, c, "no end"
            n += 1
            if k is not None and n >= k and not injected and c.iflag:
                injected = True
                self.tick(c)
                c.push(c.flags_word(), 16)
                c.push(c.s[rm386.CS], 16)
                c.push(c.ip, 16)
                c.iflag = 0
                c.ip = irq
                continue
            try:
                c.step()
            except (rm386.Stop, rm386.Unsupported, IndexError, ValueError) as e:
                return n, injected, c, "stopped: %r" % e
        return n, injected, c, None

    def rstrace(self):
        """the gate entered again from a timer tick at each step of a call of it: the ticks
        counted must be the two that passed, the gate closed, IF as it came"""
        steps, _, _, err = self.rstrace_run(None)
        self.chk(err is None, "restart gate, a call alone: " + str(err))
        if err is not None:
            return
        for k in range(1, steps + 1):
            w = "restart gate entered again at step %d" % k
            n, injected, c, err = self.rstrace_run(k)
            self.chk(err is None and injected, w + ": %s, entered again %s" % (err, injected))
            if err is not None:
                continue
            got = self.rd32(c, c.base * 16 + c.tab[14] + 4)
            self.chk(got == 2, w + ": %d ticks counted, not 2" % got)
            self.chk(c.mem[c.base * 16 + c.tab[9]] == 1 and c.iflag == 1, w + ": the gate opened, or IF not as it came")

    def resume(self):
        cases = [
            # what, a cycle of this driver's (apm_mine), the tick at its end, the tick at the
            # event, taken as this driver's own
            ("5 ticks after", 1, 0x1000, 0x1005, True),
            ("90 ticks after", 1, 0x1000, 0x1000 + APM_TICKS - 1, True),
            ("91 ticks after", 1, 0x1000, 0x1000 + APM_TICKS, False),
            ("across midnight, 30 ticks after", 1, MIDNIGHT - 10, 20, True),
            ("across midnight, 90 ticks after", 1, MIDNIGHT - 10, 80, True),
            ("across midnight, 91 ticks after", 1, MIDNIGHT - 10, 81, False),
            ("midnight at the first tick", 1, MIDNIGHT - 1, 0, True),
            ("an hour later, the 16-bit count 5 ticks after", 1, 0x5000, 0x15005, False),
            ("the count set back by a program", 1, 0x5000, 0x10, False),
            ("no cycle of this driver's", 0, 0x1000, 0x1005, False),
        ]
        # with outer 1 the event comes while a suspend of this driver's holds the count
        for outer, (what, mine, end, now, own) in ((n, case) for n in (0, 1) for case in cases):
            w = "resume %s, stop_run %d before" % (what, outer)
            c = self.res_cpu(now)
            c.mem[c.base * 16 + c.tab[15]] = outer
            self.wr32(c, c.base * 16 + c.tab[7], end)
            c.mem[c.base * 16 + c.tab[8]] = mine
            c.ints[0xF0] = self.apm_timer
            err = self.res_call(c, c.tab[2], {rm386.BX: 0x0003})
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(c.mem[c.base * 16 + c.tab[8]] == 0, w + ": apm_mine left set")
            if own:
                self.chk(c.seen["run"] == [] and c.seen["log"] == ["event ", "own"],
                         w + ": taken as a suspend not seen: %r %r" % (c.seen["log"], c.seen["run"]))
            else:
                self.chk(c.seen["run"] == [c.tab[0], c.tab[17]] and
                         c.seen["log"][:2] == ["event ", "not seen"],
                         w + ": taken as this driver's own: %r %r" % (c.seen["log"], c.seen["run"]))
            self.chk(c.mem[c.base * 16 + c.tab[12]] == 5, w + ": apm_stoparg not put back")
            self.chk(c.seen["stop"] == ([] if own else [outer + 2]), w + ": fence during stop")
            self.chk(c.seen["start"] == ([] if own else [outer + 1]), w + ": fence during start")
            self.chk(self.stop_count(c) == outer, w + ": stop_run not as it came")

    def run(self):
        for f in (self.kq_mixed_timeout, self.kq_timeout, self.a20, self.a20_timer, self.int13, self.entry, self.usbboot, self.apmstop, self.rstgate,
                  self.rstrace, self.suspend, self.resume):
            try:
                f()
            except First:
                return
            except (Bad, IndexError, KeyError) as e:
                self.fails.append("%s: stopped: %r" % (f.__name__, e))


def build(parts, nasm, work, name):
    """the routines of record 0013, the boot loop and the resident waits, each assembled
    between its stubs"""
    got = []
    for n, text in ((name, [STUB, parts["entry"], parts["a20"], parts["tick"], parts["int13"], parts["drain"], parts["inc"], ""]),
                    (name + "b", [BOOT_STUB, parts["boot"], parts["ticks"], ""]),
                    (name + "r", [RES_STUB, parts["ticks"], parts["apmstop"], parts["rstgate"],
                                  parts["apm15"], parts["resume"], parts["call15"], parts["suspend_body"], ""])):
        asm = os.path.join(work, n + ".asm")
        out = os.path.join(work, n + ".bin")
        with open(asm, "w", encoding="ascii", newline="\r\n") as f:
            f.write("\n".join(text))
        altpar.run([nasm, "-f", "bin", "-o", out, asm], cwd=work, check=True)
        with open(out, "rb") as f:
            got.append(f.read())
    return got


def alter(parts, part, old, new, nth=None):
    t = parts[part]
    n = t.count(old)
    assert n, (part, old)
    if nth is None:
        assert n == 1, (part, old, n)
        t = t.replace(old, new)
    else:
        bits = t.split(old)
        t = old.join(bits[:nth + 1]) + new + old.join(bits[nth + 1:])
    p = dict(parts)
    p[part] = t
    return p


def altered(parts):
    res = "        and al, 0FEh                    ; never pulse the reset bit (record 0013, section 3.1)\n"
    d2 = parts["int13"][parts["int13"].index("        push bp"):]
    test = "        call cpu_386\n        jc .less\n"
    timeout = "        jnz .x                         ; record 0003, section 9: retry the entry on IBF timeout\n"
    data = "        mov al, ah\n        out 60h, al\n"
    command = "        out 64h, al\n"
    retry = alter(parts, "drain", "kq_drain:\n", "kq_retry db 0\nkq_drain:\n")
    retry = alter(retry, "drain", timeout, """        jz .send
        mov byte [cs:kq_retry], 1
        jmp .x
.send:
""")
    retry = alter(retry, "drain", "        mov al, [cs:cb+CB_KQTAIL]\n",
                  "        mov byte [cs:kq_retry], 0\n        mov al, [cs:cb+CB_KQTAIL]\n")
    return [
        ("kq retry: tail advances on timeout",
         alter(parts, "drain", timeout + data, "        jnz .advance\n" + data + ".advance:\n")),
        ("kq retry: data written on timeout",
         alter(parts, "drain", timeout + data, data + "        jnz .x\n")),
        ("kq retry: retry skips the command",
         alter(retry, "drain", command, """        cmp byte [cs:kq_retry], 0
        jne .wait
        out 64h, al
.wait:
""")),
        ("kq retry: retry writes the data twice",
         alter(retry, "drain", data, data + """        cmp byte [cs:kq_retry], 0
        je .advance
        out 60h, al
.advance:
""")),
        ("kq: data written and tail moved while IBF is still set",
         alter(parts, "drain", "        jnz .x                         ; record 0003, section 9: retry the entry on IBF timeout\n", "")),
        ("kq: the tail moved before the data write",
         alter(alter(parts, "drain", "        mov al, ah\n        out 60h, al\n", ""),
               "drain", ".s:     mov [cs:cb+CB_KQTAIL], al\n",
               ".s:     mov [cs:cb+CB_KQTAIL], al\n        mov al, ah\n        out 60h, al\n")),
        ("92h written back with bit 0 as read, after a failure", alter(parts, "a20", res, "", 0)),
        ("92h written back with bit 0 as read, by a20_restore", alter(parts, "a20", res, "", 1)),
        ("92h opened with bit 0 as read", alter(parts, "a20", "        and al, 0FEh                    ; never pulse the reset bit\n", "", 0)),
        ("92h written back with A20's bit clear for set", alter(parts, "a20", res, "        and al, 0FCh\n        or al, 2\n", 1)),
        ("a20_restore as it was: left on where port 92h said on", alter(parts, "a20", "        jnz a20_shut  ", "        jnz .p92w\n.p92w:  ")),
        ("tick: the BIOS called with A20 as found", alter(parts, "tick", "        call a20_tick ", "        clc ; ")),
        ("tick: A20 left on", alter(parts, "tick", "        call a20_shut\n", "")),
        ("tick: the port not asked", alter(parts, "a20", "        test al, 02h\n        jz .no ", "        test al, 02h\n        ; ")),
        ("tick: a port not there", alter(parts, "a20", "        cmp al, 0FFh\n        je .no\n", "")),
        ("tick: bit 0 written back", alter(parts, "a20", "        and al, 0FEh                    ; never pulse the reset bit\n", "", 1)),
        ("tick: V86 mode not asked", alter(parts, "a20", "        jnz .no\n        call a20_check", "        call a20_check")),
        ("shut: a gate shut meanwhile written again", alter(parts, "a20", "        call a20_check\n        jc .x\n", "")),
        ("shut: a busy controller written to", alter(parts, "a20", "        jnz .x\n        mov al, 0D1h", "        mov al, 0D1h")),
        ("shut: the data written unasked", alter(parts, "a20", "        jnz .x\n        mov al, 0DDh", "        mov al, 0DDh")),
        ("shut: a short wait for the data", alter(parts, "a20", ".taken: xor cx, cx ", ".taken: mov cx, 4000 ; ")),
        ("shut: the sequence not ended", alter(parts, "a20", "        out 64h, al                     ; controller's", "        ; ")),
        ("shut: the reset line pulled", alter(parts, "a20", "0DDh", "0DCh")),
        ("shut: A20 on again", alter(parts, "a20", "0DDh", "0DFh")),
        ("shut: AX lost", alter(parts, "a20", ".x:     pop cx\n        pop ax\n", ".x:     pop cx\n        pop cx\n")),
        ("int13 by RETF 2, as it was", alter(parts, "int13", d2, "        popf\n        retf 2")),
        ("int13: the result's flags lost", alter(parts, "int13", "        or [bp+8], ax\n", "")),
        ("int13: the caller's arithmetic flags left in", alter(parts, "int13", "        and word [bp+8], 0F72Ah\n", "")),
        ("int13: OF not the result's", alter(parts, "int13", "        and ax, 08D5h ", "        and ax, 00D5h ")),
        ("int13: DF of the handler given", alter(parts, "int13", "        and ax, 08D5h ", "        and ax, 0CD5h ")),
        ("int13: IF of the handler given", alter(parts, "int13", "        and ax, 08D5h ", "        and ax, 0AD5h ")),
        ("int13: the caller's IF cleared", alter(parts, "int13", "0F72Ah", "0F52Ah")),
        ("int13: the caller's TF cleared", alter(parts, "int13", "0F72Ah", "0F62Ah")),
        ("int13: the CS read for the flags", alter(parts, "int13", "        or [bp+8], ax", "        or [bp+6], ax")),
        ("int13: the result's word left on the stack", alter(parts, "int13", "        add sp, 2\n", "")),
        ("int13: AX lost", alter(parts, "int13", "        push ax\n", "        push bx\n")),
        ("int13: the count below 0", alter(parts, "int13", "        adc byte [cs:in13], 0", "        adc byte [cs:in13], 0FFh")),
        ("INIT: PUSHAD before the test, as it was", alter(parts, "entry", "        push es\n", "        push es\n        pushad\n")),
        ("INIT: no test", alter(parts, "inc", test, "")),
        ("INIT: the 286's way only, as it was", alter(parts, "inc", "        je .less\n", "")),
        ("INIT: the 8086's way only", alter(parts, "inc", "        jz .less\n", "")),
        ("INIT: bit 15 alone for an 8086's four", alter(parts, "inc", "        cmp ax, 0F000h\n        je .less", "        test ax, 3000h\n        jnz .less")),
        ("INIT: FLAGS left as the test made them", alter(parts, "inc", "        push bx\n        popf\n        clc", "        clc")),
        ("INIT: BX not kept", alter(parts, "entry", "        pop bx\n        jne .is386", "        pop ax\n        jne .is386")),
        ("INIT: units left", alter(parts, "inc", "        mov byte [es:bx+0Dh], 0\n", "")),
        ("INIT: no error", alter(parts, "inc", "810Ch", "0100h")),
        ("INIT: DX not kept", alter(parts, "inc", "        pop dx\n        pop bx\n        pop ax\n        pop es", "        pop bx\n        pop bx\n        pop ax\n        pop es")),
        ("INIT: a 386's instruction in the refusal", alter(parts, "inc", "        mov dx, msg_no386\n", "        cpu 386\n        movzx dx, byte [reqptr]\n        mov dx, msg_no386\n")),
        ("every request tested", alter(parts, "entry", "        jne .is386\n", "")),
        ("ticks: midnight's count back to 0 not seen", alter(parts, "ticks", "        jae .a\n", "        jmp .a\n")),
        ("ticks: the count back to 0 counted as no tick",
         alter(parts, "ticks", "        mov eax, 1                      ; the count set back",
               "        mov eax, 0                      ; the count set back")),
        ("ticks: the last reading not kept", alter(parts, "ticks", ".a:     mov [cs:bx], edx\n", ".a:\n")),
        ("ticks: the count not started at 0",
         alter(parts, "ticks", "        mov dword [cs:bx+4], 0\n", "        mov dword [cs:bx+4], 1\n")),
        ("ticks: the count's low word alone, as it was",
         alter(parts, "ticks", "        mov eax, [046Ch]\n", "        movzx eax, word [046Ch]\n")),
        ("ticks: EAX not kept by the start",
         alter(parts, "ticks", "        pop eax\n        popf\n        ret\nrdcu_tick_past:", "        pop edx\n        popf\n        ret\nrdcu_tick_past:")),
        ("ticks: the counter read and written with interrupts on",
         alter(parts, "ticks", "        push edx\n        cli\n", "        push edx\n")),
        ("ticks: IF not put back", alter(parts, "ticks", "        pop edx\n        popf\n", "        pop edx\n        add sp, 2\n")),
        ("boot loop: one call more than the bound", alter(parts, "boot", "        jb .l ", "        jbe .l ")),
        ("boot loop: no hand-on to the loader's wait", alter(parts, "boot", "        jmp ldr_bootmore\n", "")),
        ("boot loop: the hand-on where the loader is started (state 1)", alter(parts, "boot", "        cmp byte [ldr_on], 2 ", "        cmp byte [ldr_on], 1 ")),
        ("boot loop: the units not given", alter(parts, "boot", "        mov [cb+CB_NUNITS], al\n", "")),
        ("boot loop: IRQ plan ignored", alter(parts, "boot", "        jz .result\n", "        jmp .result\n")),
        ("boot loop: IRQ hook omitted", alter(parts, "boot", "        call rdcu_irq_hook\n", "")),
        ("boot loop: IRQ retention omitted", alter(parts, "boot", "        mov byte [irq_kept], 1\n", "")),
        ("boot loop: IRQ marked kept before hooking",
         alter(parts, "boot", "        call rdcu_irq_hook\n        mov byte [irq_kept], 1\n",
               "        mov byte [irq_kept], 1\n        call rdcu_irq_hook\n")),
        ("boot loop: repeated IRQ plan rehooks", alter(parts, "boot", "        jne .next\n", "")),
        ("boot loop: new IRQ plan waits before continuing",
         alter(parts, "boot", "        jmp .l\n.result:", "        jmp .next\n.result:")),
        ("boot loop: repeated IRQ plan skips the wait",
         alter(parts, "boot", "        jne .next\n", "        jne .l\n")),
        ("apm stop: serial passes allowed during stop",
         alter(parts, "apmstop", "        inc byte [cs:stop_run]", "        ; no stop fence")),
        ("apm stop: serial passes still blocked on return",
         alter(parts, "apmstop", "        dec byte [cs:stop_run]\n", "")),
        ("suspend: serial passes allowed in the BIOS",
         alter(parts, "apm15", "        call call15                     ; the BIOS",
               "        dec byte [cs:stop_run]\n        call call15                     ; the BIOS")),
        ("suspend: serial passes still blocked on return",
         alter(parts, "apm15", "        dec byte [cs:stop_run]\n        call apm_now",
               "        call apm_now")),
        ("refused suspend: serial passes still blocked on return",
         alter(parts, "apm15", "        dec byte [cs:stop_run]\n        pop si",
               "        pop si")),
        ("unseen resume: serial passes still blocked on return",
         alter(parts, "resume", "        dec byte [cs:stop_run]\n", "")),
        ("an unseen resume clears the count an outer suspend holds",
         alter(parts, "resume", "        dec byte [cs:stop_run]\n", "        mov byte [cs:stop_run], 0\n")),
        ("apm stop: one call more than the bound", alter(parts, "apmstop", "        jae .late\n", "        ja .late\n")),
        ("apm stop: the counter not started", alter(parts, "apmstop", "        call rdcu_tick_start\n        mov dword", "        mov dword")),
        ("apm stop: late not set",
         alter(parts, "apmstop", "mov byte [cs:apm_late], 1 ", "mov byte [cs:apm_late], 0 ")),
        ("apm stop: the gate's counter", alter(parts, "apmstop", ".w:     mov bx, apm_tk\n", ".w:     mov bx, rst_tk\n")),
        ("apm stop: the first call has no NEWSTOP",
         alter(parts, "apmstop", "        or bx, RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK\n", "")),
        ("apm stop: a flush counted in the bound",
         alter(parts, "apmstop", "        jz .w\n        mov bx, apm_tk ", "        jmp .w\n        mov bx, apm_tk ")),
        ("apm stop: NEWSTOP sent after an accepted call",
         alter(parts, "apmstop", "        mov byte [cs:apm_newstop], 0\n", "")),
        ("apm stop: NEWSTOP cleared on refusal",
         alter(parts, "apmstop", "        je .w\n        mov byte [cs:apm_newstop], 0\n",
               "        mov byte [cs:apm_newstop], 0\n        je .w\n")),
        ("restart gate: one tick late", alter(parts, "rstgate", "        jb .shut\n", "        jbe .shut\n")),
        ("restart gate: BX not kept",
         alter(parts, "rstgate", "        pop bx\n        pop eax\n", "        pop eax\n        pop eax\n")),
        ("restart gate: the start not owed",
         alter(parts, "rstgate", "        mov byte [cs:ho_owed], 1 ", "        mov byte [cs:ho_owed], 0 ")),
        ("resume: midnight's day not added", alter(parts, "resume", "        add eax, 1800B0h ", "        add eax, 0 ")),
        ("resume: the 16-bit difference, as it was",
         alter(parts, "resume", "        sub eax, [cs:apm_tick]\n        jae .t\n",
               "        sub ax, [cs:apm_tick]\n        movzx eax, ax\n        jmp .t\n")),
        ("resume: one tick more", alter(parts, "resume", "        jae .seen\n", "        ja .seen\n")),
    ]


def check_copy(item):
    i, (what, parts), nasm, root = item
    work = os.path.join(root, "copy-%03d" % i)
    os.makedirs(work, exist_ok=True)
    codes = build(parts, nasm, work, "altered")
    if what.startswith("kq retry: "):
        model = Test(codes)
        model.kq_mixed_timeout()
        if all(any(f.startswith(case) for f in model.fails)
               for case in ("mixed queue: D3h", "mixed queue: D2h")):
            return 0
        print("FAIL expected failures in both mixed queues: " + what)
        return 1
    model = Test(codes, True)
    model.run()
    if not model.fails:
        print("FAIL an altered copy passed: " + what)
        return 1
    return 0


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    if os.path.isfile(a.nasm):
        a.nasm = os.path.abspath(a.nasm)
    jobs = altpar.jobs_from(a)
    os.makedirs(a.work, exist_ok=True)
    parts = sources()
    t = Test(build(parts, a.nasm, a.work, "shellvec"))
    t.run()
    for f in t.fails[:20]:
        print("FAIL " + f)
    print("shellvec: %d checks, %d failures" % (t.checks, len(t.fails)))
    bad = len(t.fails)
    alts = altered(parts)
    items = ((i, alt, a.nasm, a.work) for i, alt in enumerate(alts, 1))
    rcs = altpar.run_ordered(check_copy, items, jobs, processes=True,
                             suite="shellvec", name=lambda item: item[1][0])
    if rcs is None:
        return 130
    bad += sum(rcs)
    print("shellvec: %d altered copies, each refused" % len(alts) if not bad else "shellvec: failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
