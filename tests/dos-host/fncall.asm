; fncall.asm - FNCALL.COM, a DOS program that makes one call of RDCUDOS.SYS's
; programming interface on INT 2Fh and prints the answer and the buffer in hex
; (design record 0007, sections 3 and 12), for the readings of tests/dos-host/fnrun.py
; --calls, which decodes the structures on the host.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   FNCALL fn arg0 arg1 arg2 buflen [nobuf]      every number in hex
;     the driver found by the scan of record 0007, section 3.1; the buffer, 32 KB
;     and 16 bytes past it, in a segment of its own 64 KB above the program, filled
;     with A5h; the request block's fn, arg0 to arg2 and buflen as given, buf the
;     buffer (0 where nobuf is given and not 0); then one line
;       FN ffff aaaaaaaa bbbbbbbb cccccccc llllllll: AX=xxxx status=xxxx retlen=rrrrrrrr
;     and the buffer's first min(buflen, 32768) + 16 bytes, 32 to a line, each line
;     "  oooo: hh hh ...", so that a byte written past buflen shows
;   FNCALL E [n]
;     safe removal as record 0012, section 6 has the tool make it: DOS's disk reset
;     (INT 21h 0Dh), a disk cache's commit (INT 2Fh 4A10h, BX 1), RDCU_FN_USBTREE,
;     and RDCU_FN_USBEJECT of the storage device n (from 0, 0 where not given) in
;     the tree's order (its driver RDCU_UD_BOT or RDCU_UD_UAS); the lines
;       TREE: AX=xxxx retlen=rrrrrrrr device=dddd
;       EJECT: AX=xxxx status=xxxx retlen=rrrrrrrr
;   and "FNCALL: done" at the end, or "FNCALL: no driver" (exit code 1).
;
; Build: nasm -f bin -I <src/include> -o FNCALL.COM fncall.asm

        bits 16
        org 100h

%include "rdcuapi.inc"

BUFMAX  equ 32768
GUARD   equ 16

start:
        cld
        mov ax, cs
        add ax, 1000h
        mov [bseg], ax
        mov si, 81h
        call skip
        mov al, [si]
        or al, 20h
        cmp al, 'e'
        jne .args
        mov byte [eject], 1
        inc si
        call hexnum
        mov [nobuf], eax                ; FNCALL E: the storage device's place
        jmp .find
.args:  call hexnum
        mov [req+RDCU_REQ_FN], ax
        call hexnum
        mov [req+RDCU_REQ_ARG0], eax
        call hexnum
        mov [req+RDCU_REQ_ARG1], eax
        call hexnum
        mov [req+RDCU_REQ_ARG2], eax
        call hexnum
        mov [req+RDCU_REQ_BUFLEN], eax
        call hexnum
        mov [nobuf], eax
.find:  call find
        jnc .found
        mov si, s_none
        call puts
        call flush                      ; the text ends its line itself, so newline does not write it
        mov ax, 4C01h
        int 21h
.found: cmp byte [eject], 0
        jne remove
        ; the buffer: min(buflen, 32768) + 16 bytes of A5h
        mov ecx, [req+RDCU_REQ_BUFLEN]
        cmp ecx, BUFMAX
        jbe .n
        mov ecx, BUFMAX
.n:     add cx, GUARD
        mov [dumpn], cx
        push es
        mov es, [bseg]
        xor di, di
        mov al, 0A5h
        rep stosb
        pop es
        mov dword [req+RDCU_REQ_BUF], 0
        cmp dword [nobuf], 0
        jne .nb
        mov ax, [bseg]
        mov [req+RDCU_REQ_BUF+2], ax
.nb:    call docall
        mov si, s_fn
        call puts
        mov ax, [req+RDCU_REQ_FN]
        call hex4
        mov al, ' '
        call putc
        mov eax, [req+RDCU_REQ_ARG0]
        call hex8
        mov al, ' '
        call putc
        mov eax, [req+RDCU_REQ_ARG1]
        call hex8
        mov al, ' '
        call putc
        mov eax, [req+RDCU_REQ_ARG2]
        call hex8
        mov al, ' '
        call putc
        mov eax, [req+RDCU_REQ_BUFLEN]
        call hex8
        mov al, ':'
        call putc
        call answer
        call newline
        call dump
        jmp done

; FNCALL E: the flushes, the tree, the first storage device stopped
remove:
        mov ah, 0Dh                     ; DOS's buffers written (record 0012, question 194: first)
        int 21h
        mov ax, 4A10h                   ; then a disk cache's commit, where one answers
        mov bx, 1
        int 2Fh
        mov word [req+RDCU_REQ_FN], RDCU_FN_USBTREE
        mov dword [req+RDCU_REQ_BUFLEN], BUFMAX
        mov word [req+RDCU_REQ_BUF], 0
        mov ax, [bseg]
        mov [req+RDCU_REQ_BUF+2], ax
        call docall
        mov si, s_tree
        call puts
        call answer2
        ; the first node of a storage device
        xor dx, dx
        cmp word [axret], RDCU_E_OK
        jne .show
        mov eax, [req+RDCU_REQ_RETLEN]
        xor edx, edx
        mov ecx, RDCU_NODE_BYTES
        div ecx
        mov cx, ax
        push es
        mov es, [bseg]
        xor di, di
        xor dx, dx
        jcxz .none
.walk:  cmp byte [es:di+RDCU_NODE_TYPE], RDCU_UN_DEV
        jne .nx
        mov al, [es:di+RDCU_NODE_DRIVER]
        cmp al, RDCU_UD_BOT
        je .st
        cmp al, RDCU_UD_UAS
        jne .nx
.st:    cmp dword [nobuf], 0
        je .hit
        dec dword [nobuf]
.nx:    add di, RDCU_NODE_BYTES
        loop .walk
        jmp .none
.hit:   mov dx, [es:di+RDCU_NODE_ID]
.none:  pop es
.show:  mov [devid], dx
        mov si, s_dev
        call puts
        mov ax, [devid]
        call hex4
        call newline
        cmp word [devid], 0
        je done
        mov word [req+RDCU_REQ_FN], RDCU_FN_USBEJECT
        movzx eax, word [devid]
        mov [req+RDCU_REQ_ARG0], eax
        mov dword [req+RDCU_REQ_BUFLEN], 0
        mov dword [req+RDCU_REQ_BUF], 0
        call docall
        mov si, s_eject
        call puts
        call answer
        call newline
done:   mov si, s_done
        call puts
        call flush
        mov ax, 4C00h
        int 21h

; the scan of record 0007, section 3.1; CF set where no id answers
find:   mov byte [id], RDCU_MX_FIRST
.scan:  push es
        mov ah, [id]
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
        jne .next
        cmp dword [es:di+RDCU_PB_SIG], 'RDCB'
        jne .next
        cmp dh, RDCU_API_MAJOR
        jne .next
        pop es
        clc
        ret
.next:  pop es
        inc byte [id]
        jnz .scan
        stc
        ret

docall: mov word [req+RDCU_REQ_STATUS], 0FFFFh
        mov dword [req+RDCU_REQ_RETLEN], 0EEEEEEEEh
        mov dword [req+RDCU_REQ_RSV], 0
        push es
        push ds
        pop es
        mov bx, req
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        pop es
        mov [axret], ax
        ret

; " AX=xxxx status=xxxx retlen=rrrrrrrr"
answer: mov si, s_ax
        call puts
        mov ax, [axret]
        call hex4
        mov si, s_st
        call puts
        mov ax, [req+RDCU_REQ_STATUS]
        call hex4
        mov si, s_ret
        call puts
        mov eax, [req+RDCU_REQ_RETLEN]
        jmp hex8
; " AX=xxxx retlen=rrrrrrrr"
answer2:
        mov si, s_ax
        call puts
        mov ax, [axret]
        call hex4
        mov si, s_ret
        call puts
        mov eax, [req+RDCU_REQ_RETLEN]
        jmp hex8

; the buffer's first dumpn bytes, 32 to a line
dump:   xor bx, bx
.line:  cmp bx, [dumpn]
        jae .x
        mov si, s_ind
        call puts
        mov ax, bx
        call hex4
        mov al, ':'
        call putc
        mov cx, 32
.b:     cmp bx, [dumpn]
        jae .e
        mov al, ' '
        call putc
        push es
        mov es, [bseg]
        mov al, [es:bx]
        pop es
        call hex2
        inc bx
        loop .b
.e:     call newline
        jmp .line
.x:     ret

; the command line: spaces passed over
skip:   cmp byte [si], ' '
        je .s
        cmp byte [si], 9
        je .s
        ret
.s:     inc si
        jmp skip

; a hex number at SI into EAX (0 where none is there), SI after it
hexnum: call skip
        xor edx, edx
.d:     mov al, [si]
        cmp al, '0'
        jb .x
        cmp al, '9'
        jbe .dig
        or al, 20h
        cmp al, 'a'
        jb .x
        cmp al, 'f'
        ja .x
        sub al, 'a' - 10
        jmp .add
.dig:   sub al, '0'
.add:   shl edx, 4
        movzx eax, al
        or edx, eax
        inc si
        jmp .d
.x:     mov eax, edx
        ret

; output through a line buffer, written to standard output (INT 21h 40h) at each
; line's end or when full
putc:   push bx
        mov bx, [olen]
        mov [obuf+bx], al
        inc bx
        mov [olen], bx
        cmp bx, 120
        pop bx
        jb .x
        call flush
.x:     ret
puts:   lodsb
        test al, al
        jz .x
        call putc
        jmp puts
.x:     ret
newline:
        mov al, 13
        call putc
        mov al, 10
        call putc
flush:  push ax
        push bx
        push cx
        push dx
        mov ah, 40h
        mov bx, 1
        mov cx, [olen]
        mov dx, obuf
        int 21h
        mov word [olen], 0
        pop dx
        pop cx
        pop bx
        pop ax
        ret
hex2:   push ax
        push ax
        shr al, 4
        call .n
        pop ax
        call .n
        pop ax
        ret
.n:     and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     jmp putc
hex4:   push ax
        xchg al, ah
        call hex2
        xchg al, ah
        call hex2
        pop ax
        ret
hex8:   push eax
        ror eax, 16
        call hex4
        ror eax, 16
        call hex4
        pop eax
        ret

s_none  db 'FNCALL: no driver', 13, 10, 0
s_done  db 'FNCALL: done', 13, 10, 0
s_fn    db 'FN ', 0
s_ax    db ' AX=', 0
s_st    db ' status=', 0
s_ret   db ' retlen=', 0
s_ind   db '  ', 0
s_tree  db 'TREE:', 0
s_dev   db ' device=', 0
s_eject db 'EJECT:', 0

        align 4
req     times RDCU_REQ_BYTES db 0
nobuf   dd 0
bseg    dw 0
dumpn   dw 0
axret   dw 0
devid   dw 0
olen    dw 0
id      db 0
eject   db 0
obuf    times 128 db 0
