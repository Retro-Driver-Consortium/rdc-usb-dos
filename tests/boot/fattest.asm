; fattest.asm - the host test's harness of src/boot/rdcubfat.inc, the loader's FAT reader
; (design record 0017, section 10, step 1). Test code, not a driver of this project.
;
; tests/boot/boottest.py runs it on tests/boot/rm386.py at 1000:0000 with DL the drive and
; the disk's boot sector at 0:7C00h, as the loader is started: it copies the BPB the boot
; sector left at 0:7C0Bh, calls disk_init, then find_file for the 11-character name at
; offset 3 (the test writes it there), then file_read into BUFSEG:0 until it gives 0 bytes.
; Each part read is reported by INT 0F1h (ECX bytes at BUFSEG:0); the end by INT 0F2h with AL:
; 0 the whole file read, 1 disk_init refused the BPB, 2 find_file found no such file,
; 3 file_read failed by a read, 4 file_read refused the chain (fat_bad set: a cluster outside
; the volume, or no end mark at the file's size). Neither interrupt is a BIOS's; the test's
; interpreter answers them.
;
; Build: nasm -f bin -I src/boot/ -o FATTEST.BIN fattest.asm

        bits 16
        org 0

FATSEG          equ 2000h       ; as the loader has them (record 0017, section 1)
DIRSEG          equ 2040h
BUFSEG          equ 3000h

        jmp short main
        nop
name_           db 'RDCUBOOTBIN'

main:   mov [bootdrv], dl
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
        call disk_init
        mov al, 1
        jc .end
        mov si, name_
        call find_file
        mov al, 2
        jc .end
.lp:    push BUFSEG
        pop es
        call file_read
        mov al, 3
        jnc .got
        cmp byte [fat_bad], 0
        je .end
        mov al, 4
        jmp .end
.got:   int 0F1h
        test ecx, ecx
        jnz .lp
        xor al, al
.end:   int 0F2h
        hlt

%include "rdcubfat.inc"
