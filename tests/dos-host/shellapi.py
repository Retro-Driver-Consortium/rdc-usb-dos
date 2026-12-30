
#!/usr/bin/env python3
"""Run the assembled DOS API entry at the HMA and resident memory bounds."""

import argparse
from pathlib import Path
import re

import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE.parent / "boot"))
from rm386 import CPU, Stop, Unsupported, AX, BX, CX, DX, SP, BP, SI, DI, CS, DS, ES, SS, FS, GS  # noqa: E402


FIXTURE = """
bits 16
%include "rdcuapi.inc"
dw rdcu_api, res_end, busy, irq_onstk, api_busy, ho_on, core_ok, ho_owed
dw rdcu_timed, api_bounds, api_shell_lo, api_shell_hi, fail_stop, live_handle, v86_st
dw gate_vcpi
%if RDCU_API_V09
dw v86_owed, gate_vcpi_vec
%else
dw 0, 0
RDCU_TR_API_HELD equ 256
%endif
dw xms_only, apm_noxms, unsafe_dos, worker_held, race_held, gate_closes
dw rdcu_int2f, api_req, api_ptr
%if RDCU_API_V09
dw ptr_res, ptr_lin, ptr_image_lo, ptr_image_hi, stop_run, rst_on, c2_head
dw pointer_irq, pointer_timer, pointer_event
dw ser_rx_status_seg, stage_seg
%endif
%include "mux.inc"
%include "rdcucall.inc"
%include "ptrdata.inc"
emb_phys dd 70000h
emb_kb dw 16
c2_head db 0
c2_tail db 0
c2_on db 1
C2QLEN equ 8
c2q times C2QLEN * 4 db 0
ps2_state db 0
mb_dx dw 0
mb_dz db 0
mb_btn db 0
mb_seq db 0
mb_flags db 0
ptr_check_reader:
m33_fence:
        ret
wcb_answer:
        iret
aud_memory:
        ret
req_dos dd 0
req_i13 dd 0
s14_in db 0
s14_xfer: mov ax, RDCU_E_BADFN
    ret
in13 db 0
mx_id db 0C0h
core_ok db 1
SER_N equ 2
SER_RX equ 512
ser_rx_status_seg dw 0
busy db 0
irq_onstk db 0
ho_owed db 0
apm_noxms db 0
xms_only db 0
unsafe_dos db 0
worker_held db 0
race_held db 0
gate_closes db 0
reqptr dd 0
i13req times 24 db 0
RDCU_TA_DOS equ 2
RDCU_TA_I13 equ 3
RDCU_E_TIMER equ 2
RDCU_VDISK_CD equ 2                     ; rdcudos.asm
RDCU_VSEL_API equ 3                     ; rdcudos.asm
RDHO_RESULT.v86_entry equ 0             ; rdcuho.inc
ho_result dd 0                          ; no V86 entry: cdstub.py has that path
rdcu_vxd_here: cmp byte [cs:ho_result], 0 ; ZF: no driver in Windows to call
        ret
RDCU_TA_IRQ equ 9
RDCU_TA_START equ 6
; rdcu_timed also uses the serial request and frame constants from rdcui14.inc.
RDCU_TA_SER equ 12
L_STOP_GEN equ -12
stop_run db 0
stop_gen dw 0
RDCU_TR_STOPPED equ 16
mq_flags db 0
rst_on db 0
drv_lin dd 20000h
SEL_VCPI equ 30h
gdt times 9 dq 0
vcpi_pmentry dd 0
old2f dd 0
fail_stop db 0
live_handle db 1
irq_part:
e9_str:
e9_dec:
    ret
rdcu_rst_gate:
    stc
    ret
dos_safe:
    cmp byte [cs:unsafe_dos], 1
    cmc
    ret
%include "gate.inc"
%include "timed.inc"
    cmp ebx, RDCU_TA_API_STOP
    jne .api
    mov eax, -1
    cmp byte [cs:fail_stop], 0
    jne .done
    mov byte [cs:live_handle], 0
    mov eax, RDCU_TR_STOPPED
.done:
    ret
.api:
    cmp ebx, RDCU_TA_API_BOUNDED
    jne .done
    mov eax, -1
    cmp byte [cs:xms_only], 0
    je .entered
    cmp byte [cs:apm_noxms], 0
    jne .done
.entered:
    xor eax, eax
    cmp byte [cs:worker_held], 0
    je .reply
    mov eax, RDCU_TR_API_HELD
.reply:
    mov dword [cs:api_req], 3
    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_NODEV
    cmp byte [cs:live_handle], 0
    je .len
    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_OK
    cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_USB_POLL
    jne .len
    cmp dword [cs:api_blk+RDCU_REQ_ARG2], 1
    jne .len
    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_BUSY
    mov dword [cs:api_blk+RDCU_REQ_RETLEN], 5
    ret
.len:
    mov dword [cs:api_blk+RDCU_REQ_RETLEN], 0
    ret
rdcu_req_run:
%if RDCU_API_V09
    cmp byte [cs:pointer_event], 0
    je .gate
    cmp byte [cs:pointer_event], 8
    jne .irq
    int 08h
    jmp .gate
.irq:
    int 74h
.gate:
    cmp byte [cs:gate_closes], 0
    jne rdcu_req_aside
    cmp byte [cs:race_held], 0
    je .run
    cmp ecx, RDCU_TA_API_LARGE
    je .busy
.run:
    cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_SER_RESERVED_KICK
    je .badfn
    cmp word [cs:api_blk+RDCU_REQ_FN], 90h
    jb .reply
    cmp word [cs:api_blk+RDCU_REQ_FN], 92h
    ja .reply
.badfn:
    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_BADFN
    mov dword [cs:api_blk+RDCU_REQ_RETLEN], 0
    ret
.reply:
%endif
    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_OK
    mov dword [cs:api_blk+RDCU_REQ_RETLEN], RDCU_INFO_BYTES
    ret
.busy:
    mov word [cs:api_blk+RDCU_REQ_STATUS], RDCU_E_BUSY
    mov dword [cs:api_blk+RDCU_REQ_RETLEN], 5
    ret
rdcu_req_nready:                        ; rdcudos.asm's answer; no device request comes here
    hlt
%include "aside.inc"
%if RDCU_API_V09
pointer_event db 0
pointer_irq:
    push ax
    mov al, 20h
    out 0A0h, al
    out 20h, al
    pop ax
    jmp pointer_producer
pointer_timer:
    pushf
    call far [cs:pointer_old08]
pointer_producer:
    pusha
    push es
    mov ax, 3000h
    mov es, ax
    mov bx, 200h
    mov ax, 0C001h
    mov cx, 5054h
    int 2Fh
    pop es
    popa
    iret
pointer_old08 dw pointer_tick, 2000h
pointer_tick:
    iret
%endif
resident_end:
"""


class HmaCpu(CPU):
    def __init__(self):
        super().__init__()
        self.watched = ()
        self.accesses = []
        self.mem.extend(bytes(0xFFF0))
        self.enabled_during_call = False
        self.pic_isr = {}
        self.pic_mask = {}
        self.io_accesses = []

    def step(self):
        self.enabled_during_call |= bool(self.iflag)
        op = self.rd(CS, self.ip, 8)
        if op == 0x67 and self.rd(CS, self.ip + 1, 8) == 0xE3:  # JECXZ
            displacement = self.rd(CS, self.ip + 2, 8)
            if not self.get(CX, 32):
                self.ip += displacement if displacement < 128 else displacement - 256
            self.ip = (self.ip + 3) & 0xFFFF
            return
        if op in (0xE4, 0xE6):
            port = self.rd(CS, self.ip + 1, 8)
            self.io_accesses.append(port)
            if port in (0x20, 0xA0, 0x21, 0xA1):
                if op == 0xE4:
                    bank = self.pic_mask if port & 1 else self.pic_isr
                    self.put(AX, 8, bank.get(port, 0))
                elif port & 1:
                    self.pic_mask[port] = self.get(AX, 8)
                self.ip += 2
                return
        super().step()

    def watch(self, seg, off, bits):
        if self.watched:
            first = self.lin(seg, off)
            end = first + bits // 8
            for lo, hi in self.watched:
                if lo < end and first < hi:
                    self.accesses.append(first)

    def rd(self, seg, off, bits):
        self.watch(seg, off, bits)
        return super().rd(seg, off, bits)

    def wr(self, seg, off, bits, value):
        self.watch(seg, off, bits)
        super().wr(seg, off, bits, value)

    def lin(self, seg, off):
        return (self.s[seg] << 4) + (off & 0xFFFF)



def pool_kb(which):
    """Read a pool limit used by INIT from the generated settings table."""
    inc = Path(__file__).resolve().parents[2] / "src" / "dos" / "rdcuikey.inc"
    m = re.search(r"^RDCU_INI_DOSPOOLKB_%s\s+equ\s+(\d+)" % which, inc.read_text(encoding="ascii"), re.M)
    if not m:
        raise SystemExit("no RDCU_INI_DOSPOOLKB_%s in %s" % (which, inc))
    return int(m.group(1))
POOLMIN, POOLMAX = pool_kb("MIN"), pool_kb("MAX")

def fixture_cpu(code):
    cpu = HmaCpu()
    shell = 0x2000
    base = shell << 4
    cpu.mem[base:base + len(code)] = code
    struct.pack_into("<H", cpu.mem, 0x413, 640)
    cpu.s[CS], cpu.s[DS], cpu.s[SS] = shell, shell, 0x4000
    cpu.stops[0x5000, 0x100] = "returned"
    cpu.stops[shell, 0xFFFF] = "returned"
    return cpu


def run(cpu):
    try:
        cpu.run()
    except Stop as stop:
        if stop.why != "returned":
            raise


def near(cpu, entry):
    cpu.ip = entry
    cpu.r[SP] = 0x1000
    cpu.push(0xFFFF, 16)
    run(cpu)


def call(code, segment, offset, fn, entry, end_word=None, resident_end=None, set_byte=None,
         caller_if=1, cpu=None, arg2=0, payload=None, dirty=False):
    cpu = fixture_cpu(code) if cpu is None else cpu
    base = cpu.s[CS] << 4
    if end_word is not None:
        struct.pack_into("<H", cpu.mem, base + end_word, resident_end)
        # INIT records the same half-open range used by the resident entry.
        near(cpu, struct.unpack_from("<H", code, 18)[0])
    if set_byte is not None:
        cpu.mem[base + abs(set_byte)] = int(set_byte > 0)
    cpu.s[ES] = segment
    cpu.iflag = 0
    cpu.enabled_during_call = False
    cpu.r[AX], cpu.r[BX], cpu.r[SP] = 0xC001, offset, 0x1000
    cpu.ip = entry
    cpu.push(caller_if << 9, 16)
    cpu.push(0x5000, 16)
    cpu.push(0x100, 16)

    request = bytearray([0xA5] * 32)
    struct.pack_into("<H", request, 0, fn)
    # INFO reads no argument: they and rsv are 0, the kept answer too
    if fn == 1 and not dirty:
        request[4:16] = bytes(12)
        request[28:32] = bytes(4)
    if payload is not None or 0xA0 <= fn <= 0xAF:
        buf, size = (0, 0) if payload is None else payload
        struct.pack_into("<I", request, 16, size)
        struct.pack_into("<I", request, 24, buf)
    if fn == 0xA8:
        struct.pack_into("<I", request, 12, arg2)
    for i, byte in enumerate(request):
        cpu.wr(ES, offset + i, 8, byte)
    run(cpu)
    cpu.s[CS] = base >> 4
    reply = bytes(cpu.rd(ES, offset + i, 8) for i in range(32))
    return cpu.get(AX, 16), reply, request, cpu.iflag, cpu.enabled_during_call


def generic_hma_cases(version):
    status, length = (9, None) if version >= 9 else (1, 0)
    return [("generic HMA code %04Xh" % fn, 0xFFFF, 0xFFE0, fn, 0x2000, status, length)
            for fn in range(0xA0, 0xB0)]


def check_case(code, case, entry, end_word=None, caller_if=1, bounded=False, cpu=None, arg2=0, payload=None,
               dirty=False):
    label, segment, offset, fn, end, status, length, *guard = case
    ax, reply, expect, returned_if, enabled = call(
        code, segment, offset, fn, entry, end_word, end, *guard, caller_if=caller_if, cpu=cpu, arg2=arg2, payload=payload, dirty=dirty)
    if length is not None:
        struct.pack_into("<H", expect, 2, status)
        struct.pack_into("<I", expect, 20, length)
    if ax != status or reply != expect or returned_if != caller_if or (bounded and enabled):
        return "%s (AX=%04X, reply=%s, IF=%d/%d, enabled inside=%d)" % (
            label, ax, reply.hex(), returned_if, caller_if, enabled)
    return None


def shipped_command_ok(script):
    source = script.read_text(encoding="ascii")
    if script.suffix == ".ps1":
        default = "$ApiVersion = if ($env:RDCU_API_V09) { $env:RDCU_API_V09 } else { '1' }"
        define, argument = '$ApiDef = @("-DRDCU_API_V09=$ApiVersion")', "@ApiDef"
    else:
        default = "API_VERSION=${RDCU_API_V09:-1}"
        define, argument = 'API_DEF="-DRDCU_API_V09=$API_VERSION"', '"$API_DEF"'
    lines = [line for line in source.splitlines()
             if re.match(r"\s*run\s+.*rdcudos\.asm[\x22']?\s*$", line, re.I)
             and re.search(r"[/\\]RDCUDOS\.SYS\b", line, re.I)]
    release = [line for line in lines if "RDCU_TEST_BUILD" not in line]
    test = [line for line in lines if "-DRDCU_TEST_BUILD" in line]
    return (default in source and define in source and len(lines) == 2
            and len(release) == len(test) == 1
            and all(argument in line and "RDCU_API_V09" not in line for line in lines))


def assemble_shell(args, work, flag, source=None):
    binary = work / "RDCUDOS.SYS"
    symbols = work / "shell.map"
    dos = REPO / "src" / "dos"
    subprocess.run([args.nasm, "-f", "bin", "-DRDCU_API_V09=%d" % flag,
                    "-I" + str(work) + "/",
                    "-I" + str(dos) + "/", "-I" + str(REPO / "src" / "include") + "/",
                    "-I" + str(args.obj) + "/", "-DRDCU_CONTRACT=" + args.contract,
                    f"-DRDHO_CORE_SETTING_COUNT={args.settings_count}",
                    "--before", "[map symbols %s]" % symbols, "-o", str(binary),
                    str(source or dos / "rdcudos.asm")], check=True)
    offsets = {name: int(value, 16) for value, name in re.findall(
        r"^\s*[0-9A-Fa-f]+\s+([0-9A-Fa-f]+)[ \t]+([\w.]+)$",
        symbols.read_text(encoding="ascii"), re.M)}
    return binary.read_bytes(), offsets


def flag_off_c_paths(service, api):
    def flag_off(lines):
        active = True
        output = []
        for line in lines.splitlines():
            if line == "#if RDCU_API_V09":
                active = False
            elif line == "#else":
                active = not active
            elif line == "#endif":
                active = True
            elif active:
                output.append(line)
        return "\n".join(output)

    first = service.index("void RdcuSvcXferKept(")
    end = service.index("\n}", first) + 2
    kept = flag_off(service[first:end])
    first = api.index("#if RDCU_API_V09\nstatic void serve(")
    end = api.index("/* the worker after each pass", first)
    serve = flag_off(api[first:end])
    return (kept == """void RdcuSvcXferKept(RDCU_HOST *host, RDCU_XFER *xfer)
{
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->xfer_kept != RDCU_NULL) rdcu_hcc_bind->xfer_kept(xfer);
    host->kept_xfers++;
}"""
            and serve.startswith("static void serve(void)\n{")
            and "r->status = rdcu_api_call(r, NULL);" in serve
            and "        serve();\n        return;" in serve
            and "if (sh != NULL && sh->req.state == RDCU_RQ_TAKEN) serve();" in serve)


def published_version_ok(code, offsets, expected):
    cpu = fixture_cpu(code)
    shell = cpu.s[CS]
    cpu.r[AX], cpu.r[SP] = 0xC000, 0x1000
    cpu.ip = offsets["rdcu_mx"]
    cpu.push(0x200, 16)
    cpu.push(0x5000, 16)
    cpu.push(0x100, 16)
    run(cpu)
    return (cpu.get(AX, 16) == 0xC0FF and cpu.get(DX, 16) == expected
            and cpu.s[ES] == shell and cpu.get(DI, 16) == offsets["pb"]
            and code[offsets["pb"]:offsets["pb"] + 6] == struct.pack("<4sH", b"RDCB", expected))


def layout_ok(code, offsets):
    expected = dict(api_req=0, api_kept=8, api_blk=116, api_ptr=148,
                    api_shell_lo=152, api_shell_hi=156)
    if any(offsets[name] - offsets["api_req"] != off for name, off in expected.items()):
        return False
    cpu = fixture_cpu(code)
    base = cpu.s[CS] << 4
    struct.pack_into("<I", cpu.mem, base + offsets["drv_lin"], base)
    for end in ("irq_part", "resident_end"):
        struct.pack_into("<H", cpu.mem, base + offsets["res_end"], offsets[end])
        near(cpu, offsets["api_bounds"])
        lo, hi = struct.unpack_from("<II", cpu.mem, base + offsets["api_shell_lo"])
        if (lo, hi) != (base, base + offsets[end]):
            return False
        if not all(lo <= base + offsets[name] <= hi - 16 for name in ("pb", "api_ptr", "pb_sync")):
            return False
    return True


def assemble_fixture(args, work, version, call_source=None, timed_source=None, expect_failure=False,
                     omit_large_aside=False, gate_source=None):
    dos = REPO / "src" / "dos"
    gate = (dos / "rdcuwin.inc").read_text(encoding="ascii") if gate_source is None else gate_source
    timed = (dos / "rdcures.inc").read_text(encoding="ascii") if timed_source is None else timed_source
    work.mkdir(parents=True, exist_ok=True)
    first = timed.index("; Record 0049, section 8.")
    data = timed[first:timed.index("%endif", first)]
    (work / "ptrdata.inc").write_text("%if RDCU_API_V09\n" + data + "%endif\n",
                                      encoding="ascii", newline="\r\n")
    mux = (dos / "rdcumx.inc").read_text(encoding="ascii")
    dispatch = timed[timed.index("rdcu_int2f:"):timed.index(".w:     cmp ax, 1605h")]
    mux = dispatch + ".w: iret\n" + mux[mux.index("rdcu_mx:"):mux.index(".n3:    cmp al")]
    (work / "mux.inc").write_text(mux + ".n3: iret\n", encoding="ascii", newline="\r\n")
    (work / "shellapi.asm").write_text(FIXTURE, encoding="ascii", newline="\r\n")
    (work / "gate.inc").write_text(gate[gate.index("\nvm_adopt:") + 1:gate.index("; A request the gate")],
                                   encoding="ascii", newline="\r\n")
    aside = gate[gate.index("rdcu_req_aside:"):gate.index("; INT 2Fh 1605h")]
    if omit_large_aside:
        aside = aside.replace("cmp ecx, RDCU_TA_API_LARGE", "cmp ecx, RDCU_TA_API")
    (work / "aside.inc").write_text(aside, encoding="ascii", newline="\r\n")
    (work / "timed.inc").write_text(timed[timed.index("\nrdcu_timed:") + 1:timed.index(".go2:")] + ".go2:\n",
                                    encoding="ascii", newline="\r\n")
    if call_source is not None:
        (work / "rdcucall.inc").write_text(call_source, encoding="ascii", newline="\r\n")
    binary = work / "shellapi.bin"
    result = subprocess.run([args.nasm, "-f", "bin", "-I" + str(work) + "/",
                             "-I" + str(REPO / "src" / "include") + "/", "-I" + str(dos) + "/",
                             "-o", str(binary), "-DRDCU_API_V09=%d" % version,
                             str(work / "shellapi.asm")], check=not expect_failure,
                            capture_output=expect_failure, text=expect_failure)
    if expect_failure:
        return result.returncode != 0 and "TIMES value" in result.stderr
    return binary.read_bytes()


def reserved_serial_cases(code):
    ho_on, = struct.unpack_from("<H", code, 10)
    v86_owed, = struct.unpack_from("<H", code, 32)
    return (
        ("reserved serial function while V86 stop is owed", 0x3000, 0, 0x82, 0x2000, 1, 0, v86_owed),
        ("reserved serial function with the host gate closed", 0x3000, 0, 0x82, 0x2000, 1, 0, ho_on),
    )


def bounded_cases(busy, irq_onstk, api_busy, ho_on, core_ok, ho_owed):
    cases = []
    for fn in (0xA1, 0xA8, 0xA9):
        for label, status, length, guard in (
            ("direct", 0, 0, ()),
            ("image busy", 5, 5, (busy,)),
            ("timer stack active", 5, 5, (irq_onstk,)),
            ("API reentry", 5, None, (api_busy,)),
            ("DOS gate shut", 7, 0, (ho_on,)),
            ("no core", 6, 0, (-core_ok,)),
            ("start owed", 5, 5, (ho_owed,)),
        ):
            cases.append(("%04Xh %s" % (fn, label), 0x3000, 0, fn, 0x2000, status, length, *guard))
        cases.append(("%04Xh bad request address" % fn, 0x1FFE, 1, fn, 0x2000, 9, None))
    return cases


def pool_switch(code, symbols, line):
    cpu = fixture_cpu(code)
    base = cpu.s[CS] << 4
    cpu.mem[0x30000:0x30000 + len(line)] = line
    cpu.s[ES] = 0x3000
    cpu.put(SI, 16, 0)
    near(cpu, symbols["rdcu_switches"])
    offsets = [base + symbols[name] for name in ("rdcu_pool", "rdcu_xferpool")]
    early = tuple(struct.unpack_from("<I", cpu.mem, at)[0] for at in offsets)
    late = b"/POOL:6592 /XFERPOOL:256\0"
    cpu.mem[0x30000:0x30000 + len(late)] = late
    cpu.mem[base + symbols["ini_pass"]] = 2
    cpu.put(SI, 16, 0)
    near(cpu, symbols["rdcu_switches"])
    assert tuple(struct.unpack_from("<I", cpu.mem, at)[0] for at in offsets) == early
    return tuple(size // 1024 for size in early)


def xms_place(code, symbols, free, kb, version=0x0300, refuse=(), stuck=(), no88=False, locked=(), tried=None, again=None,
              asked=None):
    """xms_alloc_high against a model of an XMS driver's free list (KB, lowest block that
    fits): AX, our block as (start, size), the free blocks left and the handles held."""
    cpu = fixture_cpu(code)
    shell = cpu.s[CS]
    struct.pack_into("<HH", cpu.mem, (shell << 4) + symbols["xmsentry"], 0, 0x5000)
    cpu.stops[0x5000, 0] = "xms"
    free = sorted(free)
    held, allocations, held_locks = {}, 0, set()

    def largest():
        size = max((n for _, n in free), default=0)
        return min(size, 0xFFFF) if version < 0x0300 else size

    cpu.ip = symbols["xms_alloc_high"]
    cpu.r[SP] = 0x1000
    cpu.push(0xFFFF, 16)
    cpu.put(DX, 16, kb)
    cpu.put(BX, 32, 0x5A5A1234)
    cpu.put(CX, 32, 0xA5A54321)
    while True:
        try:
            cpu.run()
        except Stop as stop:
            if stop.why == "returned":
                break
            if stop.why != "xms":
                raise
            fn = cpu.get(AX, 16) >> 8
            if asked is not None:
                asked.append(fn)
            if fn == 0x00:
                cpu.put(AX, 16, version)
            elif fn == 0x08:
                cpu.put(AX, 16, largest())
            elif fn == 0x88:
                cpu.put(AX, 32, largest())
                cpu.put(BX, 16, (cpu.get(BX, 16) & 0xFF00) | (0x80 if no88 else 0))
                cpu.put(CX, 32, 0x01FFFFFF)
            elif fn in (0x09, 0x89):
                want = cpu.get(DX, 32 if fn == 0x89 else 16)
                allocations += 1
                at = next((i for i, (_, n) in enumerate(free) if n >= want), None)
                if at is None or allocations in refuse:
                    cpu.put(AX, 16, 0)
                else:
                    start, size = free.pop(at)
                    if size > want:
                        free.insert(at, (start + want, size - want))
                    handle = 0x40 + allocations
                    held[handle] = (start, want)
                    cpu.put(AX, 16, 1)
                    cpu.put(DX, 16, handle)
            elif fn == 0x0A:
                # A locked block is refused too, as HIMEM does.
                if cpu.get(DX, 16) - 0x40 in stuck or cpu.get(DX, 16) in held_locks:
                    if tried is not None:
                        tried.append(len(asked) if asked is not None else fn)
                    cpu.put(AX, 16, 0)
                    cpu.ip = cpu.pop(16)
                    cpu.s[CS] = cpu.pop(16)
                    continue
                free.append(held.pop(cpu.get(DX, 16)))
                free.sort()
                i = 1
                while i < len(free):
                    if free[i - 1][0] + free[i - 1][1] == free[i][0]:
                        free[i - 1:i + 1] = [(free[i - 1][0], free[i - 1][1] + free[i][1])]
                    else:
                        i += 1
                cpu.put(AX, 16, 1)
            elif fn == 0x0C:            # lock: the physical address in DX:BX
                address = held[cpu.get(DX, 16)][0] * 1024
                held_locks.add(cpu.get(DX, 16))
                cpu.put(AX, 16, 1)
                cpu.put(BX, 16, address & 0xFFFF)
                cpu.put(DX, 16, address >> 16)
            elif fn == 0x0D:
                failed = cpu.get(DX, 16) - 0x40 in locked
                if failed and tried is not None:
                    tried.append(len(asked) if asked is not None else fn)
                cpu.put(AX, 16, 0 if failed else 1)
                if not failed:
                    held_locks.discard(cpu.get(DX, 16))
            else:
                raise AssertionError("XMS function %02X" % fn)
            cpu.ip = cpu.pop(16)
            cpu.s[CS] = cpu.pop(16)
    ax = cpu.get(AX, 16)
    if again is not None:           # the caller's second try: its answer and what it asked
        cpu.ip = symbols["xms_alloc_high"]
        cpu.r[SP] = 0x1000
        cpu.push(0xFFFF, 16)
        cpu.put(DX, 16, kb)
        calls = []
        try:
            cpu.run()
        except Stop as stop:
            calls.append(stop.why)
        again.extend((cpu.get(AX, 16), calls))
    ours = held.get(cpu.get(DX, 16)) if ax == 1 else None
    assert (cpu.get(BX, 32), cpu.get(CX, 32)) == (0x5A5A1234, 0xA5A54321) or not cpu.mem, "EBX, ECX not kept"
    return ax, ours, free, len(held)


def xms_place_failures(code, symbols):
    """Our block goes to the top of the largest free block: the largest free block then
    starts where it did (Windows 3.0 stops at its logo where it starts above 16 MB)."""
    kb, low = 5372, 1088
    machines = [("%d MB" % mb, [(low, mb * 1024 - low)]) for mb in (8, 16, 32, 64, 128, 512)]
    machines += [("a small block below", [(low, 2000), (8192, 57344)]),
                 ("the larger block below", [(low, 40000), (48000, 9000)]),
                 ("a block above that the filler fits", [(low, 30000), (40000, 29000)])]
    for label, free in machines:
        for version in (0x0200, 0x0300):
            if version < 0x0300 and max(a + n for a, n in free) > 65536:
                continue
            first = max(free, key=lambda b: b[1])
            ax, ours, left, held = xms_place(code, symbols, list(free), kb, version)
            top = first[0] + first[1]
            kept = max(left, key=lambda b: b[1], default=(0, 0))
            fits = first[1] - kb > max([n for a, n in free if a != first[0]], default=0)
            good = ax == 1 and held == 1 and ours and ours[1] == kb
            if good and fits:
                good = ours[0] == top - kb and kept[0] == first[0]
            yield None if good else "xms placement %s XMS %04X: AX %d block %r, largest free %r, %d held" % (
                label, version, ax, ours, kept, held)
    # Free memory in pieces: (start, size) of our block and of the largest free block after.
    for label, free, block, largest in (
            ("a lower low piece, a high one", [(low, 15296), (17408, 12000)], (17408, kb), (low, 15296)),
            ("two large pieces (a limit: no claim)", [(low, 30000), (40000, 29000)], None, None),
            ("the larger piece above", [(low, 4000), (20000, 40000)], None, None),
            ("every piece above", [(20000, 9000), (32768, 8000)], None, None)):
        ax, ours, left, held = xms_place(code, symbols, list(free), kb)
        kept = max(left, key=lambda b: b[1], default=(0, 0))
        good = ax == 1 and held == 1 and ours and ours[1] == kb
        if good and block:
            good = ours == block
        if good and largest:
            good = kept[0] == largest[0] and (largest[1] is None or kept == largest)
        yield None if good else "xms placement pieces, %s: AX %d block %r, largest free %r, %d held" % (
            label, ax, ours, kept, held)
    ax, ours, left, held = xms_place(code, symbols, [(low, 64448)], kb, no88=True)
    yield None if ax == 1 and held == 1 and ours == (low + 64448 - kb, kb) \
        else "xms placement, 88h refused: AX %d block %r, %d held" % (ax, ours, held)
    # Any block of the run that cannot be freed or unlocked fails the allocation; what stays
    # held is that block alone.
    split = [(low, 15296), (17408, 12000)]
    for label, free in (("one piece", [(low, 64448)]), ("split", split)):
        for n in range(1, 10):
            for kind in ("stuck", "locked"):
                tried, asked, again = [], [], []
                ax, ours, left, held = xms_place(code, symbols, list(free), kb, tried=tried, asked=asked,
                                                 again=again, **{kind: (n,)})
                if tried:
                    after = asked[tried[0]:]
                    # one block stays held, no further block is taken, and a second call asks nothing
                    yield None if ax != 1 and held == 1 and again == [0, ["returned"]] and not {0x09, 0x89} & set(after) \
                        else "xms placement, cleanup failed (%s, %s %d): AX %d, %d held, %r, again %r" % (
                            label, kind, n, ax, held, after, again)
    # The filler not freed: the block is not looked at, so a second refusal cannot hold another.
    ax, ours, left, held = xms_place(code, symbols, list(split), kb, stuck=(1,), locked=(3,))
    yield None if ax != 1 and held == 1 else "xms placement, cleanup failed twice: AX %d, %d held" % (ax, held)
    # No block behind the filler and the filler not freed: no plain block is taken either.
    tried, asked = [], []
    ax, ours, left, held = xms_place(code, symbols, list(split), kb, refuse=(2,), stuck=(1,), tried=tried, asked=asked)
    after = asked[tried[0]:]
    yield None if ax != 1 and held == 1 and not {0x09, 0x89} & set(after) \
        else "xms placement, no room and the filler not freed: AX %d, %d held, %r" % (ax, held, after)
    plain = [(low, 64448)]
    for label, refuse in (("no filler", (1,)), ("no room beside the filler", (2,))):
        ax, ours, left, held = xms_place(code, symbols, list(plain), kb, refuse=refuse)
        yield None if ax == 1 and held == 1 and ours == (low, kb) and left == [(low + kb, 64448 - kb)] \
            else "xms placement %s: AX %d block %r free %r, %d held" % (label, ax, ours, left, held)
    for free in ([(low, kb - 1)], [(low, 100)], []):
        ax, ours, left, held = xms_place(code, symbols, list(free), kb)
        yield None if ax != 1 and not held and left == free \
            else "xms placement without room: AX %d, %d held, free %r" % (ax, held, left)
    ax, ours, left, held = xms_place(code, symbols, [(low, kb)], kb)
    yield None if ax == 1 and ours == (low, kb) and held == 1 else "xms placement exact fit: AX %d %r" % (ax, ours)


XMS_PLACE_ALTERED = (
    ("no filler", ".call:  call far [xmsentry]\n", ".call:  xor ax, ax\n", "xms placement 32 MB"),
    ("XMS 3.0 sizes not asked", "        jb .v2\n", "        jmp .v2\n", "xms placement 128 MB"),
    ("filler kept", "        mov dx, [xah_fill]\n        call xah_free\n", "        mov dx, [xah_fill]\n",
     "xms placement 8 MB"),
    ("pieces not weighed", "        jne .zero\n        call xah_above_16m\n", "        jne .zero\n        jmp .again\n",
     "xms placement pieces"),
    ("failed cleanup unseen", "        mov byte [xah_bad], 1\n", "", "xms placement, cleanup failed"),
    ("a second try made", "        cmp byte [xah_bad], 0\n        jne .zero\n        mov ah, 00h",
     "        mov byte [xah_bad], 0\n        mov ah, 00h", "xms placement, cleanup failed"),
    ("looked at after a filler held", "        cmp byte [xah_bad], 0           ; no further block after one that stayed held\n        jne .ret\n",
     "", "xms placement, cleanup failed twice"),
    ("plain block after a filler held", "        cmp byte [xah_bad], 0           ; not after a filler that stayed held\n        jne .out\n",
     "", "xms placement, no room and the filler"),
    ("filler taken after a block held", "        cmp byte [xah_bad], 0\n        jne .none\n", "",
     "xms placement, cleanup failed"),
)


def pool_allocation(code, symbols, pool_kb, refuse=0, lock_first=0x02001000, mapped_kb=1032):
    cpu = fixture_cpu(code)
    shell = cpu.s[CS]
    base = shell << 4
    struct.pack_into("<I", cpu.mem, base + symbols["imgtotal"], (mapped_kb - 16) * 1024)
    struct.pack_into("<I", cpu.mem, base + symbols["rdcu_pool"], pool_kb * 1024)
    struct.pack_into("<HH", cpu.mem, base + symbols["xmsentry"], 0, 0x5000)
    cpu.stops[shell, symbols["xms_alloc_high"]] = "allocate"
    cpu.stops[0x5000, 0] = "xms"
    requests = []
    xms_calls = []
    cpu.ip = symbols["core_emb_alloc"]
    cpu.r[SP] = 0x1000
    cpu.push(0xFFFF, 16)
    while True:
        try:
            cpu.run()
        except Stop as stop:
            if stop.why == "returned":
                break
            if stop.why == "allocate":
                requests.append(cpu.get(DX, 16))
                cpu.put(AX, 16, 0 if len(requests) == refuse else 1)
                cpu.put(DX, 16, 0x40 + len(requests))
                cpu.ip = cpu.pop(16)
                continue
            if stop.why != "xms":
                raise
            fn = cpu.get(AX, 16) >> 8
            xms_calls.append(fn)
            cpu.put(AX, 16, 1)
            if fn == 0x0c:
                address = lock_first if len(requests) == 1 else 0x02001000
                if address:
                    cpu.put(BX, 16, address & 0xffff)
                    cpu.put(DX, 16, address >> 16)
                else:
                    cpu.put(AX, 16, 0)
            cpu.ip = cpu.pop(16)
            cpu.s[CS] = cpu.pop(16)
    reserved = struct.unpack_from("<I", cpu.mem, base + symbols["xfer_reserved"])[0] // 1024
    phys = struct.unpack_from("<I", cpu.mem, base + symbols["pd_phys"])[0]
    return requests, xms_calls, reserved, phys


def foreground_cases(code):
    entry, end_word = struct.unpack_from("<2H", code)
    xms, apm, dos, held, race, gate = struct.unpack_from("<6H", code, 36)

    for fn in (0xA1, 0xA8, 0xA9):
        for label, caller_if, guard, pic, status in (
            ("foreground uses XMS once", 1, None, None, 0),
            ("caller IF clear", 0, None, None, 5),
            ("APM inhibits XMS", 1, apm, None, 5),
            ("DOS active", 1, dos, None, 5),
            ("PIC IRQ active", 1, None, 0x20, 5),
            ("slave PIC IRQ active", 1, None, 0xA0, 5),
        ):
            cpu = fixture_cpu(code)
            base = cpu.s[CS] << 4
            cpu.mem[base + xms] = 1
            if guard is not None:
                cpu.mem[base + guard] = 1
            if pic is not None:
                cpu.pic_isr[pic] = 1
            case = ("%04Xh %s" % (fn, label), 0x3000, 0, fn, 0x2000, status, status)
            yield check_case(code, case, entry, end_word, caller_if, True, cpu)

    for label, guard, bounded, status, length in (
        ("worker held", held, True, 5, 5),
        ("worker races admission", race, False, 5, 5),
        ("gate closes before large POLL", gate, False, 7, 0),
    ):
        cpu = fixture_cpu(code)
        cpu.mem[(cpu.s[CS] << 4) + guard] = 1
        yield check_case(code, (label, 0x3000, 0, 0xA8, 0x2000, status, length),
                         entry, end_word, bounded=bounded, cpu=cpu, arg2=1)


def recovery_cases(code, vcpi=False):
    entry, end_word, _, _, _, _, _, _, timed, _, _, _, fail_stop, live_handle, v86_st, gate_vcpi, owed, vector = (
        struct.unpack_from("<18H", code))
    cpu = fixture_cpu(code)
    base = cpu.s[CS] << 4
    if vcpi:
        struct.pack_into("<I", cpu.mem, base + vector, 0x12340000)
        cpu.mem[base + gate_vcpi] = 1
        struct.pack_into("<I", cpu.mem, 0x67 * 4, 0x43210000)
        cpu.ints[0x67] = lambda cpu: cpu.put(AX, 16, 0)
    cpu.msw = 1

    def poll(label, status):
        return check_case(code, (label, 0x3000, 0, 0xA8, 0x2000, status, 0),
                          entry, end_word, caller_if=0, bounded=True, cpu=cpu)

    def timer():
        cpu.r[AX], cpu.r[BX] = 2, 0
        near(cpu, timed)

    yield poll("POLL while standing aside", 7)
    expected = 1 if vcpi else 2
    yield None if cpu.mem[base + v86_st] == expected and cpu.mem[base + owed] else "V86 transition did not keep the expected host gate"
    if vcpi:
        yield check_case(code, ("ordinary DOS interface through chained VCPI", 0x3000, 0,
                                1, 0x2000, 0, 108), entry, end_word, cpu=cpu)
        yield check_case(code, ("higher function reaches legacy dispatch through chained VCPI",
                                0x3000, 0, 0xB0, 0x2000, 0, 108), entry, end_word, cpu=cpu)
    timer()
    yield None if cpu.mem[base + live_handle] == 1 else "entered image in an unsupported V86 host"
    if vcpi:
        struct.pack_into("<I", cpu.mem, 0x67 * 4, 0x12340000)
    else:
        cpu.msw = 0
    yield poll("POLL before recovery stop", 7)
    cpu.mem[base + fail_stop] = 1
    timer()
    yield poll("POLL after recovery stop was refused", 7)
    cpu.mem[base + fail_stop] = 0
    timer()
    yield poll("POLL after recovery stop revoked the old handle", 2)
    yield None if not cpu.mem[base + owed] else "successful recovery left the stop owed"


def legacy_sideband_cases(code):
    entry, end_word, _, _, _, ho_on = struct.unpack_from("<6H", code)
    status_segment, staging_segment = struct.unpack_from("<HH", code, 74)
    shell_hi, = struct.unpack_from("<H", code, 22)

    def allocation(cpu, segment, placed=True, sideband=True):
        struct.pack_into("<H", cpu.mem, PTR_BASE + end_word, 0x2000)
        near(cpu, struct.unpack_from("<H", code, 18)[0])
        if sideband:
            struct.pack_into("<H", cpu.mem, PTR_BASE + status_segment, segment)
        if placed:
            struct.pack_into("<H", cpu.mem, PTR_BASE + staging_segment, segment - 0x100)
            struct.pack_into("<I", cpu.mem, PTR_BASE + shell_hi, (segment << 4) + 1024 * sideband)

    cpu = fixture_cpu(code)
    allocation(cpu, 0xc900, placed=False)
    yield check_case(code, ("discarded serial area cannot reserve a sideband", 0xc900, 0, 1,
                            0x2000, 0, 108), entry, cpu=cpu)
    for label, segment, offset, refused in (
        ("last request byte in status range", 0xc8fe, 1, True),
        ("request ends at walk start", 0xc8c8, 0, False),
        ("request aliases status start", 0xc8ff, 16, True),
        ("request starts at status end", 0xc940, 0, False),
    ):
        cpu = fixture_cpu(code)
        allocation(cpu, 0xc900)
        yield check_case(code, (label, segment, offset, 1, 0x2000,
                               9 if refused else 0, None if refused else 108),
                         entry, cpu=cpu)
    cpu = fixture_cpu(code)
    allocation(cpu, 0xffc0)
    yield check_case(code, ("legacy request at first HMA byte", 0xffff, 0x10, 1, 0x2000, 0, 108),
                     entry, cpu=cpu)
    for offset, refused in ((0xff95, True), (0xff94, False)):
        cpu = fixture_cpu(code)
        allocation(cpu, 0xffc0)
        yield check_case(code, ("kept INFO at top of HMA", 0x3000, 0, 1,
                               0x2000, 9 if refused else 0, 0 if refused else 108, ho_on),
                         entry, cpu=cpu, payload=(0xffff0000 | offset, 108))
    cpu = fixture_cpu(code)
    allocation(cpu, 0xffc0)
    yield check_case(code, ("kept INFO with arguments it does not read", 0x3000, 0, 1,
                           0x2000, 9, 0, ho_on),
                     entry, cpu=cpu, payload=(0xffff0000 | 0xff94, 108), dirty=True)
    for label, address, refused in (
        ("kept INFO ending at staging start", 0xc7f90004, False),
        ("kept INFO crossing staging start", 0xc7f90005, True),
        ("kept INFO buffer in public staging", 0xc8000020, True),
    ):
        cpu = fixture_cpu(code)
        allocation(cpu, 0xc900)
        first = (address >> 16) * 16 + (address & 0xffff)
        original = bytes([0xA5]) * 108
        cpu.mem[first:first + len(original)] = original
        failure = check_case(code, (label, 0x3000, 0, 1,
                                   0x2000, 9 if refused else 0, 0 if refused else 108, ho_on),
                             entry, cpu=cpu, payload=(address, len(original)))
        changed = cpu.mem[first:first + len(original)] != original
        yield failure or (label + " (buffer changed)" if refused and changed else None)


def staging_caller_cases(code, pointer=True):
    entry, end_word, _, _, _, ho_on = struct.unpack_from("<6H", code)
    shell_hi, = struct.unpack_from("<H", code, 22)
    status_segment, staging_segment = struct.unpack_from("<HH", code, 74)

    for sideband in (False, True):
        layout = "with sideband" if sideband else "without sideband"
        cpu = pointer_cpu(code)
        stage = 0x3800
        struct.pack_into("<H", cpu.mem, PTR_BASE + staging_segment, stage)
        if sideband:
            struct.pack_into("<H", cpu.mem, PTR_BASE + status_segment, stage + 0x100)
        struct.pack_into("<I", cpu.mem, PTR_BASE + shell_hi, (stage << 4) + 4096 + 1024 * sideband)
        if pointer:
            label = "pointer MAILBOX frame in walk " + layout
            try:
                ax, original, reply = pointer_call(cpu, fn=0x92, request=(stage, 0xca0),
                                                   payload=PTR_REPORT, unread=("request",))
                assert ax == 9 and reply == original, "AX=%04X" % ax
            except AssertionError as error:
                yield "%s (%s)" % (label, error)
            else:
                yield None
        else:
            label = "kept INFO buffer in walk " + layout
            walk = (stage << 4) + 0xca0
            original = bytes([0xA5]) * 108
            cpu.mem[walk:walk + len(original)] = original
            failure = check_case(code, (label, 0x3000, 0, 1, 0x2000, 9, 0, ho_on),
                                 entry, cpu=cpu, payload=((stage << 16) | 0xca0, len(original)))
            yield failure or (label + " (walk changed)" if cpu.mem[walk:walk + len(original)] != original else None)
            yield check_case(code, ("legacy frame in walk " + layout, stage, 0xca0, 1,
                                    0x2000, 9, None), entry, cpu=cpu)


def caller_memory_cases(code):
    entry, end_word = struct.unpack_from("<2H", code)
    cpu = fixture_cpu(code)
    struct.pack_into("<H", cpu.mem, 0x413, 600)
    for label, ptr, size, status, length in (
        ("payload ends at BIOS conventional ceiling", 0x95FF0000, 16, 0, 108),
        ("payload crosses BIOS conventional ceiling", 0x95FF0000, 17, 9, None),
        ("payload in allocated UMB", 0xC8000000, 16, 9, None),
        ("payload in HMA", 0xFFFF0020, 16, 9, None),
        ("payload address arithmetic wraps", 0xFFFF0020, 0xFFFFFFFF, 9, None),
    ):
        yield check_case(code, (label, 0x3000, 0, 0xA3, 0x2000, status, length), entry, end_word,
                         cpu=cpu, payload=(ptr, size))


# No Windows unit chooses an interface function by its number, so none has to answer
# 00A0h to 00AFh. The CD request (record 0010, section 21.1) brings the VxD the
# interface's request block for one function: a unit may name the block when it reads
# the function number once, to refuse every function but that one with BADFN.
# tests/win386/diskcd.h sends it all sixteen, and tests/win386/diskalt.py serves them.
ONE_FUNCTION = re.compile(r"\b\w+(?:\.|->)fn\s*!=\s*RDCU_FN_CDREQ\s*\?\s*RDCU_E_BADFN\s*:")
# RDCU_API_V09 is the build's choice of interface version, not the interface's code.
WIN_API = re.compile(
    r"\b(?:rdcu_api(?!_V09\b)\w*|rdcuapireq|"
    r"rdcuapi\.(?:asm|c|inc)|rdcu(?:apic|apid|call|usbc)\.(?:asm|c|inc|h)|"
    r"RDCU_FN_USB_\w+|Hook_(?:(?:V86|PM)_)?Int_Chain)\b|"
    r"\bint\s+(?:0x2f|0?2fh|47)\b", re.I)


# The one interrupt the Windows front end takes: the VxD's INT 24h during its flush at
# the exit (record 0010), no dispatcher of requests. The service's row in the build, and
# in the assembly the whole of the hook.
INT24_ROW = '("VMM", "Hook_V86_Int_Chain"): 0x41,'
INT24_HOOK = re.compile(r"mov\s+eax,\s*24h\s+mov\s+esi,\s*dos_critical\s+service\s+00010041h")


# The optional parts (record 0010, section 23) take the request block by the table of
# rdcuvpart.c, whose ranges are the parts' own and hold none of 00A0h to 00AFh: a unit
# of theirs may name the block, and nothing else of the interface.
PART_BLOCK_UNITS = ("rdcuvpart.c", "rdcuvprt.h", "rdcuvser.c", "rdcuvsnd.c", "rdcuvsnd.h", "rdcuvsnc.c",
                    "rdcuvcam.c")
# The sound part hands a sound call on to the interface's sound side. That is no
# dispatcher of the whole interface while it takes sound functions only and answers
# every other number with BADFN.
SOUND_UNITS = ("rdcuvsnd.c", "rdcuvsnd.h")
SOUND_SIDE = re.compile(r"^unsigned short rdcu_api_sound\(.*?^}", re.M | re.S)
# The shared audio code calls the interface's side to save a volume. A part unit that
# saves none holds that function empty: no request reaches it.
EMPTY_SAVE = re.compile(r"\bvoid rdcu_api_audsave\(unsigned long dev\)\s*\{\s*\(void\)dev;\s*\}")
PART_RANGE = re.compile(r"^static const unsigned short range\[RDCU_VPART_COUNT\]\[2\] = \{(.*?)^\};",
                        re.M | re.S)


# The build compiles that side for the sound part, from the interface's source, with
# the switch that leaves only the sound calls in.
SOUND_SOURCES = ('"sound": ("src/win386/rdcuvsnd.c", "src/win386/rdcuvsnc.c", '
                 '"src/common/rdcuapi.c",\n                        "src/win386/rdcuvaen.c", "src/win386/rdcuvasy.c"),')
SOUND_FLAGS = '"sound": ("-dRDCU_DOS_AUDIO", "-dRDCU_API_SOUND_ONLY", "-dRDCU_API_V09=1", "-wcd=202")'


def sound_view(source):
    """the lines of rdcuapi.c left when RDCU_API_SOUND_ONLY is defined; other conditions are kept"""
    out, stack = [], []
    for line in re.sub(r"/\*.*?\*/|//[^\n]*", "", source.replace("\r\n", "\n"), flags=re.S).split("\n"):
        word = line.split()
        head = word[0] if word else ""
        if head in ("#if", "#ifdef", "#ifndef"):
            known = word[1:] == ["RDCU_API_SOUND_ONLY"] and head != "#if"
            stack.append((known, head != "#ifndef" if known else True))
        elif head in ("#else", "#elif") and stack:
            known, on = stack[-1]
            stack[-1] = (known and head == "#else", not on if known and head == "#else" else True)
        elif head == "#endif" and stack:
            stack.pop()
        elif all(on for _, on in stack):
            out.append(line)
    return "\n".join(out)


# what the sound side brings in and calls; a new one of either needs a look and a line here
SOUND_INCLUDES = ["<stddef.h>", '"rdcuapic.h"', '"rdcuxfer.h"', '"rdcucamg.h"', '"rdcuauen.h"']
SOUND_CALLS = {"rdcu_api_sound", "switch", "sound", "api_audio_devs", "api_audio_mix",
               "api_audio_midi", "api_audio_midiin"}


def sound_side_only(source):
    """Built for sound alone, the interface reads the function number once, in the switch of
    rdcu_api_sound, whose cases are sound functions by name, and names no raw transfer."""
    if re.search(r"#\s*(?:undef|define)\s+RDCU_API_SOUND_ONLY\b", source):
        return False
    view = sound_view(source)
    found = SOUND_SIDE.search(view)
    if not found or re.search(r"RDCU_FN_USB_|\b0[xX]0*[Aa][0-9A-Fa-f]\b|\brdcu_api_call\w*", view):
        return False
    body = found.group(0)
    if re.findall(r"^\s*#\s*include\s+(\S+)", view, re.M) != SOUND_INCLUDES or \
            not set(re.findall(r"\b(\w+)\s*\(", body)) <= SOUND_CALLS:
        return False
    cases = re.findall(r"\bcase\b([^:]*):", body)
    return (len(re.findall(r"(?:\.|->)\s*fn\b", view)) == 1 and "switch (r->fn)" in body
            and bool(cases) and all(re.fullmatch(r"\s*RDCU_FN_AUD_\w+\s*", name) for name in cases)
            and re.search(r"default:\s*return RDCU_E_BADFN;", body) is not None)


# The enhanced mode VxD's own calls (record 0010, section 24): the device list, the disks
# and safe removal, chosen by rdcu_vapi_fn, which holds none of 00A0h to 00AFh. The two
# units of theirs may name the block and the interface's views, and nothing else of it.
VAPI_UNITS = ("rdcuvapi.c", "rdcuvapi.h", "rdcuvapd.c")
VAPI_RANGE = ("#define rdcu_vapi_fn(fn) ((fn) == RDCU_FN_INFO || ((fn) >= RDCU_FN_USBTREE && (fn) <= RDCU_FN_INPUT) || "
              "((fn) >= RDCU_FN_DISKS && (fn) <= RDCU_FN_UNITS) || (fn) == RDCU_FN_BIOSMAP)")


VAPI_CORE = "#define rdcu_vapi_core(r) rdcu_vapi_fn((r)->fn)"
# every function the shared switch may answer in its VxD form
VAPI_CASES = {"RDCU_FN_" + n for n in ("USBTREE", "USBDESC", "USBEJECT", "TBTREE", "HCS", "INPUT",
                                        "DISKS", "RAWREAD", "UNITS", "BIOSMAP")}


def vapi_closed():
    """the choice of the VxD's own calls and the shared switch's VxD form, as written above"""
    header = (REPO / "src/vxd/rdcuvapi.h").read_text(encoding="ascii").replace("\\\n", " ")
    defines = [" ".join(line.split()) for line in header.splitlines() if line.startswith("#define rdcu_vapi_")]
    for name, want in (("rdcu_vapi_fn(", VAPI_RANGE), ("rdcu_vapi_core(", VAPI_CORE)):
        if [d for d in defines if d.startswith("#define " + name)] != [" ".join(want.split())]:
            return False
    shared = (REPO / "src/common/rdcuapi.c").read_text(encoding="ascii")
    vxd = shared.split("\n#ifdef RDCU_API_VXD\n    /*", 1)
    if len(vxd) != 2:
        return False
    cases = re.findall(r"\bcase\s+([^:]+?)\s*:", vxd[1].split("\n#else", 1)[0])
    return bool(cases) and set(cases) <= VAPI_CASES


def windows_api_excluded(path, source):
    if path.suffix in (".asm", ".inc"):
        source = re.sub(r";[^\n]*", "", source)
        if source.count("00010041h") != len(INT24_HOOK.findall(source)):
            return False
        if "RDCU_DDB:" in source:
            ddb = source.split("RDCU_DDB:", 1)[1].split("segment ", 1)[0]
            fields = re.findall(r"^\s*d[bdw]\s+([^\n]+)", ddb, re.M | re.I)
            # Record 0010 section 8.2 uses the PM entry to register
            # the mouse callback.
            if [field.strip() for field in fields[7:10]] != ["Control", "0, Mouse_PM_API", "0, 0"]:
                return False
    else:
        source = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)
        source = source.replace(INT24_ROW, "", 1)
        if path.name == "build-win386.py" and "-dRDCU_API_VXD" in source:
            # the shared views (rdcuapi.c) are built in their VxD form, which has none of
            # the raw transfers and answers everything else RDCU_E_BADFN
            if not vapi_closed():
                return False
            source = source.replace('"rdcuvapd.c"', "")
        if path.name in VAPI_UNITS:
            if not vapi_closed():
                return False
            source = re.sub(r"\brdcu_api\w*|\brdcuapic\.h\b|\brdcuapiv\.c\b|\brdcuapi\.c\b", "", source)
        block = r"\bstruct\s+rdcu_apireq\b"
        if path.name in PART_BLOCK_UNITS:
            source = re.sub(block, "", source)
            source = EMPTY_SAVE.sub("", source)
        if path.name == "build-win386.py" and SOUND_FLAGS in source:
            source = source.replace(SOUND_SOURCES, "", 1)
        if path.name in SOUND_UNITS:
            source = re.sub(r"\brdcu_api_sound\b", "", source)
        if re.search(block, source) and len(ONE_FUNCTION.findall(source)) == \
                len(re.findall(r"(?:\.|->)\s*fn\b", source)) == 1:
            source = re.sub(block, "", source)
    return WIN_API.search(source) is None


