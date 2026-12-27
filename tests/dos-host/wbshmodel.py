#!/usr/bin/env python3
"""wbshmodel.py - the host test of RDCUDOS.SYS's side of the link to the Windows 9x boot
VxD (src/dos/rdcuwbsh.inc, and the boot gate in src/dos/rdcuwin.inc; design record 0051,
section 6, with the quiesce of its section 5.1).

Test code, not a driver of this project; written new in rdc-usb-dos. rdcuwbsh.inc and
the gate's lines of rdcuwin.inc (from ho_on to the request the gate refused) are written
to a work folder and assembled by NASM with RDCU_WB_LINK and stubs for the image's
calls (rdcu_timed), the request stack (apm_run), the stop's loop (apm_stop_body, which
the stub runs as rdcures.inc's does: its argument, with RDCU_TA_NEWSTOP and
RDCU_TA_SLOWOK on the first call taken, until RDCU_TR_STOPPED or its bound), the
served-disk test and cds_sync, and run by tests/boot/rm386.py's interpreter of the 386's
real mode, with interface 0.8 and 0.13 both. The cases: a fake caller of the link's
two calls (info and take) as the VxD makes them, and each refusal (no group, a second
take, another version, no generation, the reserved call 2, a take after the take-back); the boot gate (the timer's polls and a real-mode INT 13h
transfer admitted while the group is offered, everything else refused, nothing once the
group is taken); INT 2Fh 1605h's part (Windows 3.x, WINBOOT off, a companion selected,
/WIN, a disk not served and the image's refusal all left to the refusal of question 104;
the gate closed before the quiesce's first call; the block's header written and offered
with a new session after the fill; the quiesce late or the fill refused, each undone by the
take-back and left to the refusal of question 104); the take-back at 1606h and at the first real-mode INT 13h call after
a take, once. Each altered copy must fail.

    python wbshmodel.py --nasm EXE --work DIR

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
DOS = os.path.join(REPO, "src", "dos")
INC = os.path.join(REPO, "src", "include")
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "boot")))
sys.path.insert(0, os.path.dirname(HERE))
import altpar  # noqa: E402
import rm386  # noqa: E402

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS, FS, GS = range(6)
SEG = 0x1000
SSEG = 0x3000
LIN = 0x12340                   # drv_lin as INIT left it: not the segment's own, so that the fill's address is the shell's word

NONE, OFFERED, TAKEN = range(3)
SRC = [DOS]
SIG = 0x42434452
TA_STOP, TA_PLAN, TA_QUIESCE, TA_FILL, TA_BACK = 5, 21, 22, 23, 24
TR_READY, TR_NONE, TR_FILLED, TR_FAILED, TR_STOPPED = 72, 73, 78, 79, 16
NEWSTOP = 0x300                 # the loop's first call: RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK (rdcures.inc)
APM_TICKS = 91                  # rdcures.inc: the stop loop's bound, in the stub its count of calls

NAMES = ["wb_al_boot", "rdcu_gate", "rdcu_wb_start", "rdcu_wb_end", "rdcu_wb_i13", "wb_link", "wb_want",
         "wb_phase", "wb_winver", "wb_session", "wb_gate", "ho_on", "ho_pass", "drv_lin", "stop", "ho_n", "int2f_end", "win_on", "old2f",
         "apm_stoparg", "apm_late", "apm_newstop", "ho_target", "ho_switches"]

STUB = """; written by tests/dos-host/wbshmodel.py; not tracked
        bits 16
        cpu 386
        org 0
%%define RDCU_API_V09 %d
%%define RDCU_WB_LINK
%%define RDCU_WINBOOT_ON 0
%%define RDCU_WINBOOT_ON 0
%%include "rdcubhl.inc"
RDCU_E_TIMER    equ 2
RDCU_TA_STOP    equ 5
RDCU_TR_STOPPED equ 16
RDCU_TA_NEWSTOP equ 0100h
RDHO_SW_WIN     equ 1
        dw %s
                align 4
drv_lin         dd %d
rst_on          db 0
apm_stoparg     db RDCU_TA_STOP
apm_late        db 0
apm_newstop     db 0
win_on          db 0
                align 4
old2f           dw old2f_iret, %d
old2f_iret:     iret
vcpi_pmentry    dd 0                    ; the gate's hand-over check (shellapi.py)
s14_session_end: ret
rdcu_in13_reset: ret
wcb_win         db 0
rdcu_ho_dma_retry: ret
ho_target       db 0
ho_switches     db 0
ho_gone         db 0
ho_winver       dw 0                    ; 1605h's DI (rdcuwin.inc)
rdcu_rst_gate:  clc
                ret
e9_str:         ret
e9_dec:         ret
rdcu_timed:     int 0F0h
                ret
apm_run:        pushad
                call si
                cli
                popad
                ret
apm_stop_body:  int 0F2h
                ret
rdcu_ho_served: int 0F5h
                ret
cds_sync:       int 0F6h
                ret
