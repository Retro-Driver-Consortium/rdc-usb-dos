; cdtest.asm - CDT.COM, for the CD device's readings (tests/dos-host/cdrun.py; design
; record 0011, section 11): one request of the DOS CD-ROM device driver interface sent
; to a CD drive through MSCDEX's (or SHSUCDX's) INT 2Fh AX=1510h, its status word and
; its control block printed.
;
;   CDT d I cc [tt]           IOCTL input, control code cc, byte 1 tt (hex)
;   CDT d O cc [aa]           IOCTL output, control code cc, byte 1 aa (hex)
;   CDT d P ssssssss nnnnnnnn PLAY AUDIO from HSG sector s, n sectors (hex)
;   CDT d S                   STOP AUDIO
;   CDT d R                   RESUME AUDIO
;
; d is the drive's letter. Prints "CDT op ST=ssss CB=xx xx ..." (the control block's
; first 11 bytes; for PLAY, STOP and RESUME none), or "CDT ERR" for a bad command line.
; Test code, not a driver of this project; written new.

        org 100h

start:  cld
        mov si, 81h
        call skip
        lodsb
        and al, 0DFh
        sub al, 'A'
        jb bad
        cmp al, 25
        ja bad
        mov [drive], al
        call skip
        lodsb
        and al, 0DFh
        mov [op], al
        call skip
        cmp byte [op], 'I'
        je .ioi
        cmp byte [op], 'O'
        je .ioo
        cmp byte [op], 'P'
        je .play
        cmp byte [op], 'S'
        je .stop
        cmp byte [op], 'R'
        je .resume
        jmp bad
.ioi:   mov byte [rh+2], 3
        jmp .io
.ioo:   mov byte [rh+2], 12
.io:    mov byte [rh], 26
        call hex
        jc bad
        mov [cb], al
        call skip
        call hex
        jc .noarg
        mov [cb+1], al
.noarg: mov word [rh+14], cb
        mov [rh+16], cs
        mov word [rh+18], 11
        jmp send
.play:  mov byte [rh], 22
        mov byte [rh+2], 132
        call hex32
        jc bad
        mov [rh+14], ax
        mov [rh+16], dx
        call skip
        call hex32
        jc bad
        mov [rh+18], ax
        mov [rh+20], dx
        jmp send
.stop:  mov byte [rh], 13
        mov byte [rh+2], 133
        jmp send
.resume:
        mov byte [rh], 13
        mov byte [rh+2], 136
send:   mov ax, 1510h
        xor ch, ch
        mov cl, [drive]
        push cs
        pop es
        mov bx, rh
        int 2Fh
        mov dx, msg_op
        call puts
        mov dl, [op]
        call putc
        mov dx, msg_st
        call puts
        mov ax, [rh+3]
        call hex4
        cmp byte [rh+2], 3
        je .cb
        cmp byte [rh+2], 12
        jne .end
.cb:    mov dx, msg_cb
        call puts
        mov si, cb
        mov cx, 11
.b:     lodsb
        call hex2
        mov dl, ' '
        call putc
        loop .b
.end:   mov dx, msg_nl
        call puts
        mov ax, 4C00h
        int 21h

bad:    mov dx, msg_bad
        call puts
        mov ax, 4C01h
        int 21h

; SI past spaces
skip:   cmp byte [si], ' '
        jne .x
        inc si
        jmp skip
.x:     ret

; AL from up to two hex digits at SI; CF none
hex:    xor dx, dx
        call digit
        jc .x
        mov dl, al
        call digit
        jc .one
        shl dl, 4
        or dl, al
.one:   mov al, dl
        clc
        ret
.x:     stc
        ret

; DX:AX from up to eight hex digits at SI; CF none
hex32:  xor ax, ax
        xor dx, dx
        mov [tmp], ax
        mov [tmp+2], ax
        call digit
        jc .x
        mov ah, 0
.n:     mov cx, 4
.sh:    shl word [tmp], 1
        rcl word [tmp+2], 1
        loop .sh
        or [tmp], al
        call digit
        jnc .n
        mov ax, [tmp]
        mov dx, [tmp+2]
        clc
        ret
.x:     stc
        ret

; AL the hex digit at SI, SI past it; CF where it is none
digit:  mov al, [si]
        cmp al, '0'
        jb .no
        cmp al, '9'
        jbe .d
        and al, 0DFh
        cmp al, 'A'
        jb .no
        cmp al, 'F'
        ja .no
        sub al, 'A' - 10
        jmp .ok
.d:     sub al, '0'
.ok:    inc si
        clc
        ret
.no:    stc
        ret

hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call nib
        pop ax
nib:    push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        call putc
        pop ax
        ret

putc:   push ax
        mov ah, 2
        int 21h
        pop ax
        ret

puts:   push ax
        mov ah, 9
        int 21h
        pop ax
        ret

msg_op  db 'CDT $'
msg_st  db ' ST=$'
msg_cb  db ' CB=$'
msg_nl  db 13, 10, '$'
msg_bad db 'CDT ERR', 13, 10, '$'
drive   db 0
op      db 0
tmp     dd 0
rh      times 32 db 0
cb      times 16 db 0
