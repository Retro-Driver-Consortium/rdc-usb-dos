#!/usr/bin/env python3
"""hidhostalter.py - altered copies of src/dos/rdcuhid.c that tests/dos-host/hidhostmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0049, section 6). Each alteration undoes
one rule of how the HID timer serves the DOS pointer block when the class is not registered
(/NOHID): the pointer's poll for each timer call, and only where a block is given in the DOS
mode. The copy is written into a folder of its own, hidhostmodel.c is built with it and run,
and it must fail. Each alteration's text must occur exactly once in rdcuhid.c.

    python hidhostalter.py --src rdcuhid.c --work DIR -- <the compile command>

In the compile command, {dir} stands for the altered copy's folder (put first on the include
path) and {src} for the altered copy and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("a burst at the gap of a hand's keys", "    if (n >= KEY_BURST) bursting = 1;", "    if (0) bursting = 1;"),
    ("a burst's end written past the BIOS's buffer", "gap_passed() && burst_may(room)", "gap_passed()"),
    ("a burst that does not end", "    if (ring_head == ring_tail) bursting = 0; ", "    ; "),
    ("a chord handed on as a burst", "#define KEY_BURST       16 ", "#define KEY_BURST       2 "),
    ("a burst written past the BIOS's buffer", "k && burst_may(room); k--", "k; k--"),
    ("a burst's release held for room", " || ring[ring_head].brk;", ";"),
    ("a burst handed on by the call and not by the time", "    k = (now - last_out_ms) / KEY_BURST_MS;", "    k = 1;"),
    ("a burst kept for ever where nobody reads", "now - bios_ms >= KEY_IDLE_MS", "0"),
    ("a full ring drops the new event", "        ring_out();\r\n        last_out_ms", "        return;\r\n        last_out_ms"),
    ("a full ring handed on whole", "        ring_out();\r\n        last_out_ms", "        while (ring_head != ring_tail) ring_out();\r\n        n = 1;\r\n        last_out_ms"),
    ("a full ring that stays full", "        last_out_ms = last; ", "        ; "),
    ("the unregistered timer returns early without the pointer's poll",
     "        if (external_pointer) rdcu_kq_poll();\r\n",
     ""),
    ("the pointer block taken in the boot mode",
     "external_pointer = p->mode == RDCU_MODE_DOS && p->ptr_lin != 0;",
     "external_pointer = p->ptr_lin != 0;"),
    ("the pointer block assumed without an address",
     "external_pointer = p->mode == RDCU_MODE_DOS && p->ptr_lin != 0;",
     "external_pointer = p->mode == RDCU_MODE_DOS;"),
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
        sys.exit("hidhostalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")

    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("hidhostalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcuhid.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "hidhostmodel.exe" if os.name == "nt" else "hidhostmodel")
        c = [x.replace("{dir}", d).replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("hidhostalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if "FAIL" in ln]
        if r.returncode == 0:
            print("hidhostalter: %d (%s): hidhostmodel passed the altered copy" % (n, what))
            return 1
        print("hidhostalter: %d (%s): failed as it must, %d check(s), the first: %s" %
              (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="hidhostalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("hidhostalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
