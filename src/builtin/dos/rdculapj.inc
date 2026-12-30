; rdculapj.inc - RDCULAP.SYS: the INIT half of the keyboard controller's part (design record
; 0058, section 9: a start has 10 s, and an owed AEh is not discarded). NASM, bits 16,
; included after the resident end, with rdculapk.inc before it. Written new in rdc-usb-dos.

; Starts the budget (kbw_tick counts it: hook INT 08h first) and sees that the controller
; takes commands. CF=1: nothing may be taken; the line is printed. Interrupts come back on.
kbi_start:
        push ax
        push cx
        push dx
        or byte [cs:kb_flags], KBF_START
        mov word [cs:kb_ticks], 0
        mov byte [cs:kb_spent], 0
        sti
        mov cx, KB_50MS
        call kb_ibf
        jnc .done
        mov cx, KB_50MS
        call kb_ibf
        jnc .done
        pushf                           ; owed here, not left to a tick: IRQ 0 may be masked
        cli
        call kb_owe
        popf
        call kbi_say
        stc
.done:  pop dx
        pop cx
        pop ax
        ret

; AL = 0 started, 1 failed. CF=1: stay loaded with the timer hook alone (kbw_tick): an AEh
; is still owed (the line is printed), or a failed start leaves the port off.
kbi_end:
        push ax
        push cx
        push dx
        push si
        push ax
        and byte [cs:kb_flags], ~KBF_START
        mov byte [cs:kb_spent], 0       ; the budget is a start's
        cmp byte [cs:kb_ae], 0
        je .sent
        mov cx, KB_20MS
        call kb_ibf
        pushf
        cli
        mov si, kb_ae
        mov ah, 0AEh
        call kb_step
        popf
.sent:  pop ax
        cmp byte [cs:kb_ae], 0
        je .port
        call kbi_say
        jmp short .stay
.port:  cmp al, 1
        jne .go
        test byte [cs:kb_state], KB_SHUT
        jz .go
.stay:  stc
        jmp short .done
.go:    clc
.done:  pop si
        pop dx
        pop cx
        pop ax
        ret

kbi_say:
        test byte [cs:kb_flags], KBF_SAID
        jnz .said
        or byte [cs:kb_flags], KBF_SAID
        push ds
        push cs
        pop ds
        mov dx, kbi_dead
        mov ah, 9
        int 21h
        pop ds
.said:  ret

kbi_dead:
        db 'RDCULAP: the keyboard controller does not answer. Turn the PC off and on again.', 13, 10
        db 'To start without this driver, press F8 when DOS starts.', 13, 10, '$'
