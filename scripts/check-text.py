#!/usr/bin/env python3
"""check-text.py - the text check (roadmap task 0.4; design record 0005, section 11).

Every file git tracks, and every file not yet added that .gitignore does not
exclude, must be ASCII with CRLF line endings: no byte of 0x80 or above, every
CR followed by LF and every LF preceded by CR, and no control byte other than
TAB, CR and LF (AGENTS.md, "Commits and tracked text"). Documents count as
source (D33) and scripts are not exempt (question 12), so no kind of file is
left out: the documents, the candidate folder and the scripts are held to the
same rule. The bytes of the working tree are read, the bytes the tools read.
Each file of the packaged manuals also has a 48,000-byte size ceiling, kept for
reading it in EDIT and Notepad.

The files of a published download, releases/<version>/, are not read: they are
kept byte for byte as shipped.

One kind of file is not text: a PNG screenshot under docs/using/images
(design record 0048, sections 5 and 10.7). It is accepted only where its
name ends in .png, it starts with the PNG signature and a page of docs/using
names it as images/<its name>, or the root README.md shows it in a cell of a
picture table (readme_images() gives the one form accepted) with
docs/using/images/<its name> as its src; any other file there, and a PNG
anywhere else, is held to the text rule.

Before any file is read, the detector is run on cases in memory, each with the
number of faults it must find, and on the place it must report for one fault;
a detector whose catching has not been seen to work proves nothing by finding
a tree clean. A failure of git stops the check, since an empty list would read
as a clean tree.

    python scripts/check-text.py [--self-test] [--root DIR]

--self-test runs the cases only. --root checks another tree (default: this
repository). Exit 0 when every file is clean, 1 otherwise. Run by both builds
before anything is built.

Written for this repository in Python, so that both builds run the same check,
on the approach of rdc-usb-core's and rdc-usb-windows's scripts/check-text.ps1:
read, no code copied.

Python 3.5 or later (subprocess.run), standard library only; the builds run
it with -I -B, isolated from the environment and the current folder.
"""

import os
import re
import stat
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))


MANUALS = b"docs/using/manuals/"
MANUAL_CEILING = 48000
IMAGES = b"docs/using/images/"
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def image_named(rel, pages):
    """Whether rel is a PNG under docs/using/images that one of the pages (the
    bytes of each docs/using/*.md) names as images/<name>."""
    if not rel.startswith(IMAGES) or not rel.endswith(b".png"):
        return False
    name = rel[len(IMAGES):]
    if b"/" in name or not name:
        return False
    link = re.compile(rb"\]\(images/" + re.escape(name) + rb"""(?:\s+(?:"[^"]*"|'[^']*'))?\)"""
                      rb"|^ {0,3}\[[^\]]+\]: *images/" + re.escape(name) + rb"\s*$", re.M)
    return any(link.search(prose(page)) for page in pages)


def prose(page):
    """A page's bytes without its fenced blocks, where a link is text, not a link."""
    out, fenced = [], False
    for line in page.split(b"\n"):
        if line.lstrip().startswith(b"```"):
            fenced = not fenced
            continue
        if not fenced:
            out.append(line)
    return b"\n".join(out)


def readme_prose(readme):
    """The root README.md's bytes without what Markdown does not render as
    markup: fenced blocks, indented code, code spans and HTML comments. One
    pass, so that a fence mark inside a comment, or a comment mark inside code,
    opens nothing. In doubt text is left out, so that a picture is not named."""
    out = []
    fence = comment = span = None
    for line in readme.replace(b"\r\n", b"\n").split(b"\n"):
        if fence:
            if re.match(rb" {0,3}" + fence + fence[:1] + rb"*[ \t]*$", line):
                fence = None
            continue
        if not comment:
            mark = re.match(rb" {0,3}(```+|~~~+)", line)
            if mark:
                fence, span = mark.group(1), None
                continue
            if not line.strip():
                span = None
            if line.startswith((b"    ", b"\t")):
                continue
        kept, at = b"", 0
        while at < len(line):
            if comment:
                end = line.find(b"-->", at)
                if end < 0:
                    break
                comment, at = None, end + 3
            elif span:
                end = re.compile(rb"(?<!`)" + span + rb"(?!`)").search(line, at)
                if not end:
                    break
                span, at = None, end.end()
            else:
                mark = re.compile(rb"<!--|`+").search(line, at)
                if not mark:
                    kept += line[at:]
                    break
                kept += line[at:mark.start()] + b" "
                if mark.group(0) == b"<!--":
                    comment = True
                else:
                    span = mark.group(0)
                at = mark.end()
        out.append(kept)
    return b"\n".join(out)


