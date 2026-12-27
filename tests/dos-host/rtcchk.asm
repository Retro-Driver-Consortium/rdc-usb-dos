; rtcchk.asm - RTCCHK.COM, a program that uses the BIOS's real-time clock
; services, for the readings of tests/dos-host/irqbase.py with the driver's
; faster poll on the RTC's periodic interrupt (design record 0004, stage 2).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; It prints one line:
;   RTC=hhmmss C=c W86=tttt C=c W83=tttt F=ff ALM=tttt C=c
; RTC   the clock's time by INT 1Ah function 02h, BCD, and the carry flag
; W86   the BIOS ticks (40:6Ch) that passed over INT 15h function 86h, a wait
;       of 2,000,000 us (36 or 37 ticks), and the carry flag it returned
; W83   the BIOS ticks from INT 15h function 8300h, an event wait of
;       1,000,000 us, until bit 7 of the flag byte was set (18 or 19 ticks),
;       or FFFF when it was not set within 91 ticks; F the flag byte
; ALM   the BIOS ticks from INT 1Ah function 06h, an alarm set 3 s ahead of
;       the clock's time, until the BIOS called INT 4Ah (36 to 73 ticks, the
;       clock's second not being known closer), or FFFF when it did not
;       within 146 ticks; the carry flag function 06h returned. The alarm
;       is reset by function 07h.
;
; Build: nasm -f bin -o RTCCHK.COM rtcchk.asm

        bits 16
        org 100h

start:  mov si, s_rtc
        call puts
        mov ah, 02h
        int 1Ah
        pushf
        mov al, ch
        call hex2
        mov al, cl
        call hex2
        mov al, dh
        call hex2
        popf
        call carry

        mov si, s_w86
        call puts
        call ticks
        mov [t0], ax
        mov ah, 86h
        mov cx, 001Eh
        mov dx, 8480h
        int 15h
        pushf
        call ticks
        sub ax, [t0]
        call hex4
        popf
        call carry

        mov si, s_w83
        call puts
        mov byte [flag], 0
        call ticks
        mov [t0], ax
        push ds
        pop es
        mov bx, flag
        mov ax, 8300h
        mov cx, 000Fh
        mov dx, 4240h
        int 15h
.w:     test byte [flag], 80h
        jnz .set
        call ticks
        sub ax, [t0]
        cmp ax, 91
        jb .w
        mov ax, 0FFFFh
        jmp .out
.set:   call ticks
        sub ax, [t0]
.out:   call hex4
        mov si, s_f
        call puts
        mov al, [flag]
        call hex2

        mov si, s_alm
        call puts
        mov ax, 354Ah
        int 21h
        mov [old4a], bx
        mov [old4a+2], es
        mov ax, 254Ah
        mov dx, int4a
        int 21h
        mov ah, 02h
        int 1Ah
        mov al, dh                      ; the seconds, BCD, and 3
        add al, 3
        daa
        cmp al, 60h
        jb .sec
        sub al, 60h
        das
        mov dh, al
        mov al, cl
        add al, 1
        daa
        cmp al, 60h
        jb .min
        xor al, al
        mov cl, al
        mov al, ch
        add al, 1
        daa
        cmp al, 24h
        jb .hr
        xor al, al
.hr:    mov ch, al
        jmp .go
.min:   mov cl, al
        jmp .go
.sec:   mov dh, al
.go:    call ticks
        mov [t0], ax
        mov ah, 06h
        int 1Ah
        pushf
.aw:    cmp byte [aflag], 0
        jne .aset
        call ticks
        sub ax, [t0]
        cmp ax, 146
        jb .aw
        mov ax, 0FFFFh
        jmp .aout
.aset:  call ticks
        sub ax, [t0]
.aout:  call hex4
        popf
        call carry
        mov ah, 07h
        int 1Ah
        push ds
        lds dx, [old4a]
        mov ax, 254Ah
        int 21h
        pop ds
        mov si, s_nl
        call puts
        mov ax, 4C00h
        int 21h

int4a:  mov byte [cs:aflag], 1
        iret

ticks:  push es
        mov ax, 40h
        mov es, ax
        mov ax, [es:6Ch]
        pop es
        ret

carry:  pushf
        mov si, s_c
        call puts
        popf
        mov al, '0'
        adc al, 0
        mov dl, al
        mov ah, 2
        int 21h
        ret

puts:   lodsb
        test al, al
        jz .x
        mov dl, al
        mov ah, 2
        int 21h
        jmp puts
.x:     ret

hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        mov ah, 2
        int 21h
        ret

t0      dw 0
flag    db 0
aflag   db 0
old4a   dd 0
s_alm   db ' ALM=', 0
s_rtc   db 'RTC=', 0
s_w86   db ' W86=', 0
s_w83   db ' W83=', 0
s_c     db ' C=', 0
s_f     db ' F=', 0
s_nl    db 13, 10, 0
