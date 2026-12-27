#!/usr/bin/env python3
"""Measure record 0049 section 8 real-mode paths and report stack high-water."""

import argparse
from pathlib import Path
import re
import struct
import subprocess
from unittest.mock import patch

import mousrdr
import shellapi
from rm386 import AX, BX, CX, CS, SP


# Intel 80386 Programmer's Reference Manual, chapter 17, "Instruction
# Set", individual instruction Clocks columns. Use real-address mode,
# slowest applicable operand form, and the taken cost for conditional
# transfers. Some entries round up across forms (e.g. PUSH/POP and ALU
# memory destination). For control transfers allow 15 additional clocks
# for the manual's +m term (maximum 386 instruction length), including
# transfers where the destination is outside the sample. String formulas
# charge the executed repeat count.
# These are instruction-table bounds, excluding bus wait states, alignment
# penalties, refresh, prefetch effects and code in external handlers.
CLOCKS = {}
for clocks, names in (
    (2, "clc cld cli stc sti cbw cwde cwd cdq nop"),
    (3, "lahf sahf"),
    (5, "xchg"),  # Memory exchange, the slowest form in the 386 table.
    (6, "cmp test movsx movzx lea"),
    (6, "mov not neg inc dec smsw"),
    (7, "adc add and or sbb sub xor"),
    (8, "sar shl shr sal rcl rcr rol ror shld shrd push pop pushf popf"),
    (9, "jmp"),
    (11, "les lds loop loope loopne jcxz ret"),
    (12, "call"),
    (18, "pushad pusha retf"),
    (24, "popad popa"),
    (22, "iret"),
    (37, "int"),
    (20, "in out"),
    (42, "imul mul"),
    (46, "div idiv"),
    (7, "movsb movsw movsd stosb stosw stosd lodsb lodsw lodsd"),
):
    CLOCKS.update(dict.fromkeys(names.split(), clocks))

# REP MOVS: 5 + 4n, REP STOS: 5 + 4n (rounded up across string forms).
REPEAT = dict.fromkeys("movsb movsw movsd stosb stosw stosd".split(), (5, 4))
JCC = frozenset("jo jno jc jnc jb jnb jae jnae je jz jne jnz jbe ja jna jnbe js jns jp jnp jpe jpo jl jge jle jg jnl jnge jng jnle".split())


class Trace:
    """Keep the fixture CPU and record its retired instructions and SP writes."""

    trace = None
    fetched = None

    def f8(self):
        value = super().f8()
        if self.fetched is not None:
            self.fetched.append(value)
        return value

    def put(self, reg, size, value):
        super().put(reg, size, value)
        if self.fetched is not None and reg == SP and size >= 16:
            self.low_sp = min(self.low_sp, self.get(SP, 16))

    def step(self):
        if self.trace is None:
            return super().step()
        position = self.s[CS], self.ip
        if self.start is not None:
            if position != self.start:
                return super().step()
            self.start = None
        sp = self.get(SP, 16)
        iflag, cx = self.iflag, self.get(CX, 16)
        self.low_sp = sp
        self.fetched = bytearray()
        try:
            super().step()
            # The shell fixture handles byte PIC I/O without fetching it.
            code = bytes(self.fetched) or bytes(self.mem[(position[0] << 4) + position[1]:
                                                        (position[0] << 4) + position[1] + 2])
        finally:
            self.fetched = None
        self.trace.append((code, iflag, self.iflag, sp, self.low_sp, cx - self.get(CX, 16)))

    def measure(self, entry, action, *, frame=0):
        self.trace = []
        self.start = entry
        steps = self.steps
        try:
            action()
            assert self.trace and self.start is None, "entry was not executed"
            # The shell fixture takes its synthetic INT in a direct step
            # outside CPU.run. The interrupt frame is already on the stack.
            assert len(self.trace) == self.steps - steps, "untraced retirement"
            entry_sp = self.trace[0][3]
            assert self.get(SP, 16) == entry_sp + frame, "unbalanced stack"
            return self.trace, entry_sp, frame
        finally:
            self.trace = None


class ShellCPU(Trace, shellapi.HmaCpu):
    pass


class MouseCPU(Trace, mousrdr.ReaderCPU):
    pass