CELL = re.compile(rb'<td width="[0-9]+%" valign="top"><img src="([A-Za-z0-9._/-]+)" alt="[^"<>]*" '
                  rb'width="100%"><br>[^<>]*</td>')


def readme_images(readme):
    """The src of each picture of the root README.md's picture tables. Only one
    form counts, so that nothing Markdown shows as text can name a picture:
    after a blank line a line <table>, then rows, each a line <tr>, lines of the
    CELL form and a line </tr>, then </table>, none indented. A README with a <pre>, <script>,
    <style> or <textarea> names nothing."""
    text = readme_prose(readme)
    if re.search(rb"(?i)<(?:pre|script|style|textarea)\b", text):
        return []
    found, block, row, before = [], None, False, b""
    for line in text.split(b"\n"):
        cell = CELL.fullmatch(line)
        if block is None:
            if line == b"<table>" and not before.strip():
                block, row = [], False
        elif line == b"</table>" and not row:
            found += block
            block = None
        elif line == b"<tr>" and not row:
            row = True
        elif line == b"</tr>" and row:
            row = False
        elif cell and row:
            block.append(cell.group(1))
        else:
            block = None
        before = line
    return found


def readme_names(rel, readme):
    """Whether rel is a PNG directly in docs/using/images that the root
    README.md (its bytes) shows by that path."""
    if not rel.startswith(IMAGES) or not rel.endswith(b".png"):
        return False
    name = rel[len(IMAGES):]
    return bool(name) and b"/" not in name and rel in readme_images(readme)


def image_fault(rel, data, pages, readme=b""):
    """None for an accepted PNG; a fault for a PNG under docs/using/images that
    is not; False where the file is not such an image (the text rule holds)."""
    if not image_named(rel, pages) and not readme_names(rel, readme):
        return False
    if not data.startswith(PNG_SIGNATURE):
        return "named as a screenshot but does not start with the PNG signature"
    return None


def manual_size_fault(rel, data):
    if rel.startswith(MANUALS) and len(data) >= MANUAL_CEILING:
        return "must be below %d bytes, to read in EDIT (got %d)" % (MANUAL_CEILING, len(data))
    return None


def faults(data):
    """The faults of one file's bytes, each as "what at offset N (line L,
    column C)". Lines and columns count from 1; a column counts bytes."""
    found = []
    line = 1
    start = 0
    n = len(data)
    for i in range(n):
        b = data[i]
        what = None
        if b >= 0x80:
            what = "byte 0x%02X, not ASCII" % b
        elif b == 0x0D:
            if i + 1 >= n or data[i + 1] != 0x0A:
                what = "CR not followed by LF"
        elif b == 0x0A:
            if i == 0 or data[i - 1] != 0x0D:
                what = "LF not preceded by CR"
        elif b == 0x7F or (b < 0x20 and b != 0x09):
            what = "control byte 0x%02X" % b
        if what is not None:
            found.append("%s at offset %d (line %d, column %d)" % (what, i, line, i - start + 1))
        if b == 0x0A:
            line += 1
            start = i + 1
    return found


# What the detector must pass and what it must catch, with the number of
# faults each holds.
CASES = [
    ("CRLF text with a TAB", b"A\tB\r\n", 0),
    ("an empty file", b"", 0),
    ("a last line with no line end", b"A\r\nB", 0),
    ("every printable byte", bytes(range(0x20, 0x7F)) + b"\r\n", 0),
    ("an LF alone", b"A\nB", 1),
    ("an LF first in the file", b"\n", 1),
    ("a CR alone", b"A\rB", 1),
    ("a CR last in the file", b"A\r", 1),
    ("a CR doubled before its LF", b"A\r\r\n", 1),
    ("a byte of 0x80", b"\x80", 1),
    ("a byte of 0xFF", b"A\xff", 1),
    ("a UTF-8 en dash, three bytes", b"\xe2\x80\x93", 3),
    ("a UTF-8 byte order mark", b"\xef\xbb\xbfA", 3),
    ("a NUL", b"A\x00", 1),
    ("a form feed", b"\x0c", 1),
    ("an ESC", b"\x1b", 1),
    ("a DEL", b"\x7f", 1),
    ("a Ctrl+Z at the end", b"A\r\n\x1a", 1),
    ("every control byte but TAB, CR and LF", bytes(b for b in range(0x20) if b not in (9, 10, 13)), 29),
]


def released(rel):
    """Whether rel is a file of a published download: releases/<version>/..., kept
    byte for byte as it was shipped, so held to no rule of this repository's text.
    releases/README.md is text of this repository."""
    parts = rel.split(b"/")
    return len(parts) >= 3 and parts[0] == b"releases" and re.match(rb"^\d+(\.\d+){3}$", parts[1]) is not None


def self_test():
    for rel, want in ((b"releases/0.1.0.0/SETUP.EXE", True), (b"releases/0.1.0.0/dos/X.SYS", True),
                      (b"releases/README.md", False), (b"releases/next/x.c", False), (b"src/releases/0.1.0.0/x", False),
                      (b"releases/0.1.0.0", False)):
        if released(rel) != want:
            print("ERROR: text check self-test: the release files rule is wrong; nothing was checked.")
            return None
    for what, data, want in CASES:
        got = len(faults(data))
        if got != want:
            print("ERROR: text check self-test: %s: %d faults found, %d expected. "
                  "The detector is broken; nothing was checked." % (what, got, want))
            return None
    place = faults(b"A\r\nBC\x80")
    if len(place) != 1 or "offset 5 (line 2, column 3)" not in place[0]:
        print("ERROR: text check self-test: the place of a fault is not reported as offset 5, "
              "line 2, column 3. The detector is broken; nothing was checked.")
        return None
    for what, rel, st, err, want in ENTRY_CASES:
        data, fault = read_entry(b"x/" + rel, rel, {b"sub"}, {b"gone"},
                                 lstat=fake_lstat(st), opener=fake_open(err))
        got = "read" if data is not None else ("fault" if fault else "skip")
        if got != want:
            print("ERROR: text check self-test: %s: %s, %s expected. "
                  "The file reader is broken; nothing was checked." % (what, got, want))
            return None
    manual_cases = ((MANUALS + b"DOS.TXT", 47999, False), (MANUALS + b"DOS.TXT", 48000, True), (b"other.txt", 48000, False))
    for rel, length, want in manual_cases:
        if bool(manual_size_fault(rel, b" " * length)) != want:
            print("ERROR: text check self-test: manual size rule failed")
            return None
    pages = [b"See ![the tree](images/tree.png).\r\n"]
    png = PNG_SIGNATURE + b"\x00\x00\x00\rIHDR"
    image_cases = (
        ("a named PNG", IMAGES + b"tree.png", png, None),
        ("a named PNG without the signature", IMAGES + b"tree.png", b"tree\r\n", "fault"),
        ("a PNG no page names", IMAGES + b"other.png", png, False),
        ("a named PNG outside the images folder", b"docs/using/tree.png", png, False),
        ("a PNG in a folder below images", IMAGES + b"sub/tree.png", png, False),
        ("a named file that is not .png", IMAGES + b"tree.PNG", png, False),
    )
    if image_fault(IMAGES + b"tree.png", png, [b"See ![x](images/tree.png.bak).\r\n"]) is not False:
        print("ERROR: text check self-test: a page naming tree.png.bak qualified tree.png; nothing was checked.")
        return None
    if image_fault(IMAGES + b"tree.png", png, [b"```text\r\n![x](images/tree.png)\r\n```\r\n"]) is not False:
        print("ERROR: text check self-test: a link inside a fenced block qualified a screenshot; nothing was checked.")
        return None
    if image_fault(IMAGES + b"tree.png", png, [b"![x][t]\r\n\r\n[t]: images/tree.png\r\n"]) is not None:
        print("ERROR: text check self-test: a reference-style image was not seen; nothing was checked.")
        return None
    if image_fault(IMAGES + b"tree.png", png, [b'See ![x](images/tree.png "The tree").\r\n']) is not None:
        print("ERROR: text check self-test: an image link with a title was not seen; nothing was checked.")
        return None
    for what, rel, data, want in image_cases:
        got = image_fault(rel, data, pages)
        if (want == "fault" and not isinstance(got, str)) or (want != "fault" and got != want):
            print("ERROR: text check self-test: %s: the screenshot rule is broken; nothing was checked." % what)
            return None
    shot = IMAGES + b"tree.png"
    cell = (b'<td width="50%" valign="top"><img src="docs/using/images/tree.png" alt="x" '
            b'width="100%"><br>Text.</td>')

    def table(inner, before=b"# R\r\n\r\n"):
        return before + b"<table>\r\n<tr>\r\n" + inner + b"\r\n</tr>\r\n</table>\r\n"

    good = table(cell)
    readme_cases = (
        ("a picture table", good, None),
        ("a percent sign in the name", table(cell.replace(b"tree.png", b"tree%20.png")), False),
        ("a row not opened", good.replace(b"<tr>\r\n", b""), False),
        ("a row not closed", good.replace(b"</tr>\r\n", b""), False),
        ("another picture's name", table(cell.replace(b"tree.png", b"other.png")), False),
        ("a longer name", table(cell.replace(b"tree.png", b"tree.png missing")), False),
        ("a markdown image", b"![x](docs/using/images/tree.png)", False),
        ("a bare img tag", b'<img src="docs/using/images/tree.png">', False),
        ("a cell outside a table", cell, False),
        ("a tag over two lines", table(cell.replace(b"<img src", b"<img\r\nsrc")), False),
        ("an escaped tag", table(cell.replace(b"<img", b"\\<img")), False),
        ("a second src", table(cell.replace(b"<img ", b'<img SRC="a.png" ')), False),
        ("a table with no blank line before", table(cell, b'<a title="\r\n'), False),
        ("a table in a fence", b"```\r\n" + good + b"```\r\n", False),
        ("a table in a tilde fence", b"~~~\r\n" + good + b"~~~\r\n", False),
        ("a fence line with text does not close", b"```\r\n``` x\r\n" + good + b"```\r\n", False),
        ("a quoted fence", b"> ~~~\r\n> " + good.replace(b"\r\n", b"\r\n> ") + b"~~~\r\n", False),
        ("a table in a code span over lines", b"a `\r\n" + table(cell, b"") + b"` b", False),
        ("a table in a comment", b"<!--\r\n" + good + b"-->\r\n", False),
        ("a fence mark inside a comment", b"<!--\r\n" + good + b"```\r\n-->\r\n", False),
        ("a table after pre", b"<pre>\r\n" + good, False),
    )
    for what, readme, want in readme_cases:
        if image_fault(shot, png, [], readme) is not want:
            print("ERROR: text check self-test: README: %s: the screenshot rule is broken; nothing was checked." % what)
            return None
    return len(CASES) + 1 + len(ENTRY_CASES) + len(manual_cases) + len(image_cases) + 4 + len(readme_cases)


