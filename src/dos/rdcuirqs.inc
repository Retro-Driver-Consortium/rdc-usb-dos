; rdcuirqs.inc - RDCUDOS.SYS: a controller's interrupt on an admitted line, the
; shell's part (design record 0004, stage 4: sections 5.5 to 5.7, 5.10 and 14).
;
; Written new in rdc-usb-dos; not from WINUSB. WINUSB 1.2's stubs and irq_common
; (winstor.asm 2253-2361 at 931b07f) were read for the steps and are not carried as
; text: their decisions differ here at every step but the stack switch (a call
; refused is held, not chained; a spurious interrupt on line 7 or 15; the allowance;
; the line's state in a block the image writes), record 0004, section 14.5.
;
; Included by rdcudos.asm as the last part of the resident part, from irq_part to
; resident_end (record 0004, section 14.9): the switch /IRQ (rdcuinit.inc,
; rdcu_switches) sets SW_IRQ in p_own, rdcu_params hands irq_blk's linear address to
; the image in p_irq_lin, INIT calls rdcu_irq_hook after planning where /IRQ was given, and the
; restarts the shell sees (rdcu_restart_watch, rdcu_int19 in rdcures.inc) call
; rdcu_irq_shletgo through rdcu_irq_end. Without /IRQ the driver stays resident only
; up to irq_part, so nothing here is kept: the image reads the block only with
; RDCU_SW_IRQ (rdcuusb.c, irq_plan), and rdcu_irq_end calls nothing (irq_kept 0).
;
; What it needs of the resident part (rdcudos.asm, rdcures.inc): busy, irq_onstk,
; irq_ss, irq_sp, irq_stack_top, rdcu_timed, dos_safe, kq_drain, req_dos,
; req_i13, have_tsc, st_khz, st_last, RDCU_E_TIMER.
;
; The block irq_blk is laid out as rdcuirq.h's struct rdcu_irq_block; the image
; writes line states with interrupts off, as does the stub for a shared hold.
; Exclusive holds mask the PIC as before. Shared holds quiet the PCI pins and
; publish HELD after ending PIC service (record 0004, section 16).

RDCU_TA_IRQ     equ 9                   ; rdcutest.h
RDCU_TR_CLAIMED equ 32
IRQ_MS          equ 14                  ; the allowance of a tick, as the faster poll's (record 0004, section 5.9)
IRQ_MAXN        equ 4                   ; without a counter, calls a tick
IS_HOOKED       equ 2                   ; rdcuirq.h, RDCU_IS_
IS_LIVE         equ 3
IS_GIVENUP      equ 4
IS_HANDED       equ 5
IS_HELD         equ 6
IS_OWED         equ 7
IH_REQ          equ 1                   ; rdcuirq.h, RDCU_IH_
IH_DOS          equ 2
IH_ALLOW        equ 4
IH_REFUSED      equ 8
IH_GATE_FAILED  equ 16
IH_OWED_MASKED  equ 32
IH_OWED_OPEN    equ 64
IRQ_HOLD_TICKS  equ 18                  ; RDCU_IRQ_HOLD_TICKS in rdcuirq.h
IL_STATE        equ 0                   ; struct rdcu_irq_line
IL_HELD         equ 1
IL_VEC          equ 3
IL_OLD          equ 4
IL_TAKEN        equ 8
IL_SPUR         equ 12
IL_CHAIN        equ 16
IL_HOLDS        equ 20
IL_REFUSED      equ 24
IL_HTICK        equ 28
IB_WANTED       equ 4                   ; struct rdcu_irq_block
IB_CASC         equ 8
IB_SHARED       equ 12
IB_LINE         equ 16
IB_ACTIVE       equ IB_LINE + 16 * 32
IB_BDF          equ IB_ACTIVE + 16
IB_GATED        equ IB_BDF + 8 * 2
IB_KEEP_CASC    equ IB_GATED + 16
IB_ADMITTED     equ IB_KEEP_CASC + 4
IB_HOLD_GATES   equ IB_ADMITTED + 16
IB_STOPPED      equ IB_HOLD_GATES + 16

irq_part:                               ; the resident part ends here without /IRQ
                align 4
irq_blk:        dd 35524955h, 0, 0, 0   ; RDCU_IRQ_MAGIC, wanted, casc, shared
                times 16 * 32 db 0
                times 16 db 0           ; active BDF slots per line
                times 8 dw 0            ; BDF slots
                times 16 db 0           ; gated BDF slots per line
                dd 0                    ; a shared slave line needs the cascade
                times 16 db 0           ; admitted BDF slots per line
                times 16 db 0           ; HOLD-owned subset of the gated BDF slots
                dd 0                    ; lines with source masks proven by the stop
irq_used        dd 0                    ; counter ticks of this BIOS tick's interrupt calls
irq_allow       dd 0                    ; IRQ_MS in counter ticks, once st_khz is known
irq_tick        dw 0                    ; the BIOS tick they are counted in
irq_n           db 0                    ; calls this tick, without a counter

; one stub a line: BX the line, then irq_common; CF set on return: chain to the
; vector as found, which gets the interrupt's own frame
%macro IRQSTUB 1
irqs%1: pushf
        push bx
        mov bx, %1
        call irq_common
        pop bx
        jc .chain
        popf
        iret
.chain: popf
        jmp far [cs:irq_blk + IB_LINE + %1 * 32 + IL_OLD]
%endmacro
%assign i 0
%rep 16
IRQSTUB i
%assign i i + 1
%endrep
IRQSTUB_BYTES   equ irqs1 - irqs0       ; each stub's (rdcu_rst_unhook, rdcures.inc)
irq_stubs:
                times -(((irq_stubs - irqs0) != 16 * IRQSTUB_BYTES) & 1) db 0
%assign i 0
%rep 16
        dw irqs %+ i
%assign i i + 1
%endrep

; BX = the line, interrupts off (an interrupt gate in real mode, or the memory
; manager's reflection). CF set: chain; clear: return (the end of interrupt sent
; where one is owed).
irq_common:
        push eax
        push si
        push dx
        mov si, bx
        shl si, 5
        add si, irq_blk + IB_LINE
        ; 1. spurious (section 5.6, step 1): line 7 or 15 with its in-service bit clear
        cmp bl, 7
        jne .n15
        mov al, 0Bh                     ; OCW3: the in-service register on the next read
        out 20h, al
        in al, 20h
        mov ah, al
        mov al, 0Ah                     ; and back to the request register on the next read
        out 20h, al
        test ah, 80h
        jnz .real
        inc dword [cs:si+IL_SPUR]
        jmp .ret                        ; no end of interrupt
.n15:   cmp bl, 15
        jne .real
        mov al, 0Bh
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah
        out 0A0h, al
        test ah, 80h
        jnz .real
        inc dword [cs:si+IL_SPUR]
        mov al, 20h
        out 20h, al                     ; the cascade's only
        jmp .ret
        ; 2. the line's state: not delivered by this driver, the chain alone
.real:  cmp byte [cs:si+IL_STATE], IS_LIVE
        je .live
        cmp byte [cs:si+IL_STATE], IS_OWED
        je .owed
        cmp byte [cs:si+IL_STATE], IS_HELD
        jne .notours
        mov al, 2
        call irq_pci
        jnc .notours
        mov al, 1
        call irq_pci
        jc .gate_failed
        call irq_eoi_shared
        jmp .ret
.owed:  bt [cs:irq_blk+IB_SHARED], bx
        jnc .owed_excl
        mov al, 2                      ; a refused PCI gate can still assert
        call irq_pci
        jnc .notours
        jmp .admit
.owed_excl:
        cmp byte [cs:si+IL_HELD], IH_OWED_OPEN
        je .admit
        jmp .notours
.live:  inc dword [cs:si+IL_TAKEN]
        bt [cs:irq_blk+IB_SHARED], bx
        jnc .admit
        xor al, al
        call irq_pci
        jnc .notours                   ; no RDC pin is asserting, even if DOS is busy
.admit:
        ; 3. can the image be entered now (section 5.6, step 3)
        mov dl, IH_REQ
        cmp dword [cs:req_dos], 0       ; a request loop between its calls (rdcu_req_run)
        jne .hold
        cmp dword [cs:req_i13], 0
        jne .hold
        mov dl, IH_DOS
        call dos_safe
        jc .hold
        mov dl, IH_ALLOW
        call irq_spent
        jc .hold
        ; 4. the call; a refusal holds the RDC delivery
        mov dl, IH_REFUSED
        call irq_call
        cmp eax, -1
        je .refused
        test eax, RDCU_TR_CLAIMED
        jnz .claimed
        cmp byte [cs:si+IL_STATE], IS_OWED
        je .owed_chain
        bt [cs:irq_blk+IB_SHARED], bx
        jnc .notours
        call irq_eoi_shared
        jmp .ret
.claimed:
        ; 5. claimed: the device is quiet, the end of interrupt sent
        call irq_eoi
        jmp .ret
.gate_failed:
        mov byte [cs:si+IL_HELD], IH_GATE_FAILED
        mov byte [cs:si+IL_STATE], IS_GIVENUP
.notours:
        inc dword [cs:si+IL_CHAIN]
.chain: pop dx
        pop si
        pop eax
        stc
        ret
.refused:
        inc dword [cs:si+IL_REFUSED]
        ; held (section 5.7): masked, ended, kept; the image serves it at its next
        ; poll from the poll path and unmasks it
.hold:  cmp byte [cs:si+IL_STATE], IS_OWED
        je .owed_chain
        bt [cs:irq_blk+IB_SHARED], bx
        jnc .exclusive
        mov al, 1
        call irq_pci
        jc .gate_failed
        mov [cs:si+IL_HELD], dl
        inc dword [cs:si+IL_HOLDS]
        mov eax, [cs:st_irq0]
        mov [cs:si+IL_HTICK], eax
        call irq_eoi_shared            ; a peer still asserting is delivered again
        mov byte [cs:si+IL_STATE], IS_HELD
        mov byte [cs:irq_pend], 1
        jmp .ret
.owed_chain:
        ; IRQ0 still counts when image entry is blocked. Leave the EOI
        ; to the chain and mask an uncontained pin at the hold bound.
        cmp byte [cs:si+IL_HELD], IH_OWED_MASKED
        je .notours
        mov eax, [cs:st_irq0]
        sub eax, [cs:si+IL_HTICK]
        cmp eax, IRQ_HOLD_TICKS
        jb .notours
        call irq_mask
        mov byte [cs:si+IL_HELD], IH_OWED_MASKED
        jmp .notours
.exclusive:
        call irq_mask
        call irq_eoi
        or [cs:si+IL_HELD], dl
        mov byte [cs:irq_pend], 1       ; the next INT 16h polls (poll16)
        inc dword [cs:si+IL_HOLDS]
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [046Ch]
        pop ds
        mov [cs:si+IL_HTICK], ax
        mov word [cs:si+IL_HTICK+2], 0
.ret:   pop dx
        pop si
        pop eax
        clc
        ret

; BX = line, AL = 0 to test active slots, 1 to quiet admitted slots,
; 2 to test admitted slots while HELD.
; CF on return in test mode: a selected function asserts INTx (record 0004,
; sections 3.3, 5.6 and 15). In quiet mode: a gate write was not confirmed.
; The stub and rdcu_irq_shletgo both call with IF
; clear. Preserve CF8h across the whole configuration transaction.
irq_pci:
        pushad
        mov bp, bx
        mov bh, al
        mov cl, [cs:irq_blk+IB_ACTIVE+bp]
        test bh, bh
        jz .slots
        mov cl, [cs:irq_blk+IB_ADMITTED+bp]
.slots: mov ch, 1
        mov si, irq_blk+IB_BDF
        mov dx, 0CF8h
        in eax, dx
        mov edi, eax
        xor bl, bl
.next:  shr cl, 1
        jnc .skip
        movzx eax, word [cs:si]
        shl eax, 8
        or eax, 80000004h
        out dx, eax
        add dx, 4
        in eax, dx
        cmp eax, -1                    ; an absent function has no pin to gate
        je .advance
.present:
        cmp bh, 1
        je .quiet
        and eax, 00080400h
        cmp eax, 00080000h
        jne .advance
        mov bl, 1
        sub dx, 4
        jmp .done
.quiet: test ax, 0400h
        jnz .record
        or ax, 0400h
        out dx, ax                     ; leave the Status half of the dword alone
        in eax, dx                     ; complete the Command write before EOI
        cmp eax, -1
        je .failed
        test ax, 0400h
        jz .failed
        test [cs:irq_blk+IB_GATED+bp], ch
        jnz .advance
        or [cs:irq_blk+IB_HOLD_GATES+bp], ch
.record:
        or [cs:irq_blk+IB_GATED+bp], ch
        jmp .advance
.failed:
        mov bl, 1
.advance:
        sub dx, 4
.skip:  add si, 2
        shl ch, 1
        test cl, cl
        jnz .next
.done:  mov eax, edi
        out dx, eax
        shr bl, 1
        popad
        ret

; BX = the line: masked in its PIC
irq_mask:
        push ax
        push cx
        mov cl, bl
        and cl, 7
        mov ah, 1
        shl ah, cl
        cmp bl, 8
        jae .hi
        in al, 21h
        or al, ah
        out 21h, al
        jmp .x
.hi:    in al, 0A1h
        or al, ah
        out 0A1h, al
.x:     pop cx
        pop ax
        ret

; BX = the line: the end of interrupt, the second PIC first for lines 8 to 15
irq_eoi:
        push ax
        mov al, 20h
        cmp bl, 8
        jb .m
        out 0A0h, al
.m:     out 20h, al
        pop ax
        ret

; BX = the line: OCW2 specific EOI names the input, slave before cascade.
irq_eoi_shared:
        push ax
        mov al, bl
        or al, 60h
        cmp bl, 8
        jb .m
        and al, 67h
        out 0A0h, al
        mov al, 0Bh
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah
        out 0A0h, al
        test ah, ah                     ; leave the cascade in service for an outer slave IRQ
        jnz .done
        mov al, 62h
.m:     out 20h, al
.done:  pop ax
        ret

; CF set when this BIOS tick's interrupt calls have spent the allowance: IRQ_MS
; by the time stamp counter, or IRQ_MAXN calls without one (record 0004, section 5.9)
irq_spent:
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [046Ch]
        pop ds
        cmp ax, [cs:irq_tick]
        je .same
        mov [cs:irq_tick], ax
        mov dword [cs:irq_used], 0
        mov byte [cs:irq_n], 0
.same:  cmp byte [cs:have_tsc], 0
        je .count
        mov eax, [cs:irq_allow]
        test eax, eax
        jnz .have
        mov eax, [cs:st_khz]
        imul eax, eax, IRQ_MS
        mov [cs:irq_allow], eax
.have:  cmp [cs:irq_used], eax
        jae .no
        jmp .yes
.count: cmp byte [cs:irq_n], IRQ_MAXN
        jae .no
.yes:   pop eax
        clc
        ret
.no:    pop eax
        stc
        ret

; BX = the line: the call into the image on the IRQ stack, as do_poll makes the
; timer's; EAX its answer, -1 where it was not made (the image busy, the IRQ stack
; in use, callcore's or the gate's refusal). The keyboard controller's queue
; afterwards, as do_poll (kq_drain keeps interrupts off). The pointing device's
; packets (c2_run) are left to the next ordinary poll: their delivery can turn
; interrupts on and call a program's handler, which the stub must not do before
; its end of interrupt.
irq_call:
        cmp byte [cs:busy], 0
        jne .no
        cmp byte [cs:irq_onstk], 0
        jne .no
        mov byte [cs:irq_onstk], 1
        mov [cs:irq_ss], ss
        mov [cs:irq_sp], sp
        push cs
        pop ss
        mov sp, irq_stack_top
        push ebx
        push ecx
        push edx
        push esi
        push edi
        push ebp
        push ds
        push es
        movzx ebx, bx
        shl ebx, 8
        or ebx, RDCU_TA_IRQ
        mov eax, RDCU_E_TIMER
        call rdcu_timed
        cmp eax, -1
        je .nt
        inc byte [cs:irq_n]
        push eax
        mov eax, [cs:st_last+RDCU_E_TIMER*4]
        add [cs:irq_used], eax
        pop eax
