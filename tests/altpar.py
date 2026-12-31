#!/usr/bin/env python3
"""altpar.py - runs the altered copies of an altered-copy test in parallel, results in order.

Written new in rdc-usb-dos; test support. The altered-copy tests (ldrtest.py alter and the
*alter.py scripts) build and run one altered copy of a source after another, each in a folder of
its own. This module runs the copies over a bounded number of workers instead, and gives back
what each copy printed and its exit code in the original order, so that the output and the exit
code are the same as a serial run's (only the time differs).

    add_arguments(ap)       adds --jobs N to an argparse parser
    run_ordered(func, items, jobs, processes)
                            func(item) -> exit code (0 = ok), printing as the serial loop did;
                            what it prints is captured and written in the order of items
    run(cmd, ...), call(cmd, ...)
                            subprocess.run and subprocess.call for a copy's programs: a program
                            is not started once the test is stopping, and one running is
                            stopped with the test, with every program it started (Windows: a
                            job object of its own; elsewhere: a session of its own)

--jobs N: N workers; 1 (or --serial) runs the copies one after another in this process, as before;
DOSJ takes precedence over these options. Each suite sets its worker default, usually four.
With processes=True, the copies run in worker processes for Python code that would hold the
interpreter lock. With processes=False, they run in threads for copies that mostly wait for
a compiler or test program. With processes, func and items
must be picklable (func a function at the top level of a module the workers can import).

Ctrl+C: no new copy is started and no new program by run or call; the programs run or call started
are stopped, each with what it started, and the copies running are waited for, run_ordered returns None and the test exits 130.
A test that starts programs apart (tscalter.py, a job object or a session of its own) stops them
itself through on_interrupt. A copy's deadline also bounds a stuck program launch. A worker
that cannot otherwise return its verdict reports the deadline and exits.
A copy that raises an exception is reported in order. Suites that request a copy summary
report every copy, including exceptions, before failing. Standard library only.
"""
from concurrent.futures import ThreadPoolExecutor, ProcessPoolExecutor
from concurrent.futures import TimeoutError as FutureTimeout
import io
import math
import multiprocessing
import os
import random
import signal
import subprocess
import sys
import threading
import time
import traceback

sys.dont_write_bytecode = True

DEFAULT_JOBS = 4
# the places one build's suites share (scripts/later.py): "<count>;<folder>"
PLACES = "RDCU_COPY_PLACES"
PROGRAM_TIMEOUT = 600
COPY_TIMEOUT = 900


def scaled_timeout(seconds):
    """Apply the host timeout multiplier to a program or copy limit."""
    try:
        scale = float(os.environ.get("DOSJ_TIMEOUT_SCALE") or "1")
        scaled = seconds * scale
        if scale > 0 and 0 < scaled <= threading.TIMEOUT_MAX and math.isfinite(scale):
            return scaled
    except ValueError:
        pass
    sys.exit("DOSJ_TIMEOUT_SCALE must be a positive finite multiplier within the timer range")


def add_arguments(ap, *, default=DEFAULT_JOBS):
    ap.add_argument("--jobs", type=int, default=default, metavar="N",
                    help=f"altered copies run at once (DOSJ takes precedence; default: {default})")
    ap.add_argument("--serial", action="store_true", help="the same as --jobs 1")


def jobs_from(args):
    env = os.environ.get("DOSJ")
    if env:
        try:
            jobs = int(env)
        except ValueError:
            sys.exit("DOSJ must be a positive integer")
        if jobs < 1:
            sys.exit("DOSJ must be a positive integer")
        return jobs
    jobs = getattr(args, "jobs", None)
    if jobs is not None and jobs < 1:
        sys.exit("--jobs must be 1 or more")
    if getattr(args, "serial", False):
        return 1
    return DEFAULT_JOBS if jobs is None else jobs


def timing(suite, count, workers, start):
    if os.environ.get("DOSJ_TIMING") == "1":
        print(f"{suite}: {count} copies, {workers} workers, {time.monotonic() - start:.2f} seconds")


