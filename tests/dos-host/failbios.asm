; failbios.asm - FAILBIOS.SYS, a device driver for the readings of
; tests/dos-host/readrun.py: loaded from CONFIG.SYS before RDCUDOS.SYS, it
; stands below the driver in the chains of INT 13h and INT 15h and makes the
; BIOS fail calls that SeaBIOS answers, so that the driver's paths for a BIOS
; that fails them can be read in QEMU (design record 0002, section 4.12;
; design record 0003, section 6.8), and gives the BIOS's answer for disk 80h
; the EDD 3.0 device path of a USB disk, which SeaBIOS does not fill, so that
; section 4.12's option (b) can be read there (design record 0008, section
; 10.10).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; DEVICE=FAILBIOS.SYS [D] [C] [H] [U] [E=hhhh]
;   D   INT 13h AH=08h for drive 80h fails (CF set, AH 01h, DL 0): the BIOS
;       names no hard disk
;   U   INT 13h AH=02h for drive 80h, cylinder 0, head 0, sector 1 fails (CF
;       set, AH 04h, AL 0): the BIOS does not read sector 0 of the disk DOS
;       started from, whatever the buffer; every other sector is read
;   E=hhhh  INT 13h AH=48h for drive 80h, where the BIOS answers it and the
;       caller asked for 66 bytes or more, is answered with 66 bytes and EDD
;       3.0's device path of a USB disk on PCI (the key BEDDh, the length
;       24h, "PCI", "USB", the checksum), its location hhhh in hexadecimal,
;       the bus in the high byte, then five bits of device and three of
;       function; E alone names 00:00.0
;   C   INT 15h AH=C2h fails after a wait of one to two timer ticks with
;       interrupts enabled (CF set, AH 86h): a BIOS with no pointing device,
;       slow to answer, so that a timer tick comes inside the call; a call
;       made while one waits (by a handler called meanwhile) fails at once
;   H   at loading, INT 15h C207h gives the BIOS a handler of its own (a far
;       return), as a mouse driver loaded before RDCUDOS.SYS would
; INT 15h AX=FDC2h, BL the new mode (bit 0 as C, bit 1 as D; bit 2, set only
; so: the next INT 15h C200h with BH 1, the enable, fails at once, AH 86h, and bit 2
; is cleared, the other calls passed on, for design record 0006, change M9's
; rollback): the mode
; changed at run time; BL the mode before, AX 0, CF clear.
;
; Build: nasm -f bin -o FAILBIOS.SYS failbios.asm

        bits 16
        org 0

hdr:    dd -1
        dw 8000h                ; a character device
        dw strat
        dw intr
        db 'FAILBIO$'

rqp     dd 0
old13   dd 0
old15   dd 0
mode    db 0
depth   db 0
asked   dw 0
path    dw 0

strat:  mov [cs:rqp], bx
        mov [cs:rqp+2], es
        retf

stub:   retf

i13:    cmp dl, 80h
        jne .pass
        cmp ah, 08h
        jne .u
        test byte [cs:mode], 2
        jz .pass
        mov ah, 01h
        xor dl, dl
        sti
        stc
        retf 2
.u:     cmp ah, 02h
        jne .e
        test byte [cs:mode], 8
        jz .pass
        cmp cx, 0001h                   ; cylinder 0, sector 1
        jne .pass
        test dh, dh                     ; head 0
        jnz .pass
        mov ax, 0400h                   ; sector not found, none read
        sti
        stc
        retf 2
.e:     cmp ah, 48h
        jne .pass
        test byte [cs:mode], 16
        jz .pass
        push ax
        mov ax, [si]                    ; the size the caller asked for
        mov [cs:asked], ax
        pop ax
        pushf
        call far [cs:old13]
        jc .eret
        cmp word [cs:asked], 42h
        jb .eok
        push ax
        push bx
        mov word [si], 42h
        mov word [si+1Eh], 0BEDDh
        mov word [si+20h], 0024h        ; the path's length, and a reserved byte
        mov word [si+22h], 0
        mov word [si+24h], 'PC'
        mov word [si+26h], 'I '
        mov word [si+28h], 'US'
        mov word [si+2Ah], 'B '
        mov word [si+2Ch], '  '
        mov word [si+2Eh], '  '
        mov ax, [cs:path]
        mov [si+30h], ah                ; the bus
        mov ah, al
        shr ah, 3
        mov [si+31h], ah                ; the device
        and al, 7
        mov [si+32h], al                ; the function
        mov bx, 33h
.ez:    mov byte [si+bx], 0
        inc bx
        cmp bx, 42h
        jb .ez
        xor al, al
        mov bx, 1Eh
