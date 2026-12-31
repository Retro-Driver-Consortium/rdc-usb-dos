#!/usr/bin/env python3
"""initmodel.py - the host test of RDCUDOS.SYS's INIT half of the hand-over from
RDCUBOOT.BIN (src/dos/rdcuinit.inc, ldr_ask, ldr_stop, ldr_check, ldr_drvstop,
ldr_bootmore, ldr_back and rdcu_fail; design record 0017, section 10.5, step 5;
roadmap task 15.4). Also checks /NOROUTE in the shell's startup options
(design record 0002, section 4.47.6).

Test code, not a driver of this project; written new in rdc-usb-dos. The lines of
src/dos/rdcuinit.inc from RDCU_HAND_AH to rdcu_xview, and from RDCU_SR_KEPT to the
next section, are written to a work folder and assembled by NASM between this test's
stub (its data the shell's flags, the timer entry and print stubbed as software
interrupts, the loader's block in another segment), and the bytes are run by
tests/boot/rm386.py's interpreter of the 386's real mode, since they use the 32-bit
registers. INT 13h is a fake loader: it answers the ask with its block, the stop with
the answer the case gives, and the start again; the timer entry answers "stopped",
"booted", "USB not started", its own refusal (-1) or never, moving the BIOS tick at
0:046Ch on, back to 0 at midnight, but only while the interrupts are enabled (IF set), as
the wait loops entered with interrupts off rely on their STI for the clock to run. A
refusal is never an answer the waiting routine may take: both waits run on to their bound
where the timer keeps refusing, and ldr_check keeps the block. The XMS stub records each
call's function and handle; a block freed must be unlocked then freed with the one
handle, and a kept block gets neither. Each case calls one routine and checks its
state and its lines; then the altered copies, each of which must fail.
The real IRQ vector veto, retained IRQ0, restart hooks and bounded stop
loop also run in the interpreter. The model supplies the image's answer
and records the BIOS calls the shell allows.

The two INI passes use the actual shell and the image parser linked into
iniimage.c for the host. The build scripts compile the shipping and test
profiles of that model.

    python initmodel.py --nasm EXE --work DIR --host-header RDCUHOST_H --ini-parsers SHIPPING TEST

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import os
import re
import runpy
import struct
import subprocess
import sys
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
DOS = os.path.normpath(os.path.join(HERE, "..", "..", "src", "dos"))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "boot")))
sys.path.insert(0, os.path.dirname(HERE))
import altpar  # noqa: E402
import rm386  # noqa: E402

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS, FS, GS = range(6)

# the shell's constants (rdcudos.asm, rdcutest.h)
RDCU_HAND_MAGIC = 0x444E4852          # 'RHND'
RDCU_HAND_ANS = 0x544F4F42            # 'BOOT'
RDCU_HAND_SIG = 0x55434452            # 'RDCU'
RDCU_HAND_MAX = 16
RDCU_E_TIMER = 2
RDCU_E_SHUT = 3
RDCU_TA_BOOT = 1
RDCU_TA_STOP = 5
RDCU_TA_STOPRS = 10
RDCU_TA_NVSTOP = 32                 # INIT's rollback: the NVMe controllers' ordered stops
RDCU_TA_NEWSTOP = 0x100
RDCU_TA_SLOWOK = 0x200
RDCU_TR_BOOTED = 4
RDCU_TR_NOUSB = 8
RDCU_TR_STOPPED = 16
RDCU_SR_KEPT = -10
KEPT = RDCU_SR_KEPT & 0xFFFFFFFF
NVSTOPPED = (RDCU_E_TIMER, RDCU_TA_NVSTOP)


def kept(n, ebx):
    """the image's answers in rdcu_fail: every NVMe stop ended, then its shut down not proven"""
    return RDCU_TR_STOPPED if ebx == RDCU_TA_NVSTOP else KEPT


REFUSED = 0xFFFFFFFF                # rdcu_timed's -1: the timer entry refused the call
MIDNIGHT = 0x1800B0                 # the BIOS's ticks in a day

BASE = 0x1000                       # the code's segment
SSEG = 0x3000
INDOS = 0x3200
INDOS_OFF = 0x40
LOADER = 0x6000                     # the loader's hand block's segment

# the lines printed, with DRVNAME 'RDCUDOS' and the trailing CRLF
MSG_LDR = "RDCUDOS: drive 80h is served by RDCUBOOT: taken over\r\n"
MSG_LDRSTOP = "RDCUDOS: RDCUBOOT did not say that its USB controllers stopped\r\n"
MSG_LDRREF = "RDCUDOS: RDCUBOOT refused to stop\r\n"
MSG_LDRNOT = "RDCUDOS: the USB disk DOS started from is not served by this driver\r\n"
MSG_LDRBACK = "RDCUDOS: drive 80h is served by RDCUBOOT again\r\n"
MSG_LDRLOST = "RDCUDOS: the USB disk DOS started from could not be taken back: restart the computer\r\n"
MSG_KEPT = "RDCUDOS: the driver's XMS block is kept, allocated and locked\r\n"
MSG_NOTINST = "RDCUDOS: not installed\r\n"

# the header table's entries, in order (a word each, offset 0)
NAMES = ["ldr_ask", "ldr_done", "ldr_stop", "ldr_check", "ldr_drvstop", "ldr_bootmore", "ldr_back",
         "rdcu_fail", "rdcu_emb_free", "hand", "ldr_blk", "ldr_on", "ldr_keep",
         "hand_nin", "hand_nout", "shut_ret_v", "stop", "init_fail", "xms_ret",
         "boot_ret", "boot_calls", "i13disk", "quiet", "core_ok", "emb_handle",
         "xms_called", "xms_ah", "xms_dx", "xmsentry", "old08", "msg_notinst",
         "rdcu_usbboot", "irq_kept", "hooked", "init_block", "polls_on", "irq_blk",
         "int08", "indos_ptr", "st_unsafe", "st_irq0", "timer_old",
         "rdcu_int19", "rdcu_restart_watch", "bh_starts", "rtc_ends", "bios_restarts",
         "old19", "bios19", "init_safety", "timer_chains", "rst_on", "rst_late",
         "irq11_stub", "irq11_vec", "irq11_old", "int15", "old15", "bios15", "bios_keys",
         "mask_prints", "stop_run", "rdcu_sett_load", "pathbuf", "p_set_path_lin", "p_set_lin",
         "p_set_len", "settbuf", "stop_gen", "bh_stay", "bh_fail_calls", "i13done"]

STUB = """; written by tests/dos-host/initmodel.py; not tracked
        bits 16
        cpu 386
        org 0
%define RDCU_API_V09 0                  ; the model cuts the 0.8 profile's paths of int08 (the pointer retirement step has its own fixture, shellapi.py)
%define DRVNAME         'RDCUDOS'
RDCU_E_TIMER    equ 2
RDCU_E_SHUT     equ 3
RDCU_TA_BOOT    equ 1
RDCU_TA_STOP    equ 5
RDCU_TA_NVSTOP  equ 32
RDCU_TR_BOOTED  equ 4
RDCU_TR_NOUSB   equ 8
RDCU_TR_STOPPED equ 16
RDCU_TR_IRQ_PLAN equ 128
SW_WIN          equ 8
RDHO_SW_WIN     equ 1
RDCU_TA_STOPRS  equ 10
RDCU_TA_RSTFENCE equ 16
RDCU_TA_NEWSTOP equ 0100h
RDCU_TA_SLOWOK  equ 0200h
RDCU_TR_FLUSHING equ 0200h
APM_TICKS       equ 91

        dw ldr_ask, ldr_done, ldr_stop, ldr_check, ldr_drvstop, ldr_bootmore, ldr_back, rdcu_fail, rdcu_emb_free
        dw hand, ldr_blk, ldr_on, ldr_keep, hand_nin, hand_nout, shut_ret_v, stop
        dw init_fail, xms_ret, boot_ret, boot_calls, i13disk, quiet, core_ok, emb_handle
        dw xms_called, xms_ah, xms_dx, xmsentry, old08, msg_notinst
        dw rdcu_usbboot, irq_kept, hooked, init_block, polls_on, irq_blk
        dw int08, indos_ptr, st_unsafe, st_irq0, timer_old
        dw rdcu_int19, rdcu_restart_watch, bh_starts, rtc_ends, bios_restarts, old19, bios19, init_safety, timer_chains
        dw rst_on, rst_late, irqs11, irq_blk+IB_LINE+11*32+IL_VEC, irq_blk+IB_LINE+11*32+IL_OLD
        dw int15, old15, bios15, bios_keys, mask_prints, stop_run
        dw rdcu_sett_load, pathbuf, p_set_path_lin, p_set_lin, p_set_len, settbuf, stop_gen, bh_stay, bh_fail_calls
        dw i13done

i13disk         db 0
p_own           db 0
quiet           db 0
core_ok         db 0
                align 4
boot_ret        dd 0
boot_calls      dd 0
old08           dd 0
emb_handle      dw 0
xms_called      db 0
xms_ah          times 4 db 0
xms_dx          times 4 dw 0
                align 4
xmsentry        dd 0
msg_notinst     db DRVNAME, ': not installed', 13, 10, '$'

a20_tick:       clc                     ; A20 as the BIOS takes it: shellvec.py has the rest
a20_shut:       ret
rdcu_timed:     int 0F0h
                ret
rdcu_mask_screen: inc byte [cs:mask_prints]
                  ret
wcb_chk:                        ; the sound bridge's probe (rdcuwcb.inc): its own fixture is shellapi.py
                  ret
mask_prints db 0
; record 0051, section 4.1 (5): the hold's rollback, tests/dos-host/bhmodel.py's; here its call
bh_stay         db 0
bh_fail_calls   db 0
i13done         db 1
bh_fail:        inc byte [bh_fail_calls]
                ret
bh_stay_on:     or byte [bh_fail_calls], 80h
                jmp init_block
bh_o13_back:    ret
bh_start:       cmp dword [old19], 0            ; section 4.7's restart: after the stop, asked once, the chain there still
                je .x
                inc byte [bh_starts]
.x:             ret
bh_starts       db 0
stop_arg db 0
pathbuf times 96 db 0
drv_lin dd 10000h
p_set_path_lin dd 0
p_set_lin dd 0
p_set_len dd 0

hooked db 0
polls_on db 0
boot_tk dd 0, 0
busy db 0
irq_onstk db 0
irq_pend db 0
irq_ss dw 0
irq_sp dw 0
irq_stack times 1024 db 0
irq_stack_top:
rq_stack times 1024 db 0
rq_stack_top:
req_dos dd 0
req_i13 dd 0
have_tsc db 0
st_khz dd 0
st_last times 16 dd 0
st_irq0 dd 0
st_unsafe dd 0
st_busy dd 0
st_poll_from dw 0
in13 db 0
indos_ptr dd 0
ho_pass db 0
ho_on db 0
ho_owed db 0
ho_switches db 0
win_on db 0
wcb_win db 0
rq_onstk db 0
apm_stoparg db 0
stop_run db 0
stop_gen dw 0
apm_late db 0
apm_newstop db 0
apm_ss dw 0
apm_sp dw 0
apm_calls dd 0
apm_tk dd 0, 0
rtc_ends db 0
bios_restarts db 0
bios_keys db 0
timer_chains db 0
old19 dd 0
e9_apm7:
e9_apm8:
e9_apm9:
e9_apm10:
e9_crlf db 0
e9_str: int 0F2h
        ret
e9_dec:
e9_hex2:
e9_chr:
kq_drain:
c2_run:
rdcu_ho_letters:
cds_sync:
sd_service:
chk2f: ret
timer_old: inc byte [cs:timer_chains]
           iret
bios19: inc byte [cs:bios_restarts]
        iret
bios15: inc byte [cs:bios_keys]
        iret
rdcu_rtc_quiet:
rdcu_rtc_end: inc byte [cs:rtc_ends]
              ret
%macro UNUSED_VECTOR 1
old%1 dd 0
int%1: iret
%endmacro
UNUSED_VECTOR 16
UNUSED_VECTOR 28
UNUSED_VECTOR 13
UNUSED_VECTOR 33
old15 dd 0
UNUSED_VECTOR 74
UNUSED_VECTOR 09
UNUSED_VECTOR 13s
old2f dd 0
rdcu_int2f: iret
sum_buf db 0
rdcu_ini_late: ret
msg_settle db 'settling$'
CB_SLOTREQ equ 0
CB_NUNITS equ 1
cb dw 0
rp_chr:
rp_eol:
rdcu_rst_hook:
rdcu_win_hook: ret
rdcu_rtc_auto: ret
rdcu_irq_hook_count:
               inc byte [hooked]
               ret
init_block: hlt
print:          int 0F1h
                ret
init_fail:      hlt
xms_ret:        push bx
                xor bx, bx
                mov bl, [xms_called]
                cmp bl, 4
                jae .full
                mov [xms_ah + bx], ah
                shl bx, 1
                mov [xms_dx + bx], dx
.full:          inc byte [xms_called]
                pop bx
                retf
stop:           hlt
"""


# In place of the driver's .body: what Interrupt serves is reqptr's offset. It is noted as the
# body begins; with nest_left set, a program's interrupt then makes a whole pair of its own, at
# nest_pkt, inside this one, and the pointer is noted once more: it has to be this pair's again.
NEST_BODY = """.body:
        inc byte [cs:body_calls]
        call note_served
        cmp byte [cs:nest_left], 0
        je .none
        dec byte [cs:nest_left]
        push bx
        push es
        push cs
        pop es
        inc word [cs:nest_pkt]
        mov bx, [cs:nest_pkt]
        push cs
        call strategy
        push cs
        call interrupt
        pop es
        pop bx
        call note_served
.none:  ret
note_served:
        push ax
        push bx
        mov bx, [cs:served_n]
        mov ax, [cs:reqptr]
        mov [cs:served+bx], ax
        add word [cs:served_n], 2
        pop bx
        pop ax
        ret""".split("\n")


def cut(lines, first, last):
    a = next(i for i, l in enumerate(lines) if l.startswith(first))
    b = next(i for i, l in enumerate(lines) if i > a and l.startswith(last))
    return lines[a:b]


def sources():
    with open(os.path.join(DOS, "rdcuinit.inc"), encoding="ascii", newline="") as f:
        lines = f.read().replace("\r\n", "\n").split("\n")
    def resident_lines(name):
        with open(os.path.join(DOS, name), encoding="ascii") as f:
            return f.read().splitlines()

    shell = resident_lines("rdcudos.asm")
    resident = resident_lines("rdcures.inc")
    return {
        "settings": "\n".join(cut(lines, "SETT_MAX ", "; Pool refusal") +
                              ["settbuf times SETT_MAX db 0"] +
                              cut(lines, "rdcu_sett_load:", "; The boot loop")),
        "hand": "\n".join(cut(lines, "RDCU_HAND_AH", "rdcu_xview:")),
        "fail": "\n".join(cut(lines, "RDCU_SR_KEPT", "; ---") + ["rdcu_indos_code"]),
        "boot": "\n".join(cut(lines, "rdcu_usbboot:", "; EAX: the init entry")),
        "init": "\n".join(["init_safety:"] + cut(shell, "        mov byte [core_ok], 1", "        call rdcu_params") +
                          ["        ret", "hole_bits dd 0"]),
        "timer": "\n".join(cut(shell, "int08:", "int28:") + cut(shell, "dos_safe:", "int09:")),
        "irq": "\n".join(resident_lines("rdcuirqs.inc")).replace(
            "rdcu_irq_hook:", "rdcu_irq_hook: call rdcu_irq_hook_count"),
        "keyboard": "\n".join(cut(shell, "int15:", ".other:") +
                              [".other: popf", "        jmp far [cs:old15]"]),
        "restart": "\n".join(["int14: ret", "old14 dd 0", "int70u: ret", "old70u dd 0"] + cut(resident, "irq_kept ", "; The driver's interface") +
                             cut(resident, "apm_noxms ", "; The image leaves")),
    }


def build(parts, nasm, work, name):
    return assemble("\n".join([STUB, *parts.values(), ""]),
                    nasm, work, name)


def assemble(source, nasm, work, name, defines=()):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write(source)
    altpar.run([nasm, "-f", "bin", *defines, "-o", out, asm], cwd=work, check=True)
    with open(out, "rb") as f:
        return f.read()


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
    return [
        ("the hold's rollback not asked",
         alter(parts, "fail", "        call bh_fail                    ; record 0051, section 4.1 (5): the hold removed, or kept\n", "")),
        ("the hold not put back over the stop",
         alter(parts, "fail", "        mov byte [i13done], 0           ; the hold answers again while the controllers are stopped\n", "")),
        ("the hold's rollback not asked where the shell is kept",
         alter(parts, "fail", "        call bh_fail                    ; its reads of the BIOS before the polls go on\n", "")),
        ("fail: the block freed though the shut down was refused",
         alter(parts, "fail", "        cmp dword [shut_ret_v], -1      ; the call refused: no stop was made\n        jne .free\n", "        jmp .free\n")),
        ("the hold's residency ignored",
         alter(parts, "fail", ".ni:    cmp byte [bh_stay], 0\n        jne bh_stay_on                  ; resident with the hold, or for a later hook of it\n", ".ni:\n")),
        ("settings: leave out the current drive",
         alter(parts, "settings", ".current:\n", ".current: jmp .tail\n")),
        ("a failed current-directory query falls back to the drive root",
         alter(parts, "settings", "        jc .relative\n",
               "        jnc .cwd_ok\n        mov byte [di], 0\n        jmp .tail\n.cwd_ok:\n")),
        ("settings: leave out the root for a relative path",
         alter(parts, "settings", "        mov al, '\\'\n        stosb\n        push si",
               "        push si")),
        ("settings: a colon does not end the directory",
         alter(parts, "settings", "        cmp al, ':'\n        je .sep\n", "")),
        ("settings: bound one byte too large",
         alter(parts, "settings", "        cmp ax, SETT_PATH_MAX\n",
               "        cmp ax, SETT_PATH_MAX + 1\n")),
        ("boot: continue without installing the stubs",
         alter(parts, "boot", "        call rdcu_irq_hook\n", "")),
        ("INIT failure: discard a shell with a retained vector",
         alter(parts, "fail", "        jc .keep_shell\n", "")),
        ("INIT failure: retain the shell without setting the DOS safety pointer",
         alter(parts, "init", "        call rdcu_indos_init            ; before the boot loop can admit a hardware IRQ\n", "")),
        ("INIT failure: obtain the DOS safety pointer after admitting interrupts",
         alter(alter(parts, "init",
                     "        call rdcu_indos_init            ; before the boot loop can admit a hardware IRQ\n", ""),
               "fail", "        mov byte [polls_on], 1\n",
               "        mov byte [polls_on], 1\n        call rdcu_indos_init\n")),
        ("stop: flag the polls instead of the first call",
         alter(parts, "restart", "        je .poll                        ; the flag",
               "        jne .poll                       ; the flag")),
        ("restart: omit the refused fence diagnostic",
         alter(parts, "restart", "        mov si, e9_rs10\n        call e9_str\n", "")),
        ("INT 19h: return to caller when the stop is late",
         alter(parts, "restart", "        je .vectors\n", "        je .vectors\n        iret\n")),
        ("INT 19h: omit the late restart fence",
         alter(parts, "restart", "        mov si, rdcu_rst_fence\n        call apm_run15\n",
               "", 0)),
        ("INT 19h: leave an owed IRQ vector installed",
         alter(parts, "restart", "        call rdcu_irq_shforce", "        call rdcu_irq_shletgo")),
        ("INT 19h: the restart of a USB start not asked for",
         alter(parts, "restart", "        call bh_start                   ; a USB boot disk the BIOS lost: the machine restarted; back only where it cannot be (record 0051, section 4.7)\n", "")),
        ("INT 19h: leave the DOS vectors installed",
         alter(parts, "restart", "        call rdcu_rst_unhook\n", "")),
        ("Ctrl+Alt+Del: consume Delete even after the stop answers",
         alter(parts, "restart", "        jne .waiting\n", "        jmp .waiting\n")),
        ("Ctrl+Alt+Del: pass Delete while the stop is in progress",
         alter(parts, "restart", "        jne .waiting\n", "")),
        ("Ctrl+Alt+Del: consume Delete without clearing the interrupt frame carry",
         alter(parts, "keyboard", "        and word [bp+6], ~1", "        nop")),
        ("restart: print diagnostics from the shared stop routine",
         alter(parts, "restart", "        mov si, e9_apm10\n        call e9_str\n",
               "        mov si, e9_apm10\n        call e9_str\n        call rdcu_mask_screen\n")),
        ("ask: the loader's answer not checked",
         alter(parts, "hand", "        cmp ebx, RDCU_HAND_ANS\n        jne .no\n", "")),
        ("ask: the call's version not checked",
         alter(parts, "hand", "        cmp cx, 1                       ; the call's version\n        jne .no\n", "")),
        ("ask: AL not checked",
         alter(parts, "hand", "        cmp al, 1                       ; serving drive 80h\n        jne .no\n", "")),
        ("ask: the block's magic not checked",
         alter(parts, "hand", "        cmp dword [es:di], RDCU_HAND_MAGIC\n        jne .no\n", "")),
        ("stop: the loader's answer not checked",
         alter(parts, "hand", "        cmp ebx, RDCU_HAND_ANS\n        jne .ref\n", "")),
        ("stop: the stop-not-proven line lost",
         alter(parts, "hand", "        test al, al\n        jz .copy\n", "")),
        ("stop: the list not capped at 16",
         alter(parts, "hand", "        cmp ecx, RDCU_HAND_MAX\n        jbe .n\n", "", 0)),
        ("stop: the state not set to 2",
         alter(parts, "hand", "        mov byte [ldr_on], 2\n", "")),
        ("check: drive 80h served but INIT fails",
         alter(parts, "hand", "        jne .ok\n", "        jne .not\n", 1)),
        ("check: the boot wait's end not required before the stop",
         alter(parts, "hand", "        test dword [boot_ret], RDCU_TR_BOOTED\n        jz .keep\n        call ldr_drvstop\n",
               "        call ldr_drvstop\n")),
        ("check: a stop not proven still starts the loader again",
         alter(parts, "hand", "        jnc .no\n", "        jmp .no\n")),
        ("drvstop: one call more than the bound",
         alter(parts, "hand", "        jb .l\n", "        jbe .l\n", 0)),
        ("drvstop: the controllers' stop not seen",
         alter(parts, "hand", "        test eax, RDCU_TR_STOPPED | RDCU_TR_NOUSB\n        jnz .ok\n",
               "        jmp .n\n")),
        ("bootmore: one call more than the bound",
         alter(parts, "hand", "        jb .l\n", "        jbe .l\n", 1)),
        ("back: the loader's refusal lost",
         alter(parts, "hand", "        jc .lost\n        cmp ebx, RDCU_HAND_ANS\n        jne .lost\n", "        nop\n")),
        ("back: the state not put back to 1",
         alter(parts, "hand", "        mov byte [ldr_on], 1\n        mov dx, msg_ldrback\n",
               "        mov dx, msg_ldrback\n")),
        ("the loader started again though the stop was refused",
         alter(parts, "hand", "        cmp dword [shut_ret_v], -1      ; rdcu_fail's stop refused, or a controller's halt not\n"
               "        je .not                         ; proved: this image may still drive one, and the loader\n", "")),
        ("the loader started again though a halt was not proved",
         alter(parts, "hand", "        cmp dword [shut_ret_v], RDCU_SR_KEPT    ; is not started on it\n        je .not\n", "")),
        ("ldr_print: the driver's name not printed before the line",
         alter(parts, "hand", "        mov dx, msg_ldrname\n        call print\n", "")),
        ("done: the taken-over line printed without the driver's name",
         alter(parts, "hand", "        mov dx, msg_ldr\n        call ldr_print\n",
               "        mov dx, msg_ldr\n        call print\n")),
        ("done: the taken-over line printed where no loader was found",
         alter(parts, "hand", "        cmp byte [ldr_on], 0\n        je .x\n        mov dx, msg_ldr\n",
               "        mov dx, msg_ldr\n")),
        ("done: the taken-over line lost",
         alter(parts, "hand", "        mov dx, msg_ldr\n        call ldr_print\n", "")),
        ("fail: the image's kept answer not seen",
         alter(parts, "fail", "        cmp dword [shut_ret_v], RDCU_SR_KEPT\n        je .kept\n", "")),
        ("fail: the block kept already not seen",
         alter(parts, "fail", "        jne .kept\n", "        nop\n")),
        ("fail: the NVMe controllers not stopped before the shut down",
         alter(parts, "fail", "        mov bx, 66 << 8 | RDCU_TA_NVSTOP ; the NVMe controllers' ordered stops before the shut down entry\n"
                              "        call stop_loop\n", "")),
        ("drvstop: the loop's timer argument not the caller's",
         alter(parts, "hand", "        movzx ebx, byte [stop_arg]\n", "        mov ebx, RDCU_TA_STOP\n")),
        ("fail: the freed handle not cleared",
         alter(parts, "fail", "        mov word [emb_handle], 0\n.x:     pop dx\n",
               "        nop\n.x:     pop dx\n")),
        ("fail: the block freed by a second unlock, not a free",
         alter(parts, "fail", "        mov ah, 0Ah\n        call far [xmsentry]\n",
               "        mov ah, 0Dh\n        call far [xmsentry]\n")),
        ("drvstop: the timer's refusal taken for a stop",
         alter(parts, "hand", "        cmp eax, -1\n        je .n\n", "", 0)),
        ("bootmore: the timer's refusal taken for a boot",
         alter(parts, "hand", "        cmp eax, -1\n        je .n\n", "", 1)),
        ("drvstop: the interrupts not enabled for the wait",
         alter(parts, "hand", ".n:     sti\n", ".n:     cli\n", 0)),
        ("bootmore: the interrupts not enabled for the wait",
         alter(parts, "hand", ".n:     sti\n", ".n:     cli\n", 1)),
        ("drvstop: the wait's interrupt enable lost",
         alter(parts, "hand", ".n:     sti\n", ".n:\n", 0)),
        ("bootmore: the wait's interrupt enable lost",
         alter(parts, "hand", ".n:     sti\n", ".n:\n", 1)),
    ]


class First(Exception):
    pass


