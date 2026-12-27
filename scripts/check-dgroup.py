#!/usr/bin/env python3
"""check-dgroup.py - the room left in a 16-bit program's data segment.

  python check-dgroup.py MAP...

Reads each Open Watcom linker map's DGROUP (data, constants and stack) and fails
where less than 2 KB of the 64 KB remain, so that the addition which would stop
the link is met before it: move large arrays out of DGROUP (wcc -zt) or make
them __far.
"""

import re
import sys

LIMIT = 0x10000
ROOM = 2048


def left(path):
    with open(path, encoding="latin-1") as f:
        sizes = re.findall(r"^DGROUP\s+[0-9a-fA-F]+:[0-9a-fA-F]+\s+([0-9a-fA-F]+)\s*$", f.read(), re.M)
    if len(sizes) != 1:
        raise SystemExit(f"FAIL: DGROUP: {path} does not say its size once")
    return LIMIT - int(sizes[0], 16)


def main(argv):
    if not argv:
        raise SystemExit(__doc__)
    bad = 0
    for path in argv:
        room = left(path)
        if room < ROOM:
            print(f"FAIL: DGROUP: {path}: {room} bytes left of 64 KB, {ROOM} wanted: "
                  "move large arrays out of DGROUP (wcc -zt) or make them __far")
            bad = 1
        else:
            print(f"OK: DGROUP: {path}: {room} bytes left of 64 KB")
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
