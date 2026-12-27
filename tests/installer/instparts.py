#!/usr/bin/env python3
"""The release check of instalter's four parts: instparts.py LOG1 LOG2 LOG3 LOG4.

The logs are those of "instalter.py --part 1/4" to "--part 4/4". It passes only when each log ends
its part with nothing failed and nothing unjudged, and the copies reported as failed as they must,
over the four logs, are exactly 1 to the length of the list, each once."""
import re
import sys


def check(texts):
    """the faults of four parts' logs; none means the list was judged, each copy once"""
    faults, parts, lengths, lists, seen = [], [], set(), set(), []
    for i, text in enumerate(texts, 1):
        lines = [line.rstrip() for line in text.splitlines()]
        heads = [m for m in (re.fullmatch(r"instalter: part ([0-9]+) of 4: copies [0-9]+ to [0-9]+ of ([0-9]+), list ([0-9a-f]{16})", line)
                             for line in lines) if m]
        ends = [line for line in lines if re.fullmatch(r"instalter: [0-9]+ altered copies, .*", line)]
        if len(heads) != 1 or len(ends) != 1:
            faults.append("log %d: not one part line and one summary line" % i)
            continue
        parts.append(int(heads[0].group(1)))
        lengths.add(int(heads[0].group(2)))
        lists.add(heads[0].group(3))
        if not ends[0].endswith(", 0 not failed as they must, 0 not judged"):
            faults.append("log %d: %s" % (i, ends[0]))
        for line in lines:
            m = re.match(r"instalter: ([0-9]+) \(", line)
            if m and ": failed as it must, FAIL: " in line:
                seen.append(int(m.group(1)))
            elif m:
                faults.append("log %d: %s" % (i, line[:160]))
    if sorted(parts) != [1, 2, 3, 4]:
        faults.append("the logs are not parts 1 to 4, each once: %s" % sorted(parts))
    if len(lists) > 1:
        faults.append("the parts ran different lists: %s" % sorted(lists))
    if len(lengths) != 1:
        faults.append("the parts do not agree on the list's length: %s" % sorted(lengths))
    elif sorted(seen) != list(range(1, max(lengths) + 1)):
        faults.append("the copies judged are not 1 to %d, each once: %d lines, %d numbers" %
                      (max(lengths), len(seen), len(set(seen))))
    return faults


def main(paths):
    if len(paths) != 4:
        sys.exit("instparts: four logs, of --part 1/4 to 4/4")
    texts = []
    for path in paths:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            texts.append(f.read())
    faults = check(texts)
    for fault in faults:
        print("instparts: " + fault)
    if not faults:
        print("OK: instparts: every copy of the list failed as it must, each once")
    sys.exit(1 if faults else 0)


if __name__ == "__main__":
    main(sys.argv[1:])
