#!/usr/bin/env python3
"""Run the record 0049 mouse reader with real-mode instruction execution."""

import argparse
from pathlib import Path
import re
import struct
import subprocess
import sys
import unittest

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE.parent / "boot"))
from rm386 import CPU, Stop, AX, BX, CX, DX, DI, SP, CS, DS, ES, SS  # noqa: E402
REGS = (0, 1, 2, 3, 5, 6, 7)   # AX CX DX BX BP SI DI

CODE, BOX, STACK = 0x1000, 0x2000, 0x3000
LAP = 0x200             # RDCULAP.SYS's control block in BOX (design record 0058, section 7)
# src/include/rdcuapi.inc: the public block's fields this test fills, and the major version
PB_VERSION, PB_MOUSE, PB_MLAYOUT, API_MAJOR = 4, 10, 12, 0
ENTRY = ("Enable Disable Timer08 wheel_probe event predecessor later stop "
         "hwnd_wheel postmsg wheel_post rmregs as_on as_x as_y swallow latch mid_ww "
         "MouseCallback Irq12 BiosCallback vxd_stub vmd_stub bios74 ps2bios ps2_btn usb_btn "
         "MouseGetIntVect busy Disable q_len pend_wheel absmode enabled LapCallback lap_stub lap_btn").split()

# Flatten the DLL segments and redirect only the imported Windows entry points.
# DPMI selectors are represented by real-mode segments in the host fixture.
HARNESS = """
GetModuleHandle_ptr dw GetModuleHandle, DGROUP
GetProcAddress_ptr dw GetProcAddress, DGROUP
GetWinFlags_ptr dw GetWinFlags, DGROUP
GetVersion_ptr dw GetVersion, DGROUP
GetModuleHandle:
    xor ax, ax
    retf 4
GetProcAddress:
    xor ax, ax
    xor dx, dx
    retf 6
GetWinFlags:
    int 0F2h
    retf
GetVersion:
    mov ax, 0A03h
    retf
wheel_probe:
    call wheel_sync
    retf
event:
    int 0F0h
    retf
wheel_post:
    int 0F3h
    retf 10
vxd_stub:
    int 0F4h
    retf
vmd_stub:
    int 0F5h
    retf
lap_stub:
    int 0F7h
    retf
bios74:
    int 0F6h            ; the BIOS's IRQ 12 handler: the installed callback called
    add sp, 8
    iret
predecessor:
    int 0F1h
later:
    iret
stop:
    hlt
"""


def assemble(nasm, work, alter=None):
    source = (REPO / "src/mouse/rdcumous.asm").read_text(encoding="ascii")
    if alter:
        assert source.count(alter[0]) == 1, alter[0]
        source = source.replace(alter[0], alter[1])
    source = re.sub(r"(?m)^(segment|group|extern|global) .*\n|^\.\.start:\n", "", source)
    source = re.sub(r"call far (Get\w+)", r"call far [\1_ptr]", source)
    work.mkdir(parents=True, exist_ok=True)
    asm = work / "mousrdr.asm"
    binary = work / "mousrdr.bin"
    asm.write_text("bits 16\nDGROUP equ 1000h\ndw " + ", ".join(ENTRY) +
                   "\n" + source + HARNESS, encoding="ascii")
    subprocess.run([nasm, "-f", "bin", "-I", str(REPO / "src/include") + "/",
                    "-o", str(binary), str(asm)], check=True)
    return binary.read_bytes()


class ReaderCPU(CPU):
    def __init__(self):
        super().__init__()
        self.box_access = []

    def rd(self, seg, off, bits):
        if self.s[seg] == BOX:
            self.box_access.append(("read", off, self.iflag))
        return super().rd(seg, off, bits)

    def wr(self, seg, off, bits, value):
        if self.s[seg] == BOX:
            self.box_access.append(("write", off, self.iflag))
        super().wr(seg, off, bits, value)

    def exec(self, op, osz, rep):
        if op == 0xCA and osz == 16:    # RETF imm16, used by the Pascal entries
            count = self.f16()
            self.ip = self.pop(16)
            self.s[CS] = self.pop(16)
            self.put(SP, 16, self.get(SP, 16) + count)
        elif op in (0xE4, 0xE6):        # IN AL, imm8 and OUT imm8, AL: the PICs' masks
            port = self.f8()
            if op == 0xE4:
                self.put(0, 8, self.ports.get(port, 0xFF))
            else:
                self.ports[port] = self.get(0, 8)
        else:
            super().exec(op, osz, rep)


