#!/usr/bin/env python3
"""nvalter.py - altered copies of src/nvme/rdcunvs.c and rdcunvc.c that tests/nvme/nvtest.c must fail.

Written new in rdc-usb-dos; test code (design record 0052, section 15). Each alteration
undoes one rule of the NVMe core; the altered file is written into a folder of its own
beside an unaltered copy of the other, nvtest.c is built with the two and run, and it must
fail by a check. An alteration that does not build fails this suite too. Each alteration's
text must occur exactly once in its file.

    python nvalter.py --src src/nvme --work DIR -- <the compile command>

In the compile command, {s} and {c} stand for the copies of rdcunvs.c and rdcunvc.c,
{exe} for the program to build and {dir} for its folder.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

S, C = "rdcunvs.c", "rdcunvc.c"
HANG_S = 120                    # nvtest ends in seconds; a copy that loops is stopped here
ALTERATIONS = [
    (S, "MPSMIN above 4 KB served",
     "    if ((hi >> NVME_CAPH_MPSMIN_SHIFT) & NVME_CAPH_MPSMIN_MASK) {",
     "    if (0) {"),
    (S, "no NVM command set served",
     "    if (!(hi & NVME_CAPH_CSS_NVM)) {",
     "    if (0) {"),
    (S, "the doorbells' extent not checked to its last byte",
     "    if (barlen < need) {",
     "    if (barlen + 1 < need) {"),
    (S, "CAP.TO 0 not taken as 500 ms",
     "    c->ReadyMs = to ? to * 500UL : 500UL;",
     "    c->ReadyMs = to * 500UL;"),
    (S, "the queues at 32 entries",
     "    n = pow2_floor(entries < 16 ? entries : 16, &bits);",
     "    n = pow2_floor(entries < 32 ? entries : 32, &bits);"),
    (S, "the interrupts not masked",
     "    WR(c, NVME_REG_INTMS, 0xFFFFFFFFUL);",
     "    WR(c, NVME_REG_INTMS, 0);"),
    (S, "MDTS 0 read as one page",
     "    if (c->Mdts != 0 && c->Mdts < 4) c->MaxBytes",
     "    if (c->Mdts < 4) c->MaxBytes"),
    (S, "an extended format index served",
     "    if ((flbas & NVME_FLBAS_INDEX_HI_MASK) || idx > id->NumberOfLbaFormats) {",
     "    if (idx > id->NumberOfLbaFormats) {"),
    (S, "a format with metadata served",
     "        if (id->LbaFormats[idx].MetadataSize != 0) ns->reason = RDCUNV_NS_META;",
     "        if (0) ns->reason = RDCUNV_NS_META;"),
    (S, "protection information served",
     "        else if (id->Dps & NVME_DPS_PIT_MASK) ns->reason = RDCUNV_NS_PI;",
     "        else if (0) ns->reason = RDCUNV_NS_PI;"),
    (S, "8 KB sectors served",
     "        else if (ds < 9 || ds > 12) ns->reason = RDCUNV_NS_SSIZE;",
     "        else if (ds < 9 || ds > 13) ns->reason = RDCUNV_NS_SSIZE;"),
    (S, "a fifth namespace served",
     "*served >= RDCUNV_MAXNS",
     "*served > RDCUNV_MAXNS"),
    (S, "the NGUID not in the identity",
     "        crc = rdcunv_crc32(crc, id->Nguid, sizeof(id->Nguid));",
     "        crc = crc;"),
    (S, "the write protection feature's state not read",
     "    if (rc == RDCUNV_OK) *wp = (u8)((c->SyncDw0 & NVME_NSWP_STATE_MASK) != 0);",
     "    if (0) *wp = 0;"),
    (S, "PRP2 of two pages the list's page",
     "        cmd.PRP2 = c->mem.bounce_pa + NVME_PAGE_SIZE;",
     "        cmd.PRP2 = c->mem.prp_pa;"),
    (S, "NLB not zero-based",
     "    cmd.CDW12 = cnt - 1;",
     "    cmd.CDW12 = cnt;"),
    (S, "a write to a write-protected namespace sent",
     "    if (write && ns->wprot) return RDCUNV_E_WPROT;",
     ""),
    (S, "a flush sent without a volatile write cache",
     "    if (!c->Vwc) return RDCUNV_OK;",
     ""),
    (S, "a second hang within 60 s reset",
     "    if (c->Hung && now - c->HangMs < RDCUNV_HANG_WINDOW_MS) return RDCUNV_E_HANG2;",
     "    if (0) return RDCUNV_E_HANG2;"),
    (S, "a namespace's identity not compared after a reset",
     "now == NULL || now->key != old[i].key || ",
     "now == NULL || "),
    (S, "a changed controller left enabled",
     "    disable(c);\r\n    return RDCUNV_E_CHANGED;",
     "    return RDCUNV_E_CHANGED;"),
    (S, "the disable's quarter taken of what is left, not of the whole bound",
     "    u32 share = c->StopBound / 4;",
     "    u32 share = c->StopLeft / 4;"),
    (S, "a stop clean without its shutdown",
     "    *outcome = (shut && c->Disabled) ? RDCUNV_OUT_CLEAN : RDCUNV_OUT_NOTCONF;",
     "    *outcome = c->Disabled ? RDCUNV_OUT_CLEAN : RDCUNV_OUT_NOTCONF;"),
    (S, "CC.EN not written 0 at the stop",
     "    WR(c, NVME_REG_CC, cc & ~NVME_CC_ENABLE);\r\n    /* the disable's share",
     "    /* the disable's share"),
    (S, "CSTS.CFS not read in the enable's wait",
     "        if (want && (csts & NVME_CSTS_CFS)) return RDCUNV_E_FATAL;",
     ""),
    (S, "the direct fence not written",
     "    WR(c, NVME_REG_CC, cc & ~NVME_CC_ENABLE);\r\n    c->Disabled = 0;",
     "    c->Disabled = 0;"),
    (S, "the namespaces not served crowd out a usable one",
     "c->NsSeen >= RDCUNV_MAXSEEN - (RDCUNV_MAXNS - *served)",
     "c->NsSeen >= RDCUNV_MAXSEEN"),
    (S, "the namespaces past the first 32 not read",
     "    } while (more && served < RDCUNV_MAXNS && total < RDCUNV_IDS_MAX);",
     "    } while (0);"),
    (S, "the next part of the list asked from its start",
     "            rc = rdcunv_identify(c, last, NVME_CNS_ACTIVE_NS);",
     "            rc = rdcunv_identify(c, 0, NVME_CNS_ACTIVE_NS);"),
    (S, "a write protection query that hangs ends the controller's service",
     "    if (rc == RDCUNV_E_TIMEOUT && c->NoWpq && !asked) {",
     "    if (0) {"),
    (C, "an admin command given with the host's stop asked",
     "    return q == &c->AdminQueue && c->svc->halt != NULL && c->svc->halt(c->host);",
     "    return 0;"),
    (S, "a smaller transfer limit after a reset not a change",
     "    if (c->MaxBytes < maxb) goto changed;",
     ""),
    (S, "a stop of a fatal controller confirmed",
     "    shut = !(cc & NVME_CC_ENABLE) && !(csts & NVME_CSTS_RDY);",
     "    shut = 1;"),
    (C, "the host's bound over the commands not kept",
     "        if (c->HasDeadline && (s32)(c->svc->ms(c->host) - c->DeadlineMs) >= 0) return RDCUNV_E_TIMEOUT;",
     ""),
    (S, "the shutdown given what is left of the whole bound",
     "    c->StopLeft = left_ms > bound_ms ? bound_ms : left_ms;",
     "    c->StopLeft = bound_ms;"),
    (C, "the completion queue's interrupt on",
     "    cmd.CDW11 = NVME_QUEUE_PHYS_CONTIG;",
     "    cmd.CDW11 = NVME_QUEUE_PHYS_CONTIG | NVME_QUEUE_IRQ_ENABLED;"),
    (C, "a command given up at twice its timeout",
     "        if (c->svc->ms(c->host) - t0 >= timeout_ms) return RDCUNV_E_TIMEOUT;",
     "        if (c->svc->ms(c->host) - t0 >= 2 * timeout_ms) return RDCUNV_E_TIMEOUT;"),
    (C, "a command let in while one given up may still complete",
     "    if (c->Busy) return RDCUNV_E_IO;",
     ""),
    (C, "a doorbell written to a window that reads all ones",
     "    if (NvmeReadReg32(c, NVME_REG_CSTS) == 0xFFFFFFFFUL) {\r\n        c->Gone = 1;\r\n        return RDCUNV_E_GONE;\r\n    }\r\n    /* the admin",
     "    /* the admin"),
    (C, "the completion head doorbell not written",
     "        NvmeRingDoorbell(DevExt, Queue->QueueId, FALSE, (USHORT)(Queue->CompletionQueueHead & Queue->QueueSizeMask));",
     ""),
    (C, "the write-protect status decoded as an I/O error",
     "NVME_STATUS_SC(s) == NVME_SC_NS_WRITE_PROTECTED)",
     "NVME_STATUS_SC(s) == 0xFF)"),
    (C, "a completion of another command taken for the one in flight",
     "        if (commandId == DevExt->SyncCid) {",
     "        if (commandId != 0) {"),
    (C, "the phase expected never changes",
     "        expectedPhase = (Queue->CompletionQueueHead >> Queue->QueueSizeBits) & 1;",
     "        expectedPhase = 1;"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True, help="the folder of rdcunvs.c and rdcunvc.c")
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("nvalter: no compile command")
    texts = {}
    for f in (S, C):
        with open(os.path.join(a.src, f), "rb") as fh:
            texts[f] = fh.read().decode("ascii")

    def one(item):
        n, (f, what, old, new) = item
        if texts[f].count(old) != 1:
            print("nvalter: %d (%s): its text occurs %d times in %s" % (n, what, texts[f].count(old), f))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        for g in (S, C):
            with open(os.path.join(d, g), "wb") as fh:
                fh.write((texts[g].replace(old, new) if g == f else texts[g]).encode("ascii"))
        exe = os.path.join(d, "nvtest.exe" if os.name == "nt" else "nvtest")
        c = [x.replace("{s}", os.path.join(d, S)).replace("{c}", os.path.join(d, C))
             .replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("nvalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=HANG_S)
        except subprocess.TimeoutExpired:
            # a walk that never ends (the arrived completion walk has no bound of its own):
            # the copy is stopped, and a run that does not end has failed
            print("nvalter: %d (%s): failed as it must: nvtest did not end within %d s" % (n, what, HANG_S))
            return 0
        out = r.stdout.decode("ascii", "replace")
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if r.returncode != 1 or not fails:
            print("nvalter: %d (%s): nvtest did not fail the altered copy by a check (exit %d)" % (n, what, r.returncode))
            return 1
        print("nvalter: %d (%s): failed as it must, %d check(s), the first: %s" % (n, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("nvalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
