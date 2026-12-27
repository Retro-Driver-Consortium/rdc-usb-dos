; rdcuar16.asm - the 32-bit arithmetic helpers that Open Watcom 2's wcc calls from
; 16-bit code of the large and medium models (far calls), this repository's own, so
; that the Windows sound drivers link no C runtime library (roadmap task 0.14, question
; 15).
;
; Written new in rdc-usb-dos; its design record is design record 0005, section 3 (the
; new assembly). Not from Open Watcom's library and not from WINUSB: only the names
; and the registers are Open Watcom's, as its code generator calls them (record 0005,
; section 3.1, read from wcc's output with wdis).
;
; The calls, as wcc makes them (a in DX:AX, b in CX:BX, high half first), each a far
; call:
;   __U4M, __I4M    DX:AX = a * b, the low 32 bits (the same for both signs)
;   __U4D           DX:AX = a / b, CX:BX = a % b, unsigned
;   __I4D           the same, signed: the quotient truncated toward zero, the
;                   remainder of the dividend's sign
; Every register but the results is kept. 8086 instructions only: the Windows 3.0
; sound driver runs in real mode. A division by zero raises the divide error, as the
; processor's DIV does; the signed quotient of -2^31 by -1 is -2^31 (C leaves it
; undefined).
;
; RDCU_AR_PREFIX, when defined, is put before each name (as in rdcuar32.asm).
; RDCU_AR_FLAT, when defined, makes a flat binary for the host test instead of an
; object: at offset 0 a table of the four entries' offsets (__U4M, __I4M, __U4D,
; __I4D), the code after it.
        cpu 8086
        bits 16

%ifdef RDCU_AR_PREFIX
%define NAME(n) RDCU_AR_PREFIX %+ n
%else
%define NAME(n) n
%endif

%ifdef RDCU_AR_FLAT
        org 0
        dw NAME(__U4M), NAME(__I4M), NAME(__U4D), NAME(__I4D)
%else
segment _TEXT public class=CODE align=2
global NAME(__U4M), NAME(__I4M), NAME(__U4D), NAME(__I4D)
%endif

; ---- multiply: (ah:al) * (bh:bl) mod 2^32 = al*bl + ((ah*bl + al*bh) << 16)
NAME(__U4M):
NAME(__I4M):
        push si
        push di
        mov di, ax              ; al
        mov ax, dx
        mul bx                  ; ah * bl
        mov si, ax
        mov ax, di
        mul cx                  ; al * bh
        add si, ax
        mov ax, di
        mul bx                  ; DX:AX = al * bl
        add dx, si
        pop di
        pop si
        retf

; ---- unsigned divide
NAME(__U4D):
        call udiv
        retf

; ---- signed divide: by the magnitudes, the signs put back
NAME(__I4D):
        push si
        push di
        mov si, dx              ; bit 15: the dividend's sign, the remainder's
        mov di, dx
        xor di, cx              ; bit 15: the quotient's sign
        test dx, dx
        jns .apos
        neg dx
        neg ax
        sbb dx, 0
.apos:
        test cx, cx
        jns .bpos
        neg cx
        neg bx
        sbb cx, 0
.bpos:
        call udiv
        test di, di
        jns .qpos
        neg dx
        neg ax
        sbb dx, 0
.qpos:
        test si, si
        jns .rpos
        neg cx
        neg bx
        sbb cx, 0
.rpos:
        pop di
        pop si
        retf

; DX:AX / CX:BX, unsigned: the quotient in DX:AX, the remainder in CX:BX (near)
udiv:
        test cx, cx
        jnz .wide
        ; a divisor below 2^16: two divisions of 32 by 16 bits, the high half first,
        ; its remainder the high half of the second; CX, the remainder's high half, is 0
        push si
        mov si, ax
        mov ax, dx
        xor dx, dx
        div bx                  ; AX = ah / b, DX = ah % b
        xchg ax, si             ; SI = the quotient's high half, AX = al
        div bx                  ; AX = the quotient's low half, DX = the remainder
        mov bx, dx
        mov dx, si
        pop si
        ret
.wide:
        ; a divisor of 2^16 or more: the quotient fits 16 bits; the remainder starts as
        ; ah and 16 steps of a long division take al's bits, the quotient's bits shifted
        ; into AX as al's leave it (as rdcuar32.asm's __U8D, at half the width)
        push si
        push di
        push bp
        mov si, dx              ; the remainder, DI:SI
        xor di, di
        mov bp, 16
.step:
        add ax, ax
        adc si, si
        adc di, di
        jc .sub
        cmp di, cx
        jb .next
        ja .sub
        cmp si, bx
        jb .next
.sub:
        sub si, bx
        sbb di, cx
        inc ax
.next:
        dec bp
        jnz .step
        xor dx, dx
        mov bx, si
        mov cx, di
        pop bp
        pop di
        pop si
        ret
