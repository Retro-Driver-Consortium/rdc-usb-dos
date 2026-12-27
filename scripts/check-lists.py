"""check-lists.py - the roadmap's ticked list and the status lint.

Checks on the shared lists:

1. The ticked list. docs/roadmap.md marks a finished task "- [x] N.M". Every
   sentence in docs/roadmap.md and AGENTS.md of the form "Tasks a, b and c are
   ticked" (a list of two or more, or "No task is ticked yet") must name
   exactly those tasks, in numeric order, joined "a, b and c". A sentence
   whose "are ticked" is followed by more words ("... are ticked on recorded
   emulator readings") speaks of a part of them and is left alone. --check
   reports a stale sentence with what it should read and exits 1; --fix
   rewrites it in place and keeps the CRLF line ends. No "begun" list is
   written (it cannot be derived), but a sentence "Tasks ... are begun" or
   "Begun tasks include ..." that names a ticked task is reported by --check.
2. The task numbers. Every task line of docs/roadmap.md, "- [ ] N.M" or "- [x] N.M",
   carries its number once; the numbers of each phase run on without a gap (every
   phase from N.1); a reading owed is its own line "- [ ] N.M-R",
   with further readings numbered N.M-R2, N.M-R3 and so on. Each needs
   its task N.M and stands once. Numbered readings use canonical decimal
   suffixes and require the preceding reading. --check reports numbering
   faults and exits 1.
3. The status lint (--lint). A line that calls a question open ("Adopted for
   the work, open to the maintainers", "Stays the maintainers'", "proposed,
   not decided") is reported when it is in the same line as, or in the entry
   of, an Open question that the roadmap marks decided (a line of its entry
   holds "Decided" or "Answered"); and a "(proposed; roadmap question N)" in
   any Markdown file is reported when question N is so marked. Text inside
   double quotes is skipped. Warnings only, exit 0, unless --strict, which
   exits 1 when there is one.

4. Retired fragments. --check refuses a fragments entry at the root.

  python3 -I -B scripts/check-lists.py [--check | --fix | --lint [--strict]
      | --self-test] [--root DIR]

--self-test runs the cases only. Every other run first runs them, and if one
gives the wrong answer nothing is checked and the exit is 1.
"""

import contextlib
import io
import os
import re
import subprocess
import sys
from unittest.mock import patch

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROADMAP = "docs/roadmap.md"
SUMMARY_FILES = (ROADMAP, "AGENTS.md")

NUM = r"\d+(?:\.\d+)+"
LIST = r"%s(?:, %s)*(?: and %s)?" % (NUM, NUM, NUM)
# "are ticked" must end the sentence: a list qualified ("... are ticked on recorded
# readings", on the same line or the next) speaks of a part of the ticked tasks.
ITEM = r"(?:%s to %s|%s)" % (NUM, NUM, NUM)
ITEMS = r"%s(?:, %s)*(?: and %s)?" % (ITEM, ITEM, ITEM)
TICKED_RE = re.compile((r"(?<![A-Za-z])(Tasks|tasks) (%s) are ticked(?=[.;:!?)]|\s*\Z)|"
                        r"(?<![A-Za-z])No task is ticked yet" % ITEMS).replace(" ", r"\s+"))
BEGUN_RE = re.compile(r"(?<![A-Za-z])(?:[Tt]asks (%s) are begun|Begun tasks include (%s))"
                      % (ITEMS, ITEMS))
DONE_RE = re.compile(r"^- \[[xX]\] (%s)(?![\d.]|-[FR])" % NUM, re.M)
TASK_RE = re.compile(r"^- \[[ xX]\] (%s)(-[FR]\S*)?(?![\d.])" % NUM, re.M)
PHRASES = ("Adopted for the work, open to the maintainers", "Stays the maintainers'",
           "proposed, not decided")
REFERENCE_RE = re.compile(r"\(proposed; roadmap question (\d+)\)")
ENTRY_RE = re.compile(r"^(\d+)\. ")
MARK_RE = re.compile(r"Decided|Answered")


def key(task):
    return tuple(int(p) for p in task.split("."))


def ticked_tasks(text):
    """The tasks the roadmap ticks, as strings in numeric order, once each."""
    return sorted(set(DONE_RE.findall(text)), key=key)


