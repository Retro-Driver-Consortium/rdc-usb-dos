#!/usr/bin/env python3
"""later.py - runs the steps of scripts/build.ps1 that nothing after them waits for.

Written new in rdc-usb-dos. build.ps1 starts this program once and writes one JSON object a line
to its standard input for each such step; the build goes on while the step runs here:

    {"id": 7, "argv": [...], "include": "...", "own": false, "weight": 0, "after": [6]}
    {"reuse": {"folder": "...", "trees": [...], "tools": [...]}}
    {"end": true}

A step runs once every step named in "after" has ended with exit code 0; if one of those failed it
is not run and is reported as failed too. Of the steps that can run, the one of the highest weight
starts first, then the one given first. What a step prints goes to <folder>/<id>.out; when it has
ended, <folder>/<id>.rc is written with its exit code and seconds. With "strict" a step that writes
to its error stream has failed, whatever its exit code.

The work at any one time is held to --jobs by <jobs> places, files in <folder>/places that are
locked while a place is in use (tests/altpar.py, take_place), so that a program that dies gives its
place back. A step takes one place while it runs, unless "own" says that it runs its altered copies
through altpar.py: then each of its copies takes one.

Each step runs in a job object (Windows) or session of its own. When the standard input ends without
{"end": true}, the build has died: every step is stopped with all it started.

After a "reuse" line a step that passed before is not run again where nothing it can read has
changed: its lines are given back, headed by one that says so. What it can read is taken as a whole,
so that nothing is missed: every file of this repository that git tracks or would add but docs/ and
the texts at its root, every such file of the other checkouts ("trees"), every file of the compiler
and the assembler ("tools"), Python, the system's version, the variables that steer the tools and
the step's own command line. What the build made for the step is made from the same files. A step
whose program, or a program that one names, speaks of docs is always run, and so is one with "fresh",
whose files a step after it reads. The build says so in its summary and leaves no mark of a finished
build (build.ok), without which no download can be made.
--self-test runs the program's own cases. Standard library only.
"""
import argparse
import ast
from concurrent.futures import ThreadPoolExecutor
import functools
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import traceback

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import altpar  # noqa: E402

FAILED_BEFORE = 125
WROTE_ERRORS = 124


REUSED = "reused: it passed before and nothing it can read has changed"
STEERING = re.compile(r"(RDCU_|DOSJ|PYTHON|WATCOM|NASM|W(CC|CL|PP|LINK|RC|ASM|DIS)|LIB|CL$|_CL_|LINK|FORCE)|INCLUDE|^PATH$", re.I)


def tree_files(tree, texts=True):
    """Every file git tracks or would add in the checkout."""
    tree = Path(tree)
    names = subprocess.run(["git", "-C", str(tree), "ls-files", "-z", "--cached", "--others",
                            "--exclude-standard"], stdout=subprocess.PIPE, check=True).stdout
    names = sorted(set(names.decode("utf-8").split("\0")) - {""})
    if not texts:
        names = [name for name in names if not name.startswith("docs/") and
                 ("/" in name or not name.endswith((".md", ".txt")))]
    return [tree / name for name in names]


def inputs_digest(repo, trees, tools):
    """One digest over all a step can read (above)."""
    files = tree_files(repo, texts=False)
    for tree in trees:
        files += tree_files(tree)
    for tool in tools:
        tool = Path(tool)
        files += sorted(p for p in tool.rglob("*") if p.is_file()) if tool.is_dir() else [tool]
    files.append(Path(sys.executable))

    def one(path):
        # a tracked file that was deleted is an input too: it is not there
        return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else "none"

    whole = hashlib.sha256()
    with ThreadPoolExecutor(8) as pool:
        for path, digest in zip(files, pool.map(one, files)):
            whole.update(("%s %s\n" % (digest, path)).encode("utf-8"))
    whole.update((sys.version + platform.platform()).encode("utf-8"))
    for name, value in sorted(os.environ.items()):
        if STEERING.match(name) or STEERING.search(name) and "INCLUDE" in name.upper():
            # the step times' file is written, not read
            if name != "RDCU_STEP_TIMES":
                whole.update(("%s=%s\n" % (name, value)).encode("utf-8"))
    return whole.hexdigest()


@functools.lru_cache(maxsize=None)
def repo_scripts(repo):
    scripts = {}
    for path in tree_files(repo, texts=False):
        if path.suffix in (".py", ".ps1"):
            scripts.setdefault(path.stem, []).append(path)
    return scripts


@functools.lru_cache(maxsize=None)
def script_names(path):
    """What a script names outside its comments and docstrings: (its imports and the scripts in
    its texts, whether a text of it speaks of docs)."""
    text = path.read_text(encoding="utf-8", errors="replace")
    imports = set()
    if path.suffix == ".py":
        tree = ast.parse(text)
        texts = []
        notes = set()
        for node in ast.walk(tree):
            if isinstance(node, ast.Expr) and isinstance(node.value, ast.Constant):
                notes.add(id(node.value))
            elif isinstance(node, ast.Import):
                imports.update(alias.name.split(".")[-1] for alias in node.names)
            elif isinstance(node, ast.ImportFrom):
                imports.add((node.module or "").split(".")[-1])
                imports.update(alias.name for alias in node.names)
        for node in ast.walk(tree):
            if isinstance(node, ast.Constant) and isinstance(node.value, str) and id(node) not in notes:
                texts.append(node.value)
    else:
        texts = [line for line in text.splitlines() if not line.lstrip().startswith("#")]
    text = "\n".join(texts)
    imports.update(re.findall(r"([\w-]+)\.(?:py|ps1)\b", text))
    return imports, bool(re.search(r"\bdocs\b|\.md\b|README", text))


def reads_docs(argv, repo):
    """Whether a script on the command line, or one it imports or names, speaks of docs: such a
    step may read what the digest leaves out."""
    scripts = repo_scripts(repo)
    todo = [Path(arg) for arg in argv if arg.endswith((".py", ".ps1")) and Path(arg).is_file()]
    seen = set()
    while todo:
        path = todo.pop().resolve()
        if path in seen:
            continue
        seen.add(path)
        names, docs = script_names(path)
        if docs:
            return True
        for name in names:
            todo += scripts.get(name, ())
    return False


class Steps(object):
    def __init__(self, folder, jobs):
        self.folder = Path(folder)
        self.jobs = jobs
        self.places = self.folder / "places"
        self.places.mkdir(parents=True, exist_ok=True)
        self.cond = threading.Condition()
        self.waiting = []
        self.running = {}
        self.codes = {}
        self.ended = False
        self.stopping = False
        self.kept = None
        self.digest = ""

    def reuse(self, given):
        self.kept = Path(given["folder"])
        self.kept.mkdir(parents=True, exist_ok=True)
        self.digest = inputs_digest(ROOT, given["trees"], given["tools"])

    def kept_file(self, step):
        """Where the passed step's lines are kept; None for a step that is always run."""
        if self.kept is None or step.get("fresh") or step.get("strict") or \
                reads_docs(step["argv"], ROOT):
            return None
        key = json.dumps([self.digest, step["argv"], step.get("include")])
        return self.kept / hashlib.sha256(key.encode("utf-8")).hexdigest()

    def next_step(self):
        """The step to run now, taken from the list; None when there will be no more."""
        with self.cond:
            while True:
                if self.stopping or (self.ended and not self.waiting):
                    return None
                ready = [s for s in self.waiting
                         if all(i in self.codes for i in s.get("after", ()))]
                if ready:
                    step = min(ready, key=lambda s: (-s.get("weight", 0), s["id"]))
                    self.waiting.remove(step)
                    return step
                self.cond.wait()

    def finish(self, step, code, seconds):
        if code >= 1 << 31:
            code -= 1 << 32     # a crash on Windows, C0000005h and the like, as the build reads it
        part = self.folder / ("%d.part" % step["id"])
        part.write_text("%d %.2f\n" % (code, seconds), encoding="ascii")
        os.replace(part, self.folder / ("%d.rc" % step["id"]))
        with self.cond:
            self.codes[step["id"]] = code
            self.cond.notify_all()

    def run(self, step):
        """The step run and its verdict written, whatever goes wrong here: the build waits for it."""
        try:
            self.run_step(step)
        except Exception:
            with open(self.folder / ("%d.out" % step["id"]), "a", encoding="utf-8") as out:
                out.write("later.py: " + traceback.format_exc())
            self.finish(step, FAILED_BEFORE, 0)

    def run_step(self, step):
        number = step["id"]
        started = time.monotonic()
        out = self.folder / ("%d.out" % number)
        if any(self.codes[i] for i in step.get("after", ())):
            out.write_text("not run: a step it needs failed\n", encoding="ascii")
            return self.finish(step, FAILED_BEFORE, 0)
        kept = self.kept_file(step)
        if kept and kept.is_file():
            out.write_bytes((REUSED + "\n").encode("ascii") + kept.read_bytes())
            return self.finish(step, 0, 0)
        temp = self.folder / ("%d.tmp" % number)
        temp.mkdir()
        env = dict(os.environ, TEMP=str(temp), TMP=str(temp), TMPDIR=str(temp))
        env.pop(altpar.PLACES, None)
        if step.get("own"):
            env[altpar.PLACES] = "%d;%s" % (self.jobs, self.places)
        if "include" in step:
            env["INCLUDE"] = step["include"]
        place = None
        code = FAILED_BEFORE
        errors = open(temp / "errors", "w+b") if step.get("strict") else None
        with open(out, "wb") as log:
            try:
                if not step.get("own"):
                    place = altpar.take_place((self.jobs, str(self.places)),
                                              lambda: self.stopping)
                started = time.monotonic()
                if self.stopping:
                    return
                # not under the lock: a new program's start can take seconds on Windows
                process, job = altpar.start_tree(step["argv"], stdin=subprocess.DEVNULL,
                                                 stdout=log, stderr=errors or subprocess.STDOUT, env=env)
                with self.cond:
                    self.running[number] = process, job
                    if self.stopping:
                        altpar.stop_tree(process, job)
                try:
                    code = process.wait()
                finally:
                    with self.cond:
                        del self.running[number]
                        if job:
                            job[0].CloseHandle(job[1])
            except OSError as error:
                log.write(("%s could not be started: %s\n" % (step["argv"][0], error)).encode("utf-8"))
            finally:
                if place is not None:
                    place.close()
                if errors:
                    errors.seek(0)
                    text = errors.read()
                    errors.close()
                    if text:
                        code = WROTE_ERRORS
                        log.seek(0, os.SEEK_END)
                        log.write(text)
        shutil.rmtree(temp, ignore_errors=True)
        if kept and code == 0:
            part = kept.with_suffix(".%d" % os.getpid())
            shutil.copyfile(out, part)
            os.replace(part, kept)
        self.finish(step, code, time.monotonic() - started)

    def worker(self):
        while True:
            step = self.next_step()
            if step is None:
                return
            self.run(step)

    def stop(self):
        with self.cond:
            self.stopping = True
            for process, job in self.running.values():
                altpar.stop_tree(process, job)
            self.cond.notify_all()

    def serve(self, lines):
        workers = [threading.Thread(target=self.worker) for _ in range(self.jobs)]
        for worker in workers:
            worker.start()
        try:
            for line in lines:
                step = json.loads(line)
                if "reuse" in step:
                    try:
                        self.reuse(step["reuse"])
                    except (OSError, subprocess.CalledProcessError) as error:
                        # nothing is known to be unchanged: every step is run
                        print("later.py: no step is reused: %s" % error, file=sys.stderr, flush=True)
                        self.kept = None
                    continue
                with self.cond:
                    if step.get("end"):
                        self.ended = True
                    else:
                        self.waiting.append(step)
                    self.cond.notify_all()
                if self.ended:
                    break
        finally:
            if not self.ended:
                self.stop()
            for worker in workers:
                worker.join()
        return 0 if self.ended else 1


def self_test():
    """Order, weight, places, failure of a step another needs, and the stop when the build dies."""
    me = [sys.executable, "-I", "-B", str(Path(__file__).resolve())]

    def steps(folder, jobs, items, end=True):
        process = subprocess.Popen(me + ["--folder", str(folder), "--jobs", str(jobs)],
                                   stdin=subprocess.PIPE)
        for item in items:
            process.stdin.write((json.dumps(item) + "\n").encode("utf-8"))
        process.stdin.flush()
        if end:
            process.stdin.write(b'{"end": true}\n')
            process.stdin.close()
            process.wait(timeout=120)
        return process

    def code(folder, number):
        return int((folder / ("%d.rc" % number)).read_text(encoding="ascii").split()[0])

    def py(text):
        return [sys.executable, "-I", "-B", "-c", text]

    count = 0
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)

        def expect(name, value):
            nonlocal count
            if not value:
                sys.exit("later.py self-test: %s" % name)
            count += 1

        folder = work / "a"
        note = "open(%r,'a').write('%%s ')" % str(work / "order")
        done = steps(folder, 1, [
            {"id": 1, "argv": py("import time;time.sleep(2);" + note % 1), "weight": 9},
            {"id": 2, "argv": py(note % 2)}, {"id": 3, "argv": py(note % 3), "weight": 5},
            {"id": 4, "argv": py("import sys;print('out');sys.stderr.write('err');sys.exit(7)")},
            {"id": 5, "argv": py(note % 5), "after": [4]}, {"id": 6, "argv": py(note % 6), "after": [2]},
            {"id": 7, "argv": py("import os,sys;sys.exit(os.environ['INCLUDE']!='x y')"), "include": "x y"},
            {"id": 8, "argv": ["no-such-program-here"]},
            {"id": 9, "argv": py("import sys;print('out');sys.stderr.write('err')"), "strict": True},
            {"id": 10, "argv": py("import sys;print('out');sys.exit(3)"), "strict": True},
            {"id": 11, "argv": py("import os;os._exit(-1073741819)")}])
        expect("it ended", done.returncode == 0)
        order = (work / "order").read_text().split()
        expect("the highest weight ran first: %s" % order, order == ["1", "3", "2", "6"])
        expect("the exit code came back", code(folder, 4) == 7)
        text = (folder / "4.out").read_text()
        expect("both streams were kept", "out" in text and "err" in text)
        expect("a step whose need failed was not run and failed", code(folder, 5) == FAILED_BEFORE)
        expect("the include path was given", code(folder, 7) == 0)
        expect("a program that is not there failed", code(folder, 8) != 0)
        expect("a strict step that wrote an error failed", code(folder, 9) == WROTE_ERRORS)
        expect("its error line was kept", "err" in (folder / "9.out").read_text())
        expect("a strict step's exit code came back", code(folder, 10) == 3)
        expect("a crash's code fits the build's integer",
               os.name != "nt" or code(folder, 11) == -1073741819)

        tree = work / "tree"
        tree.mkdir()
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        (tree / "in.c").write_text("1")
        tool = work / "tool"
        tool.write_text("1")

        def again(name, **more):
            again.n = getattr(again, "n", 0) + 1
            folder = work / ("r%d" % again.n)
            steps(folder, 1, [{"reuse": {"folder": str(work / "kept"), "trees": [str(tree)],
                                         "tools": [str(tool)]}},
                              dict({"id": 1, "argv": py("print('ran')")}, **more)])
            text = (folder / "1.out").read_text()
            expect(name + " (its line)", more.get("argv") or "ran" in text)
            return REUSED in text

        expect("a first run is a run", not again("first"))
        expect("an unchanged step is reused", again("second"))
        expect("another command line is run", not again("argument", argv=py("print('ran');1")))
        expect("another include path is run", not again("include", include="z"))
        expect("a fresh step is run", not again("fresh", fresh=True))
        (tree / "in.c").write_text("2")
        expect("a changed file is run", not again("changed"))
        (tree / "new.h").write_text("2")
        expect("a new file is run", not again("new"))
        tool.write_text("2")
        expect("a changed tool is run", not again("tool"))
        expect("a failed step is not kept", not again("failed", argv=py("import sys;sys.exit(1)")) and
               not again("failed", argv=py("import sys;sys.exit(1)")))
        for name in (work / "kept").iterdir():
            name.unlink()
        (work / "kept").rmdir()
        folder = work / "x"
        (work / "kept").write_text("not a folder")
        steps(folder, 1, [{"reuse": {"folder": str(work / "kept" / "k"), "trees": [], "tools": []}},
                          {"id": 1, "argv": py("print('ran')")}])
        expect("no folder to keep in: the step is run", code(folder, 1) == 0)
        (folder / "2.tmp").mkdir()
        steps(folder, 1, [{"id": 2, "argv": py("print('ran')")}, {"id": 3, "argv": py("print('ran')")}])
        expect("a fault of this program fails its step", code(folder, 2) == FAILED_BEFORE)
        expect("and the next is run", code(folder, 3) == 0)
        expect("a script that names one which reads docs", reads_docs(
            [str(ROOT / "tests/win386/relgate.py")], ROOT))

        folder = work / "b"
        mark = ("import os,time,sys;d=%r;n=os.path.join(d,str(os.getpid()));open(n,'w').close();"
                "time.sleep(.4);m=len(os.listdir(d));os.remove(n);sys.exit(m>2)" % str(work / "live"))
        (work / "live").mkdir()
        steps(folder, 2, [{"id": n, "argv": py(mark)} for n in range(1, 7)])
        expect("no more ran at once than there are places",
               not any(code(folder, n) for n in range(1, 7)))

        folder = work / "c"
        late = work / "late"
        process = steps(folder, 1, [{"id": 1, "argv": py(
            "import subprocess,sys;print('up',flush=True);subprocess.call([sys.executable,'-I','-c',"
            "\"import time;time.sleep(6);open(%r,'w')\"])" % str(late))}], end=False)
        for _ in range(200):
            if (folder / "1.out").is_file() and (folder / "1.out").stat().st_size:
                break
            time.sleep(0.1)
        process.stdin.close()
        expect("a build that died ends it", process.wait(timeout=60) == 1)
        time.sleep(7)
        expect("what a step had started was stopped", not late.exists())
    print("later.py: %d cases as expected" % count)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--folder")
    parser.add_argument("--jobs", type=int, default=altpar.DEFAULT_JOBS)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not args.folder or args.jobs < 1:
        parser.error("--folder and a --jobs of 1 or more are required")
    return Steps(args.folder, args.jobs).serve(
        raw.decode("utf-8-sig") for raw in iter(sys.stdin.buffer.readline, b""))


if __name__ == "__main__":
    sys.exit(main())
