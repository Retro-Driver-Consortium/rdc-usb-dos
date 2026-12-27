#!/usr/bin/env python3
"""oscalter.py - altered copies of src/dos/rdcuosc.c that tests/dos-host/oscmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, section 11.5, lane D7). Each
alteration undoes one rule of rdcuosc.c (the ASM4242's platform handover on DOS); the altered
file is written into a folder of its own with rdcuplt.h as it stands, so that src/dos is not on
the include path; oscmodel is built with it and run, and the run must fail by a check: exit 1
with a FAILED line. Each alteration's text must occur exactly once in the file. Those marked for
the SMBIOS route are made only with --smbios, when the copy is built with rdc-usb-core's
cm_oscs.c (RDCU_OSCS).

    python oscalter.py --src DIR --work DIR [--smbios] -- <the compile command>

DIR is src/dos. In the compile command, {osc} stands for the copy, {dir} for its folder and
{exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

# (what, old, new, for the SMBIOS route alone)
ALTERATIONS = [
    ("a port written to not kept for the boot",
     "    served[slot] = r->usp + 1UL;",
     "    served[slot] = 0;", False),
    ("a port written to not looked for before the reads",
     "        if (served[i] == r.usp + 1UL) {",
     "        if (0) {", False),
    ("a firmware that says no host is fitted given to the SMBIOS route",
     "    return reason == CM_OSC_NO_DISCUSB4 ||",
     "    return reason == CM_OSC_NOT_FITTED || reason == CM_OSC_NO_DISCUSB4 ||", True),
    ("the SMBIOS route asked with no ECAM",
     "    } else if (r.ecam != 0 && unrecognised(reason)) {",
     "    } else if (unrecognised(reason) || reason == CM_OSC_NO_MCFG) {", False),
    ("a table read inside ECAM's window",
     "        if (rd->ecam_hi != 0 && phys < rd->ecam_hi && end > rd->ecam_lo) return 0;",
     "", False),
    ("a table read below 1 MB",
     "        if (phys < 0x100000UL || end > 0xFEC00000UL) return 0;",
     "        if (end > 0xFEC00000UL) return 0;", False),
    ("a table taken whose checksum fails",
     "    if (!rd_big(r, phys, t, h->Length, 0) || !CmOscSumZero(t, h->Length)) {",
     "    if (!rd_big(r, phys, t, h->Length, 0)) {", False),
    ("the inventory of bridges in one step",
     "            yield(r);",
     "", False),
    ("a long read in one step",
     "        if (n != 0) yield(r);",
     "", False),
    ("the port written to not looked for again before the write",
     "        if (served[i] == r->usp + 1UL) return OSC_R_ALREADY;",
     "        if (0) return OSC_R_ALREADY;", False),
    ("a root pointer of revision 0 taken for 36 bytes",
     "    len = area[at + 15] >= 2 ? 36UL : 20UL;",
     "    len = 36UL;", False),
    ("the root pointer in the EBDA not looked for",
     "    if (rd_phys(&r->rd, 0x40EUL, seg, 2, 1)) {",
     "    if (0) {", False),
    ("the reads not in steps",
     "    if (rdcu_plt_budget_spent()) r->sleep(r->arg, 1);",
     "    (void)r;", False),
    ("the handover's data byte not sent",
     "CM_OSC_CMD_HANDOVER | ((r->o->data & 0xFFUL) << 16)",
     "CM_OSC_CMD_HANDOVER", False),
    ("the query sent after a handover refused",
     "    if (r->o->reply == OSC_REPLY_OK) {",
     "    if (r->o->reply != 0xFFFFFFFFUL) {", False),
    ("the reply not cleared",
     "    rdcu_plt_wr32(pg, CM_OSC_MB_REPLY, 0);",
     "", False),
    ("the exchange's waits four times as long",
     "#define OSC_WAIT_MS     1000UL",
     "#define OSC_WAIT_MS     4000UL", False),
    ("no settle time after the handover",
     "    r->sleep(r->arg, OSC_SETTLE_MS);",
     "", False),
    ("the upstream port's power state not read",
     "    if (pm == 0 || (cfg(r->usp, pm + 4UL) & 3UL) != 0) return OSC_R_D0;",
     "    if (pm == 0) return OSC_R_D0;", False),
    ("ECAM's dword 18h not read back",
     "rdcu_plt_rd32(pg, 0x18) != (v = cfg(r->usp, 0x18))",
     "(v = cfg(r->usp, 0x18)) == 0", False),
    ("a busy mailbox written to",
     "    if (v == 0xFFFFFFFFUL || CM_OSC_MB_BUSY(v) || rdcu_plt_rd32(pg, CM_OSC_MB_REPLY) != 0) {",
     "    if (v == 0xFFFFFFFFUL || rdcu_plt_rd32(pg, CM_OSC_MB_REPLY) != 0) {", False),
    ("a reply left in the mailbox passed over",
     "    if (v == 0xFFFFFFFFUL || CM_OSC_MB_BUSY(v) || rdcu_plt_rd32(pg, CM_OSC_MB_REPLY) != 0) {",
     "    if (v == 0xFFFFFFFFUL || CM_OSC_MB_BUSY(v)) {", False),
    ("the downstream port's id not checked",
     "        if (r->dsp == OSC_NONE_LOC || id != OSC_DSP) {",
     "        if (r->dsp == OSC_NONE_LOC) {", False),
    ("the upstream port taken at another function",
     "            if (r->usp == OSC_NONE_LOC || id != OSC_USP || (r->usp & 0xFFUL) != 0) {",
     "            if (r->usp == OSC_NONE_LOC || id != OSC_USP) {", False),
    ("a bridge that is not a root port taken for one",
     "                if (c == 0 || ((cfg(r->root, c) >> 20) & 0xFUL) != 4UL) reason = OSC_R_ROOT;",
     "                if (c == 0) reason = OSC_R_ROOT;", False),
    ("one of two bridges of a bus taken",
     "    return found == 1 ? at : OSC_NONE_LOC;",
     "    return found >= 1 ? at : OSC_NONE_LOC;", False),
    ("the BIOS's area not given back",
     "    rdcu_plt_free(area);",
     "", False),
    ("a firmware table kept not given back",
     "        if (keep[k] != 0) rdcu_plt_free(keep[k]);",
     "        (void)keep[k];", False),
    ("an SMBIOS 3.0 entry point not read",
     "        if (p[0] != '_' || p[1] != 'S' || p[2] != 'M' || p[3] != '3' || p[4] != '_') continue;",
     "        continue;", True),
    ("the SMBIOS route's area not given back",
     "    rdcu_plt_free(fseg);",
     "", True),
    ("the board's profile not asked",
     "    r->o->profile = CmOscpMatch(&pci, &sm, &data);",
     "    r->o->profile = 0;", True),
]


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--smbios", action="store_true")
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    with open(os.path.join(a.src, "rdcuosc.c"), "rb") as f:
        text = f.read().decode("ascii")
    with open(os.path.join(a.src, "rdcuplt.h"), "rb") as f:
        plt = f.read()
    made = sum(1 for alt in ALTERATIONS if not (alt[3] and not a.smbios))
    def one(item):
        n, (what, old, new, sm) = item
        if sm and not a.smbios:
            return 0
        if text.count(old) != 1:
            print("oscalter: %d (%s): its text occurs %d times in rdcuosc.c" % (n, what, text.count(old)))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcuplt.h"), "wb") as f:
            f.write(plt)
        osc = os.path.join(d, "rdcuosc.c")
        with open(osc, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "oscmodel.exe" if os.name == "nt" else "oscmodel")
        c = [x.replace("{osc}", osc).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("oscalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
            out, rc = r.stdout.decode("ascii", "replace"), r.returncode
        except subprocess.TimeoutExpired:
            out, rc = "", "a time-out"
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if rc != 1 or not fails:
            print("oscalter: %d (%s): oscmodel did not fail the altered copy by a check (exit %s)" % (n, what, rc))
            return 1
        else:
            print("oscalter: %d (%s): failed as it must, %d check(s), the first: %s" % (n, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("oscalter: %d altered copies, %d not failed as they must" % (made, bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