def decode(ndisasm, work, readings):
    # Decode the exact bytes fetched by the fixtures. Packed instructions
    # need no origin because the timing table charges all taken branches.
    codes = sorted({row[0] for _, (trace, _, _) in readings for row in trace})
    binary = work / "timing.bin"
    binary.write_bytes(b"".join(codes))
    listing = subprocess.check_output([ndisasm, "-b", "16", str(binary)], text=True)
    result = {}
    # Long encodings continue on an indented "-hex" line.
    listing = re.sub(r"(?m)^(\w+\s+)(\w+)( +[^\n]+)\n +-(\w+)$",
                     r"\1\2\4\3", listing)
    lines = iter(listing.splitlines())
    offset = 0
    for code in codes:
        line = next(lines)
        address, encoded, asm = line.split(maxsplit=2)
        assert int(address, 16) == offset and bytes.fromhex(encoded) == code, line
        offset += len(code)
        tokens = asm.split()
        while tokens[0] in ("cs", "ss", "ds", "es", "o16", "o32"):
            tokens.pop(0)
        repeat = tokens[0] in ("rep", "repe", "repne", "repnz", "repz")
        mnemonic = tokens[1] if repeat else tokens[0]
        if repeat:
            result[code] = REPEAT[mnemonic]
        else:
            # Distinguish the far memory call from the near forms.
            cost = 17 if mnemonic == "call" and "far" in tokens else (
                7 if mnemonic in JCC else CLOCKS[mnemonic])
            transfers = ("call", "jmp", "loop", "loope", "loopne", "jcxz",
                         "ret", "retf", "iret", "int")
            result[code] = cost + (15 if mnemonic in JCC or mnemonic in transfers else 0), 0
    assert next(lines, None) is None
    return result


def totals(reading, costs):
    trace, entry_sp, frame = reading
    instructions = clocks = max_insns = max_clocks = 0
    for code, before, after, _, _, repeat in trace:
        # Include CLI at the opening edge and the restoring instruction at
        # the closing edge. A clear IRET to the caller ends observation.
        if not before or not after:
            base, each = costs[code]
            assert not each or repeat >= 0
            instructions += 1
            clocks += base + each * repeat
            max_insns = max(max_insns, instructions)
            max_clocks = max(max_clocks, clocks)
        if after:
            instructions = clocks = 0
    low = min(row[4] for row in trace)
    return max_insns, max_clocks, entry_sp, low, entry_sp - low, frame


