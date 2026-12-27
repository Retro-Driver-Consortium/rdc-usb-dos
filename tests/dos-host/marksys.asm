; marksys.asm - CONFIG.SYS load-order markers for record 0002, section 4.49.
; Test code. Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build with -DMARK_NAME=MARK1 or -DMARK_NAME=MARK2.

        bits 16
        org 0
        %defstr marker MARK_NAME

        dd -1
        dw 8000h                ; a character device
        dw strat
        dw intr
        db marker, '   '

rqp     dd 0

strat:  mov [cs:rqp], bx
        mov [cs:rqp+2], es
        retf

intr:   push ax
        push bx
        push ds
        lds bx, [cs:rqp]
        mov word [bx+3], 0100h  ; done
        cmp byte [bx+2], 0
        jne .done
        mov word [bx+14], init  ; keep just the header and request handlers
        mov [bx+16], cs
        call init
.done:  pop ds
        pop bx
        pop ax
        retf

init:   pushf
        pusha
        push es
        push cs
        pop ds
        mov dx, message
        mov ah, 09h
        int 21h
        mov si, message
        mov cx, message_end - message
        cld
.e9:    cs lodsb
        out 0E9h, al
        loop .e9
        pop es
        popa
        popf
        ret

message db marker, 13, 10
message_end:
        db '$'
