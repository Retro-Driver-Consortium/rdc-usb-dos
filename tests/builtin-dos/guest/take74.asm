; SPDX-License-Identifier: GPL-2.0-or-later
; take74.asm - while Scroll Lock is on, INT 74h is this program's: it reads port 60h, whatever
; is there, and passes nothing on, as a mouse driver of its own would. Off again, the vector is
; put back. For the guests of the built-in driver. Test code, not a driver.
;
;   nasm -f bin -o TAKE74.COM take74.asm
        cpu 386
        org 100h

        jmp start
old08   dd 0
old74   dd 0
taken   db 0

int08:  pushf
        call far [cs:old08]
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov al, [417h]
        shr al, 4
        and al, 1                       ; Scroll Lock
        cmp al, [cs:taken]
        je .x
        mov [cs:taken], al
        test al, al
        jz .back
        mov eax, [74h*4]
        mov [cs:old74], eax
        mov ax, cs
        shl eax, 16
        mov ax, int74
        mov [74h*4], eax
        jmp short .x
.back:  mov eax, [cs:old74]
        mov [74h*4], eax
.x:     pop ds
        pop eax
        iret

int74:  push ax
        in al, 60h
        mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        iret

start:  mov ax, 3508h
        int 21h
        mov [old08], bx
        mov [old08+2], es
        mov ax, 2508h
        mov dx, int08
        int 21h
        mov dx, start
        int 27h
