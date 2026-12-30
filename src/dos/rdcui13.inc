; rdcui13.inc - RDCUDOS.SYS, the fourth milestone: the INT 13h service of the BIOS
; disks that are USB disks of this driver (design record 0002, section 4.5; D45).
;
; Adapted from WINUSB 1.2's src/dos/winstor.asm, lines 1706-2014 (int13s, i13xfer,
; i13api and their data; https://github.com/ages2001/WINUSB, commit
; 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its own;
; arrived on the author's grant as docs/legal-provenance.md records it (D3, D23).
; Held to WINUSB's lines by scripts/arrival/dos-ranges.json, with its edits: a call
; made while another is served refused with AH=AAh (record 0002, section 5); the
; image's BIOS status kept for an error; the request run to its end by back-to-back
; timer calls (rdcures.inc, rdcu_req_run) in place of WINUSB's FN_API call, and the
; VxD's path left out. Included by rdcudos.asm in the resident part.
; ---------------------------------------------------------------------------
; INT 13h of the BIOS disks on controllers this driver took over from the BIOS (a USB boot
; disk; NVMe with /NVME): the BIOS code of those controllers no longer works, so the calls
; are served from the core (WINF_RAWIO). Without this DOS loses the boot drive ("Bad or
; missing ..." for every file it reads afterwards). Windows 95/98/ME do the same in the VxD.
WINF_RAWIO      equ 0024h
WINF_BIOSMAP    equ 0025h
i13disk         times 8 db 0            ; struct winbiosmap
i13secs         times 8 dd 0
i13secshi       times 8 dd 0
; Record 0051, sections 4.1 and 4.2: the hold, which the shell sets before the boot loop's
; first controller start, and the image's answer at the end of its match
i13hold         db 0                    ; 1 the hold is on
i13held         times 8 db 0            ; 1 the number is held: a USB disk, or not told from one; 0 the BIOS's
i13done         db 0                    ; the image: its match is made; 0 again from INIT's failure on
i13amb          db 0                    ; the image: bit k, BIOS disk k matched more than one disk
i13none         db 0                    ; bit k: a disk of a controller taken, matched to none (the image; the shell: bh_match)
i13p48c         times 8 dd 0            ; section 4.4: the BIOS's own 48h cylinders, heads and sectors
i13p48h         times 8 dw 0            ; per track at INIT (the image writes them from the BIOS's
i13p48s         times 8 dw 0            ; answer the shell read); sectors per track 0: not given
%if (i13secs - i13disk) != 8 || (i13secshi - i13disk) != 40 || (i13hold - i13disk) != 72
%error INT 13h disk map layout differs from struct rdcu_i13disks
%endif
%if (i13held - i13disk) != 73 || (i13done - i13disk) != 81 || (i13p48c - i13disk) != 84
%error INT 13h disk map layout differs from struct rdcu_i13disks
%endif
%if (i13p48h - i13disk) != 116 || ($ - i13disk) != 148
%error INT 13h disk map layout differs from struct rdcu_i13disks
%endif
bh_lost         db 0                    ; section 4.1 (5): recovery not proved, the hold kept for good
bh_rst          db 0                    ; section 4.7: DOS started from the BIOS's USB disk 80h, served here
bh_on           db 0                    ; the hold installed on the vector
o13_on          db 0                    ; section 4.6: the ORIG13 pointer is this driver's entry
o13_left        db 0                    ; its put-back found a later program's pointer, and left it
                align 4
bh_v13n         dd 0                    ; section 4.6: the calls by the vector, for task 16.2-R2
bh_o13n         dd 0                    ; and by ORIG13
o13_prev        dd 0                    ; the pointer DOS's disk calls had: the calls not served go there
o13_boot        dd 0                    ; the pointer DOS restores at a halt or warm boot, kept as found
old13s          dd 0
i13req          times 32 db 0
i13stat         times 8 db 0
i13lba          dd 0, 0
i13left         dw 0
i13wr           db 0
i13k            db 0
i13busy         db 0            ; a call is being served

int13s:
        inc dword [cs:bh_v13n]
        cmp ah, RDCU_HAND_AH            ; record 0051, section 4.1: the loader's own calls (record
        jne .hold                       ; 0017, section 10.5) go on to it, past the hold and the
        cmp ebx, RDCU_HAND_SIG          ; service, whose disks it no longer serves then
        je .pass
