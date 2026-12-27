; dpmicl.asm - DPMICL.COM, for readrun.py --scenario dpmi: a 32-bit DPMI
; client with no DOS extender of its own, for a resident DPMI host (CWSDPMI,
; HDPMI32): it reads a USB keyboard, mouse and stick while the DOS driver
; serves them, and spends time in protected mode while the driver's timer calls
; arrive (roadmap question 47). The same steps and lines as dpmitst.c.
;
; Test code, not a driver of this project.  nasm -f bin -o DPMICL.COM dpmicl.asm
;
; DPMICL D S: D the stick's drive letter, S the seconds of the spin.
;
; It enters protected mode by INT 2Fh 1687h as a 32-bit client and stays in the
; 16-bit segments the host gives it (as DJGPP's own stub does before it makes
; its 32-bit ones). INT 16h and INT 33h are issued in protected mode and
; reflected by the host; DOS calls that take a pointer go through DPMI 0300h
; with this program's own real-mode segment. Its INT 09h handler is a 32-bit
; client's protected-mode handler (DPMI 0205h), which counts and chains on.

        cpu 386
        bits 16
        org 100h

FSIZE   equ 256 * 1024
CHUNK   equ 16384

start:
        mov sp, stack_top
        cld
        mov di, bss_start               ; the variables start at zero
        mov cx, fbuf - bss_start
        xor al, al
        rep stosb
        mov bx, prog_end + 15
        shr bx, 4
        mov ah, 4Ah                     ; keep only this program's memory
        int 21h
        mov [rseg], cs
        ; the command line: a drive letter, then the seconds
        mov si, 81h
.sk1:   lodsb
        cmp al, ' '
        je .sk1
        cmp al, 13
        je usage
        and al, 0DFh
        mov [fname], al
.sk2:   lodsb
        cmp al, ' '
        je .sk2
        xor ecx, ecx
.dig:   cmp al, '0'
        jb .dend
        cmp al, '9'
        ja .dend
        imul ecx, ecx, 10
        sub al, '0'
        movzx eax, al
        add ecx, eax
        lodsb
        jmp .dig
.dend:  mov [secs], ecx
        ; the DPMI host
        mov ax, 1687h
        int 2Fh
        test ax, ax
        jnz no_dpmi
        test bl, 1
        jz no_32
        mov [entry], di
        mov [entry+2], es
        push cs
        pop es
        test si, si
        jz .noprv
        mov bx, si
        mov ah, 48h
        int 21h
        jc no_mem
        mov es, ax
.noprv: mov ax, 1                       ; a 32-bit client
        call far [entry]
        jc no_switch
        ; ---- protected mode: CS, DS, SS selectors of this program's segment ----
        mov [dsel], ds
        push ds
        pop es
        mov ax, 0002h                   ; a selector for the BIOS data area
        mov bx, 0040h
        int 31h
        jc pm_fail
        mov [bsel], ax

        mov ax, 0400h
        int 31h
        mov [v_ver], ax
        mov [v_flags], bx
        mov [v_cpu], cl
        mov [v_pic], dx
        mov si, s_start
        call puts
        mov al, [v_ver+1]
        movzx eax, al
        call putdec
        mov al, '.'
        call putc
        movzx eax, byte [v_ver]
        cmp al, 10
        jae .v2
        push eax
        mov al, '0'
        call putc
        pop eax
.v2:    call putdec
        mov si, s_flags
        call puts
        mov ax, [v_flags]
        call puthex4
        mov si, s_cpu
        call puts
        movzx eax, byte [v_cpu]
        call putdec
        mov si, s_pic
        call puts
        mov ax, [v_pic]
        call puthex4
        call crlf

        ; INT 09h in protected mode
        mov ax, 0204h
        mov bl, 9
        int 31h
        mov [old09], edx
        mov [old09+4], cx
        mov ax, 0205h
        mov bl, 9
        mov cx, cs
        mov edx, irq09
        int 31h
        jc pm_fail

        ; ---- K16 ----
        mov si, s_k16
        call puts
        mov edx, 60
        call read_line
        mov si, s_k16got
        call puts
        mov si, line
        call puts
        mov si, s_i09
        call puts
        mov eax, [i09]
        call putdec
        call crlf

        ; ---- M33 ----
        xor ax, ax
        int 33h
        mov [m_ax], ax
        mov [m_bx], bx
        mov si, s_m33r
        call puts
        mov ax, [m_ax]
        call puthex4
        mov si, s_bx
        call puts
        mov ax, [m_bx]
        call puthex4
        call crlf
        mov ax, 0Bh
        int 33h
        mov dword [mx], 0
        mov dword [my], 0
        mov byte [held], 0
        mov byte [click], 0
        mov si, s_m33m
        call puts
        call ticks
        mov [t0], eax
.mloop: call ticks
        sub eax, [t0]
        cmp eax, 546                    ; 30 seconds
        jae .mend
        call motion
        mov ax, 3
        int 33h
        test bl, 1
        jz .up
        mov byte [held], 1
        jmp .mloop
.up:    cmp byte [held], 0
        je .mloop
        mov byte [click], 1
.mend:  call ticks
        mov [t0], eax
.mw:    call ticks
        sub eax, [t0]
        cmp eax, 18
        jb .mw
        call motion
        mov si, s_m33mx
        call puts
        mov eax, [mx]
        call putsdec
        mov si, s_my
        call puts
        mov eax, [my]
        call putsdec
        mov si, s_click
        call puts
        movzx eax, byte [click]
        call putdec
        call crlf

        ; ---- the spin in protected mode ----
        mov si, s_spin
        call puts
        mov eax, [secs]
        imul eax, eax, 182
        xor edx, edx
        mov ecx, 10
        div ecx
        mov [tlim], eax
        xor esi, esi
        call ticks
        mov [t0], eax
.spin:  inc esi
        call ticks
        sub eax, [t0]
        cmp eax, [tlim]
        jb .spin
        mov [loops], esi
        mov [tdone], eax
        mov si, s_spint
        call puts
        mov eax, [tdone]
        call putdec
        mov si, s_loops
        call puts
        mov eax, [loops]
        call putdec
        mov si, s_i09
        call puts
        mov eax, [i09]
        call putdec
        call crlf
        mov di, line
.sk:    call key_ready
        jz .skend
        cmp di, line + 60
        jae .skend
        xor ax, ax
        int 16h
        cmp al, 32
        jb .sk
        cmp al, 127
        jae .sk
        mov [di], al
        inc di
        jmp .sk
.skend: mov byte [di], 0
        mov dword [mx], 0
        mov dword [my], 0
        call motion
        mov si, s_spink
        call puts
        mov si, line
        call puts
        mov si, s_mx
        call puts
        mov eax, [mx]
        call putsdec
        mov si, s_my
        call puts
        mov eax, [my]
        call putsdec
        call crlf

        ; ---- the file ----
        mov si, s_file
        call puts
        call file_test
        mov si, s_filew
        call puts
        mov eax, [fw]
        call putdec
        mov si, s_filer
        call puts
        mov eax, [fr]
        call putdec
        mov si, s_cmp
        call puts
        mov si, s_ok
        cmp dword [fw], FSIZE
        jne .bad
        cmp dword [fr], FSIZE
        jne .bad
        cmp dword [fbad], 0
        je .fok
.bad:   mov si, s_bad
.fok:   call puts
        call crlf

        ; ---- done ----
        mov ax, 0205h
        mov bl, 9
        mov cx, [old09+4]
        mov edx, [old09]
        int 31h
        mov si, s_done
        call puts
        mov eax, [i09]
        call putdec
        call crlf
        mov ax, 4C00h
        int 21h

pm_fail:
        mov si, s_pmfail
        call puts
        mov ax, 4C03h
        int 21h

; ---- real mode errors ----
usage:  mov dx, r_usage
        jmp rexit
no_dpmi:
        mov dx, r_nodpmi
        jmp rexit
no_32:  mov dx, r_no32
        jmp rexit
no_mem: mov dx, r_nomem
        jmp rexit
no_switch:
        mov dx, r_noswitch
rexit:  mov ah, 9
        int 21h
        mov ax, 4C02h
        int 21h

; ---- the INT 09h handler: a 32-bit client's frame, chained on ----
irq09:
        push ds
        mov ds, [cs:dsel]
        inc dword [i09]
        pop ds
        o32 jmp far [cs:old09]

; ---- helpers, protected mode ----

ticks:                                  ; EAX = the BIOS's tick count
        push es
        mov es, [bsel]
        mov eax, [es:6Ch]
        pop es
        ret

