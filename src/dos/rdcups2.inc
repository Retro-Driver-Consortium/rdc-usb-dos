; rdcups2.inc - RDCUDOS.SYS: a PS/2 mouse read through the BIOS for the Windows 3.x
; mouse driver of real and standard mode.
;
; Written new in rdc-usb-dos (design record 0006, section 3, change M7; roadmap question
; 108: "PS/2 via BIOS (Recommended)", a narrow exception to D4). Windows 3.x loads one
; mouse driver, so RDCUMOUS.DRV takes the place of Windows' own and a PS/2 mouse would
; go dead. While that driver reads the mailbox and asks for it (function 03h, BL bits
; 2 and 3; rdcumx.inc), the shell gives the BIOS a handler of its own through the BIOS's
; pointing device calls and adds each packet's motion and buttons to the same mailbox
; the USB mouse fills; the Windows driver reads it on its timer tick as before. The
; keyboard controller is not touched here, only the BIOS's calls are made, and the
; handler runs inside the BIOS's IRQ 12, in real mode, also while Windows runs in
; standard mode, where a handler in the Windows driver's protected-mode code could not
; be called by the BIOS. Basic motion and three buttons, no wheel.
; Included by rdcures.inc in the resident part.
;
; No USB motion twice: the calls go to the BIOS beneath this driver (old15), not
; through c2_serve, so the flags of a DOS mouse driver's handler are not touched, and
; while the mode is on the image writes no USB packet for any handler (CBF_WINMBOX,
; rdcukq.c).
;
; Giving the BIOS back (change M9, after a review of the first form): every step of
; the taking is undone where a later one fails, and at the mode's end, by ps2_restore:
; disabled first (so that the handler here is called no more), then the handler a DOS
; mouse driver gave the BIOS through this driver, or none where it gave none; where
; no handler was ever given through this driver since it loaded (c2_seen 0), the one
; the BIOS had is not known (a mouse driver loaded before this one may have set it, and
; the BIOS has no call that reads it): the BIOS is left with no handler and the device
; disabled, as Windows' own mouse driver leaves it, for that mouse driver's next reset
; to set up again; then the rate, resolution and scaling a DOS mouse driver set through
; this driver (c2_rate, c2_res, c2_scale; the defaults where none) given again, the
; device enabled again where it was, and the two PIC mask bits put back as found. A
; call that fails keeps the device this file's (ps2_state 2: the handler here ignores
; packets), and the giving is tried again at the next start, before anything is taken,
; or ends when a DOS mouse driver gives the BIOS a handler of its own (c2_serve). While
; the BIOS's calls run, the keyboard controller's queue is not drained (kbc_hold), so
; that no byte for the keyboard comes between a command to the pointing device and its
; answer.

ps2_state       db 0                    ; 0 the BIOS's, 1 this file's, 2 a giving back failed
ps2_m1          db 0                    ; IRQ 12's bit (10h) of the second PIC's mask as found
ps2_m0          db 0                    ; the cascade's bit (04h) of the first PIC's mask as found

; the BIOS's own INT 15h, AX and BH (and ES:BX) as for it, retried on a transmission
; error (AH 04h) as WINUSB's i15 retries it; CF set on failure. The queue's drain held.
ps2_bios:
        inc byte [cs:kbc_hold]
        push cx
        mov cx, 5
.r:     push ax
        push bx
        pushf
        call far [cs:old15]
        pop bx
        jnc .ok
        cmp ah, 4
        pop ax
        jne .f
        loop .r
.f:     pop cx
        dec byte [cs:kbc_hold]
        stc
        ret
.ok:    pop ax
        pop cx
        dec byte [cs:kbc_hold]
        clc
        ret

; the mode's start with BL bit 3: a giving back that failed tried first; the masks as
; found kept; initialised for three-byte packets, this file's handler given, enabled,
; IRQ 12 and the cascade unmasked. Where a call fails, all of it undone (ps2_restore)
ps2_take:
        push ax
        push bx
        push es
        cmp byte [cs:ps2_state], 0
        je .t
        call ps2_restore
        jc .x
