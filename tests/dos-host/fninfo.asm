; fninfo.asm - FNINFO.COM, a DOS program that finds RDCUDOS.SYS by its programming
; interface on INT 2Fh and prints what the interface answers (design record 0007,
; sections 3.1 to 3.5; design record 0011, section 15, step 2), for the readings of
; tests/dos-host/fnrun.py.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; What it does, each step printed on a line of its own:
;   the scan: AH from C0h to FFh, AL 00h, BX and CX 0, until AL FFh, BX 'RD', CX 'CU'
;     where ES:DI's block begins RDCB and DH and the block's major are 0; the id, DX
;     and the public block's fields
;   RDCU_FN_INFO with buflen 108: AX, the block's status and retlen, every field, and
;     the public block's state read again after the call
;   the same call with the request block at a segment's end (xxxx:FFF0) and the
;     buffer crossing one (yyyy:FFF8): AX, status, retlen, whether its first 100
;     bytes and its last 4 are those of the call before (the time between them
;     aside), and whether the 512 bytes where a copy that wraps would write are as
;     they were (a pattern written before)
;   the same call with the request block and the buffer in the HMA, given as
;     segments below FFFFh whose offsets carry past it (hma, below)
;   RDCU_FN_INFO with buflen 4 (a caller of a smaller structure) and with buflen 0
;   code 0013h (RDCU_FN_TBTREE, interface 0.7; no host interface in the guest): AX
;   RDCU_FN_CDREQ with a 26-byte request header (IOCTL input, unit 0): AX, retlen
;     and the header's status word
;   AL 02h: AX
;   the replies to 00A0h-00AFh and the INFO request at the HMA limit
;   INFO, CDREQ and generic requests in a DOS UMB, when available
; and "FNINFO: done" at the end, or "FNINFO: no driver" where no id answers.
;
; Build: nasm -f bin -I <src/include> -o FNINFO.COM fninfo.asm

        bits 16
        org 100h

%include "rdcuapi.inc"

start:
        cld
        mov dx, s_title
        call puts
        ; the scan
        mov byte [id], RDCU_MX_FIRST
.scan:  mov ah, [id]
        xor al, al
        xor bx, bx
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
        cmp dword [es:di+RDCU_PB_SIG], 'RDCB'
        jne .next
        cmp dh, RDCU_API_MAJOR
        jne .next
        cmp byte [es:di+RDCU_PB_VERSION+1], RDCU_API_MAJOR
        jne .next
        mov [pbp], di
        mov [pbp+2], es
        mov [ansdx], dx
        pop es
        jmp .found
.next:  pop es
        inc byte [id]
        jnz .scan
        mov dx, s_none
        call puts
        mov ax, 4C01h
        int 21h

.found: mov dx, s_id
        call puts
        mov al, [id]
        call hex2
        mov dx, s_dx
        call puts
        mov ax, [ansdx]
        call hex4
        call crlf
        push ds
        lds si, [pbp]
        mov dx, s_pb
        call puts_cs
        mov ax, [si+RDCU_PB_VERSION]
        call hex4
        mov dx, s_pbsize
        call puts_cs
        mov ax, [si+RDCU_PB_SIZE]
        call dec16
        mov dx, s_pbid
        call puts_cs
        mov al, [si+RDCU_PB_ID]
        call hex2
        mov dx, s_pbst
        call puts_cs
        mov al, [si+RDCU_PB_STATE]
        call hex2
        mov dx, s_pbmouse
        call puts_cs
        mov ax, [si+RDCU_PB_MOUSE]
        call hex4
        mov dx, s_pblay
        call puts_cs
        mov ax, [si+RDCU_PB_MLAYOUT]
        call hex4
        mov dx, s_pbseg
        call puts_cs
        mov ax, [si+RDCU_PB_SEG]
        call hex4
        mov dx, s_pbrsv
        call puts_cs
        mov eax, [si+RDCU_PB_RSV]
        call hex8
        pop ds
        call crlf

        ; RDCU_FN_INFO, 108 bytes
        mov word [req+RDCU_REQ_FN], RDCU_FN_INFO
        mov dword [req+RDCU_REQ_BUFLEN], RDCU_INFO_BYTES
        call call_buf
        mov dx, s_info
        call result
        cmp ax, RDCU_E_OK
        jne .partial
        call show_info
        mov dx, s_pbafter
        call puts
        push es
        les di, [pbp]
        mov al, [es:di+RDCU_PB_STATE]
        pop es
        call hex2
        call crlf
        call wrap
        call hma
