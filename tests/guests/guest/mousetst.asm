; mousetst.asm - reads the DOS mouse interface (INT 33h) for a while and
; prints what it reads, for the baseline guests. Test code, not a driver.
;
;   nasm -f bin -o MOUSETST.COM mousetst.asm
;   MOUSETST [seconds]          (default 15)
;
; Prints the INT 33h vector, the answer to function 0 (reset: AX=FFFF when
; a driver is there, BX the buttons), then one line each time function 3
; (position and buttons) answers something new, then the motion counters
; of function 0Bh summed, and END. Output through DOS, so it can be
; redirected to a file.

        org 100h

start:
        mov si, 81h                     ; seconds from the command tail
        xor bx, bx
.skip:  lodsb
        cmp al, ' '
        je .skip
.dig:   cmp al, '0'
        jb .gotn
        cmp al, '9'
        ja .gotn
        sub al, '0'
        cbw
        imul bx, bx, 10
        add bx, ax
        lodsb
        jmp .dig
.gotn:  test bx, bx
        jnz .n
        mov bx, 15
.n:     mov ax, 18                      ; about 18.2 ticks a second
        mul bx
        mov [ticks], ax

        mov dx, s_vec
        call puts
        xor ax, ax
        mov es, ax
        mov ax, [es:33h*4+2]
        call hex
        mov dl, ':'
        call putc
        mov ax, [es:33h*4]
        call hex
        call crlf
        mov ax, [es:33h*4]
        or ax, [es:33h*4+2]
        jnz .call
        mov dx, s_novec
        call puts
        jmp .end

.call:  xor ax, ax
        xor bx, bx
        int 33h
        push bx
        push ax
        mov dx, s_reset
        call puts
        pop ax
        call hex
        mov dx, s_bx
        call puts
        pop ax
        call hex
        call crlf

        mov ax, 0Bh                     ; clear the motion counters
        int 33h

        xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        mov [t0], ax
        mov word [lastb], 0FFFFh

.loop:  mov ax, 3
        int 33h
        cmp bx, [lastb]
        jne .new
        cmp cx, [lastx]
        jne .new
        cmp dx, [lasty]
        je .cnt
.new:   mov [lastb], bx
        mov [lastx], cx
        mov [lasty], dx
        mov dx, s_t
        call puts
        xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        sub ax, [t0]
        call hex
        mov dx, s_b
        call puts
        mov ax, [lastb]
        call hex
        mov dx, s_x
        call puts
        mov ax, [lastx]
        call hex
        mov dx, s_y
        call puts
        mov ax, [lasty]
        call hex
        call crlf
        inc word [lines]
        cmp word [lines], 200
        jae .done
.cnt:   mov ax, 0Bh
        int 33h
        add [sumx], cx
        add [sumy], dx
        xor ax, ax
        mov es, ax
        mov ax, [es:46Ch]
        sub ax, [t0]
        cmp ax, [ticks]
        jb .loop

.done:  mov dx, s_sum
        call puts
        mov ax, [sumx]
        call hex
        mov dx, s_y
        call puts
        mov ax, [sumy]
        call hex
        call crlf
.end:   mov dx, s_end
        call puts
        mov ax, 4C00h
        int 21h

puts:   mov ah, 9
        int 21h
        ret
putc:   mov ah, 2
        int 21h
        ret
crlf:   mov dx, s_crlf
        jmp puts
hex:    mov cx, 4
.h:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        push cx
        call putc
        pop cx
        pop ax
        loop .h
        ret

s_vec   db 'INT33 VECTOR $'
s_novec db 'NO INT33 VECTOR', 13, 10, '$'
s_reset db 'RESET AX=$'
s_bx    db ' BX=$'
s_t     db 'T=$'
s_b     db ' B=$'
s_x     db ' X=$'
s_y     db ' Y=$'
s_sum   db 'MICKEYS X=$'
s_end   db 'END', 13, 10, '$'
s_crlf  db 13, 10, '$'

ticks   dw 0
t0      dw 0
lastb   dw 0
lastx   dw 0
lasty   dw 0
lines   dw 0
sumx    dw 0
sumy    dw 0
