; Win386 service ABI, design record 0010, section 19.6.2.
        bits 32
segment _LTEXT public class=CODE use32 align=16

%macro service 1
        int 20h
        dd %1
%endmacro

%macro callback 2
extern %2
global %1
%1:
        pushfd
        pushad
        cld
        push ebp
        push ebx
        call %2
        add esp, 8
        popad
        popfd
        ret
%endmacro

callback _thk_timer, _vxd_timer
callback _thk_event, _vxd_event
callback _thk_defer, _vxd_defer

; Record 0010, sections 8.2, 20.8 and 22.10: the live input host. Operands from the
; Windows 3.0 and 3.1 DDKs' VMM.INC, VKD.INC and VMD.INC tables, the same in both; registers
; as VDAG31.TXT gives them.
callback _rdcu_input_event_thunk, _rdcu_input_event_c

; Call_Priority_VM_Event callback: EBX the VM, EDX the reference, EBP the
; client frame. C receives (vm, client, reference).
extern _rdcu_mouse_event_c
global _rdcu_mouse_event_thunk
_rdcu_mouse_event_thunk:
        pushfd
        pushad
        cld
        push edx
        push ebp
        push ebx
        call _rdcu_mouse_event_c
        add esp, 12
        popad
        popfd
        ret

; Record 0010, sections 9 and 21: the forwarded disk requests.
; The callback of Allocate_V86_Call_Back: EBX the current VM, EBP its client
; frame. The clock and the controllers' polls need interrupts on. The callback
; returns to its V86 caller itself.
extern _rdcu_v86_call_c
%macro told 1                    ; test build: which way the callback took, no register changed
%ifdef RDCU_TEST_HOLD
        pushad
        cld
        push dword %1
        push ebx
        call _rdcu_probe_return
        add esp, 8
        popad
%endif
%endmacro
%ifdef RDCU_TEST_HOLD
extern _rdcu_probe_return
%endif
global _rdcu_v86_call_thunk
_rdcu_v86_call_thunk:
        pushfd
        pushad
        cld
        sti
        push ebp
        push ebx
        call _rdcu_v86_call_c
        add esp, 8
        test eax, eax
        popad                    ; leaves the flags of the test
        jz .gone
        told 1
        popfd
        service 0001004Ah        ; Simulate_Far_Ret
        ret
.gone:
        told 0
        popfd                    ; the VM does not run any more: its stack is left alone
        ret

; u32 rdcu_vmm_v86_callback(void *callback): segment:offset, 0 without one.
global _rdcu_vmm_v86_callback
_rdcu_vmm_v86_callback:
        pushad
        mov esi, [esp+36]
        xor edx, edx
        service 0001000Bh        ; Allocate_V86_Call_Back
        jnc .have
        xor eax, eax
.have:  mov [esp+28], eax
        popad
        ret

Block_Svc_Ints    equ 1
Block_Enable_Ints equ 4

global _rdcu_vmm_begin_critical
_rdcu_vmm_begin_critical:
        pushad
        mov ecx, Block_Svc_Ints | Block_Enable_Ints
        service 0001001Fh        ; Begin_Critical_Section
        popad
        ret

global _rdcu_vmm_end_critical
_rdcu_vmm_end_critical:
        pushad
        service 00010020h        ; End_Critical_Section
        popad
        ret

%ifdef RDCU_TEST_HOLD
; u32 rdcu_vmm_critical_owner(u32 *claims): the owner's handle (src/vxd/rdcuvprb.c).
global _rdcu_vmm_critical_owner
_rdcu_vmm_critical_owner:
        pushad
%if RDCU_VMM_TARGET = 0x030A
        service 000100F1h        ; Get_Crit_Status_No_Block, which completes no release put off
%else
        service 00010029h        ; Get_Crit_Section_Status: 3.0 has no other
%endif                           ; both: the owner in EBX, the claims in ECX
        mov eax, [esp+36]
        mov [eax], ecx
        mov [esp+28], ebx
        popad
        ret

%endif

; u32 rdcu_vmm_free_pages(void)
global _rdcu_vmm_free_pages
_rdcu_vmm_free_pages:
        pushad
        push dword 0
        service 0001005Ah        ; _GetFreePageCount
        add esp, 4
        mov [esp+28], eax
        popad
        ret

