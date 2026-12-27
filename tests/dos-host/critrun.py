#!/usr/bin/env python3
"""critrun.py - DOS's critical-error prompt answered from a USB keyboard, in QEMU (design
record 0016, section 14.4).

Test code, not a driver of this project. It uses hostrun.py's helpers and commrun.py's
windows_tree (beside this file): a qcow2 overlay over a DOS guest's disk image (only read),
RDCUDOS.SYS and RDCUCORE.BIN written into it, QEMU headless with one UHCI controller and a
usb-kbd. AUTOEXEC.BAT reads DIR A: with no diskette; the rig answers the prompt with R once
and F until the batch goes on. With --windows the base holds Windows 3.0: WIN /R runs after
that, is ended with Alt+F4 and Enter from the same keyboard, and the prompt is answered
again. --windows-from copies the WINDOWS of such a base onto a FreeDOS base.

    python critrun.py --base DISK.IMG --system msdos622|fd14 --kit DIR --run RUNDIR
        --qemu EXE --port N [--windows [--windows-from DISK.IMG]]

The exit code is 0 where the prompt was seen and the batch ran to its end.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H
from commrun import windows_tree
DONE = "CRITRUN-DONE"
ap = argparse.ArgumentParser()
for n in ("base", "system", "kit", "run", "qemu", "port"):
    ap.add_argument("--" + n, required=True)
ap.add_argument("--windows-from", help="with a FreeDOS base: copy this image's WINDOWS in")
ap.add_argument("--windows", action="store_true", help="the prompt again after a Windows 3.0 session")
a = ap.parse_args()
os.makedirs(a.run)
disk = os.path.join(a.run, "disk.qcow2")
H.make_disk(a.base, disk, a.qemu)
s = H.SYSTEMS[a.system]
if a.windows_from:
    dirs, tree = windows_tree(a.windows_from)
    H.put_files(disk, tree, overlay_dirs=dirs)
files = {"/" + s["config"]: H.config_sys(a.system, "raw").encode("ascii"),
         "/" + s["autoexec"]: (H.autoexec(a.system) + "DIR A:\r\n" +
          ("ECHO CRIT-ONE\r\nCD \\WINDOWS\r\nWIN /R\r\nCD \\\r\nECHO WIN-OUT\r\nDIR A:\r\n" if a.windows else "") +
          "ECHO " + DONE + "\r\n").encode("ascii")}
for n in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
    files["/RDCU/" + n] = open(os.path.join(a.kit, n), "rb").read()
H.put_files(disk, files)
e9 = os.path.join(a.run, "e9.log")
cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "32", "-vga", "std", "-display", "none",
       "-net", "none", "-serial", "none", "-parallel", "none",
       "-drive", "file=%s,format=qcow2,if=none,id=hd0" % disk,
       "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0", "-debugcon", "file:%s" % e9,
       "-qmp", "tcp:127.0.0.1:%s,server=on,wait=off" % a.port,
       "-device", "piix3-usb-uhci,id=hc0", "-device", "usb-kbd,id=kbd,bus=hc0.0,port=1"]
res = {"qemu_cmd": cmd, "keys": [], "screens": []}
prompt = re.compile(r"(Abort|\(A\)bort).*\?")
with open(os.path.join(a.run, "qemu.out.txt"), "wb") as out:
    p = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT)
    q = None
    try:
        q = H.Qmp(int(a.port))
        end = time.time() + 600
        rows, seen, done = [], False, False
        one_at, last_exit, after = 0, 0, False
        while time.time() < end and p.poll() is None and not done:
            time.sleep(2)
            rows = H.screen_text(q, os.path.abspath(os.path.join(a.run, "s.vga")))
            done = any(r.strip() == DONE for r in rows)
            last = next((r for r in reversed(rows) if r.strip()), "")
            if a.windows and any(r.strip() == "WIN-OUT" for r in rows) and not after:
                after, res["before_keys"], res["keys"] = True, res["keys"], []
            # Windows starts straight after the first prompt's answers: ask it to end once
            # it has had time to come up after the last key sent there
            if a.windows and res["keys"] and not after and not prompt.search(last) \
                    and time.time() - one_at > 45 and time.time() - last_exit > 25:
                last_exit = time.time()
                q.keys("alt", "f4")
                time.sleep(4)
                q.keys("ret")
                continue
            if done or not prompt.search(last):
                continue
            seen = True
            if len(res["keys"]) >= 6:
                break
            key = "r" if not res["keys"] else "f"
            res["screens"].append([r for r in rows if r.strip()])
            res["keys"].append(key)
            one_at = time.time()
            q.keys(key)
            time.sleep(6)
    finally:
        if q:
            res["final"] = [r for r in rows if r.strip()]
            try:
                q.cmd("quit")
            except Exception:
                pass
            q.close()
        try:
            p.wait(timeout=15)
        except subprocess.TimeoutExpired:
            p.kill()
res["prompt_seen"], res["done"] = seen, done
if a.windows:
    done = done and after and bool(res.get("before_keys")) and bool(res["keys"])
    res["after_windows"] = after
    print("before", "".join(res.get("before_keys", [])), "after_windows", after, "after", "".join(res["keys"]))
res["e9_has_driver"] = os.path.exists(e9) and os.path.getsize(e9) > 0
json.dump(res, open(os.path.join(a.run, "result.json"), "w"), indent=1)
print("prompt_seen", seen, "done", done, "keys", "".join(res["keys"]))
for r in res.get("final", []):
    print("  |" + r)
sys.exit(0 if seen and done else 1)
