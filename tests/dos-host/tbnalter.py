#!/usr/bin/env python3
"""tbnalter.py - altered copies of src/common/rdcutbn.c that tests/dos-host/tbnmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0034, sections 7.1 and 11.6, lane D6). Each
alteration undoes one rule of rdcutbn.c; the copy is written into a folder of its own,
tbnmodel.c is built with it and run, and it must fail by a check. Each alteration's text must
occur exactly once in rdcutbn.c. The unaltered file is built and run first: where rdc-usb-core's
rdcutbt.h has no view (before its contract 0.17) the converter's view part is not compiled, and
only the alterations of the host node and of the build without the view are made; with the view,
those of the host node and of the view.

    python tbnalter.py --src rdcutbn.c --work DIR -- <the compile command>

In the compile command, {src} stands for the copy and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

# (what, the part it needs: host, noview or view, the text, its replacement)
ALTERATIONS = [
    ("the host interface's version not marked not known", "host",
     "    t->bw_up = RDCU_TN_NONE32;\r\n    t->bw_down = RDCU_TN_NONE32;\r\n    (void)name_add",
     "    t->bw_up = 0;\r\n    t->bw_down = RDCU_TN_NONE32;\r\n    (void)name_add"),
    ("the view's state not written into the host node", "host",
     "    t->tunnel = (unsigned char)state;\r\n", ""),
    ("the host's location not given", "host",
     "    t->route_lo = h->loc;\r\n", ""),
    ("a node written past the caller's room", "host",
     "if (o->n < o->max && o->p != 0)", "if (o->p != 0)"),
    ("built without the view, the host marked whole", "noview",
     "    if (state == RDCU_TBN_WHOLE) state = RDCU_TBN_NOTBUILT;\r\n", ""),
    ("a byte past FEh written as known", "view",
     "known(v, bit) && x < 0xFFUL ?", "known(v, bit) ?"),
    ("a byte not known written as its value", "view",
     "return known(v, bit) && x < 0xFFUL ?", "return x < 0xFFUL ?"),
    ("a double word not known written as 0", "view",
     "return known(v, bit) ? x : RDCU_TN_NONE32;", "return known(v, bit) ? x : 0;"),
    ("ids not known written as 0", "view",
     "        t->vendor = (unsigned short)RDCU_TN_NONE16;\r\n", "        t->vendor = 0;\r\n"),
    ("the lane's state from the wrong bits", "view",
     "(v->State >> 26) & 0xFUL", "(v->State >> 24) & 0xFUL"),
    ("the host interface's adapter kept", "view",
     "        if (known(v, RDCU_TBT_VK_TYPE) && v->Type == RDCU_TBT_ADP_HI) return;\r\n", ""),
    ("an adapter at a tunnel's near end not in use", "view",
     "v.NearRouteHi == a->RouteHi && v.Src == a->Port)", "v.NearRouteHi == a->RouteHi && v.Src == a->Port && 0)"),
    ("an adapter at a tunnel's far end not in use", "view",
     "known(&v, RDCU_TBT_VK_DST) && v.Dst == a->Port) return 1;", "known(&v, RDCU_TBT_VK_DST) && v.Dst == a->Port && 0) return 1;"),
    ("every adapter the view lists in use", "view",
     "        if (in_use(b, nodes, v)) t.flags |= RDCU_TNF_ACTIVE;",
     "        if (v->Flags & RDCU_TBT_VF_ACTIVE) t.flags |= RDCU_TNF_ACTIVE;"),
    ("a router's port the host's USB4 port the view gives", "view",
     "t.port = (unsigned char)(d == 0 ? 0 : route_level(v->RouteLo, v->RouteHi, d - 1));",
     "t.port = b8(v, RDCU_TBT_VK_PORT, v->Port);"),
    ("a tunnel's near router one level too deep", "view",
     "t.port = (unsigned char)route_depth(v->NearRouteLo, v->NearRouteHi);",
     "t.port = (unsigned char)(route_depth(v->NearRouteLo, v->NearRouteHi) + 1);"),
    ("a tunnel found built not marked", "view",
     "        if (v->Flags & RDCU_TBT_VF_FOUND) t.flags |= RDCU_TNF_FIRMWARE;\r\n        t.bw_up = d32",
     "        t.bw_up = d32"),
    ("a device not marked active", "view",
     "        t.flags = RDCU_TNF_ACTIVE;\r\n", "        t.flags = 0;\r\n"),
    ("a device's short id written in the wrong order", "view",
     "(v->ShortId >> (12 - 4 * k)) & 15", "(v->ShortId >> (4 * k)) & 15"),
    ("a truncated view not marked short", "view",
     "                state = RDCU_TBN_SHORT;\r\n", "                state = state;\r\n"),
    ("a view of another version read", "view",
     "hd.Version != RDCU_TBT_VIEW_VERSION || ", ""),
    ("a view's nodes past its bytes read", "view",
     "hd.Nodes > (bytes - sizeof(hd)) / sizeof(RDCU_TBT_VIEW_NODE))", "0)"),
    ("the software connection manager given as the firmware's", "view",
     "t.flags |= (unsigned char)(RDCU_TM_SOFTWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE;",
     "t.flags |= (unsigned char)(RDCU_TM_FIRMWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE;"),
    ("the firmware's security level not given", "view",
     "            if (v.Type == RDCU_TBT_KIND_FIRMWARE) t.bw_down = d32(&v, RDCU_TBT_VK_SECURITY, v.Security);\r\n", ""),
    ("a Thunderbolt router not marked", "view",
     "        if (v->Flags & RDCU_TBT_VF_TBT3) t.flags |= RDCU_TNF_TBT;\r\n", ""),
    ("vendor and model not parted", "view",
     "        if (at != 0) at = name_add(t, at, \" \", 1);\r\n", ""),
    ("a name not made printable", "view",
     "s[i] >= 0x20 && s[i] < 0x7F ? s[i] : '?'", "s[i]"),
    ("a USB3 adapter given as PCI Express", "view",
     "case RDCU_TBT_ADP_USB3_DOWN: case RDCU_TBT_ADP_USB3_UP: return RDCU_TT_USB3;",
     "case RDCU_TBT_ADP_USB3_DOWN: case RDCU_TBT_ADP_USB3_UP: return RDCU_TT_PCIE;"),
]


def build_run(cmd, src, exe):
    d = os.path.dirname(src)
    c = [x.replace("{src}", src).replace("{exe}", exe).replace("{dir}", d) for x in cmd]
    r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
    if r.returncode != 0:
        return None, r.stdout.decode("ascii", "replace")
    r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode, r.stdout.decode("ascii", "replace")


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
        sys.exit("tbnalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    ext = ".exe" if os.name == "nt" else ""
    d = os.path.join(a.work, "a00")
    os.makedirs(d, exist_ok=True)
    src = os.path.join(d, "rdcutbn.c")
    with open(src, "wb") as f:
        f.write(text.encode("ascii"))
    rc, out = build_run(cmd, src, os.path.join(d, "tbnmodel" + ext))
    if rc != 0:
        sys.exit("tbnalter: the unaltered copy did not pass (exit %s):\n%s" % (rc, out))
    part = "noview" if "has no view" in out else "view"
    print("tbnalter: the core's rdcutbt.h %s: the alterations of the host node and of %s" %
          ("has no view" if part == "noview" else "has its view", "the build without it" if part == "noview" else "the view"))
    made = sum(1 for alt in ALTERATIONS if text.count(alt[2]) == 1 and alt[1] in ("host", part))
    def one(item):
        n, (what, need, old, new) = item
        if text.count(old) != 1:
            print("tbnalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        if need not in ("host", part):
            return 0
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcutbn.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        rc, out = build_run(cmd, src, os.path.join(d, "tbnmodel" + ext))
        if rc is None:
            print("tbnalter: %d (%s): the build failed:\n%s" % (n, what, out))
            return 1
        fails = [ln.strip() for ln in out.splitlines() if "FAILED" in ln]
        if rc != 1 or not fails:
            print("tbnalter: %d (%s): tbnmodel did not fail the altered copy by a check (exit %d)" % (n, what, rc))
            return 1
        else:
            print("tbnalter: %d (%s): failed as it must, %d check(s), the first: %s" % (n, what, len(fails), fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("tbnalter: %d altered copies of %d made, %d not failed as they must" % (made, len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
