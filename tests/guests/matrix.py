"""Runs baseline.py over a list of runs, several guests at a time.

  matrix.py --plan PLAN.txt --runs DIR --jobs N --port0 P [--only NAME ...]
            [--common "ARGS"]

PLAN.txt: one run per line, "NAME ARGS..." (the arguments of baseline.py,
or of the --runner script,
other than --work, --port and the common ones); # starts a comment. Each run
works in DIR\\NAME; a run whose DIR\\NAME\\result.json exists is skipped. The
environment's paths go in --common, for example
  --common "--winusb OUT\\winusb --bin BIN"
"""
import argparse
import os
import shlex
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--plan", required=True)
    ap.add_argument("--runs", required=True)
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--port0", type=int, default=4700)
    ap.add_argument("--common", default="")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--runner", default="baseline.py",
                    help="the script of one run: baseline.py, or win95run.py for Windows 95")
    a = ap.parse_args()
    todo = []
    for line in open(a.plan):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        name, *args = shlex.split(line, posix=False)
        if a.only and name not in a.only:
            continue
        if os.path.exists(os.path.join(a.runs, name, "result.json")):
            continue
        todo.append((name, args))
    running = {}
    free_ports = list(range(a.port0, a.port0 + 2 * a.jobs, 2))  # win95run.py also uses port + 1
    while todo or running:
        while todo and len(running) < a.jobs:
            name, args = todo.pop(0)
            port = free_ports.pop(0)
            cmd = [sys.executable, "-W", "ignore", os.path.join(HERE, a.runner)] + \
                shlex.split(a.common, posix=False) + args + \
                ["--work", os.path.join(a.runs, name), "--port", str(port)]
            log = open(os.path.join(a.runs, name + ".log"), "w")
            running[name] = (subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT), port, log)
            print("start", name, flush=True)
            time.sleep(2)
        for name in list(running):
            p, port, log = running[name]
            if p.poll() is not None:
                log.close()
                free_ports.append(port)
                del running[name]
                print("done ", name, p.returncode, flush=True)
        time.sleep(2)


if __name__ == "__main__":
    main()
