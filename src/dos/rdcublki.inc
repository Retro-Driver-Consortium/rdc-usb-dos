; rdcublki.inc - RDCUDOS.SYS, the fourth milestone: the BIOS disks' geometry, the
; drives DOS made of them, and the drive letters' line, at INIT (design record 0002,
; section 4.5).
;
; Adapted from WINUSB 1.2's src/dos/winstor.asm, lines 6032-6116 (bios_geom,
; read_bds, show_units; https://github.com/ages2001/WINUSB, commit
; 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its own;
; arrived on the author's grant as docs/legal-provenance.md records it (D3, D23).
; Held to WINUSB's lines by scripts/arrival/dos-ranges.json (the line is not printed
; with /Q: design record 0002, section 4.10), with one edit: read_bds marks the
; inventory whole (CB_BDSWHOLE) only where its walk reached the end of DOS's list
; within its 16 tables, for RDCU_FN_BIOSMAP's flag (design record 0012, question 190). WINUSB's read_bios_mbrs,
; which read the first sector of each BIOS disk, is replaced by the image's choice
; of sectors (rdcuinit.inc, rdcu_biosdisks). Included by rdcudos.asm in the part
; given back to DOS at the end of INIT.

; DL = BIOS drive: INT 13h AH=08h geometry into cb.biosgeom (for the FastDisk of the VxD)
bios_geom:
        pushad
        push es
        mov [cs:geom_drv], dl
        mov ah, 08h
        int 13h
        jc .x
        movzx bx, byte [cs:geom_drv]
        sub bl, 80h
        cmp bl, 8
        jae .x
        shl bx, 2
        mov al, cl
        and al, 3Fh
        mov [cb+CB_BIOSGEOM+bx+3], al   ; sectors per track
        inc dh
        mov [cb+CB_BIOSGEOM+bx+2], dh   ; heads
        mov al, cl
        shr al, 6
        xchg al, ah
        mov al, ch
        inc ax
        mov [cb+CB_BIOSGEOM+bx], ax     ; cylinders
.x:     pop es
        popad
        ret
geom_drv        db 0

; partitions DOS already mounted from BIOS disks (INT 2Fh AX=0803h drive data tables)
read_bds:
        ; FreeDOS has no drive data table list (INT 2Fh AX=0803h): every FAT partition of
        ; a BIOS disk is taken as one of its drives (0FFh: unknown)
        mov ax, 3000h
        int 21h
        cmp bh, 0FDh
        jne .ms
        mov byte [cs:cb+CB_NMOUNTED], 0FFh
        ret
.ms:    push ds
        mov ax, 0803h
        int 2Fh
        ; DS:DI = first table
        xor bx, bx
.l:     cmp di, 0FFFFh
        je .whole
        mov al, [di+4]
        cmp al, 80h
        jb .nx
        cmp bx, 16 * 8
        jae .x
        mov [cs:cb+CB_MOUNTED+bx], al
        mov al, [di+5]
        mov [cs:cb+CB_MOUNTED+bx+1], al
        mov eax, [di+17h]
        mov [cs:cb+CB_MOUNTED+bx+4], eax
        add bx, 8
        inc byte [cs:cb+CB_NMOUNTED]
.nx:    lds di, [di]
        jmp .l
.whole: mov byte [cs:cb+CB_BDSWHOLE], 1 ; the list's end reached within 16 tables (record 0012, question 190)
.x:     pop ds
        ret

show_units:
        cmp byte [quiet], 0
        jne .x
        mov dx, msg_units1
        call print
        movzx cx, byte [cb+CB_NUNITS]
        mov bl, [cb+CB_FIRSTDRIVE]
        add bl, 'A'
.l:     mov dl, bl
        mov ah, 02h
        int 21h
        mov dx, msg_units2
        call print
        mov dl, ' '
        mov ah, 02h
        int 21h
        inc bl
        loop .l
        mov dx, msg_crlf
        call print
.x:     ret
