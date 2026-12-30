# SPDX-License-Identifier: GPL-2.0-or-later
"""Execute the resident's pure admission and header checks with host stubs."""

import os as _os
WINHID = _os.environ["WINHID"]
import argparse
import os
import re
from pathlib import Path
import struct
import subprocess
import sys


def section(source, start, end):
    return source.split(start, 1)[1].split(end, 1)[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("loader", nargs="?", type=Path, default=Path("src/builtin/dos/rdculap.asm"))
    parser.add_argument("--images", action="store_true")
    parser.add_argument("--core", type=Path, default=Path("src/builtin/dos/rdculape.asm"))
    args = parser.parse_args()
    out = args.out
    source = args.loader.read_text(encoding="ascii")
    checks = "check_routes:\n" + section(source, "check_routes:\n", "; BEGIN HOST CHECKS")
    walker = "walk_irq12:\n"
    if walker in source:
        checks += walker + section(source, walker, "; DX is the opaque")
    opaque = "note_opaque_irq12:\n"
    if opaque in source:
        checks += opaque + section(source, opaque, "; Enhanced-mode")
    checks += section(source, "; BEGIN HOST CHECKS\n", "; END HOST CHECKS")
    checks += section(source, "; BEGIN PLATFORM GATE\n", "; END PLATFORM GATE")
    checks = checks.replace("init_plat_seg", "platform_seg")
    checks = checks.replace("push ds", "nop").replace("pop ds", "nop")
    checks = checks.replace("push es", "nop").replace("pop es", "nop")
    checks = checks.replace("mov ds, si", "nop")
    checks = checks.replace("mov dx, es", "xor dx, dx")
    checks = checks.replace("mov ax, es", "mov ax, [reply_seg]")
    checks = checks.replace("mov di, bx", "mov edi, ebx")
    checks = checks.replace("mov ax, cs", "mov ax, 23h")
    checks = checks.replace("cmp di, int74", "cmp edi, int74")
    checks = checks.replace("mov cx, 8", "mov ecx, 8")
    checks = checks.replace("les di, [es:di+2]", "mov edi, [edi+2]")
    if walker in source:
        checks = checks.replace("xor dx, dx\n        cmp dx, ax",
                                "mov dx, [irq_seg]\n        cmp edi, chain_opaque_irq\n"
                                "        jne .segment_ready\n"
                                "        mov dx, [irq_end_seg]\n"
                                ".segment_ready:\n        cmp dx, ax")
    checks = checks.replace("int 21h", "call get_vector").replace("[es:bx]", "[ebx]")
    checks = checks.replace("int 2Fh", "call multiplex")
    checks = checks.replace("cs:", "").replace("[es:di", "[edi")
    definitions = section(source, "; BEGIN IMAGE CONSTANTS\n", "; END IMAGE CONSTANTS")
    core = args.core.read_text(encoding="ascii")
    global core_magic, old_validate
    core_magic = re.search(r"_rdchcore_header:\s*db '([^']+)'", core)[1]
    validate = checks[checks.index("validate_header:"):checks.index("ring_plat_admit:")]
    old_validate = validate.replace("validate_header:", "validate_old_header:", 1)
    old_validate = old_validate.replace("IMAGE_MAGIC", "'RH3C'")
    if "CLEANUP_MAGIC" not in definitions:
        definitions += "\nCLEANUP_MAGIC equ IMAGE_MAGIC\n"
    platform = os.environ.get("PLATFORMDIR", "../plat-dev")
    option_reader = Path(__file__).resolve().parent / "nokbc-option.py"
    nokbc = subprocess.check_output([sys.executable, "-B", option_reader, platform],
                                    encoding="ascii").strip()
    admit_line = re.search(r"^HID_PLAT_NOKBC_ADMIT equ ([01])$", definitions, re.M)
    assert admit_line, "HID_PLAT_NOKBC_ADMIT must be 0 or 1 in the image constants"
    # The ring reader delivers source 10h, so the /NOKBC branch is open.
    assert admit_line[1] == "1", "the ring reader requires HID_PLAT_NOKBC_ADMIT 1"
    forced = definitions[:admit_line.start(1)] + "1" + definitions[admit_line.end(1):]
    failures = run_fixture(out, "resident-checks", checks, definitions, nokbc, admit_line[1] == "1")
    failures += run_fixture(out, "resident-checks-nokbc", checks, forced, nokbc, True)
    failures += gate_boundaries(out, source, definitions, nokbc)
    if failures:
        raise SystemExit(1)
    if args.images:
        check_images(out, args.loader)


def run_fixture(out, name, checks, definitions, nokbc, nokbc_admit):
    nokbc_bit = int(nokbc, 16)
    cases = (
        ("INPUT", 0x0122, 24, 0x8000001F, 0, False),
        ("INPUT with /NOKBC", 0x0122, 24, 0x8000001F, nokbc_bit, nokbc_admit),
        ("client-free", 0x0123, 20, 0x8000000E, 0, True),
        ("I2C suffix", 0x0123, 24, 0x8000002E, 0, True),
        ("old client-free", 0x0121, 24, 0x8000000E, 0, False),
        ("old INPUT with /NOKBC", 0x0121, 24, 0x8000000F, nokbc_bit, False),
        ("unmarked with /NOKBC", 0x0120, 24, 0, nokbc_bit, False),
        ("VALID clear", 0x0122, 24, 0x0000000E, 0, False),
        ("short capabilities", 0x0122, 16, 0x8000000E, 0, False),
        ("short options", 0x0122, 20, 0x8000001F, nokbc_bit, False),
        ("undefined bit", 0x0122, 20, 0x8000004E, 0, True),
        ("null pointer", 0x0122, 24, 0x8000000E, 0, False),
    )
    fixture = """bits 32
%include "rdculapr.inc"
global _start
section .text
%include "hidid.inc"
""" + definitions + """
PLAT_MX_FIRST equ 0C0h
PLAT_MX_LAST equ 0FFh
PLAT_MX_BX equ 'PL'
PLAT_MX_CX equ 'AT'
WINUSB_MPLEX equ 0D4h
WINUSB_MX_BX equ 3357h
PLAT_CAP_VALID equ 80000000h
PLAT_CAP_INPUT equ 00000001h
_start:
        cmp dword [esp], 1
        je .legacy
        mov esi, [esp+8]
        cmp byte [esi], 'm'
        je .matched
        cmp byte [esi], 'c'
        je .cleanup_v1
        cmp byte [esi], 'n'
        je .new_loader
        cmp byte [esi], 'o'
        je .old_loader
        cmp byte [esi], 'p'
        je .previous_core
        cmp byte [esi], 's'
        je .superseded_core
        cmp byte [esi], 't'
        je .pre_reset_core
        cmp byte [esi], 'u'
        je .pre_loss_core
        cmp byte [esi], 'v'
        je .pre_peer_core
        cmp byte [esi], 'w'
        je .pre_handover_core
        cmp byte [esi], 'r'
        je .route
        movzx esi, byte [esi]
        sub esi, 'A'
        mov esi, [platform_cases + esi*4]
        mov [platform_cb], esi
        mov byte [answer], 3
        call scan_residents
        jc .rejected
        cmp byte [mplex], 0C2h
        jne fail
        xor ebx, ebx
        jmp done
.rejected:
        mov ebx, 1
        jmp done
.route:
        cmp byte [esi+1], 'n'
        je .scan_route
        mov byte [answer], 3
        mov dword [platform_cb], platform_2
        cmp byte [esi+1], 'k'
        jne .scan_route
        mov dword [platform_cb], platform_1
.scan_route:
        cmp byte [esi+2], 's'
        jne .scan
        mov byte [answer], 4              ; unexpected conflicting resident
.scan:  push esi
        call scan_residents
        pop esi
        jc fail
        cmp byte [mplex], 0C2h
        jne fail
        cmp byte [esi+1], 'n'
        je .unadmitted
        cmp byte [ring_answered], 1
        jne fail
        cmp byte [ring_mux_id], 0FFh
        jne fail
        cmp word [platform_seg], 3000h
        jne fail
        cmp byte [esi+1], 't'
        je .high_opaque
        cmp byte [esi+1], 'z'
        je .no_platform_hop
        cmp byte [esi+1], 'h'
        je .rom_route
        cmp byte [esi+1], 'b'
        je .bad_header
        cmp byte [esi+1], 'l'
        je .loop_header
        cmp byte [esi+1], 'w'
        je .shared_route
        cmp byte [esi+1], 'u'
        je .shared_route
        cmp byte [esi+1], 'f'
        jne .check_route
        mov word [irq_seg], 4000h
        jmp .check_route
.high_opaque:
        mov word [irq_seg], 0F000h
        jmp .check_route
.no_platform_hop:
        mov word [irq_seg], 4000h
.rom_route:
        mov word [irq_end_seg], 0F000h
        mov dword [irq_entry], sharing_irq
        jmp .check_route
.bad_header:
        mov word [sharing_irq+6], 0
        jmp .rom_route
.loop_header:
        mov dword [sharing_irq+2], sharing_irq
        jmp .rom_route
.shared_route:
        mov word [irq_seg], 4000h
        mov dword [irq_entry], sharing_irq
        cmp byte [esi+1], 'u'
        jne .check_route
        mov word [irq_end_seg], 5000h
        jmp .check_route
.unadmitted:
        cmp byte [ring_answered], 0
        jne fail
        cmp word [platform_seg], 0
        jne fail
.check_route:
        call check_routes
        jnc .admitted_route
        cmp byte [aux_unverified], 0
        jne fail
        jmp .rejected
.admitted_route:
        xor ebx, ebx
        cmp byte [aux_unverified], 1
        je done
        mov ebx, 3                         ; admitted without the aux guard
        jmp done
.matched:
        mov dword [header], '<CORE>'
        mov ebx, header
        call validate_header
        jc fail
        xor ebx, ebx
        jmp done
.new_loader:
        mov dword [header], 'RH3C'
        jmp .reject_image
.previous_core:
        mov dword [header], 'RH4C'
        jmp .reject_image
.pre_reset_core:
        mov dword [header], 'RH6C'
        jmp .reject_image
.superseded_core:
        mov dword [header], 'RH5C'
        jmp .reject_image
.pre_loss_core:
        mov dword [header], 'RH7C'
        jmp .reject_image
.pre_peer_core:
        mov dword [header], 'RH7D'
        jmp .reject_image
.pre_handover_core:
        mov dword [header], 'RH8D'
.reject_image:
        mov ebx, header
        call validate_header
        jnc fail
        xor ebx, ebx
        jmp done
.old_loader:
        mov dword [header], '<CORE>'
        mov ebx, header
        call validate_old_header
        jnc fail
        xor ebx, ebx
        jmp done
.legacy:
        call scan_residents
        jc fail
        cmp byte [mplex], 0C2h
        jne fail

        ; A late duplicate or conflicting resident wins over an earlier free slot.
        mov byte [answer], 1
        call scan_residents
        jnc fail
        cmp byte [cleanup_calls], 0
        jne fail
        call .inactive_cleanup
        mov byte [answer], 2
        call scan_residents
        jnc fail
        mov byte [answer], 3
        call scan_residents
        jnc fail
        mov byte [answer], 4
        call scan_residents
        jnc fail
        mov byte [answer], 5
        call scan_residents
        jnc fail

        mov ebx, header
        call validate_header
        jc fail
        mov dword [header+12], IMAGE_BASE+4096
        mov dword [header+36], IMAGE_BASE+4096
        call validate_header
        jnc fail
        mov dword [header+12], IMAGE_BASE+32768
        mov dword [header+36], IMAGE_BASE+32768
        add dword [header+40], 16
        call validate_header
        jnc fail
        sub dword [header+40], 16
        dec dword [actual_size]
        call validate_header
        jnc fail
        inc dword [actual_size]
        mov dword [header], 'W3CI'
        call validate_header
        jnc fail
        mov dword [header], IMAGE_MAGIC
        mov dword [header+16], IMAGE_BASE+HDR_SIZE-1
        call validate_header
        jnc fail
        mov dword [header+16], IMAGE_BASE+HDR_SIZE
        mov dword [header+20], IMAGE_BASE+256
        call validate_header
        jnc fail
        mov dword [header+20], IMAGE_BASE+HDR_SIZE+1
        mov dword [header+36], IMAGE_BASE+32768+16
        call validate_header
        jnc fail
        ; the bound of the span is IMAGE_LIMIT, and a file may be longer than 64 KB
        mov dword [header+8], IMAGE_BASE+70000
        mov dword [actual_size], 70000
        mov dword [header+12], IMAGE_BASE+IMAGE_LIMIT
        mov dword [header+36], IMAGE_BASE+IMAGE_LIMIT
        mov dword [header+40], IMAGE_BASE+IMAGE_LIMIT-CORE_STACK_SIZE
        call validate_header
        jc fail
        mov dword [actual_size], 70000-65536
        call validate_header
        jnc fail
        mov dword [actual_size], 70000
        add dword [header+12], 16
        add dword [header+36], 16
        add dword [header+40], 16
        call validate_header
        jnc fail
        xor ebx, ebx
        jmp done
.cleanup_v1:
        call .inactive_cleanup
        xor ebx, ebx
        jmp done
.inactive_cleanup:
        mov byte [answer], 6
        call scan_residents
        jnc fail
        cmp byte [cleanup_calls], 1
        jne fail
        ret
fail:   mov ebx, 2
done:   mov eax, 1
        int 80h

multiplex:
        cmp al, 0Bh
        je .cleanup
        cmp ah, 0C0h
        je .occupied
        cmp ah, 0C1h
        je .legacy_alias
        cmp byte [answer], 5
        je .occupied
        cmp byte [answer], 4
        jne .late
        cmp ah, WINUSB_MPLEX
        je .winusb
.late:  cmp ah, 0FFh
        jne .return
        cmp byte [answer], 1
        je .ours
        cmp byte [answer], 6
        je .inactive
        cmp byte [answer], 2
        je .peer
        cmp byte [answer], 3
        jne .return
        mov bx, PLAT_MX_BX
        mov cx, PLAT_MX_CX
        mov edi, [platform_cb]
        mov word [reply_seg], 3000h
        jmp .occupied
.ours:  mov di, 1
        jmp .hid
.inactive:
        xor di, di
.hid:   mov bx, HID_MX_BX
        mov cx, HID_MX_CX
        jmp .occupied
.peer:  mov bx, PEER_MX_BX
        mov cx, PEER_MX_CX
        jmp .occupied
.winusb:
        mov bx, WINUSB_MX_BX
.occupied:
        mov al, 0FFh
.return:
        ret
.cleanup:
        cmp ax, 0FF0Bh
        jne fail
        or bx, cx
        jnz fail
        cmp edx, CLEANUP_MAGIC
        jne fail
        cmp di, 1                       ; inactive revision-1 protocol
        jne fail
        cmp esi, 'RCLN'
        jne fail
        inc byte [cleanup_calls]
        xor ax, ax
        ret
.legacy_alias:
        mov ax, 0D6FFh
        ret

get_vector:
        cmp ax, 3574h
        jne .mouse
        mov ebx, [irq_entry]
        mov ax, [irq_seg]
        mov [reply_seg], ax
        ret
.mouse:
        cmp ax, 3533h
        jne fail
        xor bx, bx
        mov word [reply_seg], 0
        ret

""" + (checks + old_validate).replace("[bx", "[ebx").replace("movzx si,", "movzx esi,") + """
section .data
ux_seg dw 0FFFFh
usb_first db 0
mplex db 0
mplex_free db 0
rdch_plat_link times RL_SIZE db 0
ring_version dw 0
ring_opts dw 0
ring_caps dd 0
ring_answered db 0
ring_mux_id db 0
platform_seg dw 0
aux_unverified db 0
irq_seg dw 3000h
irq_end_seg dw 3000h
irq_entry dd opaque_irq
sharing_irq dw 00EBh
            dd chain_opaque_irq
            dw 424Bh
chain_opaque_irq db 0CFh
opaque_irq db 0CFh
int74 db 0CFh
reply_seg dw 0
answer db 0
cleanup_calls db 0
platform_cb dd platform_0
actual_size dd 256
header dd IMAGE_MAGIC, IMAGE_BASE, IMAGE_BASE+256, IMAGE_BASE+32768
       dd IMAGE_BASE+HDR_SIZE, IMAGE_BASE+HDR_SIZE+1, IMAGE_BASE+HDR_SIZE+2
       dd IMAGE_BASE+HDR_SIZE+3, IMAGE_BASE+HDR_SIZE+4, IMAGE_BASE+32768, IMAGE_BASE+8192
"""
    fixture = fixture.replace("<CORE>", core_magic)
    for i, (_, version, size, caps, opts, _) in enumerate(cases):
        fixture += f"platform_{i}: dd 0\n dw {version}, {size}\n dd 0, 0, {caps}, {opts}\n"
    pointers = [f"platform_{i}" for i in range(len(cases) - 1)] + ["0"]
    fixture += "platform_cases: dd " + ", ".join(pointers) + "\n"
    # The production header loop uses a 16-bit source pointer in real mode.
    fixture = fixture.replace("lea si, [ebx+16]", "lea esi, [ebx+16]")
    fixture = fixture.replace("[si]", "[esi]").replace("add si, 4", "add esi, 4")
    asm = out / f"{name}.asm"
    obj = out / f"{name}.o"
    exe = out / name
    asm.write_text(fixture, encoding="ascii")
    subprocess.run(["nasm", "-f", "elf32", "-I", WINHID + "/src/include/", "-I", "src/builtin/dos/", f"-DOPT_NOKBC={nokbc}",
                    "-o", obj, asm], check=True)
    subprocess.run(["ld", "-m", "elf_i386", "-o", exe, obj], check=True)
    code = subprocess.run([exe]).returncode
    print(f"{name}: DOS PS/2 resident admission and image checks (exit {code})")
    failures = int(code != 0)
    for case, label, expected in (
        ("rk", "admitted headerless /NOKBC hook remains guarded", 0),
        ("rh", "admitted KB header reaches BIOS without guard", 3),
        ("rb", "bad KB signature remains guarded", 0),
        ("rl", "KB forward loop is unverifiable", 1),
        ("rc", "admitted client-free hook", 0),
        ("rw", "sharing header above admitted platform", 0),
        ("rz", "sharing header without platform hop ends at BIOS", 1),
        ("rt", "headerless F000h UMB is treated as BIOS", 3),
        ("ru", "sharing header above unrelated opaque handler", 1),
        ("rf", "foreign IRQ 12 segment", 1),
        ("rn", "platform segment without admission", 1),
        ("rfs", "foreign case with a failed mux scan", 2),
        ("rns", "unadmitted case with a failed mux scan", 2),
    ):
        if case == "rk" and not nokbc_admit:
            continue
        code = subprocess.run([exe, case]).returncode
        passed = code == expected
        failures += not passed
        print(f"{'PASS' if passed else 'FAIL'}: INIT route {label} (exit {code})")
    for i, (name, _, _, _, _, admit) in enumerate(cases):
        code = subprocess.run([exe, chr(ord("A") + i)]).returncode
        passed = code == int(not admit)
        failures += not passed
        print(f"{'PASS' if passed else 'FAIL'}: DOS platform {name} (exit {code})")
    for case, name in (("cleanup", "inactive revision-1 resident cleanup"),
                       ("matched", "matched loader/core"),
                       ("new", "new loader and old core refused"),
                       ("previous", "new loader and revision 2 core refused"),
                       ("superseded", "new loader and revision 3 core refused"),
                       ("old", "old loader and new core refused")):
        code = subprocess.run([exe, case]).returncode
        failures += code != 0
        print(f"{'PASS' if code == 0 else 'FAIL'}: {name} (exit {code})")
    for case, previous, cores in (("t", 4, ("RH7C", "RH7D", "RH8D", "RH9D")),
                                   ("u", 5, ("RH7D", "RH8D", "RH9D")),
                                   ("v", 6, ("RH8D", "RH9D")),
                                   ("w", 7, ("RH9D",))):
        if core_magic in cores:
            code = subprocess.run([exe, case]).returncode
            print(f"{'PASS' if not code else 'FAIL'}: revision {previous} core refused (exit {code})")
            failures += int(code != 0)
    return failures


def gate_boundaries(out, source, definitions, nokbc):
    """Run the unmodified gate and IRQ walker with 16-bit addressing."""
    walker = "walk_irq12:\n" + section(source, "walk_irq12:\n", "; DX is the opaque")
    opaque = "note_opaque_irq12:\n" + section(
        source, "note_opaque_irq12:\n", "; Enhanced-mode")
    # Use writable flat fixture storage for the resident CS-relative fields.
    opaque = opaque.replace("[cs:platform_seg]", "[ebx]").replace(
        "[cs:aux_unverified]", "[ebx+2]")
    walker = walker.replace("[cs:platform_seg]", "[dword route_state]")
    gate = section(source, "; BEGIN PLATFORM GATE\n", "; Copy only fields")
    asm = out / "gate16.asm"
    obj, exe = asm.with_suffix(".o"), asm.with_suffix("")
    asm.write_text("""bits 32
%include "rdculapr.inc"
global _start
%include "hidid.inc"
""" + definitions + """
PLAT_CAP_VALID equ 80000000h
PLAT_CAP_INPUT equ 1
section .text
_start:
        mov esi, [esp+8]
        movzx esi, byte [esi]
        sub esi, '0'
        cmp esi, 8
        jae .runtime
        movzx edi, word [offsets+esi*2]
        cmp esi, 5
        jae .irq
        mov eax, [caps+esi*4]
        mov dword [control+edi+16], eax
        mov dword [control+edi+20], OPT_NOKBC
        mov word [control+edi+4], 0122h
        mov word [control+edi+6], 24
        cmp esi, 3
        setb byte [expected]
        jmp .segments
.irq:
        ; Give even the truncated headers a pointer to our own handler.
        mov byte [control+edi], 0EBh
        mov word [control+edi+2], int74
        mov word [control+edi+4], 7
        lea ebx, [edi+6]
        movzx ebx, bx
        mov word [control+ebx], 424Bh
        cmp esi, 5
        setne byte [expected]
        jmp .segments
.runtime:
        xor edi, edi
        mov byte [control], 0EBh
        cmp esi, 10
        sete byte [expected]
        jne .header
        mov word [control+4], 0Fh     ; loop back to this header
.header:
        mov word [control+6], 424Bh
.segments:
        mov word [back+4], cs
        mov eax, 123
        mov ebx, 1
        mov ecx, code_desc
        mov edx, 16
        int 80h
        test eax, eax
        jnz unsupported
        mov eax, 123
        mov ebx, 1
        mov ecx, data_desc
        mov edx, 16
        int 80h
        test eax, eax
        jnz unsupported
        mov ax, 0Fh
        mov es, ax
        mov dx, ax
        jmp 7:0
returned:
        xor ebx, ebx
        cmp al, [expected]
        setne bl
        jmp exit
unsupported:
        mov ebx, 2
exit:   mov eax, 1
        int 80h
bits 16
code16:
        cmp si, 8
        jae .runtime
        cmp si, 5
        jae .irq
        call ring_plat_admit
        jmp .back
.irq:
        xor bx, bx
        call walk_irq12
        jnc .back
        cmp dx, 0Fh
        je .opaque
        mov al, 2
        jmp .return
.opaque:
        stc
.back:
        setc al
        jmp .return
.runtime:
        cmp si, 8
        jne .walk
        xor ax, ax
        mov es, ax                   ; direct segment-zero stop
.walk:
        push si
        xor bx, bx
        call walk_irq12
        pop si
        jnc .unexpected
        mov ebx, route_state
        call note_opaque_irq12
        mov ax, cs
        mov es, ax
        mov di, int74
        push ebx
        xor bx, bx
        call walk_irq12
        pop ebx
        jc .unexpected
        mov al, [ebx+2]
        jmp .return
.unexpected:
        mov al, 2
.return:
        a32 jmp far dword [back]
int74 equ $ - code16
        db 0CFh
ux_seg equ $ - code16
        dw 0FFFFh
""" + gate + walker + opaque + """
section .data
code_desc dd 0, code16, 0FFFFh, 44h
data_desc dd 1, control, 0FFFFh, 41h
back dd returned
     dw 0
expected db 0
route_state dw 3000h
            db 0
offsets dw 0FFF9h, 0FFEDh, 0FFE9h, 0FFECh, 0FFE8h
        dw 0FFF8h, 0FFF9h, 0FFFAh
caps dd 80000000h, 80000000h, 80000001h, 80000000h, 80000001h
section .bss
control resb 10020h
""", encoding="ascii")
    subprocess.run(["nasm", "-f", "elf32", "-I", WINHID + "/src/include/", "-I", "src/builtin/dos/", f"-DOPT_NOKBC={nokbc}",
                    "-o", obj, asm], check=True)
    subprocess.run(["ld", "-m", "elf_i386", "-o", exe, obj], check=True)
    failures = 0
    for i, name in enumerate(("prefix crosses segment", "caps cross segment",
                              "options cross segment", "caps end at segment limit",
                              "options end at segment limit",
                              "IRQ 12 prefix ends at segment limit",
                              "IRQ 12 signature straddles segment limit",
                              "IRQ 12 signature wraps to offset zero",
                              "IRQ 12 direct segment-zero stop and recovery",
                              "IRQ 12 shared segment-zero stop and recovery",
                              "IRQ 12 eight-hop exhaustion stays latched")):
        code = subprocess.run([exe, chr(ord("0") + i)]).returncode
        failures += code != 0
        print(f"{'PASS' if code == 0 else 'FAIL'}: 16-bit {name} (exit {code})")
    return failures


def check_images(out, source):
    loader = (out / "RDCHDRV.SYS").read_bytes()
    core = (out / "RDCHCORE.BIN").read_bytes()
    next_device, attrs, strategy, interrupt, name = struct.unpack_from("<IHHH8s", loader)
    assert next_device == 0xFFFFFFFF and attrs == 0x8000 and name == b"RDCHDRV$"
    assert 18 <= strategy < interrupt < len(loader)
    subprocess.run([sys.executable, "-B", Path(__file__).with_name("isrchain.py"),
                    "--source", source, "--image", out / "RDCHDRV.SYS"], check=True)
    magic, base, high_file, high_image, *entries = struct.unpack_from("<4s10I", core)
    stack_bottom = entries.pop()
    stack = entries.pop()
    assert magic == b"RH9D" and base == 0x80004000
    assert high_file == base + len(core)
    assert len(set(entries)) == 5 and all(base + 44 <= entry < high_file for entry in entries)
    assert high_file < high_image <= base + 512 * 1024 and stack == high_image
    assert stack % 16 == 0 and high_file <= stack_bottom == stack - 24 * 1024
    segments = {}
    for line in (out / "rdchcore.map").read_text(encoding="ascii").splitlines():
        fields = line.split()
        if len(fields) == 5 and fields[1] in ("BSS", "STACK"):
            segments[fields[0]] = tuple(int(field, 16) for field in fields[-2:])
    assert segments["_STKSEG"] == (stack_bottom, 24 * 1024)
    assert "_BSS" in segments and sum(segments["_BSS"]) <= stack_bottom
    print("DOS PS/2 linked headers: ok")


if __name__ == "__main__":
    main()