.hold:  call bh_check
        jc bh_answer
        cmp dl, 80h
        jb .pass
        cmp dl, 88h
        jae .pass
        push bx
        movzx bx, dl
        cmp byte [cs:i13disk+bx-80h], 0
        pop bx
        jne .ours
.pass:  jmp far [cs:old13s]
        ; frame: [bp+2] IP [bp+4] CS [bp+6] flags, [bp-2] DS [bp-4] ES, PUSHAD below:
        ; EAX bp-8 (AL bp-8, AH bp-7), ECX bp-12, EDX bp-16, EBX bp-20, ESI bp-32, EDI bp-36
.ours:
        call rdcu_vxd_here
        je .here
        push byte RDCU_VDISK_BIOS       ; Windows runs: the VxD answers in the registers and the flags
        call far [cs:ho_result + RDHO_RESULT.v86_entry]
        add sp, 2
        iret
.here:  push bp
        mov bp, sp
        push ds
        push es
        pushad
        mov bl, 1                       ; one call at a time, by either entry: taken in one
        xchg [cs:i13busy], bl           ; step, before interrupts are let in (record 0051, section 4.6)
        sti
        test bl, bl
        jnz .nested
%ifdef RDCU_WB_LINK
        call rdcu_wb_i13                ; record 0051, section 6: the take-back first (rdcuwbsh.inc)
%endif
        mov [cs:i13k], dl
        movzx si, dl
        sub si, 80h                     ; SI = k
        cmp ah, 02h
        je .chs
        cmp ah, 03h
        je .chs
        cmp ah, 42h
        je .ext
        cmp ah, 43h
        je .ext
        cmp ah, 08h
        je .geom
        cmp ah, 15h
        je .type
        cmp ah, 41h
        je .edd
        cmp ah, 48h
        je .params
        cmp ah, 01h
        je .status
        mov di, okfns
        mov cx, okfns_n
.f:     cmp ah, [cs:di]
        je .ok
        inc di
        loop .f
        mov al, 01h                     ; invalid function
        jmp .err
.status:
        mov al, [cs:i13stat+si]
        test al, al
        jnz .err
.ok:    xor al, al
.err:   ; AL = status
        mov [cs:i13stat+si], al
        mov [bp-7], al                  ; AH of the caller
        and word [bp+6], 0FFFEh
        test al, al
        jz .ret
        or word [bp+6], 1
.ret:   mov byte [cs:i13busy], 0
.nret:  popad
        pop es
        pop ds
        pop bp
        iret
.nested:
        mov byte [bp-7], 0AAh           ; AH: drive not ready
        or word [bp+6], 1
        jmp .nret

        ; CHS: AL sectors, CH cylinder low, CL bits 7-6 cylinder high and 5-0 sector, DH head
.chs:   mov byte [cs:i13wr], 0
        cmp ah, 03h
        jne .chs1
        mov byte [cs:i13wr], 1
.chs1:  movzx ax, al
        mov [cs:i13left], ax
        ; record 0051, section 4.4: the sector and the head held to the geometry saved at
        ; INIT, as a BIOS holds them, so that a call past them is not served from another
        ; place of the disk. Not the cylinder: a BIOS can serve one more than its 08h names,
        ; and the image refuses what lies past the disk's own end, as for a packet call
        call i13geom                    ; EBX heads, ECX sectors per track
        movzx edx, byte [bp-12]         ; CL: the sector in bits 5-0
        and dl, 3Fh
        jz .badsec
        cmp edx, ecx
        ja .range
        dec edx
        mov [cs:i13lba], edx
        movzx edi, byte [bp-15]         ; DH of the caller: the head
        cmp edi, ebx
        jae .range
        movzx eax, byte [bp-12]
        shl eax, 2
        mov al, [bp-11]                 ; EAX = cylinder (bits 9-8 from CL 7-6)
        and eax, 3FFh
        mul ebx                         ; * heads
        add eax, edi
        mul ecx                         ; * sectors per track: below 1024 x 256 x 63
        add [cs:i13lba], eax
        mov dword [cs:i13lba+4], 0
        mov es, [bp-4]
        mov di, [bp-20]                 ; BX of the caller
        call i13xfer
        mov [bp-8], cl                  ; AL: sectors done
        mov al, ah
        jmp .err
