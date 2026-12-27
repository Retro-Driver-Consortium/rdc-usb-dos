#!/usr/bin/env python3
"""Check RDCUTRDO.EXE's file and conventional-memory budgets (record 0012).
The check counts direct calls and jumps to the allocator in the linked code.
It cannot see calls through pointers or distinguish bytes that only look like
a call or jump to the allocator, which can make a good build fail.
"""
import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

FILE_LIMIT = 65536
MEMORY_LIMIT = 131072
# PSP and MCBs for the program, workspace and far heap. The near heap
# grows DGROUP by resizing the program block, so it has no separate MCB.
DOS_OVERHEAD = 256 + 3 * 16


def paragraphs(size):
    return (size + 15) // 16 * 16


def mz_image(data):
    magic, tail, pages, _, header, minimum, maximum = struct.unpack_from("<7H", data)
    file_size = (pages - 1) * 512 + (tail or 512)
    if magic != 0x5A4D or tail >= 512 or file_size != len(data) or not 28 <= header * 16 <= file_size:
        raise ValueError("invalid MZ image size")
    if maximum < minimum:
        raise ValueError("MZ maximum allocation is below the minimum")
    return header, minimum, maximum


def address(link_map, name):
    symbol = re.search(r"^([0-9a-f]+):([0-9a-f]+)\*?\s+" + re.escape(name) + "$",
                       link_map, re.M | re.I)
    if not symbol:
        raise ValueError(f"missing {name} in link map")
    return int(symbol[1], 16), int(symbol[2], 16)


def check_startup_shrink(data, header, link_map):
    seg, off = address(link_map, "_cstart_")
    main_seg, main_off = address(link_map, "__CMain")
    psp_seg, psp = address(link_map, "__psp")
    top_seg, top = address(link_map, "__STACKTOP")
    low_seg, low = address(link_map, "__STACKLOW")
    mode_seg, mode = address(link_map, "__osmode")
    ss, sp, _, ip, cs = struct.unpack_from("<5H", data, 14)
    start = (header + seg) * 16 + off
    end = (header + main_seg) * 16 + main_off
    dgroup = (header + psp_seg) * 16
    if ((cs, ip) != (seg, off) or psp_seg != top_seg or psp_seg != low_seg or
            psp_seg != mode_seg or not 0 <= start < end <= len(data) or
            data[dgroup + mode:dgroup + mode + 1] != b"\0"):
        raise ValueError("unexpected Watcom DOS startup layout")

    # Follow the entry jump over the diagnostic strings. Watcom saves the
    # PSP (initial DS), builds SP from the linked stack base and initial SP,
    # then derives DX in paragraphs. The PSP's end word is only compared.
    code = data[start:end]
    if len(code) < 2 or code[0] != 0xEB or code[1] >= 128:
        raise ValueError("could not follow _cstart_ entry jump")
    body = 2 + code[1]
    count, = struct.unpack_from("<H", data, 6)
    table, = struct.unpack_from("<H", data, 24)
    last = table + 4 * count
    if not 28 <= table <= last <= header * 16 or (off + body + 2, seg) not in struct.iter_unpack(
            "<HH", data[table:last]):
        raise ValueError("missing relocation for _cstart_'s DGROUP segment")

    def word(value):
        return re.escape(struct.pack("<H", value))

    stack = (ss - psp_seg) * 16
    entry = re.match(
        rb"\xfb\xb9" + word(psp_seg) + rb"\x8e\xc1\xbb(?P<base>..)"
        rb"\x83\xc3\x0f\x80\xe3\xf0\x26\x89\x1e" + word(low) +
        rb"\x26\x8c\x1e" + word(psp) +
        rb"\x03\xdc\x83\xc3\x0f\x80\xe3\xf0\x8e\xd1\x8b\xe3"
        rb"\x26\x89\x1e" + word(top) + rb"\x8b\xd3(?:\xd1\xea){4}"
        rb"\x26\x80\x3e" + word(mode) +
        rb"\x00\x75\x3d\x8b\x0e\x02\x00\x8c\xc0\x2b\xc8"
        rb"\x3b\xd1\x72\x0b\xbb\x01\x00\xb8..\x8c\xca\xe9.."
        rb"\x8c\xc0\x8b\xda(?:\xd1\xe3){4}\x75\x03\xbb\xfe\xff\x26\x89\x1e.."
        rb"\x8b\xda\x03\xd8\x26\xa1" + word(psp) + rb"\x8e\xc0\x2b\xd8\xb4\x4a\xcd\x21",
        code[body:], re.S)
    # AX holds the DGROUP segment. BX = DX + DGROUP - PSP and ES = PSP
    # when DOS resizes the block. The original stack fits this allocation.
    if (entry is None or paragraphs(struct.unpack("<H", entry["base"])[0]) != stack or
            sp % 16 or not 0 < stack + sp < 65536):
        raise ValueError("could not verify _cstart_ shrinks the PSP block to the stack top")
    return ss * 16 + sp


def check_heap_disabled(data, header, link_map):
    main_seg, main_off = address(link_map, "main_")
    heap_seg, heap_off = address(link_map, "_heapenable_")
    flag_seg, flag_off = address(link_map, "___heap_enabled")
    main = (header + main_seg) * 16 + main_off
    heap = (header + heap_seg) * 16 + heap_off

    # Watcom large-model main saves registers and establishes its stack frame.
    # Its first call must clear AX and call _heapenable_ (PUSH CS, near CALL).
    # The optional MOV BX loads the stdout address ahead of the next call.
    entry = re.match(rb"[\x50-\x57]+\x89\xe5[\x50-\x57]*"
                     rb"(?:\x31\xc0|\xb8\x00\x00)(?:\xbb..)?\x0e(?:\x3e)?\xe8(..)",
                     data[main:main + 32], re.S)
    if entry is None or main_seg != heap_seg:
        raise ValueError("main does not disable CRT heap growth at entry")
    displacement, = struct.unpack("<h", entry[1])
    if ((main_off + entry.end() + displacement) & 0xFFFF) != heap_off:
        raise ValueError("main does not call _heapenable_ at entry")
    # The CRT routine saves AX in DX and stores it in the mapped growth flag.
    segment, offset = struct.pack("<H", flag_seg), struct.pack("<H", flag_off)
    setter = (b"\x52\x89\xc2\xb8" + segment + b"\x8e\xd8\xa1" + offset +
              b"\x89\x16" + offset + b"\x5a\xcb")
    if data[heap:heap + len(setter)] != setter:
        raise ValueError("_heapenable_ does not set the expected CRT growth flag")


def allocation_sites(data, header, link_map, target):
    # WLINK keeps CODE contributions in the map. In other segments these
    # byte patterns could be data. Watcom's far routine is reached by a
    # far call or jump, or a near call with an explicit saved CS.
    segments = re.findall(r"^\S+\s+CODE\s+\S+\s+([0-9a-f]+):([0-9a-f]+)\s+([0-9a-f]+)$",
                          link_map, re.M | re.I)
    if not segments:
        raise ValueError("missing linked CODE segments")
    call = rb"\x0e(?:\x3e)?\xe8(?P<rel>..)|\xe9(?P<jump>..)|[\x9a\xea](?P<far>....)"
    for seg, off, size in ([int(field, 16) for field in row] for row in segments):
        start = (header + seg) * 16 + off
        if not header * 16 <= start <= start + size <= len(data):
            raise ValueError("linked CODE segment lies outside the image")
        # Look ahead so an overlapping byte pattern cannot hide a candidate.
        for match in re.finditer(rb"(?=" + call + rb")", data[start:start + size], re.S):
            if match["far"] is not None:
                dest_off, dest_seg = struct.unpack("<HH", match["far"])
            else:
                operand = "rel" if match["rel"] is not None else "jump"
                relative, = struct.unpack("<h", match[operand])
                dest_seg, dest_off = seg, (off + match.end(operand) + relative) & 0xFFFF
            if (dest_seg, dest_off) == target:
                yield start + match.start()


