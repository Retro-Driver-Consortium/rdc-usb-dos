"""bin2h.py - a binary file as a C array, for a program that carries it.

Written new in rdc-usb-dos. RDCUMKB.EXE carries the boot sector RDCUBS.BIN
(design record 0017, section 10.7): the build writes it as rdcubsec.h after
NASM has assembled src/boot/rdcubs.asm, and the maker includes that file.

    python3 -I -B scripts/bin2h.py <file> <name> <size> <out.h>

The file must be exactly <size> bytes and end in 55h AAh where <size> is 512;
otherwise nothing is written and the exit is 1.
"""

import sys


def main(argv):
    if len(argv) != 5:
        sys.stderr.write(__doc__)
        return 1
    src, name, size, out = argv[1], argv[2], int(argv[3]), argv[4]
    with open(src, "rb") as f:
        data = f.read()
    if len(data) != size:
        sys.stderr.write("%s is %d bytes, not %d\n" % (src, len(data), size))
        return 1
    if size == 512 and data[510:512] != b"\x55\xaa":
        sys.stderr.write("%s does not end in 55h AAh\n" % src)
        return 1
    lines = ["/* written by scripts/bin2h.py from %s; not tracked */" % src.replace("\\", "/").split("/")[-1],
             "static const unsigned char %s[%d] = {" % (name, size)]
    for i in range(0, size, 16):
        lines.append("    " + ", ".join("0x%02X" % b for b in data[i:i + 16]) + ",")
    lines.append("};")
    with open(out, "w", newline="\r\n") as f:
        f.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
