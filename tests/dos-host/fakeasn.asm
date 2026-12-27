; fakeasn.asm - answers INT 2Fh AX=0600h as a resident ASSIGN does (AL=FFh), each run of it
; turning that on or off. Test code for unirun.py (design record 0009, section 5.1), written
; new in rdc-usb-dos. Built by NASM, -f bin, into FAKEASN.COM.
        cpu 386
        bits 16
        org 100h

        jmp     start
old:    dd      0
on:     db      1
hook:   cmp     ax, 06FEh               ; its own call: turned on or off
        je      .turn
        cmp     ax, 0600h
        jne     .pass
        cmp     byte [cs:on], 0
        je      .pass
        mov     al, 0FFh
        iret
.turn:  xor     byte [cs:on], 1
        mov     al, 55h
        iret
.pass:  jmp     far [cs:old]
start:  mov     ax, 06FEh
        int     2Fh
        cmp     al, 55h
        jne     .stay
        mov     ax, 4C00h
        int     21h
.stay:  mov     ax, 352Fh
        int     21h
        mov     [old], bx
        mov     [old + 2], es
        mov     ax, 252Fh
        mov     dx, hook
        int     21h
        mov     dx, start
        int     27h
