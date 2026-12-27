#!/usr/bin/env python3
"""Make a linked RDCUW30.386 run from pages of its own (design record 0010, section 22.7).

Windows 3.0 puts the objects of all VxDs into two areas of 1 MB, and with sound, cameras and
another large VxD there is no room left. In the file this writes, every linked object is
init-discardable, which Windows 3.0 loads outside those areas, without a fixup left to the
loader; a new resident object holds the device descriptor and the stub of
src/win386/rdcuvstub.asm, which takes pages with _PageAllocate, copies the objects there
and applies the fixups itself; their table is an init-discardable object too.

Run it on a finished image in place of scripts/selfreloc.py, after every check that reads
the image's fixup records; selfreloc.py does so for every Windows 3.0 image."""
import argparse
import hashlib
import runpy
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SELF = runpy.run_path(str(ROOT / "scripts/selfreloc.py"))
PAGE = 4096
DDB_BYTES = 80
CONTROL_AT, V86_AT, API_AT = 24, 28, 32
# rdcuvxd.c's rdcu_vxd_identity: the mark, the offer's offset in the resident segment, a pointer
# to the package
IDENTITY = b"RDCUSTUB"
INIT_FLAGS = 0x2073             # read, write, discardable, shared, preload, 32-bit
STUB_FLAGS = 0x2063             # the same without discardable: Windows 3.0's second area
DISCARDABLE = 0x0010
# Windows 3.0's second area as scripts/build-win386.py counts it, and what AUDIOWIN.386 and
# WINDISK.386 take of it.
ROOM, AUDIOWIN, WINDISK = 0xD2000, 0x49000, 0x0F000
# What one VxD's init-discardable objects were read to start at (record 0010, section 22.7).
INIT_MOST = 1008 * 1024
# The loader's buffer on Windows 3.0 for what stands between the header and the first page.
LOADER_TABLES = 39740


def le32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def pages_of(size):
    return (size + PAGE - 1) // PAGE


def rol_sum(entries):
    total = 0
    for entry in entries:
        total = ((total << 1 | total >> 31) + entry) & 0xFFFFFFFF
    return total


def parse_linked(data):
    """The linked image: its objects, fixups and descriptor."""
    image = SELF["Image"](data)
    if not 1 <= len(image.objects) <= 4:
        raise SystemExit("the stub's table has two bits for an object")
    fixups = image.fixups()
    le = image.le
    entry = le + le32(image.data, le + 0x5C)
    count, kind, number = image.data[entry], image.data[entry + 1], struct.unpack_from("<H", image.data, entry + 2)[0]
    if count != 1 or kind != 3 or not 1 <= number <= len(image.objects) or image.data[entry + 9]:
        raise SystemExit("unexpected entry table")
    ddb = (number - 1, le32(image.data, entry + 5))
    inside = {f[1] - ddb[1]: f for f in fixups if f[0] == ddb[0] and ddb[1] <= f[1] < ddb[1] + DDB_BYTES}
    if CONTROL_AT not in inside or set(inside) - {CONTROL_AT, API_AT} or any(f[2] != 7 for f in inside.values()):
        raise SystemExit("the descriptor has no control procedure, or a pointer the stub does not carry")
    control = inside[CONTROL_AT][3:5]
    api = inside[API_AT][3:5] if API_AT in inside else None
    start = image.objects[ddb[0]]["first"] * PAGE + ddb[1]
    descriptor = bytes(image.pages[start:start + DDB_BYTES])
    if len(descriptor) != DDB_BYTES or descriptor[V86_AT:V86_AT + 4] != bytes(4):
        raise SystemExit("the descriptor is not whole in the file, or has a V86 API")
    return image, fixups, descriptor, control, api


def contract_of(image, descriptor):
    """The contract version the image was linked at: after the pins that follow its
    descriptor (rdcuent.asm)."""
    at = image.pages.find(descriptor)
    return le32(image.pages, at + DDB_BYTES + 40)


