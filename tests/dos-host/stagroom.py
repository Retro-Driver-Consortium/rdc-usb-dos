#!/usr/bin/env python3
"""Check the INIT staging placement model against the assembled reservation."""

import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from shellapi import (
    AX, BX, CX, DX, SI, CS, DS, ES, SP, SS, HmaCpu, Stop, assemble_shell, near, pointer_call, run,
    Unsupported, fixture_cpu, serial_front_cases, shell_interrupt,
)

REPO = Path(__file__).resolve().parents[2]


class StatusWriteOutsideAllocation(Exception):
    pass


class TemplateWriteOnStack(Exception):
    pass


def cases(retained, scratch, size, status_size, code_size=0):
    pad = (retained + 15) & ~15
    # Each load and limit is paragraph aligned, as in a DOS INIT packet.
    # DOS holds the whole image below 1 MiB during INIT, so the highest
    # load ends the image at 1 MiB and the block stays inside it.
    top = (0x100000 - size) & ~15
    cases = (
        ("conventional", 0x20000, retained, 0xa0000, None, 0, 0x20000 + pad),
        ("conventional exact", 0x20000, retained, 0x21000 + pad, None, 0, 0x20000 + pad),
        ("status exact", 0x20000, retained, 0x21000 + pad + code_size + status_size, None, 0, 0x20000 + pad),
        ("status short", 0x20000, retained, 0x20ff0 + pad + code_size + status_size, None, 0, 0x20000 + pad),
        ("conventional below EMS frame", 0x20000, retained, 0xa0000,
         0x9000, 0, 0x20000 + pad),
        ("conventional short", 0x20000, retained, 0x20ff0 + pad, None, 0, 0),
        ("A0000 exact", 0x9f000 - pad, retained, 0xa0000, None, 0, 0x9f000),
        ("A0000 status exact", 0x9f000 - code_size - status_size - pad, retained,
         0xa1000, None, 0, 0x9f000 - code_size - status_size),
        ("A0000 status over", 0x9f010 - code_size - status_size - pad, retained,
         0xa1000, None, 0, 0x9f010 - code_size - status_size),
        ("A0000 over", 0x9f010 - pad, retained, 0xa0010, None, 0, 0),
        ("UMB retained shell exact", 0xc8000, retained, 0xc9000 + pad, None, 0, 0xc8000 + pad),
        ("UMB retained shell short", 0xc8000, retained, 0xc8ff0 + pad, None, 0, 0),
        ("EMS touch below", 0xcf000 - pad, retained, 0xf0000, 0xd000, 0, 0xcf000),
        ("EMS overlap from below", 0xcf010 - pad, retained, 0xf0000, 0xd000, 0, 0),
        ("EMS overlap from above", 0xdfff0 - pad, retained, 0xf8000, 0xd000, 0, 0),
        ("EMS touch above", 0xe0000 - pad, retained, 0xf8000, 0xd000, 0, 0xe0000),
        ("EMS frame unknown", 0xc8000, retained, 0xf0000, -1, 0, 0),
        ("image ends at 1 MiB", top, retained, 0x100000, None, 0, top + pad),
        ("INIT limit inside the block at 1 MiB", top, retained, top + pad + 0xff0, None, 0, 0),
        ("aliased INIT limit", 0x20000, retained, 0x100010, None, 0, 0),
        ("missing INIT limit", 0x20000, retained, 0, None, 0, 0),
        ("status enters scratch", 0x20000, (scratch & ~15) - 4096,
         0xa0000, None, 0, 0x20000 + (scratch & ~15) - 4096),
        ("end enters scratch", 0x20000, scratch - 0xff0, 0xa0000, None, 0, 0),
        ("CODE above EMS frame", 0xe0000 - pad, retained, 0xf8000,
         0xd000, 0, 0xe0000),
        ("CODE UMB start exact", 0xa0000, retained, 0xa1000 + pad + code_size,
         None, 0, 0xa0000 + pad),
        ("CODE UMB exact", 0xc8000, retained, 0xc9000 + pad + code_size,
         None, 0, 0xc8000 + pad),
        ("CODE UMB short", 0xc8000, retained, 0xc8ff0 + pad + code_size,
         None, 0, 0xc8000 + pad),
        ("CODE EMS touch", 0xcf000 - pad - code_size, retained, 0xf0000,
         0xd000, 0, 0xcf000 - code_size),
        ("CODE EMS overlap", 0xcf010 - pad - code_size, retained, 0xf0000,
         0xd000, 0, 0xcf010 - code_size),
        ("CODE conventional exact", 0x9f000 - pad - code_size, retained, 0xa1000,
         None, 0, 0x9f000 - code_size),
        ("CODE conventional cap", 0x9f010 - pad - code_size, retained, 0xa1000,
         None, 0, 0x9f010 - code_size),
        ("CODE ends before scratch", 0x20000, (scratch & ~15) - 4096 - code_size,
         0xa0000, None, 0, 0x20000 + (scratch & ~15) - 4096 - code_size),
        ("CODE starts before scratch", 0x20000, (scratch & ~15) - 4096 - code_size + 16,
         0xa0000, None, 0, 0x20000 + (scratch & ~15) - 4096 - code_size + 16),
        ("NOSER", 0x20000, retained, 0xa0000, None, 0x20, 0),
        ("Windows only", 0x20000, retained, 0xa0000, None, 8, 0),
    )
    return tuple(case for case in cases if code_size or not case[0].startswith("CODE "))


