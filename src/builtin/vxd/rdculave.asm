; SPDX-License-Identifier: GPL-2.0-or-later
; rdculave.asm - RDCULAP.386: the DDB, the control entry, the thunks into C and the wrappers
; of the services it calls (design record 0060, section 11). Adapted from rdc-winhid's
; src/vxd/rdchid386.asm (docs/legal-provenance.md); _lap_let_in is new.
; One image for Windows 3.0 and 3.1x: the DDB is the 3.0 kit's, every service is in the 3.0
; part of the tables.
        bits 32
%include "vxdsvc.inc"
%include "platid.inc"

SVC_PLAT_Get_Bus_Interface equ (PLAT_VXD_ID << 16) | PLAT_GET_BUS_INTERFACE
SVC_PLAT_Get_Version equ (PLAT_VXD_ID << 16) | PLAT_GET_VERSION
LAP_VXD_ID      equ 6D42h
LAP_INIT_ORDER  equ 0A0000001h          ; after VMD (34000000h), VKD (38000000h) and PLAT.386

%macro VMMCALL 1
        int 20h
        dd %1
%endmacro

segment _LTEXT public class=CODE use32 align=16
extern _lap_control, _lap_pm, _lap_timer, _lap_event, _lap_idle, _lap_power
extern _lap_int15, _lap_dos_event
extern lap_hwint_

segment _LDATA public class=CODE use32 align=16
global RDCULAP_DDB
RDCULAP_DDB:
        dd 0
        dw 0300h
        dw LAP_VXD_ID
        db 1, 0                         ; version 1.0
        dw 0
        db 'RDCULAP '
        dd LAP_INIT_ORDER
        dd Control, 0, PMApi
        dd 0, 0, 0, 0, 0

segment CONST public class=DATA use32 align=4
segment CONST2 public class=DATA use32 align=4
segment _DATA public class=DATA use32 align=4
segment _BSS public class=BSS use32 align=4
global _bss_begin
_bss_begin:
segment ZZBSS public class=BSS use32 align=4
bss_end:
group DGROUP CONST CONST2 _DATA _BSS ZZBSS

segment _LTEXT
Control:
        pushad
        cld
        test eax, eax                   ; Sys_Critical_Init: the zero data
        jnz .dispatch
        push eax
        mov edi, _bss_begin
        mov ecx, bss_end
        sub ecx, edi
        xor eax, eax
        push es
        push ds
        pop es
        rep stosb
        pop es
        pop eax
.dispatch:
        cmp eax, 1Ah                    ; Power_Event: ESI is the notice
        jne .message
        push esi
        call _lap_power
        add esp, 4
        popad
        clc
        ret
.message:
        push ebx
        push eax
        call _lap_control
        add esp, 8
        popad
        clc                             ; never a refusal: it could stop Windows' start
        ret

%macro CLIENT_THUNK 3
global %1
%1:
        pushad
        cld
        push ebp
        push ebx
        call %2
        add esp, 8
%if %3
        bt eax, 0
%endif
        popad
        ret
%endmacro

CLIENT_THUNK PMApi, _lap_pm, 0
CLIENT_THUNK _thk_int15, _lap_int15, 1
CLIENT_THUNK lap_dos_event_thunk, _lap_dos_event, 0
CLIENT_THUNK lap_event_thunk, _lap_event, 0

global _thk_hwint
_thk_hwint:
        pushad
        cld
        call lap_hwint_                 ; Watcom's registers: EAX is the first argument
        bt eax, 0
        popad
        ret

global _lap_timer_thunk
_lap_timer_thunk:
        pushad
        cld
        call _lap_timer
        popad
        ret

global _lap_let_in
_lap_let_in:
        sti
        nop
        nop
        cli
        ret

global _lap_install_idle
_lap_install_idle:
        pushad
        mov esi, lap_idle_thunk
        VMMCALL SVC_Call_When_Idle
        sbb eax, eax
        inc eax
        mov [esp+28], eax
        popad
        ret

lap_idle_thunk:
        pushad
        cld
        push ebx
        call _lap_idle
        add esp, 4
        popad
        stc                             ; the other idle callbacks run too
        ret

; The C ABI kept even for services that write over input registers.
%macro WRAP 6
global %1
%1:
        pushad
%ifnidn %3, none
        mov %3, [esp+36]
%endif
%ifnidn %4, none
        mov %4, [esp+40]
%endif
        VMMCALL %2
%ifidni %6, carry
        sbb eax, eax
        mov [esp+28], eax
%elifidni %6, handle
        jnc %%success
        xor eax, eax
%%success:
        mov [esp+28], eax
%elifnidn %5, none
        mov [esp+28], %5
%endif
        popad
        ret
%endmacro

