#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""package.py - the host test of RDCULAP.SYS's check of its own files (check_files in
src/builtin/dos/rdculap.asm): RDCULAP.BIN, and RDCULAPI.MOD where it lies beside it, have to
carry the package mark of the build the loader is of (rdculapm.inc).

    python package.py --nasm NASM --work DIR

The routines are cut from the source and run on tests/boot/rm386.py's interpreter; DOS's file
calls are answered here, over files the case gives. A port, another interrupt or a write to
the vectors ends the case as a failure, and so does a handle left open. Then the altered
copies, each of which must fail. Test code, not a driver of this project; written new in
rdc-usb-dos."""

import argparse
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "boot"))
import rm386  # noqa: E402

SRC = HERE.parents[1] / "src" / "builtin" / "dos"
BASE, STACK = 0x1000, 0x3000
IDS = bytes(range(1, 33))
MARK = b"RDCULAP PACKAGE\0"
NAMES = ("check_files", "pathbuf", "quiet", "read_fits", "peer_block")


def cut(text, first, last):
    a = text.index(first)
    return text[a:text.index(last, a)]


def source(edit=None):
    text = (SRC / "rdculap.asm").read_text(encoding="ascii")
    if edit:
        old, new = edit
        assert text.count(old) == 1, old
        text = text.replace(old, new)
    body = cut(text, "check_files:\n", "\nload_core:")
    names = cut(text, "msg_no386       db", '%include "rdculapm.inc"')
    mark = (SRC / "rdculapm.inc").read_text(encoding="ascii").replace('%include "rdcupkg.inc"', "")
    return "\n".join([
        "        cpu 386", "        bits 16", "        org 0",
        '%include "' + str(SRC / "rdculapp.inc").replace("\\", "/") + '"',
        "%define COREFILE 'RDCULAP.BIN'", "%define MODFILE 'RDCULAPI.MOD'",
        "%define RDCU_PACKAGE_BYTES " + ", ".join(map(str, IDS)),
        "        dw " + ", ".join(NAMES), body, cut(text, "close_core:\n", "\n\n"),
        cut(text, "printz: ", "\n\n"), cut(text, "print:  ", "\n\n"),
        "file_room: ret", "core_file_call: int 21h", "        ret",
        # the path of the program's tail, as psp_path has it
        "psp_path: cmp byte [other], 0", "        je .none", "        push si", "        push di",
        "        push ax", "        mov si, other", "        mov di, pathbuf", ".c: lodsb",
        "        stosb", "        test al, al", "        jnz .c", "        pop ax", "        pop di",
        "        pop si", "        clc", "        ret", ".none: stc", "        ret",
        "fhandle dw 0FFFFh", "ibuf dw buffer", names, mark,
        "pathbuf times 96 db 0", "other times 96 db 0", "buffer times 2048 db 0",
        "peer_block times RDCH_PEER_BLOCK_SIZE db 0", "image_end:", ""])


class Unreadable(bytes):
    pass


class Short(bytes):
    """No more than ten bytes of it are read."""


class NoClose(bytes):
    pass


def package(ids=IDS, after=1, size=2000):
    return bytes(max(0, size - after - 48)) + MARK + ids + bytes(after)


OTHER = package(bytes(32))


class Case:
    """One INIT: the files DOS has, the path of the line, and what came of it."""
    def __init__(self, image, files, path=b"C:\\USB\\RDCULAP.BIN", tail=None,
                 quiet=False, entry="check_files"):
        at = [image[2 * i] | image[2 * i + 1] << 8 for i in range(len(NAMES))]
        self.at = dict(zip(NAMES, at))
        c = self.c = rm386.CPU()
        c.limit = 400000
        c.mem[BASE * 16:BASE * 16 + len(image)] = image
        self.text(self.at["pathbuf"], path)
        if tail:
            self.text(self.at["pathbuf"] + 96, tail)
        c.mem[BASE * 16 + self.at["quiet"]] = quiet
        self.files, self.open, self.names, self.said = files, {}, [], ""
        c.ints[0x21] = self.dos
        c.stops[(BASE, 0xFFFE)] = "return"
        c.s = [BASE, BASE, STACK, BASE, 0, 0]
        c.put(rm386.SP, 16, 0x0800)
        c.push(0xFFFE, 16)
        c.ip = self.at[entry]
        low = bytes(c.mem[:0x500])
        try:
            c.run()
        except rm386.Stop as e:
            assert str(e) == "return", "stopped: %s" % e
        self.refused = bool(c.cf)
        assert not self.open, "a handle is left open"
        assert bytes(c.mem[:0x500]) == low, "the vectors or the BIOS's data are written"
        assert c.get(rm386.SP, 16) == 0x0800 and c.s[0] == BASE, "the stack or ES is not given back"

    def text(self, at, v):
        self.c.mem[BASE * 16 + at:BASE * 16 + at + len(v) + 1] = v + b"\0"

    def string(self, at, end):
        a = BASE * 16 + at
        return bytes(self.c.mem[a:self.c.mem.index(end, a)])

    def dos(self, c):
        ax, dx = c.get(rm386.AX, 16), c.get(rm386.DX, 16)
        ah = ax >> 8
        c.cf = 0
        if ah == 0x3D:
            assert ax & 0xFF == 0x80, "opened for writing"
            name = self.string(dx, 0)
            self.names.append(name)
            if name not in self.files:
                c.cf = 1
                c.put(rm386.AX, 16, 2)
            elif self.files[name] is None:
                c.cf = 1
                c.put(rm386.AX, 16, 5)
            else:
                handle = 5 + len(self.names)
                self.open[handle] = self.files[name]
                c.put(rm386.AX, 16, handle)
        elif ax == 0x4202:
            handle = c.get(rm386.BX, 16)
            back = 0x100000000 - (c.get(rm386.CX, 16) << 16 | dx)
            data = self.open[handle]
            if back > len(data):        # MS-DOS or FreeDOS refuses it here or at the read
                c.cf = 1
                c.put(rm386.AX, 16, 25)
            else:
                self.open[handle] = type(data)(data[-back:])
        elif ah == 0x3F:
            data = self.open[c.get(rm386.BX, 16)]
            if isinstance(data, Unreadable):
                c.cf = 1
                c.put(rm386.AX, 16, 30)
                return
            data = data[:10 if isinstance(data, Short) else c.get(rm386.CX, 16)]
            c.mem[BASE * 16 + dx:BASE * 16 + dx + len(data)] = data
            c.put(rm386.AX, 16, len(data))
        elif ah == 0x3E:
            if isinstance(self.open.pop(c.get(rm386.BX, 16)), NoClose):
                c.cf = 1
                c.put(rm386.AX, 16, 6)
        elif ah == 0x09:
            self.said += self.string(dx, 0x24).decode("ascii")
        elif ah == 0x02:
            self.said += chr(dx & 0xFF)
        else:
            raise AssertionError("DOS call %04X" % ax)


BIN, MOD = b"C:\\USB\\RDCULAP.BIN", b"C:\\USB\\RDCULAPI.MOD"
LINE = "RDCULAP: %s is missing or from another version. Run Setup again.\r\n"


def refused(t, name):
    assert t.refused, "the driver goes on without the right " + name
    assert t.said == LINE % name, "said: %r" % t.said


def goes_on(t):
    assert not t.refused and not t.said, "refused: %r" % t.said


def whole(image):
    """Both files of the build; a PS/2 package without the module; the mark at the first and
    at the last place it may have; the image found by the line's own path."""
    goes_on(Case(image, {BIN: package(), MOD: package(after=100)}))
    goes_on(Case(image, {BIN: package()}))
    goes_on(Case(image, {BIN: package(after=0), MOD: package(after=464)}))
    t = Case(image, {b"D:RDCULAP.BIN": package(), b"D:RDCULAPI.MOD": package()},
             tail=b"D:RDCULAP.BIN")
    goes_on(t)
    assert t.names[-1] == b"D:RDCULAPI.MOD", "the module is looked for as %r" % t.names[-1]


