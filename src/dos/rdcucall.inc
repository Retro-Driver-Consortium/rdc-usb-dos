; rdcucall.inc - RDCUDOS.SYS: the call of the driver's interface on INT 2Fh (AL 01h)
; and the public block of its installation answer (design record 0007, sections
; 3.2, 3.3 and 3.5; roadmap questions 113, 114 and 118; design record 0011, section
; 15, step 2).
;
; Written new in rdc-usb-dos; not from WINUSB, whose call (winstor.asm 907-935)
; hands the caller's block to its core by callcore directly and is not carried: here
; the call runs in the image's worker, as a device request does. New assembly (D43),
; recorded in record 0007, section 7. Included by rdcures.inc after rdcumx.inc, in
; the resident part. The names and values are src/include/rdcuapi.inc's.
;
;   pb           the public block the installation answer's ES:DI points at: the
;                signature RDCB, the interface's version, the header's size, the
;                multiplex id, the driver's state, the mouse block's offset and
;                layout, the driver's segment
;   pb_sync      the block's id, segment and state brought up to date, at every
;                installation check and every call: the state 1 while Windows has
;                the controllers (rdcuwin.inc, ho_on), 2 while the driver stands
;                aside (v86_st), else the image's own, 0 or 3, as it last kept it
;   rdcu_api     AL 01h, ES:BX the caller's request block (struct rdcu_apireq, 32
;                bytes; its address and its buffer's normalised by fnorm, so that no
;                copy wraps at a segment's end): copied into api_blk, run to its end by rdcu_req_run with
;                the request kind RDCU_TA_API (the image answers it in its worker,
;                rdcuapid.c and src/common/rdcuapi.c), copied back; the status in
;                the block and in AX, every other register kept. Refused with
;                RDCU_E_BUSY, the block untouched, while another call is in the
;                slot or the image is inside a device request or an INT 13h
;                transfer (record 0002, section 5). While the gate is closed or the
;                driver stands aside (rdcuwin.inc, rdcu_gate), RDCU_FN_INFO is
;                answered from api_kept and any other function RDCU_E_AWAY; with no
;                image, RDCU_E_NOCORE
;   api_req      the request block the image reads (rdcutest.h, struct rdcu_req),
;                and directly after it api_kept, RDCU_FN_INFO's answer as the image
;                keeps it after each pass of its worker (rdcuapid.c, struct
;                rdcu_apish); its linear address is the init entry's p_api_lin
;
; Nothing here calls DOS. rdcu_api waits as rdcu_req_run waits, with interrupts
; enabled between the image's calls; a caller does not call it from an interrupt
; handler (record 0007, section 3.3). For 0.9, CLOSE, CANCEL and POLL
; have a bounded entry that uses one image call (record 0045, section 5.3).

RDCU_TA_API     equ 7                   ; rdcutest.h
RDCU_TA_API_BOUNDED equ 17
RDCU_TA_API_STOP equ 18
%if RDCU_API_V09
RDCU_TA_API_LARGE equ 19
RDCU_TR_API_HELD equ 256
%endif

                align 4
pb:             db 'RDCB'
                dw RDCU_API_VERSION
                dw RDCU_PB_BYTES
pb_id           db 0
pb_st           db 0
                dw mq_flags - pb        ; the mouse block (rdcures.inc), after this block
                dw RDCU_MB_LAYOUT
pb_seg          dw 0
                dd 0
                times RDCU_PB_BYTES - ($ - pb) db 0     ; refused by NASM unless the block is
                times ($ - pb) - RDCU_PB_BYTES db 0     ; RDCU_PB_BYTES long

                align 4
%macro api_offset 2
                times (%1 - api_req) - (%2) db 0
                times (%2) - (%1 - api_req) db 0
%endmacro

api_req         dd 0, 0                 ; +0 the state (rdcutest.h, RDCU_RQ_), +4 api_blk, linear
api_kept        times RDCU_INFO_BYTES db 0
api_blk         times RDCU_REQ_BYTES db 0
api_ptr         dd 0                    ; the caller's block, segment:offset
api_shell_lo    dd 0                    ; INIT's resident linear range, exclusive end
api_shell_hi    dd 0
lol_ptr         dd 0                    ; DOS List of Lists (INT 21h function 52h), saved at INIT
aud_umb         dd 0                    ; successor of the conventional arena when linked
aud_ems         dd 0                    ; linear EMS page frame, zero if absent
wcb_lin         dd 0                    ; the sound bridge's block, linear (rdcuwcb.inc)
wcb_st          db 0, 0, 0, 0           ; 0 none, 1 answering, 2 withdrawn, 3 not given
api_xms_lo      dd 0                    ; INIT's locked XMS allocation, exclusive end
api_xms_hi      dd 0
                api_offset aud_umb, 24 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset aud_ems, 28 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset wcb_lin, 32 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset wcb_st, 36 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset api_xms_lo, 40 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset api_xms_hi, 44 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset api_kept, 8
                api_offset api_blk, 8 + RDCU_INFO_BYTES
                api_offset api_ptr, 8 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset api_shell_lo, 12 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset api_shell_hi, 16 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
                api_offset lol_ptr, 20 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
%if RDCU_API_V09
stage_seg       dw 0                    ; published only after INIT reserves the block
                api_offset stage_seg, 48 + RDCU_INFO_BYTES + RDCU_REQ_BYTES
%endif
res_end         dw irq_part             ; INIT's resident end, selected by rdcu_params
api_busy        db 0

; Called by INIT after the resident size, including the optional IRQ part, is known.
api_bounds:
        mov eax, [drv_lin]
        mov [api_shell_lo], eax
        movzx edx, word [res_end]
        add eax, edx
        mov [api_shell_hi], eax
        ; The XMS allocation covers the image and its tables and pool.
        mov eax, [emb_phys]
        mov [api_xms_lo], eax
        movzx edx, word [emb_kb]
        shl edx, 10
        add eax, edx
        jnc .xms_end
        mov eax, -1                    ; saturate the exclusive end at the 32-bit limit
.xms_end:
        mov [api_xms_hi], eax
%if RDCU_API_V09
        mov [ptr_image_hi], eax
        mov eax, [api_xms_lo]
        mov [ptr_image_lo], eax
        mov eax, [drv_lin]
        add eax, ptr_res
        mov [ptr_lin], eax
%endif
        ret

pb_sync:
        push ax
        mov al, [cs:mx_id]
        mov [cs:pb_id], al
        mov [cs:pb_seg], cs
        mov al, RDCU_ST_WINDOWS
        cmp byte [cs:ho_on], 0
        jne .s
        mov al, RDCU_ST_ASIDE
        cmp byte [cs:v86_st], 2
        je .s
        mov al, [cs:api_kept+RDCU_INFO_STATE]
.s:     mov [cs:pb_st], al
        pop ax
        ret

; entered by a jump from rdcumx.inc with the caller's INT frame on the stack and
; interrupts off, as the INT left them
rdcu_api:
%if RDCU_API_V09
        cmp cx, RDCU_PTR_MARKER
        je ptr_api
