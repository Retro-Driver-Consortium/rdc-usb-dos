; rdcucd.asm - RDCUCD.SYS: the CD device for MSCDEX and SHSUCDX (device name
; RDCUCD01), a thin front end for the USB CD and DVD drives of RDCUDOS.SYS:
;           DEVICE=C:\RDCU\RDCUCD.SYS [/N:n]   (after RDCUDOS.SYS)
;           MSCDEX.EXE /D:RDCUCD01             (AUTOEXEC.BAT; SHSUCDX.COM on FreeDOS)
; USB drives come and go: RDCUCD01 has as many units as drives were found at boot,
; at least one (/N:n sets 1-8); a unit without a drive reports "drive not ready".
; It answers IOCTL input 0 (the device header's address) itself and hands every
; other request header to the driver by its programming interface on INT 2Fh,
; RDCU_FN_CDREQ, the multiplex id found at INIT (design record 0011, sections 5
; and 6; design record 0007). Strategy completes each request but INIT, which
; Interrupt does: two DOS boxes in Windows may each be between the two calls, and
; nothing of a request is kept in here for them to meet in (record 0010, section 21.1).
;
; Arrived from WINUSB 1.2, src/dos/wincd.asm at https://github.com/ages2001/WINUSB,
; commit 931b07fed072d1234be0c9c70c0760d43a746722 (its USB build, -DPKG_USB; the
; file names its maker nowhere and carries no notice), held to it by
; scripts/arrival/dos-ranges.json, whose edits, each pinned with its reason, are the
; only changes of the code: this repository's names and messages (drafts), the
; interface's names from rdcuapi.inc, the multiplex id found among C0h to FFh with
; the public block checked (new assembly, record 0011, section 5), the CD drive
; count read only where the answer covers it, and the request completed by Strategy
; with its block on the caller's stack (new assembly, record 0010, section 21.1).
;
; Build: nasm -f bin -I src/include/ -o RDCUCD.SYS src/cdrom/rdcucd.asm

        bits 16
        org 0

%include "rdcuapi.inc"

%define DEVNAME 'RDCUCD01'
%define CORESYS 'RDCUDOS.SYS'
%define CDSYS   'RDCUCD'

hdr:    dd -1
        dw 0C800h               ; character device, IOCTL, open/close/removable media
        dw strategy
        dw interrupt
        db DEVNAME
        dw 0                    ; reserved
        db 0                    ; drive letter (set by MSCDEX)
units   db 0                    ; number of drives

reqptr  dd 0                    ; INIT's request header, 0 once it is done
mplex   db 0                    ; the driver's multiplex id, found at INIT

strategy:
        pushf
        push ds
        push es
        push ax
        push bx
        push si
        mov al, [es:bx+2]
        test al, al
        jnz .req
        mov [cs:reqptr], bx
        mov [cs:reqptr+2], es
        jmp done
.req:
        cmp al, 3                       ; IOCTL input 0: address of the device header
        jne .core
        lds si, [es:bx+0Eh]
        cmp byte [si], 0
        jne .core
        mov word [si+1], hdr
        mov [si+3], cs
        mov word [es:bx+3], 0100h
        jmp done
.core:
        ; the driver's body handles the request header and sets its status
        push es
        push bx
        push dword 0                    ; struct rdcu_apireq, its last field first: rsv
        push es                         ; buf
        push bx
        push dword 0                    ; retlen
        push dword 30                   ; buflen
        push dword 0                    ; arg2, arg1, arg0
        push dword 0
        push dword 0
        push word 0FFFFh                ; status
        push word RDCU_FN_CDREQ         ; fn
        mov bx, sp
        push ss
        pop es
        mov ah, [cs:mplex]
        mov al, RDCU_AL_CALL
        int 2Fh
        pop ax
        pop ax                          ; status
        add sp, RDCU_REQ_BYTES - 4
        pop bx
        pop es
        test ax, ax
        jz done
        mov word [es:bx+3], 8102h       ; error, done, drive not ready
done:
        pop si
        pop bx
        pop ax
        pop es
        pop ds
        popf
        retf

interrupt:
        pushf
        push ds
        push es
        push ax
        push bx
        push si
        cmp word [cs:reqptr+2], 0
        jne init
        jmp done                        ; Strategy answered it

resident_end:

; struct rdcu_apireq (32 bytes), INIT's
req:
req_fn          dw 0
req_status      dw 0
req_arg0        dd 0
req_arg1        dd 0
req_arg2        dd 0
req_buflen      dd 0
req_retlen      dd 0
req_buf         dd 0
req_rsv         dd 0

; ---------------------------------------------------------------------------
; INIT: RDCUDOS.SYS must be loaded and serving
info    times RDCU_INFO_BYTES db 0

init:
        push cx
        push dx
        push di
        push cs
        pop ds
        mov dx, msg_banner
        call print
        ; the driver's multiplex id: C0h to FFh asked in turn, the first giving this
        ; interface's installation answer taken, its public block's signature and
        ; major version checked, as RDCUMOUS.DRV finds it (design record 0007,
        ; section 3.1; roadmap question 24)
        mov byte [mplex], RDCU_MX_FIRST
.scan:  mov ah, [mplex]
        xor al, al
        xor bx, bx                      ; no word of the answer left from an earlier call
        xor cx, cx
        xor dx, dx
        push es
        int 2Fh
        cmp al, 0FFh
        jne .next
        cmp bx, RDCU_MX_BX
        jne .next
        cmp cx, RDCU_MX_CX
        jne .next
        cmp word [es:di+RDCU_PB_SIG], 'RD'
        jne .next
        cmp word [es:di+RDCU_PB_SIG+2], 'CB'
        jne .next
        cmp byte [es:di+RDCU_PB_VERSION+1], RDCU_API_MAJOR
        jne .next
        cmp byte [es:di+RDCU_PB_STATE], RDCU_ST_ASIDE
        pop es
        je .aside
        jmp .found
.next:  pop es
        inc byte [mplex]                ; the next id, up to FFh
        jnz .scan
        jmp .nodisk
.aside: mov dx, msg_aside
        call print
        jmp .fail
.found:
        ; number of CD/DVD drives: rdcu_info's cd_drives, where the answer holds it
        mov word [req_fn], RDCU_FN_INFO
        mov word [req_status], 0FFFFh
        mov word [req_buflen], RDCU_INFO_BYTES
        mov word [req_buf], info
        mov [req_buf+2], cs
        push es
        push cs
        pop es
        mov bx, req
        mov ah, [mplex]
        mov al, RDCU_AL_CALL
        int 2Fh
        pop es
        cmp word [req_status], 0
        jne .nodisk
        xor al, al                      ; no count in an answer from before interface 0.2
        cmp word [req_retlen], RDCU_INFO_CDDRIVES + 1
        jb .count
        cmp byte [info+RDCU_INFO_VERSION+1], RDCU_API_MAJOR
        jne .count
        cmp word [info+RDCU_INFO_VERSION], 2
        jb .count
        mov al, [info+RDCU_INFO_CDDRIVES]
.count:
        ; the USB drives found (WINUSB has no IDE / SATA drives: those are WINCD's)
        mov [cdcount], al
        push ax
        add al, '0'
        mov [msg_f], al
        mov dx, msg_found
        call print
        pop ax
        call parse_n                    ; /N:n
        test ah, ah
        jz .havecnt
        mov al, ah
.havecnt:
        test al, al
        jnz .setcnt
        mov al, 1                       ; one unit for a drive plugged in later
.setcnt:
        mov [units], al
        add al, '0'
        mov [msg_n], al
        mov dx, msg_ok
        call print
        les bx, [reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], resident_end
        mov [es:bx+10h], cs
        mov word [es:bx+3], 0100h
        jmp .ret
.nodisk:
        mov dx, msg_nodisk
        call print
        jmp .fail
.fail:
        les bx, [reqptr]
        mov byte [es:bx+0Dh], 0
        mov word [es:bx+0Eh], 0
        mov [es:bx+10h], cs
        mov word [es:bx+3], 810Ch
.ret:
        mov word [reqptr+2], 0
        pop di
        pop dx
        pop cx
        jmp done

; AH = n of /N:n on the DEVICE= line (1-8), 0 without it. The number is read whole: one
; outside 1 to 8, or with other characters joined to it, is passed over
parse_n:
        pushf                           ; DOS does not promise the string direction at INIT
        cld
        push ds
        push si
        les bx, [cs:reqptr]
        lds si, [es:bx+12h]
        xor ah, ah
.next:  lodsb
        cmp al, 13
        je .end
        cmp al, 10
        je .end
        test al, al
        jz .end
        cmp al, '/'
        jne .next
        lodsb
        and al, 0DFh
        cmp al, 'N'
        jne .next
        lodsb
        cmp al, ':'
        jne .next
.digit: lodsb
        sub al, '0'
        cmp al, 9
        ja .ended
        mov bh, ah                      ; AH = AH * 10 + the digit, kept at 9 once past 8
        shl ah, 3
        add ah, bh
        add ah, bh
        add ah, al
        cmp ah, 9
        jbe .digit
        mov ah, 9
        jmp .digit
.ended: add al, '0'                     ; the character the number ended at
        cmp al, '/'
        je .range
        cmp al, ' '                     ; a space, a tab, or the line's end
        ja .bad
.range: cmp ah, 1
        jb .bad
        cmp ah, 8
        jbe .end
.bad:   xor ah, ah
        dec si                          ; .next sees that character too
        jmp .next
.end:   pop si
        pop ds
        popf
        mov al, [cs:cdcount]
        ret

print:  push ax
        mov ah, 09h
        int 21h
        pop ax
        ret

cdcount         db 0                    ; the CD drives the driver found
msg_banner      db 'RDC USB CD/DVD Driver 0.1.2.0', 13, 10, '$'
msg_found       db CDSYS, ': '
msg_f           db '0 USB CD/DVD drive(s) now', 13, 10, '$'
msg_ok          db CDSYS, ': device ', DEVNAME, ', '
msg_n           db '0 unit(s) for USB drives, plugged in now or later', 13, 10, '$'
msg_nodisk      db CDSYS, ': ', CORESYS, ' is not loaded (it must come first in CONFIG.SYS)', 13, 10, '$'
msg_aside       db CDSYS, ': ', CORESYS, ' stands aside and serves nothing: not installed', 13, 10, '$'