def image_wrong(image):
    """The image missing, unreadable, too short, without a mark, of another build, or with
    the mark before the part that is read."""
    for files in ({}, {BIN: None}, {BIN: Unreadable(package())}, {BIN: package()[:1998]}, {BIN: package()[-400:]}, {BIN: b""},
                  {BIN: bytes(2000)}, {BIN: OTHER}, {BIN: package(after=465)}):
        refused(Case(image, files), "RDCULAP.BIN")


def last_byte(image):
    """An ID that differs in its last byte alone."""
    refused(Case(image, {BIN: package(IDS[:-1] + b"\0")}), "RDCULAP.BIN")


def module_wrong(image):
    """The module there and unreadable, not to be opened, or of another build."""
    for mod in (None, Unreadable(package()), Short(package()), OTHER, b""):
        refused(Case(image, {BIN: package(), MOD: mod}), "RDCULAPI.MOD")


def quiet(image):
    """/Q: nothing where the files are right, the whole line where one is not."""
    goes_on(Case(image, {BIN: package(), MOD: package()}, quiet=True))
    refused(Case(image, {BIN: OTHER}, quiet=True), "RDCULAP.BIN")
    refused(Case(image, {BIN: package(), MOD: OTHER}, quiet=True), "RDCULAPI.MOD")


def not_closed(image):
    """A file that DOS cannot close is a refusal."""
    refused(Case(image, {BIN: NoClose(package())}), "RDCULAP.BIN")


CASES = (whole, image_wrong, last_byte, module_wrong, quiet, not_closed)
ALTERED = (
    ("the module is not looked at", "        jnc .module\n", "        jnc .same\n", module_wrong),
    ("a missing module is a refusal", "        je .same\n        jmp short .no_module\n",
     "        jmp short .no_module\n", whole),
    ("the ID's last word is not compared", "mov cx, PACKAGE_MARK / 2", "mov cx, PACKAGE_MARK / 2 - 1",
     last_byte),
    ("a short read is searched all the same", "        jb .no\n", "", module_wrong),
    ("the file's start is read", "        mov ax, 4202h ", "        mov ax, 4200h ", whole),
    ("a refused file stays open", ".no:    call close_core\n", ".no:\n", image_wrong),
    ("/Q drops the line", "msg_crlf        db", "msg_crlf        equ msg_package\n                db", quiet),
    ("a read error is not seen", "        jc .no\n        mov cx, ax\n", "        mov cx, 512\n", module_wrong),
)


def assemble(nasm, work, name, edit=None):
    asm, out = work / (name + ".asm"), work / (name + ".bin")
    asm.write_text(source(edit), encoding="ascii")
    subprocess.run([nasm, "-f", "bin", "-o", str(out), str(asm)], check=True)
    return out.read_bytes()


def attempt(case, image):
    try:
        case(image)
    except (AssertionError, KeyError, rm386.Unsupported, rm386.Stop) as e:
        return str(e) or type(e).__name__
    return None


def run(label, args, cases, altered):
    image = assemble(args.nasm, args.work, label)
    failed = 0
    for case in cases:
        bad = attempt(case, image)
        failed += bad is not None
        print("%s: %s: %s" % (label, case.__name__, bad or "ok"))
    for i, (name, old, new, case) in enumerate(altered):
        bad = attempt(case, assemble(args.nasm, args.work, "%s-%d" % (label, i), (old, new)))
        failed += bad is None
        print("%s copy %s: %s" % (label, name, "rejected: " + bad if bad else "NOT rejected"))
    print("%s: %d cases, %d altered copies, %d failures" % (label, len(cases), len(altered), failed))
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True, type=Path)
    args = ap.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    return run("package", args, CASES, ALTERED)


if __name__ == "__main__":
    sys.exit(main())