class Reader:
    def __init__(self, image, *, protected=False, present=True,
                 refuse=0, dpmi_carry=False, fail_hook=False):
        self.labels = dict(zip(ENTRY, struct.unpack_from("<" + "H" * len(ENTRY), image)))
        self.cpu = cpu = ReaderCPU()
        cpu.limit = 200000              # an altered copy that runs wild ends here, not minutes later
        cpu.s[CS] = cpu.s[DS] = CODE
        cpu.s[SS] = STACK
        cpu.put(SP, 16, 0xFFFE)
        cpu.mem[CODE << 4:(CODE << 4) + len(image)] = image
        cpu.stops[CODE, self.labels["stop"]] = "returned"
        cpu.ints.update({0x21: self.dos, 0x2F: self.multiplex, 0x31: self.dpmi,
                         0xF0: self.event, 0xF1: self.chain, 0xF2: self.winflags,
                         0xF3: self.wheel_post, 0x11: self.equipment, 0x15: self.pointing,
                         0xF4: self.vxd, 0xF5: self.vmd, 0xF6: self.bios_irq12, 0xF7: self.lap,
                         0x33: self.dos_driver})
        self.dos_there, self.int33, self.nest_mouse, self.seen74 = False, [], None, None
        self.event_if, self.post_if, self.vector_at_disable, self.masks_at, self.vmd_refuse = [], [], None, {}, False
        cpu.ports = {}
        self.enhanced, self.vxd_there, self.vxd_takes = False, False, True
        self.lap_answer, self.lap_calls = None, []
        self.equip, self.i15_fail, self.i15 = 0x0004, None, []
        self.vector74 = (CODE, self.labels["bios74"])
        self.callback15, self.callback_usb, self.vmd_calls, self.vxd_calls = None, None, [], []
        self.packet = (0, 0, 0)
        self.protected, self.present = protected, present
        # the multiplex ids that answer: RDCUDOS.SYS ("usb") or RDCULAP.SYS ("lap")
        self.drivers, self.lap_dx, self.mode_ids, self.asked = {0xC0: "usb"}, 0x0100, [], []
        self.usb_dx, self.usb_block = 1, 0
        self.lap_free = 0               # 1: RDCULAP.SYS leaves the PS/2 device; None: it does not say
        self.map_fails = False
        self.refuse, self.dpmi_carry, self.fail_hook = refuse, dpmi_carry, fail_hook
        self.vector = (CODE, self.labels["predecessor"])
        self.trace, self.events, self.posts = [], [], []
        self.chains = 0
        self.nest = False
        self.tick_on_hook = False
        self.tick_on_unhook = False
        self.install_access = None
        self.restore_access = None

    def local(self, name, value, bits=16):
        self.cpu.wr(DS, self.labels[name], bits, value)

    def box(self, offset, value=None, bits=8):
        cpu = self.cpu
        saved = cpu.s[ES]
        cpu.s[ES] = BOX
        try:
            if value is None:
                return CPU.rd(cpu, ES, offset, bits)
            CPU.wr(cpu, ES, offset, bits, value)
        finally:
            cpu.s[ES] = saved

    def run(self, label, *args):
        cpu = self.cpu
        sp = cpu.get(SP, 16)
        for arg in args:
            cpu.push(arg, 16)
        cpu.push(CODE, 16)
        cpu.push(self.labels["stop"], 16)
        cpu.s[CS], cpu.ip = CODE, self.labels[label]
        try:
            cpu.run()
        except Stop as exc:
            assert exc.why == "returned", exc.why
        assert cpu.get(SP, 16) == sp

    def interrupt(self):
        cpu = self.cpu
        cpu.push(cpu.flags_word(), 16)
        cpu.push(cpu.s[CS], 16)
        cpu.push(cpu.ip, 16)
        cpu.iflag = 0
        cpu.s[CS], cpu.ip = self.vector

    def tick(self):
        self.cpu.ip = self.labels["stop"]
        self.interrupt()
        try:
            self.cpu.run()
        except Stop as exc:
            assert exc.why == "returned", exc.why

    def enable(self):
        self.run("Enable", CODE, self.labels["event"])

    def disable(self):
        self.run("Disable")

    def event(self, cpu):
        self.events.append(tuple(cpu.get(reg, 16) for reg in (AX, BX, CX)))
        self.event_if.append(cpu.iflag)
        if getattr(self, "nest_disable", False) and self.nest_mouse:
            self.nest_disable = False
            packets, self.nest_mouse = self.nest_mouse, None
            saved = [cpu.get(r, 16) for r in REGS], list(cpu.s), cpu.ip, cpu.iflag
            stops = dict(cpu.stops)
            cpu.stops[CODE, self.labels["vxd_stub"]] = "nested"
            for packet in packets:
                self.nested_mouse(*packet)
            self.nested_disable()
            cpu.stops.clear()
            cpu.stops.update(stops)
            for r, v in zip(REGS, saved[0]):
                cpu.put(r, 16, v)
            cpu.s[:], cpu.ip, cpu.iflag = saved[1], saved[2], saved[3]
        if self.nest_mouse:
            packets, self.nest_mouse = self.nest_mouse, None
            saved = [cpu.get(r, 16) for r in REGS], list(cpu.s), cpu.ip, cpu.iflag
            stops = dict(cpu.stops)
            cpu.stops[CODE, self.labels["vxd_stub"]] = "nested"
            for packet in packets:
                self.nested_mouse(*packet)
            cpu.stops.clear()
            cpu.stops.update(stops)
            for r, v in zip(REGS, saved[0]):
                cpu.put(r, 16, v)
            cpu.s[:], cpu.ip, cpu.iflag = saved[1], saved[2], saved[3]
        if self.nest:
            self.nest = False
            self.box(4, 9, 16)
            self.box(10, (self.box(10) + 1) & 255)
            self.interrupt()

    def chain(self, cpu):
        self.chains += 1

    def wheel_post(self, cpu):
        self.post_if.append(cpu.iflag)
        sp = cpu.get(SP, 16)
        self.posts.append(tuple(cpu.rd(SS, sp + offset, 16) for offset in (12, 10, 8)))

    def winflags(self, cpu):
        cpu.put(AX, 16, int(self.protected))

    def equipment(self, cpu):
        cpu.put(AX, 16, self.equip)

    def pointing(self, cpu):
        ax, bx = cpu.get(AX, 16), cpu.get(BX, 16)
        self.i15.append((ax, bx))
        self.masks_at[ax] = cpu.ports.get(0x21)
        if ax == 0xC200 and not bx >> 8:
            self.vector_at_disable = self.vector74
            if getattr(self, "irq_at_disable", None):
                packet, self.irq_at_disable = self.irq_at_disable, None
                saved = [cpu.get(r, 16) for r in REGS], list(cpu.s), cpu.ip, cpu.iflag
                stops = dict(cpu.stops)
                cpu.stops[CODE, self.labels["vxd_stub"]] = "nested"
                self.nested_mouse(*packet)
                cpu.stops.clear()
                cpu.stops.update(stops)
                for r, v in zip(REGS, saved[0]):
                    cpu.put(r, 16, v)
                cpu.s[:], cpu.ip, cpu.iflag = saved[1], saved[2], saved[3]
        cpu.cf = int(ax == self.i15_fail)
        if ax == 0xC207:
            self.callback15 = (cpu.s[ES], bx) if cpu.s[ES] or bx else None
        cpu.put(AX, 16, 0x0300 if cpu.cf else 0)

    def dos_driver(self, cpu):
        ax = cpu.get(AX, 16)
        self.int33.append(ax)
        self.masks_at[ax] = cpu.ports.get(0x21)
        if ax == 0x15 and self.dos_there:
            cpu.put(BX, 16, 0x180)

    def vxd(self, cpu):
        ax = cpu.get(AX, 16)
        self.vxd_calls.append(ax)
        if ax == 1:
            self.callback_usb = (cpu.get(CX, 16), cpu.get(DX, 16))
            cpu.put(AX, 16, 0 if self.vxd_takes else 1)

    def lap(self, cpu):
        ax = cpu.get(AX, 16)
        self.lap_calls.append((ax, cpu.get(BX, 16) if ax == 1 else 0, len(self.i15)))
        if ax == 1:
            assert (cpu.get(CX, 16), cpu.get(DX, 16)) == (CODE, self.labels["LapCallback"])
        cpu.put(AX, 16, self.lap_answer if ax == 1 else 0)
        for reg in (BX, CX, DX):
            cpu.put(reg, 16, 0x5A5A)

    def pad(self, buttons, dx=0, dy=0, wheel=0, di=8, own=None):
        """one call of RDCULAP.386's: every button in CL, the pad's in CH"""
        cpu = self.cpu
        own = buttons if own is None else own
        for reg, value in ((AX, dx & 0xFFFF), (BX, dy & 0xFFFF), (CX, buttons | own << 8), (DX, wheel), (DI, di)):
            cpu.put(reg, 16, value)
        cpu.put(6, 16, 0)
        self.run("LapCallback")

    def vmd(self, cpu):
        self.vmd_calls.append((cpu.get(AX, 16), cpu.get(BX, 16)))
        cpu.cf = int(self.vmd_refuse)

    def bios_irq12(self, cpu):
        self.seen74 = tuple(cpu.get(r, 16) for r in REGS) + (cpu.s[DS], cpu.s[ES])
        self.seen_flags = cpu.flags_word()
        if self.callback15:
            status, x, y = self.packet
            for word in (status, x, y, 0):
                cpu.push(word, 16)
            cpu.push(cpu.s[CS], 16)
            cpu.push(cpu.ip, 16)
            cpu.s[CS], cpu.ip = self.callback15
        else:                                   # nothing installed: the add sp, 8 undone
            cpu.put(SP, 16, cpu.get(SP, 16) - 8)

    def mouse(self, status, x=0, y=0):
        """one PS/2 packet: IRQ 12 through whatever vector 74h holds"""
        self.packet = (status, x & 0xFF, y & 0xFF)
        cpu = self.cpu
        sp = cpu.get(SP, 16)
        cpu.ip = self.labels["stop"]
        cpu.push(cpu.flags_word(), 16)
        cpu.push(cpu.s[CS], 16)
        cpu.push(cpu.ip, 16)
        cpu.iflag = 0
        cpu.s[CS], cpu.ip = self.vector74
        try:
            cpu.run()
        except Stop as exc:
            assert exc.why == "returned", exc.why
        assert cpu.get(SP, 16) == sp

    def nested_mouse(self, status, x=0, y=0):
        """IRQ 12 while an event is being delivered"""
        self.packet = (status, x & 0xFF, y & 0xFF)
        cpu = self.cpu
        cpu.ip = self.labels["vxd_stub"]
        cpu.s[CS] = CODE
        cpu.push(cpu.flags_word(), 16)
        cpu.push(cpu.s[CS], 16)
        cpu.push(cpu.ip, 16)
        cpu.iflag = 0
        cpu.s[CS], cpu.ip = self.vector74
        try:
            cpu.run()
        except Stop as exc:
            assert exc.why == "nested", exc.why

    def nested_disable(self):
        cpu = self.cpu
        cpu.push(CODE, 16)
        cpu.push(self.labels["vxd_stub"], 16)
        cpu.s[CS], cpu.ip = CODE, self.labels["Disable"]
        try:
            cpu.run()
        except Stop as exc:
            assert exc.why == "nested", exc.why

    def usb(self, buttons, dx=0, dy=0, wheel=0, di=0):
        """one report of RDCUENH.386's callback"""
        cpu = self.cpu
        for reg, value in ((AX, dx & 0xFFFF), (BX, dy & 0xFFFF), (CX, buttons), (DX, wheel), (DI, di)):
            cpu.put(reg, 16, value)
        cpu.put(6, 16, 0)
        self.run("MouseCallback")

    def dos(self, cpu):
        ax = cpu.get(AX, 16)
        if ax == 0x3574:
            cpu.s[ES], bx = self.vector74
            cpu.put(BX, 16, bx)
            cpu.cf = 0
            return
        if ax == 0x2574:
            self.vector74 = (cpu.s[DS], cpu.get(DX, 16))
            cpu.cf = 0
            return
        assert ax in (0x3508, 0x2508), hex(ax)
        cpu.cf = 0
        if ax == 0x3508:
            cpu.s[ES], bx = self.vector
            cpu.put(BX, 16, bx)
            return
        target = (cpu.s[DS], cpu.get(DX, 16))
        installing = target == (CODE, self.labels["Timer08"])
        self.trace.append(("hook" if installing else "unhook", cpu.iflag))
        if installing and self.fail_hook:
            cpu.cf = 1
            return
        if not installing and self.tick_on_unhook:
            self.restore_access = len(cpu.box_access)
            self.interrupt()
        self.vector = target
        if installing and self.tick_on_hook:
            self.install_access = len(cpu.box_access)
            self.interrupt()

    def mode(self, bl, via, mux=0xC0):
        self.trace.append(("mode", bl, via))
        self.mode_ids.append(mux)
        at, bit = (LAP + 12, 0x1000) if self.drivers[mux] == "lap" else (self.usb_block, 0x2004)
        if bl == 0:
            self.box(at, 0, 16)
            return 0
        assert bl == 0x0C
        if not (self.dpmi_carry or self.refuse):
            self.box(at, bit, 16)
        return self.refuse

    def install_answer(self, request):
        """AX, BX, CX, DX, DI of function 00h on an id that answers, else None"""
        mux = request >> 8
        self.asked.append(mux)
        kind = self.drivers.get(mux) if self.present else None
        if kind == "usb":
            return 0xC0FF, 0x4452, 0x5543, self.usb_dx, 0
        if kind == "lap":
            return 0xC0FF, 0x4452, 0x504C, self.lap_dx, LAP
        return None

    def multiplex(self, cpu):
        ax = cpu.get(AX, 16)
        if ax == 0x1600:
            if self.enhanced:
                cpu.put(AX, 16, 0x0A03)
            return
        if ax == 0x1684:
            bx = cpu.get(BX, 16)
            label = {0x6D40: "vxd_stub" if self.vxd_there else None, 0x000C: "vmd_stub" if self.enhanced else None,
                     0x6D42: "lap_stub" if self.lap_answer is not None else None}[bx]
            cpu.s[ES] = CODE if label else 0
            cpu.put(DI, 16, self.labels[label] if label else 0)
            return
        if ax & 0xFF == 3 and ax >> 8 in self.drivers:
            cpu.put(AX, 16, self.mode(cpu.get(BX, 8), "direct", ax >> 8))
            if self.drivers[ax >> 8] == "lap" and self.lap_free is not None:
                cpu.put(CX, 16, self.lap_free)
        elif ax & 0xFF == 0:
            answer = self.install_answer(ax)
            if answer:
                for reg, value in zip((AX, BX, CX, DX, DI), answer):
                    cpu.put(reg, 16, value)
                cpu.s[ES] = BOX

    def dpmi(self, cpu):
        ax = cpu.get(AX, 16)
        cpu.cf = 0
        if ax == 0x0300:
            assert cpu.get(BX, 16) == 0x2F and cpu.get(CX, 16) == 0
            assert cpu.s[ES] == CODE and cpu.get(DI, 16) == self.labels["rmregs"]
            at = cpu.get(DI, 16)
            request = cpu.rd(ES, at + 0x1C, 32)
            if request & 0xFF == 0:
                answer = self.install_answer(request)
                if answer:
                    for offset, value in zip((0x1C, 0x10, 0x18, 0x14, 0), answer):
                        cpu.wr(ES, at + offset, 16, value)
                    cpu.wr(ES, at + 0x22, 16, BOX)
            elif request & 0xFF == 3 and request >> 8 in self.drivers:
                assert all(cpu.rd(ES, at + offset, 8) == 0 for offset in range(50)
                           if offset not in (0x10, 0x1C, 0x1D))
                bl = cpu.rd(ES, at + 0x10, 32)
                result = self.mode(bl, "dpmi", request >> 8)
                cpu.cf = int(self.dpmi_carry and bl != 0)
                cpu.wr(ES, at + 0x1C, 16, result)
                if self.drivers[request >> 8] == "lap" and self.lap_free is not None:
                    cpu.wr(ES, at + 0x18, 16, self.lap_free)
        elif ax == 0 and self.map_fails:
            cpu.cf = 1
        elif ax == 0:
            assert cpu.get(CX, 16) == 1
            cpu.put(AX, 16, BOX)
        elif ax == 7:
            assert cpu.get(BX, 16) == BOX
            assert (cpu.get(CX, 16) << 16 | cpu.get(DX, 16)) == BOX << 4
        elif ax == 8:
            assert cpu.get(BX, 16) == BOX
            assert (cpu.get(CX, 16), cpu.get(DX, 16)) == (0, 0xFFFF)
        elif ax == 1:
            assert cpu.get(BX, 16) == BOX
            self.trace.append(("free",))
        else:
            raise AssertionError(hex(ax))

    def publish(self, *, held=0, dx=0):
        self.box(4, (self.box(4, bits=16) + dx) & 0xFFFF, 16)
        self.box(11, self.box(11) | ((held & ~self.box(9) & 7) << 4))
        self.box(9, held)
        self.box(10, (self.box(10) + 1) & 255)


