#!/usr/bin/env python3
"""check-codeseg.py - the code segments of Setup's DOS programs against a limit.

  python check-codeseg.py MAP...
  python check-codeseg.py --self-test

A near call from the first page of a 64 KB code segment to its last wraps past
the segment's end. A PC does that right. QEMU without hardware acceleration can
go to the address 64 KB lower when both lie in one 4 KB page, and Setup or the
uninstaller then stops (design record 0056). With no segment above LIMIT the
two ends of such a call are never in one page. The link sets the limit
(packcode); this reads each Open Watcom linker map and fails where a segment is
larger.
"""

import re
import sys

LIMIT = 0xE000


def sizes(text):
    """{segment: the end of its last piece} of the CODE class."""
    ends = {}
    for seg, start, size in re.findall(
            r"^\S+[ \t]+CODE[ \t]+\S+[ \t]+([0-9a-f]{4}):([0-9a-f]{4})[ \t]+([0-9a-f]{8})[ \t]*$", text, re.M | re.I):
        ends[seg] = max(ends.get(seg, 0), int(start, 16) + int(size, 16))
    if not ends or max(ends.values()) == 0:
        raise SystemExit("FAIL: code segments: the map names none")
    return ends


def check(name, text):
    ends = sizes(text)
    most = max(ends.values())
    if most > LIMIT:
        print(f"FAIL: code segments: {name}: {most} bytes, {LIMIT} allowed: link with packcode={LIMIT}, "
              "or part the module that passes it")
        return 1
    print(f"OK: code segments: {name}: {len(ends)}, the largest {most} bytes of {LIMIT}")
    return 0


def self_test():
    line = "f_TEXT   CODE           AUTO           %04x:%04x       %08x\n"
    fits = line % (0, 0, 0x100) + line % (0, 0x100, LIMIT - 0x100) + line % (0xE00, 0, 0x20)
    cases = ((fits, 0), (fits + line % (0, LIMIT, 1), 1), (fits + line % (0xE00, 0x20, LIMIT), 1),
             (fits + "x_DATA   FAR_DATA   AUTO   2000:0000       0000ffff\n", 0))
    for i, (text, want) in enumerate(cases):
        if check("case %d" % i, text) != want:
            raise SystemExit("FAIL: code segments: self-test %d" % i)
    for bad in ("", line % (0, 0, 0)):
        try:
            sizes(bad)
        except SystemExit:
            continue
        raise SystemExit("FAIL: code segments: a map without code passed")
    print("OK: code segments: self-test, %d cases" % (len(cases) + 2))


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    if not argv:
        raise SystemExit(__doc__)
    bad = 0
    for path in argv:
        with open(path, encoding="latin-1") as f:
            bad |= check(path, f.read())
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
