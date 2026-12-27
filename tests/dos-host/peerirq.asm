; PEERIRQ.SYS - PCI serial peer for design record 0004, section 15.
; Test code written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

        bits 16
        org 0

        dd -1
        dw 8000h, strategy, request
        db 'RDCPEER$'

packet dd 0

        db 'PEERMB1!'
old73   dd 0
new73   dd 0
rx_count dd 0
uart    dw 0
last_rx db 0
ready   db 0

strategy:
        mov [cs:packet], bx
        mov [cs:packet+2], es
        retf

request:
        pushf
        pushad
        push ds
        push es
        lds bx, [cs:packet]
        mov word [bx+3], 0100h
        cmp byte [bx+2], 0
        jne .done
        cli
        xor ax, ax
        mov es, ax
        mov eax, [es:73h*4]
        mov [cs:old73], eax
%ifndef PASSIVE
        ; QEMU docs/specs/pci-serial.rst, single-port card. PCI Local
        ; Bus Specification 3.0, Configuration Space Header and
        ; Configuration Mechanism #1.
        mov dx, 0CF8h
        in eax, dx
        push eax
        mov eax, 80003800h
        call config
        cmp eax, 00021B36h
        jne .invalid
        mov eax, 8000383Ch
        call config
        cmp ax, 010Bh
        jne .invalid
        mov eax, 80003804h
        call config
        and ax, 0401h
        cmp ax, 1
        jne .invalid
        mov eax, 80003810h
        call config
        test al, 1
        jz .invalid
        and eax, 0FFFFFFFCh
        cmp eax, 100h
        jb .invalid
        cmp eax, 0FFF8h
        ja .invalid
        test al, 7
        jnz .invalid
        mov [cs:uart], ax
        pop eax
        mov dx, 0CF8h
        out dx, eax

        mov word [es:73h*4], handle73
        mov [es:73h*4+2], cs
        mov eax, [es:73h*4]
        mov [cs:new73], eax

        ; PC16550D, Registers (LCR, FCR, MCR, IER). Disable other UART
        ; causes before opening the PIC inputs.
        mov dx, [cs:uart]
        add dx, 3
        mov al, 3
        out dx, al
        sub dx, 2
        xor al, al
        out dx, al
        inc dx
        out dx, al
        add dx, 2
        mov al, 8
        out dx, al
        sub dx, 3
        mov al, 1
        out dx, al
        ; 8259A OCW1. Keep every other mask bit as found.
        in al, 0A1h
        and al, 0F7h
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        out 21h, al
%endif
        mov byte [cs:ready], 1
        jmp short .publish
%ifndef PASSIVE
.invalid:
        pop eax
        mov dx, 0CF8h
        out dx, eax
%endif
.publish:
        mov word [bx+0Eh], resident_end
        mov [bx+10h], cs
        mov si, announce
        mov bx, cs
        call report
.done:  pop es
        pop ds
        popad
        popf
        retf

%ifndef PASSIVE
config:
        mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        in eax, dx
        ret

handle73:
        pushf
        cli
        push ax
        push dx
        mov dx, [cs:uart]
        add dx, 2
        in al, dx
        and al, 0Fh
        cmp al, 4                       ; receive data available, FIFO off
        jne .chain
        add dx, 3
.drain: in al, dx
        test al, 1
        jz .ack
        sub dx, 5
        in al, dx
        mov [cs:last_rx], al
        inc dword [cs:rx_count]
        add dx, 5
        jmp short .drain
.ack:   mov al, 63h                     ; 8259A OCW2, specific EOI
        out 0A0h, al
        mov al, 62h
        out 20h, al
        pop dx
        pop ax
        popf
        iret
.chain: pop dx
        pop ax
        popf
        jmp far [cs:old73]
%endif

report: mov al, [cs:si]
        inc si
        test al, al
        jz .hex
        out 0E9h, al
        jmp short report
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
        ret
announce db 'PEERIRQ ', 0

resident_end:
