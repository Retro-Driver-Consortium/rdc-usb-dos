#!/usr/bin/env python3
"""pinread.py - the pin files of the build are read by skipping comment and blank lines.

The pin files src/dos/core.commit and src/dos/class.commit begin with comment lines (roadmap
task 12.7). This check reads the real files, then synthetic ones, through the pin readers of
scripts/build-win386.py (read_pin) and tests/dos-host/audsize.py (class_commit), and holds that
a pin it cannot read stops with a clear message: no commit, two commits, a short one, upper-case
digits, a file that is not there.

Usage: python pinread.py
"""
import importlib.util
import os
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
GOOD = "0123456789abcdef0123456789abcdef01234567"
fails = 0


def check(name, ok):
    global fails
    print(("ok   " if ok else "FAIL ") + name)
    if not ok:
        fails += 1


def load(name, path):
    sys.path.insert(0, str(path.parent))
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def refuses(read, path):
    try:
        read(path)
    except SystemExit as error:
        return "40-digit" in str(error) or "pin file" in str(error)
    return False


def main():
    b = load("build_win386", REPO / "scripts" / "build-win386.py")
    for name in ("core.commit", "class.commit"):
        pin = b.read_pin(REPO / "src" / "dos" / name)
        check("%s: the real file reads as one 40-digit commit" % name, len(pin) == 40)
    with tempfile.TemporaryDirectory() as work:
        def pinfile(text):
            p = Path(work, "x.commit")
            p.write_bytes(text.encode("ascii"))
            return p
        check("comments, blanks and CRLF skipped",
              b.read_pin(pinfile("# a\r\n\r\n  # b\r\n%s\r\n" % GOOD)) == GOOD)
        check("a pin with spaces round it", b.read_pin(pinfile("#c\n  %s  \n" % GOOD)) == GOOD)
        check("no commit refused", refuses(b.read_pin, pinfile("# only a comment\n")))
        check("two commits refused", refuses(b.read_pin, pinfile("%s\n%s\n" % (GOOD, GOOD))))
        check("a short commit refused", refuses(b.read_pin, pinfile(GOOD[:39] + "\n")))
        check("upper-case digits refused", refuses(b.read_pin, pinfile(GOOD.upper() + "\n")))
        check("a commit with a trailing word refused", refuses(b.read_pin, pinfile(GOOD + " x\n")))
        check("a missing file refused", refuses(b.read_pin, Path(work, "none.commit")))
        a = load("audsize", REPO / "tests" / "dos-host" / "audsize.py")
        check("audsize: the real class.commit", a.class_commit() == b.read_pin(REPO / "src" / "dos" / "class.commit"))
        check("audsize: comments and CRLF skipped", a.class_commit(pinfile("# a\r\n%s\r\n" % GOOD)) == GOOD)
        check("audsize: two commits refused", refuses(a.class_commit, pinfile("%s\n%s\n" % (GOOD, GOOD))))
        check("audsize: trailing garbage refused", refuses(a.class_commit, pinfile(GOOD + "x\n")))
        check("audsize: comment-only refused", refuses(a.class_commit, pinfile("# c\n")))
        check("audsize: missing file refused", refuses(a.class_commit, Path(work, "none.commit")))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
