#!/usr/bin/env python3
"""check-setupmem.py - whether Setup's full screens still fit an ordinary PC's memory.

  python check-setupmem.py EXE MAP rdcscrd.c
  python check-setupmem.py --self-test

RDCUINS.EXE shows its full screens only where SPARE_PARAS (src/installer/rdcscrd.c) is free
once it is loaded; else it asks in plain text (design record 0056). A program that grows
takes that memory, and nothing else would say so. The memory of the loaded program is its
image up to DGROUP, the 64 KB the C library makes of DGROUP, the PSP and the environment DOS
gives it with the headers of the blocks; with SPARE_PARAS it must not pass ROOM: what MS-DOS 6.22 has free with HIMEM, SMARTDRV, MSCDEX and this
driver loaded.
"""

import re
import struct
import sys

ROOM = 527984                   # bytes, MEM's "Largest executable program size" there
PSP = 256
ENV = 1024 + 3 * 16              # a large environment, and three block headers


def loaded(exe, text):
    """Bytes of conventional memory the program holds once it runs."""
    if len(exe) < 28 or exe[:2] != b"MZ":
        raise SystemExit("FAIL: Setup's memory: not a DOS program")
    last, pages, _, header, low = struct.unpack_from("<5H", exe, 2)
    image = (pages - 1) * 512 + (last or 512) - header * 16 + low * 16
    at = re.findall(r"^DGROUP\s+([0-9a-fA-F]+):([0-9a-fA-F]+)\s+[0-9a-fA-F]+\s*$", text, re.M)
    if len(at) != 1:
        raise SystemExit("FAIL: Setup's memory: the map does not say DGROUP once")
    data = int(at[0][0], 16) * 16 + int(at[0][1], 16)
    return max(image, data + 0x10000) + PSP + ENV


def spare(source):
    source = re.sub(r"/\*.*?\*/", " ", source, flags=re.S)
    found = re.findall(r"^#define SPARE_PARAS\s+(0x[0-9A-Fa-f]+|\d+)[ \t\r]*$", source, re.M)
    if len(found) != 1:
        raise SystemExit("FAIL: Setup's memory: SPARE_PARAS is not defined once")
    return int(found[0], 0) * 16


def verdict(exe, text, source):
    need = loaded(exe, text) + spare(source)
    return need, ROOM - need


def self_test():
    def exe(size, low=0):
        return struct.pack("<2s5H", b"MZ", (size + 512) % 512, (size + 512 + 511) // 512, 0, 32, low) + bytes(16)
    line = "DGROUP                                  %04x:0000       0000e000\n"
    source = "#define SPARE_PARAS 0x1A00\n"
    fits = (ROOM - PSP - ENV - 0x1A000 - 0x10000) // 16
    cases = [(verdict(exe(4096), line % fits, source)[1] >= 0, True),
             (verdict(exe(4096), line % (fits + 1), source)[1] >= 0, False),
             (verdict(exe(4096), line % fits, "#define SPARE_PARAS 0x1A01\n")[1] >= 0, False),
             (verdict(exe(4096, 0x7F00), line % 1, source)[1] >= 0, False),     # what it asks of DOS
             (loaded(exe(400000), line % 1), 400000 + PSP + ENV)]
    for i, (got, want) in enumerate(cases):
        if got != want:
            raise SystemExit("FAIL: Setup's memory: self-test %d: %r" % (i, got))
    for bad in (lambda: loaded(b"NE" + bytes(40), line % 1), lambda: loaded(exe(4096), ""),
                lambda: spare(""), lambda: spare("#define SPARE_PARAS 0x1A00 + 1\n"),
                lambda: spare("#define SPARE_PARAS 0x1A00 /* most */ + 1\n"),
                lambda: spare("#define SPARE_PARAS 0x1A00 /* most\n systems */ + 1\n"),
                lambda: spare(source + source)):
        try:
            bad()
        except SystemExit:
            continue
        raise SystemExit("FAIL: Setup's memory: a self-test copy passed")
    print("OK: Setup's memory: self-test, %d cases" % (len(cases) + 7))


def main(argv):
    if argv == ["--self-test"]:
        self_test()
        return 0
    if len(argv) != 3:
        raise SystemExit(__doc__)
    with open(argv[0], "rb") as f:
        exe = f.read()
    with open(argv[1], encoding="latin-1") as f:
        text = f.read()
    with open(argv[2], encoding="ascii") as f:
        source = f.read()
    need, left = verdict(exe, text, source)
    if left < 0:
        print(f"FAIL: Setup's memory: {need} bytes for its full screens, {ROOM} are free on an ordinary PC: "
              "make the program smaller, or its users get plain text (design record 0056)")
        return 1
    print(f"OK: Setup's memory: its full screens need {need} bytes free, {left} fewer than an ordinary PC has")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