key_ready:                              ; ZF clear when the BIOS's buffer holds a key
        push es
        push ax
        mov es, [bsel]
        mov ax, [es:1Ah]
        cmp ax, [es:1Ch]
        pop ax
        pop es
        ret

motion:                                 ; INT 33h 0Bh added to mx, my
        mov ax, 0Bh
        int 33h
        movsx ecx, cx
        movsx edx, dx
        add [mx], ecx
        add [my], edx
        ret

read_line:                              ; keys to Enter into line, EDX seconds per key at most
        imul edx, edx, 18
        mov [klim], edx
        mov di, line
.next:  call ticks
        mov [kt0], eax
.wait:  call key_ready
        jnz .key
        call ticks
        sub eax, [kt0]
        cmp eax, [klim]
        jb .wait
        jmp .end
.key:   xor ax, ax
        int 16h
        cmp al, 13
        je .end
        cmp al, 32
        jb .next
        cmp al, 127
        jae .next
        cmp di, line + 60
        jae .next
        mov [di], al
        inc di
        jmp .next
.end:   mov byte [di], 0
        ret

; rmint: BL = the interrupt, the registers in rmcs; DS and ES of the call are
; this program's real-mode segment. CF from the real-mode flags.
rmint:
        push es
        push ds
        pop es
        mov ax, [rseg]
        mov [rm_ds], ax
        mov [rm_es], ax
        mov word [rm_fl], 0202h
        mov dword [rm_sp], 0            ; SP and SS: the host's stack
        mov edi, rmcs
        xor ecx, ecx
        mov bh, 0
        mov ax, 0300h
        int 31h
        pop es
        jc .f
        test byte [rm_fl], 1
        jnz .f
        clc
        ret
.f:     stc
        ret

puts:                                   ; SI: a zero-ended string to standard output
        push si
        xor cx, cx
.l:     cmp byte [si], 0
        je .w
        inc si
        inc cx
        jmp .l
.w:     pop si
        jcxz .r
        mov dword [rm_eax], 4000h
        mov dword [rm_ebx], 1
        movzx ecx, cx
        mov [rm_ecx], ecx
        movzx esi, si
        mov [rm_edx], esi
        mov bl, 21h
        call rmint
.r:     ret

putc:   mov [chb], al
        mov si, chb
        jmp puts

crlf:   mov si, s_crlf
        jmp puts

putsdec:                                ; EAX signed
        test eax, eax
        jns putdec
        push eax
        mov al, '-'
        call putc
        pop eax
        neg eax
putdec:                                 ; EAX unsigned
        mov di, numbuf + 11
        mov byte [di], 0
        mov ecx, 10
.d:     xor edx, edx
        div ecx
        add dl, '0'
        dec di
        mov [di], dl
        test eax, eax
        jnz .d
        mov si, di
        jmp puts

puthex4:                                ; AX
        mov di, numbuf
        mov cx, 4
.h:     rol ax, 4
        mov bl, al
        and bl, 0Fh
        add bl, '0'
        cmp bl, '9'
        jbe .s
        add bl, 7
.s:     mov [di], bl
        inc di
        loop .h
        mov byte [di], 0
        mov si, numbuf
        jmp puts

; the byte of the file at offset ECX: (i * 31 + (i >> 11)) & 0FFh, as dpmitst.c
pat:    mov eax, ecx
        imul eax, eax, 31
        mov edx, ecx
        shr edx, 11
        add eax, edx
        ret

file_test:
        mov dword [fw], 0
        mov dword [fr], 0
        mov dword [fbad], 0
        mov dword [rm_eax], 3C00h       ; create
        mov dword [rm_ecx], 0
        mov dword [rm_edx], fname
        mov bl, 21h
        call rmint
        jc .rd
        mov ax, word [rm_eax]
        mov [fh], ax
        xor ebp, ebp                    ; the file offset of the chunk
.wc:    mov di, fbuf
        xor ebx, ebx
.wb:    lea ecx, [ebp+ebx]
        call pat
        mov [di], al
        inc di
        inc ebx
        cmp ebx, CHUNK
        jb .wb
        mov dword [rm_eax], 4000h
        movzx eax, word [fh]
        mov [rm_ebx], eax
        mov dword [rm_ecx], CHUNK
        mov dword [rm_edx], fbuf
        mov bl, 21h
        call rmint
        jc .wclose
        movzx eax, word [rm_eax]
        add [fw], eax
        add ebp, CHUNK
        cmp ebp, FSIZE
        jb .wc
