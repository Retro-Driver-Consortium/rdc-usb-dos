#!/usr/bin/env python3
"""hidealter.py - altered copies of src/dos/rdcuos.c that tests/dos-host/hidemodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0008, section 10; record 0002,
section 4.12's option (b)). Each alteration undoes one rule of the answer a function
left gives the core (RDCU_HIDE_ID at offset 0, its header type at 0Eh as found,
all ones elsewhere, the interrupt table's line read as found), or one rule of the
boot disk's controller left by EDD 3.0 (rdcu_hide_boot); the copy is written into a
folder of its own, hidemodel.c is built with it and run, and it must fail. Each
alteration's text must occur exactly once in rdcuos.c, so that an edit of the file
that moves the text stops this script rather than leaving the alteration a no-op.

    python hidealter.py --src rdcuos.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy and {exe} for the program to
build. An altered copy may leave code unreachable, so the command should not make
warnings errors.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("a function left answered not hidden (its identity all ones)",
     "    if (off == 0) return RDCU_HIDE_ID;",
     "    if (off == 0) return 0xFFFFFFFFUL;"),
    ("the header type at 0Eh not kept as found",
     "    if (off == 0x0C) return rd(bdf, 0x0C) | 0xFF00FFFFUL;",
     "    if (off == 0x0C) return 0xFFFFFFFFUL;"),
    ("the interrupt table's line not read as found",
     "    if (lines && off == 0x3C) return rd(bdf, 0x3C);",
     "    ;"),
    ("the boot disk's flag not asked",
     "    if (in == NULL || in->magic != RDCU_HCSW_MAGIC || (in->given & RDCU_HCSW_BOOT) == 0) return 0;",
     "    if (in == NULL || in->magic != RDCU_HCSW_MAGIC) return 0;"),
    ("the boot disk's block magic not checked",
     "    if (in == NULL || in->magic != RDCU_HCSW_MAGIC || (in->given & RDCU_HCSW_BOOT) == 0) return 0;",
     "    if (in == NULL || (in->given & RDCU_HCSW_BOOT) == 0) return 0;"),
    ("the boot disk's group trusted when the table overflowed",
     "    if (t->more != 0) return 1;",
     "    ;"),
    ("the boot disk's device path not checked",
     "    if (!rdcu_edd_pci_usb(in->boot, &b)) return 1;",
     "    ;"),
    ("the boot disk's group not left whole",
     "            g = t->hc[i].group;",
     "            g = b;"),
    ("a controller left already overwritten with the boot disk's reason",
     "        if (h->why == RDCU_HW_TAKEN) {",
     "        if (1) {"),
    ("a device path naming no controller answered taken",
     "    if (!found) return 1;",
     "    if (!found) return 0;"),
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
        sys.exit("hidealter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("hidealter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuos.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "hidemodel.exe" if os.name == "nt" else "hidemodel")
        c = [x.replace("{dir}", d).replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("hidealter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("FAIL")]
        if r.returncode == 0:
            print("hidealter: %d (%s): hidemodel passed the altered copy" % (n, what))
            return 1
        else:
            print("hidealter: %d (%s): failed as it must, %d check(s), the first: %s" %
                  (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="hidealter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("hidealter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
