; rdcui14.inc - RDCUDOS.SYS: the USB serial ports as COM ports, INT 14h in the BIOS's
; mode and in FOSSIL's (design record 0016, sections 3 and 7, step 3; roadmap task
; 14.3; rdc-usb-function-drivers' design record 0013, section 8).
;
; Written new in rdc-usb-dos (D43; record 0016, section 7, is its record). Not from
; WINUSB: WINUSB 1.4-pre's int14 (src/dos/winstor.asm 2210-2789) and its serial area
; (425-476) were read for what a program sees, and the faults record 0016, section
; 1.1, lists as S2 to S6 are not carried. Included in the resident part beside
; rdcui13.inc. INIT assigns the COM numbers before entering the image and hooks
; INT 14h after the boot loop when DOS serves the ports (section 13.7).
;
; What it holds:
;   ser_area     the resident area the image reads and writes by its linear address:
;                a 16-byte header, SER_N port blocks of 64 bytes and, last, the rings,
;                SER_RX bytes in and SER_TX out a port (question 410). Each field of
;                a block is written by one side only: the front end's below SP_IMG,
;                the image's from it; each ring pointer is a free-running word,
;                written whole by one instruction, after the bytes it covers
;   int14        the handler: DX the port (0 = COM1); a number that is not one of
;                these ports, or whose entry at 40:00h is filled, goes on to the
;                handler found (old14) as it came. The FOSSIL signature 1954h at the
;                entry's offset 6 and the highest function, 1Bh, at offset 8
;   req_ser      the request block (struct rdcu_req: +0 the state, +4 the linear
;                address of ser_rq): one pass of the image's worker for a port, run
;                by rdcu_req_run's back-to-back timer calls, interrupts on between
;                them (D34); the image takes the port's changed fields, moves the
;                rings and answers ser_rq's status 0
;   ser_setup    INIT's: the COM numbers (question 411): /COM:n or 1 the first, every
;                number whose word at 40:00h is not 0 passed over, the table left
;
; A call that must wait makes passes until it is answered, the BIOS's time-out
; runs out (40:7Ch and on, 18 ticks a unit, one second where it is 0 or the port
; has no byte there), the device goes (S2), or no pass can be made: the gate refuses
; (Windows has the controllers, record 0002, section 4.16) or the call came while
; the image is entered or another request is being run (record 0016, section 3),
; when it is answered from the rings alone. Every call runs with interrupts off but
; inside a pass. Nothing here calls DOS but functions 13h (INT 29h), as FOSSIL has
; it.

%ifndef RDCU_API_V09
%define RDCU_API_V09 0
%endif

RDCU_TA_SER     equ 12                  ; rdcutest.h, design record 0016
SER_N           equ 2                   ; ports (question 417)
SER_RX          equ 512                 ; bytes in a port's receive ring (question 410)
SER_TX          equ 256                 ; bytes in its transmit ring
SRQ_PASS        equ 1                   ; serve one pass of the image worker
SER_PB          equ 64                  ; a port block's bytes

; the worker's request (rdcusrg.h)
SRQ_OP          equ 0
SRQ_STATUS      equ 2
SRQ_PORT        equ 4
SRQ_RESERVED    equ 5
SRQ_AREA        equ 8
SRQ_SIZE        equ 12

; the area's header
SA_MAGIC        equ 0                   ; 'RSER'
SA_NPORTS       equ 4
SA_FLAGS        equ 5                   ; SAF_
SA_FIRST        equ 6                   ; /COM:n, 0 where not given
SA_BYTES        equ 8                   ; the area's bytes
SA_RXSIZE       equ 10
SA_TXSIZE       equ 12
SA_PORTS        equ 16
SAF_NOSER       equ 01h
SAF_RX_STATUS   equ 02h                 ; set by an image with the extended class header
SAF_WIN         equ 04h                 ; Windows' driver runs the worker (record 0016, section 15)

; a port block: the front end's fields
SP_COM          equ 0                   ; the COM number, 1 and up; 0: no number (INIT)
SP_FE           equ 1                   ; SPF_
SP_SEQ          equ 2                   ; counted after every change of the fields below
SP_BAUD         equ 4                   ; dword
SP_DATA         equ 8                   ; 5 to 8
SP_PARITY       equ 9                   ; 0 none, 1 odd, 2 even (a DCB's values)
SP_STOP         equ 10                  ; 0 one, 1 one and a half (5 data bits), 2 two (a DCB's values)
SP_MCR          equ 11                  ; bit 0 DTR, bit 1 RTS
SP_BRK          equ 12                  ; 1 a break
SP_FLOW         equ 13                  ; FSC-0015 function 0Fh's bits 0, 1 and 3, as given
SP_PURGETX      equ 14                  ; counted for each purge of the transmit side
SP_PURGERX      equ 15                  ; and of the receive side
SP_TXWR         equ 16                  ; word: the transmit ring's write count
SP_RXRD         equ 18                  ; word: the receive ring's read count
SP_LSRACK       equ 20                  ; 4 bytes: SP_LSRCNT as last answered
SP_MSRACK       equ 24                  ; 4 bytes: SP_MSRCNT as last answered
SP_TXPURGE_END  equ 28                  ; word: write count when the shell requested the purge
SP_LINEGEN      equ 30                  ; published before SP_SEQ on a line set
; the image's fields
SP_IMG          equ 32
SP_PRESENT      equ 32                  ; bit 0: a device is on the port
SP_GEN          equ 33                  ; counted at each attach and each removal
SP_DONESEQ      equ 34                  ; word: the SP_SEQ last taken
SP_TXRD         equ 36                  ; word: the transmit ring's read count
SP_RXWR         equ 38                  ; word: the receive ring's write count
SP_TXBUSY       equ 40                  ; the transmit state
SPT_BUSY        equ 1                   ; bytes are on their way
SPT_HALTED      equ 2                   ; the worker saw no pull for 5 s
SP_MSR          equ 41                  ; bits 4 to 7: CTS, DSR, RI, DCD (8250 layout)
SP_LSRCNT       equ 42                  ; 4 bytes: overrun, parity, framing error, break, each a
                                        ; channel as SP_MSRCNT's
SP_LINEACK      equ 46                  ; line generation taken by the image
; set at assembly
SP_RXOFF        equ 48                  ; word: the receive ring's offset in the area
SP_TXOFF        equ 50                  ; word: the transmit ring's
; the image's again
SP_MSRCNT       equ 52                  ; 4 bytes: a change of CTS, of DSR, an end of RI, a change
                                        ; of DCD (the 8250's delta bits). Each byte a channel: at an
                                        ; event the image counts it on only where it equals the
                                        ; handler's SP_MSRACK byte, so that it stays pending, never
                                        ; wraps back, until the handler answers it and copies it
SP_RESET        equ 56                  ; ownership-reset publication
SP_RESETACK     equ 58                  ; applied ownership reset
SP_TAKENTX      equ 60                  ; captured purge counts
SP_TAKENRX      equ 61
SP_APPLIEDTX    equ 62
SP_APPLIEDRX    equ 63
SPF_OWNED       equ 04h                 ; image selects the COMM baseline

SPF_OPEN        equ 01h                 ; a session: the first call on the port opened it
SPF_FOSSIL      equ 02h                 ; FOSSIL mode: from 04h until 05h

; int14's frame: PUSHA below ES, DS, the caller's BX and the saved entry flags,
; then the INT's frame. Its locals lie below BP.
F_DI            equ 0
F_BX            equ 8
F_DX            equ 10
F_CX            equ 12
F_AX            equ 14
F_ES            equ 16
F_OBX           equ 20
L_TIMED         equ -1                  ; 0: no wait, 1: timed wait, 2: unbounded wait
L_NOWAIT        equ -2                  ; 1: no pass may be made in this call
L_LEFT          equ -4                  ; ticks left of the BIOS's time-out
L_LAST          equ -8                  ; the tick count last read, a dword
L_TXWAIT        equ -9                  ; 1: a transmit wait may end on a halt
L_GEN           equ -10                 ; SP_GEN at the wait's start
L_PRESENT       equ -11                 ; SP_PRESENT at the wait's start
L_STOP_GEN      equ -14                 ; shell's stop generation at the wait's start
L_BYTES         equ 14

                align 4
req_ser         dd 0, 0                 ; +0 the state (rdcu_req_run), +4 ser_rq, linear
ser_rq          times SRQ_SIZE db 0
s14_in          db 0                    ; calls inside this handler
s14_fid         db 'RDCUDOS USB serial port', 0         ; 1Bh's name, a draft (question 417)
s14_rates       dw 110, 150, 300, 600, 1200, 2400, 4800, 9600
s14_frates      dw 19200, 38400, 300, 600, 1200, 2400, 4800, 9600

int14:  jmp short .go
        db 0, 0, 0, 0
        dw 1954h                        ; offset 6: the FOSSIL signature
        db 1Bh                          ; offset 8: the highest function
.go:    pushf                          ; chaining needs the live flags at entry
        test byte [cs:ser_area+SA_FLAGS], SAF_NOSER
        jnz .chain
        push bx
        call s14_any
        jc .ours
        test dh, dh
        jnz .nob
        mov bx, ser_area+SA_PORTS
.f:     cmp byte [cs:bx+SP_COM], 0
        je .n
        push ax
        mov al, dl
        inc al
        cmp al, [cs:bx+SP_COM]
        pop ax
        je .mine
.n:     add bx, SER_PB
        cmp bx, ser_area+SA_PORTS+SER_N*SER_PB
        jb .f
.nob:   pop bx
.chain: cmp word [cs:old14], 0
        jne .forward
        cmp word [cs:old14+2], 0
        jne .forward
        popf
        mov ah, 80h                     ; no BIOS handler for this port
        iret
.forward:
        popf
        jmp far [cs:old14]
.mine:  cmp dl, 4                       ; COM1 to COM4: the BIOS's entry is asked now
        jae .numbered
        push ds
        push si
        xor si, si
        mov ds, si
        mov si, dx
        shl si, 1
        cmp word [si+0400h], 0
        pop si
        pop ds
        jne .nob
.numbered:
%if RDCU_API_V09
        cmp byte [cs:s14_in], 0
        je .normal
        test byte [cs:bx+SP_FE], SPF_OWNED
        jnz .owned
        test byte [cs:s14_in], 80h
        jz .ours
        jmp s14_owned.reply
.normal:
        call s14_numbered
        test byte [cs:bx+SP_FE], SPF_OWNED
        jz .ours
.owned: jmp s14_owned
%endif
.ours:  push ds
        push es
        pusha
        mov bp, sp
        sub sp, L_BYTES
        mov si, bx                      ; SI: the port's block, BP: the frame, DS: CS
        mov ax, [bp+F_OBX]
        mov [bp+F_BX], ax
        push cs
        pop ds
        mov word [bp+L_NOWAIT], 1       ; also clears L_TIMED
        cmp byte [s14_in], 0            ; a call inside a pass of this handler's
        jne .nw
        cmp byte [busy], 0              ; the image entered
        jne .nw
        cmp byte [api_busy], 0          ; a request being run: the interface's call,
        jne .nw
        cmp word [req_dos], 0           ; a device request, an INT 13h transfer
        jne .nw
        cmp word [req_i13], 0
        jne .nw
        cmp byte [in13], 0             ; the previous BIOS disk handler is still active
        jne .nw
        ; The stop's own calls can pass rdcu_gate with interrupts enabled.
        cmp byte [stop_run], 0
        jne .nw
        cmp byte [ho_on], 0
        je .nho
        test byte [ser_area+SA_FLAGS], SAF_WIN
        jz .nw
.nho:   cmp byte [rst_on], 0
        jne .nw
        mov byte [bp+L_NOWAIT], 0
.nw:    inc byte [s14_in]
        call s14_open
        mov bl, [bp+F_AX+1]
        cmp bl, 1Bh
        ja .bad
        xor bh, bh
        shl bx, 1
%if RDCU_API_V09
        push ds
        push si
%endif
        call [s14_tab+bx]
%if RDCU_API_V09
        pop si
        pop ds
        call s14_mark
%endif
.out:
%if RDCU_API_V09
        cli
%endif
        dec byte [s14_in]
%if RDCU_API_V09
        cmp byte [s14_session], 0
        je .leave
        call s14_tick
.leave:
%endif
        mov sp, bp
        popa
        pop es
        pop ds
        add sp, 4                       ; caller BX and the saved entry flags
        iret
.bad:   mov word [bp+F_AX], 0FFFFh
        jmp .out

; CF set, BX a port in FOSSIL mode: AH is one of FSC-0015's functions that name no
; port (07h, 0Dh, 0Eh, 11h to 13h, 15h, 16h; 11h has the cursor in DX, 16h a far
; address in ES:DX), served whatever DX holds while one of these ports is in FOSSIL
; mode (question 845)
s14_any:
        push ax
        mov al, ah
        cmp al, 07h
        je .k
        cmp al, 16h
        je .k
        cmp al, 0Dh
        je .k
        cmp al, 0Eh
        je .k
        cmp al, 11h
        jb .no
        cmp al, 13h
        jbe .k
        cmp al, 15h
        jne .no
.k:     mov bx, ser_area+SA_PORTS
.l:
%if RDCU_API_V09
        test byte [cs:bx+SP_FE], SPF_OWNED
        jnz .next
%endif
        test byte [cs:bx+SP_FE], SPF_FOSSIL
        jnz .y
.next:
        add bx, SER_PB
        cmp bx, ser_area+SA_PORTS+SER_N*SER_PB
        jb .l
.no:    pop ax
        clc
        ret
.y:     pop ax
        stc
        ret

s14_tab dw s14_init, s14_send, s14_recv, s14_stat, s14_finit, s14_ctl, s14_dtr, s14_timer
        dw s14_flush, s14_purgeo, s14_purgei, s14_sendnw, s14_peek, s14_kpeek, s14_kread, s14_flow
        dw s14_ctlc, s14_curset, s14_curget, s14_wransi, s14_none, s14_wrbios, s14_tchain, s14_none
        dw s14_rdblk, s14_wrblk, s14_break, s14_info

; ---- helpers: DS = CS, SI the port's block, BP the frame; each keeps SI and BP ----

; The session: opened by the port's first call of any function, DTR and RTS raised
; and counted, so that the image sends them at its next pass (S3: WINUSB raises them
; without counting, and a program that begins with a send raises no DTR).
s14_open:
        test byte [si+SP_FE], SPF_OPEN
        jnz .r
        or byte [si+SP_FE], SPF_OPEN
        or byte [si+SP_MCR], 3
        inc word [si+SP_SEQ]
.r:     ret

; The fields changed: counted after they were written, and a pass made.
s14_changed:
        inc word [si+SP_SEQ]
        ; fall through
; One pass of the image's worker for this port. CF set: none was made (L_NOWAIT, the
; gate, or the request not served).
s14_pass:
        cmp byte [bp+L_NOWAIT], 0
        jne .no
        push ecx                        ; pusha keeps CX only; the caller's ECX is kept whole
        pusha
        ; While Windows' driver runs the worker no pass is asked of the image: the
        ; wait is looked at, and interrupts are open for a moment.
        cmp byte [cs:ho_on], 0
        je .image
        test byte [cs:ser_area+SA_FLAGS], SAF_WIN
        jz .image
        call s14_wait_check
        jc .out
        ; No pass is under way here: a machine closed in this window leaves no
        ; count behind that would deny the others a wait.
        mov al, 0
        test byte [cs:s14_in], 7Fh
        jz .open
        mov al, 1
.open:  sub [cs:s14_in], al
        sti
.window:
        nop
        cli
        add [cs:s14_in], al
        clc
        jmp .out
.image: cmp word [req_ser], 0
        je .new
        push si
        call .run                       ; let the old pass retire before reusing its request
        pop si
        cmp word [req_ser], 0
        jne .held
.new:   call s14_wait_check
        jc .out
        call s14_publish
        call .run
        cmp word [ser_rq+SRQ_STATUS], 0
        je .out
.held:  stc
.out:   popa
        pop ecx
        ret
.no:    stc
        ret
.run:   xor di, di
        cmp byte [bp+L_TIMED], 0
        je .call
        mov bx, si
        mov di, s14_pass_check
.call:  mov si, req_ser
        mov ecx, RDCU_TA_SER
        sti
        call rdcu_req_run.serial
        cli
        ret

s14_publish:
        mov word [ser_rq+SRQ_STATUS], 0FFFFh
        call s14_index
        mov [ser_rq+SRQ_PORT], al
        mov ax, ser_area
        call s14_lin
        mov [ser_rq+SRQ_AREA], ax
        mov [ser_rq+SRQ_AREA+2], dx
        mov ax, ser_rq
        call s14_lin
        mov [req_ser+4], ax
        mov [req_ser+6], dx
        mov word [ser_rq+SRQ_OP], SRQ_PASS
        mov word [req_ser], 1          ; the high word stays zero in every state
        ret

s14_index:
        mov ax, si
        sub ax, ser_area+SA_PORTS
        mov cl, 6
        shr ax, cl
        ret

%if RDCU_API_V09
s14_mark:
        test byte [si+SP_PRESENT], 1
        jz .done
        call s14_index
        mov cl, al
        mov al, 1
        shl al, cl
        or [s14_pending], al
.done:  ret
%endif

; The serial loop holds the request in SI and the waiting port in BX.
s14_pass_check:
        xchg si, bx
        call s14_wait_check
        xchg si, bx
        ret

s14_wait_check:
        cmp byte [bp+L_TIMED], 0
        je .r
        call s14_wait_live
        jc .r
        cmp byte [bp+L_TIMED], 1
        je s14_toover
        clc
.r:     ret

; DX:AX the linear address of CS:AX
s14_lin:
        push cx
        push bx
        mov bx, ax
        mov ax, cs
        mov dx, ax
        mov cl, 4
        shl ax, cl
        mov cl, 12
        shr dx, cl
        add ax, bx
        adc dx, 0
        pop bx
        pop cx
        ret

; CF set: the device is not there, or went or came since the wait began (L_GEN)
s14_gone:
        push ax
        test byte [si+SP_PRESENT], 1
        jz .g
        mov al, [si+SP_GEN]
        cmp al, [bp+L_GEN]
        jne .g
        pop ax
        clc
        ret
.g:     pop ax
        stc
        ret

; The wait's start: the generation kept and the BIOS's time-out set, from the byte
; at 40:7Ch and on for COM1 to COM4, 18 ticks a unit, 1 where it is 0 or there is
; no byte.
s14_tostart:
        push ax
        push bx
        push ds
        mov ax, [si+SP_PRESENT]
        mov [bp+L_PRESENT], ax
        mov ax, [stop_gen]
        mov [bp+L_STOP_GEN], ax
        mov byte [bp+L_TIMED], 2
        mov byte [bp+L_TXWAIT], 0
        test byte [si+SP_FE], SPF_FOSSIL
        jnz .out
        dec byte [bp+L_TIMED]
        xor ax, ax
        mov ds, ax
        mov al, 1
        mov bx, [bp+F_DX]
        cmp bx, 4
        jae .s
        mov al, [bx+047Ch]
        test al, al
        jnz .s
        mov al, 1
.s:     mov ah, 18
        mul ah
        mov [bp+L_LEFT], ax
        mov ax, [046Ch]
        mov [bp+L_LAST], ax
        mov ax, [046Eh]
        mov [bp+L_LAST+2], ax
.out:   pop ds
        pop bx
        pop ax
        ret

; CF set: the time-out ran out. The ticks since the last look are the whole count's
; difference (interrupts are off here, so the two words are one reading); a count
; that went back (midnight, or a program that set it) counts as one tick, so that
; the wait neither ends early nor stays.
s14_toover:
        push ax
        push dx
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [046Ch]
        mov dx, [046Eh]
        pop ds
        push ax
        push dx
        sub ax, [bp+L_LAST]
        sbb dx, [bp+L_LAST+2]
        pop word [bp+L_LAST+2]
        pop word [bp+L_LAST]
        jnc .fwd
        mov ax, 1                       ; went back
        xor dx, dx
.fwd:   test dx, dx
        jnz .over
        cmp ax, [bp+L_LEFT]
        jae .over
        sub [bp+L_LEFT], ax
        pop dx
        pop ax
        clc
        ret
.over:  mov word [bp+L_LEFT], 0
        pop dx
        pop ax
        stc
        ret

; A stopped transmitter ends a wait like removal, even with a pass
; still taken. A receive wait checks presence and both generations.
s14_wait_live:
        test byte [bp+L_PRESENT], 1
        jz .stopped
        call s14_same_attachment
        jc .r
        cmp byte [bp+L_TXWAIT], 0
        je .ok
        test byte [si+SP_TXBUSY], SPT_HALTED
        jz .ok
.stopped:
        stc
.r:     ret
.ok:    clc
        ret

; An unchanged empty port can answer, but a later attachment owns
; its own status and acknowledgement banks.
s14_same_attachment:
        push ax
        mov ax, [si+SP_PRESENT]
        cmp ax, [bp+L_PRESENT]
        jne .changed
        mov ax, [stop_gen]
        cmp ax, [bp+L_STOP_GEN]
        je .same
.changed:
        stc
.same:  pop ax
        ret

; AH: the line status. Bit 0 a byte to read, bits 1 to 4 the errors the device
; reported since the last answer, bit 5 room to send, bit 6 all sent; in FOSSIL
; mode only bits 0, 1, 5 and 6, FSC-0015's. Keeps every other register.
s14_lsr:
        push cx
        xor ah, ah
        push bx
        xor bx, bx                      ; BX: the error's channel, CL its bit (02h to 10h)
        mov cl, 2
.e:     mov ch, [si+SP_LSRCNT+bx]
        cmp ch, [si+SP_LSRACK+bx]
        je .en
        mov [si+SP_LSRACK+bx], ch
        or ah, cl
.en:    shl cl, 1
        inc bx
        cmp bx, 4
        jb .e
        pop bx
        call s14_ring_bits
        pop cx
        ret

; AH: the bits the rings give (data to read, room to send, all sent), with no
; status bank read; in FOSSIL mode the bits FSC-0015 has.
s14_ring_bits:
        push cx
        mov cx, [si+SP_RXWR]
        cmp cx, [si+SP_RXRD]
        je .nd
        or ah, 01h
.nd:    mov cx, [si+SP_TXWR]
        sub cx, [si+SP_TXRD]
        cmp cx, SER_TX
        jae .full
        or ah, 20h
.full:  test cx, cx
        jnz .x
        cmp byte [si+SP_TXBUSY], 0
        jne .x
        or ah, 40h
.x:     test byte [si+SP_FE], SPF_FOSSIL
        jz .r
        and ah, 63h
.r:     pop cx
        ret

; AL: the modem status in the 8250's layout, the lines in bits 4 to 7 and in bits 0
; to 3 whether each changed (RI: ended) since the last answer, from the image's counts
; of the changes, so that a change and its change back between two calls are both
; seen; none with no device, the counts taken as answered; in FOSSIL mode bit 3
; always set, as FSC-0015 asks.
s14_msr:
        push bx
        push cx
        mov al, [si+SP_MSR]
        and al, 0F0h
        test byte [si+SP_PRESENT], 1
        jnz .p
        xor al, al
.p:     xor bx, bx                      ; BX: the line's index, CL its bit
        mov cl, 1
.l:     mov ch, [si+SP_MSRCNT+bx]
        cmp ch, [si+SP_MSRACK+bx]
        je .n
        mov [si+SP_MSRACK+bx], ch
        test byte [si+SP_PRESENT], 1
        jz .n
        or al, cl
.n:     shl cl, 1
        inc bx
        cmp bx, 4
        jb .l
        pop cx
        test byte [si+SP_FE], SPF_FOSSIL
        jz .r
        or al, 08h
.r:     pop bx
        ret

; AX: the status, as 03h answers it
s14_ax:
        call s14_msr
        jmp s14_lsr

; AL into the transmit ring: the byte written, then the count. CF set: no room.
s14_put:
        push bx
        push cx
%if RDCU_API_V09
        call s14_reset_pending
        jne .full
%endif
        mov cx, [si+SP_TXWR]
        mov bx, cx
        sub cx, [si+SP_TXRD]
        cmp cx, SER_TX
        jae .full
        and bx, SER_TX - 1
        add bx, [si+SP_TXOFF]
        mov [ser_area+bx], al
        inc word [si+SP_TXWR]
        pop cx
        pop bx
        clc
        ret
.full:  pop cx
        pop bx
        stc
        ret

; AL from the receive ring: the byte read, then the count. CF set: none.
s14_get:
        push bx
%if RDCU_API_V09
        call s14_reset_pending
        jne .none
%endif
        mov bx, [si+SP_RXRD]
        cmp bx, [si+SP_RXWR]
        je .none
        and bx, SER_RX - 1
        add bx, [si+SP_RXOFF]
        mov al, [ser_area+bx]
        inc word [si+SP_RXRD]
        pop bx
        clc
        ret
.none:  pop bx
        stc
        ret

; A pass where the image is not sending, so that what was put goes out now
s14_kick:
        test byte [si+SP_TXBUSY], SPT_BUSY
        jne .r
        call s14_pass
.r:     ret

; The worker can finish the purge on a later pass. Publish the boundary
; before counting the purge so it leaves any bytes accepted meanwhile.
s14_txpurge:
        mov ax, [si+SP_TXWR]
        mov [si+SP_TXPURGE_END], ax
%if RDCU_API_V09
        push dx
        mov al, [si+SP_TAKENTX]
        mov dl, [si+SP_APPLIEDTX]
        mov dh, [si+SP_PURGETX]
        call s14_purge_count
        mov [si+SP_PURGETX], dh
        pop dx
%else
        inc byte [si+SP_PURGETX]
%endif
        ret
s14_rxpurge:
        mov ax, [si+SP_RXWR]
        mov [si+SP_RXRD], ax
%if RDCU_API_V09
        push dx
        mov al, [si+SP_TAKENRX]
        mov dl, [si+SP_APPLIEDRX]
        mov dh, [si+SP_PURGERX]
        call s14_purge_count
        mov [si+SP_PURGERX], dh
        pop dx
%else
        inc byte [si+SP_PURGERX]
%endif
        ret

%if RDCU_API_V09
; Keep an unused count for a reset behind a captured boundary. At the
; limit, another publication can replace the uncaptured boundary.
s14_reset_pending:
        push ax
        mov ax, [si+SP_RESET]
        cmp ax, [si+SP_RESETACK]
        pop ax
        ret

s14_purge_count:
        sub dl, dh
        cmp dl, 2
        ja .advance
        test dl, dl
        jz .advance
        cmp al, dh
        jne .done
        cmp dl, 1
        je .done
.advance:
        inc dh
.done:  ret
%endif

; ---- the functions: the caller's registers in the frame ----

; 00h: the line: AL bits 7 to 5 the rate (FOSSIL mode: 000 19200, 001 38400), 4 and
; 3 the parity, 2 the stop bits, 1 and 0 the data bits. AX: the status.
s14_init:
        mov al, [bp+F_AX]
        mov bl, al
        mov cl, 5
        shr bl, cl
        xor bh, bh
        shl bx, 1
        mov cx, [s14_rates+bx]
        test byte [si+SP_FE], SPF_FOSSIL
        jnz .f
        mov byte [si+SP_FLOW], 0       ; BIOS initialisation releases a FOSSIL hold
        jmp .b
.f:     mov cx, [s14_frates+bx]
.b:     mov [si+SP_BAUD], cx
        mov word [si+SP_BAUD+2], 0
        mov cl, al
        and cl, 3
        add cl, 5
        mov [si+SP_DATA], cl
        xor cl, cl
        test al, 4
        jz .st
        mov cl, 2
        test al, 3
        jnz .st
        mov cl, 1                       ; 5 data bits: one and a half
.st:    mov [si+SP_STOP], cl
        mov cl, al
        shr cl, 1
        shr cl, 1
        shr cl, 1
        and cl, 3
        xor ch, ch                      ; 00 and 10: none
        cmp cl, 1
        jne .pe
        mov ch, 1                       ; odd
.pe:    cmp cl, 3
        jne .ps
        mov ch, 2                       ; even
.ps:    mov [si+SP_PARITY], ch
%if RDCU_API_V09
        mov cx, [si+SP_LINEGEN]
        cmp cx, [si+SP_LINEACK]
        jne .pending
        inc word [si+SP_LINEGEN]
.pending:
%endif
        call s14_changed
        jmp s14_stat

; 01h: AL sent. BIOS mode: room waited for up to the time-out, AH the line status
; (bit 7 when it ran out), AL kept. FOSSIL mode: until there is room, AX the status.
; Either ends at once, AH bit 7, where the device is not there or goes (S2),
; or where no pass can be made.
s14_send:
        call s14_tostart
        call s14_gone
        jc .to
.l:     mov al, [bp+F_AX]
        call s14_put
        jnc .ok
        mov byte [bp+L_TXWAIT], 1
        call s14_wait
        jnc .l
.to:    call s14_same_attachment
        jnc .tod
        call s14_ring_ah
        jmp s14_send_al
.tod:   call s14_lsr
        or ah, 80h
        jmp .st
.ok:    mov byte [bp+L_TXWAIT], 0
        call s14_kick
        call s14_same_attachment
        jc .accepted
        call s14_lsr
.st:    test byte [si+SP_FE], SPF_FOSSIL
        jz .bios
        call s14_msr
        mov [bp+F_AX], al
.bios:  mov [bp+F_AX+1], ah
        ret
.accepted:
        cmp byte [bp+L_TIMED], 2
        jne .bios_ok
        mov byte [bp+F_AX], 8
.bios_ok:
        mov byte [bp+F_AX+1], 0
        ret

; The wait's attachment is gone or was replaced. No status bank is read, so that a call
; that did not serve an attachment acknowledges none of its events. Where the port is
; not there, or a stop took it: the rings' line status and bit 7 (bit 0 where a byte was
; published as the stop began). Where it is there under another generation: bit 7 alone.
; A FOSSIL send's AL is the modem status of no device, bit 3 (FSC-0015).
s14_send_al:
        mov [bp+F_AX+1], ah
        test byte [si+SP_FE], SPF_FOSSIL
        jz .r
        mov byte [bp+F_AX], 08h
.r:     ret

s14_ring_ah:
        mov ax, [si+SP_PRESENT]
        cmp [bp+L_PRESENT], ax
        mov ah, 0
        je .bits
        test al, 1
        jnz .done
.bits:  call s14_ring_bits
.done:  or ah, 80h
        ret

; 02h: a byte into AL. BIOS mode: up to the time-out, AH the line's errors, or the
; line status with bit 7 when none came. FOSSIL mode: until one comes, AH 0; a
; removal, or no pass possible, ends it with AH bit 7 (S2).
s14_recv:
        call s14_tostart
.l:     call s14_get
        jnc .ok
        call s14_wait
        jnc .l
.to:    call s14_same_attachment
        jnc .tod
        call s14_ring_ah
        mov [bp+F_AX+1], ah
        ret
.tod:   call s14_lsr
        or ah, 80h
        mov [bp+F_AX+1], ah
        ret
.ok:    mov [bp+F_AX], al
        xor ah, ah
        test byte [si+SP_FE], SPF_FOSSIL
        jnz .f
        call s14_lsr
        and ah, 1Eh
.f:     mov [bp+F_AX+1], ah
        ret

; The ring was empty or full. A pass that completed at the deadline still
; gets one look at the ring, but a replaced device never serves the old call.
s14_wait:
        call s14_pass
        jc .r
        call s14_wait_live
.r:     ret

; 03h: AH the line status, AL the modem status
s14_stat:
        call s14_ax
        mov [bp+F_AX], ax
        ret

; 04h: FOSSIL's initialisation, never busy: on a session opened by an earlier call
; too, both rings emptied (S6), the flow control cleared, DTR raised with RTS as it
; was, the line kept. AX 1954h, BL the highest function, BH the revision, 5.
s14_finit:
        call s14_rxpurge
        call s14_txpurge
        mov byte [si+SP_FLOW], 0
        mov byte [si+SP_BRK], 0         ; FSC-0015: an initialisation ends a break
        or byte [si+SP_MCR], 1
        or byte [si+SP_FE], SPF_FOSSIL
        call s14_changed
        mov word [bp+F_AX], 1954h
        mov word [bp+F_BX], 051Bh
        ret

; 05h: FOSSIL mode: back to BIOS mode, the session and the lines left; FOSSIL's own
; flow control stays so ending a break cannot release a hold the device asked for.
; Only the end of a break is counted and sent (record 0016, section 12.3).
; BIOS mode: the PS/2 BIOS's modem control: AL 0 the lines into BL, 1 BL's set; AX
; the status.
s14_ctl:
        test byte [si+SP_FE], SPF_FOSSIL
        jz .ps2
        and byte [si+SP_FE], ~SPF_FOSSIL
        cmp byte [si+SP_BRK], 0
        je .r
        mov byte [si+SP_BRK], 0
        jmp s14_changed
.r:     ret
.ps2:   cmp byte [bp+F_AX], 1
        je .wr
        mov al, [si+SP_MCR]
        and al, 3
        mov [bp+F_BX], al
        jmp s14_stat
.wr:    mov al, [bp+F_BX]
        and al, 3
        mov [si+SP_MCR], al
        call s14_changed
        jmp s14_stat

; 06h: DTR, AL 1 raised, 0 dropped
s14_dtr:
        and byte [si+SP_MCR], ~1
        test byte [bp+F_AX], 1
        jz .c
        or byte [si+SP_MCR], 1
.c:     jmp s14_changed

; 07h: the timer: AL its interrupt, AH its ticks a second, DX the milliseconds a tick
s14_timer:
        mov word [bp+F_AX], 121Ch
        mov word [bp+F_DX], 55
        ret

; 08h: until all was sent, or the transmitter stopped or went away
s14_flush:
        mov byte [bp+L_TIMED], 2
        mov byte [bp+L_TXWAIT], 1
        mov ax, [si+SP_PRESENT]
        mov [bp+L_PRESENT], ax
        mov ax, [stop_gen]
        mov [bp+L_STOP_GEN], ax
        call s14_gone
        jc .fail
.l:     mov ax, [si+SP_TXWR]
        cmp ax, [si+SP_TXRD]
        jne .w
        cmp byte [si+SP_TXBUSY], 0
        je .x
.w:     call s14_wait
        jnc .l
.fail:  test byte [si+SP_FE], SPF_FOSSIL
        jnz .x
        or byte [bp+F_AX+1], 80h
.x:     ret

; 09h, 0Ah: the transmit side, the receive side purged, the core's too
s14_purgeo:
        call s14_txpurge
        jmp s14_changed
s14_purgei:
        call s14_rxpurge
        jmp s14_changed

; 0Bh: AL sent without waiting: AX 1 taken, 0 not
s14_sendnw:
        mov al, [si+SP_GEN]
        mov [bp+L_GEN], al
        mov al, [bp+F_AX]
        mov word [bp+F_AX], 0
        call s14_gone
        jc .x
        call s14_put
        jc .x
        mov word [bp+F_AX], 1
        call s14_kick
.x:     ret

; 0Ch: the next byte left in the ring, AH 0; AX FFFFh where none, after one pass
s14_peek:
%if RDCU_API_V09
        call s14_reset_pending
        jne .pass
%endif
        mov bx, [si+SP_RXRD]
        cmp bx, [si+SP_RXWR]
        jne .y
.pass:  call s14_tostart
        mov byte [bp+L_TIMED], 0
        call s14_pass
        call s14_same_attachment
        jc .empty
%if RDCU_API_V09
        call s14_reset_pending
        jne .empty
%endif
        mov bx, [si+SP_RXRD]
        cmp bx, [si+SP_RXWR]
        jne .y
.empty: mov word [bp+F_AX], 0FFFFh
        ret
.y:     and bx, SER_RX - 1
        add bx, [si+SP_RXOFF]
        mov al, [ser_area+bx]
        xor ah, ah
        mov [bp+F_AX], ax
        ret

; 0Dh, 0Eh: the keyboard, without and with a wait
s14_kpeek:
        mov ah, 01h
        int 16h
        jnz .k
        mov ax, 0FFFFh
.k:     mov [bp+F_AX], ax
        ret
s14_kread:
        xor ah, ah
        int 16h
        mov [bp+F_AX], ax
        ret

; 0Fh: the flow control, AL bit 0 XON and XOFF obeyed when sending, bit 1 CTS and
; RTS, bit 3 XON and XOFF sent when receiving: kept as given, each direction its
; own bit, for the core's flow logic (S5: WINUSB folds both directions into one bit
; for the chip)
s14_flow:
        mov al, [bp+F_AX]
        and al, 0Bh
        mov [si+SP_FLOW], al
        jmp s14_changed

; 10h: Ctrl+C and Ctrl+K are not looked for: AX 0, none seen
s14_ctlc:
        mov word [bp+F_AX], 0
        ret

; 11h, 12h: the cursor, DH the row and DL the column; 13h a character through DOS's
; INT 29h; 15h through the BIOS
s14_curset:
        mov dx, [bp+F_DX]
        mov ah, 02h
        xor bh, bh
        int 10h
        ret
s14_curget:
        mov ah, 03h
        xor bh, bh
        int 10h
        mov [bp+F_DX], dx
        ret
s14_wransi:
        mov al, [bp+F_AX]
        int 29h
        ret
s14_wrbios:
        mov al, [bp+F_AX]
        mov ah, 0Eh
        mov bx, 7
        int 10h
        ret

; 16h: the timer chain is not offered: AX FFFFh
s14_tchain:
        mov word [bp+F_AX], 0FFFFh
        ret

; 14h (the watchdog), 17h (a restart): nothing done
s14_none:
        ret

; 18h: up to CX bytes to ES:DI, AX the bytes read; the read count written once,
; after the bytes, across the ring's end in two runs
s14_rdblk:
%if RDCU_API_V09
        mov word [bp+F_AX], 0
        call s14_reset_pending
        jnz .x
%endif
        mov di, [bp+F_DI]
        mov cx, [bp+F_CX]
        mov dx, [si+SP_RXWR]
        sub dx, [si+SP_RXRD]            ; DX: the bytes in the ring
        cmp cx, dx
        jbe .n
        mov cx, dx
.n:     mov [bp+F_AX], cx
        jcxz .x
        mov bx, [si+SP_RXRD]
        cld
.l:     push bx
        and bx, SER_RX - 1
        mov dx, SER_RX
        sub dx, bx                      ; DX: the bytes to the ring's end
        add bx, [si+SP_RXOFF]
        cmp dx, cx
        jbe .run
        mov dx, cx
.run:   push si
        push cx
        lea si, [ser_area+bx]
        mov cx, dx
        rep movsb
        pop cx
        pop si
        pop bx
        add bx, dx
        sub cx, dx
        jnz .l
        mov [si+SP_RXRD], bx
.x:     ret

; 19h: up to CX bytes from ES:DI, as many as there is room for; AX the bytes taken;
; the write count written once, after the bytes; nothing where the device is not
; there
s14_wrblk:
        mov word [bp+F_AX], 0
%if RDCU_API_V09
        call s14_reset_pending
        jnz .x
%endif
        mov al, [si+SP_GEN]
        mov [bp+L_GEN], al
        call s14_gone
        jc .x
        mov cx, [bp+F_CX]
        mov dx, SER_TX
        sub dx, [si+SP_TXWR]
        add dx, [si+SP_TXRD]            ; DX: the room
        cmp cx, dx
        jbe .n
        mov cx, dx
.n:     mov [bp+F_AX], cx
        jcxz .x
        push es
        pop ds                          ; DS: the caller's buffer, ES: CS
        push cs
        pop es
        mov bx, [cs:si+SP_TXWR]
        mov ax, [bp+F_DI]
        cld
.l:     push bx
        and bx, SER_TX - 1
        mov dx, SER_TX
        sub dx, bx
        add bx, [cs:si+SP_TXOFF]
        cmp dx, cx
        jbe .run
        mov dx, cx
.run:   push si
        push cx
        lea di, [ser_area+bx]
        mov si, ax
        mov cx, dx
        rep movsb
        mov ax, si
        pop cx
        pop si
        pop bx
        add bx, dx
        sub cx, dx
        jnz .l
        mov [cs:si+SP_TXWR], bx
        push cs
        pop ds
        mov es, [bp+F_ES]
        call s14_kick
.x:     ret

; 1Ah: a break, AL 1 begun, 0 ended
s14_break:
        mov al, [bp+F_AX]
        and al, 1
        mov [si+SP_BRK], al
        jmp s14_changed

; 1Bh: the driver's information, at most CX bytes of it to ES:DI, AX the bytes
; given: its size (19), FOSSIL 5.0, the name's far address, each ring's size and
; room, 80 by 25, and the line as set (S4: WINUSB always gives 9,600 8N1)
s14_info:
        sub sp, 20
        mov bx, sp
        mov word [ss:bx], 19
        mov word [ss:bx+2], 0005h
        mov word [ss:bx+4], s14_fid
        mov [ss:bx+6], cs
        mov word [ss:bx+8], SER_RX
        mov ax, [si+SP_RXRD]
        sub ax, [si+SP_RXWR]
        add ax, SER_RX
        mov [ss:bx+10], ax
        mov word [ss:bx+12], SER_TX
        mov ax, [si+SP_TXRD]
        sub ax, [si+SP_TXWR]
        add ax, SER_TX
        mov [ss:bx+14], ax
        mov word [ss:bx+16], 1950h      ; 80 by 25
        call s14_code
        mov [ss:bx+18], al
        mov cx, [bp+F_CX]
        cmp cx, 19
        jbe .c
        mov cx, 19
.c:     mov [bp+F_AX], cx
        mov di, [bp+F_DI]
        push si
        push ds
        push ss
        pop ds
        mov si, bx
        cld
        rep movsb
        pop ds
        pop si
        add sp, 20
        ret

; AL: the line as function 00h's AL gives it; the rate's code from the table of the
; port's mode, else from the other's
s14_code:
        push bx
        push cx
        push dx
        mov dx, s14_rates
        mov bx, s14_frates
        test byte [si+SP_FE], SPF_FOSSIL
        jz .t
        xchg dx, bx
.t:     xor al, al
        cmp word [si+SP_BAUD+2], 0
        jne .rt
        mov cx, [si+SP_BAUD]
        call .find
        jnc .rt
        mov bx, dx
        call .find
        jnc .rt
        xor al, al
.rt:    mov cl, 5
        shl al, cl
        mov ah, [si+SP_DATA]
        sub ah, 5
        and ah, 3
        or al, ah
        cmp byte [si+SP_STOP], 0
        je .p
        or al, 04h
.p:     mov ah, [si+SP_PARITY]
        cmp ah, 1
        jne .e
        or al, 08h
.e:     cmp ah, 2
        jne .x
        or al, 18h
.x:     pop dx
        pop cx
        pop bx
        ret
; CX the rate looked for in the 8 words at BX: AL its index, CF set where it is not
.find:  xor al, al
.fl:    cmp cx, [bx]
        je .ff
        add bx, 2
        inc al
        cmp al, 8
        jb .fl
        stc
        ret
.ff:    clc
        ret

; INIT's: the COM numbers (question 411). The first is /COM:n, or 1; a number from 1
; to 4 whose word at 40:00h is not 0 is the BIOS's and is passed over; the table is
; neither read again here nor written. Every register kept.
%if RDCU_API_V09
; Record 0016, section 14.4. The shell owns these rows and publishes the
; image-facing reset only with interrupts masked.
SO_LIVE         equ 0
SO_ENDED        equ 4
SO_ROOT         equ 8
SO_RESERVED     equ 10
SO_GEN          equ 12
SO_REASON       equ 13
SO_BITS         equ 14
SO_READY        equ 15
SO_MIRROR       equ 16
SO_LAST         equ 24
SO_CHANNELS     equ 32
SO_TXCORE       equ 40
SO_TXFLIGHT     equ 42
SO_TXEND       equ 44
SO_FLOW         equ 46
SO_GATES        equ 47
SO_RESETTAKEN   equ 48                  ; reset count the image's snapshot holds
SO_CONTROL      equ 50                  ; DCB staged, re-take, parity check, first gates passed
SO_MANUAL       equ 51
SO_DCB          equ 52                  ; flow, characters and watermarks
SO_ROOM         equ 60                  ; USER capacity and free space
SO_CONTEST_AT   equ 64
SO_REMOVAL      equ 68                  ; image latches loss, shell consumes it
SO_CURSOR       equ 70                  ; next MCB for the held contest
SO_PLANNED      equ 69                  ; controller reached planned Gone
SO_BYTES        equ 72
SO_HELD         equ 1
SO_CONTEST      equ 2
SO_CLOSE        equ 4
s14_serial      dd 0                    ; last cookie, its low byte is replaced
s14_pending     db 0
s14_session     db 0
s14_tick_seen   dd 0
s14_ceiling     dw 0
s14_walk_ptr    dw RDCU_SERXFER_STAGE_END, 0
S14_ARENA_STEPS equ 4
s14_psp         dd 0

; BX names the numbered port. The portless scan and BIOS check have
; already run. Leave the interrupt frame untouched.
s14_owned:
        push eax
        push ds
        push cs
        pop ds
        call s14_row
        call s14_contest
        pop ds
        pop eax
.reply: pop bx
        popf
        cmp ah, 2
        je .recv
        jb .stat
        cmp ah, 3
        je .stat
        cmp ah, 0Bh
        je .zero
        cmp ah, 0Ch
        je .bad
        cmp ah, 10h
        je .zero
        cmp ah, 16h
        je .bad
        cmp ah, 18h
        je .zero
        cmp ah, 19h
        je .zero
        cmp ah, 1Bh
        ja .bad
        je .zero
        iret
.recv:  mov ah, 80h
        iret
.stat:  mov ax, 8008h
        iret
.zero:  xor ax, ax
        iret
.bad:   mov ax, 0FFFFh
        iret

