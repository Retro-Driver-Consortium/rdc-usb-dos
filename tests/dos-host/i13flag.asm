; i13flag.asm - I13FLAG.COM: the flags INT 13h comes back with (design record 0013, section
; 3.2), read by a program over IRET13.SYS (iret13.asm) and over the BIOS's own calls. Run in
; a guest by tests/dos-host/i13run.py.
;
; For each of IRET13.SYS's two ways back, each of eight sets of result flags, OF clear and
; set, and the caller's IF and DF clear and set: AX, the arithmetic flags and the caller's IF
; and DF after the call. With TF set at the call: the trap after the instruction that follows
; the INT (or after the INT itself), so that TF came back. Then the BIOS's own functions 01h,
; 15h and 02h (one sector of the first hard disk) with IF set and clear.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build: nasm -f bin -o I13FLAG.COM i13flag.asm

        bits 16
        cpu 386
        org 100h

ARITH   equ 08D5h

        jmp start
checks  dw 0
fails   dw 0
iflost  dw 0                            ; IF set at the call, clear after it
ifgot   dw 0                            ; IF clear at the call, set after it
dfbad   dw 0
arbad   dw 0
axbad   dw 0
traps   dw 0
wantar  dw 0
wantax  dw 0
callfl  dw 0
gotfl   dw 0
gotax   dw 0
old1    dd 0
resset  db 00h, 01h, 40h, 41h, 80h, 14h, 0D5h, 0D4h
way     db 0
ofbit   db 0

; AX, BX, CX, DX, ES as the call wants them, [callfl] the flags at it; the result in gotfl, gotax
do13:   push word [callfl]
        popf
        int 13h
        pushf
        cld
        pop word [cs:gotfl]
        mov [cs:gotax], ax
        sti
        ret

; each of IF, DF and the arithmetic flags one check; wantar 0FFFFh: only CF, clear
judge:  mov ax, [gotfl]
        mov bx, [callfl]
        mov cx, ax
        xor cx, bx
        inc word [checks]
        test cx, 0200h
        jz .df
        inc word [fails]
        test bx, 0200h
        jz .got
        inc word [iflost]
        jmp .df
.got:   inc word [ifgot]
.df:    inc word [checks]
        test cx, 0400h
        jz .ar
        inc word [fails]
        inc word [dfbad]
.ar:    inc word [checks]
        cmp word [wantar], 0FFFFh
        jne .all
        test ax, 1
        jz .x
        jmp .arb
.all:   and ax, ARITH
        cmp ax, [wantar]
        je .ax
.arb:   inc word [fails]
        inc word [arbad]
.ax:    cmp word [wantar], 0FFFFh
        je .x
        inc word [checks]
        cmp word [gotax], 00A5h
        je .x
        inc word [fails]
        inc word [axbad]
.x:     ret

start:  mov byte [way], 0EEh
.way:   xor si, si
.set:   mov byte [ofbit], 0
.of:    xor di, di                      ; bit 0 IF, bit 1 DF of the caller
.fl:    mov ax, 2
        test di, 1
        jz .f1
        or ax, 0200h
.f1:    test di, 2
        jz .f2
        or ax, 0400h
.f2:    test di, 4                      ; the caller's own arithmetic flags, which must not stay
        jz .f3
        or ax, ARITH
.f3:    mov [callfl], ax
        xor ah, ah
        mov al, [resset+si]
        cmp byte [ofbit], 0
        je .f4
        or ah, 08h
.f4:    mov [wantar], ax
        mov ah, [way]
        mov al, [resset+si]
        mov bl, [ofbit]
        push si
        push di
        call do13
        pop di
        pop si
        call judge
        inc di
        cmp di, 8
        jb .fl
        inc byte [ofbit]
        cmp byte [ofbit], 2
        jb .of
        inc si
        cmp si, 8
        jb .set
        dec byte [way]
        cmp byte [way], 0EDh
        je .way

        ; TF: set at the call, the trap taken after it
        mov ax, 3501h
        int 21h
        mov [old1], bx
        mov [old1+2], es
        mov dx, int1
        mov ax, 2501h
        int 21h
        mov word [traps], 0
        mov ax, 0EE00h
        xor bx, bx
        push word 0302h                 ; TF and IF
        popf                            ; TF takes effect after the INT, which clears it
        int 13h
trap0:  nop
trap1:  nop
        pushf
        pop ax
        and ax, 0FEFFh
        push ax
        popf
        push ds
        lds dx, [old1]
        mov ax, 2501h
        int 21h
        pop ds
        inc word [checks]
        cmp word [traps], 0
        jne .tok
        inc word [fails]
.tok:
        ; the BIOS's own calls
        push cs
        pop es
        mov si, bios
.bios:  mov word [wantar], 0FFFFh
        mov word [callfl], 0202h
        call .one
        mov word [callfl], 0002h
        call .one
        add si, 2
        cmp si, bios_end
        jb .bios
        jmp report
.one:   mov ax, [si]
        mov cx, 1
        mov dx, 0080h
        mov bx, buf
        push si
        call do13
        pop si
        jmp judge
bios    dw 0100h, 1500h, 0201h
bios_end:

; the trap: counted where it is at one of the two instructions after the INT; TF cleared
int1:   push bp
        mov bp, sp
        push ax
        mov ax, [bp+2]
        push bx
        mov bx, cs
        cmp [bp+4], bx
        pop bx
        jne .no
        cmp ax, trap0
        je .yes
        cmp ax, trap1
        jne .no
.yes:   inc word [cs:traps]
        and word [bp+6], 0FEFFh
.no:    pop ax
        pop bp
        iret

report: mov si, lines
.l:     mov bx, [si]
        test bx, bx
        jz .end
        mov ax, [bx]
        call num
        mov dx, [si+2]
        mov ah, 9
        int 21h
        add si, 4
        jmp .l
.end:   mov ax, 4C00h
        cmp word [fails], 0
        je .q
        inc al
.q:     int 21h

num:    push si
        mov bx, 10                      ; AX in decimal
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
        pop si
        ret
lines   dw checks, m1, fails, m2, iflost, m3, ifgot, m4, dfbad, m5, arbad, m6, axbad, m7, traps, m8, 0
m1      db ' checks, $'
m2      db ' failures', 13, 10, '$'
m3      db ' IF lost, $'
m4      db ' IF gained, $'
m5      db ' DF, $'
m6      db ' result flags, $'
m7      db ' AX, $'
m8      db ' traps after the call', 13, 10, '$'
buf:
