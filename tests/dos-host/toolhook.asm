; toolhook.asm - TOOLHOOK.COM, for the readings of tests/dos-host/toolmore.py: a
; program loaded before the DOS tool that makes calls the tool rests on answer
; otherwise, or puts back an INT 2Fh vector saved before the driver was loaded (design
; record 0012, section 11, readings 4 and 6).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; TOOLHOOK n
;   0   every call passed on
;   1   INT 21h AX=3305h fails (DL and AL FFh)
;   2   INT 21h AX=3305h answers drive E: (DL 5)
;   3   RDCU_FN_BIOSMAP, by the driver's call on INT 2Fh (AL 01h, any id from C0h),
;       answers RDCU_E_IO
;   4   the installation checks of the ids from C0h and INT 2Fh AX 1600h answered here,
;       every other call passed on
;   P   INT 2Fh set to the vector SAVE2F.SYS saved; nothing stays in memory
; The first run with 0 to 4 stays resident; a later one only changes n.
;
; The BIOS's intra-application area: 0040:00F0 the vector SAVE2F.SYS saved, 00F4 its
; mark; 00F8 this program's mark, 00FA n.
;
; Build: nasm -f bin -o TOOLHOOK.COM toolhook.asm

        bits 16
        org 100h

MARK_S  equ 4632h
MARK_T  equ 4854h

        jmp start
old21   dd 0
old2f   dd 0

new21:  cmp ax, 3305h
        jne .chain
        push ds
        push ax
        mov ax, 40h
        mov ds, ax
        mov al, [0FAh]
        mov [cs:mode], al
        pop ax
        pop ds
        cmp byte [cs:mode], 1
        je .fail
        cmp byte [cs:mode], 2
        jne .chain
        mov dl, 5
        iret
.fail:  mov dl, 0FFh
        mov al, 0FFh
        iret
.chain: jmp far [cs:old21]

new2f:  push ds
        push ax
        mov ax, 40h
        mov ds, ax
        mov al, [0FAh]
        mov [cs:mode], al
        pop ax
        pop ds
        cmp byte [cs:mode], 4
        je .hide
        cmp al, 01h
        jne .chain
        cmp ah, 0C0h
        jb .chain
        cmp byte [cs:mode], 3
        jne .chain
        cmp word [es:bx], 0025h         ; RDCU_FN_BIOSMAP
        jne .chain
        mov word [es:bx+2], 3           ; RDCU_E_IO
        mov ax, 3
        iret
.hide:  cmp ax, 1600h
        je .iret
        cmp ah, 0C0h
        jb .chain
        test al, al
        jnz .chain
        mov al, 0FFh                    ; answered, but not as the driver
        xor bx, bx
        xor cx, cx
.iret:  iret
.chain: jmp far [cs:old2f]
mode    db 0
resend:

start:  mov si, 81h
.sp:    lodsb
        cmp al, ' '
        je .sp
        push word 40h
        pop es
        cmp al, 'P'
        je .put
        cmp al, 'p'
        je .put
        sub al, '0'
        mov [es:0FAh], al
        cmp word [es:0F8h], MARK_T
        je .exit
        mov word [es:0F8h], MARK_T
        mov ax, 3521h
        int 21h
        mov [old21], bx
        mov [old21+2], es
        mov ax, 352Fh
        int 21h
        mov [old2f], bx
        mov [old2f+2], es
        mov ax, 2521h
        mov dx, new21
        int 21h
        mov ax, 252Fh
        mov dx, new2f
        int 21h
        mov dx, resend
        int 27h
.put:   cmp word [es:0F4h], MARK_S
        jne .no
        lds dx, [es:0F0h]
        mov ax, 252Fh
        int 21h
        push cs
        pop ds
        mov dx, msg
        mov ah, 9
        int 21h
.exit:  mov ax, 4C00h
        int 21h
.no:    mov ax, 4C01h
        int 21h
msg     db 'INT 2Fh put back', 13, 10, '$'
