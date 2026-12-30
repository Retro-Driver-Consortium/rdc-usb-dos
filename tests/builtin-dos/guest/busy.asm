; SPDX-License-Identifier: GPL-2.0-or-later
; busy.asm - stays resident and keeps INT 08h busy: its INT 1Ch handler reads a port 200
; times before the BIOS's handler ends the interrupt. Test code, not a driver.
;
;   nasm -f bin -o BUSY.COM busy.asm
        cpu 8086
        org 100h

        jmp short install
old     dd 0
tick:   push ax
        push cx
        mov cx, 200
.more:  in al, 61h
        loop .more
        pop cx
        pop ax
        jmp far [cs:old]
install:
        mov ax, 351Ch
        int 21h
        mov [old], bx
        mov [old+2], es
        mov dx, tick
        mov ax, 251Ch
        int 21h
        mov dx, (install - $$ + 100h + 15) / 16
        mov ax, 3100h
        int 21h
