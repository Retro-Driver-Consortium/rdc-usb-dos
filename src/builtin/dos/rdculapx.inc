; SPDX-License-Identifier: GPL-2.0-or-later
; rdculapx.inc - RDCULAP.SYS beside RDCUDOS.SYS (design record 0058, section 6), resident:
; the one call by which RDCUDOS.SYS asks at its start who has the pad's port, the reports of
; this driver's pointer, and the relay of a USB mouse to a client of the BIOS's pointing
; device. RDCUDOS.SYS owns INT 33h; with the pad's port here, IRQ 12 and the INT 15h C2h
; answers stay here too.
;
; The producer and the relay are adapted from rdc-winhid's src/dos/rdchxchg.inc
; (docs/legal-provenance.md); lap_entry is written new.

; BEGIN EXCHANGE CONSTANTS
; The pointer calls of RDCUDOS.SYS (design record 0049, section 2)
UX_E_BUSY       equ 5
UX_E_AWAY       equ 7
UX_CALL_CX      equ 5054h
UX_FN_REGISTER  equ 90h
UX_FN_MAILBOX   equ 92h
UX_SOURCE_ID    equ 2
UX_SOURCE_FLAGS equ 4           ; disjoint from the aux stream; UX_COMMITTED adds the aux ownership (1)
UX_OP_REPORT    equ 0
UX_OP_RENEW     equ 1
UX_OP_READ      equ 2           ; the relay's: one packet for the BIOS client
UX_OP_CLOSE     equ 3
UX_OP_START     equ 4
UX_OP_DISABLED  equ 5
UX_RELAY_PACKETS equ 7          ; their ring holds seven
UX_RENEW_TICKS  equ 9
; END EXCHANGE CONSTANTS

