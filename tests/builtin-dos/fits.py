#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""fits.py - the host test of RDCULAP.SYS's reading of RDCULAP.INI (read_fits in
src/builtin/dos/rdculap.asm; design record 0062, section 5).

    python fits.py --nasm NASM --work DIR

The interpreter, DOS and the cut of the source are package.py's. Then the altered copies, each
of which must fail."""

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import package  # noqa: E402
from package import NoClose, Unreadable  # noqa: E402

INI, NEW = b"C:\\USB\\RDCULAP.INI", b"C:\\USB\\RDCULAP.NEW"
HEAD = b"; Touch screens calibrated by RDCULAPC.EXE\r\n[RDCULAP]\r\n"


def name(n):
    return bytes([1, n]) + bytes(range(n, n + 10))


def record(n):
    return bytes((n * 7 + i * 5) & 0xFF for i in range(64))


def line(n, upper=False, end=b"\r\n"):
    text = (name(n).hex() + "," + record(n).hex())
    return b"Fit=" + (text.upper() if upper else text).encode() + end


class Fits(package.Case):
    def __init__(self, image, files, **more):
        super().__init__(image, files, entry="read_fits", **more)
        at = package.BASE * 16 + self.at["peer_block"]
        block = bytes(self.c.mem[at:at + 2334])
        self.names_ = [block[26 + i * 12:38 + i * 12] for i in range(4)]
        self.records = [block[528 + i * 64:592 + i * 64] for i in range(4)]
        assert block[154:234].rstrip(b"\0") == b"C:\\USB\\RDCULAP.BIN", "the folder is not told"
        assert not any(block[:26]) and not any(block[74:154]) and not any(block[234:528]) and \
            not any(block[784:]), \
            "something else of the block is written"
        assert not self.said, "said: %r" % self.said

    def holds(self, *want):
        for i in range(4):
            n = want[i] if i < len(want) else None
            assert self.names_[i] == (name(n) if n else bytes(12)), "name %d" % i
            assert self.records[i] == (record(n) if n else bytes(64)), "record %d" % i


def right(image):
    """One, four and five fits; small and large letters; the last line without its end."""
    Fits(image, {INI: HEAD + line(3)}).holds(3)
    Fits(image, {INI: HEAD + line(3, True) + b"\r\n" + line(9)}).holds(3, 9)
    Fits(image, {INI: line(3) + line(4) + line(5) + line(6) + line(7)}).holds(3, 4, 5, 6)
    Fits(image, {INI: HEAD + line(3) + line(200, end=b"")}).holds(3, 200)
    Fits(image, {INI: line(3, end=b"\n") + line(5, end=b"\n")}).holds(3, 5)


def none(image):
    """No file, an empty one, one that cannot be read."""
    for files in ({}, {INI: b""}, {INI: HEAD}, {INI: None}, {INI: Unreadable(line(3))}):
        Fits(image, files).holds()


def wrong(image):
    """Lines that are not whole or hold another character: the others count."""
    good = line(3)
    for bad in (good[:-3] + b"\r\n", good[:-2] + b"0\r\n", good.replace(b",", b";"),
                good[:5] + b"g" + good[6:], good[:30] + b"@" + good[31:], good[:30] + b"/" + good[31:],
                good[:30] + b":" + good[31:], good[:30] + b"`" + good[31:], b" " + good, b"Fit=\r\n",
                b"Fix" + good[3:], good[:-2] + b"\tand more\r\n", b"Fit=" * 60 + b"\r\n"):
        Fits(image, {INI: bad + line(8)}).holds(8)
        Fits(image, {INI: bad}).holds()


def long_file(image):
    """2,048 bytes are read, whatever follows; a line they cut is left out."""
    fill = b"; " + b"x" * 1500 + b"\r\n"
    Fits(image, {INI: fill + line(3) + line(4) + line(5) + line(6)}).holds(3, 4, 5)
    Fits(image, {INI: b"x" * 5000 + b"\r\n" + line(3)}).holds()


def cut_short(image):
    """RDCULAP.NEW counts where the other file is not there, and only then."""
    Fits(image, {NEW: line(3)}).holds(3)
    Fits(image, {INI: line(4), NEW: line(3)}).holds(4)
    Fits(image, {INI: None, NEW: line(3)}).holds()


def not_closed(image):
    """A file that DOS cannot close still gives its fits."""
    Fits(image, {INI: NoClose(line(3))}).holds(3)


CASES = (right, none, wrong, long_file, cut_short, not_closed)
ALTERED = (
    ("five fits", "        cmp bx, RDCH_PEER_CALIB_COUNT\n        je .close\n", "", right),
    ("a longer line is taken", "        cmp al, 10\n        jne .bad\n.take:", ".take:", wrong),
    ("any character is a digit", "        cmp al, 6\n        jae .no\n", "", wrong),
    ("the comma is not looked for", "        cmp al, ','\n        jne .bad\n        mov cx, RDCH", "        mov cx, RDCH", wrong),
    ("the unfinished file is not read", "        mov si, fitnew\n        call open_beside\n        jc .r\n", "        jmp .r\n", cut_short),
    ("the file stays open", ".close: call close_core\n", ".close:\n", right),
    ("the records lie at the names", "        add di, peer_block + RDCH_PEER_CALIB_OFF\n", "        add di, FIT_NAMES\n", right),
)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True, type=Path)
    args = ap.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    return package.run("fits", args, CASES, ALTERED)


if __name__ == "__main__":
    sys.exit(main())
