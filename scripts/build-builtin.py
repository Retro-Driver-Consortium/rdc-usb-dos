#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the DOS part for built-in devices (design record 0058): RDCULAP.SYS, RDCULAP.BIN,
RDCULAPI.MOD and RDCULAPC.EXE, and the platform's PLATDRV.SYS and PLATCORE.BIN, which load the
I2C module, with its PLAT.386. Every file it writes to --out is a file of the download (scripts/rdcu-dist.py).

Run by scripts/build.ps1 and scripts/build.sh with -Target src. Adapted from rdc-winhid's
src/dos/build-hid.cmd (docs/legal-provenance.md). The device code is compiled from a pinned
checkout of rdc-winhid and the platform's headers from a pinned checkout of
rdc-platform-drivers; nothing of either is copied here."""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src" / "builtin" / "dos"
EXE = ".exe" if os.name == "nt" else ""
sys.path.insert(0, str(ROOT / "tests" / "dos-host"))
import rdcukit  # noqa: E402  (NASM and Open Watcom: scripts/check-kits.py)

# PS/2 family mask (rdc-winhid record 0027, section 2.1): every family is named.
FAMILIES = ("ALPS_V1 ALPS_V3_V5 ALPS_V4 ALPS_V6 ALPS_V7 ALPS_V8 SYN_OLD ELAN_V1 "
            "FOCALTECH CYPRESS SENTELIC LIFEBOOK BYD").split()
FAMILY_UNITS = ("synaptics elan alps alps_v3 alps_v7 mouse alps_v1 alps_v4 alps_v6 alps_v8 "
                "synold elan_v1 focaltech cypress sentelic lifebook byd vmmouse ps2opt").split()
LINK_ORDER = ["rdculape", "rdculapd", "rdculapg", "rdculapy", "rdculaph", "rdculapk", "rdcupit", "rdcuar32", "winlib", "ptp", "ps2tp", "kbc",
              "ps2pad", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "tpoint", "mouse",
              "alps_v1", "alps_v4", "alps_v6", "alps_v8", "synold", "elan_v1", "focaltech",
              "cypress", "sentelic", "lifebook", "byd", "vmmouse", "ps2opt",
              "rdculapu", "rdculapt", "twser", "rdchcrc"]
# the files this script writes to --out, each a file of the download (tests/dist/disttest.py).
# PLAT.386 goes wherever PLATDRV.SYS goes: at the start of Windows' enhanced mode that driver
# names the PLAT.386 of its own folder to Windows, unless its line has /NOVXD.
OUTPUTS = ("RDCULAP.SYS", "RDCULAP.BIN", "RDCULAPI.MOD", "RDCULAPC.EXE", "PLATDRV.SYS",
           "PLATCORE.BIN", "PLAT.386")


def fail(text):
    sys.exit("build-builtin: " + text)


# The platform headers RDCULAPI.MOD is compiled with: what it and PLATDRV.SYS, with the
# core it loads, agree on. PLATDRV's side is built at this repository's pin, rdc-winhid's
# modules at the commit that repository names.
SHARED_HEADERS = tuple(
    "include/i2c/9x/acpi_hidi2c.h include/i2c/9x/acpi_ident.h include/i2c/9x/i2cif.h "
    "include/i2c/nt/i2cbus.h include/plat_i2c_bus.h include/plat_smb_bus.h include/plat_types.h "
    "src/common/winusb9x/acpi.h src/common/winusb9x/core.h src/common/winusb9x/platpublish.h "
    "src/common/winusb9x/winapi.h src/common/winusb9x/winmod.h src/common/winusb9x/winring.h "
    "src/i2c/i2chid/i2cbus.h src/i2c/i2chid/i2cif.h src/i2c/i2chid/i2cif_private.h".split())


def declarations(text):
    """A header without its comments, its blank space and the core_params flags (CPF_),
    which are between PLATDRV.SYS and its core alone."""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.S)
    return [" ".join(line.split()) for line in text.splitlines()
            if line.strip() and not re.match(r"\s*#\s*define\s+CPF_", line)]


def check_shared_headers(platform, theirs):
    for name in SHARED_HEADERS:
        old = subprocess.run(["git", "-C", str(platform), "show", "%s:%s" % (theirs, name)],
                             capture_output=True)
        here = (platform / name).read_text(encoding="ascii")
        if old.returncode or declarations(old.stdout.decode("ascii")) != declarations(here):
            fail("%s is not the same at the platform pin and at %s, which rdc-winhid names"
                 % (name, theirs[:8]))


def checkout(label, given, variable, name, commit):
    """The checkout's root, held to the pinned commit with no change under src or include."""
    path = given or os.environ.get(variable)
    if not path:
        path = ROOT / "tools" / name
        if not path.is_dir():
            path = ROOT.parent / name
    path = Path(path).resolve()

    def git(*args):
        done = subprocess.run(["git", "-C", str(path)] + list(args), capture_output=True, text=True)
        if done.returncode:
            fail("%s: git failed in %s: %s" % (label, path, done.stderr.strip()))
        return done.stdout.strip()

    head = git("rev-parse", "HEAD")
    if head != commit:
        fail("%s at %s is at %s, not the pinned %s" % (label, path, head, commit))
    if git("status", "--porcelain", "--untracked-files=all", "--", "src", "include"):
        fail("%s at %s has changes under src or include" % (label, path))
    return path


def pin(path):
    lines = path.read_text(encoding="ascii").splitlines()
    text = "".join(line.strip() for line in lines if not line.startswith("#"))
    if not re.fullmatch(r"[0-9a-f]{40}", text):
        fail("%s does not hold one full commit" % path)
    return text


def number(header, name):
    found = re.findall(r"^\s*#\s*define[ \t]+%s[ \t]+(0[xX][0-9a-fA-F]+|[0-9]+)[ \t]*(?=/\*|//|\r?$)"
                       % name, header, re.M)
    if len(found) != 1:
        fail("expected one numeric %s in winapi.h" % name)
    return found[0]


def check_peer_owner(loader, module_source):
    """The module takes the platform's peer slot only from the loader: by the INT 2Fh letters
    it fills the slot with (BX in the low word, CX in the high)."""
    owner = 0
    for name, shift in (("HID_MX_BX", 0), ("HID_MX_CX", 16)):
        letters = re.search(r"^%s\s+equ\s+'(..)'" % name, loader, re.M)
        if not letters:
            fail("rdculap.asm: no " + name)
        owner |= int.from_bytes(letters[1].encode("ascii"), "little") << shift
    given = re.search(r"^#define RDCULAP_PEER_OWNER (0x[0-9A-F]+)UL", module_source, re.M)
    if not given or int(given[1], 16) != owner:
        fail("rdculapi.c: RDCULAP_PEER_OWNER is not the loader's 0x%08X" % owner)


def module(args, winhid, platform, obj, run, wcc, wlink):
    """RDCULAPI.MOD, the I2C module PLATDRV.SYS loads (/M:RDCULAPI): the module's glue is this
    repository's, the device code the pinned rdc-winhid's, the I2C headers the platform's."""
    src = winhid / "src"
    core = src / "core"
    # HID_I2C_ASK_FIRST: a device is asked what it is before its power is set or it is reset.
    # Firmware may be typing a keyboard there (record 0061, section 3).
    flags = ["-DPKG_HID", "-DWIN9X", "-DRDCH_DOS_MODULE", "-DHID_I2C_ASK_FIRST", "-DHID_I2C_MODULE_KBD",
             "-q", "-bt=windows", "-mf", "-s", "-zl", "-ox",
             "-os", "-we", "-zp4", "-ei", "-zm"]
    flags += ["-I%s" % p for p in (SRC / "mod", src / "dos" / "core", core / "calib", core / "store", src / "include", src / "vxd",
                                   core / "hid", core / "touch" / "host",
                                   platform / "src" / "common" / "winusb9x", platform / "include",
                                   platform / "src" / "host" / "9x" / "core",
                                   platform / "src" / "i2c" / "i2chid")]

    def cc(source, name, *extra):
        run(wcc, *flags, *extra, "-fo=%s" % (obj / (name + ".obj")), source)

    check_peer_owner((SRC / "rdculap.asm").read_text(encoding="ascii"),
                     (SRC / "mod" / "rdculapi.c").read_text(encoding="ascii"))

    run(sys.executable, "-I", "-B", ROOT / "scripts" / "check-builtin-mod.py", winhid, obj / "rdchmod11.inc")
    run(args.nasm, "-f", "obj", "-DMOD_BASE=0x80200000", "-I%s/" % obj, "-I%s/" % SRC, "-o", obj / "rdculapi.obj",
        SRC / "mod" / "rdculapi.asm")
    cc(SRC / "mod" / "rdculapi.c", "mod-main")
    cc(SRC / "mod" / "rdculapic.c", "mod-client")
    cc(SRC / "mod" / "rdculapie.c", "mod-evidence")
    cc(SRC / "mod" / "rdculapis.c", "mod-screens")
    # rdculapis.c gives i2c.c its TouchHostInit, which calls the engine's under this name
    cc(core / "touch" / "host" / "touchhost.c", "mod-touchhost", "-DTouchHostInit=lap_engine_init")
    for unit in ("twcfg", "twgest", "twhid"):
        cc(core / "touch" / "core" / (unit + ".c"), "mod-" + unit)
    cc(core / "i2chid" / "dos9x" / "i2c.c", "mod-i2c")
    cc(winhid / "src" / "dos" / "core" / "hidmouse.c", "mod-mouse")
    cc(core / "engine" / "dos9x" / "ptp.c", "mod-ptp")
    cc(core / "hid" / "hidwalk.c", "mod-hidwalk")
    cc(core / "hid" / "hidkeyboard.c", "mod-hidkbd")
    cc(core / "calib" / "calib.c", "mod-calib")
    cc(core / "store" / "inifmt.c", "mod-inifmt")
    cc(core / "store" / "rdchcrc.c", "mod-rdchcrc")
    lines = ["format raw bin", "name RDCULAPI.MOD",
             "option offset=0x80200000, nodefaultlibs, quiet, eliminate, start=_rdch_mod_header, map=rdculapi.map",
             "disable 1023", "order clname CODE segment _HDR clname DATA clname BSS clname ZZEND",
             "file " + ", ".join(n + ".obj" for n in (
                 "rdculapi", "mod-main", "mod-client", "mod-evidence", "mod-i2c", "mod-mouse", "mod-ptp",
                 "mod-hidwalk", "mod-hidkbd", "mod-calib", "mod-inifmt", "mod-rdchcrc", "mod-screens",
                 "mod-touchhost", "mod-twcfg", "mod-twgest", "mod-twhid"))]
    (obj / "rdculapi.lnk").write_text("\n".join(lines) + "\n", encoding="ascii")
    run(sys.executable, "-B", src / "vxd" / "test" / "linkcheck.py", "--link", wlink, "@rdculapi.lnk")
    run(sys.executable, "-I", "-B", ROOT / "scripts" / "check-builtin-mod.py", winhid, obj / "RDCULAPI.MOD",
        obj / "rdculapi.map")


def calibration(args, winhid, watcom, obj, run, wcc, wlink):
    """RDCULAPC.EXE, a real-mode DOS program (design record 0062, section 6): the arithmetic is
    the pinned rdc-winhid's; as an application it may use the C runtime (roadmap task 0.14)."""
    src = SRC / "calib"
    core = winhid / "src" / "core"
    tool = wcc.parent / ("wcc" + EXE)
    flags = ["-q", "-ms", "-0", "-bt=dos", "-os", "-wx", "-we", "-zp1", "-I%s" % (core / "calib"), "-I%s" % (core / "store"),
             "-I%s" % (winhid / "src" / "include")]
    names = []
    for source in (src / "rdculapc.c", src / "rdculapcd.c", core / "calib" / "calib.c",
                   core / "store" / "inifmt.c", core / "store" / "rdchcrc.c"):
        names.append("cal-" + source.stem)
        run(tool, *flags, *(() if source.parent == src else ("-w0",)), "-fo=%s" % (obj / (names[-1] + ".obj")), source)
    (obj / "rdculapc.lnk").write_text("\n".join(
        ["system dos", "name RDCULAPC.EXE", "option quiet, eliminate, stack=4096, map=rdculapc.map",
         "libpath %s" % (watcom / "lib286"), "libpath %s" % (watcom / "lib286" / "dos"),
         "file " + ", ".join(n + ".obj" for n in names)]) + "\n", encoding="ascii")
    run(wlink, "@rdculapc.lnk")


def platform_files(args, platform, obj, run, wcc, wlink):
    """PLATDRV.SYS, PLATCORE.BIN and PLAT.386, as the pinned platform's src/host/9x/build.cmd
    builds them (that script builds PLAT.VXD too, and runs on Windows alone). No library is
    linked."""
    root, host = platform / "src", platform / "src" / "host" / "9x"
    work = obj / "plat"
    work.mkdir(parents=True, exist_ok=True)
    common, i2c = root / "common" / "winusb9x", root / "i2c" / "i2chid"
    result = root / "common" / "i2c"
    switches = ["-DPLAT_NO_INTREE_I2C"]
    for option, name in (("--asm-switch", "PLAT_I2C_SUFFIX_PUBLISHED"),
                         ("--asm-ident-switch", "PLAT_ACPI_IDS_PUBLISHED")):
        done = subprocess.run([sys.executable, "-B", str(host / "test" / "capcheck.py"), option],
                              capture_output=True, text=True)
        if done.returncode or not done.stdout.split():
            fail("the platform's capcheck.py %s failed" % option)
        switches.append("-D%s=%s" % (name, done.stdout.split()[0]))
    run(sys.executable, "-B", host / "test" / "capcheck.py", "--step-a")

    flags = ["-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-wx", "-we", "-zp4", "-ei",
             "-DPLAT_NO_INTREE_I2C"]
    flags += ["-I%s" % p for p in (host / "core", host / "inc", common, platform / "include", i2c,
                                   result, root / "smbus" / "smbtp", root / "input" / "ps2tp")]
    names = ["dosent"]

    def cc(folder, unit, *extra):
        run(wcc, *flags, *extra, "-fo=%s" % (work / (unit + ".obj")), folder / (unit + ".c"))
        names.append(unit)

    for unit in ("winlib", "pci", "acpi", "acpigpio"):
        cc(common, unit)
    for unit in ("i2c", "i2cif", "dwi2c", "gpio"):
        cc(i2c, unit)
    cc(result, "i2c_result")
    for unit in ("corent", "evring", "hostopt", "modload"):
        cc(host / "core", unit, "-DNO_SMBUS", "-DPLAT_DOS_CORE")
    cc(host / "dos", "platdos")
    run(args.nasm, *switches, "-f", "obj", "-I%s/" % (host / "dos"), "-o", work / "dosent.obj",
        host / "dos" / "dosent.asm")
    lines = ["format raw bin", "name PLATCORE.BIN", "option offset=0x80004000",
             "option nodefaultlibs, quiet, map=core.map", "disable 1023",
             "order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD clname STACK "
             "clname ZZEND"]
    lines += ["file %s.obj" % name for name in names]
    (work / "core.lnk").write_text("\n".join(lines) + "\n", encoding="ascii")
    run(wlink, "@core.lnk", cwd=work)
    run(sys.executable, "-B", host / "test" / "linkcheck.py", "--dos-client-free", work / "core.map")
    run(args.nasm, *switches, "-f", "bin", "-DPKG_PLAT", "-I%s/" % (host / "dos"),
        "-I%s/" % (host / "inc"), "-o", work / "PLATDRV.SYS", host / "dos" / "winstor.asm")
    platform_vxd(args, platform, work, run, wcc, wlink, flags, switches)


def platform_vxd(args, platform, pair, run, wcc, wlink, flags, switches):
    """PLAT.386, the enhanced mode VxD of the same platform."""
    root, host = platform / "src", platform / "src" / "host" / "9x"
    work = pair / "vxd"
    work.mkdir(parents=True, exist_ok=True)
    common, i2c = root / "common" / "winusb9x", root / "i2c" / "i2chid"
    names = ["vxdent"]

    def cc(folder, unit):
        run(wcc, *flags, "-nt=_LTEXT", "-nc=CODE", "-I%s" % (host / "vxd"),
            "-fo=%s" % (work / (unit + ".obj")), folder / (unit + ".c"))
        names.append(unit)

    for unit in ("winlib", "pci", "acpi", "acpigpio"):
        cc(common, unit)
    for unit in ("i2c", "i2cif", "dwi2c", "gpio"):
        cc(i2c, unit)
    cc(root / "common" / "i2c", "i2c_result")
    for unit in ("corent", "hostopt"):
        cc(host / "core", unit)
    cc(host / "vxd", "platvxd")
    # assembled from its own folder, for its relative include
    run(args.nasm, *switches, "-f", "obj", "-I%s/" % common, "-o", work / "vxdent.obj", "vxdent.asm",
        cwd=host / "vxd")
    run(wcc.parent / ("wrc" + EXE), "-q", "-r", "-bt=windows", "-zm", "-dPLAT_NO_INTREE_I2C",
        "-fo=%s" % (work / "platver.res"), host / "vxd" / "platver.rc", cwd=work)
    lines = ["format windows vxd", "name PLAT.386",
             "option nodefaultlibs, quiet, offset=0, map=vxd.map",
             "option description 'PLAT platform driver for Windows 3.x 386 enhanced mode'",
             "segment _LTEXT preload nondiscardable", "segment _LDATA preload nondiscardable",
             "export WINCORE_DDB.1"]
    lines += ["file %s.obj" % name for name in names]
    (work / "vxd.lnk").write_text("\n".join(lines) + "\n", encoding="ascii")
    run(wlink, "@vxd.lnk", cwd=work)
    run(sys.executable, "-B", common / "fixvxd.py", "PLAT.386", "--version-resource", "platver.res",
        cwd=work)
    run(sys.executable, "-B", host / "test" / "vxdversion.py", "--step-a", "--client-free",
        "--map", "vxd.map", "PLAT.386", cwd=work)
    run(sys.executable, "-B", host / "test" / "linkcheck.py", "--step-b-386", "--self-test",
        "vxd.map", cwd=work)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--winhid")
    parser.add_argument("--platform")
    parser.add_argument("--watcom", default=rdcukit.watcom())
    parser.add_argument("--nasm", default=rdcukit.nasm())
    parser.add_argument("--out", default=str(ROOT / "out" / "dos"))
    parser.add_argument("--obj", default=str(ROOT / "obj" / "builtin"))
    args = parser.parse_args()

    winhid = checkout("rdc-winhid", args.winhid, "RDCU_WINHID", "rdc-winhid",
                      pin(ROOT / "src" / "dos" / "winhid.commit"))
    platform = checkout("rdc-platform-drivers", args.platform, "RDCU_PLATFORM", "rdc-platform-drivers",
                        pin(ROOT / "src" / "dos" / "platform.commit"))
    check_shared_headers(platform, pin(winhid / "src" / "platform.commit"))
    watcom = Path(args.watcom)
    for folder in ("binnt64", "binnt", "binl64", "binl"):
        wcc = watcom / folder / ("wcc386" + EXE)
        if wcc.is_file():
            break
    else:
        fail("no wcc386 under " + str(watcom))
    wlink = wcc.parent / ("wlink" + EXE)

    obj, out = Path(args.obj), Path(args.out)
    obj.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, INCLUDE=str(watcom / "h"), WATCOM=str(watcom), TMP=str(obj), TEMP=str(obj),
               PATH=os.pathsep.join([str(wcc.parent), str(watcom / "binw"), os.environ.get("PATH", "")]))

    def run(*command, cwd=obj):
        print(" ".join(str(c) for c in command), flush=True)
        if subprocess.run([str(c) for c in command], cwd=cwd, env=env).returncode:
            fail("failed: " + str(command[0]))

    common = platform / "src" / "common" / "winusb9x"
    platinc = platform / "src" / "host" / "9x" / "inc"
    include = winhid / "src" / "include"
    ps2 = winhid / "src" / "core" / "ps2"

    header = (common / "winapi.h").read_text(encoding="ascii")
    layout = (SRC / "rdculapr.inc").read_text(encoding="ascii")

    def equate(name):
        match = re.search(r"^%s[ \t]+equ[ \t]+(\S+)" % name, layout, re.M)
        if not match:
            fail("missing assembler constant " + name)
        return int(match[1], 0)

    for asm_name, c_name in (("PLAT_CB_SIZE", "WIN_CBSIZE"), ("WIN_RING_MIN_VERSION", "WIN_RING_MIN_VERSION")):
        if equate(asm_name) != int(number(header, c_name), 0):
            fail("%s does not match winapi.h's %s" % (asm_name, c_name))
    (obj / "rdchplat-layout.h").write_text("#define PLAT_CB_OPTS2 %d\n" % equate("PLAT_CB_OPTS2"),
                                           encoding="ascii")

    # the package ID the files of one build carry (rdculapm.inc)
    run(sys.executable, "-I", "-B", ROOT / "scripts" / "rdcu-package.py", "--out", obj)
    options = ["-D%s=%s" % (n, number(header, n)) for n in ("OPT_NOKBC", "OPT2_NOPS2", "OPT2_NOTP")]
    options.append("-DEVENT_RING")              # the core has the event ring (rdculapg.c)
    run(args.nasm, "-f", "bin", *options, "-I%s/" % SRC, "-I%s/" % obj, "-I%s/" % include,
        "-I%s/" % platinc,
        "-l", obj / "rdculap.lst", "-o", obj / "RDCULAP.SYS", SRC / "rdculap.asm")
    # INIT's first question, in a block smaller than the file
    run(sys.executable, "-I", "-B", ROOT / "tests" / "builtin-dos" / "initfits.py", "--nasm", args.nasm, "--obj", obj,
        *(x for o in options for x in ("--define", o[2:])), "--include", include, "--include", platinc)

    flags = ["-DRDCH_DOS_RESIDENT", "-DPS2_DOS9X", "-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-wx",
             "-we", "-zp4", "-ei", "-zm", "-DWH_PS2_HOST_SEND_ONCE"]
    flags += ["-DPS2_FAM_%s=1" % f for f in FAMILIES] + ["-DPS2_FAM_VMMOUSE=0"]
    flags += ["-I%s" % p for p in (SRC, obj, include, common, platform / "include", platinc,
                                   ps2 / "dos9x", ps2)]

    def cc(source, name, *extra):
        run(wcc, *flags, *extra, "-fo=%s" % (obj / (name + ".obj")), source)

    cc(SRC / "rdculapv.c", "rdculapv")
    cc(common / "winlib.c", "winlib")
    cc(winhid / "src" / "core" / "engine" / "dos9x" / "ptp.c", "ptp")
    cc(ps2 / "dos9x" / "kbc.c", "kbc", "-fi=%s" % (SRC / "rdculapo.h"))
    cc(ps2 / "dos9x" / "ps2tp.c", "ps2tp", "-os")
    cc(ps2 / "ps2.c", "ps2pad")
    cc(ps2 / "tpoint.c", "tpoint", "-os", "-oe=0")
    for unit in FAMILY_UNITS:
        cc(ps2 / (unit + ".c"), unit)
    cc(SRC / "rdculapg.c", "rdculapg")
    cc(SRC / "rdculapy.c", "rdculapy")
    cc(SRC / "rdculapd.c", "rdculapd", "-I%s" % (ROOT / "src" / "dos"))
    cc(SRC / "rdculaph.c", "rdculaph", "-os")
    cc(SRC / "rdculapk.c", "rdculapk")
    # the serial touch screen: the port and the feed here, the parser rdc-winhid's
    touch = ["-I%s" % (winhid / "src" / "core" / p) for p in ("touch/core", "store", "calib")]
    cc(SRC / "rdculapu.c", "rdculapu", "-os", *touch)
    cc(SRC / "rdculapt.c", "rdculapt", "-os", *touch)
    cc(winhid / "src" / "core" / "touch" / "core" / "twser.c", "twser", "-os", *touch)
    cc(winhid / "src" / "core" / "store" / "rdchcrc.c", "rdchcrc", "-os", *touch)
    # this repository's timer chip clock and arithmetic helpers: no C runtime is linked
    cc(ROOT / "src" / "dos" / "rdcupit.c", "rdcupit", "-DRDCU_PIT_MODEL")
    run(args.nasm, "-f", "obj", "-o", obj / "rdcuar32.obj", ROOT / "src" / "common" / "rdcuar32.asm")
    run(args.nasm, "-f", "obj", "-I%s/" % SRC, "-I%s/" % obj, "-o", obj / "rdculape.obj",
        SRC / "rdculape.asm")

    lines = ["format raw bin", "name RDCULAP.BIN", "option offset=0x80004000",
             "option nodefaultlibs, quiet, eliminate, start=_rdchcore_header, map=rdculap.map",
             "disable 1023",
             "order clname CODE segment _HDR clname DATA clname FILEEND clname BSS segment _BSSHEAD "
             "clname STACK clname ZZEND",
             "file " + ", ".join(name + ".obj" for name in LINK_ORDER)]
    (obj / "rdculap.lnk").write_text("\n".join(lines) + "\n", encoding="ascii")
    run(sys.executable, "-I", "-B", ROOT / "tests" / "builtin-dos" / "maptest.py")
    run(sys.executable, "-I", "-B", ROOT / "tests" / "builtin-dos" / "residenttest.py")
    run(sys.executable, "-B", ROOT / "tests" / "builtin-dos" / "package.py", "--nasm", args.nasm,
        "--work", obj / "package")
    run(sys.executable, "-B", ROOT / "tests" / "builtin-dos" / "fits.py", "--nasm", args.nasm,
        "--work", obj / "fits")
    run(sys.executable, "-B", winhid / "src" / "vxd" / "test" / "linkcheck.py", "--link", wlink,
        "@rdculap.lnk")
    run(sys.executable, "-B", ROOT / "scripts" / "check-builtin-map.py", obj / "rdculap.map")

    module(args, winhid, platform, obj, run, wcc, wlink)
    calibration(args, winhid, watcom, obj, run, wcc, wlink)
    platform_files(args, platform, obj, run, wcc, wlink)

    for name in OUTPUTS:
        folder = obj / "plat" / "vxd" if name == "PLAT.386" else obj / "plat" if name.startswith("PLAT") else obj
        shutil.copyfile(folder / name, out / name)
    print(", ".join("%s %d bytes" % (n, (out / n).stat().st_size) for n in OUTPUTS))


if __name__ == "__main__":
    main()
