; apmcall.asm - APMCALL.COM, a program that makes the APM BIOS calls the DOS
; driver acts on, for the readings of tests/dos-host/apmrun.py (design record
; 0002, section 4.15).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; APMCALL I  the installation check, INT 15h AX=5300h, BX=0000h
; APMCALL C  the real-mode interface connected, AX=5301h, BX=0000h
; APMCALL S  a suspend, AX=5307h, BX=0001h (all devices), CX=0002h
; APMCALL B  a standby, the same with CX=0001h
; APMCALL O  the same with BX=0100h (one device, the display), CX=0002h: no
;            system suspend, which the driver passes on
; APMCALL L  APMFAKE.SYS asked (AX=53F0h, BL=1) to make a suspend's loss at the
;            next suspend, then a suspend as S
; APMCALL R  APMFAKE.SYS asked (AX=53F0h, BL=2) to answer the next Get PM Event
;            with a normal resume, then Get PM Event, AX=530Bh
; APMCALL E  Get PM Event, AX=530Bh
; APMCALL Z  as an APM driver does it: APMFAKE.SYS asked for a resume event (BL=2),
;            a suspend as S, then Get PM Event at once; the event's answer printed
; APMCALL D  two suspends as S, the second at once after the first returns, while
;            the driver's start after the first may still be made; the second's
;            answer printed
; APMCALL P  APMFAKE.SYS asked (AX=53F0h, BL=0Dh) to make a suspend's loss at the
;            next suspend, with each OHCI, EHCI and xHCI reset by its registers
;            and the time stamp counter written zero, then a suspend as S
; APMCALL Tn APMFAKE.SYS asked (AX=53F0h, BL=10h, CX=n) to make a suspend from
;            the timer n ticks later (n decimal, one to four digits, 1 to 9999;
;            anything else prints the usage and arms nothing); returns at once
; APMCALL Q  APMFAKE.SYS's counts (AX=53F1h), printed as
;            APM Q BX=bbbb CX=cccc DX=dddd SI=ssss DI=iiii
; Each call is made with interrupts enabled (STI), and each prints, after it,
;   APM x CF=c AX=aaaa BX=bbbb CX=cccc IF=i
; IF the interrupt flag as the call returned it; and then APM END.
;
; Build: nasm -f bin -o APMCALL.COM apmcall.asm

        bits 16
        org 100h

start:  mov si, 81h
.sk:    lodsb
        cmp al, ' '
        je .sk
        and al, 0DFh
        mov [verb], al
        cmp al, 'I'
        je inst
        cmp al, 'C'
        je conn
        cmp al, 'S'
        je susp
        cmp al, 'B'
        je stby
        cmp al, 'O'
        je onedev
        cmp al, 'L'
        je loss
        cmp al, 'R'
        je resev
        cmp al, 'E'
        je event
        cmp al, 'Z'
        je both
        cmp al, 'D'
        je twice
        cmp al, 'P'
        je power
        cmp al, 'T'
        je timed
        cmp al, 'Q'
        je query
        mov dx, musage
        mov ah, 09h
        int 21h
        jmp quit

inst:   mov ax, 5300h
        xor bx, bx
        jmp call15
conn:   mov ax, 5301h
        xor bx, bx
        jmp call15
susp:   mov cx, 2
        jmp setps
stby:   mov cx, 1
setps:  mov ax, 5307h
        mov bx, 1
        jmp call15
onedev: mov ax, 5307h
        mov bx, 0100h
        mov cx, 2
        jmp call15
loss:   mov ax, 53F0h
        mov bl, 1
        int 15h
        jmp susp
power:  mov ax, 53F0h
        mov bl, 0Dh
        int 15h
        jmp susp
timed:  xor cx, cx                      ; the ticks, decimal, after the verb
        xor bx, bx                      ; the digits read
.d:     lodsb
        cmp al, '0'
        jb .end
        cmp al, '9'
        ja .end
        inc bx
        cmp bx, 4
        ja .bad                         ; more than four digits
        sub al, '0'
        cbw
        xchg ax, cx
        mov dx, 10
        mul dx
        add cx, ax
        jmp .d
.end:   cmp al, 13                      ; the command tail ends, or a space
        je .ok
        cmp al, ' '
        jne .bad
.ok:    test bx, bx
        jz .bad
        jcxz .bad                       ; 1 to 9999 only
        mov ax, 53F0h
        mov bl, 10h
        jmp call15
.bad:   mov dx, musage
        mov ah, 09h
        int 21h
        jmp quit
query:  mov ax, 53F1h
        int 15h
        mov [r_bx], bx
        mov [r_cx], cx
        push di
        push si
        push dx
        mov ax, [r_bx]
        mov di, q_bx
        call hex4
        mov ax, [r_cx]
        mov di, q_cx
        call hex4
        pop ax
        mov di, q_dx
        call hex4
        pop ax
        mov di, q_si
        call hex4
        pop ax
        mov di, q_di
        call hex4
        mov dx, mq
        mov ah, 09h
        int 21h
        jmp quit
resev:  mov ax, 53F0h
        mov bl, 2
        int 15h
        jmp event
twice:  mov ax, 5307h
        mov bx, 1
        mov cx, 2
        sti
        int 15h
        jmp susp
both:   mov ax, 53F0h
        mov bl, 2
        int 15h
        mov ax, 5307h
        mov bx, 1
        mov cx, 2
        int 15h
event:  mov ax, 530Bh
        xor bx, bx
        xor cx, cx
call15: sti
        int 15h
        pushf
        mov [r_ax], ax
        mov [r_bx], bx
        mov [r_cx], cx
        pop ax
        mov dl, ah
        shr dl, 1                       ; IF, bit 9
        and dl, 1
        add dl, '0'
        mov [m_if], dl
        and al, 1
        add al, '0'
        mov [m_cf], al
        mov al, [verb]
        mov [m_verb], al
        mov ax, [r_ax]
        mov di, m_ax
        call hex4
        mov ax, [r_bx]
        mov di, m_bx
        call hex4
        mov ax, [r_cx]
        mov di, m_cx
        call hex4
        mov dx, mres
        mov ah, 09h
        int 21h
quit:   mov dx, mend
        mov ah, 09h
        int 21h
        mov ax, 4C00h
        int 21h

; AX in four hexadecimal digits at DS:DI
hex4:   mov cx, 4
.l:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov [di], al
        inc di
        pop ax
        loop .l
        ret

verb    db 0
r_ax    dw 0
r_bx    dw 0
r_cx    dw 0
mres    db 'APM '
m_verb  db '?'
        db ' CF='
m_cf    db '?'
        db ' AX='
m_ax    db '0000'
        db ' BX='
m_bx    db '0000'
        db ' CX='
m_cx    db '0000'
        db ' IF='
m_if    db '?', 13, 10, '$'
mq      db 'APM Q BX='
q_bx    db '0000'
        db ' CX='
q_cx    db '0000'
        db ' DX='
q_dx    db '0000'
        db ' SI='
q_si    db '0000'
        db ' DI='
q_di    db '0000', 13, 10, '$'
mend    db 'APM END', 13, 10, '$'
musage  db 'APMCALL I|C|S|B|O|L|R|E|Z|D|P|Tn|Q', 13, 10, '$'