%endif
        ; While Windows runs, a request of the CD device goes to the VxD (record 0010,
        ; section 21.1), and so does a call of an optional part's function (section 23),
        ; before anything here is taken: a VM that ends inside the call never comes back
        ; to give it up.
        call rdcu_vxd_here
        je .dos
        cmp bx, -RDCU_REQ_BYTES         ; a block over its segment's end is not looked at
        ja .dos
        mov ax, [es:bx+RDCU_REQ_FN]
        cmp ax, RDCU_FN_CDREQ
        je .cdreq
        cmp ax, RDCU_FN_USBTREE         ; the tree, the descriptors, safe removal,
        jb .dos                         ; the controllers and the input devices
        cmp ax, RDCU_FN_INPUT           ; (record 0010, section 24.1),
        jbe .part
        cmp ax, RDCU_FN_DISKS           ; the disks, a sector read and the units,
        jb .dos
        cmp ax, RDCU_FN_UNITS
        jbe .part
        cmp ax, RDCU_FN_BIOSMAP         ; the BIOS disks,
        je .part
        cmp ax, RDCU_FN_AUD_DEVS        ; the parts' ranges: sound and MIDI,
        jb .dos
        cmp ax, RDCU_FN_AUD_MIDIIN
        jbe .part
        cmp ax, RDCU_FN_CAM_DEVS        ; cameras,
        jb .dos
        cmp ax, RDCU_FN_CAM_FRAME
        jbe .part
        cmp ax, RDCU_FN_SER_PORTS       ; and the serial ports' list and rates: their
        jb .dos                         ; transfers stay with the resident code (record
        cmp ax, RDCU_FN_SER_RATE        ; 0016, section 15)
        ja .dos
.part:  mov word [es:bx+RDCU_REQ_STATUS], RDCU_E_AWAY   ; stands where no part takes the call
        mov dword [es:bx+RDCU_REQ_RETLEN], 0
        push byte RDCU_VSEL_API
        jmp short .vxd
.cdreq: mov word [es:bx+RDCU_REQ_STATUS], RDCU_E_DENIED ; what stands where the VxD writes no answer
        push byte RDCU_VDISK_CD
.vxd:   call far [cs:ho_result + RDHO_RESULT.v86_entry]
        pop ax
        mov ax, [es:bx+RDCU_REQ_STATUS]
        iret
.dos:   cmp byte [cs:api_busy], 0
        jne .busy
        cmp dword [cs:req_dos], 0
        jne .busy
        cmp dword [cs:req_i13], 0
        jne .busy
        mov byte [cs:api_busy], 1
        push ds
        push es
        push si
        push di
        push cx
        mov [cs:api_ptr], bx
        mov [cs:api_ptr+2], es
        mov ax, es
        mov si, bx
        call fnorm
        ; Legacy callers can span their original segment or use DOS UMBs.
%if RDCU_API_V09
        mov cx, RDCU_REQ_BYTES
        mov di, RDCU_SERXFER_STAGE_END / 16
        call api_status_span
        jc .badptr
%else
        cmp si, 10000h - RDCU_REQ_BYTES
        ja .badptr
%endif
        mov ds, ax
        mov ax, [si+RDCU_REQ_FN]
%if RDCU_API_V09
        cmp ax, RDCU_FN_SER_XFER
        je .xfer
%endif
        ; Pointer functions cannot be dispatched by the image on either profile.
        cmp ax, 90h
        jb .other_fn
        cmp ax, 92h
        jbe .badfn
.other_fn:
%if RDCU_API_V09
        cmp ax, RDCU_FN_SER_PORTS
        jb .legacy
        cmp ax, RDCU_SER_RESERVED_KICK
        ja .usb_range
        call api_usb_request
        jc .badptr
        cmp ax, RDCU_SER_RESERVED_KICK
        je .badfn
        jmp .legacy
.usb_range:
        cmp ax, 008Fh
        jbe .badfn
%else
        cmp ax, RDCU_FN_SER_PORTS
        jb .legacy
        cmp ax, 008Fh
        jbe .badfn
%endif
        cmp ax, RDCU_FN_USB_OPEN
        jb .legacy
        cmp ax, RDCU_USB_RESERVED_LAST
        ja .legacy
%if RDCU_API_V09
        call api_usb_request
        jc .badptr
        cmp ax, RDCU_USB_RESERVED_FIRST
        jb .copy
%endif
.badfn: sti
        mov ax, RDCU_E_BADFN
        mov [si+RDCU_REQ_STATUS], ax
        mov dword [si+RDCU_REQ_RETLEN], 0
        jmp .leave
.legacy:
        sti
.copy:  push cs
        pop es
        mov di, api_blk
        mov cx, RDCU_REQ_BYTES / 2
        cld
        rep movsw
        cmp byte [cs:core_ok], 1
        jne .nocore
        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_AUD_OPEN
        jne .gate
        call dos_safe
        jc .gate
        call aud_memory
.gate:  call rdcu_gate                  ; which may begin to stand aside (v86_st 2): the
        pushf                           ; public block's state brought up to date after it
        call pb_sync
        popf
        jc .away
%if RDCU_API_V09
        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_SER_PORTS
        jb .admitted
        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_SER_RATE
        jbe .check_owed
        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_USB_OPEN
        jb .admitted
        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_USB_RESERVED_FIRST
        jae .admitted
.check_owed:
        cmp byte [cs:v86_owed], 0
        jne .away
.admitted:
%endif
        push eax
        push ecx
        mov ax, cs
        movzx eax, ax
        shl eax, 4
        add eax, api_blk
        mov [cs:api_req+4], eax         ; the slot's linear address
        mov si, api_req
%if RDCU_API_V09
        mov ax, [cs:api_blk+RDCU_REQ_FN]
        cmp ax, RDCU_FN_USB_OPEN
        jb .run
        cmp ax, RDCU_USB_RESERVED_FIRST
        jae .run
        ; Keep IF clear through the bounded call and its copyback.
        cmp byte [cs:busy], 0
        jne .usb_busy
        cmp byte [cs:irq_onstk], 0
        jne .usb_busy
        cmp ax, RDCU_FN_USB_CLOSE
        je .bounded
        cmp ax, RDCU_FN_USB_POLL
        je .bounded
        cmp ax, RDCU_FN_USB_CANCEL
        je .bounded
        sti
%endif
.run:   mov ecx, RDCU_TA_API
        call rdcu_req_run               ; the worker answers it; timer calls until it is done
        pop ecx
        pop eax
        jmp .back
%if RDCU_API_V09
.bounded:
        cmp byte [cs:ho_owed], 0         ; the regular timer makes the owed start
        jne .usb_busy
        push ebx
        mov bl, [cs:apm_noxms]
        push bx
        mov byte [cs:apm_noxms], 1       ; a bounded API call can interrupt XMS
        call .one_shot
        pop bx
        mov [cs:apm_noxms], bl
        pop ebx
        cmp dword [cs:api_req], 3
        je .answered
        mov dword [cs:api_req], 0
        cmp eax, -1
        jne .usb_busy
        cmp byte [cs:apm_noxms], 0
        jne .usb_busy
        smsw ax
        test al, 1
        jnz .usb_busy                   ; VCPI does not use the A20 fallback
        ; The entry pushes five words and two dwords above IP:CS:FLAGS.
        push bp
        mov bp, sp
        test word [ss:bp+24], 0200h
        pop bp
        jz .usb_busy
        call dos_safe
        jc .usb_busy
        ; A caller interrupting an XMS function before EOI cannot retry it.
        mov al, 0Bh
        out 20h, al
        out 0A0h, al
        in al, 20h
        mov ah, al
        in al, 0A0h
        or ah, al
        mov al, 0Ah
        out 20h, al
        out 0A0h, al
        jnz .usb_busy
        call .one_shot                  ; foreground, still bounded with IF clear
        cmp dword [cs:api_req], 3
        mov dword [cs:api_req], 0
        jne .usb_busy
