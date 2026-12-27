#!/usr/bin/env python3
"""The shell's faster poll taken and released by itself (design record 0004, section 18.4),
the driver's own lines run on the 386 interpreter over a model of the RTC and the PIC masks."""
import argparse
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "boot"))
from rm386 import AX, CS, DX, SS, CPU, Halt  # noqa: E402

SEG = 0x1000
SENTINEL = 0xFFF0
HARNESS = """
bits 16
dw rdcu_rtc_auto, rdcu_rtc_end, rtc_settle, fp_auto, fp_mine, st_rtc_need
dw usb_rtcon, usb_rtcwant, win_on, rtc_let, st_fp_on, int70u, old70u
dw rdcu_rtc_own, rdcu_rtc_pie
win_on db 0
irq_kept db 0
irq_blk times 1024 db 0
IB_KEEP_CASC equ 0
st_fp_on dd 0
st_rtc_need dd 0
usb_rtcon db 0
usb_rtcwant db 1
usb_rtcb db 0
old70u dd 12345678h
int70u: ret
rtc_a_found db 0
rtc_b_found db 0
rtc_m_found db 0
rtc_c_found db 0
rtc_a_set db 0
rtc_let db 0
rtc_left db 0
rtc_snapw db 0
rtc_wait70 db 0
rst_on db 0
rtc_cond db 0
st_rtc_own dd 0
st_rtc_chain dd 0
e9_rtc0 db 0
e9_rtc2 db 0
e9_rtc4 db 0
e9_rtc5 db 0
rtc_log: ret
"""


def piece(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


class Machine(CPU):
    def __init__(self, code):
        super().__init__()
        self.s[CS], self.s[SS] = SEG, 0x3000
        self.mem[SEG << 4:(SEG << 4) + len(code)] = code
        self.cf, self.df, self.zf, self.iflag = 0, 0, 0, 1
        self.r[4] = 0x8000
        self.limit = 10000
        (self.auto, self.end, self.settle, self.a_auto, self.a_mine, self.a_need, self.a_on,
         self.a_want, self.a_win, self.a_let, self.a_fpon, self.a_int70,
         self.a_old, self.own, self.pie) = struct.unpack_from("<15H", code)
        # a BIOS's RTC: rate 6 set, no periodic interrupt, 24-hour; lines 8 and 2 masked
        self.cmos = {0x0A: 0x26, 0x0B: 0x02, 0x0C: 0, 0x0D: 0x80}
        self.index = 0x0D
        self.ports = {0x21: 0xBC, 0xA1: 0xFF}
        self.b_writes = 0
        self.wr(SS, 0, 16, 0)
        self.mem[0x70 * 4:0x70 * 4 + 4] = struct.pack("<HH", 0xAAAA, 0xBBBB)
        self.set(self.a_auto, 1, 8)

    def exec(self, op, width, rep):
        if op not in (0xE4, 0xE6, 0xEC, 0xEE):
            return super().exec(op, width, rep)
        port = self.f8() if op in (0xE4, 0xE6) else self.get(DX, 16)
        if op in (0xE4, 0xEC):
            if port == 0x71:
                assert not self.iflag
                v = self.cmos.get(self.index, 0)
            else:
                v = self.ports[port]
            self.put(AX, 8, v)
            return
        v = self.get(AX, 8)
        if port == 0x70:
            assert not self.iflag
            self.index = v & 0x7F
        elif port == 0x71:
            assert not self.iflag
            if self.index == 0x0B:
                self.b_writes += 1
            self.cmos[self.index] = v
        else:
            self.ports[port] = v

    def set(self, off, v, bits=8):
        self.wr(CS, off, bits, v)

    def var(self, off, bits=8):
        return self.rd(CS, off, bits)

    def tick(self, t):
        self.mem[0x46C:0x46E] = struct.pack("<H", t)

    def call(self, routine):
        regs, flags = self.r[:], self.iflag
        self.wr(CS, SENTINEL, 8, 0xF4)
        self.push(SENTINEL, 16)
        self.ip = routine
        try:
            self.run()
        except Halt:
            assert self.ip == 0 or self.ip == SENTINEL + 1
        assert self.r == regs and self.iflag == flags, "registers or IF not kept"

    def need(self, n):
        self.set(self.a_need, n, 32)
        self.call(self.auto)

    def on(self):
        return self.var(self.a_on), bool(self.cmos[0x0B] & 0x40)


def check(name, ok):
    if not ok:
        raise SystemExit("rtcauto: FAIL: " + name)
    check.n += 1


check.n = 0


def cases(code):
    found = (0x26, 0x02, 0xBC, 0xFF)

    def as_found(m):
        return (m.cmos[0x0A], m.cmos[0x0B], m.ports[0x21], m.ports[0xA1]) == found

    m = Machine(code)
    m.need(0)
    check("nothing polled, nothing touched", m.on() == (0, False) and as_found(m) and m.b_writes == 0)
    m.need(1)
    check("taken for a polled controller", m.on() == (1, True) and m.var(m.a_fpon, 32) == 1)
    check("line 8 and the cascade open", not m.ports[0xA1] & 1 and not m.ports[0x21] & 4)
    writes = m.b_writes
    m.need(1)
    check("not taken twice", m.b_writes == writes)
    m.need(0)
    check("released as found", m.on() == (0, False) and as_found(m) and m.var(m.a_fpon, 32) == 0)
    m.need(1)
    check("taken again after a release", m.on() == (1, True))

    m = Machine(code)
    m.cmos[0x0B] = 0x42                              # another program has the periodic interrupt
    m.tick(100)
    m.need(1)
    check("another's clock left alone", m.var(m.a_on) == 0 and m.b_writes == 0 and m.cmos[0x0B] == 0x42)
    m.cmos[0x0B] = 0x02
    m.tick(110)
    m.need(1)
    check("not asked again at once", m.on() == (0, False))
    m.tick(118)
    m.need(1)
    check("asked again a second later", m.on() == (1, True))

    for bit in (0x20, 0x10):                         # another's alarm, or update interrupt
        m = Machine(code)
        m.cmos[0x0B] |= bit
        m.need(1)
        check("not taken beside another's interrupt", m.on() == (0, False) and m.b_writes == 0)
        m = Machine(code)
        m.need(1)
        m.cmos[0x0B] |= bit                          # turned on while the driver has the clock
        m.ports[0xA1] &= ~1
        m.need(0)
        check("its way in stays open at the release", not m.ports[0xA1] & 1 and not m.ports[0x21] & 4)

    m = Machine(code)
    m.mem[0x4A0] = 1                                 # INT 15h 86h under way
    m.need(1)
    check("not taken during a BIOS wait", m.on() == (0, False) and m.b_writes == 0)

    m = Machine(code)
    m.need(1)
    m.cmos[0x0B] &= ~0x40                            # a program turned it off
    writes = m.b_writes
    m.need(1)
    check("the program keeps it, seen with no interrupt left", m.on() == (0, False) and m.b_writes == writes and
          m.index == 0x0D)
    m.need(0)
    check("released without writing over it", m.var(m.a_on) == 0 and m.b_writes == writes)

    m = Machine(code)
    m.tick(100)
    m.need(1)
    m.cmos[0x0B] &= ~0x40                            # a program turned it off, an interrupt still comes
    writes = m.b_writes
    m.iflag = 0                                      # as int70u runs
    m.call(m.own)
    m.call(m.pie)
    m.iflag = 1
    check("an interrupt gives the clock up", m.var(m.a_on) == 0 and m.var(m.a_mine) == 0 and
          m.b_writes == writes and not m.cmos[0x0B] & 0x40 and m.index == 0x0D)
    m.need(1)
    check("and it is not taken again at once", m.on() == (0, False))

    m = Machine(code)
    m.need(1)
    m.mem[0x4A0] = 1
    m.iflag = 0
    m.call(m.own)
    m.mem[0x4A0] = 0
    m.cmos[0x0B] &= ~0x40                            # the BIOS's handler ended its wait
    m.call(m.pie)
    check("a wait's end turns it on again", m.var(m.a_on) == 1 and m.cmos[0x0B] & 0x40)

    m = Machine(code)
    m.need(1)
    m.mem[0x4A0] = 1
    m.need(0)
    check("during a BIOS wait only the faster poll stops", m.on() == (0, True))
    m.mem[0x4A0] = 0
    m.cmos[0x0B] &= ~0x40                            # the BIOS's handler ends its wait
    m.need(1)
    check("taken again after the wait", m.on() == (1, True))
    m.need(0)
    check("and then put back as first found", as_found(m))

    m = Machine(code)
    m.need(1)
    m.mem[0x4A0] = 1
    m.need(0)
    m.mem[0x4A0] = 0
    m.cmos[0x0B] &= ~0x40                            # the BIOS's wait ended
    m.need(0)
    check("the rest put back after the BIOS wait", as_found(m) and m.var(m.a_mine) == 0)

    for windows in (False, True):
        m = Machine(code)
        m.need(1)
        m.mem[0x4A0] = 1
        m.need(0)
        m.mem[0x4A0] = 0
        m.cmos[0x0B] &= ~0x40
        m.call(m.settle if windows else m.end)
        check("nothing left behind at " + ("Windows' start" if windows else "a restart"), as_found(m))

    m = Machine(code)
    m.need(1)
    m.mem[0x4A0] = 1
    m.need(0)
    m.mem[0x4A0] = 0
    m.cmos[0x0B] = 0x42                              # the wait ended and another took the clock
    m.tick(100)
    m.need(1)
    check("a clock taken after the wait is left alone", m.var(m.a_mine) == 0 and m.var(m.a_on) == 0)

    m = Machine(code)
    m.need(1)
    m.cmos[0x0B] &= ~0x40                            # a program turned it off, then a restart
    writes = m.b_writes
    m.call(m.end)
    check("a restart writes nothing over that program", m.b_writes == writes and m.var(m.a_on) == 0)

    m = Machine(code)
    m.need(1)
    m.mem[0x4A0] = 1
    m.ports[0x21] |= 4                               # a controller's hand-over masked the cascade
    m.need(0)
    check("a BIOS wait keeps the cascade open", not m.ports[0x21] & 4)
    m.ports[0x21] |= 4                               # a hand-over after the release
    m.call(m.settle)
    check("and it is opened again while the wait runs", not m.ports[0x21] & 4)

    m = Machine(code)
    m.need(1)
    m.mem[0x4A0] = 1
    m.need(0)
    m.tick(100)
    m.need(1)                                        # asked again while the wait still runs
    m.mem[0x4A0] = 0
    m.cmos[0x0B] &= ~0x40
    m.need(0)
    check("an owed restore survives a refused asking", as_found(m))

    m = Machine(code)
    m.need(1)
    m.ports[0xA1] &= ~0x08                           # a controller's line 11 open beside the clock
    m.need(0)
    check("the cascade stays open for another line", not m.ports[0x21] & 4 and m.ports[0xA1] & 1)

    for flag, name in ((lambda m: m.a_win, "while Windows has the machine"),
                       (lambda m: m.a_let, "while the clock is Windows'")):
        m = Machine(code)
        m.set(flag(m), 1)
        m.need(1)
        check("nothing " + name, m.on() == (0, False) and m.b_writes == 0)

    m = Machine(code)
    m.set(m.a_auto, 0)
    m.need(1)
    check("nothing where it may not be taken", m.on() == (0, False) and m.b_writes == 0)

    for released in (False, True):
        m = Machine(code)
        m.need(1)
        if released:
            m.need(0)
        m.mem[0x70 * 4:0x70 * 4 + 4] = struct.pack("<HH", m.a_int70, SEG)
        m.call(m.end)
        check("a restart puts the clock back", m.on() == (0, False) and as_found(m))
        check("a restart takes INT 70h back", struct.unpack_from("<I", m.mem, 0x70 * 4)[0] == 0x12345678)
        m.need(1)
        check("a restart is final", m.on() == (0, False))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", type=Path, required=True)
    a = ap.parse_args()
    a.work.mkdir(parents=True, exist_ok=True)
    dos = Path(__file__).resolve().parents[2] / "src" / "dos"
    res = (dos / "rdcures.inc").read_bytes().replace(b"\r\n", b"\n")
    shell = (dos / "rdcudos.asm").read_bytes().replace(b"\r\n", b"\n")
    # the hooks that make the rules run: after each poll, and INT 70h at INIT
    check("do_poll calls the rules", b"\n        call rdcu_rtc_auto " in shell)
    check("INIT allows them", b"\n        mov byte [fp_auto], 1\n" in shell)
    check("Windows' start settles the clock", b"\n        call rtc_settle\n" in res)
    usbc = (dos / "rdcuusbc.c").read_bytes()
    check("the image says what it needs", b"shell->rtc_need = " in usbc)
    parts = [HARNESS.encode("ascii"),
             piece(shell, b"usb_rtc_on:\n", b"\n; ---"),
             piece(res, b"rtc_rd: out 70h, al", b"; int70u's last act"),
             piece(res, b"rdcu_rtc_own:\n", b"; before usb_rtc_on, with interrupts off"),
             piece(res, b"; before usb_rtc_on, with interrupts off", b"; at INIT, before usb_rtc_on"),
             piece(res, b"rdcu_rtc_stop:\n", b"; INT 15h's first act")]
    asm, out = a.work / "rtcauto.asm", a.work / "rtcauto.bin"
    asm.write_bytes(b"\n".join(parts))
    subprocess.run([a.nasm, "-f", "bin", "-o", out, asm], check=True)
    cases(out.read_bytes())
    print("rtcauto: %d checks, 0 failures" % check.n)


if __name__ == "__main__":
    main()