.nt:    call kq_drain
        pop es
        pop ds
        pop ebp
        pop edi
        pop esi
        pop edx
        pop ecx
        pop ebx
        mov ss, [cs:irq_ss]
        mov sp, [cs:irq_sp]
        mov byte [cs:irq_onstk], 0
        ret
.no:    mov eax, -1
        ret

; At INIT's end: each wanted line's vector kept and pointed at its stub, interrupts
; off meanwhile, the line still masked as found; the image unmasks it at its next pass.
rdcu_irq_hook:
        pushf
        cli
        push eax
        push ebx
        push di
        push es
        xor ax, ax
        mov es, ax
        xor ebx, ebx                    ; BT takes all 32 bits as the bit's number
.l:     bt dword [cs:irq_blk+IB_WANTED], ebx
        jnc .n
        mov di, bx
        cmp bl, 8
        jb .lo
        add di, 70h - 8 - 8
.lo:    add di, 8
        shl di, 2                       ; the vector's address
        push si
        mov si, bx
        shl si, 5
        add si, irq_blk + IB_LINE
        mov eax, [es:di]
        mov [cs:si+IL_OLD], eax
        push bx
        shl bx, 1
        mov ax, [cs:irq_stubs+bx]
        pop bx
        mov [es:di], ax
        mov [es:di+2], cs
        mov byte [cs:si+IL_VEC], 1
        mov byte [cs:si+IL_STATE], IS_HOOKED
        pop si
