#!/usr/bin/env python3
"""doximg.py - RDCUDOX.SYS's image as the build linked it (design record 0053, section 12), and the
sum by which its first sector knows the rest put in.

The driver header first; one place for Setup's plan, of rdcudox.h's size, empty; and no data left
out of the file (an empty _BSS), since DOS gives a driver the room of its file.

    python doximg.py RDCUDOX.SYS MAP rdcudox.h
"""
import re
import struct
import sys


def main():
    img = open(sys.argv[1], "rb").read()
    text = open(sys.argv[2], encoding="ascii").read()
    size = int(re.search(r"#define FP_PLANSZ +(\d+)", open(sys.argv[3], encoding="ascii").read()).group(1))
    bad = []
    link, attr, strat, intr = struct.unpack("<IHHH", img[:10])
    if link != 0xFFFFFFFF or attr != 0x8000 or not 18 <= strat < intr < len(img) or img[10:18] != b"RDCUDOX$":
        bad.append("the driver header")
    mark = b"RDCUPLAN\0\0"
    if img.count(mark) != 1:
        bad.append("%d places for the plan" % img.count(mark))
    else:
        at = img.index(mark)
        end = at + size + 2
        if img[at + 8:end].strip(b"\0") or end > len(img):
            bad.append("the plan's place is not empty")
        where = {m.group(2): int(m.group(1), 16) for m in re.finditer(r"^([0-9a-f]{8})[+*]? +(d_plan|d_state)", text, re.M)}
        if where != {"d_plan": at, "d_state": at + size}:
            bad.append("the plan's place is not %d bytes" % size)
    where = {m.group(2): int(m.group(1), 16) for m in re.finditer(r"^0*([0-9a-f]{4,8})[+*]? +(d_sumend|d_sealed)\b", text, re.M)}
    if where.get("d_sealed") != 512 or len(img) % 2 or not bad and at % 2:
        bad.append("the first sector, or an odd length")
    if not bad:
        total = 0
        for k in [*range(512, at, 2), *range(end, len(img), 2)]:
            total = (total + img[k] + 256 * img[k + 1]) & 0xFFFFFFFF
            total = (total << 1 | total >> 31) & 0xFFFFFFFF
        k = where["d_sumend"]
        want = struct.pack("<HI", len(img), total)
        if img[k:k + 6] not in (bytes(6), want):
            bad.append("the sum's place is not empty")
        elif img[k:k + 6] != want:
            with open(sys.argv[1], "r+b") as f:
                f.seek(k)
                f.write(want)
    for ln in text.splitlines():
        if re.match(r"_BSS\s", ln):
            bad.append("data that is not in the file: " + ln.strip())
    if len(img) > 0xF000:
        bad.append("%d bytes" % len(img))
    for b in bad:
        print("doximg: " + b)
    print("doximg: %s, %d bytes" % ("FAILED" if bad else "ok", len(img)))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
