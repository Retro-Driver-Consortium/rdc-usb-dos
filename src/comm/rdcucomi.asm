; rdcucomi.asm - fixed Windows 3.x UART interrupt entry (design record 0016, step 7b).
; The final driver must keep _COMIRQ and DGROUP resident and fixed and build its
; interrupt-time C path for 16-bit registers, without stack checks or Windows calls.
;
; _rdcu_comm_service: Watcom 16-bit large/medium, explicit __far __cdecl,
; int rdcu_comm_service(struct rdcu_ur __far *ur). Segment then offset pushed;
; caller removes both words. AX is zero if idle, as for rdcu_ur_isr. This C
; wrapper supplies the driver's interrupt-safe time to rdcu_ur_isr.
;
; rdcu_com_install / rdcu_com_remove: far register calls, AX = IRQ (1..15),
; DX:BX = port record (DX nonzero); AX = 1 on success, 0 on rejection.
; On probe installation CX carries the original PIC mask byte and PROBE_HELD.
; Zero CX selects ordinary installation, used at reactivation.
; Other registers and flags kept. First open owns the vector and mask bit.
; Last close and detach-all put back the mask bit and the old vector as found,
; including a zero segment. The caller keeps the UART quiet during setup
; and quiesces it before removing its record. Only IRQ 3 and 4 admit two records.
; Install/remove run in task context on its stack and use DOS in all modes.
;
; The Windows 3.1 DDK's 286/COMM/IBMINT.ASM COMHandler walks the ports on
; the hook and rescans a shared line on work. If all four shared sweeps
; report work, set both retry_irq bytes for rdcu_ur_tick.
;
%include "rdcupopf.inc"
; The saved mask bit and vector segment assign EOI ownership for claimed
; and idle IRQs. An originally masked line gets our specific EOI (slave before
; master) and IRET, since its old handler may just IRET.
; An originally unmasked line with a zero saved segment also gets our EOI and IRET.
; Otherwise an originally unmasked line chains with its ISR bits intact.
; Its previous handler must acknowledge every interrupt it receives, even if
; its own sweep finds no work. IBMINT.ASM
; 257-290 can chain without EOI in that case, leaving our claimed IRQ in
; service. Sending EOI before chaining could let the previous handler's
; non-specific EOI clear another in-service level.
;
; Step 7e must test in standard and 386 enhanced mode with a serial mouse
; driver on the same IRQ leaving the line unmasked at install. Check the
; PIC in-service state after delivery, including an IRQ only RDC claims.
; Open for the maintainers - unmasked line at open: trust, or refuse?
; Recommended: trust with this precondition. If it cannot be met, refuse
; the install. The alternative policy leaves all unmasked lines unhooked.

        cpu 8086
        bits 16

%ifdef RDCU_COM_FLAT
        org 0
        %define DATA_SEG 2000h
%else
segment _COMIRQ public class=CODE align=2 use16
segment _DATA public class=DATA align=2 use16
group DGROUP _DATA
        %define DATA_SEG DGROUP
segment _COMIRQ
extern _rdcu_comm_service
global rdcu_com_install, rdcu_com_remove, rdcu_com_detach_all
%endif

S_FIRST         equ 0                   ; far pointer, segment zero means empty
S_SECOND        equ 4
S_OLD           equ 8
S_MASK          equ 12                  ; originally masked bit, or zero
PROBE_HELD      equ 100h                ; rdcucomd.h
S_SHIFT         equ 4
S_SIZE          equ 1 << S_SHIFT

PIC_MASTER      equ 20h
PIC_SLAVE       equ 0A0h
PIC_SPECIFIC    equ 60h                 ; 8259A OCW2, bits 2..0 select the level
PIC_CASCADE     equ 2
PIC_CASCADE_BIT equ 1 << PIC_CASCADE
PIC_READ_IRR    equ 0Ah                 ; 8259A OCW3, RR=1, RIS=0
PIC_READ_ISR    equ 0Bh                 ; 8259A OCW3, RR=1, RIS=1
SWEEP_LIMIT     equ 4
UR_RETRY_IRQ    equ 0                   ; rdcucomu.h

%macro save_regs 0
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
%endmacro

%macro restore_regs 0
        pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
%endmacro

%ifdef RDCU_COM_FLAT
        dw rdcu_com_install, rdcu_com_remove, in_irq, irq_stack, irq_stack_end
        dw _rdcu_comm_service, rdcu_com_detach_all
%endif

irq_entries:
        dw 0
%assign n 1
%rep 15
        dw irq_%+n
%assign n n+1
%endrep

%macro irq_stub 1
irq_%1:
        push ax                         ; space for a far chain target
        push ax
        pushf                           ; live flags at hardware IRQ entry
        push ax
        mov ax, %1
        jmp irq_entry
