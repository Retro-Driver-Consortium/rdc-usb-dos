; vmtest.asm - VMT.COM, for the readings of tests/dos-host/enhprobe.py: device requests and
; interrupts issued directly by programs in DOS boxes. The unit is the driver's first, and the
; stick with SRC.BIN is drive D:. Numbers are hex.
;
;   VMT S t s f l      reads 32 sectors from the unit's sector l by the driver's Strategy and
;                      Interrupt, marked t and held s seconds by the probe images
;                      (src/vxd/rdcuvprb.h); f: 1 Windows short of memory meanwhile, 2 the
;                      callback's return frame at SS:FFFE and SS:0000
;   VMT F t s          the same bytes, the start of D:\SRC.BIN, by INT 21h
;   VMT D t s          the same by a DPMI client in a 0300h call
;   VMT O s            owns Windows' critical section for s seconds
;   VMT R              resident before Windows: the memory both boxes of P share
;   VMT P x l a        box x, A or B: its half of the seven steps, l the unit's sector and a the
;                      BIOS disk's sector of its SRC.BIN, to C:\RDCU\PAIRx.BIN
;   VMT H x l a        box x, A or B, l and a as for P: A makes three calls, one by each of the
;                      three ways, marked 1 to 3 and held four seconds each, every one after B has
;                      begun three more, while B repeats three calls without a pause, to C:\RDCU\PAIRx.BIN: how many calls
;                      B began before each of A's, and A's records and data;
;                      B's count of rounds, of rounds whose answers were not those of the first,
;                      and the records and data of the first
;   VMT B x l a        l and a as for P: the unit's first 32 sectors of the file, which a slowed stick is
;                      long about, a read marked 1 whose caller waits a second for it alone in the
;                      probe images, then with that read still on the bus a read, a write, an INT 13h
;                      read and a CD request, "LEG BUSY" on port E9h, the refused read again until it is
;                      served, a minute at most and each time marked 2, so that the probe tells when it was
;                      taken, "LEG OVER" as these tries are over, whatever the last one gave, and an INT 13h read: its records and data to
;                      C:\RDCU\PAIRx.BIN. A refusal on the way that moved something ends the program
;   VMT N x l a        D:\SRC.BIN copied by INT 21h to C:\RDCU\NESTxD.BIN and E:\NESTxW.BIN, then
;                      E:\SRC.BIN to C:\RDCU\NESTxE.BIN and D:\NESTxV.BIN, 8191 bytes at a time, while its INT 08h
;                      reads a sector at each tick, in turns by INT 13h and by Strategy and
;                      Interrupt, on the stack it finds. That is DOS's own inside a call of DOS. The
;                      copies are made again until each way has been asked 20 times on such a stack
;                      and, for box P, refused once at a tick that broke into the driver's own code, in
;                      the calls for D: and in those for E:, 20 times at most. To C:\RDCU\PAIRx.BIN, a word each: for INT 13h and then for
;                      Strategy and Interrupt the calls asked, asked on a stack in DOS's own data
;                      segment, and of these served and refused as another call was under way (AAh
;                      or 8102h, nothing moved); any other answer, wrong bytes or a wrong count, the
;                      last other answer, the ticks that came while the driver's own code ran,
;                      the refusals by AAh that left the packet's count as it was asked, and for each way
;                      the calls refused on any stack; then the calls refused at a tick that broke into
;                      the driver's own code, of each way in DOS's calls for D:, for E: and in others, and
;                      in the same order the calls served at such a tick; the copies that were not the same as
;                      their source, looked at after each round while the ticks make no calls, and
;                      the number with which each byte of the last round's copies was changed (XOR), another each round;
;                      two dwords, the sums of D:'s file and of E:'s; then the sectors each way gave before the ticks began,
;                      with which those of the ticks are compared
;
; S, F and D write "LEG INTO t" to port E9h, make the call, and with nothing between write
; "LEG BACK t". Then they write C:\RDCU\READt.BIN (status or AX, count, then the 16384 bytes)
; and "LEG AFTER t".
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; Build: nasm -f bin -o VMT.COM vmtest.asm

        bits 16
        cpu 386
        org 100h

BYTES   equ 16384
STEPS   equ 7
HELD    equ 3                           ; the steps of H
AREA    equ 1536                        ; the data of one step
SHARED  equ 61h                         ; the interrupt vector that names the shared memory

        jmp start

        align 4
shared: db 'VMT1'
turn    dw 0
ready   dw 0                            ; H: B has its first answers
asked   dw 0                            ; the calls B has begun
ended   dw 0                            ; A has made its calls
order   times STEPS * 4 * 2 db 0        ; at each turn the box and phase, and the VM's number
shared_end:

start:  cld
        mov ax, cs
        add ax, 1000h
        mov [segm], ax                  ; 64 KB for the data
        add ax, 1000h
        mov [stck], ax                  ; and 64 KB for a stack that wraps
        mov si, 81h
        call letter
        cmp al, 'R'
        je resident
        cmp al, 'O'
        je own
        cmp al, 'P'
        je pair
        cmp al, 'H'
        je hold
        cmp al, 'B'
        je busy
        cmp al, 'N'
        je nest
        mov [what], al
        call hex
        mov [mark], al
        add al, '0'
        mov [t_mark], al
        mov [t_into+9], al
        mov [t_back+9], al
        mov [rname+12], al
        call hex
        mov [secs], al
        cmp byte [what], 'S'
        je strat
        cmp byte [what], 'F'
        je file
        cmp byte [what], 'D'
        je dpmi
        jmp failed

