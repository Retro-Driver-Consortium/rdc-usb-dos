; leave.asm - LEAVE n: the current drive filled up to n free clusters of 4,096 bytes (0 to
; 9), by files C:\FILL0.BIN to C:\FILL9.BIN made and extended without writing into them
; (a seek and a write of no bytes). Test code for unirun.py (design record 0009, section
; 5.3), written new in rdc-usb-dos. Built by NASM, -f bin, into LEAVE.COM.
        cpu 386
        bits 16
        org 100h

        mov     si, 81h
.skip:  lodsb
        cmp     al, ' '
        je      .skip
        sub     al, '0'
        movzx   ebp, al
        shl     ebp, 12                 ; the bytes to leave
.next:  mov     ax, 7303h               ; the FAT32 call, whose figures are not scaled
        mov     cx, 44
        mov     dx, root
        mov     di, info
        stc
        int     21h
        jc      .old
        mov     eax, [info + 4]         ; sectors a cluster, bytes a sector, free clusters
        imul    eax, [info + 8]
        imul    eax, [info + 12]
        jmp     .have
.old:   mov     ah, 36h
        mov     dl, 0
        int     21h                     ; AX sectors a cluster, BX free, CX bytes a sector
        movzx   eax, ax
        movzx   ebx, bx
        movzx   ecx, cx
        imul    eax, ecx
        imul    eax, ebx
.have:
        sub     eax, ebp
        jbe     .done
        cmp     eax, 200 * 1024 * 1024
        jbe     .make
        mov     eax, 200 * 1024 * 1024
.make:  mov     edi, eax
        mov     ah, 3Ch
        xor     cx, cx
        mov     dx, name
        int     21h
        jc      .done
        mov     bx, ax
        mov     ax, 4200h
        mov     edx, edi
        mov     ecx, edi
        shr     ecx, 16
        int     21h
        mov     ah, 40h
        xor     cx, cx
        mov     dx, name
        int     21h
        mov     ah, 3Eh
        int     21h
        inc     byte [digit]
        cmp     byte [digit], '9'
        jbe     .next
.done:  mov     ax, 4C00h
        int     21h

name:   db      'C:\FILL'
digit:  db      '0.BIN', 0
root:   db      'C:\', 0
info:   times 44 db 0
