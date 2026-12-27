; modeset.asm - MSET.COM, a program for the reading of issue 0004 by
; tests/dos-host/readrun.py: the video BIOS asked for a graphics mode many
; times, as Windows 2 asks once when it starts.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; MSET      sets mode 10h (640 by 350, 16 colours: the BIOS clears the video
;           memory at A0000h) and then mode 03h, 100 times, writing the
;           letter m to port E9h after each pair, then prints: MSET DONE
;
; Build: nasm -f bin -o MSET.COM modeset.asm

        bits 16
        org 100h

start:  mov cx, 100
.l:     mov ax, 0010h
        int 10h
        mov ax, 0003h
        int 10h
        mov al, 'm'
        out 0E9h, al
        loop .l
        mov al, 0Ah
        out 0E9h, al
        mov dx, done
        mov ah, 09h
        int 21h
        mov ax, 4C00h
        int 21h

done    db 'MSET DONE', 13, 10, '$'
