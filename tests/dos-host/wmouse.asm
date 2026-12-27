; wmouse.asm - warun.py's mouse step: whether INT 33h reports motion within 8 seconds.
; Prints MOUSE-MOVED, MOUSE-NONE or MOUSE-ABSENT on its own line.
; Build: nasm -f bin -o WMOUSE.COM wmouse.asm

        bits 16
        org 100h

        xor ax, ax
        int 33h
        mov dx, absent
        cmp ax, 0FFFFh
        jne say
        mov ax, 000Bh                   ; drop motion from before
        int 33h
        xor ax, ax
        int 1Ah
        mov si, dx
wait_:  int 28h                         ; DOS idle: the driver's poll
        mov ax, 000Bh
        int 33h
        or cx, dx
        mov dx, moved
        jnz say
        xor ax, ax
        int 1Ah
        sub dx, si
        cmp dx, 146                     ; 8 seconds
        jb wait_
        mov dx, none
say:    mov ah, 09h
        int 21h
        mov ax, 4C00h
        int 21h

moved   db 'MOUSE-MOVED', 13, 10, '$'
none    db 'MOUSE-NONE', 13, 10, '$'
absent  db 'MOUSE-ABSENT', 13, 10, '$'
