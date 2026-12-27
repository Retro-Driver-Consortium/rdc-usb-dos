"""Compile the DOS image's ring and service for logmodel.c and try an altered copy."""

import argparse
from pathlib import Path
import subprocess


def section(path, start, end):
    # The rest of each image unit depends on ring-0 code unrelated to the log.
    text = path.read_text(encoding="ascii")
    first = text.index(start)
    return text[first:text.index(end, first)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dos", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()

    ring = section(args.dos / "rdcutest.c", "#define LOG_RING", "/* ---- 64-bit arithmetic")
    service = section(args.dos / "rdcusvc.c", "RDCU_BOOL RdcuSvcLogLine(", "/* ---- registers")
    setup = '#include "rdcucpu.h"\n#include "rdcutest.h"\n#include "rdcuhost.h"\n'
    marker = "    if (need_lf) log_c('\\n');\n"
    if ring.count(marker) != 1:
        parser.error("cannot locate the line feed to remove")

    for name, code in (("normal", ring), ("no-lf", ring.replace(marker, ""))):
        work = (args.work / name).resolve()
        work.mkdir(parents=True, exist_ok=True)
        src = work / "logimpl.c"
        src.write_text(setup + "#define have_tsc rdcu_have_tsc\n" + code + service,
                       encoding="ascii")
        exe = work / "logmodel.exe"
        # PowerShell passes no "--" on to the script; a shell does.
        given = args.command[1:] if args.command[:1] == ["--"] else args.command
        command = [arg.format(dir=work, exe=exe, src=src) for arg in given]
        subprocess.run(command, cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, universal_newlines=True)
        print(result.stdout, end="")
        if name == "normal" and result.returncode != 0:
            return 1
        if name == "no-lf" and (result.returncode != 1 or
                               "FAIL second unterminated line accepted" not in result.stdout):
            print("logmodel: the altered copy did not fail the consecutive line check")
            return 1

    print("logmodel: 1 altered copy rejected")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
