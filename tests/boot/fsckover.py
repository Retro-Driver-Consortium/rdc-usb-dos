#!/usr/bin/env python3
"""fsckover.py - completes a boot leg whose host fsck was deferred (bootrun.py
--host-fsck-deferred, --case serve and handover; design record 0046).

Test code, not a driver of this project. The leg's run left result.json with the check
"host fsck.fat -n" reading DEFERRED, the leg INCOMPLETE (exit 3), and the SHA-256 of its
overlay's base image (and, from this rig on, of the overlay and its first partition). Given
the saved overlay (stick.qcow2) and that result.json, this script:

- refuses (exit 2, nothing written) unless the run deferred its host fsck, the overlay is one
  qcow2 over one raw base image, and that base image's SHA-256 is the one the run recorded
  (and, with --log, one of the run log's "sha256 HASH NAME" lines);
- converts the overlay, takes its first MBR partition with bootrun.py's own rules (the 55AA
  signature, a type byte, the partition inside the image) and runs fsck.fat -n on it in WSL;
- refuses where the run recorded the partition's SHA-256 and the extracted one differs;
- writes the verdict into result.json (the check true or false, "fsck_saved" with the hashes
  that tie the overlay to the run) and fsck.fat's output into fsck.txt beside it.

The verdict is bootrun.py's: exit 0 with no finding; exit 1 with only "Free cluster summary
wrong" and its "Auto-correcting." and "Leaving filesystem unchanged." lines, on FreeDOS 1.4
only; anything else fails. Exit 0 PASS, 1 FAIL, 3 still INCOMPLETE (no checker here),
2 refused.

    python fsckover.py --result RUN/result.json --overlay stick.qcow2 --qemu-img QEMU-IMG
        [--log RUN.LOG]

Every path is an argument; nothing here names a machine. Python 3 with pyfatfs (bootrun.py
imports hostrun.py, which needs it) and WSL with /usr/sbin/fsck.fat.
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bootrun  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--result", required=True, help="the leg run's result.json, updated in place")
    ap.add_argument("--overlay", required=True, help="the run's saved stick.qcow2")
    ap.add_argument("--qemu-img", required=True)
    ap.add_argument("--log", help="the run's log, whose sha256 lines must name the base image")
    a = ap.parse_args()
    return bootrun.check_saved(a.result, a.overlay, a.qemu_img, a.log)


if __name__ == "__main__":
    sys.exit(main())
