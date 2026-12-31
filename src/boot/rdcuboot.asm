; rdcuboot.asm - RDCUBOOT.BIN, the loader of design record 0017 (Phase 15), as its steps 2
; and 3 build it (sections 10.2 and 10.3), and steps 4 and 5 (sections 10.4, 10.4.1 and 10.5). Started by src/boot/rdcubs.asm at 0800:0000 with DL
; its drive and the disk's BPB at 0:7C0Bh, with no DOS and no XMS driver, it checks that it
; was read whole (its length in its header, the CRC-32 of the rest in its last four bytes,
; which scripts/bootcrc.py writes), moves itself below the top of conventional memory, reads
; the BPB and RDCUBOOT.CFG, scans the BIOS's memory map (E820h, else E801h, else 88h), takes a
; block at the top of the extended memory that starts at 1 MB, sized from RDCUCORE.BIN's
; header, moves the image into it by INT 15h 87h with its page tables (the core window's two,
; design record 0042, section 3.3), and starts it as
; RDCUDOS.SYS does in real mode, with rdcu_params.mode 2: the image waits for the USB disk
; and makes it drive 80h of its INT 13h map (step 3). The loader then serves that disk
; through INT 13h as drive 80h, the controllers kept running and the image called back to
; back for each request, the BIOS's hard disks after it and those of its controllers taken out
; (section 10.4.1), the block and the resident part
; hidden through INT 15h and 40:13h, and starts its first sector (step 4); RDCUDOS.SYS asks it
; through INT 13h to stop and, where its INIT fails, to start again (step 5). A 386, started
; in real mode; once a memory manager has put DOS in V86 mode the image is called through its
; VCPI server, as RDCUDOS.SYS calls its own (record 0017, section 7; task 15.6), the server's
; page table 0 in a page kept just above the resident part. From WINUSB 1.4-pre's
; src/dos/wuboot.asm, its lines placed by scripts/arrival/boot-ranges.json, with record 0017's
; edits B6, B13 and B15 to B19; the lines that are not WINUSB's are written new (sections 10.2
; to 10.5, and section 7).
;
; Memory while it runs: the boot sector's stack below 7C00h, this file at 8000h until it moves
; itself below the top of conventional memory; at 20000h-3FFFFh the reader's buffers, a page
; table being built, the image's lines and a part of the image on its way to the block.
;
; Build: nasm -f bin -I src/boot/ -I src/dos/ -DRDCU_CONTRACT=n -o RDCUBOOT.BIN rdcuboot.asm
;        python scripts/bootcrc.py RDCUBOOT.BIN

        bits 16
        org 0
OPT_DEBUG       equ 0020h
OPT_NOHID       equ 0080h
OPT_COM1        equ 0200h
OPT_NOKBC       equ 0400h
OPT_SCREEN      equ 00010000h
OPT_NOXHCI      equ 00040000h
OPT_NOEHCI      equ 00080000h
OPT_NOOHCI      equ 00100000h
OPT_NOUHCI      equ 00200000h
OPT_NOROUTE     equ 00400000h
SEL_CODE32      equ 08h
SEL_DATA32      equ 10h
SEL_CODE16      equ 18h
SEL_DATA16      equ 20h
SEL_TSS         equ 28h
SEL_VCPI        equ 30h             ; the VCPI server's three descriptors (record 0017, section 7)
CORE_POOL       equ 3840 * 1024     ; RDCUDOS.SYS's default (design record 0042, section 3.3)
LINK_BASE       equ 80004000h

FATSEG          equ 2000h           ; two FAT sectors
DIRSEG          equ 2040h           ; one root directory sector
PTSEG           equ 2100h           ; a page table being built (4 KB)
DISKSEG         equ 2200h           ; WINF_DISKS result
BUFSEG          equ 3000h           ; file data (64 KB)
MAXE            equ 64              ; E820h entries kept: the BIOS's at most MAXE - 4 (B17)
RDCU_NENT       equ 4               ; the image's entries, as rdcudos.asm has them
EXT_TOP         equ 0FFFFF000h      ; the end of the extended memory taken at most: below 4 GB (B15)
SUMSEG          equ 2300h           ; the image's lines of its start (rdcutest.h, text_lin)
SUM_MAX         equ 2048
CORE_WINDOW     equ 800000h         ; the core window, two page tables (record 0002, section 4.14; design record 0042, section 3.3)
; the image's entries and the timer entry's arguments and results (rdcutest.h, rdcuent.asm)
RDCU_E_INIT     equ 0
RDCU_E_TIMER    equ 2
RDCU_TA_HOOK    equ 0
RDCU_TA_BOOT    equ 1
RDCU_TA_I13     equ 3
RDCU_TA_STOP    equ 5
RDCU_TA_START   equ 6
RDCU_TR_BOOTED  equ 4
RDCU_TR_NOUSB   equ 8
RDCU_TR_STOPPED equ 16
RDCU_PF_TSC     equ 2
RDCU_SW_NORTCCHK equ 1
RDCU_MODE_BOOT  equ 2
RDCU_PARAMS_MAGIC equ 32504452h    ; the init parameters' mark (rdcutest.h)
RDCU_HDR_MODES  equ 4D440000h       ; the header's +48: 'MD', and bit n for mode n (rdcutest.h)
RDCU_HAND_MAGIC equ 444E4852h       ; 'RHND': struct rdcu_hand (rdcutest.h; record 0017, section 10.5)
RDCU_HAND_AH    equ 0F7h            ; INT 13h's function of the hand-over, DL 80h (question 787)
RDCU_HAND_SIG   equ 55434452h       ; 'RDCU' in EBX: asked by RDCUDOS.SYS
RDCU_HAND_ANS   equ 544F4F42h       ; 'BOOT' in EBX: answered by this loader
RDCU_HAND_VER   equ 0001h
RDCU_HAND_MAX   equ 16              ; the controllers each list holds
RDCU_TA_BIOS    equ 4               ; a BIOS disk's sector in bios_in (record 0017, section 10.4.1)
RDCU_TO_OUT     equ 1               ; struct rdcu_hand's bios: taken out of the numbers
RDCU_TO_NOTREADY equ 2              ; kept, answered "not ready"
BD_MAX          equ 8               ; the BIOS's hard disks read and numbered, at most (section 6)
BD_SECS         equ 8               ; the sectors read of one, at most (the image names four)
%ifndef RDCU_CONTRACT
%error RDCU_CONTRACT (the core contract's version) is not defined: build with scripts\build.ps1
%endif

; ===========================================================================
; init part: runs once, at 0800:0000 and then from its copy below the resident part
; ===========================================================================
; ---------------------------------------------------------------------------
; the first sector: the header and the check that the file was read whole, their code and
; data in the file's first 512 bytes, so that the check runs on a file loaded short
; (questions 679 and 723)
        jmp short init_entry
hdr_magic       db 'RDCUBOOT'
hdr_len         dw file_end - $$        ; the file's length; its last four bytes the CRC-32
                                        ; of the bytes before them (scripts/bootcrc.py)
msg_short       db 'RDCUBOOT.BIN was not read whole', 13, 10
msg_short_len   equ $ - msg_short

; CF clear where the CRC-32 of the bytes hdr_len covers, less the last four, is the value in
; those four. DX kept.
selfchk:
        push dx
        mov dx, [hdr_len]
        cmp dx, 512 + 4
        jb .bad
        sub dx, 4
        xor si, si
        mov eax, 0FFFFFFFFh
.b:     xor al, [si]
        mov cx, 8
.bit:   shr eax, 1
        jnc .nx
        xor eax, 0EDB88320h
.nx:    loop .bit
        inc si
        cmp si, dx
        jb .b
        not eax
        cmp eax, [si]
        je .ok
.bad:   pop dx
        stc
        ret
.ok:    pop dx
        clc
        ret

init_entry:
        cli
        mov ax, cs
        mov ds, ax
        xor ax, ax
        mov ss, ax
        mov sp, 7BF0h
        sti
        cld
        call selfchk                    ; before anything of the file is used (question 723)
        jnc .whole
        mov si, msg_short               ; the line by its length, as the boot sector shows its own
        mov cx, msg_short_len
        xor bx, bx
.sl:    lodsb
        mov ah, 0Eh
        int 10h
        loop .sl
        xor ax, ax                      ; a key, then the BIOS's next device
        int 16h
        int 18h
.whole: xor ax, ax                      ; 0 for the BPB's copy below, as WINUSB has it
        mov [bootdrv], dl
        ; the BPB of the boot disk (0:7C0Bh)
        push ds
        pop es
        mov ds, ax
        mov si, 7C0Bh
        mov di, bpb
        mov cx, 51
        rep movsb
        push es
        pop ds
        mov si, msg_banner
        call print
        ; the time stamp counter by CPUID alone, as RDCUDOS.SYS finds it (question 751); a
        ; processor without one is served by the PIT clock, its IRQ0s counted (question 421)
        pushfd
        pop eax
        mov ecx, eax
        xor eax, 200000h
        push eax
        popfd
        pushfd
        pop eax
        push ecx
        popfd
        xor eax, ecx
        test eax, 200000h
        jz .notsc
        mov eax, 1
        cpuid
        test dl, 10h
        jz .notsc
        mov byte [have_tsc], 1
.notsc:
        ; a second start of this loader with its resident part in place, its mark where
        ; INT 15h or INT 13h points (with /NOHIDE only INT 13h is hooked): refused, so
        ; that the memory is not taken twice (question 724)
        mov bx, 15h*4+2
.seen:  xor ax, ax
        mov es, ax
        mov es, [es:bx]
        mov si, res_sig
        mov di, si
        mov cx, 8
        repe cmpsb
        je .twice
        cmp bx, 13h*4+2
        mov bx, 13h*4+2
        jne .seen
        jmp .fresh
.twice: mov si, msg_again
        jmp fatal
.fresh:
        ; the resident part ends where conventional memory ended: the copy of this file goes
        ; below that, its resident part at a kilobyte boundary
        push 40h
        pop es
        mov ax, [es:13h]
        mov [oldkb], ax
        sub ax, 4                       ; the page for a VCPI server's page table 0 (record 0017,
        and ax, 0FFFCh                  ; section 7): 4 KB aligned, at the top, the resident part
        push ax                         ; below it (task 15.6)
        shl ax, 6
        mov [vpt_seg], ax
        pop ax
        sub ax, RES_KB
        mov [lowkb], ax
        shl ax, 6
        sub ax, (res_start - $$) >> 4
        cmp ax, 4000h                   ; above the buffers
        jb .nomem
        mov es, ax
        xor si, si
        xor di, di
        mov cx, res_end
        rep movsb
        push es
        push .moved
        retf
.nomem: mov si, msg_lowmem
        jmp fatal
.moved: push cs
        pop ds
        push cs
        pop es
        mov [rm_seg], cs
        movzx eax, word [rm_seg]
        shl eax, 4
        mov [drv_lin], eax
        mov [pm32_base+1], eax          ; mov ebp, imm32 in pm32
        xor ax, ax                      ; the BIOS's vectors (A20 through INT 15h)
        mov es, ax
        mov eax, [es:15h*4]
        mov [old15], eax
        push cs
        pop es

        call disk_init                  ; a BPB the reader cannot read: refused (question 676)
        mov si, msg_bpb
        jc fatal
        call read_cfg
        call mem_scan
        jc fatal
        call core_size                  ; the image's header read and checked (questions 728 and 750)
        jc fatal
        call take_block
        jc fatal
        call load_image                 ; the image moved into the block (step 3)
        jc fatal
        push cs
        pop es
        call hide_mem                   ; the memory to hide made ready before the image runs:
        mov si, msg_split               ; once it has run, it is hidden on every way out
        jc fatal                        ; (question 752)
        call setup_pm
        mov si, msg_move                ; a page table not moved: stopped before the image runs
        cmp byte [pt_bad], 0
        jne fatal
        call boot_params                ; the init entry's parameters, mode 2 (step 3)

        mov si, msg_start
        call print
        mov byte [core_ok], 1
        mov eax, RDCU_E_INIT
        mov ebx, [drv_lin]
        add ebx, params
        call callcore
        test eax, eax
        jz .inited
        call unhook08
        mov si, msg_initfail
        jmp fatal
.inited:
        call bios_scan                  ; the BIOS's hard disks read for the take-out (section 10.4.1)
        call usb_boot                   ; the image's wait for the disk, its lines (step 3)
        call usb_serve                  ; served through INT 13h (step 4), else stopped (question 748)
        cmp byte [disk_ok], 2           ; a disk served: its geometry (section 5)
        jne .hide
        call disk_geom
.hide:  ; the memory hidden and the resident part kept once the image has run, whatever it
        ; found (question 752): INT 13h, INT 15h and the BIOS data area
        mov si, msg_kept
        call print
        mov eax, [ext_end]
        sub eax, [cbase]
        shr eax, 10
        call print_dec
        mov si, msg_kept2
        call print
        mov eax, [cbase]
        shr eax, 10
        call print_dec
        mov si, msg_kept3
        call print
        cli
        xor ax, ax
        mov es, ax
        mov eax, [es:13h*4]
        mov [old13], eax
        mov eax, [es:15h*4]
        mov [old15], eax
        mov word [es:13h*4], int13
        mov [es:13h*4+2], cs
        cmp byte [cfg_nohide], 0
        jne .nohide
        mov word [es:15h*4], int15
        mov [es:15h*4+2], cs
.nohide:
        mov ax, [lowkb]
        mov [es:413h], ax
        cmp byte [disk_ok], 2           ; the BIOS's hard disks one number up while the disk is
        jne .nomove                     ; served (record 0017, section 10.4; question 789)
        mov al, [es:475h]
        mov [nbioshd], al
        call bios_number                ; those kept numbered from 81h (record 0017, section 10.4.1)
        mov al, [nkept]
        inc al
        mov [es:475h], al
        mov byte [serving], 1
.nomove:
        sti
        mov si, msg_nodisk              ; no USB disk: stopped, the memory hidden (question 752)
        cmp byte [disk_ok], 0
        je fatal
        mov si, msg_nosig               ; its first sector not read, or no start sector
        cmp byte [disk_ok], 2
        jne fatal
        mov si, msg_serve
        call print
        cli
        ; the first sector of the USB disk at 0:7C00h, DL = 80h (ES is 0 here)
        mov si, mbrcache
        mov di, 7C00h
        mov cx, 256
        rep movsw
        xor ax, ax
        mov ds, ax
        mov es, ax
        mov ss, ax
        mov sp, 7C00h
        xor bx, bx
        xor cx, cx
        xor si, si
        xor di, di
        xor bp, bp
        mov dx, 0080h
        sti
        jmp 0:7C00h

; SI = message: shown, then wait for a key and boot the next device (INT 18h). A read of the
; boot disk that failed because the FAT reader refused the chain says so instead (B21, B22),
; whichever caller of file_read gave the read error's line.
fatal:  cmp si, msg_ioerr
        jne .say
        cmp byte [cs:fat_bad], 0
        je .say
        mov si, msg_badfat
.say:   call print
        mov si, msg_fatal
        call print
        xor ax, ax
        int 16h
        int 18h
        int 19h

; ---------------------------------------------------------------------------
; console
print:  push ax
        push bx
        push si
.l:     lodsb
        test al, al
        jz .x
        cmp al, 10
        jne .c
        mov al, 13
        call putc
        mov al, 10
.c:     call putc
        jmp .l
.x:     pop si
        pop bx
        pop ax
        ret
putc:   push bx
        mov ah, 0Eh
        mov bx, 0007h
        int 10h
        pop bx
        ret
; EAX unsigned decimal
print_dec:
        pushad
        mov ebx, 10
        xor cx, cx
.d:     xor edx, edx
        div ebx
        push dx
        inc cx
        test eax, eax
        jnz .d
.o:     pop ax
        add al, '0'
        call putc
        loop .o
        popad
        ret

; ---------------------------------------------------------------------------
; the boot file system (record 0017, section 10.1), and the check of the image's header that
; RDCUDOS.SYS makes (rdculd.inc; record 0002, section 4.38)
%include "rdcubfat.inc"
%define RDCU_LD_HDR_ONLY
%include "rdculd.inc"


; ---------------------------------------------------------------------------
; RDCUBOOT.CFG (optional; its name a draft, question 425): options, as on WINUSB.SYS's command
; line where they exist
;   /DISK:n   boot the n-th USB disk (1 = the first found), default: the first USB disk
;             whose first sector has a boot signature
;   /WAIT:s   wait up to s seconds for the USB disk (default 15)
;   /S        the core's log on the screen too      /D      debug log (port E9h / COM1)
;   /COM1     the core's log on COM1 (else port E9h)
;   /NOXHCI /NOEHCI /NOOHCI /NOUHCI   leave those controllers alone (and their USB keyboards
;             to the BIOS)
;   /NOROUTE  leave Intel xHCI port routing as found
;   /NOHIDE   INT 15h is not hooked: the next system sees the core's memory as free
; Text after ';' on a line is a comment.
n_cfg           db 'RDCUBOOTCFG'
n_core          db 'RDCUCOREBIN'
cfg_disk        db 0
cfg_nohide      db 0
cfg_wait        dw 15
cfg_opts        dd OPT_NOHID | OPT_NOKBC        ; no keyboard or mouse class (record 0017, section 3)
cfg_tab:
        db '/DISK:', 0
        dw o_disk
        db '/WAIT:', 0
        dw o_wait
        db '/S', 0
        dw o_screen
        db '/D', 0
        dw o_debug
        db '/COM1', 0
        dw o_com1
        db '/NOXHCI', 0
        dw o_noxhci
        db '/NOEHCI', 0
        dw o_noehci
        db '/NOOHCI', 0
        dw o_noohci
        db '/NOUHCI', 0
        dw o_nouhci
        db '/NOROUTE', 0
        dw o_noroute
        db '/NOHIDE', 0
        dw o_nohide
        db 0

read_cfg:
        mov si, n_cfg
        call find_file
        jc .x
        push BUFSEG
        pop es
        call file_read
        jc .x
        cmp ecx, 4096
        jbe .n
        mov ecx, 4096
.n:     mov di, cx                      ; at most 4,096: a 16-bit address
        mov byte [es:di], 0
        push ds
        push es
        pop ds
        xor si, si
        ; upper case, comments out
.up:    mov al, [si]
        test al, al
        jz .tok
        cmp al, ';'
        jne .u1
.cm:    mov byte [si], ' '
        inc si
        mov al, [si]
        test al, al
        jz .tok
        cmp al, 10
        jne .cm
.u1:    cmp al, 'a'
        jb .u2
        cmp al, 'z'
        ja .u2
        sub byte [si], 20h
.u2:    inc si
        jmp .up
.tok:   pop ds
        xor si, si
.next:  mov al, [es:si]
        test al, al
        jz .x
        cmp al, '/'
        je .opt
        inc si
        jmp .next
.opt:   mov bx, cfg_tab
.t:     cmp byte [bx], 0
        je .skip
        mov di, si
.c:     mov al, [bx]
        inc bx
        test al, al
        jz .hit
        cmp al, [es:di]
        jne .miss
        inc di
        jmp .c
.miss:  cmp byte [bx-1], 0          ; to the end of this entry
        je .mx
        inc bx
        jmp .miss
.mx:    add bx, 2
        jmp .t
.hit:   ; the option must end here (or take its number)
        mov al, [es:di]
        cmp byte [es:di-1], ':'
        je .call
        cmp al, ' '
        jbe .call
        cmp al, '/'
        je .call
        add bx, 2
        jmp .t
.call:  mov si, di
        call [bx]
        jmp .next
.skip:  inc si
        jmp .next
.x:     push cs
        pop es
        ret

; ES:SI = digits -> EAX (SI past them)
cfg_num:
        xor eax, eax
.d:     movzx edx, byte [es:si]
        sub dl, '0'
        cmp dl, 9
        ja .x
        imul eax, eax, 10
        add eax, edx
        inc si
        jmp .d
.x:     ret
o_disk: call cfg_num
        mov [cfg_disk], al
        ret
o_wait: call cfg_num
        mov [cfg_wait], ax
        ret
o_screen:
        or dword [cfg_opts], OPT_SCREEN
        ret
o_debug:
        or dword [cfg_opts], OPT_DEBUG
        ret
o_com1: or dword [cfg_opts], OPT_COM1
        ret
o_noxhci:
        or dword [cfg_opts], OPT_NOXHCI
        ret
o_noehci:
        or dword [cfg_opts], OPT_NOEHCI
        ret
o_noohci:
        or dword [cfg_opts], OPT_NOOHCI
        ret
o_nohide:
        mov byte [cfg_nohide], 1
        ret
o_nouhci:
        or dword [cfg_opts], OPT_NOUHCI
        ret
o_noroute:
        or dword [cfg_opts], OPT_NOROUTE
        ret

; ---------------------------------------------------------------------------
; memory: the BIOS memory map, the extended memory that starts at 1 MB (its end: ext_end)
ext_end         dd 0
e820tmp         times 24 db 0

mem_scan:
        xor ebx, ebx
        mov word [e820n], 0
.l:     mov eax, 0E820h
        mov edx, 534D4150h
        mov ecx, 20
        mov di, e820tmp
        push ds
        pop es
        int 15h
        jc .end
        cmp eax, 534D4150h
        jne .end
        mov ax, [e820n]
        cmp ax, MAXE - 4                ; room for the splits
        jae .many                       ; more than the table keeps: refused (B17)
        mov dx, 20
        mul dx
        mov di, e820t
        add di, ax
        mov si, e820tmp
        mov cx, 20
        rep movsb
        inc word [e820n]
        test ebx, ebx
        jnz .l
.end:   ; the usable entry that holds 1 MB, below 4 GB
        mov cx, [e820n]
        mov si, e820t
.f:     jcxz .noe820
        cmp dword [si+16], 1
        jne .fn
        cmp dword [si+4], 0
        jne .fn
        mov eax, [si]
        cmp eax, 100000h
        ja .fn
        call e820_end                   ; its end, EXT_TOP at or past that (B15)
        cmp eax, 100000h
        jbe .fn
        mov [ext_end], eax
        call ext_join                   ; and each usable entry that follows it (B15)
        jmp .have
.fn:    add si, 20
        dec cx
        jmp .f
.noe820:
        cmp word [e820n], 0             ; a map with no usable memory at 1 MB: refused (B16)
        jne .nomap
        mov ax, 0E801h
        int 15h
        jc .e88
        test ax, ax
        jnz .e801
        mov ax, cx
        mov bx, dx
.e801:  movzx eax, ax
        shl eax, 10
        add eax, 100000h
        cmp eax, 1000000h
        jb .lo
        movzx ebx, bx
        shl ebx, 16
        add eax, ebx
        jnc .lo
        mov eax, EXT_TOP                ; at or past 4 GB (B15)
.lo:    mov [ext_end], eax
        jmp .have
.e88:   mov ah, 88h
        int 15h
        jnc .k88
        xor ax, ax                      ; no answer: no extended memory (B16)
.k88:
        movzx eax, ax
        shl eax, 10
        add eax, 100000h
        mov [ext_end], eax
.have:  and dword [ext_end], 0FFFFF000h
        clc
        ret
.many:  mov si, msg_many
        stc
        ret
.nomap: mov si, msg_nomap
        stc
        ret

; SI = an E820h entry that begins below 4 GB -> EAX = its end, EXT_TOP where it ends at or past
; that (B15)
e820_end:
        push edx
        mov eax, [si]
        mov edx, [si+12]
        add eax, [si+8]
        adc edx, 0
        jnz .top
        cmp eax, EXT_TOP
        jbe .x
.top:   mov eax, EXT_TOP
.x:     pop edx
        ret

; ext_end carried to the end of each usable entry that begins where it ends, so that a map
; the BIOS gives in parts is taken whole (B15)
ext_join:
        pushad
.again: mov ebx, [ext_end]
        cmp ebx, EXT_TOP
        jae .x
        mov cx, [e820n]
        mov si, e820t
.f:     jcxz .x
        cmp dword [si+16], 1
        jne .n
        cmp dword [si+4], 0
        jne .n
        cmp [si], ebx
        jne .n
        call e820_end
        cmp eax, ebx
        jbe .n                          ; an empty entry
        mov [ext_end], eax
        jmp .again
.n:     add si, 20
        dec cx
        jmp .f
.x:     popad
        ret

