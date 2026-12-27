; rtctake.asm - RTCTAKE.COM, a program that takes the real-time clock's
; periodic interrupt for itself, for the readings of tests/dos-host/irqbase.py
; with the driver's faster poll (design record 0004, section 5.2).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; It hooks INT 70h with a handler of its own that reads register C, counts,
; sends the two ends of interrupt and does not chain; sets the rate 256 Hz
; (register A's low four bits 8) and the periodic interrupt's enable; counts
; for 36 BIOS ticks; then, as such programs do, turns the periodic interrupt
; off, sets the rate back to 1,024 Hz, puts the vector back and ends. It
; prints one line:  TAKE N=nnnn  (the interrupts it counted).
;
; Build: nasm -f bin -o RTCTAKE.COM rtctake.asm

        bits 16
        org 100h

start:  mov ax, 3570h
        int 21h
        mov [old], bx
        mov [old+2], es
        mov ax, 2570h
        mov dx, isr
        int 21h
        cli
        mov al, 0Ah
        out 70h, al
        in al, 71h
        and al, 0F0h
        or al, 08h
        mov ah, al
        mov al, 0Ah
        out 70h, al
        mov al, ah
        out 71h, al
        mov al, 0Bh
        out 70h, al
        in al, 71h
        or al, 40h
        mov ah, al
        mov al, 0Bh
        out 70h, al
        mov al, ah
        out 71h, al
        in al, 0A1h
        and al, 0FEh
        out 0A1h, al
        sti
        call ticks
        mov bx, ax
.w:     call ticks
        sub ax, bx
        cmp ax, 36
        jb .w
        cli
        mov al, 0Bh
        out 70h, al
        in al, 71h
        and al, 0BFh
        mov ah, al
        mov al, 0Bh
        out 70h, al
        mov al, ah
        out 71h, al
        mov al, 0Ah
        out 70h, al
        in al, 71h
        and al, 0F0h
        or al, 06h
        mov ah, al
        mov al, 0Ah
        out 70h, al
        mov al, ah
        out 71h, al
        mov al, 0Dh
        out 70h, al
        sti
        push ds
        lds dx, [old]
        mov ax, 2570h
        int 21h
        pop ds
        mov dx, msg
        mov ah, 9
        int 21h
        mov ax, [count]
        call hex4
        mov dx, nl
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

isr:    push ax
        mov al, 0Ch
        out 70h, al
        in al, 71h
        inc word [cs:count]
        mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        iret

ticks:  push es
        mov ax, 40h
        mov es, ax
        mov ax, [es:6Ch]
        pop es
        ret

hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        mov ah, 2
        int 21h
        ret

old     dd 0
count   dw 0
msg     db 'TAKE N=$'
nl      db 13, 10, '$'
