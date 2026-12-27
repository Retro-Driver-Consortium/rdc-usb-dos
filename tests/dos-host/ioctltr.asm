; ioctltr.asm - IOCTLTR.COM: a resident program that writes every generic IOCTL (INT 21h
; AX=440Dh) and query (AX=4411h) made in DOS to port E9h, with its answer, for the readings
; of tests/dos-host/edgerun.py (design record 0002, section 4.39). Read track and write
; track (61h, 41h) are left out, being many.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   Each: "iot: AX CX BX -> flags AX", in hex.
;
; Build: nasm -f bin -o IOCTLTR.COM ioctltr.asm

        bits 16
        cpu 386
        org 100h

        jmp start
old     dd 0

int21:  cmp ax, 440Dh
        je .t
        cmp ax, 4411h
        je .t
.o:     jmp far [cs:old]
.t:     cmp cl, 61h
        je .o
        cmp cl, 41h
        je .o
        push ax
        push si
        mov si, m1
        call e9s
        call e9w
        call e9sp
        mov ax, cx
        call e9w
        call e9sp
        mov ax, bx
        call e9w
        pop si
        pop ax
        pushf
        call far [cs:old]
        pushf
        push ax
        push bp
        push si
        mov si, m2
        call e9s
        mov bp, sp
        mov ax, [bp+6]                  ; the flags the call left
        call e9w
        call e9sp
        mov ax, [bp+4]
        call e9w
        mov si, m3
        call e9s
        pop si
        pop bp
        pop ax
        popf
        retf 2

e9s:    push ax
.l:     mov al, [cs:si]
        inc si
        test al, al
        jz .x
        out 0E9h, al
        jmp .l
.x:     pop ax
        ret
e9sp:   push ax
        mov al, ' '
        out 0E9h, al
        pop ax
        ret
e9w:    push ax
        mov al, ah
        call .b
        pop ax
.b:     push ax
        shr al, 4
        call .n
        pop ax
.n:     push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     out 0E9h, al
        pop ax
        ret
m1      db 'iot: ', 0
m2      db ' -> ', 0
m3      db 13, 10, 0

start:  mov ax, 3521h
        int 21h
        mov [old], bx
        mov [old+2], es
        mov dx, int21
        mov ax, 2521h
        int 21h
        mov dx, start
        add dx, 15
        shr dx, 4
        mov ax, 3100h
        int 21h
