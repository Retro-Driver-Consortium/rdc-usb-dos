"""Build RDCUSERP's host test with single faults in copied tool logic."""
import argparse
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar

ALTERATIONS = (
    ("invalid decimal or unsupported rate", " || n > (0xFFFFFFFFUL - digit) / 10", ""),
    ("map COM9 to slot 1", "rows[i].index, bps", "com, bps"),
    ("unaligned length", " || bytes % RDCU_SERPORT_BYTES", ""),
    ("list formatting", "bytes > SER_ROWS * RDCU_SERPORT_BYTES", "bytes >= SER_ROWS * RDCU_SERPORT_BYTES"),
    ("duplicate slot", "(slots & (1U << slot))", "(slots & 0U)"),
    ("duplicate COM", "(ports & (1U << com))", "(ports & 0U)"),
    ("bounded sanitized name", "c <= 0x7E", "c <= 0x7F"),
    ("old driver", "< RDCU_API_VERSION_10", "< 9"),
    ("RATE rejects zero target", "!valid_rate(req.retlen)", "req.retlen && !valid_rate(req.retlen)"),
    ("RATE rejects unsupported target", "!valid_rate(req.retlen)", "!req.retlen"),
    ("RATE rejects mismatched set echo", " || (bps && req.retlen != bps)", ""),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(parser)
    parser.add_argument("--src", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("cmd", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    cmd = args.cmd[1:] if args.cmd[:1] == ["--"] else args.cmd
    if not cmd:
        parser.error("compiler command required after --")
    original = args.src.read_bytes()

    def one(item):
        number, (assertion, old, new) = item
        old, new = old.encode("ascii"), new.encode("ascii")
        if original.count(old) != 1:
            print("serpalter: expected one replacement site for " + assertion)
            return 1
        folder = args.work.resolve() / ("a%02d" % number)
        folder.mkdir(parents=True, exist_ok=True)
        source = folder / args.src.name
        source.write_bytes(original.replace(old, new))
        exe = folder / ("serptest.exe" if sys.platform == "win32" else "serptest")
        command = [x.replace("{src}", str(source)).replace("{exe}", str(exe))
                   .replace("{dir}", str(folder)) for x in cmd]
        build = altpar.run(command, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if build.returncode:
            print(build.stdout.decode("ascii", "replace"))
            return 1
        result = altpar.run([str(exe), "stdout.txt", "stderr.txt"], cwd=folder,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode != 1 or ("FAIL " + assertion).encode("ascii") not in result.stdout.splitlines():
            print("serpalter: expected FAIL " + assertion)
            return 1
        print("serpalter: caught " + assertion)
        return 0

    results = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(args))
    return 130 if results is None else int(any(results))


if __name__ == "__main__":
    sys.exit(main())