def windows_cases():
    side = (REPO / "src" / "common" / "rdcuapi.c").read_text(encoding="ascii")
    if not sound_side_only(side):
        yield "the interface's sound side takes more than sound functions"
        return
    one = "    case RDCU_FN_AUD_VOLS:\n        return RDCU_E_NODEV;\n"
    assert side.count(one) == 1
    switch = "    switch (r->fn) {\n    case RDCU_FN_AUD_DEVS:\n"
    assert side.count(switch) == 1
    for old, new in (
        (one, one.replace("RDCU_FN_AUD_VOLS", "RDCU_FN_USB_XFER")),
        (one, one.replace("RDCU_FN_AUD_VOLS", "(0xA0)")),
        (switch, "    if (r->fn == 160) return RDCU_E_OK;\n" + switch),
        ("#ifndef RDCU_API_SOUND_ONLY\n", "#ifndef RDCU_API_NEVER\n"),
        ("#ifndef RDCU_API_SOUND_ONLY\n", "#undef RDCU_API_SOUND_ONLY\n#ifndef RDCU_API_SOUND_ONLY\n"),
        ('#include "rdcuauen.h"\n', '#include "rdcuauen.h"\n#include "rdcudisp.h"\n'),
        (switch, "    if (other(r, buf)) return RDCU_E_OK;\n" + switch),
    ):
        if sound_side_only(side.replace(old, new)):
            yield "Windows exclusion missed a raw transfer in the sound side: " + new
            return
    for folder in ("win386", "vxd", "win95"):
        for path in (REPO / "src" / folder).rglob("*"):
            if path.suffix in (".c", ".h", ".asm", ".inc"):
                if not windows_api_excluded(path, path.read_text(encoding="ascii")):
                    yield "Windows front end needs a 00A0h-00AFh BADFN dispatch check: %s" % path.name
                    return
        path = Path(folder) / "rdcuprobe.c"
        if windows_api_excluded(path, "return rdcu_api_call_at(req, data, mem);"):
            yield "Windows exclusion missed a new dispatcher in " + folder
            return
    path = REPO / "src" / "vxd" / "rdcuvxd.c"
    header = '#include "rdcuapi.h"\n'
    if not windows_api_excluded(path, header):
        yield "Windows exclusion rejected the result-code header"
        return
    if windows_api_excluded(path, header + "return rdcu_api_call(req, data);"):
        yield "Windows exclusion missed a new dispatcher in " + path.name
        return
    path = REPO / "src" / "vxd" / "rdcuvdsk.c"
    source = path.read_text(encoding="ascii")
    test = "call.fn != RDCU_FN_CDREQ ? RDCU_E_BADFN :"
    for old, new in (
        (test, ""),
        (test, "0 ? RDCU_E_BADFN :"),
        (test, "/* " + test + " */"),
        (test, "call.fn != RDCU_FN_CDREQ && call.fn != 0xA0 ? RDCU_E_BADFN :"),
        (test, "call.fn == 0xA0 ? RDCU_E_OK : " + test),
        ("RDCU_FN_CDREQ ? RDCU_E_BADFN", "RDCU_FN_INFO ? RDCU_E_BADFN"),
        ("static void cd_call(", "static unsigned other(struct rdcu_apireq *r) { return rdcu_api_call(r, 0); }\nstatic void cd_call("),
    ):
        assert source.count(old) == 1, old
        if windows_api_excluded(path, source.replace(old, new)):
            yield "Windows exclusion missed a request block served by its number: " + new
    path = REPO / "src" / "vxd" / "rdcuvpart.c"
    source = path.read_text(encoding="ascii")
    rows = PART_RANGE.search(source.replace("\r\n", "\n"))
    if not rows or re.search(r"0x00[Aa][0-9A-Fa-f]|RDCU_FN_USB_", rows.group(1)):
        yield "a part's range holds a function of the raw transfers"
        return
    if windows_api_excluded(path, source + "\nint x(void) { return rdcu_api_call(0, 0); }\n"):
        yield "Windows exclusion missed a new dispatcher in " + path.name
        return
    path = REPO / "src" / "win386" / "rdcuvsnc.c"
    source = path.read_text(encoding="ascii")
    assert len(EMPTY_SAVE.findall(source)) == 1
    if windows_api_excluded(path, EMPTY_SAVE.sub(
            "void rdcu_api_audsave(unsigned long dev) { rdcu_api_call(0, 0); }", source)):
        yield "Windows exclusion missed a new dispatcher in " + path.name
        return
    path = REPO / "src" / "win386" / "rdcuent.asm"
    source = path.read_text(encoding="ascii")
    entries = "dd 0, Mouse_PM_API      ; V86/PM API procedures"
    cs_ip = "dd 0, 0                 ; V86/PM API CS:IP"
    for old, new in (
        (entries, "dd NativeDispatch, Mouse_PM_API"),
        (entries, "dd 0, NativeDispatch"),
        (entries, "dd 0, Other_PM_API"),
        (cs_ip, "dd 1, 0"),
        (cs_ip, "dd 0, 1"),
    ):
        assert source.count(old) == 1, old
        alter = source.replace(old, new)
        if windows_api_excluded(path, alter):
            yield "Windows exclusion missed a DDB API entry point: " + new
    path = REPO / "src" / "win386" / "rdcuvmm.asm"
    source = path.read_text(encoding="ascii")
    assert source.count("mov eax, 24h") == 1
    if windows_api_excluded(path, source.replace("mov eax, 24h", "mov eax, 2Fh")):
        yield "Windows exclusion missed a hook of another interrupt"
        return
    path = REPO / "scripts" / "build-win386.py"
    source = path.read_text(encoding="ascii")
    if not windows_api_excluded(path, source):
        yield "Windows build includes the DOS API dispatch"
        return
    assert source.count(SOUND_FLAGS) == 1
    if windows_api_excluded(path, source.replace(SOUND_FLAGS, SOUND_FLAGS.replace("SOUND_ONLY", "OTHER"))):
        yield "Windows exclusion missed the whole interface built for the sound part"
        return
    yield None


PTR_NAME = b"RDCHID".ljust(16, b"\0")
PTR_REPORT = bytes.fromhex("03 00 FE FF 00 00 00 00 00 01 02 00 01 00 00 00")
PTR_SHELL = 0x2000
PTR_BASE = PTR_SHELL << 4
PTR_HEADER = 48
PTR_AUX = 126


def pointer_cpu(code):
    cpu = fixture_cpu(code)
    bounds, = struct.unpack_from("<H", code, 18)
    near(cpu, bounds)
    cpu.ptr_entries = struct.unpack_from("<3H", code, PTR_HEADER)
    return cpu


def pointer_call(cpu, fn=0x90, args=(2, 1, 0), payload=PTR_NAME, *, request=(0x3000, 0),
                 buf=None, length=None, fields=(0, 0, 0), marker=0x5054, flags=0xEC3,
                 write_request=True, unread=(), output=None):
    entry, api_req, api_ptr = cpu.ptr_entries
    struct.pack_into("<HH", cpu.mem, 0x2F * 4, entry, PTR_SHELL)
    cpu.ivt = True
    cpu.s[CS], cpu.ip = 0x5000, 0xFE
    cpu.mem[0x500FE:0x50100] = bytes.fromhex("CD 2F")
    cpu.s[ES], offset = request
    cpu.r[:] = [0x76540000 | (reg * 0x111) for reg in range(8)]
    cpu.put(AX, 16, 0xC001)
    cpu.put(BX, 16, offset)
    cpu.put(CX, 16, marker)
    cpu.put(SP, 16, 0x1000)
    cpu.set_flags_word(flags)
    registers, segments = cpu.r[:], cpu.s[:]
    req_at = cpu.lin(ES, offset)
    buf = (0x30000100 if payload else 0) if buf is None else buf
    length = len(payload) if length is None else length
    buf_at = ((buf >> 16) << 4) + (buf & 0xFFFF)
    if payload:
        cpu.mem[buf_at:buf_at + len(payload)] = payload
    if write_request:
        struct.pack_into("<HH7I", cpu.mem, req_at, fn, fields[0], *args, length,
                         fields[1], buf, fields[2])
    original = bytes(cpu.mem[req_at:req_at + 32])
    guard = bytes((cpu.mem[req_at - 1], cpu.mem[req_at + 32]))
    cpu.step()                          # INT clears IF before the shell's first instruction
    cpu.enabled_during_call = False
    cpu.accesses = []
    cpu.watched = tuple({
        "request": (req_at, req_at + 32),
        "frame after function": (req_at + 2, req_at + 32),
        "supplied payload": (buf_at, buf_at + len(payload)),
        "past declared payload": (buf_at + length, buf_at + len(payload)),
        "payload": (buf_at, buf_at + max(length, len(payload))),
        "legacy": (PTR_BASE + api_req, PTR_BASE + api_ptr + 4),
    }[region] for region in unread)
    run(cpu)
    cpu.watched = ()
    result = cpu.get(AX, 16)
    assert cpu.r[AX] >> 16 == registers[AX] >> 16 and cpu.r[1:] == registers[1:], "registers changed"
    assert cpu.s == segments and cpu.flags_word() == flags, "segment registers or FLAGS changed"
    # The legacy path enables interrupts for BADFN.
    if "legacy" in unread:
        assert not cpu.enabled_during_call
    assert not cpu.accesses, "unexpected memory access at %05Xh" % cpu.accesses[0]
    assert bytes((cpu.mem[req_at - 1], cpu.mem[req_at + 32])) == guard, "request guard changed"
    assert cpu.mem[buf_at:buf_at + len(payload)] == (payload if output is None else output)
    reply = bytes(cpu.mem[req_at:req_at + 32])
    return result, original, reply


def pointer_baseline(cpu, ptr):
    ax, _, reply = pointer_call(cpu)
    token, = struct.unpack_from("<I", reply, 12)
    yield "marked REGISTER", ax, ax == int.from_bytes(reply[2:4], "little") == 0 and token != 0
    ax, _, reply = pointer_call(cpu, 0x92, (2, token if ax == 0 else 1, 0), PTR_REPORT)
    yield "marked MAILBOX", ax, ax == int.from_bytes(reply[2:4], "little") == 0
    # Record 0049 section 7.1. kqmodel.c feeds the same bytes through poll
    # and checks dx=3, dy=-2, left held and its press latch.
    yield "marked MAILBOX report staged", ax, (
        cpu.mem[ptr + 3] == 1 and cpu.mem[ptr + 5:ptr + 21] == PTR_REPORT)


def pointer_cases(code, version):
    def check(label, status, cpu=None, ax_only=False, token=None, unread=None, **kwargs):
        cpu = pointer_cpu(code) if cpu is None else cpu
        if unread is None:
            unread = ("legacy",) if version and kwargs.get("marker", 0x5054) else ()
        try:
            ax, original, reply = pointer_call(cpu, unread=unread, **kwargs)
            expected = bytearray(original)
            if not ax_only:
                struct.pack_into("<H", expected, 2, status)
                struct.pack_into("<I", expected, 20, 0)
            if token is not None:
                struct.pack_into("<I", expected, 12, token)
            assert ax == status and reply == expected, "AX=%04X, reply=%s" % (ax, reply.hex())
        except AssertionError as error:
            return "%s: %s" % (label, error)
        return None

    no_data = {"payload": b""}
    for fn in (0x90, 0x91, 0x92):
        if not version:
            yield check("comparison marked %04Xh" % fn, 1, fn=fn, unread=("payload",))
        yield check("unmarked %04Xh" % fn, 1, fn=fn, marker=0, unread=("payload",))
    if not version:
        return

    ptr, ptr_lin, _, _, stop_run, rst_on, c2_head = struct.unpack_from(
        "<7H", code, PTR_HEADER + 6)
    ptr += PTR_BASE
    entry, end_word, busy, irq, legacy, ho, core, owed = struct.unpack_from("<8H", code)
    irq_hook, timer_hook, event = struct.unpack_from("<3H", code, PTR_HEADER + 20)
    v86_state, gate_vcpi, v86_owed = struct.unpack_from("<3H", code, 28)
    cpu = pointer_cpu(code)
    yield None if struct.unpack_from("<3I", cpu.mem, PTR_BASE + ptr_lin) == (
        ptr, 0x70000, 0x74000) else "resident pointer and image bounds"
    for label, offset in (("busy", busy), ("IRQ stack", irq)):
        cpu = pointer_cpu(code)
        cpu.mem[PTR_BASE + offset] = 1
        yield check(label, 5, cpu, ax_only=True, request=(0, 0x480), write_request=False,
                    unread=("legacy", "request", "payload"))

    for label, offset, value, status in (
        ("never started", core, 0, 6), ("Windows gate", ho, 1, 7),
        ("start owed", owed, 1, 7), ("APM gate", stop_run, 1, 7),
        ("restart gate", rst_on, 1, 7), ("standing aside", v86_state, 2, 7),
        ("VCPI ownership owed", v86_owed, 1, 7),
    ):
        cpu = pointer_cpu(code)
        cpu.mem[PTR_BASE + offset] = value
        yield check(label, status, cpu, fields=(1, 1, 1), unread=("legacy", "payload"))
    yield check("unknown marked function before fields", 1, fn=0x89, fields=(1, 1, 1),
                unread=("legacy", "payload"))
    yield check("low conventional boundary", 0, request=(0x50, 0), token=1)
    yield check("request exact segment end", 0, request=(0x3500, 0xFFE0), token=1)
    yield check("payload exact segment end", 0, buf=0x3200FFF0, token=1)
    yield check("request exact VGA boundary", 0, request=(0x9FFE, 0), token=1)
    yield check("payload exact VGA boundary", 0, buf=0x9FFF0000, token=1)
    for label, request in (
        ("offset overflow", (0x3500, 0xFFE1)), ("below conventional", (0, 0x4FF)),
        ("VGA limit", (0x9FFE, 1)), ("upper memory", (0xC000, 0)),
        ("resident shell", (0x2000, ptr - PTR_BASE)),
        ("resident image", (0x6FFE, 1)),
    ):
        yield check("request " + label, 9, ax_only=True, request=request, write_request=False,
                    unread=("legacy", "request", "payload"))
    for label, buf in (
        ("offset overflow", 0x3200FFF1), ("below conventional", 0x4FF),
        ("VGA limit", 0x9FFF0001), ("upper memory", 0xC0000000),
        ("resident shell", (0x2000 << 16) | (ptr - PTR_BASE)), ("resident image", 0x6FFF0001),
        ("linear alias through another segment", 0x2FFF001F),
    ):
        yield check("payload " + label, 9, buf=buf, length=16, **no_data,
                    unread=("legacy",) if "alias" in label else ("legacy", "payload"))
    for extra in (0, 1):
        cpu = pointer_cpu(code)
        struct.pack_into("<H", cpu.mem, 0x413, 512)
        yield check("request BIOS ceiling +%d" % extra, 9 if extra else 0, cpu,
                    request=(0x7FFE, extra), token=None if extra else 1,
                    ax_only=bool(extra), unread=("legacy", "request") if extra else ("legacy",))
        cpu = pointer_cpu(code)
        struct.pack_into("<H", cpu.mem, 0x413, 512)
        yield check("payload BIOS ceiling +%d" % extra, 9 if extra else 0, cpu,
                    buf=0x7FFF0000 + extra, token=None if extra else 1)

    for fields in ((1, 0, 0), (0, 1, 0), (0, 0, 1)):
        yield check("reserved input %r" % (fields,), 9, fields=fields, unread=("legacy", "payload"))
    for label, status, changes in (
        ("unknown flags before length", 9, dict(args=(2, 1, 8), length=1)),
        ("route without AUX flag", 9, dict(args=(2, 1, 2))),
        ("protocol before buffer", 14, dict(args=(2, 0, 0), length=1)),
        ("AUX without ownership", 8, dict(args=(2, 1, 1))),
        ("zero buffer and length", 4, no_data),
        ("null with length", 9, dict(buf=0)),
        ("nonnull without length", 9, dict(length=0)),
        ("short buffer before ID", 4, dict(length=15, args=(4, 1, 0))),
        ("oversized buffer", 9, dict(length=17)),
        ("unsafe short buffer before SMALL", 9, dict(buf=0x9FFFFF00, length=1)),
        ("local ID", 8, dict(args=(1, 1, 0))),
        ("unassigned ID", 8, dict(args=(256, 1, 0))),
        ("wrong name", 9, dict(payload=b"RDChID".ljust(16, b"\0"))),
        ("nonzero name padding", 9, dict(payload=PTR_NAME[:-1] + b"X")),
    ):
        yield check(label, status, **changes)

    cpu = pointer_cpu(code)
    cpu.mem[PTR_BASE + legacy] = 1
    yield check("register between legacy worker steps", 0, cpu, token=1)
    yield check("occupied registration", 5, cpu, unread=("legacy", "payload"))
    for label, status, arg2, buf, length in (
        ("unknown op before stale token", 9, 6, 0, 0),
        ("PUT with serial", 9, 0x100, 0, 0),
        ("renew with serial", 9, 0x101, 0, 0),
        ("relay without serial", 9, 2, 0, 0),
        ("renew with data", 9, 1, 0x30000100, 16),
        ("short PUT before stale token", 4, 0, 0x30000100, 15),
        ("oversized PUT", 9, 0, 0x30000100, 17),
        ("oversized relay read", 9, 0x102, 0x30000100, 5),
        ("short relay read before stale token", 4, 0x102, 0x30000100, 3),
        ("relay close with data", 9, 0x103, 0x30000100, 4),
        ("token before report contents", 8, 0, 0x30000100, 16),
    ):
        yield check(label, status, cpu, fn=0x92, args=(2, 99, arg2), buf=buf, length=length,
                    unread=("legacy", "payload"), **no_data)
    for op in range(2, 6):
        yield check("relay op %d without committed AUX" % op, 8, cpu, fn=0x92,
                    args=(2, 1, 0x100 | op), payload=b"DATA" if op == 2 else b"",
                    unread=("legacy", "payload"))
    for index, value in ((4, 1), (8, 0x80), (9, 0x20), (10, 1), (11, 4), (11, 1)):
        report = bytearray(PTR_REPORT)
        report[index] = value
        yield check("invalid report byte %d=%02Xh" % (index, value), 9, cpu, fn=0x92,
                    args=(2, 1, 0), payload=report)
    yield check("invalid WITHDRAW arg2", 9, cpu, fn=0x91, args=(2, 1, 1), **no_data)
    yield check("invalid WITHDRAW buffer", 9, cpu, fn=0x91, args=(2, 1, 0))
    yield check("stale live WITHDRAW", 8, cpu, fn=0x91, args=(2, 99, 0), **no_data)
    yield check("WITHDRAW", 0, cpu, fn=0x91, args=(2, 1, 0), **no_data)
    yield check("repeat WITHDRAW", 0, cpu, fn=0x91, args=(2, 1, 0), **no_data)
    yield check("empty zero token", 2, cpu, fn=0x91, args=(2, 0, 0), **no_data)
    yield check("empty MAILBOX", 2, cpu, fn=0x92, args=(2, 1, 1), **no_data)
    yield check("empty ID before token", 8, cpu, fn=0x92, args=(1, 1, 1), **no_data)
    yield check("fresh registration", 0, cpu, token=2)
    yield check("old token cannot withdraw fresh source", 8, cpu, fn=0x91, args=(2, 1, 0), **no_data)

    for seq in range(1, 6):
        report = bytearray(PTR_REPORT)
        report[0] = report[12] = seq
        yield check("stage record %d" % seq, 0, cpu, fn=0x92, args=(2, 2, 0), payload=report,
                    flags=0xCC3 if seq % 2 else 0xEC3)
    ring = cpu.mem[ptr:ptr + 69]
    yield None if (ring[:5] == bytes((1, 1, 1, 4, 1)) and
                   [ring[5 + n * 16] for n in (1, 2, 3, 0)] == [2, 3, 4, 5]) else "ring overfill"

    for vector, handler, label in ((8, timer_hook, "post-chain INT 08h"),
                                   (0x74, irq_hook, "post-EOI IRQ 12")):
        cpu = pointer_cpu(code)
        struct.pack_into("<HH", cpu.mem, vector * 4, handler, PTR_SHELL)
        struct.pack_into("<HH7I", cpu.mem, 0x30200, 0x92, 0, 2, 1, 0, 16, 0, 0x30000300, 0)
        cpu.mem[0x30300:0x30310] = PTR_REPORT
        yield check(label + " registration", 0, cpu, token=1)
        cpu.mem[PTR_BASE + event] = vector
        cpu.s[CS] = PTR_SHELL
        cpu.put(CX, 16, 0)
        failure = check_case(code, (label + " legacy INFO", 0x3000, 0, 1, 0x2000, 0, 108),
                             entry, end_word, cpu=cpu)
        yield failure
        yield None if (cpu.mem[ptr + 3] == 1 and cpu.mem[ptr + 5:ptr + 21] == PTR_REPORT and
                       cpu.mem[PTR_BASE + legacy] == 0 and cpu.mem[0x30202:0x30204] == b"\0\0"
                       ) else label + " pointer MAILBOX while legacy request is in flight"

    cpu = pointer_cpu(code)
    cpu.mem[PTR_BASE + gate_vcpi] = cpu.mem[PTR_BASE + v86_state] = 1
    cpu.msw = 1
    yield check("VCPI with open DOS gate", 0, cpu, token=1)
    cpu = pointer_cpu(code)
    cpu.mem[ptr + 108] = 4
    cpu.mem[ptr + PTR_AUX] = 1
    yield check("Windows reader refuses a claim", 5, cpu, args=(2, 1, 3))
    yield check("Windows reader accepts source without claim", 0, cpu, token=1)
    yield check("Windows reader WITHDRAW", 0, cpu, fn=0x91, args=(2, 1, 0), **no_data)
    yield None if cpu.mem[ptr + 108] == 4 else "WITHDRAW changed the Windows reader route"
    cpu.mem[ptr + 108] = 5
    yield check("released route before token", 2, cpu, fn=0x92, args=(2, 99, 1), **no_data)

    cpu = pointer_cpu(code)
    cpu.mem[ptr + 108] = 1
    cpu.mem[ptr + PTR_AUX] = 1
    struct.pack_into("<I", cpu.mem, 0x46C, 0x1800AC)
    yield check("claim AUX with serial 1", 0, cpu, args=(2, 1, 7), token=1)
    yield None if (cpu.mem[ptr + 79] == 7 and cpu.mem[ptr + 108:ptr + 112] == b"\2\1\0\0"
                   and struct.unpack_from("<I", cpu.mem, ptr + 118)[0] == 5) else "registered claim state"
    yield check("stopped clock renew", 0, cpu, fn=0x92, args=(2, 1, 1), **no_data)
    struct.pack_into("<I", cpu.mem, 0x46C, 5)
    cpu.mem[PTR_BASE + c2_head:PTR_BASE + c2_head + 2] = b"\3\1"
    yield check("claim expires across midnight before dispatch", 8, cpu, fn=0x92,
                args=(2, 1, 0x102), payload=b"DATA")
    yield None if (cpu.mem[ptr + 108:ptr + 112] == b"\1\0\0\0" and
                  cpu.mem[PTR_BASE + c2_head:PTR_BASE + c2_head + 2] == b"\0\0") else "expired claim state"
    struct.pack_into("<I", cpu.mem, 0x46C, 31)
    yield check("stage just before lease expiry", 0, cpu, fn=0x92, args=(2, 1, 0), payload=PTR_REPORT)
    cpu.mem[ptr + 105:ptr + 108] = b"\1\3\4"
    struct.pack_into("<I", cpu.mem, 0x46C, 67)
    cpu.mem[PTR_BASE + ho] = 1
    yield check("expiry with closed gate", 7, cpu, fn=0x92, args=(2, 1, 1), **no_data)
    yield None if (cpu.mem[ptr + 1:ptr + 5] == bytes(4) and cpu.mem[ptr + 70] == 0 and
                   cpu.mem[ptr + 101:ptr + 108] == b"\1\0\0\0\1\0\4") else "expired lease state"
    cpu.mem[PTR_BASE + ho] = 0
    yield check("expired token", 2, cpu, fn=0x92, args=(2, 1, 1), **no_data)

    cpu = pointer_cpu(code)
    struct.pack_into("<I", cpu.mem, 0x46C, 0x1800AC)
    yield check("register with wrapped lease deadline", 0, cpu, token=1)
    struct.pack_into("<I", cpu.mem, 0x46C, 32)
    yield check("bad request span before elapsed expiry", 9, cpu, ax_only=True,
                request=(0, 0x480), write_request=False, unread=("legacy", "request", "payload"))
    yield None if cpu.mem[ptr + 70] == 1 else "invalid request ran expiry"
    yield check("lease expires across midnight at exactly 36 ticks", 2, cpu,
                fn=0x92, args=(2, 1, 1), **no_data)
    cpu = pointer_cpu(code)
    struct.pack_into("<I", cpu.mem, ptr + 96, 0xFFFFFFFE)
    yield check("last token", 0, cpu, token=0xFFFFFFFF)
    yield check("withdraw last token", 0, cpu, fn=0x91, args=(2, 0xFFFFFFFF, 0), **no_data)
    yield check("token exhaustion cannot reuse token one", 8, cpu)


def shell_interrupt(cpu, symbols, vector, handler, ax=0, bx=0, cx=0, dx=0, steps=None):
    """The interrupt run to its end, or for steps of the handler's instructions; None if it ended."""
    struct.pack_into("<HH", cpu.mem, vector * 4, symbols[handler], PTR_SHELL)
    cpu.ivt = True
    cpu.s[CS], cpu.ip = 0x5000, 0xFE
    cpu.mem[0x500FE:0x50100] = bytes((0xCD, vector))
    cpu.put(AX, 16, ax)
    cpu.put(BX, 16, bx)
    cpu.put(CX, 16, cx)
    cpu.put(DX, 16, dx)
    cpu.put(SP, 16, 0x1000)
    cpu.step()
    if steps is not None:
        for _ in range(steps):
            cpu.step()
            if (cpu.s[CS], cpu.ip) == (0x5000, 0x100):
                return None
    else:
        run(cpu)
    return cpu.get(AX, 16)


def arena_init_cases(code, symbols):
    for label, segment, offset, current, carry in (
        ("qualified", 0x650, 0x100, 0x611, False),
        ("wrong PSP", 0x650, 0x100, 0x612, False),
        ("carry", 0x650, 0x100, 0x611, True),
        ("wrapped PSP word", 0x650, 0xffef, 0x611, False),
    ):
        cpu = fixture_cpu(code)
        cpu.put(AX, 16, 0x1234)
        cpu.put(BX, 16, 0x2345)
        cpu.put(SI, 16, 0x3456)
        want_regs = [cpu.s[DS], cpu.s[ES], 0x1234, 0x2345, 0x3456]
        calls = []
        struct.pack_into("<H", cpu.mem, (segment << 4) + offset + 0x10, 0x611)

        def dos(machine):
            service = machine.get(AX, 16)
            calls.append(service)
            if service >> 8 == 0x34:
                machine.s[ES] = 0x640
                machine.put(BX, 16, 0x20)
            elif service == 0x5d06:
                machine.s[DS] = segment
                machine.put(SI, 16, offset)
                machine.cf = carry
            elif service >> 8 == 0x62:
                machine.put(BX, 16, current)
            else:
                raise AssertionError(service)

        cpu.ints[0x21] = dos
        cpu.ints[0x12] = lambda machine: machine.put(AX, 16, 640)
        near(cpu, symbols["rdcu_indos_init"])
        pointer = struct.unpack_from("<HH", cpu.mem, PTR_BASE + symbols["s14_psp"])
        indos = struct.unpack_from("<HH", cpu.mem, PTR_BASE + symbols["indos_ptr"])
        ceiling, = struct.unpack_from("<H", cpu.mem, PTR_BASE + symbols["s14_ceiling"])
        valid = label == "qualified"
        regs = [cpu.s[DS], cpu.s[ES], cpu.get(AX, 16), cpu.get(BX, 16), cpu.get(SI, 16)]
        good = (pointer == ((offset + 0x10, segment) if valid else (0, 0))
                and regs == want_regs and indos == (0x20, 0x640) and ceiling == 0xa000
                and len(calls) == (2 if carry or offset > 0xffee else 3))
        yield None if good else "arena INIT " + label


def load_serial_code(cpu, symbols, stage):
    first, end = (symbols[key] for key in ("s14_code_template", "s14_code_end"))
    segment = stage + 0x100
    cpu.mem[segment << 4:(segment << 4) + end - first] = cpu.mem[PTR_BASE + first:PTR_BASE + end]
    # INIT's copy source is discarded memory afterwards. Nothing may run it.
    cpu.mem[PTR_BASE + first:PTR_BASE + end] = bytes([0xCC]) * (end - first)
    struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["s14_code_ptr"] + 2, segment)
    cpu.mem[PTR_BASE + symbols["s14_code_ready"]] = 1


def serial_front_cases(code, symbols, enabled, stage=0x3200, high_only=False):
    cpu = fixture_cpu(code)
    cpu.ptr_entries = tuple(symbols[n] for n in ("rdcu_int2f", "api_req", "api_ptr"))
    cpu.mem[PTR_BASE + symbols["mx_id"]] = 0xC0
    cpu.mem[PTR_BASE + symbols["core_ok"]] = 1
    cpu.stops[PTR_SHELL, symbols["callcore"]] = "unexpected image call"
    for stopped in (0, 1):
        cpu.s[CS] = PTR_SHELL
        cpu.mem[PTR_BASE + symbols["ho_on"]] = stopped
        cpu.set_flags_word(0xEC3)
        for reg in range(8):
            cpu.r[reg] = 0x76540000 | reg
        cpu.put(SP, 16, 0x1000)
        before = cpu.r[:]
        segs = cpu.s[:]
        try:
            ax = shell_interrupt(cpu, symbols, 0x2F, "rdcu_int2f", 0xC004)
        except Stop as exc:
            yield "serial discovery (%s)" % exc
            return
        expect = [0xC0FF, 0x4452, 0x5543, stage if stopped else 0] if enabled else [0xFFFF, 0, 0, 0]
        if [cpu.get(i, 16) for i in (AX, BX, CX, DX)] != expect or ax != expect[0]:
            yield "serial staging discovery"
        if (cpu.flags_word() != 0xEC3 or any(cpu.s[i] != segs[i] for i in (DS, ES, SS, FS, GS)) or
                any(cpu.r[i] != before[i] for i in (SP, BP, SI, DI)) or
                any(cpu.r[i] >> 16 != 0x7654 for i in range(8))):
            yield "serial discovery clobbered caller"
        if enabled and not stopped and "stage_seg" in symbols:
            struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["stage_seg"], stage)
    if enabled and "stage_seg" not in symbols:
        yield "serial staging word is missing"
        return
    if not enabled and "stage_seg" in symbols:
        yield "0.8 exposes a staging word"

    def request(label, status, *, args=(0, 0, 0), result=0x20, result_seg=stage,
                lifecycle=None,
                length=96, edits=(), frame=(stage, 0), rsv=0, ax_only=False,
                state=None, stopped=False, fn=0x83, away_result=False, unread=()):
        cpu.s[CS] = PTR_SHELL
        cpu.mem[PTR_BASE + symbols["ho_on"]] = stopped
        if state:
            saved = cpu.mem[PTR_BASE + symbols[state]]
            cpu.mem[PTR_BASE + symbols[state]] = int(state != "core_ok")
        data = bytearray(96)
        if fn == 0x83 and args[1] == 0:
            data[0] = 1
        for offset, form, value in edits:
            struct.pack_into("<" + form, data, offset, *(value if isinstance(value, tuple) else (value,)))
        away = away_result or (fn == 0x83 and stopped and status == 7 and not ax_only)
        output = None
        if lifecycle is not None:
            output = bytearray(data)
            output[58] = lifecycle
        try:
            ax, original, reply = pointer_call(
                cpu, fn, args, data if result else b"", output=output, request=frame, buf=(result_seg << 16) | result,
                length=length, fields=(0xABCD, 0x87654321, rsv), marker=0, unread=unread)
            if enabled and fn == 0x83 and cpu.enabled_during_call:
                return label + " enabled interrupts"
            expected = bytearray(original)
            if not ax_only:
                struct.pack_into("<H", expected, 2, status)
                struct.pack_into("<I", expected, 20, 96 if away or lifecycle is not None else 0)
            if (ax, reply) != (status, expected):
                return "%s (AX=%04X, status=%04X, retlen=%d)" % (
                    label, ax, struct.unpack_from("<H", reply, 2)[0], struct.unpack_from("<I", reply, 20)[0])
        except (AssertionError, Stop) as exc:
            return "%s (%s)" % (label, exc)
        finally:
            if state:
                cpu.mem[PTR_BASE + symbols[state]] = saved

    if enabled:
        yield request("stage reserved without CODE", 1, unread=("payload",))
        load_serial_code(cpu, symbols, stage)
    if high_only:
        yield request("high staged PORTS", 7, fn=0x80, length=128, stopped=True, away_result=False)
        yield request("high PORTS frame alias", 9, fn=0x80, length=128,
                      frame=(stage - 1, 16), ax_only=True)
        yield request("high PORTS frame offset", 9, fn=0x80, length=128,
                      frame=(stage, 1), ax_only=True)
        yield request("high PORTS result alias", 9, fn=0x80, length=128,
                      result_seg=stage - 1, result=0x30, ax_only=True)
        yield request("high PORTS result offset", 9, fn=0x80, length=128,
                      result=0x21, ax_only=True)
        yield request("high PORTS result extent", 9, fn=0x80, length=129, ax_only=True)
        yield request("high non-PORTS request at the staging block", 9, fn=0x81, length=128, ax_only=True)
        yield request("high staging take", 2, args=(0, 1, 0), lifecycle=1,
                      edits=((22, "H", 0x611), (40, "H", 1)))
        return
    for fn in range(0x82 if enabled else 0x80, 0x90):
        if enabled and fn == 0x83:
            continue
        for stopped in (True, False):
            yield request("reserved serial %04X" % fn, 1, stopped=stopped, fn=fn,
                          frame=(0x3000, 0) if fn == 0x82 else (stage, 0))
    if not enabled:
        return
    struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["stage_seg"], 0)
    yield request("staging unavailable", 9, ax_only=True)
    struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["stage_seg"], stage)
    yield request("valid running XFER on empty slot", 2, lifecycle=1)
    yield request("result at upper boundary", 2, result=0x40, lifecycle=1)
    yield request("busy before frame validation", 5, frame=(stage - 1, 16),
                  state="api_busy", ax_only=True, unread=("request",))
    yield request("bad span before short length", 9, length=95, result=0x42)
    for length in (0, 1, 29, 34, 40, 41, 42, 95):
        poison = tuple((at, "B", 0xFF) for at in range(length, 96))
        yield request("short poisoned block %d" % length, 4, length=length,
                      edits=poison, unread=("past declared payload",))
    yield request("short block at end of result span", 4, result=0x9F, length=1,
                  unread=("past declared payload",))
    yield request("bad operation before short length", 9, length=95, args=(0, 5, 0))
    yield request("bad slot before short length", 9, length=95, args=(4, 0, 0))
    yield request("short length before reserved check", 4, length=95, rsv=1)
    yield request("no image", 6, state="core_ok")
    for state in ("stop_run", "rst_on", "ho_owed", "v86_owed"):
        yield request(state + " empty slot", 2, state=state, lifecycle=1)
    yield request("valid stopped XFER on empty slot", 2, stopped=True, lifecycle=1)
    for name in ("api_busy", "busy", "irq_onstk", "s14_in", "req_dos", "req_i13"):
        yield request(name, 5, state=name, ax_only=True, unread=("frame after function",))
    yield request("frame offset", 9, frame=(stage, 1), ax_only=True, result=0x40,
                  unread=("frame after function",))
    yield request("frame segment alias", 9, frame=(stage - 1, 16), ax_only=True,
                  unread=("frame after function",))
    for label, result, seg in (("result overlaps frame", 0, stage), ("result end", 0x41, stage),
                               ("result wraps", 0xFFFE, stage), ("result alias", 0x30, stage - 1)):
        yield request(label, 9, result=result, result_seg=seg)
    for label, args in (("slot", (4, 0, 0)), ("op", (0, 5, 0)), ("arg2", (0, 0, 1)),
                        ("lease arg2", (0, 4, 2)), ("lease token", (0, 4, 0))):
        yield request(label, 9, args=args)
    yield request("short block", 4, length=95)
    yield request("oversized block", 9, length=97)
    yield request("wrapped result length", 9, length=0xFFFFFFFF, unread=("supplied payload",))
    yield request("wrapped RX room", 9, edits=((30, "3H", (0x4A0, stage, 0x8001)),))
    yield request("request reserved", 9, rsv=1)
    for off in (51, 52, 83, 92, 95):
        yield request("reserved or output byte %d" % off, 9, edits=((off, "B", 1),))
    yield request("unknown flags before length", 9, length=95, edits=((40, "H", 0x200),))
    yield request("manual op", 9, edits=((50, "B", 7),))
    for off, start, end in ((24, 0xA0, 0x4A0), (30, 0x4A0, 0xCA0)):
        for label, ptr, seg, count in (
            ("empty nonnull", start, stage, 0), ("nonnull length", 0, 0, 1),
            ("wrong segment", start + 16, stage - 1, 1),
            ("before span", start - 1, stage, 1), ("past span", end, stage, 1),
            ("count above ring", start, stage, 1025), ("wrapped length", start, stage, 0x8000),
        ):
            yield request("%s span at %d" % (label, off), 9, edits=((off, "3H", (ptr, seg, count)),))
        yield request("full ring span at %d" % off, 2, lifecycle=1, edits=((off, "3H", (start, stage, 1024)),))
    for stopped in (False, True):
        for label, op, edits in (
            ("fresh TAKE with token", 1, ((0, "I", 1), (22, "H", 0x1234))),
            ("fresh TAKE without root PSP", 1, ()),
            ("re-TAKE without token", 1, ((22, "H", 0x1234), (40, "H", 0x80))),
            ("re-TAKE without root PSP", 1, ((0, "I", 1), (40, "H", 0x80))),
            ("TAKE with TX span", 1, ((22, "H", 0x1234), (24, "3H", (0xA0, stage, 1)))),
            ("re-TAKE with RX span", 1, ((0, "I", 1), (22, "H", 0x1234),
                                        (30, "3H", (0x4A0, stage, 1)), (40, "H", 0x80))),
            ("TAKE with unused acknowledgement", 1, ((22, "H", 0x1234), (36, "B", 1))),
            ("TRANSFER without token", 0, ((0, "I", 0),)),
            ("TRANSFER with root PSP", 0, ((0, "I", 1), (22, "H", 0x1234))),
            ("TRANSFER with re-take flag", 0, ((0, "I", 1), (40, "H", 0x80))),
            ("replay without settings", 0, ((0, "I", 1), (40, "H", 0x100))),
            ("replay with old break", 0, ((0, "I", 1), (40, "H", 0x142))),
            ("replay with manual operation", 0, ((0, "I", 1), (40, "H", 0x102), (50, "B", 1))),
            ("manual operation without settings", 0, ((0, "I", 1), (50, "B", 1))),
            ("manual operation with DCB", 0, ((0, "I", 1), (4, "I", 9600), (40, "H", 2), (50, "B", 1))),
            ("TRANSFER with DCB but no settings", 0, ((0, "I", 1), (4, "I", 9600))),
        ):
            yield request("%s (%s)" % (label, "stopped" if stopped else "running"), 9,
                          args=(0, op, 0), edits=edits, stopped=stopped)
        for label, op, edits in (
            ("fresh TAKE", 1, ((22, "H", 0x1234),)),
            ("conditional re-TAKE", 1, ((0, "I", 1), (22, "H", 0x1234), (40, "H", 0x80))),
            ("TRANSFER", 0, ((0, "I", 1),)),
            ("replay", 0, ((0, "I", 1), (40, "H", 0x102))),
        ):
            if op == 1:
                yield request(label, 2, args=(0, op, 0), edits=edits,
                              stopped=stopped, lifecycle=1)
            else:
                yield request(label, 2, args=(0, op, 0), edits=edits, stopped=stopped, lifecycle=1)
    for op in (3, 4):
        yield request("token-only operation %d" % op, 2, args=(3, op, 0),
                      edits=((0, "I", 1),), lifecycle=1)
        yield request("unused input for op %d" % op, 9, args=(0, op, 0),
                      edits=((0, "I", 1), (4, "I", 9600)))

    yield from arena_init_cases(code, symbols)

    port = PTR_BASE + symbols["ser_area"] + 16
    cpu.mem[port] = 1
    cpu.mem[port + 32:port + 34] = bytes((1, 7))
    struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["lol_ptr"], 0x10, 0x600)
    struct.pack_into("<H", cpu.mem, 0x600e, 0x610)
    struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["s14_ceiling"], 0xa000)
    start = symbols["s14_template"]
    size = symbols["s14_template_end"] - start
    struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["s14_walk_ptr"] + 2, stage)
    tail = (stage << 4) + 0xca0
    cpu.mem[tail:tail + size] = cpu.mem[PTR_BASE + start:PTR_BASE + start + size]
    cpu.mem[0x6100:0x6105] = bytes((ord("Z"), 0x11, 6, 0x20, 0))
    struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["indos_ptr"], 1, 0x700)
    req_ser = PTR_BASE + symbols["req_ser"]
    for op, token in ((1, 0), (4, 0x107), (3, 0x107), (2, 0x107)):
        data = bytearray(96)
        struct.pack_into("<I", data, 0, token)
        if op == 1:
            struct.pack_into("<H", data, 22, 0x611)
        if op in (1, 2):
            struct.pack_into("<H", data, 40, 1)
        output = bytearray(data)
        if op != 2:
            struct.pack_into("<I", output, 52, 0x107)
        output[56:59] = bytes((1, 7, 2))
        if op != 4:
            if op in (1, 2):
                output[80] = 2
                output[82] = 3
            count = 2 if op == 2 else 1
            output[84] = output[88] = output[89] = count
        if op == 2:
            struct.pack_into("<I", cpu.mem, req_ser, 2)
        try:
            status, _, reply = pointer_call(
                cpu, 0x83, (0, op, 0), data, request=(stage, 0),
                buf=(stage << 16) | 0x20, marker=0, output=output)
            if (status, struct.unpack_from("<H", reply, 2)[0],
                    struct.unpack_from("<I", reply, 20)[0]) != (0, 0, 96):
                yield "serial ownership result for operation %d" % op
            if op == 2 and struct.unpack_from("<I", cpu.mem, req_ser)[0] != 2:
                yield "serial release changed a taken worker request"
        except (AssertionError, Stop) as exc:
            yield "serial ownership operation %d (%s)" % (op, exc)


def serial_exchange_cases(code, symbols):
    stage = 0x3200
    frame = stage << 4
    area = PTR_BASE + symbols["ser_area"]
    port = area + 16
    owner = PTR_BASE + symbols["s14_owners"]
    slot = PTR_BASE + symbols["req_ser"]

    for path in ("ring", "completed", "maintenance", "parked"):
        cpu = fixture_cpu(code)
        cpu.limit = 20000
        cpu.mem[PTR_BASE + symbols["mx_id"]] = 0xC0
        cpu.ptr_entries = tuple(symbols[n] for n in ("rdcu_int2f", "api_req", "api_ptr"))
        cpu.mem[PTR_BASE + symbols["core_ok"]] = 1
        struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["stage_seg"], stage)
        load_serial_code(cpu, symbols, stage)
        struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["indos_ptr"], 1, 0x700)
        cpu.mem[port:port + 2] = b"\x01\x05"
        cpu.mem[port + 32:port + 34] = b"\x01\x07"
        struct.pack_into("<H", cpu.mem, port + 38, 512)
        struct.pack_into("<I", cpu.mem, owner, 0x107)
        cpu.mem[owner + 12] = 7
        cpu.mem[owner + 47:owner + 51] = b"\x04\x00\x00\x09"
        tx = area + struct.unpack_from("<H", cpu.mem, port + 50)[0]
        rx = area + struct.unpack_from("<H", cpu.mem, port + 48)[0]
        cpu.mem[frame + 0xA0:frame + 0x4A0] = b"T" * 1024
        cpu.mem[rx:rx + 512] = b"R" * 512
        cpu.mem[PTR_BASE + symbols["ho_owed"]] = path == "maintenance"
        entries = []

        def admit(machine):
            machine.cf = False

        def image(machine):
            entries.append(machine.get(BX, 32))
            assert not machine.iflag, "image entered with interrupts enabled"
            machine.put(AX, 32, 0)
            if path == "completed":
                machine.mem[slot] = 3
                struct.pack_into("<H", machine.mem, PTR_BASE + symbols["ser_rq"] + 2, 0)
            elif path == "parked":
                machine.mem[slot] = 2

        cpu.calls[PTR_SHELL, symbols["rdcu_gate"]] = admit
        cpu.calls[PTR_SHELL, symbols["callcore"]] = image
        data = bytearray(96)
        struct.pack_into("<I", data, 0, 0x107)
        struct.pack_into("<6H", data, 24, 0xA0, stage, 1024, 0x4A0, stage, 1024)
        struct.pack_into("<H", data, 40, int(path == "ring"))
        output = bytearray(data)
        struct.pack_into("<IBBB", output, 52, 0x107, 1, 7, 2)
        struct.pack_into("<5H", output, 70, 256, 512, 0, 0, 256)
        output[80] = 3 if path == "completed" else 2
        output[82] = 4

        writes = []
        queued = False
        original_write = cpu.wr
        original_step = cpu.step
        boundaries = {port + 16: "TX", port + 18: "RX", frame + 84: "payload",
                      frame + 20: "length", frame + 2: "status"}

        def observe(seg, off, bits, value):
            nonlocal queued
            address = cpu.lin(seg, off)
            if address in boundaries:
                writes.append(boundaries[address])
                assert not cpu.iflag, "publication with IF set"
                queued = True
                if address == port + 16:
                    assert cpu.mem[tx:tx + 256] == b"T" * 256, "TX count before bytes"
                if address == port + 18:
                    assert cpu.mem[frame + 0x4A0:frame + 0x8A0] == b"R\0" * 512, "RX count before pairs"
            original_write(seg, off, bits, value)

        def step():
            assert not queued or not cpu.iflag, "pending IRQ became deliverable before commit"
            original_step()

        cpu.wr = observe
        cpu.step = step
        try:
            args = dict(request=(stage, 0), buf=(stage << 16) | 0x20, marker=0)
            ax, _, reply = pointer_call(cpu, 0x83, (0, 0, 0), data, output=output, **args)
            assert ax == 0 and writes == ["RX", "TX", "payload", "length", "status"]
            assert cpu.enabled_during_call == (path != "ring")
            assert entries == {"ring": [], "completed": [12], "maintenance": [6], "parked": [12]}[path], entries
            assert cpu.mem[slot] == (2 if path == "parked" else 0)
            assert queued and cpu.iflag, "deferred IRQ did not reach an eligible boundary"
            del cpu.wr
            del cpu.step

            # Deliver the pending IRQ with a real interrupt frame and IRET.
            # Its handler changes the attachment before the caller next runs.
            irq = 0x70
            struct.pack_into("<HH", cpu.mem, 4 * irq, 0, 0x5100)
            cpu.mem[0x51000:0x51005] = b"\xfe\x06" + struct.pack("<H", port + 33 - PTR_BASE) + b"\xcf"
            cpu.push(cpu.flags_word(), 16)
            cpu.push(cpu.s[CS], 16)
            cpu.push(cpu.ip, 16)
            cpu.iflag = False
            cpu.ip, cpu.s[CS] = struct.unpack_from("<HH", cpu.mem, 4 * irq)
            run(cpu)
            assert cpu.mem[port + 33] == 8
            assert cpu.mem[frame:frame + 32] == reply
            assert cpu.mem[frame + 32:frame + 128] == output
            assert cpu.mem[frame + 0x4A0:frame + 0x8A0] == b"R\0" * 512

            if path == "parked":
                # This is the request actually taken in the optional entry.
                # A critical-error idle point must neither resume it nor clear its wake.
                source = PTR_BASE + symbols["st_poll_from"]
                pending = PTR_BASE + symbols["s14_pending"]
                cpu.mem[source] = 1
                cpu.mem[0x7000:0x7002] = b"\x01\x01"
                cpu.mem[PTR_BASE + symbols["res_end"]:PTR_BASE + symbols["res_end"] + 2] = (
                    symbols["resident_end"].to_bytes(2, "little"))
                cpu.calls[PTR_SHELL, symbols["kq_drain"]] = lambda machine: None
                entries.clear()
                cpu.s[CS] = PTR_SHELL
                cpu.iflag = False
                near(cpu, symbols["do_poll"])
                # The prompt's keys still come from this poll: the image is
                # entered once, with the request and its wake left alone.
                assert entries == [0] and cpu.mem[slot] == 2 and cpu.mem[pending] == 1

            # The next resident call sees that departure. The old transfer's
            # returned pairs remain available until the caller reuses the span.
            status = bytearray(96)
            struct.pack_into("<I", status, 0, 0x107)
            reply = bytearray(status)
            reply[56:59] = bytes((1, 8, 1))
            ax, _, _ = pointer_call(cpu, 0x83, (0, 3, 0), status, output=reply, **args)
            assert ax == 2 and cpu.mem[frame + 0x4A0:frame + 0x8A0] == b"R\0" * 512
        except (AssertionError, Stop) as exc:
            yield "maximum %s transfer (%s)" % (path, exc or "unexpected result")
        else:
            yield None


def serial_wake_cases(code, symbols):
    pending = PTR_BASE + symbols["s14_pending"]
    source = PTR_BASE + symbols["st_poll_from"]
    for label, echo, newer, expected, idle, irq, critical in (
        ("no serial pass", 0, 0, 3, 0, 0, 0),
        ("only one port ran", 1, 0, 2, 0, 0, 0),
        ("newer work during the pass", 1, 1, 3, 0, 0, 0),
        *(("idle IRQ %d critical %d" % (irq, critical), 0 if critical else 1, 0,
           3 if critical else 2, 1, irq, critical)
          for irq in (0, 1) for critical in (0, 1)),
    ):
        cpu = fixture_cpu(code)
        cpu.s[CS] = PTR_SHELL
        cpu.ip = symbols["do_poll"]
        cpu.iflag = False
        slot = PTR_BASE + symbols["req_ser"]
        cpu.mem[slot] = 2
        cpu.mem[source] = idle
        cpu.mem[PTR_BASE + symbols["irq_kept"]] = irq
        struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["indos_ptr"], 1, 0x700)
        cpu.mem[0x7000:0x7002] = bytes((critical, idle))
        cpu.mem[pending] = 3
        struct.pack_into("<H", cpu.mem, PTR_BASE + symbols["res_end"], symbols["resident_end"])
        cpu.stops[PTR_SHELL, 0xffff] = "returned"
        cpu.push(0xffff, 16)
        seen = []
        told = []

        def turn(machine):
            seen.append(machine.mem[source + 2])
            told.append(machine.mem[source + 1])
            machine.mem[pending] |= newer
            machine.mem[source + 3] = echo

        cpu.calls[PTR_SHELL, symbols["rdcu_timed"]] = turn
        for helper in ("kq_drain", "c2_run", "irq_spent"):
            cpu.calls[PTR_SHELL, symbols[helper]] = lambda machine: None
        try:
            cpu.run()
        except Stop as exc:
            if exc.why != "returned":
                yield label + " (" + str(exc) + ")"
                continue
        # At a critical error the image is entered for the keys, takes no due
        # serial work and is told to leave serial work (bit 1 of the rearm byte).
        if (seen != ([0] if critical else [3]) or (told[0] & 2 != 0) != bool(critical) or
                cpu.mem[pending] != expected or
                cpu.mem[slot] != 2 or any(cpu.mem[source + 1:source + 4])):
            yield label + " left incorrect serial wake state"

HELPER_SEG = 0x8000


def install_helpers(cpu, code, symbols, seg=HELPER_SEG):
    """The helpers as INIT's last step copies them (rdcuwcb.inc, wcb_place)."""
    first, end = symbols["wcbh_start"], symbols["wcbh_end"]
    cpu.mem[seg << 4:(seg << 4) + end - first] = code[first:end]
    struct.pack_into("<HHHH", cpu.mem, PTR_BASE + symbols["wcb_hmem"],
                     symbols["wh_memory"] - first, seg, symbols["wh_chk"] - first, seg)


def aud_memory_case(code, symbols, *, linked=0, umb=True, state_fails=False,
                    link_inert=False, link_at=0x9FFF, successor=0xC800, stale=0, helpers=True):
    """Record 0035, section 3: the read of the UMB edge on a sound open, through the
    resident entry into the copied helper, with fake INT 21h 5802h/5803h.
    Returns (aud_umb, link state after, the link block's signature, DS, ES)."""
    cpu = fixture_cpu(code)
    base = PTR_BASE
    stub = 0x6000
    cpu.ivt = True
    struct.pack_into("<HH", cpu.mem, 0x21 * 4, 0, stub)
    if helpers:
        install_helpers(cpu, code, symbols)
    struct.pack_into("<HH", cpu.mem, base + symbols["lol_ptr"], 2, 0x100)
    struct.pack_into("<H", cpu.mem, 0x1000, 0x200)
    struct.pack_into("<I", cpu.mem, base + symbols["aud_umb"], stale)

    def mcb(seg, sig, owner, end):
        cpu.mem[seg << 4] = ord(sig)
        struct.pack_into("<HH", cpu.mem, (seg << 4) + 1, owner, end - seg - 1)

    mcb(0x200, "M", 0x201, link_at)
    if umb:
        mcb(link_at, "M" if linked else "Z", 8, successor)
        mcb(successor, "Z", 0, 0xE000)
    else:
        mcb(0x9FFF, "Z", 0, 0xA000)
    state = {"linked": linked if umb else 0, "calls": 0}

    def dos(c):
        ax, bx = c.get(AX, 16), c.get(BX, 16)
        c.cf = 0
        if ax == 0x5802 and not state_fails:
            c.put(AX, 8, state["linked"])
        elif ax == 0x5803 and bx in (0, 1) and umb:
            state["calls"] += 1
            state["linked"] = bx
            if not link_inert:
                c.mem[link_at << 4] = ord("M" if bx else "Z")
        else:
            c.put(AX, 16, 1)
            c.cf = 1

    cpu.traps[(stub, 0)] = dos
    cpu.s[DS] = cpu.s[ES] = 0x1234
    cpu.s[FS] = 0x4321
    near(cpu, symbols["aud_memory"])
    got_umb, = struct.unpack_from("<I", cpu.mem, base + symbols["aud_umb"])
    return got_umb, state["linked"], chr(cpu.mem[link_at << 4]), cpu.s[DS], cpu.s[ES], cpu.s[FS]


AUD_MEMORY_CASES = (
    ("unlinked upper chain", dict(), (0xC8000, 0, "Z")),
    ("linked upper chain kept linked", dict(linked=1), (0xC8000, 1, "M")),
    ("no upper blocks", dict(umb=False, stale=0xC8000), (0, 0, "Z")),
    ("link state unknown", dict(state_fails=True, stale=0xC8000), (0, 0, "Z")),
    ("link that does not extend the chain", dict(link_inert=True), (0, 0, "Z")),
    ("successor inside conventional memory", dict(link_at=0x8FFF, successor=0x9800), (0, 0, "Z")),
    ("no helpers copied", dict(helpers=False, stale=0xC8000), (0xC8000, 0, "Z")),
)


def aud_memory_failures(code, symbols, only=None):
    for label, kwargs, expected in AUD_MEMORY_CASES:
        if only is not None and label != only:
            continue
        try:
            got = aud_memory_case(code, symbols, **kwargs)
        except (Unsupported, Stop) as e:
            got = "stopped: %s" % e
        yield None if got == expected + (0x1234, 0x1234, 0x4321) else "sound memory %s: %r" % (label, got)


AUD_MEMORY_ALTERED = (
    ("link state restored", "        push ecx\n        call .link\n        pop ecx\n        jnc .keep\n",
     "        push ecx\n        pop ecx\n        jmp .keep\n", "unlinked upper chain"),
    ("link must extend the chain", "        mov es, dx\n        cmp byte [es:0], 'M'\n        jne .restore\n",
     "        mov es, dx\n", "link that does not extend the chain"),
    ("successor above conventional memory", "        cmp cx, di\n        jb .restore\n", "",
     "successor inside conventional memory"),
    ("link block may end above conventional memory",
     "        jc .restore\n        cmp byte [es:0], 'Z'\n        je .last\n",
     "        jc .restore\n        cmp cx, di\n        ja .restore\n        cmp byte [es:0], 'Z'\n        je .last\n",
     "unlinked upper chain"),
    ("stale edge cleared", "        mov dword [fs:aud_umb], 0\n", "", "link state unknown"),
    ("helpers absent", "        cmp word [cs:wcb_hmem+2], 0\n        je .r\n", "", "no helpers copied"),
)


# Record 0035, section 14.7: the bridge's block as the public WINAUDIO project's
# src/inc/winapi.h lays out struct wincb and struct winbridge.
WCB_TABLE = {0: struct.pack("<I", 0x42433357), 4: struct.pack("<H", 0x0120), 6: struct.pack("<H", 2048),
             12: struct.pack("<H", 0x000A), 20: struct.pack("<H", 0x0001), 36: struct.pack("<H", 0xD4),
             2272: b"WBRG"}


def wcb_expected(shell_seg, usb=True):
    block = bytearray(2304)
    for off, data in WCB_TABLE.items():
        block[off:off + len(data)] = data
    if not usb:
        block[20:22] = b"\0\0"
    block[34:36] = struct.pack("<H", shell_seg)
    return bytes(block)


def wcb_int2f(code, symbols, ax, st=1, seg=0x7000, regs=None, setup=None):
    """rdcu_int2f entered as INT 2Fh with wcb_st and wcb_seg set; old2f is a model of the
    rest of the chain that records what reached it. Returns (registers, reached)."""
    cpu = fixture_cpu(code)
    base = PTR_BASE
    cpu.mem[base + symbols["wcb_st"]] = st
    struct.pack_into("<H", cpu.mem, base + symbols["wcb_seg"], seg)
    cpu.mem[base + symbols["mx_id"]] = 0xC0
    struct.pack_into("<HH", cpu.mem, base + symbols["old2f"], 0, 0x6000)
    reached = []
    values = dict(bx=0x1111, cx=0x2222, dx=0x3333, si=0x4444, di=0x5555, bp=0x6666, es=0x7777, ds=0x8888)
    values.update(regs or {})

    def chain(c):
        reached.append((c.get(AX, 16), c.get(BX, 32), c.get(CX, 16), c.get(DX, 16), c.get(DI, 16), c.s[ES], c.s[DS]))

    cpu.traps[(0x6000, 0)] = chain
    cpu.put(AX, 16, ax)
    cpu.put(BX, 32, values.get("ebx", 0xABCD0000 | values["bx"]))
    for reg, name in ((CX, "cx"), (DX, "dx"), (DI, "di")):
        cpu.put(reg, 16, values[name])
    cpu.s[ES], cpu.s[DS] = values["es"], values["ds"]
    cpu.r[SP] = 0x1000
    cpu.push(0x0202, 16)
    cpu.push(0x5000, 16)
    cpu.push(0x100, 16)
    cpu.ip = symbols["rdcu_int2f"]
    if setup:
        setup(cpu)
    values["cpu"] = cpu
    run(cpu)
    got = (cpu.get(AX, 16), cpu.get(BX, 32), cpu.get(CX, 16), cpu.get(DX, 16), cpu.get(DI, 16), cpu.s[ES], cpu.s[DS])
    block = bytes(cpu.mem[(seg << 4):(seg << 4) + 2304])
    return got, reached, block, values


def wcb_answer_failures(code, symbols):
    got, reached, _, v = wcb_int2f(code, symbols, 0xD400, regs=dict(cx=0x1234))
    yield None if (got[0] & 0xFF, got[1] & 0xFFFF, got[2], got[4], got[5]) == (0xFF, 0x3357, 0x1234, 0, 0x7000) \
        and not reached else "bridge answer to D400h: %r %r" % (got, reached)
    for st in (0, 2, 3):
        got, reached, _, v = wcb_int2f(code, symbols, 0xD400, st=st)
        yield None if len(reached) == 1 and reached[0][0] == 0xD400 else \
            "bridge answer given in state %d: %r" % (st, reached)
    # whom the lookup answers while Windows runs: (mode, virtual machine, WINAUDIO, answered)
    for mode, vm, audio, answered, what in (
            (1, 1, True, False, "given to Windows' own machine"),
            (1, 2, True, True, "not given to a DOS box"),
            (1, 0, True, True, "not given before Windows' machines run"),
            (2, 0, True, False, "given in standard mode"),
            (1, 1, False, True, "not given to Windows without WINAUDIO"),
            (2, 0, False, True, "not given in standard mode without WINAUDIO"),
            (1, 1, "other", True, "not given where another program answers D500h")):
        def windows(c, mode=mode, vm=vm, audio=audio):
            c.mem[PTR_BASE + symbols["wcb_win"]] = mode

            def int2f(cpu):
                if vm and cpu.get(AX, 16) == 0x1683:
                    cpu.put(BX, 16, vm)
                elif audio and cpu.get(AX, 16) == 0xD500:
                    cpu.put(AX, 16, 0xD5FF)
                    cpu.put(BX, 16, 0x1234 if audio == "other" else 0x3357)
                    cpu.put(DI, 16, 0x0BAD)
                    cpu.s[ES] = 0x0BAD
            c.ints[0x2F] = int2f
        got, reached, _, v = wcb_int2f(code, symbols, 0xD400, regs=dict(cx=0x1234), setup=windows)
        yield None if ((got[0] & 0xFF, got[1] & 0xFFFF, got[2], got[5]) == (0xFF, 0x3357, 0x1234, 0x7000)
                       and not reached if answered else
                       reached == [(0xD400, 0xABCD1111, 0x1234, v["dx"], v["di"], v["es"], v["ds"])]) else \
            "bridge answer %s: %r %r" % (what, got, reached)
    # the start and the end of Windows as the handler itself sees them
    for dx, mode in ((1, 2), (0, 1)):
        def at(c, win, dx=dx, mode=mode, win_was=None):
            c.mem[PTR_BASE + symbols["wcb_win"]] = win
            c.mem[PTR_BASE + symbols["win_on"]] = 1 if dx == 0 and win == 0 else 0
        for ax, before, after, cx in ((0x1605, 0, mode, 0), (0x1605, 0, 0, 1), (0x1606, mode, 0, 0)):
            _, _, _, v = wcb_int2f(code, symbols, ax, regs=dict(cx=cx, dx=dx),
                                   setup=lambda c, win=before: at(c, win))
            seen = v["cpu"].mem[PTR_BASE + symbols["wcb_win"]]
            yield None if seen == after else "Windows' mode after %04Xh, DX %d, CX %d: %d" % (ax, dx, cx, seen)
    yield from vm_adopt_failures(code, symbols)
    for ax in (0xD401, 0xD403, 0xD4FF):
        before = bytes(range(256)) * 9
        cpu_regs = dict(es=0x7000, di=0x0000)
        got, reached, block, v = wcb_int2f(code, symbols, ax, regs=cpu_regs)
        want = (ax, 0xABCD0000 | v["bx"], v["cx"], v["dx"], 0, 0x7000, v["ds"])
        yield None if reached == [want] and got == want and block == bytes(2304) else \
            "D4h AL %02Xh not passed down untouched: %r %r" % (ax & 0xFF, reached, got)


# The monitor's three descriptors: code, data, data, base 0, 4 GB, ring 0.
VM_DESCS = bytes.fromhex("FFFF0000009ACF00" "FFFF00000092CF00" "FFFF00000092CF00")
VM_ENTRY = 0x0009F123                                   # in the monitor's own segment
VM_VECTOR = 0x43210000                                  # INT 67h at the hand-over
VM_SEL = 0x30                                           # SEL_VCPI (rdcudos.asm)


def vm_handover(code, symbols, st):
    def setup(cpu):
        cpu.mem[0x30100:0x30100 + len(VM_DESCS)] = VM_DESCS
        struct.pack_into("<I", cpu.mem, 0x67 * 4, VM_VECTOR)
    return wcb_int2f(code, symbols, 0xD404, st=st, setup=setup, regs=dict(es=0x3000, di=0x100, ebx=VM_ENTRY))


def vm_gate(cpu, symbols):
    """rdcu_gate in V86 mode; CF as it answers."""
    cpu.msw = 1
    cpu.s[CS] = PTR_BASE >> 4
    near(cpu, symbols["rdcu_gate"])
    return cpu.cf


def aside_say_failures(code, symbols):
    """The message of standing aside: on the screen in a text mode, kept in a graphics mode."""
    for mode, said in ((3, True), (7, True), (0x12, False), (0x13, False)):
        cpu = fixture_cpu(code)
        cpu.msw = 1
        cpu.s[CS] = PTR_BASE >> 4
        cpu.mem[PTR_BASE + symbols["aside_owed"]] = 1
        cpu.mem[0x449] = mode
        shown = bytearray()

        def video(c):
            shown.append(c.get(AX, 16) & 0xFF)
            for reg in (BP, SI, DI, CX, DX):        # a video hook that keeps nothing
                c.put(reg, 16, 0xDEAD)

        cpu.ints[0x10] = video
        for reg in (BP, DI, CX, DX):
            cpu.put(reg, 16, 0x1234)
        near(cpu, symbols["rdcu_aside_say"])
        yield None if all(cpu.get(reg, 16) == 0x1234 for reg in (BP, DI, CX, DX)) \
            else "aside message changed a register in mode %02Xh" % mode
        ok = bytes(shown).startswith(b"\r\nRDCUDOS: USB stopped. Restart the PC.\r\n") if said else not shown
        yield None if ok and cpu.mem[PTR_BASE + symbols["aside_owed"]] == (0 if said else 1) \
            else "aside message in mode %02Xh: %r" % (mode, bytes(shown[:20]))
    cpu = fixture_cpu(code)
    cpu.msw = 0
    cpu.s[CS] = PTR_BASE >> 4
    cpu.mem[PTR_BASE + symbols["aside_owed"]] = 1
    cpu.mem[0x449] = 3
    shown = []
    cpu.ints[0x10] = shown.append
    near(cpu, symbols["rdcu_aside_say"])
    yield None if not shown else "aside message in real mode, where the driver serves again"
    cpu = fixture_cpu(code)
    cpu.msw = 1
    cpu.s[CS] = PTR_BASE >> 4
    cpu.mem[PTR_BASE + symbols["aside_owed"]] = cpu.mem[PTR_BASE + symbols["ho_on"]] = 1
    cpu.mem[0x449] = 3
    shown = []
    cpu.ints[0x10] = shown.append
    near(cpu, symbols["rdcu_aside_say"])
    yield None if not shown and cpu.mem[PTR_BASE + symbols["aside_owed"]] == 1 \
        else "aside message while Windows has the controllers"


def vm_adopt_failures(code, symbols):
    base = PTR_BASE
    yield from aside_say_failures(code, symbols)
    for st in (1, 0, 2, 3):
        got, reached, _, v = vm_handover(code, symbols, st)
        cpu = v["cpu"]
        at = base + symbols["gdt"] + VM_SEL
        entry, = struct.unpack_from("<I", cpu.mem, base + symbols["vcpi_pmentry"])
        yield None if (bytes(cpu.mem[at:at + 24]) == VM_DESCS and entry == VM_ENTRY
                       and cpu.mem[base + symbols["gate_vcpi"]] == 1 and cpu.mem[base + symbols["vm_mon"]] == 1
                       and cpu.mem[base + symbols["v86_st"]] == 0) \
            else "D404h not taken in state %d: %08X %r" % (st, entry, bytes(cpu.mem[at:at + 24]))
        kept = (VM_ENTRY, 0x2222, 0x3333, 0x100, 0x3000, 0x8888)
        if st == 1:
            yield None if not reached and got[0] == 0 and got[1:] == kept else \
                "D404h answer in state 1: %r %r" % (reached, got)
        else:
            want = (0xD404,) + kept
            yield None if reached == [want] and got == want else \
                "D404h not passed down in state %d: %r %r" % (st, reached, got)

    # The gate in V86 mode under a server that answers a WINDRV driver's question only.
    def server(cpu):
        if cpu.get(BX, 16) == 0x5733:
            cpu.put(AX, 16, 0x0000)
            cpu.put(BX, 16, 0x0100)
        else:
            cpu.put(AX, 16, 0x8400)

    for taken in (False, True):
        if taken:
            cpu = vm_handover(code, symbols, 1)[3]["cpu"]
        else:
            cpu = fixture_cpu(code)
        cpu.ints[0x67] = server
        for name in ("e9_str", "e9_dec"):
            cpu.calls[base >> 4, symbols[name]] = lambda c: None
        struct.pack_into("<I", cpu.mem, 0x67 * 4, 0x43210000)
        shut = vm_gate(cpu, symbols)
        yield None if shut == (0 if taken else 1) else \
            "gate in V86 mode %s the hand-over: CF %d" % ("after" if taken else "without", shut)
        if not taken:
            continue
        # The monitor's INT 67h moves (its expanded memory header): still served, nothing owed.
        struct.pack_into("<I", cpu.mem, 0x67 * 4, 0x9E000012)
        struct.pack_into("<H", cpu.mem, 0x46C, 100)
        shut = vm_gate(cpu, symbols)
        if "gate_vcpi_vec" not in symbols:          # no pointer interface: nothing kept or owed
            yield None if not shut else "gate after the monitor moved INT 67h: CF %d" % shut
            continue
        vector, = struct.unpack_from("<I", cpu.mem, base + symbols["gate_vcpi_vec"])
        yield None if not shut and vector == 0x9E000012 and not cpu.mem[base + symbols["v86_owed"]] \
            else "gate after the monitor moved INT 67h: CF %d vector %08X owed %d" % (
                shut, vector, cpu.mem[base + symbols["v86_owed"]])
        # Hooked by another program later: not followed, and served as under any server.
        struct.pack_into("<I", cpu.mem, 0x67 * 4, 0x20000034)
        struct.pack_into("<H", cpu.mem, 0x46C, 200)
        shut = vm_gate(cpu, symbols)
        vector, = struct.unpack_from("<I", cpu.mem, base + symbols["gate_vcpi_vec"])
        yield None if not shut and vector == 0x9E000012 and cpu.mem[base + symbols["v86_owed"]] \
            else "gate after INT 67h was hooked: CF %d vector %08X owed %d" % (
                shut, vector, cpu.mem[base + symbols["v86_owed"]])

    # A monitor that handed over and never ran: a server loaded later is not entered.
    cpu = vm_handover(code, symbols, 1)[3]["cpu"]
    cpu.ints[0x67] = server
    for name in ("e9_str", "e9_dec"):
        cpu.calls[base >> 4, symbols[name]] = lambda c: None
    struct.pack_into("<I", cpu.mem, 0x67 * 4, 0x30000034)
    shut = vm_gate(cpu, symbols)
    yield None if shut and not cpu.mem[base + symbols["gate_vcpi"]] \
        else "another server entered through the monitor's hand-over: CF %d" % shut


def wcb_init_case(code, symbols, *, clash=False, umb=0xD000, frame=0, res_end=0x7000, ems=True):
    """wcb_init with a model INT 2Fh chain, XMS driver and EMS manager."""
    cpu = fixture_cpu(code)
    base = PTR_BASE
    cpu.ivt = True
    struct.pack_into("<HH", cpu.mem, 0x2F * 4, 0, 0x6000)
    struct.pack_into("<HH", cpu.mem, 0x67 * 4, 0x100, 0x6000)
    if ems:
        cpu.mem[0x6000A:0x60012] = b"EMMXXXX0"
    struct.pack_into("<HH", cpu.mem, base + symbols["xmsentry"], 0, 0x5000)
    struct.pack_into("<H", cpu.mem, base + symbols["res_end"], res_end)
    struct.pack_into("<I", cpu.mem, base + symbols["drv_lin"], base)
    asked, xms = [], []

    def chain(c):
        asked.append((c.get(AX, 16), c.get(BX, 16), c.get(CX, 16), c.get(DI, 16), c.s[ES]))
        if clash and c.get(AX, 16) == 0xD400:
            c.put(AX, 16, 0xD4FF)
            c.put(BX, 16, 0x3357)
            c.s[ES] = 0x9000

    def emm(c):
        if frame and c.get(AX, 16) >> 8 == 0x41:
            c.put(AX, 16, 0)
            c.put(BX, 16, frame)
        else:
            c.put(AX, 16, 0x8000)
            c.put(BX, 16, 0xBEEF)

    cpu.traps[(0x6000, 0)] = chain
    cpu.traps[(0x6000, 0x100)] = emm
    cpu.stops[0x5000, 0] = "xms"
    cpu.ip = symbols["wcb_init"]
    cpu.r[SP] = 0x1000
    cpu.push(0xFFFF, 16)
    while True:
        try:
            cpu.run()
            break
        except Stop as stop:
            if stop.why == "returned":
                break
            if stop.why != "xms":
                raise
            fn, dx = cpu.get(AX, 16) >> 8, cpu.get(DX, 16)
            xms.append((fn, dx))
            if fn == 0x10 and umb:
                cpu.put(AX, 16, 1)
                cpu.put(BX, 16, umb)
            elif fn == 0x11:
                cpu.put(AX, 16, 1)
            else:
                cpu.put(AX, 16, 0)
                cpu.put(BX, 16, 0x00B0)
            cpu.ip = cpu.pop(16)
            cpu.s[CS] = cpu.pop(16)
    rd = lambda name, fmt: struct.unpack_from(fmt, cpu.mem, base + symbols[name])[0]
    hmem = struct.unpack_from("<HHHH", cpu.mem, base + symbols["wcb_hmem"])
    return dict(st=cpu.mem[base + symbols["wcb_st"]], seg=rd("wcb_seg", "<H"), lin=rd("wcb_lin", "<I"),
                fill=cpu.mem[base + symbols["wcb_fill"]], res_end=rd("res_end", "<H"),
                low_end=rd("wcb_low_end", "<H"), hi=rd("api_shell_hi", "<I"), asked=asked, xms=xms, ems=rd("aud_ems", "<I"), helpers=hmem,
                pend=rd("wcb_hpend", "<H") if "wcb_hpend" in symbols else None)


def helper_paras(symbols):
    return (symbols["wcbh_end"] - symbols["wcbh_start"] + 15) >> 4


def helper_far(symbols, seg):
    first = symbols["wcbh_start"]
    return (symbols["wh_memory"] - first, seg, symbols["wh_chk"] - first, seg)


def wcb_init_failures(code, symbols):
    shell = PTR_SHELL
    h = helper_paras(symbols)
    r = wcb_init_case(code, symbols, clash=True)
    yield None if (r["st"], r["xms"], r["fill"], r["res_end"], r["helpers"], r["pend"], r["asked"]) == \
        (3, [(0x10, h)], 1, 0x7000, helper_far(symbols, 0), 0xD000, [(0xD400, 0, 0, 0, 0)]) else \
        "bridge clash at INIT: %r" % r
    r = wcb_init_case(code, symbols)
    yield None if (r["st"], r["seg"], r["lin"], r["fill"], r["res_end"], r["xms"], r["helpers"], r["pend"]) == \
        (0, 0xD000, 0xD0000, 3, 0x7000, [(0x10, 144 + h)], helper_far(symbols, 0), 0xD000 + 144) else \
        "bridge block in an upper memory block: %r" % r
    # INIT runs with interrupts on, and the poll of INT 08h or INT 70h (do_poll, wcb_chk)
    # calls the probe whenever wcb_st is 1: between wcb_init and wcb_place neither the
    # answer nor a helper's segment may be given, since the helpers are not copied yet.
    for case in (dict(), dict(clash=True), dict(umb=0, res_end=0x7005), dict(frame=0xD000)):
        r = wcb_init_case(code, symbols, **case)
        yield None if r["st"] != 1 and r["helpers"][1] == 0 and r["helpers"][3] == 0 else \
            "bridge probe reachable before the helpers are copied: %r" % r
    r = wcb_init_case(code, symbols, frame=0xD000)
    seg = shell + 0x7000 // 16
    size = (144 + h) * 16
    yield None if (r["st"], r["seg"], r["res_end"], r["low_end"], r["xms"], r["hi"], r["pend"]) == \
        (0, seg, 0x7000, 0x7000 + size, [(0x10, 144 + h), (0x11, 0xD000)], PTR_BASE + 0x7000 + size,
         seg + 144) else "bridge block in the EMS page frame not given back: %r" % r
    r = wcb_init_case(code, symbols, frame=0xC000)
    yield None if (r["st"], r["seg"], r["ems"]) == (0, 0xD000, 0xC0000) else \
        "bridge block beside the page frame: %r" % r
    r = wcb_init_case(code, symbols, frame=0xE000)
    yield None if (r["st"], r["seg"]) == (0, 0xD000) else "bridge block below the page frame: %r" % r
    r = wcb_init_case(code, symbols, umb=0, res_end=0x7005)
    seg = shell + 0x7010 // 16
    yield None if (r["st"], r["seg"], r["lin"], r["fill"], r["res_end"], r["low_end"]) == \
        (0, seg, seg << 4, 3, 0x7005, 0x7010 + size) else "bridge block after the resident end: %r" % r
    r = wcb_init_case(code, symbols, ems=False, frame=0xE000)
    yield None if r["ems"] == 0 else "no EMS manager: %r" % r
    r = wcb_init_case(code, symbols, frame=0)
    yield None if r["ems"] == 0 else "EMS manager without a page frame: %r" % r


def wcb_place_case(code, symbols, fill=3, seg=0x7000, win=False, st=0, hseg=0x7090, sister=None):
    """wcb_place as INIT's return runs it, after wcb_init: FILL bit 1 the block, bit 0 the
    helpers; the helpers' segment waits in wcb_hpend. Returns the block, wcb_fill, DS, ES,
    whether the helpers were copied, wcb_st and the helpers' far pointers."""
    cpu = fixture_cpu(code)
    base = PTR_BASE
    cpu.mem[base + symbols["wcb_fill"]] = fill
    cpu.mem[base + symbols["wcb_st"]] = st
    struct.pack_into("<H", cpu.mem, base + symbols["wcb_seg"], seg)
    struct.pack_into("<HHHH", cpu.mem, base + symbols["wcb_hmem"], *helper_far(symbols, 0))
    if "wcb_hpend" in symbols:
        struct.pack_into("<H", cpu.mem, base + symbols["wcb_hpend"], hseg)
    if win:
        cpu.mem[base + symbols["ho_switches"]] |= 1
    h = helper_paras(symbols) * 16
    cpu.mem[(seg << 4):(seg << 4) + 2304] = b"\xA5" * 2304
    cpu.mem[(hseg << 4):(hseg << 4) + h] = b"\x5A" * h
    cpu.r[SP] = 0x1000
    cpu.push(0xFFFF, 16)                # the request routine's return
    cpu.push(0x1111, 16)                # ds
    cpu.push(0x2222, 16)                # es
    for _ in range(8):
        cpu.push(0, 32)                 # pushad
    cpu.ivt = True
    struct.pack_into("<HH", cpu.mem, 0x2F * 4, 0, 0x6000)

    def chain(c):
        if sister and c.get(AX, 16) == 0xD500:
            c.put(AX, 16, 0xD5FF)
            c.put(BX, 16, 0x3357)
            c.s[ES], c.r[DI] = sister

    cpu.traps[(0x6000, 0)] = chain
    cpu.ip = symbols["wcb_place"]
    run(cpu)
    wcb_place_case.peer = None if not sister else struct.unpack_from("<HH", cpu.mem, (sister[0] << 4) + sister[1] + 2276)
    n = symbols["wcbh_end"] - symbols["wcbh_start"]
    helpers = bytes(cpu.mem[(hseg << 4):(hseg << 4) + n]) == code[symbols["wcbh_start"]:symbols["wcbh_end"]]
    return (bytes(cpu.mem[(seg << 4):(seg << 4) + 2304]), cpu.mem[base + symbols["wcb_fill"]], cpu.s[DS], cpu.s[ES],
            helpers, cpu.mem[base + symbols["wcb_st"]],
            struct.unpack_from("<HHHH", cpu.mem, base + symbols["wcb_hmem"]))


def wcb_place_failures(code, symbols):
    block, fill, ds, es, helpers, st, far = wcb_place_case(code, symbols)
    yield None if block == wcb_expected(PTR_SHELL) and fill == 0 and (ds, es) == (0x1111, 0x2222) else \
        "bridge block bytes against winapi.h: %s" % [i for i in range(2304) if block[i] != wcb_expected(PTR_SHELL)[i]][:8]
    yield None if helpers else "sound helpers not copied"
    yield None if (st, far) == (1, helper_far(symbols, 0x7090)) else \
        "bridge answer and helpers not given after the copy: %r %r" % (st, far)
    block, fill, ds, es, helpers, st, far = wcb_place_case(code, symbols, win=True)
    yield None if block == wcb_expected(PTR_SHELL, usb=False) else "bridge block with /WIN: OPT_USB set"
    block, fill, ds, es, helpers, st, far = wcb_place_case(code, symbols, fill=1, st=3)
    yield None if block == b"\xA5" * 2304 and helpers and (st, far) == (3, helper_far(symbols, 0x7090)) else \
        "bridge block written after the clash: %r %r %r" % (helpers, st, far)
    block, fill, ds, es, helpers, st, far = wcb_place_case(code, symbols, fill=0)
    yield None if block == b"\xA5" * 2304 and not helpers and (ds, es) == (0x1111, 0x2222) \
        and (st, far) == (0, helper_far(symbols, 0)) else \
        "bridge block written without INIT's fill"


def wcb_link_failures(code, symbols):
    """WINAUDIO.SYS loaded first: the two control blocks linked at INIT."""
    block, fill, ds, es, helpers, st, far = wcb_place_case(code, symbols, sister=(0x8000, 0x100))
    want = bytearray(wcb_expected(PTR_SHELL))
    want[2276:2280] = struct.pack("<HH", 0x100, 0x8000)
    yield None if block == bytes(want) and wcb_place_case.peer == (0, 0x7000) and (ds, es) == (0x1111, 0x2222) \
        else "sound driver loaded first not linked: %r %r" % (block[2276:2280], wcb_place_case.peer)
    block = wcb_place_case(code, symbols, fill=1, st=3, sister=(0x8000, 0x100))[0]
    yield None if block == b"\xA5" * 2304 and wcb_place_case.peer == (0, 0) \
        else "linked though another program answers: %r" % (wcb_place_case.peer,)


def vm_cleared_failures(code, symbols):
    """INT 67h's vector cleared, as WINAUDIO's monitor does for Windows' start, under
    each loading order, and under a server that handed nothing over (EMM386)."""
    base = PTR_BASE

    asked = []

    def server(cpu):
        asked.append(1)
        cpu.put(AX, 16, 0x0000 if cpu.get(BX, 16) == 0x5733 else 0x8400)

    def gate(cpu, vector, tick):
        struct.pack_into("<I", cpu.mem, 0x67 * 4, vector)
        struct.pack_into("<H", cpu.mem, 0x46C, tick)
        return vm_gate(cpu, symbols)

    def ready(cpu):
        cpu.ints[0x67] = server
        for name in ("e9_str", "e9_dec"):
            cpu.calls[base >> 4, symbols[name]] = lambda c: None
        return cpu

    def vector_kept(cpu):
        if "gate_vcpi_vec" not in symbols:
            return None
        return struct.unpack_from("<I", cpu.mem, base + symbols["gate_vcpi_vec"])[0], \
            cpu.mem[base + symbols["v86_owed"]]

    # The monitor loaded after the driver: its hand-over (D404h).
    cpu = ready(vm_handover(code, symbols, 1)[3]["cpu"])
    first = gate(cpu, VM_VECTOR, 1)
    kept = vector_kept(cpu)
    cleared = gate(cpu, 0, 2)
    yield None if not first and not cleared and vector_kept(cpu) == kept \
        else "vector cleared after a hand-over: CF %d %d %r" % (first, cleared, vector_kept(cpu))

    # A hand-over never seen serving: no call through a cleared vector, and it stays pending.
    cpu = ready(vm_handover(code, symbols, 1)[3]["cpu"])
    del asked[:]
    pending = gate(cpu, 0, 1)
    yield None if pending and not asked and cpu.mem[base + symbols["vm_mon"]] == 1 \
        else "vector cleared, hand-over pending: CF %d, %d calls" % (pending, len(asked))

    # A hand-over whose server refuses the question is not seen serving: a cleared vector
    # after it is never entered.
    cpu = ready(vm_handover(code, symbols, 1)[3]["cpu"])
    cpu.ints[0x67] = lambda c: (asked.append(1), c.put(AX, 16, 0x8400))
    refused = gate(cpu, VM_VECTOR, 1)
    del asked[:]
    after = gate(cpu, 0, 2)
    yield None if refused and after and not asked and cpu.mem[base + symbols["vm_mon"]] == 1 \
        else "vector cleared after a refused question: CF %d %d, %d calls" % (refused, after, len(asked))

    # The monitor loaded before the driver: INIT under its server, found by D500h.
    # handler: a bare IRET is the peer monitor's stand-in; another is a server's own (EMM386
    # with a sound driver); with no VCPI switch set up (real mode at INIT) neither counts.
    for switch, handler, peer in ((1, 0xCF, 0x4200), (1, 0x80, 0x4200), (0, 0xCF, 0x4200), (1, 0xCF, 0x2000)):
        monitor = switch == 1 and handler == 0xCF and peer == 0x4200
        cpu = fixture_cpu(code)
        cpu.mem[base + symbols["gate_vcpi"]] = switch
        cpu.mem[base + symbols["vcpi_ok"]] = 0      # as under the bridge's zeroes
        cpu.mem[(VM_VECTOR >> 16) * 16 + (VM_VECTOR & 0xFFFF)] = handler
        cpu.mem[base + symbols["wcb_fill"]] = 3
        struct.pack_into("<H", cpu.mem, base + symbols["wcb_seg"], 0x7000)
        struct.pack_into("<HHHH", cpu.mem, base + symbols["wcb_hmem"], *helper_far(symbols, 0))
        struct.pack_into("<H", cpu.mem, base + symbols["wcb_hpend"], 0x7090)
        struct.pack_into("<I", cpu.mem, 0x67 * 4, VM_VECTOR)
        cpu.ivt = True
        struct.pack_into("<HH", cpu.mem, 0x2F * 4, 0, 0x6000)

        def sister(c):
            if c.get(AX, 16) == 0xD500:
                c.put(AX, 16, 0xD5FF)
                c.put(BX, 16, 0x3357)
                c.s[ES], c.r[DI] = peer, 0x100

        cpu.traps[(0x6000, 0)] = sister
        cpu.r[SP] = 0x1000
        for word, bits in ((0xFFFF, 16), (0x1111, 16), (0x2222, 16)) + ((0, 32),) * 8:
            cpu.push(word, bits)
        cpu.ip = symbols["wcb_place"]
        run(cpu)
        marked = cpu.mem[base + symbols["vm_mon"]]
        yield None if marked == (2 if monitor else 0) \
            else "driver loaded second, switch %d handler %02X peer %04X: marked %d" % (switch, handler, peer, marked)
        if monitor:
            cpu.ivt = False
            cpu.s = [base >> 4, base >> 4, 0x4000, 0x4000, 0, 0]
            ready(cpu)
            cpu.mem[base + symbols["gate_vcpi"]] = 1
            struct.pack_into("<I", cpu.mem, base + symbols["vcpi_pmentry"], VM_ENTRY)
            if "gate_vcpi_vec" in symbols:
                struct.pack_into("<I", cpu.mem, base + symbols["gate_vcpi_vec"], VM_VECTOR)
            first = gate(cpu, VM_VECTOR, 1)
            cleared = gate(cpu, 0, 2)
            yield None if not first and not cleared else "vector cleared, monitor first: CF %d %d" % (first, cleared)

    # EMM386: VCPI at INIT, nothing handed over. A cleared vector is never entered.
    cpu = ready(fixture_cpu(code))
    cpu.mem[base + symbols["gate_vcpi"]] = 1
    if "gate_vcpi_vec" in symbols:
        struct.pack_into("<I", cpu.mem, base + symbols["gate_vcpi_vec"], VM_VECTOR)
    first = gate(cpu, VM_VECTOR, 1)
    del asked[:]
    cleared = gate(cpu, 0, 2)
    yield None if not first and cleared and not asked \
        else "vector cleared under EMM386: CF %d %d, %d calls" % (first, cleared, len(asked))


