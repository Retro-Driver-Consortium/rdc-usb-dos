; boxtest.asm - BOXT.COM, for the enhanced mode readings of tests/dos-host/enhancedrun.py.
;
;   BOXT B            whether DOS keeps its disk buffers in the high memory area
;   BOXT I n llllllll BIOS disk 81h through INT 13h: function 08h, 02h of the first sector,
;                     42h of 64 sectors from LBA l (8 hex digits) and 48h, to C:\RDCU\I13n.BIN:
;                     CF and AX, CX, DX of 08h, CF and AX of 02h, CF and AX of 42h, CF and AX of
;                     48h, a word each, its count of sectors in 8 bytes and their size, the
;                     sectors 42h's packet says were moved and the bytes of 48h's answer, a word each, then the 512 and the 32768 bytes read, E5h where nothing was
;   BOXT P d:         one buffer for a write and a read, each after a wait for a key in which
;                     Windows can page the buffer out: 59904 bytes of d:\SRC.BIN written to
;                     d:\PAGED.BIN, the next 59904 to C:\RDCU\PAGEIN.BIN. Its steps on port E9h,
;                     "LEG SEGMENT hhhh", the buffer's, before the first. The first request of
;                     the read that goes straight into the buffer is marked 1 and held four seconds by the probe images
;                     (src/vxd/rdcuvprb.h). DOS's critical error in the write (1) or the read (2)
;                     is answered Retry once each, told as "LEG BUFFER RETRY n", any other Fail.
;   BOXT C            "LEG CDS ssss:oooo" on port E9h, where DOS has its table of drives
;   BOXT X hhhh       the XMS handle's count of locks and its KB, on the screen
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build: nasm -f bin -o BOXT.COM boxtest.asm

        bits 16
        cpu 386
        org 100h

DISK    equ 81h
SECTORS equ 64
GUARD   equ 256
PIECE   equ 0EA00h                      ; 117 sectors: DOS moves whole sectors straight to the caller

start:  cld
        mov ax, cs
        add ax, 1000h                   ; a segment of its own for the data
        mov [segm], ax
        mov [pk+6], ax
        mov si, 81h
        call skip
        lodsb
        and al, 0DFh
        cmp al, 'B'
        je buffers
        cmp al, 'I'
        je bios
        cmp al, 'P'
        je paged
        cmp al, 'C'
        je drives
        cmp al, 'X'
        je xms
        mov ax, 4C01h
        int 21h

; DOS's list of lists: at 12h a far pointer to the buffers' record, whose first dword
; points to a buffer and whose byte 0Ch is 1 with the buffers in the high memory area.
buffers:
        mov ah, 52h
        int 21h
        les bx, [es:bx+12h]
        mov dx, t_low
        cmp byte [es:bx+0Ch], 1
        jne .say
        cmp word [es:bx+2], 0FFFFh
        jne .say
        mov dx, t_high
.say:   mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

drives: mov ah, 52h
        int 21h
        les bx, [es:bx+16h]
        mov di, t_cds + 8
        mov dx, es
        call hex4
        inc di
        mov dx, bx
        call hex4
        mov si, t_cds
        call e9
        mov ax, 4C00h
        int 21h

xms:    call skip
        mov cx, 4
        call number
        mov ax, 4310h
        int 2Fh
        mov [xmsm], bx
        mov [xmsm+2], es
        mov dx, [value]
        mov ah, 0Eh
        call far [xmsm]
        cmp ax, 1
        jne .say
        push dx
        mov dl, bh
        mov dh, 0
        mov di, t_xms + 10
        call hex4
        pop dx
        mov di, t_xms + 18
        call hex4
.say:   mov dx, t_xms
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

; CX hex digits at SI to [value]
number: xor ebx, ebx
.hex:   lodsb
        cmp al, '9'
        jbe .digit
        or al, 20h
        sub al, 27h
.digit: sub al, '0'
        movzx eax, al
        shl ebx, 4
        or ebx, eax
        loop .hex
        mov [value], ebx
        ret

