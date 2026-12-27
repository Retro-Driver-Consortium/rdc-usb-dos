; ejtcall.asm - EJT.COM: DOS's own eject call, INT 21h AX=440Dh with CH=08h and
; CL=49h, on the drive named on its command line (EJT D), and what DOS answered.
;
; Written new in rdc-usb-dos; test code, not a driver of this project. It
; reads the test build's answer to that call (design record 0002, section
; 4.25: RdcUsbTestEject), which stops the USB device holding the drive, its
; cache flushed first. Prints "EJT OK" when DOS returned with carry clear,
; else "EJT ERR " and AX in hex. Built with NASM: nasm -f bin -o EJT.COM
; ejtcall.asm

        org 100h

        mov si, 81h
.skip:  lodsb
        cmp al, ' '
        je .skip
        cmp al, 0Dh
        je usage
        and al, 0DFh
        sub al, 'A' - 1         ; 1 = A:
        jbe usage
        cmp al, 26
        ja usage
        mov bl, al
        mov ax, 440Dh
        mov cx, 0849h           ; category 08h (disk), minor code 49h (eject)
        mov dx, parm
        int 21h
        jc .err
        mov dx, msg_ok
        mov ah, 09h
        int 21h
        mov ax, 4C00h
        int 21h
.err:   mov [code], ax
        mov dx, msg_err
        mov ah, 09h
        int 21h
        mov ax, [code]
        mov cx, 4
.hex:   rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .dig
        add al, 'A' - '9' - 1
.dig:   mov dl, al
        mov ah, 02h
        int 21h
        pop ax
        loop .hex
        mov dx, msg_crlf
        mov ah, 09h
        int 21h
        mov ax, 4C01h
        int 21h

usage:  mov dx, msg_use
        mov ah, 09h
        int 21h
        mov ax, 4C02h
        int 21h

msg_ok   db "EJT OK", 13, 10, "$"
msg_err  db "EJT ERR $"
msg_crlf db 13, 10, "$"
msg_use  db "EJT d", 13, 10, "$"
code     dw 0
parm     times 16 db 0
