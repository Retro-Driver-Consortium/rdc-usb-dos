; kbtest.asm - KBT.COM, a program for the keyboard readings of
; tests/dos-host/readrun.py (Print Screen and Pause).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; KBT P n   takes INT 05h for n seconds and counts its calls, then gives the
;           vector back and prints: KBT INT5=hhhh
; KBT D n   prints a growing number a line through DOS (INT 21h function 02h)
;           for n seconds: output that the Pause key stops, DOS inside a
;           function most of the time
; KBT B n   the same through the video BIOS (INT 10h function 0Eh): DOS never
;           inside a function
; Each ends by emptying the BIOS's keyboard buffer and printing KBT END.
; The seconds are counted on the BIOS's tick count, 18 ticks a second.
;
; Build: nasm -f bin -o KBT.COM kbtest.asm

        bits 16
        org 100h

start:  mov si, 81h
.sp:    lodsb
        cmp al, ' '
        je .sp
        and al, 0DFh
        mov [mode], al
.sp2:   lodsb
        cmp al, ' '
        je .sp2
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
        call now
        mov [t0], ax
        cmp byte [mode], 'P'
        jne count
        mov ax, 3505h
        int 21h
        mov [old5], bx
        mov [old5+2], es
        mov dx, int5
        mov ax, 2505h
        int 21h
.w:     call elapsed
        jb .w
        push ds
        lds dx, [old5]
        mov ax, 2505h
        int 21h
        pop ds
        mov dx, t_int5
        call print
        mov ax, [count_w]
        call hex16
        mov dx, crlf
        call print
        jmp done

count:  inc word [count_w]
        mov ax, [count_w]
        cmp byte [mode], 'B'
        je .b
        call hex16
        mov dx, crlf
        call print
        jmp .n
.b:     call hex16b
        mov al, 13
        call putb
        mov al, 10
        call putb
.n:     call elapsed
        jb count

done:   mov ah, 1
        int 16h
        jz .e
        xor ah, ah
        int 16h
        jmp done
.e:     mov dx, t_end
        call print
        mov ax, 4C00h
        int 21h

; CF set while fewer than the ticks asked for have passed
elapsed:
        call now
        sub ax, [t0]
        cmp ax, [ticks]
        ret

now:    push es
        xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        pop es
        ret

int5:   inc word [cs:count_w]
        iret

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

hex16b: mov cx, 4
.l:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     call putb
        pop ax
        loop .l
        ret

putb:   push bx
        mov ah, 0Eh
        mov bx, 7
        int 10h
        pop bx
        ret

mode    db 0
ticks   dw 0
t0      dw 0
count_w dw 0
old5    dw 0, 0
t_int5  db 'KBT INT5=$'
t_end   db 'KBT END', 13, 10, '$'
crlf    db 13, 10, '$'
