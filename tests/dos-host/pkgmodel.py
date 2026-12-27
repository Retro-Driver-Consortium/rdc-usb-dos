"""Check the package IDs written for each interface flag setting."""

import argparse
import os
from pathlib import Path
import subprocess
import sys


FLAG = "RDCU_API_V09"
FILES = ("rdcupkg.h", "rdcupkg.inc", "rdcupktf.inc")


def package(script, out, flag):
    env = os.environ.copy()
    if flag is None:
        env.pop(FLAG, None)
    else:
        env[FLAG] = flag
    return subprocess.run([sys.executable, "-I", "-B", str(script), "--out", str(out)],
                          env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--script", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()

    packages = {}
    for name, flag in (("unset", None), ("empty", ""), ("zero", "0"), ("one", "1")):
        out = args.work / name
        package(args.script, out, flag).check_returncode()
        packages[name] = [(out / file).read_bytes() for file in FILES]

    if packages["unset"] != packages["one"]:
        sys.exit("pkgmodel: unset RDCU_API_V09 must match explicit 1")
    if packages["empty"] != packages["one"]:
        sys.exit("pkgmodel: empty RDCU_API_V09 must match explicit 1")
    for file, default, off in zip(FILES, packages["unset"], packages["zero"]):
        if default == off:
            sys.exit("pkgmodel: unset RDCU_API_V09 must differ from explicit 0 in " + file)
    invalid = package(args.script, args.work / "invalid", "2")
    if invalid.returncode != 1 or FLAG.encode("ascii") not in invalid.stderr:
        sys.exit("pkgmodel: invalid RDCU_API_V09 must be rejected")

    print("pkgmodel: unset and empty match 1, differ from 0, and invalid is rejected")


if __name__ == "__main__":
    main()
