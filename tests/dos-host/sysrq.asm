; sysrq.asm - SYSR.COM, a program for the SysRq reading of
; tests/dos-host/readrun.py (design record 0003, section 3.1).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; SYSR n    hooks INT 15h and INT 05h for n seconds and counts: INT 15h function
;           4Fh (the BIOS's keyboard intercept) with AL 54h (SysRq's make) and
;           with AL D4h (its break), function 85h (system request key) with AL
;           00h (pressed) and 01h (released), and the calls of INT 05h (Print
;           Screen); every call is passed on as it came. Then it gives the two
;           vectors back, empties the BIOS's keyboard buffer and prints:
;             SYSR 4F54=hhhh 4FD4=hhhh 8500=hhhh 8501=hhhh INT5=hhhh
;             SYSR END
; The seconds are counted on the BIOS's tick count, 18 ticks a second.
;
; Build: nasm -f bin -o SYSR.COM sysrq.asm

        bits 16
        org 100h

start:  mov si, 81h
.sp:    lodsb
        cmp al, ' '
        je .sp
        xor bx, bx
.dg:    sub al, '0'
        cmp al, 9
        ja .dn
        xor ah, ah
        xchg ax, bx
        mov dx, 10
        mul dx
        add bx, ax
        lodsb
        jmp .dg
.dn:    mov ax, 18
        mul bx
        mov [ticks], ax
        mov ax, 3515h
        int 21h
        mov [old15], bx
        mov [old15+2], es
        mov ax, 3505h
        int 21h
        mov [old5], bx
        mov [old5+2], es
        mov dx, int15
        mov ax, 2515h
        int 21h
        mov dx, int5
        mov ax, 2505h
        int 21h
        call now
        mov [t0], ax
.w:     sti
        hlt
        call now
        sub ax, [t0]
        cmp ax, [ticks]
        jb .w
        push ds
        lds dx, [old15]
        mov ax, 2515h
        int 21h
        pop ds
        push ds
        lds dx, [old5]
        mov ax, 2505h
        int 21h
        pop ds
        mov dx, t_head
        call print
        mov si, counts
        mov di, names
        mov cx, 5
.p:     push cx
        mov dx, di
        call print
        lodsw
        call hex16
        add di, 7
        pop cx
        loop .p
        mov dx, crlf
        call print
.e:     mov ah, 1
        int 16h
        jz .x
        xor ah, ah
        int 16h
        jmp .e
.x:     mov dx, t_end
        call print
        mov ax, 4C00h
        int 21h

int15:  cmp ah, 4Fh
        jne .s
        cmp al, 54h
        jne .b
        inc word [cs:c4f54]
.b:     cmp al, 0D4h
        jne .c
        inc word [cs:c4fd4]
        jmp .c
.s:     cmp ah, 85h
        jne .c
        cmp al, 0
        jne .r
        inc word [cs:c8500]
.r:     cmp al, 1
        jne .c
        inc word [cs:c8501]
.c:     jmp far [cs:old15]

int5:   inc word [cs:c5]
        jmp far [cs:old5]

now:    push es
        xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        pop es
        ret

print:  mov ah, 9
        int 21h
        ret

hex16:  mov cx, 4
.l:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     mov dl, al
        mov ah, 2
        int 21h
        pop ax
        loop .l
        ret

ticks   dw 0
t0      dw 0
old15   dw 0, 0
old5    dw 0, 0
counts:
c4f54   dw 0
c4fd4   dw 0
c8500   dw 0
c8501   dw 0
c5      dw 0
names   db ' 4F54=$'
        db ' 4FD4=$'
        db ' 8500=$'
        db ' 8501=$'
        db ' INT5=$'
t_head  db 'SYSR$'
t_end   db 'SYSR END', 13, 10, '$'
crlf    db 13, 10, '$'
