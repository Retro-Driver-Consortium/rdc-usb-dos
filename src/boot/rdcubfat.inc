; rdcubfat.inc - the FAT12 and FAT16 reader of RDCUBOOT.BIN, the loader of design record 0017
; (Phase 15): the BPB the boot sector left at 0:7C0Bh copied to bpb by the caller with the drive
; in bootdrv, then disk_init, find_file and file_read through INT 13h, by EDD packets where the
; BIOS has them. The includer gives FATSEG (two sectors) and DIRSEG (one sector), each at a
; segment of its own below 640 KB, and file_read's buffer at ES:0 within one 64 KB of physical
; memory. Real mode, a 386. From WINUSB 1.4-pre's src/dos/wuboot.asm, its lines placed by
; scripts/arrival/boot-ranges.json, with record 0017's edits B10 to B12, B14, B21 and B22
; (section 10.1). A chain that leaves the volume or does not end at the file's size sets fat_bad.
; ---------------------------------------------------------------------------
; the boot file system (FAT12 / FAT16, the BPB the boot sector left at 0:7C0Bh)
bootdrv         db 0
bpb:
b_bps           dw 0
b_spc           db 0
b_rsvd          dw 0
b_nfats         db 0
b_rootents      dw 0
b_totsec16      dw 0
b_media         db 0
b_spf           dw 0
b_spt           dw 0
b_heads         dw 0
b_hidden        dd 0
b_totsec32      dd 0
                times 51 - ($ - bpb) db 0
useext          db 0
fat16           db 0
fatlba          dd 0
rootlba         dd 0
datalba         dd 0
clusbytes       dd 0
fatsec          dd 0FFFFFFFFh
f_clus          dd 0
f_left          dd 0
f_next          dd 0
run_first       dd 0
run_n           dd 0
fr_seg          dw 0
lastclus        dd 0                    ; the volume's last cluster by its BPB (B21)
fat_bad         db 0                    ; 1: file_read refused a chain (B21, B22)
msg_badfat      db "the boot disk's FAT is damaged", 0  ; a draft (question 425)

disk_init:
        cmp word [b_bps], 512           ; the sector size every count here takes
        jne .bad
        cmp byte [b_spc], 0
        je .bad
        mov ah, 41h
        mov bx, 55AAh
        mov dl, [bootdrv]
        int 13h
        jc .noext
        cmp bx, 0AA55h
        jne .noext
        and cl, 1
        mov [useext], cl
.noext: movzx eax, word [b_rsvd]
        add eax, [b_hidden]
        mov [fatlba], eax
        movzx ecx, byte [b_nfats]
        movzx edx, word [b_spf]
        imul ecx, edx
        add eax, ecx
        mov [rootlba], eax
        movzx ecx, word [b_rootents]
        add ecx, 15
        shr ecx, 4
        add eax, ecx
        mov [datalba], eax
        ; FAT12 below 4085 clusters
        movzx ebx, word [b_totsec16]
        test bx, bx
        jnz .tot
        mov ebx, [b_totsec32]
.tot:   sub eax, [b_hidden]
        sub ebx, eax
        jbe .bad                        ; no data area (B21)
        mov eax, ebx
        xor edx, edx
        movzx ecx, byte [b_spc]
        div ecx
        test eax, eax                   ; fewer sectors than a cluster (B21)
        jz .bad
        mov edx, eax                    ; clusters 2 to the count + 1 (B21)
        inc edx
        cmp edx, 0FFF6h                 ; 0FFF7h and above are marks, never a cluster
        jbe .last
        mov edx, 0FFF6h
.last:  mov [lastclus], edx
        cmp eax, 4085
        setae [fat16]
        movzx eax, byte [b_spc]
        shl eax, 9
        mov [clusbytes], eax
        clc
        ret
.bad:   stc
        ret

; EAX = first sector, CX = sectors, ES:0 = buffer (ES advances by the sectors read); CF on error
bios_read:
        pushad
        push es
.next:  test cx, cx
        jz .ok
        mov dx, cx                      ; this transfer: EDD at most 64, CHS to the end of the track
        cmp byte [useext], 0
        je .chs
        cmp dx, 64
        jbe .go
        mov dx, 64
        jmp .go
.chs:   push eax
        push dx
        xor edx, edx
        movzx ebx, word [b_spt]
        div ebx
        sub bx, dx                      ; sectors left on the track
        pop dx
        pop eax
        cmp dx, bx
        jbe .go
        mov dx, bx
.go:    mov di, 4                       ; tries
.try:   push eax
        push cx
        push dx
        cmp byte [useext], 0
        je .rchs
        push dword 0
        push eax
        push es
        push word 0
        push dx
        push word 16
        mov si, sp
        push ds
        push ss
        pop ds
        mov ah, 42h
        mov dl, [cs:bootdrv]
        int 13h
        pop ds
        lea sp, [si+16]
        jmp .done
.rchs:  push dx
        xor edx, edx
        movzx ebx, word [b_spt]
        div ebx
        inc dx
        mov cl, dl                      ; sector
        xor edx, edx
        movzx ebx, word [b_heads]
        div ebx
        mov dh, dl                      ; head
        mov ch, al                      ; cylinder
        shl ah, 6
        or cl, ah
        pop ax                          ; count
        mov ah, 02h
        mov dl, [bootdrv]
        xor bx, bx
        int 13h
