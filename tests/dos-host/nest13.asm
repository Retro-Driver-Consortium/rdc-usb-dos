; nest13.asm - NEST13.COM: calls into the driver made from the timer's and the keyboard's
; interrupt while DOS reads and writes files, for the readings of tests/dos-host/edgerun.py
; (design record 0018, section 8, idea 3).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   NEST13 dd from to
;     copies the file "from" to "to" by INT 21h, 16 KB at a time. Its INT 08h and INT 09h call
;     the older handler, then, not nested in themselves and on a stack of their own: INT 13h
;     AH=02h of the first sector of drive dd into a buffer of their own, and the driver's
;     RDCU_FN_INFO. They call DOS for nothing, so no answer of theirs can be DOS's being
;     entered twice: an answer that is an error is the driver's (or, of a drive that is not
;     the driver's, the BIOS's).
;     Printed: COPIED, the bytes; CALLS, the times the calls were made from INT 08h, from
;     INT 09h, and of both with DOS's InDOS flag set; INT13, of its calls those served, AAh,
;     any other error, served with bytes other than the same call gave before the copy, the
;     last error's AX; API, the driver's id, of its calls those served, busy (RDCU_E_BUSY),
;     any other, the last one's AX. "NEST13: done" last.
;
; Build: nasm -f bin -I <src/include> -o NEST13.COM nest13.asm

        bits 16
        cpu 386
        org 100h

%include "rdcuapi.inc"

        jmp start
old8    dd 0
old9    dd 0
indos   dd 0
busy    db 0
drv     db 0
id      db 0
        align 4
n_8     dd 0
n_9     dd 0
n_dos    dd 0
n_ok    dd 0
n_aa    dd 0
n_err   dd 0
n_bad   dd 0
lastax  dd 0
a_ok    dd 0
a_busy  dd 0
a_err   dd 0
alast   dd 0
o_ss    dw 0
o_sp    dw 0

i8h:   pushf
        call far [cs:old8]
        cmp byte [cs:busy], 0
        jne .x
        inc dword [cs:n_8]
        call both
.x:     iret
i9h:   pushf
        call far [cs:old9]
        cmp byte [cs:busy], 0
        jne .x
        inc dword [cs:n_9]
        call both
.x:     iret

both:   mov byte [cs:busy], 1           ; interrupts are off
        pushad
        push ds
        push es
        push cs
        pop ds
        les bx, [indos]
        cmp byte [es:bx], 0
        je .nd
        inc dword [n_dos]
.nd:    push cs
        pop es
        mov [o_ss], ss
        mov [o_sp], sp
        push cs
        pop ss
        mov sp, stk_top
        sti
        cld
        mov di, nbuf
        mov cx, 256
        mov ax, 0A5A5h
        rep stosw
        call read
        jc .e
        cld
        mov si, nbuf
        mov di, obuf
        mov cx, 256
        repe cmpsw
        je .same
        inc dword [n_bad]
.same:  inc dword [n_ok]
        jmp .api
.e:     mov [lastax], ax
        cmp ah, 0AAh
        jne .e2
        inc dword [n_aa]
        jmp .api
.e2:    inc dword [n_err]
.api:   cmp byte [id], 0
        je .done
        mov word [req+RDCU_REQ_FN], RDCU_FN_INFO
        mov word [req+RDCU_REQ_STATUS], 0FFFFh
        mov dword [req+RDCU_REQ_RETLEN], 0
        mov dword [req+RDCU_REQ_BUFLEN], 108
        mov word [req+RDCU_REQ_BUF], ibuf
        mov [req+RDCU_REQ_BUF+2], cs
        mov bx, req
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        cmp ax, RDCU_E_OK
        jne .a1
        inc dword [a_ok]
        jmp .done
.a1:    mov [alast], ax
        cmp ax, RDCU_E_BUSY
        jne .a2
        inc dword [a_busy]
        jmp .done
