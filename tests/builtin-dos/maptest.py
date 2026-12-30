#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""scripts/check-builtin-map.py refuses any module of a library in RDCULAP.BIN's map, so
that no C runtime comes back (roadmap question 15), and a class over its budget or with less
than its reserve left (record 0058, section 4)."""

import importlib.util
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("builtinmap", ROOT / "scripts" / "check-builtin-map.py")
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)


def a_map(extra="", code=0x100, data=0x100, bss=0x100):
    lines = ["Module: %s(%s)" % (n, n) for n in sorted(checker.OBJECTS)]
    lines += ["80004000  %s_" % n for n in sorted(checker.ENTRIES)]
    lines += [" | Segments |", "_TEXT  CODE  AUTO  80004000  %08x" % code,
              "CONST  DATA  DGROUP  80020000  %08x" % data, "_BSS  BSS  DGROUP  80030000  %08x" % bss]
    return "\n".join(lines + [extra]) + "\n"


failed = cases = 0
for name, text, refused in (
        ("our objects alone", a_map(), False),
        ("a 64-bit division of clib3r", a_map(r"Module: C:\WATCOM\lib386\dos\clib3r.lib(i8d)"), True),
        ("a 64-bit product of clib3r", a_map(r"Module: C:\WATCOM\lib386\dos\clib3r.lib(i8m)"), True),
        ("a string routine of a library", a_map("Module: /opt/watcom/lib386/dos/clib3s.lib(memcpy)"), True),
        ("code past 64 KB", a_map(code=65537), False),
        ("code to its reserve", a_map(code=81920 - 2048), False),
        ("code into its reserve", a_map(code=81920 - 2047), True),
        ("code over its budget", a_map(code=81921), True),
        ("data to its reserve", a_map(data=8192 - 256), False),
        ("data into its reserve", a_map(data=8192 - 255), True),
        ("data over its budget", a_map(data=8193), True),
        ("BSS to its reserve", a_map(bss=36864 - 1024), False),
        ("BSS into its reserve", a_map(bss=36864 - 1023), True),
        ("BSS over its budget", a_map(bss=36865), True)):
    cases += 1
    found = checker.check(text)
    if bool(found) != refused:
        print("maptest: %s: %s" % (name, found or "not refused"))
        failed += 1
text = checker.report(a_map(code=65533))
if "CODE 65533 of 81920, 16387 left" not in text:
    print("maptest: the bytes left are not told: " + text)
    failed += 1
print("maptest: %d cases, %d failed" % (cases + 1, failed))
sys.exit(1 if failed else 0)
