# SPDX-License-Identifier: GPL-2.0-or-later
"""Check resident call admission and real/VCPI dispatch without ring-0 execution."""

import os
from pathlib import Path
import subprocess
import sys


import stubs


def main():
    out = Path(sys.argv[1])
    source = Path("src/builtin/dos/rdculap.asm").read_text(encoding="ascii")
    definitions = source.split("; BEGIN IMAGE CONSTANTS\n", 1)[1]
    definitions = definitions.split("; END IMAGE CONSTANTS", 1)[0]
    entry = source[source.index("\ncallcore:"):source.index("; 16-bit protected-mode")]
    entry = entry.replace("cs:", "").replace("        cli\n", "")
    for segment in ("ds", "es", "fs", "gs"):
        entry = entry.replace("        push " + segment + "\n", "")
    entry = entry.replace("smsw ax", "mov al, [protected_mode]")
    a = entry.index(".a20ok:")
    b = entry.index(".vcpi:", a)
    entry = entry[:a] + ".a20ok: jmp raw_transition\n" + entry[b:]
    entry = entry.replace("int 67h", "call vcpi_transition")

    fixture = """bits 32
global _start
section .text
""" + definitions + """
CB_FLAGS equ 12
CBF_VCPI equ 20h
SEL_TSS equ 28h
_start:
        mov eax, FN_INIT
        call callcore
        cmp eax, -1
        jne fail
        mov byte [core_ok], 1
        mov eax, FN_COUNT
        call callcore
        cmp eax, -1
        jne fail
        cmp byte [raw_calls], 0
        jne fail
        mov byte [a20_error], 1
        mov eax, FN_INIT
        call callcore
        cmp eax, -1
        jne fail
        cmp byte [busy], 0
        jne fail
        cmp byte [raw_calls], 0
        jne fail
        mov eax, FN_POLL
        mov ebx, 12345678h
        mov byte [a20_error], 0
        call callcore
        cmp eax, 1234h
        jne fail
        cmp byte [raw_calls], 1
        jne fail
        cmp dword [call_fn], FN_POLL
        jne fail
        cmp dword [call_arg], 12345678h
        jne fail
        cmp byte [busy], 0
        jne fail

        mov byte [protected_mode], 1
        mov eax, FN_IRQ
        mov ebx, 12
        call callcore
        cmp eax, -1
        jne fail
        cmp byte [vcpi_calls], 0
        jne fail
        or word [cb+CB_FLAGS], CBF_VCPI
        mov eax, FN_IRQ
        call callcore
        cmp eax, -1
        jne fail
        cmp byte [vcpi_calls], 1
        jne fail
        cmp byte [mode_vcpi], 0
        jne fail
        cmp byte [busy], 0
        jne fail
        cmp dword [call_fn], FN_IRQ
        jne fail
        cmp dword [call_arg], 12
        jne fail
        mov byte [vcpi_success], 1
        mov eax, FN_RESUME
        call callcore
        cmp eax, 5678h
        jne fail
        cmp byte [vcpi_calls], 2
        jne fail
        xor ebx, ebx
        jmp done
fail:   movzx ebx, byte [protected_mode]
        inc ebx
done:   mov eax, 1
        int 80h

a20_enable:
        cmp byte [a20_error], 0
        je .enabled
        stc
        ret
.enabled:
        clc
        ret
raw_transition:
        inc byte [raw_calls]
        mov dword [call_ret], 1234h
        jmp common_ret
vcpi_transition:
        cmp ax, 0DE0Ch
        jne fail
        cmp byte [mode_vcpi], 1
        jne fail
        inc byte [vcpi_calls]
        cmp byte [vcpi_success], 0
        je .failed
        add esp, 4
        mov byte [mode_vcpi], 0
        mov dword [call_ret], 5678h
        jmp common_ret
.failed:
        ret
common_ret:
        mov byte [busy], 0
        popad
        mov eax, [call_ret]
        popf
        ret

""" + entry + """
section .data
cb times 16 db 0
protected_mode db 0
raw_calls db 0
vcpi_calls db 0
vcpi_success db 0
mode_vcpi db 0
core_ok db 0
busy db 0
a20_error db 0
gdt times 64 db 0
vcpi_sw_lin dd 0
call_fn dd 0
call_arg dd 0
call_ret dd 0
save_ss dw 0
save_sp dw 0
save_esp dd 0
"""
    fixture += stubs.ENTRY
    asm = out / "resident-entry.asm"
    obj = out / "resident-entry.o"
    exe = out / "resident-entry"
    asm.write_text(fixture, encoding="ascii")
    platform = os.environ.get("PLATFORMDIR", "../plat-dev")
    option_reader = Path(__file__).resolve().parent / "nokbc-option.py"
    nokbc = subprocess.check_output([sys.executable, "-B", option_reader, platform],
                                    encoding="ascii").strip()
    subprocess.run(["nasm", "-f", "elf32", f"-DOPT_NOKBC={nokbc}", "-o", obj, asm], check=True)
    subprocess.run(["ld", "-m", "elf_i386", "-o", exe, obj], check=True)
    subprocess.run([exe], check=True)
    print("DOS PS/2 real and VCPI call dispatch: ok")


if __name__ == "__main__":
    main()
