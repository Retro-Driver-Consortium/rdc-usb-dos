; apmfake.asm - APMFAKE.SYS, a DOS device driver that stands, beneath the DOS
; driver, for an APM BIOS's behaviour QEMU's SeaBIOS does not have, for the
; readings of tests/dos-host/apmrun.py (design record 0002, section 4.15).
; Loaded before RDCUDOS.SYS, it is on INT 15h's chain after the driver's hook,
; so the driver takes what it answers for the BIOS's answer.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; A character device named RDCAPMF$ that answers every request done; at INIT it
; hooks INT 15h and INT 08h and stays resident. Its INT 15h:
;   AX=53F0h  BL bit 0: make a suspend's loss at the next AX=5307h, BX=0001h,
;             CX=0001h or 0002h; BL bit 1: answer the next AX=530Bh with
;             BX=0003h (normal resume), CX=0000h, carry clear; BL bit 2: with
;             that loss, each OHCI, EHCI and xHCI also put into its state after
;             power-on by its own reset (below); BL bit 3: with that loss, the
;             time stamp counter written zero (WRMSR 10h); BL bit 4: a suspend
;             made by this driver from the timer, CX ticks later (below).
;             Returns AX=0.
;   AX=53F1h  returns BX = the losses made, CX = the resume events given, DX =
;             the controllers reset by their registers, SI = the timed suspend's
;             answer (0 while none was made; else bit 15 set, AH's low seven
;             bits in bits 8 to 14, bit 0 the carry), DI = the times the time
;             stamp counter was written zero.
;   AX=5307h  with a loss asked, before the BIOS's call: with bit 2, each OHCI
;             (class 0C0310h) reset by HcCommandStatus's HostControllerReset and
;             HcControl written 0 (OHCI 1.0a, sections 7.1.2 and 7.1.3:
;             USBRESET), each EHCI (0C0320h) halted and reset by USBCMD's HCRESET
;             (EHCI 1.0, section 2.3.1; the reset also clears CONFIGFLAG, section
;             2.3.8), each xHCI (0C0330h) whose registers lie below 4 GB halted
;             and reset by USBCMD's HCRST (xHCI 1.2, section 5.4.1), through a
;             flat FS with A20 opened by port 92h (real mode only: in
;             virtual-8086 mode none is reset, and a line says so; an EHCI or
;             xHCI not seen halted is not reset, and a reset whose end is not
;             seen (HCRESET, HCRST and CNR, HostControllerReset clear) is not
;             counted: each says "FAILED" on port E9h); then each
;             UHCI (class 0C0300h, found by the PCI BIOS, INT 1Ah B103h) reset
;             by its command register (HCRESET, bit 1 at its I/O base), then the
;             PCI command register of every USB controller (class 0C03xxh with
;             programming interface 00h, 10h, 20h or 30h) written 0000h, as a
;             resume that left them without power and unconfigured would; with
;             bit 3 the time stamp counter written zero (real mode, a processor
;             whose CPUID gives both TSC and MSR); then the BIOS's call, as
;             every other.
; Its INT 08h: the BIOS's handler first; then, where a timed suspend is due, with
; interrupts enabled, INT 15h AX=5307h, BX=0001h, CX=0002h made from there, as an
; APM driver that polls from the timer would make it, and its answer kept for
; 53F1h. Each thing done is said on port E9h, a line beginning "apmfake: ".
;
; Build: nasm -f bin -o APMFAKE.SYS apmfake.asm

        bits 16
        cpu 586
        org 0

hdr:    dd -1
        dw 8000h
        dw strat
        dw intr
        db 'RDCAPMF$'

rq      dd 0
old15   dd 0
old08   dd 0
armed   db 0
p92     db 0
losses  dw 0
events  dw 0
resets  dw 0
tres    dw 0
tscs    dw 0
tcount  dw 0
pifs    db 00h, 10h, 20h, 30h
        align 8
gdt     dq 0
        dw 0FFFFh, 0000h                ; selector 8: data, base 0, limit 4 GB, writable
        db 00h, 92h, 8Fh, 00h
gdtr    dw 15
        dd 0

strat:  mov [cs:rq], bx
        mov [cs:rq+2], es
        retf

int15:  cmp ax, 53F0h
        je .arm
        cmp ax, 53F1h
        je .stat
        cmp ax, 530Bh
        je .ev
        cmp ax, 5307h
        jne .chain
        cmp bx, 1
        jne .chain
        cmp cx, 1
        jb .chain
        cmp cx, 2
        ja .chain
        test byte [cs:armed], 1
        jz .chain
        call loss
        inc word [cs:losses]
.chain: jmp far [cs:old15]
.arm:   test bl, 10h
        jz .arm2
        mov word [cs:tres], 0
        mov [cs:tcount], cx
.arm2:  and bl, 0Fh
        or [cs:armed], bl
        xor ax, ax
        jmp .ok
.stat:  mov bx, [cs:losses]
        mov cx, [cs:events]
        mov dx, [cs:resets]
        mov si, [cs:tres]
        mov di, [cs:tscs]
        jmp .ok
.ev:    test byte [cs:armed], 2
        jz .chain
        and byte [cs:armed], 0FDh
        inc word [cs:events]
        mov bx, 0003h
        xor cx, cx
        xor ah, ah
.ok:    push bp
        mov bp, sp
        and word [bp+6], 0FFFEh         ; the caller's carry clear
        pop bp
        iret

; the timer: the BIOS's handler, then a timed suspend where one is due
int08:  pushf
        call far [cs:old08]
        cmp word [cs:tcount], 0
        je .x
        dec word [cs:tcount]
        jnz .x
        pushad
        mov si, m_timed
        call e9s
        sti
        mov ax, 5307h
        mov bx, 1
        mov cx, 2
        int 15h
        cli
        setc bl
        mov bh, ah
        or bh, 80h
        mov [cs:tres], bx
        mov si, m_tdone
        call e9s
        mov al, bl
        add al, '0'
        call e9c
        mov si, m_ah
        call e9s
        mov al, ah
        call e9x
        mov si, m_nl
        call e9s
        popad
.x:     iret

; the suspend's loss: with bit 2 each OHCI, EHCI and xHCI reset; each UHCI reset;
; every USB controller's command register zero; with bit 3 the counter zero
loss:   pushad
        push fs
        test byte [cs:armed], 4
        jz .uh
        call hcreset
.uh:    xor si, si
.u:     mov ecx, 0C0300h
        mov ax, 0B103h
        push si
        int 1Ah
        pop si
        jc .cmd
        test ah, ah
        jnz .cmd
        mov di, 20h                     ; BAR4: the I/O base
        mov ax, 0B10Ah
        push bx
        int 1Ah
        pop bx
        and cx, 0FFE0h
        jz .un
        mov dx, cx
        mov ax, 0002h                   ; HCRESET
        out dx, ax
        mov cx, 0FFFFh
.w:     in ax, dx
        test al, 2
        jz .un
        loop .w
.un:    inc si
        cmp si, 8
        jb .u
.cmd:   xor bp, bp                      ; the programming interface's index
.p:     xor si, si
.c:     movzx ecx, byte [cs:pifs+bp]
        or ecx, 0C0300h
        mov ax, 0B103h
        push si
        int 1Ah
        pop si
        jc .np
        test ah, ah
        jnz .np
        mov di, 4
        xor cx, cx
        mov ax, 0B10Ch                  ; write the command register's word
        int 1Ah
        inc si
        cmp si, 8
        jb .c
.np:    inc bp
        cmp bp, 4
        jb .p
        test byte [cs:armed], 8
        jz .x
        call tsczero
.x:     and byte [cs:armed], 0F2h       ; the loss, its resets and the counter's: once
        pop fs
        popad
        ret

; FS made a flat 4 GB segment (real mode only); CF set where it cannot be
flatfs: smsw ax
        test al, 1
        jnz .no                         ; virtual-8086 mode: not ours to switch
        pushf
        cli
        xor eax, eax
        mov ax, cs
        shl eax, 4
        add eax, gdt
        mov [cs:gdtr+2], eax
        lgdt [cs:gdtr]
        mov eax, cr0
        or al, 1
        mov cr0, eax
        jmp short .pm
.pm:    mov bx, 8
        mov fs, bx
        and al, 0FEh
        mov cr0, eax
        jmp short .rm
.rm:    xor bx, bx
        mov fs, bx                      ; base 0 again; the 4 GB limit stays
        popf
        clc
        ret
.no:    stc
        ret

; each OHCI, EHCI and xHCI below 4 GB put into its state after power-on
hcreset:
        call flatfs
        jnc .go
        mov si, m_v86
        call e9s
        ret
.go:    in al, 92h                      ; A20 open while the registers are reached
        mov [cs:p92], al
        or al, 2
        and al, 0FEh
        out 92h, al
        mov bp, 1                       ; the index in pifs: 10h, 20h, 30h
.p:     xor si, si
.c:     movzx ecx, byte [cs:pifs+bp]
        or ecx, 0C0300h
        mov ax, 0B103h
        push si
        int 1Ah
        pop si
        jc .np
        test ah, ah
        jnz .np
        push si
        mov di, 10h
        mov ax, 0B10Ah                  ; BAR0
        int 1Ah
        mov edi, ecx
        and edi, 0FFFFFFF0h
        jz .nx
        cmp bp, 3
        jne .lo
        test cl, 4                      ; a 64-bit BAR: its upper half must be 0
        jz .lo
        push di
        mov di, 14h
        mov ax, 0B10Ah
        int 1Ah
        pop di
        test ecx, ecx
        jnz .nx
.lo:    cmp bp, 1
        je .oh
        cmp bp, 2
        je .eh
        movzx eax, byte [fs:edi]        ; xHCI: CAPLENGTH
        add edi, eax
        and dword [fs:edi], 0FFFFFFFEh  ; USBCMD R/S cleared
        mov ecx, 1000000
