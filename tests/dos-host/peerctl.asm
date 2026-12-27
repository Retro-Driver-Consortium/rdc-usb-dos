; PEERCTL.COM - foreground mailbox for design record 0004, section 15.
; Test code written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

        bits 16
        org 100h

        jmp near start
        db 'PEERCTL1'
        dw mailbox, idle, hold.pending, done
mailbox:
command db 0
phase   db 0                            ; idle, gate armed, done, timed out
win_cx  dw 0
xhci_cs dd 0                           ; PCI Command and Status
peer_cs dd 0
xhci_il dw 0                           ; PCI Interrupt Line and Pin
peer_il dw 0
pirq    dd 0                           ; PIIX PIRQ A through D
elcr    dw 0
masks   dw 0                           ; master, then slave
event   db 0                           ; RTCSTOP W's BIOS wait flag
wait_cf db 0

start:  mov bx, cs
        mov si, announce
        cld
.emit:  lodsb
        test al, al
        jz .hex
        out 0E9h, al
        jmp short .emit
.hex:   mov cx, 4
.digit: rol bx, 4
        mov al, bl
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .out
        add al, 7
.out:   out 0E9h, al
        loop .digit
        mov al, 10
        out 0E9h, al
        call sample
        mov byte [phase], 2
idle:   mov al, [command]
        test al, al
        jz idle
        mov byte [command], 0
        mov byte [phase], 0
        cmp al, 3
        jbe hold
        cmp al, 4
        je windows_start
        cmp al, 5
        je windows_end
        cmp al, 6
        je keyboard_restart
        cmp al, 7
        je bios_restart
        cmp al, 8
        je exit
        ; Command 9 reads the same fixture data with IF briefly clear.
complete:
        call sample
        mov byte [phase], 2
done:   jmp idle

hold:   mov bl, al
        pushf
        cli
        mov dx, 0CF8h
        in eax, dx
        push eax
        call pit
        mov si, ax
        mov ecx, 4000000                ; second bound if the PIT stops
        mov di, 180                     ; bound by PIT wraps, independent of guest IF
        mov byte [phase], 1
.wait:  dec ecx
        jz .timeout
        call pins
        xor bh, bh
        mov eax, [xhci_cs]
        and eax, 00080400h
        cmp eax, 00080000h
        jne .peer
        or bh, 2
.peer:  mov eax, [peer_cs]
        and eax, 00080400h
        cmp eax, 00080000h
        jne .test
        or bh, 1
.test:  and bh, bl
        cmp bh, bl
        je .pending
        call pit
        cmp ax, si
        mov si, ax
        jbe .wait
        dec di
        jnz .wait
.timeout:
        mov byte [phase], 3
        jmp short .leave
.pending:
        mov byte [phase], 2
.leave:
        pop eax
        mov dx, 0CF8h
        out dx, eax
        popf
        jmp done

pit:    ; 8254 counter 0 latch, LSB followed by MSB
        xor al, al
        out 43h, al
        in al, 40h
        mov ah, al
        in al, 40h
        xchg al, ah
        ret

sample: pushf
        cli
        mov dx, 0CF8h
        in eax, dx
        push eax
        mov eax, 8000183Ch
        call config
        mov [xhci_il], ax
        mov eax, 8000383Ch
        call config
        mov [peer_il], ax
        mov eax, 80000860h              ; PIIX3, PCI configuration registers
        call config
        mov [pirq], eax
        in al, 21h
        mov [masks], al
        in al, 0A1h
        mov [masks+1], al
        mov dx, 04D0h                  ; PC ELCR, low then high byte
        in al, dx
        mov [elcr], al
        inc dx
        in al, dx
        mov [elcr+1], al
        call pins
        pop eax
        mov dx, 0CF8h
        out dx, eax
        popf
        ret

pins:   mov eax, 80003804h
        call config
        mov [peer_cs], eax
        mov eax, 80001804h
        call config
        mov [xhci_cs], eax
        ret

config: mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        in eax, dx
        ret

windows_start:
        ; RTCSTOP W's one-second BIOS event wait is outstanding at 1605h.
        push ds
        push es
        push ds
        pop es
        mov bx, event
        mov cx, 000Fh
        mov dx, 4240h
        mov ax, 8300h
        int 15h
        pop es
        pop ds
        setc byte [wait_cf]
        ; The broadcast register contract is the same as WINSIM.COM's.
        push ds
        push es
        xor bx, bx
        mov ds, bx
        mov es, bx
        xor si, si
        xor cx, cx
        xor dx, dx
        mov di, 030Ah
        mov ax, 1605h
        int 2Fh
        pop es
        pop ds
        mov [win_cx], cx
        jmp complete

windows_end:
        push ds
        push es
        xor dx, dx
        mov ax, 1606h
        int 2Fh
        pop es
        pop ds
        jmp complete

keyboard_restart:
        ; RTCSTOP K's keyboard intercept, with the BIOS flags restored.
        cli
        push ds
        xor ax, ax
        mov ds, ax
        mov bl, [0417h]
        or byte [0417h], 0Ch
        pop ds
        push bx
        push ds
        push es
        mov ax, 4F53h
        stc
        int 15h
        pop es
        pop ds
        pop bx
        cli
        push ds
        xor ax, ax
        mov ds, ax
        mov [0417h], bl
        pop ds
        sti
        jmp complete

bios_restart:
        int 19h
exit:   ; Trial keys are left in the BIOS buffer while DOS is outside its
        ; prompt. Discard them before sending DOS the copy commands.
        mov ax, 40h
        mov es, ax
        cli
        mov ax, [es:1Ch]
        mov [es:1Ah], ax
        sti
        mov si, finished
.emit:  lodsb
        test al, al
        jz .dos
        out 0E9h, al
        jmp short .emit
.dos:   mov ax, 4C00h
        int 21h

announce db 'PEERCTL ', 0
finished db 'PEERCTL END', 10, 0
