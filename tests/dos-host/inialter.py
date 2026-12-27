#!/usr/bin/env python3
"""inialter.py - altered copies of src/common/rdcuini.c that tests/dos-host/inimodel.c
must fail.

Written new in rdc-usb-dos; test code (design record 0035, section 5; roadmap
question 834). Each alteration undoes one rule the parser keeps: the section's
name or a key in either case, a CR before its LF, a comment, a value out of
range taken as the nearer bound, a negative number, one number for both
channels, an unknown key logged, a section not this file's leaving the one
before it, the seventeenth record replacing the oldest, the name key read and
passed over, the mute value's bound, a source word, a value too long, and the path's
zero. The copy is written into a folder of its own, inimodel.c is built with
that folder first on the include path and run, and it must fail. Each
alteration's text must occur exactly once in rdcuini.c.

    python inialter.py --src rdcuini.c --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder, {exe} for
the program to build and {src} for the altered copy.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

CR = "\r\n"

ALTERATIONS = [
    ("the section's name compared in one case only",
     "upper(s[i]) != upper(RDCU_INI_SECTION[i])",
     "s[i] != RDCU_INI_SECTION[i]"),
    ("the keys and the source words compared in one case only",
     "if (!b[i] || upper(a[i]) != upper(b[i])) return 0;",
     "if (!b[i] || a[i] != b[i]) return 0;"),
    ("a CR before the LF left in the line",
     "        if (m && s[m - 1] == '\\r') m--;" + CR,
     "        m = m;" + CR),
    ("'#' not read as a comment",
     "    if (s[0] == ';' || s[0] == '#') return;" + CR,
     "    if (s[0] == ';') return;" + CR),
    ("a number past the bound not held to it",
     "        if (val > hi / 10 || (val == hi / 10 && d > hi % 10)) val = hi;" + CR +
     "        else val = val * 10 + d;" + CR,
     "        if (0) val = hi;" + CR +
     "        else val = val * 10 + d;" + CR),
    ("a negative number not taken to the nearer bound",
     "        neg = s[i] == '-';",
     "        neg = 0;"),
    ("one number not taken for both channels",
     "        *pair = left | (left << 16);",
     "        *pair = left;"),
    ("an unknown key passed over without its line",
     "    if (k == IK_COUNT) {" + CR,
     "    if (k == IK_COUNT) {" + CR + "        return;" + CR),
    ("a section not this file's leaves the section before it",
     "            p->cur = -1;" + CR,
     "            ;" + CR),
    ("the seventeenth record refused, not replacing the oldest",
     "    if (p->n < p->max) i = p->n++;" + CR + "    else {" + CR,
     "    if (p->n < p->max) i = p->n++;" + CR + "    else return -1;" + CR + "    {" + CR),
    ("the name key not passed over",
     "        return;                                 /* for a reader, not used */",
     "        break;"),
    ("the mute value held to 2",
     "        if (!dec(val, vn, 1, &v)) break;",
     "        if (!dec(val, vn, 2, &v)) break;"),
    ("MIC taken for LINE",
     '    { "MIC", RDCU_AS_MIC },',
     '    { "MIC", RDCU_AS_LINE },'),
    ("a value too long not held",
     "    if (kn > RDCU_INI_KEYMAX || vn > RDCU_INI_VALMAX) {",
     "    if (kn > RDCU_INI_KEYMAX) {"),
    ("an empty path replaced by the plain file name",
     "    if (path != 0) {" + CR,
     "    if (path && !*path) path = RDCU_INI_NAME;" + CR + "    if (path != 0) {" + CR),
    ("the path's zero not written",
     "    out[i] = 0;" + CR + "    return i + 1;" + CR + "}",
     "    return i;" + CR + "}"),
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
        sys.exit("inialter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("inialter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuini.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "inimodel.exe" if os.name == "nt" else "inimodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe).replace("{src}", src) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("inialter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL") or "FAIL" in ln]
        if r.returncode == 0:
            print("inialter: %d (%s): inimodel passed the altered copy" % (n, what))
            return 1
        else:
            print("inialter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("inialter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