def wcb_chk_case(code, symbols, answer, ticks=18, st=1, ho=0, api=0):
    cpu = fixture_cpu(code)
    base = PTR_BASE
    install_helpers(cpu, code, symbols)
    cpu.mem[base + symbols["api_busy"]] = api
    cpu.ivt = True
    struct.pack_into("<HH", cpu.mem, 0x2F * 4, 0, 0x6000)
    cpu.mem[base + symbols["wcb_st"]] = st
    cpu.mem[base + symbols["ho_on"]] = ho
    struct.pack_into("<H", cpu.mem, base + symbols["wcb_seg"], 0x7000)
    struct.pack_into("<I", cpu.mem, base + symbols["st_irq0"], 1000 + ticks)
    struct.pack_into("<I", cpu.mem, base + symbols["wcb_last"], 1000)
    asked = []

    def chain(c):
        asked.append(c.get(AX, 16))
        if answer:
            c.put(AX, 16, 0xD4FF)
            c.put(BX, 16, 0x3357)
            c.s[ES], c.r[DI] = answer

    cpu.traps[(0x6000, 0)] = chain
    cpu.s[DS], cpu.s[ES], cpu.s[FS] = 0x1234, 0x4321, 0x5678
    cpu.put(AX, 32, 0x11112222)
    cpu.ip = symbols["wcb_chk"]
    cpu.r[SP] = 0x1000
    cpu.push(0xFFFF, 16)
    run(cpu)
    return cpu.mem[base + symbols["wcb_st"]], asked, (cpu.s[DS], cpu.s[ES], cpu.s[FS], cpu.get(AX, 32))


def wcb_chk_failures(code, symbols):
    kept = (0x1234, 0x4321, 0x5678, 0x11112222)
    for label, kwargs, want in (
        ("own block answered", dict(answer=(0x7000, 0)), (1, [0xD400], kept)),
        ("another block in front", dict(answer=(0x9000, 0)), (2, [0xD400], kept)),
        ("another offset in front", dict(answer=(0x7000, 0x10)), (2, [0xD400], kept)),
        ("nobody answers", dict(answer=None), (1, [0xD400], kept)),
        ("less than a second", dict(answer=(0x9000, 0), ticks=17), (1, [], kept)),
        ("Windows has the hardware", dict(answer=(0x9000, 0), ho=1), (1, [], kept)),
        ("already withdrawn", dict(answer=(0x9000, 0), st=2), (2, [], kept)),
        ("the shell's interface entered", dict(answer=(0x9000, 0), api=1), (1, [], kept)),
    ):
        got = wcb_chk_case(code, symbols, **kwargs)
        yield None if got == want else "bridge probe, %s: %r" % (label, got)


W30X_PSP = {"DOSX.EXE itself": 0x5200, "a program DOSX started": 0x5300, "dosx in lower case": 0x5400,
            "another program": 0x5500,
            "a longer name": 0x5600}


def w30x_hook(code, symbols, ax, win_on=0):
    def setup(cpu):
        cpu.mem[PTR_BASE + symbols["win_on"]] = win_on

        def chain(c):
            c.put(BX, 16, 0x10)
            c.s[ES] = 0x6000
        cpu.traps[(0x6000, 0)] = chain
    got, _, _, values = wcb_int2f(code, symbols, ax, setup=setup)
    return got, values["cpu"]


def w30x_call(code, symbols, who, fn=0x08, start=1088 * 1024, size=60000, refuse=(), win_on=0):
    """The XMS entry handed out, called by the process who against a model of an XMS driver
    with one free block: the registers, the functions that reached the driver and the
    handles still held and locked."""
    cpu = fixture_cpu(code)
    cpu.mem[PTR_BASE + symbols["win_on"]] = win_on
    for name, psp, parent in ((b"COMMAND", 0x5100, 0x5100), (b"DOSX", 0x5200, 0x5100),
                              (b"KRNL286", 0x5300, 0x5200), (b"dosx", 0x5400, 0x5100), (b"PROG", 0x5500, 0x5100),
                              (b"DOSXTEST", 0x5600, 0x5100)):
        at = (psp - 1) << 4
        cpu.mem[at + 8:at + 16] = name.ljust(8, b"\0")
        struct.pack_into("<H", cpu.mem, (psp << 4) + 0x16, parent)

    def dos(c):
        assert c.get(AX, 16) >> 8 == 0x62, "INT 21h AH=%02X" % (c.get(AX, 16) >> 8)
        c.put(BX, 16, W30X_PSP[who])
    cpu.ints[0x21] = dos
    struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["w30x_real"], 0, 0x5000)
    cpu.stops[0x5000, 0] = "xms"
    kept = {BX: 0x5A11, CX: 0x2222, SI: 0x4444, DI: 0x5555, BP: 0x6666}
    for reg, value in kept.items():
        cpu.put(reg, 16, value)
    cpu.put(AX, 16, fn << 8 | 0x34)
    cpu.put(DX, 16, 0x3333)
    cpu.s[DS], cpu.s[ES] = 0x8888, 0x7777
    cpu.r[SP] = 0x1000
    cpu.push(0x5000, 16)
    cpu.push(0x100, 16)
    cpu.ip = symbols["w30x_entry"]
    reached, held, locked = [], set(), set()
    while True:
        try:
            cpu.run()
        except Stop as stop:
            if stop.why == "returned":
                break
            if stop.why != "xms":
                raise
            f, dx = cpu.get(AX, 16) >> 8, cpu.get(DX, 16)
            reached.append(f)
            ok = f not in refuse
            if f == 0x08:
                cpu.put(AX, 16, size if ok else 0)
                cpu.put(DX, 16, size + 100 if ok else 0)
                cpu.put(BX, 16, (cpu.get(BX, 16) & 0xFF00) | (0 if ok else 0xA0))
            elif f == 0x09:
                if ok:
                    held.add(0x41)
                    cpu.put(DX, 16, 0x41)
                cpu.put(AX, 16, int(ok))
            elif f == 0x0C:
                assert dx in held
                if ok:
                    locked.add(dx)
                    cpu.put(BX, 16, start & 0xFFFF)
                    cpu.put(DX, 16, start >> 16)
                cpu.put(AX, 16, int(ok))
            elif f == 0x0D:
                locked.remove(dx)
                cpu.put(AX, 16, 1)
            elif f == 0x0A:
                assert dx not in locked
                held.remove(dx)
                cpu.put(AX, 16, 1)
            cpu.ip = cpu.pop(16)
            cpu.s[CS] = cpu.pop(16)
    regs = {r: cpu.get(r, 16) for r in (AX, BX, CX, DX, SI, DI, BP)}
    same = all(regs[r] == v for r, v in kept.items() if r != BX) and regs[BX] >> 8 == 0x5A \
        and (cpu.s[DS], cpu.s[ES]) == (0x8888, 0x7777)
    return (regs[AX], regs[DX], regs[BX] & 0xFF), same, reached, len(held) + len(locked)


def win30x_failures(code, symbols):
    """Windows 3.0's DOS extender is told of the free memory below 16 MB only (rdcuw30x.inc)."""
    got, cpu = w30x_hook(code, symbols, 0x4310)
    real = struct.unpack_from("<HH", cpu.mem, PTR_BASE + symbols["w30x_real"])
    yield None if (got[5], got[1] & 0xFFFF, real) == (PTR_SHELL, symbols["w30x_entry"], (0x10, 0x6000)) \
        else "w30x entry not handed out: ES:BX %04X:%04X, real %04X:%04X" % (got[5], got[1] & 0xFFFF, real[1], real[0])
    yield None if got[:1] + got[2:5] + got[6:] == (0x4310, 0x2222, 0x3333, 0x5555, 0x8888) else "w30x 4310h registers"
    for label, ax, win_on in (("enhanced mode", 0x4310, 1), ("4300h", 0x4300, 0)):
        got, _ = w30x_hook(code, symbols, ax, win_on)
        yield None if (got[5], got[1] & 0xFFFF) == (0x6000, 0x10) else "w30x entry replaced for " + label
    at = symbols["w30x_entry"]
    yield None if code[at] == 0xEB and code[at + 2:at + 5] == b"\x90\x90\x90" else "w30x entry is not hookable"
    for label, who, extra, expected in (
            ("limit", "DOSX.EXE itself", {}, (15296, 15296, 0)),
            ("limit for a child", "a program DOSX started", {}, (15296, 15296, 0)),
            ("limit in lower case", "dosx in lower case", {}, (15296, 15296, 0)),
            ("part of a KB", "DOSX.EXE itself", {"start": 1088 * 1024 + 512}, (15295, 15295, 0)),
            ("below 16 MB", "DOSX.EXE itself", {"size": 4000}, (4000, 4000, 0)),
            ("all above", "DOSX.EXE itself", {"start": 16384 * 1024}, (0, 0, 0xA0)),
            ("others", "another program", {}, (60000, 60100, 0)),
            ("longer name", "a longer name", {}, (60000, 60100, 0)),
            ("kept entry in enhanced mode", "DOSX.EXE itself", {"win_on": 1}, (60000, 60100, 0)),
            ("no free memory", "DOSX.EXE itself", {"refuse": (0x08,)}, (0, 0, 0xA0)),
            ("no handle", "DOSX.EXE itself", {"refuse": (0x09,)}, (60000, 60100, 0)),
            ("no lock", "DOSX.EXE itself", {"refuse": (0x0C,)}, (60000, 60100, 0))):
        result, same, reached, left = w30x_call(code, symbols, who, **extra)
        yield None if result == expected and same and not left else \
            "w30x %s: AX DX BL %r, registers kept %s, %d left" % (label, result, same, left)
        if label == "others":
            yield None if reached == [0x08] else "w30x others asked more of the XMS driver: %r" % reached
    result, same, reached, left = w30x_call(code, symbols, "DOSX.EXE itself", fn=0x09)
    yield None if reached == [0x09] and same else "w30x another function not passed through: %r" % reached


W30X_ALTERED = (
    ("hook gone", "rdcures.inc", "        cmp ax, 4310h                   ; the XMS entry asked for (rdcuw30x.inc)\n        je w30x_xms\n", "",
     "w30x entry not handed out"),
    ("enhanced mode replaced", "rdcuw30x.inc", "        jne .down\n", "", "w30x entry replaced for enhanced mode"),
    ("cached entry", "rdcuw30x.inc", ".go:    cmp byte [cs:win_on], 0         ; an entry kept from before Windows\n        jne .real\n", ".go:\n",
     "w30x kept entry"),
    ("prefix taken", "rdcuw30x.inc", "        cmp byte [es:12], 0             ; the name's end\n        je .x\n",
     "        jmp .x\n", "w30x longer name"),
    ("total cut on failure", "rdcuw30x.inc", "        mov dx, di\n.out:", "        mov dx, si\n.out:",
     "w30x no handle"),
    ("any process", "rdcuw30x.inc", "call w30x_isdosx\n        jne .real\n", "", "w30x others"),
    ("parents not asked", "rdcuw30x.inc", "        loop .l\n", "", "w30x limit for a child"),
    ("part of a KB counted", "rdcuw30x.inc", "        dec ax                          ; a part of a KB at the start does not count\n", "",
     "w30x part of a KB"),
    ("no error code", "rdcuw30x.inc", "        mov bl, 0A0h                    ; all the free memory is above 16 MB\n", "",
     "w30x all above"),
)


def wcb_failures(code, symbols):
    helper_bytes = symbols["wcbh_end"] - symbols["wcbh_start"]
    worst_end = symbols["resident_end"] + 15 + 144 * 16 + ((helper_bytes + 15) & ~15)
    assert worst_end <= symbols["wcb_low_end"] < symbols["wcb_hpend"] < symbols["wcb_place"]
    yield from wcb_answer_failures(code, symbols)
    yield from wcb_init_failures(code, symbols)
    yield from wcb_place_failures(code, symbols)
    yield from wcb_link_failures(code, symbols)
    yield from vm_cleared_failures(code, symbols)
    yield from wcb_chk_failures(code, symbols)


WCB_ALTERED = (
    ("rdcuwin.inc", "cleared vector refused", "        jz .bare\n", "", "vector cleared"),
    ("rdcuwcb.inc", "monitor loaded first not marked", "        mov byte [cs:vm_mon], 2\n", "", "driver loaded second, switch 1 handler CF peer 4200"),
    ("rdcuwcb.inc", "a far IRET marked", "        jae .other\n", "", "driver loaded second, switch 1 handler CF peer 2000"),
    ("rdcuwin.inc", "refused hand-over seen serving", ".monitor:\n", ".monitor:\n        mov byte [cs:vm_mon], 2\n",
     "vector cleared after a refused question"),
    ("rdcuwcb.inc", "any handler marked", "        jne .other\n", "", "driver loaded second, switch 1 handler 80"),
    ("rdcuwin.inc", "pending hand-over entered", "        jne .none                       ; a hand-over never seen serving stays pending\n",
     "", "vector cleared, hand-over pending"),
    ("rdcuwin.inc", "said in real mode", "        jz .x                           ; real mode again", "        nop                             ; real mode again",
     "aside message in real mode"),
    ("rdcuwin.inc", "said under Windows", "        cmp byte [cs:ho_on], 0\n        jne .done\n        pushad\n",
     "        pushad\n", "aside message while Windows"),
    ("rdcuwin.inc", "said in a graphics mode", "        cmp al, 7\n        jne .x\n", "        nop\n", "aside message in mode"),
    ("rdcuwcb.inc", "no link to a sound driver loaded first", "        mov [WCB_BROFF+6], es\n", "",
     "sound driver loaded first not linked"),
    ("rdcuwin.inc", "any server entered", "        mov byte [cs:vm_mon], 0         ; the monitor never ran: this server is another\n        mov byte [cs:gate_vcpi], 0\n",
     "", "another server entered"),
    ("rdcures.inc", "no hand-over", "        je vm_adopt\n", "        je .w\n", "D404h not taken"),
    ("rdcuwin.inc", "descriptors not copied", "        rep movsb\n        pop es\n        pop ds\n",
     "        pop es\n        pop ds\n", "D404h not taken"),
    ("rdcuwin.inc", "gate not set up", "        mov byte [cs:gate_vcpi], 1\n", "", "D404h not taken"),
    ("rdcuwin.inc", "question without BX", "        mov bx, 5733h                   ; WINAUDIO's V86 monitor answers",
     "        nop                             ; WINAUDIO's V86 monitor answers", "gate in V86 mode after"),
    ("rdcuwin.inc", "vector not followed", "        mov [cs:gate_vcpi_vec], eax     ; the monitor moves INT 67h itself\n", "",
     "gate after the monitor moved INT 67h"),
    ("rdcuwin.inc", "answered when another answers", "        cmp byte [cs:wcb_st], 1\n        jne .down\n", "",
     "D404h not passed down"),
    ("rdcures.inc", "answer on every AL", "        cmp ax, 0D400h                  ; the sound bridge's lookup (rdcuwcb.inc)\n",
     "        cmp ah, 0D4h\n", "D4h AL 01h not passed down"),
    ("rdcuwcb.inc", "answer in any state", "        cmp byte [cs:wcb_st], 1\n        jne .down\n", "",
     "bridge answer given in state"),
    ("rdcuwcb.inc", "the System VM answered", "        cmp bx, 1                       ; the System VM\n",
     "        cmp bx, 7\n", "bridge answer given to Windows' own machine"),
    ("rdcuwcb.inc", "DOS boxes not answered", "        cmp bx, 1                       ; the System VM\n",
     "        cmp bx, bx\n", "bridge answer not given to a DOS box"),
    ("rdcuwcb.inc", "standard mode answered", "        je .audio\n        push ax\n", "        je .say\n        push ax\n",
     "bridge answer given in standard mode"),
    ("rdcuwcb.inc", "WINAUDIO always taken for loaded",
     "        cmp al, 0FFh\n        jne .noaud\n        cmp bx, WCB_ANSWER_BX\n", "        cmp al, al\n",
     "bridge answer not given to Windows without WINAUDIO"),
    ("rdcuwcb.inc", "ES not kept", ".noaud: pop es\n", ".noaud: add sp, 2\n", "bridge answer given to Windows' own machine"),
    ("rdcures.inc", "the start of Windows not seen", "        mov byte [cs:wcb_win], 1        ; whom",
     "        nop                             ; whom", "Windows' mode after 1605h"),
    ("rdcures.inc", "the end of Windows not seen", ".end:   push dx\n        mov byte [cs:wcb_win], 0\n", ".end:   push dx\n",
     "Windows' mode after 1606h"),
    ("rdcuwcb.inc", "a foreign D500h answer taken", "        cmp bx, WCB_ANSWER_BX\n.noaud:", ".noaud:",
     "bridge answer not given where another program answers D500h"),
    ("rdcuwcb.inc", "CX changed", "        xor di, di\n        iret\n", "        xor di, di\n        xor cx, cx\n        iret\n",
     "bridge answer to D400h"),
    ("rdcuwcb.inc", "clash ignored", "        mov byte [cs:wcb_st], 3         ; logged by the image at its first pass\n        jmp .ask\n",
     "", "bridge clash at INIT"),
    ("rdcuwcb.inc", "page frame ignored", "        mov edx, [cs:aud_ems]\n        test edx, edx\n        jz .have\n",
     "        jmp .have\n",
     "bridge block in the EMS page frame not given back"),
    ("rdcuwcb.inc", "frame upper bound", "        add edx, 10000h\n", "        add edx, 100000h\n",
     "bridge block beside the page frame"),
    ("rdcuwcb.inc", "resident end not on a paragraph", "        and bx, 0FFF0h\n", "",
     "bridge block after the resident end"),
    ("rdcuwcb.inc", "shell range kept", "        mov [cs:api_shell_hi], eax\n",
     "", "bridge block in the EMS page frame not given back"),
    ("rdcuwcb.inc", "bridge magic", "        mov dword [es:WCB_BROFF], WCB_WBRG\n", "", "bridge block bytes against winapi.h"),
    ("rdcuwcb.inc", "driver segment", ".nousb: mov [es:34], cs\n", ".nousb:\n", "bridge block bytes against winapi.h"),
    ("rdcuwcb.inc", "OPT_USB under /WIN", "        jnz .nousb\n", "", "bridge block with /WIN"),
    ("rdcuwcb.inc", "fill gate", "        cmp byte [cs:wcb_fill], 0\n        je near .ret\n", "", "bridge block written without INIT's fill"),
    ("rdcuwcb.inc", "block filled after the clash", ".block: test byte [cs:wcb_fill], 2\n        jz .copy\n", ".block:\n",
     "bridge block written after the clash"),
    ("rdcuwcb.inc", "answer before the fill", "        mov byte [cs:wcb_fill], 2       ; answering (wcb_st 1) only once wcb_place has filled it\n",
     "        mov byte [cs:wcb_fill], 2\n        mov byte [cs:wcb_st], 1\n",
     "bridge probe reachable before the helpers are copied"),
    ("rdcuwcb.inc", "helpers given at wcb_init", "        mov [cs:wcb_hpend], bx\n",
     "        mov [cs:wcb_hpend], bx\n        mov [cs:wcb_hchk+2], bx\n",
     "bridge probe reachable before the helpers are copied"),
    ("rdcuwcb.inc", "answer not given after the copy", "        jz .done\n        mov byte [cs:wcb_st], 1\n", "        jz .done\n",
     "bridge answer and helpers not given after the copy"),
    ("rdcuwcb.inc", "helpers not copied", "        rep movsb\n", "", "sound helpers not copied"),
    ("rdcuwcb.inc", "EMS manager name", "        cmp dword [es:0Ah], 'EMMX'\n        jne .r\n        cmp dword [es:0Eh], 'XXX0'\n"
     "        jne .r\n", "", "no EMS manager"),
    ("rdcuwcb.inc", "page frame answer", "        test ah, ah\n        jnz .r\n", "", "EMS manager without a page frame"),
    ("rdcuwcb.inc", "probe inside the interface", "        cmp byte [cs:api_busy], 0\n        jne .r\n", "",
     "bridge probe, the shell's interface entered"),
    ("rdcuwcb.inc", "foreign offset", "        test di, di\n        jz .k\n", "        jmp .k\n", "bridge probe, another offset in front"),
    ("rdcuwcb.inc", "probe every tick", "        cmp eax, 18\n        jb .x\n", "", "bridge probe, less than a second"),
    ("rdcuwcb.inc", "probe under Windows", "        cmp byte [fs:ho_on], 0\n        jne .r\n", "",
     "bridge probe, Windows has the hardware"),
)


def assemble_altered_file(args, work, name, source):
    work.mkdir(parents=True, exist_ok=True)
    (work / name).write_text(source, encoding="ascii", newline="\r\n")
    binary = work / "RDCUDOS.SYS"
    symbols = work / "shell.map"
    dos = REPO / "src" / "dos"
    subprocess.run([args.nasm, "-f", "bin", "-DRDCU_API_V09=1",
                    "-I" + str(work) + "/", "-I" + str(dos) + "/", "-I" + str(REPO / "src" / "include") + "/",
                    "-I" + str(args.obj) + "/", "-DRDCU_CONTRACT=" + args.contract,
                    f"-DRDHO_CORE_SETTING_COUNT={args.settings_count}",
                    "--before", "[map symbols %s]" % symbols, "-o", str(binary),
                    str(dos / "rdcudos.asm")], check=True)
    offsets = {name: int(value, 16) for value, name in re.findall(
        r"^\s*[0-9A-Fa-f]+\s+([0-9A-Fa-f]+)[ \t]+(\w+)$",
        symbols.read_text(encoding="ascii"), re.M)}
    return binary.read_bytes(), offsets


def closed_gate_reader_cases(code, symbols, version):
    # Record 0049 sections 4 and 5.2. BIOS capture is independent of the USB gate.
    # Only an accepted enhanced-mode hand-over (outside its own calls) and an APM stop
    # refuse an acquire, and only in the pointer interface's profile.
    refused = ("ho_on", "stop_run") if version >= 11 else ()
    for gate, value, own in (("core_ok", 0, 0), ("v86_st", 2, 0), ("ho_owed", 1, 0),
                             ("rst_on", 2, 0), ("ho_on", 1, 0), ("stop_run", 1, 0),
                             ("ho_on", 1, 1)):
        cpu = fixture_cpu(code)
        cpu.mem[PTR_BASE + symbols["mx_id"]] = 0xC0
        cpu.mem[PTR_BASE + symbols["core_ok"]] = 1
        cpu.mem[PTR_BASE + symbols[gate]] = value
        cpu.mem[PTR_BASE + symbols["ho_pass"]] = own
        if gate in refused and not own:
            cpu.mem[0x51000:0x51009] = bytes.fromhex("55 89 E5 83 66 06 FE 5D CF")
            struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["old15"], 0, 0x5100)
            flags = PTR_BASE + symbols["mq_flags"]
            label = "0.%d %s" % (version, gate)
            ax = shell_interrupt(cpu, symbols, 0x2F, "rdcu_int2f", 0xC003, 12)
            win_owned = struct.unpack_from("<H", cpu.mem, flags)[0] & 0x2000
            yield None if (ax, bool(win_owned), cpu.mem[PTR_BASE + symbols["ps2_state"]]) == (
                1, False, 0) else label + " acquire during a hand-over or an APM stop not refused"
            # A release is never refused by the gate: acquire first, then close it.
            cpu.mem[PTR_BASE + symbols[gate]] = 0
            ax = shell_interrupt(cpu, symbols, 0x2F, "rdcu_int2f", 0xC003, 12)
            cpu.mem[PTR_BASE + symbols[gate]] = value
            ax2 = shell_interrupt(cpu, symbols, 0x2F, "rdcu_int2f", 0xC003)
            win_owned = struct.unpack_from("<H", cpu.mem, flags)[0] & 0x2000
            yield None if (ax, ax2, bool(win_owned)) == (0, 0, False) else label + " release refused through the gate"
            continue
        # Successful BIOS pointing-device calls return with carry clear.
        cpu.mem[0x51000:0x51009] = bytes.fromhex("55 89 E5 83 66 06 FE 5D CF")
        struct.pack_into("<HH", cpu.mem, PTR_BASE + symbols["old15"], 0, 0x5100)
        flags = PTR_BASE + symbols["mq_flags"]
        capture = PTR_BASE + symbols["ps2_state"]
        label = "0.%d %s%s" % (version, gate, " in the hand-over's own call" if own else "")
        ax = shell_interrupt(cpu, symbols, 0x2F, "rdcu_int2f", 0xC003, 12)
        win_owned = struct.unpack_from("<H", cpu.mem, flags)[0] & 0x2000
        route = cpu.mem[PTR_BASE + symbols["ptr_res"] + 108] if version >= 11 else None
        yield None if (ax, bool(win_owned), cpu.mem[capture], route) == (
            0, True, 1, 4 if version >= 11 else None) else label + " Windows acquire or BIOS capture failed"
        ax = shell_interrupt(cpu, symbols, 0x2F, "rdcu_int2f", 0xC003)
        win_owned = struct.unpack_from("<H", cpu.mem, flags)[0] & 0x2000
        route = cpu.mem[PTR_BASE + symbols["ptr_res"] + 108] if version >= 11 else None
        yield None if (ax, bool(win_owned), cpu.mem[capture], route) == (
            0, False, 0, 0 if version >= 11 else None) else label + " Windows release or BIOS restore failed"


