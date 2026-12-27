; holdfile.asm - HOLD.COM, for replugrun.py (design record 0015): a program that
; holds a file open while its disk is taken out, changed elsewhere and plugged in
; again. It creates the file named on its command line, writes 100 bytes (in DOS's
; buffers until DOS writes them), prints HOLD and waits for a key of the BIOS's; then
; writes 5,000 bytes more, commits (INT 21h 68h) and closes, printing each call's carry
; and AX. Test code, not a driver of this project.
        cpu 386
        org 100h
start:  mov si, 81h
.sp:    lodsb
        cmp al, ' '
        je .sp
        dec si
        mov dx, si
.e:     lodsb
        cmp al, ' '
        ja .e
        mov byte [si-1], 0
        mov ah, 3Ch
        xor cx, cx
        int 21h
        mov [h], ax
        mov bp, t_c
        call show
        jc .x
        mov bx, [h]
        mov ah, 40h
        mov cx, 100
        mov dx, buf
        int 21h
        mov bp, t_w
        call show
        mov dx, t_hold
        mov ah, 9
        int 21h
        xor ah, ah
        int 16h
        cmp al, 'm'                     ; m: D:'s DPB marked first
        jne .nm
        mov dl, 3
        call dpb_mark
.nm:    mov bx, [h]
        mov ah, 40h
        mov cx, 5000
        mov dx, buf
        int 21h
        mov bp, t_w
        call show
        mov bx, [h]
        mov ah, 68h
        int 21h
        mov bp, t_f
        call show
        mov bx, [h]
        mov ah, 3Eh
        int 21h
        mov bp, t_z
        call show
.x:     mov dx, t_done
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h
; BP = a name; CF, AX of the call: printed, CF and AX kept
show:   pushf
        pusha
        mov bx, ax
        mov al, '0'
        adc al, 0
        mov [t_cf], al
        mov di, t_ax
        mov cx, 4
.d:     rol bx, 4
        mov al, bl
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .k
        add al, 7
.k:     mov [di], al
        inc di
        loop .d
        mov dx, bp
        mov ah, 9
        int 21h
        mov dx, t_res
        mov ah, 9
        int 21h
        popa
        popf
        ret
%include "dpbmark.inc"
h       dw 0
t_c     db 'create $'
t_w     db 'write $'
t_f     db 'commit $'
t_z     db 'close $'
t_res   db 'CF='
t_cf    db '0 AX='
t_ax    db '0000', 13, 10, '$'
t_hold  db 'HOLD', 13, 10, '$'
t_done  db 'HOLDEND', 13, 10, '$'
buf     times 5000 db 'h'