; int rdcu_vmm_vm_valid(u32 vm)
global _rdcu_vmm_vm_valid
_rdcu_vmm_vm_valid:
        pushad
        mov ebx, [esp+36]
        service 00010005h        ; Validate_VM_Handle
        sbb eax, eax
        inc eax
        mov [esp+28], eax
        popad
        ret

; int rdcu_vmm_lin_lock(u32 page, u32 pages): VMM _LinPageLock with no flags; a C
; service, its arguments pushed by the caller and left there
global _rdcu_vmm_lin_lock
_rdcu_vmm_lin_lock:
        push dword 0
        push dword [esp+12]     ; pages
        push dword [esp+12]     ; page
        service 00010063h
        add esp, 12
        test eax, eax
        setnz al
        movzx eax, al
        ret

; void rdcu_vmm_lin_unlock(u32 page, u32 pages): _LinPageUnLock
global _rdcu_vmm_lin_unlock
_rdcu_vmm_lin_unlock:
        push dword 0
        push dword [esp+12]
        push dword [esp+12]
        service 00010064h
        add esp, 12
        ret

; void rdcu_vm_copy(void *to, const void *from, u32 bytes)
global _rdcu_vm_copy
_rdcu_vm_copy:
        push esi
        push edi
        mov edi, [esp+12]
        mov esi, [esp+16]
        mov ecx, [esp+20]
        cld
        shr ecx, 2
        rep movsd
        mov ecx, [esp+20]
        and ecx, 3
        rep movsb
        pop edi
        pop esi
        ret

; u32 rdcu_vmm_sys_vm(void)
global _rdcu_vmm_sys_vm
_rdcu_vmm_sys_vm:
        pushad
        service 00010003h        ; Get_Sys_VM_Handle
        mov [esp+28], ebx
        popad
        ret

; u32 rdcu_vkd_force(const u8 *bytes, u32 count): the codes left unforced.
global _rdcu_vkd_force
_rdcu_vkd_force:
        pushad
        mov esi, [esp+36]
        mov ecx, [esp+40]
        service 000D0007h        ; VKD_Force_Keys
        jc .left
        xor ecx, ecx
.left:  mov [esp+28], ecx
        popad
        ret

; u32 rdcu_vkd_owner(void): the keyboard focus VM.
global _rdcu_vkd_owner
_rdcu_vkd_owner:
        pushad
        service 000D0008h        ; VKD_Get_Kbd_Owner
        mov [esp+28], ebx
        popad
        ret

; u32 rdcu_vmd_owner(void): the VM with the mouse focus.
global _rdcu_vmd_owner
_rdcu_vmd_owner:
        pushad
        service 000C0002h        ; VMD_Get_Mouse_Owner
        mov [esp+28], ebx
        popad
        ret

High_Pri_Device_Boost equ 00001000h
PEF_Wait_For_STI      equ 1
PEF_Always_Sched      equ 8

; u32 rdcu_vmm_priority_event(u32 vm, void *callback, u32 reference)
global _rdcu_vmm_priority_event
_rdcu_vmm_priority_event:
        pushad
        mov eax, High_Pri_Device_Boost
        mov ebx, [esp+36]
        mov ecx, PEF_Wait_For_STI | PEF_Always_Sched
        mov esi, [esp+40]
        mov edx, [esp+44]
        xor edi, edi
        service 00010014h        ; Call_Priority_VM_Event
        mov [esp+28], esi
        popad
        ret

; void rdcu_vmm_cancel_priority(u32 handle)
global _rdcu_vmm_cancel_priority
_rdcu_vmm_cancel_priority:
        pushad
        mov esi, [esp+36]
        service 00010015h        ; Cancel_Priority_VM_Event
        popad
        ret

