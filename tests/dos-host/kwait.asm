; kwait.asm - KWAIT.COM, a program that waits for keys in one of two ways, for
; the readings of tests/dos-host/irqbase.py (design record 0004, section 4).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; KWAIT W   waits in the keyboard BIOS, INT 16h function 00h, key after key,
;           until Esc: a program inside INT 16h, DOS not entered
; KWAIT B   calls neither DOS nor the BIOS: it reads the BIOS's keyboard
;           buffer in the BIOS data area (head at 40:1Ah, tail at 40:1Ch) in
;           a loop and empties it, until it finds Esc there: a program that
;           runs its own code, as a game does
; Both print one line when they start and one when they end.
;
; Build: nasm -f bin -o KWAIT.COM kwait.asm

        bits 16
        org 100h

start:  mov si, 81h
.arg:   lodsb
        cmp al, ' '
        je .arg
        and al, 0DFh
        mov bl, al
        mov dx, begun
        mov ah, 9
        int 21h
        cmp bl, 'B'
        je busy
wait16: xor ah, ah
        int 16h
        cmp ah, 01h
        jne wait16
        jmp done
busy:   mov ax, 40h
        mov es, ax
.l:     mov bx, [es:1Ah]
        cmp bx, [es:1Ch]
        je .l
        cli
        mov bx, [es:1Ah]
        mov ax, [es:bx]
        mov bx, [es:1Ch]
        mov [es:1Ah], bx
        sti
        cmp ah, 01h
        jne .l
done:   mov dx, ended
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

begun   db 'KWAIT BEGUN', 13, 10, '$'
ended   db 'KWAIT ENDED', 13, 10, '$'
