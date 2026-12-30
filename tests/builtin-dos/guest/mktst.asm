; SPDX-License-Identifier: GPL-2.0-or-later
; mktst.asm - reads the pointer and the keyboard together for a while, for the guests of
; the built-in driver. Test code, not a driver.
;
;   nasm -f bin -o MKTST.COM mktst.asm
;   MKTST          the DOS mouse interface (INT 33h): a DOS mouse driver is loaded
;   MKTST B        the BIOS pointing device (INT 15h C2h), with no mouse driver
;   MKTST W        INT 33h, and the wheel asked for (function 11h, the count in BH)
;
; Prints GO, reads for 45 seconds or until Esc, then one line each:
;   EVENTS=n      motion seen (INT 33h: reads with motion; BIOS: packets)
;   SX= SY=       the motion summed
;   KEYS=...      the characters typed, in order
; A comma typed prints and clears the counts of a phase: M E=n SX= SY= L=n R=n U=n D=n W=n B=n
; (motion, its sum, presses of the left and right button, Up and Down arrows typed, the
; wheel's notches, the buttons down now).
        cpu 386
        org 100h

start:  mov al, [82h]
        and al, 0DFh
        cmp al, 'B'
        sete [bios]
        cmp al, 'W'
        sete [ask]
        mov dx, s_go
        call puts
        cmp byte [bios], 0
        je .mouse
        mov ax, 0C205h
        mov bh, 3
        int 15h
        jc .fail
        push cs
        pop es
        mov bx, handler
        mov ax, 0C207h
        int 15h
        jc .fail
        mov ax, 0C200h
        mov bh, 1
        int 15h
        jc .fail
        jmp .run
.mouse: xor ax, ax
        int 33h
        cmp ax, 0FFFFh
        jne .fail
        cmp byte [ask], 0
        je .drain
        mov ax, 11h
        int 33h
.drain: mov ax, 0Bh
        int 33h
.run:   xor ax, ax
        mov es, ax
        mov eax, [es:46Ch]
        mov [t0], eax
.loop:  cmp byte [bios], 0
        jne .keys
        mov ax, 0Bh
        int 33h
        mov ax, cx
        or ax, dx
        jz .keys
        inc word [events]
        add [sx], cx
        add [sy], dx
.keys:  cmp byte [bios], 0
        jne .key
        mov ax, 3
        int 33h
        cmp byte [ask], 0
        je .held
        movsx ax, bh
        add [wheel], ax
.held:  movzx ax, bl
        and al, 7
        mov [now], ax
        mov al, bl
        call press
.key:   mov ah, 1
        int 16h
        jz .time
        xor ah, ah
        int 16h
        cmp al, 27
        je .done
        cmp al, ','
        jne .notmark
        call phase
        jmp .time
.notmark:
        cmp al, 0
        je .arrow
        cmp al, 0E0h
        jne .char
.arrow: cmp ah, 48h
        jne .nup
        inc word [up]
.nup:   cmp ah, 50h
        jne .time
        inc word [down]
        jmp .time
.char:
        mov bx, [nkeys]
        cmp bx, 200
        jae .time
        mov [keys + bx], al
        inc word [nkeys]
.time:  xor ax, ax
        mov es, ax
        mov eax, [es:46Ch]
        sub eax, [t0]
        cmp eax, 45 * 18
        jb .loop
.done:  cmp byte [bios], 0
        je .print
        mov ax, 0C200h
        xor bh, bh
        int 15h
        xor bx, bx
        mov es, bx
        mov ax, 0C207h
        int 15h
.print: mov dx, s_ev
        call puts
        mov ax, [events]
        call hex
        mov dx, s_sx
        call puts
        mov ax, [sx]
        call hex
        mov dx, s_sy
        call puts
        mov ax, [sy]
        call hex
        mov dx, s_keys
        call puts
        mov bx, [nkeys]
        mov byte [keys + bx], '$'
        mov dx, keys
        call puts
        mov dx, s_end
        call puts
        mov ax, 4C00h
        int 21h
.fail:  mov dx, s_fail
        call puts
        mov ax, 4C01h
        int 21h

; the BIOS's far call: status, x, y, z pushed as words
handler:
        push bp
        mov bp, sp
        pusha
        push ds
        push cs
        pop ds
        inc word [events]
        mov al, [bp+12]
        and ax, 7
        mov [now], ax
        call press
        mov al, [bp+10]                 ; x
        mov bl, [bp+12]                 ; status: bit 4 is x's sign
        mov ah, 0
        test bl, 10h
        jz .x
        mov ah, 0FFh
.x:     add [sx], ax
        mov al, [bp+8]                  ; y
        mov ah, 0
        test bl, 20h
        jz .y
        mov ah, 0FFh
.y:     add [sy], ax
        pop ds
        popa
        pop bp
        retf

; AL = the buttons now (bit 0 left, bit 1 right): a press of each is counted
press:  push ax
        push bx
        mov bl, [buttons]
        mov [buttons], al
        not bl
        and bl, al
        test bl, 1
        jz .r
        inc word [left]
.r:     test bl, 2
        jz .x
        inc word [right]
.x:     pop bx
        pop ax
        ret

phase:  inc byte [n_e + 1]
        cli
        mov si, counts
        mov di, names
.next:  mov dx, [di]
        call puts
        mov ax, [si]
        mov word [si], 0
        sti
        call hex
        cli
        add si, 2
        add di, 2
        cmp si, counts + 18
        jb .next
        sti
        mov dx, s_nl
        call puts
        ret

puts:   mov ah, 9
        int 21h
        ret
hex:    mov cx, 4
.h:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        mov ah, 2
        int 21h
        pop ax
        loop .h
        ret

s_go    db 'GO', 13, 10, '$'
s_fail  db 'NO POINTER', 13, 10, '$'
s_ev    db 'EVENTS=$'
s_sx    db 13, 10, 'SX=$'
s_sy    db 13, 10, 'SY=$'
s_keys  db 13, 10, 'KEYS=$'
s_end   db 13, 10, 'END', 13, 10, '$'

bios    db 0
ask     db 0
t0      dd 0
counts:
events  dw 0
sx      dw 0
sy      dw 0
left    dw 0
right   dw 0
up      dw 0
down    dw 0
wheel   dw 0
now     dw 0
buttons db 0
names   dw n_e, n_sx, n_sy, n_l, n_r, n_u, n_d, n_w, n_b
n_e     db 'M0 E=$'
n_sx    db ' SX=$'
n_sy    db ' SY=$'
n_l     db ' L=$'
n_r     db ' R=$'
n_u     db ' U=$'
n_d     db ' D=$'
n_w     db ' W=$'
n_b     db ' B=$'
s_nl    db 13, 10, '$'
nkeys   dw 0
keys    times 201 db 0