.es:    add al, [si+bx]
        inc bx
        cmp bx, 41h
        jb .es
        neg al
        mov [si+41h], al                ; the path's bytes sum to 0
        pop bx
        pop ax
.eok:   clc
.eret:  sti
        retf 2
.pass:  jmp far [cs:old13]

i15:    cmp ax, 0FDC2h
        jne .c2
        mov al, [cs:mode]
        mov [cs:mode], bl
        mov bl, al
        xor ax, ax
        sti
        clc
        retf 2
.c2:    cmp ah, 0C2h
        jne .pass
        test byte [cs:mode], 4
        jz .c2a
        cmp ax, 0C200h
        jne .c2a
        cmp bh, 1
        jne .c2a
        and byte [cs:mode], ~4
        mov ah, 86h
        stc
        retf 2
.c2a:   test byte [cs:mode], 1
        jz .pass
        sti
        inc byte [cs:depth]
        cmp byte [cs:depth], 1          ; a call made inside a call it is answering slowly
        jne .fail                       ; is answered at once
        push ds
        push bx
        xor bx, bx
        mov ds, bx
        mov bx, [46Ch]
.w1:    cmp bx, [46Ch]
        je .w1
        mov bx, [46Ch]
.w2:    cmp bx, [46Ch]
        je .w2
        pop bx
        pop ds
.fail:  dec byte [cs:depth]
        mov ah, 86h
        stc
        retf 2
.pass:  jmp far [cs:old15]

intr:   push ax
        push bx
        push cx
        push si
        push ds
        push es
        lds bx, [cs:rqp]
        mov word [bx+3], 0100h  ; done
        cmp byte [bx+2], 0
        jne .x
        mov word [bx+3], 0100h
        mov word [bx+14], init  ; the resident part ends at init
        mov [bx+16], cs
        les si, [bx+18]         ; the line after DEVICE=: its own path skipped
.path:  mov al, [es:si]
        cmp al, ' '
        jbe .args
        inc si
        jmp .path
.args:  call init
.x:     pop es
        pop ds
        pop si
        pop cx
        pop bx
        pop ax
        retf

; ES:SI the line; the resident part ends here
init:   mov al, [es:si]
        inc si
        cmp al, 13
        je .hook
        cmp al, 10
        je .hook
        cmp al, 0
        je .hook
        and al, 0DFh
        cmp al, 'D'
        jne .c
        or byte [cs:mode], 2
        jmp init
.c:     cmp al, 'C'
        jne .h
        or byte [cs:mode], 1
        jmp init
.h:     cmp al, 'U'
        jne .e
        or byte [cs:mode], 8
        jmp init
.e:     cmp al, 'E'
        jne .hh
        or byte [cs:mode], 16
        cmp byte [es:si], '='
        jne init
        inc si
        xor bx, bx
.ed:    mov al, [es:si]
        cmp al, '0'
        jb .edone
        cmp al, '9'
        jbe .dig
        and al, 0DFh
        cmp al, 'A'
        jb .edone
        cmp al, 'F'
        ja .edone
        sub al, 7
.dig:   sub al, '0'
        shl bx, 4
        or bl, al
        inc si
        jmp .ed
.edone: mov [cs:path], bx
        jmp init
.hh:    cmp al, 'H'
        jne init
        push es
        push si
        push cs
        pop es
        mov bx, stub
        mov ax, 0C207h
        int 15h
        mov ah, 'H'
        jnc .hok
        mov ah, 'h'             ; the BIOS refused it
.hok:   mov [cs:msg_h], ah
        pop si
        pop es
        jmp init
.hook:  push ds
        push es
        xor ax, ax
        mov ds, ax
        cli
        mov ax, [13h*4]
        mov [cs:old13], ax
        mov ax, [13h*4+2]
        mov [cs:old13+2], ax
        mov ax, [15h*4]
        mov [cs:old15], ax
        mov ax, [15h*4+2]
        mov [cs:old15+2], ax
        mov word [13h*4], i13
        mov [13h*4+2], cs
        mov word [15h*4], i15
        mov [15h*4+2], cs
        sti
        push cs
        pop ds
        mov al, [mode]                  ; in decimal, one digit or two
        aam
        add al, '0'
        test ah, ah
        jz .m1
        add ah, '0'
        mov [msg_m], ah
        mov [msg_m+1], al
        jmp .m2
.m1:    mov [msg_m], al
.m2:
        mov dx, msg
        mov ah, 09h
        int 21h
        pop es
        pop ds
        ret

msg     db 'FAILBIOS mode '
msg_m   db '0', ' '
        db ' handler '
msg_h   db '-', 13, 10, '$'
