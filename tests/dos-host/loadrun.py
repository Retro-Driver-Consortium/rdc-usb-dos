#!/usr/bin/env python3
"""loadrun.py - RDCUCORE.BIN whole, cut short, too long, or on a broken FAT chain, loaded by
RDCUDOS.SYS in QEMU (design record 0002, section 4.38; issue 0014).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside this file): a
qcow2 overlay over an installed DOS guest's disk image (only read), RDCUDOS.SYS and the
case's RDCUCORE.BIN written into it, QEMU started headless with port E9h captured. Each case
of --cases is one start of the machine:

  whole      the image as built; the driver must be installed (its worker's lines on E9h)
  nohc       the image as built, no USB controller: "no USB controller started", "not installed"
  short1     its last byte cut off
  shortsec   its last 512 bytes (or less) cut off, to a multiple of 512
  short16k   cut to 32,768 bytes, a whole number of the shell's reads
  cut        cut to 39,936 bytes, what the issue's disk gave
  long1      one byte more than the header's length
  long16k    a whole number of the shell's reads, past the header's length
  hdr        its first 64 bytes only
  h-...      the header malformed, the rest as built: h-end0 (+8 the base), h-end64 (+8 the 64
             bytes read), h-end (+8 past +12), h-img (+12 below +8), h-ent (the second entry
             past the file's part), h-ent0 (the first entry 0), h-stk (the stack's top past
             the image), h-64 (a file of 64 bytes that declares 64)
  chain      the image as built, its 79th sector's cluster linked to one past the volume's
             end (the disk of the issue); DOS decides what a read of it gives

Every case but whole and nohc must reach the prompt with "RDCUCORE.BIN is invalid" (chain:
that, or "cannot read"; DOS's own prompt is answered with F, fail) and no exception reported. With
--old the driver is one without the check: what the machine did is kept and nothing is judged.
The overlay is deleted when the case ends. Every path is an argument.

    python loadrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--mem raw|vcpi] [--cases C,C...] [--old] [--quiet] [--qemu EXE] [--port N] [--wait S]
        [--cpu MODEL] [--hc uhci|ohci|ehci|xhci|xhci+uhci] [--unwind clean|kept]
        [--bios-usb-keyboard]

--unwind runs only the failed-INIT fixture built by boundrig.py. On a clean
single-controller leg with firmware USB keyboard support, --bios-usb-keyboard
runs a DOS command through a QEMU usb-kbd bound to a secondary display.
The clean fixture's HID event count must stay unchanged while DOS responds.
OHCI and xHCI keyboard legs also require a firmware protocol hand-back.
The UHCI leg checks keyboard recovery by observed input after cleanup.
The result records the core status and BIOS outcome even when firmware
ownership was absent.

--quiet puts /Q on the driver's line. result.json in the run's folder holds, per case, the
screen, the E9h lines of the shell and the failures. Python 3 with pyfatfs.
"""

import argparse
import json
import os
import re
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import boundrig  # noqa: E402
import hostrun  # noqa: E402
from hostrun import Qmp, SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files  # noqa: E402
from hostrun import screen_text, type_text, fresh_run_dir  # noqa: E402

CASES = ["whole", "nohc", "short1", "shortsec", "short16k", "cut", "long1", "long16k", "hdr", "chain",
         "h-end0", "h-end64", "h-end", "h-img", "h-ent", "h-ent0", "h-stk", "h-64"]


def header(core, at, v):
    return core[:at] + struct.pack("<I", v) + core[at + 4:]


def altered(case, core):
    n = len(core)
    base = 0x80004000
    end, img = struct.unpack("<II", core[8:16])
    up = (n + 0x3FFF) // 0x4000 * 0x4000
    return {"short1": core[:-1], "shortsec": core[:(n - 1) // 512 * 512], "short16k": core[:32768],
            "cut": core[:39936], "long1": core + b"\0", "long16k": core + bytes(up + 0x4000 - n),
            "hdr": core[:64],
            "h-end0": header(core, 8, base), "h-end64": header(core, 8, base + 64),
            "h-end": header(core, 8, img + 16), "h-img": header(core, 12, end - 16),
            "h-ent": header(core, 20, end), "h-ent0": header(core, 16, 0),
            "h-stk": header(core, 32, img + 16), "h-64": header(core, 8, base + 64)[:64]}.get(case, core)


def break_chain(disk):
    """the cluster of the file's 79th sector linked to one past the volume's last"""
    view, fs = hostrun._overlay_fs(disk, False)
    try:
        pf = fs.fs
        e = fs._get_dir_entry("/RDCU/RDCUCORE.BIN")
        chain = list(pf.get_cluster_chain(e.get_cluster()))
        per = pf.bytes_per_cluster
        k = (39936 + per - 1) // per - 1
        b = pf.bpb_header
        total = b["BPB_TotSec16"] or b["BPB_TotSec32"]
        past = (total - pf.first_data_sector) // b["BPB_SecPerClus"] + 2
        pf.fat[chain[k]] = past
        pf.flush_fat()
    finally:
        fs.close()
    view.commit(os.path.dirname(os.path.abspath(disk)))
    return {"kept_bytes": (k + 1) * per, "cluster": past, "next_was": chain[k + 1], "clusters": len(chain)}


CONTROLLERS = {"uhci": ("piix3-usb-uhci",), "ohci": ("pci-ohci",),
               "ehci": ("usb-ehci",), "xhci": ("qemu-xhci",),
               "xhci+uhci": ("qemu-xhci", "piix3-usb-uhci")}


BIOS_KBD_DISPLAY = "usbkeys"
BIOS_KBD_MARK = "rdcu bios key ok"


def usb_keyboard_check(q, vga):
    before = screen_text(q, vga)
    if not any(re.fullmatch(r"[A-Z]:\\[^>]*>", line.strip(), re.I) for line in before):
        return False, before
    for ch in "echo " + BIOS_KBD_MARK + "\n":
        for down in (True, False):
            event = {"type": "key", "data": {"down": down, "key": {
                "type": "qcode", "data": {" ": "spc", "\n": "ret"}.get(ch, ch)}}}
            q.cmd("input-send-event", device=BIOS_KBD_DISPLAY, events=[event])
            time.sleep(0.08)
    deadline = time.monotonic() + 5
    while True:
        rows = screen_text(q, vga)
        if any(line.strip().lower() == BIOS_KBD_MARK for line in rows):
            return True, rows
        if time.monotonic() >= deadline:
            return False, rows
        time.sleep(0.2)


def read_log(path):
    if os.path.exists(path):
        with open(path, encoding="ascii", errors="replace", newline="") as f:
            return f.read()
    return ""


def run_case(a, root, case, port):
    d = os.path.join(root, case)
    os.makedirs(d)
    disk = os.path.join(d, "disk.qcow2")
    e9 = os.path.join(d, "e9.log")
    vga = os.path.join(d, "s.vga")
    core = open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read()
    img = core if a.unwind else altered(case, core)
    hl = struct.unpack("<I", core[8:12])[0] - 0x80004000
    res = {"case": case, "bytes": len(img), "header_bytes": hl, "failures": []}
    make_disk(a.base, disk, a.qemu)
    cfg = config_sys(a.system, a.mem)
    if a.unwind:
        cfg = cfg.replace("RDCUDOS.SYS", "RDCUDOS.SYS /D")
    if a.quiet:
        cfg = cfg.replace("RDCUDOS.SYS", "RDCUDOS.SYS /Q")
    put_files(disk, {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                     "/RDCU/RDCUCORE.BIN": img,
                     "/" + SYSTEMS[a.system]["config"]: cfg.encode("ascii"),
                     "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")})
    if case == "chain":
        res["chain"] = break_chain(disk)
    cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
           "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
           "-drive", "file=%s,format=qcow2,if=ide,index=0" % disk, "-boot", "c",
           "-debugcon", "file:%s" % e9, "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % port]
    if case != "nohc":
        for i, model in enumerate(CONTROLLERS[a.hc]):
            cmd += ["-device", "%s,id=hc%d" % (model, i)]
    if a.bios_usb_keyboard:
        cmd += ["-device", "secondary-vga,id=" + BIOS_KBD_DISPLAY,
                "-device", "usb-kbd,id=kbd,bus=hc0.0,port=1,display=" + BIOS_KBD_DISPLAY]
    proc = subprocess.Popen(cmd, stdout=open(os.path.join(d, "qemu.out.txt"), "wb"), stderr=subprocess.STDOUT)
    q = Qmp(port)
    try:
        t = time.time()
        rows, prompt, exc, answered = [], False, False, []
        while time.time() - t < a.wait and proc.poll() is None:
            rows = screen_text(q, vga)
            joined = "\n".join(rows)
            exc = "EXCEPTION" in joined
            prompt = any(MARK in r for r in rows)
            if exc or prompt:
                break
            m = re.search(r"Abort.*Fail", joined)
            if m and len(answered) < 20:
                answered.append(m.group(0))
                type_text(q, "f")
            time.sleep(1)
        time.sleep(2)
        rows = screen_text(q, vga)
        failed_init = any("not installed" in line for line in rows)
        if a.bios_usb_keyboard:
            before_keys = read_log(e9)
            seen, error = False, None
            if prompt and not exc:
                try:
                    seen, rows = usb_keyboard_check(q, vga)
                    # Give pending key releases time to reach the guest.
                    time.sleep(0.2)
                except RuntimeError as failure:
                    error = str(failure)
        rows = [r for r in rows if r.strip()]
        exc = exc or any("EXCEPTION" in line for line in rows)
        res.update(screen=rows, prompt=prompt, exception=exc, dos_errors_answered=answered)
    finally:
        try:
            q.cmd("quit")
        except Exception:
            pass
        q.close()
        try:
            capture_complete = proc.wait(timeout=15) == 0
        except subprocess.TimeoutExpired:
            capture_complete = False
            proc.kill()
            proc.wait(timeout=15)
        os.remove(disk)
        if os.path.exists(vga):
            os.remove(vga)
    log = read_log(e9)
    if a.bios_usb_keyboard:
        # QEMU has closed the capture, including output after the DOS echo.
        res["bios_usb_keyboard"] = boundrig.bios_keyboard_evidence(
            before_keys, log if capture_complete else "", seen, error)
    res["e9_lines"] = [ln.rstrip() for ln in log.split("\n") if "RDCUDOS" in ln][:12]
    joined = "\n".join(rows)

    def need(ok, what):
        if not ok:
            res["failures"].append(what)
    if not a.old:
        need(prompt, "no prompt")
        need(not exc and "EXCEPTION" not in log, "an exception was reported")
        if a.unwind:
            need(failed_init, "missing failed-INIT status")
            res["bios_returns"] = boundrig.bios_results(log)
            res["unload"] = boundrig.unload_checks(log, len(CONTROLLERS[a.hc]), a.unwind == "kept")
            for what, passed in res["unload"].items():
                need(passed, what)
            if a.unwind == "clean":
                res["firmware_protocol_handback"] = boundrig.firmware_handback(res["bios_returns"])
            if a.bios_usb_keyboard:
                if a.hc != "uhci":
                    need(res["firmware_protocol_handback"], "firmware protocol hand-back failed")
                keyboard = res["bios_usb_keyboard"]
                checks = boundrig.bios_keyboard_checks(keyboard)
                keyboard["passed"] = all(checks.values())
                for what, passed in checks.items():
                    need(passed, what)
        elif case == "whole":
            need("figures after the boot wait" in log, "not installed")
            need("is invalid" not in log, "refused")
        elif case == "nohc":
            need("no USB controller started" in joined, "no line that no controller started")
            need("not installed" in joined and "is invalid" not in log, "not declined as with no controller")
        elif case == "chain":
            need("is invalid" in joined or "cannot read" in joined, "not refused on the screen")
        else:
            need("RDCUCORE.BIN is invalid" in joined, "not refused on the screen")
    print("loadrun: %s %s: %d of %d bytes: %s" % (
        a.system, case, len(img), hl,
        ("exception" if exc else "prompt" if prompt else "neither prompt nor exception") if a.old
        else "passed" if not res["failures"] else "FAILED: " + "; ".join(res["failures"])))
    sys.stdout.flush()
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi"])
    ap.add_argument("--cases", default=",".join(CASES))
    ap.add_argument("--old", action="store_true")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4870)
    ap.add_argument("--wait", type=int, default=120)
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--hc", default="uhci", choices=CONTROLLERS)
    ap.add_argument("--unwind", choices=["clean", "kept"])
    ap.add_argument("--bios-usb-keyboard", action="store_true")
    a = ap.parse_args()
    if a.bios_usb_keyboard and (a.unwind != "clean" or len(CONTROLLERS[a.hc]) != 1 or a.hc == "ehci"):
        ap.error("--bios-usb-keyboard requires a clean UHCI, OHCI or xHCI leg")
    if a.unwind and (a.old or a.quiet):
        ap.error("--unwind requires the fixture log")
    cases = ["unwind"] if a.unwind else a.cases.split(",")
    if not a.unwind:
        for c in cases:
            if c not in CASES:
                raise SystemExit("no case %s" % c)
    root = fresh_run_dir(a.run, [a.base, a.driver])
    out = []
    for i, c in enumerate(cases):
        out.append(run_case(a, root, c, a.port + i))
        with open(os.path.join(root, "result.json"), "w") as f:
            json.dump({"system": a.system, "mem": a.mem, "quiet": a.quiet, "old": a.old, "cases": out}, f, indent=1)
    bad = sum(1 for r in out if r["failures"])
    print("loadrun: %d cases, %d failed" % (len(out), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
