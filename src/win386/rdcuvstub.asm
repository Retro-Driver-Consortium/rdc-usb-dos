; rdcuvstub.asm - what stays of RDCUW30.386 in Windows 3.0's areas when the driver is built
; with a resident stub (design record 0010, section 22.7). Windows 3.0 loads every other
; object as init-discardable, outside the areas all VxDs share. At Sys_Critical_Init this
; stub takes pages from _PageAllocate, copies the objects there, applies the fixups itself
; and goes on into the driver's control procedure. Where that cannot be done, it declines
; the DOS offer at Device_Init, before anything is touched, and stays without effect.
;
; A flat binary that runs wherever it lies. scripts/mkstub.py assembles it, gives it the
; descriptor's bytes and the table of objects (rdcuvstub.inc), and makes it an object of
; the image, the descriptor at its offset 0. The loader fixes up the slots.
        bits 32
        cpu 386
        org 0

%include "rdcuho.inc"
%include "rdcuvstub.inc"        ; STUB_OBJECTS, STUB_PAGES, STUB_ENTRIES, STUB_CHECKSUM,
                                ; STUB_CONTROL, STUB_API, STUB_CONTRACT, and the tables stub_objects, stub_ddb

%macro VMMCALL 1
        int 20h
        dd %1
%endmacro

PAGE_ZEROINIT   equ 1
PAGE_FIXED      equ 8
PG_SYS          equ 1
CB_HIGH_LINEAR  equ 4
DDB_PM_API      equ 32

SYS_CRITICAL_INIT equ 0
DEVICE_INIT     equ 1

descriptor:
        stub_ddb                ; 80 bytes and more: the linked descriptor's

align 16, db 0
control:                        ; EAX message, EBX VM, EDX reference
        cmp eax, SYS_CRITICAL_INIT
        jne .later
        pushfd
        pushad
        cld
        call load
        popad
        popfd
.later: push ebp
        call .here
.here:  pop ebp
        sub ebp, .here
        cmp dword [ebp + loaded], 0
        je .inert
        push eax
        mov eax, [ebp + copy_control]
        mov ebp, [esp + 4]
        mov [esp + 4], eax      ; the copy's control procedure under the return
        pop eax
        ret
.inert: cmp eax, DEVICE_INIT
        jne .done
        call decline
.done:  pop ebp
        clc
        ret

; The descriptor's protected mode API procedure: the copy's. Never reached when the
; driver is not loaded, load having taken it out of the descriptor.
api:    push eax
        call .here
.here:  pop eax
        mov eax, [eax - .here + copy_api]
        xchg eax, [esp]
        ret

; Sys_Critical_Init. EDX: the reference of the DOS offer. Registers are the caller's.
load:   call .here
.here:  pop ebp
        sub ebp, .here
        mov [ebp + reference], edx
        ; the table first: nothing is taken for a damaged one
        mov esi, [ebp + table_slot]
        mov ecx, STUB_ENTRIES
        xor eax, eax
        xor edx, edx
.sum:   rol eax, 1
        add eax, [esi + edx * 4]
        inc edx
        cmp edx, ecx
        jb .sum
        cmp eax, STUB_CHECKSUM
        lea esi, [ebp + damaged]
        jne refuse
        sub esp, 4              ; _PageAllocate's physical address, not asked for
        mov eax, esp
        push dword PAGE_ZEROINIT | PAGE_FIXED
        push eax
        push dword 0FFFFFh
        push dword 0
        push dword 0
        push dword 0
        push dword PG_SYS
        push dword STUB_PAGES
        VMMCALL 00010053h       ; _PageAllocate
        add esp, 36
        lea esi, [ebp + no_memory]
        test eax, eax
        jz refuse
        mov [ebp + block], edx
        ; the objects, each on its own pages, what the file does not hold left zero
        xor ebx, ebx
.copy:  imul eax, ebx, 12
        mov esi, [ebp + eax + stub_objects]             ; loader's fixup: where it put it
        mov ecx, [ebp + eax + stub_objects + 4]         ; bytes of the file
        mov edi, [ebp + eax + stub_objects + 8]         ; offset in our pages
        add edi, [ebp + block]
        mov [ebp + bases + ebx * 4], edi
        rep movsb
        inc ebx
        cmp ebx, STUB_OBJECTS
        jb .copy
        mov esi, [ebp + table_slot]
        mov ecx, STUB_ENTRIES
.next:  lodsd
        mov edi, eax
        and edi, 00FFFFFFh              ; the site's offset in its object
        mov edx, eax
        shr edx, 24
        and edx, 3
        mov ebx, [ebp + bases + edx * 4]
        add edi, ebx                    ; EDI the site, EBX its object's copy
        mov edx, eax
        shr edx, 26
        and edx, 3
        mov edx, [ebp + bases + edx * 4]
        test eax, 10000000h             ; self-relative: the two copies' difference
        jz .add
        sub edx, ebx
.add:   add [edi], edx
        loop .next
        mov eax, [ebp + bases + (STUB_CONTROL >> 24) * 4]
        add eax, STUB_CONTROL & 0FFFFFFh
        mov [ebp + copy_control], eax
        mov eax, [ebp + bases + (STUB_API >> 24) * 4]
        add eax, STUB_API & 0FFFFFFh
        mov [ebp + copy_api], eax
        mov dword [ebp + loaded], 1
        lea esi, [ebp + in_pages]
        call say
        mov eax, [ebp + block]
        jmp say_hex

; ESI: the reason. The API goes; the control procedure stays without effect.
refuse: mov dword [ebp + descriptor + DDB_PM_API], 0
        call say
        ret

; Device_Init of a driver that is not loaded: the offer of the DOS driver is declined, as
; the driver itself declines one (rdcuvxd.c), so that DOS takes the controllers back and
; says what it says after a decline. Written only into a block that is the one the startup
; reference names, inside the resident extent it declares, offered and not yet answered:
; anything else is left alone, and DOS takes an unanswered offer back at Windows' end.
decline:
        pushad
        mov ebx, [ebp + reference]
        movzx ecx, bx                   ; the block's offset in the resident segment
        cmp ecx, STUB_OFFER             ; this build's place for the offer
        jne .no
        cmp ecx, 10000h - RDHO_SIZE
        ja .no
        mov eax, ebx
        shr eax, 16
        jz .no
        mov edx, eax                    ; EDX: the resident segment
        shl eax, 4
        add ecx, eax                    ; ECX: the block's address in DOS
        cmp eax, RDHO_LOW
        jb .no
        cmp ecx, RDHO_HIGH - RDHO_SIZE
        ja .no
        mov edi, eax                    ; EDI: the resident segment's address
        VMMCALL 00010003h               ; Get_Sys_VM_Handle
        mov esi, ecx
        add esi, [ebx + CB_HIGH_LINEAR]
        cmp dword [esi + RDHO_HEADER.signature], RDHO_SIGNATURE
        jne .no
        cmp word [esi + RDHO_HEADER.size], RDHO_SIZE
        jne .no
        cmp word [esi + RDHO_HEADER.version], RDHO_VERSION
        jne .no
        cmp byte [esi + RDHO_HEADER.state], RDHO_OFFERED
        jne .no
        cmp byte [esi + RDHO_HEADER.target], RDHO_WIN30
        jne .no
        cmp dword [esi + RDHO_HEADER.contract], STUB_CONTRACT
        jne .no
        push ecx                        ; the DOS driver of this build's package
        push esi
        push edi
        add esi, RDHO_HEADER.package
        mov edi, [ebp + package_slot]
        mov ecx, RDHO_PACKAGE_SIZE
        cld
        repe cmpsb
        pop edi
        pop esi
        pop ecx
        jne .no
        cmp word [esi + RDHO_BLOCK.resident_segment], dx
        jne .no
        movzx eax, word [esi + RDHO_BLOCK.resident_bytes]
        add eax, edi                    ; the resident extent's end
        cmp eax, RDHO_HIGH
        ja .no
        lea edx, [ecx + RDHO_SIZE]
        cmp edx, eax
        ja .no
        mov eax, [esi + RDHO_HEADER.generation]
        test eax, eax
        jz .no
        cmp [esi + RDHO_BLOCK.result + RDHO_RESULT.generation], eax
        jne .no
        mov ecx, 4                      ; the rest of the result: untouched
.zero:  cmp byte [esi + RDHO_BLOCK.result + ecx], 0
        jne .no
        inc ecx
        cmp ecx, RDHO_RESULT_size
        jb .zero
        mov byte [esi + RDHO_BLOCK.result + RDHO_RESULT.phase], RDHO_DECLINED
        lea esi, [ebp + declined]
        call say
.no:    popad
        ret

say:    push eax
        push edx
.n:     mov al, [esi]
        inc esi
        test al, al
        jz .e
        mov dx, 0E9h
        out dx, al
        jmp .n
.e:     pop edx
        pop eax
        ret

say_hex:                                ; EAX, and the line's end
        mov ebx, eax
        mov ecx, 8
.n:     rol ebx, 4
        mov al, bl
        and al, 15
        cmp al, 10
        jb .d
        add al, 7
.d:     add al, '0'
        mov dx, 0E9h
        out dx, al
        loop .n
        mov al, 10
        mov dx, 0E9h
        out dx, al
        ret

damaged   db 'RDCUVXD: the relocation table is damaged; the driver is not loaded', 10, 0
no_memory db 'RDCUVXD: no memory; the driver is not loaded', 10, 0
in_pages  db 'RDCUVXD: the driver runs from pages at ', 0
declined  db 'RDCUVXD: the DOS offer is declined', 10, 0
align 4, db 0
package_slot  dd 0              ; fixed up by the loader: this build's package, in its data
table_slot    dd 0              ; fixed up by the loader: the relocation table
stub_objects:                   ; per object: fixed up address, file bytes, offset in pages
        stub_rows
loaded        dd 0
reference     dd 0
block         dd 0
copy_control  dd 0
copy_api      dd 0
bases         dd 0, 0, 0, 0
