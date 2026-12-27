; c2test.asm - C2T.COM, the INT 15h C2h checks of design record 0003, section 6.8,
; for tests/dos-host/readrun.py --scenario c2fix. Each line it writes goes to the
; screen and to port E9h.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; C2T X   its handler given (C207h), the device enabled (C200h BH 1) and
;         disabled (BH 0), then C200h with BH 2, which must be refused and
;         change nothing; "C2T WAIT", about 4 s in which the mouse is moved;
;         then the handler's calls counted:
;           C2T X e=AH,c d=AH,c b=AH,c n=calls
; C2T N   (FAILBIOS.SYS C below the driver: the BIOS fails the calls slowly)
;         its handler given, which itself calls C204h at each call; the device
;         enabled; "C2T WAIT", then for about 5 s, while the mouse moves,
;         C203h with BH 0 to 3 in turn and C206h BH 0 after each, CL compared
;         with the resolution set:
;           C2T N e=AH,c n=calls loops=L bad=failed calls and wrong CL
; C2T S   (FAILBIOS.SYS below the driver) the rate 80 (C202h BH 4), the
;         resolution 3 (C203h BH 3) and scaling 2:1 (C206h BH 2) set while the
;         BIOS answers; then FAILBIOS made to fail the calls (INT 15h FDC2h),
;         the handler given, the device enabled; "C2T WAIT", about 3 s in which
;         the left button is held; then the status:
;           C2T S r=AH,c s=AH,c k=AH,c e=AH,c st=AH,c BL CL DL
;         and FAILBIOS's mode put back
; C2T E   C200h BH 1 alone:  C2T E AH,c
; C2T K   the BIOS's shift flags: C2T K 0417 0418 0496 (their bytes)
; C2T M n (FAILBIOS.SYS below the driver) its mode set to the digit n (INT 15h FDC2h)
;           C2T M before=BL
; C2T Q   the pointing device's status (C206h BH 0): C2T Q st=AH,c BL CL DL
; C2T I   the PICs' masks: C2T I 21=mask A1=mask
; C2T W   the DOS driver's interface (design record 0006, change M9): its id found
;         by the installation answer, then function 03h with BL 0 (an end with no
;         start), 4 (a start), 4 (a start within the mode) and 0 (the end):
;           C2T W id=ID a=AX b=AX c=AX d=AX  (1 refused, 0 done)
; C2T P   each USB controller on PCI bus 0 (class 0C03h), by configuration
;         mechanism #1 (design record 0002, section 4.13):
;           C2T P 00:DD.FF CCPI CMND   (class and interface, command register)
;
; Build: nasm -f bin -o C2T.COM c2test.asm

        bits 16
        org 100h

start:  mov si, 81h
.a:     lodsb
        cmp al, 13
        je usage
        cmp al, ' '
        je .a
        and al, 0DFh
        cmp al, 'X'
        je cmd_x
        cmp al, 'N'
        je cmd_n
        cmp al, 'S'
        je cmd_s
        cmp al, 'E'
        je cmd_e
        cmp al, 'K'
        je cmd_k
        cmp al, 'P'
        je cmd_p
        cmp al, 'M'
        je cmd_m
        cmp al, 'Q'
        je cmd_q
        cmp al, 'I'
        je cmd_i
        cmp al, 'W'
        je cmd_w
usage:  mov si, m_use
        call puts
        jmp done

; -- output: to the screen by DOS and to port E9h ------------------------------
putc:   push ax
        push dx
        out 0E9h, al
        mov dl, al
        mov ah, 02h
        int 21h
        pop dx
        pop ax
        ret
puts:   lodsb                           ; SI a string ending in 0
        test al, al
        jz .x
        call putc
        jmp puts
.x:     ret
hex4:   push ax                         ; AX as four digits
        mov al, ah
        call hex2
        pop ax
hex2:   push ax                         ; AL as two digits
        shr al, 4
        call nib
        pop ax
        push ax
        call nib
        pop ax
        ret
nib:    and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     jmp putc
sp_:    push ax
        mov al, ' '
        call putc
        pop ax
        ret
eol:    push ax
        mov al, 13
        call putc
        mov al, 10
        call putc
        pop ax
        ret
; AH and the carry flag of the last call (saved in r_ah, r_cf) as "AH,c"
res:    push ax
        mov al, [r_ah]
        call hex2
        mov al, ','
        call putc
        mov al, [r_cf]
        add al, '0'
        call putc
        pop ax
        ret
