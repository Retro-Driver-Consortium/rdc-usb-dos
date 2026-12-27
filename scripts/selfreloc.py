#!/usr/bin/env python3
"""Make a linked Windows 3.x .386 relocate itself.

Windows' real-mode loader reads a device's object, page and fixup tables into one buffer
(39,740 bytes on Windows 3.0, 47,932 on 3.1), and nearly all of ours is fixup records.
This takes them out of the LE file, but for those of the device descriptor block, and
writes them as a table with a small routine that applies it, both into the part of the
last data object that is zeroed at Sys_Critical_Init (they cost no memory once that is
done). The descriptor's control procedure is the routine until the first message, which
puts the linked one back and goes on into it.

Run it on a finished image, after every check that reads the image's fixup records."""
import argparse
import hashlib
import re
import runpy
import struct
import subprocess
import tempfile
from pathlib import Path

PAGE = 4096
DDB_BYTES = 80
SHIPPED_LINE = "Shipped SHA-256: "
LIMITS = {"RDCUW30.386": 39740, "RDCUENH.386": 47932}
CONTROL_AT = 24             # DDB_Control_Proc's offset in the descriptor

STUB = r"""
bits 32
cpu 386
%define COUNT   {count}
start:  pushfd
        pushad
        cld
        call .here
.here:  pop ebp
        sub ebp, .here - start          ; EBP: this routine's linear address
        cmp byte [ebp + done - start], 0
        jne .restore
        lea esi, [ebp + table - start]
        mov ecx, COUNT
        jecxz .go
        xor eax, eax
        xor edx, edx
.sum:   rol eax, 1
        add eax, [esi + edx * 4]
        inc edx
        cmp edx, ecx
        jb .sum
        cmp eax, {checksum}
        jne .bad
.next:  lodsd
        mov edi, eax
        and edi, 00FFFFFFh              ; the site's offset in its object
        mov edx, eax
        shr edx, 24
        and edx, 3
        mov ebx, [ebp + bases - start + edx * 4]
        add edi, ebx                    ; EDI: the site; EBX: its object's base
        mov edx, eax
        shr edx, 26
        and edx, 3
        mov edx, [ebp + bases - start + edx * 4]
        test eax, 10000000h             ; self-relative: the two bases' difference
        jz .add
        sub edx, ebx
.add:   add [edi], edx
        loop .next
.go:    mov byte [ebp + done - start], 1      ; only once every site is written
.restore:
        mov eax, [ebp + linked - start]
        mov edi, [ebp + descriptor - start]
        mov [edi + 24], eax             ; DDB_Control_Proc: the linked one from now on
        mov [ebp + linked_jump - start], eax
        popad
        popfd
        jmp [cs:esp - 40]               ; replaced below
.bad:   mov esi, ebp
        add esi, said - start
.say:   lodsb
        test al, al
        jz .refuse
        out 0E9h, al
        jmp .say
.refuse:
        popad
        popfd
        stc                             ; the device does not load
        ret
said    db 'RDCUVXD: the relocation table is damaged; the driver is not loaded', 13, 10, 0
done    db 0
linked_jump dd 0
align 4, db 0
linked      dd 0                        ; fixed up by the loader: the linked control procedure
descriptor  dd 0                        ; fixed up: the descriptor
bases       dd 0, 0, 0, 0               ; fixed up: each object's base
align 4, db 0
table:
"""


def le32(data, at):
    return struct.unpack_from("<I", data, at)[0]


