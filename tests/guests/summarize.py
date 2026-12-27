"""Reads the results of baseline.py runs and prints one row per run.

  summarize.py RUNSDIR [--md] [--json FILE]

Each column is read from the files a run left (result.json, screen.txt and
the guest's C:\\RT\\OUT, copied to out\\): nothing is inferred beyond what the
file says. "-" means the check was not part of the run; "?" that the file
it is read from is missing.
"""
import json
import os
import re
import sys


def rd(run, name):
    p = os.path.join(run, "out", name)
    if not os.path.exists(p):
        return None
    return open(p, "rb").read().decode("latin-1").replace("\r", "")


def png_rows(path):
    """The rows of an 8-bit RGB or RGBA PNG (as QEMU's screendump writes it)."""
    import struct
    import zlib
    b = open(path, "rb").read()
    pos, idat, w, h, ct = 8, b"", 0, 0, 2
    while pos < len(b):
        n, t = struct.unpack(">I4s", b[pos:pos + 8])
        d = b[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, _, ct = struct.unpack(">IIBB", d[:10])
        elif t == b"IDAT":
            idat += d
        pos += 12 + n
    bpp = 4 if ct == 6 else 3
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            c = prev[i - bpp] if i >= bpp else 0
            up = prev[i]
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + up) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + up) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                pr = a if pa <= pb and pa <= pc else (up if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        rows.append(bytes(line))
        prev = line
    return rows


def png_diff(a, b):
    """Rows that differ between two screendumps of the same size, as
    (count, first, last); None if the sizes differ."""
    ra, rb = png_rows(a), png_rows(b)
    if len(ra) != len(rb):
        return None
    d = [i for i, (x, y) in enumerate(zip(ra, rb)) if x != y]
    return [len(d), d[0], d[-1]] if d else [0]


def letter(run, tag):
    t = rd(run, "L%s.TXT" % tag)
    if t is None:
        return "?"
    m = re.search(r"LETTER=(\w?)", t)
    return m.group(1) if m and m.group(1) else "none"


def fc_ok(run, name):
    t = rd(run, name)
    if t is None:
        return None
    return "no differences" in t.lower() or "files are identical" in t.lower()


def summarize(run):
    r = json.load(open(os.path.join(run, "result.json")))
    s = dict(name=os.path.basename(run), system=r["system"], ctl=r["controller"],
             kind=r["kind"], mem=r["mem"], win=r["win"], opts=r.get("opts", ""))
    marks = [m[0] for m in r.get("markers", [])]
    s["notes"] = r.get("notes", [])
    if any("not run" in n for n in s["notes"]):
        s["skipped"] = True
        return s
    scr = ""
    if os.path.exists(os.path.join(run, "screen.txt")):
        scr = open(os.path.join(run, "screen.txt"), encoding="latin-1").read()
    s["banner"] = "WINUSB 1.2 - USB" in scr
    m = re.search(r"WINUSB: drives ([A-Z: ]+)", scr)
    s["drives"] = m.group(1).strip() if m else ""
    errs = sorted(set(re.findall(r"WINUSB: (?!drives|USB active)[^\n]*", scr)))
    s["driver_msgs"] = errs
    s["exception"] = "EXCEPTION" in marks
    wi = rd(run, "WININFO.TXT") or ""
    s["controllers"] = re.findall(r"(\w+) controller ([0-9A-F]{4}:[0-9A-F]{4}) at ([0-9A-Fa-f:.]+), IRQ (\w+), (\d+) ports", wi)
    s["core_mode"] = (re.search(r"running in ([^\n]*)", wi) or [None, ""])[1]
    mc = rd(run, "MEMC.TXT") or ""
    m = re.search(r"WINUSB\s+([\d,]+)\s+\(\s*\d+K\)\s+([\d,]+)\s+\(\s*\d+K\)\s+([\d,]+)", mc)
    if m:
        s["mem_total"], s["mem_conv"], s["mem_upper"] = m.groups()
    else:
        m = re.search(r"WINUSB\s+([\d,]+)\s+\(\s*\d+K\)\s+([\d,]+)\s+\(\s*\d+K\)", mc)
        if m:
            s["mem_total"], s["mem_conv"] = m.groups()
    m = re.search(r"Extended \(XMS\)\s+([\d,K]+)\s+([\d,K]+)\s+([\d,K]+)", mc)
    if m:
        s["xms_used"] = m.group(2)
    s["reboot"] = "@@DONE2" in marks
    s["dir2"] = bool((rd(run, "DIR2.TXT") or "").strip())
    if r["kind"] in ("S", "L"):
        ck = r.get("checks", {})
        for tag in ("16", "HB", "32"):
            s["L" + tag] = letter(run, tag)
            s["copy" + tag] = ck.get("copy_off_" + tag)
            s["fc" + tag] = fc_ok(run, "FC%s.TXT" % tag)
            s["write" + tag] = ck.get("write_bin_" + tag)
            s["fw" + tag] = fc_ok(run, "FW%s.TXT" % tag)
            s["rb" + tag] = (rd(run, "RB%s.TXT" % tag) or "").strip()
        hp = rd(run, "HP.TXT") or ""
        m = re.search(r"HP LETTER=(\w?)", hp)
        s["hotplug"] = (m.group(1) or "none") if m else "?"
        s["hotplug_read"] = "HOT PLUGGED STICK" in hp
        un = rd(run, "WIUNPLUG.TXT") or ""
        s["unplug_empty"] = None
        if s["hotplug"] not in ("none", "?"):
            s["unplug_empty"] = bool(re.search(r"%s:\s+slot\s+empty" % s["hotplug"], un))
        s["dirall"] = {}
        for L in "DEFGHIJ":
            t = rd(run, "DA%s.TXT" % L)
            if t is not None:
                m = re.search(r"Volume in drive \w is ([^\n]*)", t)
                s["dirall"][L] = (m.group(1).strip() if m else ("listing" if t.strip() else "empty"))
    else:
        mo = rd(run, "MOUSE.TXT") or ""
        s["int33_reset"] = (re.search(r"RESET AX=(\w+) BX=(\w+)", mo) or [None, None])[1] if mo else None
        s["int33_buttons"] = (re.search(r"RESET AX=\w+ BX=(\w+)", mo) or [None, None])[1] if mo else None
        moves = re.findall(r"T=\w+ B=(\w+) X=(\w+) Y=(\w+)", mo)
        s["mouse_positions"] = len(set((x, y) for _, x, y in moves))
        s["mouse_left"] = any(b == "0001" for b, _, _ in moves)
        s["mouse_right"] = any(b == "0002" for b, _, _ in moves)
        kb = rd(run, "KBD.TXT")
        s["kbd"] = None if kb is None else kb.replace("\x1a", "").strip()
        s["kbd_done"] = "@@STEP KBDDONE" in marks
    if r["win"] != "none":
        ww = rd(run, "WINWI.TXT") or ""
        s["win_mode"] = (re.search(r"running in ([^\n]*)", ww) or [None, ""])[1]
        s["win_dir"] = bool((rd(run, "WINDIR.TXT") or "").strip())
        s["win_exit"] = "@@WINEXIT" in marks
        aw = rd(run, "AFTERWIN.TXT") or ""
        s["after_win"] = (re.search(r"running in ([^\n]*)", aw) or [None, ""])[1]
        s["awdir"] = bool((rd(run, "AWDIR.TXT") or "").strip())
        a2 = rd(run, "AFTERWI2.TXT") or ""
        s["after_win2_disks"] = (re.search(r"Disks (\d+)", a2) or [None, None])[1]
        s["awdir2"] = bool((rd(run, "AWDIR2.TXT") or "").strip())
        import glob
        fa = glob.glob(os.path.join(run, "*-windows-30s.png"))
        fb = glob.glob(os.path.join(run, "*-windows-mouse-moved.png"))
        fc = glob.glob(os.path.join(run, "*-windows-typed.png"))
        if fa and fb:
            s["win_pointer_rows_changed"] = png_diff(fa[0], fb[0])
        if fb and fc:
            s["win_typed_rows_changed"] = png_diff(fb[0], fc[0])
    return s


def main():
    root = sys.argv[1]
    rows = []
    for n in sorted(os.listdir(root)):
        run = os.path.join(root, n)
        if os.path.isdir(run) and os.path.exists(os.path.join(run, "result.json")):
            try:
                rows.append(summarize(run))
            except Exception as e:  # noqa: BLE001
                rows.append(dict(name=n, error=str(e)))
    if "--json" in sys.argv:
        json.dump(rows, open(sys.argv[sys.argv.index("--json") + 1], "w"), indent=1)
    for s in rows:
        print(json.dumps(s))


if __name__ == "__main__":
    main()
