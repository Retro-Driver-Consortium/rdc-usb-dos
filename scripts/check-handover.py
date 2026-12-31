"""The DOS to Windows hand-over offer's structure, held to its version (design record 0010, section 19).

src/include/rdcuho.h and rdcuho.inc must describe the same structures (names, field offsets,
sizes) and agree on the constants both define. The structure is recorded with the version in
src/include/rdcuho.layout as "<version> <digest>": a changed structure needs a new RDHO_VERSION
and a new record (--record writes it, and refuses one for a version already recorded with
another structure). Two branches that each change the structure then conflict in that one line.
The altered copies below run every time.
"""

import hashlib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = "src/include/rdcuho.h"
INCLUDE = "src/include/rdcuho.inc"
RECORD = "src/include/rdcuho.layout"
C_TYPES = {"RDCU_U8": 1, "RDCU_U16": 2, "RDCU_U32": 4, "RDCU_STATUS": 4}
RES = {"resb": 1, "resw": 2, "resd": 4}
SETTING_COUNTS = (8, 13)    # the range rdcuho.h admits for the core's RDCU_SET_COUNT


class Refused(Exception):
    pass


def value(expr, names, depth=0):
    """A constant expression of numbers, known names, + - * and brackets."""
    def word(found):
        text = found.group(0)
        if text[0].isdigit():
            if text[-1] in "hH":
                return str(int(text[:-1], 16))
            return str(int(re.sub(r"[uUlL]+$", "", text), 0))
        if text not in names or depth > 8:
            raise Refused("unknown name " + text + " in " + expr)
        known = names[text]
        return str(known) if isinstance(known, int) else str(value(known, names, depth + 1))

    plain = re.sub(r"\w+", word, expr)
    if not re.match(r"^[0-9+\-* ()]+$", plain):
        raise Refused("not a constant: " + expr)
    return eval(plain, {"__builtins__": {}})


def parse_header(text, count):
    text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.S)
    names = dict(re.findall(r"^#define[ \t]+(RDHO_\w+)[ \t]+(.+?)[ \t\r]*$", text, re.M))
    names["RDCU_SET_COUNT"] = count
    sizes, structs = dict(C_TYPES), {}
    for body, struct in re.findall(r"typedef struct \{(.*?)\}\s*(\w+);", text, re.S):
        fields, offset = [], 0
        for line in filter(None, (part.strip() for part in body.split(";"))):
            kind, rest = line.split(None, 1)
            if kind not in sizes:
                raise Refused(struct + ": unknown type " + kind)
            for item in rest.split(","):
                found = re.match(r"^\s*(\w+)\s*(?:\[(.+)\])?\s*$", item)
                if not found:
                    raise Refused(struct + ": cannot read " + line)
                size = sizes[kind] * (value(found[2], names) if found[2] else 1)
                fields.append((found[1], offset, size))
                offset += size
        structs[struct], sizes[struct] = fields, offset
    return structs, sizes, names


def parse_include(text, count):
    names, sizes, structs = {"RDHO_CORE_SETTING_COUNT": count}, {}, {}
    current, fields, offset = None, [], 0
    for line in text.splitlines():
        line = line.split(";")[0].strip()
        constant = re.match(r"^(?:%define\s+(RDHO_\w+)\s+|(RDHO_\w+)\s+equ\s+)(.+)$", line)
        if constant and current is None:
            names[constant[1] or constant[2]] = constant[3]
        elif line.startswith("struc "):
            current, fields, offset = line.split()[1], [], 0
        elif line == "endstruc":
            structs[current], sizes[current] = fields, offset
            names[current + "_size"] = offset
            current = None
        elif current is not None and line:
            found = re.match(r"^\.(\w+)\s+(res[bwd])\s+(.+)$", line)
            if not found:
                raise Refused(current + ": cannot read " + line)
            size = RES[found[2]] * value(found[3], names)
            fields.append((found[1], offset, size))
            offset += size
    return structs, sizes, names


def layout(header, include, count):
    """The structure as lines, once the two files are shown to describe the same one."""
    hs, hsize, hn = parse_header(header, count)
    ns, nsize, nn = parse_include(include, count)
    if not hs or set(hs) != set(ns):
        raise Refused("the structures differ: " + " ".join(sorted(set(hs) ^ set(ns))))
    for struct in hs:
        if hs[struct] != ns[struct]:
            raise Refused(struct + " differs between rdcuho.h and rdcuho.inc")
    for name in sorted(set(hn) & set(nn)):
        if value(hn[name], hn) != value(nn[name], nn):
            raise Refused(name + " differs between rdcuho.h and rdcuho.inc")
    for name, struct in (("RDHO_SIZE", "RDHO_BLOCK"), ("RDHO_TABLES_SIZE", "RDHO_TABLES")):
        if value(hn[name], hn) != hsize[struct]:
            raise Refused(name + " is not the size of " + struct)
    lines = ["%s.%s %d %d" % ((struct,) + field) for struct in sorted(hs) for field in hs[struct]]
    return lines, value(hn["RDHO_VERSION"], hn)


def measure(header, include):
    digests = []
    for count in SETTING_COUNTS:
        lines, version = layout(header, include, count)
        digests += lines
    return version, hashlib.sha256("\n".join(digests).encode("ascii")).hexdigest()[:32]


def recorded(record):
    found = re.match(r"^(\d+) ([0-9a-f]{32})\s*$", record)
    if not found:
        raise Refused(RECORD + " is not one line of version and digest")
    return int(found[1]), found[2]


def check(header, include, record):
    version, digest = measure(header, include)
    old_version, old_digest = recorded(record)
    if digest != old_digest and version == old_version:
        raise Refused("the offer's structure changed and RDHO_VERSION is still %d: take a new "
                      "number, then run scripts/check-handover.py --record" % version)
    if (version, digest) != (old_version, old_digest):
        raise Refused("RDHO_VERSION %d is not the recorded one: run scripts/check-handover.py "
                      "--record" % version)
    return version


def swap_cd_keys(text, pattern):
    altered = re.sub(pattern, lambda m: m[1] + m[4] + m[3] + m[2], text, count=1, flags=re.S)
    if altered == text:
        raise Refused("self-test: the field to alter was not found")
    return altered


def self_test(header, include, record):
    version = measure(header, include)[0]
    bump_h = header.replace("#define RDHO_VERSION %d" % version,
                            "#define RDHO_VERSION %d" % (version + 1))
    bump_n = re.sub(r"(RDHO_VERSION\s+equ\s+)\d+", lambda m: m[1] + str(version + 1), include)
    moved_h = swap_cd_keys(header, r"(present, transport, reserved\[2\];\s*RDCU_U32 )(key)(, )(key2)")
    moved_n = swap_cd_keys(include, r"(struc RDHO_CD\s.*?\.)(key)(\s+resd 1\s+\.)(key2)")
    cases = (("a field moved in one file", moved_h, include, "differs between"),
             ("a field moved in both", moved_h, moved_n, "structure changed"),
             ("a version raised in one file", bump_h, include, "differs between"),
             ("a version raised and not recorded", bump_h, bump_n, "not the recorded one"))
    for what, h, n, reason in cases:
        try:
            check(h, n, record)
        except Refused as error:
            if reason not in str(error):
                raise Refused("self-test: %s was refused for another reason: %s" % (what, error))
        else:
            raise Refused("self-test: %s was accepted" % what)
    return len(cases)


def main(argv):
    header, include = [(ROOT / name).read_text(encoding="ascii") for name in (HEADER, INCLUDE)]
    path = ROOT / RECORD
    try:
        if argv == ["--record"]:
            version, digest = measure(header, include)
            if path.exists():
                old_version, old_digest = recorded(path.read_text(encoding="ascii"))
                if version < old_version or version == old_version and digest != old_digest:
                    raise Refused("RDHO_VERSION %d is used up: take a number above %d"
                                  % (version, old_version))
            path.write_bytes(("%d %s\r\n" % (version, digest)).encode("ascii"))
        elif argv:
            raise Refused("usage: check-handover.py [--record]")
        record = path.read_text(encoding="ascii")
        version = check(header, include, record)
        count = self_test(header, include, record)
    except Refused as error:
        print("hand-over layout: " + str(error))
        return 1
    print("hand-over layout: version %d as recorded; %d altered copies rejected" % (version, count))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
