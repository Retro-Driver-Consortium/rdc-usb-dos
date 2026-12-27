; rdcukbc.inc - RDCUDOS.SYS's INIT: a PC with no keyboard controller (design record 0003,
; section 5). Keys of a USB keyboard reach DOS through the controller's command D2h, so on
; such a PC taking the USB controller from the BIOS would take the person's only keyboard.
; No USB controller is taken then, unless /HC: names the controllers to serve. No write is
; made to ports 60h or 64h here.
;
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Included twice. With RDCU_KBC_COPY_PART set: the copy from above 1 MB and its tables, among
; INIT's ordinary code, because the early part (rdcudos.asm, early_begin) has no room for them.
; Without it: the check itself, in the early part, which names them.

%ifndef RDCU_KBC_COPY_PART

RDCU_KBC_READS  equ 32                  ; reads of port 64h, a pause between them
RDCU_KBC_PAUSE  equ 1000                ; reads of port 80h: about a millisecond
RDCU_KBC_TABLES equ 64                  ; the root table's entries looked at

; CF set: not to be loaded, the line printed. DS = CS kept.
rdcu_kbc_gate:
        test byte [cs:hw_given], RDCU_HCSW_HC
        jnz .ok                         ; /HC: asks for controllers by name
        mov byte [cs:kbc_no], 0
        call kbc_fadt_says              ; where the firmware says there is one, there is one
        jc .ok
        cmp byte [cs:kbc_no], 0         ; where it says there is none, the port is not asked
        jne .none
        call kbc_port_none
        jnc .ok
.none:
        mov dx, msg_nokbc
        call print
        stc
        ret
.ok:    clc
        ret

; CF set: port 64h read FFh every time, which no controller's status does
kbc_port_none:
        mov cx, RDCU_KBC_READS
.r:     in al, 64h
        cmp al, 0FFh
        jne .has
        push cx
        mov cx, RDCU_KBC_PAUSE
.p:     in al, 80h
        loop .p
        pop cx
        loop .r
        stc
        ret
.has:   clc
        ret

; CF set: an ACPI 2.0 or later FADT is read, its checksum right, and its IAPC_BOOT_ARCH
; says 8042. CF clear where it says not, then [kbc_no] is set, and where there is none to
; read (ACPI 1.0 has no such field). The XSDT is walked where the pointer gives one below 4 GB, then the RSDT.
kbc_fadt_says:
        pushad
        push es
        xor ax, ax
        mov es, ax
        mov bx, [es:40Eh]               ; the EBDA's first kilobyte
        test bx, bx
        jz .rom
        mov dx, bx
        add dx, 40h
        call kbc_rsdp
        jc .found
.rom:   mov bx, 0E000h
        xor dx, dx                      ; up to the megabyte's end
        call kbc_rsdp
        jnc .none
.found: cmp byte [es:15], 2             ; the pointer's revision: an XSDT from ACPI 2.0
        jb .rsdt
        xor al, al                      ; the extended checksum, over its 36 bytes
        xor si, si
.ext:   add al, [es:si]
        inc si
        cmp si, 36
        jb .ext
        test al, al
        jnz .rsdt
        cmp dword [es:28], 0            ; above 4 GB: not reached from here
        jne .rsdt
        mov eax, [es:24]
        test eax, eax
        jz .rsdt
        push es
        mov byte [kbc_wide], 8
        mov dword [kbc_root], 'XSDT'
        call kbc_walk
        pop es
        jc .says
        cmp byte [kbc_no], 0            ; the XSDT's answer stands over an older RSDT's
        jne .none
.rsdt:  mov eax, [es:16]
        mov byte [kbc_wide], 4
        mov dword [kbc_root], 'RSDT'
        call kbc_walk
        jnc .none
.says:  pop es
        popad
        stc
        ret
.none:  pop es
        popad
        clc
        ret

