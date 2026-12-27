#!/usr/bin/env python3
"""tscalter.py - altered copies of src/dos/rdcuplat.c that tests/dos-host/tscmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0002, section 4.43; roadmap task 12.5).
Each alteration undoes one rule of the counter path's calibration, clock or wait; the copy
is written into a folder of its own, tscmodel.c is built with that folder first on the
include path and run, and it must fail. Each alteration's text must occur exactly once in
rdcuplat.c.

    python tscalter.py --src rdcuplat.c --work DIR -- <the compile command>

In the compile command, {inc} stands for the altered copy's folder and {exe} for the
program to build.

Each altered copy's build and run reads nothing (its input is the null device) and
writes into a file of its own in the copy's folder (build.txt, run.txt), so no pipe is
left to fill or to be held open by a program the build started. The model is run with
TSCMODEL_FIRST_FAIL set, so that it ends at its first failure. A line for each copy,
with its seconds, is printed as it ends and added to tscalter.log in DIR at once, which
a build that prints a step's output only at its end does not show. A build or a run
that has not ended by the scaled --timeout limit (600 seconds by default) is stopped, with every
program it started, and counted as not failed as it must: the step fails, it does not
hang.
"""
import argparse
import os
import subprocess
import sys
import threading
import time
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402


ctypes_last_error = altpar.ctypes_last_error


def start_in_job(cmd, f, env, log, cwd=None):
    """cmd started by altpar.start_tree (Windows: suspended, put in a job object of its own and
    then let run, so that every program it starts is in the job and is stopped with it; taskkill
    /T needs to list processes, which an account may be denied; elsewhere: a session of its own);
    the process and the job. Where the job cannot be made or the process not let run, the process
    is stopped and the step ends at once with that said, so that no program runs unstoppable"""
    try:
        return altpar.start_tree(cmd, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT,
                                 env=env, cwd=cwd)
    except OSError as e:
        sys.exit("tscalter: %s (%s)" % (e, log))


LIVE = []
LIVE_LOCK = threading.Lock()
STOPPING = []


def stop_live():
    """at Ctrl+C: what the copies started apart (a session or a job of its own) stopped"""
    # under the lock, so that no job handle is closed while it is used
    with LIVE_LOCK:
        STOPPING.append(1)
        for p, job in LIVE:
            stop_one(p, job)


def stop_one(p, job):
    """one program started apart stopped with every program it started"""
    try:
        if job:
            job[0].TerminateJobObject(job[1], 1)
        elif os.name != "nt":
            os.killpg(p.pid, 9)
        p.kill()
    except (OSError, ValueError):
        pass


def run_logged(cmd, log, timeout, env=None, cwd=None):
    """cmd run with its input from the null device and its output into the file log;
    the exit code, or None once it was stopped for running past timeout seconds"""
    nt = os.name == "nt"
    started = []
    f = open(log, "wb")
    # one try from the start to the end: a stop at any point finds what was started
    try:
        # started and registered under one lock, so that a Ctrl+C stops every program started
        with LIVE_LOCK:
            if STOPPING:
                raise altpar.Stopped()
            started.append(start_in_job(cmd, f, env, log, cwd))
            p, job = started[0]
            LIVE.append((p, job))
        try:
            return p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            # the compile driver's own compiler and linker are stopped with it
            unstopped = None
            if nt:
                if not job[0].TerminateJobObject(job[1], 1):
                    # the job not ended: what taskkill can still reach, in a bounded time
                    unstopped = "its job object not ended (error %d)" % ctypes_last_error()
                    try:
                        r = subprocess.run(["taskkill", "/F", "/T", "/PID", str(p.pid)], stdin=subprocess.DEVNULL,
                                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=30)
                        if r.returncode == 0:
                            unstopped = None
                    except (OSError, subprocess.SubprocessError):
                        pass
            else:
                os.killpg(p.pid, 9)
            try:
                p.kill()
            except OSError:
                pass
            try:
                p.wait(timeout=30)
            except subprocess.TimeoutExpired:
                unstopped = unstopped or "it did not end 30 s after it was stopped"
            if unstopped:
                sys.exit("tscalter: %s ran past %g s and could not be stopped with what it started: %s (%s)"
                         % (cmd[0], timeout, unstopped, log))
            return None
    except BaseException:
        # a Ctrl+C (the serial run takes it here) or any other stop from its start on: it is
        # stopped, with what it started, while its job is still open (again after a time-out: a
        # second stop does no harm)
        if started:
            stop_one(*started[0])
            try:
                started[0][0].wait(timeout=30)
            except subprocess.TimeoutExpired:
                pass
        raise
    finally:
        if started:
            with LIVE_LOCK:
                p, job = started[0]
                LIVE[:] = [x for x in LIVE if x[0] is not p]
                if job:
                    job[0].CloseHandle(job[1])
        f.close()


def read_log(log):
    with open(log, "rb") as f:
        return f.read().decode("ascii", "replace")

ALTERATIONS = [
    ("the wait by WINUSB's whole counts a microsecond",
     "    want = rdcu_muldiv(us, tsc_per_ms, 1000);",
     "    want = us * tsc_per_us;"),
    ("the wait 0.2 per cent short of its rate",
     "    want = rdcu_muldiv(us, tsc_per_ms, 1000);",
     "    want = rdcu_muldiv(us, tsc_per_ms - tsc_per_ms / 500, 1000);"),
    ("the clock saturating at 2^32 ms",
     "    d.w[1] %= tsc_per_ms;",
     "    ;"),
    ("the clock's high half dropped",
     "    d.w[1] %= tsc_per_ms;",
     "    d.w[1] = 0;"),
    ("the reload not caught (WINUSB's 16-bit difference)",
     "            if (cv > pv) step = pv;",
     "            ;"),
    ("the reload counted as none",
     "            if (cv > pv) step = pv;",
     "            if (cv > pv) step = 0;"),
    ("the reload counted as twice the count down to it",
     "            if (cv > pv) step = pv;",
     "            if (cv > pv) step = 2 * pv;"),
    ("the counter read after channel 0's first read (WINUSB's order)",
     "        t0 = rdtsc_lo();\r\n        prev = pit0();",
     "        prev = pit0();\r\n        t0 = rdtsc_lo();"),
    ("the counter read after the count's second byte (WINUSB's order)",
     "    t0 = rdtsc_lo();\r\n    outb(0x42, (u8)(11932 >> 8));",
     "    outb(0x42, (u8)(11932 >> 8));\r\n    t0 = rdtsc_lo();"),
    ("mode 3 counted as mode 2",
     ") == 3;     /* square wave",
     ") == 4;     /* square wave"),
    ("the longer reading kept",
     "    tsc_per_ms = lo / 10;",
     "    tsc_per_ms = hi / 10;"),
    ("two readings never taken as agreeing",
     "        cal_agreed = hi - lo <= hi / 16;",
     "        cal_agreed = 0;"),
    ("any two readings taken as agreeing",
     "        cal_agreed = hi - lo <= hi / 16;",
     "        cal_agreed = 1;"),
    ("the one-shot's count 12 clocks short",
     "    outb(0x42, (u8)(11932 & 0xFF));",
     "    outb(0x42, (u8)(11920 & 0xFF));"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--timeout", type=float, default=altpar.PROGRAM_TIMEOUT,
                    help=f"seconds each build and run may take before scaling ({altpar.PROGRAM_TIMEOUT})")
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    timeout = altpar.scaled_timeout(a.timeout)
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("tscalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    os.makedirs(a.work, exist_ok=True)
    progress = open(os.path.join(a.work, "tscalter.log"), "w")

    lock = threading.Lock()

    def say(line):
        print(line, flush=True)
        with lock:
            progress.write(line + "\n")
            progress.flush()

    env = dict(os.environ, TSCMODEL_FIRST_FAIL="1")
    began = time.time()
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            say("tscalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        t0 = time.time()
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "rdcuplat.c"), "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "tscmodel.exe" if os.name == "nt" else "tscmodel")
        if os.path.exists(exe):
            os.remove(exe)
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        blog, rlog = os.path.join(d, "build.txt"), os.path.join(d, "run.txt")
        rc = run_logged(c, blog, timeout, None, d)
        secs = time.time() - t0
        if rc is None:
            say("tscalter: %d (%s): the build had not ended in %g s and was stopped, %.1f s (%s)" % (n, what, timeout, secs, blog))
            return 1
        if rc != 0:
            say("tscalter: %d (%s): the build failed, %.1f s:\n%s" % (n, what, secs, read_log(blog)))
            return 1
        rc = run_logged([exe], rlog, timeout, env)
        secs = time.time() - t0
        if rc is None:
            say("tscalter: %d (%s): tscmodel had not ended in %g s and was stopped, %.1f s (%s)" % (n, what, timeout, secs, rlog))
            return 1
        fails = [ln for ln in read_log(rlog).splitlines() if ln.startswith("tscmodel: FAIL")]
        if rc == 0:
            say("tscalter: %d (%s): tscmodel passed the altered copy, %.1f s" % (n, what, secs))
            return 1
        else:
            say("tscalter: %d (%s): failed as it must, %.1f s, %s" % (n, what, secs, fails[0] if fails else "exit %d" % rc))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a), on_interrupt=stop_live,
                             copy_timeout=2 * a.timeout + 120)
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    say("tscalter: %d altered copies, %d not failed as they must, %.1f s" % (len(ALTERATIONS), bad, time.time() - began))
    progress.close()
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
