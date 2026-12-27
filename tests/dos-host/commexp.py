#!/usr/bin/env python3
"""Check the built COMM driver's NE ordinals, segments and interrupt bridges."""

import argparse
import re
import struct
from pathlib import Path

from nedump import parse


EXPORTS = dict(enumerate((
    "INICOM", "SETCOM", "SETQUE", "RECCOM", "SNDCOM", "CTX", "TRMCOM", "STACOM",
    "CEXTFCN", "CFLUSH", "CEVT", "CEVTGET", "CSETBRK", "CCLRBRK", "GETDCB", "WEP",
    "SUSPENDOPENCOMMPORTS", "REACTIVATEOPENCOMMPORTS",
    "COMMWRITESTRING", "READCOMMSTRING",
), 1))
EXPORTS[100] = "ENABLENOTIFICATION"
EXPORTS[101] = "RDCCOMMTASK"
CALLBACKS = {"SERVICE_BROKER", "SERVICE_WINDOW"}


MAP_SYMBOL = re.compile(r"^([0-9A-Fa-f]{4}):([0-9A-Fa-f]{4})[*+]?\s+(\S+)\s*$")


def map_exports(map_file, names=EXPORTS.values()):
    addresses = {}
    for line in map_file.read_text(encoding="ascii").splitlines():
        match = MAP_SYMBOL.fullmatch(line)
        if match and match[3] in names:
            name = match[3]
            if name in addresses:
                raise ValueError("duplicate map symbol %s" % name)
            addresses[name] = (int(match[1], 16), int(match[2], 16))
    missing = sorted(set(names) - addresses.keys())
    if missing:
        raise ValueError("missing map symbols %s" % ", ".join(missing))
    return addresses


def verify(image, addresses):
    ne = parse(image)
    if ne["module"] != "COMM":
        raise ValueError("expected module COMM, found %s" % ne["module"])
    exports = {number: ne["names"].get(number)
               for number, (_, _, flags) in ne["entries"].items() if flags & 1}
    if exports != EXPORTS or ne["names"] != EXPORTS:
        missing = sorted(EXPORTS.items() - exports.items())
        extra = sorted(exports.items() - EXPORTS.items())
        raise ValueError("wrong COMM exports (missing %r, unexpected %r, names %r)" %
                         (missing, extra, ne["names"]))
    for number, name in EXPORTS.items():
        actual = ne["entries"][number][:2]
        expected = addresses[name]
        if actual != expected:
            raise ValueError("ordinal %d (%s) points to %04X:%04X, map gives %04X:%04X" %
                             ((number, name) + actual + expected))
    return verify_segments(image, ne, helper=False)


def verify_segments(image, ne, helper):
    header, = struct.unpack_from("<I", image, 0x3C)
    dgroup, heap, stack = struct.unpack_from("<HHH", image, header + 0x0E)
    segments = ne["segments"]
    if len(segments) != 2 or dgroup != 2:
        raise ValueError("expected one CODE segment and segment 2 as DGROUP")
    if (heap, stack) != ((1024, 8192) if helper else (0, 0)):
        raise ValueError("unexpected NE heap or stack reservation")
    sizes = []
    for number, sector, length, flags, minimum in segments:
        # Preload 0040h, moveable 0010h, discardable 1000h, data 0001h.
        kind = number == dgroup
        expected = 0x0040 | kind | (0x0010 if helper and kind else 0)
        if flags & 0x1051 != expected:
            raise ValueError("unexpected CODE or DGROUP flags on segment %d" % number)
        # Zero encodes 64 KiB in NE. Include the EXE's automatic heap and stack.
        allocation = minimum + (heap + stack if kind else 0)
        if not sector or not length or not minimum or allocation >= 0x10000:
            raise ValueError("segment %d exceeds the allocation limit" % number)
        sizes.append((length, minimum))
    return sizes


# Segment overrides, register forms and immediate forms used in these
# entry stubs. Unknown instructions fail closed.
PREFIXES = {0x26, 0x2E, 0x36, 0x3E}
MODRM = ({op for op in range(0x3C) if (op & 7) < 4}
         | set(range(0x84, 0x90)) | {0x80, 0x81, 0x83, 0xC6, 0xC7, 0xF6, 0xF7, 0xFE, 0xFF})
MODRM_IMMEDIATE = {0x80: 1, 0x81: 2, 0x83: 1, 0xC6: 1, 0xC7: 2}
IMMEDIATE = {
    0x04: 1, 0x05: 2, 0x0C: 1, 0x0D: 2, 0x24: 1, 0x25: 2, 0x2C: 1,
    0x2D: 2, 0x34: 1, 0x35: 2, 0x3C: 1, 0x3D: 2, 0x9A: 4,
    0xA0: 2, 0xA1: 2, 0xA2: 2, 0xA3: 2, 0xA8: 1, 0xA9: 2,
    0xCA: 2, 0xC2: 2, 0xE8: 2, 0xE9: 2, 0xEB: 1,
}
SINGLE = {0x06, 0x07, 0x0E, 0x16, 0x17, 0x1E, 0x1F, 0x98, 0x99, 0xC3, 0xCB, 0xCF}


def instruction(code, pos):
    start = pos
    while pos < len(code) and code[pos] in PREFIXES:
        pos += 1
    if pos >= len(code):
        raise ValueError("instruction extends beyond CODE")
    op = code[pos]
    pos += 1
    frame = None
    if op in MODRM:
        if pos >= len(code):
            raise ValueError("truncated ModR/M in CODE")
        mod, reg, rm = (code[pos] >> 6, (code[pos] >> 3) & 7, code[pos] & 7)
        pos += 1
        reads_operand = op in {0x8A, 0x8B} or (op == 0xFF and reg == 6)
        if reads_operand and mod == 1 and rm == 6 and pos < len(code):
            frame = code[pos]
        pos += 1 if mod == 1 else 2 if mod == 2 or (mod == 0 and rm == 6) else 0
        pos += MODRM_IMMEDIATE.get(op, 0)
        if op in {0xF6, 0xF7} and reg == 0:
            pos += 1 if op == 0xF6 else 2
        if op == 0xFF and reg in {4, 5}:
            raise ValueError("indirect jump in Pascal entry at %04X" % start)
    elif 0x70 <= op <= 0x7F or 0xB0 <= op <= 0xB7:
        pos += 1
    elif 0xB8 <= op <= 0xBF:
        pos += 2
    elif op in IMMEDIATE:
        pos += IMMEDIATE[op]
    elif op not in SINGLE and not (0x40 <= op <= 0x5F or 0x90 <= op <= 0x97):
        raise ValueError("unsupported instruction %02X at %04X in Pascal entry" % (op, start))
    if pos > len(code):
        raise ValueError("instruction extends beyond CODE")
    return op, pos, frame


def verify_pascal(image, address, name, arguments, loads_dgroup=False):
    header, = struct.unpack_from("<I", image, 0x3C)
    shift, = struct.unpack_from("<H", image, header + 0x32)
    segment = parse(image)["segments"][address[0] - 1]
    if segment[3] & 1:
        raise ValueError("%s is outside CODE" % name)
    start = segment[1] << shift
    code = image[start:start + segment[2]]
    entry = address[1]
    frame = bytes.fromhex("1e 58 90 45 55 89 e5 1e 8e d8")
    if loads_dgroup:
        frame += bytes.fromhex("1e b8 ff ff 8e d8 8b 56 06 8b 5e 08 8b 4e 0a 8b 46 0c")
    if not code[entry:].startswith(frame):
        raise ValueError("%s does not establish the Win16 Pascal frame" % name)

    pending = [entry]
    visited = set()
    occupied = {}
    reads = set()
    returns = set()
    while pending:
        pos = pending.pop()
        if pos in visited:
            continue
        if not 0 <= pos < len(code) or len(visited) >= 512:
            raise ValueError("%s has an invalid Pascal control flow target" % name)
        op, following, arg = instruction(code, pos)
        visited.add(pos)
        for byte in range(pos, following):
            if occupied.setdefault(byte, pos) != pos:
                raise ValueError("%s branches into an instruction" % name)
        if arg is not None:
            reads.add(arg)
        if op in {0xCA, 0xCB, 0xC2, 0xC3, 0xCF}:
            if op != 0xCA or code[following - 2:following] != struct.pack("<H", arguments):
                raise ValueError("%s has a wrong far Pascal return" % name)
            returns.add(start + following - 2)
            continue
        if op in {0xE9, 0xEB} or 0x70 <= op <= 0x7F:
            width = 2 if op == 0xE9 else 1
            displacement = int.from_bytes(code[following - width:following], "little", signed=True)
            pending.append(following + displacement)
        if op not in {0xE9, 0xEB}:
            pending.append(following)
    if not returns or not set(range(6, 6 + arguments, 2)) <= reads:
        raise ValueError("%s does not read and return its full Pascal frame" % name)
    return returns


