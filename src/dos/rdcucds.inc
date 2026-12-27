; rdcucds.inc - RDCUDOS.SYS: empty drive letters hidden from DOS (design record 0002,
; section 4.9; roadmap task 3.2).
;
; Adapted from WINUSB 1.2's src/dos/winstor.asm, lines 1490-1602 and 1606-1643
; (cds_sync, first_drive and their data; https://github.com/ages2001/WINUSB, commit
; 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its own;
; arrived on the author's grant as docs/legal-provenance.md records it (D3, D23).
; Held to WINUSB's lines by scripts/arrival/dos-ranges.json, with its edits: the
; address of DOS's List of Lists kept in rdcucall.inc's lol_ptr, not in WINUSB's control block
; (D28), WINUSB's test for a running Windows 95, 98 or ME left out, and an entry known
; as this driver's by the DPB recorded for its unit, so that a disk cache that puts its
; own header into the DPB does not hide the letter for good (section 4.9.1). Included by
; rdcudos.asm in the resident part; called from int08 at every timer tick.

; Empty drive letters are hidden from DOS: the Current Directory Structure entry of a slot
; without a medium is marked invalid, so DOS and programs that look at every drive find no
; drive there ("Invalid drive specification" instead of "Not ready reading drive" or
; "General failure", which a program cannot always get out of). The entry is valid again
; when a medium comes. Only entries whose DPB names this driver are touched. Runs on every
; timer tick in the virtual machine that gets it (Windows 3.x: each MS-DOS box its own CDS).
cds_esz         db 58h
cds_last        db 0
cds_l           db 0
cds_dpbdev      dw 13h
first_ok        db 0            ; the drive of unit 0 checked in the DPB chain
; Each unit's DPB, recorded the first time its entry is seen naming this driver's header, and
; from then on what makes the entry this driver's (record 0002, section 4.9.1): MS-DOS 6.22's
; SMARTDRV, loaded later, puts its own device header into every DPB (and its own unit numbers),
; so that the header no longer names this driver while DOS still reaches it through the cache.
cds_dpb         times RDCU_MAXU dd 0
cds_sync:
        push ds
        push es
        pusha
        push cs
        pop ds
        mov ax, [lol_ptr]
        or ax, [lol_ptr+2]
        jz .x
        les bx, [lol_ptr]
        mov al, [es:bx+21h]             ; LASTDRIVE
        mov [cds_last], al
        les di, [es:bx+16h]             ; CDS array
        mov ax, es
        or ax, di
        jz .x
        cmp di, 0FFFFh
        je .x
        mov byte [cds_esz], 58h
        mov word [cds_dpbdev], 13h
        cmp byte [cb+CB_DOSVER+1], 4
        jae .sz
        mov byte [cds_esz], 51h
        mov word [cds_dpbdev], 12h
.sz:    cmp byte [first_ok], 0
        jne .f1
        les bx, [lol_ptr]
        call first_drive
        les di, [es:bx+16h]
.f1:    xor si, si                      ; unit
.l:     mov al, [cb+CB_NUNITS]
        xor ah, ah
        cmp si, ax
        jae .x
        mov ax, si
        add al, [cb+CB_FIRSTDRIVE]
        cmp al, [cds_last]
        jae .x
        cmp al, 26
        jae .x
        mov [cds_l], al
        mul byte [cds_esz]
        mov bx, di
        add bx, ax                      ; ES:BX: the entry of the letter
        mov bp, si
        shl bp, 6
        test word [es:bx+43h], 0B000h   ; network (MSCDEX took the letter), JOIN, SUBST
        jnz .taken
        push es
        push bx
        les bx, [es:bx+45h]             ; its DPB
        mov ax, es
        or ax, bx
        jz .np
        push si
        shl si, 2
        mov cx, [cds_dpb+si]
        mov dx, [cds_dpb+si+2]
        pop si
        mov ax, cx
        or ax, dx
        jz .hdr
        cmp bx, cx                      ; the unit's DPB recorded: the entry is this driver's
        jne .np                         ; when it names that DPB, whatever header it holds now
        mov ax, es
        cmp ax, dx
        jne .np
        jmp .own
.hdr:   push bx
        add bx, [cds_dpbdev]
        cmp word [es:bx], 0             ; device header: this driver
        jne .np2
        mov ax, cs
        cmp [es:bx+2], ax
        jne .np2
        pop bx
        push si                         ; this driver's: its DPB recorded
        shl si, 2
        mov [cds_dpb+si], bx
        mov [cds_dpb+si+2], es
        pop si
.own:   pop bx
        pop es
        and byte [ds:bp+cb+CB_UNITS+1], ~20h    ; US_TAKEN
        xor cx, cx                      ; hidden
        cmp byte [ds:bp+cb+CB_UNITS], 1 ; UT_FIXED
        je .v
        test byte [ds:bp+cb+CB_UNITS+1], 1      ; US_PRESENT
        jz .w
.v:     mov cx, 4000h
.w:     mov ax, [es:bx+43h]
        mov dx, ax
        and dx, 4000h
        cmp dx, cx
        je .n
        and ax, 0BFFFh
        or ax, cx
        jcxz .set
        ; visible again: at the root directory of the medium
        mov dl, [cds_l]
        add dl, 'A'
        mov [es:bx], dl
        mov word [es:bx+1], 5C3Ah       ; ':\'
        mov byte [es:bx+3], 0
        mov word [es:bx+49h], 0
        mov word [es:bx+4Fh], 2
.set:   mov [es:bx+43h], ax
.n:     inc si
        jmp .l
.np2:   pop bx
.np:    pop bx
        pop es
        test word [es:bx+43h], 0C000h   ; a drive of another driver
        jz .n
.taken: cmp byte [ds:bp+cb+CB_UNITS], 2 ; UT_SLOT: no medium goes there
        jne .n
        or byte [ds:bp+cb+CB_UNITS+1], 20h
        jmp .n
.x:     popa
        pop es
        pop ds
        ret
; The drive of unit 0 from the DPB chain, once DOS has built the DPBs: the number in the INIT
; request is not to be trusted (MS-DOS 7 DEVICEHIGH gives the next letter after the ones the
; driver will get). ES:BX = List of Lists.
first_drive:
        push es
        push bx
        mov cx, 64                      ; guard
        les bx, [es:bx]                 ; first DPB
.d:     cmp bx, 0FFFFh
        je .x
        mov ax, es
        or ax, bx
        jz .x
        push bx
        add bx, [cds_dpbdev]
        cmp word [es:bx], 0
        jne .nx
        mov ax, cs
        cmp [es:bx+2], ax
        jne .nx
        pop bx
        cmp byte [es:bx+1], 0           ; unit 0
        jne .nx2
        mov al, [es:bx]
        mov [cb+CB_FIRSTDRIVE], al
        mov byte [first_ok], 1
        jmp .x
.nx:    pop bx
.nx2:   cmp byte [cb+CB_DOSVER+1], 4
        jb .d3
        les bx, [es:bx+19h]
        jmp .c
.d3:    les bx, [es:bx+18h]
.c:     loop .d
        mov byte [first_ok], 1          ; not found: keep the number of the INIT request
.x:     pop bx
        pop es
        ret
