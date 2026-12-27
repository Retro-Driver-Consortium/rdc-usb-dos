#!/usr/bin/env python3
"""nodevrun.py - the DOS sound test and the DOS tool's camera view with no such device,
and the mixer settings file's path, in QEMU (design record 0035, sections 13.6 and 13.8;
design record 0036, section 11.7).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside this file): a
qcow2 overlay over an installed DOS guest's disk image (only read), RDCUDOS.SYS, RDCUCORE.BIN,
RDCUTRDO.EXE, RDCUATST.EXE, FNCALL.COM (assembled here) and RDCUSND.VOL written into it, QEMU
headless with one controller and a usb-kbd. The driver's DEVICE= line is --device, a path with
no drive and no root by default. The batch creates a fresh directory for its output and makes
it current before anything asks for the path. Each program's output goes to a file of its own
and its exit code to EL.TXT; the files are read back from the overlay after QEMU has ended
and judged here.

    python nodevrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--device 'RDCU\\RDCUDOS.SYS'] [--hc uhci|ohci|ehci|xhci] [--mem raw|vcpi] [--qemu EXE]
        [--port N] [--nasm EXE] [--cpu MODEL]

Not read here: anything that needs a sound device or a camera. Python 3 with pyfatfs.
"""

import argparse
import json
import os
import rdcukit
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
if "--self-test" in sys.argv:
    try:
        import pyfatfs.PyFatFS  # noqa: F401
    except ModuleNotFoundError:
        # a build needs no FAT library; the self-test opens no disk image
        from types import ModuleType
        sys.modules["pyfatfs"] = ModuleType("pyfatfs")
        fat = sys.modules["pyfatfs.PyFatFS"] = ModuleType("pyfatfs.PyFatFS")
        fat.PyFatFS = None
from hostrun import Qmp, SYSTEMS, config_sys, autoexec, make_disk, put_files, get_file, fresh_run_dir  # noqa: E402
from hostrun import _overlay_fs, screen_text  # noqa: E402
from fnrun import fncall_blocks  # noqa: E402

DONE = "NODEV-RUN-DONE"
PROBE_DIR = "/NODEV"
PROBE_CWD = "C:" + PROBE_DIR.replace("/", "\\")
NOCAM = "No USB camera is present."
NOSND = "No USB sound device is present."
TREE_ROW = re.compile(r"^\[ *\d+\] +Port \d+: \[Keyboard\] [0-9A-F]{4}:[0-9A-F]{4}\b", re.M)
TOOL_USAGE = "RDCUTRDO [/T] [/D id] [/E id | /E d:] [/L] [/X] [/P] [/U] [/H] [/I] [/B] [/C [mode file]] [/?]"
SOUND_USAGE = "  RDCUATST /?                       show this help"
NOHOST = "No Thunderbolt or USB4 host interface is served (none found, or /NOTB)."
LOG_SECTION = "RDCUSND.VOL: a section this file does not use, passed over: [nodevrun]"
DOS_COMPONENT = r"[A-Z0-9!#$%&'()@^_`{}~-]{1,8}(?:\.[A-Z0-9!#$%&'()@^_`{}~-]{1,3})?"
DEVICE_PATH = re.compile(r"(?:C:)?\\?(?:(" + DOS_COMPONENT + r")\\)?RDCUDOS\.SYS", re.I | re.ASCII)
DOS_RESERVED = re.compile(r"CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]", re.I)
PATH_REQUEST = [0x56, 2, 0, 0, 0x80]
PATH_DUMP = 144
VOL = b"; nodevrun.py\r\n[nodevrun]\r\nvalue=1\r\n"
# (the output's file, the command, its exit code, a line it must print or None)
STEPS = [
    ("CLIST", "RDCUTRDO.EXE /C", 0, NOCAM),
    ("CSAVE", rf"RDCUTRDO.EXE /C 0 {PROBE_CWD}\FRAME.BMP", 3, NOCAM),
    ("CBAD", "RDCUTRDO.EXE /C 0", 1, TOOL_USAGE),
    ("CMODE", rf"RDCUTRDO.EXE /C 70000 {PROBE_CWD}\FRAME.BMP", 1, TOOL_USAGE),
    ("CHELP", "RDCUTRDO.EXE /?", 1, "  /C [mode file]  List USB cameras or save one frame"),
    ("BEAT", "RDCUTRDO.EXE /B", 3, NOHOST),
    ("TREE", "RDCUTRDO.EXE /T", 0, "USB tree (device id in brackets)"),
    ("ALIST", "RDCUATST.EXE", 0, NOSND),
    ("AMIX", "RDCUATST.EXE MIX", 1, NOSND),
    ("APLAY", rf"RDCUATST.EXE PLAY {PROBE_CWD}\NONE.WAV", 1, NOSND),
    ("AREC", rf"RDCUATST.EXE REC {PROBE_CWD}\REC.WAV", 1, NOSND),
    ("ABAD", "RDCUATST.EXE NONSENSE", 1, SOUND_USAGE),
    ("AHELP", "RDCUATST.EXE /?", 0, "  RDCUATST LOG                      show the driver log"),
    ("ALOG", "RDCUATST.EXE LOG", 0, LOG_SECTION),
    ("PATH", "FNCALL.COM 56 2 0 0 80", 0, "FNCALL: done"),
]
OUTPUTS = [name + ".TXT" for name in [s[0] for s in STEPS] + ["EL", "CWD"]]
HC = {"uhci": ["piix3-usb-uhci,id=hc0"], "ohci": ["pci-ohci,id=hc0"], "xhci": ["qemu-xhci,id=hc0"],
      "ehci": ["usb-ehci,id=hc0"]}


def batch(system):
    lines = ["C:", f"MD {PROBE_CWD}", f"CD {PROBE_CWD}", rf"CD > {PROBE_CWD}\CWD.TXT"]
    for name, command, _, _ in STEPS:
        lines.append(rf"C:\RDCU\{command} > {PROBE_CWD}\{name}.TXT")
        # every exit code the programs give, one line of EL.TXT a step
        lines += [rf"IF ERRORLEVEL {k} IF NOT ERRORLEVEL {k + 1} ECHO {name} {k}>> {PROBE_CWD}\EL.TXT"
                  for k in range(6)]
    return autoexec(system) + "\r\n".join(lines + ["ECHO " + DONE]) + "\r\n"


def device_folder(device):
    """Return the overlay directory for a path the boot volume can supply."""
    match = DEVICE_PATH.fullmatch(device)
    if not match or (match[1] and DOS_RESERVED.fullmatch(match[1].split(".")[0])):
        raise ValueError("--device must name RDCUDOS.SYS on C: with at most one DOS 8.3 directory")
    folder = "/" + match[1].upper() if match[1] else "/"
    if folder == PROBE_DIR:
        raise ValueError("--device directory is reserved for probe output")
    return folder


def expected_path(device):
    folder = device_folder(device).replace("/", "\\")
    return "C:" + folder.rstrip("\\") + "\\RDCUSND.VOL"


