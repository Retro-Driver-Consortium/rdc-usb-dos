#!/usr/bin/env python3
"""check-timer-requests.py - the timer entry's request and result numbers, one copy each.

The C image's header src/dos/rdcutest.h defines the requests (RDCU_TA_*) and the results
(RDCU_TR_*); the shell, the loader and the host tests carry assembly and Python copies of
those they use, which no compiler holds to the header. This check fails when
  - the header gives two requests, or two results, one number (but for the pairs named in
    SHARED), or a request a number that
    has the bit of RDCU_TA_NEWSTOP, which is added to a request;
  - a copy under src/ or tests/ has another number than the header;
  - a name is defined there and not in the header, or twice in the header.
A copy of 0 in a test is a stand-in for a path the test does not take, and is let through.

    python check-timer-requests.py [--root DIR] [--self-test]

Its self-test runs first every time. Python 3.8 or later, standard library only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import argparse
from pathlib import Path
import re
import sys

HEADER = "src/dos/rdcutest.h"
FLAG = "RDCU_TA_NEWSTOP"
# Results that share a number on purpose: each is the answer of its own requests only.
SHARED = {("RDCU_TR_HO_WAIT", "RDCU_TR_API_HELD")}
NUMBER = r"(0[xX][0-9A-Fa-f]+|[0-9][0-9A-Fa-f]*[hH]|[0-9]+)[uUlL]*"
SUFFIXES = {".asm", ".inc", ".c", ".h", ".py"}
VALUE = re.compile(r"\(" + NUMBER + r"\)|" + NUMBER)
C_TEXT = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/|\n', re.S)
DEFINE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(RDCU_T[AR]_\w+)[ \t]+([^\r\n]*)", re.M)
COPY = re.compile(r"^[ \t]*(RDCU_T[AR]_\w+)[ \t]*:?[ \t]*(\bequ\b|=(?!=))[ \t]*([^\r\n]*)", re.M | re.I)


def plain_c(text):
    """C text as its preprocessor reads it: continued lines joined, each comment a space; the line
    ends taken out put after the line they were in, so that the line numbers stay"""
    owed = [0]

    def splice(m):
        return m.group(0).replace("\\\n", "") + "\n" * m.group(0).count("\\\n")

    def one(m):
        t = m.group(0)
        if t == "\n":
            t, owed[0] = "\n" * (1 + owed[0]), 0
            return t
        if t[0] in "\"'":
            return t
        owed[0] += t.count("\n")
        return " "

    text = re.sub(r"(?:[^\n]*\\\n)+[^\n]*\n?", splice, text.replace("\r\n", "\n"))
    return C_TEXT.sub(one, text)


def number(value, in_c=False):
    """the number a definition's text is, None where it is not one plain number"""
    m = VALUE.fullmatch(value.strip())
    if m is None:
        return None
    text = m.group(1) or m.group(2)
    if text[-1] in "hH":
        return int(text[:-1], 16)
    if text[:2].lower() == "0x":
        return int(text, 16)
    if in_c and text[0] == "0":             # an octal one
        return int(text, 8) if set(text) <= set("01234567") else None
    return int(text)


def line_of(text, at):
    return text.count("\n", 0, at) + 1


def scan(sources):
    problems, values = [], {}
    sources = {path: plain_c(text) if path.endswith((".c", ".h")) else text for path, text in sources.items()}
    text = sources.get(HEADER, "")
    for m in DEFINE.finditer(text):
        name, value, line = m.group(1), number(m.group(2), True), line_of(text, m.start())
        if name in values:
            problems.append(f"{HEADER}:{line}: {name} defined twice")
            continue
        if value is None:
            problems.append(f"{HEADER}:{line}: {name} is not one plain number")
            continue
        for other, had in values.items():
            if other[:8] == name[:8] and had == value and (name, other) not in SHARED:
                problems.append(f"{HEADER}:{line}: {name} has the number of {other} ({value})")
        values[name] = value
    if not any(n.startswith("RDCU_TA_") for n in values) or not any(n.startswith("RDCU_TR_") for n in values):
        problems.append(f"{HEADER}: no requests or no results found")
    flag = values.get(FLAG, 0)
    for name, value in values.items():
        if name.startswith("RDCU_TA_") and name != FLAG and value & flag:
            problems.append(f"{HEADER}: {name} ({value}) has the bit of {FLAG}")
    copies = 0
    for path, text in sorted(sources.items()):
        # a line's comment: ";" after equ, "#" after a Python assignment
        found = [(m, m.group(3).split(";" if m.group(2) != "=" else "#")[0]) for m in COPY.finditer(text)]
        if path != HEADER:
            found += [(m, m.group(2)) for m in DEFINE.finditer(text)]
        for m, shown in found:
            name, value, line = m.group(1), number(shown, m.re is DEFINE), line_of(text, m.start())
            copies += 1
            if name not in values:
                problems.append(f"{path}:{line}: {name} is not in {HEADER}")
            elif value is None:
                problems.append(f"{path}:{line}: {name} is not one plain number")
            elif value != values[name] and not (value == 0 and path.startswith("tests/")):
                problems.append(f"{path}:{line}: {name} is {value}, {HEADER} has {values[name]}")
    return problems, len(values), copies


