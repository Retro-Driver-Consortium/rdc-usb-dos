#!/usr/bin/env python3
"""initroom.py - the init buffer of RDCUDOS.SYS stays inside the driver's 64K segment.

DOS's read of the core and the XMS moves of INIT use a buffer of 4000h bytes at initbuf, past the
image. Where initbuf lies above C000h that buffer wraps past offset FFFFh onto the first bytes of
the segment (the device header and xmsentry), and the driver died at loading once the image grew
by 400 bytes (the trace image). init_room (src/dos/rdcudos.asm) now takes the 4K buffer inside
the image (mbrbuf, ichunk 1000h) when fewer than 4000h bytes are left. The default shell now
takes the 4K path. This check assembles the default shell and adds padding for a second
build if the default image is too small. It reads the buffer positions and checks the guard,
including the 16K case, against the arithmetic of the assembled instructions
(mov ax, initbuf; neg ax; cmp ax, 4000h; jae).

Usage: python initroom.py --nasm NASM --src src/dos --include src/include --obj obj/dos --contract 0x28 --settings-count 8
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

LIMIT = 0x4000


def workspace(a, work):
    """both of its limits, each exercised; the 0.8 shell has no save, so mbrbuf alone holds it.
    The workspace's code ends below the save of the INIT code, and INIT's early part behind it
    ends before mbrbuf (record 0002, section 4.54): with the smaller room left filled the
    shell assembles, and with one byte more the assembler refuses it. No least room is asked:
    the figure is printed, and the refusal is what guards the save"""
    mapfile = Path(work, "ws.map")

    def assemble(wspad, extra=()):
        cmd = [a.nasm, "-f", "bin", "-I%s/" % a.src, "-I%s/" % a.include, "-I%s/" % a.obj,
               "-DRDCU_CONTRACT=%s" % a.contract, f"-DRDHO_CORE_SETTING_COUNT={a.settings_count}",
               "-DRDCU_API_V09=" + a.api_version, "-DRDCU_TEST_WSPAD=%d" % wspad, *extra,
               "-o", str(Path(work, "ws.sys")), str(Path(a.src, "rdcudos.asm"))]
        return subprocess.run(cmd, capture_output=True, text=True)

    r = assemble(0, ("--before", "[map symbols %s]" % mapfile.as_posix()))
    assert r.returncode == 0, r.stderr
    sym = {}
    for row in mapfile.read_text().splitlines():
        cols = row.split()
        if len(cols) == 3 and cols[2] in ("ini_workspace_end", "s14_code_backup", "early_end", "mbrbuf"):
            sym[cols[2]] = int(cols[0], 16)
    limits = [sym["mbrbuf"] - sym["early_end"]]
    if "s14_code_backup" in sym:
        limits.append(sym["s14_code_backup"] - sym["ini_workspace_end"])
    room = min(limits)
    assert room >= 0 and assemble(room).returncode == 0, "the workspace's room is not %d bytes" % room
    r = assemble(room + 1)
    assert r.returncode != 0 and "TIMES value -1 is negative" in r.stderr, "one byte past the workspace assembled"
    if "s14_code_backup" in sym:
        save_guard(a, work, sym["s14_code_backup"] - sym["ini_workspace_end"])
    return room


def save_guard(a, work, below):
    """the save's own limit, which the early part's end hides: in a copy with the early part laid
    before the settings buffer, the workspace takes the room below the save and no byte more, and
    a copy without the guard takes that byte"""
    text = Path(a.src, "rdcudos.asm").read_text(encoding="latin-1")
    early = text[text.index("early_begin:\n"):text.index("early_end:\n")]
    mark = "SETT_MBR_SHARE  equ"
    assert text.count(early) == 1 and text.count(mark) == 1
    moved = text.replace(early, "").replace(mark, early + mark)
    guard = "times -((mbrbuf - ini_workspace_end < S14_CODE_BYTES) & 1) db 0"
    assert moved.count(guard) == 1, "the save's guard is gone"
    # The move puts the early part's bytes before INIT's end, which in this copy alone may then
    # pass the segment: that limit is the real image's, held by its own assembly.
    limit = "times -((initbuf - $$ >= 10000h) & 1) db 0"
    assert moved.count(limit) == 1, "the segment's limit is gone"
    moved = moved.replace(limit, "")

    def assembles(source, wspad):
        copy = Path(work, "guard")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(a.src, copy)
        Path(copy, "rdcudos.asm").write_text(source, encoding="latin-1")
        cmd = [a.nasm, "-f", "bin", "-I%s/" % copy, "-I%s/" % a.include, "-I%s/" % a.obj,
               "-DRDCU_CONTRACT=%s" % a.contract, f"-DRDHO_CORE_SETTING_COUNT={a.settings_count}",
               "-DRDCU_API_V09=" + a.api_version, "-DRDCU_TEST_WSPAD=%d" % wspad, "-DRDCU_TEST_PAD=0",
               "-o", str(Path(work, "guard.sys")), str(Path(copy, "rdcudos.asm"))]
        return subprocess.run(cmd, capture_output=True, text=True).returncode == 0

    assert assembles(moved, below), "the workspace's room below the save is not %d bytes" % below
    assert not assembles(moved, below + 1), "one byte into the save assembled"
    assert assembles(moved.replace(guard, ""), below + 1), "the save's guard is not what refused it"


def build(a, pad, work):
    listing = Path(work, "pad%d.lst" % pad)
    cmd = [a.nasm, "-f", "bin", "-I%s/" % a.src, "-I%s/" % a.include, "-I%s/" % a.obj,
           "-DRDCU_CONTRACT=%s" % a.contract, f"-DRDHO_CORE_SETTING_COUNT={a.settings_count}",
           "-DRDCU_API_V09=" + a.api_version, "-l", str(listing), "-o", str(Path(work, "out.sys")),
           str(Path(a.src, "rdcudos.asm"))]
    if a.test_ho19 or a.test_ho20 or a.test_ho21:
        cmd.append("-DRDCU_TEST_HO19")
    if a.test_ho20:
        cmd.extend(("-DRDCU_TEST_HO20", "-DRDCU_WIN_TRACE"))
    if a.test_ho21:
        cmd.append("-DRDCU_TEST_HO21")
    if pad:
        cmd.append("-DRDCU_TEST_PAD=%d" % pad)
    subprocess.run(cmd, check=True, capture_output=True)
    text = listing.read_text(errors="replace")
    # the image ends at initbuf (nothing is assembled after it); mbrbuf's line carries its address
    m = re.search(r"^\s*\d+ ([0-9A-F]{8}) [^\n]*?\bmbrbuf:", text, re.M)
    if not m:
        # the label may stand alone: its line then has no address, and the first line after it that has one gives it
        m = re.search(r"^\s*\d+\s+mbrbuf:[^\n]*\n(?:[^\n]*\n)*?\s*\d+ ([0-9A-F]{8}) ", text, re.M)
    assert m, "mbrbuf not in the listing"
    symbols = dict(mbrbuf=int(m.group(1), 16), initbuf=Path(work, "out.sys").stat().st_size)
    assert symbols["initbuf"] == symbols["mbrbuf"] + 8 * 512, "something is assembled after mbrbuf"
    return text, symbols


def guard(initbuf):
    """init_room's first test as the instructions do it: the bytes left in the segment."""
    return ((-initbuf) & 0xFFFF) >= LIMIT


def main():
    ap = argparse.ArgumentParser()
    for name in ("nasm", "src", "include", "obj", "contract", "settings-count"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--api-version", choices=("0", "1"), default="1")
    ap.add_argument("--test-ho19", action="store_true")
    ap.add_argument("--test-ho20", action="store_true")
    ap.add_argument("--test-ho21", action="store_true")
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as work:
        print("initroom: the settings workspace has %d bytes left, one more byte refused" % workspace(a, work))
        text, built = build(a, 0, work)
        # the guard is in the assembled init_room, in this order
        m = re.search(r"init_room:.*?mov ax, initbuf.*?neg ax.*?cmp ax, 4000h.*?jae \.seg.*?"
                      r"mov word \[ibuf\], mbrbuf.*?mov word \[ichunk\], 1000h", text, re.S)
        assert m, "init_room lost its segment-end guard"
        assert built["mbrbuf"] + 8 * 512 <= 0x10000, "the 4K fallback buffer leaves the segment"
        if a.api_version == "1":
            assert 65536 - built["initbuf"] >= 1024, "default shell lost its INIT room"
        pad = 0xC100 - built["initbuf"] + 0x10
        if pad > 0:
            _, padded = build(a, pad, work)
        else:
            padded = built  # the default image already uses the 4K buffer
        assert padded["initbuf"] > 0xC000 and not guard(padded["initbuf"]), "the padded image still fits"
        assert padded["mbrbuf"] + 4096 <= 0x10000, "the fallback buffer of the padded image leaves the segment"
        assert guard(0xC000) and not guard(0xC001) and guard(0xBF60)
        print("initroom: initbuf %04X as built (room %04X), 4K buffer checked at initbuf %04X"
              % (built["initbuf"], (-built["initbuf"]) & 0xFFFF, padded["initbuf"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