def judge(files, device, names):
    """the failures in the files read back and in the names the probe directory holds, a list of texts"""
    bad = []
    if files.get("CWD", "").strip().upper() != PROBE_CWD:
        bad.append("CWD: expected " + PROBE_CWD)
    codes = {}
    for line in files.get("EL", "").splitlines():
        m = re.match(r"^(\w+) (\d+)\s*$", line)
        if m:
            codes.setdefault(m[1], []).append(int(m[2]))
    for name, command, code, want in STEPS:
        text = files.get(name)
        if text is None:
            bad.append("%s: no output file" % name)
            continue
        if codes.get(name) != [code]:
            bad.append("%s: %s: exit code %s, not %d" % (name, command, codes.get(name), code))
        if want is not None and want not in [r.rstrip() for r in text.splitlines()]:
            bad.append("%s: %s: no line '%s'" % (name, command, want.strip()))
        if not text.strip():
            bad.append("%s: %s: nothing printed" % (name, command))
    for name in ("CBAD", "CMODE"):
        if NOCAM in files.get(name, ""):
            bad.append("%s: a wrong command line looked for a camera" % name)
    tree = files.get("TREE", "")
    if not TREE_ROW.search(tree):
        bad.append("TREE: the keyboard is not in the tree")
    # no frame, recording or staging file may be left where there is no device
    for name in sorted({n.upper() for n in names} - set(OUTPUTS)):
        bad.append("%s was left in %s" % (name, PROBE_CWD))
    lines = [r.rstrip() for r in files.get("PATH", "").splitlines()]
    calls = fncall_blocks(lines)
    if len(calls) != 1:
        bad.append("PATH: no answer of the settings path call")
    elif calls[0][:5] != PATH_REQUEST:
        bad.append("PATH: wrong settings path request")
    else:
        _, _, _, _, _, ax, status, retlen, data = calls[0]
        # FNCALL prints 32 bytes per row, including the 16-byte guard.
        rows = [line for line in lines if line.startswith("  ")]
        layout = [r"  %04X:(?: [0-9A-F]{2}){%d}" % (i, min(32, PATH_DUMP - i))
                  for i in range(0, PATH_DUMP, 32)]
        if (len(data) != PATH_DUMP or len(rows) != len(layout) or
                not all(re.fullmatch(pattern, row) for pattern, row in zip(layout, rows))):
            bad.append("PATH: incomplete or misaligned reply dump")
        else:
            want = expected_path(device)
            reply = want.encode("ascii") + b"\0"
            if ax or status or retlen != len(reply) or bytes(data[:len(reply)]).upper() != reply.upper():
                bad.append("PATH: AX %04X status %04X, %d bytes, expected '%s'" % (ax, status, retlen, want))
            if any(b != 0xA5 for b in data[len(reply):]):
                bad.append("PATH: bytes written past the answer")
    return bad


def judge_output(disk, res, device):
    _, fs = _overlay_fs(disk, True)
    try:
        res["names"] = fs.listdir(PROBE_DIR) if fs.exists(PROBE_DIR) else []
    finally:
        fs.close()
    res["failures"] += judge(res["files"], device, res["names"])


def self_test():
    """the judge refuses each answer a defect would give"""
    head = "FN 0056 00000002 00000000 00000000 00000080: AX=0000 status=0000 retlen=%08X"

    def path_text(path):
        data = path.encode("ascii") + b"\0"
        data += b"\xA5" * (144 - len(data))
        return "\r\n".join([head % (len(path) + 1)] + ["  %04X: %s" % (i, " ".join("%02X" % b for b in data[i:i + 32]))
                                                      for i in range(0, 144, 32)] + ["FNCALL: done"])

    good = {
        "CWD": PROBE_CWD + "\r\n",
        "CLIST": "No USB camera is present.",
        "CSAVE": "No USB camera is present.",
        "CBAD": "RDCUTRDO [/T] [/D id] [/E id | /E d:] [/L] [/X] [/P] [/U] [/H] [/I] [/B] [/C [mode file]] [/?]",
        "CMODE": "RDCUTRDO [/T] [/D id] [/E id | /E d:] [/L] [/X] [/P] [/U] [/H] [/I] [/B] [/C [mode file]] [/?]",
        "CHELP": "  /C [mode file]  List USB cameras or save one frame",
        "BEAT": "No Thunderbolt or USB4 host interface is served (none found, or /NOTB).",
        "TREE": "USB tree (device id in brackets)\n[  1]       Port 1: [Keyboard] 0627:0001 QEMU QEMU USB Keyboard (FS)",
        "ALIST": "No USB sound device is present.",
        "AMIX": "No USB sound device is present.",
        "APLAY": "No USB sound device is present.",
        "AREC": "No USB sound device is present.",
        "ABAD": "  RDCUATST /?                       show this help",
        "AHELP": "  RDCUATST LOG                      show the driver log",
        "ALOG": "RDCUSND.VOL: a section this file does not use, passed over: [nodevrun]",
        "PATH": """FN 0056 00000002 00000000 00000000 00000080: AX=0000 status=0000 retlen=00000014
  0000: 43 3A 5C 52 44 43 55 5C 52 44 43 55 53 4E 44 2E 56 4F 4C 00 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5
  0020: A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5
  0040: A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5
  0060: A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5
  0080: A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5
FNCALL: done""",
        "EL": """CLIST 0
CSAVE 3
CBAD 1
CMODE 1
CHELP 1
BEAT 3
TREE 0
ALIST 0
AMIX 1
APLAY 1
AREC 1
ABAD 1
AHELP 0
ALOG 0
PATH 0""",
    }
    dev = "RDCU\\RDCUDOS.SYS"
    cases = [("good", {}, dev, [], True), ("root", {"PATH": path_text("C:\\RDCUSND.VOL")}, "RDCUDOS.SYS", [], True),
             ("drive alone", {"PATH": path_text("C:\\RDCUSND.VOL")}, "C:RDCUDOS.SYS", [], True),
             ("the path as the line has it", {"PATH": path_text("RDCU\\RDCUSND.VOL")}, dev, [], False),
             ("no path", {"PATH": path_text("")}, dev, [], False),
             ("wrong current directory", {"CWD": r"C:\RDCU"}, dev, [], False),
             ("an exit code", {"EL": good["EL"].replace("CSAVE 3", "CSAVE 0")}, dev, [], False),
             ("a step missing", {"EL": good["EL"].replace("ALIST 0", "")}, dev, [], False),
             ("a camera looked for", {"CBAD": NOCAM}, dev, [], False),
             ("no line", {"CLIST": "other"}, dev, [], False),
             ("the file not read", {"ALOG": "dos: log"}, dev, [], False),
             ("no keyboard", {"TREE": "USB"}, dev, [], False),
             ("a frame", {}, dev, ["FRAME.BMP"], False), ("a recording", {}, dev, ["REC.WAV"], False)]
    path = good["PATH"]
    header, first, *_ = path.splitlines()
    truncated = "  " + " ".join(first.split()[:21])  # offset and 20 bytes, ending with NUL
    cases += [
        ("wrong function", {"PATH": path.replace("FN 0056", "FN 0055")}, dev, [], False),
        ("wrong subfunction", {"PATH": path.replace("0056 00000002", "0056 00000001")}, dev, [], False),
        ("wrong offset", {"PATH": path.replace("  0020:", "  0030:")}, dev, [], False),
        ("short dump", {"PATH": "\n".join([header, truncated, "FNCALL: done"])}, dev, [], False),
        ("overwritten guard", {"PATH": path.replace("  0080: A5", "  0080: 00")}, dev, [], False),
        ("old help status", {"EL": good["EL"].replace("CHELP 1", "CHELP 0")}, dev, [], False),
        ("old bus status", {"EL": good["EL"].replace("BEAT 3", "BEAT 0")}, dev, [], False),
        ("no bus diagnostic", {"BEAT": "RDC USB Driver Status 0.1.0.0"}, dev, [], False),
        ("HID mouse", {"TREE": "USB tree (device id in brackets)\n"
                      "[  1]       Port 1: [HID] 0627:0001 QEMU QEMU USB Mouse (FS)"}, dev, [], False),
    ]
    for step in ("CBAD", "CMODE", "ABAD"):
        error = "RDCUDOS.SYS is not loaded." if step != "ABAD" else "RDCUATST: RDCUDOS.SYS is not loaded."
        cases.append((step + " discovery error", {step: error}, dev, [], False))
    paths = {
        r"C:\USB\RDCUDOS.SYS": "/USB", r"usb\rdcudos.sys": "/USB",
        r"c:usb.123\rdcudos.sys": "/USB.123", r"\USB\RDCUDOS.SYS": "/USB",
        r"C:\RDCUDOS.SYS": "/", r"\RDCUDOS.SYS": "/",
        r"D:\USB\RDCUDOS.SYS": None, r"\\USB\RDCUDOS.SYS": None,
        r"USB\NEW\RDCUDOS.SYS": None, r"..\RDCUDOS.SYS": None,
        r"LONG-NAME\RDCUDOS.SYS": None, r"USB.LONG\RDCUDOS.SYS": None,
        r"CON\RDCUDOS.SYS": None, r"USB/RDCUDOS.SYS": None, r"USB\OTHER.SYS": None,
        r"C:\nodev\RDCUDOS.SYS": None,
    }
    wrong = []
    for what, change, device, extra, ok in cases:
        files = dict(good)
        files.update(change)
        if (not judge(files, device, OUTPUTS + extra)) != ok:
            wrong.append(what)
    for device, expected in paths.items():
        try:
            folder = device_folder(device)
        except ValueError:
            folder = None
        if folder != expected:
            wrong.append(device)
    # A valid nondefault directory must exist before its first file is staged.
    from unittest.mock import MagicMock, call, patch
    fs = MagicMock()
    fs.exists.return_value = False
    view = MagicMock()
    with patch("hostrun.disk_fmt", return_value="qcow2"), patch(
            "hostrun._overlay_fs", return_value=(view, fs)):
        folder = device_folder(r"C:\USB\RDCUDOS.SYS")
        driver = folder + "/RDCUDOS.SYS"
        put_files("disk.qcow2", {driver: b"driver"}, overlay_dirs=(folder,))
    if fs.method_calls[:6] != [call.exists("/RDCU"), call.makedir("/RDCU"),
                               call.exists("/USB"), call.makedir("/USB"),
                               call.exists(driver), call.openbin(driver, "w")]:
        wrong.append("stage the nondefault directory")
    # Use the live entry point so dropping the output judge leaves the staged file undetected.
    from contextlib import redirect_stdout
    from inspect import getsource
    from io import StringIO
    from pathlib import Path
    from tempfile import TemporaryDirectory

    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        for name in ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUTRDO.EXE", "RDCUATST.EXE", "FNCALL.COM"):
            (root / name).touch()
        probe = root / PROBE_DIR.lstrip("/")

        def staged_guest(a, run, res):
            probe.mkdir(exist_ok=True)
            for name, content in good.items():
                (probe / (name + ".TXT")).write_bytes(content.encode("ascii"))
            (probe / "RDCU0000.TMP").touch()

        fs.exists.side_effect = lambda path: (root / path.lstrip("/")).is_dir()
        fs.listdir.side_effect = lambda path: os.listdir(root / path.lstrip("/"))
        argv = ["nodevrun.py", "--base", "base.img", "--system", "msdos622",
                "--driver", tmp, "--run", tmp, "--nasm", "nasm"]
        with patch.object(sys, "argv", argv), patch.object(subprocess, "check_call"), redirect_stdout(StringIO()):
            with patch.multiple(sys.modules[__name__], fresh_run_dir=lambda *args: tmp,
                                make_disk=MagicMock(), put_files=MagicMock(), guest=staged_guest,
                                get_file=lambda disk, path: (root / path.lstrip("/")).read_bytes(),
                                _overlay_fs=MagicMock(return_value=(view, fs))):
                altered = dict(globals())
                source = getsource(main)
                call = "        judge_output(disk, res, a.device)"
                exec(source.replace(call, "        pass"), altered)
                for entry, failures in ((main, ["RDCU0000.TMP was left in " + PROBE_CWD]),
                                        (altered["main"], [])):
                    status = entry()
                    result = json.loads((root / "result.json").read_text(encoding="ascii"))
                    if status != bool(failures) or result["failures"] != failures:
                        wrong.append("stage listing" if failures else "altered stage listing")
                    for path in probe.iterdir():
                        path.unlink()
                    probe.rmdir()
    for what in wrong:
        print("nodevrun self-test: wrong answer for: %s" % what)
    print("nodevrun self-test: %d cases, %d wrong" % (len(cases) + len(paths) + 3, len(wrong)))
    return 1 if wrong else 0


def guest(a, run, res):
    disk = os.path.join(run, "disk.qcow2")
    e9 = os.path.join(run, "e9.log")
    cmd = [a.qemu, "-machine", "pc,usb=off" + (",smm=off" if a.hc == "xhci" else ""), "-cpu", a.cpu, "-m", "32",
           "-vga", "std", "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
           "-drive", "file=%s,format=qcow2,if=none,id=hd0" % disk,
           "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0", "-debugcon", "file:%s" % e9,
           "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
    for d in HC[a.hc]:
        cmd += ["-device", d]
    cmd += ["-device", "usb-kbd,id=kbd,bus=hc0.0,port=1"]
    res["qemu_cmd"] = cmd
    q = None
    with open(os.path.join(run, "qemu.out.txt"), "wb") as out:
        proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT)
        try:
            q = Qmp(a.port)
            end = time.time() + a.wait
            done = False
            while time.time() < end and proc.poll() is None and not done:
                time.sleep(1)
                rows = screen_text(q, os.path.join(run, "s.vga"))
                res["screen"] = rows
                done = any(r.strip() == DONE for r in rows)
            if not done:
                res["failures"].append("the batch did not end within %d s" % a.wait)
        finally:
            if q:
                try:
                    q.cmd("quit")
                except (EOFError, OSError, RuntimeError):
                    pass
                q.close()
            try:
                proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=15)
    try:
        with open(e9, "rb") as f:
            res["log"] = f.read().decode("ascii", "replace")
    except OSError:
        res["log"] = ""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--self-test", action="store_true", help="the judge on written answers; no guest")
    ap.add_argument("--base")
    ap.add_argument("--system", choices=["msdos622", "fd14"])
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi"])
    ap.add_argument("--driver", help="the folder of RDCUDOS.SYS, RDCUCORE.BIN, RDCUTRDO.EXE and RDCUATST.EXE")
    ap.add_argument("--device", default="RDCU\\RDCUDOS.SYS", help="the path on the DEVICE= line")
    ap.add_argument("--run")
    ap.add_argument("--hc", default="uhci", choices=sorted(HC))
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4860)
    ap.add_argument("--nasm", default="")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--wait", type=int, default=600)
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if not (a.base and a.system and a.driver and a.run):
        ap.error("--base, --system, --driver and --run are required")
    try:
        folder = device_folder(a.device)
    except ValueError as exc:
        ap.error(str(exc))
    run = fresh_run_dir(a.run, [a.base, a.driver])
    res = {"system": a.system, "mem": a.mem, "hc": a.hc, "device": a.device, "failures": [], "files": {}}
    com = os.path.join(run, "FNCALL.COM")
    subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-I", os.path.join(REPO, "src", "include") + os.sep, "-o", com,
                           os.path.join(HERE, "fncall.asm")])
    disk = os.path.join(run, "disk.qcow2")
    make_disk(a.base, disk, a.qemu)
    # An inherited directory could contain files from before the probe.
    _, fs = _overlay_fs(disk, True)
    try:
        if fs.exists(PROBE_DIR):
            raise SystemExit(f"nodevrun.py: probe directory already exists: {PROBE_CWD}")
    finally:
        fs.close()
    old = "C:\\RDCU\\RDCUDOS.SYS"
    config = config_sys(a.system, a.mem)
    if config.count(old) != 1:
        raise SystemExit("nodevrun.py: one DEVICE= line expected")
    # the core and the settings file lie beside the driver, where the line says it is
    beside = folder.rstrip("/") + "/"
    files = {"/" + SYSTEMS[a.system]["config"]: config.replace(old, a.device).encode("ascii"),
             "/" + SYSTEMS[a.system]["autoexec"]: batch(a.system).encode("ascii"), beside + "RDCUSND.VOL": VOL}
    for destination, names in ((beside, ("RDCUDOS.SYS", "RDCUCORE.BIN")), ("/RDCU/", ("RDCUTRDO.EXE", "RDCUATST.EXE"))):
        for name in names:
            with open(os.path.join(a.driver, name), "rb") as f:
                files[destination + name] = f.read()
    with open(com, "rb") as f:
        files["/RDCU/FNCALL.COM"] = f.read()
    put_files(disk, files, overlay_dirs=(folder,) if folder != "/" else ())
    try:
        guest(a, run, res)
        for name in OUTPUTS:
            data = get_file(disk, f"{PROBE_DIR}/{name}")
            if data is not None:
                res["files"][name[:-4]] = data.decode("cp437")
        judge_output(disk, res, a.device)
    except Exception as e:
        res["failures"].append("%s: %s" % (type(e).__name__, e))
    with open(os.path.join(run, "result.json"), "w", encoding="ascii") as f:
        json.dump(res, f, indent=1)
    for f in res["failures"]:
        print("nodevrun: FAILED: " + f)
    print("nodevrun: %s %s %s %s: %s" % (a.system, a.mem, a.hc, a.device, "FAILED" if res["failures"] else "passed"))
    return 1 if res["failures"] else 0


if __name__ == "__main__":
    sys.exit(main())
