#!/usr/bin/env python3
"""vnvmalt.py - altered copies of src/vxd/rdcuvnvm.c that tests/win386/vnvmmod.c must fail.

Written new in rdc-usb-dos; test code (design record 0010, section 25). Each alteration
undoes one rule of the enhanced mode NVMe host; the altered file is written into a folder of
its own, vnvmmod.c is built with it, and it must fail by a check: exit 1 with a FAILED line.
Each alteration's text must occur exactly once in the file.

    python vnvmalt.py --src REPO --work DIR -- <the compile command>

In the compile command, {exe} is the program to build and {dir} the folder of the copy,
which must come before src/vxd on the include path.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

SOURCE = "rdcuvnvm.c"
ALTERATIONS = [
    ("any port above the drive taken as one whose slot takes a card",
     "if ((cfg(loc, cap) & 0x01000000UL) && (cfg(loc, cap + 0x14) & 0x40)) return 1;",
     "return 1;"),
    ("the computer's own drive not refused",
     "    if (!behind_hot_plug(loc >> 8)) return",
     "    if (0) return"),
    ("the identity not compared",
     "    if (cfg(loc, 0) != ((u32)r->device << 16 | r->vendor) || cfg(loc, 8) != r->class_rev ||",
     "    if (cfg(loc, 8) != r->class_rev ||"),
    ("BAR0 not compared",
     "|| (b0 & ~0xFUL) != r->bar0 ||",
     "||"),
    ("another offer's row taken",
     "r->flags || r->generation != generation",
     "r->flags"),
    ("Bus Master on accepted",
     "    if (cmd == 0xFFFFUL || (cmd & CMD_BM)) return \"Bus Master",
     "    if (cmd == 0xFFFFUL) return \"Bus Master"),
    ("an enabled controller taken",
     "        if (cc == 0xFFFFFFFFUL || (cc & 1)) {",
     "        if (cc == 0xFFFFFFFFUL) {"),
    ("the stop writes no cache",
     "rdcunv_flush(c->core, c->disk[k].nsid) != RDCUNV_OK)",
     "0)"),
    ("the stop leaves it mastering the bus",
     "        if (!fence_cmd(c) && may_write(c) && !stopped && !link_off(c)) {",
     "        if (0) {"),
    ("a retired controller left mastering the bus",
     "    if (!fence_cmd(c) && !c->gone) kprintf(\"nvme: a controller NOT cut off from memory\\n\");",
     ""),
    ("a retired controller left enabled",
     "    if (!c->gone && c->core->svc && same_fn(c)) rdcunv_fence_now(c->core);",
     ""),
    ("the fatal exit's fence does nothing",
     "        c->closed = 1;\n        if (c->state != RDCU_NV_PLACED && c->core->svc && same_fn(c)) rdcunv_fence_now(c->core);\n        (void)fence_cmd(c);",
     "        c->closed = 1;"),
    ("a departure not seen",
     "            if (vn.cut[i]) rdcu_nv_lost(c);     /* departed */",
     ""),
    # without the guard on an unattached core the model crashes (a failed start's case): no
    # altered copy, the model's own run fails there
    ("registers that read all ones taken as cut off",
     "    if (!fence_cmd(c) && !c->gone) kprintf",
     "    if (!c->gone && !fence_cmd(c)) kprintf"),
    ("an exit with a controller still mastering told safe",
     "            safe = 0;                   /* still mastering */",
     ""),
    ("a drive whose cache was not written not marked in DOS's row",
     "        if (rdcu_nvb_is_unsafe(c)) rdcu_nvme_rows[vn.row[i]].flags |= RDHO_NVME_UNSAFE;", ""),
    ("a stop not clean not marking the drive",
     "            if (out != RDCUNV_OUT_CLEAN) rdcu_nvb_unsafe(c);    /* a shutdown not confirmed */\n", ""),
    ("a departure with no stop not marking the drive",
     "    if (c->state == RDCU_NV_LIVE) rdcu_nvb_unsafe(c);   /* gone with no stop of it */\n", ""),
    ("a controller read disabled not taken as stopped",
     "may_write(c) && !stopped &&", "may_write(c) &&"),
    ("the link not turned off where Bus Master stays on",
     " && !link_off(c)) {", ") {"),
    ("a slow drive's start not held to the disks' time",
     "        if (c->core->EnableMs > RDY_ON_MS) c->core->EnableMs = RDY_ON_MS;\n", ""),
    ("a request given up with its command left live",
     "            dead_now(&rdcu_nvc[i]);\n", ""),
    ("BAR0's upper half not looked at",
     " && (!(c->bar_at & 4) || !cfg(c->loc, 0x14))",
     ""),
    ("another function of the same model cut off",
     "    if (!same_fn(c)) return 0;\n    cmd = cfg(c->loc, 4)",
     "    if (cfg(c->loc, 0) != c->fid) return 0;\n    cmd = cfg(c->loc, 4)"),
    ("an admission undone at another function's place",
     "            if (same_fn(c)) cfg_cmd(c->loc, cmd);",
     "            cfg_cmd(c->loc, cmd);"),
    ("one replaced since it was judged written to",
     "        if (!same_fn(c)) continue;      /* replaced since it was judged: not written */\n",
     ""),
    ("Bus Master turned on without looking again",
     "        if (!same_fn(c)) {\n            retire(c, \"not served\");\n            return;\n        }\n",
     ""),
    ("a departed controller's place written later",
     "        vn.cut[c - rdcu_nvc] = 1;\n        return 0;",
     "        return 0;"),
    ("the departure forgotten once another is at the place",
     "    if (vn.cut[c - rdcu_nvc]) return 0;         /* for good, a parked start's too */\n",
     ""),
    ("a register write to another function's place",
     "    if (c->gone || !same_fn(c)) return;",
     "    if (c->gone) return;"),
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
        sys.exit("vnvmalt: no compile command")
    with open(os.path.join(a.src, "src", "vxd", SOURCE), "rb") as h:
        text = h.read().decode("ascii")

    def one(item):
        n, (what, old, new) = item
        eol = "\r\n" if "\r\n" in text else "\n"
        old, new = old.replace("\n", eol), new.replace("\n", eol)
        if text.count(old) != 1:
            print("vnvmalt: %d (%s): its text occurs %d times" % (n, what, text.count(old)))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, SOURCE), "wb") as h:
            h.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "vnvmmod.exe" if os.name == "nt" else "vnvmmod")
        c = [x.replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("vnvmalt: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
            out, rc = r.stdout.decode("ascii", "replace"), r.returncode
        except subprocess.TimeoutExpired:
            out, rc = "", "a time-out"
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if rc != 1 or not fails:
            print("vnvmalt: %d (%s): vnvmmod did not fail the altered copy by a check (exit %s)" % (n, what, rc))
            return 1
        print("vnvmalt: %d (%s): failed as it must, %d check(s), the first: %s" % (n, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("vnvmalt: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
