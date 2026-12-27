; rdcuwbsh.inc - RDCUDOS.SYS: the DOS side of the link to the Windows 9x boot VxD
; (design record 0051, section 6, with the quiesce of its section 5.1 that section 6
; asks for). Written new in rdc-usb-dos; not from WINUSB. Included by rdcures.inc in
; the resident part, after rdcuwin.inc, whose gate holds the boot gate (wb_gate,
; wb_admit). Assembled where RDCU_WB_LINK is defined (rdcudos.asm).
;
; New assembly, record 0051's sections being the record AGENTS.md asks for:
;   rdcu_wb_start  INT 2Fh 1605h for Windows 4.x with WINBOOT on, where DOS started
;                  from BIOS disk 80h, which this driver serves: the image's plan, the
;                  boot gate, the quiesce, the link block filled and offered; on the
;                  quiesce's failure the controllers taken back and Windows refused
;                  (sections 5.1 and 6)
;   rdcu_wb_end    INT 2Fh 1606h: the take-back, unless an INT 13h call made it already
;   rdcu_wb_i13    the first real-mode INT 13h call of a matched disk after the VxD took
;                  the group: the take-back first (section 6)
;   wb_al_boot     INT 2Fh AL RDCU_AL_BOOT: info and take, answered from the block
;                  without entering the image (section 6, question 1307)

%ifdef RDCU_WB_LINK
wb_want         db RDCU_WINBOOT_ON      ; WINBOOT (question 1315): a build's setting until its key and switch have room
RDCU_TA_WB_PLAN    equ 21               ; rdcutest.h
RDCU_TA_WB_QUIESCE equ 22
RDCU_TA_WB_FILL    equ 23
RDCU_TA_WB_BACK    equ 24
RDCU_TR_WB_READY   equ 72
RDCU_TR_WB_FILLED  equ 78

wb_phase        db 0                    ; 0 none; 1 the group offered at 1605h, until the take-back; 2 taken back before 1606h; 3 a take-back owed
wb_winver       dw 0                    ; DI at 1605h: the Windows version
                align 4
wb_session      dd 0                    ; the last offer's session
; The link block, resident storage of its own: the hand-over's offer block of record 0010
; (rdcuwin.inc) holds no tables since its layout 7 and is far smaller. Its fields are
; the link's only while wb_phase is 1; its header is written at each offer.
wb_link         times RDCU_MSBV_DOSCLAIM_size db 0

; INT 2Fh 1605h in 386 enhanced mode, after the chain, none refusing, before the
; refusal of question 104 (rdcu_int2f). Section 6: for Windows 4.x (DI 0400h and
; later), WINBOOT on and DOS started from BIOS disk 80h, which this driver serves.
; The image's plan first, nothing touched: a group it cannot offer leaves the refusal
; (CF clear). Then the boot gate closes ordinary admission before anything is drained
; (section 5.1), the quiesce is made, and the image fills the block: offered, CF set.
; A quiesce that fails or passes its bound, or a fill refused, is undone by the
; take-back while the boot group still runs, so that DOS keeps its disk; CF clear then,
; and the refusal of question 104 answers Windows. Windows 3.x, or WINBOOT off: CF
; clear, nothing done. Every register kept.
rdcu_wb_start:
        cmp byte [cs:wb_want], 0
        je .no
        cmp word [cs:wb_winver], 0400h
        jb .no
        cmp byte [cs:ho_target], 0
        jne .no
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .no
        call rdcu_ho_served
        jnc .no
        pushad
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_WB_PLAN
        call rdcu_timed
        cmp eax, RDCU_TR_WB_READY
        jne .refuse
        mov byte [cs:ho_on], 1          ; the gate closed: the boot gate's calls and the quiesce's own
        mov byte [cs:wb_gate], 1
        mov byte [cs:ho_pass], 1
        mov al, RDCU_TA_WB_QUIESCE
        call wb_run
        jc .fail
        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.Signature], RDCU_MSBV_DOSCLAIM_SIGNATURE
        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.Version], RDCU_MSBV_VERSION3
        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.Size], RDCU_MSBV_DOSCLAIM_size
        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_NONE
        inc dword [cs:wb_session]       ; a new session for each offer, never 0
        jnz .sess
        inc dword [cs:wb_session]
.sess:  mov eax, [cs:wb_session]
        mov [cs:wb_link + RDCU_MSBV_DOSCLAIM.Session], eax
        mov ebx, [cs:drv_lin]
        add ebx, wb_link
        shl ebx, 8
        or ebx, RDCU_TA_WB_FILL
        mov eax, RDCU_E_TIMER
        call rdcu_timed                 ; the image's one call that gives the records, the group and the disks
        cmp eax, RDCU_TR_WB_FILLED
        jne .fail
        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_OFFERED
        mov byte [cs:wb_phase], 1
        mov byte [cs:ho_pass], 0
        call cds_sync                   ; the units hold no disk: their letters invalid before Windows reads them
        popad
        stc
        ret
.fail:  call wb_take_back               ; nothing offered: the image starts what it stopped
        call wb_end_phase
        call cds_sync
