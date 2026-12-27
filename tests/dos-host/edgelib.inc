; edgelib.inc - the printing of the test programs of tests/dos-host/edgerun.py.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

puts:   push ax                         ; the zero-ended string at SI
        push dx
.l:     lodsb
        test al, al
        jz .x
        mov dl, al
        mov ah, 02h
        int 21h
        jmp .l
.x:     pop dx
        pop ax
        ret
hex8:   push eax                        ; EAX, AX, AL in hex
        shr eax, 16
        call hex4
        pop eax
hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   push ax
        push dx
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     mov dl, al
        mov ah, 02h
        int 21h
        pop dx
        pop ax
        ret
sp1:    push ax
        push dx
        mov dl, ' '
        mov ah, 02h
        int 21h
        pop dx
        pop ax
        ret
crlf:   push si
        mov si, s_crlf
        call puts
        pop si
        ret
s_crlf  db 13, 10, 0
; the hex byte at SI into AL, SI past it
hexb:   push bx
        call .n
        mov bl, al
        call .n
        shl bl, 4
        or al, bl
        pop bx
        ret
.n:     lodsb
        or al, 20h
        sub al, '0'
        cmp al, 9
        jbe .x
        sub al, 27h
.x:     ret
