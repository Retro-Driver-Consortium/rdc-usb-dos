; rdcustub.asm - the DOS part of SETUP.EXE (design record 0053, section 2): started at the DOS
; prompt, it runs DOS\RDCUINS.EXE beside it with the same arguments and gives back its exit code.
; A DOS program of its own, header included, which wlink puts in front of the Windows program.
; Written new in rdc-usb-dos.
;   nasm -f bin -o rdcustub.exe rdcustub.asm
        cpu 8086
        bits 16
        org 0

HDR     equ 32
STACK   equ 512
header:
        db 'MZ'
        dw (filesize - header) % 512
        dw (filesize - header + 511) / 512
        dw 0                            ; no relocations
        dw HDR / 16
        dw (room - image + STACK + 15) / 16 - (filesize - image) / 16
        dw 0FFFFh
        dw 0                            ; SS: the image's own segment
        dw room - image + STACK
        dw 0
        dw start - image
        dw 0
        dw HDR                          ; where relocations would be
        dw 0
        times HDR - ($ - header) db 0

image:
%define at(x) ((x) - image)

start:  cld
        push cs
        pop ds
        mov [at(psp)], es
        ; the memory past this program given back, for the one it runs
        mov ax, cs
        mov bx, es
        sub ax, bx
        add ax, (room - image + STACK + 15) / 16
        mov bx, ax
        mov ah, 4Ah
        int 21h
        jc near fail
        ; this program's full name stands behind the environment (DOS 3.0 and later)
        mov ah, 30h
        int 21h
        cmp al, 3
        jb near fail
        mov es, [at(psp)]
        mov ax, [es:2Ch]
        mov es, ax
        xor di, di
        xor al, al
        mov cx, 8000h
.env:   repne scasb
        jne near fail
        scasb
        jne .env
        add di, 2                       ; past the count
        ; its folder, then DOS\RDCUINS.EXE
        push ds
        push es
        pop ds
        pop es                          ; DS the environment, ES this image
        mov si, di
        mov di, at(path)
        mov bx, di                      ; past the last backslash
        mov cx, 110
.copy:  lodsb
        stosb
        or al, al
        jz .named
        cmp al, '\'
        jne .next
        mov bx, di
.next:  loop .copy
        push cs
        pop ds
        jmp fail
.named: push cs
        pop ds
        mov di, bx
        mov si, at(child)
.name:  lodsb
        stosb
        or al, al
        jnz .name
        ; run it with this program's own arguments
        mov ax, [at(psp)]
        mov [at(block) + 4], ax         ; the command tail at PSP:80h
        mov [at(block) + 8], ax         ; the two file blocks at 5Ch and 6Ch
        mov [at(block) + 12], ax
        mov dx, at(path)
        mov bx, at(block)
        mov ax, 4B00h
        int 21h
        cld
        mov ax, cs
        mov ds, ax
        jc fail
        mov ah, 4Dh
        int 21h
        cmp ah, 0                       ; ended by Ctrl+C or a disk error: not a success
        je .code
        mov al, 1
.code:  mov ah, 4Ch
        int 21h

fail:   mov dx, at(text)
        mov ah, 9
        int 21h
        mov ax, 4C01h
        int 21h

child:  db 'DOS\RDCUINS.EXE', 0
text:   db 'Run DOS\RDCUINS.EXE from the folder of this program.', 13, 10, '$'
        align 2, db 0
block:  dw 0                            ; this program's environment
        dw 80h, 0
        dw 5Ch, 0
        dw 6Ch, 0
        align 16, db 0
filesize:
        absolute filesize
psp:    resw 1
path:   resb 110 + 16
        alignb 16
room:
