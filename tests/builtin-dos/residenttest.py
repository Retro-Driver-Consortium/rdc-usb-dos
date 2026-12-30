#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""DOS takes the memory from resident_end back after INIT, so nothing that lives on may name
a place above it: a variable there is whatever the next program loaded. Held here, on
RDCULAP.SYS's source with its includes:
- no line of the resident part names a label defined after resident_end (the device's own
  INIT request is the one way in, listed below);
- what INIT hands out - the linear addresses given to the image (the platform's and the I2C
  module's blocks among them) and the handlers it installs - is below resident_end.

Altered copies of the source are looked at first: each has one such fault, and it has to be
found.

  python3 -I -B tests/builtin-dos/residenttest.py [rdculap.asm]"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
HERE = ROOT / "src" / "builtin" / "dos"
# the INIT request itself, from the device's interrupt routine
INIT_ONLY = {("interrupt", "do_init"), ("interrupt", "msg_no386"), ("interrupt", "print")}
# INIT's first question names the end of the file, no more than its address
INIT_ONLY |= {("init_fits", "initbuf")}
# read by the image's init entry and not kept (the option tail)
CONSUMED_AT_INIT = {"optline", "params", "pathbuf", "modpath", "kbi_dead"}      # DOS calls of INIT too
# the serial screen's piece: INIT moves the driver's end behind it where its address is kept
CONSUMED_AT_INIT |= {"srb"}
# the I2C keyboard's, the same (ky_wire)
CONSUMED_AT_INIT |= {"ky_block", "int16"}
LABEL = re.compile(r"^\s*([A-Za-z_]\w*)(?::|\s+(?:db|dw|dd|dq|times)\b)")


def expand(path):
    out = []
    for line in path.read_text(encoding="ascii").splitlines():
        include = re.match(r'\s*%include\s+"([^"]+)"', line)
        if include and (HERE / include[1]).is_file():
            out += expand(HERE / include[1])
        else:
            out.append(line)
    return out


def code(line):
    return re.sub(r"'[^']*'|\"[^\"]*\"", "", line.split(";")[0])


def check(lines):
    end = [i for i, x in enumerate(lines) if x.startswith("resident_end:")][0]
    above = {m[1] for m in map(LABEL.match, lines[:end + 1]) if m}
    below = {m[1] for m in map(LABEL.match, lines[end + 1:]) if m} - above
    bad = []
    current = ""
    for line in lines[:end]:
        label = LABEL.match(line)
        if label:
            current = label[1]
        for name in re.findall(r"(?<![\w.%])([A-Za-z_]\w*)", code(line)):
            if name in below and (current, name) not in INIT_ONLY:
                bad.append("%s, used by the resident part at %s" % (name, current))
    handed = re.compile(r"\b(?:add eax,|mov dx,|mov word \[p_\w+\],)\s+([A-Za-z_]\w*)\s*(?:-\s*\w+)?$"
                        r"|^\s*HOOK_ITEM\s+\w+,\s*\w+,\s*([A-Za-z_]\w*)")
    for line in lines[end + 1:]:
        found = handed.search(code(line).rstrip())
        if found:
            name = found[1] or found[2]
            if name in below and name not in CONSUMED_AT_INIT and not name.startswith("msg_"):
                bad.append("%s, handed out by INIT" % name)
    return sorted(set(bad))


def moved(lines, name):
    """The source with a variable's line after resident_end, as DOS would take it back."""
    at = [i for i, x in enumerate(lines) if re.match(name + r"\s+(?:db|dw|dd)\b", x)]
    end = [i for i, x in enumerate(lines) if x.startswith("resident_end:")]
    if len(at) != 1 or at[0] > end[0]:
        sys.exit("residenttest: no resident line of " + name)
    return lines[:at[0]] + lines[at[0] + 1:end[0] + 1] + [lines[at[0]]] + lines[end[0] + 1:]


def without(lines, first, last):
    """The lines from one label to another after resident_end: a routine there."""
    i, j = lines.index(first), lines.index(last)
    end = [n for n, x in enumerate(lines) if x.startswith("resident_end:")][0]
    return lines[:i] + lines[j:end + 1] + lines[i:j] + lines[end + 1:]


whole = expand(HERE / "rdculap.asm")
for what, copy in (("a counter INT 08h writes", moved(whole, "irq0_n")),
                   ("the core's give-up byte", moved(whole, "kb_give_up")),
                   ("the far entry's state", moved(whole, "ux_state")),
                   ("the far entry itself", without(whole, "lap_entry:", ".shut:  mov al, 2")),
                   ("the timer's producer", without(whole, "ux_tick:", "ux_pass:"))):
    if not check(copy):
        sys.exit("residenttest: an altered copy is not found: " + what)

source = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "rdculap.asm"
found = check(expand(source))
for item in found:
    print("residenttest: discarded after INIT: " + item)
sys.exit(1 if found else 0)