def linked_workspace(data, header, link_map):
    main_seg, main_off = address(link_map, "main_")
    alloc_seg, alloc_off = address(link_map, "_dos_allocmem_")
    main = (header + main_seg) * 16 + main_off
    # Watcom passes paragraphs in AX and the address of the segment result in
    # CX:BX. Verify the entry-point allocation and its resolved call target.
    # WLINK can shorten the far call to PUSH CS / CALL and pad with NOP.
    setup = rb"\x8d\x5e.\xb8(?P<paras>..)\x8c\xd1"
    call = rb"(?P<site>\x0e(?:\x3e)?\xe8(?P<rel>..)(?:\x90)?|\x9a(?P<far>....))"
    requests = []
    sites = list(allocation_sites(data, header, link_map, (alloc_seg, alloc_off)))
    for match in re.finditer(setup + call + rb"\x85\xc0", data[main:main + 256], re.S):
        if match["rel"] is not None:
            relative, = struct.unpack("<h", match["rel"])
            target = (main_seg, (main_off + match.end("rel") + relative) & 0xFFFF)
        else:
            off, seg = struct.unpack("<HH", match["far"])
            target = (seg, off)
        if target == (alloc_seg, alloc_off):
            paras, = struct.unpack("<H", match["paras"])
            requests.append((main + match.start("site"), paras))
    if len(requests) != 1 or not requests[0][1]:
        raise ValueError("could not verify main's linked _dos_allocmem request")
    if sites != [requests[0][0]]:
        raise ValueError(f"expected one linked _dos_allocmem site, found {len(sites)}")
    return requests[0][1] * 16


def measure(data, link_map):
    header, minimum, _ = mz_image(data)
    load = check_startup_shrink(data, header, link_map)
    check_heap_disabled(data, header, link_map)
    seg, off = address(link_map, "__amblksiz")
    offset = (header + seg) * 16 + off
    chunk, = struct.unpack_from("<H", data, offset)
    if chunk < 2048 or chunk % 16:
        raise ValueError("unexpected Watcom heap chunk size")

    image = paragraphs(len(data) - header * 16)
    if not image <= load <= image + minimum * 16:
        raise ValueError("startup stack lies outside the MZ allocation limits")
    dynamic = linked_workspace(data, header, link_map)
    # The linked CRT initializes the standard streams and argv before main.
    # Count one chunk in each arena. Main disables further heap growth.
    heap = 2 * chunk
    peak = load + dynamic + heap + DOS_OVERHEAD
    return len(data), load, dynamic, heap, peak


def over_budget(file_size, peak):
    return file_size > FILE_LIMIT or peak > MEMORY_LIMIT


