#!/usr/bin/env python3
"""check-switches.py - the switches check (roadmap task 12.1).

Every switch a program of this repository reads is documented in
docs/using/. The settings check (scripts/check-settings.py) reads the DOS
driver's command line, the profile settings of the Windows programs and the
names the cores ask the DOS host for; this check reads the switches it does
not read, and holds each to a row in the section of its page that documents
that program, whose first cell names it in a code span ("/NAME", with the
rest after a colon where the switch takes one: "/DISK:n"). The transfer
tool also documents options in numbered steps beginning with "Add" and
the option in a code span.

What is read:
  - the C programs' argument loops: RDCUTRDO.EXE (src/dostools/rdcuinfo.c,
    the loop in main and the case labels of its view switch), RDCUBNCH.EXE
    (src/dostools/rdcubrun.c, bn_args), RDCUXFER.EXE (src/dostools/rdcuxfr.c,
    parse and the operations table), RDCUSERP.EXE (src/dostools/rdcuserp.c,
    parse), RDCUMKB.EXE (src/dostools/rdcumkb.c,
    its loop), RDCUINS.EXE and RDCUUNI.EXE (src/installer/rdcusetu.c, the
    loop in main and the one in uninstall), RDCUGRP.EXE
    (src/installer/rdcugrp.c, WinMain as far as its /U and /R) and RDCUWHL.EXE
    (src/wintools/rdcuwhl.c, WinMain as far as its /U). A switch is a
    character constant a case label or an equality comparison tests, or a
    string literal a comparison call reads. The transfer tool uses prefix
    calls and takes operation names from the first field of each table row.
  - the CD device's line: RDCUCD.SYS (src/cdrom/rdcucd.asm, the routine
    parse_n): each letter the routine compares against is a switch.
  - the loader's file: RDCUBOOT.BIN (src/boot/rdcuboot.asm, the table
    cfg_tab): each name the table holds is a switch.

This is a guard, not a parser of C or of assembly, and it fails closed: in
the part of each program it reads, every character constant and every string
literal must be accounted for. A character constant tested by equality or by
a case label is a switch and must be documented; one tested by a range
comparison or used in arithmetic is a bound or an offset; the separators and
other literals each program is told about ("allow") are no switch. A string
literal is a switch where a string comparison takes it, and one of the
literals the program is told about is no switch. Any other literal, an
escape the check does not decode, a routine or table that is not found, and a
part of a program that yields no switch stop it. What it does not see: a
switch read without one of the forms above (a comparison against a value, a
loop over a string, a table other than cfg_tab), a switch of a program not
listed here, and a table row of a document other than the pages named here
(the DOS driver's own page is the settings check's). Those are read by a
reader, not by this guard.

Each switch must be documented by a row in the section of its program's page
that documents that program, whose first cell names it in a code span. A page
that documents more than one program (the installer, the uninstaller and the
Uninstall item share one; the maker and the loader share another) is read
section by section, so that a switch of one program is not counted as
documented by another program's row of the same name. A row in a section of
one of these pages that names a switch no program of that section reads is
refused, so that a stray row and a switch left in another program's section
are caught. Before any file is read, the cases below run on small trees in
memory, each with the problem it must find, so that a check whose catching
has not been seen to work proves nothing by finding the tree clean.

    python scripts/check-switches.py [--self-test] [--root DIR]

--self-test runs the cases only. --root checks another tree (default: this
repository). Exit 0 when nothing is refused, 1 otherwise. Run by both builds
before anything is built.

Python 3.5 or later, standard library only; the builds run it with -I -B.
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))

DOCS = "docs/using/"


# What each program's part is, the page it is documented on, and the section
# of that page that documents it: a page that holds more than one program is
# read section by section, so that a switch of one program cannot be
# documented by the other's row of the same name. "allow" holds the character
# constants that are no switch (the separators, the colon of a value, the
# space RDCUGRP checks after /U) and the string literals that are no switch,
# each with its reason in "why".
MODELS = [
    dict(program="RDCUDOS.SYS", path="src/dos/rdcuinit.inc", kind="asmdecl",
         routine="rdcu_switches", partial=True,
         doc=DOCS + "dos-driver-switches.md", section="# The switches of the DOS driver",
         why="the INIT parser declarations; check-settings.py also checks the option tables"),
    dict(program="RDCUTRDO.EXE", path="src/dostools/rdcuinfo.c", kind="c",
         start="for (i = 1; i < argc; i++)", end="if (_dos_allocmem",
         case="switch (a[1] | 0x20)", allow_chars="/-", allow_strings=(),
         doc=DOCS + "dos-tool.md", section="## Running it",
         why="the argument loop and the view letters of the switch that follows it"),
    dict(program="RDCUBNCH.EXE", path="src/dostools/rdcubrun.c", kind="c",
         start="int bn_args(int argc, char **argv", end=None,
         allow_chars="/-:", allow_strings=(),
         doc=DOCS + "dos-benchmark.md", section="## Running it",
         why="its argument parser"),
    dict(program="RDCUXFER.EXE", path="src/dostools/rdcuxfr.c", kind="c",
         start="static int parse(int argc, char **argv", end=None,
         allow_chars="/-", allow_strings=(), compare="prefix", table="operations[] =",
         doc=DOCS + "dos-usb-transfers.md", section="# Generic USB transfers, RDCUXFER.EXE",
         ordered_doc=True, why="the argument parser and its operation names"),
    dict(program="RDCUSERP.EXE", path="src/dostools/rdcuserp.c", kind="c",
         start="static int parse(int argc, char **argv", end=None,
         allow_chars="/-", allow_strings=("COM",), compare="switch_is",
         doc=DOCS + "dos-serial-view.md", section="## Running it",
         why="its argument parser"),
    dict(program="RDCUMKB.EXE", path="src/dostools/rdcumkb.c", kind="c",
         start="int main(int argc, char **argv)", end="if (!got) {",
         allow_chars="/-:", allow_strings=(),
         doc=DOCS + "dos-usb-boot.md", section="## Running the maker",
         why="its argument loop"),
    dict(program="RDCUINS.EXE", path="src/installer/rdcusetu.c", kind="c",
         start="for (i = 1; i < argc; i++)", end="say(PKG \" setup",
         allow_chars="/-", allow_strings=(" ",),
         doc=DOCS + "dos-driver-install.md", section="## Running the installer",
         why="the argument loop of the installer's main; the space is what it writes between the driver's switches after /O"),
    dict(program="RDCUUNI.EXE", path="src/installer/rdcusetu.c", kind="c",
         start="for (i = 1; i < argc; i++)", start_index=1, end="if (windows_running()) {",
         allow_chars="/-", allow_strings=(),
         doc=DOCS + "dos-driver-install.md", section="## Running the uninstaller",
         why="the argument loop of the uninstaller"),
    dict(program="RDCUGRP.EXE", path="src/installer/rdcugrp.c", kind="c",
         start="int PASCAL WinMain(", end="GetProfileString(GRPSEC, GRPKEY",
         allow_chars="/- ", allow_strings=("RdcUsbGrp",),
         doc=DOCS + "dos-driver-install.md", section="## The Uninstall item",
         why="WinMain as far as its /U and /R; RdcUsbGrp is its window class"),
    dict(program="RDCUWHL.EXE", path="src/wintools/rdcuwhl.c", kind="c",
         start="int PASCAL WinMain(", end="hInst = hi;",
         allow_chars="/-", allow_strings=("RdcUsbWheelClass",),
         doc=DOCS + "win3-mouse.md", section="## The helper's switch",
         why="WinMain as far as its /U; RdcUsbWheelClass is the window class the /U looks for"),
    dict(program="RDCUCD.SYS", path="src/cdrom/rdcucd.asm", kind="asmcmp",
         routine="parse_n", allow_chars="/:0 ",
         doc=DOCS + "dos-cd-drives.md", section="## The switch of RDCUCD.SYS",
         why="the routine that reads its DEVICE= line; ':' is the separator, '0' the base of a digit"
             " and ' ' the bound of the characters a number may end at"),
    dict(program="RDCUBOOT.BIN", path="src/boot/rdcuboot.asm", kind="asmtab",
         table="cfg_tab",
         doc=DOCS + "dos-usb-boot.md", section="## RDCUBOOT.CFG",
         why="the table of the switches its RDCUBOOT.CFG may hold"),
]

SOURCE_EXT = (".c", ".h", ".asm", ".inc", ".md")


def strip_asm(line):
    """The code of a NASM line: a comment after ';' outside quotes removed
    (NASM quotes with ', " and `)."""
    out = []
    q = None
    esc = False
    for ch in line:
        if q:
            out.append(ch)
            if q == "`" and esc:
                esc = False
            elif q == "`" and ch == "\\":
                esc = True
            elif ch == q:
                q = None
        elif ch in "'\"`":
            q = ch
            out.append(ch)
        elif ch == ";":
            break
        else:
            out.append(ch)
    return "".join(out).rstrip()


def c_code(text):
    """C source with comments blanked (the line count kept) and the strings
    left."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                if text[j] == "\\":
                    j += 1
                j += 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                if text[j] == "\\":
                    j += 1
                j += 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(ch if ch == "\n" else " " for ch in text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def brace_block(text, pos):
    """The braced block that opens at or after pos, its braces taken with
    literals skipped; None when there is none or it does not end."""
    i = text.find("{", pos)
    if i < 0:
        return None
    depth = 0
    j = i
    n = len(text)
    while j < n:
        c = text[j]
        if c in "\"'":
            q = c
            j += 1
            while j < n and text[j] != q:
                if text[j] == "\\":
                    j += 1
                j += 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
        j += 1
    return None


def switch_name(s):
    """The name of a switch a string literal names: letters and digits, one
    colon allowed at the end for the switch that takes a value; None for a
    literal that is not one."""
    if re.match(r"^[A-Za-z][A-Za-z0-9]*:?$", s):
        return s.rstrip(":").upper()
    return None


def c_literals(body, model, problems, path):
    """The switches of one part of a C program, and what the guard refuses."""
    names = set()
    allow_chars = set(model.get("allow_chars", ""))
    allow_strings = set(model.get("allow_strings", ()))
    compared = set()
    compare = model.get("compare", "str[a-z]*cmp")
    for m in re.finditer(r"\b(" + compare + r")\s*\(([^()]*)\)", body):
        for s in re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2)):
            nm = switch_name(s)
            if nm is None:
                problems.append("%s (%s): a switch name the check cannot read: \"%s\"" % (path, model["program"], s))
                continue
            compared.add(s)
            names.add(nm)
    for m in re.finditer(r"'(\\.|[^'\\])'", body):
        ch = m.group(1)
        if len(ch) != 1:
            problems.append("%s (%s): a character constant the check does not read: '%s'" % (path, model["program"], ch))
            continue
        if ch in allow_chars:
            continue
        before = body[max(0, m.start() - 16):m.start()]
        after = body[m.end():m.end() + 16]
        if re.search(r"\bcase\s*$", before):
            names.add(ch.upper())
            continue
        if re.search(r"(==|!=)\s*$", before) or re.match(r"\s*(==|!=)", after):
            names.add(ch.upper())
            continue
        if re.search(r"(<=|>=|<|>)\s*$", before) or re.match(r"\s*(<=|>=|<|>)", after):
            continue
        if re.search(r"[-+]\s*$", before) or re.match(r"\s*[-+]", after):
            continue
        problems.append("%s (%s): a character constant the check cannot account for: '%s' (a switch in a form "
                        "the check does not read, or a constant it must be told)" % (path, model["program"], ch))
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', body):
        s = m.group(1)
        if s in allow_strings or s in compared:
            continue
        problems.append("%s (%s): a string constant the check cannot account for: \"%s\" (a switch in a form the "
                        "check does not read, or a constant it must be told)" % (path, model["program"], s))
    return names


def extract_c(model, text, problems):
    """The switches of a C program's named part."""
    path = model["path"]
    code = c_code(text)
    start = -1
    pos = 0
    for _ in range(model.get("start_index", 0) + 1):
        start = code.find(model["start"], pos)
        if start < 0:
            break
        pos = start + 1
    if start < 0:
        problems.append("%s (%s): the part the check reads is not found: %s" % (path, model["program"], model["start"]))
        return set()
    if model.get("end"):
        end = code.find(model["end"], start)
        if end < 0:
            problems.append("%s (%s): the end of the part the check reads is not found: %s"
                            % (path, model["program"], model["end"]))
            end = len(code)
        body = code[start:end]
    else:
        body = brace_block(code, start)
        if body is None:
            problems.append("%s (%s): the part the check reads does not end" % (path, model["program"]))
            return set()
    names = c_literals(body, model, problems, path)
    if model.get("case"):
        at = code.find(model["case"])
        if at < 0:
            problems.append("%s (%s): the switch the check reads is not found: %s"
                            % (path, model["program"], model["case"]))
        else:
            blk = brace_block(code, at)
            if blk is None:
                problems.append("%s (%s): the switch the check reads does not end" % (path, model["program"]))
            else:
                for m in re.finditer(r"\bcase\s+'((?:\\.|[^'\\]))'\s*:", blk):
                    names.add(m.group(1).upper())
    if model.get("table"):
        names.update(c_operations(code, model, problems))
    return names


def c_operations(code, model, problems):
    """Read the name, help string and operand count of each operation row."""
    table = model["table"]
    at = code.find(table)
    block = brace_block(code, at) if at >= 0 else None
    if block is None:
        problems.append("%s (%s): operation table not found: %s"
                        % (model["path"], model["program"], table))
        return set()
    body = block[1:-1]
    row = re.compile(r'\s*\{\s*"(\?|[A-Za-z][A-Za-z0-9]*)"\s*,\s*"(?:[^"\\]|\\.)*"'
                     r'\s*,\s*[0-9]+\s*\}\s*(?:,|(?=$))')
    names = {m.group(1).upper() for m in row.finditer(body)}
    if not names or row.sub("", body).strip():
        problems.append("%s (%s): cannot read every row of the operation table: %s"
                        % (model["path"], model["program"], table))
    return names


def asm_routine(text, label):
    """The lines of one routine: from its label to the next line that starts
    in column 1 with a name that is not a local label; None if absent."""
    lines = [l.rstrip("\r") for l in text.split("\n")]
    start = None
    for i, ln in enumerate(lines):
        if re.match(r"^%s:" % re.escape(label), ln):
            start = i
            break
    if start is None:
        return None
    end = len(lines)
    for j in range(start + 1, len(lines)):
        if re.match(r"^[A-Za-z_][A-Za-z0-9_]*", lines[j]):
            end = j
            break
    return [strip_asm(l) for l in lines[start:end]]


def extract_asmcmp(model, text, problems):
    """The switches of an assembly routine: each letter it compares against."""
    path = model["path"]
    body_lines = asm_routine(text, model["routine"])
    if body_lines is None:
        problems.append("%s (%s): the routine the check reads is not found: %s"
                        % (path, model["program"], model["routine"]))
        return set()
    body = "\n".join(body_lines)
    names = set()
    allow_chars = set(model.get("allow_chars", ""))
    for m in re.finditer(r"'([^']*)'", body):
        ch = m.group(1)
        if ch in allow_chars:
            continue
        before = body[max(0, m.start() - 24):m.start()]
        if len(ch) == 1 and ch.isalpha() and re.search(r"\bcmp\s+al\s*,\s*$", before):
            names.add(ch.upper())
            continue
        problems.append("%s (%s): a character constant the check cannot account for: '%s' (a switch in a form "
                        "the check does not read, or a constant it must be told)" % (path, model["program"], ch))
    if '"' in body or "`" in body:
        problems.append("%s (%s): a string constant the check cannot account for in the routine the check reads"
                        % (path, model["program"]))
    return names


def extract_asmtab(model, text, problems):
    """The switches of an assembly table: each name it holds."""
    path = model["path"]
    lines = [strip_asm(l.rstrip("\r")) for l in text.split("\n")]
    start = None
    for i, ln in enumerate(lines):
        if re.match(r"^%s:" % re.escape(model["table"]), ln):
            start = i
            break
    if start is None:
        problems.append("%s (%s): the table the check reads is not found: %s"
                        % (path, model["program"], model["table"]))
        return set()
    names = set()
    ended = False
    for ln in lines[start + 1:]:
        code = ln.strip()
        if not code:
            continue
        m = re.match(r"^db\s+'([^']*)'\s*,\s*0$", code)
        if m:
            s = m.group(1)
            if not re.match(r"^/[A-Za-z0-9]+:?$", s):
                problems.append("%s (%s): %s holds a switch name the check cannot read: '%s'"
                                % (path, model["program"], model["table"], s))
                continue
            names.add(s[1:].rstrip(":").upper())
            continue
        if re.match(r"^db\s+0$", code):
            ended = True
            break
        if re.match(r"^dw\s+\w+$", code):
            continue
        problems.append("%s (%s): %s holds a line the check cannot read: %s"
                        % (path, model["program"], model["table"], code))
    if not ended:
        problems.append("%s (%s): %s does not end with 'db 0'" % (path, model["program"], model["table"]))
    if not names and ended:
        problems.append("%s (%s): %s holds no switch" % (path, model["program"], model["table"]))
    return names


def base_of(span):
    """The switch a code span of a row's first cell names: /NAME and /NAME:x
    both NAME, upper case; None for a span that names none."""
    s = span.strip()
    if not s.startswith("/"):
        return None
    s = s[1:]
    if s.startswith("?"):
        return "?"
    m = re.match(r"[A-Za-z0-9]+", s)
    return m.group(0).upper() if m else None


def doc_rows(files):
    """The switch spans of table rows and designated numbered steps."""
    rows = []
    ordered_docs = {model["doc"] for model in MODELS if model.get("ordered_doc")}
    for path in sorted(files):
        if not (path.startswith(DOCS) and path.endswith(".md")):
            continue
        section = None
        for ln in files[path].split("\n"):
            ln = ln.rstrip("\r")
            if ln.startswith("#"):
                section = ln.rstrip()
                continue
            if path in ordered_docs:
                step = re.match(r"^\d+\. Add `(/[^`]+)` ", ln)
                if step:
                    rows.append((path, section, [step.group(1)], ln))
                ln = ln.lstrip()
            if not ln.startswith("|"):
                continue
            cells = [c.strip() for c in ln.strip().strip("|").split("|")]
            if len(cells) < 2 or set(cells[0]) <= set("-: "):
                continue
            rows.append((path, section, re.findall(r"`([^`]+)`", cells[0]), ln))
    return rows


def declared_switches(text, label):
    match = re.search(r"^" + re.escape(label) + r":\s*\n(.*?)(?=^\w+:|\Z)",
                      text, re.M | re.S)
    if match is None:
        return set()
    return set(name.upper() for name in re.findall(r"^\s*;\s*switch:\s*/([A-Z0-9]+)", match.group(1), re.M))


def check_tree(files):
    problems = []
    switches = {}
    for model in MODELS:
        text = files.get(model["path"])
        if text is None:
            problems.append("%s (%s): the file the check reads is missing: %s"
                            % (model["path"], model["program"], model["path"]))
            switches[model["program"]] = set()
            continue
        if model["kind"] == "c":
            names = extract_c(model, text, problems)
        elif model["kind"] == "asmcmp":
            names = extract_asmcmp(model, text, problems)
        elif model["kind"] == "asmdecl":
            names = declared_switches(text, model["routine"])
        else:
            names = extract_asmtab(model, text, problems)
        switches[model["program"]] = names
        if not names:
            problems.append("%s (%s): no switch was found; the part the check reads must name at least one"
                            % (model["path"], model["program"]))
    rows = doc_rows(files)
    documented = {}
    for path, section, spans, ln in rows:
        for span in spans:
            b = base_of(span)
            if b is not None:
                documented.setdefault((path, section), set()).add(b)
    for model in MODELS:
        here = documented.get((model["doc"], model["section"]), set())
        for name in sorted(switches.get(model["program"], ())):
            if name not in here:
                problems.append("%s reads /%s and docs/using does not document it on %s under '%s'"
                                % (model["program"], name, model["doc"], model["section"]))
    pages = {}
    for model in MODELS:
        if model.get("partial"):
            continue
        pages.setdefault(model["doc"], {}).setdefault(model["section"], set()).update(
            switches.get(model["program"], set()))
    for page in sorted(pages):
        if page not in files:
            problems.append("%s is missing" % page)
            continue
        for path, section, spans, ln in rows:
            if path != page:
                continue
            for span in spans:
                b = base_of(span)
                if b is None:
                    continue
                if section not in pages[page]:
                    problems.append("%s documents the switch %s under '%s', a section no program of this "
                                    "page is documented in" % (path, span, section))
                elif b not in pages[page][section]:
                    problems.append("%s documents the switch %s under '%s', which no program of that "
                                    "section reads" % (path, span, section))
    return problems


# ---- the cases: a small tree in memory that passes, and one planted change
# each, with the problem it must raise.

GOOD = {
    "src/dos/rdcuinit.inc": "rdcu_switches:\n        ; switch: /XFERPOOL:n\n        ret\n",
    DOCS + "dos-driver-switches.md": "# The switches of the DOS driver\n\n| `/XFERPOOL:n` | Reservation |\n",
    "src/dostools/rdcuinfo.c": (
        "int main(int argc, char **argv)\n"
        "{\n"
        "    char *a = NULL;\n"
        "    for (i = 1; i < argc; i++)\n"
        "        if (argv[i][0] == '/' || argv[i][0] == '-') {\n"
        "            a = argv[i];\n"
        "            break;\n"
        "        }\n"
        "    if (a && a[1] == '?')\n"
        "        return 0;\n"
        "    if (_dos_allocmem(1, &seg))\n"
        "        return 1;\n"
        "    switch (a[1] | 0x20) {\n"
        "    case 'h':\n"
        "        return 0;\n"
        "    }\n"
        "}\n"
    ),
    "src/dostools/rdcubrun.c": (
        "int bn_args(int argc, char **argv, struct bn_args *a, const char **bad)\n"
        "{\n"
        "    for (i = 1; i < argc; i++) {\n"
        "        const char *s = argv[i];\n"
        "        int c, ok = 1;\n"
        "        if (s[0] != '/' && s[0] != '-') {\n"
        "            if (s[0] >= 'A' && s[0] <= 'Z')\n"
        "                ok = 0;\n"
        "        } else {\n"
        "            c = upper(s[1]);\n"
        "            if (c == '?' && !s[2]) return 0;\n"
        "            if (c == 'N' && !s[2]) a->only = 1;\n"
        "            else if (s[1] == 0 || s[2] != ':') ok = 0;\n"
        "        }\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
    ),
    "src/dostools/rdcuxfr.c": (
        "static const struct { const char *name, *help; unsigned operands; } operations[] = {\n"
        '    {"?", "/? Show help.", 0},\n'
        '    {"LIST", "/LIST List devices.", 0}\n'
        "};\n"
        "static int parse(int argc, char **argv, struct xf_args *a)\n"
        "{\n"
        "    if (*s != '/' && *s != '-') return XF_USAGE;\n"
        '    if (prefix(s, "TIME:")) return set_time(a, s + 5);\n'
        "    return lookup(operations, s);\n"
        "}\n"
    ),
    "src/dostools/rdcumkb.c": (
        "int main(int argc, char **argv)\n"
        "{\n"
        "    for (i = 1; i < argc; i++) {\n"
        "        char *a = argv[i];\n"
        "        if ((a[0] == '/' || a[0] == '-') && (a[1] == 'U' || a[1] == 'u') && !a[2]) {\n"
        "            undo = 1;\n"
        "        } else if ((a[0] == '/' || a[0] == '-') && (a[1] == 'Y' || a[1] == 'y') && !a[2]) {\n"
        "            yes = 1;\n"
        "        } else if (!got && a[1] == ':' && !a[2]) {\n"
        "            drive = 1;\n"
        "            got = 1;\n"
        "        } else {\n"
        "            usage();\n"
        "            return a[1] == '?' ? 0 : 1;\n"
        "        }\n"
        "    }\n"
        "    if (!got) {\n"
        "        usage();\n"
        "        return 1;\n"
        "    }\n"
        "}\n"
    ),
    "src/installer/rdcusetu.c": (
        "int main(int argc, char **argv)\n"
        "{\n"
        "    for (i = 1; i < argc; i++) {\n"
        "        char *a = argv[i];\n"
        "        if (a[0] == '/' || a[0] == '-') {\n"
        "            if (!stricmp(a + 1, \"O\")) {\n"
        "                break;\n"
        "            } else if (!strnicmp(a + 1, \"W:\", 2) && a[3]) {\n"
        "                win[0] = 0;\n"
        "            } else if (!stricmp(a + 1, \"NOWIN\")) {\n"
        "                nowin = 1;\n"
        "            } else if (!stricmp(a + 1, \"ALL\")) {\n"
        "                allwin = 1;\n"
        "            } else if (!stricmp(a + 1, \"DOS\")) {\n"
        "                dosdrv = 1;\n"
        "            } else if (!stricmp(a + 1, \"STD\")) {\n"
        "                std_mode = 1;\n"
        "            } else {\n"
        "                usage();\n"
        "                return a[1] == '?' ? 0 : 1;\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    say(PKG \" setup\\n\\n\");\n"
        "    if (windows_running()) {\n"
        "        return 2;\n"
        "    }\n"
        "}\n"
        "\n"
        "static int uninstall(int argc, char **argv)\n"
        "{\n"
        "    for (i = 1; i < argc; i++) {\n"
        "        char *a = argv[i];\n"
        "        if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, \"K\"))\n"
        "            keep = 1;\n"
        "        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, \"REBOOT\"))\n"
        "            reboot_after = 1;\n"
        "        else if ((a[0] == '/' || a[0] == '-') && !stricmp(a + 1, \"Y\"))\n"
        "            yes = 1;\n"
        "        else if ((a[0] == '/' || a[0] == '-') && !strnicmp(a + 1, \"W:\", 2) && a[3])\n"
        "            win[0] = 0;\n"
        "        else {\n"
        "            usage();\n"
        "            return (a[1] == '?') ? 0 : 1;\n"
        "        }\n"
        "    }\n"
        "    if (windows_running()) {\n"
        "        return 2;\n"
        "    }\n"
        "}\n"
    ),
    "src/installer/rdcugrp.c": (
        "int PASCAL WinMain(HANDLE hi, HANDLE hp, LPSTR cl, int show)\n"
        "{\n"
        "    (void)show;\n"
        "    if ((cl[0] == '/' || cl[0] == '-') && (cl[1] == 'U' || cl[1] == 'u') && cl[2] == ' ')\n"
        "        return 0;\n"
        "    if ((cl[0] == '/' || cl[0] == '-') && (cl[1] == 'R' || cl[1] == 'r'))\n"
        "        return 0;\n"
        "    GetProfileString(GRPSEC, GRPKEY, \"\", val, sizeof(val));\n"
        "}\n"
    ),
    "src/wintools/rdcuwhl.c": (
        "int PASCAL WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show)\n"
        "{\n"
        "    (void)show;\n"
        "    if (hprev) {\n"
        "        if (cmd && (cmd[0] == '/' || cmd[0] == '-') && (cmd[1] == 'u' || cmd[1] == 'U')) {\n"
        "            HWND old = FindWindow(\"RdcUsbWheelClass\", NULL);\n"
        "            if (old) PostMessage(old, WM_CLOSE, 0, 0);\n"
        "        }\n"
        "        return 0;\n"
        "    }\n"
        "    hInst = hi;\n"
        "}\n"
    ),
    "src/cdrom/rdcucd.asm": (
        "parse_n:\n"
        "        cmp al, '/'\n"
        "        jne .next\n"
        "        lodsb\n"
        "        and al, 0DFh\n"
        "        cmp al, 'N'\n"
        "        jne .next\n"
        "        cmp al, ':'\n"
        "        lodsb\n"
        "        sub al, '0'\n"
        "        cmp al, 1\n"
        "        ret\n"
        "print:  push ax\n"
    ),
    "src/boot/rdcuboot.asm": (
        "cfg_tab:\n"
        "        db '/DISK:', 0\n"
        "        dw o_disk\n"
        "        db '/WAIT:', 0\n"
        "        dw o_wait\n"
        "        db 0\n"
        "read_cfg:\n"
    ),
    "docs/using/dos-tool.md": (
        "# The DOS tool\n"
        "\n"
        "## Running it\n"
        "\n"
        "| Switch | What it shows |\n"
        "|---|---|\n"
        "| `/H` | Every controller |\n"
        "| `/?` | The usage |\n"
    ),
    "docs/using/dos-benchmark.md": (
        "# The benchmark\n"
        "\n"
        "## Running it\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/N` | Raw |\n"
        "| `/?` | The usage |\n"
    ),
    "src/dostools/rdcuserp.c": (
        "static int parse(int argc, char **argv)\n"
        "{ if (argv[1][1] == '?') return 1;\n"
        "  return switch_is(argv[1] + 1, \"RATE\") ? 0 : -1; }\n"
    ),
    "docs/using/dos-serial-view.md": (
        "# The serial port view\n"
        "## Running it\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/?` | The usage |\n"
        "| `/RATE` | Set or query |\n"
    ),
    "docs/using/dos-usb-transfers.md": (
        "# Generic USB transfers, RDCUXFER.EXE\n"
        "\n"
        "1. Pick one operation.\n"
        "\n"
        "   | Operation | What it does |\n"
        "   |---|---|\n"
        "   | `/?` | Show help. |\n"
        "   | `/LIST` | List devices. |\n"
        "\n"
        "2. Add `/TIME:ms` to set a timeout.\n"
    ),
    "docs/using/dos-driver-install.md": (
        "# Installing and removing the driver\n"
        "\n"
        "## Running the installer\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/O` | The driver's switches |\n"
        "| `/W:windir` | One Windows |\n"
        "| `/ALL` | Every Windows |\n"
        "| `/NOWIN` | The DOS driver only |\n"
        "| `/STD` | Real and standard mode |\n"
        "| `/DOS` | The line in CONFIG.SYS |\n"
        "| `/?` | The usage |\n"
        "\n"
        "## Running the uninstaller\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/K`, `/Y` | Keep the files; no questions |\n"
        "| `/REBOOT` | Restart |\n"
        "| `/W:windir` | One Windows |\n"
        "| `/?` | The usage |\n"
        "\n"
        "## The Uninstall item\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/U` | The Uninstall item |\n"
        "| `/R` | Before SETUP.EXE's Remove |\n"
    ),
    "docs/using/dos-usb-boot.md": (
        "# Starting DOS from a USB disk\n"
        "\n"
        "## Running the maker\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/U` | Puts the boot sector back |\n"
        "| `/Y` | No questions |\n"
        "| `/?` | The usage |\n"
        "\n"
        "## RDCUBOOT.CFG\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/DISK:n` | The n-th disk |\n"
        "| `/WAIT:s` | Waits |\n"
    ),
    "docs/using/dos-cd-drives.md": (
        "# USB CD and DVD drives\n"
        "\n"
        "## The switch of RDCUCD.SYS\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/N:n` | Makes n units |\n"
    ),
    "docs/using/win3-mouse.md": (
        "# The mouse driver and the helper\n"
        "\n"
        "## The helper's switch\n"
        "\n"
        "| Switch | What it does |\n"
        "|---|---|\n"
        "| `/U` | Ends the helper |\n"
    ),
}


def mutate(*edits, **kw):
    files = dict(GOOD)
    for path, old, new in edits:
        if path not in files or old not in files[path]:
            raise AssertionError("self-test case is stale: %r not in %s" % (old, path))
        files[path] = files[path].replace(old, new, 1)
    for path in kw.get("drop", ()):
        del files[path]
    for path, text in kw.get("add", ()):
        files[path] = text
    return files


CASES = [
    ("a complete tree", GOOD, None),
    ("a dispatch letter not documented",
     mutate(("src/dostools/rdcuinfo.c", "    case 'h':\n", "    case 'h':\n    case 'z':\n")),
     "RDCUTRDO.EXE reads /Z and docs/using does not document it"),
    ("a string switch of the installer not documented",
     mutate(("src/installer/rdcusetu.c", "\"NOWIN\"", "\"FAST\"")),
     "RDCUINS.EXE reads /FAST and docs/using does not document it"),
    ("a string switch of the uninstaller not documented",
     mutate(("src/installer/rdcusetu.c", "\"REBOOT\"", "\"QUICK\"")),
     "RDCUUNI.EXE reads /QUICK and docs/using does not document it"),
    ("a character switch of the benchmark not documented",
     mutate(("src/dostools/rdcubrun.c", "if (c == 'N'", "if (c == 'X'")),
     "RDCUBNCH.EXE reads /X and docs/using does not document it"),
    ("a transfer operation not documented",
     mutate(("src/dostools/rdcuxfr.c", '"LIST",', '"SCAN",')),
     "RDCUXFER.EXE reads /SCAN and docs/using does not document it"),
    ("a transfer option whose numbered step is gone",
     mutate(("docs/using/dos-usb-transfers.md", "2. Add `/TIME:ms` to set a timeout.\n", "")),
     "RDCUXFER.EXE reads /TIME and docs/using does not document it"),
    ("a character switch of the maker not documented",
     mutate(("src/dostools/rdcumkb.c", "(a[1] == 'Y' || a[1] == 'y')", "(a[1] == 'Q' || a[1] == 'q')")),
     "RDCUMKB.EXE reads /Q and docs/using does not document it"),
    ("a switch of the CD device not documented",
     mutate(("src/cdrom/rdcucd.asm", "        cmp al, ':'\n", "        cmp al, ':'\n        cmp al, 'X'\n")),
     "RDCUCD.SYS reads /X and docs/using does not document it"),
    ("a switch of the loader not documented",
     mutate(("src/boot/rdcuboot.asm", "        db 0\n", "        db '/FAST', 0\n        dw o_fast\n        db 0\n")),
     "RDCUBOOT.BIN reads /FAST and docs/using does not document it"),
    ("a switch of the Uninstall item not documented",
     mutate(("src/installer/rdcugrp.c", "cl[1] == 'U' || cl[1] == 'u'", "cl[1] == 'V' || cl[1] == 'v'")),
     "RDCUGRP.EXE reads /V and docs/using does not document it"),
    ("a switch of the helper not documented",
     mutate(("src/wintools/rdcuwhl.c", "cmd[1] == 'u' || cmd[1] == 'U'", "cmd[1] == 'q' || cmd[1] == 'Q'")),
     "RDCUWHL.EXE reads /Q and docs/using does not document it"),
    ("a switch whose row is gone",
     mutate(("docs/using/dos-tool.md", "| `/H` | Every controller |\n", "")),
     "RDCUTRDO.EXE reads /H and docs/using does not document it"),
    ("a row of a page no program of it reads",
     mutate(("docs/using/dos-benchmark.md", "| `/N` | Raw |\n", "| `/N` | Raw |\n| `/GONE` | Nothing |\n")),
     "documents the switch /GONE under '## Running it', which no program of that section reads"),
    ("a switch on the wrong page",
     mutate(("docs/using/dos-tool.md", "| `/H` | Every controller |\n", ""),
            ("docs/using/win3-mouse.md", "| `/U` | Ends the helper |\n", "| `/U` | Ends the helper |\n| `/H` | Every controller |\n")),
     "documents the switch /H under '## The helper's switch'"),
    ("a switch documented only in another program's section",
     mutate(("docs/using/dos-driver-install.md",
             "| `/W:windir` | One Windows |\n"
             "| `/ALL` | Every Windows |\n",
             "| `/ALL` | Every Windows |\n")),
     "RDCUINS.EXE reads /W and docs/using does not document it"),
    ("the usage switch of one program documented only for the other",
     mutate(("docs/using/dos-driver-install.md",
             "| `/DOS` | The line in CONFIG.SYS |\n"
             "| `/?` | The usage |\n",
             "| `/DOS` | The line in CONFIG.SYS |\n")),
     "RDCUINS.EXE reads /? and docs/using does not document it"),
    ("a switch shared by two programs documented in one section only",
     mutate(("docs/using/dos-driver-install.md",
             "| `/W:windir` | One Windows |\n"
             "| `/?` | The usage |\n",
             "| `/W:windir` | One Windows |\n")),
     "RDCUUNI.EXE reads /? and docs/using does not document it"),
    ("a switch of the loader documented only for the maker",
     mutate(("docs/using/dos-usb-boot.md", "| `/DISK:n` | The n-th disk |\n", "")),
     "RDCUBOOT.BIN reads /DISK and docs/using does not document it"),
    ("a switch of the maker documented only for the loader",
     mutate(("docs/using/dos-usb-boot.md", "| `/U` | Puts the boot sector back |\n", "")),
     "RDCUMKB.EXE reads /U and docs/using does not document it"),
    ("a switch row in another program's section",
     mutate(("docs/using/dos-driver-install.md", "| `/DOS` | The line in CONFIG.SYS |\n", ""),
            ("docs/using/dos-driver-install.md", "| `/REBOOT` | Restart |\n",
             "| `/REBOOT` | Restart |\n| `/DOS` | The line in CONFIG.SYS |\n")),
     "documents the switch /DOS under '## Running the uninstaller'"),
    ("a switch row before any section",
     mutate(("docs/using/dos-tool.md", "# The DOS tool\n", "| `/Z` | Nothing |\n\n# The DOS tool\n")),
     "documents the switch /Z under 'None'"),
    ("a literal the check cannot account for",
     mutate(("src/wintools/rdcuwhl.c", "    hInst = hi;\n", "    x = 'z';\n    hInst = hi;\n")),
     "a character constant the check cannot account for: 'z'"),
    ("a string literal the check cannot account for",
     mutate(("src/wintools/rdcuwhl.c", "    hInst = hi;\n", "    x = FindWindow(\"Another\", NULL);\n    hInst = hi;\n")),
     "a string constant the check cannot account for: \"Another\""),
    ("a character constant with an escape",
     mutate(("src/wintools/rdcuwhl.c", "    hInst = hi;\n", "    x = '\\n';\n    hInst = hi;\n")),
     "a character constant the check does not read"),
    ("a switch name the check cannot read",
     mutate(("src/installer/rdcusetu.c", "\"NOWIN\"", "\"NO WIN\"")),
     "a switch name the check cannot read: \"NO WIN\""),
    ("a comment is no literal",
     mutate(("src/wintools/rdcuwhl.c", "    (void)show;\n", "    (void)show;  /* x = 'z'; FindWindow(\"Another\", NULL); */\n")),
     None),
    ("the part of a program not found",
     mutate(("src/dostools/rdcubrun.c", "int bn_args(", "int bn_argz(")),
     "the part the check reads is not found"),
    ("the end of a program's part not found",
     mutate(("src/wintools/rdcuwhl.c", "    hInst = hi;\n", "")),
     "the end of the part the check reads is not found"),
    ("the case switch not found",
     mutate(("src/dostools/rdcuinfo.c", "switch (a[1] | 0x20)", "switch (a[1])")),
     "the switch the check reads is not found"),
    ("the CD routine not found",
     mutate(("src/cdrom/rdcucd.asm", "parse_n:", "parse_m:")),
     "the routine the check reads is not found: parse_n"),
    ("a character constant of the CD routine the check cannot account for",
     mutate(("src/cdrom/rdcucd.asm", "        and al, 0DFh\n", "        mov bl, 'x'\n")),
     "a character constant the check cannot account for: 'x'"),
    ("the loader's table not found",
     mutate(("src/boot/rdcuboot.asm", "cfg_tab:", "cfg_table:")),
     "the table the check reads is not found: cfg_tab"),
    ("the loader's table without its end",
     mutate(("src/boot/rdcuboot.asm", "        db 0\n", "")),
     "does not end with 'db 0'"),
    ("a line of the loader's table the check cannot read",
     mutate(("src/boot/rdcuboot.asm", "        db 0\n", "        times 2 db 9\n        db 0\n")),
     "cfg_tab holds a line the check cannot read"),
    ("a name of the loader's table that is no switch",
     mutate(("src/boot/rdcuboot.asm", "        db 0\n", "        db 'FAST', 0\n        dw o_fast\n        db 0\n")),
     "cfg_tab holds a switch name the check cannot read: 'FAST'"),
    ("a source file missing",
     mutate(drop=["src/wintools/rdcuwhl.c"]),
     "the file the check reads is missing"),
    ("a page missing",
     mutate(drop=["docs/using/dos-usb-boot.md"]),
     "docs/using/dos-usb-boot.md is missing"),
    ("a lower-case row names the switch",
     mutate(("docs/using/dos-tool.md", "| `/H` |", "| `/h` |")),
     None),
    ("a row naming two switches documents both",
     mutate(("docs/using/dos-driver-install.md", "| `/K`, `/Y` | Keep the files; no questions |\n",
             "| `/K` | Keep the files |\n| `/Y` | No questions |\n")),
     None),
    ("a program with no switch",
     mutate(("src/dostools/rdcuinfo.c", "    case 'h':\n", ""),
            ("src/dostools/rdcuinfo.c", "    if (a && a[1] == '?')\n", "    if (0)\n")),
     "no switch was found; the part the check reads must name at least one"),
]


def self_test():
    for what, files, want in CASES:
        got = check_tree(files)
        if want is None:
            if got:
                print("ERROR: switches check self-test: %s: %d problems found, none expected, the first: %s. "
                      "The check is broken; nothing was checked." % (what, len(got), got[0]))
                return None
        else:
            if not any(want in p for p in got):
                print("ERROR: switches check self-test: %s: no problem holding '%s' was raised (%d raised). "
                      "The check is broken; nothing was checked." % (what, want, len(got)))
                return None
    return len(CASES)


def read_tree(root):
    """The files the check reads, as text, by their path from the root."""
    files = {}
    for sub in ("src", "docs/using"):
        base = os.path.join(root, *sub.split("/"))
        for d, dirs, names in os.walk(base):
            dirs.sort()
            for n in sorted(names):
                full = os.path.join(d, n)
                rel = os.path.relpath(full, root).replace(os.sep, "/")
                if not rel.endswith(SOURCE_EXT):
                    continue
                with open(full, "rb") as f:
                    files[rel] = f.read().decode("ascii", "replace")
    return files


def check_program(files, model):
    """The switches of one program, for the count only (check_tree has
    already refused any problem)."""
    text = files.get(model["path"])
    if text is None:
        return set()
    problems = []
    if model["kind"] == "c":
        return extract_c(model, text, problems)
    if model["kind"] == "asmcmp":
        return extract_asmcmp(model, text, problems)
    if model["kind"] == "asmdecl":
        return declared_switches(text, model["routine"])
    return extract_asmtab(model, text, problems)


def main(argv):
    root = REPO
    only_cases = False
    args = list(argv)
    while args:
        a = args.pop(0)
        if a == "--self-test":
            only_cases = True
        elif a == "--root" and args:
            root = os.path.abspath(args.pop(0))
        else:
            print("usage: check-switches.py [--self-test] [--root DIR]")
            return 2
    cases = self_test()
    if cases is None:
        return 1
    if only_cases:
        print("OK: switches check self-test: %d cases" % cases)
        return 0
    try:
        files = read_tree(root)
    except OSError as e:
        print("ERROR: switches check: a file could not be read: %s" % e)
        return 1
    problems = check_tree(files)
    if problems:
        print("ERROR: switches check: every switch a program reads must be documented in docs/using/:")
        for p in problems:
            print("  " + p)
        return 1
    count = sum(len(check_program(files, m)) for m in MODELS)
    print("OK: switches check: %d switches of %d programs, each documented (%d self-test cases)"
          % (count, len(MODELS), cases))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