%endmacro

%assign n 1
%rep 15
        irq_stub n
%assign n n+1
%endrep

irq_entry:
        cli
        save_regs
        mov di, ax
        mov ax, DATA_SEG
        mov ds, ax
        cmp byte [in_irq], 0
        jne .return                    ; the active entry owns the EOI and stack
        ; IRQ 7 and 15 are spurious if the selected PIC never set ISR7.
        mov dx, PIC_MASTER
        cmp di, 7
        je .check_isr
        mov dx, PIC_SLAVE
        cmp di, 15
        jne .active
.check_isr:
        mov al, PIC_READ_ISR
        out dx, al
        in al, dx
        mov ah, al
        mov al, PIC_READ_IRR
        out dx, al
        test ah, 80h
        jnz .active
        cmp di, 15
        jne .return
        call acknowledge_cascade
        jmp short .return

.active:
        mov byte [in_irq], 1

        ; Watcom can address a stack local through a near pointer in DGROUP.
        ; Keep the interrupted frame on its own stack and make SS equal DS.
        mov bx, ss
        mov cx, sp
        mov ax, ds
        mov ss, ax
        mov sp, irq_stack_end
        push bx
        push cx
        cld

        call slot
        call walk
        test ax, ax
        jz .finish_walk
        cmp word [si+S_SECOND+2], 0
        je .finish_walk
        mov bp, SWEEP_LIMIT-1
.rescan:
        call walk
        test ax, ax
        jz .finish_walk
        dec bp
        jnz .rescan
        mov bx, S_FIRST
        call request_retry
        mov bx, S_SECOND
        call request_retry
.finish_walk:
        cmp byte [si+S_MASK], 0
        jne .acknowledge
        cmp word [si+S_OLD+2], 0
        jne .chain
.acknowledge:
        call acknowledge
        call restore_stack
.return:
        restore_regs
        pop ax
        add sp, 6                       ; saved live flags and chain target
        iret

.chain:
        call restore_stack
        ; Eight saved registers, AX and live FLAGS precede the target.
        ; The CPU interrupt frame follows the target and stays in place.
        mov bp, sp
        mov ax, [si+S_OLD]
        mov [bp+20], ax
        mov ax, [si+S_OLD+2]
        mov [bp+22], ax
        restore_regs
        pop ax
        popf_if
        retf

restore_stack:
        pop ax                          ; return on the original stack
        pop cx
        pop bx
        mov ss, bx
        mov sp, cx
        mov byte [in_irq], 0
        push ax
        ret

request_retry:
        mov es, [si+bx+2]
        mov bx, [si+bx]
        mov byte [es:bx+UR_RETRY_IRQ], 1
        ret

acknowledge:
        mov ax, di
        cmp al, 8
        jb acknowledge_master
        sub al, 8
        or al, PIC_SPECIFIC
        out PIC_SLAVE, al
acknowledge_cascade:
        mov al, PIC_CASCADE
acknowledge_master:
        or al, PIC_SPECIFIC
        out PIC_MASTER, al
        ret

walk:
        mov bx, S_FIRST
        call service
        push ax
        mov bx, S_SECOND
        call service
        pop cx
        or ax, cx
        ret

service:
        xor ax, ax
        cmp word [si+bx+2], 0
        je .done
        push word [si+bx+2]
        push word [si+bx]
%ifdef RDCU_COM_FLAT
        call 3000h:_rdcu_comm_service
%else
        call far _rdcu_comm_service
%endif
        add sp, 4
.done:
        ret

rdcu_com_install:
        pushf
        cli
        save_regs
        mov bp, cx
        call select_slot
        jc .reject
        cmp word [si+S_FIRST+2], 0
        je .first
        cmp di, 3
        je .shared
        cmp di, 4
        jne .reject
.shared:
        cmp word [si+S_SECOND+2], 0
        jne .reject
        cmp dx, [si+S_FIRST+2]
        jne .second
        cmp bx, [si+S_FIRST]
        je .reject
.second:
        mov [si+S_SECOND], bx
        mov [si+S_SECOND+2], dx
        jmp helper_ok
.first:
        mov [si+S_FIRST], bx
        mov [si+S_FIRST+2], dx
        call pic_bit
        test bp, PROBE_HELD
        jnz .probe_mask
        in al, dx
        mov ah, al
        or al, ch
        out dx, al
        mov al, ah
        jmp short .save_mask
.probe_mask:
        mov ax, bp