; INT 15h with AX, BX as set: AH and CF kept in r_ah, r_cf
i15:    int 15h
        mov [r_ah], ah
        mov byte [r_cf], 0
        jnc .x
        mov byte [r_cf], 1
.x:     ret

r_ah    db 0
r_cf    db 0
calls   dw 0
nest    db 0
t0      dw 0

; the handler given to the BIOS: counts, and with nest set calls C204h itself
hnd:    inc word [cs:calls]
        cmp byte [cs:nest], 0
        je .x
        pushf
        push ax
        push bx
        mov ax, 0C204h
        int 15h
        pop bx
        pop ax
        popf
.x:     retf

; wait AX timer ticks with interrupts enabled
wait_t: push ds
        push bx
        push cx
        mov cx, ax
        xor bx, bx
        mov ds, bx
        sti
        mov bx, [46Ch]
.w:     mov ax, [46Ch]
        sub ax, bx
        cmp ax, cx
        jb .w
        pop cx
        pop bx
        pop ds
        ret

sethnd: push es                         ; C207h with our handler
        push cs
        pop es
        mov bx, hnd
        mov ax, 0C207h
        call i15
        pop es
        ret
clrhnd: push es                         ; device disabled, handler forgotten
        mov ax, 0C200h
        xor bh, bh
        int 15h
        xor bx, bx
        mov es, bx
        mov ax, 0C207h
        int 15h
        pop es
        ret
enable: mov ax, 0C200h                  ; BH as given
        jmp i15
waitmsg:
        mov si, m_wait
        call puts
        ret

cmd_x:  call sethnd
        mov bh, 1
        call enable
        mov si, m_x
        call puts
        call res
        mov bh, 0
        call enable
        mov si, m_d
        call puts
        call res
        mov word [calls], 0
        mov bh, 2
        call enable
        mov si, m_b
        call puts
        call res
        call eol
        call waitmsg
        mov ax, 73
        call wait_t
        mov ax, [calls]
        push ax
        call clrhnd
        mov si, m_n
        call puts
        pop ax
        call hex4
        call eol
        jmp done

cmd_n:  mov byte [nest], 1
        call sethnd
        mov bh, 1
        call enable
        mov si, m_nn
        call puts
        call res
        call eol
        call waitmsg
        mov word [calls], 0
        xor di, di                      ; loops
        xor bp, bp                      ; bad
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [46Ch]
        pop ds
        mov [t0], ax
.l:     mov bx, di
        and bx, 3
        mov bh, bl
        mov ax, 0C203h
        int 15h
        jnc .r
        inc bp
.r:     mov ax, 0C206h
        xor bh, bh
        mov cl, 0FFh
        int 15h
        jc .bad
        mov bx, di
        and bl, 3
        cmp cl, bl
        je .ok
.bad:   inc bp
.ok:    inc di
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [46Ch]
        pop ds
        sub ax, [t0]
        cmp ax, 91
        jb .l
        mov byte [nest], 0
        push word [calls]
        call clrhnd
        mov si, m_n
        call puts
        pop ax
        call hex4
        mov si, m_loops
        call puts
        mov ax, di
        call hex4
        mov si, m_bad
        call puts
        mov ax, bp
        call hex4
        call eol
        jmp done

cmd_s:  mov ax, 0FDC2h                  ; FAILBIOS passing the calls on
        xor bl, bl
        int 15h
        mov [oldmode], bl
        mov ax, 0C202h
        mov bh, 4
        call i15
        mov si, m_r
        call puts
        call res
        mov ax, 0C203h
        mov bh, 3
        call i15
        mov si, m_s
        call puts
        call res
        mov ax, 0C206h
        mov bh, 2
        call i15
        mov si, m_k
        call puts
        call res
        mov ax, 0FDC2h                  ; now failing them
        mov bl, 1
        int 15h
        call sethnd
        mov bh, 1
        call enable
        mov si, m_e
        call puts
        call res
        call eol
        call waitmsg
        mov ax, 55
        call wait_t
        mov ax, 0C206h
        xor bh, bh
        xor bl, bl
        xor cx, cx
        xor dx, dx
        call i15
        push dx
        push cx
        push bx
        mov si, m_st
        call puts
        call res
        call sp_
        pop ax
        call hex2
        call sp_
        pop ax
        call hex2
        call sp_
        pop ax
        call hex2
        call eol
        call clrhnd
        mov ax, 0FDC2h
        mov bl, [oldmode]
        int 15h
        jmp done

