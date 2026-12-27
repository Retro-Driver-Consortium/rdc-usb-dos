#!/usr/bin/env python3
"""Check the DOS pointer block shared by C and assembly (record 0049)."""

import argparse
from pathlib import Path
import re


DOS = Path(__file__).resolve().parents[1] / "src" / "dos"
C_DEFINE = r"^#define (RDCU_PTR_\w+)\s+([0-9]+)$"
ASM_EQU = r"^(RDCU_PTR_\w+)\s+equ\s+([0-9]+)$"
FIELD = r"\s*(uint8_t|uint16_t|uint32_t|struct rdcu_ptr_\w+) (\w+)((?:\[[1-9][0-9]*\])*)\s*;"
WIDTHS = {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4}


def constants(source, pattern):
    names = {}
    for name, value in re.findall(pattern, source, re.M):
        if name in names:
            raise ValueError("duplicate constant " + name)
        names[name] = int(value)
    return names


def packed_layout(header):
    packed = re.search(r"^#pragma pack\(push, 1\)\n(.*?)^#pragma pack\(pop\)$",
                       header, re.M | re.S)
    if packed is None:
        raise ValueError("missing packed layout")
    sizes = WIDTHS.copy()
    offsets = {}
    names = []
    for declaration in packed[1].strip().split("\n\n"):
        struct = re.fullmatch(r"struct rdcu_ptr_(\w+) \{\n(.*)\n\};", declaration, re.S)
        if struct is None:
            raise ValueError("unexpected packed declaration")
        name, fields = struct.groups()
        names.append(name)
        prefix = "RDCU_PTR_" + name.upper() + "_"
        size = 0
        for line in fields.splitlines():
            field = re.fullmatch(FIELD, line)
            if field is None or field[1] not in sizes:
                raise ValueError("unsupported packed field " + line.strip())
            typ, member, dimensions = field.groups()
            key = prefix + member.upper()
            if key in offsets:
                raise ValueError("duplicate field " + key)
            offsets[key] = size
            width = sizes[typ]
            for count in re.findall(r"\d+", dimensions):
                width *= int(count)
            size += width
        sizes["struct rdcu_ptr_" + name] = size
        offsets[prefix + "SIZE"] = size
    if names != ["slot", "call", "res"]:
        raise ValueError("expected packed slot, call and resident block")
    return offsets


def check(header, include):
    c = constants(header, C_DEFINE)
    asm = constants(include, ASM_EQU)
    actual = packed_layout(header)
    errors = []
    for name in sorted(c.keys() | asm.keys()):
        if c.get(name) != asm.get(name):
            errors.append("%s differs between C and assembly" % name)
    for name, offset in actual.items():
        if c.get(name) != offset:
            errors.append("%s must be %d for the packed C layout" % (name, offset))
    if actual["RDCU_PTR_CALL_SIZE"] != 52:
        errors.append("pointer call area must be 52 bytes")
    if actual["RDCU_PTR_RES_SIZE"] >= 256:
        errors.append("pointer resident block must be under 256 bytes")
    return errors


def self_test(header, include):
    def adjust(source, name):
        pattern = r"^((?:#define )?" + name + r"\s+(?:equ )?)([0-9]+)$"
        return re.sub(pattern, lambda m: m[1] + str(int(m[2]) + 1), source, flags=re.M)

    if check(header, include):
        raise ValueError("self-test baseline differs")
    for name in ("RDCU_PTR_CALL_PAYLOAD", "RDCU_PTR_RES_SIZE"):
        if not check(header, adjust(include, name)):
            raise ValueError("self-test accepted assembly change to " + name)
        if not check(adjust(header, name), adjust(include, name)):
            raise ValueError("self-test accepted matching changes to " + name)
    if not check(header.replace("reports[4][16]", "reports[4][17]"), include):
        raise ValueError("self-test accepted a changed report stride")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        header = (DOS / "rdcuptr.h").read_text(encoding="ascii")
        include = (DOS / "rdcuptr.inc").read_text(encoding="ascii")
        if args.self_test:
            self_test(header, include)
            print("check-ptr self-test: passed")
            return 0
        errors = check(header, include)
    except (OSError, ValueError) as error:
        errors = [str(error)]
    for error in errors:
        print("check-ptr: " + error)
    if not errors:
        print("check-ptr: resident layouts agree")
    return bool(errors)


if __name__ == "__main__":
    raise SystemExit(main())