s14_numbered:
        pusha
        push ds
        push cs
        pop ds
        mov si, bx
        call s14_row
        mov al, [bx+SO_BITS]
        or al, [bx+SO_REMOVAL]
        or al, [bx+SO_PLANNED]
        test byte [si+SP_FE], SPF_OWNED
        jnz .consume
        test al, al
        jz .done
.consume:
        pushad
        call s14_observe
        popad
.done:  pop ds
        popa
        ret

; Consume evidence in removal, stop order. The closed baseline belongs
; to the first usable attachment, even when both edges precede a call.
s14_observe:
        xor ax, ax
        xchg ax, [bx+SO_REMOVAL]
        test al, al
        jnz .lost
        cmp dword [bx+SO_LIVE], 0
        je .close
        test ah, ah
        jnz .stop
        cmp byte [stop_run], 0
        jne .close
        mov al, [si+SP_GEN]
        cmp al, [bx+SO_GEN]
        je .close
.lost:  mov al, RDCU_SERXFER_LIFE_ABSENT
        mov [bx+SO_REASON], al
        jmp short .end
.stop:  xor al, al
.end:   call s14_end
        jz .close
        mov byte [bx+SO_BITS], SO_CLOSE
.close: test byte [bx+SO_BITS], SO_CLOSE
        jz .done
        cmp byte [si+SP_PRESENT], 0
        je .done
        xor al, al
        mov [bx+SO_BITS], al
        jmp s14_reset
.done:  ret

; DS=CS, BX initially names the 64-byte port block. The owner
; stride is one eighth larger.
s14_row:
        sub bx, ser_area+SA_PORTS
        mov ax, bx
        shr ax, 3
        lea bx, [bx+s14_owners]
        add bx, ax
        ret

s14_contest:
        test byte [bx+SO_BITS], SO_CONTEST
        jnz .done
        or byte [bx+SO_BITS], SO_CONTEST
        mov word [bx+SO_CURSOR], 0
        mov eax, [st_irq0]
        mov [bx+SO_CONTEST_AT], eax
.done:  ret

s14_tick:
        cmp byte [cs:s14_in], 0
        jne s14_contest.done
        pushad
        push ds
        push cs
        pop ds
        mov bx, s14_owners
        mov si, ser_area+SA_PORTS
.next:  call s14_observe
        cmp byte [s14_session], 0
        je .contest
        cmp byte [bx+SO_REASON], RDCU_SERXFER_LIFE_AWAY
        jne .session_live
        xor eax, eax
        mov [bx+SO_ENDED], eax
.session_live:
        cmp dword [bx+SO_LIVE], 0
        jne .release
        jmp short .advance
.contest:
        cmp dword [bx+SO_LIVE], 0
        je .advance
        test byte [bx+SO_BITS], SO_CONTEST
        jz .advance
        test byte [bx+SO_BITS], SO_HELD
        jz .elapsed
        mov dx, [bx+SO_ROOT]
        mov al, 1
        call s14_walk
        cmp al, RDCU_E_BADARG
        jne .advance
.dead:
        mov byte [bx+SO_BITS], SO_CONTEST
        mov eax, [st_irq0]
        mov [bx+SO_CONTEST_AT], eax
.elapsed:
        mov eax, [st_irq0]
        sub eax, [bx+SO_CONTEST_AT]
        cmp eax, 92
        jb .advance
.release:
        mov al, RDCU_SERXFER_LIFE_PRESENT
        call s14_end
        xor al, al
        call s14_reset
.advance:
        add si, SER_PB
        add bx, SO_BYTES
        cmp bx, s14_owners+SER_N*SO_BYTES
        jb .next
        mov byte [s14_session], 0
        pop ds
        popad
        ret

; SS:BP holds the staged exchange. SI and BX name the serial
; block and its private row. ES names the validated staging segment.
%macro s14_code_commit 0
s14_xfer:
        mov word [bp-RDCU_REQ_BYTES+RDCU_REQ_RETLEN], RDCU_SERXFER_BYTES
        mov bx, [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG0]
        cmp bx, SER_N
        jae .absent
        imul si, bx, SER_PB
        add si, ser_area+SA_PORTS
        imul bx, bx, SO_BYTES
        add bx, s14_owners
        call .visible
        test ax, ax
        jnz .error
        cmp byte [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG1], RDCU_SERXFER_OP_TAKE
        je .try_take
        test edx, edx
        jz .mismatch
        cmp edx, [bx+SO_LIVE]
        jne .mismatch
        cmp byte [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG1], RDCU_SERXFER_OP_RELEASE
        je .release
        cmp byte [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG1], RDCU_SERXFER_OP_LEASE
        jne .exchange
        mov al, SO_HELD
        sub al, [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG2]
        mov [bx+SO_BITS], al
        jmp .token
.exchange:
        cmp byte [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG1], RDCU_SERXFER_OP_STATUS
        je .status
        call .replay
        call .optional
        call .visible
        test ax, ax
        jnz .error
        cmp [bx+SO_LIVE], edx
        jne .mismatch
        call .replay
        call .controls
        call .move
        call .work
.status:
        and byte [bx+SO_BITS], ~SO_CONTEST
        mov al, [si+SP_MSR]
        mov [bp+RDCU_SERXFER_MODEM], al
        call .channels
        xor ax, ax
        xor cx, cx
.events:
        ror al, 1
        push bx
        add bx, cx
        mov ah, [bx+SO_CHANNELS]
        cmp byte [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG1], RDCU_SERXFER_OP_TRANSFER
        jne .event
        push si
        lea si, [bp+RDCU_SERXFER_ACK_OVERRUN]
        cmp cx, 4
        jb .ack
        lea si, [bp+RDCU_SERXFER_ACK_CTS-4]
.ack:   add si, cx
        mov ch, [ss:si]
        cmp ch, [bx+SO_LAST]
        jne .keep_ack
        mov [bx+SO_MIRROR], ch
.keep_ack:
        xor ch, ch
        pop si
.event: mov [bx+SO_LAST], ah
        cmp ah, [bx+SO_MIRROR]
        pop bx
        je .no_event
        or al, 80h
.no_event:
        inc cx
        cmp cx, 8
        jb .events
        mov ah, al
        and al, 0Fh
        shr ah, 4
        mov [bp+RDCU_SERXFER_LINE_EVENTS], ax
        ; The front end zeroes the reply before the current snapshot is read.
        mov dl, [bx+SO_GATES]
        mov cx, [si+SP_RESET]
        cmp cx, [si+SP_RESETACK]
        jne .status_pending
        mov eax, [bx+SO_TXCORE]
        mov [bp+RDCU_SERXFER_TX_CORE], eax
        mov ax, [si+SP_TXWR]
        sub ax, [bx+SO_TXEND]
        mov [bp+RDCU_SERXFER_TX_RING], ax
        mov al, [bx+SO_FLOW]
        mov [bp+RDCU_SERXFER_FLOW_STATE], al
        jmp .status_gates
.status_pending:
        ; A pending reset has no outcome for this owner's settings.
        and dl, ~(RDCU_SERXFER_GATE_INITIAL_RELEASED | RDCU_SERXFER_GATE_SETTINGS_FAILED)
.status_gates:
        or [bp+RDCU_SERXFER_GATES], dl
        call .counts
.token: mov eax, [bx+SO_LIVE]
        mov [bp+RDCU_SERXFER_OUT_TOKEN], eax
        xor ax, ax
        ret
.try_take:
        test edx, edx
        jz .take_root
        test byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_READY
        jz .mismatch
.take_root:
        push cs
        call s14_far_s14_root
        jc .error
        cmp dword [bx+SO_LIVE], 0
        je .allocate
        push cs
        call s14_far_s14_contest
.mismatch:
        or byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_MISMATCH
        mov ax, RDCU_E_BUSY
        jmp .terminal_work
.allocate:
        ; A take that has already used several slices can commit under
        ; this mask. A short walk may be repeated after an optional pass.
        cmp cx, S14_ARENA_STEPS
        ja .validated
        mov ax, [bp+RDCU_SERXFER_PRESENT]
        push ax
        push word [s14_stops]
        call .optional
        jz .skipped
        ; Keep loss and stop evidence across the visibility check.
        pushf
        push word [bx+SO_REMOVAL]
        call .visible
        pop cx
        test cl, cl
        jnz .drop_take
        test ch, ch
        jnz .away_take
        pop cx
        pop di
        pop dx
        cmp di, [s14_stops]
        jne .away
        test ax, ax
        jnz .error
        test cl, 1
        jnz .mismatch
        cmp dx, [bp+RDCU_SERXFER_PRESENT]
        jne .absent
        push cs
        call s14_far_s14_root
        jc .error
.validated:
        mov ecx, [s14_serial]
.next:
        xor cl, cl
        add ecx, 100h
        jnz .scan
        inc ch
.scan:  mov cl, [bp+RDCU_SERXFER_GENERATION]
        mov ax, s14_owners
        push si
        mov si, ax
.scan_row:
        mov edx, [si+SO_LIVE]
        cmp edx, ecx
        je .skip
        mov edx, [si+SO_ENDED]
        cmp edx, ecx
        je .skip
        add si, SO_BYTES
        cmp si, s14_owners+SER_N*SO_BYTES
        jb .scan_row
        pop si
        mov [bx+SO_GEN], cl
        mov [s14_serial], ecx
        mov [bx+SO_LIVE], ecx
        mov [bp+RDCU_SERXFER_OUT_TOKEN], ecx
        mov ax, [bp+RDCU_SERXFER_ROOT_PSP]
        mov [bx+SO_ROOT], ax
        mov byte [bx+SO_BITS], 0
.new_take:
        mov al, 3
        test byte [si+SP_FE], SPF_OPEN
        jz .open
        mov al, [si+SP_MCR]
        and al, 2
        or al, 1
.open:  mov byte [si+SP_FE], SPF_OPEN | SPF_OWNED
        call .channels
        jmp .reset
.skip:  pop si
        jmp .next
.skipped:
        add sp, 4
        jmp .validated
.drop_take:
        add sp, 6
        jmp .absent
.away_take:
        add sp, 6
        jmp .away
.visible:
        and byte [bp+RDCU_SERXFER_WORK], ~RDCU_SERXFER_WORK_READY
        push cs
        call s14_far_s14_observe
        mov ax, [si+SP_PRESENT]
        mov [bp+RDCU_SERXFER_PRESENT], ax
        mov edx, [bp+RDCU_SERXFER_TOKEN]
        test byte [ser_area+SA_FLAGS], SAF_NOSER
        jnz .hidden
        cmp byte [si+SP_COM], 0
        je .hidden
        test edx, edx
        jz .presence
        cmp edx, [bx+SO_ENDED]
        jne .presence
        cmp byte [bx+SO_REASON], RDCU_SERXFER_LIFE_ABSENT
        je .absent
        cmp byte [bx+SO_REASON], RDCU_SERXFER_LIFE_AWAY
        jne .presence
        cmp dword [bx+SO_LIVE], 0
        jne .presence
        cmp byte [bx+SO_READY], 0
        je .away
        test al, al
        jz .away
        or byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_READY
        cmp byte [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG1], RDCU_SERXFER_OP_TAKE
        jne .away
        mov al, [ho_on]                 ; not so where Windows' driver serves the ports
        test byte [ser_area+SA_FLAGS], SAF_WIN
        jz .nwin
        xor al, al
.nwin:  or al, [ho_owed]
        or al, [v86_owed]
        or al, [rst_on]
        or al, [stop_run]
        jnz .away
        cmp byte [v86_st], 2
        je .away
        jmp short .present
.presence:
        test al, al
        jz .absent
.present:
        mov byte [bp+RDCU_SERXFER_LIFECYCLE], RDCU_SERXFER_LIFE_PRESENT
        xor ax, ax
        ret
.hidden:
        mov word [bp+RDCU_SERXFER_PRESENT], 0
.absent:
        mov byte [bp+RDCU_SERXFER_LIFECYCLE], RDCU_SERXFER_LIFE_ABSENT
        mov ax, RDCU_E_NODEV
        jmp .terminal_work

.away:  mov byte [bp+RDCU_SERXFER_LIFECYCLE], RDCU_SERXFER_LIFE_AWAY
        mov ax, RDCU_E_AWAY
.error: cmp ax, RDCU_E_BADARG
        jne .terminal_work
        mov word [bp-RDCU_REQ_BYTES+RDCU_REQ_RETLEN], 0
.terminal_work:
        and byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_READY | RDCU_SERXFER_WORK_MISMATCH
        ret

; A malformed replay aborts the exchange before it can publish anything.
.replay:
        test byte [bp+RDCU_SERXFER_FLAGS+1], 1
        jz .authorized
        test byte [bx+SO_CONTROL], 2
        jnz .authorized
        pop cx
        mov ax, RDCU_E_BADARG
        jmp .error
.authorized:
        ret

.optional:
        test byte [bp+RDCU_SERXFER_FLAGS], RDCU_SERXFER_F_RING_ONLY
        jnz .no_pass
        push cs
        call s14_far_dos_safe
        jc .no_pass
        cmp byte [v86_owed], 0
        jne .no_pass
        mov al, [req_ser]
        test al, al
        jz .pass_slot
        cmp al, 3
        jne .no_pass
        mov byte [req_ser], 0
.pass_slot:
        pushad
        push cs
        call s14_far_s14_publish
        xor di, di
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_SER
        mov byte [s14_in], 80h
        sti
        push cs
        call s14_far_rdcu_timed
        cli
        mov byte [s14_in], 0
        cmp byte [s14_session], 0
        je .session_checked
        push cs
        call s14_far_s14_tick
        mov byte [s14_in], 80h
.session_checked:
        cmp word [ser_rq+SRQ_STATUS], 0
        jne .not_run
        or byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_RAN
.not_run:
        cmp byte [req_ser], 2
        je .taken
        mov byte [req_ser], 0
.taken: popad
        shl byte [s14_in], 1
        inc cl                          ; TAKE entered with a short walk count
        ret                             ; keep CF, clear ZF for TAKE
.no_pass:
        xor cl, cl
        ret
; COMM holds each accepted purge count until the image applies it.
.controls:
        mov cl, [bp+RDCU_SERXFER_FLAGS]
        test cl, RDCU_SERXFER_F_PURGE_TX
        jz .rx_purge
        mov al, [si+SP_PURGETX]
        cmp al, [si+SP_APPLIEDTX]
        jne .rx_purge
        push cs
        call s14_far_s14_txpurge
        or byte [bp+RDCU_SERXFER_GATES], RDCU_SERXFER_GATE_TX_PURGED
.rx_purge:
        test cl, RDCU_SERXFER_F_PURGE_RX
        jz .settings
        mov al, [si+SP_PURGERX]
        cmp al, [si+SP_APPLIEDRX]
        jne .settings
        push cs
        call s14_far_s14_rxpurge
        or byte [bp+RDCU_SERXFER_GATES], RDCU_SERXFER_GATE_RX_PURGED
.settings:
        mov eax, [bp+RDCU_SERXFER_USER_RX_CAPACITY]
        cmp eax, [bx+SO_ROOM]
        je .settings_count
        mov [bx+SO_ROOM], eax
        or byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_OWED
.settings_count:
        mov ax, [si+SP_SEQ]
        cmp ax, [si+SP_DONESEQ]
        jne .control_done
        mov al, cl
        shr al, 4
        and al, 7
        test cl, RDCU_SERXFER_F_SETTINGS
        jnz .stage_settings
        shr al, 2
        cmp al, [si+SP_BRK]
        je .control_done
        mov [si+SP_BRK], al
        mov byte [bx+SO_MANUAL], 0
        jmp .publish
.stage_settings:
        mov ah, [bp+RDCU_SERXFER_MANUAL]
        mov [bx+SO_MANUAL], ah
        test ah, ah
        jnz .publish
        test byte [bp+RDCU_SERXFER_FLAGS+1], 1
        jz .fresh
        jmp .line
.fresh: inc word [si+SP_LINEGEN]
.line:  mov [si+SP_MCR], al
        shr al, 2
        mov [si+SP_BRK], al
        mov eax, [bp+RDCU_SERXFER_BAUD]
        mov [si+SP_BAUD], eax
        mov eax, [bp+RDCU_SERXFER_DATA_BITS]
        mov [si+SP_DATA], ax
        shr eax, 16
        mov [si+SP_STOP], al
        and ah, 1
        shl ah, 2
        or ah, 1
        and byte [bx+SO_CONTROL], 8
        or [bx+SO_CONTROL], ah
        mov eax, [bp+RDCU_SERXFER_FLOW]
        mov [bx+SO_DCB], eax
        mov eax, [bp+RDCU_SERXFER_XON_LIM]
        mov [bx+SO_DCB+4], eax
.publish:
        inc word [si+SP_SEQ]
        or byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_STAGED
.control_done:
        ret

.move:
        test byte [bx+SO_CONTROL], 1
        jz .move_done
        test byte [bx+SO_GATES], RDCU_SERXFER_GATE_INITIAL_RELEASED
        jz .move_done
        push cs
        call s14_far_s14_reset_pending
        jne .move_done
        test byte [bx+SO_CONTROL], 8
        jnz .copy
        mov ax, [si+SP_PURGETX]
        cmp ax, [si+SP_APPLIEDTX]
        jne .move_done
        mov ax, [si+SP_SEQ]
        cmp ax, [si+SP_DONESEQ]
        jne .move_done
        or byte [bx+SO_CONTROL], 8
.copy:  push bx
        mov al, [si+SP_PURGERX]
        cmp al, [si+SP_APPLIEDRX]
        jne .rx_done
        mov cx, [bp+RDCU_SERXFER_RX_ROOM]
        mov dx, [si+SP_RXRD]
        mov ax, [si+SP_RXWR]
        sub ax, dx
        cmp cx, ax
        jbe .rx_count
        mov cx, ax
.rx_count:
        jcxz .rx_done
        ; Returned pairs leave the resident ring but still use USER room.
        sub [bx+SO_ROOM+2], cx
        jnc .rx_debited
        mov word [bx+SO_ROOM+2], 0
.rx_debited:
        mov [bp+RDCU_SERXFER_RX_RETURNED], cx
        mov di, [bp+RDCU_SERXFER_RX_OFF]
        mov ax, [ser_rx_status_seg]
        test ax, ax
        jnz .rx_status
.rx:    mov bx, dx
        and bx, SER_RX-1
        add bx, [si+SP_RXOFF]
        mov al, [ser_area+bx]
        stosw
        inc dx
        loop .rx
        jmp short .rx_publish
.rx_status:
        push fs
        mov bx, si
        sub bx, ser_area+SA_PORTS
        shr bx, 1                      ; 32 status paragraphs per 64-byte port block
        add ax, bx
        mov fs, ax