; EAX the root table, [kbc_wide] its entries' bytes: CF set where it lists a FADT that
; says 8042. An entry that cannot be read is passed over.
kbc_walk:
        mov ebp, eax
        mov cx, 36
        call kbc_fetch
        jc .no
        mov eax, [kbc_buf]
        cmp eax, [kbc_root]
        jne .no
        mov ecx, [kbc_buf+4]
        cmp ecx, 36
        jbe .no
        cmp ecx, 4096
        ja .no
        mov eax, ebp
        call kbc_sum
        jc .no
        mov eax, ecx
        sub eax, 36
        cmp eax, RDCU_KBC_TABLES * 8
        jbe .len
        mov eax, RDCU_KBC_TABLES * 8
.len:   movzx edx, byte [kbc_wide]
        mov edi, eax                    ; the entries' bytes
        add ebp, 36
.next:  cmp edi, edx
        jb .no
        mov eax, ebp
        mov cx, dx                      ; the entry's own width
        call kbc_fetch
        jc .skip
        cmp dl, 8
        jne .low
        cmp dword [kbc_buf+4], 0
        jne .skip
.low:   mov esi, [kbc_buf]
        mov eax, esi
        mov cx, 112
        call kbc_fetch
        jc .skip
        cmp dword [kbc_buf], 'FACP'
        jne .skip
        cmp byte [kbc_buf+8], 3         ; the FADT of ACPI 2.0 is revision 3
        jb .skip
        mov ecx, [kbc_buf+4]
        cmp ecx, 111
        jb .skip
        cmp ecx, 1024
        ja .skip
        mov bl, [kbc_buf+109]           ; IAPC_BOOT_ARCH, before the sum reuses the buffer
        mov eax, esi
        call kbc_sum
        jc .skip
        test bl, 2                      ; 8042
        jz .no8042
        stc
        ret
.no8042:
        mov byte [kbc_no], 1
.skip:  add ebp, edx
        sub edi, edx
        jmp .next
.no:    clc
        ret

; EAX a table, ECX its length: CF set where its bytes do not add up to 0 or cannot be read
kbc_sum:
        pushad
        mov ebp, eax
        mov edi, ecx
        xor bl, bl
.chunk: test edi, edi
        jz .end
        mov ecx, 112
        cmp edi, ecx
        jae .get
        mov ecx, edi
.get:   mov eax, ebp
        call kbc_fetch
        jc .x
        xor si, si
.add:   add bl, [kbc_buf+si]
        inc si
        cmp si, cx
        jb .add
        add ebp, ecx
        sub edi, ecx
        jmp .chunk
.end:   test bl, bl
        jz .x                           ; CF clear
        stc
.x:     popad
        ret

