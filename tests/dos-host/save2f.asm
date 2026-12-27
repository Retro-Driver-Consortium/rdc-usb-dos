; save2f.asm - SAVE2F.SYS, a device driver for the readings of tests/dos-host/toolmore.py:
; loaded from CONFIG.SYS before RDCUDOS.SYS, it keeps the INT 2Fh vector of that moment at
; 0040:00F0 for TOOLHOOK.COM to put back (toolhook.asm).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build: nasm -f bin -o SAVE2F.SYS save2f.asm

        bits 16
        org 0

        dd -1
        dw 8000h
        dw strat, intr
        db 'SAVE2F$ '
req     dd 0

strat:  mov [cs:req], bx
        mov [cs:req+2], es
        retf

intr:   push ds
        push es
        push bx
        push ax
        les bx, [cs:req]
        mov word [es:bx+3], 8103h       ; every command but INIT: unknown
        cmp byte [es:bx+2], 0
        jne .x
        xor ax, ax
        mov ds, ax
        mov ax, [2Fh*4]
        mov [4F0h], ax
        mov ax, [2Fh*4+2]
        mov [4F2h], ax
        mov word [4F4h], 4632h
        mov word [es:bx+14], resend
        mov [es:bx+16], cs
        mov word [es:bx+3], 0100h
.x:     pop ax
        pop bx
        pop es
        pop ds
        retf
resend:
