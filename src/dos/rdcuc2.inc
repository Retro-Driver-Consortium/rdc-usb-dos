; rdcuc2.inc - RDCUDOS.SYS: the BIOS's pointing device calls answered by the driver.
;
; Written new in rdc-usb-dos (design record 0003, section 6.6; roadmap question 83);
; not from WINUSB, whose INT 15h hook only keeps a flag for a USB mouse (int15,
; rdcudos.asm). WINUSB's lines for its PS/2 touchpad (aux_deliver, winstor.asm
; 2209-2243, not arrived: D4) call the handler in the same manner; they were read
; after this file was written.
; Included by rdcures.inc in the resident part.
;
; What it holds:
;   c2_serve   INT 15h, AH = C2h, entered from int15 after WINUSB's lines have kept
;              their flag: the handler of function 07h is kept here as well, the
;              call is passed to the BIOS, and where the BIOS answers with an error
;              (it has no pointing device, or the one it had was a USB mouse on a
;              controller this driver took) the call is answered here, so that a
;              DOS mouse driver finds a pointing device and enables it; the call's
;              arguments on its own stack (section 6.8)
;   c2_keep    the settings of functions 01h, 02h, 03h, 05h and 06h kept for
;              function 06h's status, whoever answered the call (section 6.8)
;   c2_run    after each poll, on the interrupted program's stack: for every
;              packet the image put into the queue below, INT 74h is made by
;              software, the interrupt the BIOS takes for the pointing device, so
;              that a mouse driver that hooked it runs round the handler's call as
;              it does round the BIOS's (Microsoft's finish a packet's motion
;              there, after the handler has returned); IRQ 12 masked meanwhile,
;              and nothing given while IRQ 12 is in service (section 6.8)
;   c2_irq     the end of that INT 74h, entered from int74 while c2_sim is set:
;              the packet is given to the handler as the BIOS gives it, a far call
;              with four words on the stack (the status, X, Y and 0), which this
;              side takes off again; the BIOS's own handler is not called and no
;              port is touched
;   the queue  C2QLEN packets of four bytes (the status, X, Y, unused), directly
;              after the mouse's mailbox in the image's view of the block
;              (rdcukq.c, struct rdcu_kq: the same layout), and after it the
;              buttons now (c2_btn, section 6.8)
; Nothing here calls DOS or waits. With /NOHID or /NOKBC (c2_on 0, set at INIT) the
; calls go to the BIOS as they came.

C2QLEN          equ 8
c2_head         db 0                    ; the image puts at the head
c2_tail         db 0                    ; c2_run takes at the tail
c2q             times C2QLEN * 4 db 0
c2_btn          db 0                    ; section 6.8: the buttons now, as a packet's bits 0 to 2 (the image writes it)
; Record 0003, section 3.2: the last INT 16h AX=0305h, which typ16 (rdcures.inc)
; keeps for the image: a count of the calls, then BL and BH as one word; the buttons
; of a PS/2 mouse the shell reads for the Windows mouse driver (rdcups2.inc), which the
; image adds to the mailbox's; and the count by which the shell holds the queue's
; drain while the BIOS's pointing device calls run. The block the image reads ends here.
tm_seq          db 0
tm_bl           db 0                    ; the rate, 00h to 1Fh
tm_bh           db 0                    ; the delay, 0 to 3
ps2_btn         db 0                    ; record 0006, change M7: a PS/2 mouse's buttons, a packet's bits 0 to 2
kbc_hold        db 0                    ; record 0006, change M9: counted while the BIOS's pointing device calls run
kq_e0           db 0                    ; the data byte of the last keyboard byte written: E0h, a pair is open
CBF_C2H         equ 8000h               ; not WINUSB's: a handler is kept (c2_handler)
CBF_WINMBOX     equ 2000h               ; not WINUSB's: the Windows mouse driver reads the mailbox (rdcumx.inc)
CB_C2HEAD       equ c2_head - cb
CB_C2TAIL       equ c2_tail - cb
CB_C2Q          equ c2q - cb
CB_C2BTN        equ c2_btn - cb

