#!/usr/bin/env python3
"""treealter.py - altered copies that stoplistmodel.c, sftmodel.c and idmodel.c must fail
(design record 0010, section 24).

Written new in rdc-usb-dos; test code. Each alteration undoes one rule; the copy
goes into a folder of its own, the model is built with that folder first on the
include path and run, and it must fail. Each text must occur exactly once.

    python treealter.py --src FILE --model stoplist|sft|id|vapi|vapiej|vapiids --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder and {exe} for
the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = {
    "stoplist": [
        ("the route not looked at", "stop_rows[i].port == port && stop_rows[i].route == route", "stop_rows[i].port == port"),
        ("a stop not kept as applied", "    row->applied |= (u16)(1U << slot);\n    row->seen = 1;\n", "    row->seen = 1;\n"),
        ("a unit that left stays applied", "        } else if (stop_rows[i].port != 0 && !(stop_met & (1UL << i))) {", "        } else if (0) {"),
        ("a controllers' stop forgets nothing", "stop_rows[i].seen = 0;    /* a controllers' stop */", ";"),
        ("a controllers' stop as a hand-over", "stop_rows[i].seen = 0;    /* a controllers' stop */", "stop_rows[i].seen = stop_rows[i].applied = stop_rows[i].here = 0;"),
        ("the hand-over forgets nothing", "        stop_rows[i].applied = 0;\n        stop_rows[i].seen = 0;\n        stop_rows[i].here = 0;", "        ;"),
        ("a failed unit stopped behind the user", "    if (row->here || (row->applied", "    if ((row->applied"),
        ("the other side does not stop it", "    if (UsbScsiRemove(slot) != USB_OK) return 1;\n", ""),
        ("a failed stop gets a letter", "    if (UsbScsiRemove(slot) != USB_OK) return 1;", "    if (UsbScsiRemove(slot) != USB_OK) return 0;"),
        ("stopped at every pass", "    if (row->here || (row->applied & (1U << slot))) return 0;\n", "    if (row->here) return 0;\n"),
        ("no medium stopped", "    if (!medium) return 0;\n", ""),
        ("a gone controller's rows kept", "port >> 8 == bdf) stop_gone |= 1UL << i;", "port >> 8 == bdf) ;"),
        ("every controller's rows dropped", "stop_rows[i].port >> 8 == bdf", "bdf != 0"),
        ("a row dropped under the watch", "if (!stop_busy) stopped_due();", "stopped_due();"),
        ("gone rows left until a pass", "if (!stop_busy) stopped_due();", ";"),
        ("gone rows not dropped after a pass", "    stop_busy = 0;\n#endif\n    stopped_due();\n", "    stop_busy = 0;\n#endif\n"),
        ("the watch never said inside a pass", "    stop_busy = 1;\n", ""),
        ("a new stop dropped with the gone ones", "    stop_gone &= ~(1UL << (row - stop_rows));", "    ;"),
        ("a row never dropped", "            stop_rows[i].port = stop_rows[i].route = 0;\n", ""),
        ("a row dropped before it was seen", "stop_rows[i].port != 0 && stop_rows[i].seen && !", "stop_rows[i].port != 0 && !"),
        ("a unit counted stopped for its neighbour", "if (row == NULL || !(row->applied & (1U << i))) return 0;", "if (row == NULL || !row->applied) return 0;"),
        ("one unit stopped counts for the device", "        if (row == NULL || !(row->applied & (1U << i))) return 0;\n        any = 1;", "        if (row != NULL && (row->applied & (1U << i))) any = 1;"),
        ("room not looked at", "            if (stop_rows[r].port == 0) return 1;\n        return 0;", "            if (stop_rows[r].port == 0) return 1;\n        return 1;"),
        ("a listed place counted as new", "port == 0 ||\n            stop_row(port, route) != NULL)", "port == 0)"),
        ("a full list said kept", "    if (row == NULL) return 0;\n    row->port = port;", "    if (row == NULL) return 1;\n    row->port = port;"),
    ],
    "sft": [
        ("the FCB table not read", "    fcbs = table(read, context, lol + 0x1A, drives);", "    fcbs = RDCU_SFT_NONE;"),
        ("only the first block", "        far_[0] = block[0];\n", "        return RDCU_SFT_NONE;\n"),
        ("an unreadable entry passed over", "entry, 7)) return RDCU_SFT_UNKNOWN;", "entry, 7)) continue;"),
        ("an unreadable block taken as the end", "block, 6)) return RDCU_SFT_UNKNOWN;", "block, 6)) return RDCU_SFT_NONE;"),
        ("an endless chain taken as ended", "    return RDCU_SFT_UNKNOWN;            /* a chain that does not end */", "    return RDCU_SFT_NONE;"),
        ("an unknown table hidden by the other", "return files != RDCU_SFT_NONE ? files : fcbs;", "return fcbs;"),
        ("free entries counted", "            if (!(entry[0] | entry[1])) continue;\n", ""),
        ("the count's high byte not looked at", "(entry[0] | entry[1])", "entry[0]"),
        ("devices and remote files counted", "            if (info & 0x8080) continue;\n", ""),
    ],
    # vapimodel.c: a device of two storage interfaces
    "vapiej": [
        ("one interface alone removed", "    return a == b || (rdcu_stor_same != 0 && rdcu_stor_same(a, b));", "    return a == b;"),
        ("a failed flush answered, its loss kept", "    if (ej_owed) rdcu_slot_told();", "    ;"),
        ("a failed flush of no slot", "nothing stopped\\n\", dev, i, st);\n            ej_failed((int)i, st);", "nothing stopped\\n\", dev, i, st);"),
    ],
    "vapiids": [
        ("the interfaces taken apart", "    return d != RDCU_NULL && rdcu_storage_dev(b) == d;", "    return a == b;"),
        ("every storage device taken as one", "    return d != RDCU_NULL && rdcu_storage_dev(b) == d;", "    return d != RDCU_NULL && rdcu_storage_dev(b) != RDCU_NULL;"),
    ],
    "vapi": [
        ("the test not given to the removal", "    rdcu_stor_same = vapi_same_dev;", "    ;"),
        ("a BIOS disk of the second interface passed over", "        if (rdcu_slot_bios((int)i)) return RDCU_E_DENIED;", "        if (si.DevIndex == k && rdcu_slot_bios((int)i)) return RDCU_E_DENIED;"),
        ("a disc not looked at", "if (si.DeviceType == VAPI_CD) *drives |= RDCU_VAPI_UNTOLD;", ";"),
        ("a CD drive believed empty", "if (si.DeviceType == VAPI_CD) *drives", "if (si.DeviceType == VAPI_CD && si.MediaReady) *drives"),
        ("a disc come since passed over", "        if (drives & RDCU_VAPI_UNTOLD) {        /* a disc found since the first look */", "        if (0) {"),
    ],
    "id": [
        ("presented again takes a second place", "        if (devs[i].dev == dev) return;     /* presented again (RdcuSvcDevRefunction) */\n", "        ;\n"),
        ("the freed place taken at once", "        at = (next_place + i) % VAPI_DEVS;", "        at = i;"),
        ("one generation for all", "        devs[at].gen = ++presents;", "        devs[at].gen = 1;"),
        ("a departed device kept", "        if (devs[i].dev == dev) devs[i].dev = RDCU_NULL;", "        ;"),
        ("id 0 taken as a place", "    if (id == 0 || id > VAPI_DEVS) return RDCU_NULL;", "    if (id > VAPI_DEVS) return RDCU_NULL;\n    if (id == 0) id = 1;"),
    ],
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--model", required=True, choices=sorted(ALTERATIONS))
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("treealter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii").replace("\r\n", "\n")
    name = os.path.basename(a.src)

    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("treealter: %s %d (%s): its text occurs %d times in %s" % (a.model, n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, name), "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, a.model + "model.exe")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("treealter: %s %d (%s): the build failed:\n%s" % (a.model, n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        fails = [ln for ln in r.stdout.decode("ascii", "replace").splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("treealter: %s %d (%s): the model passed the altered copy" % (a.model, n, what))
            return 1
        print("treealter: %s %d (%s): failed as it must, %s" % (a.model, n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS[a.model], 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("treealter: %s: %d altered copies, %d not failed as they must" % (a.model, len(rcs), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
