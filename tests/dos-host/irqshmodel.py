#!/usr/bin/env python3
"""Run the assembled DOS IRQ stubs against PCI and PIC port models."""
import argparse
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "boot"))
from rm386 import AX, BX, CS, DX, ES, SP, SS, CPU, Halt  # noqa: E402

HARNESS = """
bits 16
%define RDCU_API_V09 0
dw rdcu_irq_hook, rdcu_irq_shletgo, irq_blk, req_dos, callcore, old, irq_stubs, peer_eoi, irq_used
dw irq_pci.present, st_irq0, unsafe, irq_n, rdcu_rtc_stop, ho_owed, rdcu_timed
st_irq0 dd 0AABBCCDDh
unsafe db 0
irq_kept db 1
irq_pend db 0
usb_rtcon db 1
rtc_left db 0
rtc_a_set db 0
rtc_a_found db 0
rtc_m_found db 1
rtc_c_found db 4
rtc_b_found db 0
e9_rtc5 db 0
e9_rtc2 db 0
rtc_wr:
rtc_rd:
rtc_idx:
rtc_log: ret
usb_rtc_off:
        mov byte [cs:usb_rtcon], 0
        ret
peer_eoi db 0
busy db 0
irq_onstk db 0
irq_ss dw 0
irq_sp dw 0
req_dos dd 0
req_i13 dd 0
have_tsc db 0
st_khz dd 0
st_last times 16 dd 0
RDCU_E_TIMER equ 2
RDCU_TA_START equ 6
RDCU_TA_SER equ 12
L_STOP_GEN equ -12
stop_run db 0
stop_gen dw 0
ho_owed db 0
rst_on db 0
st_calls times 16 dd 0
st_refused dd 0
st_t0 dd 0
st_thr1 dd 0
st_thr5 dd 0
st_total dq 0
st_long1 times 16 dd 0
st_long5 times 16 dd 0
st_max times 16 dd 0
rdcu_log_max:
rdcu_rst_gate:
e9_str:
e9_dec: ret
dos_safe:
        cmp byte [cs:unsafe], 1
        cmc
        ret
kq_drain: ret
callcore: hlt
vcpi_pmentry dd 0                       ; the gate's check of a monitor's hand-over (shellapi.py)
old:    cmp byte [cs:peer_eoi], 0
        je .ret
        push ax
        mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
.ret:   iret
times 1024 db 0
irq_stack_top:
%include "rdcuirqs.inc"
%include "rtcstop.inc"
%include "timed.inc"
%include "gate.inc"
"""

SEG = 0x2000
SENTINEL = 0xFFFF
CFG_SAVE = 0x80001234
USB0, USB1, FOREIGN = 0x80002804, 0x80003004, 0x80003804
IMR, SLAVE_IMR = 0x21, 0xA1
LINE = 11
OPEN = {IMR: 0xB8, SLAVE_IMR: 0x86}
ACTIVE, BDF, GATED, KEEP_CASC, ADMITTED, HOLD_GATES, STOPPED = 528, 544, 560, 576, 580, 596, 612


class Machine(CPU):
    def __init__(self, code):
        super().__init__()
        self.s[CS], self.s[SS] = SEG, 0x3000
        self.mem[SEG << 4:(SEG << 4) + len(code)] = code
        self.r = [0x1234ABCD, 0x45671234, 0x89AB0007, 0x56785678,
                  0x0000FF00, 0xFFFFFFFF, 0x89ABCDEF, 0x87654321]
        self.cf, self.df, self.zf, self.iflag = 1, 1, 1, 0
        self.limit = 10000
        (self.hook, self.shletgo, self.block, self.req, self.entry,
         self.old, self.stubs, self.peer_eoi, irq_used, self.pci_present,
         self.tick, self.unsafe, self.allowance, self.rtc_stop, self.owed,
         self.timed) = struct.unpack_from("<16H", code)
        assert irq_used - self.block == 616 and code[self.block:self.block + 4] == b"UIR5"
        self.vec = 4 * (0x70 + LINE - 8)
        self.interrupt = self.block + 16 + LINE * 32
        self.ports = dict(OPEN)
        self.ports[0x20] = self.ports[0xA0] = 0
        self.cf8 = CFG_SAVE
        self.pci = {USB0: 0xF8000107, USB1: 0xF8000107, FOREIGN: 0xF8000103}
        self.writes = []
        self.fail_close = {}
        self.gates_pending_read = set()
        self.published = []
        self.pci_present_tests = []
        self.chain = 0
        self.answer = 0
        self.core_gives_up = False
        self.pic_isr = {0x20: 0, 0xA0: 0}
        self.read_isr = set()
        self.entries = []
        self.calls[(SEG, self.entry)] = self.call_image
        self.stub_flags = self.flags_word()
        self.stub_regs = self.r[:]
        self.set(4, 32, 1 << LINE)
        self.set(12, 32, 1 << LINE)
        self.set(ACTIVE + LINE, 8, 3)
        self.set(BDF, 16, 0x28)
        self.set(BDF + 2, 16, 0x30)
        self.set(KEEP_CASC, 32, 1)
        self.set(ADMITTED + LINE, 8, 3)
        self.ivt_vector(self.vec, self.old)
        self.run_near(self.hook)
        assert self.field(0, 8) == 2 and self.vector(self.vec) != (SEG << 16) | self.old
        self.wr(CS, self.interrupt, 8, 3)

    def wr(self, seg, off, bits, value):
        if seg == CS and off == getattr(self, "interrupt", -1) and bits == 8 and value == 6:
            assert not self.iflag
            self.published.append((self.writes[:], self.gates(GATED), self.gates(HOLD_GATES),
                                   self.field(1, 8), self.field(20), self.field(28)))
        super().wr(seg, off, bits, value)

    def gates(self, offset):
        return self.rd(CS, self.block + offset + LINE, 8)

    def exec(self, op, width, rep):
        if op not in (0xE4, 0xE6, 0xEC, 0xED, 0xEE, 0xEF):
            return super().exec(op, width, rep)
        port = self.f8() if op in (0xE4, 0xE6) else self.get(DX, 16)
        bits = width if op in (0xED, 0xEF) else 8
        if port in (0xCF8, 0xCFC):
            assert not self.iflag, "PCI configuration access must run with IF clear"
        if op in (0xE4, 0xEC, 0xED):
            if port == 0xCF8:
                assert bits == 32
                v = self.cf8
            elif port == 0xCFC:
                assert bits == 32
                v = self.pci.get(self.cf8, 0xFFFFFFFF)
                self.gates_pending_read.discard(self.cf8)
            elif port in self.read_isr:
                v = self.pic_isr[port]
            else:
                assert bits == 8
                v = self.ports[port]
            self.put(AX, bits, v)
        else:
            v = self.get(AX, bits)
            if port == 0xCF8:
                assert bits == 32
                self.cf8 = v
            elif port == 0xCFC:
                assert bits == 16 and self.cf8 in (USB0, USB1)
                failure = self.fail_close.get(self.cf8)
                if failure == "absent":
                    del self.pci[self.cf8]
                elif failure is None:
                    self.pci[self.cf8] = self.pci[self.cf8] & 0xFFFF0000 | v
                self.writes.append((self.cf8, v))
                if v & 0x0400:
                    self.gates_pending_read.add(self.cf8)
            else:
                assert bits == 8
                self.writes.append((port, v))
                if port in (IMR, SLAVE_IMR):
                    self.ports[port] = v
                if port in self.pic_isr:
                    if v == 0x0B:
                        self.read_isr.add(port)
                    elif v == 0x0A:
                        self.read_isr.discard(port)
                    elif v & 0xF8 == 0x60:
                        assert not self.gates_pending_read, "EOI preceded the Command readback"
                        self.pic_isr[port] &= ~(1 << (v & 7))
                    elif v == 0x20:
                        self.pic_isr[port] &= self.pic_isr[port] - 1

    def set(self, offset, bits, value):
        self.wr(CS, self.block + offset, bits, value)

    def field(self, offset, bits=32):
        return self.rd(CS, self.interrupt + offset, bits)

    def field_set(self, offset, bits, value):
        self.wr(CS, self.interrupt + offset, bits, value)

    def ivt_vector(self, offset, handler):
        self.wr(ES, offset, 32, (SEG << 16) | handler)

    def vector(self, offset):
        return self.rd(ES, offset, 32)

    def finish(self, carry=None):
        try:
            self.run()
        except Halt:
            assert self.ip == 0
        mask = ~1 if carry is not None else ~0
        assert self.r == self.stub_regs and self.flags_word() & mask == self.stub_flags & mask
        assert self.cf8 == CFG_SAVE

    def run_near(self, routine, carry=None):
        self.wr(CS, SENTINEL, 8, 0xF4)
        self.push(SENTINEL, 16)
        self.ip = routine
        self.finish(carry)

    def call_image(self, cpu):
        assert not cpu.iflag, "core entered with IF set"
        assert cpu.get(AX, 32) == 2, "shell entered a non-timer service"
        arg = cpu.get(BX, 32)
        self.entries.append((arg, self.pic_isr[0xA0]))
        is_irq = (arg & 0xFF) == 9
        if is_irq and self.core_gives_up:
            self.wr(CS, self.interrupt, 8, 4)
            self.pci[USB0] |= 0x400
            self.pci[USB1] |= 0x400
        cpu.put(AX, 32, self.answer if is_irq else 0)

    def deliver(self, line=LINE, outer_slave=0):
        self.writes.clear()
        self.pci_present_tests.clear()
        self.gates_pending_read.clear()
        self.chain = 0
        self.entries.clear()
        if line == LINE:
            assert not self.pic_isr[0xA0] & 8 and not self.pic_isr[0x20] & 4
            self.pic_isr[0xA0] |= 8 | outer_slave
            self.pic_isr[0x20] |= 4
        self.wr(CS, self.peer_eoi, 8, int(bool(self.pci[FOREIGN] & 0x80000)))
        self.wr(CS, SENTINEL, 8, 0xF4)
        self.push(self.flags_word(), 16)
        self.push(SEG, 16)
        self.push(SENTINEL, 16)
        self.ip = self.rd(CS, self.stubs + 2 * line, 16)
        while self.ip != SENTINEL:
            if self.ip == self.pci_present:
                self.pci_present_tests.append(self.cf8)
            if self.ip == self.old:
                assert self.cf8 == CFG_SAVE and self.flags_word() == self.stub_flags
                assert self.r[:SP] == self.stub_regs[:SP] and self.r[SP + 1:] == self.stub_regs[SP + 1:]
                assert self.rd(SS, self.r[SP], 16) == SENTINEL
                self.chain += 1
            if self.ip == self.entry:
                self.call_image(self)
                self.ip = self.pop(16)
            else:
                self.step()
            assert self.steps < self.limit
        self.finish()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--include-dir", type=Path, default=Path(__file__).resolve().parents[2] / "src" / "dos")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    asm, out = (args.work / name for name in ("irqsh.asm", "irqsh.bin"))
    asm.write_bytes(HARNESS.replace("\n", "\r\n").encode("ascii"))
    dos = Path(__file__).resolve().parents[2] / "src" / "dos"
    resident = args.include_dir / "rdcures.inc"
    if not resident.is_file():
        resident = dos / resident.name
    text = resident.read_bytes()
    start = text.index(b"rdcu_rtc_stop:")
    end = text.index(b"; a restart is seen:", start)
    (args.work / "rtcstop.inc").write_bytes(text[start:end])
    start = text.index(b"\nrdcu_timed:") + 1
    end = text.index(b"; The faster poll", start)
    (args.work / "timed.inc").write_bytes(text[start:end])
    gate = (dos / "rdcuwin.inc").read_bytes()
    start = gate.index(b"ho_on ")
    end = gate.index(b"\r\n", gate.index(b"e9_g4           db"))
    (args.work / "gate.inc").write_bytes(gate[start:end] + b"\r\n")
    subprocess.run([args.nasm, "-f", "bin", "-I", str(args.include_dir) + "/", "-I", str(args.work) + "/", "-o", out, asm], check=True)
    code = out.read_bytes()
    eoi = [(0xA0, 0x20), (0x20, 0x20)]
    slave_eoi = [(0xA0, 0x63), (0xA0, 0x0B), (0xA0, 0x0A)]
    specific_eoi = slave_eoi + [(0x20, 0x62)]

    m = Machine(code)
    m.pci[FOREIGN] |= 0x80000
    m.pci[USB0] |= 0x80400              # pending behind INTx disable
    m.wr(CS, m.req, 32, 1)
    m.deliver()
    assert m.chain == 1 and m.writes == eoi and m.field(0, 8) == 3

    m = Machine(code)
    m.answer = 32
    m.pci[USB1] |= 0x80000
    m.pci[FOREIGN] |= 0x80000
    m.deliver()
    assert not m.chain and m.writes == eoi and m.field(16) == 0
    m.pci[USB1] &= ~0x80000
    m.deliver()
    assert m.chain == 1 and m.writes == eoi and m.field(16) == 1

    m = Machine(code)
    m.pci[USB1] |= 0x80000
    m.deliver()
    assert not m.chain and m.writes == specific_eoi and m.field(0, 8) == 3
    m.core_gives_up = True
    m.deliver()
    assert not m.chain and m.writes == specific_eoi and m.field(0, 8) == 4
    assert not any(m.pic_isr.values())

    for reason in (1, 2, 4, 8):
        m = Machine(code)
        m.pci[USB1] |= 0x80000
        m.pci[FOREIGN] |= 0x80000
        m.wr(CS, m.req, 32, int(reason == 1))
        m.wr(CS, m.unsafe, 8, int(reason == 2))
        m.wr(CS, m.allowance, 8, 4 if reason == 4 else 0)
        m.answer = 0xFFFFFFFF
        m.deliver()
        assert not m.chain and m.field(0, 8) == 6, "refusal did not hold shared delivery"
        assert m.field(1, 8) == reason and m.field(20) == 1 and m.field(28) == 0xAABBCCDD
        expected = [(USB0, 0x0507), (USB1, 0x0507)] + specific_eoi
        assert m.writes == expected, "shared hold did not send its specific EOI sequence"
        assert m.published[0][1:3] == (3, 3), "HELD published before gate ownership records"
        assert m.published == [(expected, 3, 3, reason, 1, 0xAABBCCDD)], "HELD published before gates or EOI"
        assert m.pci[USB1] == 0xF8080507 and m.pci[FOREIGN] == 0xF8080103
        assert not any(m.pic_isr.values())
        m.wr(CS, m.unsafe, 8, 1)
        m.wr(CS, m.tick, 32, 0xAABBCCDE)
        m.deliver()                    # the same peer assertion is still active
        assert m.chain == 1 and m.writes == eoi and m.field(16) == 1, "HELD peer did not chain on its own"
        assert m.field(20) == 1 and m.field(28) == 0xAABBCCDD and len(m.published) == 1
        if reason == 8:
            m.ivt_vector(m.vec, 0xABCD)   # a later handler owns the IVT slot
        m.field_set(0, 8, 5)
        m.field_set(1, 8, 0)
        m.field_set(28, 32, 0)
        m.set(STOPPED, 32, 1 << LINE)
        m.run_near(m.shletgo, carry=0)
        assert m.vector(m.vec) == (SEG << 16) | (0xABCD if reason == 8 else m.old)
        assert not m.cf and m.field(0, 8) == 5
        assert m.gates(GATED) == m.gates(HOLD_GATES) == 3
        assert all(m.ports[port] == OPEN[port] for port in OPEN)

    # A switch-on refusal stays outside ownership and is gated during a hold.
    m = Machine(code)
    m.set(ACTIVE + LINE, 8, 1)
    m.pci[USB1] |= 0x80000
    m.pci[FOREIGN] |= 0x80000
    m.wr(CS, m.req, 32, 1)
    m.deliver()
    assert m.chain == 1 and m.writes == eoi and m.field(0, 8) == 3
    m.pci[USB0] |= 0x80000
    m.deliver()
    assert not m.chain and m.field(0, 8) == 6
    assert m.writes == [(USB0, 0x0507), (USB1, 0x0507)] + specific_eoi, "hold missed an inactive admitted slot"
    assert m.gates(GATED) == m.gates(HOLD_GATES) == 3
    m.pci[USB1] &= ~0x0400
    m.wr(CS, m.tick, 32, 0xAABBCCDE)
    m.deliver()
    assert not m.chain and m.writes == [(USB1, 0x0507)] + specific_eoi, "HELD chained an RDC assertion"
    assert m.field(20) == 1 and m.field(28) == 0xAABBCCDD, "HELD RDC assertion renewed the deadline"

    for failure in ("ignored", "absent"):
        for renewed in (False, True):
            m = Machine(code)
            m.pci[USB0] |= 0x80000
            m.pci[FOREIGN] |= 0x80000
            m.wr(CS, m.req, 32, 1)
            if renewed:
                m.deliver()
                m.pci[USB0] &= ~0x0400
            m.fail_close[USB0] = failure
            m.deliver()
            expected = [(USB0, 0x0507)] + ([] if renewed else [(USB1, 0x0507)]) + eoi
            assert m.chain == 1 and m.writes == expected and m.field(0, 8) == 4, (
                "failed re-gate did not chain without an RDC EOI" if renewed else
                "failed first gate did not chain without an RDC EOI")
            assert m.field(1, 8) == 16 and m.field(20) == renewed and len(m.published) == renewed
            assert m.gates(GATED) == m.gates(HOLD_GATES) == (3 if renewed else 2)
            assert all(m.ports[port] == OPEN[port] for port in OPEN)
            m.deliver()
            assert m.chain == 1 and m.writes == eoi, "failed gate was retried by the stub"

    m = Machine(code)
    m.pci[USB1] |= 0x80000
    m.wr(CS, m.req, 32, 1)
    m.deliver(outer_slave=2)
    assert m.writes[-3:] == slave_eoi and m.pic_isr == {0xA0: 2, 0x20: 4}, "outer slave lost cascade service"

    # A disabled pin is not written or attributed to the hold, with or without a prior record.
    for recorded in (0, 2):
        m = Machine(code)
        m.pci[USB1] |= 0x400
        m.set(GATED + LINE, 8, recorded)
        m.pci[USB0] |= 0x80000
        m.wr(CS, m.req, 32, 1)
        m.deliver()
        assert m.writes == [(USB0, 0x0507)] + specific_eoi
        assert m.gates(GATED) == 3 and m.gates(HOLD_GATES) == 1

    # Ownership and hold must both take the absent branch and reach slot 1.
    for absent, present, gate in ((USB0, USB1, 2), (USB1, USB0, 1)):
        m = Machine(code)
        del m.pci[absent]
        m.pci[present] |= 0x80000
        m.wr(CS, m.req, 32, 1)
        m.deliver()
        assert not m.chain and m.field(0, 8) == 6 and m.field(1, 8) == 1
        assert m.writes == [(present, 0x0507)] + specific_eoi
        assert m.pci_present_tests == [present, present], "absent slot reached PCI Command/Status tests"
        assert m.gates(GATED) == m.gates(HOLD_GATES) == gate

    # RTC stop changes its own mask and keeps the held line, timestamp and cascade.
    m = Machine(code)
    m.pci[USB1] |= 0x80000
    m.wr(CS, m.req, 32, 1)
    m.deliver()
    m.writes.clear()
    # RTC stop's leading CMP precedes PUSHF.
    m.cf = m.zf = 0
    m.stub_flags = m.flags_word()
    m.run_near(m.rtc_stop)
    assert m.writes == [(SLAVE_IMR, OPEN[SLAVE_IMR] | 1)]
    assert m.ports[IMR] == OPEN[IMR]
    assert m.field(0, 8) == 6 and m.field(28) == 0xAABBCCDD and m.gates(HOLD_GATES) == 3

    for blocked in (True, False):
        m = Machine(code)
        m.field_set(0, 8, 7)
        m.pci[USB0] |= 0x80000
        m.fail_close[USB0] = "ignored"
        m.pci[FOREIGN] |= 0x80000
        m.answer = -1 if blocked else 0
        m.field_set(28, 32, 0xAABBCCDD)
        m.deliver()
        assert m.chain == 1 and m.writes == eoi, "unserviceable owed assertion did not chain without an RDC EOI"
        assert m.field(0, 8) == 7 and m.ports[SLAVE_IMR] == OPEN[SLAVE_IMR]
        m.wr(CS, m.tick, 32, 0xAABBCCDD + 18)
        m.deliver()
        assert m.chain == 1 and m.writes == [(SLAVE_IMR, OPEN[SLAVE_IMR] | 8)] + eoi and m.field(1, 8) == 32, (
            "owed interrupt did not mask its PIC input at the bound with image entry blocked")
        assert m.field(0, 8) == 7, "unserviceable owed assertion lost its owed state"

    m = Machine(code)
    early = 5
    early_vec = 4 * (8 + early)
    m.ivt_vector(early_vec, m.old)
    m.set(4, 32, 1 << early)
    m.run_near(m.hook)
    early_hook = m.vector(early_vec)
    late_hook = m.vector(m.vec)
    m.set(STOPPED, 32, 1 << early)
    m.run_near(m.shletgo, carry=1)
    assert m.cf and m.vector(early_vec) == early_hook and m.vector(m.vec) == late_hook, (
        "restart changed a vector before checking the veto")
    m.set(STOPPED, 32, (1 << early) | (1 << LINE))
    m.run_near(m.shletgo, carry=0)
    assert not m.cf and m.vector(early_vec) == m.vector(m.vec) == (SEG << 16) | m.old

    m = Machine(code)
    m.set(ACTIVE + LINE, 8, 1)
    m.iflag = 1
    m.stub_flags = m.flags_word()
    m.field_set(0, 8, 7)
    m.run_near(m.shletgo, carry=1)
    assert m.iflag and m.cf and m.field(3, 8), "restart disconnected an owed vector"
    assert m.vector(m.vec) != (SEG << 16) | m.old
    m.field_set(0, 8, 5)
    m.set(STOPPED, 32, 1 << LINE)
    m.run_near(m.shletgo, carry=0)
    assert m.iflag and not m.cf
    assert m.field(0, 8) == 5 and m.vector(m.vec) == (SEG << 16) | m.old
    assert not m.writes
    assert all(m.ports[port] == OPEN[port] for port in OPEN)

    m = Machine(code)
    m.deliver(7)
    assert not m.chain and m.writes == [(0x20, 0x0B), (0x20, 0x0A)]
    m.deliver(15)
    assert not m.chain and m.writes == [(0xA0, 0x0B), (0xA0, 0x0A), (0x20, 0x20)]
    check_stub_chaining_after_retake(code, eoi)

    for answer in (0, 32):
        m = Machine(code)
        m.field_set(0, 8, 7)
        m.field_set(28, 32, m.rd(CS, m.tick, 32))
        m.wr(CS, m.owed, 8, 1)        # Windows refused its stop and reopened the gate
        m.pci[USB0] |= 0x80000
        if not answer:
            m.pci[FOREIGN] |= 0x80000
        m.answer = answer
        m.deliver()
        assert m.entries == [((LINE << 8) | 9, 8)] and m.rd(CS, m.owed, 8) == 1, (
            "owed start ran on the IRQ stack before EOI or chain")
        assert m.chain == int(not answer), "owed IRQ kept its claim or chain result"
        assert m.writes == eoi, "the owed IRQ ended service in PIC order"
        m.put(AX, 32, 2)
        m.put(BX, 32, 0)
        m.push(SENTINEL, 16)
        m.ip = m.timed
        try:
            m.run()
        except Halt:
            assert m.ip == 0
        assert m.entries[1:] == [(6, 0), (0, 0)] and not m.rd(CS, m.owed, 8), (
            "the next ordinary timer call did not dispatch the start after IRQ service")
    for shared in (False, True):
        m = Machine(code)
        m.set(12, 32, (1 << LINE) if shared else 0)
        m.field_set(0, 8, 7)           # NONE failed just after LINE start
        m.field_set(1, 8, 0 if shared else 64)
        m.pci[USB0] |= 0x80400 if shared else 0x80000
        m.answer = 32
        m.pci[FOREIGN] |= 0x80000      # the saved vector ends chained deliveries in this model
        if shared:
            m.deliver()
            assert m.chain and not m.entries, "gated shared startup OWED entered the image"
            m.pci[USB0] &= ~0x400      # the uncontained pin still needs service
        m.deliver()
        assert not m.chain and m.entries == [((LINE << 8) | 9, 8)] and m.writes == eoi, (
            "shared startup OWED ignored an asserting pin" if shared else
            "exclusive startup OWED did not enter the image and end service")
        m.field_set(1, 8, 0)
        if not shared:
            m.ports[SLAVE_IMR] |= 8
            m.deliver()               # model a reflected IRQ after the stop masks the input
            assert m.chain and not m.entries, "exclusive stop OWED entered the image"
            m.ports[SLAVE_IMR] &= ~8
        m.field_set(0, 8, 2)           # the image proved NONE
        m.deliver()
        assert m.chain and not m.entries, "HOOKED admitted delivery before switch-on"
        m.field_set(0, 8, 3)
        m.deliver()
        assert not m.chain and len(m.entries) == 1 and m.writes == eoi, (
            "the rearmed startup stub did not serve the controller")

    m = Machine(code)
    m.field_set(0, 8, 5)               # image proved NONE after an OWED_MASKED stop
    m.set(STOPPED, 32, 1 << LINE)
    m.ports[IMR] |= 4                  # the image restored the slave input only
    m.run_near(m.shletgo, carry=0)
    assert not m.writes and m.ports[IMR] & 4 and m.ports[SLAVE_IMR] == OPEN[SLAVE_IMR], (
        "shell release reopened the stopped slave cascade")
    assert not m.field(3, 8) and m.vector(m.vec) == (SEG << 16) | m.old

    m = Machine(code)
    m.set(12, 32, 0)
    m.field_set(0, 8, 7)
    m.field_set(1, 8, 64)
    m.field_set(28, 32, 0xAABBCCDD)
    m.pci[FOREIGN] |= 0x80000          # the saved vector ends chained deliveries
    m.answer = 0
    for age in (17, 18):
        m.wr(CS, m.tick, 32, 0xAABBCCDD + age)
        m.deliver()
        masks = [(SLAVE_IMR, OPEN[SLAVE_IMR] | 8)] if age == 18 else []
        assert m.chain == 1 and m.field(16) == age - 16
        assert m.writes == masks + eoi, "exclusive unclaimed OWED did not mask at the hold bound"
        assert m.entries == [((LINE << 8) | 9, 8)] and m.field(0, 8) == 7
        assert m.field(1, 8) == (32 if age == 18 else 64), "exclusive unclaimed OWED did not mask at the hold bound"

    print("irqshmodel: 31 scenarios passed")


def check_stub_chaining_after_retake(code, eoi):
    # This scenario checks only stub chaining across the hand-set retake
    # states. irqmodel.c exercises the worker's controller drain.
    m = Machine(code)
    m.wr(CS, m.req, 32, 1)
    m.pci[USB0] |= 0x80000
    m.deliver()
    assert m.field(0, 8) == 6 and m.field(20) == 1
    m.wr(CS, m.req, 32, 0)
    m.wr(CS, m.interrupt + 1, 8, 0)
    m.wr(CS, m.interrupt + 28, 32, 0)
    m.wr(CS, m.interrupt, 8, 5)         # image handoff keeps the vector
    m.pci[USB0] &= ~0x80400             # proven stop releases the gates
    m.pci[USB1] &= ~0x400
    m.set(GATED + LINE, 8, 0)
    m.set(HOLD_GATES + LINE, 8, 0)
    m.pci[FOREIGN] |= 0x80000
    m.deliver()
    assert m.chain == 1 and m.writes == eoi and m.field(20) == 1
    m.pci[USB0] |= 0x80400              # gated startup leaves a pending cause
    m.pci[USB1] |= 0x400
    m.set(GATED + LINE, 8, 3)
    m.set(HOLD_GATES + LINE, 8, 3)
    m.wr(CS, m.interrupt, 8, 2)         # retake waiting for a gated drain
    m.deliver()
    assert m.chain == 1 and m.writes == eoi and m.field(20) == 1
    m.pci[USB0] &= ~0x80400             # drained startup cause, gate reopened
    m.pci[USB1] &= ~0x400
    m.set(GATED + LINE, 8, 0)
    m.set(HOLD_GATES + LINE, 8, 0)
    m.pci[FOREIGN] &= ~0x80000
    m.wr(CS, m.interrupt, 8, 3)
    m.pci[USB0] |= 0x80000              # fresh RDC cause after LIVE
    m.answer = 32
    m.deliver()
    assert not m.chain and m.writes == eoi and m.field(20) == 1
    assert all(m.ports[port] == OPEN[port] for port in OPEN)


if __name__ == "__main__":
    main()