; DX as four hex digits at DI, which is left after them
hex4:   mov cx, 4
.nib:   rol dx, 4
        mov al, dl
        and al, 15
        add al, '0'
        cmp al, '9'
        jbe .put
        add al, 7
.put:   mov [di], al
        inc di
        loop .nib
        ret

bios:   call skip
        lodsb
        mov [iname+11], al
        call skip
        mov cx, 8
        call number
        mov [pk+8], ebx
        mov ax, [2]                     ; the end of the memory that DOS gave it
        mov dx, cs
        sub ax, dx
        cmp ax, 3000h                   ; this program's segment, the data's and that of its copy
        jae .room
        mov si, t_memory
        jmp ends
.room:
        mov es, [segm]
        xor di, di
        mov cx, 8000h                   ; the whole segment
        mov ax, 0E5E5h
        rep stosw
        xor ax, ax
        mov es, ax
        xor di, di
        mov ah, 8
        mov dl, DISK
        int 13h
        setc [r08]
        mov [r08+2], ax
        mov [r08+4], cx
        mov [r08+6], dx
        xor di, di                      ; which wrote nothing to the data
        call past
        xor bx, bx
        mov ax, 0201h
        mov cx, 1
        mov dx, DISK
        int 13h
        setc [r02]
        mov [r02+2], ax
        mov di, 512                     ; nor may it go on behind its sector
        call past
        call keep
        mov si, pk
        mov ah, 42h
        mov dl, DISK
        int 13h
        setc [r42]
        mov [r42+2], ax
        mov ax, [pk+2]
        mov [rmoved], ax
        mov di, 512 + SECTORS*512       ; nor may the second read, which leaves the first one's sector as it was
        call past
        mov cx, 256
        call same
        call keep
        mov si, params
        mov ah, 48h
        mov dl, DISK
        int 13h
        setc [r48]
        mov [r48+2], ax
        push cs
        pop es
        mov al, 0E5h
        mov di, before
        mov cx, GUARD
        repe scasb
        jne failed
        mov di, behind
        mov cx, GUARD
        repe scasb
        jne failed
        mov cx, 8000h                   ; and 48h leaves what both have read
        call same
        mov eax, [params+16]
        mov [rcap], eax
        mov eax, [params+20]
        mov [rcap+4], eax
        mov ax, [params+24]
        mov [rsize], ax
        mov ax, [params]
        mov [rbytes], ax
        mov dx, iname
        call create
        mov dx, r08
        mov cx, 34
        mov ah, 40h
        int 21h
        jc failed
        cmp ax, cx
        jne failed
        mov cx, 512 + SECTORS*512
        call save
        mov ax, 4C00h
        int 21h

paged:  call skip
        lodsb
        mov [sname], al
        mov [oname], al
        mov ax, 3D00h
        mov dx, sname
        int 21h
        jc failed
        mov [hsrc], ax
        mov dx, oname                   ; made here, so that the write is the next request after the key
        call create
        mov [hout], bx
        call load
        mov dx, critical
        mov ax, 2524h
        int 21h
        mov dx, [segm]
        mov di, t_seg + 12
        call hex4
        mov si, t_seg
        call e9
        mov si, t_step1
        call wait_key
        mov byte [judged], '1'
        mov bx, [hout]                  ; the write, from a buffer not touched since
        mov cx, PIECE
        call save
        mov byte [judged], 0
        mov si, t_step2
        call wait_key
        push es
        mov ax, 40h
        mov es, ax
        mov word [es:0F2h], 0204h       ; four seconds, for a request into this buffer alone
        push word [segm]
        pop word [es:0F4h]
        mov byte [es:0F1h], 1
        pop es
        mov byte [judged], '2'
        call load                       ; the read, into it
        mov byte [judged], 0
        mov dx, pname
        call create
        mov cx, PIECE
        call save
        mov si, t_step3
        call e9
        mov ax, 4C00h
        int 21h

