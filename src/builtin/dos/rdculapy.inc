; rdculapy.inc - RDCULAP.SYS: the resident part of an I2C keyboard (design record 0061), last
; in the driver's memory: without /I2CKBD, INIT gives it back to DOS (ky_part). The image
; (rdculapy.c) puts whole keys into cb's queue; here they go to the keyboard controller by
; D2h, a program that waits for a key inside DOS gets the keyboard read, and what INT 15h
; AH=4Fh shows is kept for the image. Written new in rdc-usb-dos.
;
; Nothing outside calls this part or reads it but through the places INIT fills (ky_calls in
; rdculapz.inc), the end of a suspend and the row of unhook_tab. ky_on and ky_res are in
; rdculap.asm, since the image reads them without a keyboard too.

KY_BURST        equ 6           ; bytes a tick lets go
KY_STUCK        equ 2           ; ticks a byte of ours may wait for IRQ 1
KY_REST         equ 3           ; ticks the rest of another keyboard's code is waited for
KY_LOG          equ 16
KY_VXD          equ 1           ; 1: this build's RDCULAP.386 types the keyboard in enhanced mode (record 0060)
KY_OURS         equ 0DAh        ; a queue entry's command, where the byte is this keyboard's (rdculapy.c)

ky_part:
; The block the image reads and writes (rdculapy.h)
ky_block:
ky_head         db 0            ; bytes put into ky_log so far
ky_tmn          db 0            ; INT 16h AX=0305h calls seen
ky_tm           dw 0            ; BL and BH of the last
ky_note         db 0            ; the image: the line about the let-go is owed
ky_mods         db 0            ; the image: its Shift (1, 2), Ctrl (4) and Alt (8) that are down, or
                                ; whose release may still wait in the queue
ky_more         db 0            ; the image: releases stayed out of the queue at Windows' start
ky_log          times KY_LOG db 0

old16           dd 0
ky_left         db 0            ; bytes still to go of a key begun in the controller
ky_c2           db 0            ; pointing calls of the BIOS passed on and running
ky_shown        db 0            ; the byte of ours INT 15h showed last, until its INT 09h is over
ky_last         db 0            ; the byte written last, until INT 15h shows it
ky_at           db 0            ; its tick
ky_pre          db 0            ; bytes still to come of a code begun by E0h or E1h
ky_preat        db 0
ky_skip         db 0            ; bytes of a Pause that is not sent
ky_t16          db 0
ky_bursting     db 0
ky_burstat      db 0            ; the tick the burst began
ky_wrote        db 0            ; bytes written so far
ky_other        db 0            ; a key of another keyboard has gone down since this driver started
ky_byhand       db 0            ; a byte had to be handed to INT 09h: no Pause any more
ky_go           db 0            ; ky_drain's caller: 1 the tick's burst, 2 a tick inside it or ky_flush
ky_p28          db 0            ; old28 is the platform driver's own handler

; One byte from the queue to the controller, where the rules of record 0061, section 4 allow
; it. Every register and flag is kept.
ky_drain:
        pushf
        cli
        push ax
        push bx
        push cx
        cmp byte [cs:ky_shown], 0
        je .old
        call ky_pic                     ; the INT 09h that has shown it is over
        test ah, 02h
        jnz .old
        mov byte [cs:ky_shown], 0
.old:
        cmp byte [cs:handover], 0
        je .dos
        cmp byte [cs:replay_drain], 0
        je .x
.dos:   mov al, [cs:cbx_bios]           ; a BIOS pointing call talks to the controller
        or al, [cs:ky_c2]
        jnz .x
.next:  mov bl, [cs:cb+CB_KQTAIL]
        cmp bl, [cs:cb+CB_KQHEAD]
        je .x
        xor bh, bh
        shl bx, 1
        mov cx, [cs:cb+CB_KQ+bx]
        xchg cl, ch                     ; CH the byte, CL whose
        cmp byte [cs:ky_skip], 0
        jne .skip
        cmp byte [cs:ky_left], 0
        jne .begun
        cmp cl, KY_OURS
        jne .free                       ; put back by the core: it may be the rest itself
        cmp byte [cs:ky_pre], 0
        je .free
        mov al, [cs:irq0_n]
        sub al, [cs:ky_preat]
        cmp al, KY_REST
        jb .x
        mov byte [cs:ky_pre], 0         ; the rest does not come
