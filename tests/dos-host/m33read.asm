; m33read.asm - MREAD.COM, a reader of the DOS mouse interface for the readings
; of tests/dos-host/hostrun.py --part 7 (design record 0003, section 6).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; MREAD R   INT 33h function 00h (reset) first, its AX and BX printed
; MREAD     INT 33h function 03h (buttons in BX, position in CX, DX) and
;           function 0Bh (motion counters in CX, DX), printed as one line:
;           M33 B=hhhh X=hhhh Y=hhhh MX=hhhh MY=hhhh
; MREAD L   INT 33h functions 07h and 08h first: the horizontal limits set
;           to 100 and 299, the vertical to 50 and 149
; MREAD W   INT 33h function 11h first (the wheel call of CuteMouse's
;           interface), its AX and CX printed: M33 WHEEL AX=hhhh CX=hhhh;
;           a provider with the call answers AX 574Dh and from then on gives
;           the wheel's count in BH of function 03h, the high byte of B=
; MREAD P   INT 33h functions 05h and 06h first for the left button (the
;           presses and the releases since the last such call), printed:
;           M33 PRESS=hhhh RELEASE=hhhh
; MREAD Q   the same for the right button, printed:
;           M33 RPRESS=hhhh RRELEASE=hhhh
; An F after the letter, or alone (MREAD RF, MREAD F): the lines are added to
;           the file C:\RDCU\M33.TXT and not printed, for a reading where the
;           screen is not kept (the program started from Windows)
; Where the INT 33h vector is zero: M33 NONE.
;
; Build: nasm -f bin -o MREAD.COM m33read.asm

        bits 16
        org 100h

start:  xor ax, ax
        mov es, ax
        mov ax, [es:33h*4]
        or ax, [es:33h*4+2]
        jnz .have
        mov dx, none
        jmp .say
.have:  mov si, 81h
.f:     lodsb
        cmp al, 13
        je .nf
        and al, 0DFh
        cmp al, 'F'
        jne .f
        mov ax, 3D01h
        mov dx, fname
        int 21h
        jnc .seek
        mov ah, 3Ch
        xor cx, cx
        mov dx, fname
        int 21h
        jc .nf
        jmp .got
.seek:  mov bx, ax
        push ax
        mov ax, 4202h
        xor cx, cx
        xor dx, dx
        int 21h
        pop ax
.got:   mov [outh], ax
.nf:    mov si, 81h
.arg:   lodsb
        cmp al, ' '
        je .arg
        and al, 0DFh
        cmp al, 'L'
        jne .nl
        mov ax, 7
        mov cx, 100
        mov dx, 299
        int 33h
        mov ax, 8
        mov cx, 50
        mov dx, 149
        int 33h
        jmp .read
.nl:    cmp al, 'W'
        jne .nw
        mov ax, 11h
        int 33h
        push cx
        push ax
        mov dx, t_wheel
        call print
        pop ax
        call hex16
        mov dx, t_cx
        call print
        pop ax
        call hex16
        mov dx, crlf
        call print
        jmp .read
.nw:    cmp al, 'P'
        jne .np
        mov ax, 5                       ; the left button's presses since the last call
        xor bx, bx
        int 33h
        push bx
        mov ax, 6                       ; and its releases
        xor bx, bx
        int 33h
        push bx
        mov dx, t_press
        call print
        pop dx
        pop ax
        push dx
        call hex16
        mov dx, t_rel
        call print
        pop ax
        call hex16
        mov dx, crlf
        call print
        jmp .read
.np:    cmp al, 'Q'
        jne .nq
        mov ax, 5                       ; the right button's presses since the last call
        mov bx, 1
        int 33h
        push bx
        mov ax, 6                       ; and its releases
        mov bx, 1
        int 33h
        push bx
        mov dx, t_rpress
        call print
        pop dx
        pop ax
        push dx
        call hex16
        mov dx, t_rrel
        call print
        pop ax
        call hex16
        mov dx, crlf
        call print
        jmp .read
.nq:    cmp al, 'R'
        jne .read
        xor ax, ax
        int 33h
        push bx
        push ax
        mov dx, t_reset
        call print
        pop ax
        call hex16
        mov dx, t_bx
        call print
        pop ax
        call hex16
        mov dx, crlf
        call print
.read:  mov ax, 3
        int 33h
        push dx
        push cx
        push bx
        mov dx, t_b
        call print
        pop ax
        call hex16
        mov dx, t_x
        call print
        pop ax
        call hex16
        mov dx, t_y
        call print
        pop ax
        call hex16
        mov ax, 0Bh
        int 33h
        push dx
        push cx
        mov dx, t_mx
        call print
        pop ax
        call hex16
        mov dx, t_my
        call print
        pop ax
        call hex16
        mov dx, crlf
.say:   call print
        mov ax, 4C00h
        int 21h

; DS:DX: text ending in '$', written to the output handle
print:  mov si, dx
        xor cx, cx
.n:     cmp byte [si], '$'
        je .w
        inc si
        inc cx
        jmp .n
.w:     mov bx, [outh]
        mov ah, 40h
        int 21h
        ret

hex16:  mov di, hexbuf
        mov cx, 4
.l:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     mov [di], al
        inc di
        pop ax
        loop .l
        mov dx, hexbuf
        jmp print

outh    dw 1
hexbuf  db '0000$'
fname   db 'C:\RDCU\M33.TXT', 0

none    db 'M33 NONE', 13, 10, '$'
t_reset db 'M33 RESET AX=$'
t_bx    db ' BX=$'
t_wheel db 'M33 WHEEL AX=$'
t_cx    db ' CX=$'
t_press db 'M33 PRESS=$'
t_rel   db ' RELEASE=$'
t_rpress db 'M33 RPRESS=$'
t_rrel  db ' RRELEASE=$'
t_b     db 'M33 B=$'
t_x     db ' X=$'
t_y     db ' Y=$'
t_mx    db ' MX=$'
t_my    db ' MY=$'
crlf    db 13, 10, '$'
