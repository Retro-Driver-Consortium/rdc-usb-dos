; rdcuw30x.inc - RDCUDOS.SYS: Windows 3.0 in standard mode on a PC with more than 16 MB
; (design record 0002, section 4.16.1).
;
; Adapted from WINUSB 1.2's src/dos/win30x.inc (https://github.com/ages2001/WINUSB, commit
; 931b07fed072d1234be0c9c70c0760d43a746722; the same file as in USBWIN 1.3), which carries no
; notice of its own; arrived on the author's grant as docs/legal-provenance.md records it
; (D3, D23).
;
; DOSX.EXE of Windows 3.0, a 286 DOS extender with 24-bit addresses, takes the largest free
; XMS block; where that block reaches above 16 MB, the PC restarts on WIN /S. The XMS entry
; given out by INT 2Fh AX=4310h is replaced by w30x_entry: to DOSX.EXE and the programs it
; starts, function 08h (query free memory) reports only what lies below 16 MB. Everything
; else goes to the XMS driver unchanged.

w30x_real       dd 0                    ; the XMS driver's entry, as the chain last gave it

; INT 2Fh AX=4310h, from rdcu_int2f. Not replaced while Windows runs in 386 enhanced mode:
; Windows' own XMS calls then go as they did.
w30x_xms:
        cmp byte [cs:win_on], 0
        jne .down
        pushf
        call far [cs:old2f]
        mov [cs:w30x_real], bx
        mov [cs:w30x_real+2], es
        push cs
        pop es
        mov bx, w30x_entry
        iret
.down:  jmp far [cs:old2f]

; The entry given out: the five bytes XMS programs expect, so that it can be hooked.
w30x_entry:
        jmp short .go
        nop
        nop
        nop
.go:    cmp byte [cs:win_on], 0         ; an entry kept from before Windows
        jne .real
        cmp ah, 08h
        je .query
.real:  jmp far [cs:w30x_real]

.query: call w30x_isdosx
        jne .real
        call far [cs:w30x_real]
        test ax, ax
        jz .ret
        push bx
        push cx
        push si
        push di
        push bp
        mov si, ax                      ; the largest free block, KB
        mov di, dx                      ; all free memory, KB
        ; where the largest block starts: taken, locked, given back
        mov dx, si
        mov ah, 09h
        call far [cs:w30x_real]
        test ax, ax
        jz .kept
        mov bp, dx                      ; the handle
        mov ah, 0Ch
        call far [cs:w30x_real]
        test ax, ax
        jz .undo
        ; DX:BX the block's address; KB of it below 16 MB = (1000000h - address) / 1024
        cmp dx, 100h
        jae .none
        mov ax, 100h
        sub ax, dx                      ; 64 KB units below 16 MB, less the low word's part
        mov cl, 6
        shl ax, cl                      ; KB
        mov cx, bx
        shr cx, 10                      ; the low word's KB, rounded down
        sub ax, cx
        test bx, 3FFh
        jz .lim
        dec ax                          ; a part of a KB at the start does not count
.lim:   cmp si, ax
        jbe .unl
        mov si, ax
        jmp short .unl
.none:  xor si, si
.unl:   mov dx, bp
        mov ah, 0Dh
        call far [cs:w30x_real]
        mov dx, bp
        mov ah, 0Ah
        call far [cs:w30x_real]
        mov ax, si
        cmp di, si                      ; all free memory: no more than that block's figure
        jbe .tot
        mov di, si
.tot:   mov dx, di
        jmp short .out
.undo:  mov dx, bp
        mov ah, 0Ah
        call far [cs:w30x_real]
.kept:  mov ax, si                      ; the block not looked at: both figures as answered
        mov dx, di
.out:   test ax, ax
        pop bp                          ; no POP here changes the flags
        pop di
        pop si
        pop cx
        pop bx                          ; BL as the XMS driver answered
        jnz .ret
        mov bl, 0A0h                    ; all the free memory is above 16 MB
.ret:   retf

; ZF set where the running program is DOSX.EXE or one it started (KRNL286): the names in
; the memory control blocks of the program and of up to three of its parents.
w30x_isdosx:
        push ax
        push bx
        push cx
        push es
        mov ah, 62h
        int 21h
        mov cx, 4
.l:     dec bx
        mov es, bx
        mov ax, [es:8]
        and ax, 0DFDFh                  ; upper case (WIN.COM starts it as "dosx")
        cmp ax, 'DO'
        jne .n
        mov ax, [es:10]
        and ax, 0DFDFh
        cmp ax, 'SX'
        jne .n
        cmp byte [es:12], 0             ; the name's end
        je .x
.n:     inc bx
        mov es, bx
        mov ax, [es:16h]                ; the parent's PSP
        cmp ax, bx
        je .no
        mov bx, ax
        loop .l
.no:    or cx, 1                        ; ZF clear
.x:     pop es
        pop cx
        pop bx
        pop ax
        ret
