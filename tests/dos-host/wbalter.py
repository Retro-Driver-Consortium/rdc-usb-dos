#!/usr/bin/env python3
"""wbalter.py - altered copies of src/dos/rdcuwbl.c that tests/dos-host/wbmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0051, sections 5.1 and 6). Each
alteration undoes one rule of the DOS side of the link to the Windows 9x boot VxD: the
boot group's choice and limits, the link block's fill, the quiesce's order and its
failures, the take-back's rule for each function and the reading of the registers. The
copy is written into a folder of its own, wbmodel.c is built with it and run, and it
must fail. Each alteration's text must occur exactly once in rdcuwbl.c.

    python wbalter.py --src rdcuwbl.c --work DIR -- <the compile command>

In the compile command, {dir} stands for the copy's folder (put it first on the include
path) and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the group not the whole PCI device: the companions left out",
     "            if (wbl_group(hc[d[k].hc].bdf) == wbl_group(hc[i].bdf)) break;",
     "            if (hc[d[k].hc].bdf == hc[i].bdf) break;"),
    ("a disk on a controller not running accepted",
     "        if (d[k].hc >= nhc || !hc[d[k].hc].running) return WBL_NONE;",
     "        if (d[k].hc >= nhc) return WBL_NONE;"),
    ("more than eight disks accepted",
     "    if (nd > WBL_DISKS) return WBL_LIMIT;",
     "    if (nd > WBL_DISKS + 1) return WBL_LIMIT;"),
    ("no disk 80h, or two, accepted",
     "    if (boot != 1) return WBL_NONE;",
     "    ;"),
    ("a path past eight ports accepted",
     "        if (d[k].depth == 0 || d[k].depth > 8) return WBL_LIMIT;",
     "        if (d[k].depth == 0) return WBL_LIMIT;"),
    ("a disk with no sector matched accepted",
     "        if (d[k].nmatch == 0 || d[k].nmatch > WBL_CRC_MAX) return WBL_NONE;",
     "        if (d[k].nmatch > WBL_CRC_MAX) return WBL_NONE;"),
    ("more than eight functions accepted",
     "        if (p->nf == WBL_FUNCS) return WBL_LIMIT;",
     "        if (p->nf == WBL_FUNCS + 1) return WBL_LIMIT;"),
    ("the quiesce goes on past its bound after the flush",
     "    o->flush();\n    if (o->late()) return WBL_Q_BOUND;",
     "    o->flush();"),
    ("the quiesce goes on past its bound after the stop",
     "    o->to_poll();\n    if (o->late()) return WBL_Q_BOUND;",
     "    o->to_poll();"),
    ("the group offered with a function still delivered by its interrupt",
     "        if (!o->polled(p->f[i])) return WBL_Q_LIVE;",
     "        (void)o->polled(p->f[i]);"),
    ("the group offered with a running function's record not given",
     "        if (!g->fw_ok[i] && hc[p->f[i]].running) return WBL_Q_RECORD;",
     "        ;"),
    ("a function not running fails the quiesce for want of a record",
     "        if (!g->fw_ok[i] && hc[p->f[i]].running) return WBL_Q_RECORD;",
     "        if (!g->fw_ok[i]) return WBL_Q_RECORD;"),
    ("the group offered with a disk's sectors not read",
     "        if (!o->crc(&p->d[i], &g->crc[i])) return WBL_Q_DISK;",
     "        (void)o->crc(&p->d[i], &g->crc[i]);"),
    ("the other controllers stopped before the units are emptied",
     "    o->units_off();\n    o->quiet();\n    o->stop_others(p);",
     "    o->quiet();\n    o->stop_others(p);\n    o->units_off();"),
    ("the delivery moved before the lines are held",
     "    o->quiet();\n    o->stop_others(p);\n    o->to_poll();",
     "    o->to_poll();\n    o->quiet();\n    o->stop_others(p);"),
    ("the fill writes over the shell's session",
     "    wbl_zero(&b->Generation, sizeof(*b) - 20);",
     "    wbl_zero(&b->Session, sizeof(*b) - 16);"),
    ("the fill writes a block that is not the shell's",
     "    if (b->Signature != RDCU_MSBV_DOSCLAIM_SIGNATURE || b->Version != RDCU_MSBV_VERSION3 ||\n"
     "        b->Size != sizeof(RDCU_MSBV_DOSCLAIM))\n        return 0;\n    wbl_zero",
     "    wbl_zero"),
    ("a firmware record copied where the core gave none",
     "        if (g->fw_ok[i]) {\n            f->Flags |= RDCU_MSBV_DOSF_FIRMWARE;",
     "        if (1) {\n            f->Flags |= g->fw_ok[i] ? RDCU_MSBV_DOSF_FIRMWARE : 0;"),
    ("a companion not marked",
     "                    f->Flags |= RDCU_MSBV_DOSF_COMPANION;",
     "                    ;"),
    ("the boot path not marked",
     "            if (p->dfunc[k] == i) f->Flags |= RDCU_MSBV_DOSF_BOOTPATH;",
     "            ;"),
    ("a companion not started offered as running",
     "        f->State = h->running ? RDCU_MSBV_DOSCTL_RUNNING : RDCU_MSBV_DOSCTL_HALTED;",
     "        f->State = RDCU_MSBV_DOSCTL_RUNNING;"),
    ("every disk marked the one DOS started from",
     "        o->Flags = d->bios == 0x80 ? RDCU_MSBV_DOSD_BOOT : 0;",
     "        o->Flags = RDCU_MSBV_DOSD_BOOT;"),
    ("the path's ports past its length not cleared",
     "        for (i = 0; i < 8; i++) o->Path[i] = i < d->depth ? d->path[i] : 0;",
     "        for (i = 0; i < 8; i++) o->Path[i] = d->path[i] ? d->path[i] : 0xEE;"),
    ("the block's session not checked at the take-back",
     "        b->Size != sizeof(RDCU_MSBV_DOSCLAIM) || b->Session != session || i >= b->FuncCount ||",
     "        b->Size != sizeof(RDCU_MSBV_DOSCLAIM) || i >= b->FuncCount ||"),
    ("the function's identity not checked at the take-back",
     "        b->FuncCount > WBL_FUNCS || f->Id.Bus != (UCHAR)(h->bdf >> 8) ||\n"
     "        f->Id.Device != (UCHAR)((h->bdf >> 3) & 31) || f->Id.Function != (UCHAR)(h->bdf & 7))",
     "        b->FuncCount > WBL_FUNCS)"),
    ("an offer with a generation read as never taken",
     "    if (b->State == RDCU_MSBV_DOS_OFFERED && b->Generation == 0) return RDCU_MSBV_DOS_OFFERED;",
     "    if (b->State == RDCU_MSBV_DOS_OFFERED) return RDCU_MSBV_DOS_OFFERED;"),
    ("a group never taken started twice",
     "    if (state == RDCU_MSBV_DOS_OFFERED) return WBL_KEEP;",
     "    if (state == RDCU_MSBV_DOS_OFFERED) return WBL_START;"),
    ("a function not free started afresh",
     "    return group_free ? WBL_START : WBL_OFF;",
     "    return WBL_START;"),
    ("the registers not read",
     "        ok[i] = state[i] == RDCU_MSBV_DOS_OFFERED || o->read(p->f[i]);",
     "        ok[i] = 1;"),
    ("a PCI device started with one function of it not free",
     "        rule[i] = wbl_rule(state[i], all);",
     "        rule[i] = wbl_rule(state[i], ok[i]);"),
    ("a function not free leaves the other PCI devices off",
     "            if (!ok[j] && wbl_group(hc[p->f[j]].bdf) == wbl_group(hc[p->f[i]].bdf)) all = 0;",
     "            if (!ok[j]) all = 0;"),
    ("the take-back stops a function before arming its disk",
     "            if (p->dfunc[k] == i) o->refind(&p->d[k]);\n        o->stop(p->f[i]);",
     "            ;\n        o->stop(p->f[i]);\n        for (k = 0; k < p->nd; k++)\n"
     "            if (p->dfunc[k] == i) o->refind(&p->d[k]);"),
    ("the take-back gives the units no disks again",
     "    o->units_on();\n    o->start();",
     "    o->start();"),
    ("a controller reading all ones taken as free",
     "    if (status == 0xFFFFFFFFUL) return 0;",
     "    ;"),
    ("a semaphore reading all ones taken as the firmware's",
     "    u32 bios = leg != 0xFFFFFFFFUL && (leg & 0x01010000UL) == 0x00010000UL;",
     "    u32 bios = (leg & 0x00010000UL) != 0;"),
    ("a controller with no semaphore taken as free",
     "    u32 bios = leg != 0xFFFFFFFFUL && (leg & 0x01010000UL) == 0x00010000UL;",
     "    u32 bios = leg != 0xFFFFFFFFUL && !(leg & 0x01000000UL);"),
    ("EHCI's halt read from the wrong bit",
     "        return (status & 0x1000u) != 0 || bios;",
     "        return (status & 1u) != 0 || bios;"),
    ("a firmware-owned xHCI not taken back",
     "        return (status & 1u) != 0 || bios;",
     "        return (status & 1u) != 0;"),
    ("a UHCI taken as halted by Run alone",
     "        return (status & 0x00200001UL) == 0x00200000UL ||",
     "        return (status & 1u) == 0 ||"),
    ("a UHCI taken as halted with Run set",
     "        return (status & 0x00200001UL) == 0x00200000UL ||",
     "        return (status & 0x00200000UL) != 0 ||"),
    ("a UHCI of the firmware's not taken back",
     " || ((leg & 0xFFFFu) != 0xFFFFu && (leg & 0x10u) != 0);",
     ";"),
    ("a UHCI whose LEGSUP reads all ones taken as the firmware's",
     " || ((leg & 0xFFFFu) != 0xFFFFu && (leg & 0x10u) != 0);",
     " || (leg & 0x10u) != 0;"),
    ("OHCI's routing to SMM not asked",
     "        return (status & 0xC0u) != 0x80u || (status & 0x100u) != 0;",
     "        return (status & 0xC0u) != 0x80u;"),
    ("OHCI's suspended state taken as running",
     "        return (status & 0xC0u) != 0x80u || (status & 0x100u) != 0;",
     "        return (status & 0x80u) == 0 || (status & 0x100u) != 0;"),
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
        sys.exit("wbalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii").replace("\r\n", "\n")

    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("wbalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcuwbl.c"), "w", encoding="ascii", newline="\r\n") as f:
            f.write(text.replace(old, new))
        exe = os.path.join(d, "wbmodel.exe" if os.name == "nt" else "wbmodel")
        c = [x.replace("{dir}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("wbalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("FAIL")]
        if r.returncode == 0:
            print("wbalter: %d (%s): wbmodel passed the altered copy" % (n, what))
            return 1
        print("wbalter: %d (%s): failed as it must, %d check(s), the first: %s" %
              (n, what, len(fails), fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="wbalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("wbalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
