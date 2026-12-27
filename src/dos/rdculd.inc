; rdculd.inc - RDCUDOS.SYS: RDCUCORE.BIN's header and length checked at loading (design
; record 0002, section 4.38; issue 0014). Written new in rdc-usb-dos. Included by
; rdcuinit.inc as 16-bit code, and by tests/dos-host/loadmdl.asm as 32-bit code for the
; host test: the two differ in the register that points to the header (HB). The loader
; src/boot/rdcuboot.asm (design record 0017, section 10.2) includes it with
; RDCU_LD_HDR_ONLY defined, for rdcu_hdr_sane alone.
%ifndef HB
%define HB bx
%endif

; The header's addresses (rdcuent.asm) against one another: DS:HB = its 64 bytes as read,
; their magic, link base and number of entries checked. CF set: not a header of an image.
; All unsigned, so that an address below the link base fails as the others do.
rdcu_hdr_sane:
        push eax
        push ecx
        mov eax, [HB+8]                 ; the end of the file's part
        cmp eax, 80004000h + 64         ; more than what was read already
        jbe .bad
        mov ecx, [HB+12]                ; the end with the BSS and the stack
        cmp ecx, eax
        jb .bad
        mov ecx, [HB+32]                ; the stack: inside the image, past the file's part
        cmp ecx, [HB+12]
        ja .bad
        test cl, 3
        jnz .bad
        cmp [HB+40], eax
        jb .bad
        cmp ecx, [HB+40]
        jbe .bad
%assign rdcu_i 0
%rep RDCU_NENT
        mov ecx, [HB+16+rdcu_i]         ; each entry: past the header (to +55, the parameters'
        cmp ecx, 80004000h + 56         ; mark), inside the file's part
        jb .bad
        cmp ecx, eax
        jae .bad
%assign rdcu_i rdcu_i+4
%endrep
        clc
        jmp .x
.bad:   stc
.x:     pop ecx
        pop eax
        ret

%ifndef RDCU_LD_HDR_ONLY                ; RDCUBOOT.BIN takes the header's check alone
; One read of RDCUCORE.BIN held to the length its header gives (record 0002, section
; 4.38; issue 0014): AX = the bytes INT 21h function 3Fh gave, [ld_left] = the bytes the
; file still has by its header, taken down here. CF set: the file goes on past that
; length, or ended before it (a read short of what was asked for, none at all among
; them, with bytes left): it is not the image its header describes, and DOS can give
; such a one with no error (FreeDOS does where the file's chain leaves the disk). A
; short read that is not the last would leave the rest at the wrong addresses as well.
%ifndef LD_LEFT_ELSEWHERE
ld_left         dd 0
%endif
rdcu_rd_check:
        push eax
        movzx eax, ax
        sub [ld_left], eax
        jc .x                           ; more than the header says
        cmp ax, [ichunk]
        je .ok                          ; (CF clear below: a full read)
        cmp dword [ld_left], 1          ; short: CF set where nothing is left
        cmc
        jmp .x
.ok:    clc
.x:     pop eax
        ret
%endif
