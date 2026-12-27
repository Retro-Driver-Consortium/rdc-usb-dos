; bti13.asm - BTI13.COM, for the boot rig's --bios stock-floppy-first and --uas-model
; (design record 0017, sections 10.4 and 10.4.1). The guest's INT 13h calls, printed for the rig
; to read from C:\RDCU\I13n.TXT:
;
;   I13 08 80 CF=0 AH=00 DL=02              AH=08h on each hard disk 80h to 84h: CF, AH and the
;                                           count of hard disks the BIOS gives in DL
;   I13 READ 81 CF=0 AH=00 RDCU-MARK-IDE1   sector 3 (LBA 2) of each of 81h to 83h, read by CHS,
;                                           its first bytes printed to the first zero or CR
;   I13 WRITE 81 CF=0 AH=00                 where the read found a disk, sector 2 (LBA 1) written
;                                           with RDCU-WROTE-nn and zeros: the rig finds it on the
;                                           disk's image after the run
;
; With PROBE_BOOT, the read of drive 80h prints all of LBA 0 as hex. BOOT_ONLY skips
; the probes above so the UAS reading leaves every disk sector untouched.
; PROBE_EDD selects AH=42h for that LBA 0 read (record 0046, part 5).
;
; The rig puts the mark at LBA 2, in the gap before the partition (sector 63), so that neither
; the read nor the write touches a file system. Test code, not a driver of this project.
; Assembled by bootrun.py: nasm -f bin -o BTI13.COM bti13.asm

        cpu 386
        org 100h

start:
%ifdef PROBE_BOOT
        mov byte [drv], 80h
        call do80
%endif
%ifndef BOOT_ONLY
        mov byte [drv], 80h
.l08:   call do08
        inc byte [drv]
        cmp byte [drv], 85h             ; through 84h: the first number with no disk in the
        jb .l08                         ; largest reading (two IDE disks and the second stick)
        mov byte [drv], 81h
.lrw:   call doread
        cmp byte [cf], 0
        jne .next
        call dowrite
.next:  inc byte [drv]
        cmp byte [drv], 84h
        jb .lrw
%endif
        mov ax, 4C00h
        int 21h

do08:
        mov ah, 08h
        mov dl, [drv]
        int 13h
        mov [ahv], ah
        mov [dlv], dl
        pushf
        pop bx
        and bl, 1
        mov [cf], bl
        mov si, s08
        call puts
        mov al, [drv]
        call hex8
        mov si, s_cf
        call puts
        mov al, [cf]
        add al, '0'
        call putc
        mov si, s_ah
        call puts
        mov al, [ahv]
        call hex8
        mov si, s_dl
        call puts
        mov al, [dlv]
        call hex8
        jmp crlf

%ifdef PROBE_BOOT
do80:
%ifdef PROBE_EDD
        mov [dap_segment], ds
        mov si, dap
        mov dl, [drv]
        mov ah, 42h
        int 13h
        mov [ahv], ah
        pushf
        pop ax
        and al, 1
        mov [cf], al
%else
        mov cx, 0001h                   ; cylinder 0, sector 1 (LBA 0)
        call read_sector
%endif
        mov si, s_sector
        call read_status
        cmp byte [cf], 0
        jne crlf
        mov si, s_sp
        call puts
        mov si, rbuf
        mov cx, 512
        cld
.hex:   lodsb
        push cx
        push si
        call hex8
        pop si
        pop cx
        loop .hex
        jmp crlf
%endif

read_sector:
        push ds
        pop es                         ; AH=08h may have changed ES
        mov ax, 0201h
        mov dh, 0
        mov dl, [drv]
        mov bx, rbuf
        int 13h
        mov [ahv], ah
        pushf
        pop ax
        and al, 1
        mov [cf], al
        ret

read_status:
        call puts
        mov al, [drv]
        call hex8
        mov si, s_cf
        call puts
        mov al, [cf]
        add al, '0'
        call putc
        mov si, s_ah
        call puts
        mov al, [ahv]
        jmp hex8

doread:
        mov cx, 0003h                   ; cylinder 0, sector 3 (LBA 2)
        call read_sector
        mov si, s_read
        call read_status
        cmp byte [cf], 0
        jne crlf
        mov si, s_sp
        call puts
        mov si, rbuf
        mov cx, 16
.pr:    mov al, [si]
        test al, al
        jz crlf
        cmp al, 13
        jz crlf
        push cx
        push si
        call putc
        pop si
        pop cx
        inc si
        loop .pr
        jmp crlf

dowrite:
        push ds
        pop es
        mov di, wbuf
        mov cx, 512
        xor al, al
        rep stosb
        mov si, wpre
        mov di, wbuf
        mov cx, 11
        rep movsb
        mov al, [drv]
        call hex2m
        mov ax, 0301h
        mov cx, 0002h                   ; cylinder 0, sector 2 (LBA 1)
        mov dh, 0
        mov dl, [drv]
        mov bx, wbuf
        int 13h
        mov [ahv], ah
        pushf
        pop ax
        and al, 1
        mov [cf], al
        mov si, s_write
        call puts
        mov al, [drv]
        call hex8
        mov si, s_cf
        call puts
        mov al, [cf]
        add al, '0'
        call putc
        mov si, s_ah
        call puts
        mov al, [ahv]
        call hex8
crlf:   mov si, s_crlf
puts:   mov dx, si
        mov ah, 09h
        int 21h
        ret

putc:   mov dl, al
        mov ah, 02h
        int 21h
        ret

hex8:   push bx                         ; BL holds the low nibble: putc writes AH
        mov bl, al
        shr al, 4
        call hexd
        mov al, bl
        call hexd
        pop bx
        ret

hexd:   and al, 0Fh
        cmp al, 10
        jb .num
        add al, 'A' - 10
        jmp putc
.num:   add al, '0'
        jmp putc

hex2m:  push ax
        mov ah, al
        shr al, 4
        call hexd2m
        mov al, ah
        call hexd2m
        pop ax
        ret

hexd2m: and al, 0Fh
        cmp al, 10
        jb .num
        add al, 'A' - 10
        jmp .w
.num:   add al, '0'
.w:     mov [di], al
        inc di
        ret

s08     db 'I13 08 $'
s_read  db 'I13 READ $'
%ifdef PROBE_BOOT
s_sector db 'I13 SECTOR $'
%endif
s_write db 'I13 WRITE $'
s_cf    db ' CF=$'
s_ah    db ' AH=$'
s_dl    db ' DL=$'
s_sp    db ' $'
s_crlf  db 13, 10, '$'
wpre    db 'RDCU-WROTE-'
drv     db 0
cf      db 0
ahv     db 0
dlv     db 0
rbuf    times 512 db 0
wbuf    times 512 db 0

%ifdef PROBE_EDD
        align 4
dap:    db 10h, 0
        dw 1, rbuf
dap_segment: dw 0
        dq 0
%endif