def verify_helper(image, addresses):
    ne = parse(image)
    if ne["module"].upper() != "RDCUCSV" or ne["flags"] & 0x8000:
        raise ValueError("expected RDCUCSV task executable")
    sizes = verify_segments(image, ne, helper=True)
    exported = [(ne["names"].get(number), (segment, offset))
                for number, (segment, offset, flags) in ne["entries"].items() if flags & 1]
    callbacks = dict(exported)
    if (len(exported) != len(CALLBACKS) or callbacks.keys() != CALLBACKS or
            any(segment != 1 for segment, _ in callbacks.values())):
        raise ValueError("helper window procedures must be exported from fixed CODE")
    for name, actual in sorted(callbacks.items()):
        if actual != addresses[name]:
            raise ValueError("%s callback address differs from the map" % name)
        verify_pascal(image, actual, name, 10)
    return sizes


def reject_return(image, address, name, arguments, loads_dgroup=False):
    altered = bytearray(image)
    returns = verify_pascal(image, address, name, arguments, loads_dgroup)
    struct.pack_into("<H", altered, min(returns), arguments - 2)
    try:
        verify_pascal(altered, address, name, arguments, loads_dgroup)
    except ValueError as exc:
        if str(exc) == "%s has a wrong far Pascal return" % name:
            return
        raise
    raise ValueError("self-test accepted %s with a wrong Pascal return" % name)


# The Watcom aux bodies have fixed 16-bit encodings. Include each caller's
# frame-offset move and the interrupt input, output and restore sequences.
USB_BRIDGES = {
    "real-mode root PSP": bytes.fromhex("b4 62 cd 21 89 d8"),
    "standard-mode root PSP": bytes.fromhex(
        "26 c7 47 1c 00 62"             # real-mode AX = 6200h in ES:BX frame
        " 55 1e 06 1e 07"               # save BP, DS, ES and set ES = DS
        " b8 00 03 bb 21 00 33 c9 cd 31" # simulate INT 21h, CX = 0
        " 19 c0 07 1f 5d 85 c0"         # carry to AX, restore ES/DS/BP, test AX
    ),
    "DPMI INT 31h": bytes.fromhex(
        "89 c7"                         # mov di,ax (frame offset)
        " 55 1e 06 1e 07"                # save BP, DS, ES and set ES = DS
        " b8 00 03 bb 2f 00 33 c9 cd 31" # AX=0300h, BX=002Fh, CX=0
        " 19 c0 07 1f 5d 85 c0"         # carry to AX, restore ES/DS/BP, test AX
    ),
    "real-mode INT 2Fh": bytes.fromhex(
        "89 c6 9c 06 55 1e 56"           # frame offset in SI, save FLAGS, ES, BP, DS, SI
        " 8e 44 22 8b 44 1c 8b 5c 10"   # load ES, AX, BX from the frame
        " 8b 4c 18 8b 54 14 8b 3c cd 2f" # load CX, DX, DI and invoke INT 2Fh
        " 5e 1f 8c 44 22 89 44 1c"      # restore SI/DS and store ES/AX
        " 89 5c 10 89 4c 18 89 54 14"   # store BX, CX, DX
        " 89 3c 5d 07 9d"               # store DI and restore BP, ES, FLAGS
    ),
}


def verify_usb_bridges(image):
    ne, = struct.unpack_from("<I", image, 0x3C)
    shift, = struct.unpack_from("<H", image, ne + 0x32)
    for name, pattern in USB_BRIDGES.items():
        matches = 0
        for _, sector, length, flags, _ in parse(image)["segments"]:
            if not flags & 1:
                start = sector << shift
                matches += image[start:start + (length or 0x10000)].count(pattern)
        if matches != 1:
            raise ValueError("%s bridge: expected one register and restore sequence, found %d" %
                             (name, matches))


def redirect_fixed_entry(image, ordinal, source, target):
    altered = bytearray(image)
    ne, = struct.unpack_from("<I", altered, 0x3C)
    entry = ne + struct.unpack_from("<H", altered, ne + 4)[0]
    current = 1
    while altered[entry]:
        count, segment = altered[entry:entry + 2]
        entry += 2
        width = 6 if segment == 0xFF else 3 if segment else 0
        if current <= ordinal < current + count:
            if segment != source[0] or segment == 0xFF or source == target:
                raise ValueError("self-test expected distinct fixed CODE entries")
            struct.pack_into("<H", altered, entry + width * (ordinal - current) + 1, target[1])
            return altered
        current += count
        entry += width * count
    raise ValueError("self-test cannot find entry ordinal %d" % ordinal)


def self_test(image, addresses):
    altered = redirect_fixed_entry(image, 1, addresses["INICOM"], addresses["SETCOM"])
    try:
        verify(altered, addresses)
    except ValueError as exc:
        if str(exc).startswith("ordinal 1 (INICOM) points to "):
            return
        raise
    raise ValueError("self-test accepted ordinal 1 redirected to SETCOM's offset")


def self_test_helper(image, addresses):
    source, target = "SERVICE_WINDOW", "SERVICE_BROKER"
    ordinal, = (number for number, name in parse(image)["names"].items() if name == source)
    altered = redirect_fixed_entry(image, ordinal, addresses[source], addresses[target])
    try:
        verify_helper(altered, addresses)
    except ValueError as exc:
        if str(exc) == "%s callback address differs from the map" % source:
            return
        raise
    raise ValueError("self-test accepted a redirected helper callback")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("--map", dest="map_file", type=Path,
                        help="Watcom map (default: rdcucomm.map next to the driver)")
    parser.add_argument("--helper", type=Path, help="also check the service EXE and its task stack")
    parser.add_argument("--helper-map", type=Path,
                        help="Watcom map (default: rdcucsv.map next to the helper)")
    args = parser.parse_args()
    try:
        image = args.driver.read_bytes()
        addresses = map_exports(args.map_file or args.driver.with_name("rdcucomm.map"))
        sizes = verify(image, addresses)
        reject_return(image, addresses[EXPORTS[101]], EXPORTS[101], 8, loads_dgroup=True)
        helper = None
        if args.helper:
            helper_image = args.helper.read_bytes()
            addresses_helper = map_exports(args.helper_map or args.helper.with_name("rdcucsv.map"),
                                           CALLBACKS)
            helper = verify_helper(helper_image, addresses_helper)
            self_test_helper(helper_image, addresses_helper)
            for name, address in sorted(addresses_helper.items()):
                reject_return(helper_image, address, name, 10)
        verify_usb_bridges(image)
        self_test(image, addresses)
    except (OSError, ValueError) as exc:
        parser.exit(1, "%s: %s\n" % (args.driver, exc))
    print("%s: %d COMM export addresses, task entry frame, fixed preloaded segments and USB bridges verified; "
          "1 redirected ordinal and a wrong Pascal return refused" % (args.driver, len(EXPORTS)))
    print("Driver CODE %d/%d and DGROUP %d/%d bytes (file/minimum)" % (*sizes[0], *sizes[1]))
    if helper:
        print("Helper CODE %d/%d and moveable DGROUP %d/%d bytes (file/minimum), "
              "8192-byte task stack, 2 callback map addresses and frames verified; redirected callback and wrong returns refused" % (*helper[0], *helper[1]))


if __name__ == "__main__":
    main()