; ---------------------------------------------------------------------------
; RDCUCORE.BIN's sizes, for the block: tables (16 KB), image, BSS and stack, pool
filesize        dd 0
imgtotal        dd 0
coresize        dd 0
cbase           dd 0
dst             dd 0


; RDCUCORE.BIN's header, its first 64 bytes, checked as RDCUDOS.SYS's load_core checks it: the
; magic, the link base, the number of entries and the header's addresses held to one another
; (rdculd.inc; record 0002, section 4.38), the core contract's version and the core window
; (record 0002, section 4.14); and the mode 2 the image must serve (question 750). The sizes,
; the entries and the stack kept (question 728); the first part read stays in BUFSEG for
; load_image. CF set: SI = the line.
n_coremark      equ 49434452h                   ; 'RDCI', the image's magic (rdcudos.asm)
chunk           dd 0                            ; the first part's bytes, in BUFSEG
core_size:
        mov si, n_core
        call find_file
        jnc .found
        mov si, msg_nocore
        stc
        ret
.found: push BUFSEG
        pop es
        call file_read
        push cs
        pop es
        jc .ioerr
        mov [chunk], ecx
        cmp ecx, 64
        jb .bad
        push ds
        push BUFSEG
        pop ds
        xor bx, bx
        cmp dword [bx], n_coremark
        jne .bad1
        cmp dword [bx+4], LINK_BASE
        jne .bad1
        cmp dword [bx+36], RDCU_NENT
        jne .bad1
        call rdcu_hdr_sane
        jc .bad1
        cmp dword [bx+44], RDCU_CONTRACT
        jne .ver
        mov eax, [bx+48]
        and eax, 0FFFF0000h | (1 << RDCU_MODE_BOOT)
        cmp eax, RDCU_HDR_MODES | (1 << RDCU_MODE_BOOT)
        jne .mode
        cmp dword [bx+52], RDCU_PARAMS_MAGIC
        jne .bad1
        mov eax, [bx+8]
        sub eax, LINK_BASE
        mov [cs:filesize], eax
        mov eax, [bx+12]
        sub eax, LINK_BASE
        mov [cs:imgtotal], eax
        mov eax, [bx+32]
        mov [cs:img_stack], eax
        mov si, 16                      ; +16 to +28: the entries
        mov di, img_entry
        mov cx, RDCU_NENT
        rep movsd
        pop ds
        mov eax, [imgtotal]             ; the tables, the image and the pool in the window
        add eax, 4000h + 0FFFh
        and eax, 0FFFFF000h
        add eax, CORE_POOL
        cmp eax, CORE_WINDOW
        ja .big
        clc
        ret
.ver:   pop ds
        mov si, msg_corever
        stc
        ret
.mode:  pop ds
        mov si, msg_mode
        stc
        ret
.big:   mov si, msg_window
        stc
        ret
.bad1:  pop ds
.bad:   mov si, msg_badcore
        stc
        ret
.ioerr: mov si, msg_ioerr
        stc
        ret

; the block for the image, from imgtotal and ext_end: cbase. CF set: SI = the line.
take_block:
        ; the block: below the end of the extended memory, 64 KB aligned, above 2 MB
        mov eax, [imgtotal]
        add eax, 4000h + 0FFFh
        and eax, 0FFFFF000h
        mov [coresize], eax
        add eax, CORE_POOL
        add eax, 1000h                  ; the core window's second page table, after the pool
        mov edx, [ext_end]
        sub edx, eax
        jc .nomem
        and edx, 0FFFF0000h
        cmp edx, 200000h
        jb .nomem
        mov [cbase], edx
        clc
        ret
.nomem: mov si, msg_himem
        stc
        ret


; the image moved into the block after its tables, by WINUSB's lines below, from the first
; part core_size left in BUFSEG; the bytes read counted and held to the header's length, so
; that a file longer or shorter than its header says is refused as RDCUDOS.SYS refuses it
; (record 0002, section 4.38); then its BSS and stack zeroed. CF set: SI = the line.
ld_got          dd 0
load_image:
        mov si, msg_load
        call print
        mov dword [ld_got], 0
        mov ecx, [chunk]
        mov edx, [cbase]
        add edx, 4000h
        mov [dst], edx
        ; the file, 64 KB at a time
.copy:  test ecx, ecx
        jz .eof
        add [ld_got], ecx               ; the bytes read, held to the header's length
        mov eax, [ld_got]
        cmp eax, [filesize]
        ja .bad
        inc ecx
        and ecx, 0FFFFFFFEh
        mov esi, BUFSEG << 4
        mov edi, [dst]
        call hmove
        jc .mverr
        add [dst], ecx
        mov al, '.'
        call putc
        push BUFSEG
        pop es
        call file_read
        jc .ioerr
        jmp .copy
.eof:   mov eax, [ld_got]               ; a file shorter than its header says: refused
        cmp eax, [filesize]
        jne .bad
        ; bss and stack: zeros
        push BUFSEG
        pop es
        xor di, di
        xor eax, eax
        mov cx, 4000h
        rep stosd
        mov edi, [cbase]
        add edi, 4000h
        add edi, [filesize]
        mov edx, [cbase]
        add edx, 4000h
        add edx, [imgtotal]
.z:     cmp edi, edx
        jae .zd
        mov ecx, edx
        sub ecx, edi
        cmp ecx, 10000h
        jbe .zl
        mov ecx, 10000h
.zl:    mov esi, BUFSEG << 4
        call hmove
        jc .mverr
        add edi, ecx
        jmp .z
.zd:    mov si, msg_crlf
        call print
        clc
        ret
.bad:   mov si, msg_badcore
        stc
        ret
.ioerr: mov si, msg_ioerr
        stc
        ret
.mverr: mov si, msg_move
        stc
        ret
.nomem: mov si, msg_himem
        stc
        ret

; ESI = source, EDI = destination (linear), ECX = bytes (even, at most 64 KB): INT 15h AH=87h
mv_gdt:         times 16 db 0
mv_src:         dw 0FFFFh, 0
                db 0, 93h, 0, 0
mv_dst:         dw 0FFFFh, 0
                db 0, 93h, 0, 0
                times 16 db 0
hmove:
        pushad
        push es
        mov [mv_src+2], si
        mov eax, esi
        shr eax, 16
        mov [mv_src+4], al
        mov [mv_src+7], ah
        mov [mv_dst+2], di
        mov eax, edi
        shr eax, 16
        mov [mv_dst+4], al
        mov [mv_dst+7], ah
        shr ecx, 1
        push ds
        pop es
        mov si, mv_gdt
        mov ah, 87h
        int 15h
        pop es
        popad
        ret

; ---------------------------------------------------------------------------
; descriptors, exception gates and the page tables of the core (as WINUSB.SYS in real mode)
set_desc:
        mov [gdt+bx], cx
        mov [gdt+bx+2], ax
        shr eax, 16
        mov [gdt+bx+4], al
        mov [gdt+bx+5], dl
        shr ecx, 16
        and cl, 0Fh
        or cl, dh
        mov [gdt+bx+6], cl
        mov [gdt+bx+7], ah
        ret

; a page table page from PTSEG to the block at offset EDI
pt_bad          db 0
pt_out:
        push esi
        push ecx
        add edi, [cbase]
        mov esi, PTSEG << 4
        mov ecx, 4096
        call hmove
        jnc .ok
        mov byte [pt_bad], 1            ; INT 15h 87h failed: seen once setup_pm has ended
.ok:    pop ecx
        pop esi
        ret
pt_clear:
        push es
        push PTSEG
        pop es
        xor di, di
        xor eax, eax
        mov cx, 1024
        rep stosd
        pop es
        ret

setup_pm:
        mov bx, SEL_CODE32
        xor eax, eax
        mov ecx, 0FFFFFh
        mov dx, 0C09Ah
        call set_desc
        mov bx, SEL_DATA32
        xor eax, eax
        mov ecx, 0FFFFFh
        mov dx, 0C092h
        call set_desc
        mov bx, SEL_CODE16
        mov eax, [drv_lin]
        mov ecx, 0FFFFh
        mov dx, 009Ah
        call set_desc
        mov bx, SEL_DATA16
        mov eax, [drv_lin]
        mov ecx, 0FFFFFh
        mov dx, 8092h
        call set_desc
        mov bx, SEL_TSS
        mov eax, [drv_lin]
        add eax, tss
        mov ecx, 67h
        mov dx, 0089h
        call set_desc
        mov eax, [drv_lin]
        add eax, gdt
        mov [gdtr+2], eax
        mov eax, [drv_lin]
        add eax, pm_idt
        mov [pm_idtr+2], eax
        mov eax, [drv_lin]
        add eax, pm32
        mov [pm_target], eax
        ; the VCPI switch's structure (record 0017, section 7), as RDCUDOS.SYS's setup_pm fills
        ; its own: the same GDT, IDT and entry; CR3 below, with the page directory
        mov [vsw_eip], eax
        mov eax, [drv_lin]
        add eax, gdtr
        mov [vsw_gdtr], eax
        mov eax, [drv_lin]
        add eax, pm_idtr
        mov [vsw_idtr], eax
        mov eax, [drv_lin]
        add eax, vcpi_sw
        mov [vcpi_sw_lin], eax
        mov cx, 0
.g:     mov bx, cx
        shl bx, 3
        mov si, cx
        imul si, si, exc1 - exc0
        add si, exc0
        movzx eax, si
        add eax, [drv_lin]
        mov [pm_idt+bx], ax
        mov word [pm_idt+bx+2], SEL_CODE32
        mov word [pm_idt+bx+4], 8E00h
        shr eax, 16
        mov [pm_idt+bx+6], ax
        inc cx
        cmp cx, 32
        jb .g
        mov eax, [cbase]
        mov [pd_phys], eax
        mov [vsw_cr3], eax
        ; page table 0: identity (0 - 4 MB)
        push es
        push PTSEG
        pop es
        xor di, di
        mov eax, 7
        mov cx, 1024
.i:     stosd
        add eax, 1000h
        loop .i
        pop es
        mov edi, 1000h
        call pt_out
        ; core window: 80000000h -> the block
        call pt_clear
        push es
        push PTSEG
        pop es
        mov eax, [cbase]
        or eax, 3
        mov edx, [coresize]
        add edx, CORE_POOL
        shr edx, 12
        cmp edx, 1024
        jbe .wl
        mov edx, 1024
.wl:    mov cx, dx
        xor di, di
.w:     stosd
        add eax, 1000h
        loop .w
        pop es
        mov edi, 2000h
        call pt_out
        ; the core window's second page table (design record 0042, section 3.3), as RDCUDOS.SYS's
        ; setup_pm fills its own: the pages past the first 4 MB, from 80400000h, the block's from
        ; cbase + 400000h on; the table after the pool, outside the window, so that the image,
        ; the MMIO table and the pool keep their addresses; empty where they fit 4 MB. core_size
        ; has held them to CORE_WINDOW, 8 MB, so the count is 1,024 at most.
        call pt_clear
        mov edx, [coresize]
        add edx, CORE_POOL
        shr edx, 12
        sub edx, 1024
        jbe .w2d
        cmp edx, 1024
        jbe .w2l
        mov edx, 1024
.w2l:   push es
        push PTSEG
        pop es
        mov eax, [cbase]
        add eax, 400000h + 3
        mov cx, dx
        xor di, di
.w2:    stosd
        add eax, 1000h
        loop .w2
        pop es
.w2d:   mov edi, [coresize]
        add edi, CORE_POOL
        call pt_out
        ; MMIO page table: empty
        call pt_clear
        mov edi, 3000h
        call pt_out
        ; page directory
        call pt_clear
        push es
        push PTSEG
        pop es
        mov eax, [cbase]
        add eax, 1007h
        mov [es:0], eax
        mov eax, [cbase]
        add eax, 2003h
        mov [es:512*4], eax
        mov eax, [cbase]                ; 80400000h: the second table, after the pool
        add eax, [coresize]
        add eax, CORE_POOL + 3
        mov [es:513*4], eax
        mov eax, [cbase]
        add eax, 3003h
        mov [es:768*4], eax
        pop es
        xor edi, edi
        call pt_out
        ret


; ---------------------------------------------------------------------------
; the image's start (design record 0017, section 10.3): written new here, in place of
; WINUSB's control block, its call of the core's interface for the disks and its wait

; The init entry's parameters (rdcutest.h, struct rdcu_params), mode 2: what RDCUDOS.SYS's
; rdcu_params gives (rdcuinit.inc) that a loader with no DOS has; INT 08h hooked on a
; processor with no counter, to count the IRQ0s for the PIT clock and pass them on
; (question 421), and nothing else hooked.
have_tsc        db 0
boot_params:
        mov eax, [drv_lin]
        add eax, st_block
        mov [p_shell_lin], eax
        mov eax, [coresize]
        add eax, 80000000h
        mov [p_pool_lin], eax
        mov eax, [cbase]
        add eax, [coresize]
        mov [p_pool_phys], eax
        xor eax, eax
        cmp byte [have_tsc], 0
        je .f
        mov al, RDCU_PF_TSC
.f:     mov [p_flags], eax
        mov eax, [drv_lin]
        add eax, i13disk
        mov [p_i13map_lin], eax
        mov eax, [drv_lin]              ; the INT 13h service's request block (step 4)
        add eax, i13rq
        mov [p_req_i13_lin], eax
        mov eax, [drv_lin]              ; the hand-over's block (step 5)
        add eax, hand
        mov [p_hand_lin], eax
        mov eax, [drv_lin]              ; the BIOS's hard disks' sectors (section 10.4.1)
        add eax, bios_in
        mov [p_bios_lin], eax
        mov eax, [cfg_opts]
        mov [p_opts], eax
        movzx eax, byte [cfg_disk]
        mov [p_boot_disk], eax
        movzx eax, word [cfg_wait]
        mov [p_boot_wait], eax
        pushad                          ; the PCI BIOS's last bus and mechanism (INT 1Ah B101h)
        push es
        mov ax, 0B101h
        xor edi, edi
        int 1Ah
        jc .nopci
        test ah, ah
        jnz .nopci
        cmp edx, 20494350h              ; 'PCI '
        jne .nopci
        movzx ecx, cl
        mov [p_pci_last], ecx
        movzx eax, al
        mov [p_pci_mech], eax
.nopci: pop es
        popad
        push es
        push SUMSEG
        pop es
        mov byte [es:0], 0              ; no lines until the image writes them
        cmp byte [have_tsc], 0
        jne .x
        xor ax, ax
        mov es, ax
        cli
        mov eax, [es:8*4]
        mov [old08], eax
        mov word [es:8*4], int08
        mov [es:8*4+2], cs
        mov byte [hooked08], 1
        sti
.x:     pop es
        ret

; INT 08h given back, where boot_params hooked it and it is still this loader's
unhook08:
        cmp byte [hooked08], 0
        je .x
        push es
        xor ax, ax
        mov es, ax
        cli
        cmp word [es:8*4], int08
        jne .y
        mov ax, cs
        cmp [es:8*4+2], ax
        jne .y
        mov eax, [old08]
        mov [es:8*4], eax
        mov byte [hooked08], 0
.y:     sti
        pop es
.x:     ret

; the parameters (rdcutest.h, struct rdcu_params, with its two fields of mode 2 and the
; hand-over's block at the end)
params:
p_pool_lin      dd 0
p_pool_phys     dd 0
p_pool_size     dd CORE_POOL
p_shell_lin     dd 0            ; st_block, linear
p_mode          dd RDCU_MODE_BOOT
p_flags         dd 0
p_text_lin      dd SUMSEG << 4  ; the image's lines of its start
p_text_size     dd SUM_MAX
p_pci_last      dd 0FFFFFFFFh   ; the last PCI bus by the PCI BIOS; FFFFFFFFh without one
p_pci_mech      dd 0
p_cb_lin        dd 0            ; none: in mode 2 the image keeps its own (rdcustor.c)
p_req_dos_lin   dd 0            ; no DOS
p_req_i13_lin   dd 0            ; i13rq, linear: the INT 13h service's request block (step 4)
p_i13map_lin    dd 0            ; i13disk, linear: drive 80h the disk the image chose
p_bios_lin      dd 0            ; bios_in, linear: the BIOS's hard disks read for the take-out (section 10.4.1)
p_kq_lin        dd 0            ; no keyboard controller
p_mspeed        dd 0
p_opts          dd 0            ; RDCUBOOT.CFG's switches
p_opts2         dd 0            ; none: the second table's switches are RDCUDOS.SYS's (record 0034, section 6)
p_own           dd RDCU_SW_NORTCCHK     ; the real-time clock's cross-check off (record 0017, section 3)
p_api_lin       dd 0            ; no interface
p_hcsw_lin      dd 0
p_irq_lin       dd 0
p_boot_disk     dd 0            ; /DISK:n
p_boot_wait     dd 0            ; /WAIT:s
p_hand_lin      dd 0            ; hand, linear: struct rdcu_hand (step 5)
p_params_magic  dd RDCU_PARAMS_MAGIC            ; 'RDP2': the parameters' mark (rdcutest.h, RDCU_PARAMS_MAGIC; record 0035, section 5)
p_set_lin       dd 0            ; no settings file in mode 2 (record 0035, section 5)
p_set_len       dd 0
p_set_path_lin  dd 0
p_ser_area_lin  dd 0            ; there is no DOS INT 14h handler in mode 2
p_req_ser_lin   dd 0
p_ini_lin       dd 0
p_ini_len       dd 0

; The boot loop, as RDCUDOS.SYS's (rdcuinit.inc, rdcu_usbboot; record 0002, section 4.3): the
; timer entry called back to back, interrupts on between the calls, until the image says its
; boot wait is over (the disk chosen, or its wait passed: rdcustor.c) or that USB is not
; started; bounded by the BIOS tick at /WAIT:s and BOOT_MORE seconds more. Then the image's
; lines, and disk_ok set where drive 80h of its INT 13h map is a disk (rdcubm.c, boot_pick).
BOOT_MORE       equ 30
disk_ok         db 0            ; 1 chosen by the image; 2 its first sector read with the boot
                                ; signature, served (step 4); 3 chosen and not so read
usb_boot:
        push es
        push 40h
        pop es
        movzx eax, word [cfg_wait]
        add eax, BOOT_MORE
        imul eax, eax, 18               ; BIOS ticks, about 18.2 a second
        call tick_start
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BOOT
        call callcore
        cmp eax, -1
        je .n
        test eax, RDCU_TR_BOOTED | RDCU_TR_NOUSB
        jnz .done
.n:     sti
        mov cx, 64
.w:     loop .w                         ; interrupts taken here
        call tick_past
        jb .l
        pop es
        mov si, msg_settle
        call print
        ret
.done:  pop es
        push ds
        push SUMSEG
        pop ds
        mov byte [SUM_MAX - 1], 0
        xor si, si
        call print
        pop ds
        cmp byte [i13disk], 0
        je .x
        mov byte [disk_ok], 1
.x:     ret

; Step 4 (record 0017, section 10.4): the disk the image chose served where its first sector
; is read through the INT 13h service with the boot signature (its sectors from the hand-over's
; block, which the image's mode 2 writes, rdcustor.c), the controllers kept running for it;
; else, or with no disk, the controllers stopped and handed back (question 748), the stop's
; line shown, and INT 08h given back.
usb_serve:
        cmp byte [disk_ok], 1
        jne .stop
        mov eax, [hand_secs]
        mov [dsecs], eax
        mov eax, [hand_secs+4]
        mov [dsecs+4], eax
        movzx eax, word [cfg_wait]      ; the bound of a start again (step 5), as usb_boot's
        add eax, BOOT_MORE
        imul eax, eax, 18
        mov [wait_ticks], eax
        call read_mbr
        jc .bad
        cmp word [mbrcache+510], 0AA55h
        jne .bad
        mov byte [disk_ok], 2
        ret
.bad:   mov byte [disk_ok], 3
.stop:  call usb_stop
        mov si, msg_stopped
        test al, al
        jz .said
        mov si, msg_nostop
.said:  call print
        call unhook08
        ret

; ---------------------------------------------------------------------------
; Section 10.4.1 (record 0017, section 6; questions 422 and 797): the BIOS's hard disks read
; through the BIOS before the image takes the controllers, as RDCUDOS.SYS reads them at INIT
; (rdcuinit.inc, rdcu_biosdisks): each of the first BD_MAX that 40:75h counts, its geometry
; (08h), its sector count (48h with 30 bytes) and EDD 3.0 device path (48h with 66 bytes,
; asked apart), and the sectors the image names one after the other (rdcubm.c, next_sector),
; each read by CHS with the BIOS's own geometry (question 801) into mbrcache and handed to the
; image by the timer entry with RDCU_TA_BIOS, which runs no worker. The image then decides at
; its boot wait's end which are taken out (rdcubm.c, boot_takeout) and says so in hand_bios.
; Written new (D43).
bios_scan:
        pushad
        push es
        mov eax, [drv_lin]
        add eax, mbrcache
        mov [bi_buf], eax
        push 40h
        pop es
        movzx cx, byte [es:75h]         ; 40:75h, the BIOS's count of hard disks
        cmp cx, BD_MAX
        jbe .n
        mov cx, BD_MAX
.n:     mov byte [bd_k], 0
        test cx, cx
        jz .x
.disk:  push cx
        movzx eax, byte [bd_k]
        mov [bi_drive], eax
        xor eax, eax
        mov [bi_chs], eax
        mov [bi_secs], eax
        mov [bi_secs+4], eax
        mov [bd_spt], al
        push cs
        pop es
        mov di, bi_edd                  ; no device path unless the BIOS gives one
        mov cx, 17
        cld
        rep stosd
        mov dl, [bd_k]                  ; the geometry: cylinders, heads, sectors
        add dl, 80h
        mov ah, 08h
        int 13h
        push cs
        pop es
        jc .nogeo
        mov al, cl
        and al, 3Fh
        jz .nogeo
        mov [bd_spt], al
        movzx eax, dh
        inc eax
        mov [bd_heads], eax
        movzx eax, cl
        shl eax, 2
        mov al, ch                      ; bits 9-8 from CL 7-6
        and eax, 3FFh
        inc eax
        mov [bd_cyls], eax
        imul eax, [bd_heads]
        movzx edx, byte [bd_spt]
        imul eax, edx
        mov [bi_chs], eax
.nogeo: mov dl, [bd_k]                  ; the extensions: the sector count, then the path
        add dl, 80h
        mov ah, 41h
        mov bx, 55AAh
        int 13h
        jc .noedd
        cmp bx, 0AA55h
        jne .noedd
        test cx, 1
        jz .noedd
        mov word [bd_eddbuf], 30
        mov si, bd_eddbuf
        mov dl, [bd_k]
        add dl, 80h
        mov ah, 48h
        int 13h
        jc .noedd
        mov eax, [bd_eddbuf+16]
        mov [bi_secs], eax
        mov eax, [bd_eddbuf+20]
        mov [bi_secs+4], eax
        mov word [bi_edd], 66           ; asked apart, so that a BIOS refusing 66 bytes keeps the
        mov si, bi_edd                  ; count above (record 0002, section 4.34)
        mov dl, [bd_k]
        add dl, 80h
        mov ah, 48h
        int 13h
        jnc .noedd
        mov word [bi_edd], 0            ; refused: no device path
.noedd: mov dword [bi_lba], 0           ; the sectors, as the image names them
        mov byte [bd_n], 0
.sec:   call bd_read
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_BIOS
        call callcore
        cmp eax, -1
        je .next
        inc byte [bd_n]
        cmp byte [bd_n], BD_SECS
        jae .next
        mov eax, [bi_next]
        cmp eax, 0FFFFFFFFh
        je .next
        mov [bi_lba], eax
        jmp .sec
.next:  inc byte [bd_k]
        pop cx
        dec cx
        jnz .disk
.x:     pop es
        popad
        ret

; sector bi_lba of BIOS disk 80h + bd_k into mbrcache by INT 13h 02h with the BIOS's geometry,
; three tries with a reset between them; bi_ok 1 where it was read, else 0, and so where the
; BIOS gave no geometry or the sector is past it
bd_read:
        pushad
        push es
        mov dword [bi_ok], 0
        movzx ecx, byte [bd_spt]
        test ecx, ecx
        jz .x
        mov eax, [bi_lba]
        xor edx, edx
        div ecx
        inc dx
        mov di, dx                      ; the sector, from 1
        xor edx, edx
        div dword [bd_heads]            ; EAX the cylinder, DL the head
        cmp eax, [bd_cyls]
        jae .x
        mov dh, dl
        mov ch, al
        mov cl, ah
        shl cl, 6
        mov ax, di
        or cl, al
        mov dl, [bd_k]
        add dl, 80h
        mov si, 3
.try:   push cs
        pop es
        mov bx, mbrcache
        mov ax, 0201h
        push cx
        push dx
        int 13h
        pop dx
        pop cx
        jnc .ok
        xor ah, ah
        push dx
        int 13h
        pop dx
        dec si
        jnz .try
        jmp .x
.ok:    mov dword [bi_ok], 1
.x:     pop es
        popad
        ret

; The BIOS's hard disks kept, numbered from 81h without a gap (record 0017, section 6; question
; 422): dmap's entry j the BIOS's own number of drive 81h + j, or 0 where that disk is answered
; "not ready" (ambiguous, question 799); a disk the image took out (hand_bios RDCU_TO_OUT) has
; no number, nor one past the BD_MAX-th; nkept the numbers given. An image that wrote no
; outcome leaves every disk kept, each one number up, as WINUSB has them.
bios_number:
        pusha
        xor bx, bx
        xor di, di
        movzx cx, byte [nbioshd]
        cmp cx, BD_MAX
        jbe .l0
        mov cx, BD_MAX
.l0:    jcxz .x
.l:     mov al, [hand_bios+bx]
        cmp al, RDCU_TO_OUT
        je .n
        mov ah, bl
        add ah, 80h
        cmp al, RDCU_TO_NOTREADY
        jne .k
        xor ah, ah
.k:     mov [dmap+di], ah
        inc di
.n:     inc bx
        loop .l
.x:     mov ax, di
        mov [nkept], al
        popa
        ret

; struct rdcu_biosin (rdcutest.h), as rdcuinit.inc's bios_in: one sector of a BIOS hard disk
; for the image's RDCU_TA_BIOS, with the disk's count, geometry and device path
                align 4
bios_in:
bi_drive        dd 0            ; the BIOS disk, 0 for 80h
bi_lba          dd 0
bi_buf          dd 0            ; mbrcache, linear
bi_ok           dd 0
bi_next         dd 0            ; the image's: the next sector to read, FFFFFFFFh none
bi_secs         dd 0, 0         ; the BIOS's count (48h), 0 unknown
bi_chs          dd 0            ; cylinders times heads times sectors (08h)
bi_edd          times 68 db 0   ; 48h asked for 66 bytes; its size word 0 where refused or not asked
bd_heads        dd 0
bd_cyls         dd 0
bd_k            db 0
bd_spt          db 0
bd_n            db 0
bd_eddbuf       times 30 db 0

read_mbr:
        pusha
        push es
        mov byte [i13wr], 0
        mov dword [i13lba], 0
        mov dword [i13lba+4], 0
        mov word [i13left], 1
        push cs
        pop es
        mov di, mbrcache
        call i13xfer
        pop es
        test ah, ah
        popa
        jnz .err
        clc
        ret
.err:   stc
        ret

; the BIOS geometry of the USB disk: from the ends of its partitions (as BIOSes do it), else
; from the BPB of a superfloppy, else 16 or 255 heads and 63 sectors
disk_geom:
        mov si, mbrcache + 446
        mov cx, 4
.p:     cmp byte [si+4], 0
        je .pn
        mov al, [si+6]
        and al, 3Fh
        jz .pn
        mov [gspt], al
        mov al, [si+5]
        inc al
        jz .pn
        cmp al, [gheads]
        jbe .pn
        mov [gheads], al
.pn:    add si, 16
        loop .p
        cmp byte [gheads], 0
        je .bpb
        cmp byte [gspt], 0
        jne .cyl
.bpb:   cmp word [mbrcache+11], 512
        jne .def
        mov ax, [mbrcache+24]
        test ax, ax
        jz .def
        cmp ax, 63
        ja .def
        mov bx, [mbrcache+26]
        test bx, bx
        jz .def
        cmp bx, 255
        ja .def
        mov [gspt], al
        mov [gheads], bl
        jmp .cyl
.def:   mov byte [gspt], 63
        mov byte [gheads], 16
        cmp dword [dsecs+4], 0
        jne .big
        cmp dword [dsecs], 1024 * 16 * 63
        jbe .cyl
.big:   mov byte [gheads], 255
.cyl:   movzx eax, byte [gheads]
        movzx ecx, byte [gspt]
        imul ecx, eax
        mov eax, [dsecs]
        mov edx, [dsecs+4]
        cmp edx, ecx
        jae .max
        div ecx
        cmp eax, 1024
        jbe .c
.max:   mov eax, 1024
.c:     test eax, eax
        jnz .c1
        inc eax
.c1:    mov [gcyls], ax
        ret


; ---------------------------------------------------------------------------
; the memory of the core and of the resident part disappears for the next system
hs              dd 0
he              dd 0

hide_mem:
        ; INT 15h 88h and E801h
        mov eax, [cbase]
        sub eax, 100000h
        shr eax, 10
        cmp eax, 0FFFFh
        jbe .n88
        mov eax, 0FFFFh
.n88:   mov [new88], ax
        mov eax, [cbase]
        cmp eax, 1000000h
        jb .low
        sub eax, 1000000h
        shr eax, 16
        mov [new801bx], ax
        mov byte [mode801], 1           ; AX as the BIOS said, BX from here
        jmp .e820
.low:   sub eax, 100000h
        shr eax, 10
        mov [new801ax], ax
        mov byte [mode801], 2           ; AX from here, BX as the BIOS said
        cmp dword [ext_end], 1000000h
        jbe .e820
        mov byte [mode801], 3           ; AX from here, BX 0
.e820:  ; the E820h map: two reserved ranges
        movzx eax, word [lowkb]
        shl eax, 10
        mov [hs], eax
        movzx eax, word [oldkb]
        shl eax, 10
        mov [he], eax
        call e820_split
        jc .x
        mov eax, [cbase]
        mov [hs], eax
        mov eax, [ext_end]              ; to the end: E801h / 88h see the same
        mov [he], eax
        call e820_split
.x:     ret

; [hs, he) made reserved in each usable entry below 4 GB that it overlaps (B15): such an entry
; becomes, in its place, [base, hs) usable where it begins below hs, the overlap reserved, and
; [he, end) usable where it ends past he; ends are taken in 64 bits. CF set: the table is full.
s_end           dd 0, 0
e820_split:
        mov si, e820t
.l:     mov ax, [e820n]
        mov dx, 20
        mul dx
        add ax, e820t
        cmp si, ax
        jae .x                          ; (CF clear)
        cmp dword [si+16], 1
        jne .n
        cmp dword [si+4], 0
        jne .n
        mov eax, [si]
        cmp eax, [he]
        jae .n                          ; begins at or past he
        mov edx, [si+12]
        add eax, [si+8]
        adc edx, 0                      ; EDX:EAX = its end
        mov [s_end], eax
        mov [s_end+4], edx
        test edx, edx
        jnz .ov
        cmp eax, [hs]
        jbe .n                          ; ends at or below hs
.ov:    mov eax, [si]
        cmp eax, [hs]
        jae .mid
        call e820_dup                   ; [base, hs) stays usable here
        jc .x
        mov eax, [hs]
        sub eax, [si]
        mov [si+8], eax
        mov dword [si+12], 0
        add si, 20
        mov eax, [hs]
        mov [si], eax                   ; the copy begins at hs
.mid:   cmp dword [s_end+4], 0
        jne .aft
        mov eax, [s_end]
        cmp eax, [he]
        jbe .res
.aft:   call e820_dup                   ; [he, end) usable after this one
        jc .x
        mov eax, [he]
        mov [si+20], eax
        mov dword [si+24], 0
        mov eax, [s_end]
        mov edx, [s_end+4]
        sub eax, [he]
        sbb edx, 0
        mov [si+28], eax
        mov [si+32], edx
        mov eax, [he]
        mov [s_end], eax
        mov dword [s_end+4], 0
.res:   mov eax, [s_end]                ; this one reserved, up to its end or he
        mov edx, [s_end+4]
        sub eax, [si]
        sbb edx, 0
        mov [si+8], eax
        mov [si+12], edx
        mov dword [si+16], 2
.n:     add si, 20
        jmp .l
.x:     ret

; a copy of the E820h entry at SI put after it, those after it moved up one; CF set: the
; table is full
e820_dup:
        pusha
        push es
        push ds
        pop es
        mov ax, [e820n]
        cmp ax, MAXE
        jae .full
        mov dx, 20
        mul dx
        add ax, e820t                   ; the table's end
        mov cx, ax
        sub cx, si                      ; the bytes from this entry on
        mov di, ax
        add di, 19
        mov si, ax
        dec si
        std
        rep movsb
        cld
        inc word [e820n]
        pop es
        popa
        clc
        ret
.full:  pop es
        popa
        stc
        ret

; the lines, drafts (question 425)
msg_banner      db 'RDC USB Boot 0.1.2.0 - starts DOS from a USB disk the BIOS cannot start', 10, 0
msg_again       db 'RDCUBOOT is already in memory', 0
msg_lowmem      db 'not enough conventional memory', 0
msg_bpb         db "the boot disk's BPB is not one RDCUBOOT can read", 0
msg_nocore      db 'RDCUCORE.BIN not found on the boot disk', 0
msg_badcore     db 'RDCUCORE.BIN is not an image of this package', 0
msg_ioerr       db 'read error on the boot disk', 0
msg_himem       db 'not enough extended memory for the USB core', 0
msg_many        db 'the BIOS memory map has more entries than RDCUBOOT keeps', 0
msg_nomap       db 'the BIOS memory map shows no memory at 1 MB', 0
msg_split       db 'the memory map cannot be changed', 0
msg_kept        db 'extended memory kept: ', 0
msg_kept2       db ' KB at ', 0
msg_kept3       db ' KB', 10, 0
msg_corever     db 'RDCUCORE.BIN is built for another version of the USB core', 0
msg_mode        db 'RDCUCORE.BIN cannot be started by RDCUBOOT', 0
msg_window      db 'RDCUCORE.BIN and its pool do not fit the core window', 0
msg_load        db 'loading RDCUCORE.BIN', 0
msg_move        db 'extended memory copy (INT 15h AH=87h) failed', 0
msg_crlf        db 10, 0
msg_start       db 'starting the USB controllers', 10, 0
msg_initfail    db 'the USB core did not start', 0
msg_settle      db 'the USB core did not end its wait for the disk in time', 10, 0
msg_stopped     db 'the USB core stopped', 10, 0
msg_nostop      db 'the USB core did not say that the controllers stopped', 10, 0
msg_nodisk      db 'no USB disk to start', 0
msg_nosig       db "the USB disk's first sector could not be read as a start sector", 0
msg_serve       db "starting the USB disk as drive 80h; the BIOS's other hard disks from 81h", 10, 0
msg_fatal       db 10, 'RDCUBOOT stopped. Press a key to start from the next device.', 10, 0


; ===========================================================================
; resident part: stays below the lowered 40:13h; nothing here refers to the init part
; ===========================================================================
        align 16
res_start:

res_sig         db 'RDCUBOOT'      ; what a second start looks for where INT 15h and INT 13h point (question 724)
old13           dd 0
old15           dd 0
pd_phys         dd 0
drv_lin         dd 0
img_entry       times RDCU_NENT dd 0    ; the image's entries (rdcuent.asm)
img_stack       dd 0
call_fn         dd 0
call_arg        dd 0
call_ret        dd 0
save_cr0        dd 0
save_cr3        dd 0
save_ss         dw 0
save_sp         dw 0
save_esp        dd 0
rm_gdtr         dw 0
                dd 0
rm_idtr         dw 03FFh
                dd 0
busy            db 0
core_ok         db 0
a20_how         db 0            ; 2: port 92h, 3: INT 15h AX=2401h, to be undone
a20_p92         db 0
lowkb           dw 0            ; 40:13h now
oldkb           dw 0            ; 40:13h before
nbioshd         db 0            ; BIOS hard disks (40:75h before)
usbdisk         db 0            ; the core's disk index of drive 80h
dsecs           dd 0, 0         ; its sectors
gcyls           dw 0            ; its BIOS geometry
gheads          db 0
gspt            db 0
new88           dw 0
new801ax        dw 0
new801bx        dw 0
mode801         db 0
e820n           dw 0
pm_target       dd 0
                dw SEL_CODE32
rm_target       dw rm_real
rm_seg          dw 0
; V86 mode under a VCPI server (record 0017, section 7; task 15.6): the server's page table 0 in
; the page at vpt_seg, taken at the first call made in V86 mode (vcpi_ready), and the switch
; RDCUDOS.SYS makes (rdcudos.asm, callcore's .vcpi and pm32's .vback)
mode_vcpi       db 0            ; this call entered protected mode through the server
vcpi_st         db 0            ; 1: the server's page table 0 and entry taken, the page directory's
                                ; first entry pointing at it
pd_ok           db 0            ; pd_real's answer: 1 the table of real mode put back, A20 as found
pd_srv          db 0            ; 1: the page directory's first entry points at the page, whatever
                                ; it holds now (put back for real mode by pd_real)
vpt_seg         dw 0            ; the page's segment, 4 KB aligned, just above the resident part
pde0            dd 0            ; the page directory's first entry, written by INT 15h 87h
vcpi_pmentry    dd 0            ; the server's entry (DE01h), through its first descriptor
                dw SEL_VCPI
vcpi_sw_lin     dd 0
                align 4
vcpi_sw:                        ; the switch's structure (VCPI DE0Ch from V86 mode)
vsw_cr3         dd 0
vsw_gdtr        dd 0
vsw_idtr        dd 0
vsw_ldtr        dw 0
vsw_tr          dw SEL_TSS
vsw_eip         dd 0
vsw_cs          dw SEL_CODE32
vstack:         times 64 db 0   ; the frame back to V86 mode: the server reads it after it has
vstack_top:                     ; loaded its own CR3, so it is in conventional memory

                align 8
gdt:            times 9 dq 0
gdt_end:
gdtr            dw gdt_end - gdt - 1
                dd 0
                align 8
pm_idt:         times 32 dq 0
pm_idtr         dw 32 * 8 - 1
                dd 0
                align 4
tss:            times 104 db 0
                align 4
e820t:          times MAXE * 20 db 0

; the shell's statistics the image reads and writes (rdcutest.h, struct rdcu_shell, as
; rdcures.inc's st_block), the INT 13h map whose drive 80h the image sets (as rdcui13.inc's
; i13disk), and the count of IRQ0s for the PIT clock on a processor with no counter
; (question 421)
                align 4
