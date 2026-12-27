; i13edge.asm - I13EDGE.COM: INT 13h of a hard disk at its edges, the answers printed, for
; the readings of tests/dos-host/edgerun.py (design record 0018, section 8, idea 1).
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
;   I13EDGE dd      dd the drive number in hex. Sectors 10 to 12 of the disk are written and
;                   put back as they were; nothing else is written, and nothing at all
;                   where they could not be read first.
;   One line for each case: its name, CF, AH, AL, SP kept (1) or not (0), DS ES BX CX DX SI
;   DI BP kept but where the call returns in them (1), IF kept (1), and a number of its own.
;   "I13EDGE: done" last.
;
; Build: nasm -f bin -o I13EDGE.COM i13edge.asm

        bits 16
        cpu 386
        org 100h

        cld
        mov si, 82h
        call hexb
        mov [drv], al
        mov ax, cs
        add ax, 1000h                   ; three segments of their own
        mov [seg1], ax
        add ax, 1000h
        mov [seg2], ax
        add ax, 1000h
        mov [seg3], ax

%macro CASE 1
        mov word [nm], %%s
        jmp %%o
%%s     db %1, 0
%%o:
%endmacro

        CASE 'geom'
        mov ax, 0800h
        call do13
        mov ax, [r_cx]
        call show
        CASE 'edd'
        mov bx, 55AAh
        mov ax, 4100h
        call do13
        mov ax, [r_bx]
        call show
        CASE 'params'
        mov word [par], 26
        mov si, par
        mov ax, 4800h
        call do13
        mov eax, [par+16]
        mov [total], eax
        mov ax, [par+24]
        call show
        CASE 'params size 25'
        mov word [par], 25
        mov si, par
        mov ax, 4800h
        call do13
        mov ax, [par]
        call show
        CASE 'type'
        mov ax, 1500h
        call do13
        mov ax, [r_cx]
        call show

        CASE 'read 1'
        mov bx, buf
        mov cx, 1
        mov ax, 0201h
        call do13
        mov ax, [buf+510]
        call show
        CASE 'sector 0'
        mov bx, buf
        mov cx, 0
        mov ax, 0201h
        call do13
        call show0
        CASE 'status after'
        mov ax, 0100h
        call do13
        call show0
        CASE 'write sector 0'
        mov bx, buf
        mov cx, 0
        mov ax, 0301h
        call do13
        call show0
        CASE 'read 1 again'
        mov word [buf+510], 0
        mov bx, buf
        mov cx, 1
        mov ax, 0201h
        call do13
        mov ax, [buf+510]
        call show
        CASE 'status after ok'
        mov ax, 0100h
        call do13
        call show0
        CASE 'count 0'
        mov word [buf+510], 1234h
        mov bx, buf
        mov cx, 1
        mov ax, 0200h
        call do13
        mov ax, [buf+510]
        call show
        ; 128 sectors from sector 0, then the same by packets of 16; compared
        CASE 'read 128'
        mov ax, [seg1]
        call fill
        mov es, ax
        mov bx, 0
        mov cx, 1
        mov ax, 0280h
        call do13
        call packets                    ; into seg2, 16 at a time
        mov cx, 8000h
        call same                       ; AX 1: seg1 and seg2 equal over 64 KB
        call show
        ; 4 sectors at offset FC10h: past the segment's end they go on into the next 64 KB
        CASE 'read 4 past FFFF'
        mov ax, [seg2]
        call fill
        mov ax, [seg1]
        call fill
        mov es, ax
        mov bx, 0FC10h
        mov cx, 1
        mov ax, 0204h
        call do13
        call wrapck                     ; AX 1: in the next 64 KB; 2: round to offset 0; 0: neither
        call show
        CASE 'packet 127'
        mov ax, [seg1]
        call fill
        mov cx, 127
        mov edx, 0
        call mkpk
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        CASE 'packet FFFFFFFF'
        mov cx, 1
        mov edx, 0
        call mkpk
        mov dword [pk+4], 0FFFFFFFFh
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        CASE 'packet size 8'
        call onepk
        mov byte [pk], 8
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        CASE 'packet past end'
        call onepk
        mov edx, [total]
        mov [pk+8], edx
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        CASE 'packet over end'
        mov cx, 2
        mov edx, [total]
        dec edx
        mov ax, [seg1]
        call mkpk
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        CASE 'packet high lba'
        call onepk
        mov dword [pk+12], 1
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        CASE 'packet count 0'
        call onepk
        mov word [pk+2], 0
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        ; not served: none may reach the disk
        CASE 'format 05'
        mov ax, 0501h
        mov bx, buf
        mov cx, 1
        call do13
        call show0
        CASE 'long read 0A'
        mov ax, 0A01h
        mov bx, buf
        mov cx, 1
        call do13
        call show0
        CASE 'long write 0B'
        mov ax, 0B01h
        mov bx, buf
        mov cx, 1
        call do13
        call show0
        CASE 'eject 46'
        mov ax, 4600h
        call do13
        call show0
        CASE 'function F0'
        mov ax, 0F000h
        call do13
        call show0
        ; three sectors written with DF set, read back, and put back as they were
        CASE 'keep 10-12'
        mov cx, 3
        mov edx, 10
        mov ax, [seg3]
        call mkpk
        mov ax, 4200h
        call do13p
        mov ax, [pk+2]
        call show
        test byte [r_fl], 1
        jnz .end
        mov es, [seg2]
        xor di, di
        mov cx, 768
        mov ax, 5A01h
.p:     stosw
        add ax, 0123h
        loop .p
        CASE 'write 3'
        mov bx, 0
        mov cx, 11                      ; CHS 0/0/11: sector 10
        mov ax, 0303h
        mov byte [df], 1
        call do13
        mov byte [df], 0
        call show0
        push cs
        pop es
        CASE 'read back 3'
        mov ax, [seg1]
        call fill
        mov cx, 3
        mov edx, 10
        call mkpk
        mov ax, 4200h
        call do13p
        mov cx, 768
        call same
        call show
        CASE 'put back 3'
        mov cx, 3
        mov edx, 10
        mov ax, [seg3]
        call mkpk
        mov ax, 4300h
        call do13p
        mov ax, [pk+2]
        call show
.end:   mov si, s_done
        call puts
        mov ax, 4C00h
        int 21h

; the call, with AX BX CX SI ES as set; ES is the program's again after it
do13p:  mov si, pk
do13:   mov dl, [drv]
        mov dh, 0
        mov di, 1357h
        mov bp, 2468h
        mov [i_ax], ax
        mov [i_bx], bx
        mov [i_cx], cx
        mov [i_dx], dx
        mov [i_si], si
        mov [i_es], es
        sti
        cmp byte [df], 0
        je .d
        std
.d:     mov [i_sp], sp
        int 13h
        mov [cs:r_sp], sp
        mov sp, [cs:i_sp]
        pushf
        cld
        mov [cs:r_ax], ax
        pop ax
        mov [cs:r_fl], ax
        mov ax, ds
        push cs
        pop ds
        mov [r_ds], ax
        mov [r_bx], bx
        mov [r_cx], cx
        mov [r_dx], dx
        mov [r_si], si
        mov [r_di], di
        mov [r_bp], bp
        mov [r_es], es
        push cs
        pop es
        sti
        ret

show0:  xor ax, ax
show:   push ax
        mov si, [nm]
        call puts
        mov si, s_cl
        call puts
        mov al, [r_fl]
        and al, 1
        call hex1
        call sp1
        mov al, [r_ax+1]
        call hex2
        call sp1
        mov al, [r_ax]
        call hex2
        call sp1
        mov al, 0
        mov bx, [i_sp]
        cmp bx, [r_sp]
        jne .sp
        inc al
.sp:    call hex1
        call sp1
        mov al, 1
        mov bx, cs
        cmp bx, [r_ds]
        jne .bad
        mov bx, [i_es]
        cmp bx, [r_es]
        jne .bad
        cmp word [r_di], 1357h
        jne .bad
        cmp word [r_bp], 2468h
        jne .bad
        mov bx, [i_si]
        cmp bx, [r_si]
        jne .bad
        mov bx, [i_ax]
        cmp bh, 08h
        je .ok
        cmp bh, 15h
        je .ok
        cmp bh, 41h
        je .ok
        mov bx, [i_bx]
        cmp bx, [r_bx]
        jne .bad
        mov bx, [i_cx]
        cmp bx, [r_cx]
        jne .bad
        mov bx, [i_dx]
        cmp bx, [r_dx]
        je .ok
.bad:   mov al, 0
.ok:    call hex1
        call sp1
        mov al, 0
        test byte [r_fl+1], 2
        jz .if
        inc al
.if:    call hex1
        call sp1
        pop ax
        call hex4
        jmp crlf

; AX a segment: filled with A5h, 64 KB
fill:   push es
        push ax
        mov es, ax
        xor di, di
        mov eax, 0A5A5A5A5h
        mov cx, 4000h
        rep stosd
        pop ax
        pop es
        ret
; a packet: CX sectors from EDX to AX:0; onepk: one from 0 to buf
onepk:  mov cx, 1
        mov edx, 0
        mov ax, cs
        call mkpk
        mov word [pk+4], buf
        ret
mkpk:   mov byte [pk], 16
        mov byte [pk+1], 0
        mov [pk+2], cx
        mov word [pk+4], 0
        mov [pk+6], ax
        mov [pk+8], edx
        mov dword [pk+12], 0
        ret
packets:
        mov ax, [seg2]
        call fill
        mov edx, 0
.l:     mov cx, 16
        mov ax, [seg2]
        call mkpk
        mov ax, dx
        shl ax, 9
        mov [pk+4], ax
        push edx
        mov dl, [drv]
        mov si, pk
        mov ah, 42h
        int 13h
        pop edx
        add edx, 16
        cmp edx, 128
        jb .l
        ret
; AX 1 where seg1 and seg2 hold the same CX words
same:   push ds
        push es
        mov es, [seg2]
        mov ds, [seg1]
        xor si, si
        xor di, di
        repe cmpsw
        mov ax, 1
        je .x
        mov ax, 0
.x:     pop es
        pop ds
        ret
; 2,048 bytes from seg1:FC10h end at seg2:0410h
wrapck: push ds
        mov ds, [seg1]
        mov eax, [0]
        mov bx, 2
        cmp eax, 0A5A5A5A5h
        jne .x
        mov ds, [cs:seg2]
        mov bx, 1
        mov eax, [040Ch]
        cmp eax, 0A5A5A5A5h
        jne .x
        mov bx, 0
.x:     mov ax, bx
        pop ds
        ret

%include "edgelib.inc"

s_cl    db ': ', 0
s_done  db 'I13EDGE: done', 13, 10, 0
nm      dw 0
drv     db 0
df      db 0
        align 2
seg1    dw 0
seg2    dw 0
seg3    dw 0
total   dd 0
i_ax    dw 0
i_bx    dw 0
i_cx    dw 0
i_dx    dw 0
i_si    dw 0
i_es    dw 0
i_sp    dw 0
r_sp    dw 0
r_ax    dw 0
r_bx    dw 0
r_cx    dw 0
r_dx    dw 0
r_si    dw 0
r_di    dw 0
r_bp    dw 0
r_ds    dw 0
r_es    dw 0
r_fl    dw 0
pk      times 16 db 0
par     times 30 db 0
buf:    resb 512
