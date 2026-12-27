#!/usr/bin/env python3
"""wbvalter.py - altered copies of src/dos/rdcuwbv.c that tests/dos-host/wbvmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0051, section 5.5). Each alteration
undoes one rule of the take-back after Windows 3.x. The copy is written into a folder of
its own, wbvmodel.c is built with it and run, and it must fail. Each alteration's text must
occur exactly once in rdcuwbv.c.

    python wbvalter.py --src rdcuwbv.c --work DIR -- <the compile command>

In the compile command, {dir} stands for the copy's folder (put it first on the include
path) and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("an invalid block trusted",
     "    if (!b->valid || b->generation == 0) return WBV_OFF;",
     "    if (b->generation == 0) return WBV_OFF;"),
    ("a group never taken started again",
     "    if (b->taken == 0) return WBV_KEEP;",
     "    if (b->taken == 0) return WBV_START;"),
    ("another offer's marker accepted",
     "    if (b->taken != b->generation || b->outcome",
     "    if (b->outcome"),
    ("no outcome needed",
     "b->outcome != b->generation || !b->safe",
     "!b->safe"),
    ("an outcome to retain accepted",
     "|| !b->safe) return WBV_OFF;",
     ") return WBV_OFF;"),
    ("a row's proofs not read",
     "    return row == b->clean ? WBV_START : WBV_OFF;",
     "    return WBV_START;"),
    ("the companions not held together",
     "    return bdf >> 3;",
     "    return bdf;"),
    ("the limit not held",
     "    if (n > WBV_FUNCS) return 0;",
     "    if (n > WBV_FUNCS + 1) return 0;"),
    ("taken back twice",
     "    if (generation == 0 || *done == generation) return 0;",
     "    if (generation == 0) return 0;"),
    ("a call admitted before the start",
     "(r == WBV_START && started);",
     "r == WBV_START;"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("wbvalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii").replace("\r\n", "\n")

    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("wbvalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcuwbv.c"), "w", encoding="ascii", newline="\r\n") as f:
            f.write(text.replace(old, new))
        exe = os.path.join(d, "wbvmodel.exe" if os.name == "nt" else "wbvmodel")
        c = [x.replace("{dir}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("wbvalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("FAIL")]
        if r.returncode == 0:
            print("wbvalter: %d (%s): wbvmodel passed the altered copy" % (n, what))
            return 1
        print("wbvalter: %d (%s): failed as it must, %d check(s), the first: %s" %
              (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="wbvalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("wbvalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
