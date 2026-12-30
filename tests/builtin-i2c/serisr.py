#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""serisr.py - the host test of the serial touch screen's interrupt handler and of what INT 19h
does with its port (src/builtin/dos/rdculapu.inc, design record 0062, section 8), on
tests/boot/rm386.py's interpreter with a model of a 16550A and of the interrupt controllers.

    python serisr.py --nasm NASM --work DIR

Then the altered copies, each of which must fail."""

import argparse
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "boot"))
import rm386  # noqa: E402

DOS = HERE.parents[1] / "src" / "builtin" / "dos"
SOURCE = DOS / "rdculapu.inc"
SEG, STACK, OLD = 0x1000, 0x3000, 0x2000
NAMES = ("int_ser ser_restart srb_base srb_irq srb_state srb_old srb_head srb_tail srb_ier srb_err srb_com srb_ring irq0_n "
         "srb_result serial_keep hdr_end resident_end serial_end ser_call ser_row").split()


class Machine(rm386.CPU):
    def __init__(self, image, irq=3):
        super().__init__()
        self.limit = 100000
        self.mem[SEG * 16:SEG * 16 + len(image)] = image
        self.at = {n: image[2 * i] | image[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        self.rx, self.modem, self.stuck, self.sent = [], 0, False, 0
        self.masks = [0xB8 & ~(1 << irq) if irq < 8 else 0xB8, 0xFF]
        self.service = [0, 0]
        self.command = [0, 0]
        self.eoi, self.writes, self.ier, self.lcr = [], [], 5, 3
        self.word("srb_base", 0x2F8)
        self.byte("srb_irq", irq)
        self.byte("srb_state", 1)
        self.byte("srb_ier", 5)
        self.word("srb_old", 0)
        self.word("srb_old", OLD, 2)
        self.stops[(OLD, 0)] = "old"
        self.stops[(SEG, 0xFFF0)] = "back"
        self.irq = irq

    def word(self, name, value=None, off=0):
        a = SEG * 16 + self.at[name] + off
        if value is not None:
            self.mem[a:a + 2] = value.to_bytes(2, "little")
        return self.mem[a] | self.mem[a + 1] << 8

    def byte(self, name, value=None):
        a = SEG * 16 + self.at[name]
        if value is not None:
            self.mem[a] = value
        return self.mem[a]

    def ring(self):
        out, t = [], self.word("srb_tail")
        assert self.word("srb_head") < 512, "the ring's end"
        while t != self.word("srb_head"):
            out.append(self.mem[SEG * 16 + self.at["srb_ring"] + t])
            t = (t + 1) % 512
        return out

    def read(self, port):
        if port in (0x20, 0xA0):
            return self.service[port == 0xA0] if self.command[port == 0xA0] == 0x0B else 0
        if port in (0x21, 0xA1):
            return self.masks[port == 0xA1]
        r = port - 0x2F8
        if r == 1:
            return self.ier
        if r == 3:
            return self.lcr
        if r == 2:
            if self.stuck or self.rx:
                return 0xC4
            if self.modem:
                return 0xC0
            return 0xC1
        if r == 5:
            if self.stuck:
                return 0x61
            return 0x60 | (1 | (0x04 if self.rx[0] > 255 else 0) if self.rx else 0)
        if r == 0:
            if self.stuck:
                return 0x55
            return self.rx.pop(0) & 255 if self.rx else 0
        if r == 6:
            self.modem = 0
            return 0
        raise AssertionError("read of port %X" % port)

    def write(self, port, v):
        if port in (0x20, 0xA0):
            if v == 0x20:
                self.eoi.append(port)
                self.service[port == 0xA0] = 0
            else:
                self.command[port == 0xA0] = v
        elif port in (0x21, 0xA1):
            self.masks[port == 0xA1] = v
        elif port == 0x2F9:
            self.writes.append(v)
            self.ier = v
        else:
            raise AssertionError("write of port %X" % port)

    def exec(self, op, osz, rep):
        if op in (0xE4, 0xE6, 0xEC, 0xEE):
            if op < 0xE8:
                port = self.rd(rm386.CS, self.ip, 8)
                self.ip = self.ip + 1 & 0xFFFF
            else:
                port = self.get(rm386.DX, 16)
            if op in (0xE4, 0xEC):
                self.put(rm386.AX, 8, self.read(port))
            else:
                self.write(port, self.get(rm386.AX, 8))
            return None
        return super().exec(op, osz, rep)

    def enter(self, name, interrupt=True, keeps=True):
        self.s = [STACK, SEG, STACK, 0x40 if keeps else SEG, 0, 0]
        regs = [0x1111 * (i + 1) for i in range(8)]
        for i, v in enumerate(regs):
            self.put(i, 16, v)
        self.put(rm386.SP, 16, 0x0800)
        if interrupt:
            self.push(0x0002, 16)
            self.push(SEG, 16)
        self.push(0xFFF0, 16)
        self.ip = self.at[name]
        if interrupt:
            self.service[self.irq > 7] |= 1 << (self.irq & 7)
        try:
            self.run()
        except rm386.Stop as e:
            assert self.get(rm386.SP, 16) == (0x0800 if str(e) == "back" else 0x07FA), "the stack"
            for i, v in enumerate(regs):
                assert not keeps or i == rm386.SP or self.get(i, 16) == v, "register %d is changed" % i
            assert self.s[3] == (0x40 if keeps else SEG) and self.s[0] == STACK, "a segment is changed"
            return str(e)
        raise AssertionError("no end")


def takes(image):
    """Bytes to the ring in their order, over its end; the interrupt ended once."""
    m = Machine(image)
    want = []
    for n in range(80):
        data = [(n * 13 + i) & 255 for i in range(n % 14 + 1)]
        m.rx = list(data)
        m.eoi = []
        assert m.enter("int_ser") == "back" and m.eoi == [0x20], "how it is ended"
        want += data
        assert m.ring() == want, "the ring"
        if n % 3 == 2:
            want = []
            m.word("srb_tail", m.word("srb_head"))
        m.word("irq0_n", n)
    assert not m.writes and not m.byte("srb_err"), "the port is written, or an error seen"


def errors(image):
    """A line error, and a full ring, are noted; the ring's old bytes stay."""
    m = Machine(image)
    m.rx = [1, 2 + 256, 3]
    m.enter("int_ser")
    assert m.byte("srb_err") == 1
    m = Machine(image)
    for _ in range(52):
        m.rx = [7] * 10
        m.enter("int_ser")
    assert m.byte("srb_err") == 1 and len(m.ring()) == 511 and not m.rx