class Suite:
    def __init__(self, binary, first=False):
        self.binary = binary
        self.first = first
        self.off = {n: binary[2 * i] | binary[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        self.checks = 0
        self.fails = []

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def xms_calls(self, c):
        n = self.rd8(c, self.off["xms_called"])
        return [(self.rd8(c, self.off["xms_ah"] + i), self.rd16(c, self.off["xms_dx"] + 2 * i))
                for i in range(n)]

    # ---- memory helpers (offsets are within the code segment)
    @staticmethod
    def rd8(c, off):
        return c.mem[BASE * 16 + off]

    @staticmethod
    def wr8(c, off, v):
        c.mem[BASE * 16 + off] = v & 0xFF

    @staticmethod
    def rd16(c, off):
        return int.from_bytes(c.mem[BASE * 16 + off:BASE * 16 + off + 2], "little")

    @staticmethod
    def wr16(c, off, v):
        c.mem[BASE * 16 + off:BASE * 16 + off + 2] = (v & 0xFFFF).to_bytes(2, "little")

    @staticmethod
    def rd32(c, off):
        return int.from_bytes(c.mem[BASE * 16 + off:BASE * 16 + off + 4], "little")

    @staticmethod
    def wr32(c, off, v):
        c.mem[BASE * 16 + off:BASE * 16 + off + 4] = (v & 0xFFFFFFFF).to_bytes(4, "little")

    # the loader's block, at LOADER:0
    @staticmethod
    def lwr16(c, off, v):
        c.mem[LOADER * 16 + off:LOADER * 16 + off + 2] = (v & 0xFFFF).to_bytes(2, "little")

    @staticmethod
    def lwr32(c, off, v):
        c.mem[LOADER * 16 + off:LOADER * 16 + off + 4] = (v & 0xFFFFFFFF).to_bytes(4, "little")

    @staticmethod
    def lrd16(c, off):
        return int.from_bytes(c.mem[LOADER * 16 + off:LOADER * 16 + off + 2], "little")

    @staticmethod
    def lrd32(c, off):
        return int.from_bytes(c.mem[LOADER * 16 + off:LOADER * 16 + off + 4], "little")

    @staticmethod
    def set_tick(c, v):
        c.mem[0x46C:0x470] = (v & 0xFFFFFFFF).to_bytes(4, "little")

    @staticmethod
    def tick(c):
        t = int.from_bytes(c.mem[0x46C:0x470], "little") + 1
        if t >= MIDNIGHT:
            t = 0
            c.mem[0x470] = 1
        c.mem[0x46C:0x470] = t.to_bytes(4, "little")

    def loader_out(self, c, out):
        self.lwr32(c, 40, len(out))
        for i, v in enumerate(out):
            self.lwr16(c, 44 + 2 * i, v)

    # ---- one fresh CPU with its handlers, run from the case's state
    def fresh(self, st):
        class InitCPU(rm386.CPU):
            def exec(self, op, width, rep):
                if op == 0xE4:
                    self.put(AX, 8, st["pic"][self.f8()])
                elif op == 0xE6:
                    st["pic"][self.f8()] = self.get(AX, 8)
                else:
                    super().exec(op, width, rep)

            def rd(self, seg, off, bits):
                if (off & 0xFFFF) + bits // 8 > 0x10000:
                    raise rm386.Unsupported("read exceeds the real-mode segment limit")
                return super().rd(seg, off, bits)

        c = InitCPU()
        c.limit = 500000
        c.iflag = st.get("iflag", 1)
        c.mem[BASE * 16:BASE * 16 + len(self.binary)] = self.binary
        self.lwr32(c, 0, st.get("loader_magic", RDCU_HAND_MAGIC))
        self.wr16(c, self.off["xmsentry"], self.off["xms_ret"])
        self.wr16(c, self.off["xmsentry"] + 2, BASE)
        self.wr16(c, self.off["old08"], 0x2222)
        self.wr16(c, self.off["old08"] + 2, 0x1111)
        c.s = [0x5555, BASE, SSEG, BASE, 0, 0]
        c.put(SP, 16, 0x0800)
        self.set_tick(c, st.get("tick0", 0x1000))
        c.mem[0x413:0x415] = (1).to_bytes(2, "little")  # DOS's memory in KB: the vectors alone
        st.setdefault("i13", [])
        st.setdefault("timed", [])
        st.setdefault("text", [])
        st.setdefault("dos", [])
        self.install(c, st)
        return c

    def install(self, c, st):
        i13, timed, text, dos = st["i13"], st["timed"], st["text"], st["dos"]

        def h13(c):
            ah, al = c.get(4, 8), c.get(AX, 8)
            i13.append((ah, al, c.get(BX, 32), c.get(DX, 16), c.get(CX, 16), c.get(DI, 16), c.s[ES]))
            c.cf = 0
            if al == 0:                        # ask
                if st.get("present", True):
                    c.put(BX, 32, st.get("ask_ebx", RDCU_HAND_ANS))
                    c.put(CX, 16, st.get("ask_cx", 1))
                    c.put(AX, 8, st.get("ask_al", 1))
                    c.s[ES] = LOADER
                    c.put(DI, 16, 0)
                else:
                    c.cf = 1
            elif al == 1:                      # stop
                if st.get("stop_refuse"):
                    c.cf = 1
                elif st.get("stop_badans"):
                    c.put(BX, 32, 0x1234)
                else:
                    c.put(BX, 32, RDCU_HAND_ANS)
                    c.put(AX, 8, st.get("stop_al", 0))
            elif al == 2:                      # start again
                if st.get("back_refuse"):
                    c.cf = 1
                else:
                    c.put(BX, 32, RDCU_HAND_ANS)
        c.ints[0x13] = h13

        n = [0]

        def htimed(c):
            n[0] += 1
            timed.append((c.get(AX, 32), c.get(BX, 32)))
            st.setdefault("stop_run", []).append(self.rd8(c, self.off["stop_run"]))
            every = st.get("tick_every", 1)
            if every and c.iflag:
                if n[0] % every == 0:
                    self.tick(c)
            a = st.get("answer", 0)
            if callable(a):
                a = a(n[0], c.get(BX, 32))
            c.put(AX, 32, a)
        c.ints[0xF0] = htimed

        def hprint(c):
            a = c.s[DS] * 16 + c.get(DX, 16)
            e = c.mem.index(0x24, a)
            piece = bytes(c.mem[a:e]).decode("ascii")
            # ldr_print gives the driver's name and the line in two calls: one line
            if text and not text[-1].endswith("\n"):
                text[-1] += piece
            else:
                text.append(piece)
        c.ints[0xF1] = hprint

        def hlog(c):
            a = c.s[CS] * 16 + c.get(SI, 16)
            e = c.mem.index(0, a)
            st.setdefault("log", []).append(bytes(c.mem[a:e]).decode("ascii"))
        c.ints[0xF2] = hlog

        def hdos(c):
            if c.get(4, 8) == 0x34:
                self.chk(self.rd8(c, self.off["polls_on"]) == 0, "poll gate open during DOS safety setup")
                c.s[ES] = INDOS
                c.put(BX, 16, INDOS_OFF)
            else:
                dos.append((c.get(4, 8), c.get(AX, 8), c.get(DX, 16), c.s[DS]))
        c.ints[0x21] = hdos

    def call(self, c, at, interrupt=False):
        stop = self.off["stop"]
        c.ip = at
        if not interrupt:
            c.put(SP, 16, 0x0800)
        c.push(stop, 16)
        c.stops = {(BASE, stop): "returned"}
        c.steps = 0
        try:
            c.run()
        except rm386.Stop as e:
            if e.why != "returned":
                return "stopped: %s" % e.why
        except (rm386.Unsupported, rm386.Halt, IndexError, ValueError, KeyError) as e:
            return "stopped: %r" % e
        if c.get(SP, 16) != 0x0800 or c.s[ES] != 0x5555 or c.s[DS] != BASE:
            return "the stack, ES or DS not as they were"
        return None

    def interrupt(self, c, entry):
        c.put(SP, 16, 0x0800)
        c.push(c.flags_word(), 16)
        c.push(BASE, 16)
        c.iflag = 0
        return self.call(c, self.off[entry], interrupt=True)

    def run_fail(self, c, keep=False):
        c.ip = self.off["rdcu_fail"]
        c.put(SP, 16, 0x0800)
        c.stops = {(BASE, self.off["init_block" if keep else "init_fail"]): "failed"}
        c.steps = 0
        try:
            c.run()
        except rm386.Stop as e:
            if e.why != "failed":
                return "stopped: %s" % e.why
        except (rm386.Unsupported, rm386.Halt, IndexError, ValueError, KeyError) as e:
            return "stopped: %r" % e
        return None

    # ---- the cases
    def t_ask(self):
        cases = [
            ("serving", {}, 1, [], (LOADER << 16) | 0),
            ("no loader", {"present": False}, 0, [], 0),
            ("the wrong answer", {"ask_ebx": 0x1234}, 0, [], 0),
            ("the wrong version", {"ask_cx": 0}, 0, [], 0),
            ("not serving (AL 0)", {"ask_al": 0}, 0, [], 0),
            ("the wrong magic", {"loader_magic": 0}, 0, [], (LOADER << 16) | 0),
        ]
        for what, st, on, txt, blk in cases:
            c = self.fresh(st)
            err = self.call(c, self.off["ldr_ask"])
            self.chk(err is None, "ask %s: %s" % (what, err))
            if err is not None:
                continue
            self.chk(self.rd8(c, self.off["ldr_on"]) == on, "ask %s: ldr_on %d" % (what, self.rd8(c, self.off["ldr_on"])))
            self.chk(self.rd32(c, self.off["ldr_blk"]) == blk, "ask %s: ldr_blk %08X" % (what, self.rd32(c, self.off["ldr_blk"])))
            self.chk(st["text"] == txt, "ask %s: %r" % (what, st["text"]))
            self.chk(len(st["i13"]) == 1, "ask %s: one call of INT 13h" % what)
            if st["i13"]:
                self.chk(st["i13"][0] == (0xF7, 0, RDCU_HAND_SIG, 0x80, 0, 0, 0x5555),
                         "ask %s: the call %r" % (what, st["i13"][0]))

    def t_done(self):
        # the take-over said only at the end, and only where the loader was found
        for on, txt in ((0, []), (1, [MSG_LDR]), (2, [MSG_LDR])):
            st = {}
            c = self.fresh(st)
            self.wr8(c, self.off["ldr_on"], on)
            err = self.call(c, self.off["ldr_done"])
            self.chk(err is None and c.cf == 0 and st["text"] == txt and st["i13"] == [],
                     "done, ldr_on %d: %r CF %d %r" % (on, err, c.cf, st["text"]))

    def t_stop(self):
        # not stopped for this driver: nothing
        st = {}
        c = self.fresh(st)
        err = self.call(c, self.off["ldr_stop"])
        self.chk(err is None, "stop, not found: " + str(err))
        self.chk(c.cf == 0 and self.rd8(c, self.off["ldr_on"]) == 0 and st["i13"] == [],
                 "stop, not found: CF %d ldr_on %d" % (c.cf, self.rd8(c, self.off["ldr_on"])))
        # found: the stop accepted, the loader's out list copied
        for al, want in ((0, []), (1, [MSG_LDRSTOP])):
            st = {"stop_al": al}
            c = self.fresh(st)
            self.wr8(c, self.off["ldr_on"], 1)
            self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
            self.loader_out(c, [0x1234, 0x5678])
            err = self.call(c, self.off["ldr_stop"])
            w = "stop, accepted (AL %d)" % al
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(c.cf == 0, w + ": CF set")
            self.chk(self.rd8(c, self.off["ldr_on"]) == 2, w + ": ldr_on %d" % self.rd8(c, self.off["ldr_on"]))
            self.chk(self.rd32(c, self.off["hand_nin"]) == 2, w + ": hand_nin")
            self.chk(self.rd16(c, self.off["hand"] + 8) == 0x1234 and self.rd16(c, self.off["hand"] + 10) == 0x5678,
                     w + ": the in list")
            self.chk(st["text"] == want, w + ": the line %r" % st["text"])
            self.chk(st["i13"][0][:4] == (0xF7, 1, RDCU_HAND_SIG, 0x80), w + ": the call")
        # the loader's refusal, by carry or by a wrong answer
        for key, what in (("stop_refuse", "refused by carry"), ("stop_badans", "the wrong answer")):
            st = {key: True}
            c = self.fresh(st)
            self.wr8(c, self.off["ldr_on"], 1)
            err = self.call(c, self.off["ldr_stop"])
            self.chk(err is None, "stop, %s: %s" % (what, err))
            if err is not None:
                continue
            self.chk(c.cf == 1, "stop, %s: CF clear" % what)
            self.chk(self.rd8(c, self.off["ldr_on"]) == 1, "stop, %s: ldr_on %d" % (what, self.rd8(c, self.off["ldr_on"])))
            self.chk(self.rd8(c, self.off["quiet"]) == 0, "stop, %s: quiet left on" % what)
            self.chk(st["text"] == [MSG_LDRREF], "stop, %s: %r" % (what, st["text"]))
        # the list capped at 16
        st = {}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 1)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        self.loader_out(c, [0x100 + i for i in range(20)])
        err = self.call(c, self.off["ldr_stop"])
        self.chk(err is None, "stop, 20 out: " + str(err))
        self.chk(self.rd32(c, self.off["hand_nin"]) == RDCU_HAND_MAX, "stop, 20 out: hand_nin %d" %
                 self.rd32(c, self.off["hand_nin"]))
        self.chk(self.rd16(c, self.off["hand"] + 8) == 0x100 and self.rd16(c, self.off["hand"] + 8 + 30) == 0x10F,
                 "stop, 20 out: the first and the sixteenth")

    def t_check(self):
        # not stopped for this driver: nothing
        st = {}
        c = self.fresh(st)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None, "check, not found: " + str(err))
        self.chk(c.cf == 0 and st["text"] == [] and st["timed"] == [], "check, not found: CF or a line")
        # drive 80h served: nothing
        st = {}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr8(c, self.off["i13disk"], 1)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None and c.cf == 0 and st["text"] == [] and st["timed"] == [], "check, served: " + str(err))
        # not served, the boot wait not over: kept, the controllers not stopped
        st = {}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None, "check, not booted: " + str(err))
        self.chk(c.cf == 1 and self.rd8(c, self.off["ldr_on"]) == 3 and self.rd8(c, self.off["ldr_keep"]) == 1,
                 "check, not booted: CF %d ldr_on %d ldr_keep %d" % (c.cf, self.rd8(c, self.off["ldr_on"]),
                                                                     self.rd8(c, self.off["ldr_keep"])))
        self.chk(st["timed"] == [] and st["text"] == [MSG_LDRNOT], "check, not booted: the stop ran, or the line")
        # not served, booted, the stop said: kept 0, ldr_on still 2 (the loader may start again)
        st = {"answer": RDCU_TR_STOPPED}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["boot_ret"], RDCU_TR_BOOTED)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None, "check, booted and stopped: " + str(err))
        self.chk(c.cf == 1 and self.rd8(c, self.off["ldr_on"]) == 2 and self.rd8(c, self.off["ldr_keep"]) == 0,
                 "check, booted and stopped: CF %d ldr_on %d ldr_keep %d" % (c.cf, self.rd8(c, self.off["ldr_on"]),
                                                                             self.rd8(c, self.off["ldr_keep"])))
        self.chk(len(st["timed"]) == 1 and st["timed"][0] == (RDCU_E_TIMER, RDCU_TA_STOP), "check, booted and stopped: the stop")
        # not served, booted, the stop never said: kept, ldr_on 3
        st = {"answer": 0}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["boot_ret"], RDCU_TR_BOOTED)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None, "check, booted and not stopped: " + str(err))
        self.chk(c.cf == 1 and self.rd8(c, self.off["ldr_on"]) == 3 and self.rd8(c, self.off["ldr_keep"]) == 1,
                 "check, booted and not stopped: CF %d ldr_on %d ldr_keep %d" % (c.cf, self.rd8(c, self.off["ldr_on"]),
                                                                                 self.rd8(c, self.off["ldr_keep"])))
        # not served, booted, the timer refusing every call: the stop not proven, kept 1,
        # ldr_on 3, the wait run to its bound and the loader not started again
        st = {"answer": REFUSED, "iflag": 0}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["boot_ret"], RDCU_TR_BOOTED)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None, "check, booted and refused: " + str(err))
        self.chk(c.cf == 1 and self.rd8(c, self.off["ldr_on"]) == 3 and self.rd8(c, self.off["ldr_keep"]) == 1,
                 "check, booted and refused: CF %d ldr_on %d ldr_keep %d" % (c.cf, self.rd8(c, self.off["ldr_on"]),
                                                                             self.rd8(c, self.off["ldr_keep"])))
        self.chk(len(st["timed"]) == 183 and all(t == (RDCU_E_TIMER, RDCU_TA_STOP) for t in st["timed"]),
                 "check, booted and refused: %d timer calls" % len(st["timed"]))
        self.chk(st["text"] == [MSG_LDRNOT] and st["i13"] == [], "check, booted and refused: %r" % (st["text"],))
        err = self.call(c, self.off["ldr_back"])
        self.chk(err is None, "check, booted and refused, then back: " + str(err))
        self.chk(self.rd8(c, self.off["ldr_on"]) == 3 and self.rd8(c, self.off["quiet"]) == 0,
                 "check, booted and refused, then back: ldr_on %d quiet %d" % (self.rd8(c, self.off["ldr_on"]),
                                                                               self.rd8(c, self.off["quiet"])))
        self.chk(st["text"] == [MSG_LDRNOT, MSG_LDRLOST] and st["i13"] == [],
                 "check, booted and refused, then back: %r" % (st["text"],))

    def t_drvstop(self):
        cases = [
            ("stopped at the first call", {"answer": RDCU_TR_STOPPED, "iflag": 0}, 1, 0),
            ("stopped at the third call", {"answer": lambda n, ebx: RDCU_TR_STOPPED if n >= 3 else 0, "iflag": 0}, 3, 0),
            ("USB not started", {"answer": RDCU_TR_NOUSB, "iflag": 0}, 1, 0),
            ("never", {"answer": 0, "iflag": 0}, 183, 1),
            ("never, the tick every second call", {"answer": 0, "tick_every": 2, "iflag": 0}, 2 * 182, 1),
            ("never, across midnight", {"answer": 0, "tick0": MIDNIGHT - 20, "iflag": 0}, 183, 1),
            ("refused every call", {"answer": REFUSED, "iflag": 0}, 183, 1),
            ("refused at the first two calls", {"answer": lambda n, ebx: REFUSED if n < 3 else RDCU_TR_STOPPED,
                                                "iflag": 0}, 3, 0),
            ("refused in the wait", {"answer": lambda n, ebx: REFUSED if n == 100 else 0, "iflag": 0}, 183, 1),
        ]
        for what, st, want, cf in cases:
            c = self.fresh(st)
            err = self.call(c, self.off["ldr_drvstop"])
            w = "drvstop %s" % what
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(c.cf == cf, w + ": CF %d" % c.cf)
            self.chk(len(st["timed"]) == want, w + ": %d calls, not %d" % (len(st["timed"]), want))
            self.chk(all(t == (RDCU_E_TIMER, RDCU_TA_STOP) for t in st["timed"]), w + ": the calls' arguments")

    def t_bootmore(self):
        cases = [
            ("booted", {"answer": RDCU_TR_BOOTED, "iflag": 0}, 1, RDCU_TR_BOOTED),
            ("USB not started", {"answer": RDCU_TR_NOUSB, "iflag": 0}, 1, RDCU_TR_NOUSB),
            ("never", {"answer": 0, "iflag": 0}, 1093, 0),
            ("never, across midnight", {"answer": 0, "tick0": MIDNIGHT - 20, "iflag": 0}, 1093, 0),
            ("refused every call", {"answer": REFUSED, "iflag": 0}, 1093, REFUSED),
            ("refused at the first call", {"answer": lambda n, ebx: REFUSED if n == 1 else RDCU_TR_BOOTED,
                                           "iflag": 0}, 2, RDCU_TR_BOOTED),
            ("refused in the wait", {"answer": lambda n, ebx: REFUSED if n == 500 else 0, "iflag": 0}, 1093, 0),
        ]
        for what, st, want, ret in cases:
            c = self.fresh(st)
            err = self.call(c, self.off["ldr_bootmore"])
            w = "bootmore %s" % what
            self.chk(err is None, w + ": " + str(err))
            if err is not None:
                continue
            self.chk(c.cf == 0, w + ": CF set")
            self.chk(self.rd32(c, self.off["boot_calls"]) == want, w + ": boot_calls %d" % self.rd32(c, self.off["boot_calls"]))
            self.chk(self.rd32(c, self.off["boot_ret"]) == ret, w + ": boot_ret %d" % self.rd32(c, self.off["boot_ret"]))
            self.chk(all(t == (RDCU_E_TIMER, RDCU_TA_BOOT) for t in st["timed"]), w + ": the calls' arguments")

    def t_back(self):
        # not to be started again: the terminal line, no call
        st = {}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 3)
        err = self.call(c, self.off["ldr_back"])
        self.chk(err is None, "back, state 3: " + str(err))
        self.chk(self.rd8(c, self.off["ldr_on"]) == 3 and self.rd8(c, self.off["quiet"]) == 0 and st["i13"] == [],
                 "back, state 3: ldr_on/quiet or a call")
        self.chk(st["text"] == [MSG_LDRLOST], "back, state 3: %r" % st["text"])
        # not stopped for this driver: nothing
        st = {}
        c = self.fresh(st)
        err = self.call(c, self.off["ldr_back"])
        self.chk(err is None and st["i13"] == [] and st["text"] == [], "back, state 0: " + str(err))
        # stopped: the out list given, the loader started again
        st = {}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        self.wr32(c, self.off["hand_nout"], 2)
        self.wr16(c, self.off["hand"] + 44, 0x1111)
        self.wr16(c, self.off["hand"] + 46, 0x2222)
        err = self.call(c, self.off["ldr_back"])
        self.chk(err is None, "back, accepted: " + str(err))
        self.chk(self.rd8(c, self.off["ldr_on"]) == 1, "back, accepted: ldr_on %d" % self.rd8(c, self.off["ldr_on"]))
        self.chk(self.lrd32(c, 4) == 2 and self.lrd16(c, 8) == 0x1111 and self.lrd16(c, 10) == 0x2222,
                 "back, accepted: the loader's in list")
        self.chk(st["text"] == [MSG_LDRBACK], "back, accepted: %r" % st["text"])
        # the loader's refusal
        st = {"back_refuse": True}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        err = self.call(c, self.off["ldr_back"])
        self.chk(err is None, "back, refused: " + str(err))
        self.chk(self.rd8(c, self.off["ldr_on"]) == 2 and self.rd8(c, self.off["quiet"]) == 0, "back, refused: ldr_on/quiet")
        self.chk(st["text"] == [MSG_LDRLOST], "back, refused: %r" % st["text"])
        # the stop refused, or a halt not proved: no call to the loader; any other result: started
        for shut, on in ((0xFFFFFFFF, 3), (0xFFFFFFF6, 3), (1, 1)):
            st = {}
            c = self.fresh(st)
            self.wr8(c, self.off["ldr_on"], 2)
            self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
            self.wr32(c, self.off["shut_ret_v"], shut)
            err = self.call(c, self.off["ldr_back"])
            self.chk(err is None and self.rd8(c, self.off["ldr_on"]) == on and (st["i13"] == []) == (on == 3) and
                     st["text"] == [MSG_LDRLOST if on == 3 else MSG_LDRBACK],
                     "back, the stop's result %08X: %s ldr_on %d %r" % (shut, err, self.rd8(c, self.off["ldr_on"]), st["text"]))
        # the out list capped at 16
        st = {}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        self.wr32(c, self.off["hand_nout"], 20)
        for i in range(20):
            self.wr16(c, self.off["hand"] + 44 + 2 * i, 0x200 + i)
        err = self.call(c, self.off["ldr_back"])
        self.chk(err is None, "back, 20 out: " + str(err))
        self.chk(self.lrd32(c, 4) == RDCU_HAND_MAX, "back, 20 out: the loader's n_in %d" % self.lrd32(c, 4))

    def t_embfree(self):
        st = {}
        c = self.fresh(st)
        err = self.call(c, self.off["rdcu_emb_free"])
        self.chk(err is None, "embfree, no block: " + str(err))
        self.chk(self.rd8(c, self.off["xms_called"]) == 0 and self.rd16(c, self.off["emb_handle"]) == 0,
                 "embfree, no block: called %d handle %04X" % (self.rd8(c, self.off["xms_called"]),
                                                               self.rd16(c, self.off["emb_handle"])))
        self.chk(self.xms_calls(c) == [], "embfree, no block: the calls %r" % self.xms_calls(c))
        st = {}
        c = self.fresh(st)
        self.wr16(c, self.off["emb_handle"], 0x4321)
        err = self.call(c, self.off["rdcu_emb_free"])
        self.chk(err is None, "embfree, a block: " + str(err))
        self.chk(self.rd8(c, self.off["xms_called"]) == 2 and self.rd16(c, self.off["emb_handle"]) == 0,
                 "embfree, a block: called %d handle %04X" % (self.rd8(c, self.off["xms_called"]),
                                                              self.rd16(c, self.off["emb_handle"])))
        self.chk(self.xms_calls(c) == [(0x0D, 0x4321), (0x0A, 0x4321)],
                 "embfree, a block: the calls %r" % self.xms_calls(c))

    def t_boot(self):
        for answer, count in ((RDCU_TR_BOOTED, 0), (128, 1)):
            def timer(n, arg):
                if n == 1:
                    return answer
                self.chk(self.rd8(c, self.off["hooked"]) == 1 and self.rd8(c, self.off["irq_kept"]) == 1,
                         "boot called the image again before installing the stubs")
                return RDCU_TR_BOOTED
            c = self.fresh({"answer": timer})
            err = self.call(c, self.off["rdcu_usbboot"])
            self.chk(err is None and not c.cf and self.rd8(c, self.off["hooked"]) == count,
                     "boot loop kept the planned stubs once: %r" % err)

    def t_fail(self):
        st = {"answer": kept}
        c = self.fresh(st)
        self.wr8(c, self.off["irq_kept"], 1)
        self.wr8(c, self.off["irq_blk"] + 16 + 11 * 32 + 3, 1)  # IL_VEC on IRQ11
        self.wr32(c, self.off["old08"], (BASE << 16) | self.off["timer_old"])
        self.chk(self.call(c, self.off["init_safety"]) is None, "INIT safety setup returned")
        self.wr16(c, self.off["emb_handle"], 0x1234)
        self.chk(self.run_fail(c, keep=True) is None and self.rd8(c, self.off["polls_on"]) == 1 and
                 self.rd16(c, self.off["emb_handle"]) == 0x1234 and not st["dos"],
                 "INIT failure keeps the resident shell and XMS block while a vector is owed")
        self.chk(self.rd8(c, self.off["bh_fail_calls"]) == 1, "INIT failure, the shell kept: the hold's rollback asked all the same")
        indos = (INDOS << 4) + INDOS_OFF
        c.mem[indos - 1] = 1             # Critical error with InDOS clear
        err = self.interrupt(c, "int08")
        self.chk(err is None and self.rd8(c, self.off["timer_chains"]) == 1 and
                 self.rd32(c, self.off["st_irq0"]) == 1 and
                 self.rd32(c, self.off["st_unsafe"]) == 1 and st["timed"] == [NVSTOPPED, (RDCU_E_SHUT, 0)],
                 "the first retained IRQ0 chains and observes the DOS critical-error flag: %r" % err)
        self.chk(self.rd32(c, self.off["indos_ptr"]) == (INDOS << 16) | INDOS_OFF,
                 "retained INIT obtained the DOS safety pointer")
        c.mem[indos - 1] = 0
        err = self.interrupt(c, "int08")
        self.chk(err is None and self.rd8(c, self.off["timer_chains"]) == 2 and
                 self.rd32(c, self.off["st_irq0"]) == 2 and
                 st["timed"] == [NVSTOPPED, (RDCU_E_SHUT, 0), (RDCU_E_TIMER, 0)],
                 "the next safe IRQ0 polls the retained image: %r" % err)
        # the block kept already (ldr_keep 1): no free, the keep line
        st = {"answer": 0, "iflag": 0}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        self.wr8(c, self.off["ldr_keep"], 1)
        self.wr16(c, self.off["emb_handle"], 0x1234)
        err = self.run_fail(c)
        self.chk(err is None, "fail, ldr_keep: " + str(err))
        self.chk(self.rd8(c, self.off["xms_called"]) == 0 and self.rd16(c, self.off["emb_handle"]) == 0,
                 "fail, ldr_keep: called %d handle %04X" % (self.rd8(c, self.off["xms_called"]),
                                                            self.rd16(c, self.off["emb_handle"])))
        self.chk(self.xms_calls(c) == [], "fail, ldr_keep: the calls %r" % self.xms_calls(c))
        self.chk(st["text"] == [MSG_LDRBACK, MSG_KEPT, MSG_NOTINST], "fail, ldr_keep: %r" % st["text"])
        # the NVMe stops never told ended: asked for 66 BIOS ticks, then the shut down all the same
        self.chk(len(st["timed"]) == 68 and all(t == NVSTOPPED for t in st["timed"][:-1]) and
                 st["timed"][-1] == (RDCU_E_SHUT, 0),
                 "fail, ldr_keep: the NVMe stops' bound, then the shut down: %d calls, the last %r" %
                 (len(st["timed"]), st["timed"][-1]))
        self.chk(st["dos"] == [(0x25, 0x08, 0x2222, 0x1111)], "fail, ldr_keep: INT 21h %r" % st["dos"])
        # the image's shut down said a halt was not proven: kept as well
        st = {"answer": kept}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        self.wr16(c, self.off["emb_handle"], 0x1234)
        err = self.run_fail(c)
        self.chk(err is None, "fail, shut kept: " + str(err))
        self.chk(self.rd8(c, self.off["xms_called"]) == 0 and self.rd16(c, self.off["emb_handle"]) == 0,
                 "fail, shut kept: called %d handle %04X" % (self.rd8(c, self.off["xms_called"]),
                                                             self.rd16(c, self.off["emb_handle"])))
        self.chk(self.xms_calls(c) == [], "fail, shut kept: the calls %r" % self.xms_calls(c))
        self.chk(st["text"] == [MSG_LDRLOST, MSG_KEPT, MSG_NOTINST] and not any(i[0] == 0xF7 for i in st["i13"]),
                 "fail, shut kept: the loader not started again: %r" % st["text"])
        # A cold INIT with a non-idle controller has no loader to keep the block for it.
        st = {"answer": kept}
        c = self.fresh(st)
        self.wr16(c, self.off["emb_handle"], 0x5678)
        err = self.run_fail(c)
        self.chk(err is None and st["timed"] == [NVSTOPPED, (RDCU_E_SHUT, 0)],
                 "cold INIT asks for the inline unwind once: %r" % err)
        self.chk(self.xms_calls(c) == [] and MSG_KEPT in st["text"],
                 "cold INIT leaves the XMS block allocated and locked")
        self.chk(self.rd16(c, self.off["emb_handle"]) == 0,
                 "cold INIT drops the shell's handle to the kept block")
        # the shut down call refused: no stop was made, and the controllers may own the block
        st = {"answer": 0xFFFFFFFF}
        c = self.fresh(st)
        self.wr16(c, self.off["emb_handle"], 0x5678)
        err = self.run_fail(c)
        self.chk(err is None and self.xms_calls(c) == [] and MSG_KEPT in st["text"] and
                 self.rd16(c, self.off["emb_handle"]) == 0, "fail, the shut down refused: the block kept: %r %r" % (err, st["text"]))
        # nothing kept: the block freed
        st = {"answer": 0}
        c = self.fresh(st)
        self.wr8(c, self.off["ldr_on"], 2)
        self.wr32(c, self.off["ldr_blk"], (LOADER << 16) | 0)
        self.wr16(c, self.off["emb_handle"], 0x1234)
        err = self.run_fail(c)
        self.chk(err is None, "fail, freed: " + str(err))
        self.chk(self.rd8(c, self.off["xms_called"]) == 2 and self.rd16(c, self.off["emb_handle"]) == 0,
                 "fail, freed: called %d handle %04X" % (self.rd8(c, self.off["xms_called"]),
                                                         self.rd16(c, self.off["emb_handle"])))
        self.chk(self.xms_calls(c) == [(0x0D, 0x1234), (0x0A, 0x1234)],
                 "fail, freed: the calls %r" % self.xms_calls(c))
        self.chk(st["text"] == [MSG_LDRBACK, MSG_NOTINST], "fail, freed: %r" % st["text"])
        self.chk(self.rd8(c, self.off["bh_fail_calls"]) == 1, "fail, freed: the hold's rollback asked once")
        self.chk(self.rd8(c, self.off["i13done"]) == 0, "fail, freed: the hold answers again from the failure on")
        # record 0051, section 4.1 (5): the hold keeps the driver resident: INIT's block end
        st = {"answer": 0}
        c = self.fresh(st)
        self.wr8(c, self.off["bh_stay"], 1)
        self.wr16(c, self.off["emb_handle"], 0x1234)
        err = self.run_fail(c, keep=True)
        self.chk(err is None and self.rd8(c, self.off["bh_fail_calls"]) == 0x81 and MSG_NOTINST not in st["text"],
                 "fail, kept for the hold: resident, no 'not installed': %r %r" % (err, st["text"]))

    def t_sequence(self):
        st = {"answer": lambda n, ebx: RDCU_TR_STOPPED if ebx == RDCU_TA_STOP else 0}
        c = self.fresh(st)
        self.loader_out(c, [0x1111])
        err = self.call(c, self.off["ldr_ask"])
        self.chk(err is None and self.rd8(c, self.off["ldr_on"]) == 1, "sequence: ask: " + str(err))
        err = self.call(c, self.off["ldr_stop"])
        self.chk(err is None and self.rd8(c, self.off["ldr_on"]) == 2 and
                 self.rd32(c, self.off["hand_nin"]) == 1 and self.rd16(c, self.off["hand"] + 8) == 0x1111,
                 "sequence: stop: " + str(err))
        self.wr8(c, self.off["i13disk"], 0)
        self.wr32(c, self.off["boot_ret"], RDCU_TR_BOOTED)
        err = self.call(c, self.off["ldr_check"])
        self.chk(err is None and c.cf == 1 and self.rd8(c, self.off["ldr_on"]) == 2 and self.rd8(c, self.off["ldr_keep"]) == 0,
                 "sequence: check: " + str(err))
        self.wr16(c, self.off["emb_handle"], 0x1234)
        err = self.run_fail(c)
        self.chk(err is None, "sequence: fail: " + str(err))
        self.chk(self.rd8(c, self.off["ldr_on"]) == 1, "sequence: the loader started again, ldr_on %d" %
                 self.rd8(c, self.off["ldr_on"]))
        self.chk(self.rd8(c, self.off["xms_called"]) == 2 and self.rd16(c, self.off["emb_handle"]) == 0,
                 "sequence: the block freed, called %d handle %04X" % (self.rd8(c, self.off["xms_called"]),
                                                                       self.rd16(c, self.off["emb_handle"])))
        self.chk(self.xms_calls(c) == [(0x0D, 0x1234), (0x0A, 0x1234)],
                 "sequence: the calls %r" % self.xms_calls(c))

    def t_restart(self):
        stop = (RDCU_E_TIMER, RDCU_TA_STOPRS)
        first = (RDCU_E_TIMER, RDCU_TA_STOPRS | RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK)
        fence = (RDCU_E_TIMER, 16)
        for calls, answer in (
                ([first], RDCU_TR_STOPPED),
                ([first, first, stop, stop],
                 lambda n, arg: REFUSED if n == 1 else RDCU_TR_STOPPED if n == 4 else 0),
                ([first] + [stop] * 90 + [fence], 0),
                ([first] * 91 + [fence], REFUSED)):
            st = {"answer": answer, "pic": {0xA1: 0}}
            c = self.fresh(st)
            self.wr8(c, self.off["core_ok"], 1)
            self.wr8(c, self.off["polls_on"], 1)
            self.wr8(c, self.off["irq_kept"], 1)

            def hook(vector, saved, original, handler):
                original = (BASE << 16) | self.off[original]
                handler = (BASE << 16) | self.off[handler]
                self.wr32(c, self.off[saved], original)
                c.mem[vector * 4:vector * 4 + 4] = handler.to_bytes(4, "little")
                return original

            vectors = [(0x19, hook(0x19, "old19", "bios19", "rdcu_int19")),
                       (0x08, hook(0x08, "old08", "timer_old", "int08")),
                       (0x73, hook(0x73, "irq11_old", "timer_old", "irq11_stub"))]
            self.wr8(c, self.off["irq11_vec"], 1)
            err = self.interrupt(c, "rdcu_int19")
            self.chk(err is None and self.rd8(c, self.off["bios_restarts"]) == 1,
                     "INT 19h chains even if the stop is late: %r" % err)
            self.chk(self.rd8(c, self.off["bh_starts"]) == 1, "INT 19h asks for the USB start's restart once")
            self.chk(all(int.from_bytes(c.mem[v * 4:v * 4 + 4], "little") == old
                         for v, old in vectors) and st["pic"][0xA1] == 8,
                     "INT 19h masks the owed IRQ and restores its vector and the DOS vectors")
            self.chk(st["timed"] == calls and self.rd8(c, self.off["rtc_ends"]) == 1,
                     "INT 19h flags the first accepted stop only and fences only a late stop")
            self.chk(st.get("stop_run") == [1] * (len(calls) - (calls[-1] == fence)) +
                     ([0] if calls[-1] == fence else []), "stop_run spans the stop calls only")
            self.chk(not self.rd8(c, self.off["stop_run"]), "stop_run cleared after success or timeout")
            self.chk(self.rd16(c, self.off["stop_gen"]) == 1, "stop attempt moves the generation once")
            log = "".join(st["log"])
            self.chk(("image entry refused; DMA not fenced" in log) == (answer == REFUSED) and
                     ("restart: stopped;" in log) == (calls[-1] != fence),
                     "INT 19h reports refused fencing separately from a proven stop")
            self.chk(not self.rd8(c, self.off["mask_prints"]), "INT 19h leaves screen diagnostics pending")

        for pending in (False, True):
            for entry in ("rdcu_restart_watch", "int15"):
                st = {"answer": RDCU_TR_STOPPED}
                c = self.fresh(st)
                self.wr8(c, self.off["core_ok"], 1)
                self.wr8(c, self.off["polls_on"], 1)
                if pending:
                    self.wr8(c, self.off["rst_on"], 1)
                    self.wr8(c, self.off["rst_late"], 1)
                self.wr32(c, self.off["old15"], (BASE << 16) | self.off["bios15"])
                c.mem[0x417] = 0x0C
                c.put(AX, 16, 0x4F53)
                c.cf = 1
                watch = entry == "rdcu_restart_watch"
                err = self.call(c, self.off[entry]) if watch else self.interrupt(c, entry)
                self.chk(err is None and c.get(AX, 16) == 0x4F53,
                         "Ctrl+Alt+Del preserves the scan code: %r" % err)
                if watch:
                    self.chk(c.cf == pending, "restart watch returns carry only to consume Delete")
                else:
                    self.chk(c.cf == (not pending) and self.rd8(c, self.off["bios_keys"]) == (not pending),
                             "INT 15h chains an answered stop and consumes Delete with carry clear during a stop")
                self.chk(st["timed"] == ([] if pending else [first]) and
                         self.rd8(c, self.off["rtc_ends"]) == (not pending),
                         "Ctrl+Alt+Del does not start another stop while one is in progress")
                self.chk(not self.rd8(c, self.off["mask_prints"]),
                         "Ctrl+Alt+Del leaves screen diagnostics pending")

        st = {"answer": REFUSED}
        c = self.fresh(st)
        self.wr8(c, self.off["core_ok"], 1)
        self.wr8(c, self.off["polls_on"], 1)
        c.mem[0x417] = 0x0C
        c.put(AX, 16, 0x4F53)
        c.cf = 1
        err = self.call(c, self.off["rdcu_restart_watch"])
        self.chk(err is None and not c.cf and not self.rd8(c, self.off["rst_late"]) and
                 self.rd8(c, self.off["rtc_ends"]) == 1 and st["timed"] == [first] * 91 + [fence],
                 "Ctrl+Alt+Del permits POST when even the fence is refused: %r" % err)
        log = "".join(st["log"])
        self.chk("image entry refused; DMA not fenced" in log and "restart: stopped;" not in log and
                 not self.rd8(c, self.off["mask_prints"]),
                 "Ctrl+Alt+Del logs refused fencing without reporting a successful stop")

    def t_settings(self):
        tail = "RDCUSND.VOL"
        rel = "b" * 58 + "\\"
        root = "D:\\"
        cwd = "a" * 53
        cases = [
            ("full", "C:\\USB\\", "", "C:\\USB\\", []),
            ("no drive", "\\USB\\", "", root + "USB\\", [(0x19, None)]),
            ("no root", "C:USB\\", "DOS", "C:\\DOS\\USB\\", [(0x47, 3)]),
            ("neither", "USB\\", "DOS", root + "DOS\\USB\\", [(0x19, None), (0x47, 4)]),
            ("drive only", "C:", "DOS", "C:\\DOS\\", [(0x47, 3)]),
            ("root cwd", "", "", root, [(0x19, None), (0x47, 4)]),
            ("cwd error", "C:USB\\", None, None, [(0x47, 3)]),
            ("UNC", "\\\\SRV\\SHARE\\", "", "\\\\SRV\\SHARE\\", []),
            ("exact bound", rel, cwd, root + cwd + "\\" + rel, [(0x19, None), (0x47, 4)]),
            ("past bound", rel, cwd + "a", None, [(0x19, None), (0x47, 4)]),
            ("absent", "", "DOS", root + "DOS\\", [(0x19, None), (0x47, 4)]),
        ]
        for name, prefix, directory, absolute, calls in cases:
            c = self.fresh({})
            driver = BASE * 16
            ptr = driver + self.off["pathbuf"]
            path = (prefix + "RDCUCORE.BIN").encode("ascii") + b"\0"
            c.mem[ptr:ptr + len(path)] = path
            for reg in (AX, CX, DX, BX, BP, SI, DI):
                c.put(reg, 32, 0x12345600 + reg)
            c.set_flags_word(0x0EC3)
            before = (c.r[:], c.s[:], c.flags_word())
            activity = []
            opened = []
            data = b"[settings]\r\n"
            absent = name == "absent"
            expected_open = (prefix if absolute is None else absolute) + tail
            files = {} if absent else {expected_open: data}
            if name == "cwd error":
                files["C:\\USB\\" + tail] = b"[root settings]\r\n"

            def dos(m):
                ah = m.get(4, 8)
                dx = m.get(DX, 16)
                activity.append((ah, dx & 255 if ah == 0x47 else None))
                m.cf = 0
                if ah == 0x19:
                    m.put(AX, 8, 3)
                elif ah == 0x47:
                    addr = m.s[DS] * 16 + m.get(SI, 16)
                    if directory is None:
                        m.mem[addr:addr + 6] = b"stale\0"
                        m.cf = 1
                    else:
                        cwd_bytes = directory.encode("ascii") + b"\0"
                        m.mem[addr:addr + len(cwd_bytes)] = cwd_bytes
                elif ah == 0x3D:
                    assert m.get(AX, 16) == 0x3D00
                    addr = m.s[DS] * 16 + dx
                    opened.append(bytes(m.mem[addr:m.mem.index(0, addr)]).decode("ascii"))
                    missing = opened[-1] not in files
                    m.put(AX, 16, 2 if missing else 5)
                    m.cf = int(missing)
                elif ah == 0x3F:
                    assert m.get(BX, 16) == 5 and m.get(CX, 16) == 8448
                    addr = m.s[DS] * 16 + dx
                    content = files[opened[-1]]
                    m.mem[addr:addr + len(content)] = content
                    m.put(AX, 16, len(content))
                elif ah == 0x3E:
                    assert m.get(BX, 16) == 5
                else:
                    raise AssertionError("unexpected DOS function %02X" % ah)

            c.ints[0x21] = dos
            self.chk(self.call(c, self.off["rdcu_sett_load"]) is None, name + ": INIT returned")
            self.chk((c.r, c.s, c.flags_word()) == before, name + ": registers and flags kept")
            self.chk(opened == [expected_open], name + ": settings file opened by the expected path")
            saved = self.rd32(c, self.off["p_set_path_lin"])
            expected_path = "" if absolute is None else absolute + tail
            self.chk(saved >= driver and
                     bytes(c.mem[saved:saved + len(expected_path) + 1]) ==
                     expected_path.encode("ascii") + b"\0", name + ": path given to the image")
            length = self.rd32(c, self.off["p_set_len"])
            address = self.rd32(c, self.off["p_set_lin"])
            self.chk((address, length) == ((0, 0) if absent else
                     (driver + self.off["settbuf"], len(data))) and
                     (absent or c.mem[address:address + length] == data),
                     name + ": settings text given to the image")
            calls = calls + [(0x3D, None)] + ([] if absent else [(0x3F, None), (0x3E, None)])
            self.chk(activity == calls, name + ": DOS calls")

    def run(self):
        for f in (self.t_ask, self.t_done, self.t_stop, self.t_check, self.t_drvstop, self.t_boot, self.t_bootmore, self.t_back,
                  self.t_embfree, self.t_fail, self.t_sequence, self.t_restart, self.t_settings):
            try:
                f()
            except First:
                return
            except (IndexError, KeyError, AssertionError) as e:
                self.fails.append("%s: stopped: %r" % (f.__name__, e))


def option_fixture():
    # The isolated switch tests bypass file IO. They still use the generated
    # bounds and the production switch loops, with source tracking idle.
    keys = Path(DOS, "rdcuikey.inc").read_text(encoding="ascii")
    shell = Path(DOS, "rdcudos.asm").read_text(encoding="ascii").splitlines()
    return (keys.splitlines() +
            cut(shell, "%macro ini_mark", '%include "rdcupin.inc"') +
            ["INI_SCAN equ 1", "INI_REAL equ 2", "INI_ROW_SIZE equ 12",
             "INI_SOURCE equ 6", "RDCU_INI_SWITCH equ 2", "RDCU_INI_FILE equ 1",
             "rdcu_ini_row.value equ 0",
             "ini_phase db 0", "ini_skip db 0", "ini_pass db 1",
             "ini_rows times RDCU_INI_KEY_COUNT * INI_ROW_SIZE db 0",
             "hw_xhci times 32 db 0",
             "XHCI_SW_OFF equ hw_xhci - (ini_rows + RDCU_INI_XHCIPACKETALIGN_ID * INI_ROW_SIZE)",
             "ini_mark_token: clc", "ret"])


# rdcu_report's order: what it calls that can fail INIT, each stubbed to log its number and to
# give CF where the case asks, and ldr_done, which says the take-over
REPORT_STEPS = ("rp_text", "rdcu_bootdisk", "ldr_stop", "rdcu_usbboot", "ldr_check", "bh_match", "ldr_done")


def report_order(nasm, work):
    with open(os.path.join(DOS, "rdcuinit.inc"), encoding="ascii") as f:
        lines = f.read().splitlines()
    part = "\n".join(cut(lines, "rdcu_report:", "; Record 0002, section 4.50: the proof")) + "\n"
    stub = ["bits 16", "cpu 386", "org 0",
            "start: call rdcu_report", "setc [cf_out]", "hlt",
            "dw fail_at, cf_out, logp, trace_log",
            "fail_at db 0", "cf_out db 0", "logp dw trace_log", "trace_log times 16 db 0",
            "SW_WIN equ 8", "OPT_NOHID equ 1", "OPT_NOKBC equ 2", "RDCU_E_TEST equ 1", "test_res equ 0",
            "p_own db 0", "p_opts dd 0", "c2_on db 0", "init_ret_v dd 0", "test_ret_v dd 0",
            "drv_lin dd 0", "ldr_on db 0", "msg_ldrnot db '$'"]
    for name in ("rdcu_timed", "rdcu_xview", "rp_quiet_on", "rp_quiet_back", "ldr_ask", "rdcu_biosdisks",
                 "bh_hold_on", "ldr_print"):
        stub.append(name + ": clc\n ret")
    for i, name in enumerate(REPORT_STEPS, 1):
        stub.append("%s: mov bl, %d\n jmp trace" % (name, i))
    stub.append("trace: mov di, [logp]\n mov [di], bl\n inc word [logp]\n cmp bl, [fail_at]\n je .f\n clc\n ret\n"
                ".f: stc\n ret")

    def run(body, name, folder):
        binary = assemble("\n".join(stub + [body]), nasm, folder, name)
        at = binary.index(bytes([0xF4])) + 1
        fail_at, cf_out, logp, log = [int.from_bytes(binary[at + 2 * i:at + 2 * i + 2], "little") for i in range(4)]
        wrong = []
        for failing in range(len(REPORT_STEPS)):     # 0: none; ldr_done itself gives no CF
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.put(SP, 16, 0x0800)
            cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
            cpu.mem[BASE * 16 + fail_at] = failing
            try:
                cpu.run()
            except rm386.Halt:
                pass
            end = Suite.rd16(cpu, logp)
            got = list(cpu.mem[BASE * 16 + log:BASE * 16 + end])
            want = list(range(1, (failing or len(REPORT_STEPS)) + 1))
            if got != want or cpu.mem[BASE * 16 + cf_out] != (failing != 0):
                wrong.append("step %d failing: called %r, CF %d" % (failing, got, cpu.mem[BASE * 16 + cf_out]))
        return wrong

    fails = run(part, "report-order", work)
    for failure in fails:
        print("FAIL rdcu_report " + failure)
    changes = [
        ("the take-over said with the match's failure passed over",
         "        jc .bad\n        jmp ldr_done", "        jmp ldr_done"),
        ("the take-over said before the match",
         "        call bh_match                   ; record 0051, section 4.2: CF where the match failed\n"
         "        jc .bad\n        jmp ldr_done",
         "        call ldr_done\n        call bh_match\n        jc .bad\n        ret\n        jmp ldr_done"),
        ("the take-over never said", "        jmp ldr_done                    ;", "        ret ;"),
    ]
    bad = len(fails)
    for i, (what, old, new) in enumerate(changes):
        assert part.count(old) == 1, old
        folder = os.path.join(work, "report-%d" % i)
        os.makedirs(folder, exist_ok=True)
        if not run(part.replace(old, new), "report-order-altered", folder):
            print("FAIL an altered copy passed: " + what)
            bad += 1
    print("initmodel: rdcu_report's order, %d altered copies, %d failures" % (len(changes), bad))
    return bad


