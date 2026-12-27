; rtcstop.asm - RTCSTOP.COM, a program that makes the driver put the RTC back
; in the three ways it can be made to from DOS, for the readings of
; tests/dos-host/irqbase.py --stop (design record 0004, section 5.10).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; RTCSTOP W  starts the BIOS's event wait (INT 15h function 8300h, 1,000,000
;            us, its flag byte here), makes Windows' start broadcast for 386
;            enhanced mode (INT 2Fh 1605h, DX zero, as WINSIM.COM makes it) while
;            the wait runs, and counts the BIOS ticks until the BIOS sets bit 7
;            of the flag; after 546 ticks (30 s) it gives up, cancels the wait
;            (function 8301h) and writes FFFF. Then the end broadcast (1606h).
;            It prints
;              STOP W C=cccc F=ff T=tttt M=mm S=ss
;            C: CX as the start broadcast returned it; F: the flag byte; T: the
;            ticks; M and S: the first and second PICs' masks just after the
;            start broadcast.
; RTCSTOP K  a Ctrl+Alt+Del that the BIOS's keyboard intercept sees and that
;            is not made: INT 15h AX=4F53h, carry set, with Ctrl and Alt down
;            in the BIOS's flags at 40:17h for the call only. Prints
;              STOP K M=mm S=ss
; RTCSTOP B  INT 19h, the BIOS's start again. Prints STOP B first.
; Every form ends with STOP END but B, which does not come back.
;
; Build: nasm -f bin -o RTCSTOP.COM rtcstop.asm

        bits 16
        org 100h

start:  mov si, 81h
.sk:    lodsb
        cmp al, ' '
        je .sk
        or al, 20h
        cmp al, 'w'
        je wait_
        cmp al, 'k'
        je kbd
        cmp al, 'b'
        je boot
        mov dx, musage
        jmp outx

wait_:  mov byte [flag], 0
        push ds
        pop es
        mov bx, flag
        mov cx, 000Fh                   ; 1,000,000 us = 000F4240h
        mov dx, 4240h
        mov ax, 8300h
        int 15h
        push ds
        push es
        xor bx, bx
        mov es, bx
        mov ds, bx
        xor si, si
        xor cx, cx
        xor dx, dx
        mov di, 030Ah
        mov ax, 1605h
        int 2Fh
        pop es
        pop ds
        mov [cxr], cx
        in al, 21h
        mov [m21], al
        in al, 0A1h
        mov [ma1], al
        call ticks
        mov bx, ax
.w:     test byte [flag], 80h
        jnz .done
        call ticks
        sub ax, bx
        cmp ax, 546
        jb .w
        mov ax, 8301h                   ; not set: the wait cancelled
        int 15h
        mov word [tk], 0FFFFh
        jmp .end
.done:  call ticks
        sub ax, bx
        mov [tk], ax
.end:   xor dx, dx
        mov ax, 1606h
        int 2Fh
        mov dx, mw
        call str
        mov ax, [cxr]
        call hex4
        mov dx, mf
        call str
        mov al, [flag]
        call hex2
        mov dx, mt
        call str
        mov ax, [tk]
        call hex4
        call masks
        jmp done

kbd:    cli
        push ds
        xor ax, ax
        mov ds, ax
        mov bl, [0417h]
        or byte [0417h], 0Ch
        pop ds
        push bx
        mov ax, 4F53h
        stc
        int 15h
        pop bx
        cli
        push ds
        xor ax, ax
        mov ds, ax
        mov [0417h], bl
        pop ds
        sti
        in al, 21h
        mov [m21], al
        in al, 0A1h
        mov [ma1], al
        mov dx, mk
        call str
        call masks
        jmp done

boot:   mov dx, mb
        call str
        int 19h

done:   mov dx, mend
outx:   call str
        mov ax, 4C00h
        int 21h

masks:  mov dx, mm
        call str
        mov al, [m21]
        call hex2
        mov dx, ms
        call str
        mov al, [ma1]
        call hex2
        mov dx, nl
        jmp str

str:    mov ah, 9
        int 21h
        ret

ticks:  push es
        mov ax, 40h
        mov es, ax
        mov ax, [es:6Ch]
        pop es
        ret

hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        mov ah, 2
        int 21h
        ret

flag    db 0
m21     db 0
ma1     db 0
cxr     dw 0
tk      dw 0
mw      db 'STOP W C=$'
mf      db ' F=$'
mt      db ' T=$'
mm      db ' M=$'
ms      db ' S=$'
mk      db 'STOP K$'
mb      db 'STOP B', 13, 10, '$'
mend    db 'STOP END', 13, 10, '$'
musage  db 'RTCSTOP W|K|B', 13, 10, '$'
nl      db 13, 10, '$'
