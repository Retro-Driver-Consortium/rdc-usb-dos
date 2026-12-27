#!/usr/bin/env python3
"""rstrun.py - one reading of the DOS driver's stop at a restart in QEMU (design
record 0019; design record 0002, section 7.3; roadmap tasks 1.3 and 3.4).

Test code, not a driver of this project. It is apmrun.py's run (beside this file:
its overlay over an installed DOS guest's disk image, which is only read, its
QEMU, its USB keyboard and stick, its checks typed through QMP) with RTCSTOP.COM
(rtcstop.asm, assembled here with NASM: --nasm, else the environment variable
NASM) and QEMU's trace event scsi_req_parsed in the run's trace file, from which
the SYNCHRONIZE CACHE commands (command 53) the stick received are counted. Every
path is an argument; nothing here names a machine. Python 3 with pyfatfs.

    python rstrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        --hc uhci|ohci|ehci|ich9|xhci [--ps2] [--stacks0] [--only-int19] [--no-driver]
        [--host-contract] [--legsup bios|stuck --bios-dir DIR]
        [--k-then-b] [--resume-restart] [--qemu EXE] [--port N] [--nasm EXE] [--cpu MODEL]
    python rstrun.py --recheck RUNDIR
    python rstrun.py --recheck-resume RUNDIR...

--host-contract checks the EHCI stop and hand-back at the hardware boundary:
the QEMU trace must show the cache command, halt, reset, and OS Owned clear.
--legsup adds an EHCI firmware model (cooperative or unresponsive), and checks
its ownership trace and the driver's forced-takeover message.

What it reads, after the boot and the stick's first reading (DIR, a file written
to it and read back):
- RTCSTOP K: a Ctrl+Alt+Del the BIOS's keyboard intercept sees and that no restart
  follows (INT 15h AX=4F53h, carry set, Ctrl and Alt down for the call). The
  shell's restart line, the flush before the stop, the stop, the BIOS hand-back,
  the gate closed; 18 ticks later the gate open and the start owed, then made; the
  stick and the keyboard again;
- a file written to the stick and, at once, Ctrl+Alt+Del: the shell's line, the
  flush, the stop and the hand-back before the next loading; what the next
  loading found; the stick again. The USB capture must show the chord's make
  before QEMU's reset timestamp, which can cut off its releases;
- last, RTCSTOP B: INT 19h. The shell's line, the flush, the stop, the hand-back
  and each vector put back or left; whether the start INT 19h makes reaches
  DOS's prompt (a check with --stacks0, otherwise only kept), and if it does,
  what the next loading found, compared with the registers recorded after the
  stop, and the stick again;
- the files written read back on the host and compared.
The rig checks test commands against the USB keyboard's capture after QEMU
stops. It leaves out the USB check while a mask-owed stop leaves USB down.
--ps2 binds the USB keyboard to a second display, so that every key of the run,
the Ctrl+Alt+Del included, goes to the PS/2 keyboard (as irqbase.py --ps2); the
check that the commands were typed on the USB keyboard is then left out.
--stacks0 adds STACKS=0,0 to CONFIG.SYS (MS-DOS: no stacks of DOS's on the
hardware interrupts). --only-int19: the boot, then RTCSTOP B and whether DOS's
prompt comes again, nothing else; with --no-driver the driver is not loaded (the
measure of what INT 19h does without it).
--k-then-b: the boot, then KB.BAT, RTCSTOP K and at once RTCSTOP B: INT 19h within
the 18 ticks after a Ctrl+Alt+Del no restart followed. Read: the second stop not
made, the gate closed for good, and no start of the image after it.
--resume-restart (design record 0019, questions 544 and 592): the driver of
--driver is a reading's build of the shell with RDCU_TEST_RSTNH (1, 2 or 3),
APMFAKE.SYS loaded before it. The boot and the stick's first reading, then
APMCALL R, a resume event no stop of the driver's came before, whose stop with no
hand-back the test build interrupts once with the stop of a Ctrl+Alt+Del in the
keyboard intercept that no restart follows (1: after the stop's first call, the
stop asked and not made; 2: after the call that answers it stopped, made with no
hand-back); with 3, that stop made, the event's start calls taken as refused, so
that the start is owed, and then the restart's stop. Read: the restart's stop
owes the hand-back and makes it (1: in that stop, or alone after it where the
stop was made in its first call; 2 and 3: alone, after it), no "start follows at
once" line between the test's line and the gate's closing, the gate opened 18
ticks later; no start asked or made before the gate's opening; the image's lines
split at its first "the start asked" after the closing (none is drained while
the gate is closed, so its lines can come after the shell's opening line), with
exact counts: before it one flush, one shutdown, one hand-back and no start; from
it, for case 1 the owed start and the resume event's own stop (one more flush and
shutdown, no hand-back) and start, for cases 2 and 3 one start and nothing else;
with 3, the restart's stop finding no start asked; SYNCHRONIZE CACHE at the stick
2 for case 1 and 1 otherwise; no second loading, and the stick again.
--recheck-resume: those checks of the log and the counts made again, with no guest,
on the run folders of earlier --resume-restart runs (their e9.log from the resume
event's line, and the counts their result.json kept); exit code 1 where one fails.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H  # noqa: E402
import apmrun  # noqa: E402
from irqbase import DiskView, fat_on, Tail  # noqa: E402

LOADING = "dos: worker: started"
HEADS = {
    "key": (r"shell: restart: (?:stopping for a restart|"
            r"Ctrl\+Alt\+Del in the keyboard intercept: stopping the controllers)"),
    "int19": r"shell: restart: INT 19h",
}
FLUSH = r"before the stop: \d+ disk\(s\) flushed"
DOWN = r"dos: apm: the controllers stopped in \d+ ms"
BACK = r"dos: apm: the BIOS hand-back made after the stop, for the restart"
NOT_BACK = r"not handed back to the BIOS|the BIOS hand-back was not made|contained at the host, no BIOS hand-back"
START = r"dos: apm: the controllers started afresh: \d+ in \d+ ms"


def ORDER(head):
    """the stop at a restart's lines, in their order"""
    # the worker's stop line ("the controllers stopped in N ms") IS written, but it reaches the log
    # after the shell's gate line, or not before the restart takes the machine: it is not ordered
    # here (DOWN counts it where the run goes on)
    return [head, r"dos: apm: the stop asked", r"before the stop: \d+ disk\(s\) flushed",
            r"shell: restart: stopped; the gate closed"]


class Rst(apmrun.Apm):
    def __init__(self, a):
        a.fake = a.power = a.powerloss = a.timed = False
        a.core = None
        a.late = False
        a.cycles = 0
        apmrun.Apm.__init__(self, a)
        self.trace = os.path.join(self.dir, "scsi.trace")
        if a.host_contract:
            self.trace = os.path.join(self.dir, "restart.trace")
            self.res["legsup"] = a.legsup
        self.timed_copies = []          # apmrun.Apm.compare reads it
        self.res.update(ps2=a.ps2, stacks0=a.stacks0, only_int19=a.only_int19, no_driver=a.no_driver,
                        k_then_b=a.k_then_b, resume_restart=a.resume_restart,
                        restarts={})

    def start(self):
        # apmrun's QEMU line, with the trace and, for --ps2, the USB keyboard on a
        # second display
        real = subprocess.Popen
        a = self.a
        trace = self.trace

        def popen(cmd, **kw):
            cmd = list(cmd)
            if a.ps2:
                i = cmd.index("usb-kbd,id=kbd0,bus=hc0.0,port=%s" % self.kport)
                cmd[i] += ",display=vga1"
                cmd[i - 1:i - 1] = ["-device", "secondary-vga,id=vga1"]
            cmd += ["-trace", "scsi_req_parsed", "-D", trace, "-msg", "timestamp=on"]
            if a.host_contract:
                for event in ("usb_ehci_usbsts", "usb_ehci_opreg_write", "pci_cfg_write"):
                    cmd += ["-trace", event]
            if a.legsup:
                i = cmd.index("usb-ehci,id=hc0")
                cmd[i] += ",x-legsup=" + a.legsup
                cmd += ["-L", a.bios_dir, "-trace", "usb_legsup"]
            with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
                f.write(" ".join(cmd) + "\n")
            return real(cmd, **kw)
        apmrun.subprocess.Popen = popen
        try:
            apmrun.Apm.start(self)
        finally:
            apmrun.subprocess.Popen = real

    def keep(self, label):
        rows = super().keep(label)
        if self.a.host_contract:
            self.q.cmd("screendump", filename=os.path.join(
                self.dir, "%02d-%s.png" % (self.n, label.replace(" ", "-").replace("+", "-"))), format="png")
        return rows

    def config(self):
        t = H.config_sys(self.a.system, self.a.mem, driver=not self.a.no_driver)
        if self.a.irq and not self.a.no_driver:
            drv = "DEVICE=C:\\RDCU\\RDCUDOS.SYS"
            t = t.replace(drv, drv + " /IRQ")       # the controller's interrupt: its line, its stop and its mask
        if self.a.stacks0:
            t = t.replace("FILES=30", "STACKS=0,0\r\nFILES=30")
        if self.a.resume_restart:
            drv = "DEVICE=C:\\RDCU\\RDCUDOS.SYS"
            t = t.replace(drv, "DEVICE=C:\\RDCU\\APMFAKE.SYS\r\n" + drv)
        return t

    def resume_restart(self):
        """a Ctrl+Alt+Del's stop made by the test build in a resume event's stop, or (case 3)
        after its start was refused"""
        c = self.res["checks"]
        self.q.cmd("device_add", driver="usb-storage", id="stk", drive="sp", bus="hc0.0", port=self.sport)
        time.sleep(6)
        self.stick_rw("before", 1)
        n0 = len(self.log())
        s0 = self.syncs()
        self.cmd("C:\\RDCU\\APMCALL R", "APM END", "resume event", stop=True)
        c["resume: the gate open after 18 ticks, the start owed"] = self.wait_log(
            r"shell: restart: none followed in 18 ticks: the gate open, the start owed", n0, 30)
        c["resume: the start made"] = self.wait_log(START, n0, 40)
        case = test_case(self.log()[n0:])
        if case == "1":
            # the resume event's own stop and start follow the owed start
            self.wait_log(START + r"[\s\S]*" + START, n0, 40)
        time.sleep(6)
        new = self.log()[n0:]
        s1 = self.syncs()
        self.res["resume_restart_case"] = resume_checks(c, new, s0, s1)
        self.res["restarts"]["resume event"] = dict(
            syncs=[s0, s1],
            lines=[ln for ln in new.splitlines() if re.search(
                r"shell: restart|shell: APM|shell: test|dos: apm|flushed|flush its cache|BIOS hand-back|LEGSUP|"
                r"relinquish|nothing owed|no USB Legacy|after the stop|after the hand-back", ln)])
        c["resume: no second loading"] = LOADING not in new
        self.stick_rw("after the resume event", 2)

    def only_int19(self):
        """the measure: INT 19h alone, and whether DOS's prompt comes again"""
        self.type_command("CLS", "INT 19h clear screen")
        time.sleep(1)
        self.type_int19()
        self.res["vector_lines"] = [ln for ln in self.log().splitlines()
                                    if re.search(r"shell: restart", ln)]
        self.res["int19_prompt_again"] = self.prompt_or_not()

    def type_int19(self):
        self.type_command("C:\\RDCU\\RTCSTOP B", "INT 19h", stop=True, settle=15)

    def prompt_or_not(self):
        """whether DOS's prompt comes back within 240 s; QEMU is ended at 300 s
        whatever its monitor does, so that a start that hangs ends the run"""
        t = threading.Timer(300, self.proc.kill)
        t.start()
        try:
            back = self.wait_rows(H.MARK, 240)
            self.keep("after INT 19h")
        except Exception as e:      # QEMU ended by the timer
            self.res["int19_wait_error"] = str(e)
            back = False
        finally:
            t.cancel()
        return back

    def k_then_b(self):
        """INT 19h within the 18 ticks after a Ctrl+Alt+Del no restart followed"""
        c = self.res["checks"]
        n0 = len(self.log())
        self.type_command("CLS", "K then B clear screen")
        time.sleep(1)

        def stop_checks():
            new = self.log()[n0:].split(LOADING, 1)[0]
            one_stop = (new.count("shell: restart: stopped; the gate closed") == 1
                        and re.search(HEADS["key"], new) is not None)
            closed = "shell: restart: INT 19h after the stop: the gate closed for good" in new
            return one_stop, closed

        self.type_command("C:\\RDCU\\KB", "K then B", stop=True, settle=15)
        c["K then B: one stop, for the Ctrl+Alt+Del"], c["K then B: the gate closed for good at INT 19h"] = stop_checks()
        self.res["int19_prompt_again"] = self.prompt_or_not()
        new = self.log()[n0:]
        k = new.find(LOADING)
        before = new[:k] if k >= 0 else new
        c["K then B: the gate not opened again"] = "none followed in 18 ticks" not in before
        c["K then B: no start of the image after the stop"] = re.search(r"dos: apm: start \d+:", before) is None
        self.res["k_then_b_lines"] = [ln for ln in before.splitlines() if re.search(r"shell: restart|dos: apm", ln)]

    def syncs(self):
        try:
            with open(self.trace, "rb") as f:
                return len(re.findall(rb"scsi_req_parsed .*command 53\b", f.read()))
        except OSError:
            return 0

    def order(self, new, pats):
        """each pattern found in new, each after the one before it"""
        at = 0
        for p in pats:
            m = re.compile(p).search(new, at)
            if not m:
                return False
            at = m.end()
        return True

    def controller_stop(self, label, new, s0, s1):
        c = self.res["checks"]
        with open(self.trace, encoding="ascii", errors="replace") as f:
            trace = f.read()
        parts = re.split(r"scsi_req_parsed .*command 53\b", trace)
        stop = parts[s1] if s1 == s0 + 1 and s1 < len(parts) else ""
        halt = r"usb_ehci_usbsts usbsts HALT 1\b"
        reset = r"usb_ehci_opreg_write .*\[USBCMD\] = 0x2\b"
        relinquish = r"pci_cfg_write usb-ehci .* @0x6b <- 0x0\b"
        c[label + ": trace shows the EHCI halt, reset and OS Owned clear"] = self.order(
            stop, [halt, reset, relinquish])
        snap = re.search(r"dos: EHCI at \w+ after the stop: [^\n]*?legacy support (\w+), [^\n]*?status (\w+)", new)
        if snap:
            c[label + ": stopped register snapshot confirms the halt and ownership clear"] = \
                not (int(snap.group(1), 16) & 0x01000000) and bool(int(snap.group(2), 16) & 0x1000)
        if self.a.legsup:
            returned = "os lets go, smm took back USBLEGSUP=0x00010001"
            c[label + ": the model's SMM owner took EHCI back"] = self.order(
                stop, [halt, reset, relinquish, re.escape(returned)])
        self.res.setdefault("controller_stop_trace", {})[label] = [
            line for line in stop.splitlines() if re.search(halt + "|" + reset + "|" + relinquish + "|usb_legsup", line)
        ][:35]

    def stop_seen(self, label, new, how, s0, s1, flush=True):
        """the checks of one stop at a restart, in the log's new lines"""
        c = self.res["checks"]
        head = HEADS[how]
        c[label + ": the shell's restart line"] = re.search(head, new) is not None
        if self.a.host_contract:
            c[label + ": stop asked, one disk flushed without errors, gate closed in order"] = self.order(new, [
                head, r"dos: apm: the stop asked",
                r"before the stop: 1 disk\(s\) flushed, 0 not, 0 passed over at the bound",
                r"shell: restart: stopped; the gate closed"])
            c[label + ": no halt, stop or hand-back failure"] = not re.search(
                r"halt was not proven|halted, fenced and kept|hand-back was not made|"
                r"stop not answered|no BIOS hand-back|after the bound|every controller fenced|"
                r"hand-back after the stop not made within the bound", new)
            self.controller_stop(label, new, s0, s1)
        else:
            c[label + ": flushed, stopped, handed back, the gate closed, in that order"] = self.order(new, ORDER(head))
            if self.a.mask_owed:
                # the test core never proves the UHCI mask: the driver said so at its loading (once)
                # and refuses the hand-back; the loading's whole log is read
                c[label + ": the mask owed: contained, the hand-back refused"] = re.search(NOT_BACK, self.log()) is not None
            else:
                c[label + ": no hand-back refusal"] = re.search(NOT_BACK, new) is None
        # after the hand-back the image marks itself stopped, and the shell, answered, may close the
        # gate before the worker writes the registers after the stop and its last line (kept, not checked)
        self.res.setdefault("image_after_lines", {})[label] = [
            re.search(r"dos: (UHCI|OHCI|EHCI|xHCI) \S+ after the stop", new) is not None,
            re.search(DOWN, new) is not None]
        if flush:
            c[label + ": the stick's cache flushed"] = re.search(r"slot \d+: the device flushed its cache", new) is not None
            c[label + ": one SYNCHRONIZE CACHE at the stick"] = s1 - s0 == 1
        else:
            # the controller is already down and its disk gone: nothing to flush
            c[label + ": no flush, the stick already gone"] = s1 == s0 and "device flushed its cache" not in new
        self.res["restarts"][label] = dict(
            syncs=[s0, s1],
            lines=[ln for ln in new.splitlines() if re.search(
                r"shell: restart|shell: APM|dos: apm|flushed|flush its cache|BIOS hand-back|LEGSUP|relinquish|"
                r"nothing owed|no USB Legacy|after the stop", ln)])

    def found(self, new):
        """the controllers' registers as the next loading found them"""
        marker = "dos: worker: started, on the host contract" if self.a.host_contract else LOADING
        k = new.find(marker)
        tail = new[k:] if k >= 0 else ""
        return [ln for ln in tail.splitlines() if re.search(r"dos: (UHCI|OHCI|EHCI|xHCI) .* as found", ln)]

    def go(self):
        """apmrun.Apm.go's set-up (the overlay, the files, the stick, QEMU), then body"""
        a = self.a
        c = self.res["checks"]
        qdir = os.path.dirname(shutil.which(a.qemu) or a.qemu)
        self.qemu_img = os.path.join(qdir, "qemu-img")
        H.QEMU_IMG = self.qemu_img    # Apm.compare reads the same overlay through hostrun.
        if os.path.exists(self.disk):
            os.remove(self.disk)
        subprocess.check_call([self.qemu_img, "create", "-q", "-f", "qcow2", "-b", os.path.abspath(a.base),
                               "-F", "raw", self.disk])
        self.f64k = H.gen_data(apmrun.KB64, 4242)
        files = {
            "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
            "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
            "/RDCU/RTCSTOP.COM": self.asm("RTCSTOP.COM", "rtcstop.asm"),
            "/RDCU/F64K.BIN": self.f64k,
            "/RDCU/KB.BAT": b"C:\\RDCU\\RTCSTOP K\r\nC:\\RDCU\\RTCSTOP B\r\n",
            "/RDCU/APMCALL.COM": self.asm("APMCALL.COM", "apmcall.asm"),
            "/RDCU/APMFAKE.SYS": self.asm("APMFAKE.SYS", "apmfake.asm"),
            "/" + H.SYSTEMS[a.system]["config"]: self.config().encode("ascii"),
            "/" + H.SYSTEMS[a.system]["autoexec"]: H.autoexec(a.system).encode("ascii")}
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
        H.make_vol(self.stick, 64, False, {"STICK.TXT": b"a stick for the restart readings\r\n"}, "RDCURST")
        self.written = []
        self.start()
        tail = Tail(self.e9)
        tail.start()
        try:
            c["prompt after boot"] = self.wait_rows(H.MARK, 300)
            time.sleep(4)
            self.keep("boot")
            self.body()
        finally:
            tail.stop = True
            self.stop()
        self.compare()

    def compare(self):
        apmrun.Apm.compare(self)
        for k in getattr(self, "only_written", []):
            self.res["checks"]["W%d.BIN on the stick equal (written before the restart)" % k] = \
                H.get_vol(self.stick, "W%d.BIN" % k) == self.f64k

    def owed_body(self, loading):
        """/IRQ on a test core that never proves a UHCI interrupt mask (record 0004, section 17), at a
        restart: each stop is made and flushed, the gate closed, the driver says the mask is unproven,
        contained at the host with no BIOS hand-back; where no restart follows the controller is not
        started again and DOS goes on (no hang); at a real restart the next loading comes up."""
        c = self.res["checks"]
        n0 = len(self.log())
        s0 = self.syncs()

        self.cmd("C:\\RDCU\\RTCSTOP K", "STOP END", "not made", stop=True)
        c["not made: the gate open after 18 ticks, the start owed"] = self.wait_log(
            r"shell: restart: none followed in 18 ticks: the gate open, the start owed", n0, 30)
        time.sleep(8)
        new = self.log()[n0:]
        self.usb_down = True
        self.stop_seen("not made", new, "key", s0, self.syncs())
        c["not made: no second loading"] = loading not in new
        c["not made: the controller not started again"] = \
            re.search(START, new) is None or re.search(r"started afresh: 0 in", new) is not None
        c["not made: no start of the controller"] = re.search(r"dos: UHCI at \S+: started", new) is None
        c["not made: DOS goes on"] = bool(self.cmd("VER", "version", "owed VER")[0])
        # a Ctrl+Alt+Del that restarts the machine
        n0 = len(self.log())
        s0 = self.syncs()
        self.type_command("CLS", "Ctrl+Alt+Del clear screen")
        time.sleep(1)
        c["Ctrl+Alt+Del: the prompt again"] = self.restart_from_keyboard()
        time.sleep(8)
        self.keep("after Ctrl+Alt+Del")
        new = self.log()[n0:]
        k = new.find(loading)
        self.stop_seen("Ctrl+Alt+Del", new[:k] if k >= 0 else new, "key", s0, self.syncs(), flush=False)
        c["Ctrl+Alt+Del: a second loading"] = k >= 0
        if not self.a.ps2:
            recovered = k >= 0 and c["Ctrl+Alt+Del: the prompt again"] and self.wait_log(
                H.HIDDEV + "keyboard", n0 + k, 30)
            c["Ctrl+Alt+Del: the USB keyboard attached again"] = recovered
            if recovered:
                self.usb_down = False
        # INT 19h
        n0 = len(self.log())
        s0 = self.syncs()
        self.type_command("CLS", "INT 19h clear screen")
        time.sleep(1)
        self.type_int19()
        new = self.log()[n0:]
        k = new.find(loading)
        self.stop_seen("INT 19h", new[:k] if k >= 0 else new, "int19", s0, self.syncs())
        vec = [ln for ln in new.splitlines() if re.search(r"shell: restart: (put back|not this)", ln)]
        c["INT 19h: each vector put back or said left"] = len(vec) >= 8
        back = self.prompt_or_not()
        self.res["int19_prompt_again"] = back
        if back:
            time.sleep(8)
            c["INT 19h: a second loading"] = loading in self.log()[n0:]
        self.res["loadings"] = self.log().count(loading)

    def restart_from_keyboard(self):
        with self.keyboard_window("Ctrl+Alt+Del", until_reset=True) as keyboard:
            keyboard.keys("ctrl", "alt", "delete")
            time.sleep(5)
            return self.wait_rows(H.MARK, 300)

    def body(self):
        c = self.res["checks"]
        loading = "dos: worker: started, on the host contract" if self.a.host_contract else LOADING
        start = r"dos: apm: the controllers started afresh: 1 in \d+ ms" if self.a.host_contract else START
        if self.a.only_int19:
            self.only_int19()
            return
        if self.a.k_then_b:
            self.k_then_b()
            return
        if self.a.resume_restart:
            self.resume_restart()
            return
        self.q.cmd("device_add", driver="usb-storage", id="stk", drive="sp", bus="hc0.0", port=self.sport)
        time.sleep(6)
        self.stick_rw("before", 1)
        first = self.found(self.log())
        self.res["as_found_first"] = first
        if self.a.mask_owed:
            self.owed_body(loading)
            return

        # a Ctrl+Alt+Del the BIOS's intercept sees and that no restart follows
        n0 = len(self.log())
        s0 = self.syncs()
        self.cmd("C:\\RDCU\\RTCSTOP K", "STOP END", "not made", stop=True)
        c["not made: the gate open after 18 ticks, the start owed"] = self.wait_log(
            r"shell: restart: none followed in 18 ticks: the gate open, the start owed", n0, 30)
        c["not made: the start made"] = self.wait_log(start, n0, 30)
        time.sleep(6)
        new = self.log()[n0:]
        self.stop_seen("not made", new, "key", s0, self.syncs())
        c["not made: no second loading"] = loading not in new
        c["not made: the start after the gate opened"] = self.order(new, [
            r"shell: restart: stopped; the gate closed", r"shell: restart: none followed",
            start])
        self.stick_rw("after the restart not made", 2)

        # a file written and at once Ctrl+Alt+Del
        self.cmd("COPY C:\\RDCU\\F64K.BIN D:\\W4.BIN", "copied|=>>", "write before the restart")
        self.only_written = [4]     # written just before the restart; no copy read back
        n0 = len(self.log())
        s0 = self.syncs()
        self.type_command("CLS", "Ctrl+Alt+Del clear screen")
        time.sleep(1)
        c["Ctrl+Alt+Del: the prompt again"] = self.restart_from_keyboard()
        time.sleep(8)
        self.keep("after Ctrl+Alt+Del")
        new = self.log()[n0:]
        k = new.find(loading)
        self.stop_seen("Ctrl+Alt+Del", new[:k] if k >= 0 else new, "key", s0, self.syncs())
        c["Ctrl+Alt+Del: a second loading"] = k >= 0
        self.res["as_found_after_ctrl_alt_del"] = self.found(new)
        self.stick_rw("after Ctrl+Alt+Del", 5)
        # INT 19h
        n0 = len(self.log())
        s0 = self.syncs()
        self.type_command("CLS", "INT 19h clear screen")
        time.sleep(1)
        self.type_int19()
        new = self.log()[n0:]
        k = new.find(loading)
        self.stop_seen("INT 19h", new[:k] if k >= 0 else new, "int19", s0, self.syncs())
        self.res["vector_lines"] = [ln for ln in new.splitlines() if re.search(r"shell: restart: (put back|not this)", ln)]
        c["INT 19h: each vector put back or said left"] = len(self.res["vector_lines"]) >= 8
        back = self.prompt_or_not()
        self.res["int19_prompt_again"] = back
        if self.a.stacks0:
            c["INT 19h: the prompt again"] = back
        if back:
            time.sleep(8)
            new = self.log()[n0:]
            c["INT 19h: a second loading"] = loading in new
            self.res["as_found_after_int19"] = self.found(new)
            self.stick_rw("after INT 19h", 3)

        self.res["loadings"] = self.log().count(loading)
        self.res["hand_back_lines"] = [ln for ln in self.log().splitlines() if "BIOS hand-back" in ln]

        if self.a.legsup:
            with open(self.trace, encoding="ascii", errors="replace") as f:
                trace = f.read()
            first_boot = trace.split("scsi_req_parsed", 1)[0]
            log = self.log()
            ask = r"usb_legsup .* os asks USBLEGSUP=0x01010001"
            released = r"usb_legsup .* smm released USBLEGSUP=0x01000001"
            cleared = r"usb_legsup .* write USBLEGSUP=0x01000001"
            c["firmware: BIOS owned EHCI before the driver requested it"] = bool(re.search(ask, first_boot))
            forcing = "ehci: BIOS did not release controller, forcing"
            if self.a.legsup == "stuck":
                c["firmware: driver forced the unresponsive BIOS semaphore clear"] = (
                    forcing in log and self.order(first_boot, [ask, cleared]) and not re.search(released, first_boot))
            else:
                c["firmware: SMM released EHCI cooperatively"] = (
                    forcing not in log and self.order(first_boot, [ask, released]))


def test_case(new):
    """the reading's build's case, from its line"""
    m = re.search(r"shell: test: (?:stopping for a restart|a Ctrl\+Alt\+Del in the keyboard intercept made) "
                  r"(?:in the resume event's stop|after the resume event's start was refused), case (\d)", new)
    return m.group(1) if m else None


def resume_checks(c, new, s0, s1):
    """the checks of --resume-restart into c, from the log's new lines and the stick's
    SYNCHRONIZE CACHE counts before and after; returns the case"""
    case = test_case(new)
    order = Rst.order
    c["resume: no stop of the driver before the event"] = "no stop of this driver before it" in new
    c["resume: the test's Ctrl+Alt+Del made in the event's stop or after its start"] = case in ("1", "2", "3")
    pats = [r"no stop of this driver before it", r"dos: apm: the stop asked"]
    if case == "3":
        pats += [r"dos: apm: no BIOS hand-back: the start follows at once",
                 r"shell: APM: the start not asked: the image refused 8 calls"]
    pats += [r"shell: test: ", HEADS["key"]]
    if case in ("2", "3"):
        pats += [r"dos: apm: a restart after a stop made with no BIOS hand-back"]
    # the hand-back's line is counted below, not ordered here: it can reach the log after
    # the gate's closing and its opening. In case 1 the flush may end in the stop's first
    # call, before the test's line (qemu-xhci), or after it, and the stop itself may be
    # made in that call, its hand-back then made alone after it, as in case 2
    pats += [r"shell: restart: stopped; the gate closed", r"shell: restart: none followed", START]
    c["resume: the restart's hand-back owed, the gate closed, opened, the start, in that order"] = \
        order(None, new, pats)
    t = new.find("shell: test: ")
    g = new.find("shell: restart: stopped; the gate closed", t if t >= 0 else 0)
    o = new.find("shell: restart: none followed", g if g >= 0 else 0)
    c["resume: no start-follows line between the test's line and the gate's closing"] = \
        t >= 0 and g > t and "the start follows at once" not in new[t:g]
    # Exact counts (question 592). The image's lines reach the log only as the image's
    # calls drain them, and none is made while the gate is closed, so a line the image
    # wrote before the closing can come after the shell's opening line (the test
    # record). No start, asked or made, may come before the opening (o): a line never
    # comes before its time. The image's own lines are split at the image's first
    # "the start asked" after the closing (s): before it, its stop for the restart.
    s = next((m.start() for m in re.finditer(START, new) if m.start() > (g if g >= 0 else 0)), -1)
    split = t >= 0 and g > t and o > g and s > g
    a, z = (new[:s], new[s:]) if split else ("", "")

    def n(pat, text):
        return len(re.findall(pat, text))
    c["resume: no start asked or made before the gate's opening"] = \
        split and n(START, new[:o]) == 0
    c["resume: one flush and one shutdown before the image's next start, the hand-back alone after a stop made with none"] = \
        split and n(FLUSH, a) == 1 and n(DOWN, a) == 1 and n(START, a) == 0 and \
        (n(BACK, a) <= 1 if case == "1" else n(BACK, a) == 1)
    if case == "1":
        # the owed start, then the resume event's own stop, with no hand-back, and its start
        c["resume: from that start, one more flush and shutdown, no hand-back, two starts"] = \
            split and n(FLUSH, z) == 1 and n(DOWN, z) == 1 and n(BACK, z) == 0 and n(START, z) == 2 and \
            "no BIOS hand-back: the start follows at once" in z
    else:
        c["resume: from that start, no flush, shutdown or hand-back, one start"] = \
            split and n(FLUSH, z) == 0 and n(DOWN, z) == 0 and n(BACK, z) == 0 and n(START, z) == 1
    if case == "3":
        c["resume: the restart's hand-back made alone after the stop made with none"] = re.search(
            r"a restart after a stop made with no BIOS hand-back: the hand-back to be made", new) is not None
    c["resume: SYNCHRONIZE CACHE at the stick: 2 in case 1, 1 in cases 2 and 3"] = \
        s1 - s0 == (2 if case == "1" else 1)
    return case


def recheck_resume(run):
    """resume_checks again on a --resume-restart run's kept log (e9.log, from the line of the
    resume event) and its SYNCHRONIZE CACHE counts (result.json); prints the count and each
    check that fails; False where one fails"""
    text = open(os.path.join(run, "e9.log"), encoding="ascii", errors="replace").read()
    k = text.find("shell: APM: resume event")
    k = text.rfind("\n", 0, k) + 1 if k >= 0 else len(text)
    s0, s1 = json.load(open(os.path.join(run, "result.json")))["restarts"]["resume event"]["syncs"]
    c = {}
    case = resume_checks(c, text[k:], s0, s1)
    bad = [name for name, v in c.items() if not v]
    print("%s: case %s: %d of %d checks" % (run, case, len(c) - len(bad), len(c)))
    for name in bad:
        print("FAILED: " + name)
    return not bad


def recheck(run):
    """the order check of each stop again, from the lines result.json kept (a run read with an
    earlier form of the check); prints one line a stop"""
    r = json.load(open(os.path.join(run, "result.json")))
    for label, st in r.get("restarts", {}).items():
        text = "\n".join(st["lines"])
        head = HEADS["int19" if label == "INT 19h" else "key"]
        print("%s: %s: in that order: %s" % (run, label, Rst.order(None, text, ORDER(head))))


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--recheck":
        recheck(sys.argv[2])
        return
    if len(sys.argv) >= 3 and sys.argv[1] == "--recheck-resume":
        ok = [recheck_resume(run) for run in sys.argv[2:]]
        sys.exit(0 if all(ok) else 1)
    p = argparse.ArgumentParser()
    p.add_argument("--base", required=True)
    p.add_argument("--system", required=True, choices=sorted(H.SYSTEMS))
    p.add_argument("--driver", required=True)
    p.add_argument("--run", required=True)
    p.add_argument("--hc", default="ehci", choices=["uhci", "ohci", "ehci", "ich9", "xhci"])
    p.add_argument("--qemu", default="qemu-system-i386")
    p.add_argument("--port", type=int, default=4470)
    p.add_argument("--nasm")
    p.add_argument("--cpu", default="pentium")
    p.add_argument("--ps2", action="store_true")
    p.add_argument("--stacks0", action="store_true")
    p.add_argument("--only-int19", action="store_true")
    p.add_argument("--irq", action="store_true")
    p.add_argument("--mask-owed", action="store_true")
    p.add_argument("--no-driver", action="store_true")
    p.add_argument("--k-then-b", action="store_true")
    p.add_argument("--resume-restart", action="store_true")
    p.add_argument("--host-contract", action="store_true")
    p.add_argument("--legsup", choices=["bios", "stuck"])
    p.add_argument("--bios-dir")
    a = p.parse_args()
    if a.mask_owed and not a.irq:
        p.error("--mask-owed is for a reading with /IRQ")
    if a.host_contract and (a.hc != "ehci" or a.resume_restart or a.k_then_b):
        p.error("--host-contract is for the full EHCI restart reading")
    if a.legsup and (not a.host_contract or not a.bios_dir):
        p.error("--legsup requires --host-contract and --bios-dir")
    a.mem = "raw"
    r = Rst(a)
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
    sys.exit(0 if all(c.values()) else 1)


if __name__ == "__main__":
    main()
