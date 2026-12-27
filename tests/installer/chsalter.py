#!/usr/bin/env python3
"""chsalter.py - altered copies of src/installer/rdcuchs.c that tests/installer/chstest.c must fail.

Written new in rdc-usb-dos; test code (design record 0053, section 3). Each alteration undoes one
rule of the file of choices between SETUP.EXE and RDCUINS.EXE: a value it holds, a form it
refuses, its last line. The copy is written into a folder of its own, chstest.c is built with it
and run, and it must fail. Each alteration's text must occur exactly once in the file.

    python chsalter.py --src FILE --work DIR [--jobs N] -- <the compile command>

--src is src/installer/rdcuchs.c. In the compile command, {src} stands for the altered copy and
{exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ('a blank taken in a path',
     "*p <= ' ' || *p > '~'",
     "*p < ' ' || *p > '~'"),
    ('a character past ASCII taken in a path',
     "*p <= ' ' || *p > '~'",
     "(*p > 0 && *p <= ' ')"),
    ('a name of nine characters taken',
     '++part > 8',
     '++part > 9'),
    ('an extension of four characters taken',
     '++ext > 3',
     '++ext > 4'),
    ('a dot at the end taken',
     'return part && ext != 0;',
     'return part;'),
    ('a slash at the end taken',
     'return part && ext != 0;',
     'return ext != 0;'),
    ('a dot at the end of a folder taken',
     'if (!part || ext == 0)',
     'if (!part)'),
    ('no room kept for a file name',
     'strlen(p) >= PMAX - 16 ||',
     'strlen(p) >= PMAX ||'),
    ('Windows for Workgroups taken for Windows 3.1',
     '!IS9X(&w[i]) && !w[i].wfw',
     '!IS9X(&w[i])'),
    ('Windows 95 taken for Windows 3.1',
     '!IS9X(&w[i]) && !w[i].wfw',
     '!w[i].wfw'),
    ('the kind left out of the comparison',
     'a->ver == b->ver && chs_kind(a) == chs_kind(b)',
     'a->ver == b->ver'),
    ('a version number of six digits taken',
     'd < 1 || d > 5',
     'd < 1'),
    ('a root taken as the folder',
     '!c->dir[3] || ',
     ''),
    ('a folder longer than Setup takes',
     'strlen(c->dir) > CHS_DIR || ',
     ''),
    ('any word taken as the installed version',
     '!ver_ok(c->inst))',
     '0)'),
    ('a Windows folder not looked at',
     'if (!chs_path_ok(c->win[i].dir))',
     'if (0)'),
    ('the longest list not in the limit',
     'if (n + PMAX + 64 > max)',
     'if (n + 2 * PMAX + 1024 > max)'),
    ('the way back turned round',
     'c->to_win ? "Windows" : "Prompt"',
     'c->to_win ? "Prompt" : "Windows"'),
    ('a line end without CR taken',
     "return p[0] == '\\r' && p[1] == '\\n' ? p + 2 : NULL;",
     "return p[0] == '\\r' ? p + 2 : *p ? p + 1 : NULL;"),
    ('any box value taken',
     '(strcmp(s, "0") && strcmp(s, "1"))',
     '0'),
    ('the longest text not looked at',
     '!len || len > CHS_BYTES',
     '!len'),
    ('a list longer than the limit taken',
     'if (c->n == MAXWIN || ',
     'if ('),
    ('no blank before the folder',
     "s[5] != ' ')",
     '0)'),
    ('a kind with no meaning taken',
     'if (chs_kind(w) != s[4])',
     'if (0)'),
    ('bytes after the end taken',
     'if (!q || (unsigned)(q - buf) != len)',
     'if (!q)'),
    ('the last line not compared',
     'if (strcmp(again, s))',
     'if (0)'),
    ('the choices left behind after a refusal',
     'bad:\r\n    memset(c, 0, sizeof(*c));',
     'bad:'),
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
        sys.exit("chsalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("chsalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuchs.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "chstest.exe" if os.name == "nt" else "chstest")
        c = [x.replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("chsalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        with open(os.path.join(d, "out.txt"), "wb") as f:
            f.write(r.stdout)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("chsalter: %d (%s): chstest passed the altered copy" % (n, what))
            return 1
        else:
            print("chsalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="chsalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("chsalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