.answered:
        mov dword [cs:api_req], 0
        ; A ready result above the bounded copy size can use the work
        ; stack only when the caller explicitly declared that context.
        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_USB_POLL
        jne .bounded_back
        cmp dword [cs:api_blk+RDCU_REQ_ARG2], 1
        jne .bounded_back
        cmp word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_BUSY
        jne .bounded_back
        cmp dword [cs:api_blk+RDCU_REQ_RETLEN], 5
        jne .bounded_back
        test eax, RDCU_TR_API_HELD
        jnz .bounded_back
        mov ecx, RDCU_TA_API_LARGE
        sti
        call rdcu_req_run
.bounded_back:
        pop ecx
        pop eax
        jmp .back
.usb_busy:
        pop ecx
        pop eax
        mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_BUSY
        mov dword [cs:api_blk+RDCU_REQ_RETLEN], 5
        jmp .back
.one_shot:
        push ebx
        mov dword [cs:api_req], 1
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_API_BOUNDED
        call rdcu_timed
        pop ebx
        ret
%endif
.nocore:
        call pb_sync
        mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_NOCORE
        jmp .none
.away:  cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_INFO
        jne .aw
        call api_kept_info
        jmp .back
.aw:    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_AWAY
.none:  mov dword [cs:api_blk+RDCU_REQ_RETLEN], 0
.back:  mov ax, [cs:api_ptr+2]           ; the slot back into the caller's block
        mov si, [cs:api_ptr]
        call fnorm
        mov es, ax
        mov di, si
        push cs
        pop ds
        mov si, api_blk
        mov cx, RDCU_REQ_BYTES / 2
        cld
        rep movsw
        mov ax, [cs:api_blk+RDCU_REQ_STATUS]
.leave: pop cx
        pop di
        pop si
        pop es
        pop ds
        cli
        mov byte [cs:api_busy], 0
        ; While Windows runs the status kept is handed on for the VxD to bring its
        ; counts up to date (record 0010, section 24.1); what it does not take stays.
        ; ES:BX is the caller's block again, as the INT left it.
        test ax, ax
        jnz .done
        cmp bx, -RDCU_REQ_BYTES
        ja .done
        cmp word [es:bx+RDCU_REQ_FN], RDCU_FN_INFO
        jne .done
        call rdcu_vxd_here
        je .done
        push byte RDCU_VSEL_API
        call far [cs:ho_result + RDHO_RESULT.v86_entry]
        pop ax
        mov ax, [es:bx+RDCU_REQ_STATUS]
.done:  iret
.badptr: mov ax, RDCU_E_BADARG           ; unsafe request: AX only
        jmp .leave
.busy:  mov ax, RDCU_E_BUSY
        iret

%if RDCU_API_V09
; Record 0016 sections 14.4 and 14.5. Stay under the API guard with
; IF clear through validation and the resident reply.
rdcu_api.xfer:
        push eax
        push bp
        mov bp, sp
        call xfer_front
        mov [ss:bp+2], ax
        pop bp
        pop eax
        jmp rdcu_api.leave

xfer_front:
        mov al, [cs:busy]
        or al, [cs:irq_onstk]
        jnz .busy
        mov ax, [cs:stage_seg]
        test ax, ax
        jz .bad_frame
        cmp byte [cs:s14_in], 0
        jne .busy
        cmp word [cs:api_ptr+2], ax
        jne .bad_frame
        cmp bx, RDCU_SERXFER_STAGE_REQ
        jne .bad_frame                 ; the 32-byte frame fills its entire subspan
        jmp short .validated_frame
.busy:  mov ax, RDCU_E_BUSY
        ret
.bad_frame:
        mov ax, RDCU_E_BADARG
        ret

.validated_frame:
        cmp byte [cs:s14_code_ready], 0
        je .unavailable
        push fs
        push cs
        pop fs
        call far [cs:s14_code_ptr]
        pop fs
        ret
.unavailable:
        mov ds, ax
        mov ax, RDCU_E_BADFN
        mov [RDCU_REQ_STATUS], ax
        mov dword [RDCU_REQ_RETLEN], 0
        ret

s14_code_ptr    dw 0, 0                 ; CODE enters at offset 0
s14_code_ready  db 0

%macro s14_code_validate 0
s14_code_front:
        mov ds, ax
        push ebx
        push ecx
        push edx

        ; Qualify the declared result extent before reading any of it. Then
        ; check the request's own arguments, the flags only where the declared
        ; extent holds them, and the length before any other field is read.
        mov si, RDCU_REQ_BUF
        mov eax, [RDCU_REQ_BUFLEN]
        mov cx, RDCU_SERXFER_STAGE_RESULT
        mov dx, RDCU_SERXFER_STAGE_TX
        call xfer_span.extent
        jc .bad
        mov di, [RDCU_REQ_BUF]
        cmp dword [RDCU_REQ_ARG1], RDCU_SERXFER_OP_LEASE
        ja .bad
        cmp dword [RDCU_REQ_BUFLEN], RDCU_SERXFER_FLAGS + 2
        jb .slot
        test word [di+RDCU_SERXFER_FLAGS], ~RDCU_SERXFER_F_KNOWN
        jnz .bad
.slot:  cmp dword [RDCU_REQ_ARG0], RDCU_SERXFER_SLOTS
        jae .bad
        cmp dword [RDCU_REQ_BUFLEN], RDCU_SERXFER_BYTES
        jb .small
        ja .bad

        movzx eax, word [di+RDCU_SERXFER_TX_COUNT]
        lea si, [di+RDCU_SERXFER_TX_OFF]
        mov cx, RDCU_SERXFER_STAGE_TX
        mov dx, RDCU_SERXFER_STAGE_RX
        call xfer_span
        jc .bad
        movzx eax, word [di+RDCU_SERXFER_RX_ROOM]
        shl eax, 1
        lea si, [di+RDCU_SERXFER_RX_OFF]
        mov cx, RDCU_SERXFER_STAGE_RX
        mov dx, RDCU_SERXFER_STAGE_END
        call xfer_span
        jc .bad

        jmp short .fields
.small: mov ax, RDCU_E_SMALL
        jmp .error
.bad:   mov ax, RDCU_E_BADARG
        jmp .error
.nocore:
        mov ax, RDCU_E_NOCORE
.error: mov dword [RDCU_REQ_RETLEN], 0
        jmp .done
.fields:
        cmp dword [RDCU_REQ_RSV], 0
        jne .bad
        cmp byte [di+RDCU_SERXFER_INPUT_RSV], 0
        jne .bad
        cmp byte [di+RDCU_SERXFER_MANUAL], RDCU_SERXFER_MANUAL_CLRDTR
        ja .bad
        lea si, [di+RDCU_SERXFER_OUT_TOKEN]
        mov cx, RDCU_SERXFER_BYTES - RDCU_SERXFER_OUT_TOKEN
        call xfer_zero
        jne .bad

        mov ax, [RDCU_REQ_ARG1]
        cmp ax, RDCU_SERXFER_OP_LEASE
        je .lease
        cmp dword [RDCU_REQ_ARG2], 0
        jne .bad
        dec ax
        jz .take
        dec ax
        jz .release
        dec ax
        jz .token_only

        ; A transfer carries the current token and never a root PSP or the
        ; re-take flag. Settings fields, a replay and a manual operation need
        ; bit 1. A manual operation is staged apart from a full DCB and a
        ; replay, and a replay carries no old break.
        cmp dword [di+RDCU_SERXFER_TOKEN], 0
        je .bad
        cmp word [di+RDCU_SERXFER_ROOT_PSP], 0
        jne .bad
        mov ax, [di+RDCU_SERXFER_USER_RX_FREE]
        cmp ax, [di+RDCU_SERXFER_USER_RX_CAPACITY]
        ja .bad
        mov ax, [di+RDCU_SERXFER_FLAGS]
        test ax, RDCU_SERXFER_F_RETAKE
        jnz .bad
        test ax, RDCU_SERXFER_F_SETTINGS
        jnz .settings
        test ax, RDCU_SERXFER_F_REPLAY
        jnz .bad
        cmp byte [di+RDCU_SERXFER_MANUAL], 0
        jne .bad
        jmp .no_dcb