.pair:  mov bx, dx
        and bx, SER_RX-1
        mov ah, [fs:bx]
        add bx, [si+SP_RXOFF]
        mov al, [ser_area+bx]
        stosw
        inc dx
        loop .pair
        pop fs
.rx_publish:
        mov [si+SP_RXRD], dx
.rx_done:
        mov cx, [bp+RDCU_SERXFER_TX_COUNT]
        mov dx, [si+SP_TXWR]
        mov ax, SER_TX
        sub ax, dx
        add ax, [si+SP_TXRD]
        cmp cx, ax
        jbe .tx_count
        mov cx, ax
.tx_count:
        mov [bp+RDCU_SERXFER_TX_TAKEN], cx
        mov di, [bp+RDCU_SERXFER_TX_OFF]
        jcxz .tx_done
.tx:    mov bx, dx
        and bx, SER_TX-1
        add bx, [si+SP_TXOFF]
        mov al, [es:di]
        mov [ser_area+bx], al
        inc di
        inc dx
        loop .tx
        mov [si+SP_TXWR], dx
.tx_done:
        pop bx
.move_done:
        ret

; An idle ring-only exchange does not create a wake. It can still
; report a previous publication waiting for this port's hook pass.
.work:  cmp dword [bp+RDCU_SERXFER_TX_TAKEN], 0
        jne .wake
        cmp byte [bp+RDCU_SERXFER_GATES], 0
        jne .wake
        test byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_STAGED | RDCU_SERXFER_WORK_OWED
        jnz .wake
        test byte [bp+RDCU_SERXFER_FLAGS], RDCU_SERXFER_F_RING_ONLY
        jnz .old_wake
        test byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_RAN
        jz .wake
.old_wake:
        mov cl, [bp-RDCU_REQ_BYTES+RDCU_REQ_ARG0]
        mov al, 1
        shl al, cl
        test [s14_pending], al
        jz .no_wake
        jmp short .owed
.wake:  push cs
        call s14_far_s14_mark
.owed:  or byte [bp+RDCU_SERXFER_WORK], RDCU_SERXFER_WORK_OWED
.no_wake:
        ret

.release:
        mov al, RDCU_SERXFER_LIFE_PRESENT
        push cs
        call s14_far_s14_end
        xor al, al
.reset:
        push cs
        call s14_far_s14_reset
        test byte [bp+RDCU_SERXFER_FLAGS], RDCU_SERXFER_F_RETAKE
        jz .wake_reset
        mov byte [bx+SO_CONTROL], 2
.wake_reset:
        call .owed
        mov byte [bp+RDCU_SERXFER_GATES], RDCU_SERXFER_GATE_TX_PURGED | RDCU_SERXFER_GATE_RX_PURGED
        call .counts
        xor ax, ax
        ret
.channels:
        mov ecx, [bx+SO_CHANNELS]
        mov [bp+RDCU_SERXFER_OVERRUN], ecx
        mov ecx, [bx+SO_CHANNELS+4]
        mov [bp+RDCU_SERXFER_CTS], ecx
        ret
.counts:
        mov ax, [si+SP_SEQ]
        mov [bp+RDCU_SERXFER_SETTINGS_PUBLISHED], ax
        mov ax, [si+SP_DONESEQ]
        mov [bp+RDCU_SERXFER_SETTINGS_APPLIED], ax
        mov ax, [si+SP_PURGETX]
        mov [bp+RDCU_SERXFER_TX_PURGE_PUBLISHED], ax
        mov ax, [si+SP_APPLIEDTX]
        mov [bp+RDCU_SERXFER_TX_PURGE_APPLIED], ax
        ret
%endmacro

s14_end:
        mov edx, [bx+SO_LIVE]
        test edx, edx
        jz .ended
        mov [bx+SO_ENDED], edx
        mov [bx+SO_REASON], al
        mov dword [bx+SO_LIVE], 0
        mov word [bx+SO_ROOT], 0
        mov byte [bx+SO_BITS], 0
        mov byte [si+SP_FE], 0
.ended: ret
s14_reset:
        mov [si+SP_MCR], al
        mov word [si+SP_BRK], 0
        mov eax, [si+SP_LSRCNT]
        mov [si+SP_LSRACK], eax
        mov eax, [si+SP_MSRCNT]
        mov [si+SP_MSRACK], eax
        xor eax, eax
        xor edx, edx
        mov [bx+SO_CONTROL], eax
        mov [bx+SO_ROOM], eax
        test byte [si+SP_FE], SPF_OWNED
        jz .banks
        mov eax, [bx+SO_CHANNELS]
        mov edx, [bx+SO_CHANNELS+4]
.banks: mov [bx+SO_MIRROR], eax
        mov [bx+SO_MIRROR+4], edx
        mov [bx+SO_LAST], eax
        mov [bx+SO_LAST+4], edx
        call s14_rxpurge
        call s14_txpurge
        ; The reset count never laps its acknowledgement. An uncaptured
        ; count stops two short of it, keeping one count in reserve for a
        ; newer reset behind a snapshot that holds the latest count.
        push cx
        mov ax, [si+SP_RESET]
        mov cx, [si+SP_RESETACK]
        cmp ax, [bx+SO_RESETTAKEN]
        je .reset_limit
        dec cx
.reset_limit:
        inc ax
        cmp ax, [si+SP_RESETACK]
        je .reset_counted
        cmp ax, cx
        je .reset_counted
        mov [si+SP_RESET], ax
.reset_counted:
        pop cx
        inc word [si+SP_SEQ]
        jmp s14_mark

; TAKE and IRQ0 share the qualified, fixed-size walk in the staging tail.
s14_root:
        push dx
        mov dx, [bp+RDCU_SERXFER_ROOT_PSP]
        xor al, al
        call s14_walk
        pop dx
        ret

s14_walk:
        cmp word [s14_walk_ptr+2], 0
        je .unknown
        call dos_safe
        jc .unknown                    ; defer the walk with its evidence intact
        call far [s14_walk_ptr]
        ret
.unknown:
        mov ax, RDCU_E_BUSY
        stc
        ret
; Each resident callback needs the shell's CS as well as its DS.
%macro s14_code_callback 1
s14_near_%1:
        call %1
        retf
%endmacro
s14_code_callback dos_safe
s14_code_callback s14_publish
s14_code_callback rdcu_timed
s14_code_callback s14_tick
s14_code_callback s14_txpurge
s14_code_callback s14_rxpurge
s14_code_callback s14_reset_pending
s14_code_callback s14_mark
s14_code_callback s14_end
s14_code_callback s14_reset
s14_code_callback s14_root
s14_code_callback s14_contest
s14_code_callback s14_observe
%endif

ser_setup:
        pusha
        push ds
        push es
        push cs
        pop ds
        xor ax, ax
        mov es, ax
        mov al, [ser_area+SA_FIRST]
        test al, al
        jnz .s
        mov al, 1
.s:     mov bx, ser_area+SA_PORTS
.p:     cmp al, 4
        ja .t
        mov di, ax
        and di, 0FFh
        shl di, 1
        cmp word [es:di+03FEh], 0       ; 40:00h for COM1
        je .t
        inc al
        jmp .p
.t:     mov [bx+SP_COM], al
        inc al
        add bx, SER_PB
        cmp bx, ser_area+SA_PORTS+SER_N*SER_PB
        jb .p
        pop es
        pop ds
        popa
        ret

; ---- the area: the header, the port blocks, and last the rings ----
                align 4
ser_area:       db 'RSER'
                db SER_N
                db 0                    ; SAF_
                db 0                    ; /COM:n
                db 0
                dw ser_area_end - ser_area
                dw SER_RX, SER_TX
ser_rx_status_seg:
                dw 0                    ; INIT publishes the separate RX status block
%assign i 0
%rep SER_N
                db 0, 0                 ; SP_COM, SP_FE
                dw 0                    ; SP_SEQ
                dd 9600                 ; SP_BAUD
                db 8, 0, 0, 0, 0, 0, 0, 0       ; data, parity, stop, MCR, break, flow, the purges
                dw 0, 0                 ; SP_TXWR, SP_RXRD
                db 0, 0, 0, 0           ; SP_LSRACK
                db 0, 0, 0, 0           ; SP_MSRACK
                dw 0                    ; SP_TXPURGE_END
                dw 0                    ; SP_LINEGEN
                db 0, 0                 ; SP_PRESENT, SP_GEN
                dw 0, 0, 0              ; SP_DONESEQ, SP_TXRD, SP_RXWR
                db 0, 0                 ; SP_TXBUSY, SP_MSR
                db 0, 0, 0, 0           ; SP_LSRCNT
                dw 0                    ; SP_LINEACK
                dw SA_PORTS + SER_N * SER_PB + i * (SER_RX + SER_TX)
                dw SA_PORTS + SER_N * SER_PB + i * (SER_RX + SER_TX) + SER_RX
                db 0, 0, 0, 0           ; SP_MSRCNT
                times SER_PB - SP_MSRCNT - 4 db 0
%assign i i+1
%endrep
                times SER_N * (SER_RX + SER_TX) db 0
%if RDCU_API_V09
s14_owners      times SER_N * SO_BYTES db 0
s14_ids         times SER_N dd 0       ; struct rdcu_ser_area's ids
%endif
ser_area_end:
