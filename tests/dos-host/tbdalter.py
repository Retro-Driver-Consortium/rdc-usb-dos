#!/usr/bin/env python3
"""tbdalter.py - altered copies of src/dos/rdcutbd.c that tests/dos-host/tbdmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, sections 2, 5 and 11, lane D1). Each
alteration undoes one rule of rdcutbd.c; the copy is written into a folder of its own,
tbdmodel.c is built with it and run, and it must fail. Each alteration's text must occur
exactly once in rdcutbd.c.

    python tbdalter.py --src rdcutbd.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("Hot-Plug Surprise read for Hot-Plug Capable",
     "#define SLOT_HP_CAPABLE     0x0040UL",
     "#define SLOT_HP_CAPABLE     0x0020UL"),
    ("a port with no slot taken",
     "!(exp & EXP_SLOT_IMPL) || ",
     ""),
    ("a Downstream Port not taken",
     "(EXP_TYPE(exp) != EXP_TYPE_ROOT && EXP_TYPE(exp) != EXP_TYPE_DOWN)",
     "(EXP_TYPE(exp) != EXP_TYPE_ROOT)"),
    ("an Upstream Port taken",
     "(EXP_TYPE(exp) != EXP_TYPE_ROOT && EXP_TYPE(exp) != EXP_TYPE_DOWN)",
     "(EXP_TYPE(exp) != EXP_TYPE_ROOT && EXP_TYPE(exp) != EXP_TYPE_DOWN && EXP_TYPE(exp) != 5UL)"),
    ("a capability near FCh read past it",
     "        if (cap > 0xE8u) {",
     "        if (0) {"),
    ("Slot Capabilities of all ones taken",
     "slot == 0xFFFFFFFFUL || ",
     ""),
    ("a reserved BAR type served",
     "(b0 & 6UL) == 2UL || (b0 & 6UL) == 6UL || ",
     ""),
    ("the ports found not counted",
     "        t->seen_ports++;\r\n",
     ""),
    ("the host interfaces matched not counted",
     "    t->seen_hosts++;\r\n",
     ""),
    ("a served host interface not counted",
     "    t->served++;\r\n",
     ""),
    ("BAR0 above 4 GB served",
     "(b0 & 6UL) == 4UL && rd(ctx, loc, 0x14) != 0",
     "(b0 & 6UL) == 4UL && 0"),
    ("an I/O BAR0 served",
     "    if ((b0 & 1UL) != 0 || (b0 & 6UL) == 2UL",
     "    if ((b0 & 6UL) == 2UL"),
    ("/NOTB ignored by the grant",
     "(notb || t->served == 0)",
     "(t->served == 0)"),
    ("/PCIHP ignored by the grant",
     "    if (!pcihp && (notb",
     "    if ((notb"),
    ("the multi-function bit kept in the header type",
     "    return (rd(ctx, loc, 0x0C) >> 16) & 0x7FUL;",
     "    return (rd(ctx, loc, 0x0C) >> 16) & 0xFFUL;"),
    ("an unlisted Intel id taken as forced",
     "TbtHwMatch(id & 0xFFFFUL, id >> 16, cls, FALSE)",
     "TbtHwMatch(id & 0xFFFFUL, id >> 16, cls, TRUE)"),
    ("a function with no capabilities list read for one",
     "    if (!(rd(ctx, loc, 0x04) & 0x00100000UL)) {",
     "    if (0) {"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("tbdalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("tbdalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcutbd.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "tbdmodel.exe" if os.name == "nt" else "tbdmodel")
        c = [x.replace("{src}", src).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("tbdalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if r.returncode != 1 or not fails:
            print("tbdalter: %d (%s): tbdmodel did not fail the altered copy by a check (exit %d)" % (n, what, r.returncode))
            return 1
        else:
            print("tbdalter: %d (%s): failed as it must, %d check(s), the first: %s" %
                  (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("tbdalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