def check_template_backup(binary, symbols, load=0x2000, through_reads=False, kbc_status=0x1C):
    """kbc_status is what port 64h reads in the keyboard controller check, which runs past the
    entry point: a controller's status byte, or FFh where none answers and INIT must end."""
    cpu = fixture_cpu(binary)
    cpu.s[CS] = cpu.s[DS] = cpu.s[ES] = cpu.s[SS] = load
    base = load << 4
    cpu.mem[base:base + len(binary)] = binary
    cpu.stops[load, 0xffff] = "returned"
    top = symbols["rq_stack_top"]
    cpu.r[SP] = top - 80
    first, end = (symbols[key] for key in ("s14_code_template", "s14_code_end"))
    mbrbuf = symbols["mbrbuf"]
    stack = bytes(range(80))
    cpu.mem[base + top - len(stack):base + top] = stack
    cpu.stops[cpu.s[CS], symbols["do_init.templates_restored"]] = "returned"
    cpu.ip = symbols["do_init.realmode"]
    step = cpu.step

    def step_load():
        if cpu.ip in (symbols["load_core"], symbols["setup_pm"]):
            # The fallback reads and page-table writes borrow all of mbrbuf.
            cpu.mem[base + mbrbuf:base + mbrbuf + 4096] = bytes(4096)
            cpu.cf = 0
            cpu.ip = cpu.pop(16)
        elif cpu.ip == symbols["callcore"]:
            event = cpu.mem[base + symbols["ini_io"]]
            assert mixer_reads == [], "mixer before late replay"
            events.append(event)
            if event == 3:
                at = base + symbols["ini_text"]
                cpu.mem[at:at + 22] = b" /SPEED:180" + bytes(11)
            cpu.put(AX, 32, 0)
            cpu.ip = cpu.pop(16)
        elif cpu.ip == symbols["rdcu_timed"]:
            if cpu.get(BX, 32) == 20:  # scratch selection and recheck on a high load
                assert cpu.get(AX, 32) == 2
                cpu.put(AX, 32, borrowed >> 4)
            else:
                struct.pack_into("<I", cpu.mem, base + symbols["bi_next"], 0xffffffff)
            cpu.ip = cpu.pop(16)
        elif cpu.ip == symbols["print"] and kbc_status == 0xFF:
            said.append(cpu.get(DX, 16))
            cpu.ip = cpu.pop(16)
        else:
            at = cpu.lin(CS, cpu.ip)
            # The firmware here has no ACPI tables, so the check asks port 64h, with port
            # 80h for its pauses.  Port 60h is not read, and any other port stays refused.
            if cpu.mem[at] == 0xE4 and cpu.mem[at + 1] in (0x64, 0x80):
                reads.append(cpu.mem[at + 1])
                cpu.put(AX, 8, kbc_status if cpu.mem[at + 1] == 0x64 else 0xFF)
                cpu.ip += 2
            else:
                step()

    reads, said = [], []
    write = cpu.wr

    def watch_stack(seg, off, bits, value):
        if base + top - len(stack) <= cpu.lin(seg, off) < base + top:
            raise TemplateWriteOnStack
        write(seg, off, bits, value)

    cpu.step = step_load
    cpu.wr = watch_stack
    if kbc_status == 0xFF:
        # the line, then init_fail: the load ends, nothing loaded
        cpu.stops[load, symbols["init_fail"]] = "returned"
        run(cpu)
        return (cpu.ip == symbols["init_fail"] and said == [symbols["msg_nokbc"]] and
                reads.count(0x64) == 32)
    try:
        run(cpu)
    except TemplateWriteOnStack:
        return False
    if reads != [0x64]:                 # a controller that answers is asked once
        return False
    sound = (cpu.r[SP] == top - len(stack) and
             cpu.mem[base + top - len(stack):base + top] == stack and
             cpu.mem[base + first:base + end] == binary[first:end])
    if not sound or not through_reads:
        return sound
    walk, walk_end = (symbols[key] for key in ("s14_template", "s14_template_end"))
    assert cpu.mem[base + walk:base + walk_end] == binary[walk:walk_end]

    # Use the restored templates through both DOS reads and a BIOS sector read.
    # The mixer consumes its entire span and the BIOS then borrows mbrbuf.
    backup_start = symbols["s14_code_backup"] - 1
    for index, marker in enumerate((first - 1, end, walk - 1, walk_end, backup_start)):
        cpu.mem[base + marker] = 0xa0 + index
    regions = [(first - 1, end + 1), (walk - 1, walk_end + 1), (backup_start, mbrbuf)]
    snapshots = [bytes(cpu.mem[base + lo:base + hi]) for lo, hi in regions]
    handles, ini_reads, mixer_reads, bios_reads, events = [], [], [], [], []
    borrowed = 0x70000
    original_sector = bytes(range(256)) * 2
    cpu.mem[borrowed:borrowed + 512] = original_sector
    sector = borrowed if load >= 0xa000 else base + mbrbuf
    settings = b"[RdcUsb]\nRdcUsbDosPointerSpeed=180\n"

    def dos(machine):
        fn = machine.get(AX, 16) >> 8
        machine.cf = 0
        address = machine.lin(DS, machine.get(DX, 16))
        if fn == 0x30:
            machine.put(BX, 16, 0xfd00)  # FreeDOS has no drive data table list.
        elif fn == 0x19:
            machine.put(AX, 8, 2)
        elif fn == 0x47:
            address = machine.lin(DS, machine.get(SI, 16))
            machine.mem[address] = 0
        elif fn == 0x3d:
            path = bytes(machine.mem[address:machine.mem.index(0, address)])
            handle = 7 if path.endswith(b"RDCUSBD.INI") else 8
            handles.append(handle)
            machine.put(AX, 16, handle)
        elif fn == 0x3f:
            if handles[-1] == 7:
                data = settings if not ini_reads else b""
                ini_reads.append(len(data))
            else:
                size = machine.get(CX, 16)
                assert address == base + symbols["settbuf"] and address + size <= base + first
                mixer_reads.append(1)
                data = bytes([0xa7]) * size
                assert address <= base + backup_start and address + size >= base + mbrbuf
                snapshots[-1] = bytes([0xa7]) * (mbrbuf - backup_start)
                if address + size == base + first:
                    snapshots[0] = b"\xa7" + snapshots[0][1:]
            machine.mem[address:address + len(data)] = data
            machine.put(AX, 16, len(data))
        else:
            assert fn in (0x3e, 0x33), fn

    def bios(machine):
        ah = machine.get(AX, 16) >> 8
        machine.cf = int(ah != 8 and ah != 2)
        if ah == 8:
            machine.put(CX, 16, 0x010f)
            machine.put(DX, 16, 0x0101)
        elif ah == 2:
            address = machine.lin(ES, machine.get(BX, 16))
            assert address == sector
            machine.mem[address:address + 512] = bytes(512)
            bios_reads.append(address)

    cpu.s[SS] = 0x4000
    struct.pack_into("<I", cpu.mem, base + symbols["drv_lin"], base)
    struct.pack_into("<I", cpu.mem, base + symbols["ini_options"], 0x500)
    cpu.mem[0x500] = 0
    at = base + symbols["ini_path"]
    cpu.mem[at:at + 12] = b"RDCUSBD.INI\0"
    cpu.mem[base + symbols["quiet"]] = 1
    cpu.ints.update({0x21: dos, 0x13: bios, 0x2f: lambda m: m.s.__setitem__(ES, 0)})
    cpu.wr = write
    for name in ("rdcu_ini_late", "rdcu_sett_load", "rdcu_biosdisks"):
        near(cpu, symbols[name])
        for (lo, hi), expected in zip(regions, snapshots):
            actual = cpu.mem[base + lo:base + hi]
            assert actual == expected, (name, hex(lo), next(
                (hex(lo + i), a, b) for i, (a, b) in enumerate(zip(actual, expected)) if a != b))
    assert ini_reads == [len(settings), 0] and events == [0, 1, 3, 4]
    assert mixer_reads == [1] and bios_reads == [sector]
    assert cpu.mem[borrowed:borrowed + 512] == original_sector
    assert cpu.mem[base + mbrbuf:base + mbrbuf + 512] == bytes(512)
    assert cpu.mem[base + symbols["p_mspeed"]] == 90
    return True