; INT 24h: the first error of each judged use is answered Retry and told with its number, any
; other Fail, which ends the program with LEG BUFFER ERROR.
critical:
        push si
        push ds
        push cs
        pop ds
        mov al, [judged]
        cmp al, [retried]               ; also equal where nothing is judged: 0 of 0
        je .fail
        test al, al
        jz .fail
        mov [retried], al
        mov [t_retry+17], al
        mov si, t_retry
        call e9
        mov al, 1
        jmp .out
.fail:  mov al, 3
.out:   pop ds
        pop si
        iret

failed: mov si, t_error
ends:   call e9
        mov ax, 4C01h
        int 21h

; The program ends as failed unless the data's segment is E5h from DI to its end
past:   mov es, [segm]
        mov cx, di
        neg cx
        shr cx, 1
        jnz .go
        mov cx, 8000h
.go:
        mov ax, 0E5E5h
        repe scasw
        jne failed
        ret

; The data's segment copied to the one behind it
keep:   push ds
        mov ax, [segm]
        add ax, 1000h
        mov es, ax
        mov ds, [segm]
        xor si, si
        xor di, di
        mov cx, 8000h
        rep movsw
        pop ds
        ret

; The program ends as failed unless the segment's first CX words are as they were kept
same:   push ds
        mov ax, [segm]
        add ax, 1000h
        mov es, ax
        mov ds, [segm]
        xor si, si
        xor di, di
        repe cmpsw
        pop ds
        jne failed
        ret

skip:   lodsb
        cmp al, ' '
        je skip
        dec si
        ret

; BX = the handle of the new file at DS:DX
create: mov ah, 3Ch
        xor cx, cx
        int 21h
        jc failed
        mov bx, ax
        ret

; CX bytes of the data to the file BX, which is closed
save:   push ds
        mov ds, [segm]
        xor dx, dx
        mov ah, 40h
        int 21h
        pop ds
        jc failed
        cmp ax, cx
        jne failed
        mov ah, 3Eh
        int 21h
        jc failed
        ret

load:   mov bx, [hsrc]
        mov cx, PIECE
        push ds
        mov ds, [segm]
        xor dx, dx
        mov ah, 3Fh
        int 21h
        pop ds
        jc failed
        cmp ax, cx
        jne failed
        ret

wait_key:
        call e9
        mov ah, 7
        int 21h
        ret

e9:     lodsb
        test al, al
        jz .done
        out 0E9h, al
        jmp e9
.done:  ret

segm    dw 0
value   dd 0
xmsm    dd 0
judged  db 0                            ; the use under way, '1' or '2'
retried db 0                            ; the last use whose error was answered Retry
hsrc    dw 0
hout    dw 0
r08     dw 0, 0, 0, 0
r02     dw 0, 0
r42     dw 0, 0
r48     dw 0, 0
rcap    dd 0, 0
rsize   dw 0
rmoved  dw 0
rbytes  dw 0
before  times GUARD db 0E5h             ; not to be written to, nor behind the buffer
params  dw 30                           ; function 48h's buffer
        times 28 db 0
behind  times GUARD db 0E5h
pk      db 16, 0
        dw SECTORS, 512, 0
        dd 0, 0
iname   db 'C:\RDCU\I13x.BIN', 0
sname   db 'x:\SRC.BIN', 0
oname   db 'x:\PAGED.BIN', 0
pname   db 'C:\RDCU\PAGEIN.BIN', 0
t_high  db 'BUFFERS IN THE HMA', 13, 10, '$'
t_low   db 'BUFFERS IN LOW MEMORY', 13, 10, '$'
t_seg   db 'LEG SEGMENT 0000', 13, 10, 0
t_cds   db 'LEG CDS 0000:0000', 13, 10, 0
t_xms   db 'XMS LOCKS ---- KB ----', 13, 10, '$'
t_retry db 'LEG BUFFER RETRY n', 13, 10, 0
t_step1 db 'LEG BUFFER 1', 13, 10, 0
t_step2 db 'LEG BUFFER 2', 13, 10, 0
t_step3 db 'LEG BUFFER 3', 13, 10, 0
t_memory db 'LEG NO MEMORY', 13, 10, 0    ; nothing was asked
t_error db 'LEG BUFFER ERROR', 13, 10, 0