def relay_cases(code, symbols):
    cpu = fixture_cpu(code)
    cpu.ptr_entries = tuple(symbols[name] for name in ("rdcu_int2f", "api_req", "api_ptr"))

    def addr(name):
        return PTR_BASE + symbols[name]

    ptr = addr("ptr_res")
    cpu.mem[addr("mx_id")] = 0xC0
    cpu.mem[addr("core_ok")] = 1
    struct.pack_into("<I", cpu.mem, addr("drv_lin"), PTR_BASE)
    near(cpu, symbols["api_bounds"])
    cpu.mem[addr("c2_on")] = 1          # INIT's, without /NOKBC and /NOHID
    cpu.mem[ptr + 108] = cpu.mem[ptr + PTR_AUX] = 1
    cpu.mem[ptr + 105] = 5

    def op(serial, number, status, output=None):
        ax, _, reply = pointer_call(
            cpu, 0x92, (2, 1, serial * 256 + number),
            b"DATA" if number == 2 else b"", output=output if status == 0 else None)
        if ax != status or struct.unpack_from("<H", reply, 2)[0] != status:
            return "serial %d op %d returned %d, expected %d" % (serial, number, ax, status)
        if struct.unpack_from("<I", reply, 20)[0] != (4 if output is not None else 0):
            return "serial %d op %d returned wrong retlen" % (serial, number)

    def state(route, serial, head, tail, token=1):
        actual = (cpu.mem[ptr + 108], int.from_bytes(cpu.mem[ptr + 109:ptr + 112], "little"),
                  cpu.mem[addr("c2_head")], cpu.mem[addr("c2_tail")],
                  int.from_bytes(cpu.mem[ptr + 71:ptr + 75], "little"), cpu.mem[ptr + PTR_AUX])
        expected = (route, serial, head, tail, token, 1)
        return None if actual == expected else "relay state %r expected %r" % (actual, expected)

    def interrupt(vector, handler, ax=0, bx=0, cx=0, dx=0):
        return shell_interrupt(cpu, symbols, vector, handler, ax, bx, cx, dx)

    ax, _, _ = pointer_call(cpu, args=(2, 1, 3))
    yield None if ax == 0 else "peer registration failed"
    yield state(2, 1, 0, 0)
    yield op(1, 2, 7)
    yield op(2, 4, 8)
    failure = op(1, 4, 0)
    yield failure
    if failure:
        return
    yield state(3, 1, 1, 0)
    yield op(1, 4, 0)
    yield op(1, 2, 0, b"\x0d\0\0\0")
    yield state(3, 1, 1, 1)

    # The peer consumes its synthetic flag at the predecessor and leaves
    # the BIOS untouched. A pending keyboard byte catches a DOS drain.
    cpu.mem[0x51000:0x51006] = bytes.fromhex("2E C6 06 10 00 00")
    cpu.mem[0x51006] = 0xCF
    cpu.mem[0x51010] = 1
    cpu.mem[addr("kq_head")] = 1
    struct.pack_into("<HH", cpu.mem, addr("old74"), 0, 0x5100)
    try:
        interrupt(0x74, "int74")
        yield None if cpu.mem[0x51010] == 0 else "peer synthetic IRQ did not chain"
        yield None if not cpu.io_accesses else "peer synthetic IRQ performed port I/O"
    except Unsupported:
        yield "combined INT 74h touched an I/O port"
    struct.pack_into("<H", cpu.mem, addr("kq"), 0xD309)
    cpu.s[CS] = PTR_SHELL
    try:
        near(cpu, symbols["kq_drain"])
        yield None if cpu.mem[addr("kq_tail")] == 1 else "combined mode did not drop stale D3h output"
    except Unsupported:
        yield "combined mode attempted stale D3h output"
    cpu.mem[addr("kq_head")] = cpu.mem[addr("kq_tail")] = 0

    yield op(1, 4, 8)
    struct.pack_into("<I", cpu.mem, 0x46C, 8)
    yield op(1, 2, 0)
    struct.pack_into("<I", cpu.mem, 0x46C, 9)
    yield state(3, 1, 1, 1)
    yield op(1, 3, 0)
    yield state(1, 0, 0, 0)
    yield op(1, 2, 8)
    yield op(1, 3, 0)
    yield op(1, 5, 0)
    yield op(1, 5, 0)
    yield op(2, 4, 0)
    yield op(1, 3, 8)
    yield op(1, 5, 8)
    yield state(3, 2, 1, 0)
    struct.pack_into("<I", cpu.mem, 0x46C, 18)
    yield op(2, 2, 8)
    yield state(1, 0, 0, 0)
    yield op(3, 4, 0)
    cpu.mem[addr("m33_on")] = 1
    yield None if interrupt(0x33, "int33") == 0 else "relay admitted DOS reset"

    def mode(bx):
        return interrupt(0x2F, "rdcu_int2f", 0xC003, bx)

    gates = (("rst_on", 2), ("v86_st", 2), ("ho_on", 1), ("stop_run", 1))
    struct.pack_into("<H", cpu.mem, addr("mq_wheelctl"), 0x1235)

    def stage(seq):
        report = struct.pack("<hhHHbBBBI", seq, -seq, 0, 0, seq, 1, 2, 0, seq)
        ax, _, _ = pointer_call(cpu, 0x92, (2, 1, 0), report)
        return report, ax

    for seq in (1, 2):
        _, ax = stage(seq)
        yield None if ax == 0 else "report before reader change was refused"
    cpu.mem[addr("mb_flags")] = 0xFF
    yield None if mode(12) == 0 else "Windows acquire failed"
    for label, bit in (("left", 0x10), ("right", 0x20), ("middle", 0x40),
                       ("back", 0x02), ("forward", 0x04)):
        yield None if not cpu.mem[addr("mb_flags")] & bit else "reader change retained " + label + " press"
    yield None if cpu.mem[addr("mb_flags")] == 0x88 else "reader change mailbox flags"
    yield state(4, 0, 0, 0)

    # Record 0049 section 3. Evict two held-only reports, then a fresh one.
    reports = {}
    yield None if cpu.mem[ptr + 197] == 2 else "reader change did not mark the queued prefix"
    for seq, prefix in ((3, 2), (4, 2), (5, 1), (6, 0), (7, 0)):
        reports[seq], ax = stage(seq)
        yield None if ax == 0 else "fresh report was refused"
        yield None if cpu.mem[ptr + 197] == prefix else "wrong held-only prefix after report %d" % seq
    tail = cpu.mem[ptr + 2]
    ring = [bytes(cpu.mem[ptr + 5 + 16 * slot:ptr + 21 + 16 * slot])
            for slot in ((tail + i) % 4 for i in range(4))]
    yield None if (cpu.mem[ptr + 3:ptr + 5] == b"\4\1" and
                   ring == [reports[seq] for seq in (4, 5, 6, 7)]) else "reader change overfill contents"
    yield op(3, 2, 7)
    yield op(4, 4, 5)
    yield op(3, 5, 0)
    for gate, value in gates:
        resident = bytes(cpu.mem[PTR_BASE:PTR_BASE + len(code)])
        cpu.mem[addr(gate)] = value
        yield None if mode(0) == 0 else "Windows release refused with " + gate
        yield state(1, 0, 0, 0)
        flags, wheel = struct.unpack_from("<HH", cpu.mem, addr("mq_flags"))
        yield None if not flags & 0x2000 and wheel == 0x1235 else "closed-gate release lost saved state"
        cpu.mem[PTR_BASE:PTR_BASE + len(code)] = resident
    mode(0)
    yield state(1, 0, 0, 0)
    yield op(4, 4, 0)

    # The BIOS chain itself advances the last tick while polling is gated.
    cpu.mem[0x51000:0x51006] = bytes.fromhex("31 C0 8E D8 FF 06")
    cpu.mem[0x51006:0x5100A] = bytes.fromhex("6C 04 1F CF")
    cpu.mem[0x50FFF] = 0x1E
    struct.pack_into("<HH", cpu.mem, addr("old08"), 15, 0x50FF)
    struct.pack_into("<I", cpu.mem, 0x46C, 53)
    cpu.mem[addr("core_ok")] = 0
    cpu.mem[ptr + 106] = 3
    cpu.mem[addr("mb_btn")] = 7
    interrupt(8, "int08")
    yield state(1, 0, 0, 0, token=0)
    yield None if cpu.mem[addr("mb_btn")] == 5 else "timer did not publish surviving held state"

    cpu.mem[addr("core_ok")] = 1
    cpu.mem[addr("mb_btn")] = 5
    yield None if interrupt(0x33, "int33") == 0xFFFF else "eligible DOS reset refused"
    yield None if cpu.mem[addr("m33_btn"):addr("m33_btn") + 2] == b"\5\5" else "reset lost held seed"
    # Record 0006, M6, and record 0049, sections 3 and 5.2: a reader admitted before the Windows
    # mouse driver's mode is admitted after it, with what was unread dropped and no reset asked.
    interrupt(0x33, "int33", 7, cx=0, dx=319)
    interrupt(0x33, "int33", 8, cx=10, dx=150)
    interrupt(0x33, "int33", 4, cx=127, dx=42)
    interrupt(0x33, "int33", 1)
    cpu.mem[addr("mb_btn")] = 0
    yield None if mode(12) == 0 else "could not take the DOS reader"
    yield None if not struct.unpack_from("<H", cpu.mem, addr("mq_flags"))[0] & 0x1000 or \
        struct.unpack_from("<H", cpu.mem, addr("mq_flags"))[0] & 0x2000 else "mode start left the DOS reader alone"
    struct.pack_into("<hh", cpu.mem, addr("mb_dx"), 40, 30)     # unread as Windows ends
    cpu.mem[addr("mb_flags")] |= 0x10                           # and a latched press
    cpu.mem[addr("mb_btn")] = 1                                 # a button held
    yield None if mode(0) == 0 else "could not give the DOS reader back"
    flags = struct.unpack_from("<H", cpu.mem, addr("mq_flags"))[0]
    yield None if flags & 0x1000 else "admitted reader fenced after the Windows mouse driver's mode"
    interrupt(0x33, "int33", 0x0B)
    yield None if (cpu.get(CX, 16), cpu.get(DX, 16)) == (0, 0) else "motion from the Windows session reached DOS"
    interrupt(0x33, "int33", 3)
    yield None if (cpu.get(BX, 16) & 7, cpu.get(CX, 16), cpu.get(DX, 16)) == (1, 127, 42) else \
        "position or held button lost over the mode"
    interrupt(0x33, "int33", 5, bx=0)
    yield None if cpu.get(BX, 16) == 0 else "a button held as Windows ended clicked in DOS"
    cpu.mem[addr("mb_btn")] = 0
    cpu.mem[addr("mb_seq")] = (cpu.mem[addr("mb_seq")] + 1) & 0xFF
    interrupt(0x33, "int33", 3)
    yield None if cpu.get(BX, 16) & 7 == 0 else "a button stayed down in DOS"
    # A reader that was not admitted before the mode is not admitted by its end.
    struct.pack_into("<H", cpu.mem, addr("mq_flags"),
                     struct.unpack_from("<H", cpu.mem, addr("mq_flags"))[0] & ~0x1000)
    yield None if mode(12) == 0 and mode(0) == 0 else "could not run the mode with no DOS reader"
    yield None if not struct.unpack_from("<H", cpu.mem, addr("mq_flags"))[0] & 0x1000 else \
        "the mode's end admitted a reader never reset"
    yield None if interrupt(0x33, "int33") == 0xFFFF else "DOS reset after fence refused"
    defaults = (("m33_x", 320), ("m33_y", 100), ("m33_show", 0xFFFF),
                ("m33_xmin", 0), ("m33_xmax", 639), ("m33_ymin", 0), ("m33_ymax", 199))
    for name, expected in defaults:
        got = struct.unpack_from("<H", cpu.mem, addr(name))[0]
        yield None if got == expected else "DOS reset after fence left %s at %d" % (name, got)
    interrupt(0x33, "int33", 5)
    yield None if cpu.get(BX, 16) == 0 else "reset seed generated a new press"
    cpu.mem[addr("m33_wheel")] = 4
    interrupt(0x33, "int33")
    interrupt(0x33, "int33", 0x11)
    interrupt(0x33, "int33", 3)
    yield None if cpu.get(BX, 16) >> 8 == 4 else "reset or wheel enable lost unread wheel"
    cpu.mem[addr("m33_btn")] = 5
    ax, _, reply = pointer_call(cpu)
    token = struct.unpack_from("<I", reply, 12)[0]
    yield None if (ax, token) == (0, 2) else "combined software registration"
    struct.pack_into("<HH", cpu.mem, 0x33 * 4, 6, 0x5100)
    pointer_call(cpu, 0x92, (2, token, 1), b"")
    yield state(1, 0, 0, 0, token=2)
    yield None if cpu.mem[addr("m33_btn")] == 0 else "later INT 33h hook did not retire DOS state"
    yield None if interrupt(0x33, "int33", 3) == 0 and cpu.get(BX, 16) == 0 else "read before fresh reset"

    # Refused enhanced-mode broadcast from a predecessor.
    interrupt(0x2F, "rdcu_int2f", 0xC003, 12)
    saved_flags = cpu.mem[addr("mx_kflags"):addr("mx_kwheel") + 2]
    cpu.mem[0x51020:0x51024] = bytes.fromhex("B9 01 00 CF")
    struct.pack_into("<HH", cpu.mem, addr("old2f"), 0x20, 0x5100)
    interrupt(0x2F, "rdcu_int2f", 0x1605)
    yield state(4, 0, 0, 0, token=0)
    yield None if cpu.mem[addr("mx_kflags"):addr("mx_kwheel") + 2] == saved_flags else "refusal lost saved Windows state"
    ax, _, reply = pointer_call(cpu)
    yield None if ax == 0 else "refused hand-over left the gate closed"

    # Run the real APM stop prologue up to the first wait. The hardware
    # stop/start itself is covered by the guest runner.
    cpu.s[CS] = PTR_SHELL
    cpu.stops[PTR_SHELL, symbols["rdcu_tick_start"]] = "returned"
    near(cpu, symbols["apm_stop_body"])
    yield state(4, 0, 0, 0, token=0)
    ax, _, _ = pointer_call(cpu)
    yield None if ax == 7 else "APM stop left pointer admission open"
    yield None if cpu.mem[addr("mx_kflags"):addr("mx_kwheel") + 2] == saved_flags else "APM stop lost saved Windows state"
    cpu.mem[addr("stop_run")] = 0
    ax, _, _ = pointer_call(cpu)
    yield None if ax == 0 else "APM gate reopening did not allow fresh registration"

    # Use the actual 1605h/1606h shell transitions with a successful
    # stand-in for the image stop/start and no controllers or disks.
    cpu.mem[0x51020:0x51023] = bytes.fromhex("31 C9 CF")
    cpu.mem[addr("apm_run")] = 0xC3
    cpu.mem[addr("e9_str")] = 0xC3
    cpu.mem[addr("polls_on")] = 1
    interrupt(0x2F, "rdcu_int2f", 0x1605)
    yield state(4, 0, 0, 0, token=0)
    ax, _, _ = pointer_call(cpu)
    yield None if ax == 7 else "accepted 1605h left publication open"
    yield None if cpu.mem[addr("mx_kflags"):addr("mx_kwheel") + 2] == saved_flags else "accepted 1605h lost saved Windows state"
    timed = cpu.mem[addr("rdcu_timed"):addr("rdcu_timed") + 4]
    cpu.mem[addr("rdcu_timed"):addr("rdcu_timed") + 4] = bytes.fromhex("66 31 C0 C3")   # no notice to print
    interrupt(0x2F, "rdcu_int2f", 0x1606)
    cpu.mem[addr("rdcu_timed"):addr("rdcu_timed") + 4] = timed
    ax, _, reply = pointer_call(cpu)
    yield None if ax == 0 else "1606h did not reopen pointer admission"

    # A handler below the driver's, called by the real-mode 1606h, asks while an offer and a
    # left entry still stand: nothing of Windows is to be called from there.
    cpu.mem[addr("win_on")] = 1
    cpu.mem[addr("ho_gone")] = 0
    struct.pack_into("<I", cpu.mem, addr("ho_active"), 1)
    entry = addr("ho_block") + 88 + 8          # RDHO_BLOCK.result + RDHO_RESULT.v86_entry
    struct.pack_into("<HH", cpu.mem, entry, 0x20, 0x5100)
    # push ax, ds; mov al, [shell:ho_gone]; mov [cs:0100h], al; pop ds, ax; xor cx, cx; iret
    cpu.mem[0x51020:0x51033] = (bytes.fromhex("50 1E B8") + PTR_SHELL.to_bytes(2, "little") + bytes.fromhex("8E D8 A0") +
                                symbols["ho_gone"].to_bytes(2, "little") + bytes.fromhex("2E A2 00 01 1F 58 31 C9 CF"))
    cpu.mem[0x51100] = 0xEE
    cpu.mem[addr("rdcu_timed"):addr("rdcu_timed") + 4] = bytes.fromhex("66 31 C0 C3")
    interrupt(0x2F, "rdcu_int2f", 0x1606)
    cpu.mem[addr("rdcu_timed"):addr("rdcu_timed") + 4] = timed
    yield None if cpu.mem[0x51100] == 1 else "the chain below 1606h still sees a driver in Windows"

    token = struct.unpack_from("<I", reply, 12)[0]
    for serial, operation, status in ((0xFFFFFF, 4, 5), (0xFFFFFF, 2, 7)):
        ax, _, _ = pointer_call(cpu, 0x92, (2, token, serial * 256 + operation),
                                b"DATA" if operation == 2 else b"")
        yield None if ax == status else "wrong Windows status at maximum serial"
    interrupt(0x2F, "rdcu_int2f", 0xC003)
    resident = bytes(cpu.mem[PTR_BASE:PTR_BASE + len(code)])
    ax, _, _ = pointer_call(cpu, 0x92, (2, token, 0x204), b"")
    yield None if ax == 8 else "fresh token accepted serial 2"
    cpu.mem[PTR_BASE:PTR_BASE + len(code)] = resident
    for operation in (4, 3):
        ax, _, _ = pointer_call(cpu, 0x92, (2, token, 0x100 + operation), b"")
        yield None if ax == 0 else "serial 1 op %d failed with AX=%d" % (operation, ax)
    # Skip the intervening starts and closes, keeping both watermarks in sync.
    cpu.mem[ptr + 112:ptr + 118] = b"\xfe\xff\xff" * 2
    for serial, operation, status in ((0xFFFFFF, 4, 0), (0xFFFFFF, 3, 0), (1, 4, 8)):
        ax, _, _ = pointer_call(cpu, 0x92, (2, token, serial * 256 + operation), b"")
        yield None if ax == status else "serial range or wrap check failed"
    interrupt(0x2F, "rdcu_int2f", 0xC003, 12)

    # RELEASE and ACK belong to INIT. Poke their route at the same boundary
    # as the committed AUX byte and check pointer admission precedence.
    near_entry = symbols["ptr_windows_reader_owned"]
    cpu.s[CS] = PTR_SHELL
    near(cpu, near_entry)
    yield None if cpu.flags_word() & 0x40 else "INIT RELEASE busy check missed Windows owner"
    cpu.mem[ptr + 108] = 5
    ax, _, _ = pointer_call(cpu, 0x92, (2, 99, 0x402), b"DATA")
    yield None if ax == 2 else "Released route did not precede stale-token check"
    cpu.mem[addr("ho_on")] = 1
    ax, _, _ = pointer_call(cpu, 0x92, (2, 99, 0x402), b"DATA")
    yield None if ax == 7 else "closed gate did not precede Released route"

    cpu.mem[addr("ho_on")] = 0
    cpu.mem[ptr + 108] = cpu.mem[ptr + PTR_AUX] = 0
    # Return to DOS, then acquire the standalone Windows path through the
    # real BIOS capture setup. The fake BIOS returns success for C2h.
    cpu.mem[0x51030:0x5103A] = bytes.fromhex("55 89 E5 83 66 06 FE 5D CF 90")
    struct.pack_into("<HH", cpu.mem, addr("old15"), 0x30, 0x5100)
    interrupt(0x2F, "rdcu_int2f", 0xC003)
    token = struct.unpack_from("<I", cpu.mem, ptr + 71)[0]
    ax, _, _ = pointer_call(cpu, 0x91, (2, token, 0), b"")
    yield None if ax == 0 else "standalone withdrawal failed"
    ax, _, _ = pointer_call(cpu)
    yield None if ax == 0 else "standalone registration failed"
    interrupt(0x2F, "rdcu_int2f", 0xC003, 12)
    yield None if cpu.mem[addr("ps2_state")] == 1 and cpu.mem[ptr + 70] == 0 else "capture did not retire duplicate registration"
    ax, _, _ = pointer_call(cpu)
    yield None if ax == 8 else "capture admitted a possibly duplicate registration"
    ax, _, _ = pointer_call(cpu, args=(2, 1, 4))
    yield None if ax == 0 else "capture denied a disjoint registration"

    # A serving BIOS capture publishes via its actual four-word far entry.
    cpu.mem[ptr + 105:ptr + 108] = b"\1\2\0"
    cpu.mem[addr("mb_btn")] = 3
    cpu.mem[addr("mb_flags")] = 1
    struct.pack_into("<HH", cpu.mem, addr("mb_absx"), 100, 65500)
    cpu.s[CS], cpu.ip = PTR_SHELL, symbols["ps2_cb"]
    cpu.put(SP, 16, 0x1000)
    for word in (0x3D, 255, 255, 0, 0x5000, 0x100):
        cpu.push(word, 16)
    run(cpu)
    yield None if cpu.mem[addr("mb_btn")] == 7 else "BIOS writer lost USB or winhid held state"
    yield None if cpu.mem[addr("mb_flags")] == 0x41 else "BIOS writer latched an overlapping press"
    yield None if struct.unpack_from("<HH", cpu.mem, addr("mb_absx")) == (36, 65535) else "BIOS motion did not adjust pending absolute position"


def windows_pointer_cases(code, symbols):
    """Record 0010, section 8.3: INT 33h in a DOS session while Windows has the controllers. The
    mailbox is written here as the VxD writes it (src/win386/rdcuvmou.c, rdcu_mouse_mail)."""
    cpu = fixture_cpu(code)

    def addr(name):
        return PTR_BASE + symbols[name]

    def call(ax, **regs):
        return shell_interrupt(cpu, symbols, 0x33, "int33", ax, **regs)

    def words(*names):
        return tuple(struct.unpack_from("<h", cpu.mem, addr(name))[0] for name in names)

    def mail(dx=0, dy=0, wheel=0, buttons=0, flags=0, place=(0, 0)):
        struct.pack_into("<hhbB", cpu.mem, addr("mb_dx"), dx, dy, wheel, buttons)
        cpu.mem[addr("mb_flags")] |= flags
        struct.pack_into("<HH", cpu.mem, addr("mb_absx"), *place)

    phase = addr("ho_result") + 4       # RDHO_RESULT.phase
    cpu.mem[addr("m33_on")] = cpu.mem[addr("ho_on")] = 1
    cpu.mem[addr("ho_active")] = 7
    for number, name in ((0, "pending"), (1, "declined"), (2, "prepared"), (4, "ended")):
        cpu.mem[phase] = number
        yield None if call(0) == 0 else "INT 33h reset answered under Windows with the offer " + name
    cpu.mem[phase] = 3
    yield None if call(0) == 0xFFFF else "INT 33h reset refused while the driver runs in Windows"
    yield None if call(0x11) == 0x574D else "wheel call refused while the driver runs in Windows"
    mail(40, 24)
    call(3)
    yield None if (cpu.get(BX, 16), cpu.get(CX, 16), cpu.get(DX, 16)) == (0, 360, 124) else "motion in Windows not read"
    yield None if words("mb_dx", "mb_dy") == (0, 0) else "motion in Windows read twice"
    mail(buttons=1, flags=0x10)
    call(3)
    yield None if cpu.get(BX, 16) == 1 else "button in Windows not read"
    call(5)
    yield None if cpu.get(BX, 16) == 1 and cpu.mem[addr("mb_flags")] == 0 else "press in Windows not counted once"
    mail(wheel=-1)
    call(3)
    yield None if cpu.get(BX, 16) == 0xFF00 else "wheel in Windows not read"
    mail(flags=1, place=(0x8000, 0x8000))
    call(3)
    yield None if (cpu.get(CX, 16), cpu.get(DX, 16)) == (320, 100) else "tablet in Windows not read"
    for gate, value in (("rst_on", 2), ("stop_run", 1)):
        cpu.mem[addr(gate)] = value
        yield None if call(3) == 0 and cpu.get(CX, 16) == 0 else "INT 33h answered in Windows with " + gate
        cpu.mem[addr(gate)] = 0
    cpu.mem[addr("ho_active")] = 0
    yield None if call(0) == 0 else "INT 33h reset answered under Windows with the offer revoked"
    cpu.mem[addr("ho_active")] = 7
    cpu.mem[phase] = 4
    mail(5, 5)
    call(3)
    yield None if cpu.get(CX, 16) == 0 and words("mb_dx") == (5,) else "INT 33h answered after the driver's end in Windows"

    # The VxD adds to the mailbox between two instructions of one read: nothing is lost.
    for step in range(1, 1000):
        cpu.mem[phase] = 3
        call(0)
        call(0x11)
        call(0x0B)
        mail(3)
        if call(5, steps=step) is None:
            break
        dx, _, wheel, _ = struct.unpack_from("<hhbB", cpu.mem, addr("mb_dx"))
        struct.pack_into("<h", cpu.mem, addr("mb_dx"), dx + 7)
        struct.pack_into("<b", cpu.mem, addr("mb_dz"), wheel - 1)
        cpu.mem[addr("mb_flags")] |= 0x10
        cpu.mem[addr("mb_seq")] = (cpu.mem[addr("mb_seq")] + 1) & 0xFF
        run(cpu)
        presses = cpu.get(BX, 16)
        call(5)
        presses += cpu.get(BX, 16)
        call(3)
        wheel = cpu.get(BX, 16) >> 8
        call(0x0B)
        got = presses, cpu.get(CX, 16), wheel
        if got != (1, 10, 0xFF):
            yield "a report added at step %d of a read gave press, motion, wheel %r" % (step, got)
            return
    yield None if 100 < step < 999 else "the read ended before a report could be added to it"

    # A button goes down between two instructions of one read and stays down: one press.
    for step in range(1, 1000):
        cpu.mem[phase] = 3
        cpu.mem[addr("mb_btn")] = 0
        call(0)
        if call(5, steps=step) is None:
            break
        cpu.mem[addr("mb_btn")] = 1
        cpu.mem[addr("mb_flags")] |= 0x10
        cpu.mem[addr("mb_seq")] = (cpu.mem[addr("mb_seq")] + 1) & 0xFF
        run(cpu)
        presses = cpu.get(BX, 16)
        for _ in range(2):
            call(5)
            presses += cpu.get(BX, 16)
        if presses != 1:
            yield "a button pressed at step %d of a read was counted %d times" % (step, presses)
            return
    cpu.mem[addr("mb_btn")] = 0

    # A report at every instruction of a read: the read ends all the same (question 1328).
    cpu.mem[phase] = 3
    call(0)
    call(5, steps=0)
    for _ in range(3000):
        if (cpu.s[CS], cpu.ip) == (0x5000, 0x100):
            break
        cpu.mem[addr("mb_seq")] = (cpu.mem[addr("mb_seq")] + 1) & 0xFF
        cpu.step()
    yield None if (cpu.s[CS], cpu.ip) == (0x5000, 0x100) else "a read under a report at every instruction did not end"


