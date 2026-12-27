; sbtone.asm - warun.py's Sound Blaster step: 2 seconds of a 689 Hz square wave, 8 bit
; at 11025 Hz, by one single-cycle DMA block on the card at 220h, IRQ 5, DMA 1, as a
; DOS game plays it. Prints SB-IRQ when the block's interrupt came, SB-NOIRQ when it did
; not within 6 seconds, SB-NODSP when no DSP answers the reset.
; Build: nasm -f bin -o SBTONE.COM sbtone.asm

        bits 16
        org 100h
LEN     equ 22050

        mov dx, 226h
        mov al, 1
        out dx, al
        mov cx, 100
d1:     in al, dx
        loop d1
        xor al, al
        out dx, al
        mov cx, 0FFFFh
r1:     mov dx, 22Eh
        in al, dx
        test al, 80h
        jnz r2
        loop r1
        jmp nodsp
r2:     mov dx, 22Ah
        in al, dx
        cmp al, 0AAh
        jne nodsp

        ; a buffer in a segment of its own that does not cross a 64 KB page
        mov ax, cs
        add ax, 1000h
        mov bx, ax
        and bx, 0FFFh
        cmp bx, 0A00h                   ; LEN bytes from a 64 KB boundary of the page
        jbe b1
        and ax, 0F000h
        add ax, 1000h
b1:     mov es, ax
        xor di, di
        mov cx, LEN
fill:   mov al, 0C0h
        test di, 8
        jz f1
        mov al, 40h
f1:     stosb
        loop fill

        mov ax, 350Dh
        int 21h
        mov [old], bx
        mov [old+2], es
        mov dx, isr
        mov ax, 250Dh
        int 21h
        in al, 21h
        mov [mask], al
        and al, 0DFh
        out 21h, al

        mov ax, cs
        add ax, 1000h
        mov bx, ax
        and bx, 0FFFh
        cmp bx, 0A00h
        jbe b2
        and ax, 0F000h
        add ax, 1000h
b2:     mov al, 5                       ; DMA channel 1 masked
        out 0Ah, al
        xor al, al
        out 0Ch, al
        mov al, 49h                     ; single, read, channel 1
        out 0Bh, al
        mov ax, cs
        add ax, 1000h
        mov bx, ax
        and bx, 0FFFh
        cmp bx, 0A00h
        jbe b3
        and ax, 0F000h
        add ax, 1000h
b3:     mov bx, ax
        shl ax, 4
        out 2, al
        mov al, ah
        out 2, al
        mov al, bh
        shr al, 4
        out 83h, al
        mov al, (LEN-1) & 0FFh
        out 3, al
        mov al, (LEN-1) >> 8
        out 3, al
        mov al, 1
        out 0Ah, al

        mov al, 0D1h                    ; speaker on
        call dsp
        mov al, 40h
        call dsp
        mov al, 256 - 1000000 / 11025
        call dsp
        mov al, 14h
        call dsp
        mov al, (LEN-1) & 0FFh
        call dsp
        mov al, (LEN-1) >> 8
        call dsp

        xor ax, ax
        int 1Ah
        mov si, dx
w1:     int 28h
        cmp byte [got], 0
        jne ok
        xor ax, ax
        int 1Ah
        sub dx, si
        cmp dx, 110
        jb w1
        mov di, noirq
        jmp done
ok:     mov di, irq
done:   mov al, [mask]                  ; IRQ 5's mask as it was found
        and al, 20h
        mov ah, al
        in al, 21h
        and al, 0DFh
        or al, ah
        out 21h, al
        push ds
        lds dx, [old]
        mov ax, 250Dh
        int 21h
        pop ds
        mov dx, di
        jmp say
nodsp:  mov dx, none
say:    mov ah, 09h
        int 21h
        mov ax, 4C00h
        int 21h

dsp:    push ax
        mov dx, 22Ch
        mov cx, 0FFFFh
q1:     in al, dx
        test al, 80h
        loopnz q1
        pop ax
        out dx, al
        ret

isr:    push ax
        push dx
        mov dx, 22Eh
        in al, dx
        mov byte [cs:got], 1
        mov al, 20h
        out 20h, al
        pop dx
        pop ax
        iret

got     db 0
mask    db 0
old     dd 0
irq     db 'SB-IRQ', 13, 10, '$'
noirq   db 'SB-NOIRQ', 13, 10, '$'
none    db 'SB-NODSP', 13, 10, '$'
