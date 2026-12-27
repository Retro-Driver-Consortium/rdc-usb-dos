#!/usr/bin/env python3
"""Run the DOS shell's INIT BIOS reads on the 386 interpreter (record 0002, section 4.49)."""

import argparse
from pathlib import Path
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path[:0] = [str(HERE.parent), str(HERE.parent / "boot")]
import altpar
import rm386

AX, CX, DX, BX, SP, BP, SI = range(7)
ES, CS, SS, DS, FS, GS = range(6)
HIGH, LOW = 0xD000, 0x1200
TOP = 0xA0000
FILL = bytes([0xE5]) * 512
SECTOR = bytes(range(256)) * 2

NAMES = ("start", "stop", "lol_ptr", "rq_ss", "rq_sp", "reqptr", "vcpi_ok",
         "bd_seg", "bd0_state", "bi_drive", "bi_lba", "bi_next", "bi_buf", "bi_ok", "mbrbuf", "drv_lin", "settbuf",
         "bi_first", "bi_scratch_op", "bh_rd", "bi_edd")

STUB = """
        bits 16
        cpu 386
        org 0
        dw %s
stop:   hlt
read_bds:
        ret
bios_geom:
        ret
rdcu_sett_load:
        int 0F3h
        ret
rdcu_timed:
        int 0F1h
        ret
CB_NBIOS equ 0
CB_BIOSGEOM equ 4
SW_WIN equ 1
RDCU_E_INIT equ 0
RDCU_E_TIMER equ 2
SETT_MAX equ 8192
params equ 0
RDCU_TA_BIOS equ 4
RDCU_TA_SCRATCH equ 20
RDCU_BS_HIGH equ 1
RDCU_BS_RECHECK equ 2
RDCU_BS_MAPPING equ 3
RDCU_BS_READ equ 4
BD0_NOQUERY equ 1
BD0_NONE equ 0
BD0_READ equ 3
BD0_UNREAD equ 2
bh_rd dw 0
bd0_state db 0
p_own db 0
vcpi_ok db 0
drv_lin dd 0
rq_ss dw 0
rq_sp dw 0
reqptr dd 0
lol_ptr dd 0
cb db 0,0,0,0, 10,0,2,18, 10,0,2,18
i13secs times 2 dd 0
i13secshi times 2 dd 0
hw_boot times 68 db 0
settbuf times SETT_MAX - 512 db 0
bd_save equ settbuf+512
mbrbuf times 4096 db 0
""" % ", ".join(NAMES)

CANDIDATE = 0x95F0


def sources():
    source = (HERE.parent.parent / "src" / "dos" / "rdcuinit.inc").read_text(encoding="ascii")
    driver = (HERE.parent.parent / "src" / "dos" / "rdcudos.asm").read_text(encoding="ascii")
    staging = (HERE.parent.parent / "src/dos/rdcustg.inc").read_text(encoding="ascii")
    copies = staging[staging.index("init_copy_to_cs:"):staging.index("%if RDCU_API_V09\n; LIM EMS Get Page Frame")]
    stage = driver[driver.index("        call rdcu_sett_load"):driver.index("        call rdcu_report")]
    return ("start:\n" + stage + "        jmp rdcu_biosdisks\n"
            + source[source.index("bios_in:"):source.index("; Record 0002, section 4.12 (roadmap question 82)")]
            + source[source.index("bd_read:"):source.index("; The shut down entry's USB_ERR_DMAKEPT")]
            + copies)


def assemble(source, nasm, work, name):
    asm, binary = (work / (name + suffix) for suffix in (".asm", ".bin"))
    source = source.replace("bd_copy:\n", "bd_copy:\n        int 0F4h\n")
    asm.write_text(STUB + source, encoding="ascii", newline="\r\n")
    altpar.run([nasm, "-f", "bin", "-o", str(binary), str(asm)], cwd=work, check=True)
    return binary.read_bytes()