def check(binary, symbols, ports, capable=True, only=None):
    entry, res_end, drv_lin, p_own = (symbols[key] for key in
                                      ("init_break", "res_end", "drv_lin", "p_own"))
    stage_seg = symbols.get("stage_seg")
    status_seg = symbols.get("ser_rx_status_seg")
    status_size = ports * 512
    code_ptr = symbols.get("s14_code_ptr")
    code_template = symbols.get("s14_code_template")
    code_ready = symbols.get("s14_code_ready")
    code_size = ((symbols["s14_code_end"] - code_template + 15) & ~15
                 if code_template is not None else 0)
    walk_ptr = symbols.get("s14_walk_ptr")
    ceiling = symbols.get("s14_ceiling")
    template = symbols.get("s14_template")
    template_size = symbols["s14_template_end"] - template if template is not None else 0
    retained, = struct.unpack_from("<H", binary, res_end)
    assert retained == symbols["irq_part"]
    assert symbols["mbrbuf"] + 4096 <= symbols["initbuf"] < 65536
    failures = []
    for name, load, retained, limit, frame, switches, expected in cases(retained, symbols.get("init_reserve", symbols["mbrbuf"]),
                                                                        len(binary), status_size, code_size):
        if only and name != only.split(":")[0]:
            continue
        if not stage_seg:
            expected = 0
        code = expected + 4096 if expected and code_size else 0
        if code and (code + code_size > min(limit, load + symbols["init_reserve"]) or
                     (load < 0xa0000 < code + code_size) or
                     (frame and code < (frame << 4) + 0x10000 and
                      (frame << 4) < code + code_size)):
            code = 0
        status = expected + 4096 + (code_size if code else 0) if expected and capable else 0
        if status and (status + status_size > min(limit, load + symbols["init_reserve"]) or
                       (load < 0xa0000 < status + status_size) or
                       (frame and status < (frame << 4) + 0x10000 and
                        (frame << 4) < status + status_size)):
            status = 0
        cpu = HmaCpu()
        cpu.limit = 20000

        cpu.s[SS] = 0x4000
        cpu.r[4] = 0x1000
        cpu.s[ES] = 0x3000
        cpu.put(BX, 16, 0x70)
        request = cpu.lin(ES, 0x70)
        start = load
        cpu.s[CS] = cpu.s[DS] = start >> 4
        cpu.stops[cpu.s[CS], symbols["init_ret"]] = "returned"
        cpu.stops[cpu.s[CS], 0xFFFF] = "returned"
        cpu.mem[start:start + len(binary)] = binary
        if status:
            cpu.mem[status:status + status_size] = bytes([0xA5]) * status_size
        struct.pack_into("<H", cpu.mem, start + res_end, retained)
        struct.pack_into("<I", cpu.mem, start + drv_lin, load)
        struct.pack_into("<II", cpu.mem, start + symbols["api_shell_lo"], load, load + retained)
        cpu.mem[start + p_own] = switches
        if capable:
            cpu.mem[start + symbols["ser_area"] + 5] |= 2
        if ceiling is not None:
            struct.pack_into("<H", cpu.mem, start + ceiling, 0xa000)
        lim_seg = min(limit >> 4, 0xffff)
        struct.pack_into("<HH", cpu.mem, request + 14, limit - (lim_seg << 4), lim_seg)

        def vector(machine):
            assert machine.get(AX, 16) == 0x3567
            machine.s[ES] = 0x5000 if frame is not None else 0
            machine.put(BX, 16, 0x1234 if frame is not None else 0)

        def page_frame(machine):
            assert machine.get(AX, 16) == 0x4100
            machine.put(AX, 16, 0x8400 if frame == -1 else 0)
            machine.put(BX, 16, frame or 0)

        cpu.ints.update({0x21: vector, 0x67: page_frame})
        cpu.mem[0x5000a:0x50012] = b"EMMXXXX0"

        def result_end():
            off, seg = struct.unpack_from("<HH", cpu.mem, request + 14)
            return (seg << 4) + off

        published = []
        code_published = []
        code_copied = []
        status_published = []
        write = cpu.wr

        def watch(seg, off, bits, value):
            if (expected and not status and bits == 16 and
                    cpu.s[seg] << 4 == expected + 4096 and off < status_size):
                raise StatusWriteOutsideAllocation
            if code_ptr and cpu.lin(seg, off) == start + code_ptr + 2 and value:
                code_published.append(value << 4)
            if code_ready is not None and cpu.lin(seg, off) == start + code_ready and value:
                target = (struct.unpack_from("<H", cpu.mem, start + code_ptr + 2)[0] << 4)
                extent = symbols["s14_code_end"] - code_template
                code_copied.append((target, bytes(cpu.mem[target:target + extent])))
            if stage_seg and cpu.lin(seg, off) == start + stage_seg and value:
                ready = code_ready is not None and cpu.mem[start + code_ready]
                published.append((result_end(), bool(ready)))
            if status_seg is not None and cpu.lin(seg, off) == start + status_seg and value:
                status_published.append((result_end(), bytes(cpu.mem[status:status + status_size])))
            write(seg, off, bits, value)

        cpu.wr = watch
        if code_ptr:
            struct.pack_into("<HH", cpu.mem, start + symbols["reqptr"], 0x70, 0x3000)
            near(cpu, symbols["init_code_plan"])
        cpu.ip = entry
        try:
            run(cpu)
        except StatusWriteOutsideAllocation:
            failures.append(name)
            continue
        assert struct.unpack_from("<H", cpu.mem, request + 3)[0] == 0x0100
        want_end = (status + status_size if status else
                    code + code_size if code else
                    expected + 4096 if expected else load + retained)
        actual = struct.unpack_from("<H", cpu.mem, start + stage_seg)[0] << 4 if stage_seg else 0
        wrong = (actual != expected or result_end() != want_end
                 or published != ([(want_end, bool(code))] if expected else []))
        if status_seg is not None:
            actual_status = struct.unpack_from("<H", cpu.mem, start + status_seg)[0] << 4
            wrong |= actual_status != status
            wrong |= status_published != ([(want_end, bytes(status_size))] if status else [])
        if code_ptr:
            wrong |= code_published != ([code] if code else [])
            extent = symbols["s14_code_end"] - code_template
            template_bytes = binary[code_template:code_template + extent]
            wrong |= code_copied != ([(code, template_bytes)] if code else [])
            if code:
                wrong |= cpu.mem[code:code + extent] != template_bytes
        if walk_ptr is not None:
            target, segment = struct.unpack_from("<HH", cpu.mem, start + walk_ptr)
            wrong |= target != 0xca0 or segment != expected >> 4
            if expected:
                if frame is not None and 0 < frame < 0xa000:
                    wrong |= struct.unpack_from("<H", cpu.mem, start + ceiling)[0] != frame
                tail = expected + target
                wrong |= cpu.mem[tail:tail + template_size] != binary[template:template + template_size]
        if wrong:
            failures.append(name)
        assert cpu.s[ES] == 0x3000 and cpu.get(BX, 16) == 0x70, name
        assert struct.unpack_from("<H", cpu.mem, start + res_end)[0] == retained, name
        if expected:
            hi, = struct.unpack_from("<I", cpu.mem, start + symbols["api_shell_hi"])
            denied = True
            if load == 0x20000:
                struct.pack_into("<H", cpu.mem, 0x413, 640)
                cpu.stops[0x5000, 0x100] = "returned"
                cpu.ptr_entries = tuple(symbols[key] for key in ("rdcu_api", "api_req", "api_ptr"))
                try:
                    addresses = [(expected >> 4, 0xca0)]
                    if code:
                        addresses += [(code >> 4, 0), ((code + code_size - 16) >> 4, 15)]
                    for addr in addresses:
                        for marker in (0x5054, 0):
                            ax, before, after = pointer_call(
                                cpu, request=addr, payload=b"", marker=marker,
                                write_request=False, unread=("request",))
                            denied &= ax == 9 and before == after
                except (AssertionError, Stop):
                    denied = False
            if hi != want_end or not denied:
                failures.append(name + ": caller bound excludes walk and CODE")
        if code_ptr and switches and not wrong:
            # DOS can reuse the discarded serial tail immediately after INIT.
            first, end = (symbols[key] for key in ("ser_part", "ser_area_end"))
            struct.pack_into("<H", cpu.mem, start + res_end, first)
            forgotten = bytes([0xCC]) * (end - first)
            cpu.mem[start + first:start + end] = forgotten
            cpu.stops[0x5000, 0x100] = "returned"
            cpu.mem[0x50200] = 0xCF
            for vector in ("old08", "old2f"):
                struct.pack_into("<HH", cpu.mem, start + symbols[vector], 0x200, 0x5000)
            for vector, handler, ax in ((8, "int08", 0), (0x2F, "rdcu_int2f", 0x1605),
                                        (0x2F, "rdcu_int2f", 0x1606)):
                cpu.set_flags_word(0x202)
                try:
                    shell_interrupt(cpu, symbols, vector, handler, ax=ax, dx=1)
                except (AssertionError, Stop, Unsupported):
                    failures.append(name + ": entered discarded serial tail")
                    break
            if cpu.mem[start + first:start + end] != forgotten:
                failures.append(name + ": changed discarded serial tail")
        if code_ptr and not code and load == 0x20000 and not wrong:
            cpu.stops[0x5000, 0x100] = "returned"
            cpu.ptr_entries = tuple(symbols[key] for key in ("rdcu_api", "api_req", "api_ptr"))
            segment = (expected >> 4) if expected else 0x3000
            planned, = struct.unpack_from("<H", cpu.mem, start + code_ptr + 2)
            if planned:
                # The planned CODE paragraphs stay DOS memory when INIT does not reserve them.
                cpu.mem[planned << 4:(planned << 4) + code_size] = bytes([0xCC]) * code_size
            try:
                ax, before, after = pointer_call(
                    cpu, fn=0x83, args=(0, 3, 0), payload=bytes(96), request=(segment, 0),
                    buf=(segment << 16) | 32, marker=0, fields=(0xABCD, 0x87654321, 0),
                    unread=("payload",))
                reply = bytearray(before)
                if expected:
                    struct.pack_into("<H", reply, 2, 1)
                    struct.pack_into("<I", reply, 20, 0)
                assert ax == (1 if expected else 9) and after == reply
                assert not cpu.enabled_during_call
            except (AssertionError, Stop):
                failures.append(name + ": XFER refusal")
    return failures


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--nasm", required=True)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--obj", required=True, type=Path)
    parser.add_argument("--contract", required=True)
    parser.add_argument("--settings-count", type=int, required=True)
    args = parser.parse_args()
    dos = REPO / "src/dos"
    source = (dos / "rdcustg.inc").read_text(encoding="ascii")
    serial = (dos / "rdcui14.inc").read_text(encoding="ascii")
    init = (dos / "rdcuinit.inc").read_text(encoding="ascii")
    driver = (dos / "rdcudos.asm").read_text(encoding="ascii")
    args.work.mkdir(parents=True, exist_ok=True)
    altered = (
        ("INIT end ignored", "        cmp edx, ecx\n        ja .refuse\n", "",
         "conventional short"),
        ("EMS overlap ignored", "        jb .refuse                       ; staging base before frame end", "",
         "EMS overlap from above"),
        ("resident end not extended", "        mov [es:bx+0Eh], di\n", "", "conventional"),
        ("caller bound omits reservation", "        mov [api_shell_hi], edx",
         "        mov edx, [api_shell_hi]\n        mov [api_shell_hi], edx",
         "conventional: caller bound excludes walk and CODE"),
        ("stage published before resident end", "        mov [stage_seg], ax\n", "",
         "conventional"),
        ("status cap ignored", "        cmp edx, ebp\n        ja .stage_fallback\n", "",
         "A0000 status over"),
        ("status scratch cap ignored", "        cmp ecx, init_reserve\n        ja .stage_fallback\n", "",
         "status enters scratch"),
        ("status published before initialization", "        mov es, di\n        xor di, di\n        push ax",
         "        mov [ser_rx_status_seg], di\n        mov es, di\n        xor di, di\n        push ax",
         "conventional"),
        ("stage starts inside the shell", "        add eax, [drv_lin]\n",
         "        sub eax, 16\n        add eax, [drv_lin]\n",
         "CODE UMB start exact"),
        ("CODE ceiling ignored", "        cmp esi, ebp\n        ja .short\n", "",
         "CODE UMB short"),
        ("CODE EMS ceiling ignored", "        cmp esi, ebp\n        ja .short\n", "",
         "CODE EMS overlap"),
        ("CODE conventional ceiling ignored", "        cmp esi, ebp\n        ja .short\n", "",
         "CODE conventional cap"),
        ("CODE scratch ceiling ignored", "        cmp ecx, init_reserve\n        ja .short\n", "",
         "CODE starts before scratch"),
        ("CODE pointer published without space", "        jc .out\n        shr eax, 4\n",
         "        shr eax, 4\n", "CODE UMB short"),
        ("CODE copy skipped", "        mov cx, S14_CODE_BYTES\n        rep movsb\n",
         "", "conventional"),
        ("CODE marked ready before copy", "        mov cx, S14_CODE_BYTES\n        rep movsb\n",
         "        mov byte [s14_code_ready], 1\n        mov cx, S14_CODE_BYTES\n        rep movsb\n",
         "conventional"),
        ("CODE omitted from caller bound",
         "        mov [api_shell_hi], edx",
         "        movzx edx, ax\n        shl edx, 4\n        add edx, 4096\n        mov [api_shell_hi], edx",
         "conventional: caller bound excludes walk and CODE"),
    )
    with tempfile.TemporaryDirectory(dir=args.work) as temp:
        for ports in (2,):       # the four-port variant is not held (record 0002, section 4.50)
            assert serial.count("SER_N           equ 2") == 1
            staged = serial.replace("SER_N           equ 2", "SER_N           equ %d" % ports)
            for abi in (0, 1):
                work = Path(temp, "%d-%d" % (ports, abi))
                work.mkdir()
                (work / "rdcui14.inc").write_text(staged, encoding="ascii")
                shell, labels = assemble_shell(args, work, abi)
                if abi:
                    assert 65536 - labels["initbuf"] >= 512, (ports, labels["initbuf"])
                    assert 65536 - len(shell) >= 1024
                    print("stagroom: %d ports shell %d bytes through initbuf, room %d, CODE %d bytes"
                          % (ports, labels["initbuf"], 65536 - labels["initbuf"],
                             labels["s14_code_end"] - labels["s14_code_template"]))
                assert labels["bd_save"] == labels["settbuf"] + 512
                assert labels["bd_save"] + 512 <= labels["mbrbuf"]
                assert not (failures := check(shell, labels, ports)), failures
                if abi:
                    for segment in (0x2000, 0xc800):
                        assert check_template_backup(shell, labels, segment, through_reads=True), "CODE backup uses live INIT stack"
                    assert check_template_backup(shell, labels, kbc_status=0xFF), "no controller: INIT does not end"
                    assert not check(shell, labels, ports, capable=False)
                    errors = [error for error in serial_front_cases(shell, labels, abi,
                                                                    stage=0xc800, high_only=True) if error]
                    assert not errors, errors
            for label, file, text, old, new, guard in (
                # 16 bytes past the floor, whatever room the shell has (record 0002, section 4.50)
                ("shell below room floor", "rdcudos.asm", driver, "initbuf:",
                 "times %d db 0\ninitbuf:" % (65536 - 1024 - labels["initbuf"] + 16),
                 "        times -((initbuf - $$ > 65536"),
                ("INI buffer enters live CODE template", "rdcuinit.inc", init,
                 "INI_DIAGS_OFF   equ INI_WINDOW_SIZE + INI_LINE_MAX + 2",
                 "INI_DIAGS_OFF   equ INI_WINDOW_SIZE + INI_LINE_MAX + 2 + 32",
                 "        times -((INI_DIAGS_OFF +"),
                ("save area in mbrbuf", "rdcudos.asm", driver,
                 "bd_save         equ settbuf + 512",
                 "bd_save equ settbuf + SETT_MAX - SETT_MBR_SHARE",
                 "                times -((bd_save + 512"),
            ):
                work = Path(temp, "%d-%s" % (ports, label))
                work.mkdir()
                (work / "rdcui14.inc").write_text(staged, encoding="ascii")
                assert text.count(old) == 1, label
                altered_source = text.replace(old, new)
                (work / file).write_text(altered_source, encoding="ascii")
                line, = [i for i, source_line in enumerate(altered_source.splitlines(), 1)
                         if source_line.startswith(guard)]
                result = subprocess.run([args.nasm, "-f", "bin", "-DRDCU_API_V09=1",
                                         "-DRDCU_CONTRACT=" + args.contract,
                                         f"-DRDHO_CORE_SETTING_COUNT={args.settings_count}",
                                         *("-I" + str(path) + "/" for path in
                                           (work, dos, REPO / "src/include", args.obj)),
                                         "-o", str(work / "bad.sys"),
                                         str(work / file if file.endswith(".asm") else dos / "rdcudos.asm")],
                                        capture_output=True, text=True)
                assert result.returncode and "error: TIMES value -1 is negative" in result.stderr
                assert f"{file}:{line}:" in result.stderr, result.stderr
                print("stagroom: %d ports rejected %s" % (ports, label))
            # CODE runs at another segment and the shell never runs its copy source:
            # moving the template inside mbrbuf may change only INIT's copy addresses.
            work = Path(temp, "%d-moved-code" % ports)
            work.mkdir()
            (work / "rdcui14.inc").write_text(staged, encoding="ascii")
            pad = '                times 512 db 0\n%include "rdcuscod.inc"\n'
            assert driver.count(pad) == 1
            moved_source = work / "rdcudos.asm"
            moved_source.write_text(driver.replace(pad, pad.replace("512", "528")), encoding="ascii")
            moved, moved_labels = assemble_shell(args, work, 1, source=moved_source)
            first, end = labels["s14_code_template"], labels["s14_code_end"]
            assert labels["s14_code_front"] == first, "CODE entry is not at offset 0"
            assert moved_labels["s14_code_template"] == first + 16
            assert len(moved) == len(shell)
            retained_end = labels["irq_part"]
            sources = [at for at in range(labels["mbrbuf"] - 1)
                       if struct.unpack_from("<H", shell, at)[0] == first and
                       struct.unpack_from("<H", moved, at)[0] == first + 16]
            assert sources and min(sources) >= retained_end, "resident code names the CODE source"
            allowed = {at + k for at in sources for k in (0, 1)}
            assert all(shell[at] == moved[at] or at in allowed for at in range(labels["mbrbuf"]))
            assert moved[first + 16:end + 16] == shell[first:end], "CODE depends on its INIT address"
            assert moved[end + 16:] == shell[end + 16:]
            print("stagroom: %d ports CODE independent of its copy source" % ports)
            work = Path(temp, "%d-live-stack" % ports)
            work.mkdir()
            (work / "rdcui14.inc").write_text(staged, encoding="ascii")
            bad_source = work / "rdcudos.asm"
            bad_driver = driver
            for register in ("di", "si"):
                old = "        mov %s, s14_code_backup\n" % register
                assert bad_driver.count(old) == 1
                bad_driver = bad_driver.replace(old, "        mov %s, rq_stack\n" % register)
            bad_source.write_text(bad_driver, encoding="ascii")
            binary, labels = assemble_shell(args, work, 1, source=bad_source)
            assert not check_template_backup(binary, labels), "CODE backup clobbers the live stack"
            print("stagroom: %d ports rejected CODE backup on the live stack" % ports)

            for number, (label, old, new, expected) in enumerate(altered):
                assert source.count(old) == 1, label
                copy = source.replace(old, new)
                if label == "stage published before resident end":
                    field = ".copy:  push es"
                    copy = copy.replace(field, field + "\n        push eax\n"
                                        "        shr eax, 4\n        mov [stage_seg], ax\n        pop eax")
                work = Path(temp, "%d-alt%d" % (ports, number))
                work.mkdir()
                (work / "rdcui14.inc").write_text(staged, encoding="ascii")
                (work / "rdcustg.inc").write_text(copy, encoding="ascii")
                binary, labels = assemble_shell(args, work, 1)
                failures = check(binary, labels, ports, only=expected)
                assert expected in failures, (label, failures)
                print("stagroom: %d ports rejected %s" % (ports, label))
    print("stagroom: linked two-port INIT, discovery and PORTS")


if __name__ == "__main__":
    main()
