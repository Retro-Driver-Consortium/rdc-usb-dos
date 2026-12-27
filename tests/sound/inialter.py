#!/usr/bin/env python3
"""Require the SYSTEM.INI settings model to fail each altered copy of rdcusini.c."""
import argparse
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--target", choices=("nt", "linux"), default="nt")
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    root = here.parent.parent
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    code = (root / "src/sound/rdcusini.c").read_text(encoding="ascii")
    variants = (
        ("normal", "", ""),
        ("no upper bound", "n > 65535UL || ", ""),
        ("trailing text taken", " || *s != stop", ""),
        ("no digits taken", "!digits || ", ""),
        ("mute range", "left > 1 :", "left > 2 :"),
        ("two sources", "left != 1 && left != 2", "left != 1 && left != 2 && left != 3"),
        ("mute before volumes", "i < 6 ? (unsigned long)i :", "i < 5 ? (unsigned long)i :"),
        ("key without the product", "hex4(hex4(out, vid), pid)", "hex4(out, vid)"),
        ("right channel lost", "*value = left | right << 16;", "*value = left;"),
    )
    for name, old, new in variants:
        if old and code.count(old) != 1:
            print(name, "the text to alter is not there once")
            return 1
        source = work / "rdcusini.c"
        source.write_text(code.replace(old, new) if old else code, encoding="ascii")
        exe = work / "inimodel.exe"
        exe.unlink(missing_ok=True)
        subprocess.run([
            "wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx", "-we" if not old else "-w0",
            f"-I{root / 'src/include'}", f"-I{root / 'src/sound'}", f"-fe={exe}",
            str(here / "inimodel.c"), str(source),
        ], cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=60)
        if (result.returncode == 0) == bool(old):
            print(name, result.returncode, result.stdout, result.stderr)
            return 1
        print(name, result.returncode, result.stdout.strip().splitlines()[0] if result.stdout else "")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
