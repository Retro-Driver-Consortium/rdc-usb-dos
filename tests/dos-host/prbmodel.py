#!/usr/bin/env python3
"""Run the model of the callback probe's IOPL and RF rules and require each altered copy to fail."""
import argparse
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--target", choices=("nt", "linux"), default="nt")
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    rule = (here.parent.parent / "src/win386/rdcuvpbc.h").read_text(encoding="ascii")
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    variants = (
        ("normal", "", ""),
        ("other flags passed", "                differs &= ~EFLAGS_IOPL;", "                differs = 0;"),
        ("other registers passed", "        if (differs)\n            return 0;", "        if (differs && i == CLIENT_EFLAGS)\n            return 0;"),
        ("lowered passed", "!(before[i] & EFLAGS_IOPL) && (after[i] & EFLAGS_IOPL) == EFLAGS_IOPL", "(before[i] ^ after[i]) & EFLAGS_IOPL"),
        ("protected mode passed", "    if (mode_before || mode_after)\n", "    if (mode_before != mode_after)\n"),
        ("not V86 passed", "(before[i] & EFLAGS_VM) && ", ""),
        ("RF hides another flag", "(i == CLIENT_EFLAGS ? EFLAGS_RF : 0))", "(i == CLIENT_EFLAGS ? (before[i] ^ after[i]) | EFLAGS_RF : 0))"),
        ("RF hides a register", "(i == CLIENT_EFLAGS ? EFLAGS_RF : 0))", "(i == CLIENT_EFLAGS ? EFLAGS_RF : before[i] ^ after[i]))"),
        ("RF hides the mode", "    if (mode_before != mode_after)\n        return 0;\n    for", "    for"),
    )
    for name, old, new in variants:
        if old and rule.count(old) != 1:
            print(name, "the text to alter is not there once")
            return 1
        (work / "rdcuvpbc.h").write_text(rule.replace(old, new) if old else rule, encoding="ascii")
        (work / "prbmodel.c").write_text((here / "prbmodel.c").read_text(encoding="ascii"), encoding="ascii")
        exe = work / "prbmodel.exe"
        exe.unlink(missing_ok=True)
        subprocess.run(["wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx", "-we" if not old else "-w0",
                        "-i=.", "-fe=prbmodel.exe", "prbmodel.c"], cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=60)
        if (result.returncode == 0) == bool(old):
            print(name, result.returncode, result.stdout, result.stderr)
            return 1
        print(name, result.returncode, result.stdout.strip().splitlines()[-1] if result.stdout else "")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
