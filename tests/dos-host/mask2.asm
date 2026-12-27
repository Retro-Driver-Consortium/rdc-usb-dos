; mask2.asm - MASK2.SYS, a DOS device driver that masks line 2 of the first
; interrupt controller (the cascade of the second) when it is loaded, for the
; readings of tests/dos-host/irqbase.py --mask2 (design record 0004, section
; 5.10): loaded before RDCUDOS.SYS, it makes the driver find the cascade
; masked, so that what the driver puts back of it can be read.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; A character device named RDCMSK2$ that answers every request done; at INIT
; it sets bit 2 of port 21h and stays resident with its few bytes.
;
; Build: nasm -f bin -o MASK2.SYS mask2.asm

        bits 16
        org 0

hdr:    dd -1
        dw 8000h
        dw strat
        dw intr
        db 'RDCMSK2$'

rq      dd 0

strat:  mov [cs:rq], bx
        mov [cs:rq+2], es
        retf

intr:   push ax
        push bx
        push ds
        lds bx, [cs:rq]
        cmp byte [bx+2], 0
        jne .d
        pushf
        cli
        in al, 21h
        or al, 4
        out 21h, al
        popf
        mov word [bx+0Eh], keep
        mov [bx+10h], cs
.d:     mov word [bx+3], 0100h
        pop ds
        pop bx
        pop ax
        retf

keep:
