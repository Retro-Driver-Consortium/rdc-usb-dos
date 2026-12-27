; dpbmark.inc - for dpbmark.asm and holdfile.asm (design record 0015): DL = a drive
; (0 = A:); its DPB's access byte (18h, DOS 4 and later) set to FFh, "not accessed", as
; WINUSB 1.4's bds_rebuild does. AL = the byte before, CF set where no DPB was found.
; Written from the layout of the DPB (RBIL, INT 21h 1Fh). Test code.
dpb_mark:
        push es
        push bx
        push cx
        push dx
        mov ah, 52h
        int 21h
        les bx, [es:bx]
        pop dx
        mov cx, 64
.d:     cmp bx, 0FFFFh
        je .no
        cmp [es:bx], dl
        je .it
        les bx, [es:bx+19h]
        loop .d
.no:    stc
        jmp .x
.it:    mov al, 0FFh
        xchg al, [es:bx+18h]
        clc
.x:     pop cx
        pop bx
        pop es
        ret