def identity_of(image, fixups):
    """The offer's offset of the linked build, and where its package is: (object, offset)."""
    at = image.pages.find(IDENTITY)
    if at < 0 or image.pages.find(IDENTITY, at + 1) >= 0:
        raise SystemExit("the image does not hold its identity once")
    number = max(i for i, o in enumerate(image.objects) if o["first"] * PAGE <= at)
    pointer = at - image.objects[number]["first"] * PAGE + 12
    found = [(f[3], f[4]) for f in fixups if f[0] == number and f[1] == pointer and f[2] == 7]
    if len(found) != 1:
        raise SystemExit("the identity's pointer to the package has no fixup")
    return le32(image.pages, at + 8), found[0]


def package_of(image, where):
    return bytes(image.objects[where[0]]["data"][where[1]:where[1] + 32])


def include_text(descriptor, objects, entries, control, api, contract, offer):
    ddb = bytearray(descriptor)
    for at in (CONTROL_AT, API_AT):
        ddb[at:at + 4] = bytes(4)
    lines = ["STUB_OBJECTS equ %d" % len(objects),
             "STUB_PAGES equ %d" % sum(pages_of(o["size"]) for o in objects),
             "STUB_ENTRIES equ %d" % len(entries),
             "STUB_CHECKSUM equ 0%08Xh" % rol_sum(entries),
             "STUB_CONTROL equ 0%08Xh" % (control[0] << 24 | control[1]),
             "STUB_API equ 0%08Xh" % (api[0] << 24 | api[1] if api else 0),
             "STUB_CONTRACT equ %d" % contract,
             "STUB_OFFER equ %d" % offer,
             "%macro stub_ddb 0",
             "        db " + ", ".join(str(b) for b in ddb),
             "%endmacro",
             "%macro stub_rows 0"]
    offset = 0
    for o in objects:
        lines.append("        dd 0, %d, %d" % (o["used"], offset))
        offset += pages_of(o["size"]) * PAGE
    return "\r\n".join(lines + ["%endmacro", ""])


def assemble(nasm, include, work):
    (work / "rdcuvstub.inc").write_bytes(include.encode("ascii"))
    binary, listing, source = work / "stub.bin", work / "stub.map", work / "stub.asm"
    source.write_text("[map symbols %s]\n%%include \"rdcuvstub.asm\"\n" % listing.as_posix(), encoding="ascii")
    subprocess.run([str(nasm), "-f", "bin", "-DRDHO_CORE_SETTING_COUNT=12", "-I", str(work) + "/", "-I", str(ROOT / "src/win386") + "/",
                    "-I", str(ROOT / "src/include") + "/", "-o", str(binary), str(source)], check=True)
    symbols = {}
    for line in listing.read_text(encoding="ascii").splitlines():
        parts = line.split()
        if len(parts) == 3 and all(c in "0123456789ABCDEFabcdef" for c in parts[0]):
            symbols[parts[2]] = int(parts[0], 16)
    return binary.read_bytes(), symbols


