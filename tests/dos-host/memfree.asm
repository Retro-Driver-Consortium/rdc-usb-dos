; memfree.asm - MEMFREE.COM: the free memory below 1 MB a program can have, as "FREE nnn KB";
; with -DEAT=n it stays resident first with n paragraphs. For scrrun.py. Test code, not a
; driver of this project; written new in rdc-usb-dos.
;   nasm -f bin -DEAT=0 -o MEMFREE.COM memfree.asm
        org 100h
%if EAT
        mov es, [2Ch]                   ; the environment goes back
        mov ah, 49h
        int 21h
        mov dx, EAT
        mov ax, 3100h
        int 21h
%else
        mov sp, stack_top
        mov bx, (stack_top - $$ + 100h + 15) / 16
        mov ah, 4Ah                     ; all but this program given back
        int 21h
        mov bx, 0FFFFh
        mov ah, 48h
        int 21h                         ; refused: BX the largest block
        mov ax, cs
        mov dx, [2]                     ; the end of memory
        sub dx, ax                      ; what a program loaded here would get
        cmp bx, dx
        jae .have
        mov bx, dx
.have:  mov ax, bx
        mov cl, 6
        shr ax, cl
        mov bx, digits + 3
        mov cx, 3
        mov si, 10
.d:     xor dx, dx
        div si
        add dl, '0'
        dec bx
        mov [bx], dl
        loop .d
        mov dx, text
        mov ah, 9
        int 21h
        int 20h
text    db 'FREE '
digits  db '000 KB', 13, 10, '$'
        times 128 db 0
stack_top:
%endif
