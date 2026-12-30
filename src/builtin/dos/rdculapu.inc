; SPDX-License-Identifier: GPL-2.0-or-later
; rdculapu.inc - RDCULAP.SYS: the serial touch screen's port in real mode (design record 0062,
; section 8). The last resident piece: INIT ends the driver before it (resident_end) where there
; is no such screen. The interrupt handler moves the port's bytes to a ring and ends the
; interrupt; it calls nothing and enters nothing. The image refuses lines 7 and 15, which can
; bring a false interrupt that must not be ended (rdculapu.c). Everything else is the image's (rdculapu.c),
; which finds this block by srb. Written new in rdc-usb-dos.

SER_RING        equ 512                 ; a power of two
SER_STORM       equ 2000                ; interrupts in 18 ticks; 38,400 baud makes 960
SER_BUDGET      equ 128                 ; bytes in one interrupt

; the block at srb: struct rdculap_ser in rdculapu.h, byte for byte
srb:
srb_base        dw 0
srb_irq         db 0
srb_state       db 0                    ; 0 the line is not ours, 1 it is, 2 dropped here
srb_vec         dw int_ser, 0           ; the handler; INIT writes the segment
srb_old         dd 0                    ; what it replaced
srb_head        dw 0                    ; written here
srb_tail        dw 0                    ; written by the image
srb_ier         db 0                    ; what the port's interrupt enable register holds
srb_err         db 0                    ; a line error, or a byte the ring had no room for
srb_fired       db 0                    ; the handler has found a cause in the port
srb_result      db 0                    ; the claim's (rdculapu.h), for INIT
srb_fitted      db 0                    ; a fit is in force, for INIT
srb_com         db 0                    ; 1 to 4
srb_count       dw 0
srb_since       dw 0
srb_ring        times SER_RING db 0

int_ser:
        push ax
        push bx
        push cx
        push dx
        push ds
        push cs
        pop ds
        cmp byte [srb_state], 1
        je .live
        call ser_left                   ; given up, and yet the port interrupts for us
        jnz .pass
        call ser_quiet
        jmp .end
.live:  mov ax, [irq0_n]
        mov bx, ax
        sub ax, [srb_since]
        cmp ax, 18
        jb .same
        mov [srb_since], bx
        mov word [srb_count], 0
.same:  inc word [srb_count]
        cmp word [srb_count], SER_STORM
        jae .storm
        mov cx, SER_BUDGET
.cause: mov dx, [srb_base]
        add dx, 2
        in al, dx
        test al, 1
        jnz .none                       ; no cause is left: the line is down
        mov byte [srb_fired], 1
        and al, 0Eh
        jz .modem
        cmp al, 2
        je .next                        ; the transmitter's: the read has ended it
.byte:  mov dx, [srb_base]
        add dx, 5
        in al, dx
        test al, 1Eh
        jz .clean
        mov byte [srb_err], 1
.clean: test al, 1
        jz .next
        mov dx, [srb_base]
        in al, dx
        mov bx, [srb_head]
        mov [srb_ring+bx], al
        inc bx
        and bx, SER_RING - 1
        cmp bx, [srb_tail]
        jne .room
        mov byte [srb_err], 1
        jmp short .more
.room:  mov [srb_head], bx
.more:  loop .byte
        jmp short .again
.modem: mov dx, [srb_base]
        add dx, 6
        in al, dx
.next:  loop .cause
        ; Still a cause: an interrupt controller that wants an edge gets one.
.again: mov dx, [srb_base]
        add dx, 3
        in al, dx
        test al, 80h                    ; another program is at the rate: its divisor stands there
        jnz .end
        dec dx
        dec dx
        xor al, al
        out dx, al
        mov al, [srb_ier]
        out dx, al
.end:   mov al, 20h
        cmp byte [srb_irq], 8
        jb .first
        out 0A0h, al
.first: out 20h, al
        pop ds
        pop dx
        pop cx
        pop bx
        pop ax
        iret
.storm: call ser_quiet
        mov byte [srb_state], 2
        jmp short .end
.none:  cmp cx, SER_BUDGET
        jne .end
        dec word [srb_count]
; Nothing of ours at all: a program that had the line before may know it. The BIOS's handler does
; not, and can mask the line; an interrupt of a byte the last one has read already is no rare thing.
.pass:  mov ax, [srb_old+2]
        dec ax
        cmp ax, 0EFFFh                  ; a segment of 0, or the BIOS's
        jae .end
        push es
        les bx, [srb_old]
        cmp byte [es:bx], 0CFh          ; an IRET alone would leave the interrupt in service
        pop es
        je .end
        pop ds
        pop dx
        pop cx
        pop bx
        pop ax
        jmp far [cs:srb_old]

; ZF where the port was given up because another program has set it, and its interrupts are on
; as this driver left them: that program does not use them, and nobody else would end them.
; DS = CS. Changes AL, DX.
ser_left:
        cmp byte [srb_state], 2
        jne .r
        mov dx, [srb_base]
        add dx, 3
        in al, dx
        test al, 80h                    ; the divisor stands at the next one's place
        jnz .r
        dec dx
        dec dx
        in al, dx
        cmp al, [srb_ier]
.r:     ret

; The port's interrupts off and its line masked, which was so when the port was taken: the line
; may be held by something else. A divisor that another program is at is not written. DS = CS, interrupts off. Changes AX, CX, DX.
ser_quiet:
        mov dx, [srb_base]
        add dx, 3
        in al, dx
        dec dx
        dec dx
        test al, 80h
        jnz .line
        xor al, al
        out dx, al
.line:  mov cl, [srb_irq]
        mov dx, 21h
        cmp cl, 8
        jb .mask
        mov dl, 0A1h
        and cl, 7
.mask:  mov ah, 1
        shl ah, cl
        in al, dx
        or al, ah
        out dx, al
        ret

; INT 19h (unhook): the next system finds the port silent and its word in the BIOS's table. Keeps
; every register.
ser_restart:
        push ax
        push cx
        push dx
        push bx
        push ds
        push es
        push cs
        pop ds
        cmp byte [srb_state], 1
        je .quiet
        call ser_left
        jnz .word
.quiet: call ser_quiet
.word:  mov byte [srb_state], 0
        mov bl, [srb_com]
        test bl, bl
        jz .r
        xor bh, bh
        shl bx, 1
        mov ax, 40h
        mov es, ax
        cmp word [es:bx-2], 0
        jne .r
        mov ax, [srb_base]
        mov [es:bx-2], ax
.r:     pop es
        pop ds
        pop bx
        pop dx
        pop cx
        pop ax
        ret
