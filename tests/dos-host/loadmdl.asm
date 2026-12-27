; loadmdl.asm - src/dos/rdculd.inc as 32-bit code for the build host (loadmodel.c).
; Written new in rdc-usb-dos; test code, not a driver of this project.
        bits 32
        cpu 386
%define HB ebx
%define LD_LEFT_ELSEWHERE
RDCU_NENT       equ 4

segment _DATA public class=DATA use32 align=4
ld_left         dd 0
ichunk          dd 4000h
segment _TEXT public class=CODE use32 align=4
group DGROUP _DATA
%include "rdculd.inc"

; int __cdecl t_sane(const u32 *hdr), int __cdecl t_read(u32 ax): 1 = refused
global _t_sane
_t_sane:
        push ebx
        mov ebx, [esp + 8]
        call rdcu_hdr_sane
        pop ebx
        sbb eax, eax
        neg eax
        ret
global _t_read
_t_read:
        mov eax, [esp + 4]
        call rdcu_rd_check
        sbb eax, eax
        neg eax
        ret
; void __cdecl t_set(u32 left, u32 chunk)
global _t_set
_t_set:
        mov eax, [esp + 4]
        mov [ld_left], eax
        mov eax, [esp + 8]
        mov [ichunk], eax
        ret