resident:
        push cs
        pop ds
        mov dx, shared
        mov ax, 2500h + SHARED
        int 21h
        mov dx, (shared_end - $$ + 100h + 15) / 16
        mov ax, 3100h
        int 21h

; ---- one read through the driver's own entries ----
strat:  call hex
        mov [flags], al
        call hex
        mov [pk+14h], ax
        call driver
        call fill
        mov ax, [segm]
        mov [pk+10h], ax
        call arm
        mov si, t_into
        call e9
        mov bx, pk
        push cs
        pop es
        test byte [flags], 2
        jz .plain
        ; Four words, then the callback's far return at SP = FFFEh. No interrupt of this VM
        ; may push a doubleword across the segment's end meanwhile.
        cli
        mov [keepsp], sp
        mov ss, [stck]
        mov sp, 0Ah
        call far [cs:sentry]
        mov sp, cs
        mov ss, sp
        mov sp, [cs:keepsp]
        sti
        jmp .called
.plain: call far [cs:sentry]
.called:
        call far [cs:ientry]
        call back
        mov ax, [pk+3]
        mov [result], ax
        mov ax, [pk+12h]
        mov [result+2], ax
        jmp report

; ---- by DOS ----
file:   call open
        call fill
        call arm
        mov si, t_into
        call e9
        mov bx, [handle]
        mov cx, BYTES
        push ds
        mov ds, [segm]
        xor dx, dx
        mov ah, 3Fh
        int 21h
        pop ds
        call back
        jc failed
        mov [result], ax
        mov [result+2], cx
report: mov dx, rname
        mov ah, 3Ch
        xor cx, cx
        int 21h
        jc failed
        mov bx, ax
        mov dx, result
        mov cx, 4
        call put
        push ds
        mov ds, [segm]
        xor dx, dx
        mov cx, BYTES
        call put
        pop ds
        cmp ax, BYTES
        jne failed
        mov ah, 3Eh
        int 21h
        mov si, t_after
        call e9
        mov ax, 4C00h
        int 21h

; ---- by DOS from protected mode, through DPMI's simulated interrupt ----
dpmi:   call open
        mov sp, stack_top
        mov ax, cs
        mov es, ax
        mov bx, 1000h + BYTES / 16      ; this segment and the data
        mov ah, 4Ah
        int 21h
        jc failed
        push cs
        pop ds
        call fill
        mov ax, 1687h
        int 2Fh
        test ax, ax
        jnz failed
        mov [pmentry], di
        mov [pmentry+2], es
        mov ax, ds
        mov es, ax
        test si, si
        jz .enter
        mov bx, si
        mov ah, 48h
        int 21h
        jc failed
        mov es, ax
.enter: call arm
        xor ax, ax                      ; a 16-bit client
        call far [pmentry]
        jc failed
        push ds
        pop es
        mov ax, [segm]
        mov [rds], ax
        mov word [reax], 3F00h
        mov ax, [handle]
        mov [rebx], ax
        mov word [recx], BYTES
        mov word [redx], 0
        mov si, t_into
        call e9
        call simulate
        mov ax, [reax]
        mov [result], ax
        mov word [result+2], BYTES
        mov word [reax], 3C00h
        mov word [recx], 0
        mov word [redx], rname
        call own_ds
        call simulate
        mov ax, [reax]
        mov [rebx], ax
        mov word [reax], 4000h
        mov word [recx], 4
        mov word [redx], result
        call own_ds
        call simulate
        mov word [reax], 4000h
        mov word [recx], BYTES
        mov word [redx], 0
        mov ax, [segm]
        mov [rds], ax
        call simulate
        mov word [reax], 3E00h
        call simulate
        mov si, t_after
        call e9
        mov ax, 4C00h
        int 21h

own_ds: mov ax, [segm]
        sub ax, 1000h
        mov [rds], ax
        ret

; INT 21h with the registers of the structure; ends the program on an error
simulate:
        mov dword [rsssp], 0            ; the host's own stack
        mov word [rflags], 0
        mov di, rmcall
        mov ax, 0300h
        mov bx, 21h
        xor cx, cx
        int 31h
        call back                       ; the first instructions after the call
        jc failed
        test byte [rflags], 1
        jnz failed
        ret

; ---- the critical section ----
own:    call hex
        mov [secs], al
        mov ax, 1681h
        int 2Fh
        mov si, t_owns
        call e9
        call ticks
        mov di, ax
        movzx cx, byte [secs]
        imul cx, cx, 18
.wait:  call ticks
        sub ax, di
        cmp ax, cx
        jb .wait
        mov si, t_frees
        call e9
        mov ax, 1682h
        int 2Fh
        mov ax, 4C00h
        int 21h

; ---- two boxes in turns: A asks, B asks, A looks at its answer, B looks at its answer ----
pair:   call joined
        mov word [table], table_a
        cmp byte [box], 'A'
        je .steps
        mov word [table], table_b
        inc word [next]
.steps: call my_turn
        call ask
        call pass_turn
        call my_turn
        call answer
        call pass_turn
        inc byte [step]
        cmp byte [step], STEPS
        jb .steps
        call result_file
        push ds
        mov ds, [shseg]
        mov dx, order
        mov cx, STEPS * 4 * 2
        call put
        pop ds
        mov dx, records
        mov cx, 16 * STEPS
        call put
        mov ax, [segm]
        mov cx, AREA * STEPS
save_area:                              ; CX bytes of segment AX, and the end of a box
        push ds
        mov ds, ax
        xor dx, dx
        call put
        pop ds
        mov ah, 3Eh
        int 21h
        jc failed
        mov si, t_pair
        call e9
        mov ax, 4C00h
        int 21h

; CX bytes at DS:DX to the result file BX: not whole, and the program ends as failed
put:    mov ah, 40h
        int 21h
        jc .bad
        cmp ax, cx
        jne .bad
        ret
.bad:   push cs
        pop ds
        jmp failed

result_file:
        mov dx, pname
        mov ah, 3Ch
        xor cx, cx
        int 21h
        jc failed
        mov bx, ax
        ret

; ---- one box's calls held while the other asks ----
hold:   mov word [need], 3000h
        call joined
        cmp byte [box], 'A'
        jne .b
        mov word [table], table_ha
        mov byte [secs], 4
        call ticks
        mov di, ax
.wait:  mov es, [shseg]
        cmp word [es:ready], 0
        jne .call
        mov ax, 1680h
        int 2Fh
        call ticks
        sub ax, di
        cmp ax, 60 * 18
        jb .wait
        jmp failed
.call:  call advance
        mov al, [step]
        inc al
        mov [mark], al
        call arm
        mov es, [shseg]
        push word [es:asked]
        call ask
        mov es, [shseg]
        mov dx, [es:asked]
        pop ax
        sub dx, ax                      ; how many calls B began meanwhile
        push dx
        call answer
        call places
        pop word [di+14]
        inc byte [step]
        cmp byte [step], HELD
        jb .call
        mov es, [shseg]
        mov word [es:ended], 1
        call result_file
        mov dx, between
        mov cx, 2 * HELD
        call put
        mov dx, records
        mov cx, 16 * HELD
        call put
        mov ax, [segm]
        mov cx, AREA * HELD
        jmp save_area
.b:     mov word [table], table_hb
        call round
        push ds                         ; the first answers kept
        pop es
        mov si, records
        mov di, kept
        mov cx, 16 * HELD
        rep movsb
        push ds
        mov es, [stck]
        mov ds, [segm]
        xor si, si
        xor di, di
        mov cx, AREA * HELD
        rep movsb
        pop ds
        mov es, [shseg]
        mov word [es:ready], 1
.again: call round
        inc word [rounds]
        push ds
        pop es
        mov si, records
        mov di, kept
        mov cx, 16 * HELD
        repe cmpsb
        jne .wrong
        push ds
        mov es, [stck]
        mov ds, [segm]
        xor si, si
        xor di, di
        mov cx, AREA * HELD
        repe cmpsb
        pop ds
        je .same
.wrong: inc word [wrong]
.same:  mov es, [shseg]
        cmp word [es:ended], 0
        je .again
        call result_file
        mov dx, rounds
        mov cx, 4 + 16 * HELD
        call put
        mov ax, [stck]
        mov cx, AREA * HELD
        jmp save_area

; ---- calls made while a request given up still runs ----
busy:   call joined
        mov word [table], table_y
        mov ax, [segm]
        mov [pk+10h], ax
        mov ax, [first]
        mov [pk+14h], ax
        push cs
        pop es
        mov bx, pk
        call far [sentry]
        call far [ientry]
        cmp word [pk+3], 0100h
        jne failed
        mov es, [segm]
        xor di, di
        mov cx, 8000h                   ; the whole segment
        mov ax, 0E5E5h
        rep stosw
        mov byte [mark], 1
        mov byte [secs], 0
        mov byte [flags], 4
        call arm
.next:  call ask
        call was_served
        call untouched                  ; before the answer of a CD request is put there
        call answer
        call was_served
        inc byte [step]
        call untouched
        cmp byte [step], 5
        jb .next
        mov si, t_busy
        call e9
        call ticks
        mov bp, ax
        mov byte [mark], 2
        mov byte [flags], 0
.again: call untouched                  ; nor did the request given up write there as it ended
        call arm
        call ask
        call answer
        call places
        cmp word [di+4], 8102h
        jne .over
        cmp word [di+2], 8102h          ; Strategy had said the same
        jne failed
        cmp word [di+6], 0              ; each refusal moved nothing
        jne failed
        call untouched
        mov ax, 1680h
        int 2Fh
        call ticks
        sub ax, bp
        cmp ax, 60 * 18
        jb .again
.over:  mov si, t_over
        call e9
        inc byte [step]
        call untouched
        call ask
        call answer
        inc byte [step]                 ; behind the last one's place
        call untouched
        call result_file
        mov dx, records
        mov cx, 16 * STEPS
        call put
        mov ax, [segm]
        mov cx, AREA * STEPS
        jmp save_area

; The program ends as failed unless this step's place, those of the steps to come and the rest of the segment are as filled:
; no call wrote where a later one may write over it. Not once a call was served, which the reading then tells
; by its answer, and by its order whether the slowed read had ended
untouched:
        cmp byte [let_in], 0
        jne .x
        call places
        mov es, [segm]
        mov di, ax
        mov cx, ax
        neg cx
        shr cx, 1
        jnz .go
        mov cx, 8000h
.go:    mov ax, 0E5E5h
        repe scasw
        jne failed
.x:     ret
was_served:                             ; [let_in] 1 where this step's read, write or INT 13h was
        call places
        cmp byte [di], K_CD
        je .x
        cmp byte [di], K_BIOS
        je .bios
        cmp word [di+2], 0100h
        je .yes
        cmp word [di+4], 0100h
        jne .x
.yes:   mov byte [let_in], 1
.x:     ret
.bios:  cmp word [di+10], 0             ; the carry
        je .yes
        ret

; ---- a disk call at each tick, inside DOS's own disk calls ----
CHUNK   equ 8191
N_GOT   equ 8000h                       ; in the data segment: the sector a tick reads
N_BIOS  equ 9000h                       ; and what each of the two is
N_UNIT  equ 9200h
nest:   mov word [need], 1000h + (N_UNIT + 512) / 16
        call joined
        mov al, [box]
        mov [nnamed+12], al
        mov [nnamee+12], al
        mov [nnamew+7], al
        mov [nnamev+7], al
        mov ax, [disk]
        add ax, 8
        mov [nedd+8], ax
        mov ax, [first]
        add ax, 40
        mov [npk+14h], ax
        mov ax, [segm]
        mov [nedd+6], ax
        mov [npk+10h], ax
        mov di, N_BIOS
        call n_bios
        mov ax, [n_last]                ; both served before the ticks begin, each its one sector
        test ax, ax
        jnz failed
        cmp word [nedd+2], 1
        jne failed
        call n_past
        jne failed
        call n_keep
        mov di, N_UNIT
        call n_unit
        cmp word [n_last], 0100h
        jne failed
        cmp word [npk+12h], 1
        jne failed
        call n_past
        jne failed
        call n_keep
        mov word [n_last], 0
        mov byte [sname], 'D'           ; and the sums of both sources
        mov dx, sname
        call n_hash
        mov [n_sumd], eax
        mov byte [sname], 'E'
        mov dx, sname
        call n_hash
        mov [n_sume], eax
        cmp byte [n_bad], 0
        jne failed
        mov ax, 3508h
        int 21h
        mov [old8], bx
        mov [old8+2], es
        push cs
        pop ds
        mov dx, tick
        mov ax, 2508h
        int 21h
        mov ah, 52h                     ; DOS's data segment, which has its stacks
        int 21h
        mov [n_dosds], es
        mov byte [n_rounds], 20
.round: mov al, [n_rounds]
        mov [n_key], al
        mov byte [sname], 'D'
        mov dx, nnamed
        mov si, nnamew
        call n_copy
        mov byte [sname], 'E'
        mov dx, nnamee
        mov si, nnamev
        call n_copy
        cmp byte [n_bad], 0
        jne .ended
        call n_look
        cmp byte [n_bad], 0
        jne .ended
        dec byte [n_rounds]
        jz .ended
        cmp word [n_ways+2], 20
        jb .round
        cmp word [n_ways+8+2], 20
        jb .round
        cmp byte [box], 'P'             ; the driver's code waits in DOS alone
        jne .ended
        mov bx, 6                       ; each way inside each letter's calls
.seen:  cmp word [n_seen+bx], 1
        jb .round
        sub bx, 2
        jnb .seen
.ended:
        push ds
        lds dx, [old8]
        mov ax, 2508h
        int 21h
        pop ds
        cmp byte [n_bad], 0
        jne failed
        call result_file
        mov dx, n_ways
        mov cx, N_BYTES
        call put
        push ds
        mov ds, [segm]
        mov dx, N_BIOS                  ; and N_UNIT behind it
        mov cx, 1024
        call put
        pop ds
        mov ax, [segm]
        xor cx, cx                      ; no data: save_area ends the program
        jmp save_area

; sname to the new files DX and SI. [n_outer] says whose disk calls DOS makes meanwhile
n_copy: mov ah, 3Ch
        xor cx, cx
        int 21h
        jc .bad
        mov [n_out], ax
        mov dx, si
        mov ah, 3Ch
        xor cx, cx
        int 21h
        jc .bad
        mov [n_out2], ax
        mov ax, 3D00h
        mov dx, sname
        int 21h
        jc .bad
        mov [handle], ax
.loop:  mov bx, [handle]
        mov cx, CHUNK
        call n_side
        mov ah, 3Fh
        call n_dos
        jc .bad
        test ax, ax
        jz .end
        mov cx, ax
        mov al, [n_key]                 ; other bytes each round: a write that is not made leaves the old ones
        mov bx, cx
        push ds
        mov ds, [segm]
.key:   xor [bx-1], al
        dec bx
        jnz .key
        pop ds
        mov bx, [n_out]
        mov word [n_outer], 8           ; to C:
        call n_write
        jc .bad
        mov bx, [n_out2]
        call n_side
        xor word [n_outer], 4           ; the other letter's
        call n_write
        jnc .loop
.bad:   mov byte [n_bad], 1             ; told once the interrupt is given back
        ret
.end:   mov bx, [handle]
        mov ah, 3Eh
        int 21h
        jc .bad
        mov bx, [n_out]
        mov ah, 3Eh
        int 21h
        jc .bad
        mov bx, [n_out2]
        mov ah, 3Eh
        int 21h
        jc .bad
        ret
; The four copies of this round against their sources' sums, with no calls from the ticks meanwhile
n_look: mov byte [n_in], 1
        mov si, n_files
.next:  mov dx, [si]
        push si
        call n_hash
        pop si
        mov bx, [si+2]
        cmp eax, [bx]
        je .same
        inc word [n_unlike]
.same:  add si, 4
        cmp si, n_files + 16
        jb .next
        mov byte [n_in], 0
        ret

; EAX the sum (FNV-1a, 32 bits) of the file DX, each byte without the round's key
n_hash: mov ax, 3D00h
        int 21h
        jc .bad
        mov [handle], ax
        mov dword [n_sum], 811C9DC5h
.loop:  mov bx, [handle]
        mov cx, CHUNK
        mov ah, 3Fh
        call n_dos
        jc .bad
        test ax, ax
        jz .end
        mov cx, ax
        xor si, si
        mov eax, [n_sum]
        mov dl, [n_key]
        push ds
        mov ds, [segm]
.byte:  xor al, [si]
        xor al, dl
        imul eax, eax, 01000193h
        inc si
        dec cx
        jnz .byte
        pop ds
        mov [n_sum], eax
        jmp .loop
.end:   mov bx, [handle]
        mov ah, 3Eh
        int 21h
        jc .bad
        mov eax, [n_sum]
        ret
.bad:   mov byte [n_bad], 1
        xor eax, eax
        ret

; [n_outer] for calls to the disk that sname is on. Registers kept
n_side: mov word [n_outer], 0
        cmp byte [sname], 'D'
        je .x
        mov word [n_outer], 4
.x:     ret
n_write:
        mov ah, 40h
        call n_dos
        jc .x
        cmp ax, cx
        je .x
        stc
.x:     ret
n_dos:  push ds                         ; INT 21h with the data segment's first bytes
        mov ds, [segm]
        xor dx, dx
        int 21h
        pop ds
        mov word [n_outer], 8           ; the flags are DOS's
        ret

; The sector read last kept at DI of the data segment
n_keep: push ds
        mov ax, [segm]
        mov ds, ax
        mov es, ax
        mov si, N_GOT
        mov cx, 256
        rep movsw
        pop ds
        ret

; One sector by INT 13h, DI unchanged: [n_last] 0 without the carry and with AH 0, AH with the carry,
; and 0200h + AH or 0300h where the two do not agree
n_bios: call n_fill
        mov word [nedd+2], 1
        mov si, nedd
        mov dl, 81h
        mov ah, 42h
        int 13h
        mov byte [n_last+1], 0
        mov [n_last], ah
        jc .carry
        test ah, ah
        jz .x
        mov byte [n_last+1], 2
.x:     ret
.carry: test ah, ah
        jnz .x
        mov byte [n_last+1], 3
        ret
; By Strategy and Interrupt: [n_last] the status
n_unit: call n_fill
        mov word [npk+12h], 1
        mov word [npk+3], 0
        push cs
        pop es
        mov bx, npk
        call far [sentry]
        push word [npk+3]
        call far [ientry]
        mov ax, [npk+3]
        mov [n_last], ax
        pop cx                          ; Strategy leaves the status alone, as in DOS, or gives the answer itself
        jcxz .x
        cmp cx, ax
        je .x
        mov word [n_last], 0FFFFh
.x:     ret
; Whether what is behind the sector of a tick, up to N_BIOS, is as n_fill left it: the zero flag
; DI kept
n_past: push di
        mov es, [segm]
        mov di, N_GOT + 512
        mov cx, (N_BIOS - N_GOT - 512) / 2
        mov ax, 0E5E5h
        repe scasw
        pop di                          ; the flags stay
        ret
n_fill: push di
        mov es, [segm]
        mov di, N_GOT
        mov ax, 0E5E5h
        mov cx, (N_BIOS - N_GOT) / 2
        rep stosw
        pop di
        ret

tick:   pushf
        call far [cs:old8]
        cmp byte [cs:n_in], 0
        jne .no
        mov byte [cs:n_in], 1
        pushad
        push ds
        push es
        push cs
        pop ds
        cld
        mov bp, sp                      ; ES, DS, then PUSHAD's 32 bytes, then IP, CS and flags
        mov word [n_inside], 0
        mov ax, [bp+4+32+2]
        cmp ax, [sentry+2]
        jne .way
        inc word [n_inside]
        inc word [n_driver]
.way:   push word [n_last]
        xor byte [n_turn], 8
        movzx bp, byte [n_turn]         ; this way's four counts
        inc word [ds:n_ways+bp]
        mov byte [n_on], 0
        mov ax, ss
        cmp ax, [n_dosds]
        jne .call
        mov byte [n_on], 1
        inc word [ds:n_ways+bp+2]
.call:  push bp
        test bp, bp
        jnz .unit
        call n_bios
        pop bp
        mov di, N_BIOS
        mov cx, [nedd+2]
        mov ax, [n_last]
        test ax, ax
        jz .served
        cmp ax, 0AAh
        jne .other
        jcxz .refused
        cmp cx, 1
        jne .refused                    ; another count than was asked is wrong
        inc word [n_left]               ; told: the driver leaves the packet as it was, and the carry says that nothing moved
        xor cx, cx
        jmp .refused
