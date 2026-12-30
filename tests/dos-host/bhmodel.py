#!/usr/bin/env python3
"""bhmodel.py - the host test of RDCUDOS.SYS's service of the BIOS's USB boot disk (design
record 0051, section 4; roadmap task 16.2): the hold, the ORIG13 entry and its put-back, the
CHS checks and INT 13h 48h's geometry (src/dos/rdcui13.inc), and INIT's half
(src/dos/rdcuinit.inc: bh_hold_on, bh_o13_on, bh_match, bh_fail, bh_unhook, bh_stay_on).

Test code, not a driver of this project; written new in rdc-usb-dos. All of rdcui13.inc, the
lines of rdcuinit.inc from its record 0051 block to the fourth milestone's, and rdcudos.asm's
hook are written to a work folder and assembled by NASM after this test's stub (the control
block's geometry and BIOS disk count, the request run, the log and print stubbed); the bytes
run on tests/boot/rm386.py's interpreter of the 386's real mode. INT 13h's caller is a frame
pushed as the processor pushes one; the entry runs until its IRET returns to the stub's stop,
or it passes the call on to the "BIOS" (the vector as found) or "DOS" (the ORIG13 pointer DOS
had), two stop addresses. A served call reaches rdcu_req_run, which the interpreter answers as
the image does, every sector moved, and records the request's disk, sector and count; a
request past the disk's size, where a case gives one, is refused 04h, as serve_i13 of
rdcurw.c refuses it (rwmodel.c holds that one to its ends). INT 21h
35h and 25h read and write a vector table in the interpreter's memory; INT 2Fh 13h is DOS's
pointer exchange, which a case can leave out (no ORIG13) or whose pointers it can change
between the hook and the put-back (a later program). Each case checks the answer (AH, CF, AL),
where the call went, the pointers, the flags and the lines. Each altered copy must fail.

    python bhmodel.py --nasm EXE --work DIR

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOS = os.path.normpath(os.path.join(HERE, "..", "..", "src", "dos"))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "boot")))
sys.path.insert(0, os.path.dirname(HERE))
import altpar  # noqa: E402
import rm386  # noqa: E402

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS, FS, GS = range(6)
BASE = 0x1000
SSEG = 0x3000
BUFSEG = 0x5000
SIG = 0x55434452
BIOS13 = (0xF000, 0xE3FE)           # the vector as found
DOS13 = (0x0070, 0x0123)            # DOS's ORIG13 disk pointer as found
DOSHALT = (0x0070, 0x0456)          # and its halt pointer
LATER = (0x2222, 0x0010)            # a later program's handler

MSG_BACK = "RDCUDOS: the USB controllers are handed back to the BIOS\r\n"
MSG_PASS = "RDCUDOS: kept in memory: a later program hooked INT 13h\r\n"
MSG_LOST = "RDCUDOS: the USB disk DOS started from could not be taken back: restart the computer\r\n"
MSG_MATCH = "RDCUDOS: a USB disk the BIOS numbered cannot be matched\r\n"

NAMES = ["int13s", "o13ent", "bh_answer", "bh_start", "win_on", "bh_rst", "bh_o13_back", "bh_hold_on", "bh_o13_on", "bh_match", "bh_fail", "bh_stay_on",
         "i13disk", "i13secs", "i13hold", "i13held", "i13done", "i13amb", "i13none", "i13p48c", "i13p48h", "i13p48s",
         "bh_lost", "bh_on", "o13_on", "o13_left", "bh_v13n", "bh_o13n", "o13_prev", "o13_boot", "old13s",
         "i13busy", "cb", "quiet", "ldr_on", "shut_ret_v", "bh_stay", "rst_hooked", "req_i13", "rdcu_req_run",
         "a20_off", "ho_result", "ho_active", "v86_callee", "v86_kind",
         "ho_bootdl", "bd_seg", "bd_k", "bi_lba", "bi_ok", "bh_rd", "bh_reads", "stop", "block"]

STUB = """; written by tests/dos-host/bhmodel.py; not tracked
        bits 16
        cpu 386
        org 0
%define DRVNAME 'RDCUDOS'
RDCU_HAND_AH    equ 0F7h
RDCU_HAND_SIG   equ 55434452h
RDCU_TA_I13     equ 3
RDCU_VDISK_BIOS equ 1
        struc RDHO_RESULT
.v86_entry      resd 1
        endstruc
CB_NBIOS        equ 5
CB_NUNITS       equ 0
CB_BIOSGEOM     equ 52
        dw """ + ", ".join(NAMES) + """
ho_result       dd 0
ho_active       dd 0
ho_gone         db 0
ho_winver       dw 0                    ; 1605h's DI (rdcuwin.inc)
v86_kind        dw 0
v86_callee:     push bp                 ; the VxD's V86 entry: the kind of the call kept
                mov bp, sp
                push word [bp+6]
                pop word [cs:v86_kind]
                pop bp
                retf
a20_off         db 0                    ; the A20 line, as a case has it
a20_check:      push ax                 ; CF set: off, as rdcudos.asm's
                mov al, [cs:a20_off]
                add al, 0FFh
                pop ax
                ret
quiet           db 1
ldr_on          db 0
win_on          db 0
wcb_win db 0
rst_hooked      db 0
ho_bootdl       db 3
bd_k            db 7
bd_seg          dw 0
                align 4
bi_lba          dd 0FFFFFFFFh
bi_ok           dw 0
                align 4
shut_ret_v      dd 0
cb              times 96 db 0
req_i13         times 8 db 0
msg_ldrlost     db DRVNAME, ': the USB disk DOS started from could not be taken back: restart the computer', 13, 10, '$'
rdcu_req_run:   ret
print:          int 0F1h
                ret
bd_read:        int 0F3h
                ret
ldr_bootmore:   int 0F4h
                ret
e9_str:         ret
e9_dec:         ret
e9_crlf         db 0
rdcu_rst_hook:  mov byte [rst_hooked], 1
                ret
