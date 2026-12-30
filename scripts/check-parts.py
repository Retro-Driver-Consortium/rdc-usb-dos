#!/usr/bin/env python3
"""check-parts.py - the parts of RDCUCORE.BIN that a load can leave out of memory
(design record 0055, sections 6.1, 6.4 and 6.7), held on the link.

    python check-parts.py --lnk CORE.LNK --map CORE.MAP --image RDCUCORE.BIN

The link file's order names the parts: the objects between rdcupbN.obj and
rdcupbN+1.obj are part N, those before rdcupb1.obj are the base. It fails where

- a part object has a common or COMDAT record;
- a segment of a part object lies outside its part's ranges, or one of another
  object inside them;
- a range does not begin and end on a page;
- a fixup of the base names a symbol of a part, or one of a part a symbol of
  another part: a pointer the image would follow into memory that is not there.
  The one exception is the first boundary object's own words, which name the
  part's table and the boundaries;
- the list at +128 of the image is not the ranges.

A fixup to a segment or a group of its own object stays in the object's part, so
only external symbols are followed. Altered copies of what was read must each
fail (run with every check). Written new in rdc-usb-dos; test code. Python 3,
standard library only; exit code 1 on any failure.
"""

import argparse
import copy
import re
import struct
import sys
from pathlib import Path

SEGMENTS = ("_TEXT", "CONST", "CONST2", "_DATA", "_BSS")
BOUND_NAMES = ("text", "const", "const2", "data", "bss")
LIST_AT = 128
# the part numbers of the list (record 0055, section 6), by the parts' order in the link
NUMBERS = (1, 2, 3, 4, 5)


def records(data):
    i = 0
    while i < len(data):
        t = data[i]
        n = struct.unpack_from("<H", data, i + 1)[0]
        yield t, data[i + 3:i + 3 + n - 1]
        i += 3 + n


def parse_object(data):
    """The public names, whether there is a common or COMDAT record, and the external
    names the fixups target, of one OMF object."""
    lnames, ext, pub, common, used, threads = [""], [""], set(), False, set(), {}
    for t, b in records(data):
        at = [0]

        def u8():
            v = b[at[0]]
            at[0] += 1
            return v

        def idx():
            v = u8()
            return ((v & 0x7F) << 8 | u8()) if v & 0x80 else v

        def name():
            n = u8()
            s = b[at[0]:at[0] + n].decode("latin-1")
            at[0] += n
            return s

        if t == 0x96:
            while at[0] < len(b):
                lnames.append(name())
        elif t in (0x8C, 0xB4, 0xB5):
            while at[0] < len(b):
                ext.append(name())
                idx()
        elif t == 0xBC:
            while at[0] < len(b):
                ext.append(lnames[idx()])
                idx()
        elif t in (0x90, 0x91):
            idx()
            if idx() == 0:
                at[0] += 2
            while at[0] < len(b):
                pub.add(name())
                at[0] += 4 if t == 0x91 else 2
                idx()
        elif t in (0xB0, 0xC2, 0xC3):
            common = True
        elif t in (0x9C, 0x9D):
            while at[0] < len(b):
                c = u8()
                if not c & 0x80:                        # a thread
                    method, number = (c >> 2) & 7, c & 3
                    datum = idx() if method <= 2 else 0
                    if not c & 0x40:
                        threads[number] = (method & 3, datum)
                    continue
                u8()
                fix = u8()
                if not fix & 0x80 and (fix >> 4) & 7 <= 2:
                    idx()
                if fix & 8:
                    method, datum = threads[fix & 3]
                else:
                    method, datum = fix & 3, idx()
                if not fix & 4:
                    at[0] += 4 if t & 1 else 2
                if method == 2:
                    used.add(ext[datum])
    return {"pub": pub, "common": common, "used": used}


def stem(path):
    return re.split(r"[\\/]", path.strip().split("(")[0])[-1].lower().removesuffix(".obj")


def link_order(text):
    """{object: part}, 0 for the base, from the link file's file lines."""
    out, part = {}, 0
    for line in text.splitlines():
        if not line.startswith("file "):
            continue
        name = stem(line[5:])
        m = re.fullmatch(r"rdcupb(\d+)", name)
        if m:
            part = int(m[1])
            out[name] = None
        else:
            out[name] = part
    last = max((int(n[6:]) for n, p in out.items() if p is None), default=0)
    if last < 2:
        raise SystemExit("check-parts: the link file names no part between two boundaries")
    return {n: (p if p is None else 0 if p == last else p) for n, p in out.items()}, last - 1


