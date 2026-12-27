#!/usr/bin/env python3
"""The disks found again before DOS goes on after Windows, the shell's part (src/dos/
rdcuback.inc and its places in rdcu_ho_give and rdcu_ho_take, src/dos/rdcuwin.inc), run on
tests/boot/rm386.py: the lines of the stop at Windows' start and the take-back at its end, the image's answers given by a stub. The image's part, which
notes the units and bounds the wait, is backmodel.c.

    python tests/dos-host/backmodel.py --nasm <nasm.exe> --work <folder>
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "boot"))
import rm386  # noqa: E402

BASE = 0x1000
DOS = os.path.join(HERE, "..", "..", "src", "dos")

STUB = """cpu 386
bits 16
org 0
RDCU_E_TIMER equ 2
RDCU_TA_BACK equ 30
RDCU_TA_STOP equ 5
RDCU_TA_STOPWIN equ 31
RDCU_API_V09 equ 0
RDHO_SW_WIN equ 1
        jmp main
; the words the test sets and reads
owed    dw 5                    ; TA_BACK answers 1 this many times, then 0
last    dw 0                    ; its answer after those (0, or -1: the gate closed)
takes   dw 1
calls   dw 0
seen    dw 0                    ; the calls made when the letters were synced last
syncs   dw 0
bad     dw 0                    ; a call other than a timer call with TA_BACK
noted   dw 0                    ; stops asked as Windows' (the units noted by them)
stops   dw 0
takes_done dw 0
apm_late db 0
ho_on   db 0
ho_pass db 0
ho_owed db 0
ho_switches db 0
e9_h5   db 0
e9_h6   db 0
SA_FLAGS equ 0                 ; the serial part of rdcu_ho_take: passed over here
SAF_WIN equ 1
res_end dw 0
ser_area db 0
ser_area_end equ 0FFFFh
apm_stoparg db RDCU_TA_STOP

apm_run:
        pushad
        cmp si, apm_start_body
        je .x
        cmp si, apm_stop_body
        jne .run
        inc word [cs:stops]
        cmp byte [cs:apm_stoparg], RDCU_TA_STOPWIN
        jne .x
        inc word [cs:noted]
        jmp .x
.run:   call si
.x:     popad
        cli
        ret
apm_stop_body:
        ret
apm_start_body:
e9_str:
        ret
rdcu_timed:
        cmp eax, RDCU_E_TIMER
        jne .bad
        cmp ebx, RDCU_TA_BACK
        je .ok
.bad:   inc word [cs:bad]
.ok:    inc word [cs:calls]
        mov ax, [cs:calls]
        cmp ax, [cs:owed]
        ja .done
        mov eax, 1
        ret
.done:  movsx eax, word [cs:last]
        ret
cds_sync:
        push ax
        mov ax, [cs:calls]
        mov [cs:seen], ax
        inc word [cs:syncs]
        pop ax
        ret
main:
.again: call stop_slice
        mov byte [cs:ho_on], 1
        call rdcu_ho_take
        inc word [cs:takes_done]
        dec word [cs:takes]
        jnz .again
        cmp byte [cs:apm_stoparg], RDCU_TA_STOP
        je .put
        inc word [cs:bad]       ; the stop's argument not put back