def self_test():
    header = ("#define RDCU_TA_HOOK    0u      /* a */\n#define RDCU_TA_STOP    5u\n"
              "#define RDCU_TA_NEWSTOP  0x100u /* b */\n#define RDCU_TR_IDLE    0u\n#define RDCU_TR_RAN 1u\n")
    shell = "RDCU_TA_STOP    equ 5     ; c\nRDCU_TA_NEWSTOP equ 0100h\n        mov eax, RDCU_TA_STOP\n"
    model = "RDCU_TA_STOP = 5\nSTUB = '''\nRDCU_TR_RAN equ 1\n'''\nif x == RDCU_TA_STOP:\n    pass\n"
    good = {HEADER: header, "src/dos/a.inc": shell, "tests/dos-host/m.py": model}
    cases = [
        ({}, None),
        ({"tests/dos-host/m.py": model.replace("STOP = 5", "STOP = 0")}, None),
        ({HEADER: header + "#define RDCU_TA_NEW 5u\n"}, "RDCU_TA_NEW has the number of RDCU_TA_STOP"),
        ({HEADER: header + "#define RDCU_TR_NEW 0x1u\n"}, "RDCU_TR_NEW has the number of RDCU_TR_RAN"),
        ({HEADER: header + "#define RDCU_TR_API_HELD 256u\n#define RDCU_TR_HO_WAIT 256u\n"}, None),
        ({HEADER: header + "#define RDCU_TA_STOP 6u\n"}, "RDCU_TA_STOP defined twice"),
        ({HEADER: header + "#define RDCU_TA_NEW 257u\n"}, "RDCU_TA_NEW (257) has the bit"),
        ({HEADER: ""}, "no requests or no results found"),
        ({"src/dos/a.inc": shell.replace("equ 5", "equ 6")}, "a.inc:1: RDCU_TA_STOP is 6"),
        ({"src/dos/a.inc": shell.replace("STOP    equ 5", "STOP: equ 6")}, "a.inc:1: RDCU_TA_STOP is 6"),
        ({"src/dos/a.inc": shell.replace("equ 5", "equ 0")}, "a.inc:1: RDCU_TA_STOP is 0"),
        ({"src/dos/a.inc": shell.replace("0100h", "0200h")}, "a.inc:2: RDCU_TA_NEWSTOP is 512"),
        ({"src/dos/a.inc": shell + "RDCU_TA_OTHER equ 9\n"}, "a.inc:4: RDCU_TA_OTHER is not in"),
        ({"src/dos/a.inc": shell.replace("equ 5", "equ 5 + 1")}, "a.inc:1: RDCU_TA_STOP is not one plain number"),
        ({HEADER: header + "#define RDCU_TA_NEW (6u | 1u)\n"}, "RDCU_TA_NEW is not one plain number"),
        ({HEADER: header + "#define RDCU_TA_NEW (6u)\n"}, None),
        ({HEADER: header + "#define RDCU_TA_NEW 6u /* a */ + 1\n"}, "RDCU_TA_NEW is not one plain number"),
        ({HEADER: header + "#define RDCU_TA_NEW 6u /* a comment\n   of two lines */\n"}, None),
        ({HEADER: header + "#define RDCU_TA_NEW 6u /*\n */ + 1\n"}, "RDCU_TA_NEW is not one plain number"),
        ({HEADER: header + "#def\\\nine RDCU_TA_NEW 5u\n"}, "h:6: RDCU_TA_NEW has the number of RDCU_TA_STOP"),
        ({HEADER: header + "#define RDCU_TA_NEW 010u\n", "src/dos/a.inc": shell + "RDCU_TA_NEW equ 10\n"},
         "a.inc:4: RDCU_TA_NEW is 10, src/dos/rdcutest.h has 8"),
        ({"tests/dos-host/m.py": model.replace("STOP = 5", "STOP = 5; RDCU_TA_STOP = 6")}, "RDCU_TA_STOP is not one plain"),
        ({"tests/dos-host/m.py": model.replace("STOP = 5", "STOP = 5 // 2")}, "m.py:1: RDCU_TA_STOP is not one plain"),
        ({"src/dos/b.c": "#define RDCU_TR_RAN 2\n"}, "b.c:1: RDCU_TR_RAN is 2"),
        ({"tests/dos-host/m.py": model.replace("STOP = 5", "STOP = 7")}, "m.py:1: RDCU_TA_STOP is 7"),
        ({"tests/dos-host/m.py": model.replace("equ 1", "equ 2")}, "m.py:3: RDCU_TR_RAN is 2"),
    ]
    for change, expected in cases:
        problems = scan({**good, **change})[0]
        if (expected is None and problems) or (expected and not any(expected in p for p in problems)):
            raise ValueError(f"self-test expected {expected!r}, got {problems}")
    return len(cases)


def read_sources(root):
    sources = {}
    for top in ("src", "tests"):
        for path in sorted((root / top).rglob("*")):
            if path.is_file() and path.suffix.lower() in SUFFIXES:
                sources[path.relative_to(root).as_posix()] = path.read_text(encoding="ascii", errors="replace")
    return sources


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        cases = self_test()
        if args.self_test:
            print(f"OK: timer request check self-test: {cases} cases")
            return 0
        problems, names, copies = scan(read_sources(args.root))
    except (OSError, ValueError) as exc:
        print(f"ERROR: timer request check: {exc}")
        return 1
    if problems:
        print("ERROR: timer request check:")
        for problem in problems:
            print("  " + problem)
        return 1
    print(f"OK: timer request check: {names} numbers, {copies} copies ({cases} self-test cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