def case(binary, name, *, candidate=CANDIDATE, load=HIGH, outcome="read",
         map_pages=(), bad_page=None, late_vector=None, sectors=1, disks=None, caller_if=1, edd=None):
    outcomes = disks or ((outcome,) * sectors,)
    caller_ss, caller_cs, packet = 0x9700, 0x9800, 0x9900
    offsets = dict(zip(NAMES, struct.unpack_from("<" + "H" * len(NAMES), binary)))
    cpu = rm386.CPU()
    cpu.limit = 40000
    cpu.iflag = caller_if
    base = load << 4
    buf = base + offsets["mbrbuf"]
    # The pattern covers the conventional bytes adjacent to each candidate.
    pattern = bytes(byte ^ 0x5A for byte in range(256))
    cpu.mem[0x9000:TOP] = pattern * ((TOP - 0x9000) // 256)
    cpu.mem[base:base + len(binary)] = binary
    cpu.s = [0x1111, load, load, load, 0x2222, 0x3333]
    cpu.put(SP, 16, 0xF800)

    def put(symbol, fmt, *vals):
        struct.pack_into("<" + fmt, cpu.mem, base + offsets[symbol], *vals)

    def get(symbol, fmt):
        return struct.unpack_from("<" + fmt, cpu.mem, base + offsets[symbol])[0]

    put("lol_ptr", "HH", 4, 0x800)
    put("rq_ss", "H", caller_ss)
    put("rq_sp", "H", 0x100)
    put("reqptr", "HH", 0x80, packet)
    put("vcpi_ok", "B", bool(map_pages))
    # Saved FLAGS, then the actual far return IP and CS.
    struct.pack_into("<HHH", cpu.mem, (caller_ss << 4) + 0x100, 0x202, 0x40, caller_cs)
    struct.pack_into("<H", cpu.mem, 0x8002, 0x123)
    memory = bytearray(cpu.mem[:TOP])
    put("drv_lin", "I", base)
    reads, pages, matches, scratch = [], [], [], []
    recheck_if, borrow_if, copy_if = [], [], []
    spot = candidate << 4
    cfg = base + offsets["settbuf"]
    settings = bytes(reversed(range(256))) * 32

    def load_settings(c):
        c.mem[cfg:cfg + len(settings)] = settings

    def vcpi(c):
        assert c.get(AX, 16) == 0xDE06
        page = c.get(CX, 16)
        pages.append(page)
        c.put(AX, 16, 0)
        c.put(DX, 32, (page << 12) + (0x1000 if page == bad_page else 0))

    def bios(c):
        fn = c.get(AX, 16) >> 8
        if edd is not None and fn == 0x41:
            c.cf = 0
            c.put(BX, 16, 0xAA55)
            c.put(CX, 16, 1)
            return
        if edd is not None and fn == 0x48:
            at = c.lin(DS, c.get(SI, 16))
            size = struct.unpack_from("<H", c.mem, at)[0]
            c.cf = int(size not in edd)
            if c.cf:
                c.mem[at + 2:at + size] = bytes([0x77]) * (size - 2)    # left in the buffer by a refusal
            else:
                struct.pack_into("<HHIIIQ", c.mem, at, size, 2, size, 16, 63, 1000)
            return
        c.cf = int(fn == 0x41)          # No EDD, as on a CHS-only BIOS.
        if fn == 8:
            c.put(DX, 16, len(outcomes))
            return
        if fn == 0x41:
            return
        assert c.get(AX, 16) == 0x0201
        disk = get("bi_drive", "I")
        assert c.get(DX, 16) == 0x80 + disk
        assert c.get(CX, 16) == get("bi_lba", "I") + 1, "wrong CHS sector"
        addr = c.lin(ES, c.get(BX, 16))
        reads.append(addr)
        assert c.mem[addr:addr + 512] == FILL
        if candidate and addr == spot:
            borrow_if.append(c.iflag)
            c.iflag = 1                 # Model a BIOS returning with interrupts enabled.
            assert c.mem[cfg:cfg + 512] == settings[:512], "settings workspace start clobbered"
            assert c.mem[cfg + 512:cfg + 1024] == memory[addr:addr + 512], "save in bd_save before BIOS read"
        if addr == buf:
            assert c.iflag == caller_if, "own read did not inherit caller IF"
        if candidate and load == HIGH and addr == buf:
            assert c.mem[spot:spot + 512] == memory[spot:spot + 512], "restore before fallback"
        if addr >= TOP:
            return
        result = outcomes[disk][get("bi_lba", "I")]
        if result == "read":
            c.mem[addr:addr + 512] = SECTOR
        elif result == "error":
            c.mem[addr:addr + 101] = SECTOR[:101]
            c.cf = c.df = 1

    def match(c):
        if c.get(AX, 32) == 0:
            assert c.mem[cfg:cfg + len(settings)] == settings, "whole settings file reaches image INIT"
            return
        assert c.get(AX, 32) == 2
        arg = c.get(BX, 32)
        if arg == 20:
            assert load == HIGH, "low load called the image for scratch"
            op = get("bi_scratch_op", "B")
            scratch.append(op)
            if op == 1:
                first, ss_slot, sp_slot, req_slot, scratch_op = struct.unpack_from(
                    "<4HB", c.mem, base + offsets["bi_first"])
                assert (first, ss_slot, sp_slot, req_slot, scratch_op) == (
                    0x123, offsets["rq_ss"], offsets["rq_sp"], offsets["reqptr"], 1)
                ss = struct.unpack_from("<H", c.mem, base + ss_slot)[0]
                sp = struct.unpack_from("<H", c.mem, base + sp_slot)[0]
                ip, cs = struct.unpack_from("<HH", c.mem, (ss << 4) + sp + 2)
                bx, seg = struct.unpack_from("<HH", c.mem, base + req_slot)
                assert (ss, sp, ip, cs, bx, seg) == (caller_ss, 0x100, 0x40, caller_cs, 0x80, packet)
                c.put(AX, 32, candidate)
            elif op == 2:
                recheck_if.append(c.iflag)
                c.put(AX, 32, 0 if len(matches) == late_vector else candidate)
            else:
                assert op in (3, 4), op
                c.put(AX, 32, 0)
            return
        assert arg == 4, arg
        assert c.iflag == caller_if, "sector read did not restore caller IF"
        assert not c.df, "BIOS read left the direction flag set"
        if candidate:
            assert c.mem[spot:spot + 512] == memory[spot:spot + 512], "restore before matching"
        assert get("bi_buf", "I") == buf
        ok = bool(get("bi_ok", "I"))
        if ok:
            assert cpu.mem[buf:buf + 512] == SECTOR, "matched a sector the BIOS did not write"
        disk = get("bi_drive", "I")
        matches.append((disk, ok))
        if edd is not None:
            # 48h's CHS fields: the 66-byte answer's, else the 30-byte one's, said to be 26 bytes
            got = struct.unpack_from("<HHIII", c.mem, base + offsets["bi_edd"])
            assert got == ((66, 2, 66, 16, 63) if 66 in edd else (26, 2, 30, 16, 63)), ("48h's fields", got)
        next_lba = get("bi_lba", "I") + 1
        put("bi_next", "I", next_lba if next_lba < len(outcomes[disk]) else 0xFFFFFFFF)

    def copy(c):
        copy_if.append(c.iflag)

    cpu.ints.update({0x13: bios, 0x67: vcpi, 0xF1: match, 0xF3: load_settings, 0xF4: copy})
    cpu.push(offsets["stop"], 16)
    cpu.ip = offsets["start"]
    cpu.stops[(load, offsets["stop"])] = name
    try:
        cpu.run()
    except rm386.Stop as stop:
        assert stop.why == name
    assert cpu.s == [0x1111, load, load, load, 0x2222, 0x3333]
    assert cpu.get(SP, 16) == 0xF800
    assert pages == list(map_pages), (name, "DE06h pages", pages)
    want_reads, want_matches, want_scratch = [], [], []
    active = bool(load == HIGH and candidate and bad_page is None)
    if load == HIGH:
        want_scratch.append(1)
        if bad_page is not None:
            want_scratch.append(3)
    for disk, results in enumerate(outcomes):
        for result in results:
            borrowed = active and len(want_matches) != late_vector
            if active:
                want_scratch.append(2)
            active = borrowed and result != "fill"
            if borrowed:
                want_reads.append(spot)
                if not active:
                    want_scratch.append(4)
            if not active:
                want_reads.append(buf)
            want_matches.append((disk, result == "read" and (load == LOW or active)))
    assert scratch == want_scratch, (name, "scratch operations", scratch, want_scratch)
    assert recheck_if == [0] * want_scratch.count(2), (name, "IF at recheck", recheck_if)
    assert borrow_if == [0] * want_reads.count(spot), (name, "IF at borrowed BIOS entry", borrow_if)
    assert copy_if == [0] * (3 * len(borrow_if)), (name, "IF during borrow copies", copy_if)
    assert reads == want_reads, (name, "read buffers", reads, want_reads)
    assert matches == want_matches, (name, "match", matches, want_matches)
    want_rd = 0
    for disk, results in enumerate(outcomes):
        if want_matches[[m[0] for m in want_matches].index(disk)][1]:
            want_rd |= 1 << disk
    assert get("bh_rd", "H") == want_rd, (name, "the disks whose sector 0 was read", get("bh_rd", "H"))
    assert get("bd0_state", "B") == (3 if want_matches[0][1] else 2), name
    assert get("bd_seg", "H") == (candidate if active else 0), name
    if load == HIGH:
        assert cpu.mem[:TOP] == memory, (name, "conventional memory changed")


def suite(binary):
    case(binary, "high load, two matched sectors", sectors=2)
    case(binary, "borrow with caller IF clear", caller_if=0)
    case(binary, "no candidate", candidate=0)
    case(binary, "vector changed before first read", late_vector=0)
    case(binary, "vector changed after one read", late_vector=1, sectors=3)
    case(binary, "cross-page identity match", map_pages=(0x95, 0x96))
    case(binary, "cross-page identity mismatch", map_pages=(0x95, 0x96), bad_page=0x96)
    case(binary, "first page mismatch", map_pages=(0x95,), bad_page=0x95)
    case(binary, "fill left by BIOS", outcome="fill", sectors=2)
    case(binary, "disk 80h BIOS error followed by USB disk 81h",
         disks=(("error",), ("read",)))
    case(binary, "low load", load=LOW, candidate=0)
    case(binary, "two disks read", load=LOW, candidate=0, disks=(("read", "read"), ("read",)))
    case(binary, "a later sector not read", load=LOW, candidate=0, sectors=2, disks=(("read", "error"), ("error",)))
    case(binary, "EDD 3.0", load=LOW, candidate=0, edd=(30, 66))
    case(binary, "EDD 1.1: 66 bytes refused", load=LOW, candidate=0, edd=(30,))
    case(binary, "low load fill", load=LOW, candidate=0, outcome="fill")


ALTERATIONS = (
    ("save at settings workspace start", "        mov di, bd_save\n", "        mov di, settbuf\n"),
    ("wrong request slot", "bi_req_slot     dw reqptr", "bi_req_slot     dw rq_sp"),
    ("ignore last page", "        add ax, 31", "        add ax, 0"),
    ("accept wrong physical page", "        cmp edx, ebx\n        je .done", "        clc\n        jmp .done"),
    ("skip restore", "        xor di, di\n        call bd_copy", "        xor di, di"),
    ("trust unwritten fill", "        repe scasw\n        je .fail", "        repe scasw"),
    ("trust BIOS error", "        jc .error\n        call bd_fill_regs", "        clc\n        call bd_fill_regs"),
    ("call on low load", "        jb .done\n        push es", "        nop\n        push es"),
    ("BIOS error retires the candidate",
     "        jnz .restore                   ; BIOS error, keep the candidate", "        nop"),
    ("recheck and borrow with IF set",
     "        cli                            ; no new hook between the scan and BIOS entry\n", ""),
    ("restore with BIOS IF",
     "        cli                            ; the BIOS may have enabled interrupts\n", ""),
    ("66 bytes refused lose the first answer's fields",
     "        mov cx, 26\n        call init_copy_to_cs\n        mov word [bi_edd], 26\n", "        and word [bi_edd], 0\n"),
    ("66 bytes refused said to be answered", "        mov word [bi_edd], 26\n", ""),
    ("a sector not read counted", "        je .rd                          ; the first start", "        nop                             ; the first start"),
    ("ignore recheck", "        cmp ax, bx\n        jne .discard", "        nop"),
)



def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--jobs", type=int, default=0)
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    source = sources()
    suite(assemble(source, args.nasm, work, "biosread"))

    def altered(item):
        index, (label, old, new) = item
        assert source.count(old) == 1, (label, old)
        binary = assemble(source.replace(old, new), args.nasm, work, "alter%d" % index)
        try:
            suite(binary)
        except (AssertionError, rm386.Stop) as exc:
            print("biosread: %s rejected (%s)" % (label, exc))
            return 0
        print("biosread: %s survived" % label)
        return 1

    results = altpar.run_ordered(altered, enumerate(ALTERATIONS), args.jobs or 1, suite="biosread")
    if any(results):
        return 1
    print("biosread: host cases passed, %d altered copies rejected" % len(ALTERATIONS))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError, subprocess.SubprocessError, rm386.Stop, rm386.Unsupported) as error:
        print("biosread: %s" % (error or type(error).__name__), file=sys.stderr)
        sys.exit(1)

