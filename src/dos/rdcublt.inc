; rdcublt.inc - RDCUDOS.SYS, INIT: the built-in devices' driver RDCULAP.SYS, loaded before
; (design record 0058, section 6). Written new in rdc-usb-dos; new assembly (D43).
;
;   lap_join   before INT 09h, 74h, 15h and 33h are hooked, nothing after it that can fail:
;              RDCULAP.SYS looked for in DOS's device chain and asked, by one far call, who
;              has the pad's port. The answer is ptr_res's AUX_COMMITTED: 0 this driver's
;              routes, 1 RDCULAP.SYS's, 2 nobody's: as with 1 every aux path passes what it
;              is given on
;
; The chain begins at the NUL device's header, 22h bytes into DOS's list of lists (INT 21h
; function 52h) from DOS 3.1 on. It is read only, for LAP_HOPS headers at most. Where it says
; nothing (an older DOS, whose list differs; a chain without an end; no such header) INT 2Fh
; decides: RDCULAP.SYS answers there in every state it stays in memory in, so a PC without
; it keeps this driver's own routes, and with an answer nobody takes the port.

LAP_HOPS        equ 256
lap_seen        db 0                    ; rdcu_mx_find: an INT 2Fh id answered for RDCULAP.SYS
lap_client      db 0                    ; a mouse driver has the pad already: INT 33h is left to it

lap_join:
        push es
        cmp word [cb+CB_DOSVER], 030Ah
        jb .end
        mov cx, LAP_HOPS
        les di, [lol_ptr]
        add di, 22h
.next:  les di, [es:di]
        cmp di, -1
        je .end
        cmp dword [es:di+10], 'RDCU'
        jne .more
        cmp dword [es:di+14], 'LAP$'
        je .found
.more:  loop .next
.end:   cmp byte [lap_seen], 0
        je .x                           ; it is not there
.shut:  mov ax, 2
        jmp short .have
.found: cmp dword [es:di+18], 'LP01'
        jne .shut                       ; not one this driver knows how to ask
        mov [lap_seg], es
        mov ax, [es:di+26]
        mov [lap_end], ax
        mov ah, [mx_id]
        pushf
        cli
        call far [es:di+22]
        popf
.have:  mov [lap_client], ah
        mov [ptr_res+RDCU_PTR_RES_AUX_COMMITTED], al
        and al, 1
        mov [ptr_res+RDCU_PTR_RES_ROUTE], al    ; 0 standalone, 1 combined software
.x:     pop es
        ret