stop:           hlt
"""


def read(name):
    with open(os.path.join(SRC[0], name), encoding="ascii", newline="") as f:
        return f.read().replace("\r\n", "\n")


def sources():
    win = read("rdcuwin.inc")
    gate = win[win.index("ho_on "):win.index("; A request the gate")]
    res = read("rdcures.inc")
    i = res.index(".end:   push dx")
    j = res.index(".rtc_return:\n", i)
    end = res[i:j].replace("        call rdcu_ho_revoke\n        pushf\n        jc .off\n        call rdcu_ho_take\n"
                           ".off:   popf\n        call rdcu_ho_notice\n", "        int 0F7h\n")
    assert end.count("int 0F7h") == 1
    # rdcu_int2f's answer to 1606h as it is, but for the hand-over's own return
    return gate + "\nint2f_end:\n" + end + ".rtc_return:\n.ret:   iret\n", read("rdcuwbsh.inc")


def build(gate, wbsh, nasm, work, name, api):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write("\n".join([STUB % (api, ", ".join(NAMES), LIN, SEG), gate, wbsh, ""]))
    altpar.run([nasm, "-f", "bin", "-I" + INC + os.sep, "-o", out, asm], cwd=work, check=True)
    with open(out, "rb") as f:
        return f.read()


def alter(text, old, new):
    assert text.count(old) == 1, (old, text.count(old))
    return text.replace(old, new)


def altered(gate, wbsh):
    """(what, gate text, rdcuwbsh.inc text)"""
    g, w = gate, wbsh
    return [
        ("info answers an offer where no group is held",
         g, alter(w, "wb_al_boot:\n        cmp byte [cs:wb_phase], 1\n        jne .none\n", "wb_al_boot:\n")),
        ("a take with no group answered as an info",
         g, alter(w, "        cmp bl, RDCU_BHL_INFO\n        je .ret\n", "        jmp .ret\n")),
        ("a second take accepted",
         g, alter(w, "        cmp dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_OFFERED\n        jne .no\n", "")),
        ("a take of another version accepted",
         g, alter(w, "        cmp si, RDCU_MSBV_VERSION3\n        jne .no\n", "")),
        ("a take with no generation accepted",
         g, alter(w, "        test edx, edx\n        jz .no\n", "")),
        ("the generation not kept at the take",
         g, alter(w, "        mov [cs:wb_link + RDCU_MSBV_DOSCLAIM.Generation], edx\n", "")),
        ("the reserved call 2 answered as a take",
         g, alter(w, "        cmp bl, RDCU_BHL_TAKE\n        jne .no\n", "")),
        ("the take leaves the boot gate admitting",
         g, alter(w, "        mov byte [cs:wb_gate], 2        ; DOS touches the group no more: no call admitted\n", "")),
        ("a call of another kind admitted by the boot gate",
         alter(g, "        cmp ebx, WB_TA_I13\n        jne .no\n", ""), w),
        ("an INT 13h transfer admitted in V86 mode",
         alter(g, "        test al, 1\n        pop ax\n        jnz .no\n", "        pop ax\n"), w),
        ("the boot gate admits once the group is taken",
         alter(g, "        cmp byte [cs:wb_gate], 2\n        je .taken\n        cmp byte [cs:wb_gate], 1\n        jne .no\n", "        cmp byte [cs:wb_gate], 0\n        je .no\n"), w),
        ("the boot gate not asked: every call refused",
         alter(g, "        call wb_admit                   ; record 0051, section 5.1: the boot gate\n        jnc .mode\n", ""), w),
        ("an image call that is not a timer call admitted",
         alter(g, "        cmp eax, RDCU_E_TIMER\n        jne .no\n        cmp byte [cs:wb_gate], 2", "        cmp byte [cs:wb_gate], 2"), w),
        ("Windows 3.x given the quiesce",
         g, alter(w, "        cmp word [cs:wb_winver], 0400h\n        jb .no\n", "")),
        ("WINBOOT off given the quiesce",
         g, alter(w, "        cmp byte [cs:wb_want], 0\n        je .no\n", "")),
        ("offered with a companion selected",
         g, alter(w, "        cmp byte [cs:ho_target], 0\n        jne .no\n", "")),
        ("offered under /WIN",
         g, alter(w, "        test byte [cs:ho_switches], RDHO_SW_WIN\n        jnz .no\n", "")),
        ("a disk not served given the quiesce",
         g, alter(w, "        call rdcu_ho_served\n        jnc .no\n", "")),
        ("the image's refusal of the plan not heeded",
         g, alter(w, "        cmp eax, RDCU_TR_WB_READY\n        jne .refuse\n", "")),
        ("the boot gate set after the quiesce",
         g, alter(w, "        mov byte [cs:wb_gate], 1\n        mov byte [cs:ho_pass], 1\n        mov al, RDCU_TA_WB_QUIESCE\n        call wb_run\n",
                  "        mov byte [cs:ho_pass], 1\n        mov al, RDCU_TA_WB_QUIESCE\n        call wb_run\n        mov byte [cs:wb_gate], 1\n")),
        ("a quiesce past its bound offered",
         g, alter(w, "        call wb_run\n        jc .fail\n", "        call wb_run\n")),
        ("the loop's bound read the other way",
         g, alter(w, "        cmp byte [cs:apm_late], 1\n        cmc\n", "        cmp byte [cs:apm_late], 1\n")),
        ("the stop's argument left as the link's",
         g, alter(w, "        mov byte [cs:apm_stoparg], RDCU_TA_STOP\n", "")),
        ("a failed quiesce not undone",
         g, alter(w, ".fail:  call wb_take_back               ; nothing offered: the image starts what it stopped\n", ".fail:\n")),
        ("a failed quiesce left as a take-back made",
         g, alter(w, "        call wb_end_phase\n        call cds_sync\n", "        call cds_sync\n")),
        ("a failed quiesce lets Windows start",
         g, alter(w, "        call cds_sync\n.refuse:\n", "        call cds_sync\n        popad\n        stc\n        ret\n.refuse:\n")),
        ("a refused fill offered",
         g, alter(w, "        cmp eax, RDCU_TR_WB_FILLED\n        jne .fail\n", "")),
        ("the block offered before the fill",
         g, alter(w, "        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_NONE\n        inc dword",
                  "        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_OFFERED\n        inc dword")),
        ("the block's signature not written",
         g, alter(w, "        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.Signature], RDCU_MSBV_DOSCLAIM_SIGNATURE\n", "")),
        ("the block's size not written",
         g, alter(w, "        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.Size], RDCU_MSBV_DOSCLAIM_size\n", "")),
        ("a session of 0 offered",
         g, alter(w, "        jnz .sess\n        inc dword [cs:wb_session]\n", "")),
        ("the units' letters left to Windows",
         g, alter(w, "        call cds_sync                   ; the units hold no disk", "        ; the units hold no disk")),
        ("the offer not marked for the link's calls",
         g, alter(w, "        mov byte [cs:wb_phase], 1\n        mov byte [cs:ho_pass], 0\n", "        mov byte [cs:ho_pass], 0\n")),
        ("1606h makes the take-back twice",
         g, alter(w, "        cmp byte [cs:wb_phase], 2\n        je .made\n", "")),
        ("1606h leaves the hand-over's start to be made",
         g, alter(w, ".made:  call wb_end_phase\n        stc\n", ".made:  call wb_end_phase\n        clc\n")),
        ("the gate not opened after the take-back",
         g, alter(w, ".open:  mov byte [cs:wb_gate], 0\n        mov byte [cs:ho_on], 0\n", ".open:  mov byte [cs:wb_gate], 0\n")),
        ("the take-back's calls made with the boot gate admitting",
         g, alter(w, "        mov byte [cs:wb_gate], 2        ; admits this loop's calls and no tick's (wb_admit)\n", "")),
        ("the take-back's loop with every call admitted",
         g, alter(w, "        mov byte [cs:ho_pass], 0        ; a quiesce that failed left it\n", "        mov byte [cs:ho_pass], 1\n")),
        ("any call admitted while the group is taken",
         alter(g, ".taken: cmp bl, WB_TA_BACK\n        je .yes\n", ".taken: jmp short .yes\n"), w),
        ("the take-back's calls refused", alter(g, ".taken: cmp bl, WB_TA_BACK\n        je .yes\n", ".taken:\n"), w),
        ("a take-back owed not asked again by a later 1606h",
         alter(g, "        jne .ret\n        call rdcu_wb_end\n", "        jmp .ret\n        call rdcu_wb_end\n"), w),
        ("the link's calls answered after the take-back",
         g, alter(w, "        mov byte [cs:wb_phase], 2       ; claimed first: the loop below lets interrupts in\n", "")),
        ("the take-back claimed only once it is made",
         g, alter(alter(w, "        mov byte [cs:wb_phase], 2       ; claimed first: the loop below lets interrupts in\n", ""),
                  "        mov byte [cs:ho_on], 0\n        popad\n", "        mov byte [cs:ho_on], 0\n        mov byte [cs:wb_phase], 2\n        popad\n")),
        ("an INT 13h call takes back a group never taken",
         g, alter(w, "        cmp dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_TAKEN\n        jb .x\n", "")),
        ("a take-back the image never took opens the gate",
         g, alter(w, "        cmp byte [cs:apm_newstop], 0    ; 1 still: no call of the loop was taken\n        je .open\n", "        jmp .open\n")),
        ("a take-back owed forgotten at 1606h", g, alter(w, "        cmp byte [cs:wb_phase], 3\n        je .x\n", "")),
        ("a take-back owed not asked again by INT 13h", g, alter(w, "        cmp byte [cs:wb_phase], 3\n        je .real\n", "")),
        ("an INT 13h call's claim with interrupts let in",
         g, alter(w, "        cli                             ; no 1606h between the phase read and its claim\n", "")),
        ("an INT 13h call in V86 mode takes back",
         g, alter(w, "        test al, 1\n        pop ax\n        jnz .x\n", "        pop ax\n")),
    ]


class First(Exception):
    pass


class Machine:
    def __init__(self, binary):
        self.b = binary
        self.off = {n: binary[2 * i] | binary[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        self.c = rm386.CPU()
        self.c.limit = 400000
        self.c.mem[SEG * 16:SEG * 16 + len(binary)] = binary
        self.calls = []                 # the image's calls: (eax, ebx, ho_on, ho_pass, wb_gate)
        self.dos = []
        self.phases = []                # each image call's TA and wb_phase then
        self.stops = 0
        self.loops = []
        self.cds = 0
        self.served = True
        self.answer = {}                # the image: TA -> a function of the call's number of that TA
        self.n = {}
        self.fill_state = None
        c = self.c
        c.ints[0xF0] = self.timed
        c.ints[0xF2] = self.stop_body
        c.ints[0xF5] = self.hoserved
        c.ints[0xF6] = self.cdsync
        self.handover = 0               # 1606h gone on to the hand-over's return
        c.ints[0xF7] = self.handed
        c.ints[0x21] = self.int21
        self.regs()

    def a(self, name):
        return SEG * 16 + self.off[name]

    def b8(self, name, v=None):
        if v is not None:
            self.c.mem[self.a(name)] = v
        return self.c.mem[self.a(name)]

    def d32(self, name, at=0, v=None):
        p = self.a(name) + at
        if v is not None:
            self.c.mem[p:p + 4] = struct.pack("<I", v & 0xFFFFFFFF)
        return struct.unpack_from("<I", self.c.mem, p)[0]

    def timed(self, c):
        eax, ebx = c.get(AX, 32), c.get(BX, 32)
        self.calls.append((eax, ebx, self.b8("ho_on"), self.b8("ho_pass"), self.b8("wb_gate")))
        self.phases.append((ebx & 0xFF, self.b8("wb_phase")))
        ta = ebx & 0xFF
        if ta == TA_FILL:
            self.fill_state = self.d32("wb_link", 12)
        k = self.n.get(ta, 0)
        self.n[ta] = k + 1
        f = self.answer.get(ta)
        c.put(AX, 32, (f(k) if f else 0) & 0xFFFFFFFF)

    def stop_body(self, c):
        """rdcures.inc's loop: the argument, the first call taken marked, until stopped or the bound"""
        arg = self.b8("apm_stoparg")
        self.loops.append(arg)
        self.claimed_if = c.iflag       # as the loop is come to, before it lets interrupts in
        if arg == TA_STOP:
            self.stops += 1
            self.b8("apm_late", 0)
            return
        first, late = True, 1
        for _ in range(APM_TICKS):
            c.put(AX, 32, 2)                    # RDCU_E_TIMER
            c.put(BX, 32, arg | (NEWSTOP if first else 0))
            self.timed(c)
            r = c.get(AX, 32)
            if r == 0xFFFFFFFF:
                continue
            first = False
            if r & TR_STOPPED:
                late = 0
                break
        self.b8("apm_late", late)
        self.b8("apm_newstop", int(first))

    def hoserved(self, c):
        c.cf = int(self.served)

    def handed(self, c):
        self.handover += 1

    def cdsync(self, c):
        self.cds += 1

    def int21(self, c):
        a = c.s[DS] * 16 + c.get(DX, 16)
        self.dos.append(bytes(c.mem[a:c.mem.index(0x24, a)]).decode("ascii"))

    def regs(self, eax=0x11112222, ebx=0x33334444, ecx=0x55556666, edx=0x77778888, esi=0x9999AAAA,
             edi=0xBBBBCCCC, ebp=0xDDDD0100, es=0x5555, ds=0x6666):
        c = self.c
        for r, v in ((AX, eax), (BX, ebx), (CX, ecx), (DX, edx), (SI, esi), (DI, edi), (BP, ebp)):
            c.put(r, 32, v)
        c.s[ES], c.s[DS], c.s[SS], c.s[CS] = es, ds, SSEG, SEG
        c.put(SP, 16, 0x0F00)

    def snap(self):
        c = self.c
        return [c.get(r, 32) for r in (AX, BX, CX, DX, SI, DI, BP)] + [c.s[ES], c.s[DS], c.get(SP, 16)]

    def near(self, entry, msw=0, iflag=1):
        """a near call of entry, to its return"""
        c = self.c
        c.msw = msw
        c.iflag = iflag
        c.push(self.off["stop"], 16)
        c.ip = self.off[entry]
        c.stops = {(SEG, self.off["stop"]): "returned"}
        return self.go()

    def interrupt(self, entry, iflag=1, cf=0):
        """an INT's frame, the caller's flags with IF and CF as given, to the IRET"""
        c = self.c
        c.iflag = iflag
        c.cf = cf
        c.push(c.flags_word(), 16)
        c.push(SEG, 16)
        c.push(self.off["stop"], 16)
        c.iflag = 0
        c.ip = self.off[entry]
        c.stops = {(SEG, self.off["stop"]): "returned"}
        return self.go()

    def go(self):
        try:
            self.c.run()
        except rm386.Stop as e:
            return None if e.why == "returned" else "stopped: %s" % e.why
        except (rm386.Unsupported, rm386.Halt, IndexError, ValueError, KeyError) as e:
            return "stopped: %r" % e
        return "ran off"


