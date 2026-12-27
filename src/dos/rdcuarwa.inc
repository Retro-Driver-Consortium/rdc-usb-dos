; Conventional DOS arena liveness, design record 0016, section 14.5.
; Copied into the COMM staging tail. DS remains the resident shell.
; AL selects the task cursor (0) or the held row's IRQ0 cursor (1).
; DX is the root PSP. The stack and all private state are outside the arena.
WA_HEAD         equ 0
WA_PSP          equ 2
WA_ROOT         equ 4
WA_COUNT        equ 6
WA_HASH         equ 8
WA_PREVCOUNT    equ 12
WA_PREVHASH     equ 14
WA_LIVE         equ 18
WA_PREVLIVE     equ 19
WA_ROOTEND      equ 20
WA_BYTES        equ 22

s14_template:
        push bx
        push si
        push di
        push es
        push bp
        push dx
        lea bp, [bx+SO_CURSOR]
        mov di, WA_TASK
        test al, 1
        jnz .held
        mov bp, WA_TASK_CURSOR
        jmp short .head
.held:  mov di, si
        sub di, ser_area+SA_PORTS
        shr di, 6
        imul di, di, WA_BYTES
        add di, WA_HELD
.head:  cmp dx, 51h
        jb .bad
        cmp dx, [s14_ceiling]
        jae .forget
        les bx, [lol_ptr]
        cmp bx, 2
        jb .forget
        mov si, [es:bx-2]
        cmp si, 50h
        jb .forget
        cmp si, [s14_ceiling]
        jae .forget
        xor cx, cx
        les bx, [s14_psp]
        mov ax, es
        test ax, ax
        jz .psp
        mov cx, [es:bx]
.psp:   cmp [cs:di+WA_HEAD], si
        jne .restart
        cmp [cs:di+WA_PSP], cx
        jne .restart
        cmp [cs:di+WA_ROOT], dx
        jne .restart
        call .get_cursor
        test ax, ax
        jnz .resume
.restart:
        mov [cs:di+WA_HEAD], si
        mov [cs:di+WA_PSP], cx
        mov [cs:di+WA_ROOT], dx
        mov word [cs:di+WA_PREVCOUNT], 0
.start: mov dword [cs:di+WA_HASH], 0
        mov word [cs:di+WA_COUNT], 0
        mov byte [cs:di+WA_LIVE], 0
        mov ax, si
.resume:
        mov si, ax
        mov cx, S14_ARENA_STEPS
        dec dx
.header:
        mov es, si
        mov eax, [es:0]
        cmp al, 'Z'
        je .size
        cmp al, 'M'
        jne .forget
.size:  mov bx, [es:3]
        add bx, si
        jc .forget
        inc bx
        jz .forget
        cmp bx, [s14_ceiling]
        ja .forget
        jb .owner
        cmp al, 'Z'
        jne .forget
.owner: rol dword [cs:di+WA_HASH], 5
        xor [cs:di+WA_HASH], eax
        xor [cs:di+WA_HASH+2], bx
        inc word [cs:di+WA_COUNT]
        cmp si, dx
        jne .next
        cmp word [es:3], 16
        jb .next
        push ax
        mov ax, [es:1]
        dec ax
        cmp ax, dx
        pop ax
        jne .next
        mov [cs:di+WA_LIVE], al
        mov [cs:di+WA_ROOTEND], bx
.next:  cmp al, 'Z'
        je .terminal
        mov si, bx
        loop .header
        cmp word [cs:di+WA_PSP], 0
        je .forget
        call .put_cursor
        jmp .pending
.terminal:
        mov ax, [cs:di+WA_COUNT]
        cmp ax, S14_ARENA_STEPS
        jbe .classify                  ; the complete chain fit under one mask
        mov eax, [cs:di+WA_HASH]
        cmp eax, [cs:di+WA_PREVHASH]
        jne .verify
        mov ax, [cs:di+WA_COUNT]
        cmp ax, [cs:di+WA_PREVCOUNT]
        jne .verify
        mov al, [cs:di+WA_LIVE]
        cmp al, [cs:di+WA_PREVLIVE]
        je .classify
.verify:
        mov eax, [cs:di+WA_HASH]
        mov [cs:di+WA_PREVHASH], eax
        mov ax, [cs:di+WA_COUNT]
        mov [cs:di+WA_PREVCOUNT], ax
        mov al, [cs:di+WA_LIVE]
        mov [cs:di+WA_PREVLIVE], al
        mov si, [cs:di+WA_HEAD]
        call .put_cursor
        jmp .start_next
.classify:
        cmp byte [cs:di+WA_LIVE], 0
        jne .alive
        ; A root may have been allocated since an earlier slice. A
        ; plausible current owner can only withhold a negative conclusion.
        cmp word [cs:di+WA_COUNT], S14_ARENA_STEPS
        jbe .bad
        cmp dx, [cs:di+WA_HEAD]
        jb .bad
        cmp dx, bx
        jae .bad
        mov es, dx
        inc dx
        cmp [es:1], dx
        je .forget
.bad:   mov ax, RDCU_E_BADARG
        jmp short .finish
.alive: mov cx, [cs:di+WA_COUNT]
        cmp cx, S14_ARENA_STEPS
        jbe .affirm
        ; The root may have changed after the verifying slice passed it.
        mov es, dx
        mov ax, [es:1]
        dec ax
        cmp ax, dx
        jne .forget
        mov ax, [es:3]
        add ax, dx
        inc ax
        cmp ax, [cs:di+WA_ROOTEND]
        jne .forget
        mov al, [es:0]
        cmp al, [cs:di+WA_LIVE]
        jne .forget
.affirm:
        xor ax, ax
        jmp short .finish
.start_next:
        mov dword [cs:di+WA_HASH], 0
        mov word [cs:di+WA_COUNT], 0
        mov byte [cs:di+WA_LIVE], 0
        jmp short .pending
.forget:
        mov ax, RDCU_E_BUSY
.finish:
        xor si, si
        call .put_cursor
        jmp short .out
.pending:
        mov ax, RDCU_E_BUSY
.out:   cmp ax, 1                       ; CF means evidence of life here
        cmc
        pop dx
        pop bp
        pop es
        pop di
        pop si
        pop bx
        retf

.get_cursor:
        cmp bp, WA_TASK_CURSOR
        je .get_task
        mov ax, [ds:bp]
        ret
.get_task:
        mov ax, [cs:bp]
        ret
.put_cursor:
        cmp bp, WA_TASK_CURSOR
        je .put_task
        mov [ds:bp], si
        ret
.put_task:
        mov [cs:bp], si
        ret

WA_TASK_CURSOR equ RDCU_SERXFER_STAGE_END + ($-s14_template)
        dw 0
WA_TASK equ RDCU_SERXFER_STAGE_END + ($-s14_template)
        times WA_BYTES db 0
WA_HELD equ RDCU_SERXFER_STAGE_END + ($-s14_template)
        times SER_N*WA_BYTES db 0
s14_template_end:
S14_TEMPLATE_BYTES equ s14_template_end-s14_template
; The shell's mbrbuf padding also enforces the smaller INIT copy span.
