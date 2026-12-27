"""rdcukit.py - where the host runs and guest runs find the kits they read.

A run takes NASM (--nasm, else the environment variable NASM) and Open Watcom 2
(--watcom, else the environment variable WATCOM). When the variable is not set
they look in this repository's tools folder, as scripts/build.ps1 does:
tools/nasm/nasm.exe (or nasm) and tools/watcom. A variable that is set wins, an empty one as it is.
scripts/check-kits.py holds every script to this.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import os

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))


def nasm():
    """NASM: the variable NASM, else the one in tools/nasm, else nasm on PATH"""
    v = os.environ.get("NASM")
    if v is not None:
        return v
    for n in ("nasm.exe", "nasm"):
        p = os.path.join(REPO, "tools", "nasm", n)
        if os.path.isfile(p):
            return p
    return "nasm"


def watcom(repo=REPO):
    """Open Watcom 2's tree: the variable WATCOM, else repo's tools/watcom, else empty"""
    v = os.environ.get("WATCOM")
    if v is not None:
        return v
    p = os.path.join(repo, "tools", "watcom")
    if os.path.isdir(p):
        return p
    return ""
