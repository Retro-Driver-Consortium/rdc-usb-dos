#!/usr/bin/env python3
"""check-bhl.py - the link block of the hand-over to the Windows 9x boot VxD held to one
layout (design record 0051, section 6.1).

src/include/rdcubhl.h is this repository's copy of the C text of RDCU_MSBV_DOSCLAIM,
src/include/rdcubhl.inc its NASM mirror, and rdc-usb-function-drivers'
src/include/rdcumsbl.h the C text the Windows 9x VxD is built from. tests/dos-host/
bhlsize.c is compiled with this repository's text and prints every field's offset and
size, every struc's size and every value; a NASM file made here from those names is
assembled with the mirror and gives its numbers. Every number must be the same, and no
field may leave a gap. Where the function drivers' checkout given (--class, and --fd
for another checkout) defines the block (RDCU_MSBV_DOSCLAIM_SIGNATURE in its
rdcumsbl.h), bhlsize.c is compiled again with that header first and its numbers must
be the same too; where it does not, a line says so and that part is passed over.

    python scripts/check-bhl.py --nasm EXE --class DIR [--fd DIR] --work DIR -- CC...
    python scripts/check-bhl.py --self-test --nasm EXE --class DIR --work DIR -- CC...

CC is the compile command: {src} the program, {exe} the program to build, {inc} the
folder of rdcubhl.h, {fd} the folder of the function drivers' headers (rdcutypes.h,
and rdcumsbl.h with -DRDCU_BHL_FD, which this script adds as {def}). --self-test runs
altered copies of the mirror and of a function drivers' text, each of which must fail.

Python 3, standard library only. Written new in rdc-usb-dos.
"""

import argparse
import os
import re
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))
INC = os.path.join(REPO, "src", "include")
PROG = os.path.join(REPO, "tests", "dos-host", "bhlsize.c")


def run(cmd, cwd):
    r = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode, r.stdout.decode("ascii", "replace")


def c_numbers(cc, work, inc, fd, fd_first, tag):
    d = os.path.join(work, tag)
    os.makedirs(d, exist_ok=True)
    exe = os.path.join(d, "bhlsize.exe" if os.name == "nt" else "bhlsize")
    cmd = []
    for x in cc:
        if x == "{def}":
            if fd_first:
                cmd.append("-DRDCU_BHL_FD")
            continue
        cmd.append(x.replace("{src}", PROG).replace("{exe}", exe).replace("{inc}", inc)
                   .replace("{fd}", fd).replace("{dir}", d))
    rc, out = run(cmd, d)
    if rc != 0:
        return None, "%s: the C text did not build:\n%s" % (tag, out)
    rc, out = run([exe], d)
    if rc != 0:
        return None, "%s: bhlsize exited %d" % (tag, rc)
    nums = {}
    for line in out.splitlines():
        f = line.split()
        if not f:
            continue
        nums[f[0]] = tuple(int(x) for x in f[1:])
    return nums, ""


def gaps(nums, tag):
    errs = []
    for s in ("RDCU_MSBV_DOSFUNC", "RDCU_MSBV_DOSDISK", "RDCU_MSBV_DOSCLAIM"):
        fields = sorted((v[0], v[1], k) for k, v in nums.items() if k.startswith(s + ".") and len(v) == 2)
        at = 0
        for off, size, k in fields:
            if off != at:
                errs.append("%s: %s at %d, the field before it ends at %d" % (tag, k, off, at))
            at = off + size
        if nums.get(s + "_size", (None,))[0] != at:
            errs.append("%s: %s_size %r, its fields end at %d" % (tag, s, nums.get(s + "_size"), at))
    return errs


def asm_numbers(nasm, work, inc, names, tag):
    d = os.path.join(work, tag)
    os.makedirs(d, exist_ok=True)
    asm = os.path.join(d, "bhlmirror.asm")
    out = os.path.join(d, "bhlmirror.bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write("; written by scripts/check-bhl.py; not tracked\n%include \"rdcubhl.inc\"\n")
        for n in names:
            f.write("        dd %s\n" % n)
    rc, text = run([nasm, "-f", "bin", "-I" + inc + os.sep, "-o", out, asm], d)
    if rc != 0:
        return None, "%s: the mirror did not assemble:\n%s" % (tag, text)
    with open(out, "rb") as f:
        b = f.read()
    return dict(zip(names, struct.unpack("<%dI" % len(names), b))), ""


def fd_defines(fd):
    p = os.path.join(fd, "rdcumsbl.h")
    if not os.path.isfile(p):
        return False
    with open(p, encoding="ascii", errors="replace") as f:
        return re.search(r"^\s*#\s*define\s+RDCU_MSBV_DOSCLAIM_SIGNATURE\b", f.read(), re.M) is not None


def check(cc, nasm, work, inc, fd_dirs, say=print):
    """The failures of the three texts' comparison, [] where none."""
    types = fd_dirs[0]
    ours, err = c_numbers(cc, work, inc, types, False, "c-here")
    if ours is None:
        return [err]
    errs = gaps(ours, "rdcubhl.h")
    names = sorted(ours)
    mirror, err = asm_numbers(nasm, work, inc, names, "asm")
    if mirror is None:
        return errs + [err]
    for n in names:
        if mirror[n] != ours[n][0]:
            errs.append("rdcubhl.inc: %s is %d, rdcubhl.h %d" % (n, mirror[n], ours[n][0]))
    seen = set()
    for k, fd in enumerate(fd_dirs):
        if os.path.normcase(os.path.abspath(fd)) in seen:
            continue
        seen.add(os.path.normcase(os.path.abspath(fd)))
        if not fd_defines(fd):
            say("check-bhl: %s: rdcumsbl.h does not define RDCU_MSBV_DOSCLAIM yet: its text not compared" % fd)
            continue
        theirs, err = c_numbers(cc, work, inc, fd, True, "c-fd%d" % k)
        if theirs is None:
            errs.append(err)
            continue
        for n in names:
            if n.startswith("RDCU_BHL_"):
                continue                # the DOS side's call numbers: not in the bridge's text
            if theirs.get(n) != ours[n]:
                errs.append("%s rdcumsbl.h: %s is %r, rdcubhl.h %r" % (fd, n, theirs.get(n), ours[n]))
        say("check-bhl: %s: rdcumsbl.h compared" % fd)
    return errs


def alter(text, old, new):
    if text.count(old) != 1:
        raise SystemExit("check-bhl: self-test: %r occurs %d times" % (old, text.count(old)))
    return text.replace(old, new)


def self_test(cc, nasm, work, fd):
    """Altered copies: each must give a failure."""
    with open(os.path.join(INC, "rdcubhl.inc"), encoding="ascii") as f:
        inc_text = f.read()
    with open(os.path.join(INC, "rdcubhl.h"), encoding="ascii") as f:
        h_text = f.read()
    marker = "#ifndef RDCU_MSBV_DOSCLAIM_SIGNATURE\n"
    body = h_text.replace("\r\n", "\n")
    body = body[body.index(marker) + len(marker):body.index("#endif /* RDCU_MSBV_DOSCLAIM_SIGNATURE */")]
    fake = ("#ifndef RDCUMSBL_H\n#define RDCUMSBL_H\n#include \"rdcutypes.h\"\n"
            "#define RDCU_MSBV_VERSION3 3UL\n#define RDCU_MSBV_KIND_UHCI 1UL\n#define RDCU_MSBV_KIND_OHCI 2UL\n"
            "#define RDCU_MSBV_KIND_EHCI 3UL\n#define RDCU_MSBV_KIND_XHCI 4UL\n"
            "typedef struct RdcuMsbvId { UCHAR Bus, Device, Function, Reserved; USHORT Vendor, Product; } RDCU_MSBV_ID;\n"
            + body + "#endif\n")
    cases = [
        ("the mirror's field moved", "inc", alter(inc_text, ".Kind:              resd 1\n.Group:             resd 1\n",
                                                  ".Group:             resd 1\n.Kind:              resd 1\n")),
        ("the mirror's state value changed", "inc", alter(inc_text, "RDCU_MSBV_DOS_TAKEN             equ 2",
                                                          "RDCU_MSBV_DOS_TAKEN             equ 4")),
        ("the mirror's signature changed", "inc", alter(inc_text, "equ 42434452h", "equ 42434453h")),
        ("the mirror's disk path one byte short", "inc", alter(inc_text, ".Path:              resb 8\n",
                                                               ".Path:              resb 7\n")),
        ("the function drivers' text with a field moved", "fd",
         alter(fake, "    ULONG Func;                            /*  4: index into Funcs of the function it is behind */\n"
                     "    ULONG Flags;                           /*  8: RDCU_MSBV_DOSD_* */\n",
               "    ULONG Flags;\n    ULONG Func;\n")),
        ("the function drivers' text with another outcome value", "fd",
         alter(fake, "#define RDCU_MSBV_DOSOUT_UNPROVEN      3UL", "#define RDCU_MSBV_DOSOUT_UNPROVEN      4UL")),
        ("the function drivers' text with another firmware size", "fd",
         alter(fake, "#define RDCU_MSBV_DOSCLAIM_FWBYTES     56UL", "#define RDCU_MSBV_DOSCLAIM_FWBYTES     52UL")
         .replace("RDCU_TYPES_ASSERT(MsbvDosFunc, sizeof(RDCU_MSBV_DOSFUNC) == 88);", "")
         .replace("RDCU_TYPES_ASSERT(MsbvDosClaim, sizeof(RDCU_MSBV_DOSCLAIM) == 1264);", "")),
    ]
    bad = 0
    for i, (what, kind, text) in enumerate(cases, 1):
        d = os.path.join(work, "self%02d" % i)
        inc = os.path.join(d, "inc")
        fdd = os.path.join(d, "fd")
        os.makedirs(inc, exist_ok=True)
        os.makedirs(fdd, exist_ok=True)
        shutil.copy(os.path.join(INC, "rdcubhl.h"), inc)
        shutil.copy(os.path.join(INC, "rdcubhl.inc"), inc)
        shutil.copy(os.path.join(fd, "rdcutypes.h"), fdd)
        if kind == "inc":
            with open(os.path.join(inc, "rdcubhl.inc"), "w", encoding="ascii", newline="\r\n") as f:
                f.write(text.replace("\r\n", "\n"))
        else:
            with open(os.path.join(fdd, "rdcumsbl.h"), "w", encoding="ascii", newline="\r\n") as f:
                f.write(text)
        errs = check(cc, nasm, d, inc, [fdd], say=lambda s: None)
        if errs:
            print("check-bhl: self-test %d (%s): failed as it must: %s" % (i, what, errs[0].splitlines()[0]))
        else:
            print("check-bhl: self-test %d (%s): passed, which it must not" % (i, what))
            bad += 1
    # the unaltered fake must pass: the comparison itself is not what fails above
    d = os.path.join(work, "self-same")
    fdd = os.path.join(d, "fd")
    os.makedirs(fdd, exist_ok=True)
    shutil.copy(os.path.join(fd, "rdcutypes.h"), fdd)
    with open(os.path.join(fdd, "rdcumsbl.h"), "w", encoding="ascii", newline="\r\n") as f:
        f.write(fake)
    errs = check(cc, nasm, d, INC, [fdd], say=lambda s: None)
    if errs:
        print("check-bhl: self-test: the unaltered text failed: %s" % errs[0])
        bad += 1
    print("check-bhl: self-test: %d altered copies, %d not failed as they must" % (len(cases), bad))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--class", dest="cls", required=True, help="the function drivers' checkout of the build")
    ap.add_argument("--fd", action="append", default=[], help="another function drivers' checkout")
    ap.add_argument("--work", required=True)
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("cc", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    cc = a.cc[1:] if a.cc and a.cc[0] == "--" else a.cc
    if not cc:
        sys.exit("check-bhl: no compile command")
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    fd_dirs = [os.path.join(a.cls, "src", "include")]
    for x in a.fd:
        p = os.path.join(x, "src", "include")
        if os.path.isdir(p):
            fd_dirs.append(p)
        else:
            print("check-bhl: %s: no checkout there: passed over" % x)
    if a.self_test:
        return self_test(cc, a.nasm, work, fd_dirs[0])
    errs = check(cc, a.nasm, work, INC, fd_dirs)
    for e in errs:
        print("check-bhl: " + e)
    if errs:
        return 1
    print("check-bhl: the link block's C text and its mirror agree: every size and offset")
    return 0


if __name__ == "__main__":
    sys.exit(main())