def modem(image):
    """A change of a modem line is read, and nothing of the ring moves."""
    m = Machine(image)
    m.modem = 1
    assert m.enter("int_ser") == "back" and not m.modem and not m.ring()


def second(image):
    """A line above 7 is ended at both controllers."""
    m = Machine(image, 10)
    m.rx = [5]
    assert m.enter("int_ser") == "back" and m.eoi == [0xA0, 0x20] and m.ring() == [5]


def others(image):
    """An interrupt that is not the port's, and a line that is not ours: to the old handler."""
    m = Machine(image)                          # no cause in the port: the program that was there
    assert m.enter("int_ser") == "old" and not m.eoi, "another's interrupt is ended here"
    m = Machine(image)
    m.word("srb_old", 0xD000, 2)               # in upper memory, too
    m.stops[(0xD000, 0)] = "old"
    assert m.enter("int_ser") == "old" and not m.eoi
    m = Machine(image)
    m.mem[OLD * 16] = 0xCF                      # an IRET alone ends nothing
    assert m.enter("int_ser") == "back" and m.eoi == [0x20]
    for segment in (0, 0xF000):                 # or nobody; so also where the port was given up
        for state in (0, 1, 2):
            m = Machine(image, 10)
            m.byte("srb_state", state)
            m.ier = 5 if state == 1 else 1
            m.word("srb_old", segment, 2)
            assert m.enter("int_ser") == "back" and m.eoi == [0xA0, 0x20] and not m.writes
    for state in (0, 2):
        m = Machine(image)
        m.byte("srb_state", state)
        m.ier = 1
        m.rx = [1]
        assert m.enter("int_ser") == "old" and m.rx and not m.eoi


