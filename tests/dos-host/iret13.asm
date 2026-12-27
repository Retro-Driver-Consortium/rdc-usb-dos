; iret13.asm - IRET13.SYS, a device driver for the readings of tests/dos-host/i13run.py:
; loaded from CONFIG.SYS before RDCUDOS.SYS, so that it lies below it in INT 13h's chain,
; it answers two functions of INT 13h of its own and passes every other on.
;
;   AH=EEh  AX=00A5h, the result flags SF, ZF, AF, PF and CF from AL, OF from bit 0 of BL,
;           in the caller's frame, by IRET: IF comes back as the caller's frame has it
;   AH=EDh  the same flags, by STI and RETF 2: IF comes back set
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build: nasm -f bin -o IRET13.SYS iret13.asm

        bits 16
        cpu 386
        org 0

        dd -1
        dw 8000h
        dw strat, intr
        db 'IRET13$ '
req     dd 0
old13   dd 0

strat:  mov [cs:req], bx
        mov [cs:req+2], es
        retf

i13:    cmp ah, 0EEh
        je .own
        cmp ah, 0EDh
        je .own
        jmp far [cs:old13]
.own:   push bp
        mov bp, sp                      ; [bp] BP, +2 IP, +4 CS, +6 the INT's flags
        push dx
        mov dl, al
        and dx, 00D5h
        test bl, 1
        jz .no
        or dh, 08h
.no:    and word [bp+6], 0F72Ah
        or [bp+6], dx
        pop dx
        cmp ah, 0EDh
        mov ax, 00A5h
        je .ret
        pop bp
        iret
.ret:   push word [bp+6]
        or word [bp-2], 0200h           ; IF set in the flags given back
        popf
        pop bp
        retf 2

intr:   push ds
        push es
        push bx
        push ax
        les bx, [cs:req]
        mov word [es:bx+3], 8103h       ; every command but INIT: unknown
        cmp byte [es:bx+2], 0
        jne .x
        xor ax, ax
        mov ds, ax
        mov ax, [13h*4]
        mov [cs:old13], ax
        mov ax, [13h*4+2]
        mov [cs:old13+2], ax
        cli
        mov word [13h*4], i13
        mov [13h*4+2], cs
        sti
        mov word [es:bx+14], resend
        mov [es:bx+16], cs
        mov word [es:bx+3], 0100h
.x:     pop ax
        pop bx
        pop es
        pop ds
        retf
resend:
