# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the resident INIT undo routines against DOS vector and XMS stubs."""

import os as _os
WINHID = _os.environ["WINHID"]
import os
from pathlib import Path
import subprocess
import sys


import stubs


def main():
    out = Path(sys.argv[1])
    loader = Path(sys.argv[2] if len(sys.argv) > 2 else "src/builtin/dos/rdculap.asm")
    text = loader.read_text(encoding="ascii").replace("init_plat_seg", "platform_seg")
    ring = "--ring" in sys.argv[3:]
    constants = text.split("; BEGIN IMAGE CONSTANTS\n", 1)[1].split("; END IMAGE CONSTANTS", 1)[0]
    if "CLEANUP_MAGIC" not in constants:
        constants += "\nCLEANUP_MAGIC equ IMAGE_MAGIC\n"
    body = text[text.index("%macro HOOK_ITEM"):text.index("check_routes:")]
    header = text[text.index("int74:\n"):text.index("int74.entry:\n")]
    header = header.replace("dd 0", "dd 74h", 1) + "int74.entry:\n"
    release = text.split("; BEGIN CLEANUP RELEASE\n", 1)[1].split("; END CLEANUP RELEASE", 1)[0]
    release = release.replace("int 21h", "call dos_service")
    release = release.replace("push cs\n        pop ds", "nop")
    release = release.replace("lds dx, [bp-6]", "mov dx, [bp-6]")
    release = release.replace("mov dx, core_file_error", "mov dx, 24h")
    release = release.replace("[bp+2]", "[bp+4]")
    release = release.replace("bp", "ebp").replace(" sp", " esp")
    release = release.replace("        cli", "        nop").replace("        sti", "        nop")
    retry = text.split("; BEGIN CLEANUP RETRY\n", 1)[1].split("; END CLEANUP RETRY", 1)[0]
    retry = retry.replace("        cli", "        nop")
    retry = retry.replace("int 21h", "call dos_service").replace("push bx", "push ebx").replace("pop bx", "pop ebx")
    mux = text[text.index("cleanup_mux:"):text.index("; BEGIN CLEANUP RELEASE")]
    mux = mux.replace("cleanup_busy    db 0", "")
    mux = mux.replace("cs:", "").replace("iret", "ret").replace("jmp far [old2f]", "jmp fail")
    mux = mux.replace("        cli", "        nop").replace("        sti", "        nop")
    mux = mux.replace("push cs\n        pop ds", "nop").replace("mov es, di", "nop")
    init = text[text.index("do_init:"):text.index("; core_init parameters")]
    init = stubs.controller_left_out(init)
    start = init.index("        les bx, [reqptr]")
    init = init[:start] + init[init.index(".realmode:", start):]
    init = init.replace("push cs\n        pop ds", "nop")
    init = init.replace("int 21h", "call dos_indos")
    init = init.replace("les bx, [reqptr]", "mov ebx, request")
    init = init.replace("es:bx", "ebx")
    init = init.replace("push cs\n        pop es", "nop")
    init = init.replace("[hooks+si", "[hooks+esi")
    init = init.replace("xor si, si", "xor esi, esi")
    init = init.replace("mov si, [hook_count]", "movzx esi, word [hook_count]")
    init = init.replace("mov di, old2f", "mov di, 0")
    init = init.replace("mov dx, int2f", "mov dx, 0")
    init = init.replace("mov di, old19", "mov di, 0").replace("mov dx, int19", "mov dx, 0")
    init = init.replace("mov dx, cleanup_mux", "mov edx, cleanup_mux")
    init = init.replace("mov word [sis_path], cb+CB_VXDPATH", "nop")
    init = init.replace("mov word [sis_ref], cb", "nop")
    init = init.replace("mov dword [cb+CB_NOTE], CB_NOTE_MARK", "nop").replace("mov word [cb+CB_NOTE+4], kb_ae", "nop")
    init = init.replace("mov dx, [hooks+esi+3]", "mov dx, 0")
    init = init.replace("add eax, peer_block", "nop")
    init = init.replace("mov word [p_aux_vector], int74", "nop")
    init = init.replace("mov [p_aux_vector+2], cs", "nop")
    init = init.replace("mov word [p_bios_vector], int15", "nop")
    init = init.replace("mov [p_bios_vector+2], cs", "nop")
    init = init.replace("mov eax, [p_bios_vector]\n        mov [rt15_vec], eax\n        call publish_routes\n", "")
    init = init.replace("mov di, [hooks+esi+1]", "mov edi, [hooks+esi+1]")
    body += release
    alloc = text[text.index("xms_alloc_high:"):text.index("; XMS move of")]
    body += alloc
    body = body.replace("dw %2, %3", "dd %2\n        dw %1")
    body = body.replace("mov si, [hook_count]", "movzx esi, word [hook_count]")
    body = body.replace("[hooks+si", "[hooks+esi")
    body = body.replace("sub si, 5", "sub si, 7")
    body = body.replace("[hooks+esi+3]", "[hooks+esi+5]")
    init = init.replace("add si, 5", "add si, 7")
    again = (".again: mov si, 5\n", "        mov si, 10  ", "        sub si, 5\n        jnc .hook\n",
             ".hook:  add word [hook_count], 5 ")
    for old, new in zip(again, (".again: mov esi, 7\n", "        mov esi, 14  ", "        sub esi, 7\n        jnc .hook\n",
                                ".hook:  add word [hook_count], 7 ")):
        assert old in init
        init = init.replace(old, new)
    # the timer's and the keyboard's hooks made ahead of the image's load: this fixture's
    # table entries are 7 bytes
    early = ("        mov di, [hooks+1]\n        mov dx, [hooks+3]\n        call hook\n"
             "        mov word [hook_count], 5\n"
             "        mov al, [hooks+5]\n        mov di, [hooks+6]\n        mov dx, [hooks+8]\n"
             "        call hook\n        mov word [hook_count], 10\n")
    assert early in init
    init = init.replace(early, "        mov edi, [hooks+1]\n        mov dx, 0\n        call hook\n"
                               "        mov word [hook_count], 7\n"
                               "        mov al, [hooks+7]\n        mov edi, [hooks+8]\n"
                               "        mov dx, 0\n        call hook\n"
                               "        mov word [hook_count], 14\n")
    body = body.replace("mov di, [hooks+esi+1]", "mov edi, [hooks+esi+1]")
    body = body.replace("mov es, ax", "nop").replace("        cli", "        nop")
    body = body.replace("movzx bx, byte", "movzx ebx, byte")
    body = body.replace("shl bx, 2", "shl ebx, 2")
    body = body.replace("[es:bx", "[vectors+ebx")
    body = body.replace("mov eax, [di]", "movzx eax, word [edi]")
    body = body.replace("mov [vectors+ebx], eax", "call restore_vector")
    body = body.replace("call far [xmsentry]", "call xms")


    fixture = """bits 32
global _start
section .text
_start:
        call seed_vectors
        mov word [hook_count], hooks_end - hooks - 7
        call restore_hooks
        cmp byte [count], 5
        jne fail
        call restore_hooks
        cmp byte [count], 5
        jne fail
        call seed_vectors
        mov word [hook_count], hooks_end - hooks
        mov byte [order_start], 0
        mov byte [count], 0
        call restore_hooks
        cmp byte [count], 6
        jne fail
        ; a driver that stays for its watch keeps INT 08h and 09h, and INT 74h where the
        ; port was opened
        mov byte [keep_watch], 1
        call seed_vectors
        mov word [hook_count], hooks_end - hooks
        mov byte [order_start], 0
        mov byte [count], 0
        mov byte [port_opened], 1
        call restore_hooks
        cmp byte [count], 3
        jne fail
        mov byte [keep_watch], 0
        mov byte [port_opened], 0
        mov byte [count], 0
        call free_emb
        jc fail
        cmp byte [count], 0
        jne fail
        mov word [emb_handle], 1234h
        call free_emb
        jc fail
        cmp byte [count], 1
        jne fail
        cmp byte [last_service], 0Ah
        jne fail
        cmp word [emb_handle], 0
        jne fail
        mov word [emb_handle], 1234h
        mov byte [emb_locked], 1
        mov byte [count], 0
        mov byte [xms_fail], 1
        call free_emb
        jc fail
        cmp byte [count], 3
        jne fail
        cmp byte [last_service], 0Ah
        jne fail
        cmp word [emb_handle], 0
        jne fail
        cmp byte [emb_locked], 0
        jne fail
        mov word [emb_handle], 1234h
        mov byte [emb_locked], 1
        mov byte [count], 0
        mov byte [xms_fail], 2
        call free_emb
        jnc fail
        cmp byte [count], 2
        jne fail
        cmp byte [last_service], 0Dh
        jne fail
        cmp word [emb_handle], 1234h
        jne fail
        cmp byte [emb_locked], 1
        jne fail
        mov byte [phase], 1
        mov word [emb_handle], 0
        mov byte [emb_locked], 0
        mov dx, 256
        call xms_alloc_high
        cmp ax, 1
        jne fail
        cmp dx, 3333h
        jne fail
        cmp word [emb_handle], 3333h
        jne fail
        cmp word [emb_filler], 0
        jne fail
        cmp byte [alloc_step], 7
        jne fail
        mov byte [phase], 2
        mov byte [alloc_step], 0
        mov word [emb_handle], 0
        mov dx, 256
        call xms_alloc_high
        test ax, ax
        jnz fail
        cmp word [emb_handle], 3333h
        jne fail
        cmp word [emb_filler], 2222h
        jne fail
        call free_emb
        jc fail
        call free_filler
        jc fail
        cmp byte [alloc_step], 10
        jne fail
        cmp word [emb_handle], 0
        jne fail
        cmp word [emb_filler], 0
        jne fail
        mov byte [order_start], 0
        mov byte [init_case], 5
        mov byte [changed_vector], 1
        call run_init
        cmp word [request+3], 0100h
        jne fail
        cmp word [request+0Eh], resident_end
        jne fail
        cmp byte [hooks_retained], 1
        jne fail
        cmp word [vectors+28h*4], 1234h
        jne fail
        mov byte [changed_vector], 0
        mov byte [init_case], 1
        call run_init
        cmp word [request+3], 810Ch
        jne fail
        cmp word [request+0Eh], 0
        jne fail
        cmp word [emb_handle], 0
        jne fail
        cmp word [emb_filler], 0
        jne fail
        cmp word [fhandle], 0FFFFh
        jne fail

        ; an AEh owed after the start's end has looked: the driver stays, both hooks again
        mov byte [init_case], 7
        mov byte [kb_ae], 1
        mov byte [timer_hooks], 0
        mov byte [key_hooks], 0
        call run_init
        cmp word [request+3], 0100h
        jne fail
        cmp word [request+0Eh], resident_end
        jne fail
        cmp byte [keep_watch], 1
        jne fail
        cmp byte [timer_hooks], 2
        jne fail
        cmp byte [key_hooks], 2
        jne fail
        cmp byte [hooks_retained], 0
        jne fail
        mov byte [keep_watch], 0
        mov byte [kb_ae], 0

        mov byte [init_case], 2
        call run_init
        cmp word [request+3], 0100h
        jne fail
        cmp word [request+0Eh], resident_end
        jne fail
        cmp word [emb_handle], 1234h
        jne fail
        cmp byte [emb_locked], 0
        jne fail
        cmp word [emb_filler], 2222h
        jne fail
        cmp word [fhandle], 5
        jne fail
        call run_cleanup

        mov byte [init_case], 3
        call run_init
        cmp word [request+3], 0100h
        jne fail
        cmp word [request+0Eh], resident_end
        jne fail
        cmp word [emb_handle], 1234h
        jne fail
        cmp byte [emb_locked], 1
        jne fail
        cmp word [emb_filler], 0
        jne fail
        cmp word [fhandle], 0FFFFh
        jne fail
        call run_cleanup

        mov byte [init_case], 4
        call run_init
        cmp word [request+3], 0100h
        jne fail
        cmp word [request+0Eh], resident_end
        jne fail
        cmp word [emb_handle], 0
        jne fail
        cmp word [emb_filler], 0
        jne fail
        cmp word [fhandle], 5
        jne fail
        call run_cleanup
        cmp word [fhandle], 0FFFFh
        jne fail
        xor ebx, ebx
        jmp done
fail:   movzx ebx, byte [init_case]
        inc ebx
done:   mov eax, 1
        int 80h

run_cleanup:
        mov word [psp], 9
        mov ah, [mplex]
        xor al, al
        mov di, 1
        call cleanup_mux
        cmp al, 0FFh
        jne fail
        cmp di, 0
        jne fail
        ; Make any accidental cleanup observable before trying credentials.
        mov byte [opener_reused], 1
        mov byte [failure_cleared], 1
        mov dx, [emb_handle]
        mov [saved_handle], dx
        mov dx, [emb_filler]
        mov [saved_filler], dx
        mov dx, [fhandle]
        mov [saved_file], dx
        mov dl, [emb_locked]
        mov [saved_lock], dl
        mov edx, 'W3CI'
        mov di, 1
        mov esi, 'RCLN'
        call expect_refusal
        mov edx, CLEANUP_MAGIC
        mov di, 2
        mov esi, 'RCLN'
        call expect_refusal
        mov edx, CLEANUP_MAGIC
        mov di, 1
        xor esi, esi
        call expect_refusal

        xor bx, bx
        xor cx, cx
        mov edx, CLEANUP_MAGIC
        mov di, 1
        mov esi, 'RCLN'
        mov byte [failure_cleared], 0
        call request_cleanup
        cmp ax, 1
        jne fail

        ; The transient loader has exited. DOS reused its PSP and handle.
        mov byte [failure_cleared], 1
        call request_cleanup
        test ax, ax
        jnz fail
        cmp word [emb_handle], 0
        jne fail
        cmp byte [emb_locked], 0
        jne fail
        cmp word [emb_filler], 0
        jne fail
        cmp word [fhandle], 0FFFFh
        jne fail
        cmp word [psp], 9
        jne fail
        cmp word [error_vector], 4321h
        jne fail
        mov byte [failure_cleared], 0
        mov byte [opener_reused], 0
        ret
expect_refusal:
        mov bx, HID_MX_BX
        mov cx, HID_MX_CX
        call request_cleanup
        mov dx, [saved_handle]
        cmp [emb_handle], dx
        jne .action
        mov dx, [saved_filler]
        cmp [emb_filler], dx
        jne .action
        mov dx, [saved_file]
        cmp [fhandle], dx
        jne .action
        mov dl, [saved_lock]
        cmp [emb_locked], dl
        jne .action
        cmp ax, 2
        jne fail
        ret
.action:
        mov ebx, 7
        jmp done
request_cleanup:
        mov ah, [mplex]
        mov al, 0Bh
        call cleanup_mux
        ret
run_init:
        call seed_vectors
        mov word [psp], 7
        mov byte [cleanup_hooked], 0
        mov byte [count], 0
        push dword .returned
        push ds
        push es
        pushad
        jmp do_init
.returned:
        cmp byte [core_ok], 0
        jne fail
        cmp byte [dos_poll], 0
        jne fail
        cmp byte [init_case], 7
        je .done
        cmp word [hook_count], 0
        jne fail
        mov al, 6
        sub al, [changed_vector]
        cmp byte [count], al
        jne fail
        cmp byte [init_case], 1
        je .done
        cmp byte [cleanup_hooked], 1
        jne fail
.done:  ret
scan_residents:
check_routes:
setup_pm:
        clc
        ret
dos_indos:
        cmp ah, 34h
        jne fail
        ret
load_core:
        mov word [emb_handle], 1234h
        mov byte [emb_locked], 1
        mov word [emb_filler], 2222h
        mov word [fhandle], 5
        clc
        ret
callcore:
        cmp eax, FN_INIT
        jne fail
        cmp word [hook_count], hooks_end - hooks
        jne fail
        mov eax, 1
        ret
hook:
        cmp al, 08h
        jne .key
        inc byte [timer_hooks]
.key:   cmp al, 09h
        jne .other
        inc byte [key_hooks]
.other: cmp al, 2Fh
        jne .done
        cmp edx, cleanup_mux
        jne fail
        mov byte [cleanup_hooked], 1
.done:  ret
dos_safe:
        clc
find_vxd:
kq_drain:
print:
        ret
dos_close:
        cmp word [error_vector], 24h
        jne fail
        cmp word [psp], 77h
        jne fail
        cmp bx, 5
        jne fail
        cmp byte [failure_cleared], 1
        je .retry
        cmp byte [init_case], 2
        je .error
        cmp byte [init_case], 4
        je .error
        jmp .ok
.retry:
        cmp byte [opener_reused], 1
        jne fail
.ok:    clc
        ret
.error: stc
        ret

dos_service:
        cmp ah, 3Eh
        je dos_close
        cmp ax, 3524h
        je .get_error
        cmp ax, 2524h
        je .set_error
        cmp ah, 50h
        je .set
        cmp ah, 51h
        jne fail
        mov bx, [psp]
        ret
.set:   mov [psp], bx
        ret
.get_error:
        mov bx, [error_vector]
        ret
.set_error:
        mov [error_vector], dx
        ret

seed_vectors:
        mov byte [hooks_retained], 0
        mov ecx, 6
.loop:  movzx ebx, byte [order+ecx-1]
        mov [vectors+ebx*4], bx
        mov [vectors+ebx*4+2], cs
        loop .loop
        cmp byte [changed_vector], 0
        je .done
        mov word [vectors+28h*4], 1234h
.done:  ret

restore_vector:
        mov [vectors+ebx], eax
        shr ebx, 2
        cmp bl, al
        jne fail
        movzx edx, byte [count]
        add dl, [order_start]
        add dl, [changed_vector]
        cmp bl, [order+edx]
        jne fail
        inc byte [count]
        ret

xms:
        cmp byte [init_case], 0
        jne xms_init
        cmp byte [phase], 0
        jne xms_alloc_mock
        cmp dx, 1234h
        jne fail
        mov [last_service], ah
        inc byte [count]
        cmp byte [xms_fail], 0
        je .ok
        dec byte [xms_fail]
        xor eax, eax
        ret
.ok:    mov eax, 1
        ret

xms_init:
        cmp byte [failure_cleared], 1
        je .ok
        cmp byte [init_case], 2
        jne .unlock
        cmp ah, 0Ah
        je .error
.unlock:
        cmp byte [init_case], 3
        jne .ok
        cmp ah, 0Dh
        je .error
.ok:    mov eax, 1
        ret
.error: xor eax, eax
        ret

xms_alloc_mock:
        movzx ebx, byte [alloc_step]
        cmp ebx, 10
        jae fail
        cmp ah, [alloc_ops+ebx]
        jne fail
        cmp dx, [alloc_args+ebx*2]
        jne fail
        mov dx, [alloc_ret+ebx*2]
        mov ax, 1
        cmp byte [phase], 2
        jne .clobber
        cmp ebx, 6
        jb .clobber
        cmp ebx, 7
        ja .clobber
        xor eax, eax
.clobber:
        xor ebx, ebx
        inc byte [alloc_step]
        ret

""" + body + init + mux + retry + """
section .data
""" + constants + """
CB_DRVSEG equ 8
CB_MAGIC equ 0
CB_MPLEX equ 10
CB_FLAGS equ 12
CBF_DOSCORE equ 2
resident_end equ 3000h
msg_conflict equ 1
msg_core_failed equ 2
msg_cleanup equ 3
msg_watch equ 4
params equ 0
cb times 32 db 0
request times 32 db 0
rm_seg dw 0
mplex db 0C2h
core_ok db 0
dos_poll db 0
indos_ptr dd 0
drv_lin dd 0
sis_path dd 0
sis_ref dd 0
fhandle dw 0FFFFh
core_psp dw 77h
error_vector dw 4321h
psp dw 9
opener_reused db 0
cleanup_hooked db 0
timer_hooks db 0
key_hooks db 0
cleanup_busy db 0
vectors times 256 dd 0
hooks_retained db 0
changed_vector db 0
init_case db 0
failure_cleared db 0
saved_handle dw 0
saved_filler dw 0
saved_file dw 0
saved_lock db 0
order db 28h, 13h, 15h, 74h, 09h, 08h
order_start db 1
hook_count dw 0
count db 0
emb_handle dw 0
emb_locked db 0
xms_fail db 0
phase db 0
alloc_step db 0
alloc_ops db 9, 0Ch, 0Dh, 0Ah, 9, 9, 0Ah, 0Ah, 0Ah, 0Ah
alloc_args dw 256, 1111h, 1111h, 1111h, 14336, 256, 2222h, 2222h, 3333h, 2222h
alloc_ret dw 1111h, 20h, 0, 0, 2222h, 3333h, 0, 0, 0, 0
emb_filler dw 0
xah_kb dw 0
xah_fill dw 0
last_service db 0
old08 dw 08h
old09 dw 09h
""" + header + """old15 dw 15h
old13 dw 13h
old28 dw 28h
"""
    includes = []
    if ring:
        from rdch_ring import EXTENSION, ring_code
        from rdch_routes import between

        plat = Path(sys.argv[sys.argv.index("--ring") + 1])
        includes = ["-I", "src/builtin/dos/", "-I", WINHID + "/src/include/",
                    "-I", str(plat / "src/host/9x/inc") + "/"]
        scan = between(text, "scan_residents:\n", "; DS:BX holds the complete header")
        scan = (scan.replace("cs:", "").replace("mov ds, si", "nop")
                .replace("int 2Fh", "call platform_mux")
                .replace("mov dx, es", "mov dx, [reply_seg]")
                .replace("mov ax, es", "mov ax, [reply_seg]"))
        startup = between(text, "ring_start:\n", "; AL = vector")
        params = between(text, "params:\n", "p_aux_vector")
        fixture = fixture.replace("section .text\n", """
%include "platid.inc"
%include "hidid.inc"
%include "rdculapr.inc"
section .text
""", 1)
        fixture = fixture.replace("scan_residents:\n", "")
        fixture = fixture.replace("params equ 0", "params:\n" + params)
        fixture = fixture.replace("callcore:\n", """
callcore:
        cmp ebx, params
        jne fail
        mov esi, [ebx+24]               ; core_params.reserved[0]
        cmp esi, rdch_plat_link
        jne fail
        cmp byte [ring_answered], 1
        jne fail
        cmp byte [ring_mux_id], 0E7h
        jne fail
        mov dx, [reply_seg]
        cmp [platform_seg], dx
        jne fail
        call ring_untouched
""", 1)
        fixture = fixture.replace("        mov eax, 1\n        ret\nhook:", """
        cmp byte [init_case], 6
        jne .failed
        xor eax, eax
        ret
.failed: mov eax, 1
        ret
hook:""", 1)
        fixture = fixture.replace("        cmp edx, cleanup_mux\n", """
        cmp byte [init_case], 6
        je .done
        cmp edx, cleanup_mux
""", 1)
        fixture = fixture.replace(".returned:\n", """
.returned:
        cmp byte [init_case], 6
        je .done
        call ring_untouched
""", 1)
        fixture = fixture.replace("        call run_cleanup\n",
                                  "        call run_cleanup\n        call ring_untouched\n")
        fixture = fixture.replace("        xor ebx, ebx\n        jmp done\nfail:", """
        mov byte [init_case], 6
        call run_init
        cmp byte [core_ok], 1
        jne fail
        cmp byte [dos_poll], 1
        jne fail
        cmp word [request+3], 0100h
        jne fail
        cmp byte [ext_queries], 1
        jne fail
        cmp byte [ring_queries], 1
        jne fail
        cmp word [rdch_plat_link+RL_STATE], RL_ATTACHED
        jne fail
        cmp word [rdch_plat_link+RL_SEQ], 1
        jne fail
        cmp dword [rdch_plat_link+RL_LINEAR], 20100h
        jne fail
        call canary_unchanged
        ; A malformed INIT capability reply must use the display notice.
        mov byte [ext_queries], 0
        mov byte [ring_queries], 0
        mov edi, rdch_plat_link
        xor eax, eax
        mov ecx, RL_SIZE
        rep stosb
        and dword [ring_caps], ~PLAT_CAP_RING
        call ring_start
        cmp byte [ring_notices], 1
        jne fail
        call ring_untouched
        xor ebx, ebx
        jmp done
fail:""", 1)
        fixture += ("\nsection .text\nscan_residents:\n" + scan +
                    "\n" + startup +
                    ring_code(text, mux="platform_mux", ring="fixture_ring", retry=False))
        fixture += RING_FIXTURE + EXTENSION
    else:
        fixture += """
section .text
ring_start:
        ret
section .data
p_plat_link dd 0
p_peer_block dd 0
rdch_plat_link times 20 db 0
"""
    fixture += "\nsection .text\npeer_publish: ret\n"
    fixture += stubs.INIT
    asm = out / ("resident-ring-rollback.asm" if ring else "resident-rollback.asm")
    obj = asm.with_suffix(".o")
    exe = asm.with_suffix("")
    asm.write_text(fixture, encoding="ascii")
    platform = os.environ.get("PLATFORMDIR", "../plat-dev")
    option_reader = Path(__file__).resolve().parent / "nokbc-option.py"
    nokbc = subprocess.check_output([sys.executable, "-B", option_reader, platform],
                                    encoding="ascii").strip()
    subprocess.run(["nasm", "-f", "elf32", f"-DOPT_NOKBC={nokbc}", *includes, "-o", obj, asm],
                   check=True)
    subprocess.run(["ld", "-m", "elf_i386", "-o", exe, obj], check=True)
    subprocess.run([exe], check=True)
    print("PASS: DOS rollback " + ("live canary reply and successful INIT control" if ring else "resource cleanup"))


RING_FIXTURE = """
ring_read_ticks:
        xor eax, eax
        ret
ring_log_refusal:
        cmp si, ring_msg_caps
        jne fail
        inc byte [ring_notices]
        ret
platform_mux:
        cmp ah, 0E7h
        je .platform
        cmp ah, 0E8h
        jne .absent
        test al, al
        jnz fail
.platform:
        test al, al
        jnz .ring
        mov al, 0FFh
        mov bx, PLAT_MX_BX
        mov cx, PLAT_MX_CX
        mov di, 100h
        ret
.ring:
        cmp al, 09h
        je .extension
        cmp al, 08h
        jne fail
        inc byte [ring_queries]
        ; The extracted discovery maps this DOS address to fixture_ring.
        mov di, 100h
        xor ax, ax
.absent:
        ret
.extension:
        inc byte [ext_queries]
        mov di, 200h
        xor ax, ax
        ret

ring_untouched:
        cmp byte [ext_queries], 0
        jne fail
        cmp byte [ring_queries], 0
        jne fail
        pushad
        mov edi, rdch_plat_link
        xor eax, eax
        mov ecx, RL_SIZE
        cld
        repe scasb
        jne fail
        popad
canary_unchanged:
        pushad
        cld
        mov esi, fixture_ring
        mov edi, fixture_snapshot
        mov ecx, fixture_ring_end - fixture_ring
        repe cmpsb
        jne fail
        popad
        ret
section .data
ring_msg_caps equ 1
ring_msg_reply equ 2
ring_msg_header equ 3
ring_msg_gate equ 4
rdch_plat_link times RL_SIZE db 0
ring_version dw 0
ring_caps dd 0
ring_notices db 0
ring_last_tick dd 0
ring_answered db 0
ring_mux_id db 0
platform_seg dw 0
mplex_free db 0
ring_queries db 0
ext_queries db 0
reply_seg dw 2000h
in_cli dd 1
platform_cb dd 0
            dw 0122h, 24
            dd 0, 0, 8000001Fh, OPT_NOKBC
align 2
%macro CANARY 0
        dd WIN_RING_SIGNATURE
        dw WIN_RING_VERSION, WIN_RING_HEADER, WIN_RING_ENTRY, 2, 4, 1
        dd 7
        dw 1, 0
        times 40 db 0A5h
%endmacro
fixture_ring:
        CANARY
fixture_ring_end:
fixture_snapshot:
        CANARY
"""

if __name__ == "__main__":
    main()
