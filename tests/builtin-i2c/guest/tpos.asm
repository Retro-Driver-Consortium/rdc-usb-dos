; SPDX-License-Identifier: GPL-2.0-or-later
; TPOS.COM - a test program: INT 33h's position, buttons and presses, and the keys typed, kept
; on the screen's first rows for the script that reads them. Esc ends it. Test code of
; rdc-usb-dos (design record 0062, section 10).
;   nasm -f bin -o TPOS.COM tpos.asm
        bits 16
        org 100h
start:  mov ax, 3
        int 10h
        xor ax, ax
        int 33h
        mov [there], ax
        mov ax, 0B800h
        mov es, ax
        cld
.loop:  mov di, 0
        mov ax, 3
        int 33h
        mov [pos], cx
        mov [pos+2], dx
        mov [pos+4], bx
        mov ax, 5
        xor bx, bx
        int 33h
        add [pos+6], bx
        test bx, bx
        jz .right
        mov [pos+10], cx
        mov [pos+12], dx
.right: mov ax, 5
        mov bx, 1
        int 33h
        add [pos+8], bx
        mov si, line
.text:  lodsb
        test al, al
        jz .shown
        cmp al, 0FFh
        je .number
        mov ah, 7
        stosw
        jmp .text
.number:
        lodsb
        movzx bx, al
        mov dx, [there+bx]
        mov cx, 4
.digit: rol dx, 4
        mov al, dl
        and al, 15
        add al, '0'
        cmp al, '9'
        jbe .put
        add al, 7
.put:   mov ah, 7
        stosw
        loop .digit
        jmp .text
.shown: int 28h                         ; as the prompt does while it waits
        mov ah, 1
        int 16h
        jz .loop
        xor ax, ax
        int 16h
        cmp al, 27
        je .end
        mov di, [keys]
        cmp di, 318
        jae .loop
        mov ah, 7
        stosw
        mov [keys], di
        jmp .loop
.end:   mov ax, 4C00h
        int 21h

there   dw 0
pos     times 7 dw 0
keys    dw 160 + 10
%macro num 2
        db %1, 0FFh, %2
%endmacro
line:   num 'TPOS M=', 0
        num ' X=', 2
        num ' Y=', 4
        num ' B=', 6
        num ' L=', 8
        num ' R=', 10
        num ' LX=', 12
        num ' LY=', 14
        db 0
