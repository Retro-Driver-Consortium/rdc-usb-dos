#!/usr/bin/env python3
"""neoldwin.py - an NE program made loadable by Windows 1.0x and 2.x in real mode (design
record 0043, section 3.2).

Open Watcom 2's linker (`system windows`) writes an NE program for Windows 3.x: the expected
Windows version 3.0, the target system byte 2 (Windows), the program-type bits of Windows
3.x in the flags, and the segments at the alignment it chose (a shift of 1 here). The
programs Windows 1.04 and 2.03 bring with them (their NOTEPAD.EXE, CLOCK.EXE and others,
read from their Setup disks and design record 0043, section 2.1) are written by Microsoft's
linkers 4.0 to 5.1 with the target byte 0, the second flags byte 0, no fast-load area, no
program-type bits, the segments and resources at 16-byte alignment (a shift of 4), and the
expected version 0 (1.0x's own) or 0201h (2.03's). This script gives a program built for
Windows 3.x the same fields, and keeps everything else:

  * every segment's data, with its relocation records, and every resource moved to 16-byte
    alignment, the alignment shift made 4 and each offset written again;
  * every segment fixed (moveable and discardable cleared, the rest kept): in real mode a
    far call into a moveable code segment of the program is only safe through the entry
    table's thunks, which the linker writes for exported entries alone;
  * the target byte, the second flags byte, the fast-load area and the CRC 0, the
    program-type bits (0300h) cleared, and the expected Windows version set.

    python scripts/neoldwin.py FILE --expver 0x0201      rewrite FILE in place
    python scripts/neoldwin.py --show FILE ...            print the fields read
    python scripts/neoldwin.py --show FILE --expver 0x0201   also check the rewritten fields
    python scripts/neoldwin.py --self-test

Written new in rdc-usb-dos, from the NE format as Microsoft documents it (the header's
fields at their offsets, the segment table, the resource table); WINUSB's nefix.py, which
does the like for a driver, was read for the fields Windows 1 and 2 look at and not copied.
Python 3, the standard library only.
"""

import argparse
import os
from pathlib import Path
import shutil
import struct
import sys
import tempfile

NEW_SHIFT = 4
SEG_MOVEABLE = 0x0010
SEG_DISCARD = 0x1000
SEG_RELOCS = 0x0100
APPTYPE = 0x0300


class NeError(Exception):
    pass


def _u16(d, o):
    return struct.unpack_from("<H", d, o)[0]


def _u32(d, o):
    return struct.unpack_from("<I", d, o)[0]


def header(d):
    """the NE header's offset, or NeError"""
    if len(d) < 0x40 or d[:2] != b"MZ":
        raise NeError("not an MZ file")
    ne = _u32(d, 0x3C)
    if ne + 0x40 > len(d) or d[ne:ne + 2] != b"NE":
        raise NeError("no NE header")
    return ne


def fields(d):
    """the fields this script sets, and the shift, as read"""
    ne = header(d)
    return {
        "flags": _u16(d, ne + 0x0C), "target": d[ne + 0x36], "flags2": d[ne + 0x37],
        "fastload": (_u16(d, ne + 0x38), _u16(d, ne + 0x3A)), "expver": _u16(d, ne + 0x3E),
        "shift": _u16(d, ne + 0x32), "crc": _u32(d, ne + 0x08),
        "segflags": [_u16(d, ne + _u16(d, ne + 0x22) + i * 8 + 4) for i in range(_u16(d, ne + 0x1C))],
    }


def rewrite(d, expver):
    """the program d (bytes) with the fields of Windows 1.0x and 2.x; NeError where its layout
    is not one this script can move"""
    ne, segtab, restab, segs, res, first = payloads(d)
    out = bytearray(d[:first])

    def pad():
        while len(out) % (1 << NEW_SHIFT):
            out.append(0)

    for i, (off, fl, data) in enumerate(segs):
        e = ne + segtab + i * 8
        struct.pack_into("<H", out, e + 4, fl & ~(SEG_MOVEABLE | SEG_DISCARD))
        if not off:
            continue
        pad()
        if len(out) >> NEW_SHIFT > 0xFFFF:
            raise NeError("segment offset does not fit at shift %d" % NEW_SHIFT)
        struct.pack_into("<H", out, e, len(out) >> NEW_SHIFT)
        out += data
    if res:
        struct.pack_into("<H", out, ne + restab, NEW_SHIFT)
        for entry, _, data in res:
            pad()
            units = (len(data) + (1 << NEW_SHIFT) - 1) >> NEW_SHIFT
            off = len(out) >> NEW_SHIFT
            if off > 0xFFFF or units > 0xFFFF:
                raise NeError("resource offset or size does not fit at shift %d" % NEW_SHIFT)
            struct.pack_into("<HH", out, entry, off, units)
            out += data.ljust(units << NEW_SHIFT, b"\0")
    struct.pack_into("<H", out, ne + 0x32, NEW_SHIFT)
    out[ne + 0x36] = 0
    out[ne + 0x37] = 0
    struct.pack_into("<HH", out, ne + 0x38, 0, 0)
    struct.pack_into("<H", out, ne + 0x3E, expver)
    struct.pack_into("<H", out, ne + 0x0C, _u16(out, ne + 0x0C) & ~APPTYPE)
    struct.pack_into("<I", out, ne + 0x08, 0)
    return bytes(out)


def payloads(d):
    """Read each segment with its relocations, and each resource, without dropping padding."""
    ne = header(d)
    nseg, segtab = _u16(d, ne + 0x1C), _u16(d, ne + 0x22)
    restab, resnam = _u16(d, ne + 0x24), _u16(d, ne + 0x26)
    shift = _u16(d, ne + 0x32)
    if shift > 15:
        raise NeError("alignment shift %d" % shift)
    if segtab < 0x40 or ne + segtab + nseg * 8 > len(d):
        raise NeError("invalid segment table")
    segs = []
    for i in range(nseg):
        off, ln, fl, _ = struct.unpack_from("<HHHH", d, ne + segtab + i * 8)
        data = b""
        if off:
            p = off << shift
            size = ln or 0x10000
            if p + size > len(d):
                raise NeError("segment %d past the file's end" % (i + 1))
            data = d[p:p + size]
            if fl & SEG_RELOCS:
                start = p + size
                if start + 2 > len(d):
                    raise NeError("missing relocation count")
                end = start + 2 + _u16(d, start) * 8
                if end > len(d):
                    raise NeError("truncated relocations")
                data += d[start:end]
        segs.append((off, fl, data))
    res = []                             # (NAMEINFO in d, data offset, data)
    if restab and restab != resnam:
        p, limit = ne + restab, ne + resnam
        if p < ne + 0x40 or p + 4 > limit or limit > len(d):
            raise NeError("invalid resource table")
        rshift = _u16(d, p)
        if rshift > 15:
            raise NeError("resource alignment shift %d" % rshift)
        p += 2
        while p + 2 <= limit and _u16(d, p):
            if p + 8 > limit:
                raise NeError("truncated resource type")
            cnt = _u16(d, p + 2)
            p += 8
            if p + cnt * 12 > limit:
                raise NeError("truncated resource entries")
            for _ in range(cnt):
                off, size = struct.unpack_from("<HH", d, p)
                start, end = off << rshift, (off + size) << rshift
                if start < limit or end > len(d):
                    raise NeError("resource outside the payload")
                res.append((p, start, d[start:end]))
                p += 12
        if p + 2 > limit:
            raise NeError("missing resource table terminator")
    starts = [off << shift for off, _, _ in segs if off] + [start for _, start, _ in res]
    first = min(starts + [len(d)])
    if first < ne + max(segtab + nseg * 8, resnam):
        raise NeError("payload overlaps the header")
    nonres, nonreslen = _u32(d, ne + 0x2C), _u16(d, ne + 0x20)
    if nonreslen and nonres + nonreslen > first:
        raise NeError("the non-resident names lie past the first segment")
    return ne, segtab, restab, segs, res, first


def check_fields(f, expver):
    """the fields that still need to be rewritten"""
    bad = []
    if f["shift"] != NEW_SHIFT:
        bad.append("shift %d" % f["shift"])
    if f["target"] or f["flags2"] or any(f["fastload"]) or f["crc"]:
        bad.append("target, second flags, fast-load area or CRC not 0")
    if f["expver"] != expver:
        bad.append("expected version %04X" % f["expver"])
    if f["flags"] & APPTYPE:
        bad.append("program-type bits left")
    if any(s & (SEG_MOVEABLE | SEG_DISCARD) for s in f["segflags"]):
        bad.append("a moveable or discardable segment")
    return bad


def check(before, after, expver):
    """the problems of a rewrite, as a list of words (empty where it is right)"""
    bad = check_fields(fields(after), expver)
    ne, _, _, old_segs, old_res, _ = payloads(before)
    _, _, _, new_segs, new_res, _ = payloads(after)
    if before[:ne] != after[:ne]:
        bad.append("the DOS stub changed")
    if [data for _, _, data in old_segs] != [data for _, _, data in new_segs]:
        bad.append("a segment's bytes changed")
    if len(old_res) != len(new_res) or any(
        data.ljust((len(data) + 15) & ~15, b"\0") != new
        for (_, _, data), (_, _, new) in zip(old_res, new_res)
    ):
        bad.append("a resource's bytes changed")
    return bad


def _sample(shift, with_res, zero_restab=False):
    """a small NE program, as the self-test's input: two segments (the second with one
    relocation), and either a resource or one of the two absent-table encodings"""
    assert not (with_res and zero_restab)
    ne = 0x40
    hdr = bytearray(0x40)
    hdr[0:2] = b"NE"
    segtab = 0x40
    nseg = 2
    restab = segtab + nseg * 8
    res = b""
    if with_res:
        res = struct.pack("<H", shift) + struct.pack("<HH", 0x8005, 1) + b"\0" * 4 + \
            struct.pack("<HHHHHH", 0, 1, 0x1030, 0x8003, 0, 0) + struct.pack("<H", 0)
    resnam = restab + len(res)
    names = b"\x04TEST\x00\x00\x00"
    hdr[0x1C:0x1E] = struct.pack("<H", nseg)
    hdr[0x22:0x24] = struct.pack("<H", segtab)
    hdr[0x24:0x26] = struct.pack("<H", 0 if zero_restab else restab)
    hdr[0x26:0x28] = struct.pack("<H", resnam)
    hdr[0x32:0x34] = struct.pack("<H", shift)
    hdr[0x36] = 2
    hdr[0x37] = 8
    hdr[0x3E:0x40] = struct.pack("<H", 0x0300)
    hdr[0x0C:0x0E] = struct.pack("<H", 0x0302)
    body = bytearray(b"MZ" + b"\0" * 0x3A + struct.pack("<I", ne)) + hdr + b"\0" * (nseg * 8) + res + names
    body = bytearray(body)
    seg1 = bytes(range(1, 0x33))
    seg2 = bytes(range(0x40, 0x51))
    rel = struct.pack("<H", 1) + bytes(range(0xA0, 0xA8))
    resdata = b"RESOURCE-DATA!"
    while len(body) % (1 << shift):
        body.append(0)
    o1 = len(body) >> shift
    body += seg1
    while len(body) % (1 << shift):
        body.append(0)
    o2 = len(body) >> shift
    body += seg2 + rel
    struct.pack_into("<HHHH", body, ne + segtab, o1, len(seg1), 0x0C50, len(seg1))
    struct.pack_into("<HHHH", body, ne + segtab + 8, o2, len(seg2), 0x1D51, 0x40)
    if with_res:
        while len(body) % (1 << shift):
            body.append(0)
        ro = len(body) >> shift
        body += resdata
        units = (len(resdata) + (1 << shift) - 1) >> shift
        body += b"\0" * ((units << shift) - len(resdata))
        struct.pack_into("<HH", body, ne + restab + 2 + 8, ro, units)
    return bytes(body)


def self_test():
    n = fails = 0

    def ok(cond, what):
        nonlocal n, fails
        n += 1
        if not cond:
            fails += 1
            print("FAIL: " + what)

    for shift in (1, 4, 9):
        for with_res, zero_restab in ((True, False), (False, False), (False, True)):
            src = _sample(shift, with_res, zero_restab)
            for ver in (0x0000, 0x0201):
                out = rewrite(src, ver)
                case = "shift %d res %s zero restab %s ver %04X" % (shift, with_res, zero_restab, ver)
                bad = check(src, out, ver)
                ok(not bad, "%s: %s" % (case, bad))
                ok(rewrite(out, ver) == out, case + ": a second rewrite changes nothing")
                if zero_restab:
                    ok(_u16(out, header(out) + 0x24) == 0, case + ": a zero table offset is preserved")
            # the check catches what a wrong rewrite would leave
            out = bytearray(rewrite(src, 0x0201))
            ne = header(out)
            ok(not check_fields(fields(out), 0x0201), "the show gate accepts a rewrite")
            seg = ne + _u16(out, ne + 0x22) + 8 + 4
            for offset, fmt, value in (
                (ne + 0x36, "<B", 2), (ne + 0x37, "<B", 8), (ne + 0x38, "<H", 1),
                (ne + 0x3A, "<H", 1), (ne + 0x08, "<I", 1), (ne + 0x3E, "<H", 0x0300),
                (ne + 0x32, "<H", 1), (ne + 0x0C, "<H", _u16(out, ne + 0x0C) | APPTYPE),
                (seg, "<H", _u16(out, seg) | SEG_MOVEABLE),
                (seg, "<H", _u16(out, seg) | SEG_DISCARD),
            ):
                bad = bytearray(out)
                struct.pack_into(fmt, bad, offset, value)
                ok(check_fields(fields(bad), 0x0201),
                   "the show gate catches %#x at offset %#x" % (value, offset))
            bad = bytearray(out)
            p = _u16(bad, ne + _u16(bad, ne + 0x22)) << NEW_SHIFT
            bad[p] ^= 0xFF
            ok(check(src, bytes(bad), 0x0201), "a changed byte of a segment is caught")
    for junk in (b"", b"MZ" + b"\0" * 0x40, b"XX" + b"\0" * 0x80,
                 _sample(1, False)[:-1], _sample(1, True)[:-1]):
        try:
            rewrite(junk, 0)
            ok(False, "an invalid or truncated NE program was accepted")
        except NeError:
            ok(True, "")
    print("neoldwin self-test: %d checks, %d failed" % (n, fails))
    return 1 if fails else 0


def replace_file(path, data):
    """Finish writing before replacing the original NE."""
    temp = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as fp:
            temp = Path(fp.name)
            fp.write(data)
        if os.name != "nt":
            shutil.copymode(path, temp)
        temp.replace(path)
        temp = None
    finally:
        if temp is not None:
            temp.unlink()


def main(argv):
    ap = argparse.ArgumentParser(description="An NE program made loadable by Windows 1.0x and 2.x (record 0043).")
    ap.add_argument("files", nargs="*")
    ap.add_argument("--expver", type=lambda s: int(s, 0))
    ap.add_argument("--show", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    if a.self_test:
        return self_test()
    if a.show:
        if not a.files:
            ap.error("--show needs at least one FILE")
        for f in a.files:
            try:
                info = fields(Path(f).read_bytes())
            except (NeError, OSError, struct.error) as e:
                print("neoldwin: %s: %s" % (f, e))
                return 1
            bad = check_fields(info, a.expver) if a.expver is not None else []
            expver = info.pop("expver")
            shift = info.pop("shift")
            moveable = sum(bool(fl & SEG_MOVEABLE) for fl in info["segflags"])
            print("%s: expver=%04Xh shift=%d moveable=%d" % (f, expver, shift, moveable), info)
            if bad:
                print("neoldwin: %s: %s" % (f, "; ".join(bad)))
                return 1
        return 0
    if a.expver is None or len(a.files) != 1:
        ap.error("one FILE and --expver")
    path = Path(a.files[0])
    try:
        path = path.resolve(strict=True)
        src = path.read_bytes()
        out = rewrite(src, a.expver)
        bad = check(src, out, a.expver)
        if bad:
            raise NeError("; ".join(bad))
        replace_file(path, out)
    except (NeError, OSError, struct.error) as e:
        print("neoldwin: %s: %s" % (a.files[0], e))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
