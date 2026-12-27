#!/usr/bin/env python3
"""Run the frame model against altered copies of the DOS test sampler."""
import argparse
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar  # noqa: E402

ALTERATIONS = [
    ("UHCI wraps at the list index", '0x07FF, 1000', '0x03FF, 1000'),
    ("OHCI uses one bit too few", '0xFFFF, 1000', '0x7FFF, 1000'),
    ("EHCI wraps at the list index", '"EHCI", 0x3FFF', '"EHCI", 0x1FFF'),
    ("xHCI uses the unmasked RTSOFF", ' & 0xFFFFFFE0UL;', ';'),
    ("xHCI uses one bit too few", '"xHCI", 0x3FFF', '"xHCI", 0x1FFF'),
    ("microframes measured as frames", '"EHCI", 0x3FFF,  125', '"EHCI", 0x3FFF, 1000'),
    ("early comparison", 'FRAME_MIN_US    100000UL', 'FRAME_MIN_US     99000UL'),
    ("250 ms excluded", 'elapsed > FRAME_MAX_US / 1000', 'elapsed >= FRAME_MAX_US / 1000'),
    ("long hardware window used", ' || frame_us > FRAME_MAX_US', ''),
    ("slow xHCI compared",
     ' ||\r\n            (h->type == HCC_XHCI && host_us > frame_us && diff > FRAME_LIMIT_US)', ''),
    ("slow xHCI latches mismatch", '++f->skipped;\r\n            if (!f->inconclusive)',
     '++f->skipped;\r\n            f->mismatch = 1;\r\n            if (!f->inconclusive)'),
    ("other controllers can lag", 'h->type == HCC_XHCI && host_us > frame_us', 'host_us > frame_us'),
    ("fast xHCI skipped", ' && host_us > frame_us && diff', ' && diff'),
    ("short xHCI pauses accumulate", 'h->type == HCC_XHCI && host_us > frame_us',
     'h->type == HCC_XHCI && host_us >= FRAME_MIN_US && host_us > frame_us'),
    ("partial xHCI pauses compared", 'h->type == HCC_XHCI && host_us > frame_us',
     'h->type == HCC_XHCI && frame_us == 0 && host_us > frame_us'),
    ("exact xHCI tolerance skipped", 'diff > FRAME_LIMIT_US))', 'diff >= FRAME_LIMIT_US))'),
    ("exact comparison tolerance rejected", 'diff > FRAME_LIMIT_US && !f->mismatch',
     'diff >= FRAME_LIMIT_US && !f->mismatch'),
    ("stationary host clock stalls comparison", 'host_us < FRAME_MIN_US &&', 'host_us < FRAME_MIN_US ||'),
    ("skew accepted", 'rdcu_ms() - now > 1', 'rdcu_ms() - now > 2'),
    ("invalid sample keeps baseline", '        f->valid = 0;', '        f->valid = f->valid;'),
    ("stop loss is ignored", 'h->cancel == RDCU_CANCEL_NONE', '1'),
    ("halted UHCI sampled", ' || (inw((u16)(h->bar + 2)) & 0x20)', ''),
    ("restart keeps baseline", 'f->valid = f->compared', 'f->compared'),
    ("repeated mismatch logged", ' && !f->mismatch', ''),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True, type=Path)
    ap.add_argument("--work", required=True, type=Path)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    cmd = a.cmd[1:] if a.cmd[:1] == ["--"] else a.cmd
    if not cmd:
        ap.error("no compile command")
    text = a.src.read_bytes().decode("ascii")
    work = a.work.resolve()
    slots = altpar.fresh_model_slots()

    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("framealter: %d (%s): expected one occurrence of %r" % (n, what, old))
            return 1
        d = work / ("a%02d" % n)
        d.mkdir(parents=True, exist_ok=True)
        (d / "rdcufrm.c").write_bytes(text.replace(old, new).encode("ascii"))
        exe = d / ("framemodel.exe" if sys.platform == "win32" else "framemodel")
        c = [x.replace("{exe}", str(exe)).replace("{dir}", str(d)) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode:
            print("framealter: %d (%s): build failed:\n%s" %
                  (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run_fresh_model(str(exe), d, slots)
        except subprocess.TimeoutExpired:
            print("framealter: %d (%s): model exceeded its time limit" % (n, what))
            return 1
        fail = next((s for s in r.stdout.decode("ascii", "replace").splitlines()
                     if s.startswith("FAILED ")), "")
        if r.returncode != 1 or not fail:
            print("framealter: %d (%s): no failed check (exit %d)" % (n, what, r.returncode))
            return 1
        print("framealter: %d (%s): %s" % (n, what, fail))
        return 0

    results = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                                 suite="framealter", name=lambda item: item[1][0])
    if results is None:
        return 130
    bad = sum(results)
    print("framealter: %d altered copies, %d not failed as they must" % (len(results), bad))
    return int(bad != 0)


if __name__ == "__main__":
    sys.exit(main())
