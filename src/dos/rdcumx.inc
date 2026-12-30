; rdcumx.inc - RDCUDOS.SYS: the driver's interface on INT 2Fh, its first two functions
; (design record 0006, section 3), for the Windows 3.x mouse driver of real and standard
; mode (src/mouse/rdcumous.asm).
;
; Adapted from WINUSB 1.2's src/dos/winstor.asm (its int2f, the lines of .ours for AL 00h
; and 03h), at https://github.com/ages2001/WINUSB, commit
; 931b07fed072d1234be0c9c70c0760d43a746722, which carries no notice of its own; held to
; it by scripts/arrival/dos-ranges.json. Included by rdcures.inc, resident.
;
; The multiplex id is not fixed: rdcuinit.inc's rdcu_mx_find takes the first of C0h to
; FFh that no one answers (WINUSB's fixed D3h to D5h passed over), as roadmap question 24
; decided, and rdcu_int2f comes here for that id. A caller finds the driver by asking
; each id in turn for the installation answer below.
;
;   AL 00h  installation check: AL FFh, BX 'RD' and CX 'CU' (the bytes R D C U in
;           memory order), DX the API version, and ES:DI the RDCB public block
;           (rdcucall.inc), which records the offset and layout of the mouse block
;   AL 03h  the mouse driver's mode, WINUSB's bits: BL bit 0 4-byte wheel packets, bit
;           1 the mouse driver reads the auxiliary port, bit 2 it reads the mailbox
;           (CBF_MBOX, by which the image fills the mailbox, record 0003, section 6);
;           and, record 0006, bit 3: a PS/2 mouse read through the BIOS into the
;           mailbox beside the USB mouse; AX 0. What was set before is put back at
;           the mode's end (BL bit 2 clear)
;           A start while the mode is on, or BL 0 while it is off, is refused: AX 1,
;           nothing changed (record 0006, change M9)
;   AL 04h  serial staging discovery in 0.12 (design record 0016, section 14.4)
;   AL 05h  RDCU_AL_BOOT, the link to the Windows 9x boot VxD, answered by the resident
;           shell alone (design record 0051, section 6; rdcuwbsh.inc, wb_al_boot)
;   other   nothing done, the registers as they came (task 1.9 adds functions)
rdcu_mx:
.ours:
        cmp al, 00h
        jne .n1
        mov al, 0FFh
        call pb_sync                    ; the public block's id, segment and state (rdcucall.inc)
        mov bx, RDCU_MX_BX
        mov cx, RDCU_MX_CX
        mov dx, RDCU_API_VERSION
        push cs
        pop es
        mov di, pb
        iret
.n1:    cmp al, 01h
        jne .stage
        jmp rdcu_api                    ; the call (rdcucall.inc)
.stage:
%if RDCU_API_V09
        cmp al, RDCU_AL_SER_STAGE
        jne .n3
        mov al, 0FFh
        mov bx, RDCU_MX_BX
        mov cx, RDCU_MX_CX
        mov dx, [cs:stage_seg]
        iret
%endif
.n3:    cmp al, 03h                     ; BL bit 0: 4-byte wheel packets, bit 1: the mouse driver reads the aux
        jne .n4                         ; port, bit 2: the mouse driver reads the mouse mailbox
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .r3n
        ; Record 0049 section 5.2. BIOS capture can serve the Windows
        ; mailbox while the USB gate is closed. An acquire is refused only
        ; while the controllers are being handed to Windows' enhanced mode
        ; (outside the hand-over's own calls) or stopped for an APM event;
        ; a release is never refused here.
%if RDCU_API_V09
        test bl, 4
        jz .r3save
        cmp byte [cs:stop_run], 0
        jne .r3n
        cmp byte [cs:ho_on], 0
        je .r3save
        cmp byte [cs:ho_pass], 0
        je .r3n
.r3save:
%endif
        call mx_save                    ; what was set before the Windows mouse driver's mode, kept
        jc .r3n                         ; a start within the mode, or an end with none: refused
        and word [cs:cb+CB_FLAGS], ~(CBF_WHEEL4 | CBF_AUXWIN | CBF_MBOX)
        test bl, 4
        jz .r3a
        or word [cs:cb+CB_FLAGS], CBF_MBOX
.r3a:
        test bl, 1
        jz .r3
        or word [cs:cb+CB_FLAGS], CBF_WHEEL4
.r3:    test bl, 2
        jz .r3b
        or word [cs:cb+CB_FLAGS], CBF_AUXWIN
.r3b:   call mx_mode                    ; the mode's start, or its end with what was kept put back
        xor ax, ax
        iret
.n4:
%ifdef RDCU_WB_LINK
        cmp al, RDCU_AL_BOOT            ; record 0051, section 6: never entering the image
        je wb_al_boot
%endif
        mov ax, 0FFFFh                  ; any other function: nothing done
        iret
.r3n:   mov ax, 1                       ; refused: nothing changed
        iret

; Record 0006, section 3, changes M6 and M7 (written new). The Windows mouse driver's
; mode starts with function 03h and BL bit 2 (it reads the mailbox) and ends with BL bit
; 2 clear; WINUSB's lines above set the flags as BL says. At the start (mx_save, before
; them) the three flags they set and the wheel word are kept, and (mx_mode, after them)
; CBF_WINMBOX is set, by which the image gives a USB mouse's motion to the mailbox alone
; (rdcukq.c, ps2_flush), and with BL bit 3 a PS/2 mouse is read through the BIOS into the
; mailbox (rdcups2.inc). At the end the PS/2 mouse is given back and the flags and the
; wheel word put back as they were kept, so that a DOS program that had reset the INT 33h
; provider before Windows finds the mailbox filled again after it.
; Change M9: no nesting. A start (BL bit 2) while the mode is on, or a call with BL 0
; while it is off (an end with no start, which would clear the flags a DOS program set),
; is refused with CF set, and function 03h answers AX 1 having changed nothing.
mx_save:
        push ax
        pushf
        cli
        mov ax, [cs:cb+CB_FLAGS]
        test bl, 4
        jz .end
        test ax, CBF_WINMBOX
        jnz .no
        and ax, CBF_WHEEL4 | CBF_AUXWIN | CBF_MBOX
        mov [cs:mx_kflags], ax
        mov ax, [cs:mq_wheelctl]
        mov [cs:mx_kwheel], ax
        jmp .ok
.end:   test ax, CBF_WINMBOX
        jnz .ok
        test bl, 3
        jz .no
.ok:    popf
        pop ax
        clc
        ret
.no:    popf
        pop ax
        stc
        ret
mx_mode:
        push ax
        pushf
        cli
        test bl, 4
        jz .end
        test word [cs:cb+CB_FLAGS], CBF_WINMBOX
        jnz .x
%if RDCU_API_V09
        push eax
        push ds
        push cs
        pop ds
        call ptr_clear_claim
        call m33_fence
        mov byte [ptr_res+RDCU_PTR_RES_ROUTE], RDCU_PTR_ROUTE_WINDOWS_READER_OWNED
        pop ds
        pop eax
%endif
        or word [cs:cb+CB_FLAGS], CBF_WINMBOX
        popf
%if RDCU_API_V09
        cmp byte [cs:ptr_res+RDCU_PTR_RES_AUX_COMMITTED], 0
        jne .y
%endif
        test bl, 8
        jz .y
        call ps2_take
        jmp .y
.end:   test word [cs:cb+CB_FLAGS], CBF_WINMBOX
        jz .x
        popf
        call ps2_give
        pushf
        cli
        mov ax, [cs:cb+CB_FLAGS]
        and ax, ~(CBF_WHEEL4 | CBF_AUXWIN | CBF_MBOX | CBF_WINMBOX)
        or ax, [cs:mx_kflags]
        mov [cs:cb+CB_FLAGS], ax
        mov ax, [cs:mx_kwheel]
        mov [cs:mq_wheelctl], ax
%if RDCU_API_V09
        ; The reader change (record 0049, section 3): unread motion, latches and DOS's
        ; counts are dropped and its buttons seeded from what is held. A built-in reader
        ; admitted before the mode stays admitted (record 0006, M6): the release restores
        ; the saved flags (record 0049, section 5.2). The saved wheel policy stands.
        call m33_fence
        test word [cs:mx_kflags], CBF_MBOX
        jz .route
        mov al, [cs:mb_btn]
        and al, 7
        mov ah, al
        mov [cs:m33_btn], ax
        or word [cs:cb+CB_FLAGS], CBF_MBOX
.route: mov al, [cs:ptr_res+RDCU_PTR_RES_AUX_COMMITTED]
        and al, 1                       ; 2, nobody's port, is standalone
        mov [cs:ptr_res+RDCU_PTR_RES_ROUTE], al  ; 0 standalone, 1 combined software
%endif
.x:     popf
.y:     pop ax
        ret
mx_kflags       dw 0                    ; the flags kept at the mode's start
mx_kwheel       dw 0                    ; the wheel word kept at the mode's start
