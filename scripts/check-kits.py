"""check-kits.py - the kits and checkouts the build and the runs read from the
environment are also looked for in this repository's tools folder.

When the variable is not set, a script uses what is linked or unpacked there:

    WATCOM       tools/watcom        (Open Watcom 2's tree)
    NASM         tools/nasm/nasm.exe (tools/nasm/nasm for build.sh)
    RDCU_CORE    tools/rdc-usb-core
    RDCU_CLASS   tools/rdc-usb-function-drivers
    RDCU_WIN30_DDK tools/win30ddk/expanded/Vdk1/INCLUDE
    RDCU_WIN31_DDK tools/win31ddk/WIN31/DDK/386/INCLUDE

The optional DDK settings use their fallbacks when unset or empty.
A variable that is set wins for the other kits. This check reads every script (scripts/*.ps1,
scripts/*.sh, the Python files under scripts and tests, the PowerShell files
under tests), comment lines left out, and fails one that reads a variable and
has no such fallback in its code, written so that the variable is looked at
first: for PowerShell "if (-not $env:WATCOM) { ... $env:WATCOM = $kitDir ... }"
for a kit set in place, "if ($env:NASM) { $env:NASM } else { Join-Path $Repo
'tools\\nasm\\nasm.exe' }" for a path chosen (the same for a checkout); for the
shell script "[ -z "$WATCOM" ] && ... tools/watcom ..." and its like. The Python DDK reader pairs each setting
with its tools folder and gives the nonempty setting precedence. A Python
file reads NASM and WATCOM only through tests/dos-host/rdcukit.py (its nasm()
and watcom()), which is loaded here and tried on a fixture tree: a variable
that is set wins, then the folder in tools, then (NASM) nasm on PATH.

  python3 -I -B scripts/check-kits.py [--self-test] [--root DIR]

--self-test runs the cases only. Every other run first runs them, and if one
gives the wrong answer nothing is checked and the exit is 1. Exit 0 when every
script is covered; 1 otherwise.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""

import importlib.util
import os
import re
import shutil
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HELPER = "tests/dos-host/rdcukit.py"


def rule(kind, var, read, fallback):
    return {"kind": kind, "var": var, "read": read, "fallback": fallback}


DDK_FOLDERS = {
    "RDCU_WIN30_DDK": "tools/win30ddk/expanded/Vdk1/INCLUDE",
    "RDCU_WIN31_DDK": "tools/win31ddk/WIN31/DDK/386/INCLUDE",
}
DDK_CHOICE = 'folder = Path(kit_setting) if kit_setting else fallback'


RULES = [
    # PowerShell
    rule("ps1", "WATCOM", r"\$env:WATCOM\b",
         r"if \(-not \$env:WATCOM\)[^\n]*\$env:WATCOM = \$kitDir"),
    rule("ps1", "NASM", r"\$env:NASM\b",
         r"if \(\$env:NASM\)[^\n]*else[^\n]*Join-Path \$Repo 'tools\\nasm\\nasm\.exe'"),
    rule("ps1", "RDCU_CORE", r"\$env:RDCU_CORE\b",
         r"if \(\$env:RDCU_CORE\)[^\n]*else(?:if)?[^\n]*Join-Path \$Repo 'tools\\rdc-usb-core'"),
    rule("ps1", "RDCU_CLASS", r"\$env:RDCU_CLASS\b",
         r"if \(\$env:RDCU_CLASS\)[^\n]*else(?:if)?[^\n]*Join-Path \$Repo 'tools\\rdc-usb-function-drivers'"),
    # shell
    rule("sh", "WATCOM", r"\$\{?WATCOM\b", r"-z \"\$WATCOM\" \][^\n]*tools/watcom"),
    rule("sh", "NASM", r"\$\{?NASM\b", r"-z \"\$NASM\" \][^\n]*tools/nasm/nasm"),
    rule("sh", "RDCU_CORE", r"\$\{?RDCU_CORE\b", r"-z \"\$RDCU_CORE\" \][^\n]*tools/rdc-usb-core"),
    rule("sh", "RDCU_CLASS", r"\$\{?RDCU_CLASS\b", r"-z \"\$RDCU_CLASS\" \][^\n]*tools/rdc-usb-function-drivers"),
    # Python: no fallback is possible in the file itself; rdcukit.py has them
    rule("py", "NASM", r"environ\.get\(\s*[\"']NASM[\"']", r"(?!x)x"),
    rule("py", "WATCOM", r"environ\.get\(\s*[\"']WATCOM[\"']", r"(?!x)x"),
]

for var, folder in DDK_FOLDERS.items():
    setting = r'environ\.get\(\s*["\']' + var + r'["\']\s*\)'
    fallback = (setting + r',\s*ROOT\s*/\s*["\']' + re.escape(folder) + r'["\']'
                + r'[\s\S]*' + re.escape(DDK_CHOICE))
    RULES.append(rule("py", var, setting, fallback))

# the pairs of script kind and variable that the check must hold, whatever RULES says
REQUIRED = sorted([("ps1", "WATCOM"), ("ps1", "NASM"), ("ps1", "RDCU_CORE"), ("ps1", "RDCU_CLASS"),
                   ("sh", "WATCOM"), ("sh", "NASM"), ("sh", "RDCU_CORE"), ("sh", "RDCU_CLASS"),
                   ("py", "NASM"), ("py", "WATCOM"),
                   ("py", "RDCU_WIN30_DDK"), ("py", "RDCU_WIN31_DDK")])


def code_of(text):
    """Text without its comment lines: a comment is no fallback."""
    lines = text.replace("\r\n", "\n").split("\n")
    return "\n".join(l for l in lines if not re.match(r"^\s*#", l))


def get_missing(kind, text):
    """The variables of this kind of script that Text reads with no fallback."""
    code = code_of(text)
    return [r["var"] for r in RULES
            if r["kind"] == kind and re.search(r["read"], code) and not re.search(r["fallback"], code)]


def get_reads(kind, text):
    code = code_of(text)
    return [r["var"] for r in RULES if r["kind"] == kind and re.search(r["read"], code)]


def helper_problem(path):
    """Why the helper at path does not do what the runs rely on, or None. It is
    loaded from a copy in a fixture tree and called with the variables set,
    empty and unset."""
    tmp = tempfile.mkdtemp()
    saved = dict((k, os.environ.get(k)) for k in ("NASM", "WATCOM"))
    try:
        d = os.path.join(tmp, "tests", "dos-host")
        os.makedirs(d)
        shutil.copy(path, os.path.join(d, "rdcukit.py"))
        os.makedirs(os.path.join(tmp, "tools", "nasm"))
        os.makedirs(os.path.join(tmp, "tools", "watcom"))
        with open(os.path.join(tmp, "tools", "nasm", "nasm.exe"), "wb") as f:
            f.write(b"x")
        spec = importlib.util.spec_from_file_location("rdcukit_fixture", os.path.join(d, "rdcukit.py"))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        for k in ("NASM", "WATCOM"):
            os.environ.pop(k, None)
        if mod.nasm() != os.path.join(tmp, "tools", "nasm", "nasm.exe"):
            return "nasm() does not take tools/nasm when NASM is not set"
        if mod.watcom() != os.path.join(tmp, "tools", "watcom"):
            return "watcom() does not take tools/watcom when WATCOM is not set"
        os.environ["NASM"] = "setnasm"
        os.environ["WATCOM"] = "setwatcom"
        if mod.nasm() != "setnasm":
            return "nasm() does not give a NASM that is set"
        if mod.watcom() != "setwatcom":
            return "watcom() does not give a WATCOM that is set"
        os.environ["NASM"] = ""
        os.environ["WATCOM"] = ""
        if mod.nasm() != "" or mod.watcom() != "":
            return "an empty NASM or WATCOM is not given as it is"
        os.environ.pop("NASM", None)
        os.remove(os.path.join(tmp, "tools", "nasm", "nasm.exe"))
        if mod.nasm() != "nasm":
            return "nasm() does not fall back to nasm on PATH"
        return None
    except Exception as e:
        return "does not run (%s)" % e
    finally:
        for k, v in saved.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v
        shutil.rmtree(tmp, ignore_errors=True)


# literal scripts: each pair of kind and variable, with the fallback written as the builds
# write it, then with each guard or the folder taken away
GOOD = {
    ("ps1", "WATCOM"): "$e = $env:WATCOM\nif (-not $env:WATCOM) { $kitDir = Join-Path $Repo 'tools\\watcom'; $env:WATCOM = $kitDir }",
    ("ps1", "NASM"): "$Nasm = if ($env:NASM) { $env:NASM } else { Join-Path $Repo 'tools\\nasm\\nasm.exe' }",
    ("ps1", "RDCU_CORE"): "$c = if ($env:RDCU_CORE) { $env:RDCU_CORE } elseif (Test-Path x) { Join-Path $Repo 'tools\\rdc-usb-core' } else { Join-Path $Repo '..\\rdc-usb-core' }",
    ("ps1", "RDCU_CLASS"): "$c = if ($env:RDCU_CLASS) { $env:RDCU_CLASS } elseif (Test-Path x) { Join-Path $Repo 'tools\\rdc-usb-function-drivers' } else { Join-Path $Repo '..' }",
    ("sh", "WATCOM"): "if [ -z \"$WATCOM\" ] && [ -x \"$REPO/tools/watcom/binl64/wcc386\" ]; then WATCOM=$REPO/tools/watcom; fi\nW=$WATCOM",
    ("sh", "NASM"): "if [ -z \"$NASM\" ] && [ -x \"$REPO/tools/nasm/nasm\" ]; then NASM=$REPO/tools/nasm/nasm; fi\nN=$NASM",
    ("sh", "RDCU_CORE"): "if [ -z \"$CORE_DIR\" ] && [ -z \"$RDCU_CORE\" ] && [ -f \"$REPO/tools/rdc-usb-core/x\" ]; then CORE_DIR=$REPO/tools/rdc-usb-core; fi\nC=${RDCU_CORE:-x}",
    ("sh", "RDCU_CLASS"): "if [ -z \"$CLASS_DIR\" ] && [ -z \"$RDCU_CLASS\" ] && [ -f \"$REPO/tools/rdc-usb-function-drivers/x\" ]; then CLASS_DIR=$REPO/tools/rdc-usb-function-drivers; fi\nC=${RDCU_CLASS:-x}",
}
# the same with the variable's guard taken out, or the folder named wrongly
MUTANTS = {
    ("ps1", "WATCOM"): ["$e = $env:WATCOM\nif ($true) { $kitDir = 1; $env:WATCOM = $kitDir }",
                        "$e = $env:WATCOM\n"],
    ("ps1", "NASM"): ["$Nasm = $env:NASM\n$Nasm = Join-Path $Repo 'tools\\nasm\\nasm.exe'",
                      "$Nasm = if ($env:NASM) { $env:NASM } else { 'nasm.exe' }"],
    ("ps1", "RDCU_CORE"): ["$c = Join-Path $Repo 'tools\\rdc-usb-core'\n$d = $env:RDCU_CORE",
                           "$c = if ($env:RDCU_CORE) { $env:RDCU_CORE } else { Join-Path $Repo '..\\rdc-usb-core' }"],
    ("ps1", "RDCU_CLASS"): ["$c = Join-Path $Repo 'tools\\rdc-usb-function-drivers'\n$d = $env:RDCU_CLASS",
                            "$c = if ($env:RDCU_CLASS) { $env:RDCU_CLASS } else { Join-Path $Repo '..' }"],
    ("sh", "WATCOM"): ["if [ -x \"$REPO/tools/watcom/binl64/wcc386\" ]; then WATCOM=$REPO/tools/watcom; fi\nW=$WATCOM",
                       "W=$WATCOM"],
    ("sh", "NASM"): ["if [ -x \"$REPO/tools/nasm/nasm\" ]; then NASM=$REPO/tools/nasm/nasm; fi\nN=$NASM",
                     "N=$NASM"],
    ("sh", "RDCU_CORE"): ["if [ -z \"$CORE_DIR\" ] && [ -f \"$REPO/tools/rdc-usb-core/x\" ]; then CORE_DIR=$REPO/tools/rdc-usb-core; fi\nC=${RDCU_CORE:-x}",
                          "C=${RDCU_CORE:-x}"],
    ("sh", "RDCU_CLASS"): ["if [ -z \"$CLASS_DIR\" ] && [ -f \"$REPO/tools/rdc-usb-function-drivers/x\" ]; then CLASS_DIR=$REPO/tools/rdc-usb-function-drivers; fi\nC=${RDCU_CLASS:-x}",
                           "C=${RDCU_CLASS:-x}"],
    ("py", "NASM"): ["x = os.environ.get(\"NASM\", \"nasm\")", "x = os.environ.get('NASM') or 'nasm'"],
    ("py", "WATCOM"): ["x = os.environ.get(\"WATCOM\", \"\")", "x = os.environ.get('WATCOM') or ''"],
}


for var, folder in DDK_FOLDERS.items():
    key = ("py", var)
    setting = f'os.environ.get("{var}")'
    row = f'kit = ("release", "kit", {setting}, ROOT / "{folder}")'
    GOOD[key] = f"{setting}\n{row}\n{DDK_CHOICE}"
    MUTANTS[key] = [
        GOOD[key].replace(folder, "wrong/INCLUDE"),
        GOOD[key].replace(DDK_CHOICE, "folder = fallback"),
        GOOD[key].replace(DDK_CHOICE, "# " + DDK_CHOICE),
    ]


def self_test():
    fails = []

    def expect(name, got, want):
        if got != want:
            fails.append("%s: got %r, wanted %r" % (name, got, want))

    # the rules are those required: none can be dropped without a case failing
    expect("the rules held", sorted((r["kind"], r["var"]) for r in RULES), REQUIRED)
    for key in REQUIRED:
        kind, var = key
        if key in GOOD:
            expect("%s %s as the builds write it" % key, get_missing(kind, GOOD[key]), [])
        for i, m in enumerate(MUTANTS[key]):
            expect("%s %s mutant %d is refused" % (key + (i,)), get_missing(kind, m), [var])
        if key in GOOD:
            # the fallback written only in a comment line is no fallback
            lines = GOOD[key].split("\n")
            commented = "\n".join(["# " + l if "tools" in l else l for l in lines])
            if "tools" in lines[-1] and len(lines) == 1:
                commented = "$x = $env:%s\n%s" % (var, commented) if kind == "ps1" else commented
            expect("%s %s fallback in a comment" % key, get_missing(kind, commented), [var])
    # every other kind of script reads no kit here
    expect("a text that reads no kit", [get_missing(k, "no kit read here") for k in ("ps1", "sh", "py")], [[], [], []])
    # a variable named only in a comment line is not read
    expect("ps1 a read named in a comment", get_missing("ps1", "# $env:WATCOM is read here"), [])
    # a Python file that reads NASM through the helper is covered
    expect("py through the helper", get_missing("py", "a = rdcukit.nasm()\nb = rdcukit.watcom()"), [])
    # the helper: the real one, and two that are not what the runs rely on
    here = os.path.join(REPO, *HELPER.split("/"))
    if os.path.isfile(here):
        expect("the real helper", helper_problem(here), None)
    tmp = tempfile.mkdtemp()
    try:
        bad = {
            "a helper that ignores the variable":
                "import os\nREPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))\n"
                "def nasm():\n    return os.path.join(REPO, 'tools', 'nasm', 'nasm.exe')\n"
                "def watcom():\n    return os.path.join(REPO, 'tools', 'watcom')\n",
            "a helper that ignores tools":
                "import os\ndef nasm():\n    return os.environ.get('NASM') or 'nasm'\n"
                "def watcom():\n    return os.environ.get('WATCOM') or ''\n",
        }
        for name in sorted(bad):
            p = os.path.join(tmp, "h.py")
            with open(p, "w") as f:
                f.write(bad[name])
            expect(name, helper_problem(p) is not None, True)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return fails


def scan_files(root):
    for top in ("scripts", "tests"):
        for d, _, names in os.walk(os.path.join(root, top)):
            for n in sorted(names):
                yield os.path.join(d, n)


def main(argv):
    root = REPO
    args = list(argv)
    only_self = False
    while args:
        a = args.pop(0)
        if a == "--self-test":
            only_self = True
        elif a == "--root" and args:
            root = args.pop(0)
        else:
            print("check-kits.py: unknown argument %s" % a)
            return 2
    fails = self_test()
    for f in fails:
        print("check-kits.py: self-test: " + f)
    if fails:
        return 1
    if only_self:
        print("check-kits.py: self-test passed")
        return 0
    bad = 0
    n = 0
    helper = os.path.join(root, *HELPER.split("/"))
    if not os.path.isfile(helper):
        print("check-kits.py: %s is missing" % HELPER)
        bad += 1
    else:
        problem = helper_problem(helper)
        if problem:
            print("check-kits.py: %s: %s" % (HELPER, problem))
            bad += 1
    for path in scan_files(root):
        ext = os.path.splitext(path)[1]
        kind = {".ps1": "ps1", ".sh": "sh", ".py": "py"}.get(ext)
        if kind is None:
            continue
        rel = os.path.relpath(path, root).replace(os.sep, "/")
        if rel in ("scripts/check-kits.py", HELPER):
            continue
        if kind == "sh" and not rel.startswith("scripts/"):
            continue
        with open(path, "rb") as f:
            text = f.read().decode("ascii", "replace")
        if get_reads(kind, text):
            n += 1
        miss = get_missing(kind, text)
        if miss:
            for var in miss:
                how = ("reads it, not through rdcukit" if kind == "py" and var in ("NASM", "WATCOM")
                       else "reads it with no tools folder fallback")
                print("check-kits.py: %s: %s %s" % (rel, var, how))
            bad += 1
    if bad:
        return 1
    print("check-kits.py: %d scripts read the kits, each with its tools folder fallback" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
