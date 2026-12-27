#!/usr/bin/env python3
"""tboalter.py - altered copies of src/dos/rdcutbo.c that tests/dos-host/tbomodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, section 6 and 11, lane D5). Each
alteration undoes one rule of rdcutbo.c; the copy is written into a folder of its own,
tbomodel.c is built with it and run, and it must fail. Each alteration's text must occur
exactly once in rdcutbo.c.

    python tboalter.py --src rdcutbo.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the /NOTBUSB switch not applied to the USB3 tunnel",
     "o->cm[RDCU_TBO_CM_USB3_TUNNEL] = 0;",
     "o->cm[RDCU_TBO_CM_USB3_TUNNEL] = 1;"),
    ("the USB3 tunnel cleared without /NOTBUSB",
     "    if (o->notbusb) {",
     "    if (1) {"),
    ("/NOTB not stored",
     "    o->notb = (opts2 & RDCU_TBO_NOTB) != 0;",
     "    o->notb = 0;"),
    ("/NOTBPCIE not stored",
     "    o->notbcie = (opts2 & RDCU_TBO_NOTBPCIE) != 0;",
     "    o->notbcie = 0;"),
    ("/NOTBUSB's flag not stored",
     "    o->notbusb = (opts2 & RDCU_TBO_NOTBUSB) != 0;",
     "    o->notbusb = 0;"),
    ("/PCIHP not stored",
     "    o->pcihp = (opts2 & RDCU_TBO_PCIHP) != 0;",
     "    o->pcihp = 0;"),
    ("a connection manager default not the core's",
     "    o->cm[0] = 1;                       /* RdcUsbCmMode: automatic */",
     "    o->cm[0] = 0;                       /* RdcUsbCmMode: automatic */"),
    ("the /NOTBPCIE switch not applied to the PCI Express tunnel",
     "o->cm[RDCU_TBO_CM_PCIE_TUNNEL] = 0;",
     "o->cm[RDCU_TBO_CM_PCIE_TUNNEL] = 1;"),
    ("the PCI Express tunnel cleared without /NOTBPCIE",
     "    if (o->notbcie) {",
     "    if (1) {"),
    ("the PCI Express tunnel's default not the core's",
     "    o->cm[RDCU_TBO_CM_PCIE_TUNNEL] = RDCU_TBO_CM_PCIE_DEFAULT;",
     "    o->cm[RDCU_TBO_CM_PCIE_TUNNEL] = 0;"),
    ("the hot plug's enable not at its default",
     "    o->pcihp_set[RDCU_TBO_PCIHP_ENABLE] = RDCU_TBO_PCIHP_ENABLE_DEFAULT;",
     "    o->pcihp_set[RDCU_TBO_PCIHP_ENABLE] = 0;"),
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
        sys.exit("tboalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("tboalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcutbo.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "tbomodel.exe" if os.name == "nt" else "tbomodel")
        c = [x.replace("{src}", src).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("tboalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if r.returncode != 1 or not fails:
            print("tboalter: %d (%s): tbomodel did not fail the altered copy by a check (exit %d)" % (n, what, r.returncode))
            return 1
        else:
            print("tboalter: %d (%s): failed as it must, %d check(s), the first: %s" %
                  (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("tboalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
