; rdcusd.inc - RDCUDOS.SYS: SmartDrive drops what it holds of a drive whose disk changed
; (design record 0002, section 4.9.2). Included by rdcudos.asm in the resident part.
;
; sd_service is adapted from USBWIN 1.3's src/dos/winstor.asm (sd_service, its SDQ_INV
; part; SHA-256 of winstor.asm
; 588485feb4c67588febeea05f02e285fff181bf466c6f67a99efbe34aad9dd99;
; docs/legal-provenance.md). USBWIN marks a drive when its Current Directory entry is
; hidden; here the unit's media generation in the control block, which the block layer
; moves at every change (a disk gone, a disk come), is compared with the one seen last,
; so that no change is passed over, also one no entry was hidden for. USBWIN's question
; of which driver a drive has (BX=0007h) is not carried (section 4.9.1).
;
; Only drives SmartDrive does not write-cache (removable drives by default): the drive's
; read cache is turned off and on again (INT 2Fh AX=4A10h BX=0003h DL=02h / 01h), which
; drops its blocks. The dirty blocks of a write cache could not be written any more, and
; SmartDrive would stop with its error message; a write of theirs to the changed unit is
; refused by the block layer (section 4.11).
;
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

SD_UNITS        equ 16
sd_gen          times SD_UNITS db 0     ; each unit's media generation as last seen
sd_busy         db 0                    ; SmartDrive's own calls may let a tick in

; At a safe point: DOS idle, or a timer tick outside DOS, as USBWIN calls it. Not at a
; critical error's prompt, and not inside itself. Keeps every register.
sd_service:
        pushf
        cmp byte [cs:sd_busy], 0
        jne .no
        push ds
        push bx
        lds bx, [cs:indos_ptr]
        cmp byte [bx-1], 0              ; the critical error flag
        pop bx
        pop ds
        jne .no
        mov byte [cs:sd_busy], 1
        push ds
        push es
        pushad
        push cs
        pop ds
        xor ecx, ecx                    ; bit n: unit n changed
        xor esi, esi
.c:     cmp si, SD_UNITS
        jae .ask
        mov al, [cb+CB_NUNITS]
        xor ah, ah
        cmp si, ax
        jae .ask
        mov bx, si
        shl bx, 6
        mov al, [cb+CB_UNITS+bx+26]     ; struct winunit gen
        cmp al, [sd_gen+si]
        je .cn
        mov [sd_gen+si], al
        bts ecx, esi
.cn:    inc si
        jmp .c
.ask:   test ecx, ecx
        jz .x
        push ecx
        mov ax, 4A10h                   ; installation check (CX=EBABh: not DBLSPACE's)
        xor bx, bx
        mov cx, 0EBABh
        int 2Fh
        push cs
        pop ds
        pop ecx
        cmp ax, 0BABEh
        jne .x
        xor esi, esi
.l:     cmp si, SD_UNITS
        jae .x
        bt ecx, esi
        jnc .nx
        push ecx
        push esi
        mov al, [cb+CB_FIRSTDRIVE]
        xor ah, ah
        add ax, si
        mov bp, ax                      ; BP: the drive (0 = A:)
        mov ax, 4A10h                   ; the drive's cache state
        mov bx, 3
        xor dl, dl
        push bp
        int 2Fh
        pop bp
        cmp ax, 0BABEh
        jne .done
        cmp dl, 0FFh                    ; not a drive of SmartDrive
        je .done
        test dl, 80h                    ; not read-cached: nothing to drop
        jnz .done
        test dl, 40h                    ; write-cached: left alone
        jz .done
        mov ax, 4A10h
        mov bx, 3
        mov dl, 2                       ; read cache off: the drive's blocks are dropped
        push bp
        int 2Fh
        pop bp
        mov ax, 4A10h
        mov bx, 3
        mov dl, 1                       ; and on again
        int 2Fh
.done:  push cs
        pop ds
        pop esi
        pop ecx
.nx:    inc si
        jmp .l
.x:     popad
        pop es
        pop ds
        mov byte [cs:sd_busy], 0
.no:    popf
        ret