; int rdcu_vmm_dos_flush(void): at Sys_VM_Terminate, while the disks' entry is
; still open, what DOS and SMARTDRV hold for a disk is written: DOS's disk reset
; (INT 21h AH=0Dh), then, where SMARTDRV answers (INT 2Fh AX=4A10h BX=0 with
; AX=BABEh), its flush (BX=1). 0: asked. 1: not all written: another VM is
; current, DOS is busy (InDOS or the critical error flag), or a critical error
; came, which is answered with Fail so that the call returns. The client's
; registers are saved and restored.
; NASM frames an external against the segment current at its declaration (rdcuent.asm):
; these are data, so they are declared under the data segment, or every access below
; would be a write into this image's own code.
segment _LDATA public class=DATA use32 align=16
extern _rdcu_dos_fail, _rdcu_dos_hooked, _rdcu_dos_guard    ; rdcuvdsk.c
extern _rdcu_dos_lol                                        ; rdcuvdsk.c
segment _LTEXT
global _rdcu_vmm_dos_hook, _rdcu_vmm_dos_flush, _rdcu_vmm_dos_flush_here
; At Device_Init (Hook_V86_Int_Chain is a service of initialization): INT 24h,
; answered by dos_critical during the flush alone.
_rdcu_vmm_dos_hook:
        pushad
        mov eax, 24h
        mov esi, dos_critical
        service 00010041h               ; Hook_V86_Int_Chain
        jc .x
        mov byte [_rdcu_dos_hooked], 1
.x:     popad
        ret
; The same in the current VM, whichever it is, for a removal (section 24.4): the
; List of Lists is asked too (INT 21h AH=52h).
_rdcu_vmm_dos_flush_here:
        pushad
        mov byte [_rdcu_dos_fail], 1
        service 00010001h               ; Get_Cur_VM_Handle
        jmp dos_flush_body
_rdcu_vmm_dos_flush:
        pushad
        mov byte [_rdcu_dos_fail], 1
        service 00010001h               ; Get_Cur_VM_Handle
        mov edx, ebx
        service 00010003h               ; Get_Sys_VM_Handle
        cmp ebx, edx
        jne dos_flush_out
