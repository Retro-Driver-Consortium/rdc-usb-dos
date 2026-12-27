; winsim.asm - WINSIM.COM, a program that makes the two broadcasts Windows
; makes when it starts and ends in 386 enhanced mode, and nothing else of
; Windows, for the readings of tests/dos-host/irqbase.py (design record 0004,
; section 5.10): what the driver does at INT 2Fh 1605h and 1606h, read where
; Windows itself cannot be started.
;
; Test code, not a driver of this project; written new in rdc-usb-dos.
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
;
; INT 2Fh AX=1605h with ES:BX and DS:SI zero, CX zero, DX zero (386 enhanced
; mode) and DI=030Ah (Windows 3.10), as the Windows start-up broadcast is
; made; 55 BIOS ticks later INT 2Fh AX=1606h with DX zero. It prints
;   SIM START C=cccc    (CX as the broadcast returned it: not zero is a refusal)
;   SIM END
;
; Build: nasm -f bin -o WINSIM.COM winsim.asm

        bits 16
        org 100h

%ifdef RDCU_TEST_HO19
%include "rdcuho.inc"
%endif

start:
%ifdef RDCU_TEST_HO19
        call pci_config
        mov si, m_enter
        call e9
%endif
        push ds
        push es
        xor bx, bx
        mov es, bx
        mov ds, bx
%ifdef RDCU_TEST_HO20
        push cs
        pop es
        mov bx, prior_sis
%endif
        xor si, si
        xor cx, cx
        xor dx, dx
        mov di, 030Ah
        mov ax, 1605h
        int 2Fh
%ifdef RDCU_TEST_HO19
        test cx, cx
        jnz .no_offer
%ifdef RDCU_TEST_HO21
        mov byte [cs:prepared_ok], 0
%endif
        call prepare
%ifdef RDCU_TEST_HO21
        cmp byte [cs:prepared_ok], 0   ; ES:BX may hold another driver's value: only a valid offer is not a chain
        jne .no_offer
        mov si, m_chained
        call e9
%endif
.no_offer:
%endif
        pop es
        pop ds
        push cx
        mov dx, m1
        mov ah, 9
        int 21h
        pop ax
        call hex4
        mov dx, nl
        mov ah, 9
        int 21h
        call ticks
        mov bx, ax
.w:     call ticks
        sub ax, bx
        cmp ax, 55
        jb .w
%ifdef RDCU_TEST_HO19
        mov si, m_exit
        call e9
%endif
        xor dx, dx
        mov ax, 1606h
        int 2Fh
%ifdef RDCU_TEST_HO21
        call check_revoke
        mov si, m_return
        call e9
%endif
        mov dx, m2
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

ticks:  push es
        mov ax, 40h
        mov es, ax
        mov ax, [es:6Ch]
        pop es
        ret

hex4:   push ax
        mov al, ah
        call hex2
        pop ax
hex2:   push ax
        shr al, 4
        call hex1
        pop ax
hex1:   and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     mov dl, al
        mov ah, 2
        int 21h
        ret

%ifdef RDCU_TEST_HO19
; Read the known fixture functions independently of the driver's scan.
; PCI Local Bus Specification 2.3, section 3.2.2.3.2 (mechanism 1).
; Change only CONFIG_ADDRESS, restoring it before IRQs can use it again.
pci_config:
        pushf
        cli
        mov dx, 0CF8h
        in eax, dx
        push eax
        mov bx, 3 << 3                 ; bus 0, slots 3 through 6, function 0
.next:  mov si, m_pci
        call e9
        mov al, bl
        call hex_e9_byte
        mov di, cfg_offsets
.reg:   mov al, ' '
        out 0E9h, al
        movzx eax, byte [cs:di]
        movzx edx, bx
        shl edx, 8
        lea eax, [eax + edx + 80000000h]
        mov dx, 0CF8h
        out dx, eax
        mov dx, 0CFCh
        in eax, dx
        mov cl, 8
.digit: rol eax, 4
        call hex_e9_digit
        dec cl
        jnz .digit
        inc di
        cmp di, cfg_end
        jb .reg
        mov si, m_newline
        call e9
        add bl, 8
        cmp bl, 7 << 3
        jb .next
        pop eax
        mov dx, 0CF8h
        out dx, eax
        popf
        ret

