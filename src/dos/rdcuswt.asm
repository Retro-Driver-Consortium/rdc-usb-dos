; rdcuswt.asm - RDCUCORE.BIN: the work stack's switch, and the fresh stack's thunk.
;
; Written new in rdc-usb-dos; its design record is design record 0002, section 4.2
; (proposed), the DOS host's record of the switch that rdc-usb-core's record 0007
; decided each host with no thread carries as its own assembly (maintainers: "Accept
; all four"; "Yes, a parked stack is fine"). Not from WINUSB.
;
; void __cdecl rdcu_switch(u32 *save, u32 sp)
;   The calling convention is __cdecl on both sides (rdcutest.c declares it so), not
;   Open Watcom's register convention: the arguments on the stack, EAX, ECX and EDX
;   the callee's to change, EBX, ESI, EDI and EBP kept. The switch pushes EBP, EBX,
;   ESI, EDI and EFLAGS on the stack it leaves, stores ESP through save, loads sp,
;   and pops the same from the stack it arrives on. DS, ES, FS, GS and SS are the
;   flat selectors on both sides and are not touched. DF is clear on both sides
;   (pm32 clears it on every entry; the compiled code keeps it clear). IF is clear on
;   both sides and stays so: the EFLAGS popped were saved with IF clear, or are the
;   fresh stack's 2.
;
; rdcu_work_start
;   The return address of a fresh work stack's frame (rdcutest.c, work_fresh): it
;   calls the work body, which never returns; if it did, UD2 raises an exception,
;   which the shell's exception report shows and halts on (record 0002, section 4).
;
; rdcu_ctx_start
;   The return address of a fresh work context's frame (rdcuctx.c, fresh), one
;   context per handle of rdc-usb-core's rdcutbt.h (design record 0034, sections
;   3.2 and 9; question 875): the frame's EBX, which rdcu_switch pops, is the
;   context, given to the context's body as its one __cdecl argument. The body
;   never returns; if it did, UD2, as above. Each context's saved stack pointer
;   and state are rdcuctx.c's, given to rdcu_switch as its save argument.

        bits 32

segment _TEXT public class=CODE use32 align=16

global _rdcu_switch
global _rdcu_work_start
extern _rdcu_work_body
global _rdcu_ctx_start
extern _rdcu_ctx_body

_rdcu_switch:
        mov eax, [esp+4]                ; save
        mov edx, [esp+8]                ; sp
        push ebp
        push ebx
        push esi
        push edi
        pushfd
        mov [eax], esp
        mov esp, edx
        popfd
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

_rdcu_work_start:
        call _rdcu_work_body
        ud2

_rdcu_ctx_start:
        push ebx                        ; the context
        call _rdcu_ctx_body
        ud2