.refuse:
        popad
.no:    clc
        ret

; The image called back to back with AL by the stop's loop (rdcures.inc, apm_stop_body:
; RDCU_TA_NEWSTOP on the first call it takes, interrupts enabled between calls, within
; APM_TICKS), until it answers RDCU_TR_STOPPED, which the image gives once its work is
; ended, made or not; CF set where the loop passed its bound. AL and SI not kept.
wb_run:
        mov [cs:apm_stoparg], al
        mov si, apm_stop_body
        call apm_run
        mov byte [cs:apm_stoparg], RDCU_TA_STOP
        cmp byte [cs:apm_late], 1
        cmc
        ret

; INT 2Fh 1606h in 386 enhanced mode, after the chain (rdcu_int2f): CF set where this
; link held the controllers, the take-back made here or made already, and the
; hand-over's start is not made; CF clear, nothing done. Every register kept.
rdcu_wb_end:
        cmp byte [cs:wb_phase], 0
        je .no
        cmp byte [cs:wb_phase], 2
        je .made
        call wb_take_back
.made:  call wb_end_phase
        stc
        ret
.no:    clc
        ret

; no offer any more, but where the take-back is still owed
wb_end_phase:
        cmp byte [cs:wb_phase], 3
        je .x
        mov byte [cs:wb_phase], 0
.x:     ret

; The take-back (section 6), once, from 1606h or the first real-mode INT 13h call of
; a matched disk after the take, or from a quiesce that failed: the image decides each
; function by the block and makes the owed start, the gate admitting the take-back's own
; calls alone; then the gate open. A take-back the image took but did not end
; within the loop's bound goes on at the timer's polls. One that no call of the loop
; reached the image with (A20 not turned on, say) is owed: the gate stays closed, since the
; image would go on with controllers Windows has had, and the next INT 13h call of a matched
; disk or 1606h asks again. Every register kept; interrupts off on return.
wb_take_back:
        pushad
        mov byte [cs:wb_phase], 2       ; claimed first: the loop below lets interrupts in
        mov byte [cs:wb_gate], 2        ; admits this loop's calls and no tick's (wb_admit)
        mov byte [cs:ho_pass], 0        ; a quiesce that failed left it
        mov al, RDCU_TA_WB_BACK
        call wb_run
        cmp byte [cs:apm_newstop], 0    ; 1 still: no call of the loop was taken
        je .open
        mov byte [cs:wb_phase], 3
        popad
        ret
.open:  mov byte [cs:wb_gate], 0
        mov byte [cs:ho_on], 0
        popad
        ret

; From int13s (rdcui13.inc) for a matched disk, its call taken, interrupts enabled:
; the first such call in real mode after the VxD took the group makes the take-back
; before it is served, or one still owed (section 6). Every register and the flags kept.
rdcu_wb_i13:
        pushf
        cli                             ; no 1606h between the phase read and its claim
        cmp byte [cs:wb_phase], 3
        je .real
        cmp byte [cs:wb_phase], 1
        jne .x
        cmp dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_TAKEN
        jb .x
.real:  push ax
        smsw ax
        test al, 1
        pop ax
        jnz .x
        call wb_take_back
.x:     popf
        ret

; INT 2Fh, AL RDCU_AL_BOOT on the driver's id (rdcumx.inc): the link's two calls
; (section 6; question 1307), answered from the block alone, never entering the
; image, so that they serve under VMM from V86 mode. BL the call, AX the answer:
;   BL 0 info: AX 0 and ES:BX the block; AX 2 where no group is held
;   BL 1 take: EDX the caller's generation (not 0), SI the link version it reads;
;        from offered, once: taken, the generation kept, AX 0; else AX 3, nothing
;        changed
; Any other BL, the reserved 2 too: AX 3. Every other register as it came, the caller's
; flags by IRET; interrupts off while the state is tested and changed.
wb_al_boot:
        cmp byte [cs:wb_phase], 1
        jne .none
        cmp bl, RDCU_BHL_INFO
        jne .change
        push cs
        pop es
        mov bx, wb_link
        mov ax, RDCU_BHL_OK
        iret
.none:  mov ax, RDCU_BHL_NONE
        cmp bl, RDCU_BHL_INFO
        je .ret
        mov al, RDCU_BHL_REFUSED
.ret:   iret
.change:
        pushf
        cli
        test edx, edx
        jz .no
        cmp bl, RDCU_BHL_TAKE
        jne .no
        cmp si, RDCU_MSBV_VERSION3
        jne .no
        cmp dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_OFFERED
        jne .no
        mov [cs:wb_link + RDCU_MSBV_DOSCLAIM.Generation], edx
        mov dword [cs:wb_link + RDCU_MSBV_DOSCLAIM.State], RDCU_MSBV_DOS_TAKEN
        mov byte [cs:wb_gate], 2        ; DOS touches the group no more: no call admitted
        popf
        mov ax, RDCU_BHL_OK
        iret
.no:    popf
        mov ax, RDCU_BHL_REFUSED
        iret
%endif