.unit:  call n_unit
        pop bp
        mov di, N_UNIT
        mov cx, [npk+12h]
        mov ax, [n_last]
        cmp ax, 0100h
        je .served
        cmp ax, 8102h
        je .refused
.other: inc word [n_others]
        pop bx                          ; this one is the last other answer
        jmp .done
.refused:
        pop word [n_last]
        push bp
        shr bp, 2                       ; 0 or 8 to 0 or 2
        inc word [ds:n_busy+bp]
        add bp, [n_outer]
        push ax
        mov ax, [n_inside]
        add [ds:n_seen+bp], ax
        pop ax
        pop bp
        cmp byte [n_on], 0
        je .moved
        inc word [ds:n_ways+bp+6]
.moved: jcxz .none
        jmp .wrong
.none:  mov es, [segm]
        mov di, N_GOT
        mov ax, 0E5E5h
        mov cx, 256
        repe scasw
        je .done
        jmp .wrong
.served:
        pop word [n_last]
        push bp
        shr bp, 2
        add bp, [n_outer]
        mov ax, [n_inside]
        add [ds:n_serv+bp], ax
        pop bp
        cmp byte [n_on], 0
        je .count
        inc word [ds:n_ways+bp+4]
.count: cmp cx, 1
        jne .wrong
        mov ax, [segm]
        mov es, ax
        push ds
        mov ds, ax
        mov si, N_GOT
        mov cx, 256
        repe cmpsw
        pop ds
        je .done
.wrong: inc word [n_wrong]
.done:  call n_past
        je .kept
        inc word [n_wrong]              ; more than the one sector
.kept:  pop es
        pop ds
        popad
        mov byte [cs:n_in], 0
.no:    iret

; Waits, giving its time away, until box B has begun a round's calls since; a minute at most.
advance:
        movzx bx, byte [step]
        shl bx, 1
        mov es, [shseg]
        mov cx, [es:asked]
        call ticks
        mov di, ax
.look:  mov es, [shseg]
        mov ax, [es:asked]
        sub ax, cx
        mov [between+bx], ax
        cmp ax, HELD
        jae .x
        push cx
        mov ax, 1680h
        int 2Fh
        pop cx
        call ticks
        sub ax, di
        cmp ax, 60 * 18
        jb .look
        jmp failed
.x:     ret

; The three calls once, the records and the data new
round:  mov cx, AREA * HELD
        call fill_cx
        push ds
        pop es
        mov di, records
        mov cx, 16 * HELD
        xor al, al
        rep stosb
        mov byte [step], 0
.next:  mov es, [shseg]
        inc word [es:asked]
        call ask
        call answer
        inc byte [step]
        cmp byte [step], HELD
        jb .next
        ret

; What both boxes of P and of H begin with
joined: mov ax, [2]                     ; the end of the memory that DOS gave it
        mov dx, cs
        sub ax, dx
        cmp ax, [need]                  ; this program's segment and the data's, for H the stack's too
        jae .room
        mov si, t_memory
        call e9
        mov ax, 4C01h
        int 21h
.room:  call letter
        mov [box], al
        mov [pname+12], al
        mov [t_box], al
        call hex
        mov [first], ax
        call hex
        mov [disk], ax
        mov ax, 3500h + SHARED
        int 21h
        cmp dword [es:bx], 'VMT1'
        jne failed
        mov [shseg], es
        call driver
        call find_mx
        mov cx, AREA * STEPS
        jmp fill_cx

; Waits, giving its time away, until the shared count is this box's; a minute at most.
my_turn:
        mov es, [shseg]
        call ticks
        mov di, ax
.look:  mov ax, [es:turn]
        cmp ax, [next]
        je .mine
        mov ax, 1680h
        int 2Fh
        call ticks
        sub ax, di
        cmp ax, 60 * 18
        jb .look
        jmp failed
.mine:  mov ax, 1683h                   ; this VM's number
        int 2Fh
        mov di, [next]
        shl di, 1
        mov al, [box]
        mov [es:order+di], al
        mov [es:order+di+1], bl
        ret
pass_turn:
        mov es, [shseg]
        inc word [es:turn]
        add word [next], 2
        ret

; BX = this step's row of the table, DI = its record, AX = its data's offset
places: movzx bx, byte [step]
        imul di, bx, 16
        add di, records
        imul ax, bx, AREA
        imul bx, bx, 6
        add bx, [table]
        ret

ask:    call places
        mov cl, [bx]
        mov [di], cl
        cmp cl, K_BIOS
        je .bios
        cmp cl, K_CD
        je .cd
        mov [pk+0Eh], ax
        mov ax, [segm]
        mov [pk+10h], ax
        mov al, [bx+1]
        mov [pk+2], al
        mov ax, [bx+2]
        mov [pk+12h], ax
        mov ax, [bx+4]
        add ax, [first]
        mov [pk+14h], ax
        mov word [pk+3], 0
        push cs
        pop es
        mov bx, pk
        call far [sentry]
        mov ax, [pk+3]
        mov [di+2], ax                  ; the status with Interrupt not called yet
        ret