st_block:       times 38 dd 0
i13disk:        times 8 db 0
old08           dd 0
hooked08        db 0
int08:
        inc dword [cs:st_block+100]     ; struct rdcu_shell's irq0, first (record 0002, section 4.4)
        jmp far [cs:old08]

; ---------------------------------------------------------------------------
; Step 4 (design record 0017, section 10.4): INT 13h. Drive 80h is the disk the image chose,
; its BIOS disk 0, served through the request block i13rq as RDCUDOS.SYS serves a BIOS disk
; (rdcui13.inc: the calls of record 0002, section 4.5, a nested call refused, the request run
; to its end by back-to-back calls of the timer entry with interrupts on between them), the
; geometry WINUSB 1.4-pre's (disk_geom). The BIOS's hard disks are numbered through dmap
; (section 10.4.1; questions 422, 799 and 800): 81h to 80h + nkept go to the BIOS under its own
; number, or are answered "not ready"; the numbers past them up to 80h + nbioshd are no disk;
; every other call to the BIOS unchanged. Until a disk is served (serving 0) every call passes. Step 5 (section 10.5): function
; RDCU_HAND_AH with EBX RDCU_HAND_SIG and DL 80h is the hand-over's (hand13). Written new
; (D43), in rdcui13.inc's shape.
serving         db 0            ; 0 nothing served; 1 drive 80h served; 2 stopped for RDCUDOS.SYS;
                                ; 3 not found again after a start again: "not ready"
i13busy         db 0            ; a call is being served
nkept           db 0            ; the BIOS's hard disks numbered, from 81h (section 10.4.1)
dmap            times BD_MAX db 0       ; drive 81h + j: the BIOS's number, 0 "not ready"
i13stat         db 0
i13wr           db 0
i13left         dw 0
                align 4
i13lba          dd 0, 0
i13rq           dd 0, 0         ; struct rdcu_req (rdcutest.h): the state, the request's linear address
i13req          times 28 db 0   ; struct i13req (rdcurw.c)
wait_ticks      dd 0            ; a start again's bound, in BIOS ticks
boot_dl         dd 0            ; a wait's bound, in BIOS ticks
tick_last       dd 0
tick_n          dd 0
; struct rdcu_hand (rdcutest.h): what the image of either side says of the controllers at
; its stop, and the disk the image's mode 2 chose (question 788)
                align 4