.partial:
        ; RDCU_FN_INFO, 4 bytes: the version and the state only
        mov di, buf
        mov cx, 16
        mov al, 0EEh
        rep stosb
        mov word [req+RDCU_REQ_FN], RDCU_FN_INFO
        mov dword [req+RDCU_REQ_BUFLEN], 4
        call call_buf
        mov dx, s_info4
        call result
        mov dx, s_bytes
        call puts
        mov si, buf
        mov cx, 6
.b4:    lodsb
        call hex2
        mov dl, ' '
        call putc
        loop .b4
        call crlf
        ; RDCU_FN_INFO, 0 bytes
        mov word [req+RDCU_REQ_FN], RDCU_FN_INFO
        mov dword [req+RDCU_REQ_BUFLEN], 0
        call call_buf
        mov dx, s_info0
        call result
        call crlf
        ; RDCU_FN_TBTREE, where no Thunderbolt or USB4 host interface is served
        mov word [req+RDCU_REQ_FN], 0013h
        mov dword [req+RDCU_REQ_BUFLEN], 64
        call call_buf
        mov dx, s_badfn
        call result
        call crlf
        ; RDCU_FN_CDREQ, an IOCTL input header of 26 bytes for unit 0
        mov di, buf
        mov cx, 32
        xor al, al
        rep stosb
        mov byte [buf+0], 26            ; the header's length
        mov byte [buf+1], 0             ; the unit
        mov byte [buf+2], 3             ; IOCTL input
        mov word [buf+3], 0             ; the status, to be written
        mov word [req+RDCU_REQ_FN], RDCU_FN_CDREQ
        mov dword [req+RDCU_REQ_BUFLEN], 30
        call call_buf
        mov dx, s_cd
        call result
        mov dx, s_cdst
        call puts
        mov ax, [buf+3]
        call hex4
        call crlf
        ; AL 02h
        mov ah, [id]
        mov al, 02h
        int 2Fh
        mov [ax_ret], ax
        mov dx, s_al2
        call puts
        mov ax, [ax_ret]
        call hex4
        call crlf
        call serial_view
        ; Try all the generic and reserved codes with invalid arguments.
        mov word [req+RDCU_REQ_FN], RDCU_FN_USB_OPEN
        mov dword [req+RDCU_REQ_BUFLEN], 0
.generic:
        call call_buf
        mov dx, s_code
        call puts
        mov al, [req+RDCU_REQ_FN]
        call hex2
        mov dx, s_h
        call result
        call crlf
        inc word [req+RDCU_REQ_FN]
        cmp word [req+RDCU_REQ_FN], RDCU_USB_RESERVED_LAST
        jbe .generic
        call umb
%ifdef FNINFO_HMA_EDGE
        call hma_edge
%endif
        ; The 32-byte block does not fit before the end of the HMA.
        push es
        mov ax, 0FFFFh
        mov es, ax
        mov bx, 0FFE1h
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        pop es
        mov [ax_ret], ax
        mov dx, s_usb_range
        call puts
        mov ax, [ax_ret]
        call hex4
        call crlf
        mov dx, s_done
        call puts
        mov ax, 4C00h
%ifdef FNINFO_HMA_EDGE
        mov al, [edge_status]
%endif
        int 21h

