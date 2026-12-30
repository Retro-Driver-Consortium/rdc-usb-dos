; SPDX-License-Identifier: GPL-2.0-or-later
; no1606.asm - NO1606.COM, for enh.py: keeps INT 2Fh function 1606h, the broadcast of the end
; of Windows, to itself, so that the drivers loaded before it see a Windows that ended
; without a word, as after a crash. Test code, not a driver of this project.
;   nasm -f bin -o NO1606.COM no1606.asm
        cpu 386
        org 100h
        jmp start
old     dd 0
new:    cmp ax, 1606h
        jne .on
        iret
.on:    jmp far [cs:old]
start:  mov ax, 352Fh
        int 21h
        mov [old], bx
        mov [old+2], es
        mov dx, new
        mov ax, 252Fh
        int 21h
        mov dx, start
        int 27h
