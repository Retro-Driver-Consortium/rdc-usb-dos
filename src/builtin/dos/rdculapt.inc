; SPDX-License-Identifier: GPL-2.0-or-later
; rdculapt.inc - RDCULAP.SYS: waits timed by the timer chip (design record 0058, section 9),
; on a processor with or without a time stamp counter. Resident, reentrant; the only memory
; kept is channel 0's mode. Channel 0 is taken at its BIOS divisor, 65,536.

clk_m3          db 0            ; 1: mode 3, the count goes down by two

; INIT, once, before the first clk_begin
clk_init:
        push ax
        pushf
        cli
        mov al, 0E2h            ; read back channel 0's status
        out 43h, al
        in al, 40h
        popf
        shr al, 1
        and al, 3
        cmp al, 3
        sete al
        mov [cs:clk_m3], al
        pop ax
        ret

; BX = channel 0's count, latched
clk_read:
        push ax
        pushf
        cli
        mov al, 0
        out 43h, al
        in al, 40h
        mov bl, al
        in al, 40h
        mov bh, al
        popf
        pop ax
        ret

; BX = the count now, EDX = 0
clk_begin:
        call clk_read
        xor edx, edx
        ret

; EDX += the input clocks (1,193 a millisecond) since BX was read; BX = the count now.
; Call it at least every 25 ms. Keeps every register but BX and EDX; changes the flags.
clk_step:
        push eax
        push cx
        mov cx, bx
        call clk_read
        movzx eax, cx
        sub ax, bx
        cmp byte [cs:clk_m3], 0
        je .add
        shr ax, 1
.add:   add edx, eax
        pop cx
        pop eax
        ret