; RDCU_FN_INFO with the request block at (DS+100h):FFF0 and the buffer at (DS+110h):FFF8,
; each crossing its segment's end; their bytes reached here at DS+10FFh:0000 and
; DS+110Fh:0008, the same linear addresses, and the places a wrapping copy would
; write, DS:1000 to DS:11FF, filled with 5Ah first
WRAP_RQ         equ 10FFh
WRAP_BF         equ 110Fh
wrap:   push es
        mov di, 1000h
        mov cx, 200h
        mov al, 5Ah
        rep stosb
        mov ax, ds
        add ax, WRAP_BF
        mov es, ax
        mov di, 8
        mov cx, 112
        mov al, 0EEh
        rep stosb
        mov ax, ds
        add ax, WRAP_RQ
        mov es, ax
        xor di, di
        mov cx, RDCU_REQ_BYTES
        xor al, al
        rep stosb
        mov word [es:RDCU_REQ_FN], RDCU_FN_INFO
        mov word [es:RDCU_REQ_STATUS], 0FFFFh
        mov dword [es:RDCU_REQ_BUFLEN], RDCU_INFO_BYTES
        mov dword [es:RDCU_REQ_RETLEN], 0EEEEEEEEh
        mov word [es:RDCU_REQ_BUF], 0FFF8h
        mov ax, ds
        add ax, 110h
        mov [es:RDCU_REQ_BUF+2], ax
        mov ax, ds
        add ax, 100h
        mov es, ax
        mov bx, 0FFF0h
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        mov [ax_ret], ax
        mov dx, s_wrap
        call puts
        mov ax, [ax_ret]
        call hex4
        mov ax, ds
        add ax, WRAP_RQ
        mov es, ax
        mov dx, s_st
        call puts
        mov ax, [es:RDCU_REQ_STATUS]
        call hex4
        mov dx, s_ret
        call puts
        mov eax, [es:RDCU_REQ_RETLEN]
        call dec32
        mov ax, ds                      ; the buffer against the call before's
        add ax, WRAP_BF
        mov es, ax
        mov si, buf
        mov di, 8
        mov cx, RDCU_INFO_UPTIME
        repe cmpsb
        mov al, '0'
        jne .s
        mov si, buf+RDCU_INFO_CDDRIVES
        mov di, 8+RDCU_INFO_CDDRIVES
        mov cx, RDCU_INFO_BYTES-RDCU_INFO_CDDRIVES
        repe cmpsb
        mov al, '0'
        jne .s
        mov al, '1'
.s:     mov [same], al
        push ds
        pop es
        mov di, 1000h
        mov cx, 200h
        mov al, 5Ah
        repe scasb
        mov al, '0'
        jne .l
        mov al, '1'
.l:     mov [low], al
        pop es
        mov dx, s_same
        call puts
        mov dl, [same]
        call putc
        mov dx, s_low
        call puts
        mov dl, [low]
        call putc
        jmp crlf

; RDCU_FN_INFO with its request block and buffer in the HMA, each given by a segment below
; FFFFh whose offset carries past it (seg:FFF0, seg+2:FFF8), as a program loaded high or a
; driver's data in the HMA would give them; the HMA's free space from INT 2Fh 4A01h (DOS
; 5 and later with DOS=HIGH: BX bytes free from FFFF:DI); read back at FFFF:xxxx. "HMA:
; none" where no 256 bytes are free there
HMA_TEST_BYTES  equ RDCU_REQ_BYTES + 8 + 112
hma:    push es
%ifdef FNINFO_HMA_EDGE
        ; The guest batch gives /R only after this boot's successful allocation.
        cmp byte [80h], 3
        jb .query
        cmp word [81h], ' /'
        jne .query
        cmp byte [83h], 'R'
        jne .query
        mov ax, 0FFFFh
        mov es, ax
        mov di, [es:0FFFEh]
        mov byte [edge_status], 2
        test di, di
        jz .none
        jmp .probe
.query:
%endif
        mov ax, 4A01h
        xor bx, bx
        mov di, 0FFFFh
        int 2Fh
        cmp di, 0FFFFh
        je .none
        cmp bx, 256
        jb .none
        add di, 31                      ; the block at a paragraph from FFFF:DI on
        and di, 0FFF0h