UX_ALONE        equ 0
UX_COMMITTED    equ 1           ; a source, the aux port with it
UX_SOURCE       equ 2           ; a source alone: the aux port is not this driver's
CBF_PEER        equ 80h         ; in cb's flags byte 2: the pointer goes to RDCUDOS (rdculapd.c)
CBF_NOPORT      equ 01h         ; in byte 3: the aux port is not taken any more (rdculapd.c)
CBF_PEER33      equ 04h         ; in byte 3: INT 33h is RDCUDOS's own now (publish_routes)
CBF_PEERWIN     equ 02h         ; in byte 3: a Windows driver reads RDCUDOS's mailbox (rdculapd.c)
CBF_I2CKBD      equ 08h         ; in byte 3: an I2C keyboard is typed here (rdculapy.c, and the VxD's)
CB_MB_DX        equ 304
CB_MB_DZ        equ 308
CB_MB_BTN       equ 309
CB_MB_FLAGS     equ 311
CB_MB_ABSX      equ 2042
CB_MB_ABSY      equ 2044
MB_UNREAD       equ 80h
MB_ABS          equ 01h

ux_state        db UX_ALONE
ux_peer         db 0            ; RDCUDOS's multiplex id
ux_dos          dw 0FFFFh       ; its segment
ux_seg          dw 0FFFFh       ; the same, where it passes IRQ 12 on straight to int74
ux_seg15        dw 0FFFFh       ; and INT 15h C2h to int15
ux_now          dw 0            ; the tick of this step (irq0_n)
ux_got          dw 0            ; the tick of the packet kept
ux_token        dd 0
ux_seq          dd 0
ux_pend         db 0            ; a report that has not been accepted
ux_fresh        db 0            ; the held buttons are still to be told
ux_btn          db 0            ; the buttons of the last report made
ux_at           dw 0            ; tick of the last accepted call
ux_try          dw 0            ; tick of the last registration
ux_name         db 'RDCHID'
                times 16 - ($ - ux_name) db 0
ux_serial       dd 0            ; of the relay last started (24 bits)
ux_relay        db 0            ; a relay is live
ux_gen          db 0            ; the BIOS handler it was started for
ux_have         db 0            ; a packet read and not yet delivered
ux_zero         db 0            ; the USB buttons are to be let go at the BIOS client
ux_held         db 0            ; the USB buttons at the BIOS client, packet bits 0-2
ux_synth        db 0            ; the INT 74h now made is this driver's own (SOFT_USB, SOFT_PAD)
ux_wtick        db 0            ; the tick of the last look for a Windows reader
ux_pkt          times 4 db 0    ; status, X, Y, 0
ux_req          times 32 db 0
ux_report       times 16 db 0

; The far entry of the device header (LP01). RDCUDOS.SYS calls it once, at its INIT, with
; interrupts off and AH its multiplex id. AL: 0, the pad's port is not this driver's; 1, it
; is, with IRQ 12 and INT 15h C2h; 2, it is nobody's to use: it has to stay off, or a command
; to the controller is still owed. AH: bit 0 set where a mouse driver has the pad through the
; BIOS's calls and gives INT 33h already. Every other register, the segments and the direction and interrupt
; flags are kept; 18 bytes of the caller's stack are used, its return address with them. It
; names nothing but CS and the caller's own segment, so it runs wherever the driver was
; loaded. It waits for nothing, calls no other program and touches no port but IRQ 12's mask.
; What it answers holds until the next start: after 0 or 2 this driver takes no pad.
lap_entry:
        push bp
        mov bp, sp
        push bx
        push ds
        push cs
        pop ds
        mov [ux_peer], ah
        mov bx, [bp+4]
        mov [ux_dos], bx
        xor ax, ax
        cmp byte [core_ok], 1
        jne .nopad
        cmp byte [aq_owes], 0           ; a set-up of the pad cut short cannot go on beside
        je .whole                       ; another owner: the driver stands down, the port off
        mov byte [kb_give_up], 1
        jmp short .shut
.whole: test byte [cbx_mode], 1         ; the pad in its own protocol is read here
        jz .nopad
        test byte [kb_state], KB_STOOD
        jnz .nopad
        inc ax
        call ux_top
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jz .joined
        cmp word [cbx_fn+2], 0
        je .joined
        push ds                         ; a client of the BIOS alone gives no INT 33h
        xor bx, bx
        mov ds, bx
        lds bx, [33h*4]
        cmp byte [bx], 0CFh
        je .none33
        mov bx, ds
        test bx, bx
        jz .none33
        inc ah
.none33:
        pop ds
.joined:
        mov byte [ux_state], UX_COMMITTED
        jmp short .peer
.nopad: test byte [kb_state], KB_STOOD | KB_SHUT
        jnz .shut
        mov bl, [kb_ae]
        or bl, [kb_a7]
        jnz .shut
        ; An attempt at the pad that is to be made again has left IRQ 12 masked. It is opened
        ; now where it was open: later the mask may be a client's.
        test byte [kb_flags], KBF_TOUCHED
        jz .source
        cmp byte [irq12_found], 0
        jne .source
        in al, 0A1h
        and al, 0EFh
        out 0A1h, al
        xor al, al
        jmp short .source
.shut:  mov al, 2
        ; RDCUDOS reads no byte of the pad then: one that a BIOS client leaves unread is
        ; the watch's, on a port never opened here too.
        or byte [kb_flags], KBF_TOUCHED
        or byte [kb_state], KB_CLOSED
.source:
        mov byte [ux_state], UX_SOURCE
        or byte [cb+CB_FLAGS+3], CBF_NOPORT
.peer:  or byte [cb+CB_FLAGS+2], CBF_PEER
        pop ds
        pop bx
        pop bp
        retf

; BX is RDCUDOS's segment. It hooks right after this call: what INT 74h and INT 15h are now
; is what it will chain to. Each is believed only where it is this driver's own handler; with
; another program's between, the walk and probe15 judge as beside that program alone.
; DS = CS. Every register is kept.
ux_top: push eax
        push es
        xor ax, ax
        mov es, ax
        mov ax, cs
        shl eax, 16
        mov ax, int74
        cmp [es:74h*4], eax
        jne .bios
        mov [ux_seg], bx
.bios:  mov ax, int15
        cmp [es:15h*4], eax
        jne .r
        mov [ux_seg15], bx
.r:     pop es
        pop eax
        ret

; The producer. Called where record 0049 allows a pointer call:
; INT 08h after the previous handler, and IRQ 12 after the end of interrupt.
; Keeps every register and flag.
ux_tick:
        pushf
        cmp byte [cs:ux_synth], 0
        jne .r
        cmp byte [cs:ux_state], UX_ALONE
        je .alone
        cmp byte [cs:ux_peer], 0        ; RDCUDOS found no multiplex id: no calls
        je .alone
        cmp byte [cs:core_ok], 1
        jne .r
        push cx
        mov cx, UX_RELAY_PACKETS
.again: call ux_pass
        call ux_deliver
        jc .done
        loop .again
.done:  pop cx
.r:     popf
        ret
.alone: cli                             ; without a mailbox too, a client's button is let go
        push ds
        push cs
        pop ds
        call ux_letgo
        pop ds
        cmp byte [cs:ux_zero], 0
        je .r
        call ux_deliver
        jmp short .r

ux_pass:
        cmp byte [cs:busy], 0
        jne .r
        pushf
        cli
        cmp byte [cs:irq_onstk], 0
        jne .out
        cmp byte [cs:handover], 0
        je .dos
        ; Their tokens end where Windows takes over.
        call ux_forget
        jmp .out
.dos:   mov byte [cs:irq_onstk], 1
        mov [cs:irq_ss], ss
        mov [cs:irq_sp], sp
        push cs
        pop ss
        mov sp, irq_stack_top
        pushad
        push ds
        push es
        push cs
        pop ds
        call ux_step
        pop es
        pop ds
        popad
        mov ss, [cs:irq_ss]
        mov sp, [cs:irq_sp]
        mov byte [cs:irq_onstk], 0
.out:   popf
.r:     ret

; DS = CS, interrupts off.
ux_step:
        call ux_letgo                   ; with a registration or without one
        mov ax, [irq0_n]                ; ticks, which go on over midnight
        mov [ux_now], ax
        cmp dword [ux_token], 0
        jne .live
        cmp ax, [ux_try]                ; once a tick: an older slot lapses by itself
        je .r
        mov [ux_try], ax
        push ax
        call ux_register
        pop ax
        cmp dword [ux_token], 0
        je .r
        call ux_retire                  ; a new token knows no relay: serials begin again
        mov dword [ux_serial], 0
        mov byte [ux_fresh], 1
        mov dword [ux_seq], 0
        mov byte [ux_pend], 0
        mov [ux_at], ax
.live:  call ux_windows
        push ax
        cmp byte [ux_pend], 0
        jne .report
        cmp byte [ux_state], UX_COMMITTED
        jne .report                     ; RDCUDOS gives the client its packets itself
        push ax
        call ux_pump
        pop ax
        cmp dword [ux_token], 0
        je .none
.report:
        cmp byte [ux_pend], 0
        jne .send
        call ux_build
        jnc .send
        pop ax
        push ax
        sub ax, [ux_at]
        cmp ax, UX_RENEW_TICKS
        jb .none
        mov edx, UX_OP_RENEW
        xor ecx, ecx
        xor si, si
        jmp .call
.send:  mov byte [ux_pend], 1
        mov edx, UX_OP_REPORT
        mov ecx, 16
        mov si, ux_report
.call:  mov eax, [ux_token]
        mov bl, UX_FN_MAILBOX
        call ux_call
        jz .ok
        cmp ax, UX_E_BUSY               ; BUSY, NOCORE, AWAY: the same report again
        jb .lost
        cmp ax, UX_E_AWAY
        jbe .none
.lost:  call ux_forget                  ; no such registration: a new one next tick
.none:  pop ax
.r:     ret
.ok:    mov byte [ux_pend], 0
        pop ax
        mov [ux_at], ax
        ret

; Stood down with the image out of reach: nothing there lets a button of the pad go. It is
; let go here, for the mailbox's reader and for a client of the BIOS's calls.
ux_letgo:
        cmp byte [missing], 0
        je .r
        test byte [kb_state], KB_STOOD
        jz .r
        cmp byte [cb+CB_MB_BTN], 0
        je .client
        mov byte [cb+CB_MB_BTN], 0
        mov byte [ux_fresh], 1
.client:
        cmp byte [aq_delivered], 0
        je .r
        mov byte [aq_delivered], 0
        push ax
        mov al, [aq_cbgen]
        mov [ux_gen], al
        pop ax
        mov byte [ux_zero], 1
.r:     ret

; In Windows' standard mode, or with a client of the BIOS's calls: CBF_PEERWIN while a
; Windows mouse driver, in real mode too, reads RDCUDOS's mailbox. In standard mode without
; one the core gives the pad back to the BIOS for Windows' own driver.
; RDCUDOS says so by its answer to a read of a relay that does not exist: AWAY while a
; Windows driver has the mailbox, else DENIED. AX is kept.
ux_windows:
        test byte [cb+CB_FLAGS+2], CBF_WINSTD >> 16
        jnz .std
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jnz .std
        and byte [cb+CB_FLAGS+3], ~CBF_PEERWIN
        ret
.std:   cmp al, [ux_wtick]
        je .r
        mov [ux_wtick], al
        pushad
        mov edx, 0FFFFFF00h | UX_OP_READ
        mov ecx, 4
        mov si, ux_report               ; not written: no such relay
        cmp byte [ux_pend], 0
        jne .kept                       ; a report waits there
        call ux_relay_call
        jz .kept
        cmp ax, UX_E_AWAY
        jne .none
        or byte [cb+CB_FLAGS+3], CBF_PEERWIN
        jmp short .kept
.none:  cmp ax, UX_E_BUSY
        je .kept
        and byte [cb+CB_FLAGS+3], ~CBF_PEERWIN
.kept:  popad
.r:     ret

; The registration is gone: so is the relay.
ux_forget:
        mov dword [cs:ux_token], 0
        mov byte [cs:ux_pend], 0
        jmp ux_retire

; The relay ends here, whatever they know of it: no packet of it is delivered
; any more, and a button it holds down is to be let go.
ux_retire:
        mov byte [cs:ux_relay], 0
        mov byte [cs:ux_have], 0
        cmp byte [cs:ux_held], 0
        je .r
        mov byte [cs:ux_held], 0
        mov byte [cs:ux_zero], 1
.r:     ret

; ZF clear when a BIOS pointing device client is enabled with a handler.
ux_client:
        test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jz .r
        cmp word [cs:cbx_fn+2], 0
.r:     ret

; The relay of the USB pointer to the BIOS client (record 0049,
; sections 5.3 and 5.3.1): started for an enabled handler, one packet read at a
; time. DS = CS, interrupts off, a live token.
ux_pump:
        call ux_client
        jz .off
        ; Where the BIOS reads the pad, its packets do not come through here and show no USB
        ; button; the relay goes on all the same, as with RDCUDOS.SYS alone.
        cmp byte [ux_relay], 0
        je .start
        mov al, [aq_cbgen]
        cmp al, [ux_gen]
        jne .replaced
        cmp byte [ux_have], 0
        je .read
        mov ax, [ux_now]                ; a packet not delivered for as long as RDCUDOS
        sub ax, [ux_got]                ; keeps a relay that is not read: it is old
        cmp ax, UX_RENEW_TICKS
        jb .r
        mov bl, UX_OP_CLOSE
        call .end
        jmp ux_retire
.read:  mov edx, [ux_serial]
        shl edx, 8
        mov dl, UX_OP_READ
        mov ecx, 4
        mov si, ux_pkt
        call ux_relay_call
        jnz .failed
        cmp dword [ux_req+20], 4
        jne .r
        mov ax, [ux_now]
        mov [ux_got], ax
        mov byte [ux_have], 1
.r:     ret
.start: cmp byte [ux_zero], 0           ; the last relay's buttons are let go first
        jne .r
        call irq12_route                ; no relay before its packets are known to come through:
        jc .r                           ; it takes the pointer from INT 33h
        mov edx, [ux_serial]
        inc edx
        cmp edx, 0FFFFFFh
        ja .r                           ; no serial is used twice
        shl edx, 8
        mov dl, UX_OP_START
        xor ecx, ecx
        xor si, si
        call ux_relay_call
        jnz .r                          ; refused: the same serial again
        inc dword [ux_serial]
        mov byte [ux_relay], 1
        mov al, [aq_cbgen]
        mov [ux_gen], al
        ret
.failed:
        cmp ax, UX_E_BUSY
        je .r
        jmp ux_retire                   ; their Windows reader, or the relay is gone
.replaced:                              ; nothing is told to the new handler
        mov bl, UX_OP_CLOSE
        call .end
        call ux_retire
        mov byte [ux_zero], 0
        ret
.off:   cmp byte [ux_relay], 0
        je .r
        mov bl, UX_OP_CLOSE
        call .end
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jnz .retire
        mov bl, UX_OP_DISABLED          ; the client switched the device off
        call .end
.retire:
        jmp ux_retire
.end:   mov edx, [ux_serial]
        shl edx, 8
        mov dl, bl
        xor ecx, ecx
        xor si, si
        jmp ux_relay_call

; EDX = operation and serial, ECX = bytes, SI = buffer. AX = status, ZF when 0.
ux_relay_call:
        mov eax, [ux_token]
        mov bl, UX_FN_MAILBOX
        jmp ux_call

; Give the BIOS client the packet read, or the sample that lets the buttons go,
; through a software INT 74h at the live vector, so that what a mouse driver
; does after the BIOS handler returns is done too. On the interrupted stack;
; keeps every register. CF clear when a packet was delivered.
ux_deliver:
        pushf
        cli
        pushad
        push ds
        push es
        cmp byte [cs:ux_have], 0
        jne .want
        cmp byte [cs:ux_zero], 0
        je .none
.want:  call ux_client
        jz .gone                        ; the handler is gone: nothing to tell it
        mov al, [cs:aq_cbgen]
        cmp al, [cs:ux_gen]
        jne .gone                       ; another handler than the one read for
        cmp byte [cs:ux_have], 0
        je .send
        mov ax, [cs:irq0_n]             ; too old: ux_pump ends the relay
        sub ax, [cs:ux_got]
        cmp ax, UX_RENEW_TICKS
        jae .none
.send:  mov bl, SOFT_USB
        call soft74
        jc .none                        ; kept for a later tick
        pop es
        pop ds
        popad
        popf
        clc
        ret
.gone:  mov byte [cs:ux_have], 0
        mov byte [cs:ux_zero], 0
.none:  pop es
        pop ds
        popad
        popf
        stc
        ret

; A software INT 74h at the live vector: BL says for what (ux_irq). Interrupts off. CF set:
; not now, or a handler above did not pass it on. Changes AX, BX and what those handlers
; change.
soft74:
        ; Not within an IRQ 12: Windows' standard mode does not pass a second one on inside the
        ; first, and gives no more of them after it.
        mov al, [cs:handover]
        or al, [cs:in_irq12]
        or al, [cs:bios_irq_depth]
        or al, [cs:cbx_bios]
        or al, [cs:auxdeliv]
        jnz .none                       ; a later tick
        in al, 64h                      ; no byte is there for a handler above to take
        test al, 01h
        jnz .none
        mov al, 0Bh                     ; the second PIC's in-service register
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah
        out 0A0h, al
        test ah, 10h
        jnz .none
        in al, 0A1h
        push ax
        or al, 10h
        out 0A1h, al
        mov byte [cs:auxdeliv], 1
        call irq12_route                ; only down a chain that is seen to come to int74:
        mov ah, 1                       ; another handler may read port 60h, and take a key
        jnc .down
        test byte [cs:kb_state], KB_STOOD ; the pad is gone for good and nothing will show the
        jz .made                        ; way any more: the client alone is called, to let
        cmp byte [cs:ux_zero], 0        ; its button go
        je .made
        cmp byte [cs:ux_have], 0
        jne .made
        mov [cs:ux_synth], bl
        pushf
        push cs
        call ux_irq
        xor ah, ah
        jmp short .made
.down:  mov [cs:ux_synth], bl
        int 74h
        cli
        xor ah, ah
        xchg ah, [cs:ux_synth]          ; still set: a handler above did not pass it on
        ; (AH not 0: not delivered)
        test ah, ah
        jz .made
        cmp byte [cs:cp_state], CP_PROVED
        jne .made
        mov byte [cs:cp_state], CP_NEW  ; the proof does not hold any more
.made:  mov byte [cs:auxdeliv], 0
        pop bx
        and bl, 10h                     ; IRQ 12's mask bit alone, as it was
        in al, 0A1h
        and al, 0EFh
        or al, bl
        out 0A1h, al
        test ah, ah
        jnz .none
        clc
        ret
.none:  stc
        ret

; int74 with ux_synth set: no port read, no BIOS handler, no end of interrupt.
ux_irq:
        cmp byte [cs:ux_synth], SOFT_PAD
        mov byte [cs:ux_synth], 0
        jne .usb
        mov byte [cs:auxdeliv], 0       ; aux_deliver's own mark
        call aux_deliver
        mov byte [cs:auxdeliv], 1
        iret
.usb:
        push ds
        push es
        pushad
        push cs
        pop ds
        xor bx, bx                      ; X in BL, Y in BH
        mov al, 08h                     ; the zero sample
        or al, [ux_held]
        cmp byte [ux_have], 0
        je .held
        mov al, [ux_pkt]
        mov bl, [ux_pkt+1]
        mov bh, [ux_pkt+2]
        mov ah, al
        and ah, 7
        mov [ux_held], ah
        mov byte [ux_have], 0
        jmp .go
.held:  mov byte [ux_zero], 0
.go:    or al, [aq_delivered]           ; the native buttons
        xor ah, ah
        push ax
        movzx ax, bl
        push ax
        movzx ax, bh
        push ax
        push word 0
        sti
        call far [cbx_fn]
        cli
        add sp, 8
        popad
        pop es
        pop ds
        iret

; INT 15h after a successful call, from int15 with its frame at BP: function 06h's status
; shows the buttons the client was given, the relay's and the pad's (left at bit 2, right at
; bit 0): the BIOS knows nothing of either. Changes no register.
ux_status:
        cmp word [bp+22], 0C206h
        jne .r
        cmp byte [bp+21], 0             ; BH: the status subfunction
        jne .r
        push ax
        mov al, [cs:ux_held]
        or al, [cs:aq_delivered]
        test al, 1
        jz .right
        or byte [bp+8], 4
.right: test al, 2
        jz .left
        or byte [bp+8], 1
.left:  pop ax
.r:     ret

ux_register:
        mov eax, 1                      ; mailbox protocol
        mov edx, UX_SOURCE_FLAGS
        cmp byte [ux_state], UX_COMMITTED
        jne .flags
        or dl, 1
.flags: mov ecx, 16
        mov si, ux_name
        mov bl, UX_FN_REGISTER
        call ux_call
        jnz .r
        mov eax, [ux_req+12]
        mov [ux_token], eax
.r:     ret

; BL = function, EAX = arg1, EDX = arg2, ECX = payload bytes, SI = payload
; (ECX 0: none). Returns AX = status, ZF when 0.
ux_call:
        xor bh, bh
        mov [ux_req], bx
        mov word [ux_req+2], 0
        mov dword [ux_req+4], UX_SOURCE_ID
        mov [ux_req+8], eax
        mov [ux_req+12], edx
        mov [ux_req+16], ecx
        mov dword [ux_req+20], 0
        mov dword [ux_req+24], 0
        mov dword [ux_req+28], 0
        jcxz .nobuf
        mov [ux_req+24], si
        mov [ux_req+26], cs
.nobuf: push cs
        pop es
        mov bx, ux_req
        mov ah, [ux_peer]
        mov al, 01h
        mov cx, UX_CALL_CX
        push ds
        int 2Fh
        pop ds
        test ax, ax
        ret

; The next report from the mailbox. CF set when there is none. A BIOS pointing device
; client takes the pointer, and the buttons told are let go.
ux_build:
        test word [cb+CB_FLAGS], CBF_MBOX
        jnz .none
        xor eax, eax
        mov [ux_report], eax
        mov [ux_report+4], eax
        mov [ux_report+8], eax
        test byte [cb+CB_FLAGS+3], CBF_PEERWIN
        jnz .mbox                       ; a Windows reader comes before the client
        test word [cb+CB_FLAGS], CBF_AUXBIOS
        jz .mbox
        cmp word [cbx_fn+2], 0
        je .mbox
        cmp byte [ux_btn], 0
        jne .make
        jmp .none
.mbox:  test byte [cb+CB_MB_FLAGS], MB_UNREAD
        jnz .take
        cmp byte [ux_fresh], 0
        je .none
        mov al, [cb+CB_MB_BTN]
        mov [ux_report+9], al
        jmp .make
.take:  mov al, [cb+CB_MB_BTN]
        mov [ux_report+9], al
        xor al, al
        xchg al, [cb+CB_MB_DZ]
        mov [ux_report+8], al
        xor al, al
        xchg al, [cb+CB_MB_FLAGS]
        xor ebx, ebx
        xchg ebx, [cb+CB_MB_DX]        ; dx and dy
        test al, MB_ABS
        jnz .abs
        mov [ux_report], ebx
        jmp .make
.abs:   mov bx, [cb+CB_MB_ABSX]
        mov [ux_report+4], bx
        mov bx, [cb+CB_MB_ABSY]
        mov [ux_report+6], bx
        mov byte [ux_report+11], 1
.make:  and byte [ux_report+9], 1Fh
        mov al, [ux_report+9]
        mov [ux_btn], al
        mov byte [ux_report+10], UX_SOURCE_ID
        inc dword [ux_seq]
        mov eax, [ux_seq]
        mov [ux_report+12], eax
        mov byte [ux_fresh], 0
        clc
        ret
.none:  stc
        ret
