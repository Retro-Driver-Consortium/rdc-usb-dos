#!/usr/bin/env python3
"""cdstub.py - the CD device's requests on their way to the VxD, and in DOS.

    python cdstub.py --nasm EXE --work DIR --obj DIR --contract N --settings-count N

RDCUCD.SYS (src/cdrom/rdcucd.asm) and RDCUDOS.SYS (src/dos), assembled whole, are run by
rm386.py's interpreter, INT 2Fh through the vector table. MSCDEX is this file: it far-calls
Strategy, then Interrupt, with a request header at ES:BX. While Windows runs the shell
far-calls the VxD's V86 entry, which is this file too (design record 0010, section 21.1);
in DOS the request goes to the image's worker, a stand-in here. Every register and flag is
held to what MSCDEX gave. The altered copies must each fail the check named beside them.
RDCUCD.SYS's reading of /N:n is run alone over its own lines and altered copies.
Test code; Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
from pathlib import Path
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import altpar  # noqa: E402
import shellapi as S  # noqa: E402

CD, STACK, CALLER = 0x3000, 0x4000, 0x5000
ENTRY = 0xF000, 0x1234
HEADER = 0x7000, 0x0008                 # the request header's far address
ROUTE_CLOSED, V86_ENTRY, VDISK_CD = 1, 8, 2
OK, SMALL, AWAY, DENIED = 0, 4, 7, 8
INFO_CDS = 104                          # rdcu_info's cd_drives
FLAGS = 0x0EC3                          # what MSCDEX has set, DF among them

# file, name, old, new, the failure expected
ALTERED = (
    ("rdcucall.inc", "another selector", "        push byte RDCU_VDISK_CD\n", "        push byte RDCU_VDISK_BIOS\n",
     "in Windows: the VxD's call"),
    ("rdcucall.inc", "the header in place of the block", "        push byte RDCU_VDISK_CD\n",
     "        les bx, [es:bx+RDCU_REQ_BUF]\n        push byte RDCU_VDISK_CD\n", "the VxD's block"),
    ("rdcucall.inc", "done whatever the VxD answers", "        pop ax\n        mov ax, [es:bx+RDCU_REQ_STATUS]\n        iret\n",
     "        pop ax\n        xor ax, ax\n        mov [es:bx+RDCU_REQ_STATUS], ax\n        iret\n", "in Windows, a request the VxD refused"),
    ("rdcucall.inc", "done where the VxD writes nothing", "RDCU_E_DENIED ; what", "0 ; what",
     "the VxD's block"),
    ("rdcucall.inc", "the guard taken first", "        cmp bx, -RDCU_REQ_BYTES         ; a",
     "        mov byte [cs:api_busy], 1\n        cmp bx, -RDCU_REQ_BYTES         ; a", "in Windows: the interface's guard"),
    ("rdcucall.inc", "any function handed over", "        cmp ax, RDCU_FN_SER_RATE        ; 0016, section 15)\n        ja .dos\n", "",
     "vxd"),
    ("rdcucall.inc", "a part call under the CD selector", "        push byte RDCU_VSEL_API\n        jmp short .vxd\n",
     "        push byte RDCU_VDISK_CD\n        jmp short .vxd\n",
     "a part's call: the VxD's"),
    ("rdcucall.inc", "a part call not told away", "RDCU_E_AWAY   ; stands", "0   ; stands", "a part's call: the VxD's"),
    ("rdcucall.inc", "handed over without an entry", "        call rdcu_vxd_here\n        je .dos\n",
     "", ""),
    ("rdcucd.asm", "INIT for ever", "        mov word [reqptr+2], 0\n", "", "Interrupt changed"),
    ("rdcucd.asm", "nothing until Interrupt", "        jnz .req\n        mov [cs:reqptr], bx", "        jmp .keep\n.keep:  mov [cs:reqptr], bx",
     ""),
    ("rdcucd.asm", "a refusal passed as done", "        mov word [es:bx+3], 8102h       ; error, done, drive not ready\n", "",
     "in Windows, a request the VxD refused"),
    ("rdcucd.asm", "the stack left short", "        add sp, RDCU_REQ_BYTES - 4\n", "        add sp, RDCU_REQ_BYTES - 6\n", ""),
)


class Failed(Exception):
    pass


def assemble_device(args, work, folder):
    """RDCUCD.SYS and its symbols."""
    binary, symbols = work / "RDCUCD.SYS", work / "cd.map"
    subprocess.run([args.nasm, "-f", "bin", "-I" + str(S.REPO / "src/include") + "/", "--before",
                    "[map symbols %s]" % symbols, "-o", str(binary), str(folder / "rdcucd.asm")], check=True)
    names = {name: int(value, 16) for value, name in S.re.findall(
        r"^\s*[0-9A-Fa-f]+\s+([0-9A-Fa-f]+)[ \t]+(\w+)$", symbols.read_text(encoding="ascii"), S.re.M)}
    return binary.read_bytes(), names


class Machine:
    def __init__(self, shell, symbols, device, names):
        self.symbols, self.names = symbols, names
        cpu = self.cpu = S.fixture_cpu(shell)
        cpu.limit = 2000000
        cpu.ivt = True
        cpu.mem[CD << 4:(CD << 4) + len(device)] = device
        cpu.mem[(CD << 4) + names["mplex"]] = 0xC0
        cpu.mem[self.at("mx_id")] = 0xC0
        cpu.mem[self.at("core_ok")] = 1
        struct.pack_into("<HH", cpu.mem, 0x2F * 4, symbols["rdcu_int2f"], S.PTR_SHELL)
        struct.pack_into("<I", cpu.mem, self.at("drv_lin"), S.PTR_BASE)
        S.near(cpu, symbols["api_bounds"])
        cpu.stops[ENTRY] = "vxd"
        cpu.stops[CALLER, 0x100] = "returned"
        cpu.calls[S.PTR_SHELL, symbols["rdcu_req_run"]] = self.worker
        self.worked, self.calls, self.answer = [], [], 0x0100

    def at(self, name):
        return S.PTR_BASE + self.symbols[name]

    def windows(self, entry=True):
        self.cpu.mem[self.at("ho_on")] = 1
        struct.pack_into("<I", self.cpu.mem, self.at("ho_active"), 1)     # an offer published
        struct.pack_into("<H", self.cpu.mem, self.at("ho_route"), ROUTE_CLOSED)
        struct.pack_into("<HH", self.cpu.mem, self.at("ho_result") + V86_ENTRY, *(ENTRY[::-1] if entry else (0, 0)))

    def worker(self, cpu):
        """The image's worker, for a request in the block (rdcu_req_run)."""
        block = self.at("api_blk")
        fn, = struct.unpack_from("<H", cpu.mem, block)
        offset, segment = struct.unpack_from("<HH", cpu.mem, block + 24)
        if fn == 1:                     # RDCU_FN_INFO, INIT's
            info = (segment << 4) + offset
            cpu.mem[info + 1], cpu.mem[info], cpu.mem[info + INFO_CDS] = 0, 13, 2
            struct.pack_into("<HI", cpu.mem, block + 2, OK, 0)
            struct.pack_into("<I", cpu.mem, block + 20, 108)
            return
        self.worked.append((fn, segment, offset))
        struct.pack_into("<H", cpu.mem, (segment << 4) + offset + 3, self.answer)
        struct.pack_into("<H", cpu.mem, block + 2, OK)

    def part_call(self, shell, entry, fn):
        """The interface's call of a part's function: the VxD's entry looks and returns."""
        def serve(cpu):
            at = (cpu.s[S.ES] << 4) + cpu.get(S.BX, 16)
            number, status = struct.unpack_from("<HH", cpu.mem, at)
            retlen, = struct.unpack_from("<I", cpu.mem, at + 20)
            self.part.append((cpu.rd(S.SS, cpu.get(S.SP, 16) + 4, 16), number, status, retlen))
            back = cpu.pop(16)          # the handler's end pops IP: a far return
            cpu.s[S.CS] = cpu.pop(16)
            cpu.push(back, 16)
        del self.cpu.stops[ENTRY]
        self.cpu.calls[ENTRY] = serve
        return S.call(shell, 0x6000, 0, fn, entry, cpu=self.cpu)

    def header(self, command, unit=0, where=HEADER):
        at = (where[0] << 4) + where[1]
        self.cpu.mem[at:at + 32] = bytes([26, unit, command]) + b"\x5A" * 29
        return at

    def far_call(self, segment, offset, where=HEADER, vxd=None):
        """A far call from MSCDEX; vxd(cpu) serves the VxD's entry."""
        cpu = self.cpu
        cpu.r[:] = [0x43210000 | reg * 0x111 for reg in range(8)]
        cpu.put(S.SP, 16, 0x0800)
        cpu.s[S.DS], cpu.s[S.ES], cpu.s[S.SS] = 0x1357, where[0], STACK
        cpu.put(S.BX, 16, where[1])
        cpu.set_flags_word(FLAGS)
        cpu.s[S.CS], cpu.ip = segment, offset
        before = cpu.r[:], cpu.s[1:], cpu.flags_word()
        before[1][0] = CALLER
        cpu.push(CALLER, 16)
        cpu.push(0x100, 16)
        while True:
            try:
                cpu.run()
            except S.Stop as stop:
                if stop.why == "returned":
                    break
                if stop.why != "vxd":
                    raise Failed(stop.why)
                # VMM lets interrupts in; the callback returns as a far call does.
                at = (cpu.s[S.ES] << 4) + cpu.get(S.BX, 16)
                fn, status = struct.unpack_from("<HH", cpu.mem, at)
                buflen, _, offset, header = struct.unpack_from("<IIHH", cpu.mem, at + 16)
                if (fn, status, buflen) != (0x23, DENIED, 30):
                    raise Failed("the VxD's block: %r" % ((fn, status, buflen),))
                self.calls.append((cpu.rd(S.SS, cpu.get(S.SP, 16) + 4, 16), header, offset))
                (vxd or self.serve)(cpu)
                cpu.ip, cpu.s[S.CS] = cpu.pop(16), cpu.pop(16)
        after = cpu.r[:], cpu.s[1:], cpu.flags_word()
        if after != before or cpu.s[S.ES] != where[0]:
            raise Failed("registers or flags changed: %r, %r" % (before, after))

    def serve(self, cpu):
        """The VxD's answers: the header's status, and the interface's in the block (rdcuvdsk.c)."""
        at = (cpu.s[S.ES] << 4) + cpu.get(S.BX, 16)
        offset, segment = struct.unpack_from("<HH", cpu.mem, at + 24)
        struct.pack_into("<H", cpu.mem, (segment << 4) + offset + 3, self.answer)
        struct.pack_into("<H", cpu.mem, at + 2, OK)

    def request(self, command, where=HEADER, vxd=None, interrupt=True):
        at = self.header(command, where=where)
        self.far_call(CD, self.names["strategy"], where, vxd)
        if interrupt:
            answered = bytes(self.cpu.mem[at:at + 32])
            self.far_call(CD, self.names["interrupt"], where)
            if bytes(self.cpu.mem[at:at + 32]) != answered:
                raise Failed("Interrupt changed an answered request")
        header = bytes(self.cpu.mem[at:at + 32])
        if header[:3] != bytes([26, 0, command]) or header[5:] != b"\x5A" * 27:
            raise Failed("the header changed past its status")
        return struct.unpack_from("<H", header, 3)[0]


def expect(got, wanted, label):
    if got != wanted:
        raise Failed("%s: got %r, expected %r" % (label, got, wanted))


def checks(shell, symbols, device, names):
    def machine():
        return Machine(shell, symbols, device, names)

    # INIT: Strategy keeps the header, Interrupt does the work, once
    m = machine()
    m.cpu.mem[(CD << 4) + names["mplex"]] = 0
    m.cpu.traps[0x6100, 0] = lambda cpu: None          # DOS prints
    struct.pack_into("<HH", m.cpu.mem, 0x21 * 4, 0, 0x6100)
    at = m.header(0)
    struct.pack_into("<HH", m.cpu.mem, at + 0x12, 0, 0x7800)
    m.cpu.mem[0x78000] = 13
    m.far_call(CD, names["strategy"])
    m.far_call(CD, names["interrupt"])
    expect((struct.unpack_from("<H", m.cpu.mem, at + 3)[0], struct.unpack_from("<HH", m.cpu.mem, at + 14),
            m.cpu.mem[(CD << 4) + names["units"]]), (0x0100, (names["resident_end"], CD), 2), "INIT")
    expect(m.request(128), 0x0100, "in DOS: MSCDEX's answer")
    expect((m.worked, m.calls), ([(0x23, *HEADER)], []), "in DOS: the worker's request")

    m = machine()
    expect(m.request(128), 0x0100, "in DOS: MSCDEX's answer")
    expect((m.worked, m.calls), ([(0x23, *HEADER)], []), "in DOS: the worker's request")

    m = machine()
    m.windows()
    m.answer = 0x810F
    kept = bytes(m.cpu.mem[m.at("api_req"):m.at("api_req") + 160])
    expect(m.request(128), 0x810F, "in Windows: MSCDEX's answer")
    expect((m.calls, m.worked), ([(VDISK_CD, *HEADER)], []), "in Windows: the VxD's call")
    expect((m.cpu.mem[m.at("api_busy")], bytes(m.cpu.mem[m.at("api_req"):m.at("api_req") + 160])), (0, kept),
           "in Windows: the interface's guard")
    # the guard an ended box left taken does not stop the drive
    m.cpu.mem[m.at("api_busy")] = 1
    expect(m.request(12), 0x810F, "with the guard taken")

    # refused, by its own answer or by none: the header's old status is not taken for one
    for refusal in (None, SMALL):
        m = machine()
        m.windows()

        def refuse(cpu, answer=refusal):
            if answer is not None:
                struct.pack_into("<H", cpu.mem, (cpu.s[S.ES] << 4) + cpu.get(S.BX, 16) + 2, answer)

        expect(m.request(128, vxd=refuse), 0x8102, "in Windows, a request the VxD refused")

    # Windows starting or ending: no entry
    m = machine()
    m.windows(entry=False)
    expect((m.request(128), m.calls), (0x8102, []), "no entry")

    # another function gets the closed interface's answer
    m = machine()
    m.windows()
    ax, reply, _, _, _ = S.call(shell, 0x6000, 0, 0x24, symbols["rdcu_api"], cpu=m.cpu)
    expect((ax, struct.unpack_from("<H", reply, 2)[0], m.calls), (AWAY, AWAY, []), "another function in Windows")

    # the functions of the optional parts and of the VxD's own views (record 0010, sections
    # 23 and 24.1) go to the VxD, with "away" standing where it writes nothing; no other
    # function is handed on directly (INFO, answered here first, is not among these)
    for fn, handed in ((0x50, True), (0x58, True), (0x60, True), (0x64, True), (0x80, True), (0x81, True),
                       (0x49, False), (0x59, False), (0x5F, False), (0x65, False), (0x7F, False),
                       (0x82, False), (0x83, False), (0x84, False), (0xA0, False),
                       (0x10, True), (0x15, True), (0x20, True), (0x21, True), (0x22, True), (0x25, True),
                       (0x0F, False), (0x16, False), (0x1F, False), (0x24, False), (0x26, False)):
        m = machine()
        m.windows()
        m.part = []
        ax, reply, _, _, _ = S.call(shell, 0x6000, 0, fn, symbols["rdcu_api"], cpu=m.cpu) if not handed else \
            m.part_call(shell, symbols["rdcu_api"], fn)
        if handed:
            expect(m.part, [(3, fn, AWAY, 0)], "a part's call: the VxD's")
            expect((ax, struct.unpack_from("<H", reply, 2)[0]), (AWAY, AWAY), "a part's call: the answer")
        else:
            expect((m.part, m.calls), ([], []), "not a part's function %02Xh" % fn)

    # two boxes: the second's request comes while the first's is with the VxD
    m = machine()
    m.windows()
    other = 0x7100, 0x0004

    def preempted(cpu):
        saved = cpu.r[:], cpu.s[:], cpu.ip, cpu.flags_word()
        cpu.push(0xBEEF, 16)
        here = cpu.get(S.SP, 16)
        stack = bytes(cpu.mem[STACK << 4:(STACK << 4) + 0x1000])
        m.answer = 0x8102
        first = m.request(12, other)
        cpu.mem[STACK << 4:(STACK << 4) + 0x1000] = stack      # each box has its own
        cpu.r[:], cpu.s[:], cpu.ip = saved[0][:], saved[1][:], saved[2]
        cpu.set_flags_word(saved[3])
        expect((first, here), (0x8102, here), "two boxes: the second's answer")
        m.answer = 0x0100
        m.serve(cpu)

    expect(m.request(128, vxd=preempted, interrupt=False), 0x0100, "two boxes: the first's answer")
    expect(m.calls, [(VDISK_CD, *HEADER), (VDISK_CD, *other)], "two boxes: the VxD's calls")

    # IOCTL input 0 is the device's own
    m = machine()
    m.windows()
    m.cpu.mem[0x80000] = 0
    at = m.header(3)
    struct.pack_into("<I", m.cpu.mem, at + 14, 0x80000000)
    m.far_call(CD, names["strategy"])
    expect((struct.unpack_from("<IH", m.cpu.mem, 0x80001)[0], struct.unpack_from("<H", m.cpu.mem, at + 3)[0], m.calls),
           (CD << 16 | names["hdr"], 0x0100, []), "IOCTL input 0")


# RDCUCD.SYS's parse_n on a DEVICE= line: the line after the name, the units it asks for,
# 0 where the switch is absent or passed over
N_LINES = (
    ("", 0), (" /N:1", 1), (" /N:8", 8), (" /n:2", 2), (" /N:08", 8), (" /N:2 /X", 2),
    (" /N:3/X", 3), (" /N:4\t", 4), (" /N:0", 0), (" /N:9", 0), (" /N:10", 0), (" /N:12", 0),
    (" /N:18", 0), (" /N:81", 0), (" /N:261", 0), (" /N:", 0), (" /N:2x", 0), (" /N:x", 0),
    (" /N:10 /N:3", 3), (" /N:9/N:3", 3), (" /N: /N:5", 5), (" /N:0 /N:3", 3), (" /N:2 /N:3", 2),
)
N_ALTERED = (
    ("the direction flag taken as found", "        cld\n", ""),
    ("one digit read alone", "        jbe .digit\n        mov ah, 9\n        jmp .digit\n", ""),
    ("the number not held at 9", "        mov ah, 9\n        jmp .digit\n", "        jmp .digit\n"),
    ("other characters taken with the number", "        ja .bad\n", ""),
    ("no upper bound", "        cmp ah, 8\n        jbe .end\n", "        jmp .end\n"),
    ("zero taken", "        jb .bad\n", ""),
    ("the ending character not read again", "        dec si                          ; .next sees that character too\n", ""),
)


