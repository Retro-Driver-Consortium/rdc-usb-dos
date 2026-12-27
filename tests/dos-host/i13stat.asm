; i13stat.asm - I13STAT.COM, for replugrun.py (design record 0015, section 4; roadmap
; question 391): a resident program that gives DOS another status for a BIOS disk that
; is gone. It hooks INT 13h and, where a call for a hard disk comes back with carry and
; AH=AAh, returns the status named on its command line (two hex digits) in its place.
; Test code, not a driver of this project.
        cpu 386
        org 100h
        jmp start
old     dd 0
stat    db 80h
new:    pushf
        call far [cs:old]
        jnc .r
        cmp ah, 0AAh
        jne .c
        mov ah, [cs:stat]
.c:     push bp
        mov bp, sp
        or byte [bp+6], 1               ; the caller's carry, in the INT's frame
        pop bp
        iret
.r:     push bp
        mov bp, sp
        and byte [bp+6], 0FEh
        pop bp
        iret
last:
start:  mov si, 81h
.sp:    lodsb
        cmp al, ' '
        je .sp
        call .hex
        shl al, 4
        mov ah, al
        lodsb
        call .hex
        or al, ah
        mov [stat], al
        mov ax, 3513h
        int 21h
        mov [old], bx
        mov [old+2], es
        mov dx, new
        mov ax, 2513h
        int 21h
        mov dx, last+15
        shr dx, 4
        add dx, 1
        mov ax, 3100h
        int 21h
.hex:   or al, 20h
        sub al, '0'
        cmp al, 9
        jbe .h
        sub al, 27h
.h:     ret
