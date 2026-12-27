; SPDX-License-Identifier: MPL-2.0
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.

; rdcuex1.asm - finds the driver and lists the USB devices: the assembler form of
; rdcuex1.c. GUIDE.TXT. A .COM program:
;   nasm -f bin -I <folder of rdcuapi.inc>/ -o RDCUEX1.COM rdcuex1.asm
        cpu 386
        org 100h
        %include "rdcuapi.inc"

LIST_BYTES      equ 100 * RDCU_NODE_BYTES       ; room for 100 nodes

start:
        ; ---- find the driver: INT 2Fh AL=00h with AH C0h to FFh in turn ----
        mov bp, RDCU_MX_FIRST
.try:   mov ax, bp
        mov ah, al
        xor al, al
        xor bx, bx
        xor cx, cx
        xor dx, dx
        push es
        int 2Fh
        cmp al, 0FFh
        jne .next
        cmp bx, RDCU_MX_BX
        jne .next
        cmp cx, RDCU_MX_CX
        jne .next
        cmp dh, RDCU_API_MAJOR
        jne .next
        cmp dx, RDCU_API_VERSION        ; this minor version or a later one
        jb .next
        cmp dword [es:di+RDCU_PB_SIG], 'RDCB'
        jne .next
        cmp byte [es:di+RDCU_PB_VERSION+1], RDCU_API_MAJOR
        jne .next
        pop es
        mov ax, bp
        mov [mx_id], al
        jmp short found
.next:  pop es
        inc bp
        cmp bp, 0FFh
        jbe .try
        mov dx, msg_none
        jmp fail
found:
        ; ---- the list: RDCU_FN_USBTREE ----
        mov word [req+RDCU_REQ_FN], RDCU_FN_USBTREE
        mov dword [req+RDCU_REQ_BUFLEN], LIST_BYTES
        mov word [req+RDCU_REQ_BUF], list
        mov [req+RDCU_REQ_BUF+2], ds
        mov si, 18                      ; tries while the driver is busy
.call:  mov ah, [mx_id]
        mov al, RDCU_AL_CALL
        mov bx, req                     ; ES:BX, ES is DS in a .COM program
        xor cx, cx
        int 2Fh
        cmp ax, RDCU_E_BUSY
        jne .done
        xor ax, ax                      ; wait for the BIOS's clock to move
        mov fs, ax
        mov eax, [fs:46Ch]
.tick:  cmp eax, [fs:46Ch]
        je .tick
        dec si
        jnz .call
        mov ax, RDCU_E_BUSY
.done:  mov dx, msg_fail
        cmp ax, RDCU_E_OK
        jne fail
        ; ---- one line for each device: its vendor and product ids ----
        mov si, list
        mov bp, list
        add bp, [req+RDCU_REQ_RETLEN]
.node:  cmp si, bp
        jae .end
        cmp byte [si+RDCU_NODE_TYPE], RDCU_UN_DEV
        jne .skip
        mov ax, [si+RDCU_NODE_VID]
        call hex4
        mov dl, ':'
        call putc
        mov ax, [si+RDCU_NODE_PID]
        call hex4
        mov dx, msg_eol
        mov ah, 9
        int 21h
.skip:  add si, RDCU_NODE_BYTES
        jmp .node
.end:   mov ax, 4C00h
        int 21h
fail:   mov ah, 9
        int 21h
        mov ax, 4C01h
        int 21h

hex4:   mov cx, 4
.d:     rol ax, 4
        push ax
        and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 'a' - '9' - 1
.p:     mov dl, al
        call putc
        pop ax
        loop .d
        ret
putc:   push ax
        mov ah, 2
        int 21h
        pop ax
        ret

msg_none        db 'No RDC USB driver.'
msg_eol         db 13, 10, '$'
msg_fail        db 'The call failed.', 13, 10, '$'
mx_id           db 0
                align 4
req:            times RDCU_REQ_BYTES db 0
list:
; The list follows the program. A .COM program has its whole 64 KB segment.