def read_map(text):
    """(symbols {name: address}, segments [(object, segment, address, size)])."""
    symbols, segments, obj, mode = {}, [], None, None
    for line in text.splitlines():
        if "Memory Map" in line:
            mode = "symbols"
        elif "Module Segments" in line:
            mode = "segments"
        elif mode == "symbols":
            m = re.match(r"([0-9a-fA-F]{8})[*+]?\s+(\S+)$", line)
            if m:
                symbols[m[2]] = int(m[1], 16)
        elif mode == "segments":
            if re.match(r"\S.*\.obj", line, re.I):
                obj = stem(line)
                continue
            m = re.match(r"\s+(\S+)\s+\S+\s+([0-9a-fA-F]{8})[ !]+([0-9a-fA-F]{8})", line)
            if m and obj:
                segments.append((obj, m[1], int(m[2], 16), int(m[3], 16)))
    if not symbols or not segments:
        raise SystemExit("check-parts: the map has no symbols or no module segments (option verbose)")
    return symbols, segments


def check(order, parts, symbols, segments, objects, image):
    bad = []
    ranges = {}                                     # part: [(start, end)] in SEGMENTS order
    for n in range(1, parts + 1):
        ranges[n] = []
        for suffix in BOUND_NAMES:
            start = symbols.get("_rdcu_bound%d%s" % (n, suffix))
            end = symbols.get("_rdcu_bound%d%s" % (n + 1, suffix))
            if start is None or end is None or end < start:
                bad.append("part %d: no %s range in the map" % (n, suffix))
                start = end = 0
            elif start % 4096 or end % 4096:
                bad.append("part %d: the %s range %08x-%08x is not whole pages" % (n, suffix, start, end))
            elif end > start and (start < 0x80005000 or end > 0x80400000
                                  or any(start < b for a, b in ranges[n] if b > a)):
                # what the shell takes (rdcu_holes): anything else and it leaves nothing out
                bad.append("part %d: the %s range %08x-%08x is not ascending between the entry's page and 4 MB"
                           % (n, suffix, start, end))
            ranges[n].append((start, end))
    every = [(n, a, b) for n, rs in ranges.items() for a, b in rs if b > a]
    # what the base needs on every load: the words that name each part's table, and the list
    for name, address in symbols.items():
        if re.fullmatch(r"_rdcu_(\w+_where|part_list)", name):
            for n, a, b in every:
                if a <= address < b:
                    bad.append("%s at %08x: inside part %d's ranges, not there on a load without it" % (name, address, n))
    for obj, segment, address, size in segments:
        part = order.get(obj)
        if obj.startswith("rdcupb") and segment not in SEGMENTS and size and any(
                address < b and address + size > a for _, a, b in every):
            bad.append("%s %s at %08x: inside a part's ranges" % (obj, segment, address))
        if obj.startswith("rdcupb") or not size:
            continue
        if part is None:
            bad.append("%s: in the map but not in the link file" % obj)
            continue
        inside = [n for n, a, b in every if address < b and address + size > a]
        if part and not any(n == part and a <= address and address + size <= b for n, a, b in every):
            bad.append("%s %s at %08x: outside part %d's ranges" % (obj, segment, address, part))
        if not part and inside:
            bad.append("%s %s at %08x: inside part %d's ranges" % (obj, segment, address, inside[0]))
    owner = {}
    for name, info in objects.items():
        for symbol in info["pub"]:
            owner[symbol] = name
    for name, info in objects.items():
        part = order[name]
        if part is None:
            continue                                # the boundaries' words: the one exception
        if part and info["common"]:
            bad.append("%s: a common or COMDAT record in a part object" % name)
        for symbol in info["used"]:
            target = order.get(owner.get(symbol, ""), 0)
            if target and target != part:
                bad.append("%s (%s) names %s of part %d" % (name, "base" if not part else "part %d" % part,
                                                          symbol, target))
    # in the order of the addresses: segment by segment, the parts in turn
    want = [(*ranges[n][i], NUMBERS[n - 1], int(i == 4)) for i in range(len(BOUND_NAMES)) for n in ranges]
    got = [struct.unpack_from("<4I", image, LIST_AT + 16 * i) if len(image) >= LIST_AT + 16 * (i + 1) else None
           for i in range(len(want))]
    if got != want:
        bad.append("the list at +%d of the image is not the parts' ranges" % LIST_AT)
    return bad


def altered(order, parts, symbols, segments, objects, image):
    """Altered copies of what was read; each must fail."""
    base = next(n for n, p in order.items() if p == 0 and n in objects)
    one = next(n for n, p in order.items() if p == 1 and n in objects and objects[n]["pub"])

    def c(what, change):
        o = [dict(order), dict(symbols), list(segments), copy.deepcopy(objects), bytearray(image)]
        change(o)
        return what, check(o[0], parts, o[1], o[2], o[3], bytes(o[4]))

    def names_part(o):
        o[3][base]["used"].add(next(iter(o[3][one]["pub"])))

    def outside(o):
        i = next(i for i, s in enumerate(o[2]) if s[0] == one and s[3])
        o[2][i] = (one, o[2][i][1], 0x80004000, o[2][i][3])

    def intrude(o):
        start = o[1]["_rdcu_bound1text"]
        o[2].append((base, "_TEXT", start, 16))

    def unaligned(o):
        o[1]["_rdcu_bound1data"] += 4

    def common(o):
        o[3][one]["common"] = True

    def listed(o):
        o[4][LIST_AT + 4] ^= 0x10

    def word_inside(o):
        o[1]["_rdcu_tbp_where"] = o[1]["_rdcu_bound%ddata" % parts] + 4     # the last part's data

    return [c("a part's table word inside a part", word_inside), c("a base object naming a part's symbol", names_part), c("a part's segment outside", outside),
            c("a base segment inside", intrude), c("a range off a page", unaligned),
            c("a COMDAT in a part", common), c("the list wrong", listed)]


def table_faults(texts):
    """{file: text} of the DOS sources. Every function a part's table holds (rdcu*bp.h) has its stub
    in the base's table and its own entry in the part's, one each, in the table's order: a
    missing one would be a null pointer the base calls."""
    bad, tables = [], 0
    for name, text in sorted(texts.items()):
        m = re.fullmatch(r"(rdcu\w+?)bp\.h", name)
        if not m:
            continue
        tables += 1
        struct_body = re.search(r"struct rdcu_\w+ \{(.*?)\n\};", text, re.S)
        members = re.findall(r"\(\*\s*(\w+)\)\s*\(", struct_body[1]) if struct_body else []
        for suffix, pattern, prefix in (("bb.c", r"static struct rdcu_\w+ \w+ = \{(.*?)\n\};", "stub_"),
                                        ("bp.c", r"const struct rdcu_\w+ rdcu_\w+_part = \{(.*?)\n\};", "")):
            body = re.search(pattern, texts.get(m[1] + suffix, ""), re.S)
            entries = re.findall(r"^\s*(\w+)", body[1] if body else "", re.M)     # & : data
            names = [e[len(prefix):] if e.startswith(prefix) else "?" for e in entries]
            if len(names) != len(members) or not members or any(
                    not (a.endswith(b) or b.endswith(a)) for a, b in zip(members, names)):
                bad.append("%s%s: %d entries for the %d functions of %s" % (m[1], suffix, len(names), len(members), name))
    return bad, tables


def table_check(folder):
    texts = {p.name: p.read_text(encoding="ascii").replace("\r\n", "\n")
             for p in folder.glob("rdcu*b[bp].[ch]")}
    bad, tables = table_faults(texts)
    if not tables:
        return ["no part's table found in %s" % folder], 0
    # altered copies: a stub gone from each base table must be refused
    for name in [n for n in texts if n.endswith("bb.c")]:
        cut = re.sub(r"^    stub_\w+,\n", "", texts[name], count=1, flags=re.M)
        if cut == texts[name] or not table_faults(dict(texts, **{name: cut}))[0]:
            bad.append("%s: a copy without one stub was not refused" % name)
    return bad, tables


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--lnk", type=Path, required=True)
    ap.add_argument("--map", type=Path, required=True)
    ap.add_argument("--image", type=Path, required=True)
    a = ap.parse_args()
    lnk = a.lnk.read_text(encoding="latin-1")
    order, parts = link_order(lnk)
    paths = {stem(l[5:]): l[5:].strip() for l in lnk.splitlines() if l.startswith("file ")}
    objects = {name: parse_object(Path(path).read_bytes()) for name, path in paths.items()}
    symbols, segments = read_map(a.map.read_text(encoding="latin-1"))
    image = a.image.read_bytes()
    bad = check(order, parts, symbols, segments, objects, image)
    stubs, tables = table_check(Path(__file__).resolve().parent.parent / "src" / "dos")
    bad += stubs
    for line in bad[:30]:
        print("check-parts: " + line)
    if bad:
        print("check-parts: %s: %d fault(s)" % (a.image, len(bad)))
        return 1
    passed = [what for what, found in altered(order, parts, symbols, segments, objects, image) if not found]
    if passed:
        print("check-parts: altered copies not refused: " + ", ".join(passed))
        return 1
    size = sum(symbols["_rdcu_bound%d%s" % (n + 1, s)] - symbols["_rdcu_bound%d%s" % (n, s)]
               for n in range(1, parts + 1) for s in BOUND_NAMES)
    print("OK: parts: %s: %d part(s), %d KB can be left out; 7 altered copies refused; %d tables' stubs whole" % (a.image.name, parts, size // 1024, tables))
    return 0


if __name__ == "__main__":
    sys.exit(main())