stop:           hlt
block:          hlt
init_block      equ block
"""


def cut(lines, first, last):
    a = next(i for i, l in enumerate(lines) if l.startswith(first))
    b = next(i for i, l in enumerate(lines) if i > a and l.startswith(last))
    return lines[a:b]


def read(name):
    with open(os.path.join(DOS, name), encoding="ascii", newline="") as f:
        return f.read().replace("\r\n", "\n").split("\n")


def sources():
    init = read("rdcuinit.inc")
    return {
        "i13": "\n".join(read("rdcui13.inc")),
        "init": "\n".join(cut(init, "; Record 0051, section 4 (task 16.2): DOS serving the BIOS's USB boot disk, the INIT half.",
                              "; the fourth milestone (record 0002, section 4.5)")),
        "hook": "\n".join(cut(read("rdcudos.asm"), "hook:", "; -----")),
        "vxd": "\n".join(cut(read("rdcuwin.inc"), "rdcu_vxd_here:", "; Called after a successful stop")),
    }


def build(parts, nasm, work, name):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write("\n".join([STUB] + list(parts.values()) + [""]))
    altpar.run([nasm, "-f", "bin", "-o", out, asm], cwd=work, check=True)
    with open(out, "rb") as f:
        return f.read()


def alter(parts, part, old, new):
    t = parts[part]
    assert t.count(old) == 1, (part, old, t.count(old))
    p = dict(parts)
    p[part] = t.replace(old, new)
    return p


SIGPASS = ("        cmp ebx, RDCU_HAND_SIG          ; service, whose disks it no longer serves then\n"
           "        je .pass\n")


A20ON = "        jnc .on\n        sub edi, 100000h"
CYLIN = "        and eax, 3FFh\n        mul ebx                         ; * heads\n"


def altered(p):
    return [
        # the hold (section 4.1)
        ("the hold never answers", alter(p, "i13", "        cmp byte [cs:i13hold], 0\n        je .pass\n",
                                         "        jmp .pass\n")),
        ("an ATA number held", alter(p, "i13", "        cmp byte [cs:i13held+bx], 0\n        je .free\n", "")),
        ("the match's release ignored", alter(p, "i13", "        cmp byte [cs:i13done], 0\n        je .held\n",
                                              "        jmp .held\n")),
        ("a failed number released", alter(p, "i13", "        test cl, ch\n        jnz .held\n", "")),
        ("an ambiguous number released", alter(p, "i13", "        mov cl, [cs:i13amb]\n        or cl, [cs:i13none]\n",
                                               "        mov cl, [cs:i13none]\n")),
        ("a number matched by none released", alter(p, "i13", "        mov cl, [cs:i13amb]\n        or cl, [cs:i13none]\n",
                                                    "        mov cl, [cs:i13amb]\n")),
        ("the lost state released by the match", alter(p, "i13", "        cmp byte [cs:bh_lost], 0\n        jne .held\n", "")),
        ("the hold's answer not AAh", alter(p, "i13", "        mov ah, 0AAh\n        iret\n", "        mov ah, 80h\n        iret\n")),
        ("the hold's answer without the carry", alter(p, "i13", "        or byte [bp+6], 1               ; the caller's CF\n", "")),
        ("the loader's calls held", alter(p, "i13", SIGPASS, SIGPASS.split("\n")[0] + "\n")),
        ("any F7h call passed", alter(p, "i13", SIGPASS, "        jmp .pass\n")),
        ("the vector's calls not counted", alter(p, "i13", "        inc dword [cs:bh_v13n]\n", "")),
        # the ORIG13 entry (section 4.6)
        ("the ORIG13 entry passes to the vector's previous handler",
         alter(p, "i13", ".pass:  jmp far [cs:o13_prev]", ".pass:  jmp far [cs:old13s]")),
        ("the ORIG13 entry without the hold",
         alter(p, "i13", ".hold:  call bh_check\n        jc bh_answer\n        cmp byte [cs:bh_lost], 0\n",
               ".hold:\n        cmp byte [cs:bh_lost], 0\n")),
        ("the ORIG13 entry serves nothing", alter(p, "i13", "        jne int13s.ours\n", "        jmp .pass\n")),
        ("the ORIG13 entry's calls served in Windows",
         alter(p, "i13", "        jne int13s.ours\n", "        jne int13s.here\n")),
        ("the ORIG13 entry's calls not counted", alter(p, "i13", "        inc dword [cs:bh_o13n]\n", "")),
        ("the put-back writes over a later program's pointer of the entry's offset",
         alter(p, "i13", "        cmp dx, o13ent\n        jne .other\n        lds dx", "        lds dx")),
        ("the put-back writes over a later program's pointer of the driver's segment",
         alter(p, "i13", "        cmp ax, cx\n        jne .other\n", "")),
        ("the put-back leaves a later program's halt pointer changed",
         alter(p, "i13", ".other: mov ah, 13h                     ; DS:DX and ES:BX as the first call returned them\n"
               "        int 2Fh\n", ".other:\n")),
        ("the put-back not said left", alter(p, "i13", "        mov byte [cs:o13_left], 1\n", "")),
        ("the put-back puts back the entry, not DOS's pointer",
         alter(p, "i13", "        lds dx, [cs:o13_prev]\n", "        push cs\n        pop ds\n        mov dx, o13ent\n")),
        ("the put-back with interrupts on",
         alter(p, "i13", "        pushf\n        cli\n        pushad\n        push ds\n        push es\n        mov ah, 13h\n        push cs\n        pop ds\n        mov dx, o13ent\n        les bx, [cs:o13_boot]\n",
               "        pushf\n        pushad\n        push ds\n        push es\n        mov ah, 13h\n        push cs\n        pop ds\n        mov dx, o13ent\n        les bx, [cs:o13_boot]\n")),
        ("the put-back made twice", alter(p, "i13", "        mov byte [cs:o13_on], 0\n        mov si, e9_o13back\n",
                                          "        mov si, e9_o13back\n")),
        ("a nested call takes the outer one's mark away", alter(p, "i13", "        test bl, bl\n        jnz .nested\n", "        test bl, bl\n        jnz .ret\n")),
        ("two calls served at once", alter(p, "i13", "        test bl, bl\n        jnz .nested\n", "")),
        ("the call not marked served", alter(p, "i13", "        xchg [cs:i13busy], bl           ; step", "        mov bl, [cs:i13busy]            ; step")),
        # section 4.7
        ("INT 19h's pulse not made", alter(p, "i13", "        out 64h, al\n", "")),
        ("INT 19h's jump made in V86 mode", alter(p, "i13", "        jnz .v86\n", "")),
        ("INT 19h's jump not made", alter(p, "i13", "        jmp 0FFFFh:0\n", "")),
        ("INT 19h restarts the machine inside Windows", alter(p, "i13", "        cmp byte [cs:win_on], 0\n        jne .x\n", "")),
        ("INT 19h restarts the machine for any start", alter(p, "i13", "        cmp byte [cs:bh_rst], 0\n        je .x\n", "")),
        ("INT 19h's restart with a cold start's mark", alter(p, "i13", "        mov word [472h], 1234h\n", "")),
        ("INT 19h's pulse written over a byte not taken", alter(p, "i13", "        jz .go\n        loop .w\n        jmp short .none\n", "")),
        ("INT 19h's pulse written to a controller never ready", alter(p, "i13", "        jmp short .none\n", "")),
        ("INT 19h chained with the warm start's mark left", alter(p, "i13", ".v86:   pop word [472h] ", ".v86:   pop ax          ")),
        ("INT 19h's restart armed for the loader's disk", alter(p, "init", ".ok:    cmp byte [bh_on], 0             ; section 4.7: is it the BIOS's own USB disk DOS runs from,\n        je .q                           ; and not one the loader gave the number to?\n        cmp byte [ldr_on], 0\n        jne .q\n",
                                                         ".ok:    cmp byte [bh_on], 0\n        je .q\n")),
        ("INT 19h's restart armed for a start from a diskette", alter(p, "init", "        cmp byte [ho_bootdl], 3\n        jb .q\n", "")),
        ("INT 19h's restart armed for a disk let go", alter(p, "init", "        mov al, [i13held]               ; 80h still", "        mov al, 1                       ; 80h still")),
        ("INT 19h's restart left armed by the rollback", alter(p, "init", "        mov [bh_rst], al                ; INT 19h of a shell kept goes on as it always has\n", "")),
        # section 4.8
        ("a buffer past 1 MB not looked at with A20 off", alter(p, "i13", "        cmp edx, 100000h\n        jbe .lp\n", "        jmp .lp\n")),
        ("A20 taken as on", alter(p, "i13", A20ON, "        jmp .on\n        sub edi, 100000h")),
        ("A20 taken as off", alter(p, "i13", A20ON, "        sub edi, 100000h")),
        ("a buffer over 1 MB served with A20 off", alter(p, "i13", "        jc .far  ", "        nop  ")),
        ("a buffer past FFFF:FFFF served", alter(p, "i13", ".on:    cmp edx, 10FFF0h\n        jbe .lp", ".on:    jmp .lp")),
        ("a buffer that ends at FFFF:FFFF refused", alter(p, "i13", ".on:    cmp edx, 10FFF0h\n        jbe .lp",
                                                          ".on:    cmp edx, 10FFF0h\n        jb .lp")),
        ("the high memory area cut to low memory", alter(p, "i13", "        cmp edi, 0FFFF0h\n        jb .low", "        jmp .low")),
        ("interrupts left off after the look at A20", alter(p, "i13", "        call a20_check                  ; to its end at most; where it is off, the caller's\n        sti ",
                                                            "        call a20_check\n        nop ")),
        # section 4.4
        ("48h's fields given as not valid", alter(p, "i13", "        mov byte [bx+2], 2              ; the information flags", "        ; the information flags")),
        ("256 heads wrap to 0", alter(p, "i13", "        test ebx, ebx\n        jnz .x\n        test ecx, ecx\n        jz .x\n"
                                      "        mov bx, 256\n", "")),
        ("a sector past the track served", alter(p, "i13", "        cmp edx, ecx\n        ja .range\n", "")),
        ("a head past the heads served", alter(p, "i13", "        cmp edi, ebx\n        jae .range\n", "")),
        ("the cylinder held to 08h's, which leaves a BIOS's last one out",
         alter(p, "i13", CYLIN, CYLIN.replace("        mul ebx", "        push si\n        shl si, 2\n"
               "        cmp ax, [cs:cb+CB_BIOSGEOM+si]\n        pop si\n        jae .range\n        mul ebx"))),
        ("the cylinder one more than 08h's served, and no further",
         alter(p, "i13", CYLIN, CYLIN.replace("        mul ebx", "        push si\n        shl si, 2\n"
               "        cmp ax, [cs:cb+CB_BIOSGEOM+si]\n        pop si\n        ja .range\n        mul ebx"))),
        ("the cylinder's upper two bits lost", alter(p, "i13", CYLIN, CYLIN.replace("3FFh", "0FFh"))),
        ("the image's refusal past the end not given on", alter(p, "i13", "        mov al, ah\n        jmp .err\n.badsec:",
                                                               "        mov al, 0\n        jmp .err\n.badsec:")),
        ("the range's error not 01h", alter(p, "i13", ".range: mov al, 01h", ".range: mov al, 04h")),
        ("48h with 08h's geometry where the BIOS's is kept",
         alter(p, "i13", "        jz .p08\n        mov [bx+12], eax\n", "        jmp .p08\n        mov [bx+12], eax\n")),
        ("48h's heads not the BIOS's", alter(p, "i13", "        mov ax, [cs:i13p48h+di]\n", "        mov ax, 255\n")),
        ("48h's cylinders not the BIOS's", alter(p, "i13", "        mov eax, [cs:i13p48c+di]\n", "        mov eax, 1024\n")),
        # INIT (sections 4.1 and 4.6)
        ("the hold not on before the vector",
         alter(p, "init", "        mov byte [i13hold], 1           ; before the vector points here: no call in between\n", "")),
        ("the hold made with no BIOS disk", alter(p, "init", "        cmp byte [cb+CB_NBIOS], 0\n        je .x\n        pushad\n",
                                                  "        pushad\n")),
        ("ORIG13 not hooked", alter(p, "init", "        call bh_o13_on\n", "")),
        ("the halt pointer left the driver's",
         alter(p, "init", "        mov dx, o13ent                  ; ES:BX: the halt pointer the first call returned\n",
               "        mov dx, o13ent\n        push cs\n        pop es\n        mov bx, o13ent\n")),
        ("no ORIG13 taken where the offset is the entry's", alter(p, "init", "        cmp dx, o13ent\n        jne .got\n", "")),
        ("no ORIG13 taken where the segment is the driver's", alter(p, "init", "        cmp ax, si\n        jne .got\n", "")),
        ("an ES:BX changed with no ORIG13 left changed",
         alter(p, "init", ".es:    mov ah, 13h                     ; DS:DX this driver's, ES:BX the pointer returned\n"
               "        int 2Fh\n", ".es:\n")),
        ("the pair with interrupts on", alter(p, "init", "bh_o13_on:\n        pushf\n        cli\n", "bh_o13_on:\n        pushf\n")),
        ("the previous pointer not kept", alter(p, "init", ".got:   mov [cs:o13_prev], dx\n", ".got:\n")),
        ("the halt pointer in the driver's memory between the two calls",
         alter(p, "init", "        les bx, [old13s]\n", "        push cs\n        pop es\n        mov bx, o13ent\n")),
        ("the entry passes to 0:0 inside the pair", alter(p, "init", "        mov word [o13_prev], bh_answer\n        mov [o13_prev+2], cs\n", "")),
        ("the entry passes to the vector's previous handler inside the pair",
         alter(p, "init", "        mov word [o13_prev], bh_answer\n        mov [o13_prev+2], cs\n", "        mov [o13_prev], bx\n        mov [o13_prev+2], es\n")),
        ("a disk asked of the BIOS through the hold", alter(p, "init", "        xchg al, [i13held+bx]\n        call bd_read\n", "        mov al, [i13held+bx]\n        call bd_read\n")),
        ("the hold not back after a read", alter(p, "init", "        call bd_read\n        mov [i13held+bx], al\n", "        call bd_read\n")),
        ("every number let go while one is asked of",
         alter(p, "init", "        xchg al, [i13held+bx]\n        call bd_read\n        mov [i13held+bx], al\n",
               "        xchg al, [i13held+bx]\n        mov byte [i13hold], 0\n        call bd_read\n        mov byte [i13hold], 1\n        mov [i13held+bx], al\n")),
        ("another disk read in its place", alter(p, "init", "        mov [bd_k], bl\n", "")),
        ("another sector read in sector 0's place", alter(p, "init", "        and dword [bi_lba], 0\n        mov al, 0\n", "        mov al, 0\n")),
        ("a number of another interface asked", alter(p, "init", "        cmp byte [i13held+bx], 0\n        je .n\n", "")),
        ("a served number read through the BIOS", alter(p, "init", "        cmp byte [i13disk+bx], 0        ; served\n        jne .n\n", "")),
        ("a failed number read through the BIOS", alter(p, "init", "        bt ax, bx\n        jc .n\n", "")),
        ("an ambiguous number not asked of the BIOS", alter(p, "init", "        bt ax, bx\n        jc .ask\n", "")),
        ("an ambiguous number asked while in the map", alter(p, "init", "        xchg dl, [i13disk+bx]           ; to this driver by the vector\n", "        mov dl, [i13disk+bx]\n")),
        ("an ambiguous number lost taken from the map", alter(p, "init", ".gone:  mov [i13disk+bx], dl\n", ".gone:\n")),
        ("an ambiguous number the BIOS reads still marked", alter(p, "init", "        and [i13amb], al\n", "")),
        ("an ambiguous number never read left in the map", alter(p, "init", ".free:  mov byte [i13disk+bx], 0\n", ".free:\n")),
        ("a number never read held", alter(p, "init", ".ask:   bt [bh_rd], bx\n        jnc .free\n", ".ask:\n")),
        ("a number the BIOS reads held", alter(p, "init", ".free:  mov byte [i13disk+bx], 0\n        mov byte [i13held+bx], 0\n", ".free:  mov byte [i13disk+bx], 0\n")),
        ("a number the BIOS reads no more let go", alter(p, "init", "        call bh_reads\n        jc .gone\n", "        call bh_reads\n")),
        ("a number lost not marked", alter(p, "init", "        or [i13none], al\n", "")),
        ("INIT failed though DOS started from a diskette",
         alter(p, "init", ".end:   cmp byte [ho_bootdl], 3         ; as section 4.12's guard has it (record 0002)\n        jb .ok\n", ".end:\n")),
        ("another number's failure taken for 80h's", alter(p, "init", "        test byte [i13none], 1 ", "        test byte [i13none], 0FFh ")),
        ("a match owed not waited for", alter(p, "init", "        cmp byte [bh_more], 0\n        jne .bad\n", "        jmp .bad\n")),
        ("80h lost and its match never made passed", alter(p, "init", "        cmp byte [i13done], 0\n        jne .again\n", "        cmp byte [i13done], 0\n        jne .again\n        jmp .ok\n")),
        ("a failed match passed", alter(p, "init", "        call print\n        stc\n        ret\n.ok:    cmp",
                                        "        call print\n        clc\n        ret\n.ok:    cmp")),
        ("a match's failure kept quiet",
         alter(p, "init", ".bad:   mov byte [quiet], 0             ; the image's log names each disk and why\n", ".bad:\n")),
        ("the image's disks served after the stop", alter(p, "init", "        mov [i13disk], eax\n        mov [i13disk+4], eax\n", "")),
        ("the hold removed though the BIOS does not read 80h",
         alter(p, "init", "        call bh_reads\n        jnc .back\n        jmp short .lost\n", "        jmp short .back\n")),
        ("loaded high, the hold removed without the hand-back's proof",
         alter(p, "init", ".high:  cmp dword [shut_ret_v], 0\n        jne .lost\n", ".high:\n")),
        ("loaded high, the BIOS asked with no buffer it can fill",
         alter(p, "init", "        cmp word [bd_seg], 0\n        jne .high\n", "")),
        ("kept for a disk DOS does not run from", alter(p, "init", "        cmp byte [ho_bootdl], 3\n        jb .back\n", "")),
        ("kept for an 80h never held", alter(p, "init", "        jb .back\n        cmp byte [i13held], 0\n        je .back\n", "        jb .back\n")),
        ("the other numbers held for good though the BIOS reads them",
         alter(p, "init", "        jc .on\n        mov byte [i13held+bx], 0\n", "        jc .on\n")),
        ("the hold removed while the loader is stopped", alter(p, "init", "        cmp byte [ldr_on], 0\n        jne .lost\n", "")),
        ("the loader's success not taken", alter(p, "init", "        cmp byte [ldr_on], 1\n        je .back\n", "")),
        ("the lost state not set", alter(p, "init", ".lost:  mov byte [bh_lost], 1\n", ".lost:\n")),
        ("not kept resident", alter(p, "init", ".stay:  mov byte [bh_stay], 1\n", ".stay:\n")),
        ("the hold kept where a later program hooked", alter(p, "init", ".pass:  mov byte [i13hold], 0\n", ".pass:\n")),
        ("the vector written over a later program's",
         alter(p, "init", "        cmp eax, [es:13h*4]\n        jne .left\n", "")),
        ("the vector's offset alone compared",
         alter(p, "init", "        cmp eax, [es:13h*4]\n        jne .left\n", "        cmp ax, [es:13h*4]\n        jne .left\n")),
        ("the vector's segment alone compared",
         alter(p, "init", "        cmp eax, [es:13h*4]\n        jne .left\n", "        ror eax, 16\n        cmp ax, [es:13h*4+2]\n        jne .left\n")),
        ("the vector put back where ORIG13 is a later program's",
         alter(p, "init", "        cmp byte [o13_left], 0\n        jne .left\n", "")),
        ("the handed-back line not printed", alter(p, "init", "        mov dx, msg_bhback\n        call print\n", "")),
        ("units given where kept for the hold", alter(p, "init", "        mov byte [cb+CB_NUNITS], 0\n", "")),
        ("drives and ports told of where kept", alter(p, "init", "        mov byte [quiet], 1             ; what is wrong is on the screen; no drives or ports to tell of\n", "")),
        ("INT 19h not hooked where kept", alter(p, "init", "        call rdcu_rst_hook\n", "")),
    ]


class First(Exception):
    pass


class PortCPU(rm386.CPU):
    """IN and OUT of a fixed port, a byte: a case's own (port_in, port_out)"""
    port_in = port_out = None

    def exec(self, op, width, rep):
        if op == 0xE4:
            self.put(AX, 8, self.port_in(self.f8(), 8))
        elif op == 0xE6:
            self.port_out(self.f8(), self.get(AX, 8), 8)
        else:
            super().exec(op, width, rep)


class Machine:
    """One run: the code, its vectors, DOS's pointers and what was asked."""

    def __init__(self, binary, off):
        c = PortCPU()
        c.limit = 400000
        self.c = c
        self.off = off
        self.b = BASE * 16
        c.mem[self.b:self.b + len(binary)] = binary
        self.text = []
        self.reqs = []
        self.size = None                # the disk's sectors, where a case holds the image to them
        self.masked = 0                 # the requests made with interrupts off
        self.bufs = []                  # each request's high sector number, its buffer and the bytes past whole sectors
        self.over = None                # the last of them
        self.past = 0                   # the requests refused past them
        self.reads = []
        self.open = []              # then: the hold, and the numbers it holds
        self.inmap = []             # the map's entry of each disk as the BIOS is asked of it
        self.marked = []            # i13busy while each request runs
        self.biosreads = set(range(8))
        self.mores = 0
        self.late = None
        self.x2f = []
        self.orig13 = True          # DOS has the pointer
        self.dosptr = DOS13
        self.halt = DOSHALT
        self.vec(0x13, BIOS13)
        c.ints[0xF1] = self.hprint
        c.ints[0xF3] = self.hread
        c.ints[0xF4] = self.hmore
        c.ints[0x21] = self.h21
        c.ints[0x2F] = self.h2f
        c.calls[(BASE, off["rdcu_req_run"])] = self.hreq
        c.s = [0x5555, BASE, SSEG, BASE, 0, 0]

    def vec(self, n, sv):
        struct.pack_into("<HH", self.c.mem, n * 4, sv[1], sv[0])

    def getvec(self, n):
        o, s = struct.unpack_from("<HH", self.c.mem, n * 4)
        return (s, o)

    def a(self, n, k):
        return self.b + self.off[n] + k

    def w8(self, n, v, k=0):
        self.c.mem[self.a(n, k)] = v & 0xFF

    def r8(self, n, k=0):
        return self.c.mem[self.a(n, k)]

    def w16(self, n, v, k=0):
        struct.pack_into("<H", self.c.mem, self.a(n, k), v & 0xFFFF)

    def w32(self, n, v, k=0):
        struct.pack_into("<I", self.c.mem, self.a(n, k), v & 0xFFFFFFFF)

    def r32(self, n, k=0):
        return struct.unpack_from("<I", self.c.mem, self.a(n, k))[0]

    def far(self, n):
        o, s = struct.unpack_from("<HH", self.c.mem, self.a(n, 0))
        return (s, o)

    def hprint(self, c):
        a = c.s[DS] * 16 + c.get(DX, 16)
        self.text.append(bytes(c.mem[a:c.mem.index(0x24, a)]).decode("ascii"))

    def hread(self, c):
        """bd_read: what it was asked for, and whether the BIOS still reads the disk"""
        k = self.r8("bd_k")
        self.reads.append((k, self.r32("bi_lba"), self.r8("i13held", k)))
        self.open.append((self.r8("i13hold"), sum(1 << j for j in range(8) if self.r8("i13held", j))))
        self.inmap.append(self.r8("i13disk", self.r8("bd_k")))
        self.w16("bi_ok", 1 if self.r8("bd_k") in self.biosreads else 0)

    def hmore(self, c):
        """the boot loop's 60 s more: the image's match as a case has it then"""
        self.mores += 1
        if self.late:
            self.late()

    def h21(self, c):
        ah, al = c.get(AX, 16) >> 8, c.get(AX, 8)
        if ah == 0x35:
            s, o = self.getvec(al)
            c.s[ES] = s
            c.put(BX, 16, o)
        elif ah == 0x25:
            self.vec(al, (c.s[DS], c.get(DX, 16)))
        else:
            raise rm386.Stop("INT 21h %04X" % c.get(AX, 16))

    def h2f(self, c):
        if c.get(AX, 16) >> 8 != 0x13:
            raise rm386.Stop("INT 2Fh %04X" % c.get(AX, 16))
        new = ((c.s[DS], c.get(DX, 16)), (c.s[ES], c.get(BX, 16)))
        self.x2f.append((new, c.iflag))
        if not self.orig13:
            return
        old = (self.dosptr, self.halt)
        self.dosptr, self.halt = new
        c.s[DS], c.s[ES] = old[0][0], old[1][0]
        c.put(DX, 16, old[0][1])
        c.put(BX, 16, old[1][1])

    def hreq(self, c):
        lin = struct.unpack_from("<I", c.mem, self.a("req_i13", 4))[0]
        disk, lba = struct.unpack_from("<II", c.mem, lin + 4)
        buflen = struct.unpack_from("<I", c.mem, lin + 16)[0]
        self.marked.append(self.r8("i13busy"))
        high, _, _, off, seg = struct.unpack_from("<IIIHH", c.mem, lin + 12)
        self.bufs.append((high, seg * 16 + off, buflen % 512))
        self.masked += 1 - c.iflag
        if self.size is not None and lba + buflen // 512 > self.size:
            self.past += 1
            self.over = (disk, lba, buflen // 512)
            struct.pack_into("<H", c.mem, lin + 2, 4)
            struct.pack_into("<I", c.mem, lin + 20, 0)
            return
        self.reqs.append((disk, lba, buflen // 512))
        struct.pack_into("<H", c.mem, lin + 2, 0)
        struct.pack_into("<I", c.mem, lin + 20, buflen)

    def run(self, at):
        c = self.c
        c.stops = {(BASE, self.off["stop"]): "stop", (BASE, self.off["block"]): "block",
                   LATER: "later", BIOS13: "bios", DOS13: "dos", (0xFFFF, 0): "reset"}
        c.ip = at
        try:
            c.run()
        except rm386.Stop as e:
            return e.why
        except (rm386.Unsupported, rm386.Halt, IndexError, ValueError, KeyError) as e:
            return "error %r" % e
        return "ran out"

    def int13(self, entry, ax, dx, cx=0, bx=0, ebx_hi=0, es=BUFSEG, ds=0x4000, si=0, flags=0x0202):
        """an INT 13h call by an entry: where it went, and the caller's AX, CF and SP"""
        c = self.c
        c.put(SP, 16, 0x0800)
        c.put(AX, 32, ax)
        c.put(DX, 32, dx)
        c.put(CX, 32, cx)
        c.put(BX, 32, bx | (ebx_hi << 16))
        c.put(SI, 32, si)
        c.s[ES] = es
        c.s[DS] = ds
        c.iflag = flags >> 9 & 1        # the ORIG13 entry comes by PUSHF and a far call: IF as the caller had it
        c.cf = flags & 1
        c.push(flags, 16)
        c.push(BASE, 16)
        c.push(self.off["stop"], 16)
        c.s[CS] = BASE
        why = self.run(self.off[entry])
        return why, c.get(AX, 16), c.cf, c.get(SP, 16)

    def call(self, name):
        c = self.c
        c.put(SP, 16, 0x0800)
        c.s[DS] = c.s[ES] = BASE
        c.s[CS] = BASE
        c.iflag = 1
        c.push(self.off["stop"], 16)
        return self.run(self.off[name])


class Suite:
    def __init__(self, binary, first=False):
        self.binary = binary
        self.first = first
        self.off = {n: binary[2 * i] | binary[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        self.checks = 0
        self.fails = []

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def m(self, nbios=3, held=(1, 0, 1), geom=(1024, 16, 63), prev=True):
        m = Machine(self.binary, self.off)
        m.w8("cb", nbios, 5)
        for k, h in enumerate(held):
            m.w8("i13held", h, k)
        for k in range(8):
            m.w16("cb", geom[0], 52 + 4 * k)
            m.w8("cb", geom[1], 52 + 4 * k + 2)
            m.w8("cb", geom[2], 52 + 4 * k + 3)
            m.w32("i13secs", geom[0] * geom[1] * geom[2], 4 * k)
        m.w32("old13s", BIOS13[1] | BIOS13[0] << 16)
        if prev:
            m.w32("o13_prev", DOS13[1] | DOS13[0] << 16)
        return m

    # ---- the hold and the service (sections 4.1, 4.2 and 4.6)
    def t_hold(self):
        for entry, past in (("int13s", "bios"), ("o13ent", "dos")):
            m = self.m()
            m.w8("i13hold", 1)
            m.w8("i13disk", 1, 0)                         # matched by the image while the boot loop runs
            for dl, want in ((0x80, "aa"), (0x81, past), (0x82, "aa"), (0x83, past), (0x00, past), (0x88, past)):
                why, ax, cf, sp = m.int13(entry, 0x0201, dl)
                if want == "aa":
                    self.chk(why == "stop" and ax == 0xAA01 and cf == 1 and sp == 0x0800,
                             "%s: the hold, %02Xh: %r %04X %d" % (entry, dl, why, ax, cf))
                else:
                    self.chk(why == past, "%s: the hold, %02Xh passed: %r" % (entry, dl, why))
            self.chk(m.reqs == [], "%s: the hold served a call" % entry)
            why, ax, cf, sp = m.int13(entry, 0xF700, 0x80, bx=SIG & 0xFFFF, ebx_hi=SIG >> 16)
            self.chk(why == past, "%s: the loader's call passed: %r" % (entry, why))
            why, ax, cf, sp = m.int13(entry, 0xF700, 0x80, bx=0x1234)
            self.chk(why == "stop" and ax >> 8 == 0xAA and cf == 1,
                     "%s: an F7h call without the loader's signature held" % entry)
            mine, other = ("bh_v13n", "bh_o13n") if entry == "int13s" else ("bh_o13n", "bh_v13n")
            self.chk(m.r32(mine) == 8 and m.r32(other) == 0, "%s: the calls counted %d %d" % (entry, m.r32(mine), m.r32(other)))
            # the match made: the matched number served, the unmatched one passed
            m.w8("i13done", 1)
            # record 0010, section 21: while Windows' VxD has published its entry, it answers
            m.w32("ho_result", m.off["v86_callee"] | BASE << 16)
            m.w32("ho_active", 1)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x80, cx=0x0001)
            self.chk(why == "stop" and sp == 0x0800 and m.r8("v86_kind") == 1 and m.reqs == [],
                     "%s: a matched disk's call forwarded in Windows: %r %r" % (entry, why, m.reqs))
            m.w32("ho_result", 0)
            m.w32("ho_active", 0)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x80, cx=0x0001)
            self.chk(why == "stop" and cf == 0 and ax == 0x0001 and m.reqs == [(0, 0, 1)],
                     "%s: matched, served: %r %04X %r" % (entry, why, ax, m.reqs))
            self.chk(m.marked == [1] and m.r8("i13busy") == 0, "%s: marked as served while it runs, and not after" % entry)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x82, cx=0x0001)
            self.chk(why == past, "%s: unmatched and not failed: passed %r" % (entry, why))
            for field, k in (("i13amb", 0), ("i13none", 2)):
                m.w8(field, 1 << k)
                why, ax, cf, sp = m.int13(entry, 0x0201, 0x80 + k, cx=0x0001)
                self.chk(why == "stop" and ax >> 8 == 0xAA and cf == 1, "%s: %s, %02Xh held" % (entry, field, 0x80 + k))
                why, ax, cf, sp = m.int13(entry, 0x0201, 0x82 - k, cx=0x0001)
                self.chk(why != "stop" or cf == 0, "%s: %s, another number not held" % (entry, field))
                m.w8(field, 0)
            m.w8("bh_lost", 1)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x80, cx=0x0001)
            self.chk(why == "stop" and ax >> 8 == 0xAA and cf == 1, "%s: lost: held for good" % entry)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x81, cx=0x0001)
            self.chk(why == past, "%s: lost: an ATA number passed" % entry)
            # no hold: as before the record
            m = self.m()
            m.w8("i13disk", 1, 0)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x80, cx=0x0001)
            self.chk(why == "stop" and cf == 0 and len(m.reqs) == 1, "%s: no hold, served" % entry)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x82, cx=0x0001)
            self.chk(why == past, "%s: no hold, unmatched passed" % entry)
            for fl in (0x0202, 0x0002, 0x0203):     # the caller's IF and CF: IF as it came, CF the answer's
                why, ax, cf, sp = m.int13(entry, 0x0201, 0x80, cx=0x0001, flags=fl)
                self.chk(why == "stop" and cf == 0 and m.c.iflag == (fl >> 9 & 1) and m.r8("i13busy") == 0,
                         "%s: the caller's flags %04X: CF %d IF %d" % (entry, fl, cf, m.c.iflag))
            m.reqs = m.reqs[:1]
            m.w8("i13busy", 1)
            why, ax, cf, sp = m.int13(entry, 0x0201, 0x80, cx=0x0001)
            self.chk(m.r8("i13busy") == 1, "%s: a nested call leaves the outer one's mark" % entry)
            self.chk(why == "stop" and ax >> 8 == 0xAA and cf == 1 and len(m.reqs) == 1,
                     "%s: a call while one is served: AAh, not served twice" % entry)

    # ---- section 4.4
    def t_chs(self):
        # 08h's cylinders, the heads, the sectors per track, the disk's size. A BIOS leaves its
        # last cylinder out of 08h (the first four) or names them all; the disk goes on past
        # them, in a cylinder that is not whole, or past what CHS can name
        for cyl, heads, spt, size in ((129, 16, 63, 131072), (129, 16, 63, 130 * 1008), (129, 16, 63, 130 * 1008 + 1),
                                      (1022, 255, 63, 1023 * 16065 + 77), (130, 16, 63, 131072), (64, 64, 32, 131072),
                                      (980, 16, 17, 980 * 272), (1024, 256, 63, 1024 * 16128), (1023, 255, 63, 1 << 25),
                                      (1024, 255, 63, 300000000), (1023, 255, 63, (1 << 32) - 1)):
            m = self.m(geom=(cyl, heads & 0xFF, spt))
            m.w8("i13disk", 1, 0)
            m.w32("i13secs", size)
            m.size = size
            name = "%d/%d/%d, %d sectors" % (cyl, heads, spt, size)
            # the last sector CHS reaches on this disk, and what the disk still has after it
            top = min(size, 1024 * heads * spt) - 1
            track = top // spt * spt
            cases = [(0, 1), ((300 * heads + 3) * spt + 4 if size > 400 * heads * spt else 5, 17), (heads * spt - 1, 1),
                     (cyl * heads * spt - 1, 1), (top, 1), (top - 1, 2), (track, top - track + 1), (top - 129, 130)]
            if (cyl + 1) * heads * spt <= top + 1:      # the cylinder 08h leaves out, whole
                cases += [(cyl * heads * spt, 1), (cyl * heads * spt - 1, 2), ((cyl + 1) * heads * spt - 1, 1)]
            for fn in (0x0200, 0x0300):
                def chs(lba, n, h=None, s=None):
                    c_ = lba // (heads * spt)
                    h = lba // spt % heads if h is None else h
                    s = lba % spt + 1 if s is None else s
                    cx = ((c_ & 0xFF) << 8) | ((c_ >> 2) & 0xC0) | s
                    for r in (BP, DI):
                        m.c.put(r, 32, 0xC0DE0000 | r * 0x1111)
                    got = m.int13("int13s", 0xA5A50000 | fn | n, 0x5A5A0000 | (h << 8) | 0x80, cx=0x3C3C0000 | cx, bx=0x1230,
                                  ebx_hi=0xE7E7, si=0x81810000 | 0x4567)
                    self.chk([m.c.get(r, 32) for r in (CX, DX, BX, SI, BP, DI)] + [m.c.get(AX, 32) >> 16, m.c.s[ES], m.c.s[DS], got[3]] ==
                             [0x3C3C0000 | cx, 0x5A5A0000 | (h << 8) | 0x80, 0xE7E71230, 0x81814567, 0xC0DE0000 | BP * 0x1111,
                              0xC0DE0000 | DI * 0x1111, 0xA5A5, BUFSEG, 0x4000, 0x0800],
                             "%s: %04X, %d at %d: a register lost" % (name, fn, n, lba))
                    return got
                for lba, n in cases:
                    k, j = len(m.reqs), len(m.bufs)
                    why, ax, cf, sp = chs(lba, n)
                    got = m.reqs[k:]
                    self.chk(m.bufs[j:] == [(0, BUFSEG * 16 + 0x1230 + 512 * (x[1] - lba), 0) for x in got],
                             "%s: %04X, %d at %d: the buffers %r" % (name, fn, n, lba, m.bufs[j:]))
                    w = 0x80000000 if fn == 0x0300 else 0
                    self.chk(why == "stop" and cf == 0 and ax == n and sum(x[2] for x in got) == n and
                             got[0][:2] == (w, lba) and all(x[0] == w for x in got) and
                             all(got[i][1] + got[i][2] == got[i + 1][1] for i in range(len(got) - 1)),
                             "%s: %04X, %d at %d: %r %04X %r" % (name, fn, n, lba, why, ax, got))
                if top == size - 1 and size < 1024 * heads * spt:
                    # one sector past the end, a transfer over it, and the next track's: 04h, nothing moved
                    for lba, n in ((size, 1), (size - 1, 2), (size + spt, 1)):
                        if lba >= 1024 * heads * spt:
                            continue
                        k, before = len(m.reqs), m.past
                        why, ax, cf, sp = chs(lba, n)
                        self.chk(why == "stop" and cf == 1 and ax == 0x0400 and m.reqs[k:] == [] and m.past == before + 1 and
                                 m.over == (0x80000000 if fn == 0x0300 else 0, lba, n),
                                 "%s: %04X, %d at %d refused 04h: %r %04X %r" % (name, fn, n, lba, why, ax, m.reqs[k:]))
                    k, before = len(m.reqs), m.past
                    why, ax, cf, sp = chs(size, 0)
                    self.chk(why == "stop" and cf == 0 and ax == 0 and m.reqs[k:] == [] and m.past == before,
                             "%s: no sector, past the end: nothing asked: %r %04X" % (name, why, ax))
                    # more than one request: the first moved and counted, the one over the end refused whole
                    k, before = len(m.reqs), m.past
                    why, ax, cf, sp = chs(size - 129, 130)
                    self.chk(why == "stop" and cf == 1 and ax == 0x047F and m.past == before + 1 and
                             m.over == (0x80000000 if fn == 0x0300 else 0, size - 2, 3) and
                             m.reqs[k:] == [(0x80000000 if fn == 0x0300 else 0, size - 129, 127)],
                             "%s: %04X, 130 at %d, one past the end: 04h, 127 moved: %r %04X %r" %
                             (name, fn, size - 129, why, ax, m.reqs[k:]))
                k, before = len(m.reqs), m.past
                if spt < 63:
                    why, ax, cf, sp = chs(0, 1, s=spt + 1)
                    self.chk(why == "stop" and cf == 1 and ax >> 8 == 0x01, "%s: a sector past the track: %r %04X" % (name, why, ax))
                if heads < 256:
                    why, ax, cf, sp = chs(0, 1, h=heads)
                    self.chk(why == "stop" and cf == 1 and ax >> 8 == 0x01, "%s: a head past the heads: %r %04X" % (name, why, ax))
                why, ax, cf, sp = chs(0, 1, s=0)
                self.chk(why == "stop" and cf == 1 and ax >> 8 == 0x04, "%s: sector 0: 04h, as before" % name)
                why, ax, cf, sp = chs(0, 0)
                self.chk(why == "stop" and cf == 0 and ax == 0, "%s: no sector: %r %04X" % (name, why, ax))
                self.chk(len(m.reqs) == k and m.past == before, "%s: a call refused by its geometry reached the disk" % name)
            # 08h goes on as the BIOS's; 15h and 48h give the disk's own size
            why, ax, cf, sp = m.int13("int13s", 0x0800, 0x80)
            cx, dx = m.c.get(CX, 16), m.c.get(DX, 16)
            self.chk(cf == 0 and (cx >> 8 | (cx & 0xC0) << 2, cx & 0x3F, dx >> 8) == (cyl - 1, spt, heads - 1),
                     "%s: 08h the BIOS's: %04X %04X" % (name, cx, dx))
            why, ax, cf, sp = m.int13("int13s", 0x1500, 0x80)
            self.chk(cf == 0 and ax >> 8 == 3 and m.c.get(CX, 16) << 16 | m.c.get(DX, 16) == size, "%s: 15h's size" % name)
            struct.pack_into("<HH", m.c.mem, 0x40100, 30, 0xFFFF)
            why, ax, cf, sp = m.int13("int13s", 0x4800, 0x80, si=0x100)
            self.chk(cf == 0 and struct.unpack_from("<Q", m.c.mem, 0x40110)[0] == size, "%s: 48h's size" % name)
        # 48h: the BIOS's own fields, or 08h's with the heads in a word
        for kept in (True, False):
            m = self.m(geom=(1024, 0, 63))
            m.w8("i13disk", 1, 0)
            m.w32("i13secs", 1024 * 256 * 63)
            if kept:
                m.w32("i13p48c", 16383)
                m.w16("i13p48h", 16)
                m.w16("i13p48s", 63)
            buf = 0x4000 * 16 + 0x100
            struct.pack_into("<HH", m.c.mem, buf, 30, 0xFFFF)
            why, ax, cf, sp = m.int13("int13s", 0x4800, 0x80, si=0x100)
            got = struct.unpack_from("<HHIIII", m.c.mem, buf)
            want = (26, 2, 16383, 16, 63) if kept else (26, 0, 1024, 256, 63)
            self.chk(why == "stop" and cf == 0 and got[:5] == want and got[5] == 1024 * 256 * 63,
                     "48h, the BIOS's fields %s: %r" % ("kept" if kept else "not given", got))

    # ---- section 4.8
    def t_buffer(self):
        for entry in ("int13s", "o13ent"):
            for on in (1, 0):
                # the segment, the offset, the sectors, the linear address with A20 on, and off
                for seg, off, n, lin, wrapped in ((0xFFFF, 0x0010, 1, 0x100000, 0), (0xFFFF, 0x0210, 1, 0x100200, 0x200),
                                                  (0xF800, 0x8000, 1, 0x100000, 0), (0xFFFF, 0, 1, 0xFFFF0, None),
                                                  (0xFFE0, 0, 1, 0xFFE00, 0xFFE00), (0xFFE0, 1, 1, 0xFFE01, None),
                                                  (0xFFE0, 0, 2, 0xFFE00, None), (0xF020, 0, 130, 0xF0200, None),
                                                  (0xF040, 0, 100, 0xF0400, 0xF0400),
                                                  (0xFFFF, 0xFE00, 1, 0x10FDF0, 0xFDF0), (0xFFFF, 0xFE01, 1, None, 0xFDF1),
                                                  (0xFFFF, 0x0010, 127, 0x100000, 0), (0xFFFF, 0x0010, 128, None, 0),
                                                  (0x9000, 0xFFFF, 200, 0x9FFFF, 0x9FFFF)):
                    at = lin if on else wrapped
                    for ax in (0x0200, 0x0300, 0x4200, 0x4300):
                        m = self.m(geom=(1024, 256 & 0xFF, 63))
                        m.w8("i13disk", 1, 0)
                        m.w8("a20_off", 1 - on)
                        if ax >= 0x4200:
                            struct.pack_into("<BBHHHQ", m.c.mem, 0x40100, 16, 0, n, off, seg, 63)
                            why, got, cf, sp = m.int13(entry, ax, 0x80, si=0x100)
                            cnt = struct.unpack_from("<H", m.c.mem, 0x40102)[0]
                        else:
                            why, got, cf, sp = m.int13(entry, ax | n, 0x180, cx=1, bx=off, es=seg)
                            cnt = got & 0xFF
                        name = "%s %04X, A20 %d, %04X:%04X, %d" % (entry, ax, on, seg, off, n)
                        self.chk(why == "stop" and sp == 0x0800 and m.masked == 0 and m.r8("i13busy") == 0,
                                 "%s: %r, %d with interrupts off" % (name, why, m.masked))
                        if at is None:
                            self.chk(cf == 1 and got >> 8 == 9 and cnt == 0 and m.reqs == [], "%s: refused 09h: %04X %r" % (name, got, m.reqs))
                            continue
                        lba = 63
                        want = [(0x80000000 if ax & 0x100 else 0, 63 + i, min(127, n - i)) for i in range(0, n, 127)]
                        self.chk(cf == 0 and cnt == n and m.reqs == want and
                                 [b[1] for b in m.bufs] == [at + 512 * (x[1] - lba) for x in want],
                                 "%s: %04X %r at %r" % (name, got, m.reqs, ["%X" % b[1] for b in m.bufs]))

    # ---- INIT (sections 4.1 and 4.6)
    def t_init(self):
        hooked = (BASE, self.off["int13s"])
        own = (BASE, self.off["o13ent"])
        m = self.m(nbios=0)
        self.chk(m.call("bh_hold_on") == "stop" and m.getvec(0x13) == BIOS13 and m.r8("i13hold") == 0 and m.x2f == [],
                 "no BIOS disk: no hold")
        m = self.m(prev=False)
        why = m.call("bh_hold_on")
        self.chk(why == "stop" and m.getvec(0x13) == hooked and m.far("old13s") == BIOS13 and m.r8("i13hold") == 1 and
                 m.r8("bh_on") == 1, "the hold on the vector: %r" % why)
        self.chk(len(m.x2f) == 2 and m.x2f[0][0] == (own, BIOS13) and m.x2f[1][0] == (own, DOSHALT) and
                 all(i == 0 for _, i in m.x2f), "the pair of calls, interrupts off: %r" % m.x2f)
        self.chk(m.dosptr == own and m.halt == DOSHALT and m.far("o13_prev") == DOS13 and m.far("o13_boot") == DOSHALT and
                 m.r8("o13_on") == 1, "ORIG13 the entry, the halt pointer as found")
        self.chk(m.c.iflag == 1, "the flags put back after the pair")
        # a program on INT 2Fh that calls the BIOS's disks inside the first call: answered, not passed to 0:0 nor to a handler that calls by the pointer
        m = self.m(prev=False)
        inner = []

        def nested(c, m=m):
            if len(m.x2f) == 0:
                inner.append(m.far("o13_prev"))
            m.h2f(c)
        m.c.ints[0x2F] = nested
        m.call("bh_hold_on")
        self.chk(inner == [(BASE, self.off["bh_answer"])] and m.far("o13_prev") == DOS13,
                 "inside the pair the entry answers, never the vector's handler: %r" % inner)
        # what that answer is to a call the hold would pass, a diskette's
        m = self.m(prev=False)
        m.w32("o13_prev", self.off["bh_answer"] | BASE << 16)
        why, ax, cf, sp = m.int13("o13ent", 0x0201, 0x00)
        self.chk(why == "stop" and ax == 0xAA01 and cf == 1 and sp == 0x0800, "inside the pair: AAh: %r %04X %d" % (why, ax, cf))
        # no ORIG13: one call, nothing kept
        m = self.m(prev=False)
        m.orig13 = False
        m.call("bh_hold_on")
        self.chk(len(m.x2f) == 1 and m.r8("o13_on") == 0 and m.getvec(0x13) == hooked, "no ORIG13: the vector alone")
        m.x2f.clear()
        m.call("bh_fail")
        self.chk(m.x2f == [] and m.getvec(0x13) == BIOS13, "no ORIG13: the rollback asks nothing of it")
        # DS:DX kept but ES:BX changed: no ORIG13, the halt pointer put back
        m = self.m(prev=False)

        def odd(c, m=m):
            new = (c.s[ES], c.get(BX, 16))
            m.x2f.append((((c.s[DS], c.get(DX, 16)), new), c.iflag))
            old = m.halt
            m.halt = new
            c.s[ES] = old[0]
            c.put(BX, 16, old[1])
        m.c.ints[0x2F] = odd
        m.call("bh_hold_on")
        self.chk(len(m.x2f) == 2 and m.halt == DOSHALT and m.r8("o13_on") == 0, "an ES:BX changed alone: put back")
        # the match
        for reads in (True, False):
            m = self.m(prev=False)
            m.w8("i13hold", 1)
            m.biosreads = {5} if reads else set()
            m.c.put(BX, 32, 5)
            m.c.put(AX, 32, 0x12345678)
            for k in range(8):
                m.w8("i13held", 1, k)
            why = m.call("bh_reads")
            self.chk(m.open == [(1, 0xDF)] and all(m.r8("i13held", k) == 1 for k in range(8)),
                     "a disk asked of the BIOS: every other number held meanwhile: %r" % m.open)
            self.chk(why == "stop" and m.c.cf == (0 if reads else 1) and m.reads == [(5, 0, 0)] and m.r8("i13hold") == 1 and
                     m.c.get(AX, 32) == 0x12345678 and m.c.get(BX, 32) == 5 and m.c.get(SP, 16) == 0x0800,
                     "a disk asked of the BIOS, %s: past the hold, which is back after: %r %r" % (reads, why, m.reads))

        def match(**kw):
            m = self.m(prev=False, nbios=4)
            m.w8("bh_on", kw.get("on", 1))
            m.w8("i13hold", 1)
            m.w8("i13done", kw.get("done", 1))
            m.w8("i13amb", kw.get("amb", 0))
            m.w8("i13none", kw.get("none", 0))
            for k in range(4):
                m.w8("i13disk", kw.get("served", (0, 0, 0, 0))[k], k)
                m.w8("i13held", kw.get("held", (1, 0, 1, 1))[k], k)
            m.w8("ho_bootdl", kw.get("dl", 3))
            m.w16("bh_rd", kw.get("rd", 15))
            m.w8("ldr_on", kw.get("ldr", 0))
            m.biosreads = set(kw.get("reads", (0, 1, 2, 3)))
            if "late" in kw:
                def late(m=m, w=kw["late"]):
                    m.w8("i13done", w[0])
                    m.w8("i13disk", w[1], 0)
                    m.w8("i13none", w[2])
                m.late = late
            return m, m.call("bh_match")
        # what, CF, the disks asked, held after, none after, times waited, the case
        for what, cf, asked, held, none, more, kw in (
                ("80h served, the others the BIOS's", 0, [2, 3], (1, 0, 0, 0), 0, 0, dict(served=(1, 0, 0, 0))),
                ("an ATA 80h with no path, a stick lost", 0, [0, 2, 3], (0, 0, 1, 0), 4, 0, dict(reads=(0, 3))),
                ("80h lost, not matched", 1, [0, 2, 3], (1, 0, 0, 0), 1, 0, dict(reads=(2, 3))),
                ("80h lost, DOS started from a diskette", 0, [0, 2, 3], (1, 0, 0, 0), 1, 0, dict(reads=(2, 3), dl=1)),
                ("80h ambiguous, lost", 1, [0, 2, 3], (1, 0, 0, 0), 1, 0, dict(amb=1, served=(1, 0, 0, 0), reads=(2, 3))),
                ("80h ambiguous, the BIOS's", 0, [0, 2, 3], (0, 0, 0, 0), 0, 0, dict(amb=1, served=(1, 0, 0, 0))),
                ("82h ambiguous, never read", 0, [0, 3], (0, 0, 0, 0), 0, 0, dict(amb=4, served=(0, 0, 3, 0), rd=11)),
                ("80h ambiguous, lost by its path", 1, [2, 3], (1, 0, 0, 0), 1, 0, dict(amb=1, none=1, served=(1, 0, 0, 0))),
                ("80h a USB disk by its path, unmatched", 1, [2, 3], (1, 0, 0, 0), 1, 0, dict(none=1)),
                ("80h ambiguous, DOS started from D:", 1, [0, 2, 3], (1, 0, 0, 0), 1, 0, dict(amb=1, dl=4, reads=(2, 3))),
                ("80h ambiguous, the boot drive not known", 0, [0, 2, 3], (1, 0, 0, 0), 1, 0, dict(amb=1, dl=0, reads=(2, 3))),
                ("81h and 82h failed by the match", 0, [1, 3], (0, 1, 1, 0), 6, 0, dict(amb=2, none=4, held=(0, 1, 1, 1), reads=(3,))),
                ("a number never read let go", 0, [2, 3], (0, 0, 0, 0), 0, 0, dict(rd=14, reads=(1, 2, 3))),
                ("no match made (/NOMSC), all the BIOS's", 0, [0, 2, 3], (0, 0, 0, 0), 0, 0, dict(done=0)),
                ("the match owed, 80h lost, then served", 0, [0, 2, 3], (1, 0, 0, 0), 0, 1,
                 dict(done=0, reads=(2, 3), late=(1, 1, 0))),
                ("the match owed, 80h lost, then unmatched", 1, [0, 2, 3], (1, 0, 0, 0), 1, 1,
                 dict(done=0, reads=(2, 3), late=(1, 0, 1))),
                ("the match owed, 80h lost, never made", 1, [0, 2, 3], (1, 0, 0, 0), 1, 1, dict(done=0, reads=(2, 3))),
                ("the match owed, a stick lost, 80h the BIOS's", 0, [0, 2, 3], (0, 0, 1, 0), 4, 0, dict(done=0, reads=(0, 3))),
                ("80h the loader's, served", 0, [2, 3], (1, 0, 0, 0), 0, 0, dict(served=(1, 0, 0, 0), ldr=2)),
                ("no hold", 0, [], (1, 0, 1, 1), 0, 0, dict(on=0, amb=1, reads=()))):
            m, why = match(**kw)
            got = tuple(m.r8("i13held", k) for k in range(4))
            inmap = tuple(m.r8("i13disk", k) for k in range(4))
            want = tuple(v if got[k] else 0 for k, v in enumerate(kw.get("served", (0, 0, 0, 0)))) if "late" not in kw else inmap
            armed = kw.get("on", 1) and not cf and kw.get("dl", 3) >= 3 and not kw.get("ldr", 0) and got[0]
            self.chk(m.r8("bh_rst") == (1 if armed else 0), "the match, %s: INT 19h's restart armed %d" % (what, m.r8("bh_rst")))
            self.chk(inmap == want and not any(m.inmap) and
                     m.r8("i13amb") == sum(1 << k for k in range(4) if kw.get("amb", 0) >> k & 1 and got[k]),
                     "the match, %s: the map %r asked with %r ambiguous %d" % (what, inmap, m.inmap, m.r8("i13amb")))
            self.chk(why == "stop" and m.c.cf == cf and m.text == ([MSG_MATCH] if cf else []) and
                     m.r8("quiet") == (0 if cf else 1) and m.reads == [(k, 0, 0) for k in asked] and got == held and
                     m.r8("i13none") == none and m.mores == more and m.r8("i13hold") == 1 and m.r32("i13p48c") == 0,
                     "the match, %s: %r CF %d %r asked %r held %r none %d waited %d" % (
                         what, why, m.c.cf, m.text, [r[0] for r in m.reads], got, m.r8("i13none"), m.mores))
        # the rollback's outcomes
        for what, ldr, shut, later, o13later, out, kw in (
                ("no loader, 80h read by the BIOS again", 0, 1, False, False, "back", dict(asked=[0])),
                ("no loader, handed back, 80h not read", 0, 0, False, False, "lost", dict(reads=(1, 2), asked=[0, 2])),
                ("no loader, 80h and a stick not read", 0, 0, False, False, "lost", dict(reads=(1,), asked=[0, 2], still=1)),
                ("no loader, DOS started from a diskette", 0, 1, False, False, "back", dict(reads=(), dl=1)),
                ("no loader, 80h never held", 0, 1, False, False, "back", dict(reads=(), held0=0)),
                ("loaded high, handed back", 0, 0, False, False, "back", dict(reads=(), seg=0x8000)),
                ("loaded high, a hand-back not made", 0, 1, False, False, "lost", dict(seg=0x8000, asked=[2])),
                ("loaded high, the block kept", 0, 0xFFFFFFF6, False, False, "lost", dict(seg=0x8000, asked=[2])),
                ("the loader serving again", 1, 1, False, False, "back", dict(reads=())),
                ("the loader stopped and not back", 2, 0, False, False, "lost", dict(asked=[2])),
                ("the loader lost", 3, 0, False, False, "lost", dict(asked=[2])),
                ("a later program on the vector", 0, 0, True, False, "pass", dict(asked=[0])),
                ("a later program at ORIG13", 0, 0, False, True, "pass", dict(asked=[0]))):
            m = self.m(prev=False)
            m.call("bh_hold_on")
            m.w8("i13disk", 1, 0)
            m.w8("i13disk", 2, 2)
            m.w8("bh_rst", 1)
            m.w8("ldr_on", ldr)
            m.w32("shut_ret_v", shut)
            m.w8("ho_bootdl", kw.get("dl", 3))
            m.w8("i13held", kw.get("held0", 1), 0)
            m.w16("bd_seg", kw.get("seg", 0))
            m.biosreads = set(kw.get("reads", (0, 1, 2)))
            if later:
                m.vec(0x13, LATER)
            if o13later:
                m.dosptr = LATER
            m.x2f.clear()
            m.text.clear()
            why = m.call("bh_fail")
            if out == "back":
                ok = (m.getvec(0x13) == BIOS13 and m.dosptr == DOS13 and m.halt == DOSHALT and m.r8("bh_stay") == 0 and
                      m.r8("i13hold") == 0 and m.r8("bh_on") == 0 and m.r8("bh_lost") == 0 and m.r8("o13_on") == 0 and
                      m.text == ([MSG_BACK] if ldr == 0 else []))
            elif out == "lost":
                ok = (m.getvec(0x13) == hooked and m.dosptr == own and m.r8("bh_stay") == 1 and m.r8("i13hold") == 1 and
                      m.r8("bh_lost") == 1 and m.text == [MSG_LOST] and m.r8("quiet") == 0 and m.x2f == [] and
                      m.r8("i13held", 0) == 1 and m.r8("i13held", 2) == kw.get("still", 0))
            else:
                ok = (m.getvec(0x13) == (LATER if later else hooked) and m.r8("bh_stay") == 1 and m.r8("i13hold") == 0 and
                      m.r8("bh_lost") == 0 and m.text == [MSG_PASS] and m.r8("quiet") == 0 and
                      m.dosptr == (LATER if o13later else DOS13) and m.r8("o13_left") == (1 if o13later else 0))
            ok = ok and [r[0] for r in m.reads] == kw.get("asked", [])
            self.chk(why == "stop" and ok and m.r8("bh_rst") == 0 and m.r8("i13disk") == 0 and m.r8("i13disk", 2) == 0,
                     "rollback, %s: %r vector %r DOS %r stay %d hold %d lost %d %r" % (
                         what, why, m.getvec(0x13), m.dosptr, m.r8("bh_stay"), m.r8("i13hold"), m.r8("bh_lost"), m.text))
        m = self.m(prev=False)
        m.w8("i13disk", 1, 0)
        self.chk(m.call("bh_fail") == "stop" and m.text == [] and m.x2f == [] and m.r8("bh_stay") == 0 and
                 m.r8("i13disk") == 1, "no hold: the rollback as before")
        # resident for the hold: no unit, INT 19h hooked, INIT's block end
        m = self.m(prev=False)
        m.w8("cb", 3, 0)
        m.w8("quiet", 0)
        why = m.call("bh_stay_on")
        self.chk(why == "block" and m.r8("quiet") == 1 and m.r8("cb") == 0 and m.r8("rst_hooked") == 1, "kept resident: %r" % why)
        # pointers that are this driver's segment or entry offset alone are another's
        for alias in ((BASE + 1, self.off["o13ent"]), (BASE, self.off["o13ent"] + 1)):
            m = self.m(prev=False)
            m.dosptr = alias
            m.call("bh_hold_on")
            self.chk(m.r8("o13_on") == 1 and m.far("o13_prev") == alias and len(m.x2f) == 2,
                     "DOS's pointer %r: an ORIG13 pointer, kept" % (alias,))
            m.dosptr = alias
            m.call("bh_o13_back")
            self.chk(m.dosptr == alias and m.r8("o13_left") == 1, "the put-back with the pointer %r: left" % (alias,))
        for alias in ((BASE + 1, self.off["int13s"]), (BASE, self.off["int13s"] + 1)):
            m = self.m(prev=False)
            m.call("bh_hold_on")
            m.vec(0x13, alias)
            m.text.clear()
            m.call("bh_fail")
            self.chk(m.getvec(0x13) == alias and m.r8("bh_stay") == 1 and m.text == [MSG_PASS],
                     "the rollback with the vector %r: left" % (alias,))
        # section 4.7: INT 19h's end
        for what, armed, win, kbc, pe, out, slow in (
                ("the BIOS's USB disk, the keyboard controller's pulse", 1, 0, True, 0, "pulse", False),
                ("the same under a memory manager", 1, 0, True, 1, "pulse", False),
                ("no such controller, real mode", 1, 0, False, 0, "reset", False),
                ("no such controller, V86 mode", 1, 0, False, 1, "stop", False),
                ("a pulse that does nothing, real mode", 1, 0, True, 0, "reset", True),
                ("a pulse that does nothing, V86 mode", 1, 0, True, 1, "stop", True),
                ("another start", 0, 0, True, 0, "stop", False), ("inside Windows", 1, 1, True, 0, "stop", False)):
            m = self.m()
            m.w8("bh_rst", armed)
            m.w8("win_on", win)
            struct.pack_into("<H", m.c.mem, 0x472, 0x4321)
            m.c.msw = pe
            busy, outs = [3], []

            def pin(port, bits, m=m, busy=busy, kbc=kbc, outs=outs):
                if outs:
                    m.c.put(CX, 16, 1)          # the pulse did nothing: the wait passed over
                if port != 0x64 or not kbc:
                    m.c.put(CX, 16, 1)          # no controller: the rest of the loop's reads passed over
                    return 0xFF
                busy[0] -= 1
                return 0x02 if busy[0] > 0 else 0

            def pout(port, v, bits, m=m, outs=outs, busy=busy, kbc=kbc, slow=slow):
                if port == 0xE9:
                    return
                outs.append((port, v & 0xFF, busy[0] <= 0, struct.unpack_from("<H", m.c.mem, 0x472)[0], m.c.iflag))
                if kbc and not slow:
                    raise rm386.Stop("pulse")
            m.c.port_in, m.c.port_out = pin, pout
            m.c.limit = 4000000
            m.c.put(SI, 32, 0x5A5A1234)
            why = m.call("bh_start")
            want = [(0x64, 0xFE, True, 0x1234, 0)] if out == "pulse" or slow else []
            mark = struct.unpack_from("<H", m.c.mem, 0x472)[0]
            self.chk(mark == (0x4321 if out == "stop" else 0x1234), "INT 19h, %s: 40:72h %04X" % (what, mark))
            self.chk(why == out and outs == want and
                     (out != "stop" or (m.c.get(SI, 32) == 0x5A5A1234 and m.c.get(SP, 16) == 0x0800 and m.c.iflag == 1)),
                     "INT 19h, %s: %r %r" % (what, why, outs))
        # a controller that never takes a byte: every read of the bound made, no command
        for pe, out in ((0, "reset"), (1, "stop")):
            m = self.m()
            m.w8("bh_rst", 1)
            m.c.msw = pe
            seen, outs = [0], []

            def busy_in(port, bits, seen=seen):
                seen[0] += 1
                return 0x02
            m.c.port_in, m.c.port_out = busy_in, lambda port, v, bits, outs=outs: outs.append(port)
            why = m.call("bh_start")
            self.chk(why == out and seen[0] == 65536 and 0x64 not in outs, "INT 19h, a busy controller, %d: %r %d reads %r" % (
                pe, why, seen[0], outs))
        # record 0019's put-back at INT 19h: the resident routine alone
        m = self.m(prev=False)
        m.call("bh_hold_on")
        m.x2f.clear()
        m.call("bh_o13_back")
        self.chk(m.dosptr == DOS13 and m.halt == DOSHALT and m.r8("o13_on") == 0 and m.r8("o13_left") == 0 and
                 len(m.x2f) == 2 and all(i == 0 for _, i in m.x2f) and m.c.iflag == 1, "INT 19h: put back")
        m.x2f.clear()
        m.call("bh_o13_back")
        self.chk(m.x2f == [], "INT 19h: put back once")
        m = self.m(prev=False)
        m.call("bh_hold_on")
        m.dosptr, m.halt = LATER, (0x3333, 0x0020)
        m.call("bh_o13_back")
        self.chk(m.dosptr == LATER and m.halt == (0x3333, 0x0020) and m.r8("o13_left") == 1 and m.r8("o13_on") == 1,
                 "INT 19h: a later program's pointer left as it is")

    def run(self):
        try:
            self.t_hold()
            self.t_chs()
            self.t_buffer()
            self.t_init()
        except First:
            return
        except (IndexError, KeyError, AssertionError, struct.error, TypeError) as e:
            self.fails.append("stopped: %r" % e)


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    if os.path.isfile(a.nasm):
        a.nasm = os.path.abspath(a.nasm)
    jobs = altpar.jobs_from(a)
    os.makedirs(a.work, exist_ok=True)
    parts = sources()
    s = Suite(build(parts, a.nasm, a.work, "bhmodel"))
    s.run()
    for f in s.fails[:40]:
        print("FAIL " + f)
    print("bhmodel: %d checks, %d failures" % (s.checks, len(s.fails)))
    bad = len(s.fails)
    alts = altered(parts)

    def one(item):
        i, (what, p) = item
        work = os.path.join(a.work, "copy-%03d" % i)
        os.makedirs(work, exist_ok=True)
        x = Suite(build(p, a.nasm, work, "altered"), True)
        x.run()
        if not x.fails:
            print("FAIL an altered copy passed: " + what)
            return 1
        return 0

    rcs = altpar.run_ordered(one, enumerate(alts, 1), jobs, suite="bhmodel", name=lambda item: item[1][0])
    if rcs is None:
        return 130
    bad += sum(rcs)
    print("bhmodel: %d altered copies, each refused" % len(alts) if not bad else "bhmodel: failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
