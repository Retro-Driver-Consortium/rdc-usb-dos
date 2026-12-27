#!/usr/bin/env python3
"""svcalter.py - altered copies of src/dos/rdcutsv.c and rdcuctx.c that tests/dos-host/svcmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, sections 3.1, 3.2 and 11, lane D2).
Each alteration undoes one rule of rdcutsv.c (the services of rdc-usb-core's host contract for
the handles of its rdcutbt.h) or of rdcuctx.c (their work contexts); the altered file and the
other one as it stands are written into a folder of their own, svcmodel.c is built with them
and run (the two headers beside them copied as they stand, so that src/dos is not on the
include path), and the run must fail by a check: exit 1 with a FAILED line. Each alteration's text
must occur exactly once in its file.

    python svcalter.py --src DIR --work DIR -- <the compile command>

DIR is src/dos. In the compile command, {tsv} and {ctx} stand for the two copies and {exe} for
the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

T, C = "rdcutsv.c", "rdcuctx.c"
ALTERATIONS = [
    (T, "stopping replaces gone",
     "(reason == RDCU_CANCEL_STOPPING && host->Cancel == RDCU_CANCEL_NONE)",
     "(reason == RDCU_CANCEL_STOPPING)"),
    (T, "the cancel word wakes nothing",
     "    host->Wake = 1;                     /* a parked wait is resumed to read it */\r\n",
     ""),
    (T, "a sleep's end not one step past",
     "end = (RDCU_U32)rdcu_plt_ms() + ms + RDCU_TSV_CLOCK_RES_MS;",
     "end = (RDCU_U32)rdcu_plt_ms() + ms;"),
    (T, "a sleep on another handle's context parks it",
     "own = host->Ctx != RDCU_NULL && rdcu_ctx_current() == host->Ctx;",
     "own = rdcu_ctx_current() != 0;"),
    (T, "no deferred run in an inline wait",
     "        rdcu_plt_deferred();\r\n",
     ""),
    (T, "a sleep of 0 ms waits",
     "    if (ms == 0) return RDCU_WAIT_ELAPSED;\r\n",
     ""),
    (T, "a port with no secondary bus reaches bus 0 up",
     "if (sec != 0 && bus >= sec",
     "if (bus >= sec"),
    (T, "the subordinate bus not the reach's end",
     "&& bus <= sub)",
     "&& bus <= 0xFFUL)"),
    (T, "a port reading all ones read for its buses",
     "        if (b == 0xFFFFFFFFUL) continue;\r\n",
     ""),
    (T, "a 17th port granted",
     "count > RDCU_PCIHP_PORTS_MAX ||",
     "count > RDCU_PCIHP_PORTS_MAX + 1UL ||"),
    (T, "a connection manager's handle given a route to other functions",
     "    if (host->Kind != RDCU_TSV_HP) return RDCU_E_NOT_SUPPLIED;\r\n",
     ""),
    (T, "a write of 3 bytes taken",
     "((length != 1 && length != 2 && length != 4) || (offset & (length - 1UL)) != 0)",
     "((offset & (length - 1UL)) != 0)"),
    (T, "the PCI BIOS's last bus holds the hot plug",
     "function > 7UL) return RDCU_E_PARAM;",
     "function > 7UL || bus > rdcu_plt_pci_last()) return RDCU_E_PARAM;"),
    (T, "the last bus not raised",
     "rdcu_plt_pci_raise((unsigned long)bus);",
     "(void)bus;"),
    (T, "the last bus raised for a bus where nothing answers",
     "if (id != 0xFFFFFFFFUL && id != 0UL) ",
     ""),
    (T, "a run past FFh moved",
     "if (offset > 0x100UL || length > 0x100UL - offset) return RDCU_E_PARAM;",
     "if (offset > 0x100UL) return RDCU_E_PARAM;"),
    (T, "a dword at an unaligned offset",
     "w = (off & 3UL) == 0 && length - n >= 4 ? 4UL",
     "w = length - n >= 4 ? 4UL"),
    (T, "a refused read's buffer not zeroed",
     "        host->Refused++;\r\n        tsv_zero(buffer, length);\r\n",
     "        host->Refused++;\r\n"),
    (T, "the boundary not held by the alignment",
     "        if (n > a) a = n;\r\n",
     ""),
    (T, "a block larger than the boundary given",
     "    if (boundary != 0 && size > boundary) return 0;\r\n",
     ""),
    (T, "a kept handle's block given back",
     "p == RDCU_NULL || host->DmaKept) return;",
     "p == RDCU_NULL) return;"),
    (T, "the keep not told to the host",
     "    rdcu_plt_dma_keep();\r\n",
     ""),
    (C, "the same reading counted as a wrap",
     "    if (ticks < f->last) f->hi++;",
     "    if (ticks <= f->last) f->hi++;"),
    (T, "the fine rate not rounded up",
     "(RDCU_U32)rdcu_plt_khz() + 1UL;",
     "(RDCU_U32)rdcu_plt_khz();"),
    (T, "the exchange answers the new value",
     "    return rdcu_tsv_xchg(p, value);",
     "    (void)rdcu_tsv_xchg(p, value);\r\n    return value;"),
    (T, "the processor's id not 0",
     "*cpu = 0;     /* one processor */",
     "*cpu = 1;"),
    (T, "a dropped line answered taken",
     "? RDCU_TRUE : RDCU_FALSE;\r\n}",
     "? RDCU_TRUE : RDCU_TRUE;\r\n}"),
    (C, "a run from inside another context's call",
     "c->magic != CTX_MAGIC || cur != 0 || c->state == C_RUNNING",
     "c->magic != CTX_MAGIC || c->state == C_RUNNING"),
    (C, "a park not marked parked",
     "    c->state = C_PARKED;\r\n",
     ""),
    (C, "the canary not looked at",
     "    canary(c);\r\n    if (c->state == C_PARKED)",
     "    if (c->state == C_PARKED)"),
    (C, "the resumes not counted",
     "        c->resumes++;\r\n",
     ""),
    (C, "a parked context given back",
     " || c->state == C_PARKED) return 0;\r\n    c->magic = 0;",
     ") return 0;\r\n    c->magic = 0;"),
    (C, "a stack below the least made",
     "    if (stack_bytes < RDCU_CTX_STACK_MIN) stack_bytes = RDCU_CTX_STACK_MIN;\r\n",
     ""),
    (C, "the call's value not given",
     "    if (ret != 0) *ret = c->ret;\r\n",
     ""),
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
        sys.exit("svcalter: no compile command")
    text = {}
    for name in (T, C, "rdcutsv.h", "rdcuplt.h"):
        with open(os.path.join(a.src, name), "rb") as f:
            text[name] = f.read().decode("ascii")
    def one(item):
        n, (name, what, old, new) = item
        if text[name].count(old) != 1:
            print("svcalter: %d (%s): its text occurs %d times in %s" % (n, what, text[name].count(old), name))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        paths = {}
        for k in (T, C, "rdcutsv.h", "rdcuplt.h"):
            paths[k] = os.path.join(d, k)
            with open(paths[k], "wb") as f:
                f.write((text[k].replace(old, new) if k == name else text[k]).encode("ascii"))
        exe = os.path.join(d, "svcmodel.exe" if os.name == "nt" else "svcmodel")
        c = [x.replace("{tsv}", paths[T]).replace("{ctx}", paths[C]).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("svcalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            out, rc = r.stdout.decode("ascii", "replace"), r.returncode
        except subprocess.TimeoutExpired:
            out, rc = "", "a time-out"
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if rc != 1 or not fails:
            print("svcalter: %d (%s, %s): svcmodel did not fail the altered copy by a check (exit %s)" % (n, name, what, rc))
            return 1
        else:
            print("svcalter: %d (%s, %s): failed as it must, %d check(s), the first: %s" %
                  (n, name, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("svcalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
