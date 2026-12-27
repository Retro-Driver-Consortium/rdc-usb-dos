#!/usr/bin/env python3
"""Print the room left in RDCUDOS.SYS's 64 KB segment, from the shell's NASM symbol map.

Three limits, each held by an assembly-time check of src/dos/rdcudos.asm (design record 0002,
sections 4.50 and 4.54): the bytes past INIT's end above the floor, the settings workspace below the save of the CODE template, and INIT's early part, which
follows the workspace in the settings buffer and ends before mbrbuf.

Usage: python shell-room.py rdcudos.map
"""
import re
import sys
from pathlib import Path


def main():
    symbols = {}
    for row in Path(sys.argv[1]).read_text().splitlines():
        cols = row.split()
        if len(cols) >= 2 and re.fullmatch(r"[0-9A-F]+", cols[0]):
            symbols.setdefault(cols[-1], int(cols[0], 16))
    floor = 1024
    if "s14_code_backup" in symbols:
        line = "shell room: %d bytes above the floor of %d (INIT ends at %d)" % (
            65536 - floor - symbols["initbuf"], floor, symbols["initbuf"])
    else:                               # the 0.8 comparison shell has no floor
        line = "shell room: %d bytes to the segment's end (INIT ends at %d)" % (
            65536 - symbols["initbuf"], symbols["initbuf"])
    # what grows the workspace also moves the early part behind it towards mbrbuf
    early = symbols["mbrbuf"] - symbols["early_end"]
    workspace = early
    if "s14_code_backup" in symbols:
        workspace = min(workspace, symbols["s14_code_backup"] - symbols["ini_workspace_end"])
    line += "; settings workspace %d bytes free; early part %d bytes free, shared with the workspace" % (workspace, early)
    print(line)


if __name__ == "__main__":
    main()
