; rdcuent.asm - the static enhanced-mode VxD entry and VMM version wrapper.
; Adapted from WINUSB 1.2's vxdent.asm by scripts/arrival/enh-ranges.json.
        bits 32

%macro VMMCALL 1
        int 20h
        dd %1
%endmacro

%ifdef RDCU_VXD_TRACE
extern _rdcu_vxd_trace
%endif
%macro trace 1
%ifdef RDCU_VXD_TRACE
        push dword %1
        call _rdcu_vxd_trace
        lea esp, [esp+4]
%endif
%endmacro

; The test-only E4 probe of record 0010, section 20.9, in src/win386/rdcupsn.c. Each step
; expands to nothing outside the poison images; tests/win386/entryseg.py holds the
; steps' places in Control and the build holds the normal entry's bytes.
%macro poison 1
%ifdef RDCU_VXD_POISON
%ifidn %1, count
        ; EBX = pattern dwords in [ECX, EDI) before the clear, EBP = the first
        pushad
        push edi
        push ecx
        call _rdcu_poison_count
        add esp, 8
        mov [esp+16], eax       ; EBX in the PUSHAD frame
        popad
        mov ebp, ecx
%elifidn %1, probe
        pushad
        push ebx
        push edi
        push ebp
        call _rdcu_poison_probe
        add esp, 12
        popad
%elifidn %1, skip
        pushad
        call _rdcu_poison_skip
        test eax, eax
        popad                   ; leaves the flags of the test
        jnz .poison_skipped
%elifidn %1, fill
        mov eax, [esp+28]       ; the message, EAX in the PUSHAD frame
        mov ecx, RDCU_BSS_FIRST wrt DGROUP
        mov edi, RDCU_BSS_END wrt DGROUP
        lea edi, [edi+4]        ; the build's shortened-clear copy edits the one ADD
        push edi
        push ecx
        push eax
        call _rdcu_poison_fill
        add esp, 12
%else
%error unknown poison step %1
%endif
%endif
%endmacro

segment _LTEXT public class=CODE use32 align=16
; NASM frames an external near call from the segment current at its declaration: declared
; under _LDATA, the call to the dispatch got a relocation against the data object that
; Windows 3.x did not resolve at Sys_Critical_Init (the black screen of the readings).
extern _rdcu_vxd_control
extern RDCU_BSS_END
extern _rdcu_mouse_pm_api
%ifdef RDCU_VXD_POISON
extern _rdcu_poison_count, _rdcu_poison_probe, _rdcu_poison_skip, _rdcu_poison_fill
%endif
segment _LDATA public class=DATA use32 align=16
%ifdef RDCU_WIN386_BT
extern _rdbt_table              ; rdcuvbt.c (design record 0054, section 3)
%endif

segment _BSS public class=BSS use32 align=4
group DGROUP _LDATA _BSS
global RDCU_BSS_FIRST
RDCU_BSS_FIRST:
        resd 1
segment _LDATA
global RDCU_DDB
RDCU_DDB:
        dd 0                    ; next
        dw 030Ah                ; SDK version
        dw 6D40h                ; device id
        db 0, 1                 ; driver version
        dw 0                    ; flags
        db 'RDCUENH '           ; DDB name
        dd 80000000h            ; Undefined_Init_Order
        dd Control
        dd 0, Mouse_PM_API      ; V86/PM API procedures
        dd 0, 0                 ; V86/PM API CS:IP
        dd 0                    ; reference data
        dd 0, 0                 ; service table and count
        dd 0                    ; Win32 services
        dd 0x50726576           ; 'Prev' as the MASM constant
        dd 80                   ; DDB size (Windows 95 layout)
        dd 0x52737631, 0x52737632, 0x52737633   ; 'Rsv1' 'Rsv2' 'Rsv3'
%ifdef RDCU_CONTRACT
%include "rdcupin.inc"
        db RDCU_PIN_BYTES
        dd RDCU_CONTRACT
%endif
segment _LTEXT

Control:
        pushad
        cld                     ; C code assumes DF = 0
        test eax, eax           ; Sys_Critical_Init
        jnz .dispatch
        trace 'S'
        mov ecx, RDCU_BSS_FIRST wrt DGROUP
        mov edi, RDCU_BSS_END wrt DGROUP
        add edi, 4
        poison count
        trace 'B'
.clear:
        mov dword [ecx], eax
        add ecx, 4
        cmp ecx, edi
        jb .clear
        trace 'b'
        poison probe
.dispatch:
        poison skip
        push ebx                ; the message's VM
        push edx
        push eax
        trace 'p'
%ifdef RDCU_VXD_TRACE
.call_gate:
        ; Keep the near call and its fixup in both diagnostic images.
%ifidn RDCU_VXD_SKIPC, 1
        jmp short .after_call
%else
        jmp short .call_c
%endif
.call_c:
%endif
        call _rdcu_vxd_control
%ifdef RDCU_VXD_TRACE
.after_call:
        cmp dword [esp], 0
        jne .returned
        ; Distinguish the skip without another loader fixup.
        call .read_gate
.read_gate:
        pop ecx
        cmp byte [cs:ecx+.call_gate+1-.read_gate], 0
        jne .skipped
        trace 'c'
        jmp short .returned
.skipped:
        trace 'k'
.returned:
%endif
        add esp, 12
%ifdef RDCU_WIN386_BT
        ; The small VxD's question: Set_Device_Focus for this device's id with
        ; its magic in ESI; EDI takes the table. The registers are PUSHAD's.
        cmp dword [esp+28], 0Fh         ; EAX: Set_Device_Focus
        jne .not_asked
        cmp dword [esp+20], 6D40h       ; EDX: the device addressed
        jne .not_asked
        cmp dword [esp+4], 52420001h    ; ESI
        jne .not_asked
        mov ecx, [esp]                  ; EDI
        mov dword [ecx], _rdbt_table wrt DGROUP
.not_asked:
%endif
        poison fill
%ifdef RDCU_VXD_POISON
.poison_skipped:
%endif
        trace 'r'
        popad
        clc
        ret
; u32 vmm_version(void): 0300h Windows 3.0, 030Ah Windows 3.1
global _rdcu_vmm_version, _vmm_version
_vmm_version:
_rdcu_vmm_version:
        push ecx
        push esi
        VMMCALL 00010000h
        movzx eax, ax
        pop esi
        pop ecx
        ret

global Mouse_PM_API
Mouse_PM_API:
        pushfd
        pushad
        cld
        VMMCALL 00010003h        ; Get_Sys_VM_Handle
        xor eax, eax
        cmp ebx, [esp+16]        ; calling VM saved by PUSHAD
        sete al
        push dword [esp+8]       ; client frame in saved EBP
        push eax
        call _rdcu_mouse_pm_api
        add esp, 8
        popad
        popfd
        ret