def number_faults(text):
    """[(line, what)] for a task number that stands twice, a gap in a phase's
    numbers or an invalid or missing fixture or reading task number."""
    out = []
    seen = {}
    owed = {}
    for m in TASK_RE.finditer(text):
        line = text.count("\n", 0, m.start()) + 1
        n = m.group(1)
        where = owed if m.group(2) else seen
        label = n + (m.group(2) or "")
        if label in where:
            out.append((line, "task %s stands twice (first at line %d)" % (label, where[label])))
        else:
            where[label] = line
    for label, line in owed.items():
        n, suffix = label.split("-", 1)
        if n not in seen:
            out.append((line, "task %s has no task %s" % (label, n)))
        elif suffix.startswith("F"):
            if suffix != "F":
                out.append((line, "task %s has a noncanonical fixture suffix" % label))
        elif suffix != "R":
            suffix = suffix[1:]
            if not re.fullmatch(r"[2-9]|[1-9][0-9]+", suffix):
                out.append((line, "task %s has a noncanonical reading suffix" % label))
            else:
                prev = n + "-R" + ("" if suffix == "2" else str(int(suffix) - 1))
                if prev not in owed:
                    out.append((line, "task %s has no preceding reading %s" % (label, prev)))
    phases = {}
    for n in seen:
        phases.setdefault(key(n)[0], []).append(key(n)[1])
    for ph, nums in sorted(phases.items()):
        want = 1
        for k in sorted(nums):
            while want < k:
                out.append((0, "task %d.%d is missing" % (ph, want)))
                want += 1
            want = k + 1
    return sorted(out)


def join(tasks):
    return tasks[0] if len(tasks) < 2 else ", ".join(tasks[:-1]) + " and " + tasks[-1]


def rewrite(text, tasks):
    """(new text, faults): every ticked-list sentence made to name tasks; each
    fault is (line, found, wanted)."""
    faults = []
    wanted = join(tasks)

    def sub(m):
        line = text.count("\n", 0, m.start()) + 1
        if m.group(2) == wanted:
            return m.group(0)
        said = "%s %s are ticked" % (m.group(1) or "Tasks", wanted)
        faults.append((line, m.group(0), said))
        return said

    return TICKED_RE.sub(sub, text), faults


def names(task, listing):
    for part in re.split(r", | and ", listing):
        if " to " in part:
            lo, hi = part.split(" to ")
            if key(lo) <= key(task) <= key(hi):
                return True
        elif part == task:
            return True
    return False


def begun_faults(text, tasks):
    """[(line, ticked tasks named)] for each begun list naming ticked tasks."""
    out = []
    for m in BEGUN_RE.finditer(text):
        gone = [t for t in tasks if names(t, m.group(1) or m.group(2))]
        if gone:
            out.append((text.count("\n", 0, m.start()) + 1, gone))
    return out


def unquoted(text):
    """text with every span inside double quotes, line ends included, blanked;
    the line ends and the columns are kept. A quote after a backslash is no
    delimiter, inside a span or outside one."""
    return re.sub(r'\\.|"(?:[^"\\]|\\.)*"',
                  lambda m: re.sub(r"[^\r\n]", " ", m.group(0)) if m.group(0)[0] == '"'
                  else m.group(0), text)


def entries(text):
    """{n: [(line number, line)]} for each numbered entry of the Open questions."""
    found = {}
    cur = None
    inside = False
    for i, line in enumerate(text.split("\n"), 1):
        line = line.rstrip("\r")
        if line.startswith("## "):
            inside = line == "## Open questions"
            cur = None
        elif inside:
            m = ENTRY_RE.match(line)
            if m:
                cur = found.setdefault(int(m.group(1)), [])
            if cur is not None:
                cur.append((i, line))
    return found


def lint(roadmap, others):
    """Findings as sorted (file, line, what), from the roadmap's text and the
    other documents' {file: text}."""
    out = set()
    roadmap = unquoted(roadmap)
    found = entries(roadmap)
    decided = {n for n, lines in found.items() if any(MARK_RE.search(l) for _, l in lines)}
    inentry = {i: n for n, lines in found.items() for i, _ in lines}
    for i, line in enumerate(roadmap.split("\n"), 1):
        line = line.rstrip("\r")
        n = inentry.get(i)
        for p in PHRASES:
            if p in line and n in decided:
                out.add((ROADMAP, i, "%s, in the entry of question %d, which is marked decided"
                         % (p, n)))
            elif p in line and MARK_RE.search(line):
                out.add((ROADMAP, i, "%s, in a line marked decided" % p))
    docs = {rel: unquoted(text) for rel, text in others.items()}
    docs[ROADMAP] = roadmap
    for rel in docs:
        for i, line in enumerate(docs[rel].split("\n"), 1):
            for m in REFERENCE_RE.finditer(line.rstrip("\r")):
                if int(m.group(1)) in decided:
                    out.add((rel, i, "%s, but question %s is marked decided"
                             % (m.group(0), m.group(1))))
    return sorted(out)


def fragment_fault(root):
    if os.path.lexists(os.path.join(root, "fragments")):
        return "fragments are retired, design record 0041: write the addition into the shared file"
    return None


def self_test():
    road = ("# R\r\n\r\n- [x] 0.1 a\r\n- [ ] 0.2 b\r\n- [x] 0.10 c\r\n- [x] 0.9 d\r\n"
            "- [X] 2.1 e\r\nText - [x] 5.5 no\r\n  - [x] 6.6 no\r\n")
    tasks = ticked_tasks(road)
    checks = [
        ("ticked tasks in numeric order, once", tasks == ["0.1", "0.9", "0.10", "2.1"]),
        ("a task ticked mid-line or indented is not counted",
         "5.5" not in tasks and "6.6" not in tasks),
        ("the list joined", join(tasks) == "0.1, 0.9, 0.10 and 2.1"),
        ("two joined with and", join(["1.1", "2.2"]) == "1.1 and 2.2"),
    ]
    good = "A. Tasks 0.1, 0.9, 0.10 and 2.1 are ticked. B\r\n"
    checks.append(("a right sentence is left", rewrite(good, tasks) == (good, [])))
    for what, text, found, want in (
            ("a task missing", "Tasks 0.1, 0.9 and 0.10 are ticked.",
             "Tasks 0.1, 0.9 and 0.10 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("a task too many", "Tasks 0.1, 0.2, 0.9, 0.10 and 2.1 are ticked.",
             "Tasks 0.1, 0.2, 0.9, 0.10 and 2.1 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("a wrong order", "Tasks 0.1, 0.10, 0.9 and 2.1 are ticked.",
             "Tasks 0.1, 0.10, 0.9 and 2.1 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("a comma where and belongs", "Tasks 0.1, 0.9, 0.10, 2.1 are ticked.",
             "Tasks 0.1, 0.9, 0.10, 2.1 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("a lower-case sentence", "x; tasks 0.1 and 0.9 are ticked.",
             "tasks 0.1 and 0.9 are ticked", "x; tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("a sentence before a semicolon", "Tasks 0.1 and 2.1 are ticked; more.",
             "Tasks 0.1 and 2.1 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked; more."),
            ("a range in the list", "Tasks 0.1 to 0.9, 0.10 and 2.1 are ticked.",
             "Tasks 0.1 to 0.9, 0.10 and 2.1 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("a wrapped list", "Tasks 0.1 and\r\n2.1 are ticked.",
             "Tasks 0.1 and\r\n2.1 are ticked", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked."),
            ("no task is ticked yet", "No task is ticked yet; a task begun.",
             "No task is ticked yet", "Tasks 0.1, 0.9, 0.10 and 2.1 are ticked; a task begun.")):
        new, faults = rewrite(text, tasks)
        checks.append((what + " is caught, with the sentence found and the one wanted, and fixed as written",
                       new == want and len(faults) == 1 and faults[0][:2] == (1, found)
                       and faults[0][2] in want
                       and rewrite(new, tasks)[1] == []))
    nt = "- [x] 0.1 a\n- [ ] 0.2 b\n- [ ] 0.2-R r\n- [ ] 1.1 c\n- [x] 1.2 d\n"
    checks.append(("clean numbers pass", number_faults(nt) == []))
    checks.append(("a number twice fails", number_faults(nt + "- [ ] 1.2 e\n")[0][1].startswith("task 1.2 stands twice")))
    checks.append(("a gap fails", number_faults(nt + "- [ ] 1.4 e\n") == [(0, "task 1.3 is missing")]))
    checks.append(("a phase not from 1 fails", number_faults("- [ ] 3.2 x\n") == [(0, "task 3.1 is missing")]))
    checks.append(("a -R without its task fails", number_faults(nt + "- [ ] 1.3-R r\n")[0][1] == "task 1.3-R has no task 1.3"))
    checks.append(("a -R twice fails", number_faults(nt + "- [ ] 0.2-R r\n")[0][1].startswith("task 0.2-R stands twice")))
    fixture = nt + "- [x] 0.2-F fixture\n"
    checks.append(("parent, fixture and reading can share a number", number_faults(fixture) == []))
    checks.append(("a ticked fixture is excluded from the parent summary", ticked_tasks(fixture) == ["0.1", "1.2"]))
    checks.append(("a fixture without its parent fails",
                   number_faults(nt + "- [ ] 1.3-F f\n") == [(6, "task 1.3-F has no task 1.3")]))
    checks.append(("a fixture twice fails",
                   number_faults(fixture + "- [ ] 0.2-F f\n") == [(7, "task 0.2-F stands twice (first at line 6)")]))
    numbered = nt + "- [ ] 0.2-R2 r\n"
    checks.append(("numbered readings can share a task", number_faults(numbered) == []))
    checks.append(("a numbered reading twice fails",
                   number_faults(numbered + "- [ ] 0.2-R2 r\n") == [(7, "task 0.2-R2 stands twice (first at line 6)")]))
    checks.append(("a numbered reading without its task fails",
                   number_faults(nt + "- [ ] 1.3-R2 r\n") == [(6, "task 1.3-R2 has no task 1.3")]))
    checks.append(("a third consecutive reading passes",
                   number_faults(numbered + "- [ ] 0.2-R3 r\n") == []))
    checks.append(("a second reading without the first fails",
                   number_faults(nt + "- [ ] 1.2-R2 r\n") ==
                   [(6, "task 1.2-R2 has no preceding reading 1.2-R")]))
    checks.append(("a third reading without the second fails",
                   number_faults(nt + "- [ ] 0.2-R3 r\n") ==
                   [(6, "task 0.2-R3 has no preceding reading 0.2-R2")]))
    for suffix in ("R1", "R02", "R2x", "R2-R3"):
        label = "0.2-" + suffix
        checks.append(("a noncanonical -" + suffix + " fails",
                       number_faults(nt + "- [ ] " + label + " r\n") ==
                       [(6, "task " + label + " has a noncanonical reading suffix")]))
    checks.append(("a ticked -R is not a ticked task", ticked_tasks("- [x] 1.1 a\n- [x] 1.1-R b\n") == ["1.1"]))
    new, faults = rewrite("a\r\nTasks 0.1 and 2.1 are ticked.\r\nb\r\n", tasks)
    checks.append(("the CRLF kept",
                   new == "a\r\nTasks 0.1, 0.9, 0.10 and 2.1 are ticked.\r\nb\r\n"))
    checks.append(("the line reported", faults[0][0] == 2))
    for what, text in (("a qualified list", "Tasks 0.1 and 2.1 are ticked on readings."),
                       ("a task ticked in prose", "task 0.1 is ticked."),
                       ("a list with a bracket", "Tasks 0.1 and 2.1 are ticked (x)."),
                       ("a qualifier on the next line", "Tasks 0.1 and 2.1 are ticked\r\non readings."),
                       ("a qualifier after a tab", "Tasks 0.1 and 2.1 are ticked\ton readings.")):
        checks.append((what + " is left", rewrite(text, tasks) == (text, [])))
    checks.append(("a begun list naming a ticked task",
                   begun_faults("x Tasks 0.5 to 0.9 and 3.1 are begun.", tasks) == [(1, ["0.9"])]))
    checks.append(("a begun list in the other form",
                   begun_faults("Begun tasks include 2.1, 3.4 and 6.1,", tasks) == [(1, ["2.1"])]))
    checks.append(("a begun list in the other form with a range",
                   begun_faults("Begun tasks include 2.1 to 2.3.", ["2.2"]) == [(1, ["2.2"])]))
    checks.append(("a begun list clear of them",
                   begun_faults("Tasks 0.2 to 0.8 and 3.1 are begun.", tasks) == []))
    q = ("## Open questions\r\n\r\n1. **One.** Answered: \"x\".\r\n"
         "   - Adopted for the work, open to the maintainers: (a).\r\n"
         "2. **Two.** Open.\r\n   - Adopted for the work, open to the maintainers: (b).\r\n"
         "3. **Three.** Stays the maintainers' call; Decided: yes.\r\n"
         "4. **Four.** Open; proposed, not decided.\r\n"
         "5. **Five.** Open; \"Adopted for the work, open to the maintainers\" quoted; "
         "Answered in part.\r\n"
         "6. **Six.** Open. (proposed; roadmap question 1)\r\n"
         "## Next\r\n7. Decided; proposed, not decided.\r\n")
    got = [(f, i) for f, i, _ in lint(q, {})]
    checks.append(("a phrase in a decided entry", (ROADMAP, 4) in got))
    checks.append(("a phrase in an open entry is left", (ROADMAP, 6) not in got
                   and (ROADMAP, 8) not in got))
    checks.append(("a phrase beside Decided", (ROADMAP, 7) in got))
    checks.append(("a quoted phrase is skipped", (ROADMAP, 9) not in got))
    checks.append(("a phrase beside Decided outside the questions", (ROADMAP, 12) in got))
    checks.append(("a reference to a decided question", (ROADMAP, 10) in got))
    checks.append(("a reference in another file",
                   ("docs/d.md", 1) in [(f, i) for f, i, _ in
                                        lint(q, {"docs/d.md": "(proposed; roadmap question 3)"})]))
    qq = ("## Open questions\r\n\r\n1. **One.** Open; the maintainers' \"Decided\" is quoted.\r\n"
          "   - proposed, not decided; (proposed; roadmap question 1)\r\n")
    checks.append(("a quoted Decided does not decide an entry",
                   lint(qq, {"d.md": "(proposed; roadmap question 1)"}) == []))
    qm = ("## Open questions\r\n\r\n1. **One.** Open; he said \"first\r\nDecided: yes\r\nlast\" and stopped.\r\n"
          "   - proposed, not decided; (proposed; roadmap question 1)\r\n")
    checks.append(("a quoted Decided over several lines does not decide an entry",
                   lint(qm, {"d.md": "(proposed; roadmap question 1)"}) == []))
    qp = ("## Open questions\r\n\r\n1. **One.** Answered; \"Stays the maintainers' call, see\r\n"
          "(proposed; roadmap question 1)\" quoted.\r\n")
    checks.append(("a phrase and a reference quoted over several lines are skipped",
                   lint(qp, {"d.md": "\"x\r\n(proposed; roadmap question 1)\""}) == []))
    qe = ("## Open questions\r\n\r\n1. **One.** Open; \"first \\\"Decided\\\" last\" said.\r\n"
          "   - proposed, not decided; (proposed; roadmap question 1)\r\n")
    checks.append(("a quote escaped inside a quotation does not end it",
                   lint(qe, {"d.md": "(proposed; roadmap question 1)"}) == []))
    qs = ("## Open questions\r\n\r\n1. **One.** Open; \\\"Decided\\\" is no quotation, but \"Answered\" is.\r\n"
          "   - proposed, not decided.\r\n")
    checks.append(("an escaped quote outside a quotation opens none",
                   [(f, i) for f, i, _ in lint(qs, {})] == [(ROADMAP, 4)]))
    checks.append(("a reference to an open question is left",
                   all(f == ROADMAP for f, _, _ in lint(q, {"d.md": "(proposed; roadmap question 2)"}))))
    root = os.path.abspath("root")
    fragments = os.path.join(root, "fragments")
    road = "- [x] 1.1 a\r\n- [x] 1.2 b\r\n"
    refused_output = io.StringIO()
    passed_output = io.StringIO()
    # Skip the nested self-test so both calls exercise the command's own checks.
    with patch(__name__ + ".self_test", return_value=0), patch(__name__ + ".read", return_value=road), \
            patch("os.path.lexists", side_effect=lambda path: path == fragments):
        with contextlib.redirect_stdout(refused_output):
            refused = main(["--check", "--root", root])
        with contextlib.redirect_stdout(passed_output):
            passed = main(["--check", "--root", os.path.join(root, "other")])
    checks.append(("--check refuses a root with a fragments folder",
                   refused == 1 and
                   "ERROR: lists check: fragments are retired, design record 0041: "
                   "write the addition into the shared file" in refused_output.getvalue().splitlines()))
    checks.append(("--check accepts a root without a fragments folder and prints no error",
                   passed == 0 and
                   not any(line.startswith("ERROR:") for line in passed_output.getvalue().splitlines())))
    for what, ok in checks:
        if not ok:
            print("ERROR: lists check self-test: %s. The check is broken; nothing was "
                  "checked." % what)
            return None
    return len(checks)


def read(root, rel):
    try:
        with open(os.path.join(root, rel), "rb") as f:
            return f.read().decode("ascii")
    except (OSError, UnicodeDecodeError) as e:
        print("ERROR: lists check: %s cannot be read as ASCII text: %s" % (rel, e))
        return None


def documents(root):
    """The Markdown files git tracks under root but the roadmap, as {path: text}; not
    those of a published download, releases/<version>/, which are kept as shipped."""
    try:
        out = subprocess.run(["git", "-C", root, "ls-files", "*.md"], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, check=True).stdout.decode("ascii", "replace")
    except (OSError, subprocess.CalledProcessError) as e:
        print("ERROR: lists check: git could not list the files: %s" % e)
        return None
    docs = {}
    for rel in out.split("\n"):
        rel = rel.strip()
        if rel and rel != ROADMAP and not re.match(r"releases/\d+(\.\d+){3}/", rel) \
                and os.path.isfile(os.path.join(root, rel)):
            with open(os.path.join(root, rel), "rb") as f:
                docs[rel] = f.read().decode("ascii", "replace")
    return docs


def main(argv):
    root = REPO
    mode = "check"
    strict = False
    args = list(argv)
    while args:
        a = args.pop(0)
        if a in ("--check", "--fix", "--lint", "--self-test"):
            mode = a[2:]
        elif a == "--strict":
            strict = True
        elif a == "--root" and args:
            root = os.path.abspath(args.pop(0))
        else:
            print("usage: check-lists.py [--check | --fix | --lint [--strict] | --self-test]"
                  " [--root DIR]")
            return 2
    cases = self_test()
    if cases is None:
        return 1
    if mode == "self-test":
        print("OK: lists check self-test: %d cases" % cases)
        return 0
    road = read(root, ROADMAP)
    if road is None:
        return 1
    if mode == "check":
        fault = fragment_fault(root)
        if fault:
            print("ERROR: lists check: %s" % fault)
            return 1
    if mode == "lint":
        docs = documents(root)
        if docs is None:
            return 1
        found = lint(road, docs)
        for rel, line, what in found:
            print("WARNING: %s:%d: %s" % (rel, line, what))
        bad = strict and found
        print("%s: lists lint: %d findings" % ("ERROR" if bad else "OK", len(found)))
        return 1 if bad else 0
    tasks = ticked_tasks(road)
    if len(tasks) < 2:
        print("ERROR: lists check: %d ticked tasks in %s; the sentence needs two or more."
              % (len(tasks), ROADMAP))
        return 1
    bad = 0
    if mode == "check":
        for line, what in number_faults(road):
            print("ERROR: %s:%d: %s" % (ROADMAP, line, what))
            bad += 1
    for rel in SUMMARY_FILES:
        if rel != ROADMAP:
            text = read(root, rel)
        else:
            text = road
        if text is None:
            return 1
        new, faults = rewrite(text, tasks)
        if mode == "fix":
            if new != text:
                with open(os.path.join(root, rel), "wb") as f:
                    f.write(new.encode("ascii"))
                print("fixed %s: %d sentences" % (rel, len(faults)))
            continue
        for line, found, wanted in faults:
            print("ERROR: %s:%d: stale: \"%s\" should read \"%s\"" % (rel, line, found, wanted))
            bad += 1
        for line, gone in begun_faults(text, tasks):
            print("ERROR: %s:%d: a begun list names ticked tasks %s" % (rel, line, ", ".join(gone)))
            bad += 1
    if mode == "check" and not bad:
        print("OK: lists check: %d ticked tasks, every summary sentence agrees" % len(tasks))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
