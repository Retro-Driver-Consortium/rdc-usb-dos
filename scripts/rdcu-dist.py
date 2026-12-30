#!/usr/bin/env python3
"""rdcu-dist.py - the download of rdc-usb-dos (design record 0048, sections 2,
10.4 and 10.7; roadmap task 12.10).

  python -I -B scripts/rdcu-dist.py build --repo R --out DIR [--build B]
         [--core C] (--qual Q [--watcom W | --no-rebuild-qual] | --no-qual)
         [--zip]
  python -I -B scripts/rdcu-dist.py check DIR/rdc-usb-dos-<ver> [--repo R]
         [--build B] [--core C] [--qual Q] [--rebuild-qual [--watcom W]]
         [--allow-no-qual]

build assembles DIR/rdc-usb-dos-<ver>/, <ver> being RDCU_PKG_VERSION of
R/src/installer/rdcuver.h, from:

  B/dos and B/win        a build's output (B defaults to R/out): the files of
                         SHIPPED, each required, and those of STAGED, the
                         copies the build puts beside its own Setup, each
                         required to be the shipped file's bytes. A file
                         there that no list names stops the build, so that a
                         new output is placed in a list on purpose.
                         NOT_SHIPPED holds the test programs and the build's
                         own records; the test folders are never read.
                         RDCUDOS.SYS, RDCUCORE.BIN and the two enhanced mode
                         images must carry one hand-over package ID and the
                         pins of B/dos/core.commit.built and
                         class.commit.built (scripts/rdcu-package.py), and
                         RDCUSBD.INI must be R's src/dos/rdcusbd.ini.
                         The part for built-in devices (record 0058): the files
                         scripts/build-builtin.py writes to B/dos, and
                         RDCULAP.386 once scripts/build-builtin-386.py is
                         there. RDCULAP.SYS, RDCULAP.BIN and RDCULAPI.MOD must
                         carry RDCUDOS.SYS's package ID. NOTICE.TXT names the
                         commits of rdc-winhid and rdc-platform-drivers that
                         R/src/dos/winhid.commit and platform.commit pin.
  C                      rdc-usb-core's checkout (default RDCU_CORE, else
                         R/../rdc-usb-core): its LICENSE as the built commit
                         holds it (git show), with CRLF line ends, as
                         LICENSE-core.txt.
  Q                      the -Out folder of rdc-usb-core's
                         scripts/build-rdcuqual.ps1, for tools/: its
                         rdcuqual/rdcuqual.exe with the map the build writes
                         beside it, hardware-testing.md as RDCUQUAL.TXT and
                         QUALREP.BAT. Every source the build copied there
                         (rdcuqual/ and four files of src/) must be the built
                         core commit's, so the program is known to be built
                         from that commit. The program must be the one its
                         map describes (rdcuqual.map: the DOS/32A image, its
                         objects' sizes and its entry point), and build
                         rebuilds RDCUQUAL at the commit with the core's own
                         script in a clone of C made in a temporary folder
                         (Open Watcom from --watcom, RDCU_WATCOM, WATCOM or
                         R/tools/watcom) and requires the same bytes but for
                         the build time the program carries (__DATE__ and
                         __TIME__, which make two builds differ there alone).
                         --no-rebuild-qual holds it to its map alone, and
                         says so. NOTICE.TXT gives its SHA-256.
                         RDCUQUAL.EXE begins with the DOS/32A extender of
                         that Open Watcom, whose licence asks that its text
                         go with the program: binw/license.d32 of the Open
                         Watcom folder is shipped as tools/DOS32A.TXT, its
                         words unmodified, with CRLF line ends. Without the
                         file, or with an empty or another one, nothing is
                         built.
                         --no-qual leaves tools/ out; it is for tests, and
                         check reports it.
  The build              must have finished (B/dos/build.ok), be of R's
                         version and sources (the package ID), and R's tracked
                         files must be as its commit has them, which
                         NOTICE.TXT names. A manual with a screenshot
                         placeholder is refused.
  R                      LICENSE and LICENSE-docs.md, src/dist/readme.txt
                         and src/dist/SETTINGS.TXT at the root, and
                         docs/using/manuals as MANUALS/*.TXT, and the
                         programmer's guide, headers and examples under DEV/.

NOTICE.TXT and dos/RDCUDIST.TXT are generated. NOTICE.TXT names every
program that carries the Open Watcom C run-time library, told by the
library's own line in it, and where the library's source is; check fails
a tree whose notice does not. RDCUDIST.TXT is the list
Setup holds the release set to: the line "RDCUDIST 1 <version>", then for
each file of dos/ (but itself) and of win1-3/, sorted, the line
"<DOS or WIN1-3> <name> <size> <CRC-32>", the size decimal and the CRC-32 as
eight upper-case hexadecimal digits, then "END <count> <CRC-32>", the
CRC-32 of every byte before that line; each line ends in CRLF. SHA256.TXT
lists every other file as "<sha256>  <path>", the path relative to the top
folder with forward slashes, sorted.

build writes the tree in a new folder of its own inside DIR, checks it there
with every comparison below, writes the archive (--zip) to a new file of its
own beside it, and only then puts both in place, never over a folder or
file that is there; on any failure it removes what it made. The archive's
entries are sorted and stamped with one fixed time, so that the same tree
gives the same bytes.

check holds an assembled tree to the expected file set (none missing, none
extra, the test programs named, no file empty), SHA256.TXT and RDCUDIST.TXT
to every file, the payload names to upper-case 8.3, every text to ASCII
with CRLF, each manual to under 48,000 bytes, the root texts, the manual and
the settings file to R's, the images to one package ID, NOTICE.TXT to the
notice of the commits the images carry, and the folder's name to R's
version. With --core it also holds LICENSE-core.txt and the RDCUQUAL texts
to the core commit; with --build every file of the build's output to the
build; with --qual RDCUQUAL.EXE to that build and its map; with
--rebuild-qual (and --core) RDCUQUAL.EXE to a rebuild at the core commit.
A comparison left out for want of its option is named on a SKIPPED line.
The two enhanced mode images are told apart by their module names
(RDCUENH, RDCUW30), so a swap is refused. Each has a second file with the
bridge of design record 0054 (RDCUENHB, RDCUW30B) with the same module name.

Exit 0 when all holds, 1 otherwise.
"""

import argparse
import hashlib
import importlib.util
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests" / "dos-host"))
import rdcukit
PREFIX = "rdc-usb-dos-"
MANUAL_LIMIT = 48000

# (folder in the download, folder of the build's output, name). Each is made
# by the build today and is required.
SHIPPED = [
    ("dos", "dos", name) for name in (
        "RDCUINS.EXE", "RDCUUNI.EXE", "RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUSBD.INI",
        "RDCUCD.SYS", "RDCUWAPI.COM", "RDCUMKB.EXE", "RDCUBOOT.BIN", "RDCUTRDO.EXE",
        "RDCUTRFS.EXE", "RDCUBNCH.EXE", "RDCUSERP.EXE", "RDCUATST.EXE", "RDCUXFER.EXE",
        "RDCUDOX.SYS")
] + [
    ("dos", "win", name) for name in (
        "RDCUMOUS.DRV", "RDCUWHL.EXE", "RDCUTR16.EXE", "RDCUTR12.EXE", "RDCUGRP.EXE",
        "OEMSETUP.INF", "RDCUSND.DRV", "RDCUBEEP.DRV", "RDCUMIX.EXE", "RDCUCAM.EXE",
        "RDCUCOMM.DRV", "RDCUCSV.EXE")
] + [
    ("win1-3", "win", "RDCUENH.386"),
    ("win1-3", "win", "RDCUW30.386"),
    # the images with the bridge for a separately installed Bluetooth stack, and its VxD (record 0054)
    ("win1-3", "win", "RDCUENHB.386"),
    ("win1-3", "win", "RDCUW30B.386"),
    ("win1-3", "win", "RDCUBTB.386"),
    ("", "win", "SETUP.EXE"),       # the top folder: the Windows front end (record 0053)
]
# The part for built-in devices (design record 0058): the driver, its image, the I2C module,
# the calibration program, and the platform's driver and image that load the module, with its
# VxD. All stand in one folder, where RDCULAP.SYS and PLATDRV.SYS look for the others.
SHIPPED += [("dos", "dos", name) for name in (
    "RDCULAP.SYS", "RDCULAP.BIN", "RDCULAPI.MOD", "RDCULAPC.EXE", "PLATDRV.SYS", "PLATCORE.BIN",
    "PLAT.386")]
# Its VxD for 386 enhanced mode (record 0060), a file of the download from the change that brings
# the script which builds it. The driver looks for it beside itself, so it is in dos/.
if (ROOT / "scripts" / "build-builtin-386.py").is_file():
    SHIPPED.append(("dos", "dos", "RDCULAP.386"))
# the files of the part that carry the build's mark and package ID (rdculapm.inc)
MARKED = ("dos/RDCULAP.SYS", "dos/RDCULAP.BIN", "dos/RDCULAPI.MOD")
MARK = b"RDCULAP PACKAGE\0"
# the repositories the part is built from, pinned by these files of R
PINS = ("src/dos/winhid.commit", "src/dos/platform.commit")
IMAGES = ("win1-3/RDCUENH.386", "win1-3/RDCUW30.386",
          "win1-3/RDCUENHB.386", "win1-3/RDCUW30B.386")

# The communications driver and its helper, which both builds link in win and
# copy into dos beside their Setup, for /COMM from the build's own output: the
# shipped files are win's, and the copies must be the same bytes.
STAGED = [("dos", "win", "RDCUCOMM.DRV"), ("dos", "win", "RDCUCSV.EXE")]

# Made by the build and never shipped: test programs (record 0048, section
# 10.7) and the build's own records.
TEST_PROGRAMS = {"RDCUCMT.EXE", "RDCUPT17.EXE", "RDCUTIM.EXE"}
NOT_SHIPPED = TEST_PROGRAMS | {"build.log", "core.commit.built", "class.commit.built", "build.ok"}
# Written at run time in the installation folder (record 0048, section 10.1), never shipped.
RUNTIME_FILES = {"RDCUINS.INI", "RDCUINS.LOG"}
NOT_SHIPPED |= RUNTIME_FILES
TEST_FOLDER = "test"

# (path in the download, file below Q/rdcuqual, text)
QUAL = [
    ("tools/RDCUQUAL.EXE", "rdcuqual.exe", False),
    ("tools/RDCUQUAL.TXT", "hardware-testing.md", True),
    ("tools/QUALREP.BAT", "QUALREP.BAT", True),
]
QUAL_MAP = "rdcuqual.map"
# The licence of the DOS/32A extender at the front of RDCUQUAL.EXE: the path
# in the download, the file below the Open Watcom folder, and the SHA-256 of
# its words, one space between two, so that line ends do not count. Another
# text, or a part of it, is refused: a changed licence is read before it ships.
EXTENDER_LICENCE = "tools/DOS32A.TXT"
EXTENDER_SOURCE = "binw/license.d32"
EXTENDER_WORDS = "3499bdf648594e3b8517319783933508da21653ba3cbce139d7e56af24b05504"
# What build-rdcuqual.ps1 copies from the core beside rdcuqual/.
QUAL_SOURCES = ("src/xhci/xhci_pirq.c", "src/xhci/xhci_pirq.h", "src/xhci/xhci_types.h",
                "src/include/rdcutypes.h")

# (path in the download, file of R)
REPO_TEXTS = [
    ("readme.txt", "src/dist/readme.txt"),
    ("SETTINGS.TXT", "src/dist/SETTINGS.TXT"),
    ("LICENSE", "LICENSE"),
    ("LICENSE-docs.md", "LICENSE-docs.md"),
    ("LICENSE-MPL", "LICENSE-MPL"),
    ("LICENSE-nvme.txt", "src/dist/LICENSE-nvme.txt"),
    ("dos/RDCUSBD.INI", "src/dos/rdcusbd.ini"),
]
# the text manuals, one for a subject, in a folder of their own (rdcu-manual.py)
MANUALS = ("INDEX", "INSTALL", "SWITCHES", "DOS", "BOOT", "WINDOWS", "SOUND", "CAMERA",
           "SERIAL", "DOCKS", "LIMITS")
REPO_TEXTS += [(f"MANUALS/{n}.TXT", f"docs/using/manuals/{n}.TXT") for n in MANUALS]
# the programmer's guide, headers and examples, download only: the
# pages of docs/using under 8.3 names, the links between them renamed to match
DEV_PAGES = {"developer-guide.md": "GUIDE.TXT", "integration.md": "INTEGR.TXT", "api.md": "API.TXT"}
# pages the guide links to that DEV does not hold
DEV_ELSEWHERE = re.compile(rb"\[([^\]]*)\]\((dos-usb-transfer-example|winusb-interface)\.md\)")
DEV_SOURCES = ("src/include/rdcuapi.h", "src/include/rdcuapi.inc", "docs/using/examples/rdcuexc.h",
               "docs/using/examples/rdcuex1.c", "docs/using/examples/rdcuex2.c",
               "docs/using/examples/rdcuex1.asm")
REPO_TEXTS += [(f"DEV/{new}", f"docs/using/{old}") for old, new in DEV_PAGES.items()]
REPO_TEXTS += [(f"DEV/{src.rsplit('/', 1)[-1].upper()}", src) for src in DEV_SOURCES]
CORE_LICENSE = "LICENSE-core.txt"
# The NVMe command code arrived from rdc-nvmewin is in the images under its BSD 3-Clause
# licence, whose condition 2 asks that a binary's distribution reproduce these (design
# record 0052, section 12, step 5).
NVME_LICENSE = "LICENSE-nvme.txt"
NVME_LINES = (b"Copyright (c) 2026, Atakan Gesmeli",
              b"Copyright (c) 2026, Yeo Kheng Meng (Stor98)",
              b"Windows 9x/NT4 port and changes (nvme9x/nvment): Copyright (c) SweetLow",
              b"Copyright (c) 2025 Dominik Behr (nvme2k), 2026 ages2001 (NVMENT)",
              b"2. Redistributions in binary form must reproduce the above copyright notice,",
              b"3. Neither the name of the copyright holder nor the names of its",
              b"EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.")
NOTICE = "NOTICE.TXT"
SUMS = "SHA256.TXT"
DIST = "dos/RDCUDIST.TXT"
FOLDERS = ("dos", "win1-3", "MANUALS", "DEV", "tools")
DIST_FOLDERS = {"dos": "DOS", "win1-3": "WIN1-3", "MANUALS": "MANUALS"}

TEXT_SUFFIXES = {".txt", ".ini", ".inf", ".bat", ".md", ".h", ".c", ".inc", ".asm"}
TEXT_NAMES = {"LICENSE", "LICENSE-MPL"}
NAME_83 = re.compile(r"^[A-Z0-9_$-]{1,8}(\.[A-Z0-9_$-]{1,3})?$")
TEST_KEY = re.compile(r"^\s*;?\s*(RdcUsbTest\w*|RdcUsbOhciOutPackets)\s*=", re.M)
COMMIT = re.compile(r"^[0-9a-f]{40}$")
# The DOS shell's identity (scripts/rdcu-package.py, check_dos): the contract
# (4 bytes), the core and class pins (20 each) and the package ID (32).
STAMP = b"RDCU DOS identity\0"
# The date and time Open Watcom writes for __DATE__ and __TIME__, which
# RDCUQUAL.EXE carries once; a rebuild differs from it there alone.
BUILD_TIME = re.compile(rb"[A-Z][a-z]{2} [ 0-3][0-9] [0-9]{4} [0-2][0-9]:[0-5][0-9]:[0-5][0-9]\0")

DOS_URL = "https://github.com/Retro-Driver-Consortium/rdc-usb-dos"
CORE_URL = "https://github.com/Retro-Driver-Consortium/rdc-usb-core"
CLASS_URL = "https://github.com/Retro-Driver-Consortium/rdc-usb-function-drivers"
WINHID_URL = "https://github.com/Retro-Driver-Consortium/rdc-winhid"
PLATFORM_URL = "https://github.com/Retro-Driver-Consortium/rdc-platform-drivers"
RUNTIME_URL = "https://github.com/open-watcom/open-watcom-v2"
# The line the Open Watcom C run-time library puts in every program it is linked
# into, 16- or 32-bit. The library's licence asks for a notice of where its source
# is (docs/legal-provenance.md): NOTICE.TXT names each program that has the line.
RUNTIME_MARK = re.compile(rb"Watcom C/C\+\+(?:16|32) Run-Time system")
COPYRIGHT = "Copyright (c) 2026 Retro Driver Consortium."

# The earliest time a DOS directory entry and a zip entry can hold: one fixed
# stamp for every entry keeps the archive's bytes the same from run to run.
ZIP_TIME = (1980, 1, 1, 0, 0, 0)


class DistError(Exception):
    pass


def placed(folder, name):
    """The path in the download of a file of SHIPPED."""
    return f"{folder}/{name}" if folder else name


def repo_text(rel, path):
    """The bytes of a file of the repository as the download holds it at rel."""
    data = crlf(path.read_bytes())
    if rel.startswith("DEV/"):
        data = DEV_ELSEWHERE.sub(rb"\1 (docs/using/\2.md in the source)", data)
        for old, new in DEV_PAGES.items():
            data = data.replace(old.encode("ascii"), new.encode("ascii"))
        # the download holds the examples under upper-case names
        data = re.sub(rb"\(examples/([^)]+)\)", lambda m: b"(" + m.group(1).upper() + b")", data)
        data = data.replace(b"`examples/`", b"the `.C`, `.H` and `.ASM` files")
    return data


def read_version(repo):
    path = Path(repo) / "src/installer/rdcuver.h"
    try:
        text = path.read_text(encoding="ascii")
    except (OSError, UnicodeDecodeError) as exc:
        raise DistError(f"{path}: cannot be read as ASCII ({exc})")
    m = re.search(r'^#define\s+RDCU_PKG_VERSION\s+"(\d+)\.(\d+)\.(\d+)\.(\d+)"\s*$', text, re.M)
    if not m:
        raise DistError(f"{path}: no RDCU_PKG_VERSION \"a.b.c.d\"")
    parts = [int(x) for x in m.groups()]
    for i, want in enumerate(parts, 1):
        n = re.search(rf"^#define\s+RDCU_PKG_V{i}\s+(\d+)\s*$", text, re.M)
        if not n or int(n.group(1)) != want:
            raise DistError(f"{path}: RDCU_PKG_V{i} does not agree with RDCU_PKG_VERSION")
    if any(p > 65535 for p in parts):
        raise DistError(f"{path}: a part of the version is above 65535")
    return ".".join(str(p) for p in parts)


def crlf(data):
    return data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


def text_problem(data):
    """Why data is not ASCII text with CRLF line ends, or None."""
    for i, b in enumerate(data):
        if b >= 0x7F:
            return f"byte {b:#04x} at offset {i} is not printable ASCII"
        if b < 0x20 and b not in (9, 10, 13):
            return f"control byte {b:#04x} at offset {i}"
    if data.count(b"\n") != data.count(b"\r\n") or data.count(b"\r") != data.count(b"\r\n"):
        return "a line end is not CRLF"
    if data and not data.endswith(b"\r\n"):
        return "the last line has no CRLF"
    return None


def is_text(rel):
    name = rel.rsplit("/", 1)[-1]
    return name in TEXT_NAMES or os.path.splitext(name)[1].lower() in TEXT_SUFFIXES


def read_commit(path):
    try:
        lines = [l.strip() for l in path.read_text(encoding="ascii").splitlines() if l.strip()]
    except (OSError, UnicodeDecodeError) as exc:
        raise DistError(f"{path}: cannot be read ({exc})")
    if len(lines) != 1 or not COMMIT.match(lines[0]):
        raise DistError(f"{path}: holds no single 40-digit commit")
    return lines[0]


def builtin_pins(repo):
    """(rdc-winhid commit, rdc-platform-drivers commit) of R's pin files, which carry a
    comment above the commit."""
    out = []
    for rel in PINS:
        path = Path(repo) / rel
        try:
            lines = [l.strip() for l in path.read_text(encoding="ascii").splitlines()
                     if l.strip() and not l.startswith("#")]
        except (OSError, UnicodeDecodeError) as exc:
            raise DistError(f"{path}: cannot be read ({exc})")
        if len(lines) != 1 or not COMMIT.match(lines[0]):
            raise DistError(f"{path}: holds no single 40-digit commit")
        out.append(lines[0])
    return tuple(out)


def git(repo, *args):
    try:
        r = subprocess.run(["git", "-C", str(repo), *args],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as exc:
        raise DistError(f"git could not be run ({exc})")
    if r.returncode != 0:
        raise DistError(f"{repo}: git {' '.join(args)}: "
                        f"{r.stderr.decode('ascii', 'replace').strip()}")
    return r.stdout


def git_show(repo, commit, rel):
    return git(repo, "show", f"{commit}:{rel}")


def tree_commit(repo):
    """The commit of repo, whose tracked files are as that commit has them."""
    if git(repo, "status", "--porcelain", "--untracked-files=no").strip():
        raise DistError(f"{repo}: tracked files differ from its commit, which NOTICE.TXT could not name")
    return git(repo, "rev-parse", "HEAD").decode("ascii").strip()


def tree_package(repo):
    """The package ID scripts/rdcu-package.py of repo gives its sources."""
    spec = importlib.util.spec_from_file_location("rdcu_package_of", Path(repo) / "scripts/rdcu-package.py")
    if spec is None or not (Path(repo) / "scripts/rdcu-package.py").is_file():
        raise DistError(f"{repo}: no scripts/rdcu-package.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.package_bytes(module.package_files()["rdcupkg.h"]).hex()


def build_of_tree(bdir, files, package, repo, version):
    """Refuses a build that did not finish, or one of another version or other sources."""
    try:
        mark = (bdir / "dos" / "build.ok").read_text(encoding="ascii").strip()
    except (OSError, UnicodeDecodeError):
        raise DistError("dos/build.ok: not there: the build did not finish")
    if mark != version:
        raise DistError(f"dos/build.ok: the build that finished is of {mark}, not {version}")
    for rel, name in (("dos/RDCUINS.EXE", "RDCUINS"), ("dos/RDCUUNI.EXE", "RDCUUNI")):
        if f"{name} {version}: ".encode("ascii") not in files[rel]:
            raise DistError(f"{rel}: not built as version {version} of src/installer/rdcuver.h")
    if f"RDC USB Setup {version}".encode("ascii") not in files["SETUP.EXE"]:
        raise DistError(f"SETUP.EXE: not built as version {version} of src/installer/rdcuver.h")
    if package != tree_package(repo):
        raise DistError("dos/RDCUDOS.SYS: its package ID is not this tree's: built from other sources")
    # the Windows 3.x drivers as the build made them: a linked one, not yet relocating itself
    # (design record 0056), has tables the loader of Windows cannot hold
    for problem in linked_images(files):
        raise DistError(problem)


def linked_images(files):
    """The Windows 3.x drivers among files that were not made to relocate themselves (design
    record 0056). The loader tables of a made file are under 2 KB, a linked one's over 30 KB
    and under Windows' limit too: the bound is far below that limit."""
    for rel, data in files.items():
        name = rel.rsplit("/", 1)[-1].upper()
        le = int.from_bytes(data[0x3C:0x40], "little")
        first = int.from_bytes(data[le + 0x80:le + 0x84], "little")    # the first page
        pages, size, last = (int.from_bytes(data[le + at:le + at + 4], "little") for at in (0x14, 0x28, 0x2C))
        made = name in ("RDCUW30.386", "RDCUENH.386", "RDCUW30B.386", "RDCUENHB.386")
        if made and len(data) < first + (pages - 1) * size + last:
            yield f"{rel}: shorter than its pages"
        elif made and \
                not (0 <= first - le - 0xC4 <= 8192 and first < len(data)):
            yield f"{rel}: linked, not made to relocate itself"


def identity(files):
    """(core commit, class commit, package ID) that RDCUDOS.SYS carries, held
    to RDCUCORE.BIN and both enhanced mode images, the ways
    scripts/rdcu-package.py and scripts/build-win386.py hold them."""
    shell = files["dos/RDCUDOS.SYS"]
    if shell.count(STAMP) != 1:
        raise DistError("dos/RDCUDOS.SYS: its identity is not there once")
    at = shell.find(STAMP) + len(STAMP)
    contract, pins, package = shell[at:at + 4], shell[at + 4:at + 44], shell[at + 44:at + 76]
    if len(package) != 32:
        raise DistError("dos/RDCUDOS.SYS: its identity is cut short")
    head = files["dos/RDCUCORE.BIN"][:128]
    if head[:4] != b"RDCI" or head[44:48] != contract or head[56:128] != pins + package:
        raise DistError("dos/RDCUCORE.BIN: its pins, contract or package ID are not RDCUDOS.SYS's")
    for rel in IMAGES:
        image = files[rel]
        if image.count(package) != 1 or image.count(pins + contract) != 1:
            raise DistError(f"{rel}: its package ID, pins or contract are not RDCUDOS.SYS's "
                            "(a mixed set of images)")
        stem = rel.rsplit("/", 1)[-1].split(".")[0]
        # an image with the bridge (record 0054) is the same driver: RDCUENHB is RDCUENH's module
        stem = stem[:-1] if stem.endswith("B") else stem
        module = image_module(image)
        if module != stem:
            raise DistError(f"{rel}: its module is {module or 'not readable'}, not {stem} "
                            "(the two images swapped or misnamed)")
    for rel in MARKED:
        if files[rel].count(MARK) != 1 or files[rel].count(MARK + package) != 1:
            raise DistError(f"{rel}: its package ID is not RDCUDOS.SYS's (a file of another build)")
    return pins[:20].hex(), pins[20:].hex(), package.hex()


def image_module(data):
    """The module name of a Windows 386 LE image (the first entry of its
    resident name table), which scripts/build-win386.py links as the file's
    own stem: RDCUENH for Windows 3.1x, RDCUW30 for Windows 3.0. The two
    images otherwise carry the same identity. None if it cannot be read."""
    try:
        le, = struct.unpack_from("<I", data, 0x3C)
        if data[:2] != b"MZ" or data[le:le + 4] != b"LE\0\0":
            return None
        names = le + struct.unpack_from("<I", data, le + 0x58)[0]
        length = data[names]
        return data[names + 1:names + 1 + length].decode("ascii").rstrip()
    except (struct.error, IndexError, UnicodeDecodeError):
        return None


def qual_evidence(exe, map_text):
    """Why RDCUQUAL.EXE is not the program its map describes, or None: the
    map is the linker's for rdcuqual.exe as a DOS/32A program, and the
    program's LE header has the map's objects, sizes and entry point, and
    carries the DOS/32A stub and one build time."""
    if (not re.search(r"^Executable Image: rdcuqual\.exe\s*$", map_text, re.M | re.I)
            or "DOS/32 Advanced DOS Extender" not in map_text):
        return "its map is not the linker's map of rdcuqual.exe as a DOS/32A program"
    try:
        le = exe.find(b"LE\0\0")
        if exe[:2] != b"MZ" or le < 0 or b"DOS/32A" not in exe[:le]:
            return "it is not a DOS/32A program with an LE header"
        objtab, count = struct.unpack_from("<II", exe, le + 0x40)
        cs, eip = struct.unpack_from("<II", exe, le + 0x18)
        sizes = [struct.unpack_from("<I", exe, le + objtab + 24 * k)[0] for k in range(count)]
    except struct.error:
        return "its LE header is cut short"
    ends = {}
    for m in re.finditer(r"^\S+\s+\S+\s+\S+\s+([0-9a-f]{4}):([0-9a-f]{8})\s+([0-9a-f]{8})\s*$",
                         map_text, re.M):
        obj = int(m.group(1), 16)
        ends[obj] = max(ends.get(obj, 0), int(m.group(2), 16) + int(m.group(3), 16))
    if sorted(ends) != list(range(1, count + 1)) or [ends[k] for k in range(1, count + 1)] != sizes:
        return "its objects are not those of its map"
    m = re.search(r"^Entry point address: ([0-9a-f]{4}):([0-9a-f]{8})\s*$", map_text, re.M)
    if not m or (int(m.group(1), 16), int(m.group(2), 16)) != (cs, eip):
        return "its entry point is not its map's"
    if len(BUILD_TIME.findall(exe)) != 1:
        return "it does not carry one build time"
    return None


def without_build_time(exe):
    return BUILD_TIME.sub(lambda m: b"#" * len(m.group()), exe)


def rebuild_qual(core, commit, watcom, work):
    """RDCUQUAL.EXE as rdc-usb-core's scripts/build-rdcuqual.ps1 builds it at
    commit, in a clone of core made in work."""
    clone = work / "core"
    git(work, "clone", "-q", "--no-hardlinks", "--no-checkout", str(core), str(clone))
    git(clone, "-c", "advice.detachedHead=false", "checkout", "-q", commit)
    try:
        r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                            str(clone / "scripts" / "build-rdcuqual.ps1"), "-Watcom", str(watcom)],
                           cwd=clone, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=1800)
    except (OSError, subprocess.SubprocessError) as exc:
        raise DistError(f"the rebuild of RDCUQUAL could not be run ({exc})")
    if r.returncode != 0:
        tail = r.stdout.decode("ascii", "replace").strip().splitlines()[-3:]
        raise DistError(f"the rebuild of RDCUQUAL at {commit} failed: {' / '.join(tail)}")
    path = find_file(clone / "out" / "rdcuqual-build" / "rdcuqual", "rdcuqual.exe")
    if path is None:
        raise DistError("the rebuild of RDCUQUAL made no rdcuqual.exe")
    return path.read_bytes()


def verify_rebuilt(exe, core, commit, watcom):
    """Why exe is not the commit's rebuild, apart from its build time, or None."""
    work = Path(tempfile.mkdtemp(prefix="rdcu-qual-"))
    try:
        again = rebuild_qual(core, commit, watcom, work)
    finally:
        remove_tree(work)
    if without_build_time(again) != without_build_time(exe):
        return f"not the program rdc-usb-core's build makes at {commit}, apart from its build time"
    return None


def remove_tree(path):
    """shutil.rmtree, also of the read-only objects git leaves."""
    def writable(func, p, exc):
        os.chmod(p, stat.S_IWRITE)
        func(p)
    if sys.version_info >= (3, 12):
        shutil.rmtree(path, onexc=writable)
    else:
        shutil.rmtree(path, onerror=writable)


def watcom_dir(repo, given):
    for cand in (given, os.environ.get("RDCU_WATCOM"), rdcukit.watcom(str(repo)),
                 str(Path(repo) / "tools" / "watcom")):
        if cand and Path(cand).is_dir():
            return Path(cand).resolve()
    return None


def runtime_programs(files):
    """The programs of the download that carry the Open Watcom C run-time
    library, told by the library's own line in each."""
    return sorted(rel for rel, data in files.items() if not is_text(rel) and RUNTIME_MARK.search(data))


def runtime_notice(programs):
    """The paragraph of NOTICE.TXT that names them, or nothing for none."""
    if not programs:
        return ""
    text = "\r\nThese programs contain parts of the Open Watcom C run-time library:\r\n"
    top = [rel for rel in programs if "/" not in rel]
    if top:
        text += f"  {' '.join(top)}\r\n"
    for folder in FOLDERS:
        names = [rel.rsplit("/", 1)[-1] for rel in programs if rel.startswith(folder + "/")]
        for i in range(0, len(names), 4):
            text += f"  {folder + chr(92) if i == 0 else '':<8}{' '.join(names[i:i + 4])}\r\n"
    return text + (
        "The source code of the library is available under the Sybase Open\r\n"
        "Watcom Public License at\r\n"
        f"  {RUNTIME_URL}\r\n")


def licence_problem(data):
    """Why data is not the DOS/32A extender's licence, or None."""
    if not data.strip():
        return "empty"
    if hashlib.sha256(b" ".join(data.split())).hexdigest() != EXTENDER_WORDS:
        return "not the DOS/32A extender's licence, whole and unmodified"
    return None


def extender_licence(watcom):
    """The DOS/32A extender's licence of the Open Watcom folder, with CRLF."""
    path = Path(watcom) / EXTENDER_SOURCE
    try:
        data = path.read_bytes()
    except OSError as exc:
        raise DistError(f"{path}: the DOS/32A extender's licence, which must go with "
                        f"RDCUQUAL.EXE, cannot be read ({exc.strerror})")
    why = licence_problem(data)
    if why:
        raise DistError(f"{path}: {why}")
    return crlf(data)


def sums_text(files):
    lines = [f"{hashlib.sha256(files[p]).hexdigest()}  {p}" for p in sorted(files)]
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def dist_text(version, files):
    entries = []
    for rel in sorted(files):
        folder, _, name = rel.partition("/")
        if folder in DIST_FOLDERS and rel != DIST:
            entries.append((DIST_FOLDERS[folder], name, files[rel]))
    entries.sort(key=lambda e: (e[0], e[1]))
    lines = [f"RDCUDIST 1 {version}"]
    lines += [f"{f} {n} {len(d)} {zlib.crc32(d):08X}" for f, n, d in entries]
    body = ("\r\n".join(lines) + "\r\n").encode("ascii")
    return body + f"END {len(entries)} {zlib.crc32(body):08X}\r\n".encode("ascii")


def notice_text(version, dos, core, klass, builtin, qual_sha, programs):
    # the built-in part's files that hold code under version 2 only
    two = ["RDCULAP.BIN", "RDCULAPI.MOD"]
    two += ["RDCULAP.386"] if ("dos", "dos", "RDCULAP.386") in SHIPPED else []
    two = f"{', '.join(two[:-1])} and {two[-1]}"
    tools = ""
    if qual_sha:
        tools = (
            "\r\n"
            "tools\\\r\n"
            "  RDCUQUAL.EXE, its guide RDCUQUAL.TXT and QUALREP.BAT are rdc-usb-core's\r\n"
            "  RDCUQUAL, which came from xHCI98's XHCIQUAL. rdc-usb-core's record of\r\n"
            "  their origin gives them as under the GNU General Public License\r\n"
            "  version 2 or (at your option) any later version. RDCUQUAL.EXE was\r\n"
            "  built by rdc-usb-core's scripts/build-rdcuqual.ps1 from the commit of\r\n"
            "  rdc-usb-core named above; its SHA-256:\r\n"
            f"  {qual_sha}\r\n"
            "  It carries the date and time of that build, so a build of the same\r\n"
            "  commit differs from it in those bytes.\r\n"
            "  It carries the DOS/32A extender of Open Watcom as its first part,\r\n"
            "  under the DOS/32 Advanced DOS Extender Software License, whose text\r\n"
            "  is in tools\\DOS32A.TXT.\r\n"
            "  This product uses DOS/32 Advanced DOS Extender technology.\r\n")
    return (
        f"rdc-usb-dos {version}\r\n"
        "\r\n"
        f"{COPYRIGHT}\r\n"
        "\r\n"
        "SETUP.EXE and the drivers and programs in dos\\ and win1-3\\ are\r\n"
        "rdc-usb-dos's, under the GNU General Public License version 2 or (at your\r\n"
        "option) any later version, in LICENSE; the files of the part for built-in\r\n"
        "devices are named below. Its documentation is under the Creative Commons\r\n"
        "Attribution 4.0 International License, in LICENSE-docs.md.\r\n"
        "The programming interface's headers, rdcuapi.h and rdcuapi.inc, and the example\r\n"
        "programs in DEV\\, are under the Mozilla Public License 2.0, in LICENSE-MPL.\r\n"
        "\r\n"
        "They are built from rdc-usb-dos, at\r\n"
        f"  {DOS_URL}\r\n"
        f"  commit {dos}\r\n"
        "and with the code of more repositories, at the commits named here:\r\n"
        "\r\n"
        "rdc-usb-core\r\n"
        f"  {CORE_URL}\r\n"
        f"  commit {core}\r\n"
        "  Under the Mozilla Public License 2.0. LICENSE-core.txt is its LICENSE,\r\n"
        "  unmodified apart from CRLF line ends.\r\n"
        "\r\n"
        "rdc-usb-function-drivers\r\n"
        f"  {CLASS_URL}\r\n"
        f"  commit {klass}\r\n"
        "  Its code is under the GNU General Public License version 2 or (at your\r\n"
        "  option) any later version; its LICENSE is the text of version 2.\r\n"
        "\r\n"
        "rdc-winhid\r\n"
        f"  {WINHID_URL}\r\n"
        f"  commit {builtin[0]}\r\n"
        "  The device code of the part for built-in devices, the RDCULAP files in\r\n"
        "  dos\\. It is under the GNU General Public License version 2 or (at your\r\n"
        "  option) any later version, and some of its files are under version 2\r\n"
        "  only, as their own headers say.\r\n"
        f"  {two}\r\n"
        "  are built from such files too, and are under version 2, whose text is in\r\n"
        "  LICENSE.\r\n"
        "\r\n"
        "rdc-platform-drivers\r\n"
        f"  {PLATFORM_URL}\r\n"
        f"  commit {builtin[1]}\r\n"
        "  PLATDRV.SYS, PLATCORE.BIN and PLAT.386 in dos\\ are built from it, and\r\n"
        "  RDCULAP.SYS, RDCULAP.BIN and RDCULAPI.MOD with some of its headers and\r\n"
        "  shared files.\r\n"
        "  It is under the GNU General Public License version 2, whose text is in\r\n"
        "  LICENSE.\r\n"
        f"{tools}"
        "\r\n"
        "The source of each is in its repository at the commit named.\r\n"
        f"{runtime_notice(programs)}"
    ).encode("ascii")


def find_file(folder, name):
    """The file of folder whose name is name, case aside, or None."""
    if not folder.is_dir():
        return None
    for entry in folder.iterdir():
        if entry.is_file() and entry.name.lower() == name.lower():
            return entry
    return None


def build_files(build):
    """The payload of the build's output: {download path: bytes}."""
    wanted = {(src, name.upper()): placed(dest, name) for dest, src, name in SHIPPED}
    staged = {(at, name): src for at, src, name in STAGED}
    files = {}
    for src in ("dos", "win"):
        folder = build / src
        if not folder.is_dir():
            raise DistError(f"{folder}: the build's output folder is not there")
        for entry in sorted(folder.iterdir()):
            if entry.is_dir():
                if entry.name.lower() == TEST_FOLDER:
                    continue
                raise DistError(f"{entry}: a folder no list names")
            name = entry.name.upper()
            if (src, name) in wanted or (src, name) in staged:
                continue
            if entry.name in NOT_SHIPPED or name in TEST_PROGRAMS:
                continue
            raise DistError(f"{entry}: a build output no list names "
                            "(SHIPPED or NOT_SHIPPED in scripts/rdcu-dist.py)")
    for (src, name), rel in wanted.items():
        path = find_file(build / src, name)
        if path is None:
            raise DistError(f"{build / src / name}: required and not built")
        files[rel] = path.read_bytes()
    for (at, name), src in staged.items():
        path = find_file(build / at, name)
        if path is None:
            raise DistError(f"{build / at / name}: required and not built")
        if path.read_bytes() != files[wanted[(src, name)]]:
            raise DistError(f"{path}: not the build's {src}/{name}, which it is a copy of")
    return files


def qual_root(qual):
    base = Path(qual)
    if (base / "rdcuqual").is_dir():
        return base
    if base.name.lower() == "rdcuqual":
        return base.parent
    raise DistError(f"{base}: no rdcuqual folder (the -Out folder of build-rdcuqual.ps1)")


def qual_files(qual, core, core_commit, watcom=None):
    """tools/ from the build of RDCUQUAL, its every copied source held to the
    core commit, so that the program is that commit's build."""
    root = qual_root(qual)
    names = git(core, "ls-tree", "-r", "--name-only", core_commit, "--", "rdcuqual")
    names = names.decode("ascii").split()
    if not names:
        raise DistError(f"{core}: {core_commit} holds no rdcuqual/")
    for rel in names + list(QUAL_SOURCES):
        path = root / rel
        if not path.is_file():
            raise DistError(f"{path}: the build of RDCUQUAL has no copy of {rel}")
        norm = lambda d: d.replace(b"\r\n", b"\n")
        if norm(path.read_bytes()) != norm(git_show(core, core_commit, rel)):
            raise DistError(f"{path}: not {rel} of rdc-usb-core at {core_commit}")
    base = root / "rdcuqual"
    if find_file(base, QUAL_MAP) is None:
        raise DistError(f"{base / QUAL_MAP}: not there; build-rdcuqual.ps1 writes it beside the program")
    files = {}
    for rel, name, text in QUAL:
        path = find_file(base, name)
        if path is None:
            raise DistError(f"{base / name}: not there (build-rdcuqual.ps1 writes it)")
        data = path.read_bytes()
        if text:
            data = crlf(data)
        files[rel] = data
    exe = files["tools/RDCUQUAL.EXE"]
    why = qual_evidence(exe, find_file(base, QUAL_MAP).read_text(encoding="ascii", errors="replace"))
    if why:
        raise DistError(f"{base / 'rdcuqual.exe'}: {why}")
    if watcom is not None:
        why = verify_rebuilt(exe, core, core_commit, watcom)
        if why:
            raise DistError(f"{base / 'rdcuqual.exe'}: {why}")
    return files


def core_dir(repo, core):
    if core:
        return Path(core).resolve()
    if os.environ.get("RDCU_CORE"):
        return Path(os.environ["RDCU_CORE"]).resolve()
    return (Path(repo).parent / "rdc-usb-core").resolve()


def build(args):
    repo = Path(args.repo).resolve()
    out = Path(args.out).resolve()
    bdir = Path(args.build).resolve() if args.build else repo / "out"
    core = core_dir(repo, args.core)
    if not args.qual and not args.no_qual:
        raise DistError("--qual is required (the -Out folder of rdc-usb-core's "
                        "scripts/build-rdcuqual.ps1); --no-qual is for tests only")
    if args.qual and args.no_qual:
        raise DistError("--qual and --no-qual together")
    watcom = licence = None
    if args.qual:
        watcom = watcom_dir(repo, args.watcom)
        if watcom is None and args.no_rebuild_qual:
            raise DistError("RDCUQUAL.EXE needs the DOS/32A extender's licence from Open Watcom "
                            "(--watcom, RDCU_WATCOM, WATCOM or tools/watcom)")
        if watcom is None:
            raise DistError("the rebuild of RDCUQUAL needs Open Watcom (--watcom, RDCU_WATCOM, "
                            "WATCOM or tools/watcom); --no-rebuild-qual holds the program to "
                            "its map alone")
        licence = extender_licence(watcom)
        if args.no_rebuild_qual:
            watcom = None
    version = read_version(repo)
    top = out / f"{PREFIX}{version}"
    archive = out / f"{PREFIX}{version}.zip"
    for path in [top] + ([archive] if args.zip else []):
        if os.path.lexists(path):
            raise DistError(f"{path}: already there; remove it first")

    core_commit = read_commit(bdir / "dos" / "core.commit.built")
    class_commit = read_commit(bdir / "dos" / "class.commit.built")
    files = build_files(bdir)
    pins = identity(files)
    build_of_tree(bdir, files, pins[2], repo, version)
    dos_commit = tree_commit(repo)
    if pins[:2] != (core_commit, class_commit):
        raise DistError("dos/RDCUDOS.SYS: its pins are not those of core.commit.built and "
                        "class.commit.built")
    if files["dos/RDCUSBD.INI"] != crlf((repo / "src/dos/rdcusbd.ini").read_bytes()):
        raise DistError("RDCUSBD.INI: the build's is not src/dos/rdcusbd.ini of the repository")
    for rel, src in REPO_TEXTS:
        path = repo / src
        try:
            files[rel] = repo_text(rel, path)
        except OSError as exc:
            raise DistError(f"{path}: cannot be read ({exc})")
    files[CORE_LICENSE] = crlf(git_show(core, core_commit, "LICENSE"))
    qual_sha = None
    if args.qual:
        files.update(qual_files(args.qual, core, core_commit, watcom))
        files[EXTENDER_LICENCE] = licence
        if watcom is None:
            # A tree whose RDCUQUAL.EXE was not rebuilt is for tests only: its notice would
            # say more than was checked, so it is never published as a download.
            if args.zip:
                raise DistError("--no-rebuild-qual cannot make a download (--zip): RDCUQUAL.EXE "
                                "must be rebuilt at the core commit for the notice to hold")
            print("NOTE: RDCUQUAL.EXE is held to its build's map, not rebuilt (--no-rebuild-qual)")
        qual_sha = hashlib.sha256(files["tools/RDCUQUAL.EXE"]).hexdigest()
    files[NOTICE] = notice_text(version, dos_commit, core_commit, class_commit, builtin_pins(repo),
                                qual_sha, runtime_programs(files))
    for rel, data in files.items():
        if is_text(rel):
            why = text_problem(data)
            if why:
                raise DistError(f"{rel}: {why}")
    files[DIST] = dist_text(version, files)
    files[SUMS] = sums_text(files)

    out.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix=".rdcu-dist-", dir=out))
    staged_zip = None
    published = []
    try:
        tree = stage / top.name
        for rel in sorted(files):
            path = tree / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(files[rel])
        problems = check_tree(tree, repo, allow_no_qual=bool(args.no_qual),
                              build=bdir, core=core, qual=args.qual, rebuilt=watcom is not None)
        if problems:
            for p in problems:
                print(f"FAIL: {p}")
            print("rdcu-dist: the assembled tree fails its check; nothing is put in place")
            return 1
        if args.zip:
            fd, name = tempfile.mkstemp(prefix=".rdcu-dist-", suffix=".zip", dir=out)
            staged_zip = Path(name)
            with os.fdopen(fd, "wb") as f:
                write_zip(f, top.name, files)
            publish_file(staged_zip, archive, published)
        os.mkdir(top)
        published.append(top)
        for child in tree.iterdir():
            os.rename(child, top / child.name)
        published.clear()
    except FileExistsError as exc:
        raise DistError(f"{exc.filename}: appeared while the download was assembled")
    finally:
        for path in published:
            if path.is_dir():
                shutil.rmtree(path)
            elif os.path.lexists(path):
                path.unlink()
        shutil.rmtree(stage, ignore_errors=True)
        if staged_zip is not None and staged_zip.exists():
            staged_zip.unlink()
    print(f"rdcu-dist: {top}: {len(files)} files, {sum(len(d) for d in files.values())} bytes")
    if args.zip:
        print(f"rdcu-dist: {archive}: {archive.stat().st_size} bytes")
    return 0


def publish_file(staged, final, published):
    """staged under the name final, never over a file that is there; final is
    in published, for removal on a failure, from the moment it exists."""
    try:
        os.link(staged, final)
        published.append(final)
        return
    except FileExistsError:
        raise
    except OSError:
        pass
    # A file system without hard links: a rename of the whole staged file, so
    # that no reader ever sees part of it. os.rename refuses a name that is
    # there on Windows; elsewhere it would replace one, so the name is taken
    # first by an exclusive create and the rename then put over that empty
    # placeholder, which no one else wrote.
    if os.name != "nt":
        with open(final, "xb"):
            pass
        published.append(final)
        os.replace(staged, final)
    else:
        os.rename(staged, final)
        published.append(final)


def copy_bytes(source, stream):
    with open(source, "rb") as f:
        shutil.copyfileobj(f, stream)


def write_zip(stream, topname, files):
    names = set()
    for rel in files:
        parts = rel.split("/")
        for i in range(1, len(parts)):
            names.add("/".join(parts[:i]) + "/")
        names.add(rel)
    with zipfile.ZipFile(stream, "w") as z:
        for entry in [topname + "/"] + sorted(f"{topname}/{n}" for n in names):
            info = zipfile.ZipInfo(entry, ZIP_TIME)
            info.create_system = 0
            if entry.endswith("/"):
                info.external_attr = 0x10
                z.writestr(info, b"")
            else:
                info.external_attr = 0x20
                info.compress_type = zipfile.ZIP_DEFLATED
                z.writestr(info, files[entry[len(topname) + 1:]], compresslevel=9)


def check_tree(top, repo, allow_no_qual=False, build=None, core=None, qual=None, watcom=None,
               rebuilt=False):
    """The problems of the assembled tree top, as a list of lines."""
    top = Path(top)
    problems = []
    if not top.is_dir():
        return [f"{top}: not a folder"]
    try:
        version = read_version(repo)
    except DistError as exc:
        return [str(exc)]
    if top.name != f"{PREFIX}{version}":
        problems.append(f"{top.name}: the folder is not {PREFIX}{version}, "
                        "the version of src/installer/rdcuver.h")

    found = {}
    for path in sorted(top.rglob("*")):
        rel = path.relative_to(top).as_posix()
        if path.is_dir():
            if rel not in FOLDERS:
                problems.append(f"{rel}/: a folder the download does not have")
            continue
        found[rel] = path.read_bytes()

    required = {rel for rel, _ in REPO_TEXTS} | {CORE_LICENSE, NOTICE, SUMS, DIST}
    required |= {placed(d, n) for d, _, n in SHIPPED}
    qual_set = {rel for rel, _, _ in QUAL} | {EXTENDER_LICENCE}
    no_qual = not (qual_set & set(found))
    if no_qual and allow_no_qual:
        print("NOTE: tools/ is not there: assembled with --no-qual, which no release is")
    else:
        required |= qual_set
    for rel in sorted(required - set(found)):
        problems.append(f"{rel}: missing")
    for rel in sorted(set(found) - required):
        name = rel.rsplit("/", 1)[-1]
        if name.upper() in TEST_PROGRAMS or TEST_FOLDER in rel.lower().split("/")[:-1]:
            problems.append(f"{rel}: a test program, never shipped")
        elif name.upper() in RUNTIME_FILES:
            problems.append(f"{rel}: written by Setup at run time, never shipped")
        else:
            problems.append(f"{rel}: not a file of the download")

    for rel, data in found.items():
        if not data:
            problems.append(f"{rel}: empty")
        if b"(draft)" in data:
            problems.append(f"{rel}: holds \"(draft)\"")
        if "/" in rel and not NAME_83.match(rel.rsplit("/", 1)[-1]):
            problems.append(f"{rel}: the name is not upper-case 8.3")
        if is_text(rel):
            why = text_problem(data)
            if why:
                problems.append(f"{rel}: {why}")

    sums = found.get(SUMS)
    if sums is not None and text_problem(sums) is None:
        listed = {}
        order = []
        for line in sums.decode("ascii").split("\r\n")[:-1]:
            m = re.match(r"^([0-9a-f]{64})  (\S.*)$", line)
            if not m:
                problems.append(f"{SUMS}: a line is not \"<sha256>  <path>\": {line!r}")
                continue
            if m.group(2) in listed:
                problems.append(f"{SUMS}: {m.group(2)} listed twice")
            listed[m.group(2)] = m.group(1)
            order.append(m.group(2))
        if order != sorted(order):
            problems.append(f"{SUMS}: the paths are not sorted")
        for rel in sorted(set(found) - {SUMS} - set(listed)):
            problems.append(f"{rel}: not in {SUMS}")
        for rel in sorted(set(listed) - set(found)):
            problems.append(f"{SUMS}: lists {rel}, which is not there")
        for rel in sorted(set(listed) & set(found)):
            if hashlib.sha256(found[rel]).hexdigest() != listed[rel]:
                problems.append(f"{rel}: its SHA-256 is not the one {SUMS} lists")
    if DIST in found and found[DIST] != dist_text(version, found):
        problems.append(f"{DIST}: not the list of the files of dos/ and win1-3/ as they are")

    problems.extend(linked_images(found))
    for rel in sorted(found):
        if not rel.startswith("MANUALS/"):
            continue
        if b"[screenshot:" in found[rel]:
            problems.append(f"{rel}: holds a screenshot placeholder")
        if len(found[rel]) >= MANUAL_LIMIT:
            problems.append(f"{rel}: {len(found[rel])} bytes, not under {MANUAL_LIMIT}")
    for rel, src in REPO_TEXTS:
        if rel in found:
            try:
                want = repo_text(rel, Path(repo) / src)
            except OSError:
                want = None
            if found[rel] != want:
                problems.append(f"{rel}: not {src} of the repository")
    ini = found.get("dos/RDCUSBD.INI")
    if ini is not None and TEST_KEY.search(ini.decode("ascii", "replace")):
        problems.append("dos/RDCUSBD.INI: holds a test build's key")

    pins = None
    if all(rel in found for rel in ("dos/RDCUDOS.SYS", "dos/RDCUCORE.BIN") + IMAGES + MARKED):
        try:
            pins = identity(found)
        except DistError as exc:
            problems.append(str(exc))
    qual_exe = found.get("tools/RDCUQUAL.EXE")
    programs = runtime_programs(found)
    if NOTICE in found and runtime_notice(programs).encode("ascii") not in found[NOTICE]:
        problems.append(f"{NOTICE}: lacks the paragraph on the Open Watcom run-time library for "
                        + ", ".join(rel.rsplit("/", 1)[-1] for rel in programs))
    if pins and NOTICE in found:
        qual_sha = hashlib.sha256(qual_exe).hexdigest() if qual_exe is not None else None
        try:
            dos_commit = tree_commit(repo)
        except DistError as exc:
            problems.append(f"{NOTICE}: this repository's commit cannot be told: {exc}")
        else:
            try:
                want = notice_text(version, dos_commit, pins[0], pins[1], builtin_pins(repo),
                                   qual_sha, programs)
            except DistError as exc:
                want = None
                problems.append(str(exc))
            if want is not None and found[NOTICE] != want:
                problems.append(f"{NOTICE}: not the notice of the commits the images carry "
                                f"(this repository is at {dos_commit})")
    if build is not None and pins:
        try:
            build_of_tree(Path(build), build_files(Path(build)), pins[2], repo, version)
        except DistError as exc:
            problems.append(str(exc))
    nvme = found.get(NVME_LICENSE)
    if nvme is not None:
        for line in NVME_LINES:
            if line not in nvme:
                problems.append(f"{NVME_LICENSE}: lacks \"{line.decode('ascii')}\"")
    lic = found.get(CORE_LICENSE)
    if lic is not None and not lic.startswith(b"Mozilla Public License Version 2.0\r\n"):
        problems.append(f"{CORE_LICENSE}: not the Mozilla Public License 2.0's text")

    if core is not None and pins:
        try:
            if lic is not None and lic != crlf(git_show(core, pins[0], "LICENSE")):
                problems.append(f"{CORE_LICENSE}: not rdc-usb-core's LICENSE at {pins[0]}")
            for rel, name, text in QUAL:
                if text and rel in found and found[rel] != crlf(git_show(core, pins[0], f"rdcuqual/{name}")):
                    problems.append(f"{rel}: not rdcuqual/{name} of rdc-usb-core at {pins[0]}")
        except DistError as exc:
            problems.append(str(exc))
    else:
        print("SKIPPED: LICENSE-core.txt and the RDCUQUAL texts against the core commit "
              "(no --core" + (")" if core is None else ", and no commit read from the images)"))
    if build is not None:
        try:
            made = build_files(Path(build))
            for rel, data in made.items():
                if rel in found and found[rel] != data:
                    problems.append(f"{rel}: not the build's {rel.rsplit('/', 1)[-1]}")
        except DistError as exc:
            problems.append(str(exc))
    else:
        print("SKIPPED: the payload against the build's output (no --build)")
    if EXTENDER_LICENCE in found:
        why = licence_problem(found[EXTENDER_LICENCE])
        if why and found[EXTENDER_LICENCE]:
            problems.append(f"{EXTENDER_LICENCE}: {why}")
    if watcom is not None and qual_exe is not None:
        try:
            if found.get(EXTENDER_LICENCE) != extender_licence(watcom):
                problems.append(f"{EXTENDER_LICENCE}: not {EXTENDER_SOURCE} of the Open Watcom folder")
        except DistError as exc:
            problems.append(str(exc))
    if qual is not None and qual_exe is not None:
        try:
            base = qual_root(qual) / "rdcuqual"
            path = find_file(base, "rdcuqual.exe")
            mapped = find_file(base, QUAL_MAP)
            if path is None or path.read_bytes() != qual_exe:
                problems.append("tools/RDCUQUAL.EXE: not the program of the build of RDCUQUAL")
            elif mapped is None:
                problems.append(f"tools/RDCUQUAL.EXE: the build of RDCUQUAL has no {QUAL_MAP}")
            else:
                why = qual_evidence(qual_exe, mapped.read_text(encoding="ascii", errors="replace"))
                if why:
                    problems.append(f"tools/RDCUQUAL.EXE: {why}")
        except DistError as exc:
            problems.append(str(exc))
    elif qual_exe is not None:
        print("SKIPPED: tools/RDCUQUAL.EXE against the build of RDCUQUAL (no --qual)")
    if watcom is not None and qual_exe is not None and core is not None and pins:
        try:
            why = verify_rebuilt(qual_exe, core, pins[0], watcom)
            if why:
                problems.append(f"tools/RDCUQUAL.EXE: {why}")
        except DistError as exc:
            problems.append(str(exc))
    elif qual_exe is not None and not rebuilt:
        print("SKIPPED: tools/RDCUQUAL.EXE against a rebuild at the core commit (no --rebuild-qual"
              + (" with --core)" if core is None else ")"))
    return problems


def check(args):
    watcom = None
    if args.rebuild_qual:
        if not args.core:
            raise DistError("--rebuild-qual needs --core, the checkout to rebuild RDCUQUAL from")
        watcom = watcom_dir(Path(args.repo), args.watcom)
        if watcom is None:
            raise DistError("--rebuild-qual needs Open Watcom (--watcom, RDCU_WATCOM, WATCOM "
                            "or tools/watcom)")
    problems = check_tree(Path(args.tree), Path(args.repo).resolve(), args.allow_no_qual,
                          build=Path(args.build).resolve() if args.build else None,
                          core=Path(args.core).resolve() if args.core else None,
                          qual=args.qual, watcom=watcom)
    for p in problems:
        print(f"FAIL: {p}")
    print(f"rdcu-dist check: {args.tree}: " + (f"{len(problems)} problem(s)" if problems else "OK"))
    return 1 if problems else 0


def main(argv):
    ap = argparse.ArgumentParser(prog="rdcu-dist.py", description="the download of rdc-usb-dos")
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build", help="assemble the download")
    b.add_argument("--repo", default=str(ROOT))
    b.add_argument("--out", required=True)
    b.add_argument("--build", help="the folder holding dos/ and win/ (default REPO/out)")
    b.add_argument("--core")
    b.add_argument("--qual")
    b.add_argument("--no-qual", action="store_true")
    b.add_argument("--zip", action="store_true")
    b.add_argument("--watcom", help="Open Watcom for the rebuild of RDCUQUAL")
    b.add_argument("--no-rebuild-qual", action="store_true")
    c = sub.add_parser("check", help="check an assembled download")
    c.add_argument("tree")
    c.add_argument("--repo", default=str(ROOT))
    c.add_argument("--build")
    c.add_argument("--core")
    c.add_argument("--qual")
    c.add_argument("--allow-no-qual", action="store_true")
    c.add_argument("--rebuild-qual", action="store_true")
    c.add_argument("--watcom")
    args = ap.parse_args(argv)
    try:
        return build(args) if args.cmd == "build" else check(args)
    except (DistError, OSError) as exc:
        print(f"rdcu-dist: {exc}")
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
