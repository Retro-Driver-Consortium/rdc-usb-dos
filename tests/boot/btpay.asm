; btpay.asm - the test's RDCUBOOT.BIN for the reading of the loader's boot sector and FAT reader
; in QEMU (tests/boot/bootrun.py; design record 0017, section 10.1). Test code, not a driver of
; this project.
;
; Started by src/boot/rdcubs.asm at 0800:0000 with DL the drive, it writes its lines to COM1
; (port 3F8h, by the UART's registers, no BIOS call):
;   RDCU-BOOT start dl=XX
;   RDCU-BOOT self NNNNNNNN XXXXXXXX     the file's length, from its last four bytes, and the
;                                        CRC-32 of the bytes before them, as the boot sector
;                                        loaded it
;   RDCU-BOOT bpb ok ext=XX fat16=XX | RDCU-BOOT bpb refused   (ext 01: EDD packet reads)
;   RDCU-BOOT core NNNNNNNN XXXXXXXX     RDCUCORE.BIN read whole by src/boot/rdcubfat.inc in parts
;                                        of at most 64 KB: its bytes and its CRC-32
;   RDCU-BOOT core none | RDCU-BOOT core error
;   RDCU-BOOT nofile ok | RDCU-BOOT nofile found     find_file on a name that is on no disk
;   RDCU-BOOT end
; and stops. bootrun.py compares the lengths and CRC-32s with the files it wrote.
;
; Build: nasm -f bin -I src/boot/ -o BTPAY.BIN btpay.asm

        bits 16
        org 0

FATSEG          equ 2000h       ; as the loader has them (record 0017, section 1)
DIRSEG          equ 2040h
BUFSEG          equ 3000h
COM1            equ 3F8h

start:  cli
        mov ax, cs
        mov ds, ax
        xor ax, ax
        mov ss, ax
        mov sp, 7BF0h
        sti
        cld
        mov bp, dx              ; the drive, kept out of the image until its CRC is taken
        call com_init
        mov si, m_start
        call puts
        mov ax, bp
        call hex8
        call crlf
        ; the file as loaded: its length from its last four bytes, its CRC-32 over the bytes
        ; before them
        mov si, m_self
        call puts
        mov eax, [cs:tail_len]
        call hex32
        call space
        mov ecx, [cs:tail_len]
        sub ecx, 4
        push ds
        mov ax, cs
        mov es, ax
        xor si, si
        call crc_es
        pop ds
        call hex32
        call crlf
        mov dx, bp
        mov [bootdrv], dl
        ; the BPB the boot sector left at 0:7C0Bh
        push ds
        pop es
        xor ax, ax
        mov ds, ax
        mov si, 7C0Bh
        mov di, bpb
        mov cx, 51
        rep movsb
        push es
        pop ds
        mov si, m_bpb
        call puts
        call disk_init
        mov si, m_ok
        jnc .bpbok
        mov si, m_refused
        call puts
        call crlf
        jmp .end
.bpbok: call puts
        mov si, m_ext
        call puts
        mov al, [useext]
        call hex8
        mov si, m_f16
        call puts
        mov al, [fat16]
        call hex8
        call crlf
        ; RDCUCORE.BIN, read whole
        mov si, m_core
        call puts
        mov si, n_core
        call find_file
        jnc .found
        mov si, m_none
        call puts
        call crlf
        jmp .nof
.found: xor ebx, ebx            ; bytes
        mov edx, 0FFFFFFFFh     ; the CRC
        mov [crc], edx
.part:  push BUFSEG
        pop es
        call file_read
        jc .err
        test ecx, ecx
        jz .done
        add ebx, ecx
        push ebx
        mov edx, [crc]
        xor si, si
        call crc_part
        mov [crc], edx
        pop ebx
        jmp .part
.err:   mov si, m_error
        call puts
        call crlf
        jmp .nof
.done:  mov eax, ebx
        call hex32
        call space
        mov eax, [crc]
        not eax
        call hex32
        call crlf
        ; a name on no disk
.nof:   mov si, m_nofile
        call puts
        mov si, n_none
        call find_file
        mov si, m_ok
        jc .nf
        mov si, m_found
.nf:    call puts
        call crlf
.end:   mov si, m_end
        call puts
        call crlf
.halt:  cli
        hlt
        jmp .halt

; ES:SI, ECX bytes (ECX may be 65536 with SI 0) -> EAX the CRC-32 of them (from 0FFFFFFFFh,
; inverted at the end); EDX, EBX, ECX, SI used
crc_es: mov edx, 0FFFFFFFFh
        call crc_part
        mov eax, edx
        not eax
        ret
; EDX the CRC so far, ES:SI, ECX bytes -> EDX; the reflected polynomial EDB88320h
crc_part:
        test ecx, ecx
        jz .x
.b:     mov al, [es:si]
        inc si
        xor dl, al
        mov bl, 8
.bit:   shr edx, 1
        jnc .n
        xor edx, 0EDB88320h
.n:     dec bl
        jnz .bit
        dec ecx
        jnz .b
.x:     ret

; ---- COM1, polled
com_init:
        mov dx, COM1 + 3
        mov al, 80h
        out dx, al
        mov dx, COM1
        mov al, 1               ; 115200
        out dx, al
        inc dx
        xor al, al
        out dx, al
        mov dx, COM1 + 3
        mov al, 03h             ; 8N1
        out dx, al
        ret
putc:   push dx
        push ax
        mov dx, COM1 + 5
.w:     in al, dx
        test al, 20h
        jz .w
        pop ax
        mov dx, COM1
        out dx, al
        pop dx
        ret
puts:   lodsb
        test al, al
        jz .x
        call putc
        jmp puts
.x:     ret
crlf:   mov al, 13
        call putc
        mov al, 10
        jmp putc
space:  mov al, ' '
        jmp putc
hex32:  push eax
        shr eax, 16
        call hex16
        pop eax
hex16:  push ax
        mov al, ah
        call hex8
        pop ax
hex8:   push ax
        shr al, 4
        call hex4
        pop ax
hex4:   push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .d
        add al, 'A' - '9' - 1
.d:     call putc
        pop ax
        ret

m_start         db 'RDCU-BOOT start dl=', 0
m_self          db 'RDCU-BOOT self ', 0
m_bpb           db 'RDCU-BOOT bpb ', 0
m_ok            db 'ok', 0
m_refused       db 'refused', 0
m_ext           db ' ext=', 0
m_f16           db ' fat16=', 0
m_core          db 'RDCU-BOOT core ', 0
m_none          db 'none', 0
m_error         db 'error', 0
m_found         db 'found', 0
m_nofile        db 'RDCU-BOOT nofile ', 0
m_end           db 'RDCU-BOOT end', 0
n_core          db 'RDCUCOREBIN'
n_none          db 'RDCUNONEBIN'
crc             dd 0

%include "rdcubfat.inc"

; the file's length: bootrun.py pads the program to the length it chose and writes that length
; as a dword in its last four bytes; it assembles this file with TAIL_AT the length less four
tail_len        equ TAIL_AT
