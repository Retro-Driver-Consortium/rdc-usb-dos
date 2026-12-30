#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A byte of the PC's keyboard between an injected E0h and the byte after it.

The shell's kq_drain and int09, cut from src/dos/rdcudos.asm, run on tests/arith/i86.py with
a model of the keyboard controller and of the BIOS's INT 09h as far as the prefixes go
(40:96h; E0h and E1h, and what each following byte was read as). Keys of a USB keyboard, or
a wheel's arrows, are queued; bytes of the PC's keyboard arrive at each step of the run in
turn. Every code of both keyboards must reach the BIOS once, in order, and read with its own
prefix. A second part holds a byte of ours back after its
command (IBF stays set) or during the BIOS's pointing device calls, and puts an auxiliary byte
in the way, which must not send the E0h again. The model's controller takes no byte of the
keyboard while a command waits for its data byte, unless that command timed out; a byte that arrives between the drain's last look at the status and its command
is lost as it was before (counted apart).

  e0split.py --nasm EXE --work DIR [--asm rdcudos.asm]

Test code, not a driver; written new in rdc-usb-dos."""

import argparse
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / "arith"))
import i86  # noqa: E402

CODE, BDA = 0x1000, 0x400


class Machine(i86.Machine):
    """What these two routines use beside the model's set."""

    def step(self):
        a = self.lin(self.s[i86.CS], self.ip)
        if a in self.traps:
            return super().step()
        b = self.mem[a:a + 5]
        self.start = self.ip
        if b[0] == 0xE0:                                        # LOOPNZ
            self.ip += 1
            t = self.jrel8()
            self.r[i86.CX] = (self.r[i86.CX] - 1) & 0xFFFF
            if self.r[i86.CX] and not self.zf:
                self.ip = t
        elif b[:3] == bytes((0x2E, 0xFF, 0x1E)):                # CALL FAR CS:[m]
            where = self.lin(self.s[i86.CS], b[3] | b[4] << 8)
            self.push(self.s[i86.CS])
            self.push((self.ip + 5) & 0xFFFF)
            self.ip, self.s[i86.CS] = self.get16(where), self.get16(where + 2)
        elif b[0] == 0x6A:                                      # PUSH imm8
            self.push(b[1])
            self.ip += 2
        elif b[0] == 0x0F and 0x80 <= b[1] <= 0x8F:             # the near conditional jumps
            self.ip += 4
            if self.cond(b[1] & 0xF):
                self.ip = (self.ip + (b[2] | b[3] << 8)) & 0xFFFF
        elif b[:3] == bytes((0x0F, 0xBA, 0x36)):                # BTR word [m], imm8
            where = self.lin(self.s[i86.DS], b[3] | b[4] << 8)
            bit = self.mem[a + 5]
            v = self.get16(where)
            self.cf = (v >> bit) & 1
            self.set16(where, v & ~(1 << bit))
            self.ip += 6
        else:
            super().step()


