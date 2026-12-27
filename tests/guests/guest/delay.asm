; delay.asm - waits a number of seconds, for the baseline guests' batch
; files (MS-DOS 6.22 and FreeDOS alike). Test code, not a driver.
;
;   nasm -f bin -o DELAY.COM delay.asm
;   DELAY [seconds]             (default 1)
;
; Counts BIOS timer ticks (0040:006C), idling with INT 28h between them so
; that drivers polled from DOS idle run.

        org 100h

        mov si, 81h
        xor bx, bx
.skip:  lodsb
        cmp al, ' '
        je .skip
.dig:   cmp al, '0'
        jb .got
        cmp al, '9'
        ja .got
        sub al, '0'
        cbw
        imul bx, bx, 10
        add bx, ax
        lodsb
        jmp .dig
.got:   test bx, bx
        jnz .n
        inc bx
.n:     mov ax, 18
        mul bx
        mov cx, ax
        xor ax, ax
        mov es, ax
        mov dx, [es:46Ch]
.w:     int 28h
        sti
        hlt
        mov ax, [es:46Ch]
        sub ax, dx
        cmp ax, cx
        jb .w
        mov ax, 4C00h
        int 21h
