#!/usr/bin/env python3
"""dosranges.py - verify DOS snapshot and USB Tree source-range maps.

The plan checks line coverage and the SHA-1 pins of ranges and edits.
Destinations must be ASCII with CRLF line endings. C and headers are
compared by tokens with comments removed. NASM files are compared line by
line with comments and blank lines removed and spacing made uniform.

Use --map FILE and one of check, make DEST ..., or report. For WINUSB
1.4-pre maps, --source-dir or the map's source_env names the snapshot
copy. Every source file must match its pinned SHA-256 before use. For
the USB Tree map, --source-repo overrides the rdc-usb-windows checkout
named by the map. Only those maps with an independent source are active.

--core DIR names rdc-usb-core for its generic C token tools. The default
is tools/rdc-usb-core if present, then ../rdc-usb-core.
--self-test checks the range engine without a copy of any source.
"""

import argparse
import contextlib
import difflib
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # the sibling module under python -I
import range_plan as R  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
WINUSB12_MAP = os.path.join(HERE, "dos-ranges.json")
ASM_EXT = (".asm", ".inc")
C_EXT = (".c", ".h")
MAX_REPORTED = 20


def read_json(path):
    with open(path, encoding="ascii") as f:
        return json.load(f)


def load_token_tools(core):
    """Read the core's generic token comparator without writing bytecode there."""
    tools = os.path.join(core, "scripts", "arrival")
    if not os.path.isfile(os.path.join(tools, "strip_compare.py")):
        raise SystemExit("dosranges.py: no strip_compare.py in %s" % tools)
    sys.dont_write_bytecode = True
    sys.path.insert(0, tools)
    import arrival_map
    import strip_compare
    return arrival_map, strip_compare


# -- the NASM comparison ------------------------------------------------------

def asm_code(line):
    """A NASM line without its comment, its spaces made one, trimmed."""
    out = []
    q = None
    for c in line:
        if q:
            out.append(c)
            if c == q:
                q = None
            continue
        if c in "'\"`":
            q = c
            out.append(c)
            continue
        if c == ";":
            break
        out.append(c)
    return re.sub(r"[ \t]+", " ", "".join(out)).strip()


def asm_lines(text):
    """(line number, code) for each line of text that holds code."""
    out = []
    for i, ln in enumerate(text.replace("\r\n", "\n").split("\n"), 1):
        c = asm_code(ln)
        if c:
            out.append((i, c))
    return out


def compare_asm(name, built, actual):
    """Differences between the file built from the map and the destination."""
    a = asm_lines(built)
    b = asm_lines(actual)
    if [x for _, x in a] == [x for _, x in b]:
        return []
    out = []
    sm = difflib.SequenceMatcher(None, [x for _, x in a], [x for _, x in b], autojunk=False)
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == "equal":
            continue
        want = a[i1][1] if i1 < len(a) else "(nothing)"
        got = b[j1][1] if j1 < len(b) else "(nothing)"
        line = b[j1][0] if j1 < len(b) else (b[-1][0] if b else 0)
        out.append("%s: %s near destination line %d: the map gives %r, the file has %r"
                   % (name, op, line, want, got))
        if len(out) >= MAX_REPORTED:
            out.append("%s: further differences not listed" % name)
            break
    return out


# -- the map ------------------------------------------------------------------

def read_plan(args):
    m = read_json(args.map)
    if not isinstance(m, dict):
        raise R.MapError("%s: the map is not an object" % args.map)
    if "sources" not in m:
        raise R.MapError("%s: the map has no sources key" % args.map)
    if not isinstance(m["sources"], (list, dict)) or not all(isinstance(src, str) for src in m["sources"]):
        raise R.MapError("%s: the map's sources must be a list of source paths or an object keyed by source path"
                         % args.map)
    if "source_files" not in m:
        if "source_repo" not in m:
            raise R.MapError("%s: the WINUSB 1.2 range map is kept as provenance" % args.map)
        root = args.source_repo or os.path.join(REPO_ROOT, m["source_repo"])
        sources = {}
        for src in m["sources"]:
            ref = "%s:%s" % (m["source_commit"], src)
            try:
                raw = subprocess.check_output(["git", "-C", root, "cat-file", "blob", ref],
                                              stderr=subprocess.PIPE)
                text = raw.decode("ascii" if "source_nonascii" not in m else "latin-1")
                if "source_nonascii" in m:
                    # a byte above 7Fh read as the map's mark: such a line is pinned and
                    # left out, never taken (rdc-nvmewin's src/nvmewin.h has one in a comment)
                    text = "".join(ch if ord(ch) < 0x80 else m["source_nonascii"] for ch in text)
                sources[src] = R.split_lines(text.replace("\r\n", "\n"))
            except (OSError, subprocess.CalledProcessError, UnicodeDecodeError) as e:
                raise R.MapError("%s: cannot read ASCII source from %s" % (ref, root)) from e
            # a map that pins its files by the SHA-256 they have as checked out (a source whose
            # .gitattributes gives every text file CRLF, as rdc-nvmewin's: record 0052, section 12)
            pins = m.get("source_sha256_crlf")
            if pins is not None:
                crlf = raw.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
                if not isinstance(pins, dict) or hashlib.sha256(crlf).hexdigest() != pins.get(src):
                    raise R.MapError("%s: its SHA-256 as checked out is not the map's (%s)"
                                     % (ref, pins.get(src) if isinstance(pins, dict) else None))
        return R.Plan(m, sources)
    root = args.source_dir or os.environ.get(m.get("source_env") or "", "")
    if not root:
        raise R.MapError("%s: a map of %s needs a copy of it: --source-dir, or the "
                         "environment variable %s" % (args.map, m.get("source_project"),
                                                      m.get("source_env")))
    sources = {}
    for src in m["sources"]:
        want = m["source_files"].get(src)
        path = os.path.join(root, *src.split("/"))
        try:
            with open(path, "rb") as f:
                raw = f.read()
        except OSError:
            raise R.MapError("%s: not found in %s" % (src, root))
        if want is None or hashlib.sha256(raw).hexdigest() != want:
            raise R.MapError("%s: its SHA-256 is not the map's (%s)" % (src, want))
        try:
            text = raw.decode("ascii")
        except UnicodeDecodeError:
            raise R.MapError("%s: not ASCII" % src)
        sources[src] = R.split_lines(text.replace("\r\n", "\n"))
    return R.Plan(m, sources)


def read_dest(dest):
    p = os.path.join(REPO_ROOT, dest)
    if not os.path.isfile(p):
        return None
    with open(p, "rb") as f:
        raw = f.read()
    try:
        return raw.decode("ascii")
    except UnicodeDecodeError:
        return raw.decode("latin-1")


def comparer(core):
    am, sc = load_token_tools(core)
    rmap, paths = am.RenameMap(os.path.join(HERE, "renames-winusb.json")), am.PathRules()

    def compare(name, built, actual):
        if name.lower().endswith(ASM_EXT):
            return compare_asm(name, built, actual)
        if name.lower().endswith(C_EXT):
            return sc.compare_c(name, built, actual, rmap, paths)
        return ["%s: no comparison for this kind of file" % name]
    return compare, sc.form_errors


LINKAGE = re.compile(r"^(\S+): static (\w+) \(.*\) is used by (.*); no linkage edit$")


def asm_only_linkage(err):
    """A linkage error of rdc-usb-core's Plan whose users are all NASM files: a C
    function declared static cannot be reached from NASM code, so the name found
    there (a local label such as .geom) is not a use of it"""
    mt = LINKAGE.match(err)
    if not mt:
        return False
    users = [u.strip() for u in mt.group(3).split(",")]
    return all(u.lower().endswith(ASM_EXT) for u in users)


def code_of_c(lines):
    """C lines with their comments removed, a comment over several lines too, and
    their string literals and character constants emptied, in one pass from left
    to right as a compiler reads them: line splices joined first, then a quote
    inside a comment, a comment's marks inside a string or a character constant,
    and an escaped quote are each taken for what they are"""
    text = re.sub(r"\\\r?\n", "", "\n".join(lines))
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            out.append(" ")
        elif c == "/" and text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif c in "\"'":
            i += 1
            while i < n and text[i] != c and text[i] != "\n":
                i += 2 if text[i] == "\\" else 1
            i += 1
            out.append(c + c)
        else:
            out.append(c)
            i += 1
    return "".join(out)


def comment_only_linkage(err, plan):
    """A linkage error of rdc-usb-core's Plan whose name, in each C user it lists,
    stands only in a comment over several lines (which the Plan reads line by
    line) or in a string: no use of the static function (design record 0006,
    section 5)"""
    mt = LINKAGE.match(err)
    if not mt:
        return False
    name = mt.group(2)
    for u in (x.strip() for x in mt.group(3).split(",")):
        if u.lower().endswith(ASM_EXT):
            continue
        if not u.lower().endswith(C_EXT):
            return False
        kept = []
        for r in plan.ranges:
            if r.get("dest") == u:
                kept.extend(plan.kept_lines(r))
        for e in plan.edits:
            if e["dest"] == u and "text" in e:
                kept.extend(e["text"].split("\n"))
        if re.search(r"\b%s\b" % re.escape(name), code_of_c(kept)):
            return False
    return True


def program_of(plan, dest):
    """The program a destination is linked into: the map's "programs" (a name: its
    destinations) names those that are not the DOS driver's; every other destination is
    of one program, the driver and what is built with it"""
    for name, dests in plan.m.get("programs", {}).items():
        if dest in dests:
            return name
    return ""


def other_program_linkage(err, plan):
    """A linkage error of rdc-usb-core's Plan whose users are all linked into other
    programs than the static function's destination (the DOS tool's usage and the
    installer's, say): a static function of one program is never reached from another"""
    mt = LINKAGE.match(err)
    if not mt:
        return False
    mine = program_of(plan, mt.group(1))
    return all(program_of(plan, u.strip()) != mine for u in mt.group(3).split(","))


def own_static_linkage(err, plan):
    """A linkage error of rdc-usb-core's Plan whose every C user defines a static
    function of the same name in its own code (WINUSB's blk.c and cdrom.c each have
    a static setst): each file calls its own, and neither is shared (design record
    0011, section 4). The user's kept lines and edits are read as one text with
    their comments and strings removed, so that a prototype over several lines or
    a definition inside a comment is not taken for one; a definition is the name
    after static, its parameter list, and the body's opening brace"""
    mt = LINKAGE.match(err)
    if not mt:
        return False
    name = mt.group(2)
    defn = re.compile(r"(?:^|[;{}])\s*static\s+[^;={}()]*?\b%s\s*\([^;{}]*\)\s*\{" % re.escape(name))
    for u in (x.strip() for x in mt.group(3).split(",")):
        if not u.lower().endswith(C_EXT):
            return False
        kept = []
        for r in plan.ranges:
            if r.get("dest") == u:
                kept.extend(plan.kept_lines(r))
        for e in plan.edits:
            if e["dest"] == u and "text" in e:
                kept.extend(e["text"].split("\n"))
        if not defn.search(code_of_c(kept)):
            return False
    return True


def kept_source_lines(plan):
    """Count unchanged source lines for each destination with ranges."""
    counts = {}
    for r in plan.ranges:
        dest = r.get("dest")
        if dest is not None:
            counts[dest] = counts.get(dest, 0) + len(plan.kept_lines(r))
    return counts


PROVENANCE = os.path.join(REPO_ROOT, "docs", "provenance", "winusb-arrival.tsv")


def provenance_dests(map_path, provenance=PROVENANCE):
    """the files docs/provenance/winusb-arrival.tsv records as arrived by this map (its rows
    whose evidence is the map's path in this repository), or None when no row names the map"""
    try:
        rel = os.path.relpath(os.path.abspath(map_path), REPO_ROOT).replace(os.sep, "/")
    except ValueError:              # a map on another drive: no row of the provenance names it
        return None
    with open(provenance, "rb") as f:
        lines = f.read().decode("ascii").split("\r\n")
    head = lines[0].split("\t")
    rows = [dict(zip(head, ln.split("\t"))) for ln in lines[1:] if ln]
    out = [r.get("file_here") for r in rows if r.get("evidence") == rel]
    return out or None


def naming_files(map_path, roots=("src", "tests")):
    """the files under src/ and tests/ (their READMEs aside) whose text names the map's file name: each
    destination names in its head comment the map that holds it"""
    name = os.path.basename(map_path)
    pat = re.compile(r"(?<![\w-])%s" % re.escape(name))
    out = []
    for root in roots:
        for d, _, names in os.walk(os.path.join(REPO_ROOT, root)):
            for nm in names:
                if nm.lower() == "readme.md":
                    continue
                path = os.path.join(d, nm)
                with open(path, "rb") as f:
                    if pat.search(f.read().decode("latin-1")):
                        out.append(os.path.relpath(path, REPO_ROOT).replace(os.sep, "/"))
    return sorted(out)


def destination_errors(plan, map_path, provenance=PROVENANCE, naming=None):
    """The map's destinations, held three ways: the list it names in "destinations" is the
    destinations its ranges give (a file written new in its place has no range, so is not
    one); it is the files under src/ and tests/ that name the map (naming, by default
    naming_files); and for a map of the snapshot (one with source_files) it is the files the
    provenance records as arrived by the map, which must record some. A destination whose
    every range is marked left out, or whose ranges go to another name, fails here rather
    than going uncompared."""
    named = plan.m.get("destinations")
    if not isinstance(named, list) or not named or not all(isinstance(d, str) for d in named):
        return ["the map names no list of its destinations (\"destinations\")"]
    if len(set(named)) != len(named):
        return ["the map names a destination twice in its destinations"]
    if not isinstance(plan.ranges, list) or not all(isinstance(r, dict) for r in plan.ranges):
        return ["the map's ranges are not a list of ranges"]
    got = []
    for r in plan.ranges:
        if r.get("dest") is not None and r["dest"] not in got:
            got.append(r["dest"])
    errs = ["%s: named in the map's destinations, given no range" % d for d in named if d not in got]
    errs += ["%s: a range's destination not named in the map's destinations" % d
             for d in got if d not in named]
    files = naming_files(map_path) if naming is None else naming
    errs += ["%s: names this map, not in the map's destinations" % d for d in files if d not in named]
    errs += ["%s: in the map's destinations, does not name this map" % d for d in named if d not in files]
    recorded = provenance_dests(map_path, provenance)
    if recorded is None:
        if "source_files" in plan.m:
            errs.append("no row of the provenance names this map of the snapshot as its evidence")
    else:
        errs += ["%s: arrived by this map as the provenance records it, not in the map's destinations"
                 % d for d in recorded if d not in named]
        errs += ["%s: in the map's destinations, no row of its arrival by this map in the provenance"
                 % d for d in named if d not in recorded]
    return errs


def source_errors(plan):
    errs = [e for e in plan.source_errors() if not asm_only_linkage(e) and not comment_only_linkage(e, plan)
            and not other_program_linkage(e, plan) and not own_static_linkage(e, plan)]
    # the overlap check reads every edit's span: only a map whose edits are well formed reaches it
    return errs if errs else R.overlap_errors(plan)


def run_check(args):
    plan = read_plan(args)
    errs = source_errors(plan)
    for e in errs:
        print("FAIL " + e)
    print("source part: %d files, %d ranges, %d edits; %d failures"
          % (len(plan.m["sources"]), len(plan.ranges) if isinstance(plan.ranges, list) else 0,
             len(plan.edits) if isinstance(plan.edits, list) else 0, len(errs)))
    if not plan.m.get("sources") or not plan.ranges:
        errs.append("the map names no source file or no range")
        print("FAIL " + errs[-1])
    fails = len(errs)
    if errs:
        # a map that fails its own checks is not used to rebuild a destination
        print("ranges check: %d failures" % fails)
        return 1
    kept = kept_source_lines(plan)
    errs = ["%s: carries no unchanged source lines" % dest for dest, count in kept.items() if not count]
    if not kept:
        errs.append("the map carries no line of a source into any destination: nothing would be compared")
    errs.extend(destination_errors(plan, args.map))
    if errs:
        for e in errs:
            print("FAIL " + e)
        print("ranges check: %d failures" % len(errs))
        return 1
    compare, form = comparer(args.core)
    for d in plan.dests():
        r = R.dest_errors(plan, d, read_dest, compare, form)
        if r is None:
            print("FAIL %s: a destination of the map does not exist" % d)
            fails += 1
            continue
        for e in r:
            print("FAIL " + e)
        fails += len(r)
        print("compared: %s, %d differences" % (d, len(r)))
    for f in plan.m.get("written_new", []):
        if read_dest(f["file"]) is None:
            print("FAIL %s: listed as written new, not found" % f["file"])
            fails += 1
        elif not f.get("reason"):
            print("FAIL %s: written new with no reason" % f["file"])
            fails += 1
        else:
            print("written new: %s" % f["file"])
    print("ranges check: %d failures" % fails)
    return 1 if fails else 0


def run_make(args):
    plan = read_plan(args)
    errs = source_errors(plan)
    if errs:
        for e in errs:
            print("FAIL " + e)
        return 1
    for d in args.dests:
        d = d.replace("\\", "/")
        if d not in plan.dests():
            print("FAIL %s: not a destination of the map" % d)
            return 1
        text = plan.build(d).replace("\n", "\r\n")
        if any(ord(c) > 127 for c in text):
            print("FAIL %s: a byte outside ASCII" % d)
            return 1
        p = os.path.join(REPO_ROOT, d)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(text.encode("ascii"))
        print("wrote %s" % d)
    return 0


def run_report(args):
    plan = read_plan(args)
    for d in plan.dests():
        rs = [r for r in plan.ranges if r.get("dest") == d]
        n = sum(r["lines"][1] - r["lines"][0] + 1 for r in rs)
        ne = len([e for e in plan.edits if e["dest"] == d])
        print("%-24s %3d ranges %5d source lines %3d edits" % (d, len(rs), n, ne))
    out = {}
    for r in plan.ranges:
        if r.get("dest") is None:
            k = (r["source"], r["class"])
            out[k] = out.get(k, 0) + r["lines"][1] - r["lines"][0] + 1
    for (s, c), n in sorted(out.items()):
        print("left out: %-18s %-10s %5d lines" % (s, c, n))
    return 0


# -- self-tests ---------------------------------------------------------------

def self_test():
    from unittest.mock import patch

    fails = [0]

    def expect(label, cond):
        if not cond:
            print("FAIL self-test: %s" % label)
            fails[0] += 1

    # the line form
    expect("a comment removed", asm_code("        mov ax, 1   ; one") == "mov ax, 1")
    expect("a ';' inside quotes kept", asm_code("msg db 'a;b', 0 ; c") == "msg db 'a;b', 0")
    expect("a ';' inside double quotes kept", asm_code('m db "x;y"') == 'm db "x;y"')
    expect("a ';' inside backquotes kept", asm_code("m db `x;y`") == "m db `x;y`")
    expect("tabs and spaces made one", asm_code("\tmov\t\tax,  bx") == "mov ax, bx")
    expect("a comment-only line empty", asm_code("   ; only") == "")
    # a static C function named in NASM files only is not a linkage error; named in a C file it is
    expect("a static named only in NASM files passes",
           asm_only_linkage("src/common/x.c: static geom (src/core/blk.c 851) is used by src/dos/a.inc, src/dos/b.asm; "
                            "no linkage edit"))
    expect("a static named in a C file fails",
           not asm_only_linkage("src/common/x.c: static geom (src/core/blk.c 851) is used by src/dos/a.inc, "
                                "src/dos/y.c; no linkage edit"))
    expect("another error is kept", not asm_only_linkage("src/core/blk.c line 3: not placed"))
    # a static C function whose name another C destination has only inside a comment of
    # several lines, or in a string, is not a linkage error; in its code it is

    class OnePlan:
        def __init__(self, lines):
            self.ranges = [{"dest": "src/dos/u.c", "source": "s.c", "lines": [1, len(lines)]}]
            self.edits = []
            self.lines = lines

        def kept_lines(self, r):
            return self.lines
    err = "src/w/x.c: static scroll (src/win/w.c 117) is used by src/dos/u.c; no linkage edit"
    expect("a name only in a comment of several lines passes",
           comment_only_linkage(err, OnePlan(["/* programs", "   have no scroll message */", "int a;"])))
    expect("a name only in a string passes", comment_only_linkage(err, OnePlan(['puts("scroll");'])))
    expect("a name in code fails", not comment_only_linkage(err, OnePlan(["/* x */", "scroll(1);"])))
    # a static C function that the other C destination defines as a static of its own
    # is not a linkage error; one it only calls is
    expect("a static of the same name in the user passes",
           own_static_linkage(err, OnePlan(["static void scroll(int x)", "{", "}", "scroll(1);"])))
    expect("a static only called in the user fails", not own_static_linkage(err, OnePlan(["scroll(1);"])))
    expect("a declaration alone in the user fails",
           not own_static_linkage(err, OnePlan(["static void scroll(int x);", "scroll(1);"])))
    expect("a prototype over two lines in the user fails",
           not own_static_linkage(err, OnePlan(["static void scroll(", "    int x);", "scroll(1);"])))
    expect("a definition only inside a comment of the user fails",
           not own_static_linkage(err, OnePlan(["/* old:", "static void scroll(int x)", "{", "}", "*/", "scroll(1);"])))
    expect("a definition only inside a string, after a quote in a character constant, fails",
           not own_static_linkage(err, OnePlan(["int q = '\"'; const char *s = \";static void scroll() {\";",
                                                "scroll(1);"])))
    expect("a definition between strings holding a comment's marks passes",
           own_static_linkage(err, OnePlan(['const char *a = "/*";', "static void scroll(int x)", "{", "}",
                                            'const char *b = "*/";', "scroll(1);"])))
    expect("an escaped quote keeps a string open",
           not own_static_linkage(err, OnePlan(['const char *s = "\\";static void scroll() {";', "scroll(1);"])))
    expect("a line splice inside a comment hides the next line",
           not own_static_linkage(err, OnePlan(["// old: \\", "static void scroll(int x) {", "}", "scroll(1);"])))
    expect("a definition over several lines in the user passes",
           own_static_linkage(err, OnePlan(["static void", "scroll(int x,", "       int y)", "{", "}", "scroll(1, 2);"])))

    # a static of one program named only in another program's destinations passes
    progs = type("P", (), {"m": {"programs": {"tool": ["src/dostools/t.c", "src/dostools/u.c"]}}})()
    expect("a static named only in another program passes",
           other_program_linkage("src/dostools/t.c: static usage (s.c 9) is used by src/installer/i.c; "
                                 "no linkage edit", progs))
    expect("a static of the driver named only in a program passes",
           other_program_linkage("src/installer/i.c: static usage (s.c 9) is used by src/dostools/u.c; "
                                 "no linkage edit", progs))
    expect("a static named in its own program fails",
           not other_program_linkage("src/dostools/t.c: static usage (s.c 9) is used by src/dostools/u.c, "
                                     "src/installer/i.c; no linkage edit", progs))

    src = ["; head", "        bits 16", "start:  mov ax, 1      ; one",
           "        int 21h", "        ret", "data    db 'a;b', 0"]

    def rng(a, b, dest, cls="A", place=None):
        return {"source": "s.asm", "lines": [a, b], "sha1": R.sha1_text(R.lines_text(src, a, b)),
                "dest": dest, "class": cls, "place": place}

    def edit(kind, lines=None, at=None, text=None):
        e = {"kind": kind, "dest": "d.asm", "source": "s.asm", "reason": "test"}
        if kind == "insert":
            e["at"] = at
            e["sha1"] = R.sha1_text(R.lines_text(src, at[1], at[1]))
        else:
            e["lines"] = lines
            e["sha1"] = R.sha1_text(R.lines_text(src, lines[0], lines[1]))
        if text is not None:
            e["text"] = text
        return e

    def plan(ranges, edits):
        m = {"sources": ["s.asm"], "source_commit": "x", "ranges": ranges, "edits": edits}
        return R.Plan(m, {"s.asm": list(src)})

    def check(p, actual):
        return p.source_errors() + R.overlap_errors(p) + compare_asm("d.asm", p.build("d.asm"), actual)

    base = [rng(1, 5, "d.asm"), rng(6, 6, None, "X", "stays out")]
    ins = edit("insert", at=["after", 3], text="        mov bx, 2")
    rep = edit("replace", lines=[4, 4], text="        int 2Fh")
    good = "; new head\r\n        bits 16\r\nstart: mov ax,1\r\n        mov bx, 2\r\n        int 2Fh\r\n        ret\r\n"
    expect("a complete map passes", not check(plan(base, [ins, rep]), good.replace("ax,1", "ax, 1")))
    expect("a changed comment passes", not check(plan(base, [ins, rep]),
                                              good.replace("ax,1", "ax, 1 ; changed")))
    expect("an added blank line passes", not check(plan(base, [ins, rep]),
                                                good.replace("ax,1", "ax, 1").replace("ret", "\r\nret")))
    expect("a changed operand fails", check(plan(base, [ins, rep]), good.replace("ax,1", "ax, 2")))
    expect("a missing instruction fails", check(plan(base, [ins, rep]),
                                                good.replace("ax,1", "ax, 1").replace("        ret\r\n", "")))
    expect("an added instruction fails", check(plan(base, [ins, rep]),
                                               good.replace("ax,1", "ax, 1") + "        nop\r\n"))
    expect("two lines exchanged fail", check(plan(base, [ins, rep]),
                                             good.replace("ax,1", "ax, 1").replace(
                                                 "        mov bx, 2\r\n        int 2Fh",
                                                 "        int 2Fh\r\n        mov bx, 2")))
    expect("an edit missing from the file fails", check(plan(base, [ins, rep]),
                                                        good.replace("ax,1", "ax, 1").replace("int 2Fh", "int 21h")))
    expect("an instruction hidden in a comment fails",
           check(plan(base, [ins, rep]), good.replace("ax,1", "ax, 1").replace("        ret", "; ret")))
    expect("a line not placed fails", plan(base[:1], [ins, rep]).source_errors())
    changed = plan(base, [ins, rep])
    changed.sources["s.asm"][2] = "start:  mov ax, 3"
    expect("a changed source line fails", changed.source_errors())
    expect("an edit outside the destination's ranges fails",
           plan(base, [ins, rep, edit("delete", lines=[6, 6])]).source_errors())
    expect("an edit with no reason fails",
           plan(base, [ins, dict(rep, reason="")]).source_errors())

    def refuses(p, message):
        return any(message in error for error in source_errors(p))

    expect("ranges must be a list of objects",
           refuses(plan([None], []), "the map's ranges are not a list of ranges"))
    expect("edits must be a list",
           refuses(plan(base, {}), "the map's edits are not a list of objects"))
    expect("each edit must be an object",
           refuses(plan(base, [None]), "the map's edits are not a list of objects"))
    expect("a range needs a source",
           refuses(plan([dict(base[0], source=None), base[1]], []), "a range with no source or no span"))
    expect("a range needs a span",
           refuses(plan([dict(base[0], lines=None), base[1]], []), "a range with no source or no span"))
    expect("a range past the file fails",
           refuses(plan([rng(1, 7, "d.asm")], []), "outside the file"))
    expect("a reversed range fails",
           refuses(plan(base + [rng(3, 2, "d.asm")], []), "outside the file"))
    expect("an edit needs a source",
           refuses(plan(base, [dict(rep, source=None)]), "an edit with no source or no destination"))
    expect("an edit needs a destination",
           refuses(plan(base, [dict(rep, dest=None)]), "an edit with no source or no destination"))
    expect("an edit needs a source that was read",
           refuses(plan(base, [dict(rep, source="missing.asm")]), "source not read"))
    expect("an insertion needs text",
           refuses(plan(base, [edit("insert", at=["after", 3])]), "an insertion with no text"))
    expect("an insertion needs an anchor",
           refuses(plan(base, [dict(ins, at=None)]), "an insertion with no anchor"))
    expect("an anchor needs a side",
           refuses(plan(base, [dict(ins, at=["beside", 3])]), "at must be before or after"))
    expect("an anchor before a line inside another edit's span fails",
           refuses(plan(base, [edit("insert", at=["before", 4], text="nop"),
                               edit("delete", lines=[3, 5])]), "anchor lies inside the span"))
    expect("an anchor after a line inside another edit's span fails",
           refuses(plan(base, [ins, edit("delete", lines=[3, 5])]), "anchor lies inside the span"))
    expect("an anchor outside the destination's ranges fails",
           refuses(plan(base, [edit("insert", at=["after", 6], text="nop")]),
                   "anchor is not in a range of the destination"))
    expect("an anchor with a wrong pin fails",
           refuses(plan(base, [dict(ins, sha1="wrong")]), "anchor's pin does not match"))
    expect("a delete needs a span",
           refuses(plan(base, [dict(edit("delete", lines=[3, 3]), lines=None)]),
                   "an edit with no span"))
    expect("a reversed edit span fails",
           refuses(plan(base, [edit("delete", lines=[4, 3])]), "the edit's span ends before it starts"))
    expect("an edit that crosses ranges fails",
           refuses(plan([rng(1, 3, "d.asm"), rng(4, 6, "d.asm")], [edit("delete", lines=[3, 4])]),
                   "not inside one range of the destination"))
    expect("an edit with a wrong pin fails",
           refuses(plan(base, [dict(rep, sha1="wrong")]), "the pin does not match the source"))
    expect("a replacement needs text",
           refuses(plan(base, [edit("replace", lines=[4, 4])]), "a replacement with no text"))

    def check_refuses(p, *messages):
        output = io.StringIO()
        with patch(__name__ + ".read_plan", return_value=p), contextlib.redirect_stdout(output):
            rc = run_check(argparse.Namespace(map="test.json"))
        failures = [line for line in output.getvalue().splitlines() if line.startswith("FAIL ")]
        return rc == 1 and failures == ["FAIL " + message for message in messages]

    missing_destinations = 'the map names no list of its destinations ("destinations")'
    no_sources = plan([rng(1, 6, "d.asm")], [])
    no_sources.m["sources"] = []
    expect("a map with ranges but no source files reports the combined source or range error",
           check_refuses(no_sources, "s.asm: a range of a file the map does not list",
                         "the map names no source file or no range"))
    no_ranges = plan([], [])
    no_ranges.sources["s.asm"] = []
    expect("a map with an empty source file and no ranges fails",
           check_refuses(no_ranges, "the map names no source file or no range"))
    expect("a map with every range left out fails",
           check_refuses(plan([rng(1, 6, None, "X", "stays out")], []),
                         "the map carries no line of a source into any destination: nothing would be compared",
                         missing_destinations))
    expect("a map with no unchanged source lines or destination list reports both faults",
           check_refuses(plan(base, [edit("replace", lines=[1, 5], text="nop")]),
                         "d.asm: carries no unchanged source lines",
                         missing_destinations))
    # the map's destinations: those it names, and those the provenance records as arrived by it
    two = [rng(1, 3, "d.asm"), rng(4, 5, "e.asm"), rng(6, 6, None, "X", "stays out")]
    expect("a destination keeping no source lines fails even if another keeps some",
           check_refuses(plan(two, [edit("replace", lines=[1, 3], text="nop")]),
                         "d.asm: carries no unchanged source lines", missing_destinations))

    def dplan(ranges, named):
        p = plan(ranges, [])
        if named is not None:
            p.m["destinations"] = named
        return p
    tmpd = tempfile.mkdtemp(prefix="dosranges-")
    try:
        prov = os.path.join(tmpd, "prov.tsv")
        mp = os.path.join(REPO_ROOT, "scripts", "arrival", "x-ranges.json")
        with open(prov, "wb") as f:
            f.write(b"version\tfile_here\tevidence\r\nv\td.asm\tscripts/arrival/x-ranges.json\r\n"
                    b"v\te.asm\tscripts/arrival/x-ranges.json\r\nv\tf.asm\tother\r\n")
        de = ["d.asm", "e.asm"]
        other = os.path.join(tmpd, "y.json")

        def snapshot(p):
            p.m["source_files"] = {}
            return p
        expect("a map whose destinations are named, recorded and name it passes",
               not destination_errors(dplan(two, de), mp, prov, de))
        expect("a map with no destinations named fails", destination_errors(dplan(two, None), mp, prov, de))
        expect("a destination named twice fails",
               destination_errors(dplan(two, de + ["d.asm"]), mp, prov, de))
        dropped = [two[0], dict(two[1], dest=None, place="left out"), two[2]]
        expect("a destination whose every range is left out fails",
               destination_errors(dplan(dropped, de), mp, prov, de))
        expect("a destination left out of the ranges and the list fails by the files that name the map",
               destination_errors(dplan(dropped, ["d.asm"]), other, prov, de))
        expect("a destination left out of the ranges and the list fails by the provenance",
               destination_errors(dplan(dropped, ["d.asm"]), mp, prov, ["d.asm"]))
        nf = dplan(dropped, de)
        nf.m["new_files"] = [{"dest": "e.asm", "text": "x", "reason": "r"}]
        expect("a destination given as a file written new, with no range, fails",
               destination_errors(nf, mp, prov, de))
        expect("a range's destination not named fails",
               destination_errors(dplan(two, ["d.asm"]), other, prov, ["d.asm"]))
        expect("a named destination that does not name the map fails",
               destination_errors(dplan(two, de), other, prov, ["d.asm"]))
        expect("a destination of no row of a map the provenance names fails",
               destination_errors(dplan(two + [rng(6, 6, "f.asm")], de + ["f.asm"]), mp, prov, de + ["f.asm"]))
        expect("a map the provenance does not name, not of the snapshot, is held to its list and its files",
               not destination_errors(dplan(two, de), other, prov, de))
        expect("a map of the snapshot the provenance does not name fails",
               destination_errors(snapshot(dplan(two, de)), other, prov, de))
    finally:
        shutil.rmtree(tmpd, ignore_errors=True)
    # the active maps' destinations, read without a copy of their sources
    for name in ("atst", "boot", "cam", "camprog", "mix", "nvme", "sound", "tree"):
        mp = os.path.join(HERE, name + "-ranges.json")
        try:
            for e in destination_errors(R.Plan(read_json(mp), {}), mp):
                print("FAIL self-test: %s-ranges.json: %s" % (name, e))
                fails[0] += 1
        except (OSError, ValueError, KeyError) as e:
            print("FAIL self-test: %s-ranges.json: %s" % (name, e))
            fails[0] += 1
    try:
        m = read_json(WINUSB12_MAP)
        for r in m["ranges"]:
            if not r.get("class") or (r.get("dest") is None and not r.get("place")):
                print("FAIL self-test: dos-ranges.json %s %s lacks its class or place"
                      % (r["source"], r["lines"]))
                fails[0] += 1
        for e in m.get("edits", []):
            if not e.get("reason"):
                print("FAIL self-test: dos-ranges.json edit %s %s has no reason"
                      % (e["dest"], e.get("lines") or e.get("at")))
                fails[0] += 1
    except (OSError, ValueError) as e:
        print("FAIL self-test: dos-ranges.json: %s" % e)
        fails[0] += 1
    # a map of a snapshot: its files read from a copy, each held to its SHA-256
    tmp = tempfile.mkdtemp(prefix="dosranges-")
    try:
        os.makedirs(os.path.join(tmp, "copy", "src"))
        body = b"        mov ax, 1\r\n        ret\r\n"
        with open(os.path.join(tmp, "copy", "src", "s.asm"), "wb") as f:
            f.write(body)
        smap = {"source_project": "a snapshot", "source_env": "RDCU_SELFTEST_NONE",
                "source_files": {"src/s.asm": hashlib.sha256(body).hexdigest()},
                "sources": ["src/s.asm"], "ranges": [], "edits": []}
        mpath = os.path.join(tmp, "m.json")

        def write_map(m):
            with open(mpath, "wb") as f:
                f.write(json.dumps(m).encode("ascii"))

        def snap(m, sdir):
            write_map(m)
            a = argparse.Namespace(map=mpath, source_dir=sdir)
            try:
                return read_plan(a)
            except R.MapError:
                return None
        p = snap(smap, os.path.join(tmp, "copy"))
        expect("a snapshot's file read, CR LF made LF",
               p is not None and p.sources["src/s.asm"] == ["        mov ax, 1", "        ret"])
        expect("a snapshot's sources may be an object",
               snap(dict(smap, sources={"src/s.asm": None}), os.path.join(tmp, "copy")) is not None)
        bad_sources = "the map's sources must be a list of source paths or an object keyed by source path"
        malformed = [
            ("a map without sources", {"source_files": {}}, "the map has no sources key"),
            ("a map with null sources", dict(smap, sources=None), bad_sources),
            ("a map with string sources", dict(smap, sources="src/s.asm"), bad_sources),
            ("a map with a non-path source", dict(smap, sources=[None]), bad_sources),
            ("a null map", None, "the map is not an object"),
            ("an array map", [], "the map is not an object"),
        ]
        for label, m, message in malformed:
            write_map(m)
            output = io.StringIO()
            argv = ["dosranges.py", "check", "--map", mpath, "--source-dir", os.path.join(tmp, "copy")]
            with patch.object(sys, "argv", argv), contextlib.redirect_stdout(output):
                rc = main()
            expect(label, rc == 1 and output.getvalue().splitlines() == ["FAIL %s: %s" % (mpath, message)])
        expect("a snapshot's file of another SHA-256 refused",
               snap(dict(smap, source_files={"src/s.asm": "0" * 64}), os.path.join(tmp, "copy")) is None)
        expect("a snapshot's file not found refused", snap(smap, os.path.join(tmp, "none")) is None)
        os.environ.pop("RDCU_SELFTEST_NONE", None)
        expect("a snapshot with no copy named refused", snap(smap, None) is None)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("dosranges.py self-test: %d failures" % fails[0])
    return 1 if fails[0] else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", nargs="?", choices=["check", "make", "report"])
    ap.add_argument("dests", nargs="*")
    tools_core = os.path.join(REPO_ROOT, "tools", "rdc-usb-core")
    ap.add_argument("--core", default=tools_core if os.path.isdir(tools_core) else os.path.normpath(os.path.join(REPO_ROOT, "..", "rdc-usb-core")))
    ap.add_argument("--source-repo", default=None)
    ap.add_argument("--source-dir", default=None)
    ap.add_argument("--map")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if args.command and not args.map:
        ap.error("--map is required")
    if args.command:
        run = {"check": run_check, "make": run_make, "report": run_report}[args.command]
        try:
            return run(args)
        except (R.MapError, OSError, ValueError) as e:
            print("FAIL " + str(e))
            return 1
    ap.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main())
