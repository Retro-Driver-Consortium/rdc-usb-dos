#!/usr/bin/env python3
"""kbcmodel.py - the host test of RDCUDOS.SYS's check for a PC with no keyboard
controller (src/dos/rdcukbc.inc; design record 0003, section 5).

Test code, not a driver of this project; written new in rdc-usb-dos. The file is
assembled between this test's stub and run by tests/boot/rm386.py, with port 64h's
reads, a fake memory above 1 MB and ACPI tables planted by each case. In real mode the
tables are copied by the driver's own switch to protected mode, which this test carries
out (GDT, CR0, segment bases), and INT 15h AH=87h must not be called (Windows Me's
HIMEM.SYS stops the PC there); in V86 mode INT 15h AH=87h is the copy. Each case is run
in both. Then the altered copies, each of which must fail.

    python kbcmodel.py --nasm EXE --work DIR

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / "boot"))
import rm386  # noqa: E402

CODE = 0x1000
HIGH = 0x7FE0000                        # the tables, above 1 MB


ENTRY_CR0 = 0x00000010                  # as found: PE clear
ENTRY_GDTR = (0x1234, 0x56789A00)       # as found, its base above 16 MB
NO87 = "INT 15h AH=87h in real mode"


class CPU(rm386.CPU):
    def __init__(self):
        super().__init__()
        self.cr0, self.gdtr = ENTRY_CR0, ENTRY_GDTR
        self.base = {}                  # segment register -> cached base, set in protected mode
        self.high = {}                  # memory above 1 MB
        self.nmi_port = []              # what went to port 70h, with CR0's PE then
        self.limits = {}                # segment register -> limit and access, loaded in protected mode
        self.a20_flag = None            # A20's state, which the stubs change
        self.a20_entry = 0              # and as found
        self.nmi_off = False            # NMI masked by the last write to port 70h
        self.top = 0                    # bytes read from the megabyte's last paragraph upward

    def lin(self, seg, off):
        if seg in self.base:
            return self.base[seg] + (off & 0xFFFF)
        return super().lin(seg, off)

    def rd(self, seg, off, bits):
        v = 0
        for i in range(bits // 8):
            at = self.lin(seg, off + i)
            self.top += 0xFFFF0 <= at < 0x100070
            if not (self.msw or self.mem[self.a20_flag]):   # V86: the monitor reads high memory
                at &= ~0x100000         # A20 off: address line 20 reads as 0
            byte = 0
            if at < len(self.mem):
                byte = self.mem[at]
            else:
                for base, t in self.high.items():
                    if 0 <= at - base < len(t):
                        byte = t[at - base]
            v |= byte << (8 * i)
        return v

    def wr(self, seg, off, bits, v):
        assert self.lin(seg, off) + bits // 8 <= len(self.mem), "a write above 1 MB"
        super().wr(seg, off, bits, v)

    def descriptor(self, selector):
        assert selector and selector + 7 <= self.gdtr[0], "a selector outside the table"
        d = bytes(self.mem[self.gdtr[1] + selector:self.gdtr[1] + selector + 8])
        return (int.from_bytes(d[2:5], "little") | d[7] << 24, int.from_bytes(d[:2], "little") | (d[6] & 15) << 16,
                d[5], d[6] >> 4)

    def load(self, seg):
        """A segment register just loaded: its cached base and limit."""
        if not self.cr0 & 1:
            self.base.pop(seg, None)    # real mode takes the base from the value; the limit stays as loaded
            return
        base, limit, access, flags = self.descriptor(self.s[seg])
        assert flags == 0 and access == (0x9A if seg == rm386.CS else 0x93), (seg, access, flags)
        self.base[seg], self.limits[seg] = base, limit

    def exec(self, op, osz, rep):
        before = self.iflag
        self.exec_one(op, osz, rep)
        if self.iflag and not before:   # interrupts on again: nothing temporary is left
            assert not self.cr0 & 1 and not set(self.base) & {rm386.DS, rm386.ES}, "IF on with a temporary segment"
            assert self.mem[self.a20_flag] == self.a20_entry, "IF on before A20 is put back"

    def exec_one(self, op, osz, rep):
        if op == 0xE4:                  # IN AL, imm8
            port = self.f8()
            if port == 0x64:
                value = self.status[min(self.reads, len(self.status) - 1)]
                self.reads += 1
                self.gaps.append(0)
            elif port == 0x71:
                value = 0
            else:
                assert port == 0x80, port
                self.gaps[-1] += 1
                value = 0xFF
            self.put(0, 8, value)
            return
        if op == 0xE6:
            assert self.f8() == 0x70, "a port write"
            value = self.get(0, 8)
            assert value & 0x80 or not self.cr0 & 1, "NMI unmasked in protected mode"
            if not value & 0x80:        # NMI on again: the segments and A20 are back by then
                assert not set(self.base) & {rm386.DS, rm386.ES}, "NMI on with a temporary segment"
                assert self.mem[self.a20_flag] == self.a20_entry, "NMI on before A20 is put back"
            self.nmi_off = bool(value & 0x80)
            self.nmi_port.append((value, self.cr0 & 1))
            return
        assert op != 0xEE, "a port write"
        if op == 0x0F:
            second = self.mem[self.lin(rm386.CS, self.ip)]
            if second in (0x20, 0x22):
                self.f8()
                mod_rm = self.f8()
                assert mod_rm & 0xF8 == 0xC0, "another control register"
                if second == 0x20:
                    self.put(mod_rm & 7, 32, self.cr0)
                else:
                    new = self.get(mod_rm & 7, 32)
                    assert not new & 0x80000000, "paging"
                    assert not (new ^ self.cr0) & 1 or not self.iflag, "the mode changed with interrupts on"
                    assert not (new ^ self.cr0) & 1 or self.nmi_off, "the mode changed with NMI on"
                    self.cr0 = new
                return
            if second == 0x01 and self.mem[self.lin(rm386.CS, self.ip + 1)] >> 3 & 7 in (0, 2):
                self.f8()
                mod, reg, ea = self.modrm()
                assert ea[0] == "m" and osz == 32, "SGDT or LGDT without the 32-bit base"
                if reg == 0:
                    self.wr(ea[1], ea[2], 16, self.gdtr[0])
                    self.wr(ea[1], ea[2] + 2, 32, self.gdtr[1])
                else:
                    self.gdtr = (self.rd(ea[1], ea[2], 16), self.rd(ea[1], ea[2] + 2, 32))
                return
        loaded = {0x07: rm386.ES, 0x1F: rm386.DS}.get(op)
        if op == 0x8E:
            loaded = self.mem[self.lin(rm386.CS, self.ip)] >> 3 & 7
        far = op == 0xEA or op == 0xFF and self.mem[self.lin(rm386.CS, self.ip)] >> 3 & 7 == 5
        super().exec(op, osz, rep)
        if loaded is not None:
            self.load(loaded)
        if far:
            self.load(rm386.CS)


def table(sig, body_len, rev=1, patch=(), bad_sum=False):
    t = bytearray(sig + struct.pack("<IB", body_len, rev) + bytes(body_len - 9))
    for at, value in patch:
        t[at] = value
    t[9] = -sum(t) & 0xFF
    if bad_sum:
        t[9] ^= 1
    return bytes(t)


def summed(t):
    t = bytearray(t)
    t[9] = 0
    t[9] = -sum(t) & 0xFF
    return bytes(t)


def firmware(cpu, fadt, rsdp_at=0xF0010, bad_sum=False, before=0, xsdt=False, root=None, edge=False,
             older=None, stray=None):
    """an RSDP, an RSDT with one other table first, and the FADT given"""
    other = table(b"APIC", 44)
    entries = [HIGH + 0x800] * (before + 1) + [HIGH + 0x1000]
    if stray is not None:               # an entry of its own before them
        entries.insert(0, stray)
    head = table(b"RSDT", 36)[:4] + struct.pack("<I", 36 + 4 * len(entries)) + bytes(28)
    rsdt = summed(head + struct.pack("<%dI" % len(entries), *entries))
    if root == "sum":
        rsdt = rsdt[:9] + bytes([rsdt[9] ^ 1]) + rsdt[10:]
    if root == "name":
        rsdt = summed(b"JUNK" + rsdt[4:])
    high = {HIGH: rsdt, HIGH + 0x800: other, HIGH + 0x1000: fadt}
    rsdp = bytearray(b"RSD PTR " + bytes(8) + struct.pack("<I", HIGH) + bytes(16))
    if xsdt:                            # the FADT in the XSDT alone
        high[HIGH] = summed(head[:4] + struct.pack("<I", 36 + 4) + bytes(28) + struct.pack("<I", HIGH + 0x800))
        high[HIGH + 0x2000] = summed(b"XSDT" + struct.pack("<I", 36 + 8) + bytes(28) + struct.pack("<Q", HIGH + 0x1000))
        if older is not None:           # the RSDT lists a FADT of its own
            high[HIGH] = summed(head[:4] + struct.pack("<I", 36 + 4) + bytes(28) + struct.pack("<I", HIGH + 0x3000))
            high[HIGH + 0x3000] = older
        rsdp[15] = 2
        rsdp[24:32] = struct.pack("<Q", HIGH + 0x2000)
    rsdp[20:24] = struct.pack("<I", 36)
    rsdp[8] = -sum(rsdp[:20]) & 0xFF
    rsdp[32] = -sum(rsdp) & 0xFF
    if root == "extended":
        rsdp[32] ^= 1
    if bad_sum:
        rsdp[9] ^= 1
    if edge:                            # both tables below 1 MB, the RSDT's end at it
        rsdt = summed(b"RSDT" + struct.pack("<I", 40) + bytes(28) + struct.pack("<I", 0xE8000))
        cpu.mem[0x100000 - 40:0x100000] = rsdt
        cpu.mem[0xE8000:0xE8000 + len(fadt)] = fadt
        rsdp[16:20] = struct.pack("<I", 0x100000 - 40)
        rsdp[8] = 0
        rsdp[8] = -sum(rsdp[:20]) & 0xFF
        high = {}
    cpu.mem[rsdp_at:rsdp_at + len(rsdp)] = rsdp
    return high


def run(image, *, v86=False, status=(0xFF,), hc=0, fadt=None, fails=False, a20=False, **where):
    cpu = CPU()
    cpu.status, cpu.reads, cpu.gaps, cpu.msw = list(status), 0, [], int(v86)
    cpu.mem[CODE << 4:(CODE << 4) + len(image)] = image
    cpu.s[rm386.CS] = cpu.s[rm386.DS] = CODE
    cpu.s[rm386.ES] = 0x2222
    cpu.s[rm386.SS] = 0x3000
    cpu.put(4, 16, 0xFFFE)
    cpu.high = firmware(cpu, fadt, **where) if fadt is not None else {}
    printed = []

    def move(c):
        assert c.msw, NO87
        assert c.get(0, 16) >> 8 == 0x87
        at = ((c.s[rm386.ES] << 4) + c.get(6, 16)) & 0xFFFFF
        src, dst = (int.from_bytes(c.mem[at + d + 2:at + d + 5], "little") | c.mem[at + d + 7] << 24
                    for d in (16, 24))
        count = c.get(1, 16) * 2
        c.cf = int(fails)
        if not fails:
            data = bytearray(count)
            for base, t in c.high.items():
                for i in range(count):
                    if 0 <= src + i - base < len(t):
                        data[i] = t[src + i - base]
            c.mem[dst:dst + count] = data

    cpu.ints.update({0x15: move, 0xF0: lambda c: printed.append(c.get(2, 16))})
    labels = struct.unpack_from("<HHHHH", image)
    at = CODE << 4
    cpu.a20_flag = at + labels[4]
    cpu.mem[at + labels[1]] = hc
    cpu.mem[at + labels[3]] = int(fails)        # A20 cannot be turned on
    cpu.mem[at + labels[4]] = cpu.a20_entry = int(a20)     # A20 as found
    cpu.push(labels[2], 16)
    cpu.stops[CODE, labels[2]] = "returned"
    cpu.ip = labels[0]
    try:
        cpu.run()
    except rm386.Stop as exc:
        assert exc.why == "returned", exc.why
    assert cpu.get(4, 16) == 0xFFFE
    # as found: CR0, the GDT register, the interrupt flag, A20, DS and ES, and NMI on again
    assert (cpu.cr0, cpu.gdtr, cpu.iflag) == (ENTRY_CR0, ENTRY_GDTR, 1), ("left", cpu.cr0, cpu.gdtr, cpu.iflag)
    assert cpu.mem[at + labels[4]] == int(a20), "A20 not as found"
    assert (cpu.s[rm386.DS], cpu.s[rm386.ES]) == (CODE, 0x2222) and not cpu.base, "segments"
    assert all(limit == 0xFFFF for limit in cpu.limits.values()), ("a limit left", cpu.limits)
    assert v86 or not fails or not cpu.limits, "a switch with A20 off"
    if v86:
        assert not cpu.nmi_port and not cpu.limits, "a switch in V86 mode"
    elif cpu.nmi_port:
        assert cpu.nmi_port[0] == (0x8D, 0) and cpu.nmi_port[-1] == (0x0D, 0), ("NMI", cpu.nmi_port)
        assert cpu.nmi_port == [(0x8D, 0), (0x0D, 0)] * (len(cpu.nmi_port) // 2)
    assert not cpu.limits or cpu.nmi_port, "a switch with NMI on"
    return bool(cpu.cf), len(printed), cpu.reads, cpu.gaps, cpu.top


FADT_YES = table(b"FACP", 244, 3, ((109, 2),))
FADT_NO = table(b"FACP", 244, 4, ((109, 1),))
FADT_OLD = table(b"FACP", 116, 1, ((109, 2),))          # ACPI 1.0: byte 109 means nothing
FADT_OLD_CLEAR = table(b"FACP", 116, 1, ((109, 0),))
FADT_SHORT = table(b"FACP", 110, 3)                     # ends inside the field


def cases(image):
    """(name, got, wanted): got and wanted are (refused, lines printed)"""
    def one(name, refused, **kw):
        got = tuple(run(image, v86=v86, **kw)[:2] for v86 in (False, True))
        return name, got, ((refused, int(refused)),) * 2
    yield one("A20 on as found, the FADT says 8042", False, fadt=FADT_YES, a20=True)
    yield one("a controller", False, status=(0x1C,))
    yield one("no controller, no tables", True)
    yield one("one read in the middle answers: a controller", False, status=(0xFF,) * 7 + (0x1C, 0xFF))
    yield one("the last read answers", False, status=(0xFF,) * 31 + (0x14, 0xFF))
    yield one("a busy controller's first reads", False, status=(0xFF, 0x02))
    yield one("/HC: names controllers", False, hc=1)
    yield one("/NOHC: alone asks for none", True, hc=2)
    yield one("the FADT says 8042, the port does not: loaded", False, fadt=FADT_YES)
    yield one("the FADT says none", True, fadt=FADT_NO)
    yield one("an ACPI 1.0 FADT is no witness", True, fadt=FADT_OLD)
    yield one("a bad RSDP checksum", True, fadt=FADT_YES, bad_sum=True)
    yield one("INT 15h cannot read", True, fadt=FADT_YES, fails=True)
    yield one("the last paragraph of the ROM area", False, fadt=FADT_YES, rsdp_at=0xFFFE0)
    yield one("the FADT says yes, a controller too", False, status=(0x1C,), fadt=FADT_YES)
    yield one("a corrupt FADT is no witness", True, fadt=table(b"FACP", 244, 3, ((109, 2),), bad_sum=True))
    yield one("a FADT late in the RSDT", False, fadt=FADT_YES, before=50)
    yield one("a FADT in the XSDT alone", False, fadt=FADT_YES, xsdt=True)
    yield one("a corrupt RSDT", True, fadt=FADT_YES, root="sum")
    yield one("another table where the RSDT should be", True, fadt=FADT_YES, root="name")
    yield one("the XSDT behind a bad extended checksum", True, fadt=FADT_YES, xsdt=True, root="extended")
    yield one("an RSDT whose last entry ends at 1 MB, INT 15h refusing", False, fadt=FADT_YES, fails=True, edge=True)
    live = (0x1C,)
    yield one("the FADT says none, the port answers: not loaded", True, status=live, fadt=FADT_NO)
    yield one("the FADT says none, /HC: given", False, status=live, hc=1, fadt=FADT_NO)
    yield one("an ACPI 1.0 FADT without the flag, the port answers", False, status=live, fadt=FADT_OLD_CLEAR)
    yield one("a FADT too short for the flag, the port answers", False, status=live, fadt=FADT_SHORT)
    yield one("a FADT too short for the flag, no port", True, fadt=FADT_SHORT)
    yield one("a corrupt FADT without the flag, the port answers", False, status=live,
              fadt=table(b"FACP", 244, 4, ((109, 1),), bad_sum=True))
    yield one("the flag set, the port answers", False, status=live, fadt=FADT_YES, xsdt=True)
    yield one("no flag but INT 15h cannot read, the port answers", False, status=live, fadt=FADT_NO, fails=True)
    yield one("the XSDT says none, an older RSDT copy says 8042", True, status=live, fadt=FADT_NO, xsdt=True,
              older=FADT_YES)
    # FFFFFFF0h and 112 bytes carry past 4 GB: cut to a segment it would read FFFF:0000
    yield ("an entry that ends past 4 GB is not read",
           tuple(run(image, v86=v86, fadt=FADT_YES, stray=0xFFFFFFF0)[::4] for v86 in (False, True)),
           ((False, 0),) * 2)
    got = run(image)
    yield ("the last byte of a table ending above 1 MB is read", run(image, fadt=FADT_YES, before=63)[:2], (False, 0))
    yield ("32 reads of the port, each a pause before the next", (got[2], min(got[3][:-1] or [0]) >= 1000), (32, True))


ALTERED = (
    ("one read decides", "        mov cx, RDCU_KBC_READS\n", "        mov cx, 1\n"),
    ("/HC: not honoured", "        jnz .ok                         ; /HC:", "        jz near $+2                     ; /HC:"),
    ("the FADT not asked", "there is one\n        jc .ok\n", "there is one\n"),
    ("the FADT's bit turned over", "        jz .no8042\n", "        jnz .no8042\n"),
    ("the FADT's no not heeded", "        jne .none\n        call kbc_port_none", "        call kbc_port_none"),
    ("a short table believed", "        jb .skip\n        cmp ecx, 1024", "        jb $+2\n        cmp ecx, 1024"),
    ("the FADT's checksum not looked at", "        jc .skip\n        test bl, 2", "        jc $+2\n        test bl, 2"),
    ("the root's checksum not looked at", "        call kbc_sum\n        jc .no\n", ""),
    ("the root's name not looked at", "        cmp eax, [kbc_root]\n        jne .no\n", ""),
    ("the extended checksum not looked at", "        jnz .rsdt\n", ""),
    ("an entry read wider than it is", "        mov cx, dx                      ; the entry's own width\n", "        mov cx, 8\n"),
    ("the RSDT asked after the XSDT said none", "RSDT's\n        jne .none\n", "RSDT's\n"),
    ("the XSDT not walked", "        jc .says\n", ""),
    ("no pause between the reads", ".p:     in al, 80h\n        loop .p\n", ""),
    ("33 reads", "        mov cx, RDCU_KBC_READS\n", "        mov cx, RDCU_KBC_READS + 1\n"),
    ("an ACPI 1.0 FADT believed", "        jb .skip\n        mov ecx, [kbc_buf+4]", "        jb $+2\n        mov ecx, [kbc_buf+4]"),
    ("the RSDP's checksum not looked at", "        jnz .n\n        stc", "        jnz $+2\n        stc"),
)


ALTERED += (
    ("a fetch that carries past 4 GB taken for one below 1 MB",
     "        jc .x                           ; past 4 GB", "                                        ; past 4 GB"),
    ("real mode asks INT 15h", "        jnz .bios\n", "        jmp .bios\n"),
    ("V86 mode switches itself", "        jnz .bios\n", ""),
    ("a segment's limit left cut", "        mov word [kbc_gdt+8], 0FFFFh", "        mov word [kbc_gdt+16], 0FFh\n        mov word [kbc_gdt+8], 0FFFFh"),
    ("the GDT register left", "        o32 lgdt [kbc_oldgdt]\n", ""),
    ("the GDT register's base cut", "        o32 lgdt [kbc_oldgdt]\n", "        lgdt [kbc_oldgdt]\n"),
    ("NMI left masked", "        mov al, 0Dh                     ; NMI on again, everything else as found\n        out 70h, al\n", ""),
    ("NMI not masked", "        mov al, 8Dh                     ; NMI masked\n        out 70h, al\n", ""),
    ("NMI on again before the switch", "        in al, 71h\n        o32 sgdt",
     "        in al, 71h\n        mov al, 0Dh\n        out 70h, al\n        o32 sgdt"),
    ("the driver's base not kept across the A20 call", "        push ebx\n        call a20_enable\n        pop ebx\n",
     "        call a20_enable\n"),
    ("NMI on again before A20 is put back", "        call a20_restore\n        mov al, 0Dh                     ; NMI on again, everything else as found\n        out 70h, al\n",
     "        mov al, 0Dh\n        out 70h, al\n        call a20_restore\n"),
    ("interrupts on before the segments and A20 are back", ".rm:    mov ax, cs\n", ".rm:    sti\n        mov ax, cs\n"),
    ("interrupts on before A20 is put back", "        o32 lgdt [kbc_oldgdt]\n        call a20_restore\n",
     "        o32 lgdt [kbc_oldgdt]\n        sti\n        call a20_restore\n"),
    ("interrupts on in protected mode", "        pushf\n        cli\n        push cx", "        pushf\n        sti\n        push cx"),
    ("protected mode kept", "        mov cr0, ebx\n", ""),
    ("A20 not asked", "        call a20_enable\n", "        clc\n"),
    ("A20 left on", "        call a20_restore\n", ""),
    ("an A20 failure not heeded", "        jc .no\n        mov word [kbc_gdt+8]", "        mov word [kbc_gdt+8]"),
    ("the interrupt flag not put back", "        in al, 71h\n        popf\n        clc\n", "        in al, 71h\n        add sp, 2\n        clc\n"),
)


def assemble(nasm, work, alter=None):
    source = (REPO / "src/dos/rdcukbc.inc").read_text(encoding="ascii")
    if alter:
        assert source.count(alter[0]) == 1, alter[0]
        source = source.replace(alter[0], alter[1])
    text = ("cpu 386\nbits 16\norg 0\n%define DRVNAME 'RDCUDOS'\nRDCU_HCSW_HC equ 1\n"
            "dw rdcu_kbc_gate, hw_given, done, a20_bad, a20_on\nhw_given dd 0\nprint: int 0F0h\n ret\n"
            "a20_bad db 0\na20_on db 0\na20_was db 0FFh\n"
            "a20_enable:\n cmp byte [cs:a20_bad], 0\n jne .f\n mov al, [cs:a20_on]\n mov [cs:a20_was], al\n"
            " mov byte [cs:a20_on], 1\n mov bl, 0A5h\n clc\n ret\n.f: mov bl, 0A5h\n stc\n ret\n"
            "a20_restore:\n cmp byte [cs:a20_was], 0FFh\n je .x\n mov al, [cs:a20_was]\n mov [cs:a20_on], al\n.x: ret\n"
            "done: hlt\n" + source + "\n%define RDCU_KBC_COPY_PART\n" + source)
    work.mkdir(parents=True, exist_ok=True)
    (work / "kbc.asm").write_text(text, encoding="ascii")
    subprocess.run([nasm, "-f", "bin", "-o", str(work / "kbc.bin"), str(work / "kbc.asm")], check=True)
    return (work / "kbc.bin").read_bytes()


def order():
    """INIT asks before the image is loaded or a controller is written"""
    shell = (REPO / "src/dos/rdcudos.asm").read_text(encoding="ascii")
    at = shell.index("\ndo_init:")
    ask = shell.index("call rdcu_kbc_gate", at)
    # after the banner, the XMS driver and the VCPI test, so that nothing is copied without a memory
    # manager or under a V86 monitor this driver has not accepted
    return (shell.index("mov dx, msg_banner", at) < shell.index("mov dx, msg_noxms", at)
            < shell.index("\n.realmode:", at) < ask < shell.index("call load_core", at)
            and "jc init_fail" in shell[ask:ask + 160])


def failures(image):
    bad = []
    for name, got, wanted in cases(image):
        if got != wanted:
            bad.append("%s: %r, wanted %r" % (name, got, wanted))
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", type=Path, required=True)
    args = ap.parse_args()
    image = assemble(args.nasm, args.work)
    bad = failures(image)
    for line in bad:
        print("FAIL", line)
    if not order():
        bad.append("INIT's order")
        print("FAIL INIT's order")
    print("kbcmodel: %d cases, %d failed" % (len(list(cases(image))), len(bad)))
    for name, old, new in ALTERED:
        try:
            caught = bool(failures(assemble(args.nasm, args.work / "altered", (old, new))))
        except (rm386.Stop, rm386.Unsupported, AssertionError) as exc:
            caught = not str(exc).startswith("        ")    # an alteration not found is a fault
        print("altered copy %s: %s" % ("rejected" if caught else "PASSED", name))
        if not caught:
            bad.append(name)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