def shell_readings(code, symbols):
    seg, base = shellapi.PTR_SHELL, shellapi.PTR_BASE

    def addr(name):
        return base + symbols[name]

    def fresh(aux=True):
        cpu = shellapi.fixture_cpu(code)
        cpu.limit = 20000
        cpu.__class__ = ShellCPU
        cpu.ptr_entries = tuple(symbols[name] for name in ("rdcu_int2f", "api_req", "api_ptr"))
        cpu.mem[addr("mx_id")] = 0xC0
        cpu.mem[addr("core_ok")] = 1
        struct.pack_into("<I", cpu.mem, addr("drv_lin"), base)
        shellapi.near(cpu, symbols["api_bounds"])
        # The relay fixture seeds the post-INIT state because no COMMIT
        # entry is available. The subsequent transitions execute shell code.
        cpu.mem[ptr + 108] = cpu.mem[ptr + shellapi.PTR_AUX] = int(aux)
        cpu.mem[ptr + 105] = 5
        # Start near the BIOS tick wrap to exercise wrapped deadlines.
        struct.pack_into("<I", cpu.mem, 0x46C, 0x1800A8)
        return cpu

    def call(cpu, name=None, status=0, **kwargs):
        def invoke():
            ax, _, _ = shellapi.pointer_call(cpu, **kwargs)
            assert ax == status, (name, kwargs, ax)

        if name is None:
            invoke()
            return None
        reading = cpu.measure((seg, symbols["rdcu_int2f"]), invoke, frame=6)
        assert all(not row[1] for row in reading[0]), name
        assert reading[0][-1][0] == b"\xcf", name
        return name, reading

    def live(claim=3):
        cpu = fresh()
        call(cpu, args=(2, 1, claim))
        return cpu

    def mailbox(cpu, op, name=None, payload=b"", **kwargs):
        return call(cpu, name, fn=0x92, args=(2, 1, op), payload=payload, **kwargs)

    def interrupt(cpu, vector, label, ax=0, bx=0, status=None):
        struct.pack_into("<HH", cpu.mem, 4 * vector, symbols[label], seg)
        cpu.ivt = True
        cpu.s[CS], cpu.ip = 0x5000, 0xFE
        cpu.mem[0x500FE:0x50100] = bytes((0xCD, vector))
        cpu.put(AX, 16, ax)
        cpu.put(BX, 16, bx)
        cpu.put(SP, 16, 0x1000)
        cpu.iflag = 1
        cpu.step()
        reading = cpu.measure((seg, symbols[label]), lambda: shellapi.run(cpu), frame=6)
        assert status is None or cpu.get(AX, 16) == status, (label, ax, bx)
        return reading

    ptr = addr("ptr_res")
    yield call(fresh(False), "REGISTER / standalone")
    yield call(fresh(), "REGISTER / initial claim", args=(2, 1, 3))
    cpu = live()
    mailbox(cpu, 0x104)
    struct.pack_into("<I", cpu.mem, 0x46C, 28)
    yield call(cpu, "REGISTER / expire and reclaim", args=(2, 1, 3))
    cpu = live()
    mailbox(cpu, 0x104)
    yield call(cpu, "WITHDRAW / live relay", fn=0x91, args=(2, 1, 0), payload=b"")

    cpu = live(1)
    report = bytearray(shellapi.PTR_REPORT)
    report[0:4] = bytes(4)
    report[4:8] = b"\x01\x00\xff\xff"
    report[11] = 3  # Absolute and producer overrun.
    yield mailbox(cpu, 0, "Op 0 / room", report)
    for seq in range(2, 5):
        struct.pack_into("<I", report, 12, seq)
        mailbox(cpu, 0, payload=report)
    # Reader change marks this entire prefix held-only, then op 0 evicts one.
    cpu.s[CS], cpu.iflag = seg, 0
    yield "Reader change / discard pending", cpu.measure(
        (seg, symbols["ptr_reader_change"]),
        lambda: shellapi.near(cpu, symbols["ptr_reader_change"]), frame=2)
    struct.pack_into("<I", report, 12, 5)
    yield mailbox(cpu, 0, "Op 0 / full with eviction", report)
    assert cpu.mem[ptr + 3] == 4 and cpu.mem[ptr + 4] == 1
    assert cpu.mem[ptr + 197] == 3  # RDCU_PTR_RES_HELD_ONLY
    yield mailbox(cpu, 1, "Op 1 / renew")

    cpu = live(1)
    yield mailbox(cpu, 0x104, "Op 4 / fresh start")
    yield mailbox(cpu, 0x104, "Op 4 / retry before read")
    yield mailbox(cpu, 0x102, "Op 2 / packet copy-back", b"DATA", output=b"\x0d\0\0\0")
    yield mailbox(cpu, 0x102, "Op 2 / empty", b"DATA")
    yield mailbox(cpu, 0x103, "Op 3 / close live relay")
    yield mailbox(cpu, 0x105, "Op 5 / acknowledge close")

    for guard in ("busy", "irq_onstk"):
        cpu = fresh()
        cpu.mem[addr(guard)] = 1
        yield call(cpu, "BUSY / " + guard, status=5, unread=("request", "payload"))
    yield call(fresh(), "Bad request span", status=9, request=(0x3000, 0xFFE1),
               write_request=False, unread=("request", "payload"))
    yield call(fresh(), "Bad payload span / copy-back", status=9, buf=0xA0000000,
               payload=b"", length=16, unread=("payload",))

    cpu = live()
    mailbox(cpu, 0x104)
    struct.pack_into("<I", cpu.mem, 0x46C, 28)
    cpu.s[CS], cpu.iflag = seg, 0
    yield "ptr_expire / source and relay", cpu.measure(
        (seg, symbols["ptr_expire"]), lambda: shellapi.near(cpu, symbols["ptr_expire"]), frame=2)
    assert cpu.mem[ptr + 70] == 0 and cpu.mem[ptr + 108] == 1

    cpu = live()
    mailbox(cpu, 0x104)
    struct.pack_into("<I", cpu.mem, 0x46C, 28)
    struct.pack_into("<HH", cpu.mem, addr("old08"), 0, 0x5100)
    cpu.mem[0x51000] = 0xCF              # Fixture predecessor, IRET only.
    struct.pack_into("<H", cpu.mem, addr("mq_flags"), 0x1000)              # Stale DOS reader; INT 33h is no longer ours.
    yield "INT 08h / fence and expire", interrupt(cpu, 8, "int08")
    assert cpu.mem[ptr + 70] == 0 and cpu.mem[ptr + 108] == 1

    cpu = live()
    mailbox(cpu, 0x104)
    yield "AL=03h / AUX acquire", interrupt(cpu, 0x2F, "rdcu_int2f", 0xC003, 12, 0)
    yield "AL=03h / AUX release", interrupt(cpu, 0x2F, "rdcu_int2f", 0xC003, 0, 0)

    cpu = fresh(False)
    # Same BIOS success stub as the shell fixture. Its instruction count
    # covers only the stub, so keep firmware paths in separate rows.
    cpu.mem[0x51030:0x51039] = bytes.fromhex("55 89 E5 83 66 06 FE 5D CF")
    struct.pack_into("<HH", cpu.mem, addr("old15"), 0x30, 0x5100)
    yield "AL=03h / BIOS acquire (stub)", interrupt(cpu, 0x2F, "rdcu_int2f", 0xC003, 12, 0)
    assert cpu.mem[addr("ps2_state")] == 1
    yield "AL=03h / BIOS release (stub)", interrupt(cpu, 0x2F, "rdcu_int2f", 0xC003, 0, 0)
    assert cpu.mem[addr("ps2_state")] == 0

    cpu = fresh(False)
    struct.pack_into("<HH", cpu.mem, 0x33 * 4, symbols["int33"], seg)
    struct.pack_into("<H", cpu.mem, addr("mq_flags"), 0x1000)
    cpu.mem[addr("mb_flags")] = 0x71
    struct.pack_into("<HH", cpu.mem, addr("mb_absx"), 0x1234, 0x5678)
    cpu.iflag = 1
    yield "DOS reader / snapshot and clear", cpu.measure(
        (seg, symbols["m33_pull"]), lambda: shellapi.near(cpu, symbols["m33_pull"]), frame=2)
    assert cpu.mem[addr("mb_flags")] & 0x71 == 0

    cpu = fresh(False)
    cpu.mem[addr("ps2_state")] = 1
    cpu.mem[ptr + 105:ptr + 108] = b"\1\2\0"
    cpu.mem[addr("mb_btn")] = 3
    cpu.mem[addr("mb_flags")] = 1
    struct.pack_into("<HH", cpu.mem, addr("mb_absx"), 100, 65500)
    cpu.s[CS], cpu.ip = seg, symbols["ps2_cb"]
    cpu.put(SP, 16, 0x1000)
    cpu.iflag = 1
    for word in (0x3D, 255, 255, 0, 0x5000, 0x100):
        cpu.push(word, 16)
    yield "BIOS callback / mask OR and motion", cpu.measure(
        (seg, symbols["ps2_cb"]), lambda: shellapi.run(cpu), frame=4)
    assert cpu.mem[addr("mb_btn")] == 7


def mouse_readings(image):
    for scenario in ("idle", "busy nested tick", "absolute and wheel",
                     "latched press and wheel", "wheel timeout with absolute"):
        reader = mousrdr.Reader(image)
        cpu = reader.cpu
        cpu.__class__ = MouseCPU
        reader.local("hwnd_wheel", 5)
        reader.local("postmsg", mousrdr.CODE << 16 | reader.labels["wheel_post"], 32)
        reader.enable()
        cpu.iflag = 1
        if scenario == "busy nested tick":
            reader.publish(dx=3)
            reader.nest = True
        elif scenario in ("absolute and wheel", "wheel timeout with absolute"):
            reader.publish()
            reader.box(11, 1)
            reader.box(12, 0x2345, 16)
            reader.box(14, 0xFEDC, 16)
            if scenario == "wheel timeout with absolute":
                reader.local("ack_n", 1, 8)
                reader.local("w_ticks", 36)
            else:
                reader.box(8, 0xFE)
        elif scenario == "latched press and wheel":
            reader.publish(held=3, dx=17)
            reader.publish(held=0)
            reader.box(8, 0xFE)
        reading = cpu.measure(reader.vector, reader.tick, frame=6)
        assert reader.chains == (2 if scenario == "busy nested tick" else 1)
        if scenario == "wheel timeout with absolute":
            assert cpu.rd(mousrdr.DS, reader.labels["ack_n"], 8) == 0
        yield "Timer08 / " + scenario, reading


def timer_snapshot(reading):
    # For the absolute/wheel case the wheel watchdog has no pending ACK.
    # The first PUSHF/CLI after the predecessor is therefore the snapshot.
    trace = reading[0]
    start = next(i for i, row in enumerate(trace) if row[0] == b"\xfa")
    assert trace[start - 1][0] == b"\x9c"
    end = next(i for i in range(start + 1, len(trace)) if trace[i][0] == b"\x9d")
    window = trace[start - 1:end + 1]
    assert all(not row[1] for row in window)
    return "Timer08 / snapshot window", (window, window[0][3], 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--ndisasm", required=True)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--obj", required=True, type=Path, help="generated DOS assembly includes")
    parser.add_argument("--contract", required=True)
    parser.add_argument("--settings-count", type=int, required=True)
    parser.add_argument("--timer-baseline", type=Path,
                        help="source root with the pre-0049 mouse assembly and API include")
    args = parser.parse_args()

    shell_work = args.work / "shell"
    shell_work.mkdir(parents=True, exist_ok=True)
    shell = shellapi.assemble_shell(args, shell_work, 1)
    shell_rows = list(shell_readings(*shell))
    baseline_rows = []
    with patch.object(mousrdr, "ENTRY", mousrdr.ENTRY + ["ack_n", "w_ticks"]):
        mouse = mousrdr.assemble(args.nasm, args.work / "mouse")
        mouse_rows = list(mouse_readings(mouse))
        if args.timer_baseline:
            # Reuse exactly the same Windows and BIOS fixture for the old reader.
            with patch.object(mousrdr, "REPO", args.timer_baseline.resolve()):
                baseline = mousrdr.assemble(args.nasm, args.work / "mouse-base")
            baseline_rows = list(mouse_readings(baseline))
    absolute_reading = dict(mouse_rows)["Timer08 / absolute and wheel"]
    mouse_rows.append(timer_snapshot(absolute_reading))
    costs = decode(args.ndisasm, args.work, shell_rows + mouse_rows + baseline_rows)
    print("DRAFT - Record 0049 section 8, real-mode host fixture")
    print("Clock bounds use the Intel 80386 instruction table. REP counts as one instruction.")
    print("Each row covers the seeded path, with separate maxima for instructions and clocks.")
    print("SP is measured at entry. Stack high-water excludes the outer entry frame.")
    print("Frame is 6 for INT, 2 for near return, 4 for far return (BIOS args also excluded).")
    print(f'{"Case":39} {"IF-off insns":>12} {"386DX bound":>12} {"Entry SP":>8} '
          f'{"Min SP":>8} {"Stack B":>7} {"Frame B":>7}')
    for rows, budget in ((shell_rows, 64), (mouse_rows, 24)):
        peak = 0
        for name, reading in rows:
            insns, clocks, entry, low, stack, frame = totals(reading, costs)
            peak = max(peak, stack)
            print(f"{name:39} {insns:12d} {clocks:12d} {entry:08X} {low:08X} {stack:7d} {frame:7d}")
        print(f"  Entry-relative stack maximum {peak} B, record 0049 incremental budget {budget} B")
    print("INIT AUX COMMIT: no reachable implementation in the shell fixture.")
    print("Image: no 32-bit instruction-level reading. Stack against 128 B remains unmeasured.")
    print("  publish_winhid: up to four records, per record 16 byte-copy iterations and")
    print("  up to 16 byte-comparison iterations on the equal-sequence branch.")
    print("  At most four report commits and one final aggregate-mask reconciliation.")
    print("  The surrounding poll also has queue-space-limited packet and key drains.")
    print("Timer08 totals include fixture delivery/chain stubs and the nested frame where used.")
    print("The Timer08 snapshot adds 4 B at its own peak (saved FLAGS and the reader_box")
    print("return address). Delivery also adds a 2 B send_event return address.")
    if baseline_rows:
        print("Timer08 paired baseline, entry-relative stack in bytes")
        print(f'{"Case":39} {"Before":>7} {"Current":>7} {"Delta":>7}')
        increments = []
        for (name, old), (_, new) in zip(baseline_rows, mouse_rows[:-1]):
            before = totals(old, costs)[4]
            current = totals(new, costs)[4]
            increments.append(current - before)
            print(f"{name:39} {before:7d} {current:7d} {current - before:+7d}")
        print(f"  Maximum measured Timer08 increment {max(increments):+d} B, budget 24 B")
    else:
        print("The full Timer08 incremental high-water needs a matched pre-0049 baseline.")
    print("Stack maxima are entry-relative, including pre-existing code in those paths.")
    print("External handler bodies, actual producer stacks and INT 74h nesting are unmeasured.")


if __name__ == "__main__":
    main()
