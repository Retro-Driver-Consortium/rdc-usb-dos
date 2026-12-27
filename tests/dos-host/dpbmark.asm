; dpbmark.asm - DPBMARK.COM, for replugrun.py --mark (design record 0015): the DPB of
; drive D: marked "not accessed" between a disk's plugging in and DOS's next use of it.
; Test code, not a driver of this project.
        cpu 386
        org 100h
        mov dl, 3
        call dpb_mark
        mov dx, t_ok
        jnc .p
        mov dx, t_no
.p:     mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h
t_ok    db 'DPBMARK: marked', 13, 10, '$'
t_no    db 'DPBMARK: no DPB', 13, 10, '$'
%include "dpbmark.inc"