.wclose:
        mov dword [rm_eax], 3E00h
        movzx eax, word [fh]
        mov [rm_ebx], eax
        mov bl, 21h
        call rmint
        jnc .rd
        mov dword [fw], 0
.rd:    mov dword [rm_eax], 3D00h       ; open for reading
        mov dword [rm_edx], fname
        mov bl, 21h
        call rmint
        jc .ret
        mov ax, word [rm_eax]
        mov [fh], ax
        xor ebp, ebp
.rc:    mov dword [rm_eax], 3F00h
        movzx eax, word [fh]
        mov [rm_ebx], eax
        mov dword [rm_ecx], CHUNK
        mov dword [rm_edx], fbuf
        mov bl, 21h
        call rmint
        jc .rclose
        movzx esi, word [rm_eax]
        test esi, esi
        jz .rclose
        add [fr], esi
        mov di, fbuf
        xor ebx, ebx
.rb:    lea ecx, [ebp+ebx]
        call pat
        cmp [di], al
        je .same
        inc dword [fbad]
.same:  inc di
        inc ebx
        cmp ebx, esi
        jb .rb
        add ebp, esi
        cmp ebp, FSIZE
        jb .rc
.rclose:
        mov dword [rm_eax], 3E00h
        movzx eax, word [fh]
        mov [rm_ebx], eax
        mov bl, 21h
        call rmint
.ret:   ret

; ---- data ----
s_start  db "DPMI START VER=", 0
s_flags  db " FLAGS=", 0
s_cpu    db " CPU=", 0
s_pic    db " PIC=", 0
s_k16    db "K16 TYPE:", 13, 10, 0
s_k16got db "K16 GOT=", 0
s_i09    db " I09=", 0
s_m33r   db "M33 RESET AX=", 0
s_bx     db " BX=", 0
s_m33m   db "M33 MOVE:", 13, 10, 0
s_m33mx  db "M33 MX=", 0
s_mx     db " MX=", 0
s_my     db " MY=", 0
s_click  db " CLICK=", 0
s_spin   db "PM SPIN:", 13, 10, 0
s_spint  db "SPIN TICKS=", 0
s_loops  db " LOOPS=", 0
s_spink  db "SPIN KEYS=", 0
s_file   db "FILE:", 13, 10, 0
s_filew  db "FILE W=", 0
s_filer  db " R=", 0
s_cmp    db " CMP=", 0
s_ok     db "OK", 0
s_bad    db "BAD", 0
s_done   db "DPMI DONE I09=", 0
s_pmfail db "DPMI FAIL a DPMI call failed", 13, 10, 0
s_crlf   db 13, 10, 0
r_usage    db "DPMICL D S", 13, 10, "$"
r_nodpmi   db "DPMI FAIL no DPMI host", 13, 10, "$"
r_no32     db "DPMI FAIL the host has no 32-bit clients", 13, 10, "$"
r_nomem    db "DPMI FAIL no memory for the host's data", 13, 10, "$"
r_noswitch db "DPMI FAIL the switch to protected mode failed", 13, 10, "$"
fname    db "X:\DPMITST.BIN", 0

        section .bss
alignb 4
bss_start:
rmcs:
rm_edi   resd 1
rm_esi   resd 1
rm_ebp   resd 1
         resd 1
rm_ebx   resd 1
rm_edx   resd 1
rm_ecx   resd 1
rm_eax   resd 1
rm_fl    resw 1
rm_es    resw 1
rm_ds    resw 1
rm_fs    resw 1
rm_gs    resw 1
rm_ip    resw 1
rm_cs    resw 1
rm_sp    resw 1
rm_ss    resw 1
alignb 4
old09    resb 6
entry    resd 1
rseg     resw 1
dsel     resw 1
bsel     resw 1
v_ver    resw 1
v_flags  resw 1
v_pic    resw 1
v_cpu    resb 1
held     resb 1
click    resb 1
chb      resb 2
alignb 4
i09      resd 1
secs     resd 1
t0       resd 1
tlim     resd 1
tdone    resd 1
loops    resd 1
kt0      resd 1
klim     resd 1
mx       resd 1
my       resd 1
m_ax     resw 1
m_bx     resw 1
fh       resw 1
fw       resd 1
fr       resd 1
fbad     resd 1
numbuf   resb 16
line     resb 64
fbuf     resb CHUNK
alignb 16
         resb 2048
stack_top:
prog_end:
