; SPDX-License-Identifier: GPL-2.0-or-later
; rdculapq.inc - RDCULAP.SYS: the proof that IRQ 12 still comes to int74 where another
; program has taken INT 74h (design record 0058, section 6), resident. Written new in
; rdc-usb-dos.
;
; Proved: int74 is entered with a byte of the pad still waiting. A touch proves by itself.
; Before one, the pad is sent F4h, "reporting on", which it is already; its answer FAh takes
; the way of every byte of the pad and is dropped at int74. Asked once for each new vector,
; and nothing waits for the answer: the timer counts. Without one the core makes the pad a
; plain mouse, for the handler that has it.

CP_NEW          equ 0           ; the live vector is not known to come here
CP_ASKED        equ 1
CP_PROVED       equ 2
CP_LOST         equ 3           ; no answer came
CP_TICKS        equ 9           ; half a second for the answer
CP_25MS         equ 29830       ; input clocks of the timer chip
CP_QUIET        equ 2           ; ticks without a byte of the pad before the question
CP_START        equ 2386364     ; two seconds of the same: Windows' start waits no longer
; aq_chain, for the core (rdculapd.c)
CHAIN_OK        equ 0
CHAIN_NEW       equ 1
CHAIN_ASKED     equ 2
CHAIN_LOST      equ 3
SOFT_USB        equ 1           ; ux_synth: a packet of the USB mouse
SOFT_PAD        equ 2           ; the pad's packets, made outside its interrupt

cp_vec          dd 0            ; the vector cp_state is about
cp_state        db CP_NEW
cp_left         db 0            ; ticks left for the answer; 0: no question is open
cp_first        db 0            ; no byte has come since the question
cp_seen         db 0            ; kb_taken_n at the last tick
cp_quiet        db 0
cp_way          db 0            ; irq12_route: 1, by the proof and not by the walk
cp_window       db 0            ; int74 is entered for a latched IRQ 12 alone
cp_std          db 0            ; the way was known when Windows' standard mode began
cp_had          db 0            ; the pad's protocol was ours before the call of the core

; CF clear where the live vector is proved. Keeps every register.
cp_known:
        cmp byte [cs:cp_state], CP_PROVED
        jne .no
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [74h*4]
        cmp eax, [cs:cp_vec]
        pop ds
        pop eax
        jne .no
        clc
        ret
.no:    stc
        ret

; A vector that has changed is not known, though it was once. Keeps every register.
cp_look:
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [74h*4]
        cmp eax, [cs:cp_vec]
        je .same
        mov [cs:cp_vec], eax
        mov byte [cs:cp_state], CP_NEW
        ; Windows' standard mode puts its own handler over every vector and passes on.
        test byte [cs:cb+CB_FLAGS+2], CBF_WINSTD >> 16
        jz .same
        cmp byte [cs:cp_std], 0
        je .same
        mov byte [cs:cp_std], 0
        mov byte [cs:cp_state], CP_PROVED
.same:  pop ds
        pop eax
        ret

; int74, entered with whatever waits. CF set: the byte was the answer, or came while the
; question was open; it is taken, and the interrupt ended. Keeps every other register.
cp_byte:
        push eax
        push ds
        cmp byte [cs:cp_window], 0
        jne .pass
        in al, 64h
        and al, 21h
        cmp al, 21h
        jne .pass
        call cp_look
        push cs
        pop ds
        mov byte [cp_state], CP_PROVED
        cmp byte [cp_left], 0
        je .pass
        in al, 60h
        cmp al, 0FAh
        jne .other
        cmp byte [cp_first], 0
        je .other
        mov byte [cp_left], 0
        jmp short .taken
        ; A touch began with the question: which byte is the answer cannot be told. All of
        ; them go until the time is over, and the core sets the pad up again.
.other: mov byte [cp_first], 0
        call aq_lose
.taken: mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ds
        pop eax
        stc
        ret
.pass:  pop ds
        pop eax
        clc
        ret

; INT 08h, after the watch. Keeps every register and flag.
cp_tick:
        pushf
        cli
        push ax
        push ds
        push cs
        pop ds
        cmp byte [handover], 0
        jne .r
        cmp byte [ux_synth], 0          ; a handler above let the tick in within an INT 74h of
        jne .r                          ; ours: IRQ 12 let in now would be taken for it
        cmp byte [cp_window], 0         ; within cp_drain's own window
        jne .r
        cmp byte [kb_latch], 0          ; the watch read a byte: the interrupt of it is ended
        je .core                        ; here, also where the handlers are passed to by now
        cmp byte [cp_left], 0
        jne .core
        in al, 64h
        and al, 21h
        cmp al, 21h
        je .core
        push eax
        call cp_drain
        pop eax
