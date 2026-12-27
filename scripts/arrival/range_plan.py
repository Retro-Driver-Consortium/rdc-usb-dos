# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, you can obtain one at https://mozilla.org/MPL/2.0/.
"""Validate source-line coverage and edits, and reconstruct destinations.

Adapted from rdc-usb-core. See docs/legal-provenance.md.
"""

import hashlib
import re

KINDS = ("insert", "delete", "replace")
ASM_EXT = (".asm", ".inc")
STATIC_DEF = re.compile(r"^static\s+[^;=(]*?\b([A-Za-z_]\w*)\s*\(")
IDENT = re.compile(r"[A-Za-z_]\w*")


class MapError(Exception):
    pass


def sha1_text(text):
    return hashlib.sha1(text.encode("ascii")).hexdigest()


def split_lines(text):
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    return lines


def lines_text(lines, a, b):
    return "\n".join(lines[a - 1:b])


class Plan:
    """The map with its sources read: sources maps a source path to its lines."""

    def __init__(self, m, sources):
        self.m = m
        self.sources = sources
        self.ranges = m["ranges"]
        self.edits = m.get("edits", [])

    # -- the source part ------------------------------------------------
    def source_errors(self):
        errs = []
        if not isinstance(self.ranges, list) or not all(isinstance(r, dict) for r in self.ranges):
            return ["the map's ranges are not a list of ranges"]
        for r in self.ranges:
            ln = r.get("lines")
            if not isinstance(r.get("source"), str) or not isinstance(ln, list) or len(ln) != 2 or \
                    not all(isinstance(x, int) for x in ln):
                errs.append("a range with no source or no span [first, last]: %r" % (r,))
        if errs:
            return errs                 # every check below reads each range's source and span
        for src in self.m["sources"]:
            if src not in self.sources:
                errs.append("%s: not read" % src)
                continue
            n = len(self.sources[src])
            seen = [0] * (n + 1)
            for r in self.ranges:
                if r["source"] != src:
                    continue
                a, b = r["lines"]
                if a < 1 or b > n or a > b:
                    errs.append("%s %d-%d: outside the file (%d lines)" % (src, a, b, n))
                    continue
                for i in range(a, b + 1):
                    seen[i] += 1
                if sha1_text(lines_text(self.sources[src], a, b)) != r.get("sha1"):
                    errs.append("%s %d-%d: the pin does not match the source" % (src, a, b))
                if r.get("dest") is None and not r.get("place"):
                    errs.append("%s %d-%d: left out with no place" % (src, a, b))
                if not r.get("class"):
                    errs.append("%s %d-%d: no class" % (src, a, b))
            for i in range(1, n + 1):
                if seen[i] == 0:
                    errs.append("%s line %d: not placed" % (src, i))
                elif seen[i] > 1:
                    errs.append("%s line %d: placed %d times" % (src, i, seen[i]))
        for r in self.ranges:
            if r["source"] not in self.m["sources"]:
                errs.append("%s: a range of a file the map does not list" % r["source"])
        if not isinstance(self.edits, list) or not all(isinstance(e, dict) for e in self.edits):
            return errs + ["the map's edits are not a list of objects"]
        for e in self.edits:
            errs.extend(self.edit_errors(e))
        if errs:
            return errs                 # the linkage check reads every range and edit as valid
        errs.extend(self.linkage_errors())
        errs.extend(self.new_file_errors())
        return errs

    def range_of(self, dest, src, line):
        for r in self.ranges:
            if r.get("dest") == dest and r["source"] == src and r["lines"][0] <= line <= r["lines"][1]:
                return r
        return None

    def edit_errors(self, e):
        where = "%s: edit at %s %s" % (e.get("dest"), e.get("source"), e.get("lines") or e.get("at"))
        if e.get("kind") not in KINDS:
            return ["%s: kind %r" % (where, e.get("kind"))]
        if not e.get("reason"):
            return ["%s: no reason" % where]
        if not isinstance(e.get("source"), str) or not isinstance(e.get("dest"), str):
            return ["%s: an edit with no source or no destination" % where]
        lines = self.sources.get(e["source"])
        if lines is None:
            return ["%s: source not read" % where]
        if e["kind"] == "insert":
            if not isinstance(e.get("text"), str):
                return ["%s: an insertion with no text" % where]
            at = e.get("at")
            if not isinstance(at, list) or len(at) != 2 or not isinstance(at[1], int):
                return ["%s: an insertion with no anchor [before or after, line]" % where]
            side, line = at
            if side not in ("before", "after"):
                return ["%s: at must be before or after" % where]
            for s in self.edits:
                if s.get("kind") in ("delete", "replace") and s.get("dest") == e["dest"] and \
                        s.get("source") == e["source"] and isinstance(s.get("lines"), list) and \
                        len(s["lines"]) == 2 and all(isinstance(x, int) for x in s["lines"]):
                    a0, b0 = s["lines"]
                    if (side == "before" and a0 < line <= b0) or (side == "after" and a0 <= line < b0):
                        return ["%s: the anchor lies inside the span of another edit" % where]
            if self.range_of(e["dest"], e["source"], line) is None:
                return ["%s: the anchor is not in a range of the destination" % where]
            if sha1_text(lines_text(lines, line, line)) != e.get("sha1"):
                return ["%s: the anchor's pin does not match" % where]
            return []
        if not isinstance(e.get("lines"), list) or len(e["lines"]) != 2 or \
                not all(isinstance(x, int) for x in e["lines"]):
            return ["%s: an edit with no span [first, last]" % where]
        a, b = e["lines"]
        if b < a:
            return ["%s: the edit's span ends before it starts" % where]
        r = self.range_of(e["dest"], e["source"], a)
        if r is None or b > r["lines"][1]:
            return ["%s: not inside one range of the destination" % where]
        if sha1_text(lines_text(lines, a, b)) != e.get("sha1"):
            return ["%s: the pin does not match the source" % where]
        if e["kind"] == "replace" and not isinstance(e.get("text"), str):
            return ["%s: a replacement with no text" % where]
        return []

    def linkage_errors(self):
        """A static function defined in one destination and named in a range
        of another needs a linkage edit on its definition line."""
        errs = []
        defs = []
        for r in self.ranges:
            if r.get("dest") is None:
                continue
            code = self.code_lines(r["source"])
            if not 1 <= r["lines"][0] <= r["lines"][1] <= len(code):
                continue                # reported by source_errors
            for i in range(r["lines"][0], r["lines"][1] + 1):
                m = STATIC_DEF.match(code[i - 1])
                if m and not self.declares_only(r["source"], i):
                    defs.append((m.group(1), r["dest"], r["source"], i))
        for name, dest, src, line in defs:
            users = set()
            for r in self.ranges:
                if r.get("dest") == dest:
                    continue
                if r.get("dest") is None and not self.m.get("left_out_links"):
                    continue
                # an assembly destination never names a C static: what it
                # calls is external, and its ';' comments are not C's
                if (r.get("dest") or "").lower().endswith(ASM_EXT):
                    continue
                for ln in self.kept_code(r):
                    if name in IDENT.findall(ln):
                        users.add(r["dest"] or "the host (%s)" % r.get("place"))
                        break
            if not users:
                continue
            ok = any(e.get("linkage") and e["dest"] == dest and e["source"] == src
                     and e["kind"] == "replace" and e["lines"][0] <= line <= e["lines"][1]
                     for e in self.edits)
            if not ok:
                errs.append("%s: static %s (%s %d) is used by %s; no linkage edit"
                            % (dest, name, src, line, ", ".join(sorted(users))))
        return errs

    def kept_lines(self, r):
        """The lines of a range that its edits do not delete or replace."""
        a, b = r["lines"]
        gone = set()
        for e in self.edits:
            if e["kind"] in ("delete", "replace") and e["dest"] == r.get("dest") \
                    and e["source"] == r["source"]:
                gone.update(range(e["lines"][0], e["lines"][1] + 1))
        return [self.sources[r["source"]][i - 1] for i in range(a, b + 1) if i not in gone]

    def kept_code(self, r):
        """The code of the lines kept_lines gives: for a C source its
        comments removed as the whole file reads them, a comment that spans
        lines included, and its string literals emptied; for any other
        source each line's own comment and strings (strip_comment)."""
        a, b = r["lines"]
        kept = set(range(a, b + 1))
        for e in self.edits:
            if e["kind"] in ("delete", "replace") and e["dest"] == r.get("dest") \
                    and e["source"] == r["source"]:
                kept.difference_update(range(e["lines"][0], e["lines"][1] + 1))
        code = self.code_lines(r["source"])
        return [code[i - 1] for i in range(a, b + 1) if i in kept]

    def code_lines(self, src):
        """A source's lines with their C comments removed across lines and
        their literals emptied (a C file), else each line by
        strip_comment."""
        cache = self.__dict__.setdefault("_code", {})
        if src not in cache:
            lines = self.sources[src]
            if not src.lower().endswith((".c", ".h")):
                cache[src] = [strip_comment(ln) for ln in lines]
            else:
                text = C_LITERAL.sub(blank_literal, "\n".join(lines))
                cache[src] = text.split("\n")
        return cache[src]

    def declares_only(self, src, line):
        """Whether the static named at a line is a declaration: its first
        ';' comes before any '{' (the code read past the line's end)."""
        code = self.code_lines(src)
        for i in range(line - 1, len(code)):
            for ch in code[i]:
                if ch == ";":
                    return True
                if ch == "{":
                    return False
        return False

    # -- building a destination -------------------------------------------
    def dests(self):
        out = []
        for r in self.ranges:
            d = r.get("dest")
            if d is not None and d not in out:
                out.append(d)
        for f in self.m.get("new_files", []):
            if f["dest"] not in out:
                out.append(f["dest"])
        return out

    def new_file(self, dest):
        for f in self.m.get("new_files", []):
            if f["dest"] == dest:
                return f
        return None

    def new_file_errors(self):
        """A file written new for a move (a header that declares a moved
        function, say): its whole code is in the map, with its reason, and
        no range or edit of a source reaches it."""
        errs = []
        seen = set()
        for f in self.m.get("new_files", []):
            d = f.get("dest")
            if not d or "text" not in f or not f.get("reason"):
                errs.append("%s: a new file needs dest, text and reason" % d)
                continue
            if d in seen:
                errs.append("%s: a new file listed twice" % d)
            seen.add(d)
            if any(r.get("dest") == d for r in self.ranges) or \
                    any(e.get("dest") == d for e in self.edits):
                errs.append("%s: a new file is also a destination of ranges or edits" % d)
        return errs

    def build(self, dest):
        nf = self.new_file(dest)
        if nf is not None:
            return nf["text"] + "\n"
        out = []
        for r in self.ranges:
            if r.get("dest") != dest:
                continue
            src = r["source"]
            lines = self.sources[src]
            mine = [e for e in self.edits if e["dest"] == dest and e["source"] == src]
            i = r["lines"][0]
            while i <= r["lines"][1]:
                for e in mine:
                    if e["kind"] == "insert" and e["at"] == ["before", i]:
                        out.extend(e["text"].split("\n"))
                span = [e for e in mine if e["kind"] in ("delete", "replace") and e["lines"][0] == i]
                if span:
                    e = span[0]
                    if e["kind"] == "replace":
                        out.extend(e["text"].split("\n"))
                    last = max(e["lines"][1], i)
                else:
                    out.append(lines[i - 1])
                    last = i
                for k in range(i, last + 1):
                    for e2 in mine:
                        if e2["kind"] == "insert" and e2["at"] == ["after", k]:
                            out.extend(e2["text"].split("\n"))
                i = last + 1
        return "\n".join(out) + "\n"


C_LITERAL = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)


def blank_literal(m):
    """A comment made one space, its line breaks kept; a literal emptied."""
    s = m.group(0)
    if s.startswith("/"):
        return " " + "\n" * s.count("\n")
    return s[0] * 2


def strip_comment(line):
    line = re.sub(r"/\*.*?\*/", "", line)
    return re.sub(r'"(\\.|[^"\\])*"', '""', line)


def overlap_errors(plan):
    errs = []
    spans = {}
    for e in plan.edits:
        if e["kind"] in ("delete", "replace"):
            key = (e["dest"], e["source"])
            for (a, b) in spans.get(key, []):
                if not (e["lines"][1] < a or e["lines"][0] > b):
                    errs.append("%s: edits overlap at %s %s" % (e["dest"], e["source"], e["lines"]))
            spans.setdefault(key, []).append(tuple(e["lines"]))
    return errs


def dest_errors(plan, dest, text_of, compare, form_errors):
    """text_of(dest) gives the destination's text or None when it does not exist."""
    actual = text_of(dest)
    if actual is None:
        return None
    errs = list(form_errors(dest, actual))
    errs.extend(compare(dest, plan.build(dest), actual.replace("\r\n", "\n")))
    return errs