%ifdef FNINFO_HMA_EDGE
.probe:
%endif
        mov [hoff], di
        mov ax, di                      ; segment of FFFF:DI written as seg:FFF0
        shr ax, 4                       ; (FFFF0h + DI - FFF0h) / 16 = F000h + DI / 16
        add ax, 0F000h
        mov [hseg], ax
        mov di, hma_saved
        mov cx, HMA_TEST_BYTES
        call hma_read
        mov ax, 0FFFFh
        mov es, ax
        mov di, [hoff]
        mov cx, HMA_TEST_BYTES
        mov al, 0EEh
        rep stosb
        mov di, [hoff]
        xor al, al
        mov cx, RDCU_REQ_BYTES
        rep stosb
        mov di, [hoff]
        mov word [es:di+RDCU_REQ_FN], RDCU_FN_INFO
        mov word [es:di+RDCU_REQ_STATUS], 0FFFFh
        mov dword [es:di+RDCU_REQ_BUFLEN], RDCU_INFO_BYTES
        mov dword [es:di+RDCU_REQ_RETLEN], 0EEEEEEEEh
        mov word [es:di+RDCU_REQ_BUF], 0FFF8h     ; FFFF:hoff+40 as (hseg+2):FFF8
        mov ax, [hseg]
        add ax, 2
        mov [es:di+RDCU_REQ_BUF+2], ax
        mov es, [hseg]
        mov bx, 0FFF0h
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        mov [ax_ret], ax
        mov di, hma_reply
        mov cx, HMA_TEST_BYTES
        call hma_read
        mov cx, HMA_TEST_BYTES
        call hma_restore
        push ds
        pop es
        mov dx, s_hma
        call puts
        mov ax, [hseg]
        call hex4
        mov dx, s_hma2
        call puts
        mov ax, [ax_ret]
        call hex4
        mov di, hma_reply
        mov dx, s_st
        call puts
        mov ax, [es:di+RDCU_REQ_STATUS]
        call hex4
        mov dx, s_ret
        call puts
        mov eax, [es:di+RDCU_REQ_RETLEN]
        call dec32
        mov si, buf                     ; the buffer against the call before's, the time aside
        add di, 40
        push di
        mov cx, RDCU_INFO_UPTIME
        repe cmpsb
        pop di
        mov al, '0'
        jne .s
        mov si, buf+RDCU_INFO_CDDRIVES
        add di, RDCU_INFO_CDDRIVES
        mov cx, RDCU_INFO_BYTES-RDCU_INFO_CDDRIVES
        repe cmpsb
        mov al, '0'
        jne .s
        mov al, '1'
.s:     mov [same], al
        mov dx, s_same
        call puts
        mov dl, [same]
        call putc
        call crlf
        mov word [req+RDCU_REQ_FN], RDCU_FN_USB_OPEN
.generic:
        mov di, hma_saved
        mov cx, RDCU_REQ_BYTES
        call hma_read
        mov ax, 0FFFFh
        mov es, ax
        mov bx, [hoff]
        mov dword [req+RDCU_REQ_BUFLEN], 0
        call upper_call
        mov cx, RDCU_REQ_BYTES
        call hma_restore
        mov dx, s_hma_code
        call upper_result
        inc word [req+RDCU_REQ_FN]
        cmp word [req+RDCU_REQ_FN], RDCU_USB_RESERVED_LAST
        jbe .generic
        pop es
        ret
.none:  pop es
        mov dx, s_hman
        call puts
        jmp crlf

; Preserve the reported free span across each probe. FreeDOS can use it for
; redirected output, so restore its bytes before the next DOS call.
hma_read:
        push ds
        push es
        push cs
        pop es
        mov si, [hoff]
        mov ax, 0FFFFh
        mov ds, ax
        rep movsb
        pop es
        pop ds
        ret

hma_restore:
        mov ax, 0FFFFh
        mov es, ax
        mov si, hma_saved
        mov di, [hoff]
        rep movsb
        ret