def startup_options(nasm, work, jobs):
    with open(os.path.join(DOS, "rdcudos.asm"), encoding="ascii") as f:
        lines = f.read().splitlines()
    constants = cut(lines, "OPT_VERBOSE", "SEL_CODE32")
    params = cut(lines, "p_mspeed", "p_api_lin")
    parser = (cut(lines, "rdcu_driver_path:", "vcpi_detect:") +
              cut(lines, "parse_cmdline:", "ini_workspace_end:"))
    stub = [
        "bits 16", "cpu 386", "org 0",
        "start: call command_options", "hlt",
        "dw p_opts, command, p_mspeed, ini_rows",
        "cmdline dw command, 1000h",
        "quiet db 0", "pathbuf times 96 db 0", "fp_want db 0", "rtc_cond db 0",
        "corename db 'RDCUCORE.BIN', 0",
        "command times 128 db 0",
    ]
    stub += option_fixture() + [
        "command_options: les si, [cmdline]", "call rdcu_driver_path", "push si",
        "mov byte [ini_pass], 1", "call parse_cmdline", "pop si",
        "mov byte [ini_pass], 2", "jmp parse_cmdline",
    ]
    cases = [
        ("", 0, 0, 0), ("/NOROUTE", 0x400000, 0, 0),
        ("/noroute", 0x400000, 0, 0), ("/NoRoUtE /NOXHCI", 0x440000, 0, 0),
        ("/NOROUTEX", 0, 0, 0),
        ("/XHCITO:1000", 0, 0, 1000), ("/XHCITO:60000", 0, 0, 60000),
        ("/xhcIto:999", 0, 0, 0xFFFF), ("/XHCITO:60001", 0, 0, 0xFFFF),
        ("/XHCITO:0", 0, 0, 0xFFFF), ("/XHCITO:" + "9" * 40, 0, 0, 0xFFFF),
        ("/XHCITO:" + "0" * 35 + "8000", 0, 0, 8000),
        ("/XHCITO:" + "9" * 35 + "x", 0, 0, 0), ("/XHCITO:", 0, 0, 0),
        ("/XHCITO:1000ms", 0, 0, 0), ("/XHCITO:-1000", 0, 0, 0),
        ("/XHCITO:1000 /XHCITO:4500", 0, 0, 4500),
        ("/XHCITO:1000 /XHCITO:0", 0, 0, 0xFFFF),
        ("/XHCITO:1000 /XHCITO:", 0, 0, 1000),
        ("/XHCITO:10000/SPEED:150", 0, 75, 10000),
        ("/SPEED:150 -xhcito:10000 /NOROUTE", 0x400000, 75, 10000),
        ("/SPEED:", 0, 0, 0), ("/SPEED:abc", 0, 0, 0), ("/SPEED: /NOROUTE", 0x400000, 0, 0),
        ("/SPEED:150 /SPEED:", 0, 75, 0), ("/SPEED:0", 0, 12, 0), ("/SPEED:9999", 0, 200, 0),
    ]

    # /BOTID:vvvv:pppp: the settings row of RdcUsbDosBotDrive (record 0046, section 9.5)
    ids = [("/BOTID:0781:5581", 0x07815581), ("/botid:AbCd:EF09", 0xABCDEF09),
           ("/BOTID:0781:5581/SPEED:150", 0x07815581), ("/BOTID:0781-5581", 0),
           ("/BOTID:07815581", 0), ("/BOTID:0781:558", 0), ("/BOTID:0781:55811", 0),
           ("/BOTID:07G1:5581", 0), ("/BOTID:0781:5581 /BOTID:x", 0x07815581)]
    keys = Path(DOS, "rdcuikey.inc").read_text(encoding="ascii")
    botrow = 12 * int(re.search(r"^RDCU_INI_DOSBOTDRIVE_ID equ (\d+)", keys, re.M)[1])

    def run(lines_, name, folder=work):
        binary = assemble("\n".join(stub + constants + params + lines_ + [""]), nasm, folder, name)
        opts = int.from_bytes(binary[4:6], "little")
        command = int.from_bytes(binary[6:8], "little")
        mspeed = int.from_bytes(binary[8:10], "little")
        fails = []
        for switches, expected, speed, timeout in cases:
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.put(SP, 16, 0x0800)
            cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
            cmd = ("C:\\RDCU\\RDCUDOS.SYS " + switches + "\r").encode("ascii")
            addr = BASE * 16 + command
            cpu.mem[addr:addr + len(cmd)] = cmd
            try:
                cpu.run()
            except rm386.Halt:
                if cpu.ip != 4:
                    raise
            actual = Suite.rd32(cpu, opts)
            if actual != expected:
                fails.append("%r gave startup options %08X, expected %08X" %
                             (switches, actual, expected))
            packed = Suite.rd32(cpu, mspeed)
            if packed != (timeout << 16) | speed:
                fails.append("%r gave packed speed/timeout %08X, expected %08X" %
                             (switches, packed, (timeout << 16) | speed))
        rows = int.from_bytes(binary[10:12], "little")
        for switches, expected in ids:
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.put(SP, 16, 0x0800)
            cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
            cmd = ("C:\\RDCU\\RDCUDOS.SYS " + switches + "\r").encode("ascii")
            addr = BASE * 16 + command
            cpu.mem[addr:addr + len(cmd)] = cmd
            # the row as the file's pass leaves it: a switch then replaces the value
            cpu.mem[BASE * 16 + rows + botrow + 6] = 1
            try:
                cpu.run()
            except rm386.Halt:
                if cpu.ip != 4:
                    raise
            value = Suite.rd32(cpu, rows + botrow)
            if value != expected:
                fails.append("%r gave the Bulk-Only drive %08X, expected %08X" % (switches, value, expected))
        return fails

    fails = run(parser, "route-options")
    for failure in fails:
        print("FAIL " + failure)
    parts = {"parser": "\n".join(parser)}
    changes = [
        ("the colon of /BOTID not asked", "        cmp byte [di], ':'\n        jne .o\n        inc di\n",
         "        inc di\n"),
        ("route option missing", "        ini_flag OPT_NOROUTE, NOROUTE\n", ""),
        ("case folding lost", "        sub al, 20h\n", ""),
        ("route option sets the wrong bit", "        ini_flag OPT_NOROUTE, NOROUTE\n", "        ini_flag OPT_NOXHCI, NOROUTE\n"),
        ("timeout overwrites pointer speed", "mov [p_mspeed+2], ax", "mov [p_mspeed], ax"),
        ("timeout ignores the lower bound", "        jb .todef\n", ""),
        ("a /SPEED: with no number taken as 25", "        je .snone                       ; no number: passed over, as /POOL: is\n", ""),
    ]
    bad = len(fails)
    def one(item):
        index, (what, old, new) = item
        folder = os.path.join(work, "option-%03d" % index)
        os.makedirs(folder, exist_ok=True)
        altered_parser = alter(parts, "parser", old, new)["parser"].splitlines()
        failures = run(altered_parser, "route-options-altered", folder)
        if not failures:
            print("FAIL an altered copy passed: " + what)
            return 1
        print("initmodel: %s rejected by %s" % (what, failures[0]))
        return 0

    rcs = altpar.run_ordered(one, enumerate(changes, 1), jobs, suite="initmodel startup options",
                             name=lambda item: item[1][0])
    if rcs is None:
        raise SystemExit(130)
    bad += sum(rcs)
    print("initmodel: %d startup option cases, %d altered copies, %d failures" %
          (len(cases), len(changes), bad))
    return bad



def pool_auto(nasm, work):
    """The pool's default by the parts left out (record 0055, section 5): the shell's
    ini_pool_auto over a fake PCI BIOS, and altered copies, each of which must fail."""
    with open(os.path.join(DOS, "rdcuinit.inc"), encoding="ascii", newline="") as f:
        lines = f.read().replace("\r\n", "\n").split("\n")
    code = "\n".join(cut(lines, "%macro ini_pool_default", "ini_pool_alloc:"))
    stub = "\n".join([
        "bits 16", "cpu 386", "RDCU_INI_DOSPOOLKB_ID equ 16", "INI_ROW_SIZE equ 8", "INI_SOURCE equ 4",
        "SW_NOSND equ 40h", "SW_NOCAM equ 80h", "OPT2_NOTB equ 1", "OPT2_PCIHP equ 8", "start: call ini_pool_auto", "hlt",
        "dropped: call ini_base_default", "hlt", "RDCU_API_V09 equ 0", "RDCU_INI_FILE equ 1", "RDCU_INI_DROPPED equ 4",
        "CORE_POOL equ 3840 * 1024",
        "rdcu_pool dd 3840 * 1024", "p_own dd 0", "p_opts2 dd 0", "ini_rows times 17 * INI_ROW_SIZE db 0", ""])
    dest = os.path.join(work, "poolauto")
    os.makedirs(dest, exist_ok=True)
    both, big = 0xC0, 3840
    # (the row's source, p_own, p_opts2, the xHCI controllers or None with no PCI BIOS, KB)
    cases = [(0, both, 1, 0, 1536), (0, both, 1, 1, 2560), (0, both, 1, 2, big), (0, both, 1, 5, big),
             (0, both, 0, 0, 2560), (0, both, 0, 1, big), (0, 0x40, 1, 0, big), (0, 0x80, 1, 0, big),
             (0, 0, 1, 0, big), (1, both, 1, 0, big), (2, both, 1, 0, big), (0, both, 1, None, big), (0, both, 1, -1, big), (0, both, 9, 0, big), (0, both, 8, 0, big),
             (0, both | 0x21, 1, 1, 2560)]

    def run(source, name):
        out = os.path.join(dest, name)
        listing = out + ".map"
        with open(out + ".asm", "w", encoding="ascii", newline="\r\n") as f:
            f.write("[map symbols %s]\n" % listing.replace("\\", "/") + source)
        altpar.run([nasm, "-f", "bin", "-o", out + ".bin", out + ".asm"], cwd=dest, check=True)
        with open(listing, encoding="ascii") as f:
            sym = {m[2]: int(m[1], 16) for m in re.finditer(r"^\s*[0-9A-F]+\s+([0-9A-F]+)\s+(\S+)$", f.read(), re.M)}
        with open(out + ".bin", "rb") as f:
            binary = f.read()
        fails = []
        for n, (src, own, opts2, hcs, want) in enumerate(cases):
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.r[SP] = 0x1000
            cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
            cpu.wr(DS, sym["ini_rows"] + 16 * 8 + 4, 8, src)
            cpu.wr(DS, sym["p_own"], 32, own)
            cpu.wr(DS, sym["p_opts2"], 32, opts2)
            cpu.r[BX], cpu.r[SI] = 0x1234, 0x5678

            def pci(m):
                assert m.get(AX, 16) == 0xB103 and m.get(CX, 32) == 0x0C0330, "the class asked for"
                if hcs is None:
                    m.cf = 0                    # AH as it was: no PCI BIOS
                    return
                if hcs < 0:                     # a call that failed otherwise
                    m.cf = 1
                    m.put(AX, 16, 0x8100)
                    return
                found = m.get(SI, 16) < hcs
                m.cf = 0 if found else 1
                m.put(AX, 16, 0 if found else 0x8600)

            cpu.ints[0x1A] = pci
            cpu.ip = sym["start"]
            cpu.limit = 2000
            try:
                cpu.run()
            except rm386.Halt:
                pass
            except (rm386.Stop, rm386.Unsupported) as e:
                fails.append("case %d: %s" % (n, e))
                continue
            got = cpu.rd(DS, sym["rdcu_pool"], 32) // 1024
            if got != want or (cpu.r[BX], cpu.r[SI]) != (0x1234, 0x5678):
                fails.append("case %d: %d KB for %d" % (n, got, want))
        # a settings file's size that was refused: the size an omitted one has
        # (the row's source, p_own, the xHCI controllers, KB, refused again)
        for n, (src, own, hcs, want, carry) in enumerate(((1, both, 0, 1536, False), (1, both, 1, 2560, False),
                                                          (1, 0, 0, big, False), (2, both, 0, 6000, True))):
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.r[SP] = 0x1000
            cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
            cpu.wr(DS, sym["ini_rows"] + 16 * 8 + 4, 8, src)
            cpu.wr(DS, sym["p_own"], 32, own)
            cpu.wr(DS, sym["p_opts2"], 32, 1)
            cpu.wr(DS, sym["rdcu_pool"], 32, 6000 * 1024)

            def pci2(m, hcs=hcs):
                found = m.get(SI, 16) < hcs
                m.cf = 0 if found else 1
                m.put(AX, 16, 0 if found else 0x8600)

            cpu.ints[0x1A] = pci2
            cpu.ip = sym["dropped"]
            cpu.limit = 2000
            try:
                cpu.run()
            except rm386.Halt:
                pass
            except (rm386.Stop, rm386.Unsupported) as e:
                fails.append("dropped case %d: %s" % (n, e))
                continue
            got = cpu.rd(DS, sym["rdcu_pool"], 32) // 1024
            if got != want or bool(cpu.cf) != carry:
                fails.append("dropped case %d: %d KB for %d, carry %d" % (n, got, want, cpu.cf))
        return fails

    bad = run(stub + code, "pool")
    for f in bad:
        print("FAIL pool default: " + f)
    copies = (("the file's or the line's pool overridden", "        jne ini_pool_parts.x\n", ""),
              ("a refused size replaced by the old default", "        call ini_pool_parts             ; the size an omitted setting has\n", ""),
              ("cameras alone enough", "cmp al, SW_NOSND | SW_NOCAM", "and al, SW_NOCAM\n        cmp al, SW_NOCAM"),
              ("Thunderbolt not counted", "        inc si\n.size:", ".size:"),
              ("two controllers given the middle size", "        ja .keep\n", ""),
              ("no PCI BIOS taken for no controllers", "        jnz .keep\n", "        jnz .count\n"),
              ("a failed call taken for no more", "cmp ah, 86h", "cmp ah, ah"),
              ("hot plug passed over", "        jnz .x\n        pushad", "        pushad"),
              ("registers not kept", "popad", "add sp, 32"))
    for what, old, new in copies:
        assert code.count(old) >= 1, ("pool default", what)
        if not run(stub + code.replace(old, new, 1), "copy"):
            print("FAIL an altered copy passed: " + what)
            bad.append(what)
    print("initmodel: pool default, %d cases, 4 refused sizes and %d altered copies, %d failures" % (len(cases), len(copies), len(bad)))
    return len(bad)


def part_holes(nasm, work):
    """What a load leaves out (record 0055, sections 6.2 and 6.7): the shell's
    rdcu_holes and rdcu_in_hole over a list, and altered copies, each of which must
    fail."""
    with open(os.path.join(DOS, "rdcudos.asm"), encoding="ascii", newline="") as f:
        lines = f.read().replace("\r\n", "\n").split("\n")
    code = "\n".join(cut(lines, "rdcu_in_hole:", "load_core:"))
    stub = "\n".join([
        "bits 16", "cpu 386", "HOLE_MAX equ 25", "OPT2_NOTB equ 1", "OPT2_PCIHP equ 8", "OPT2_NVME equ 10h", "SW_NVOUT equ 10000h",
        "SW_NOSER equ 20h", "SW_NOSND equ 40h", "SW_NOCAM equ 80h", "SW_SNDOUT equ 800h", "SW_CAMOUT equ 1000h", "SW_TBOUT equ 400h", "SW_SEROUT equ 2000h", "p_own dd 0", "hole_bits dd 0",
        "go_holes: call rdcu_holes", "hlt", "go_in: call rdcu_in_hole", "hlt",
        "ibuf dw buf", "p_opts2 dd 0", "holes dd 0", "holes_file dd 0", "hole_end dw 0",
        "hole_tab times 50 dw 0", "filesize dd 0", "buf times 528 db 0", ""])
    dest = os.path.join(work, "holes")
    os.makedirs(dest, exist_ok=True)
    base = 0x80000000
    # start page, end page from 80000000h, the part (1: Thunderbolt and USB4, 2: sound and
    # MIDI, 3: cameras, 4: serial, 5: NVMe) and the kind: text, const, an empty one, data,
    # bss, each of all five parts
    ranges = []
    for start, sizes, kind in ((0xE2, (8, 26, 7, 13, 2), 0), (0x127, (3, 1, 1, 1, 1), 0), (0x132, (0, 0, 0, 0, 0), 0),
                               (0x134, (1, 1, 0, 1, 1), 0), (0x15B, (2, 5, 2, 1, 2), 1)):
        for part, size in enumerate(sizes, 1):
            ranges.append((start, start + size, part, kind))
            start += size
    table = b"".join(struct.pack("<4I", base + a * 4096, base + b * 4096, n, k) for a, b, n, k in ranges)

    def packed(rs):
        return b"".join(struct.pack("<4I", base + a * 4096, base + b * 4096, n, k) for a, b, n, k in rs)

    # lists the shell does not take: nothing is left out
    last = len(ranges) - 1
    refused = (("not ascending", [ranges[3], ranges[1], ranges[2], ranges[0]] + ranges[4:]),
               ("outside the window", [(0x100E2, 0xEA, 1, 0)] + ranges[1:]),
               ("at the entry's page", [(4, 0x20, 1, 0)] + ranges[1:]),
               ("past 4 MB", ranges[:last] + [(0x3FF, 0x401, 5, 1)]),
               ("ending before it starts", ranges[:last] + [(0x3FF, 0x3FE, 5, 1)]))

    def run(source, name):
        path = os.path.join(dest, name)
        listing = path + ".map"
        with open(path + ".asm", "w", encoding="ascii", newline="\r\n") as f:
            f.write("[map symbols %s]\n" % listing.replace("\\", "/") + source)
        altpar.run([nasm, "-f", "bin", "-o", path + ".bin", path + ".asm"], cwd=dest, check=True)
        with open(listing, encoding="ascii") as f:
            sym = {m[2]: int(m[1], 16) for m in re.finditer(r"^\s*[0-9A-F]+\s+([0-9A-F]+)\s+(\S+)$", f.read(), re.M)}
        with open(path + ".bin", "rb") as f:
            binary = f.read()
        fails = []

        def go(cpu, at):
            cpu.ip = sym[at]
            cpu.r[SP] = 0x1000
            try:
                cpu.run()
            except rm386.Halt:
                pass

        # (p_opts2, p_own, the parts left out): Thunderbolt and USB4 under /NOTB without
        # /PCIHP, serial under /NOSER, neither needing the other
        cases = [(o | 0x10, w, parts, table, "") for o, w, parts in
                 ((1, 0, (1,)), (0, 0, ()), (9, 0, ()), (8, 0, ()), (7, 0, (1,)),
                  (0, 0x20, (4,)), (9, 0x20, (4,)), (1, 0x20, (1, 4)), (0, 0x40, (2,)), (0, 0x80, (3,)),
                  (0, 0xC0, (2, 3)), (1, 0x60, (1, 2, 4)), (1, 0xE0, (1, 2, 3, 4)), (9, 0xA0, (3, 4)))]
        # without /NVME the NVMe part is left out, alone or beside the others
        cases += [(o, w, parts, table, "") for o, w, parts in
                  ((0, 0, (5,)), (1, 0, (1, 5)), (9, 0xE0, (2, 3, 4, 5)), (1, 0xE0, (1, 2, 3, 4, 5)))]
        # the file ends twelve bytes into the serial part's data, as the image's does
        end = 0x136000 + 12
        cases += [(1, 0x20, (), packed(rs), why) for why, rs in refused]
        for opts2, own, parts, listed, why in cases:
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
            cpu.mem[BASE * 16 + sym["buf"] + 128:BASE * 16 + sym["buf"] + 528] = listed
            cpu.limit = 80000
            taken = [r for r in ranges if r[2] in parts]
            try:
                cpu.wr(DS, sym["p_opts2"], 32, opts2)
                cpu.wr(DS, sym["p_own"], 32, own)
                cpu.wr(DS, sym["filesize"], 32, end - 0x4000)
                go(cpu, "go_holes")
                got = (cpu.rd(DS, sym["holes"], 32), cpu.rd(DS, sym["holes_file"], 32),
                       cpu.rd(DS, sym["hole_bits"], 32))
                want = (sum(b - a for a, b, _, _ in taken) * 4096,
                        sum(max(0, min(b * 4096, end) - a * 4096) for a, b, _, _ in taken),
                        sum(0x10000 if n == 5 else 0x200 << n for n in parts))
                if got != want:
                    fails.append("opts2 %d own %x %s: %x %x %x, want %x %x %x" % (opts2, own, why, *got, *want))
                for page in sorted({0, 0x400} | {p for a, b, _, _ in ranges for p in (a - 1, a, b - 1, b)}):
                    cpu.r[AX] = page
                    go(cpu, "go_in")
                    inside = any(a <= page < b for a, b, _, _ in taken)
                    if bool(cpu.cf) != inside:
                        fails.append("opts2 %d own %x: page %x in a hole: %d" % (opts2, own, page, cpu.cf))
            except (rm386.Stop, rm386.Unsupported) as e:
                fails.append("opts2 %d: %s" % (opts2, e))
        return fails

    bad = run(stub + code, "holes")
    for f in bad:
        print("FAIL parts left out: " + f)
    copies = (("hot plug passed over", "and al, OPT2_NOTB | OPT2_PCIHP", "and al, OPT2_NOTB"),
              ("a range past the file's end counted whole", "        jbe .in\n        mov eax, edx\n", ""),
              ("a range that begins past the file counted", "        jbe .n                          ; the range begins past it\n", ""),
              ("the start left out of the hole", "        jb .no", "        jbe .no"),
              ("only one entry looked at", "        add si, 4\n        jmp .l", "        jmp .no"),
              ("the sums in pages", "        shl edx, 12\n", ""),
              ("no 4 MB bound", "        ja .bad\n", ""),
              ("serial left out without /NOSER", "test byte [p_own], SW_NOSER\n        jz .snd\n", ""),
              ("serial kept under /NOSER", "        or bp, SW_SEROUT\n", ""),
              ("NVMe kept without /NVME", "        mov ebp, SW_NVOUT\n", ""),
              ("NVMe left out under /NVME", "        jnz .tb\n", ""),
              ("sound kept under /NOSND", "        or bp, SW_SNDOUT\n", ""),
              ("cameras kept under /NOCAM", "        or bp, SW_CAMOUT\n", ""),
              ("sound left out without /NOSND", "test byte [p_own], SW_NOSND\n        jz .cam\n", ""),
              ("the image not told of serial", "or [hole_bits], esi\n", ""),
              ("order not held", "        cmp ax, [di-2]                  ; ascending\n        jb .bad\n", ""),
              ("the entry's page taken", "        jbe .bad\n", ""),
              ("the window not looked at", "        cmp eax, 80000000h\n        jne .bad\n        mov eax, [bx+128+4]",
               "        mov eax, [bx+128+4]"))
    for what, old, new in copies:
        assert old in code, ("parts left out", what)
        if not run(stub + code.replace(old, new, 1), "copy"):
            print("FAIL an altered copy passed: " + what)
            bad.append(what)
    print("initmodel: parts left out, 5 settings, 5 refused lists and %d altered copies, %d failures" % (len(copies), len(bad)))
    return len(bad)


def serial_stop(nasm, work):
    """Exercise a stop arriving inside INT 14h, with the real request loop and timer."""
    from arith import ser14test as ser
    import shellvec

    dest = Path(work, "serial-stop")
    dest.mkdir(exist_ok=True)
    source = Path(DOS, "rdcui14.inc").read_text(encoding="ascii")
    resident = Path(DOS, "rdcures.inc").read_text(encoding="ascii")
    stop_gate = "        cmp byte [cs:stop_run], 0\n        jne .refused\n"
    generation_gate = resident[resident.index("        test di, di"):resident.index(".gate:\n")]
    assert resident.count(stop_gate) == resident.count(generation_gate) == 1
    apm = shellvec.Test(shellvec.build(shellvec.sources(), nasm, str(dest.resolve()), "apm"))

    def cases(binary, h):
        class Machine(ser.RequestMachine):
            def step(self):
                if self.ip == h["rdcu_req_run.ser_check"] and self.attempts:
                    self.events.append(self.get(AX, 32))
                super().step()

        for fn in (1, 2, 8):
            causes = ("new", "taken", "presence", "generation")
            if fn == 2:
                causes += ("completed",)
            for fossil in (False, True):
                for cause in causes:
                    m = Machine(binary, h)
                    port = h["ser_area"] + 16
                    m.wr(CS, port + ser.FE, 8, 3 if fossil else 1)
                    if fn != 2:
                        m.wr(CS, port + ser.TXWR, 16, ser.SER_TX)
                    m.mem[0x47C] = 1
                    stopped = cause in ("new", "taken", "completed")
                    attempt = 1 if cause == "new" else 2
                    held = []

                    def worker(cpu):
                        if cpu.work == 1:
                            assert cpu.state() == 1
                            cpu.wr(CS, cpu.slot, 32, 2)
                            held.append(cpu.contents())

                    def interrupt_wait(cpu):
                        assert cpu.attempts <= attempt, "serial wait continued after " + cause
                        if cpu.attempts != attempt:
                            return
                        assert cpu.state() == (1 if cause == "new" else 2)
                        if cause == "completed":
                            # The image can publish a receive just as the stop begins.
                            rx = cpu.rd(CS, port + ser.RXOFF, 16)
                            cpu.wr(CS, h["ser_area"] + rx, 8, 0x6B)
                            cpu.wr(CS, port + ser.RXWR, 16, 1)
                            cpu.complete()
                            cpu.wr(CS, h["stop_gen"], 16, 1)
                        if stopped:
                            cpu.wr(CS, h["stop_run"], 8, 1)
                        elif cause == "presence":
                            cpu.wr(CS, port + ser.PRESENT, 8, 0)
                        else:
                            cpu.wr(CS, port + ser.GEN, 8, 1)

                    m.on_work = worker
                    m.before_tick = interrupt_wait
                    al = 0x5A
                    ax = m.int14(fn, al=al)
                    assert m.attempts == attempt, "serial wait finished before " + cause
                    if stopped:
                        assert m.events[-1] == REFUSED, "serial timer did not answer -1"
                        assert m.work == attempt - 1, "serial timer entered the image during the stop"
                    assert m.state() == (0 if cause in ("new", "completed") else 2), (
                        "serial request ownership changed")
                    if cause == "completed":
                        assert m.rd(CS, port + ser.RXRD, 16) == 0, "interrupted wait consumed the byte"
                        assert m.rd(CS, port + ser.RXWR, 16) == 1, "interrupted wait lost the byte"
                        assert ax == 0xE15A, "interrupted receive returned AX=%04X" % ax
                        continue
                    if held:
                        assert [m.contents()] == held, "serial wait rewrote a taken request"
                    if fossil:
                        # A failed send returns modem status (including bit 3).
                        # A failed receive keeps AL and reports empty TX in AH.
                        # A replaced attachment is answered by bit 7 alone: the new one's status
                        # banks are not read, so its events are not acknowledged by this call.
                        expected = {1: 0x8008, 2: 0xE000 | al, 8: 0x0800 | al}
                        if cause == "generation":
                            expected[2] = 0x8000 | al
                        assert ax == expected[fn], "FOSSIL wait returned AX=%04X for %02Xh (%s)" % (
                            ax, fn, cause)
                    else:
                        assert ax & 0x8000, "BIOS wait returned without AH bit 7"
                        if fn in (1, 2) and cause in ("presence", "generation"):
                            # AL is kept in BIOS mode; the rings alone give the line bits, and a
                            # replaced attachment bit 7 alone.
                            bios = 0x8000 | al if fn == 1 or cause == "generation" else 0xE000 | al
                            assert ax == bios, "BIOS wait returned AX=%04X for %02Xh (%s)" % (ax, fn, cause)

    def late_refusal(binary, h):
        m = ser.RequestMachine(binary, h)
        port = h["ser_area"] + 16
        m.wr(CS, port + ser.FE, 8, 3)
        gen = m.rd(CS, port + ser.GEN, 8)
        held = []

        def worker(cpu):
            if cpu.work == 1:
                assert cpu.state() == 1
                cpu.wr(CS, cpu.slot, 32, 2)
                held.append(cpu.contents())
            else:
                rx = cpu.rd(CS, port + ser.RXOFF, 16)
                cpu.wr(CS, h["ser_area"] + rx, 8, 0x6B)
                cpu.wr(CS, port + ser.RXWR, 16, 1)
                cpu.complete()

        def interrupt_wait(cpu):
            if cpu.attempts != 2:
                return
            # Run the real suspend/refusal path against the APM model. Apply
            # its shell state and elapsed BIOS ticks to the interrupted wait.
            tick = int.from_bytes(cpu.mem[0x46C:0x470], "little")
            c, err = apm.suspend_call(tick, late=True)
            assert err is None and c.cf and c.get(AX, 16) >> 8 == 0x60
            assert c.seen["stop"] == [2] * shellvec.APM_TICKS and not c.seen["bios"]
            assert c.seen["start"] == [1] and apm.stop_count(c) == 0
            addr = c.base * 16 + c.tab[18]
            stop_gen = int.from_bytes(c.mem[addr:addr + 2], "little")
            assert stop_gen == 1, "refused suspend did not advance the stop generation"
            cpu.mem[0x46C:0x470] = c.mem[0x46C:0x470]
            cpu.wr(CS, h["stop_run"], 8, apm.stop_count(c))
            cpu.wr(CS, h["stop_gen"], 16, stop_gen)

        m.on_work = worker
        m.before_tick = interrupt_wait
        ax = m.int14(2, al=0x5A)
        assert m.attempts == 2 and m.work == 1, "serial timer entered the image after a refused suspend"
        assert ax == 0xE05A, "FOSSIL receive returned AX=%04X after a refused suspend" % ax
        assert m.rd(CS, port + ser.GEN, 8) == gen and m.rd(CS, port + ser.PRESENT, 8)
        assert m.state() == 2 and [m.contents()] == held, "refused wait changed the taken request"

    failures = 0
    for api in (0, 1):
        code, h = ser.assemble_real(nasm, dest, source, resident, "stop%d" % api, api)
        cases(code, h)
        late_refusal(code, h)
        for label, gate, check in (("active", stop_gate, cases), ("late", generation_gate, late_refusal)):
            code, h = ser.assemble_real(nasm, dest, source, resident.replace(gate, ""),
                                        "stop-%s-copy%d" % (label, api), api)
            try:
                check(code, h)
            except AssertionError as exc:
                if label == "late":
                    assert str(exc) == "serial timer entered the image after a refused suspend", str(exc)
                print("initmodel serial stop API 0.%d: %s altered copy rejected (%s)" %
                      (8 + api, label, exc))
            else:
                print("FAIL serial stop %s altered copy passed" % label)
                failures += 1
    print("initmodel serial stop: 27 wait cases per API layout, %d/4 altered copies rejected" %
          (4 - failures))
    return failures


def call_ini_image(process, cpu, sy, linear, rows_size):
    base = BASE * 16
    packet = base + sy["ini_io"]
    event, _, _, _, _, text, path, rows, output, _, console = struct.unpack_from(
        "<BBHHB6I", cpu.mem, packet)
    assert Suite.rd32(cpu, sy["p_params_magic"]) == 0x53494452
    assert cpu.get(AX, 32) == 0 and cpu.get(BX, 32) == linear + sy["params"]
    assert Suite.rd32(cpu, sy["p_ini_lin"]) == linear + sy["ini_io"]
    process.stdin.write(cpu.mem[packet:packet + 51])
    if event == 1:
        start = base + text - linear
        text = cpu.mem[start:cpu.mem.index(0, start)]
        process.stdin.write(struct.pack("<H", len(text)) + text)
    if event in (3, 4):
        assert rows == linear + sy["ini_rows"]
        start = base + rows - linear
        process.stdin.write(cpu.mem[start:start + rows_size])
    process.stdin.flush()
    if console:
        data = process.stdout.read(480)
        assert len(data) == 480 and console == linear + sy["ini_diags"]
        out = base + console - linear
        end = data.index(b"$") + 1
        cpu.mem[out:out + end] = data[:end]
    if event == 3:
        cpu.mem[start:start + rows_size] = process.stdout.read(rows_size)
        data = process.stdout.read(512)
        assert len(data) == 512 and output == linear + sy["ini_text"]
        out = base + output - linear
        cpu.mem[out:out + data.index(0) + 11] = data[:data.index(0) + 11]
    cpu.put(AX, 32, 0)
    if event == 4:
        length, = struct.unpack("<I", process.stdout.read(4))
        result = bytearray(process.stdout.read(length))
        # Translate the image's static copy of the path to the simulated address.
        assert bool(struct.unpack_from("<I", result, 16)[0]) == bool(path)
        struct.pack_into("<I", result, 16, path)
        start = 0x42000
        cpu.mem[start:start + length] = result
        struct.pack_into("<I", cpu.mem, packet + 23, length)
        cpu.put(AX, 32, start - base + linear)