c2_on           db 0
c2_seen         db 0                    ; record 0006, M9: function 07h seen here since loading (else the BIOS's handler is not known)
c2_busy         db 0                    ; c2_run is giving packets
c2_sim          db 0                    ; the INT 74h in progress is c2_run's
c2_rate         db 100                  ; function 02h's, as function 06h reports it
c2_res          db 2                    ; function 03h's
c2_scale        db 0                    ; function 06h, BH 1 and 2: bit 4 of the status
c2_pkt          db 0, 0, 0              ; the packet of the INT 74h in progress
                align 4
c2_handler      dd 0                    ; function 07h's ES:BX; 0 none

; Section 6.8: the call's AL and BH are kept on this call's own stack, not in shared
; bytes, so that a call made meanwhile (by a handler that c2_run calls while the BIOS
; has interrupts enabled) does not change what this one answers. [bp+2] AL, [bp+5] BH.
c2_serve:
        cmp byte [cs:c2_on], 0
        je .bios
        push bx
        push ax
        push bp
        mov bp, sp
        cmp al, 07h
        jne .call
        mov [cs:c2_handler], bx
        mov [cs:c2_handler+2], es
        mov byte [cs:c2_seen], 1        ; record 0006, M9: the BIOS's handler known from here on
        cmp byte [cs:ps2_state], 2      ; a giving back that failed (rdcups2.inc) ends with the client's handler
        jne .h2
        mov byte [cs:ps2_state], 0
.h2:
        and word [cs:cb+CB_FLAGS], ~CBF_C2H
        cmp dword [cs:c2_handler], 0
        je .call
        or word [cs:cb+CB_FLAGS], CBF_C2H
.call:  inc byte [cs:kbc_hold]          ; record 0006, M9: the queue's drain held while the BIOS talks to the device
        pushf
        call far [cs:old15]
        pushf
        dec byte [cs:kbc_hold]
        popf
        jc .own
        push ax                         ; the BIOS has a pointing device of its own: its answer
        mov al, [bp+2]                  ; stands, and the settings it took are kept for
        mov ah, [bp+5]                  ; function 06h (section 6.8)
        call c2_keep
        pop ax
        jmp .yes
.own:   push ax
        mov al, [bp+2]
        mov ah, [bp+5]
        cmp al, 00h
        je .f0
        cmp al, 01h
        je .f1
        cmp al, 02h
        je .f2
        cmp al, 03h
        je .f3
        cmp al, 04h
        je .f4
        cmp al, 05h
        je .f5
        cmp al, 06h
        je .f6
        cmp al, 07h
        je .ok
.err:   pop ax                          ; the BIOS's answer stands
        jmp .no
.f0:    cmp ah, 1                       ; enable needs a handler, as the BIOS has it
        ja .err
        jb .ok
        cmp dword [cs:c2_handler], 0
        jne .ok
        pop ax
        mov ah, 05h                     ; no handler installed
        and word [cs:cb+CB_FLAGS], ~CBF_AUXBIOS
        jmp .no
.f1:    mov bx, 00AAh                   ; reset: device 00h, the self-test's AAh
        jmp .keep
.f5:    cmp ah, 3                       ; initialise: packages of three bytes only
        jne .err
        jmp .keep
.f2:    cmp ah, 6
        ja .err
        jmp .keep
.f3:    cmp ah, 3
        ja .err
        jmp .keep
.f4:    xor bh, bh                      ; the device's type: 00h
        jmp .ok
.f6:    cmp ah, 2
        ja .err
        test ah, ah
        jnz .keep
        ; the status, as the IBM and Phoenix BIOSes give it: BL bit 0 the right button,
        ; bit 2 the left, bit 4 scaling 2:1, bit 5 enabled, bit 6 remote mode (never:
        ; stream mode); CL the resolution, DL the rate
        mov al, [cs:cb+CB_C2BTN]        ; a packet's bits: 0 left, 1 right
        xor bl, bl
        test al, 1
        jz .nl
        or bl, 04h
.nl:    test al, 2
        jz .nr
        or bl, 01h
.nr:    test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jz .st
        or bl, 20h
.st:    or bl, [cs:c2_scale]
        mov cl, [cs:c2_res]
        mov dl, [cs:c2_rate]
        jmp .ok
.keep:  call c2_keep
.ok:    pop ax
        xor ah, ah
.yes:   pop bp
        add sp, 4
        clc
        sti
        retf 2
.no:    pop bp
        add sp, 4
        stc
        sti
        retf 2
.bios:  jmp far [cs:old15]
c2_rates        db 10, 20, 40, 60, 80, 100, 200

; Section 6.8: the settings of function AL with the argument AH, kept as function 06h
; reports them, whether the BIOS or c2_serve answered the call; an argument out of range
; keeps nothing. AL is changed.
c2_keep:
        cmp al, 01h
        je .dflt
        cmp al, 05h
        je .dflt
        cmp al, 02h
        je .rate
        cmp al, 03h
        je .res
        cmp al, 06h
        je .scl
        ret
.dflt:  mov byte [cs:c2_rate], 100      ; reset and initialise: the defaults
        mov byte [cs:c2_res], 2
        mov byte [cs:c2_scale], 0
        ret
.rate:  cmp ah, 6
        ja .x
        push bx
        movzx bx, ah
        mov al, [cs:c2_rates+bx]
        mov [cs:c2_rate], al
        pop bx
        ret
.res:   cmp ah, 3
        ja .x
        mov [cs:c2_res], ah
        ret
.scl:   cmp ah, 1
        je .s1
        cmp ah, 2
        jne .x
        mov byte [cs:c2_scale], 10h
        ret
.s1:    mov byte [cs:c2_scale], 0
.x:     ret

; The packets of the queue, an INT 74h for each; called with interrupts off, on the
; stack of whatever the poll interrupted. A poll that comes while one is given finds
; c2_busy and leaves the queue to this call.
; Section 6.8: IRQ 12 is masked at the second PIC for each INT 74h made here, its mask
; bit put back as it was after, so that a PS/2 mouse's interrupt cannot enter the BIOS's
; handler, and through it the same client's handler, while the client's handler runs
; for a USB packet (the BIOS keeps IRQ 12 in service until its own call of the handler
; has returned); a PS/2 mouse's interrupt that comes meanwhile waits in the PIC. And the
; other way round: while IRQ 12 is in service (the poll came inside the BIOS's handler,
; perhaps inside its call of the client's handler) the queue is left to a later poll.
c2_run:
%if RDCU_API_V09
        cmp byte [cs:ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 0
        jne .x
%endif
        cmp byte [cs:c2_busy], 0
        jne .x
        push ax
        mov al, [cs:cb+CB_C2TAIL]
        cmp al, [cs:cb+CB_C2HEAD]
        je .p
        mov al, 0Bh                     ; the second PIC's in-service register (OCW3)
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah                     ; its request register again, as the BIOS leaves it to be read
        out 0A0h, al
        test ah, 10h                    ; IRQ 12 in service: nothing given now
        jz .go
.p:     pop ax
        jmp .x
.go:    pop ax
        mov byte [cs:c2_busy], 1
        push ax
        push bx
.next:  movzx bx, byte [cs:cb+CB_C2TAIL]
        cmp bl, [cs:cb+CB_C2HEAD]
        je .done
        shl bx, 2
        mov ax, [cs:cb+CB_C2Q+bx]       ; the status and X
        mov [cs:c2_pkt], ax
        mov al, [cs:cb+CB_C2Q+bx+2]     ; Y
        mov [cs:c2_pkt+2], al
        shr bx, 2
        inc bl
        and bl, C2QLEN - 1
        mov [cs:cb+CB_C2TAIL], bl
        cmp dword [cs:c2_handler], 0
        je .next
        test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jz .next
        in al, 0A1h                     ; IRQ 12 masked, its bit kept
        push ax
        or al, 10h
        out 0A1h, al
        mov byte [cs:c2_sim], 1
        int 74h                         ; through every hook of it, down to c2_irq
        cli
        mov byte [cs:c2_sim], 0         ; had a hook above not passed it on
        pop bx                          ; IRQ 12's mask bit as it was, the others as they are
        and bl, 10h
        in al, 0A1h
        and al, 0EFh
        or al, bl
        out 0A1h, al
        jmp .next
.done:  pop bx
        pop ax
        mov byte [cs:c2_busy], 0
.x:     ret

; INT 74h made by c2_run, at this driver's place in the chain: the handler called
; with the packet, with interrupts enabled as the BIOS calls it from its IRQ 12
; handler. No end of interrupt is sent: no interrupt was raised.
c2_irq:
        mov byte [cs:c2_sim], 0
        pushad
        push ds
        push es
        xor ah, ah
        mov al, [cs:c2_pkt]
        push ax                         ; the status
        mov al, [cs:c2_pkt+1]
        push ax                         ; X
        mov al, [cs:c2_pkt+2]
        push ax                         ; Y
        xor al, al
        push ax                         ; Z
        sti
        call far [cs:c2_handler]
        cli
        add sp, 8
        pop es
        pop ds
        popad
        iret
