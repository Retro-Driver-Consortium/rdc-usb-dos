#!/usr/bin/env python3
"""oscemu.py - the emulator's three SSDTs for tests/dos-host/oscmodel.c, taken from rdc-usb-core.

Written new in rdc-usb-dos; test code (design record 0034, section 11.5, lane D7). The ASM4242's
ACPI route recognises a firmware by its code: the build read on a board, and, in the qemu flavour,
the builds of the usb4-emu emulator. oscmodel.c gives the handover the emulator's tables of its
build 1 with --osi, which rdc-usb-core's own host test of that half holds whole
(tests/xhci98/test_cm_osc.c: osi1Cmn, osi1Dus, osi1Osc). They are read from the core's checkout
at build time and written into a header in the build's own folder, so that no copy of them is
kept in this repository.

    python oscemu.py --core DIR --out FILE

DIR is rdc-usb-core's checkout; FILE the header to write (oscemu.h).
"""
import argparse
import os
import re
import sys

NAMES = [("osi1Cmn", "osc_emu_cmn"), ("osi1Dus", "osc_emu_dus"), ("osi1Osc", "osc_emu_osc")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--core", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    src = os.path.join(a.core, "tests", "xhci98", "test_cm_osc.c")
    with open(src, "rb") as f:
        text = f.read().decode("ascii")
    out = ["/* oscemu.h - written by tests/dos-host/oscemu.py from rdc-usb-core's",
           "   tests/xhci98/test_cm_osc.c: usb4-emu's three SSDTs of its build 1 with --osi. */"]
    for theirs, ours in NAMES:
        m = re.search(r"static const UCHAR %s\[(\d+)\] = \{([^}]*)\};" % theirs, text)
        if m is None:
            sys.exit("oscemu: %s not found in %s" % (theirs, src))
        body = [b for b in re.split(r"[\s,]+", m.group(2)) if b]
        if len(body) != int(m.group(1)) or not all(re.fullmatch(r"0x[0-9A-Fa-f]{2}", b) for b in body):
            sys.exit("oscemu: %s in %s is not %s bytes" % (theirs, src, m.group(1)))
        out.append("static const unsigned char %s[%d] = {" % (ours, len(body)))
        for i in range(0, len(body), 12):
            out.append("    " + ", ".join(body[i:i + 12]) + ",")
        out.append("};")
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "wb") as f:
        f.write(("\r\n".join(out) + "\r\n").encode("ascii"))
    print("oscemu: %s written from %s" % (a.out, src))


if __name__ == "__main__":
    main()
