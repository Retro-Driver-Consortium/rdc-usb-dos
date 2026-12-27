#!/usr/bin/env python3
"""apmrun.py - one reading of the DOS driver's APM hook and of its check of the
image's header in QEMU (design record 0002, sections 4.14 and 4.15).

Test code, not a driver of this project. It uses hostrun.py's and irqbase.py's
helpers (beside this file): a qcow2 overlay over an installed DOS guest's disk
image (only read; qemu-img beside the QEMU of --qemu) made in the run's folder,
RDCUDOS.SYS, RDCUCORE.BIN, APMCALL.COM and APMFAKE.SYS (assembled here from
apmcall.asm and apmfake.asm with NASM: --nasm, else the environment variable
NASM) and a 64 KB file written into it, QEMU started headless with port E9h
captured, one USB controller with a usb-kbd at boot and a usb-storage stick
(64 MB, FAT16, a file on it) plugged in at the prompt, the checks typed through
QMP. The rig checks each test command against the USB keyboard's capture after
QEMU stops, alongside its screen and log checks. It skips the USB check for
--core and while a mask-owed stop leaves USB down. The files written are read
back on the host and compared. Every path is an argument. Python 3 with pyfatfs.

    python apmrun.py --base DISK.IMG --system msdos622|fd14 --mem raw|vcpi
        --driver OUTDIR --run RUNDIR --hc uhci|ohci|ehci|ich9|xhci
        [--qemu EXE] [--port N] [--nasm EXE] [--cpu MODEL] [--fake] [--power]
        [--core FILE] [--cycles N] [--powerloss] [--timed]

What it reads, after the boot and the stick's first reading (DIR, a copy to it):
- APMCALL I: SeaBIOS's answer to the installation check;
- APMCALL S (suspend) and B (standby): the shell's lines and the image's (the
  stop, the BIOS's answer, the start), then the stick read and written again and
  the keyboard typed at; APMCALL O (one device): no stop; each call made with
  interrupts enabled and the interrupt flag read on its return (IF=1);
- APMCALL D: two suspends, the second at once after the first returns, while
  the start after the first may still be made: two stops and two starts in the
  log, the second stop after the first start, and the stick again;
- with --fake (APMFAKE.SYS loaded before the driver): APMCALL L, a suspend after
  which each UHCI is reset and every USB controller's PCI command register is
  zero, the registers written back in the log and the devices again; APMCALL Z,
  a suspend and at once a resume event after it, as an APM driver polls for it
  (one stop and one start); 7 s later, APMCALL R, a resume event with no stop of
  the driver's (a stop and a start);
- with --fake and --powerloss: APMCALL P, a suspend's loss as L with each
  OHCI, EHCI and xHCI also reset by its own registers inside the BIOS's call and
  the time stamp counter written zero (both in real mode only: under a memory
  manager in virtual-8086 mode APMFAKE.SYS says it did neither), the registers
  written back, the start made and the devices again;
- with --fake and --timed: a suspend made by APMFAKE.SYS from the timer (INT 08h,
  after the BIOS's handler, interrupts enabled), as an APM driver that polls
  from the timer would make it: once at the prompt (APMCALL T18), and once each
  while a 4 MB file is copied to the stick (TCOPYW.BAT: APMCALL T10, the COPY,
  APMCALL Q) and while another 4 MB file, put on the stick when it was made,
  is copied from it (TCOPYR.BAT); the copies compared on the host, a critical
  error's prompt answered with R (retry) and counted, the timed call's answer
  (APMCALL Q's SI) and the driver's lines kept, and the stick's FAT read on the
  host afterwards (both FATs equal, the clusters in use all reached from a
  directory entry, each file's chain as long as its size);
- on fd14, FDAPM SUSPEND, the APM driver of FreeDOS;
- with --power on msdos622, POWER.EXE loaded before the driver as MS-DOS's APM
  driver, the POWER command's report and APMCALL S with it;
- with --mask-owed (with --irq, on a test core that never proves a UHCI mask): the degraded
  outcome of record 0004, section 17, asserted exactly (see owed_flow);
- with --cycles N, N suspends more, each followed by DIR of the stick;
- the image's figures, including heap and DMA pages.
With --late, the driver of --driver is a reading's build with RDCU_TEST_APMLATE
(every call of the shell's stop taken as refused): APMCALL S answered with the
error 60h, carry set and IF=1, the BIOS not called, and the stick read and
written after it (design record 0002, section 4.18).
With --core FILE that file is written as RDCUCORE.BIN, and the reading is the
refusal at loading: the shell's line on the screen, and the driver not resident
(MEM /C's file, read back).
"""
import argparse
from contextlib import contextmanager
import json
import os
import rdcukit
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H  # noqa: E402
from irqbase import DiskView, fat_on, Tail  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
KB64 = 64 * 1024
MB4 = 4 * 1024 * 1024
TIMED_MADE = "apmfake: the timed suspend made from the timer"
TIMED_BACK = "apmfake: the timed suspend returned "
QROW = r"APM Q BX=(\w{4}) CX=(\w{4}) DX=(\w{4}) SI=(\w{4}) DI=(\w{4})"


APM_STOP = re.compile(r"^dos: apm: the controllers stopped in [0-9]+ ms; kept ([0-9]+)"
                      r"(, after the bound)?\r?$", re.M)
APM_START = re.compile(r"^dos: apm: the controllers started afresh: ([0-9]+) in [0-9]+ ms\r?$", re.M)
APM_STOP_ACK = re.compile(r"^shell: APM: the controllers stopped; calls [0-9]+, ticks [0-9]+\r?$", re.M)
APM_BIOS = re.compile(r"^shell: APM: back from the BIOS, CF=[01] AH=[0-9A-F]{2}\r?$", re.M)
APM_EVENT_SEEN = re.compile(r"^shell: APM: resume event 0003, after this driver's stop: nothing more\r?$", re.M)
APM_EVENT_UNSEEN = re.compile(
    r"^shell: APM: resume event 0003, no stop of this driver before it: the controllers stopped and started afresh\r?$",
    re.M)
HC_ID = r"dos: ((?:UHCI|OHCI|EHCI|xHCI) at [0-9A-F]{8})"
APM_HC_STOP = re.compile(HC_ID + r" after the stop: [^\r\n]+, PCI command [0-9A-F]{8}\r?$", re.M)
APM_HC_START = re.compile(HC_ID + r": started, polled\r?$", re.M)
APM_PCI_RESTORE = re.compile(
    HC_ID + r": its PCI registers written back after the resume, "
    r"the Command register last: [0-9A-F]{8} to [0-9A-F]{8}\r?$", re.M)


def unweave(text):
    """The shell and the worker write the debug port without a lock, so that a worker's whole line
    can land inside a shell line ("shell: APM: back from the BIOS, CF=0", the worker's line, then
    " AH=53"). The shell's line is put together again and the worker's line follows it, both whole;
    nothing else is changed, and each line must still match its own pattern in full."""
    lines = text.split("\n")
    out = []
    i = 0
    while i < len(lines):
        ln = lines[i]
        cut = ln.find("dos: ", 1) if ln.startswith("shell: APM:") else -1
        if cut > 0:
            head, rest = ln[:cut], ln[cut:]
            j = i + 1
            if j < len(lines) and re.match(r"^ AH=[0-9A-F]{2}\r?$", lines[j]):
                head += lines[j]
                j += 1
            out.append(head)
            out.append(rest)
            i = j
            continue
        out.append(ln)
        i += 1
    return "\n".join(out)


def apm_order(log, *patterns):
    """Require the exact count and order of the selected log markers."""
    found = sorted((m.start(), pattern) for pattern in set(patterns) for m in pattern.finditer(log))
    return [pattern for _, pattern in found] == list(patterns)


def apm_cycles(log, controllers, count=1, loss=False):
    """Check each cycle against the controller identities seen at boot."""
    summaries = list(APM_START.finditer(log))
    if not controllers or len(summaries) != count:
        return False
    begin = 0
    for summary in summaries:
        cycle = log[begin:summary.start()]
        begin = summary.end()
        if int(summary[1]) != len(controllers) or not apm_order(cycle, APM_STOP_ACK, APM_BIOS):
            return False
        stops = list(APM_STOP.finditer(cycle))
        if len(stops) != 1 or stops[0][1] != "0" or stops[0][2]:
            return False
        # The shell acknowledges the completed stop before calling the BIOS.
        # The worker can finish logging its register reads and summary later.
        snapshots = list(APM_HC_STOP.finditer(cycle))
        starts = list(APM_HC_START.finditer(cycle))
        if sorted(m[1] for m in snapshots) != controllers or sorted(m[1] for m in starts) != controllers:
            return False
        if snapshots[-1].end() > stops[0].start():
            return False
        resume = max(APM_BIOS.search(cycle).end(), stops[0].end())
        if starts[0].start() < resume:
            return False
        restores = list(APM_PCI_RESTORE.finditer(cycle))
        restored = sorted(m[1] for m in restores)
        if loss and restored != controllers:
            return False
        starts_at = {m[1]: m.start() for m in starts}
        if len(restored) != len(set(restored)) or any(
                not resume <= m.start() < starts_at.get(m[1], -1) for m in restores):
            return False
    return not any(pattern.search(log, begin) for pattern in (
        APM_STOP_ACK, APM_BIOS, APM_STOP, APM_HC_STOP, APM_HC_START, APM_PCI_RESTORE))


class Apm(H.KeyboardCapture):
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.run)
        os.makedirs(self.dir, exist_ok=True)
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.stick = os.path.join(self.dir, "stick.img")
        self.keyboard_pcap = os.path.join(self.dir, "kbd.pcap")
        self.keyboard_checks = []
        self.e9 = os.path.join(self.dir, "e9.log")
        self.res = dict(system=a.system, mem=a.mem, hc=a.hc, cpu=a.cpu, fake=a.fake, power=a.power,
                        powerloss=a.powerloss, timed=a.timed, core=bool(a.core), checks={}, steps={})
        self.n = 0
        self.usb_down = False       # a mask-owed controller left down: no USB keyboard serving the prompt

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def screen(self):
        return H.screen_text(self.q, os.path.join(self.dir, "poll.vga"))

    def keep(self, label):
        self.n += 1
        txt = self.screen()
        with open(os.path.join(self.dir, "%02d-%s.txt" % (self.n, label)), "w", newline="\r\n",
                  encoding="ascii", errors="replace") as f:
            f.write("\n".join(txt) + "\n")
        return txt

    def wait_rows(self, want, timeout):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if any(re.search(want, r, re.I) for r in self.screen()):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.3)
        return False

    def prompt_back(self, timeout=60):
        t0 = time.time()
        while time.time() - t0 < timeout:
            rows = [r for r in self.screen() if r.strip()]
            if rows and rows[-1].rstrip().endswith(">"):
                return True
            time.sleep(0.3)
        return False

    def keyboard_reports(self, path):
        stop_ends = [end for capture, _, _, end, expected, _ in self.keyboard_checks
                     if capture == path and expected.stop]
        return H.key_reports(path, reset_times=sorted([*self.q.reset_times, *stop_ends]))

    @contextmanager
    def keyboard_window(self, label, *, until_reset=False, stop=False, wait_release=True):
        if self.a.core or self.usb_down or getattr(self.a, "ps2", False):
            yield self.q
            return
        label += ": typed on the USB keyboard"
        path = self.keyboard_pcap
        expected = H.KeyboardInput(self.q, stop=stop)
        start = time.time_ns() // 1000
        try:
            yield expected
            if until_reset:
                # QMP can have queued reset events while the prompt was returning.
                try:
                    self.q.cmd("query-status")
                except (OSError, EOFError):
                    pass
                end = next((stamp for stamp in self.q.reset_times if stamp >= start), start)
            else:
                if wait_release:
                    # A stop window's match ends at the Enter make: wait, bounded,
                    # until the capture has it, so that a late poll stays inside.
                    self.wait_key_release(path, start, expected)
                end = time.time_ns() // 1000
        except BaseException:
            H.keyboard_check_not_run(self.res, label, "USB keyboard input window incomplete")
            raise
        self.keyboard_checks.append((path, label, start, end, expected, until_reset))

    def type_command(self, text, label, *, stop=False, settle=0):
        with self.keyboard_window(label, stop=stop) as keyboard:
            H.type_text(keyboard, text + "\n")
            if settle:
                time.sleep(settle)

    def cmd(self, text, want, label, timeout=60, *, stop=False, settle=0):
        """a command typed; whether want (a regular expression) is on the screen,
        the log's new lines of the APM hook, and the command's own output: the rows
        between its echo and the prompt, none where it was not seen to end"""
        n0 = len(self.log())
        self.type_command("CLS", label + " clear screen")
        time.sleep(1)
        before = self.screen()
        with self.keyboard_window(label, stop=stop) as keyboard:
            H.type_text(keyboard, text + "\n")
            t0 = time.time()
            while time.time() - t0 < timeout:
                if H.command_matches(self.screen(), before, text.lower(), pattern=want):
                    break
                if self.proc.poll() is not None:
                    break
                time.sleep(0.3)
            time.sleep(1.5)
            rows = self.keep(label)
            if settle:
                time.sleep(settle)
        ok = H.command_matches(rows, before, text.lower(), pattern=want, label=label)
        output = H.command_output(rows, before, text.lower())
        back = H.command_matches(rows, before, text.lower())
        new = self.log()[n0:]
        lines = [ln for ln in new.splitlines() if "APM" in ln or "apm" in ln]
        self.res["steps"][label] = dict(typed=text, seen=ok, prompt=back,
                                        rows=[r.rstrip() for r in rows if r.strip()][-8:], apm_lines=lines)
        c = self.res["checks"]
        c["%s: %s" % (label, want or "the prompt back")] = ok
        return ok, lines, output or []

    def stick_rw(self, tag, n):
        """the stick read and written: DIR, a file copied to it and back, compared
        on the host afterwards"""
        self.cmd("DIR D:\\", "STICK +TXT|STICK\\.TXT", tag + " DIR D")
        self.cmd("COPY C:\\RDCU\\F64K.BIN D:\\W%d.BIN" % n, "copied|=>>", tag + " write")
        self.cmd("COPY D:\\W%d.BIN C:\\RDCU\\R%d.BIN" % (n, n), "copied|=>>", tag + " read")
        self.written.append(n)

    def wait_log(self, pat, n0, timeout):
        t0 = time.time()
        if isinstance(pat, str):
            pat = re.compile(pat)
        while time.time() - t0 < timeout:
            if pat.search(self.log()[n0:]):
                return True
            time.sleep(0.3)
        return False

    def apm(self, verb, label, fresh=True, stop=None, **command_options):
        """APMCALL verb; for a suspend, the stop, the start and the devices again"""
        c = self.res["checks"]
        n0 = len(self.log())
        ok, lines, rows = self.cmd("C:\\RDCU\\APMCALL %s" % verb, "APM END", label,
                                   stop=verb in ("S", "B", "D", "L", "Z", "R", "P") if stop is None else stop,
                                   **command_options)
        m = [re.search(r"APM %s CF=(\d) AX=(\w{4}) BX=(\w{4}) CX=(\w{4}) IF=(\d)" % verb, r) for r in rows]
        m = [x for x in m if x]
        self.res["steps"][label]["answer"] = m[0].group(0) if m else None
        if fresh:
            c[label + ": the image's start made"] = self.wait_log(APM_START, n0, 20)
            # the devices found again: the keyboard's and the stick's arrival lines
            time.sleep(5)
        new = unweave(self.log()[n0:])
        self.res["steps"][label]["apm_lines"] = [ln for ln in new.splitlines() if "APM" in ln or "apm" in ln]
        self.res["steps"][label]["device_lines"] = [ln for ln in new.splitlines() if "dos: device" in ln and
                                                    ("on " in ln or "gone" in ln)]
        return m[0] if m else None, new

    def start(self):
        a = self.a
        if a.hc == "xhci":
            ctl = ["qemu-xhci,id=hc0,p2=6,p3=4"]
            self.kport, self.sport = "2", "5"
        elif a.hc == "ich9":
            ctl = ["ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on",
                   "ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on",
                   "ich9-usb-uhci2,masterbus=hc0.0,firstport=2,addr=1d.1,multifunction=on",
                   "ich9-usb-uhci3,masterbus=hc0.0,firstport=4,addr=1d.2,multifunction=on"]
            self.kport, self.sport = "1", "2"
        else:
            ctl = [{"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci"}[a.hc] + ",id=hc0"]
            self.kport, self.sport = "1", "2"
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0", "-boot", "c",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        for d in ctl:
            cmd += ["-device", d]
        keyboard = "usb-kbd,id=kbd0,bus=hc0.0,port=%s" % self.kport
        if not getattr(a, "ps2", False):
            keyboard += ",pcap=%s" % self.keyboard_pcap
        cmd += ["-drive", "if=none,id=sp,format=raw,file=%s" % self.stick, "-device", keyboard]
        H.smm_rule(cmd)
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_pid"] = self.proc.pid
        self.q = H.Qmp(a.port)

    def stop(self):
        try:
            self.q.cmd("quit")
        except Exception:
            pass
        self.q.close()
        try:
            self.proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            subprocess.call(["taskkill", "/PID", str(self.proc.pid), "/F"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            self.proc.wait(timeout=15)
        self.check_keyboard(self.res)

    def asm(self, name, src):
        out = os.path.join(self.dir, name)
        subprocess.check_call([self.a.nasm or rdcukit.nasm(), "-f", "bin", "-o", out,
                               os.path.join(HERE, src)])
        return open(out, "rb").read()

    def go(self):
        a = self.a
        c = self.res["checks"]
        qdir = os.path.dirname(shutil.which(a.qemu) or a.qemu)
        self.qemu_img = os.path.join(qdir, "qemu-img")
        if os.path.exists(self.disk):
            os.remove(self.disk)
        subprocess.check_call([self.qemu_img, "create", "-q", "-f", "qcow2", "-b", os.path.abspath(a.base),
                               "-F", "raw", self.disk])
        config = H.config_sys(a.system, a.mem)
        drv = "DEVICE=C:\\RDCU\\RDCUDOS.SYS"
        if getattr(a, "irq", False):
            config = config.replace(drv, drv + " /IRQ")        # the controller's interrupt: its line, its stop and its mask
        before = []
        if a.fake:
            before.append("DEVICE=C:\\RDCU\\APMFAKE.SYS")
        if a.power:
            before.append("DEVICE=C:\\DOS\\POWER.EXE")
        if before:
            config = config.replace(drv, "\r\n".join(before + [drv]))
        core = a.core or os.path.join(a.driver, "RDCUCORE.BIN")
        self.f64k = H.gen_data(KB64, 4242)
        self.f4m = H.gen_data(MB4, 4343) if a.timed else b""
        files = {
            "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
            "/RDCU/RDCUCORE.BIN": open(core, "rb").read(),
            "/RDCU/APMCALL.COM": self.asm("APMCALL.COM", "apmcall.asm"),
            "/RDCU/APMFAKE.SYS": self.asm("APMFAKE.SYS", "apmfake.asm"),
            "/RDCU/F64K.BIN": self.f64k,
            "/RDCU/TCOPYW.BAT": b"@ECHO OFF\r\nC:\\RDCU\\APMCALL T10\r\nCOPY C:\\RDCU\\F4M.BIN D:\\BIG.BIN\r\n"
                                b"C:\\RDCU\\APMCALL Q\r\n",
            "/RDCU/TCOPYR.BAT": b"@ECHO OFF\r\nC:\\RDCU\\APMCALL T10\r\nCOPY D:\\BIGS.BIN C:\\RDCU\\BIGR.BIN\r\n"
                                b"C:\\RDCU\\APMCALL Q\r\n",
            "/" + H.SYSTEMS[a.system]["config"]: config.encode("ascii"),
            "/" + H.SYSTEMS[a.system]["autoexec"]: H.autoexec(a.system).encode("ascii")}
        if a.timed:
            files["/RDCU/F4M.BIN"] = self.f4m
        view = DiskView(a.base, self.disk, self.qemu_img)
        fs = fat_on(view)
        try:
            if not fs.exists("/RDCU"):
                fs.makedir("/RDCU")
            for guest, data in files.items():
                with fs.openbin(guest, "w") as f:
                    f.write(data)
        finally:
            fs.close()
        view.commit(self.dir)
        vol = {"STICK.TXT": b"a stick for the APM readings\r\n"}
        if a.timed:
            self.f4s = H.gen_data(MB4, 4444)
            vol["BIGS.BIN"] = self.f4s
        H.make_vol(self.stick, 64, False, vol, "RDCUAPM")
        self.written = []
        self.timed_copies = []
        self.start()
        tail = Tail(self.e9)
        tail.start()
        try:
            c["prompt after boot"] = self.wait_rows(H.MARK, 300)
            time.sleep(4)
            boot = self.keep("boot")
            self.res["boot_rows"] = [r.rstrip() for r in boot if r.strip()]
            if a.core:
                self.refusal(boot)
                return
            c["the driver installed (no refusal)"] = "not installed" not in self.log() and \
                "is built for core contract" not in self.log()
            controllers = sorted(APM_HC_START.findall(self.log()))
            types = [hc.split()[0].lower() for hc in controllers]
            expected = ["ehci", "uhci", "uhci", "uhci"] if a.hc == "ich9" else [a.hc]
            self.controllers = controllers if types == expected and len(set(controllers)) == len(controllers) else []
            self.q.cmd("device_add", driver="usb-storage", id="stk", drive="sp", bus="hc0.0", port=self.sport)
            time.sleep(6)
            self.stick_rw("before", 1)
            m, _ = self.apm("I", "install check", fresh=False)
            c["install check: APM present (CF=0, BX=504D)"] = bool(m) and m.group(1) == "0" and m.group(3) == "504D"
            self.res["apm_version"] = m.group(2) if m else None
            self.apm("C", "connect", fresh=False)
            if a.late:
                m, new = self.apm("S", "suspend, the stop refused", fresh=False, stop=False)
                c["late: CF=1, AH=60, IF=1"] = bool(m) and m.group(1) == "1" and m.group(2)[:2] == "60" and \
                    m.group(5) == "1"
                c["late: the shell's refusal line"] = "the suspend refused" in new
                c["late: the BIOS not called"] = "back from the BIOS" not in new
                self.stick_rw("after the refusal", 9)
                return

            if a.mask_owed:
                self.owed_flow()
                return
            m, new = self.apm("S", "suspend")
            c["suspend: the BIOS answered CF=0"] = bool(m) and m.group(1) == "0"
            c["suspend: the shell's stop line"] = "shell: APM: the controllers stopped" in new
            c["suspend: the image's stop line"] = APM_STOP.search(new) is not None
            c["suspend: stop before BIOS before start"] = apm_cycles(new, self.controllers)
            c["suspend: IF=1 on the return"] = bool(m) and m.group(5) == "1"
            self.stick_rw("after suspend", 2)

            m, new = self.apm("B", "standby")
            c["standby: the shell's stop line"] = "shell: APM: the controllers stopped" in new
            c["standby: IF=1 on the return"] = bool(m) and m.group(5) == "1"
            self.stick_rw("after standby", 3)

            n0 = len(self.log())
            m, new = self.apm("D", "two suspends at once")
            time.sleep(5)
            new = unweave(self.log()[n0:])
            stops = [x.start() for x in APM_STOP.finditer(new)]
            starts = [x.start() for x in APM_START.finditer(new)]
            c["two suspends: the BIOS answered CF=0, IF=1"] = bool(m) and m.group(1) == "0" and m.group(5) == "1"
            c["two suspends: two stops and two starts"] = len(stops) == 2 and len(starts) == 2
            c["two suspends: the second stop after the first start"] = len(stops) == 2 and bool(starts) and \
                starts[0] < stops[1]
            c["two suspends: each stop before BIOS before start"] = \
                apm_cycles(new, self.controllers, count=2)
            self.res["steps"]["two suspends at once"]["stop_asked_during_start"] = \
                "the stop asked during the start" in new
            self.stick_rw("after two suspends", 8)

            n0 = len(self.log())
            m, new = self.apm("O", "one device", fresh=False)
            time.sleep(2)
            c["one device: no stop"] = "dos: apm:" not in self.log()[n0:]

            if a.fake:
                m, new = self.apm("L", "suspend with loss")
                c["loss: PCI registers written back"] = APM_PCI_RESTORE.search(new) is not None
                c["loss: the command register written back last, after the base address registers"] = \
                    apm_cycles(new, self.controllers, loss=True)
                self.stick_rw("after loss", 4)
                m, new = self.apm("Z", "suspend then resume event")
                c["suspend then event: BX=0003"] = bool(m) and m.group(3) == "0003"
                c["suspend then event: IF=1 on the event's return"] = bool(m) and m.group(5) == "1"
                c["suspend then event: one stop and one start, the event nothing more"] = \
                    apm_cycles(new, self.controllers) and (apm_order(
                        new, APM_BIOS, APM_EVENT_SEEN, APM_START) or apm_order(
                        new, APM_BIOS, APM_START, APM_EVENT_SEEN)) and not APM_EVENT_UNSEEN.search(new)
                time.sleep(7)
                m, new = self.apm("R", "resume event without stop")
                c["resume event later: stopped and started afresh"] = \
                    apm_order(new, APM_EVENT_UNSEEN, APM_STOP, APM_START)
                c["resume event later: IF=1 on the return"] = bool(m) and m.group(5) == "1"
                self.stick_rw("after resume event", 5)

            if a.fake and a.powerloss:
                m, new = self.apm("P", "suspend with power lost")
                resets = new.count("apmfake: reset by its registers")
                self.res["steps"]["suspend with power lost"]["apmfake_lines"] = \
                    [ln for ln in new.splitlines() if ln.startswith("apmfake:")]
                v86 = "apmfake: virtual-8086 mode" in new
                memhc = {"uhci": 0, "ohci": 1, "ehci": 1, "ich9": 1, "xhci": 1}[a.hc]
                if a.mem == "raw":
                    c["power lost: each memory-mapped controller reset by its registers"] = resets == memhc
                    if a.cpu != "486":
                        c["power lost: the time stamp counter written zero"] = \
                            "apmfake: the time stamp counter written zero" in new
                else:
                    c["power lost: virtual-8086 mode said, nothing reset by registers"] = v86 and resets == 0
                c["power lost: no reset failed"] = "apmfake: FAILED" not in new
                c["power lost: PCI registers written back"] = APM_PCI_RESTORE.search(new) is not None
                self.stick_rw("after power lost", 10)
            if a.fake and a.timed:
                self.timed()
            if a.system == "fd14":
                n0 = len(self.log())
                self.cmd("FDAPM SUSPEND", None, "FDAPM SUSPEND", timeout=60, stop=True)
                self.wait_log(APM_START, n0, 20)
                new = unweave(self.log()[n0:])
                c["FDAPM SUSPEND: the image's start made"] = apm_cycles(new, self.controllers)
                self.res["steps"]["FDAPM SUSPEND"]["apm_lines"] = [ln for ln in new.splitlines()
                                                                  if "APM" in ln or "apm" in ln]
                time.sleep(5)
                self.stick_rw("after FDAPM", 6)
            if a.power:
                self.cmd("POWER", None, "POWER report")
                self.apm("S", "suspend with POWER")
                self.stick_rw("after POWER suspend", 7)
            for k in range(a.cycles):
                self.apm("S", "cycle %d" % (k + 1))
                self.cmd("DIR D:\\", "STICK +TXT|STICK\\.TXT", "cycle %d DIR D" % (k + 1))
            # the figures after the cycles: the heap and the DMA pages
            time.sleep(14)
            figs = re.findall(r"dos: figures every 128 passes: heap .*", self.log())
            self.res["figures_last"] = figs[-1] if figs else None
            self.res["figures_first_boot"] = (re.findall(r"dos: figures after the boot wait: heap .*",
                                                         self.log()) or [None])[0]
        finally:
            tail.stop = True
            self.stop()
            if a.late or a.mask_owed:   # these readings return early from the steps
                self.compare()
        self.compare()

    def owed_flow(self):
        """/IRQ on a test core that never proves a UHCI interrupt mask (record 0004, section 17): the
        controller is stopped and kept down, its line kept closed and the BIOS hand-back refused. The
        first suspend's stop is answered, the BIOS called and returned CF=0, IF=1, the controller not
        started again, its disk removed. The driver then has nothing running (its polls are off), so a
        second suspend goes to the BIOS with no stop of the driver's and no start, and the system goes
        on: no hang. The reading is of a single UHCI controller, which is the one kept."""
        c = self.res["checks"]
        c["owed: the controller is a UHCI"] = self.a.hc == "uhci"
        n0 = len(self.log())

        m, _ = self.apm("S", "owed suspend 1", fresh=False, settle=8)
        new = unweave(self.log()[n0:])
        self.usb_down = True
        t = "owed suspend 1"
        c[t + ": the BIOS answered CF=0, IF=1"] = bool(m) and m.group(1) == "0" and m.group(5) == "1"
        c[t + ": the stop asked"] = "dos: apm: the stop asked" in new
        stops = list(APM_STOP.finditer(new))
        c[t + ": one stop answered, the one controller kept"] = \
            len(stops) == 1 and stops[0][1] == "1" and not stops[0][2]
        c[t + ": the stop acknowledged before the BIOS was called"] = apm_order(new, APM_STOP_ACK, APM_BIOS)
        c[t + ": the mask said unproven"] = "its interrupt mask was not proven" in new
        starts = list(APM_START.finditer(new))
        c[t + ": started afresh: 0"] = len(starts) == 1 and int(starts[0][1]) == 0
        c[t + ": the controller not started again"] = APM_HC_START.search(new) is None
        c[t + ": the disk removed"] = "dos: blk: D: removed" in new or "the disk is gone" in new
        c[t + ": the owed report on the screen"] = any("interrupt mask unproven" in r for r in self.screen())
        n0 = len(self.log())
        m, _ = self.apm("S", "owed suspend 2", fresh=False)
        time.sleep(6)
        new = unweave(self.log()[n0:])
        t = "owed suspend 2"
        c[t + ": the BIOS answered CF=0, IF=1"] = bool(m) and m.group(1) == "0" and m.group(5) == "1"
        c[t + ": no stop and no start of the driver's"] = \
            "dos: apm:" not in new and APM_HC_START.search(new) is None and APM_START.search(new) is None
        c["owed: the prompt back after both suspends"] = self.prompt_back(20)
        c["owed: no hang, DOS still answering"] = bool(self.cmd("VER", "DOS|FreeDOS|MS-DOS", "owed VER")[0])

    @staticmethod
    def qrow(rows):
        """APMCALL Q's line: APMFAKE.SYS's counts; SI the timed suspend's answer"""
        for r in rows:
            m = re.search(QROW, r)
            if m:
                si = int(m.group(4), 16)
                return dict(losses=int(m.group(1), 16), events=int(m.group(2), 16),
                            resets=int(m.group(3), 16), timed_made=bool(si & 0x8000), timed_cf=si & 1,
                            timed_ah="%02X" % ((si >> 8) & 0x7F), tsc_zeroed=int(m.group(5), 16),
                            row=m.group(0))
        return None

    def timed_served(self, n0, q, timeout=20):
        """whether the log from n0 on has the one timed suspend that q, APMCALL Q's answer,
        is of, and that log, from the suspend on where it has it. APMFAKE.SYS keeps an earlier answer until it is armed again, so its own two
        lines are wanted, once each and without carry, the driver's stop and the BIOS's
        return between them, and from there one whole stop and start. The start is the
        worker's and can come after the program's end: it is waited for"""
        if not q or not q["timed_made"] or q["timed_cf"]:
            return False, unweave(self.log()[n0:])
        t0 = time.time()
        while True:
            log = unweave(self.log()[n0:])
            if log.count(TIMED_MADE) == 1 and log.count(TIMED_BACK) == 1:
                begin, end = log.index(TIMED_MADE), log.index(TIMED_BACK)
                back = re.compile(r"CF=0 AH=([0-9A-F]{2})\r?$", re.M).match(log, end + len(TIMED_BACK))
                bios = APM_BIOS.search(log, begin)
                # the hook gives its caller what the BIOS answered it
                if (begin < end and back and bios
                        and bios.group(0).rstrip().endswith(", CF=0 AH=" + back.group(1)) and "%02X" % (int(back.group(1), 16) & 0x7F) == q["timed_ah"]
                        and apm_order(log[begin:end], APM_STOP_ACK, APM_BIOS)
                        and apm_cycles(log[begin:], self.controllers)):
                    return True, log[begin:]
            if time.time() - t0 >= timeout:
                return False, log
            time.sleep(0.5)

    @staticmethod
    def batch_ended(output):
        """the batch's last call ran to its end: its last two rows are APMCALL Q's line
        and APM END, the arming call's APM END standing above them"""
        rows = [r.strip() for r in output or []]
        return rows[-1:] == ["APM END"] and len(rows) > 1 and re.search(QROW, rows[-2]) is not None

    def timed_copy(self, label, bat):
        """a batch file that arms a timed suspend and copies at once; a critical
        error's prompt answered with R; the driver's lines kept"""
        c = self.res["checks"]
        n0 = len(self.log())
        self.type_command("CLS", label + " clear screen")
        time.sleep(1)
        before = self.screen()
        command = "C:\\RDCU\\%s" % bat
        self.type_command(command, label, stop=True)
        t0 = time.time()
        retries = 0
        seen = []
        while time.time() - t0 < 300:
            rows = self.screen()
            last = [r.rstrip() for r in rows if r.strip()][-1:] or [""]
            # a prompt waiting: the last line is it, ending with its question mark
            if re.search(r"(Abort|Retry|Fail|Ignore)[^?]*\?$", last[0], re.I):
                seen.append([r.rstrip() for r in rows if r.strip()][-6:])
                retries += 1
                if retries > 10:
                    break
                # The retry delay already gives the USB poll time to see the release.
                with self.keyboard_window("%s retry %d" % (label, retries), wait_release=False) as keyboard:
                    H.type_text(keyboard, "R")
                    time.sleep(3)
                continue
            if self.batch_ended(H.command_output(rows, before, command.lower())):
                break
            time.sleep(0.5)
        self.res["steps"].setdefault(label, {})["seconds"] = round(time.time() - t0, 1)
        time.sleep(1.5)
        rows = self.keep(label)
        # an older answer can still stand above this command's echo
        output = H.command_output(rows, before, command.lower(), label=label)
        done = self.batch_ended(output)
        q = self.qrow(output[-2:]) if done else None
        made, new = self.timed_served(n0, q)
        self.res["steps"][label].update(
            typed=bat, finished=done, critical_error_prompts=retries, prompts_seen=seen, fake=q,
            rows=[r.rstrip() for r in rows if r.strip()][-10:],
            apm_lines=[ln for ln in new.splitlines() if "APM" in ln or "apm" in ln],
            device_lines=[ln for ln in new.splitlines() if "dos: device" in ln and ("on " in ln or "gone" in ln)])
        c["%s: the batch ran to its end" % label] = done
        c["%s: the timed suspend was made from the timer" % label] = made
        self.timed_copies.append(label)
        return q, new

    def timed(self):
        c = self.res["checks"]
        n0 = len(self.log())
        self.cmd("C:\\RDCU\\APMCALL T18", "APM END", "timed suspend armed at the prompt", stop=True)
        time.sleep(4)
        _, _, output = self.cmd("C:\\RDCU\\APMCALL Q", "APM END", "timed suspend at the prompt, the answer")
        q = self.qrow(output)
        self.res["steps"]["timed suspend at the prompt, the answer"]["fake"] = q
        c["timed at the prompt: made, CF=0"], new = self.timed_served(n0, q)
        c["timed at the prompt: the image's stop and start"] = apm_cycles(new, self.controllers)
        self.res["steps"]["timed suspend armed at the prompt"]["apm_lines"] = \
            [ln for ln in new.splitlines() if "APM" in ln or "apm" in ln]
        self.stick_rw("after the timed suspend", 11)
        self.timed_copy("timed suspend during a copy to the stick", "TCOPYW.BAT")
        self.timed_copy("timed suspend during a copy from the stick", "TCOPYR.BAT")
        self.stick_rw("after the timed copies", 13)

    def refusal(self, boot):
        c = self.res["checks"]
        rows = "\n".join(boot)
        c["the refusal on the screen"] = "is built for core contract" in rows
        c["the refusal in the log"] = "is built for core contract" in self.log()
        self.res["refusal_rows"] = [r for r in boot if "RDCU" in r]
        self.stop()
        memc = H.get_file(self.disk, "/RDCU/MEMC.TXT")
        txt = memc.decode("ascii", "replace") if memc else ""
        self.res["memc"] = txt[-1500:]
        c["the driver not resident (MEM /C)"] = bool(txt) and "RDCUDOS" not in txt.upper()

    def compare(self):
        c = self.res["checks"]
        for n in self.written:
            w = H.get_vol(self.stick, "W%d.BIN" % n)
            r = H.get_file(self.disk, "/RDCU/R%d.BIN" % n)
            c["W%d.BIN on the stick equal" % n] = w == self.f64k
            c["R%d.BIN on C: equal" % n] = r == self.f64k
        if self.timed_copies:
            w = H.get_vol(self.stick, "BIG.BIN")
            r = H.get_file(self.disk, "/RDCU/BIGR.BIN")
            c["BIG.BIN on the stick equal (the copy with the timed suspend)"] = w == self.f4m
            c["BIGR.BIN on C: equal (the copy from the stick with the timed suspend)"] = r == self.f4s
            self.res["big_bin_bytes"] = None if w is None else len(w)
            self.res["bigr_bin_bytes"] = None if r is None else len(r)
            fat = fat16_check(self.stick)
            self.res["stick_fat"] = fat
            c["the stick's FAT after the timed copies: both copies equal"] = fat["fats_equal"]
            c["the stick's FAT after the timed copies: no lost cluster"] = fat["lost"] == 0
            c["the stick's FAT after the timed copies: each chain as long as its file"] = not fat["bad_chains"]
            c["the stick's FAT after the timed copies: no cycle, cross-link or chain without its end"] =                 not fat["faults"]


def fat16_check(path):
    """the stick's FAT16 read on the host: both FATs equal; the clusters in use not
    reached from the root directory or a directory below it (lost); the files
    whose chain is not as long as their size says; and each chain's faults: a
    cluster met twice in it (a cycle), a cluster outside the volume, a free or
    bad cluster in it, an end that is not an end-of-chain mark, a cluster in
    the chains of two entries (cross-linked), and a directory met again (not
    entered a second time)"""
    import struct
    with open(path, "rb") as f:
        img = f.read()
    base = 63 * 512
    bps, spc, rsv, nf, nroot, _, _, spf = struct.unpack_from("<HBHBHHBH", img, base + 11)
    fat0 = base + rsv * bps
    fats = [img[fat0 + i * spf * bps: fat0 + (i + 1) * spf * bps] for i in range(nf)]
    fat = struct.unpack_from("<%dH" % (spf * bps // 2), fats[0])
    root = fat0 + nf * spf * bps
    data = root + nroot * 32
    csize = spc * bps
    total = (len(img) - data) // csize + 2
    used = set(k for k in range(2, min(total, len(fat))) if fat[k] not in (0, 0xFFF7))
    seen, bad, files, faults, owner = set(), [], [], [], {}
    dirs = set()                        # the directories entered, by first cluster
    last = min(total, len(fat)) - 1

    def chain(c0, who):
        out = []
        c = c0
        while True:
            if c >= 0xFFF8:
                break
            if c < 2 or c > last:
                faults.append([who, "cluster %d outside the volume" % c] if c > last or out else
                              [who, "a free or reserved cluster %d in the chain" % c])
                break
            if c in out:
                faults.append([who, "cycle at cluster %d" % c])
                break
            if c in owner:
                faults.append([who, "cluster %d also in %s" % (c, owner[c])])
            owner[c] = who
            out.append(c)
            nxt = fat[c]
            if nxt == 0 or nxt == 0xFFF7 or nxt == 1:
                faults.append([who, "cluster %d followed by %04x, not an end-of-chain mark" % (c, nxt)])
                break
            c = nxt
        return out

    def walk(entries, where):
        for i in range(0, len(entries), 32):
            e = entries[i:i + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] == 0x0F or e[11] & 0x08:
                continue
            name = e[0:8].decode("ascii", "replace").rstrip() + "." + e[8:11].decode("ascii", "replace").rstrip()
            if name.startswith("."):
                continue
            c0, size = struct.unpack_from("<HI", e, 26)
            ch = chain(c0, where + name) if c0 else []
            seen.update(ch)
            if e[11] & 0x10:
                if c0 in dirs:
                    faults.append([where + name, "directory at cluster %d met again: not entered" % c0])
                    continue
                dirs.add(c0)
                sub = b"".join(img[data + (c - 2) * csize: data + (c - 1) * csize] for c in ch)
                walk(sub, where + name + "\\")
            else:
                files.append([where + name, size, len(ch)])
                if len(ch) != (size + csize - 1) // csize:
                    bad.append([where + name, size, len(ch)])

    walk(img[root:data], "\\")
    lost = sorted(used - seen)
    return dict(fats_equal=all(x == fats[0] for x in fats), lost=len(lost), lost_first=lost[:8],
                bad_chains=bad, faults=faults, files=files)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--base", required=True)
    p.add_argument("--system", required=True, choices=sorted(H.SYSTEMS))
    p.add_argument("--mem", default="raw", choices=["raw", "vcpi"])
    p.add_argument("--driver", required=True)
    p.add_argument("--run", required=True)
    p.add_argument("--hc", default="ehci", choices=["uhci", "ohci", "ehci", "ich9", "xhci"])
    p.add_argument("--qemu", default="qemu-system-i386")
    p.add_argument("--port", type=int, default=4460)
    p.add_argument("--nasm")
    p.add_argument("--cpu", default="pentium")
    p.add_argument("--fake", action="store_true")
    p.add_argument("--power", action="store_true")
    p.add_argument("--core")
    p.add_argument("--cycles", type=int, default=0)
    p.add_argument("--late", action="store_true")
    p.add_argument("--irq", action="store_true")
    p.add_argument("--mask-owed", action="store_true")
    p.add_argument("--powerloss", action="store_true")
    p.add_argument("--timed", action="store_true")
    a = p.parse_args()
    if a.mask_owed and not a.irq:
        p.error("--mask-owed is for a reading with /IRQ")
    r = Apm(a)
    try:
        r.go()
    finally:
        with open(os.path.join(r.dir, "result.json"), "w") as f:
            json.dump(r.res, f, indent=1)
    c = r.res["checks"]
    print("%d of %d checks" % (sum(1 for v in c.values() if v), len(c)))
    for k, v in c.items():
        if not v:
            print("FAILED: " + k)
    H.print_failed_to_run(r.res)
    return 0 if all(c.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
