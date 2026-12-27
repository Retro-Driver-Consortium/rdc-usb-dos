"""Build and run the E4 probe model and its altered copies (record 0010, section 20.9).

Each altered copy of src/win386/rdcupsn.c must fail its named check of
tests/win386/poisonmod.c.
"""

import argparse
import os
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[2]
MODEL = Path(__file__).resolve().with_name("poisonmod.c")
PROBE = ROOT / "src/win386/rdcupsn.c"

ALTERATIONS = (
    ("fill-short", "    while (at < end)\n        *at++",
     "    while (at + 1 < end)\n        *at++", "exit fills every BSS dword"),
    ("fill-past-end", "    while (at < end)\n        *at++",
     "    while (at <= end)\n        *at++", "exit fills every BSS dword"),
    ("fill-any-message", "    if (message != POISON_SYSTEM_EXIT)\n        return;",
     "    if (message == 0)\n        return;", "each message of the session reaches the dispatch once"),
    ("skip-never", "    return poison_state == POISON_FILLED;",
     "    return poison_state == 0;", "no C dispatch after the fill"),
    ("keep-state", "    poison_state = POISON_CLEAN;\n    poison_prefix('Z');",
     "    poison_prefix('Z');", "stale state still lets the critical init through"),
    ("report-after-clear", "    poison_value(before);",
     "    poison_value(before - before + rdcu_poison_count(first, end));",
     "second start reports the pattern found before the clear"),
    ("lose-stale", "    u32 stale = poison_state == POISON_FILLED;",
     "    u32 stale = 0;", "stale state is reported"),
    ("count-first-only", "        if (*first++ == RDCU_POISON_WORD)\n            ++count;",
     "        if (*first++ == RDCU_POISON_WORD) {\n            ++count;\n            break;\n        }",
     "second start reports the pattern found before the clear"),
    ("count-left-as-pattern", "        if (*first++)\n            ++count;",
     "        if (*first++ == RDCU_POISON_WORD)\n            ++count;", "what is left of the pattern is counted"),
)


def run_model(wcl, host, work, expected=None):
    exe = work / ("poisonmod.exe" if host == "nt" else "poisonmod")
    env = dict(os.environ, TMPDIR=str(work), TEMP=str(work), TMP=str(work))
    stack_options = ["-s"] if host == "linux" else []
    subprocess.run([str(wcl), "-q", "-bt=" + host, "-l=" + host, *stack_options, "-wx", "-we",
                    "-i=" + str(work),
                    "-fo=" + str(work) + os.sep, "-fe=" + str(exe), str(MODEL)],
                   cwd=work, env=env, check=True, timeout=120)
    result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=30)
    if expected is None:
        if result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        print(result.stdout.strip(), flush=True)
    elif result.returncode != 1 or "FAIL " + expected not in result.stderr.splitlines():
        raise SystemExit(f"{work.name}: expected {expected}, got "
                         f"exit {result.returncode}\n{result.stdout}{result.stderr}")
    else:
        print(f"{work.name} rejected: {expected}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", type=Path, required=True)
    parser.add_argument("--host", choices=("nt", "linux"), required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(PROBE, work / PROBE.name)
    run_model(args.wcl, args.host, work)
    original = PROBE.read_text(encoding="ascii")
    for name, old, new, expected in ALTERATIONS:
        if original.count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        folder = work / name
        folder.mkdir(exist_ok=True)
        (folder / PROBE.name).write_text(original.replace(old, new), encoding="ascii", newline="\r\n")
        run_model(args.wcl, args.host, folder, expected)
        shutil.rmtree(folder)
    print(f"poisonalt: {len(ALTERATIONS)} altered copies rejected")


if __name__ == "__main__":
    main()
