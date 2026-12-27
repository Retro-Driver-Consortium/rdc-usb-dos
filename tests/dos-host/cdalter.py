#!/usr/bin/env python3
"""Build altered copies of the CD link and require each named cdmodel failure.

    python cdalter.py [--jobs N] --src PATH --work DIR -- <the compile command>

Use the cdmodel compile command from the build with {src} for rdcucdl.c and
{exe} for the output. The compiler runs in each copy's own folder.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar  # noqa: E402

ALTERATIONS = [
    ("split read: a lost slot keeps the moved count",
     "    cst.failed++;\n    if (st == SRBST_SELECTION_TIMEOUT",
     "    cst.failed++;\n    if (!UsbScsiSlotPresent(d->slot)) *done = 0;\n"
     "    if (st == SRBST_SELECTION_TIMEOUT"),
    ("split read: status 0Ah keeps the moved count",
     "    cst.failed++;\n    if (st == SRBST_SELECTION_TIMEOUT",
     "    cst.failed++;\n    if (st == SRBST_SELECTION_TIMEOUT) *done = 0;\n"
     "    if (st == SRBST_SELECTION_TIMEOUT"),
    ("split read: missing sense keeps the moved count",
     "        if (!(r->SrbStatus & SRBST_AUTOSENSE_VALID) || sense == NULL) return -1;",
     "        if (!(r->SrbStatus & SRBST_AUTOSENSE_VALID) || sense == NULL) {\n"
     "            *done = 0;\n"
     "            return -1;\n"
     "        }"),
    ("split read: a refusal before dispatch reports zero",
     "    if (!UsbScsiSlotPresent(d->slot)) return not_present(sense);",
     "    if (!UsbScsiSlotPresent(d->slot)) {\n"
     "        *done = r->Transferred;\n"
     "        return not_present(sense);\n"
     "    }"),
    ("packet: a READ block above 64 KB refused before dispatch",
     "    return n % count == 0 && n / count <= 65536UL;", "    return n % count == 0;"),
    ("sense: padding past the additional length is absent",
     "    if (have > 8 && 8UL + in[7] < have)", "    if (have > 8 && in[7] && 8UL + in[7] < have)"),
    ("sense: ASC within the length, ASCQ past it",
     "    if (have > 8 && 8UL + in[7] < have) have = 8UL + in[7];",
     "    if (have > 8 && 9UL + in[7] < have) have = 9UL + in[7];"),
    ("sense: descriptor format taken apart",
     "    if (code == 0x72 || code == 0x73) {", "    if (0) {"),
    ("split read: an event wait timeout reports zero",
     "    if (timed_out) {\n        cst.failed++;",
     "    if (timed_out) {\n        *done = r->Transferred;\n        cst.failed++;"),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    altpar.add_arguments(parser)
    parser.add_argument("--src", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command:
        parser.error("a compile command is required")
    source = args.src.read_text(encoding="ascii")

    def one(item):
        number, (assertion, old, new) = item
        if source.count(old) != 1:
            sys.exit("cdalter: expected one source match for " + assertion)
        folder = args.work.resolve() / ("a%02d" % number)
        folder.mkdir(parents=True, exist_ok=True)
        copy = folder / "rdcucdl.c"
        copy.write_bytes(source.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        exe = folder / ("cdmodel.exe" if os.name == "nt" else "cdmodel")
        compile_command = [arg.replace("{src}", str(copy)).replace("{exe}", str(exe))
                           for arg in command]
        build = altpar.run(compile_command, cwd=folder, env=altpar.copy_env(folder),
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if build.returncode != 0:
            sys.exit("cdalter: compile exit %d for %s:\n%s" %
                     (build.returncode, assertion, build.stdout.decode("ascii", "replace")))
        run = altpar.run([str(exe)], cwd=folder, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, timeout=30)
        output = run.stdout.decode("ascii", "replace")
        failures = [line for line in output.splitlines() if line.startswith("cdmodel: FAIL ")]
        if run.returncode != 1 or failures != ["cdmodel: FAIL " + assertion]:
            sys.exit("cdalter: expected only %s, got exit %d:\n%s" %
                     (assertion, run.returncode, output))
        print("cdalter: compile exit 0, model exit 1: " + assertion)
        return 0

    results = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(args))
    if results is None:
        sys.exit(130)
    print("cdalter: %d altered copies failed as expected" % len(ALTERATIONS))


if __name__ == "__main__":
    main()