.done:  pop dx
        pop cx
        pop eax
        jnc .read
        push ax
        push dx                         ; the count: the reset's drive number goes in DL
        xor ah, ah
        mov dl, [bootdrv]
        int 13h
        pop dx
        pop ax
        dec di
        jnz .try
        pop es
        popad
        stc
        ret
.read:  movzx ebx, dx
        add eax, ebx
        sub cx, dx
        shl dx, 5
        mov bx, es
        add bx, dx
        mov es, bx
        jmp .next
.ok:    pop es
        popad
        clc
        ret

; EAX = cluster -> EAX = the next one (2 to lastclus), 0 at an end mark, 1 for an entry that is
; no cluster of the volume (0, 1, past lastclus: the bad cluster's mark among them; B11, B21),
; 0FFFFFFFFh where the FAT's sector cannot be read
fat_next:
        push ebx
        push ecx
        push edx
        push es
        mov edx, eax
        mov ebx, eax
        cmp byte [fat16], 0
        jne .o16
        shr ebx, 1
        add ebx, eax
        jmp .o
.o16:   shl ebx, 1
.o:     mov eax, ebx
        shr eax, 9
        add eax, [fatlba]
        and bx, 511
        push FATSEG
        pop es
        cmp eax, [fatsec]
        je .have
        mov [fatsec], eax
        mov cx, 2
        call bios_read
        push FATSEG
        pop es
        jnc .have
        mov dword [fatsec], 0FFFFFFFFh
        mov eax, 0FFFFFFFFh
        jmp .x
.have:  movzx eax, word [es:bx]
        cmp byte [fat16], 0
        jne .n16
        test dl, 1
        jz .ev
        shr ax, 4
.ev:    and ax, 0FFFh
        cmp ax, 0FF8h                   ; the end marks
        jmp .chk
.n16:   cmp ax, 0FFF8h
.chk:   jb .ok
        xor eax, eax
        jmp .x
.ok:    cmp eax, 2                      ; 0 (free) and 1 are no cluster
        jb .out
        cmp eax, [lastclus]             ; past the volume: the bad cluster's mark too (B11)
        jbe .x
.out:   mov eax, 1
.x:     pop es
        pop edx
        pop ecx
        pop ebx
        ret

; SI = 11-character name -> CF clear: f_clus, f_left set
find_file:
        pushad
        push es
        mov eax, [rootlba]
.sec:   cmp eax, [datalba]
        jae .no
        push DIRSEG
        pop es
        mov cx, 1
        call bios_read
        jc .no
        push DIRSEG
        pop es
        xor di, di
.ent:   cmp byte [es:di], 0
        je .no
        test byte [es:di+11], 18h       ; no volume label, no directory
        jnz .nx
        push si
        push di
        mov cx, 11
        repe cmpsb
        pop di
        pop si
        je .yes
.nx:    add di, 32
        cmp di, 512
        jb .ent
        inc eax
        jmp .sec
.yes:   movzx eax, word [es:di+1Ah]
        mov [f_clus], eax
        mov eax, [es:di+1Ch]
        mov [f_left], eax
        pop es
        popad
        clc
        ret
.no:    pop es
        popad
        stc
        ret

; the next part of the open file into ES:0 (at most 64 KB, whole clusters): ECX = bytes, 0 at
; the end; CF on a read error, fat_bad 1 as well where the chain is at fault. Runs of
; consecutive clusters are read in one go (whole tracks on a floppy).
file_read:
        push eax
        push edx
        xor ecx, ecx
        mov [fr_seg], es
.lp:    cmp dword [f_left], 0
        je .end
        mov eax, [f_clus]
        cmp eax, 2
        jb .bad                         ; the chain ended before the size (B10), or no cluster
        cmp eax, [lastclus]
        ja .past
        mov edx, 10000h
        sub edx, ecx
        cmp edx, [clusbytes]
        jb .done
        mov [run_first], eax
        mov dword [run_n], 1
        call fat_next
.ext:   mov [f_next], eax
        mov edx, [run_first]
        add edx, [run_n]
        cmp eax, edx
        jne .rd
        mov edx, [run_n]
        inc edx
        imul edx, [clusbytes]
        add edx, ecx
        cmp edx, 10000h
        ja .rd
        mov edx, [run_n]
        imul edx, [clusbytes]
        cmp edx, [f_left]
        jae .rd
        inc dword [run_n]
        call fat_next
        jmp .ext
.rd:    mov eax, [run_first]
        sub eax, 2
        movzx edx, byte [b_spc]
        imul eax, edx
        add eax, [datalba]
        push ecx
        shr ecx, 4
        mov dx, [fr_seg]
        add dx, cx
        mov es, dx
        mov edx, [run_n]
        movzx ecx, byte [b_spc]
        imul ecx, edx
        call bios_read
        pop ecx
        jc .err
        mov eax, [run_n]
        imul eax, [clusbytes]
        cmp eax, [f_left]
        jbe .b
        mov eax, [f_left]
.b:     sub [f_left], eax
        add ecx, eax
        mov eax, [f_next]
        mov [f_clus], eax
        jmp .lp
.end:   mov eax, [f_clus]               ; the size read: the chain ends here, at an end mark;
        test eax, eax                   ; one that loops has none (B22)
        jz .done
.past:  cmp eax, 0FFFFFFFFh             ; a FAT sector not read
        je .err
.bad:   mov byte [fat_bad], 1
        jmp .err
.done:  mov es, [fr_seg]
        pop edx
        pop eax
        clc
        ret
.err:   mov es, [fr_seg]
        pop edx
        pop eax
        stc
        ret