.free:  call ky_pic
        test ah, 02h
        jnz .x                          ; IRQ 1 in service: its byte may be a code's first
        cmp cx, 0E100h | KY_OURS
        jne .port
        call ky_pause
        je .port
        jc .x
        mov byte [cs:ky_skip], 6
        jmp short .skip
.begun: cmp byte [cs:ky_last], 0        ; a key begun goes on once its last byte has been shown
        je .shown
        call ky_pic
        test ah, 02h
        jnz .x
.shown: cmp byte [cs:ky_left], 4        ; 5, 4: the bytes of Pause before the BIOS waits
        jb .port
        call ky_pause
        je .port
        jc .x
        mov al, [cs:ky_left]            ; its rest is left out
        mov [cs:ky_skip], al
        mov byte [cs:ky_left], 0
.skip:  dec byte [cs:ky_skip]
        call .taken
        jmp .next
.port:  in al, 21h
        test al, 02h
        jnz .x                          ; a program waits for the controller's answer
        mov al, ch
        mov ah, 0D2h
        call kbk_write
        jc .x
        mov [cs:ky_last], al
        inc byte [cs:ky_wrote]
        mov al, [cs:irq0_n]
        mov [cs:ky_at], al
        cmp byte [cs:ky_left], 0
        jne .rest
        cmp cx, 0E000h | KY_OURS        ; no other begins a key: F7h and the like are releases
        je .e0
        cmp cx, 0E100h | KY_OURS
        jne .one
        mov byte [cs:ky_left], 4
.e0:    add byte [cs:ky_left], 2
.rest:  dec byte [cs:ky_left]
.one:   call .taken
.x:     pop cx
        pop bx
        pop ax
        popf
        ret
.taken: mov bl, [cs:cb+CB_KQTAIL]
        inc bl
        cmp bl, KQLEN
        jb .wrap
        xor bl, bl
.wrap:  mov [cs:cb+CB_KQTAIL], bl
        ret

; Whether a byte of Pause may go that lets the BIOS wait, inside its INT 09h, for the key that
; ends it: only from the burst of a tick, which takes the interrupt itself, and only where the
; ticks inside that wait can read the device. ZF set: it may. ZF clear: CF set later, CF clear
; never. Changes AL.
ky_pause:
        cmp byte [cs:ky_go], 1
        ja .never                       ; the BIOS waits already, or Windows starts
        jb .later
        cmp byte [cs:ky_byhand], 0      ; ticks would lie between its bytes, and DOS calls
        jne .never
        cmp byte [cs:dos_poll], 0
        je .never
        call dos_safe
        jc .never
        mov al, [cs:irq_onstk]
        or al, [cs:busy]
        jnz .later
        ret                             ; ZF set
.later: or al, 1
        stc
        ret
.never: or al, 1                        ; CF clear
        ret

; AH = the first interrupt controller's in-service register, AL = its requests.
ky_pic: mov al, 0Bh
        out 20h, al
        in al, 20h
        mov ah, al
        mov al, 0Ah
        out 20h, al
        in al, 20h
        ret

; INT 08h, after the watch and before every guard.
ky_tick:
        pushf
        cli
        push ax
        push bx
        push cx
        push edx
        cmp byte [cs:ky_last], 0
        je .burst
        mov al, [cs:irq0_n]
        sub al, [cs:ky_at]
        cmp al, KY_STUCK
        jb .burst
        in al, 64h
        and al, 21h
        cmp al, 01h
        jne .burst
        in al, 21h
        test al, 02h
        jnz .burst
        call ky_pic
        test ah, ah
        jnz .burst                      ; the BIOS's handler ends an interrupt
        test al, 02h
        jnz .burst                      ; IRQ 1 is on its way
        mov byte [cs:ky_byhand], 1
        mov al, [cs:ky_wrote]
        int 09h                         ; the controller's own interrupt is off
        cli
        cmp [cs:ky_wrote], al           ; the next one may be there already
        jne .burst
        mov byte [cs:ky_last], 0        ; a BIOS that has not shown it
.burst: cmp byte [cs:ky_bursting], 0
        je .begin
        mov al, [cs:irq0_n]             ; for a second, and the BIOS does not wait in a Pause:
        sub al, [cs:ky_burstat]         ; a program has left INT 09h by a jump
        cmp al, 18
        jb .once
        push ds
        push word 40h
        pop ds
        test byte [18h], 08h
        pop ds
        jnz .once
.begin: mov byte [cs:ky_bursting], 1
        mov al, [cs:irq0_n]
        mov [cs:ky_burstat], al
        mov cl, KY_BURST