def copy_env(cwd, env=None):
    """Keep compiler scratch files beside this copy's object files."""
    folder = os.path.abspath(cwd)
    return dict(os.environ if env is None else env, TEMP=folder, TMP=folder, TMPDIR=folder)


def _lock_file(handle):
    if os.name == "nt":
        import msvcrt
        msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        import fcntl
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)


def take_place(places, stopping):
    """One of the build's places, held until the file returned is closed or its process ends;
    None once stopping() is true. places is (count, folder)."""
    count, folder = places
    while not stopping():
        for number in random.sample(range(count), count):
            handle = open(os.path.join(folder, "place-%d" % number), "a+b")
            try:
                handle.seek(0)
                _lock_file(handle)
                return handle
            except OSError:
                handle.close()
        time.sleep(0.03)
    return None


def _shared_places():
    text = os.environ.get(PLACES)
    if not text:
        return None
    count, folder = text.split(";", 1)
    return int(count), folder


def placed_env(env=None):
    """The environment of a program that runs under a place taken here: it takes none itself, or
    programs that each hold one could wait for each other's for ever."""
    env = dict(os.environ if env is None else env)
    env.pop(PLACES, None)
    return env


class shared_place(object):
    """One of the build's places for a program that is not part of a copy; without a build that
    shares places, or in a copy, which has its own, nothing."""

    def __init__(self):
        self.place = None

    def __enter__(self):
        places = _shared_places()
        if places and not getattr(_tls, "placed", False):
            self.place = take_place(places, _stop.is_set)

    def __exit__(self, *_):
        if self.place:
            self.place.close()


_stop = threading.Event()
_tls = threading.local()
# the programs run and call started that are running, and the copies running in threads; _live_lock
# also orders a start against a stop, so that no program runs on after _stop_programs
_live_lock = threading.Lock()
_live = {}
_active = [0]
_idle = threading.Condition(_live_lock)


class Stopped(Exception):
    """raised by run or call in a copy once the test is stopping"""


class _Proxy(object):
    """stands in for sys.stdout: a thread that is capturing writes to its own buffer"""

    def __init__(self, real):
        self.real = real

    def write(self, s):
        b = getattr(_tls, "buf", None)
        return (b if b is not None else self.real).write(s)

    def flush(self):
        b = getattr(_tls, "buf", None)
        if b is None:
            self.real.flush()

    def __getattr__(self, name):
        return getattr(self.real, name)


def _capture(func, item):
    """func(item) with what it prints returned, not written: (text, exit code, fatal), fatal being
    None or the code of a SystemExit the copy raised (a fatal stop of the whole test, as in a serial run)"""
    if not isinstance(sys.stdout, _Proxy):
        sys.stdout = _Proxy(sys.stdout)
    buf = io.StringIO()
    _tls.buf = buf
    fatal = None
    rc = 0
    try:
        rc = func(item)
    except SystemExit as e:
        fatal = (e.code,)
    except Exception:
        # as text, so that it crosses from a worker process; written and turned into exit 1 in order
        fatal = (1, traceback.format_exc())
    finally:
        _tls.buf = None
    return (buf.getvalue(), rc or 0, fatal)


def _copy_timeout(label, seconds):
    # A blocked OS launch or a stuck worker cannot always be interrupted.
    # Exit the worker process without waiting for its threads in that case.
    try:
        os.write(2, f"FAIL altered copy {label}: exceeded {seconds:g} s; stopping worker process\n"
                 .encode("ascii", "backslashreplace"))
    finally:
        os._exit(1)


def _one(packed):
    func, item, label, seconds = packed
    with _live_lock:
        if _stop.is_set():
            return None
        _active[0] += 1
    place = watchdog = None
    try:
        # the wait for a place is not part of the copy's time limit
        places = _shared_places()
        if places:
            place = take_place(places, _stop.is_set)
            if place is None:
                return None
            _tls.placed = True
        watchdog = threading.Timer(seconds, _copy_timeout, args=(label, seconds))
        watchdog.daemon = True
        watchdog.start()
        return _capture(func, item)
    finally:
        if watchdog:
            watchdog.cancel()
        if place:
            _tls.placed = False
            place.close()
        with _live_lock:
            _active[0] -= 1
            _idle.notify_all()


def win_job_api():
    import ctypes
    from ctypes import wintypes

    class THREADENTRY32(ctypes.Structure):
        _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD),
                    ("th32ThreadID", wintypes.DWORD), ("th32OwnerProcessID", wintypes.DWORD),
                    ("tpBasePri", wintypes.LONG), ("tpDeltaPri", wintypes.LONG),
                    ("dwFlags", wintypes.DWORD)]

    class BASIC_LIMITS(ctypes.Structure):
        _fields_ = [("PerProcessUserTimeLimit", ctypes.c_longlong),
                    ("PerJobUserTimeLimit", ctypes.c_longlong),
                    ("LimitFlags", wintypes.DWORD),
                    ("MinimumWorkingSetSize", ctypes.c_size_t),
                    ("MaximumWorkingSetSize", ctypes.c_size_t),
                    ("ActiveProcessLimit", wintypes.DWORD),
                    ("Affinity", ctypes.c_size_t),
                    ("PriorityClass", wintypes.DWORD),
                    ("SchedulingClass", wintypes.DWORD)]

    class EXTENDED_LIMITS(ctypes.Structure):
        _fields_ = [("BasicLimitInformation", BASIC_LIMITS),
                    ("IoInfo", ctypes.c_ulonglong * 6),
                    ("ProcessMemoryLimit", ctypes.c_size_t),
                    ("JobMemoryLimit", ctypes.c_size_t),
                    ("PeakProcessMemoryUsed", ctypes.c_size_t),
                    ("PeakJobMemoryUsed", ctypes.c_size_t)]

    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int,
                                          ctypes.c_void_p, wintypes.DWORD]
    k.EXTENDED_LIMITS = EXTENDED_LIMITS
    k.CreateJobObjectW.restype = wintypes.HANDLE
    k.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
    k.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
    k.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
    k.CloseHandle.argtypes = [wintypes.HANDLE]
    k.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    k.CreateToolhelp32Snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
    k.Thread32First.argtypes = [wintypes.HANDLE, ctypes.POINTER(THREADENTRY32)]
    k.Thread32Next.argtypes = [wintypes.HANDLE, ctypes.POINTER(THREADENTRY32)]
    k.OpenThread.restype = wintypes.HANDLE
    k.OpenThread.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    k.ResumeThread.restype = wintypes.DWORD
    k.ResumeThread.argtypes = [wintypes.HANDLE]
    k.THREADENTRY32 = THREADENTRY32
    return k


def kill_when_closed(k, job):
    import ctypes
    limits = k.EXTENDED_LIMITS()
    limits.BasicLimitInformation.LimitFlags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    return k.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits))


def ctypes_last_error():
    import ctypes
    return ctypes.get_last_error()


def resume_threads(k, pid):
    """the threads of the suspended process pid let run (subprocess closes the handle of
    its first thread, so they are found by a snapshot); the number resumed"""
    import ctypes
    snap = k.CreateToolhelp32Snapshot(0x00000004, 0)      # TH32CS_SNAPTHREAD
    if not snap or snap == ctypes.c_void_p(-1).value:
        return 0
    done = 0
    try:
        te = k.THREADENTRY32()
        te.dwSize = ctypes.sizeof(te)
        ok = k.Thread32First(snap, ctypes.byref(te))
        while ok:
            if te.th32OwnerProcessID == pid:
                h = k.OpenThread(0x0002, False, te.th32ThreadID)      # THREAD_SUSPEND_RESUME
                if h:
                    if k.ResumeThread(h) != 0xFFFFFFFF:
                        done += 1
                    k.CloseHandle(h)
            ok = k.Thread32Next(snap, ctypes.byref(te))
    finally:
        k.CloseHandle(snap)
    return done


def start_tree(cmd, **kw):
    """cmd started so that it can be stopped with every program it starts: on Windows started
    suspended, put in a job object of its own and then let run; elsewhere in a session of its
    own. (process, job); job is None but on Windows. Where the job cannot be made or the
    process not let run, the process is stopped and OSError raised, so that no program runs
    unstoppable"""
    if kw.get("cwd") is not None:
        kw["env"] = copy_env(kw["cwd"], kw.get("env"))
    if os.name != "nt":
        return subprocess.Popen(cmd, start_new_session=True, **kw), None
    # CREATE_NO_WINDOW needs explicit standard handles to inherit output.
    if all(kw.get(stream) is None for stream in ("stdin", "stdout", "stderr")):
        kw["stdin"] = subprocess.DEVNULL
    k = win_job_api()
    p = None
    job = None
    why = None
    try:
        p = subprocess.Popen(cmd, creationflags=0x00000004 | subprocess.CREATE_NO_WINDOW, **kw)
        job = k.CreateJobObjectW(None, None)
        if not job:
            why = "no job object (error %d)" % ctypes_last_error()
        elif not kill_when_closed(k, job):
            why = "could not set job close limit (error %d)" % ctypes_last_error()
        elif not k.AssignProcessToJobObject(job, int(p._handle)):
            why = "the program not put in its job object (error %d)" % ctypes_last_error()
        elif resume_threads(k, p.pid) == 0:
            why = "the program not let run (error %d)" % ctypes_last_error()
        if not why:
            return p, (k, job)
    except BaseException:
        # a Ctrl+C (or any other stop) while it was being started: nothing left behind
        if p is not None:
            _end_start(p, k, job)
        raise
    if not _end_start(p, k, job):
        why += "; and it did not end 30 s after it was stopped"
    raise OSError("%s: %s" % (cmd[0], why))


def _end_start(p, k, job):
    """a process start_tree could not hand back stopped (with its job, if it has one), waited
    for and its job closed; False if it had not ended 30 s after it was stopped"""
    ended = True
    try:
        if job:
            k.TerminateJobObject(job, 1)
        p.kill()
    except (OSError, ValueError):
        pass
    try:
        p.wait(timeout=30)
    except subprocess.TimeoutExpired:
        ended = False
    finally:
        if job:
            k.CloseHandle(job)
    return ended


def stop_tree(p, job):
    """a program start_tree started stopped, with every program it started"""
    try:
        if job:
            job[0].TerminateJobObject(job[1], 1)
        elif os.name != "nt":
            os.killpg(p.pid, 9)
    except (OSError, ValueError):
        pass
    try:
        p.kill()
    except (OSError, ValueError):
        pass


def run(cmd, **kw):
    """run_program with one of the build's places, if it shares places and no copy runs this"""
    with shared_place():
        return run_program(cmd, **kw)


def run_program(cmd, stdin=None, stdout=None, stderr=None, cwd=None, timeout=PROGRAM_TIMEOUT,
                check=False, **options):
    """subprocess.run with these arguments (no input): the program is started by
    start_tree, apart from the lock, since a new program's start can take seconds on Windows and
    the other copies' programs would wait for it; one that a stop did not find is stopped here as
    soon as it has started; at its time-out, an exception or a stop it is stopped with what it started, so
    that no program left behind holds its output open"""
    if timeout is not None:
        timeout = scaled_timeout(timeout)
    options["env"] = placed_env(options.get("env"))
    started = []
    try:
        with _live_lock:
            if _stop.is_set():
                raise Stopped()
        started.append(start_tree(cmd, stdin=stdin, stdout=stdout, stderr=stderr, cwd=cwd, **options))
        p, job = started[0]
        with _live_lock:
            if _stop.is_set():
                raise Stopped()
            _live[p] = job
        try:
            out, err = p.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            stop_tree(p, job)
            try:
                p.wait(timeout=15)
            except subprocess.TimeoutExpired:
                pass
            raise
    except subprocess.TimeoutExpired:
        raise
    except BaseException:
        # any stop from its start on (a Ctrl+C, an error): it is stopped with what it started
        if started:
            stop_tree(*started[0])
            started[0][0].wait(timeout=15)
        raise
    finally:
        if started:
            with _live_lock:
                p, job = started[0]
                _live.pop(p, None)
                if job:
                    job[0].CloseHandle(job[1])
    result = subprocess.CompletedProcess(cmd, p.returncode, out, err)
    if check:
        result.check_returncode()
    return result


def fresh_model_slots():
    """Provide one launch limit shared by the CT suite's Windows workers."""
    if os.name != "nt":
        return None
    try:
        count = int(os.environ.get("DOSJ_CT_LAUNCHES") or "2")
        if count > 0:
            return threading.BoundedSemaphore(count)
    except ValueError:
        pass
    sys.exit("DOSJ_CT_LAUNCHES must be a positive integer")


def run_fresh_model(exe, cwd, slots, *, timeout=PROGRAM_TIMEOUT):
    """Limit first runs of freshly linked CT executables on Windows."""
    if slots is None:
        return run([exe], cwd=cwd, timeout=timeout,
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    # Keep the compiler parallel while limiting runnable new images.
    # A file lets a failed launch leave its output in the copy folder.
    with slots, open(os.path.join(cwd, "model.log"), "w+b") as log:
        result = run([exe], cwd=cwd, timeout=timeout, stdout=log, stderr=subprocess.STDOUT)
        log.seek(0)
        result.stdout = log.read()
    return result


def call(cmd, **kw):
    """subprocess.call, through run"""
    return run(cmd, **kw).returncode


def _stop_programs(on_interrupt, wait):
    """_stop set, every program run and call started stopped, then on_interrupt; with wait, the
    copies running in threads waited for (each ends soon once its programs are stopped and no new
    one starts), the stop repeated each second for a program started just before it"""
    with _live_lock:
        _stop.set()
    while True:
        # under the lock, so that no job handle is closed while it is used
        with _live_lock:
            for p, job in list(_live.items()):
                stop_tree(p, job)
        if on_interrupt:
            on_interrupt()
        with _live_lock:
            if not wait or not _active[0]:
                return
            _idle.wait(1.0)
            if not _active[0]:
                return


def _ignore_sigint():
    # the parent decides at Ctrl+C; a worker that took the signal itself would leave a traceback
    try:
        signal.signal(signal.SIGINT, signal.SIG_IGN)
    except (ValueError, OSError):
        pass


def _emit(text):
    sys.stdout.write(text)
    sys.stdout.flush()


def run_ordered(func, items, jobs, processes=False, on_interrupt=None, *, suite=None,
                name=None, copy_timeout=COPY_TIMEOUT):
    """Return a verdict for every copy. Named suites report errors and keep running."""
    items = list(items)
    started = time.monotonic()
    workers = min(jobs, len(items))
    if processes and os.name == "nt":
        workers = min(workers, 61)
    rcs = _run_ordered(func, items, workers, processes, on_interrupt, name, suite,
                       scaled_timeout(copy_timeout))
    if rcs is not None and suite:
        if name:
            copies = sorted((label, rc) for label, rc in zip(map(name, items), rcs)
                            if label is not None)
            for label, rc in copies:
                print(f"{suite} copy {label}: {'FAILED' if rc else 'rejected'}")
        timing(suite, len(copies) if name else len(rcs), workers, started)
    return rcs


def _run_ordered(func, items, jobs, processes, on_interrupt, name, suite, copy_timeout):
    """returns each item's exit code in the order of the items (None when interrupted by Ctrl+C);
    what the items print is written in that order. A copy that raises SystemExit stops the test
    with that exit, after the output of the copies before it, and one that raises another exception
    with exit 1 and its traceback. on_interrupt, if given, is called when the run is stopped (Ctrl+C,
    or a copy that stops the test) to stop programs the copies started apart, which run and a Ctrl+C
    do not reach"""
    rcs = []
    with _live_lock:
        _stop.clear()
    if not isinstance(sys.stdout, _Proxy):
        sys.stdout = _Proxy(sys.stdout)

    def record(item, result):
        text, rc, fatal = result
        _emit(text)
        if fatal is not None:
            if name is None:
                _fatal(fatal)
            detail = fatal[1] if len(fatal) > 1 else fatal[0]
            _emit(f"FAIL altered copy {name(item) or 'original'}: {detail}\n")
            rc = 1
        rcs.append(rc)

    def pack(i, item):
        label = name(item) if name else None
        return func, item, f"{suite or 'worker'} {label or i}", copy_timeout

    packed = [pack(i, item) for i, item in enumerate(items, 1)]
    if jobs <= 1 or len(items) <= 1:
        try:
            for item, task in zip(items, packed):
                record(item, _one(task))
        except KeyboardInterrupt:
            _stop_programs(on_interrupt, False)
            _emit("interrupted\n")
            return None
        return rcs
    # Older ProcessPoolExecutors cannot stop running workers on Ctrl+C.
    if not processes or hasattr(ProcessPoolExecutor, "terminate_workers"):
        pool = (ProcessPoolExecutor(jobs, initializer=_ignore_sigint) if processes
                else ThreadPoolExecutor(jobs))
        futures = []
        try:
            futures = [pool.submit(_one, task) for task in packed]
            for item, future in zip(items, futures):
                while True:
                    try:
                        result = future.result(timeout=0.5)
                    except FutureTimeout:
                        continue
                    except Exception:
                        result = ("", 1, (1, traceback.format_exc()))
                    break
                record(item, result)
        except BaseException as error:
            _stop_programs(on_interrupt, not processes)
            if processes:
                pool.terminate_workers()
            else:
                for future in futures:
                    future.cancel()
                pool.shutdown()
            if isinstance(error, KeyboardInterrupt):
                _emit("interrupted\n")
                return None
            raise
        else:
            pool.shutdown()
        return rcs

    pool = multiprocessing.Pool(jobs, _ignore_sigint)
    done = False
    try:
        # imap hands the results back in the order of the items, whichever worker finishes first
        results = pool.imap(_one, packed, 1)
        for item, task in zip(items, packed):
            deadline = time.monotonic() + copy_timeout + 30
            # waited for in short steps: a wait on a lock without a time-out does not take a Ctrl+C
            # on Windows until it ends
            while True:
                try:
                    result = results.next(0.5)
                except multiprocessing.TimeoutError:
                    if time.monotonic() >= deadline:
                        raise SystemExit(f"FAIL altered copy {task[2]}: no result from worker")
                    continue
                break
            record(item, result)
        pool.close()
        pool.join()
        done = True
        return rcs
    except KeyboardInterrupt:
        _abandon(pool, processes, on_interrupt)
        done = True
        _emit("interrupted\n")
        return None
    finally:
        if not done:
            # any other exception on the way (a worker that could not be reached, a result not read)
            _abandon(pool, processes, on_interrupt)


def _abandon(pool, processes, on_interrupt):
    """the one way out of a run that does not end normally: no new copy and no new program, the
    programs stopped, the workers ended (processes) or waited for (threads)"""
    _stop_programs(on_interrupt, not processes)
    pool.terminate()


def _fatal(f):
    """a copy's SystemExit (f = (code,)) or exception (f = (1, traceback text)) ends the test"""
    if len(f) > 1:
        sys.stderr.write(f[1])
        sys.stderr.flush()
    raise SystemExit(f[0])
