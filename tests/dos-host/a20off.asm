; a20off.asm - A20OFF.COM: A20 closed through the keyboard controller, as HIMEM's handler
; for it does, before each of 20 timer interrupts, and the interrupts that left it so. DOS
; opens A20 for itself where a resident program calls it from the timer, so one or two can
; find it open. It shows whether the BIOS's timer runs with A20 off, and whether it is put
; back (docs/design/0066). Test code, not a
; driver of this project; written new in rdc-usb-dos.
;   nasm -f bin -o A20OFF.COM a20off.asm
        org 100h
        cli
        mov bl, 0DDh
        call gate
        call show
        in al, 92h
        test al, 2
        mov dx, m_p0
        jz .p92
        mov dx, m_p1
.p92:   mov si, m_nl                    ; not by DOS, which opens A20 for itself
        call says
        mov cx, 20
.n:     xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        sti
.w:     cmp ax, [es:46Ch]
        je .w
        cli
        call wraps
        jne .on
        inc byte [kept]
        jmp .l
.on:    mov bl, 0DDh
        call gate
.l:     loop .n
        mov al, [kept]
        aam
        xchg al, ah
        add ax, '00'
        mov [m_kept], ax
        mov dx, m_kept
        mov si, m_nl
        call says
        mov bl, 0DFh
        call gate
        sti
        mov dx, m_end
        mov ah, 9
        int 21h
        int 20h

gate:   call ready
        mov al, 0D1h
        out 64h, al
        call ready
        mov al, bl
        out 60h, al
        call ready
        mov al, 0FFh
        out 64h, al
ready:  in al, 64h
        test al, 2
        jnz ready
        ret

; ZF set: A20 is closed
wraps:  push ds
        xor ax, ax
        mov ds, ax
        dec ax
        mov es, ax
        mov ax, [500h]
        not word [500h]
        mov bx, [es:510h]
        not word [500h]
        pop ds
        not ax
        cmp ax, bx
        ret

show:   call wraps
        mov dx, m_off
        je .p
        mov dx, m_on
.p:     mov si, m_bef
        ; the text at DX, then the one at SI, by the BIOS
says:   mov di, dx
.s:     mov dl, [di]
        inc di
        test dl, dl
        jz .t
        call putc
        jmp .s
.t:
.u:     mov dl, [si]
        inc si
        test dl, dl
        jz .r
        call putc
        jmp .u
.r:     ret
putc:   mov al, dl
        push si
        push di
        mov bx, 7
        mov ah, 0Eh
        int 10h
        pop di
        pop si
        cli
        ret

kept    db 0
m_kept  db '00 OF 20 TICKS LEFT A20 OFF', 0
m_off   db 'A20 OFF', 0
m_on    db 'A20 ON', 0
m_bef   db ' BEFORE', 13, 10, 0
m_nl    db 13, 10, 0
m_p0    db 'PORT 92H SAYS OFF', 0
m_p1    db 'PORT 92H SAYS ON', 0
m_end   db 'A20 PROGRAM ENDED', 13, 10, '$'