class MouseReaderTests(unittest.TestCase):
    def test_refused(self):
        for protected, result, carry in ((False, 1, False), (True, 1, False), (True, 0, True)):
            with self.subTest(protected=protected, result=result, carry=carry):
                r = Reader(self.image, protected=protected, refuse=result, dpmi_carry=carry)
                r.enable()
                r.disable()
                expected = [("mode", 12, "dpmi" if protected else "direct")]
                if protected:
                    expected.append(("free",))
                self.assertEqual(r.trace, expected)
                self.assertFalse(r.events)
                # Discovery can identify the legacy block before the mode call.
                self.assertTrue(all(offset in (0, 2) and op == "read"
                                    for op, offset, _ in r.cpu.box_access))

    def test_no_mailbox(self):
        for protected in (False, True):
            r = Reader(self.image, present=False, protected=protected)
            r.enable()
            r.disable()
            self.assertEqual(r.trace, [])

    def test_hook_failure(self):
        for protected in (False, True):
            via = "dpmi" if protected else "direct"
            r = Reader(self.image, protected=protected, fail_hook=True)
            previous = r.vector
            r.enable()
            r.disable()
            self.assertEqual(r.vector, previous)
            self.assertEqual([entry for entry in r.trace if entry[0] == "mode"],
                             [("mode", 12, via), ("mode", 0, via)])
            self.assertEqual(r.trace[-1], ("free",) if protected else ("mode", 0, via))

    def test_ticks_at_install_and_restore(self):
        for protected in (False, True):
            r = Reader(self.image, protected=protected)
            r.tick_on_hook = r.tick_on_unhook = True
            r.local("hwnd_wheel", 5)
            r.publish(dx=5)
            r.enable()
            self.assertEqual(r.chains, 1)
            self.assertEqual(r.events, [])
            self.assertEqual(r.box(4, bits=16), 5)
            self.assertEqual(r.box(2, bits=16), 1)
            self.assertEqual(r.cpu.box_access[r.install_access:],
                             [("read", 0, 0), ("read", 9, 0), ("read", 11, 0),
                              ("write", 11, 0), ("read", 0, 0),
                              ("read", 2, 0), ("write", 2, 0),
                              ("read", 2, 0), ("write", 2, 0)])
            r.disable()
            self.assertEqual(r.cpu.box_access[r.restore_access:], [])
            self.assertEqual(r.chains, 2)
            self.assertEqual(r.events, [])
            self.assertEqual(r.box(4, bits=16), 5)
            self.assertIn(("unhook", 0), r.trace)
            self.assertEqual(r.cpu.iflag, 1)

    def test_revoked_route(self):
        r = Reader(self.image, protected=True)
        r.enable()
        r.publish(held=1, dx=17)
        r.box(8, 2)
        r.box(0, 4, 16)                # Now only the DOS mailbox route is set.
        r.local("hwnd_wheel", 5)
        r.cpu.box_access.clear()
        r.run("wheel_probe")
        r.tick()
        self.assertEqual(r.cpu.box_access, [("read", 0, 0), ("read", 0, 0)])
        self.assertEqual(r.events, [])
        self.assertEqual((r.box(4, bits=16), r.box(8), r.box(11)), (17, 2, 16))
        self.assertEqual(r.box(2, bits=16), 0)

    def test_later_hook_is_overwritten(self):
        r = Reader(self.image)
        previous = r.vector
        r.enable()
        r.vector = CODE, r.labels["later"]
        r.disable()
        self.assertEqual(r.vector, previous)

    def test_nested_delivery(self):
        for protected in (False, True):
            r = Reader(self.image, protected=protected)
            r.enable()
            r.publish(dx=3)
            r.nest = True
            r.tick()
            self.assertEqual(r.chains, 2)
            self.assertEqual(r.events, [(1, 3, 0)])
            r.tick()
            self.assertEqual(r.events, [(1, 3, 0), (1, 9, 0)])

    def test_initial_held_and_final_ups(self):
        r = Reader(self.image)
        r.publish(held=3)             # Initial left and right, including stale press latches.
        r.enable()
        r.tick()
        r.publish(held=2)
        r.tick()
        r.publish(held=3)
        r.tick()
        r.local("as_on", 1, 8)
        r.local("as_x", 12)
        r.local("as_y", 14)
        r.local("mid_ww", 1, 8)
        r.local("swallow", 2, 8)
        r.local("latch", 2, 8)
        r.disable()                   # Only left ever reached the Windows callback.
        self.assertEqual(r.events, [(2, 0, 0), (4, 0, 0)])
        for name, bits in (("as_on", 8), ("as_x", 16), ("as_y", 16), ("mid_ww", 8),
                           ("swallow", 8), ("latch", 8)):
            self.assertEqual(r.cpu.rd(DS, r.labels[name], bits), 0, name)

    def test_initial_held_repress_between_ticks(self):
        for protected in (False, True):
            with self.subTest(protected=protected):
                r = Reader(self.image, protected=protected)
                r.publish(held=3)
                r.enable()
                r.publish(held=2)
                r.publish(held=3)
                r.tick()
                self.assertEqual(r.events, [(2, 0, 0)])
                r.publish(held=0)
                r.tick()
                self.assertEqual(r.events, [(2, 0, 0), (4, 0, 0)])

    def test_alias_motion_and_short_press(self):
        r = Reader(self.image)
        r.enable()
        r.publish()
        r.tick()
        seq = r.box(10)
        for i in range(256):
            r.publish(dx=7 if i == 0 else 0, held=1 if i == 0 else 0)
        self.assertEqual(r.box(10), seq)
        r.tick()
        r.tick()
        self.assertEqual(r.events, [(3, 7, 0), (4, 0, 0)])

    def test_pending_absolute_and_wheel_without_sequence_change(self):
        r = Reader(self.image)
        r.local("hwnd_wheel", 5)
        r.local("postmsg", CODE << 16 | r.labels["wheel_post"], 32)
        r.enable()
        r.box(8, 0xFE)
        r.box(11, 1)
        r.box(12, 0x2345, 16)
        r.box(14, 0xFEDC, 16)
        r.cpu.box_access.clear()
        r.tick()
        self.assertTrue(all(iflag == 0 for _, _, iflag in r.cpu.box_access))
        r.tick()
        self.assertEqual(r.events, [(0x8001, 0x2345, 0xFEDC)])
        self.assertEqual(r.posts, [(5, 0x7D3, 0xFFFE)])
        self.assertEqual((r.box(8), r.box(11)), (0, 0))

    def test_alias_held_release(self):
        r = Reader(self.image)
        r.enable()
        r.publish(held=1)
        r.tick()
        seq = r.box(10)
        for i in range(256):
            r.publish(held=int(i != 255))
        self.assertEqual(r.box(10), seq)
        self.assertEqual((r.box(4, bits=16), r.box(11)), (0, 0))
        r.tick()
        r.tick()
        self.assertEqual(r.events, [(2, 0, 0), (4, 0, 0)])


class DiscoveryTests(unittest.TestCase):
    """Which driver's mailbox is taken: RDCUDOS.SYS over all ids first, then RDCULAP.SYS."""

    def reader(self, drivers, protected, **opts):
        r = Reader(self.image, protected=protected, **opts)
        r.drivers = drivers
        return r

    def test_the_built_in_driver_alone(self):
        for protected in (False, True):
            r = self.reader({0xC3: "lap"}, protected)
            r.enable()
            self.assertEqual(r.mode_ids, [0xC3])
            self.assertEqual(r.asked, list(range(0xC0, 0x100)) + list(range(0xC0, 0xC4)))
            r.box(LAP + 304, 5, 16)             # mb_dx, mb_dy
            r.box(LAP + 306, 0xFFFE, 16)
            r.box(LAP + 309, 1)                 # mb_btn
            r.box(LAP + 311, 0x80 | 0x10)       # unread, button 1 pressed
            r.tick()
            self.assertEqual(r.events, [(1 | 2, 5, 0xFFFE)])
            self.assertEqual([r.box(LAP + at, bits=16) for at in (304, 306)], [0, 0])
            self.assertEqual(r.box(LAP + 311), 0)
            r.box(LAP + 309, 0)
            r.box(LAP + 311, 0x80)
            r.tick()
            self.assertEqual(r.events[1], (4, 0, 0))
            r.disable()
            self.assertEqual([entry[1] for entry in r.trace if entry[0] == "mode"], [12, 0])
            self.assertEqual(r.box(LAP + 12, bits=16), 0)
            self.assertEqual(r.trace[-1][0], "free" if protected else "mode")

    def test_an_unread_publication_with_nothing_in_it_is_taken(self):
        # the built-in driver publishes nothing more while its unread bit stands
        for protected in (False, True):
            r = self.reader({0xC0: "lap"}, protected)
            r.enable()
            r.box(LAP + 311, 0x80)
            r.tick()
            self.assertEqual(r.box(LAP + 311), 0)
            self.assertEqual(r.events, [])

    def test_the_built_in_driver_s_position_and_wheel_word(self):
        for protected in (False, True):
            r = self.reader({0xC0: "lap"}, protected)
            r.local("hwnd_wheel", 5)
            r.box(LAP + 302, 0x1234, 16)        # shirq, not the wheel word
            r.enable()
            self.assertEqual((r.box(LAP + 300, bits=16), r.box(LAP + 302, bits=16)), (1, 0x1234))
            r.box(LAP + 2042, 0x4000, 16)
            r.box(LAP + 2044, 0x8000, 16)
            r.box(LAP + 311, 0x81)
            r.tick()
            self.assertEqual(r.events, [(0x8001, 0x4000, 0x8000)])
            r.local("hwnd_wheel", 0)
            r.run("wheel_probe")
            self.assertEqual(r.box(LAP + 300, bits=16), 0)

    def test_the_built_in_mailbox_revoked(self):
        for protected in (False, True):
            r = self.reader({0xC0: "lap"}, protected)
            r.enable()
            self.assertEqual(r.mode_ids, [0xC0])
            r.box(LAP + 12, 0, 16)              # CBF_MBOX gone
            r.box(LAP + 304, 5, 16)
            r.box(LAP + 311, 0x80)
            r.tick()
            self.assertEqual(r.events, [])
            self.assertEqual(r.box(LAP + 304, bits=16), 5)

    def test_the_usb_driver_first_over_all_ids(self):
        for protected in (False, True):
            for drivers, taken in (({0xC0: "lap", 0xFF: "usb"}, 0xFF),
                                   ({0xC0: "usb", 0xC1: "lap"}, 0xC0)):
                r = self.reader(drivers, protected)
                r.enable()
                r.disable()
                self.assertEqual(r.mode_ids, [taken, taken])

    def test_a_usb_driver_that_refuses_is_not_replaced(self):
        for protected in (False, True):
            r = self.reader({0xC0: "lap", 0xC1: "usb"}, protected, refuse=1)
            r.enable()
            r.disable()
            self.assertEqual(r.mode_ids, [0xC1])
            self.assertFalse(r.events)

    def test_a_usb_driver_with_the_public_block(self):
        for protected in (False, True):
            r = self.reader({0xC0: "lap", 0xC1: "usb"}, protected)
            r.usb_dx = API_MAJOR << 8 | 9
            for offset, value in ((0, 0x4452), (2, 0x4243), (PB_VERSION, r.usb_dx),
                                  (PB_MLAYOUT, 1), (PB_MOUSE, 0x80)):
                r.box(offset, value, 16)
            r.usb_block = 0x80
            r.enable()
            self.assertEqual(r.mode_ids, [0xC1])
            r.box(0x80 + 4, 7, 16)
            r.tick()
            self.assertEqual(r.events, [(1, 7, 0)])

    def test_a_usb_driver_with_another_block_is_not_replaced(self):
        for protected in (False, True):
            r = self.reader({0xC0: "lap", 0xC1: "usb"}, protected)
            r.box(0, 0x4452, 16)                # RDCB this driver does not read
            r.box(2, 0x4243, 16)
            r.enable()
            r.disable()
            self.assertEqual(r.mode_ids, [])
            self.assertEqual(r.i15, [])         # nor the plain mouse read beside it
            self.assertEqual(r.asked, list(range(0xC0, 0x100)))

    def test_a_usb_driver_whose_block_is_not_mapped_is_not_replaced(self):
        r = self.reader({0xC0: "lap", 0xC1: "usb"}, True)
        r.map_fails = True
        r.enable()
        r.disable()
        self.assertEqual(r.mode_ids, [])
        self.assertEqual(r.asked, list(range(0xC0, 0x100)))

    def test_a_built_in_answer_of_another_version(self):
        for protected in (False, True):
            r = self.reader({0xC0: "lap"}, protected)
            r.lap_dx = 0x0200
            r.enable()
            r.disable()
            self.assertEqual((r.mode_ids, r.events), ([], []))
            self.assertEqual(r.asked, list(range(0xC0, 0x100)) * 2)

    def test_a_plain_mouse_by_the_bios(self):
        """No DOS driver, or the built-in one without a pad of its own: the BIOS's route."""
        steps = Ps2EnhancedTests.ENABLE
        for protected in (False, True):
            for drivers, free, taken in (({}, 0, True), ({0xC0: "lap"}, 1, True), ({0xC0: "lap"}, 0, False),
                                          ({0xC0: "lap"}, None, False), ({0xC0: "usb"}, 0, False)):
                with self.subTest(protected=protected, drivers=drivers, free=free):
                    r = self.reader(drivers, protected)
                    r.lap_free = free
                    r.enable()
                    self.assertEqual([ax for ax, _ in r.i15], steps if taken else [])
                    self.assertEqual(r.vmd_calls, [])
                    if taken:
                        r.mouse(0x08 | 1, 5, 3)
                        r.mouse(0x08)
                        self.assertEqual(r.events, [(3, 5, 0xFFFD), (4, 0, 0)])
                    r.disable()
                    self.assertEqual(r.vector74, (CODE, r.labels["bios74"]))
                    if taken:
                        self.assertIn((0xC200, 0), [(ax, bx >> 8) for ax, bx in r.i15])
        r = self.reader({0xC0: "usb"}, True, refuse=1)
        r.enable()
        self.assertEqual(r.i15, [])

    def test_the_plain_mouse_beside_the_mailbox(self):
        """The two sources hold their buttons apart, also one inside the other's delivery."""
        r = self.reader({0xC0: "lap"}, True)
        r.lap_free = 1
        r.enable()
        r.mouse(0x08 | 1)
        r.box(LAP + 304, 5, 16)
        r.box(LAP + 311, 0x80)
        r.tick()                                    # the mailbox's movement keeps the mouse's button
        r.mouse(0x08)
        self.assertEqual(r.events, [(2, 0, 0), (1, 5, 0), (4, 0, 0)])
        r.events = []
        r.box(LAP + 309, 1)
        r.box(LAP + 311, 0x90)
        r.nest_mouse = [(0x08, 2, 0)]
        r.tick()
        r.mouse(0x08, 1, 0)
        self.assertEqual(r.events, [(2, 0, 0), (1, 2, 0), (1, 1, 0)])

    def test_neither(self):
        for protected in (False, True):
            r = self.reader({}, protected)
            r.enable()
            r.disable()
            self.assertEqual(r.asked, list(range(0xC0, 0x100)) * 2)
            self.assertEqual(r.trace, [])


class BuiltInAnswerTests(unittest.TestCase):
    """What RDCULAP.SYS answers on INT 2Fh, its own lines run, is what the reader takes."""

    def test_the_installation_answer(self):
        source = (REPO / "src/builtin/dos/rdculap.asm").read_text(encoding="ascii")
        equates = "".join(line + "\n" for line in source.split("\n")
                          if re.match(r"HID_MX_\w+\s+equ", line))
        answer = source[source.index("\nint2f:\n"):]
        answer = answer[answer.index("        cmp al, 00h\n"):answer.index("\n.mailbox:\n")]
        assert answer.count("iret") == 1
        work = self.work / "answer"
        work.mkdir(parents=True, exist_ok=True)
        (work / "answer.asm").write_text(
            "bits 16\n" + equates + "int2f:\n" + answer.replace("iret", "hlt") +
            "\n.mailbox:\n        hlt\ncb:\n", encoding="ascii")
        subprocess.run([self.nasm, "-f", "bin", "-o", str(work / "answer.bin"),
                        str(work / "answer.asm")], check=True)
        code = (work / "answer.bin").read_bytes()
        answer_end = len(code) - 2      # the HLT in iret's place, before .mailbox's
        assert code[answer_end:] == b"\xf4\xf4"
        cpu = CPU()
        cpu.s[CS] = cpu.s[DS] = CODE
        cpu.s[SS] = STACK
        cpu.put(SP, 16, 0xFFFE)
        cpu.mem[CODE << 4:(CODE << 4) + len(code)] = code
        cpu.ip = 0
        for reg in (AX, BX, CX, DX, DI):
            cpu.put(reg, 16, 0)
        cpu.stops[CODE, answer_end] = "answered"
        with self.assertRaises(Stop):
            cpu.run()
        self.assertEqual(tuple(cpu.get(reg, 16) for reg in (BX, CX, DX, DI)),
                         (0x4452, 0x504C, 0x0100, len(code)))
        self.assertEqual((cpu.get(AX, 16) & 0xFF, cpu.s[ES]), (0xFF, CODE))


class Ps2EnhancedTests(unittest.TestCase):
    """386 enhanced mode: a PS/2 mouse through the BIOS (roadmap question 150)."""

    def reader(self, **opts):
        r = Reader(self.image)
        r.enhanced = True
        for name, value in opts.items():
            setattr(r, name, value)
        r.enable()
        return r

    ENABLE = [0xC205, 0xC201, 0xC203, 0xC207, 0xC206, 0xC202, 0xC200]

    def test_with_and_without_the_vxd(self):
        for there, takes in ((False, True), (True, True), (True, False)):
            with self.subTest(vxd=there, takes=takes):
                r = self.reader(vxd_there=there, vxd_takes=takes)
                self.assertEqual([ax for ax, _ in r.i15], self.ENABLE)
                self.assertEqual(r.int33, [0x15])
                self.assertEqual((r.i15[-1][0], r.i15[-1][1] >> 8), (0xC200, 1))
                self.assertEqual(r.callback15, (CODE, r.labels["BiosCallback"]))
                self.assertEqual(r.vector74, (CODE, r.labels["Irq12"]))
                self.assertEqual(r.vmd_calls, [(0x100, 0x7404)])
                self.assertEqual((r.cpu.ports[0xA1], r.cpu.ports[0x21]), (0xEF, 0xFB))
                r.mouse(0x08, 5, 3)
                self.assertEqual(r.events, [(1, 5, 0xFFFD)])
                r.disable()
                self.assertEqual(r.vector74, (CODE, r.labels["bios74"]))
                self.assertIsNone(r.callback15)
                self.assertEqual([(ax, bx >> 8) for ax, bx in r.i15[len(self.ENABLE):]], [(0xC200, 0), (0xC207, 0)])
                self.assertEqual(r.int33, [0x15])       # no DOS driver: none enabled
                self.assertEqual(r.vector_at_disable, (CODE, r.labels["Irq12"]))
                self.assertEqual((r.cpu.ports[0xA1], r.cpu.ports[0x21]), (0xFF, 0xFF))
                self.assertEqual(r.vxd_calls, ([1, 2] if takes else [1]) if there else [])

    def test_the_built_in_pads_vxd(self):
        for answer, kept in ((1, True), (0, True), (0xFFFF, False), (2, False)):
            with self.subTest(answer=answer):
                r = self.reader(lap_answer=answer, vxd_there=True)
                self.assertEqual([ax for ax, _ in r.i15], self.ENABLE)      # the BIOS's route stays
                self.assertEqual(r.lap_calls, [(1, 0x4D50, len(self.ENABLE))])
                r.mouse(0x08, 5, 3)
                self.assertEqual(r.events, [(1, 5, 0xFFFD)])
                r.disable()
                # given back before the BIOS is asked to turn the device off
                self.assertEqual(r.lap_calls[1:], [(2, 0, len(self.ENABLE))] if kept else [])
                r.pad(1, 3, 3)
                self.assertEqual(len(r.events), 1)

    def test_the_pads_buttons_are_a_source_of_their_own(self):
        r = self.reader(lap_answer=1, vxd_there=True)
        r.pad(0, 0, 1, di=2)
        r.usb(1)
        r.pad(0, 4, -4)
        r.pad(2)
        r.usb(0)
        r.pad(0)
        self.assertEqual(r.events, [(2, 0, 0), (1, 4, 0xFFFC), (8, 0, 0), (4, 0, 0), (16, 0, 0)])
        r.pad(0, 0x1234, 0x5678, di=9)
        self.assertEqual(r.events[-1], (0x8001, 0x1234, 0x5678))

    def test_one_route_of_the_pad_is_believed(self):
        r = self.reader(lap_answer=1)
        r.mouse(0x08 | 1)               # held by the BIOS's route as the pad is taken
        r.pad(0, 0, 1, di=2)
        self.assertEqual(r.events, [(2, 0, 0), (4, 0, 0)])
        for _ in range(10):
            r.mouse(0x08 | 1)           # packets Windows still had in hand, and then silence
        self.assertEqual(r.events[2:], [])
        r.pad(0, 1)
        self.assertEqual(r.events[2:], [(1, 1, 0)])
        r.mouse(0x08)
        r.mouse(0x08 | 1)               # one more than there can be: the pad's own report ends it
        r.pad(0, 1)
        self.assertEqual(r.events[3:], [(2, 0, 0), (5, 1, 0)])
        del r.events[:]
        r.pad(2)                        # held as the pad is given back, and no word of it
        r.mouse(0x08, 1)
        self.assertEqual(r.events, [(8, 0, 0), (0x11, 1, 0)])
        del r.events[:]
        r.pad(2)
        r.pad(0, 0, 1, di=2)
        r.pad(0, 0, 1, di=4)
        r.mouse(0x08, 1)                # given back with a word: believed at once
        self.assertEqual(r.events, [(8, 0, 0), (16, 0, 0), (1, 1, 0)])
        r.mouse(0x08 | 1)
        r.pad(0, di=4)                  # the word comes behind a press of the BIOS's route
        self.assertEqual(r.events[3:], [(2, 0, 0)])

    def test_ready_for_a_pad_given_back_meanwhile(self):
        r = self.reader(lap_answer=1)
        r.pad(0, 0, 0, di=2)            # BX bit 0 clear: the port is Windows' again
        r.mouse(0x08 | 1, 2)
        self.assertEqual(r.events, [(3, 2, 0)])
        r.pad(0, 0, 0, di=2)            # and behind a press that has come already
        self.assertEqual(r.events, [(3, 2, 0)])

    def test_another_source_of_the_vxd_goes_on_beside_the_bios(self):
        r = self.reader(lap_answer=0)
        r.pad(1, di=0, own=0)           # an I2C source: not the pad's port
        r.mouse(0x08 | 2)
        r.mouse(0x08)
        self.assertEqual(r.events, [(2, 0, 0), (8, 0, 0), (16, 0, 0)])
        r.pad(0, di=0, own=0)
        self.assertEqual(r.events[-1], (4, 0, 0))

    def test_signs_and_buttons(self):
        r = self.reader()
        r.mouse(0x38 | 1, -2, -4)
        r.mouse(0x08)
        self.assertEqual(r.events, [(3, 0xFFFE, 4), (4, 0, 0)])

    def test_one_source_never_releases_the_other(self):
        r = self.reader(vxd_there=True)
        r.usb(1)
        r.mouse(0x08, 1)
        r.mouse(0x08 | 2)
        r.usb(0)
        r.mouse(0x08)
        self.assertEqual(r.events, [(2, 0, 0), (1, 1, 0), (8, 0, 0), (4, 0, 0), (16, 0, 0)])
        r.usb(1)
        r.mouse(0x08 | 1)
        r.mouse(0x08)                   # PS/2 released, USB still held
        self.assertEqual(r.events[5:], [(2, 0, 0)])

    def test_disable_forgets_held_buttons(self):
        r = self.reader(vxd_there=True)
        r.usb(1)
        r.mouse(0x08 | 2)
        r.disable()
        self.assertEqual(r.cpu.rd(DS, r.labels["ps2_btn"], 8), 0)
        self.assertEqual(r.cpu.rd(DS, r.labels["usb_btn"], 8), 0)

    def test_a_dos_mouse_driver_is_enabled_again(self):
        r = self.reader(dos_there=True)
        self.assertEqual(r.int33, [0x15])       # never reset: its event handler stays
        r.disable()
        self.assertEqual(r.int33, [0x15, 0x20])
        self.assertEqual(r.masks_at[0x20] & 0xF9, 0xF9)
        self.assertEqual(r.masks_at[0xC207] & 0xF9, 0xF9)
        r = self.reader(dos_there=True, i15_fail=0xC200)
        self.assertEqual(r.int33, [0x15, 0x20])
        self.assertEqual(r.masks_at[0x20] & 0xF9, 0xF9)

    def test_mask_bits_that_were_open_stay_open(self):
        r = Reader(self.image)
        r.enhanced = True
        r.cpu.ports.update({0x21: 0x00, 0xA1: 0x00})
        r.enable()
        r.disable()
        self.assertEqual((r.cpu.ports[0x21], r.cpu.ports[0xA1]), (0, 0))

    def test_vmd_refusal_is_asked_again(self):
        r = self.reader(vmd_refuse=True)
        r.disable()
        r.enable()
        self.assertEqual(len(r.vmd_calls), 2)

    def test_interrupts_on_for_windows_and_the_helper(self):
        r = self.reader(vxd_there=True)
        r.local("hwnd_wheel", 5)
        r.local("postmsg", CODE << 16 | r.labels["wheel_post"], 32)
        for iflag in (1, 0):
            r.cpu.iflag = iflag
            r.usb(1, 2, 2)
            self.assertEqual(r.cpu.iflag, iflag)
            r.usb(0)
        r.cpu.iflag = 1
        r.usb(0, wheel=1)               # no Windows event: the helper's post alone
        r.mouse(0x08, 1)
        self.assertEqual(set(r.event_if), {1})
        self.assertEqual(r.post_if, [1])

    def test_a_click_during_delivery_is_not_lost(self):
        r = self.reader()
        r.nest_mouse = [(0x08 | 1,), (0x08,)]
        r.mouse(0x08, 5)
        self.assertEqual([e[0] for e in r.events], [1, 2, 4])
        del r.events[:]
        r.mouse(0x08 | 1)
        r.nest_mouse = [(0x08,), (0x08 | 1,)]
        r.mouse(0x08 | 1, 5)
        self.assertEqual([e[0] for e in r.events], [2, 1, 4, 2])

    def test_every_change_during_a_delivery_in_its_order(self):
        for packets, told in (([1, 0, 1, 0], [1, 2, 4, 2, 4]), ([1, 0, 1], [1, 2, 4, 2]),
                              ([1, 3, 2, 0], [1, 2, 8, 4, 16])):
            with self.subTest(packets=packets):
                r = self.reader()
                r.nest_mouse = [(0x08 | b,) for b in packets]
                r.mouse(0x08, 5)
                self.assertEqual([e[0] for e in r.events], told)
                self.assertEqual(r.cpu.rd(DS, r.labels["q_len"], 8), 0)

    def test_a_click_stays_where_it_was_made(self):
        r = self.reader()
        r.nest_mouse = [(0x08 | 1,), (0x08,), (0x08, 7), (0x08, 2)]
        r.mouse(0x08, 5)
        self.assertEqual(r.events, [(1, 5, 0), (2, 0, 0), (4, 0, 0), (1, 9, 0)])
        self.assertEqual([e[1] for e in r.events if e[0] & 2], [0])     # down: not moved
        self.assertEqual([e[1] for e in r.events if e[0] & 4], [0])     # up: not moved
        self.assertEqual(sum(e[1] for e in r.events), 14)

    def test_movement_before_a_click_comes_before_it(self):
        r = self.reader()
        r.nest_mouse = [(0x08, 3), (0x08 | 1, 1), (0x08 | 1, 2), (0x08, 4)]
        r.mouse(0x08, 5)
        self.assertEqual(r.events, [(1, 5, 0), (1, 3, 0), (3, 1, 0), (1, 2, 0), (5, 4, 0)])

    def test_a_position_while_disabled_is_forgotten(self):
        r = self.reader(vxd_there=True)
        r.local("enabled", 0, 8)
        r.usb(0, 0x100, 0x100, di=1)
        r.local("enabled", 1, 8)
        self.assertEqual(r.cpu.rd(DS, r.labels["absmode"], 8), 0)
        r.mouse(0x08, 2)
        self.assertEqual(r.events, [(1, 2, 0)])

    def test_a_position_and_a_movement_keep_their_order(self):
        for first in ("position", "movement"):
            with self.subTest(first=first):
                r = self.reader(vxd_there=True)
                r.local("busy", 1, 8)           # a delivery under way
                steps = [lambda: r.usb(0, 0x100, 0x200, di=1), lambda: r.mouse(0x08, 7)]
                for step in steps if first == "position" else steps[::-1]:
                    step()
                r.local("busy", 0, 8)
                r.mouse(0x08, 1)
                told = [(0x8001, 0x100, 0x200), (1, 7, 0)]
                self.assertEqual(r.events, [(1, 1, 0)] + (told if first == "position" else told[::-1]))

    def test_more_changes_than_the_queue_end_in_the_last_state(self):
        r = self.reader()
        r.nest_mouse = [(0x08 | (i & 1),) for i in range(1, 14)]     # ends held
        r.mouse(0x08, 5)
        downs = [e[0] for e in r.events].count(2)
        self.assertEqual(downs, [e[0] for e in r.events].count(4) + 1)

    def test_a_full_queue_adds_no_movement_to_a_position(self):
        for buttons in (0, 1):
            with self.subTest(buttons=buttons):
                r = self.reader(vxd_there=True)
                r.local("busy", 1, 8)           # a delivery under way
                for i in range(1, 5):           # eight entries, the last a position
                    r.mouse(0x08, i)
                    r.usb(0, 0x100 * i, 0x200 * i, di=1)
                self.assertEqual(r.cpu.rd(DS, r.labels["q_len"], 8), 8)
                r.mouse(0x08 | buttons, 7)
                r.local("busy", 0, 8)
                r.mouse(0x08 | buttons, 1)
                self.assertEqual(r.events[-1][1:], (0x400, 0x800))
                self.assertEqual(r.events[-1][0] & 0x8003, 0x8001 | (2 if buttons else 0))

    def test_no_report_delivered_while_disabling(self):
        r = self.reader()
        r.irq_at_disable = (0x08 | 1, 5)
        r.disable()
        self.assertEqual(r.events, [])

    def test_disable_inside_a_delivery(self):
        r = self.reader(vxd_there=True)
        r.local("hwnd_wheel", 5)
        r.local("postmsg", CODE << 16 | r.labels["wheel_post"], 32)
        r.nest_mouse = [(0x08, 3)]
        r.nest_disable = True
        r.usb(1, wheel=1)
        self.assertEqual([e[0] for e in r.events], [2, 4])
        self.assertEqual(r.posts, [])
        for name, bits in (("q_len", 8), ("busy", 8), ("pend_wheel", 16)):
            self.assertEqual(r.cpu.rd(DS, r.labels[name], bits), 0, name)

    def test_a_failed_enable_takes_the_handler_out(self):
        r = self.reader(i15_fail=0xC200)
        self.assertIsNone(r.callback15)

    def test_vmd_told_once_a_session(self):
        r = self.reader()
        r.disable()
        r.enable()
        self.assertEqual(r.vmd_calls, [(0x100, 0x7404)])
        r.mouse(0x08, 1)
        self.assertEqual(r.events, [(1, 1, 0)])

    def test_interrupt_vector_told(self):
        for opts, vector in (({}, 0x74), ({"equip": 0}, 0xFFFF)):
            r = self.reader(**opts)
            r.run("MouseGetIntVect")
            self.assertEqual(r.cpu.get(AX, 16), vector)

    def test_registers_as_the_interrupt_found_them(self):
        r = self.reader()
        cpu = r.cpu
        values = (0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777)
        for reg, value in zip(REGS, values):
            cpu.put(reg, 16, value)
        cpu.s[DS], cpu.s[ES] = 0x4000, 0x5000
        r.mouse(0x08 | 1, 4, 4)
        self.assertEqual(r.seen74, values + (0x4000, 0x5000))
        for carry in (0, 1):
            cpu.cf = carry
            cpu.zf = 1 - carry
            r.mouse(0x08 | 1)
            self.assertEqual((r.seen_flags & 1, r.seen_flags >> 6 & 1), (carry, 1 - carry))
        for reg, value in zip(REGS, values):
            self.assertEqual(cpu.get(reg, 16), value)
        self.assertEqual(tuple(cpu.get(reg, 16) for reg in REGS) + (cpu.s[DS], cpu.s[ES]),
                         values + (0x4000, 0x5000))
        self.assertEqual(len(r.events), 1)
        cpu.s[DS] = CODE

    def test_a_report_during_delivery_waits(self):
        r = self.reader()
        r.nest_mouse = [(0x08, 2, 0), (0x08, 3, 0)]     # released, moved twice
        r.mouse(0x08 | 1)
        self.assertEqual(r.events, [(2, 0, 0), (1 | 4, 2, 0), (1, 3, 0)])
        self.assertEqual((r.cpu.rd(DS, r.labels["busy"], 8), r.cpu.rd(DS, r.labels["q_len"], 8)), (0, 0))

    def test_no_ps2_mouse(self):
        for opts in ({"equip": 0}, {"i15_fail": 0xC205}, {"i15_fail": 0xC201},
                     {"i15_fail": 0xC207}, {"i15_fail": 0xC200}):
            with self.subTest(opts=opts):
                r = self.reader(**opts)
                self.assertEqual(r.vector74, (CODE, r.labels["bios74"]))
                self.assertEqual(r.vmd_calls, [])
                r.disable()
                self.assertNotIn((0xC200, 0), [(ax, bx >> 8) for ax, bx in r.i15])

    def test_not_outside_enhanced_mode(self):
        r = Reader(self.image)
        r.enable()
        r.disable()
        self.assertEqual(r.i15, [])
        self.assertEqual(r.vector74, (CODE, r.labels["bios74"]))


ALTERED = (
    ("the PS/2 mouse only where no VxD took the callback", "        ; a PS/2 mouse beside the USB mice, with or without RDCUENH.386\n.ps2:",
     "        jmp .nombox\n.ps2:"),
    ("a PS/2 report releases the USB buttons", "        mov byte [lap_pad], 0\n        or cl, [usb_btn]\n", "        mov byte [lap_pad], 0\n"),
    ("a pad's report releases the USB buttons", ".both:  or cl, [ps2_btn]\n        or cl, [usb_btn]\n", ".both:  or cl, [ps2_btn]\n"),
    ("a USB report releases the pad's buttons", "        or cl, [ps2_btn]\n        or cl, [lap_btn]\n", "        or cl, [ps2_btn]\n"),
    ("a packet Windows had in hand holds its button", "        jz .both\n        mov byte [ps2_btn], 0\n", "        jz .both\n"),
    ("a packet from before the pad was taken believed", "        dec byte [lap_stale]\n        jmp .x\n", "        dec byte [lap_stale]\n"),
    ("packets not believed after a give-back", "        test di, 4                      ; what the BIOS's route holds, if any, is new too\n        jnz .told\n", ""),
    ("the pad given back without a word keeps its button", "        and [lap_btn], ch\n", ""),
    ("the pad taken with a button of the BIOS's route held", "        mov byte [lap_stale], 11\n        mov byte [ps2_btn], 0\n", "        mov byte [lap_stale], 11\n"),
    ("a word about a port given back lets a held button go", "        jz .told                        ;", "        mov byte [ps2_btn], 0\n        jz .told                        ;"),
    ("a word about a port given back drops what follows", "        jz .told                        ; and what has come holds\n", ""),
    ("the pad not given back at Disable", "        call far [lap_entry]\n        mov word [lap_entry], 0\n        mov word [lap_entry+2], 0\n.nolap:", ".nolap:"),
    ("a refusal of the pad's VxD kept", "        cmp ax, 1\n        jbe .x\n", "        jmp .x\n"),
    ("a USB report releases the PS/2 buttons", "        mov [usb_btn], cl\n        or cl, [ps2_btn]\n        or cl, [lap_btn]\n", "        mov [usb_btn], cl\n        or cl, [lap_btn]\n"),
    ("Y not turned over", ".yp:    neg bx\n", ".yp:\n"),
    ("IRQ 12 left hooked", "        mov al, 74h\n        mov di, old74\n        call resetvec\n", ""),
    ("held PS/2 button kept", "        call bios_ps2_disable\n        mov byte [ps2_btn], 0\n", "        call bios_ps2_disable\n"),
    ("VMD not told", "        call far [vmd_entry]\n", ""),
    ("VMD told at every Enable", "        cmp byte [vmd_told], 0\n        jne .x\n", ""),
    ("enabled although the reset failed", "        mov ax, 0C201h                  ; reset\n        call i15\n        jc .x\n",
     "        mov ax, 0C201h                  ; reset\n        call i15\n"),
    ("the handler left after a failed enable", "        call i15\n.x2:    ret\n", ".x2:    ret\n"),
    ("the DOS mouse driver left disabled", "        mov ax, 0020h\n        int 33h\n", ""),
    ("the DOS mouse driver reset", "        mov ax, 0015h                   ; a DOS mouse driver? its state's size, asked\n",
     "        xor ax, ax\n        int 33h\n        mov ax, 0015h\n"),
    ("the PIC masks not given back", "        or al, [pic_slave]\n", ""),
    ("the slave's mask bit always set", "        or al, [pic_slave]\n", "        or al, 10h\n"),
    ("Windows called with interrupts off", "        je .if                          ; out are made with it set\n        sti\n",
     "        je .if\n"),
    ("interrupts left off after the VxD's callback", ".rel:   call post\n        popf_if\n", ".rel:   call post\n        add sp, 2\n"),
    ("the vector given back before the device is off", "bios_ps2_disable:\n        cmp byte [ps2bios], 0\n        je .x\n",
     "bios_ps2_disable:\n        cmp byte [ps2bios], 0\n        je .x\n        mov al, 74h\n        mov di, old74\n        call resetvec\n"),
    ("changes during a delivery dropped", "        cmp dl, cl\n        jne .room\n", "        jmp .add\n"),
    ("the changes in the wrong order", "        mov cl, [q_btn]\n", "        mov cl, [q_btn+1]\n"),
    ("movement moved before a change", "        cmp byte [q_chg+si], 0          ; movement after a change is not moved before it\n        je .add\n",
     "        jmp .add\n"),
    ("a position and a movement in one entry", "        cmp al, [q_abs+si]\n        pop ax\n        jne .room\n",
     "        pop ax\n"),
    ("movement added to a queued position", "        cmp byte [q_abs+si], 0          ; full, the last a position: it stands\n        jne .kept\n", ""),
    ("movement moved onto the oldest change", ".add:   mov di, si\n        add di, di\n", ".add:   xor di, di\n"),
    ("a position left by a report not delivered", "        mov byte [absmode], 0           ; and no position left for a later report\n", ""),
    ("a report delivered while disabling", "        cmp byte [enabled], 0           ; Disable, or not yet enabled: nothing delivered\n        jne .on\n", "        jmp .on\n"),
    ("posts after Disable", "        cmp byte [enabled], 0           ; Disable ran inside that call\n        je .x\n", ""),
    ("the predecessor's flags changed", "        push ax                         ; room for its address, entered by RETF with every\n        push ax                         ; register and flag as the interrupt found them\n",
     "        sub sp, 4\n"),
    ("the predecessor given other registers", "        pop ax\n        pop ds\n        pop bp\n        retf\n.back:",
     "        pop ax\n        pop ds\n        pop bp\n        inc bx\n        retf\n.back:"),
    ("delivery reentered", "        je .now\n", "        jmp .now\n"),
)


# each must be seen by the discovery tests
ALTERED_SCAN = (
    ("the built-in driver not asked", "        mov word [want_cx], LAP_MX_CX\n        jmp .pass\n", ""),
    ("the built-in driver asked first", "        mov word [want_cx], RDCU_MX_CX\n.pass:", "        mov word [want_cx], LAP_MX_CX\n.pass:"),
    ("a USB driver with another block replaced", "        mov byte [usb_there], 1         ; whatever its block, it is not replaced\n", ""),
    ("a USB driver whose block is not mapped replaced", "        mov byte [usb_there], 1\n.fail:", ".fail:"),
    ("the built-in answer's version not held", ".lap:   cmp dx, LAP_API\n        jne .no\n", ".lap:\n"),
    ("no plain mouse without a DOS driver", "        jne .nombox\n        call bios_ps2_enable\n        jmp .nombox\n.fenced:", "        jmp .nombox\n.fenced:"),
    ("no plain mouse beside a built-in driver without a pad", "        jne .nombox                     ; and RDCULAP.SYS the pad\n", "        jmp .nombox\n"),
    ("the pad read by both", "        jne .nombox                     ; and RDCULAP.SYS the pad\n", ""),
    ("the plain mouse beside a refusing USB driver", ".alone: cmp byte [usb_there], 0\n        jne .nombox\n", ".alone:\n"),
    ("a mailbox report lets go the plain mouse's button", "        mov [usb_btn], cl\n        or cl, [ps2_btn]\n        jmp post\n", "        mov [usb_btn], cl\n        jmp post\n"),
    ("an unread publication left", "        test ch, 0F7h", "        test ch, 77h"),
    ("the built-in wheel word at the USB block's place", "        add di, LAP_BOX\n        mov [mb_wheel], di\n",
     "        add di, LAP_BOX\n        lea ax, [di+2]\n        mov [mb_wheel], ax\n"),
)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    BuiltInAnswerTests.nasm, BuiltInAnswerTests.work = args.nasm, args.work
    DiscoveryTests.image = MouseReaderTests.image = Ps2EnhancedTests.image = assemble(args.nasm, args.work)
    result = unittest.main(argv=[sys.argv[0]], exit=False).result
    if not result.wasSuccessful():
        sys.exit(1)
    loader = unittest.TestLoader()
    for tests, name, old, new in ([(Ps2EnhancedTests,) + row for row in ALTERED] +
                                  [(DiscoveryTests,) + row for row in ALTERED_SCAN]):
        tests.image = assemble(args.nasm, args.work / "altered", (old, new))
        quiet = unittest.TextTestRunner(stream=open(args.work / "altered.log", "w"))
        result = quiet.run(loader.loadTestsFromTestCase(tests))
        # a run cut at the step limit is no check: one of them has to see the fault itself
        caught = any("step limit" not in text for _, text in result.failures + result.errors)
        print("altered copy %s: %s" % ("rejected" if caught else "PASSED", name))
        if not caught:
            sys.exit(1)
