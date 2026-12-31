#!/usr/bin/env python3
"""disttest.py - the host test of scripts/rdcu-dist.py (design record 0048,
sections 2, 10.4, 10.7 and 10.8; roadmap task 12.10).

  python -I -B tests/dist/disttest.py [--keep DIR]

In a temporary folder it makes a fake build's out/dos and out/win (small
fake binaries carrying one hand-over identity as scripts/rdcu-package.py
lays it out, the test programs and a test folder among them), a fake
rdc-usb-core checkout (a git repository of one commit with LICENSE,
rdcuqual/ and the four files of src/ the build of RDCUQUAL copies) and a
fake output of its build-rdcuqual.ps1. It assembles the download from
those and this repository's texts, with --zip, twice, and requires check
to pass with every comparison and the two archives to be the same bytes.

Then altered copies of the tree, each re-hashed into its SHA256.TXT and
RDCUDIST.TXT where the fault is not those lists themselves, must each fail
check with the line that names the fault, and altered builds must each be
refused, leaving nothing behind. The cases are listed in tests/README.md.

Exit 0 when every case comes out as expected, 1 on any surprise.
"""

import argparse
import contextlib
import hashlib
import importlib.util
import io
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent.parent
SPEC = importlib.util.spec_from_file_location("rdcu_dist", ROOT / "scripts" / "rdcu-dist.py")
dist = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(dist)
VERSION = dist.read_version(ROOT)
DOS = "3" * 40
real_package = dist.tree_package

CLASS = "1" * 40
CONTRACT = bytes((46, 0, 0, 0))
PACKAGE = bytes(range(0x40, 0x60))
failures = []


def expect(cond, what, text=""):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)
        if text:
            print(text)


def run(argv):
    """main(argv)'s status and what it printed."""
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = dist.main(argv)
    return rc, buf.getvalue()


def git(cwd, *args):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", "-c", "core.autocrlf=false",
                    *args], cwd=cwd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


CORE_FILES = {
    "LICENSE": b"Mozilla Public License Version 2.0\n==================================\n\nfake text\n",
    "rdcuqual/hardware-testing.md": b"# RDCUQUAL guide\n\nfake\n",
    "rdcuqual/QUALREP.BAT": b"@ECHO OFF\nREM fake\n",
    "rdcuqual/main.c": b"int main(void) { return 0; }\n",
    "src/xhci/xhci_pirq.c": b"/* fake */\n",
    "src/xhci/xhci_pirq.h": b"/* fake */\n",
    "src/xhci/xhci_types.h": b"/* fake */\n",
    "src/include/rdcutypes.h": b"/* fake */\n",
}


# A fake licence of the extender, spaced and broken as its own file is, with LF
# line ends; cases() gives its words' hash to the script.
EXTENDER = ("DOS/32 Advanced DOS Extender Software License\n=====\n\n"
            "Copyright (C) 1996-2006 by Narech K. All rights reserved.\n\n"
            "2.  Redistributions  in binary form  must reproduce the above copyright\n"
            "notice,  this  list of conditions and  the  following disclaimer in the\n"
            "documentation.\n\nTHIS  SOFTWARE AND DOCUMENTATION IS PROVIDED  \"AS IS\".\n"
            "EVEN IF\nADVISED OF THE POSSIBILITY OF SUCH DAMAGE.\n").encode("ascii")


def make_core(base):
    core = base / "core"
    for rel, data in CORE_FILES.items():
        (core / rel).parent.mkdir(parents=True, exist_ok=True)
        (core / rel).write_bytes(data)
    git(core, "init", "-q")
    git(core, "add", ".")
    git(core, "commit", "-q", "-m", "fake core")
    commit = subprocess.run(["git", "rev-parse", "HEAD"], cwd=core, check=True,
                            stdout=subprocess.PIPE).stdout.decode("ascii").strip()
    qual = base / "qualout"
    for rel, data in CORE_FILES.items():
        if rel != "LICENSE":
            (qual / rel).parent.mkdir(parents=True, exist_ok=True)
            (qual / rel).write_bytes(dist.crlf(data))
    (qual / "rdcuqual" / "rdcuqual.exe").write_bytes(qual_exe())
    (qual / "rdcuqual" / "rdcuqual.map").write_bytes(QUAL_MAP)
    (qual / "rdcuqual" / "main.obj").write_bytes(b"obj")
    return core, qual, commit


def shell(pins, package=PACKAGE):
    return b"MZ fake RDCUDOS.SYS " + dist.STAMP + CONTRACT + pins + package + b" end"


def core_image(pins):
    head = b"RDCI" + bytes(40) + CONTRACT + bytes(8) + pins + PACKAGE
    return head + b"fake core"


def vxd(pins, name, package=PACKAGE, module=None, tables=0x200):
    """An LE image whose resident name table names its module, as
    build-win386.py links it, then the identity. Its first page stands at tables: the
    loader's tables of a made file end early, a linked one's far in."""
    stem = name.split(".")[0]
    # the images with the bridge (record 0054) carry the plain images' module names
    stem = {"RDCUENHB": "RDCUENH", "RDCUW30B": "RDCUW30"}.get(stem, stem)
    module = (module or stem).ljust(8).encode("ascii")
    head = bytearray(0x104)
    head[:2] = b"MZ"
    struct.pack_into("<I", head, 0x3C, 0x40)
    head[0x40:0x44] = b"LE\0\0"
    struct.pack_into("<I", head, 0x40 + 0x58, 0xC4)
    struct.pack_into("<I", head, 0x40 + 0x80, tables)
    struct.pack_into("<I", head, 0x40 + 0x14, 1)                    # one page of one byte
    struct.pack_into("<I", head, 0x40 + 0x28, 0x1000)
    struct.pack_into("<I", head, 0x40 + 0x2C, 1)
    image = bytes(head) + bytes([len(module)]) + module + b"\0 " + pins + CONTRACT + b" " + package
    return image.ljust(tables + 1, b"\0")


# The fake programs that carry the C run-time library; more than one line's worth.
RUNTIME = {"RDCUINS.EXE", "RDCUUNI.EXE", "RDCUXFER.EXE", "RDCUWHL.EXE", "RDCUGRP.EXE"}
BUILT_AT = b"Dec 22 2026 13:42:52"
QUAL_MAP = ("Open Watcom Linker\r\nExecutable Image: rdcuqual.exe\r\n"
            "creating a DOS/32 Advanced DOS Extender (LE-style) executable\r\n\r\n"
            "BEGTEXT                CODE           AUTO           0001:00000000   00000010\r\n"
            "_TEXT                  CODE           AUTO           0001:00000010   00014b11\r\n"
            "_DATA                  DATA           DGROUP         0002:00000000   00052000\r\n"
            "STACK                  STACK          DGROUP         0002:000520b0   00010000\r\n"
            "\r\nEntry point address: 0001:00010798\r\n").encode("ascii")


def runtime(bits):
    """The Open Watcom C run-time library's line in a program."""
    return (b"!Open Watcom C/C++%d Run-Time system. Copyright (c) Open Watcom Contributors 2002-2026. "
            b"Portions Copyright (C) Sybase, Inc. 1988-2002.\0" % bits)


def qual_exe(built=BUILT_AT, code=b"code"):
    """A DOS/32A program with the LE header QUAL_MAP describes."""
    le = 0x80
    data = bytearray(le + 0xC4 + 48)
    data[:2] = b"MZ"
    data[8:20] = b" DOS/32A stb"
    data[le:le + 4] = b"LE\0\0"
    struct.pack_into("<II", data, le + 0x18, 1, 0x10798)
    struct.pack_into("<II", data, le + 0x40, 0xC4, 2)
    struct.pack_into("<I", data, le + 0xC4, 0x14B21)
    struct.pack_into("<I", data, le + 0xC4 + 24, 0x620B0)
    return bytes(data) + code + b"\0" + built + b"\0RDCUQUAL %s (build %s)" + runtime(32)


def make_build(base, commit):
    out = base / "out"
    pins = bytes.fromhex(commit + CLASS)
    for src in ("dos", "win"):
        (out / src).mkdir(parents=True)
    for _, src, name in dist.SHIPPED:
        if name == "RDCUSBD.INI":
            data = dist.crlf((ROOT / "src/dos/rdcusbd.ini").read_bytes())
        elif name == "RDCUDOS.SYS":
            data = shell(pins)
        elif name == "RDCUCORE.BIN":
            data = core_image(pins)
        elif name.endswith(".386"):
            data = vxd(pins, name)
        elif name.endswith(".INF"):
            data = b"[disks]\r\n"
        else:
            data = b"MZ fake " + name.encode("ascii") + (runtime(16) if name in RUNTIME else b"")
            if "dos/" + name in dist.MARKED:
                data += dist.MARK + PACKAGE
            if name in ("RDCUINS.EXE", "RDCUUNI.EXE"):
                data += f"\0{name[:7]} {VERSION}: \0".encode("ascii")
            if name == "SETUP.EXE":
                data += f"\0RDC USB Setup {VERSION}\0".encode("ascii")
        (out / src / name).write_bytes(data)
    for at, src, name in dist.STAGED:
        shutil.copy(out / src / name, out / at / name)
    (out / "dos" / "RDCUPT17.EXE").write_bytes(b"MZ test")
    (out / "win" / "RDCUCMT.EXE").write_bytes(b"MZ test")
    (out / "win" / "RDCUTIM.EXE").write_bytes(b"MZ test")
    (out / "dos" / "build.log").write_bytes(b"log\r\n")
    (out / "dos" / "build.ok").write_bytes(VERSION.encode("ascii") + b"\r\n")
    (out / "dos" / "test").mkdir()
    (out / "dos" / "test" / "TOOLTEST.EXE").write_bytes(b"MZ test")
    (out / "dos" / "test" / "RDCUSBD.INI").write_bytes(b";RdcUsbTestEject=1\r\n")
    (out / "dos" / "core.commit.built").write_bytes(commit.encode("ascii") + b"\r\n")
    (out / "dos" / "class.commit.built").write_bytes(CLASS.encode("ascii") + b"\r\n")
    return out


def relist(top, version):
    files = {}
    for path in top.rglob("*"):
        rel = path.relative_to(top).as_posix()
        if path.is_file() and rel not in (dist.SUMS, dist.DIST):
            files[rel] = path.read_bytes()
    files[dist.DIST] = dist.dist_text(version, files)
    (top / dist.DIST).write_bytes(files[dist.DIST])
    (top / dist.SUMS).write_bytes(dist.sums_text(files))


def script_outputs(text):
    """The files a build script names in its out/dos and out/win, as
    {(folder, name)}: the ones written there by name, and the arguments of a
    copy into out/dos. The programs of a list the script loops over are the
    caller's to look for."""
    found = set()
    for folder, name in re.findall(r"\$([DW])OUT[/\\]([A-Z0-9_]{1,8}\.[A-Z0-9]{1,3})\b", text, re.I):
        found.add(("dos" if folder.upper() == "D" else "win", name.upper()))
    for line in text.splitlines():
        if re.search(r'(?:"\$DOUT/"|-Destination \$DOUT)\s*$', line, re.I):
            found |= {("dos", n.upper()) for n in re.findall(r"[/\\]([A-Z0-9_]{1,8}\.[A-Z0-9]{1,3})\b", line, re.I)}
    return found | builtin_outputs(text)


def builtin_outputs(text):
    """The files made by the builds of the built-in part that a build script runs."""
    return {("dos", n) for script, names in builtin_made().items()
            if re.search(rf"[/\\]{re.escape(script)}\b", text) for n in names}


def list_problems(text):
    """Where a build script and rdcu-dist.py's lists disagree."""
    known = {(src, name) for _, src, name in dist.SHIPPED} | {(at, name) for at, _, name in dist.STAGED}
    made, built = script_outputs(text), builtin_outputs(text)
    out = [f"{f}/{n}: no list names it" for f, n in sorted(made - known)
           if n not in dist.TEST_PROGRAMS and n not in ("BUILD.LOG", "BUILD.OK", "CORE.COM", "CLASS.COM")]
    out += [f"{at}/{name}: the script does not copy it" for at, _, name in dist.STAGED if (at, name) not in made]
    out += [f"{src}/{name}: the script does not name it" for _, src, name in dist.SHIPPED
            if (src, name) not in built and not re.search(rf"\b{re.escape(name)}\b", text, re.I)]
    return out


def builtin_made(root=ROOT):
    """{script: the files it writes to out/dos} for the builds of the part for built-in
    devices: build-builtin.py's OUTPUTS, and every file build-builtin-386.py copies out."""
    spec = importlib.util.spec_from_file_location("build_builtin", root / "scripts" / "build-builtin.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    made = {"build-builtin.py": list(module.OUTPUTS)}
    other = root / "scripts" / "build-builtin-386.py"
    if other.is_file():
        made[other.name] = re.findall(r'out / "([A-Z0-9_]{1,8}\.[A-Z0-9]{1,3})"',
                                      other.read_text(encoding="ascii"))
    return made


def builtin_unlisted(shipped, root=ROOT):
    """The files of those builds that the download does not list."""
    listed = {name for _, _, name in shipped}
    return [name for names in builtin_made(root).values() for name in names if name not in listed]


# Files of the download's folders for Setup that its list of package files leaves out on purpose
NOT_IN_LIST = {
    "SETUP.EXE": "the window, run from the download",
    "RDCUDOX.SYS": "put beside the driver by an update or a removal in the window, and taken out again",
    "RDCUCOMM.DRV": "copied into Windows' SYSTEM folder where /COMM or the serial part asks for it",
    "RDCUCSV.EXE": "copied beside RDCUCOMM.DRV",
}


def setup_unlisted(shipped, setu=None, edit=None, dox=None):
    """The shipped programs and drivers that Setup does not install, does not know in its journal,
    or that RDCUDOX.SYS, which finishes a run in the window, does not know."""
    src = ROOT / "src" / "installer"
    read = {n: (src / n).read_text(encoding="ascii") for n in
            ("rdcusetu.c", "rdcuedit.c", "rdcudox.c", "rdcuedit.h", "rdcupkg.h")}
    names = dict(re.findall(r'^#define\s+(\w+)\s+"([A-Z0-9_]+\.[A-Z0-9]{1,3})"',
                            "\n".join(read[n] for n in ("rdcuedit.h", "rdcupkg.h", "rdcusetu.c")), re.M))

    def table(text, start):
        body = re.sub(r"/\*.*?\*/", "", text[text.index(start):], flags=re.S)
        body = body[body.index("{") + 1:body.index("};")]
        return {a or names.get(b, b) for a, b in re.findall(r'"([^"]+)"|\b([A-Z][A-Z0-9_]{2,})\b', body)}
    lists = (("rdcusetu.c: pkgfiles", table(setu or read["rdcusetu.c"], "pkgfiles[] = {")),
             ("rdcuedit.c: tx_any", table(edit or read["rdcuedit.c"], "tx_any[] = {")),
             ("rdcudox.c: fp_names", table(dox or read["rdcudox.c"], "fp_names[] = {")))
    out = []
    for name in sorted({n for _, _, n in shipped} - {"SETUP.EXE", "RDCUDOX.SYS"}):
        out += [f"{where} lacks {name}" for where, have in lists
                if name not in have and not (name in NOT_IN_LIST and "pkgfiles" in where)]
    return out


def setup_room(files):
    """Why Setup could not read the download's RDCUDIST.TXT, or None: its limits are
    DIST_MAX lines and DIST_BYTES bytes (src/installer/rdcupkg.h)."""
    header = (ROOT / "src/installer/rdcupkg.h").read_text(encoding="ascii")
    limit = {n: int(re.search(rf"^#define\s+{n}\s+(\d+)", header, re.M)[1])
             for n in ("DIST_MAX", "DIST_BYTES")}
    text = dist.dist_text(VERSION, files)
    count = text.count(b"\r\n") - 2
    if count > limit["DIST_MAX"] or len(text) > limit["DIST_BYTES"]:
        return f"{count} files in {len(text)} bytes, over {limit}"
    return None


def settings_missing(text=None):
    """The switches of the driver that SETTINGS.TXT does not name before Setup's part, and
    Setup's own that its part does not name."""
    if text is None:
        text = (ROOT / "src/dist/SETTINGS.TXT").read_text(encoding="ascii")
    driver, _, rest = text.partition("Setup: RDCUINS.EXE")
    own = rest.partition("The uninstaller:")[0]
    setup = (ROOT / "src/installer/rdcusetu.c").read_text(encoding="ascii")
    table = setup[setup.index("ini_switch dos_switches[]"):]
    names = re.findall(r'\{ "([A-Z0-9]+:?)"', table[:table.index("};")])
    shell = (ROOT / "src/dos/rdcudos.asm").read_text(encoding="ascii")
    names += re.findall(r"^\s+ini_flag\s+OPT2?_\w+,\s*(\w+)", shell, re.M)
    def absent(where, wanted):
        return [f"/{n}" for n in dict.fromkeys(wanted)
                if not re.search(rf"(?<![A-Za-z0-9]){re.escape('/' + n)}" +
                                 ("" if n.endswith(":") else r"(?![A-Za-z0-9])"), where, re.I)]
    mine = ["W:", "ALL", "NOWIN", "STD", "DOS", "WAPI", "COMM", "PLAIN", "PARTS:", "SHOW", "SET:", "O", "Y", "Q", "?"]
    return absent(driver, names) + ["Setup's " + n for n in absent(own, mine)]


def package_follows(rel):
    """1 where a change to rel changes the package ID of this tree's sources."""
    with tempfile.TemporaryDirectory(prefix="rdcupkgid") as tmp:
        other = Path(tmp) / "repo"
        for folder in ("src", "scripts", "candidate/winusb/buildtools"):
            shutil.copytree(ROOT / folder, other / folder, ignore=shutil.ignore_patterns("__pycache__"))
        before = real_package(other)
        with open(other / rel, "ab") as f:
            f.write(b"\r\n")
            f.write(b";x\r\n")
        return real_package(other) != before


def copy_repo(base, name, manual=None):
    """A repository of this one's texts and header, changed."""
    other = base / name
    for src in [s for _, s in dist.REPO_TEXTS] + ["src/installer/rdcuver.h", *dist.PINS]:
        (other / src).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(ROOT / src, other / src)
    if manual is not None:
        (other / "docs/using/manuals/DOS.TXT").write_bytes(manual)
    return other


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep", help="work in this new folder and keep it")
    args = ap.parse_args(argv)
    if args.keep:
        base = Path(args.keep).resolve()
        base.mkdir(parents=True, exist_ok=False)
        return cases(base)
    tmp = tempfile.mkdtemp(prefix="rdcudist")
    try:
        return cases(Path(tmp))
    finally:
        # git leaves its objects read-only, which Windows will not delete.
        def writable(func, path, exc):
            os.chmod(path, stat.S_IWRITE)
            func(path)
        if sys.version_info >= (3, 12):
            shutil.rmtree(tmp, onexc=writable)
        else:
            shutil.rmtree(tmp, onerror=writable)


def cases(base):
    # The rebuild of RDCUQUAL needs Open Watcom and PowerShell; here it is a
    # stand-in giving the same program with another build time, or the
    # program set in rebuilt["exe"].
    rebuilt = {"exe": qual_exe(b"Jan  1 2027 01:02:03"), "calls": 0}

    def fake_rebuild(core, commit, watcom, work):
        rebuilt["calls"] += 1
        return rebuilt["exe"]
    dist.rebuild_qual = fake_rebuild
    # the fake build is of no sources, and the tree under test may hold changes
    real_commit = dist.tree_commit
    dist.tree_commit = lambda repo: DOS
    dist.tree_package = lambda repo: PACKAGE.hex()
    readme = (ROOT / "src/dist/readme.txt").read_text(encoding="ascii")
    expect(("RDC USB for DOS and Windows 1 to 3  %s\n" % VERSION) in readme,
           "readme.txt's banner carries RDCU_PKG_VERSION")
    expect(settings_missing() == [], "SETTINGS.TXT names every switch of the driver and of Setup",
           "\n".join(settings_missing()))
    settings = (ROOT / "src/dist/SETTINGS.TXT").read_text(encoding="ascii")
    driver, mark, own = settings.partition("Setup: RDCUINS.EXE")
    expect(settings_missing(driver + mark + own.replace("/Y", "").replace("/Q", ""))[:2] == ["Setup's /Y", "Setup's /Q"],
           "Setup's /Y and /Q gone from its own part are missed, though named elsewhere")
    expect('".PSG"' in (ROOT / "tests/dos-host/distrun.py").read_text(encoding="ascii"),
           "the guest legs take a note left behind for a staged file")
    expect(package_follows("src/installer/OEMSETUP.INF") and package_follows("scripts/gen-memfig.py")
           and package_follows("scripts/mkcur.py") and package_follows("scripts/bootcrc.py")
           and package_follows("scripts/bin2h.py"), "the package ID follows what makes a shipped file's bytes")
    expect(not any("is not in this tree: not run" in (ROOT / "scripts" / n).read_text(encoding="ascii")
                   for n in ("build.ps1", "build.sh")), "the build scripts fail where a check is missing")
    expect(all("build.ok" in (ROOT / "scripts" / n).read_text(encoding="ascii")
               for n in ("build.ps1", "build.sh")), "the build scripts mark a finished build")
    version = dist.read_version(ROOT)
    core, qual, commit = make_core(base)
    out = make_build(base, commit)
    licence = base / dist.EXTENDER_SOURCE
    licence.parent.mkdir()
    licence.write_bytes(EXTENDER)
    real_words = dist.EXTENDER_WORDS
    expect(re.fullmatch(r"[0-9a-f]{64}", real_words) is not None
           and dist.licence_problem(EXTENDER) is not None, "only the extender's own licence is taken")
    dist.EXTENDER_WORDS = hashlib.sha256(b" ".join(EXTENDER.split())).hexdigest()
    common = ["--repo", str(ROOT), "--build", str(out), "--core", str(core), "--watcom", str(base)]
    full = ["--build", str(out), "--core", str(core), "--qual", str(qual)]

    rc, text = run(["build", *common, "--qual", str(qual), "--out", str(base / "a"), "--zip"])
    expect(rc == 0 and rebuilt["calls"] == 1, "build with --qual and --zip, RDCUQUAL rebuilt", text)
    if rc:
        return 1
    good = base / "a" / f"{dist.PREFIX}{version}"
    expect(sorted(p.name for p in (base / "a").iterdir()) == [good.name, good.name + ".zip"],
           "build leaves the tree and the archive and nothing else")
    rc, text = run(["check", str(good), *full])
    expect(rc == 0 and text.strip().endswith("OK") and text.count("SKIPPED:") == 1
           and "against a rebuild" in text,
           "check passes on the assembled tree with every comparison but the rebuild", text)
    rc, text = run(["check", str(good)])
    expect(rc == 0 and text.count("SKIPPED:") == 4, "check without its options names four skipped comparisons", text)
    rc, text = run(["check", str(good), *full, "--rebuild-qual", "--watcom", str(base)])
    expect(rc == 0 and "SKIPPED" not in text and rebuilt["calls"] == 2, "check --rebuild-qual passes", text)
    rebuilt["exe"] = qual_exe(code=b"other code")
    rc, text = run(["check", str(good), *full, "--rebuild-qual", "--watcom", str(base)])
    expect(rc == 1 and "not the program rdc-usb-core's build makes" in text,
           "check --rebuild-qual fails a program its rebuild does not give", text)
    rebuilt["exe"] = qual_exe(b"Jan  1 2027 01:02:03")
    expect(not (good / "dos" / "RDCUPT17.EXE").exists()
           and not (good / "dos" / "RDCUCMT.EXE").exists()
           and not (good / "dos" / "test").exists(), "no test program and no test folder shipped")
    expect((good / "tools" / "QUALREP.BAT").read_bytes() == b"@ECHO OFF\r\nREM fake\r\n",
           "tools/QUALREP.BAT taken from the build of RDCUQUAL")
    expect((good / dist.CORE_LICENSE).read_bytes() == dist.crlf(CORE_FILES["LICENSE"]),
           "LICENSE-core.txt is the core commit's LICENSE with CRLF")
    notice = (good / dist.NOTICE).read_text(encoding="ascii")
    expect(commit in notice and CLASS in notice and DOS in notice and "DOS/32 Advanced DOS Extender" in notice,
           "NOTICE.TXT names the three commits built and the extender")
    expect((good / "tools" / "DOS32A.TXT").read_bytes() == dist.crlf(EXTENDER)
           and "tools\\DOS32A.TXT" in notice,
           "tools/DOS32A.TXT is Open Watcom's licence of the extender with CRLF, and NOTICE.TXT names it")
    part = notice[notice.find("These programs contain parts"):]
    expect("  dos\\    RDCUGRP.EXE RDCUINS.EXE RDCUUNI.EXE RDCUWHL.EXE\n          RDCUXFER.EXE\n"
           "  tools\\  RDCUQUAL.EXE\n" in part and dist.RUNTIME_URL in part
           and "Sybase Open\nWatcom Public License" in part and "RDCUCD.SYS" not in part,
           "NOTICE.TXT names each program with the C run-time library, no other, and where its source is", part)
    listing = (good / "dos" / "RDCUDIST.TXT").read_bytes()
    lines = listing.split(b"\r\n")
    body = listing[:listing.rfind(b"END ")]
    expect(lines[0] == f"RDCUDIST 1 {version}".encode("ascii")
           and lines[-2] == b"END %d %08X" % (len(lines) - 3, zlib.crc32(body))
           and b"WIN1-3 RDCUENH.386 " in listing and b"DOS RDCUDIST.TXT" not in listing,
           "RDCUDIST.TXT: version line, one line a file, END with count and CRC-32")
    rc, text = run(["build", *common, "--qual", str(qual), "--out", str(base / "b"), "--zip"])
    za = (base / "a" / f"{dist.PREFIX}{version}.zip").read_bytes()
    zb = (base / "b" / f"{dist.PREFIX}{version}.zip").read_bytes()
    expect(rc == 0 and za == zb, "two builds give the same archive bytes")
    rc, text = run(["build", *common, "--qual", str(qual), "--out", str(base / "a")])
    expect(rc == 1 and "already there" in text, "build refuses a tree already there")
    (base / "z").mkdir()
    (base / "z" / f"{dist.PREFIX}{version}.zip").write_bytes(b"keep")
    rc, text = run(["build", *common, "--qual", str(qual), "--out", str(base / "z"), "--zip"])
    expect(rc == 1 and "already there" in text
           and (base / "z" / f"{dist.PREFIX}{version}.zip").read_bytes() == b"keep"
           and len(list((base / "z").iterdir())) == 1, "build refuses an archive already there and keeps it")

    work = base / "alt"

    def altered(name, change, want, listed=True, extra=()):
        top = work / name / good.name
        shutil.copytree(good, top)
        change(top)
        if listed:
            relist(top, version)
        rc, text = run(["check", str(top), *full, *extra])
        expect(rc == 1 and want in text, f"altered {name}: check fails with \"{want}\"", text)

    def put(rel, data):
        return lambda t: (t / rel).write_bytes(data)

    altered("missing", lambda t: (t / "dos" / "RDCUCD.SYS").unlink(), "dos/RDCUCD.SYS: missing")
    altered("extra", put("dos/RDCUEXTR.EXE", b"MZ"), "dos/RDCUEXTR.EXE: not a file of the download")
    altered("hash", put("dos/RDCUWHL.EXE", b"MZ changed"), "dos/RDCUWHL.EXE: its SHA-256 is not the one",
            listed=False)
    altered("distlist", put("dos/RDCUWHL.EXE", b"MZ changed"), "dos/RDCUDIST.TXT: not the list", listed=False)
    altered("unlisted", lambda t: (t / "dos" / "RDCUMIX.EXE").unlink(),
            "SHA256.TXT: lists dos/RDCUMIX.EXE, which is not there", listed=False)
    altered("lf", lambda t: (t / "SETTINGS.TXT").write_bytes(
        (t / "SETTINGS.TXT").read_bytes().replace(b"\r\n", b"\n")), "SETTINGS.TXT: a line end is not CRLF")
    altered("lower", lambda t: os.rename(t / "dos" / "RDCUCD.SYS", t / "dos" / "rdcucd.sys"),
            "dos/rdcucd.sys: the name is not upper-case 8.3")
    altered("long", lambda t: os.rename(t / "dos" / "RDCUCD.SYS", t / "dos" / "RDCUCDROM.SYS"),
            "dos/RDCUCDROM.SYS: the name is not upper-case 8.3")
    shutil.copytree(good, work / "version" / f"{dist.PREFIX}0.1.0.1")
    rc, text = run(["check", str(work / "version" / f"{dist.PREFIX}0.1.0.1")])
    expect(rc == 1 and f"the folder is not {dist.PREFIX}{version}" in text,
           "altered version: a folder named for another version fails")
    altered("testprog", put("dos/RDCUPT17.EXE", b"MZ test"), "dos/RDCUPT17.EXE: a test program, never shipped")
    altered("testprog2", put("dos/RDCUTIM.EXE", b"MZ test"), "dos/RDCUTIM.EXE: a test program, never shipped")
    altered("stateini", put("dos/RDCUINS.INI", b"[RdcUsbSetup]\r\nRdcUsbSetupVersion=0.1.0.0\r\n"),
            "dos/RDCUINS.INI: written by Setup at run time, never shipped")
    altered("statelog", put("dos/RDCUINS.LOG", b"RDCUINS 0.1.0.0\r\n"), "dos/RDCUINS.LOG: written by Setup at run time, never shipped")

    def test_folder(t):
        (t / "dos" / "TEST").mkdir()
        (t / "dos" / "TEST" / "TOOLTEST.EXE").write_bytes(b"MZ test")
    altered("testdir", test_folder, "dos/TEST/: a folder the download does not have")
    altered("testkey", put("dos/RDCUSBD.INI", b"[RdcUsb]\r\n;RdcUsbTestEject=1\r\n"),
            "dos/RDCUSBD.INI: holds a test build's key")
    altered("ini", put("dos/RDCUSBD.INI", b"[RdcUsb]\r\nRdcUsbDosPoolKB=4000\r\n"),
            "dos/RDCUSBD.INI: not src/dos/rdcusbd.ini of the repository")
    altered("manual", put("MANUALS/DOS.TXT", b"x" * (dist.MANUAL_LIMIT - 2) + b"\r\n"),
            f"MANUALS/DOS.TXT: {dist.MANUAL_LIMIT} bytes, not under {dist.MANUAL_LIMIT}")
    altered("readme", put("readme.txt", b"other\r\n"), "readme.txt: not src/dist/readme.txt of the repository")
    altered("empty", put("dos/RDCUDOS.SYS", b""), "dos/RDCUDOS.SYS: empty")
    altered("payload", put("dos/RDCUTRDO.EXE", b"MZ other"), "dos/RDCUTRDO.EXE: not the build's RDCUTRDO.EXE")
    altered("notice", lambda t: (t / dist.NOTICE).write_bytes(
        (t / dist.NOTICE).read_bytes().replace(commit.encode("ascii"), b"0" * 40)),
        "NOTICE.TXT: not the notice of the commits the images carry")
    lacks = "NOTICE.TXT: lacks the paragraph on the Open Watcom run-time library for "

    def cut_notice(t):
        data = (t / dist.NOTICE).read_bytes()
        start = data.index(b"\r\nThese programs contain parts")
        (t / dist.NOTICE).write_bytes(data[:start] + data[data.index(b"-v2\r\n", start) + 5:])
    altered("noruntime", cut_notice, lacks)
    altered("runtimename", lambda t: (t / dist.NOTICE).write_bytes(
        (t / dist.NOTICE).read_bytes().replace(b"RDCUWHL.EXE", b"RDCUMIX.EXE")), lacks)
    altered("runtimemore", put("dos/RDCUMIX.EXE", b"MZ" + runtime(16)), lacks)
    altered("nonvmelicence", lambda t: (t / dist.NVME_LICENSE).unlink(), "LICENSE-nvme.txt: missing")
    for n, line in enumerate(dist.NVME_LINES):
        altered(f"nvmeline{n}", lambda t, line=line: (t / dist.NVME_LICENSE).write_bytes(
            (t / dist.NVME_LICENSE).read_bytes().replace(line, b"")),
            f"LICENSE-nvme.txt: lacks \"{line.decode('ascii')}\"")
    altered("licence", put(dist.CORE_LICENSE, b"Mozilla Public License Version 2.0\r\n"),
            "LICENSE-core.txt: not rdc-usb-core's LICENSE at")
    altered("guide", put("tools/RDCUQUAL.TXT", b"# RDCUQUAL guide\r\n\r\nchanged\r\n"),
            "tools/RDCUQUAL.TXT: not rdcuqual/hardware-testing.md of rdc-usb-core at")
    altered("qualexe", put("tools/RDCUQUAL.EXE", b"MZ other"),
            "tools/RDCUQUAL.EXE: not the program of the build of RDCUQUAL")
    altered("del", put("tools/RDCUQUAL.TXT", b"# RDCUQUAL guide\x7f\r\n"), "tools/RDCUQUAL.TXT: byte 0x7f")
    altered("draft", put("dos/OEMSETUP.INF", b"; RDCUDOS (draft)\r\n"), "dos/OEMSETUP.INF: holds \"(draft)\"")
    altered("nonascii", put("dos/OEMSETUP.INF", b"[disks]\xe9\r\n"), "dos/OEMSETUP.INF: byte 0xe9")
    altered("nolicence", lambda t: (t / "tools" / "DOS32A.TXT").unlink(), "tools/DOS32A.TXT: missing")
    altered("emptylicence", put("tools/DOS32A.TXT", b""), "tools/DOS32A.TXT: empty")
    altered("blanklicence", put("tools/DOS32A.TXT", b"\r\n"), "tools/DOS32A.TXT: empty")
    altered("cutlicence", put("tools/DOS32A.TXT", dist.crlf(EXTENDER.replace(b"must reproduce", b"may reproduce"))),
            "tools/DOS32A.TXT: not the DOS/32A extender's licence")
    altered("otherlicence", put("tools/DOS32A.TXT", dist.crlf(EXTENDER) + b"More.\r\n"),
            "tools/DOS32A.TXT: not the DOS/32A extender's licence")
    altered("noqual", lambda t: shutil.rmtree(t / "tools"), "tools/RDCUQUAL.EXE: missing")
    pins = bytes.fromhex(commit + CLASS)
    other = bytes(range(0x60, 0x80))
    altered("linked", put("win1-3/RDCUW30.386", vxd(pins, "RDCUW30.386", tables=0x9000)),
            "win1-3/RDCUW30.386: linked, not made to relocate itself")
    altered("linkedbt", put("win1-3/RDCUENHB.386", vxd(pins, "RDCUENHB.386", tables=0x9000)),
            "win1-3/RDCUENHB.386: linked, not made to relocate itself")
    altered("notables", put("win1-3/RDCUW30.386", vxd(pins, "RDCUW30.386", tables=0)),
            "win1-3/RDCUW30.386: linked, not made to relocate itself")
    altered("cut", put("win1-3/RDCUW30.386", vxd(pins, "RDCUW30.386")[:-1]),
            "win1-3/RDCUW30.386: shorter than its pages")
    altered("mixed", put("win1-3/RDCUW30.386", vxd(pins, "RDCUW30.386", other)),
            "win1-3/RDCUW30.386: its package ID, pins or contract are not RDCUDOS.SYS's")
    def swap(t):
        enh, w30 = (t / "win1-3" / "RDCUENH.386").read_bytes(), (t / "win1-3" / "RDCUW30.386").read_bytes()
        (t / "win1-3" / "RDCUENH.386").write_bytes(w30)
        (t / "win1-3" / "RDCUW30.386").write_bytes(enh)
    altered("swap", swap, "win1-3/RDCUENH.386: its module is RDCUW30, not RDCUENH")
    altered("corebin", put("dos/RDCUCORE.BIN", b"RDCI" + bytes(200)),
            "dos/RDCUCORE.BIN: its pins, contract or package ID are not RDCUDOS.SYS's")

    # The version in rdcuver.h against the folder.
    repo2 = copy_repo(base, "repo2")
    hdr = (ROOT / "src" / "installer" / "rdcuver.h").read_bytes()
    (repo2 / "src" / "installer" / "rdcuver.h").write_bytes(
        hdr.replace(f'"{version}"'.encode("ascii"), b'"0.1.2.1"').replace(b"RDCU_PKG_V4 0", b"RDCU_PKG_V4 1"))
    rc, text = run(["check", str(good), "--repo", str(repo2)])
    expect(rc == 1 and f"the folder is not {dist.PREFIX}0.1.2.1" in text,
           "altered rdcuver.h: the tree of another version fails")
    (repo2 / "src" / "installer" / "rdcuver.h").write_bytes(hdr.replace(b"RDCU_PKG_V2 1", b"RDCU_PKG_V2 2"))
    rc, text = run(["check", str(good), "--repo", str(repo2)])
    expect(rc == 1 and "does not agree" in text, "altered rdcuver.h: a number not the string's fails")

    # Builds that must be refused, each leaving its output folder empty.
    def refused(name, want, argv=None, repo=ROOT):
        target = base / "refused" / name
        target.mkdir(parents=True)
        argv = argv if argv is not None else ["--qual", str(qual), "--zip"]
        rc, text = run(["build", "--repo", str(repo), "--build", str(out), "--core", str(core),
                        "--watcom", str(base), *argv, "--out", str(target)])
        left = list(target.iterdir())
        expect(rc == 1 and want in text and not left, f"build {name}: refused with \"{want}\", nothing left", text)

    altered("screenshot", put("MANUALS/DOS.TXT", b"[screenshot: x]\r\n"),
            "MANUALS/DOS.TXT: holds a screenshot placeholder")
    mark = out / "dos" / "build.ok"
    keep = mark.read_bytes()
    mark.unlink()
    rc, text = run(["check", str(good), *full])
    expect(rc == 1 and "the build did not finish" in text, "check --build: an unfinished build is said", text)
    mark.write_bytes(keep)
    dist.tree_commit = lambda repo: "4" * 40
    rc, text = run(["check", str(good), *full])
    expect(rc == 1 and "this repository is at " + "4" * 40 in text, "check: another commit is named", text)
    dist.tree_commit = lambda repo: DOS
    refused("noqual", "--qual is required", argv=[])
    mark = out / "dos" / "build.ok"
    keep = mark.read_bytes()
    mark.unlink()
    refused("unfinished", "the build did not finish")
    mark.write_bytes(b"0.0.9.0\r\n")
    refused("oldmark", "the build that finished is of 0.0.9.0")
    mark.write_bytes(keep)
    setup = out / "dos" / "RDCUINS.EXE"
    keep = setup.read_bytes()
    setup.write_bytes(keep.replace(VERSION.encode("ascii"), b"0.0.9.0"))
    refused("oldsetup", "dos/RDCUINS.EXE: not built as version")
    setup.write_bytes(keep)
    dist.tree_package = lambda repo: "0" * 64
    refused("othertree", "built from other sources")
    dist.tree_package = lambda repo: PACKAGE.hex()
    dist.tree_commit = real_commit
    refused("nocommit", "git", repo=copy_repo(base, "repo3"))
    dist.tree_commit = lambda repo: DOS
    (out / "win" / "RDCUNEW.EXE").write_bytes(b"MZ")
    refused("unlisted", "a build output no list names")
    (out / "win" / "RDCUNEW.EXE").unlink()
    (out / "dos" / "RDCUDOS.SYS").rename(out / "dos" / "RDCUDOS.SY_")
    refused("stray", "RDCUDOS.SY_: a build output no list names")
    (out / "dos" / "RDCUDOS.SY_").unlink()
    refused("nodos", "RDCUDOS.SYS: required and not built")
    (out / "dos" / "RDCUDOS.SYS").write_bytes(shell(pins))
    keep = (out / "win" / "RDCUENH.386").read_bytes()
    (out / "win" / "RDCUENH.386").write_bytes(vxd(pins, "RDCUENH.386", other))
    refused("mixed", "win1-3/RDCUENH.386: its package ID, pins or contract are not RDCUDOS.SYS's")
    (out / "win" / "RDCUENH.386").write_bytes(keep)
    (out / "dos" / "class.commit.built").write_bytes(b"2" * 40 + b"\r\n")
    refused("pins", "its pins are not those of core.commit.built")
    (out / "dos" / "class.commit.built").write_bytes(CLASS.encode("ascii") + b"\r\n")
    keep = (out / "dos" / "RDCUSBD.INI").read_bytes()
    (out / "dos" / "RDCUSBD.INI").write_bytes(b"[RdcUsb]\r\n")
    refused("ini", "RDCUSBD.INI: the build's is not src/dos/rdcusbd.ini")
    (out / "dos" / "RDCUSBD.INI").write_bytes(keep)
    guide = qual / "rdcuqual" / "hardware-testing.md"
    keep = guide.read_bytes()
    guide.write_bytes(keep + b"changed\r\n")
    refused("guide", "not rdcuqual/hardware-testing.md of rdc-usb-core at")
    guide.write_bytes(keep)
    source = qual / "src" / "xhci" / "xhci_pirq.c"
    keep = source.read_bytes()
    source.write_bytes(b"/* other */\r\n")
    refused("source", "not src/xhci/xhci_pirq.c of rdc-usb-core at")
    source.write_bytes(keep)
    (qual / "rdcuqual" / "rdcuqual.map").unlink()
    refused("nomap", "rdcuqual.map: not there")
    (qual / "rdcuqual" / "rdcuqual.map").write_bytes(QUAL_MAP)
    exe = qual / "rdcuqual" / "rdcuqual.exe"
    exe.write_bytes(b"MZ unrelated placeholder")
    refused("placeholder", "rdcuqual.exe: it is not a DOS/32A program with an LE header")
    exe.write_bytes(qual_exe().replace(BUILT_AT, bytes(len(BUILT_AT))))
    refused("nobuildtime", "rdcuqual.exe: it does not carry one build time")
    data = bytearray(qual_exe())
    struct.pack_into("<I", data, 0x80 + 0xC4, 0x14B22)
    exe.write_bytes(bytes(data))
    refused("objects", "rdcuqual.exe: its objects are not those of its map")
    data = bytearray(qual_exe())
    struct.pack_into("<I", data, 0x80 + 0x1C, 0x10799)
    exe.write_bytes(bytes(data))
    refused("entry", "rdcuqual.exe: its entry point is not its map's")
    exe.write_bytes(qual_exe())
    (qual / "rdcuqual" / "rdcuqual.map").write_bytes(b"map\r\n")
    refused("badmap", "its map is not the linker's map of rdcuqual.exe")
    (qual / "rdcuqual" / "rdcuqual.map").write_bytes(QUAL_MAP)
    rebuilt["exe"] = qual_exe(code=b"other code")
    refused("rebuild", "not the program rdc-usb-core's build makes at")
    rebuilt["exe"] = qual_exe(b"Jan  1 2027 01:02:03")
    # RDCUQUAL.EXE never goes without the extender's licence, rebuilt or not.
    licence.unlink()
    refused("nolicence", "the DOS/32A extender's licence, which must go with RDCUQUAL.EXE, cannot be read")
    refused("nolicence-map", "the DOS/32A extender's licence, which must go with RDCUQUAL.EXE, cannot be read",
            argv=["--qual", str(qual), "--no-rebuild-qual"])
    licence.write_bytes(b"")
    refused("emptylicence", "license.d32: empty")
    licence.write_bytes(b"Another licence\n")
    refused("otherlicence", "license.d32: not the DOS/32A extender's licence")
    licence.write_bytes(EXTENDER)
    calls = rebuilt["calls"]
    target = base / "norebuild"
    rc, text = run(["build", *common, "--qual", str(qual), "--no-rebuild-qual", "--out", str(target)])
    expect(rc == 0 and rebuilt["calls"] == calls and "held to its build's map, not rebuilt" in text,
           "build --no-rebuild-qual holds RDCUQUAL to its map and says so", text)
    target = base / "norebuild-zip"
    rc, text = run(["build", *common, "--qual", str(qual), "--no-rebuild-qual", "--zip", "--out", str(target)])
    expect(rc == 1 and "cannot make a download" in text and not (target.exists() and any(target.iterdir())),
           "build --no-rebuild-qual --zip is refused: its notice would claim more than was checked", text)
    rc, text = run(["check", str(good), "--repo", str(ROOT), "--rebuild-qual", "--watcom", str(base)])
    expect(rc == 1 and "needs --core" in text, "check --rebuild-qual without --core is refused", text)
    os.environ.pop("RDCU_WATCOM", None)
    saved = os.environ.pop("WATCOM", None)
    target = base / "refused" / "nowatcom"
    target.mkdir(parents=True)
    rc, text = run(["build", "--repo", str(copy_repo(base, "repo5")), "--build", str(out), "--core", str(core),
                    "--qual", str(qual), "--out", str(target)])
    expect(rc == 1 and "needs Open Watcom" in text, "build without Open Watcom and without --no-rebuild-qual is refused", text)
    if saved is not None:
        os.environ["WATCOM"] = saved
    (out / "win" / "RDCUENH.386").write_bytes(vxd(pins, "RDCUW30.386"))
    (out / "win" / "RDCUW30.386").write_bytes(vxd(pins, "RDCUENH.386"))
    refused("swap", "win1-3/RDCUENH.386: its module is RDCUW30, not RDCUENH")
    (out / "win" / "RDCUENH.386").write_bytes(vxd(pins, "RDCUENH.386"))
    (out / "win" / "RDCUW30.386").write_bytes(vxd(pins, "RDCUW30.386"))

    # A publication that fails part way on a file system without hard links
    # leaves no part of the archive and nothing else.
    real_link, real_copy = dist.os.link, dist.copy_bytes

    def no_link(src, dst):
        raise OSError("hard links not supported")

    real_rename, real_replace = dist.os.rename, dist.os.replace
    def full_disk(*args):
        raise OSError(28, "No space left on device")
    dist.os.link, dist.os.rename, dist.os.replace = no_link, full_disk, full_disk
    try:
        refused("diskfull", "No space left on device")
        dist.os.rename, dist.os.replace = real_rename, real_replace
        target = base / "nolink"
        rc, text = run(["build", *common, "--qual", str(qual), "--out", str(target), "--zip"])
        expect(rc == 0 and (target / f"{dist.PREFIX}{version}.zip").read_bytes() == za,
               "without hard links the archive is published whole by a rename, the same bytes", text)
    finally:
        dist.os.link, dist.copy_bytes = real_link, real_copy
        dist.os.rename, dist.os.replace = real_rename, real_replace
    big = copy_repo(base, "repo3", manual=b"x" * (dist.MANUAL_LIMIT - 2) + b"\r\n")
    refused("checkfails", "the assembled tree fails its check", repo=big)

    # The communications driver and its helper: the files of out/win are
    # shipped, and the copies both builds stage in out/dos must be theirs.
    expect((good / "dos" / "RDCUCSV.EXE").read_bytes() == (out / "win" / "RDCUCSV.EXE").read_bytes()
           and (good / "dos" / "RDCUCOMM.DRV").read_bytes() == (out / "win" / "RDCUCOMM.DRV").read_bytes(),
           "RDCUCOMM.DRV and RDCUCSV.EXE are shipped in dos/ from a build that has them in both folders")
    altered("nohelper", lambda t: (t / "dos" / "RDCUCSV.EXE").unlink(), "dos/RDCUCSV.EXE: missing")
    for src, name in [(src, name) for _, src, name in dist.STAGED] + [(at, name) for at, _, name in dist.STAGED]:
        path = out / src / name
        keep = path.read_bytes()
        path.unlink()
        refused(f"no-{src}-{name[:-4]}", f"{name}: required and not built")
        path.write_bytes(keep + b" other")
        refused(f"other-{src}-{name[:-4]}", f"which it is a copy of")
        path.write_bytes(keep)

    # Every built driver file is a file of the download: what the two builds of the part for
    # built-in devices write is held to SHIPPED, and each file left out must be caught.
    missed = builtin_unlisted(dist.SHIPPED)
    expect(not missed, "every file the built-in part's builds write is a file of the download",
           " ".join(missed))
    for name in ("RDCULAP.SYS", "RDCULAP.BIN", "RDCULAPI.MOD", "RDCULAPC.EXE", "PLATDRV.SYS",
                 "PLATCORE.BIN", "PLAT.386"):
        left = [entry for entry in dist.SHIPPED if entry[2] != name]
        expect(builtin_unlisted(left) == [name], f"altered list without {name}: caught")
        refused_tree = f"no-{name.replace('.', '-')}"
        altered(refused_tree, lambda t, n=name: (t / "dos" / n).unlink(), f"dos/{name}: missing")
        path = out / "dos" / name
        keep = path.read_bytes()
        path.unlink()
        refused("unbuilt-" + name.replace(".", "-"), f"{name}: required and not built")
        path.write_bytes(keep)
    for rel in dist.MARKED:
        name = rel.rsplit("/", 1)[-1]
        path = out / rel
        keep = path.read_bytes()
        for how, data in (("other-id", keep.replace(PACKAGE, bytes(32))),
                          ("no-mark", keep.replace(dist.MARK, b"")),
                          ("twice", keep + dist.MARK + bytes(32))):
            path.write_bytes(data)
            refused(f"{how}-{name.replace('.', '-')}", f"{rel}: its package ID is not RDCUDOS.SYS's")
        path.write_bytes(keep)
        altered("mixed-" + name.replace(".", "-"),
                lambda t, r=rel: (t / r).write_bytes((t / r).read_bytes().replace(PACKAGE, bytes(32))),
                f"{rel}: its package ID is not RDCUDOS.SYS's")
    # Every program and driver of the download is one Setup installs, or is left out on purpose
    missed = setup_unlisted(dist.SHIPPED)
    expect(not missed, "every shipped file is in Setup's lists or left out on purpose", "\n".join(missed))
    src = ROOT / "src" / "installer"
    for arg, name, old in (("setu", "rdcusetu.c", '    { "RDCULAP.386", 0 },'),
                           ("edit", "rdcuedit.c", ' "RDCULAP.386",'),
                           ("dox", "rdcudox.c", '    { "RDCULAP.386", FK_DIR },')):
        text = (src / name).read_text(encoding="ascii")
        why = setup_unlisted(dist.SHIPPED, **{arg: text.replace(old, "")})
        expect(text.count(old) == 1 and len(why) == 1 and why[0].endswith("lacks RDCULAP.386"),
               f"altered {name} without RDCULAP.386: caught", "\n".join(why))
    why = setup_unlisted(dist.SHIPPED + [("dos", "dos", "RDCUNEW.EXE")])
    expect(len(why) == 3, "a new shipped file in none of Setup's lists is caught", "\n".join(why))
    # What a fake VxD build writes is caught the same way until the list has it.
    fake = base / "vxd-root"
    (fake / "scripts").mkdir(parents=True)
    shutil.copy(ROOT / "scripts/build-builtin.py", fake / "scripts")
    (fake / "scripts/build-builtin-386.py").write_text(
        'shutil.copyfile(obj / "RDCULAP.386", out / "RDCULAP.386")\n', encoding="ascii")
    without = [entry for entry in dist.SHIPPED if entry[2] != "RDCULAP.386"]
    expect(builtin_unlisted(without, fake) == ["RDCULAP.386"], "a VxD built and not listed is caught")
    have = {dist.placed(d, n): b"x" for d, _, n in dist.SHIPPED}
    have.update({rel: b"x" for rel, _ in dist.REPO_TEXTS})
    have.setdefault("dos/RDCULAP.386", b"x")
    expect(setup_room(have) is None, "Setup can read the list with every file in it",
           str(setup_room(have)))
    many = dict(have, **{f"dos/X{i:03}.BIN": b"x" for i in range(64)})
    expect(setup_room(many) is not None, "altered list too long for Setup: caught")

    # The lists against both build scripts, then against altered copies.
    for rel in ("scripts/build.sh", "scripts/build.ps1"):
        text = (ROOT / rel).read_text(encoding="ascii")
        why = list_problems(text)
        expect(not why, f"{rel}: every output it names is in a list, and every listed one is made", "\n".join(why))
        var = "$DOUT/" if rel.endswith(".sh") else "$DOut\\"
        for name, change, want in (
                ("a new output", lambda s: s + f'\nname {var}RDCUNEW.EXE\n', "dos/RDCUNEW.EXE: no list names it"),
                ("the staged copies gone", lambda s: "\n".join(
                    l for l in s.splitlines() if not re.search(r'("\$DOUT/"|-Destination \$DOUT)\s*$', l, re.I)),
                 "dos/RDCUCSV.EXE: the script does not copy it"),
                ("a shipped file not made", lambda s: s.replace("RDCUXFER.EXE", ""),
                 "dos/RDCUXFER.EXE: the script does not name it"),
                ("the built-in part not built", lambda s: s.replace("build-builtin.py", "other.py"),
                 "dos/RDCULAP.SYS: the script does not name it")):
            why = list_problems(change(text))
            expect(want in why, f"altered {rel}, {name}: \"{want}\"", "\n".join(why))

    # --no-qual: built, reported, and refused by check unless allowed.
    rc, text = run(["build", *common, "--no-qual", "--out", str(base / "h")])
    expect(rc == 0 and "NOTE: tools/ is not there" in text, "build with --no-qual says tools/ is left out", text)
    tree = base / "h" / good.name
    rc, text = run(["check", str(tree)])
    expect(rc == 1 and "tools/RDCUQUAL.EXE: missing" in text, "check fails a --no-qual tree")
    rc, text = run(["check", str(tree), "--allow-no-qual"])
    expect(rc == 0 and "NOTE: tools/ is not there" in text, "check --allow-no-qual passes it and says so")

    print(f"disttest: {len(failures)} surprise(s)" if failures else "disttest: all cases as expected")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
