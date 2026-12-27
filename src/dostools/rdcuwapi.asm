; rdcuwapi.asm - RDCUWAPI.COM: WINUSB's programming interface on INT 2Fh D4h, answered
; for programs written for WINUSB by passing their calls to RDCUDOS.SYS (design record
; 0007, section 5, option (b), and section 14; roadmap question 117).
;
; Written new in rdc-usb-dos; no line of WINUSB's code is in it. WINUSB 1.2 (commit
; 931b07fed072d1234be0c9c70c0760d43a746722) is read for the layouts only: struct wincb,
; struct wininfo, struct winapireq and the codes of its inc/winapi.h, and the answer of
; its dos/winstor.asm, int2f, to AL 00h.
;
; Loaded by choice, after the driver: it refuses to load where anything answers INT 2Fh
; D4h (WINUSB itself, D12, or this program already), and where no RDCUDOS.SYS answers
; its own interface (the scan of record 0007, section 3.1). The driver's own D4h answer,
; its sound bridge's block (record 0035, section 14.7), is not a refusal: a block with
; WINUSB's magic and the driver's segment at offset 34 becomes this program's shadow and
; its own 2,048 bytes are not kept. Resident, it answers D4h:
;   AL 00h  AL FFh, BX 3357h and ES:DI a shadow of WINUSB's control block (2,048 bytes,
;           its units, first drive and counts refreshed from RDCU_FN_UNITS), as WINUSB
;           answers; and CX RDCU_WAPI_CX, by which this repository's tools tell this
;           program from WINUSB (question 704)
;   AL 01h  ES:BX WINUSB's request block, passed to the driver's call: the block is the
;           same and so are the codes (record 0007, question 114), but for WINF_INFO,
;           answered as struct wininfo from RDCU_FN_INFO (question 706), WINF_UNITS's
;           retlen, the units' bytes alone (question 707), WINF_SETOPT 4, the log's
;           level, in WINUSB's numbers (question 708), and the statuses WINUSB has not
;           (question 705); AX the status
;   other   AX FFFFh, nothing done: function 03h too, so that WINUSB's own Windows mouse
;           driver, which reads the control block's mailbox, finds no mouse (question 709)
; Any other id goes down the chain. A call made while one runs (from an interrupt handler)
; answers WINE_BUSY with nothing done; each call runs on this program's own stack.
;
; Assembled by NASM to a .COM (scripts/build.ps1, build.sh); its host test is
; tests/dos-host/wapitest.py. 8086 instructions only, so that the test's interpreter
; runs every one of them.

        bits 16
        cpu 8086
        org 100h

%include "rdcuapi.inc"

; WINUSB's ids and its control block (its inc/winapi.h 8-16 and 161-213)
WIN_MPLEX_USB   equ 0D4h
WIN_ANSWER_BX   equ 3357h
WIN_MAGIC_LO    equ 3357h               ; WIN_MAGIC 42433357h
WIN_MAGIC_HI    equ 4243h
WIN_VERSION     equ 0120h
WIN_CB_BYTES    equ 2048
WIN_MAXUNITS    equ 24
CB_MAGIC        equ 0
CB_VERSION      equ 4
CB_SIZE         equ 6
CB_FLAGS        equ 12
CB_NUNITS       equ 16
CB_FIRSTDRIVE   equ 17
CB_NFIXED       equ 18
CB_NSLOTS       equ 19
CB_DRVSEG       equ 34
CB_MPLEX        equ 36
CB_HCIRQ        equ 344
CB_UNITS        equ 448
CBF_DOSCORE     equ 0002h
CBF_USB         equ 0008h
; struct wininfo (its winapi.h 523-537), 56 bytes, and WINUSB's core flags (core/core.h)
WI_VERSION      equ 0
WI_MODE         equ 2
WI_FLAGS        equ 4
WI_NDISKS       equ 8
WI_NUNITS       equ 9
WI_FIRSTDRIVE   equ 10
WI_NHC          equ 11
WI_NUSBDEV      equ 12
WI_NCD          equ 13
WI_POOLFREE     equ 16
WI_UPTIME       equ 20
WI_BUILD        equ 24
WI_BYTES        equ 56
WI_MODE_DOS     equ 1
CF_USB          equ 0001h
CF_STARTED      equ 0004h
WIN_LEVEL_TOP   equ 3                   ; WINUSB's levels 0 to 2, and 3 for the core's trace
STACK_BYTES     equ 1024

start:  jmp init

; ---- resident

old2f           dd 0                    ; INT 2Fh as it was
rid             db 0                    ; the driver's multiplex id
busy            db 0                    ; a call runs
c_sp            dw 0                    ; the caller's stack
c_ss            dw 0
c_req           dw 0, 0                 ; the caller's request block, offset and segment
c_st            dw 0                    ; the status the caller gets in AX
shp             dw shadow, 0            ; the shadow: its own, or the driver's block
wwin            db 0                    ; Windows runs (1605h to 1606h): 1 enhanced mode, 2 standard

int2f:
        cmp ah, WIN_MPLEX_USB
        je .ours
        cmp ax, 1605h
        je .wstart
        cmp ax, 1606h
        jne .chain
        mov byte [cs:wwin], 0
.chain: jmp far [cs:old2f]
.wstart:
        push dx                         ; DX bit 0: standard mode
        pushf
        call far [cs:old2f]
        pop dx
        test cx, cx                     ; refused: Windows does not start
        jnz .wret
        mov byte [cs:wwin], 1
        push dx
        and dx, 1                       ; standard mode
        pop dx
        jz .wret
        mov byte [cs:wwin], 2
.wret:  iret
.ours:  cmp al, RDCU_AL_CHECK
        je .check
        cmp al, RDCU_AL_CALL
        je .call
        mov ax, 0FFFFh                  ; any other function: nothing done
        iret

        ; with WINAUDIO/AUDIOWIN loaded, no answer for Windows' own machine: its
        ; WINSOUND.DRV takes it for a driver it plays through, and lists devices that
        ; never come. A DOS box is answered, and so is all of Windows without it.
.check: cmp byte [cs:wwin], 0
        je .say
        cmp byte [cs:wwin], 2           ; standard mode: who asks cannot be told
        je .audio
        push ax
        push bx
        mov ax, 1683h                   ; the virtual machine now running
        xor bx, bx
        int 2Fh
        cmp bx, 1                       ; the System VM
        pop bx
        pop ax
        jne .say
.audio: push ax
        push bx
        push cx
        push dx
        push di
        push es
        mov ax, 0D500h                  ; WINAUDIO/AUDIOWIN's own answer: is it loaded
        xor bx, bx
        int 2Fh
        cmp al, 0FFh
        jne .noaud
        cmp bx, WIN_ANSWER_BX
.noaud: pop es
        pop di
        pop dx
        pop cx
        pop bx
        pop ax
        je .chain
.say:   cmp byte [cs:busy], 0
        jne .ck1                        ; within a call: the shadow as it is
        mov byte [cs:busy], 1
        mov [cs:c_sp], sp
        mov [cs:c_ss], ss
        push cs
        pop ss                          ; the next instruction runs before any interrupt
        mov sp, stack_top
        push ax
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
        call refresh
        pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        mov ss, [cs:c_ss]
        mov sp, [cs:c_sp]
        mov byte [cs:busy], 0
.ck1:   mov al, 0FFh
        mov bx, WIN_ANSWER_BX
        mov cx, RDCU_WAPI_CX
        les di, [cs:shp]
        iret

.call:  cmp byte [cs:busy], 0
        je .c0
        push bx                         ; within a call: on the caller's stack, a few words
        push es
        mov ax, es
        call norm
        mov es, ax
        call generic_badfn
        jc .busy_reply
        mov ax, RDCU_E_BUSY
        mov [es:bx+RDCU_REQ_STATUS], ax
.busy_reply:
        pop es
        pop bx
        iret
.c0:    mov byte [cs:busy], 1
        mov [cs:c_sp], sp
        mov [cs:c_ss], ss
        push cs
        pop ss
        mov sp, stack_top
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
        mov ax, es
        call norm                       ; the block's address, so that no access wraps
        mov [cs:c_req], bx
        mov [cs:c_req+2], ax
        call api
        pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        mov ss, [cs:c_ss]
        mov sp, [cs:c_sp]
        mov ax, [cs:c_st]
        mov byte [cs:busy], 0
        iret

; the call: DS this program's on return from each part
api:    push cs
        pop ds
        cld
        les bx, [c_req]
        call generic_badfn
        jc .refused
        mov ax, [es:bx+RDCU_REQ_FN]
        cmp ax, RDCU_FN_INFO
        jne .a1
        call info
        jmp .done
.a1:    cmp ax, RDCU_FN_SETOPT
        jne .pass
        cmp word [es:bx+RDCU_REQ_ARG0], 4
        jne .pass
        cmp word [es:bx+RDCU_REQ_ARG0+2], 0
        jne .pass
        call level
        jmp .done
.pass:  call hide                       ; the caller's block, without what the driver wants 0
        call drv
        push cs
        pop ds
        les bx, [c_req]
        call unhide
        cmp word [es:bx+RDCU_REQ_FN], RDCU_FN_UNITS
        jne .done
        mov word [es:bx+RDCU_REQ_RETLEN+2], 0   ; the first drive is in WINUSB's wininfo, not here
.done:  call status
        les bx, [c_req]
        mov ax, [es:bx+RDCU_REQ_FN]
        cmp ax, RDCU_FN_RAWREAD         ; the transfers: no call more than the caller's
        je .x
        cmp ax, RDCU_FN_CDREQ
        je .x
        call refresh
.x:     ret
.refused:
        mov [c_st], ax
        ret

; D4h excludes the native serial view and generic transfer ranges.
; CF set on refusal, with the reply already in the request and AX.
generic_badfn:
        mov ax, [es:bx+RDCU_REQ_FN]
        cmp ax, 0070h
        jb .pass
        cmp ax, 008Fh
        jbe .badfn
        cmp ax, RDCU_FN_USB_OPEN
        jb .pass
        cmp ax, RDCU_USB_RESERVED_LAST
        ja .pass
.badfn: mov ax, RDCU_E_BADFN             ; WINE_BADFN
        mov [es:bx+RDCU_REQ_STATUS], ax
        mov word [es:bx+RDCU_REQ_RETLEN], 0
        mov word [es:bx+RDCU_REQ_RETLEN+2], 0
        stc
        ret
.pass:  clc
        ret

; the driver's call with ES:BX a request block, normalised: the status in AX put into
; the block, since the driver answers RDCU_E_BUSY in AX alone with the block untouched
; (rdcucall.inc), and then retlen 0
drv:    push es
        push bx
        mov ah, [cs:rid]
        mov al, RDCU_AL_CALL
        int 2Fh
        pop bx
        pop es
        mov [es:bx+RDCU_REQ_STATUS], ax
        cmp ax, RDCU_E_BUSY
        jne .r
        mov word [es:bx+RDCU_REQ_RETLEN], 0
        mov word [es:bx+RDCU_REQ_RETLEN+2], 0
.r:     ret

; AX:BX made AX':BX' with the same linear address and the offset below 16, or, in the
; HMA (the segment and the offset's paragraphs past FFFFh), AX' FFFFh and BX' the linear
; address less FFFF0h, as the driver's fnorm (rdcucall.inc) does with AX:SI; every other
; register kept
norm:   push cx
        push dx
        mov dx, bx
        mov cl, 4
        shr dx, cl
        add dx, ax
        jc .hma
        mov ax, dx
        and bx, 0Fh
        pop dx
        pop cx
        ret
.hma:   shl dx, cl                      ; the paragraphs past 10000h, at most 0FFEh, in bytes
        and bx, 0Fh
        add bx, dx
        add bx, 10h
        mov ax, 0FFFFh
        pop dx
        pop cx
        ret

; WINUSB leaves an argument its function does not take as it finds it; the driver
; wants every such one and rsv 0 (its interface's rule): put aside for the call and
; given back after it, so that the caller's block is as it was. A function not in the
; table (the driver's BADFN, or one that checks its own) is passed untouched
masks:  db RDCU_FN_USBTREE, 0, RDCU_FN_USBDESC, 1, RDCU_FN_USBEJECT, 1, RDCU_FN_TBTREE, 0
        db RDCU_FN_HCS, 0, RDCU_FN_INPUT, 0, RDCU_FN_DISKS, 0, RDCU_FN_UNITS, 0
        db RDCU_FN_CDREQ, 0, RDCU_FN_BIOSMAP, 0, RDCU_FN_LOG, 0, RDCU_FN_SETOPT, 3
        db RDCU_FN_FLUSH, 0, RDCU_FN_AUD_DEVS, 0, RDCU_FN_AUD_VOLS, 1, RDCU_FN_AUD_MIDI, 3
        db RDCU_FN_AUD_MIDIIN, 3, RDCU_FN_CAM_DEVS, 0, RDCU_FN_CAM_MODES, 1
        db RDCU_FN_CAM_START, 3, RDCU_FN_CAM_STOP, 1, RDCU_FN_CAM_FRAME, 3
        db RDCU_FN_RAWREAD, 7, RDCU_FN_LOGX, 7, RDCU_FN_AUD_OPEN, 7, RDCU_FN_AUD_CTL, 7
        db RDCU_FN_AUD_MIX, 7
        db 0FFh

%macro putaway 3                           ; the request's dword, its place in saved, its bit
        mov ax, [es:bx+%1]
        mov [saved+%2], ax
        mov ax, [es:bx+%1+2]
        mov [saved+%2+2], ax
        mov dh, dl
        and dh, %3
        jnz %%read
        mov word [es:bx+%1], 0
        mov word [es:bx+%1+2], 0
%%read:
%endmacro

%macro putback 2
        mov ax, [saved+%2]
        mov [es:bx+%1], ax
        mov ax, [saved+%2+2]
        mov [es:bx+%1+2], ax
%endmacro

hide:   mov ax, [es:bx+RDCU_REQ_FN]
        mov dl, 0Fh
        or ah, ah
        jnz .put
        mov si, masks
.find:  cmp byte [si], 0FFh
        je .put
        cmp [si], al
        je .found
        inc si
        inc si
        jmp .find
.found: mov dl, [si+1]
.put:   putaway RDCU_REQ_ARG0, 0, 1
        putaway RDCU_REQ_ARG1, 4, 2
        putaway RDCU_REQ_ARG2, 8, 4
        putaway RDCU_REQ_RSV, 12, 8
        ret

unhide: putback RDCU_REQ_ARG0, 0
        putback RDCU_REQ_ARG1, 4
        putback RDCU_REQ_ARG2, 8
        putback RDCU_REQ_RSV, 12
        ret

; the driver's call with this program's own block
own:    push cs
        pop es
        mov bx, rq
        call drv
        push cs
        pop ds
        ret

rq_clear:
        push cs
        pop es
        mov di, rq
        xor ax, ax
        mov cx, RDCU_REQ_BYTES / 2
        rep stosw
        ret

; the status in the caller's block where WINUSB has not its value (question 705):
; RDCU_E_AWAY as WINE_NOCORE, a bad argument of the log, option and sound calls
; (0030h to 005Fh) as the WINE_BADFN they answered before, any later one as
; WINE_IO; kept for AX
status: les bx, [c_req]
        mov ax, [es:bx+RDCU_REQ_STATUS]
        cmp ax, RDCU_E_BADARG
        je .badarg
        cmp ax, RDCU_E_AWAY
        jb .s1
        je .away
.io:    mov ax, RDCU_E_IO
        jmp .s0
.badarg:
        cmp word [es:bx+RDCU_REQ_FN], 0030h
        jb .io
        cmp word [es:bx+RDCU_REQ_FN], 005Fh
        ja .io
        mov ax, RDCU_E_BADFN
        jmp .s0
.away:  mov ax, RDCU_E_NOCORE
.s0:    mov [es:bx+RDCU_REQ_STATUS], ax
.s1:    mov [c_st], ax
        ret

; WINF_INFO from RDCU_FN_INFO (question 706): struct wininfo, WINE_SMALL where the
; caller's buffer is shorter, as WINUSB's core_api answers
info:   mov di, ib
        push cs
        pop es
        xor ax, ax
        mov cx, RDCU_INFO_BYTES / 2
        rep stosw                       ; a field an earlier driver does not write stays 0
        call rq_clear
        mov word [rq+RDCU_REQ_FN], RDCU_FN_INFO
        mov word [rq+RDCU_REQ_BUFLEN], RDCU_INFO_BYTES
        mov word [rq+RDCU_REQ_BUF], ib
        mov [rq+RDCU_REQ_BUF+2], cs
        call own
        les bx, [c_req]
        xor ax, ax
        mov [es:bx+RDCU_REQ_RETLEN], ax
        mov [es:bx+RDCU_REQ_RETLEN+2], ax
        mov ax, [rq+RDCU_REQ_STATUS]
        cmp ax, RDCU_E_OK
        jne .put
        mov ax, RDCU_E_SMALL
        cmp word [es:bx+RDCU_REQ_BUFLEN+2], 0
        jne .room
        cmp word [es:bx+RDCU_REQ_BUFLEN], WI_BYTES
        jb .put
.room:  mov di, [es:bx+RDCU_REQ_BUF]
        mov dx, [es:bx+RDCU_REQ_BUF+2]
        mov cx, di
        or cx, dx
        jz .put                         ; no buffer
        mov ax, dx
        mov bx, di
        call norm                       ; so that the 56 bytes do not wrap
        mov es, ax
        mov di, bx
        push di
        xor ax, ax
        mov cx, WI_BYTES / 2
        rep stosw
        pop di
        mov word [es:di+WI_VERSION], WIN_VERSION
        mov word [es:di+WI_MODE], WI_MODE_DOS
        mov word [es:di+WI_FLAGS], CF_USB | CF_STARTED
        mov al, [ib+RDCU_INFO_DISKS]
        mov [es:di+WI_NDISKS], al
        mov al, [ib+RDCU_INFO_UNITS]
        mov [es:di+WI_NUNITS], al
        mov al, [ib+RDCU_INFO_FIRSTDRIVE]
        mov [es:di+WI_FIRSTDRIVE], al
        mov al, [ib+RDCU_INFO_HCSERVED]
        mov [es:di+WI_NHC], al
        mov al, [ib+RDCU_INFO_DEVICES]
        mov [es:di+WI_NUSBDEV], al
        mov al, [ib+RDCU_INFO_CDDRIVES]
        mov [es:di+WI_NCD], al
        mov ax, [ib+RDCU_INFO_POOLFREE]
        mov [es:di+WI_POOLFREE], ax
        mov ax, [ib+RDCU_INFO_POOLFREE+2]
        mov [es:di+WI_POOLFREE+2], ax
        mov ax, [ib+RDCU_INFO_UPTIME]
        mov [es:di+WI_UPTIME], ax
        mov ax, [ib+RDCU_INFO_UPTIME+2]
        mov [es:di+WI_UPTIME+2], ax
        mov si, ib+RDCU_INFO_BUILD
        add di, WI_BUILD
        mov cx, 31
        rep movsb                       ; the driver's build string, zero-ended in 32 bytes
        les bx, [c_req]
        mov word [es:bx+RDCU_REQ_RETLEN], WI_BYTES
        xor ax, ax
.put:   les bx, [c_req]
        mov [es:bx+RDCU_REQ_STATUS], ax
        ret

; WINF_SETOPT 4 (question 708): WINUSB's level n is the core's n + 1 (1 errors, 2 the
; default, 3 debug, 4 trace), any above 3 the core's 4; FFFFFFFFh only asks; retlen the
; level in force in WINUSB's numbers
level:  push ds
        push es
        pop ds
        mov si, bx
        push cs
        pop es
        mov di, rq
        mov cx, RDCU_REQ_BYTES / 2
        rep movsw
        pop ds
        xor ax, ax
        mov [rq+RDCU_REQ_ARG2], ax
        mov [rq+RDCU_REQ_ARG2+2], ax
        mov [rq+RDCU_REQ_RSV], ax
        mov [rq+RDCU_REQ_RSV+2], ax
        mov ax, [rq+RDCU_REQ_ARG1]
        mov dx, [rq+RDCU_REQ_ARG1+2]
        mov cx, ax
        and cx, dx
        cmp cx, 0FFFFh
        je .ask
        or dx, dx
        jnz .top
        cmp ax, WIN_LEVEL_TOP
        jae .top
        inc ax
        jmp .set
.top:   mov ax, WIN_LEVEL_TOP + 1
        xor dx, dx
.set:   mov [rq+RDCU_REQ_ARG1], ax
        mov [rq+RDCU_REQ_ARG1+2], dx
.ask:   mov word [rq+RDCU_REQ_RSV], 0
        mov word [rq+RDCU_REQ_RSV+2], 0
        call own
        les bx, [c_req]
        mov ax, [rq+RDCU_REQ_STATUS]
        mov [es:bx+RDCU_REQ_STATUS], ax
        xor dx, dx
        mov cx, dx
        cmp ax, RDCU_E_OK
        jne .r
        mov cx, [rq+RDCU_REQ_RETLEN]
        mov dx, [rq+RDCU_REQ_RETLEN+2]
        mov ax, cx
        or ax, dx
        jz .r
        sub cx, 1
        sbb dx, 0
.r:     mov [es:bx+RDCU_REQ_RETLEN], cx
        mov [es:bx+RDCU_REQ_RETLEN+2], dx
        ret

; the shadow's units from RDCU_FN_UNITS (question 710): their count, the first drive, the
; fixed and the slots; no unit where the call fails
refresh:
        push cs
        pop ds
        cld                             ; the caller's DF: INT keeps it, IRET gives it back
        call rq_clear
        mov word [rq+RDCU_REQ_FN], RDCU_FN_UNITS
        mov word [rq+RDCU_REQ_BUFLEN], WIN_MAXUNITS * RDCU_UNIT_BYTES
        mov ax, [shp]
        add ax, CB_UNITS
        mov [rq+RDCU_REQ_BUF], ax
        mov ax, [shp+2]
        mov [rq+RDCU_REQ_BUF+2], ax
        call own
        push cs
        pop ds
        les di, [shp]
        xor ax, ax
        cmp word [rq+RDCU_REQ_STATUS], RDCU_E_OK
        jne .set
        mov al, [rq+RDCU_REQ_RETLEN+2]
        mov [es:di+CB_FIRSTDRIVE], al
        mov ax, [rq+RDCU_REQ_RETLEN]
        mov cl, 6                       ; RDCU_UNIT_BYTES, 64
        shr ax, cl
        cmp ax, WIN_MAXUNITS
        jbe .set
        mov ax, WIN_MAXUNITS
.set:   mov [es:di+CB_NUNITS], al
        xor dx, dx                      ; DL the fixed, DH the slots
        mov cx, ax
        mov si, di
        add si, CB_UNITS
        jcxz .end
.u:     mov al, [es:si+RDCU_UNIT_TYPE]
        cmp al, RDCU_UT_FIXED
        jne .u1
        inc dl
        jmp .u2
.u1:    cmp al, RDCU_UT_SLOT
        jne .u2
        inc dh
.u2:    add si, RDCU_UNIT_BYTES
        loop .u
.end:   mov [es:di+CB_NFIXED], dl
        mov [es:di+CB_NSLOTS], dh
        ret

saved           times 16 db 0                   ; hide's
rq              times RDCU_REQ_BYTES db 0       ; this program's own request block
ib              times RDCU_INFO_BYTES db 0      ; RDCU_FN_INFO's answer
stack           times STACK_BYTES db 0
stack_top:
                align 16
shadow          times WIN_CB_BYTES db 0         ; WINUSB's control block, its layout; last, so
res_end:                                        ; that a reused block leaves it out

; ---- transient: the checks, the shadow's header, the hook, and the program kept

init:   push cs
        pop ds
        mov ax, WIN_MPLEX_USB << 8
        xor bx, bx
        xor cx, cx
        int 2Fh
        or al, al
        jz .free
        mov dx, m_taken
        mov al, 1
        cmp bx, WIN_ANSWER_BX
        jne .quit
        cmp cx, RDCU_WAPI_CX
        jne .theirs
        mov dx, m_again
        mov al, 3
        jmp .quit
.theirs: mov [d4blk], di                ; the driver's block, if the scan finds the driver
        mov [d4blk+2], es

.free:  mov byte [tid], RDCU_MX_FIRST
.scan:  push ds
        mov ah, [tid]
        xor al, al
        xor bx, bx
        xor cx, cx
        xor dx, dx
        int 2Fh
        pop ds
        cmp al, 0FFh
        jne .next
        cmp bx, RDCU_MX_BX
        jne .next
        cmp cx, RDCU_MX_CX
        jne .next
        cmp dh, RDCU_API_MAJOR
        jne .next
        cmp word [es:di+RDCU_PB_SIG], 4452h     ; the signature R D C B
        jne .next
        cmp word [es:di+RDCU_PB_SIG+2], 4243h
        jne .next
        cmp byte [es:di+RDCU_PB_VERSION+1], RDCU_API_MAJOR
        je .found
.next:  inc byte [tid]
        jnz .scan
        mov dx, m_nodrv
        mov al, 2
        jmp .quit

.found: mov al, [tid]
        mov [rid], al
        mov ax, [es:di+RDCU_PB_SEG]
        mov [shp+2], cs
        cmp word [d4blk+2], 0
        je .own
        les di, [d4blk]                 ; another D4h answer: only the driver's block is taken
        cmp word [es:di+CB_MAGIC], WIN_MAGIC_LO
        jne .taken
        cmp word [es:di+CB_MAGIC+2], WIN_MAGIC_HI
        jne .taken
        cmp [es:di+CB_DRVSEG], ax
        jne .taken
        mov [shp], di
        mov [shp+2], es
        mov byte [reuse], 1
.own:   les di, [shp]
        mov [es:di+CB_DRVSEG], ax
        mov word [es:di+CB_MAGIC], WIN_MAGIC_LO
        mov word [es:di+CB_MAGIC+2], WIN_MAGIC_HI
        mov word [es:di+CB_VERSION], WIN_VERSION
        mov word [es:di+CB_SIZE], WIN_CB_BYTES
        mov word [es:di+CB_FLAGS], CBF_DOSCORE | CBF_USB
        mov word [es:di+CB_MPLEX], WIN_MPLEX_USB
        add di, CB_HCIRQ
        mov al, 0FFh                    ; no controller is WINUSB's (record 0008 reads hcbdf)
        mov cx, 8
        cld
        rep stosb
        call refresh
        mov ax, 352Fh
        int 21h
        mov [old2f], bx
        mov [old2f+2], es
        mov ax, 252Fh
        mov dx, int2f
        int 21h
        mov es, [2Ch]                   ; the environment, not kept
        mov ah, 49h
        int 21h
        mov word [2Ch], 0
        mov dx, m_loaded
        mov ah, 09h
        int 21h
        mov dx, (res_end - $$ + 100h + 15) >> 4
        cmp byte [reuse], 0
        je .keep
        mov dx, (shadow - $$ + 100h + 15) >> 4
.keep:  mov ax, 3100h
        int 21h

.taken: mov dx, m_taken
        mov al, 1

.quit:  push ax
        mov ah, 09h
        int 21h
        pop ax
        mov ah, 4Ch
        int 21h

tid             db 0
d4blk           dw 0, 0                 ; another program's D4h answer, ES:DI
reuse           db 0
; the program's words: drafts, the maintainers' to approve
m_loaded        db "RDCUWAPI: WINUSB's programming interface answered for RDCUDOS.SYS.", 13, 10, '$'
m_taken         db "RDCUWAPI: WINUSB or another program answers INT 2Fh D4h; not loaded.", 13, 10, '$'
m_again         db "RDCUWAPI: already loaded.", 13, 10, '$'
m_nodrv         db "RDCUWAPI: RDCUDOS.SYS does not answer; not loaded.", 13, 10, '$'
