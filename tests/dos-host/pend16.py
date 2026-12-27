#!/usr/bin/env python3
"""The INT 16h hook's poll (poll16, rdcudos.asm): once a tick, and at once while a held interrupt waits
(design record 0004, section 18.5). The driver's own lines run on the 386 interpreter."""
import argparse
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "boot"))
from rm386 import CS, SS, CPU, Halt  # noqa: E402

SEG = 0x1000
SENTINEL = 0xFFF0
HARNESS = """
bits 16
dw poll16, in13, irq_pend, polls, busy, during
in13 db 0
tick16 dw 0FFFFh
irq_pend db 0
st_poll_from dd 0
polls dw 0
do_poll: inc word [cs:polls]
        xor cx, cx                      ; the poll keeps no register of the hook's
        cmp byte [cs:during], 0
        je .n
        mov byte [cs:irq_pend], 1       ; a hold made while the poll runs
.n:
        cmp byte [cs:busy], 0
        jne .r
        inc dword [cs:st_calls+RDCU_E_TIMER*4]
.r:     ret
busy db 0
during db 0
RDCU_E_TIMER equ 2
st_calls times 4 dd 0
"""


def check(name, ok):
    if not ok:
        raise SystemExit("pend16: FAIL: " + name)
    check.n += 1


check.n = 0


class Machine(CPU):
    def __init__(self, code):
        super().__init__()
        self.s[CS], self.s[SS] = SEG, 0x3000
        self.mem[SEG << 4:(SEG << 4) + len(code)] = code
        self.r[4] = 0x8000
        self.limit = 1000
        self.fn, self.a_in13, self.a_pend, self.a_polls, self.a_busy, self.a_during = struct.unpack_from("<6H", code)

    def call(self):
        self.wr(CS, SENTINEL, 8, 0xF4)
        self.push(SENTINEL, 16)
        self.ip = self.fn
        regs = self.r[:4]
        try:
            self.run()
        except Halt:
            pass
        assert self.r[:4] == regs, "registers not kept"
        return self.rd(CS, self.a_polls, 16)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", type=Path, required=True)
    a = ap.parse_args()
    a.work.mkdir(parents=True, exist_ok=True)
    dos = Path(__file__).resolve().parents[2] / "src" / "dos"
    shell = (dos / "rdcudos.asm").read_bytes().replace(b"\r\n", b"\n")
    stubs = (dos / "rdcuirqs.inc").read_bytes().replace(b"\r\n", b"\n")
    check("both holds ask for a poll", stubs.count(b"mov byte [cs:irq_pend], 1") == 2)
    start = shell.index(b"\npoll16:") + 1
    end = shell.index(b"; BIOS disk calls must not be interrupted", start)
    asm, out = a.work / "pend16.asm", a.work / "pend16.bin"
    asm.write_bytes(HARNESS.encode("ascii") + shell[start:end])
    subprocess.run([a.nasm, "-f", "bin", "-o", out, asm], check=True)
    m = Machine(out.read_bytes())
    m.mem[0x46C] = 5
    check("a new tick polls", m.call() == 1)
    check("once a tick", m.call() == 1 and m.call() == 1)
    m.wr(CS, m.a_pend, 8, 1)
    check("a held interrupt polls at once", m.call() == 2 and m.rd(CS, m.a_pend, 8) == 0)
    check("and once", m.call() == 2)
    m.wr(CS, m.a_pend, 8, 1)
    m.wr(CS, m.a_in13, 8, 1)
    check("not inside a BIOS disk call", m.call() == 2 and m.rd(CS, m.a_pend, 8) == 1)
    refused = Machine(out.read_bytes())
    refused.mem[0x46C] = 5
    refused.call()
    busy = refused.a_polls + 0
    refused.wr(CS, refused.a_pend, 8, 1)
    refused.wr(CS, refused.a_busy, 8, 1)
    refused.call()
    check("a refused poll keeps the flag", refused.rd(CS, refused.a_pend, 8) == 1)
    later = Machine(out.read_bytes())
    later.mem[0x46C] = 5
    later.wr(CS, later.a_pend, 8, 1)
    later.wr(CS, later.a_during, 8, 1)
    later.call()
    check("a hold made during the poll stays", later.rd(CS, later.a_pend, 8) == 1)
    print("pend16: %d checks, 0 failures" % check.n)


if __name__ == "__main__":
    main()
