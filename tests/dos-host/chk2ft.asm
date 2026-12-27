; chk2ft.asm - CHK2FT.COM: the driver's check of INT 2Fh (src/dos/rdcu2f.inc, the same
; lines, included here) called as int08 calls it, each case's vector, interrupt flag and
; count compared with what is expected (design record 0007, section 3.1; roadmap questions
; 372 and 373). Run in a guest by tests/dos-host/toolmore.py, --mode chk2ft.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; INT 2Fh's vector is written by each case and put back after it, interrupts off from
; before the case until then, but for the cases that need them on, whose vector is one that
; passes every call on. No call through INT 2Fh may be made by the check: a case's vector
; counts the calls that reach it.
;
; Build: nasm -f bin -I src/dos/ -o CHK2FT.COM chk2ft.asm

        bits 16
        cpu 386
        org 100h

        jmp start
ho_on   db 0
st_irq0 dd 0
old2f   dd 0
real2f  dd 0
calls   dw 0
checks  dw 0
fails   dw 0
ifseen  dw 0

rdcu_int2f:                             ; in the driver's place
other:  inc word [cs:calls]             ; another program's
        jmp far [cs:real2f]
mine:   inc word [cs:calls]             ; the vector the driver found
        jmp far [cs:real2f]

%include "rdcu2f.inc"

; CASE flag (0 off, 1 on), count, vector, expected vector: run, and checked
%macro CASE 5
        mov dword [st_irq0], %2
        mov dword [chk2f_last], %3
        cli
        call setv
        dw %4
%if %1
        sti
%endif
        mov si, 1111h
        mov di, 2222h
        call chk2f
        pushf
        cli
        pop word [ifseen]
        mov bx, %5
        mov cx, %1
        call verdict
%endmacro

start:  mov ax, 352Fh
        int 21h
        mov [real2f], bx
        mov [real2f+2], es
        push cs
        pop es
        mov word [old2f], mine
        mov [old2f+2], cs
        ; not due: nothing done, the flag as it was
        CASE 0, 63, 0, mine, mine
        CASE 1, 63, 0, mine, mine
        ; due: the vector the driver found hooked again, the flag as it was
        CASE 0, 64, 0, mine, rdcu_int2f
        CASE 1, 64, 0, mine, rdcu_int2f
        ; due: another program's vector left alone
        CASE 0, 64, 0, other, other
        CASE 1, 64, 0, other, other
        ; due: the driver's own
        CASE 0, 64, 0, rdcu_int2f, rdcu_int2f
        CASE 1, 64, 0, rdcu_int2f, rdcu_int2f
        ; the count's low word the same after 65,536 ticks, and after a multiple
        CASE 0, 65536, 0, mine, rdcu_int2f
        CASE 0, 655360 + 5, 5, mine, rdcu_int2f
        CASE 0, 65536 + 63, 0, mine, rdcu_int2f
        ; the 32-bit count's own wrap
        CASE 0, 10h, 0FFFFFFF0h, mine, mine
        CASE 0, 30h, 0FFFFFFF0h, mine, rdcu_int2f
        ; Windows has the controllers
        mov byte [ho_on], 1
        CASE 0, 64, 0, mine, mine
        mov byte [ho_on], 0
        ; a vector with the same offset and another segment is another's
        mov ax, cs
        dec ax
        mov [old2f+2], ax
        CASE 0, 64, 0, mine, mine
        mov [old2f+2], cs
        call restore
        sti
        ; the report
        mov ax, [checks]
        call num
        mov dx, m1
        mov ah, 9
        int 21h
        mov ax, [fails]
        call num
        mov dx, m2
        mov ah, 9
        int 21h
        mov ax, [fails]
        mov ah, 4Ch
        int 21h

setv:   pop bx                          ; the vector's offset after the call
        mov ax, [bx]
        add bx, 2
        push bx
        push ds
        xor bx, bx
        mov ds, bx
        mov [2Fh*4], ax
        mov [2Fh*4+2], cs
        pop ds
        mov word [calls], 0
        ret

restore:
        push ds
        push eax
        mov eax, [real2f]
        xor bx, bx
        mov ds, bx
        mov [2Fh*4], eax
        pop eax
        pop ds
        ret

; BX the offset expected, CX the flag expected; the vector, its segment, the interrupt
; flag, the registers and the calls made each one check
verdict:
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [2Fh*4]
        mov dx, [2Fh*4+2]
        pop ds
        cmp ax, bx
        call chk
        mov ax, cs
        cmp ax, dx
        call chk
        mov ax, [ifseen]
        shr ax, 9
        and ax, 1
        cmp ax, cx
        call chk
        cmp si, 1111h
        call chk
        cmp di, 2222h
        call chk
        cmp word [calls], 0
        call chk
        call restore
        ret

chk:    pushf
        inc word [checks]
        popf
        je .x
        inc word [fails]
.x:     ret

num:    mov bx, 10                      ; AX in decimal
        xor cx, cx
.l:     xor dx, dx
        div bx
        push dx
        inc cx
        test ax, ax
        jnz .l
.p:     pop dx
        add dl, '0'
        mov ah, 2
        int 21h
        loop .p
        ret
m1      db ' checks, $'
m2      db ' failures', 13, 10, '$'
