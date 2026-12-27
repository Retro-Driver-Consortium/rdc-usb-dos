; pitfast.asm - PITFAST.COM: a test program for the real-time clock's cross-check
; of the DOS driver's PIT clock (design record 0002, section 4.22).
;
; Written new in rdc-usb-dos; test code, not a driver of this project. NASM:
; nasm -f bin -o PITFAST.COM pitfast.asm. Run in DOS as
;
;     PITFAST m [s]
;
; m 0  channel 0 left as it is, a run that changes nothing
; m 1  channel 0 written 32,768 (twice the BIOS's rate)
; m 2  channel 0 written 1,193 (about 1,000 Hz), no hook of INT 08h
; m 3  channel 0 written 1,193, with a hook of INT 08h ahead of the
;      driver that passes on one IRQ0 in 55 and ends the others itself, as
;      games commonly do so that the BIOS's count keeps time
; s    the seconds the run lasts (default 180, at most 3,600)
;
; It prints the real-time clock's time (INT 1Ah function 02h), writes
; channel 0, then for s seconds calls neither DOS nor the BIOS: it reads the
; BIOS's tick count at 0:046Ch directly until it has advanced by what s
; seconds give at the rate written (55 times as fast at 1,193 without the
; hook, whose own count runs at that rate), writes 65,536 back, puts the
; vector back and prints the time again. Channel 0 is written in the mode
; the read-back command finds it in (mode 2 under SeaBIOS, mode 3 on most
; PCs' BIOSes), so that only the rate changes; the control words and the
; counts are written with interrupts off. No CMOS port is touched.
        bits 16
        org 100h

start:
        mov si, 81h
        call skip
        lodsb
        sub al, '0'
        cmp al, 3
        ja usage
        mov [mode], al
        call skip
        call number
        jc .def
        test ax, ax
        jz usage
        cmp ax, 3600
        ja usage
        mov [secs], ax
.def:
        mov dx, msg_before
        call say
        call rtc_time
        ; the ticks to wait: s x 18.2065 at the BIOS's rate (65,536), twice that
        ; at 32,768, s x 1,000.15 at 1,193 without the hook
        movzx eax, word [secs]
        cmp byte [mode], 2
        je .k1193
        imul eax, eax, 182065
        mov ecx, 10000
        xor edx, edx
        div ecx
        cmp byte [mode], 1
        jne .kset
        shl eax, 1
        jmp .kset
.k1193: imul eax, eax, 100015
        mov ecx, 100
        xor edx, edx
        div ecx
.kset:  mov [ticks], eax
        cmp byte [mode], 3
        jne .nohook
        ; the hook, by the vector table directly, interrupts off
        xor ax, ax
        mov es, ax
        cli
        mov ax, [es:8 * 4]
        mov [old08], ax
        mov ax, [es:8 * 4 + 2]
        mov [old08 + 2], ax
        mov word [es:8 * 4], hook08
        mov [es:8 * 4 + 2], cs
        sti
.nohook:
        mov bx, 0                       ; 65,536: nothing written in mode 0
        cmp byte [mode], 0
        je .run
        mov bx, 32768
        cmp byte [mode], 1
        je .write
        mov bx, 1193
.write: call pit_write
.run:   xor ax, ax
        mov es, ax
        mov eax, [es:046Ch]
        mov [t0], eax
.spin:  mov eax, [es:046Ch]
        sub eax, [t0]
        jb .done                        ; the count went back: midnight, the end
        cmp eax, [ticks]
        jb .spin
.done:  cmp byte [mode], 0
        je .back
        xor bx, bx                      ; 65,536
        call pit_write
        cmp byte [mode], 3
        jne .back
        xor ax, ax
        mov es, ax
        cli
        mov ax, [old08]
        mov [es:8 * 4], ax
        mov ax, [old08 + 2]
        mov [es:8 * 4 + 2], ax
        sti
.back:  mov dx, msg_after
        call say
        call rtc_time
        mov ax, 4C00h
        int 21h

usage:
        mov dx, msg_usage
        call say
        mov ax, 4C01h
        int 21h

; channel 0 in the mode it was found in, low then high byte: BX the count (0
; for 65,536)
pit_write:
        pushf
        cli
        cmp byte [cw], 0
        jne .known
        mov al, 0E2h                    ; read-back: channel 0's status only
        out 43h, al
        in al, 40h
        and al, 0Eh                     ; the mode, bits 3 to 1
        cmp al, 6                       ; from mode 3 up, bit 3 dropped: modes 6 and 7 are 2 and 3
        jb .m                           ; (the data sheet's X10 and X11)
        and al, 6
.m:     or al, 30h                      ; channel 0, low then high byte, binary
        mov [cw], al
.known: mov al, [cw]
        out 43h, al
        mov al, bl
        out 40h, al
        mov al, bh
        out 40h, al
        popf
        ret

; IRQ0 ahead of the driver: one in 55 passed on, the others ended here
hook08:
        push ax
        inc byte [cs:pass]
        cmp byte [cs:pass], 55
        jb .own
        mov byte [cs:pass], 0
        pop ax
        jmp far [cs:old08]
.own:   mov al, 20h
        out 20h, al
        pop ax
        iret

; the real-time clock's time by INT 1Ah function 02h, printed hh:mm:ss
rtc_time:
        mov ah, 02h
        int 1Ah
        jc .bad
        mov al, ch
        call bcd
        mov al, ':'
        call chr
        mov al, cl
        call bcd
        mov al, ':'
        call chr
        mov al, dh
        call bcd
        jmp .end
.bad:   mov dx, msg_bad
        call say
.end:   mov dx, msg_crlf
        jmp say

bcd:    push ax
        shr al, 4
        add al, '0'
        call chr
        pop ax
        and al, 0Fh
        add al, '0'
chr:    push dx
        push ax
        mov dl, al
        mov ah, 02h
        int 21h
        pop ax
        pop dx
        ret

say:    mov ah, 09h
        int 21h
        ret

skip:   cmp byte [si], ' '
        jne .x
        inc si
        jmp skip
.x:     ret

; a decimal number at SI into AX; carry set where there is none
number: xor ax, ax
        xor cx, cx
.d:     mov bl, [si]
        sub bl, '0'
        cmp bl, 9
        ja .e
        imul ax, ax, 10
        movzx bx, bl
        add ax, bx
        inc si
        inc cx
        jmp .d
.e:     cmp cx, 1
        ret

mode    db 0
cw      db 0                    ; the control word: the mode found
pass    db 0
secs    dw 180
ticks   dd 0
t0      dd 0
old08   dd 0
msg_before db 'PITFAST: the real-time clock before $'
msg_after  db 'PITFAST: the real-time clock after $'
msg_bad    db 'not read$'
msg_crlf   db 13, 10, '$'
msg_usage  db 'PITFAST m [s]: m 0 nothing, 1 32768, 2 1193, 3 1193 with a hook passing one IRQ0 in 55; s seconds', 13, 10, '$'
