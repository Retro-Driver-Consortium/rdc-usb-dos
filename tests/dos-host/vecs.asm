; VECS.COM - test code for readrun.py --scenario dosmode: prints the vectors the DOS
; driver hooks (INT 08h, 09h, 13h, 15h, 16h, 1Ch, 28h, 2Fh, 70h) and DOS's InDOS byte,
; each on the screen through DOS and to port E9h (QEMU's debug console), as
; "VECS nn=ssss:oooo" and "VECS INDOS=nn", so that the vectors before Windows can be set
; against those in the MS-DOS mode Windows 9x restarts into. With "ssss:oooo" (hex, four
; digits each) after its name it also prints the byte there, as "VECS PEEK=nn" (a
; driver's flag, by its offset in the assembler's listing). Changes nothing.
;
; nasm -f bin -o VECS.COM vecs.asm

        org 100h

start:  mov si, vlist
.next:  lodsb
        cmp al, 0FFh
        je .indos
        mov [cur], al
        mov di, line + 5
        call hex2
        mov byte [di], '='
        inc di
        xor bx, bx
        mov bl, [cur]
        shl bx, 2
        push ds
        xor ax, ax
        mov ds, ax                      ; the vector table read through DS, so that
        mov cx, [bx]                    ; ES (STOSB's) stays this program's
        mov dx, [bx + 2]
        pop ds
        mov ax, dx
        call hex4
        mov byte [di], ':'
        inc di
        mov ax, cx
        call hex4
        call emit
        jmp .next
.indos: mov ah, 34h
        int 21h
        mov al, [es:bx]
        push cs
        pop es
        mov [cur], al
        mov di, line + 5
        mov si, s_indos
.cp:    lodsb
        or al, al
        jz .val
        stosb
        jmp .cp
.val:   mov al, [cur]
        call hex2
        call emit
        mov si, 81h                     ; the command tail: "ssss:oooo"?
.sp:    lodsb
        cmp al, ' '
        je .sp
        cmp al, 0Dh
        je .done
        dec si
        call rdhex4
        jc .done
        mov es, ax
        lodsb
        cmp al, ':'
        jne .done
        call rdhex4
        jc .done
        mov bx, ax
        mov al, [es:bx]
        push cs
        pop es
        mov [cur], al
        mov di, line + 5
        mov si, s_peek
.cp2:   lodsb
        or al, al
        jz .v2
        stosb
        jmp .cp2
.v2:    mov al, [cur]
        call hex2
        call emit
.done:  mov ax, 4C00h
        int 21h

; four hex digits at SI -> AX, SI past them; CF set where one is not a hex digit
rdhex4: xor dx, dx
        mov cx, 4
.d:     lodsb
        sub al, '0'
        jb .bad
        cmp al, 9
        jbe .ok
        and al, 0DFh                    ; 'a'-'f' as 'A'-'F' (after the '0' taken off)
        sub al, 'A' - '0' - 10
        cmp al, 10
        jb .bad
        cmp al, 15
        ja .bad
.ok:    shl dx, 4
        or dl, al
        loop .d
        mov ax, dx
        clc
        ret
.bad:   stc
        ret

; DI: the end of the text in line; writes it with CR LF to DOS and port E9h
emit:   mov word [di], 0A0Dh
        mov byte [di + 2], '$'
        push si
        mov si, line
.e9:    mov al, [si]
        cmp al, '$'
        je .dos
        out 0E9h, al
        inc si
        jmp .e9
.dos:   pop si
        mov dx, line
        mov ah, 09h
        int 21h
        ret

; AL as two hex digits at DI
hex2:   push ax
        shr al, 4
        call nib
        pop ax
        and al, 0Fh
nib:    add al, '0'
        cmp al, '9'
        jbe .s
        add al, 7
.s:     stosb
        ret

; AX as four hex digits at DI
hex4:   push ax
        mov al, ah
        call hex2
        pop ax
        jmp hex2

vlist   db 08h, 09h, 13h, 15h, 16h, 1Ch, 28h, 2Fh, 70h, 0FFh
s_indos db 'INDOS=', 0
s_peek  db 'PEEK=', 0
cur     db 0
line    db 'VECS '
        times 32 db 0