WRAP _vmm_sys_vm, SVC_Get_Sys_VM_Handle, none, none, ebx, none
WRAP _vmm_cur_vm, SVC_Get_Cur_VM_Handle, none, none, ebx, none
WRAP _vmm_system_time, SVC_Get_System_Time, none, none, eax, none
WRAP _vmm_version, SVC_Get_VMM_Version, none, none, eax, none
WRAP _vmm_cancel_timeout, SVC_Cancel_Time_Out, esi, none, none, none
WRAP _vmm_cancel_priority_event, SVC_Cancel_Priority_VM_Event, esi, ebx, none, none
WRAP _vmm_hook_v86_int, SVC_Hook_V86_Int_Chain, eax, esi, none, carry
WRAP _lap_irq_busy, SVC_VPICD_Get_IRQ_Complete_Status, eax, none, none, carry
WRAP _vpicd_virtualize, SVC_VPICD_Virtualize_IRQ, edi, none, eax, handle
WRAP _vpicd_phys_eoi, SVC_VPICD_Phys_EOI, eax, none, none, none
WRAP _vpicd_unmask, SVC_VPICD_Physically_Unmask, eax, none, none, none
WRAP _vmm_save_client, SVC_Save_Client_State, edi, ebp, none, none
WRAP _vmm_restore_client, SVC_Restore_Client_State, esi, ebp, none, none
WRAP _vmd_mouse_owner, SVC_VMD_Get_Mouse_Owner, none, none, ebx, none
WRAP _lap_kbd_owner, SVC_VKD_Get_Kbd_Owner, none, none, ebx, none

; unsigned lap_force_keys(const u8 *codes, u32 count): CF set and ECX what is left where VKD's
; buffer is full.
global _lap_force_keys
_lap_force_keys:
        pushad
        mov esi, [esp+36]
        mov ecx, [esp+40]
        VMMCALL SVC_VKD_Force_Keys
        jc .left
        xor ecx, ecx
.left:  mov [esp+28], ecx
        popad
        ret

; ESI is the timeout's handle, 0 where VMM gives none.
global _vmm_set_timeout
_vmm_set_timeout:
        pushad
        mov eax, [esp+36]
        mov esi, [esp+40]
        mov edx, [esp+44]
        VMMCALL SVC_Set_Global_Time_Out
        mov [esp+28], esi
        popad
        ret

; An event of the System VM (its handle the argument): PEF_Wait_For_STI, Wait_Not_Crit,
; Always_Sched. 0: none given.
%macro EVENT 3
global %1
%1:
        pushad
        mov ebx, [esp+36]
        mov esi, %2
        mov eax, 1000h                  ; High_Pri_Device_Boost
        mov ecx, %3
        xor edx, edx
        xor edi, edi
        VMMCALL SVC_Call_Priority_VM_Event
        mov [esp+28], esi
        popad
        ret
%endmacro

EVENT _lap_queue_event, lap_event_thunk, 0Bh
; A DOS session's handler runs like the BIOS's callback of an IRQ 12: whenever the machine
; takes interrupts, critical section or not.
EVENT _lap_queue_dos_event, lap_dos_event_thunk, 9

global _lap_cb_alloc
_lap_cb_alloc:
        pushad
        push dword 0
        push dword [esp+40]
        VMMCALL SVC__Allocate_Device_CB_Area
        add esp, 8
        mov [esp+28], eax
        popad
        ret

; void lap_call_dos(seg, off, client, words): status, X, Y and Z on the client's stack, then
; its far call, as the pointing device BIOS makes it.
global _lap_call_dos
_lap_call_dos:
        pushad
        mov ebp, [esp+44]
        VMMCALL SVC_Begin_Nest_V86_Exec
        VMMCALL SVC_Disable_VM_Ints
        mov esi, [esp+48]
        mov edi, 4
.push:  movzx eax, word [esi]
        VMMCALL SVC_Simulate_Push
        add esi, 2
        dec edi
        jnz .push
        mov ecx, [esp+36]
        mov edx, [esp+40]
        VMMCALL SVC_Simulate_Far_Call
        VMMCALL SVC_Resume_Exec
        VMMCALL SVC_End_Nest_Exec
        popad
        ret

; void lap_call_far(seg, off, client): ends the nested execution its caller began.
global _lap_call_far
_lap_call_far:
        pushad
        mov ecx, [esp+36]
        mov edx, [esp+40]
        mov ebp, [esp+44]
        VMMCALL SVC_Get_Cur_VM_Handle
        VMMCALL SVC_Simulate_Far_Call
        VMMCALL SVC_Resume_Exec
        VMMCALL SVC_End_Nest_Exec
        popad
        ret

; void lap_exec_int(number, client): the same for an interrupt.
global _lap_exec_int
_lap_exec_int:
        pushad
        mov ebp, [esp+40]
        VMMCALL SVC_Get_Cur_VM_Handle
        mov eax, [esp+36]
        VMMCALL SVC_Exec_Int
        VMMCALL SVC_End_Nest_Exec
        popad
        ret

%macro NEST 2
global %1
%1:
        pushad
        mov ebp, [esp+36]
        VMMCALL SVC_Get_Cur_VM_Handle
        VMMCALL %2
        popad
        ret
%endmacro

NEST _lap_begin_pm, SVC_Begin_Nest_Exec
NEST _lap_begin_v86, SVC_Begin_Nest_V86_Exec

; Asked only where PLAT.386 has answered with the bus among its capabilities.
global _plat_get_bus_interface
_plat_get_bus_interface:
        pushad
        VMMCALL SVC_PLAT_Get_Bus_Interface
        mov [esp+28], eax
        popad
        ret

global _plat_get_version
_plat_get_version:
        pushad
        VMMCALL SVC_PLAT_Get_Version
        mov edx, [esp+36]
        mov [edx], ecx
        mov [esp+28], eax
        popad
        ret
