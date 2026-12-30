#!/usr/bin/env python3
"""lapfalter.py - altered copies of src/installer/rdculapf.h that lapftest.c must fail.

Test code. A test that passes an altered copy proves nothing about that rule. Each
alteration's text must occur exactly once in the header.

    python lapfalter.py --src rdculapf.h --work DIR -- <the compile command>

In the compile command, {inc} stands for the folder of the altered copy, to be searched
for headers before src/installer, and {exe} for the program to build.
"""
import argparse
import subprocess
import sys
from pathlib import Path

ALTERATIONS = [
    ("a table's last seven bytes not looked at", "i + 5 <= have", "i + 8 <= have"),
    ("too little kept between two reads", "b + have - 24, 24);\n            have = 24;",
     "b + have - 4, 4);\n            have = 4;"),
    ("an id counted with no name before it", "named_id(b, i))", "1)"),
    ("a _CID's package not reached", "k <= 12 && k <= i", "k <= 5 && k <= i"),
    ("the RSDP's sum not held", "if (!(sum & 0xFF))", "if (1)"),
    ("Synaptics' byte looked for elsewhere", "r[1] == 0x47", "r[0] == 0x47"),
    ("the pad left as it was asked", "    ask(0xC201, 0, r);", "    ;"),
    ("a mouse's scaling taken for ALPS", "(r[1] == 2 || r[1] == 3) &&\n            (",
     "1 || ("),
    ("the BIOS's mark not turned", "((mark << 1) | (mark >> 15))", "mark"),
    ("an SMBIOS entry point's sum not held", "if (sum & 0xFF)\n            continue;", ";"),
    ("the mark without the structure's strings", "lapf_turn(rd, mark, at, text)",
     "lapf_turn(rd, mark, at, at + n)"),
    ("another structure's type taken for the BIOS's", "if (!lapf_byte(rd, at))", "if (1)"),
    ("a structure after the last one taken", "if (lapf_byte(rd, at) == 127)\n            break;",
     ";"),
    ("a word of 0000h taken for no key", "if (key(1, &ax)) {", "if (key(1, &ax) && ax) {"),
    ("a key typed before the question taken", "    lapf_drain(key);\n    last = tick();",
     "    last = tick();"),
    ("another key's place taken for K's", "== 0x25;", "== 0x1C;"),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--src", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    if args.command and args.command[0] == "--":
        args.command = args.command[1:]
    if not args.command:
        sys.exit("lapfalter: no compile command")
    text = Path(args.src).read_bytes().decode("ascii").replace("\r\n", "\n")
    bad = 0
    for number, (name, old, new) in enumerate(ALTERATIONS):
        if text.count(old) != 1:
            sys.exit("lapfalter: %s: the text is there %d times" % (name, text.count(old)))
        folder = Path(args.work).resolve() / str(number)
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "rdculapf.h").write_bytes(text.replace(old, new).encode("ascii"))
        exe = folder / "lapftest.exe"
        command = [c.replace("{inc}", str(folder)).replace("{exe}", str(exe)) for c in args.command]
        subprocess.run(command, cwd=folder, check=True)
        run = subprocess.run([str(exe)], cwd=folder, capture_output=True, text=True, timeout=300)
        if run.returncode == 1 and "FAIL:" in run.stdout:
            print("caught: %s" % name)
        else:
            print("NOT CAUGHT: %s (exit %s)" % (name, run.returncode))
            bad = 1
    print("lapfalter: %d alterations" % len(ALTERATIONS))
    return bad


if __name__ == "__main__":
    sys.exit(main())