def check_ini(image, sy, folder, contract, process, test_build=False, bridge=None, setup_fixtures=None, api=1):
    """Run the real INIT option entry against an in-memory DOS file."""
    generated = Path(DOS, "rdcuikey.h").read_text(encoding="ascii")
    ids = re.findall(r'^    X\("(\w+)",', generated.split("#define RDCU_INI_DETAILS")[0], re.M)
    template = Path(DOS, "rdcusbd.ini").read_bytes()
    header = b"[RdcUsb]\n"
    count = 0

    def run(data=b"", switches="", *, fault=None, linear=BASE * 16,
            driver=r"C:\RDCU\RDCUDOS.SYS", chunks=(), pool_limit=None,
            mapped_kb=1032, lock_fail=False, check_window=False,
            second_data=None, second_fault=None, fail_event=None, before_alloc=None,
            fallback=None):
        nonlocal count
        count += 1
        cpu = rm386.CPU()
        cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
        cpu.put(SP, 16, 0x800)
        base = BASE * 16
        cpu.mem[base:base + len(image)] = image
        cmd = (driver + " " + switches + "\r").encode("ascii")
        cpu.mem[0x500:0x500 + len(cmd)] = cmd
        Suite.wr32(cpu, sy["cmdline"], 0x500)
        Suite.wr32(cpu, sy["drv_lin"], linear)
        activity, messages = [], []
        remaining = data
        chunk_sizes = iter(chunks)
        reads = opens = 0
        active_fault = fault

        def dos(machine):
            nonlocal remaining, chunk_sizes, reads, opens, active_fault
            ax = machine.get(AX, 16)
            ah = ax >> 8
            address = machine.lin(DS, machine.get(DX, 16))
            machine.cf = 0
            if ah == 0x19:
                machine.put(AX, 8, 2)
            elif ah == 0x47:
                here = machine.lin(DS, machine.get(SI, 16))
                machine.mem[here:here + 4] = b"USB\0"
                machine.cf = int(fault == "cwd")
            elif ah == 0x3D:
                assert ax == 0x3D00
                if "/Q" in switches:
                    assert Suite.rd8(machine, sy["quiet"]), "Q must apply before open"
                active_fault = second_fault if opens and second_fault is not None else fault
                contents = second_data if opens and second_data is not None else data
                opens += 1
                remaining, chunk_sizes, reads = contents, iter(chunks), 0
                activity.append(bytes(machine.mem[address:machine.mem.index(0, address)]))
                machine.put(AX, 16, {"missing": 2, "open": 5}.get(active_fault, 7))
                machine.cf = int(active_fault in ("missing", "open"))
            elif ah == 0x3F:
                assert machine.get(BX, 16) == 7 and machine.get(CX, 16) == 512
                activity.append("read")
                reads += 1
                if active_fault == "read" and reads == 2:
                    machine.cf = 1
                    return
                size = next(chunk_sizes, 512)
                part, remaining = remaining[:size], remaining[size:]
                machine.mem[address:address + len(part)] = part
                machine.put(AX, 16, len(part))
            elif ah == 0x3E:
                assert machine.get(BX, 16) == 7
                activity.append("close")
                machine.cf = int(active_fault == "close")
            elif ah == 9:
                messages.append(bytes(machine.mem[address:machine.mem.index(36, address)]))
            else:
                raise AssertionError("unexpected DOS call %04X" % ax)

        cpu.ints[0x21] = dos

        def print_text(machine):
            address = machine.lin(DS, machine.get(DX, 16))
            messages.extend(bytes(machine.mem[address:machine.mem.index(36, address)]).splitlines(keepends=True))

        cpu.calls[BASE, sy["print"]] = print_text

        def call(entry):
            cpu.stops[(BASE, 0xFFFE)] = "return"
            cpu.ip = sy[entry]
            cpu.push(0xFFFE, 16)
            try:
                cpu.run()
            except rm386.Stop as error:
                assert str(error) == "return"

        requests, xms_calls = [], []

        def allocate(machine):
            requests.append(machine.get(DX, 16))
            machine.put(AX, 16, int(requests[-1] <= pool_limit))
            machine.put(DX, 16, 0x40 + len(requests))

        if setup_fixtures:
            # init_xms normally seeds the growable reservation before parsing options.
            cpu.wr(DS, sy["cb"] + 2, 8, 0x82)  # CB_SLOTREQ in rdcures.inc
        call("rdcu_ini_options")
        if before_alloc:
            before_alloc(cpu)
        if check_window:
            addr = sy["ini_window"]
            Suite.wr32(cpu, addr + 12, 0x80004000 + (mapped_kb - 16) * 1024)
            Suite.wr32(cpu, addr + 44, contract)
            Suite.wr32(cpu, addr + 52, 0x32504452)
            first, last = sy["core_identity"], sy["core_identity_end"]
            cpu.mem[base + addr + 56:base + addr + 56 + last - first] = image[first:last]
            cpu.put(BX, 16, addr)
            call("rdcu_hdr_check")
            assert not cpu.cf, "file pool prevented header acceptance"
        if pool_limit is not None:
            Suite.wr32(cpu, sy["imgtotal"], (mapped_kb - 16) * 1024)
            Suite.wr32(cpu, sy["xmsentry"], 0x50000000)
            cpu.calls[BASE, sy["xms_alloc_high"]] = allocate
            cpu.stops[0x5000, 0] = "xms"
            cpu.ip = sy["ini_pool_alloc"]
            cpu.push(0xFFFE, 16)
            while True:
                try:
                    cpu.run()
                except rm386.Stop as error:
                    if str(error) == "return":
                        break
                    assert str(error) == "xms"
                    fn = cpu.get(AX, 16) >> 8
                    xms_calls.append(fn)
                    assert fn in (0x0C, 0x0A)
                    cpu.put(AX, 16, int(not (lock_fail and fn == 0x0C and len(requests) == 1)))
                    if fn == 0x0C:
                        cpu.put(BX, 16, 0x1000)
                        cpu.put(DX, 16, 0x200)
                    cpu.ip = cpu.pop(16)
                    cpu.s[CS] = cpu.pop(16)
        cf = cpu.cf
        events = []

        def image_call(machine):
            event = Suite.rd8(machine, sy["ini_io"])
            events.append(event)
            if event == fail_event and events.count(event) == 1:
                machine.put(AX, 32, 0xFFFFFFFF)
            else:
                call_ini_image(process, machine, sy, linear, len(ids) * 12)

        cpu.calls[BASE, sy["callcore"]] = image_call
        call("rdcu_ini_late")
        if fail_event is not None:
            assert events[-1] == fail_event and events.count(fail_event) == 1
            assert Suite.rd32(cpu, sy["p_ini_lin"]) == 1 and not Suite.rd32(cpu, sy["p_ini_len"])
            assert not Suite.rd8(cpu, sy["ini_text"])
            assert (b"settings file diagnostics unavailable\r\n" in messages) == ("/Q" not in switches)
            assert Suite.rd8(cpu, sy["p_mspeed"]) == 70
            assert not Suite.rd8(cpu, sy["fp_want"]) and Suite.rd8(cpu, sy["ser_first"]) == 1
            if fallback:
                fallback(cpu)
            return
        cpu.cf = cf
        start = base + Suite.rd32(cpu, sy["p_ini_lin"]) - linear
        assert start == 0x42000
        magic, version, nkeys, status, flags, settings, errors, path, mcount, moff, omitted = (
            struct.unpack_from("<4s6HI3H", cpu.mem, start))
        assert (magic, version, moff) == (b"RDCI", 2, 26 + nkeys * 12)
        assert Suite.rd32(cpu, sy["p_ini_len"]) == moff + mcount * 28
        assert mcount + omitted == errors
        rows = [struct.unpack_from("<IHBBI", cpu.mem, start + 26 + i * 12) for i in range(nkeys)]
        notes = [struct.unpack_from("<HBBII16s", cpu.mem, start + moff + i * 28)
                 for i in range(mcount)]
        if activity:
            here = base + path - linear
            assert bytes(cpu.mem[here:cpu.mem.index(0, here)]) == activity[0]
        else:
            assert path == 0
        return cpu, status, flags, settings, errors, rows, notes, messages, activity, call, requests, xms_calls

    def row(result, name):
        return result[5][ids.index("RdcUsb" + name)]

    def codes(result):
        return [item[1] for item in result[6]]

    if not api:
        trial = run(header + b"RdcUsbDosXferPoolKB=256\n")
        assert row(trial, "DosXferPoolKB") == (0, 2, 4, 0, 256)
        assert trial[3] == 0 and codes(trial) == [15]
        assert b"is unsupported, ignored" in b"".join(trial[7])
        return count

    if setup_fixtures:
        locations = b",".join(b"0:%d.0" % i for i in range(8))
        for name, slots in (("fresh", 8), ("upgrade", 9), ("bom", 2),
                            ("legacy", 0x82), ("lists", 0x82), ("over", 0x82),
                            ("boundary", 2), ("unreadable", 8)):
            ini = (setup_fixtures / ("setup-" + name + ".ini")).read_bytes()
            config = (setup_fixtures / ("setup-" + name + ".cfg")).read_bytes()
            device, = re.findall(rb"(?mi)^DEVICE=[^\r\n]*?RDCUDOS\.SYS([^\r\n]*)", config)
            result = run(ini, device.decode("ascii"))
            cpu = result[0]
            assert result[1] == 2 and not result[2], (name, result[1:5])
            # The malformed header is ordinary text in the still-active section.
            assert codes(result) == ([1] if name in ("bom", "unreadable") else []), (name, codes(result))
            assert cpu.rd(DS, sy["cb"] + 2, 8) == slots, name + ": reservation"
            if name == "fresh":
                changed = ini.replace(b"RdcUsbDosReserveDrives=8", b"RdcUsbDosReserveDrives=7")
                altered = run(changed, device.decode("ascii"))
                assert altered[0].rd(DS, sy["cb"] + 2, 8) != slots, "Setup reservation alteration passed"
            if name == "bom":
                assert ini.startswith(b"\xef\xbb\xbf")
                assert row(result, "DosPointerSpeed")[0] == 140
            if name == "legacy":
                # Setup's /POOL:0x1000 reads as 0, which is raised to the key's least
                with open(os.path.join(DOS, "rdcuikey.inc"), encoding="ascii") as f:
                    least = int(re.search(r"^RDCU_INI_DOSPOOLKB_MIN\s+equ\s+(\d+)", f.read(), re.M)[1])
                assert cpu.rd(DS, sy["rdcu_pool"], 32) == least * 1024
                assert cpu.rd(DS, sy["ser_first"], 8) == 1
                assert cpu.rd(DS, sy["ho_target"], 8) == 255
            if name in ("lists", "over"):
                expected = locations + b"," + locations if name == "lists" else b"?"
                for key in ("hw_hc", "hw_nohc"):
                    at = BASE * 16 + sy[key]
                    assert bytes(cpu.mem[at:cpu.mem.index(0, at)]) == expected, (name, key)
            if name == "boundary":
                assert len(ini) == 65536
            if name == "unreadable":
                assert row(result, "DosNoHid")[2] == 2
        return count

    line = b"RdcUsbDosPointerSpeed=0x96  ; valid\r\n"
    for i in range(1, len(line)):
        pad = 512 - len(header) - i
        trial = run(header + b";" + b"x" * 249 + b"\n" +
                    b";" + b"y" * (pad - 253) + b"\n" + line)
        assert (row(trial, "DosPointerSpeed")[:4] == (150, 4, 1, 1) and
                Suite.rd8(trial[0], sy["p_mspeed"]) == 75), "a split line must reach the switch parser"
    def pre_core(cpu):
        assert Suite.rd32(cpu, sy["rdcu_pool"]) == 4096 * 1024, "pool before allocation"
        at = BASE * 16 + sy["hw_hc"]
        assert bytes(cpu.mem[at:at + 12]) == b"0:2.0,0:3.0\0", "PCI list before allocation"

    pool = b"RdcUsbDosPoolKB=4096\n"
    pci = b"RdcUsbDosControllers=0:2.0,0:3.0\n"
    for setting, other in ((pci, pool), (pool, pci)):
        for offset in range(len(setting) + 1):
            trial = run(header + other + setting, chunks=(len(header + other) + offset,),
                        before_alloc=pre_core)
            assert row(trial, "DosControllers")[0] == 0
    trial = run(header + pool + pci, "/HC:0:7.0")
    at = BASE * 16 + sy["hw_hc"]
    assert trial[0].mem[at:at + 6] == b"0:7.0\0"
    assert row(trial, "DosControllers") == (0, 3, 2, 1, 0)

    initial = header + pool + pci + b"RdcUsbDosPointerSpeed=180\n"
    edited = header + b"\nRdcUsbDosPoolKB=5000\nRdcUsbDosPointerSpeed=160\nUnknownSecondRead=1\n"
    same_length = initial.replace(b"PoolKB=4096", b"PoolKB=4097")
    for changes in ({"second_data": edited}, {"second_data": same_length},
                    *({"second_fault": f} for f in ("missing", "open", "read", "close"))):
        trial = run(initial, before_alloc=pre_core, **changes)
        assert trial[1] == 2 and trial[3] == 2 and codes(trial) == [14]
        assert row(trial, "DosPoolKB") == (4096, 2, 1, 1, 4096)
        assert row(trial, "DosControllers") == (0, 3, 1, 1, 0)
        assert not row(trial, "DosPointerSpeed")[3]
        console = b"".join(trial[7])
        notice = b"The diagnostics above belong to a file that changed while loading"
        assert notice in console
        if changes.get("second_data") == edited:
            assert console.index(b"UnknownSecondRead is not a setting") < console.index(notice)
    for fault, first_status in (("missing", 1), ("open", 3), ("read", 3), ("close", 3)):
        trial = run(initial, fault=fault, second_fault="success")
        assert trial[1] == first_status and trial[3] == 0 and codes(trial) == [14]

    for event in range(5):
        run(initial + b"RdcUsbDosRtc=2\nRdcUsbDosComBase=4\n" + b"#" * 256 + b"\n",
            "/SPEED:140", fail_event=event)
        assert row(run(initial), "DosPointerSpeed")[0] == 180
    run(initial, "/Q /SPEED:140", fail_event=3)

    # /XPALIGN:n and /XDBREAD:n when the settings results are unavailable: the shell's
    # switch block keeps both for the image (rdcuos.c, rdcu_ini_xhci_rules), /NOINI too.
    def xhci_block(want):
        def probe(cpu):
            at = sy["hw_xhci"]
            got = [(Suite.rd32(cpu, at + 12 * i), Suite.rd8(cpu, at + 12 * i + 4)) for i in (0, 1)]
            assert got == want, "the fallback keeps the xHCI rule switches"
        return probe

    xhci_data = initial + b"RdcUsbXhciPacketAlign=0\n" + b"#" * 256 + b"\n"
    for event in range(5):
        run(xhci_data, "/SPEED:140 /XPALIGN:7 /XDBREAD:4294967295",
            fail_event=event, fallback=xhci_block([(7, 1), (4294967295, 1)]))
    run(xhci_data, "/NOINI /SPEED:140 /XDBREAD:2",
        fail_event=0, fallback=xhci_block([(0, 0), (2, 1)]))
    run(xhci_data, "/SPEED:140", fail_event=3, fallback=xhci_block([(0, 0), (0, 0)]))

    # The pass-1 key table leaves out the RdcUsb prefix, which ini_parse_line matches once,
    # in any case, against the section's name: the names a user types are unchanged.
    def pool_from(data):
        return Suite.rd32(run(data)[0], sy["rdcu_pool"]) // 1024

    for name in (b"RdcUsbDosPoolKB", b"rdcusbdospoolkb", b"RDCUSBDOSPOOLKB", b"rDcUsBDosPoolKb"):
        assert pool_from(header + name + b"=4096\n") == 4096, "a pass-1 key is read in any case"
    for data in (header + b"DosPoolKB=4096\n", header + b"XdcUsbDosPoolKB=4096\n",
                 header + b"RdcUsDosPoolKB=4096\n", header + b"RdcUsbRdcUsbDosPoolKB=4096\n",
                 b"[RdcUsbExtra]\nRdcUsbDosPoolKB=4096\n", b"[RdcUs]\nRdcUsbDosPoolKB=4096\n"):
        assert pool_from(data) == 3840, "a pass-1 key needs the RdcUsb prefix and section"

    trial = run(header + b"RdcUsbDosPoolKB=4294967296\n")
    assert codes(trial) == [3], "an overflowing number must be rejected"


    result = run(
        b"\xef\xbb\xbf  # note\r\nRdcUsbDosPoolKB=4000\n[Else]\nUnknown=5\n"
        b" [rDcUsB] ; section\r\n ; another comment\n"
        b"\tRDCUSBDOSPOINTERSPEED \t= 0x96\t# note\r\n"
        b"RdcUsbDosReserveDrives=0x7b\nRdcUsbDosNoHid=1\n"
        b"RdcUsbDosNoKbc=0\nRdcUsbDosQuiet =\n"
        b"RdcUsbDosPoolKB=4294967296\nRdcUsbStorageMaxTransferKB=0XFFFFFFFF\n"
        b"RdcUsbDosComBase=bogus\nRdcUsbDosPointerSped=100\n"
        b"RdcUsbMaxPciBus=1\nRdcUsbDosPointerSpeed=900\n"
        b"RdcUsbDisableControllers=0x5\nRdcUsbDosRtc=2\n"
        b"RdcUsbDosControllers=0:1f.7,ff:0.0\n"
        b"RdcUsbDosSkipControllers=0:20.0\n"
        + b";" * 255 + b"\r\n" + b";" * 256 + b"\n"
        b"RdcUsbDebugLevel=4\x1aRdcUsbDosQuiet=1\n",
        "/D /SPEED:200 /HC:0:3.0 /HC:0:4.0 /RTC /NOOHCI")
    assert result[1:3] == (2, 0)
    assert codes(result) == [6, 2, 5, 4, 3, 3, 1, 9, 11, 2, 3, 7]
    assert row(result, "DosPointerSpeed")[:4] == (200, 17, 2, 1)
    assert row(result, "DosReserveDrives")[:4] == (16, 8, 1, 1)
    assert row(result, "StorageMaxTransferKB")[0] == 0xFFFFFFFF
    assert row(result, "DebugLevel")[:4] == (3, 24, 2, 1)
    assert row(result, "DosControllers")[2:4] == (2, 1)
    assert row(result, "DisableControllers")[:4] == (2, 18, 2, 1)
    cpu = result[0]
    assert Suite.rd32(cpu, sy["p_opts"]) & 0x3c0000 == 0x100000
    assert Suite.rd8(cpu, sy["p_mspeed"]) == 100
    assert Suite.rd8(cpu, sy["rtc_cond"]) == 0
    at = BASE * 16 + sy["hw_hc"]
    assert bytes(cpu.mem[at:at + 12]) == b"0:3.0,0:4.0\0"
    assert b"RDCUSBD.INI line 17: RdcUsbDosPointerSpeed=900 is outside 25 to 400, 400 used\r\n" in result[7]
    assert b"RDCUSBD.INI line 15: RdcUsbDosPointerSped is not a setting, ignored\r\n" in result[7]

    trial = run(header + b"RdcUsbDosPoolKB=bad\nRdcUsbDosControllers=0:1.0\n",
                "/POOL:4096 /HC:0:2.0 /HC:0:3.0")
    assert codes(trial) == [3]
    assert row(trial, "DosPoolKB") == (4096, 2, 2, 0, 0)
    assert len(trial[7]) == 1 and b"no number in RdcUsbDosPoolKB" in trial[7][0]
    bad_pool_case = trial
    at = BASE * 16 + sy["hw_hc"]
    assert bytes(trial[0].mem[at:at + 12]) == b"0:2.0,0:3.0\0"
    assert trial[8].count(b"C:\\RDCU\\RDCUSBD.INI") == 2
    trial = run(b"\xef\xbb\xbf" + header + line, chunks=(1, 1, 1))
    assert row(trial, "DosPointerSpeed")[:4] == (150, 2, 1, 1)
    defaults = run(fault="missing")
    unchanged = run(template)
    assert unchanged[3:5] == (0, 0) and unchanged[5] == defaults[5]
    def image_log(result, validate=False, irq=None, alter=None):
        if bridge is None:
            return None
        ctmodel, vxdmodel = bridge
        cpu = result[0]
        start = Suite.rd32(cpu, sy["p_ini_lin"])
        size = Suite.rd32(cpu, sy["p_ini_len"])
        wire, snapshot = folder / "ini.bin", folder / "snapshot.bin"
        data = bytearray(cpu.mem[start:start + size])
        if alter == "version":
            struct.pack_into("<H", data, 4, 1)
        wire.write_bytes(data)
        result = subprocess.run([
            ctmodel, str(wire), str(snapshot), str(Suite.rd32(cpu, sy["p_opts"])),
            str(Suite.rd32(cpu, sy["p_own"])), str(Suite.rd16(cpu, sy["p_mspeed"] + 2)),
            *([] if irq is None else [str(irq)]),
        ], text=True, capture_output=True)
        if alter == "version":
            assert result.returncode == 1, "image accepted the wrong result version"
            return None
        result.check_returncode()
        if validate:
            subprocess.run([vxdmodel, str(snapshot)], check=True)
        if alter == "debug":
            data = bytearray(snapshot.read_bytes())
            assert data[14] == 3
            data[14] = 4
            count, = struct.unpack_from("<H", data, 18)
            for index in range(count):
                at = 20 + 12 * index
                key, = struct.unpack_from("<I", data, at)
                if key == 2:  # RDCU_SET_DEBUG_LEVEL
                    struct.pack_into("<I", data, at + 4, 4)
                    break
            else:
                raise AssertionError("snapshot lacks debug level")
            snapshot.write_bytes(data)
            refused = subprocess.run([vxdmodel, str(snapshot)], text=True, capture_output=True)
            assert refused.returncode == 1 and "real DOS /D overrides the file" in refused.stderr, refused.stderr
        return result.stdout

    if bridge:
        assert image_log(bad_pool_case).count("no number in RdcUsbDosPoolKB") == 1
        no_file = image_log(defaults)
        shipped = image_log(unchanged)
        image_log(unchanged, alter="version")
        for wanted in (0, 1):
            for data, switches, source in ((header + b"RdcUsbUseInterrupts=1", "", "the file"),
                                          (b"", "/IRQ", "the switch")):
                irq_trial = run(data, switches)
                assert Suite.rd32(irq_trial[0], sy["p_own"]) & 4
                assert "RdcUsbUseInterrupts = %d (%s" % (wanted, source) in image_log(irq_trial, irq=wanted)
        assert [line for line in shipped.splitlines() if " = " in line] == [
            line for line in no_file.splitlines() if " = " in line]

    # Interrupts are wanted (p_own 4) unless /POLL or the file says 0; /POLL (4000h) wins
    # over /IRQ and the file in any order. 8000h: /NORTC or the file's RdcUsbDosRtc=0.
    def bits(trial):
        own = Suite.rd32(trial[0], sy["p_own"])
        return tuple(bool(own & bit) for bit in (4, 0x4000, 0x8000))

    for data, switches, want, want_row in (
            (b"", "", (True, False, False), None),
            (b"RdcUsbUseInterrupts=0\n", "", (False, False, False), (0, 1)),
            (b"RdcUsbUseInterrupts=1\n", "", (True, False, False), (1, 1)),
            (b"RdcUsbUseInterrupts=0\n", "/IRQ", (True, False, False), (1, 2)),
            (b"", "/POLL", (False, True, False), (0, 2)),
            (b"RdcUsbUseInterrupts=1\n", "/poll", (False, True, False), (0, 2)),
            (b"", "/IRQ /POLL", (False, True, False), (0, 2)),
            (b"", "/POLL /IRQ", (False, True, False), (0, 2)),
            (b"", "/POLLX", (True, False, False), None),
            (b";RdcUsbUseInterrupts=0\n;RdcUsbDosRtc=0\n", "", (True, False, False), None)):
        trial = run(header + data, switches)
        assert bits(trial) == want and codes(trial) == [], (data, switches, bits(trial), codes(trial))
        if want_row:
            got = row(trial, "UseInterrupts")
            assert (got[0], got[2]) == want_row, (data, switches, got)
    for data, switches, off, faster in (
            (b"", "/NORTC", True, 0),
            (b"RdcUsbDosRtc=0\n", "", True, 0),
            (b"RdcUsbDosRtc=0\n", "/RTC", True, 1),
            (b"RdcUsbDosRtc=1\n", "", False, 1),
            (b"RdcUsbDosRtc=1\n", "/NORTC", True, 0),
            (b"RdcUsbDosRtc=2\n", "/NORTC", True, 0),
            (b"", "/NORTC /RTC", True, 1),
            (b"", "/RTC /NORTC", True, 1),
            (b"RdcUsbDosRtc=2\n", "/NORTC /RTC", True, 1),
            (b"", "/NORTCCHK", False, 0)):
        trial = run(header + data, switches)
        cpu = trial[0]
        assert bits(trial)[2] == off and Suite.rd8(cpu, sy["fp_want"]) == faster, (data, switches)
        assert Suite.rd8(cpu, sy["rtc_cond"]) == 0, (data, switches)

    iso_zero = run(header + b"RdcUsbIsoQueueMs=0")
    value, _, source, present, _ = row(iso_zero, "IsoQueueMs")
    assert (value, source, present) == (0, 1, 1)
    iso_log = image_log(iso_zero, validate=True)
    if iso_log is not None:
        assert "RdcUsbIsoQueueMs = 0 (the file" in iso_log

    # RdcUsbXhciPacketAlign and RdcUsbXhciDoorbellReadback (rdc-usb-core record 0121,
    # sections 8 and 9): the host passes any value it finds, from the file or from
    # /XPALIGN:n and /XDBREAD:n, to the core unchanged, and none when neither is given.
    xhci_rows = {"XhciPacketAlign": (10, "/XPALIGN"), "XhciDoorbellReadback": (11, "/XDBREAD")}

    def xhci_check(trial, want, file_values=None):
        log = image_log(trial, validate=True)
        if log is not None:
            data = (folder / "snapshot.bin").read_bytes()
            version, rows_count = struct.unpack_from("<HH", data, 16)
            assert (version, rows_count) == (7, 13), (version, rows_count)
        for name, (core_id, switch) in xhci_rows.items():
            value, _, source, present, offered = row(trial, name)
            expected = want.get(name)
            if expected is None:
                assert source != 2 and not (source == 1 and present == 1), (name, row(trial, name))
            else:
                assert (value, source) == expected, (name, row(trial, name), expected)
                if file_values and name in file_values:
                    assert present == 1 and offered == file_values[name], (name, row(trial, name))
            if log is None:
                continue
            entry_id, entry_value, _ = struct.unpack_from("<3I", data, 20 + 12 * core_id)
            assert entry_id == core_id
            if expected is None:
                assert entry_value == 1 and "RdcUsb%s = " % name not in log, (name, entry_value)
            else:
                assert entry_value == expected[0], (name, entry_value, expected)
                origin = "the file" if expected[1] == 1 else "the switch " + switch
                assert "RdcUsb%s = %d (%s" % (name, expected[0], origin) in log, (name, log)

    xhci_check(run(header), {})
    trial = run(header, "/NOINI")
    assert trial[1] == 0 and not trial[8], "NOINI must skip file I/O and diagnostics"
    xhci_check(trial, {})
    for align, bell in ((0, 1), (1, 2), (2, 0), (7, 3), (4294967295, 2), (3, 4294967295)):
        data = header + b"RdcUsbXhciPacketAlign=%d\nRdcUsbXhciDoorbellReadback=%d" % (align, bell)
        trial = run(data)
        assert not codes(trial), codes(trial)
        xhci_check(trial, {"XhciPacketAlign": (align, 1), "XhciDoorbellReadback": (bell, 1)})
    xhci_check(run(header + b"RdcUsbXhciDoorbellReadback=0"), {"XhciDoorbellReadback": (0, 1)})
    trial = run(header + b"RdcUsbXhciPacketAlign=4294967296")
    assert codes(trial) == [3]
    xhci_check(trial, {})
    file_values = {"XhciPacketAlign": 0, "XhciDoorbellReadback": 9}
    data = header + b"RdcUsbXhciPacketAlign=0\nRdcUsbXhciDoorbellReadback=9"
    xhci_check(run(data, "/XPALIGN:2 /XDBREAD:4294967295"),
               {"XhciPacketAlign": (2, 2), "XhciDoorbellReadback": (4294967295, 2)}, file_values)
    xhci_check(run(data, "/XPALIGN:7"),
               {"XhciPacketAlign": (7, 2), "XhciDoorbellReadback": (9, 1)}, file_values)
    trial = run(data, "/NOINI /XDBREAD:2")
    assert trial[1] == 0 and not trial[8], "NOINI must skip file I/O and diagnostics"
    xhci_check(trial, {"XhciDoorbellReadback": (2, 2)})
    for switches, want in (
        ("/XPALIGN:1 /XPALIGN:0", {"XhciPacketAlign": (0, 2)}),
        ("/xpalign:5/V /xdbread:6", {"XhciPacketAlign": (5, 2), "XhciDoorbellReadback": (6, 2)}),
        ("/XDBREAD:" + "0" * 40 + "3", {"XhciDoorbellReadback": (3, 2)}),
        ("/XPALIGN:2 /XPALIGN:", {"XhciPacketAlign": (2, 2)}),
        ("/XPALIGN:", {}), ("/XPALIGN:1x", {}), ("/XPALIGN:-1", {}),
        ("/XPALIGN:4294967296", {}), ("/XPALIGN:" + "9" * 12, {}),
        ("/XPALIGNX:1", {}), ("/XPALIG:1", {}), ("/XDBREAD1", {}), ("/XDBREADS:1", {}),
    ):
        xhci_check(run(b"", switches), want)

    active = re.sub(rb"(?m)^;(?=RdcUsb[0-9A-Za-z]+=)", b"", template)
    trial = run(active)
    lines = {line.split(b"=", 1)[0].decode("ascii"): i
             for i, line in enumerate(active.splitlines(), 1) if line.startswith(b"RdcUsb")}
    assert all(trial[5][ids.index(name)][1] == line for name, line in lines.items())
    # The template's zero flags and empty lists leave their defaults in effect.
    assert set(codes(trial)) == {4, 5}
    assert trial[3] + len(trial[6]) == len(lines)
    log = image_log(trial, validate=True)
    if log is not None:
        assert "RdcUsbDosPointerSpeed = 100 (the file, line " in log

    for data, switches, value, source, offered in (
        (header + b"RdcUsbDosPointerSpeed=151", "", 150, 1, 151),
        (b"", "/SPEED:201", 200, 2, 0),
        (header + b"RdcUsbDosPointerSpeed=400", "/SPEED:200", 200, 2, 400),
    ):
        trial = run(data, switches)
        entry = row(trial, "DosPointerSpeed")
        assert (entry[0], entry[2], entry[4]) == (value, source, offered)
        log = image_log(trial)
        if log is not None:
            assert "RdcUsbDosPointerSpeed = %d (%s" % (value, "the file" if source == 1 else "the switch") in log
            if source == 2 and offered:
                assert "the file's value 400 is overridden" in log

    trial = run(header + b"RdcUsbOhciOutPackets=2\nRdcUsbTestEject=1\nRdcUsbTestSyncFail=9", "/Q")
    assert trial[3] == (3 if test_build else 0)
    assert codes(trial) == ([] if test_build else [12, 12, 12])
    log = image_log(trial)
    if log is not None:
        if test_build:
            for name, value in (("OhciOutPackets", 2), ("TestEject", 1), ("TestSyncFail", 9)):
                assert "RdcUsb%s = %d (the file" % (name, value) in log
        else:
            assert log.count("is only read by a test build, ignored") == 3

    for name, offered, want in (("DosPoolKB", 4099, 4096), ("DosXferPoolKB", 259, 256)):
        data = header + ("RdcUsb%s=%d" % (name, offered)).encode("ascii")
        trial = run(data)
        assert row(trial, name)[0] == want and row(trial, name)[4] == offered
        trial = run(data, pool_limit=5008)
        assert trial[10] == ([5264, 5008] if name == "DosPoolKB" else [5136, 5008])
        assert trial[11] == [0x0C] and not trial[0].cf
        assert row(trial, name) == (0, 2, 4, 0, offered)
        assert trial[3] == 0 and 13 in codes(trial)
        log = image_log(trial)
        if log is not None:
            assert "the file's pool does not fit, the default used" in log
    trial = run(header + b"RdcUsbDosPoolKB=4096", "/Q", check_window=True, mapped_kb=4200)
    assert codes(trial) == [13] and row(trial, "DosPoolKB") == (0, 2, 4, 0, 4096)
    trial = run(header + b"RdcUsbDosXferPoolKB=256", pool_limit=8192, mapped_kb=4200)
    assert trial[10] == [8176] and codes(trial) == [13] and not trial[0].cf
    trial = run(header + b"RdcUsbDosPoolKB=4096", pool_limit=8192, lock_fail=True)
    assert trial[10] == [5264, 5008] and trial[11] == [0x0C, 0x0A, 0x0C]
    trial = run(header + b"RdcUsbDosPoolKB=4096", "/POOL:4096", pool_limit=5008)
    assert trial[10] == [5264, 5136] and trial[0].cf and 13 not in codes(trial)

    tail = b"RdcUsbDosNoKbc=1"
    prefix = header + b"#" + b"x" * 254 + b"\n"
    body = prefix + (b"#" + b"x" * 254 + b"\n") * ((65536 - len(prefix)) // 256)
    body += b"\n" * (65536 - len(body) - len(tail)) + tail
    trial = run(body + b"\n" + b" " * 1024, "/Q")
    assert len(body) == 65536 and trial[2] == 1 and codes(trial) == [8]
    assert not row(trial, "DosNoKbc")[3]
    trial = run(body, "/Q")
    assert trial[2] == 0 and row(trial, "DosNoKbc")[3]

    bad = header + b"RdcUsbDosWinVxd=0x20\nRdcUsbDosRtc=5\nRdcUsbDosWin=1\n"
    trial = run(bad)
    assert codes(trial) == [10, 10, 10] and trial[0].rd(DS, sy["ho_switches"], 8) == 0
    assert codes(run(header + b"RdcUsbDosWinVxd=malformed")) == [10]
    trial = run(header + b"RdcUsbDosWin=1\nRdcUsbDosWinVxd=31", linear=0xD0000)
    assert codes(trial) == [10] and trial[0].rd(DS, sy["ho_switches"], 8) == 0
    for level, suffix in ((0, ""), (2, ""), (4, ""), (4, "/D")):
        trial = run(header + ("RdcUsbDebugLevel=%d\nRdcUsbHubMultiTt=1" % level).encode("ascii"), suffix)
        assert row(trial, "DebugLevel")[0] == (3 if suffix else level)
        image_log(trial, validate=True, alter="debug" if suffix else None)
    trial = run(header + b"RdcUsbDosWin=1", "/WINVXD:31")
    assert not codes(trial) and trial[0].rd(DS, sy["ho_switches"], 8) == 1
    trial = run(header + b"RdcUsbDosNoVxd=1", "/WIN /WINVXD:31")
    assert codes(trial) == [10] and trial[0].rd(DS, sy["ho_switches"], 8) == 1
    trial = run(bad, "/Q")
    assert codes(trial) == [10, 10, 10] and not trial[7]
    trial = run(bad, "-noini")
    assert trial[1] == 0 and not trial[8] and not codes(trial), "NOINI must skip file I/O and diagnostics"

    locations = b",".join([b"0:0.0"] * 16)
    trial = run(header + b"RdcUsbDosControllers=" + locations +
                b"\nRdcUsbDosSkipControllers=" + locations + b",0:0.0")
    assert row(trial, "DosControllers")[3] and codes(trial) == [3]
    trial = run(header + b"RdcUsbStorageMaxTransferKB=0x100000000")
    assert codes(trial) == [3]
    for n in (64, 65, 70):
        trial = run(header + b"UnknownSettingName=19\nRdcUsbAmdSmbusRev=3\n"
                    b"RdcUsbDosPointerSpeed=900\n" + b"Unknown=1\n" * (n - 3), "/Q")
        assert trial[4] == n and len(trial[6]) == 64 and not trial[7]
        assert trial[6][0][4:] == (19, b"UnknownSettingNa")
        log = image_log(trial)
        if log is not None:
            assert "64 shown, %d omitted" % (n - 64) in log
            assert "UnknownSettingNa is not a setting, ignored" in log
            assert "RdcUsbAmdSmbusRe is answered by the driver, ignored" in log
            assert "RdcUsbDosPointerSpeed=900 is outside 25 to 400, 400 used" in log
            assert ("more diagnostics not shown" in log) == (n > 64)
            if n > 64:
                assert "%d more diagnostics not shown" % (n - 64) in log

    trial = run(header + b"RdcUsbDosPoolKB=4096\n" + b"Unknown=1\n" * 64, "/Q",
                pool_limit=5008)
    assert trial[4] == 65 and len(trial[6]) == 64 and codes(trial).count(13) == 1
    log = image_log(trial)
    if log is not None:
        assert "1 more diagnostics not shown" in log and "the file's pool does not fit" in log

    # every key the shipped file has set, the switches of the settings at once, and a line far
    # past the longest the parser takes: refused with its own line's number, the key after it
    # read
    switches = ("/NOHID /NOMSC /NOKBC /NOXHCI /NOEHCI /NOOHCI /NOUHCI /NOROUTE /COM1 /V /D /S /NOTB /NOTBPCIE "
                "/NOTBUSB /PCIHP /SPEED:400 /XHCITO:60000 /NORTCCHK /MULTITT /NOSER /COM:8 /XPALIGN:2 "
                "/XDBREAD:2 /RTC /IRQ /R:16 /POOL:3840 /XFERPOOL:256 /HC:0:3.0 /NOHC:0:4.0")
    long_line = b"RdcUsbDosPointerSpeed=" + b"1" * 5000 + b"\n"
    at = len(active.splitlines()) + 1
    trial = run(active + long_line + b"RdcUsbDosReserveDrives=7\n", switches)
    # the switches win; the key after the long line is read, at its own line's number
    drives = row(trial, "DosReserveDrives")
    assert drives[:3] == (16, at + 1, 2) and drives[4] == 7, drives
    assert row(trial, "DosPointerSpeed")[0] == 400
    assert b"RDCUSBD.INI line %d: line is longer than 255 characters, ignored\r\n" % at in trial[7], trial[7]
    trial = run(header + b"Unknown=1\n" * 64 + b"\n" * 65536, "/Q")
    assert trial[4] == 65 and len(trial[6]) == 64 and codes(trial)[-1] == 8

    for fault, status in (("missing", 1), ("open", 3), ("read", 3), ("close", 3)):
        trial = run(header + b"RdcUsbDosNoHid=1\n", "/SPEED:140", fault=fault)
        assert trial[1] == status and not trial[3] and not row(trial, "DosNoHid")[3]
        assert row(trial, "DosPointerSpeed")[2:4] == (2, 0)
        assert trial[8][-1] == ("close" if fault in ("read", "close") else b"C:\\RDCU\\RDCUSBD.INI")
    for driver, path in ((r"D:DIR\RDCUDOS.SYS", rb"D:\USB\DIR\RDCUSBD.INI"),
                         ("RDCUDOS.SYS", rb"C:\USB\RDCUSBD.INI"),
                         (r"\\SERVER\SHARE\RDCUDOS.SYS", rb"\\SERVER\SHARE\RDCUSBD.INI")):
        assert run(driver=driver)[8][0] == path
    trial = run(driver=r"D:DIR\RDCUDOS.SYS", fault="cwd")
    assert trial[8][0] == rb"D:DIR\RDCUSBD.INI"
    cpu = trial[0]
    result_path, = struct.unpack_from("<I", cpu.mem, 0x42000 + 16)
    assert result_path == BASE * 16 + sy["ini_path"], "relative path must survive the mixer read"
    return count


def serial_options(nasm, work, contract, settings_count, parsers, bridges=None, setup_fixtures=None):
    """Run INIT and vector restoration from the assembled shell at their real offsets."""
    root = Path(DOS).parents[1]
    dest = Path(work, "serial")
    dest.mkdir(exist_ok=True)
    subprocess.run([sys.executable, "-I", "-B", str(root / "scripts/rdcu-package.py"),
                    "--out", str(dest)], check=True)
    package = runpy.run_path(str(root / "scripts/rdcu-package.py"))
    identity = (package["package_bytes"]((dest / "rdcupin.inc").read_bytes())
                + package["package_bytes"]((dest / "rdcupkg.h").read_bytes()))
    shell = Path(DOS, "rdcudos.asm").read_text(encoding="ascii")
    init = Path(DOS, "rdcuinit.inc").read_text(encoding="ascii")
    resident = Path(DOS, "rdcures.inc").read_text(encoding="ascii")
    cases = [
        ("", (), (1, 2)),
        ("", (0x3F8,), (2, 3)),
        ("", (0x3F8, 0x2F8, 0x3E8, 0x2E8), (5, 6)),
        ("/IRQ", (), (1, 2)),
        ("/NOSER", (), ()),
        ("/NOSER /IRQ", (), ()),
        ("/NOSER /WIN", (), ()),
        ("/NOSER /IRQ /WIN", (), ()),
        ("/WIN", (), ()),
        ("/WIN /IRQ", (), ()),
        ("/POLL", (), (1, 2)),
        ("/POLL", (0x3F8,), (2, 3)),
        ("/NOSER /POLL", (), ()),
        ("/IRQ /POLL", (), (1, 2)),
        ("/POLL /IRQ", (0x3F8,), (2, 3)),
        ("/COM:1", (0x3F8,), (2, 3)),
        ("/com:8", (), (8, 9)),
        ("/COM:8 /IRQ", (), (8, 9)),
        ("/COM:8 /WIN", (), ()),
        ("/COM:8 /NOSER", (), ()),
        ("/COM:0", (), (1, 2)),
        ("/COM:9", (), (1, 2)),
        ("/COM:23", (), (1, 2)),
        ("/COM:", (), (1, 2)),
        ("/COM:3X", (), (1, 2)),
        ("/NOSERX", (), (1, 2)),
        ("/COM:6X /COM: /COM1 /NOKBC", (), (1, 2)),
        ("/COM:8 /COM:3X /COM1 /NOKBC", (), (8, 9)),
        ("/NOSERXYZ /NOSE /COM1 /NOKBC", (), (1, 2)),
        ("/NOSERXYZ /NOSERX /COM1 /NOKBC", (), (1, 2)),
        ("/COM1 /COM:3", (), (3, 4)),
        ("/Q", (), (1, 2)),
        ("/Q /NOSER", (), ()),
        ("/NOSND /NOCAM", (), (1, 2)),
        ("/nosnd /NOXFER /NOBT", (), (1, 2)),
        ("/NOSNDX /NOCA /NOBTT", (), (1, 2)),
    ]

    def check(folder, source, init_source, res_source, api, init_failure=False, ini_only=False,
              test_build=False, bridge=None, asm_error=None):
        folder.mkdir(exist_ok=True)
        for name, data in (("rdcudos.asm", source), ("rdcuinit.inc", init_source),
                           ("rdcures.inc", res_source)):
            (folder / name).write_text(data, encoding="ascii")
        binary, symbols = folder / "shell.sys", folder / "shell.map"
        assembly = subprocess.run([nasm, "-f", "bin", "-I%s/" % folder, "-I%s/" % DOS,
                                   "-I%s/" % (root / "src/include"), "-I%s/" % dest,
                        "-DRDCU_CONTRACT=%#x" % contract, f"-DRDHO_CORE_SETTING_COUNT={settings_count}",
                        "-DRDCU_API_V09=%d" % api,
                        *(["-DRDCU_TEST_INITFAIL"] if init_failure else []),
                        *(["-DRDCU_TEST_BUILD"] if test_build else []),
                        "--before", "[map symbols %s]" % symbols,
                        "-o", str(binary), str(folder / "rdcudos.asm")],
                                  check=asm_error is None, stderr=subprocess.PIPE if asm_error else None)
        if asm_error:
            assert assembly.returncode and asm_error in assembly.stderr, assembly.stderr
            return
        image = binary.read_bytes()
        sy = {}
        for addr, name in re.findall(r"^\s*[0-9A-F]+\s+([0-9A-F]+)\s+(\S+)$",
                                     symbols.read_text(encoding="ascii"), re.M):
            sy[name] = int(addr, 16)
        if ini_only:
            with subprocess.Popen([parsers[test_build]], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
                try:
                    return check_ini(image, sy, folder, contract, process, test_build, bridge, setup_fixtures, api)
                finally:
                    process.stdin.close()
                    assert process.wait() == 0
        assert sy["old14"] + 4 <= sy["ser_part"], "INT 14h's saved vector must stay resident"
        # Feed a valid header and one with the old layout through load_core.
        # Stop at the entry-table copy, before XMS work, if the header was accepted.
        for mark, mismatch in ((0x32504452, None), (0x4D504452, None),
                               (0x32504452, 0), (0x32504452, 39), (0x32504452, 71)):
            cpu = rm386.CPU()
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            cpu.put(SP, 16, 0x800)
            cpu.mem[BASE * 16:BASE * 16 + len(image)] = image
            words = [0x49434452, 0x80004000, 0x80004100, 0x80004300,
                     0x80004080, 0x80004090, 0x800040A0, 0x800040B0,
                     0x80004200, 4, 0x80004100, contract, 0x4D440006, mark]
            header = bytearray(b"".join(w.to_bytes(4, "little") for w in words) + identity)
            if mismatch is not None:
                header[56 + mismatch] ^= 1
            dos_ops, messages = [], []

            def image_file(m):
                ah = m.get(AX, 16) >> 8
                dos_ops.append(ah)
                m.cf = 0
                if ah == 0x3D:
                    m.put(AX, 16, 5)
                elif ah == 0x3F:
                    # the header and the list of left-out ranges after it (record 0055, 6)
                    assert m.get(BX, 16) == 5 and m.get(CX, 16) == 528
                    start = m.lin(DS, m.get(DX, 16))
                    m.mem[start:start + 528] = header + bytes(528 - len(header))
                    m.put(AX, 16, 528)
                else:
                    assert ah == 0x3E and m.get(BX, 16) == 5

            cpu.ints[0x21] = image_file
            cpu.calls[(BASE, sy["print"])] = lambda m: messages.append(m.get(DX, 16))
            cpu.stops[(BASE, sy["load_core.cf"])] = "accepted header"
            cpu.stops[(BASE, 0xFFFE)] = "returned"
            cpu.ip = sy["load_core"]
            cpu.push(0xFFFE, 16)
            try:
                cpu.run()
            except rm386.Stop as e:
                if mark == 0x32504452 and mismatch is None:
                    assert str(e) == "accepted header" and not messages, "current image mark refused"
                else:
                    reason = "same-contract mixed image accepted" if mismatch is not None else "old image mark accepted"
                    assert str(e) == "returned" and cpu.cf, reason
                    assert dos_ops == [0x3D, 0x3F, 0x3E], "refused image file left open"
                    message = "msg_badfile" if mismatch is not None else "msg_pver1"
                    assert messages == [sy[message]], "wrong image diagnostic"

        if init_failure:
            return

        for switches, bios, ports, failed, later in (
                [(s, b, n, False, False) for s, b, n in cases] +
                [("", (), (1, 2), True, False), ("", (), (1, 2), False, True)]):
            c = rm386.CPU()
            c.s = [BASE, BASE, SSEG, BASE, 0, 0]
            c.put(SP, 16, 0x800)
            c.mem[BASE * 16:BASE * 16 + len(image)] = image
            # The existing /WIN policy requires an enhanced-mode image selection.
            selector = " /WINVXD:31" if "/WIN" in switches else ""
            cmd = (r"C:\RDCU\RDCUDOS.SYS " + switches + selector + "\r").encode("ascii")
            c.mem[0x500:0x500 + len(cmd)] = cmd
            c.mem[0x400:0x408] = b"".join(n.to_bytes(2, "little") for n in bios).ljust(8, b"\0")
            c.mem[0x410:0x412] = b"\xA5\x5A"
            bda = c.mem[0x400:0x412]
            vectors = {n: 0xF0000000 + 4 * n for n in (8, 9, 0x13, 0x14, 0x15, 0x16, 0x19, 0x28, 0x33, 0x74)}
            for n, value in vectors.items():
                c.mem[4 * n:4 * n + 4] = value.to_bytes(4, "little")
            Suite.wr32(c, sy["cmdline"], 0x500)
            Suite.wr32(c, sy["drv_lin"], BASE * 16)
            Suite.wr32(c, sy["reqptr"], SSEG << 16 | 0x1000)
            hooks, output, restored, restart_log = [], [], [], []
            seen = {}

            def dos_call(cpu):
                ax = cpu.get(AX, 16)
                ah, n = ax >> 8, ax & 255
                if ax == 0x3D00:
                    cpu.put(AX, 16, 2)
                    cpu.cf = 1
                elif ah == 0x35:
                    v = int.from_bytes(cpu.mem[4*n:4*n+4], "little")
                    cpu.put(BX, 16, v & 0xFFFF)
                    cpu.s[ES] = v >> 16
                elif ah == 0x25:
                    v = cpu.s[DS] << 16 | cpu.get(DX, 16)
                    cpu.mem[4*n:4*n+4] = v.to_bytes(4, "little")
                    hooks.append(n)
                else:
                    assert ax == 0x3305, "unexpected DOS call %04X" % ax

            def capture(cpu):
                assert load_steps == ["load_core", "setup_pm", "rdcu_sett_load"]
                assert stream_events == [0, 3, 4]
                assert not hooks or hooks == [8], "INT 14h must follow the boot loop"
                assert cpu.get(AX, 32) == 0, "wrong image INIT selector"
                assert cpu.get(BX, 32) == BASE * 16 + sy["params"], "wrong INIT parameter address"
                for name in ("p_ser_area_lin", "p_req_ser_lin", "p_params_magic", "p_opts", "p_own"):
                    seen[name] = Suite.rd32(cpu, sy[name])
                seen["ports"] = tuple(Suite.rd8(cpu, sy["ser_area"] + 16 + 64 * i) for i in range(2))
                seen["first"] = Suite.rd8(cpu, sy["ser_area"] + 6)
                seen["hooked"] = tuple(hooks)

            def print_text(cpu):
                start = BASE * 16 + cpu.get(DX, 16)
                end = cpu.mem.index(ord("$"), start)
                output.append(cpu.mem[start:end].decode("ascii"))

            def report(cpu):
                assert tuple(hooks) == seen["hooked"], "hook installed before the boot loop"
                cpu.cf = int(failed)

            def xms_umb(cpu):
                assert cpu.get(AX, 16) >> 8 == 0x10, "unexpected XMS call"
                cpu.put(AX, 16, 1)
                cpu.put(BX, 16, 0xD000)

            # INIT has already found XMS. Give the bridge a UMB so the
            # resident-end checks still measure the serial and IRQ layout.
            Suite.wr32(c, sy["xmsentry"], 0x50000000)
            c.mem[0x50000:0x50003] = bytes((0xCD, 0xF3, 0xCB))  # int F3h; retf
            c.ints[0xF3] = xms_umb

            def multiplex(cpu):
                # No sound bridge is installed, so the chain leaves AL alone.
                assert cpu.get(AX, 16) == 0xD400, "unexpected multiplex call"

            stream_events = []

            def image_call(cpu):
                assert load_steps == ["load_core", "setup_pm"], "mixer before late replay"
                assert Suite.rd32(cpu, sy["p_params_magic"]) == 0x53494452
                stream_events.append(Suite.rd8(cpu, sy["ini_io"]))
                cpu.put(AX, 32, 0)

            def no_call(cpu):
                pass

            c.ints.update({0x21: dos_call, 0x1A: lambda cpu: setattr(cpu, "cf", 1),
                           0x2F: multiplex})
            calls = dict.fromkeys(("load_core", "setup_pm", "rdcu_indos_init", "rdcu_sett_load",
                                   "rdcu_stk_fill", "rdcu_win_hook", "wcb_init", "e9_hex2", "e9_chr"), no_call)
            # record 0003, section 5: the check is kbcmodel.py's; here a controller is there
            calls["rdcu_kbc_gate"] = lambda cpu: setattr(cpu, "cf", 0)
            load_steps = []
            for name in ("load_core", "setup_pm", "rdcu_sett_load"):
                calls[name] = lambda cpu, entry=name: load_steps.append(entry)
            calls.update(callcore=image_call, rdcu_timed=capture, rdcu_report=report, print=print_text,
                         show_units=lambda cpu: output.append("<drives>"),
                         e9_str=lambda cpu: restart_log.append(cpu.get(SI, 16)),
                         rp_chr=lambda cpu: output.append(chr(cpu.get(AX, 8))))
            c.calls.update({(BASE, sy[name]): f for name, f in calls.items()})
            c.stops[(BASE, sy["rdcu_fail"])] = "failed INIT"
            c.stops[(BASE, 0xFFFE)] = "return"

            def run(name):
                c.ip = sy[name]
                c.push(0xFFFE, 16)
                if name == "do_init.realmode":
                    # Enter after the prologue with the stack init_ret expects.
                    c.push(BASE, 16)
                    c.push(BASE, 16)
                    for _ in range(8):
                        c.push(0, 32)
                try:
                    c.run()
                except rm386.Stop as e:
                    return str(e)
                raise AssertionError("no return from " + name)

            assert run("rdcu_ini_options") == "return"
            assert run("rdcu_ho_config") == "return" and not c.cf
            assert run("do_init.realmode") == ("failed INIT" if failed else "return")
            polled = "/POLL" in switches.split()
            want_end = ("ser_part" if "/WIN" in switches else
                        "resident_end" if not polled else "irq_part" if ports else "ser_part")
            assert bool(seen["p_own"] & 4) == (not polled), "wrong interrupt bit for " + switches
            assert seen["p_ser_area_lin"] == (BASE * 16 + sy["ser_area"] if ports else 0), "wrong serial area address"
            assert seen["p_req_ser_lin"] == (BASE * 16 + sy["req_ser"] if ports else 0), "wrong serial request address"
            if not failed:
                req = SSEG * 16 + 0x1000
                offset = int.from_bytes(c.mem[req + 0x0E:req + 0x10], "little")
                segment = int.from_bytes(c.mem[req + 0x10:req + 0x12], "little")
                assert offset == sy[want_end], "wrong DOS resident end offset for " + switches
                assert segment == BASE, "wrong DOS resident end segment for " + switches
            assert bool(seen["p_own"] & 0x20) == ("/NOSER" in switches.split()), "wrong /NOSER bit"
            for bit, name in ((0x40, "/NOSND"), (0x80, "/NOCAM"), (0x100, "/NOXFER"), (0x200, "/NOBT")):
                assert bool(seen["p_own"] & bit) == (name in switches.upper().split()), "wrong %s bit" % name
            assert seen["p_params_magic"] == 0x32504452, "wrong parameter mark"
            assert bool(seen["p_opts"] & 0x200) == ("/COM1" in switches.split()), "COM1 log switch changed"
            assert bool(seen["p_opts"] & 0x400) == ("/NOKBC" in switches.split()), "NOKBC switch dropped"
            assert seen["ports"] == (ports or (0, 0)), "COM numbers missing or wrong at image INIT"
            if ports:
                digits = re.findall(r"/COM:([1-8])(?: |$)", switches.upper())
                assert seen["first"] == (int(digits[0]) if digits else 1), "wrong first COM number"
            assert c.mem[0x400:0x412] == bda, "INIT changed the BIOS serial table"
            if ports and not failed:
                assert hooks[-2:] == [0x16, 0x14], "INT 14h must be the last hook"
            else:
                assert 0x14 not in hooks, "INT 14h hooked with ports off or on INIT failure"
            line = ""
            if ports and not failed and "/Q" not in switches:
                line = "RDCUDOS: USB serial ports as" + "".join(" COM%d" % n for n in ports) + "\r\n"
            shown = "".join(output)
            if line:
                assert shown.endswith("<drives>" + line), "wrong serial line or loading order: %r" % shown
            else:
                assert "USB serial ports" not in shown, "unexpected serial line"
            if failed:
                continue
            original_wr = c.wr

            def write_vector(seg, off, bits, value):
                at = c.s[seg] * 16 + off
                if bits == 32 and at < 0x400 and at // 4 in vectors:
                    restored.append(at // 4)
                original_wr(seg, off, bits, value)

            c.wr = write_vector
            if later:
                c.mem[0x50:0x54] = bytes.fromhex("AD DE 34 12")
            c.mem[0x413:0x415] = (1).to_bytes(2, "little")
            assert run("rdcu_rst_unhook") == "return"
            if ports and not later:
                assert 0x14 in restored, "INT 14h not restored"
            else:
                assert 0x14 not in restored, "restart overwrote a foreign INT 14h"
            assert restart_log.count(sy["e9_rs6"]) >= len(restored), "a pointer put back without its line: %d of %d" % (
                restart_log.count(sy["e9_rs6"]), len(restored))
            want = 0x1234DEAD if later else vectors[0x14]
            assert int.from_bytes(c.mem[0x50:0x54], "little") == want, "wrong INT 14h after restart"

    def replace(text, old, new):
        assert text.count(old) == 1, old
        return text.replace(old, new)

    store_old = next(l for l in shell.splitlines(keepends=True) if l.startswith("old14 "))
    setup = next(l for l in init.splitlines(keepends=True) if l.startswith("        call ser_setup"))
    copies = [
        ("NOSER hooks", replace(shell, "        jnz init_block\n", ""), init, resident),
        ("NOSER gives an area", shell, replace(init, "        test byte [p_own], SW_NOSER\n        jnz .noser\n", ""), resident),
        ("NOSER cuts off IRQ", shell, replace(init, ".noser: mov word [res_end], ser_part", ".noser: mov word [res_end], ser_part\n        jmp .noirq"), resident),
        ("COM not read", replace(shell, "        mov [ser_first], al\n", ""), init, resident),
        ("COM setup after image INIT", replace(shell, "        call rdcu_report", setup + "        call rdcu_report"),
         replace(init, setup, ""), resident),
        ("INT 14h never restored", shell, init, replace(resident, "                dw int14 + 8000h, old14\n", "")),
        ("saved INT 14h discarded", replace(replace(shell, store_old, ""), "ser_part:\n", "ser_part:\n" + store_old), init, resident),
    ]
    copies += [
        ("wrong INIT selector", replace(shell, "        mov eax, RDCU_E_INIT\n",
                                        "        mov eax, RDCU_E_TIMER\n"), init, resident),
        ("wrong DOS resident end offset", replace(shell, "        mov [es:bx+0Eh], ax\n",
                                                  "        mov word [es:bx+0Eh], resident_end\n"), init, resident),
        ("wrong DOS resident end segment", replace(shell, "        mov [es:bx+10h], cs\n        mov word [es:bx+12h]",
                                                   "        mov [es:bx+10h], ss\n        mov word [es:bx+12h]"), init, resident),
        ("same-contract mixed image allowed", shell,
         replace(init, "        jne .mismatch\n", ""), resident),
        ("mixer before late replay", replace(shell,
         "        call rdcu_ini_late\n        mov eax, [hole_bits]            ; the image is told what is not there\n"
         "        or [p_own], eax\n        call rdcu_params\n        call rdcu_sett_load",
         "        call rdcu_sett_load\n        call rdcu_ini_late\n        mov eax, [hole_bits]\n"
         "        or [p_own], eax\n        call rdcu_params ;"), init, resident),
        ("old image mark allowed", shell,
         replace(init, "        cmp eax, RDCU_PARAMS_MAGIC\n        jne .pver\n", ""), resident),
    ]
    if not setup_fixtures:
        unkeyed = replace(shell, "ini_flag OPT_NOHID, NOHID", "ini_flag OPT_NOHID, NEWFLAG")
        check(dest / "ini-unkeyed-flag", unkeyed, init, resident, 1,
              asm_error=b"flag switch NEWFLAG has no INI key")
        print("initmodel INI: unkeyed flag rejected by the assembler")
    ini_count = check(dest / "ini", shell, init, resident, 1, ini_only=True,
                      bridge=bridges[0] if bridges else None)
    if setup_fixtures:
        print("initmodel: %d Setup-to-INIT cases passed" % ini_count)
        return 0
    ini_count += check(dest / "ini-old", shell, init, resident, 0, ini_only=True)
    ini_count += check(dest / "ini-test", shell, init, resident, 1, ini_only=True,
                       test_build=True, bridge=bridges[1] if bridges else None)
    ini_changes = [
        ("ignores the skip switch", "cmp byte [ini_skip], 0\n        jne .done", "cmp byte [ini_skip], 0",
         "NOINI must skip file I/O and diagnostics"),
        ("reads a pass-1 key without its prefix", "        cmp al, ah\n        jne .unknown\n        loop .prefix",
         "        cmp al, ah\n        loop .prefix", "a pass-1 key needs the RdcUsb prefix and section"),
        ("reads the prefix in one case only", "        or ax, 2020h\n        cmp al, ah\n        jne .unknown",
         "        cmp al, ah\n        jne .unknown", "a pass-1 key is read in any case"),
        ("forgets the partial line", ".read:  mov bx, [ini_handle]",
         ".read:  mov word [ini_chars], 0\n        mov bx, [ini_handle]",
         "a split line must reach the switch parser"),

    ]
    # An altered INIT may outgrow the room INT 14h's code backup needs beside the INI
    # workspace: the shipping image leaves it little. The unaltered shell's copies
    # above keep that assertion; these cases read the parser alone.
    roomless = replace(shell, "        times -((mbrbuf - ini_workspace_end < S14_CODE_BYTES) & 1) db 0\n", "")
    for i, (name, old, new, expected) in enumerate(ini_changes):
        mutated = replace(init, old, new)
        try:
            check(dest / ("ini-copy-%d" % i), roomless, mutated, resident, 1, ini_only=True)
        except AssertionError as error:
            if str(error) != expected:
                raise
            print("initmodel INI: %s rejected" % name)
        else:
            raise AssertionError("INI altered copy passed: " + name)
    speed = "        cmp byte [ini_pass], 2\n        jne .o\n        push si"
    try:
        check(dest / "ini-wrong-owner", replace(shell, speed, speed.replace("], 2", "], 1")),
              init, resident, 1, ini_only=True)
    except AssertionError as error:
        assert str(error) == "a split line must reach the switch parser", str(error)
    else:
        raise AssertionError("pointer switch used in the wrong pass")
    print("initmodel INI: %d cases, %d altered copies rejected" % (ini_count, len(ini_changes) + 1))
    failed = 0
    for api in (0, 1):
        check(dest / ("original-%d" % api), shell, init, resident, api)
        check(dest / ("failure-%d" % api), shell, init, resident, api, init_failure=True)
        for i, (name, *sources_) in enumerate(copies):
            try:
                check(dest / ("copy-%d-%02d" % (api, i)), *sources_, api)
            except AssertionError as e:
                if name == "same-contract mixed image allowed":
                    assert str(e) == "same-contract mixed image accepted", str(e)
                if name == "mixer before late replay":
                    assert str(e) == name, str(e)
                print("initmodel serial API 0.%d: %s rejected by %s" % (8 + api, name, e))
            else:
                print("FAIL an altered serial copy passed: " + name)
                failed += 1
    print("initmodel serial: %d cases per API layout, %d/%d altered copies rejected" %
          (len(cases) + 4, 2 * len(copies) - failed, 2 * len(copies)))
    return failed


def image_pool_flags(nasm, work):
    from pathlib import Path

    source = (Path(DOS) / "rdcuinit.inc").read_text(encoding="ascii")
    start = source.index("        xor eax, eax\n        cmp byte [vcpi_ok]")
    end = source.index("        ; the second milestone", start)
    params = source[start:end]
    header = """bits 16
        cpu 386
        call params
        hlt
        dw vcpi_ok, have_tsc, xfer_reserved, p_flags
vcpi_ok db 0
have_tsc db 0
xfer_reserved dd 0
p_flags dd 0
params:
"""
    from struct import unpack_from, pack_into

    def run(block, enabled, name):
        binary = assemble("%%define RDCU_API_V09 %d\n" % enabled + header + block + "        ret\n",
                          nasm, work, name)
        vcpi, tsc, reserved, flags = unpack_from("<4H", binary, 4)
        wrong = 0
        for pages in (0, 32, 64):
            for low in range(4):
                cpu = rm386.CPU()
                cpu.put(SP, 16, 0x1000)
                cpu.mem[:len(binary)] = binary
                cpu.mem[vcpi] = low & 1
                cpu.mem[tsc] = low >> 1
                pack_into("<I", cpu.mem, reserved, pages * 4096)
                try:
                    cpu.run()
                except rm386.Halt:
                    pass
                expected = low | ((pages if enabled else 0) << 16)
                wrong += unpack_from("<I", cpu.mem, flags)[0] != expected
        return wrong

    counts = (run(params, 0, "pool-flags-off"), run(params, 1, "pool-flags-on"))
    copies = (("or eax, edx", "mov eax, edx"), ("or eax, edx", "or eax, 0"), ("shl edx, 4", "shl edx, 3"))
    missed = 0
    for i, (old, new) in enumerate(copies):
        assert params.count(old) == 1
        missed += not run(params.replace(old, new), 1, "pool-flags-altered-%d" % i)
    print("initmodel: 24 image parameter checks, %d failures, %d altered copies missed" % (sum(counts), missed))
    return sum(counts) + missed


def handover_options(nasm, work, jobs, contract, settings_count, settings_version):
    from pathlib import Path

    dos = Path(DOS)
    shell = (dos / "rdcudos.asm").read_text(encoding="ascii").splitlines()
    init = (dos / "rdcuinit.inc").read_text(encoding="ascii").splitlines()
    resident = (dos / "rdcures.inc").read_text(encoding="ascii").splitlines()
    win = (dos / "rdcuwin.inc").read_text(encoding="ascii").splitlines()
    mirror = (dos.parent / "include/rdcuho.inc").read_text(encoding="ascii")
    # the offer's sizes and version as the header gives them (check-handover.py holds the include to it)
    header = (dos.parent / "include/rdcuho.h").read_text(encoding="ascii")

    def defined(name, pattern=r"(\d+)"):
        return int(re.search(rf"^#define {name}\s+{pattern}", header, re.M)[1])

    offer_size, offer_version = defined("RDHO_SIZE"), defined("RDHO_VERSION")
    tables_size = defined("RDHO_TABLES_SIZE", r"\((\d+) \+ 12 \*") + 12 * (settings_count - 8)
    result_offset = 88
    settings_stamp = (settings_count << 16) | settings_version
    actions = dict(re.findall(r"^#define (RDCU_TA_\w+)\s+(\d+)u\b",
                              (dos / "rdcutest.h").read_text(encoding="ascii"), re.M))
    serial = re.search(r"^RDCU_TA_SER\s+equ\s+(\d+)\b",
                       (dos / "rdcui14.inc").read_text(encoding="ascii"), re.M)[1]
    snapshot = actions["RDCU_TA_HO_SNAPSHOT"]
    classify = actions["RDCU_TA_HO_CLASSIFY"]
    media = actions["RDCU_TA_HO_MEDIA"]
    proof = actions["RDCU_TA_HO_DMA"]
    notice = actions["RDCU_TA_HO_NOTICE"]
    declined = actions["RDCU_TA_HO_DECLINED"]
    memory = actions["RDCU_TA_HO_MEMORY"]
    assert snapshot != serial, "snapshot action collides with the INT 14h reservation"
    assert actions.get("RDCU_TA_SER") == serial, "INT 14h reservation missing from rdcutest.h"
    assert len(set(actions.values())) == len(actions), "duplicate DOS timer action"
    results = dict(re.findall(r"^#define RDCU_TR_HO_(\w+)\s+(\d+)u\b",
                              (dos / "rdcutest.h").read_text(encoding="ascii"), re.M))
    assert len(set(results.values())) == len(results), "duplicate snapshot result"
    stub = f"""
bits 16
cpu 386
org 0
hlt
%define RDCU_API_V09 0
dw option_fixture_parse, init_policy, rdcu_int2f
dw command, ho_target, ho_switches, ho_sis, ho_path, ho_block, ho_sequence
dw ho_active, stops, takes, msg, msg_ho_conflict, msg_ho_selector, apm_late
dw ho_block + RDHO_HEADER.generation, ho_block + RDHO_HEADER.state
dw ho_result + RDHO_RESULT.generation, ho_result + RDHO_RESULT.phase
dw ho_result + RDHO_RESULT.v86_entry, ho_bootdl
dw flip_dx, veto, win_on, ho_on, usb_rtcon, rtc_let
dw ho_block + RDHO_HEADER.mouse, ho_block + RDHO_HEADER.mouse_size, mq_flags, RDHO_MOUSE_SIZE
dw ho_block + RDHO_HEADER.unit_count, snap_source, snap_result
dw ho_block + RDHO_HEADER.bios_count, core_rows + RDHO_TABLES.bios + RDHO_BIOS.capacity
dw ho_block + RDHO_HEADER.pci_count, ho_block + RDHO_HEADER.pci_mechanism
dw ho_block + RDHO_HEADER.last_bus, core_rows + RDHO_TABLES.pci
dw core_rows + RDHO_TABLES.pci + RDHO_PCI.bar + 4
dw core_rows + RDHO_TABLES.pci + RDHO_PCI.disposition, class_result, ho_pass
dw core_rows + RDHO_TABLES.settings + RDHO_SETTINGS.version
dw core_rows + RDHO_TABLES.settings + RDHO_SETTINGS.entries + RDHO_SETTING.value
dw ho_owed, stop_owed, i13disk, served_drive, media_result
dw p_own, controller_access, init_hooks, int08, hook_count, timer_polls, cds_calls
dw drv_lin, quiet, msg_ho_win_range, rdcu_int19, rst_on, rdcu_ho_loader_drive
dw block_request, req_dos, drains, packet, previous
dw ho_block + RDHO_BLOCK.resident_segment, ho_block + RDHO_BLOCK.resident_bytes, extent_init
dw ho_route, ho_block + RDHO_BLOCK.eligible, ho_block + RDHO_HEADER.switches
dw core_rows + RDHO_TABLES.units + RDHO_UNIT.key
dw strategy, interrupt, body_calls, reqptr, rq_onstk
dw ho_result + RDHO_RESULT.v86_entry, v86_callee, v86_seen, int13s
dw ho_dma_handle, ho_dma_locked, apm_noxms, xmsentry, gate_vcpi
dw ho_block + RDHO_BLOCK.dma_phys, ho_block + RDHO_BLOCK.dma_bytes
dw ho_dma_pending, ho_dma_busy, mx_id, in13_resets, ho_block + RDHO_BLOCK.tables_phys
dw rdcu_ho_idle
dw served, served_n, nest_left, nest_pkt, packet2
served times 16 dw 0
served_n dw 0
nest_left db 0
nest_pkt dw 0
in13_resets dw 0
apm_noxms db 0
xmsentry dd 0
gate_vcpi db 0
core_rows times {tables_size} db 0   ; the DOS core's tables, in extended memory
RDCU_E_TIMER equ 2
SW_WIN equ 8
SW_NOBT equ 200h
RDCU_TA_STOPRS equ 0
RDCU_TA_RSTFENCE equ 16
RDCU_TA_DOS equ 0
controller_access db 0
hook_count db 0
timer_polls db 0
cds_calls db 0
st_irq0 dd 0
st_unsafe dd 0
st_poll_from dw 0
old08 dw previous, 1000h
old19 dw 0, 1000h
reqptr dw packet, 1000h
times 3 dd 0
req_dos dd 0, 0
packet times 24 db 0
drains db 0
body_calls db 0
rq_onstk db 0
rq_ss dw 0
rq_sp dw 0
rq_stack times 256 db 0
rq_stack_top:
apm_stoparg db 0
msg_no386 equ 0
msg_units1 equ 0
msg_fail1 equ 0
msg_xbad equ 0
msg_initf equ 0
msg_notinst equ 0
msg_hver1 equ 0
msg_pver1 equ 0
msg_hbig1 equ 0
old13s dw 0
; the hold and the calls' count of record 0051, whose own model is bhmodel.py: no hold here
RDCU_HAND_AH equ 0F7h
RDCU_HAND_SIG equ 55434452h
bh_v13n dd 0
bh_check: clc
        ret
bh_answer: iret
bh_on db 0                      ; record 0051's hold: not made here (bhmodel.py)
bh_o13_back: ret                ; its ORIG13 put-back at INT 19h: bhmodel.py's
bh_start: ret                   ; and its restart of the machine there
irqs0:   ret                    ; the lines' stubs, not resident here (irq_kept 0)
IRQSTUB_BYTES equ 19
irq_blk times 2 db 0
IB_LINE equ 0
IL_OLD  equ 0
; the serial ports' area (record 0016): the resident part ends before it, as where DOS
; serves no serial port
SA_FLAGS equ 5                  ; rdcui14.inc's
SAF_NOSER equ 1
SAF_WIN equ 4
res_end dw 0
ser_area times 16 db 0
ser_area_end:
old09 dw 0
old74 dw 0
old15 dw 0
old33 dw 0
old13 dw 0
old28 dw 0
old16 dw 0
old14 dd 0
old70u dw 0
indos_ptr dd 0
usb_rtcwant db 0
st_fp_on db 0
m33_on db 0
CB_NBIOS equ 1
CORE_TA_HO_SNAPSHOT equ {snapshot}
CORE_TR_HO_SNAPSHOT equ {results['SNAPSHOT']}
CORE_TA_HO_CLASSIFY equ {classify}
CORE_TR_HO_CLASSIFIED equ {results['CLASSIFIED']}
CORE_TA_HO_MEDIA equ {media}
CORE_TR_HO_MEDIA_CLEAR equ {results['MEDIA_CLEAR']}
CORE_EXCLUDED equ 0                     ; dispositions, src/include/rdcuho.h
CORE_RELEASED equ 1
CORE_CANDIDATE equ 3
CORE_TR_HO_MEDIA_SERVED equ {results['MEDIA_SERVED']}
CORE_TA_HO_DMA equ {proof}
CORE_TA_HO_NOTICE equ {notice}
CORE_TA_HO_DECLINED equ {declined}
CORE_TA_HO_MEMORY equ {memory}
%define RDCU_PACKAGE_BYTES 1, 2, 3, 4
%define RDCU_CONTRACT {contract:#x}
%define RDHO_CORE_SETTING_COUNT {settings_count}
RDCU_MAXU equ 16
RDCU_HCSW_HC equ 1
RDCU_HCSW_NOHC equ 2
RDCU_MX_FIRST equ 0C0h
CB_SLOTREQ equ 0
cb db 82h, 0
fp_want db 0
rtc_cond db 0
hw_given dd 0
hw_hc db 0
hw_nohc db 0
rdcu_pool dd 0
pathbuf times 96 db 0
corename db 'RDCUCORE.BIN', 0
cmdline dw command, 1000h
command times 128 db 0
drv_lin dd 10000h
mx_id db 0
old2f dw previous, 1000h
win_on db 0
wcb_win db 0
usb_rtcon db 0
rtc_let db 0
rtc_left db 0
fp_mine db 0
fp_auto db 0
polls_on db 1
core_ok db 1
ho_on db 0
ho_pass db 0
stop_owed db 0
apm_late db 0
i13disk db 0
served_drive db 0FFh
media_result dd CORE_TR_HO_MEDIA_SERVED
flip_dx dw 0
veto dw 0
stops dw 0
takes dw 0
snap_source dd 0
snap_result dd CORE_TR_HO_SNAPSHOT
class_result dd CORE_TR_HO_CLASSIFIED
msg dw 0
e9_rtc3 db 0
previous:
        xor dx, [cs:flip_dx]
        or cx, [cs:veto]
        mov bx, 7654h
        push word 1234h
        pop es
        iret
rdcu_e9msg:
        mov [msg], dx
        ret
kq_drain:
        inc byte [cs:drains]
        ret
rdcu_req_run:                           ; the block is not claimed yet here
        cmp byte [cs:nest_left], 0
        je .serve
        dec byte [cs:nest_left]
        push dword [cs:reqptr]
        mov word [cs:reqptr], packet2
        call block_request
        pop dword [cs:reqptr]
.serve: mov ax, [cs:req_dos+4]
        push bx
        mov bx, [cs:served_n]
        mov [cs:served+bx], ax
        add word [cs:served_n], 2
        pop bx
        ret
devbusy db 0
packet2 times 24 db 0
apm_run:
        cmp si, rdcu_ho_back            ; rdcuback.inc: backmodel.py
        jne .notback
        ret
.notback:
        cmp si, apm_start_body
        je apm_start_body
        int 0F2h                        ; model the stop's route selection
        inc word [cs:stops]
        mov dword [cs:snap_source], 0
        push ax
        mov al, [cs:stop_owed]
        mov [cs:ho_owed], al
        pop ax
        cli
        ret
rdcu_timed:
        cmp eax, RDCU_E_TIMER
        jne .fail
        cmp bl, CORE_TA_HO_MEDIA
        je .media
        cmp bl, CORE_TA_HO_NOTICE
        je .notice
        cmp ebx, ((10000h + (ho_block - $$)) << 8) | CORE_TA_HO_CLASSIFY
        je .classify
        cmp ebx, ((10000h + (ho_block - $$)) << 8) | CORE_TA_HO_DECLINED
        je .declined
        cmp ebx, ((10000h + (ho_block - $$)) << 8) | CORE_TA_HO_MEMORY
        je .memory
        cmp ebx, ((10000h + (ho_block - $$)) << 8) | CORE_TA_HO_DMA
        je .proof
        cmp ebx, ((10000h + (ho_block - $$)) << 8) | CORE_TA_HO_SNAPSHOT
        jne .fail
        cmp byte [cs:ho_on], 0
        jne .fail
        mov eax, [cs:snap_result]
        cmp eax, CORE_TR_HO_SNAPSHOT
        jne .done
        mov eax, [cs:snap_source]
        mov dword [cs:core_rows + RDHO_TABLES.settings + RDHO_SETTINGS.version], {settings_stamp:#x}
        mov [cs:core_rows + RDHO_TABLES.settings + RDHO_SETTINGS.entries + RDHO_SETTING.value], eax
        mov [cs:core_rows + RDHO_TABLES.units + RDHO_UNIT.key], eax
        mov byte [cs:ho_block + RDHO_HEADER.unit_count], 1
        mov [cs:core_rows + RDHO_TABLES.bios + RDHO_BIOS.capacity + RDHO_U64.high], eax
        mov byte [cs:ho_block + RDHO_HEADER.bios_count], 1
        mov [cs:core_rows + RDHO_TABLES.pci + RDHO_PCI.bar + 4], eax
        mov byte [cs:core_rows + RDHO_TABLES.pci + RDHO_PCI.disposition], CORE_EXCLUDED
        mov word [cs:core_rows + RDHO_TABLES.pci + RDHO_PCI.bdf], 0x0201
        mov byte [cs:ho_block + RDHO_HEADER.pci_count], 1
        mov byte [cs:ho_block + RDHO_HEADER.pci_mechanism], 1
        mov byte [cs:ho_block + RDHO_HEADER.last_bus], 2
        mov eax, CORE_TR_HO_SNAPSHOT
.done:  ret
.media:
        pushf
        pop ax
        test ax, 0200h
        jnz .fail
        cmp byte [cs:ho_on], 0
        jne .fail
        mov eax, CORE_TR_HO_MEDIA_CLEAR
        push edx
        movzx edx, byte [cs:served_drive]
        shl edx, 8
        or edx, CORE_TA_HO_MEDIA
        cmp ebx, edx
        pop edx
        jne .done
        mov eax, [cs:media_result]
        ret
.classify:
        pushf
        pop ax
        test ax, 0200h
        jnz .fail
        cmp byte [cs:ho_on], 1
        jne .fail
        cmp byte [cs:ho_pass], 1
        jne .fail
        cmp byte [cs:ho_block + RDHO_HEADER.state], RDHO_REVOKED
        jne .fail
        cmp dword [cs:ho_block + RDHO_HEADER.generation], 0
        je .fail
        mov eax, [cs:class_result]
        cmp eax, CORE_TR_HO_CLASSIFIED
        jne .done
        mov word [cs:ho_block + RDHO_BLOCK.eligible], 1
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .candidate
        cmp word [cs:stops], 0
        je .fail
        cmp dword [cs:snap_source], 0
        jne .fail
        mov byte [cs:core_rows + RDHO_TABLES.pci + RDHO_PCI.disposition], CORE_RELEASED
        ret
.candidate:
        mov byte [cs:core_rows + RDHO_TABLES.pci + RDHO_PCI.disposition], CORE_CANDIDATE
        ret
.memory: int 0F8h                       ; the core weighs the free XMS
        ret
.declined:
        int 0F7h                        ; the core keeps what it says after Windows
        or eax, -1
        ret
.notice:
        cmp byte [cs:ho_on], 0
        je .words
        cmp byte [cs:ho_pass], 0
        jne .words
        or eax, -1                      ; the gate
        ret
.words: int 0F6h
        ret
.proof: cmp byte [cs:ho_on], 0
        jne .fail
        int 0F5h                        ; the core reads memory by its physical address
        ret
.fail:  xor eax, eax
        ret
apm_start_body:
        cmp dword [cs:ho_active], 0
        jne .unrevoked
        cmp byte [cs:ho_block + RDHO_HEADER.state], 0
        jne .unrevoked
        cmp dword [cs:ho_result + RDHO_RESULT.v86_entry], 0
        jne .unrevoked
        cmp dword [cs:ho_result + RDHO_RESULT.generation], 0
        jne .unrevoked
        inc word [cs:takes]
.unrevoked:
        ret
wcb_answer:                     ; no local bridge in the hand-over fixture
vm_adopt:                       ; a V86 monitor's hand-over: shellapi.py
w30x_xms:                       ; the XMS entry given to DOSX.EXE: shellapi.py
        jmp far [cs:old2f]
rdcu_mx:
        jmp far [cs:old2f]
RDCU_TA_STOP    equ 5
RDCU_TA_STOPWIN equ 31
rdcu_ho_back:                   ; rdcuback.inc: backmodel.py
        ret
rdcu_in13_reset:
        inc word [cs:in13_resets]       ; the exit's restart order is read against it
rdcu_rtc_stop:
rtc_settle:
rtc_yield:
rtc_snap:
usb_rtc_on:
rtc_took:
rtc_log:
apm_stop_body:
hcsw_copy:
rdcu_rtc_found:
rdcu_life_hook:
rdcu_rtc_quiet:
rdcu_rtc_end:
rdcu_tick_start:
e9_dec:
e9_hex2:
e9_chr:
chk2f:
        ret
rdcu_irq_shletgo:
rdcu_irq_shforce:
        clc
        ret
int09:
int74:
int15:
int33:
int13:
int28:
int14:
int16:
int70u:
        iret
rdcu_win_hook:
        mov al, 2Fh
        mov dx, rdcu_int2f
        jmp short model_ivt
rdcu_irq_hook:
hook:
        cmp al, 19h
        je model_ivt
        inc byte [cs:hook_count]
        ret
model_ivt:
        push es
        push word 0
        pop es
        movzx bx, al
        shl bx, 2
        mov [es:bx], dx
        mov [es:bx+2], cs
        pop es
        ret
apm_run15:
        jmp apm_run
e9_crlf db 13, 10, 0
cds_sync:
        inc byte [cs:cds_calls]
        ret
sd_service:
        ret
dos_safe:
        clc
        ret
do_poll:
        inc byte [cs:timer_polls]
        ret
e9_str: int 0F1h
        ret
"""
    parser = (cut(shell, "rdcu_driver_path:", "vcpi_detect:") +
              cut(shell, "parse_cmdline:", "ini_workspace_end:"))
    options = cut(init, "RDCU_POOL_MIN", "rdcu_hdr_check:")
    # rdcu_ho_config to the end of the include, without the end of the macro that places it early
    config = [line for line in cut(init + ["end_init"], "rdcu_ho_config:", "end_init") if line != "%endmacro"]
    int2f = cut(resident, "rdcu_int2f:", "; INT 2Fh 1606h in")
    give = cut(win, "RDCU_TA_HO_SNAPSHOT equ", "; INT 2Fh 1606h in")
    take = cut(win, "rdcu_ho_take:", "; Private offer")
    init_policy = ["init_policy:"] + cut(shell, "        call rdcu_ho_config", "        mov dx, msg_banner")
    init_policy += ["        inc byte [cs:controller_access]", "        clc", "init_fail: ret",
                    # record 0003, section 5: the check is kbcmodel.py's; here a controller is there
                    "rdcu_kbc_gate: clc", "        ret", "msg_nokbc db '$'"]
    hooks = ["init_hooks:"] + cut(shell, "        test byte [ho_switches], RDHO_SW_WIN", "        ; at least one unit")
    hooks += ["        ret"]
    timer = cut(shell, "int08:", "int28:") + ["a20_tick: clc", "a20_shut: ret"]
    restart = (cut(init, "rdcu_rst_hook:", "; Windows' start") +
               cut(resident, "irq_kept ", "rdcu_restart_watch:") +
               cut(resident, "rdcu_int19:", "; rdcu_gate's part") +
               cut(resident, "rst_tk ", "; The driver's interface"))
    request = (["block_request:", "        push ds", "        push es", "        pushad",
                "        les bx, [cs:reqptr]"] + cut(shell, ".blockreq:", "; ---") +
               cut(shell, "strategy:", ".body:") +
               NEST_BODY)
    # INIT gives Strategy and Interrupt their route word (init_fits; initfits.py checks that
    # it does); the routines here run after it
    asked = "cmp word [cs:old08], RDCU_ROUTE_DOS"
    assert sum(asked in line for line in request) == 2, "Strategy and Interrupt ask INIT's route word"
    request = [line.replace(asked, "cmp word [cs:ho_route], RDCU_ROUTE_DOS") for line in request]
    # The INT 13h entry up to its DOS service, and a V86 entry that records its call: the
    # selector, BX, ES and the INT frame's flags word, whose carry it sets as the VxD does.
    request += (cut((dos / "rdcui13.inc").read_text(encoding="ascii").splitlines(),
                    "int13s:", ".here:") +
                [".here:  mov word [cs:v86_seen], 0EEEEh", "        iret",
                 "v86_seen        dw 0, 0, 0, 0",
                 "v86_callee:", "        push bp", "        mov bp, sp", "        push ax",
                 "        mov ax, [bp+6]", "        mov [cs:v86_seen], ax",
                 "        mov [cs:v86_seen+2], bx", "        mov [cs:v86_seen+4], es",
                 "        cmp word [bp+6], RDCU_VDISK_BIOS", "        jne .ret",
                 "        mov ax, [bp+12]", "        mov [cs:v86_seen+6], ax", "        or word [bp+12], 1",
                 ".ret:   pop ax", "        pop bp", "        stc", "        retf"])
    print_code = cut(shell, "print:", "do_init:")
    mouse = cut(resident, "mq_flags ", "CBF_WHEEL4")
    transfer = win[next(i for i, line in enumerate(win) if line.startswith("ho_switches ")):]

    extent_init = (["extent_init:"] +
                   cut(shell, "        mov [ho_res_bytes], ax", "        mov [es:bx+0Eh], ax") +
                   ["        ret"])

    fixture_entries = [
        "option_fixture_parse: les si, [cmdline]", "call rdcu_driver_path",
        "push si", "mov byte [ini_pass], 1", "call parse_cmdline", "pop si",
        "push si", "call rdcu_switches", "pop si",
        "push si", "mov byte [ini_pass], 2", "call parse_cmdline", "pop si",
        "call rdcu_switches", "jmp rdcu_core_path",
    ]

    def exercise(transfers, configs, broadcasts, options_code, gives, takes_code, policy, hooks_code, timer_code, name, restart_code=restart, request_code=request, folder=work, transfer_case=None, trace=False):
        beside = []             # the 3.1 image lies beside the 3.0 one
        opened = []             # the files INIT opened to see that they are there
        closed = []             # and the handles it closed: one copy's own, the copies run side by side
        program = "\n".join([stub, mirror] + cut(shell, "OPT_VERBOSE", "SEL_CODE32") +
                            cut(shell, "p_mspeed", "p_api_lin") + option_fixture() + fixture_entries + parser + options_code +
                            configs + broadcasts + gives + takes_code + policy + hooks_code +
                            timer_code + mouse + transfers + restart_code + request_code + print_code + extent_init)
        defines = ("-DRDCU_TEST_TRANSFER",) if trace else ()
        binary = assemble(program, nasm, folder, name, defines)
        (parse, conf, broadcast, command, target, own, sis, path, block, seq,
         active, stops, takes, msg, conflict, selector, late, generation, state,
         echoed, phase, forward, boot_drive, flip, veto, running, gated, rtc, rtc_return,
         mouse_ptr, mouse_size, mouse_block, mouse_span, unit_count, snap_source, snap_result,
         bios_count, bios_capacity, pci_count, pci_mechanism, last_bus, pci_row, pci_bar1,
         disposition, class_result, gate_pass, settings_version, setting_value, owed, stop_owed,
         bios_boot_disk, served_drive, media_result, image_own, accessed, install_hooks, tick,
         hooks_called, polls_called, cds_called, driver_linear, quiet, range_error, restart_entry,
         restarting, loader_drive, block_request, req_dos, drains, packet, previous,
         extent_segment, extent_bytes, fill_extent, ho_route_at, eligible, offer_switches, unit_key,
         strategy, interrupt, body_calls, reqptr_at, rq_onstk,
         v86_entry, v86_callee, v86_seen, int13s,
         handle, locked, noxms, xmsentry, vcpi, dma, size, pending, busy, mux, in13_resets, tables_at, idle, served, served_n, nest_left, nest_pkt, packet2) = (
             int.from_bytes(binary[i:i + 2], "little") for i in range(1, 211, 2))

        def call(cpu, entry, interrupt=False):
            cpu.put(SP, 16, 0x0800)
            if interrupt:
                cpu.push(cpu.flags_word(), 16)
                cpu.push(BASE, 16)
            cpu.push(0, 16)
            cpu.ip = entry
            try:
                cpu.run()
            except rm386.Halt:
                if cpu.ip != 1:
                    raise

        diagnostics = []
        screen = []
        companions, looked = set(), []   # record 0054: the files DOS finds, and the names asked for
        extended = {}                   # the XMS block's memory, by physical address
        lock_error = [0]                # how far that is from what the lock answered

        def xms_move(machine):
            at = machine.s[DS] * 16 + machine.get(SI, 16)
            length, source, offset, segment, to, place = struct.unpack_from("<IHHHHI", machine.mem, at)
            assert length == 4 and not source and to == 0x5678, "XMS move from DOS memory to the block"
            assert place + 4 <= 1028 * 1024, "XMS move inside the block"
            from_at = segment * 16 + offset
            extended[0x230456 + lock_error[0] + place] = int.from_bytes(machine.mem[from_at:from_at + 4], "little")

        def core_proof(machine):
            """rdcu_ho_dma (rdcuapid.c), whose own model is ctmodel.c."""
            base, size_, first = get(machine, dma, 32), get(machine, size, 32), get(machine, tables_at, 32)
            good = (not base & 4095 and size_ == 1024 * 1024 and first - base < 4096 and
                    all(extended.get(base + page) == first + page for page in range(0, size_, 4096)))
            machine.put(AX, 32, int(results["DMA_PROVED"]) if good else 0)

        words = {"off": b"OFF", "on": b"", "waits": 0, "chosen": b""}
        asked, said = [], bytearray()   # the DOS core's characters, and the screen's

        def core_words(machine):
            """rdcu_ho_notice (rdcuapid.c), whose own model is ctmodel.c."""
            bx = machine.get(BX, 32)
            assert not bx & 0xFE00, "the notice's argument"
            asked.append(get(machine, takes))
            if words["waits"] and not bx >> 8:
                words["waits"] -= 1
                machine.put(AX, 32, 256)
                return
            index = bx >> 16
            if not index:
                words["chosen"] = words["off" if bx & 0x100 else "on"]
                machine.put(AX, 32, int(bool(words["chosen"])))
                return
            text = words["chosen"]
            assert index <= len(text) + 1, "characters asked for in order, to the end"
            machine.put(AX, 32, (text + b"\0")[index - 1])

        room = {"kb": (8000, 9000), "enough": True, "asked": 0}     # the free XMS, and the core's word on it

        def core_memory(machine):
            """rdcu_ho_memory (rdcuapid.c), whose own model is ctmodel.c."""
            room["asked"] += 1
            assert get(machine, tables_at, 32) == room["kb"][1] << 16 | room["kb"][0], "the free XMS the core weighs"
            assert not get(machine, handle) and not get(machine, gated, 8), "weighed before anything is reserved or stopped"
            machine.put(AX, 32, int(results["MEMORY_OK"]) if room["enough"] else 0)

        def xms_free(machine):
            assert machine.mem[BASE * 16 + noxms] == 1, "guard XMS 08h"
            machine.put(AX, 16, room["kb"][0])
            machine.put(DX, 16, room["kb"][1])

        told = []                       # the starts without an offer the core was told of

        def core_declined(machine):
            """rdcu_ho_declined (rdcuapid.c), whose own model is ctmodel.c."""
            assert get(machine, gated, 8) == get(machine, gate_pass, 8) == 1, "told of a decline past the closed gate"
            assert not get(machine, owed, 8), "a start owed is not made as Windows starts"
            told.append(get(machine, stops))

        def teletype(machine):
            assert machine.get(AX, 16) >> 8 == 0x0E and machine.get(BX, 16) == 7, "BIOS teletype"
            said.append(machine.get(AX, 16) & 0xFF)

        reserved = []

        def xms_grants(machine):
            op = machine.get(AX, 16) >> 8
            if op == 8:
                return xms_free(machine)
            assert op in (9, 10, 11, 12, 13), "XMS function"
            reserved.append(op)
            if op == 11:
                xms_move(machine)
            machine.put(AX, 16, 1)
            if op == 9:
                machine.put(DX, 16, 0x5678)
            elif op == 12:
                machine.put(DX, 16, 0x23)
                machine.put(BX, 16, 0x0456)

        def log_e9(cpu):
            addr = cpu.s[CS] * 16 + cpu.get(SI, 16)
            end = cpu.mem.index(0, addr)
            diagnostics.append(bytes(cpu.mem[addr:end]).decode("ascii"))

        def start(command_line, driver=r"C:\RDCU\RDCUDOS.SYS", current_drive=2,
                  environment=None, env_paragraphs=4, psp=0x3100, env_segment=0x4000,
                  mcb_signature=b"M", mcb_owner=None, linear=BASE * 16):
            diagnostics.clear()
            screen.clear()
            cpu = rm386.CPU()
            cpu.ints[0xF1] = log_e9
            cpu.ints[0xF3] = xms_grants
            cpu.ints[0xF5] = core_proof
            cpu.ints[0xF6] = core_words
            cpu.ints[0xF7] = core_declined
            cpu.ints[0xF8] = core_memory
            told.clear()
            reserved.clear()
            room.update(enough=True, asked=0)
            cpu.ints[0x10] = teletype
            words.update(on=b"", waits=0)
            asked.clear()
            said.clear()
            extended.clear()
            lock_error[0] = 0
            cpu.ints[0xF2] = lambda machine: None
            cpu.s = [BASE, BASE, SSEG, BASE, 0, 0]
            addr = BASE * 16
            cpu.mem[addr:addr + len(binary)] = binary
            if psp:
                field = psp * 16 + 0x2C
                cpu.mem[field:field + 2] = (env_segment if environment is not None else 0).to_bytes(2, "little")
            if environment is not None:
                env = env_segment * 16
                owner = psp if mcb_owner is None else mcb_owner
                cpu.mem[env - 16:env - 11] = (
                    mcb_signature + owner.to_bytes(2, "little") + env_paragraphs.to_bytes(2, "little"))
                cpu.mem[env:env + len(environment)] = environment

            def dos_call(machine):
                ax = machine.get(AX, 16)
                if ax == 0x3D00:
                    # INIT looks for the bridge's image beside the plain one (a name ending
                    # "B.386") and, for /WINVXD:30, for the 3.1 image beside the 3.0 one
                    addr = machine.s[DS] * 16 + machine.get(DX, 16)
                    name = bytes(machine.mem[addr:machine.mem.index(0, addr)])
                    (looked if name.endswith(b"B.386") else opened).append(name)
                    found = name in companions or bool(beside) and name.endswith(rb"RDCUENH.386")
                    machine.cf = int(not found)
                    machine.put(AX, 16, 5 if found else 2)
                    return
                if ax >> 8 == 0x3E:
                    assert machine.get(BX, 16) == 5, "closed another handle"
                    closed.append(machine.get(BX, 16))
                    machine.cf = 0
                    return
                if ax >> 8 == 0x34:
                    return
                if ax >> 8 == 0x52:     # the device chain, from NUL's header at BX + 22h
                    lists = 0x9000
                    machine.s[ES] = lists >> 4
                    machine.put(BX, 16, 0)
                    headers = [lists + 0x22, lists + 0x40, lists + 0x60]
                    names = [b"NUL     ", b"CON     ", b"CLOCK$  "]
                    for number, (at, name) in enumerate(zip(headers, names)):
                        link = 0xFFFFFFFF if number == 2 else (lists >> 4) << 16 | (headers[number + 1] - lists)
                        machine.mem[at:at + 4] = link.to_bytes(4, "little")
                        machine.mem[at + 10:at + 18] = name
                    return
                if ax >> 8 == 0x19:
                    machine.put(AX, 16, 0x1900 | current_drive)
                    machine.put(BX, 16, 0)
                    machine.s[ES] = 0
                elif ax >> 8 == 0x62:
                    machine.put(BX, 16, psp)
                    machine.s[ES] = machine.s[DS] = 0
                else:
                    assert ax >> 8 == 0x09, "unexpected DOS call in 1605h"
                    addr = machine.s[DS] * 16 + machine.get(DX, 16)
                    end = machine.mem.index(ord("$"), addr)
                    screen.append(bytes(machine.mem[addr:end]).decode("ascii"))

            cpu.ints[0x21] = dos_call
            cmd = (driver + " " + command_line + "\r").encode("ascii")
            cpu.mem[addr + command:addr + command + len(cmd)] = cmd
            call(cpu, parse)
            put(cpu, driver_linear, linear, 32)
            cpu.put(AX, 16, len(binary))
            call(cpu, fill_extent)
            assert get(cpu, extent_segment) == BASE, "INIT publishes the resident segment"
            assert get(cpu, extent_bytes) == len(binary), "INIT publishes the selected cutoff"
            put(cpu, xmsentry, 0x50000000, 32)
            cpu.mem[0x50000:0x50003] = bytes((0xCD, 0xF3, 0xCB))  # INT F3h; RETF
            call(cpu, conf)
            return cpu

        def get(cpu, offset, bits=16):
            return cpu.rd(CS, offset, bits)

        def put(cpu, offset, value, bits=16):
            cpu.wr(CS, offset, bits, value)

        def send(cpu, ax, cx=0, dx=0, version=None):
            if version is None:         # the Windows the chosen image is for
                version = 0x0300 if get(cpu, target, 8) == 1 else 0x030A
            cpu.s[DS] = 0x2000
            cpu.s[ES] = 0x3000
            for reg, value in ((AX, ax), (CX, cx), (DX, dx), (DI, version)):
                cpu.put(reg, 16, value)
            at = cpu.s[CS] * 16 + block + result_offset
            before = bytes(cpu.mem[at:at + offer_size - result_offset])
            call(cpu, broadcast, interrupt=True)
            result = cpu.s[ES], cpu.get(BX, 16)
            if ax == 0x1605 and cpu.get(CX, 16) == 1 and not get(cpu, active, 32):
                assert bytes(cpu.mem[at:at + offer_size - result_offset]) == before, \
                    "a refused start leaves the result area as it was"
            if ax == 0x1606:            # the next idle point of DOS, INT 28h
                call(cpu, idle)
            return result

        closed_route = 1

        def seed_route(cpu):
            put(cpu, ho_route_at, 3)

            def stop(machine):
                assert not get(machine, ho_route_at), "route reset before the 1605h stop"

            cpu.ints[0xF2] = stop

        def check_stopped_route(cpu):
            assert get(cpu, ho_route_at) == closed_route, "stop's closed route survives 1605h"

        if transfer_case:
            cases = {
                "Under a VCPI server": (0, 4, (9, 12, 11, 13, 10), True, False),
                "VCPI, back in V86 mode": (0, 4, (9, 12, 11, 13, 10), True, False),
                "Another physical address": (0, 0, (9, 12, 11, 13, 10), False, False),
                "Marks of an earlier start": (0, 0, (9, 12, 11, 13, 10), False, False),
                "One page elsewhere": (0, 0, (9, 12, 11, 13, 10), False, False),
                "Refused XMS move": (11, 0, (9, 12, 11, 13, 10), False, False),
                "allocation failure": (9, 0, (9,), False, False),
                "lock failure": (12, 0, (9, 12, 10), False, False),
                "align XMS base": (0, 2, (9, 12, 11, 13, 10), True, False),
                "failed unlock": (13, 2, (9, 12, 11, 13), True, True),
                "failed free": (10, 2, (9, 12, 11, 13, 10), True, False),
                "refused give": (10, 0, (9, 12, 11, 13, 10), False, False),
                "offerless exit retry": (10, 0, (9, 12, 11, 13, 10), False, False),
                "enhanced retry": (10, 2, (9, 12, 11, 13, 10), True, False),
                "enhanced veto": (10, 2, (9, 12, 11, 13, 10), True, False),
                "unpublished reservation": (10, 0, (9, 12, 11, 13, 10), False, False),
                "busy retry": (13, 2, (9, 12, 11, 13), True, True),
                "repeated failure": (10, 2, (9, 12, 11, 13, 10), True, False),
                "Pending releases": (0, 0, (9, 12, 11, 13, 10), True, False),
                "Running retains lock": (0, 3, (9, 12, 11), True, True),
                "stale generation retains lock": (0, 2, (9, 12, 11), True, True),
                "changed payload retains lock": (0, 1, (9, 12, 11), True, True),
                "Prepared releases": (0, 2, (9, 12, 11, 13, 10), True, False),
                "Declined releases": (0, 1, (9, 12, 11, 13, 10), True, False),
                "Clean exit": (0, 4, (9, 12, 11, 13, 10), True, False),
                "Clean exit of Windows 3.0": (0, 4, (9, 12, 11, 13, 10), True, False),
                "Unpublished terminal proof": (0, 4, (9, 12, 11), True, True),
                "Unproved IRQ disposition": (0, 4, (9, 12, 11), True, True),
                "Fenced terminal result": (0, 4, (9, 12, 11), True, True),
                "Fenced result with IRQ proof": (0, 4, (9, 12, 11), True, True),
                "Extraneous terminal row": (0, 4, (9, 12, 11), True, True),
                "Stale terminal proof": (0, 4, (9, 12, 11), True, True),
                "Row with a virtualized line": (0, 4, (9, 12, 11), True, True),
                "Eligible row without an answer": (0, 4, (9, 12, 11), True, True),
                "No eligible row": (0, 4, (9, 12, 11, 13, 10), True, False),
            }
            clean_exits = ("Clean exit", "Clean exit of Windows 3.0", "No eligible row", "Under a VCPI server", "VCPI, back in V86 mode")
            for case in cases if transfer_case == "all" else (transfer_case,):
                fail, result, expected_calls, offered, stays_locked = cases[case]
                enhanced_retry = case in ("enhanced retry", "enhanced veto")
                dos_owns = case == "failed unlock" or enhanced_retry
                if case in ("refused give", "offerless exit retry"):
                    cpu = start("/WINVXD:31", driver=r"F:\RDCU\RDCUDOS.SYS")
                    put(cpu, served_drive, 5, 8)
                else:
                    cpu = start("/WINVXD:30" if case == "Clean exit of Windows 3.0" else
                                "/WINVXD:31" if dos_owns or result == 4 else "/WIN /WINVXD:31")
                prior_guard = 7 if case == "Declined releases" else 0
                put(cpu, noxms, prior_guard, 8)
                put(cpu, mux, 0xC0, 8)
                # EMM386 runs DOS in V86 mode until Windows starts, and Windows sends 1606h in
                # real mode; one case has V86 mode back by then.
                under_vcpi = "VCPI" in case
                cpu.msw = int(under_vcpi)
                put(cpu, vcpi, int(under_vcpi), 8)
                lock_error[0] = {"Another physical address": 0x4000,
                                 "Marks of an earlier start": 0x400000}.get(case, 0)
                calls = []
                at_free = []
                filtered = []

                def filter_bdf(machine):
                    filtered.append(machine.get(BX, 32) >> 8)
                    assert get(machine, gated, 8) == get(machine, gate_pass, 8) == 1, "filter runs with DOS gate closed"
                    assert get(machine, locked, 8), "filter precedes pool release"
                    machine.put(AX, 32, int(results["FILTERED"]))

                cpu.ints[0xF4] = filter_bdf

                def xms(machine):
                    op = machine.get(AX, 16) >> 8
                    if op == 8:
                        return xms_free(machine)
                    if op == 10:
                        # CS is the XMS stub's here: read the shell's data at its linear address.
                        at_free.append(tuple(machine.mem[BASE * 16 + field]
                                             for field in (running, in13_resets, gated, takes, ho_route_at)))
                    if op == 10 and len(calls) >= len(expected_calls):
                        gate_closed = bool(machine.mem[BASE * 16 + gated])
                        # The offerless case checks its gate from at_free.
                        assert case == "offerless exit retry" or gate_closed == (case != "refused give"), case + ": gate closed during retry free"
                        if enhanced_retry:
                            machine.s[ES] = 0x4321  # XMS may clobber the previous hook's ES.
                    if op == 11:
                        if case == "Marks of an earlier start" and not extended:
                            # Another program's memory answers as an earlier block of ours left it.
                            base, first = (int.from_bytes(machine.mem[BASE * 16 + field:BASE * 16 + field + 4], "little")
                                           for field in (dma, tables_at))
                            extended.update((base + page, first + page) for page in range(0, 1 << 20, 4096))
                        if case != "One page elsewhere" or calls[-1] != 11 or len(extended) != 7:
                            xms_move(machine)
                        else:
                            extended[-1] = 0
                    if op != 11 or calls[-1] != 11:
                        calls.append(op)
                    assert machine.mem[BASE * 16 + noxms] == 1, f"guard XMS {op:02X}h"
                    assert op == 11 or machine.get(DX, 16) == (1028 if op == 9 else 0x5678), "XMS size or handle"
                    machine.put(AX, 16, int(op != fail))
                    if op == 9:
                        machine.put(DX, 16, 0x5678)
                    elif op == 12 and op != fail:
                        machine.put(DX, 16, 0x23)
                        machine.put(BX, 16, 0x0456)
                        if case == "unpublished reservation" and fail:
                            # Fail the second extent check after reserving XMS.
                            at = BASE * 16 + extent_bytes
                            machine.mem[at:at + 2] = (len(binary) - 1).to_bytes(2, "little")

                cpu.ints[0xF3] = xms
                old = (0x1234, 0x7654)
                chain = send(cpu, 0x1605)
                assert (chain == (BASE, sis) if offered else chain == old), case + ": offer chain"
                if case == "refused give":
                    assert cpu.get(CX, 16) == 1 and not get(cpu, active, 32), case + ": refused without offer"
                    assert tuple(calls) == expected_calls, case + ": refusal XMS call sequence"
                    assert not get(cpu, gated, 8) and not get(cpu, takes), case + ": DOS remains admitted"
                    assert get(cpu, handle) == 0x5678 and not get(cpu, locked, 8), case + ": only free failed"
                    assert get(cpu, pending, 8), case + ": cleanup pending state"
                    fail = 0
                    assert send(cpu, 0x1606) == old, case + ": retry chain"
                    assert tuple(calls) == expected_calls + (10,), case + ": retry only free"
                    assert not get(cpu, handle) and not get(cpu, pending, 8), case + ": retry released XMS"
                    assert not get(cpu, gated, 8) and not get(cpu, takes), case + ": no DOS restart"
                    continue
                if case == "offerless exit retry":
                    # The refusal leaves the free pending; the next enhanced start cannot free it
                    # either, so Windows starts without an offer; the free succeeds at the exit.
                    assert cpu.get(CX, 16) == 1 and get(cpu, pending, 8), case + ": refusal leaves cleanup pending"
                    put(cpu, served_drive, 0, 8)
                    assert send(cpu, 0x1605) == old and not cpu.get(CX, 16), case + ": Windows starts without an offer"
                    assert get(cpu, running, 8) and not get(cpu, active, 32), case + ": Windows owns no offer"
                    assert tuple(calls) == expected_calls + (10,) and get(cpu, pending, 8), case + ": second free fails"
                    assert get(cpu, gated, 8) and not get(cpu, takes), case + ": DOS stopped for Windows"
                    fail = 0
                    del at_free[:]
                    put(cpu, ho_route_at, 2)    # the stop's closed block route, which revoke resets
                    assert send(cpu, 0x1606) == old, case + ": exit chain"
                    assert tuple(calls) == expected_calls + (10, 10), case + ": exit retries only free"
                    # The free follows the Windows flag, the request count and revoke, before the restart.
                    assert at_free == [(0, 1, 1, 0, 0)], case + ": exit order"
                    assert not get(cpu, handle) and not get(cpu, pending, 8), case + ": exit released XMS"
                    assert not get(cpu, gated, 8) and get(cpu, takes) == 1, case + ": one DOS restart"
                    continue
                if case == "unpublished reservation":
                    assert not get(cpu, active, 32), case + ": no offer published"
                    assert get(cpu, handle) == 0x5678 and get(cpu, locked, 8), case + ": reservation held"
                assert get(cpu, noxms, 8) == prior_guard, "restore XMS guard"
                if offered:
                    assert get(cpu, dma, 32) == 0x231000 and get(cpu, size, 32) == 1024 * 1024, "aligned DMA offer"
                    assert get(cpu, locked, 8) == 1 and get(cpu, handle) == 0x5678, "offer holds XMS lock"
                    assert get(cpu, active, 32), "DMA offer is published"
                    put(cpu, phase, result, 8)
                    if case == "stale generation retains lock":
                        put(cpu, echoed, get(cpu, active, 32) + 1, 32)
                    if case == "changed payload retains lock":
                        put(cpu, phase + 1, 1, 8)
                    if result == 4:
                        assert get(cpu, pci_count, 8) == 1, "terminal fixture has one row"
                        assert get(cpu, disposition, 8) == 1, "terminal fixture row was released by DOS"
                        put(cpu, phase + 1, int(case != "Unpublished terminal proof"), 8)
                        status = {"Unproved IRQ disposition": 3, "Fenced terminal result": 4,
                                  "Fenced result with IRQ proof": 0x104,
                                  "Row with a virtualized line": 0x303, "No eligible row": 0}
                        put(cpu, phase + 12, status.get(case, 0x103), 32)
                        if case == "Eligible row without an answer":
                            put(cpu, eligible, 3)
                        if case == "No eligible row":
                            put(cpu, eligible, 0)
                        if case == "Extraneous terminal row":
                            put(cpu, phase + 16, 0x103, 32)
                        if case == "Stale terminal proof":
                            put(cpu, echoed, get(cpu, active, 32) + 1, 32)

                first_generation = get(cpu, active, 32)
                if case == "Under a VCPI server":
                    cpu.msw = 0
                assert send(cpu, 0x1606) == old, "diagnostic exit chain"
                assert tuple(calls) == expected_calls, case + ": XMS call sequence"
                assert bool(get(cpu, locked, 8)) == stays_locked, case + ": lock state"
                assert get(cpu, handle) == (0x5678 if stays_locked or fail == 10 else 0), case + ": handle state"
                gate_closed = stays_locked or fail == 10
                assert bool(get(cpu, gated, 8)) == gate_closed, case + ": gate state"
                if case not in clean_exits:
                    assert not get(cpu, takes), case + ": no premature DOS restart"
                assert get(cpu, noxms, 8) == prior_guard, "restore XMS guard after release"
                assert not get(cpu, active, 32), "DMA offer is retired"
                assert said == (b"\r\nOFF" if gate_closed else b""), case + ": what DOS says after Windows"
                assert not get(cpu, gate_pass, 8), case + ": the notice's pass is given back"
                retry = fail in (13, 10)
                assert bool(get(cpu, pending, 8)) == retry, case + ": cleanup pending state"
                if enhanced_retry:
                    fail = 0
                    refused = case == "enhanced veto"
                    prior_cx = 0x42 if refused else 0
                    put(cpu, veto, prior_cx)
                    reply = send(cpu, 0x1605)
                    assert reply == (old if refused else (BASE, sis)), case + ": retry chain"
                    assert cpu.get(CX, 16) == prior_cx, case + ": retry CX"
                    assert tuple(calls) == expected_calls + ((10,) if refused else (10, 9, 12, 11)), case + ": retry XMS call sequence"
                    assert not get(cpu, pending, 8) and get(cpu, takes) == 1, case + ": retry restarted DOS"
                    if refused:
                        assert not get(cpu, active, 32) and not get(cpu, gated, 8), case + ": DOS keeps ownership"
                    else:
                        assert (get(cpu, sis + 4), get(cpu, sis + 2)) == old, case + ": SIS previous link"
                        assert get(cpu, active, 32) == get(cpu, generation, 32) == first_generation + 1, case + ": fresh generation"
                elif case in ("failed unlock", "failed free", "unpublished reservation"):
                    fail = 0
                    if case == "failed unlock":
                        # The multiplex API can be called from an interrupt handler.
                        cpu.set_flags_word(cpu.flags_word() & ~0x0200)
                        assert send(cpu, 0xC000) == old, "multiplex entry: chain"
                        assert tuple(calls) == expected_calls, "multiplex entry: no XMS calls"
                        assert not get(cpu, takes), "multiplex entry: no DOS restart"
                        assert get(cpu, pending, 8) and get(cpu, gated, 8), "multiplex entry: still pending"
                        cpu.set_flags_word(cpu.flags_word() | 0x0200)
                    if case == "unpublished reservation":
                        put(cpu, extent_bytes, get(cpu, extent_bytes) + 1)
                    # Use a standard-mode start broadcast to test 1605h without a new offer.
                    reply = send(cpu, 0x1605, dx=1) if case == "failed free" else send(cpu, 0x1606)
                    assert reply == old, case + ": retry chain"
                    retry_calls = (13, 10) if stays_locked else (10,)
                    assert tuple(calls) == expected_calls + retry_calls, case + ": retry XMS call sequence"
                    assert not get(cpu, handle) and not get(cpu, locked, 8), case + ": retry released XMS"
                    assert not get(cpu, pending, 8) and not get(cpu, gated, 8), case + ": retry reopened gate"
                    assert diagnostics.count("RDXMS FREE ") == int(trace), case + ": retry logged one free"
                    send(cpu, 0x1606)
                    assert tuple(calls) == expected_calls + retry_calls, case + ": no duplicate free"
                    assert get(cpu, takes) == int(dos_owns), case + ": DOS restart follows ownership"
                    assert send(cpu, 0x1605) == (BASE, sis), case + ": second WIN offered"
                elif case == "busy retry":
                    fail = 0
                    put(cpu, busy, 1, 8)
                    send(cpu, 0x1606)
                    assert tuple(calls) == expected_calls, case + ": no XMS calls"
                    assert get(cpu, pending, 8) and get(cpu, gated, 8), case + ": still pending"
                elif case == "repeated failure":
                    assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, case + ": second WIN refused"
                    assert tuple(calls) == expected_calls + (10,), case + ": retry only free"
                    assert get(cpu, pending, 8) and get(cpu, gated, 8), case + ": still pending"
                    assert get(cpu, handle) == 0x5678 and not get(cpu, locked, 8), case + ": handle still unlocked"
                else:
                    send(cpu, 0x1606)
                    assert tuple(calls) == expected_calls, "duplicate exit preserves XMS state"
                    assert not filtered, case + ": DOS restart filter"
                    assert get(cpu, takes) == int(case in clean_exits), \
                        case + ": DOS restart count"
                    if gate_closed:
                        assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, case + ": second WIN refused"
            return

        for args, diagnostic in (("/WIN /NOVXD /WINVXD:30", conflict),
                                 ("/NOVXD/WIN", conflict), ("/WIN", selector),
                                 ("/WINVXD:32", selector), ("/WINVXD:", selector),
                                 ("/WINVXD:310", selector)):
            cpu = start(args)
            assert not get(cpu, accessed, 8), "INIT refusal before controller access"
            assert cpu.cf and get(cpu, msg) == diagnostic, "INIT configuration refusal"
        for args in ("/WINVXD:32 /WINVXD:31", "/WINVXD:30 /WINVXD:32"):
            cpu = start(args)
            assert cpu.cf and get(cpu, msg) == selector, "malformed selector remains fatal"

        for linear in (0xA0000, 0xA0000 - offer_size - block + 1):
            cpu = start("/Q /WIN /WINVXD:31", linear=linear)
            assert not get(cpu, accessed, 8), "WIN range refusal before controller access"
            assert cpu.cf and get(cpu, msg) == range_error, "WIN range refusal status"
            assert get(cpu, image_own, 8) == 4, "WIN range refusal before selecting WIN ownership"
            assert not get(cpu, quiet, 8) and screen == [
                "RDCUDOS: /WIN requires the hand-over block in conventional memory\r\n"
            ], "WIN range refusal screen"
        cpu = start("/WIN /WINVXD:31", linear=0xA0000 - offer_size - block)
        assert not cpu.cf and get(cpu, target, 8) == 2, "WIN block may end at A0000h"
        assert get(cpu, offer_switches, 8) == 1, "INIT stores the switches in the offer"

        old = (0x1234, 0x7654)
        for field, name in ((extent_segment, "segment"), (extent_bytes, "extent")):
            cpu = start("/WIN /WINVXD:31")
            put(cpu, field, get(cpu, field) - 1)
            assert send(cpu, 0x1605) == old, "invalid " + name + " keeps previous chain"
            assert not get(cpu, generation, 32), "invalid " + name + " publishes no offer"
        for args, flags in (("", 0), ("/NOVXD /WINVXD:31", 2), ("/WINXYZ", 0)):
            cpu = start(args)
            assert not cpu.cf and get(cpu, own, 8) == flags, "compatibility switch"
            assert send(cpu, 0x1605) == old, "compatibility chain"
            assert not get(cpu, active, 32) and not get(cpu, unit_count, 8), "compatibility has no offer"
            send(cpu, 0x1606)
            assert get(cpu, takes) == 1, "compatibility restart"

        for driver, current, result, line in (
                (r"f:\RDCU\RDCUDOS.SYS", 2, "MEDIA_SERVED", "image is on a drive served by RDCUDOS"),
                (r"\RDCU\RDCUDOS.SYS", 5, "MEDIA_SERVED", "image is on a drive served by RDCUDOS"),
                (r"F:RDCUDOS.SYS", 2, "MEDIA_SERVED", "image is on a drive served by RDCUDOS"),
                (r"F:\RDCU\RDCUDOS.SYS", 2, "IDLE", "image drive could not be checked"),
                (r"\RDCU\RDCUDOS.SYS", 0xFF, "IDLE", "image drive could not be checked"),
                (r"?:\RDCU\RDCUDOS.SYS", 2, "IDLE", "image drive could not be checked"),
                (r"\\SERVER\SHARE\RDCUDOS.SYS", 2, "IDLE", "image drive could not be checked")):
            cpu = start("/WINVXD:31", driver, current)
            put(cpu, boot_drive, 3, 8)
            put(cpu, served_drive, 5, 8)
            put(cpu, media_result, int(results.get(result, 0)), 32)
            assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, "media refusal chain"
            assert not get(cpu, stops) and not get(cpu, gated, 8), "media check before stop"
            assert not get(cpu, running, 8) and not get(cpu, active, 32), "media refusal has no offer"
            assert diagnostics == ["shell: Windows not started: companion " + line + "\r\n"], "media refusal E9h"
            assert screen == ["RDCUDOS: Windows not started: companion " + line + "\r\n"], "media refusal screen"
            send(cpu, 0x1606)
            assert not get(cpu, takes), "media refusal needs no restart"

        for value, file_name in ((30, b"RDCUW30.386"), (31, b"RDCUENH.386")):
            cpu = start(f"/winvxd:{value}")
            assert not cpu.cf and get(cpu, target, 8) == value - 29, "selected target"
            put(cpu, seq, 0xFFFFFFFF, 32)
            put(cpu, flip, 1)
            assert send(cpu, 0x1605, dx=1) == old and not get(cpu, stops), "start uses incoming mode"
            put(cpu, flip, 0)
            put(cpu, veto, 1)
            assert send(cpu, 0x1605) == old and not get(cpu, stops), "earlier refusal chain"
            assert cpu.get(CX, 16) == 1, "earlier refusal CX"
            put(cpu, veto, 0)
            put(cpu, boot_drive, 3, 8)
            put(cpu, bios_boot_disk, 1, 8)
            assert send(cpu, 0x1605) == old, "USB boot refusal chain"
            assert cpu.get(CX, 16) == 1 and not get(cpu, stops), "USB boot refusal"
            assert not get(cpu, gated, 8) and not get(cpu, active, 32), "USB boot keeps DOS open"
            assert "DOS started from BIOS disk 80h" in diagnostics[-1], "USB boot E9h line"
            put(cpu, bios_boot_disk, 0, 8)
            for expected in (1, 2):
                put(cpu, snap_source, 0x12340000 + expected, 32)
                seed_route(cpu)
                put(cpu, flip, 1)
                assert send(cpu, 0x1605) == (BASE, sis), "SIS return"
                put(cpu, flip, 0)
                check_stopped_route(cpu)
                assert get(cpu, sis) == 3, "SIS version"
                assert (get(cpu, sis + 4), get(cpu, sis + 2)) == old, "SIS previous link"
                assert get(cpu, sis + 6) == path and get(cpu, sis + 8) == BASE, "SIS file pointer"
                assert get(cpu, sis + 10) == block and get(cpu, sis + 12) == BASE, "SIS reference"
                assert not get(cpu, sis + 14, 32), "SIS names no instance data"
                addr = BASE * 16 + path
                assert cpu.mem[addr:].split(b"\0", 1)[0] == b"C:\\RDCU\\" + file_name, "SIS path"
                assert get(cpu, block, 32) == 0x4F484452, "block signature"
                assert get(cpu, block + 4) == offer_size and get(cpu, block + 6) == offer_version, "block layout"
                assert echoed - block == result_offset, "result offset"
                assert get(cpu, block + 16, 32) == contract, "contract stamp"
                assert get(cpu, block + 20, 32) == 0x04030201, "package stamp"
                assert get(cpu, mouse_ptr) == mouse_block, "mouse block offset"
                assert get(cpu, mouse_ptr + 2) == BASE, "mouse block segment"
                assert get(cpu, mouse_size) == mouse_span, "mouse block size"
                assert get(cpu, settings_version, 32) == settings_stamp, "settings version and count"
                assert get(cpu, setting_value, 32) == 0x12340000 + expected, "pre-stop settings snapshot"
                assert get(cpu, unit_count, 8) == 1 and not get(cpu, snap_source, 32), "snapshot and stop ran"
                assert get(cpu, unit_key, 32) == 0x12340000 + expected, "pre-stop snapshot"
                assert get(cpu, bios_count, 8) == 1, "BIOS snapshot count"
                assert get(cpu, bios_capacity + 4, 32) == 0x12340000 + expected, "pre-stop BIOS snapshot"
                assert get(cpu, pci_count, 8) == 1 and get(cpu, pci_mechanism, 8) == 1, "PCI snapshot header"
                assert get(cpu, last_bus, 8) == 2 and get(cpu, pci_row) == 0x0201, "PCI snapshot location"
                assert get(cpu, pci_bar1, 32) == 0x12340000 + expected, "pre-stop PCI snapshot"
                assert get(cpu, disposition, 8) == 1, "classified PCI row before publication"
                assert get(cpu, gated, 8) and not get(cpu, gate_pass, 8), "classification closed its pass"
                assert get(cpu, generation, 32) == expected, "fresh generation"
                assert get(cpu, echoed, 32) == expected and get(cpu, state, 8) == 1, "offered generation"
                assert send(cpu, 0x1605) == old and get(cpu, stops) == expected, "duplicate start"
                put(cpu, phase, 2, 8)
                put(cpu, ho_route_at, 2)
                put(cpu, flip, 1)
                assert send(cpu, 0x1606, dx=1) == old and get(cpu, active, 32) == expected, "exit uses incoming mode"
                assert send(cpu, 0x1606) == old, "exit chains"
                put(cpu, flip, 0)
                assert not get(cpu, ho_route_at), "route reset at 1606h"
                assert not get(cpu, active, 32) and not get(cpu, generation, 32), "generation retired"
                assert not get(cpu, state, 8) and not get(cpu, forward, 32), "offer revoked"
                assert not get(cpu, mouse_ptr, 32) and not get(cpu, mouse_size), "mouse descriptor retired"
                assert not get(cpu, echoed, 32), "result generation retired"
                send(cpu, 0x1606)
                assert get(cpu, takes) == expected, "one restart per generation"

        for result_phase, damaged_offset in ((1, None), (1, 12), (2, 1), (2, 4), (2, 12)):
            cpu = start("/WINVXD:31")
            assert send(cpu, 0x1605) == (BASE, sis), "decline fixture offer"
            put(cpu, phase, result_phase, 8)
            if damaged_offset is not None:
                put(cpu, phase + damaged_offset, 1, 8)
            assert send(cpu, 0x1606) == old, "exit chains for either result"
            assert not get(cpu, forward, 32), "forwarding pointer retired"
            assert get(cpu, takes) == int(damaged_offset is None), (
                ("decline" if result_phase == 1 else "prepared") + " restarts only untouched offers")

        for driver, current in ((r"C:\RDCU\RDCUDOS.SYS", 5), (r"\RDCU\RDCUDOS.SYS", 2)):
            cpu = start("/WINVXD:31", driver, current)
            put(cpu, served_drive, 5, 8)
            assert send(cpu, 0x1605) == (BASE, sis), "non-USB companion media accepted"

        for reason, line in (("failed classification", "PCI classification failed"),
                             ("owed start", "a DOS start is owed")):
            cpu = start("/WINVXD:31")
            if reason == "owed start":
                put(cpu, stop_owed, 1, 8)
            else:
                put(cpu, class_result, 0, 32)
            assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, reason + " refuses Windows"
            assert get(cpu, stops) == 1 and not get(cpu, gated, 8), reason + " reopens DOS after the stop"
            assert get(cpu, owed, 8) == 1, reason + " leaves the start owed"
            assert not get(cpu, state, 8) and not get(cpu, gate_pass, 8), reason + " has no offer"
            assert get(cpu, disposition, 8) == 0, reason + " leaves the PCI row excluded"
            assert "shell: Windows not started: " + line + "\r\n" in diagnostics, reason + " E9h line"

        for args, busy, expected_drains in (("/WIN /WINVXD:31", 0, 0), ("", 1, 1)):
            cpu = start(args)
            put(cpu, req_dos, busy, 32)
            for command_code in (0x04, 0x08, 0x09):
                put(cpu, drains, 0, 8)
                put(cpu, packet, 0x16, 8)
                put(cpu, packet + 2, command_code, 8)
                put(cpu, packet + 3, 0)
                put(cpu, packet + 0x12, 0x1234)
                call(cpu, block_request)
                assert get(cpu, packet + 3) == 0x8102, "empty or busy request is not ready"
                assert not get(cpu, packet + 0x12), "empty or busy request clears transfer count"
                assert get(cpu, drains, 8) == expected_drains, "WIN request skips DOS input"

            put(cpu, packet, 0x13, 8)
            put(cpu, packet + 2, 0x01, 8)
            put(cpu, packet + 3, 0)
            put(cpu, packet + 0x0F, 0x12345678, 32)
            put(cpu, packet + 0x13, 0xA5, 8)
            call(cpu, block_request)
            assert get(cpu, packet + 3) == 0x8102, "media check is not ready"
            assert get(cpu, packet + 0x13, 8) == 0xA5, "media check guard byte is unchanged"
            assert get(cpu, packet + 0x0F, 32) == 0x12345678, "media check label pointer is unchanged"

        # A request made from an interrupt as one is about to take the request block is
        # refused: the block's pointer stays the outer packet's.
        cpu = start("")
        for at in (packet, packet2):
            put(cpu, at, 0x16, 8)
            put(cpu, at + 2, 0x04, 8)
            put(cpu, at + 3, 0)
            put(cpu, at + 0x12, 1)
        put(cpu, nest_left, 1, 8)
        put(cpu, served_n, 0)
        call(cpu, block_request)
        assert (get(cpu, served_n), get(cpu, served)) == (2, (BASE * 16 + packet) & 0xFFFF), \
            "a request made as another takes the block"
        assert get(cpu, packet2 + 3) == 0x8102 and not get(cpu, packet2 + 0x12), \
            "a request made as another takes the block"
        put(cpu, served_n, 0)
        call(cpu, block_request)
        assert get(cpu, served_n) == 2, "the block is given back"

        def far_call(cpu, entry):
            cpu.put(SP, 16, 0x0800)
            cpu.push(BASE, 16)
            cpu.push(0, 16)
            cpu.ip = entry
            try:
                cpu.run()
            except rm386.Halt:
                if cpu.ip != 1:
                    raise

        # Record 0010, section 21.2: the closed route answers each packet in its own
        # Strategy and leaves reqptr, the request stack and the image alone.
        cpu = start("/WINVXD:31")
        for route in (closed_route, 2):
            for command_code, counted in ((0x04, True), (0x08, True), (0x09, True),
                                          (0x01, False), (0x0D, False)):
                put(cpu, ho_route_at, route)
                put(cpu, reqptr_at, 0xBEEF)
                put(cpu, reqptr_at + 2, 0x1234)
                put(cpu, packet, 0x16, 8)
                put(cpu, packet + 2, command_code, 8)
                put(cpu, packet + 3, 0)
                put(cpu, packet + 0x0F, 0x5A5A)
                put(cpu, packet + 0x12, 0x1234)
                cpu.s[ES] = BASE
                cpu.put(BX, 16, packet)
                far_call(cpu, strategy)
                assert get(cpu, packet + 3) == 0x8102, "closed Strategy answers not ready"
                assert get(cpu, packet + 0x12) == (0 if counted else 0x1234), \
                    "closed Strategy clears only a transfer count"
                assert get(cpu, packet + 0x0F) == 0x5A5A, "closed Strategy keeps the other fields"
                assert (get(cpu, reqptr_at), get(cpu, reqptr_at + 2)) == (0xBEEF, 0x1234), \
                    "closed Strategy leaves reqptr"
                put(cpu, packet + 3, 0x1111)
                put(cpu, body_calls, 0, 8)
                far_call(cpu, interrupt)
                assert (get(cpu, packet + 3) == 0x1111 and not get(cpu, body_calls, 8) and
                        not get(cpu, rq_onstk, 8) and get(cpu, reqptr_at) == 0xBEEF), \
                    "closed Interrupt does nothing"
        # Section 21.1: with the VxD's entry published, Strategy and a served INT 13h call it
        # with their selector on the stack, and give back the stack and the flags.
        put(cpu, v86_entry, v86_callee)
        put(cpu, v86_entry + 2, BASE)
        put(cpu, ho_route_at, closed_route)
        # An entry with no published offer is a stray write, and nothing calls it.
        put(cpu, reqptr_at, 0xBEEF)
        put(cpu, packet + 3, 0x7777)
        put(cpu, v86_seen, 0xEEEE)
        cpu.s[ES] = BASE
        cpu.put(BX, 16, packet)
        far_call(cpu, strategy)
        assert get(cpu, v86_seen) == 0xEEEE and get(cpu, packet + 3) == 0x8102, "a stray entry is not called"
        put(cpu, bios_boot_disk, 1, 8)          # nor by a served disk's INT 13h
        cpu.put(DX, 16, 0x0080)
        cpu.put(SP, 16, 0x0800)
        cpu.push(0x7202, 16)
        cpu.push(BASE, 16)
        cpu.push(0, 16)
        cpu.ip = int13s
        try:
            cpu.run()
        except rm386.Halt:
            if cpu.ip != 1:
                raise
        assert get(cpu, v86_seen) == 0xEEEE, "a stray entry is not called"
        put(cpu, bios_boot_disk, 0, 8)
        put(cpu, active, 1, 32)
        put(cpu, reqptr_at, 0xBEEF)
        put(cpu, packet + 3, 0x7777)
        cpu.s[ES] = BASE
        cpu.put(BX, 16, packet)
        cpu.cf = 0
        far_call(cpu, strategy)
        assert (get(cpu, v86_seen), get(cpu, v86_seen + 2), get(cpu, v86_seen + 4)) == (0, packet, BASE), \
            "Strategy forwards its packet"
        assert get(cpu, packet + 3) == 0x7777 and get(cpu, reqptr_at) == 0xBEEF, \
            "forwarding Strategy stores nothing itself"
        assert cpu.get(SP, 16) == 0x0800 and not cpu.cf, "forwarding Strategy keeps the stack and the flags"
        put(cpu, bios_boot_disk, 1, 8)
        for entry_word, seen in ((BASE, 1), (0, 0xEEEE)):
            put(cpu, v86_entry + 2, entry_word)
            put(cpu, v86_seen, 0)
            cpu.put(DX, 16, 0x0080)
            cpu.put(SP, 16, 0x0800)
            cpu.push(0x7202, 16)
            cpu.push(BASE, 16)
            cpu.push(0, 16)
            cpu.ip = int13s
            try:
                cpu.run()
            except rm386.Halt:
                if cpu.ip != 1:
                    raise
            assert get(cpu, v86_seen) == seen, "INT 13h forwards only with an entry"
            assert cpu.get(SP, 16) == 0x0800 and bool(cpu.cf) == (seen == 1), \
                "INT 13h returns the VxD's carry on its caller's stack"
        put(cpu, bios_boot_disk, 0, 8)
        put(cpu, active, 0, 32)
        put(cpu, v86_entry, 0)
        put(cpu, ho_route_at, 0)
        cpu.s[ES] = BASE
        cpu.put(BX, 16, packet)
        far_call(cpu, strategy)
        assert (get(cpu, reqptr_at), get(cpu, reqptr_at + 2)) == (packet, BASE), \
            "DOS route Strategy saves the packet"
        put(cpu, body_calls, 0, 8)
        far_call(cpu, interrupt)
        assert get(cpu, body_calls, 8) == 1 and not get(cpu, rq_onstk, 8), \
            "DOS route Interrupt serves the packet"

        # A program's interrupt between DOS's Strategy and Interrupt, or inside Interrupt, makes
        # whole pairs of its own: each pair is served its own request, three deep.
        def pair_strategy(offset, iflag=1):
            cpu.s[ES] = BASE
            cpu.put(BX, 16, offset)
            cpu.iflag = iflag
            far_call(cpu, strategy)
            assert cpu.iflag == iflag, "Strategy gives the interrupt flag back"

        def pair_interrupt(nested=0):
            put(cpu, nest_left, nested, 8)
            far_call(cpu, interrupt)

        def noted():
            count = get(cpu, served_n)
            put(cpu, served_n, 0)
            return [get(cpu, served + at) for at in range(0, count, 2)]

        noted()
        for offset in (0x100, 0x200, 0x300, 0x400):
            pair_strategy(offset, offset & 0x100 and 1)
        for _ in range(4):
            pair_interrupt()
        assert noted() == [0x400, 0x300, 0x200, 0x100], "pairs between Strategy and Interrupt"
        put(cpu, nest_pkt, 0x500)
        pair_strategy(0x100)
        pair_interrupt(3)
        assert noted() == [0x100, 0x501, 0x502, 0x503, 0x502, 0x501, 0x100], "pairs inside Interrupt"
        assert not get(cpu, rq_onstk, 8), "the request stack is free again"
        put(cpu, nest_pkt, 0x600)
        pair_strategy(0x100)
        pair_strategy(0x200)
        pair_interrupt(2)
        pair_interrupt()
        assert noted() == [0x200, 0x601, 0x602, 0x601, 0x200, 0x100], "pairs between and inside"
        # A Strategy that no Interrupt follows: the next requests are still served their own.
        for offset in (0x710, 0x720, 0x730, 0x740, 0x750):
            pair_strategy(offset)
        pair_strategy(0x800)
        pair_interrupt()
        pair_strategy(0x810)
        pair_strategy(0x820)
        pair_interrupt()
        pair_interrupt()
        assert noted() == [0x800, 0x820, 0x810], "after requests that were given up"
        # Task 7.4-R: WIN.COM's real-mode 1606h comes outside any device call. A pair of the closed
        # route ends in its own Strategy and leaves nothing that DOS's route could take up: the
        # pointer and those put aside are as before, and the first pair after it is served its own.
        kept = lambda: [get(cpu, reqptr_at + at) for at in range(0, 16, 2)]
        before = kept()
        put(cpu, ho_route_at, closed_route)
        cpu.s[ES] = BASE
        cpu.put(BX, 16, packet)
        far_call(cpu, strategy)
        assert kept() == before and not get(cpu, rq_onstk, 8), "no half of a pair is left for 1606h"
        put(cpu, ho_route_at, 0)            # as 1606h does ("route reset at 1606h")
        pair_strategy(0xA00)
        pair_interrupt()
        assert noted() == [0xA00], "the first pair after 1606h"

        cpu = start("/WIN /WINVXD:31")
        call(cpu, install_hooks)
        cpu.mem[0x08 * 4:0x08 * 4 + 4] = (BASE << 16 | tick).to_bytes(4, "little")
        assert int.from_bytes(cpu.mem[0x19 * 4:0x19 * 4 + 4], "little") == (
            BASE << 16 | restart_entry), "WIN installs INT 19h"
        cpu.mem[0x413:0x415] = (1).to_bytes(2, "little")    # DOS's memory in KB: the vectors alone
        call(cpu, restart_entry, interrupt=True)
        for vector, offset in ((0x08, previous), (0x2F, previous), (0x19, 0)):
            assert int.from_bytes(cpu.mem[vector * 4:vector * 4 + 4], "little") == (
                BASE << 16 | offset), "WIN restores the saved vector at INT %02X" % vector
        assert not get(cpu, restarting, 8) and not get(cpu, stops), "WIN restart skips the DOS stop"

        # Record 0010, section 9: the letters of offered units stay until Windows has answered.
        def tick_syncs(cpu):
            before = get(cpu, cds_called, 8)
            call(cpu, tick, interrupt=True)
            return get(cpu, cds_called, 8) - before

        cpu = start("/WINVXD:31")
        assert tick_syncs(cpu) == 1, "DOS keeps the letters at each tick"
        put(cpu, gate_pass, 1, 8)
        assert not tick_syncs(cpu), "a letter is kept while the stop runs"
        put(cpu, gate_pass, 0, 8)
        before = get(cpu, cds_called, 8)
        assert send(cpu, 0x1605) == (BASE, sis), "letters fixture offer"
        assert get(cpu, cds_called, 8) == before, "an offered letter is kept at 1605h"
        for outcome in (0, 2, 3):
            put(cpu, phase, outcome, 8)
            assert not tick_syncs(cpu), "an offered letter is kept until Windows answers"
        put(cpu, forward + 2, 0x5000)
        assert tick_syncs(cpu) == 1, "the served units' letters follow Windows' answer"
        put(cpu, forward + 2, 0)
        put(cpu, phase, 1, 8)
        assert tick_syncs(cpu) == 1, "a declined offer gives the letters up"
        send(cpu, 0x1606)
        assert tick_syncs(cpu) == 1, "DOS keeps the letters again after Windows"
        cpu = start("/NOVXD /WINVXD:31")
        assert send(cpu, 0x1605) == old and get(cpu, cds_called, 8) == 1, \
            "without an offer the letters go before Windows reads them"

        for value in (30, 31):
            for outcome in ("pending", "stale", "prepared"):
                cpu = start(f"/WIN /WINVXD:{value}")
                assert not cpu.cf and get(cpu, own, 8) == 1, "WIN recorded"
                assert get(cpu, image_own, 8) == 4 | 8 and get(cpu, accessed, 8) == 1, "WIN passed before discovery"
                call(cpu, install_hooks)
                assert not get(cpu, hooks_called, 8), "WIN leaves DOS USB hooks inert"
                call(cpu, tick, interrupt=True)
                assert get(cpu, cds_called, 8) == 1 and not get(cpu, polls_called, 8), "WIN tick skips USB polling"
                assert send(cpu, 0x1605, dx=1) == old, "WIN standard mode chains"
                assert send(cpu, 0x1605) == (BASE, sis), "WIN offer"
                assert not get(cpu, stops), "WIN offer skips the DOS stop"
                assert get(cpu, disposition, 8) == 3, "WIN publishes a candidate"
                assert send(cpu, 0x1607) == old and get(cpu, gated, 8), "WIN 1607h chains"
                if outcome != "pending":
                    put(cpu, phase, 2, 8)
                if outcome == "stale":
                    put(cpu, echoed, 9, 32)
                send(cpu, 0x1606)
                send(cpu, 0x1606)
                assert not get(cpu, takes) and not get(cpu, owed, 8), "WIN returns without DOS start"
                assert not get(cpu, state, 8) and bool(get(cpu, gated, 8)) == (outcome == "stale"), (
                    "WIN offer revoked and gate closed on unsafe exit")
                if outcome == "stale":
                    assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, "unsafe WIN exit refuses second startup"

        cpu = start("/WINVXD:31")
        assert send(cpu, 0x1605) == (BASE, sis), "unsafe BDF offer"
        assert get(cpu, disposition, 8) == 1, "unsafe BDF starts DOS-eligible"
        put(cpu, phase, 4, 8)  # RDHO_EXIT
        put(cpu, phase + 12, 4, 32)  # RDHO_RESULT.pci[0] = RDHO_FENCED
        send(cpu, 0x1606)
        send(cpu, 0x1606)
        assert not get(cpu, takes) and get(cpu, gated, 8), "unsafe BDF cannot restart"
        assert not get(cpu, active, 32), "unsafe BDF result is consumed"
        assert said == b"\r\nOFF", "unsafe BDF: what DOS says after Windows"
        assert not get(cpu, gate_pass, 8), "unsafe BDF: the pass is given back"

        cpu = start("/WINVXD:30")
        assert send(cpu, 0x1605) == (BASE, sis), "Windows 3.0 offer"
        put(cpu, phase, 1, 8)
        words.update(on=b"SERVED", waits=3)
        cpu.put(BP, 16, 0x1357)
        send(cpu, 0x1606)
        assert get(cpu, takes) == 1 and said == b"\r\nSERVED", "the words after Windows 3.0"
        assert asked == [1] * 11, "the words are asked for after the restart, and waited for"
        assert cpu.get(BP, 16) == 0x1357 and cpu.get(AX, 16) == 0x1606, "the notice keeps the registers"
        send(cpu, 0x1606)
        assert len(asked) == 11 and said == b"\r\nSERVED", "one notice for a session"

        # No memory to offer: Windows starts without one, and what DOS says after it is kept.
        for args, start_owed, stopped in (("/WINVXD:30", 0, [1]), ("/WIN /WINVXD:30", 0, [0]),
                                          ("/WINVXD:30", 1, []), ("/NOVXD /WINVXD:30", 0, [])):
            cpu = start(args)
            put(cpu, xmsentry, 0, 32)
            put(cpu, stop_owed, start_owed, 8)
            assert send(cpu, 0x1605) == old and not cpu.get(CX, 16), "no memory: Windows starts without an offer"
            assert told == stopped, "no memory: the core is told, with no start owed"
            assert not get(cpu, active, 32) and get(cpu, cds_called, 8) == 1, "no memory: no offer, no letters"
            if not args.startswith("/NOVXD"):
                assert diagnostics[-1] == (
                    "shell: Windows starts in 386 enhanced mode: no memory to hand over USB\r\n"
                ), "no memory: its own line"
            words.update(on=b"SERVED")
            send(cpu, 0x1606)
            assert said == b"\r\nSERVED" and get(cpu, takes) == int(not args.startswith("/WIN ")), \
                "no memory: the words after Windows"

        # Too little for Windows with its driver: nothing is reserved, and Windows starts as with /NOVXD.
        for args in ("/WINVXD:31", "/WINVXD:30", "/NOVXD /WINVXD:31"):
            cpu = start(args)
            room["enough"] = False
            put(cpu, media_result, 0, 32)           # nor is the companion's drive asked about
            put(cpu, served_drive, 2, 8)
            assert send(cpu, 0x1605) == old and not cpu.get(CX, 16), "too little memory: Windows starts without an offer"
            assert room["asked"] == 1 and not reserved, "too little memory: nothing is reserved"
            assert not get(cpu, active, 32) and not get(cpu, handle), "too little memory: no offer"
            assert len(told) == int(not args.startswith("/NOVXD")), "too little memory: the core is told"
            words.update(on=b"SERVED")
            send(cpu, 0x1606)
            assert said == b"\r\nSERVED" and get(cpu, takes) == 1 and not get(cpu, gated, 8), \
                "too little memory: DOS serves USB again"
        # The loader's own drive still counts: DOS is about to stop serving it.
        cpu = start("/WINVXD:31", environment=b"\0\0\x01\0f:\\WINDOWS\\WIN386.EXE\0")
        room["enough"] = False
        put(cpu, served_drive, 5, 8)
        assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, "too little memory: a served loader refuses Windows"
        assert not get(cpu, stops) and not get(cpu, gated, 8) and not told, "too little memory: refused before the stop"
        assert diagnostics == ["shell: Windows not started: loader is on a drive served by RDCUDOS\r\n"], \
            "too little memory: the loader refusal E9h"
        cpu = start("/NOVXD /WINVXD:31")
        assert send(cpu, 0x1605) == old and room["asked"] == 1 and not reserved, "NOVXD: the memory is looked at alone"

        # Windows gave up before the VxD ran: no result, nothing touched, DOS serves USB again.
        for damaged_offset in (None, 1, 12):
            cpu = start("/WINVXD:31")
            assert send(cpu, 0x1605) == (BASE, sis), "aborted start offer"
            if damaged_offset is not None:
                put(cpu, phase + damaged_offset, 1, 8)
            send(cpu, 0x1606)
            assert get(cpu, takes) == int(damaged_offset is None) and \
                said == (b"" if damaged_offset is None else b"\r\nOFF"), "Windows gave up before its driver ran"
        cpu = start("/WINVXD:31")
        assert send(cpu, 0x1605) == (BASE, sis), "running offer"
        put(cpu, phase, 3, 8)
        send(cpu, 0x1606)
        assert not get(cpu, takes) and said == b"\r\nOFF", "a session that ran and gave no result keeps USB off"

        cpu = start("/WIN /WINVXD:31")
        put(cpu, class_result, 0, 32)
        assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, "WIN classification failure refuses Windows"
        assert not get(cpu, stops) and not get(cpu, gated, 8), "WIN failure reopens the gate"
        assert not get(cpu, owed, 8), "WIN failure owes no start"

        cpu = start("/WINVXD:31")
        put(cpu, late, 1, 8)
        put(cpu, rtc, 1, 8)
        assert send(cpu, 0x1605) == old and not get(cpu, active, 32), "failed stop made offer"
        assert cpu.get(CX, 16) == 1 and not get(cpu, running, 8), "failed stop refuses Windows"
        assert not get(cpu, gated, 8) and get(cpu, owed, 8) and not get(cpu, rtc_return, 8), "failed stop reopens DOS entry and owes a start"
        assert not get(cpu, mouse_ptr, 32) and not get(cpu, mouse_size), "failed stop did not publish mouse"
        assert diagnostics == ["shell: Windows not started: APM stop did not complete\r\n"], "failed stop E9h line"
        send(cpu, 0x1606)
        assert not get(cpu, takes), "failed stop does not authorize a restart"

        cpu = start("/WINVXD:31")
        # The image returns IDLE for an oversized settings table.
        for reason, line in (("IDLE", None),
                             ("BIOS_COUNT", "BIOS disk table too large"),
                             ("BIOS_GEOM", "BIOS disk geometry out of range"),
                             ("BIOS_HEADS", "BIOS disk geometry has zero heads"),
                             ("BIOS_CAPACITY", "served BIOS disk has zero capacity")):
            diagnostics.clear()
            put(cpu, snap_result, int(results[reason]) if line else 0, 32)
            assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, "failed snapshot refuses Windows"
            assert not get(cpu, stops) and not get(cpu, gated, 8), "failed snapshot leaves DOS serving"
            assert not get(cpu, active, 32), "failed snapshot has no offer"
            expected = ["shell: Windows not started: " + line + "\r\n"] if line else []
            assert diagnostics == expected, "BIOS snapshot refusal E9h line"
        put(cpu, snap_result, int(results["SNAPSHOT"]), 32)
        assert send(cpu, 0x1605) == (BASE, sis), "snapshot retry offers normally"

        trailer = b"PATH=C:\\DOS\0TEMP=C:\\TEMP\0\0\x01\0"
        served_loader = b"f:\\WINDOWS\\WIN386.EXE\0"
        for reason, environment, paragraphs in (
                ("served loader", trailer + served_loader, 4),
                ("served loader", b"\0\0\x01\0" + served_loader, 4),
                ("one-character served loader", b"A=12345\0\0\x01\0F:\\W\0", 1),
                ("terminal MCB with a served loader", trailer + served_loader, 4)):
            signature = b"Z" if reason == "terminal MCB with a served loader" else b"M"
            cpu = start("/WINVXD:31", environment=environment, env_paragraphs=paragraphs,
                        mcb_signature=signature)
            put(cpu, rtc, 1, 8)
            put(cpu, served_drive, 5, 8)
            assert send(cpu, 0x1605) == old and cpu.get(CX, 16) == 1, reason + " refuses Windows"
            assert not get(cpu, stops) and not get(cpu, gated, 8), "loader refusal before stop"
            assert not get(cpu, running, 8) and not get(cpu, active, 32), "loader refusal has no offer"
            assert not get(cpu, rtc_return, 8), "loader refusal leaves the RTC in DOS"
            line = "Windows not started: loader is on a drive served by RDCUDOS\r\n"
            assert diagnostics == ["shell: " + line], "loader refusal E9h"
            assert screen == ["RDCUDOS: " + line], "loader refusal screen"
            send(cpu, 0x1606)
            assert not get(cpu, takes), "loader refusal needs no restart"

        for reason, environment, options in (
                ("non-served loader", trailer + b"D:\\WINDOWS\\WIN386.EXE\0", {}),
                ("missing PSP", trailer + served_loader, {"psp": 0}),
                ("missing environment", None, {}),
                ("unreadable environment", trailer + served_loader, {"env_segment": 0xA000}),
                ("terminal MCB with no drive", trailer + b"F:WIN386.EXE\0", {"mcb_signature": b"Z"}),
                ("free MCB", trailer + served_loader, {"mcb_owner": 0}),
                ("invalid MCB signature", trailer + served_loader, {"mcb_signature": b"X"}),
                ("MCB ending past A000h", trailer + served_loader, {"env_segment": 0x9FFD}),
                ("oversized environment block", trailer + served_loader, {"env_paragraphs": 0x1000}),
                ("missing count word", b"A=" + b"1" * 11 + b"\0\0" + served_loader, {"env_paragraphs": 1}),
                ("zero count word", b"\0\0\0\0" + served_loader, {}),
                ("no drive letter", trailer + b"WIN386.EXE\0", {}),
                ("UNC loader", trailer + b"\\\\SERVER\\SHARE\\WIN386.EXE\0", {}),
                ("drive-relative loader", trailer + b"F:WIN386.EXE\0", {}),
                ("empty loader name", trailer + b"F:\\\0", {}),
                ("unterminated loader name", (trailer + served_loader[:-1]).ljust(64, b"X"), {}),
                ("unterminated environment", b"A" * 64, {})):
            cpu = start("/WINVXD:31", environment=environment, **options)
            put(cpu, served_drive, 5, 8)
            assert send(cpu, 0x1605) == (BASE, sis), reason + " allows Windows"
            assert not screen, reason + " has no screen refusal"
            call(cpu, loader_drive)
            expected_drive = 3 if reason == "non-served loader" else 0xFF
            assert cpu.get(AX, 8) == expected_drive, reason + " loader drive"

        cpu = start("/WINVXD:31", linear=0xA0000)
        assert not cpu.cf and not get(cpu, target, 8), "high DOS driver keeps the compatibility path"
        assert send(cpu, 0x1605) == old and get(cpu, stops) == 1, "high DOS driver stops without an offer"
        assert diagnostics[-1] == (
            "shell: Windows starts in 386 enhanced mode: the USB controllers handed over\r\n"
        ), "DOS keeps the hand-over log"
        send(cpu, 0x1606)
        assert get(cpu, takes) == 1, "high DOS driver restarts without an offer"

        cpu = start("/WIN /WINVXD:31")
        put(cpu, target, 0, 8)
        assert send(cpu, 0x1605) == old and not get(cpu, stops), "WIN without offer leaves controllers off"
        assert diagnostics == [
            "shell: Windows starts in 386 enhanced mode: no USB controllers started or handed over\r\n"
        ], "WIN without offer log"

        cpu = start("/NOVXD /WINVXD:31")
        seed_route(cpu)
        assert send(cpu, 0x1605) == old and not get(cpu, active, 32), "/NOVXD has no offer"
        check_stopped_route(cpu)

        cpu = start("/WIN /WINVXD:31")
        put(cpu, extent_bytes, get(cpu, extent_bytes) - 1)
        seed_route(cpu)
        assert send(cpu, 0x1605) == old and not get(cpu, active, 32), "invalid extent has no offer"
        assert get(cpu, ho_route_at) == closed_route, "Windows without an offer closes the block route"

        # A /WINVXD:30 left from Windows 3.0 (record 0010, section 22.7): Windows 3.1
        # gets the 3.1 image where it was beside the 3.0 one, else no offer.
        for present in (False, True):
            beside[:] = [True] if present else []
            del opened[:], closed[:]
            cpu = start("/winvxd:30")
            assert opened == [rb"C:\RDCU\RDCUENH.386"], "the 3.1 image looked for beside the driver"
            assert closed == ([5] if present else []), "its handle closed, once, where it was given"
            beside.clear()
            put(cpu, seq, 0xFFFFFFFF, 32)
            put(cpu, snap_source, 0x12340001, 32)
            seed_route(cpu)
            put(cpu, flip, 1)
            if not present:                             # a check of the companion's drive would refuse
                put(cpu, media_result, 0, 32)
                put(cpu, served_drive, 2, 8)            # C:, the images' drive
            assert send(cpu, 0x1605, version=0x030A) == ((BASE, sis) if present else old), "3.1 offer"
            assert bool(get(cpu, active, 32)) == present, "3.0 image kept from Windows 3.1"
            line = "/WINVXD:30: 3.1 image" if present else "/WINVXD:30: no 3.1 image"
            assert any(line in said for said in diagnostics), "3.1 image line"
            assert get(cpu, target, 8) == (2 if present else 0), "3.1 target"
            assert get(cpu, block + 13, 8) == (2 if present else 0), "3.1 target in the offer"
            assert cpu.get(CX, 16) == 0 and get(cpu, stops) == 1, "Windows 3.1 starts, after the DOS stop"
            if present:
                at = get(cpu, sis + 6)
                name = cpu.s[CS] * 16 + at
                assert at == path and bytes(cpu.mem[name:cpu.mem.index(0, name)]) == rb"C:\RDCU\RDCUENH.386", \
                    "the 3.1 image named to Windows"
            send(cpu, 0x1606)
            assert get(cpu, takes) == 1, "the controllers taken back after Windows 3.1"
            put(cpu, served_drive, 0xFF, 8)
            # Windows 3.0 again, with no new load of the driver: its own image again.
            assert send(cpu, 0x1605, version=0x0300) == (BASE, sis), "3.0 offer after 3.1"
            assert get(cpu, block + 13, 8) == 1 == get(cpu, target, 8), "3.0 target after 3.1"
            name = cpu.s[CS] * 16 + path
            assert bytes(cpu.mem[name:cpu.mem.index(0, name)]) == rb"C:\RDCU\RDCUW30.386", \
                "the 3.0 image named again"
            send(cpu, 0x1606)
            if present:                                 # a later Windows than 3.1 gets the 3.1 image too
                assert send(cpu, 0x1605, version=0x0400) == (BASE, sis), "offer to a later Windows"
                assert get(cpu, block + 13, 8) == 2, "3.1 target for a later Windows"
                send(cpu, 0x1606)

        # both changes at once: with the pair with the bridge installed, a /WINVXD:30 left
        # from Windows 3.0 offers Windows 3.1 the 3.1 image of that pair
        for present in (False, True):
            companions.clear()
            companions.add(b"C:\\RDCU\\RDCUW30B.386")
            if present:
                companions.add(b"C:\\RDCU\\RDCUENHB.386")
            looked.clear()
            del closed[:]
            cpu = start("/winvxd:30")
            assert looked == [rb"C:\RDCU\RDCUW30B.386", rb"C:\RDCU\RDCUENHB.386"], "both bridge images looked for"
            assert closed == [5] * (2 if present else 1), "each bridge image found is closed once"
            assert send(cpu, 0x1605, version=0x030A) == ((BASE, sis) if present else old), "3.1 offer, bridge pair"
            if present:
                name = cpu.s[CS] * 16 + get(cpu, sis + 6)
                assert bytes(cpu.mem[name:cpu.mem.index(0, name)]) == rb"C:\RDCU\RDCUENHB.386", \
                    "the 3.1 image with the bridge named"
                send(cpu, 0x1606)
                assert send(cpu, 0x1605, version=0x0300) == (BASE, sis), "3.0 offer after 3.1, bridge pair"
                name = cpu.s[CS] * 16 + path
                assert bytes(cpu.mem[name:cpu.mem.index(0, name)]) == rb"C:\RDCU\RDCUW30B.386", \
                    "the 3.0 image with the bridge named again"
                send(cpu, 0x1606)
        companions.clear()

        # record 0054: the image with the bridge is named where it is installed and /NOBT
        # is not given; the plain one otherwise
        for value, plain, bridged in ((30, b"RDCUW30.386", b"RDCUW30B.386"),
                                      (31, b"RDCUENH.386", b"RDCUENHB.386")):
            for switches, there, named, asked_for in (
                    ("", True, bridged, True), ("", False, plain, True), (" /NOBT", True, plain, False)):
                companions.clear()
                looked.clear()
                if there:
                    companions.add(b"C:\\RDCU\\" + bridged)
                cpu = start(f"/WINVXD:{value}{switches}")
                assert not cpu.cf and send(cpu, 0x1605) == (BASE, sis), "bridge image offer"
                assert cpu.mem[BASE * 16 + path:].split(b"\0", 1)[0] == b"C:\\RDCU\\" + named, (
                    "image named for %d%s, bridge image %s" % (value, switches, "there" if there else "absent"))
                assert bool(looked) == asked_for, "the bridge image looked for"
        # both bridge images there, /WINVXD:30 left from Windows 3.0: 3.1 gets its bridge image
        companions.clear()
        companions.update((b"C:\\RDCU\\RDCUW30B.386", b"C:\\RDCU\\RDCUENHB.386"))
        cpu = start("/winvxd:30")
        put(cpu, seq, 0xFFFFFFFF, 32)
        put(cpu, snap_source, 0x12340001, 32)
        seed_route(cpu)
        put(cpu, flip, 1)
        assert send(cpu, 0x1605, version=0x030A) == (BASE, sis), "3.1 bridge offer"
        name = cpu.s[CS] * 16 + get(cpu, sis + 6)
        assert bytes(cpu.mem[name:cpu.mem.index(0, name)]) == rb"C:\RDCU\RDCUENHB.386", \
            "the 3.1 bridge image named to Windows"
        send(cpu, 0x1606)
        companions.clear()

        # Windows 3.0 without /WINVXD:30: nothing is offered, and a later Windows 3.1 is
        # offered the image as before.
        for args in ("/WINVXD:31",):
            companions.clear()
            companions.add(b"C:\\RDCU\\RDCUENH.386")
            cpu = start(args)
            seed_route(cpu)
            assert send(cpu, 0x1605, version=0x0300) == old and not get(cpu, active, 32), "3.0 has no offer"
            assert cpu.get(CX, 16) == 0 and get(cpu, stops) == 1, "Windows 3.0 starts, after the DOS stop"
            send(cpu, 0x1606)
            assert send(cpu, 0x1605, version=0x030A) == (BASE, sis), "3.1 offer after a 3.0 without one"
            send(cpu, 0x1606)
        companions.clear()
        # The loader's own drive still counts where 3.0 is offered nothing.
        cpu = start("/WINVXD:31", environment=b"\0\0\x01\0f:\\WINDOWS\\WIN386.EXE\0")
        put(cpu, served_drive, 5, 8)
        assert send(cpu, 0x1605, version=0x0300) == old and cpu.get(CX, 16) == 1, "3.0: a served loader refuses Windows"
        assert not get(cpu, stops) and not get(cpu, gated, 8), "3.0: refused before the stop"
        assert diagnostics == ["shell: Windows not started: loader is on a drive served by RDCUDOS\r\n"], \
            "3.0: the loader refusal E9h"

    exercise(transfer, config, int2f, options, give, take, init_policy, hooks, timer, "enhanced-handover")
    for trace in (False, True):
        exercise(transfer, config, int2f, options, give, take, init_policy, hooks, timer,
                 "live-handover" + ("-trace" if trace else ""), transfer_case="all", trace=trace)
    xms_alterations = (
        ("offer-without-the-proof", "Another physical address",
         "        cmp eax, RDCU_TR_HO_DMA_PROVED\n        jne .unwind\n", "",
         "Another physical address: offer chain"),
        ("prove-it-once", "Marks of an earlier start", "        cmp byte [ho_dma_busy], 3", "        cmp byte [ho_dma_busy], 2",
         "Marks of an earlier start: offer chain"),
        ("refuse-a-clean-windows-30", "Clean exit of Windows 3.0", "        cmp word [cs:ho_dma_handle], 0\n        je .bad\n",
         "        cmp byte [cs:ho_target], RDHO_WIN31\n        jne .bad\n        cmp word [cs:ho_dma_handle], 0\n        je .bad\n",
         "Clean exit of Windows 3.0: XMS call sequence"),
        ("mark-the-first-page-alone", "Clean exit", "        loop .mark", "", "Clean exit: offer chain"),
        ("mark-the-block's-start", "Clean exit", "        mov [si+12], ecx", "        mov dword [si+12], 0",
         "Clean exit: offer chain"),
        ("forget-a-refused-move", "Refused XMS move", "        dec ax\n        jnz .unwind", "",
         "Refused XMS move: offer chain"),
        ("keep-failed-lock", "lock failure", "        jne .unwind\n        mov byte [cs:ho_dma_locked], 1",
         "        mov byte [cs:ho_dma_locked], 1", "lock failure: gate closed during retry free"),
        ("skip-dma-alignment", "align XMS base", "        and eax, 0FFFFF000h", "", "align XMS base: offer chain"),
        ("ignore-unlock-failure", "failed unlock", "        jne .failed\n        mov byte [cs:ho_dma_locked], 0",
         "        mov byte [cs:ho_dma_locked], 0", "failed unlock: XMS call sequence"),
        ("release-running", "Running retains lock", "RDHO_RUNNING\n        jae .stop", "RDHO_RUNNING\n        ja .stop",
         "Running retains lock: XMS call sequence"),
        ("retain-pending", "Pending releases", "        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING\n        jae .stop",
         "        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING\n        jae .stop\n"
         "        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_PENDING\n        je .stop",
         "Pending releases: XMS call sequence"),
        ("release-stale", "stale generation retains lock", "        cmp eax, [cs:ho_result + RDHO_RESULT.generation]\n        jne .stop",
         "        cmp eax, [cs:ho_result + RDHO_RESULT.generation]", "stale generation retains lock: XMS call sequence"),
        ("release-changed-payload", "changed payload retains lock", "        jne .changed\n        inc bx",
         "        inc bx", "changed payload retains lock: XMS call sequence"),
        ("retain-prepared", "Prepared releases", "RDHO_RUNNING\n        jae .stop", "RDHO_PREPARED\n        jae .stop",
         "Prepared releases: XMS call sequence"),
        ("retain-declined", "Declined releases",
         "RDHO_RUNNING\n        jae .stop", "RDHO_DECLINED\n        jae .stop", "Declined releases: XMS call sequence"),
        ("lose-cleanup-pending", "failed unlock", ".queue_cleanup:\n        mov byte [cs:ho_dma_pending], 1",
         ".queue_cleanup:", "failed unlock: cleanup pending state"),
        ("unlock-again-on-retry", "failed free", "        je .free\n        mov dx, [cs:ho_dma_handle]",
         "        mov dx, [cs:ho_dma_handle]", "failed free: retry XMS call sequence"),
        ("queue-stale-cleanup", "stale generation retains lock", ".stop:  stc\n.clear:",
         ".stop:  mov byte [cs:ho_dma_pending], 1\n        stc\n.clear:", "stale generation retains lock: cleanup pending state"),
        ("reopen-before-free", "repeated failure", "        call rdcu_ho_dma_release\n        jc .out",
         "        call rdcu_ho_take\n        call rdcu_ho_dma_release\n        jc .out",
         "repeated failure: gate closed during retry free"),
        ("lose-unpublished-cleanup", "unpublished reservation", "        jne .queue_cleanup",
         "", "unpublished reservation: cleanup pending state"),
        ("retry-while-dma-busy", "busy retry", "        cmp byte [cs:ho_dma_busy], 0\n        jne .out",
         "", "busy retry: no XMS calls"),
        ("take-after-failed-release", "repeated failure", "        call rdcu_ho_dma_release\n        jc .out",
         "        call rdcu_ho_dma_release", "repeated failure: second WIN refused"),
        ("release-after-refused-revoke", "stale generation retains lock",
         "        jc .done\n        call rdcu_ho_dma_release", "        call rdcu_ho_dma_release",
         "stale generation retains lock: XMS call sequence"),
        ("release-without-terminal-proof", "Unpublished terminal proof",
         "        cmp byte [cs:ho_result + RDHO_RESULT.terminal], RDHO_EXIT_SAFE\n        jne .bad",
         "", "Unpublished terminal proof: XMS call sequence"),
        ("release-without-irq-proof", "Unproved IRQ disposition",
         "        mov ax, RDHO_CLEAN | RDHO_IRQ_PROVED",
         "        mov ax, RDHO_CLEAN", "Unproved IRQ disposition: XMS call sequence"),
        ("restart-terminal-fence", "Fenced terminal result",
         "        mov ax, RDHO_CLEAN | RDHO_IRQ_PROVED",
         "        mov ax, 4", "Fenced terminal result: XMS call sequence"),
        ("accept-fence-with-irq-proof", "Fenced result with IRQ proof",
         "        mov ax, RDHO_CLEAN | RDHO_IRQ_PROVED",
         "        mov ax, 4 | RDHO_IRQ_PROVED", "Fenced result with IRQ proof: XMS call sequence"),
        ("accept-a-virtualized-line", "Row with a virtualized line",
         "        mov ax, RDHO_CLEAN | RDHO_IRQ_PROVED",
         "        mov ax, 200h | RDHO_CLEAN | RDHO_IRQ_PROVED", "Row with a virtualized line: XMS call sequence"),
        ("accept-a-partial-result", "Eligible row without an answer",
         ".want:  cmp [cs:bx], eax", ".want:  cmp dword [cs:bx], 0\n        je .more\n        cmp [cs:bx], eax",
         "Eligible row without an answer: XMS call sequence"),
        ("accept-an-extraneous-row", "Extraneous terminal row",
         "        jnc .want\n", "        jnc .more\n", "Extraneous terminal row: XMS call sequence"),
        ("want-an-answer-of-every-row", "No eligible row",
         "        jnc .want\n", "", "No eligible row: XMS call sequence"),
        ("lose-xms-guard", "Declined releases", "        mov [cs:apm_noxms], al",
         "        mov byte [cs:apm_noxms], 0", "restore XMS guard"),
    )
    for op, size_arg in (("08", "                     ; the free memory: AX the largest block, DX all, in KB"), ("09", "\n        mov edx, [cs:ho_block + RDHO_BLOCK.dma_bytes]\n        shr edx, 10\n        add dx, 4"), ("0C", ""),
                         ("0D", ""), ("0A", "")):
        setup = f"        mov ah, {op}h{size_arg}\n"
        xms_alterations += ((f"unguarded-xms-{op}", "Prepared releases", setup + "        call rdcu_ho_dma_xms",
                             setup + "        call far [cs:xmsentry]", f"guard XMS {op}h"),)

    xms_alterations = tuple((transfer, *alteration) for alteration in xms_alterations) + (
        (give, "no-memory-for-windows-30", "Clean exit of Windows 3.0",
         "        call rdcu_ho_dma_reserve        ; with /NOVXD the memory is looked at alone\n",
         "        cmp byte [cs:ho_target], RDHO_WIN31\n        jne .poor\n        call rdcu_ho_dma_reserve\n.poor:\n",
         "aligned DMA offer"),
        (give, "lose-refused-give-cleanup", "refused give",
         "        mov byte [cs:ho_dma_pending], 1\n.released:", ".released:",
         "refused give: cleanup pending state"),
        (transfer, "retry-while-windows-runs", "offerless exit retry",
         "        cmp byte [cs:win_on], 0\n        jne .out\n        cmp byte [cs:ho_dma_busy], 0",
         "        cmp byte [cs:ho_dma_busy], 0", "offerless exit retry: exit order"),
        (int2f, "free-before-revoke", "offerless exit retry",
         "        call rdcu_in13_reset            ; issue 0006: a BIOS disk call Windows left inside the counting stub\n",
         "        call rdcu_in13_reset\n        call rdcu_ho_dma_retry\n", "offerless exit retry: exit order"),
        (int2f, "retry-at-multiplex", "failed unlock", "        jae rdcu_mx",
         "        jb .w\n        call rdcu_ho_dma_retry\n        jmp rdcu_mx", "multiplex entry: no XMS calls"),
    )
    retry = "        call rdcu_ho_dma_retry"
    publish = "        call rdcu_ho_publish"
    xms_alterations += (
        (transfer, "drop-release-es-save", "enhanced retry",
         "        push es\n        call rdcu_ho_dma_release_inner\n        jc .done\n"
         "        mov byte [cs:ho_dma_pending], 0\n.done:  pop es\n        pop ds",
         "        call rdcu_ho_dma_release_inner\n        jc .done\n"
         "        mov byte [cs:ho_dma_pending], 0\n.done:  pop ds", "enhanced retry: SIS previous link"),
        (int2f, "retry-after-publish", "enhanced retry",
         f"{retry}\n%if RDCU_API_V09\n        call s14_session_end\n%endif\n%ifdef RDCU_TEST_HO20",
         "%if RDCU_API_V09\n        call s14_session_end\n%endif\n%ifdef RDCU_TEST_HO20",
         "enhanced retry: retry chain"),
    )
    for original, name, case, old, new, expected in xms_alterations:
        source = "\n".join(original)
        assert source.count(old) == 1, name
        changed = source.replace(old, new)
        if ".more\n" in new:
            step = "        add bx, 4\n        cmp bx, ho_result + RDHO_RESULT_size\n        jb .row"
            assert changed.count(step) == 1, name
            changed = changed.replace(step, ".more:" + step[6:])
        if name == "retry-after-publish":
            assert changed.count(publish) == 1
            changed = changed.replace(publish, f"{publish}\n{retry}")
        changed = changed.splitlines()
        try:
            exercise(changed if original is transfer else transfer, config,
                     changed if original is int2f else int2f, options,
                     changed if original is give else give, take,
                     init_policy, hooks, timer, name, transfer_case=case)
        except AssertionError as error:
            if str(error) != expected:
                raise
            print(f"initmodel: {name} rejected by {error}")
        else:
            raise AssertionError(f"{name}: altered live hand-over passed")
    print(f"initmodel: live hand-over passed, {len(xms_alterations)} altered copies rejected")
    alterations = (
        ("drop-chain", transfer, "        mov [cs:ho_next], bx", "SIS previous link"),
        ("omit-reset-at-1605", int2f, ".give:  mov word [cs:ho_route], RDCU_ROUTE_DOS",
         "route reset before the 1605h stop"),
        ("repeat-reset-at-publish", transfer, "        rep stosd", "stop's closed route survives 1605h"),
        ("keep-control-at-exit", transfer, "        mov word [cs:ho_route], RDCU_ROUTE_DOS", "route reset at 1606h"),
        ("drop-mouse-segment", transfer, "        mov word [cs:ho_block + RDHO_HEADER.mouse + RDHO_FAR.segment], cs", "mouse block segment"),
        ("mouse-segment-from-ds", transfer, "        mov word [cs:ho_block + RDHO_HEADER.mouse + RDHO_FAR.segment], cs", "mouse block segment"),
        ("mouse-segment-from-es", transfer, "        mov word [cs:ho_block + RDHO_HEADER.mouse + RDHO_FAR.segment], cs", "mouse block segment"),
        ("keep-mouse-pointer", transfer, "        mov [cs:ho_block + RDHO_HEADER.mouse], eax", "mouse descriptor retired"),
        ("reuse-generation", give, "        inc dword [cs:ho_sequence]", "SIS return"),
        ("keep-offered", transfer, ".clear: mov byte [cs:ho_block + RDHO_HEADER.state], RDHO_REVOKED", "offer revoked"),
        ("ignore-win-range", config, "        jnz .range", "WIN range refusal before controller access"),
        ("retain-transfer-count", request, "        mov word [es:bx+12h], 0         ; nothing moved", "empty or busy request clears transfer count"),
        ("clear-every-count", request, "        mov al, [es:bx+2]", "media check guard byte is unchanged"),
        ("closed-strategy-stores-reqptr", request, "        jne .closed", "closed Strategy answers not ready"),
        ("closed_route_reads_reqptr_in_interrupt", request,
         "        jne .closed                     ; its Strategy answered the packet", "closed Interrupt does nothing"),
        ("strategy-never-forwards", request, "        je .nready", "Strategy forwards its packet"),
        ("strategy-does-not-save-the-packet", request, "        mov [cs:reqptr], bx", "DOS route Strategy saves the packet"),
        ("strategy-does-not-save-its-segment", request, "        mov [cs:reqptr+2], es", "DOS route Strategy saves the packet"),
        ("strategy-puts-nothing-aside", request, "        call req_keep", "pairs between Strategy and Interrupt"),
        ("only-one-pair-put-aside", request, "        mov si, 10", "pairs between Strategy and Interrupt"),
        ("older-request-brought-back-first", request, ".one:   mov ax, [cs:reqptr+si+4]", "pairs between Strategy and Interrupt"),
        ("closed-strategy-puts-aside", request, "        jne .closed", "no half of a pair is left for 1606h"),
        ("block-not-taken-before-its-pointer", request, "        xchg al, [cs:devbusy]           ; from an interrupt between the two would change it", "a request made as another takes the block"),
        ("nested-interrupt-brings-nothing-back", request, "        call req_back   ; nested", "pairs inside Interrupt"),
        ("int13-never-forwards", request, "        je .here", "INT 13h forwards only with an entry"),
        ("omit-closed-route", int2f,
         "        inc byte [cs:ho_route]          ; DOS to closed: Windows starts (record 0010, section 21.2)",
         "stop's closed route survives 1605h"),
        ("wrong-no-offer-log", give, "        mov si, e9_hno_offer", "WIN without offer log"),
        ("omit-win-restart-hook", hooks, "        call rdcu_rst_hook", "WIN installs INT 19h"),
        ("stop-on-win-restart", restart, "        jnz .x", "WIN restart skips the DOS stop"),
        ("ignore-conflict", config, "        je .conflict", "INIT refusal before controller access"),
        ("ignore-init-refusal", init_policy, "        jc init_fail", "INIT refusal before controller access"),
        ("omit-win-image-option", config, "        or byte [p_own], SW_WIN", "WIN passed before discovery"),
        ("hook-dos-in-win", hooks, "        jnz .winonly", "WIN leaves DOS USB hooks inert"),
        ("poll-in-win", timer, "        jnz .x", "WIN tick skips USB polling"),
        ("stop-in-win", give, "        jnz .offer", "WIN offer skips the DOS stop"),
        ("start-on-win-return", take, "        jnz .winonly", "WIN returns without DOS start"),
        ("owe-start-on-win-failure", give, "        jnz .open", "WIN failure owes no start"),
        ("publish-a-declined-offer", transfer,
         ("        cmp byte [cs:ho_dma_declined], 0        ; so it is with /NOVXD too\n        jne .done\n", ""), "compatibility chain"),
        ("start-chain-mode", int2f, ".start: push dx", "start uses incoming mode"),
        ("exit-chain-mode", int2f, ".end:   push dx", "exit uses incoming mode"),
        ("ignore-snapshot-failure", give, "        je .captured", "failed snapshot refuses Windows"),
        ("reuse-geometry-diagnostic", give,
         "e9_hbios        dw e9_hcount, e9_hgeom, e9_hheads, e9_hcapacity ; rdcutest.h order",
         "BIOS snapshot refusal E9h line"),
        ("ignore-stop-failure", int2f, "        jc .refuse", "media refusal chain"),
        ("skip-classification", give, "        mov al, RDCU_TA_HO_CLASSIFY", "classified PCI row before publication"),
        ("snapshot-after-stop", give, "        call apm_run", "pre-stop settings snapshot"),
        ("classify-before-stop", give, "        call apm_run", "SIS return"),
        ("classify-after-publication", give, "        mov al, RDCU_TA_HO_CLASSIFY", "SIS return"),
        ("classify-with-pass-closed", give, "        mov al, RDCU_TA_HO_CLASSIFY", "SIS return"),
        ("ignore-classification-failure", give, "        cmp eax, RDCU_TR_HO_CLASSIFIED",
         "failed classification refuses Windows"),
        ("reserve-with-too-little", transfer, ("        cmp eax, RDCU_TR_HO_MEMORY_OK\n        jne .decline\n", ""),
         "too little memory: Windows starts without an offer"),
        ("weigh-the-largest-twice", transfer, ("RDHO_BLOCK.tables_phys + 2], dx", "RDHO_BLOCK.tables_phys + 2], ax"),
         "the free XMS the core weighs"),
        ("reserve-under-novxd", transfer,
         ("        jne .decline\n        test byte [cs:ho_switches], RDHO_SW_NOVXD\n        jnz .decline\n", "        jne .decline\n"),
         "compatibility chain"),
        ("aside-without-the-loader-check", give,
         ("        mov byte [cs:ho_dma_declined], 1        ; the loader's drive alone is asked about\n        call rdcu_ho_media\n",
          "        mov byte [cs:ho_dma_declined], 1        ; the loader's drive alone is asked about\n        clc\n"),
         "3.0: a served loader refuses Windows"),
        ("usb-off-after-an-aborted-start", transfer,
         ("RDHO_RUNNING\n        jae .stop\n",
          "RDHO_RUNNING\n        jae .stop\n        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_PENDING\n        je .stop\n"),
         "WIN offer revoked and gate closed on unsafe exit"),
        ("companion-asked-without-an-offer", give,
         ("        cmp byte [cs:ho_dma_declined], 0\n        je .image\n", "        jmp short .image\n"),
         "too little memory: Windows starts without an offer"),
        ("loader-not-asked-without-an-offer", give,
         ("        test byte [cs:ho_switches], RDHO_SW_NOVXD\n        jnz .stop\n",
          "        cmp byte [cs:ho_dma_declined], 0\n        jne .stop\n"),
         "too little memory: a served loader refuses Windows"),
        ("decline-untold", give, "        mov al, RDCU_TA_HO_DECLINED", "no memory: the core is told, with no start owed"),
        ("decline-with-a-start-owed", give, "        jne .declined_say", "a start owed is not made as Windows starts"),
        ("ignore-owed-start", give, "        jne .owed", "owed start refuses Windows"),
        ("skip-usb-boot-guard", int2f, "        call rdcu_ho_refuse", "USB boot refusal chain"),
        ("gate-after-stop-refusal", give, "        jmp short .reopen", "failed stop reopens DOS entry and owes a start"),
        ("skip-media", give, "        jc .snap_late", "media refusal chain"),
        ("media-after-stop", give, "        call rdcu_ho_media", "media check before stop"),
        ("media-wrong-diagnostic", give, "        mov si, e9_hmedia", "media refusal E9h"),
        ("media-ignore-current-drive", give, "        mov al, [cs:ho_drive]", "media refusal chain"),
        ("media-skip-cli", give, ("        cli\n        push ax\n", "        push ax\n"), "media refusal E9h"),
        ("loader-skip-cli", give, ("        cli\n        jmp short .loader\n", "        jmp short .loader\n"),
         "too little memory: a served loader refuses Windows"),
        ("media-skip-uppercase", give, "        and al, 0DFh", "media refusal E9h"),
        ("media-ignore-loader", give, "        call rdcu_ho_loader_drive", "served loader refuses Windows"),
        ("media-reject-terminal-mcb", give, "        cmp dl, 'Z'", "terminal MCB with a served loader refuses Windows"),
        ("media-ignore-mcb-signature", give, "        cmp dl, 'Z'", "invalid MCB signature allows Windows"),
        ("media-ignore-mcb-owner", give, ".mcb:   cmp word [es:1], 0", "free MCB allows Windows"),
        ("media-ignore-mcb-end", give, "        cmp dx, 0A000h", "MCB ending past A000h allows Windows"),
        ("media-ignore-root-separator", give, "        cmp word [es:di+4], 5C3Ah", "terminal MCB with no drive allows Windows"),
        ("media-ignore-environment-count", give, "        cmp word [es:di+1], 0", "zero count word allows Windows"),
        ("media-skip-first-name-byte", give, "        add di, 6", "one-character served loader refuses Windows"),
        ("media-ignore-path-bound", give, "        repne scasb", "unterminated loader name allows Windows"),
        ("media-skip-screen", give, "        int 21h", "media refusal screen"),
        ("restart-unsafe-bdf", transfer, "        je .terminal",
         "unsafe BDF cannot restart"),
        ("trust-damaged-prepared", transfer,
         ("RDHO_RUNNING\n        jae .stop\n",
          "RDHO_RUNNING\n        jae .stop\n        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_PREPARED\n        je .ok\n"),
         "prepared restarts only untouched offers"),
        ("trust-damaged-decline", transfer, "        jne .changed", "decline restarts only untouched offers"),
        ("keep-result-generation", transfer, "        mov [cs:ho_result + RDHO_RESULT.generation], eax", "result generation retired"),
        ("letters-cleared-at-1605", give, "        mov si, e9_h1", "an offered letter is kept at 1605h"),
        ("letters-cleared-by-a-tick", timer, "        call rdcu_ho_letters",
         "a letter is kept while the stop runs"),
        ("letters-cleared-before-the-answer", transfer, "        je .sync",
         "an offered letter is kept until Windows answers"),
        ("probe-in-the-result-area", transfer,
         ("ho_move         times 20 db 0           ; the XMS move of the memory's proof, and its four bytes\n",
          "ho_move         equ ho_result\n"), "a refused start leaves the result area as it was"),
        ("call-an-unpublished-entry", transfer,
         ("        cmp dword [cs:ho_active], 0\n        je .x\n", ""), "a stray entry is not called"),
        ("letters-kept-from-windows", transfer, "        cmp word [cs:ho_result + RDHO_RESULT.v86_entry + 2], 0",
         "the served units' letters follow Windows' answer"),
        ("letters-kept-without-an-offer", give, "        call cds_sync",
         "without an offer the letters go before Windows reads them"),
        ("letters-kept-when-declined", give, "        call cds_sync", "no memory: no offer, no letters"),
        ("declined-says-handed-over", give, "        mov si, e9_hdecl", "no memory: its own line"),
        ("keep-pass-after-publication", transfer, ".done:  mov byte [cs:ho_pass], 0",
         "classification closed its pass"),
        ("generation-after-classification", give, "        mov [cs:ho_block + RDHO_HEADER.generation], eax",
         "SIS return"),
        ("omit-the-offer's-switches", config, "        mov [ho_block + RDHO_HEADER.switches], al",
         "INIT stores the switches in the offer"),
        ("forget-the-notice", int2f, "        call rdcu_ho_notice", "unsafe BDF: what DOS says after Windows"),
        ("words-never-written", take, ".put:   call .tty", "unsafe BDF: what DOS says after Windows"),
        ("stop-at-a-wait", take, "        je .next", "the words after Windows 3.0"),
        ("ask-past-a-closed-gate", take,
         "        mov byte [cs:ho_pass], 1        ; past a gate that stays closed, for this call alone",
         "unsafe BDF: what DOS says after Windows"),
        ("leave-the-gate-open", take, "        mov byte [cs:ho_pass], 0", "SIS return"),
        ("forget-that-usb-stays-off", take, "        sbb ebx, ebx", "unsafe BDF: what DOS says after Windows"),
        ("overwrite-malformed-selector", options, "        ja .s                           ; keep an earlier malformed selector fatal", "malformed selector remains fatal"),
    )
    def one(item):
        name, source, line, expected = item
        folder = os.path.join(work, name)
        os.makedirs(folder, exist_ok=True)
        changed = source.copy()
        if isinstance(line, tuple):
            text = "\n".join(changed)
            assert text.count(line[0]) == 1, name
            changed = text.replace(*line).split("\n")
        elif name == "omit-reset-at-1605":
            i = next(i for i, text in enumerate(changed) if text.startswith(line))
            changed[i] = ".give:"
        elif name == "repeat-reset-at-publish":
            i = changed.index(line, changed.index("rdcu_ho_publish:"))
            changed.insert(i + 1, "        mov word [cs:ho_route], RDCU_ROUTE_DOS")
        elif name == "restart-unsafe-bdf":
            changed[changed.index(line)] = "        je .ok"
        elif name == "letters-cleared-at-1605":
            changed.insert(changed.index(line), "        call cds_sync")
        elif name == "letters-cleared-by-a-tick":
            changed[changed.index(line)] = "        call cds_sync"
        elif name == "letters-cleared-before-the-answer":
            i = changed.index(line, changed.index("rdcu_ho_letters:"))
            changed.pop(i)
            i = changed.index(line, i)
            changed[i] = "        jmp short .sync"
        elif name == "letters-kept-from-windows":
            i = changed.index(line)
            del changed[i:i + 2]
        elif name == "words-never-written":
            changed[changed.index(line)] = ".put:"
        elif name == "letters-kept-without-an-offer":        # the one of the path with no offer
            at = next(i for i, text in enumerate(changed) if text.startswith(".no_offer:"))
            changed.pop(next(i for i in range(at, len(changed)) if changed[i].startswith(line)))
        elif name == "declined-says-handed-over":
            changed[changed.index(line)] = "        mov si, e9_h1"
        elif name in ("letters-kept-when-declined", "stop-at-a-wait"):
            changed.pop(next(i for i, text in enumerate(changed) if text.startswith(line)))
        elif name == "leave-the-gate-open":
            changed.pop(len(changed) - 1 - changed[::-1].index(line))
        elif name == "forget-that-usb-stays-off":
            changed[changed.index(line)] = "        xor ebx, ebx"
        elif name == "keep-pass-after-publication":
            changed[changed.index(line)] = ".done:"
        elif name == "reuse-generation":
            changed.remove(line)  # Only the normal increment, not the wrap fix.
        elif name.startswith("mouse-segment-from-"):
            changed[changed.index(line)] = line[:-2] + name[-2:]
        elif name == "keep-result-generation":
            changed.pop(changed.index(line, changed.index("rdcu_ho_revoke:")))
        elif name == "keep-offered":
            changed[changed.index(line)] = ".clear:"
        elif name == "gate-after-stop-refusal":
            i = next(i for i, text in enumerate(changed) if text.startswith(".stop_late:"))
            changed[changed.index(line, i)] = "        call e9_str"
        elif name == "ignore-stop-failure":
            changed[changed.index(line)] = "        jc .windows"
        elif name == "skip-classification":
            i = changed.index(line)
            end = changed.index("        cmp eax, RDCU_TR_HO_CLASSIFIED", i)
            changed[i:end + 1] = ["        xor ax, ax"]
        elif name == "snapshot-after-stop":
            i = next(i for i, text in enumerate(changed) if text.startswith(line))
            stop_call = changed.pop(i)
            changed.insert(changed.index("        mov al, RDCU_TA_HO_SNAPSHOT") + 1, stop_call)
        elif name == "classify-before-stop":
            i = next(i for i, text in enumerate(changed) if text.startswith(line))
            stop_call = changed.pop(i)
            changed.insert(changed.index("        jne .class_late") + 1, stop_call)
        elif name == "classify-after-publication":
            i = changed.index(line)
            changed[i:i] = ["        push ebx", "        push es",
                            "        call rdcu_ho_publish",
                            "        pop es", "        pop ebx"]
        elif name == "classify-with-pass-closed":
            changed.insert(changed.index(line), "        mov byte [cs:ho_pass], 0")
        elif name == "ignore-classification-failure":
            changed[changed.index(line)] = "        xor ax, ax"
        elif name == "ignore-snapshot-failure":
            changed[changed.index(line)] = "        jmp .captured"
        elif name == "skip-usb-boot-guard":
            i = next(i for i, text in enumerate(changed) if text.startswith(line))
            changed.pop(i)
        elif name == "media-after-stop":
            i = next(i for i, text in enumerate(changed) if text.startswith("        call apm_run"))
            stop_call = changed.pop(i)
            reserve = next(i for i, text in enumerate(changed) if text.startswith(".reserve:"))
            changed.insert(changed.index(line, reserve), stop_call)
        elif name == "media-wrong-diagnostic":
            changed[changed.index(line)] = line.replace("e9_hmedia", "e9_hmedia_unknown")
        elif name == "media-ignore-current-drive":
            changed[changed.index(line)] = "        mov al, 2"
        elif name == "media-ignore-loader":
            changed[changed.index(line)] = "        mov al, 0FFh"
        elif name == "closed-strategy-puts-aside":
            changed[changed.index(line)] = "        je .ontodos\n        pushf\n        call req_keep\n        popf\n        jmp .closed\n.ontodos:"
        elif name == "block-not-taken-before-its-pointer":
            changed[changed.index(line)] = "        mov al, [cs:devbusy]"
        elif name == "only-one-pair-put-aside":
            changed[changed.index(line)] = "        mov si, 2"
        elif name == "older-request-brought-back-first":
            changed[changed.index(line)] = ".one:   mov ax, [cs:reqptr+12]"    # the oldest at once
        elif name == "retain-transfer-count":
            changed.pop(next(i for i, text in enumerate(changed) if text.startswith(line)))
        elif name == "wrong-no-offer-log":
            changed[changed.index(line)] = "        mov si, e9_h1"
        elif name == "omit-win-restart-hook":
            changed.pop(next(i for i, text in enumerate(changed) if text.startswith(line) and "restore" in text))
        elif name == "stop-on-win-restart":
            i = next(i for i, text in enumerate(changed) if text.startswith(line) and "never started" in text)
            changed.pop(i)
        elif name == "media-reject-terminal-mcb":
            changed[changed.index(line)] = "        cmp dl, 'M'"
        elif name in ("media-ignore-mcb-signature", "media-ignore-mcb-owner",
                      "media-ignore-mcb-end", "media-ignore-root-separator"):
            i = next(i for i, text in enumerate(changed) if text.startswith(line))
            changed.pop(i + 1)          # remove the rejection branch
        elif name == "media-ignore-environment-count":
            i = changed.index(line)
            del changed[i:i + 2]
        elif name == "media-skip-first-name-byte":
            i = changed.index(line)
            assert changed[i + 1] == "        sub cx, 6"
            changed[i:i + 2] = ["        add di, 7", "        sub cx, 7"]
        elif name == "media-ignore-path-bound":
            i = len(changed) - 1 - changed[::-1].index(line)
            changed[i:i + 2] = ["        jmp .done"]
        elif name == "media-skip-screen":
            i = changed.index("        mov ah, 09h") + 1
            assert changed[i] == line
            changed.pop(i)
        elif name in ("strategy-never-forwards", "int13-never-forwards"):
            changed[changed.index(line)] = line.replace("je", "jmp")
        elif name == "clear-every-count":
            del changed[changed.index(line):changed.index(".clear_count:")]
        elif name == "reuse-geometry-diagnostic":
            changed[changed.index(line)] = line.replace("e9_hcapacity", "e9_hgeom")
        elif name in ("start-chain-mode", "exit-chain-mode"):
            i = next(i for i, text in enumerate(changed) if text.startswith(line))
            changed[i] = line.split(":")[0] + ":"
            del changed[next(j for j in range(i + 1, len(changed)) if changed[j].split()[:2] == ["pop", "dx"])]
        else:
            changed.remove(line)
        try:
            exercise(changed if source is transfer else transfer,
                     changed if source is config else config,
                     changed if source is int2f else int2f,
                     changed if source is options else options,
                     changed if source is give else give,
                     changed if source is take else take,
                     changed if source is init_policy else init_policy,
                     changed if source is hooks else hooks,
                     changed if source is timer else timer, name,
                     restart_code=changed if source is restart else restart,
                     request_code=changed if source is request else request, folder=folder)
        except AssertionError as error:
            if str(error) != expected:
                raise
            print(f"initmodel: {name} rejected by {error}")
        else:
            raise AssertionError(f"{name}: altered hand-over passed")
    rcs = altpar.run_ordered(one, alterations, jobs, suite="initmodel hand-over",
                             name=lambda item: item[0])
    if rcs is None:
        raise SystemExit(130)
    if not any(rcs):
        print(f"initmodel: enhanced-mode INIT and broadcasts passed, {len(alterations)} altered copies rejected")
    return sum(rcs)


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap, default=1)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--setup-fixtures", type=Path, help="read saved Setup fixtures and run only their INIT cases")
    ap.add_argument("--host-header", type=Path, required=True)
    ap.add_argument("--contract", type=lambda value: int(value, 0))
    ap.add_argument("--ini-parsers", nargs=2, required=True, metavar=("SHIPPING", "TEST"))
    ap.add_argument("--ini-models", nargs=3, metavar=("IMAGE", "TEST_IMAGE", "VXD"))
    a = ap.parse_args()
    header = a.host_header.read_text(encoding="ascii")
    major, minor, settings_count, settings_version = (
        int(re.search(rf"^#define\s+RDCU_{name}\s+(\d+)UL\b", header, re.M)[1])
        for name in ("CONTRACT_MAJOR", "CONTRACT_MINOR", "SET_COUNT", "SET_TABLE_VERSION"))
    contract = (major << 16) | minor
    if a.contract is not None and a.contract != contract:
        ap.error("--contract differs from the host header")
    a.work = os.path.abspath(a.work)
    if os.path.isfile(a.nasm):
        a.nasm = os.path.abspath(a.nasm)
    jobs = altpar.jobs_from(a)
    os.makedirs(a.work, exist_ok=True)
    if a.setup_fixtures:
        return serial_options(a.nasm, a.work, contract, settings_count, a.ini_parsers, setup_fixtures=a.setup_fixtures.resolve())
    parts = sources()
    binary = build(parts, a.nasm, a.work, "initmodel")
    s = Suite(binary)
    s.run()
    for f in s.fails[:30]:
        print("FAIL " + f)
    print("initmodel: %d checks, %d failures" % (s.checks, len(s.fails)))
    bad = len(s.fails)
    alts = altered(parts)
    def one(item):
        i, (what, p) = item
        work = os.path.join(a.work, "copy-%03d" % i)
        os.makedirs(work, exist_ok=True)
        x = Suite(build(p, a.nasm, work, "altered"), True)
        x.run()
        if not x.fails:
            print("FAIL an altered copy passed: " + what)
            return 1
        return 0

    rcs = altpar.run_ordered(one, enumerate(alts, 1), jobs, suite="initmodel",
                             name=lambda item: item[1][0])
    if rcs is None:
        return 130
    bad += sum(rcs)
    print("initmodel: %d altered copies, each refused" % len(alts) if not bad else "initmodel: failures")
    bad += startup_options(a.nasm, a.work, jobs)
    bad += report_order(a.nasm, a.work)
    bridges = None
    if a.ini_models:
        image, test_image, vxd = map(os.path.abspath, a.ini_models)
        bridges = ((image, vxd), (test_image, vxd))
    bad += serial_options(a.nasm, a.work, contract, settings_count, a.ini_parsers, bridges)
    bad += serial_stop(a.nasm, a.work)
    bad += part_holes(a.nasm, a.work)
    bad += pool_auto(a.nasm, a.work)
    bad += image_pool_flags(a.nasm, a.work)
    bad += handover_options(a.nasm, a.work, jobs, contract, settings_count, settings_version)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
