#!/usr/bin/env python3
"""tbalter.py - altered copies of src/dos/rdcutb.c that tests/dos-host/tbmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, section 11.3, lane D3). Each
alteration undoes one rule of rdcutb.c (the connection managers of the Thunderbolt and USB4 host
interfaces on DOS); the altered file is written into a folder of its own with the three headers
it includes as they stand (rdcutsv.h, rdcutbd.h, rdcuplt.h), so that src/dos is not on the
include path; tbmodel is built with it and run, and the run must fail by a check: exit 1 with
a FAILED line. Each alteration's text must occur exactly once in the file.

    python tbalter.py --src DIR --work DIR -- <the compile command>

DIR is src/dos. In the compile command, {tb} stands for the copy and {exe} for the program to
build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the NVMe survey's ports not taken",
     "        np = rdcu_nv_side->survey(locs, n, ports, np, missed == 0 && tbd.seen_ports <= tbd.nports);",
     "        (void)rdcu_nv_side->survey(locs, n, ports, np, 1);"),
    ("a host interface above a kept port given its handle",
     "            if (rdcu_nv_side->cm_off(tb[i].loc)) {",
     "            if (0) {"),
    ("the power gate not held across a parked pass",
     "    if (!parked && t->owed != 0) t->gate = 1;\r\n",
     ""),
    ("an ask made while another's end is owed",
     "t->stop_asked || t->gate || t->owed != 0 || rdcu_ctx_parked(t->ctx)) return;",
     "t->stop_asked) return;"),
    ("an ask made inside a parked poll pass",
     " || t->owed != 0 || rdcu_ctx_parked(t->ctx)) return;",
     " || t->owed != 0) return;"),
    ("the stop not asked inside the gate",
     "    if (t->want == RDCU_TBT_ASK_STOP) {\r\n        /* a stop",
     "    if (t->want == RDCU_TBT_ASK_STOP && !t->gate && !rdcu_ctx_parked(t->ctx)) {\r\n        /* a stop"),
    ("what a stopped instance hands on not kept",
     "        for (i = 0; i < RDCU_TBT_CARRY_WORDS; i++) t->carry.Word[i] = c.Word[i];\r\n",
     ""),
    ("the next start not given the block kept",
     "    t->st.Carry = t->carry.Word[0] != 0 ? &t->carry : RDCU_NULL;",
     "    t->st.Carry = RDCU_NULL;"),
    ("the block kept not spent by the start's ask",
     "        t->carry.Word[0] = 0;\r\n",
     ""),
    ("a suspended handle not resumed at the start",
     "if (t->state == H_SUSPENDED && t->want == 0) t->want = RDCU_TBT_ASK_RESUME;",
     "if (t->state == H_SUSPENDED && t->want == 0) t->want = 0;"),
    ("a failed start not stopped",
     "        if (s != RDCU_OK) t->want = RDCU_TBT_ASK_STOP;\r\n",
     ""),
    ("a handle stopped for Windows not made anew at its end",
     "    else if (t->state == H_GONE && t->again) {",
     "    else if (0) {"),
    ("a stop's handle not marked to be made anew",
     "            t->again = 1;\r\n",
     ""),
    ("a handle torn down after a failure not made again after Windows",
     "            if (how != RDCU_TB_SUSPEND) t->again = 1;\r\n",
     ""),
    ("a suspend's end clears a stop asked meanwhile",
     "        if (!t->stop_asked && t->want != RDCU_TBT_ASK_STOP) t->down = 0;",
     "        if (t->want != RDCU_TBT_ASK_STOP) t->down = 0;"),
    ("a suspend leaves a queued resume to be asked",
     "            if (t->want == RDCU_TBT_ASK_RESUME) {\r\n                t->want = 0;            /* not asked yet: it stays suspended */\r\n                continue;\r\n            }\r\n",
     ""),
    ("a suspend passes over a resume on its way",
     "            if (t->owed & ASK_BIT(RDCU_TBT_ASK_RESUME)) {",
     "            if (0) {"),
    ("BAR0 not written back after the probe",
     "    rdcu_plt_cfg_write(t->loc, 0x10, 4, b0);\r\n",
     ""),
    ("the memory decoding left as found",
     "    rdcu_plt_cfg_write(t->loc, 4, 2, cmd | 2UL);",
     "    rdcu_plt_cfg_write(t->loc, 4, 2, cmd);"),
    ("BAR0's size one short",
     "    size = (~rb + 1UL) & 0xFFFFFFFFUL;",
     "    size = ~rb & 0xFFFFFFFFUL;"),
    ("bus mastering left on at the unload",
     "rdcu_plt_cfg_write(t->loc, 4, 2, cmd & ~4UL);",
     "rdcu_plt_cfg_write(t->loc, 4, 2, cmd);"),
    ("the XMS block not kept at the unload",
     "        keep = 1;\r\n",
     ""),
    ("the actions not given to the hot plug",
     "        if (rdcu_tb_act != 0)\r\n",
     "        if (0)\r\n"),
    ("the survey told whole with ports past the scan's 16",
     "missed == 0 && tbd.seen_ports <= tbd.nports);",
     "missed == 0);"),
    ("the survey told whole with functions past the scan's",
     "missed == 0 && tbd.seen_ports <= tbd.nports);",
     "tbd.seen_ports <= tbd.nports);"),
    ("the actions not drained",
     "    ends(t);\r\n    drain(t);\r\n",
     "    ends(t);\r\n"),
    ("the ends not read",
     "    ends(t);\r\n    drain(t);\r\n",
     "    drain(t);\r\n"),
    ("the handles' run given no budget of its own",
     "    rdcu_plt_budget_start();\r\n",
     ""),
    ("a suspend's end leaves it owed",
     "        if (!t->stop_asked && t->want != RDCU_TBT_ASK_STOP) t->down = 0;\r\n",
     ""),
    ("the boot wait not told of the starts to be asked",
     "    if (boot_want) return 1;\r\n",
     ""),
    ("a parked call resumed only when woken",
     "if (!t->host.Wake && (RDCU_I32)(now - (RDCU_U32)rdcu_ctx_not_before(t->ctx)) < 0) return;",
     "if (!t->host.Wake) return;"),
    ("a failed start's handle made anew at a start",
     "    if (t->want == RDCU_TBT_ASK_STOP) {\r\n        /* a stop may be asked at any time and wins (rdcutbt.h, RdcuTbtAsk) */\r\n        if (!t->stop_asked) {",
     "    if (t->want == RDCU_TBT_ASK_STOP) {\r\n        t->again = 1;\r\n        if (!t->stop_asked) {"),
    # lane D7: the ASM4242's handover before the start (record 0034, section 11.5)
    ("an ASM4242's start asked with no handover first",
     "    t->osc = (unsigned)rdcu_osc_wanted(t->id);",
     "    t->osc = 0;"),
    ("the boot wait not held for the handover",
     "        if (tb[i].osc || (tb[i].owed & ASK_BIT(RDCU_TBT_ASK_START))) return 1;",
     "        if (tb[i].owed & ASK_BIT(RDCU_TBT_ASK_START)) return 1;"),
    ("a stop while the handover runs: the start asked all the same",
     "    if (t->want != RDCU_TBT_ASK_STOP) {",
     "    if (1) {"),
    ("an ask made while the handover runs",
     "    if (t->osc) {\r\n        osc_turn(t);\r\n        return;\r\n    }\r\n    asks(t);",
     "    asks(t);\r\n    if (t->osc) {\r\n        osc_turn(t);\r\n        return;\r\n    }"),
    # lane D0b: the settings table's version 2, RDCU_TBT_SET_PCIE_TUNNEL (record 0034, section 11.7)
    ("the PCI Express tunnel's setting left 0",
     "    t->set[RDCU_TBT_SET_PCIE_TUNNEL].Value = rdcu_tb_notbpcie ? 0 : RDCU_TBT_SET_PCIE_TUNNEL_DEFAULT;",
     "    t->set[RDCU_TBT_SET_PCIE_TUNNEL].Value = 0;"),
    ("/NOTBPCIE not read for the PCI Express tunnel's setting",
     "    t->set[RDCU_TBT_SET_PCIE_TUNNEL].Value = rdcu_tb_notbpcie ? 0 : RDCU_TBT_SET_PCIE_TUNNEL_DEFAULT;",
     "    t->set[RDCU_TBT_SET_PCIE_TUNNEL].Value = RDCU_TBT_SET_PCIE_TUNNEL_DEFAULT;"),
    # Lane D5: the switches applied to the scan, the grant and the USB3 tunnel.
    ("/NOTB still queues host interfaces for startup",
     "    for (i = 0; !rdcu_tb_notb && i < tbd.nhosts; i++) {",
     "    for (i = 0; i < tbd.nhosts; i++) {"),
    ("/NOTB not passed to the hot plug grant",
     "rdcu_tbd_grant(&tbd, rdcu_tb_pcihp, rdcu_tb_notb, ports)",
     "rdcu_tbd_grant(&tbd, rdcu_tb_pcihp, 0, ports)"),
    ("/PCIHP not passed to the hot plug grant",
     "rdcu_tbd_grant(&tbd, rdcu_tb_pcihp, rdcu_tb_notb, ports)",
     "rdcu_tbd_grant(&tbd, 0, rdcu_tb_notb, ports)"),
    ("/NOTBUSB not read for the USB3 tunnel's setting",
     "    if (rdcu_tb_notbusb) t->set[RDCU_TBT_SET_USB3_TUNNEL].Value = 0;\r\n",
     ""),
    ("a failed resume counted ended before its teardown",
     "            t->up_failed = 1;\r\n",
     ""),
    ("a failed resume never counted ended",
     "    t->up_failed = 0;                   /* nothing of it left to wait for: an NVMe start judged anew by its port */\r\n",
     ""),
    ("a teardown keeping the NVMe side's named paths",
     "        rdcu_nv_side->unnamed((unsigned)(t - tb), 0xFFFFFFFFUL);\r\n",
     "        ;\r\n"),
    ("a teardown for Windows dropping the names",
     "    if (!(t->handover && ",
     "    if (!(0 && "),
]

HEADERS = ("rdcutsv.h", "rdcutbd.h", "rdcuplt.h")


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
        sys.exit("tbalter: no compile command")
    with open(os.path.join(a.src, "rdcutb.c"), "rb") as f:
        text = f.read().decode("ascii")
    heads = {}
    for h in HEADERS:
        with open(os.path.join(a.src, h), "rb") as f:
            heads[h] = f.read()
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("tbalter: %d (%s): its text occurs %d times in rdcutb.c" % (n, what, text.count(old)))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        for h in HEADERS:
            with open(os.path.join(d, h), "wb") as f:
                f.write(heads[h])
        tb = os.path.join(d, "rdcutb.c")
        with open(tb, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "tbmodel.exe" if os.name == "nt" else "tbmodel")
        c = [x.replace("{tb}", tb).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("tbalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
            out, rc = r.stdout.decode("ascii", "replace"), r.returncode
        except subprocess.TimeoutExpired:
            out, rc = "", "a time-out"
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if rc != 1 or not fails:
            print("tbalter: %d (%s): tbmodel did not fail the altered copy by a check (exit %s)" % (n, what, rc))
            return 1
        else:
            print("tbalter: %d (%s): failed as it must, %d check(s), the first: %s" % (n, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("tbalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
