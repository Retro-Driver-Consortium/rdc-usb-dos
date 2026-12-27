; rdcucoml.asm - RDCUCOMM.DRV library entry and host thunks
; (design record 0016, sections 13.3.1 and 13.3.2). Written new here.
        cpu 8086
        bits 16

%include "rdcupopf.inc"
segment _TEXT public class=CODE align=16 use16
segment _DATA public class=DATA align=2 use16
group DGROUP _DATA
segment _TEXT

extern _rdcu_comm_start, _rdcu_comm_tick, COMM_BIOS_SELECTOR
global LIBENTRY, rdcu_comm_bios, rdcu_comm_ps2, rdcu_comm_timer

; The loader provides DS. Return AX = 0 if the SYSTEM timer could not start.
..start:
LIBENTRY:
        cld
        jmp far _rdcu_comm_start

; KERNEL's absolute export __0040H resolves an offset fixup to the selector.
rdcu_comm_bios:
        mov ax, COMM_BIOS_SELECTOR
        retf

; INT 15h/C0 configuration table, model and submodel as in the DDK
; IBMSETUP.ASM LoadLib check. The BIOS owns the returned pointer.
rdcu_comm_ps2:
        pushf
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
        mov ah, 0C0h
        int 15h
        jc .absent
        cmp byte [es:bx+2], 0F8h
        je .present
        cmp byte [es:bx+2], 0FCh
        jne .absent
        cmp byte [es:bx+3], 4
        je .present
        cmp byte [es:bx+3], 5
        jne .absent
.present:
        mov ax, 1
        jmp short .done
.absent:
        xor ax, ax
.done:
        pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        popf_if
        retf

; Keep C dispatch on a private stack, independent of SYSTEM and the UART
; IRQ stack. Claim it before restoring the caller's interrupt state.
rdcu_comm_timer:
        pushf
        push ax
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
        mov ax, DGROUP
        mov ds, ax
        cli
        cmp byte [timer_active], 0
        jne .restore
        mov byte [timer_active], 1
        mov bp, sp
        mov dx, [bp+18]                 ; flags saved before CLI
        mov bx, ss
        mov cx, sp
        mov ss, ax
        mov sp, timer_stack_end
        push bx
        push cx
        push dx
        popf_if
        cld
        call far _rdcu_comm_tick
        cli
        pop cx
        pop bx
        mov ss, bx
        mov sp, cx
        mov byte [timer_active], 0
.restore:
        pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        popf_if
        retf

segment _DATA
timer_active    db 0
        align 2
timer_stack     times 512 db 0
timer_stack_end:
