#!/usr/bin/env python3
"""rstunhook.py - the host test of rdcu_rst_unhook (src/dos/rdcures.inc), which at INT 19h
puts back every far pointer to a handler of RDCUDOS.SYS in DOS's memory (design record
0019).

    python rstunhook.py --nasm NASM --work DIR

The routine, its table and the lines' stubs of rdcuirqs.inc are cut from the sources,
assembled by NASM with a stub of the names they use, and run on tests/boot/rm386.py's
interpreter of the 386's real mode. Memory is given the vectors as they are with MS-DOS's
stacks, copies of the driver's vectors at even and odd addresses, and pointers that only
look like the driver's. Then the altered copies, each of which must fail. Test code, not a
driver of this project; written new in rdc-usb-dos."""

import argparse
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "boot"))
import rm386  # noqa: E402

REPO = HERE.parents[1]
DOS = REPO / "src" / "dos"
BASE = 0x40                     # the driver's segment; DOS's memory is 16 KB
STACK = 0x3000                  # beyond it
TOP_KB = 16
HOOKS = ("int14", "int16", "int28", "int13", "int33", "int15", "int74", "int09",
         "rdcu_int2f", "rdcu_int19", "int13s", "int08", "int70u")
OLDS = ("old14", "old16", "old28", "old13", "old33", "old15", "old74", "old09",
        "old2f", "old19", "old13s", "old08", "old70u")
NAMES = HOOKS + OLDS + ("win_on", "rdcu_rst_unhook", "irq_kept", "irq_stubs", "lines_old", "irqs0",
                        "e9_rs6", "e9_str", "e9_hex2", "e9_chr", "image_end")
VECTOR = dict(zip(HOOKS, (0x14, 0x16, 0x28, 0x13, 0x33, 0x15, 0x74, 0x09, 0x2F, 0x19, 0x13,
                          0x08, 0x70)))


def text_of(name):
    return (DOS / name).read_text(encoding="ascii")


def cut(text, first, last):
    a = text.index(first)
    return text[a:text.index(last, a)]


def source(edit=None):
    unhook = cut(text_of("rdcures.inc"), "rst_vecs: ", "; -----")
    irqs = text_of("rdcuirqs.inc")
    stubs = cut(irqs, "%macro IRQSTUB 1", "; BX = the line")
    equates = "\n".join(line for line in irqs.split("\n")
                        if re.match(r"I[BL]_\w+\s+equ\s", line))
    if edit == (None, None):
        unhook = unhook.replace(" + 8000h,", ",").replace("        sub ax, 8000h\n", "")
    elif edit:
        old, new = edit
        assert unhook.count(old) == 1, old
        unhook = unhook.replace(old, new)
    return "\n".join(
        ["        cpu 386", "        bits 16", "        org 0", "        dw " + ", ".join(NAMES),
         equates]
        + ["%s:  iret\n        times 3 nop" % n for n in HOOKS] + ["%s  dd 0" % n for n in OLDS]
        + ["irq_kept db 0", "win_on db 0", "irq_common: ret", "irq_blk: times 1200 db 0",
           "lines_old equ irq_blk + IB_LINE + IL_OLD", "e9_rs6 db 0", "e9_rs8 db 0",
           "e9_crlf db 0", "e9_str: ret", "e9_hex2: ret", "e9_chr: ret", unhook, stubs,
           "image_end:", ""])


class Case:
    def __init__(self, image, kept=1, segment=BASE, top=TOP_KB):
        self.base = segment
        self.at = {n: image[2 * i] | image[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        c = self.c = rm386.CPU()
        c.limit = 4000000
        c.mem[self.base * 16:self.base * 16 + len(image)] = image
        self.free = (self.base * 16 + len(image) + 0x1F) & ~0xF
        c.mem[0x413:0x415] = top.to_bytes(2, "little")
        c.mem[self.base * 16 + self.at["irq_kept"]] = kept
        self.lines = 0
        c.calls[(self.base, self.at["e9_str"])] = self.said
        for n in ("e9_hex2", "e9_chr"):
            c.calls[(self.base, self.at[n])] = lambda cpu: None
        c.stops[(self.base, 0xFFFE)] = "return"
        for i, n in enumerate(HOOKS):
            self.old(n, 0xF0001000 + i)
            self.put(VECTOR[n] * 4, self.ours(n))
        # INT 13h is hooked twice: the first hook found the second one's
        self.old("int13", self.ours("int13s"))
        self.old("int13s", 0x00700774)
        self.put(0x13 * 4, self.ours("int13"))
        for i in range(16):
            self.put(self.base * 16 + self.at["lines_old"] + 32 * i, 0xF0002000 + i)
        self.put(self.base * 16 + self.at["lines_old"] + 32 * 16, 0xF0002FFF)    # no line's

    def said(self, cpu):
        self.lines += cpu.get(rm386.SI, 16) == self.at["e9_rs6"]

    def put(self, at, v):
        self.c.mem[at:at + 4] = v.to_bytes(4, "little")

    def get(self, at):
        return int.from_bytes(self.c.mem[at:at + 4], "little")

    def ours(self, name):
        return self.base << 16 | self.at[name]

    def stub(self, line):
        at = self.base * 16 + self.at["irq_stubs"] + 2 * line
        return self.base << 16 | self.c.mem[at] | self.c.mem[at + 1] << 8

    def old(self, name, v):
        self.put(self.base * 16 + self.at[OLDS[HOOKS.index(name)]], v)

    def found(self, name):
        return self.get(self.base * 16 + self.at[OLDS[HOOKS.index(name)]])

    def run(self):
        """The routine called with every register known; what it does not give back."""
        c = self.c
        c.s = [0x5555, self.base, STACK, 0x1234, 0, 0]
        for r in range(8):
            c.put(r, 32, 0x11110000 + 0x101 * r)
        c.put(rm386.SP, 16, 0x0800)
        c.iflag, c.df, c.cf = 1, 1, 1
        c.push(0xFFFE, 16)
        c.ip = self.at["rdcu_rst_unhook"]
        try:
            c.run()
        except rm386.Stop as e:
            if str(e) != "return":
                raise AssertionError("stopped: %s" % e)
        assert [c.get(r, 32) for r in range(8) if r != rm386.SP] == \
            [0x11110000 + 0x101 * r for r in range(8) if r != rm386.SP], "a register is changed"
        assert c.get(rm386.SP, 16) == 0x0800, "the stack is not balanced"
        assert c.s[0] == 0x5555 and c.s[3] == 0x1234, "a segment register is changed"
        assert (c.iflag, c.df, c.cf) == (1, 1, 1), "the flags are changed"


def vectors(image):
    """Every vector goes back, INT 13h through both of its hooks."""
    t = Case(image)
    t.run()
    for i, n in enumerate(HOOKS):
        want = 0x00700774 if n in ("int13", "int13s") else 0xF0001000 + i
        assert t.get(VECTOR[n] * 4) == want, "INT %02Xh is not put back" % VECTOR[n]
    assert t.lines >= len(HOOKS) - 1, "a pointer put back without its line"


def stacks(image):
    """MS-DOS's stacks hold INT 08h, 09h, 74h and 70h: the vectors are theirs and stay, the
    copies they and DOS's INT 19h keep go back, at even and odd addresses."""
    t = Case(image)
    copies = {}
    for i, n in enumerate(("int08", "int09", "int74", "int70u")):
        t.put(VECTOR[n] * 4, 0x02000010 + i)
        for at in (t.free + 0x20 * i, t.free + 0x105 + 0x0B * i):
            t.put(at, t.ours(n))
            copies[at] = n
    t.run()
    for i, n in enumerate(("int08", "int09", "int74", "int70u")):
        assert t.get(VECTOR[n] * 4) == 0x02000010 + i, "the stacks' own vector is changed"
    for at, n in copies.items():
        assert t.get(at) == t.found(n), "a copy of INT %02Xh is left" % VECTOR[n]


def lines(image):
    """The controllers' lines: each stub's copy goes back to what that line's vector was."""
    t = Case(image)
    for i in range(16):
        t.put(t.free + 7 * i, t.stub(i))
    t.run()
    for i in range(16):
        assert t.get(t.free + 7 * i) == 0xF0002000 + i, "line %d's copy is left" % i


def lines_gone(image):
    """Without /IRQ the lines' part is not resident: nothing of it is read or taken."""
    t = Case(image, kept=0)
    t.put(t.free, t.stub(10))
    want = t.get(t.free)
    t.run()
    assert t.get(t.free) == want, "a line's pointer is changed with the lines not resident"


def foreign(image):
    """What only looks like a handler of ours stays: another segment, an offset beside an
    entry, one inside a stub or beyond the last, a later program's vector."""
    t = Case(image)
    o = t.at
    keep = [(BASE + 1) << 16 | o["int08"], (BASE - 1) << 16 | o["int09"],
            BASE << 16 | (o["int08"] + 1), BASE << 16 | (o["int14"] - 1),
            t.stub(3) + 1, t.stub(15) + (t.stub(1) - t.stub(0)), t.stub(0) - 1,
            BASE << 16 | o["old08"], 0x12340000 | o["int08"]]
    for i, v in enumerate(keep):
        t.put(t.free + 6 * i, v)
    t.put(0x16 * 4, 0x15000100)
    before = bytes(t.c.mem[t.free:TOP_KB * 1024])
    t.run()
    assert bytes(t.c.mem[t.free:TOP_KB * 1024]) == before, "a foreign pointer is changed"
    assert t.get(0x16 * 4) == 0x15000100, "a later program's vector is changed"


def bounds(image):
    """The last pointer that lies whole below the last paragraph's end goes back; one that
    reaches into the BIOS's data, and that data, stay."""
    t = Case(image)
    top = TOP_KB * 1024
    t.put(top - 20, t.ours("int08"))
    t.put(top + 4, t.ours("int08"))
    t.put(top - 2, t.ours("int09"))
    t.run()
    assert t.get(top - 20) == t.found("int08"), "the last pointer is left"
    assert t.get(top - 2) == t.ours("int09"), "a pointer that reaches beyond is changed"
    assert t.get(top + 4) == t.ours("int08"), "the BIOS's data is changed"


def nothing_found(image):
    """A vector that was 0 is 0 again, and a handler that found itself ends the search all
    the same."""
    t = Case(image)
    t.old("int33", 0)
    t.old("int70u", t.ours("int70u"))
    t.run()
    assert t.get(0x33 * 4) == 0, "INT 33h is not 0 again"
    assert t.get(0x70 * 4) == t.ours("int70u"), "INT 70h is changed"


def windows(image):
    """In a DOS box of enhanced mode the vectors go back and no other memory is written."""
    t = Case(image)
    t.c.mem[BASE * 16 + t.at["win_on"]] = 1
    t.put(t.free, t.ours("int08"))
    t.put(0x3FE, t.ours("int08"))       # half of it in the BIOS's data
    t.put(0x202, t.ours("int08"))       # and halves of two vectors
    two = bytes(t.c.mem[0x200:0x208])
    before = bytes(t.c.mem[0x400:TOP_KB * 1024])
    t.run()
    assert t.get(0x08 * 4) == t.found("int08"), "INT 08h is not put back"
    assert bytes(t.c.mem[0x400:TOP_KB * 1024]) == before, "memory of every box is written"
    assert bytes(t.c.mem[0x200:0x208]) == two, "two vectors of others are changed"


def own_table(image):
    """At a segment equal to the offset of an old vector no row of the table is taken for a
    pointer: a copy behind the driver goes back all the same."""
    for i, n in enumerate(HOOKS):
        k = 2 * (len(HOOKS) + i)
        at = image[k] | image[k + 1] << 8
        top = (at * 16 + len(image)) // 1024 + 2
        t = Case(image, segment=at, top=top)
        t.put(t.free + 0x20, t.ours(n))
        t.run()
        want = t.found("int13s") if n == "int13" else t.found(n)
        assert t.get(t.free + 0x20) == want, "the copy of %s behind the driver is left" % n


CASES = (vectors, stacks, lines, lines_gone, foreign, bounds, nothing_found, windows, own_table)
ALTERED = (
    # what is undone, the text, what replaces it, the case that must fail
    ("INT 08h is not in the table", "                dw int08 + 8000h, old08\n", "", vectors),
    ("INT 70h is not in the table", "                dw int70u + 8000h, old70u\n", "", stacks),
    ("the vectors alone", "        cmp bx, bp\n", "        cmp bx, 40h\n", stacks),
    ("even addresses alone", "        jns .byte\n",
     "        dec di\n        jns .byte\n", stacks),
    ("the lines are left out", "        cmp byte [irq_kept], 0\n        je .next\n",
     "        jmp .next\n", lines),
    ("every line takes line 0's vector", "        shl ax, 5\n", "        xor ax, ax\n", lines),
    ("the lines' part read where it is not resident",
     "        cmp byte [irq_kept], 0\n        je .next\n", "", lines_gone),
    ("the segment is not compared", "        cmp [es:di+2], ax\n        jne .next\n", "", foreign),
    ("a place inside a stub is taken", "        test dx, dx\n        jnz .next\n", "", foreign),
    ("a stub beyond the last is taken", "        cmp ax, 16\n        jae .next\n", "", foreign),
    ("the BIOS's data is searched", "        dec bp ", "        inc bp ", bounds),
    ("a vector that was 0 is left", "        cmp eax, [es:di] ",
     "        test eax, eax\n        jz .next\n        cmp eax, [es:di] ", nothing_found),
    ("a pointer over the end of the vectors", "        test di, 3                      ; whole vectors alone\n        jnz .next\n", "", windows),
    ("Windows is not asked", "        cmp byte [win_on], 0\n        je .para\n        mov bp, 40h\n", "",
     windows),
    ("a pointer that found itself is taken for ever",
     "        cmp eax, [es:di]                ; found itself: left, not for ever\n"
     "        je .next\n", "", nothing_found),
    ("one hook of INT 13h is put back, not both", "        jmp .byte ", "        jmp .next ", vectors),
    ("the rows are pointers themselves", None, None, own_table),
    ("a register is lost", "        popad\n", "        add sp, 32\n", vectors),
)


def assemble(nasm, work, name, edit=None):
    asm, out = work / (name + ".asm"), work / (name + ".bin")
    asm.write_text(source(edit), encoding="ascii")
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
    image = assemble(args.nasm, args.work, "rstunhook")
    failed = 0
    for case in CASES:
        bad = attempt(case, image)
        failed += bad is not None
        print("rstunhook: %s: %s" % (case.__name__, bad or "ok"))
    for i, (name, old, new, case) in enumerate(ALTERED):
        bad = attempt(case, assemble(args.nasm, args.work, "copy-%02d" % i, (old, new)))
        failed += bad is None
        print("rstunhook copy %s: %s" % (name, "rejected by %s: %s" % (case.__name__, bad)
                                         if bad else "NOT rejected"))
    print("rstunhook: %d cases, %d altered copies, %d failures" % (len(CASES), len(ALTERED), failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