.settings:
        cmp byte [di+RDCU_SERXFER_MANUAL], 0
        je .dcb
        test ax, RDCU_SERXFER_F_REPLAY
        jnz .bad
        lea si, [di+RDCU_SERXFER_BAUD]
        mov cx, RDCU_SERXFER_SETTINGS_COUNT - RDCU_SERXFER_BAUD
        call xfer_zero
        jne .bad
        lea si, [di+RDCU_SERXFER_FLOW]
        mov cx, RDCU_SERXFER_ROOT_PSP - RDCU_SERXFER_FLOW
        jmp .unused
.no_dcb:
        lea si, [di+RDCU_SERXFER_BAUD]
        mov cx, RDCU_SERXFER_ROOT_PSP - RDCU_SERXFER_BAUD
        jmp .unused
.dcb:   cmp byte [di+RDCU_SERXFER_PARITY_CHECK], 1
        ja .bad
        test word [di+RDCU_SERXFER_FLOW], ~007Fh
        jnz .bad
        and ax, RDCU_SERXFER_F_REPLAY | RDCU_SERXFER_F_BREAK
        cmp ax, RDCU_SERXFER_F_REPLAY | RDCU_SERXFER_F_BREAK
        je .bad
        jmp .ready

        ; Both forms of take supply the root PSP. A fresh take has a zero
        ; token and a conditional re-take bit 7 with the ended token. Only
        ; the token, root PSP and flags bits 0 and 7 may be nonzero.
.take:  mov ax, [di+RDCU_SERXFER_FLAGS]
        test ax, ~(RDCU_SERXFER_F_RING_ONLY | RDCU_SERXFER_F_RETAKE)
        jnz .bad
        cmp word [di+RDCU_SERXFER_ROOT_PSP], 0
        je .bad
        cmp dword [di+RDCU_SERXFER_TOKEN], 0
        setne cl
        shr al, 7
        cmp al, cl
        jne .bad
        lea si, [di+RDCU_SERXFER_BAUD]
        mov cx, RDCU_SERXFER_ROOT_PSP - RDCU_SERXFER_BAUD
        call xfer_zero
        jne .bad
        lea si, [di+RDCU_SERXFER_TX_OFF]
        mov cx, RDCU_SERXFER_FLAGS - RDCU_SERXFER_TX_OFF
        call xfer_zero
        jne .bad
        jmp .tail

.release:
        test word [di+RDCU_SERXFER_FLAGS], ~RDCU_SERXFER_F_RING_ONLY
        jnz .bad
        lea si, [di+RDCU_SERXFER_BAUD]
        mov cx, RDCU_SERXFER_FLAGS - RDCU_SERXFER_BAUD
        call xfer_zero
        jne .bad
.tail:  lea si, [di+RDCU_SERXFER_USER_RX_CAPACITY]
        mov cx, RDCU_SERXFER_OUT_TOKEN - RDCU_SERXFER_USER_RX_CAPACITY
        jmp short .unused
.lease:
        cmp dword [RDCU_REQ_ARG2], RDCU_SERXFER_LEASE_RENEW
        ja .bad
        cmp dword [di+RDCU_SERXFER_TOKEN], 0
        je .bad
.token_only:
        lea si, [di+RDCU_SERXFER_BAUD]
        mov cx, RDCU_SERXFER_OUT_TOKEN - RDCU_SERXFER_BAUD
.unused:
        call xfer_zero
        jne .bad
.ready:
        cmp byte [fs:core_ok], 1
        jne .nocore
        ; Keep the operands on this call's stack across the worker entry.
        push bp
        sub sp, RDCU_REQ_BYTES + RDCU_SERXFER_BYTES
        mov bp, sp
        push ss
        pop es
        cld
        xor si, si
        mov di, bp
        mov cx, RDCU_REQ_BYTES / 2
        rep movsw
        mov si, [bp+RDCU_REQ_BUF]
        mov cx, RDCU_SERXFER_BYTES / 2
        rep movsw
        push ds
        pop es
        push fs
        pop ds
        add bp, RDCU_REQ_BYTES
        call s14_xfer
        push ax
        movzx eax, word [bp-RDCU_REQ_BYTES+RDCU_REQ_RETLEN]
        test ax, ax
        jz .answered
        mov di, [bp-RDCU_REQ_BYTES+RDCU_REQ_BUF]
        add di, RDCU_SERXFER_OUT_TOKEN
        lea si, [bp+RDCU_SERXFER_OUT_TOKEN]
        mov cx, (RDCU_SERXFER_BYTES - RDCU_SERXFER_OUT_TOKEN) / 2
        push ss
        pop ds
        rep movsw
.answered:
        mov [es:RDCU_REQ_RETLEN], eax
        pop ax
        push es
        pop ds
        lea sp, [bp+RDCU_SERXFER_BYTES]
        pop bp

.done:  mov [RDCU_REQ_STATUS], ax
        pop edx
        pop ecx
        pop ebx
        retf
; DS:SI names an operand. EAX is its byte length and [CX, DX) its
; assigned subspan. The staging segment and disjoint bounds exclude aliasing.
xfer_span:
        test eax, eax
        jz .empty
.extent:                               ; the result: its address even when empty
        mov bx, ds
        cmp [si+2], bx
        jne .bad
        movzx ebx, word [si]
        cmp bx, cx
        jb .bad
        add eax, ebx
        jc .bad
        movzx ebx, dx
        cmp ebx, eax
        jb .bad
        clc
        ret
.empty: cmp dword [si], 0
        jne .bad
        clc
        ret
.bad:   stc
        ret

; Validation stops at the first nonzero byte without modifying the block.
xfer_zero:
.loop:  cmp byte [si], 0
        jne .done
        lea si, [si+1]
        loop .loop
.done:  ret

%endmacro

%endif

%if RDCU_API_V09
; Check the original address for the serial and generic families before staging the block.
; Upper memory needs a proven DOS arena and exclusion map (record 0045, section 5.1).
api_usb_request:
        cmp word [cs:api_ptr], 10000h - RDCU_REQ_BYTES
        ja .bad_offset
        push eax
        push ecx
        push edx
        push edi
        push es
        movzx edi, word [cs:api_ptr]
        movzx eax, word [cs:api_ptr+2]
        shl eax, 4
        add edi, eax                    ; beginning of the caller's request
        cmp edi, 500h
        jb .bad
        mov ecx, edi
        add ecx, RDCU_REQ_BYTES         ; exclusive end
        movzx edx, word [cs:stage_seg]
        test edx, edx
        jz .conventional
        shl edx, 4
        cmp ecx, edx
        jbe .conventional
        add edx, RDCU_SERXFER_STAGE_BYTES
        cmp edi, edx
        jae .conventional
        movzx edx, word [cs:stage_seg]
        shl edx, 16
        cmp dword [cs:api_ptr], edx      ; no aliases of the reserved request
        jne .bad
        cmp word [si+RDCU_REQ_FN], RDCU_FN_SER_PORTS
        jne .bad
        or edx, RDCU_SERXFER_STAGE_RESULT
        cmp [si+RDCU_REQ_BUF], edx
        jne .bad
        cmp dword [si+RDCU_REQ_BUFLEN], RDCU_SERPORT_BYTES * RDCU_SERXFER_SLOTS
        jne .bad
        jmp .good
.conventional:
        xor ax, ax
        mov es, ax
        mov ax, [es:0413h]              ; BIOS conventional memory in KiB
        cmp ax, 640
        jbe .ceiling
        mov ax, 640
