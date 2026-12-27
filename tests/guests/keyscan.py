"""Scans files for the product number of one row of the key file. The number
is read here and never printed: only counts and file names are.
  keyscan.py KEYS.CSV IMAGE-NAME --disk DISK.IMG ...   (which files of a FAT disk hold it)
  keyscan.py KEYS.CSV IMAGE-NAME --tree DIR|FILE ...   (host files)"""
import csv, os, sys
key = None
with open(sys.argv[1], newline="", encoding="utf-8", errors="replace") as f:
    for row in csv.DictReader(f):
        if row.get("image", "").strip() == sys.argv[2]:
            key = row.get("key", "").strip()
if not key:
    sys.exit("no row")
groups = key.split("-")
digits = [g for g in groups if g.upper() != "OEM"]
pats = set()
for s in (key, "".join(groups), "".join(digits), "-".join(digits), digits[1] if len(digits) > 1 else key):
    for v in (s, s.lower(), s.upper()):
        pats.add(v.encode("ascii")); pats.add(v.encode("utf-16-le"))
pats = sorted(pats, key=len)
names = ["whole", "variant"]
def hits(b):
    return sum(b.count(p) for p in pats)
mode = sys.argv[3]
total = 0
if mode == "--disk":
    import fatimg
    for d in sys.argv[4:]:
        raw = open(d, "rb").read()
        n = hits(raw)
        print("%s: %d hits in the raw image" % (d, n))
        fs = fatimg.open_fs(d, read_only=True)
        for p in fs.walk.files("/"):
            try:
                h = hits(fs.readbytes(p))
            except Exception as e:
                print("  unreadable", p, type(e).__name__); continue
            if h:
                print("  %d in %s" % (h, p))
        fs.close()
else:
    nfiles = 0
    for t in sys.argv[4:]:
        files = [t] if os.path.isfile(t) else [os.path.join(r, x) for r, _, fl in os.walk(t) for x in fl]
        for p in files:
            if p.lower().endswith("disk.img"):
                continue
            nfiles += 1
            h = hits(open(p, "rb").read())
            if h:
                total += h; print("  %d in %s" % (h, p))
    print("%d files scanned, %d hits" % (nfiles, total))
