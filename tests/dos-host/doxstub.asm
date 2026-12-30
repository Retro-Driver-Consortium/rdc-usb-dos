; doxstub.asm - for doxrun.py: SAY written to port E9h, as a driver in the place of RDCUDOS.SYS
; (nothing stays resident) or, with -dCOM, as a program for AUTOEXEC.BAT. Test code.
        cpu 8086
        bits 16
%ifdef COM
        org 100h
        mov si, text
        call put
        ret
%else
        org 0
        dd -1
        dw 8000h, strat, intr
        db 'DOXSTUB$'
req     dd 0
strat:  mov [cs:req], bx
        mov [cs:req + 2], es
        retf
intr:   push ax
        push bx
        push dx
        push si
        push ds
        push es
        push cs
        pop ds
        les bx, [req]
        mov word [es:bx + 3], 0100h
        cmp byte [es:bx + 2], 0
        jne .x
        mov byte [es:bx + 13], 0
        mov word [es:bx + 14], 0
        mov [es:bx + 16], cs
        mov si, text
        call put
.x:     pop es
        pop ds
        pop si
        pop dx
        pop bx
        pop ax
        retf
%endif
put:    cld
.l:     lodsb
        or al, al
        jz .e
        mov dx, 0E9h
        out dx, al
        jmp .l
.e:     ret
text    db SAY, 10, 0
