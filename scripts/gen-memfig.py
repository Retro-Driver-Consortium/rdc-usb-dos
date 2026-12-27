"""gen-memfig.py - the resident sizes of RDCUDOS.SYS for Setup's memory figure.

Design record 0048, section 10.6 (task 4.23). The shell's INIT keeps one of three
resident ends (src/dos/rdcuinit.inc, rdcu_params): irq_part by default, ser_part
with /NOSER or /WIN (no serial area), and resident_end with /IRQ (not with /WIN).
The build assembles the release shell with a NASM symbol map (--before
"[map symbols FILE]", which does not change the image), and this script reads the
three labels' offsets from that map and writes them as a C header for Setup, so
that the figure Setup prints is the build's, never typed by hand.

    python scripts/gen-memfig.py MAP HEADER
    python scripts/gen-memfig.py --self-test

Exit 0 when the header is written, 1 when the map does not give the three labels
once each, in the order the shell lays them out.
"""

import re
import sys

LABELS = ("ser_part", "irq_part", "resident_end")
SYMBOL = re.compile(r"^\s*[0-9A-F]+\s+([0-9A-F]+)\s+(\S+)\s*$", re.M)


def read_map(text):
    found = {}
    for addr, name in SYMBOL.findall(text):
        if name in LABELS:
            if name in found:
                raise ValueError(f"{name} is in the map twice")
            found[name] = int(addr, 16)
    missing = [n for n in LABELS if n not in found]
    if missing:
        raise ValueError("the map does not give " + ", ".join(missing))
    if not 0 < found["ser_part"] <= found["irq_part"] <= found["resident_end"] < 0x10000:
        raise ValueError("ser_part, irq_part and resident_end are not in the shell's order")
    return found


def header(found):
    return ("/* written by scripts/gen-memfig.py from the release shell's symbol map: the bytes\r\n"
            "   of RDCUDOS.SYS that INIT keeps resident (design record 0048, section 10.6) */\r\n"
            f"#define RDCU_RES_DEFAULT {found['irq_part']}u   /* irq_part: no /IRQ, serial kept */\r\n"
            f"#define RDCU_RES_NOSER   {found['ser_part']}u   /* ser_part: /NOSER or /WIN */\r\n"
            f"#define RDCU_RES_IRQ     {found['resident_end']}u   /* resident_end: /IRQ without /WIN */\r\n")


def self_test():
    good = ("Value     Real              Name\n"
            "00000010  00000010          ser_part\n"
            "00000020  00000020          irq_part\n"
            "00000030  00000030          resident_end\n")
    cases = [
        (good, True),
        (good.replace("resident_end", "other"), False),
        (good + "00000040  00000040          irq_part\n", False),
        (good.replace("00000010  00000010          ser_part", "00000025  00000025          ser_part"), False),
    ]
    for text, ok in cases:
        try:
            read_map(text)
            got = True
        except ValueError:
            got = False
        if got != ok:
            print("ERROR: gen-memfig self-test: a case gave the wrong answer")
            return 1
    h = header(read_map(good))
    if "RDCU_RES_DEFAULT 32u" not in h or "RDCU_RES_NOSER   16u" not in h or "RDCU_RES_IRQ     48u" not in h:
        print("ERROR: gen-memfig self-test: the header is not the map's")
        return 1
    print(f"OK: gen-memfig self-test: {len(cases) + 1} cases")
    return 0


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    if len(argv) != 2:
        print("usage: gen-memfig.py MAP HEADER | --self-test")
        return 2
    if self_test():
        return 1
    try:
        with open(argv[0], encoding="ascii") as f:
            found = read_map(f.read())
    except (OSError, ValueError) as e:
        print(f"ERROR: gen-memfig: {argv[0]}: {e}")
        return 1
    with open(argv[1], "wb") as f:
        f.write(header(found).encode("ascii"))
    print(f"gen-memfig: {argv[1]}: resident {found['irq_part']} bytes by default, "
          f"{found['ser_part']} with /NOSER or /WIN, {found['resident_end']} with /IRQ")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
