#!/usr/bin/env python3
"""busbalter.py - altered copies of src/dos/rdcubusb.c that tests/dos-host/busbmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0010, section 19.8). Each alteration
undoes one rule; the copy is written into a folder of its own, busbmodel.c is built with
it and run, and it must fail. Each alteration's text must occur exactly once.

    python busbalter.py --src rdcubusb.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("UHCI's Run/Stop not read", "(inw(io) & 0x0001) != 0", "(inw(io) & 0x0000) != 0"),
    ("UHCI's HCHalted not read", "(inw((u16)(io + 2)) & 0x0020) == 0", "0"),
    ("UHCI's decoding not asked", "!(rdcu_plt_cfg_read(bdf, 0x04, 2) & 1) || ", ""),
    ("the memory decoding not asked", "!(rdcu_plt_cfg_read(bdf, 0x04, 2) & 2) || ", ""),
    ("a window above 4 GB read", "rdcu_plt_cfg_read(bdf, 0x14, 4)) return 0;", "0) return 0;"),
    ("a window not mapped taken for no use", "if (r == 0) return 1;", "if (r == 0) return 0;"),
    ("all ones taken for no use", "if (r0 == NONE) return 1;", "if (r0 == NONE) return 0;"),
    ("OHCI's state not read", "(v & 0x000000C0UL) != 0 || ", ""),
    ("OHCI's routing not read", " || (v & 0x00000100UL) != 0", ""),
    ("Run/Stop not read", "if (rdcu_plt_rd32(r, op) & 1) return 1;", ""),
    ("EHCI's HCHalted not read", "if (!(v & 0x00001000UL)) return 1;", ""),
    ("EHCI's owner not read", "return at >= 0x40 && owned(rdcu_plt_cfg_read(bdf, at, 4));", "return 0;"),
    ("xHCI's HCHalted not read", "if (!(v & 1)) return 1;", ""),
    ("xHCI's owner not read", "return owned(v);", "return 0;"),
    ("another capability taken for the legacy one", "(legsup & 0xFF) == 1 && ", ""),
    ("xHCI's list not walked", "at = next ? at + (next << 2) : 0;", "at = 0;"),
    ("a capability past the window taken for no use", "if (at > XHCI_WINDOW - 4) return 1;",
     "if (at > XHCI_WINDOW - 4) return 0;"),
    ("an unended list taken for no use", "return at != 0;", "return 0;"),
    ("a device's later functions not read", "bdf = at + 8;", "bdf = at + 8; else bdf = at + 8;"),
    ("the first bus alone", "(bdf >> 8) <= last", "(bdf >> 8) == 0"),
    ("no PCI BIOS not asked", "if (last == NONE) return 0;", "if (last == NONE) last = 0;"),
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
        sys.exit("busbalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii").replace("\r\n", "\n")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("busbalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcubusb.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "busbmodel.exe" if os.name == "nt" else "busbmodel")
        c = [x.replace("{src}", src).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("busbalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if r.returncode != 1 or not fails:
            print("busbalter: %d (%s): busbmodel did not fail the altered copy by a check (exit %d)" % (n, what, r.returncode))
            return 1
        else:
            print("busbalter: %d (%s): failed as it must, %d check(s), the first: %s" %
                  (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("busbalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