def given_up(image):
    """Another program has set the port and left our interrupts on: the first one ends them. With
    interrupts of its own, or in the middle of its setting, nothing is written."""
    m = Machine(image)
    m.byte("srb_state", 2)
    m.lcr = 0x1A
    m.rx = [1]
    assert m.enter("int_ser") == "back" and m.ier == 0 and m.masks[0] & 8 and m.eoi == [0x20]
    assert m.enter("int_ser") == "old", "it is ended twice"
    for ier, lcr in ((1, 0x1A), (5, 0x9A)):
        m = Machine(image)
        m.byte("srb_state", 2)
        m.ier, m.lcr = ier, lcr
        assert m.enter("int_ser") == "old" and not m.writes and not m.eoi
    m = Machine(image)
    m.byte("srb_state", 2)
    m.enter("ser_restart", False)
    assert m.ier == 0 and m.masks[0] & 8, "a restart leaves them on"


def stuck(image):
    """A port that never has enough: the handler ends, and gives an edge."""
    m = Machine(image)
    m.stuck = True
    assert m.enter("int_ser") == "back" and m.writes[-2:] == [0, 5] and m.eoi == [0x20]
    m = Machine(image)
    m.stuck, m.lcr = True, 0x83
    assert m.enter("int_ser") == "back" and not m.writes, "the divisor is written"


def storm(image):
    """2,000 interrupts in a second silence the port and the line; 1,900 a second do not."""
    m = Machine(image)
    m.limit = 1000000
    n = 0
    while m.byte("srb_state") == 1 and n < 3000:
        n += 1
        m.word("irq0_n", n * 18 // 2500)
        m.modem = 1
        m.enter("int_ser")
    assert 1990 <= n <= 2000 and m.ier == 0 and m.masks[0] & 8, "after %d" % n
    m = Machine(image)
    m.limit = 1000000
    for n in range(2200):
        m.word("irq0_n", 65000 + n * 18 // 1900 & 0xFFFF)
        m.modem = 1
        m.enter("int_ser")
    assert m.byte("srb_state") == 1


def in_the_divisor(image):
    """A restart while another program is at the rate: the line alone is masked."""
    m = Machine(image)
    m.lcr = 0x83
    m.enter("ser_restart", False)
    assert not m.writes and m.masks[0] & 8


def restart(image):
    """INT 19h: the port silent, the line masked, the BIOS's word back where it is still 0."""
    def word(m, v=None):
        if v is not None:
            m.mem[0x402:0x404] = v.to_bytes(2, "little")
        return m.mem[0x402] | m.mem[0x403] << 8
    m = Machine(image)
    m.byte("srb_com", 2)
    assert m.enter("ser_restart", False) == "back" and m.ier == 0 and m.masks[0] & 8 and word(m) == 0x2F8
    assert m.byte("srb_state") == 0
    m = Machine(image)
    m.byte("srb_com", 2)
    m.byte("srb_state", 2)
    m.ier = 1
    word(m, 0x3E8)
    m.enter("ser_restart", False)
    assert word(m) == 0x3E8 and not m.writes


def end(image):
    """The driver's memory ends behind the handler where the port was taken, and only there."""
    for result in range(9):
        m = Machine(image)
        m.byte("srb_result", result)
        m.enter("serial_keep", False, False)
        taken = result == 1
        assert m.word("hdr_end") == m.at["serial_end" if taken else "resident_end"], "result %d" % result
        assert m.word("ser_call") == (m.at["ser_restart"] if taken else 0)
        assert m.word("ser_row") == (m.at["srb_old"] if taken else 0)
        assert m.at["resident_end"] <= m.at["srb_base"] and m.at["int_ser"] < m.at["serial_end"]


CASES = (takes, errors, modem, second, others, given_up, stuck, storm, in_the_divisor, restart, end)
ALTERED = (
    ("the ring is not turned", "        and bx, SER_RING - 1\n", "", takes),
    ("a full ring is written over", "        cmp bx, [srb_tail]\n        jne .room\n", "        jmp short .room\n", errors),
    ("a line error is not noted", "        test al, 1Eh\n        jz .clean\n", "        jmp short .clean\n", errors),
    ("the second controller is forgotten", "        out 0A0h, al\n.first:", ".first:", second),
    ("another's line is taken", "        cmp byte [srb_state], 1\n        je .live\n", "        jmp .live\n", others),
    ("another's interrupt is ended", "        jnz .none ", "        jnz .end ", others),
    ("the BIOS's handler is asked", "        cmp ax, 0EFFFh                  ; a segment of 0, or the BIOS's\n        jae .end\n", "", others),
    ("our interrupts stay on", "        call ser_left                   ; given up, and yet the port interrupts for us\n        jnz .pass\n", "        jmp .pass\n", given_up),
    ("the middle of a setting is written over", "        test al, 80h                    ; the divisor stands at the next one's place\n        jnz .r\n", "", given_up),
    ("a restart forgets a port given up", "        call ser_left\n        jnz .word\n", "        jmp .word\n", given_up),
    ("no edge", "        mov al, [srb_ier]\n        out dx, al\n", "", stuck),
    ("the divisor is written", "        test al, 80h                    ; another program is at the rate: its divisor stands there\n        jnz .end\n", "", stuck),
    ("the divisor is cleared", "        test al, 80h\n        jnz .line\n", "", in_the_divisor),
    ("a lone IRET is asked", "        pop es\n        je .end\n", "        pop es\n", others),
    ("no storm", "        jae .storm\n", "", storm),
    ("the second never ends", "        mov word [srb_count], 0\n", "", storm),
    ("the line is not masked", "        or al, ah\n        out dx, al\n", "", storm),
    ("the end is not moved", "mov word [hdr_end], serial_end", "mov word [hdr_end], resident_end", end),
    ("the word is written over", "        cmp word [es:bx-2], 0\n        jne .r\n", "", restart),
)


def assemble(nasm, work, name, edit=None):
    text = SOURCE.read_text(encoding="ascii")
    loader = (DOS / "rdculap.asm").read_text(encoding="ascii")
    assert 'resident_end:\n%include "rdculapu.inc"' in loader and "mov ax, [hdr_end]" in loader
    keep = loader[loader.index("serial_keep:\n"):loader.index("ring_start:\n")]
    if edit and edit[0] in keep:
        keep = keep.replace(*edit)
    elif edit:
        assert text.count(edit[0]) == 1, edit[0]
        text = text.replace(*edit)
    lines = sorted(set(re.findall(r"\bmsg_\w+", keep)))
    asm, out = work / (name + ".asm"), work / (name + ".bin")
    asm.write_text("\n".join(["        cpu 386", "        bits 16", "        org 0", "        dw " + ", ".join(NAMES),
                              "irq0_n dd 0", "hdr_end dw resident_end", "ser_call dw 0", "ser_row dw 0, 0",
                              "resident_end:", text, "serial_end:", keep, "print: ret"] + [n + " db 0" for n in lines] + [""]), encoding="ascii")
    subprocess.run([nasm, "-f", "bin", "-o", str(out), str(asm)], check=True)
    return out.read_bytes()


def attempt(case, image):
    try:
        case(image)
    except (AssertionError, rm386.Unsupported, rm386.Stop) as e:
        return str(e) or type(e).__name__
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True, type=Path)
    args = ap.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    image, failed = assemble(args.nasm, args.work, "serisr"), 0
    for case in CASES:
        bad = attempt(case, image)
        failed += bad is not None
        print("serisr: %s: %s" % (case.__name__, bad or "ok"))
    for i, (name, old, new, case) in enumerate(ALTERED):
        bad = attempt(case, assemble(args.nasm, args.work, "serisr-%d" % i, (old, new)))
        failed += bad is None
        print("serisr copy %s: %s" % (name, "rejected: " + bad if bad else "NOT rejected"))
    print("serisr: %d cases, %d altered copies, %d failures" % (len(CASES), len(ALTERED), failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
