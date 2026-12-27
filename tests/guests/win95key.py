"""Types a Windows 95 product key into Setup's Certificate of Authenticity
boxes, through QMP, without showing it.

  win95key.py --port N --keys KEYS.CSV --image NAME [--enter]

KEYS.CSV is the user's own file; the "key" of the row whose "image" column
is NAME is read inside this process. Its dash-separated groups are typed
one after the other, the "OEM" group left out (Setup shows it as fixed
text): each box moves to the next when it is full, so no Tab is sent
(--tab sends one between the groups, for boxes that do not); then Enter
with --enter. Start with the focus in the first, empty box. Setup's batch file's
ProductID did not fill these boxes in the OSR2 Setup read, hence this. The
key is never printed, logged or written to a file: QMP's sendkey takes one
key name per call, and nothing of the exchange is kept. Do not take a
screendump while the boxes are filled.
"""
import argparse
import csv
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--keys", required=True)
    ap.add_argument("--image", required=True)
    ap.add_argument("--enter", action="store_true")
    ap.add_argument("--tab", action="store_true")
    ap.add_argument("--whole", action="store_true",
                    help="one box: the whole number as it is, its dashes and OEM typed")
    a = ap.parse_args()
    key = None
    with open(a.keys, newline="", encoding="utf-8", errors="replace") as f:
        for row in csv.DictReader(f):
            if row.get("image", "").strip() == a.image:
                key = row.get("key", "").strip()
    if not key:
        sys.exit("no key for that image in the key file")
    groups = [g for g in key.split("-") if g.upper() != "OEM"]
    if a.whole:
        groups = [key]
    key = None
    q = dosvm.Qmp(a.port)
    try:
        for i, g in enumerate(groups):
            if i and a.tab:
                q.key("tab", 0.3)
            for ch in g:
                q.key((("shift-" if ch.isupper() else "") + ch.lower()) if ch.isalnum() else "minus", 0.15)
        groups = None
        if a.enter:
            time.sleep(0.5)
            q.key("ret", 0.3)
    except Exception:
        groups = None
        sys.exit("typing failed (the message is not shown, since it may hold part of the key)")
    finally:
        q.close()
    print("typed")


if __name__ == "__main__":
    main()
