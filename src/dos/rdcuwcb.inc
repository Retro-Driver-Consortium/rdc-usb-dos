; rdcuwcb.inc - RDCUDOS.SYS: the sound bridge's answer on INT 2Fh D4h, as USBWIN gives
; it, for AUDIOWIN and WINAUDIO installed separately, and the sound helpers kept outside
; the shell (design record 0035, sections 3 and 14.7).
;
; Written new in rdc-usb-dos; no line of USBWIN's, WINUSB's or WINAUDIO's code is in it,
; but for INIT's link to WINAUDIO.SYS loaded first, adapted from WINUSB's br_link.
; The block's offsets are the public WINAUDIO project's src/inc/winapi.h (struct wincb,
; struct winbridge, WIN_MAGIC, WIN_BROFF, OPT_USB), read as a layout. Included twice by
; rdcudos.asm: in the resident part, and with WCB_INIT_PART defined in the part INIT
; discards.
;
; INIT (wcb_init) asks D400h through the chain, then makes one paragraph-aligned
; allocation of its own: the 144-paragraph block (when no other program answered) and
; the helpers' paragraphs, as an upper memory block from the XMS driver outside the EMS
; page frame, or after the shell's resident end. INIT's last step (wcb_place, which lies
; beyond that memory) fills the block and copies the helpers there. The helpers are
; position-independent and reach the shell's data through FS: the read of the UMB link
; on a sound open (wh_memory) and the probe for another answerer in front (wh_chk).

%ifndef WCB_INIT_PART
WCB_PARAS       equ 144
WCB_MAGIC       equ 42433357h           ; WIN_MAGIC, 'WINCB'
WCB_VERSION     equ 0120h
WCB_SIZE        equ 2048
WCB_FLAGS       equ 000Ah               ; CBF_DOSCORE | CBF_USB, as RDCUWAPI.COM's shadow
WCB_OPT_USB     equ 0001h
WCB_BROFF       equ 2272                ; WIN_BROFF: struct winbridge
WCB_WBRG        equ 47524257h           ; 'WBRG'
WCB_ANSWER_BX   equ 3357h

wcb_seg         dw 0                    ; the block's segment, offset 0
wcb_hmem        dw 0, 0                 ; the helpers: wh_memory, far; segment 0 none
wcb_hchk        dw 0, 0                 ; wh_chk, far
wcb_fill        db 0                    ; INIT's return places the memory: bit 0 the helpers, bit 1 the block
wcb_last        dd 0                    ; st_irq0 at the last probe
wcb_win         db 0                    ; Windows runs (1605h to 1606h): 1 enhanced mode, 2 standard

; INT 2Fh AX D400h, from rdcu_int2f
wcb_answer:
        cmp byte [cs:wcb_st], 1
        jne .down
        ; With WINAUDIO/AUDIOWIN loaded, its WINSOUND.DRV takes this answer for a driver
        ; it plays through and lists devices that never come: none then for Windows' own
        ; machine. A DOS box is answered, and so is all of Windows without it.
        cmp byte [cs:wcb_win], 0
        je .say
        cmp byte [cs:wcb_win], 2        ; standard mode: who asks cannot be told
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
        cmp bx, WCB_ANSWER_BX
.noaud: pop es
        pop di
        pop dx
        pop cx
        pop bx
        pop ax
        je .down
.say:
        mov al, 0FFh
        mov bx, WCB_ANSWER_BX
        mov es, [cs:wcb_seg]
        xor di, di
        iret
.down:  jmp far [cs:old2f]

; A sound open on the request path, DOS idle (rdcucall.inc)
aud_memory:
        cmp word [cs:wcb_hmem+2], 0
        je .r
        push fs
        push cs
        pop fs
        call far [cs:wcb_hmem]
        pop fs
.r:     ret

; do_poll, on the private stack: not while the shell's interface is entered
wcb_chk:
        cmp byte [cs:wcb_st], 1
        jne .r
        cmp byte [cs:api_busy], 0
        jne .r
        push fs
        push cs
        pop fs
        call far [cs:wcb_hchk]
        pop fs
.r:     ret

%else

; EDX: the EMS page frame's linear address, 0 where no EMS manager gives one.
; DS and ES kept; AX, BX and EDX changed. Read once at INIT: a V86 memory manager is
; loaded before this driver or not at all (rdcudos.asm, VCPI at INIT).
ems_frame:
        push ds
        push es
        xor dx, dx
        mov ds, dx
        mov es, [67h * 4 + 2]
        xor edx, edx
        cmp dword [es:0Ah], 'EMMX'
        jne .r
        cmp dword [es:0Eh], 'XXX0'
        jne .r
        mov ah, 41h
        int 67h
        test ah, ah
        jnz .r
        movzx edx, bx
        shl edx, 4
.r:     pop es
        pop ds
        ret

WCBH_PARAS      equ (wcbh_end - wcbh_start + 15) >> 4

; INIT, on its success path, before the break address is given. DS = CS.
wcb_low_end     dw 0                    ; conventional bridge end, zero for an upper allocation
wcb_hpend       dw 0                    ; the helpers' segment until wcb_place gives it; before its first use,
                                        ; which keeps every assembly pass the same size
wcb_init:
        ; With /NOSND there is no bridge block and no driver is answered, but a sound
        ; driver's V86 monitor already there is still taken down for the gate (wcb_place).
        test byte [cs:p_own], SW_NOSND
        jz .on
        mov byte [cs:wcb_fill], 4       ; the peer's monitor only
        ret
.on:    pushad
        push es
        call ems_frame
        mov [cs:aud_ems], edx
        mov si, WCBH_PARAS
        mov ax, 0D400h
        xor bx, bx
        xor cx, cx
        xor di, di
        mov es, di
        int 2Fh
        cmp al, 0FFh
        jne .free
        cmp bx, WCB_ANSWER_BX
        jne .free
        mov byte [cs:wcb_st], 3         ; logged by the image at its first pass
        jmp .ask
.free:  add si, WCB_PARAS
.ask:   mov ah, 10h
        mov dx, si
        call far [cs:xmsentry]
        cmp ax, 1
        jne .low
        mov edx, [cs:aud_ems]
        test edx, edx
        jz .have
        movzx eax, bx
        shl eax, 4
        movzx ecx, si
        shl ecx, 4
        add ecx, eax
        cmp ecx, edx
        jbe .have
        add edx, 10000h
        cmp eax, edx
        jae .have
        mov dx, bx                      ; inside the page frame: given back
        mov ah, 11h
        call far [cs:xmsentry]
.low:   mov bx, [cs:res_end]
        add bx, 15
        and bx, 0FFF0h
        mov ax, si
        shl ax, 4
        add ax, bx
        mov [cs:wcb_low_end], ax
        movzx eax, ax
        add eax, [cs:drv_lin]
        mov [cs:api_shell_hi], eax
        shr bx, 4
        mov ax, cs
        add bx, ax
.have:  cmp byte [cs:wcb_st], 3
        je .helpers
        mov [cs:wcb_seg], bx
        movzx eax, bx
        shl eax, 4
        mov [cs:wcb_lin], eax
        mov byte [cs:wcb_fill], 2       ; answering (wcb_st 1) only once wcb_place has filled it
        add bx, WCB_PARAS
.helpers:
        ; Only the offsets here. The segments, and wcb_st 1, are given by wcb_place after the
        ; copy: INIT runs with interrupts on, and a poll from INT 08h or INT 70h in between
        ; (do_poll, wcb_chk) would otherwise call memory that holds no helper yet.
        mov word [cs:wcb_hmem], wh_memory - wcbh_start
        mov word [cs:wcb_hchk], wh_chk - wcbh_start
        mov [cs:wcb_hpend], bx
        or byte [cs:wcb_fill], 1
        pop es
        popad
        ret

; INIT's return (init_ret): the block zeroed and filled, the helpers copied, then back
; to the request routine on the resident stack. This code lies beyond any memory placed
; after the resident end. The check protects the data at wcb_low_end and
; wcb_hpend as well as the code and the helper source that follow.
wcb_place:
        cmp byte [cs:wcb_fill], 0
        je near .ret
        cld
        test byte [cs:wcb_fill], 4
        jz .block
        push cs
        pop ds
        jmp .peer
.block: test byte [cs:wcb_fill], 2
        jz .copy
        mov es, [cs:wcb_seg]
        xor di, di
        xor ax, ax
        mov cx, WCB_PARAS * 8
        rep stosw
        mov dword [es:0], WCB_MAGIC
        mov word [es:4], WCB_VERSION
        mov word [es:6], WCB_SIZE
        mov word [es:12], WCB_FLAGS
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .nousb
        mov word [es:20], WCB_OPT_USB
.nousb: mov [es:34], cs
        mov word [es:36], 0D4h
        mov dword [es:WCB_BROFF], WCB_WBRG
.copy:  push cs
        pop ds
        mov es, [cs:wcb_hpend]
        mov si, wcbh_start
        xor di, di
        mov cx, wcbh_end - wcbh_start
        rep movsb
        mov ax, es                      ; published only now that the helpers and the block are
        mov [cs:wcb_hmem+2], ax         ; in place: the segments first, the answer last
        mov [cs:wcb_hchk+2], ax
        test byte [cs:wcb_fill], 2
        jz .done
        mov byte [cs:wcb_st], 1
        ; WINAUDIO.SYS loaded before this driver has looked and found nobody: its control
        ; block is asked for (INT 2Fh D500h) and the two are linked, each peer field naming
        ; the other's block, as WINAUDIO links to this driver where it starts second.
        ; Adapted from WINUSB 1.2's src/dos/winstor.asm, br_link (docs/legal-provenance.md).
