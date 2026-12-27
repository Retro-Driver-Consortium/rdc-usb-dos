#!/usr/bin/env python3
"""ctpalter.py - altered copies of the DOS services, pool, binding and class adapter that tests/dos-host/ctpipes.c must fail.

Written new in rdc-usb-dos; test code (design record 0037, gap P, step 1's check). Each alteration
undoes one rule of this host's path from the core's device reset to the class side's adapter; the
altered file is written into a folder of its own, which the compile command puts first on the include
path, so that ctpipes.c's include of the file takes the copy; ctpipes.c is built and run, and it must
fail. Also checks the class twin's heap blocks and page fallback (record 0036, section 11.6).
Each alteration's text must occur exactly once in its file.

    python ctpalter.py --dos src/dos --work DIR -- <the compile command>

In the compile command, {dir} stands for the copy's folder and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("rdcuclad.c", "isochronous growth slots unavailable",
     "slots > RDCUCL_AC_SLOTS_MAX", "slots > 16"),
    ("rdcuclad.c", "failed bounce allocation skips the pipe rollback",
     "        if (x->Bounce == NULL) {\r\n            AdFreePipe(p);",
     "        if (x->Bounce == NULL) {"),
    ("rdcuclch.c", "class memory rejects small allocations",
     "    return rdcu_big_alloc(size);",
     "    return size < 65536 ? NULL : rdcu_big_alloc(size);"),
    ("rdcuos.c", "class memory free skips a heap block",
     "    if (addr >= heap_lo && addr < heap_hi) {\r\n        rdcu_heap_free(p);",
     "    if (addr >= heap_lo && addr < heap_hi) {"),
    ("rdcuclch.c", "class memory allocation uses only the heap",
     "    return rdcu_big_alloc(size);", "    return RdcuSvcMemAlloc(size);"),
    ("rdcuclch.c", "class memory free uses only the heap",
     "    rdcu_big_free(p);", "    RdcuSvcMemFree(p);"),
    ("rdcusvc.c", "contract memory allocation can take pages",
     "    return rdcu_heap_alloc((u32)size);", "    return rdcu_big_alloc((u32)size);"),
    ("rdcusvc.c", "contract memory free can release a class page block",
     "void RdcuSvcMemFree(void *p)\r\n{\r\n    rdcu_heap_free(p);",
     "void RdcuSvcMemFree(void *p)\r\n{\r\n    rdcu_big_free(p);"),
    ("rdcuos.c", "contract memory free can accept the first page address",
     "    if ((u32)Ptr >= heap_hi || (u32)b < heap_lo || (u32)b >= heap_hi || b->magic != HEAP_MAGIC) {",
     "    if ((u32)b < heap_lo || (u32)b >= heap_hi || b->magic != HEAP_MAGIC) {"),
    ("rdcuclcb.c", "a declining HID row appears unclaimed",
     "        *uncertain = 1;\r\n", ""),
    # the device reset's three steps given to the class side's adapter (record
    # 0002, section 4.47.3; design record 0037, gap P)
    ("rdcusvc.c", "the device reset's begin not given to the class side",
     "    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->reset_begin != RDCU_NULL) rdcu_hcc_bind->reset_begin(dev);",
     "    (void)dev;"),
    ("rdcusvc.c", "the device reset's restore not given to the class side",
     "        return rdcu_hcc_bind->reset_restore(dev);",
     "        return RDCU_OK;"),
    ("rdcusvc.c", "the device reset's end not given to the class side",
     "    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->reset_end != RDCU_NULL) rdcu_hcc_bind->reset_end(dev, status);",
     "    (void)dev;\r\n    (void)status;"),
    ("rdcuclb.c", "the binding's reset entries not the adapter's",
     "RdcuClCbPresentReport, RdcuClCbAbsent, RdcuClCbAbsentDone, RDCU_NULL, RdcuClAcResetBegin, RdcuClAcResetRestore,",
     "RdcuClCbPresentReport, RdcuClCbAbsent, RdcuClCbAbsentDone, RDCU_NULL, RDCU_NULL, RDCU_NULL,"),
]


def open_source(folder, name):
    with open(os.path.join(folder, name), "rb") as f:
        return f.read().decode("ascii")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dos", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("ctpalter: no compile command")
    slots = altpar.fresh_model_slots()
    adapt = os.path.join(os.path.dirname(os.path.abspath(a.dos)), "adapt")
    adapter_sources = {"rdcuclad.c", "rdcuclcb.c", "rdcuclch.c"}
    texts = {name: open_source(adapt if name in adapter_sources else a.dos, name)
             for name in {alt[0] for alt in ALTERATIONS}}

    def one(item):
        n, alt = item
        name, what, old = alt[0], alt[1], alt[2]
        new = alt[3] if len(alt) > 3 else None
        text = texts[name]
        pairs = old if isinstance(old, list) else [(old, new)]
        miss = [o for o, _ in pairs if text.count(o) != 1]
        if miss:
            print("ctpalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(miss[0]), name))
            return 1
        for o, w in pairs:
            text = text.replace(o, w)
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, name), "wb") as f:
            f.write(text.encode("ascii"))
        exe = os.path.join(d, "ctpipes.exe" if os.name == "nt" else "ctpipes")
        c = [os.path.join(d, name) if name in adapter_sources and os.path.basename(x) == name
             else x.replace("{dir}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("ctpalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run_fresh_model(exe, d, slots)
        except subprocess.TimeoutExpired:
            print("ctpalter: %d (%s, %s): ctpipes did not end within its time limit" % (n, name, what))
            return 1
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("ctpalter: %d (%s, %s): ctpipes passed the altered copy" % (n, name, what))
            return 1
        elif r.returncode != 1 or not fails:
            print("ctpalter: %d (%s, %s): ctpipes ended with exit %d and no FAIL line, not a refusal by a check" % (n, name, what, r.returncode))
            return 1
        else:
            print("ctpalter: %d (%s, %s): failed as it must, %d check(s), the first: %s" %
                  (n, name, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="ctpalter", name=lambda item: item[1][1])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("ctpalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
