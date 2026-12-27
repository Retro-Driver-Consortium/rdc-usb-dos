; rdcubs.asm - the boot sector of a FAT12 or FAT16 floppy or partition that starts
; RDCUBOOT.BIN, the loader of design record 0017 (Phase 15): it reads that file from the root
; directory to 0800:0000 and runs it with DL the drive it was started from, the disk's BPB
; left at 0:7C0Bh for the loader. A 386 at least. From WINUSB 1.4-pre's src/dos/wubootbs.asm,
; its lines placed by scripts/arrival/boot-ranges.json, with record 0017's edits B5, B9 and
; B13 (section 10.1).
;
; Build: nasm -f bin -o RDCUBS.BIN rdcubs.asm

        bits 16
        org 7C00h

LOADSEG equ 0800h               ; WUBOOT.BIN at 8000h
FATBUF  equ 0500h               ; two FAT sectors (a FAT12 entry may span two)
DIRBUF  equ 0900h               ; one root directory sector

; variables below the boot sector, BP-relative (BP = 7C00h); the stack is below them
V_FAT   equ -4                  ; first FAT sector
V_DATA  equ -8                  ; first data sector
V_FSEC  equ -12                 ; FAT sector in FATBUF
V_EXT   equ -13                 ; 1: EDD packet reads
V_F16   equ -14                 ; 1: FAT16

        jmp short start
        nop
bpb_oem         db 'RDCUBOOT'
bpb_bps         dw 512
bpb_spc         db 1
bpb_rsvd        dw 1
bpb_nfats       db 2
bpb_rootents    dw 224
bpb_totsec16    dw 2880
bpb_media       db 0F0h
bpb_spf         dw 9
bpb_spt         dw 18
bpb_heads       dw 2
bpb_hidden      dd 0
bpb_totsec32    dd 0
bpb_drive       db 0
                db 0
                db 29h
                dd 0
                db 'RDCUBOOT   '
bpb_fstype      db 'FAT12   '

%define B(x) bp + (x - $$)

start:  xor ax, ax
        mov ds, ax
        mov es, ax
        mov bp, 7C00h
        mov ss, ax                      ; no interrupt before the next instruction (a 386)
        lea sp, [bp-16]
        sti
        cld
        mov [B(bpb_drive)], dl
        or dword [bp+V_FSEC], -1
        ; EDD packet reads where the BIOS has them (partitions past the CHS limit)
        mov ah, 41h
        mov bx, 55AAh
        int 13h
        jc .noext
        cmp bx, 0AA55h
        je .ext
.noext: xor cx, cx
.ext:   and cl, 1
        mov [bp+V_EXT], cl
        ; FAT, root directory and data area (sector numbers from the start of the disk)
        movzx eax, word [B(bpb_rsvd)]
        add eax, [B(bpb_hidden)]
        mov [bp+V_FAT], eax
        movzx ecx, byte [B(bpb_nfats)]
        movzx edx, word [B(bpb_spf)]
        imul ecx, edx
        add eax, ecx
        push eax                        ; the root directory
        movzx ecx, word [B(bpb_rootents)]
        add cx, 15
        shr cx, 4
        add eax, ecx
        mov [bp+V_DATA], eax
        ; FAT12 or FAT16: the file system type of the extended BPB (WUBOOT.COM and mkwuboot.py
        ; write it from the cluster count)
        cmp byte [B(bpb_fstype)+4], '6'
        sete [bp+V_F16]
        ; the root directory: WUBOOT.BIN
        pop eax
.dir:   cmp eax, [bp+V_DATA]
        jae nofile
        mov bx, DIRBUF
        call readsec
        mov di, bx
.ent:   cmp byte [di], 0
        je nofile
        mov si, fname
        mov cx, 11
        push di
        repe cmpsb
        pop di
        je found
        add di, 32
        cmp di, DIRBUF + 512
        jb .ent
        inc eax
        jmp .dir

ioerr:
nofile: mov si, msg_err
        mov cx, msg_len
        xor bx, bx                      ; page 0
.l:     lodsb
        mov ah, 0Eh
        int 10h
        loop .l
        xor ax, ax                      ; a key, then the BIOS's next device
        int 16h
        int 18h

found:  mov si, [di+1Ah]                ; first cluster
        push LOADSEG
        pop es
.clu:   cmp si, 2
        jb nofile                       ; empty, or a free cluster in the chain
        movzx eax, si
        dec ax
        dec ax
        movzx ecx, byte [B(bpb_spc)]
        mul ecx
        add eax, [bp+V_DATA]
        xor bx, bx
.sec:   call readsec
        inc eax
        mov dx, es
        add dx, 512 / 16
        mov es, dx
        loop .sec
        ; next cluster from the FAT
        movzx eax, si
        mov edx, eax
        cmp byte [bp+V_F16], 0
        jne .o16
        shr edx, 1                      ; FAT12: 1.5 bytes per entry
.o16:   add eax, edx
        push es
        push ds
        pop es
        mov bx, ax
        and bx, 511
        shr eax, 9
        add eax, [bp+V_FAT]
        cmp eax, [bp+V_FSEC]
        je .have
        mov [bp+V_FSEC], eax
        push bx
        mov bx, FATBUF
        call readsec
        inc eax
        mov bh, (FATBUF + 512) >> 8
        call readsec
        pop bx
.have:  pop es
        mov ax, [FATBUF+bx]
        cmp byte [bp+V_F16], 0
        jne .n16
        test si, 1
        jz .even
        shr ax, 4
.even:  and ah, 0Fh
        cmp ax, 0FF8h
        jmp .end
.n16:   cmp ax, 0FFF8h
.end:   jae run
        mov si, ax
        jmp .clu

run:    mov dl, [B(bpb_drive)]
        jmp LOADSEG:0000h

; EAX = sector, ES:BX = buffer (one sector); all registers kept
readsec:
        pushad
        mov di, 4                       ; tries
.try:   mov si, sp
        mov eax, [si+28]
        mov dl, [B(bpb_drive)]
        cmp byte [bp+V_EXT], 0
        je .chs
        push dword 0
        push eax
        push es
        push bx
        push word 1
        push word 16
        mov si, sp
        mov ah, 42h
        int 13h
        lea sp, [si+16]
        jmp .done
.chs:   xor edx, edx
        movzx ecx, word [B(bpb_spt)]
        div ecx
        inc dx
        mov cl, dl                      ; sector
        push eax
        pop ax
        pop dx
        div word [B(bpb_heads)]
        mov dh, dl                      ; head
        mov ch, al                      ; cylinder
        shl ah, 6
        or cl, ah
        mov dl, [B(bpb_drive)]
        mov ax, 0201h
        int 13h
.done:  jnc .ok
        xor ah, ah
        int 13h
        dec di
        jnz .try
        jmp ioerr
.ok:    popad
        ret

fname           db 'RDCUBOOTBIN'
msg_err         db 'No RDCUBOOT.BIN'
msg_len         equ $ - msg_err

        times 510 - ($ - $$) db 0
        dw 0AA55h
