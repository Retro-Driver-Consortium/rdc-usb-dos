#!/usr/bin/env python3
"""The class row table holds every row the units of a link register.

RdcuClCbRegister answers a row past RDCUCL_CB_ROWS_MAX (src/adapt/rdcuclcb.h) with a
refusal, and the devices of that row's class then have no driver. ROWS names the units
that register rows and how many each does. The calls in each linked object are counted
and must be what ROWS says, so that a new row, or calls the compiler made into one,
stop the build; and every call in the sources names one row (&name), so that no loop
or list registers more than its calls show. DOS links the camera's declining row
(rdcuapid) and the camera's own, of which a load registers one: the count is one
above what that image can register."""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# the registering units, by object name, and the calls in each
ROWS = {
    "rdcuhid": 1, "rdcustor": 1, "rdcustot": 1, "rdcuclb": 2, "rdcusrg": 2, "rdcucamh": 1, "rdcuapid": 1,   # DOS
    "rdcuvcls": 2, "rdcuvbtg": 2, "rdcuvsnc": 2,                                             # Windows
}
CALL = re.compile(r"\b(?:call|jmp)\s+(?:near ptr\s+)?RdcuClCbRegister_?\b", re.IGNORECASE)


def table_size(text):
    found = re.search(r"^#define\s+RDCUCL_CB_ROWS_MAX[ \t]+(\d+)UL[ \t\r]*$", text, re.MULTILINE)
    if not found:
        raise SystemExit("rdcuclcb.h: RDCUCL_CB_ROWS_MAX is not found")
    return int(found[1])


def expected(name):
    """What ROWS says of an object, by its file name; 0 where it names no such unit."""
    stem = Path(name).stem.split("-")[-1]
    # the Windows images' storage unit leaves its row to rdcuvcls (RDCU_POLL_CLASSES)
    if stem == "rdcustor" and "-" in Path(name).stem:
        return 0
    if stem in ROWS:
        return ROWS[stem]
    # the DOS test image's own builds of a unit end in t or q
    return ROWS.get(stem[:-1], 0) if stem[-1:] in ("t", "q") else 0


def rows_of(wdis, objects):
    """The calls of each object that has one, by its path."""
    rows = {}
    for path in map(Path, objects):
        count = 0
        # the name stands in the object's external symbols where the unit calls it
        if b"RdcuClCbRegister" in path.read_bytes():
            text = subprocess.run([str(wdis), str(path)], check=True, capture_output=True, text=True,
                                  errors="replace").stdout
            count = len(CALL.findall(text))
        if count != expected(path.name):
            raise SystemExit(f"{path.name}: {count} calls of RdcuClCbRegister where check-class-rows.py "
                             f"says {expected(path.name)}")
        if count:
            rows[str(path)] = count
    return rows


def check_sources(texts):
    """Every call names one row. texts: (name, content) of the sources."""
    for name, text in texts:
        text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.DOTALL)
        for found in re.finditer(r"\bRdcuClCbRegister\b", text):
            after = text[found.end():].lstrip()
            if re.match(r"\(\s*&\s*\w+\s*\)", after) or re.match(r"\(\s*const\s+RDCUCL_CB_ROW\b", after):
                continue
            raise SystemExit(f"{name}: a call of RdcuClCbRegister that does not name one row (&name)")


def check(image, rows, most):
    total = sum(rows.values())
    named = ", ".join(f"{Path(name).name} {count}" for name, count in sorted(rows.items()))
    if not total:
        raise SystemExit(f"{image}: no class row is registered, so the count is not to be trusted")
    if total > most:
        raise SystemExit(f"{image}: {total} class rows for a table of {most} ({named})")
    return f"{image}: {total} class rows, the table holds {most} ({named})"


def hold(image, wdis, objects):
    """The link's check, and the check itself with a table one row too small."""
    check_sources((str(path.relative_to(ROOT)), path.read_text(encoding="utf-8", errors="replace"))
                  for path in sorted((ROOT / "src").rglob("*")) if path.suffix in (".c", ".inc", ".h"))
    most = table_size((ROOT / "src/adapt/rdcuclcb.h").read_text(encoding="utf-8"))
    rows = rows_of(wdis, objects)
    print(check(image, rows, most))
    try:
        check(image, rows, sum(rows.values()) - 1)
    except SystemExit as error:
        print(f"rejected: {error}")
    else:
        sys.exit(f"{image}: a link with more rows than its table was accepted")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--wdis", required=True)
    parser.add_argument("--image", required=True)
    parser.add_argument("--lnk", required=True, help="the link's command file, whose file lines are read")
    args = parser.parse_args()
    lines = Path(args.lnk).read_text(encoding="ascii", errors="replace").splitlines()
    objects = [line.split(None, 1)[1].strip().strip("'\"") for line in lines if line.lower().startswith("file ")]
    hold(args.image, args.wdis, objects)


if __name__ == "__main__":
    main()
