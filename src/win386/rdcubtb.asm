; rdcubtb.asm - RDCUBTB.386: the VxD with device id 3D34h that a separately
; installed Bluetooth stack calls on Windows 3.x (design record 0054). It holds
; a service table and one pointer: each service goes to the same entry of the
; table the enhanced mode driver (RDCUENH.386 or RDCUW30.386, built with
; RDCU_WIN386_BT) gives when asked, and answers "nothing" where no such driver
; is loaded. The arguments stay on the stack (cdecl).
;
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
        bits 32

%macro VMMCALL 1
        int 20h
        dd %1
%endmacro

SERVICES        equ 33
BT_MAGIC        equ 52420001h

; service number, the answer where there is no driver behind it
%macro service 2
service_%1:
        call find
        test eax, eax
        jz %%none
        mov eax, [eax + %1 * 4]
        test eax, eax
        jz %%none
        jmp eax
%%none:
        mov eax, %2
        ret
%endmacro

segment _LTEXT public class=CODE use32 align=16
segment _LDATA public class=DATA use32 align=16

global RDCU_BT_DDB
RDCU_BT_DDB:
        dd 0                    ; next
        dw 030Ah                ; SDK version
        dw 3D34h                ; device id
        db 0, 1                 ; driver version
        dw 0                    ; flags
        db 'RDCUBTB '           ; DDB name
        dd 80000000h            ; Undefined_Init_Order
        dd Control
        dd 0, 0                 ; V86/PM API procedures
        dd 0, 0                 ; V86/PM API CS:IP
        dd 0                    ; reference data
        dd table, SERVICES      ; service table and count
        dd 0                    ; Win32 services
        dd 0x50726576           ; 'Prev'
        dd 80                   ; DDB size
        dd 0x52737631, 0x52737632, 0x52737633   ; 'Rsv1' 'Rsv2' 'Rsv3'

table:
%assign n 0
%rep SERVICES
        dd service_ %+ n
%assign n n+1
%endrep

; the enhanced mode driver's table, 0 until it has answered. Cleared at
; Sys_Critical_Init: Windows 3.1x does not reload it at a second start.
driver: dd 0

segment _LTEXT

Control:
        test eax, eax           ; Sys_Critical_Init
        jnz .done
        mov dword [driver], 0
.done:  clc
        ret

; EAX = the driver's table or 0; every other register kept.
find:
        mov eax, [driver]
        test eax, eax
        jnz .have
        pushad
        cld
        VMMCALL 00010003h       ; Get_Sys_VM_Handle, EBX
        mov eax, 0Fh            ; Set_Device_Focus: any VxD may send it
        mov edx, 6D40h          ; to the enhanced mode driver alone
        mov esi, BT_MAGIC
        mov edi, driver
        VMMCALL 00010093h       ; System_Control
        popad
        mov eax, [driver]
.have:  ret

; 0 version; 8 descriptor (-1 none); 19 and 30 transfers (-7 gone); 20 a serial
; port (-1 none free); the rest 0.
        service 0, 0
%assign n 1
%rep 7
        service n, 0
%assign n n+1
%endrep
        service 8, -1
%assign n 9
%rep 10
        service n, 0
%assign n n+1
%endrep
        service 19, -7
        service 20, -1
%assign n 21
%rep 9
        service n, 0
%assign n n+1
%endrep
        service 30, -7
        service 31, 0
        service 32, 0