.xh:    test dword [fs:edi+4], 1        ; USBSTS HCH
        jnz .xr
        dec ecx
        jnz .xh
        jmp .nohalt
.xr:    mov dword [fs:edi], 2           ; HCRST, only once halted
        mov ecx, 1000000
.xw:    test dword [fs:edi], 2
        jnz .xn
        test dword [fs:edi+4], 800h     ; CNR
        jz .done
.xn:    dec ecx
        jnz .xw
        jmp .noend
.oh:    mov dword [fs:edi+8], 1         ; HcCommandStatus: HostControllerReset
        mov ecx, 1000000
.ow:    test dword [fs:edi+8], 1
        jz .oc
        dec ecx
        jnz .ow
        jmp .noend
.oc:    mov dword [fs:edi+4], 0         ; HcControl: USBRESET
        jmp .done
.eh:    movzx eax, byte [fs:edi]        ; EHCI: CAPLENGTH
        add edi, eax
        and dword [fs:edi], 0FFFFFFFEh  ; USBCMD Run/Stop cleared
        mov ecx, 1000000
.eh2:   test dword [fs:edi+4], 1000h    ; USBSTS HCHalted
        jnz .er
        dec ecx
        jnz .eh2
        jmp .nohalt
.er:    mov dword [fs:edi], 2           ; HCRESET, only once halted
        mov ecx, 1000000
.ew:    test dword [fs:edi], 2
        jz .done
        dec ecx
        jnz .ew
        jmp .noend
.nohalt:
        mov si, m_nohalt                ; not halted: not reset, not counted
        jmp .say
.noend: mov si, m_noend                 ; the reset's end not seen: not counted
        jmp .say
.done:  inc word [cs:resets]
        mov si, m_reset
.say:   call e9s
        mov al, [cs:pifs+bp]
        call e9x
        mov si, m_nl
        call e9s
.nx:    pop si
        inc si
        cmp si, 8
        jb .c
.np:    inc bp
        cmp bp, 4
        jb .p
        mov al, [cs:p92]
        and al, 0FEh
        out 92h, al
        ret

; the time stamp counter written zero, where it can be
tsczero:
        smsw ax
        test al, 1
        jnz .no
        pushfd
        pop eax
        mov ecx, eax
        xor eax, 200000h                ; the ID bit: CPUID present where it changes
        push eax
        popfd
        pushfd
        pop eax
        push ecx
        popfd
        xor eax, ecx
        test eax, 200000h
        jz .no
        mov eax, 1
        cpuid
        and edx, 30h                    ; TSC and MSR (RDMSR and WRMSR) both
        cmp edx, 30h
        jne .no
        mov ecx, 10h
        xor eax, eax
        xor edx, edx
        wrmsr
        inc word [cs:tscs]
        mov si, m_tsc
        call e9s
        ret
.no:    mov si, m_notsc
        call e9s
        ret

; port E9h: the string at CS:SI (ending at 0), the character in AL, AL in hexadecimal
e9s:    push ax
.l:     mov al, [cs:si]
        test al, al
        jz .x
        out 0E9h, al
        inc si
        jmp .l
.x:     pop ax
        ret
e9c:    out 0E9h, al
        ret
e9x:    push ax
        shr al, 4
        call .d
        pop ax
        push ax
        call .d
        pop ax
        ret
.d:     and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .o
        add al, 7
.o:     out 0E9h, al
        ret

m_timed db 'apmfake: the timed suspend made from the timer', 13, 10, 0
m_tdone db 'apmfake: the timed suspend returned CF=', 0
m_ah    db ' AH=', 0
m_reset db 'apmfake: reset by its registers: programming interface ', 0
m_nohalt db 'apmfake: FAILED: not halted, so not reset: programming interface ', 0
m_noend db 'apmfake: FAILED: the reset not seen to end: programming interface ', 0
m_v86   db 'apmfake: virtual-8086 mode: no controller reset by its registers', 13, 10, 0
m_tsc   db 'apmfake: the time stamp counter written zero', 13, 10, 0
m_notsc db 'apmfake: the time stamp counter not written (virtual-8086 mode, or no counter or no WRMSR)', 13, 10, 0
m_nl    db 13, 10, 0

intr:   push ax
        push bx
        push ds
        lds bx, [cs:rq]
        cmp byte [bx+2], 0
        jne .d
        push es
        xor ax, ax
        mov es, ax
        pushf
        cli
        mov ax, [es:15h*4]
        mov [cs:old15], ax
        mov ax, [es:15h*4+2]
        mov [cs:old15+2], ax
        mov word [es:15h*4], int15
        mov [es:15h*4+2], cs
        mov ax, [es:08h*4]
        mov [cs:old08], ax
        mov ax, [es:08h*4+2]
        mov [cs:old08+2], ax
        mov word [es:08h*4], int08
        mov [es:08h*4+2], cs
        popf
        pop es
        mov word [bx+0Eh], keep
        mov [bx+10h], cs
.d:     mov word [bx+3], 0100h
        pop ds
        pop bx
        pop ax
        retf

keep:
