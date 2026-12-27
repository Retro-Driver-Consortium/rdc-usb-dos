"""check-using.py - the user documents' check (design record 0048, sections 5.10 and 10.7; task 12.11).

Holds docs/using to these rules:
- the page set: every .md page there except README.md is linked from the
  index, docs/using/README.md, once, and every page the index links exists;
- the text manual: the sections each page holds assemble into the tracked
  manuals folder (scripts/rdcu-manual.py, whose rules for the markers, the
  numbering and the contents list apply);
- numbered steps: the items of each numbered list run 1, 2, 3 and so on;
- images: a link images/NAME.png resolves to a file of exactly that name in
  docs/using/images, and every file there is named by some page or by the
  root README.md (a picture table's cell, as scripts/check-text.py reads it);
  every path holding docs/using/images/ that the root README.md writes
  anywhere, code and comments included, and every whole src value holding one,
  is docs/using/images/NAME.png (or with ./ before it), a file of that name,
  and so is the src of every cell of a picture table; a line of the root
  README.md that holds <img or starts <td, indented, in code or in a comment
  too, is a cell of exactly that form, not indented;
- links: a relative link to a .md page resolves to a file of exactly that name.
Fenced blocks are not read for steps or links.
No page there, nor the repository's README.md, keeps a place for a picture: a
line holding "[screenshot:" fails, in a fenced block too. A page shows a
picture or says nothing of one.

    python scripts/check-using.py [--self-test] [--root DIR]

Exit 0 when the documents pass, 1 otherwise. Python 3, standard library only.
"""

import importlib.util
import os
import re
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent

LINK = re.compile(r"\]\(([^)\s]+)(?:\s+(?:\"[^\"]*\"|'[^']*'))?\)|^ {0,3}\[[^\]]+\]: *(\S+)")
HEADING = re.compile(r"^#{1,6} +(.*?) *#* *$")
STEP = re.compile(r"^( *)(\d+)\. ")


def manual_module():
    spec = importlib.util.spec_from_file_location("rdcu_manual", HERE / "rdcu-manual.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def text_module():
    spec = importlib.util.spec_from_file_location("rdcu_check_text", HERE / "check-text.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def prose_lines(text):
    """(line number, line) of each line outside fenced blocks."""
    fenced = False
    for n, line in enumerate(text.split("\r\n"), 1):
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if not fenced:
            yield n, line


def links(line):
    """The targets of the inline links and images and of the reference definitions of a line."""
    return [a or b for a, b in LINK.findall(line)]


def exact_exists(folder, name):
    try:
        return name in os.listdir(folder)
    except OSError:
        return False


def exact_path(base, rel):
    """The file rel names from folder base, every part matched in exact case, or None."""
    here = Path(base)
    parts = [p for p in rel.split("/") if p not in ("", ".")]
    for i, part in enumerate(parts):
        if part == "..":
            here = here.parent
            continue
        if not exact_exists(here, part):
            return None
        here = here / part
    return here


def slug(title):
    """The anchor a Markdown renderer gives a heading: lower case, punctuation
    other than '-' and '_' dropped, spaces as '-'."""
    title = re.sub(r"[`*]", "", title).lower()
    title = re.sub(r"[^a-z0-9 _-]", "", title)
    return title.replace(" ", "-")


def anchors(path):
    try:
        text = path.read_bytes().decode("ascii", "replace")
    except OSError:
        return set()
    found = set()
    seen = {}
    for n, line in prose_lines(text):
        m = HEADING.match(line)
        if m:
            a = slug(m.group(1))
            k = seen.get(a, 0)
            seen[a] = k + 1
            found.add(a if k == 0 else f"{a}-{k}")
    return found


def check(root):
    using = Path(root) / "docs" / "using"
    problems = []
    pages = sorted(p.name for p in using.glob("*.md"))
    texts = {}
    for name in pages:
        raw = (using / name).read_bytes()
        try:
            texts[name] = raw.decode("ascii")
        except UnicodeDecodeError:
            problems.append(f"{name}: not ASCII")
            texts[name] = raw.decode("ascii", "replace")
    if "README.md" not in texts:
        return ["README.md: the index is missing"]
    # no place kept for a picture
    checked = dict(texts)
    front = Path(root) / "README.md"
    if front.is_file():
        checked["README.md (root)"] = front.read_bytes().decode("ascii", "replace")
    for name, text in sorted(checked.items()):
        for n, line in enumerate(text.split("\n"), 1):
            if "[screenshot:" in line:
                problems.append(f"{name}:{n}: a place kept for a picture that is not there")
    # the page set
    linked = []
    for n, line in prose_lines(texts["README.md"]):
        for target in links(line):
            target = target.split("#")[0]
            while target.startswith("./"):
                target = target[2:]
            if "/" not in target and target.endswith(".md"):
                linked.append(target)
    for name in pages:
        if name == "README.md":
            continue
        count = linked.count(name)
        if count == 0:
            problems.append(f"{name}: not linked from the index, docs/using/README.md")
        elif count > 1:
            problems.append(f"{name}: linked {count} times from the index")
    for target in sorted(set(linked)):
        if target not in pages:
            problems.append(f"README.md: links {target}, which is not a page of docs/using")
    # the manual
    mod = manual_module()
    try:
        data = mod.assemble(using)
        if mod.differences(using / "manuals", data):
            problems.append("manuals: not the assembly of the pages' sections (scripts/rdcu-manual.py --write)")
    except mod.ManualError as e:
        problems.append(f"manual: {e}")
    # steps, links and images
    images = using / "images"
    named = set()
    for name in pages:
        expect = {}
        for n, line in prose_lines(texts[name]):
            m = STEP.match(line)
            if m:
                indent, number = len(m.group(1)), int(m.group(2))
                want = expect.get(indent, 1)
                if number != want:
                    problems.append(f"{name}:{n}: step {number} where step {want} was due")
                expect[indent] = number + 1
                for deeper in [k for k in expect if k > indent]:
                    del expect[deeper]
            elif line.strip() == "" or line.startswith(" "):
                pass
            else:
                expect = {}
            for link in links(line):
                if "://" in link or link.startswith("mailto:"):
                    continue
                target, _, anchor = link.partition("#")
                if target.startswith("images/"):
                    img = target[len("images/"):]
                    if "/" in img or not img.endswith(".png") or not exact_exists(images, img):
                        problems.append(f"{name}:{n}: image {target} is not a .png in docs/using/images by that exact name")
                    named.add(img)
                    continue
                dest = (using / name) if not target else exact_path(using, target)
                if dest is None:
                    problems.append(f"{name}:{n}: link to {target}, which is not there by that exact name")
                elif anchor and dest.suffix == ".md" and anchor not in anchors(dest):
                    problems.append(f"{name}:{n}: link to {link}, whose heading is not there")
    readme = Path(root) / "README.md"
    if readme.is_file():
        mod = text_module()
        data = readme.read_bytes()
        prefix = b"docs/using/images/"
        text_lines = data.replace(b"\r\n", b"\n").split(b"\n")
        paths = re.findall(rb"""[^\s"'<>()\[\]`*]*""" + prefix + rb"""[^\s"'<>()\[\]`#?*]+""", data)
        paths = [p.rstrip(b".,;:") for p in paths]
        # a destination (inline, in angle brackets or in a reference definition)
        # is taken as written: a stray period, a space or no name included
        for found in re.findall(rb"(?m)(?:\]\(\s*|^ {0,3}\[[^\]\r\n]+\]:[ \t]*)(?:<([^<>\r\n]*)>|([^\s()<>]*))", data):
            paths += [v.split(b"#")[0] for v in found if prefix in v]
        paths += [v for v in re.findall(rb'(?i)src\s*=\s*"([^"]*)"', data) if prefix in v]
        paths += mod.readme_images(data)
        paths = [p[2:] if p.startswith(b"./") else p for p in paths]
        for path in sorted(set(paths)):
            full = path.decode("latin-1")
            img = full[len(prefix):]
            if (not path.startswith(prefix) or "/" in img or not img.endswith(".png")
                    or not exact_exists(images, img) or not (images / img).is_file()):
                problems.append(f"README.md (root): {full} is not a .png file of docs/using/images by that exact name")
        for line in text_lines:
            if (b"<img" in line.lower() or line.lstrip().lower().startswith(b"<td")) and not mod.CELL.fullmatch(line):
                problems.append(f"README.md (root): not a picture cell of the accepted form: {line.decode('latin-1')[:60]}")
        for src in mod.readme_images(data):
            if src.startswith(prefix):
                named.add(src[len(prefix):].decode("latin-1"))
    if images.is_dir():
        for f in sorted(os.listdir(images)):
            if f not in named:
                problems.append(f"images/{f}: no page names it")
    return problems


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.replace("\n", "\r\n").encode("ascii"))


GOOD_README = """# Using

- [A page](a.md): one.

<!-- MANUAL INDEX.TXT 1 -->
```text
NAMES
```
<!-- /MANUAL -->
"""
GOOD_A = """# A

1. First.
2. Second.

![shot](images/a.png)

"""
# one small section for every file of the manuals' list but the index
NAMES = [name for name, _ in manual_module().FILES[1:]]
GOOD_README = GOOD_README.replace("NAMES", "\n".join(NAMES))
GOOD_A += "".join("<!-- MANUAL %s 1 -->\n```text\nOne\n---\n\nText.\n```\n<!-- /MANUAL -->\n" % n for n in NAMES)
GOOD_MANUALS = dict({n: "One\n---\n\nText.\n" for n in NAMES}, **{"INDEX.TXT": "\n".join(NAMES) + "\n"})
PNG = b"\x89PNG\r\n\x1a\n"


def fixture(root, readme=GOOD_README, a=GOOD_A, manual=None, extra=None, png=True):
    u = Path(root) / "docs" / "using"
    write(u / "README.md", readme)
    write(u / "a.md", a)
    for name, text in GOOD_MANUALS.items():
        write(u / "manuals" / name, text + (manual or ""))
    if png:
        (u / "images").mkdir(parents=True, exist_ok=True)
        (u / "images" / "a.png").write_bytes(PNG)
    if extra:
        extra(u)


SELF_CASES = [
    ("a good tree", {}, 0),
    ("a page missing from the index", {"extra": lambda u: write(u / "b.md", "# B\n")}, 1),
    ("the index linking a missing page", {"readme": GOOD_README.replace("(a.md): one.", "(a.md): one.\n- [B](b.md): two.")}, 1),
    ("steps out of order", {"a": GOOD_A.replace("2. Second.", "3. Second.")}, 1),
    ("an image missing", {"png": False}, 1),
    ("an image no page names", {"extra": lambda u: (u / "images" / "z.png").write_bytes(PNG)}, 1),
    ("an image named in another case", {"a": GOOD_A.replace("images/a.png", "images/A.png")}, 2),
    ("a link to a missing page", {"a": GOOD_A + "\nSee [b](b.md).\n"}, 1),
    ("a link to a missing page through ./", {"a": GOOD_A + "\nSee [b](./b.md).\n"}, 1),
    ("a link to a missing heading", {"a": GOOD_A + "\nSee [x](#nothing-here).\n"}, 1),
    ("a good link to a heading", {"a": GOOD_A + "\nSee [x](#a).\n"}, 0),
    ("an image link with a title, missing", {"a": GOOD_A + "\n![y](images/y.png \"Y\")\n"}, 1),
    ("an image link with a single-quoted title, missing", {"a": GOOD_A + "\n![y](images/y.png 'Y')\n"}, 1),
    ("a reference-style image, missing", {"a": GOOD_A + "\n![y][r]\n\n[r]: images/y.png\n"}, 1),
    ("an index link through ./ with a heading", {"readme": GOOD_README.replace("(a.md)", "(./a.md#a)")}, 0),
    ("a page linked twice from the index, once through ./", {"readme": GOOD_README.replace("(a.md): one.", "(a.md): one.\n- [Again](./a.md): again.")}, 1),
    ("a manual edited by hand", {"manual": "More.\n"}, 1),
    ("a place kept for a picture", {"a": GOOD_A + "\n[screenshot: Setup]\n"}, 1),
    ("a place kept for a picture in README.md",
     {"extra": lambda u: write(u.parent.parent / "README.md", "# R\n\n   [screenshot: Setup]\n")}, 1),
    ("a section not closed", {"a": GOOD_A.replace("<!-- /MANUAL -->\n", "")}, 1),
    ("a manual the index does not name", {"readme": GOOD_README.replace("SOUND.TXT", "")}, 1),
]


def root_readme(line):
    """A fixture's extra: the root README.md with this line and a new z.png."""
    def make(u):
        (u / "images" / "z.png").write_bytes(PNG)
        write(u.parent.parent / "README.md", "# R\n\n" + line + "\n")
    return make


def table(name):
    return ('<table>\n<tr>\n<td width="50%%" valign="top"><img src="docs/using/images/%s" alt="z" '
            'width="100%%"><br>Z.</td>\n</tr>\n</table>' % name)


def a_folder(u):
    (u / "images" / "d.png").mkdir()
    write(u.parent.parent / "README.md", "# R\n\n" + table("d.png") + "\n")


TAG = table("z.png")
SELF_CASES += [
    ("an image the root README shows", {"extra": root_readme(TAG)}, 0),
    ("an image the root README only links", {"extra": root_readme("![z](docs/using/images/z.png)")}, 1),
    ("an image the root README names only in a fence", {"extra": root_readme("```\n" + TAG + "\n```")}, 1),
    ("an image the root README names only in a code span", {"extra": root_readme("`\n" + TAG + "\n`")}, 1),
    ("an image the root README names only in a comment", {"extra": root_readme("<!--\n" + TAG + "\n```\n-->")}, 1),
    ("an image the root README names in another case", {"extra": root_readme(table("Z.png"))}, 2),
    ("a missing image the root README links in angle brackets", {"extra": root_readme(TAG + "\n\n[y](<docs/using/images/y.png>)")}, 1),
    ("a src that goes on after a good name", {"extra": root_readme(TAG + '\n\n<img src="docs/using/images/z.png gone">')}, 1),
    ("a path with a folder before docs", {"extra": root_readme(TAG + "\n\n[y](docs/docs/using/images/z.png)")}, 1),
    ("a missing image on a list step's continuation", {"extra": root_readme(TAG + "\n\n1. A.\n\n    ![y](docs/using/images/y.png)")}, 1),
    ("a good path with ./ before it", {"extra": root_readme(TAG + "\n\n[z](./docs/using/images/z.png)")}, 0),
    ("a link with a period after the name", {"extra": root_readme(TAG + "\n\n![y](docs/using/images/z.png.)")}, 1),
    ("a link with no name", {"extra": root_readme(TAG + "\n\n![y](docs/using/images/)")}, 1),
    ("a good path in bold before a period", {"extra": root_readme(TAG + "\n\nSee **docs/using/images/z.png**.")}, 0),
    ("a reference definition with a period after the name", {"extra": root_readme(TAG + "\n\n[y]: docs/using/images/z.png.")}, 1),
    ("angle brackets with more after the name", {"extra": root_readme(TAG + "\n\n![y](<docs/using/images/z.png copy>)")}, 1),
    ("good destinations of each form", {"extra": root_readme(TAG + "\n\n[y]: docs/using/images/z.png\n[w](<docs/using/images/z.png>)")}, 0),
    ("a picture cell with a misspelled folder", {"extra": root_readme(TAG + "\n\n" + TAG.replace("images/z", "image/z"))}, 1),
    ("a cell with an empty src beside a good one", {"extra": root_readme(TAG + "\n\n" + TAG.replace("docs/using/images/z.png", ""))}, 1),
    ("a cell with a misspelled src attribute", {"extra": root_readme(TAG + "\n\n" + TAG.replace("src=", "scr="))}, 1),
    ("an indented cell with a misspelled src attribute", {"extra": root_readme(TAG + "\n\n    " + TAG.split("\n")[2].replace("src=", "scr="))}, 1),
    ("a folder the root README shows as an image", {"extra": a_folder}, 1),
]


def self_test():
    for what, kw, want in SELF_CASES:
        with tempfile.TemporaryDirectory() as root:
            fixture(root, **kw)
            got = check(root)
        if (want == 0) != (len(got) == 0) or (want and len(got) < want):
            print(f"ERROR: using check self-test: {what}: {len(got)} problems, {want} expected: {got}")
            return None
    return len(SELF_CASES)


def main(argv):
    root = ROOT
    only = False
    args = list(argv)
    while args:
        a = args.pop(0)
        if a == "--self-test":
            only = True
        elif a == "--root" and args:
            root = Path(args.pop(0)).resolve()
        else:
            print("usage: check-using.py [--self-test] [--root DIR]")
            return 2
    n = self_test()
    if n is None:
        return 1
    if only:
        print(f"OK: using check self-test: {n} cases")
        return 0
    problems = check(root)
    if problems:
        print("ERROR: using check: these need attention:")
        for p in problems:
            print("  " + p)
        return 1
    print(f"OK: using check: the pages, the index, the manual's sections, the steps and the links ({n} self-test cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