.core:  cmp byte [core_ok], 1
        jne .r
        mov al, [kb_taken_n]
        cmp al, [cp_seen]
        mov [cp_seen], al
        je .quiet
        mov byte [cp_quiet], 0
        jmp short .trip
.quiet: cmp byte [cp_quiet], CP_QUIET
        jae .trip
        inc byte [cp_quiet]
.trip:  test byte [kb_state], KB_TRIP   ; the watch had to clear a byte nobody took: the
        jz .stood                       ; proof does not hold any more
        cmp byte [cp_state], CP_PROVED
        jne .latched
        mov byte [cp_state], CP_NEW
        jmp short .latched
.stood: mov al, [kb_state]
        and al, KB_STOOD | KB_PASS
        cmp al, KB_STOOD
        jne .look
.latched:                               ; and its interrupt is not for the handler above
        push eax
        call cp_drain
        pop eax
.look:  call cp_look
        cmp byte [cp_left], 0
        je .r
        dec byte [cp_left]
        jnz .r
        cmp byte [cp_state], CP_ASKED
        jne .r
        call cp_masked
        mov al, CP_NEW                  ; a program holds IRQ 12 off: asked again later
        jnz .end
        mov al, CP_LOST
.end:   mov [cp_state], al
.r:     pop ds
        pop ax
        popf
        ret

; ZF clear where IRQ 12 is masked. Changes AL.
cp_masked:
        in al, 0A1h
        test al, 10h
        jnz .r
        in al, 21h
        test al, 04h
.r:     ret

; publish_routes: AL = aq_chain. Keeps every other register.
cp_publish:
        call cp_look
        mov al, CHAIN_ASKED
        cmp byte [cs:cp_left], 0
        jne .r
        call irq12_route
        mov al, CHAIN_OK
        jnc .r
        mov al, CHAIN_LOST
        cmp byte [cs:cp_state], CP_LOST
        je .r
        mov al, CHAIN_NEW
.r:     ret

; do_poll, after the core: the question, where the core says that the pad's reporting is on
; and that it is not at work; and the end of a pad's time here. Interrupts off, on the
; private stack; changes EAX, BX, CX.
cp_after:
        push ds
        push es
        push cs
        pop ds
        xor ax, ax
        mov es, ax
        xchg al, [aq_ask]
        test al, al
        jz .latch
        cmp byte [cp_state], CP_NEW
        jne .latch
        cmp byte [cp_left], 0
        jne .latch
        cmp byte [cp_quiet], CP_QUIET
        jb .latch
        mov eax, [es:74h*4]
        cmp eax, [cp_vec]
        jne .latch
        test byte [kb_state], KB_STOOD | KB_TRIP | KB_CLOSED
        jnz .latch
        mov al, [auxdeliv]
        or al, [bios_irq_depth]
        jnz .latch
        call cp_masked
        jnz .latch
        mov byte [cp_state], CP_ASKED
        mov byte [cp_first], 1
        mov byte [cp_left], CP_TICKS
        mov ax, 0D4F4h                  ; to the pad: reporting on
        call kbk_write                  ; never into a full buffer; a cut command is ended
        jnc .r
        mov byte [cp_state], CP_NEW     ; not sent: at a later poll
        mov byte [cp_left], 0
        jmp short .r
; The core has just made the pad a plain mouse, with interrupts off. An IRQ 12 latched by an
; answer it read is taken here: the other program's handler may read port 60h whatever is
; there, and take a key.
.latch: cmp byte [cp_had], 0
        je .r
        test byte [cbx_mode], 1
        jnz .r
        cmp byte [cp_state], CP_LOST
        jne .r
        call cp_drain
.r:     pop es
        pop ds
        ret

