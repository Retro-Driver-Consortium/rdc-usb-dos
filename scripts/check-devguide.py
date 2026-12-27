#!/usr/bin/env python3
"""check-devguide.py - the programmer's guide held to the interface's headers and to
the compilers it names.

The guide is docs/using/developer-guide.md, integration.md and api.md with the
programs in docs/using/examples. Checked:
- every public name of src/include/rdcuapi.h is in api.md: the list at its end is
  the header's (--write makes it), and every function, status, structure, public
  block offset and AL value is also described in the text above the list;
- no name the header marks internal (between "internal: begin" and
  "internal: end") is in the guide;
- every RDCU_ name the guide or an example writes exists in the header;
- with --nasm and --work: the examples and the header compile in every
  combination integration.md names, with Open Watcom from WATCOM or tools/watcom.

    python scripts/check-devguide.py [--write] [--self-test] [--nasm NASM --work DIR]

Exit 0 when all holds, 1 otherwise. Python 3, standard library only.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))
HEADER = os.path.join(REPO, "src", "include", "rdcuapi.h")
INCLUDE_DIR = os.path.join(REPO, "src", "include")
USING = os.path.join(REPO, "docs", "using")
EXAMPLES = os.path.join(USING, "examples")
API = os.path.join(USING, "api.md")
PAGES = ("developer-guide.md", "integration.md", "api.md")
BEGIN = "<!-- names: written by scripts/check-devguide.py --write -->"
END = "<!-- /names -->"

DEFINE = re.compile(r"^\s*#\s*define\s+(RDCU_\w+)[ \t]+([^\s/]+)")
STRUCT = re.compile(r"^\s*struct\s+(rdcu_\w+)\s*\{")
TOKEN = re.compile(r"\bRDCU_[A-Z0-9_]+")
# the names that must be described in the text, not only listed
DESCRIBED = re.compile(r"^(RDCU_(FN|E|AL|PB)_|rdcu_)")
# not a name of the interface: the header's guard and the switch of the comparison build
OTHER = {"RDCUAPI_H", "RDCU_API_V09"}


def read(path):
    with open(path, "rb") as f:
        return f.read().decode("ascii")


def header_names(text):
    """(public, internal): name -> value as written (the first definition), structs as ''."""
    public, internal = {}, {}
    inside = False
    old = False             # the comparison build's lowered version
    for line in text.splitlines():
        if line.startswith("#if defined(RDCU_API_V09) && !RDCU_API_V09"):
            old = True
        elif line.startswith(("#else", "#endif")):
            old = False
        if old:
            continue
        if "internal: begin" in line:
            inside = True
        if "internal: end" in line:
            inside = False
            continue
        m = DEFINE.match(line)
        s = STRUCT.match(line)
        if m:
            name, value = m.group(1), m.group(2)
        elif s:
            name, value = s.group(1), ""
        else:
            continue
        if name not in OTHER:
            (internal if inside else public).setdefault(name, value)
    return public, internal


def listing(public):
    out = [BEGIN, "", "| Name | Value |", "|---|---|"]
    for name, value in public.items():
        out.append("| `%s` | %s |" % (name, value if value else "structure"))
    out += ["", END]
    return "\r\n".join(out)


def split(api):
    a = api.find(BEGIN)
    b = api.find(END)
    if a < 0 or b < a:
        raise SystemExit("api.md: the list's two marks are not there")
    return api[:a], api[a:b + len(END)], api[b + len(END):]


def has(text, name):
    return re.search(r"(?<![A-Za-z0-9_])%s(?![A-Za-z0-9_])" % name, text) is not None


def check(public, internal, pages, examples):
    """pages and examples: name -> text. Returns the faults."""
    errors = []
    head, block, tail = split(pages["api.md"])
    if block != listing(public):
        errors.append("api.md: the list of names is not the header's (run --write)")
    prose = head + tail
    for name in public:
        if DESCRIBED.match(name) and not has(prose, name):
            errors.append("api.md: %s is not described" % name)
    all_texts = dict(pages)
    all_texts.update(examples)
    for file, text in all_texts.items():
        for name in internal:
            if has(text, name):
                errors.append("%s: %s is marked internal" % (file, name))
        for token in sorted(set(TOKEN.findall(text))):
            if token.endswith("_") or token in public or token in internal or token in OTHER:
                continue
            errors.append("%s: %s is not in the header" % (file, token))
    return errors


def self_test():
    header = ("#define RDCU_FN_A 1\n#if defined(RDCU_API_V09) && !RDCU_API_V09\n#define RDCU_X 1\n#else\n#define RDCU_X 2\n#endif\n/* internal: begin */\n"
              "#define RDCU_HID 3\n/* internal: end */\nstruct rdcu_s {\n")
    public, internal = header_names(header)
    assert list(public) == ["RDCU_FN_A", "RDCU_X", "rdcu_s"] and list(internal) == ["RDCU_HID"]
    assert public["RDCU_X"] == "2"
    good = "RDCU_FN_A rdcu_s\r\n" + listing(public)
    cases = (
        (good, 0),
        ("rdcu_s\r\n" + listing(public), 1),            # a function only listed
        ("RDCU_FN_A rdcu_s\r\n" + BEGIN + "\r\n" + END, 1),  # a stale list
        (good + " RDCU_HID", 1),
        (good + " RDCU_NOT_THERE", 1),
        (good + " RDCU_FN_...", 0),
    )
    for text, want in cases:
        got = check(public, internal, {"api.md": text}, {})
        assert len(got) == want, (text, got)
    print("check-devguide: self-test ok, %d cases" % len(cases))


def run(cmd, cwd, env):
    # Windows looks a program up on this process's PATH, not the child's
    cmd = [shutil.which(cmd[0], path=env.get("PATH")) or cmd[0]] + cmd[1:]
    r = subprocess.run(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        sys.stdout.write(r.stdout.decode("ascii", "replace"))
        raise SystemExit("check-devguide: failed: " + " ".join(cmd))


SIZES = """#include <stddef.h>
#include "rdcuapi.h"
typedef char a[sizeof(struct rdcu_apireq) == RDCU_REQ_BYTES ? 1 : -1];
typedef char b[sizeof(struct rdcu_info) == RDCU_INFO_BYTES ? 1 : -1];
typedef char c[offsetof(struct rdcu_info, pool_free) == RDCU_INFO_POOLFREE ? 1 : -1];
typedef char d[sizeof(struct rdcu_usbnode) == RDCU_NODE_BYTES ? 1 : -1];
typedef char e[sizeof(struct rdcu_diskinfo) == RDCU_DISK_BYTES ? 1 : -1];
typedef char f[sizeof(struct rdcu_hc) == RDCU_HC_BYTES ? 1 : -1];
"""


MARK = "check-devguide.work"    # in a work folder this script made


def compile_all(nasm, work):
    sys.path.insert(0, os.path.join(REPO, "tests", "dos-host"))
    import rdcukit
    watcom = rdcukit.watcom()
    if not watcom:
        raise SystemExit("check-devguide: WATCOM is not set and tools/watcom is not there")
    if os.path.isdir(work):
        # only a work folder of an earlier run is removed
        if os.listdir(work) and not os.path.isfile(os.path.join(work, MARK)):
            raise SystemExit("check-devguide: --work is not an earlier run's folder: " + work)
        shutil.rmtree(work)
    os.makedirs(work)
    with open(os.path.join(work, MARK), "w") as f:
        f.write("")
    with open(os.path.join(work, "sizes.c"), "w", newline="\r\n") as f:
        f.write(SIZES)
    env = dict(os.environ, WATCOM=watcom)
    env["PATH"] = os.pathsep.join([os.path.join(watcom, "binnt64"), os.path.join(watcom, "binnt"),
                                   env.get("PATH", "")])
    base = os.path.join(watcom, "h")
    # the headers of the target: the builds' own INCLUDE is not used
    env16 = dict(env, INCLUDE=base)
    envwin = dict(env, INCLUDE=base + os.pathsep + os.path.join(base, "win"))
    envnt = dict(env, INCLUDE=base + os.pathsep + os.path.join(base, "nt"))
    inc = "-i=" + INCLUDE_DIR
    n = 0
    for model in "smcl":
        for ex in ("rdcuex1", "rdcuex2"):
            run(["wcl", "-q", "-zq", "-bt=dos", "-l=dos", "-m" + model, "-wx", "-we", inc,
                 "-fe=%s%s.exe" % (ex, model), os.path.join(EXAMPLES, ex + ".c")], work, env16)
            n += 1
    for flags, e in ((["-bt=dos", "-ms"], env16), (["-bt=dos", "-ms", "-zp1"], env16),
                     (["-bt=dos", "-ml", "-zp8"], env16), (["-bt=windows", "-ml"], envwin)):
        run(["wcc", "-zq", "-wx", "-we", inc, "-fo=s16.obj"] + flags + ["sizes.c"], work, e)
        n += 1
    for flags, e in ((["-bt=dos", "-mf", "-zp1"], env16), (["-bt=dos", "-mf"], env16),
                     (["-bt=dos", "-mf", "-zp8"], env16), (["-bt=nt", "-mf"], envnt)):
        run(["wcc386", "-zq", "-wx", "-we", inc, "-fo=s32.obj"] + flags + ["sizes.c"], work, e)
        n += 1
    incdir = INCLUDE_DIR + os.sep
    run([nasm, "-f", "bin", "-I", incdir, "-o", "rdcuex1a.com",
         os.path.join(EXAMPLES, "rdcuex1.asm")], work, env)
    with open(os.path.join(work, "incobj.asm"), "w", newline="\r\n") as f:
        f.write('%include "rdcuapi.inc"\nsegment code\n        mov ax, RDCU_FN_INFO\n')
    run([nasm, "-f", "obj", "-I", incdir, "-o", "incobj.obj", "incobj.asm"], work, env)
    print("check-devguide: %d compilations ok" % (n + 2))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--nasm")
    ap.add_argument("--work")
    args = ap.parse_args()
    if bool(args.nasm) != bool(args.work):
        ap.error("--nasm and --work go together")
    if args.self_test:
        self_test()
        return 0
    public, internal = header_names(read(HEADER))
    if args.write:
        head, _, tail = split(read(API))
        with open(API, "wb") as f:
            f.write((head + listing(public) + tail).encode("ascii"))
    pages = {p: read(os.path.join(USING, p)) for p in PAGES}
    examples = {f: read(os.path.join(EXAMPLES, f)) for f in sorted(os.listdir(EXAMPLES))}
    errors = check(public, internal, pages, examples)
    for e in errors:
        print("check-devguide: " + e)
    if errors:
        return 1
    print("check-devguide: %d public names, %d internal" % (len(public), len(internal)))
    if args.nasm and args.work:
        compile_all(args.nasm, os.path.abspath(args.work))
    return 0


if __name__ == "__main__":
    sys.exit(main())
