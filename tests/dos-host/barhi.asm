; barhi.asm - BARHI.SYS, a device driver for the reading of roadmap task 1.6
; (tests/dos-host/readrun.py, scenario above4g).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Loaded from CONFIG.SYS before RDCUDOS.SYS, it gives every xHCI on PCI bus 0
; whose register BAR is 64 bits wide (PCI Local Bus Specification 3.0, section
; 6.2.5.1: a memory BAR with bits 2:1 = 10b) an address above 4 GB: memory
; decoding off in the command register, 1 written to the BAR's upper half,
; decoding on again. So the next driver finds the controller as a firmware
; with its devices placed above 4 GB leaves it. It prints one line for each
; controller it changed, or that it found none. An emulator's controller only:
; on a machine this takes the controller away from its BIOS.
;
; Build: nasm -f bin -o BARHI.SYS barhi.asm

        bits 16
        org 0

        dd -1
        dw 8000h
        dw strat
        dw intr
        db 'BARHI$$$'

reqptr  dd 0

strat:  mov [cs:reqptr], bx
        mov [cs:reqptr+2], es
        retf

intr:   push es
        push bx
        les bx, [cs:reqptr]
        cmp byte [es:bx+2], 0
        jne .done
        call init
        les bx, [cs:reqptr]
        mov word [es:bx+14], resident_end
        mov [es:bx+16], cs
.done:  mov word [es:bx+3], 0100h
        pop bx
        pop es
        retf

resident_end:

; BL = device * 8 + function, CL = register: the dword into EAX
cfgadr: movzx eax, bl
        shl eax, 8
        mov al, cl
        or eax, 80000000h
        mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        ret

init:   pushad
        push ds
        push cs
        pop ds
        xor bx, bx
.l:     mov cl, 8
        call cfgadr
        in eax, dx
        shr eax, 8
        cmp eax, 0C0330h
        jne .n
        mov cl, 10h
        call cfgadr
        in eax, dx
        and al, 7
        cmp al, 4
        jne .n
        mov cl, 4
        call cfgadr
        in eax, dx
        push eax
        and al, 0FDh
        out dx, eax
        mov cl, 14h
        call cfgadr
        mov eax, 1
        out dx, eax
        mov cl, 4
        call cfgadr
        pop eax
        out dx, eax
        inc byte [found]
        mov al, bl
        shr al, 3
        call hex8
        mov [t_dev], ax
        mov al, bl
        and al, 7
        add al, '0'
        mov [t_fn], al
        mov dx, t_moved
        mov ah, 9
        int 21h
.n:     inc bl
        jnz .l
        cmp byte [found], 0
        jne .x
        mov dx, t_none
        mov ah, 9
        int 21h
.x:     pop ds
        popad
        ret

; AL: its two hex digits into AL (high) and AH (low)
hex8:   mov ah, al
        shr al, 4
        and ah, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .a
        add al, 7
.a:     add ah, '0'
        cmp ah, '9'
        jbe .b
        add ah, 7
.b:     ret

found   db 0
t_moved db 'BARHI: xHCI at 00:'
t_dev   db '00.'
t_fn    db '0: its register BAR now has 00000001 as its upper half', 13, 10, '$'
t_none  db 'BARHI: no xHCI with a 64-bit register BAR on bus 0', 13, 10, '$'