; An IRQ 12 left latched, its byte read already, is ended by int74 itself. Interrupts off, no
; question open; changes EAX.
cp_drain:
        in al, 64h
        and al, 21h
        cmp al, 21h                     ; a byte that is there is the handler's
        je .x
        push ds
        push es
        push cs
        pop ds
        xor ax, ax
        mov es, ax
        mov eax, [es:74h*4]
        push eax
        mov ax, cs
        shl eax, 16
        mov ax, int74
        mov [es:74h*4], eax
        push bx
        mov byte [cp_window], 1
        in al, 0A1h
        mov bh, al
        and al, 0EFh
        out 0A1h, al
        in al, 21h                      ; the line that brings it may be masked too
        mov bl, al
        and al, 0FBh
        out 21h, al
        push bx
        in al, 21h                      ; time for the request to reach the processor
        in al, 21h
        sti
        nop
        nop
        cli
        pop bx
        and bx, 1004h                   ; these two bits alone are put back: a handler let
        in al, 21h                      ; in may have changed others
        and al, 0FBh
        or al, bl
        out 21h, al
        mov byte [cp_window], 0
        in al, 0A1h
        and al, 0EFh
        or al, bh
        out 0A1h, al
        mov al, 0Ah                     ; still asked for, behind an interrupt in service:
        out 0A0h, al                    ; again at the next tick
        in al, 0A0h
        and al, 10h
        mov [kb_latch], al
        pop bx
        pop eax
        mov [es:74h*4], eax
        pop es
        pop ds
.x:     ret

; Before a call of the BIOS's pointing device, a restart and Windows: an open question ends,
; so that its answer is not taken for another command's. 25 ms at most, with interrupts let
; in. Keeps every register and flag.
cp_settle:
        pushf
        cmp byte [cs:cp_left], 0
        je .out
        pushad
        cli
        call clk_begin
.pass:  in al, 64h
        and al, 21h
        mov ah, al
        sti
        nop
        nop
        cli
        cmp byte [cs:cp_left], 0
        je .done
        cmp ah, 21h
        jne .time
        in al, 64h                      ; still there: IRQ 12 cannot come here
        and al, 21h
        cmp al, 21h
        jne .time
        in al, 60h
        call kbw_taken
        cmp al, 0FAh
        jne .time
        mov byte [cs:cp_left], 0
        call cp_drain                   ; the interrupt it raised is latched, IRQ 12 masked
        jmp short .end
.time:  call clk_step
        cmp edx, CP_25MS
        jb .pass
.end:   mov byte [cs:cp_left], 0
        cmp byte [cs:cp_state], CP_ASKED
        jne .done
        mov byte [cs:cp_state], CP_NEW
.done:  popad
.out:   popf
        ret

; INT 2Fh, AX = 1605h: a program may start Windows right after a mouse driver, before the pad
; has been asked, and with the way unknown Windows' enhanced mode would be refused. The polls
; are made here until the way is known or the pad is a plain mouse, two seconds at most, with
; interrupts let in. Keeps every register and flag.
cp_prove:
        pushf
        pushad
        mov byte [cs:cp_std], 0
        cmp byte [cs:core_ok], 1
        jne .out
        mov al, [cs:handover]
        or al, [cs:resume_pending]
        or al, [cs:irq_onstk]
        or al, [cs:cbx_bios]
        or al, [cs:auxdeliv]
        or al, [cs:aux_unverified]
        jnz .out
        cmp word [cs:platform_seg], 0
        jne .out                        ; the walk beside a platform has its own rule
        call clk_begin                  ; not by the ticks: IRQ 0 may be masked
.look:  cli
        call cp_look
        call irq12_route
        jnc .known
        test byte [cs:cbx_mode], 1
        jz .out                         ; not the pad's protocol: the BIOS has it
        test byte [cs:cb+CB_FLAGS+2], CBF_WINSTD >> 16
        jnz .out                        ; inside Windows already
        test byte [cs:kb_state], KB_STOOD
        jnz .out
        push bx
        push edx
        call do_poll
        pop edx
        pop bx
        mov cx, 100
.wait:  sti
        nop
        cli
        loop .wait
        call clk_step
        cmp edx, CP_START
        jb .look
        jmp short .out
.known: mov byte [cs:cp_std], 1
.out:   popad
        popf
        ret

; do_poll's packets of the pad. Down a proved way they go by a software INT 74h: a mouse
; driver moves its pointer in its own handler, after the BIOS's returns. Keeps every register.
cp_deliver:
        push ax
        mov al, [cs:cbx_pt]
        cmp al, [cs:cbx_ph]
        pop ax
        je .r
        call ux_client
        jz .direct
        call irq12_route
        jc .direct
        cmp byte [cs:cp_way], 0
        je .direct
        pushf
        cli
        pushad
        push ds
        push es
        mov bl, SOFT_PAD
        call soft74                     ; not now: the packets stay for a later poll
        pop es
        pop ds
        popad
        popf
.r:     ret
.direct:
        jmp aux_deliver
