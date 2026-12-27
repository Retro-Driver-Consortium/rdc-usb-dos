"""Assemble the text manuals of the download from the pages of docs/using.

Design record 0048, section 10.7 (task 12.11). The manuals are the files of
MANUALS in the download, one for a subject. Each page holds its sections as a
fenced text block between the lines

    <!-- MANUAL NAME.TXT k -->
    ```text
    ...
    ```
    <!-- /MANUAL -->

A file is its sections in the order of k, from 1. A section starts with its
title, underlined by '-'. A file of two or more sections gets a heading of its
own and its sections are numbered; one of three or more gets a list of them.
The tracked docs/using/manuals/*.TXT are that assembly, byte for byte, so that
the download's manuals and the pages cannot drift apart.
"""

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUDGET = 48000          # of one file
COLUMNS = 79
INDEX = "INDEX.TXT"
# the files, in the order the index names them, and the heading of each
FILES = (
    (INDEX, ""),
    ("INSTALL.TXT", "RDC USB: the systems, installing and removing"),
    ("SWITCHES.TXT", "RDC USB: the switches and the log"),
    ("DOS.TXT", "RDC USB: the DOS driver in use"),
    ("BOOT.TXT", "RDC USB: starting DOS from a USB disk"),
    ("WINDOWS.TXT", "RDC USB: Windows 3.x"),
    ("SOUND.TXT", "RDC USB: sound and MIDI"),
    ("CAMERA.TXT", "RDC USB: cameras"),
    ("SERIAL.TXT", "RDC USB: serial ports"),
    ("DOCKS.TXT", "RDC USB: Thunderbolt and USB4 docks"),
    ("LIMITS.TXT", "RDC USB: limits and problems"),
)
BEGIN = re.compile(r"<!-- MANUAL ([A-Z0-9]{1,8}\.TXT) (\d+) -->")
END = "<!-- /MANUAL -->"
# a reference to a section of a manual: NAME.TXT, "Title"
REFERENCE = re.compile(r'([A-Z0-9]{1,8}\.TXT), "([^"]+)"')
# a reference inside the same file
LOCAL = re.compile(r'see "([^"]+)"')


class ManualError(Exception):
    pass


def page_sections(path, text):
    """The sections of one page: [(file, k, [lines])], with every marker checked."""
    lines = text.split("\r\n")
    out = []
    i = 0
    while i < len(lines):
        line = lines[i]
        m = BEGIN.fullmatch(line)
        if not m:
            if line.startswith("<!-- MANUAL ") or line == END:
                raise ManualError(f"{path}:{i + 1}: a manual marker out of place: {line}")
            i += 1
            continue
        what = f"section {m.group(2)} of {m.group(1)}"
        if i + 1 >= len(lines) or lines[i + 1] != "```text":
            raise ManualError(f"{path}:{i + 2}: {what} must open with ```text")
        body = []
        j = i + 2
        while j < len(lines) and lines[j] != "```":
            if BEGIN.fullmatch(lines[j]) or lines[j] == END:
                raise ManualError(f"{path}:{j + 1}: {what} is not closed")
            body.append(lines[j])
            j += 1
        if j + 1 >= len(lines) or lines[j + 1] != END:
            raise ManualError(f"{path}:{j + 1}: {what} must close with ``` and {END}")
        # a page's place for a picture is not the manual's: it has none
        kept = []
        for line in body:
            if re.fullmatch(r"\s*\[screenshot:.*\]\s*", line):
                continue
            # rdcu-matrix.py's marks around the table are not the manual's
            if re.fullmatch(r"<!-- /?matrix text -->", line):
                continue
            if not line and kept and not kept[-1]:
                continue
            kept.append(line)
        while kept and not kept[-1]:
            kept.pop()
        out.append((m.group(1), int(m.group(2)), kept))
        i = j + 2
    return out


def collect(using):
    """{file: [(page, [lines])]}, each file's sections in order."""
    found = {}
    for path in sorted(using.glob("*.md")):
        raw = path.read_bytes()
        try:
            text = raw.decode("ascii")
        except UnicodeDecodeError:
            raise ManualError(f"{path}: not ASCII")
        if "\n" in text.replace("\r\n", ""):
            raise ManualError(f"{path}: a line not ended by CR LF")
        for name, k, body in page_sections(path.name, text):
            if name not in dict(FILES):
                raise ManualError(f"{path.name}: {name} is not a manual of this script's list")
            if k in found.setdefault(name, {}):
                raise ManualError(f"section {k} of {name} is in both {found[name][k][0]} and {path.name}")
            found[name][k] = (path.name, body)
    for name, _ in FILES:
        if name not in found:
            raise ManualError(f"no page holds a section of {name}")
        numbers = sorted(found[name])
        if numbers != list(range(1, len(numbers) + 1)):
            raise ManualError(f"the sections of {name} must be numbered from 1 with none missing: found "
                              + " ".join(map(str, numbers)))
    return {name: [found[name][k] for k in sorted(found[name])] for name, _ in FILES}


def file_text(name, heading, sections):
    """The lines of one file."""
    if name == INDEX:
        if len(sections) != 1 or sections[0][0] != "README.md":
            raise ManualError(f"{INDEX} is one section, in README.md")
        return sections[0][1]
    titles = []
    for page, body in sections:
        if len(body) < 2 or not body[0] or not re.fullmatch(r"-{3,}", body[1]):
            raise ManualError(f"{page}: a section of {name} must start with its title, underlined by '-'")
        titles.append(body[0])
    if len(sections) == 1:
        return sections[0][1]
    out = [heading, "=" * len(heading), ""]
    if len(sections) >= 3:
        out += ["Contents", ""] + [f"{k:4d}. {t}" for k, t in enumerate(titles, 1)] + [""]
    for k, (_, body) in enumerate(sections, 1):
        title = f"{k}. {body[0]}"
        out += [title, "-" * len(title)] + body[2:] + [""]
    out.pop()
    return out


def heading_lines(lines):
    """The lines a reference may name: those underlined, or alone between blank lines."""
    out = set()
    for i, line in enumerate(lines):
        under = i + 1 < len(lines) and re.fullmatch(r"-{3,}", lines[i + 1])
        alone = (i == 0 or not lines[i - 1]) and (i + 1 == len(lines) or not lines[i + 1])
        if line and (under or alone):
            out.add(re.sub(r"^\d+\. ", "", line))
    return out


def assemble(using):
    """{file: bytes} of every manual."""
    found = collect(using)
    texts = {name: file_text(name, heading, found[name]) for name, heading in FILES}
    listed = {w for line in texts[INDEX] for w in line.split()}
    for name, _ in FILES[1:]:
        if name not in listed:
            raise ManualError(f"{INDEX} does not name {name}")
    heads = {name: heading_lines(lines) for name, lines in texts.items()}
    out = {}
    for name, lines in texts.items():
        for n, line in enumerate(lines, 1):
            if len(line) > COLUMNS:
                raise ManualError(f"{name}:{n}: longer than {COLUMNS} columns")
        text = " ".join(" ".join(lines).split())
        for title in LOCAL.findall(text):
            if title not in heads[name]:
                raise ManualError(f'{name}: no section "{title}" here; name its file')
        for target, title in REFERENCE.findall(text):
            if target not in heads or title not in heads[target]:
                raise ManualError(f'{name}: no section "{title}" in {target}')
        data = "".join(line + "\r\n" for line in lines).encode("ascii")
        if len(data) >= BUDGET:
            raise ManualError(f"{name} is {len(data)} bytes; it must stay under {BUDGET}")
        out[name] = data
    return out


def differences(folder, data):
    """What keeps the folder from being the assembly."""
    have = {p.name: p.read_bytes() for p in folder.glob("*") if p.is_file()} if folder.is_dir() else {}
    return sorted(n for n in set(have) | set(data) if have.get(n) != data.get(n))


def write(folder, data):
    folder.mkdir(parents=True, exist_ok=True)
    for path in folder.glob("*.TXT"):
        if path.name not in data:
            path.unlink()
    for name, text in data.items():
        (folder / name).write_bytes(text)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", type=Path, default=ROOT)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--check", action="store_true", help="the tracked manuals must be the assembly")
    g.add_argument("--write", action="store_true", help="rewrite docs/using/manuals")
    g.add_argument("--out", type=Path, help="write the assembly into this folder")
    args = ap.parse_args(argv)
    using = args.root / "docs" / "using"
    try:
        data = assemble(using)
    except ManualError as e:
        print(f"FAIL: manual: {e}")
        return 1
    tracked = using / "manuals"
    if args.check:
        bad = differences(tracked, data)
        if bad:
            print(f"FAIL: manual: docs/using/manuals is not the assembly of the pages' sections ({' '.join(bad)});"
                  " edit the pages and run scripts/rdcu-manual.py --write")
            return 1
        print(f"OK: manual: {len(data)} files, the largest {max(map(len, data.values()))} bytes, "
              f"under {BUDGET}, assembled from the pages")
        return 0
    target = tracked if args.write else args.out
    write(target, data)
    for name, text in data.items():
        print(f"wrote {target / name}: {len(text)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
