"""The table "what works on which system": one source, written into the pages.

The rows and notes below are the only copy. They are written between the lines
<!-- matrix --> and <!-- /matrix --> of README.md and docs/using/release-notes.md
as a Markdown table, and between <!-- matrix text --> and <!-- /matrix text -->
of the release notes' block of the text manual as a plain grid of at most 79
columns.

    python scripts/rdcu-matrix.py (--check | --write) [--root DIR]

Exit 0 when the pages hold the table as it is here, 1 otherwise. Python 3,
standard library only.
"""

import argparse
import sys
import textwrap
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# the columns: the Markdown head, and the two head lines of the text grid
SYSTEMS = (
    ("DOS", "DOS", ""),
    ("Windows 1 and 2", "Win", "1, 2"),
    ("3.0 real", "3.0", "real"),
    ("3.0 standard", "3.0", "std"),
    ("3.1 standard", "3.1", "std"),
    ("3.0 enhanced", "3.0", "enh"),
    ("3.1 and 3.11 enhanced", "3.1+", "enh"),
)
Y, N, P, W = "Yes", "No", "Part", "PENDING"

# feature, the text grid's shorter name, and a cell for each system: (value, notes)
ROWS = (
    ("Keyboards", "Keyboards", (Y, Y, Y, Y, Y, Y, Y)),
    ("Mice", "Mice", (Y, (P, 1), (Y, 3), (Y, 3), (Y, 3), (Y, 3), (Y, 3))),
    ("Mouse wheel", "Mouse wheel", (Y, (P, 2), (Y, 3), (Y, 3), (Y, 3), (Y, 3), (Y, 3))),
    ("Tablets", "Tablets", (Y, (P, 4), (Y, 3), (Y, 3), (Y, 3), (Y, 3), (Y, 3))),
    ("Disks and sticks", "Disks and sticks", (Y, Y, Y, Y, Y, (Y, 5), (Y, 5))),
    ("UAS drives", "UAS drives", ((Y, 6), (Y, 6), (Y, 6), (Y, 6), (Y, 6), (Y, 6), (Y, 6))),
    ("CD and DVD drives", "CD and DVD drives", ((Y, 7), (Y, 7), (Y, 7), (Y, 7), (Y, 7), (Y, 7), (Y, 7))),
    ("Starting from a USB disk", "Start from a USB disk", (Y, Y, Y, Y, Y, (N, 8), (N, 8))),
    ("Safe removal", "Safe removal", (Y, Y, Y, Y, Y, Y, Y)),
    ("Serial ports", "Serial ports", (Y, (P, 4), (Y, 9), (P, 4), (Y, 9), (P, 4), (P, 4))),
    ("Sound", "Sound", ((Y, 10), (P, 4), (P, 11), (P, 11), (Y, 11), (P, 16), (Y, 16))),
    ("MIDI", "MIDI", (Y, (P, 4), (P, 11), (P, 11), (Y, 11), (P, 16), (Y, 16))),
    ("Cameras", "Cameras", (Y, (P, 4), Y, Y, Y, Y, Y)),
    ("Thunderbolt and USB4 docks", "Thunderbolt/USB4 docks",
     ((Y, 12), (Y, 12), (Y, 12), (Y, 12), (Y, 12), N, (Y, 17))),
    ("Your own USB transfers", "Own USB transfers", (Y, (P, 4), Y, Y, Y, N, N)),
    ("WINUSB programs' interface", "WINUSB programs",
     ((P, 15), (P, 4), (P, 15), (P, 15), (P, 15), (P, 13), (P, 13))),
    ("USB Tree", "USB Tree", (Y, Y, Y, Y, Y, Y, Y)),
    ("WINAUDIO/AUDIOWIN sound on a USB device", "WINAUDIO/AUDIOWIN sound",
     (Y, (P, 4), (P, 4), (N, 14), Y, N, N)),
)

NOTES = (
    "Windows 2.03's pointer follows a USB mouse; Windows 1.04 shows none with only a USB mouse.",
    "The wheel types cursor keys.",
    "With RDCUMOUS.DRV and, for the wheel, RDCUWHL.EXE. Setup can set both up.",
    "For DOS programs only.",
    "The port of a disk that DOS served the older way (Bulk-Only) normally stays so.",
    "At USB 2.0 speed on EHCI and xHCI controllers, at USB 3 speed on xHCI controllers.",
    "Load RDCUCD.SYS and MSCDEX or SHSUCDX in DOS, before Windows starts.",
    "Windows is not started in this mode from a USB disk the driver serves.",
    "With the communications driver (Setup's /COMM).",
    "For programs written for this driver. Sound Blaster programs need WINAUDIO/AUDIOWIN.",
    "Wave and MIDI: standard mode, Windows 3.1 or 3.0 with the Multimedia Extensions (/STD). "
    "Else 3.0 has beeps, synthesizer voices and, in real mode, system sounds.",
    "The USB devices on the dock, and with /NVME its NVMe drives.",
    "The driver's status, the USB tree, disks and safe removal.",
    "WINAUDIO/AUDIOWIN cannot run Windows 3.0 in standard mode.",
    "Through RDCUWAPI.COM, without WINUSB's transfer and raw write calls.",
    "With the Sound and MIDI part chosen in Setup. Windows 3.0 needs the Multimedia Extensions.",
    "As note 12, with the dock connected before Windows starts.",
)


# said once under the table
CHOOSE = ("Serial ports, sound, MIDI, cameras, Thunderbolt and USB4, access to other USB devices for "
          "DOS programs, and the bridge to a Bluetooth app (BTWIN) are parts you choose in Setup.")


def cell(c):
    return (c, None) if isinstance(c, str) else c


def markdown():
    out = ["| Feature | " + " | ".join(s[0] for s in SYSTEMS) + " |",
           "|---|" + "---|" * len(SYSTEMS)]
    for name, _short, cells in ROWS:
        line = [name]
        for c in cells:
            value, note = cell(c)
            line.append(value if note is None else f"{value} <sup>{note}</sup>")
        out.append("| " + " | ".join(line) + " |")
    out.append("")
    out += [f"{i}. {n}" for i, n in enumerate(NOTES, 1)]
    out += ["", CHOOSE]
    return out


def grid():
    name_w, col_w = 24, 8
    out = []
    for k in (1, 2):
        out.append((" " * name_w + "".join(s[k].ljust(col_w) for s in SYSTEMS)).rstrip())
    out.append("-" * 79)
    for _name, short, cells in ROWS:
        line = short.ljust(name_w)[:name_w]
        for c in cells:
            value, note = cell(c)
            line += (value if note is None else f"{value} {note}").ljust(col_w)
        out.append(line.rstrip())
    out.append("")
    for i, n in enumerate(NOTES, 1):
        out += textwrap.wrap(n, 79, initial_indent=f"{i:2d}. ", subsequent_indent="    ",
                             break_on_hyphens=False)
    out += [""] + textwrap.wrap(CHOOSE, 79, break_on_hyphens=False)
    return out


PAGES = (
    ("README.md", "<!-- matrix -->", "<!-- /matrix -->", markdown),
    ("docs/using/release-notes.md", "<!-- matrix -->", "<!-- /matrix -->", markdown),
    ("docs/using/release-notes.md", "<!-- matrix text -->", "<!-- /matrix text -->", grid),
)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", type=Path, default=ROOT)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--check", action="store_true")
    g.add_argument("--write", action="store_true")
    args = ap.parse_args(argv)
    bad = 0
    for page, begin, end, make in PAGES:
        path = args.root / page
        raw = path.read_bytes().decode("ascii")
        nl = "\r\n" if "\r\n" in raw else "\n"
        lines = raw.split(nl)
        if lines.count(begin) != 1 or lines.count(end) != 1 or lines.index(begin) > lines.index(end):
            print(f"FAIL: matrix: {page}: needs the lines {begin} and {end}, once each")
            bad = 1
            continue
        i, j = lines.index(begin), lines.index(end)
        want = make()
        if make is markdown:
            want = [""] + want + [""]
        if lines[i + 1:j] == want:
            continue
        if args.check:
            print(f"FAIL: matrix: {page}: the table at {begin} is not this script's; "
                  "edit the script and run it with --write")
            bad = 1
        else:
            path.write_bytes(nl.join(lines[:i + 1] + want + lines[j:]).encode("ascii"))
    if not bad:
        print(f"OK: matrix: {len(ROWS)} features, {len(SYSTEMS)} systems, {len(PAGES)} places")
    return bad


if __name__ == "__main__":
    sys.exit(main())
