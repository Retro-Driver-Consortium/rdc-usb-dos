#!/usr/bin/env python3
"""Run the record 0050 settings-file matrix on separate DOS bases."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import sys

import hostrun as H


def read_system(a, root, system, base, port):
    folder = root / system
    cmd = [sys.executable, "-B", str(Path(__file__).with_name("readrun.py")), "--scenario", a.scenario,
           "--system", system, "--base", str(base), "--driver", str(a.driver), "--run", str(folder),
           "--port", str(port), "--mem", a.mem, "--hc", a.hc, "--qemu", a.qemu]
    if a.nasm:
        cmd.extend(("--nasm", a.nasm))
    completed = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               encoding="ascii", errors="backslashreplace")
    summary = folder / "result.json"
    result = {"system": system, "exit": completed.returncode, "output": completed.stdout.splitlines()}
    if summary.is_file():
        result["cases"] = json.loads(summary.read_text(encoding="ascii"))["cases"]
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--driver", required=True, type=Path, metavar="OUTDIR")
    ap.add_argument("--base", action="append", required=True, metavar="SYSTEM=IMAGE",
                    help="repeat for msdos622, fd14 and optionally msdos71")
    ap.add_argument("--run", required=True, help="new or empty folder for the runs and summary.json")
    ap.add_argument("--scenario", choices=("ini", "xhcirules"), default="ini",
                    help="ini: the settings-file matrix; xhcirules: the two xHCI rules of record 0050")
    ap.add_argument("--port", type=int, default=4910, help="first of the distinct QMP ports")
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--mem", choices=("raw", "vcpi", "high"), default="raw")
    ap.add_argument("--hc", choices=("uhci", "ohci", "ehci", "xhci", "nec"), default="xhci")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--nasm")
    a = ap.parse_args()
    bases = {}
    systems = ("msdos622", "fd14", "msdos71")
    for assignment in a.base:
        system, sep, path = assignment.partition("=")
        if not sep or not path or system not in systems or system in bases:
            ap.error("give one --base SYSTEM=IMAGE each for msdos622 and fd14, and optionally msdos71")
        bases[system] = Path(path)
    for system in systems[:2]:
        if system not in bases:
            ap.error("missing --base for " + system)
    for system, base in bases.items():
        if not base.is_file():
            ap.error("base for %s is not a file: %s" % (system, base))
    needed = ("RDCUDOS.SYS", "RDCUCORE.BIN") + (("RDCUTRDO.EXE",) if a.scenario == "xhcirules" else ())
    for name in needed:
        if not (a.driver / name).is_file():
            ap.error("--driver must contain " + name)
    if a.jobs < 1 or not 1 <= a.port <= 65536 - len(bases):
        ap.error("give a positive job count and enough consecutive QMP ports")

    root = Path(H.fresh_run_dir(a.run, [a.driver, *bases.values()]))
    skipped = {}
    if "msdos71" not in bases:
        skipped["msdos71"] = "no MS-DOS 7.1 base supplied"
        print("SKIP msdos71: " + skipped["msdos71"])

    with ThreadPoolExecutor(max_workers=min(a.jobs, len(bases))) as pool:
        pending = {system: pool.submit(read_system, a, root, system, base, a.port + i)
                   for i, (system, base) in enumerate(bases.items())}
        results = []
        for system, future in pending.items():
            try:
                result = future.result()
            except Exception as e:
                result = {"system": system, "exit": 1, "output": [str(e)]}
            results.append(result)
            for line in result["output"]:
                print("%s: %s" % (system, line))
            print("%s %s (exit %d)" % ("FAIL" if result["exit"] else "PASS", system, result["exit"]))
    summary = {"controller": a.hc, "mem": a.mem, "skipped": skipped, "systems": results}
    (root / "summary.json").write_text(json.dumps(summary, indent=1) + "\n", encoding="ascii")
    return int(any(result["exit"] for result in results))


if __name__ == "__main__":
    sys.exit(main())

