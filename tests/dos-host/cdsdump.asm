; cdsdump.asm - CDSDUMP.COM: DOS's tables of drives printed, for the readings of the
; drive letters a disk cache loaded after the driver leaves (design record 0002,
; section 4.9). Test code, not a driver of this project.
;
; For each letter below LASTDRIVE its Current Directory Structure entry: the flags, the
; DPB it names, and of that DPB the drive, the unit and the device header; then the DPB
; chain (each DPB, its drive, unit and device header) and the device chain from NUL (each
; header, its attribute, its strategy and interrupt entries, and its name or its number
; of units). The layouts are DOS 4.0 and later's, as Ralf Brown's interrupt list gives
; them for INT 21h function 52h (List of Lists: first DPB at 00h, CDS array at 16h,
; LASTDRIVE at 21h, NUL's header at 22h; CDS entries of 58h bytes, flags at 43h, DPB at
; 45h; DPB: drive at 00h, unit at 01h, device header at 13h, next DPB at 19h).
;
;   nasm -f bin -o CDSDUMP.COM cdsdump.asm

        org 100h
        mov ah, 52h
        int 21h
        mov [lol], bx
        mov [lol+2], es
        ; the CDS entries
        mov dx, s_cds
        call puts
        mov al, [es:bx+21h]
        mov [last], al
        les di, [es:bx+16h]
        xor cx, cx                      ; letter
.c:     cmp cl, [last]
        jae .cdone
        mov al, cl
        add al, 'A'
        call putc
        mov al, ' '
        call putc
        mov ax, 58h
        mul cl
        mov si, di
        add si, ax                      ; ES:SI: the entry
        mov ax, [es:si+43h]
        call hex4
        mov al, ' '
        call putc
        push es
        les bx, [es:si+45h]
        call farp                       ; the DPB
        mov ax, es
        or ax, bx
        jz .cnod
        cmp bx, 0FFFFh
        je .cnod
        mov al, ' '
        call putc
        mov al, [es:bx]
        call hex2
        mov al, ' '
        call putc
        mov al, [es:bx+1]
        call hex2
        mov al, ' '
        call putc
        les bx, [es:bx+13h]
        call farp                       ; its device header
.cnod:  pop es
        mov al, ' '
        call putc
        ; the current path, up to 12 characters
        push cx
        mov cx, 12
        push si
.p:     mov al, [es:si]
        or al, al
        jz .pe
        call putc
        inc si
        loop .p
.pe:    pop si
        pop cx
        call crlf
        inc cx
        jmp .c
.cdone:
        ; the DPB chain
        mov dx, s_dpb
        call puts
        les bx, [lol]
        les bx, [es:bx]
        mov cx, 40
.d:     mov ax, es
        or ax, bx
        jz .ddone
        cmp bx, 0FFFFh
        je .ddone
        call farp
        mov al, ' '
        call putc
        mov al, [es:bx]
        call hex2
        mov al, ' '
        call putc
        mov al, [es:bx+1]
        call hex2
        mov al, ' '
        call putc
        push es
        push bx
        les bx, [es:bx+13h]
        call farp
        pop bx
        pop es
        call crlf
        les bx, [es:bx+19h]
        loop .d
.ddone:
        ; the device chain from NUL
        mov dx, s_dev
        call puts
        les bx, [lol]
        add bx, 22h
        mov cx, 60
.v:     cmp bx, 0FFFFh
        je .vdone
        call farp
        mov al, ' '
        call putc
        mov ax, [es:bx+4]
        call hex4
        mov al, ' '
        call putc
        mov ax, [es:bx+6]
        call hex4
        mov al, ' '
        call putc
        mov ax, [es:bx+8]
        call hex4
        mov al, ' '
        call putc
        test word [es:bx+4], 8000h
        jz .blk
        push cx
        push bx
        mov cx, 8
.n:     mov al, [es:bx+0Ah]
        cmp al, 20h
        jb .n2
        cmp al, 7Eh
        jbe .n3
.n2:    mov al, '.'
.n3:    call putc
        inc bx
        loop .n
        pop bx
        pop cx
        jmp .vn
.blk:   mov al, '#'
        call putc
        mov al, [es:bx+0Ah]
        call hex2
.vn:    call crlf
        les bx, [es:bx]
        loop .v
.vdone: mov ax, 4C00h
        int 21h

; ES:BX as SSSS:OOOO
farp:   mov ax, es
        call hex4
        mov al, ':'
        call putc
        mov ax, bx
        jmp hex4
hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe putc
        add al, 7
putc:   push ax
        push dx
        mov dl, al
        mov ah, 2
        int 21h
        pop dx
        pop ax
        ret
crlf:   mov al, 13
        call putc
        mov al, 10
        jmp putc
puts:   push ax
        mov ah, 9
        int 21h
        pop ax
        ret

s_cds   db "CDS: letter flags DPB drive unit device path", 13, 10, "$"
s_dpb   db "DPB: address drive unit device", 13, 10, "$"
s_dev   db "DEV: header attribute strategy interrupt name", 13, 10, "$"
lol     dd 0
last    db 0
