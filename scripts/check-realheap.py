#!/usr/bin/env python3
"""check-realheap.py - no Windows program links the C runtime's far heap without
keeping it in place in real mode (src/wintools/rdcurmh.c).

The runtime grows a far heap segment with GlobalReAlloc and goes on with the
segment it had; in Windows' real mode the block can move away from under it.
Every .EXE and .DRV in the images' folder must be the output, by its whole path,
of one link file below the other folders, with a map that names it as its image.  Where the map shows __GrowSeg_, the map must give
___win_realloc_flags, the value the growth uses, to the module rdcurmh.obj, and
the image must hold zero there.  The images known to use the far heap must show
it: a map that does not is not theirs.

    python check-realheap.py --self-test
    python check-realheap.py --images OUTDIR OBJDIR [OBJDIR...]
"""
import argparse
import os
from pathlib import Path
import re
import struct
import sys
import tempfile

GROW = re.compile(r"\b__GrowSeg_\b")
FLAGS = "___win_realloc_flags"
USERS = ("SETUP.EXE", "RDCUCAM.EXE", "RDCUMIX.EXE", "RDCUTR12.EXE", "RDCUTR16.EXE")


def symbol_of(maptext, symbol):
    """(the module under whose heading the map lists symbol, segment, offset), or None"""
    module = None
    for line in maptext.splitlines():
        if line.startswith("Module:"):
            module = line[7:].strip()
            continue
        m = re.match(r"([0-9a-fA-F]{4}):([0-9a-fA-F]+)[*+]?\s+%s\s*$" % re.escape(symbol), line)
        if m:
            return module, int(m[1], 16), int(m[2], 16)
    return None


def ours(module):
    """the module is the object rdcurmh.obj itself"""
    path = (module or "").rsplit("(", 1)[0]
    return re.split(r"[\\/]", path)[-1].lower() == "rdcurmh.obj"


def ne_dword(image, segment, offset):
    """the four bytes the NE image loads at segment:offset: from the file, or zero
    where they lie in the segment's part with no file data"""
    ne = struct.unpack_from("<I", image, 0x3C)[0]
    if image[ne:ne + 2] != b"NE":
        raise ValueError("not an NE image")
    count, table, shift = (struct.unpack_from("<H", image, ne + at)[0] for at in (0x1C, 0x22, 0x32))
    if not 1 <= segment <= count:
        raise ValueError("no segment %d" % segment)
    sector, length, _, loaded = struct.unpack_from("<HHHH", image, ne + table + 8 * (segment - 1))
    length = (length or 0x10000) if sector else 0
    loaded = loaded or 0x10000
    # DGROUP's zeroed data may lie past the minimum allocation by the module's
    # local heap and stack; the loader adds those
    if segment == struct.unpack_from("<H", image, ne + 0x0E)[0]:
        loaded += sum(struct.unpack_from("<HH", image, ne + 0x10))
    if offset + 4 > max(length, loaded):
        raise ValueError("offset %04x lies outside segment %d" % (offset, segment))
    start = (sector << shift) + offset
    stored = max(0, min(4, length - offset))
    data = image[start:start + stored]
    if len(data) != stored:
        raise ValueError("the image ends inside segment %d" % segment)
    return int.from_bytes(data.ljust(4, b"\0"), "little")


def same(path, base):
    """a path as written in a link file or map, made comparable"""
    path = Path(path.strip().strip("'"))
    return os.path.normcase(os.path.realpath(path if path.is_absolute() else base / path))


def link_files(folders):
    """the 16-bit Windows links: output path -> list of (link file, map path or None)"""
    links = {}
    for folder in folders:
        for lnk in sorted(Path(folder).rglob("*.lnk")):
            windows, name, mapfile = False, None, None
            for line in lnk.read_text("latin-1").splitlines():
                words = line.split()
                low = [w.lower().rstrip(",") for w in words]
                if low[:2] in (["system", "windows"], ["format", "windows"]) and "vxd" not in low:
                    windows = True
                if low[:1] == ["name"] and len(words) > 1:
                    name = same(line.strip()[4:], lnk.parent)
                for m in re.finditer(r"(?i)\bmap\s*=\s*([^,]+)", line):
                    mapfile = lnk.parent / m[1].strip()
            if windows and name:
                links.setdefault(name, []).append((lnk, mapfile))
    return links


def check(images, folders, users=USERS):
    """(images looked at, those with the far heap, faults)"""
    seen, heap, faults = 0, 0, []
    links = link_files(folders)
    for path in sorted(Path(images).iterdir()):
        name = path.name.upper()
        if not name.endswith((".EXE", ".DRV")):
            continue
        seen += 1
        found = links.get(same(str(path.resolve()), path.parent), [])
        if len(found) > 1:
            faults.append("%s: %d link files write it (%s)" % (name, len(found), ", ".join(x[0].name for x in found)))
            continue
        mapfile = found[0][1] if found else None
        if mapfile is None or not mapfile.is_file():
            faults.append("%s: no Windows link file with a map, so its far heap cannot be checked" % name)
            continue
        text = mapfile.read_text("latin-1")
        image = re.search(r"(?m)^Executable Image:\s*(.+?)\s*$", text)
        if not image or same(image[1], mapfile.parent) != same(str(path.resolve()), path.parent):
            faults.append("%s: its link file's map is not this image's (%s)" % (name, image[1] if image else None))
            continue
        if not GROW.search(text):
            if name in users:
                faults.append("%s: its map shows no far heap, which it uses" % name)
            continue
        heap += 1
        found = symbol_of(text, FLAGS)
        if not found or not ours(found[0]):
            faults.append("%s: links the far heap without src/wintools/rdcurmh.c (%s from %s)"
                          % (name, FLAGS, found[0] if found else None))
            continue
        try:
            value = ne_dword(path.read_bytes(), found[1], found[2])
        except (ValueError, struct.error) as error:
            faults.append("%s: %s cannot be read: %s" % (name, FLAGS, error))
            continue
        if value:
            faults.append("%s: %s is %d in the image, not 0" % (name, FLAGS, value))
    present = {path.name.upper() for path in Path(images).iterdir()}
    faults += ["%s: not in the images' folder" % name for name in users if name not in present]
    return seen, heap, faults


def fake_ne(value):
    """an NE image of one segment whose first four bytes are value"""
    image = bytearray(0x100)
    struct.pack_into("<I", image, 0x3C, 0x40)
    image[0x40:0x42] = b"NE"
    struct.pack_into("<H", image, 0x40 + 0x1C, 1)
    struct.pack_into("<H", image, 0x40 + 0x22, 0x40)
    struct.pack_into("<H", image, 0x40 + 0x32, 4)
    struct.pack_into("<HHHH", image, 0x80, 0x0C, 4, 0, 8)
    struct.pack_into("<I", image, 0xC0, value)
    return bytes(image)


def self_test():
    def module(path, symbol="___win_realloc_flags"):
        return "Module: %s(x.c)\n0001:0000      %s\n" % (path, symbol)

    good = module("o\\rdcurmh.obj")
    lib = module("c\\clibl.lib(wallflgs.c)")
    grow = "Module: c\\clibl.lib\n0001:885a      __GrowSeg_\n"
    plain = "Module: a.obj(a.c)\n0001:0000      main_\n"
    cases = (  # link line, map text, value in the image, faults wanted
        ("system windows", grow + good, 0, 0),
        ("system  windows", good + grow, 0, 0),
        ("format windows dll", grow + good, 0, 0),
        ("system windows", grow + good, 2, 1),
        ("system windows", grow + lib, 0, 1),
        ("system windows", grow + module("o\\notrdcurmh.obj"), 0, 1),
        ("system windows", grow + module("o\\rdcurmh.obj", "___win_alloc_flags") + lib, 0, 1),
        ("system windows", grow, 0, 1),
        ("system  windows", grow + lib, 0, 1),
        ("system windows", plain + lib, 2, 0),
        ("system windows", None, 0, 1),
        ("system dos", grow + good, 0, 1),
    )
    for number, (system, text, value, want) in enumerate(cases):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "out").mkdir()
            (d / "obj").mkdir()
            (d / "out" / "P.EXE").write_bytes(fake_ne(value))
            option = "" if text is None else "option quiet, map=%s\n" % (d / "obj" / "p.map")
            if text is not None:
                (d / "obj" / "p.map").write_text("Executable Image: %s\n%s" % (d / "out" / "P.EXE", text))
            (d / "obj" / "p.lnk").write_text("%s\nname %s\n%s" % (system, d / "out" / "P.EXE", option))
            got = len(check(d / "out", [d / "obj"], ())[2])
            if got != want:
                raise SystemExit("check-realheap: self-test case %d: %d faults, want %d" % (number, got, want))
    # another link writing a file of the same name elsewhere, a second link writing
    # the same file, and a map of another image
    more = (("test", "test", 1), ("out", "out", 1), (None, "test", 1))
    for number, (second, mapped, want) in enumerate(more):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "out").mkdir()
            (d / "obj").mkdir()
            (d / "out" / "P.EXE").write_bytes(fake_ne(2))
            (d / "obj" / "p.map").write_text("Executable Image: %s\n%s" % (d / mapped / "P.EXE", grow + lib))
            (d / "obj" / "p.lnk").write_text("system windows\nname %s\noption map=%s\n"
                                             % (d / "out" / "P.EXE", d / "obj" / "p.map"))
            if second:
                (d / "obj" / "z.map").write_text("Executable Image: %s\n%s" % (d / second / "P.EXE", plain))
                (d / "obj" / "z.lnk").write_text("system windows\nname %s\noption map=%s\n"
                                                 % (d / second / "P.EXE", d / "obj" / "z.map"))
            got = len(check(d / "out", [d / "obj"], ())[2])
            if got != want:
                raise SystemExit("check-realheap: self-test link case %d: %d faults, want %d" % (number, got, want))
    for offset in (0x3000, 5):
        try:
            value = ne_dword(fake_ne(0), 1, offset)
        except ValueError:
            continue
        raise SystemExit("check-realheap: self-test: offset %x read as %r" % (offset, value))
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        (d / "out").mkdir()
        (d / "obj").mkdir()
        (d / "out" / "P.EXE").write_bytes(fake_ne(2))
        (d / "obj" / "p.map").write_text("Executable Image: %s\n%s" % (d / "out" / "P.EXE", plain))
        (d / "obj" / "p.lnk").write_text("system windows\nname %s\noption map=%s\n"
                                         % (d / "out" / "P.EXE", d / "obj" / "p.map"))
        if len(check(d / "out", [d / "obj"], ("P.EXE", "Q.EXE"))[2]) != 2:
            raise SystemExit("check-realheap: self-test: a known user of the far heap passed")
    print("check-realheap: self-test passed, %d cases" % (len(cases) + len(more) + 3))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folders", nargs="*")
    ap.add_argument("--images")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if not a.folders or not a.images:
        ap.error("--images and a folder of link files are wanted")
    seen, heap, faults = check(a.images, a.folders)
    for fault in faults:
        print("check-realheap:", fault)
    if faults or not heap:
        print("check-realheap: FAILED (%d Windows images, %d with the far heap)" % (seen, heap))
        return 1
    print("check-realheap: OK: %d Windows images, %d with the far heap, each keeping it in place" % (seen, heap))
    return 0


if __name__ == "__main__":
    sys.exit(main())