class Image:
    def __init__(self, data):
        self.data = bytearray(data)
        le = self.le = le32(data, 0x3C)
        if data[le:le + 2] != b"LE":
            raise SystemExit("not an LE image")
        if le32(data, le + 0x28) != PAGE:
            raise SystemExit("unexpected page size")
        self.objects = []
        table = le + le32(data, le + 0x40)
        for i in range(le32(data, le + 0x44)):
            size, base, flags, first, count, _ = struct.unpack_from("<6I", data, table + 24 * i)
            self.objects.append(dict(size=size, flags=flags, first=first - 1, count=count, row=table + 24 * i))
        total = le32(data, le + 0x14)
        last = le32(data, le + 0x2C)
        datapage = le32(data, le + 0x80)
        pagemap = le + le32(data, le + 0x48)
        for offset in (0x18, 0x1C):
            if le32(data, le + offset):
                raise SystemExit("the image has a real-mode or protected-mode start address")
        if any(le32(data, le + offset) for offset in (0x54, 0x74, 0x7C, 0x98, 0x9C)):
            raise SystemExit("resources, imports, page checksums or debug data, which the rewrite does not keep")
        if any(not o["flags"] & 0x40 or o["flags"] & 0x10 for o in self.objects):
            raise SystemExit("an object that is not preloaded, or discardable")
        for number in range(total):
            entry = data[pagemap + 4 * number:pagemap + 4 * number + 4]
            if int.from_bytes(entry[:3], "big") != number + 1 or entry[3]:
                raise SystemExit("pages out of order")
        if sum(o["count"] for o in self.objects) != total or \
                [o["first"] for o in self.objects] != [sum(x["count"] for x in self.objects[:i])
                                                        for i in range(len(self.objects))]:
            raise SystemExit("unexpected page layout")
        end = datapage + (total - 1) * PAGE + last
        self.pages = bytearray(data[datapage:end])
        for o in self.objects:
            start = o["first"] * PAGE
            o["data"] = bytearray(self.pages[start:start + o["count"] * PAGE])

    def fixups(self):
        """Every fixup as (source object, source offset, kind, target object, target offset)."""
        data, le = self.data, self.le
        table, records = le + le32(data, le + 0x68), le + le32(data, le + 0x6C)
        seen = {}
        for index, o in enumerate(self.objects):
            for page in range(o["count"]):
                number = o["first"] + page
                at = records + le32(data, table + 4 * number)
                end = records + le32(data, table + 4 * number + 4)
                while at < end:
                    kind, flags = data[at], data[at + 1]
                    at += 2
                    if kind & 0x0F not in (7, 8) or kind & 0xD0 or flags & ~0x50:
                        raise SystemExit("a fixup this tool does not handle: source %02X flags %02X" % (kind, flags))
                    if kind & 0x20:
                        sources, count = [], data[at]
                        at += 1
                    else:
                        count = None
                        sources = [struct.unpack_from("<h", data, at)[0]]
                        at += 2
                    if flags & 0x40:
                        obj = struct.unpack_from("<H", data, at)[0]
                        at += 2
                    else:
                        obj = data[at]
                        at += 1
                    wide = 4 if flags & 0x10 else 2
                    target = int.from_bytes(data[at:at + wide], "little")
                    at += wide
                    if count is not None:
                        sources = [struct.unpack_from("<h", data, at + 2 * n)[0] for n in range(count)]
                        at += 2 * count
                    if not 1 <= obj <= len(self.objects):
                        raise SystemExit("a fixup outside this image")
                    for source in sources:
                        # a site across a page boundary is listed on both pages
                        if not -3 <= source < PAGE:
                            raise SystemExit("a site that does not touch its page")
                        key, value = (index, page * PAGE + source), (kind & 0x0F, obj - 1, target)
                        if seen.setdefault(key, value) != value or key[1] < 0:
                            raise SystemExit("two records for one site disagree")
                if at != end:
                    raise SystemExit("a page's fixup records do not end with it")
        return [(obj, offset, *value) for (obj, offset), value in sorted(seen.items())]


def site_value(kind, source_offset, target_offset):
    return (target_offset if kind == 7 else target_offset - (source_offset + 4)) & 0xFFFFFFFF


