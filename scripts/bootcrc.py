#!/usr/bin/env python3
"""bootcrc.py - writes into RDCUBOOT.BIN's last four bytes the CRC-32 of the bytes before
them, which the loader checks before it uses anything of itself past its first sector
(src/boot/rdcuboot.asm; design record 0017, section 10.2; question 723).

Written new in rdc-usb-dos. The file's header, as NASM assembles it: a short jump (2 bytes),
the mark 'RDCUBOOT' (8 bytes), the file's length (a word). The length must be the file's,
at least 516 bytes; the CRC-32 is zlib's (the polynomial EDB88320h, reflected, the initial
value and the final XOR FFFFFFFFh), as the loader's selfchk computes it.

Usage (Python 3, standard library only):
    python bootcrc.py FILE            write the CRC-32
    python bootcrc.py --check FILE    check it, writing nothing
The exit code is 0 when the header is right and the CRC-32 written or found.
"""

import struct
import sys
import zlib

MARK = b"RDCUBOOT"


def problem(data):
    """None, or what is wrong with the header"""
    if len(data) < 516 or len(data) > 0xFFFF:
        return "%d bytes, not 516 to 65535" % len(data)
    if data[0] != 0xEB or data[2:10] != MARK:
        return "no short jump and mark 'RDCUBOOT' at its start"
    n = struct.unpack_from("<H", data, 10)[0]
    if n != len(data):
        return "its header gives %d bytes, the file has %d" % (n, len(data))
    return None


def crc(data):
    return zlib.crc32(data[:-4]) & 0xFFFFFFFF


def main(argv):
    check = False
    if argv and argv[0] == "--check":
        check = True
        argv = argv[1:]
    if len(argv) != 1:
        print(__doc__)
        return 2
    path = argv[0]
    data = bytearray(open(path, "rb").read())
    p = problem(data)
    if p:
        print("bootcrc: FAIL %s: %s" % (path, p))
        return 1
    want = crc(data)
    if check:
        have = struct.unpack_from("<I", data, len(data) - 4)[0]
        if have != want:
            print("bootcrc: FAIL %s: CRC-32 %08X in the file, %08X by its bytes" % (path, have, want))
            return 1
        print("bootcrc: %s: %d bytes, CRC-32 %08X" % (path, len(data), want))
        return 0
    struct.pack_into("<I", data, len(data) - 4, want)
    open(path, "wb").write(bytes(data))
    print("bootcrc: %s: %d bytes, CRC-32 %08X written" % (path, len(data), want))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
