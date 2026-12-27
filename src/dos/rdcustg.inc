; INIT's returned break address and the separate COMM staging paragraph range
; (design record 0016, sections 14.4 and 14.5). ES:BX is the INIT request,
; ECX its original linear limit. The request already holds the shell-only end.
%if RDCU_API_V09
init_reserve:
        call init_find_stage
        jc .done
        shr ecx, 4
        jz .copy
        cmp cx, [s14_ceiling]
        jae .copy
        mov [s14_ceiling], cx
.copy:  push es
        shr eax, 4
        mov es, ax
        mov di, RDCU_SERXFER_STAGE_END
        mov si, s14_template
        mov cx, S14_TEMPLATE_BYTES
        cld
        rep movsb
        pop es
        ; Add CODE before considering the optional RX status range.
        mov edi, edx
        shr edi, 4
        cmp di, [s14_code_ptr+2]
        jne .status
        call init_code_extent
        jc .status
        push es
        push ax
        mov es, di
        xor di, di
        mov si, s14_code_template
        mov cx, S14_CODE_BYTES
        rep movsb
        pop ax
        pop es
        mov byte [s14_code_ready], 1
.status:
        ; Keep staging when only its separate status neighbor cannot fit.
        ; EDX is the staging end; EBP bounds the extra paragraphs.
        test byte [ser_area+SA_FLAGS], SAF_RX_STATUS
        jz .stage_only
        add edx, SER_N * SER_RX
        cmp edx, ebp
        ja .stage_fallback
        mov ecx, edx
        sub ecx, [drv_lin]
        cmp ecx, init_reserve
        ja .stage_fallback

        push es
        mov edi, edx
        sub edi, SER_N * SER_RX
        shr edi, 4
        mov es, di
        xor di, di
        push ax
        xor ax, ax
        mov cx, SER_N * SER_RX / 2
        rep stosw
        pop ax
        pop es
        mov edi, edx
        sub edi, SER_N * SER_RX
        shr edi, 4
        mov cx, di
        jmp short .publish
.stage_fallback:
        sub edx, SER_N * SER_RX
.stage_only:
        xor cx, cx
.publish:
        movzx edi, ax
        shl edi, 4
        neg edi
        add edi, edx
        mov [es:bx+0Eh], di
        mov [es:bx+10h], ax
        mov [ser_rx_status_seg], cx
        mov [api_shell_hi], edx          ; exclude the reserved range from caller spans
        mov [s14_walk_ptr+2], ax
        mov [stage_seg], ax
.done:  jmp init_success

; Select the CODE segment after the bridge has reserved its memory.
; The staging segment remains zero until INIT has copied the block.
init_code_plan:
        pushad
        push es
        les bx, [reqptr]
        call init_limit
        call init_find_stage
        jc .out
        mov eax, edx
        call init_code_extent
        jc .out
        shr eax, 4
        mov [s14_code_ptr+2], ax
.out:   pop es
        popad
        ret

init_limit:
        movzx ecx, word [es:bx+10h]
        shl ecx, 4
        movzx eax, word [es:bx+0Eh]
        add ecx, eax
        ret

; EDX starts at staging end and advances only when CODE fits.
init_code_extent:
        mov esi, edx
        add esi, S14_CODE_PARAS * 16
        cmp esi, ebp
        ja .short
        mov ecx, esi
        sub ecx, [drv_lin]
        cmp ecx, init_reserve
        ja .short
        mov edx, esi
        clc
        ret
.short: stc
        ret

init_find_stage:
        test byte [p_own], SW_NOSER | SW_WIN
        jnz .refuse
        cmp ecx, 100000h
        ja .refuse                       ; refuse a limit that aliases below 1 MB

        ; This prefix of the discarded INIT image is dead when DOS takes the
        ; returned break address. Leave this code and its copy source above it.
        mov ebp, ecx                    ; original INIT limit
        movzx eax, word [res_end]
        cmp word [wcb_low_end], 0
        je .round
        movzx eax, word [wcb_low_end]
.round: add eax, 15
        and eax, -16
        mov edx, eax
        add edx, RDCU_SERXFER_STAGE_BYTES
        cmp edx, init_reserve
        ja .refuse
        add eax, [drv_lin]
        add edx, [drv_lin]
        cmp edx, ecx
        ja .refuse
        cmp dword [drv_lin], 0A0000h
        jae .umb
        cmp edx, 0A0000h
        ja .refuse
        cmp ebp, 0A0000h
        jbe .umb
        mov ebp, 0A0000h
.umb:
        ; For DEVICEHIGH, CS is the start of the load UMB's allocation and
        ; the request's limit bounds its end. The checks also keep EAX below 1 MB.
        push eax
        call init_ems_frame
        mov ecx, eax
        pop eax
        jc .refuse
        test ecx, ecx
        jz .found
        cmp edx, ecx
        ja .above_frame
        cmp ebp, ecx
        jbe .found
        mov ebp, ecx
        jmp short .found
.above_frame:
        add ecx, 10000h
        cmp eax, ecx
        jb .refuse                       ; staging base before frame end
        sub ecx, 10000h
.found: clc
        ret
.refuse:
        stc
        ret

; Back up the CODE template before setup borrows mbrbuf. INIT is
; already on the request stack, and the settings buffer is still unused.
init_code_copy:
        mov cx, S14_CODE_BYTES
        jmp short init_copy_to_cs
; Save or restore the walk template while setup uses mbrbuf.
init_walk_copy:
        mov cx, S14_TEMPLATE_BYTES
%endif
init_copy_to_cs:
        push es
        push cs
        pop es
        call init_copy_bytes
        pop es
        ret

init_copy_bytes:
        cld
        rep movsb
        ret

%if RDCU_API_V09
; LIM EMS Get Page Frame Segment (INT 67h, AH=41h), only on an EMS vector.
; EAX is the frame's linear start (zero without EMS); CF if it cannot be read.
init_ems_frame:
        pushad
        push ds
        push es
        mov ax, 3567h
        int 21h
        cmp dword [es:0Ah], 'EMMX'
        jne .absent
        cmp dword [es:0Eh], 'XXX0'
        jne .absent
        mov ax, 4100h
        int 67h
        test ah, ah
        jnz .unknown
        movzx eax, bx
        test eax, eax
        jz .unknown
        cmp eax, 0F000h
        ja .unknown
        shl eax, 4
        jmp short .save
.absent:
        xor eax, eax
.save:  pop es
        pop ds
        mov bp, sp
        mov [ss:bp+28], eax            ; PUSHAD's saved EAX
        popad
        clc
        ret
.unknown:
        pop es
        pop ds
        popad
        stc
        ret
%endif
