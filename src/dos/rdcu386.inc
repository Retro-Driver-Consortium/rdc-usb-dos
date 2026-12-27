; rdcu386.inc - RDCUDOS.SYS: the processor tested at INIT before the first instruction that
; needs a 386, in the part of the driver that INIT discards.
;
; Written new in rdc-usb-dos (design record 0013, section 3.3, D3).
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Every instruction here is the 8086's (the assembler holds it to that). The request
; entry comes here for the INIT request with the caller's DS and ES on the stack and every
; other register as DOS gave it; a 386 goes back to it, at interrupt.is386, with them
; unchanged. Anything less is answered here: the message, the error and no units.

        cpu 8086

; CF set: less than a 386. FLAGS bits 12 to 15 read 1 and cannot be cleared on an 8086,
; and read 0 and cannot be set on a 286 in real mode; a 386 sets bits 12 to 14, or reads
; some of them set, and reads bit 15 as 0 (Intel's application note AP-485, its procedure
; get_cpu_type). On a 386 FLAGS are put back, CF clear; AX and BX are kept.
cpu_386:
        push ax
        push bx
        pushf
        pop bx
        mov ax, bx
        and ax, 0FFFh
        push ax
        popf
        pushf
        pop ax
        and ax, 0F000h
        cmp ax, 0F000h
        je .less
        mov ax, bx
        or ax, 7000h
        push ax
        popf
        pushf
        pop ax
        and ax, 7000h
        jz .less
        push bx
        popf
        clc
        jmp short .x
.less:  stc
.x:     pop bx
        pop ax
        ret

cpu_init:
        call cpu_386
        jc .less
        jmp interrupt.is386
.less:  push ax
        push bx
        push dx
        push cs
        pop ds
        mov dx, msg_no386
        mov ah, 09h
        int 21h
        les bx, [reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], 0
        mov [es:bx+10h], cs
        mov word [es:bx+3], 810Ch       ; error, done, general failure
        pop dx
        pop bx
        pop ax
        pop es
        pop ds
        ret

        cpu default
