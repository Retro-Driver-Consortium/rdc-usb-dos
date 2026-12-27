; mlog.asm - MLOG.COM, a resident program for the mouse readings of
; tests/dos-host/readrun.py: it writes every call of INT 33h and every call of
; INT 15h function C2h (the BIOS's pointing device) to port E9h, with what
; came back, so that the calls a mouse driver makes (Windows 2's own, a DOS
; mouse driver's) can be read from the log. It changes nothing in a call.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; MLOG      stays resident. A line for each call:
;             ML 33 AX BX CX DX ES > AX BX CX DX
;             ML 15 AX BX CX ES > AX c      (c the carry flag)
;           Calls of INT 33h functions 03h and 0Bh (position, motion), which
;           programs make in loops, are counted and not written; the counts
;           are in the line of the next other call: ... n3=hhhh nB=hhhh
; MLOG W    as MLOG, and the handler a call of C207h gives the BIOS is kept
;           and replaced by MLOG's own, which spins with interrupts enabled
;           (20,000 reads of port 61h, to widen the time in which a second call
;           can come), calls the kept handler with the same four words, and
;           writes
;             ML NEST d
;           whenever it is entered while a call of it is still in progress (d
;           the depth): a handler entered again from within itself, which a
;           BIOS's IRQ 12 handler never does (design record 0003, section 6.8);
;           and ML W hhhh, its count of calls, at every 256th call.
; MLOG W P  as MLOG W, and in a call
;           not itself entered from within a call and made while IRQ 12 is not
;           in service at the second PIC (not the BIOS's own call from its IRQ 12
;           handler: the driver's, design record 0003, section 6.6), before the
;           spin, it writes a packet with no motion and no button (08h 00h 00h) to the
;           keyboard controller as from the auxiliary device (command D3h), so
;           that an IRQ 12 is raised while the call is in progress, as a PS/2
;           mouse's would be; after the spin it writes ML PEND f s when the
;           controller still holds a byte from the auxiliary device (the IRQ
;           not taken meanwhile), f the interrupt flag (1 enabled) and s the
;           controller's status, or ML TA f s when it was taken; then the
;           second PIC's mask and in-service registers. QEMU's keyboard
;           controller keeps one byte: the second and third bytes written
;           while the first waits are lost, and a PS/2 mouse's packets after
;           such a call are out of step, so P is for this reading alone
;
; Build: nasm -f bin -o MLOG.COM mlog.asm

        bits 16
        org 100h

start:  jmp init

old15   dd 0
old33   dd 0
n3      dw 0
nb      dw 0
s_ax    dw 0
wrapon  db 0
depth   db 0
wcalls  dw 0
inj     db 0
injon   db 0
client  dd 0

putc:   out 0E9h, al
        ret

hex4:   push cx                 ; AX as four digits and a space
        push ax
        mov cx, 4
.l:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     call putc
        pop ax
        loop .l
        mov al, ' '
        call putc
        pop ax
        pop cx
        ret

head:   push ax                 ; "ML " and two letters in AX (AL first)
        mov al, 0Ah
        call putc
        mov al, 'M'
        call putc
        mov al, 'L'
        call putc
        mov al, ' '
        call putc
        pop ax
        call putc
        mov al, ah
        call putc
        mov al, ' '
        call putc
        ret

; the handler given to the BIOS in place of the client's (MLOG W): the BIOS's four
; words passed on as they came
wrap:   push bp
        mov bp, sp
        inc byte [cs:depth]
        inc word [cs:wcalls]
        test byte [cs:wcalls], 0FFh
        jnz .cnt
        push ax
        mov ax, 'W '
        call head
        mov ax, [cs:wcalls]
        call hex4
        pop ax
.cnt:   cmp byte [cs:depth], 1
        jbe .one
        push ax
        push si
        mov si, m_nest                  ; "ML NEST d"
.ns:    mov al, [cs:si]
        inc si
        test al, al
        jz .nse
        call putc
        jmp .ns
.nse:   pop si
        mov al, [cs:depth]
        add al, '0'
        call putc
        pop ax
.one:   push ax
        push cx
        cmp byte [cs:depth], 1          ; a call entered from within a call: the
        jne .nopk                       ; outer call's packet and report left alone
        mov byte [cs:inj], 0
        cmp byte [cs:injon], 0
        je .nopk
        mov al, 0Bh                     ; the second PIC's in-service register
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah
        out 0A0h, al
        test ah, 10h
        jnz .nopk                       ; the BIOS's call from its IRQ 12 handler
        mov byte [cs:inj], 1
        mov ah, 08h                     ; a packet as from the auxiliary device
        call auxb
        xor ah, ah
        call auxb
        call auxb
.nopk:  mov cx, 20000                   ; 20,000 port reads
.sp:    in al, 61h
        loop .sp
        cmp byte [cs:depth], 1
        jne .nopd
        cmp byte [cs:inj], 0
        je .nopd
        pushf
        pop cx
        in al, 64h
        push ax
        and al, 21h
        cmp al, 21h
        mov ax, 'PE'
        je .pd
        mov ax, 'TA'
.pd:    call head
        pop ax
        push ax
        mov al, '0'
        test ch, 2
        jz .if0
        mov al, '1'
.if0:   call putc
        mov al, ' '
        call putc
        pop ax
        xor ah, ah
        call hex4
        in al, 0A1h                     ; the second PIC: mask, in service
        call hex4
        mov al, 0Bh
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah
        out 0A0h, al
        mov al, ah
        xor ah, ah
        call hex4
.nopd:
        pop cx
        pop ax
        push word [bp+12]               ; the status, X, Y, Z
        push word [bp+10]
        push word [bp+8]
        push word [bp+6]
        call far [cs:client]
        add sp, 8
        dec byte [cs:depth]
        pop bp
        retf

; AH to the keyboard controller's output buffer as from the auxiliary device
auxb:   push cx
        mov cx, 4000
.w1:    in al, 64h
        test al, 02h
        loopnz .w1
        mov al, 0D3h
        out 64h, al
        mov cx, 4000
.w2:    in al, 64h
        test al, 02h
        loopnz .w2
        mov al, ah
        out 60h, al
        pop cx
        ret

i15:    cmp ah, 0C2h
        je .log
        jmp far [cs:old15]
.log:   cmp byte [cs:wrapon], 0         ; MLOG W: C207h's handler kept and replaced by wrap,
        je .lg                          ; the caller's ES:BX given back; not written
        cmp al, 07h
        jne .lg
        mov [cs:client], bx
        mov [cs:client+2], es
        push ax
        mov ax, es
        or ax, bx
        pop ax
        jz .lg                          ; a null handler passed on as it is
        push es
        push bx
        push cs
        pop es
        mov bx, wrap
        pushf
        call far [cs:old15]
        pop bx
        pop es
        sti
        retf 2
.lg:    push ax
        mov [cs:s_ax], ax
        mov ax, '15'
        call head
        mov ax, [cs:s_ax]
        call hex4
        mov ax, bx
        call hex4
        mov ax, cx
        call hex4
        mov ax, es
        call hex4
        pop ax
        pushf
        call far [cs:old15]
        pushf
        push ax
        mov [cs:s_ax], ax
        mov al, '>'
        call putc
        mov al, ' '
        call putc
        mov ax, [cs:s_ax]
        call hex4
        pop ax
        popf
        push ax
        mov al, '0'
        jnc .c
        mov al, '1'
.c:     call putc
        pop ax
        retf 2

i33:    cmp ax, 0003h
        jne .n3
        inc word [cs:n3]
        jmp far [cs:old33]
.n3:    cmp ax, 000Bh
        jne .log
        inc word [cs:nb]
        jmp far [cs:old33]
.log:   push ax
        mov [cs:s_ax], ax
        mov ax, '33'
        call head
        mov ax, [cs:s_ax]
        call hex4
        mov ax, bx
        call hex4
        mov ax, cx
        call hex4
        mov ax, dx
        call hex4
        mov ax, es
        call hex4
        pop ax
        pushf
        call far [cs:old33]
        push ax
        mov [cs:s_ax], ax
        mov al, '>'
        call putc
        mov al, ' '
        call putc
        mov ax, [cs:s_ax]
        call hex4
        mov ax, bx
        call hex4
        mov ax, cx
        call hex4
        mov ax, dx
        call hex4
        mov al, 'n'
        call putc
        mov ax, [cs:n3]
        call hex4
        mov ax, [cs:nb]
        call hex4
        mov word [cs:n3], 0
        mov word [cs:nb], 0
        pop ax
        iret

m_nest  db 0Ah, 'ML NEST ', 0

init:   mov si, 81h                     ; W on the command line: the handler wrapped
.arg:   lodsb
        cmp al, 13
        je .args
        and al, 0DFh
        cmp al, 'P'
        jne .w
        mov byte [injon], 1
        jmp .arg
.w:     cmp al, 'W'
        jne .arg
        mov byte [wrapon], 1
        jmp .arg
.args:  mov ax, 3515h
        int 21h
        mov [old15], bx
        mov [old15+2], es
        mov ax, 3533h
        int 21h
        mov [old33], bx
        mov [old33+2], es
        mov dx, i15
        mov ax, 2515h
        int 21h
        mov dx, i33
        mov ax, 2533h
        int 21h
        mov dx, msg
        mov ah, 09h
        int 21h
        mov dx, init
        add dx, 15
        mov cl, 4
        shr dx, cl
        mov ax, 3100h
        int 21h

msg     db 'MLOG RESIDENT', 13, 10, '$'
