; rdculapz.inc - RDCULAP.SYS: the start of the I2C keyboard's part (design record 0061,
; sections 2 and 5). INIT only: included after the resident end. Written new in rdc-usb-dos.

; After the image's start, which has set ky_on where /I2CKBD is on the line: 1 it is in
; force, 2 there is no keyboard controller, 3 /NOKBC is given too. DS = CS.
ky_start:
        cmp byte [ky_on], 0
        je .off
        mov dx, msg_ky_port
        cmp byte [ky_on], 2
        je .say
        mov dx, msg_ky_nokbc
        ja .say
        mov dx, msg_ky_plat
        cmp byte [ring_answered], 0
        je .say
        mov ax, [platform_seg]          ; its own handler of INT 28h, for a wait inside DOS
        cmp ax, [old28+2]
        jne .other
        mov byte [ky_p28], 1
.other: or byte [kb_flags], KBF_KEYS    ; an AEh is owed and paid without a pad too
        or byte [cb+CB_FLAGS+3], CBF_I2CKBD
        mov al, 16h
        mov di, old16
        mov dx, int16
        call hook
        call ky_wire
        cmp byte [ky_p28], 0
        jne .mark
        mov dx, msg_ky_between
        call print
.mark:  call ky_given
        jc .done
        call ky_bios
        cmp ax, dx
        je .done
        mov dx, msg_ky_bios
        call print
.done:  ret
.say:   mov byte [ky_on], 0
        call print
.off:   ret                             ; the part is DOS's again (hdr_end)

; The places in rdculap.asm, filled. Its handlers are hooked by now.
ky_wire:
        mov word [hdr_end], ky_end
        pushf
        cli
        mov si, ky_calls
.next:  lodsw
        mov di, ax
        lodsw
        sub ax, di
        sub ax, 3
        mov byte [di], 0E8h
        mov [di+1], ax
        cmp si, ky_calls_end
        jb .next
        mov word [..@ky_at_keys], 00EBh | ((kq_drain.aux - ..@ky_at_keys - 2) << 8)
        mov word [..@ky_at_c2+2], ky_c2pass - ..@ky_at_c2 - 4
        mov word [..@ky_at_unhook], old16
        mov word [..@ky_at_unhook+2], 0FFFFh - (int16 - $$)
        popf
        ret
ky_calls:
        dw ..@ky_at_drain, ky_drain
        dw ..@ky_at_15, ky_seen
        dw ..@ky_at_win, ky_flush
        dw ..@ky_at_enh, ky_enh
        dw ..@ky_at_19, ky_bye
        dw ..@ky_at_08, ky_tick
        dw ..@ky_at_28, ky_say
ky_calls_end:

; DX = the digits after /I2CKBD:. CF set where there are none.
ky_given:
        mov si, optline
.find:  cmp byte [si], 0
        je .none
        cmp dword [si], 'I2CK'
        jne .next
        cmp dword [si+4], 'BD:'         ; and a zero: no digits
        je .none
        mov eax, [si+4]
        and eax, 0FFFFFFh
        cmp eax, 'BD:'
        je .digits
.next:  inc si
        jmp .find
.digits:
        add si, 7
        xor dx, dx
        mov cx, 4
.digit: lodsb
        sub al, '0'
        cmp al, 9
        jbe .value
        sub al, 'A' - '0' - 10
        cmp al, 10
        jb .none
        cmp al, 15
        ja .none
.value: shl dx, 4
        or dl, al
        dec cx
        jnz .digit
        clc
        ret
.none:  stc
        ret

; AX = the BIOS's mark (record 0061, section 2). Keeps DX.
ky_bios:
        push dx
        push es
        mov ax, 0F000h
        mov es, ax
        xor dx, dx
        mov di, 0FFF5h
        mov cx, 8
        call ky_sum
        xor di, di                      ; the SMBIOS entry point, on a paragraph
.entry: cmp dword [es:di], '_SM_'
        jne .nx
        movzx cx, byte [es:di+5]
        cmp cl, 1Eh
        jb .nx
        mov si, di
        xor al, al
.sum:   add al, [es:si]
        inc si
        loop .sum
        test al, al
        jz .found
.nx:    add di, 16
        jnz .entry
        jmp .out
.found: mov eax, [es:di+18h]            ; the table and its length
        movzx ecx, word [es:di+16h]
        lea edx, [eax+ecx]
        cmp edx, 100000h
        ja .none
        cmp ecx, 0FFF0h - 16
        ja .none
        mov di, ax
        and di, 0Fh
        shr eax, 4
        mov es, ax
        mov si, di
        add si, cx                      ; its end
.type:  mov ax, di
        add ax, 6
        cmp ax, si
        ja .none
        movzx cx, byte [es:di+1]
        cmp cl, 4
        jb .none
        mov bx, di
        add bx, cx                      ; the strings
.text:  lea ax, [bx+2]
        cmp ax, si
        ja .none
        cmp word [es:bx], 0
        je .whole
        inc bx
        jmp .text
.whole: add bx, 2
        cmp byte [es:di], 0
        je .bios
        cmp byte [es:di], 127
        je .none
        mov di, bx
        jmp .type
.none:  mov ax, 0F000h                  ; the date alone
        mov es, ax
        xor dx, dx
        mov di, 0FFF5h
        mov cx, 8
        call ky_sum
        jmp short .out
.bios:  push es
        push di
        mov ax, 0F000h
        mov es, ax
        xor dx, dx
        mov di, 0FFF5h
        mov cx, 8
        call ky_sum
        pop di
        pop es
        mov cx, bx
        sub cx, di
        call ky_sum
.out:   mov ax, dx
        pop es
        pop dx
        ret
; DX turned left by a bit and a byte added, for the CX bytes at ES:DI
ky_sum: rol dx, 1
        mov al, [es:di]
        xor ah, ah
        add dx, ax
        inc di
        loop ky_sum
        ret

; DRAFTS
msg_ky_port     db 'RDCULAP: /I2CKBD is not used: this PC has no keyboard controller.', 13, 10, '$'
msg_ky_nokbc    db 'RDCULAP: /I2CKBD is not used together with /NOKBC.', 13, 10, '$'
msg_ky_plat     db 'RDCULAP: /I2CKBD is not used: put PLATDRV.SYS above RDCULAP.SYS in CONFIG.SYS.', 13, 10, '$'
msg_ky_between  db 'RDCULAP: put PLATDRV.SYS directly above RDCULAP.SYS in CONFIG.SYS, or the built-in', 13, 10
                db 'keyboard does not answer at some of DOS',39,'s questions.', 13, 10, '$'
msg_ky_bios     db 'RDCULAP: the BIOS of this PC has changed. Run Setup again to test the built-in', 13, 10
                db 'keyboard.', 13, 10, '$'