dos_flush_body:
        cmp byte [_rdcu_dos_hooked], 0  ; no hook, no flush: nothing would answer Fail
        je dos_flush_out
        ; No call of DOS to find out whether DOS may be called: DOSMGR keeps the
        ; address of its critical error flag and InDOS (the DDKs' PageSwap).
        service 00150008h               ; DOSMGR_Get_DOS_Crit_Status, ZF: not in one
        jne dos_flush_out
        service 00150004h               ; DOSMGR_Get_IndosPtr
        cmp word [eax], 0
        jne dos_flush_out
        mov ebp, [ebx+8]                ; CB_Client_Pointer
        sub esp, 27 * 4                 ; RDCU_CLIENT_DWORDS (rdcuvinp.h)
        mov edi, esp
        service 0001008Dh               ; Save_Client_State
        service 00010082h               ; Begin_Nest_V86_Exec
        mov byte [_rdcu_dos_fail], 0
        mov byte [_rdcu_dos_guard], 1
        mov dword [ebp+28], 0D00h
        mov eax, 21h
        service 00010084h
        mov dword [ebp+28], 5200h       ; DOS's List of Lists, in ES:BX
        mov eax, 21h
        service 00010084h
        movzx eax, word [ebp+56]        ; client ES
        shl eax, 4
        movzx ecx, word [ebp+16]        ; client BX
        add eax, ecx
        mov [_rdcu_dos_lol], eax
        mov dword [ebp+28], 4A10h
        mov dword [ebp+16], 0           ; client BX
        mov eax, 2Fh
        service 00010084h
        cmp word [ebp+28], 0BABEh
        jne dos_flush_done
        mov dword [ebp+28], 4A10h
        mov dword [ebp+16], 1
        mov eax, 2Fh
        service 00010084h
dos_flush_done:
        mov byte [_rdcu_dos_guard], 0
        service 00010086h               ; End_Nest_Exec
        mov esi, esp
        service 0001008Eh               ; Restore_Client_State
        add esp, 27 * 4
dos_flush_out:
        popad
        movzx eax, byte [_rdcu_dos_fail]
        ret

; u32 rdcu_vmm_next_vm(u32 vm): Get_Next_VM_Handle, which goes round all machines.
global _rdcu_vmm_next_vm
_rdcu_vmm_next_vm:
        push ebx
        mov ebx, [esp+8]
        service 0001003Bh
        mov eax, ebx
        pop ebx
        ret

; const char *rdcu_vmm_exec_path(void): Get_Exec_Path, the path of WIN386.EXE, at
; initialization alone.
global _rdcu_vmm_exec_path
_rdcu_vmm_exec_path:
        push ebx
        service 000100B6h
        mov eax, edx
        pop ebx
        ret

; const char *rdcu_vmm_profile(const char *key, const char *def):
; Get_Profile_String of [386Enh], at initialization alone.
global _rdcu_vmm_profile
_rdcu_vmm_profile:
        push esi
        push edi
        xor esi, esi
        mov edi, [esp+12]
        mov edx, [esp+16]
        service 000100B3h
        mov eax, edx
        pop edi
        pop esi
        ret

; INT 24h in V86 mode, EBP the client frame. Carry set: passed on, outside the
; flush. During it: consumed, AL=3 (Fail).
dos_critical:
        cmp byte [_rdcu_dos_guard], 0
        je .pass
        mov byte [ebp+28], 3
        mov byte [_rdcu_dos_fail], 1
        clc
        ret
.pass:  stc
        ret

; Nested execution in the current VM: EBX the VM handle, EBP its client
; frame, from the first two arguments.
%macro client_service 2
global %1
%1:
        pushad
        mov ebx, [esp+36]
        mov ebp, [esp+40]
        service %2
        popad
        ret
%endmacro

client_service _rdcu_vmm_begin_nest, 00010083h    ; Begin_Nest_Exec
client_service _rdcu_vmm_end_nest, 00010086h      ; End_Nest_Exec
client_service _rdcu_vmm_resume, 00010085h        ; Resume_Exec
client_service _rdcu_vmm_set_pm, 0001008Ah        ; Set_PM_Exec_Mode
client_service _rdcu_vmm_set_v86, 00010089h       ; Set_V86_Exec_Mode

; void rdcu_vmm_save_client(u32 vm, u32 *client, u32 *buffer)
global _rdcu_vmm_save_client
_rdcu_vmm_save_client:
        pushad
        mov ebx, [esp+36]
        mov edi, [esp+44]
        mov ebp, [esp+40]
        service 0001008Dh        ; Save_Client_State
        popad
        ret

; void rdcu_vmm_restore_client(u32 vm, u32 *client, u32 *buffer)
global _rdcu_vmm_restore_client
_rdcu_vmm_restore_client:
        pushad
        mov ebx, [esp+36]
        mov esi, [esp+44]
        mov ebp, [esp+40]
        service 0001008Eh        ; Restore_Client_State
        popad
        ret

; void rdcu_vmm_far_call(u32 vm, u32 *client, u32 selector, u32 offset)
global _rdcu_vmm_far_call
_rdcu_vmm_far_call:
        pushad
        mov ebx, [esp+36]
        mov ecx, [esp+44]
        mov edx, [esp+48]
        mov ebp, [esp+40]
        service 00010048h        ; Simulate_Far_Call
        popad
        ret

%if RDCU_VMM_TARGET = 0x030A
; Record 0010, sections 6.6 and 22.11: a controller's interrupt line. Operands from the
; Windows 3.1 DDK's VPICD.INC; registers and the descriptor as VDAG31.TXT gives them.
;
; VID_Hw_Int_Proc: EAX the handle, IF clear and left clear. Carry set: not this driver's.
extern _rdcu_irq_dispatch
_rdcu_irq_thunk:
        pushad
        cld
        push eax
        call _rdcu_irq_dispatch
        add esp, 4
        cmp eax, 1               ; carry for 0
        popad                    ; keeps the flags
        ret

; u32 rdcu_vpicd_virtualize(u32 irq): the handle, 0 when refused.
global _rdcu_vpicd_virtualize
_rdcu_vpicd_virtualize:
        pushad
        mov eax, [esp+36]
        push dword 500           ; VID_IRET_Time_Out
        push dword 0             ; VID_IRET_Proc
        push dword 0             ; VID_Mask_Change_Proc
        push dword 0             ; VID_EOI_Proc
        push dword 0             ; VID_Virt_Int_Proc
        push dword _rdcu_irq_thunk
        movzx eax, ax            ; VID_Options 0: the IRQ is not shared
        push eax                 ; VID_IRQ_Number
        mov edi, esp
        service 00030001h        ; VPICD_Virtualize_IRQ
        jnc .have
        xor eax, eax
.have:  add esp, 28
        mov [esp+28], eax
        popad
        ret

; void f(u32 handle), any context.
%macro vpicd_service 2
global %1
%1:
        pushad
        mov eax, [esp+36]
        service %2
        popad
        ret
%endmacro

vpicd_service _rdcu_vpicd_eoi, 00030004h          ; VPICD_Phys_EOI
vpicd_service _rdcu_vpicd_mask, 00030008h         ; VPICD_Physically_Mask
vpicd_service _rdcu_vpicd_unmask, 00030009h       ; VPICD_Physically_Unmask
%endif

%ifdef RDCU_VXD_TRACE
extern _rdcu_vxd_control_c
global _rdcu_vxd_control
_rdcu_vxd_control:
        push dword 'E'
        call _rdcu_vxd_trace
        lea esp, [esp+4]
        jmp _rdcu_vxd_control_c

; cdecl: preserve all registers and flags, including at critical entry.
global _rdcu_vxd_trace
_rdcu_vxd_trace:
        push eax
%assign i 1
%rep 9
%substr byte_at "RDCUVXD: " i
        mov al, byte_at
        out 0E9h, al
%assign i i+1
%endrep
        mov al, [esp+8]
        out 0E9h, al
        mov al, 13
        out 0E9h, al
        mov al, 10
        out 0E9h, al
        pop eax
        ret
%endif

%if RDCU_VMM_TARGET = 0x0300
; Read through src/win386/rdcuvtim.c.
global _rdcu_vmm_time
_rdcu_vmm_time:
%else
global _vmm_system_time
_vmm_system_time:
%endif
        service 0001003Fh        ; Get_System_Time
        ret

; Conventional memory in the System VM (VMM.INC, CB_High_Linear).
CB_High_Linear equ 04h
global _rdcu_vmm_dos_base
_rdcu_vmm_dos_base:
        pushad
        service 00010003h        ; Get_Sys_VM_Handle, EBX = System VM
        mov eax, -1                     ; no VM handle is distinct from base zero
        test ebx, ebx
        jz .done
        mov eax, [ebx+CB_High_Linear]
.done:  mov [esp+28], eax
        popad
        ret

global _vmm_map_phys
_vmm_map_phys:
        pushad
        push dword 0
        push dword [esp+44]     ; byte count
        push dword [esp+44]     ; physical base
        service 0001006Ch       ; _MapPhysToLinear, Windows 3.0/3.1 DDK VMM.INC
        add esp, 12
        mov [esp+28], eax
        popad
        ret

global _vmm_page_alloc
_vmm_page_alloc:
        pushad
        lea ecx, [esp+36]
        push dword [ecx+12]      ; flags
        push dword [ecx+16]      ; out: physical address
        push dword [ecx+8]       ; exclusive physical page limit
        push dword 0             ; lowest physical page
        push dword [ecx+4]       ; alignment mask
        push dword 0             ; no VM
        push dword 1             ; PG_SYS
        push dword [ecx]         ; pages
        service 00010053h
        add esp, 32
        mov ecx, [esp+56]        ; out: linear address
        mov [ecx], edx
        mov [esp+28], eax        ; return the handle through POPAD
        popad
        ret

global _vmm_page_free
_vmm_page_free:
        pushad
        push dword 0
        push dword [esp+40]
        service 00010055h
        add esp, 8
        popad
        ret

global _vmm_set_timeout
_vmm_set_timeout:
        pushad
        mov eax, [esp+36]        ; delay in ms
        mov esi, [esp+40]        ; callback
        mov edx, [esp+44]        ; reference
        service 0001003Ch
        mov [esp+28], esi
        popad
        ret

global _vmm_global_event
_vmm_global_event:
        pushad
        mov esi, [esp+36]        ; callback
        mov edx, [esp+40]        ; reference
        service 0001000Eh
        mov [esp+28], esi
        popad
        ret

%macro cancel 2
global %1
%1:
        pushad
        mov esi, [esp+36]
        service %2
        popad
        ret
%endmacro

cancel _vmm_cancel_timeout, 0001003Eh
%if RDCU_VMM_TARGET = 0x0300
; The 3.1x image has these two from the pinned rdcvvtd.asm, whose object also names VTD_Get_Real_Time.
cancel _vmm_cancel_event, 00010012h

; u32 vpicd_irq_status(u32 irq)
global _vpicd_irq_status
_vpicd_irq_status:
        mov eax, [esp+4]
        service 0003000Bh        ; VPICD_Get_IRQ_Complete_Status, the status in ECX
        mov eax, ecx
        ret
%endif