.save_mask:
        and al, ch
        mov [si+S_MASK], al

        push bp
        call dos_vector
        mov ah, 35h
        int 21h
        mov [si+S_OLD], bx
        mov [si+S_OLD+2], es

        mov bx, di
        shl bx, 1
        mov dx, [cs:irq_entries+bx]
        push ds
        push cs
        pop ds
        call set_vector
        pop ds
        pop bp

        test bp, PROBE_HELD
        jnz .cascade
        call pic_bit
        in al, dx
        not ch
        and al, ch
        out dx, al
.cascade:
        cmp di, PIC_CASCADE
        je .claim_master
        cmp di, 8
        jb helper_ok
        inc byte [cascade_users]
        cmp byte [cascade_users], 1
        jne helper_ok
        in al, PIC_MASTER+1
        mov ah, al
        and ah, PIC_CASCADE_BIT
        mov [cascade_mask], ah
        and al, ~PIC_CASCADE_BIT & 0FFh
        out PIC_MASTER+1, al
        jmp helper_ok
.claim_master:
        inc byte [cascade_users]
        cmp byte [cascade_users], 1
        jne helper_ok
        mov al, [si+S_MASK]
        mov [cascade_mask], al
        jmp helper_ok
.reject:
        jmp helper_reject

rdcu_com_remove:
        pushf
        cli
        save_regs
        call select_slot
        jc helper_reject
        cmp dx, [si+S_FIRST+2]
        jne .check_second
        cmp bx, [si+S_FIRST]
        jne .check_second
        mov ax, [si+S_SECOND+2]
        test ax, ax
        jz .last
        mov [si+S_FIRST+2], ax
        mov ax, [si+S_SECOND]
        mov [si+S_FIRST], ax
        jmp short .clear_second
.check_second:
        cmp dx, [si+S_SECOND+2]
        jne helper_reject
        cmp bx, [si+S_SECOND]
        jne helper_reject
.clear_second:
        mov word [si+S_SECOND+2], 0
        jmp helper_ok
.last:
        call remove_last
        jmp helper_ok

; WEP has gated all UARTs. Walk the installed slots so unload cannot be
; blocked by a stale port identity or an undeliverable pending IRQ.
rdcu_com_detach_all:
        pushf
        cli
        save_regs
        mov ax, DATA_SEG
        mov ds, ax
        mov di, 1
.next:
        call slot
        cmp word [si+S_FIRST+2], 0
        je .advance
        mov word [si+S_SECOND+2], 0
        call remove_last
.advance:
        inc di
        cmp di, 16
        jb .next
        jmp helper_ok

remove_last:
        call pic_bit
        in al, dx
        or al, ch
        out dx, al

        push ds
        mov dx, [si+S_OLD]
        mov ds, [si+S_OLD+2]
        call set_vector
        pop ds

        mov word [si+S_FIRST+2], 0
        cmp di, PIC_CASCADE
        je .release_cascade
        call pic_bit
        in al, dx
        not ch
        and al, ch
        or al, [si+S_MASK]
        out dx, al
        cmp di, 8
        jb .done
.release_cascade:
        dec byte [cascade_users]
        jz .restore_cascade
        cmp di, PIC_CASCADE
        jne .done
        xor ah, ah                      ; slave hooks still need IRQ 2
        jmp short .set_cascade
.restore_cascade:
        mov ah, [cascade_mask]
.set_cascade:
        in al, PIC_MASTER+1
        and al, ~PIC_CASCADE_BIT & 0FFh
        or al, ah
        out PIC_MASTER+1, al

.done:
        ret

helper_ok:
        mov ax, 1
        jmp helper_return
helper_reject:
        xor ax, ax
helper_return:
        restore_regs
        popf_if
        retf

select_slot:
        test ax, ax
        jz .invalid
        cmp ax, 15
        ja .invalid
        test dx, dx
        jz .invalid
        mov di, ax
        mov ax, DATA_SEG
        mov ds, ax
        call slot
        clc
        ret
.invalid:
        stc
        ret

slot:
        mov si, di
        mov cl, S_SHIFT
        shl si, cl
        add si, slots
        ret

pic_bit:
        mov cx, di
        and cl, 7
        mov ch, 1
        shl ch, cl
        mov dx, PIC_MASTER+1
        cmp di, 8
        jb .done
        mov dx, PIC_SLAVE+1
.done:
        ret

set_vector:
        call dos_vector
        mov ah, 25h
        int 21h
        ret

dos_vector:
        mov ax, di
        add al, 08h
        cmp di, 8
        jb .done
        add al, 60h                    ; IRQ 8 is vector 70h
.done:
        ret

%ifdef RDCU_COM_FLAT
_rdcu_comm_service:
        retf                           ; test trap with a distinct code segment
%else
segment _DATA
%endif
        align 2
slots           times 16*S_SIZE db 0
in_irq          db 0
cascade_users   db 0
cascade_mask    db 0
        align 2
irq_stack       times 1024 db 0
irq_stack_end:
