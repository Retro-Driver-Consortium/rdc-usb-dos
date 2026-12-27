#!/usr/bin/env python3
"""stubtest.py - the host test of src/installer/rdcustub.asm, the DOS part of SETUP.EXE (design
record 0053, section 2), run on tests/boot/rm386.py's interpreter of real mode.

Written new in rdc-usb-dos; test code, not a driver of this project. The program is loaded as DOS
loads an EXE file, and INT 21h is answered here. Read: the memory given back, the name of the
program run (DOS\\RDCUINS.EXE beside this one), its arguments and file blocks, the exit code
passed on, and the line shown where the program cannot be run.

    python stubtest.py STUB.EXE
"""
import os
import struct
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "boot"))
import rm386  # noqa: E402
from rm386 import AX, BX, DX, SP, CS, DS, ES, SS, Stop  # noqa: E402

PSP, ENV = 0x1000, 0x0800


def run(image, name=b"D:\\RDC\\SETUP.EXE", version=5, exec_error=0, code=0, how=0, shrink=True):
    """what the program did: a dict"""
    f = struct.unpack_from("<14H", image, 0)
    if f[0] != 0x5A4D or f[3]:
        raise SystemExit("not an EXE file, or one with relocations")
    size = (f[2] - 1) * 512 + (f[1] or 512)
    if size != len(image):
        raise SystemExit("the header's size is not the file's")
    head, load = f[4] * 16, PSP + 16
    c = rm386.CPU()
    c.mem[load * 16:load * 16 + size - head] = image[head:size]
    end = load + (size - head + 15) // 16 + f[5]
    # what stands above the memory the header asks for is not this program's
    c.mem[end * 16:end * 16 + 4096] = b"\xCC" * 4096
    env = b"PATH=C:\\DOS\0BLANK=\0\0\x01\0" + name + b"\0"
    c.mem[ENV * 16:ENV * 16 + len(env)] = env
    struct.pack_into("<H", c.mem, PSP * 16 + 0x2C, ENV)
    c.mem[PSP * 16 + 0x80:PSP * 16 + 0x86] = b"\x03 /?\r\0"[:6]
    c.s[DS] = c.s[ES] = PSP
    c.s[CS], c.ip = load + f[11], f[10]
    c.s[SS], c.r[SP] = load + f[7], f[8]
    got = {"out": b"", "top": end}

    def text(seg, off, stop):
        a = seg * 16 + off
        return bytes(c.mem[a:c.mem.index(stop, a)])

    def int21(cpu):
        ah = c.r[AX] >> 8
        if ah == 0x4A:
            got["kept"] = (c.s[ES], c.r[BX])
            c.cf = 0 if shrink else 1
        elif ah == 0x30:
            c.r[AX] = version
        elif ah == 0x4B:
            b = c.s[ES] * 16 + c.r[BX]
            got["exec"] = (c.r[AX], text(c.s[DS], c.r[DX], b"\0"), struct.unpack_from("<7H", c.mem, b))
            c.cf = 1 if exec_error else 0
            c.r[AX] = exec_error
        elif ah == 0x4D:
            c.r[AX] = how << 8 | code
        elif ah == 0x09:
            got["out"] += text(c.s[DS], c.r[DX], b"$")
        elif ah == 0x4C:
            raise Stop("exit", c.r[AX] & 0xFF)
        else:
            raise SystemExit(f"INT 21h function {ah:02x} is not expected")

    c.ints[0x21] = int21
    try:
        c.run()
    except Stop as s:
        got["exit"] = s.value
    return got


def main():
    image = open(sys.argv[1], "rb").read()
    fails = checks = 0

    def ck(ok, what):
        nonlocal fails, checks
        checks += 1
        if not ok:
            fails += 1
            print("FAIL", what)

    g = run(image, code=5)
    ck(g.get("exec", (0, 0, 0))[:2] == (0x4B00, b"D:\\RDC\\DOS\\RDCUINS.EXE"), "DOS\\RDCUINS.EXE beside this program")
    ck(g.get("exec", (0, 0, 0))[2] == (0, 0x80, PSP, 0x5C, PSP, 0x6C, PSP), "with its arguments and file blocks")
    ck(g["exit"] == 5 and not g["out"], "its exit code passed on")
    seg, paras = g["kept"]
    ck(seg == PSP and PSP + paras <= g["top"] and paras < 0x80, "the memory past this program given back")
    ck(run(image, how=1, code=0)["exit"] == 1, "a program ended by Ctrl+C is no success")
    g = run(image, name=b"C:\\SETUP.EXE")
    ck(g["exec"][1] == b"C:\\DOS\\RDCUINS.EXE", "started from a root")
    line = b"Run DOS\\RDCUINS.EXE from the folder of this program.\r\n"
    for what, args in (("not found", {"exec_error": 2}), ("no memory given back", {"shrink": False}),
                       ("DOS 2", {"version": 2}), ("a name too long", {"name": b"C:\\" + b"A" * 200})):
        g = run(image, **args)
        ck(g["exit"] == 1 and g["out"] == line, f"{what}: the line that names it, exit code 1")
    print(f"stubtest: {checks} checks, {fails} failed")
    return fails != 0


if __name__ == "__main__":
    sys.exit(main())