class Suite:
    def __init__(self, binaries, first=False):
        self.binaries = binaries
        self.first = first
        self.checks = 0
        self.fails = []

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def new(self, api, phase=1, state=OFFERED, gate=1, ho_on=1, gen=0):
        m = Machine(self.binaries[api])
        m.b8("wb_phase", phase)
        m.b8("wb_gate", gate)
        m.b8("ho_on", ho_on)
        m.d32("wb_link", 12, state)
        m.d32("wb_link", 20, gen)
        return m

    # ---- the link's two calls, from V86 mode as the VxD makes them ----
    def call_boot(self, m, what, bl, edx=0, si=0, ax_want=None):
        m.regs(eax=0x00C805, ebx=0x12340000 | bl, edx=edx, esi=0xABCD0000 | si)
        before = m.snap()
        err = m.interrupt("wb_al_boot", iflag=1, cf=1)
        self.chk(err is None, "%s: %s" % (what, err))
        after = m.snap()
        ax = after[0] & 0xFFFF
        if ax_want is not None:
            self.chk(ax == ax_want, "%s: AX %04X" % (what, ax))
        self.chk((after[0] >> 16) == (before[0] >> 16), "%s: EAX's high half changed" % what)
        same = [i for i in range(1, 10) if i not in (1, 7)]          # all but EBX and ES, which info answers
        self.chk(all(after[i] == before[i] for i in same), "%s: a register changed" % what)
        if not (bl == 0 and ax == 0):
            self.chk(after[1] == before[1] and after[7] == before[7], "%s: ES:BX changed" % what)
        self.chk(m.c.iflag == 1 and m.c.cf == 1, "%s: the caller's flags not as it gave them" % what)
        return after

    def link_cases(self, api):
        for phase in (0, 2):
            m = self.new(api, phase=phase, state=OFFERED, gate=0, ho_on=0)
            w = "phase %d" % phase
            self.call_boot(m, "info, no group, " + w, 0, ax_want=2)
            self.call_boot(m, "take, no group, " + w, 1, edx=5, si=3, ax_want=3)
            self.chk(m.d32("wb_link", 12) == OFFERED and m.d32("wb_link", 20) == 0, "take, no group: the block changed")
            m.d32("wb_link", 12, TAKEN)
            self.call_boot(m, "call 2, no group, " + w, 2, edx=0, ax_want=3)
            self.chk(m.d32("wb_link", 12) == TAKEN, "call 2, no group: the block changed")
        # the fake caller: info, the block read and checked, take
        m = self.new(api)
        for at, v in ((0, SIG), (4, 3), (8, 1264), (16, 0x51)):
            m.d32("wb_link", at, v)
        r = self.call_boot(m, "info", 0, ax_want=0)
        lin = r[7] * 16 + (r[1] & 0xFFFF)
        self.chk(r[7] == SEG and (r[1] & 0xFFFF) == m.off["wb_link"] and (r[1] >> 16) == 0x1234,
                 "info: ES:BX the block, EBX's high half kept")
        sig, ver, size, st, sess = struct.unpack_from("<5I", m.c.mem, lin)
        self.chk((sig, ver, size, st, sess) == (SIG, 3, 1264, OFFERED, 0x51), "info: the block's header %r" %
                 ((sig, ver, size, st, sess),))
        self.call_boot(m, "take, version 2", 1, edx=77, si=2, ax_want=3)
        self.call_boot(m, "take, version 4", 1, edx=77, si=4, ax_want=3)
        self.call_boot(m, "take, generation 0", 1, edx=0, si=3, ax_want=3)
        self.call_boot(m, "the reserved call 2 before the take", 2, edx=77, si=3, ax_want=3)
        self.chk(m.d32("wb_link", 12) == OFFERED and m.d32("wb_link", 20) == 0 and m.b8("wb_gate") == 1,
                 "refused calls: the block or the gate changed")
        self.call_boot(m, "take", 1, edx=0x80000077, si=3, ax_want=0)
        self.chk(m.d32("wb_link", 12) == TAKEN and m.d32("wb_link", 20) == 0x80000077, "take: taken, the generation kept")
        self.chk(m.b8("wb_gate") == 2, "take: the boot gate admits nothing more")
        self.call_boot(m, "a second take", 1, edx=0x99, si=3, ax_want=3)
        self.chk(m.d32("wb_link", 20) == 0x80000077, "a second take: the generation changed")
        self.call_boot(m, "info, taken", 0, ax_want=0)
        self.call_boot(m, "the reserved call 2", 2, edx=0x80000077, si=3, ax_want=3)
        self.chk(m.d32("wb_link", 12) == TAKEN, "the reserved call 2: the state changed")
        self.call_boot(m, "an operation not known", 7, edx=1, si=3, ax_want=3)

    # ---- the boot gate ----
    def gate(self, m, what, eax, ebx, admit, msw=0, ho_pass=0):
        m.b8("ho_pass", ho_pass)
        n = m.d32("ho_n")
        m.regs(eax=eax, ebx=ebx)
        before = m.snap()
        err = m.near("rdcu_gate", msw=msw)
        self.chk(err is None, "%s: %s" % (what, err))
        self.chk(m.snap() == before, "%s: a register changed" % what)
        self.chk(m.c.cf == (0 if admit else 1), "%s: CF %d" % (what, m.c.cf))
        self.chk(m.d32("ho_n") == n + (0 if admit else 1), "%s: the refusals' count" % what)

    def gate_cases(self, api):
        m = self.new(api)
        self.gate(m, "offered: the timer's poll", 2, 0, True)
        self.gate(m, "offered: an INT 13h transfer in real mode", 2, 3, True)
        for ebx, name in ((2, "a device request"), (5, "the stop"), (6, "the start"), (7, "the interface's call"),
                          (9 | 0x300, "an interrupt"), (12, "a serial pass"), (13, "the hand-over's snapshot"),
                          (17, "a bounded call"), (TA_QUIESCE, "the quiesce"), (0x10003, "a transfer's high bits")):
            self.gate(m, "offered: " + name, 2, ebx, False)
        self.gate(m, "offered: another entry", 3, 0, False)
        self.gate(m, "offered: the hand-over's own calls", 2, 5, True, ho_pass=1)
        self.gate(m, "offered: an INT 13h transfer in V86 mode", 2, 3, False, msw=1)
        m = self.new(api, state=TAKEN, gate=2)
        self.gate(m, "taken: the timer's poll", 2, 0, False)
        self.gate(m, "taken: an INT 13h transfer", 2, 3, False)
        self.gate(m, "taken: the take-back's own calls", 2, TA_BACK, True)
        self.gate(m, "taken: the take-back's first call", 2, TA_BACK | NEWSTOP, True)
        self.gate(m, "taken: another entry", 3, TA_BACK, False)
        self.gate(m, "taken: the stop", 2, 5, False)
        m = self.new(api, phase=0, state=NONE, gate=0)
        self.gate(m, "the hand-over's gate: the timer's poll", 2, 0, False)
        self.gate(m, "the hand-over's gate: an INT 13h transfer", 2, 3, False)
        m = self.new(api, phase=0, state=NONE, gate=0, ho_on=0)
        self.gate(m, "open: a device request", 2, 2, True)

    # ---- 1605h ----
    def start(self, api, what, want=1, ver=0x0400, served=True, plan=TR_READY, quiesce=None, fill=TR_FILLED,
              session=0, target=0, switches=0):
        m = self.new(api, phase=0, state=NONE, gate=0, ho_on=0)
        m.b8("wb_want", want)
        m.b8("ho_target", target)
        m.b8("ho_switches", switches)
        m.c.mem[m.a("wb_winver"):m.a("wb_winver") + 2] = struct.pack("<H", ver)
        m.d32("wb_session", 0, session)
        m.served = served
        m.answer = {TA_PLAN: lambda k: plan, TA_QUIESCE: quiesce or (lambda k: 0 if k < 3 else TR_STOPPED | 5),
                    TA_FILL: lambda k: fill, TA_BACK: lambda k: TR_STOPPED if k else 0}
        m.regs()
        before = m.snap()
        err = m.near("rdcu_wb_start")
        self.chk(err is None, "%s: %s" % (what, err))
        self.chk(m.snap() == before, "%s: a register changed" % what)
        self.chk(m.b8("apm_stoparg") == TA_STOP, "%s: the stop's argument not put back" % what)
        return m

    def start_cases(self, api):
        for what, kw in (("Windows 3.1", dict(ver=0x030A)), ("Windows 3.0", dict(ver=0x0300)),
                         ("WINBOOT off", dict(want=0)), ("a disk not served", dict(served=False)),
                         ("a companion selected", dict(target=2)), ("/WIN", dict(switches=1))):
            m = self.start(api, what, **kw)
            self.chk(m.c.cf == 0 and not m.calls and not m.loops and m.b8("ho_on") == 0 and m.b8("wb_gate") == 0,
                     "%s: left to the refusal, nothing done" % what)
        for plan in (TR_NONE, 74, 75, 0xFFFFFFFF):
            m = self.start(api, "plan %X" % plan, plan=plan)
            self.chk(m.c.cf == 0 and len(m.calls) == 1 and m.calls[0][1] == TA_PLAN and not m.loops,
                     "plan %X: left to the refusal after the plan alone" % plan)
            self.chk(m.b8("ho_on") == 0 and m.b8("wb_gate") == 0 and m.b8("ho_pass") == 0 and m.stops == 0,
                     "plan %X: the gate touched" % plan)
            self.chk(m.d32("wb_link") == 0, "plan %X: the link block written" % plan)
        m = self.start(api, "Windows 95", ver=0x0400)
        self.chk(m.c.cf == 1, "offered: Windows starts")
        tas = [x[1] for x in m.calls]
        lin = (LIN + m.off["wb_link"]) << 8 | TA_FILL
        self.chk(tas == [TA_PLAN, TA_QUIESCE | NEWSTOP, TA_QUIESCE, TA_QUIESCE, TA_QUIESCE, lin],
                 "offered: the calls %r" % [hex(x) for x in tas])
        self.chk(m.loops == [TA_QUIESCE], "offered: the quiesce by the stop's loop, no stop")
        self.chk(all(x[2:] == (1, 1, 1) for x in m.calls[1:]), "offered: the gate not closed for the quiesce and the fill")
        hdr = struct.unpack_from("<6I", m.c.mem, m.a("wb_link"))
        self.chk(hdr == (SIG, 3, 1264, OFFERED, 1, 0), "offered: the header %r" % (hdr,))
        self.chk(m.fill_state == NONE, "offered: the block not offered while it is filled")
        self.chk(m.d32("wb_session") == 1, "offered: session 1")
        self.chk(m.b8("wb_phase") == 1 and m.b8("ho_on") == 1 and m.b8("wb_gate") == 1 and m.b8("ho_pass") == 0,
                 "offered: the boot gate")
        self.chk(m.cds == 1 and m.stops == 0 and not m.dos, "offered: the letters given up once, no stop")
        m = self.start(api, "Windows 98 SE", ver=0x040A, session=0xFFFFFFFF)
        self.chk(m.c.cf == 1 and m.d32("wb_link", 16) == 1, "a session never 0")
        m = self.start(api, "Windows ME", ver=0x0490, session=6)
        self.chk(m.d32("wb_link", 16) == 7, "a new session at each offer")
        m = self.start(api, "first call refused", quiesce=lambda k: 0xFFFFFFFF if k < 2 else TR_STOPPED)
        tas = [x[1] for x in m.calls]
        self.chk(tas[1:4] == [TA_QUIESCE | NEWSTOP] * 3 and m.d32("wb_link", 12) == OFFERED,
                 "first call refused: the mark kept %r" % [hex(x) for x in tas])
        for what, kw in (("the quiesce late", dict(quiesce=lambda k: 0)),
                         ("the quiesce refused throughout", dict(quiesce=lambda k: 0xFFFFFFFF)),
                         ("the quiesce not made: the fill refused", dict(fill=TR_FAILED))):
            m = self.start(api, what, **kw)
            self.chk(m.c.cf == 0, "%s: Windows left to the refusal" % what)
            self.chk(m.stops == 0 and m.loops == [TA_QUIESCE, TA_BACK] and m.b8("wb_phase") == 0,
                     "%s: the take-back, no stop: %r" % (what, m.loops))
            self.chk(m.b8("ho_on") == 0 and m.b8("wb_gate") == 0 and m.b8("ho_pass") == 0, "%s: the gate open again" % what)
            self.chk(all(x[2:] == (1, 0, 2) for x in m.calls if x[1] & 0xFF == TA_BACK), "%s: the take-back's own calls alone" % what)
            self.chk(m.cds == 1 and not m.dos, "%s: the letters told again, no line of its own" % what)
            self.chk(m.d32("wb_link", 12) != OFFERED, "%s: not offered" % what)
            if "late" in what or "throughout" in what:
                self.chk(not [x for x in m.calls if x[1] & 0xFF == TA_FILL], "%s: no fill" % what)

    # ---- the take-back ----
    def end_cases(self, api):
        for state in (OFFERED, TAKEN):
            m = self.new(api, phase=1, state=state, gate=1 if state == OFFERED else 2)
            m.answer = {TA_BACK: lambda k: 0 if k < 3 else TR_STOPPED}
            m.regs()
            before = m.snap()
            err = m.near("rdcu_wb_end")
            what = "1606h, state %d" % state
            self.chk(err is None and m.snap() == before, "%s: %s, or a register changed" % (what, err))
            self.chk(m.c.cf == 1, "%s: the hand-over's start not made" % what)
            tas = [x[1] for x in m.calls]
            self.chk(tas == [TA_BACK | NEWSTOP, TA_BACK, TA_BACK, TA_BACK] and m.loops == [TA_BACK],
                     "%s: the calls %r" % (what, [hex(x) for x in tas]))
            self.chk(all(x[2:] == (1, 0, 2) for x in m.calls), "%s: the take-back's own calls alone" % what)
            self.chk(all(p == (TA_BACK, 2) for p in m.phases), "%s: claimed before its loop, so that nothing makes it twice" % what)
            self.chk(m.b8("ho_on") == 0 and m.b8("wb_gate") == 0 and m.b8("ho_pass") == 0 and m.b8("wb_phase") == 0,
                     "%s: the gate open" % what)
            self.chk(m.b8("apm_stoparg") == TA_STOP, "%s: the stop's argument put back" % what)
            self.call_boot(m, what + ": info after it", 0, ax_want=2)
        m = self.new(api, phase=1, state=TAKEN, gate=2)
        m.answer = {TA_BACK: lambda k: 0}
        err = m.near("rdcu_wb_end")
        self.chk(err is None and m.c.cf == 1 and len(m.calls) == APM_TICKS and m.b8("ho_on") == 0,
                 "1606h, the take-back late: the gate open after the bound")
        m = self.new(api, phase=2, state=NONE, gate=0, ho_on=0)
        err = m.near("rdcu_wb_end")
        self.chk(err is None and m.c.cf == 1 and not m.calls and m.b8("wb_phase") == 0, "1606h after an INT 13h take-back")
        m = self.new(api, phase=0, state=NONE, gate=0, ho_on=1)
        err = m.near("rdcu_wb_end")
        self.chk(err is None and m.c.cf == 0 and not m.calls and m.b8("ho_on") == 1, "1606h with no offer: as before")

    def owed_cases(self, api):
        """a take-back no call of the loop reached the image with, then one it takes; and one taken, not ended"""
        for entry in ("rdcu_wb_i13", "rdcu_wb_end"):
            m = self.new(api, phase=1, state=TAKEN, gate=2, ho_on=1)
            m.answer = {TA_BACK: lambda k: 0xFFFFFFFF}
            err = m.near(entry)
            what = "%s, the image not reached" % entry
            self.chk(err is None and m.b8("wb_phase") == 3 and m.b8("ho_on") == 1 and m.b8("wb_gate") == 2 and
                     m.b8("ho_pass") == 0, "%s: owed, the gate closed: %s phase %d" % (what, err, m.b8("wb_phase")))
            n = len(m.calls)
            err = m.near("rdcu_wb_i13", msw=1)
            self.chk(err is None and len(m.calls) == n, "%s: not asked again in V86 mode" % what)
            err = m.near(entry)
            self.chk(err is None and len(m.calls) > n and m.b8("wb_phase") == 3 and m.b8("ho_on") == 1,
                     "%s: asked again, still owed" % what)
            m.answer = {TA_BACK: lambda k: TR_STOPPED}
            err = m.near(entry)
            self.chk(err is None and m.b8("wb_phase") == (2 if entry == "rdcu_wb_i13" else 0) and m.b8("ho_on") == 0 and
                     m.b8("wb_gate") == 0, "%s: asked again and made: the gate open: %s" % (what, err))
            m = self.new(api, phase=1, state=TAKEN, gate=2, ho_on=1)
            m.answer = {TA_BACK: lambda k: 0}
            err = m.near(entry)
            self.chk(err is None and m.b8("wb_phase") == (2 if entry == "rdcu_wb_i13" else 0) and m.b8("ho_on") == 0,
                     "%s, taken and not ended: it goes on at the polls: %s" % (entry, err))

    def int2f_cases(self, api):
        """1606h by the shell's own INT 2Fh code, as Windows gives it: DX bit 0 clear"""
        def end(m, dx=0):
            m.regs(eax=0x1606, edx=dx)
            return m.interrupt("int2f_end")
        m = self.new(api, phase=1, state=TAKEN, gate=2)
        m.b8("win_on", 1)
        m.answer = {TA_BACK: lambda k: 0xFFFFFFFF}
        err = end(m)
        n = len(m.calls)
        self.chk(err is None and m.b8("wb_phase") == 3 and m.b8("win_on") == 0 and m.b8("ho_on") == 1 and n and
                 not m.handover, "INT 2Fh 1606h, the image not reached: owed: %s" % err)
        err = end(m, dx=1)
        self.chk(err is None and len(m.calls) == n, "INT 2Fh 1606h of standard mode: not asked")
        m.answer = {TA_BACK: lambda k: TR_STOPPED}
        err = end(m)
        self.chk(err is None and len(m.calls) > n and m.b8("wb_phase") == 0 and m.b8("ho_on") == 0 and
                 m.b8("wb_gate") == 0 and not m.handover, "INT 2Fh 1606h again: the one owed made: %s" % err)
        n = len(m.calls)
        err = end(m)
        self.chk(err is None and len(m.calls) == n and not m.handover, "INT 2Fh 1606h with nothing owed: nothing done")
        m = self.new(api, phase=0, state=NONE, gate=0, ho_on=1)
        m.b8("win_on", 1)
        err = end(m)
        self.chk(err is None and not m.calls and m.handover == 1, "INT 2Fh 1606h with no offer: the hand-over's return")

    def i13_cases(self, api):
        for what, phase, state, msw, made in (("taken, real mode", 1, TAKEN, 0, True),
                                              ("offered, real mode", 1, OFFERED, 0, False),
                                              ("taken, V86 mode", 1, TAKEN, 1, False),
                                              ("taken back already", 2, TAKEN, 0, False),
                                              ("no offer", 0, TAKEN, 0, False)):
            m = self.new(api, phase=phase, state=state, gate=2 if state == TAKEN else 1)
            m.answer = {TA_BACK: lambda k: TR_STOPPED if k else 0}
            m.regs()
            before = m.snap()
            m.c.cf = 1
            m.c.zf = 1
            err = m.near("rdcu_wb_i13", msw=msw, iflag=1)
            what = "INT 13h, " + what
            self.chk(err is None and m.snap() == before, "%s: %s, or a register changed" % (what, err))
            self.chk(m.c.iflag == 1 and m.c.cf == 1 and m.c.zf == 1, "%s: the flags changed" % what)
            self.chk(bool(m.calls) == made, "%s: the take-back %s" % (what, "not made" if made else "made"))
            if made:
                self.chk(m.claimed_if == 0, "%s: claimed with interrupts let in" % what)
                self.chk(m.b8("wb_phase") == 2 and m.b8("ho_on") == 0 and m.b8("wb_gate") == 0, "%s: the gate open" % what)
                n = len(m.calls)
                err = m.near("rdcu_wb_i13", msw=0)
                self.chk(err is None and len(m.calls) == n, "%s: a second call makes no second take-back" % what)
                err = m.near("rdcu_wb_end")
                self.chk(err is None and m.c.cf == 1 and len(m.calls) == n and m.b8("wb_phase") == 0,
                         "%s: 1606h after it makes none" % what)

    def run(self):
        try:
            for api in (0, 1):
                self.link_cases(api)
                self.gate_cases(api)
                self.start_cases(api)
                self.end_cases(api)
                self.i13_cases(api)
                self.owed_cases(api)
                self.int2f_cases(api)
        except First:
            return
        except (IndexError, KeyError, AssertionError, ValueError, struct.error) as e:
            self.fails.append("stopped: %r" % e)


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--src", default=DOS, help="the folder of rdcuwin.inc and rdcuwbsh.inc")
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    SRC[0] = a.src
    if os.path.isfile(a.nasm):
        a.nasm = os.path.abspath(a.nasm)
    jobs = altpar.jobs_from(a)
    os.makedirs(a.work, exist_ok=True)
    gate, wbsh = sources()
    s = Suite({api: build(gate, wbsh, a.nasm, a.work, "wbsh%d" % api, api) for api in (0, 1)})
    s.run()
    for f in s.fails[:30]:
        print("FAIL " + f)
    print("wbshmodel: %d checks, %d failures" % (s.checks, len(s.fails)))
    bad = len(s.fails)
    alts = altered(gate, wbsh)

    def one(item):
        i, (what, g, w) = item
        work = os.path.join(a.work, "copy-%03d" % i)
        os.makedirs(work, exist_ok=True)
        x = Suite({api: build(g, w, a.nasm, work, "altered%d" % api, api) for api in (0, 1)}, True)
        x.run()
        if not x.fails:
            print("FAIL an altered copy passed: " + what)
            return 1
        return 0

    rcs = altpar.run_ordered(one, enumerate(alts, 1), jobs, suite="wbshmodel", name=lambda item: item[1][0])
    if rcs is None:
        return 130
    bad += sum(rcs)
    print("wbshmodel: %d altered copies, each refused" % len(alts) if not bad else "wbshmodel: failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