def self_test():
    # The old MZ footprint and 32 KB call buffer fit only without the CRT heaps.
    data = bytearray(65512)
    struct.pack_into("<7H", data, 0, 0x5A4D, 488, 128, 1, 56, 2077, 0xFFFF)
    link_map = ("test_TEXT CODE AUTO 0000:0000 00000300\n0001:0010      __amblksiz\n0000:0000      main_\n"
                "0000:0040      _heapenable_\n0002:0010      ___heap_enabled\n"
                "0000:0140      _dos_allocmem_\n0000:0200      _cstart_\n"
                "0000:0300      __CMain\n0f00:0026      __psp\n"
                "0f00:002a      __osmode\n0f00:002c      __STACKLOW\n"
                "0f00:002e      __STACKTOP\n")
    image = 56 * 16
    entry = bytes.fromhex("55 89 e5 31 c0 0e 3e e8 36 00")
    data[image:image + len(entry)] = entry
    setter = bytes.fromhex("52 89 c2 b8 02 00 8e d8 a1 10 00 89 16 10 00 5a cb")
    data[image + 64:image + 64 + len(setter)] = setter
    grown = bytearray(data)
    # A real _heapenable(1) call loads AX with one instead of clearing it.
    changed_entry = bytes.fromhex("55 89 e5 b8 01 00 0e 3e e8 35 00")
    grown[image:image + len(changed_entry)] = changed_entry
    try:
        check_heap_disabled(grown, 56, link_map)
    except ValueError:
        enabled_rejected = True
    else:
        enabled_rejected = False
    struct.pack_into("<H", data, 56 * 16 + 32, 8192)
    request = bytes.fromhex("8d 5e fc b8 00 08 8c d1 0e e8 54 00 90 85 c0")
    data[image + 0xE0:image + 0xE0 + len(request)] = request
    struct.pack_into("<6H", data, 14, 0x15E4, 0x2000, 0, 0x200, 0, 0x20)
    struct.pack_into("<2H", data, 0x20, 0x204, 0)
    startup = bytes.fromhex(
        "eb 00 fb b9 00 0f 8e c1 bb 40 6e 83 c3 0f 80 e3 f0 26 89 1e 2c 00"
        " 26 8c 1e 26 00 03 dc 83 c3 0f 80 e3 f0 8e d1 8b e3 26 89 1e 2e 00"
        " 8b d3 d1 ea d1 ea d1 ea d1 ea 26 80 3e 2a 00 00 75 3d 8b 0e 02 00"
        " 8c c0 2b c8 3b d1 72 0b bb 01 00 b8 00 00 8c ca e9 00 00"
        " 8c c0 8b da d1 e3 d1 e3 d1 e3 d1 e3 75 03 bb fe ff 26 89 1e 24 00"
        " 8b da 03 d8 26 a1 26 00 8e c0 2b d8 b4 4a cd 21")
    data[image + 0x200:image + 0x200 + len(startup)] = startup
    file_size, load, dynamic, heap, peak = measure(data, link_map)
    # Remove the resize, change its segment, or use the block size in CX.
    shrink_checks = []
    for original, replacement in (("cd 21", "90 90"), ("8e c0 2b d8", "8e c1 2b d8"),
                                  ("8b da 03 d8", "8b d9 03 d8")):
        altered = data.replace(bytes.fromhex(original), bytes.fromhex(replacement), 1)
        try:
            measure(altered, link_map)
        except ValueError as exc:
            shrink_checks.append(("shrinks the PSP block" in str(exc), True))
        else:
            shrink_checks.append((False, True))
    struct.pack_into("<H", data, image + 0xE4, 1536)
    struct.pack_into("<H", data, 56 * 16 + 32, 2048)
    _, _, _, _, small_peak = measure(data, link_map)
    checks = [
        (enabled_rejected, True),
        (load, 97856),
        (heap, 16384),
        (peak, 147312),
        (over_budget(file_size, load + dynamic + DOS_OVERHEAD), False),
        (over_budget(file_size, peak), True),
        (small_peak, 126832),
        (over_budget(file_size, small_peak), False),
        (over_budget(65537, small_peak), True),
    ] + shrink_checks
    # Grow the synthetic image to the file cap and one byte past it, with the
    # small workspace and heap, so only the file budget can decide.
    for size, expected in ((65536, 0), (65537, 1)):
        data.extend(bytes(size - len(data)))
        struct.pack_into("<2H", data, 2, size % 512, (size + 511) // 512)
        file_size, _, _, _, peak = measure(data, link_map)
        with TemporaryDirectory() as work:
            exe, map_file = Path(work) / "rdcuinfo.exe", Path(work) / "rdcuinfo.map"
            exe.write_bytes(data)
            map_file.write_text(link_map, encoding="ascii")
            result = subprocess.run([sys.executable, "-I", "-B", str(Path(__file__).resolve()),
                                     str(exe), str(map_file)], stdout=subprocess.PIPE)
        checks.append((file_size == size and peak <= MEMORY_LIMIT and
                       result.stdout.startswith(b"RDCUTRDO.EXE: ") and
                       result.returncode == expected, True))
    failures = sum(actual != expected for actual, expected in checks)
    print(f"RDCUTRDO budget self-test: {len(checks)} checks, {failures} failures")
    return int(bool(failures))


def link_altered(source, altered_source, response, case):
    work = response.resolve().parent / case
    work.mkdir(exist_ok=True)
    altered = work / source.name
    altered.write_bytes(altered_source)
    obj = work / (source.stem + ".obj")
    subprocess.run(["wcc", "-q", "-ml", "-bt=dos", "-ox", "-os", "-s", "-wx", "-we",
                    f"-I{source.parent.parent / 'include'}", f"-I{source.parent}",
                    f"-fo={obj}", str(altered)], cwd=work, check=True)

    exe, link_map = work / "rdcuinfo.exe", work / "rdcuinfo.map"
    lines = response.read_text(encoding="ascii").splitlines()
    # Reuse the production link inputs and options, substituting only this object.
    baseline_exe = None
    replaced = 0
    for i, line in enumerate(lines):
        if line.startswith("name "):
            baseline_exe = Path(line[5:])
            lines[i] = f"name {exe}"
        elif line.startswith("option "):
            lines[i] = re.sub(r"map=.*", lambda _: f"map={link_map}", line)
        elif line.startswith("file ") and Path(line[5:]).name == obj.name:
            lines[i] = f"file {obj}"
            replaced += 1
    if baseline_exe is None or replaced != 1:
        raise ValueError("link response needs the executable and one object to replace")
    link = work / response.name
    link.write_bytes(("\r\n".join(lines) + "\r\n").encode("ascii"))
    subprocess.run(["wlink", f"@{link}"], cwd=work, check=True)
    return baseline_exe, exe, link_map


def test_allocation(source, response):
    source = source.resolve()
    original = source.read_bytes()
    request = b"_dos_allocmem(RDCUTRDO_DOS_ALLOC / 16, &seg)"
    if original.count(request) != 1:
        raise ValueError("could not alter the workspace request")
    baseline_exe, exe, link_map = link_altered(
        source, original.replace(request, request.replace(b" / 16", b" / 16 + 512")),
        response, "alloc-altered")
    baseline_map = response.with_suffix(".map")
    command = [sys.executable, "-I", "-B", str(Path(__file__).resolve())]
    # Both runs must reach the production budget comparison.
    original_check = subprocess.run(command + [str(baseline_exe), str(baseline_map)],
                                    stdout=subprocess.PIPE)
    altered_check = subprocess.run(command + [str(exe), str(link_map)], stdout=subprocess.PIPE)
    file_size, _, dynamic, _, peak = measure(exe.read_bytes(), link_map.read_text(encoding="ascii"))
    _, _, baseline, _, baseline_peak = measure(
        baseline_exe.read_bytes(), baseline_map.read_text(encoding="ascii"))
    passed = (original_check.returncode == 0 and altered_check.returncode == 1 and
              all(result.stdout.startswith(b"RDCUTRDO.EXE: ")
                  for result in (original_check, altered_check)) and
              dynamic == baseline + 8192 and file_size <= FILE_LIMIT and
              baseline_peak <= MEMORY_LIMIT < peak)
    print(f"RDCUTRDO larger workspace: {baseline:,} to {dynamic:,} bytes, "
          f"{peak:,} bytes after startup")

    # Put a small second allocation in another unit. The extra paragraph
    # would still fit the budget, so only the call-site check can reject it.
    camera = source.with_name("rdcucamt.c")
    original = camera.read_bytes()
    marker = b"    *stop_status = RDCU_E_OK;"
    if original.count(marker) != 1:
        raise ValueError("could not add the camera helper's allocation")
    extra = (b"    unsigned segment;\r\n"
             b"    if (_dos_allocmem(1, &segment)) return CT_NOMEM;\r\n")
    _, exe, link_map = link_altered(
        camera, b"#include <dos.h>\r\n" + original.replace(marker, extra + marker),
        response, "alloc-extra")
    result = subprocess.run(command + [str(exe), str(link_map)], capture_output=True)
    extra_rejected = (result.returncode == 1 and
                      b"expected one linked _dos_allocmem site, found 2" in result.stderr)
    if not extra_rejected:
        print((result.stdout + result.stderr).decode("ascii", "replace"), end="")
    failures = int(not passed) + int(not extra_rejected)
    print(f"RDCUTRDO linked workspace: 2 altered builds, {failures} failures")
    return int(bool(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, nargs="?")
    parser.add_argument("link_map", type=Path, nargs="?")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--test-allocation", nargs=2, type=Path, metavar=("SOURCE", "RESPONSE"))
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if args.test_allocation:
        try:
            return test_allocation(*args.test_allocation)
        except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as exc:
            parser.exit(1, f"RDCUTRDO linked workspace: {exc}\n")
    if not (args.exe and args.link_map):
        parser.error("exe and link map are required")
    try:
        file_size, load, dynamic, heap, peak = measure(
            args.exe.read_bytes(), args.link_map.read_text(encoding="ascii"))
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"RDCUTRDO budget check: {exc}\n")

    print(f"RDCUTRDO.EXE: {file_size:,}/{FILE_LIMIT:,} file bytes, "
          f"{peak:,}/{MEMORY_LIMIT:,} bytes after startup "
          f"({load:,} program through stack + {dynamic:,} workspace + {heap:,} CRT heap + {DOS_OVERHEAD} DOS overhead)")
    return int(over_budget(file_size, peak))


if __name__ == "__main__":
    raise SystemExit(main())