def between(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


def build(args):
    text = Path(args.asm).read_text(encoding="ascii")
    assert "mov cx, 4000\n" in text                         # the IBF wait, shortened here
    text = text.replace("mov cx, 4000\n", "mov cx, 4\n")
    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    source = ("cpu 386\nbits 16\norg 0\n%define RDCU_API_V09 1\n"
              "RDCU_PTR_RES_AUX_COMMITTED equ 0\nKQLEN equ 20\nCB_KQHEAD equ 2000\n"
              "CB_KQTAIL equ 2001\nCB_KQ equ 2002\n"
              "dw int09, kq_drain, old09, cb, kbc_hold\n"
              + between(text, "\nkq_drain:\n", "; INT 15h: track the BIOS pointing device")
              + between(text, "\nint09:\n", "\nint74:\n")
              + "\nold09 dd 0\nkbc_hold db 0\nkq_e0 db 0\nptr_res times 16 db 0\n"
              "align 16\ncb times 2048 db 0\n")
    (work / "e0.asm").write_text(source, encoding="ascii")
    subprocess.run([args.nasm, "-f", "bin", "-o", str(work / "e0.bin"), str(work / "e0.asm")],
                   check=True)
    return (work / "e0.bin").read_bytes()


class Model:
    def __init__(self, image, usb, pc, at, gap, stall=None, aux=0):
        m = self.m = Machine()
        m.put(CODE * 16, image)
        self.at = {n: image[2 * i] | image[2 * i + 1] << 8
                   for i, n in enumerate(("int09", "kq_drain", "old09", "cb", "kbc_hold"))}
        m.port_in, m.port_out = self.port_in, self.port_out
        m.s[i86.SS], m.r[i86.SP] = 0x3000, 0xF000
        m.s[i86.DS], m.s[i86.ES] = 0x0100, 0x0200
        m.traps[0xF0000 + 0x100] = self.bios9
        m.set16(CODE * 16 + self.at["old09"], 0x100)
        m.set16(CODE * 16 + self.at["old09"] + 2, 0xF000)
        self.usb = list(usb)
        self.obf, self.from_pc, self.cmd = None, False, None
        # the PC's bytes: the first at step 'at', each next one 'gap' steps later
        self.pc = [(at + i * gap, c, i) for i, c in enumerate(pc)]
        self.obf_i = None               # which of them waits
        self.steps = 0
        self.seen = []                  # (from the PC, code, the prefix it was read with)
        self.overwritten = False
        self.lost = []                  # which of the PC's bytes our write took the place of
        # stall: (kind, n, steps): at the n-th command D2h the controller keeps IBF set ("ibf")
        # or the BIOS's pointing device calls begin ("hold")
        self.stall, self.d2, self.ibf, self.hold, self.timed_out = stall, 0, 0, 0, False
        self.aux, self.aux_left = aux, 0    # an auxiliary byte at step 'aux', gone 6 steps later
        self.e0_read = 0

    def tick(self):
        self.steps += 1
        if self.hold:
            self.hold -= 1
            if not self.hold:
                self.m.mem[CODE * 16 + self.at["kbc_hold"]] = 0
        if self.aux_left:
            self.aux_left -= 1
        elif self.aux and self.aux <= self.steps and self.obf is None and self.cmd is None:
            self.aux, self.aux_left = 0, 6
        if (self.obf is None and not self.aux_left and (self.cmd is None or self.timed_out)
                and self.pc and self.pc[0][0] <= self.steps):
            (_, self.obf, self.obf_i), self.from_pc = self.pc.pop(0), True

    def port_in(self, port):
        self.tick()
        if port == 0x64:
            busy = 0
            if self.ibf:
                self.ibf -= 1
                busy = 2
                self.timed_out = True
            return 0x04 | busy | (0x21 if self.aux_left else 1 if self.obf is not None else 0)
        value, self.obf = self.obf, None
        return value

    def port_out(self, port, v):
        if port == 0x64:
            self.tick()
            self.cmd, self.timed_out = v, False
            self.d2 += 1
            if self.stall and self.d2 == self.stall[1]:
                if self.stall[0] == "ibf":
                    self.ibf = self.stall[2]
                else:
                    self.m.mem[CODE * 16 + self.at["kbc_hold"]] = 1
                    self.hold = self.stall[2]
        elif port == 0x60 and self.cmd == 0xD2:
            self.cmd = None
            if self.obf is not None:
                self.overwritten = True
                if self.from_pc:
                    self.lost.append(self.obf_i)
            self.obf, self.from_pc = v, False
            self.tick()

    def bios9(self, m):
        self.tick()                     # before the BIOS reads
        code, from_pc = self.obf, self.from_pc
        self.obf = None
        self.tick()                     # after it, the handler still running
        flags = m.mem[BDA + 0x96]
        if code is None:
            pass
        elif code == 0xE0:
            self.e0_read += not from_pc
            m.mem[BDA + 0x96] |= 2
        elif code == 0xE1:
            m.mem[BDA + 0x96] |= 1
        else:
            prefix = 0xE0 if flags & 2 else 0xE1 if flags & 1 else 0
            m.mem[BDA + 0x96] &= ~2 & 0xFF
            if code & 0x7F != 0x1D:     # E1h holds over the 1Dh of the Pause key
                m.mem[BDA + 0x96] &= ~1 & 0xFF
            self.seen.append((from_pc, code, prefix))
        self.tick()
        return "iret"

    def call(self, ip, near):
        m = self.m
        sp = m.r[i86.SP]
        m.s[i86.CS], m.ip = CODE, 0xFF00
        if not near:
            m.push(m.flags())
            m.push(CODE)
        m.push(0xFF00)
        m.ip = ip
        for _ in range(100000):
            if m.ip == 0xFF00 and m.r[i86.SP] == sp:
                return
            self.tick()
            m.step()
        raise RuntimeError("no return")

    def run(self):
        """The queue kept filled as the image fills it (two entries left free), the keyboard
        interrupt taken while a byte waits, the timer's drain between."""
        m = self.m
        base = CODE * 16 + self.at["cb"]
        head, idle = 0, 0
        while idle < 6:
            while self.usb and (head - m.mem[base + 2001]) % 20 < 18:
                m.set16(base + 2002 + 2 * head, 0xD200 | self.usb.pop(0))
                head = (head + 1) % 20
                m.mem[base + 2000] = head
            before = (self.steps, len(self.seen))
            self.call(self.at["kq_drain"], near=True)
            n = 0
            while self.obf is not None and not self.aux_left:
                self.call(self.at["int09"], near=False)
                n += 1
                if n > 100:
                    raise RuntimeError("the keyboard interrupt does not end")
            done = not self.usb and not self.pc and m.mem[base + 2000] == m.mem[base + 2001]
            waits = self.pc or self.ibf or self.hold           # nothing to judge yet
            idle = idle + 1 if not waits and (done or len(self.seen) == before[1]) else 0
            self.tick()


def expected(codes):
    """What the BIOS reads of one keyboard's bytes alone."""
    out, prefix = [], 0
    for c in codes:
        if c in (0xE0, 0xE1):
            prefix = c
            continue
        out.append((c, prefix))
        if not (prefix == 0xE1 and c & 0x7F == 0x1D):
            prefix = 0
    return out


USB = (("wheel up and down", [0xE0, 0x48, 0xE0, 0xC8, 0xE0, 0x50, 0xE0, 0xD0]),
       ("left and right arrows", [0xE0, 0x4B, 0xE0, 0xCB, 0xE0, 0x4D, 0xE0, 0xCD]),
       ("right Ctrl and Alt", [0xE0, 0x1D, 0xE0, 0x38, 0xE0, 0xB8, 0xE0, 0x9D]),
       ("Print Screen", [0xE0, 0x2A, 0xE0, 0x37, 0xE0, 0xB7, 0xE0, 0xAA]),
       ("a long scroll", [0xE0, 0x48, 0xE0, 0xC8] * 6))
PC = (("left Shift", [0x2A]), ("left Shift up", [0xAA]), ("right Shift", [0x36]),
      ("right Shift up", [0xB6]), ("left Ctrl", [0x1D]), ("left Ctrl up", [0x9D]),
      ("left Alt", [0x38]), ("left Alt up", [0xB8]),
      ("its own right Ctrl", [0xE0, 0x1D]), ("its own right Ctrl up", [0xE0, 0x9D]),
      ("its own Up arrow", [0xE0, 0x48, 0xE0, 0xC8]),
      ("its own Pause", [0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5]))


def got_of(md):
    return [[s[1:] for s in md.seen if s[0] == who] for who in (False, True)]


def kept(pc, lost):
    """The PC's bytes without those the controller dropped."""
    return [c for i, c in enumerate(pc) if i not in lost]


def late(image):
    """A second byte held back, and an auxiliary byte in the way."""
    usb = USB[2][1]                                     # right Ctrl and Alt
    fails = 0
    # IBF stays set for 40 reads of the status; the pointing device calls last 300 steps
    for kind, length in (("ibf", 40), ("hold", 300)):
        runs = bad = race = 0
        first = ""
        for pc_name, pc in PC[:10]:
            # the second bytes' commands; a hold begins at the E0h's, before the drain looks
            for n in ((2, 4, 6, 8) if kind == "ibf" else (1, 3, 5, 7)):
                steps = Model(image, usb, (), 0, 0, (kind, n, length))
                steps.run()
                for at in range(1, steps.steps + 2):
                    md = Model(image, usb, pc, at, 3, (kind, n, length))
                    try:
                        md.run()
                        ok = got_of(md) == [expected(usb), expected(kept(pc, md.lost))]
                    except RuntimeError:
                        ok = False
                    runs += 1
                    race += md.overwritten
                    if not ok:
                        bad += 1
                        first = first or "%s at step %d, byte %d" % (pc_name, at, n)
        print("%-22s %6d runs, %5d wrong, %4d lost to the controller as before%s"
              % ("second byte late: " + kind, runs, bad, race, ("; first: " + first) if first else ""))
        fails += bool(bad)
    alone = Model(image, usb, (), 0, 0)
    alone.run()
    bad = 0
    for at in range(1, alone.steps + 2):
        md = Model(image, usb, (), 0, 0, aux=at)
        md.run()
        bad += got_of(md)[0] != expected(usb) or md.e0_read != usb.count(0xE0)
    print("%-22s %6d runs, %5d with an E0h sent again" % ("an auxiliary byte", alone.steps + 1, bad))
    return fails + bool(bad)


def pause(image):
    """A USB Pause key's six bytes all arrive, the BIOS holding E1h between them. A byte of the
    PC's keyboard among them is not guarded against."""
    usb = [0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5]
    md = Model(image, usb, (), 0, 0)
    md.run()
    bad = got_of(md)[0] != expected(usb) or bool(md.usb)
    print("%-22s %s" % ("a USB Pause alone", "wrong" if bad else "whole"))
    return int(bad)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--nasm", default="nasm")
    p.add_argument("--work", required=True)
    p.add_argument("--asm", default=str(ROOT / "src" / "dos" / "rdcudos.asm"))
    args = p.parse_args()
    image = build(args)
    fails = 0
    for usb_name, usb in USB:
        runs = bad = race = 0
        first = ""
        for pc_name, pc in PC:
            if usb_name == "a long scroll" and len(pc) > 1:
                continue
            for gap in ((1,) if len(pc) == 1 else (3, 60)):
                alone = Model(image, usb, (), 0, 0)
                alone.run()
                for at in range(1, alone.steps + 2):
                    md = Model(image, usb, pc, at, gap)
                    try:
                        md.run()
                        got = [[s[1:] for s in md.seen if s[0] == who] for who in (False, True)]
                        ok = got == [expected(usb), expected(kept(pc, md.lost))]
                    except RuntimeError:
                        ok = False
                    runs += 1
                    race += md.overwritten      # that byte is left out of what is expected
                    if not ok:
                        bad += 1
                        first = first or "%s at step %d, gap %d" % (pc_name, at, gap)
        sys.stdout.flush()
        print("%-22s %6d runs, %5d wrong, %4d lost to the controller as before%s"
              % (usb_name, runs, bad, race, ("; first: " + first) if first else ""))
        fails += bool(bad)
    fails += late(image) + pause(image)
    print("FAIL" if fails else "PASS")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
