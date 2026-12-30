; i13lba.asm - the BIOS's second hard disk (81h) read and written by INT 13h 42h and 43h at the
; prompt, for nvmerun.py: I13LBA n, n one digit: LBA 0 to 7 read, 512 bytes of that digit
; written at LBA 60 (between the partition table and the partition), LBA 60 read back; the 9
; sectors read go to C:\RDCU\I13n.BIN. Prints I13 DONE, or I13 ERROR and the failing step's letter.
; Test code, not a driver of this project; written new in rdc-usb-dos.
;
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
        org 100h
        cpu 386
        cld
        mov di, pat
        mov cx, 512
        mov al, [82h]                   ; the command line's first character
        mov [digit], al
        rep stosb
        mov si, dap
        mov ax, 4200h
        mov byte [step], 'R'
        call disk
        mov si, dapw
        mov ax, 4300h
        mov byte [step], 'W'
        call disk
        mov si, dapb
        mov ax, 4200h
        mov byte [step], 'B'
        call disk
        mov byte [step], 'F'
        mov ah, 3Ch
        xor cx, cx
        mov dx, name
        int 21h
        jc bad
        mov bx, ax
        mov ah, 40h
        mov cx, 4608
        mov dx, buf
        int 21h
        jc bad
        mov ah, 3Eh
        int 21h
        mov dx, done
        jmp short say
; AX the function, DS:SI the packet, on drive 81h
disk:   mov [si+6], ds
        mov dl, 81h
        push ds
        push es
        int 13h
        pop es
        pop ds
        jc bad0
        ret
bad0:   pop ax
bad:    mov dx, err
say:    mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h
name    db 'C:\RDCU\I13'
digit   db '?.BIN', 0
done    db 'I13 DONE', 13, 10, '$'
err     db 'I13 ERROR '
step    db '?', 13, 10, '$'
        align 16
dap     dw 16, 8, buf, 0, 0, 0, 0, 0
dapw    dw 16, 1, pat, 0, 60, 0, 0, 0
dapb    dw 16, 1, buf + 4096, 0, 60, 0, 0, 0
buf     equ $
pat     equ buf + 4608
