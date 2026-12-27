#!/usr/bin/env python3
"""audsize.py - what the audio and MIDI cores would add to RDCUCORE.BIN.

Build-host measurement for the memory budget of design record 0002, section 2
(roadmap question 861): rdc-usb-function-drivers' src/class/audio and src/class/midi
compiled with the DOS core image's own options (record 0005, section 3.1; the
wcc386 line of scripts/build.ps1), linked together with no library, and their
code, data and BSS read from the linker's map. Also read: the symbols the objects
leave undefined (the host services a DOS host would have to supply, and the
64-bit arithmetic helpers the compiler calls), each held to the list below.

    python tests/dos-host/audsize.py [--class DIR] [--core DIR] [--watcom DIR]
        [--work DIR] [--alters] [--show] [--image RDCUCORE.BIN]

The class checkout is --class, else the environment's RDCU_CLASS, else
..\\rdc-usb-function-drivers; the core checkout (for the contract's rdcutypes.h that
the MIDI core's headers take) is --core, else RDCU_CORE, else ..\\rdc-usb-core.
The Watcom tree is --watcom, else WATCOM, else tools/watcom beside the
repository, where the pinned tree is a junction. Each object is compiled with
-wx -we, so a warning stops the step as an error does. Audio alone leaves
out W202 for the static feedback helpers of rdcuauwa.h, each unit using a
subset. The WDM host glues are excluded: only the reusable cores are measured.

A link that leaves symbols undefined is not a failure of the measurement: the
host services the cores ask for are what it reads, and wlink writes the map of
the segments before it stops. Any other diagnostic, an exit other than 0 or 1,
a map with no complete segment table, or a map left at the path by an earlier
link is a failure of the measurement, not a reading: the map is removed before
every link. The undefined names are held to SERVICES and the
compiler's helpers to HELPERS (the eight src/common/rdcuar32.asm defines, record
0005, section 3.2); each service's definition is looked for in the class
adapter's sources the image already builds. The object counts and the totals are
held only at the class commit the measurement was recorded at; the helpers are
held to the image's eight at every commit, and every service must be defined in
the adapter. At another commit the ceilings only are held, so that running the
test against an older checkout says so instead of failing.

--alters runs four altered copies of the measurement through the same checks,
each of which must fail against the unaltered measurement of the same run:
a new host service, a floating-point helper, an added data table, and a
module left out. It is the test of the checks. Before the
measurement, three links that are not measurements -- a failed link with only a
map's header, one with an error other than an undefined reference, and one that
leaves an earlier link's complete map at its path -- are given to the reader,
and each must be refused.

Exit 0 when every check passes; 1 otherwise.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import rdcukit

# scripts/build.ps1's $CF for the core image: record 0005, section 3.1, with the
# build's -wx -we added.
CF = ["-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-wx", "-we", "-zp4", "-ei"]
LINK = ["format raw bin", "option offset=0x80004000",
        "option nodefaultlibs, quiet", "disable 1023",
        "order clname CODE segment _HDR clname DATA clname BSS segment _BSSHEAD "
        "clname STACK clname ZZEND"]

# The class commit the numbers below were read at, and the object count of each
# folder, code (class CODE), data (class DATA), BSS (class BSS) and the list of
# what the objects leave undefined.
RECORDED_CLASS = "0b8c87f3f72719f11067db201426b12fc4b749a9"
MODULES = {"audio": 28, "midi": 4}
TOTALS = {"code": 122194, "data": 18693, "bss": 19165}
HELPERS = ["__I8D", "__I8LS", "__I8M", "__I8RS",
           "__U8D", "__U8LS", "__U8M", "__U8RS"]
SERVICES = [
    "RdcuClBusFrame_", "RdcuClClockMs_", "RdcuClConfigGet_",
    "RdcuClDevControl_", "RdcuClDevInfo_", "RdcuClDevQuery_",
    "RdcuClEventInit_", "RdcuClEventReset_", "RdcuClEventSet_",
    "RdcuClEventWait_", "RdcuClIfSelect_", "RdcuClLock_", "RdcuClLogLine_",
    "RdcuClMemAlloc_", "RdcuClMemFree_", "RdcuClPipeCancel_",
    "RdcuClPipeClose_", "RdcuClPipeOpen_", "RdcuClPipeReset_",
    "RdcuClSleep_", "RdcuClStall_", "RdcuClTimerAt_", "RdcuClUnlock_",
    "RdcuClVersion_", "RdcuClWakeWork_", "RdcuClXferCancel_",
    "RdcuClXferSubmit_",
]
# The class adapter's sources the DOS image builds (scripts/build.ps1, record
# 0002, sections 4.44 and 4.47.3: the adapter's contract form, the seam host's
# twin and the class binding since section 4.47.5); each service above must be
# defined in one of them.
ADAPTER = [("dos", "src/adapt/rdcuclad.c"), ("dos", "src/adapt/rdcuclch.c"),
           ("dos", "src/adapt/rdcuclcb.c"), ("class", "src/common/rdcuclut.c"),
           ("class", "src/common/rdcuclsx.c")]

# The ceiling at the largest pool, bytes: the core window's 8 MB in two page
# tables (record 0002, section 2; design record 0042, section 3.3) less the
# paging tables and the maximum pool, rounded down to whole pages as in INIT.
WINDOW = 8 * 1024 * 1024
TABLES = 16 * 1024
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))


def pool_max():
    source = Path(REPO, "src/dos/rdcuinit.inc").read_text(encoding="ascii")
    match = re.search(r"^RDCU_POOL_MAX\s+equ\s+([0-9]+)\s*(?:;|$)", source, re.M)
    if not match:
        # The bound is generated into rdcuikey.inc (record 0050) and rdcuinit.inc names it.
        named = re.search(r"^RDCU_POOL_MAX\s+equ\s+(RDCU_INI_DOSPOOLKB_MAX)\s*(?:;|$)", source, re.M)
        keys = Path(REPO, "src/dos/rdcuikey.inc").read_text(encoding="ascii")
        match = named and re.search(r"^RDCU_INI_DOSPOOLKB_MAX\s+equ\s+([0-9]+)\s*(?:;|$)", keys, re.M)
    if not match:
        sys.exit("audsize: cannot read RDCU_POOL_MAX from rdcuinit.inc or rdcuikey.inc")
    return int(match.group(1)) & ~3


POOL_KB = pool_max()
LIMIT_IMAGE = WINDOW - TABLES - POOL_KB * 1024


def say(s):
    print(s)


def run(cmd, log_path):
    with open(log_path, "wb") as log:
        p = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT)
    with open(log_path, "rb") as log:
        return p.returncode, log.read().decode("latin-1")


def find_watcom(arg):
    for cand in ([arg] if arg else []) + [rdcukit.watcom()]:
        if not cand:
            continue
        for sub in ("binnt64", "binnt"):
            d = os.path.join(cand, sub)
            if os.path.isfile(os.path.join(d, "wcc386.exe")):
                return os.path.abspath(cand), d
    return None, None


def find_checkout(arg, env, marker, rel):
    for cand in ([arg] if arg else []) + [os.environ.get(env), os.path.join(REPO, rel)]:
        if cand and os.path.exists(os.path.join(cand, marker)):
            return os.path.abspath(cand)
    return None


def class_commit(path=None):
    name = path or os.path.join(REPO, "src", "dos", "class.commit")
    try:
        with open(name, "r", encoding="ascii") as f:
            pins = [l.strip() for l in f if l.strip() and not l.strip().startswith("#")]
    except (OSError, UnicodeDecodeError) as error:
        sys.exit("%s cannot be read as a pin file: %s" % (name, error))
    if len(pins) != 1 or len(pins[0]) != 40 or pins[0].strip("0123456789abcdef"):
        sys.exit("%s holds no single 40-digit commit." % name)
    return pins[0]


def git_head(path):
    try:
        p = subprocess.run(["git", "rev-parse", "HEAD"], cwd=path,
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        return p.stdout.decode("ascii").strip() if p.returncode == 0 else None
    except OSError:
        return None


def parse_segments(text):
    """The map's segment table: {segment: (class, size)}."""
    segs = {}
    for line in text.splitlines():
        m = re.match(r"^(\w+)\s+(\w+)\s+(\w+)\s+[0-9A-Fa-f]{8}\s+([0-9A-Fa-f]{8})\s*$", line)
        if m and m.group(2) in ("CODE", "DATA", "BSS"):
            segs[m.group(1)] = (m.group(2), int(m.group(4), 16))
    return segs


def parse_undefined(text):
    return sorted(set(re.findall(r"Error! E2028: (\S+) is an undefined reference", text)))


def compile_folder(wcc, work, tag, folder, includes, extra=None, drop=()):
    """Compile folder's .c files into work/tag; extra is (source, objname) and
    drop names files of folder left out (the altered copies' use)."""
    out = os.path.join(work, tag)
    os.makedirs(out, exist_ok=True)
    objs = []
    tasks = [(os.path.join(folder, n), n[:-2] + ".obj") for n in sorted(os.listdir(folder))
             if n.endswith(".c") and n not in drop]
    if extra:
        tasks.append(extra)
    for src, objn in tasks:
        obj = os.path.join(out, objn)
        rc, log = run([wcc] + CF + includes + ["-fo=%s" % obj, src],
                      obj[:-4] + ".clog")
        if rc != 0:
            raise RuntimeError("wcc386 %s: exit %d; %s" % (os.path.basename(src), rc,
                                                          obj[:-4] + ".clog"))
        objs.append(obj)
    return objs


def read_link(rc, log, mappath, tag):
    """The measurement of one link, or RuntimeError if it is not one that can be
    read: the only diagnostics allowed are the undefined references (and the
    missing stack's warning), the exit must be 0 or 1, and the map must carry a
    segment of every class and its statistics. Held at every commit."""
    if rc not in (0, 1):
        raise RuntimeError("the link of %s ended with exit %d" % (tag, rc))
    for line in log.splitlines():
        line = line.strip()
        if not line.startswith(("Error!", "Warning!", "Fatal!")):
            continue
        if re.match(r"^Error! E2028: \S+ is an undefined reference$", line):
            continue
        if line == "Warning! W1014: stack segment not found":
            continue
        raise RuntimeError("the link of %s reported %r" % (tag, line))
    undef = parse_undefined(log)
    if rc == 1 and not undef:
        raise RuntimeError("the link of %s failed (exit 1) with no undefined reference"
                           % tag)
    if rc == 0 and undef:
        raise RuntimeError("the link of %s ended 0 but leaves %s undefined"
                           % (tag, ", ".join(undef)))
    if not os.path.isfile(mappath):
        raise RuntimeError("the link of %s wrote no map (exit %d)" % (tag, rc))
    with open(mappath, "r", encoding="latin-1") as f:
        text = f.read()
    if not text:
        raise RuntimeError("the link of %s wrote an empty map (exit %d)" % (tag, rc))
    segs = parse_segments(text)
    missing = [c for c in ("CODE", "DATA", "BSS")
               if not any(cls == c for cls, _n in segs.values())]
    if missing:
        raise RuntimeError("the map of %s has no %s segment (exit %d)"
                           % (tag, ", ".join(missing), rc))
    if "Linker Statistics" not in text or not re.search(r"^Memory size:", text, re.M):
        raise RuntimeError("the map of %s stops before its statistics (exit %d)"
                           % (tag, rc))
    sizes = {"code": 0, "data": 0, "bss": 0}
    for seg, (cls, n) in segs.items():
        sizes[cls.lower()] += n
    helpers = [n for n in undef if n.startswith("__")]
    services = [n for n in undef if not n.startswith("__")]
    return sizes, helpers, services, segs


def link_and_read(linker, work, tag, objs):
    """Link objs and read the link; linker is the command list that runs wlink.
    A map left by an earlier link is removed first, so that a link that stops
    before writing one cannot be read as this measurement."""
    lnk = os.path.join(work, tag + ".lnk")
    mp = os.path.join(work, tag + ".map")
    if os.path.isfile(mp):
        os.remove(mp)
    with open(lnk, "w", encoding="ascii", newline="\r\n") as f:
        f.write("\n".join(LINK) + "\n")
        f.write("name %s\n" % os.path.join(work, tag + ".bin"))
        f.write("option map=%s\n" % mp)
        for o in objs:
            f.write("file %s\n" % o)
    rc, log = run(linker + ["@%s" % lnk], os.path.join(work, tag + ".log"))
    return read_link(rc, log, mp, tag)


def self_checks(work):
    """The reader's own refusals, each of which must be refused: a failed link
    with only a map's header, a link with an error other than an undefined
    reference, and a failed link that leaves an earlier link's complete map at
    its path. Returns (refused, total)."""
    d = os.path.join(work, "selfcheck")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    full = os.path.join(d, "full.map")
    with open(full, "w", encoding="ascii", newline="\r\n") as f:
        f.write("Segment                Class          Group          Address         Size\n"
                "=======                =====          =====          =======         ====\n"
                "_TEXT                  CODE           AUTO           80004000        00000010\n"
                "CONST                  DATA           DGROUP         80004010        00000004\n"
                "_BSS                   BSS            DGROUP         80004014        00000008\n\n"
                "                        +-----------------------+\n"
                "                        |   Linker Statistics   |\n"
                "                        +-----------------------+\n\n"
                "Memory size:  0000001c\n")
    header = os.path.join(d, "header.map")
    with open(header, "w", encoding="ascii", newline="\r\n") as f:
        f.write("Open Watcom Linker Version 2.0 beta\n\n"
                "                        +-----------------------+\n"
                "                        |   Linker Statistics   |\n"
                "                        +-----------------------+\n\n"
                "Memory size:  00000000\n")
    refused = total = 0
    undef = "Error! E2028: __I8LS is an undefined reference\n"
    cases = [
        ("a header-only map at exit 1", 1, undef, header),
        ("an error other than an undefined reference", 1,
         "Error! E3001: cannot open file foo.obj\n" + undef, full),
    ]
    for name, rc, log, mp in cases:
        total += 1
        try:
            read_link(rc, log, mp, "selfcheck")
        except RuntimeError:
            refused += 1
        else:
            say("self-check: %s was read as a measurement" % name)
    # A complete map left at the path by an earlier link. The fake linker exits
    # 1 if the map is gone (the removal worked), as a link that writes no map
    # does, and 0 if it is still there, as wlink exits when it reads one.
    stale = os.path.join(d, "stale.map")
    shutil.copyfile(full, stale)
    lnk = os.path.join(d, "stale.lnk")
    with open(lnk, "w", encoding="ascii", newline="\r\n") as f:
        f.write("format raw bin\n")
    code = ("import os, sys\n"
            "sys.exit(0 if os.path.exists(%r) else 1)\n" % stale)
    total += 1
    try:
        link_and_read([sys.executable, "-c", code], d, "stale", [])
    except RuntimeError:
        refused += 1
    else:
        say("self-check: a stale map was read as a measurement")
    return refused, total


def measure(wcc, wlink, work, tag, folders):
    """folders: [(name, dir, includes, extra, drop)]; returns the measurement."""
    objs = []
    counts = {}
    for name, folder, includes, extra, drop in folders:
        got = compile_folder(wcc, work, tag, folder, includes, extra, drop)
        counts[name] = (len([n for n in os.listdir(folder)
                             if n.endswith(".c") and n not in drop])
                        + (0 if extra is None else 1))
        objs += got
    sizes, helpers, services, segs = link_and_read([wlink], work, tag, objs)
    return {"counts": counts, "sizes": sizes, "helpers": helpers,
            "services": services, "segs": segs}


def service_defined(classdir, name):
    """Whether the class adapter the image builds defines name (the compiler's
    trailing underscore taken off)."""
    base = name[:-1] if name.endswith("_") else name
    pat = re.compile(r"^\w[\w \*]*\b%s\s*\(" % re.escape(base))
    for owner, rel in ADAPTER:
        try:
            with open(os.path.join(REPO if owner == "dos" else classdir, rel), "r", encoding="latin-1") as f:
                if any(pat.match(line) for line in f):
                    return True
        except OSError:
            pass
    return False


def check(m, classdir, exact, reference=None):
    """Hold exact readings to the record, or an altered copy to its baseline."""
    want = reference or {"counts": MODULES, "helpers": HELPERS,
                         "services": SERVICES, "sizes": TOTALS}
    bad = []
    if exact:
        for k in ("audio", "midi"):
            if m["counts"].get(k) != want["counts"][k]:
                bad.append("%s has %d modules, not the recorded %d"
                           % (k, m["counts"].get(k), want["counts"][k]))
    unknown = [h for h in m["helpers"] if h not in HELPERS]
    if unknown:
        bad.append("the helpers called are not the image's own: %s" % ", ".join(unknown))
    if exact and m["helpers"] != want["helpers"]:
        bad.append("the helpers called are %s, not the recorded %s"
                   % (", ".join(m["helpers"]) or "none", ", ".join(want["helpers"])))
    if exact and m["services"] != want["services"]:
        extra = [s for s in m["services"] if s not in want["services"]]
        gone = [s for s in want["services"] if s not in m["services"]]
        bad.append("the services undefined are not the recorded %d (%s%s)"
                   % (len(want["services"]),
                      "new: " + ", ".join(extra) if extra else "",
                      "; gone: " + ", ".join(gone) if gone else ""))
    for s in m["services"]:
        if not service_defined(classdir, s):
            bad.append("%s is not defined in the class adapter the image builds" % s)
    if exact:
        for k in ("code", "data", "bss"):
            if m["sizes"][k] != want["sizes"][k]:
                bad.append("%s is %d bytes, not the recorded %d"
                           % (k, m["sizes"][k], want["sizes"][k]))
    total = m["sizes"]["code"] + m["sizes"]["data"] + m["sizes"]["bss"]
    if total > LIMIT_IMAGE:
        bad.append("the addition of %d bytes alone fills the largest pool's spare %d"
                   % (total, LIMIT_IMAGE))
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--class", dest="classdir", default="")
    ap.add_argument("--core", dest="coredir", default="")
    ap.add_argument("--watcom", default="")
    ap.add_argument("--work", default="")
    ap.add_argument("--alters", action="store_true")
    ap.add_argument("--show", action="store_true")
    ap.add_argument("--image", action="append", type=Path, default=[],
                    help="read a linked RDCUCORE.BIN at the current core and class pins")
    a = ap.parse_args()

    wroot, wbin = find_watcom(a.watcom)
    cdir = find_checkout(a.classdir, "RDCU_CLASS", os.path.join("src", "class", "audio"),
                         os.path.join("..", "rdc-usb-function-drivers"))
    core = find_checkout(a.coredir, "RDCU_CORE", os.path.join("src", "include", "rdcutypes.h"),
                         os.path.join("..", "rdc-usb-core"))
    if not wroot:
        say("audsize: no Open Watcom 2 tree (--watcom, WATCOM, or tools/watcom)")
        return 1
    if not cdir:
        say("audsize: no rdc-usb-function-drivers checkout (--class or RDCU_CLASS)")
        return 1
    if not core:
        say("audsize: no rdc-usb-core checkout with src/include/rdcutypes.h "
            "(--core or RDCU_CORE), needed by the MIDI core's headers")
        return 1
    audio = os.path.join(cdir, "src", "class", "audio")
    midi = os.path.join(cdir, "src", "class", "midi")
    work = os.path.abspath(a.work or os.path.join(REPO, "obj", "audsize"))
    os.makedirs(work, exist_ok=True)
    wcc = os.path.join(wbin, "wcc386.exe")
    wlink = os.path.join(wbin, "wlink.exe")

    head = git_head(cdir)
    exact = head == RECORDED_CLASS
    want = class_commit()
    say("class: %s at %s" % (cdir, head or "unknown"))
    core_pin = class_commit(os.path.join(REPO, "src", "dos", "core.commit"))
    say("the image's class pin: %s" % want)
    say("the image's core pin: %s" % core_pin)
    if not exact:
        say("audsize: the numbers are recorded at %s; only the ceilings are held here"
            % RECORDED_CLASS)
    say("watcom: %s" % wroot)

    shared = ["-i=%s" % os.path.join(cdir, "src", "include"),
              "-i=%s" % os.path.join(cdir, "src", "common"),
              "-i=%s" % os.path.join(REPO, "src", "adapt"),
              "-i=%s" % os.path.join(core, "src", "include")]
    # rdcuauwa.h supplies static feedback helpers; each audio unit uses a subset.
    # The composite audio function also declares its MIDI children.
    inc_audio = ["-i=%s" % audio, "-i=%s" % midi, "-wcd=202"] + shared
    inc_midi = ["-i=%s" % midi] + shared
    # The WDM host glues are front ends, outside this DOS core measurement.
    audio_drop = ("rdcuauwg.c",)
    folders = [("audio", audio, inc_audio, None, audio_drop),
               ("midi", midi, inc_midi, None, ("rdcumdwg.c",))]

    bad = 0
    try:
        both = measure(wcc, wlink, work, "both", folders)
        # The folders' own shares by the difference of two links. A link of the
        # MIDI objects alone is not made: wlink ends it with an access violation
        # (exit C0000005h) and writes an empty map.
        aonly = measure(wcc, wlink, work, "audio", folders[:1])
    except RuntimeError as e:
        say("FAIL %s" % e)
        return 1
    refused, total = self_checks(work)
    say("self-checks: %d of %d refused" % (refused, total))
    bad += total - refused
    say("audio: %d modules, midi: %d modules" % (both["counts"]["audio"], both["counts"]["midi"]))
    for k in ("code", "data", "bss"):
        say("audio: %s %d; midi: %s %d (by difference)"
            % (k, aonly["sizes"][k], k, both["sizes"][k] - aonly["sizes"][k]))
    s = both["sizes"]
    total = s["code"] + s["data"] + s["bss"]
    say("both: code %d, data %d, bss %d, total %d (segments: %s)"
        % (s["code"], s["data"], s["bss"], total,
           ", ".join("%s %d" % (k, v) for k, (c, v) in sorted(both["segs"].items()))))
    say("services: %d, helpers: %s" % (len(both["services"]), ", ".join(both["helpers"])))
    if a.show:
        say("services: %s" % ", ".join(both["services"]))
    fails = check(both, cdir, exact)
    bad += len(fails)

    # The window's arithmetic: the addition against the largest pool's spare.
    say("the largest pool leaves the image %d bytes of the %d KB window" % (LIMIT_IMAGE, WINDOW // 1024))
    say("the addition leaves %d bytes of that spare for the image's own code, data and BSS"
        % (LIMIT_IMAGE - total))
    pins = bytes.fromhex(core_pin + want)
    for path in a.image:
        image = path.read_bytes()
        base = int.from_bytes(image[4:8], "little")
        file_end = int.from_bytes(image[8:12], "little")
        mapped = int.from_bytes(image[12:16], "little") - base
        if (image[:4] != b"RDCI" or base != 0x80004000 or
                image[56:96] != pins or file_end - base != len(image) or mapped < len(image)):
            say("FAIL %s: invalid image header or pins differ" % path)
            bad += 1
            continue
        used = ((mapped + TABLES + 4095) & ~4095) // 1024
        left = WINDOW // 1024 - POOL_KB - used
        say("%s: %d mapped bytes, %d KB with tables; %d KB left at RDCU_POOL_MAX=%d KB"
            % (path, mapped, used, left, POOL_KB))
        if left < 0:
            bad += 1
    for msg in fails:
        say("FAIL %s" % msg)

    if a.alters:
        alter = os.path.join(work, "alter")
        shutil.rmtree(alter, ignore_errors=True)
        os.makedirs(alter, exist_ok=True)
        base = os.path.join(audio, "rdcuaura.c")
        with open(base, "r", encoding="latin-1") as f:
            text = f.read()
        alters = [
            ("service", "\nextern void RdcuHostUnknown(void);\n"
                        "void RdcuUacRateAlter(void) { RdcuHostUnknown(); }\n"),
            ("helper", "\ndouble RdcuUacRateAlter(unsigned long long x) { return (double)x; }\n"),
            ("data", "\nconst unsigned char RdcuUacRatePad[64] = { 1 };\n"),
        ]
        caught = 0
        for name, add in alters:
            d = os.path.join(alter, name)
            os.makedirs(d, exist_ok=True)
            src = os.path.join(d, "rdcuaura.c")
            with open(src, "w", encoding="ascii", newline="\r\n") as f:
                f.write(text + add)
            fs = [("audio", audio, inc_audio, (src, "rdcuaura.obj"), audio_drop + ("rdcuaura.c",)),
                  folders[1]]
            m = measure(wcc, wlink, work, "alter_" + name, fs)
            fails = check(m, cdir, True, reference=both)
            if fails:
                caught += 1
                say("alter %s: refused (%s)" % (name, fails[0]))
            else:
                say("alter %s: NOT REFUSED" % name)
                bad += 1
        # a module left out: the count and the totals differ
        fs = [("audio", audio, inc_audio, None, audio_drop + ("rdcuauvq.c",)), folders[1]]
        m = measure(wcc, wlink, work, "alter_module", fs)
        fails = check(m, cdir, True, reference=both)
        if fails:
            caught += 1
            say("alter module: refused (%s)" % fails[0])
        else:
            say("alter module: NOT REFUSED")
            bad += 1
        say("alters: %d of 4 refused" % caught)

    if bad:
        say("audsize: %d failure(s)" % bad)
        return 1
    say("audsize: 0 failures")
    return 0


if __name__ == "__main__":
    sys.exit(main())