; BX first segment, DX the one past the last (0: the megabyte's end): CF set and ES at the
; RSDP where one with a right checksum lies on a paragraph
kbc_rsdp:
.p:     mov es, bx
        cmp dword [es:0], 'RSD '
        jne .n
        cmp dword [es:4], 'PTR '
        jne .n
        xor al, al
        xor si, si
.s:     add al, [es:si]
        inc si
        cmp si, 20
        jb .s
        test al, al
        jnz .n
        stc
        ret
.n:     inc bx
        cmp bx, dx
        jne .p
        clc
        ret

; EAX physical address, CX bytes (at most 112): into kbc_buf. Read where they lie below
; 1 MB, else copied by kbc_copy in real mode and, in V86 mode (INIT has found its VCPI
; server by then), by INT 15h AH=87h, which the V86 monitor answers. CF set: not read,
; and the table counts as not there.
kbc_fetch:
        pushad
        push es
        push ds
        movzx ebx, cx
        add ebx, eax
        jc .x                           ; past 4 GB: not read (CF kept to the return). An odd
                                        ; length's last word ends at FFFFFFFFh at the latest
        cmp ebx, 100000h                ; wholly below 1 MB
        ja .high
        mov si, ax
        and si, 0Fh
        shr eax, 4
        push cs
        pop es
        mov di, kbc_buf
        mov ds, ax
        cld
        rep movsb
        clc
        jmp .x
.high:  mov [kbc_gdt+18], ax            ; the source's base
        shr eax, 16
        mov [kbc_gdt+20], al
        mov [kbc_gdt+23], ah
        xor eax, eax
        mov ax, cs
        shl eax, 4
        mov ebx, eax                    ; the driver's base
        add eax, kbc_buf
        mov [kbc_gdt+26], ax
        shr eax, 16
        mov [kbc_gdt+28], al
        mov [kbc_gdt+31], ah
        smsw ax
        test al, 1
        jnz .bios
        call kbc_copy
        jmp .x
.bios:  push cs
        pop es
        mov si, kbc_gdt
        inc cx
        shr cx, 1                       ; words
        mov ah, 87h
        int 15h
.x:     pop ds
        pop es
        popad
        ret

kbc_no db 0                             ; a FADT that says there is no 8042 was read
kbc_wide db 4                           ; the root table's entry: 4 bytes, 8 in the XSDT
kbc_root dd 0                           ; and its signature
kbc_buf times 112 db 0
msg_nokbc db DRVNAME, ': this PC has no keyboard controller, so a USB keyboard could not type. No USB controller is taken; see the guide.', 13, 10, '$'

%else

kbc_gdt:
        times 16 db 0
        dw 0FFFFh, 0
        db 0, 93h, 0, 0                 ; the source
        dw 0FFFFh, 0
        db 0, 93h, 0, 0                 ; the destination
        times 16 db 0
kbc_back dw kbc_copy.rm, 0              ; the way back to real mode
kbc_gdtr dw 31
        dd 0
kbc_oldgdt dw 0
        dd 0

; Real mode only: CX bytes from the source descriptor to the destination's, in protected
; mode without paging, interrupts off and NMI masked. An XMS move reaches no address
; without a handle, and INT 15h AH=87h is not called: Windows Me's HIMEM.SYS stops the
; PC there. The data segments loaded for DS and ES have real mode's 64 KB limit, and the
; caller reloads both; FS and GS are not touched. CR0,
; the GDT register, A20 and the interrupt flag are left as found, the CMOS index at 0Dh
; with NMI on: port 70h
; cannot be read back, so this is what the driver does everywhere (rdcures.inc). EBX the driver's base,
; DS = CS. CF set: A20 could not be turned on.
kbc_copy:
        pushf
        cli
        push cx                         ; A20 by the XMS driver changes BL
        push ebx
        call a20_enable
        pop ebx
        pop cx
        jc .no
        mov word [kbc_gdt+8], 0FFFFh    ; a code segment over the driver
        mov [kbc_gdt+10], bx
        mov byte [kbc_gdt+13], 9Ah
        mov eax, ebx
        shr eax, 16
        mov [kbc_gdt+12], al
        add ebx, kbc_gdt
        mov [kbc_gdtr+2], ebx
        mov [kbc_back+2], cs
        mov al, 8Dh                     ; NMI masked
        out 70h, al
        jmp short $+2
        in al, 71h
        o32 sgdt [kbc_oldgdt]
        o32 lgdt [kbc_gdtr]
        mov eax, cr0
        mov ebx, eax                    ; as found
        or al, 1
        mov cr0, eax
        db 0EAh                         ; jmp 8:.pm
        dw .pm, 8
.pm:    mov ax, 16
        mov ds, ax
        mov ax, 24
        mov es, ax
        xor si, si
        xor di, di
        cld
        rep movsb
        mov cr0, ebx
        jmp far [cs:kbc_back]
.rm:    mov ax, cs
        mov ds, ax
        mov es, ax                      ; no temporary segment left when interrupts come back
        o32 lgdt [kbc_oldgdt]
        call a20_restore
        mov al, 0Dh                     ; NMI on again, everything else as found
        out 70h, al
        jmp short $+2
        in al, 71h
        popf
        clc
        ret
.no:    popf
        stc
        ret

%endif
