; i13gone.asm - I13GONE.COM: a BIOS disk number read and written while its disk is out, for
; the readings of tests/dos-host/edgerun.py (design record 0018, section 8, idea 2).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   I13GONE dd      dd the drive number in hex: 03h and 02h of sector 1, 43h and 42h of LBA
;                   10, 40 and 70000, the writes of a pattern; a line of each: the call, CF
;                   and AX. "I13GONE: done" last.
;
; Build: nasm -f bin -o I13GONE.COM i13gone.asm

        bits 16
        cpu 386
        org 100h

        cld
        mov si, 82h
        call hexb
        mov [drv], al
        mov di, buf
        mov cx, 256
        mov ax, 0DEADh
        rep stosw
        mov ax, 0301h
        call chs
        mov ax, 0201h
        call chs
        mov dword [pk+8], 10
        call two
        mov dword [pk+8], 40
        call two
        mov dword [pk+8], 70000
        call two
        mov si, s_done
        call puts
        mov ax, 4C00h
        int 21h
chs:    mov [cur], ax
        mov bx, buf
        mov cx, 1
        mov dh, 0
        mov dl, [drv]
        int 13h
        jmp line
two:    mov ax, 4300h
        call ext
        mov ax, 4200h
ext:    mov [cur], ax
        mov word [pk+2], 1
        mov si, pk
        mov dl, [drv]
        mov [pk+6], cs
        int 13h
line:   pushf
        push ax
        mov ax, [cur]
        call hex4
        mov si, s_cl
        call puts
        pop cx
        pop ax
        and al, 1
        call hex1
        call sp1
        mov ax, cx
        call hex4
        jmp crlf

%include "edgelib.inc"

s_cl    db ': ', 0
s_done  db 'I13GONE: done', 13, 10, 0
cur     dw 0
drv     db 0
pk      db 16, 0
        dw 1
        dw buf, 0
        dd 0, 0
buf:    resb 512
