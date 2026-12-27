; gwait.asm - warun.py's step for the screen line: whether anything is printed while a
; program is in a graphics mode, although it waits as DOS does (INT 28h), and while a
; program runs in text mode and never waits. Each part takes about 5 seconds and prints
; its verdict by the cursor, which a line on the screen would move.
; Build: nasm -f bin -o GWAIT.COM gwait.asm

        bits 16
        org 100h

        mov ax, 13h                     ; graphics
        int 10h
        call cursor
        mov bp, dx
        mov bl, 1
        call hold
        call cursor
        mov di, gclean
        cmp dx, bp
        je g1
        mov di, gdirty
g1:     mov ax, 3                       ; text again
        int 10h
        mov dx, di
        call say
        mov dx, busy
        call say
        call cursor
        mov bp, dx
        xor bl, bl
        call hold
        call cursor
        cmp dx, bp
        mov dx, bclean
        je b1
        mov dx, bdirty
b1:     call say
        mov ax, 4C00h
        int 21h

; BL: whether each pass says DOS is idle
hold:   xor ax, ax
        int 1Ah
        mov si, dx
h1:     test bl, bl
        jz h2
        int 28h
h2:     xor ax, ax
        int 1Ah
        sub dx, si
        cmp dx, 91
        jb h1
        ret

cursor: mov ah, 3
        xor bh, bh
        int 10h
        ret

say:    mov ah, 09h
        int 21h
        ret

gclean  db 'GW-CLEAN', 13, 10, '$'
gdirty  db 'GW-DIRTY', 13, 10, '$'
busy    db 'BUSY-START', 13, 10, '$'
bclean  db 'BUSY-CLEAN', 13, 10, '$'
bdirty  db 'BUSY-DIRTY', 13, 10, '$'
