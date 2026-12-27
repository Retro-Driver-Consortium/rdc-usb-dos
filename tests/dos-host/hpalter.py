#!/usr/bin/env python3
"""hpalter.py - altered copies of src/dos/rdcuhp.c that tests/dos-host/hpmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, section 11.4, lane D4). Each
alteration undoes one rule of rdcuhp.c (PCI Express hot plug done by the driver on DOS); the
altered file is written into a folder of its own with the two headers it includes as they stand
(rdcutsv.h, rdcuplt.h), so that src/dos is not on the include path; hpmodel is built with it and
run, and the run must fail by a check: exit 1 with a FAILED line. Each alteration's text must
occur exactly once in the file.

    python hpalter.py --src DIR --work DIR -- <the compile command>

DIR is src/dos. In the compile command, {hp} stands for the copy, {exe} for the program to build
and {dir} for the copy's folder.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the xHCI placed not given to the seam",
     "        t->add_owed = 1;\r\n        ev_line(\"placed, to be given",
     "        ev_line(\"placed, to be given"),
    ("a function not the host's to start given to the seam",
     "        if (!e->Start) {",
     "        if (0) {"),
    ("the button's stop not given to the seam",
     "        if (t != 0 && t->start && h.state == S_LIVE) {",
     "        if (0) {"),
    ("a stop of a function whose start was not given not answered",
     "        if (RdcuPciHpStopped(h.hp, e->Location, e->Generation) == RDCU_OK) h.answers++;\r\n",
     ""),
    ("the seam's answers not given to the hot plug",
     "    owed(!h.pend_valid);\r\n    answers();\r\n",
     "    owed(!h.pend_valid);\r\n"),
    ("a removal not given to the seam",
     "                if (rdcu_hp_gone(t->loc, t->gen)) t->used = 0;",
     "                if (1) t->used = 0;"),
    ("a removal given again once refused never",
     "                if (rdcu_hp_gone(t->loc, t->gen)) t->used = 0;",
     "                if (h.full == 0 && rdcu_hp_gone(t->loc, t->gen)) t->used = 0;"),
    ("a stop given again once refused never",
     "                if (rdcu_hp_stop(t->loc, t->stop_gen)) t->stop_owed = 0;",
     "                if (h.full == 0 && rdcu_hp_stop(t->loc, t->stop_gen)) t->stop_owed = 0;"),
    ("a start given again once refused never",
     "                if (rdcu_hp_add(t->loc, t->gen, t->id, t->cls)) {",
     "                if (h.full == 0 && rdcu_hp_add(t->loc, t->gen, t->id, t->cls)) {"),
    ("a removal the seam's queue refused dropped",
     "                t->gone_owed = 1;       /* the entry kept until the seam has it (owed()) */",
     "                t->gone_owed = 0;\r\n                t->used = 0;"),
    ("a start not held while a removal at its place is owed",
     "!gone_owed_at(t->loc) &&",
     ""),
    ("a companion not held while its EHCI is owed",
     "!((t->cls == CLS_OHCI || t->cls == CLS_UHCI) && ehci_owed_at(t->loc >> 3))",
     "1"),
    ("a gone function's stopped places kept",
     "        rdcu_stopped_gone((RDCU_U32)e->Location & 0xFFFFUL);",
     "        ;"),
    ("the wrong controller's stopped places dropped",
     "        rdcu_stopped_gone((RDCU_U32)e->Location & 0xFFFFUL);",
     "        rdcu_stopped_gone((RDCU_U32)e->Port & 0xFFFFUL);"),
    ("a function gone kept as told",
     "            t->used = 0;\r\n        }\r\n        return 1;",
     "        }\r\n        return 1;"),
    ("the port an action names not kicked",
     "                kick(h.ports[i]);\r\n                return;\r\n",
     "                return;\r\n"),
    ("an action's kick not held to the host interface's bus",
     "        if (hl != 0xFFFFFFFFUL && ((h.ports[i] >> 8) & 0xFFUL) == ((hl >> 8) & 0xFFUL)) {",
     "        if (hl != 0xFFFFFFFFUL) {"),
    ("no port on the host interface's bus: none kicked",
     "    if (n != 0) return;\r\n",
     "    return;\r\n"),
    ("the ports not looked at again after a resume",
     "        h.kick_all = 1;                 /* every port looked at again: what came or went meanwhile */",
     "        h.kick_all = 0;"),
    ("a suspended handle still called",
     "    if (h.state != S_LIVE && h.state != S_DROPPING) return;",
     "    if (h.state == S_GONE || h.state == S_NONE) return;"),
    ("destroyed before the seam has taken out what it started",
     "        if (!rdcu_hp_dropped()) return;\r\n",
     ""),
    ("the seam not asked to take out what it started",
     "            rdcu_hp_drop();\r\n",
     ""),
    ("a stop's end not waited for",
     "            h.state = S_DROPPING;\r\n            h.down = 1;\r\n",
     "            h.state = S_DROPPING;\r\n"),
    ("not made anew at the start after a stop",
     "    if (h.state == S_GONE && h.again && h.up_owed && !h.down) {",
     "    if (0) {"),
    ("made anew after a restart's stop with no start",
     "    if (h.state == S_GONE && h.again && h.up_owed && !h.down) {",
     "    if (h.state == S_GONE && h.again && !h.down) {"),
    ("a stop after a suspend not made",
     "        if (h.state == S_LIVE || h.state == S_SUSPENDED) {",
     "        if (h.state == S_LIVE) {"),
    ("the boot wait not told of the arrivals",
     "    return (RDCU_U32)rdcu_plt_ms() - h.last_ms < HP_QUIET_MS;",
     "    return 0;"),
    ("the boot wait never quiet",
     "    return (RDCU_U32)rdcu_plt_ms() - h.last_ms < HP_QUIET_MS;",
     "    return 1;"),
    ("the grant's setting off",
     "    h.set[RDCU_PCIHP_SET_ENABLE].Value = 1;",
     "    h.set[RDCU_PCIHP_SET_ENABLE].Value = 0;"),
    ("the work stack not given back at the destruction",
     "    if (!rdcu_ctx_free(h.ctx)) say1(\"its work stack not given back\", 0xFFFFFFFFUL);\r\n",
     ""),
    ("a refused creation's work stack not given back",
     "        h.hp = RDCU_NULL;\r\n        (void)rdcu_ctx_free(h.ctx);\r\n        h.ctx = 0;\r\n        lstart(&l, \"its state not made",
     "        h.hp = RDCU_NULL;\r\n        h.ctx = 0;\r\n        lstart(&l, \"its state not made"),
    ("a handle not destroyed not said at the unload",
     "        say1(\"not destroyed at the shut down: the slots left as they are\", 0xFFFFFFFFUL);\r\n        return 1;",
     "        return 0;"),
    ("the starts given before every event is read",
     "    owed(!h.pend_valid);",
     "    owed(1);"),
    ("the events not read after a call",
     "    if (!call()) return;\r\n    if (events()) owed(1);\r\n}\r\n",
     "    (void)call();\r\n}\r\n"),
]

HEADERS = ("rdcutsv.h", "rdcuplt.h")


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
        sys.exit("hpalter: no compile command")
    with open(os.path.join(a.src, "rdcuhp.c"), "rb") as f:
        text = f.read().decode("ascii")
    heads = {}
    for h in HEADERS:
        with open(os.path.join(a.src, h), "rb") as f:
            heads[h] = f.read()
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("hpalter: %d (%s): its text occurs %d times in rdcuhp.c" % (n, what, text.count(old)))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        for h in HEADERS:
            with open(os.path.join(d, h), "wb") as f:
                f.write(heads[h])
        hp = os.path.join(d, "rdcuhp.c")
        with open(hp, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "hpmodel.exe" if os.name == "nt" else "hpmodel")
        c = [x.replace("{hp}", hp).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("hpalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        try:
            r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
            out, rc = r.stdout.decode("ascii", "replace"), r.returncode
        except subprocess.TimeoutExpired:
            out, rc = "", "a time-out"
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if rc != 1 or not fails:
            print("hpalter: %d (%s): hpmodel did not fail the altered copy by a check (exit %s)" % (n, what, rc))
            return 1
        else:
            print("hpalter: %d (%s): failed as it must, %d check(s), the first: %s" % (n, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("hpalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