WINDOWS_POINTER_ALTERED = (
    ("handover fence kept", "        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING\n        jne .no\n.open:",
     "        jmp short .no\n.open:", "INT 33h reset refused while"),
    ("any phase taken", "        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING\n        jne .no\n.open:",
     ".open:", "INT 33h reset answered under Windows with the offer pending"),
    ("motion read then cleared", "        xor ax, ax\n        xchg ax, [cs:mb_dx]\n",
     "        mov ax, [cs:mb_dx]\n        mov word [cs:mb_dx], 0\n", "a report added at step"),
    ("wheel read then cleared", "        mov dl, 0\n        xchg dl, [cs:mb_dz]\n",
     "        mov dl, [cs:mb_dz]\n        mov byte [cs:mb_dz], 0\n", "a report added at step"),
    ("presses read then cleared", "        and dh, 8Eh\n        xchg dh, [cs:mb_flags]\n",
     "        and byte [cs:mb_flags], 8Eh\n", "a report added at step"),
    ("a revoked offer taken", "        je .no\n        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING\n",
     "        cmp byte [cs:ho_result + RDHO_RESULT.phase], RDHO_RUNNING\n", "INT 33h reset answered under Windows with the offer revoked"),
    ("buttons read once", "        je .whole\n", "        jmp short .whole\n", "a button pressed at step"),
    ("reads without a limit", "        jz .whole                       ; a report at every try: the last values stand\n",
     "", "a read under a report at every instruction"),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--obj", required=True, type=Path, help="generated DOS assembly includes")
    parser.add_argument("--contract", required=True)
    parser.add_argument("--settings-count", type=int, required=True)
    parser.add_argument("--api-version", type=int, choices=(0, 1, 8, 13), default=13)
    parser.add_argument("--built", type=Path, help="check the assembly against the build output")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    checks = failures = 0
    for version in (0, 1):
        code = assemble_fixture(args, args.work / ("fixture%d" % version), version)
        entry, end_word, busy, irq_onstk, api_busy, ho_on, core_ok, ho_owed = struct.unpack_from("<8H", code)
        cases = [
            ("INFO ends at the HMA limit", 0xFFFF, 0xFFE0, 1, 0x2000, 0, 108),
            ("INFO exceeds the HMA limit by one", 0xFFFF, 0xFFE1, 1, 0x2000, 9, None),
        ]
        if version:
            cases += [
                ("request ends at shell start", 0x1FFE, 0, 0xA0, 0x2000, 0, 108),
                ("request crosses shell start", 0x1FFE, 1, 0xA0, 0x2000, 9, None),
                ("request overlaps the INIT end by one byte", 0x21FF, 15, 0xA0, 0x2000, 9, None),
                ("request starts at the INIT end", 0x2200, 0, 0xA0, 0x2000, 0, 108),
                ("same start is resident with a larger INIT end", 0x2200, 0, 0xA0, 0x2001, 9, None),
                ("OPEN on the timer stack", 0x3000, 0, 0xA0, 0x2000, 5, 5, irq_onstk),
                ("generic request in upper memory fails closed", 0xC800, 0, 0xA0, 0x2000, 9, None),
                ("generic request fits in HMA but fails closed", 0xFFFF, 0xFFE0, 0xA0, 0x2000, 9, None),
            ]
            for fn in (0x80, 0x81):
                cases.extend([
                    ("serial uses the worker", 0x3000, 0, fn, 0x2000, 0, 108),
                    ("serial in Windows DOS box", 0x3000, 0, fn, 0x2000, 7, 0, ho_on),
                    ("serial request slot busy", 0x3000, 0, fn, 0x2000, 5, None, api_busy),
                    ("serial request crosses shell start", 0x1FFE, 1, fn, 0x2000, 9, None),
                ])
        else:
            cases += generic_hma_cases(8)
        for failure in pointer_cases(code, version):
            checks += 1
            if failure:
                print("shellapi: FAIL pointer v%d %s" % (version, failure))
                failures += 1
        for case in cases:
            failure = check_case(code, case, entry, end_word)
            checks += 1
            if failure:
                print("shellapi: FAIL v%d %s" % (version, failure))
                failures += 1

    ptr, = struct.unpack_from("<H", code, PTR_HEADER + 6)
    for label, status, ok in pointer_baseline(pointer_cpu(code), PTR_BASE + ptr):
        checks += 1
        if not ok:
            print("shellapi: FAIL %s (AX=%04X)" % (label, status))
            failures += 1

    serial_failures = (check_case(code, case, entry, end_word) for case in reserved_serial_cases(code))
    for failure in (*windows_cases(), *caller_memory_cases(code), *legacy_sideband_cases(code),
                    *staging_caller_cases(code), *staging_caller_cases(code, pointer=False), *serial_failures):
        checks += 1
        if failure:
            print("shellapi: FAIL %s" % failure)
            failures += 1
    for fn in range(0xA0, 0xAA):
        failure = check_case(code, ("Windows DOS box", 0x3000, 0, fn, 0x2000, 7, 0, ho_on),
                             entry, end_word)
        checks += 1
        if failure:
            print("shellapi: FAIL %s" % failure)
            failures += 1
    bounded = bounded_cases(busy, irq_onstk, api_busy, ho_on, core_ok, ho_owed)
    for case in bounded:
        for caller_if in (0, 1):
            failure = check_case(code, case, entry, end_word, caller_if, True)
            checks += 1
            if failure:
                print("shellapi: FAIL %s" % failure)
                failures += 1
    failure = check_case(code, ("large POLL uses the worker", 0x3000, 0, 0xA8, 0x2000, 0, 108),
                         entry, end_word, caller_if=0, arg2=1)
    checks += 1
    if failure:
        print("shellapi: FAIL %s" % failure)
        failures += 1
    for failure in foreground_cases(code):
        checks += 1
        if failure:
            print("shellapi: FAIL %s" % failure)
            failures += 1
    for vcpi in (False, True):
        for failure in recovery_cases(code, vcpi):
            checks += 1
            if failure:
                print("shellapi: FAIL %s" % failure)
                failures += 1

    dos = REPO / "src" / "dos"
    source = (dos / "rdcucall.inc").read_text(encoding="ascii")
    timed = (dos / "rdcures.inc").read_text(encoding="ascii")
    service = (dos / "rdcusvc.c").read_text(encoding="ascii")
    api = (dos / "rdcuapid.c").read_text(encoding="ascii")
    for label, svc, apid, expected in (
        ("flag-off", service, api, True),
        ("kept callback sees incremented count",
         service.replace("    host->kept_xfers++;\n}", "\n}", 1).replace(
             "void RdcuSvcXferKept(RDCU_HOST *host, RDCU_XFER *xfer)\n{",
             "void RdcuSvcXferKept(RDCU_HOST *host, RDCU_XFER *xfer)\n{\n    host->kept_xfers++;"), api, False),
        ("serve retains bounded parameter", service,
         api.replace("static void serve(void)", "static void serve(int bounded)"), False),
    ):
        checks += 1
        if flag_off_c_paths(svc, apid) != expected:
            print("shellapi: FAIL flag-off source check for %s" % label)
            failures += 1
    for where, old, new in (
        ("early-sti", "        mov byte [cs:api_busy], 1", "        sti\n        mov byte [cs:api_busy], 1"),
        ("late-sti", ".usb_busy:\n", ".usb_busy:\n        sti\n"),
    ):
        changed = assemble_fixture(args, args.work / where, 1, call_source=source.replace(old, new))
        checks += 1
        new_entry, new_end, *guards = struct.unpack_from("<8H", changed)
        if not any(check_case(changed, case, new_entry, new_end, 0, True)
                   for case in bounded_cases(*guards)):
            print("shellapi: FAIL %s escaped IF checks" % where)
            failures += 1
    for label, old, new in (
        ("no-xms-retry", "call .one_shot                  ; foreground", "jmp .usb_busy                  ; foreground"),
        ("ignores-caller-if", "        jz .usb_busy\n        call dos_safe", "        call dos_safe"),
        ("ignores-pic", "        jnz .usb_busy\n        call .one_shot", "        call .one_shot"),
        ("ignores-held-worker", "        jnz .bounded_back\n        mov ecx, RDCU_TA_API_LARGE",
         "        mov ecx, RDCU_TA_API_LARGE"),
        ("unguarded-large-poll", "        mov ecx, RDCU_TA_API_LARGE", "        mov ecx, RDCU_TA_API"),
    ):
        assert source.count(old) == 1
        changed = assemble_fixture(args, args.work / label, 1, call_source=source.replace(old, new))
        checks += 1
        if not any(foreground_cases(changed)):
            print("shellapi: FAIL %s escaped foreground checks" % label)
            failures += 1
    changed = assemble_fixture(args, args.work / "large-poll-aside", 1, omit_large_aside=True)
    checks += 1
    if not any(foreground_cases(changed)):
        print("shellapi: FAIL large POLL gate-close alteration escaped")
        failures += 1
    altered_timed = timed.replace("        cmp eax, RDCU_TR_STOPPED\n        jne .api_resume",
                                  "        cmp eax, RDCU_TR_STOPPED")
    changed = assemble_fixture(args, args.work / "refused-stop", 1, timed_source=altered_timed)
    checks += 1
    if not any(recovery_cases(changed)):
        print("shellapi: FAIL accepted a refused V86 recovery stop")
        failures += 1
    gate = (dos / "rdcuwin.inc").read_text(encoding="ascii")
    for label, old, new in (
        ("vcpi-mismatch-closes-legacy", "        je .probe", "        jne .none"),
        ("vcpi-mismatch-allows-generic", "        mov byte [cs:v86_owed], 1      ; legacy", "        ; legacy"),
    ):
        assert gate.count(old) == 1
        changed = assemble_fixture(args, args.work / label, 1, gate_source=gate.replace(old, new))
        checks += 1
        if not any(recovery_cases(changed, True)):
            print("shellapi: FAIL %s escaped VCPI checks" % label)
            failures += 1
    old = "        jae .admitted"
    changed = assemble_fixture(args, args.work / "vcpi-blocks-higher-functions", 1,
                               call_source=source.replace(old, "        nop"))
    checks += 1
    if not any(recovery_cases(changed, True)):
        print("shellapi: FAIL generic gate range alteration escaped VCPI checks")
        failures += 1
    early_badfn = "        cmp ax, RDCU_SER_RESERVED_KICK\n        je .badfn\n"
    rate_guard = "        cmp word [cs:api_blk+RDCU_REQ_FN], RDCU_FN_SER_RATE\n        jbe .check_owed"
    assert source.count(early_badfn) == source.count(rate_guard) == 1
    gated = source.replace(early_badfn, "")
    for label, altered, case_index in (
        ("reserved-serial-stop-owed", gated.replace(
            rate_guard, rate_guard.replace("RDCU_FN_SER_RATE", "RDCU_SER_RESERVED_KICK")), 0),
        ("reserved-serial-closed-gate", gated, 1),
    ):
        changed = assemble_fixture(args, args.work / label, 1, call_source=altered)
        changed_entry, changed_end = struct.unpack_from("<2H", changed)
        case = reserved_serial_cases(changed)[case_index]
        away = (*case[:5], 7, *case[6:])
        checks += 1
        if not check_case(changed, case, changed_entry, changed_end) or check_case(
                changed, away, changed_entry, changed_end):
            print("shellapi: FAIL %s alteration did not give AWAY instead of BADFN" % label)
            failures += 1
    old = ".payload:\n"
    changed = assemble_fixture(args, args.work / "upper-buffer", 1,
                               call_source=source.replace(old, old + "        jmp .good\n"))
    checks += 1
    if not any(caller_memory_cases(changed)):
        print("shellapi: FAIL accepted an upper-memory buffer")
        failures += 1
    for name, old, new, pointer, expected in (
        ("pointer-walk", "        cmp eax, [cs:api_shell_hi]\n        jb .bad",
         "        cmp eax, [cs:api_shell_lo]\n        jb .bad", True, ("pointer MAILBOX frame",)),
        ("legacy-walk", "        mov di, RDCU_SERXFER_STAGE_END / 16",
         "        mov di, RDCU_SERXFER_STAGE_BYTES / 16", False, ("legacy frame",)),
    ):
        checks += 1
        if source.count(old) != 1:
            print("shellapi: FAIL missing alteration site " + name)
            failures += 1
            continue
        changed = assemble_fixture(args, args.work / name, 1, call_source=source.replace(old, new))
        errors = [error.split(" (", 1)[0] for error in staging_caller_cases(changed, pointer) if error]
        wanted = [label + " in walk " + layout for layout in ("without sideband", "with sideband")
                  for label in expected]
        if errors != wanted:
            print("shellapi: FAIL %s alteration: %r" % (name, errors))
            failures += 1
        else:
            print("shellapi: rejected %s on %s" % (name, ", ".join(wanted)))

    kept_start = "        xor di, di\n        call api_status_span\n        jc .overlap"
    checks += 1
    if source.count(kept_start) != 1:
        print("shellapi: FAIL missing kept INFO staging bound")
        failures += 1
    else:
        changed = assemble_fixture(args, args.work / "kept-info-walk", 1,
                                   call_source=source.replace(kept_start, kept_start.replace(
                                       "xor di, di", "mov di, RDCU_SERXFER_STAGE_END / 16")))
        errors = [error.split(" (", 1)[0] for error in legacy_sideband_cases(changed) if error]
        wanted = ["kept INFO crossing staging start", "kept INFO buffer in public staging"]
        if errors != wanted:
            print("shellapi: FAIL kept INFO staging bound alteration: %r" % errors)
            failures += 1
        else:
            print("shellapi: rejected kept-info-walk on " + ", ".join(wanted))

    changed = source.replace("api_shell_lo    dd", "                dd 0\napi_shell_lo    dd")
    checks += 1
    if not assemble_fixture(args, args.work / "shifted-slot", 1, call_source=changed, expect_failure=True):
        print("shellapi: FAIL NASM accepted a shifted request slot")
        failures += 1

    for name in ("build.ps1", "build.sh"):
        checks += 1
        if not shipped_command_ok(REPO / "scripts" / name):
            print("shellapi: FAIL %s production RDCUDOS.SYS assembly command" % name)
            failures += 1

    init_source = (REPO / "src" / "dos" / "rdcuinit.inc").read_text(encoding="ascii")
    for number, (old, new, expected) in enumerate((
        ("        cmp bx, [si]\n        jne .no_psp", "        cmp bx, [si]", "wrong PSP"),
        ("        int 21h\n        jc .no_psp", "        int 21h", "carry"),
        ("        jc .no_psp\n        dec si", "        dec si", "wrapped PSP word"),
    )):
        checks += 1
        assert init_source.count(old) == 1
        work = args.work / ("arena-init-%d" % number)
        work.mkdir(exist_ok=True)
        (work / "rdcuinit.inc").write_text(init_source.replace(old, new), encoding="ascii")
        binary, labels = assemble_shell(args, work, 1)
        errors = [result for result in arena_init_cases(binary, labels) if result]
        if "arena INIT " + expected not in errors:
            print("shellapi: FAIL altered arena INIT " + expected)
            failures += 1

    shells = {}
    for flag in (1, 0):
        work = args.work / ("api%d" % (12 if flag else 8))
        work.mkdir(exist_ok=True)
        shells[flag] = assemble_shell(args, work, flag)
        shell, symbols = shells[flag]
        version = 13 if flag else 8
        checks += 2
        if not layout_ok(shell, symbols):
            print("shellapi: FAIL assembled request slot layout or resident bounds")
            failures += 1
        if not published_version_ok(shell, symbols, version):
            print("shellapi: FAIL installation-check DX or public block version, expected 0.%d" % version)
            failures += 1
        for case in generic_hma_cases(version):
            checks += 1
            failure = check_case(shell, case, symbols["rdcu_api"])
            if failure:
                print("shellapi: FAIL 0.%d %s" % (version, failure))
                failures += 1
        for failure in serial_front_cases(shell, symbols, flag):
            checks += 1
            if failure:
                print("shellapi: FAIL 0.%d %s" % (version, failure))
                failures += 1
        # A DEVICEHIGH staging block above A0000h (record 0016, section 14.5).
        for failure in (serial_front_cases(shell, symbols, flag, stage=0xC800, high_only=True)
                        if flag else ()):
            checks += 1
            if failure:
                print("shellapi: FAIL 0.%d high staging %s" % (version, failure))
                failures += 1
        if flag:
            for failure in serial_exchange_cases(shell, symbols):
                checks += 1
                if failure:
                    print("shellapi: FAIL " + failure)
                    failures += 1
            checks += 7
            for failure in serial_wake_cases(shell, symbols):
                print("shellapi: FAIL " + failure)
                failures += 1
        for failure in closed_gate_reader_cases(shell, symbols, version):
            checks += 1
            if failure:
                print("shellapi: FAIL " + failure)
                failures += 1
    mux = (REPO / "src" / "dos" / "rdcumx.inc").read_text(encoding="ascii")
    for label, name, original, old, new, flag, expected_failure in (
        ("xfer-no-code-status", "rdcucall.inc", source,
         ".unavailable:\n        mov ds, ax\n        mov ax, RDCU_E_BADFN",
         ".unavailable:\n        mov ds, ax\n        mov ax, RDCU_E_BUSY",
         1, "stage reserved without CODE (AX=0005, status=0005, retlen=0)"),
        ("xfer-no-slot-check", "rdcucall.inc", source,
         "cmp dword [RDCU_REQ_ARG0], RDCU_SERXFER_SLOTS\n        jae .bad",
         "nop", 1, "bad slot before short length (AX=0004, status=0004, retlen=0)"),
        ("stage-enters-image", "rdcumx.inc", mux,
         "mov dx, [cs:stage_seg]", "call callcore\n        mov dx, [cs:stage_seg]",
         1, "serial discovery (unexpected image call)"),
        ("xfer-in-legacy", "rdcucall.inc", source,
         "%else\n        cmp ax, RDCU_FN_SER_PORTS",
         "%else\n        cmp ax, 0083h\n        je .legacy\n        cmp ax, RDCU_FN_SER_PORTS",
         0, "reserved serial 0083 (AX=0007, status=0007, retlen=0)"),
        ("xfer-early-frame-read", "rdcucall.inc", source,
         "rdcu_api.xfer:\n", "rdcu_api.xfer:\n        test word [si+2], 0FFFFh\n",
         1, "frame offset (unexpected memory access at 32003h)"),
        ("xfer-result-add-wrap", "rdcucall.inc", source,
         "add eax, ebx\n        jc .bad", "add eax, ebx",
         1, "wrapped result length (unexpected memory access at 32048h)"),
        ("xfer-rx-double-wrap", "rdcucall.inc", source,
         "shl eax, 1\n        lea si, [di+RDCU_SERXFER_RX_OFF]",
         "shl ax, 1\n        lea si, [di+RDCU_SERXFER_RX_OFF]",
         1, "wrapped RX room ()"),
    ):
        assert original.count(old) == 1
        work = args.work / label
        work.mkdir(exist_ok=True)
        (work / name).write_text(original.replace(old, new), encoding="ascii", newline="\r\n")
        checks += 1
        if expected_failure not in serial_front_cases(*assemble_shell(args, work, flag), flag):
            print("shellapi: FAIL " + label + " alteration escaped")
            failures += 1

    for label, old, new, expected_failure in (
        ("high-stage-refused", "        jmp .good\n.conventional:", "        jmp .bad\n.conventional:",
         "high staged PORTS (AX=0009"),
        ("high-stage-any-request", "        cmp word [si+RDCU_REQ_FN], RDCU_FN_SER_PORTS\n        jne .bad\n", "",
         "high non-PORTS request at the staging block"),
    ):
        assert source.count(old) == 1
        work = args.work / label
        work.mkdir(exist_ok=True)
        (work / "rdcucall.inc").write_text(source.replace(old, new), encoding="ascii", newline="\r\n")
        checks += 1
        found = [f for f in serial_front_cases(*assemble_shell(args, work, 1), 1, stage=0xC800,
                                               high_only=True) if f]
        if not any(f.startswith(expected_failure) for f in found):
            print("shellapi: FAIL " + label + " alteration escaped: %r" % found)
            failures += 1

    shell, symbols = shells[1]
    cpu = fixture_cpu(shell)
    cpu.ptr_entries = tuple(symbols[name] for name in ("rdcu_int2f", "api_req", "api_ptr"))
    cpu.mem[PTR_BASE + symbols["mx_id"]] = 0xC0
    cpu.mem[PTR_BASE + symbols["core_ok"]] = 1
    struct.pack_into("<I", cpu.mem, PTR_BASE + symbols["drv_lin"], PTR_BASE)
    near(cpu, symbols["api_bounds"])
    for label, status, ok in pointer_baseline(cpu, PTR_BASE + symbols["ptr_res"]):
        checks += 1
        if not ok:
            print("shellapi: FAIL assembled shell %s (AX=%04X)" % (label, status))
            failures += 1
    if args.built:
        checks += 1
        if args.built.read_bytes() != shells[int(args.api_version in (1, 13))][0]:
            print("shellapi: FAIL built shell differs from the selected interface assembly")
            failures += 1
    for failure in relay_cases(*shells[1]):
        checks += 1
        if failure:
            print("shellapi: FAIL " + failure)
            failures += 1
    for failure in windows_pointer_cases(*shells[1]):
        checks += 1
        if failure:
            print("shellapi: FAIL " + failure)
            failures += 1
    pointer_source = (REPO / "src" / "dos" / "rdcudos.asm").read_text(encoding="ascii")
    for label, old, new, prefix in WINDOWS_POINTER_ALTERED:
        checks += 1
        if pointer_source.count(old) != 1:
            print("shellapi: FAIL Windows pointer altered copy %s does not apply" % label)
            failures += 1
            continue
        work = args.work / ("winptr-" + label.replace(" ", "-"))
        work.mkdir(parents=True, exist_ok=True)
        copy = work / "rdcudos.asm"
        copy.write_text(pointer_source.replace(old, new), encoding="ascii", newline="\r\n")
        altered = assemble_shell(args, work, 1, copy)
        if not any(f and f.startswith(prefix) for f in windows_pointer_cases(*altered)):
            print("shellapi: FAIL Windows pointer altered copy %s escaped %s" % (label, prefix))
            failures += 1
    enabled_code, enabled_offsets = shells[1]
    for line, kb in (
        (b"\x00", 128),
        (b"/xferpool:255\x00", 252),
        (b"/XFERPOOL:140 /XFERPOOL:146x\x00", 140),
        (b"/XFERPOOL:200 /xferpool: /XFERPOOL:abc\x00", 200),
        (b"/XFERPOOL:200 /XFERPOOL:137\r", 136),
        (b"/XFERPOOL:200 /XFERPOOL:7\x00", 128),
        (b"/XFERPOOL:999999999999999\x00", 256),
    ):
        checks += 1
        if pool_switch(enabled_code, enabled_offsets, line) != (3840, kb):
            print("shellapi: FAIL XFERPOOL %r" % line)
            failures += 1
    for line, kb in (
        (b"/POOL:1\x00", POOLMIN),
        (b"/POOL:%d\x00" % (POOLMAX - 1), POOLMAX - 4),
        (b"/POOL:%d\x00" % POOLMAX, POOLMAX),
        (b"/POOL:%d\x00" % (POOLMAX + 128), POOLMAX),
        (b"/POOL:999999999999999\x00", POOLMAX),
    ):
        checks += 1
        if pool_switch(enabled_code, enabled_offsets, line) != (kb, 128):
            print("shellapi: FAIL POOL %r" % line)
            failures += 1
    base_only_kb = 8100
    for label, pool, mapped, refuse, address, requests, calls, reserved in (
        ("baseline plus reservation", 3840, 1032, 0, 0x02001000, [5008], [12], 128),
        ("only base fits window", POOLMAX, base_only_kb - POOLMAX - 8, 0, 0x02001000,
         [base_only_kb], [12], 0),
        ("enlarged allocation refused", 3840, 1032, 1, 0x02001000, [5008, 4880], [12], 0),
        ("enlarged lock refused", 3840, 1032, 0, 0, [5008, 4880], [12, 10, 12], 0),
        ("enlarged range crosses 4 GB", 3840, 1032, 0, 0xfff00000, [5008, 4880], [12, 13, 10, 12], 0),
    ):
        checks += 1
        got = pool_allocation(enabled_code, enabled_offsets, pool, refuse, address, mapped)
        if got != (requests, calls, reserved, 0x02001000):
            print("shellapi: FAIL %s: %r" % (label, got))
            failures += 1
    for flag in (1, 0):
        for failure in aud_memory_failures(*shells[flag]):
            checks += 1
            if failure:
                print("shellapi: FAIL 0.%d %s" % (12 if flag else 8, failure))
                failures += 1
    for flag in (1, 0):
        for failure in wcb_failures(*shells[flag]):
            checks += 1
            if failure:
                print("shellapi: FAIL 0.%d %s" % (12 if flag else 8, failure))
                failures += 1
    for failure in xms_place_failures(*shells[1]):
        checks += 1
        if failure:
            print("shellapi: FAIL %s" % failure)
            failures += 1
    for failure in win30x_failures(*shells[1]):
        checks += 1
        if failure:
            print("shellapi: FAIL %s" % failure)
            failures += 1
    for label, name, old, new, prefix in W30X_ALTERED:
        checks += 1
        source = (REPO / "src" / "dos" / name).read_text(encoding="ascii")
        if source.count(old) != 1:
            print("shellapi: FAIL w30x altered copy %s does not apply" % label)
            failures += 1
            continue
        altered = assemble_altered_file(args, args.work / ("w30x-" + label.replace(" ", "-")),
                                        name, source.replace(old, new))
        if not any(f and f.startswith(prefix) for f in win30x_failures(*altered)):
            print("shellapi: FAIL w30x altered copy %s escaped %s" % (label, prefix))
            failures += 1
    source = (REPO / "src" / "dos" / "rdcudos.asm").read_text(encoding="ascii")
    for label, old, new, prefix in XMS_PLACE_ALTERED:
        checks += 1
        if source.count(old) != 1:
            print("shellapi: FAIL XMS placement altered copy %s does not apply" % label)
            failures += 1
            continue
        work = args.work / ("xms-" + label.replace(" ", "-"))
        work.mkdir(parents=True, exist_ok=True)
        (work / "rdcudos.asm").write_text(source.replace(old, new), encoding="ascii", newline="\r\n")
        altered = assemble_shell(args, work, 1, source=work / "rdcudos.asm")
        if not any(f and f.startswith(prefix) for f in xms_place_failures(*altered)):
            print("shellapi: FAIL XMS placement altered copy %s escaped %s" % (label, prefix))
            failures += 1
    for name, label, old, new, prefix in WCB_ALTERED:
        checks += 1
        source = (REPO / "src" / "dos" / name).read_text(encoding="ascii")
        if source.count(old) != 1:
            print("shellapi: FAIL bridge altered copy %s does not apply" % label)
            failures += 1
            continue
        altered = assemble_altered_file(args, args.work / ("wcb-" + label.replace(" ", "-").replace("/", "")),
                                        name, source.replace(old, new))
        if not any(f and f.startswith(prefix) for f in wcb_failures(*altered)):
            print("shellapi: FAIL bridge altered copy %s escaped %s" % (label, prefix))
            failures += 1
    call_source = (REPO / "src" / "dos" / "rdcuwcb.inc").read_text(encoding="ascii")
    for label, old, new, case in AUD_MEMORY_ALTERED:
        checks += 1
        if call_source.count(old) != 1:
            print("shellapi: FAIL sound memory altered copy %s does not apply" % label)
            failures += 1
            continue
        altered = assemble_altered_file(args, args.work / ("audmem-" + label.replace(" ", "-")),
                                        "rdcuwcb.inc", call_source.replace(old, new))
        if not any(aud_memory_failures(*altered, only=case)):
            print("shellapi: FAIL sound memory altered copy %s escaped %s" % (label, case))
            failures += 1
    source = (REPO / "src" / "dos" / "rdcumx.inc").read_text(encoding="ascii")
    for label, old, new, expected in (
            ("reader fenced after the mode", "        or word [cs:cb+CB_FLAGS], CBF_MBOX\n.route:", ".route:",
             "admitted reader fenced"),
            ("reader admitted with no reset", "        jz .route\n        mov al, [cs:mb_btn]",
             "        mov al, [cs:mb_btn]", "the mode's end admitted"),
            ("held button not seeded", "        mov [cs:m33_btn], ax\n        or word", "        or word",
             "a button held as Windows ended clicked")):
        checks += 1
        if source.count(old) != 1:
            print("shellapi: FAIL Windows mode altered copy %s does not apply" % label)
            failures += 1
            continue
        altered = assemble_altered_file(args, args.work / ("mxmode-" + label.replace(" ", "-")),
                                        "rdcumx.inc", source.replace(old, new))
        if not any(f and f.startswith(expected) for f in relay_cases(*altered)):
            print("shellapi: FAIL Windows mode altered copy %s escaped %s" % (label, expected))
            failures += 1
    res = (REPO / "src" / "dos" / "rdcures.inc").read_text(encoding="ascii")
    old = "        mov byte [cs:ho_gone], 1\n.chain_end:"
    checks += 1
    if res.count(old) != 1:
        print("shellapi: FAIL 1606h altered copy does not apply")
        failures += 1
    else:
        altered = assemble_altered_file(args, args.work / "gone-late", "rdcures.inc", res.replace(old, ".chain_end:"))
        if not any(f and f.startswith("the chain below 1606h") for f in relay_cases(*altered)):
            print("shellapi: FAIL 1606h altered copy escaped")
            failures += 1
    code, offsets = shells[0]
    cases = generic_hma_cases(12)
    detected = sum(check_case(code, case, offsets["rdcu_api"]) is not None for case in cases)
    checks += 1
    if detected != len(cases):
        print("shellapi: FAIL 0.9 HMA checks detected the flag-off shell in %d of %d cases" %
              (detected, len(cases)))
        failures += 1
    print("shellapi: %d checks, %d failures" % (checks, failures))
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())