.t:     pushf
        cli
        in al, 0A1h
        and al, 10h
        mov [cs:ps2_m1], al
        in al, 21h
        and al, 04h
        mov [cs:ps2_m0], al
        popf
%if RDCU_API_V09
        pushf
        cli
        mov byte [cs:ps2_btn], 0
        mov byte [cs:ps2_state], 1
        test byte [cs:ptr_slot+RDCU_PTR_SLOT_FLAGS], RDCU_PTR_F_DISJOINT
        jnz .disjoint
        call ptr_stop
.disjoint:
        popf
%else
        mov byte [cs:ps2_btn], 0
        mov byte [cs:ps2_state], 1
%endif
        mov ax, 0C205h
        mov bh, 3
        call ps2_bios
        jc .back
        mov ax, 0C207h
        push cs
        pop es
        mov bx, ps2_cb
        call ps2_bios
        jc .back
        mov ax, 0C200h
        mov bh, 1
        call ps2_bios
        jc .back
        pushf
        cli
        in al, 0A1h
        and al, 0EFh
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        out 21h, al
        popf
        jmp .x
.back:  call ps2_restore
.x:     pop es
        pop bx
        pop ax
        ret

; the mode's end: given back where it was taken, or where a giving back failed
ps2_give:
        cmp byte [cs:ps2_state], 0
        je .x
        call ps2_restore
.x:     ret

; The BIOS's pointing device given back as the head of this file says; CF set, and
; ps2_state 2, where a call failed; ps2_state 0 otherwise. The PS/2 buttons taken out of
; the mailbox's in either case, so that none stays pressed for DOS.
ps2_restore:
        push ax
        push bx
        push cx
        push es
%if RDCU_API_V09
        pushf
        cli
        mov byte [cs:ps2_state], 2      ; the handler here ignores packets from now on
        mov byte [cs:ptr_res+RDCU_PTR_RES_BIOS_HELD], 0
        call ptr_merge_held
        call ptr_publish_held
        popf
%else
        mov byte [cs:ps2_state], 2      ; the handler here ignores packets from now on
%endif
        xor cl, cl                      ; failures
        mov ax, 0C200h
        xor bh, bh
        call ps2_bios
        adc cl, 0
        xor bx, bx
        mov es, bx
        cmp byte [cs:c2_seen], 0
        je .h
        les bx, [cs:c2_handler]
.h:     mov ax, 0C207h
        call ps2_bios
        adc cl, 0
        xor bx, bx                      ; the rate's code, from the rate in hertz
.ri:    mov al, [cs:c2_rates+bx]
        cmp al, [cs:c2_rate]
        je .rf
        inc bx
        cmp bx, 7
        jb .ri
        mov bx, 5
.rf:    mov bh, bl
        mov ax, 0C202h
        call ps2_bios
        adc cl, 0
        mov ax, 0C203h
        mov bh, [cs:c2_res]
        call ps2_bios
        adc cl, 0
        mov bh, 1
        cmp byte [cs:c2_scale], 0
        je .sc
        mov bh, 2
.sc:    mov ax, 0C206h
        call ps2_bios
        adc cl, 0
        cmp byte [cs:c2_seen], 0
        je .m
        cmp dword [cs:c2_handler], 0
        je .m
        test word [cs:cb+CB_FLAGS], CBF_AUXBIOS
        jz .m
        mov ax, 0C200h
        mov bh, 1
        call ps2_bios
        adc cl, 0
.m:     pushf
        cli
        in al, 0A1h
        and al, 0EFh
        or al, [cs:ps2_m1]
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        or al, [cs:ps2_m0]
        out 21h, al
        mov byte [cs:ps2_btn], 0
%if !RDCU_API_V09
        mov al, [cs:mb_btn]
        and al, 18h
        or al, [cs:c2_btn]
        mov [cs:mb_btn], al
        inc byte [cs:mb_seq]
%endif
        popf
        test cl, cl
        jnz .fail
        mov byte [cs:ps2_state], 0
        clc
        jmp .x
