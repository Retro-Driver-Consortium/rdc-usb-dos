#!/usr/bin/env python3
"""camfalter.py - altered copies of src/dostools/rdcucamf.c that tests/dostool/camftest.c must fail.

Written new in rdc-usb-dos; test code (roadmap Phase 9, task 9.3). Each alteration undoes
one rule of the camera frame files: a coefficient of the colour conversion, a field of the
BMP header, the rows' order or padding, the frame's length, the widest row, or the check that makes a file
a JPEG. The copy is written into a folder of its own, camftest.c is built with it and run,
and it must fail. A test that passes an altered copy proves nothing about that rule. Each
alteration's text must occur exactly once in rdcucamf.c, so that an edit of the file that
moves the text stops this script rather than leaving the alteration a no-op.

    python camfalter.py --src rdcucamf.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy, {inc} for its folder and {exe}
for the program to build; the command is run with the environment as given, then {exe} is
run. An altered copy may leave code unreachable or a variable unused, so the command
should not make warnings errors.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

N = "\r\n"

ALTERATIONS = [
    # the colour conversion
    ("the luma range's 16 taken out",
     "long y = i - 16, c = i - 128;", "long y = i, c = i - 128;"),
    ("the blue difference's coefficient",
     "ubt[i] = (short)((c * 132201L", "ubt[i] = (short)((c * 116130L"),
    ("the red difference's coefficient",
     "vrt[i] = (short)((c * 104597L", "vrt[i] = (short)((c * 91881L"),
    ("the green's blue coefficient",
     "ugt[i] = (short)((-c * 25675L", "ugt[i] = (short)((-c * 22554L"),
    ("the green's red coefficient",
     "vgt[i] = (short)((-c * 53279L", "vgt[i] = (short)((-c * 46802L"),
    ("a clamp off by one",
     "i < 384 ? 0 :", "i < 384 ? 1 :"),
    # the BMP header
    ("a top-down image",
     "put32(hdr + 22, h);", "put32(hdr + 22, 0 - (unsigned long)h);"),
    ("32 bits a pixel",
     "put16(hdr + 28, 24);", "put16(hdr + 28, 32);"),
    ("the rows' bytes without their padding",
     "put32(hdr + 34, stride * h);", "put32(hdr + 34, (unsigned long)w * 3 * h);"),
    ("the file's size two short",
     "put32(hdr + 2, size);", "put32(hdr + 2, size - 2);"),
    ("the first pixel at the information header",
     "put32(hdr + 10, CF_BMP_HDR);", "put32(hdr + 10, 40);"),
    # the rows
    ("both YUY2 pixels from the first Y",
     "y1 = yrow[2];", "y1 = yrow[0];"),
    ("NV12's U and V exchanged",
     "u = uvrow[x];" + N + "            v = uvrow[x + 1];",
     "u = uvrow[x + 1];" + N + "            v = uvrow[x];"),
    ("the rows written top-down",
     "for (y = h; y-- > 0; )", "for (y = 0; y < h; y++)"),
    ("the rows' padding not written",
     "if (stride > r && wr(f, pad, stride - r))", "if (0 && wr(f, pad, stride - r))"),
    # the frames' sizes and checking
    ("a short frame taken",
     "    if (len < need)" + N + "        return CF_E_FRAME;", ""),
    ("NV12's size without its U and V half",
     "return n + n / 2;", "return n;"),
    ("an odd width's frame taken",
     "if ((w & 1) || w > 0xFFFFFFFFUL / 2 / h)", "if (w > 0xFFFFFFFFUL / 2 / h)"),
    ("a BMP size past 32 bits taken",
     "    if (rows > (0xFFFFFFFFUL - CF_BMP_HDR) / stride)" + N + "        return 0;", ""),
    ("an odd width's row taken",
     "if (!w || (w & 1) || w > CF_MAX_W)", "if (!w || w > CF_MAX_W)"),
    ("a row wider than CF_MAX_W converted",
     "if (!w || (w & 1) || w > CF_MAX_W)", "if (!w || (w & 1))"),
    ("a BMP wider than CF_MAX_W sized",
     "if (!w || !h || w > CF_MAX_W)", "if (!w || !h)"),
    # the JPEG
    ("no SOI or EOI checked",
     "if (len < 4 || frame[0] != 0xFF || frame[1] != 0xD8" + N +
     "            || frame[len - 2] != 0xFF || frame[len - 1] != 0xD9)", "if (0)"),
    ("no EOI checked",
     " || frame[len - 2] != 0xFF || frame[len - 1] != 0xD9", ""),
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
        sys.exit("camfalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("camfalter: %d (%s): its text occurs %d times in %s"
                  % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcucamf.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "camftest.exe" if os.name == "nt" else "camftest")
        c = [x.replace("{src}", src).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("camfalter: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("camfalter: %d (%s): camftest passed the altered copy" % (n, what))
            return 1
        else:
            print("camfalter: %d (%s): failed as it must, %s"
                  % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("camfalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
