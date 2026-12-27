"""Check the shared types of the core and function-driver contracts (record 0040).

Comments and whitespace do not affect this comparison. Both builds call it
beside their pin checks. --self-test runs the comparison's fixtures only.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import argparse
from pathlib import Path
import re
import tempfile


def normalized(path):
    text = path.read_text(encoding="ascii")
    # Preserve quoted text while removing both C comment forms.
    text = re.sub(r""""(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|/\*.*?\*/|//[^\n]*""",
                  lambda m: " " if m[0].startswith(("/*", "//")) else m[0],
                  text, flags=re.S)
    return " ".join(text.split())


def compare(left, right):
    try:
        if normalized(left) != normalized(right):
            return "rdcutypes.h differs between function drivers and core (comments and whitespace ignored)"
    except (OSError, UnicodeError) as exc:
        return "cannot read rdcutypes.h: %s" % exc
    return ""


def self_test():
    with tempfile.TemporaryDirectory() as tmp:
        left, right = (Path(tmp) / n for n in ("left.h", "right.h"))
        left.write_text("typedef unsigned long ULONG;\n", encoding="ascii")
        cases = [("typedef unsigned long ULONG;\n", False),
                 ("/* own copy */ typedef  unsigned long ULONG; // same\n", False),
                 ("typedef unsigned int ULONG;\n", True), (None, True)]
        for text, fails in cases:
            if text is None:
                right.unlink()
            else:
                right.write_text(text, encoding="ascii")
            assert bool(compare(left, right)) == fails
    print("check-types: 4 self-tests passed")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--class", dest="classdir", type=Path)
    ap.add_argument("--core", type=Path)
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    self_test()
    if args.self_test:
        return 0
    if args.classdir is None or args.core is None:
        ap.error("--class and --core are required")
    error = compare(args.classdir / "src/include/rdcutypes.h",
                    args.core / "src/include/rdcutypes.h")
    if error:
        print("check-types: " + error)
        return 1
    print("check-types: contract types equal")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