.fail:  stc
.x:     pop es
        pop cx
        pop bx
        pop ax
        ret

; The BIOS's call of the handler (IBM's convention, record 0003, section 6.6): four
; words on the stack, the status, X, Y and 0, a far return. Only while the device is
; this file's (ps2_state 1): the motion into the mailbox (Y turned round: down is
; positive there), the presses latched as the image latches them (mb_flags bits 4 to
; 6), and the sequence counted. Record 0049 section 3 merges all three held masks
; before latching the aggregate press. The comparison profile uses c2_btn.
; An overflow packet keeps its buttons and drops its motion. Both writers
; commit with interrupts off.
ps2_cb:
        push bp
        mov bp, sp
%if RDCU_API_V09
        push eax
%else
        push ax
%endif
        push bx
        pushf
        cli
        cmp byte [cs:ps2_state], 1
        jne .x
%if RDCU_API_V09
        cmp byte [cs:ho_on], 0
        jne .x
        cmp byte [cs:rst_on], 0
        jne .x
        cmp byte [cs:stop_run], 0
        jne .x
%endif
        mov bl, [bp+0Ch]                ; the status
        test bl, 0C0h
        jnz .btn
        movzx ax, byte [bp+0Ah]         ; X, its sign in bit 4
        test bl, 10h
        jz .xp
        or ah, 0FFh
.xp:
%if RDCU_API_V09
        test byte [cs:mb_flags], 1
        jz .relx
        mov bx, mb_absx
        call ps2_adjust_abs
        jmp .ydelta
.relx:  mov bx, mb_dx
        call ps2_add_relative
.ydelta:
        mov bl, [bp+0Ch]
%else
        add [cs:mb_dx], ax
%endif
        movzx ax, byte [bp+08h]         ; Y, positive upwards, its sign in bit 5
        test bl, 20h
        jz .yp
        or ah, 0FFh
.yp:
%if RDCU_API_V09
        neg ax
        test byte [cs:mb_flags], 1
        jz .rely
        mov bx, mb_absy
        call ps2_adjust_abs
        jmp .ybuttons
.rely:  mov bx, mb_dy
        call ps2_add_relative
.ybuttons:
        mov bl, [bp+0Ch]
%else
        sub [cs:mb_dy], ax
%endif
.btn:   and bl, 07h
%if RDCU_API_V09
        mov [cs:ps2_btn], bl
        mov [cs:ptr_res+RDCU_PTR_RES_BIOS_HELD], bl
        call ptr_merge_held
        mov bl, [cs:mb_btn]
        not bl
        and bl, al
        and bl, 7
        shl bl, 4
        or [cs:mb_flags], bl
        call ptr_publish_held
%else
        mov al, [cs:ps2_btn]
        mov [cs:ps2_btn], bl
        not al
        and al, bl                      ; pressed since the last packet
        shl al, 4
        or [cs:mb_flags], al
        mov al, [cs:mb_btn]
        and al, 18h
        or al, [cs:c2_btn]
        or al, bl
        mov [cs:mb_btn], al
        inc byte [cs:mb_seq]
%endif
.x:     popf
        pop bx
%if RDCU_API_V09
        pop eax
%else
        pop ax
%endif
        pop bp
        retf

%if RDCU_API_V09
; Match the image mailbox's signed relative limit (record 0049 section 3).
ps2_add_relative:
        push edx
        movsx edx, ax
        movsx eax, word [cs:bx]
        add edx, eax
        cmp edx, -32000
        jge .upper
        mov dx, -32000
        jmp .store
.upper: cmp edx, 32000
        jle .store
        mov dx, 32000
.store: mov [cs:bx], dx
        pop edx
        ret

; Record 0049 section 3: adjust a pending absolute sample by 64 per count.
ps2_adjust_abs:
        push edx
        movsx edx, ax
        shl edx, 6
        movzx eax, word [cs:bx]
        add edx, eax
        jns .upper
        xor edx, edx
.upper: cmp edx, 0FFFFh
        jbe .store
        mov dx, 0FFFFh
.store: mov [cs:bx], dx
        pop edx
        ret
%endif