cmd_e:  mov bh, 1
        call enable
        mov si, m_ee
        call puts
        call res
        call eol
        jmp done

cmd_k:  mov si, m_kk
        call puts
        push ds
        xor ax, ax
        mov ds, ax
        mov al, [417h]
        mov ah, [418h]
        mov bl, [496h]
        pop ds
        call hex2
        call sp_
        mov al, ah
        call hex2
        call sp_
        mov al, bl
        call hex2
        call eol

        jmp done

; C2T M n: FAILBIOS's mode
cmd_m:
.s:     lodsb
        cmp al, ' '
        je .s
        sub al, '0'
        mov bl, al
        mov ax, 0FDC2h
        int 15h
        mov si, m_mm
        call puts
        mov al, bl
        call hex2
        call eol
        jmp done

; C2T Q: the status
cmd_q:  mov ax, 0C206h
        xor bh, bh
        call i15
        push bx
        push cx
        push dx
        mov si, m_qq
        call puts
        call res
        call sp_
        pop dx
        pop cx
        pop bx
        mov al, bl
        call hex2
        call sp_
        mov al, cl
        call hex2
        call sp_
        mov al, dl
        call hex2
        call eol
        jmp done

; C2T I: the PICs' masks
cmd_i:  mov si, m_ii
        call puts
        in al, 21h
        call hex2
        mov si, m_ia
        call puts
        in al, 0A1h
        call hex2
        call eol
        jmp done

; C2T W: the interface's refusals
cmd_w:  mov byte [wid], 0C0h
.n:     mov ah, [wid]
        xor al, al
        xor bx, bx
        xor cx, cx
        xor dx, dx
        int 2Fh
        cmp al, 0FFh
        jne .nx
        cmp bx, 'RD'
        jne .nx
        cmp cx, 'CU'
        je .f
.nx:    inc byte [wid]
        jnz .n
        mov si, m_wn
        call puts
        jmp done
.f:     mov si, m_ww
        call puts
        mov al, [wid]
        call hex2
        mov si, m_wa
        mov bl, 0
        call .call
        mov si, m_wb
        mov bl, 4
        call .call
        mov si, m_wc
        mov bl, 4
        call .call
        mov si, m_wd
        mov bl, 0
        call .call
        call eol
        jmp done
.call:  call puts
        mov ah, [wid]
        mov al, 03h
        int 2Fh
        call hex4
        ret
wid     db 0

; every function of bus 0 whose class is a USB controller (0C03h), by configuration
; mechanism #1: its place, its class and programming interface, its command register
cmd_p:  xor di, di                      ; device and function: bits 15-11 and 10-8
.f:     mov eax, 80000008h              ; the class register
        or ax, di
        mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        in eax, dx
        shr eax, 16
        cmp ax, 0C03h
        jne .n
        mov si, m_pp
        call puts
        mov ax, di
        shr ax, 11
        call hex2
        mov al, '.'
        call putc
        mov ax, di
        shr ax, 8
        and al, 7
        call hex2
        mov eax, 80000008h
        or ax, di
        mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        in eax, dx
        shr eax, 8
        call sp_
        call hex4
        mov eax, 80000004h              ; the command register
        or ax, di
        mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        in ax, dx
        call sp_
        call hex4
        call eol
.n:     add di, 100h
        jnz .f

done:   mov ax, 4C00h
        int 21h

oldmode db 0
m_use   db 'C2T X|N|S|E|K|P|M n|Q|I|W', 13, 10, 0
m_mm    db 'C2T M before=', 0
m_qq    db 'C2T Q st=', 0
m_ii    db 'C2T I 21=', 0
m_ia    db ' A1=', 0
m_ww    db 'C2T W id=', 0
m_wn    db 'C2T W none', 13, 10, 0
m_wa    db ' a=', 0
m_wb    db ' b=', 0
m_wc    db ' c=', 0
m_wd    db ' d=', 0
m_wait  db 'C2T WAIT', 13, 10, 0
m_x     db 'C2T X e=', 0
m_d     db ' d=', 0
m_b     db ' b=', 0
m_n     db 'C2T n=', 0
m_nn    db 'C2T N e=', 0
m_loops db ' loops=', 0
m_bad   db ' bad=', 0
m_r     db 'C2T S r=', 0
m_s     db ' s=', 0
m_k     db ' k=', 0
m_e     db ' e=', 0
m_st    db 'C2T S st=', 0
m_ee    db 'C2T E ', 0
m_kk    db 'C2T K ', 0
m_pp    db 'C2T P 00:', 0