hand            dd RDCU_HAND_MAGIC
hand_nin        dd 0            ; the controllers given to the image to leave off at a start
hand_in         times RDCU_HAND_MAX dw 0
hand_nout       dd 0            ; those it left off, written at its stop
hand_out        times RDCU_HAND_MAX dw 0
hand_secs       dd 0, 0         ; the disk's sectors of 512 bytes
hand_key        dd 0            ; its identity (the storage core's)
hand_nbios      dd 0            ; the BIOS's hard disks the image was given (section 10.4.1)
hand_bios       times BD_MAX db 0       ; each one's RDCU_TO_, written by the image

int13:
        cmp dl, 80h
        jb .pass
        cmp byte [cs:serving], 0
        je .pass
        cmp dl, 80h
        jne .num
        cmp ah, RDCU_HAND_AH
        jne .ours
        cmp ebx, RDCU_HAND_SIG
        je hand13
        jmp .ours
.pass:  jmp far [cs:old13]
        ; a hard disk number past 80h; frame: [bp+2] IP [bp+4] CS [bp+6] flags, [bp-2] the
        ; caller's DX, [bp-4] its AX, then BX
.num:   push bp
        mov bp, sp
        push dx
        push ax
        push bx
        movzx bx, dl
        sub bl, 81h
        cmp bl, [cs:nkept]
        jb .kept
        cmp bl, [cs:nbioshd]            ; past those kept up to the BIOS's own count: no disk,
        jb .nodisk                      ; as a BIOS answers one it does not have (question 800)
        pop bx
        pop ax
        pop dx
        pop bp
        jmp .pass                       ; every other number to the BIOS unchanged
.nodisk:
        mov ah, 01h
        jmp .refuse
.kept:  mov bl, [cs:dmap+bx]
        test bl, bl
        jnz .moved
        mov ah, 0AAh                    ; ambiguous: not ready (question 799)
.refuse:
        pop bx
        mov al, [bp-4]
        mov dx, [bp-2]
        or byte [bp+6], 1
        add sp, 4
        pop bp
        iret
        ; a BIOS hard disk kept: its own number for the BIOS (section 10.4.1)
.moved: mov dl, bl
        pop bx
        pushf
        call far [cs:old13]
        push ax
        pushf
        pop ax
        mov [bp+6], al                  ; the BIOS's CF, ZF and the other low flags; IF kept
        pop ax
        cmp byte [bp-3], 15h            ; DX: the sector count's low word
        je .mx
        cmp byte [bp-3], 08h            ; DL: the hard disks, the USB disk one of them, counted
        jne .mdl                        ; from those numbered (nkept): a BIOS may answer from
        test byte [bp+6], 1             ; 40:75h, or count the disks taken out
        jnz .mdl
        mov dl, [cs:nkept]
        inc dl
        jmp .mx
.mdl:   mov dl, [bp-2]                  ; the caller's number back
.mx:    add sp, 4
        pop bp
        iret
        ; frame: [bp+2] IP [bp+4] CS [bp+6] flags, [bp-2] DS [bp-4] ES, PUSHAD below:
        ; EAX bp-8 (AL bp-8, AH bp-7), ECX bp-12, EDX bp-16, EBX bp-20, ESI bp-32, EDI bp-36
.ours:  push bp
        mov bp, sp
        push ds
        push es
        pushad
        sti
        cmp byte [cs:serving], 1
        jne .nested                     ; stopped for RDCUDOS.SYS, or lost: not ready
        cmp byte [cs:i13busy], 0
        jne .nested
        mov byte [cs:i13busy], 1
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
        mov al, [cs:i13stat]
        test al, al
        jnz .err
.ok:    xor al, al
.err:   ; AL = status
        mov [cs:i13stat], al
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
        movzx eax, cl
        shl eax, 2
        mov al, ch                      ; EAX = cylinder (bits 9-8 from CL 7-6)
        and eax, 3FFh
        test cl, 3Fh
        jz .badsec
        movzx ebx, byte [cs:gheads]
        movzx esi, byte [bp-15]         ; DH of the caller, held to the geometry, as the sector
        cmp esi, ebx                    ; is, so that no call is served from another place of the
        jae .inval                      ; disk (record 0051, section 4.4)
        mul ebx                         ; * heads
        add eax, esi
        movzx ebx, byte [cs:gspt]
        mul ebx                         ; * sectors per track
        movzx esi, byte [bp-12]         ; CL
        and si, 3Fh
        cmp esi, ebx
        ja .inval
        dec si
        mov ebx, esi
        add eax, ebx
        mov [cs:i13lba], eax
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

        ; the geometry of section 5 (AH=08h), the hard disks counted with the USB disk
.geom:  mov cx, [cs:gcyls]
        dec cx
        xchg cl, ch
        ror cl, 2
        and cl, 0C0h
        or cl, [cs:gspt]
        mov [bp-12], cx                 ; CX
        mov dh, [cs:gheads]
        dec dh
        mov dl, [cs:nkept]
        inc dl
        mov [bp-16], dx                 ; DX
        mov byte [bp-20], 0             ; BL
        mov byte [bp-8], 0              ; AL
        jmp .ok

.type:  mov eax, [cs:dsecs]
        cmp dword [cs:dsecs+4], 0
        je .t32
        or eax, -1
.t32:   mov [bp-16], ax                 ; CX:DX sectors
        shr eax, 16
        mov [bp-12], ax
        mov byte [cs:i13stat], 0
        mov byte [bp-7], 03h            ; AH = 3: fixed disk
        and word [bp+6], 0FFFEh
        jmp .ret

.edd:   cmp word [bp-20], 55AAh
        jne .inval
        mov word [bp-20], 0AA55h        ; BX
        mov word [bp-12], 0001h         ; CX: packet functions
        mov byte [cs:i13stat], 0
        mov byte [bp-7], 21h            ; AH: EDD 1.1
        and word [bp+6], 0FFFEh
        jmp .ret

        ; 26 bytes, no device path (question 792)
.params:
        mov ds, [bp-2]
        mov bx, [bp-32]                 ; DS:SI result buffer
        cmp word [bx], 26
        jb .inval
        mov word [bx], 26
        mov word [bx+2], 0
        movzx eax, word [cs:gcyls]
        mov [bx+4], eax
        movzx eax, byte [cs:gheads]
        mov [bx+8], eax
        movzx eax, byte [cs:gspt]
        mov [bx+12], eax
        mov eax, [cs:dsecs]
        mov [bx+16], eax
        mov eax, [cs:dsecs+4]
        mov [bx+20], eax
        mov word [bx+24], 512
        jmp .ok

okfns           db 00h, 04h, 09h, 0Ch, 0Dh, 10h, 11h, 14h, 44h, 47h
okfns_n         equ $ - okfns

; i13left sectors at i13lba to or from ES:DI, the disk usbdisk (the image's BIOS disk 0): AH 0
; or a BIOS status, CX the sectors done. As rdcui13.inc's i13xfer, at most 127 sectors a
; request.
i13xfer:
        push ebx
        push edx
        push esi
        push edi
        push es
        call vcpi_fresh                 ; V86 mode: the buffer as the server maps it now (question 935)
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
        movzx eax, byte [cs:usbdisk]
        cmp byte [cs:i13wr], 0
        je .rd
        or eax, 80000000h
.rd:    mov word [cs:i13req], 0024h     ; WINUSB's raw transfer, as rdcui13.inc asks it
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
        mov [cs:i13req+16], eax         ; bytes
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
.ioerr: mov ah, [cs:i13req+2]           ; the image's BIOS status: 04h, CCh, 80h or AAh
        test ah, ah
        jnz .x
        mov ah, 04h                     ; sector not found / read error
        cmp byte [cs:i13wr], 0
        je .x
        mov ah, 0CCh                    ; write fault
.x:     pop es
        pop edi
        pop esi
        pop edx
        pop ebx
        ret

; the request i13req run to its end: the timer entry with RDCU_TA_I13 back to back,
; interrupts on between the calls, as rdcures.inc's rdcu_req_run; a call refused (callcore's
; -1: V86 mode with no VCPI server to switch through, section 7) answers "not ready"
i13api:
        pushad
        mov eax, [cs:drv_lin]
        add eax, i13req
        mov [cs:i13rq+4], eax
        mov dword [cs:i13rq], 1         ; RDCU_RQ_NEW
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_I13
        call callcore
        cmp eax, -1
        je .nr
        cmp dword [cs:i13rq], 3         ; RDCU_RQ_DONE
        je .x
        sti
        mov cx, 32
.w:     loop .w
        jmp .l
.nr:    mov word [cs:i13req+2], 0AAh
.x:     mov dword [cs:i13rq], 0         ; RDCU_RQ_FREE
        popad
        ret

; ---------------------------------------------------------------------------
; Step 5 (design record 0017, section 10.5): the hand-over to RDCUDOS.SYS (question 787).
; INT 13h, AH RDCU_HAND_AH, DL 80h, EBX RDCU_HAND_SIG; EBX RDCU_HAND_ANS on return, and
;   AL 0  asked: CF clear, CX RDCU_HAND_VER, ES:DI the block hand, AL the state (serving)
;   AL 1  stop: the controllers stopped and handed back by the image (usb_stop), its list of
;         those left off in hand_out; from then on drive 80h answers "not ready" and the
;         numbers stay moved. CF clear, AL 0 the stop said, 1 not said within its bound
;         (already stopped: AL 0, nothing done)
;   AL 2  start again, after RDCUDOS.SYS wrote into hand_in every controller to leave off:
;         the image's start, then the disk waited for until it reads again (usb_restart):
;         CF clear, drive 80h served again; CF set, AH AAh, not found again within
;         wait_ticks: drive 80h "not ready" for the rest of the run (question 791)
; any other call of the function: CF set, AH 01h. A call while another is served: AH AAh.
hand13: push bp
        mov bp, sp
        push ds
        push es
        pushad
        sti
        mov dword [bp-20], RDCU_HAND_ANS        ; EBX
        cmp byte [cs:i13busy], 0
        jne .busy
        mov byte [cs:i13busy], 1
        cmp al, 0
        je .ask
        cmp al, 1
        je .stop
        cmp al, 2
        je .start
        mov ah, 01h
        jmp .no
.ask:   mov word [bp-12], RDCU_HAND_VER         ; CX
        mov [bp-4], cs                          ; ES
        mov word [bp-36], hand                  ; DI
        mov al, [cs:serving]
        mov [bp-8], al                          ; AL
        jmp .yes
.stop:  mov byte [bp-8], 0
        cmp byte [cs:serving], 1
        jne .yes
        call usb_stop
        mov [bp-8], al
        mov byte [cs:serving], 2
        jmp .yes
.start: mov ah, 01h
        cmp byte [cs:serving], 2
        jne .no
        call usb_restart
        mov ah, 0AAh
        jc .lost
        mov byte [cs:serving], 1
        mov byte [cs:i13stat], 0
        mov byte [bp-8], 0
        jmp .yes
.lost:  mov byte [cs:serving], 3
.no:    mov [bp-7], ah
        or word [bp+6], 1
        jmp .end
.yes:   mov byte [bp-7], 0
        and word [bp+6], 0FFFEh
.end:   mov byte [cs:i13busy], 0
.x:     popad
        pop es
        pop ds
        pop bp
        iret
.busy:  mov byte [bp-7], 0AAh
        or word [bp+6], 1
        jmp .x

; The controllers stopped and handed back to the BIOS (question 748; step 5's stop), as
; RDCUDOS.SYS stops them before an APM suspend (record 0002, sections 4.15 and 4.35): the
; timer entry with RDCU_TA_STOP back to back until the image says they are stopped (or fenced
; at the stop's bound) or that USB was not started; bounded by the BIOS tick, STOP_TICKS.
; AL 0 said, 1 not said within the bound.
STOP_TICKS      equ 182
usb_stop:
        push es
        push 40h
        pop es
        mov eax, STOP_TICKS
        call tick_start
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_STOP
        call callcore
        cmp eax, -1
        je .n
        test eax, RDCU_TR_STOPPED | RDCU_TR_NOUSB
        jnz .done
.n:     sti
        mov cx, 64
.w:     loop .w
        call tick_past
        jb .l
        pop es
        mov al, 1
        ret
.done:  pop es
        xor al, al
        ret

; A start again (step 5): the timer entry with RDCU_TA_START, the image reading hand_in for
; the controllers to leave off (rdcuusb.c); then its calls back to back until drive 80h's
; first sector is read through the service again, the disk found by its identity (rdcubm.c,
; question 791), bounded by wait_ticks. CF clear once read.
usb_restart:
        push es
        push 40h
        pop es
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_START
        call callcore
        cmp eax, -1
        je .lost
        mov eax, [cs:wait_ticks]
        call tick_start
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_HOOK
        call callcore
        cmp eax, -1
        je .lost
        mov byte [cs:i13wr], 0
        mov dword [cs:i13lba], 0
        mov dword [cs:i13lba+4], 0
        mov word [cs:i13left], 1
        push es
        push cs
        pop es
        mov di, mbrcache
        call i13xfer
        pop es
        test ah, ah
        jz .ok
        sti
        mov cx, 64
.w:     loop .w
        call tick_past
        jb .l
.lost:  pop es
        stc
        ret
.ok:    pop es
        clc
        ret

; The BIOS ticks a wait has taken, counted from the changes of 40:6Ch, so that midnight,
; where the BIOS sets that count back to 0, leaves the wait bounded: tick_start with EAX the
; bound in ticks and ES 40h; then tick_past adds the ticks since its last reading (one where
; the count went back) and gives CF while fewer than the bound have passed. EDX changed.
tick_start:
        mov [cs:boot_dl], eax
        mov eax, [es:6Ch]
        mov [cs:tick_last], eax
        mov dword [cs:tick_n], 0
        ret
tick_past:
        mov eax, [es:6Ch]
        mov edx, eax
        sub eax, [cs:tick_last]
        jae .a
        mov eax, 1                      ; the count set back to 0 at midnight
.a:     mov [cs:tick_last], edx
        add [cs:tick_n], eax
        mov eax, [cs:tick_n]
        cmp eax, [cs:boot_dl]
        ret
                align 16
mbrcache:       times 512 db 0


; ---------------------------------------------------------------------------
; callcore: EAX = function index, EBX = argument. Returns EAX (-1 if busy, or in V86 mode with no
; VCPI server to switch through). In real mode the raw switch (cc_raw, WINUSB's); in V86 mode the
; VCPI server's (cc_vcpi, RDCUDOS.SYS's), its page table 0 taken at the first such call
; (vcpi_ready; record 0017, section 7, task 15.6), where WINUSB refused every call (B6).
callcore:
        pushf
        cli
        cmp byte [cs:busy], 0
        jne .busy
        cmp byte [cs:core_ok], 1
        jne .busy
        smsw [cs:call_ret]
        test byte [cs:call_ret], 1
        jnz .v86
        call pd_real                    ; the table of real mode first (question 932)
        jc .busy
        call cc_raw
        popf
        ret
.v86:   call vcpi_ready
        jc .busy
        call cc_vcpi
        popf
        ret
.busy:  popf
        mov eax, -1
        ret

; real mode: the raw switch with paging (WINUSB's), back through rm16, rm_real and common_ret
cc_raw:
        mov byte [cs:busy], 1
        push ds
        push es
        push fs
        push gs
        pushad
        mov [cs:call_fn], eax
        mov [cs:call_arg], ebx
        mov [cs:save_ss], ss
        mov [cs:save_sp], sp
        mov [cs:save_esp], esp
        call a20_enable
        jnc .a20ok
        mov dword [cs:call_ret], -1
        jmp common_ret
.a20ok: sgdt [cs:rm_gdtr]
        sidt [cs:rm_idtr]
        mov eax, cr3
        mov [cs:save_cr3], eax
        lgdt [cs:gdtr]
        lidt [cs:pm_idtr]
        mov eax, [cs:pd_phys]
        mov cr3, eax
        mov eax, cr0
        mov [cs:save_cr0], eax
        or eax, 80000001h
        mov cr0, eax
        jmp far dword [cs:pm_target]

; 16-bit protected-mode return path (CS = SEL_CODE16, base = this part)
rm16:
        mov ax, SEL_DATA16
        mov ds, ax
        mov es, ax
        mov fs, ax
        mov gs, ax
        mov ss, ax
        mov eax, cr0
        and eax, 7FFFFFFEh
        mov cr0, eax
        jmp far [cs:rm_target]
rm_real:
        mov ax, cs
        mov ds, ax
        mov eax, [save_cr3]
        mov cr3, eax
        lidt [rm_idtr]
        lgdt [rm_gdtr]
        mov ss, [save_ss]
        mov esp, [save_esp]
        call a20_restore
common_ret:                     ; to callcore, which gives the flags back
        mov byte [cs:busy], 0
        popad
        pop gs
        pop fs
        pop es
        pop ds
        mov eax, [cs:call_ret]
        ret

; ---------------------------------------------------------------------------
; V86 mode (design record 0017, section 7; task 15.6). Written new here (D43), the switch and
; its way back as RDCUDOS.SYS makes them (rdcudos.asm, callcore's .vcpi, vcpi_ret, setup_pm's
; page table 0), so that EMM386, JEMM386 or QEMM may stand before RDCUDOS.SYS in CONFIG.SYS.

; the switch through the server: VCPI DE0Ch with the structure vcpi_sw; back at vcpi_ret in V86
; mode from the frame pm32 builds
cc_vcpi:
        mov byte [cs:busy], 1
        push ds
        push es
        push fs
        push gs
        pushad
        mov [cs:call_fn], eax
        mov [cs:call_arg], ebx
        mov [cs:save_ss], ss
        mov [cs:save_sp], sp
        mov [cs:save_esp], esp
        mov byte [cs:mode_vcpi], 1
        and byte [cs:gdt+SEL_TSS+5], 0FDh       ; the TSS not busy: the switch loads TR with it
        mov esi, [cs:vcpi_sw_lin]
        mov ax, 0DE0Ch
        int 67h
        ; reached only where the server did not switch: nothing kept, asked again (question 933)
        mov byte [cs:mode_vcpi], 0
        mov byte [cs:vcpi_st], 0
        mov dword [cs:call_ret], -1
        jmp common_ret
vcpi_ret:                       ; back in V86 mode
        mov ax, cs
        mov ds, ax
        mov ss, [save_ss]
        mov esp, [save_esp]
        jmp common_ret

; At the first call made in V86 mode: the server asked (DE00h), its page table 0 and its three
; descriptors taken (vcpi_take), the page's physical address (DE06h) written into the page
; directory's first entry by INT 15h 87h, which the server answers in V86 mode (the directory
; is in the block, above 1 MB). Then kept while DOS stays in V86 mode; a call in real mode puts
; the table of real mode back first (pd_real, question 932). CF set: no INT 67h, no VCPI server,
; or a call refused; nothing kept, and the next call in V86 mode asks again (question 933).
vcpi_ready:
        cmp byte [cs:vcpi_st], 0
        je .ask
        clc
        ret
.ask:   push ds
        push es
        pushad
        xor ax, ax
        mov es, ax
        cmp dword [es:67h*4], 0
        je .no
        mov ax, 0DE00h
        mov bx, 5733h                   ; WINAUDIO's V86 monitor answers a WINDRV driver's question only
        int 67h
        test ah, ah
        jnz .no
        call vcpi_take
        jc .no
        mov cx, [cs:vpt_seg]
        shr cx, 8                       ; the page's number
        mov ax, 0DE06h
        int 67h
        test ah, ah
        jnz .no
        and edx, 0FFFFF000h
        or edx, 7
        mov [cs:pde0], edx
        mov esi, [cs:drv_lin]
        add esi, pde0
        mov edi, [cs:pd_phys]
        mov cx, 2
        call rmove
        jc .no
        mov byte [cs:pd_srv], 1
        mov byte [cs:vcpi_st], 1
        popad
        pop es
        pop ds
        clc
        ret
.no:    popad
        pop es
        pop ds
        stc
        ret

; The server's page table 0 into the page at vpt_seg and its three descriptors into the GDT at
; SEL_VCPI (DE01h), the page cleared first so that what the server does not fill is not
; present, and the HMA's pages mapped as they are. CF set: refused.
vcpi_take:
        push ds
        push es
        pushad
        cld
        mov es, [cs:vpt_seg]
        xor di, di
        xor eax, eax
        mov cx, 1024
        rep stosd
        push cs
        pop ds
        xor di, di
        mov si, gdt+SEL_VCPI
        mov ax, 0DE01h
        int 67h
        test ah, ah
        jnz .no
        mov [cs:vcpi_pmentry], ebx
        ; the HMA (100000h-10FFFFh) as it is: a server emulating A20 by paging may have it
        ; wrapped to 0-FFFFh at this moment, and DOS=HIGH keeps its buffers there
        ; (as RDCUDOS.SYS's setup_pm)
        mov di, 256 * 4
        mov eax, 100000h
        mov cx, 16
.hma:   mov edx, [es:di]
        and edx, 0FFFh
        or edx, eax
        or edx, 7
        mov [es:di], edx
        add eax, 1000h
        add di, 4
        loop .hma
        popad
        pop es
        pop ds
        clc
        ret
.no:    popad
        pop es
        pop ds
        stc
        ret

; A call in real mode with the page directory's first entry still at the page (a memory manager
; turned off or unloaded, or a table taken again and refused): the table of real mode, the
; block's page table 0 one to one, put back by INT 15h 87h before the raw switch, and A20 on
; again where it was on and the BIOS's move left it off; nothing of the server kept, so that a
; later call in V86 mode asks afresh (question 932). A20 is turned on again on both ways out,
; the move refused too. CF set: the move refused (pd_srv kept), or A20 not on again; the call
; is refused.
pd_real:
        cmp byte [cs:pd_srv], 0
        jne .put
        clc
        ret
.put:   pushad
        call a20_check
        pushf                           ; CF clear: A20 on before the move
        mov eax, [cs:pd_phys]
        add eax, 1007h
        mov [cs:pde0], eax
        mov esi, [cs:drv_lin]
        add esi, pde0
        mov edi, [cs:pd_phys]
        mov cx, 2
        mov byte [cs:pd_ok], 0
        call rmove
        jc .a20
        mov byte [cs:pd_srv], 0
        mov byte [cs:vcpi_st], 0
        mov byte [cs:pd_ok], 1
.a20:   popf
        jc .x
        call a20_check
        jnc .x
        call a20_enable                 ; cc_raw's own a20_enable then finds it on and leaves it
        jnc .x
        mov byte [cs:pd_ok], 0
.x:     popad
        cmp byte [cs:pd_ok], 1          ; CF set where it is 0
        ret

; At each transfer of INT 13h made in V86 mode once the server's table is kept: the table taken
; again, so that a buffer in the EMS page frame, or anywhere the server maps afresh, is reached
; at the pages mapped now (question 935). Refused: not kept, and the next call asks again.
vcpi_fresh:
        cmp byte [cs:vcpi_st], 0
        je .x
        push ax
        smsw ax
        test al, 1
        pop ax
        jz .x
        call vcpi_take
        jnc .x
        mov byte [cs:vcpi_st], 0
.x:     ret

; ESI = source, EDI = destination (linear), CX = words: INT 15h AH=87h, as hmove, for the
; resident part. CF set: refused.
rmv_gdt:        times 16 db 0
rmv_src:        dw 0FFFFh, 0
                db 0, 93h, 0, 0
rmv_dst:        dw 0FFFFh, 0
                db 0, 93h, 0, 0
                times 16 db 0
rmove:
        push es
        pushad
        mov [cs:rmv_src+2], si
        mov eax, esi
        shr eax, 16
        mov [cs:rmv_src+4], al
        mov [cs:rmv_src+7], ah
        mov [cs:rmv_dst+2], di
        mov eax, edi
        shr eax, 16
        mov [cs:rmv_dst+4], al
        mov [cs:rmv_dst+7], ah
        push cs
        pop es
        mov si, rmv_gdt
        mov ah, 87h
        int 15h
        jc .x
        test ah, ah
        jz .x
        stc
.x:     popad
        pop es
        ret

; A20 on for the core (paging maps physical addresses 1:1), put back as it was afterwards:
; the fast A20 gate (port 92h), else the BIOS (INT 15h AX=2401h). CF set: no A20.
a20_check:                      ; CF clear when A20 is enabled
        push ds
        push es
        push ax
        xor ax, ax
        mov ds, ax
        not ax
        mov es, ax
        mov ax, [ds:0500h]
        cmp ax, [es:0510h]
        jne .on
        not word [ds:0500h]
        mov ax, [ds:0500h]
        cmp ax, [es:0510h]
        not word [ds:0500h]
        jne .on
        stc
        jmp .x
.on:    clc
.x:     pop ax
        pop es
        pop ds
        ret

a20_enable:
        mov byte [cs:a20_how], 0
        call a20_check
        jnc .ok
        in al, 92h
        cmp al, 0FFh
        je .bios
        mov [cs:a20_p92], al
        or al, 02h
        and al, 0FEh                    ; never pulse the reset bit
        out 92h, al
        call a20_check
        jc .p92fail
        mov byte [cs:a20_how], 2
.ok:    clc
        ret
.p92fail:
        mov al, [cs:a20_p92]
        and al, 0FEh
        out 92h, al
.bios:  mov ax, 2401h
        pushf
        call far [cs:old15]
        call a20_check
        jc .fail
        mov byte [cs:a20_how], 3
        clc
        ret
.fail:  stc
        ret

a20_restore:
        cmp byte [cs:a20_how], 2
        jne .bios
        mov al, [cs:a20_p92]
        and al, 0FEh
        out 92h, al
        ret
.bios:  cmp byte [cs:a20_how], 3
        jne .x
        mov ax, 2400h
        pushf
        call far [cs:old15]
.x:     ret

; ---------------------------------------------------------------------------
; 32-bit protected mode part (CS = flat, EIP = linear of this part + offset)
        bits 32
pm32:
        cld
        mov ax, SEL_DATA32
        mov ds, ax
        mov es, ax
        mov fs, ax
        mov gs, ax
        mov ss, ax
        ; ESP still holds the real-mode SP: nothing is pushed before it points to the core stack.
        ; The linear address of the driver is patched into this instruction at init.
pm32_base:
        mov ebp, strict dword 0
        mov esp, [ebp+img_stack]
        push ebp
        push dword [ebp+call_arg]
        mov eax, [ebp+call_fn]
        call [ebp+img_entry+eax*4]
        add esp, 4
        pop ebp
        mov [ebp+call_ret], eax
        cmp byte [ebp+mode_vcpi], 0     ; entered through the VCPI server: back through it
        jne .vback
        jmp SEL_CODE16:rm16
.vback:                         ; (record 0017, section 7; as RDCUDOS.SYS's pm32)
        mov byte [ebp+mode_vcpi], 0
        ; the VCPI server reloads its own CR3 before reading the frame:
        ; the frame must live in conventional memory
        lea esp, [ebp+vstack_top]
        movzx eax, word [ebp+rm_seg]
        movzx ecx, word [ebp+save_ss]
        mov edx, [ebp+save_esp]
        push eax                ; GS
        push eax                ; FS
        push eax                ; DS
        push eax                ; ES
        push ecx                ; SS
        push edx                ; ESP
        push dword 00023002h    ; EFLAGS (VM, IOPL3)
        push eax                ; CS
        push dword vcpi_ret     ; EIP
        mov ax, 0DE0Ch
        call far dword [ebp+vcpi_pmentry]

; exception reporting while in protected mode: print and halt
%macro EXCSTUB 1
exc%1:  push strict dword %1
        jmp strict near exc_common
%endmacro
%assign i 0
%rep 32
EXCSTUB i
%assign i i+1
%endrep

exc_common:
        mov ax, SEL_DATA32
        mov ds, ax
        mov esi, [esp]          ; vector
        mov ebx, [esp+4]        ; error code or EIP
        mov ecx, [esp+8]
        mov edx, [esp+12]
        mov edi, 0B8000h
        push esi
        call pm_base
        lea esi, [eax+exc_text]
.t:     mov al, [esi]
        test al, al
        jz .td
        mov [edi], al
        mov byte [edi+1], 4Fh
        add edi, 2
        inc esi
        jmp .t
.td:    pop esi
        mov al, 'X'
        out 0E9h, al
        mov eax, esi
        call hex32
        mov eax, ebx
        call hex32
        mov eax, ecx
        call hex32
        mov eax, edx
        call hex32
        mov eax, cr2
        call hex32
.halt:  cli
        hlt
        jmp .halt

hex32:  push ecx
        mov ecx, 8
.l:     rol eax, 4
        push eax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 7
.d:     out 0E9h, al
        mov [edi], al
        mov byte [edi+1], 4Fh
        add edi, 2
        pop eax
        loop .l
        mov al, ' '
        out 0E9h, al
        mov [edi], al
        mov byte [edi+1], 4Fh
        add edi, 2
        pop ecx
        ret

; EAX = linear address of this part's segment (from the patched instruction at pm32_base)
pm_base:
        call .here
.here:  pop eax
        sub eax, .here - pm_base
        sub eax, pm_base
        ret

exc_text        db 'RDCUBOOT.BIN: CORE EXCEPTION (vector, error/EIP, ..., CR2): ', 0

        bits 16
; ---------------------------------------------------------------------------
; INT 15h: the memory map without the core's block and the resident part
int15:
        cmp ax, 0E881h                  ; the size calls not hidden here: not supported (B19)
        je .e820f
        cmp ax, 0DA88h
        je .e820f
        cmp ah, 8Ah
        je .e820f
        cmp eax, 0E820h
        je .e820
        cmp ax, 0E801h
        je .e801
        cmp ah, 88h
        je .e88
.pass:  jmp far [cs:old15]
.e820:  cmp word [cs:e820n], 0
        je .pass
        cmp edx, 534D4150h
        jne .pass
        cmp ecx, 20
        jb .e820f
        cmp ebx, 0
        jl .e820f
        movzx ecx, word [cs:e820n]
        cmp ebx, ecx
        jae .e820f
        push ds
        push si
        push di
        push cs
        pop ds
        imul si, bx, 20
        add si, e820t
        mov cx, 20
        cld
        rep movsb
        pop di
        pop si
        pop ds
        inc ebx
        movzx ecx, word [cs:e820n]
        cmp ebx, ecx
        jb .more
        xor ebx, ebx
.more:  mov eax, 534D4150h
        mov ecx, 20
        jmp .ok
.e820f: mov ah, 86h
        jmp .fail

.e801:  pushf
        call far [cs:old15]
        jc .fail
        cmp byte [cs:mode801], 1
        jne .m2
        cmp bx, [cs:new801bx]           ; BX and DX each, for the form in CX and DX too (B18)
        jbe .m1d
        mov bx, [cs:new801bx]
.m1d:   cmp dx, [cs:new801bx]
        jbe .ok
        mov dx, [cs:new801bx]
        jmp .ok
.m2:    cmp byte [cs:mode801], 0
        je .ok
        cmp byte [cs:mode801], 3
        jne .m2a
        xor bx, bx
        xor dx, dx
.m2a:   test ax, ax
        jnz .m2b
        mov ax, cx
.m2b:   cmp ax, [cs:new801ax]
        jbe .m2c
        mov ax, [cs:new801ax]
.m2c:   mov cx, ax
        jmp .ok

.e88:   pushf
        call far [cs:old15]
        jc .fail
        cmp ax, [cs:new88]
        jbe .ok
        mov ax, [cs:new88]
.ok:    push bp
        mov bp, sp
        and byte [bp+6], 0FEh
        pop bp
        iret
.fail:  push bp
        mov bp, sp
        or byte [bp+6], 1
        pop bp
        iret

        align 16
res_end:

RES_KB          equ (res_end - res_start + 1023) / 1024

; the file's last four bytes: the CRC-32 of the bytes before them, written by
; scripts/bootcrc.py (question 723)
file_crc        dd 0
file_end:
        times -((init_entry.whole - $$) > 512) db 0     ; the check within the first sector
        times -((file_end - $$) > 0FFFFh) db 0          ; hdr_len a word
