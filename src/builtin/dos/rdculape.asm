; SPDX-License-Identifier: GPL-2.0-or-later
; RDCULAP.BIN raw image header for RDCULAP.SYS at linear 80004000h.
        bits 32
segment _HDR public class=CODE use32 align=16
segment _FILEEND public class=FILEEND use32 align=1
segment _BSSHEAD public class=BSS use32 align=16
segment _STKSEG public class=STACK use32 align=16
segment _ZZEND public class=ZZEND use32 align=16

extern _ent_init
extern _ent_poll
extern _ent_irq
extern _ent_shutdown
extern _ent_resume

CORE_YIELD      equ 7FFF5949h   ; "not done: call again", paired with rdculap.asm
ENTRY_AREA      equ 512         ; the entries' own stack, above the one they run on

; Each entry runs below the top of the image's stack, so that it can be left in the middle
; of a wait (core_yield) and gone on with at the next call: the loader calls the same
; function again, on the stack's top. C calls, the argument at [esp+4].
%macro ENTRY 1
global entry_%1
entry_%1:
        cmp byte [suspended], 0
        jne resume
        mov eax, [esp+4]
        push ebx
        push esi
        push edi
        push ebp
        mov [entry_sp], esp
        lea esp, [stack_top - ENTRY_AREA]
        push eax
        call _%1
        add esp, 4
        mov esp, [entry_sp]
        pop ebp
        pop edi
        pop esi
        pop ebx
        ret
%endmacro

segment _HDR
global _rdchcore_header
_rdchcore_header:
        db 'RH9D'           ; revision 8: ring baseline and two-phase handover
        dd 80004000h
        dd file_end
        dd image_end
        dd entry_ent_init, entry_ent_poll, entry_ent_irq, entry_ent_shutdown, entry_ent_resume
        dd stack_top, stack_bottom

segment _TEXT public class=CODE use32 align=16
        ENTRY ent_init
        ENTRY ent_poll
        ENTRY ent_irq
        ENTRY ent_shutdown
        ENTRY ent_resume

; void core_yield(void): leaves the entry, keeping the place
global _core_yield
_core_yield:
        push ebx
        push esi
        push edi
        push ebp
        mov [work_sp], esp
        mov byte [suspended], 1
        mov esp, [entry_sp]
        pop ebp
        pop edi
        pop esi
        pop ebx
        mov eax, CORE_YIELD
        ret

resume:
        push ebx
        push esi
        push edi
        push ebp
        mov [entry_sp], esp
        mov byte [suspended], 0
        mov esp, [work_sp]
        pop ebp
        pop edi
        pop esi
        pop ebx
        ret

segment _DATA public class=DATA use32 align=4
entry_sp        dd 0
work_sp         dd 0
suspended       db 0
group DGROUP _DATA

segment _FILEEND
%include "rdculapm.inc"
        db 0
file_end:

segment _STKSEG
stack_bottom:
        resb 24576
stack_top:

segment _ZZEND
image_end:
