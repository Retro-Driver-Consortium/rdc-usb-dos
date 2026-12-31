#!/usr/bin/env python3
"""check-titles.py - every program's title is "RDC <program> <version>".

  python check-titles.py

The titles are src/wintools/rdcutitl.h's, each "RDC <program> " and the version of
src/installer/rdcuver.h. Under src/wintools and src/dostools a window with a title bar takes
one of them, and so does a message box, unless it is one of the dialogs named below; the DOS
full-screen Tree writes one on its title row. A window that is never shown keeps its own
name and is listed here. Setup's own titles are not looked at here. The banners the drivers,
the loader and the DOS programs print at their start, and the build text programs read, are
held to the same version; an assembler file holds it as a literal, which this check compares. The self-test runs first,
on altered copies of the sources in memory.
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TITLES = "src/wintools/rdcutitl.h"
# program's source -> the title it must use
PROGRAMS = {
    "src/wintools/rdcucam.c": "RDCU_TITLE_CAMERA",
    "src/wintools/rdcumix.c": "RDCU_TITLE_MIXER",
    "src/wintools/rdcutree.c": "RDCU_TITLE_TREE",
    "src/wintools/rdcutr12.c": "RDCU_TITLE_TREE",
    "src/wintools/rdcuwhl.c": "RDCU_TITLE_WHEEL",
    "src/wintools/rdcucmt.c": "RDCU_TITLE_COMM",
    "src/dostools/rdcutrfs.c": "RDCU_TITLE_TREE",
}
VERSION = "src/installer/rdcuver.h"
# source -> the banner it must hold; {v} is the version of rdcuver.h
BANNERS = {
    "src/dos/rdcudos.asm": "%define BANNER          'RDC USB Driver for DOS {v}'",
    "src/cdrom/rdcucd.asm": "db 'RDC USB CD/DVD Driver {v}', 13, 10, '$'",
    "src/boot/rdcuboot.asm": "db 'RDC USB Boot {v} - starts DOS from a USB disk the BIOS cannot start', 10, 0",
    "src/dos/rdcuapid.c": 'static const char build[] = "RDCUDOS " RDCU_PKG_VERSION;',
    "src/dostools/rdcuatst.c": '"RDC USB Sound Test " RDCU_PKG_VERSION "\\n"',
    "src/dostools/rdcubnch.c": 'printf("RDC USB Disk Read Benchmark " RDCU_PKG_VERSION "\\n");',
    "src/dostools/rdcuinfo.c": 'printf("RDC USB Driver Status " RDCU_PKG_VERSION "\\n");',
}
# the program each title names
NAMES = {
    "RDCU_TITLE_TREE": "USB Tree",
    "RDCU_TITLE_CAMERA": "Camera Viewer",
    "RDCU_TITLE_MIXER": "USB Volume Control",
    "RDCU_TITLE_WHEEL": "USB Wheel Helper",
    "RDCU_TITLE_COMM": "COMM Test",
}
# the message boxes of small dialogs inside a program, which keep their titles: how many each has
DIALOGS = {
    "src/wintools/rdcutree.c": {'"Safe removal"': 3, '"Mouse speed"': 2},
    "src/wintools/rdcutr12.c": {'"Safe removal"': 2, '"Mouse speed"': 2},
}
# windows never shown: (source, class argument, title argument)
HIDDEN = {
    ("src/wintools/rdcuwhl.c", '"RdcUsbWheelClass"', '"RDCUWHL"'),
    ("src/wintools/rdcutim.c", '"RDCUTIM"', '"RDCUTIM"'),
    ("src/wintools/rdcucmt.c", "class_name", '"RDCU COMM Test"'),
    ("src/wintools/rdcuwhl.c", '"RdcUsbWheelMark"', '""'),     # the autoscroll mark, no title bar
}
# the child controls whose text a program sets; any other window is taken for its own
CONTROLS = re.compile(r"hText|hCtl\[.*\]|htxt\[.*\]")
# a program whose title goes through a constant of its own
ALIASES = {"src/wintools/rdcucmt.c": "title"}


def strip_comments(text):
    return re.sub(r'("(?:\\.|[^"\\\n])*")|/\*.*?\*/|//[^\n]*',
                  lambda m: m.group(1) or " ", text, flags=re.S)


def live(text):
    """The text without its comments and its "#if 0" blocks."""
    out, stack = [], []
    for line in strip_comments(text).splitlines():
        word = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b\s*(.*)", line)
        if word and word.group(1) in ("if", "ifdef", "ifndef"):
            stack.append(word.group(1) == "if" and word.group(2).strip() == "0")
        elif word and word.group(1) in ("elif", "else") and stack:
            stack[-1] = False
        elif word and word.group(1) == "endif" and stack:
            stack.pop()
        if not any(stack):
            out.append(line)
    return "\n".join(out)


def arguments(text, at):
    """The arguments of the call whose "(" is at text[at]."""
    depth, out, cur, i = 0, [], "", at
    while i < len(text):
        c = text[i]
        if c == '"':
            m = re.compile(r'"(?:\\.|[^"\\])*"').match(text, i)
            cur += m.group(0)
            i = m.end()
            continue
        if c == "(":
            depth += 1
            if depth == 1:
                i += 1
                continue
        elif c == ")":
            depth -= 1
            if depth == 0:
                out.append(cur.strip())
                return out
        if c == "," and depth == 1:
            out.append(cur.strip())
            cur = ""
        else:
            cur += c
        i += 1
    return out


def check(files):
    bad = []
    header = live(files.get(TITLES, ""))
    if '#include "../installer/rdcuver.h"' not in header:
        bad.append(f"{TITLES}: the version is not taken from src/installer/rdcuver.h")
    names = re.findall(r"^[ \t]*#[ \t]*(?:define|undef)[ \t]+(\w+)", header, re.M)
    if re.search(r"^[ \t]*#[ \t]*undef\b", header, re.M) or "RDCU_PKG_VERSION" in names or len(names) != len(set(names)):
        bad.append(f"{TITLES}: a name is undefined, defined twice or the version defined here")
    defines = dict(re.findall(r"^#define (RDCU_TITLE_\w+)[ \t]+(.*?)\s*$", header, re.M))
    for name in sorted(set(PROGRAMS.values())):
        if defines.get(name) != f'"RDC {NAMES[name]} " RDCU_PKG_VERSION':
            bad.append(f'{TITLES}: {name} is not "RDC {NAMES[name]} " RDCU_PKG_VERSION')
    for path in sorted(files):
        if not path.endswith(".c"):
            continue
        text = live(files[path])
        want = PROGRAMS.get(path)
        good = {want} if want else set()
        alias = ALIASES.get(path)
        if alias:
            if re.search(r"static const char %s\[\] = %s;" % (alias, want), text):
                good.add(alias)
            else:
                bad.append(f"{path}: {alias} is not {want}")
        for name in re.findall(r"^[ \t]*#[ \t]*(?:define|undef)[ \t]+(RDCU_TITLE_\w+|RDCU_PKG_VERSION|title\b)", text, re.M):
            bad.append(f"{path}: {name} is defined or undefined here")
        if want and not re.search(r'#include "(\.\./wintools/)?rdcutitl\.h"', text):
            bad.append(f"{path}: rdcutitl.h is not included")
        for m in re.finditer(r"\bCreateWindow(Ex)?A?\s*\(", text):
            args = arguments(text, m.end() - 1)[1 if m.group(1) else 0:]
            if len(args) < 3:
                bad.append(f"{path}: a CreateWindow call the check cannot read")
                continue
            if "WS_CHILD" in args[2] or ((path, args[0], args[1]) in HIDDEN
                                         and not re.search(r"WS_CAPTION|WS_OVERLAPPEDWINDOW", args[2])):
                continue
            if args[1] not in good:
                bad.append(f"{path}: a window titled {args[1]}, not {want}")
        for m in re.finditer(r"\bSetWindowText\s*\(", text):     # a program's own window, renamed later
            args = arguments(text, m.end() - 1)
            if not CONTROLS.fullmatch(args[0]) and args[1:] != [want]:
                bad.append(f"{path}: {args[0]}, no listed control, is given the text {args[1:]}, not {want}")
        if re.search(r"\bWM_SETTEXT\b", text):
            bad.append(f"{path}: WM_SETTEXT, which the check cannot read")
        dialogs = {}
        for m in re.finditer(r"\bMessageBox(Ex)?A?\s*\(", text):
            args = arguments(text, m.end() - 1)
            if len(args) >= 3 and args[2] not in good:
                dialogs[args[2]] = dialogs.get(args[2], 0) + 1
        if dialogs != DIALOGS.get(path, {}):
            bad.append(f"{path}: message boxes not titled {want}: {dialogs}; listed: {DIALOGS.get(path, {})}")
    bad += check_banners(files)
    tree = live(files.get("src/dostools/rdcutrfs.c", ""))
    rows = re.findall(r"\bput\s*\(\s*0\s*,\s*0\s*,\s*([^,]*?)\s*,", tree)     # every draw at the title row's corner
    if not rows or any(row != '" " RDCU_TITLE_TREE' for row in rows):
        bad.append("src/dostools/rdcutrfs.c: the title row is not RDCU_TITLE_TREE")
    return bad


def check_banners(files):
    bad = []
    m = re.search(r'^#define RDCU_PKG_VERSION "([0-9.]+)"', files.get(VERSION, ""), re.M)
    if not m:
        return [f"{VERSION}: no RDCU_PKG_VERSION"]
    for path, banner in sorted(BANNERS.items()):
        text = files.get(path, "")
        if path.endswith(".c"):
            text = live(text)
        want = banner.replace("{v}", m.group(1))
        if not any(want in line and not line.lstrip().startswith((";", "//", "/*")) for line in text.splitlines()):
            bad.append(f"{path}: the banner is not {want}")
        if path.endswith(".c") and '#include "../installer/rdcuver.h"' not in text:
            bad.append(f"{path}: the version is not taken from {VERSION}")
    return bad


def read_tree():
    paths = [ROOT / TITLES, ROOT / VERSION]
    paths += [ROOT / p for p in BANNERS if not p.startswith("src/dostools/")]
    for d in ("src/wintools", "src/dostools"):
        paths += sorted((ROOT / d).glob("*.c"))
    return {p.relative_to(ROOT).as_posix(): p.read_text(encoding="latin-1") for p in paths}


def self_test(files):
    m = re.search(r'^#define RDCU_PKG_VERSION "([0-9.]+)"', files.get(VERSION, ""), re.M)
    v = m.group(1) if m else "?"
    altered = [
        (TITLES, '"RDC USB Tree " RDCU_PKG_VERSION', '"USB Tree (RDC) " RDCU_PKG_VERSION'),
        (TITLES, '"RDC Camera Viewer " RDCU_PKG_VERSION', '"RDC Camera Viewer"'),
        (TITLES, '"RDC USB Volume Control " RDCU_PKG_VERSION', '"RDC USB Volume Control 0.1.2.0"'),
        (TITLES, '#include "../installer/rdcuver.h"', ""),
        ("src/wintools/rdcucam.c", '"RDCUCAM", RDCU_TITLE_CAMERA', '"RDCUCAM", "RDCU Camera"'),
        ("src/wintools/rdcumix.c", "RDCU_TITLE_MIXER, MB_OK", '"RDCUMIX", MB_OK'),
        ("src/wintools/rdcutr12.c", '"RdcUsbTree", RDCU_TITLE_TREE', '"RdcUsbTree", "USB Tree (RDC)"'),
        ("src/wintools/rdcuwhl.c", "RDCU_TITLE_WHEEL, MB_OK", '"RDCUWHL", MB_OK'),
        ("src/wintools/rdcucmt.c", "= RDCU_TITLE_COMM;", '= "RDCU COMM Test";'),
        ("src/dostools/rdcutrfs.c", '" " RDCU_TITLE_TREE', '" USB Tree (RDC)"'),
        ("src/dostools/rdcutrfs.c", 'put(0, 0, " " RDCU_TITLE_TREE,', 'put(0, 0, " USB Tree", 0, 0); (void)(" " RDCU_TITLE_TREE,'),
        (TITLES, '#define RDCU_TITLE_TREE', '#undef RDCU_PKG_VERSION\n#define RDCU_PKG_VERSION ""\n#define RDCU_TITLE_TREE'),
        ("src/dostools/rdcutrfs.c", 'put(0, 0, " " RDCU_TITLE_TREE,', 'put(0, 0, " USB Tree",\n#if 0\nput(0, 0, " " RDCU_TITLE_TREE,\n#endif\n'),
        ("src/dostools/rdcutrfs.c", 'put(0, 0, " " RDCU_TITLE_TREE,', '\n#if 1\nput(0, 0, " USB Tree", 0, 0);\n#else\nput(0, 0, " " RDCU_TITLE_TREE, 0, 0);\n#endif\nput(0, 1, '),
        ("src/dostools/rdcutrfs.c", 'put(0, 0, " " RDCU_TITLE_TREE,', 'put(0, 0,\n        " USB Tree", 0, 0);\nput(0, 1, '),
        ("src/wintools/rdcutree.c", '#include "rdcutitl.h"', '#include "rdcutitl.h"\nvoid f(void) { SetWindowText(hMain, "USB Tree"); }'),
        ("src/wintools/rdcumix.c", '#include "rdcutitl.h"', '#include "rdcutitl.h"\nvoid f(void) { SetWindowText(hw, "USB Volume Control"); }'),
        ("src/wintools/rdcutree.c", '#include "rdcutitl.h"', '#include "rdcutitl.h"\nvoid f(void) { hText = CreateWindow("EDIT", NULL, WS_POPUP | WS_BORDER | WS_DLGFRAME, 0); }'),
        (TITLES, '"RDC COMM Test " RDCU_PKG_VERSION', '"RDC USB Tree " RDCU_PKG_VERSION'),
        ("src/wintools/rdcutree.c", "RDCU_TITLE_TREE, MB_OK", '"Mouse speed", MB_OK'),
        ("src/wintools/rdcutree.c", 'CreateWindow("RdcUsbTree", RDCU_TITLE_TREE,', 'CreateWindow(tree_class, "USB Tree",'),
        ("src/wintools/rdcutree.c", '#include "rdcutitl.h"', '#include "rdcutitl.h"\n#define RDCU_PKG_VERSION ""'),
        (VERSION, f'"{v}"', f'"{v}.9"'),
        ("src/dos/rdcudos.asm", f"'RDC USB Driver for DOS {v}'", "'RDCUDOS (draft)'"),
        ("src/cdrom/rdcucd.asm", f"CD/DVD Driver {v}", "CD/DVD Driver"),
        ("src/boot/rdcuboot.asm", f"RDC USB Boot {v}", f"RDC USB Boot {v}.9"),
        ("src/dos/rdcuapid.c", '"RDCUDOS " RDCU_PKG_VERSION', '"RDCUDOS 0.1.2.0"'),
        ("src/dostools/rdcuinfo.c", '"RDC USB Driver Status "', '"RDCUTRDO "'),
        ("src/dostools/rdcuinfo.c", 'printf("RDC USB Driver Status " RDCU_PKG_VERSION "\\n");',
         '/* printf("RDC USB Driver Status " RDCU_PKG_VERSION "\\n"); */ printf("RDCUTRDO\\n");'),
    ]
    bad = []
    for path, old, new in altered:
        if old not in files.get(path, ""):
            bad.append(f"self-test: {path} has no {old!r} to alter")
            continue
        if not check(dict(files, **{path: files[path].replace(old, new, 1)})):
            bad.append(f"self-test: {path} with {new!r} is not refused")
    return bad, len(altered)


def main():
    files = read_tree()
    bad, n = self_test(files)
    bad += check(files)
    for line in bad:
        print("FAIL: titles: " + line)
    if not bad:
        print(f"OK: titles: {len(PROGRAMS)} programs; {n} altered copies refused")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