.peer:  push es
        mov ax, 0D500h
        xor bx, bx
        xor di, di
        mov es, di
        int 2Fh
        cmp al, 0FFh
        jne .nopeer
        cmp bx, WCB_ANSWER_BX
        jne .nopeer
        mov ax, es
        test ax, ax
        jz .nopeer
        ; Loaded under the peer's own V86 monitor (the VCPI switch set up at INIT and a
        ; bare IRET at INT 67h, which is served only by a monitor that traps it): the
        ; server is that monitor. vcpi_ok is not read here: the bridge's zeroes may lie
        ; over it
        cmp byte [cs:gate_vcpi], 0
        je .link
        push eax
        push bx
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [67h*4]
        test eax, eax
        jz .other
        mov ds, [67h*4+2]
        mov bx, ax
        cmp byte [bx], 0CFh
        jne .other
        ; and it is the peer's own: within 64 KB of the block the peer answered with
        push edx
        movzx ebx, bx
        mov dx, ds
        movzx edx, dx
        shl edx, 4
        add edx, ebx
        mov bx, es
        movzx ebx, bx
        shl ebx, 4
        sub edx, ebx
        movzx ebx, di
        sub edx, ebx
        add edx, 65536
        cmp edx, 20000h
        pop edx
        jae .other
        mov [cs:vm_vec0], eax
        mov byte [cs:vm_mon], 2
.other: pop ds
        pop bx
        pop eax
.link:  test byte [cs:p_own], SW_NOSND ; no bridge to link
        jnz .nopeer
        mov ds, [cs:wcb_seg]
        pushf
        cli                             ; a poll sees a whole pointer or none
        mov [WCB_BROFF+4], di
        mov [WCB_BROFF+6], es
        mov word [es:di+WCB_BROFF+4], 0
        mov [es:di+WCB_BROFF+6], ds
        popf
.nopeer:
        pop es
.done:  mov byte [cs:wcb_fill], 0
.ret:   popad
        pop es
        pop ds
        ret
                times 0 - ((resident_end + 15 + (WCB_PARAS + WCBH_PARAS) * 16) > wcb_low_end) db 0

; ---- the helpers, copied to their own memory: no CS-relative data, FS the shell's
wcbh_start:

; Record 0035, section 3. The conventional chain's last block (DOS's link block at
; 9FFFh where there are upper blocks) is found with the chains unlinked; linking them
; must turn it into an 'M' whose successor lies above conventional memory.
wh_memory:
        pushad
        push ds
        push es
        mov dword [fs:aud_umb], 0
        mov ax, 5802h
        int 21h
        jc .done
        cmp al, 1
        ja .done
        push ax
        xor ebx, ebx
        test al, al
        jz .walk
        call .link
        jc .restore
.walk:  xor ax, ax
        mov ds, ax
        mov di, [413h]
        cmp di, 640
        ja .restore
        shl di, 6
        lds si, [fs:lol_ptr]
        mov dx, [si-2]
.next:  cmp dx, 50h
        jb .restore
        cmp dx, di
        jae .restore
        mov es, dx
        mov cx, dx
        inc cx
        add cx, [es:3]
        jc .restore
        cmp byte [es:0], 'Z'
        je .last
        cmp byte [es:0], 'M'
        jne .restore
        cmp cx, di
        ja .restore
        mov dx, cx
        jmp .next
.last:  push dx
        push cx
        mov bx, 1
        call .link
        pop cx
        pop dx
        jc .restore
        mov es, dx
        cmp byte [es:0], 'M'
        jne .restore
        cmp cx, di
        jb .restore
        movzx ecx, cx
        shl ecx, 4
        jmp .save
.restore:
        xor ecx, ecx
.save:  pop bx
        xor bh, bh
        push ecx
        call .link
        pop ecx
        jnc .keep
        xor ecx, ecx
.keep:  mov [fs:aud_umb], ecx
.done:  pop es
        pop ds
        popad
        retf
.link:  mov ax, 5803h
        int 21h
        ret

; Record 0035, section 14.7. Another answerer in front (USBWIN loaded later) is found
; by D400h answering with a block not this driver's.
wh_chk:
        cmp byte [fs:ho_on], 0
        jne .r
        push eax
        mov eax, [fs:st_irq0]
        sub eax, [fs:wcb_last]
        cmp eax, 18
        jb .x
        mov eax, [fs:st_irq0]
        mov [fs:wcb_last], eax
        pushad
        push ds
        push es
        mov ax, 0D400h
        xor bx, bx
        xor cx, cx
        xor di, di
        mov es, di
        int 2Fh
        cmp al, 0FFh
        jne .k
        cmp bx, WCB_ANSWER_BX
        jne .k
        mov ax, es
        cmp ax, [fs:wcb_seg]
        jne .lost
        test di, di
        jz .k
.lost:  mov byte [fs:wcb_st], 2         ; the hook stops answering; the image releases
.k:     pop es
        pop ds
        popad
.x:     pop eax
.r:     retf
wcbh_end:

%endif