.bios:  mov [edd+4], ax
        mov ax, [segm]
        mov [edd+6], ax
        mov ax, [bx+2]
        mov [edd+2], ax
        cmp ax, 0FFFFh                  ; a flat buffer, which is refused
        jne .buffer
        mov [edd+4], ax
        mov [edd+6], ax
        mov word [edd+2], 1
.buffer:
        mov ax, [bx+4]
        add ax, [disk]
        mov [edd+8], ax
        mov ah, [bx+1]
        mov al, 0
        mov si, edd
        mov dl, 81h
        int 13h
        mov [di+8], ax
        setc [di+10]
        ret
.cd:    push cs
        pop es
        mov cl, [bx+1]
        mov [block], cl
        mov cx, [bx+2]
        mov [rq_len], cx
        mov dword [block+1], 0
        mov dword [block+5], 0
        mov word [block+9], 0
        mov word [request+2], 0FFFFh
        mov word [header+3], 0FFFFh
        mov ah, [mplex]
        mov al, 1
        mov bx, request
        xor cx, cx
        int 2Fh
        mov [di+8], ax
        ret

answer: call places
        cmp byte [di], K_BIOS
        je .bios
        cmp byte [di], K_CD
        je .cd
        push cs
        pop es
        mov bx, pk
        call far [ientry]
        mov ax, [pk+3]
        mov [di+4], ax
        mov ax, [pk+12h]
        mov [di+6], ax
        ret
.bios:  mov ax, [edd+2]
        mov [di+6], ax
        ret
.cd:    mov cx, [header+3]
        mov [di+4], cx
        mov cx, [request+2]
        mov [di+12], cx
        mov es, [segm]
        mov di, ax
        mov si, block
        mov cx, 11
        rep movsb
        ret

; ---- the common parts ----
; The driver's entries and the unit from DOS's table of drives, which reads no disk.
driver: mov ah, 52h
        int 21h
        les di, [es:bx]
.next:  cmp di, 0FFFFh
        je failed
        push es
        push di
        les di, [es:di+13h]
        cmp dword [es:di+0Bh], 'RDCU'
        pop di
        pop es
        jne .no
        cmp byte [es:di+1], 0
        je .have
.no:    les di, [es:di+19h]
        jmp .next
.have:  les di, [es:di+13h]
        mov ax, [es:di+6]
        mov [sentry], ax
        mov ax, [es:di+8]
        mov [ientry], ax
        mov [sentry+2], es
        mov [ientry+2], es
        ret

; The driver's number on INT 2Fh
find_mx:
        mov ah, 0C0h
.scan:  push ax
        xor al, al
        xor bx, bx
        xor cx, cx
        int 2Fh
        cmp al, 0FFh
        pop ax
        jne .no
        cmp bx, 4452h
        jne .no
        cmp cx, 5543h
        je .yes
.no:    inc ah
        jnz .scan
        jmp failed
.yes:   mov [mplex], ah
        mov [rq_buf+2], cs
        mov [header+16], cs
        ret

open:   mov ax, 3D00h
        mov dx, sname
        int 21h
        jc failed
        mov [handle], ax
        ret

fill:   mov cx, BYTES
fill_cx:
        push es
        mov es, [segm]
        xor di, di
        mov al, 0E5h
        rep stosb
        pop es
        ret

; The next read of this VM is the marked one.
arm:    push es
        mov ax, 40h
        mov es, ax
        mov al, [secs]
        mov [es:0F2h], al
        mov al, [flags]
        mov [es:0F3h], al
        mov al, [mark]
        mov [es:0F1h], al
        pop es
        ret

; Every register and flag kept
back:   pushf
        pusha
        mov si, t_back
        call e9
        popa
        popf
        ret

ticks:  push ds
        xor ax, ax
        mov ds, ax
        mov ax, [46Ch]
        pop ds
        ret

letter: lodsb
        cmp al, ' '
        je letter
        and al, 0DFh
        ret

hex:    push bx
        xor bx, bx
.skip:  lodsb
        cmp al, ' '
        je .skip
.digit: cmp al, '0'
        jb .done
        cmp al, '9'
        jbe .low
        or al, 20h
        sub al, 27h
.low:   sub al, '0'
        cbw
        shl bx, 4
        or bx, ax
        lodsb
        jmp .digit
.done:  dec si
        mov ax, bx
        pop bx
        ret

failed: mov si, t_failed
        call e9
        mov ax, 4C01h
        int 21h

e9:     lodsb
        test al, al
        jz .done
        out 0E9h, al
        jmp e9
.done:  ret

; A step: kind and command, count, then the sector from the file's first
K_READ  equ 0
K_BIOS  equ 1
K_CD    equ 2
%macro row 4
        db %1, %2
        dw %3, %4
%endmacro
table_a:
        row K_READ, 04h, 2, 0
        row K_READ, 55h, 0, 0           ; no such command
        row K_READ, 04h, 129, 0         ; over 64 KB
        row K_BIOS, 42h, 1, 8
        row K_BIOS, 42h, 0FFFFh, 0      ; a flat buffer
        row K_CD, 6, 30, 0              ; the status of a drive that is not there
        row K_CD, 6, 5, 0               ; a header too short
table_b:
        row K_READ, 04h, 3, 40
        row K_READ, 04h, 1, 80
        row K_READ, 04h, 1, 20
        row K_BIOS, 0FEh, 1, 0          ; no such function
        row K_BIOS, 42h, 2, 100
        row K_CD, 7, 30, 0              ; the sector size: no drive
        row K_CD, 9, 30, 0              ; the medium changed