.badsec:
        mov al, 04h
        jmp .err
.range: mov al, 01h
        jmp .err

        ; extended: DS:SI packet (count word +2, buffer +4, LBA qword +8)
.ext:   mov byte [cs:i13wr], 0
        cmp ah, 43h
        jne .ext1
        mov byte [cs:i13wr], 1
.ext1:  mov ds, [bp-2]
        mov bx, [bp-32]                 ; SI of the caller
        cmp dword [bx+4], 0FFFFFFFFh    ; 64-bit flat buffer: not supported
        je .inval
        mov ax, [bx+2]
        mov [cs:i13left], ax
        mov eax, [bx+8]
        mov [cs:i13lba], eax
        mov eax, [bx+12]
        mov [cs:i13lba+4], eax
        les di, [bx+4]
        push bx
        call i13xfer
        pop bx
        mov ds, [bp-2]
        mov [bx+2], cx
        mov al, ah
        jmp .err
.inval: mov al, 01h
        jmp .err

        ; the BIOS geometry recorded at the start (AH=08h)
.geom:  mov di, si
        shl di, 2
        mov cx, [cs:cb+CB_BIOSGEOM+di]  ; cylinders
        dec cx
        xchg cl, ch
        ror cl, 2
        and cl, 0C0h
        or cl, [cs:cb+CB_BIOSGEOM+di+3]
        mov [bp-12], cx                 ; CX
        mov dh, [cs:cb+CB_BIOSGEOM+di+2]
        dec dh
        mov dl, [cs:cb+CB_NBIOS]
        mov [bp-16], dx                 ; DX
        mov byte [bp-20], 0             ; BL
        mov byte [bp-8], 0              ; AL
        jmp .ok

.type:  mov di, si
        shl di, 2
        mov ax, [cs:i13secs+di+2]
        mov [bp-12], ax                 ; CX:DX sectors
        mov ax, [cs:i13secs+di]
        mov [bp-16], ax
        mov byte [cs:i13stat+si], 0
        mov byte [bp-7], 03h            ; AH = 3: fixed disk
        and word [bp+6], 0FFFEh
        jmp .ret

.edd:   cmp word [bp-20], 55AAh
        jne .inval
        mov word [bp-20], 0AA55h        ; BX
        mov word [bp-12], 0001h         ; CX: packet functions
        mov byte [cs:i13stat+si], 0
        mov byte [bp-7], 21h            ; AH: EDD 1.1
        and word [bp+6], 0FFFEh
        jmp .ret

.params:
        mov ds, [bp-2]
        mov bx, [bp-32]                 ; DS:SI result buffer
        cmp word [bx], 26
        jb .inval
        mov word [bx], 26
        mov word [bx+2], 0
        ; record 0051, section 4.4: the BIOS's own fields where its 48h gave them at INIT,
        ; else the saved 08h geometry with the heads in a word
        mov di, si
        shl di, 1
        movzx eax, word [cs:i13p48s+di]
        test eax, eax
        jz .p08
        mov [bx+12], eax
        mov byte [bx+2], 2              ; the information flags: these fields are valid, as the BIOS said
        mov ax, [cs:i13p48h+di]
        mov [bx+8], eax
        shl di, 1
        mov eax, [cs:i13p48c+di]
        mov [bx+4], eax
        jmp .pcount
.p08:   push bx
        call i13geom
        mov di, bx
        pop bx
        mov [bx+4], eax
        movzx eax, di
        mov [bx+8], eax
        mov [bx+12], ecx
.pcount:
        mov di, si
        shl di, 2
        mov eax, [cs:i13secs+di]
        mov [bx+16], eax
        mov eax, [cs:i13secshi+di]
        mov [bx+20], eax
        mov word [bx+24], 512
        jmp .ok

okfns           db 00h, 04h, 09h, 0Ch, 0Dh, 10h, 11h, 14h, 44h, 47h
okfns_n         equ $ - okfns

; transfer i13left sectors at i13lba to/from ES:DI (disk of BIOS drive i13k):
; AH = 0 or a BIOS error code, CX = sectors done; interrupts are on (int13s)
i13xfer:
        push ebx
        push edx
        push esi
        push edi
        xor cx, cx
        mov ax, es                      ; record 0051, section 4.8: EDI the buffer's linear address,
        movzx eax, ax                   ; EDX the end of the whole transfer
        shl eax, 4
        movzx edi, di
        add edi, eax
        movzx edx, word [cs:i13left]
        shl edx, 9
        add edx, edi
        cmp edx, 100000h
        jbe .lp
        cli                             ; at or past 1 MB: the high memory area where A20 is on,
        call a20_check                  ; to its end at most; where it is off, the caller's
        sti                             ; address of it is low memory's
        jnc .on
        sub edi, 100000h
        jc .far                         ; from below 1 MB over it, A20 off: two places
        sub edx, 0F0010h                ; low memory's end held by the same compare
.on:    cmp edx, 10FFF0h
        jbe .lp
.far:   mov ah, 09h                     ; past what the caller can address: nothing moved
        jmp .x
.lp:    cmp word [cs:i13left], 0
        je .done
        movzx bx, byte [cs:i13k]
        movzx eax, byte [cs:i13disk+bx-80h]
        dec eax
        cmp byte [cs:i13wr], 0
        je .rd
        or eax, 80000000h
.rd:    mov word [cs:i13req], WINF_RAWIO
        mov word [cs:i13req+2], 0FFFFh
        mov [cs:i13req+4], eax
        mov eax, [cs:i13lba]
        mov [cs:i13req+8], eax
        mov eax, [cs:i13lba+4]
        mov [cs:i13req+12], eax
        movzx eax, word [cs:i13left]
        cmp eax, 127
        jbe .n
        mov eax, 127
.n:     shl eax, 9
        mov [cs:i13req+16], eax         ; buflen
        mov dword [cs:i13req+20], 0
        mov eax, edi                    ; the buffer as the image takes it, segment:offset
        shl eax, 12
        mov ax, di
        and ax, 0Fh
        cmp edi, 0FFFF0h
        jb .low
        mov eax, edi                    ; FFFFh: the offset
        add eax, 0FFFF0000h - 0FFFF0h
.low:   mov [cs:i13req+24], eax
        call i13api
        cmp word [cs:i13req+2], 0
        jne .ioerr
        mov eax, [cs:i13req+20]         ; bytes done
        shr eax, 9
        jz .ioerr
        add cx, ax
        sub [cs:i13left], ax
        add [cs:i13lba], eax
        adc dword [cs:i13lba+4], 0
        shl eax, 9
        add edi, eax
        jmp .lp
.done:  xor ah, ah
        jmp .x
.ioerr: mov ah, [cs:i13req+2]           ; the image's BIOS status: 04h, CCh or AAh
        test ah, ah
        jnz .x
        mov ah, 04h                     ; sector not found / read error
        cmp byte [cs:i13wr], 0
        je .x
        mov ah, 0CCh                    ; write fault
.x:     pop edi
        pop esi
        pop edx
        pop ebx
        ret

; the request i13req to the core: the DOS core, or the VxD while Windows runs
i13api:
        pushad
        push ds
        push es
        push cs
        pop es
        mov bx, i13req
.core:  mov ax, cs
        movzx eax, ax
        shl eax, 4
        movzx ebx, bx
        add ebx, eax
        mov [cs:req_i13+4], ebx         ; the request block's linear address
        mov si, req_i13
        mov ecx, RDCU_TA_I13
        call rdcu_req_run               ; the worker serves it; timer calls until it is done
.x:     pop es
        pop ds
        popad
        ret

