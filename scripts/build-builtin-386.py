#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build RDCULAP.386, the enhanced mode VxD for built-in devices (design record 0060).

Run by scripts/build.ps1 and scripts/build.sh with -Target src, after build-builtin.py, whose
pins and compiler search it takes. Adapted from rdc-winhid's src/vxd/build-386.cmd
(docs/legal-provenance.md). The device code is compiled from the pinned checkout of
rdc-winhid, the platform's headers and shared files from that of rdc-platform-drivers;
nothing of either is copied here."""

import argparse
import os
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src" / "builtin" / "vxd"
DOS = ROOT / "src" / "builtin" / "dos"
MAIN = runpy.run_path(str(ROOT / "scripts" / "build-builtin.py"))
fail = MAIN["fail"]

# A Synaptics pad alone is taken in enhanced mode (record 0060, section 11): every other
# family is named here and left out, elan.c and alps.c by rdculavp.c.
FAMILY_UNITS = ("synaptics alps_v3 alps_v7 mouse alps_v1 alps_v4 alps_v6 alps_v8 synold elan_v1 "
                "focaltech cypress sentelic lifebook byd vmmouse ps2opt").split()
OWN = ("rdculavh", "rdculavd", "rdculavt", "rdculavp", "rdculavi", "rdculavy")
# HID over I2C, compiled as RDCULAPI.MOD compiles it (record 0060, section 15)
I2C_UNITS = ("hidi2c", "hidmouse", "hidwalk", "hidkbd", "rdcuvkbd")
LINK_ORDER = ["rdculave", *OWN, "rdcuar32", "winlib", "ptp", "ps2", "kbc", "ps2tp", "ps2pad", "tpoint", *FAMILY_UNITS, *I2C_UNITS]
# The most the image may have in Windows, code and data (record 0058, section 4, asks for
# 160 KB at most with what it allocates; it allocates 236 bytes a virtual machine).
LIMIT = 144 * 1024


def check_map(text):
    """No module of a library: no C runtime (question 15)."""
    allowed = {name + ".obj" for name in LINK_ORDER}
    found = [m for m in re.findall(r"^\s*Module:\s+(.+?)\s*$", text, re.M)]
    if not found:
        fail("the map names no module")
    for module in found:
        name, member = re.fullmatch(r"(.+?)\(([^()]*)\)", module).groups()
        if re.split(r"[\\/]", name)[-1].lower() not in allowed:
            fail("RDCULAP.386: unexpected module %s(%s)" % (name, member))


def check_image(data):
    """The LE header, the DDB and the size of the objects in Windows."""
    le = struct.unpack_from("<I", data, 0x3C)[0]
    count, size = struct.unpack_from("<I", data, le + 0x44)[0], 0
    table = le + struct.unpack_from("<I", data, le + 0x40)[0]
    objects = [struct.unpack_from("<5I", data, table + 24 * i) for i in range(count)]
    for length, _, flags, _, _ in objects:
        size += (length + 4095) // 4096 * 4096
        if not flags & 0x40:
            fail("RDCULAP.386: an object is not preloaded")
    at = data.find(b"\0\0\0\0\0\3\x42\x6D\1\0\0\0RDCULAP ")
    if data[le:le + 2] != b"LE" or at < 0 or struct.unpack_from("<I", data, at + 20)[0] != 0xA0000001:
        fail("RDCULAP.386: the DDB is not the one expected")
    if size > LIMIT:
        fail("RDCULAP.386 takes %d bytes in Windows, the limit is %d" % (size, LIMIT))
    return size, count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--winhid")
    parser.add_argument("--platform")
    parser.add_argument("--watcom", default=MAIN["rdcukit"].watcom())
    parser.add_argument("--nasm", default=MAIN["rdcukit"].nasm())
    parser.add_argument("--out", default=str(ROOT / "out" / "dos"))
    parser.add_argument("--obj", default=str(ROOT / "obj" / "builtin386"))
    parser.add_argument("--steps", action="store_true",
                        help="a test build that tells its steps (tests/builtin-dos/guest/lapsteps.h)")
    args = parser.parse_args()
    pin = MAIN["pin"]
    winhid = MAIN["checkout"]("rdc-winhid", args.winhid, "RDCU_WINHID", "rdc-winhid",
                              pin(ROOT / "src" / "dos" / "winhid.commit"))
    platform = MAIN["checkout"]("rdc-platform-drivers", args.platform, "RDCU_PLATFORM",
                                "rdc-platform-drivers", pin(ROOT / "src" / "dos" / "platform.commit"))
    watcom, exe = Path(args.watcom), MAIN["EXE"]
    for folder in ("binnt64", "binnt", "binl64", "binl"):
        wcc = watcom / folder / ("wcc386" + exe)
        if wcc.is_file():
            break
    else:
        fail("no wcc386 under " + str(watcom))
    obj, out = Path(args.obj), Path(args.out)
    obj.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, INCLUDE=str(watcom / "h"), WATCOM=str(watcom), TMP=str(obj), TEMP=str(obj))

    def run(*command):
        print(" ".join(str(c) for c in command), flush=True)
        if subprocess.run([str(c) for c in command], cwd=obj, env=env).returncode:
            fail("failed: " + str(command[0]))

    common = platform / "src" / "common" / "winusb9x"
    host = platform / "src" / "host" / "9x"
    ps2 = winhid / "src" / "core" / "ps2"
    # no log here: RDCH_DOS_MODULE is hidtrace.h's name for that, and is seen by it alone
    trace = SRC / "rdculavl.h"
    flags = ["-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-wx", "-we", "-zp4", "-ei", "-zm", "-nt=_LTEXT",
             "-nc=CODE", "-DPS2_DOS9X", "-DPS2_DOS9X_VXD", "-DWH_PS2_HOST_SEND_ONCE", "-DPS2_FAM_VMMOUSE=0", "-fi=%s" % trace]
    flags += ["-DPS2_FAM_%s=0" % f for f in MAIN["FAMILIES"]]
    flags += ["-I%s" % p for p in (SRC, DOS, winhid / "src" / "include", common, platform / "include",
                                   host / "inc", host / "vxd", platform / "src" / "input" / "ps2tp",
                                   winhid / "src" / "vxd", ps2 / "dos9x", ps2)]

    def cc(source, name, *extra, flags=flags):
        run(wcc, *flags, *extra, "-fo=%s" % (obj / (name + ".obj")), source)

    core = winhid / "src" / "core"
    i2c = ["-DPKG_HID", "-DWIN9X", "-DRDCH_DOS_MODULE", "-DHID_I2C_ASK_FIRST", "-DHID_I2C_MODULE_KBD", "-Dplat_mouse=lap_i2c_mouse",
           "-Dplat_mouse_abs=lap_i2c_mouse_abs", "-os"]
    i2c += ["-I%s" % p for p in (DOS / "mod", core / "calib", core / "store", core / "hid", core / "touch" / "host",
                                 platform / "src" / "i2c" / "i2chid", obj)]
    # the queue to VKD is RDCUENH.386's own source
    keys = ["-DRDCU_WIN386_INPUT"] + ["-I%s" % (ROOT / "src" / p) for p in ("win386", "common", "dos", "include")]
    run(sys.executable, "-I", "-B", ROOT / "scripts" / "check-builtin-mod.py", winhid, obj / "rdchmod11.inc")
    for name in OWN:
        cc(SRC / (name + ".c"), name, *(i2c if name == "rdculavi" else keys if name == "rdculavy" else []), *(["-DLAP_STEPS", "-i=%s" % (ROOT / "tests" / "builtin-dos" / "guest")] if args.steps else []))
    # the pinned files as the module compiles them: its headers first, no -wx
    device = i2c + ["-I%s" % p for p in (winhid / "src" / "dos" / "core", winhid / "src" / "include", winhid / "src" / "vxd",
                                         common, platform / "include", host / "core")]
    plain = [f for f in flags if f != "-wx" and not f.startswith("-I")]
    cc(core / "i2chid" / "dos9x" / "i2c.c", "hidi2c", *device, flags=plain)
    cc(winhid / "src" / "dos" / "core" / "hidmouse.c", "hidmouse", *device, flags=plain)
    cc(core / "hid" / "hidwalk.c", "hidwalk", *device, flags=plain)
    cc(core / "hid" / "hidkeyboard.c", "hidkbd", *device, flags=plain)
    cc(ROOT / "src" / "win386" / "rdcuvkbd.c", "rdcuvkbd", *keys)
    cc(common / "winlib.c", "winlib")
    # one gesture engine for both: the I2C client's calls in it, and the PS/2 pad's slots
    cc(core / "engine" / "dos9x" / "ptp.c", "ptp", "-DPKG_HID", "-DWIN9X",
       *(d for d in device if d.startswith("-I")), flags=plain)
    cc(ps2 / "dos9x" / "ps2.c", "ps2", "-Dkbc_begin=lap_kbc_begin", "-Dvpicd_virtualize=lap_irq_acquire",
       "-Dvpicd_force_default=lap_irq_keep", "-Dvmm_hook_v86_int=lap_hook_kept")
    cc(ps2 / "dos9x" / "kbc.c", "kbc", "-DLAP_PORTS")
    # S4_STATIC is rdc-winhid's name for this host in ps2tp.c: a pad that reset itself is told
    cc(ps2 / "dos9x" / "ps2tp.c", "ps2tp", "-DS4_STATIC", "-os")
    cc(ps2 / "ps2.c", "ps2pad")
    cc(ps2 / "tpoint.c", "tpoint", "-os")
    for unit in FAMILY_UNITS:
        cc(ps2 / (unit + ".c"), unit)
    run(args.nasm, "-f", "obj", "-o", obj / "rdcuar32.obj", ROOT / "src" / "common" / "rdcuar32.asm")
    run(args.nasm, "-f", "obj", "-I%s/" % common, "-I%s/" % (host / "inc"), "-o", obj / "rdculave.obj",
        SRC / "rdculave.asm")

    lines = ["format windows vxd", "name RDCULAP.386",
             "option nodefaultlibs, quiet, eliminate, offset=0, map=rdculap386.map",
             "segment _LTEXT preload nondiscardable", "segment _LDATA preload nondiscardable",
             "export RDCULAP_DDB.1"] + ["file %s.obj" % name for name in LINK_ORDER]
    (obj / "rdculap386.lnk").write_text("\n".join(lines) + "\n", encoding="ascii")
    run(wcc.parent / ("wlink" + exe), "@rdculap386.lnk")
    run(sys.executable, "-B", common / "fixvxd.py", obj / "RDCULAP.386")
    check_map((obj / "rdculap386.map").read_text(encoding="latin-1"))
    size, count = check_image((obj / "RDCULAP.386").read_bytes())
    imports = (sys.executable, "-B", ROOT / "scripts" / "check-imports.py", "--lists",
               ROOT / "scripts" / "imports", "--maps", obj)
    run(*imports, "--self-test", "--work", obj / "importtest", obj / "RDCULAP.386")
    run(*imports, obj / "RDCULAP.386")
    shutil.copyfile(obj / "RDCULAP.386", out / "RDCULAP.386")
    print("RDCULAP.386 %d bytes, %d in Windows in %d objects"
          % ((out / "RDCULAP.386").stat().st_size, size, count))


if __name__ == "__main__":
    main()