table_y:
        row K_READ, 04h, 2, 0           ; given up
        row K_READ, 04h, 1, 40
        row K_READ, 08h, 1, 0           ; a write, which must not be made
        row K_BIOS, 42h, 1, 8
        row K_CD, 6, 30, 0
        row K_READ, 04h, 1, 40          ; the first one refused, again
        row K_BIOS, 42h, 2, 100
table_ha:
        row K_READ, 04h, 2, 0
        row K_BIOS, 42h, 1, 8
        row K_CD, 6, 30, 0
table_hb:
        row K_READ, 04h, 3, 40
        row K_BIOS, 42h, 2, 100
        row K_CD, 7, 30, 0

what    db 0
mark    db 0
secs    db 0
flags   db 0
box     db 0
step    db 0
mplex   db 0
        align 2
next    dw 0
first   dw 0
disk    dw 0
table   dw 0
shseg   dw 0
handle  dw 0
keepsp  dw 0
segm    dw 0
stck    dw 0
result  dw 0, 0
sentry  dd 0
ientry  dd 0
pmentry dd 0
pk      db 1Eh, 0, 4                    ; length, unit, command
        dw 0
        times 8 db 0
        db 0F8h
        dw 0, 0                         ; 0Eh the buffer
        dw BYTES / 512                  ; 12h the count
        dw 0                            ; 14h the first sector
        times 1Eh - ($ - pk) db 0
edd     db 16, 0
        dw 1, 0, 0
        dd 0, 0
request dw 23h, 0FFFFh                  ; struct rdcu_apireq: fn, status
        dd 0, 0, 0
rq_len  dd 30
        dd 0
rq_buf  dw header, 0
        dd 0
header  db 26, 0, 3                     ; IOCTL input of unit 0
        dw 0FFFFh
        times 8 db 0
        db 0
        dw block, 0
        dw 11
        times 30 - ($ - header) db 0
block   times 11 db 0
records times 16 * STEPS db 0
rounds  dw 0                            ; these three as H writes them
wrong   dw 0
kept    times 16 * HELD db 0
between times HELD dw 0                 ; how many calls B began before each of A's
rmcall: dd 0, 0, 0, 0                   ; DPMI's register structure: EDI, ESI, EBP
rebx    dd 0
redx    dd 0
recx    dd 0
reax    dd 0
rflags  dw 0
res     dw 0
rds     dw 0
        dw 0, 0, 0, 0
rsssp   dd 0
rname   db 'C:\RDCU\READx.BIN', 0
pname   db 'C:\RDCU\PAIRx.BIN', 0
sname   db 'D:\SRC.BIN', 0
t_into  db 'LEG INTO x', 13, 10, 0
t_back  db 'LEG BACK x', 13, 10, 0
t_after db 'LEG AFTER '
t_mark  db 'x', 13, 10, 0
t_pair  db 'LEG PAIR '
t_box   db 'x', 13, 10, 0
t_owns  db 'LEG OWNS', 13, 10, 0
t_frees db 'LEG FREES', 13, 10, 0
t_busy  db 'LEG BUSY', 13, 10, 0
t_memory db 'LEG NO MEMORY', 13, 10, 0 ; nothing was asked
t_over  db 'LEG OVER', 13, 10, 0
nnamed  db 'C:\RDCU\NESTxD.BIN', 0
nnamee  db 'C:\RDCU\NESTxE.BIN', 0
nnamew  db 'E:\NESTxW.BIN', 0
nnamev  db 'D:\NESTxV.BIN', 0
need    dw 2000h
let_in  db 0                            ; set by the four calls before LEG BUSY alone, never by the retry
n_rounds db 0
n_turn  db 0
n_on    db 0
        align 2
n_dosds dw 0
n_in    db 0
n_bad   db 0
n_out   dw 0
n_out2  dw 0
old8    dd 0
n_ways  times 8 dw 0                    ; from here as N writes them
n_others dw 0
n_wrong dw 0
n_last  dw 0
n_driver dw 0
n_left  dw 0
n_busy  dw 0, 0
n_seen  times 6 dw 0                    ; refused at a tick in the driver's code, [n_outer] and the way
n_serv  times 6 dw 0                    ; served at one
n_unlike dw 0                           ; copies unlike their source, in all rounds
n_key   dw 0                            ; the last round's
n_sumd  dd 0                            ; the sums of D:\SRC.BIN and of E:'s as read before the ticks
n_sume  dd 0                            ; to here
N_BYTES equ $ - n_ways
n_files dw nnamed, n_sumd, nnamew, n_sumd, nnamee, n_sume, nnamev, n_sume
n_sum   dd 0
n_outer dw 8                            ; the disk calls under way: 0 those for D:, 4 for E:, 8 others
n_inside dw 0
nedd    db 16, 0
        dw 1, N_GOT, 0
        dd 0, 0
npk     db 1Eh, 0, 4
        dw 0
        times 8 db 0
        db 0F8h
        dw N_GOT, 0
        dw 1
        dw 0
        times 1Eh - ($ - npk) db 0
t_failed db 'LEG FAILED', 13, 10, 0
        align 16
        times 512 db 0
stack_top:
