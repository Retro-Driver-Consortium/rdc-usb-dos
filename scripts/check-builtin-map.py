# SPDX-License-Identifier: GPL-2.0-or-later
"""Allow only the PS/2 DOS core objects, no module of a library (so no C runtime),
and keep the core's code and data within the resident budget."""

import argparse
from pathlib import Path, PureWindowsPath
import re
import sys

OBJECTS = {"rdculape.obj", "rdculapd.obj", "rdculapg.obj", "rdculapy.obj", "rdculaph.obj", "winlib.obj", "rdcupit.obj",
           "ptp.obj", "ps2tp.obj", "kbc.obj", "ps2pad.obj",
           "synaptics.obj", "elan.obj", "alps.obj",
           "tpoint.obj", "mouse.obj", "ps2opt.obj",
           "rdculapu.obj", "rdculapt.obj", "twser.obj", "rdchcrc.obj"}
# Record 0027 family objects: linked always, empty while the build's mask
# leaves the family off, so the map may not list them.
FAMILY_OBJECTS = {"alps_v1.obj", "alps_v3.obj", "alps_v4.obj", "alps_v6.obj",
                  "alps_v7.obj", "alps_v8.obj", "synold.obj", "elan_v1.obj",
                  "focaltech.obj", "cypress.obj", "sentelic.obj", "lifebook.obj",
                  "byd.obj", "vmmouse.obj",
                  # listed only where something of them is used
                  "rdculapk.obj", "rdcuar32.obj"}
# Budget in bytes of the core's segments by class. The core is one 32-bit image in extended
# memory, so no segment of 64 KB bounds it; the loader takes 512 KB with the stack
# (rdculap.asm, IMAGE_LIMIT). These hold its growth and nothing else (record 0058, section 4).
BUDGET = {"CODE": 81920, "DATA": 8192, "BSS": 36864}
# With less than this left the map fails, so that the budget is looked at before it is used up.
RESERVE = {"CODE": 2048, "DATA": 256, "BSS": 1024}
# Classes outside the budget: the link order markers, the first with the package mark of
# 48 bytes (rdculapm.inc), and the fixed flat
# stack reservation (24576 bytes). Any other class fails the map.
UNBUDGETED = {"FILEEND": 49, "STACK": 0x6000, "ZZEND": 0}
ENTRIES = {"rdchcore_header", "ent_init", "ent_poll", "ent_irq",
           "ent_shutdown", "ent_resume"}
EXCLUDED = re.compile(
    r"^(?:i2c|dwi2c|hidi2c|aml|acpi|gpio|pci|smb|usb|ehci|ohci|uhci|xhci|"
    r"hidmouse|mass|msc|disk|block|blk|ata|trim_ata|ahci|nvme|scsi|uas|mod_|ring_)"
)
SYMBOL = re.compile(r"^\s*[0-9a-f]+(?::[0-9a-f]+)?[*+]?\s+(\S+)", re.I)
MODULE = re.compile(r"^\s*Module:\s+(.+?)\(([^()]*)\)\s*$", re.I)
SEGMENT = re.compile(r"^(\S+)\s+(\S+)\s+(\S+)\s+([0-9a-f]+(?::[0-9a-f]+)?)\s+([0-9a-f]+)\s*$", re.I)


def sizes(data):
    """Sum the segment table's sizes by class; None without a table."""
    totals = {}
    table = False
    for line in data.splitlines():
        if "|" in line:
            table = line.strip(" |+-").strip().lower() == "segments"
            continue
        match = SEGMENT.match(line) if table else None
        if match and match.group(1) != "Segment":
            name = match.group(2).upper()
            totals[name] = totals.get(name, 0) + int(match.group(5), 16)
    return totals or None


def check(data):
    failures = []
    objects = set()
    entries = set()
    for line in data.splitlines():
        if line.lstrip().lower().startswith("module:"):
            match = MODULE.fullmatch(line)
            if not match:
                failures.append("unrecognized map module")
                continue
            filename, member = match.groups()
            name = PureWindowsPath(filename).name.lower()
            if name in OBJECTS:
                objects.add(name)
            elif name in FAMILY_OBJECTS:
                pass
            else:                  # a library member among them: no C runtime (question 15)
                failures.append("unexpected module " + name + "(" + member + ")")
            continue
        match = SYMBOL.match(line)
        if match:
            name = match.group(1).strip("_").lower()
            entries.add(name)
            if EXCLUDED.match(name):
                failures.append("excluded symbol " + match.group(1))
    if objects != OBJECTS:
        failures.append("missing modules: " + ", ".join(sorted(OBJECTS - objects)))
    if not ENTRIES <= entries:
        failures.append("missing entries: " + ", ".join(sorted(ENTRIES - entries)))
    totals = sizes(data)
    if totals is None:
        failures.append("no segment table")
    else:
        for name, limit in sorted(BUDGET.items()):
            if name not in totals:
                failures.append("no %s segments" % name)
            elif totals[name] > limit:
                failures.append("%s %d bytes over the budget of %d" % (name, totals[name], limit))
            elif limit - totals[name] < RESERVE[name]:
                failures.append("%s %d of %d: %d bytes left, under the reserve of %d"
                                % (name, totals[name], limit, limit - totals[name], RESERVE[name]))
        for name, size in sorted(totals.items()):
            if name in BUDGET:
                continue
            if name not in UNBUDGETED:
                failures.append("class %s (%d bytes) has no budget" % (name, size))
            elif size > UNBUDGETED[name]:
                failures.append("class %s %d bytes over its fixed size of %d" % (name, size, UNBUDGETED[name]))
    return failures


def report(data):
    totals = sizes(data) or {}
    return ", ".join("%s %d of %d, %d left" % (name, totals.get(name, 0), limit,
                                               limit - totals.get(name, 0))
                     for name, limit in sorted(BUDGET.items()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map", type=Path)
    args = parser.parse_args()
    try:
        data = args.map.read_text(encoding="ascii")
        failures = check(data)
    except (OSError, UnicodeError) as error:
        data, failures = "", [str(error)]
    for failure in failures:
        print("built-in driver map: " + failure, file=sys.stderr)
    if data and not failures:
        print("built-in driver map sizes: " + report(data))
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