def self_test_main():
    """Run the tree check on an oversized manual with Git's path listing supplied."""
    from contextlib import redirect_stdout
    from io import StringIO
    from tempfile import TemporaryDirectory
    from unittest.mock import patch

    with TemporaryDirectory() as root:
        big = MANUALS + b"DOS.TXT"
        path = os.path.join(root, os.fsdecode(big))
        os.makedirs(os.path.dirname(path))
        with open(path, "wb") as f:
            f.write(b" " * MANUAL_CEILING)
        output = StringIO()
        with patch(__name__ + ".git_paths", side_effect=[[], [big], []]), redirect_stdout(output):
            rc = main(["--root", root])
    return rc == 1 and "  docs/using/manuals/DOS.TXT: must be below " in output.getvalue()


def read_entry(full, rel, gitlinks, deleted, lstat=os.lstat, opener=open):
    """One entry git listed: (bytes, None) when read, (None, fault) when it
    cannot be read, (None, None) when it is passed over. Only two kinds are
    passed over: a gitlink in git's index (mode 160000), checked by its own
    repository, and an entry absent from the working tree that git lists as
    deleted. Anything else not read is a fault, never counted as clean."""
    if rel in gitlinks:
        return None, None
    try:
        st = lstat(full)
    except FileNotFoundError:
        if rel in deleted:
            return None, None
        return None, "not in the working tree, and not listed by git as deleted"
    except OSError as e:
        return None, "not read: %s" % (e.strerror or e)
    if stat.S_ISDIR(st.st_mode):
        return None, "a folder, and not a gitlink in git's index"
    try:
        with opener(full, "rb") as f:
            return f.read(), None
    except OSError as e:
        if stat.S_ISLNK(st.st_mode):
            return None, "a symbolic link whose target cannot be read: %s" % (e.strerror or e)
        return None, "not read: %s" % (e.strerror or e)


class _Stat(object):
    def __init__(self, mode):
        self.st_mode = mode


def fake_lstat(st):
    def f(path):
        if st is None:
            raise FileNotFoundError(2, "No such file or directory")
        return _Stat(st)
    return f


class _File(object):
    def __enter__(self):
        return self

    def __exit__(self, *a):
        return False

    def read(self):
        return b"A\r\n"


def fake_open(err):
    def f(path, mode):
        if err is not None:
            raise err(13 if err is PermissionError else 2, "planted")
        return _File()
    return f


# The file reader's cases, with fakes for the file system: what each entry
# git lists must give (read, skip or fault). "sub" is a gitlink in the index,
# "gone" an entry git lists as deleted.
ENTRY_CASES = [
    ("an ordinary file", b"a.txt", stat.S_IFREG, None, "read"),
    ("a gitlink in the index", b"sub", stat.S_IFDIR, None, "skip"),
    ("a gitlink not checked out", b"sub", None, None, "skip"),
    ("an entry git lists as deleted, absent", b"gone", None, None, "skip"),
    ("an entry absent but not listed as deleted", b"lost", None, None, "fault"),
    ("a folder that is not a gitlink", b"dir", stat.S_IFDIR, None, "fault"),
    ("a dangling symbolic link", b"link", stat.S_IFLNK, FileNotFoundError, "fault"),
    ("a file that cannot be opened", b"locked", stat.S_IFREG, PermissionError, "fault"),
]


def git_paths(root, args):
    """The NUL-separated output of git ls-files with these arguments, split;
    None when git fails."""
    try:
        r = subprocess.run(["git", "-C", root, "ls-files", "-z"] + args,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as e:
        print("ERROR: text check: git could not be run: %s" % e)
        return None
    if r.returncode != 0:
        err = r.stderr.decode("ascii", "backslashreplace").strip()
        print("ERROR: text check: git ls-files failed in %s (exit %d): %s" % (root, r.returncode, err))
        return None
    return [p for p in r.stdout.split(b"\0") if p]


def listed(root):
    """The entries git tracks and those it would add, the gitlinks of its
    index and the entries it lists as deleted, as sets of bytes paths; None
    when git fails."""
    staged = git_paths(root, ["--stage"])
    others = git_paths(root, ["--others", "--exclude-standard"])
    deleted = git_paths(root, ["--deleted"])
    if staged is None or others is None or deleted is None:
        return None
    files = set(others)
    gitlinks = set()
    for line in staged:
        head, sep, path = line.partition(b"\t")
        if not sep:
            print("ERROR: text check: git ls-files --stage gave a line it cannot read")
            return None
        files.add(path)
        if head.split(b" ")[0] == b"160000":
            gitlinks.add(path)
    return sorted(files), gitlinks, set(deleted)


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
            print("usage: check-text.py [--self-test] [--root DIR]")
            return 2
    cases = self_test()
    if cases is None:
        return 1
    if only_cases:
        if not self_test_main():
            print("ERROR: text check self-test: tree check missed the oversized manual")
            return 1
        print("OK: text check self-test: %d cases" % (cases + 1))
        return 0
    entries = listed(root)
    if entries is None:
        return 1
    files, gitlinks, deleted = entries
    broot = os.fsencode(root)
    checked = 0
    report = []
    pages = []
    for rel in files:
        if rel.startswith(b"docs/using/") and rel.endswith(b".md") and rel.count(b"/") == 2:
            data, fault = read_entry(os.path.join(broot, rel), rel, gitlinks, deleted)
            if data is not None:
                pages.append(data)
    readme = b""
    if b"README.md" in files:
        data, fault = read_entry(os.path.join(broot, b"README.md"), b"README.md", gitlinks, deleted)
        if data is not None:
            readme = data
    for rel in files:
        if released(rel):
            continue
        full = os.path.join(broot, rel)
        name = rel.decode("ascii", "backslashreplace")
        data, fault = read_entry(full, rel, gitlinks, deleted)
        if fault is not None:
            report.append("  %s: %s" % (name, fault))
            continue
        if data is None:
            continue
        image = image_fault(rel, data, pages, readme)
        if image is None:
            checked += 1
            continue
        if image:
            report.append("  %s: %s" % (name, image))
            checked += 1
            continue
        found = faults(data)
        checked += 1
        size_fault = manual_size_fault(rel, data)
        if size_fault:
            report.append("  %s: %s" % (name, size_fault))
        if len(found) <= 3:
            report.extend("  %s: %s" % (name, x) for x in found)
        else:
            report.append("  %s: %d faults; the first: %s" % (name, len(found), found[0]))
    if checked == 0:
        print("ERROR: text check: git listed no file to read in %s" % root)
        return 1
    if report:
        print("ERROR: text check: these files need attention:")
        for r in report:
            print(r)
        print("Write a non-ASCII character out in ASCII. LF endings mostly mean a file was "
              "written or checked out without CRLF.")
        return 1
    print("OK: text check: %d files, ASCII with CRLF line endings (%d self-test cases)" % (checked, cases))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
