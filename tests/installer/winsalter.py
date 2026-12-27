#!/usr/bin/env python3
"""winsalter.py - altered copies of src/installer/rdcuwins.c that tests/installer/winstest.c must fail.

Written new in rdc-usb-dos; test code (design record 0009, sections 4.7 and 4.8).
Each alteration undoes one rule of the Windows installations the installer finds:
the version of SYSTEM\\USER.EXE that makes each kind (a threshold moved), the file
that tells Windows 3.0 with Multimedia Extensions or Windows for Workgroups 3.11
from its plain kind (its test dropped), WIN.INI required, WIN386.EXE before
WIN200.BIN, a directory kept once in any case, the kind's name, and the user's
answer to which to set up (a number one past the list taken, a list cut short,
the case of a directory's name, the marks between the numbers). The copy is
written into a folder of its own, winstest.c is built with it and run on the
fixtures, and it must end with exit 1 and the named check failed: a crash, or another
check alone, is no refusal. A test that passes an altered copy proves nothing
about that rule. Each alteration's text must occur exactly once in the file, so
that an edit of the file that moves the text stops this script rather than
leaving the alteration a no-op.

    python winsalter.py --src FILE --fixtures DIR --work DIR [--jobs N] -- <the compile command>

--src is src/installer/rdcuwins.c. In the compile command, {src} stands for the
altered copy and {exe} for the program to build; the command is run with the
environment as given, in the copy's folder, one copy after another; then each
{exe} FIXTURES is run, up to --jobs of them at once (default 1). An altered copy
may leave code unreachable, so the command should not make warnings errors.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the capacity tested before the duplicate",
     "    for (i = 0; i < *n; i++)\r\n        if (same_dir(l[i].dir, w->dir))\r\n            return 0;\r\n"
     "    if (*n >= MAXWIN)\r\n        return WIN_FULL;",
     "    if (*n >= MAXWIN)\r\n        return WIN_FULL;\r\n"
     "    for (i = 0; i < *n; i++)\r\n        if (same_dir(l[i].dir, w->dir))\r\n            return 0;",
     "a directory listed, found again with the list full, counts once: not the list full"),
    ("a full list reported as a duplicate",
     "    if (*n >= MAXWIN)\r\n        return WIN_FULL;",
     "    if (*n >= MAXWIN)\r\n        return 0;",
     "one more than MAXWIN refused as the list full"),
    ("the version of Windows 3.0 moved",
     "if (v == 0x0300) {",
     "if (v == 0x0301) {",
     "USER.EXE 3.0 (win30)"),
    ("the lower bound of Windows 3.1 moved",
     "        } else if (v >= 0x030A && v < 0x0400) {",
     "        } else if (v > 0x030A && v < 0x0400) {",
     "USER.EXE 3.10 (win31)"),
    ("the upper bound of Windows 95 moved",
     "        } else if (v >= 0x0400 && v < 0x040A) {",
     "        } else if (v >= 0x0400 && v <= 0x040A) {",
     "USER.EXE 4.10, build 1998 (win9x)"),
    ("the build of Windows 98 Second Edition moved",
     "w->se = (char)(f->user_build >= 2222);",
     "w->se = (char)(f->user_build > 2222);",
     "USER.EXE 4.10, build 2222 (win9x)"),
    ("the Multimedia Extensions file test dropped",
     "            w->mme = (char)f->mmsystem;",
     "            w->mme = 0;",
     "3.0 with MMSYSTEM.DLL (win30mme)"),
    ("the Windows for Workgroups file test dropped",
     "            w->wfw = (char)f->ifsmgr;",
     "            w->wfw = 0;",
     "3.10 with IFSMGR.386 (wfw311)"),
    ("WIN.INI not required",
     "    if (!f->win_ini)",
     "    if (0)",
     "SYSTEM.INI and WIN.COM with no WIN.INI (sysonly)"),
    ("WIN386.EXE and WIN200.BIN the other way round",
     "        w->ver = f->win386_exe ? WV_386 : WV_2X;",
     "        w->ver = f->win386_exe ? WV_2X : WV_386;",
     "WIN200.BIN and WIN386.EXE (win386)"),
    ("a directory of another case kept twice",
     "        if (same_dir(l[i].dir, w->dir))\r\n            return 0;",
     "        if (0 && same_dir(l[i].dir, w->dir))\r\n            return 0;",
     "the same directory in other case kept once, the first spelling kept"),
    ("a duplicate directory reported as added",
     "        if (same_dir(l[i].dir, w->dir))\r\n            return 0;",
     "        if (same_dir(l[i].dir, w->dir))\r\n            return 1;",
     "the same directory in other case kept once, the first spelling kept"),
    ("a directory's case no longer ignored",
     "    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;",
     "    return c;",
     "the same directory in other case kept once, the first spelling kept"),
    ("the name of Windows 98 Second Edition",
     '    case WV_98:  return w->se ? "Windows 98 Second Edition" : "Windows 98";',
     '    case WV_98:  return w->se ? "Windows 98 SE" : "Windows 98";',
     "Windows 98 Second Edition"),
    ("a negative list count accepted",
     "    if (n < 0 || n > MAXWIN)\r\n        return 0;",
     "    if (n > MAXWIN)\r\n        return 0;",
     "answer 32 (list count -1): 1"),
    ("a list count above capacity accepted",
     "    if (n < 0 || n > MAXWIN)\r\n        return 0;",
     "    if (n < 0)\r\n        return 0;",
     "answer 33 (list count 17): 1"),
    ("a number one past the list taken",
     "            } else if (k <= (unsigned)n) {",
     "            } else if (k <= (unsigned)n + 1) {",
     "answer 17 (list count 3): 4"),
    ("a number narrowed to 16 bits before the range check",
     "            k = strtoul(p, &e, 10);",
     "            k = (unsigned short)strtoul(p, &e, 10);",
     "answer 21 (list count 3): 65537"),
    ("a list cut short by one",
     "    for (i = k = 0; i < *n; i++)\r\n        if (take[i])\r\n            l[k++] = l[i];",
     "    for (i = k = 0; i < *n - 1; i++)\r\n        if (take[i])\r\n            l[k++] = l[i];",
     "the first and the third kept, in order"),
    ("A taken as the first one only",
     "            memset(take, 1, MAXWIN);\r\n            any = 1;",
     "            take[0] = 1;\r\n            any = 1;",
     "a"),
    ("a comma not passed over",
     "if (*p == ' ' || *p == ',' || *p == ';' || *p == '\\t' || *p == '\\r' || *p == '\\n')",
     "if (*p == ' ' || *p == ';' || *p == '\\t' || *p == '\\r' || *p == '\\n')",
     "answer 1 (list count 3): 1,3"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", required=True)
    ap.add_argument("--fixtures", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    a.fixtures = os.path.abspath(a.fixtures)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("winsalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new, named) = item
        if text.count(old) != 1:
            print("winsalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuwins.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "winstest.exe" if os.name == "nt" else "winstest")
        c = [x.replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("winsalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe, a.fixtures], cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        with open(os.path.join(d, "out.txt"), "wb") as f:
            f.write(r.stdout)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode != 1 or "FAIL " + named not in fails:
            print("winsalter: %d (%s): expected FAIL %s, got exit %d and %s" %
                  (n, what, named, r.returncode, "; ".join(fails) or "no failed check"))
            return 1
        print("winsalter: %d (%s): failed as it must, FAIL %s" % (n, what, named))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="winsalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("winsalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