.a2:    inc dword [a_err]
.done:  cli
        push cs
        pop ds
        mov ss, [o_ss]
        mov sp, [o_sp]
        pop es
        pop ds
        popad
        mov byte [cs:busy], 0
        ret
read:   mov ax, 0201h
        mov bx, nbuf
        mov cx, 1
        mov dh, 0
        mov dl, [drv]
        int 13h
        ret

start:  cld
        mov si, 82h
        call hexb
        mov [drv], al
        call tok
        mov [fin], di
        call tok
        mov [fout], di
        call find
        mov ah, 34h
        int 21h
        mov [indos], bx
        mov [indos+2], es
        push cs
        pop es
        call read
        mov si, nbuf
        mov di, obuf
        mov cx, 256
        rep movsw
        mov ax, 3D00h
        mov dx, [fin]
        int 21h
        jc .bad
        mov [hin], ax
        mov ah, 3Ch
        mov dx, [fout]
        xor cx, cx
        int 21h
        jc .bad
        mov [hout], ax
        mov ax, 3508h
        int 21h
        mov [old8], bx
        mov [old8+2], es
        mov ax, 3509h
        int 21h
        mov [old9], bx
        mov [old9+2], es
        push cs
        pop es
        mov dx, i8h
        mov ax, 2508h
        int 21h
        mov dx, i9h
        mov ax, 2509h
        int 21h
.l:     mov ah, 3Fh
        mov bx, [hin]
        mov cx, 4000h
        mov dx, big
        int 21h
        jc .end
        test ax, ax
        jz .end
        mov cx, ax
        mov ah, 40h
        mov bx, [hout]
        mov dx, big
        int 21h
        jc .end
        movzx eax, ax
        add [total], eax
        jmp .l
.end:   push ds
        lds dx, [old8]
        mov ax, 2508h
        int 21h
        lds dx, [cs:old9]
        mov ax, 2509h
        int 21h
        pop ds
        mov ah, 3Eh
        mov bx, [hin]
        int 21h
        mov ah, 3Eh
        mov bx, [hout]
        int 21h
        mov si, s_1
        call puts
        mov eax, [total]
        call hex8
        mov si, s_2
        call puts
        mov di, n_8
        mov cx, 3
        call nums
        mov si, s_3
        call puts
        mov di, n_ok
        mov cx, 5
        call nums
        mov si, s_4
        call puts
        mov al, [id]
        call hex2
        mov di, a_ok
        mov cx, 4
        call nums
        call crlf
        mov si, s_done
        call puts
        mov ax, 4C00h
        int 21h
.bad:   mov si, s_bad
        call puts
        mov ax, 4C01h
        int 21h
nums:   call sp1
        mov eax, [di]
        call hex8
        add di, 4
        loop nums
        ret
; the next word at SI made zero-ended: DI its start, SI past it
tok:    lodsb
        cmp al, ' '
        je tok
        lea di, [si-1]
.l:     lodsb
        cmp al, ' '
        ja .l
        mov byte [si-1], 0
        ret
find:   mov byte [id], RDCU_MX_FIRST
.scan:  mov ah, [id]
        xor al, al
        xor bx, bx
        xor cx, cx
        xor dx, dx
        int 2Fh
        cmp al, 0FFh
        jne .next
        cmp bx, RDCU_MX_BX
        jne .next
        cmp cx, RDCU_MX_CX
        je .x
.next:  inc byte [id]
        jnz .scan
.x:     push cs
        pop es
        ret

%include "edgelib.inc"

s_1     db 'COPIED ', 0
s_2     db 13, 10, 'CALLS', 0
s_3     db 13, 10, 'INT13', 0
s_4     db 13, 10, 'API ', 0
s_bad   db 'NEST13: cannot open', 13, 10, 0
s_done  db 'NEST13: done', 13, 10, 0
fin     dw 0
fout    dw 0
hin     dw 0
hout    dw 0
total   dd 0
        align 4
req     times RDCU_REQ_BYTES db 0
obuf:   resb 512
nbuf:   resb 512
ibuf:   resb 128
        resb 1024
stk_top:
big:    resb 4000h
