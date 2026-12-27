"""Host test of scripts/rdcu-manual.py and scripts/check-using.py (design record 0048, section 10.7).

Each case builds a small docs/using tree in a temporary folder, runs the two
scripts on it as the build runs them, and checks the exit status: the good
tree must pass, and each altered copy must fail.

    python -I -B tests/using/usingtest.py
"""

import importlib.util
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MANUAL = ROOT / "scripts" / "rdcu-manual.py"
USING = ROOT / "scripts" / "check-using.py"

sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location("rdcu_manual", MANUAL)
NAMES = None


def names():
    mod = importlib.util.module_from_spec(_spec)
    _spec.loader.exec_module(mod)
    return [name for name, _ in mod.FILES[1:]]


def block(name, k, title, text):
    rule = "-" * len(title)
    return f"<!-- MANUAL {name} {k} -->\n```text\n{title}\n{rule}\n\n{text}\n```\n<!-- /MANUAL -->\n"


NAMES = names()
README = """# Using

- [Install](install.md): install.
- [Tool](tool.md): the tool.

<!-- MANUAL INDEX.TXT 1 -->
```text
""" + "\n".join(NAMES) + """
```
<!-- /MANUAL -->
""" + "".join(block(n, 1, "Other", "Text.") for n in NAMES if n not in ("INSTALL.TXT", "DOS.TXT"))
INSTALL = """# Install

1. Run Setup.
2. Restart.

""" + block("INSTALL.TXT", 1, "Installing", 'Run RDCUINS.EXE (see DOS.TXT, "The tool").\n')
TOOL = """# Tool

""" + block("DOS.TXT", 1, "Disks", "Disks.") + block("DOS.TXT", 2, "The tool", "Run RDCUTRDO.EXE.")


def crlf(text):
    return text.replace("\n", "\r\n").encode("ascii")


def tree(root, files):
    u = Path(root) / "docs" / "using"
    u.mkdir(parents=True)
    for name, data in files.items():
        (u / name).parent.mkdir(exist_ok=True)
        (u / name).write_bytes(data if isinstance(data, bytes) else crlf(data))
    return u


def run(script, root, *args):
    r = subprocess.run([sys.executable, "-I", "-B", str(script), "--root", str(root)] + list(args),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode, r.stdout.decode("ascii", "replace")


def good_files():
    return {"README.md": README, "install.md": INSTALL, "tool.md": TOOL}


def written_manual(files):
    with tempfile.TemporaryDirectory() as root:
        tree(root, files)
        rc, out = run(MANUAL, root, "--write")
        if rc:
            raise SystemExit("usingtest: the good tree does not assemble: " + out)
        folder = Path(root) / "docs" / "using" / "manuals"
        return {"manuals/" + p.name: p.read_bytes() for p in folder.iterdir()}


def main():
    failures = 0
    good = good_files()
    manual = written_manual(good)
    head = "RDC USB: the DOS driver in use"
    expect = crlf(head + "\n" + "=" * len(head) + "\n\n1. Disks\n--------\n\nDisks.\n\n"
                  "2. The tool\n-----------\n\nRun RDCUTRDO.EXE.\n")
    if manual["manuals/DOS.TXT"] != expect or len(manual) != len(NAMES) + 1:
        print("FAIL a file is not its sections in order, numbered, CR LF")
        failures += 1
    else:
        print("ok   a file is its sections in order, numbered, CR LF")

    def case(what, files, want_manual_fail, want_using_fail=True):
        nonlocal failures
        with tempfile.TemporaryDirectory() as root:
            tree(root, files)
            rc_m, out_m = run(MANUAL, root, "--check")
            rc_u, out_u = run(USING, root)
        ok = (rc_m != 0) == want_manual_fail and (rc_u != 0) == want_using_fail
        print(("ok   " if ok else "FAIL ") + what)
        if not ok:
            print("     manual: %d %s     using: %d %s" % (rc_m, out_m.strip(), rc_u, out_u.strip()))
            failures += 1

    base = dict(good, **manual)
    case("the good tree passes both", base, False, False)
    pictured = dict(base, **{"install.md": INSTALL.replace('"The tool").\n', '"The tool").\n\n[screenshot: Setup]\n')})
    case("a place for a picture is left out of the manual and refused on the page", pictured, False)
    case("a place for a picture in README.md", dict(base, **{"../../README.md": "# R\n\n[screenshot: Setup]\n"}), False)
    case("a manual edited by hand", dict(base, **{"manuals/DOS.TXT": manual["manuals/DOS.TXT"] + b"More.\r\n"}), True)
    case("a manual missing", good, True)
    case("a manual no page holds", dict(base, **{"manuals/OLD.TXT": b"Old.\r\n"}), True)
    case("sections out of number (2 missing)",
         dict(base, **{"tool.md": TOOL.replace("DOS.TXT 2", "DOS.TXT 3")}), True)
    case("a section number used twice", dict(base, **{"tool.md": TOOL.replace("DOS.TXT 2", "DOS.TXT 1")}), True)
    case("a file not in the list", dict(base, **{"tool.md": TOOL + block("OTHER.TXT", 1, "O", "o")}), True)
    case("a section not closed", dict(base, **{"tool.md": TOOL.replace("<!-- /MANUAL -->\n", "", 1)}), True)
    case("a section without its text fence", dict(base, **{"tool.md": TOOL.replace("```text\n", "", 1)}), True)
    case("an LF line end in a section",
         dict(base, **{"tool.md": crlf(TOOL).replace(b"Run RDCUTRDO.EXE.\r\n", b"Run RDCUTRDO.EXE.\n")}), True)
    case("the index on a page other than the index page",
         dict(base, **{"README.md": README.replace("INDEX.TXT 1", "DOCKS.TXT 2"),
                       "tool.md": TOOL + block("INDEX.TXT", 1, "I", "x")}), True)
    case("a file the index does not name",
         dict(base, **{"README.md": README.replace("SOUND.TXT\n", "\n", 1)}), True)
    case("a reference to a section that is not there",
         dict(base, **{"tool.md": TOOL.replace("2 -->\n```text\nThe tool", "2 -->\n```text\nThe program")}), True)
    case("a reference without its file to another file's section",
         dict(base, **{"install.md": INSTALL.replace("see DOS.TXT, ", "see ")}), True)
    case("a line of more than 79 columns",
         dict(base, **{"tool.md": TOOL.replace("Run RDCUTRDO.EXE.", "x" * 80)}), True)
    big = TOOL.replace("Run RDCUTRDO.EXE.", "Run RDCUTRDO.EXE.\n" + ("x" * 70 + "\n") * 700)
    case("a file of 48,000 bytes or more", dict(base, **{"tool.md": big}), True)
    case("a page missing from the index", dict(base, **{"extra.md": "# Extra\n"}), False)
    case("steps out of order",
         dict(base, **{"install.md": INSTALL.replace("2. Restart.", "3. Restart.")}), False)
    case("a link to a page that is not there",
         dict(base, **{"install.md": INSTALL.replace("2. Restart.", "2. Restart ([see](gone.md)).")}), False)
    case("an image that is not there",
         dict(base, **{"install.md": INSTALL.replace("2. Restart.", "2. Restart.\n\n![x](images/x.png)")}), False)
    if failures:
        print("usingtest: %d cases failed" % failures)
        return 1
    print("usingtest: all cases as expected")
    return 0


if __name__ == "__main__":
    sys.exit(main())