; Simulate the no-hardware outcome using the returned SIS. Carry no result
; forward if the pointer, offer header or fresh result fails these checks.
prepare:
        cmp bx, 0FFFFh - 17
        ja .done
        mov ax, es
        movzx edx, ax
        shl edx, 4
        movzx eax, bx
        add edx, eax
        cmp edx, RDHO_LOW
        jb .done
        cmp edx, RDHO_HIGH - 18
        ja .done
        mov ax, es
        cmp word [es:bx], 3
        jne .done
        cmp ax, [es:bx+12]
        jne .done
        movzx eax, ax
        shl eax, 4
        mov bx, [es:bx+10]
        cmp bx, 10000h - RDHO_SIZE
        ja .done
        movzx edx, bx
        add eax, edx
        cmp eax, RDHO_LOW
        jb .done
        cmp eax, RDHO_HIGH - RDHO_SIZE
        ja .done
        cmp dword [es:bx + RDHO_HEADER.signature], RDHO_SIGNATURE
        jne .done
        cmp word [es:bx + RDHO_HEADER.size], RDHO_SIZE
        jne .done
        cmp word [es:bx + RDHO_HEADER.version], RDHO_VERSION
        jne .done
        cmp byte [es:bx + RDHO_HEADER.state], RDHO_OFFERED
        jne .done
        cmp byte [es:bx + RDHO_HEADER.target], RDHO_WIN31
        jne .done
        mov eax, [es:bx + RDHO_HEADER.generation]
        test eax, eax
        jz .done
        cmp eax, [es:bx + RDHO_BLOCK.result + RDHO_RESULT.generation]
        jne .done
        cmp byte [es:bx + RDHO_BLOCK.result + RDHO_RESULT.phase], RDHO_PENDING
        jne .done
%ifdef RDCU_TEST_HO21
        mov [cs:offer_ptr], bx
        mov [cs:offer_ptr+2], es
%endif
        mov byte [es:bx + RDHO_BLOCK.result + RDHO_RESULT.phase], RDHO_PREPARED
%ifdef RDCU_TEST_HO21
        mov byte [cs:prepared_ok], 1
%endif
        mov si, m_prepared
        call e9
.done:  ret

%ifdef RDCU_TEST_HO21
; The returned block is resident across 1606h. Check that it cannot be reused.
check_revoke:
        push es
        les bx, [cs:offer_ptr]
        mov ax, es
        or ax, bx
        jz .done
        cmp byte [es:bx + RDHO_HEADER.state], RDHO_REVOKED
        jne .done
        cmp dword [es:bx + RDHO_HEADER.generation], 0
        jne .done
        cmp dword [es:bx + RDHO_BLOCK.result + RDHO_RESULT.generation], 0
        jne .done
        cmp byte [es:bx + RDHO_BLOCK.result + RDHO_RESULT.phase], RDHO_PENDING
        jne .done
        mov si, m_revoked
        call e9
.done:  pop es
        ret

offer_ptr  dd 0
prepared_ok db 0
m_chained  db 'HO19 CHAINED', 13, 10, 0
m_revoked  db 'HO19 REVOKED', 13, 10, 0
m_return   db 'HO19 RETURN', 13, 10, 0
%endif

hex_e9_byte:
        rol al, 4
        call hex_e9_digit
        rol al, 4
hex_e9_digit:
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .out
        add al, 7
.out:   out 0E9h, al
        pop ax
        ret

e9:     cld
.next:  cs lodsb
        test al, al
        jz .end
        out 0E9h, al
        jmp .next
.end:   ret

cfg_offsets db 0, 8, 10h, 14h, 18h, 1Ch, 20h, 24h, 2Ch
cfg_end:
m_pci      db 'HO19 CFG ', 0
m_newline  db 13, 10, 0
m_enter    db 'HO19 1605', 13, 10, 0
m_prepared db 'HO19 PREPARED', 13, 10, 0
m_exit     db 'HO19 1606', 13, 10, 0
%ifdef RDCU_TEST_HO20
prior_sis  db 3, 0
           times 16 db 0
%endif
%endif

m1      db 'SIM START C=$'
m2      db 'SIM END', 13, 10, '$'
nl      db 13, 10, '$'