.ceiling:
        movzx edx, ax
        shl edx, 10
        cmp ecx, edx
        ja .bad
        cmp ecx, [cs:api_shell_lo]
        jbe .payload
        cmp edi, [cs:api_shell_hi]       ; includes CODE and any separate RX status
        jb .bad
.payload:
        cmp word [si+RDCU_REQ_FN], RDCU_FN_USB_OPEN
        jb .good                        ; serial span checked by the image
        ; Refuse upper-memory buffers before staging or writing the request.
        cmp word [si+RDCU_REQ_FN], RDCU_USB_RESERVED_FIRST
        jae .good
        cmp dword [si+RDCU_REQ_BUF], 0
        je .good
        mov ecx, [si+RDCU_REQ_BUFLEN]
        test ecx, ecx
        jz .good
        movzx eax, word [si+RDCU_REQ_BUF+2]
        shl eax, 4
        movzx edi, word [si+RDCU_REQ_BUF]
        add eax, edi
        add eax, ecx
        jc .bad
        cmp eax, edx
        ja .bad
.good:  clc
        jmp .out
.bad:   stc
.out:   pop es
        pop edi
        pop edx
        pop ecx
        pop eax
        ret
.bad_offset:
        stc
        ret
%endif

%if RDCU_API_V09
; Record 0049, sections 2, 4 and 8. INT entry supplies IF=0 and IRET
; restores the original FLAGS, including DF after the fixed copies.
ptr_req         equ ptr_res + RDCU_PTR_RES_CALL + RDCU_PTR_CALL_REQUEST
ptr_caller      equ ptr_res + RDCU_PTR_RES_CALL + RDCU_PTR_CALL_CALLER
ptr_payload     equ ptr_res + RDCU_PTR_RES_CALL + RDCU_PTR_CALL_PAYLOAD
ptr_slot        equ ptr_res + RDCU_PTR_RES_SLOT

ptr_api:
        cmp byte [cs:busy], 0
        jne .busy
        cmp byte [cs:irq_onstk], 0
        jne .busy
        pushad
        push ds
        push es
        xor ax, ax
        mov ds, ax
        movzx ebp, word [413h]
        shl ebp, 10
        mov si, bx
        mov ax, es
        shl eax, 16
        mov ax, bx
        mov ecx, RDCU_REQ_BYTES
        call ptr_span
        jc .bad_address
        mov ebx, eax                    ; retain request start for alias checking
        push cs
        pop ds
        call ptr_check_reader
        call ptr_expire
        mov [ptr_caller], si
        mov [ptr_caller+2], es
        push es
        pop ds
        push cs
        pop es
        mov di, ptr_req
        mov cx, RDCU_REQ_BYTES / 2
        cld
        rep movsw
        push cs
        pop ds
        call ptr_dispatch
        mov es, [ptr_caller+2]
        mov di, [ptr_caller]
        test ax, ax
        jnz .status
        cmp word [ptr_req+RDCU_REQ_FN], RDCU_FN_PTR_REGISTER
        jne .status
        mov edx, [ptr_req+RDCU_REQ_ARG2]
        mov [es:di+RDCU_REQ_ARG2], edx
.status:
        mov [es:di+RDCU_REQ_STATUS], ax
        mov edx, [ptr_req+RDCU_REQ_RETLEN]
        test ax, ax
        jz .length
        xor edx, edx
.length:
        mov [es:di+RDCU_REQ_RETLEN], edx
        jmp .leave
.bad_address:
        mov ax, RDCU_E_BADARG
.leave:
        pop es
        pop ds
        mov bp, sp
        mov [ss:bp+28], ax              ; low word of saved EAX
        popad
        iret
.busy:  mov ax, RDCU_E_BUSY
        iret

; EAX = packed segment:offset, ECX = nonzero extent, EBP = BIOS ceiling.
; On success EAX:EDX is the half-open linear range. EDI is scratch.
ptr_span:
        movzx edi, ax
        mov edx, 10000h
        sub edx, edi
        cmp ecx, edx
        ja .bad
        shr eax, 16
        push ax
        shl eax, 4
        add eax, edi
        pop di
        cmp eax, 500h
        jb .bad
        mov edx, eax
        add edx, ecx
        cmp di, [cs:lap_seg]            ; RDCULAP.SYS's own memory, wherever it was loaded
        jne .low
        shl edi, 4
        add edi, [cs:lap_end]
        cmp edx, edi
        jbe .placed
.low:   cmp edx, 0A0000h
        ja .bad
        cmp edx, ebp
        ja .bad
.placed:
        cmp edx, [cs:api_shell_lo]
        jbe .image
        cmp eax, [cs:api_shell_hi]
        jb .bad
.image:
        mov edi, [cs:ptr_image_lo]
        cmp edi, [cs:ptr_image_hi]
        jae .ok
        cmp edx, edi
        jbe .ok
        cmp eax, [cs:ptr_image_hi]
        jb .bad
.ok:    clc
        ret
.bad:   stc
        ret

ptr_dispatch:
        mov ax, [ptr_req+RDCU_REQ_FN]
        cmp ax, RDCU_FN_PTR_REGISTER
        jb .badfn
        cmp ax, RDCU_FN_PTR_MAILBOX
        ja .badfn
        ; Use only resident gate state. rdcu_gate can probe VCPI via INT 67h.
        cmp byte [core_ok], 1
        jne .nocore
        cmp byte [ho_on], 0
        jne .away
        cmp byte [rst_on], 0
        jne .away
        ; apm_mine tracks a later duplicate resume event. stop_run covers
        ; the actual stop interval through completion of the start.
        cmp byte [stop_run], 0
        jne .away
        cmp byte [ho_owed], 0
        jne .away
        cmp byte [v86_st], 2
        je .away
        cmp byte [v86_owed], 0
        jne .away
        smsw dx
        test dl, 1
        jz .fixed
        cmp byte [gate_vcpi], 0
        je .away
.fixed:
        cmp word [ptr_req+RDCU_REQ_STATUS], 0
        jne .badarg
        mov edx, [ptr_req+RDCU_REQ_RETLEN]
        or edx, [ptr_req+RDCU_REQ_RSV]
        jnz .badarg
        mov edx, [ptr_req+RDCU_REQ_ARG2]
        xor si, si                      ; required buffer length
        cmp ax, RDCU_FN_PTR_REGISTER
        je .reg_fields
        cmp ax, RDCU_FN_PTR_WITHDRAW
        je .no_serial
        cmp dl, RDCU_PTR_OP_RENEW
        jbe .report_fields
        cmp dl, RDCU_PTR_OP_ACKDIS
        ja .badarg
        cmp edx, 100h
        jb .badarg
        cmp dl, RDCU_PTR_OP_READ
        jne .buffer
        mov si, 4
        jmp .buffer
.report_fields:
        test dl, dl
        jnz .renew_fields
        mov si, RDCU_PTR_REPORT_BYTES
.renew_fields:
        movzx ecx, dl
        cmp edx, ecx
        jne .badarg
        jmp .buffer
.no_serial:
        test edx, edx
        jnz .badarg
        jmp .buffer
.reg_fields:
        test edx, ~RDCU_PTR_F_KNOWN
        jnz .badarg
        test dl, RDCU_PTR_F_ROUTE
        jz .protocol
        test dl, RDCU_PTR_F_AUX
        jz .badarg
.protocol:
        cmp dword [ptr_req+RDCU_REQ_ARG1], RDCU_PTR_PROTO
        jne .unsupported
        mov si, RDCU_PTR_NAME_BYTES
.buffer:
        mov eax, [ptr_req+RDCU_REQ_BUF]
        mov ecx, [ptr_req+RDCU_REQ_BUFLEN]
        test si, si
        jnz .data
        or eax, ecx
        jnz .badarg
        jmp .id
.data:  test eax, eax
        jnz .non_null
        test ecx, ecx
        jz .small
        jmp .badarg
.non_null:
        test ecx, ecx
        jz .badarg
        call ptr_span
        jc .badarg
        cmp edx, ebx
        jbe .length
        add ebx, RDCU_REQ_BYTES
        cmp eax, ebx
        jb .badarg
.length:
        movzx eax, si
        cmp ecx, eax
        jb .small
        ja .badarg
.id:    cmp dword [ptr_req+RDCU_REQ_ARG0], RDCU_PTR_ID_WINHID
        jne .denied
        cmp byte [ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_RELEASED
        je .nodev
        cmp word [ptr_req+RDCU_REQ_FN], RDCU_FN_PTR_REGISTER
        je ptr_register
        mov eax, [ptr_req+RDCU_REQ_ARG1]
        cmp byte [ptr_slot+RDCU_PTR_SLOT_LIVE], 0
        je .empty
        cmp eax, [ptr_slot+RDCU_PTR_SLOT_TOKEN]
        jne .denied
        cmp word [ptr_req+RDCU_REQ_FN], RDCU_FN_PTR_WITHDRAW
        je .withdraw
        cmp byte [ptr_req+RDCU_REQ_ARG2], RDCU_PTR_OP_PUT
        je ptr_put
        cmp byte [ptr_req+RDCU_REQ_ARG2], RDCU_PTR_OP_RENEW
        je ptr_renew
        jmp ptr_relay_op
.empty:
        cmp word [ptr_req+RDCU_REQ_FN], RDCU_FN_PTR_WITHDRAW
        jne .nodev
        test eax, eax
        jz .nodev
        cmp eax, [ptr_res+RDCU_PTR_RES_RETIRED_TOKEN]
        jne .nodev
        xor ax, ax
        ret
.withdraw:
        call ptr_retire
        xor ax, ax
        ret
.badfn: mov ax, RDCU_E_BADFN
        ret
.nocore: mov ax, RDCU_E_NOCORE
        ret
.away:  mov ax, RDCU_E_AWAY
        ret
.badarg: mov ax, RDCU_E_BADARG
        ret
.unsupported: mov ax, RDCU_E_UNSUPPORTED
        ret
.small: mov ax, RDCU_E_SMALL
        ret
.denied: mov ax, RDCU_E_DENIED
        ret
.nodev: mov ax, RDCU_E_NODEV
        ret

; Here ES=CS. Only input operations copy payload into the private area.
ptr_copy_input:
        push ds
        mov ds, [ptr_req+RDCU_REQ_BUF+2]
        mov si, [cs:ptr_req+RDCU_REQ_BUF]
        mov di, ptr_payload
        mov cx, RDCU_PTR_REPORT_BYTES / 2
        rep movsw
        pop ds
        ret

ptr_register:
        cmp byte [ptr_slot+RDCU_PTR_SLOT_LIVE], 0
        jne .busy
        call ptr_copy_input
        cmp dword [ptr_payload], 'RDCH'
        jne ptr_dispatch.badarg
        cmp dword [ptr_payload+4], 'ID'
        jne ptr_dispatch.badarg
        mov eax, [ptr_payload+8]
        or eax, [ptr_payload+12]
        jnz ptr_dispatch.badarg
        mov dl, [ptr_req+RDCU_REQ_ARG2]
        test dl, RDCU_PTR_F_ROUTE
        jz .aux
        call ptr_windows_reader_owned
        je .busy
.aux:   test dl, RDCU_PTR_F_AUX
        jz .capture
        cmp byte [ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 1
        jne ptr_dispatch.denied
.capture:
        cmp byte [ps2_state], 0
        je .token
        test dl, RDCU_PTR_F_DISJOINT
        jz ptr_dispatch.denied
.token:
        ; Exhaustion has no retry on this provider start, like denied ownership.
        cmp byte [ptr_res+RDCU_PTR_RES_TOKEN_EXHAUSTED], 0
        jne ptr_dispatch.denied
        mov eax, [ptr_res+RDCU_PTR_RES_TOKEN_COUNTER]
        inc eax
        jz ptr_dispatch.denied
        mov [ptr_res+RDCU_PTR_RES_TOKEN_COUNTER], eax
        cmp eax, -1
        jne .slot
        mov byte [ptr_res+RDCU_PTR_RES_TOKEN_EXHAUSTED], 1
.slot:
        mov [ptr_slot+RDCU_PTR_SLOT_TOKEN], eax
        mov [ptr_req+RDCU_REQ_ARG2], eax
        mov byte [ptr_slot+RDCU_PTR_SLOT_ID], RDCU_PTR_ID_WINHID
        mov byte [ptr_slot+RDCU_PTR_SLOT_LIVE], 1
        mov [ptr_slot+RDCU_PTR_SLOT_FLAGS], dl
        ; Claimed and closed serials belong to this token.
        mov dword [ptr_res+RDCU_PTR_RES_LAST_CLAIMED], 0
        mov word [ptr_res+RDCU_PTR_RES_LAST_CLOSED+1], 0
        mov si, ptr_payload
        mov di, ptr_slot+RDCU_PTR_SLOT_NAME
        mov cx, RDCU_PTR_NAME_BYTES / 2
        rep movsw
        test dl, RDCU_PTR_F_ROUTE
        jz ptr_renew
        call m33_fence
        mov word [c2_head], 0
        mov byte [ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED
        mov word [ptr_res+RDCU_PTR_RES_RELAY_SERIAL], 1
        mov byte [ptr_res+RDCU_PTR_RES_RELAY_SERIAL+2], 0
        mov word [ptr_res+RDCU_PTR_RES_LAST_CLAIMED], 1
        mov byte [ptr_res+RDCU_PTR_RES_LAST_CLAIMED+2], 0
        call ptr_now
        add eax, RDCU_PTR_CLAIM_TICKS
        call ptr_wrap_deadline
        mov [ptr_res+RDCU_PTR_RES_CLAIM_DEADLINE], eax
        jmp ptr_renew
.busy:  mov ax, RDCU_E_BUSY
        ret

ptr_put:
        call ptr_copy_input
        cmp byte [ptr_payload+RDCU_PTR_REPORT_ID], RDCU_PTR_ID_WINHID
        jne ptr_dispatch.badarg
        cmp byte [ptr_payload+RDCU_PTR_REPORT_BUTTONS], 1Fh
        ja ptr_dispatch.badarg
        cmp byte [ptr_payload+RDCU_PTR_REPORT_WHEEL], 80h
        je ptr_dispatch.badarg
        mov al, [ptr_payload+RDCU_PTR_REPORT_FLAGS]
        test al, ~(RDCU_PTR_REPORT_F_ABS | RDCU_PTR_REPORT_F_OVERRUN)
        jnz ptr_dispatch.badarg
        mov eax, [ptr_payload+RDCU_PTR_REPORT_ABSX]
        test byte [ptr_payload+RDCU_PTR_REPORT_FLAGS], RDCU_PTR_REPORT_F_ABS
        jz .coords
        mov eax, [ptr_payload+RDCU_PTR_REPORT_DX]
.coords:
        test eax, eax
        jnz ptr_dispatch.badarg
        cmp byte [ptr_res+RDCU_PTR_RES_COUNT], 4
        jb .room
        inc byte [ptr_res+RDCU_PTR_RES_TAIL]
        and byte [ptr_res+RDCU_PTR_RES_TAIL], 3
        mov byte [ptr_res+RDCU_PTR_RES_RING_OVERRUN], 1
        ; Record 0049 section 3: eviction can shorten the held-only prefix.
        cmp byte [ptr_res+RDCU_PTR_RES_HELD_ONLY], 0
        je .stage
        dec byte [ptr_res+RDCU_PTR_RES_HELD_ONLY]
        jmp .stage
.room:  inc byte [ptr_res+RDCU_PTR_RES_COUNT]
.stage:
        movzx di, byte [ptr_res+RDCU_PTR_RES_HEAD]
        shl di, 4
        add di, ptr_res+RDCU_PTR_RES_REPORTS
        mov si, ptr_payload
        mov cx, RDCU_PTR_REPORT_BYTES / 2
        rep movsw
        inc byte [ptr_res+RDCU_PTR_RES_HEAD]
        and byte [ptr_res+RDCU_PTR_RES_HEAD], 3

ptr_renew:
        call ptr_now
        add eax, RDCU_PTR_LEASE_TICKS
        call ptr_wrap_deadline
        mov [ptr_slot+RDCU_PTR_SLOT_DEADLINE], eax
        xor ax, ax
        ret

ptr_relay_op:
        ; Record 0049 section 5.3. Windows takes precedence over the
        ; underlying route. Every successful relay operation needs AUX.
        mov edx, [ptr_req+RDCU_REQ_ARG2]
        mov cl, dl
        shr edx, 8
        mov ch, [ptr_res+RDCU_PTR_RES_ROUTE]
        cmp ch, RDCU_PTR_ROUTE_WINDOWS_READER_OWNED
        jne .aux
        cmp cl, RDCU_PTR_OP_READ
        je ptr_dispatch.away
        cmp cl, RDCU_PTR_OP_START
        je ptr_register.busy
.aux:   cmp byte [ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 1
        jne ptr_dispatch.denied
        ; Mask off the adjacent byte when loading the 24-bit serial.
        mov eax, [ptr_res+RDCU_PTR_RES_RELAY_SERIAL]
        and eax, 0FFFFFFh
        cmp cl, RDCU_PTR_OP_START
        je .start
        cmp cl, RDCU_PTR_OP_READ
        je .read
        test eax, eax
        jz .closed
        cmp cl, RDCU_PTR_OP_CLOSE
        jne ptr_dispatch.denied
        cmp edx, eax
        jne ptr_dispatch.denied
        call ptr_clear_claim
        jmp ptr_renew
.closed:
        mov eax, [ptr_res+RDCU_PTR_RES_LAST_CLOSED]
        and eax, 0FFFFFFh
        cmp edx, eax
        jne ptr_dispatch.denied
        jmp ptr_renew
.read:
        cmp edx, eax
        jne ptr_dispatch.denied
        cmp ch, RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED
        je ptr_dispatch.away
        cmp ch, RDCU_PTR_ROUTE_RELAY_LIVE
        jne ptr_dispatch.denied
        mov byte [ptr_relay_read], 1
        movzx bx, byte [c2_tail]
        cmp bl, [c2_head]
        je .renew_relay
        les di, [ptr_req+RDCU_REQ_BUF]
        shl bx, 2
        mov eax, [c2q+bx]
        shr bx, 2
        and eax, 00FFFFFFh
        mov [es:di], eax
        mov dword [ptr_req+RDCU_REQ_RETLEN], 4
        inc bl
        and bl, C2QLEN - 1
        mov [c2_tail], bl
        jmp .renew_relay
.start:
        cmp byte [c2_on], 0             ; /NOKBC, /NOHID: no packet of a USB mouse follows
        je ptr_dispatch.denied
        test eax, eax
        jz .fresh
        cmp eax, edx
        jne ptr_dispatch.denied
        cmp ch, RDCU_PTR_ROUTE_RELAY_LIVE
        jne .activate
        cmp byte [ptr_relay_read], 0
        jne ptr_dispatch.denied
        jmp .renew_relay
.fresh:
        mov eax, [ptr_res+RDCU_PTR_RES_LAST_CLAIMED]
        and eax, 0FFFFFFh
        ; Record 0049 section 5.3: the first serial on a token is 1.
        test eax, eax
        jnz .increasing
        cmp edx, 1
        jne ptr_dispatch.denied
.increasing:
        cmp edx, eax
        jbe ptr_dispatch.denied
        mov [ptr_res+RDCU_PTR_RES_RELAY_SERIAL], dx
        mov [ptr_res+RDCU_PTR_RES_LAST_CLAIMED], dx
        shr edx, 16
        mov [ptr_res+RDCU_PTR_RES_RELAY_SERIAL+2], dl
        mov [ptr_res+RDCU_PTR_RES_LAST_CLAIMED+2], dl
        call m33_fence
.activate:
        mov byte [ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_RELAY_LIVE
        mov dword [ptr_res+RDCU_PTR_RES_CLAIM_DEADLINE], 0
        mov byte [ptr_relay_read], 0
        mov byte [c2_tail], 0
        movzx eax, byte [ptr_res+RDCU_PTR_RES_USB_HELD]
        and al, 7
        or al, 8
        mov [c2q], eax
        mov byte [c2_head], 1
.renew_relay:
        call ptr_now
        ; Use the claim's nine-tick interval for a started relay too.
        add eax, RDCU_PTR_CLAIM_TICKS
        call ptr_wrap_deadline
        mov [ptr_res+RDCU_PTR_RES_RELAY_DEADLINE], eax
        jmp ptr_renew
ptr_relay_read  db 0
lap_seg         dw 0                    ; RDCULAP.SYS's segment (rdcublt.inc); 0 none
lap_end         dd 0                    ; and its resident size

ptr_now:
        push es
        xor ax, ax
        mov es, ax
        mov eax, [es:46Ch]
        pop es
        ret

ptr_wrap_deadline:
        cmp eax, RDCU_PTR_TICK_WRAP
        jb .done
        sub eax, RDCU_PTR_TICK_WRAP
.done:  ret

; DS=CS and IF=0. A deadline is stored modulo the BIOS day. Recover
; the start and compare elapsed time so a stopped clock cannot age it.
ptr_expire:
        cmp byte [ptr_slot+RDCU_PTR_SLOT_LIVE], 0
        je .done
        call ptr_now
        mov edx, eax
        add eax, RDCU_PTR_LEASE_TICKS
        sub eax, [ptr_slot+RDCU_PTR_SLOT_DEADLINE]
        call ptr_wrap_elapsed
        cmp eax, RDCU_PTR_LEASE_TICKS
        jae ptr_retire
        mov eax, edx
        add eax, RDCU_PTR_CLAIM_TICKS
        mov dl, [ptr_res+RDCU_PTR_RES_ROUTE]
        cmp dl, RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED
        je .claim
        cmp dl, RDCU_PTR_ROUTE_RELAY_LIVE
        jne .done
        sub eax, [ptr_res+RDCU_PTR_RES_RELAY_DEADLINE]
        jmp .elapsed
.claim: sub eax, [ptr_res+RDCU_PTR_RES_CLAIM_DEADLINE]
.elapsed:
        call ptr_wrap_elapsed
        cmp eax, RDCU_PTR_CLAIM_TICKS
        jae ptr_clear_claim
.done:  ret

ptr_wrap_elapsed:
        test eax, eax
        jns ptr_wrap_deadline
        add eax, RDCU_PTR_TICK_WRAP
        ret

ptr_retire:
        cmp byte [ptr_slot+RDCU_PTR_SLOT_LIVE], 0
        je ptr_clear_claim
        mov eax, [ptr_slot+RDCU_PTR_SLOT_TOKEN]
        mov [ptr_res+RDCU_PTR_RES_RETIRED_TOKEN], eax
        mov byte [ptr_slot+RDCU_PTR_SLOT_LIVE], 0
        mov dword [ptr_slot+RDCU_PTR_SLOT_TOKEN], 0
        mov dword [ptr_slot+RDCU_PTR_SLOT_DEADLINE], 0
        mov byte [ptr_res+RDCU_PTR_RES_WINHID_HELD], 0
        mov dword [ptr_res+RDCU_PTR_RES_HEAD], 0
        mov byte [ptr_res+RDCU_PTR_RES_HELD_ONLY], 0
        call ptr_merge_held
        call ptr_publish_held
ptr_clear_claim:
        cmp byte [ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 0
        je .done
        mov word [c2_head], 0            ; adjacent head and tail
        mov byte [ptr_relay_read], 0
        mov al, [ptr_res+RDCU_PTR_RES_ROUTE]
        cmp al, RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED
        je .claim
        cmp al, RDCU_PTR_ROUTE_RELAY_LIVE
        jne .done
.claim:
        mov ax, [ptr_res+RDCU_PTR_RES_RELAY_SERIAL]
        mov [ptr_res+RDCU_PTR_RES_LAST_CLOSED], ax
        mov al, [ptr_res+RDCU_PTR_RES_RELAY_SERIAL+2]
        mov [ptr_res+RDCU_PTR_RES_LAST_CLOSED+2], al
        mov word [ptr_res+RDCU_PTR_RES_RELAY_SERIAL], 0
        mov byte [ptr_res+RDCU_PTR_RES_RELAY_SERIAL+2], 0
        mov dword [ptr_res+RDCU_PTR_RES_CLAIM_DEADLINE], 0
        mov dword [ptr_res+RDCU_PTR_RES_RELAY_DEADLINE], 0
        mov byte [ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_COMBINED_SOFTWARE
.done:  ret

; Record 0049 sections 3 and 4. The callback and retirement publish under CLI.
ptr_merge_held:
        mov al, [cs:ptr_res+RDCU_PTR_RES_USB_HELD]
        or al, [cs:ptr_res+RDCU_PTR_RES_WINHID_HELD]
        or al, [cs:ptr_res+RDCU_PTR_RES_BIOS_HELD]
        ret
ptr_publish_held:
        mov [cs:mb_btn], al
        inc byte [cs:mb_seq]
        ret

; Called on the interrupt stack, including on stop paths that cannot enter
; the image. Keep the existing reader owner and its saved wheel state.
ptr_stop:
        pushf
        cli
        push eax
        push ds
        push cs
        pop ds
        call ptr_retire
        pop ds
        pop eax
        popf
        ret

ptr_windows_reader_owned:
        cmp byte [cs:ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_WINDOWS_READER_OWNED
        ret                             ; ZF set: Windows owns the reader

; Mark pre-transition snapshots as held-only and drop unread mailbox input.
ptr_reader_change:
        inc dword [cs:ptr_res+RDCU_PTR_RES_ROUTE_GENERATION]
        mov al, [cs:ptr_res+RDCU_PTR_RES_COUNT]
        mov [cs:ptr_res+RDCU_PTR_RES_HELD_ONLY], al
        mov dword [cs:mb_dx], 0
        mov byte [cs:mb_dz], 0
        ; Record 0049 section 3: drop absolute-valid and all five press latches.
        ; Layout 0001h latches are bits 4-6 (left/right/middle) and 1-2 (back/forward).
        and byte [cs:mb_flags], 88h
        ret
%endif

; A far address AX:SI made AX':SI' with the same linear address and the largest offset
; room after it, so that a copy from it does not wrap at a segment's end (a block or a
; buffer at xxxx:FFF0 is not copied over xxxx:0000): below 1 MB, SI' below 16; in the
; HMA, where the segment plus the offset's paragraphs pass FFFFh (F800:FFF0, linear
; 107FF0h), AX' FFFFh and SI' the linear address less FFFF0h (8000h), which leaves
; room to the HMA's end, the last byte real mode reaches. Every other register kept.
fnorm:
        push bx
        mov bx, si
        shr bx, 4
        add bx, ax
        jc .hma
        mov ax, bx
        and si, 0Fh
        pop bx
        ret
.hma:   shl bx, 4                       ; BX: the paragraphs past 10000h, at most 0FFEh
        and si, 0Fh
        add si, bx
        add si, 10h                     ; linear less FFFF0h: (10000h + BX) * 16 + SI - FFFF0h
        mov ax, 0FFFFh
        pop bx
        ret

%if RDCU_API_V09
; AX:SI normalized, CX a nonzero copy length up to RDCU_INFO_BYTES.
; DI selects the first protected paragraph relative to staging. Request frames
; can use public staging, but INFO copies protect the whole reservation.
; Legacy callers can use DOS UMBs and HMA outside this range.
api_status_span:
        cmp si, 16
        jb .below_hma
        ; The last HMA byte must fit at FFFFh:FFFFh without wrapping
        ; into the last conventional or upper-memory paragraph.
        lea di, [si-1]
        add di, cx
        ret
.below_hma:
        cmp word [cs:stage_seg], 0
        jz .out
        add di, [cs:stage_seg]
        sub di, ax
        jbe .at_or_after
        cmp di, (RDCU_INFO_BYTES + 14) / 16
        ja .out
        shl di, 4
        sub di, si
        cmp di, cx
        ret
.at_or_after:
        push edi                        ; legacy entry saves only the caller's DI
        movzx edi, ax
        shl edi, 4
        cmp edi, [cs:api_shell_hi]
        pop edi
.out:   ret
%endif

; RDCU_FN_INFO while the gate is closed or the driver stands aside: the answer the
; image last kept, up to the caller's buflen, its state byte the public block's
api_kept_info:
        push eax
        push ecx
        mov eax, [cs:api_blk+RDCU_REQ_ARG0]
        or eax, [cs:api_blk+RDCU_REQ_ARG1]
        or eax, [cs:api_blk+RDCU_REQ_ARG2]
        or eax, [cs:api_blk+RDCU_REQ_RSV]
        jnz .badarg
        mov ecx, [cs:api_blk+RDCU_REQ_BUFLEN]
        mov eax, [cs:api_blk+RDCU_REQ_BUF]
        test eax, eax
        jz .small
        jecxz .small
        cmp ecx, RDCU_INFO_BYTES
        jbe .n
        xor ecx, ecx
        mov cl, RDCU_INFO_BYTES
.n:     mov si, ax
        shr eax, 16
        call fnorm
%if RDCU_API_V09
        xor di, di
        call api_status_span
        jc .overlap
%endif
        mov [cs:api_blk+RDCU_REQ_RETLEN], ecx
        mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_OK
        mov es, ax
        mov di, si
        push cs
        pop ds
        mov si, api_kept
        push di
        cld
        rep movsb
        pop di
        cmp byte [cs:api_blk+RDCU_REQ_RETLEN], RDCU_INFO_STATE
        jbe .x
        mov al, [cs:pb_st]
        mov [es:di+RDCU_INFO_STATE], al
        jmp .x
%if RDCU_API_V09
.overlap:
        mov ax, RDCU_E_BADARG
        jmp short .refused
%endif
.small: mov ax, RDCU_E_SMALL
        mov ecx, RDCU_INFO_BYTES        ; what would do
        jmp short .put
.badarg: mov ax, RDCU_E_BADARG
.refused:
        xor ecx, ecx
.put:   mov [cs:api_blk+RDCU_REQ_STATUS], ax
        mov [cs:api_blk+RDCU_REQ_RETLEN], ecx
.x:     pop ecx
        pop eax
        ret