; ---------------------------------------------------------------------------
; Record 0051, section 4 (task 16.2): DOS serving the BIOS's USB boot disk. Written new in
; rdc-usb-dos; not from WINUSB, nor from USBWIN 1.3, which the record reads as behaviour only.
;
;   i13geom     section 4.4: the geometry INT 13h 08h gave at INIT, the heads in a word
;   bh_check    section 4.1: whether the hold answers a call
;   bh_answer   the hold's answer: CF set, AH=AAh (drive not ready, retryable)
;   o13ent      section 4.6: the entry DOS's own disk driver reaches by ORIG13
;   bh_o13_back section 4.6: the ORIG13 pointer put back where it is still this driver's
;   bh_start    section 4.7: INT 19h with a USB boot disk: the machine restarted
;   bh_o13_log  the calls by each entry, to port E9h, for task 16.2-R2

; Section 4.4: EAX cylinders, EBX heads, ECX sectors per track of disk SI. The heads are
; kept as a byte, DH + 1 of INT 13h 08h, which is 0 for 256 heads (DH FFh); a disk with
; a geometry (sectors per track not 0) has at least one head, so 0 there is 256.
i13geom:
        push si
        shl si, 2
        movzx eax, word [cs:cb+CB_BIOSGEOM+si]
        movzx ebx, byte [cs:cb+CB_BIOSGEOM+si+2]
        movzx ecx, byte [cs:cb+CB_BIOSGEOM+si+3]
        pop si
        test ebx, ebx
        jnz .x
        test ecx, ecx
        jz .x
        mov bx, 256
.x:     ret

; Section 4.1: CF set where the hold answers the call: the hold on, DL a BIOS hard disk
; number it holds, and the number not yet released by the image's match (made, and the
; number not one it failed). The loader's calls are passed before this, by each entry.
; After a failed rollback (bh_lost) the held numbers are answered so for good, since
; their controller is not the BIOS's again.
; Every register and the flags but CF kept.
bh_check:
        cmp byte [cs:i13hold], 0
        je .pass
        cmp dl, 80h
        jb .pass
        cmp dl, 88h
        jae .pass
        push bx
        push cx
        movzx bx, dl
        sub bl, 80h
        cmp byte [cs:i13held+bx], 0
        je .free
        cmp byte [cs:bh_lost], 0
        jne .held
        cmp byte [cs:i13done], 0
        je .held
        mov cl, bl
        mov ch, 1
        shl ch, cl
        mov cl, [cs:i13amb]
        or cl, [cs:i13none]
        test cl, ch
        jnz .held
.free:  pop cx
        pop bx
.pass:  clc
        ret
.held:  pop cx
        pop bx
        stc
        ret

; jumped to from an entry with the caller's frame as the interrupt left it; it never waits
bh_answer:
        push bp
        mov bp, sp
        or byte [bp+6], 1               ; the caller's CF
        pop bp
        mov ah, 0AAh
        iret

; Section 4.6: DOS's own block driver calls the BIOS by the pointer INT 2Fh AH=13h set
; (ORIG13), not by the vector. Its own entry, so that the calls it does not serve go on
; to the pointer DOS had, not to the vector's previous handler; the matched disks served
; by the vector's service, under its busy rule (i13busy), so that a call that came by the
; vector, went on to DOS's own INT 13h front and comes back here is passed again, never
; served twice, and one that arrives while another is served is answered AAh. DOS calls
; the pointer as it calls a BIOS, PUSHF and a far call, so the frame is an interrupt's and
; the answer goes back by IRET with the caller's flags, CF set or cleared in them.
o13ent:
        inc dword [cs:bh_o13n]
        cmp ah, RDCU_HAND_AH
        jne .hold
        cmp ebx, RDCU_HAND_SIG
        je .pass
.hold:  call bh_check
        jc bh_answer
        cmp byte [cs:bh_lost], 0
        jne .pass
        cmp dl, 80h
        jb .pass
        cmp dl, 88h
        jae .pass
        push bx
        movzx bx, dl
        cmp byte [cs:i13disk+bx-80h], 0
        pop bx
        jne int13s.ours
.pass:  jmp far [cs:o13_prev]