def unit_switch(nasm, work):
    """parse_n over the lines above, then each altered copy of it, which must differ"""
    import rm386
    text = (HERE.parent.parent / "src" / "cdrom" / "rdcucd.asm").read_text(encoding="ascii")
    text = text.replace("\r\n", "\n")
    part = text[text.index("\nparse_n:\n"):text.index("\nprint:")]
    stub = ("bits 16\ncpu 386\norg 0\nstart: call parse_n\n hlt\nreqptr dw req, 1000h\n"
            "cdcount db 0\nreq times 12h db 0\n dw 0, 5000h\n")
    work.mkdir(parents=True, exist_ok=True)

    def run(body, name):
        asm, out = work / (name + ".asm"), work / (name + ".bin")
        asm.write_text(stub + body + "\n", encoding="ascii", newline="\r\n")
        subprocess.run([nasm, "-f", "bin", "-o", str(out), str(asm)], check=True)
        binary = out.read_bytes()
        wrong = []
        for switches, want in N_LINES:
            cpu = rm386.CPU()
            cpu.s = [0x1000, 0x1000, 0x3000, 0x1000, 0, 0]
            cpu.put(4, 16, 0x0800)
            cpu.mem[0x10000:0x10000 + len(binary)] = binary
            line = ("C:\\RDCU\\RDCUCD.SYS" + switches + "\r\n").encode("ascii")
            line += b" /N:7\r"                  # past the line's end
            cpu.mem[0x50000:0x50000 + len(line)] = line      # its own segment, as DOS gives it
            cpu.df = 1
            try:
                cpu.run()
            except rm386.Halt:
                pass
            got = cpu.r[0] >> 8 & 0xFF
            if got != want or not cpu.df:
                wrong.append("%r: %d units, not %d" % (switches, got, want))
        return wrong

    bad = run(part, "units")
    for line in bad:
        print("FAIL /N: " + line)
    failed = len(bad)
    for i, (name, old, new) in enumerate(N_ALTERED):
        assert part.count(old) == 1, old
        if not run(part.replace(old, new), "units-%d" % i):
            print("FAIL an altered /N: parser passed: " + name)
            failed += 1
    print("cdstub /N: %d lines, %d altered copies, %d failed" % (len(N_LINES), len(N_ALTERED), failed))
    return failed


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for name in ("nasm", "contract"):
        ap.add_argument("--" + name, required=True)
    for name in ("work", "obj"):
        ap.add_argument("--" + name, type=Path, required=True)
    ap.add_argument("--settings-count", type=int, required=True)
    altpar.add_arguments(ap)
    args = ap.parse_args()
    args.work = args.work.resolve()
    args.work.mkdir(parents=True, exist_ok=True)
    shell = S.assemble_shell(args, args.work, 1)
    source = S.REPO / "src/cdrom"
    device = assemble_device(args, args.work, source)
    checks(*shell, *device)
    print("cdstub: RDCUCD.SYS and the shell's hand-over to the VxD pass")
    if unit_switch(args.nasm, args.work / "units"):
        return 1

    def altered(item):
        name, label, old, new, expected = item
        folder = args.work / label.replace(" ", "-")
        folder.mkdir(exist_ok=True)
        path = (source if name == "rdcucd.asm" else S.REPO / "src/dos") / name
        text = path.read_text(encoding="ascii")
        if text.count(old) != 1:
            print("cdstub: %s: expected one place to alter, found %d" % (label, text.count(old)))
            return 1
        (folder / name).write_text(text.replace(old, new), encoding="ascii", newline="\r\n")
        try:
            if name == "rdcucd.asm":
                checks(*shell, *assemble_device(args, folder, folder))
            else:
                checks(*S.assemble_shell(args, folder, 1), *device)
        except (Failed, S.Stop, S.Unsupported) as error:
            if expected in str(error):
                print("cdstub: %s: rejected: %s" % (label, str(error)[:120]))
                return 0
            print("cdstub: %s: expected %r: %s" % (label, expected, error))
            return 1
        print("cdstub: %s: accepted" % label)
        return 1

    results = altpar.run_ordered(altered, ALTERED, altpar.jobs_from(args), suite="cdstub")
    if results is None:
        return 130
    if any(results):
        return 1
    print("cdstub: %d altered copies rejected" % len(ALTERED))
    return 0


if __name__ == "__main__":
    sys.exit(main())