.n:     inc bx
        cmp bx, 16
        jb .l
        pop es
        pop di
        pop ebx
        pop eax
        popf
        ret

; After the image's stop, put back only vectors whose source masks the
; image proved. Return CF set if a connected vector lacks that proof.
; INT 19h has no POST: force masks on the other inputs before restoring
; their vectors so DOS can overwrite the stubs (record 0004, section 17).
rdcu_irq_shletgo:
        pushf
        clc
        jmp short rdcu_irq_shrelease
rdcu_irq_shforce:
        pushf
        stc
rdcu_irq_shrelease:
        cli
        push eax
        push bx
        push di
        push si
        push es
        mov di, 0
        adc di, 0                        ; remember whether masking is allowed
        xor bx, bx
        mov es, bx
.check: mov si, bx
        shl si, 5
        cmp byte [cs:si+irq_blk+IB_LINE+IL_VEC], 0
        je .next
        bt [cs:irq_blk+IB_STOPPED], bx
        jc .next
        test di, di
        jz .busy
        call irq_mask
.next:  inc bx
        cmp bx, 16
        jb .check
        xor bx, bx
.l:     mov si, bx
        shl si, 5
        add si, irq_blk + IB_LINE
        cmp byte [cs:si+IL_VEC], 0
        je .n
        mov di, bx
        cmp bl, 8
        jb .lo
        add di, 70h - 8 - 8
.lo:    add di, 8
        shl di, 2
        push bx
        shl bx, 1
        mov ax, [cs:irq_stubs+bx]
        pop bx
        cmp [es:di], ax
        jne .n
        mov ax, cs
        cmp [es:di+2], ax
        jne .n
        mov eax, [cs:si+IL_OLD]
        mov [es:di], eax
        mov byte [cs:si+IL_VEC], 0
.n:     inc bx
        cmp bx, 16
        jb .l
        pop es
        pop si
        pop di
        pop bx
        pop eax
        popf
        clc
        ret
.busy:  pop es
        pop si
        pop di
        pop bx
        pop eax
        popf
        stc
        ret
