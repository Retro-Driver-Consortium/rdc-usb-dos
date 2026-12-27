; ioctlq.asm - IOCTLQ.COM: what a drive answers to DOS's generic IOCTL query (INT 21h
; AX=4411h), for the readings of tests/dos-host/edgerun.py (design record 0002, section
; 4.39).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   IOCTLQ d
;     d a drive letter. For categories 08h and 48h a line of the minor codes (in hex) the
;     query says are served, then for 60h, 66h and 67h of each category the call itself
;     (AX=440Dh): CF, AX, and the first 8 bytes of its buffer. Last "IOCTLQ: done".
;
; Build: nasm -f bin -o IOCTLQ.COM ioctlq.asm

        bits 16
        cpu 386
        org 100h

        cld
        mov al, [82h]
        and al, 0DFh
        sub al, 'A' - 1
        mov [drv], al
        mov byte [c], 08h
        call cat
        mov byte [c], 48h
        call cat
        mov si, s_done
        call puts
        mov ax, 4C00h
        int 21h

cat:    mov si, s_q
        call puts
        mov al, [c]
        call hex2
        mov si, s_col
        call puts
        mov byte [f], 0
.l:     mov ax, 4411h
        mov bl, [drv]
        mov bh, 0
        mov ch, [c]
        mov cl, [f]
        int 21h
        jc .n
        call sp1
        mov al, [f]
        call hex2
.n:     inc byte [f]
        jnz .l
        call crlf
        mov byte [f], 60h
        call one
        mov byte [f], 66h
        call one
        mov byte [f], 67h
one:    mov di, buf
        mov cx, 256
        mov al, 0
        rep stosb
        mov ax, 440Dh
        mov bl, [drv]
        mov bh, 0
        mov ch, [c]
        mov cl, [f]
        mov dx, buf
        int 21h
        pushf
        mov [ax1], ax
        mov si, s_c
        call puts
        mov al, [c]
        call hex2
        mov al, [f]
        call hex2
        mov si, s_col
        call puts
        call sp1
        pop ax
        and al, 1
        call hex1
        call sp1
        mov ax, [ax1]
        call hex4
        mov bx, 0
.b:     call sp1
        mov al, [buf+bx]
        call hex2
        inc bx
        cmp bx, 8
        jb .b
        jmp crlf

%include "edgelib.inc"

drv     db 0
c       db 0
f       db 0
ax1     dw 0
s_q     db 'QUERY ', 0
s_c     db 'CALL ', 0
s_col   db ':', 0
s_done  db 'IOCTLQ: done', 13, 10, 0
buf:    resb 256