def build_image(linked, objects, records):
    """An LE file of the given objects (flags, size, bytes), the last page partial, with the
    fixup records {(object, offset): (object, offset)} and the descriptor at the start of
    the last object. The MZ stub, header and names are the linked file's."""
    le = le32(linked, 0x3C)
    header = bytearray(linked[le:le + 0xC4])
    names_at = le32(linked, le + 0x58)
    entry_at = le32(linked, le + 0x5C)
    names = bytes(linked[le + names_at:le + entry_at])
    entries = bytearray(linked[le + entry_at:le + le32(linked, le + 0x68)])
    struct.pack_into("<H", entries, 2, len(objects))
    entries[4] |= 0x02
    struct.pack_into("<I", entries, 5, 0)
    imports_at, imports_proc = le32(linked, le + 0x70), le32(linked, le + 0x78)
    imports = bytes(linked[le + imports_at:le + imports_proc + 1]) if imports_at else b""

    table, pagemap, body = bytearray(), bytearray(), bytearray()
    page_table, record_bytes = [0], bytearray()
    number = 1
    for index, (flags, size, data) in enumerate(objects):
        count = pages_of(len(data))
        table += struct.pack("<6I", size, 0, flags, number, count, 0)
        last = index == len(objects) - 1
        body += data if last else data.ljust(count * PAGE, b"\0")
        for page in range(count):
            pagemap += number.to_bytes(3, "big") + b"\0"
            number += 1
            for (source, offset), (target_obj, target) in sorted(records.items()):
                if source == index and offset < (page + 1) * PAGE and offset + 4 > page * PAGE:
                    record_bytes += SELF["fixup_record"](offset - page * PAGE, target_obj, target)
            page_table.append(len(record_bytes))
    total = number - 1
    last_bytes = len(objects[-1][2]) - (pages_of(len(objects[-1][2])) - 1) * PAGE

    out = bytearray(linked[:le])
    position = 0xC4
    fields = {0x40: position, 0x44: len(objects)}
    position += len(table)
    fields[0x48] = position
    position += len(pagemap)
    fields[0x50] = fields[0x58] = position
    fields[0x54] = 0
    position += len(names)
    fields[0x5C] = position
    position += len(entries)
    fields[0x60] = fields[0x64] = 0
    fields[0x38] = position - 0xC4
    fields[0x68] = position
    fpt = struct.pack("<%dI" % len(page_table), *page_table)
    position += len(fpt)
    fields[0x6C] = position
    position += len(record_bytes)
    fields[0x70] = position if imports else 0
    fields[0x78] = position + imports_proc - imports_at if imports else 0
    position += len(imports)
    fields[0x30] = position - fields[0x68]
    fields[0x14] = total
    fields[0x2C] = last_bytes
    fields[0x84] = total
    datapage = le + position + (-(le + position) % 512)
    fields[0x80] = datapage
    nonres_at, nonres_len = le32(linked, le + 0x88), le32(linked, le + 0x8C)
    fields[0x88] = datapage + len(body) if nonres_at else 0
    for at, value in fields.items():
        struct.pack_into("<I", header, at, value)
    out += header + table + pagemap + names + entries + fpt + record_bytes + imports
    out += bytes(datapage - len(out))
    out += body
    if nonres_at:
        out += linked[nonres_at:nonres_at + nonres_len]
    struct.pack_into("<HH", out, 2, len(out) % 512, (len(out) + 511) // 512)
    return bytes(out)


def make(data, nasm, work, refuse=None, limit=None):
    """The stub image of a linked one. refuse, for a test alone: "pages" asks for more than
    there is, "table" damages the relocation table."""
    image, fixups, descriptor, control, api = parse_linked(data)
    last = len(image.objects) - 1
    objects = []
    for index, o in enumerate(image.objects):
        used = len(image.pages) - o["first"] * PAGE if index == last else o["count"] * PAGE
        used = min(used, o["size"])
        objects.append(dict(size=o["size"], used=used, data=bytearray(o["data"][:used].ljust(used, b"\0"))))
    entries, sites = [], []
    for source, offset, kind, target_obj, target in fixups:
        if not 0 <= offset <= 0x00FFFFFF or offset + 4 > objects[source]["used"]:
            raise SystemExit("a fixup site the file does not hold")
        struct.pack_into("<I", objects[source]["data"], offset, SELF["site_value"](kind, offset, target))
        entries.append(offset | source << 24 | target_obj << 26 | (0x10000000 if kind == 8 else 0))
        sites.append((source, offset))
    contract = contract_of(image, descriptor)
    if not 1 <= contract <= 0xFFFF:
        raise SystemExit("no contract version after the descriptor")
    offer, package = identity_of(image, fixups)
    include = include_text(descriptor, objects, entries, control, api, contract, offer)
    if refuse == "pages":
        include = include.replace("STUB_PAGES equ ", "STUB_PAGES equ 100000h + ")
    stub, symbols = assemble(nasm, include, work)
    table = struct.pack("<%dI" % len(entries), *entries)
    if refuse == "table":
        table = bytes([table[0] ^ 1]) + table[1:]

    n = len(objects)
    table_number, stub_number = n, n + 1
    records = {(stub_number, symbols["descriptor"] + CONTROL_AT): (stub_number, symbols["control"]),
               (stub_number, symbols["table_slot"]): (table_number, 0),
               (stub_number, symbols["package_slot"]): package}
    if api:
        records[(stub_number, symbols["descriptor"] + API_AT)] = (stub_number, symbols["api"])
    for index in range(n):
        records[(stub_number, symbols["stub_objects"] + 12 * index)] = (index, 0)
    # An object's virtual size is what the file holds of it: the rest is zero in our pages.
    out = [(INIT_FLAGS, o["used"], bytes(o["data"])) for o in objects]
    out.append((INIT_FLAGS, len(table), table))
    out.append((STUB_FLAGS, len(stub), stub))
    made = build_image(data, out, records)
    tables = le32(made, le32(made, 0x3C) + 0x80) - le32(made, 0x3C) - 0xC4
    most = LOADER_TABLES if limit is None else min(LOADER_TABLES, limit)
    if tables > most:
        raise SystemExit("the loader's tables are %d bytes, more than %d" % (tables, most))
    return made, dict(symbols=symbols, stub=stub, checksum=rol_sum(entries), entries=len(entries), site=sites[0], records=records,
                      tables=tables, sizes=[o["size"] for o in objects],
                      pages=sum(pages_of(o["size"]) for o in objects))


def loaded(data, bases):
    """The objects as the loader leaves them in memory at the given bases."""
    le = le32(data, 0x3C)
    table = le + le32(data, le + 0x40)
    datapage = le32(data, le + 0x80)
    pagemap = le + le32(data, le + 0x48)
    total = le32(data, le + 0x14)
    memory, firsts, flags = [], [], []
    for index in range(le32(data, le + 0x44)):
        size, _, flag, first, count, _ = struct.unpack_from("<6I", data, table + 24 * index)
        have = bytearray()
        for page in range(first - 1, first - 1 + count):
            entry = data[pagemap + 4 * page:pagemap + 4 * page + 4]
            number = int.from_bytes(entry[:3], "big")
            if not 1 <= number <= total or entry[3]:
                raise SystemExit("the page map names no page of the file")
            start = datapage + (number - 1) * PAGE
            have += data[start:start + (le32(data, le + 0x2C) if number == total else PAGE)]
        memory.append(bytearray(have[:size].ljust(size, b"\0")))
        firsts.append(first - 1)
        flags.append(flag)
    fpages, frecords = le + le32(data, le + 0x68), le + le32(data, le + 0x6C)
    for index, obj in enumerate(memory):
        count = struct.unpack_from("<I", data, table + 24 * index + 16)[0]
        for page in range(count):
            at = frecords + le32(data, fpages + 4 * (firsts[index] + page))
            end = frecords + le32(data, fpages + 4 * (firsts[index] + page) + 4)
            while at < end:
                kind, wide, source, target_obj, target = struct.unpack_from("<BBhBI", data, at)
                at += 9
                if kind != 7 or wide != 0x10:
                    raise SystemExit("a record of the file that is not an absolute address")
                offset = page * PAGE + source
                if offset >= 0:
                    struct.pack_into("<I", obj, offset, (bases[target_obj - 1] + target) & 0xFFFFFFFF)
    return memory, flags


def check(linked, made, facts):
    """What the stub leaves in its pages is what the loader makes of the linked file there."""
    image, fixups, descriptor, control, api = parse_linked(linked)
    n = len(image.objects)
    symbols = facts["symbols"]
    bases = [0x80300000 + 0x00200000 * i for i in range(n + 2)]
    memory, flags = loaded(made, bases)
    if len(memory) != n + 2 or any(not f & DISCARDABLE for f in flags[:-1]) or flags[-1] != STUB_FLAGS:
        raise SystemExit("an object is not discardable, or the stub is not alone resident")
    stub, table = memory[-1], memory[-2]
    stub_base = bases[n + 1]
    # the stub as assembled, but for the slots the loader fills
    filled = {offset for _, offset in facts["records"]}
    for at, byte in enumerate(facts["stub"]):
        if not any(offset <= at < offset + 4 for offset in filled) and stub[at] != byte:
            raise SystemExit("the stub is not the one assembled")
    le = le32(made, 0x3C)
    entry = le + le32(made, le + 0x5C)
    # the whole entry table: the linked one's, naming the stub's object at its start
    old = le32(linked, 0x3C)
    wanted = bytearray(linked[old + le32(linked, old + 0x5C):old + le32(linked, old + 0x68)])
    struct.pack_into("<H", wanted, 2, n + 2)
    wanted[4] |= 0x02
    struct.pack_into("<I", wanted, 5, 0)
    if made[entry:entry + len(wanted)] != wanted:
        raise SystemExit("the entry table does not name the stub's descriptor")
    name = bytes(descriptor[12:20])
    if bytes(stub[12:20]) != name or le32(stub, CONTROL_AT) != stub_base + symbols["control"] or \
            le32(stub, API_AT) != (stub_base + symbols["api"] if api else 0):
        raise SystemExit("the stub's descriptor differs")
    if le32(stub, symbols["table_slot"]) != bases[n]:
        raise SystemExit("the stub does not point to the table")
    offer, where = identity_of(image, fixups)
    package = package_of(image, where)
    if le32(stub, symbols["package_slot"]) != bases[where[0]] + where[1] or \
            bytes(memory[where[0]][where[1]:where[1] + len(package)]) != package:
        raise SystemExit("the stub does not point to the package")
    if made.count(package) != 1:        # rdcu-package.py's and rdcu-dist.py's release checks
        raise SystemExit("the made file does not hold the package once")
    pool, at = [], 0x81000000
    for index, obj in enumerate(image.objects):
        slot = symbols["stub_objects"] + 12 * index
        source, used, offset = struct.unpack_from("<III", stub, slot)
        if source != bases[index] or offset != sum((size + PAGE - 1) // PAGE for size in
                                                   [o["size"] for o in image.objects][:index]) * PAGE or \
                used != len(memory[index]):
            raise SystemExit("a row of the stub's object table differs")
        pool.append(at + offset)
    entries = [le32(table, 4 * i) for i in range(len(table) // 4)]
    if len(entries) != len(fixups):
        raise SystemExit("the table does not hold every fixup")
    if rol_sum(entries) != facts["checksum"]:
        raise SystemExit("the table's sum is not the one the stub asks for")
    want_pool = []
    for index, o in enumerate(image.objects):
        want_pool.append(memory[index][:].ljust(o["size"], b"\0"))
    for value in entries:
        offset, source, target = value & 0x00FFFFFF, value >> 24 & 3, value >> 26 & 3
        result = le32(want_pool[source], offset) + pool[target]
        if value & 0x10000000:
            result -= pool[source]
        struct.pack_into("<I", want_pool[source], offset, result & 0xFFFFFFFF)
    expected = [bytearray(o["data"][:o["size"]].ljust(o["size"], b"\0")) for o in image.objects]
    for source, offset, kind, target_obj, target in fixups:
        value = pool[target_obj] + target
        if kind == 8:
            value -= pool[source] + offset + 4
        struct.pack_into("<I", expected[source], offset, value & 0xFFFFFFFF)
    for index in range(n):
        if bytes(want_pool[index]) != bytes(expected[index]):
            first = next(i for i, (a, b) in enumerate(zip(want_pool[index], expected[index])) if a != b)
            raise SystemExit("object %d differs from the linked image at %X" % (index + 1, first))


def self_test(linked, made, facts):
    """Altered copies of the made file, each of which the check must refuse."""
    le = le32(made, 0x3C)
    table_row = le + le32(made, le + 0x40)
    count = le32(made, le + 0x44)
    datapage = le32(made, le + 0x80)

    def start_of(index):
        return datapage + (le32(made, table_row + 24 * index + 12) - 1) * PAGE

    site = start_of(facts["site"][0]) + facts["site"][1]
    stub = start_of(count - 1)
    cases = {"a table entry changed": (start_of(count - 2), 1),
             "the last table entry changed": (start_of(count - 2) + 4 * (facts["entries"] - 1), 1),
             "a relocated site changed": (site, 1),
             "the stub changed": (stub + facts["symbols"]["control"], 1),
             "the descriptor's name changed": (stub + 12, 1),
             "a linked object made resident": (table_row + 8, DISCARDABLE),
             "a record's target changed": (le + le32(made, le + 0x6C) + 5, 4),
             "a page map entry changed": (le + le32(made, le + 0x48) + 4 + 2, 1),
             "the entry table ended early": (le + le32(made, le + 0x5C), 1),
             "a bit of the table that moves nothing": (start_of(count - 2) + 4 * (facts["entries"] - 1) + 3, 0x20)}
    for name, (at, flip) in cases.items():
        altered = bytearray(made)
        altered[at] ^= flip
        try:
            check(linked, bytes(altered), facts)
        except SystemExit:
            continue
        raise SystemExit("the check passes a file with " + name)
    image, fixups = parse_linked(linked)[:2]
    try:
        check(linked, made + package_of(image, identity_of(image, fixups)[1]), facts)
    except SystemExit:
        print("self-test: %d altered copies refused" % (len(cases) + 1), flush=True)
        return
    raise SystemExit("the check passes a file with the package twice")


def check_room(name, made):
    """The second area's share of the resident object, alone and beside the two other VxDs, and
    the size of the init-discardable objects."""
    le = le32(made, 0x3C)
    table = le + le32(made, le + 0x40)
    resident = init = 0
    for index in range(le32(made, le + 0x44)):
        size, _, flags = struct.unpack_from("<3I", made, table + 24 * index)
        if flags & DISCARDABLE:
            init += pages_of(size) * PAGE
        else:
            resident += pages_of(size) * PAGE
    if init > INIT_MOST:
        raise SystemExit("%s: %d bytes of init-discardable objects, the most is %d" % (name, init, INIT_MOST))
    print("%s: %d bytes of init-discardable objects of %d" % (name, init, INIT_MOST), flush=True)
    for text, others in (("alone", 0), ("beside AUDIOWIN.386", AUDIOWIN), ("beside WINDISK.386", WINDISK),
                         ("beside AUDIOWIN.386 and WINDISK.386", AUDIOWIN + WINDISK)):
        if resident > ROOM - others:
            raise SystemExit("%s: %d bytes resident %s, the room is %d" % (name, resident, text, ROOM - others))
        print("%s: %d bytes resident %s of %d" % (name, resident, text, ROOM - others), flush=True)


def convert(path, data, nasm, test=False, refuse=None, limit=None):
    """The checked stub image of the linked bytes, and its figures."""
    with tempfile.TemporaryDirectory() as work:
        made, facts = make(data, nasm, Path(work), refuse, limit)
    if not refuse:
        check(data, made, facts)
        if test:
            self_test(data, made, facts)
    check_room(path.name, made)
    print("%s: resident stub: %d bytes stay, %d pages taken at the start, %d fixups, loader tables %d bytes" %
          (path.name, len(facts["stub"]), facts["pages"], facts["entries"], facts["tables"]), flush=True)
    return made


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("image", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--refuse", choices=("pages", "table"), help="a test image that cannot load")
    args = parser.parse_args()
    args.out.write_bytes(convert(args.image, args.image.read_bytes(), args.nasm, args.self_test, args.refuse))


if __name__ == "__main__":
    main()