%ifdef FNINFO_HMA_EDGE
; DOS 6 holds the allocation until reboot. Return errorlevel 2 so the batch
; can pass /R on the next invocation. Keep the interior probe offset in the
; last word of the allocation between calls. Ask for the whole free span
; only if it includes the last 32 bytes.
hma_edge:
        push es
        cmp byte [edge_status], 2
        je .probe
        mov ax, 4A01h
        xor bx, bx
        mov di, 0FFFFh
        int 2Fh
        mov ax, es
        cmp ax, 0FFFFh
        jne .none
        cmp di, 0FFE0h
        ja .none
        mov dx, di
        add dx, bx
        jnc .none
        mov ax, 4A02h
        clc
        int 2Fh
        jc .none
        mov ax, es
        cmp ax, 0FFFFh
        jne .none
        cmp di, 0FFE0h
        ja .none
        mov byte [edge_status], 2
.probe:
        mov ax, 0FFFFh
        mov es, ax
        mov bx, 0FFE0h
        mov word [req+RDCU_REQ_FN], RDCU_FN_INFO
        mov dword [req+RDCU_REQ_BUFLEN], RDCU_INFO_BYTES
        call upper_call
        mov dx, s_hma_edge
        call result
        call crlf
        mov word [es:0FFE1h+RDCU_REQ_FN], RDCU_FN_INFO
        mov ax, [hoff]
        mov [es:0FFFEh], ax
        pop es
        ret
.none:  pop es
        mov dx, s_hma_edge_none
        call puts
        ret
%endif

; Allocate two paragraphs in the upper arena, then restore the DOS allocation
; settings before making any driver call. The payload stays in conventional RAM.
umb:
        mov ax, 5800h
        int 21h
        jc .none
        push ax
        mov ax, 5802h
        int 21h
        jc .drop_strategy
        push ax
        mov ax, 5803h
        mov bx, 1
        int 21h
        jc .drop_link
        mov ax, 5801h
        mov bx, 40h                     ; first fit, upper memory only
        int 21h
        jc .restore
        mov ah, 48h
        mov bx, RDCU_REQ_BYTES / 16
        int 21h
        jc .restore
        mov [umb_seg], ax
.restore:
        pop bx
        xor bh, bh
        mov ax, 5803h
        int 21h
        pop bx
        mov ax, 5801h
        int 21h
        cmp word [umb_seg], 0
        je .none
        mov dx, s_umb
        call puts
        mov ax, [umb_seg]
        call hex4
        call crlf
        mov word [req+RDCU_REQ_FN], RDCU_FN_INFO
        mov dword [req+RDCU_REQ_BUFLEN], RDCU_INFO_BYTES
        call umb_call
        mov dx, s_umb_info
        call result
        call crlf
        mov byte [buf], 26
        mov byte [buf+1], 0
        mov byte [buf+2], 3
        mov word [buf+3], 0
        mov word [req+RDCU_REQ_FN], RDCU_FN_CDREQ
        mov dword [req+RDCU_REQ_BUFLEN], 30
        call umb_call
        mov dx, s_umb_cd
        call result
        mov dx, s_cdst
        call puts
        mov ax, [buf+3]
        call hex4
        call crlf
        mov word [req+RDCU_REQ_FN], RDCU_FN_USB_OPEN
        mov dword [req+RDCU_REQ_BUFLEN], 0
.generic:
        call umb_call
        mov dx, s_umb_code
        call upper_result
        inc word [req+RDCU_REQ_FN]
        cmp word [req+RDCU_REQ_FN], RDCU_USB_RESERVED_LAST
        jbe .generic
        push es
        mov es, [umb_seg]
        mov ah, 49h
        int 21h
        pop es
        ret
.drop_link:
        pop ax
.drop_strategy:
        pop ax
.none:  mov dx, s_umb_none
        call puts
        ret

umb_call:
        push es
        mov es, [umb_seg]
        xor bx, bx
        call upper_call
        pop es
        ret

; Stage the request at ES:BX and read its reply back for result.
upper_call:
        call prepare_req
        push es
        mov si, req
        mov di, bx
        mov cx, RDCU_REQ_BYTES / 2
        rep movsw
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        mov [ax_ret], ax
        push ds
        push es
        pop ds
        push cs
        pop es
        mov si, bx
        mov di, req
        mov cx, RDCU_REQ_BYTES / 2
        rep movsw
        pop ds
        pop es
        ret

upper_result:
        call puts
        mov al, [req+RDCU_REQ_FN]
        call hex2
        mov dx, s_h
        call result
        jmp crlf

; Serial PORTS, RATE and every reserved serial number (record 0047).
serial_view:
        mov ah, [id]
        call stage_view
        mov word [req+RDCU_REQ_FN], RDCU_FN_SER_PORTS
        mov dword [req+RDCU_REQ_BUFLEN], 2 * RDCU_SERPORT_BYTES
        call call_buf
        mov dx, s_serial_ports
        call result
        call crlf
        xor eax, eax
        cmp word [ax_ret], RDCU_E_OK
        jne .rate
        cmp dword [req+RDCU_REQ_RETLEN], RDCU_SERPORT_BYTES
        jb .rate
        mov al, [buf+RDCU_SERPORT_INDEX]
.rate:  mov dword [req+RDCU_REQ_ARG0], eax
        mov word [req+RDCU_REQ_FN], RDCU_FN_SER_RATE
        mov dword [req+RDCU_REQ_BUFLEN], 0
        call prepare_req
        mov dword [req+RDCU_REQ_BUF], 0
        call call_request
        mov dx, s_serial_rate
        call result
        call crlf
        mov dword [req+RDCU_REQ_ARG0], 0
        mov word [req+RDCU_REQ_FN], RDCU_SER_RESERVED_KICK
.next:  call call_buf
        mov dx, s_code
        call puts
        mov al, [req+RDCU_REQ_FN]
        call hex2
        mov dx, s_h
        call result
        call crlf
        inc word [req+RDCU_REQ_FN]
        cmp word [req+RDCU_REQ_FN], 008Fh
        jbe .next
        mov ax, 0D400h
        xor bx, bx
        xor cx, cx
        push es
        int 2Fh
        pop es
        cmp al, 0FFh
        jne .done
        cmp bx, 3357h
        jne .done
        cmp cx, RDCU_WAPI_CX
        jne .done
        mov dx, s_d4_stage
        call puts
        mov ah, 0D4h
        call stage_view
        mov word [req+RDCU_REQ_FN], RDCU_FN_SER_PORTS
.d4:    call prepare_req
        push es
        push ds
        pop es
        mov bx, req
        mov ax, 0D401h
        int 2Fh
        pop es
        mov [ax_ret], ax
        mov dx, s_serial_d4
        call puts
        mov al, [req+RDCU_REQ_FN]
        call hex2
        mov dx, s_h
        call result
        call crlf
        inc word [req+RDCU_REQ_FN]
        cmp word [req+RDCU_REQ_FN], 008Fh
        jbe .d4
.done:  ret

stage_view:
        mov al, 04h
        xor bx, bx
        xor cx, cx
        xor dx, dx
        int 2Fh
        push dx
        push cx
        push bx
        push ax
        mov dx, s_stage
        call puts
        pop ax
        call hex4
        pop ax
        call stage_word
        pop ax
        call stage_word
        pop ax
        call stage_word
        jmp crlf

stage_word:
        push ax
        mov dl, ' '
        call putc
        pop ax
        jmp hex4

; the call with req, buf as its buffer; AX the status as returned
prepare_req:
        mov word [req+RDCU_REQ_STATUS], 0FFFFh
        mov dword [req+RDCU_REQ_RETLEN], 0EEEEEEEEh
        mov word [req+RDCU_REQ_BUF], buf
        mov [req+RDCU_REQ_BUF+2], ds
        mov dword [req+RDCU_REQ_RSV], 0
        ret

call_buf:
        call prepare_req
call_request:
        push es
        push ds
        pop es
        mov bx, req
        mov ah, [id]
        mov al, RDCU_AL_CALL
        int 2Fh
        pop es
        mov [ax_ret], ax
        ret

; the line "<DX>: AX=xxxx status=xxxx retlen=n"; AX as returned
result: call puts
        mov dx, s_ax
        call puts
        mov ax, [ax_ret]
        call hex4
        mov dx, s_st
        call puts
        mov ax, [req+RDCU_REQ_STATUS]
        call hex4
        mov dx, s_ret
        call puts
        mov eax, [req+RDCU_REQ_RETLEN]
        call dec32
        mov ax, [ax_ret]
        ret

show_info:
        call crlf
        mov dx, i_ver
        call puts
        mov ax, [buf+RDCU_INFO_VERSION]
        call hex4
        mov dx, i_state
        call puts
        mov al, [buf+RDCU_INFO_STATE]
        call hex2
        mov dx, i_first
        call puts
        mov dl, [buf+RDCU_INFO_FIRSTDRIVE]
        add dl, 'A'
        call putc
        mov dx, i_contract
        call puts
        mov eax, [buf+RDCU_INFO_CONTRACT]
        call hex8
        call crlf
        mov dx, i_opts
        call puts
        mov eax, [buf+RDCU_INFO_OPTS]
        call hex8
        mov dx, i_own
        call puts
        mov eax, [buf+RDCU_INFO_OWN]
        call hex8
        call crlf
        mov dx, i_core
        call puts
        mov si, buf+RDCU_INFO_CORECOMMIT
        call sha
        mov dx, i_class
        call puts
        mov si, buf+RDCU_INFO_CLASSCOMMIT
        call sha
        mov dx, i_build
        call puts
        mov si, buf+RDCU_INFO_BUILD
        mov cx, 32
.bs:    lodsb
        test al, al
        jz .be
        mov dl, al
        call putc
        loop .bs
.be:    mov dl, 27h
        call putc
        call crlf
        mov dx, i_hc
        call puts
        movzx eax, byte [buf+RDCU_INFO_HCSERVED]
        call dec32
        mov dx, i_left
        call puts
        movzx eax, byte [buf+RDCU_INFO_HCLEFT]
        call dec32
        mov dx, i_dev
        call puts
        movzx eax, byte [buf+RDCU_INFO_DEVICES]
        call dec32
        mov dx, i_disks
        call puts
        movzx eax, byte [buf+RDCU_INFO_DISKS]
        call dec32
        mov dx, i_units
        call puts
        movzx eax, byte [buf+RDCU_INFO_UNITS]
        call dec32
        call crlf
        mov dx, i_kbd
        call puts
        movzx eax, byte [buf+RDCU_INFO_KEYBOARDS]
        call dec32
        mov dx, i_ptr
        call puts
        movzx eax, byte [buf+RDCU_INFO_POINTERS]
        call dec32
        mov dx, i_cd
        call puts
        movzx eax, byte [buf+RDCU_INFO_CDDRIVES]
        call dec32
        call crlf
        mov dx, i_pool
        call puts
        mov eax, [buf+RDCU_INFO_POOLFREE]
        call dec32
        mov dx, i_up
        call puts
        mov eax, [buf+RDCU_INFO_UPTIME]
        call dec32
        call crlf
        ret

; 20 bytes at DS:SI as 40 hex digits, then CR LF
sha:    mov cx, 20
.l:     lodsb
        call hex2
        loop .l
        jmp crlf

; output, by INT 21h so that it may be redirected
puts:   mov ah, 09h
        int 21h
        ret
puts_cs:                                ; DS not the program's: the string at CS:DX
        push ds
        push cs
        pop ds
        mov ah, 09h
        int 21h
        pop ds
        ret
putc:   mov ah, 02h
        int 21h
        ret
crlf:   push dx
        mov dx, s_crlf
        call puts_cs
        pop dx
        ret
hex2:   push ax
        push dx
        push ax
        shr al, 4
        call .n
        pop ax
        call .n
        pop dx
        pop ax
        ret
.n:     and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        mov ah, 02h
        int 21h
        ret
hex4:   push ax
        xchg al, ah
        call hex2
        xchg al, ah
        call hex2
        pop ax
        ret
hex8:   push eax
        ror eax, 16
        call hex4
        ror eax, 16
        call hex4
        pop eax
        ret
dec16:  push eax
        movzx eax, ax
        call dec32
        pop eax
        ret
dec32:  push eax
        push ebx
        push ecx
        push edx
        mov ebx, 10
        xor cx, cx
.d:     xor edx, edx
        div ebx
        push dx
        inc cx
        test eax, eax
        jnz .d
.o:     pop dx
        add dl, '0'
        mov ah, 02h
        int 21h
        loop .o
        pop edx
        pop ecx
        pop ebx
        pop eax
        ret

s_title         db 'FNINFO: the programming interface of RDCUDOS.SYS', 13, 10, '$'
s_none          db 'FNINFO: no driver', 13, 10, '$'
s_id            db 'id=', '$'
s_dx            db ' DX=', '$'
s_d4_stage      db 'D4 ', '$'
s_stage         db 'AL 04h: ', '$'
s_serial_ports  db 'PORTS', '$'
s_serial_rate   db 'RATE', '$'
s_serial_d4     db 'D4 code 00', '$'
s_pb            db 'block: version=', '$'
s_pbsize        db ' size=', '$'
s_pbid          db ' id=', '$'
s_pbst          db ' state=', '$'
s_pbmouse       db ' mouse=+', '$'
s_pblay         db ' layout=', '$'
s_pbseg         db ' segment=', '$'
s_pbrsv         db ' reserved=', '$'
s_info          db 'INFO 108', '$'
s_info4         db 'INFO 4', '$'
s_info0         db 'INFO 0', '$'
s_badfn         db 'code 0013h', '$'
s_cd            db 'CDREQ', '$'
s_cdst          db ' header status=', '$'
s_al2           db 'AL 02h: AX=', '$'
s_bytes         db ' bytes: ', '$'
s_ax            db ': AX=', '$'
s_st            db ' status=', '$'
s_ret           db ' retlen=', '$'
s_code          db 'code 00', '$'
s_usb_range     db 'FFFF:FFE1: AX=', '$'
s_h             db 'h', '$'
s_umb           db 'UMB at ', '$'
s_umb_none      db 'UMB: none', 13, 10, '$'
s_umb_info      db 'UMB INFO', '$'
s_umb_cd        db 'UMB CDREQ', '$'
s_umb_code      db 'UMB 00', '$'
s_hma_code      db 'HMA 00', '$'
%ifdef FNINFO_HMA_EDGE
s_hma_edge      db 'FFFF:FFE0', '$'
s_hma_edge_none db 'HMA edge: unavailable', 13, 10, '$'
edge_status     db 0
%endif
umb_seg         dw 0
s_done          db 'FNINFO: done', 13, 10, '$'
s_pbafter       db 'block state after the call=', '$'
s_wrap          db 'WRAP: AX=', '$'
s_hma           db 'HMA: at ', '$'
s_hma2          db ':FFF0 AX=', '$'
s_hman          db 'HMA: none', '$'
s_same          db ' same=', '$'
s_low           db ' low=', '$'
s_crlf          db 13, 10, '$'
i_ver           db 'version=', '$'
i_state         db ' state=', '$'
i_first         db ' first drive=', '$'
i_contract      db ' contract=', '$'
i_opts          db 'opts=', '$'
i_own           db ' own=', '$'
i_core          db 'core commit=', '$'
i_class         db 'class commit=', '$'
i_build         db 'build=', 27h, '$'
i_hc            db 'controllers served=', '$'
i_left          db ' left=', '$'
i_dev           db ' devices=', '$'
i_disks         db ' disks=', '$'
i_units         db ' units=', '$'
i_kbd           db 'keyboards=', '$'
i_ptr           db ' pointers=', '$'
i_cd            db ' CD drives=', '$'
i_pool          db 'pool free=', '$'
i_up            db ' uptime ms=', '$'

id              db 0
same            db 0
hseg            dw 0
hoff            dw 0
hma_saved       times HMA_TEST_BYTES db 0
hma_reply       times HMA_TEST_BYTES db 0
low             db 0
ansdx           dw 0
ax_ret          dw 0
pbp             dd 0
req             times RDCU_REQ_BYTES db 0
buf             times 256 db 0