.more:  mov ch, [cs:cb+CB_KQTAIL]
        mov byte [cs:ky_go], 1
        call ky_drain
        mov byte [cs:ky_go], 0
        cmp ch, [cs:cb+CB_KQTAIL]
        je .end
        call clk_begin
.taken: sti                             ; after the last one too: its interrupt comes here
        nop
        cli
        in al, 64h
        test al, 01h
        jz .went
        call clk_step
        cmp edx, 1193
        jb .taken
        jmp short .end
.went:  dec cl
        jnz .more
.end:   mov byte [cs:ky_bursting], 0
        jmp short .x
.once:  mov byte [cs:ky_go], 2          ; a tick inside a burst: the BIOS waits in its INT 09h
        call ky_drain
        mov byte [cs:ky_go], 0
.x:     pop edx
        pop cx
        pop bx
        pop ax
        popf
        ret

; INT 15h: with AH=4Fh, AL is a byte: ours, or kept for the image. Every register is kept;
; int15 has the caller's flags on the stack.
ky_seen:
        cmp ah, 4Fh
        je .byte
        ret
.byte:  pushf
        push ax
        push bx
        cmp al, [cs:ky_last]
        jne .again
        mov byte [cs:ky_last], 0
        mov [cs:ky_shown], al
        jmp short .code
.again: cmp al, [cs:ky_shown]           ; a program shows it once more in the same INT 09h
        je .x
        mov bl, [cs:ky_head]
        and bx, KY_LOG - 1
        mov [cs:ky_log+bx], al
        inc byte [cs:ky_head]
        cmp byte [cs:ky_pre], 0         ; a letter, a digit, Enter, Space or Esc going down shows
        jne .code                       ; a keyboard to type on; an answer of the port's (FAh, FEh,
        cmp al, 80h                     ; FFh), a release, a laptop's keys for sound or light do not
        jae .code
        mov bx, ky_typing
.range: cmp al, [cs:bx]
        jb .code
        inc bx
        cmp al, [cs:bx]
        jbe .types
        inc bx
        jmp .range
.types: mov byte [cs:ky_other], 1
.code:  cmp al, 0E0h
        je .e0
        cmp al, 0E1h
        je .e1
        cmp byte [cs:ky_pre], 0
        je .x
        dec byte [cs:ky_pre]
        jmp short .at
.e1:    mov byte [cs:ky_pre], 2
        jmp short .at
.e0:    mov byte [cs:ky_pre], 1
.at:    mov al, [cs:irq0_n]
        mov [cs:ky_preat], al
.x:     pop bx
        pop ax
        popf
        ret

; First and last of each run, rising; FFh ends it.
ky_typing       db 01h, 0Bh, 10h, 19h, 1Ch, 1Ch, 1Eh, 26h, 2Ch, 32h, 39h, 39h, 0FFh

; An INT 15h C2h call the pad's part passes on: no key is written while it runs. From int15,
; with the caller's flags on the stack.
ky_c2pass:
        inc byte [cs:ky_c2]
        popf
        pushf
        call far [cs:old15]
        pushf
        dec byte [cs:ky_c2]
        popf
        IRETRES

; A program, or DOS inside a call (a critical error, a read of CON), waits for a key: the
; timer does not read the device there. As RDCUDOS.SYS's int16.
int16:
        cmp ax, 0305h
        jne .read
        mov [cs:ky_tm], bx
        inc byte [cs:ky_tmn]
        jmp far [cs:old16]
.read:  push ax
        and ah, 0EFh
        cmp ah, 01h
        je .stat
        test ah, ah
        jnz .chain
.lp:    call ky_poll16
        pop ax
        push ax
        inc ah                          ; 00h -> 01h, 10h -> 11h: a key waiting?
        pushf
        call far [cs:old16]
        jnz .chain
        sti
        hlt
        jmp .lp
.stat:  call ky_poll16
.chain: pop ax
        jmp far [cs:old16]

; Once a tick, and only where the timer does not poll.
ky_poll16:
        cmp byte [cs:in13], 0
        jne .x
        cmp byte [cs:handover], 0
        jne .x
        push ax
        mov al, [cs:irq0_n]
        cmp al, [cs:ky_t16]
        mov [cs:ky_t16], al
        pop ax
        je .x
        call dos_safe
        jnc .x
        cmp byte [cs:ky_p28], 0
        je .image
        pushf
        call far [cs:old28]             ; the platform driver reads the devices
.image: pushf
        cli
        call do_poll
        popf
.x:     ret

; Windows' enhanced mode is about to start (int2f .wsenh, nothing done yet; DI is its version):
; where the keyboard would be dead there and no other has typed since the PC started, the
; start is refused. Windows 95 and later go on: they have drivers of their own for it.
ky_enh: test byte [cs:cb+CB_FLAGS+3], CBF_I2CKBD
        jz .go
        cmp di, 0400h
        jae .go
        cmp byte [cs:ky_other], 0       ; a key of another keyboard went down
        jne .go
%if KY_VXD
        cmp byte [cs:sis_ready], 0      ; RDCULAP.386 is there and /NOVXD is not given
        jne .go
%endif
        push ax                         ; WIN.COM's picture is up, and stays: neither this line nor
        push bx                         ; the prompt after it could be read
        mov ah, 0Fh
        int 10h
        and al, 7Fh
        cmp al, 7
        je .text
        cmp al, 3
        jbe .text
        mov ax, 0003h
        int 10h
.text:  pop bx
        pop ax
        push si
        mov si, ky_nowin
        call int2f.wsnotice
        pop si
        add sp, 2
        jmp int2f.wsveto
.go:    ret
; DRAFT
ky_nowin        db 'RDCULAP: the built-in keyboard would not type in 386 enhanced mode.', 13, 10
                db 'Start Windows with WIN /S, or press a key on another keyboard first.', 13, 10, 0

; INT 19h: the BIOS's flags of the keys that are down here, which the next system would take
; for its own (a Shift skips CONFIG.SYS). What still waits is dropped: a Shift among it would
; come after this. Every register and flag is kept.
ky_bye: cmp byte [cs:handover], 0
        jne .x
        pushf
        push ax
        cli
        mov al, [cs:cb+CB_KQHEAD]
        mov [cs:cb+CB_KQTAIL], al
        mov byte [cs:ky_skip], 0
        push ds
        push word 40h
        pop ds
        mov al, [cs:ky_mods]
        mov ah, al
        not ah
        and [17h], ah
        shr al, 2                       ; left Ctrl and left Alt
        not al
        and [18h], al
        or ah, 0F3h                     ; right Ctrl and right Alt
        cmp byte [cs:ky_left], 0
        je .whole
        and ah, 0FCh                    ; a key cut after its E0h or E1h: the BIOS forgets that
        mov byte [cs:ky_left], 0
.whole:
        and [96h], ah
        pop ds
        pop ax
        popf
.x:     ret

; Windows' enhanced mode takes the PC: what waits, releases, goes to the BIOS first, a
; quarter of a second at most. Every register and flag is kept.
ky_flush:
        pushf
        push ax
        push bx
        push edx
        cli
        mov byte [cs:replay_drain], 1
        call clk_begin
.byte:  mov byte [cs:ky_go], 2          ; no Pause now; a tick in between has cleared it
        mov al, [cs:cb+CB_KQTAIL]
        cmp al, [cs:cb+CB_KQHEAD]
        je .out
        call ky_drain
        sti
        nop
        cli
        call clk_step
        cmp edx, 250 * 1193
        jb .byte
.out:   in al, 64h                      ; the last one
        test al, 01h
        jz .done
        sti
        nop
        cli
        call clk_step
        cmp edx, 250 * 1193
        jb .out
.done:  mov byte [cs:replay_drain], 0
        mov byte [cs:ky_go], 0
        mov al, [cs:cb+CB_KQTAIL]
        sub al, [cs:cb+CB_KQHEAD]
        or al, [cs:ky_more]
        jz .all
        push ds                         ; a release may be among what is dropped now: no Shift,
        push word 40h                   ; Ctrl or Alt may stay down for Windows
        pop ds
        and byte [17h], 0F0h
        and byte [18h], 0F8h
        and byte [96h], 0F0h
        pop ds
.all:   mov byte [cs:ky_left], 0
        mov byte [cs:ky_skip], 0
        pop edx
        pop bx
        pop ax
        popf
        ret

; DOS's idle call: the line about the let-go, once.
ky_say: cmp byte [cs:ky_note], 0
        je .x
        mov byte [cs:ky_note], 0
        push si
        mov si, ky_msg
        call int2f.wsnotice
        pop si
.x:     ret
; DRAFT
ky_msg          db 13, 10, 'RDCULAP: the built-in keyboard is typed by the PC itself and is left to it.', 13, 10
                db 'Take /I2CKBD out of CONFIG.SYS.', 13, 10, 0
