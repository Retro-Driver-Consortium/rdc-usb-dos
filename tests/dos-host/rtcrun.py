#!/usr/bin/env python3
"""rtcrun.py - one reading of the DOS driver's real-time clock cross-check in
QEMU (design record 0002, section 4.22).

Test code, not a driver of this project. It uses hostrun.py's helpers (beside
this file): a qcow2 overlay over an installed DOS guest's disk image (only
read; qemu-img beside the QEMU of --qemu) made in the run's folder,
RDCUDOS.SYS, RDCUCORE.BIN and PITFAST.COM (assembled here from pitfast.asm
with NASM: --nasm, else the environment variable NASM) written into it, QEMU
started headless with port E9h captured, on a processor with no time stamp
counter (--cpu, 486 by default), so that the driver's clock is the PIT clock,
with piix3-usb-uhci, a usb-kbd that QMP's keys go to once the driver has it,
and a usb-storage stick (32 MB, FAT16) that the BIOS numbers at boot and DOS
gives a letter. Every path is an argument; nothing here names a machine.
Python 3 with pyfatfs.

    python rtcrun.py --base DISK.IMG --system msdos622|fd14 --mem raw|vcpi
        --driver OUTDIR --run RUNDIR --plan fast|quiet|time
        [--prog "M S"] [--idle S] [--rtc-clock host|vm] [--qemu EXE]
        [--port N] [--nasm EXE] [--cpu MODEL] [--switches "/NORTCCHK"]
--switches: written after the driver's name in CONFIG.SYS (the switch /NORTCCHK
turns the cross-check off: no line of the check and no reading expected).

--plan fast: after the prompt, DIR of the stick, then PITFAST M S (default
"1 180"): the host's time of the driver's line "the PIT clock ran ahead" in
the log, from the host's time at Enter.
--plan quiet: --idle S seconds at the prompt (default 600), then PITFAST 0 S
with the S of --prog (default 600), a program that changes nothing and calls
neither DOS nor the BIOS: no line of the check expected.
--plan time: 70 s at the prompt, then TIME set 10 s back (the time DOS shows,
less 10 s and the seconds the typing takes), 150 s, TIME set 60 s forward,
150 s: no faster rate expected, behind once for the minute.
Each plan ends with the image's figures read from the log (the last lines of
"every 128 passes"). --rtc-clock vm gives QEMU -rtc clock=vm (the real-time
clock follows the guest's clock), host the default (the host's clock).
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
sys.path.insert(0, HERE)
import hostrun  # noqa: E402
from hostrun import Qmp, SYSTEMS, MARK, config_sys, autoexec, make_disk, put_files, make_stick  # noqa: E402
from hostrun import screen_text, type_text  # noqa: E402


class Rtc:
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.run)
        os.makedirs(self.dir, exist_ok=True)
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = {"plan": a.plan, "prog": a.prog, "cpu": a.cpu, "system": a.system, "mem": a.mem,
                    "rtc_clock": a.rtc_clock, "switches": a.switches, "events": [], "failures": [], "screens": {}}
        self.proc = None
        self.q = None
        self.t0 = None
        self.n = 0

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def event(self, what):
        e = {"host_s": round(time.time() - self.t0, 2), "what": what}
        self.res["events"].append(e)
        print("rtcrun: %7.2f s: %s" % (e["host_s"], what))
        sys.stdout.flush()

    def screen(self, label):
        self.n += 1
        rows = screen_text(self.q, os.path.join(self.dir, "s.vga"))
        self.res["screens"]["%02d-%s" % (self.n, label)] = rows
        return rows

    def wait_screen(self, want, timeout):
        t = time.time()
        while time.time() - t < timeout:
            rows = screen_text(self.q, os.path.join(self.dir, "s.vga"))
            if any(re.search(want, r) for r in rows):
                return rows
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        return None

    def prompt_back(self, timeout):
        """the prompt as the last line written, after a command"""
        t = time.time()
        while time.time() - t < timeout:
            rows = [r for r in screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
            if rows and rows[-1].endswith(">"):
                return True
            time.sleep(0.5)
        return False

    def rtc_lines(self):
        return [ln for ln in self.log().split("\n") if "dos: rtc:" in ln]

    def watch(self, secs, label):
        """secs of the host's time, the check's lines noted as they come"""
        t = time.time()
        seen = len(self.rtc_lines())
        while time.time() - t < secs:
            lines = self.rtc_lines()
            for ln in lines[seen:]:
                self.event("%s: log: %s" % (label, ln.strip()))
            seen = len(lines)
            if self.proc.poll() is not None:
                break
            time.sleep(0.25)

    def fail(self, what):
        self.res["failures"].append(what)
        self.event("FAILED: " + what)

    def cmd(self, text, label, timeout):
        """text typed; True once the prompt is back, False (recorded) at the timeout"""
        self.event("typed: " + text)
        type_text(self.q, text + "\n")
        t = time.time()
        seen = len(self.rtc_lines())
        back = False
        while time.time() - t < timeout:
            lines = self.rtc_lines()
            for ln in lines[seen:]:
                self.event("%s: log: %s" % (label, ln.strip()))
            seen = len(lines)
            rows = [r for r in screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
            if time.time() - t > 2 and rows and rows[-1].endswith(">"):
                back = True
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.25)
        self.screen(label)
        if back:
            self.event("prompt back: " + label)
        else:
            self.fail("no prompt after %s within %d s" % (label, timeout))
        return back

    def set_time(self, delta, label):
        type_text(self.q, "TIME\n")
        rows = self.wait_screen(r"Enter new time", 20)
        cur = None
        for r in (rows or [])[::-1]:
            m = re.search(r"Current time is\s+(\d+):(\d+):(\d+)\.(\d+)([ap]?)", r)
            if m:
                cur = m
                break
        if not cur:
            self.fail(label + ": no current time on the screen")
            type_text(self.q, "\n")
            return False
        h, mi, s = int(cur.group(1)), int(cur.group(2)), int(cur.group(3))
        if cur.group(5) == "p" and h != 12:
            h += 12
        if cur.group(5) == "a" and h == 12:
            h = 0
        # the seconds the typing of the new time takes, about 0.05 s a key and QMP's own
        v = (h * 3600 + mi * 60 + s + delta + 1) % 86400
        new = "%d:%02d:%02d" % (v // 3600, v // 60 % 60, v % 60)
        self.event("%s: DOS showed %02d:%02d:%02d, typed %s" % (label, h, mi, s, new))
        type_text(self.q, new + "\n")
        back = self.prompt_back(20)
        self.screen(label)
        if not back:
            self.fail("no prompt after " + label)
        return back

    def start(self):
        a = self.a
        stick = os.path.join(self.dir, "stick.img")
        make_stick(stick, 32, True)
        rtc = "base=utc" + (",clock=vm" if a.rtc_clock == "vm" else "")
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-rtc", rtc, "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-device", "piix3-usb-uhci,id=uhci",
               "-device", "usb-kbd,id=kbd,bus=uhci.0,port=1",
               "-drive", "if=none,id=stick,format=raw,file=%s" % stick,
               "-device", "usb-storage,id=stk,drive=stick,bus=uhci.0,port=2"]
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_cmd"] = cmd
        self.t0 = time.time()
        self.q = Qmp(a.port)

    def stop(self):
        if self.q:
            try:
                self.q.cmd("quit")
            except Exception:
                pass
            self.q.close()
        if self.proc:
            try:
                self.proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                subprocess.call(["taskkill", "/PID", str(self.proc.pid), "/F"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                self.proc.wait(timeout=15)

    def body(self):
        a = self.a
        if not self.wait_screen(MARK, 240):
            self.fail("no prompt after the boot")
            return
        self.event("prompt")
        time.sleep(3)
        # each step only where the one before it ended at the prompt
        if not self.cmd("DIR D:", "dir-stick", 60):
            return
        if a.plan == "fast":
            prog = a.prog or "1 180"
            if not self.cmd("C:\\RDCU\\PITFAST " + prog, "pitfast", int(prog.split()[1]) * 3 + 120):
                return
            self.watch(5, "after")
        elif a.plan == "quiet":
            self.event("at the prompt for %d s" % a.idle)
            self.watch(a.idle, "prompt")
            prog = a.prog or "0 600"
            if not self.cmd("C:\\RDCU\\PITFAST " + prog, "pitfast", int(prog.split()[1]) * 3 + 120):
                return
            self.watch(5, "after")
        elif a.plan == "time":
            self.watch(70, "prompt")
            if not self.set_time(-10, "time-back"):
                return
            self.watch(150, "after back")
            if not self.set_time(60, "time-forward"):
                return
            self.watch(150, "after forward")
        # DOS's time at the end: TIME shows it and asks for a new one, left as it is
        type_text(self.q, "TIME\n")
        if self.wait_screen(r"Enter new time", 20) is None:
            self.fail("TIME at the end: no answer")
        self.screen("time-end")
        type_text(self.q, "\n")
        time.sleep(1)

    def config(self):
        """CONFIG.SYS, the driver's line given --switches"""
        s = config_sys(self.a.system, self.a.mem)
        if self.a.switches:
            s = s.replace("RDCUDOS.SYS\r\n", "RDCUDOS.SYS " + self.a.switches + "\r\n")
        return s

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        com = os.path.join(self.dir, "PITFAST.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", com,
                               os.path.join(HERE, "pitfast.asm")])
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/PITFAST.COM": open(com, "rb").read(),
                 "/" + SYSTEMS[a.system]["config"]: self.config().encode("ascii"),
                 "/" + SYSTEMS[a.system]["autoexec"]: autoexec(a.system).encode("ascii")}
        put_files(self.disk, files)
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            log = self.log().split("\n")
            self.res["rtc_lines"] = [ln for ln in log if "dos: rtc:" in ln]
            figs = [ln for ln in log if "figures every 128 passes" in ln]
            self.res["figures_last"] = figs[-14:]
            self.res["init"] = [ln for ln in log if "core: init:" in ln or "dos: pit:" in ln]
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=sorted(SYSTEMS))
    ap.add_argument("--mem", required=True, choices=["raw", "vcpi"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--plan", required=True, choices=["fast", "quiet", "time"])
    ap.add_argument("--prog", default="")
    ap.add_argument("--idle", type=int, default=600)
    ap.add_argument("--rtc-clock", default="host", choices=["host", "vm"])
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4830)
    ap.add_argument("--nasm", default="")
    ap.add_argument("--cpu", default="486")
    ap.add_argument("--switches", default="")
    a = ap.parse_args()
    hostrun.dos_switches(ap, "--switches", a.switches)
    r = Rtc(a)
    r.go()
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