def assemble(nasm, count, checksum, work):
    text = STUB.format(count=count, checksum="0%08Xh" % checksum)
    # the jump into the linked procedure, with every register and flag as VMM gave them
    text = text.replace("        jmp [cs:esp - 40]               ; replaced below\n",
                        "        call .there\n.there: xchg eax, [esp]\n"
                        "        mov eax, [eax + linked_jump - .there]\n        xchg eax, [esp]\n        ret\n")
    source, binary, listing = work / "stub.asm", work / "stub.bin", work / "stub.map"
    source.write_text("[map symbols %s]\n" % listing.as_posix() + text, encoding="ascii")
    subprocess.run([nasm, "-f", "bin", "-o", str(binary), str(source)], check=True)
    symbols = {}
    for line in listing.read_text(encoding="ascii").splitlines():
        parts = line.split()
        if len(parts) == 3 and all(c in "0123456789ABCDEFabcdef" for c in parts[0]):
            symbols[parts[2]] = int(parts[0], 16)
    return binary.read_bytes(), symbols


def rol_sum(entries):
    total = 0
    for entry in entries:
        total = ((total << 1 | total >> 31) + entry) & 0xFFFFFFFF
    return total


def fixup_record(source, obj, target):
    return struct.pack("<BBhBI", 7, 0x10, source, obj + 1, target)


def relocate_itself(data, nasm, work, bss=None, limit=None):
    """bss: (object, offset, size) of what Sys_Critical_Init zeroes, from the link map."""
    image = Image(data)
    if len(image.objects) > 4:
        raise SystemExit("more than four objects")
    fixups = image.fixups()
    # the descriptor: the object and offset of the export, its control slot fixed up
    le = image.le
    entry = le + le32(image.data, le + 0x5C)
    count, kind, obj = image.data[entry], image.data[entry + 1], struct.unpack_from("<H", image.data, entry + 2)[0]
    if count != 1 or kind != 3 or not 1 <= obj <= len(image.objects):
        raise SystemExit("unexpected entry table")
    ddb_object = obj - 1            # the data object, with the zeroed part; not always last
    ddb = le32(image.data, entry + 5)
    kept = [f for f in fixups if f[0] == ddb_object and ddb <= f[1] < ddb + DDB_BYTES]
    moved = [f for f in fixups if f not in kept]
    if any(f[2] != 7 for f in kept):
        raise SystemExit("a descriptor pointer that is not absolute")
    control = [f for f in kept if f[1] == ddb + CONTROL_AT]
    if len(control) != 1 or control[0][2] != 7:
        raise SystemExit("no control procedure in the descriptor")
    linked = control[0][3:5]

    site = image.objects[moved[0][0]]["first"] * PAGE + moved[0][1]
    entries = []
    for source_obj, offset, kind, target_obj, target in moved:
        if not 0 <= offset <= 0x00FFFFFF or offset + 4 > image.objects[source_obj]["count"] * PAGE:
            raise SystemExit("a site beyond the file's pages")
        image.objects[source_obj]["data"][offset:offset + 4] = struct.pack("<I", site_value(kind, offset, target))
        entries.append(offset | source_obj << 24 | target_obj << 26 | (0x10000000 if kind == 8 else 0))

    stub, symbols = assemble(nasm, len(entries), rol_sum(entries), work)
    if len(stub) != symbols["table"]:
        raise SystemExit("unexpected relocator layout")
    blob = stub + struct.pack("<%dI" % len(entries), *entries)

    # into the last object, past everything the file gives it: that part is zeroed later
    last = image.objects[ddb_object]
    used = len(last["data"])
    if ddb_object == len(image.objects) - 1:
        used = len(image.pages) - last["first"] * PAGE
    start = (max(used, bss[1] if bss else 0) + 15) & ~15
    end = start + len(blob)
    pages = (end + PAGE - 1) // PAGE
    if end > last["size"]:
        raise SystemExit("the relocator and its table do not fit in the data object")
    if bss is not None:
        number, first_byte, bytes_cleared = bss
        if number - 1 != ddb_object or start < first_byte or end > first_byte + bytes_cleared:
            raise SystemExit("the relocator and its table do not lie in what Sys_Critical_Init zeroes")
    last["data"] = last["data"][:used].ljust(used, b"\0") + bytes(start - used) + blob
    last["count"] = max(pages, last["count"])

    slots = [(symbols["linked"], linked[0], linked[1]), (symbols["descriptor"], ddb_object, ddb)]
    slots += [(symbols["bases"] + 4 * n, n, 0) for n in range(len(image.objects))]
    records = {}
    for source_obj, offset, kind, target_obj, target in kept:
        if offset == ddb + CONTROL_AT:
            target_obj, target = ddb_object, start
        records[(source_obj, offset)] = (target_obj, target)
    for at, target_obj, target in slots:
        records[(ddb_object, start + at)] = (target_obj, target)

    # the pages again, then the tables
    total = sum(o["count"] for o in image.objects)
    body = bytearray()
    for index, o in enumerate(image.objects):
        if index < len(image.objects) - 1:
            body += o["data"].ljust(o["count"] * PAGE, b"\0")
        else:
            body += o["data"]
    last_bytes = len(body) - (total - 1) * PAGE
    if not 0 < last_bytes <= PAGE:
        last_bytes = PAGE
        body = body.ljust(total * PAGE, b"\0")

    page_table, record_bytes = [0], bytearray()
    for index, o in enumerate(image.objects):
        for page in range(o["count"]):
            for (source_obj, offset), (target_obj, target) in sorted(records.items()):
                if source_obj != index:
                    continue
                # on every page the four bytes touch
                if offset < (page + 1) * PAGE and offset + 4 > page * PAGE:
                    record_bytes += fixup_record(offset - page * PAGE, target_obj, target)
            page_table.append(len(record_bytes))

    old = image.data
    object_table = le + le32(old, le + 0x40)
    pagemap_at = le32(old, le + 0x48)
    old_total = le32(old, le + 0x14)
    after_map = old[le + pagemap_at + 4 * old_total:le + le32(old, le + 0x68)]
    head = bytearray(old[:le + pagemap_at])
    for number in range(total):
        head += (number + 1).to_bytes(3, "big") + b"\0"
    head += after_map
    grown = 4 * (total - old_total)

    def put(offset, value):
        struct.pack_into("<I", head, le + offset, value)

    for offset in (0x50, 0x58, 0x5C):       # tables after the page map move with it
        if le32(old, le + offset) > pagemap_at:
            put(offset, le32(old, le + offset) + grown)
    first = 0
    for index, o in enumerate(image.objects):
        row = object_table + 24 * index
        struct.pack_into("<I", head, row, o["size"])
        struct.pack_into("<II", head, row + 12, first + 1, o["count"])
        first += o["count"]
    put(0x14, total)
    put(0x2C, last_bytes)
    preload = sum(o["count"] for o in image.objects if o["flags"] & 0x40)
    put(0x84, preload)

    imports_at, imports_proc = le32(old, le + 0x70), le32(old, le + 0x78)
    imports = old[le + imports_at:le + imports_proc + 1] if imports_at else b""
    fpage = len(head) - le
    put(0x68, fpage)
    head += struct.pack("<%dI" % len(page_table), *page_table)
    put(0x6C, len(head) - le)
    head += record_bytes
    if imports_at:
        put(0x70, len(head) - le)
        put(0x78, len(head) - le + imports_proc - imports_at)
        head += imports
    put(0x30, len(head) - le - fpage)
    put(0x38, fpage - le32(old, le + 0x40))      # the loader section ends where the fixups begin
    head += bytes(-len(head) % 512)
    datapage = len(head)
    put(0x80, datapage)
    out = head + body
    nonres, nonres_len = le32(old, le + 0x88), le32(old, le + 0x8C)
    if nonres:
        put_at = len(out)
        out += old[nonres:nonres + nonres_len]
        struct.pack_into("<I", out, le + 0x88, put_at)
    struct.pack_into("<HH", out, 2, len(out) % 512, (len(out) + 511) // 512)
    tables = datapage - le - 0xC4
    if limit is not None and tables > limit:
        raise SystemExit("the loader's tables are %d bytes, more than %d" % (tables, limit))
    return bytes(out), dict(site=site, records=records, blob=blob, slots=slots, fixups=len(fixups), kept=len(kept), moved=len(moved), start=start, tables=tables,
                            linked=linked, ddb=(ddb_object, ddb), stub=len(stub))


def loaded(data, bases):
    """The objects as the loader leaves them in memory at the given bases."""
    image = Image(data)
    memory = []
    for o in image.objects:
        memory.append(bytearray(o["data"][:o["size"]].ljust(o["size"], b"\0")))
    for source_obj, offset, kind, target_obj, target in image.fixups():
        value = bases[target_obj] + target
        if kind == 8:
            value -= bases[source_obj] + offset + 4
        struct.pack_into("<I", memory[source_obj], offset, value & 0xFFFFFFFF)
    return image, memory


def check(linked_data, made, facts):
    """The made file with its own table applied is what the loader made of the linked one."""
    bases = [0x80010000, 0x80400000, 0x80800000, 0x80C00000]
    want_image, want = loaded(linked_data, bases)
    got_image, got = loaded(made, bases)
    obj, start = facts["ddb"][0], facts["start"]
    blob = got[obj][start:]
    table_at = facts["stub"]
    for n in range(facts["moved"]):
        entry = struct.unpack_from("<I", blob, table_at + 4 * n)[0]
        offset, source, target = entry & 0x00FFFFFF, entry >> 24 & 3, entry >> 26 & 3
        value = struct.unpack_from("<I", got[source], offset)[0] + bases[target]
        if entry & 0x10000000:
            value -= bases[source]
        struct.pack_into("<I", got[source], offset, value & 0xFFFFFFFF)
    control = facts["ddb"][1] + CONTROL_AT
    if struct.unpack_from("<I", got[obj], control)[0] != bases[obj] + start:
        raise SystemExit("the descriptor does not enter the relocator")
    # the file holds the assembled routine and table, and its records say what was meant
    if bytes(Image(made).objects[obj]["data"][start:start + len(facts["blob"])]) != facts["blob"]:
        raise SystemExit("the file does not hold the routine and table")
    if any(kind != 7 for _, _, kind, _, _ in got_image.fixups()):
        raise SystemExit("a record of the file that is not an absolute address")
    inside = {(o, f): (t, v) for o, f, _, t, v in got_image.fixups()}
    if inside != facts["records"]:
        raise SystemExit("the file's records are not the ones meant")
    slot = facts["slots"]
    want_slots = [(facts["linked"][0], facts["linked"][1]), (obj, facts["ddb"][1])]
    want_slots += [(n, 0) for n in range(len(got))]
    for (at, *_), meant in zip(slot, want_slots):
        if inside.get((obj, start + at)) != meant:
            raise SystemExit("a slot of the routine is fixed up to something else")
    struct.pack_into("<I", got[obj], control, bases[facts["linked"][0]] + facts["linked"][1])
    for index, memory in enumerate(want):
        other = got[index][:len(memory)]
        if index == obj:                        # the relocator and table lie in cleared memory
            used = len(want_image.objects[index]["data"])
            if index == len(want_image.objects) - 1:
                used = len(want_image.pages) - want_image.objects[index]["first"] * PAGE
            if memory[used:].strip(b"\0") and any(memory[used:]):
                raise SystemExit("the linked image has bytes past its file pages")
            other = other[:start] + bytes(max(len(other) - start, 0))
        if bytes(other) != bytes(memory):
            at = next(i for i, (a, b) in enumerate(zip(other, memory)) if a != b)
            raise SystemExit("object %d differs from the linked image at %X" % (index + 1, at))


def self_test(data, made, facts):
    """Altered copies of the made file, each of which the check must refuse."""
    image = Image(made)
    obj, start = facts["ddb"][0], facts["start"]
    body = le32(made, le32(made, 0x3C) + 0x80)
    at = body + image.objects[obj]["first"] * PAGE + start
    cases = {"a table entry changed": at + facts["stub"], "the last entry changed":
             at + facts["stub"] + 4 * (facts["moved"] - 1), "the routine changed": at + 1,
             "a relocated site changed": body + facts["site"],
             # the first record's source byte: 7, an absolute address, to 8, self-relative
             "a record's kind changed": le32(made, 0x3C) + le32(made, le32(made, 0x3C) + 0x6C)}
    for name, offset in cases.items():
        altered = bytearray(made)
        altered[offset] ^= 0x0F if "kind" in name else 1
        try:
            check(data, bytes(altered), facts)
        except SystemExit:
            continue
        raise SystemExit("the check passes a file with " + name)
    print("self-test: %d altered copies refused" % len(cases), flush=True)


def loader_tables(data):
    """The bytes the real-mode loader reads: what stands between the header and the first page."""
    le = le32(data, 0x3C)
    return le32(data, le + 0x80) - le - 0xC4


def write_made(args, path, data, made):
    """The made file in its place, the checked link kept and named in the map beside it."""
    if args.keep:           # the checked link, for the release check of the made file
        args.keep.mkdir(parents=True, exist_ok=True)
        (args.keep / path.name).write_bytes(data)
        if args.map:
            with args.map.open("ab") as out:
                out.write(("%s%s\r\n" % (SHIPPED_LINE, hashlib.sha256(made).hexdigest())).encode("ascii"))
    target = args.out / path.name if args.out else path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(made)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nasm", required=True)
    parser.add_argument("images", type=Path, nargs="+")
    parser.add_argument("--self-test", action="store_true", help="altered copies must fail the check")
    parser.add_argument("--keep", type=Path, help="a folder for the linked files, the map naming the made one")
    parser.add_argument("--map", type=Path, help="the link map: routine and table must lie in the zeroed BSS")
    parser.add_argument("--limit", type=int, help="the most the loader's tables may take")
    parser.add_argument("--out", type=Path, help="a folder for the made files; else in place")
    args = parser.parse_args()
    for path in args.images:
        data = path.read_bytes()
        stub = runpy.run_path(str(Path(__file__).with_name("mkstub.py")))
        # a Windows 3.0 image runs behind a resident stub instead (record 0010, section 22.7)
        if path.name.upper().startswith("RDCUW30"):
            made = stub["convert"](path, data, args.nasm, test=args.self_test, limit=args.limit)
            write_made(args, path, data, made)
            continue
        with tempfile.TemporaryDirectory() as work:
            bss = None
            if args.map:
                found = re.search(r"^_BSS +BSS +DGROUP +([0-9a-f]+):([0-9a-f]+) +([0-9a-f]+)",
                                  args.map.read_text(encoding="ascii"), re.M | re.I)
                if not found:
                    raise SystemExit("%s: no BSS in the map" % args.map)
                bss = tuple(int(value, 16) for value in found.groups())
            made, facts = relocate_itself(data, args.nasm, Path(work), bss, args.limit)
        check(data, made, facts)
        if args.self_test:
            self_test(data, made, facts)
        write_made(args, path, data, made)
        print("%s: %d fixups, %d left to the loader, %d applied by the driver; loader tables %d bytes" %
              (path.name, facts["fixups"], facts["kept"], facts["moved"], facts["tables"]), flush=True)


if __name__ == "__main__":
    main()
