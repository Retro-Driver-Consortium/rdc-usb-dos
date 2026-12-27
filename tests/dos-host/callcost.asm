; callcost.asm - CALLCOST.COM: the time stamp counter over one INT 28h, for the readings of
; tests/dos-host/edgerun.py (design record 0018, section 9, P3). The driver answers each
; with one poll, so one entry of the image and back; without the driver it is the control.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   CALLCOST        4,096 calls, interrupts off from the first reading of the counter to the
;                   last; printed, in hex: the least, the sum (64 bits), and the counts of
;                   calls by the power of two of their ticks. "CALLCOST: done" last.
;
; Build: nasm -f bin -o CALLCOST.COM callcost.asm

        bits 16
        cpu 586
        org 100h

        cld
        mov cx, 4096
.l:     push cx
        sti
        nop
        cli
        rdtsc
        mov [t0], eax
        int 28h
        cli
        rdtsc
        sti
        sub eax, [t0]
        add [sum], eax
        adc dword [sum+4], 0
        cmp eax, [least]
        jae .nl
        mov [least], eax
.nl:    bsr ebx, eax
        shl bx, 2
        inc dword [hist+bx]
        pop cx
        loop .l
        mov si, s_l
        call puts
        mov eax, [least]
        call hex8
        mov si, s_s
        call puts
        mov eax, [sum+4]
        call hex8
        mov eax, [sum]
        call hex8
        mov si, s_h
        call puts
        mov di, hist
        mov cx, 32
.h:     mov eax, [di]
        call hex4
        call sp1
        add di, 4
        loop .h
        call crlf
        mov si, s_done
        call puts
        mov ax, 4C00h
        int 21h

%include "edgelib.inc"

s_l     db 'LEAST ', 0
s_s     db 13, 10, 'SUM ', 0
s_h     db 13, 10, 'HIST ', 0
s_done  db 'CALLCOST: done', 13, 10, 0
        align 4
t0      dd 0
least   dd 0FFFFFFFFh
sum     dd 0, 0
hist    times 32 dd 0
