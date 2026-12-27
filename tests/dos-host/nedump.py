#!/usr/bin/env python3
"""nedump.py - the exports of a 16-bit New Executable (a Windows 3.x driver such as COMM.DRV)
and what a module imports from another, read from a file of a guest's disk image or from a
file on the host.

Test code, not a driver of this project. For roadmap task 14.6 (design record 0016,
section 5): the exports of COMM.DRV on Windows 3.0, 3.1 and Windows for Workgroups 3.11, read
from the installed copies on the guests' disks, no guest started. It prints the file's size and
SHA-256, the module name and description, the segments, and each export as ordinal, name and
the segment and offset of its entry (from the entry table), names from the resident and the
non-resident name tables. --imports MODULE reads instead what this module imports from MODULE:
the relocation records of the import kinds (NE relocation record flags bits 0-1: 1 an ordinal,
2 a name), each target's ordinal or name and the places that call it. A record without the
additive flag (flags bit 2) is a chain: the word at its place is the next place, 0xFFFF ending
it, and every place of the chain is read. Each place is checked to lie in its segment's data;
nothing else of the relocation is read.

    python nedump.py --image DISK.IMG --file /WINDOWS/SYSTEM/COMM.DRV
    python nedump.py --image DISK.IMG --file /WINDOWS/SYSTEM/USER.EXE --imports COMM
    python nedump.py --path COMM.DRV

Python 3; --image needs pyfatfs and hostrun.py beside this file.
"""

import argparse
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def pascal(b, o):
    n = b[o]
    return b[o + 1:o + 1 + n].decode("cp437"), o + 1 + n


def parse(b):
    if b[:2] != b"MZ":
        raise SystemExit("nedump: not an MZ file")
    ne = struct.unpack_from("<I", b, 0x3C)[0]
    if b[ne:ne + 2] != b"NE":
        raise SystemExit("nedump: no NE header")
    h = b[ne:]
    # fixed offsets of the NE header
    flags = struct.unpack_from("<H", h, 0x0C)[0]
    nseg = struct.unpack_from("<H", h, 0x1C)[0]
    nmod = struct.unpack_from("<H", h, 0x1E)[0]
    nonres_sz = struct.unpack_from("<H", h, 0x20)[0]
    segtab = struct.unpack_from("<H", h, 0x22)[0]
    restab = struct.unpack_from("<H", h, 0x26)[0]
    modtab = struct.unpack_from("<H", h, 0x28)[0]
    imptab = struct.unpack_from("<H", h, 0x2A)[0]
    nonres_off = struct.unpack_from("<I", h, 0x2C)[0]       # from the start of the file
    enttab = struct.unpack_from("<H", h, 0x04)[0]
    entsz = struct.unpack_from("<H", h, 0x06)[0]
    segs = []
    for i in range(nseg):
        off, ln, fl, mn = struct.unpack_from("<HHHH", h, segtab + 8 * i)
        segs.append((i + 1, off, ln, fl, mn))
    # entry table: bundles of (count, indicator); indicator 0 ends, FFh movable (6 bytes), else fixed (3 bytes)
    ent = {}
    o, n = enttab, 1
    while o < enttab + entsz:
        cnt = h[o]
        if cnt == 0:
            break
        ind = h[o + 1]
        o += 2
        for _ in range(cnt):
            if ind == 0:
                n += 1
                continue
            if ind == 0xFF:
                fl, _int3f, seg, off = struct.unpack_from("<BHBH", h, o)
                o += 6
            else:
                fl, off = struct.unpack_from("<BH", h, o)
                seg = ind
                o += 3
            ent[n] = (seg, off, fl)
            n += 1
    names = {}
    modname = None
    o = restab
    first = True
    while h[o]:
        nm, o2 = pascal(h, o)
        (ordn,) = struct.unpack_from("<H", h, o2)
        o = o2 + 2
        if first:
            modname, first = nm, False
        else:
            names[ordn] = nm
    desc = None
    o = nonres_off
    first = True
    while o < nonres_off + nonres_sz and b[o]:
        nm, o2 = pascal(b, o)
        (ordn,) = struct.unpack_from("<H", b, o2)
        o = o2 + 2
        if first:
            desc, first = nm, False
        else:
            names.setdefault(ordn, nm)
    imports = []
    o = modtab
    for i in range(nmod):
        (no,) = struct.unpack_from("<H", h, modtab + 2 * i)
        imports.append(pascal(h, imptab + no)[0])
    return dict(module=modname, description=desc, flags=flags, segments=segs, entries=ent, names=names,
                imports=imports)


def imports(b, wanted):
    """What the module imports from module `wanted`, by name or by ordinal: the
    segments' relocation records of the import kinds. Returns the module
    reference table's names, the target of each import with the places that call it,
    and how many records were read."""
    if b[:2] != b"MZ":
        raise SystemExit("nedump: not an MZ file")
    ne = struct.unpack_from("<I", b, 0x3C)[0]
    if b[ne:ne + 2] != b"NE":
        raise SystemExit("nedump: no NE header")
    h = b[ne:]
    nseg = struct.unpack_from("<H", h, 0x1C)[0]
    nmod = struct.unpack_from("<H", h, 0x1E)[0]
    segtab = struct.unpack_from("<H", h, 0x22)[0]
    modtab = struct.unpack_from("<H", h, 0x28)[0]
    imptab = struct.unpack_from("<H", h, 0x2A)[0]
    shift = struct.unpack_from("<H", h, 0x32)[0]
    if shift > 16:
        raise SystemExit("nedump: alignment shift %d" % shift)
    mods = [pascal(h, imptab + struct.unpack_from("<H", h, modtab + 2 * i)[0])[0]
            for i in range(nmod)]
    mine = {i + 1 for i, n in enumerate(mods) if n.upper() == wanted.upper()}
    places, nrec = {}, 0
    for s in range(nseg):
        sector, length, flags = struct.unpack_from("<HHH", h, segtab + 8 * s)
        if not flags & 0x0100:          # no relocations in this segment
            continue
        start = sector << shift
        size = length or 0x10000
        rel = start + size
        if rel + 2 > len(b):
            raise SystemExit("nedump: segment %d's relocation table runs past the file" % (s + 1))
        (count,) = struct.unpack_from("<H", b, rel)
        if rel + 2 + 8 * count > len(b):
            raise SystemExit("nedump: segment %d's relocation records run past the file" % (s + 1))
        for r in range(count):
            o = rel + 2 + 8 * r
            kind = b[o + 1] & 3
            if kind not in (1, 2):      # 0 an internal reference, 3 not defined
                continue
            nrec += 1
            if struct.unpack_from("<H", b, o + 4)[0] not in mine:
                continue
            if kind == 1:
                target = "#%d" % struct.unpack_from("<H", b, o + 6)[0]
            else:
                target = pascal(h, imptab + struct.unpack_from("<H", b, o + 6)[0])[0]
            at = struct.unpack_from("<H", b, o + 2)[0]
            seen = set()
            while True:
                if at >= size:
                    raise SystemExit("nedump: segment %d relocation %d writes at %04X, "
                                     "outside its %d bytes" % (s + 1, r, at, size))
                if at in seen:
                    raise SystemExit("nedump: segment %d relocation %d's chain comes back "
                                     "to %04X" % (s + 1, r, at))
                seen.add(at)
                places.setdefault(target, []).append((s + 1, at))
                if b[o + 1] & 0x04:         # additive: one place, no chain
                    break
                if at + 2 > size:
                    raise SystemExit("nedump: segment %d relocation %d's chain word at "
                                     "%04X runs past its %d bytes" % (s + 1, r, at, size))
                at = struct.unpack_from("<H", b, start + at)[0]
                if at == 0xFFFF:
                    break
    return mods, places, nrec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", default="")
    ap.add_argument("--file", default="")
    ap.add_argument("--path", default="")
    ap.add_argument("--imports", default="", metavar="MODULE")
    a = ap.parse_args()
    if a.path:
        b = open(a.path, "rb").read()
    else:
        import hostrun
        b = hostrun.get_file(a.image, a.file)
        if b is None:
            raise SystemExit("nedump: %s not in %s" % (a.file, a.image))
    if a.imports:
        mods, places, nrec = imports(b, a.imports)
        print("size %d  sha256 %s" % (len(b), hashlib.sha256(b).hexdigest()))
        print("modules: %s" % ", ".join(mods))
        if not any(n.upper() == a.imports.upper() for n in mods):
            print("module %s is not imported" % a.imports)
            return
        print("imports from %s (%d import records read):" % (a.imports, nrec))
        for t in sorted(places, key=lambda x: (not x.startswith("#"), int(x[1:]) if x[1:].isdigit() else 0, x)):
            p = places[t]
            print("  %-24s %3d place(s): %s%s" % (
                t, len(p), " ".join("%d:%04X" % s for s in p[:6]),
                " ..." if len(p) > 6 else ""))
        return
    r = parse(b)
    print("size %d  sha256 %s" % (len(b), hashlib.sha256(b).hexdigest()))
    print("module %s  description %r  flags %04X" % (r["module"], r["description"], r["flags"]))
    print("imports: %s" % ", ".join(r["imports"]))
    for n, off, ln, fl, mn in r["segments"]:
        print("segment %d: file offset %d sectors, length %d, flags %04X, minalloc %d" % (n, off, ln or 65536, fl, mn))
    print("exports (ordinal, name, segment:offset of the entry):")
    for n in sorted(r["entries"]):
        seg, off, fl = r["entries"][n]
        print("  %3d  %-24s %d:%04X  %s" % (n, r["names"].get(n, ""), seg, off, "exported" if fl & 1 else "private"))
    print("%d entries, %d named" % (len(r["entries"]), len(r["names"])))


if __name__ == "__main__":
    main()