.put:   hlt
"""

WORDS = ("owed", "last", "takes", "calls", "seen", "syncs", "bad", "noted", "stops", "takes_done")


def text(path):
    with open(path, "rb") as f:
        return f.read().decode("ascii").replace("\r\n", "\n")


def cut(source, start, end):
    at = source.index("\n" + start) + 1
    return source[at:source.index(end, at)]


def program(win, inc):
    stop = cut(win, ".stop:  mov byte [cs:ho_on], 1", ".offer: test")
    return (STUB + "stop_slice:\n" + stop + ".offer:\n.stop_late:\n        ret\n" +
            cut(win, "rdcu_ho_take:", "; INT 2Fh 1606h, the last thing done") + inc)


def run(win, inc, nasm, work, name, **set_):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write(program(win, inc))
    subprocess.run([nasm, "-f", "bin", "-o", out, asm], check=True, capture_output=True)
    with open(out, "rb") as f:
        binary = f.read()
    cpu = rm386.CPU()
    cpu.s = [BASE, BASE, 0x3000, BASE, 0, 0]
    cpu.put(4, 16, 0x0800)
    cpu.mem[BASE * 16:BASE * 16 + len(binary)] = binary
    # the words stand after the jump over them, two or three bytes
    head = 3 if binary[0] == 0xE9 else 2
    at = {word: BASE * 16 + head + 2 * i for i, word in enumerate(WORDS)}
    for word, value in set_.items():
        cpu.mem[at[word]:at[word] + 2] = (value & 0xFFFF).to_bytes(2, "little")
    cpu.limit = 200000
    try:
        cpu.run()
    except rm386.Halt:
        pass
    return {word: int.from_bytes(cpu.mem[a:a + 2], "little") for word, a in at.items()}


CASES = (
    # what, the words set, the calls made (the letters are synced after the last of them)
    ("owed five times, then found", {}, 6),
    ("nothing owed: one call", {"owed": 0}, 1),
    ("the gate closed: left", {"owed": 2, "last": -1}, 3),
    ("two ends of Windows", {"owed": 0, "takes": 2}, 2),
)


def judge(win, inc, nasm, work, tag):
    wrong = []
    for i, (what, words, calls) in enumerate(CASES):
        try:
            got = run(win, inc, nasm, work, "%s-%d" % (tag, i), **words)
        except (rm386.Stop, rm386.Unsupported, IndexError, ValueError, subprocess.CalledProcessError) as e:
            wrong.append("%s: %s" % (what, type(e).__name__))
            continue
        ends = words.get("takes", 1)
        if (got["calls"] != calls or got["seen"] != calls or got["bad"] or not got["syncs"] or
                got["noted"] != ends or got["stops"] != ends):
            wrong.append("%s: %d calls, synced at %d, %d other calls; expected %d" %
                         (what, got["calls"], got["seen"], got["bad"], calls))
    return wrong


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--nasm", required=True)
    p.add_argument("--work", required=True)
    a = p.parse_args()
    os.makedirs(a.work, exist_ok=True)
    win = text(os.path.join(DOS, "rdcuwin.inc"))
    path = os.path.join(DOS, "rdcuback.inc")
    inc = text(path) if os.path.exists(path) else ""
    wrong = judge(win, inc, a.nasm, a.work, "as-built")
    for line in wrong:
        print("FAIL " + line)
    changes = (
        ("the stop not asked as Windows'", "win", "        mov byte [cs:apm_stoparg], RDCU_TA_STOPWIN", "        mov byte [cs:apm_stoparg], RDCU_TA_STOP"),
        ("the stop's argument left", "win", "        mov byte [cs:apm_stoparg], RDCU_TA_STOP\n", ""),
        ("no wait after the start", "win", "        mov si, rdcu_ho_back  ", "        mov si, apm_start_body  "),
        ("the letters not synced", "win", "        call cds_sync                   ; their", "        ; "),
        ("asked once", "inc", "        je rdcu_ho_back\n", ""),
        ("a refused call asked again", "inc", "        cmp eax, 1\n        je", "        test eax, eax\n        jnz"),
    )
    bad = len(wrong)
    if inc:
        for i, (what, part, old, new) in enumerate(changes):
            parts = {"win": win, "inc": inc}
            assert parts[part].count(old) == 1, what
            parts[part] = parts[part].replace(old, new)
            if not judge(parts["win"], parts["inc"], a.nasm, a.work, "altered-%d" % i):
                print("FAIL an altered copy passed: " + what)
                bad += 1
    print("backmodel: %d cases, %d altered copies, %d failures" % (len(CASES), len(changes) if inc else 0, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
