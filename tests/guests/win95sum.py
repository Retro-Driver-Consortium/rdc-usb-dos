"""One line per Windows 95 run of win95run.py, from the files the run left.

  win95sum.py RUNS_DIR [--json OUT.json]

For each run folder: the markers met; VER; the USB host controllers as
the registry export of HKEY_LOCAL_MACHINE\\Enum shows them (every PCI
device whose compatible ids name class 0C03: its DeviceDesc, Class and
Driver) with Config Manager's Problem and Status from HKEY_DYN_DATA (as
Device Manager shows them: problem 0 is "working properly"); the devnodes
WINUSB.VXD made (Enum\\WINUSB) with theirs; each stick's letter and checks
(the copy off and the write compared by FC /B in the guest and by the host
on the stick image afterwards, the line typed back); the hot plugged stick;
whether Windows turned the machine off; the second boot's letter; the
keyboard's text in COPY CON; whether the mouse moved the pointer (the two
screendumps around the movement differ).
"""
import argparse
import glob
import json
import os
import re
import sys


def parse_reg(path):
    """REGEDIT4 text -> {key: {name: value-text}}."""
    out = {}
    if not os.path.exists(path):
        return out
    raw = open(path, "rb").read()
    t = raw.decode("utf-16-le") if raw[:2] == b"\xff\xfe" else raw.decode("latin-1")
    key = None
    pending = ""
    for line in t.splitlines():
        if pending:
            line = pending + line.strip()
            pending = ""
        if line.endswith("\\") and not line.startswith("["):
            pending = line[:-1]
            continue
        if line.startswith("[") and line.endswith("]"):
            key = line[1:-1]
            out.setdefault(key, {})
        elif key and "=" in line:
            n, v = line.split("=", 1)
            out[key][n.strip('"')] = v
    return out


def dword(v):
    """hex:1c,00,00,00 -> 28"""
    m = re.match(r"hex:(.*)", v or "")
    if not m:
        return None
    b = [int(x, 16) for x in m.group(1).split(",") if x.strip()]
    return sum(x << (8 * i) for i, x in enumerate(b[:4]))


def unq(v):
    return (v or "").strip('"').replace("\\\\", "\\")


def devices(enum, dyn):
    """The USB controllers and WINUSB's devnodes, with problem codes."""
    prob = {}
    for k, vals in dyn.items():
        hk = unq(vals.get("HardWareKey"))
        if hk:
            prob[hk.upper()] = (dword(vals.get("Problem")), dword(vals.get("Status")))
    hc, wu = [], []
    for k, vals in enum.items():
        rel = k.split("\\Enum\\", 1)[-1] if "\\Enum\\" in k else None
        if not rel or rel.count("\\") != 2:
            continue
        comp = unq(vals.get("CompatibleIDs")).upper()
        p = prob.get(rel.upper())
        item = dict(key=rel, desc=unq(vals.get("DeviceDesc")), cls=unq(vals.get("Class")),
                    driver=unq(vals.get("Driver")),
                    problem=None if p is None else p[0], present=p is not None)
        if rel.upper().startswith("PCI\\") and "CC_0C03" in comp:
            hc.append(item)
        elif rel.upper().startswith("WINUSB\\") or rel.upper().startswith("ESDI\\WINUSB"):
            wu.append(item)
    return hc, wu


def rd(p):
    return open(p, "rb").read().decode("latin-1").strip() if os.path.exists(p) else None


def png_same(a, b):
    if not (a and b and os.path.exists(a) and os.path.exists(b)):
        return None
    return open(a, "rb").read() == open(b, "rb").read()


def one(run):
    r = json.load(open(os.path.join(run, "result.json")))
    out = os.path.join(run, "out")
    s = dict(run=os.path.basename(run), base=os.path.basename(os.path.dirname(r.get("base", ""))),
             controller=r.get("controller"), kind=r.get("kind"),
             markers=[m[0] for m in r.get("markers", [])], notes=r.get("notes", []),
             enters=r.get("enters"))
    s["ver"] = rd(os.path.join(out, "VER.TXT"))
    for tag, e, d in (("boot1", "ENUM1.REG", "DYN1.REG"), ("boot2", "ENUM3.REG", "DYN3.REG")):
        hc, wu = devices(parse_reg(os.path.join(out, e)), parse_reg(os.path.join(out, d)))
        s[tag + "_hc"] = hc
        s[tag + "_winusb"] = wu
    ck = r.get("checks", {})
    for tag in ("16", "HB", "32"):
        L = rd(os.path.join(out, "L%s.TXT" % tag))
        letter = L.split("=", 1)[1].strip() if L and "=" in L else None
        fc = rd(os.path.join(out, "FC%s.TXT" % tag))
        fw = rd(os.path.join(out, "FW%s.TXT" % tag))
        s["stick_" + tag] = dict(
            letter=letter or None,
            read_fc=None if fc is None else ("no differences" in fc),
            read_host=ck.get("copy_off_" + tag),
            write_fc=None if fw is None else ("no differences" in fw),
            write_host=ck.get("write_bin_" + tag),
            line=ck.get("write_txt_" + tag))
    hp = rd(os.path.join(out, "HP.TXT"))
    s["hotplug"] = dict(letter=(hp.splitlines()[0].split("=", 1)[1].strip() or None) if hp else None,
                        typed="HOT PLUGGED STICK" in (hp or ""),
                        after_unplug=rd(os.path.join(out, "HPGONE.TXT")))
    hc2, wu2 = devices(parse_reg(os.path.join(out, "ENUM2.REG")), {})
    s["after_unplug_devnodes"] = len(wu2) if os.path.exists(os.path.join(out, "ENUM2.REG")) else None
    l2 = rd(os.path.join(out, "L2.TXT"))
    s["boot2_letter"] = (l2.split("=", 1)[1].strip() or None) if l2 else None
    s["boot2_dir"] = bool(rd(os.path.join(out, "DIR2.TXT")))
    s["off1"] = "off1" in s["markers"]
    s["off2"] = "off2" in s["markers"]
    s["kbd"] = rd(os.path.join(out, "KBD.TXT"))
    bm = sorted(glob.glob(os.path.join(run, "*-before-mouse.png")))
    am = sorted(glob.glob(os.path.join(run, "*-after-mouse.png")))
    same = png_same(bm[0] if bm else None, am[0] if am else None)
    s["mouse_moved"] = None if same is None else (not same)
    return s


def line(s):
    def hc(lst):
        return "; ".join("%s [%s] %s" % (d["desc"], d["cls"] or "-",
                                        "problem %s" % d["problem"] if d["problem"] else
                                        ("ok" if d["present"] else "not present")) for d in lst) or "none"
    t = ["%s %s %s %s" % (s["run"], s["base"], s["controller"], s["kind"]),
         "  markers: " + " ".join(s["markers"]) + ("  (Enter sent %s times)" % s["enters"] if s["enters"] else ""),
         "  controller: " + hc(s["boot1_hc"]),
         "  WINUSB devnodes: " + hc(s["boot1_winusb"])]
    if s["kind"] in ("S", "L"):
        for tag in ("16", "HB", "32"):
            k = s["stick_" + tag]
            t.append("  stick %s: letter %s read fc %s host %s write fc %s host %s line %r" % (
                tag, k["letter"], k["read_fc"], k["read_host"], k["write_fc"], k["write_host"], k["line"]))
        t.append("  hotplug: %s; after unplug: %s; devnodes after unplug %s" % (
            s["hotplug"], s["after_unplug_devnodes"] and s["after_unplug_devnodes"], s["after_unplug_devnodes"]))
    if s["kind"] == "H":
        t.append("  keyboard: %r; mouse moved: %s" % (s["kbd"], s["mouse_moved"]))
    t.append("  turned off: %s; second boot letter %s, listed %s, controller %s; off2 %s" % (
        s["off1"], s["boot2_letter"], s["boot2_dir"], hc(s["boot2_hc"]), s["off2"]))
    if s["notes"]:
        t.append("  notes: " + " | ".join(s["notes"]))
    return "\n".join(t)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("runs")
    ap.add_argument("--json")
    a = ap.parse_args()
    allr = []
    for run in sorted(glob.glob(os.path.join(a.runs, "*"))):
        if os.path.exists(os.path.join(run, "result.json")):
            try:
                s = one(run)
            except Exception as e:  # noqa: BLE001
                print("%s: %s" % (run, e), file=sys.stderr)
                continue
            allr.append(s)
            print(line(s))
    if a.json:
        json.dump(allr, open(a.json, "w"), indent=1)


if __name__ == "__main__":
    main()
