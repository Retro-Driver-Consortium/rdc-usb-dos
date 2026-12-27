; vdump.asm - VDUMP.COM: prints the FLAGS a processor gives with bits 12 to 15 written 0 and
; written 1, and writes the colour text screen (25 rows of 80) to SCREEN.BIN. For
; tests/dos-host/cpu86run.py.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build: nasm -f bin -o VDUMP.COM vdump.asm

        bits 16
        cpu 8086
        org 100h

        mov dx, m1
        mov ah, 9
        int 21h
        pushf
        pop ax
        and ax, 0FFFh
        push ax
        popf
        pushf
        pop ax
        call hex
        mov dx, m2
        mov ah, 9
        int 21h
        pushf
        pop ax
        or ax, 7000h
        push ax
        popf
        pushf
        pop ax
        push ax
        and ax, 8FFFh
        push ax
        popf
        pop ax
        call hex
        mov dx, m3
        mov ah, 9
        int 21h
        mov dx, fname
        xor cx, cx
        mov ah, 3Ch
        int 21h
        jc .x
        mov bx, ax
        push ds
        mov ax, 0B800h
        mov ds, ax
        xor dx, dx
        mov cx, 4000
        mov ah, 40h
        int 21h
        pop ds
        mov ah, 3Eh
        int 21h
.x:     mov ax, 4C00h
        int 21h

hex:    mov cx, 4
.l:     push cx
        mov cl, 4
        rol ax, cl
        pop cx
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     mov dl, al
        mov ah, 2
        int 21h
        pop ax
        loop .l
        ret
m1      db 'VDUMP: FLAGS with bits 12 to 15 written 0: $'
m2      db ', bits 12 to 14 written 1: $'
m3      db 13, 10, '$'
fname   db 'SCREEN.BIN', 0
