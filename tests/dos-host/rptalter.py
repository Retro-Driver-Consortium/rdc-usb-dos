#!/usr/bin/env python3
"""rptalter.py - altered copies of src/dos/rdcurpt.c that tests/dos-host/rptmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0002, section 4.50). Each alteration
changes one thing of INIT's proof lines as the image words them: a word, a width, a line's
order, the error mark, the counter's or the switch's choice, the bound of a call's
microseconds, the answer. The copy is written into a folder of its own, rptmodel.c is built
with that folder first on the include path and run, and it must fail. Each alteration's
text must occur exactly once in rdcurpt.c.

    python rptalter.py --src rdcurpt.c --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder and {exe} for the
program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the major digit of a version two digits", 'rp_put("%X.%02X", (v >> 8) & 15', 'rp_put("%02X.%02X", (v >> 8) & 15'),
    ("the major digit not masked to one", '(v >> 8) & 15, v & 255);', '(v >> 8) & 255, v & 255);'),
    ("the revision not said", '    rp_put(", revision ");\n', '    rp_put(" ");\n'),
    ("the physical address in fewer digits", "locked at physical %08lXh", "locked at physical %lXh"),
    ("the counter's line on a processor without one", "if (p->flags & RDCU_PF_TSC) rp_put", "if (1) rp_put"),
    ("the init entry's failure not an error line", '"\\1RDCUDOS: the init entry failed', '"RDCUDOS: the init entry failed'),
    ("the lines go on past the init entry's failure", "        return 1;\n    }\n    if (r->vcpi)", "    }\n    if (r->vcpi)"),
    ("the init entry's failure answered as passed", "        return 1;\n    }\n    if (r->vcpi)", "        return 0;\n    }\n    if (r->vcpi)"),
    ("A20 by XMS and by port 92h swapped", 'r->a20 == 1 ? "turned on by XMS', 'r->a20 == 2 ? "turned on by XMS'),
    ("A20 said on the VCPI switch", '        rp_put(": the VCPI switch\\r\\n");', '        rp_put(": the VCPI switch, A20 was on\\r\\n");'),
    ("the self-test's entry result not read", "if (r->test_ret == 0 && t->failed == 0)", "if (t->failed == 0)"),
    ("the checks' bits in more than two digits", "t->failed & 255, t->run & 255", "t->failed, t->run"),
    ("the self-test's failure not an error line", '"\\1RDCUDOS: self-test FAILED', '"RDCUDOS: self-test FAILED'),
    ("the XMS view's failure not an error line", '"\\1RDCUDOS: the XMS driver\'s view of the block does NOT', '"RDCUDOS: the XMS driver\'s view of the block does NOT'),
    ("the stack's size the high end alone", "t->stack_hi - t->stack_lo", "t->stack_hi"),
    ("the calls' order swapped", "    rp_us(sh->last[0], sh->khz);", "    rp_us(sh->last[1], sh->khz);"),
    ("microseconds wherever there is a counter", "if (khz == 0 || hi >= khz)", "if (khz == 0)"),
    ("the bound one short", "if (khz == 0 || hi >= khz)", "if (khz == 0 || hi > khz)"),
    ("the product's high word without the low half's carry", "+ (((t & 0xFFFFUL) * 1000UL) >> 16)) >> 16", ") >> 16"),
    ("the segment in fewer digits", "at segment %04lXh", "at segment %lXh"),
    ("the answer passed on a failed check", "return r->test_ret != 0 || t->failed != 0 || !r->xview;", "return r->test_ret != 0 || t->failed != 0;"),
    ("the answer passed on a refused entry", "return r->test_ret != 0 || t->failed != 0 || !r->xview;", "return t->failed != 0 || !r->xview;"),
    ("the buffer's end not kept", "rp_size - rp_n, fmt, ap);", "rp_size + 8 - rp_n, fmt, ap);"),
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
        sys.exit("rptalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii").replace("\r\n", "\n")   # the alterations are written with LF
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("rptalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcurpt.c"), "wb") as f:
            f.write(text.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        exe = os.path.join(d, "rptmodel.exe" if os.name == "nt" else "rptmodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("rptalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("rptalter: %d (%s): rptmodel passed the altered copy" % (n, what))
            return 1
        else:
            print("rptalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("rptalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