; Section 4.6: at the rollback of INIT (section 4.1 (5)) and at record 0019's put-back
; at INT 19h. The pointer is read first by the pair of calls: the first, with this
; driver's entry in DS:DX and the halt pointer as found in ES:BX, returns the current
; pointers; the second puts back the previous one where the current is this driver's
; entry, else writes the current ones back unchanged, since a later program has hooked
; the pointer and its own previous pointer is this driver's (o13_left set, and said).
; The pair with interrupts off. Every register and the flags kept.
bh_o13_back:
        call bh_o13_log                 ; the counts where DOS keeps no such pointer as well
        cmp byte [cs:o13_on], 0
        je .none
        pushf
        cli
        pushad
        push ds
        push es
        mov ah, 13h
        push cs
        pop ds
        mov dx, o13ent
        les bx, [cs:o13_boot]
        int 2Fh                         ; DS:DX, ES:BX: the pointers as they were
        mov ax, ds
        mov cx, cs
        cmp ax, cx
        jne .other
        cmp dx, o13ent
        jne .other
        lds dx, [cs:o13_prev]
        les bx, [cs:o13_boot]
        mov ah, 13h
        int 2Fh
        mov byte [cs:o13_on], 0
        mov si, e9_o13back
        jmp .log
.other: mov ah, 13h                     ; DS:DX and ES:BX as the first call returned them
        int 2Fh
        mov byte [cs:o13_left], 1
        mov si, e9_o13left
.log:   push cs
        pop ds
        call e9_str
        pop es
        pop ds
        popad
        popf
.none:  ret

; Section 4.7: INT 19h's end, after the stop and the put-backs (rdcures.inc, rdcu_int19). INT
; 19h starts DOS by the BIOS's own services as they stand. Where DOS started from the BIOS's
; USB disk 80h and this driver serves it (bh_rst, by bh_match), those services do not reach
; the disk any more, its controller handed back or not: a BIOS sets its own USB driver up in
; its POST. So the machine is restarted as Ctrl+Alt+Del does it: the warm start's mark at
; 40:72h, then the processor's reset by the keyboard controller (command FEh, pulse output
; bit 0; IBM PC/AT Technical Reference, keyboard controller commands), which a memory
; manager lets through where a jump to the reset vector would leave the POST in V86 mode;
; that jump only where the pulse did nothing and the processor is in real mode. Any other
; start, one inside Windows, and V86 mode with no such controller go on to the handler INT
; 19h had. Every register and the flags kept there.
bh_start:
        cmp byte [cs:win_on], 0
        jne .x
        cmp byte [cs:bh_rst], 0
        je .x
        pushf
        cli
        push ds
        push ax
        push cx
        push si
        mov si, e9_bhrst
        push cs
        pop ds
        call e9_str
        xor ax, ax
        mov ds, ax
        push word [472h]
        mov word [472h], 1234h
        xor cx, cx
.w:     in al, 64h                      ; its input buffer empty, 65,536 reads at most; else no
        test al, 2                      ; controller, or one that takes no command
        jz .go
        loop .w
        jmp short .none
.go:    mov al, 0FEh
        out 64h, al
        xor cx, cx
.p:     in al, 64h                      ; the pulse takes some microseconds: about 65 ms given
        loop .p
.none:  smsw ax
        test al, 1
        jnz .v86
        jmp 0FFFFh:0
.v86:   pop word [472h]                 ; as found: no warm start asked for any more
        pop si
        pop cx
        pop ax
        pop ds
        popf
.x:     ret
e9_bhrst        db 'shell: restart: the BIOS cannot start from its USB disk again: a full restart', 13, 10, 0

; the calls each entry had since the hold, for task 16.2-R2 (which entry DOS's own disk
; reads reach). Every register kept.
bh_o13_log:
        pushad
        push ds
        push cs
        pop ds
        mov si, e9_bhn1
        call e9_str
        mov eax, [bh_v13n]
        call e9_dec
        mov si, e9_bhn2
        call e9_str
        mov eax, [bh_o13n]
        call e9_dec
        mov si, e9_crlf
        call e9_str
        pop ds
        popad
        ret
e9_o13back      db 'shell: ORIG13: put back as found', 13, 10, 0
e9_o13left      db 'shell: ORIG13: a later program', 27h, 's pointer, left', 13, 10, 0
e9_bhn1         db 'shell: INT 13h calls by the vector ', 0
e9_bhn2         db ', by ORIG13 ', 0
