; rdcudoxa.asm - the driver header of RDCUDOX.SYS and its way in and out (rdcudox.h; design record
; 0053, section 12). A flat image: code, data and stack in one segment, its first bytes the header
; DOS reads. Written new in rdc-usb-dos.
;   nasm -f obj -o rdcudoxa.obj rdcudoxa.asm
        cpu 386

        group DGROUP _TEXT CONST CONST2 _DATA

        segment _TEXT public align=16 class=CODE use16
        segment CONST public align=2 class=DATA use16
        segment CONST2 public align=2 class=DATA use16
        segment _DATA public align=2 class=DATA use16

        segment _TEXT
        extern fp_run_
        global d_int21_, d_putc_, d_getkey_, d_ticks_, fp_crc_
        global d_plan, d_state, d_sumend, d_sealed ; for the map: doximg.py takes the plan's size from it
        global _d_ax, _d_bx, _d_cx, _d_dx, _d_di, _d_err

        dd -1
        dw 8000h                ; a character device, of which nothing stays
        dw strat wrt DGROUP
        dw intr wrt DGROUP
        db 'RDCUDOX$'
req     dd 0

strat:  mov [cs:req wrt DGROUP], bx
        mov [cs:req + 2 wrt DGROUP], es
        retf

intr:   pushf
        pushad
        push ds
        push es
        push gs
        push cs
        pop ds
        les bx, [req wrt DGROUP]
        cmp byte [es:bx + 2], 0
        mov word [es:bx + 3], 8103h     ; an unknown command
        jne near out
        mov byte [es:bx + 13], 0
        mov word [es:bx + 14], 0        ; no memory kept
        mov [es:bx + 16], cs
        mov word [es:bx + 3], 0100h
        cld
        ; the rest of the file as DOS read it, summed before anything in it runs: a power cut may
        ; have left another's sectors in it. This part is in the file's first sector,
        ; on DOS's stack, since its own is in what is summed
        xor eax, eax
        mov si, d_sealed wrt DGROUP
        mov cx, d_plan wrt DGROUP
        call sum
        mov si, d_state + 2 wrt DGROUP
        mov cx, [d_sumend wrt DGROUP]
        call sum
        cmp eax, [sumis wrt DGROUP]
        je near start
        mov si, broken wrt DGROUP
.say:   lodsb
        or al, al
        jz out
        mov ah, 0Eh
        mov bx, 7
        int 10h
        jmp .say
back:   cli
        mov ss, [cs:oldss wrt DGROUP]
        mov sp, [cs:oldsp wrt DGROUP]
        sti
out:    pop gs
        pop es
        pop ds
        popad
        popf
        retf

; the words from SI to CX added to EAX, which turns by one bit each time
sum:    xor ebx, ebx
.l:     mov bx, [si]
        add eax, ebx
        rol eax, 1
        add si, 2
        cmp si, cx
        jb .l
        ret

oldss   dw 0
oldsp   dw 0
d_sumend dw 0                    ; the file's length, and the sum: put in by doximg.py
sumis   dd 0
broken  db 'RDCUDOX.SYS is damaged, so USB does not work.', 13, 10
        db 'Run RDCUINS from the USB DOS download.', 13, 10, 0
        times 512 - ($ - $$) db 0
d_sealed:

start:
        mov [oldss wrt DGROUP], ss
        mov [oldsp wrt DGROUP], sp
        cli
        mov ax, cs
        mov ss, ax
        mov sp, stktop wrt DGROUP
        sti
        mov es, ax
        ; Ctrl+C does not stop it, and a critical error fails the call
        xor ax, ax
        mov gs, ax
        push dword [gs:23h * 4]
        push dword [gs:24h * 4]
        mov ax, 2523h
        mov dx, int23 wrt DGROUP
        int 21h
        mov ax, 2524h
        mov dx, int24 wrt DGROUP
        int 21h
        call mkcrc
        mov ax, d_plan wrt DGROUP
        mov dx, d_state wrt DGROUP
        mov bx, buffer wrt DGROUP
        call fp_run_
        cmp ax, 1
        je restart
        push cs
        pop ds
        xor ax, ax
        mov gs, ax
        cli
        pop dword [gs:24h * 4]
        pop dword [gs:23h * 4]
        jmp back

int24:  mov byte [cs:_d_err wrt DGROUP], 1
        mov al, 3
int23:  iret

; as Setup's own restart (rdcusetu.c, restart_now)
restart:
        mov ah, 0Dh
        int 21h
        cli
        mov ax, 40h
        mov ds, ax
        mov word [72h], 1234h
        mov al, 0FEh
        out 64h, al
        mov cx, 0FFFFh
.w:     in al, 64h
        loop .w
        jmp 0FFFFh:0

d_int21_:
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push es
        mov ax, [_d_ax wrt DGROUP]
        mov bx, [_d_bx wrt DGROUP]
        mov cx, [_d_cx wrt DGROUP]
        mov dx, [_d_dx wrt DGROUP]
        mov di, [_d_di wrt DGROUP]
        push ds                 ; a rename's new name is at ES:DI
        pop es
        int 21h
        push cs
        pop ds
        mov [_d_ax wrt DGROUP], ax
        mov [_d_cx wrt DGROUP], cx
        mov [_d_dx wrt DGROUP], dx
        sbb ax, ax
        cld
        pop es
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        ret

d_putc_:
        push bx
        push bp
        mov ah, 0Eh
        mov bx, 7
        int 10h
        pop bp
        pop bx
        ret

d_getkey_:
        mov ah, 1
        int 16h
        mov ax, 0
        jz .x
        int 16h
        or al, al
        jz .fn                  ; a key without a character: its scan code
        mov ah, 0
        ret
.fn:    or ah, 80h
.x:     ret

d_ticks_:
        push es
        push 40h
        pop es
        mov ax, [es:6Ch]
        pop es
        ret

; the table of the CRC-32
mkcrc:  push ds
        pop es
        mov di, crctab wrt DGROUP
        xor ebx, ebx
.n:     mov eax, ebx
        mov cx, 8
.b:     shr eax, 1
        jnc .z
        xor eax, 0EDB88320h
.z:     loop .b
        stosd
        inc bl
        jnz .n
        ret

; unsigned long fp_crc(unsigned long c, const void *p, unsigned n): DX:AX, BX, CX
fp_crc_:
        push si
        push edi
        push bx
        pop si
        push dx
        push ax
        pop eax
        not eax
        jcxz .e
.l:     movzx edi, al
        xor di, [si]
        and di, 0FFh
        shl di, 2
        shr eax, 8
        xor eax, [crctab + di wrt DGROUP]
        inc si
        loop .l
.e:     not eax
        push eax
        pop ax
        pop dx
        pop edi
        pop si
        ret

        segment _DATA
_d_ax   dw 0
_d_bx   dw 0
_d_cx   dw 0
_d_dx   dw 0
_d_di   dw 0
_d_err  db 0
; Setup puts its plan here (rdcudoxp.c finds the mark), and the state follows it
PLANSZ  equ 6516                ; FP_PLANSZ, checked by tests/installer/doximg.py
        align 16
d_plan  db 'RDCUPLAN'
        dw 0
        times PLANSZ - 10 db 0
d_state dw 0
        align 16
crctab  times 1024 db 0
buffer  times 16384 db 0
        times 3072 db 0
stktop:
