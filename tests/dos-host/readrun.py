#!/usr/bin/env python3
"""readrun.py - readings of RDCUDOS.SYS in QEMU that hostrun.py's parts do not
make: several keyboards and pointers at once, each addressed by itself.

Test code, not a driver of this project. It uses hostrun.py beside it for the
guest's disk, QMP and the screen, and adds: every keyboard given a display of
its own (a secondary-vga), so that QMP's input-send-event with that display's
name reaches that keyboard alone and an event with no display reaches the
PS/2 keyboard; the pointer that takes relative motion and buttons chosen with
the monitor's mouse_set; QEMU's trace of the keyboard controller's ports.

Every path is an argument; nothing here names a machine. The base image is
only read: the run's disk is a qcow2 overlay of it (hostrun.py's make_disk).
Python 3 with pyfatfs; NASM for the guest's test programs (--nasm, else the
environment variable NASM).

    python readrun.py --scenario NAME --base DISK.IMG --system msdos622|fd14
        --driver OUTDIR --run RUNDIR [--port N] [--hc uhci|ohci|ehci|xhci|nec]
        [--mem raw|vcpi|high] [--ctmouse FILE] [--switches TEXT] [--ini FILE] [--qemu EXE]

--ini copies FILE byte for byte beside RDCUDOS.SYS on the guest disk.

--scenario:
ps2      a PS/2 keyboard and a PS/2 mouse beside a USB keyboard and a USB
         mouse (roadmap task 2.8): lines typed on each keyboard in turn, Shift
         held on one and letters typed on the other, Caps Lock pressed on one
         and read on the other and in both keyboards' lights; with --ctmouse
         the PS/2 mouse moved before a USB mouse is plugged in, then each in
         turn; without it the driver's own INT 33h provider, which does not
         read a PS/2 mouse.
kbd2     two USB keyboards and the PS/2 keyboard (task 2.2): a line on each,
         Shift and Caps Lock across the two, the lights of both; Print Screen
         on each keyboard counted by KBT.COM's INT 05h; Pause on each while
         KBT prints through the BIOS and through DOS, and a key to go on.
wheel    INT 33h function 11h, the wheel call (task 2.3): a notch as cursor
         keys before it, the wheel's count in BH of function 03h after it.
both     a USB mouse and QEMU's tablet together (tasks 2.3 and 2.4).
touch    a USB touch screen (usb-hid-touch,kind=touch, a QEMU with that model;
         task 2.4) through the driver's INT 33h provider: a short tap a left
         click, a finger held still a right click, a finger that moves before
         the hold time dragging with the left button.
usbboot  the guest's disk on a usb-storage device and no other disk, so that
         DOS itself starts from the BIOS's USB disk (task 3.5): the driver
         loaded from it, the take-over, then DIR, a copy compared, CHKDSK, a
         file written and read back on the host, a warm restart; then INT 19h
         from a program, where the log gives the calls each INT 13h entry of
         the driver had (design record 0051, section 4.6), and the machine is
         restarted, to a third prompt (section 4.7). --no-driver and --stacks0
         are INT 19h's measures.
         --beside: a second disk from boot, usb (a stick of its own), ide (an
         IDE disk, which stays the BIOS's) or clone (a copy of the start disk
         on the same controller: the driver must bind 80h to neither, and says
         so; whether the BIOS serves its disk again is noted, not required).
ini      the settings file (design record 0050): one boot per case, with the
         defaults, the shipped template, /NOINI, file and switch precedence,
         malformed lines, DEVICEHIGH and a USB boot disk. Each case keeps
         its log and reports PASS or FAIL. --mem selects the ordinary cases.
bootpath the same start from the BIOS's USB disk, on an EHCI (--boot-group:
         ICH9's EHCI with its three UHCI companions), with a qemu-xhci beside
         it, for design record 0002, section 4.12's option (b) (design record
         0008, section 10.10): FAILBIOS.SYS gives disk 80h the EDD 3.0 device
         path SeaBIOS does not fill (--boot-path own: the boot disk's
         controller; nowhere: a location with no controller; none: no path)
         and, with --unread-fake, fails the read of its sector 0, the state
         FreeDOS with JEMM386 and DEVICEHIGH= (--mem high) reaches by itself.
         Not read with a path that names the controller: it and its group
         left to the BIOS and said so, the xHCI started, a stick plugged into
         the xHCI given a letter and read, the boot disk used on through the
         BIOS, the DOS tool's /H where RDCUTRDO.EXE is beside the driver, a
         warm restart; with a path that names none, or no path: no controller
         taken, the driver not installed, with the lines of each; read: every
         controller taken as before. With --boot-overflow, 31 extra PCI OHCI
         functions overflow the controller table (33 in all), so the path that names the
         boot controller must leave every controller to the BIOS.
gone     a controller whose registers all read ones from some moment on (design record 0064),
         beside another controller with a stick; with --wincmd in a DOS box of Windows.
burst    keys as from a barcode scanner, --key-rate a second, at the prompt and in MS-DOS EDIT.
empty    the reserved letters with no disk (task 3.2): DIR of each before a
         stick is plugged in, with it, after it is unplugged and when it is
         back; a stick the BIOS numbered beside them.
log      the log's switches (task 1.8), one a run by --switches (none, /Q, /V,
         /D, /S, /COM1): the text screen at the first prompt, port E9h's
         log, and QEMU's first serial port.
c2fix    the faults of design record 0003, section 6.8, and record 0002,
         section 4.12's guard, one a run by --check; --failbios TEXT loads
         FAILBIOS.SYS (failbios.asm) with TEXT before the driver, so that the
         BIOS fails calls SeaBIOS answers. C2T.COM (c2test.asm) makes the
         calls. --check:
           irq12   a PS/2 mouse and a USB mouse (plugged in at the prompt),
                   a DOS mouse driver (--ctmouse) whose handler MLOG W wraps:
                   for --flood-s seconds the two mice moved in turn, quickly,
                   then each mouse moves the pointer; no "ML NEST" (a handler
                   entered again from within itself) in the log. With
                   --inject the USB mouse alone is moved and MLOG W P writes a
                   PS/2 packet as from the auxiliary device inside each call
                   the driver makes (so that IRQ 12 comes while it runs): no
                   "ML NEST", and its packets still waiting after its spin
                   ("ML PE"); the mice are not read after it
           nobios  (--failbios D) the BIOS names no hard disk: the driver's
                   line, not installed, DOS goes on from C:
           nest    (--failbios C) C2T N: C203h and C206h answered by the
                   driver while the handler, called meanwhile, calls C204h
           flood   (--failbios H) C2T E enables the device with a handler the
                   driver does not know, four modifiers held on the USB
                   keyboard, the USB mouse moved far and fast, the modifiers
                   let go: no key event refused, and after the queue drained
                   a line typed as it was and the BIOS's shift flags clear
           bh2     C2T X: C200h BH 2 refused and the handler not called
           status  (--failbios with no letter) C2T S: the status with the
                   left button held, the BIOS failing C206h
           dmakept record 0002, section 4.13: the load made to fail (a
                   build with RDCU_TEST_DMAKEPT, or a failed load), then
                   C2T P: each USB controller's PCI command register, and MEM;
                   the log's line of the bus mastering cleared
sysrq    Alt+Print Screen (design record 0003, section 3.1), on the USB
         keyboard and then on the PS/2 keyboard: SYSR.COM (sysrq.asm) counts
         INT 15h functions 4Fh with 54h and D4h and 85h with AL 00h and 01h,
         while left Alt+Print Screen is held --hold-s seconds and while right
         Alt+Print Screen is pressed briefly; then Print Screen alone, counted
         by its INT 05h; for the USB keyboard the bytes written as from the
         keyboard, from QEMU's trace.
typematic the repeat of a key held on the USB keyboard at the prompt for
         --hold-s seconds (design record 0003, section 3.2): before any call,
         after MODE CON RATE=1 DELAY=4 and after MODE CON RATE=32 DELAY=1
         (typed on the PS/2 keyboard), each read from QEMU's trace of the
         keyboard controller with its times (the delay from the make to the
         first repeat, the mean period of the repeats after it) and from the
         characters on the screen; the driver's line for each call. With
         --expect-fixed (the build before) every reading must be the core's
         default.
dpmi     a program under a DPMI host or DOS extender (roadmap question 47),
         by --host: dos4gw or dos32a (dpmitst.c, built by --watcom's wcl386
         for DOS/4GW, with --dos4gw's DOS4GW.EXE, or bound to DOS/32A), cwsdpmi
         or hdpmi32 (dpmicl.asm, a 32-bit DPMI client, with --cwsdpmi's or
         --hdpmi32's host made resident first), djgpp (DPMIDJ.EXE, dpmidj.c
         built by DJGPP's gcc, --djgpp-exe, which loads CWSDPMI by its own
         stub) or hxpe (DPMIPE.EXE, a Win32 console program, dpmipe.c, built by
         --watcom's wcl386 and run by HX's DPMILD32, --hxrt, which loads
         HDPMI32 itself): a line read by INT 16h, the USB mouse read by INT
         33h, --spin seconds in protected mode with keys and motion meanwhile,
         256 KB written to the stick and read back, checked again on the host
handover Windows 3.x in 386 enhanced mode started (--wincmd) and left from
         DOS with the driver loaded (task 3.8; design record 0002, section
         4.16): the hand-over at its start and the fresh start at its end read
         from the log, the USB keyboard and the stick used after it
win95    Windows 95 started over its MS-DOS 7.x with the driver in CONFIG.SYS
         (--system win95, --base a Windows 95 disk): the hand-over and the
         controllers' registers after it, screendumps of Windows starting
w95ios   Windows 95's I/O supervisor and the driver (--system win95): IOS.LOG,
         IOS.INI's [SafeList] and the desktop's screendumps, the warning's Yes
         pressed; --no-driver the measure, --ios-safe NAME the safe list's line
dosmode  MS-DOS 7.x under an installed Windows 95 or 98 (--system win95 or win98, --base
         its disk; task 3.8): MS-DOS's prompt with the driver (unless --gui-boot),
         Windows' start and its hand-over, Windows ended into MS-DOS mode by its Shut
         Down box and the driver serving there after the fresh start, EXIT and the
         hand-over again
v86guard the driver in V86 mode with no VCPI server it can use (question 94;
         record 0002, section 4.17), FreeDOS 1.4, by --guard: load (JEMM386
         LOAD at the prompt over a driver loaded in real mode) or novcpi
         (JEMM386 NOVCPI over one loaded under it): the guard's line, nothing
         from the USB keyboard, the driver's letter and the BIOS stick's INT 13h
         answered "not ready", the prompt still answering; and all served
         again after the state ends
hctype   the switches that leave a controller type to the BIOS (task 1.5; record
         0002, section 4.27), by --switches: a UHCI with a USB keyboard, an
         OHCI with a USB mouse, an EHCI with a stick the BIOS numbered, an xHCI
         with a stick plugged in after loading; each type left said and not
         taken, each other type served
winrefuse Windows typed after DOS started from the BIOS's USB disk, which the
         driver serves (question 104): the start refused with the driver's
         line, nothing handed over, the disk still served
media    a card reader (QEMU's usb-storage with removable=on, plugged in at the
         prompt) whose medium the monitor takes out and puts in (design record
         0002, section 4.29; tasks 3.2 and 3.4), with --switches "/R:2": a card
         read; taken out (its letter an invalid drive); another card put into the
         empty reader (listed); a file written; the card changed for the first
         with no empty reader between (the first card's files, not the second's);
         a file written there; a second reader, empty and read-only, plugged
         in with --switches "/R:2" given its card after it (a letter, the
         driver's line saying write protected, DOS's write-protect error); on
         the host, each file on its own card only. --expect-before:
         the build before, which sends nothing to an empty reader: the card put
         in is not to be seen
win3in   Windows 3.1 in standard mode or 3.0 in real or standard mode (--wincmd), the
         mouse driver installed by Windows' own Setup (--setup) or by SYSTEM.INI, with
         the buttons, positions and keys read by a Windows program (W3LOG.EXE): the
         mouse, its fourth and fifth buttons, a tablet
win3     Windows 3.1 in standard mode or 3.0 in real or standard mode (--wincmd)
         with this repository's mouse driver and wheel helper (design record
         0006, --windrv): the USB mouse moving the pointer and clicking, the
         wheel scrolling Notepad through the helper (--no-helper: as cursor
         keys), the USB keyboard typing, Windows left
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import rdcukit
import re
import shutil
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
INI_PATH = "/RDCU/RDCUSBD.INI"
INI_TEMPLATE = Path(HERE).parents[1] / "src" / "dos" / "rdcusbd.ini"
# DOS's critical error prompt still waiting for its answer: the last row ends with it
CRIT_OPEN = r"(fail|\(f\)ail)\?\s*$"


def kev(k, down):
    return {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}


def qcodes(ch):
    return [ch.lower()] if ch.isalnum() else H.QCODE[ch]


class Guest:
    # A test that builds a Guest without __init__ reads no serial device.
    serial_reading = False

    def __init__(self, a):
        self.a = a
        # a new or empty run folder holding none of the inputs, so that no file the run
        # writes (the overlay, the sticks, the test programs) is a base image or a CD
        self.dir = H.fresh_run_dir(a.run, [a.base, a.driver, a.cdrom, a.ctmouse, a.windrv, a.dos4gw, a.cwsdpmi,
                                           a.hdpmi32, a.djgpp_exe, a.hxrt, a.floppy, getattr(a, "ini", None)])
        self.floppy = None
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.shots = 0
        self.r = {"scenario": a.scenario, "system": a.system, "mem": a.mem, "hc": a.hc, "switches": a.switches,
                  "ctmouse": bool(a.ctmouse), "checks": {}, "observed": {}, "screens": {}}
        self.ck = self.r["checks"]
        self.ob = self.r["observed"]
        self.proc = None
        self.q = None
        self.serial_peer = None
        self.serial_reading = getattr(a, "serial", False)

    # -- the guest's files and QEMU ------------------------------------------

    def nasm(self, src, out):
        path = os.path.join(self.dir, out)
        subprocess.check_call([self.a.nasm or rdcukit.nasm(), "-f", "bin", "-o", path,
                               os.path.join(HERE, src)])
        return open(path, "rb").read()

    def record_guest_file(self, medium, path, expected, actual):
        """Hash bytes read back from the filesystem QEMU will boot or mount."""
        entry = {"expected_sha256": hashlib.sha256(expected).hexdigest(),
                 "bytes": len(actual) if actual is not None else None,
                 "sha256": hashlib.sha256(actual).hexdigest() if actual is not None else None}
        self.r.setdefault("guest_files", {}).setdefault(medium, {})[path] = entry
        if actual != expected:
            self.ck["guest files match the bytes written"] = False
            raise RuntimeError("guest file readback differs: %s %s" % (medium, path))
        self.ck["guest files match the bytes written"] = True

    def put_driver_files(self, files):
        data = getattr(self.a, "ini_data", None)
        absent = getattr(self.a, "ini_absent", False)
        if data is not None:
            files[INI_PATH] = data
        if absent:
            H.put_files(self.disk, files, remove=(INI_PATH,))
        else:
            H.put_files(self.disk, files)
        if data is not None:
            self.record_guest_file(os.path.basename(self.disk), INI_PATH, data, H.get_file(self.disk, INI_PATH))
        if absent:
            self.ck["settings file absent on the boot disk"] = H.get_file(self.disk, INI_PATH) is None

    def prepare(self, extra=None, driver=True, verify_files=False):
        a = self.a
        H.make_disk(a.base, self.disk, a.qemu)
        marks = driver and getattr(a, "marks", False)
        cfg = H.config_sys(a.system, a.mem, driver, no_dos_high=getattr(a, "no_dos_high", False), marks=marks)
        if a.switches:
            cfg = cfg.replace("RDCUDOS.SYS", "RDCUDOS.SYS " + a.switches)
        if getattr(a, "stacks0", False):
            cfg += "STACKS=0,0\r\n"
        files = {"/" + H.SYSTEMS[a.system]["config"]: cfg.encode("ascii"),
                 "/" + H.SYSTEMS[a.system]["autoexec"]: H.autoexec(a.system).encode("ascii"),
                 "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/MREAD.COM": self.nasm("m33read.asm", "MREAD.COM"),
                 "/RDCU/KBT.COM": self.nasm("kbtest.asm", "KBT.COM"),
                 "/RDCU/MSET.COM": self.nasm("modeset.asm", "MSET.COM"),
                 "/RDCU/MLOG.COM": self.nasm("mlog.asm", "MLOG.COM"),
                 "/RDCU/C2T.COM": self.nasm("c2test.asm", "C2T.COM"),
                 "/RDCU/SYSR.COM": self.nasm("sysrq.asm", "SYSR.COM"),
                 "/RDCU/FAILBIOS.SYS": self.nasm("failbios.asm", "FAILBIOS.SYS")}
        if a.failbios is not None:          # below the driver in the chains of INT 13h and 15h
            lines = cfg.split("\r\n")
            first = "MARK1.SYS" if marks else "RDCUDOS.SYS"
            i = next(k for k, ln in enumerate(lines) if first in ln)
            lines.insert(i, ("DEVICE=C:\\RDCU\\FAILBIOS.SYS " + a.failbios).rstrip())
            cfg = "\r\n".join(lines)
            files["/" + H.SYSTEMS[a.system]["config"]] = cfg.encode("ascii")
        if marks:
            files.update(H.marker_files(a.nasm or rdcukit.nasm(), self.dir))
        if a.ctmouse:
            files["/RDCU/CTMOUSE.EXE"] = open(a.ctmouse, "rb").read()
        if H.SYSTEMS.get(a.system, {}).get("msdos_sys"):   # MS-DOS 7.1: MSDOS.SYS set to stop at the prompt
            files["/MSDOS.SYS"] = H.msdos_sys_prompt(H.get_file(self.disk, "/MSDOS.SYS").decode("cp437")).encode("cp437")
        files.update(extra or {})
        sysd = H.SYSTEMS.get(a.system, {})
        if sysd.get("floppy"):              # MS-DOS 8.0: started from the floppy, its two files written there
            if not a.floppy:
                raise SystemExit("readrun.py: --system %s needs --floppy" % a.system)
            self.floppy = os.path.join(self.dir, "floppy.img")
            H.copy_new(a.floppy, self.floppy)   # a new file, never the floppy given (fresh_run_dir)
            os.chmod(self.floppy, 0o666)
            H.put_floppy(self.floppy, {k: files.pop(k) for k in ("/" + sysd["config"], "/" + sysd["autoexec"])})
        self.put_driver_files(files)
        if verify_files:
            medium = os.path.basename(self.disk)
            for path, data in files.items():
                self.record_guest_file(medium, path, data, H.get_file(self.disk, path))
        self.r["config"] = cfg.split("\r\n")

    def start(self, devs, usb_disk=None, extra=(), probe_qmp=False):
        a = self.a
        if getattr(a, "disk_tb", 0):            # the same volumes at the start of a larger disk
            subprocess.check_call([H.QEMU_IMG, "resize", "-q", self.disk, "%dT" % a.disk_tb])
        port = a.port
        if probe_qmp:
            port = H.free_qmp_port(port)
        cmd = [a.qemu, "-machine", "%s,usb=off" % getattr(a, "machine", "pc"), "-cpu", a.cpu,
               "-m", str(a.ram), "-vga", "std",
               "-display", "none", "-net", "none", "-serial",
               "file:" + os.path.join(self.dir, "com1.dat") if self.serial_reading else "none",
               "-parallel", "none", "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % port,
               "-msg", "timestamp=on",
               "-chardev", "file,id=sbios,path=%s" % os.path.join(self.dir, "seabios.log"),
               "-device", "isa-debugcon,iobase=0x402,chardev=sbios"]
        if not self.serial_reading:
            cmd += ["-trace", "pckbd_kbd_read_data", "-trace", "pckbd_kbd_write_command",
                    "-trace", "pckbd_kbd_write_data", "-D", os.path.join(self.dir, "kbc.trace")]
        cmd += ["-drive", "file=%s,format=%s,if=none,id=hd0" % (self.disk, H.disk_fmt(self.disk))]
        if usb_disk is None:
            cmd += ["-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=%d" % (1 if self.floppy else 0)]
        if self.floppy:                     # MS-DOS 8.0: started from the floppy, C: after it
            cmd += ["-drive", "if=floppy,index=0,format=raw,file=%s" % self.floppy, "-global", "isa-fdc.bootindexA=0"]
        for ev in a.trace:                  # more of QEMU's trace events, into the same file
            cmd += ["-trace", ev]
        cmd += a.qemu_arg                   # anything more for QEMU's command line, as given
        cmd += list(extra)
        for d in devs:
            cmd += ["-device", d]
        if usb_disk is not None:
            cmd += ["-device", "usb-storage,id=bootdisk,drive=hd0,bus=hc0.0,port=%s,bootindex=0" % usb_disk]
        H.smm_rule(cmd, a.smm)              # an xHCI with a USB keyboard or mouse from boot: no SMM
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.r["qemu_pid"] = self.proc.pid
        self.r["qemu_cmd"] = cmd
        self.q = H.Qmp(port)

    def stop(self):
        self.r["qemu_stopped_cleanly"] = False
        if self.q:
            try:
                if self.serial_peer:
                    self.serial_peer.stopping = True
                self.q.cmd("quit")
            except Exception:
                pass
            self.q.close()
        if self.proc:
            try:
                self.r["qemu_stopped_cleanly"] = self.proc.wait(timeout=15) == 0
            except subprocess.TimeoutExpired:
                subprocess.call(["taskkill", "/PID", str(self.proc.pid), "/F"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                self.proc.wait(timeout=15)
            self.r["qemu_exit"] = self.proc.returncode

    def finish(self):
        if self.serial_reading:
            Path(self.dir, "poll.vga").unlink(missing_ok=True)
        self.r["e9"] = self.log().split("\n")
        for n in ("BOOTS.TXT",):
            try:
                b = H.get_file(self.disk, "/RDCU/" + n)
            except Exception as e:      # a damaged volume is a finding, reported
                b = None
                self.r["disk_error"] = str(e)
            self.r[n] = b.decode("cp437").split("\r\n") if b is not None else None
        with open(os.path.join(self.dir, "result.json"), "w") as f:
            json.dump(self.r, f, indent=1)

    # -- the log, the screen, the trace ---------------------------------------

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def wait_log(self, pattern, count, timeout):
        t0 = time.time()
        while time.time() - t0 < timeout:
            log = self.log()
            if len(re.findall(pattern, log)) >= count or len(re.findall(pattern, mended(log))) >= count:
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.2)
        return False

    def text(self):
        return H.screen_text(self.q, os.path.join(self.dir, "poll.vga"))

    def shot(self, label):
        if self.serial_reading:
            return self.text()
        self.shots += 1
        n = "%02d-%s" % (self.shots, re.sub(r"[^A-Za-z0-9]+", "-", label)[:40])
        txt = H.screen_text(self.q, os.path.join(self.dir, n + ".vga"))
        with open(os.path.join(self.dir, n + ".txt"), "w", newline="\r\n", encoding="ascii", errors="replace") as f:
            f.write("\n".join(txt) + "\n")
        try:
            self.q.cmd("screendump", filename=os.path.join(self.dir, n + ".png"), format="png")
        except RuntimeError:
            pass
        self.r["screens"][label] = txt
        return txt

    def wait_screen(self, want, timeout, label):
        t0 = time.time()
        while time.time() - t0 < timeout:
            txt = self.text()
            if any(re.search(want, r) for r in txt):
                return self.shot(label), True
            if self.proc.poll() is not None:
                break
            time.sleep(0.5)
        return self.shot(label + "-timeout"), False

    def trace(self):
        """the keyboard controller's trace so far: the bytes written after command
        D2h (as from the keyboard) and after D3h (as from the auxiliary device),
        and the bytes written to the keyboard itself after its command EDh (its
        lights: scroll 1, num 2, caps 4)"""
        d2, d3, leds, pend, ed = [], [], [], None, False
        try:
            with open(os.path.join(self.dir, "kbc.trace"), "r", errors="replace") as f:
                for ln in f:
                    m = re.search(r"pckbd_kbd_write_(command|data) (0x[0-9a-fA-F]+)", ln)
                    if not m:
                        continue
                    v = int(m.group(2), 16)
                    if m.group(1) == "command":
                        pend = v if v in (0xD2, 0xD3, 0xD4) else None
                        ed = False
                    elif pend is not None:
                        if pend == 0xD2:
                            d2.append(v)
                        elif pend == 0xD3:
                            d3.append(v)
                        pend = None
                    elif ed:
                        leds.append(v)
                        ed = False
                    else:
                        ed = v == 0xED
        except OSError:
            pass
        return d2, d3, leds

    def trace_d2_times(self):
        """the bytes written after command D2h (as from the keyboard), each with
        its time in seconds from QEMU's trace (-msg timestamp=on)"""
        out, pend = [], False
        try:
            with open(os.path.join(self.dir, "kbc.trace"), "r", errors="replace") as f:
                for ln in f:
                    m = re.search(r"T(\d+):(\d+):([\d.]+)Z pckbd_kbd_write_(command|data) (0x[0-9a-fA-F]+)", ln)
                    if not m:
                        continue
                    v = int(m.group(5), 16)
                    if m.group(4) == "command":
                        pend = v == 0xD2
                    elif pend:
                        t = int(m.group(1)) * 3600 + int(m.group(2)) * 60 + float(m.group(3))
                        out.append((t, v))
                        pend = False
        except OSError:
            pass
        return out

    # -- keys ----------------------------------------------------------------

    def send(self, dev, events):
        if dev:
            self.q.cmd("input-send-event", device=dev, events=events)
        else:
            self.q.cmd("input-send-event", events=events)

    one_by_one = False      # a DOS box of standard mode loses Shift where the key comes at once behind it, with or without this driver

    def down(self, dev, *keys):
        self.keys(dev, True, keys)

    def up(self, dev, *keys):
        self.keys(dev, False, keys[::-1])

    def keys(self, dev, down, keys):
        if not self.one_by_one:
            return self.send(dev, [kev(k, down) for k in keys])
        for k in keys:
            self.send(dev, [kev(k, down)])
            time.sleep(0.06)

    def press(self, dev, *keys, hold=0.06):
        # --key-scale: the hold and the gap stretched for a guest slowed by -icount, whose
        # polls of a USB keyboard come further apart in the host's time
        self.down(dev, *keys)
        time.sleep(hold * self.a.key_scale)
        self.up(dev, *keys)
        time.sleep(0.07 * self.a.key_scale)

    def type(self, dev, text):
        for ch in text:
            self.press(dev, *qcodes(ch))

    def prompt_back(self, txt):
        rows = [r for r in txt if r.strip()]
        return bool(rows) and rows[-1].rstrip().endswith(">")

    def cmd(self, dev, text, expect, label, timeout=40, usb=None, cls=True, exact=None, usb_source=False,
            prompt=None):
        """a command typed on one keyboard (dev: its display's name, None the PS/2
        keyboard), checked on the screen; a critical error answered F and
        counted. For a display-bound USB keyboard, also read the echo before Enter.
        Supply exact when the keyboard's state changes the case of the typed text.
        An explicit source check also requires evidence of the input path.
        Supply prompt when the command changes the DOS prompt."""
        if cls:
            self.type(dev, "CLS\n")
            time.sleep(1.0)
        before = self.text()
        echo = text.lower() if exact is None else exact
        t0 = time.time()
        if usb and not usb_source:
            self.type(dev, text)
            # Capture the prompt before command output can scroll the echo off.
            rows = self.text()
            if not self.serial_reading:
                self.r["screens"][label + ": typed command echo"] = rows
            line = next((r for r in reversed(rows) if r.strip()), "")
            initial, sep, typed = line.partition(">")
            self.ck[label + ": typed command echoed at the prompt"] = (
                H.DOS_PROMPT.fullmatch(initial + sep) is not None and typed.rstrip() == echo)
            self.type(dev, "\n")
        else:
            self.type(dev, text + "\n")

        def matches(txt, label=None):
            return H.command_matches(txt, before, echo, expect, prompt, label=label)

        crit = 0
        while time.time() - t0 < timeout:
            txt = self.text()
            rows = [r for r in txt if r.strip()]
            if rows and re.search(CRIT_OPEN, rows[-1], re.I):
                crit += 1
                self.shot(label + " critical %d" % crit)
                self.type(dev, "F")
                time.sleep(2)
                if crit > 6:
                    break
                continue
            if matches(txt):
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.3)
        self.r.setdefault("times", {})[label] = round(time.time() - t0, 1)
        txt = self.shot(label)
        ok = matches(txt, label) and crit == 0
        self.ck[label + ": on the screen"] = ok
        if crit:
            self.r.setdefault("critical", {})[label] = crit
        if usb is False or usb_source:
            source = "every key event from a USB keyboard" if usb else "no key event from a USB keyboard"
            H.keyboard_check_not_run(self.r, label + ": " + source)
        return ok

    # -- pointers ------------------------------------------------------------

    def hmp(self, line):
        return self.q.cmd("human-monitor-command", **{"command-line": line})

    def mice(self):
        """QEMU's pointers by name: {name: index}, and the current one's name"""
        out, cur = {}, None
        for ln in self.hmp("info mice").split("\n"):
            m = re.match(r"\s*(\*?)\s*Mouse #(\d+): (.*?)\s*(\(absolute\))?\s*$", ln)
            if m:
                out[m.group(3)] = int(m.group(2))
                if m.group(1):
                    cur = m.group(3)
        return out, cur

    def choose(self, name):
        """the pointer that takes relative motion and the buttons from now on"""
        m, _ = self.mice()
        if name not in m:
            return False
        self.hmp("mouse_set %d" % m[name])
        time.sleep(0.3)
        return self.mice()[1] == name

    def move(self, dx, dy, steps=8):
        """steps events of (dx, dy); or steps a list of each event's (dx, dy)"""
        for ex, ey in (steps if isinstance(steps, list) else [(dx, dy)] * steps):
            ev = []
            if ex:
                ev.append({"type": "rel", "data": {"axis": "x", "value": ex}})
            if ey:
                ev.append({"type": "rel", "data": {"axis": "y", "value": ey}})
            if ev:                      # an event of no count sends nothing (and the driver scales nothing)
                self.q.cmd("input-send-event", events=ev)
            time.sleep(0.12)
        time.sleep(1.0)

    def place(self, x, y):
        self.q.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x}},
                                                {"type": "abs", "data": {"axis": "y", "value": y}}])
        time.sleep(1.0)

    def button(self, name, down):
        self.q.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": name}}])
        time.sleep(0.8)

    def notch(self, name="wheel-up"):
        self.button(name, True)
        self.button(name, False)

    def mread(self, dev, label, arg="", usb=None):
        self.cmd(dev, ("C:\\RDCU\\MREAD " + arg).strip(), ["M33 "], label, usb=usb)
        out = {}
        for r in self.r["screens"][label]:
            m = re.search(r"M33 RESET AX=([0-9A-F]{4}) BX=([0-9A-F]{4})", r)
            if m:
                out["reset_ax"], out["reset_bx"] = int(m.group(1), 16), int(m.group(2), 16)
            m = re.search(r"M33 WHEEL AX=([0-9A-F]{4}) CX=([0-9A-F]{4})", r)
            if m:
                out["wheel_ax"], out["wheel_cx"] = int(m.group(1), 16), int(m.group(2), 16)
            m = re.search(r"M33 B=([0-9A-F]{4}) X=([0-9A-F]{4}) Y=([0-9A-F]{4}) MX=([0-9A-F]{4}) MY=([0-9A-F]{4})", r)
            if m:
                v = [int(x, 16) for x in m.groups()]
                sg = lambda w: w - 0x10000 if w & 0x8000 else w
                bh = v[0] >> 8
                out.update(b=v[0] & 0xFF, wheel=bh - 256 if bh & 0x80 else bh, x=v[1], y=v[2], mx=sg(v[3]), my=sg(v[4]))
            m = re.search(r"M33 (R?)PRESS=([0-9A-F]{4}) R?RELEASE=([0-9A-F]{4})", r)
            if m:
                side = "right" if m.group(1) else "left"
                out[side + "_press"], out[side + "_release"] = int(m.group(2), 16), int(m.group(3), 16)
            if "M33 NONE" in r:
                out["none"] = True
        self.r.setdefault("mread", {})[label] = out
        return out

    def plug(self, pattern, **dev):
        """device_add, and the HID core's line for it"""
        n0 = len(re.findall(pattern, self.log()))
        self.q.cmd("device_add", **dev)
        ok = self.wait_log(pattern, n0 + 1, 30)
        time.sleep(2.5)
        return ok

    def startup_menu(self):
        """Windows ME's start disk first shows its boot sector's menu (1. Boot from Hard Disk, 2. Boot
        from CD-ROM); 2 starts MS-DOS 8.0 from the floppy (hostrun.py's startup_menu)"""
        t0 = time.time()
        while time.time() - t0 < 60:
            txt = H.screen_text(self.q, os.path.join(self.dir, "poll.vga"))
            if any("Boot from CD-ROM" in r for r in txt):
                H.type_text(self.q, "2")
                self.ck["the start disk's menu answered 2"] = True
                time.sleep(1)
                return
            if self.proc.poll() is not None:
                break
            time.sleep(0.2)
        self.ck["the start disk's menu answered 2"] = False

    def boot(self, timeout=300):
        if self.floppy:
            self.startup_menu()
        txt, ok = self.wait_screen(re.escape(H.MARK), timeout, "boot")
        self.ck["prompt after boot"] = ok
        e9 = self.log()
        self.ck["the driver's banner"] = H.BANNER4 in e9
        self.r["attach_lines"] = [ln.strip() for ln in e9.split("\n") if re.search(H.HIDDEV, ln)][:16]
        time.sleep(2)
        return ok

    def ending(self):
        e9 = self.log()
        self.ck["no exception"] = "EXCEPTION" not in e9
        self.ck["the queue never full"] = "key queue full" not in e9
        self.r["figures"] = [ln.strip() for ln in e9.split("\n") if "dos: figures" in ln][-4:]


def layout(hc, n):
    """the controller's -device string and n ports for full-speed devices, with
    the hub's -device string where the controller has too few root ports"""
    if hc in ("xhci", "nec"):
        return ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if hc == "nec" else "qemu-xhci")], ["2", "3", "4", "5", "6"][:n]
    model, roots = {"uhci": ("piix3-usb-uhci", 2), "ohci": ("pci-ohci", 3), "ehci": ("usb-ehci", 6)}[hc]
    ctl = ["%s,id=hc0" % model]
    if n <= roots:
        return ctl, [str(i + 1) for i in range(n)]
    ports = [str(i + 1) for i in range(roots - 1)]
    ctl.append("usb-hub,id=hub1,bus=hc0.0,port=%d" % roots)
    ports += ["%d.%d" % (roots, i + 1) for i in range(n - len(ports))]
    return ctl, ports


# -- the scenarios ----------------------------------------------------------------

def sc_ps2(g):
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    pcap = os.path.join(g.dir, "kbd.pcap")
    g.prepare(driver=not a.no_driver)
    g.start(["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1,pcap=%s" % (ports[0], pcap)])
    U, P = "vga1", None
    if a.no_driver:
        # the measure without the driver: what the BIOS does with the PS/2 keyboard's
        # lights when it found a USB keyboard at boot
        txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
        ck["prompt after boot, without the driver"] = ok
        time.sleep(2)
        g.press(P, "caps_lock")
        time.sleep(2.5)
        g.cmd(P, "echo capq", ["CAPQ"], "without the driver: Caps Lock on the PS/2 keyboard", exact="ECHO CAPQ")
        g.press(P, "caps_lock")
        time.sleep(2.5)
        ob["without the driver: the PS/2 keyboard's lights, as the BIOS wrote them (scroll 1, num 2, caps 4)"] = g.trace()[2]
        return
    if not g.boot():
        return
    ck["the HID core attached the USB keyboard"] = re.search(H.HIDDEV + "keyboard", g.log()) is not None
    g.cmd(P, "ECHO PS2.KBD-1", ["PS2.KBD-1"], "the PS/2 keyboard: a line typed", usb=False)
    g.cmd(U, "ECHO USB.KBD-1", ["USB.KBD-1"], "the USB keyboard: a line typed", usb=True, usb_source=True)
    g.cmd(P, "DIR C:\\RDCU\\RDCUDOS.SYS", ["RDCUDOS"], "the PS/2 keyboard again: a path typed", usb=False)
    g.cmd(U, "DIR C:\\RDCU\\RDCUCORE.BIN", ["RDCUCORE"], "the USB keyboard again: a path typed", usb=True, usb_source=True)
    # Shift held on one keyboard, letters typed on the other
    g.type(P, "CLS\n")
    time.sleep(1)
    g.type(U, "echo ")
    g.down(P, "shift")
    time.sleep(0.3)
    g.type(U, "mixq")
    g.up(P, "shift")
    time.sleep(0.3)
    g.type(U, "\n")
    time.sleep(1.5)
    txt = g.shot("Shift on the PS2 keyboard letters on the USB keyboard")
    ck["Shift held on the PS/2 keyboard, letters typed on the USB keyboard: capitals"] = any("echo MIXQ" in r for r in txt)
    g.type(P, "CLS\n")
    time.sleep(1)
    g.type(P, "echo ")
    g.down(U, "shift")
    time.sleep(0.3)
    g.type(P, "mixr")
    g.up(U, "shift")
    time.sleep(0.3)
    g.type(P, "\n")
    time.sleep(1.5)
    txt = g.shot("Shift on the USB keyboard letters on the PS2 keyboard")
    ck["Shift held on the USB keyboard, letters typed on the PS/2 keyboard: capitals"] = any("echo MIXR" in r for r in txt)
    # Caps Lock pressed on one keyboard, read on the other and in both keyboards' lights
    l0 = len(g.trace()[2])
    g.press(P, "caps_lock")
    time.sleep(2.5)
    g.cmd(U, "echo capq", ["CAPQ"], "Caps Lock pressed on the PS/2 keyboard: capitals from the USB keyboard",
          usb=True, exact="ECHO CAPQ", usb_source=True)
    g.press(U, "caps_lock")
    time.sleep(2.5)
    g.cmd(P, "echo lowq", ["lowq"], "Caps Lock pressed again on the USB keyboard: small letters from the PS/2 keyboard",
          usb=False, exact="echo lowq")
    leds = g.trace()[2][l0:]
    ob["the PS/2 keyboard's lights, as the BIOS wrote them (scroll 1, num 2, caps 4)"] = leds
    g.r["lock_notices"] = g.log().count(H.LOCK_NOTICE)
    # the mice
    if a.ctmouse:
        g.cmd(P, "C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded")
        ob["the DOS mouse driver's lines"] = [r for r in g.r["screens"]["the DOS mouse driver loaded"] if r.strip()][-5:]
    r0 = g.mread(P, "the reset and the first reading", "R")
    ob["INT 33h reset before any USB mouse (AX, BX)"] = [r0.get("reset_ax"), r0.get("reset_bx")]
    ob["QEMU's pointers before the USB mouse"] = g.mice()[0]
    d3a = len(g.trace()[1])
    g.move(5, 3)
    r1 = g.mread(P, "after the PS2 mouse moved right and down")
    d3b = len(g.trace()[1])
    moved = "x" in r0 and "x" in r1 and r1["x"] > r0["x"] and r1["y"] > r0["y"]
    if a.ctmouse:
        ck["the PS/2 mouse with the driver loaded, a DOS mouse driver: motion right and down"] = moved
        ck["the PS/2 mouse's motion is its own: no byte written as from the auxiliary device (D3h)"] = d3b == d3a
    else:
        ob["the PS/2 mouse with the driver's own INT 33h provider: motion seen"] = moved
    ck["the USB mouse plugged in: attached by the HID core"] = g.plug(
        H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
    ob["QEMU's pointers with the USB mouse"] = g.mice()[0]
    ck["QEMU's motion goes to the USB mouse"] = g.choose("QEMU HID Mouse")
    r1 = g.mread(P, "before the USB mouse moved")
    d3a = len(g.trace()[1])
    g.move(5, 3)
    r2 = g.mread(P, "after the USB mouse moved right and down")
    d3b = len(g.trace()[1])
    ck["the USB mouse: motion right and down"] = "x" in r1 and "x" in r2 and r2["x"] > r1["x"] and r2["y"] > r1["y"]
    if a.ctmouse:
        # record 0003, section 6.6: the driver calls the DOS mouse driver's handler itself
        ck["the USB mouse's motion given to the handler by the driver: no byte written as from the "
           "auxiliary device (D3h)"] = d3b == d3a
    ck["QEMU's motion goes to the PS/2 mouse again"] = g.choose("QEMU PS/2 Mouse")
    d3a = len(g.trace()[1])
    g.move(-5, -3)
    r3 = g.mread(P, "after the PS2 mouse moved left and up")
    d3b = len(g.trace()[1])
    moved = "x" in r3 and "x" in r2 and r3["x"] < r2["x"] and r3["y"] < r2["y"]
    if a.ctmouse:
        ck["the PS/2 mouse with a USB mouse plugged in: motion left and up"] = moved
        ck["the PS/2 mouse's motion again its own (no D3h)"] = d3b == d3a
        g.button("left", True)
        r4 = g.mread(P, "the PS2 mouse's left button held")
        g.button("left", False)
        ck["the PS/2 mouse's left button held: bit 0"] = r4.get("b") == 1
        g.choose("QEMU HID Mouse")
        g.button("right", True)
        r5 = g.mread(P, "the USB mouse's right button held")
        g.button("right", False)
        r6 = g.mread(P, "the buttons let go")
        ck["the USB mouse's right button held: bit 1"] = r5.get("b") == 2
        ck["the buttons let go: none"] = r6.get("b") == 0
    else:
        ob["the PS/2 mouse with the provider and a USB mouse plugged in: motion seen"] = moved
    # the USB devices unplugged: the PS/2 pair goes on
    g0 = g.log().count(": gone, from")
    g.q.cmd("device_del", id="ptr")
    g.q.cmd("device_del", id="kbd")
    ck["both USB devices unplugged: gone in the log"] = g.wait_log(": gone, from", g0 + 2, 20)
    time.sleep(2)
    g.cmd(P, "ECHO PS2.ALONE", ["PS2.ALONE"], "USB unplugged: the PS/2 keyboard types")
    if a.ctmouse:
        r7 = g.mread(P, "USB unplugged before the PS2 mouse moved")
        g.move(5, 3)
        r8 = g.mread(P, "USB unplugged after the PS2 mouse moved")
        ck["USB unplugged: the PS/2 mouse moves"] = "x" in r7 and "x" in r8 and r8["x"] > r7["x"] and r8["y"] > r7["y"]
    g.ending()


def sc_ps2_after(g):
    if g.a.no_driver:
        return
    pcap = os.path.join(g.dir, "kbd.pcap")
    reps = H.led_reports(pcap) or []
    g.r["led_reports"] = reps
    g.ck["the USB keyboard's Caps Lock light set and cleared (its output reports)"] = \
        any(v & 2 for v in reps) and bool(reps) and not (reps[-1] & 2)


def sc_kbd2(g):
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    pa, pb = os.path.join(g.dir, "kbda.pcap"), os.path.join(g.dir, "kbdb.pcap")
    g.prepare()
    g.start(["secondary-vga,id=vga1", "secondary-vga,id=vga2"] + ctl +
            ["usb-kbd,id=kbda,bus=hc0.0,port=%s,display=vga1,pcap=%s" % (ports[0], pa),
             "usb-kbd,id=kbdb,bus=hc0.0,port=%s,display=vga2,pcap=%s" % (ports[1], pb)])
    A, B, P = "vga1", "vga2", None
    if not g.boot():
        return
    ck["the HID core attached two keyboards"] = len(re.findall(H.HIDDEV + "keyboard", g.log())) == 2
    g.cmd(A, "ECHO KBD.A-1", ["KBD.A-1"], "the first USB keyboard: a line typed", usb=True, usb_source=True)
    g.cmd(B, "ECHO KBD.B-1", ["KBD.B-1"], "the second USB keyboard: a line typed", usb=True, usb_source=True)
    g.cmd(P, "ECHO KBD.P-1", ["KBD.P-1"], "the PS/2 keyboard: a line typed", usb=False)
    # a line typed in turns, a letter each
    g.type(A, "CLS\n")
    time.sleep(1)
    for i, ch in enumerate("ECHO TURNSQXJ"):
        g.type(A if i % 2 == 0 else B, ch)
    g.type(B, "\n")
    time.sleep(1.5)
    txt = g.shot("a line typed in turns")
    ck["a line typed a letter in turn on the two USB keyboards"] = sum(1 for r in txt if "turnsqxj" in r.lower()) >= 2
    H.keyboard_check_not_run(g.r, "in turns: every key event logged")
    # Shift on one, letters on the other
    g.type(A, "CLS\n")
    time.sleep(1)
    g.type(B, "echo ")
    g.down(A, "shift")
    time.sleep(0.3)
    g.type(B, "mixq")
    g.up(A, "shift")
    time.sleep(0.3)
    g.type(B, "\n")
    time.sleep(1.5)
    txt = g.shot("Shift on the first letters on the second")
    ck["Shift held on the first USB keyboard, letters typed on the second: capitals"] = any("echo MIXQ" in r for r in txt)
    # the lock keys across the two
    g.press(A, "caps_lock")
    time.sleep(2.5)
    g.cmd(B, "echo capq", ["CAPQ"], "Caps Lock pressed on the first: capitals from the second",
          usb=True, exact="ECHO CAPQ", usb_source=True)
    g.press(B, "caps_lock")
    time.sleep(2.5)
    g.cmd(A, "echo lowq", ["lowq"], "Caps Lock pressed again on the second: small letters from the first",
          usb=True, exact="echo lowq", usb_source=True)
    g.press(B, "num_lock")
    time.sleep(2.5)
    g.press(A, "num_lock")
    time.sleep(2.5)
    g.press(A, "scroll_lock")
    time.sleep(2.5)
    g.press(B, "scroll_lock")
    time.sleep(2.5)
    g.r["lock_notices"] = g.log().count(H.LOCK_NOTICE)
    # a key held on one while the other types
    g.type(A, "CLS\n")
    time.sleep(1)
    g.down(A, "r")
    time.sleep(1.5)
    g.type(B, "z")
    time.sleep(1.0)
    g.up(A, "r")
    time.sleep(1.0)
    txt = g.shot("a key held on the first a key typed on the second")
    line = [r for r in txt if r.strip()][-1]
    ob["a key held on the first keyboard, a key typed on the second: the prompt's line"] = line
    ck["a key held on the first USB keyboard repeats (8 or more)"] = line.count("r") >= 8
    ck["a key typed on the second meanwhile is seen"] = "z" in line
    g.press(P, "ctrl", "c")
    time.sleep(1.5)
    # Print Screen: the BIOS calls INT 05h; counted on each keyboard, the PS/2 keyboard's the measure
    counts = {}
    for name, dev, key in (("the PS/2 keyboard", P, "print"), ("the first USB keyboard", A, "print"),
                           ("the second USB keyboard", B, "print"), ("the PS/2 keyboard, with Shift", P, "shift+print"),
                           ("the first USB keyboard, with Shift", A, "shift+print")):
        g.type(P, "CLS\n")
        time.sleep(1)
        d2a = len(g.trace()[0])
        g.type(P, "C:\\RDCU\\KBT P 5\n")
        time.sleep(1.8)
        g.press(dev, *key.split("+"), hold=0.12)
        txt, ok = g.wait_screen(r"KBT END", 25, "Print Screen on " + name)
        m = [re.search(r"KBT INT5=([0-9A-F]{4})", r) for r in txt]
        m = [x for x in m if x]
        counts[name] = int(m[0].group(1), 16) if m else None
        if dev is not None:
            ob["Print Screen on %s: the bytes written as from the keyboard" % name] = \
                " ".join("%02X" % v for v in g.trace()[0][d2a:])
        time.sleep(1)
    ob["INT 05h calls counted after one Print Screen"] = counts
    ck["Print Screen on the PS/2 keyboard calls INT 05h once (the measure)"] = counts.get("the PS/2 keyboard") == 1
    ck["Print Screen on the first USB keyboard: INT 05h as often as from the PS/2 keyboard"] = \
        counts.get("the first USB keyboard") == counts.get("the PS/2 keyboard") is not None
    ck["Print Screen on the second USB keyboard: INT 05h as often as from the PS/2 keyboard"] = \
        counts.get("the second USB keyboard") == counts.get("the PS/2 keyboard") is not None
    ck["Shift+Print Screen on the first USB keyboard: INT 05h as often as from the PS/2 keyboard"] = \
        counts.get("the first USB keyboard, with Shift") == counts.get("the PS/2 keyboard, with Shift") is not None
    # Pause: the BIOS waits inside its keyboard interrupt until another key comes
    pause = {}
    for mode, how in (("B", "through the video BIOS"), ("D", "through DOS")):
        for name, dev in (("the PS/2 keyboard", P), ("the first USB keyboard", A), ("the second USB keyboard", B)):
            label = "Pause on %s, output %s" % (name, how)
            g.type(P, "CLS\n")
            time.sleep(1)
            g.type(P, "C:\\RDCU\\KBT %s 9\n" % mode)
            time.sleep(2.0)
            s0 = g.text()
            time.sleep(0.4)
            running = g.text() != s0
            d2a = len(g.trace()[0])
            g.press(dev, "pause", hold=0.1)
            time.sleep(1.2)
            s1 = g.text()
            time.sleep(2.0)
            s2 = g.text()
            frozen = s1 == s2 and not any("KBT END" in r for r in s2)
            g.shot(label + " paused")
            sent = " ".join("%02X" % v for v in g.trace()[0][d2a:])
            g.press(dev, "spc", hold=0.1)
            time.sleep(1.0)
            s3 = g.text()
            time.sleep(0.5)
            s4 = g.text()
            resumed = s3 != s4 or s3 != s2
            rescue = False
            if not resumed:
                g.press(P, "spc", hold=0.1)
                rescue = True
                time.sleep(1)
            txt, ended = g.wait_screen(r"KBT END", 40, label + " ended")
            pause[label] = dict(running_before=running, stopped=frozen, went_on_at_a_key=resumed,
                                the_ps2_keyboard_needed=rescue, ended=ended)
            # the PS/2 keyboard is the measure: a BIOS that does not stop at its Pause
            # (SeaBIOS) cannot show a USB keyboard's Pause stopping anything
            if dev is None:
                measure = frozen
                ck[label + ": the output ran and the program ended (the measure)"] = running and ended
            else:
                pause[label]["bytes_written_as_from_the_keyboard"] = sent
                ck[label + ": the bytes E1 1D 45 E1 9D C5, nothing at the release"] = sent == "E1 1D 45 E1 9D C5"
                ck[label + ": as from the PS/2 keyboard (the output %s)" % ("stops" if measure else "does not stop")] = \
                    running and frozen == measure
                ck[label + ": the program goes on and ends"] = ended and (resumed or not frozen)
            time.sleep(1.5)
    ob["Pause"] = pause
    g.cmd(A, "ECHO AFTER.ALL", ["AFTER.ALL"], "after it all: a line on the first USB keyboard", usb=True, usb_source=True)
    g.ending()


def sc_kbd2_after(g):
    ck = g.ck
    ra = H.led_reports(os.path.join(g.dir, "kbda.pcap")) or []
    rb = H.led_reports(os.path.join(g.dir, "kbdb.pcap")) or []
    g.r["led_reports"] = {"first": ra, "second": rb}
    H.keyboard_check_not_run(g.r, "the lights: every lock state given to the core reached both keyboards, in order")
    ck["the lights: Num, Caps and Scroll each seen set and clear on both keyboards"] = \
        all(any(v & bit for v in r) and any(not (v & bit) for v in r) for bit in (1, 2, 4) for r in (ra, rb))


def ups_downs(bytes_):
    ups = sum(1 for i in range(len(bytes_) - 1) if bytes_[i] == 0xE0 and bytes_[i + 1] == 0x48)
    downs = sum(1 for i in range(len(bytes_) - 1) if bytes_[i] == 0xE0 and bytes_[i + 1] == 0x50)
    return ups, downs


def sc_wheel(g):
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    g.prepare()
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    if not a.ctmouse:
        devs.append("usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1])
    g.start(devs)
    U = "vga1"
    if not g.boot():
        return
    if a.ctmouse:
        # plugged in after the prompt: SeaBIOS, finding a USB mouse at boot, keeps the
        # pointing device calls to itself (roadmap question 70)
        ck["the USB mouse plugged in: attached by the HID core"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
        g.cmd(U, "C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded", usb=True)
        ob["the DOS mouse driver's lines"] = [r for r in g.r["screens"]["the DOS mouse driver loaded"] if r.strip()][-5:]
    else:
        ck["the HID core attached the mouse"] = re.search(H.HIDDEV + "mouse", g.log()) is not None
    g.choose("QEMU HID Mouse")
    r0 = g.mread(U, "the reset", "R", usb=True)
    ck["INT 33h reset: a mouse installed (AX FFFF)"] = r0.get("reset_ax") == 0xFFFF
    # before the wheel call: a notch is cursor keys
    d2a = len(g.trace()[0])
    g.notch("wheel-up")
    time.sleep(2)
    g.press(U, "ctrl", "c")
    time.sleep(1.5)
    new = g.trace()[0][d2a:]
    ob["before the wheel call, a notch up: Up and Down strokes"] = ups_downs(new)
    r1 = g.mread(U, "before the wheel call after a notch", usb=True)
    ob["before the wheel call: BH of function 03h after a notch"] = r1.get("wheel")
    if not a.ctmouse:
        ck["before the wheel call: a notch is three Up strokes"] = ups_downs(new) == (3, 0)
        ck["before the wheel call: BH of function 03h stays 0"] = r1.get("wheel") == 0
    # the wheel call
    rw = g.mread(U, "the wheel call", "W", usb=True)
    ob["function 11h: AX, CX"] = ["%04X" % rw.get("wheel_ax", 0), "%04X" % rw.get("wheel_cx", 0)]
    has = rw.get("wheel_ax") == 0x574D and rw.get("wheel_cx", 0) & 1 == 1
    if not a.ctmouse:
        ck["function 11h answers AX 574Dh, CX bit 0 (a wheel)"] = has
    else:
        # a DOS mouse driver that knows the call but found no wheel on its PS/2 mouse
        # (the packets are of three bytes): the wheel must stay the cursor keys'
        ob["the DOS mouse driver has the wheel call and found a wheel"] = has
    if not has:
        d2a = len(g.trace()[0])
        g.notch("wheel-up")
        time.sleep(2)
        g.press(U, "ctrl", "c")
        time.sleep(1.5)
        ud = ups_downs(g.trace()[0][d2a:])
        ob["after the wheel call answered with no wheel, a notch up: Up and Down strokes"] = ud
        ck["no wheel at the DOS mouse driver: a notch stays three Up strokes"] = ud == (3, 0)
    if has:
        d2a = len(g.trace()[0])
        g.notch("wheel-up")
        g.notch("wheel-up")
        time.sleep(1.5)
        r2 = g.mread(U, "after two notches up", usb=True)
        r3 = g.mread(U, "read again", usb=True)
        g.notch("wheel-down")
        time.sleep(1.5)
        r4 = g.mread(U, "after a notch down", usb=True)
        new = g.trace()[0][d2a:]
        ob["after the wheel call: BH after two notches up, read again, after a notch down"] = \
            [r2.get("wheel"), r3.get("wheel"), r4.get("wheel")]
        ob["after the wheel call: Up and Down strokes"] = ups_downs(new)
        ck["after the wheel call: two notches up counted in BH (2 or -2)"] = abs(r2.get("wheel") or 0) == 2
        ck["after the wheel call: the count cleared by the reading"] = r3.get("wheel") == 0
        ck["after the wheel call: a notch down counted with the other sign"] = \
            (r4.get("wheel") or 0) * (r2.get("wheel") or 0) == -2
        ck["after the wheel call: no cursor key made of the wheel"] = ups_downs(new) == (0, 0)
        # a reset: is the wheel the cursor keys' again?
        g.mread(U, "the reset again", "R", usb=True)
        d2a = len(g.trace()[0])
        g.notch("wheel-up")
        time.sleep(2)
        g.press(U, "ctrl", "c")
        time.sleep(1.5)
        ud = ups_downs(g.trace()[0][d2a:])
        ob["after a reset (function 00h), a notch up: Up and Down strokes"] = ud
        if not a.ctmouse:
            # design record 0003, section 6.5: the reset gives the wheel back to the cursor
            # keys, and a client takes it again by its own call
            ck["after a reset: a notch is three Up strokes again"] = ud == (3, 0)
            rw2 = g.mread(U, "the wheel call again", "W", usb=True)
            ck["the wheel call again answers AX 574Dh"] = rw2.get("wheel_ax") == 0x574D
            g.mread(U, "read once after the wheel call again", usb=True)    # the notches made meanwhile
            d2a = len(g.trace()[0])
            g.notch("wheel-up")
            time.sleep(1.5)
            r6 = g.mread(U, "after the wheel call again, a notch up", usb=True)
            ud = ups_downs(g.trace()[0][d2a:])
            ob["after the wheel call again: BH after a notch up, Up and Down strokes"] = [r6.get("wheel"), ud]
            ck["after the wheel call again: the notch counted in BH, no cursor key"] = \
                abs(r6.get("wheel") or 0) == 1 and ud == (0, 0)
    # buttons: the middle one
    g.button("middle", True)
    r5 = g.mread(U, "the middle button held", usb=True)
    g.button("middle", False)
    if a.ctmouse:
        ob["the middle button held, as the DOS mouse driver gives it (function 03h, BL)"] = r5.get("b")
    else:
        ck["the middle button held: bit 2"] = r5.get("b") == 4
    # the fourth and fifth buttons and the horizontal wheel (task 2.3), as QEMU's usb-mouse
    # can send them (input-send-event buttons side, extra, wheel-left, wheel-right); what
    # the mouse's report descriptor declares is read by toolrun.py (/D), so a reading that
    # shows nothing here is told from a button the driver lost by that descriptor
    for name in ("side", "extra"):
        g.button(name, True)
        rb = g.mread(U, "the %s button held" % name, usb=True)
        g.button(name, False)
        rn = g.mread(U, "the %s button let go" % name, usb=True)
        ob["the %s button held, then let go (function 03h, BL)" % name] = [rb.get("b"), rn.get("b")]
    for name in ("wheel-left", "wheel-right"):
        g.mread(U, "before a notch %s" % name, usb=True)
        d2a = len(g.trace()[0])
        g.notch(name)
        time.sleep(1.5)
        rh = g.mread(U, "after a notch %s" % name, usb=True)
        g.press(U, "ctrl", "c")
        time.sleep(1.0)
        ob["a notch %s: BH of function 03h, Up and Down strokes" % name] = [rh.get("wheel"), ups_downs(g.trace()[0][d2a:])]
    g.ending()


def sc_touch(g):
    """a touch screen as the driver gives it (the HID core's tap, hold and drag): the
    position is absolute, so the first contact moves the pointer there; a short tap is a
    left click; a finger held still past RdcUsbHidTouchHoldTime (900 ms) is a right
    click and no left button; a finger that moves before that drags with the left one"""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    g.prepare()
    g.start(["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0],
                                              "usb-hid-touch,id=tch,kind=touch,bus=hc0.0,port=%s" % ports[1]])
    U = "vga1"
    if not g.boot():
        return

    # the waits are the host's; the guest's clock follows it (no -icount), so a tap of
    # 0.25 s stays well inside the 900 ms hold and spans several of the driver's polls
    def finger(text, wait):
        g.q.cmd("qom-set", path="/machine/peripheral/tch", property="touch", value=text)
        time.sleep(wait)

    def at(r, x, y):
        # a pixel each way for the scaling's rounding
        return "x" in r and "y" in r and abs(r["x"] - x) <= 1 and abs(r["y"] - y) <= 1

    def counts(label):
        left = g.mread(U, label + ": left", "P", usb=True)
        right = g.mread(U, label + ": right", "Q", usb=True)
        ob[label + ": presses and releases"] = [left.get("left_press"), left.get("left_release"),
                                                right.get("right_press"), right.get("right_release")]
        return ob[label + ": presses and releases"]

    r0 = g.mread(U, "touch: the reset", "R", usb=True)
    ck["INT 33h reset: a mouse installed (AX FFFF)"] = r0.get("reset_ax") == 0xFFFF
    counts("before any contact")

    finger("500:500", 0.25)
    finger("", 1.5)
    r1 = g.mread(U, "touch: after a short tap", usb=True)
    ck["a short tap: the pointer at the tapped place"] = at(r1, 319, 99)
    ck["a short tap: no button left held"] = r1.get("b") == 0
    ck["a short tap: one left click and no right one"] = counts("a short tap") == [1, 1, 0, 0]

    finger("300:300", 2.0)
    r2 = g.mread(U, "touch: a finger held still", usb=True)
    ck["a finger held still: the pointer at its place"] = at(r2, 192, 60)
    ck["a finger held still: no button held"] = r2.get("b") == 0
    ck["a finger held still: the right click while it is still down, no left one"] = counts("a hold") == [0, 0, 1, 1]
    finger("", 1.5)
    ck["the held finger lifted: no further click"] = counts("a hold lifted") == [0, 0, 0, 0]

    finger("500:500", 0.25)
    finger("800:800", 2.0)
    r3 = g.mread(U, "touch: dragged right and down", usb=True)
    ck["dragged before the hold time: the left button held"] = r3.get("b") == 1
    ck["dragged right and down: the pointer moved so"] = at(r3, 511, 159)
    finger("300:300", 1.5)
    r4 = g.mread(U, "touch: dragged left and up", usb=True)
    ck["dragged on: the left button still held"] = r4.get("b") == 1
    ck["dragged left and up: the pointer moved so"] = at(r4, 192, 60)
    finger("", 1.5)
    r5 = g.mread(U, "touch: lifted", usb=True)
    ck["the finger lifted: the pointer stayed"] = at(r5, 192, 60)
    ck["the finger lifted: no button held"] = r5.get("b") == 0
    ck["a drag: one left press and release and no right one"] = counts("a drag") == [1, 1, 0, 0]
    ob["the reads"] = [r1, r2, r3, r4, r5]
    g.ending()


def sc_both(g):
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 3)
    g.prepare()
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    late = bool(a.ctmouse)
    if not late:
        devs += ["usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1], "usb-tablet,id=tab,bus=hc0.0,port=%s" % ports[2]]
    g.start(devs)
    U = "vga1"
    tabpat = H.HIDDEV + r"(tablet|pointer|absolute pointer|touch|digitizer)"
    if not g.boot():
        return
    if late:
        ck["the mouse plugged in: attached"] = g.plug(H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
        ck["the tablet plugged in: attached"] = g.plug(tabpat, driver="usb-tablet", id="tab", bus="hc0.0", port=ports[2])
        g.cmd(U, "C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded", usb=True)
    else:
        ck["the HID core attached the mouse"] = re.search(H.HIDDEV + "mouse", g.log()) is not None
        ck["the HID core attached the tablet"] = re.search(tabpat, g.log()) is not None
    ob["QEMU's pointers"] = g.mice()[0]
    g.choose("QEMU HID Mouse")
    g.place(16000, 16000)
    r0 = g.mread(U, "the reset the tablet in the middle", "R", usb=True)
    ck["INT 33h reset: a mouse installed (AX FFFF)"] = r0.get("reset_ax") == 0xFFFF
    g.place(16000, 16000)
    g.place(16400, 16400)
    r1 = g.mread(U, "the tablet moved a little", usb=True)
    g.move(5, 3)
    r2 = g.mread(U, "after the mouse moved right and down", usb=True)
    ck["the mouse beside a tablet: motion right and down"] = "x" in r1 and "x" in r2 and r2["x"] > r1["x"] and r2["y"] > r1["y"]
    g.place(8000, 8000)
    r3 = g.mread(U, "after the tablet moved up and left", usb=True)
    ck["the tablet beside a mouse: motion left and up"] = "x" in r3 and "x" in r2 and r3["x"] < r2["x"] and r3["y"] < r2["y"]
    if not late:
        want = (8000 * 639 / 32767.0, 8000 * 199 / 32767.0)
        ck["the provider: the position is the tablet's after the tablet moved"] = \
            "x" in r3 and abs(r3["x"] - want[0]) <= 1 and abs(r3["y"] - want[1]) <= 1
    g.move(5, 3)
    r4 = g.mread(U, "after the mouse moved again", usb=True)
    ck["the mouse again: motion right and down from where the tablet left the pointer"] = \
        "x" in r4 and "x" in r3 and r4["x"] > r3["x"] and r4["y"] > r3["y"]
    g.place(24000, 24000)
    r5 = g.mread(U, "after the tablet moved down and right", usb=True)
    ck["the tablet again: motion right and down"] = "x" in r5 and "x" in r4 and r5["x"] > r4["x"] and r5["y"] > r4["y"]
    # the buttons of each
    g.choose("QEMU HID Mouse")
    g.button("left", True)
    r6 = g.mread(U, "the mouse's left button held", usb=True)
    g.button("left", False)
    r7 = g.mread(U, "the mouse's button let go", usb=True)
    g.choose("QEMU HID Tablet")
    g.button("right", True)
    r8 = g.mread(U, "the tablet's right button held", usb=True)
    g.button("right", False)
    r9 = g.mread(U, "the tablet's button let go", usb=True)
    ck["the mouse's left button held: bit 0"] = r6.get("b") == 1
    ck["let go: none"] = r7.get("b") == 0
    ck["the tablet's right button held: bit 1"] = r8.get("b") == 2
    ck["let go again: none"] = r9.get("b") == 0
    # one's button held while the other moves
    g.choose("QEMU HID Mouse")
    g.button("left", True)
    g.place(12000, 12000)
    r10 = g.mread(U, "the mouse's button held the tablet moved", usb=True)
    g.button("left", False)
    r11 = g.mread(U, "the mouse's button let go after the tablet moved", usb=True)
    ob["the mouse's left button held, then the tablet moved: buttons read, and after the mouse let go"] = \
        [r10.get("b"), r11.get("b")]
    # the wheel of each
    for name in ("QEMU HID Mouse", "QEMU HID Tablet"):
        g.choose(name)
        d2a = len(g.trace()[0])
        g.notch("wheel-up")
        time.sleep(2)
        g.press(U, "ctrl", "c")
        time.sleep(1.5)
        ud = ups_downs(g.trace()[0][d2a:])
        ob["a notch up on %s: Up and Down strokes" % name] = ud
        ck["a notch of the wheel on %s: three Up strokes" % name] = ud == (3, 0)
    # the fourth and fifth buttons of each (task 2.3), observed
    for name in ("QEMU HID Mouse", "QEMU HID Tablet"):
        g.choose(name)
        for bn in ("side", "extra"):
            g.button(bn, True)
            rb = g.mread(U, "%s: the %s button held" % (name, bn), usb=True)
            g.button(bn, False)
            rn = g.mread(U, "%s: the %s button let go" % (name, bn), usb=True)
            ob["%s: the %s button held, then let go (function 03h, BL)" % (name, bn)] = [rb.get("b"), rn.get("b")]
    g.ending()


# the screen cleared, so that a prompt after it is the next start's; DOS's disk reset; INT 19h
I19COM = bytes([0xB8, 0x03, 0x00, 0xCD, 0x10, 0xB4, 0x0D, 0xCD, 0x21, 0xCD, 0x19])


def usbboot_int19(g, P):
    """INT 19h from a program; what became of the start it makes, for the record"""
    def posts():
        with open(os.path.join(g.dir, "seabios.log"), "rb") as fh:
            return fh.read().count(b"SeaBIOS (version")
    n, before, resets = g.log().count(H.BANNER4), posts(), len(g.q.reset_times)
    g.type(P, "C:\\RDCU\\I19\n")
    time.sleep(3)
    txt, ok = g.wait_screen(re.escape(H.MARK), 240, "after INT 19h")
    g.ob["INT 19h: the start it makes reached the prompt"] = ok and (g.a.no_driver or g.log().count(H.BANNER4) > n)
    g.ob["INT 19h: the machine reset, and the BIOS's POST ran again"] = len(g.q.reset_times) > resets and posts() > before
    g.ob["INT 19h: the last lines of the screen"] = [r for r in txt if r.strip()][-4:]


def start_usbboot(g):
    a = g.a
    ctl, _ = layout(a.hc, 1)
    port = "5" if a.hc in ("xhci", "nec") and a.usb2 else "1"
    extra = []
    beside = getattr(a, "beside", "none")
    if beside == "ide":
        img = os.path.join(g.dir, "beside.img")
        H.make_vol(img, 48, False, {"IDEDISK.TXT": b"RDCU: the IDE disk beside\r\n"}, "RDCUIDE")
        extra = ["-drive", "if=none,id=bes0,format=raw,file=%s" % img, "-device", "ide-hd,drive=bes0,bus=ide.0,unit=0,bootindex=2"]
    elif beside in ("usb", "clone"):
        img = os.path.join(g.dir, "beside.img" if beside == "usb" else "beside.qcow2")
        if beside == "usb":
            H.make_vol(img, 48, False, {"SECOND.TXT": b"RDCU: the USB disk beside\r\n"}, "RDCUTWO")
        else:
            shutil.copyfile(g.disk, img)        # the run's own overlay: the same sectors
        extra = ["-drive", "if=none,id=bes0,format=%s,file=%s" % (H.disk_fmt(img), img)]
        ctl = ctl + ["usb-storage,id=beside,drive=bes0,bus=hc0.0,port=%s,bootindex=2" % ("6" if port == "5" else "2")]
    g.start(ctl, usb_disk=port, extra=extra)


def usbboot_left(e9):
    """record 0002, section 4.12: every controller left, the line of the driver, not that of one BIOS disk"""
    return any("left to the BIOS" in ln and "BIOS disk 8" not in ln for ln in e9.split("\n"))


def usbboot_clone(g, txt):
    """design record 0051, section 4.2: 80h bound to neither of two disks that match it"""
    c, ob = g.ck, g.ob
    e9 = g.log()
    c["the clone: 80h ambiguous, in the log"] = "BIOS disk 80h matches 2 disks: ambiguous" in e9
    c["the clone: no BIOS disk served"] = re.search(r"BIOS disk 8\dh is slot \d+", e9) is None
    c["the clone: the driver's line on the screen"] = any("a USB disk the BIOS numbered cannot be matched" in r for r in txt)
    ob["the clone: handed back, or kept holding"] = [n for n, t in (
        ("handed back", "handed back to the BIOS"), ("kept holding", "could not be taken back")) if t in "".join(txt)]
    c["the clone: the disk handed back or the restart asked for, on the screen"] = \
        len(ob["the clone: handed back, or kept holding"]) == 1
    c["the clone: no drives or ports told of by a driver that serves none"] = \
        not any("RDCUDOS: drives" in r or "USB serial ports" in r for r in txt)
    ob["the clone: DOS went on to a prompt from the BIOS's disk"] = any(H.MARK in r for r in txt)


def sc_usbboot(g):
    a, ck, ob = g.a, g.ck, g.ob
    extra = {"/RDCU/F64K.BIN": H.gen_data(65536, 12), "/RDCU/I19.COM": I19COM}
    if a.no_driver and a.mem == "high" and a.system == "msdos622":
        # the measure for a driver loaded high from the BIOS's USB disk: one of DOS's own
        cfg = H.config_sys(a.system, a.mem, False, no_dos_high=a.no_dos_high) + "DEVICEHIGH=C:\\DOS\\ANSI.SYS\r\n"
        if a.stacks0:
            cfg += "STACKS=0,0\r\n"
        extra["/" + H.SYSTEMS[a.system]["config"]] = cfg.encode("ascii")
    g.prepare(extra=extra, driver=not a.no_driver)
    start_usbboot(g)
    P = None
    c = g.ck
    if a.no_driver:
        # the measure without the driver: does DOS reach its prompt from the BIOS's USB disk
        txt, ok = g.wait_screen(re.escape(H.MARK), a.boot_wait, "boot")
        c["without the driver: DOS started from the BIOS's USB disk, the prompt"] = ok
        g.ob["without the driver: the last lines of the screen"] = [r for r in txt if r.strip()][-4:]
        if ok:
            time.sleep(2)
            usbboot_int19(g, P)
        return
    try:
        if a.beside == "clone":
            txt, ok = g.wait_screen("cannot be matched", a.boot_wait, "boot")
            c["DOS started from the BIOS's USB disk: the driver loaded"] = H.BANNER4 in g.log()
            t0 = time.time()                    # the lines after it, and a prompt where DOS goes on
            while time.time() - t0 < 120 and not any(H.MARK in r for r in txt):
                time.sleep(2)
                txt = g.text()
            usbboot_clone(g, g.shot("after the match"))
            return
        txt, ok = g.wait_screen(re.escape(H.MARK), a.boot_wait, "boot")
        c["DOS started from the BIOS's USB disk: the prompt"] = ok
        e9 = g.log()
        c["the driver's banner (loaded from the USB disk)"] = H.BANNER4 in e9
        if a.marks:
            H.check_marker_order(c, e9, ok)
        if a.mem == "high" and H.BANNER4 in e9:
            H.check_bios_sector_buffer(c, ob, e9)
        if not ok:
            return
        time.sleep(2)
        c["self-test passed"] = "self-test passed" in e9
        # record 0002, section 4.12: the boot disk not read through the BIOS, no take-over
        left = usbboot_left(e9)
        ob["the controllers left to the BIOS"] = left
        if left:
            c["left to the BIOS: said on the screen, and the driver not installed"] = \
                any("left to the BIOS" in r for r in txt) and any("not installed" in r for r in txt)
            c["left to the BIOS: no controller started"] = re.search(r"RDCUDOS: \w+ at \d\d:", e9) is None
        else:
            c["the BIOS's disk 80h matched and served"] = re.search(r"BIOS disk 80h is slot \d+", e9) is not None
            ob["the ORIG13 pointer"] = re.findall(r"shell: ORIG13: (\w+)", e9)
            if a.beside == "usb":
                c["the USB disk beside: BIOS disk 81h served from the other slot"] = \
                    re.search(r"BIOS disk 81h is slot \d+", e9) is not None
            elif a.beside == "ide":
                c["the IDE disk beside: 81h left to the BIOS"] = re.search(r"BIOS disk 81h is slot \d+", e9) is None and \
                    re.search(r"BIOS disk 81h: (its device path names another interface|no EDD 3.0 device path)", e9) is not None
        ob["the driver's lines on the screen"] = [r for r in txt if "RDCUDOS" in r]
        ob["letters the driver gave of its own"] = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", e9)
        g.cmd(P, "DIR C:\\RDCU", ["RDCUDOS", "RDCUCORE"], "after the take-over: DIR of the boot disk")
        g.cmd(P, "COPY C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["copied|=>>"], "a file copied on the boot disk", 120)
        g.cmd(P, "FC /B C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["no differences"], "the copy compared", 240)
        g.cmd(P, "COPY C:\\RDCU\\F64K.BIN C:\\RDCU\\W64K.BIN", ["copied|=>>"], "64 KB written to the boot disk", 120)
        if a.beside in ("usb", "ide") and not left:
            g.cmd(P, "DIR D:", ["SECOND" if a.beside == "usb" else "IDEDISK"], "DIR of the disk beside")
        # FreeDOS 1.4's CHKDSK does not take a FAT32 volume and says so: its line is kept
        g.cmd(P, "CHKDSK C:", ["bytes|total|not currently supported"], "CHKDSK of the boot disk", 600)
        # every directory of the boot disk listed into a file on it
        g.cmd(P, "DIR C:\\ /S > C:\\RDCU\\TREE.TXT", [], "every directory of the boot disk listed into a file", 300)
        g.cmd(P, "MEM", ["memory"], "MEM")
        ob["CHKDSK's lines"] = [r for r in g.r["screens"]["CHKDSK of the boot disk"] if r.strip()][:14]
        # the warm restart: the BIOS must find its boot disk again
        n = g.log().count(H.BANNER4)
        g.press(P, "ctrl", "alt", "delete")
        time.sleep(3)
        txt, ok = g.wait_screen(re.escape(H.MARK), 600, "boot2")
        c["after Ctrl+Alt+Del: started from the USB disk again, the prompt"] = ok and g.log().count(H.BANNER4) > n
        if ok:
            time.sleep(2)
            e9 = g.log()
            if left:
                c["after the restart: left to the BIOS again"] = usbboot_left(e9[e9.rfind(H.BANNER4):])
            else:
                c["after the restart: 80h served again"] = re.search(r"BIOS disk 80h is slot \d+", e9[e9.rfind(H.BANNER4):]) is not None
            g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN C:\\RDCU\\W64K.BIN", ["no differences"], "after the restart: the written file compared", 120)
            if ok and not left:
                # design record 0051, section 4.6 and task 16.2-R2: which entry DOS's calls reach
                at = len(g.log())
                usbboot_int19(g, P)
                new = g.log()[at:]
                c["after INT 19h: the machine restarted, from the USB disk again to the prompt"] = \
                    "shell: restart: the BIOS cannot start from its USB disk again" in new and \
                    ob["INT 19h: the machine reset, and the BIOS's POST ran again"] and ob["INT 19h: the start it makes reached the prompt"]
                m = re.search(r"shell: INT 13h calls by the vector (\d+), by ORIG13 (\d+)", new)
                ob["INT 13h calls by the vector, by ORIG13"] = [int(m.group(1)), int(m.group(2))] if m else None
                c["INT 19h: the calls of each entry in the log, the ORIG13 pointer put back where hooked"] = \
                    m is not None and ("shell: ORIG13: put back as found" in new) == (ob["the ORIG13 pointer"][:1] == ["hooked"])
    finally:
        e9 = g.log()
        c["no breach of the waits"] = "served inline" not in e9
        c["the work stack's bottom intact"] = "overflow" not in e9
        g.r["blk_lines"] = [ln.strip() for ln in e9.split("\n") if "dos: blk:" in ln or "RDCUDOS:" in ln or "BIOS disk" in ln]
        g.ending()


def sc_usbboot_after(g):
    if g.a.no_driver:
        return
    try:
        got = H.get_file(g.disk, "/RDCU/W64K.BIN")
        cp = H.get_file(g.disk, "/RDCU/COPY.BIN")
        boots = H.get_file(g.disk, "/RDCU/BOOTS.TXT")
    except Exception as e:
        g.r["disk_error"] = str(e)
        got = cp = boots = None
    if g.a.beside == "clone":
        return
    g.ck["host: the 64 KB file written through the driver holds its bytes"] = got == H.gen_data(65536, 12)
    g.ck["host: the copy of RDCUCORE.BIN holds its bytes"] = \
        cp == open(os.path.join(g.a.driver, "RDCUCORE.BIN"), "rb").read()
    g.ck["host: each boot wrote its line to the disk"] = boots is not None and boots.count(b"boot") in (2, 3)
    try:
        tree = H.get_file(g.disk, "/RDCU/TREE.TXT") or b""
    except Exception as e:
        tree = b""
        g.r["tree_error"] = str(e)
    g.ob["the listing of every directory, written to the boot disk: bytes, lines"] = [len(tree), tree.count(b"\n")]
    g.ck["host: the listing of every directory is on the disk and names the driver's files"] = \
        b"RDCUDOS" in tree.upper() and b"COMMAND" in tree.upper() and tree.count(b"\n") > 100


BOOT_EHCI = "00:05.0"
BOOT_GROUP = ["00:1d.7", "00:1d.0", "00:1d.1", "00:1d.2"]
BOOT_XHCI = "00:06.0"
BOOT_NOWHERE = "00:09.0"


def loc_word(loc):
    """bb:dd.f as the word of a PCI location: the bus, five bits of device, three of function"""
    m = re.fullmatch(r"([0-9a-f]{2}):([0-9a-f]{2})\.([0-7])", loc)
    return int(m.group(1), 16) << 8 | int(m.group(2), 16) << 3 | int(m.group(3))


def sc_bootpath(g):
    """Design record 0002, section 4.12's option (b), built with design record 0008, section
    10.10: DOS started from the BIOS's USB disk on an EHCI (with --boot-group ICH9's, with its
    companions), a qemu-xhci beside it, and FAILBIOS.SYS giving the BIOS's answer for disk 80h
    the device path SeaBIOS does not fill."""
    a, ck, ob = g.a, g.ck, g.ob
    group = BOOT_GROUP if a.boot_group else [BOOT_EHCI]
    unread = a.unread_fake or (a.system == "fd14" and a.mem == "high")
    words = (["U"] if a.unread_fake else []) + \
        {"own": ["E=%04X" % loc_word(group[0])], "nowhere": ["E=%04X" % loc_word(BOOT_NOWHERE)], "none": []}[a.boot_path]
    mode = (8 if a.unread_fake else 0) | (0 if a.boot_path == "none" else 16)
    a.failbios = " ".join(words) if words else None
    extra = {"/RDCU/F64K.BIN": H.gen_data(65536, 12)}
    tool = os.path.join(a.driver, "RDCUTRDO.EXE")
    if os.path.exists(tool):
        extra["/RDCU/RDCUTRDO.EXE"] = open(tool, "rb").read()
    ob["the DOS tool beside the driver"] = os.path.exists(tool)
    g.prepare(extra=extra)
    stick = os.path.join(g.dir, "stick.img")
    H.make_vol(stick, 32, False, {"SECOND.TXT": b"RDCU stick: plugged into the xHCI\r\n"}, "RDCUXHCI")
    if a.boot_group:
        ctl = ["ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on",
               "ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on",
               "ich9-usb-uhci2,masterbus=hc0.0,firstport=2,addr=1d.1,multifunction=on",
               "ich9-usb-uhci3,masterbus=hc0.0,firstport=4,addr=1d.2,multifunction=on"]
    else:
        ctl = ["usb-ehci,id=hc0,addr=5"]
    ctl += ["qemu-xhci,id=xh,p2=4,p3=4,addr=6"]
    if a.boot_overflow:
        # Slots 0a to 0d, with function zero advertising each slot's other functions.
        extra_locs = ["00:%02x.%d" % (10 + i // 8, i % 8) for i in range(31)]
        ctl += ["pci-ohci,addr=%s,multifunction=on" % loc[3:] for loc in extra_locs]
    g.start(ctl, usb_disk="1", extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    P = None
    ob["the state expected"] = ("not read" if unread else "read") + ", the path: " + a.boot_path
    ob["FAILBIOS's words"] = a.failbios
    try:
        if a.boot_overflow:
            pci = g.q.cmd("query-pci")
            usb_locs = sorted("%02x:%02x.%d" % (bus["bus"], dev["slot"], dev["function"])
                              for bus in pci for dev in bus["devices"] if dev["class_info"]["class"] == 0x0c03)
            ob["QEMU USB PCI functions"] = usb_locs
            ck["QEMU has all 33 USB PCI functions"] = usb_locs == sorted(group + [BOOT_XHCI] + extra_locs)
        txt, ok = g.wait_screen(re.escape(H.MARK), a.boot_wait, "boot")
        ck["DOS started from the BIOS's USB disk: the prompt"] = ok
        e9 = g.log()
        ck["the driver's banner (loaded from the USB disk)"] = H.BANNER4 in e9
        if not ok:
            return
        time.sleep(2)
        e9 = g.log()
        flat = re.sub(r"\s+", "", "".join(txt))

        def shown(line):                    # on the screen, whatever the row it wraps at
            return re.sub(r"\s+", "", line) in flat
        if a.failbios is not None:
            ck["FAILBIOS loaded, its mode %d" % mode] = shown("FAILBIOS mode %d handler" % mode)
        ck["self-test passed"] = "self-test passed" in e9
        ob["the driver's lines on the screen"] = [r for r in txt if "RDCUDOS" in r]
        L_PATH = "the BIOS names its controller by EDD 3.0"
        L_ALL = "into the driver's memory: the USB controllers are left to the BIOS"
        L_HINT = "load the driver with DEVICE= in place of DEVICEHIGH= to have it take them"
        no_controller = "no USB controller for the disk DOS started from (80h): the USB controllers are left to the BIOS"
        L_NONE_LOG = "dos: worker: the BIOS names " + no_controller
        L_NONE_SCREEN = "RDCUDOS: the BIOS named " + no_controller
        L_OVERFLOW = "more USB controllers than the table holds: the USB controllers are left to the BIOS"
        left_log = re.findall(r"dos: (\w+) at ([0-9A-F]{8}): left alone: the disk DOS started from \(EDD 3\.0\)", e9)
        left_scr = re.findall(r"dos: screen: RDCUDOS: (\w+) at ([0-9a-f:.]+): left alone \(the disk DOS started from\)", e9)
        started = re.findall(r"RDCUDOS: (\w+) at ([0-9a-f:.]+) \([0-9a-f]{4}:[0-9a-f]{4}\)", e9)
        started = sorted(set(started))
        ob["the controllers left for the boot disk: the log's lines"] = left_log
        ob["the controllers started"] = started
        ob["the BIOS disk lines"] = [ln.strip() for ln in e9.split("\n") if "BIOS disk 8" in ln][:6]
        notinst = "RDCUDOS: not installed" in e9
        taken80 = re.search(r"BIOS disk 80h is slot \d+ \([^\r\n]*\): its INT 13h calls are served here", e9) is not None
        want_left = sorted(("EHCI" if i == 0 else "UHCI", loc) for i, loc in enumerate(group))
        if not unread:
            # read: nothing asked of the path, every controller taken as before
            ck["read: no line of the boot disk's controller, on the screen or in the log"] = \
                L_PATH not in e9 and not left_log and not left_scr and not shown(L_PATH)
            ck["read: installed"] = not notinst
            ck["read: every controller started"] = started == sorted(want_left + [("xHCI", BOOT_XHCI)])
            ck["read: the BIOS's disk 80h matched and served"] = taken80
        elif a.boot_path == "own" and not a.boot_overflow:
            ck["not read, the path names the controller: its line, in the log and on the screen"] = \
                e9.count(L_PATH) == 1 and shown(L_PATH)
            ck["no line of every controller left, and installed"] = \
                L_ALL not in e9 and L_NONE_LOG not in e9 and L_NONE_SCREEN not in e9 and not notinst
            ck["the boot disk's controller, and its group, left: the log's lines"] = \
                sorted((t, "%02x:%02x.%u" % (int(b, 16) >> 8, (int(b, 16) >> 3) & 31, int(b, 16) & 7))
                       for t, b in left_log) == want_left
            ck["the boot disk's controller, and its group, left: said on the screen"] = \
                sorted(left_scr) == want_left and all(shown("%s at %s: left alone (the disk DOS started from)" % x)
                                                      for x in want_left)
            ck["only the xHCI started"] = started == [("xHCI", BOOT_XHCI)]
            ck["the BIOS's disk 80h not taken over"] = not taken80
        else:
            if a.boot_overflow:
                ck["table full: the path line then the table line, in the log and on the screen"] = \
                    e9.count(L_PATH) == 1 and 0 <= e9.find(L_PATH) < e9.find("dos: " + L_OVERFLOW) and \
                    shown(L_PATH) and shown("RDCUDOS: " + L_OVERFLOW)
                ck["table full: no unmatched-path line or controller left by the path"] = \
                    L_NONE_LOG not in e9 and L_NONE_SCREEN not in e9 and not left_log and not left_scr
            elif a.boot_path == "nowhere":
                ck["not read, the path names no controller: the two lines, in the log and on the screen"] = \
                    e9.count(L_PATH) == 1 and shown(L_PATH) and \
                    0 <= e9.find(L_PATH) < e9.find(L_NONE_LOG) and shown(L_NONE_SCREEN)
                ck["no controller left by the path"] = not left_log and not left_scr
            else:
                ck["not read, no path: section 4.12's line, in the log and on the screen"] = \
                    e9.count(L_ALL) == 1 and shown(L_ALL) and L_PATH not in e9 and \
                    L_NONE_LOG not in e9 and L_NONE_SCREEN not in e9
                seg = re.search(r"RDCUDOS: at segment ([0-9a-fA-F]{4})h, resident", e9)
                ck["the hint to load low: only where the driver is loaded high"] = seg is not None and \
                    (L_HINT in e9) == shown(L_HINT) == (int(seg.group(1), 16) >= 0xA000)
            ck["the driver not installed, said on the screen"] = notinst and shown("RDCUDOS: not installed")
            ck["no controller started"] = not started
            ck["the BIOS's disk 80h not taken over"] = not taken80
        # the boot disk, through the BIOS or through the driver
        g.cmd(P, "DIR C:\\RDCU", ["RDCUDOS", "RDCUCORE"], "DIR of the boot disk")
        g.cmd(P, "COPY C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["copied|=>>"], "a file copied on the boot disk", 120)
        g.cmd(P, "FC /B C:\\RDCU\\RDCUCORE.BIN C:\\RDCU\\COPY.BIN", ["no differences"], "the copy compared", 240)
        g.cmd(P, "COPY C:\\RDCU\\F64K.BIN C:\\RDCU\\W64K.BIN", ["copied|=>>"], "64 KB written to the boot disk", 120)
        installed = not notinst
        if installed and os.path.exists(tool):
            g.cmd(P, "C:\\RDCU\\RDCUTRDO /H", ["USB controllers on PCI"], "the DOS tool's /H")
            rows = [r.strip() for r in txt_of(g, "the DOS tool's /H")]
            hrows = [r for r in rows if re.match(r"(UHCI|OHCI|EHCI|xHCI) ", r)]
            ob["the DOS tool's /H"] = hrows
            bios = sorted(m.group(1).lower() for m in (re.search(r" at ([0-9A-F:.]+),.*left to the BIOS$", r) for r in hrows) if m)
            served = sorted(m.group(1).lower() for m in (re.search(r" at ([0-9A-F:.]+),.*served$", r) for r in hrows) if m)
            if unread and a.boot_path == "own":
                ck["the DOS tool: the group left to the BIOS, the xHCI served"] = \
                    bios == sorted(group) and served == [BOOT_XHCI]
            else:
                ck["the DOS tool: every controller served"] = not bios and served == sorted(group + [BOOT_XHCI])
        # a stick plugged into the xHCI: served by the driver where it is installed
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
        g.q.cmd("device_add", driver="usb-storage", id="st1", drive="sd1", bus="xh.0", port="1")
        t0 = time.time()
        while time.time() - t0 < (40 if installed else 12) and not letters_since(g, n0):
            time.sleep(0.3)
        time.sleep(2.5)
        got = letters_since(g, n0)
        ob["the xHCI's stick: letters given"] = got
        if installed:
            ck["the stick plugged into the xHCI gets a letter"] = len(got) == 1
            if got:
                g.cmd(P, "TYPE %s:\\SECOND.TXT" % got[0], ["plugged into the xHCI"], "the xHCI's stick: its file typed")
                g.cmd(P, "COPY C:\\RDCU\\F64K.BIN %s:\\X64K.BIN" % got[0], ["copied|=>>"],
                      "64 KB copied from the boot disk to the xHCI's stick", 120)
                g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\X64K.BIN" % got[0], ["no differences"],
                      "the boot disk and xHCI stick copies compared", 240)
        else:
            ck["not installed: the stick plugged into the xHCI gets no letter"] = not got
        if not (unread and a.boot_path == "own" and not a.boot_overflow):
            return
        # the warm restart: the BIOS must find its boot disk again, and the driver leave it again
        g.q.cmd("device_del", id="st1")
        time.sleep(3)
        n = g.log().count(H.BANNER4)
        g.press(P, "ctrl", "alt", "delete")
        time.sleep(3)
        txt, ok = g.wait_screen(re.escape(H.MARK), 600, "boot2")
        ck["after Ctrl+Alt+Del: started from the USB disk again, the prompt"] = ok and g.log().count(H.BANNER4) > n
        if ok:
            time.sleep(2)
            e9 = g.log()
            tail = e9[e9.rfind(H.BANNER4):]
            ck["after the restart: the group left again, the xHCI started"] = \
                len(re.findall(r"left alone: the disk DOS started from \(EDD 3\.0\)", tail)) == len(group) and \
                re.search(r"RDCUDOS: xHCI at %s \(" % re.escape(BOOT_XHCI), tail) is not None and \
                "not installed" not in tail
            g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN C:\\RDCU\\W64K.BIN", ["no differences"],
                  "after the restart: the written file compared", 120)
    finally:
        e9 = g.log()
        ck["no breach of the waits"] = "served inline" not in e9
        ck["the work stack's bottom intact"] = "overflow" not in e9
        g.r["blk_lines"] = [ln.strip() for ln in e9.split("\n") if "dos: blk:" in ln or "RDCUDOS:" in ln or "BIOS disk" in ln]
        g.ending()


def sc_bootpath_after(g):
    try:
        got = H.get_file(g.disk, "/RDCU/W64K.BIN")
        cp = H.get_file(g.disk, "/RDCU/COPY.BIN")
    except Exception as e:
        g.r["disk_error"] = str(e)
        got = cp = None
    g.ck["host: the 64 KB file written to the boot disk holds its bytes"] = got == H.gen_data(65536, 12)
    g.ck["host: the copy of RDCUCORE.BIN holds its bytes"] = \
        cp == open(os.path.join(g.a.driver, "RDCUCORE.BIN"), "rb").read()
    stick = os.path.join(g.dir, "stick.img")
    if g.ck.get("the stick plugged into the xHCI gets a letter"):
        try:
            x = H.get_vol(stick, "X64K.BIN")
        except Exception as e:
            g.r["stick_error"] = str(e)
            x = None
        g.ck["host: the 64 KB file written to the xHCI's stick through the driver holds its bytes"] = \
            x == H.gen_data(65536, 12)


def png_shot(g, label):
    """a screendump kept under the step's label; returns its bytes (two dumps of
    the same picture are the same bytes)"""
    g.shots += 1
    path = os.path.join(g.dir, "%02d-%s.png" % (g.shots, re.sub(r"[^A-Za-z0-9]+", "-", label)[:40]))
    g.q.cmd("screendump", filename=path, format="png")
    for _ in range(40):
        if os.path.exists(path) and os.path.getsize(path) > 0:
            break
        time.sleep(0.05)
    time.sleep(0.2)
    with open(path, "rb") as f:
        return f.read()


def run_steps(g, steps):
    """A list of steps on a guest in a graphics mode, where the text memory says
    nothing: each a list, its first item the action.
      ["type", KBD, TEXT]     TEXT typed on a keyboard (KBD: a display's name, "" the PS/2 keyboard)
      ["keys", KBD, "a+b"]    keys pressed together
      ["sleep", SECONDS]
      ["shot", LABEL]         a screendump; pictures[LABEL] its bytes
      ["mouse", NAME, DX, DY] QEMU's pointer NAME chosen and moved 8 times by DX, DY
      ["mouse", NAME, DX, DY, EVENTS]  the same move sent as EVENTS, a list of each event's (DX, DY)
      ["button", NAME, BUTTON]  a click
      ["notch", NAME, BUTTON]   a notch of the wheel (wheel-up, wheel-down)
      ["trace", LABEL]        the count of bytes written as from the keyboard and the auxiliary device so far
      ["hmp", LINE, LABEL]    a line for QEMU's monitor, its answer kept in the file hmp-LABEL.txt (added to)
      ["qmp", COMMAND, ARGS]  a QMP command with its arguments (device_add, device_del)
    Returns the pictures and the trace counts."""
    pics, counts = {}, {}
    for st in steps:
        act = st[0]
        if act == "type":
            g.type(st[1] or None, st[2])
        elif act == "keys":
            g.press(st[1] or None, *st[2].split("+"), hold=0.15)
        elif act == "sleep":
            time.sleep(st[1])
        elif act == "shot":
            pics[st[1]] = png_shot(g, st[1])
        elif act == "mouse":
            g.choose(st[1])
            g.move(st[2], st[3], *st[4:5])
        elif act == "button":
            g.choose(st[1])
            g.button(st[2], True)
            g.button(st[2], False)
        elif act == "notch":
            g.choose(st[1])
            g.notch(st[2])
        elif act == "trace":
            d2, d3, _ = g.trace()
            counts[st[1]] = (len(d2), len(d3), ups_downs(d2))
        elif act == "hmp":
            with open(os.path.join(g.dir, "hmp-%s.txt" % re.sub(r"[^A-Za-z0-9]+", "-", st[2])), "a", newline="\r\n") as f:
                f.write("> %s\n%s\n" % (st[1], g.hmp(st[1]).replace("\r", "")))
        elif act == "qmp":
            g.q.cmd(st[1], **st[2])
        else:
            raise SystemExit("readrun.py: no step %r" % act)
    return pics, counts


WIN_NOTE = b"RDCU STICK FILE: READ IN WINDOWS FROM A USB STICK\r\n"


def sc_win(g):
    """Windows 1.04 or 2.03 (the base disk: MS-DOS 6.22 with Windows in
    C:\\WINDOWS, no file of Windows changed) started above RDCUDOS.SYS: every key
    from the USB keyboard, a stick the BIOS numbered (D:) and one plugged in
    after loading, the mouse. The pictures are kept for reading by eye; what can
    be compared is compared: pictures that must differ, the keyboard
    controller's trace, the files on the sticks after QEMU has closed them."""
    a, ck, ob = g.a, g.ck, g.ob
    w1 = a.win == "1"
    cfg = ["DEVICE=C:\\DOS\\HIMEM.SYS", "DOS=HIGH", "FILES=40", "BUFFERS=20", "LASTDRIVE=Z",
           "SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", "DEVICE=C:\\DOS\\SETVER.EXE"]
    if a.dos_low:
        cfg.remove("DOS=HIGH")
    if not a.no_driver:
        cfg.append("DEVICE=C:\\RDCU\\RDCUDOS.SYS" + (" " + a.switches if a.switches else ""))
    mbat = "C:\\RDCU\\MREAD R > C:\\RDCU\\WM1.TXT\r\nC:\\RDCU\\KBT P 8 > NUL\r\nC:\\RDCU\\MREAD > C:\\RDCU\\WM2.TXT\r\n"
    g.prepare(extra={"/CONFIG.SYS": ("\r\n".join(cfg) + "\r\n").encode("ascii"),
                     "/RDCU/WM.BAT": mbat.encode("ascii")})
    g.r["config"] = cfg
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    H.make_vol(s1, 32, False, {"STICK1.TXT": WIN_NOTE, "S64K.BIN": H.gen_data(65536, 12)}, "RDCUONE")
    H.make_vol(s2, 32, False, {"STICK2.TXT": WIN_NOTE.replace(b"A USB STICK", b"THE SECOND STICK")}, "RDCUTWO")
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        kp, mp, sp1, sp2 = "2", "3", "1", "5"
    else:
        ctl, ports = layout(a.hc, 4)
        kp, mp, sp1, sp2 = ports
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % kp,
                                              "usb-mouse,id=ptr,bus=hc0.0,port=%s" % mp,
                                              "usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s,bootindex=9" % sp1]
    if a.late_mouse:                    # the USB mouse plugged in after the prompt (roadmap question 70)
        devs = [d for d in devs if not d.startswith("usb-mouse")]
    if a.sticks_only:                   # no USB keyboard and no USB mouse: the keys on the PS/2 keyboard
        devs = [d for d in devs if not d.startswith("usb-mouse") and not d.startswith("usb-kbd")]
    if a.bare:                          # the measure: no USB controller and no USB device in the machine
        devs = []
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                         "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    U = None if (a.no_driver or a.sticks_only) else "vga1"
    if a.no_driver:
        txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
        ck["prompt after boot, without the driver"] = ok
    elif not g.boot():
        return
    if a.late_mouse and not a.no_driver and not a.sticks_only:
        ck["the USB mouse plugged in after the prompt: attached"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=mp)
    e9 = g.log()
    if not a.no_driver:
        if not a.sticks_only:
            ck["the HID core attached the keyboard and the mouse"] = \
                re.search(H.HIDDEV + "keyboard", e9) is not None and re.search(H.HIDDEV + "mouse", e9) is not None
        ck["the BIOS's disk 81h (the first stick) served"] = re.search(r"BIOS disk 81h is slot \d+", e9) is not None
        n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", e9))
        g.q.cmd("device_add", driver="usb-storage", id="st2", drive="sd2", bus="hc0.0", port=sp2)
        g.wait_log(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", n0 + 1, 40)
        let = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", g.log())
        ob["the letter of the stick plugged in after loading"] = let[-1:] if len(let) > n0 else []
        ck["the stick plugged in after loading got a letter"] = len(let) > n0
        g.cmd(U, "DIR D:", ["STICK1"], "DOS before Windows: DIR of the first stick", usb=None if a.sticks_only else True)
        if a.mread_first:
            # a reset of the driver's INT 33h provider before Windows: from then on the driver
            # fills the provider's mailbox and writes no packet for a mouse driver that reads
            # the auxiliary port, Windows' own included
            g.mread(U, "DOS before Windows: INT 33h", "R", usb=None if a.sticks_only else True)
    L2 = (ob.get("the letter of the stick plugged in after loading") or ["E"])[0]
    P = "QEMU PS/2 Mouse"
    M = "QEMU HID Mouse" if not (a.no_driver or a.sticks_only) else P
    Uk = U or ""
    g.type(U, "CD \\WINDOWS\n")
    time.sleep(1)
    if not a.hand_start:                # else the steps type it, after what they do first
        g.type(U, "WIN\n")
    # The keys, as stepping by hand found them. Windows 1.04: a menu's item is chosen by
    # its letter and then Enter (File, R, Enter: the Run box), and the Run box wants the
    # program's extension. Windows 2.03: File's first item, Run, is chosen by Enter.
    run_box = [["keys", Uk, "alt+f"], ["sleep", 2]]
    if w1:
        run_box += [["keys", Uk, "r"], ["sleep", 1]]
    run_box += [["keys", Uk, "ret"], ["sleep", 3]]
    if w1:
        exit_keys = [["keys", Uk, "alt+s"], ["sleep", 2], ["keys", Uk, "e"], ["sleep", 2], ["keys", Uk, "ret"]]
    else:
        exit_keys = [["keys", Uk, "alt+f"], ["sleep", 2], ["keys", Uk, "x"]]
    steps = [
        ["sleep", 40], ["shot", "windows started"], ["trace", "started"],
        # the mice: the USB mouse, then the PS/2 mouse as the measure
        ["mouse", M, 15, 8], ["shot", "after the USB mouse moved"],
        ["mouse", P, 15, 8], ["shot", "after the PS2 mouse moved"],
        ["trace", "after the mice"],
        # the keyboard in the MS-DOS Executive: its File menu
        ["keys", Uk, "alt+f"], ["sleep", 2], ["shot", "the File menu opened by Alt+F"],
        ["keys", Uk, "esc"], ["sleep", 1], ["keys", Uk, "esc"], ["sleep", 1],
        # the wheel as cursor keys: the selection in the file list
        ["shot", "before the wheel"], ["trace", "before the wheel"],
        ["notch", M, "wheel-down"], ["sleep", 2], ["shot", "after a notch down"], ["trace", "after a notch down"],
        # the sticks in the MS-DOS Executive: Ctrl and the drive's letter
        ["keys", Uk, "ctrl+d"], ["sleep", 4], ["shot", "drive D the first stick"],
        ["keys", Uk, "ctrl+" + L2.lower()], ["sleep", 4], ["shot", "drive %s the second stick" % L2],
        ["keys", Uk, "ctrl+c"], ["sleep", 3], ["shot", "drive C again"],
        # Notepad with a file from the stick
    ] + run_box + [
        ["type", Uk, "NOTEPAD.EXE D:\\STICK1.TXT"], ["sleep", 1], ["shot", "the Run box with its line typed"],
        ["keys", Uk, "ret"], ["sleep", 10], ["shot", "Notepad with the stick's file"],
    ]
    if not w1:
        # Windows 2.03: text typed, saved to the stick, Notepad closed; Windows left; then
        # Windows again, and a DOS program started from it that reads INT 33h into a file
        # (on these guests Windows 2.03 does not come back from a DOS program, with the
        # driver or without it, so this is the last step)
        steps += [
            ["type", Uk, "USB KEYS IN WINDOWS 123 "], ["sleep", 2], ["shot", "typed in Notepad"],
            ["keys", Uk, "alt+f"], ["sleep", 2], ["keys", Uk, "a"], ["sleep", 3],
            ["type", Uk, "D:\\WSAVE.TXT\n"], ["sleep", 6], ["shot", "after Save As to the stick"],
            ["keys", Uk, "alt+f"], ["sleep", 2], ["keys", Uk, "x"], ["sleep", 4], ["shot", "Notepad closed"]]
    steps += exit_keys + [["sleep", 3], ["shot", "the box that asks before ending"], ["keys", Uk, "ret"], ["sleep", 8],
                          ["shot", "after leaving Windows"], ["trace", "end"]]
    again = [
        ["type", Uk, "WIN\n"], ["sleep", 40], ["shot", "windows started again"],
        ["mouse", M, 15, 8]] + run_box + [
        ["type", Uk, "C:\\RDCU\\MREAD.COM RF\n"], ["sleep", 5], ["shot", "the box about the PIF"],
        ["keys", Uk, "tab"], ["sleep", 1], ["keys", Uk, "ret"], ["sleep", 12], ["shot", "after the DOS program"]]
    if a.steps and os.path.isdir(a.steps):
        # by hand: the files 001.json, 002.json and so on of that folder, each a list of
        # steps, run as they appear; a file holding [["end"]] ends the run
        pics, counts, n = {}, {}, 1
        t0 = time.time()
        while time.time() - t0 < 3600:
            f = os.path.join(a.steps, "%03d.json" % n)
            if not os.path.exists(f):
                time.sleep(0.5)
                continue
            time.sleep(0.3)
            part = json.load(open(f))
            if part == [["end"]]:
                break
            p2, c2 = run_steps(g, part)
            pics.update(p2)
            counts.update(c2)
            with open(os.path.join(a.steps, "%03d.done" % n), "w") as d:
                d.write("done\n")
            n += 1
    else:
        if a.steps:
            steps = json.load(open(a.steps))
        pics, counts = run_steps(g, steps)
    ob["bytes written as from the keyboard and the auxiliary device (D2h, D3h), Up and Down strokes"] = counts
    same = lambda x, y: x in pics and y in pics and pics[x] == pics[y]
    ob["pictures the same"] = {
        "the USB mouse moved: the picture unchanged": same("windows started", "after the USB mouse moved"),
        "the PS/2 mouse moved: the picture unchanged": same("after the USB mouse moved", "after the PS2 mouse moved"),
        "Alt+F: the picture unchanged": same("after the PS2 mouse moved", "the File menu opened by Alt+F"),
        "a notch of the wheel: the picture unchanged": same("before the wheel", "after a notch down"),
        "Ctrl+D: the picture unchanged": same("after a notch down", "drive D the first stick"),
        "text typed in Notepad: the picture unchanged": same("Notepad with the stick's file", "typed in Notepad"),
    }
    # back in DOS?
    txt = g.text()
    back = g.prompt_back(txt)
    ob["after the keys that end the session: a DOS prompt on the text screen"] = back
    if back and not a.no_driver:
        hid = None if a.sticks_only else True
        g.cmd(U, "ECHO BACK.IN.DOS", ["BACK.IN.DOS"], "back in DOS: a line typed", usb=hid)
        g.cmd(U, "DIR D:", ["STICK1"], "back in DOS: DIR of the first stick", usb=hid)
    if back and not w1 and not (a.steps and os.path.isdir(a.steps)):
        p2, c2 = run_steps(g, again)
        pics.update(p2)
        ob["the screen after the DOS program started from Windows is the same as the one before it"] = \
            same("the box about the PIF", "after the DOS program")
    g.ending()


def sc_win_after(g):
    ob = g.ob
    for n in ("M33.TXT",):
        try:
            b = H.get_file(g.disk, "/RDCU/" + n)
        except Exception as e:
            b = None
            g.r["disk_error"] = str(e)
        ob["the DOS program started from Windows: " + n] = b.decode("cp437").strip() if b is not None else None
    try:
        ob["the file saved from Notepad to the first stick"] = \
            (H.get_vol(os.path.join(g.dir, "stick1.img"), "WSAVE.TXT") or b"").decode("cp437") or None
    except Exception as e:
        ob["the first stick after the run"] = "not readable: %s" % e


def sc_above4g(g):
    """An xHCI whose register window lies above 4 GB (roadmap task 1.6):
    BARHI.SYS, loaded before the driver, writes 1 to the upper half of the
    controller's 64-bit register BAR. --hc xhci or nec; --with-uhci adds a
    piix3-usb-uhci with a USB keyboard, which must be served as ever;
    --no-barhi is the measure, the same machine with the BAR left alone."""
    a, ck, ob = g.a, g.ck, g.ob
    model = "nec-usb-xhci" if a.hc == "nec" else "qemu-xhci"
    cfg = H.config_sys(a.system, a.mem, True)
    if not a.no_barhi:
        cfg = cfg.replace("DEVICE=C:\\RDCU\\RDCUDOS.SYS", "DEVICE=C:\\RDCU\\BARHI.SYS\r\nDEVICE=C:\\RDCU\\RDCUDOS.SYS")
    g.prepare(extra={"/" + H.SYSTEMS[a.system]["config"]: cfg.encode("ascii"),
                     "/RDCU/BARHI.SYS": g.nasm("barhi.asm", "BARHI.SYS")})
    g.r["config"] = cfg.split("\r\n")
    devs = ["secondary-vga,id=vga1", "%s,id=xh,p2=6,p3=4" % model]
    if a.with_uhci:
        devs += ["piix3-usb-uhci,id=hc0", "usb-kbd,id=kbd,bus=hc0.0,port=1,display=vga1"]
    g.start(devs)
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
    ck["prompt after boot"] = ok
    if not ok:
        return
    time.sleep(2)
    e9 = g.log()
    ck["the driver's banner"] = H.BANNER4 in e9
    ob["the lines on the screen about the controllers"] = [r for r in txt if re.search(r"BARHI|HCI|controller", r)]
    ob["the log's lines about 4 GB"] = [ln.strip() for ln in e9.split("\n") if "4 GB" in ln]
    served = re.search(r"RDCUDOS: xHCI at [0-9a-f:.]+ \(", e9) is not None
    if a.no_barhi:
        ck["the measure: with its BAR left alone the xHCI is served"] = served
        ck["the measure: no line about 4 GB"] = "4 GB" not in e9
    else:
        ck["BARHI moved the xHCI's registers (its line on the screen)"] = any("BARHI: xHCI at 00:" in r for r in txt)
        ck["the log says the controller is not served, with its registers' address"] = \
            re.search(r"dos: xHCI [0-9a-f:.]+: its registers are at 00000001[0-9a-f]{8}, above 4 GB: not served", e9) is not None
        ck["the screen says so at loading"] = any(re.search(r"RDCUDOS: xHCI at [0-9a-f:.]+: registers above 4 GB", r) for r in txt)
        ck["the core skipped it (its own line)"] = "register BAR above 4 GB, controller skipped" in e9
        ck["the xHCI is not started"] = not served
        ck["no exception"] = "EXCEPTION" not in e9
    if a.with_uhci:
        ck["the UHCI beside it is served"] = re.search(r"RDCUDOS: UHCI at [0-9a-f:.]+ \(", e9) is not None
        g.cmd("vga1", "ECHO USB.KBD.ON.UHCI", ["USB.KBD.ON.UHCI"], "a line typed on the USB keyboard of the UHCI", usb=True)
    elif not a.no_barhi:
        ck["with no other controller: the driver says none was started"] = "no USB controller started" in e9
    g.cmd(None, "DIR C:\\RDCU\\RDCUDOS.SYS", ["RDCUDOS"], "DOS goes on: DIR typed on the PS/2 keyboard")
    g.cmd(None, "MEM", ["memory"], "MEM")
    g.ending()


def speed_model(pct, reports):
    """WINUSB's mouse_speed over a list of (dx, dy) reports: the totals; C's
    division, toward zero, the remainders kept"""
    rx = ry = tx = ty = 0
    for dx, dy in reports:
        if pct and pct != 100:
            x, y = dx * pct + rx, dy * pct + ry
            dx, dy = int(x / 100), int(y / 100)
            rx, ry = x - dx * 100, y - dy * 100
        tx += dx
        ty += dy
    return tx, ty


def sc_speed(g):
    """The pointer speed (roadmap task 2.6): --switches "/SPEED:n" (or none),
    --expect-pct the percentage the image must then say and apply. A usb-mouse
    moved 8 times by 5, 3 and back; with the driver's INT 33h provider the
    motion counters must be exactly what WINUSB's rule makes of it; with
    --ctmouse the counters are that driver's and are only kept."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    g.prepare()
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    if not a.ctmouse:
        devs.append("usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1])
    g.start(devs)
    U = "vga1"
    if not g.boot():
        return
    if a.ctmouse:
        ck["the USB mouse plugged in: attached by the HID core"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
        if a.reset_first:
            # a program resets the driver's own provider before the DOS mouse driver is
            # loaded (design record 0003, section 6.4): the mailbox's flag stays set
            r0 = g.mread(U, "the provider reset before the DOS mouse driver", "R", usb=True)
            ck["the provider reset first: a mouse installed (AX FFFF)"] = r0.get("reset_ax") == 0xFFFF
        g.cmd(U, "C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded", usb=True)
    pct = a.expect_pct
    said = re.findall(r"dos: hid: /SPEED: pointer speed (\d+) percent", g.log())
    ob["the image's line"] = said
    if pct == 100 and not a.switches:
        ck["no switch: no line about the speed"] = not said
    else:
        ck["the image says the speed, %d percent" % pct] = said[:1] == [str(pct)]
    g.choose("QEMU HID Mouse")
    g.mread(U, "the reset", "R", usb=True)
    g.move(5, 3)
    r1 = g.mread(U, "after motion right and down", usb=True)
    g.move(-5, -3)
    r2 = g.mread(U, "after motion left and up", usb=True)
    fwd = speed_model(pct, [(5, 3)] * 8)
    both = speed_model(pct, [(5, 3)] * 8 + [(-5, -3)] * 8)
    back = (both[0] - fwd[0], both[1] - fwd[1])
    ob["the motion counters after 8 reports of 5, 3 and after 8 of -5, -3"] = \
        [[r1.get("mx"), r1.get("my")], [r2.get("mx"), r2.get("my")]]
    ob["what WINUSB's rule makes of them at %d percent" % pct] = [list(fwd), list(back)]
    if not a.ctmouse:
        ck["the provider's counters are the motion at %d percent, right and down (%d, %d)" % (pct, fwd[0], fwd[1])] = \
            (r1.get("mx"), r1.get("my")) == fwd
        ck["and back, left and up (%d, %d)" % back] = (r2.get("mx"), r2.get("my")) == back
    else:
        ck["a DOS mouse driver: motion right and down, then left and up"] = \
            r1.get("mx", 0) > 0 and r1.get("my", 0) > 0 and r2.get("mx", 0) < 0 and r2.get("my", 0) < 0
    g.button("left", True)
    r3 = g.mread(U, "the left button held", usb=True)
    g.button("left", False)
    ck["the left button held: bit 0"] = r3.get("b") == 1
    d2a = len(g.trace()[0])
    g.notch("wheel-up")
    time.sleep(2)
    g.press(U, "ctrl", "c")
    time.sleep(1.5)
    ck["a notch of the wheel is three Up strokes at any speed"] = ups_downs(g.trace()[0][d2a:]) == (3, 0)
    g.ending()


def typed_blind(g, dev, text, label):
    """a line typed on a keyboard that is expected to give DOS nothing: CLS on the
    PS/2 keyboard first. Returns whether the text is on the screen."""
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(dev, text + "\n")
    time.sleep(2)
    txt = g.shot(label)
    return any(text.lower() in r.lower() for r in txt)


def sc_nokbc(g):
    """/NOKBC (roadmap task 2.7): the keyboard controller's path left alone. The
    USB keyboard and mouse are attached and their events counted, and nothing is
    written to the keyboard controller for them; the PS/2 keyboard and, with
    --ctmouse, the PS/2 mouse go on."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    pcap = os.path.join(g.dir, "kbd.pcap")
    g.prepare()
    devs = ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1,pcap=%s" % (ports[0], pcap)]
    if not a.late_mouse:
        devs.append("usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1])
    g.start(["secondary-vga,id=vga1"] + ctl + devs)
    U, P = "vga1", None
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
    ck["prompt after boot"] = ok
    if not ok:
        return
    time.sleep(2)
    if a.late_mouse:
        # plugged in after the prompt: SeaBIOS then has no USB mouse of its own, and a PS/2
        # mouse reaches a DOS mouse driver (roadmap question 70)
        g.plug(H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
    e9 = g.log()
    ck["the driver's banner"] = H.BANNER4 in e9
    ck["the image says the switch"] = "dos: hid: /NOKBC" in e9
    ob["the image's line"] = [ln.strip() for ln in e9.split("\n") if "/NOKBC" in ln]
    ck["the HID core attached the keyboard and the mouse"] = \
        re.search(H.HIDDEV + "keyboard", e9) is not None and re.search(H.HIDDEV + "mouse", e9) is not None
    d2a, d3a, _ = g.trace()
    seen = typed_blind(g, U, "ECHO USB.NOKBC", "a line typed on the USB keyboard")
    ck["a line typed on the USB keyboard does not reach DOS"] = not seen
    H.keyboard_check_not_run(g.r, "the image counted the USB key events with /NOKBC")
    g.press(P, "ctrl", "c")
    time.sleep(1)
    g.cmd(P, "ECHO PS2.NOKBC", ["PS2.NOKBC"], "the PS/2 keyboard types", usb=False)
    r0 = g.mread(P, "the reset", "R")
    ob["INT 33h reset (AX, BX)"] = [r0.get("reset_ax"), r0.get("reset_bx")]
    g.choose("QEMU HID Mouse")
    g.move(5, 3)
    g.button("left", True)
    r1 = g.mread(P, "after the USB mouse moved its left button held")
    g.button("left", False)
    g.notch("wheel-up")
    time.sleep(2)
    ck["the USB mouse moves nothing and its button is not seen"] = \
        "x" in r0 and (r1.get("x"), r1.get("y"), r1.get("b")) == (r0["x"], r0["y"], 0)
    # the lock keys: the BIOS's state still goes to the USB keyboard's lights
    g.press(P, "caps_lock")
    time.sleep(2.5)
    g.press(P, "caps_lock")
    time.sleep(2.5)
    g.r["lock_notices"] = g.log().count(H.LOCK_NOTICE)
    d2b, d3b, _ = g.trace()
    ob["bytes written as from the keyboard and the auxiliary device since the prompt"] = \
        [len(d2b) - len(d2a), len(d3b) - len(d3a)]
    ck["nothing written to the keyboard controller for the USB devices (no D2h, no D3h byte)"] = \
        len(d2b) == len(d2a) and len(d3b) == len(d3a)
    if a.ctmouse:
        g.cmd(P, "C:\\RDCU\\CTMOUSE", ["CuteMouse|installed"], "the DOS mouse driver loaded")
        g.choose("QEMU PS/2 Mouse")
        r2 = g.mread(P, "the DOS mouse driver's reset", "R")
        g.move(5, 3)
        r3 = g.mread(P, "after the PS2 mouse moved")
        ck["the PS/2 mouse with a DOS mouse driver: motion right and down"] = \
            "x" in r2 and "x" in r3 and r3["x"] > r2["x"] and r3["y"] > r2["y"]
    fig = re.findall(r"pointer events (\d+)", g.log())
    g.wait_log("pointer events", len(fig) + 1, 40)
    fig = re.findall(r"pointer events (\d+)", g.log())
    ob["pointer events counted by the image"] = fig[-1] if fig else None
    g.ending()


def sc_nokbc_after(g):
    reps = H.led_reports(os.path.join(g.dir, "kbd.pcap")) or []
    g.r["led_reports"] = reps
    g.ob["the USB keyboard's lights with /NOKBC, Caps Lock pressed twice on the PS/2 keyboard (its output reports)"] = reps


def sc_nohid(g):
    """/NOHID (roadmap task 2.7): USB keyboards and mice are not driven. The HID
    class is not registered, so they stay without a driver; storage goes on (a
    stick plugged in after loading gets its letter)."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 3)
    g.prepare()
    stick = os.path.join(g.dir, "stick.img")
    H.make_vol(stick, 32, False, {"NOHID.TXT": b"RDCU stick: storage with /NOHID\r\n"}, "RDCUNOHID")
    g.start(["secondary-vga,id=vga1"] + ctl +
            ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0], "usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1]],
            extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    U, P = "vga1", None
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
    ck["prompt after boot"] = ok
    if not ok:
        return
    time.sleep(2)
    e9 = g.log()
    ck["the driver's banner"] = H.BANNER4 in e9
    ck["the image says the switch"] = "dos: hid: /NOHID" in e9
    ob["the image's lines"] = [ln.strip() for ln in e9.split("\n") if "/NOHID" in ln]
    ob["the devices' lines on the screen"] = [r for r in txt if "USB device" in r]
    ck["no keyboard and no mouse attached by the HID core"] = re.search(H.HIDDEV + "(keyboard|mouse)", e9) is None
    seen = typed_blind(g, U, "ECHO USB.NOHID", "a line typed on the USB keyboard")
    ck["a line typed on the USB keyboard does not reach DOS"] = not seen
    H.keyboard_check_not_run(g.r, "no USB key event counted with /NOHID")
    g.press(P, "ctrl", "c")
    time.sleep(1)
    g.cmd(P, "ECHO PS2.NOHID", ["PS2.NOHID"], "the PS/2 keyboard types", usb=False)
    r0 = g.mread(P, "the reset", "R")
    ob["INT 33h reset (AX, BX)"] = [r0.get("reset_ax"), r0.get("reset_bx"), "none" if r0.get("none") else "answered"]
    g.choose("QEMU HID Mouse")
    g.move(5, 3)
    r1 = g.mread(P, "after the USB mouse moved")
    ck["the USB mouse moves nothing"] = r0.get("none") or ("x" in r0 and (r1.get("x"), r1.get("y")) == (r0["x"], r0["y"]))
    # storage is not the switch's: a stick plugged in now gets a letter
    n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
    g.q.cmd("device_add", driver="usb-storage", id="st1", drive="sd1", bus="hc0.0", port=ports[2])
    g.wait_log(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", n0 + 1, 40)
    let = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", g.log())
    ck["a stick plugged in gets its letter"] = len(let) > n0
    if len(let) > n0:
        time.sleep(1)
        g.cmd(P, "DIR %s:" % let[-1], ["NOHID    TXT"], "DIR of the stick")
    g.ending()


def sc_nomsc(g):
    """/NOMSC (roadmap task 3.7): storage left alone. The storage class is not
    registered: no stick gets a letter and no BIOS disk is taken over; the USB
    keyboard goes on. Kept for reading: what DOS then has of a stick the BIOS
    numbered at boot, whose controller the driver has taken."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    H.make_vol(s1, 32, False, {"ATBOOT.TXT": b"RDCU stick: present at boot\r\n"}, "RDCUBOOT")
    H.make_vol(s2, 32, False, {"LATER.TXT": b"RDCU stick: plugged in later\r\n"}, "RDCULATER")
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        kp, sp1, sp2 = "2", "1", "5"
    else:
        ctl, ports = layout(a.hc, 3)
        kp, sp1, sp2 = ports
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % kp]
    if not a.no_boot_stick:
        devs.append("usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s,bootindex=9" % sp1)
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                         "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    U, P = "vga1", None
    if not g.boot():
        return
    e9 = g.log()
    ck["the image says the switch"] = "dos: storage: /NOMSC" in e9
    ob["the image's lines"] = [ln.strip() for ln in e9.split("\n") if "/NOMSC" in ln]
    ob["the driver's lines on the screen about drives and disks"] = [r for r in txt_of(g, "boot") if re.search(r"drive|disk|BIOS", r)]
    ck["the storage core is not registered"] = "dos: blk: the storage core:" not in e9
    ck["no BIOS disk is taken over"] = re.search(r"BIOS disk 8[0-9a-f]h is slot", e9) is None
    ck["the HID core attached the keyboard"] = re.search(H.HIDDEV + "keyboard", e9) is not None
    g.cmd(U, "ECHO USB.KBD.NOMSC", ["USB.KBD.NOMSC"], "a line typed on the USB keyboard", usb=True)
    g.q.cmd("device_add", driver="usb-storage", id="st2", drive="sd2", bus="hc0.0", port=sp2)
    time.sleep(12)
    e9 = g.log()
    ck["a stick plugged in gets no letter"] = re.search(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", e9) is None
    ob["the plugged stick's lines"] = [ln.strip() for ln in e9.split("\n") if re.search(r"class 08|mass|storage", ln)][-4:]
    # the letters DOS has: the stick the BIOS numbered (D: where there is one), and what the driver's units answer
    for L in ("D", "E"):
        g.type(U, "CLS\n")
        time.sleep(1)
        before = g.text()
        command = "DIR %s:" % L
        g.type(U, command + "\n")
        t0 = time.time()
        crit = 0
        while time.time() - t0 < 300:      # a BIOS disk whose controller is gone answers slowly
            txt = g.text()
            rows = [r for r in txt if r.strip()]
            if rows and re.search(CRIT_OPEN, rows[-1], re.I):
                crit += 1
                g.shot("DIR %s critical %d" % (L, crit))
                g.type(U, "F")
                time.sleep(2)
                if crit > 12:
                    break
                continue
            if H.command_matches(txt, before, command.lower()):
                break
            time.sleep(0.4)
        txt = g.shot("DIR %s" % L)
        ob["DIR %s:" % L] = {"critical errors answered F": crit, "the screen": [r for r in txt if r.strip()][:8]}
    g.cmd(U, "MEM", ["memory"], "MEM", usb=True)
    g.ending()


def sc_hctype(g):
    """The switches that leave a controller type to the BIOS, WINUSB's /NOUHCI,
    /NOOHCI, /NOEHCI and /NOXHCI (roadmap task 1.5; design record 0002,
    section 4.27), given by --switches (none: the measure). One controller of
    each type: a USB keyboard on the UHCI, a USB mouse on the OHCI, a stick on
    the EHCI present at boot (the BIOS's 81h) and a stick plugged into the
    xHCI after loading. For each type: the setting's value, a type left said
    in the log and on the screen and never found, started or read by the
    driver, a type not left started; then each device served by the driver
    where its type is not left and not where it is: the keyboard's attachment
    in the image's log, the mouse attached, the BIOS disk taken over, the
    plugged stick given a letter. Kept for reading: what the BIOS still does
    with a device on a controller left to it (the keyboard's line, DIR D:)."""
    a, ck, ob = g.a, g.ck, g.ob
    sw = a.switches.upper().split()
    types = [("UHCI", "/NOUHCI", 1), ("OHCI", "/NOOHCI", 2), ("EHCI", "/NOEHCI", 4), ("xHCI", "/NOXHCI", 8)]
    left = {t: (s in sw) for t, s, _ in types}
    mask = sum(bit for t, _, bit in types if left[t])
    g.prepare()
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    H.make_vol(s1, 32, False, {"ATBOOT.TXT": b"RDCU stick: present at boot, on the EHCI\r\n"}, "RDCUBOOT")
    H.make_vol(s2, 32, False, {"LATER.TXT": b"RDCU stick: plugged into the xHCI\r\n"}, "RDCULATER")
    devs = ["secondary-vga,id=vga1",
            "piix3-usb-uhci,id=uh", "usb-kbd,id=kbd,bus=uh.0,port=1,display=vga1",
            "pci-ohci,id=oh", "usb-mouse,id=ms,bus=oh.0,port=1",
            "usb-ehci,id=eh", "usb-storage,id=st1,drive=sd1,bus=eh.0,port=1,bootindex=9",
            "qemu-xhci,id=xh,p2=4,p3=4"]
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                         "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    U, P = "vga1", None
    if not g.boot():
        return
    e9 = g.log()
    m = re.search(r"dos: setting RdcUsbDisableControllers = (\d+)", e9)
    ob["the setting's line"] = m.group(0) if m else None
    ck["RdcUsbDisableControllers = %d" % mask] = m is not None and int(m.group(1)) == mask
    ob["the lines about types left"] = [ln.strip() for ln in e9.split("\n")
                                        if "left alone: /NO" in ln or "left to the BIOS (/NO" in ln]
    ob["the controllers on the screen"] = [r.rstrip() for r in txt_of(g, "boot") if re.search(r"RDCUDOS: .HCI", r)]
    # what the screen showed at the first prompt, not the log: say() writes its
    # "dos: screen:" line to the log under /Q too, and the shell copies the text to
    # port E9h whether or not it prints it
    quiet = "/Q" in sw
    screen = "\n".join(txt_of(g, "boot"))
    for t, s, _ in types:
        said = len(re.findall(r"dos: %s [0-9a-f]{2}:[0-9a-f]{2}\.\d \([0-9a-f]{4}:[0-9a-f]{4}\): left alone: %s " % (t, s), e9))
        shown = len(re.findall(r"RDCUDOS: %s at [0-9a-f:.]+: left to the BIOS \(%s\)" % (t, s), screen))
        ob["%s: the log's lines left alone, the screen's lines left to the BIOS" % t] = [said, shown]
        found = re.search(r"found %s at " % t, e9)
        started = re.search(r"RDCUDOS: %s at [0-9a-f:.]+ \(" % t, e9)
        read = re.search(r"dos: %s [0-9a-f]{2}:[0-9a-f]{2}\.\d (as found|after the start)" % t, e9)
        irq = re.search(r"dos: irq: %s " % t, e9)
        if left[t]:
            ck["%s left: said once in the log with %s" % (t, s)] = said == 1
            if quiet:
                ck["%s left: with /Q, not on the screen" % t] = shown == 0
            else:
                ck["%s left: shown once on the screen" % t] = shown == 1
            ck["%s left: not found by the core, not started" % t] = found is None and started is None
            ck["%s left: its registers not read by the host, not in the interrupt table" % t] = read is None and irq is None
        else:
            ck["%s not left: nothing said in the log or on the screen" % t] = said == 0 and shown == 0
            ck["%s not left: found and started" % t] = found is not None and started is not None
    # the keyboard on the UHCI
    g.cmd(U, "ECHO USB.KBD.UHCI", ["USB.KBD.UHCI"], "a line typed on the UHCI's keyboard",
          usb=None if left["UHCI"] else True, usb_source=not left["UHCI"])
    if left["UHCI"]:
        H.keyboard_check_not_run(g.r, "UHCI left: no key event from its keyboard in the image's log")
        ck["UHCI left: the HID core attached no keyboard"] = re.search(H.HIDDEV + "keyboard", g.log()) is None
        ob["UHCI left: the line typed reached DOS (through the BIOS)"] = \
            ck.pop("a line typed on the UHCI's keyboard: on the screen")
    # the mouse on the OHCI
    mouse = re.search(H.HIDDEV + "mouse", g.log()) is not None
    if left["OHCI"]:
        ck["OHCI left: the HID core attached no mouse"] = not mouse
    else:
        ck["OHCI served: the HID core attached the mouse"] = mouse
    # the stick on the EHCI, the BIOS's 81h
    e9 = g.log()
    taken = re.search(r"BIOS disk 81h is slot", e9) is not None
    ob["the BIOS disk lines"] = [ln.strip() for ln in e9.split("\n") if "BIOS disk 8" in ln][:6]
    if left["EHCI"]:
        ck["EHCI left: the BIOS disk 81h not taken over"] = not taken
    else:
        ck["EHCI served: the BIOS disk 81h taken over"] = taken
    kind, rows = dir_kind(g, P, "D", "DIR D")
    ob["DIR D: (the EHCI's stick, the BIOS's 81h)"] = {"kind": kind, "rows": rows}
    ck["DIR D: lists the EHCI's stick (by the BIOS or by the driver)"] = kind == "listed" and \
        any("ATBOOT" in r for r in g.r["screens"]["DIR D"])
    # the stick plugged into the xHCI
    n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
    g.q.cmd("device_add", driver="usb-storage", id="st2", drive="sd2", bus="xh.0", port="1")
    t0 = time.time()
    while time.time() - t0 < (15 if left["xHCI"] else 40) and not letters_since(g, n0):
        time.sleep(0.3)
    time.sleep(2.5)
    got = letters_since(g, n0)
    ob["the xHCI's stick: letters given"] = got
    if left["xHCI"]:
        ck["xHCI left: the stick plugged into it gets no letter"] = not got
    else:
        ck["xHCI served: the stick plugged into it gets a letter"] = len(got) == 1
        if got:
            kind, rows = dir_kind(g, P, got[0], "DIR of the xHCI's stick")
            ck["xHCI served: DIR of its letter lists the stick"] = kind == "listed" and \
                any("LATER" in r for r in g.r["screens"]["DIR of the xHCI's stick"])
    g.cmd(P, "MEM", ["memory"], "MEM")
    g.ending()


def txt_of(g, label):
    return g.r["screens"].get(label) or []


def fat16_part(sectors, hidden, label, files):
    """the bytes of a FAT16 volume of that many sectors holding files (name: bytes)"""
    import tempfile
    from pyfatfs.PyFat import PyFat
    from pyfatfs.PyFatFS import PyFatFS
    import struct
    fd, tmp = tempfile.mkstemp(suffix=".img")
    os.close(fd)
    with open(tmp, "wb") as f:
        f.truncate(sectors * 512)
    pf = PyFat()
    pf.mkfs(tmp, PyFat.FAT_TYPE_FAT16, size=sectors * 512, label=label)
    pf.close()
    fs = PyFatFS(tmp)
    try:
        for n, data in files.items():
            with fs.openbin("/" + n, "w") as f:
                f.write(data)
    finally:
        fs.close()
    with open(tmp, "rb") as f:
        part = bytearray(f.read())
    os.remove(tmp)
    struct.pack_into("<HHI", part, 0x18, 63, 255, hidden)
    return bytes(part)


def make_ext_stick(path, mb):
    """A stick with a primary FAT16 partition and an extended partition holding
    two logical FAT16 drives, each a third of the stick, each with a file named
    after it (PRIMARY.TXT, LOGICAL1.TXT, LOGICAL2.TXT). The partition table's
    entries are by LBA; the CHS fields say only "beyond CHS" (1023, 254, 63)."""
    import struct
    total = mb * 1024 * 1024 // 512
    track = 63
    third = (total - track) // 3 // track * track
    big = bytes([254, 0xFF, 0xFF])

    def entry(ptype, start, size):
        return struct.pack("<B3sB3sII", 0, big, ptype, big, start, size)

    def ft(sectors):                    # FAT16 below 32 MB, or FAT16 of 32 MB and more
        return 0x04 if sectors < 65536 else 0x06

    def sector(entries):
        s = bytearray(512)
        for i, e in enumerate(entries):
            s[446 + 16 * i:446 + 16 * i + 16] = e
        s[510], s[511] = 0x55, 0xAA
        return bytes(s)

    p1, ext = track, track + third
    ext_size = total - ext
    l1_ebr, l2_ebr = ext, ext + third
    l1_size = third - track
    l2_size = total - l2_ebr - track
    img = bytearray(total * 512)

    def put(lba, data):
        img[lba * 512:lba * 512 + len(data)] = data

    put(0, sector([entry(ft(third - track), p1, third - track), entry(0x05, ext, ext_size)]))
    put(p1, fat16_part(third - track, p1, "RDCUPRIM", {"PRIMARY.TXT": b"RDCU stick: the primary partition\r\n"}))
    # each EBR: its logical drive relative to itself, the next EBR relative to the extended partition
    put(l1_ebr, sector([entry(ft(l1_size), track, l1_size), entry(0x05, l2_ebr - ext, total - l2_ebr)]))
    put(l1_ebr + track, fat16_part(l1_size, track, "RDCULOG1", {"LOGICAL1.TXT": b"RDCU stick: the first logical drive\r\n"}))
    put(l2_ebr, sector([entry(ft(l2_size), track, l2_size)]))
    put(l2_ebr + track, fat16_part(l2_size, track, "RDCULOG2", {"LOGICAL2.TXT": b"RDCU stick: the second logical drive\r\n"}))
    with open(path, "wb") as f:
        f.write(img)
    return {"primary": (p1, third - track), "logical1": (l1_ebr + track, l1_size), "logical2": (l2_ebr + track, l2_size)}


def read_part_file(path, start, name):
    from pyfatfs.PyFatFS import PyFatFS
    fs = PyFatFS(path, offset=start * 512, read_only=True)
    try:
        if not fs.exists("/" + name):
            return None
        with fs.openbin("/" + name, "r") as f:
            return f.read()
    finally:
        fs.close()


def letters_since(g, n0):
    return re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", g.log())[n0:]


def letters_at_start(g):
    """the letters of a disk that was there at the start, partition by partition: the driver's, or
    those DOS gave through the BIOS before it (D: onwards), which the driver leaves as they are"""
    bios, out = iter("DEFGHIJ"), []
    for part, letter in re.findall(r"dos: blk: disk0 part (\d+)(?: -> ([A-Z]):|: already a DOS drive)", g.log()):
        out.append(letter or next(bios))
    return out


def plug_stick(g, dev_id, drive, port, wait=40, serial=None):
    """a usb-storage device plugged in; the letters the driver's log gives for it"""
    n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
    args = dict(driver="usb-storage", id=dev_id, drive=drive, bus="hc0.0", port=port)
    if serial:
        args["serial"] = serial
    g.q.cmd("device_add", **args)
    t0 = time.time()
    while time.time() - t0 < wait:
        if letters_since(g, n0):
            time.sleep(2.5)
            break
        time.sleep(0.3)
    return letters_since(g, n0)


def unplug_stick(g, dev_id, drive, img, readonly=False):
    g0 = g.log().count(": gone, from")
    g.q.cmd("device_del", id=dev_id)
    ok = g.wait_log(": gone, from", g0 + 1, 20)
    time.sleep(2)
    # device_del takes the drive with the device: give it back for the next plug
    try:
        g.hmp("drive_add 0 if=none,id=%s,format=raw,file=%s%s" % (drive, img, ",readonly=on" if readonly else ""))
    except RuntimeError:
        pass
    return ok


def dir_kind(g, dev, letter, label):
    """DIR of a letter typed on a keyboard: what DOS made of it. "listed" (a
    directory), "invalid" (DOS knows no such drive), "critical" (DOS asked
    Abort, Retry, Fail, answered F) or "other"; with the screen's first rows"""
    g.type(dev, "CLS\n")
    time.sleep(1.0)
    before = g.text()
    command = "DIR %s:" % letter
    g.type(dev, command + "\n")
    t0, crit = time.time(), 0
    while time.time() - t0 < 60:
        txt = g.text()
        rows = [r for r in txt if r.strip()]
        if rows and re.search(CRIT_OPEN, rows[-1], re.I):
            crit += 1
            g.type(dev, "F")
            time.sleep(2)
            if crit > 6:
                break
            continue
        if H.command_matches(txt, before, command.lower()):
            break
        time.sleep(0.4)
    txt = g.shot(label)
    # an invalid drive: MS-DOS says so; FreeDOS's shell says "File not found. - 'e:'"
    # and names no volume
    if crit:
        kind = "critical"
    elif H.command_matches(txt, before, command.lower(), pattern=r"volume in drive|directory of"):
        kind = "listed"
    elif H.command_matches(txt, before, command.lower(), pattern=r"invalid drive|file not found", label=label):
        kind = "invalid"
    else:
        kind = "other"
    return kind, [r.rstrip() for r in txt if r.strip()][:5]


MEDIA_DISK = r"dos: blk: slot \d+: a disk"
MEDIA_GONE = r"dos: blk: slot \d+: the disk is gone"


def media_wait(g, pattern, n0, timeout=20):
    """seconds until the log has one more line of pattern than n0, or None"""
    t0 = time.time()
    while time.time() - t0 < timeout:
        if len(re.findall(pattern, g.log())) > n0:
            return round(time.time() - t0, 1)
        time.sleep(0.2)
    return None


def sc_media(g):
    """A card reader's medium taken out, put in and changed while the driver runs
    (design record 0002, section 4.29): see the docstring at the top"""
    a, ck, ob = g.a, g.ck, g.ob
    before = a.expect_before
    g.prepare(extra={"/RDCU/F1K.BIN": H.gen_data(1024, 11), "/RDCU/F64K.BIN": H.gen_data(65536, 12)})
    ca, cb_, cc = (os.path.join(g.dir, n) for n in ("carda.img", "cardb.img", "cardc.img"))
    H.make_vol(ca, 32, False, {"CARDA.TXT": b"RDCU card A\r\n"}, "RDCUCARDA")
    H.make_vol(cb_, 32, False, {"CARDB.TXT": b"RDCU card B\r\n"}, "RDCUCARDB")
    H.make_vol(cc, 32, False, {"CARDC.TXT": b"RDCU card C, write protected\r\n"}, "RDCUCARDC")
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        port = "1"
    else:
        ctl, ports = layout(a.hc, 1)
        port = ports[0]
    # QEMU opens a medium put into a reader read-only only where the reader's drive is
    # read-only from the start: the second reader's drive is that, with no medium
    port2 = "2" if a.hc in ("xhci", "nec") else None
    if port2 is None:
        ctl, ports = layout(a.hc, 2)
        port = ports[0]
        port2 = ports[1]
    g.start(ctl, extra=["-drive", "if=none,id=cr,format=raw,file=%s" % ca, "-drive", "if=none,id=crc,readonly=on"])
    P = None
    if not g.boot():
        return
    m = re.search(r"RDCUDOS: drives ((?:[A-Z]: ?)+)", "\n".join(txt_of(g, "boot")))
    units = re.findall(r"([A-Z]):", m.group(1)) if m else []
    ob["the driver's letters, by its line at loading"] = units
    ck["the driver reserved its letters"] = len(units) >= 1
    if not units:
        return
    n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
    g.q.cmd("device_add", driver="usb-storage", id="cr0", drive="cr", bus="hc0.0", port=port, removable=True)
    t0 = time.time()
    while time.time() - t0 < 40 and not letters_since(g, n0):
        time.sleep(0.3)
    time.sleep(2.5)
    got = letters_since(g, n0)
    ob["the card reader's letter"] = got
    ck["the card reader with card A gets a reserved letter"] = len(got) == 1 and got[0] in units
    if len(got) != 1:
        return
    L = got[0]
    ob["the card reader's line"] = [ln.strip() for ln in g.log().split("\n") if re.search(MEDIA_DISK, ln)][-1:]
    ck["card A: DIR lists CARDA.TXT"] = g.cmd(P, "DIR %s:" % L, ["CARDA"], "card A: DIR %s:" % L)

    # out: nothing sent by DOS meanwhile; the poll alone can see it
    k = len(re.findall(MEDIA_GONE, g.log()))
    g.hmp("eject -f cr")
    t = media_wait(g, MEDIA_GONE, k)
    ob["card A taken out: seconds to the driver's line"] = t
    if not before:
        ck["card A taken out: seen with nothing sent by DOS"] = t is not None
    kind, rows = dir_kind(g, P, L, "no card: DIR %s:" % L)
    ob["no card: DIR"] = [kind, rows]
    ck["no card: the letter an invalid drive or DOS's critical error"] = kind in ("invalid", "critical")
    if not before:
        ck["no card: the letter an invalid drive"] = kind == "invalid"

    # in: a card put into the empty reader
    k = len(re.findall(MEDIA_DISK, g.log()))
    g.hmp("change cr %s raw" % cb_)
    t = media_wait(g, MEDIA_DISK, k, 30 if not before else 15)
    ob["card B put in: seconds to the driver's line"] = t
    if before:
        ck["the build before: card B put into the empty reader not seen"] = t is None
        kind, rows = dir_kind(g, P, L, "the build before: card B in: DIR %s:" % L)
        ob["the build before: card B in: DIR"] = [kind, rows]
        g.ending()
        return
    ck["card B put into the empty reader: seen with nothing sent by DOS"] = t is not None
    ob["card B's line"] = [ln.strip() for ln in g.log().split("\n") if re.search(MEDIA_DISK, ln)][-1:]
    ck["card B: DIR lists CARDB.TXT"] = g.cmd(P, "DIR %s:" % L, ["CARDB"], "card B: DIR %s:" % L)
    ck["card B: 1 KB written"] = g.cmd(P, "COPY C:\\RDCU\\F1K.BIN %s:\\W1K.BIN" % L, ["copied|=>>"],
                                       "card B: 1 KB written to %s:" % L)

    # changed: card A again with no empty reader between
    k = len(re.findall(MEDIA_DISK, g.log()))
    g.hmp("change cr %s raw" % ca)
    t = media_wait(g, MEDIA_DISK, k, 30)
    ob["card B changed for card A: seconds to the driver's line"] = t
    ck["card B changed for card A: seen with nothing sent by DOS"] = t is not None
    g.cmd(P, "DIR %s:" % L, ["CARDA"], "card A again: DIR %s:" % L)
    joined = "\n".join(txt_of(g, "card A again: DIR %s:" % L))
    ck["card A again: DIR lists CARDA.TXT and neither CARDB.TXT nor W1K.BIN"] = (
        "CARDA" in joined and "CARDB" not in joined and "W1K" not in joined)
    ck["card A again: 64 KB written"] = g.cmd(P, "COPY C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % L, ["copied|=>>"],
                                              "card A again: 64 KB written to %s:" % L)
    ck["card A again: 64 KB compared"] = g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % L, ["no differences"],
                                               "card A again: 64 KB compared on %s:" % L, 120)

    # a write-protected card, in a second reader plugged in empty
    g.q.cmd("device_add", driver="usb-storage", id="cr1", drive="crc", bus="hc0.0", port=port2, removable=True)
    time.sleep(8)
    ob["the empty reader: the log's lines since"] = [ln.strip() for ln in g.log().split("\n") if "slot 1" in ln][-4:]
    k = len(re.findall(MEDIA_DISK, g.log()))
    n0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
    ob["card C: the monitor's answer"] = g.hmp("change crc %s raw" % cc)
    t = media_wait(g, MEDIA_DISK, k, 30)
    ob["card C (write protected) put in: seconds to the driver's line"] = t
    line = [ln.strip() for ln in g.log().split("\n") if re.search(MEDIA_DISK, ln)][-1:]
    ob["card C's line"] = line
    ck["card C: the driver's line says write protected"] = t is not None and bool(line) and "write protected" in line[0]
    time.sleep(2.5)
    got = letters_since(g, n0)
    ob["card C's letter"] = got
    ck["card C: the second reader's card gets a letter"] = len(got) == 1
    if len(got) != 1:
        g.ending()
        return
    L = got[0]
    ck["card C: DIR lists CARDC.TXT"] = g.cmd(P, "DIR %s:" % L, ["CARDC"], "card C: DIR %s:" % L)
    g.type(P, "CLS\n")
    time.sleep(1.0)
    before = g.text()
    command = "COPY C:\\RDCU\\F1K.BIN %s:\\W1K.BIN" % L
    g.type(P, command + "\n")
    t0, crit, wp = time.time(), 0, False
    while time.time() - t0 < 60:
        txt = g.text()
        rows = [r for r in txt if r.strip()]
        if rows and re.search(CRIT_OPEN, rows[-1], re.I):
            crit += 1
            shot = g.shot("card C: the write's critical error %d" % crit)
            wp = wp or re.search(r"write.protect", "\n".join(shot), re.I) is not None
            g.type(P, "F")
            time.sleep(2)
            if crit > 6:
                break
            continue
        if H.command_matches(txt, before, command.lower()):
            break
        time.sleep(0.4)
    g.shot("card C: after the write")
    ob["card C: the write's critical errors"] = crit
    ck["card C: the write refused with DOS's write-protect error"] = wp
    g.ending()


def sc_media_after(g):
    a, ck = g.a, g.ck
    if a.expect_before or "card B: 1 KB written" not in ck:
        return
    want1, want64 = H.gen_data(1024, 11), H.gen_data(65536, 12)

    def get(img, name):
        try:
            return read_part_file(os.path.join(g.dir, img), 63, name)
        except Exception as e:
            g.r.setdefault("host_errors", {})[img + name] = str(e)
            return "error"

    ck["host: card B holds W1K.BIN"] = get("cardb.img", "W1K.BIN") == want1
    ck["host: card B has no W64K.BIN"] = get("cardb.img", "W64K.BIN") is None
    if "card A again: 64 KB written" in ck:
        ck["host: card A holds W64K.BIN"] = get("carda.img", "W64K.BIN") == want64
        ck["host: card A has no W1K.BIN"] = get("carda.img", "W1K.BIN") is None
    if "card C: the write refused with DOS's write-protect error" in ck:
        ck["host: card C has no W1K.BIN"] = get("cardc.img", "W1K.BIN") is None


def sc_empty(g):
    """Empty reserved letters hidden from DOS (roadmap task 3.2; design record
    0002, section 4.9), with --switches "/R:3": DIR of each reserved letter
    before a stick is there, with a stick plugged in, after it is unplugged and
    after it is plugged in again; a stick the BIOS numbered at boot keeps its
    letter throughout (--no-boot-stick: none)."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    H.make_vol(s1, 32, False, {"ATBOOT.TXT": b"RDCU stick: present at boot\r\n"}, "RDCUBOOT")
    H.make_vol(s2, 32, False, {"LATER.TXT": b"RDCU stick: plugged in later\r\n"}, "RDCULATER")
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        kp, sp1, sp2 = "2", "1", "5"
    else:
        ctl, ports = layout(a.hc, 3)
        kp, sp1, sp2 = ports
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % kp]
    if not a.no_boot_stick:
        devs.append("usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s,bootindex=9" % sp1)
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                         "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    U = "vga1"
    if not g.boot():
        return
    e9 = g.log()
    m = re.search(r"RDCUDOS: drives ((?:[A-Z]: ?)+)", "\n".join(txt_of(g, "boot")))    # the letters go to the screen only
    units = re.findall(r"([A-Z]):", m.group(1)) if m else []
    ob["the driver's letters, by its line at loading"] = units
    ck["the driver reserved its letters"] = len(units) >= 2
    if len(units) < 2:
        return
    bios = None
    if not a.no_boot_stick:
        ck["the BIOS's disk 81h (the stick at boot) served"] = re.search(r"BIOS disk 81h is slot \d+", e9) is not None
        bios = chr(ord(units[0]) - 1)
    seen = ob["DIR of each letter"] = {}

    def round_(label, want):
        """want: {letter: kind}"""
        ok = True
        for L in sorted(want):
            kind, rows = dir_kind(g, U, L, "%s: DIR %s" % (label, L))
            seen.setdefault(label, {})[L] = [kind, rows[1:4]]
            ok = ok and kind == want[L]
        return ok

    want = {L: "invalid" for L in units}
    if bios:
        want[bios] = "listed"
    ck["no stick in the driver's units: every reserved letter is an invalid drive%s" %
       (", the BIOS's stick listed" if bios else "")] = round_("empty", want)
    got = plug_stick(g, "st2", "sd2", sp2)
    ob["the letter of the stick plugged in"] = got
    ck["a stick plugged in gets one of the reserved letters"] = len(got) == 1 and got[0] in units
    if len(got) != 1:
        return
    L2 = got[0]
    want2 = dict(want)
    want2[L2] = "listed"
    ck["with the stick: its letter listed, the other reserved letters still invalid"] = round_("plugged in", want2)
    ck["the stick unplugged: seen by the driver"] = unplug_stick(g, "st2", "sd2", s2)
    ck["unplugged: its letter an invalid drive again"] = round_("unplugged", want)
    got = plug_stick(g, "st2", "sd2", sp2)
    ob["the letter of the stick plugged in again"] = got
    ck["plugged in again: the same letter"] = got == [L2]
    ck["plugged in again: its letter listed, the others still invalid"] = round_("plugged in again", want2)
    g.cmd(U, "ECHO USB.KBD.EMPTY", ["USB.KBD.EMPTY"], "a line typed on the USB keyboard", usb=True)
    g.cmd(U, "MEM", ["memory"], "MEM", usb=True)
    g.ending()


INI_DEFAULT_CASES = ("none", "untouched", "noini")
INI_VALUES = (("RdcUsbDosReserveDrives", 3, "/R"),
              ("RdcUsbXhciCommandTimeoutMs", 8000, "/XHCITO"),
              ("RdcUsbDosPointerSpeed", 150, "/SPEED"))


def ini_case(g, case, baseline, template):
    g.prepare()
    if case == "usbboot":
        start_usbboot(g)
    else:
        g.start(layout(g.a.hc, 1)[0])
    booted = g.boot(g.a.boot_wait)
    log = g.log()
    g.ck["the driver's self-test passed"] = "self-test passed" in log
    g.ck["the driver did not refuse installation"] = "RDCUDOS: not installed" not in log
    setting_lines = [line.strip() for line in log.splitlines() if line.startswith("dos: setting ")]
    rows = [line for line in setting_lines if " = " in line]
    status = [line.strip() for line in log.splitlines() if line.startswith("dos: settings file")]
    # A diagnostic can appear during the read and again in the image log.
    diagnostics = list(dict.fromkeys(line.strip() for line in log.splitlines()
                                    if line.startswith("RDCUSBD.INI line ")))
    g.ob.update(settings=rows, status=status, diagnostics=diagnostics)
    rowset = set(rows)

    def setting(key, value, source):
        want = "dos: setting %s = %d (%s)" % (key, value, source)
        g.ck[want] = want in rowset

    prefix = re.escape("dos: settings file C:\\RDCU\\RDCUSBD.INI: ")
    if case in ("none", "switches"):
        want_status = prefix + "not found"
    elif case == "noini":
        want_status = r"dos: settings file not read \(/NOINI\)"
    elif case == "untouched":
        want_status = prefix + r"0 settings, 0 errors \(0 shown, 0 omitted\)"
    elif case == "bad":
        want_status = prefix + r"3 settings, 4 errors \(4 shown, 0 omitted\)"
    elif case == "devicehigh":
        want_status = prefix + r"[1-9]\d* settings, \d+ errors? \(\d+ shown, \d+ omitted\)"
    else:
        want_status = prefix + (r"1 settings" if case == "both" else r"3 settings") + r", 0 errors \(0 shown, 0 omitted\)"
    g.ck["the settings file status matches the case"] = (
        len(status) == 1 and re.fullmatch(want_status, status[0], re.I) is not None
    )

    if case in INI_DEFAULT_CASES:
        g.ck["no setting line names a file or switch source"] = all(
            "(the file" not in line and "(the switch" not in line for line in setting_lines
        )
        g.ck["the log shows only core default values"] = bool(rows) and all(
            re.fullmatch(r"dos: setting \w+ = \d+ \(the core's default\)", line) for line in rows
        )
        if case != "none":
            g.ck["setting lines match the no-file boot"] = rowset == baseline
    elif case == "both":
        want = "dos: setting RdcUsbDosReserveDrives = 4 (the switch /R) (the file's value 3 is overridden)"
        g.ck[want] = want in rowset
    elif case == "devicehigh":
        for key, _, _ in INI_VALUES:
            for n, line in enumerate(template.splitlines(), 1):
                if line.startswith(";" + key + "="):
                    setting(key, int(line.split("=", 1)[1]), "the file, line %d" % n)
                    break
            else:
                g.ck["template contains " + key] = False
        seg = re.search(r"RDCUDOS: at segment ([0-9A-Fa-f]{4})h", log)
        g.ob["load segment"] = seg.group(1) if seg else None
        g.ck["the driver is in upper memory"] = seg is not None and int(seg.group(1), 16) >= 0xA000
    else:
        for n, (key, value, switch) in enumerate(INI_VALUES, 6 if case == "bad" else 2):
            source = "the switch " + switch if case == "switches" else "the file, line %d" % n
            setting(key, value, source)

    if case == "bad":
        for want in (
            "RDCUSBD.INI line 2: RdcUsbUnknownKey is not a setting, ignored",
            "RDCUSBD.INI line 3: RdcUsbDosComBase=99 is outside 1 to 8, 1 used",
            "RDCUSBD.INI line 4: no number in RdcUsbDebugLevel, the default is used",
            "RDCUSBD.INI line 5: line is longer than 255 characters, ignored",
        ):
            g.ck[want] = want in diagnostics
    if case == "file" or case in INI_DEFAULT_CASES:
        count, number, ordinal = (3, "three", "third") if case == "file" else (2, "two", "second")
        match = re.search(r"RDCUDOS: drives ((?:[A-Z]: ?)+)", "\n".join(txt_of(g, "boot")))
        letters = re.findall(r"([A-Z]):", match.group(1)) if match else []
        g.ob["reserved letters"] = letters
        g.ck["the driver reserved exactly %s letters" % number] = len(letters) == count
        hidden = "the %s reserved letter is hidden" % ordinal
        g.ck[hidden] = False
        if booted and len(letters) == count:
            label = "DIR of the %s reserved letter" % ordinal
            kind, screen = dir_kind(g, None, letters[-1], label)
            g.ob[label] = [kind, screen]
            g.ck[hidden] = kind == "invalid"
    if case == "usbboot":
        match = re.search(r"BIOS disk 80h is slot \d+", log)
        g.ob["USB boot disk"] = match.group(0) if match else None
        g.ck["the USB boot disk is served as BIOS drive 80h"] = match is not None
        if booted:
            g.cmd(None, r"DIR C:\RDCU\RDCUSBD.INI", ["RDCUSBD"], "the settings file on the USB boot disk")
    g.ending()


def run_ini(a):
    root = Path(H.fresh_run_dir(a.run, [a.base, a.driver]))
    template = INI_TEMPLATE.read_bytes()
    template_text = template.decode("ascii")
    section = b"[RdcUsb]\r\n"
    settings = b"".join(("%s=%d\r\n" % (key, value)).encode("ascii") for key, value, _ in INI_VALUES)
    sample = section + settings
    malformed = (b"RdcUsbUnknownKey=1\r\nRdcUsbDosComBase=99\r\n"
                 b"RdcUsbDebugLevel=\x00\r\n" + b"X" * 256 + b"\r\n")
    active = re.sub(br"(?m)^;(?=RdcUsb[^=\r\n]*=)", b"", template)
    switches = " ".join("%s:%d" % (switch, value) for _, value, switch in INI_VALUES)
    reserve = section + b"RdcUsbDosReserveDrives=3\r\n"
    cases = (
        ("none", None, "", a.mem),
        ("untouched", template, "", a.mem),
        ("noini", sample, "/NOINI", a.mem),
        ("file", sample, "", a.mem),
        ("switches", None, switches, a.mem),
        ("both", reserve, "/R:4", a.mem),
        ("bad", section + malformed + settings, "", a.mem),
        ("devicehigh", active, "/V", "high"),
        ("usbboot", sample, "", "raw"),
    )
    summaries = []
    baseline = set()
    for name, data, switches, mem in cases:
        args = argparse.Namespace(**vars(a))
        args.run, args.mem, args.switches = str(root / name), mem, switches
        args.ini_data, args.ini_absent = data, data is None
        g = Guest(args)
        try:
            ini_case(g, name, baseline, template_text)
        except (Exception, SystemExit) as e:
            g.ck["case completed"] = False
            g.ob["error"] = str(e)
        finally:
            try:
                g.stop()
            finally:
                g.finish()
        if name == "none":
            baseline = set(g.ob.get("settings", []))
        failed = [check for check, ok in g.ck.items() if not ok]
        evidence = g.ob.get("status", []) + g.ob.get("diagnostics", [])
        rows = g.ob.get("settings", [])
        if name in INI_DEFAULT_CASES:
            evidence += rows
        else:
            evidence += [line for line in rows if any(key in line for key, _, _ in INI_VALUES)]
        for key in ("reserved letters", "DIR of the second reserved letter",
                    "DIR of the third reserved letter", "load segment", "USB boot disk", "error"):
            if key in g.ob:
                evidence.append("%s = %s" % (key, g.ob[key]))
        print("%s %s: %s" % ("FAIL" if failed else "PASS", name, "; ".join(evidence + failed)), flush=True)
        summaries.append({"case": name, "mem": mem, "failed": failed, "evidence": evidence,
                          "result": name + "/result.json"})
    result = {"scenario": "ini", "system": a.system, "hc": a.hc, "cases": summaries}
    (root / "result.json").write_text(json.dumps(result, indent=1) + "\n", encoding="ascii")
    return int(any(case["failed"] for case in summaries))


# The xHCI rules of core task 4.18 (record 0050): each case gives the two settings
# by file, switch or neither, and names what the core should latch on QEMU's xHCI,
# which is not a listed controller (1 is off there, only 2 turns a rule on).
XR_KEYS = (("RdcUsbXhciPacketAlign", "/XPALIGN", "packet align"),
           ("RdcUsbXhciDoorbellReadback", "/XDBREAD", "doorbell readback"))
XR_CASES = (
    # name, file values (or None: no file), switches, the value each rule gets and from where
    ("default", None, "", ((1, "core"), (1, "core"))),
    ("file0", (0, 0), "", ((0, "file"), (0, "file"))),
    ("file2", (2, 2), "", ((2, "file"), (2, "file"))),
    ("above2", (7, 4294967295), "", ((7, "file"), (4294967295, "file"))),
    ("switches", (0, 0), "/XPALIGN:2 /XDBREAD:2", ((2, "switch"), (2, "switch"))),
    ("noini", (2, 0), "/NOINI /XPALIGN:1 /XDBREAD:2", ((1, "switch"), (2, "switch"))),
)
XR_STICK = 384 * 1024
XR_RING = "/RDCU/RING.TXT"


def xr_case(g, file_values, want):
    a = g.a
    g.prepare({"/RDCU/F384K.BIN": H.gen_data(XR_STICK, 23),
               "/RDCU/RDCUTRDO.EXE": (Path(a.driver) / "RDCUTRDO.EXE").read_bytes()})
    stick = os.path.join(g.dir, "stick.img")
    H.make_vol(stick, 32, False, {"RULES.TXT": b"RDCU stick: xHCI rules\r\n"}, "RDCURULES")
    ctl, ports = layout(a.hc, 2)
    g.start(ctl, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    booted = g.boot(a.boot_wait)
    log = g.log()
    g.ck["the driver's self-test passed"] = "self-test passed" in log
    g.ck["the driver did not refuse installation"] = "RDCUDOS: not installed" not in log
    lines = [ln.strip() for ln in log.splitlines()]
    rows = [ln for ln in lines if ln.startswith("dos: setting ") and any(k in ln for k, _, _ in XR_KEYS)]
    g.ob.update(settings=rows)
    if "/NOINI" in g.a.switches.upper():
        status = [ln for ln in lines if ln.startswith("dos: settings file")]
        g.ck["the settings file not read (/NOINI)"] = status == ["dos: settings file not read (/NOINI)"]
    for n, ((key, switch, _), (value, src)) in enumerate(zip(XR_KEYS, want)):
        mine = [ln for ln in rows if ln.startswith("dos: setting %s = " % key)]
        if src == "core":
            # an absent entry is not logged by the driver; the core takes its default
            g.ck["%s: no setting line (the entry absent)" % key] = not mine
            line = None
        elif src == "file":
            line = "dos: setting %s = %d (the file, line %d)" % (key, value, n + 2)
        else:
            line = "dos: setting %s = %d (the switch %s)" % (key, value, switch)
            if file_values is not None and "/NOINI" not in g.a.switches.upper():
                line += " (the file's value %d is overridden)" % file_values[n]
        if line is not None:
            g.ck[line] = mine == [line]
    if booted:
        g.cmd(None, "C:\\RDCU\\RDCUTRDO /X > C:" + XR_RING.replace("/", "\\"), [], "the driver's log ring saved to a file", 120)
        letters = plug_stick(g, "st1", "sd1", ports[1])
        g.ob["the stick's letter"] = letters
        g.ck["the stick on the xHCI controller gets one letter"] = len(letters) == 1
        if len(letters) == 1:
            L = letters[0]
            g.cmd(None, "DIR %s:" % L, ["RULES    TXT|rules.txt"], "DIR of the stick")
            g.cmd(None, "COPY C:\\RDCU\\F384K.BIN %s:\\W384K.BIN" % L, ["copied|=>>"],
                  "384 KB written to the stick", 120)
            g.cmd(None, "COPY %s:\\W384K.BIN C:\\RDCU\\R384K.BIN" % L, ["copied|=>>"],
                  "384 KB read back from the stick", 120)
            g.cmd(None, "FC /B C:\\RDCU\\F384K.BIN C:\\RDCU\\R384K.BIN", ["no differences"],
                  "the file read back compared", 120)
    g.ending()


def xr_notes(g, want):
    """The core's own notes, read from the saved ring after QEMU has stopped: the core
    puts them into the ring directly, so port E9h does not carry them."""
    data = H.get_file(g.disk, XR_RING)
    g.r["ring"] = lines = [ln.strip() for ln in (data or b"").decode("ascii", "replace").splitlines()]
    # The first line comes before the controllers start and the second after the core has put
    # its notes, so a ring that lost its oldest lines or a file cut short does not read as
    # the absence of a note.
    first = [n for n, ln in enumerate(lines) if ln.startswith("dos: settings file")]
    last = [n for n, ln in enumerate(lines) if re.fullmatch(r"dos: xHCI at [0-9A-F]{8}: started, .*", ln)]
    g.ck["the saved ring spans the xHCI start"] = bool(first and last) and first[0] < last[-1]
    # /X ends with the ring's counts: no record refused, given up or cleared
    counts = [ln for ln in lines if ln.startswith("Ring ")]
    g.ob["ring counts"] = counts
    g.ck["no record refused, given up or cleared"] = len(counts) == 1 and re.fullmatch(
        r"Ring \d+ bytes, [1-9]\d* records accepted; refused: 0 too long, 0 busy, 0 before the ring;"
        r" given up 0; cleared 0", counts[0]) is not None
    notes = [ln for ln in lines if ln.startswith("xhci: ") and ("read as 1" in ln or ln.endswith(" off"))]
    g.ob["notes"] = notes
    for (key, _, rule), (value, _) in zip(XR_KEYS, want):
        above = [ln for ln in notes if ln.startswith("xhci: %s above 2, read as 1: " % key)]
        if value > 2:
            g.ck["%s: one note that %d is read as 1" % (key, value)] = (
                len(above) == 1 and re.fullmatch(r"xhci: %s above 2, read as 1: 0x%08X" % (key, value),
                                                 above[0], re.I) is not None)
        else:
            g.ck["%s: no 'above 2' note" % key] = not above
        off = value != 2                                   # 0 off, 1 off on a controller not listed
        g.ck["xhci: %s %s" % (rule, "off logged" if off else "not logged off")] = (
            ("xhci: %s off" % rule) in notes) == off


def run_xhcirules(a):
    root = Path(H.fresh_run_dir(a.run, [a.base, a.driver]))
    summaries = []
    for name, values, switches, want in XR_CASES:
        args = argparse.Namespace(**vars(a))
        args.run, args.switches = str(root / name), switches
        if values is None:
            args.ini_data, args.ini_absent = None, True
        else:
            body = "".join("%s=%d\r\n" % (key, v) for (key, _, _), v in zip(XR_KEYS, values))
            args.ini_data, args.ini_absent = ("[RdcUsb]\r\n" + body).encode("ascii"), False
        g = Guest(args)
        try:
            xr_case(g, values, want)
            g.stop()
            xr_notes(g, want)
        except (Exception, SystemExit) as e:
            g.ck["case completed"] = False
            g.ob["error"] = str(e)
        finally:
            try:
                g.stop()
            finally:
                g.finish()
        failed = [check for check, ok in g.ck.items() if not ok]
        evidence = g.ob.get("settings", []) + g.ob.get("notes", [])
        for key in ("the stick's letter", "error"):
            if key in g.ob:
                evidence.append("%s = %s" % (key, g.ob[key]))
        print("%s %s: %s" % ("FAIL" if failed else "PASS", name, "; ".join(evidence + failed)), flush=True)
        summaries.append({"case": name, "switches": switches, "failed": failed, "evidence": evidence,
                          "result": name + "/result.json"})
    result = {"scenario": "xhcirules", "system": a.system, "hc": a.hc, "cases": summaries}
    (root / "result.json").write_text(json.dumps(result, indent=1) + "\n", encoding="ascii")
    return int(any(case["failed"] for case in summaries))


def sc_log(g):
    """The log's switches (roadmap task 1.8; design record 0002, section 4.10),
    one a run, by --switches: none, /Q, /V, /D, /S or /COM1. What the text
    screen holds at the first prompt, what port E9h holds, and for /COM1 what
    QEMU's first serial port got. --no-xms: CONFIG.SYS without the XMS driver,
    so that the driver has an error to show (with /Q)."""
    a, ck, ob = g.a, g.ck, g.ob
    sw = [s.upper() for s in re.split(r"[\s/]+", a.switches) if s]
    g.prepare()
    if a.no_xms:
        cfg = [ln for ln in g.r["config"] if ln and ln != g.r["config"][0] and not ln.upper().startswith("DOS=")]
        H.put_files(g.disk, {"/" + H.SYSTEMS[a.system]["config"]: ("\r\n".join(cfg) + "\r\n").encode("ascii")})
        g.r["config"] = cfg
    s1 = os.path.join(g.dir, "stick1.img")
    H.make_vol(s1, 32, False, {"LOGTEST.TXT": b"RDCU stick: the log's reading\r\n",
                               "BIG.BIN": H.gen_data(6 * 1024 * 1024, 21)}, "RDCULOG")
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        kp, sp1 = "2", "5"
    else:
        ctl, ports = layout(a.hc, 2)
        kp, sp1 = ports
    com1 = os.path.join(g.dir, "com1.log")
    g.start(["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % kp],
            extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                   "-chardev", "file,id=com1,path=%s" % com1, "-device", "isa-serial,chardev=com1"])
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
    ck["prompt after boot"] = ok
    if not ok:
        return
    time.sleep(2)
    scr = "\n".join(txt)
    e9 = g.log()
    try:
        ser = open(com1, "rb").read().decode("ascii", "replace")
    except OSError:
        ser = ""
    proof = ["XMS driver version", "self-test passed", "at segment"]
    found = ["HCI at ", "USB device"]
    on = lambda words, where: [w in where for w in words]
    ob["the screen at the first prompt, the driver's rows"] = [r.rstrip() for r in txt if "RDCUDOS" in r]
    ob["on the screen: the banner, the proof's lines, the controllers and devices, the drives"] = \
        [H.BANNER4 in scr, on(proof, scr), on(found, scr), "RDCUDOS: drives" in scr]
    ob["the log on port E9h: lines, bytes"] = [e9.count("\n"), len(e9)]
    ob["the serial port: lines, bytes"] = [ser.count("\n"), len(ser)]
    if a.no_xms:
        ck["no XMS driver: the error is on the screen"] = "XMS driver (HIMEM.SYS) not loaded" in scr
        ck["no XMS driver: the error is in the log"] = "XMS driver (HIMEM.SYS) not loaded" in e9
        if "Q" in sw:
            ck["/Q: the banner is not on the screen"] = H.BANNER4 not in scr
        g.cmd(None, "ECHO PS2.KBD.NOXMS", ["PS2.KBD.NOXMS"], "DOS goes on: a line typed on the PS/2 keyboard")
        return
    # the shell's copy of what it prints is in the log whatever the screen shows
    ck["the log has the banner and the proof's lines"] = H.BANNER4 in e9 and all(on(proof, e9))
    if "S" in sw:
        pass                            # the log's lines have scrolled the driver's own off the screen
    elif "Q" in sw:
        ck["/Q: none of the driver's lines on the screen"] = "RDCUDOS" not in scr
    elif "V" in sw:
        ck["/V: the banner, the proof's lines, the controllers and devices and the drives on the screen"] = \
            H.BANNER4 in scr and all(on(proof, scr)) and all(on(found, scr)) and "RDCUDOS: drives" in scr
    else:
        ck["the banner, the controllers and devices and the drives on the screen"] = \
            H.BANNER4 in scr and all(on(found, scr)) and "RDCUDOS: drives" in scr
        ck["none of the proof's lines on the screen"] = not any(on(proof, scr))
    lvl = re.findall(r"dos: setting RdcUsbDebugLevel = (\d+) \(([^)]*)\)", e9 + ser)
    ob["the cores' level, as the image's line has it"] = lvl
    img = ser if "COM1" in sw else e9
    if "D" in sw:
        ck["/D: the cores' level answered 3 from the switch"] = lvl[:1] == [("3", "the switch /D")]
        ck["/D: the image says the switch"] = "dos: log: /D" in img
    else:
        ck["no /D: the cores' default level"] = lvl[:1] == [("2", "the core's default")]
    if "COM1" in sw:
        ck["/COM1: the image's log is on the serial port"] = "usbnt: " in ser and "dos: log: /COM1" in ser
        ck["/COM1: none of the image's lines on port E9h"] = "usbnt: " not in e9
    else:
        ck["the image's log is on port E9h, nothing on the serial port"] = "usbnt: " in e9 and not ser
    if "S" in sw:
        ck["/S: the image says the switch"] = "dos: log: /S" in img
        ck["/S: lines of the image's log on the screen at the first prompt"] = "usbnt: " in scr
    else:
        ck["no /S: no line of the image's log on the screen"] = "usbnt: " not in scr
    usb = None if "COM1" in sw else True
    marker = "USB.KBD.LOG"
    command = "ECHO " + marker
    if "S" in sw:
        before = g.text()
        g.type("vga1", command + "\n")
        time.sleep(3)
        rows = g.shot("a line typed with /S")
        ck["/S: the line typed is on the screen"] = H.command_matches(
            rows, before, command.lower(), [marker], label="a line typed with /S", screen_log=True)
    else:
        g.cmd("vga1", command, [marker], "a line typed on the USB keyboard", usb=usb)
        got = plug_stick(g, "st1", "sd1", sp1) if "COM1" not in sw else None
        if got is not None:
            ck["a stick plugged in gets a letter"] = len(got) == 1
            if len(got) == 1:
                g.cmd("vga1", "DIR %s:" % got[0], ["LOGTEST"], "DIR of the stick", usb=usb)
            if len(got) == 1 and a.unplug_read:
                # the stick unplugged while a file is read: the storage core's lines for a
                # failed command are of its debug level, so they are in the log with /D only
                g.type("vga1", "CLS\n")
                time.sleep(1)
                before = g.text()
                command = "COPY /B %s:\\BIG.BIN NUL" % got[0]
                g.type("vga1", command + "\n")
                time.sleep(a.unplug_after)
                g.q.cmd("device_del", id="st1")
                t0, crit = time.time(), 0
                while time.time() - t0 < 90:
                    txt = g.text()
                    rows = [r for r in txt if r.strip()]
                    if rows and re.search(CRIT_OPEN, rows[-1], re.I):
                        crit += 1
                        g.type("vga1", "F")
                        time.sleep(2)
                        if crit > 8:
                            break
                        continue
                    if H.command_matches(txt, before, command.lower()):
                        break
                    time.sleep(0.4)
                g.shot("the stick unplugged during a read")
                ob["unplugged during a read: critical errors answered F"] = crit
                time.sleep(2)
                dbg = re.findall(r"msc \d+: (?:reset recovery|bad CSW|CBW failed|data stage failed)[^\r\n]*", g.log())
                ob["the storage core's debug lines in the log"] = dbg[:6]
                ck["the read was cut by the unplug (a critical error)"] = crit > 0
                if "D" in sw:
                    ck["/D: the storage core's debug lines for the failed command are in the log"] = len(dbg) > 0
                else:
                    ck["no /D: none of the storage core's debug lines in the log"] = len(dbg) == 0
    g.ending()


NEWV = ("tb3", "tb3m", "tb34k", "past", "4k", "gpt", "big", "eject", "flush", "fat12", "fat12sf", "fs", "fsboot")


def sc_stor(g):
    """Storage readings the fourth milestone left (roadmap tasks 3.2 to 3.4), by
    --variant: ext, a stick with a primary and an extended partition of two
    logical drives, plugged in after loading (with --switches "/R:4"); ports, a
    stick given its letter again in another port, with another stick plugged in
    between; ro, a stick QEMU presents read-only. And (design record 0002, section
    4.25): 4k, a stick of 4,096-byte blocks; gpt, a stick with a GPT (best with
    --switches "/R:3"); big, a 6 GB stick with a 5 GB FAT32 volume and a FAT16
    volume beyond 4 GB; eject, files written, then DOS's eject call (EJT.COM,
    the test build's answer to it), the stick removed and its image read at once,
    then plugged in again; the removal's own commands counted in QEMU's trace,
    PREVENT ALLOW MEDIUM REMOVAL and, with --removable (the stick a removable
    medium), START STOP UNIT (section 4.29, question 262); flush (section 4.28), files written, then an APM suspend
    (APMCALL.COM S) and Windows' two broadcasts (WINSIM.COM), the stick's cache
    flushed before each stop, the files compared after each start. fs and fsboot (section 4.37):
    two sticks with GPTs of sixteen and of ten entries, each entry a file system's signature, read
    as sc_stor_fs says. tb3, tb3m, tb34k and past: a disk of 3 TB and a partition table of
    another disk (make_tb3, make_past_stick; design record 0063), plugged in, or with --at-start
    there from the start. Each of the others: DIR, files of 1 KB and 64 KB written and
    compared by FC /B, CHKDSK, and the files read on the host."""
    a, ck, ob = g.a, g.ck, g.ob
    if a.variant.startswith("tb3") and "/R:" not in a.switches.upper() and not a.at_start:
        a.switches = (a.switches + " /R:6").strip()
    extra = {"/RDCU/F1K.BIN": H.gen_data(1024, 11), "/RDCU/F64K.BIN": H.gen_data(65536, 12),
             "/RDCU/EJT.COM": g.nasm("ejtcall.asm", "EJT.COM"), "/RDCU/FS.BAT": FS_BAT.encode("ascii")}
    if a.variant == "flush":
        extra["/RDCU/APMCALL.COM"] = g.nasm("apmcall.asm", "APMCALL.COM")
        extra["/RDCU/WINSIM.COM"] = g.nasm("winsim.asm", "WINSIM.COM")
    g.prepare(extra=with_windows_image(g, extra))
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        pa, pb = "5", "6"
    else:
        ctl, ports = layout(a.hc, 2)
        pa, pb = ports
    if a.variant in NEWV:
        return sc_stor_new(g, ctl, pa, pb)
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    ro = ",readonly=on" if a.variant == "ro" else ""
    if a.variant == "ext":
        g.r["partitions"] = make_ext_stick(s1, 96)
    else:
        H.make_vol(s1, 32, False, {"FIRST.TXT": b"RDCU stick: the first\r\n"}, "RDCUFIRST")
    H.make_vol(s2, 32, False, {"SECOND.TXT": b"RDCU stick: the second\r\n"}, "RDCUSECND")
    g.start(ctl, extra=["-drive", "if=none,id=sd1,format=raw,file=%s%s" % (s1, ro),
                        "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    P = None
    if not g.boot():
        return
    ob["the driver's line of drives"] = [r for r in txt_of(g, "boot") if "drives" in r or "drive letters" in r]
    if a.variant == "ext":
        ls = plug_stick(g, "st1", "sd1", pa)
        ob["letters given"] = ls
        ob["the partitions' lines"] = [ln.strip() for ln in g.log().split("\n") if re.search(r"dos: blk: .*(part|extended|logical)", ln)][-8:]
        ck["three partitions, three letters"] = len(ls) == 3
        for L, name in zip(ls, ("PRIMARY", "LOGICAL1", "LOGICAL2")):
            g.cmd(P, "DIR %s:" % L, [name + " "], "DIR %s: shows %s.TXT" % (L, name))
            g.cmd(P, "COPY C:\\RDCU\\F1K.BIN %s:\\W%s.BIN" % (L, name[:1] + name[-1:]), ["copied|=>>"], "1 KB written to %s:" % L)
        if ls:
            g.cmd(P, "CHKDSK %s:" % ls[-1], ["bytes|total"], "CHKDSK of the last logical drive", 120)
    elif a.variant == "ports":
        # WINUSB's rule (blk.c, "sticky"): a disk and its partition get their old unit back
        # where it is still free, else the first free unit. Read so that the two differ: the
        # stick that had the second letter is plugged in first, into the other stick's port.
        l1 = plug_stick(g, "st1", "sd1", pa, serial="RDCU0001")
        l2 = plug_stick(g, "st2", "sd2", pb, serial="RDCU0002")
        ob["the first stick's letter, the second's"] = [l1, l2]
        ck["two sticks, two letters"] = len(l1) == 1 and len(l2) == 1 and l1 != l2
        if not (l1 and l2):
            return
        L1, L2 = l1[0], l2[0]
        g.cmd(P, "DIR %s:" % L1, ["FIRST    TXT"], "the first stick on its letter")
        g.cmd(P, "DIR %s:" % L2, ["SECOND   TXT"], "the second stick on its letter")
        ck["both unplugged: gone"] = unplug_stick(g, "st1", "sd1", s1) and unplug_stick(g, "st2", "sd2", s2)
        l2b = plug_stick(g, "st2b", "sd2", pa, serial="RDCU0002")
        ob["the second stick plugged in first, into the first's port"] = l2b
        ck["the second stick, plugged in first and into the other port, gets its own letter again"] = l2b == [L2]
        l1b = plug_stick(g, "st1b", "sd1", pb, serial="RDCU0001")
        ob["then the first stick, into the second's port"] = l1b
        ck["the first stick in the other port gets its letter again"] = l1b == [L1]
        g.cmd(P, "DIR %s:" % L1, ["FIRST    TXT"], "the first stick in the other port, its old letter")
        g.cmd(P, "DIR %s:" % L2, ["SECOND   TXT"], "the second stick in the other port, its old letter")
        # a stick whose old unit another stick has taken meanwhile gets the first free one
        unplug_stick(g, "st1b", "sd1", s1)
        unplug_stick(g, "st2b", "sd2", s2)
        s3 = os.path.join(g.dir, "stick3.img")
        H.make_vol(s3, 32, False, {"THIRD.TXT": b"RDCU stick: the third" + bytes([13, 10])}, "RDCUTHIRD")
        g.hmp("drive_add 0 if=none,id=sd3,format=raw,file=%s" % s3)
        l3 = plug_stick(g, "st3", "sd3", pa, serial="RDCU0003")
        l1c = plug_stick(g, "st1c", "sd1", pb, serial="RDCU0001")
        ob["a third stick plugged in while both are out; then the first"] = [l3, l1c]
        ck["a stick never seen gets the first free letter, the first stick's"] = l3 == [L1]
        ck["the first stick, its letter taken, gets the next free one"] = l1c == [L2]
    else:
        l1 = plug_stick(g, "st1", "sd1", pa)
        ck["the read-only stick gets a letter"] = len(l1) == 1
        ob["the stick's lines"] = [ln.strip() for ln in g.log().split("\n") if re.search(r"protect|read.only|dos: blk: disk", ln)][-6:]
        if not l1:
            return
        L = l1[0]
        g.cmd(P, "DIR %s:" % L, ["FIRST    TXT"], "DIR of the read-only stick")
        g.cmd(P, "TYPE %s:\\FIRST.TXT" % L, ["the first"], "a file read from it")
        # a write: DOS's critical error, answered F by cmd, which then fails the check: kept apart
        g.type(P, "CLS\n")
        time.sleep(1)
        before = g.text()
        command = "COPY C:\\RDCU\\F1K.BIN %s:\\W.BIN" % L
        g.type(P, command + "\n")
        crit, rows, t0 = 0, [], time.time()
        while time.time() - t0 < 60:
            txt = g.text()
            rows = [r for r in txt if r.strip()]
            if rows and re.search(CRIT_OPEN, rows[-1], re.I):
                crit += 1
                g.shot("write critical %d" % crit)
                g.type(P, "F")
                time.sleep(2)
                if crit > 4:
                    break
                continue
            if H.command_matches(txt, before, command.lower()):
                break
            time.sleep(0.4)
        g.shot("after the write")
        first = g.r["screens"].get("write critical 1") or []
        ob["a write to it: DOS's lines"] = [r for r in first if r.strip()][-4:]
        ob["a write to it: critical errors answered F"] = crit
        ck["a write to the read-only stick is refused with DOS's critical error"] = crit >= 1
        ck["DOS names write protection"] = any(re.search(r"write protect", r, re.I) for r in first)
        g.cmd(P, "DIR %s:" % L, ["FIRST    TXT"], "DIR again after the refused write")
    e9 = g.log()
    ck["no breach of the waits"] = "served inline" not in e9
    g.r["blk_lines"] = [ln.strip() for ln in e9.split("\n") if "dos: blk:" in ln][-30:]
    g.ending()


def fat_part(sectors, hidden, label, files, fat32=False):
    """the bytes of a FAT16 (or FAT32) volume of that many 512-byte sectors holding files"""
    if not fat32:
        return fat16_part(sectors, hidden, label, files)
    import tempfile
    from pyfatfs.PyFat import PyFat
    from pyfatfs.PyFatFS import PyFatFS
    fd, tmp = tempfile.mkstemp(suffix=".img")
    os.close(fd)
    with open(tmp, "wb") as f:
        f.truncate(sectors * 512)
    pf = PyFat()
    pf.mkfs(tmp, PyFat.FAT_TYPE_FAT32, size=sectors * 512, label=label)
    pf.close()
    fs = PyFatFS(tmp)
    try:
        for n, data in files.items():
            with fs.openbin("/" + n, "w") as f:
                f.write(data)
    finally:
        fs.close()
    with open(tmp, "rb") as f:
        part = bytearray(f.read())
    os.remove(tmp)
    struct.pack_into("<HHI", part, 0x18, 63, 255, hidden)
    return bytes(part)


def mbr_sector(entries):
    """an MBR: (type, start, size) entries, the CHS fields "beyond CHS" (1023, 254, 63)"""
    big = bytes([254, 0xFF, 0xFF])
    s = bytearray(512)
    for i, (t, start, size) in enumerate(entries):
        s[446 + 16 * i:462 + 16 * i] = struct.pack("<B3sB3sII", 0, big, t, big, start, size)
    s[510], s[511] = 0x55, 0xAA
    return bytes(s)


def sparse_file(path, size):
    """a new file of size bytes that takes no room until written (NTFS: FSCTL_SET_SPARSE)"""
    f = open(path, "xb")
    if os.name == "nt":
        import ctypes
        import msvcrt
        from ctypes import wintypes
        done = wintypes.DWORD()
        ctypes.windll.kernel32.DeviceIoControl(wintypes.HANDLE(msvcrt.get_osfhandle(f.fileno())), 0x900C4,
                                               None, 0, None, 0, ctypes.byref(done), None)
    f.seek(size - 1)                    # not truncate: the C library writes the zeros out
    f.write(b"\0")
    f.seek(0)
    return f


def make_4k_stick(path, mb, files):
    """A stick for QEMU's logical_block_size=4096: an MBR whose entries count 4 KB
    blocks, one FAT16 partition from block 256 (1 MB) to the end, its volume of
    512-byte sectors (the BPB's, as DOS needs them), hidden sectors 2048. The
    partition's start in 512-byte sectors is returned."""
    blocks = mb * 1024 * 1024 // 4096
    start, size = 256, blocks - 256
    img = bytearray(mb * 1024 * 1024)
    img[0:512] = mbr_sector([(0x06, start, size)])
    vol = fat16_part(size * 8, start * 8, "RDCU4K", files)
    img[start * 4096:start * 4096 + len(vol)] = vol
    with open(path, "wb") as f:
        f.write(img)
    return start * 8


GUID_BASIC = bytes.fromhex("a2a0d0ebe5b9334487c068b6b72699c7")     # EBD0A0A2-B9E5-4433-87C0-68B6B72699C7
GUID_MSR = bytes.fromhex("16e3c9e35c0bb84d817df92df00215ae")       # E3C9E316-0B5C-4DB8-817D-F92DF00215AE


def make_gpt_stick(path, mb):
    """A stick with a GPT (its protective MBR, the header and 128 entries of 128
    bytes at sectors 1 and 2, the backup copies at the end, both CRC-32s): a FAT16
    basic data partition of 32 MB from sector 2048, a Microsoft reserved partition of
    8 MB with no file system, a FAT32 basic data partition of 64 MB; each FAT volume
    with a file named after it. The partitions' starts and sizes are returned."""
    import zlib
    total = mb * 2048
    parts = [("fat16", GUID_BASIC, 2048, 65536), ("msr", GUID_MSR, 67584, 16384), ("fat32", GUID_BASIC, 83968, 131072)]
    img = bytearray(total * 512)
    img[0:512] = mbr_sector([(0xEE, 1, total - 1)])
    ents = bytearray(128 * 128)
    for i, (name, tguid, start, size) in enumerate(parts):
        e = 128 * i
        ents[e:e + 16] = tguid
        ents[e + 16:e + 32] = hashlib.md5(name.encode("ascii")).digest()
        struct.pack_into("<QQQ", ents, e + 32, start, start + size - 1, 0)
        nm = ("RDCU " + name).encode("utf-16-le")
        ents[e + 56:e + 56 + len(nm)] = nm
    ecrc = zlib.crc32(ents) & 0xFFFFFFFF

    def header(cur, other, entlba):
        h = bytearray(512)
        struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0, b"EFI PART", 0x00010000, 92, 0, 0, cur, other, 34, total - 34,
                         hashlib.md5(b"rdcu gpt stick").digest(), entlba, 128, 128, ecrc)
        struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:92])) & 0xFFFFFFFF)
        return bytes(h)

    img[512:1024] = header(1, total - 1, 2)
    img[1024:1024 + len(ents)] = ents
    img[(total - 33) * 512:(total - 33) * 512 + len(ents)] = ents
    img[(total - 1) * 512:total * 512] = header(total - 1, 1, total - 33)
    out = {}
    for name, tguid, start, size in parts:
        out[name] = (start, size)
        if name == "msr":
            continue
        vol = fat_part(size, start, "RDCU" + name.upper(), {name.upper() + ".TXT": ("RDCU GPT stick: the %s partition\r\n" % name).encode("ascii")}, name == "fat32")
        img[start * 512:start * 512 + len(vol)] = vol
    with open(path, "wb") as f:
        f.write(img)
    return out


# the file systems named (section 4.37): name, label, 512-byte sector, offset, bytes
FS_SIGS = {
    "REFS": (0, 3, b"ReFS\0\0\0\0"), "BITLOCKER": (0, 3, b"-FVE-FS-"), "XFS": (0, 0, b"XFSB"),
    "LUKS": (0, 0, b"LUKS\xba\xbe"), "BTRFS": (128, 64, b"_BHRfS_M"), "F2FS": (2, 0, b"\x10\x20\xf5\xf2"),
    "HFS": (2, 0, b"BD"), "UDF": (64, 1, b"BEA01"), "ISO9660": (64, 0, b"\x01CD001"),
    "LINUX SWAP": (7, 502, b"SWAPSPACE2"), "APFS": (0, 32, b"NXSB"), "JFS": (64, 0, b"JFS1"),
    "REISERFS": (128, 52, b"ReIsErFs"), "UFS": (18, 348, b"\x54\x19\x01\x00"), "UNKNOWN": (3, 0, b"abcd"),
    "NTFS": (0, 3, b"NTFS    "), "EXFAT": (0, 3, b"EXFAT   "), "HPFS": (16, 0, b"\x49\xe8\x95\xf9"),
    "LINUX": (2, 56, b"\x53\xef"), "HFS+": (2, 0, b"H+")}
GUID_BIOSBOOT = bytes.fromhex("4861682149646f6e744e656564454649")   # 21686148-6449-6E6F-744E-656564454649
FS_A = ["FAT16", "MSR"] + ["REFS", "BITLOCKER", "XFS", "LUKS", "BTRFS", "F2FS", "HFS", "UDF", "ISO9660", "LINUX SWAP", "APFS",
                           "JFS", "REISERFS", "UFS"]
FS_B = ["BIOSBOOT", "UNKNOWN", "NTFS", "EXFAT", "HPFS", "LINUX", "HFS+", "MSR", "UNKNOWN", "FAT16"]


def make_fs_stick(path, names):
    """A GPT stick, an entry for each name: FAT16 (16 MB, a file FAT16.TXT), MSR and BIOSBOOT (1 MB,
    no file system), else 2 MB holding the name's signature and, in every other byte, a pattern. The
    starts and sizes are returned by the entry's number."""
    import zlib
    sizes = [32768 if n == "FAT16" else 2048 if n in ("MSR", "BIOSBOOT") else 4096 for n in names]
    total = 2048 + sum(sizes) + 2048
    img = bytearray(total * 512)
    img[0:512] = mbr_sector([(0xEE, 1, total - 1)])
    ents, out, at = bytearray(128 * 128), [], 2048
    for i, (n, size) in enumerate(zip(names, sizes)):
        e = 128 * i
        ents[e:e + 16] = {"MSR": GUID_MSR, "BIOSBOOT": GUID_BIOSBOOT}.get(n, GUID_BASIC)
        ents[e + 16:e + 32] = hashlib.md5(b"fs %d" % i).digest()
        struct.pack_into("<QQQ", ents, e + 32, at, at + size - 1, 0)
        if n == "FAT16":
            vol = fat_part(size, at, "REALFAT", {"FAT16.TXT": b"RDCU stick: the FAT16 partition\r\n"})
            img[at * 512:at * 512 + len(vol)] = vol
        elif n in FS_SIGS:
            img[at * 512:(at + size) * 512] = bytes([0x33]) * (size * 512)
            s, o, b = FS_SIGS[n]
            img[(at + s) * 512 + o:(at + s) * 512 + o + len(b)] = b
            if (s, o) == (0, 3):                # the fields beside the name (section 4.37)
                img[at * 512 + 11:at * 512 + 64] = bytes(53)
                if n == "REFS":
                    img[at * 512 + 16:at * 512 + 20] = b"FSRS"
                elif n != "EXFAT":
                    img[at * 512 + 12] = 2
        out.append((n, at, size))
        at += size
    ecrc = zlib.crc32(ents) & 0xFFFFFFFF

    def header(cur, other, entlba):
        h = bytearray(512)
        struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0, b"EFI PART", 0x00010000, 92, 0, 0, cur, other, 34, total - 34,
                         hashlib.md5(b"rdcu fs stick").digest(), entlba, 128, 128, ecrc)
        struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:92])) & 0xFFFFFFFF)
        return bytes(h)

    img[512:1024] = header(1, total - 1, 2)
    img[1024:1024 + len(ents)] = ents
    img[(total - 33) * 512:(total - 33) * 512 + len(ents)] = ents
    img[(total - 1) * 512:total * 512] = header(total - 1, 1, total - 33)
    with open(path, "wb") as f:
        f.write(img)
    return out


def fs_volumes(names):
    return [n for n in names if n not in ("MSR", "BIOSBOOT")]


FS_BAT = "@ECHO OFF\r\n:L\r\nIF \"%1\"==\"\" GOTO E\r\nECHO ==%1>>C:\\RDCU\\FS.TXT\r\nDIR %1:>>C:\\RDCU\\FS.TXT\r\nSHIFT\r\nGOTO L\r\n:E\r\nECHO FSEND\r\n"


def fs_plug(g, dev_id, drive, port, want):
    """plugged in; the letters, once want of them or the line that they ran out is in the log"""
    n0, r0 = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log())), g.log().count("no free drive letter")
    g.q.cmd("device_add", driver="usb-storage", id=dev_id, drive=drive, bus="hc0.0", port=port)
    t0 = time.time()
    while time.time() - t0 < 60 and len(letters_since(g, n0)) < want and g.log().count("no free drive letter") == r0:
        time.sleep(0.5)
    time.sleep(3)
    return letters_since(g, n0)


def fs_kinds(g, n):
    """the driver's last n lines of units: letter and file system"""
    return re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):([^\r\n]*)", g.log())[-n:]


def fs_refused(g, cmdline, label):
    """a command that writes to a placeholder: DOS's critical errors answered F; the screens' lines"""
    g.type(None, "CLS\n")
    time.sleep(1)
    before = g.text()
    g.type(None, cmdline + "\n")
    seen, t0 = [], time.time()
    while time.time() - t0 < 90:
        txt = g.text()
        rows = [r.rstrip() for r in txt if r.strip()]
        if rows and re.search(CRIT_OPEN, rows[-1], re.I):
            seen.append(" / ".join(rows[-2:]))
            g.shot("%s critical %d" % (label, len(seen)))
            g.type(None, "F")
            time.sleep(2)
            if len(seen) > 6:
                break
            continue
        if rows and re.search(r"press (enter|any key)|\(y/n\)|yes/no|type yes|volume label", rows[-1], re.I):
            g.shot(label + " asks")
            low = rows[-1].lower()
            g.type(None, "\n" if "enter" in low or "label" in low else "YES\n" if "yes" in low else "Y\n")
            time.sleep(2)
            continue
        if H.command_matches(txt, before, cmdline.lower()):
            break
        time.sleep(0.4)
    g.ob[label] = {"critical errors": seen, "screen": [r for r in g.shot(label) if r.strip()][-6:]}
    return seen


def sc_stor_fs(g, pa, pb):
    """the file systems named (design record 0002, section 4.37; roadmap task 3.9): stick A, a FAT16
    volume, Microsoft's reserved partition and the fourteen file systems; stick B, a BIOS boot
    partition, two partitions with nothing known, the five other file systems named before, a
    reserved partition and a FAT16 volume last. fs: both plugged in after loading, best with
    --switches "/R:16", the letters B's partitions then run out of read; without the switch, two
    letters. fsboot: stick A there at the start, no switch. DIR of every letter by a batch file;
    copies to placeholders, DEL, MD, LABEL and FORMAT of one refused; CHKDSK of one; the FAT16
    volume's files; each stick's bytes outside the FAT16 volumes compared on the host at the end."""
    a, ck, ob = g.a, g.ck, g.ob
    P = None
    m = re.search(r"/R:(\d+)", a.switches)
    units = int(m.group(1)) if m else 2
    va, vb = fs_volumes(FS_A), fs_volumes(FS_B)
    if a.variant == "fsboot":
        units = len(va) + 1
        k = fs_kinds(g, len(va))
        ob["the stick's letters at the start"] = k
        ob["the stick's lines"] = [ln.strip() for ln in g.log().split("\n") if re.search(r"dos: blk:", ln)][:30]
        la = [x[0] for x in k]
        if a.system != "msdos622":          # FreeDOS: the BIOS's disk, its letters all FreeDOS's own
            ob["letters"] = la
            return
    else:
        la = fs_plug(g, "st1", "sd1", pa, min(units, len(va)))
        ob["stick A's letters"] = fs_kinds(g, len(la))
    n = min(units, len(va))
    ck["stick A: the first %d volumes have letters, in the table's order" % n] = (
        [x[1].strip() for x in fs_kinds(g, n)] == ["" if v == "FAT16" else v for v in va[:n]] and len(la) == n)
    ck["stick A: where letters ran out the log says so"] = (("no free drive letter" in g.log()) == (n < len(va)))
    if not la:
        return
    g.cmd(P, "C:\\RDCU\\FS %s" % " ".join(la[:8]), ["FSEND"], "DIR of the first letters", 240)
    if len(la) > 8:
        g.cmd(P, "C:\\RDCU\\FS %s" % " ".join(la[8:]), ["FSEND"], "DIR of the rest", 240)
    L = la[0]
    g.cmd(P, "DIR %s:" % L, ["FAT16    TXT|fat16.txt"], "DIR of the FAT16 volume")
    stor_copy(g, L, "FAT16")
    F = la[-1]
    c = fs_refused(g, "COPY C:\\RDCU\\F1K.BIN %s:\\W.BIN" % F, "a copy to the placeholder %s:" % F)
    ck["a copy to a placeholder refused, write protection named"] = any(re.search("write.?protect", x, re.I) for x in c)
    if len(la) > 3:
        c = fs_refused(g, "MD %s:\\NEW" % la[2], "MD on a placeholder")
        ck["MD refused"] = bool(c)
        fs_refused(g, "DEL %s:\\NONE.TXT" % la[3], "DEL of a file that is not there")
        fs_refused(g, "TYPE %s:\\NONE.TXT" % la[3], "TYPE of a file that is not there")
        g.cmd(P, "CHKDSK %s:" % la[4], ["bytes|total"], "CHKDSK of a placeholder", 120)
        ob["CHKDSK of a placeholder"] = [r for r in txt_of(g, "CHKDSK of a placeholder") if r.strip()][-10:]
    g.cmd(P, "DIR %s:" % F, ["Volume in drive %s is" % F], "DIR of the placeholder after the refused write")
    if a.variant == "fs":
        free = units - len(la)
        lb = fs_plug(g, "st2", "sd2", pb, max(1, min(free, len(vb))))
        ob["stick B's letters, stick A there"] = fs_kinds(g, len(lb)) if lb else []
        nb = min(free, len(vb))
        ck["stick B: the %d letter(s) left" % nb] = len(lb) == nb
        if nb:
            ck["stick B: the first is UNKNOWN, the BIOS boot partition left out"] = fs_kinds(g, nb)[0][1].strip() == "UNKNOWN"
        ob["what the log says of the rest"] = re.findall(r"dos: blk: (disk\d+: no free[^\r\n]*)", g.log())[-2:]
        ck["the log says the letters ran out"] = "no free drive letter" in g.log()
        g.cmd(P, "DIR %s:" % L, ["W1K      BIN|w1k.bin"], "the FAT16 volume with no letter left")
        unplug_stick(g, "st2", "sd2", os.path.join(g.dir, "stick2.img"))
        unplug_stick(g, "st1", "sd1", os.path.join(g.dir, "stick1.img"))
        lb = fs_plug(g, "st2b", "sd2", pb, min(units, len(vb)))
        nb = min(units, len(vb))
        ob["stick B's letters, alone"] = fs_kinds(g, len(lb))
        ck["stick B alone: the first %d volumes, the two entries with no volume left out" % nb] = (
            [x[1].strip() for x in fs_kinds(g, nb)] == ["" if v == "FAT16" else v for v in vb[:nb]])
        if lb:
            g.cmd(P, "C:\\RDCU\\FS %s" % " ".join(lb[:8]), ["FSEND"], "DIR of stick B's letters", 240)
            c = fs_refused(g, "COPY C:\\RDCU\\F1K.BIN %s:\\W.BIN" % lb[0], "a copy to UNKNOWN, %s:" % lb[0])
            ck["a copy to UNKNOWN refused, write protection named"] = any(re.search("write.?protect", x, re.I) for x in c)
            for x in lb[:2]:                # UNKNOWN, and NTFS, a placeholder before this change too
                fs_refused(g, "FORMAT %s:" % x, "FORMAT of the placeholder %s:" % x)
            g.cmd(P, "DIR %s:" % lb[0], ["is UNKNOWN"], "DIR of UNKNOWN after FORMAT")
        if len(lb) == len(vb):
            g.cmd(P, "DIR %s:" % lb[-1], ["FAT16    TXT|fat16.txt"], "DIR of stick B's FAT16 volume, the last")


def sc_stor_fs_after(g):
    """the sticks' bytes outside their FAT16 volumes as they were made; DIR's lines by the letters"""
    ck = g.ck
    for tag, names, f in (("A", FS_A, "stick1.img"), ("B", FS_B, "stick2.img")):
        p = os.path.join(g.dir, f)
        ref = p + ".ref"
        parts = make_fs_stick(ref, names)
        x, y = open(p, "rb").read(), open(ref, "rb").read()
        os.remove(ref)
        ck["host: stick %s: the table and every partition but the FAT16 one as made" % tag] = all(
            x[s * 512:(s + z) * 512] == y[s * 512:(s + z) * 512] for n, s, z in parts if n != "FAT16") and x[:2048 * 512] == y[:2048 * 512]
        if tag == "A" and any(c.startswith("FAT16: 64 KB") for c in ck):
            for name, want in (("W1K.BIN", H.gen_data(1024, 11)), ("W64K.BIN", H.gen_data(65536, 12))):
                try:
                    got = read_part_file(p, parts[0][1], name)
                except Exception as e:
                    got = None
                    g.r.setdefault("host_errors", {})[name] = str(e)
                ck["host: the FAT16 volume: %s holds its bytes" % name] = got == want
    try:
        txt = (H.get_file(g.disk, "/RDCU/FS.TXT") or b"").decode("cp437", "replace")
    except Exception as e:
        g.r["host_error"] = str(e)
        return
    if not txt:                             # no letter was given: DIR not run
        return
    out = []
    for part in txt.split("==")[1:]:
        ls = [x.strip() for x in part.replace("\r", "").split("\n") if x.strip()]
        vol = [x for x in ls if re.search("volume in drive", x, re.I)]
        out.append([ls[0], vol[0] if vol else "", ls[-1]])
    g.ob["DIR of each letter: letter, label line, last line"] = out
    ck["DIR: a label line for each letter"] = bool(out) and all(x[1] for x in out)
    labels = [re.sub(r".*? is ", "", x[1], flags=re.I).strip().upper() for x in out]
    na = min(units_of(g), len(fs_volumes(FS_A)))
    want = fs_volumes(FS_A)[:na] + (fs_volumes(FS_B)[:min(units_of(g), 8)] if g.a.variant == "fs" else [])
    ck["DIR: each placeholder's label the file system's"] = labels == ["REALFAT" if v == "FAT16" else v for v in want]


def units_of(g):
    m = re.search(r"/R:(\d+)", g.a.switches)
    return int(m.group(1)) if m else 16 if g.a.variant == "fsboot" else 2


def make_fat12_stick(path, superfloppy):
    """A stick holding a FAT12 volume, each with a file FAT12.TXT: superfloppy False, an MBR with one
    FAT12 partition (type 01h) of 8 MB from sector 63; True, a volume of 1.44 MB with no partition
    table (its BPB in sector 0, the media byte F0h, 2 heads, 18 sectors a track, as a floppy's). The
    volume's start sector is returned."""
    import tempfile
    from pyfatfs.PyFat import PyFat
    from pyfatfs.PyFatFS import PyFatFS
    sectors = 2880 if superfloppy else 16384
    start = 0 if superfloppy else 63
    fd, tmp = tempfile.mkstemp(suffix=".img")
    os.close(fd)
    with open(tmp, "wb") as f:
        f.truncate(sectors * 512)
    pf = PyFat()
    pf.mkfs(tmp, PyFat.FAT_TYPE_FAT12, size=sectors * 512, label="RDCUFAT12")
    pf.close()
    fs = PyFatFS(tmp)
    try:
        with fs.openbin("/FAT12.TXT", "w") as f:
            f.write(b"RDCU stick: a FAT12 volume\r\n")
    finally:
        fs.close()
    with open(tmp, "rb") as f:
        vol = bytearray(f.read())
    os.remove(tmp)
    if superfloppy:
        struct.pack_into("<HHI", vol, 0x18, 18, 2, 0)
        vol[0x15] = 0xF0
        img = bytes(vol)
    else:
        struct.pack_into("<HHI", vol, 0x18, 63, 255, 63)
        mbr = bytearray(mbr_sector([(0x01, 63, sectors)]))
        img = bytes(mbr) + bytes(62 * 512) + bytes(vol)
    with open(path, "wb") as f:
        f.write(img)
    return start


BIG_TOTAL = 12582912                    # 6 GB in 512-byte sectors
BIG_P1 = (2048, 10485760 - 2048)        # FAT32, to 5 GB
BIG_P2 = (11000000, 131072)             # FAT16, 64 MB from beyond 4 GB (sector 8,388,608)
BIG_FILL = 2200000000                   # bytes of each of the two filler files


def make_big_stick(path):
    """A 6 GB stick, a sparse file: an MBR with a FAT32 partition from sector 2048 to
    5 GB (type 0Ch; 4 KB clusters, written here: two filler files of 2.2 GB, whose
    clusters are allocated and never written, then HIGH.TXT, whose cluster lies
    beyond 4 GB on the disk, and the FSInfo's next free cluster after it, so that a
    file DOS writes lands beyond 4 GB too), and a FAT16 partition of 64 MB from
    sector 11,000,000 holding HIGH16.TXT. The FAT32 volume's layout is returned."""
    from array import array
    p1s, p1n = BIG_P1
    spc, rsv, nfat = 8, 32, 2
    spf = 1
    while True:
        clusters = (p1n - rsv - nfat * spf) // spc
        if spf * 128 >= clusters + 2:
            break
        spf += 1
    data0 = rsv + nfat * spf             # the volume's first data sector
    fat = array("I", bytes(spf * 512))
    fat[0], fat[1], fat[2] = 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF
    nxt = 3
    entries = []
    high = b"RDCU 6 GB stick: HIGH.TXT, in a cluster beyond 4 GB on the disk\r\n"
    for name, size in (("FILL1   BIN", BIG_FILL), ("FILL2   BIN", BIG_FILL), ("HIGH    TXT", len(high))):
        n = (size + spc * 512 - 1) // (spc * 512)
        fat[nxt:nxt + n - 1] = array("I", range(nxt + 1, nxt + n))
        fat[nxt + n - 1] = 0x0FFFFFFF
        entries.append((name, nxt, size))
        nxt += n
    high_cl = entries[-1][1]
    bs = bytearray(512)
    bs[0:3] = b"\xEB\x58\x90"
    bs[3:11] = b"MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", bs, 11, 512, spc, rsv, nfat, 0, 0, 0xF8, 0, 63, 255, p1s, p1n)
    struct.pack_into("<IHHIHH", bs, 36, spf, 0, 0, 2, 1, 6)
    bs[64], bs[66] = 0x80, 0x29
    struct.pack_into("<I", bs, 67, 0x52444355)
    bs[71:82] = b"RDCUBIG32  "
    bs[82:90] = b"FAT32   "
    bs[510], bs[511] = 0x55, 0xAA
    fsi = bytearray(512)
    struct.pack_into("<I", fsi, 0, 0x41615252)
    struct.pack_into("<III", fsi, 484, 0x61417272, clusters - (nxt - 2), nxt)
    struct.pack_into("<I", fsi, 508, 0xAA550000)
    root = bytearray(spc * 512)
    root[0:11] = b"RDCUBIG32  "
    root[11] = 0x08
    for i, (name, cl, size) in enumerate(entries):
        e = 32 * (i + 1)
        root[e:e + 11] = name.encode("ascii")
        root[e + 11] = 0x20
        struct.pack_into("<HHHHHHHI", root, e + 14, 0, 0x5A21, 0x5A21, cl >> 16, 0, 0x5A21, cl & 0xFFFF, size)
    f = sparse_file(path, BIG_TOTAL * 512)
    try:
        def put(sector, data):
            f.seek(sector * 512)
            f.write(data)
        put(0, mbr_sector([(0x0C, p1s, p1n), (0x06, BIG_P2[0], BIG_P2[1])]))
        put(p1s, bytes(bs))
        put(p1s + 1, bytes(fsi))
        put(p1s + 6, bytes(bs))
        put(p1s + 7, bytes(fsi))
        for k in range(nfat):
            put(p1s + rsv + k * spf, fat.tobytes())
        put(p1s + data0, bytes(root))
        put(p1s + data0 + (high_cl - 2) * spc, high)
        put(BIG_P2[0], fat16_part(BIG_P2[1], BIG_P2[0], "RDCUHIGH16", {"HIGH16.TXT": b"RDCU 6 GB stick: the FAT16 volume beyond 4 GB\r\n"}))
    finally:
        f.close()
    return {"spc": spc, "rsv": rsv, "spf": spf, "data0": data0, "high_cluster": high_cl, "next_free": nxt,
            "high_sector": p1s + data0 + (high_cl - 2) * spc}


# a disk over 2 TB (design record 0063): 2^32 sectors of 512 bytes are 2 TB
TB2 = 1 << 32
TB3_TOTAL = 3 * (1 << 31)               # 3 TB


def make_fat32_at(put, start, size, label, name, text, edge=0):
    """a FAT32 volume of size sectors at sector start, written by put(sector, bytes), with one file;
    with edge, a filler file (allocated, never written) holds every cluster before the one that lies
    32 KB before sector edge, so that what DOS writes next goes across it. Clusters of 4 KB; MS-DOS takes a volume of fewer than 65,525 clusters for a FAT16 one,
    so size is 512 MB or more."""
    from array import array
    spc, rsv, nfat = 8, 32, 2
    spf = 1
    while spf * 128 < (size - rsv - nfat * spf) // spc + 2:
        spf += 1
    rsv += -(start + rsv + nfat * spf) % 8      # the data on a 4 KB boundary of the disk
    data0 = rsv + nfat * spf
    clusters = (size - data0) // spc
    fat = array("I", bytes(spf * 512))
    fat[0], fat[1], fat[2], fat[3] = 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF, 0x0FFFFFFF
    entries, nxt = [(name, 3, len(text))], 4
    if edge:
        end = 2 + (edge - 64 - start - data0) // spc
        fat[4:end - 1] = array("I", range(5, end))
        fat[end - 1] = 0x0FFFFFFF
        entries.append(("FILL    BIN", 4, (end - 4) * spc * 512))
        nxt = end
    bs = bytearray(512)
    bs[0:11] = b"\xEB\x58\x90MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", bs, 11, 512, spc, rsv, nfat, 0, 0, 0xF8, 0, 63, 255, start & 0xFFFFFFFF, size)
    struct.pack_into("<IHHIHH", bs, 36, spf, 0, 0, 2, 1, 6)
    bs[64], bs[66] = 0x80, 0x29
    struct.pack_into("<I", bs, 67, start >> 11)
    bs[71:90] = label.ljust(11).encode("ascii") + b"FAT32   "
    bs[510], bs[511] = 0x55, 0xAA
    fsi = bytearray(512)
    struct.pack_into("<I", fsi, 0, 0x41615252)
    struct.pack_into("<III", fsi, 484, 0x61417272, clusters + 2 - nxt, nxt)
    struct.pack_into("<I", fsi, 508, 0xAA550000)
    root = bytearray(spc * 512)
    root[0:12] = label.ljust(11).encode("ascii") + b"\x08"
    for i, (n, cl, sz) in enumerate(entries, 1):
        root[32 * i:32 * i + 12] = n.encode("ascii") + b"\x20"
        struct.pack_into("<HHHHHHHI", root, 32 * i + 14, 0, 0x5A21, 0x5A21, cl >> 16, 0, 0x5A21, cl & 0xFFFF, sz)
    for at in (0, 6):
        put(start + at, bytes(bs))
        put(start + at + 1, bytes(fsi))
    for k in range(nfat):
        put(start + rsv + k * spf, fat.tobytes())
    put(start + data0, bytes(root))
    put(start + data0 + spc, text)


def make_tb3(path, kind):
    """A disk of 3 TB, a sparse file, with four volumes: LOW, FAT32 in the first 2 TB; EDGE, FAT32
    across their end, its next free cluster 32 KB before it; HIGH16, FAT16 behind it; LAST, FAT32
    up to the disk's last sectors. kind tb3: in a GPT; tb34k: in a GPT of a disk of 4,096-byte
    blocks; tb3m: an MBR's primary partition and three logical drives (no LAST, but HIGH32 behind
    HIGH16). The volumes: name, start, sectors, FAT32."""
    import zlib
    b = 8 if kind == "tb34k" else 1
    ext = TB2 - 2000000
    if kind == "tb3m":
        vols = [("LOW", 2048, 1048576, 1), ("EDGE", ext + 2048, 4194304, 1), ("HIGH16", ext + 4202496, 131072, 0),
                ("HIGH32", ext + 4341760, 1048576, 1)]
    else:
        vols = [("LOW", 2048, 1048576, 1), ("EDGE", TB2 - 4194304, 8388608, 1), ("HIGH16", TB2 + 6291456, 131072, 0),
                ("LAST", TB3_TOTAL - 2048 - 1048576, 1048576, 1)]
    f = sparse_file(path, TB3_TOTAL * 512)
    try:
        def put(sector, data):
            f.seek(sector * 512)
            f.write(data)
        for name, start, size, big in vols:
            text = ("RDCU 3 TB disk: the volume %s\r\n" % name).encode("ascii")
            if big:
                make_fat32_at(put, start, size, "RDCU" + name, name.ljust(8) + "TXT", text, TB2 if name == "EDGE" else 0)
            else:
                put(start, fat16_part(size, start & 0xFFFFFFFF, "RDCU" + name, {name + ".TXT": text}))
        if kind == "tb3m":
            put(0, mbr_sector([(0x0C, vols[0][1], vols[0][2]), (0x0F, ext, 5500000)]))
            ebr = [v[1] - 2048 for v in vols[1:]]
            for i, (name, start, size, big) in enumerate(vols[1:]):
                e = [(0x0C if big else 0x06, 2048, size)]
                if i + 1 < len(ebr):
                    e.append((0x05, ebr[i + 1] - ext, vols[i + 2][2] + 2048))
                put(ebr[i], mbr_sector(e))
            return vols
        total = TB3_TOTAL // b              # from here in the disk's blocks
        n = 128 * 128 // (512 * b)
        ents = bytearray(128 * 128)
        for i, (name, start, size, big) in enumerate(vols):
            ents[128 * i:128 * i + 32] = GUID_BASIC + hashlib.md5(name.encode("ascii")).digest()
            struct.pack_into("<QQQ", ents, 128 * i + 32, start // b, (start + size) // b - 1, 0)
        ecrc = zlib.crc32(ents) & 0xFFFFFFFF

        def header(cur, other, entlba):
            h = bytearray(512)
            struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0, b"EFI PART", 0x00010000, 92, 0, 0, cur, other, 2 + n, total - 2 - n,
                             hashlib.md5(b"rdcu 3 tb disk").digest(), entlba, 128, 128, ecrc)
            struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:92])) & 0xFFFFFFFF)
            return bytes(h)

        put(0, mbr_sector([(0xEE, 1, min(total - 1, 0xFFFFFFFF))]))
        for at, data in ((1, header(1, total - 1, 2)), (2, ents), (total - 1 - n, ents), (total - 1, header(total - 1, 1, total - 1 - n))):
            put(at * b, bytes(data))
    finally:
        f.close()
    return vols


def make_past_stick(path):
    """A stick of 64 MB with another disk's partition table: a FAT16 partition that is there, one
    that starts on the stick with nothing written in it and runs past its end, and one past it."""
    total = 64 * 2048
    f = sparse_file(path, total * 512)
    try:
        f.write(mbr_sector([(0x06, 2048, 65536), (0x06, 80000, 4000000), (0x0C, 5000000, 8000000)]))
        f.seek(2048 * 512)
        f.write(fat16_part(65536, 2048, "RDCUHERE", {"HERE.TXT": b"RDCU stick: the volume that is there\r\n"}))
    finally:
        f.close()
    return 2048


def fat32_file(path, start, name):
    """a file of the FAT32 volume at sector start, from the root directory, by its
    8.3 name ("W64K    BIN"): (its bytes, its first cluster, its first sector on the
    disk), or None"""
    with open(path, "rb") as f:
        f.seek(start * 512)
        bs = f.read(512)
        spc, rsv, nfat = bs[13], struct.unpack_from("<H", bs, 14)[0], bs[16]
        spf, rootcl = struct.unpack_from("<I", bs, 36)[0], struct.unpack_from("<I", bs, 44)[0]
        data0 = start + rsv + nfat * spf

        def entry(cl):
            f.seek((start + rsv) * 512 + cl * 4)
            return struct.unpack("<I", f.read(4))[0] & 0x0FFFFFFF

        def clusters(cl):
            out = []
            while 2 <= cl < 0x0FFFFFF7 and len(out) < 1 << 20:
                out.append(cl)
                cl = entry(cl)
            return out

        def read(cl):
            f.seek((data0 + (cl - 2) * spc) * 512)
            return f.read(spc * 512)

        rootd = b"".join(read(c) for c in clusters(rootcl))
        for i in range(0, len(rootd), 32):
            e = rootd[i:i + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] == 0x0F or e[0:11] != name.encode("ascii"):
                continue
            cl = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]
            size = struct.unpack_from("<I", e, 28)[0]
            data = b"".join(read(c) for c in clusters(cl))[:size]
            return data, cl, data0 + (cl - 2) * spc
    return None


def trace_text(g):
    """QEMU's trace file so far (the keyboard controller's and any --trace events)"""
    try:
        with open(os.path.join(g.dir, "kbc.trace"), "r", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def stor_copy(g, L, tag, over=""):
    """1 KB and 64 KB copied to drive L, the 64 KB compared there by FC /B"""
    P = None
    g.cmd(P, "COPY%s C:\\RDCU\\F1K.BIN %s:\\W1K.BIN" % (over, L), ["copied|=>>"], "%s: 1 KB written to %s:" % (tag, L))
    g.cmd(P, "COPY%s C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % (over, L), ["copied|=>>"], "%s: 64 KB written to %s:" % (tag, L))
    g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % L, ["no differences"], "%s: 64 KB compared on %s:" % (tag, L), 120)


def sc_stor_new(g, ctl, pa, pb):
    """the variants 4k, gpt, big and eject of sc_stor (design record 0002, section
    4.25; roadmap tasks 3.3 and 3.4)"""
    a, ck, ob = g.a, g.ck, g.ob
    P = None
    s1 = os.path.join(g.dir, "stick1.img")
    fat32 = a.system in H.FAT32_DOS
    props = {}
    if a.variant in ("fs", "fsboot"):
        s2 = os.path.join(g.dir, "stick2.img")
        make_fs_stick(s1, FS_A)
        make_fs_stick(s2, FS_B)
        ex = ["-drive", "if=none,id=sd1,format=raw,file=%s" % s1, "-drive", "if=none,id=sd2,format=raw,file=%s" % s2]
        if a.variant == "fsboot":
            g.start(ctl + ["usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s" % pa], extra=ex[:4])
        else:
            g.start(ctl, extra=ex)
        if not g.boot():
            return
        sc_stor_fs(g, pa, pb)
        e9 = g.log()
        ck["no breach of the waits"] = "served inline" not in e9
        g.r["blk_lines"] = [ln.strip() for ln in e9.split("\n") if "dos: blk:" in ln][-60:]
        return g.ending()
    if a.variant == "4k":
        g.r["start512"] = make_4k_stick(s1, 64, {"FOURK.TXT": b"RDCU stick: 4 KB blocks\r\n"})
        props = {"logical_block_size": 4096, "physical_block_size": 4096}
    elif a.variant == "gpt":
        g.r["partitions"] = make_gpt_stick(s1, 128)
    elif a.variant == "big":
        g.r["big"] = make_big_stick(s1)
    elif a.variant in ("tb3", "tb3m", "tb34k"):
        g.r["tb3"] = make_tb3(s1, a.variant)
        with open(s1, "rb") as f:
            g.r["tb3_head"] = hashlib.sha256(f.read(2048 * 512)).hexdigest()
        if a.variant == "tb34k":
            props = {"logical_block_size": 4096, "physical_block_size": 4096}
    elif a.variant == "past":
        g.r["past"] = make_past_stick(s1)
    elif a.variant in ("fat12", "fat12sf"):
        g.r["fat12start"] = make_fat12_stick(s1, a.variant == "fat12sf")
    else:
        H.make_vol(s1, 32, False, {"FIRST.TXT": b"RDCU stick: the first\r\n"},
                   "RDCUFLUSH" if a.variant == "flush" else "RDCUEJECT")
        if a.removable:
            props = {"removable": True}
        a.trace.append("scsi_req_parsed")
    if a.at_start:
        ctl = ctl + [",".join(["usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s" % pa] +
                              ["%s=%s" % (k, v) for k, v in props.items()])]
    g.start(ctl, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1])
    if not g.boot():
        return
    n0 = 0 if a.at_start else len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", g.log()))
    args = dict(driver="usb-storage", id="st1", drive="sd1", bus="hc0.0", port=pa)
    args.update(props)
    if not a.at_start:
        g.q.cmd("device_add", **args)
    t0 = time.time()
    while time.time() - t0 < 60 and len(letters_since(g, n0)) < {"gpt": 2, "big": 2, "tb3": 4, "tb3m": 4, "tb34k": 4}.get(a.variant, 1):
        time.sleep(0.5)
    time.sleep(3)
    ls = letters_at_start(g) if a.at_start else letters_since(g, n0)
    e9 = g.log()
    ob["letters given"] = ls
    ob["the stick's lines"] = [ln.strip() for ln in e9.split("\n") if re.search(r"dos: blk: (slot|disk)|blocks of", ln)][-8:]
    if a.variant == "4k":
        ck["the stick of 4 KB blocks registered as such"] = bool(re.search(r"sectors of 4096 bytes", e9))
        ck["one letter"] = len(ls) == 1
        if not ls:
            return
        L = ls[0]
        g.cmd(P, "DIR %s:" % L, ["FOURK    TXT|fourk.txt"], "DIR of the 4K stick")
        g.cmd(P, "TYPE %s:\\FOURK.TXT" % L, ["4 KB blocks"], "a file read from the 4K stick")
        stor_copy(g, L, "4K")
        g.cmd(P, "CHKDSK %s:" % L, ["bytes|total"], "CHKDSK of the 4K stick", 180)
        ob["CHKDSK of the 4K stick"] = [r for r in txt_of(g, "CHKDSK of the 4K stick") if r.strip()][-8:]
    elif a.variant in ("tb3", "tb3m", "tb34k"):
        vols = g.r["tb3"]
        ck["four volumes, four letters"] = len(ls) == 4 and len(set(ls)) == 4
        if a.at_start:
            ob["the start's screen"] = [r for r in txt_of(g, "boot") if r.strip()][-12:]
        if len(ls) < 4:
            return
        for L, (name, start, size, big) in zip(ls, vols):
            if big and not fat32:
                g.cmd(P, "DIR %s:" % L, ["FAT32"], "DIR of %s: the placeholder" % name)
                continue
            g.cmd(P, "DIR %s:" % L, ["%s TXT|%s.txt" % (name.ljust(8), name.lower())], "DIR of %s" % name, 180)
            g.cmd(P, "TYPE %s:\\%s.TXT" % (L, name), ["the volume %s" % name], "a file read from %s" % name)
            stor_copy(g, L, name)
        g.r["tb3_done"] = True
        if a.wincmd:                            # the same volumes in a DOS box of Windows
            if not windows_box(g):
                return
            for L, (name, start, size, big) in zip(ls, vols):
                if not big or fat32:
                    g.cmd(P, "COPY C:\\RDCU\\F64K.BIN %s:\\WIN64K.BIN" % L, ["copied|=>>"], "in Windows, %s: 64 KB written" % name)
                    g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\WIN64K.BIN" % L, ["no differences"], "in Windows, %s: compared" % name, 120)
            if not windows_left(g):
                return
            time.sleep(8)
            for L, (name, start, size, big) in zip(ls, vols):
                if not big or fat32:
                    g.cmd(P, "FC /B %s:\\W64K.BIN %s:\\WIN64K.BIN" % (L, L), ["no differences"], "after Windows, %s: compared" % name, 120)
            g.r["win_done"] = True
    elif a.variant == "past":
        ck["one letter: the partition that is there"] = len(ls) == 1
        ck["the driver's log names two partitions past the end"] = len(set(re.findall(r"partition at sector (\w+) past the disk's end: no drive letter", e9))) == 2
        if a.at_start:
            rows = [r for r in txt_of(g, "boot") if r.strip()]
            ob["the start's screen"] = rows[-12:]
            ck["the start says that two partitions get no letter"] = any(re.search(r": 2 partition\(s\) past its end get no", r) for r in rows)
        if not ls:
            return
        g.cmd(P, "DIR %s:" % ls[0], ["HERE     TXT|here.txt"], "DIR of the partition that is there")
        stor_copy(g, ls[0], "past")
    elif a.variant == "gpt":
        ck["two letters: the FAT16 and the FAT32 entries, none for the reserved partition"] = len(ls) == 2
        if len(ls) < 2:
            return
        L16, L32 = ls[0], ls[1]
        g.cmd(P, "DIR %s:" % L16, ["FAT16    TXT|fat16.txt"], "DIR of the GPT stick's FAT16 partition")
        stor_copy(g, L16, "GPT FAT16")
        g.cmd(P, "CHKDSK %s:" % L16, ["bytes|total"], "CHKDSK of the GPT stick's FAT16 partition", 180)
        if fat32:
            g.cmd(P, "DIR %s:" % L32, ["FAT32    TXT|fat32.txt"], "DIR of the GPT stick's FAT32 partition")
            stor_copy(g, L32, "GPT FAT32")
        else:
            g.cmd(P, "DIR %s:" % L32, ["FAT32"], "DIR of the GPT stick's FAT32 partition: the placeholder")
    elif a.variant in ("fat12", "fat12sf"):
        ck["one letter"] = len(ls) == 1
        if not ls:
            return
        L = ls[0]
        g.cmd(P, "DIR %s:" % L, ["FAT12    TXT|fat12.txt"], "DIR of the FAT12 stick")
        g.cmd(P, "TYPE %s:\\FAT12.TXT" % L, ["a FAT12 volume"], "a file read from the FAT12 stick")
        stor_copy(g, L, "FAT12")
        g.cmd(P, "CHKDSK %s:" % L, ["bytes|total"], "CHKDSK of the FAT12 stick", 180)
        ob["CHKDSK of the FAT12 stick"] = [r for r in txt_of(g, "CHKDSK of the FAT12 stick") if r.strip()][-8:]
    elif a.variant == "flush":
        sc_stor_flush(g, ls)
    elif a.variant == "big":
        ck["two letters: the FAT32 volume and the FAT16 volume beyond 4 GB"] = len(ls) == 2
        if len(ls) < 2:
            return
        L32, L16 = ls[0], ls[1]
        g.cmd(P, "DIR %s:" % L16, ["HIGH16   TXT|high16.txt"], "DIR of the FAT16 volume beyond 4 GB")
        g.cmd(P, "TYPE %s:\\HIGH16.TXT" % L16, ["beyond 4 GB"], "a file read from the FAT16 volume beyond 4 GB")
        stor_copy(g, L16, "high FAT16")
        g.cmd(P, "CHKDSK %s:" % L16, ["bytes|total"], "CHKDSK of the FAT16 volume beyond 4 GB", 180)
        if fat32:
            g.cmd(P, "DIR %s:" % L32, ["HIGH     TXT|high.txt"], "DIR of the 5 GB FAT32 volume", 120)
            ob["DIR of the 5 GB FAT32 volume"] = [r for r in txt_of(g, "DIR of the 5 GB FAT32 volume") if r.strip()][-8:]
            g.cmd(P, "TYPE %s:\\HIGH.TXT" % L32, ["beyond 4 GB"], "HIGH.TXT read from beyond 4 GB")
            stor_copy(g, L32, "5 GB FAT32")
            g.cmd(P, "CHKDSK %s:" % L32, ["bytes|total"], "CHKDSK of the 5 GB FAT32 volume", 600)
            ob["CHKDSK of the 5 GB FAT32 volume"] = [r for r in txt_of(g, "CHKDSK of the 5 GB FAT32 volume") if r.strip()][-10:]
        else:
            g.cmd(P, "DIR %s:" % L32, ["FAT32"], "DIR of the FAT32 volume: the placeholder")
    else:
        ck["one letter"] = len(ls) == 1
        if not ls:
            return
        L = ls[0]
        stor_copy(g, L, "eject")
        w0 = len(re.findall(r"scsi_req_parsed .*command 42 ", trace_text(g)))
        s0 = len(re.findall(r"scsi_req_parsed .*command 53 ", trace_text(g)))
        # section 4.29 (question 262): PREVENT ALLOW MEDIUM REMOVAL (1Eh) and START STOP UNIT (1Bh)
        a0 = len(re.findall(r"scsi_req_parsed .*command 30 ", trace_text(g)))
        l0 = len(re.findall(r"scsi_req_parsed .*command 27 ", trace_text(g)))
        g.cmd(P, "C:\\RDCU\\EJT %s" % L, ["EJT OK"], "DOS's eject call on %s:" % L, 120)
        ob["DOS's eject call: the screen"] = [r for r in txt_of(g, "DOS's eject call on %s:" % L) if r.strip()][-3:]
        time.sleep(3)
        e9 = g.log()
        tr = trace_text(g)
        ob["the eject's lines"] = [ln.strip() for ln in e9.split("\n") if re.search(r"eject call|flushed|stopped|ready for removal|disk is gone|removed", ln)][-10:]
        ck["the device flushed its cache, then was stopped"] = "can be removed" in e9 and "flushed its cache" in e9
        ob["SYNCHRONIZE CACHE commands seen by QEMU's device, before and after the call"] = [s0, len(re.findall(r"scsi_req_parsed .*command 53 ", tr))]
        ob["WRITE(10) commands seen by QEMU's device before the call"] = w0
        ck["QEMU's device received SYNCHRONIZE CACHE"] = len(re.findall(r"scsi_req_parsed .*command 53 ", tr)) > s0
        na = len(re.findall(r"scsi_req_parsed .*command 30 ", tr)) - a0
        nl = len(re.findall(r"scsi_req_parsed .*command 27 ", tr)) - l0
        ob["PREVENT ALLOW MEDIUM REMOVAL and START STOP UNIT commands seen by QEMU's device in the call"] = [na, nl]
        ck["QEMU's device received PREVENT ALLOW MEDIUM REMOVAL"] = na == 1
        if a.removable:
            ck["QEMU's device received START STOP UNIT (a removable medium)"] = nl == 1
        else:
            ck["QEMU's device received no START STOP UNIT (no removable medium)"] = nl == 0
        syncs = [m.start() for m in re.finditer(r"scsi_req_parsed .*command 53 ", tr)]
        allows = [m.start() for m in re.finditer(r"scsi_req_parsed .*command 30 ", tr)]
        ck["the removal sent after the last flush"] = bool(syncs and allows and allows[-1] > syncs[-1])
        ck["the slot removed safely (the core's UsbScsiRemove)"] = "removed safely" in e9
        kind, rows = dir_kind(g, P, L, "DIR of the letter after the eject call")
        ob["DIR of the letter after the eject call"] = [kind, rows]
        ck["the letter empty after the eject call"] = kind in ("invalid", "critical")
        g.q.cmd("device_del", id="st1")
        time.sleep(4)
        try:
            got1, got64 = H.get_vol(s1, "W1K.BIN"), H.get_vol(s1, "W64K.BIN")
        except Exception as e:
            got1 = got64 = None
            g.r["host_error"] = str(e)
        ck["host, at the removal: the 1 KB file holds its bytes"] = got1 == H.gen_data(1024, 11)
        ck["host, at the removal: the 64 KB file holds its bytes"] = got64 == H.gen_data(65536, 12)
        try:
            g.hmp("drive_add 0 if=none,id=sd1b,format=raw,file=%s" % s1)
        except RuntimeError:
            pass
        lb = plug_stick(g, "st1b", "sd1b", pb)
        ob["plugged in again: letters"] = lb
        ck["plugged in again: a letter"] = len(lb) == 1
        if lb:
            g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % lb[0], ["no differences"], "plugged in again: 64 KB compared", 120)
    e9 = g.log()
    ck["no breach of the waits"] = "served inline" not in e9
    g.r["blk_lines"] = [ln.strip() for ln in e9.split("\n") if "dos: blk:" in ln][-30:]
    g.ending()


def tb3_after(g, s1, fat32, part_files, files):
    """the 3 TB disk on the host: each file whole at the place its volume says, EDGE's across 2 TB,
    and nothing written at the places of the first 2 TB that a sector number cut to 32 bits names"""
    ck, ob = g.ck, g.ob
    low = 2048 + 1048576                        # the first volume's end: up to EDGE all is zero
    with open(s1, "rb") as f:
        for name, start, size, big in g.r["tb3"]:
            at = []
            if not big:
                part_files(start, "the volume " + name)
                at.append((start, 2048))
            elif fat32:
                for fn, want in files:
                    key = "host: %s: %s" % (name, fn.replace(" ", ""))
                    try:
                        got = fat32_file(s1, start, fn)
                    except Exception as e:
                        got = None
                        g.r.setdefault("host_errors", {})[key] = str(e)
                    ck[key + " holds its bytes"] = got is not None and got[0] == want
                    if got is None:
                        continue
                    ob[key + ": first cluster and sector"] = [got[1], got[2]]
                    at.append((got[2], len(want) // 512))
                    if name == "EDGE" and len(want) > 4096:
                        ck[key + " lies across 2 TB"] = got[2] < TB2 < got[2] + len(want) // 512
            for sector, n in at:
                for w in range(max(sector, TB2 + low), sector + n):
                    f.seek((w - TB2) * 512)
                    if f.read(512).strip(b"\0"):
                        ck["host: nothing written at a sector number cut to 32 bits"] = False
                        ob["written at"] = w - TB2
                        return
    # the part of EDGE's file just behind 2 TB would fall on the disk's first sectors: behind the
    # tables, up to the first volume, all is still zero, and the table is still one
    with open(s1, "rb") as f:
        head = f.read(2048 * 512)
    ck["host: the disk's tables and all up to the first volume as they were"] = hashlib.sha256(head).hexdigest() == g.r["tb3_head"]
    ck["host: nothing written at a sector number cut to 32 bits"] = True


def sync_count(g):
    return len(re.findall(r"scsi_req_parsed .*command 53 ", trace_text(g)))


def sc_stor_flush(g, ls):
    """the variant flush of sc_stor (design record 0002, section 4.28; question 201):
    files written to the stick, then an APM suspend (APMCALL S, SeaBIOS's APM, which
    suspends nothing) and Windows' two broadcasts for 386 enhanced mode (WINSIM):
    before each stop the driver's flush line and SYNCHRONIZE CACHE at QEMU's device,
    and after each start the stick's files compared again"""
    ck, ob = g.ck, g.ob
    P = None
    ck["one letter"] = len(ls) == 1
    if not ls:
        return
    L = ls[0]
    stor_copy(g, L, "flush")
    for tag, prog, done in (("APM suspend", "APMCALL S", "APM END"), ("Windows' broadcasts", "WINSIM", "SIM END")):
        s0, n0 = sync_count(g), len(re.findall(r"before the stop: \d+ disk", g.log()))
        e0 = len(g.log())
        g.cmd(P, "C:\\RDCU\\" + prog, [done], "%s: %s" % (tag, prog), 120)
        time.sleep(6)
        e9 = g.log()[e0:]
        lines = [ln.strip() for ln in e9.split("\n")
                 if re.search(r"flushed|flush its cache|before the stop|apm: (stop|start) \d|controllers to be stopped", ln)]
        ob["%s: the driver's lines" % tag] = lines[:12]
        ob["%s: the screen" % tag] = [r for r in txt_of(g, "%s: %s" % (tag, prog)) if r.strip()][-3:]
        ob["%s: SYNCHRONIZE CACHE commands seen by QEMU's device, before and after" % tag] = [s0, sync_count(g)]
        m = re.search(r"before the stop: 1 disk\(s\) flushed, 0 not", e9)
        ck["%s: the stick's cache flushed before the stop" % tag] = (
            m is not None and 0 <= m.start() < e9.find("controllers to be stopped"))
        ck["%s: one flush line a stop" % tag] = len(re.findall(r"before the stop: \d+ disk", g.log())) == n0 + 1
        ck["%s: QEMU's device received SYNCHRONIZE CACHE" % tag] = sync_count(g) > s0
        ck["%s: started again" % tag] = bool(re.search(r"apm: start \d+:", e9))
        g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\W64K.BIN" % L, ["no differences"],
              "%s: 64 KB compared after the start" % tag, 120)
    s1 = os.path.join(g.dir, "stick1.img")
    try:
        got1, got64 = H.get_vol(s1, "W1K.BIN"), H.get_vol(s1, "W64K.BIN")
    except Exception as e:
        got1 = got64 = None
        g.r["host_error"] = str(e)
    ck["host, QEMU running: the 1 KB file holds its bytes"] = got1 == H.gen_data(1024, 11)
    ck["host, QEMU running: the 64 KB file holds its bytes"] = got64 == H.gen_data(65536, 12)


def sc_stor_new_after(g):
    a, ck = g.a, g.ck
    if a.variant in ("fs", "fsboot"):
        return sc_stor_fs_after(g)
    s1 = os.path.join(g.dir, "stick1.img")
    want1, want64 = H.gen_data(1024, 11), H.gen_data(65536, 12)
    fat32 = a.system in H.FAT32_DOS

    def part_files(start, tag):
        for name, want in (("W1K.BIN", want1), ("W64K.BIN", want64)):
            try:
                got = read_part_file(s1, start, name)
            except Exception as e:
                got = None
                g.r.setdefault("host_errors", {})[tag + name] = str(e)
            ck["host: %s: %s holds its bytes" % (tag, name)] = got == want

    if a.variant == "past" and "past" in g.r:
        part_files(g.r["past"], "the partition that is there")
    if g.r.get("win_done"):
        for name, start, size, big in g.r["tb3"]:
            if not big or fat32:
                got = read_part_file(s1, start, "WIN64K.BIN") if not big else (fat32_file(s1, start, "WIN64K  BIN") or [None])[0]
                ck["host: the volume %s: the file Windows wrote holds its bytes" % name] = got == want64
    if g.r.get("tb3_done"):
        tb3_after(g, s1, fat32, part_files, (("W1K     BIN", want1), ("W64K    BIN", want64)))
    if a.variant == "4k" and "start512" in g.r:
        part_files(g.r["start512"], "the 4K stick")
    if a.variant in ("fat12", "fat12sf") and "fat12start" in g.r:
        part_files(g.r["fat12start"], "the FAT12 volume")
    if a.variant == "gpt" and "partitions" in g.r:
        part_files(g.r["partitions"]["fat16"][0], "the GPT FAT16 partition")
        if fat32:
            part_files(g.r["partitions"]["fat32"][0], "the GPT FAT32 partition")
    if a.variant == "big" and "big" in g.r:
        part_files(BIG_P2[0], "the FAT16 volume beyond 4 GB")
        if fat32:
            for name, want in (("W1K     BIN", want1), ("W64K    BIN", want64)):
                try:
                    got = fat32_file(s1, BIG_P1[0], name)
                except Exception as e:
                    got = None
                    g.r.setdefault("host_errors", {})[name] = str(e)
                ck["host: the 5 GB volume: %s holds its bytes" % name.replace(" ", "")] = got is not None and got[0] == want
                if got is not None:
                    g.ob["host: the 5 GB volume: %s's first cluster and sector" % name.replace(" ", "")] = [got[1], got[2]]
                    ck["host: the 5 GB volume: %s written beyond 4 GB on the disk" % name.replace(" ", "")] = got[2] >= 8388608


def sc_stor_after(g):
    a, ck = g.a, g.ck
    if a.variant in NEWV:
        return sc_stor_new_after(g)
    s1 = os.path.join(g.dir, "stick1.img")
    if a.variant == "ext" and "partitions" in g.r:
        want = H.gen_data(1024, 11)
        for key, name in (("primary", "WPY.BIN"), ("logical1", "WL1.BIN"), ("logical2", "WL2.BIN")):
            try:
                got = read_part_file(s1, g.r["partitions"][key][0], name)
            except Exception as e:
                got = None
                g.r.setdefault("host_errors", {})[key] = str(e)
            ck["host: the file written to the %s partition holds its bytes" % key] = got == want
    if a.variant == "ro":
        try:
            got = H.get_vol(s1, "W.BIN")
        except Exception as e:
            got = "error"
            g.r["host_error"] = str(e)
        ck["host: nothing was written to the read-only stick"] = got is None


def fd_drive(g, rules, done, label, timeout=240):
    """a DOS program that asks questions, answered by what the screen holds: rules is a list of
    (pattern, keys) tried in order on each fresh screen (keys: text for g.type, or a tuple of key
    names for g.press); a screen is answered once until it changes; ends when done (a pattern)
    is on the screen. Every answered screen is kept as a shot. The last screen's text is
    returned, or None at the timeout."""
    t0 = time.time()
    last = None
    n = 0
    spent = set()                           # typed answers once each: what was typed stays on the screen
    while time.time() - t0 < timeout:
        txt = g.text()
        joined = "\n".join(txt)
        if re.search(done, joined, re.I):
            return g.shot(label + " done")
        if g.proc.poll() is not None:
            return None
        if joined != last:
            for pat, keys in rules:
                if re.search(pat, joined, re.I) and not (isinstance(keys, str) and pat in spent):
                    spent.add(pat)
                    n += 1
                    g.shot("%s %d" % (label, n))
                    if isinstance(keys, tuple):
                        g.press(None, *keys, hold=0.3)
                    else:
                        g.type(None, keys)
                    last = None
                    time.sleep(1.5)
                    break
            else:
                last = joined
        time.sleep(0.5)
    g.shot(label + " timeout")
    return None


def sc_fdisk(g):
    """FDISK on USB sticks the BIOS numbered at boot (roadmap task 3.3; design record 0002, section
    4.5): a stick with a FAT16 partition and a blank stick are both attached at boot, so that
    SeaBIOS numbers them 81h and 82h and the driver serves their INT 13h calls after the take-over.
    FDISK shows the drives, the first stick's partition, makes a primary partition on the blank
    stick (the whole disk, active) and restarts the machine; after the restart the driver has the
    two BIOS disks again, FORMAT makes the new partition a volume, files are written to it and
    compared, CHKDSK, and the partition table FDISK wrote and the files are read on the host."""
    a, ck, ob = g.a, g.ck, g.ob
    P = None
    g.prepare(extra={"/RDCU/F1K.BIN": H.gen_data(1024, 11), "/RDCU/F64K.BIN": H.gen_data(65536, 12)},
              driver=not a.no_driver)
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        pa, pb = "5", "6"
    else:
        ctl, ports = layout(a.hc, 2)
        pa, pb = ports
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    H.make_vol(s1, 32, False, {"FIRST.TXT": b"RDCU stick: the first\r\n"}, "RDCUFIRST")
    with open(s2, "wb") as f:
        f.truncate(64 * 1024 * 1024)
        if a.variant != "blank":                # an MBR with no partition: its signature only
            f.write(bytes(510) + bytes([0x55, 0xAA]))
    g.start(ctl + ["usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s" % pa, "usb-storage,id=st2,drive=sd2,bus=hc0.0,port=%s" % pb],
            extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1, "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    if not g.boot():
        return
    e9 = g.log()
    ob["BIOS disk lines, first boot"] = [ln.strip() for ln in e9.split("\n") if re.search(r"BIOS disk", ln)]
    ck["the BIOS numbered both sticks (three BIOS disks)"] = bool(re.search(r"\b3 BIOS disk", e9)) or a.no_driver
    # FDISK: the drives, the first stick's partition, a primary partition on the blank stick
    g.type(P, "CLS\nFDISK\n")
    txt, ok = g.wait_screen(r"Enter choice|large disk support", 60, "FDISK started")
    ck["FDISK started"] = ok
    if not ok:
        return
    if any("large disk support" in r for r in txt):
        g.type(P, "N\n")
        txt, ok = g.wait_screen(r"Enter choice", 60, "FDISK menu")
    time.sleep(4)
    txt = g.shot("FDISK menu settled")
    ob["FDISK's screen after a pause"] = [r.strip() for r in txt if r.strip()]
    if any("Unable to access" in r for r in txt):
        ob["FDISK could not access a drive"] = [r.strip() for r in txt if "Unable to access" in r]
        ck["FDISK reached every disk (no 'Unable to access')"] = False
        g.press(P, "esc")
        time.sleep(2)
        g.shot("FDISK left")
        return
    ck["FDISK reached every disk (no 'Unable to access')"] = True
    menu = [r.strip() for r in txt if r.strip()]
    ob["FDISK's menu"] = menu
    ck["FDISK offers a change of the fixed disk drive (more than one disk)"] = any("Change current fixed disk drive" in r for r in menu)
    g.type(P, "5\n")
    txt, ok = g.wait_screen(r"Fixed Disk Drive Number", 30, "FDISK drives")
    ob["FDISK's disk table"] = [r.strip() for r in txt if r.strip()]
    sizes = re.findall(r"^\s*([1-9])\s+(\d+)\b", "\n".join(txt), re.M)
    ob["FDISK's drives and sizes (Mbytes)"] = sizes
    ck["FDISK lists three fixed disks, the sticks of 32 and 64 MB among them"] = len(sizes) >= 3 and any(sz in ("31", "32") for _, sz in sizes) and any(sz in ("63", "64") for _, sz in sizes)
    g.type(P, "2\n")
    txt, ok = g.wait_screen(r"Current fixed disk drive: 2", 30, "FDISK menu again")
    g.type(P, "4\n")
    txt, ok = g.wait_screen(r"Partition +Status +Type", 30, "FDISK partition information of the first stick")
    ob["FDISK's partition information of the first stick"] = [r.strip() for r in txt if r.strip()]
    ck["FDISK shows the first stick's FAT16 partition"] = ok and any(re.search(r"FAT16|PRI DOS", r) for r in txt)
    g.press(P, "esc")
    g.wait_screen(r"Enter choice", 30, "FDISK menu third time")
    g.type(P, "5\n")
    g.wait_screen(r"Fixed Disk Drive Number", 30, "FDISK drives again")
    g.type(P, "3\n")
    g.wait_screen(r"Current fixed disk drive: 3", 30, "FDISK menu fourth time")
    g.type(P, "1\n")
    g.wait_screen(r"Create DOS Partition", 30, "FDISK create menu")
    g.type(P, "1\n")
    rules = [(r"Partition created", ("esc",)),
             (r"Press Esc to exit FDISK", ("esc",)),
             (r"maximum available size", "Y\n")]
    txt = fd_drive(g, rules, r"will now restart|must restart|Press any key", "FDISK creating", 90)
    ob["FDISK's last screen"] = [r.strip() for r in (txt or []) if r.strip()][-8:]
    ck["FDISK made the partition and asked for a restart"] = txt is not None
    if txt is None:
        return
    n = g.log().count(H.BANNER4)
    ob["FDISK's restart"] = "its own"
    if any(re.search(r"Press any key", r, re.I) for r in txt):
        g.press(P, "ret")                   # MS-DOS 6.22's FDISK restarts the machine itself
    else:
        # Free FDISK says the restart is needed and ends at the prompt: Ctrl+Alt+Del
        g.press(P, "esc")
        time.sleep(3)
        g.shot("FDISK ended")
        ob["FDISK's restart"] = "Ctrl+Alt+Del after FDISK ended"
        g.press(P, "ctrl", "alt", "delete")
    time.sleep(4)
    txt, ok = g.wait_screen(re.escape(H.MARK), 600, "boot after FDISK")
    ck["restarted after FDISK, the prompt"] = ok and g.log().count(H.BANNER4) > n
    if not ok:
        return
    time.sleep(2)
    e9 = g.log()
    e9b = e9[e9.rfind(H.BANNER4):]
    ob["BIOS disk lines, after FDISK"] = [ln.strip() for ln in e9b.split("\n") if re.search(r"BIOS disk|dos: blk", ln)]
    g.cmd(P, "DIR D:", ["FIRST    TXT"], "DIR of the first stick's drive after the restart")
    g.cmd(P, "DIR E:", [], "DIR of the new partition, not formatted")
    nf = [r for r in txt_of(g, "DIR of the new partition, not formatted") if r.strip()]
    ob["DIR of the new partition, not formatted"] = nf[-4:]
    ck.pop("DIR of the new partition, not formatted: on the screen", None)
    ck["the new partition, not formatted, is refused by DOS as an unformatted drive"] = any(re.search(r"Invalid media type|General failure|Not ready", r, re.I) for r in nf)
    g.type(P, "CLS\nFORMAT E: /U\n")
    rules = [(r"Format another|Another", "N\n"),
             (r"Volume label", "RDCUFDISK\n"),
             (r"Proceed with Format \(YES/NO\)", "YES\n"),
             (r"Proceed with Format \(Y/N\)", "Y\n")]
    txt = fd_drive(g, rules, r"total disk space|allocation units", "FORMAT of the new partition", 600)
    ob["FORMAT's last screen"] = [r.strip() for r in (txt or []) if r.strip()][-10:]
    ck["FORMAT made a volume of the new partition"] = txt is not None
    if txt is None:
        return
    time.sleep(3)
    g.cmd(P, "DIR E:", ["File not found|bytes free"], "DIR of the new volume")
    stor_copy(g, "E", "FDISK partition")
    g.cmd(P, "CHKDSK E:", ["bytes|total"], "CHKDSK of the new volume", 180)
    ob["CHKDSK of the new volume"] = [r for r in txt_of(g, "CHKDSK of the new volume") if r.strip()][-8:]
    e9 = g.log()
    ck["no breach of the waits"] = "served inline" not in e9
    g.ending()


def sc_fdisk_after(g):
    s2 = os.path.join(g.dir, "stick2.img")
    try:
        with open(s2, "rb") as f:
            mbr = f.read(512)
    except OSError:
        return
    ent = struct.unpack_from("<B3sB3sII", mbr, 446)
    g.ob["the partition table FDISK wrote: active, type, start, sectors"] = [ent[0], ent[2], ent[4], ent[5]]
    g.ck["host: FDISK's MBR has one partition of a FAT16 type"] = ent[2] in (4, 6, 14) and ent[4] > 0
    g.ck["host: its signature 55AA"] = mbr[510:512] == bytes([0x55, 0xAA])
    if ent[4] > 0:
        for name, want in (("W1K.BIN", H.gen_data(1024, 11)), ("W64K.BIN", H.gen_data(65536, 12))):
            try:
                got = read_part_file(s2, ent[4], name)
            except Exception as e:
                got = None
                g.r.setdefault("host_errors", {})[name] = str(e)
            g.ck["host: the new volume: %s holds its bytes" % name] = got == want


SMARTDRV_ASKS = r"Retry \(r\)\?"          # SMARTDRV's own box for a write of its cache that failed


def smartdrv_open(rows):
    """SMARTDRV's box is up: its frame's foot is the last line. Once closed it stays on the screen
    with other lines after it"""
    return bool(rows) and rows[-1].lstrip().startswith("\u2514") and any(re.search(SMARTDRV_ASKS, r) for r in rows)


def until_prompt(g, dev, before, command, label, cap=30, timeout=300, answer="F"):
    """the screen watched after a command was typed: each critical error counted
    and answered F, up to cap of them; (critical errors, the prompt back, the
    first critical error's rows)"""
    t0, crit, first = time.time(), 0, []
    while time.time() - t0 < timeout:
        txt = g.text()
        rows = [r for r in txt if r.strip()]
        if smartdrv_open(rows):
            g.ob["SMARTDRV's box answered r"] = g.ob.get("SMARTDRV's box answered r", 0) + 1
            crit += 1
            if crit <= 3:
                g.shot("%s SMARTDRV %d" % (label, crit))
            if crit >= cap:
                break
            g.type(dev, "r")
            time.sleep(3)
            continue
        if rows and re.search(CRIT_OPEN, rows[-1], re.I):
            crit += 1
            if crit <= 3:
                g.shot("%s critical %d" % (label, crit))
            if crit == 1:
                first = [r.rstrip() for r in rows[-3:]]
            if crit >= cap:
                break
            g.type(dev, answer)
            time.sleep(2)
            continue
        if H.command_matches(txt, before, command.lower()):
            time.sleep(3)           # still the prompt, and no critical error since
            if H.command_matches(g.text(), before, command.lower()):
                break
            continue
        if g.proc.poll() is not None:
            break
        time.sleep(0.3)
    return crit, H.command_matches(g.shot(label), before, command.lower(), label=label), first


def sc_unplugw(g):
    """A stick unplugged while a file is written to it, --unplug-after seconds
    after the copy was typed, and a stick plugged into the same port afterwards
    (design record 0002, section 4.11; roadmap question 82): by --variant, same,
    the stick itself, then read and written; other, another stick with the same
    first sector and the same identity, whose image must come out of the run
    byte for byte as it went in. The critical errors of each step are counted,
    each answered F, at most 30 a step. --copy-mb is the file's size;
    --gone-commands the number of commands typed while no stick is in the port
    (4; with 1 the stick comes back while MS-DOS still holds its buffers);
    --replug-at-error plugs the stick in at the write's first critical error,
    before it is answered, as a user who puts it back and then answers."""
    a, ck, ob = g.a, g.ck, g.ob
    big = H.gen_data(a.copy_mb * 1024 * 1024, 13)
    f64 = H.gen_data(65536, 12)
    g.prepare(extra={"/RDCU/FBIG.BIN": big, "/RDCU/F64K.BIN": f64})
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        pa = "5"
    else:
        ctl, ports = layout(a.hc, 1)
        pa = ports[0]
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    mb = a.copy_mb + 24
    H.make_vol(s1, mb, False, {"S64K.BIN": f64, "FIRST.TXT": b"RDCU stick: the first" + bytes([13, 10])}, "RDCUFIRST")
    H.make_vol(s2, mb, False, {"OTHER.TXT": b"RDCU stick: the other" + bytes([13, 10])}, "RDCUOTHER")
    with open(s2, "rb") as f:
        other0 = f.read()
    with open(s1, "rb") as f1:
        ob["the two sticks' first sectors are the same"] = f1.read(512) == other0[:512]
    g.start(ctl, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                        "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    P = None
    if not g.boot():
        return
    ls = plug_stick(g, "st1", "sd1", pa, serial="RDCU0001")
    ck["the stick gets a letter"] = len(ls) == 1
    if len(ls) != 1:
        return
    L = ls[0]
    ob["the stick's letter"] = L
    g.cmd(P, "DIR %s:" % L, ["FIRST    TXT"], "DIR of the stick before")
    if a.smartdrv:          # MS-DOS 6.22's cache, writes to the stick's drive cached too
        g.cmd(P, "C:\\DOS\\SMARTDRV %s+" % L, [], "SMARTDRV with write caching")
        g.cmd(P, "C:\\DOS\\SMARTDRV", [], "SMARTDRV's report")
        ck["SMARTDRV caches the writes of the stick's drive"] = any(
            re.match(r"\s*%s:\s+yes\s+yes" % L, r) for r in g.text())
    # the write, and the unplug during it
    g.type(P, "CLS\n")
    time.sleep(1)
    n0 = len(g.log())
    before = g.text()
    command = "COPY C:\\RDCU\\FBIG.BIN %s:\\WBIG.BIN" % L
    g.type(P, command + "\n")
    time.sleep(a.unplug_after)
    early = g.text()
    g0 = g.log().count(": the disk is gone")
    g.q.cmd("device_del", id="st1")
    ls2 = None
    if a.replug_at_error:
        # a user who plugs the stick back in when DOS reports the error, and then answers
        t0, asked = time.time(), False
        while time.time() - t0 < 120 and not asked:
            rows = [r for r in g.text() if r.strip()]
            asked = bool(rows) and bool(re.search(CRIT_OPEN, rows[-1], re.I) or smartdrv_open(rows))
            time.sleep(0.3)
        ck["the write: an error asked before the stick went back"] = asked
        g.wait_log(": the disk is gone", g0 + 1, 20)
        try:
            g.hmp("drive_add 0 if=none,id=sd1,format=raw,file=%s" % s1)
        except RuntimeError:
            pass
        n1 = len(g.log())
        if a.variant == "other":
            ls2 = plug_stick(g, "st2", "sd2", pa, serial="RDCU0001")
        else:
            ls2 = plug_stick(g, "st1b", "sd1", pa, serial="RDCU0001")
    crit, back, first = until_prompt(g, P, before, command, "the write", answer=a.answer)
    gone = g.wait_log(": the disk is gone", g0 + 1, 20)
    time.sleep(1)
    if not a.replug_at_error:
        try:
            g.hmp("drive_add 0 if=none,id=sd1,format=raw,file=%s" % s1)
        except RuntimeError:
            pass
    since = g.log()[n0:]
    ob["the write: critical errors answered " + a.answer] = crit
    ob["the write: the first critical error"] = first
    ob["the write: the copy had ended before the unplug"] = H.copied(
        H.command_output(early, before, command.lower()))
    ob["the write: the driver's failed commands"] = sorted(set(re.findall(r"slot \d+: (read|write) of \d+ at \d+", since)))
    said = "Drive %s: was changed. Some data was not written." % L
    rows = [r.rstrip() for r in g.shot("after the write")]
    ob["the write: the screen after it"] = [r for r in rows if r][-10:]
    ob["the write: the message on the screen"] = sum(said in r for r in rows)
    dropped = "write to a changed unit dropped" in g.log()[n0:]     # of the same moment as the screen
    if a.answer == "R":
        ck["the message once where a write was dropped, else never"] = \
            ob["the write: the message on the screen"] == (1 if dropped else 0)
        if a.replug_at_error:
            ck["the stick back and Retry: a write was dropped"] = dropped
    ck["the write: the stick seen gone"] = gone
    ck["the write: the critical errors end, the prompt back"] = back and crit < 30
    # DOS's buffers of the stick, written back at the next commands, the stick gone
    rounds, firsts, back2 = [], [], True
    for n in range(a.gone_commands):    # a DOS that writes them again at every command is seen here
        g.type(P, "CLS\n")
        time.sleep(1)
        before = g.text()
        command = "DIR C:\\RDCU\\RDCUDOS.SYS"
        g.type(P, command + "\n")
        c2, b2, f2 = until_prompt(g, P, before, command, "the stick gone, command %d" % (n + 1))
        rounds.append(c2)
        firsts.append(f2[-2:-1])
        back2 = back2 and b2 and c2 < 30
    ob["the stick gone, the commands typed: critical errors answered F at each"] = rounds
    ob["the stick gone: the first critical error of each command"] = firsts
    ck["the stick gone: the prompt back after each command"] = back2
    if a.gone_commands >= 4:
        ck["the stick gone: no critical error from the third command on"] = not any(rounds[2:])
    if a.gone_commands >= 4:
        g.cmd(P, "DIR C:\\RDCU\\RDCUDOS.SYS", ["RDCUDOS"], "the stick gone: DOS intact")
    # a stick in the same port: the stick itself, or another with the same first sector
    if not a.replug_at_error:
        n1 = len(g.log())
        if a.variant == "other":
            ls2 = plug_stick(g, "st2", "sd2", pa, serial="RDCU0001")
        else:
            ls2 = plug_stick(g, "st1b", "sd1", pa, serial="RDCU0001")
    ob["plugged in: the letter"] = ls2
    ck["plugged in: the same letter"] = ls2 == [L]
    if not ls2:
        return
    g.type(P, "CLS\n")
    time.sleep(1)
    before = g.text()
    command = "DIR %s:" % L
    g.type(P, command + "\n")
    crit3, back3, first3 = until_prompt(g, P, before, command, "plugged in, DIR")
    ob["plugged in, DIR: critical errors answered F"] = crit3
    ob["plugged in, DIR: the first critical error"] = first3
    ck["plugged in: the critical errors end, the prompt back"] = back3 and crit3 < 30
    name = "OTHER    TXT" if a.variant == "other" else "FIRST    TXT"
    g.cmd(P, "DIR %s:" % L, [name], "plugged in: DIR lists the stick that is there")
    if a.variant == "other":
        g.cmd(P, "TYPE %s:\\OTHER.TXT" % L, ["the other"], "the other stick: a file read")
    else:
        g.cmd(P, "COPY %s:\\S64K.BIN C:\\RDCU\\T64K.BIN" % L, ["copied|=>>"], "plugged in again: 64 KB read")
        g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN C:\\RDCU\\T64K.BIN", ["no differences"], "plugged in again: 64 KB read compared")
        g.cmd(P, "COPY C:\\RDCU\\F64K.BIN %s:\\N64K.BIN" % L, ["copied|=>>"], "plugged in again: 64 KB written")
        g.cmd(P, "FC /B C:\\RDCU\\F64K.BIN %s:\\N64K.BIN" % L, ["no differences"], "plugged in again: 64 KB written compared")
    e9 = g.log()
    after = e9[n1:]
    ob["at the end: the message on the screen"] = sum(said in r for r in g.text())
    ob["writes to a changed unit: refused"] = e9.count("write to a changed unit refused")
    ob["writes to a changed unit: dropped"] = e9.count("write to a changed unit dropped")
    ob["after the plug: the driver's failed commands"] = sorted(set(re.findall(r"slot \d+: (read|write) of \d+ at \d+", after)))
    ck["no breach of the waits"] = "served inline" not in e9
    g.r["blk_lines"] = [ln.strip() for ln in e9.split("\n") if "dos: blk:" in ln][-40:]
    g.other0 = other0
    g.ending()


def sc_unplugw_after(g):
    a, ck, ob = g.a, g.ck, g.ob
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    other0 = getattr(g, "other0", None)
    if other0 is not None:
        with open(s2, "rb") as f:
            now = f.read()
        diff = [i // 512 for i in range(0, len(other0), 512) if now[i:i + 512] != other0[i:i + 512]]
        ob["host: sectors of the other stick's image that differ"] = diff[:16]
        ck["host: the other stick's image is byte for byte as it went in"] = not diff
    try:
        got = H.get_vol(s1, "WBIG.BIN")
    except Exception as e:
        got = None
    ob["host: bytes of the file copied, as directory entry and clusters have it"] = None if got is None else len(got)
    ob["host: the file copied is whole"] = got == H.gen_data(a.copy_mb * 1024 * 1024, 13)
    if a.variant == "same" and "plugged in again: 64 KB written: on the screen" in ck:
        try:
            got = H.get_vol(s1, "N64K.BIN")
        except Exception as e:
            got = None
            g.r["host_error"] = str(e)
        ck["host: the file written after the plug holds its bytes"] = got == H.gen_data(65536, 12)


def sc_brk(g):
    """Ctrl+Pause and Ctrl+Scroll Lock on a USB keyboard and on the PS/2 keyboard
    (roadmap question 84; design record 0003, section 3, change 5): at PAUSE, in
    a program that prints through DOS and in one that prints through the BIOS.
    What each does is recorded: whether ^C is on the screen, whether the command
    ended without another key, and for the USB keyboard the bytes written as
    from the keyboard."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    ctl, ports = layout(a.hc, 1)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    g.start(devs)
    P = None
    if not g.boot():
        return
    res = ob["what each chord does"] = {}
    places = (("PAUSE", "PAUSE"), ("a program printing through DOS", "C:\\RDCU\\KBT D 9"),
              ("a program printing through the BIOS", "C:\\RDCU\\KBT B 9"))
    chords = (("Ctrl+Pause", ("ctrl", "pause")), ("Ctrl+Scroll Lock", ("ctrl", "scroll_lock")))
    for kname, dev in (("USB", "vga1"), ("PS/2", None)):
        for cname, keys in chords:
            for pname, line in places:
                label = "%s %s at %s" % (kname, cname, pname)
                g.type(P, "CLS\n")
                time.sleep(1)
                before = g.text()
                g.type(P, line + "\n")
                time.sleep(2.5)
                n0 = len(g.trace()[0])
                g.press(dev, *keys, hold=0.12)
                time.sleep(2.5)
                txt = g.text()
                caret = any("^C" in r for r in txt)
                at_once = H.command_matches(txt, before, line.lower())
                sent = g.trace()[0][n0:]
                if pname == "PAUSE" and not at_once:
                    g.press(P, "ret")           # still waiting: a key lets it go on
                t0 = time.time()
                while time.time() - t0 < 16 and not H.command_matches(g.text(), before, line.lower()):
                    time.sleep(0.5)
                final = g.shot(label)
                ended = any("KBT END" in r for r in final)
                if pname == "PAUSE":
                    what = "interrupted" if (caret and at_once) else "not interrupted, went on at a key"
                else:
                    what = "interrupted" if (caret and not ended) else "ran to its end"
                res[label] = dict(caret_c=caret, result=what)
                if dev:
                    res[label]["bytes_written_as_from_the_keyboard"] = " ".join("%02X" % b for b in sent)
    usb_pause = [v.get("bytes_written_as_from_the_keyboard", "") for k, v in res.items() if k.startswith("USB Ctrl+Pause")]
    ck["USB Ctrl+Pause: Pause's sequence E1 1D 45 E1 9D C5 between Ctrl's make and break, as WINUSB sends it"] = \
        all(s == "1D E1 1D 45 E1 9D C5 9D" for s in usb_pause)
    usb_sl = [v.get("bytes_written_as_from_the_keyboard", "") for k, v in res.items() if k.startswith("USB Ctrl+Scroll Lock")]
    ck["USB Ctrl+Scroll Lock: 46 and C6 between Ctrl's make and break"] = all(s == "1D 46 C6 9D" for s in usb_sl)
    same = True
    for cname, _ in chords[1:]:
        for pname, _ in places:
            same = same and res["USB %s at %s" % (cname, pname)]["result"] == res["PS/2 %s at %s" % (cname, pname)]["result"]
    ck["Ctrl+Scroll Lock does on the USB keyboard what it does on the PS/2 keyboard"] = same
    g.cmd("vga1", "ECHO USB.KBD.AFTER", ["USB.KBD.AFTER"], "a line typed on the USB keyboard afterwards", usb=True)
    g.ending()


def sc_c2log(g):
    """What a DOS mouse driver (--ctmouse FILE) asks of the BIOS's pointing device
    and of INT 33h, logged by MLOG.COM loaded before it (design record 0003,
    section 6.6): its calls while it loads, at a reset and a reading by MREAD,
    and after the USB mouse moved. --late-mouse plugs the mouse in at the prompt."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    if a.hc in ("xhci", "nec"):
        ctl = ["%s,id=hc0,p2=6,p3=4" % ("nec-usb-xhci" if a.hc == "nec" else "qemu-xhci")]
        ports = ["2", "3"]
    else:
        ctl, ports = layout(a.hc, 2)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    if not a.late_mouse:
        devs.append("usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1])
    g.start(devs)
    U = "vga1"
    if not g.boot():
        return
    if a.late_mouse:
        ck["the USB mouse plugged in: attached by the HID core"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
    ck["QEMU's motion goes to the USB mouse"] = g.choose("QEMU HID Mouse")

    def since(n0):
        return [ln.strip() for ln in g.log()[n0:].split("\n") if ln.startswith("ML ")]

    n0 = len(g.log())
    g.cmd(U, "C:\\RDCU\\MLOG", [], "MLOG loaded")
    g.cmd(U, "C:\\RDCU\\CTMOUSE", ["installed"], "the DOS mouse driver loaded")
    ob["the calls while the DOS mouse driver loads"] = since(n0)
    hs = re.findall(r"ML 15 C207 ([0-9A-F]{4}) [0-9A-F]{4} ([0-9A-F]{4})", g.log())
    if hs:                              # the handler it gave the BIOS: its segment kept, for reading
        ob["the handler of function 07h"] = "%s:%s" % (hs[-1][1], hs[-1][0])
        g.q.cmd("pmemsave", val=int(hs[-1][1], 16) * 16, size=65536,
                filename=os.path.join(g.dir, "handler.bin"))
    n1 = len(g.log())
    r0 = g.mread(U, "the reset and a reading", "R")
    ob["the calls at a reset and a reading"] = since(n1)
    n2 = len(g.log())
    g.move(5, 3)
    r1 = g.mread(U, "after motion right and down")
    ob["the calls after the motion"] = since(n2)
    ob["the readings"] = [r0, r1]
    ck["motion right and down seen by INT 33h"] = "x" in r0 and "x" in r1 and r1["x"] > r0["x"] and r1["y"] > r0["y"]
    g.button("left", True)
    r2 = g.mread(U, "the left button held")
    g.button("left", False)
    ck["the left button seen by INT 33h"] = r2.get("b") == 1
    g.ending()


def c2t(g, dev, arg, want, label, during=None, timeout=240):
    """C2T.COM run; during(), when given, is called about ten times a second
    until the line want (a pattern) is on the screen; the line's groups"""
    g.type(dev, "CLS\n")
    time.sleep(1.0)
    g.type(dev, "C:\\RDCU\\C2T " + arg + "\n")
    t0, m = time.time(), None
    while time.time() - t0 < timeout and g.proc.poll() is None:
        if during is not None:
            during()
        else:
            time.sleep(0.3)
        txt = g.text()
        for r in txt:
            m = m or re.search(want, r)
        if m:
            break
    time.sleep(0.5)
    g.shot(label)
    g.ck[label + ": the line"] = m is not None
    return m


def sc_c2fix(g):
    """design record 0003, section 6.8, and record 0002, section 4.12: one --check a run"""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    ob["config"] = g.r["config"]
    ctl, ports = layout(a.hc, 3)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    extra = []
    if a.check == "nobios":
        stick = os.path.join(g.dir, "stick.img")
        H.make_stick(stick, 32, True)
        extra = ["-drive", "if=none,id=sd1,format=raw,file=%s" % stick]
        devs.append("usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s" % ports[2])
    if a.check != "irq12":
        devs.append("usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1])
    g.start(devs, extra=extra)
    U = "vga1"
    if a.check == "dmakept":
        txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
        ck["prompt after boot"] = ok
        e9 = g.log()
        ob["the driver's lines in the log"] = [ln.strip() for ln in e9.split("\n")
                                               if "RDCUDOS:" in ln or "bus mastering" in ln or "DMAKEPT" in ln][-8:]
        cleared = re.findall(r"bus mastering cleared \(PCI command ([0-9a-f]{4}), now ([0-9a-f]{4})\)", e9)
        ob["bus mastering cleared: the command register before and after"] = cleared
        kept = "XMS block is kept" in e9
        ob["the XMS block kept (the line)"] = kept
        time.sleep(2)
        g.cmd(None, "C:\\RDCU\\C2T P", ["C2T P"], "C2T P", usb=False)
        rows = [r for r in g.r["screens"]["C2T P"] if r.startswith("C2T P ")]
        ob["C2T P"] = rows
        g.cmd(None, "MEM", ["extended"], "MEM", usb=False)
        ob["MEM's lines of extended memory"] = [r.strip() for r in g.r["screens"]["MEM"] if "xtended" in r or "XMS" in r]
        cmds = [int(r.split()[-1], 16) for r in rows]
        if a.expect_kept:
            ck["the log: bus mastering cleared on each controller kept, the other bits as before"] = bool(cleared) and \
                all(int(b, 16) & ~4 == int(n, 16) and not int(n, 16) & 4 for b, n in cleared)
            ck["the XMS block kept, its line on the screen"] = kept
            ck["C2T P: Bus Master Enable (bit 2) clear on every USB controller"] = bool(cmds) and all(not c & 4 for c in cmds)
        else:
            ck["no bus mastering cleared"] = not cleared
            ck["C2T P: Bus Master Enable (bit 2) set on every USB controller"] = bool(cmds) and all(c & 4 for c in cmds)
        return
    if a.check == "nobios":
        txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
        ck["prompt after boot"] = ok
        e9 = g.log()
        boot = "\n".join(g.r["screens"]["boot"])
        ob["the driver's lines in the log"] = [ln.strip() for ln in e9.split("\n") if "RDCUDOS:" in ln][-6:]
        ck["FAILBIOS loaded, the BIOS failing INT 13h 08h for 80h"] = "FAILBIOS mode 2" in boot or "FAILBIOS mode 2" in e9
        ck["the driver says the BIOS did not name the disk DOS started from"] = "did not name the disk DOS started from" in e9
        ck["the driver not installed"] = "RDCUDOS: not installed" in e9
        ck["no controller started"] = not re.search(r"RDCUDOS: \S+ at [0-9a-f]{2}:", e9)
        time.sleep(2)
        g.cmd(None, "DIR C:\\RDCU", ["RDCUDOS"], "DOS goes on from C: through the BIOS")
        return
    if not g.boot():
        return
    if a.check == "irq12":
        g.cmd(U, "C:\\RDCU\\MLOG W" + (" P" if a.inject else ""), ["MLOG RESIDENT"], "MLOG W loaded")
        g.cmd(U, "C:\\RDCU\\CTMOUSE", ["installed"], "the DOS mouse driver loaded")
        ck["the PS/2 mouse chosen"] = g.choose("QEMU PS/2 Mouse")
        r0 = g.mread(U, "the reset and a reading", "R")
        g.move(5, 3)
        r1 = g.mread(U, "the PS2 mouse moved right and down")
        ck["the PS/2 mouse alone: motion right and down"] = "x" in r1 and r1["x"] > r0["x"] and r1["y"] > r0["y"]
        ck["the USB mouse plugged in: attached by the HID core"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
        ck["the USB mouse chosen"] = g.choose("QEMU HID Mouse")
        g.move(-5, -3)
        r2 = g.mread(U, "the USB mouse moved left and up")
        ck["the USB mouse alone: motion left and up"] = "x" in r2 and r2["x"] < r1["x"] and r2["y"] < r1["y"]
        m, _ = g.mice()
        ids = [m["QEMU PS/2 Mouse"], m["QEMU HID Mouse"]]
        n0 = len(g.log())
        t0 = time.time()
        k = 0
        while time.time() - t0 < a.flood_s:
            if a.inject:                    # the USB mouse alone, about twenty reports a second
                v = 4 if k % 2 == 0 else -4
                g.q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": v}},
                                                     {"type": "rel", "data": {"axis": "y", "value": v}}])
                time.sleep(0.05)
            else:                           # each mouse in turn, three reports of motion, no pause
                g.hmp("mouse_set %d" % ids[k % 2])
                for i in range(3):
                    v = 4 if (k // 2) % 2 == 0 else -4
                    g.q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": v}},
                                                         {"type": "rel", "data": {"axis": "y", "value": v}}])
                time.sleep(0.02)
            k += 1
        time.sleep(3)
        flood = g.log()[n0:]
        nest = re.findall(r"ML NEST \d", flood)
        pend = re.findall(r"ML PE [01] [0-9A-F]{4} [0-9A-F]{4} [0-9A-F]{4}", flood)
        taken = re.findall(r"ML TA [01] [0-9A-F]{4} [0-9A-F]{4} [0-9A-F]{4}", flood)
        ob["rounds of motion sent"] = k
        ob["ML NEST lines"] = len(nest)
        ob["MLOG W's packets: still waiting after the spin (ML PE), taken meanwhile (ML TA)"] = [len(pend), len(taken)]
        ob["the first ML PE and ML TA lines"] = pend[:2] + taken[:2]
        ck["no handler entered again from within itself (no ML NEST)"] = not nest
        if a.inject:
            ck["MLOG W wrote packets inside the driver's calls"] = len(pend) + len(taken) > 0
            ck["IRQ 12 not taken inside the driver's call of the handler (every ML PE, no ML TA)"] = \
                bool(pend) and not taken
            g.ending()
            return
        r3 = g.mread(U, "after the flood")
        ck["INT 33h answers after the flood"] = "x" in r3
        g.choose("QEMU PS/2 Mouse")
        g.move(5, 3)
        r4 = g.mread(U, "the PS2 mouse after the flood")
        ck["the PS/2 mouse after the flood: motion"] = "x" in r4 and r4["x"] > r3["x"] and r4["y"] > r3["y"]
        g.choose("QEMU HID Mouse")
        g.move(-5, -3)
        r5 = g.mread(U, "the USB mouse after the flood")
        ck["the USB mouse after the flood: motion"] = "x" in r5 and r5["x"] < r4["x"] and r5["y"] < r4["y"]
    elif a.check == "nest":
        ck["QEMU's motion goes to the USB mouse"] = g.choose("QEMU HID Mouse")
        st = {"k": 0}

        def wiggle():
            st["k"] += 1
            v = 3 if st["k"] % 2 else -3
            g.q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": v}}])
            time.sleep(0.1)
        m = c2t(g, U, "N", r"C2T n=([0-9A-F]{4}) loops=([0-9A-F]{4}) bad=([0-9A-F]{4})", "C2T N", during=wiggle)
        e = [r for r in g.r["screens"]["C2T N"] if "C2T N e=" in r]
        ob["C2T N"] = e + ([m.group(0)] if m else [])
        if m:
            calls, loops, bad = (int(x, 16) for x in m.groups())
            ck["the handler called meanwhile (calls above 0)"] = calls > 0
            ck["the calls answered: C203h without error and C206h's CL the resolution set (bad 0)"] = bad == 0 and loops > 0
    elif a.check == "flood":
        e = c2t(g, U, "E", r"C2T E ([0-9A-F]{2}),(\d)", "C2T E")
        ck["C200h BH 1 answered by the BIOS without error"] = e is not None and e.group(1) == "00" and e.group(2) == "0"
        ck["QEMU's motion goes to the USB mouse"] = g.choose("QEMU HID Mouse")
        mods = ["ctrl", "shift", "ctrl_r", "alt_r"]
        g.down(U, *mods)
        time.sleep(1.5)
        n0 = len(g.log())
        d3a = len(g.trace()[1])
        for i in range(a.flood_n):
            v = 2000 if i % 2 == 0 else -2000
            g.q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": v}},
                                                 {"type": "rel", "data": {"axis": "y", "value": v}}])
            time.sleep(0.06)
        time.sleep(1.0)
        g.up(U, *mods)
        time.sleep(2.0)
        full = g.log()[n0:].count("key queue full")
        ob["key events refused for a full queue, the releases among them"] = full
        ck["no key event refused while the mouse filled the queue"] = full == 0
        t0, last, since = time.time(), -1, time.time()
        while time.time() - t0 < a.drain_s:      # the queue drained: no new byte as from the auxiliary device for 8 s
            n = len(g.trace()[1])
            if n != last:
                last, since = n, time.time()
            elif time.time() - since > 8:
                break
            time.sleep(1)
        ob["bytes written as from the auxiliary device during the flood and after"] = len(g.trace()[1]) - d3a
        ob["seconds to drain"] = round(time.time() - t0, 1)
        g.cmd(U, "ECHO FLOODQ", ["floodq"], "a line typed after the flood", exact="ECHO floodq".lower())
        k = c2t(g, U, "K", r"C2T K ([0-9A-F]{2}) ([0-9A-F]{2}) ([0-9A-F]{2})", "C2T K")
        if k:
            ob["the BIOS's shift flags 0417 0418 0496"] = k.group(0)
            f17, f18, f96 = (int(x, 16) for x in k.groups())
            ck["no modifier held in the BIOS's flags (Shift, Ctrl, Alt, right Ctrl, right Alt)"] = \
                (f17 & 0x0F) == 0 and (f18 & 0x03) == 0 and (f96 & 0x0C) == 0
    elif a.check == "bh2":
        ck["QEMU's motion goes to the USB mouse"] = g.choose("QEMU HID Mouse")
        st = {"k": 0}

        def wiggle():
            st["k"] += 1
            v = 3 if st["k"] % 2 else -3
            g.q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": v}}])
            time.sleep(0.1)
        m = c2t(g, U, "X", r"C2T n=([0-9A-F]{4})", "C2T X", during=wiggle)
        x = [r for r in g.r["screens"]["C2T X"] if "C2T X e=" in r]
        ob["C2T X"] = x + ([m.group(0)] if m else [])
        xm = re.search(r"e=([0-9A-F]{2}),(\d) d=([0-9A-F]{2}),(\d) b=([0-9A-F]{2}),(\d)", " ".join(x))
        ck["C200h BH 1 and BH 0 without error, BH 2 refused"] = xm is not None and xm.group(2) == "0" and \
            xm.group(4) == "0" and xm.group(6) == "1"
        if m:
            ck["after the refused BH 2 the handler not called (n 0)"] = int(m.group(1), 16) == 0
    elif a.check == "status":
        ck["QEMU's buttons go to the USB mouse"] = g.choose("QEMU HID Mouse")
        st = {"held": False}

        def hold():
            if not st["held"] and any("C2T WAIT" in r for r in g.text()):
                g.q.cmd("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": "left"}}])
                st["held"] = True
            time.sleep(0.2)
        m = c2t(g, U, "S", r"C2T S st=([0-9A-F]{2}),(\d) ([0-9A-F]{2}) ([0-9A-F]{2}) ([0-9A-F]{2})", "C2T S",
                during=hold)
        g.button("left", False)
        s = [r for r in g.r["screens"]["C2T S"] if "C2T S r=" in r]
        ob["C2T S"] = s + ([m.group(0)] if m else [])
        sm = re.search(r"r=([0-9A-F]{2}),(\d) s=([0-9A-F]{2}),(\d) k=([0-9A-F]{2}),(\d) e=([0-9A-F]{2}),(\d)",
                       " ".join(s))
        ck["the rate, the resolution and the scaling set by the BIOS without error; the enable answered "
           "by the driver without error"] = sm is not None and all(sm.group(i) == "0" for i in (2, 4, 6, 8))
        if m:
            bl, cl, dl = (int(m.group(i), 16) for i in (3, 4, 5))
            ob["C206h BH 0: BL CL DL"] = "%02X %02X %02X" % (bl, cl, dl)
            ck["C206h answered without error"] = m.group(2) == "0"
            ck["BL: the left button (bit 2), scaling 2:1 (bit 4), enabled (bit 5)"] = bl == 0x34
            ck["CL: the resolution set by the BIOS (3)"] = cl == 3
            ck["DL: the rate set by the BIOS (80)"] = dl == 80
    g.ending()


def sysr_counts(txt):
    for r in txt:
        m = re.search(r"SYSR 4F54=([0-9A-F]{4}) 4FD4=([0-9A-F]{4}) 8500=([0-9A-F]{4}) 8501=([0-9A-F]{4}) INT5=([0-9A-F]{4})", r)
        if m:
            return dict(zip(("4F54", "4FD4", "8500", "8501", "INT5"), (int(x, 16) for x in m.groups())))
    return None


def sc_sysrq(g):
    """Alt+Print Screen as SysRq (design record 0003, section 3.1; roadmap
    question 64): what the BIOS sees of it from the USB keyboard and from the
    PS/2 keyboard, counted by SYSR.COM's INT 15h and INT 05h hooks, and the
    bytes written as from the keyboard. Each chord in its own SYSR run, typed
    on the PS/2 keyboard."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    ctl, ports = layout(a.hc, 1)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    g.start(devs)
    P = None
    if not g.boot():
        return
    res = ob["what each chord gives"] = {}
    chords = (("left Alt+Print Screen held", ("alt", "print"), a.hold_s),
              ("right Alt+Print Screen", ("alt_r", "print"), 0.12),
              ("Print Screen alone", ("print",), 0.12))
    secs = int(a.hold_s + 7)
    for kname, dev in (("USB", "vga1"), ("PS/2", None)):
        for cname, keys, hold in chords:
            label = "%s %s" % (kname, cname)
            g.type(P, "CLS\n")
            time.sleep(1)
            g.type(P, "C:\\RDCU\\SYSR %d\n" % secs)
            time.sleep(2.5)
            n0 = len(g.trace()[0])
            for k in keys[:-1]:                 # the modifier first, as a user presses it
                g.down(dev, k)
                time.sleep(0.15)
            g.down(dev, keys[-1])
            time.sleep(hold)
            g.up(dev, keys[-1])
            for k in reversed(keys[:-1]):
                time.sleep(0.15)
                g.up(dev, k)
            txt, ok = g.wait_screen("SYSR END", secs + 20, label)
            c = sysr_counts(txt)
            res[label] = dict(counts=c)
            if dev:
                res[label]["bytes_written_as_from_the_keyboard"] = " ".join("%02X" % x for x in g.trace()[0][n0:])
            ck[label + ": SYSR ran to its end"] = ok and c is not None
    u = res["USB left Alt+Print Screen held"]
    s = u.get("bytes_written_as_from_the_keyboard", "").split()
    if a.expect_fixed:
        ck["USB Alt+Print Screen: Print Screen's bytes, as WINUSB (the build before)"] = \
            s[:5] == ["38", "E0", "2A", "E0", "37"] and "54" not in s
    else:
        ck["USB left Alt+Print Screen held: 38, 54 repeated, D4, B8"] = \
            len(s) >= 4 and s[0] == "38" and s[-2:] == ["D4", "B8"] and set(s[1:-2]) == {"54"}
        ck["USB left Alt+Print Screen held: 54 more than once (the repeat)"] = s.count("54") >= 2
        c = u["counts"] or {}
        ck["USB left Alt+Print Screen held: INT 15h 4Fh saw each 54 and the D4"] = \
            c.get("4F54") == s.count("54") and c.get("4FD4") == 1
        ck["USB left Alt+Print Screen held: INT 05h not called"] = c.get("INT5") == 0
        r = res["USB right Alt+Print Screen"]
        ck["USB right Alt+Print Screen: E0 38, 54, D4, E0 B8"] = \
            r.get("bytes_written_as_from_the_keyboard") == "E0 38 54 D4 E0 B8"
        # INT 15h 85h is the BIOS's: SeaBIOS calls it at every 54h, a repeat's
        # too; QEMU's PS/2 keyboard does not repeat, so only the brief chord is
        # compared with it
        ck["USB left Alt+Print Screen held: INT 15h 85h AL 00h with each 54, AL 01h once"] = \
            c.get("8500") == s.count("54") and c.get("8501") == 1
        cu, cp = res["USB right Alt+Print Screen"]["counts"] or {}, res["PS/2 right Alt+Print Screen"]["counts"] or {}
        ck["right Alt+Print Screen: INT 15h 4Fh and 85h as from the PS/2 keyboard"] = \
            cu.get("8500") == 1 and cu == cp
    pu = res["USB Print Screen alone"]
    ck["USB Print Screen alone: E0 2A E0 37 E0 B7 E0 AA, INT 05h once"] = \
        pu.get("bytes_written_as_from_the_keyboard") == "E0 2A E0 37 E0 B7 E0 AA" and (pu["counts"] or {}).get("INT5") == 1
    g.cmd("vga1", "ECHO USB.KBD.AFTER", ["USB.KBD.AFTER"], "a line typed on the USB keyboard afterwards", usb=True)
    g.ending()


def repeat_of(times, make):
    """from the timed bytes after a key's press: the delay to the first repeat
    and the mean period of the repeats after it, in ms, and the count of makes"""
    t = [x for x, v in times if v == make]
    out = {"makes": len(t)}
    if len(t) >= 2:
        out["delay_ms"] = round((t[1] - t[0]) * 1000, 1)
    if len(t) >= 3:
        gaps = [(t[i + 1] - t[i]) * 1000 for i in range(1, len(t) - 1)]
        out["period_ms"] = round(sum(gaps) / len(gaps), 1)
        out["period_min_ms"] = round(min(gaps), 1)
        out["period_max_ms"] = round(max(gaps), 1)
    return out


def sc_typematic(g):
    """The USB keyboard's repeat following INT 16h AX=0305h (design record 0003,
    section 3.2; roadmap question 65): a key held at the prompt before any
    call, after MODE CON RATE=1 DELAY=4 and after MODE CON RATE=32 DELAY=1."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare()
    ctl, ports = layout(a.hc, 1)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    g.start(devs)
    P = None
    if not g.boot():
        return
    res = ob["the repeat"] = {}
    steps = (("before any call", None, (500, 30)),
             ("RATE=1 DELAY=4", "MODE CON RATE=1 DELAY=4", (1000, 2)),
             ("RATE=32 DELAY=1", "MODE CON RATE=32 DELAY=1", (250, 30)))
    for name, mode, want in steps:
        if mode:
            n0 = len(re.findall(r"dos: hid: typematic", g.log()))
            g.cmd(P, mode, [], "MODE " + name)
            g.wait_log(r"dos: hid: typematic", n0 + 1, 10)
            lines = re.findall(r"dos: hid: typematic [^\n]*", g.log())[n0:]
            res.setdefault(name, {})["driver"] = [x.strip() for x in lines]
        g.type(P, "CLS\n")
        time.sleep(1.5)
        n0 = len(g.trace_d2_times())
        g.down("vga1", "r")
        time.sleep(a.hold_s)
        g.up("vga1", "r")
        time.sleep(1.5)
        got = repeat_of(g.trace_d2_times()[n0:], 0x13)
        txt = g.shot("held " + name)
        got["on_screen"] = sum(r.count("r") for r in txt)
        res.setdefault(name, {}).update(got)
        g.press(P, "esc")
        time.sleep(0.5)
        if a.expect_fixed:
            want = (500, 30)
        d, per = got.get("delay_ms"), got.get("period_ms")
        ck["%s: the delay near %d ms (within -15%% and +120 ms)" % (name, want[0])] = \
            d is not None and want[0] * 0.85 <= d <= want[0] + 120
        # the period: no shorter than the rate allows; no longer than that or a
        # poll (55 ms) where only the timer tick polls
        ck["%s: the period near %d ms" % (name, round(1000 / want[1]))] = \
            per is not None and 1000 / want[1] * 0.85 <= per <= max(1000 / want[1] * 1.15, 60)
    lines = re.findall(r"dos: hid: typematic [^\n]*", g.log())
    ob["the driver's typematic lines"] = [x.strip() for x in lines]
    if a.expect_fixed:
        ck["no typematic line from the driver (the build before)"] = not lines
    else:
        ck["the driver took BX=031F and BX=0000"] = \
            any("BX=031f" in x and "delay 1000 ms, 2 a second" in x for x in lines) and \
            any("BX=0000" in x and "delay 250 ms, 30 a second" in x for x in lines)
    g.ending()


DPMI_HOSTS = {
    # --host: the files copied into C:\RDCU, what is typed first, and the test program's command
    "dos4gw": (["DPMI4G.EXE", "DOS4GW.EXE"], [], "DPMI4G"),
    "dos32a": (["DPMI32A.EXE"], [], "DPMI32A"),
    "cwsdpmi": (["DPMICL.COM", "CWSDPMI.EXE"], ["CWSDPMI -p"], "DPMICL"),
    "hdpmi32": (["DPMICL.COM", "HDPMI32.EXE"], ["HDPMI32 -r"], "DPMICL"),
    # DPMIDJ.EXE, built by DJGPP's gcc (dpmidj.c), loads CWSDPMI.EXE by its own stub; nothing is made resident
    "djgpp": (["DPMIDJ.EXE", "CWSDPMI.EXE"], [], "DPMIDJ"),
    # DPMIPE.EXE, a Win32 console program built by Open Watcom 2 (dpmipe.c), run by HX's PE loader, which
    # starts HDPMI32 itself; nothing is made resident
    "hxpe": (["DPMIPE.EXE", "DPMILD32.EXE", "HDPMI32.EXE", "DKRNL32.DLL", "DUSER32.DLL", "DGDI32.DLL",
               "DADVAPI.DLL"], [], "DPMILD32 DPMIPE.EXE"),
}
DPMI_FSIZE = 256 * 1024


def dpmi_pattern(n):
    """the bytes DPMITST.BIN holds: (i * 31 + (i >> 11)) & 0FFh, as both programs write it"""
    return bytes(((i * 31 + (i >> 11)) & 0xFF) for i in range(n))


def dpmi_build(g):
    """the test programs: DPMICL.COM by NASM; DPMI4G.EXE and DPMI32A.EXE by Open
    Watcom 2's wcl386 (--watcom, else WATCOM), DOS/32A bound as the stub"""
    a = g.a
    out = {"DPMICL.COM": g.nasm("dpmicl.asm", "DPMICL.COM")}
    w = a.watcom or rdcukit.watcom()
    if a.host in ("dos4gw", "dos32a"):
        env = dict(os.environ, WATCOM=w, INCLUDE=os.path.join(w, "h"))
        env["PATH"] = os.pathsep.join([os.path.join(w, "binnt64"), os.path.join(w, "binnt"),
                                       os.path.join(w, "binw"), env.get("PATH", "")])
        for name, system in (("DPMI4G.EXE", "dos4g"), ("DPMI32A.EXE", "dos32a")):
            subprocess.check_call([os.path.join(w, "binnt64", "wcl386.exe"), "-q", "-bt=dos", "-l=" + system,
                                   "-fe=" + name, os.path.join(HERE, "dpmitst.c")], cwd=g.dir, env=env)
            out[name] = open(os.path.join(g.dir, name), "rb").read()
    if a.host == "hxpe":
        env = dict(os.environ, WATCOM=w, INCLUDE=os.path.join(w, "h") + os.pathsep + os.path.join(w, "h", "nt"))
        env["PATH"] = os.pathsep.join([os.path.join(w, "binnt64"), os.path.join(w, "binnt"),
                                       os.path.join(w, "binw"), env.get("PATH", "")])
        subprocess.check_call([os.path.join(w, "binnt64", "wcl386.exe"), "-q", "-bt=nt", "-l=nt",
                               "-fe=DPMIPE.EXE", os.path.join(HERE, "dpmipe.c")], cwd=g.dir, env=env)
        out["DPMIPE.EXE"] = open(os.path.join(g.dir, "DPMIPE.EXE"), "rb").read()
    kit = {"DOS4GW.EXE": a.dos4gw, "CWSDPMI.EXE": a.cwsdpmi, "HDPMI32.EXE": a.hdpmi32, "DPMIDJ.EXE": a.djgpp_exe}
    for n in ("DPMILD32.EXE", "DKRNL32.DLL", "DUSER32.DLL", "DGDI32.DLL", "DADVAPI.DLL", "HDPMI32.EXE"):
        if a.hxrt and not kit.get(n):
            kit[n] = os.path.join(a.hxrt, n)
    files = {}
    for n in DPMI_HOSTS[a.host][0]:
        data = out.get(n)
        if data is None:
            if not kit.get(n):
                raise SystemExit("--host %s needs the file %s (--%s)" % (a.host, n, n.split(".")[0].lower()))
            data = open(kit[n], "rb").read()
        files["/RDCU/" + n] = data
        g.r.setdefault("programs", {})[n] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    return files


def dpmi_line(rows, head):
    for r in reversed(rows):
        i = r.find(head)
        if i >= 0:
            return r[i:].rstrip()
    return ""


def dpmi_num(line, key):
    m = re.search(r"\b%s=(-?\d+)" % key, line)
    return int(m.group(1)) if m else None


def sc_dpmi(g):
    """A program under a DPMI host or DOS extender (roadmap question 47) with a
    USB keyboard, mouse and stick served by the driver, by --host: dos4gw
    (DPMI4G.EXE, dpmitst.c with DOS/4GW), dos32a (DPMI32A.EXE, the same bound to
    DOS/32A), cwsdpmi or hdpmi32 (DPMICL.COM, dpmicl.asm, after the host is made
    resident). Every command and line is typed on the USB keyboard. The program's
    steps, each answered when its marker is on the screen: a line by INT 16h; the
    USB mouse moved and clicked for INT 33h; --spin seconds in protected mode
    with a line typed and the mouse moved meanwhile; 256 KB written to the stick
    and read back. The file is compared again on the host after QEMU has closed
    the stick's image."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 3)
    files = dpmi_build(g)
    s = H.SYSTEMS[a.system]
    files["/" + s["autoexec"]] = H.autoexec(a.system).replace("PATH " + s["path"],
                                                               "PATH C:\\RDCU;" + s["path"]).encode("ascii")
    g.prepare(extra=files)
    stick = os.path.join(g.dir, "stick1.img")
    H.make_vol(stick, 32, False, {"STICK.TXT": b"RDCU stick: DPMI\r\n"}, "RDCUDPMI")
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0],
                                              "usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1]]
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    U = "vga1"
    if not g.boot():
        return
    ck["the HID core attached the keyboard and the mouse"] = (re.search(H.HIDDEV + "keyboard", g.log()) is not None
                                                              and re.search(H.HIDDEV + "mouse", g.log()) is not None)
    ls = plug_stick(g, "st1", "sd1", ports[2])
    ob["the stick's letter"] = ls
    ck["the stick plugged in: a letter"] = len(ls) == 1
    if not ls:
        return
    L = ls[0]
    g.cmd(U, "DIR %s:" % L, ["STICK    TXT"], "DIR of the stick", usb=True)
    g.cmd(U, "CD \\RDCU", [], "CD", usb=True, prompt=r"C:\RDCU>")
    for line in DPMI_HOSTS[a.host][1]:
        g.cmd(U, line, [], "the host made resident: " + line, usb=True)
        ob["the host's lines at loading"] = [r.rstrip() for r in g.r["screens"]["the host made resident: " + line]
                                             if r.strip()][-6:]
    g.choose("QEMU HID Mouse")
    g.type(U, "CLS\n")
    time.sleep(1.0)
    before = g.text()
    command = "%s %s %d" % (DPMI_HOSTS[a.host][2], L, a.spin)
    g.type(U, command + "\n")
    t = {}
    t0 = time.time()
    _, ok = g.wait_screen(r"K16 TYPE:", 120, "the program started")
    ck["the program started in protected mode"] = ok
    if not ok:
        ob["the screen"] = [r.rstrip() for r in g.text() if r.strip()]
        return
    g.type(U, "hello42\n")
    txt, ok = g.wait_screen(r"K16 GOT=", 90, "INT 16h: the line")
    _, ok = g.wait_screen(r"M33 MOVE:", 30, "INT 33h: reset")
    if ok:
        g.move(12, 6, steps=8)
        g.button("left", True)
        g.button("left", False)
    _, ok = g.wait_screen(r"M33 MX=", 60, "INT 33h: motion and click")
    _, ok = g.wait_screen(r"PM SPIN:", 30, "the spin begun")
    if ok:
        t["spin begun"] = round(time.time() - t0, 1)
        time.sleep(2)
        g.type(U, "spin42\n")
        g.move(10, 0, steps=6)
    _, ok = g.wait_screen(r"SPIN KEYS=", a.spin + 120, "the spin ended")
    t["spin ended"] = round(time.time() - t0, 1)
    _, ok = g.wait_screen(r"FILE W=", 300, "the file")
    txt, ok = g.wait_screen(r"DPMI DONE", 60, "the program ended")
    t["the program ended"] = round(time.time() - t0, 1)
    ob["times, seconds after the command"] = t
    time.sleep(2)
    rows = [r.rstrip() for r in g.text() if r.strip()]
    ob["the program's lines"] = [r for r in rows if re.match(r"\s*(DPMI|K16|M33|SPIN|FILE|DOS/|.*Protected Mode)", r)
                                 or "DOS/32" in r or "DOS/4G" in r]
    ob["the screen at the end"] = rows[-25:]
    start = dpmi_line(rows, "DPMI START")
    k16 = dpmi_line(rows, "K16 GOT=")
    reset = dpmi_line(rows, "M33 RESET")
    m33 = dpmi_line(rows, "M33 MX=")
    spin = dpmi_line(rows, "SPIN TICKS=")
    spink = dpmi_line(rows, "SPIN KEYS=")
    fil = dpmi_line(rows, "FILE W=")
    ck["DPMI: the host answered 0400h"] = start.startswith("DPMI START VER=")
    ck["INT 16h in protected mode: the line typed on the USB keyboard"] = k16.startswith("K16 GOT=hello42 ")
    # a make code at least for each of the 8 keys (the last release may come after INT 16h returned)
    ck["INT 09h: the program's protected-mode handler saw the keys"] = (dpmi_num(k16, "I09") or 0) >= 8
    ck["INT 33h reset: a mouse (AX FFFF)"] = "AX=FFFF" in reset
    ck["INT 33h: the USB mouse's motion to the right and down"] = ((dpmi_num(m33, "MX") or 0) > 0
                                                                   and (dpmi_num(m33, "MY") or 0) > 0)
    ck["INT 33h: the left button pressed and let go"] = dpmi_num(m33, "CLICK") == 1
    ck["the spin: the BIOS's clock went on in protected mode"] = (dpmi_num(spin, "TICKS") or 0) >= a.spin * 18
    ck["the spin: the line typed meanwhile in the BIOS's buffer"] = spink.startswith("SPIN KEYS=spin42 ")
    ck["the spin: the motion made meanwhile"] = (dpmi_num(spink, "MX") or 0) > 0
    ck["the spin: keys seen by the INT 09h handler during it"] = ((dpmi_num(spin, "I09") or 0)
                                                                    > (dpmi_num(k16, "I09") or 0))
    ck["the file: 256 KB written and read back the same"] = fil.endswith("CMP=OK") and "W=%d R=%d" % (
        DPMI_FSIZE, DPMI_FSIZE) in fil
    ck["the program ended"] = H.command_matches(rows, before, command.lower(), ["DPMI DONE"], label="DPMI")
    ck["the prompt back"] = H.command_matches(rows, before, command.lower())
    if ck["the prompt back"]:
        g.cmd(U, "DIR %s:" % L, ["DPMITST  BIN"], "DIR of the stick after the program", usb=True)
        g.cmd(U, "ECHO typed after the program", ["typed after the program"], "a line typed after the program", usb=True)
    g.ending()
    ob["the driver's lines of note"] = [ln.strip() for ln in g.log().split("\n")
                                        if re.search(r"(?i)exception|refus|fail|error|lost|full|vcpi|a20|busy", ln)][-12:]


def sc_dpmi_after(g):
    a, ck = g.a, g.ck
    if "the program ended" not in ck:
        return
    try:
        got = H.get_vol(os.path.join(g.dir, "stick1.img"), "DPMITST.BIN")
    except Exception as e:
        got = None
        g.r["host_error"] = str(e)
    ck["host: DPMITST.BIN on the stick holds the 256 KB written"] = got == dpmi_pattern(DPMI_FSIZE)


# The test programs write their marks, "LEG ...", to port E9h a byte at a time, and whole lines of the driver
# or of a program in another VM may come between.
INSERTED = r"(?:RDCU|RDXMS |RDHO |DMA |msc |slot |USB |BIOS |[a-z0-9]+: |hid |before the stop|LEG [A-Z])[^\n]*\n"
TORN = re.compile(r"^(L[A-Z0-9 ]*?\r?)(%s)" % INSERTED, re.M)
TORN_ON = re.compile(r"([A-Z0-9 ]*\r?)(%s)" % INSERTED)
MARK = re.compile(r"LEG (?!.*LEG)[A-Z]+(?: [A-Z0-9:]+)*\r?\n")
TORN_LINES = 200
BAD_MARKS = ("LEG RIGHT AGAIN", "LEG FAILED", "LEG BUFFER ERROR")       # the ones that must not be there


def log_lines(log):
    return re.findall(r"[^\n]*\n|[^\n]+$", log)


def mended(log):
    """The log with each broken mark whole again and before what broke it: what a mark tells was so as the
    program began to write it. As long as before. A mark whose rest is not found stays as it is."""
    if not TORN.search(log):
        return log
    lines, out, at = log_lines(log), [], 0
    while at < len(lines):
        head = TORN.match(lines[at])
        mark, between, whole, end = head[1] if head else "", [head[2]] if head else [], None, at + 1
        while head and whole is None and end < min(len(lines), at + TORN_LINES):
            more = TORN_ON.fullmatch(lines[end])
            if more:
                mark += more[1]
                between.append(more[2])
            elif MARK.fullmatch(mark + lines[end]):
                whole = mark + lines[end]
            else:
                break
            end += 1
        out += [whole, *between] if whole else [lines[at]]
        at = end if whole else at + 1
    return "".join(out)


def broken(log):
    """Whether a mark is not whole in the mended log: a line that begins as one and is none, or, where what
    came between has an unknown beginning, one that goes on as a mark does after its L or LE, or ends as one of
    BAD_MARKS. Three such lines or more inside one mark, the first right after its L and the last right before
    its line's end, can hide it."""
    log = mended(log)
    return bool(TORN.search(log)) or any(
        re.match(r"L(?![a-z])|E?G [A-Z0-9]", line) and not MARK.fullmatch(line) or
        line.strip("\r\n") and any(mark.endswith(line.strip("\r\n")) for mark in BAD_MARKS)
        for line in log_lines(log) if line.endswith("\n") and line.strip("\r\n") not in BAD_MARKS)


HO_GIVE = r"shell: Windows starts in 386 enhanced mode: the USB controllers handed over"
HO_TAKE = r"shell: Windows ended: (?:the USB controllers started afresh|the start owed)"
HO_STARTED = r"dos: apm: the controllers started afresh: [1-9]\d* in \d+ ms"
HO_LINE = r"(?i)shell: (windows|apm)|dos: apm|after the stop|after the restart"


def ho_lines(g, n0=0):
    return [ln.strip() for ln in g.log()[n0:].split("\n") if re.search(HO_LINE, ln)]


def sc_handover(g):
    """Windows 3.x started in 386 enhanced mode and left again from DOS with the
    driver loaded (roadmap task 3.8; design record 0002, section 4.16), on a base
    disk that holds Windows in C:\\WINDOWS (--wincmd, default WIN /3): a USB
    keyboard and a stick; a file written to the stick before; Windows typed and
    driven on the PS/2 keyboard, --win-wait seconds left to start, a screendump,
    then Alt+F4 and Enter; the hand-over and the fresh start read from the log;
    afterwards a line typed on the USB keyboard, the stick listed, a file
    written to it and the one written before compared by FC /B, and the file
    written after compared again on the host."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 3 if g.serial_reading else 2)
    g.prepare({"/RDCU/SERTEST.COM": g.nasm("sertest.asm", "SERTEST.COM")} if g.serial_reading else None)
    stick = os.path.join(g.dir, "stick1.img")
    H.make_vol(stick, 32, False, {"STICK.TXT": b"RDCU stick: hand-over\r\n"}, "RDCUHAND")
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    extra = ["-drive", "if=none,id=sd1,format=raw,file=%s" % stick]
    if g.serial_reading:
        from serrun import FTDI_COM2, STOP_EXCHANGES, SerialSocket, socket_args

        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen(1)
            listener.settimeout(30)
            *chardev, _, bridge = socket_args(listener, ports[2])
            g.start(devs + [bridge], extra=extra + ["-S", *chardev])
            connection, _ = listener.accept()
            g.serial_peer = SerialSocket(connection, STOP_EXCHANGES)
            g.serial_peer.thread.start()
        g.q.cmd("cont")
    else:
        g.start(devs, extra=extra)
    U = "vga1"
    if not g.boot():
        return
    ls = plug_stick(g, "st1", "sd1", ports[1])
    ob["the stick's letter"] = ls
    ck["the stick plugged in: a letter"] = len(ls) == 1
    if not ls:
        return
    L = ls[0]
    g.cmd(U, "COPY C:\\RDCU\\RDCUCORE.BIN %s:\\BEFORE.BIN" % L, ["copied"], "a file written before Windows", usb=True)
    if g.serial_reading:
        ck["FTDI on COM2 before Windows"] = g.wait_log(re.escape(FTDI_COM2), 1, 30)
        if ck["FTDI on COM2 before Windows"]:
            g.cmd(U, r"C:\RDCU\SERTEST B 1 > C:\RDCU\SERPRE.TXT", [], "serial before Windows",
                  usb=True)
        serial0 = g.log().count(FTDI_COM2)
    kb0 = len(re.findall(H.HIDDEV + "keyboard", g.log()))
    n0 = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1.0)
    g.type(None, a.wincmd + "\n")
    t0 = time.time()
    ck["1605h: the controllers handed over"] = g.wait_log(HO_GIVE, 1, 180)
    ob["seconds from the command to the hand-over"] = round(time.time() - t0, 1)
    time.sleep(a.win_wait)
    if not g.serial_reading:
        png_shot(g, "Windows running")
        ob["the screen's text rows while Windows ran"] = [r for r in g.text() if r.strip()][-3:]
    g.press(None, "alt", "f4")
    time.sleep(3)
    g.press(None, "ret")
    back, t1 = False, time.time()
    while time.time() - t1 < 180 and not back:
        back = g.prompt_back(g.text())
        if g.proc.poll() is not None:
            break
        time.sleep(0.5)
    g.shot("after Windows")
    ck["Windows left: the prompt back"] = back
    ck["1606h: the start asked"] = g.wait_log(HO_TAKE, 1, 30)
    ck["the image: the controllers started afresh"] = g.wait_log(HO_STARTED, 1, 30)
    ck["the USB keyboard found again"] = g.wait_log(H.HIDDEV + "keyboard", kb0 + 1, 60)
    t2 = time.time()
    got = []
    while time.time() - t2 < 60 and not got:
        got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", g.log()[n0:])
        time.sleep(0.5)
    ob["the stick's letter after Windows"] = got
    ck["the stick found again, the same letter"] = got[:1] == [L]
    time.sleep(3)
    ob["the hand-over's lines"] = ho_lines(g, n0)
    ob["the controllers' registers after the hand-over"] = [ln.strip() for ln in g.log()[n0:].split("\n")
                                                          if "after the stop" in ln]
    if not back:
        return
    if g.serial_reading:
        ck["FTDI on COM2 after Windows"] = g.wait_log(re.escape(FTDI_COM2), serial0 + 1, 60)
        if ck["FTDI on COM2 after Windows"]:
            g.cmd(U, r"C:\RDCU\SERTEST B 1 2 > C:\RDCU\SERPOST.TXT", [], "serial after Windows",
                  usb=True)
    g.cmd(U, "ECHO USB.KBD.AFTER.WINDOWS", ["USB.KBD.AFTER.WINDOWS"], "a line typed on the USB keyboard after Windows",
          usb=True)
    g.cmd(U, "DIR %s:" % L, ["STICK", "BEFORE"], "DIR of the stick after Windows", usb=True)
    g.cmd(U, "COPY C:\\RDCU\\RDCUDOS.SYS %s:\\AFTER.BIN" % L, ["copied"], "a file written after Windows", usb=True)
    g.cmd(U, "FC /B C:\\RDCU\\RDCUCORE.BIN %s:\\BEFORE.BIN" % L, ["no differences"],
          "the file written before Windows compared after it", usb=True)
    g.ending()
    ob["the driver's lines of note"] = [ln.strip() for ln in g.log().split("\n")
                                        if re.search(r"(?i)exception|refus|fail|error|lost|full|kept|fenc", ln)][-12:]


def sc_handover_after(g):
    ck = g.ck
    ck["QEMU stopped cleanly"] = g.r["qemu_stopped_cleanly"]
    if g.serial_reading:
        from serrun import STOP_EXCHANGES, round_trip

        peer = g.serial_peer
        ck["both serial test lines crossed the socket in order"] = bool(
            peer and peer.finish() and peer.wire == b"".join(sent for sent, _ in STOP_EXCHANGES))
        for name, (sent, reply) in zip(("SERPRE", "SERPOST"), STOP_EXCHANGES):
            report = H.get_file(g.disk, "/RDCU/" + name + ".TXT") if peer else None
            ck[name + " serial round trip"] = round_trip(report, sent, reply)
    if "a file written after Windows: on the screen" not in ck:
        return
    try:
        got = H.get_vol(os.path.join(g.dir, "stick1.img"), "AFTER.BIN")
    except Exception as e:
        got = None
        g.r["host_error"] = str(e)
    ck["host: AFTER.BIN on the stick is RDCUDOS.SYS"] = got == open(os.path.join(g.a.driver, "RDCUDOS.SYS"), "rb").read()


def sc_win95(g):
    """Windows 95 started over its MS-DOS 7.x with the driver in CONFIG.SYS
    (roadmap task 3.8, D13; design record 0002, section 4.16), on a base disk of
    an installed Windows 95 (--base): the driver's line added at the end of its
    CONFIG.SYS, HIMEM.SYS put first where it has none; a USB keyboard and a stick present from the start; QEMU with
    --qemu-arg for Windows 95's needs (-icount shift=2). Read: the driver's
    loading, the hand-over at Windows' start and the controllers' registers after
    it, and screendumps of Windows as it starts, --win-wait seconds apart."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 2)
    H.make_disk(a.base, g.disk, a.qemu)
    old = H.get_file(g.disk, "/CONFIG.SYS") or b""
    if old and not old.endswith(b"\r\n"):
        old += b"\r\n"
    if b"HIMEM" not in old.upper():
        old = b"DEVICE=C:\\WINDOWS\\HIMEM.SYS\r\n" + old
    cfg = old + b"DEVICE=C:\\RDCU\\RDCUDOS.SYS" + ((" " + a.switches).encode("ascii") if a.switches else b"") + b"\r\n"
    g.put_driver_files({"/CONFIG.SYS": cfg,
                         "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                         "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read()})
    g.r["config"] = cfg.decode("ascii", "replace").split("\r\n")
    stick = os.path.join(g.dir, "stick1.img")
    H.make_vol(stick, 32, False, {"STICK.TXT": b"RDCU stick: Windows 95\r\n"}, "RDCUW95")
    devs = ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s" % ports[0],
                  "usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s" % ports[1]]
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % stick])
    ck["the driver loaded: its worker's boot wait ended"] = g.wait_log(r"dos: worker: the boot wait ended", 1,
                                                                        a.boot_wait)
    if not ck["the driver loaded: its worker's boot wait ended"]:
        # (Windows ME, which loads no real-mode driver from CONFIG.SYS): what is on the screen
        png_shot(g, "Windows, the driver not loaded")
        ob["bytes in the log"] = len(g.log())
        return
    ck["1605h: the controllers handed over"] = g.wait_log(HO_GIVE, 1, 900)
    for k in range(4):
        time.sleep(a.win_wait)
        png_shot(g, "Windows %d" % (k + 1))
    ob["the hand-over's lines"] = ho_lines(g)
    ob["the controllers' registers after the hand-over"] = [ln.strip() for ln in g.log().split("\n")
                                                          if "after the stop" in ln]
    ob["the devices the driver had found"] = [ln.strip() for ln in g.log().split("\n") if "RDCUDOS: USB device" in ln]
    ck["no exception"] = "EXCEPTION" not in g.log()
    ck["no start asked while Windows runs"] = re.search(HO_TAKE, g.log()) is None


W95IOS_MARK = "RDCU-W95IOS-DONE"
# WIN.INI's run= of the w95ios scenario: Windows 95's IOS.LOG copied (or its absence said) and
# the marker sent to COM1 once the desktop runs it
W95IOS_BAT = """@ECHO OFF
ECHO RDCU-W95IOS-START> COM1
IF EXIST C:\\WINDOWS\\IOS.LOG COPY C:\\WINDOWS\\IOS.LOG C:\\RDCU\\IOSLOG.TXT> NUL
IF NOT EXIST C:\\WINDOWS\\IOS.LOG ECHO no IOS.LOG> C:\\RDCU\\IOSLOG.TXT
ECHO RDCU-W95IOS-DONE> COM1
"""


def safelist_add(text, name):
    """IOS.INI's text with the line NAME first in [SafeList], the section added where none"""
    lines = text.replace("\r\n", "\n").split("\n")
    idx = [i for i, ln in enumerate(lines) if ln.strip().lower() == "[safelist]"]
    if idx:
        lines.insert(idx[0] + 1, name)
    else:
        lines[0:0] = ["[SafeList]", name, ""]
    return "\r\n".join(lines)


def put_new_file(img, guest, data):
    """a file of the guest's qcow2 overlay written anew: the old one removed first, so that
    its clusters are freed and the new text gets its own chain (pyfatfs, writing a longer
    text over IOS.INI in place, stopped at a free cluster in the old chain)"""
    view, fs = H._overlay_fs(img, False)
    try:
        if fs.exists(guest):
            H.writable(fs, guest)
            fs.remove(guest)
        with fs.openbin(guest, "w") as f:
            f.write(data)
    finally:
        fs.close()
    view.commit(os.path.dirname(os.path.abspath(img)))


def ios_section(text, section):
    """the lines of one section of IOS.INI, the header included"""
    out, on = [], False
    for ln in text.replace("\r\n", "\n").split("\n"):
        t = ln.strip()
        if t.startswith("["):
            on = t.lower() == "[%s]" % section.lower()
        if on:
            out.append(ln.rstrip())
    return out


def sc_w95ios(g):
    """Windows 95's I/O supervisor and the driver: the "Performance Warning" that names
    RDCUDOS. The base's CONFIG.SYS with the driver's line added at its end (HIMEM.SYS put
    first where it has none; none added with --no-driver), with --ios-safe NAME the line
    NAME put first in IOS.INI's [SafeList]; a stick on the controller from the start (none
    with --no-boot-stick) and no USB keyboard, so that QMP's keys reach the PS/2 keyboard;
    QEMU with -icount shift=2 and -rtc base=localtime, COM1 to a file. WIN.INI's run= starts
    W95IOS.BAT on the desktop: IOS.LOG copied to C:\\RDCU\\IOSLOG.TXT, a marker to COM1.
    Then screendumps --win-wait seconds apart: the desktop, after Enter on the PS/2 keyboard
    (the warning's first button, Yes, which opens System Properties at Performance), and
    after Enter again. After QEMU has stopped IOS.LOG, the copy, IOS.INI's [SafeList] and
    CONFIG.SYS are read from the disk."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 1)
    H.make_disk(a.base, g.disk, a.qemu)
    old = H.get_file(g.disk, "/CONFIG.SYS") or b""
    if old and not old.endswith(b"\r\n"):
        old += b"\r\n"
    files = {}
    if a.no_driver:
        cfg = old
    else:
        if b"HIMEM" not in old.upper():
            old = b"DEVICE=C:\\WINDOWS\\HIMEM.SYS\r\n" + old
        cfg = old + b"DEVICE=C:\\RDCU\\RDCUDOS.SYS" + ((" " + a.switches).encode("ascii") if a.switches else b"") + b"\r\n"
        files["/RDCU/RDCUDOS.SYS"] = open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read()
        files["/RDCU/RDCUCORE.BIN"] = open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read()
    files["/CONFIG.SYS"] = cfg
    files["/RDCU/W95IOS.BAT"] = W95IOS_BAT.replace("\n", "\r\n").encode("ascii")
    ios = (H.get_file(g.disk, "/WINDOWS/IOS.INI") or b"").decode("cp437")
    ob["IOS.INI [SafeList] of the base"] = ios_section(ios, "SafeList")
    if a.ios_safe:
        put_new_file(g.disk, "/WINDOWS/IOS.INI", safelist_add(ios, a.ios_safe).encode("cp437"))
    winini = H.get_file(g.disk, "/WINDOWS/WIN.INI").decode("cp437")
    files["/WINDOWS/WIN.INI"] = ini_set(winini, "windows", "run", "C:\\RDCU\\W95IOS.BAT").encode("cp437")
    g.put_driver_files(files)
    g.r["config"] = cfg.decode("ascii", "replace").split("\r\n")
    devs = list(ctl)
    extra = ["-icount", "shift=2", "-rtc", "base=localtime"]
    if not a.no_boot_stick:
        stick = os.path.join(g.dir, "stick1.img")
        H.make_vol(stick, 32, False, {"STICK.TXT": b"RDCU stick: Windows 95\r\n"}, "RDCUW95")
        devs.append("usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s" % ports[0])
        extra += ["-drive", "if=none,id=sd1,format=raw,file=%s" % stick]
    com1 = os.path.join(g.dir, "com1.log")
    extra += ["-chardev", "file,id=com1,path=%s" % com1, "-device", "isa-serial,chardev=com1"]
    g.start(devs, extra=extra)

    def com1_text():
        try:
            with open(com1, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    if not a.no_driver:
        ck["the driver loaded: its worker's boot wait ended"] = g.wait_log(r"dos: worker: the boot wait ended", 1,
                                                                            a.boot_wait)
        ck["1605h: the controllers handed over"] = g.wait_log(HO_GIVE, 1, 900)
    # Windows' own boxes for hardware new to it (the "Update Device Driver Wizard" for the USB
    # controller this release has no driver for) stand before the desktop runs WIN.INI's run=:
    # every 45 seconds a screendump, and where two in a row are the same picture (the screen
    # standing) Esc on the PS/2 keyboard; each such box kept as its screendump
    t0, seen, last, cancelled, tick = time.time(), False, None, [], time.time()
    while time.time() - t0 < a.boot_wait * 2:
        if W95IOS_MARK in com1_text():
            seen = True
            break
        if g.proc.poll() is not None:
            break
        if time.time() - tick >= 45:
            tick = time.time()
            pic = png_shot(g, "before the marker")
            if pic == last:
                cancelled.append("%02d, %d s" % (g.shots, round(time.time() - t0)))
                g.press(None, "esc")
                last = None
            else:
                last = pic
        time.sleep(2)
    ck["the marker from the desktop's W95IOS.BAT on COM1"] = seen
    ob["seconds to the marker"] = round(time.time() - t0, 1)
    ob["boxes cancelled by Esc before the marker (screendump, seconds)"] = cancelled
    if not seen:
        png_shot(g, "no marker")
        return
    time.sleep(a.win_wait)
    png_shot(g, "desktop")
    g.q.cmd("send-key", keys=[{"type": "qcode", "data": "ret"}])
    time.sleep(a.win_wait)
    png_shot(g, "after Enter")
    g.q.cmd("send-key", keys=[{"type": "qcode", "data": "ret"}])
    time.sleep(a.win_wait)
    png_shot(g, "after Enter again")
    ob["COM1"] = com1_text().strip().split("\n")
    if not a.no_driver:
        ob["the hand-over's lines"] = ho_lines(g)
        ob["the driver's INT 13h service"] = [ln.strip() for ln in g.log().split("\n") if "BIOS disk 8" in ln][:8]
    ck["no exception"] = "EXCEPTION" not in g.log()


def sc_w95ios_after(g):
    """the files Windows 95 wrote, read from the disk after QEMU has stopped"""
    ob = g.ob
    for name, path in (("IOS.LOG", "/WINDOWS/IOS.LOG"), ("IOSLOG.TXT, the batch file's copy", "/RDCU/IOSLOG.TXT"),
                       ("CONFIG.SYS", "/CONFIG.SYS")):
        b = H.get_file(g.disk, path)
        ob[name] = b.decode("cp437", "replace").replace("\r\n", "\n").split("\n") if b is not None else None
    ios = H.get_file(g.disk, "/WINDOWS/IOS.INI")
    ob["IOS.INI [SafeList] after the run"] = ios_section(ios.decode("cp437"), "SafeList") if ios else None


GUARD_LINE = {"load": r"shell: V86 mode under a VCPI server the driver was not loaded under",
              "novcpi": r"shell: V86 mode and no VCPI server answers"}
DOSMODE_MARK = "RDCU-DOSMODE"
# --batch: C:\WINDOWS\DOSSTART.BAT of the MS-DOS mode, for a guest whose keys typed through QMP are lost
# (Windows 95 under -icount). It writes each result to C:\RDCU\MSDM.TXT as well, read on the host after
# QEMU has closed. D: is the letter the driver gives the stick (Windows 95 has no other drive after C:).
BATCH_DOSSTART = """@ECHO OFF
ECHO RDCU-DOSMODE
ECHO dosstart>> C:\\RDCU\\MSDM.TXT
:W
IF EXIST D:\\STICK.TXT GOTO G
CHOICE /C:Y /T:Y,2 /N >NUL
GOTO W
:G
ECHO BATCH.STICK.SEEN
ECHO BATCH.STICK.SEEN>> C:\\RDCU\\MSDM.TXT
DIR D:>> C:\\RDCU\\MSDM.TXT
COPY C:\\RDCU\\RDCUDOS.SYS D:\\AFTER.BIN
IF EXIST D:\\AFTER.BIN ECHO BATCH.AFTER.WRITTEN
FC /B C:\\RDCU\\RDCUDOS.SYS D:\\AFTER.BIN> C:\\RDCU\\FC.TXT
FIND /I "no differences" C:\\RDCU\\FC.TXT
TYPE C:\\RDCU\\FC.TXT>> C:\\RDCU\\MSDM.TXT
C:\\RDCU\\VECS>> C:\\RDCU\\MSDM.TXT
ECHO BATCH.PRESS.USB.KEY
CHOICE /C:XY /T:Y,60 /N
IF NOT ERRORLEVEL 1 GOTO NK
IF ERRORLEVEL 2 GOTO NK
ECHO.
ECHO BATCH.USBKEY.GOT
ECHO BATCH.USBKEY.GOT>> C:\\RDCU\\MSDM.TXT
GOTO F
:NK
ECHO BATCH.USBKEY.NONE
ECHO BATCH.USBKEY.NONE>> C:\\RDCU\\MSDM.TXT
:F
ECHO BATCH.DONE
ECHO BATCH.DONE>> C:\\RDCU\\MSDM.TXT
"""


def taskbar_up(pic):
    """Windows 9x's taskbar along the bottom of a screendump: the bottom row's pixel grey (QEMU's
    standard VGA shows the palette's light grey as C0C7C8) at a tenth, a half and nine tenths of
    the width"""
    w, h, rows, bpp = png_pixels(pic)
    row = rows[h - 1]
    return all(abs(row[x * bpp] - 0xC0) < 12 and abs(row[x * bpp + 1] - 0xC4) < 12 and abs(row[x * bpp + 2] - 0xC4) < 12
               for x in (w // 10, w // 2, w * 9 // 10))


def sc_dosmode(g):
    """MS-DOS 7.x under an installed Windows 95 or 98 (--system win95 or win98, --base its
    disk; roadmap task 3.8, D13; design record 0002, section 4.16): the driver's line added
    to its CONFIG.SYS (HIMEM.SYS put first where it has none), MSDOS.SYS's Logo=0 and,
    unless --gui-boot, BootGUI=0, so that the start stops at MS-DOS's prompt; DOSSTART.BAT
    in C:\\WINDOWS writing a mark, so that the MS-DOS mode Windows restarts into is known.
    A USB keyboard from boot; --cdrom attaches an install CD for Windows' own drivers.
    Without --gui-boot, at the first prompt: a line typed on the USB keyboard, a stick
    plugged in and a file written to it, then WIN typed on the PS/2 keyboard; with
    --gui-boot Windows starts by itself after AUTOEXEC.BAT. Read: the hand-over at
    Windows' start; screendumps of Windows, --win-wait seconds apart; Windows ended into
    MS-DOS mode on the PS/2 keyboard (Ctrl+Esc, U, M, Enter: its Shut Down box's "Restart
    in MS-DOS mode"); there the fresh start, the USB keyboard found again and typing, the
    stick (plugged in now with --gui-boot) listed and written, the file written before
    compared; then EXIT typed and Windows' second start with its hand-over read again."""
    a, ck, ob = g.a, g.ck, g.ob
    if a.pif:           # the PIF's own CONFIG.SYS: its program is a batch file with the same commands
        a.batch = True
        a.gui_boot = True
    ctl, ports = layout(a.hc, 2)
    H.make_disk(a.base, g.disk, a.qemu)
    old = H.get_file(g.disk, "/CONFIG.SYS") or b""
    if old and not old.endswith(b"\r\n"):
        old += b"\r\n"
    if b"HIMEM" not in old.upper():
        old = b"DEVICE=C:\\WINDOWS\\HIMEM.SYS\r\n" + old
    cfg = old + b"DEVICE=C:\\RDCU\\RDCUDOS.SYS" + ((" " + a.switches).encode("ascii") if a.switches else b"") + b"\r\n"
    auto = H.get_file(g.disk, "/AUTOEXEC.BAT") or b""
    if auto and not auto.endswith(b"\r\n"):
        auto += b"\r\n"
    auto += b"ECHO boot>> C:\\RDCU\\BOOTS.TXT\r\nECHO " + H.MARK.encode("ascii") + b"\r\n"
    msd = H.msdos_sys_prompt(H.get_file(g.disk, "/MSDOS.SYS").decode("cp437"))
    if a.gui_boot:
        msd = msd.replace("BootGUI=0", "BootGUI=1")
    dosstart = ("@ECHO " + DOSMODE_MARK + "\r\n").encode("ascii")
    if a.batch:         # the commands of MS-DOS mode run by DOSSTART.BAT, none typed (see BATCH_DOSSTART)
        dosstart = BATCH_DOSSTART.replace("\n", "\r\n").encode("ascii")
    g.put_driver_files({"/CONFIG.SYS": cfg, "/AUTOEXEC.BAT": auto, "/MSDOS.SYS": msd.encode("cp437"),
                         "/WINDOWS/DOSSTART.BAT": dosstart,
                         **({"/RDCU/PIFRUN.PIF": open(a.pif, "rb").read(), "/RDCU/PIFRUN.BAT": dosstart} if a.pif else {}),
                         "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                         "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                         "/RDCU/VECS.COM": g.nasm("vecs.asm", "VECS.COM")})
    g.r["config"] = cfg.decode("ascii", "replace").split("\r\n")
    g.r["msdos.sys [Options]"] = [ln for ln in msd.split("\r\n") if re.match(r"(?i)(bootgui|logo)=", ln)]
    stick = os.path.join(g.dir, "stick1.img")
    H.make_vol(stick, 32, False, {"STICK.TXT": b"RDCU stick: MS-DOS mode\r\n"}, "RDCUDOSM")
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    extra = ["-drive", "if=none,id=sd1,format=raw,file=%s" % stick]
    if a.cdrom:
        extra += ["-drive", "if=none,id=cd0,media=cdrom,readonly=on,file=%s" % a.cdrom,
                  "-device", "ide-cd,drive=cd0,bus=ide.1,unit=0"]
    g.start(devs, extra=extra)
    U = "vga1"
    L = None
    if not a.gui_boot:
        txt, ok = g.wait_screen(re.escape(H.MARK), 600, "boot")
        ck["MS-DOS's prompt after boot"] = ok
        ck["the driver's banner"] = H.BANNER4 in g.log()
        if not ok:
            return
        time.sleep(3)
        g.cmd(U, "ECHO USB.KBD.BEFORE.WINDOWS", ["USB.KBD.BEFORE.WINDOWS"], "a line typed on the USB keyboard before Windows",
              usb=True)
        ls = plug_stick(g, "st1", "sd1", ports[1])
        ob["the stick's letter"] = ls
        ck["the stick plugged in: a letter"] = len(ls) == 1
        if not ls:
            return
        L = ls[0]
        g.cmd(U, "COPY C:\\RDCU\\RDCUCORE.BIN %s:\\BEFORE.BIN" % L, ["copied"], "a file written before Windows", usb=True)
        ob["the vectors before Windows (VECS)"] = vecs(g, "VECS before Windows")
        g.type(None, "CLS\n")
        time.sleep(1.0)
        g.type(None, "WIN\n")
    else:
        ck["the driver loaded: its worker's boot wait ended"] = g.wait_log(r"dos: worker: the boot wait ended", 1, 600)
    t0 = time.time()
    ck["Windows' start: the controllers handed over"] = g.wait_log(HO_GIVE, 1, 900)
    ob["seconds to the hand-over"] = round(time.time() - t0, 1)
    ob["the hand-over's lines"] = ho_lines(g)
    ob["the controllers' registers after the hand-over"] = [ln.strip() for ln in g.log().split("\n")
                                                          if "after the stop" in ln]
    # Windows' own boxes for hardware it has not seen (the second display, the USB controller)
    # come before its taskbar: each cancelled by Esc on the PS/2 keyboard until the taskbar is
    # up in two screendumps running, every box cancelled kept as a screendump
    time.sleep(a.win_wait)
    t1, up, k, cancelled = time.time(), 0, 0, 0
    while time.time() - t1 < 900 and up < 2:
        k += 1
        pic = png_shot(g, "Windows %d" % k)
        if taskbar_up(pic):
            up += 1
        else:
            up = 0
            cancelled += 1
        g.press(None, "esc")
        time.sleep(15)
    ob["Windows' boxes cancelled by Esc before the taskbar"] = cancelled
    ck["Windows' desktop: the taskbar up"] = up >= 2
    kb0 = len(re.findall(H.HIDDEV + "keyboard", g.log()))
    n0 = len(g.log())
    banners0 = g.log().count(H.BANNER4)
    if a.pif:           # the PIF run from Start, Run: Windows restarts into the PIF's own configuration
        run_steps(g, [["keys", "", "ctrl+esc"], ["sleep", 4], ["keys", "", "r"], ["sleep", 4], ["shot", "the run box"],
                      ["type", "", "C:\\RDCU\\PIFRUN.PIF\n"], ["sleep", 6], ["shot", "after the PIF's start"]])
    else:
        run_steps(g, [["keys", "", "ctrl+esc"], ["sleep", 4], ["shot", "the start menu"], ["keys", "", "u"], ["sleep", 6],
                      ["shot", "the shut down box"], ["keys", "", "m"], ["sleep", 2], ["shot", "ms-dos mode chosen"],
                      ["keys", "", "ret"]])
    txt, ok = g.wait_screen(re.escape(DOSMODE_MARK), 600, "MS-DOS mode")
    ck["Windows ended into MS-DOS mode (%s's mark)" % ("PIFRUN.BAT" if a.pif else "DOSSTART.BAT")] = ok
    if not ok:
        png_shot(g, "not in MS-DOS mode")
        return
    if a.pif:
        ck["the PIF's CONFIG.SYS loaded the driver afresh (its banner again)"] = g.log().count(H.BANNER4) > banners0
        ob["the driver's loads (banners) in the run"] = g.log().count(H.BANNER4)
    else:
        ck["Windows' end: the start asked"] = g.wait_log(HO_TAKE, 1, 60)
    time.sleep(5)
    if not a.batch:     # typed keys would be read by the batch's CHOICE; the batch runs VECS itself
        ob["the vectors in MS-DOS mode (VECS)"] = vecs(g, "VECS in MS-DOS mode")
    ob["figures lines (every 128 passes of the timer entries) since Windows' end"] = \
        len(re.findall(r"dos: figures every 128 passes", g.log()[n0:]))
    if not a.pif:
        ck["the image: the controllers started afresh"] = g.wait_log(HO_STARTED, 1, 30)
    ck["the USB keyboard found again"] = g.wait_log(H.HIDDEV + "keyboard", kb0 + 1, 60)
    if L is None:
        time.sleep(3)
        ls = plug_stick(g, "st1", "sd1", ports[1])
        ob["the stick's letter, plugged in in MS-DOS mode"] = ls
        ck["the stick plugged in in MS-DOS mode: a letter"] = len(ls) == 1
        L = ls[0] if ls else None
    else:
        t2, got = time.time(), []
        while time.time() - t2 < 60 and not got:
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", g.log()[n0:])
            time.sleep(0.5)
        ob["the stick's letter in MS-DOS mode"] = got
        ck["the stick found again in MS-DOS mode, the same letter"] = got[:1] == [L]
    time.sleep(3)
    ob["the lines at Windows' end"] = ho_lines(g, n0)
    if a.batch:
        dosmode_batch_key(g, U)
        # the batch ended: the PIF's own "Press any key to continue", or MS-DOS mode's prompt where EXIT is
        # typed on the PS/2 keyboard, tried again where keys are lost; Windows' second start follows
        t4 = time.time()
        while time.time() - t4 < 300 and g.log().count("shell: Windows starts in 386 enhanced mode") < 2:
            if a.pif:
                g.press(None, "spc")
            else:
                g.type(None, "EXIT\n")
            time.sleep(25)
        ck["Windows started again after the batch, the controllers handed over again"] = \
            g.wait_log(HO_GIVE, 2, 900)
        ob["the lines at Windows' second start"] = ho_lines(g, n0)
        time.sleep(a.win_wait)
        png_shot(g, "Windows again")
        g.ending()
        return
    g.cmd(U, "ECHO USB.KBD.IN.MSDOS.MODE", ["USB.KBD.IN.MSDOS.MODE"], "a line typed on the USB keyboard in MS-DOS mode",
          usb=True)
    if L:
        g.cmd(U, "DIR %s:" % L, ["STICK"], "DIR of the stick in MS-DOS mode", usb=True)
        g.cmd(U, "COPY C:\\RDCU\\RDCUDOS.SYS %s:\\AFTER.BIN" % L, ["copied"], "a file written in MS-DOS mode", usb=True)
        if not a.gui_boot:
            g.cmd(U, "FC /B C:\\RDCU\\RDCUCORE.BIN %s:\\BEFORE.BIN" % L, ["no differences"],
                  "the file written before Windows compared in MS-DOS mode", usb=True)
    n1 = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1.0)
    g.type(None, "EXIT\n")
    ck["EXIT: Windows started again, the controllers handed over again"] = g.wait_log(HO_GIVE, 2, 900)
    ob["the lines at Windows' second start"] = ho_lines(g, n1)
    time.sleep(a.win_wait)
    png_shot(g, "Windows again")
    g.ending()
    ob["the driver's lines of note"] = [ln.strip() for ln in g.log().split("\n")
                                        if re.search(r"(?i)exception|refus|fail|error|lost|full|kept|fenc", ln)][-12:]


def dosmode_batch_key(g, dev):
    # CHOICE defaults to Y. Only X takes the branch that prints the answer.
    _, ready = g.wait_screen("BATCH.PRESS.USB.KEY", 900, "the batch waits for a USB key")
    g.ck["the batch: the stick's file seen and listed, a file written and compared"] = ready
    deadline, answer = time.time() + 90, None
    while ready and time.time() < deadline and answer is None:
        g.press(dev, "x")
        until = time.time() + 4
        while time.time() < until:
            rows = g.text()
            if any(r.strip() == "BATCH.USBKEY.GOT" for r in rows):
                answer = rows
                break
            time.sleep(0.3)
    g.ck["the batch: CHOICE read X from the USB keyboard on the screen"] = answer is not None
    if answer is not None:
        g.r["screens"]["the batch's CHOICE answer"] = answer
    rows = g.shot("the batch's end")
    g.ob["the screen at the batch's end"] = [r.rstrip() for r in rows if r.strip()]


def vecs(g, label):
    """VECS.COM (vecs.asm) typed on the PS/2 keyboard: its lines from the log"""
    n0 = len(g.log())
    arg = ""
    m = re.search(r"RDCUDOS: at segment ([0-9A-Fa-f]{4})h", g.log())
    if m and g.a.peek:                  # --peek: a byte of the driver's, by its offset in the listing
        arg = " %s:%s" % (m.group(1), g.a.peek)
    g.cmd(None, "C:\\RDCU\\VECS" + arg, ["INDOS"], label, usb=False)
    return [ln.strip() for ln in g.log()[n0:].split("\n") if ln.strip().startswith("VECS ")]


def sc_dosmode_after(g):
    ck = g.ck
    if g.a.batch:
        try:
            m = (H.get_file(g.disk, "/RDCU/MSDM.TXT") or b"").decode("cp437")
            g.ob["C:\\RDCU\\MSDM.TXT written by the batch"] = m.split("\r\n")
            ck["the batch's file: the stick's listing, the comparison without a difference, the USB key read by CHOICE, its last line"] = (
                "STICK    TXT" in m and "no differences" in m and "BATCH.USBKEY.GOT" in m and "BATCH.DONE" in m)
            got = H.get_vol(os.path.join(g.dir, "stick1.img"), "AFTER.BIN")
            ck["host: AFTER.BIN on the stick is RDCUDOS.SYS"] = got == open(os.path.join(g.a.driver, "RDCUDOS.SYS"), "rb").read()
        except Exception as e:      # a stick or disk that cannot be read is a failed check, not a skipped one
            g.r["host_error"] = str(e)
            ck["host: the batch's file and AFTER.BIN read from the images"] = False
        return
    if "a file written in MS-DOS mode: on the screen" not in ck:
        return
    try:
        got = H.get_vol(os.path.join(g.dir, "stick1.img"), "AFTER.BIN")
    except Exception as e:
        got = None
        g.r["host_error"] = str(e)
    ck["host: AFTER.BIN on the stick is RDCUDOS.SYS"] = got == open(os.path.join(g.a.driver, "RDCUDOS.SYS"), "rb").read()


GUARD_ON = {"load": "C:\\FREEDOS\\BIN\\JEMM386 LOAD NOEMS", "novcpi": "C:\\FREEDOS\\BIN\\JEMM386 NOVCPI"}
GUARD_OFF = {"load": "C:\\FREEDOS\\BIN\\JEMM386 UNLOAD", "novcpi": "C:\\FREEDOS\\BIN\\JEMM386 VCPI"}


def sc_v86guard(g):
    """The driver in V86 mode with no VCPI server it can use (roadmap question 94;
    design record 0002, section 4.17), on FreeDOS 1.4, by --guard: load (the
    driver loaded in real mode, --mem raw, then JEMM386 LOAD at the prompt: a
    VCPI server the driver was not loaded under; JEMM386 UNLOAD to end it) or
    novcpi (loaded under JEMM386, --mem vcpi, then JEMM386 NOVCPI; JEMM386 VCPI
    to end it). A USB keyboard; a stick the BIOS numbered at boot, whose DOS
    drive reads through INT 13h and the driver's service of it, holding a 256 KB
    file; a stick plugged in at the prompt, a letter of the driver's. Before,
    while and after the state, each typed on the PS/2 keyboard while the driver
    stands aside: a line on the USB keyboard, DIR of the driver's letter, the
    BIOS stick's file copied to NUL."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 3)
    g.prepare()
    big = bytes((i * 7 + (i >> 9)) & 0xFF for i in range(256 * 1024))
    s1, s2 = os.path.join(g.dir, "stick1.img"), os.path.join(g.dir, "stick2.img")
    H.make_vol(s1, 32, False, {"BIG.BIN": big}, "RDCUBIOS")
    H.make_vol(s2, 32, False, {"STICK.TXT": b"RDCU stick: guard\r\n"}, "RDCUGUARD")
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0],
                                              "usb-storage,id=st1,drive=sd1,bus=hc0.0,port=%s,bootindex=9" % ports[1]]
    g.start(devs, extra=["-drive", "if=none,id=sd1,format=raw,file=%s" % s1,
                         "-drive", "if=none,id=sd2,format=raw,file=%s" % s2])
    U = "vga1"
    if not g.boot():
        return
    ck["the BIOS's disk 81h (the stick at boot) served"] = re.search(r"BIOS disk 81h is slot \d+", g.log()) is not None
    ls = plug_stick(g, "st2", "sd2", ports[2])
    ob["the letter of the stick plugged in"] = ls
    ck["the stick plugged in: a letter"] = len(ls) == 1
    if not ls:
        return
    L = ls[0]
    m = re.search(r"RDCUDOS: drives ((?:[A-Z]: ?)+)", "\n".join(txt_of(g, "boot")))
    units = re.findall(r"([A-Z]):", m.group(1)) if m else []
    B = chr(ord(units[0]) - 1) if units else "D"
    ob["the BIOS stick's drive"] = B

    def round_(label, usb_ok):
        dev = U if usb_ok else None
        g.type(None, "CLS\n")
        time.sleep(1.0)
        token = "USB.KBD." + label.upper().replace(" ", ".")
        g.type(U, "ECHO " + token + "\n")
        time.sleep(3)
        rows = g.shot(label + ": the USB keyboard test")
        if usb_ok:
            ck["%s: the USB keyboard's line on the screen" % label] = any(r.strip().upper() == token for r in rows)
        else:
            ck["%s: nothing from the USB keyboard on the screen" % label] = not any(token in r.upper() for r in rows)
            H.keyboard_check_not_run(g.r, "%s: no key event from the USB keyboard logged" % label)
            g.type(None, "\n")
        kind, rows = dir_kind(g, dev, L, "%s: DIR %s" % (label, L))
        ob["%s: DIR of the driver's letter" % label] = [kind, rows[1:4]]
        ck["%s: DIR of the driver's letter %s" % (label, "listed" if usb_ok else "not ready")] = (
            kind == ("listed" if usb_ok else "critical"))
        g.type(dev, "CLS\n")
        time.sleep(1.0)
        before = g.text()
        command = "COPY %s:\\BIG.BIN NUL" % B
        g.type(dev, command + "\n")
        t0, crit, refused = time.time(), 0, False
        while time.time() - t0 < 90:
            txt = g.text()
            rr = [r for r in txt if r.strip()]
            if rr and re.search(CRIT_OPEN, rr[-1], re.I):
                crit += 1
                # INT 13h's AAh, "drive not ready", is DOS's general failure; the question
                # must stand below this command's echo and be about a read of that drive
                echo = next((k for k in range(len(rr) - 1, -1, -1)
                             if H.DOS_PROMPT.sub("", rr[k].rstrip(), count=1) == command.lower()), len(rr))
                # each system says it on one row
                refused = refused or any(re.match(
                    r"general failure reading drive {0}\b|"
                    r"error reading from drive {0}: \w+ area: general failure\b".format(B),
                    r.strip(), re.I) for r in rr[echo + 1:])
                g.type(dev, "F")
                time.sleep(2)
                if crit > 6:
                    break
                continue
            if H.command_matches(txt, before, command.lower()):
                break
            time.sleep(0.4)
        txt = g.shot("%s: the BIOS stick's file read" % label)
        ob["%s: the BIOS stick's file read" % label] = [r.rstrip() for r in txt if r.strip()][:4]
        if usb_ok:
            ck["%s: the BIOS stick's file read through INT 13h" % label] = (
                crit == 0 and H.copied(H.command_output(txt, before, command.lower())))
        else:
            ck["%s: the BIOS stick's file not read (INT 13h not ready)" % label] = (
                refused and not H.copied(H.command_output(txt, before, command.lower())))
        ck["%s: the prompt answers" % label] = H.command_matches(txt, before, command.lower(), label=label)

    round_("before", True)
    n0 = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1.0)
    g.type(None, GUARD_ON[a.guard] + "\n")
    ck["the guard's line in the log"] = g.wait_log(GUARD_LINE[a.guard], 1, 60)
    g.shot("the memory manager's command")
    time.sleep(2)
    round_("standing aside", False)
    ob["the guard's lines"] = [ln.strip() for ln in g.log()[n0:].split("\n") if "shell:" in ln]
    ck["the guard's line once"] = len(re.findall(GUARD_LINE[a.guard], g.log())) == 1
    g.type(None, "CLS\n")
    time.sleep(1.0)
    g.type(None, GUARD_OFF[a.guard] + "\n")
    ck["the driver serves again"] = g.wait_log(r"shell: real mode, or the VCPI server, again", 1, 60)
    g.shot("the memory manager's command undone")
    time.sleep(3)
    round_("after", True)
    ob["the guard's lines"] = [ln.strip() for ln in g.log()[n0:].split("\n") if "shell:" in ln]
    g.ending()


WINREFUSED = "RDCUDOS: Windows is not started: it would start from the USB disk this driver serves, " \
             "which it hands over to Windows"         # rdcuwin.inc, msg_hor


def winrefuse_screen(before, txt):
    """the refusal, whole, and the prompt right after it, on a screen that was cleared before
    the command: Windows' loader clears it again for its logo, so the command's echo is gone.
    The line wraps at the screen's edge: compared without its spaces"""
    def bare(rows):
        return "".join("".join(rows).split())
    rows = [r.rstrip() for r in txt if r.strip()]
    prompt = bool(rows) and rows[-1] == "C:\\>"
    shown = rows[:-1] if prompt else rows
    said = bare(WINREFUSED) not in bare(before) and \
        any(bare(shown[i:]) == bare(WINREFUSED) for i in range(len(shown)))      # from a row's start to the last row
    return said, said and prompt


def sc_winrefuse(g):
    """Windows' start refused where DOS started from a USB disk the driver serves
    (roadmap question 104; design record 0002, section 4.16): the base disk, which
    holds Windows in C:\\WINDOWS, given to QEMU as a usb-storage device and no other
    disk, so that DOS starts from the BIOS's USB disk and the driver serves it as
    BIOS disk 80h; --wincmd typed on the PS/2 keyboard: the driver's line on the
    screen, the prompt back, no hand-over in the log; then DIR C: and a file read
    from C:, the disk still served."""
    a, ck, ob = g.a, g.ck, g.ob
    g.prepare(extra={"/RDCU/F64K.BIN": H.gen_data(65536, 12)})
    g.start(["piix3-usb-uhci,id=hc0"], usb_disk="1")
    txt, ok = g.wait_screen(re.escape(H.MARK), a.boot_wait, "boot")
    ck["DOS started from the BIOS's USB disk: the prompt"] = ok
    if not ok:
        return
    time.sleep(2)
    ck["the BIOS's disk 80h matched and served"] = re.search(r"BIOS disk 80h is slot \d+", g.log()) is not None
    n0 = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1.0)
    before = g.text()
    g.type(None, a.wincmd + "\n")
    t0, back = time.time(), False
    while time.time() - t0 < 120 and not back:
        txt = g.text()
        back = winrefuse_screen(before, txt)[1]
        time.sleep(0.5)
    txt = g.shot("Windows typed")
    ob["the screen after the command"] = [r.rstrip() for r in txt if r.strip()][-6:]
    ck["the driver's line on the screen"], ck["the prompt back"] = winrefuse_screen(before, txt)
    new = g.log()[n0:]
    ob["the shell's lines"] = [ln.strip() for ln in new.split("\n") if "shell:" in ln and "longest" not in ln]
    ck["the refusal in the log"] = "shell: Windows not started (CX set)" in new
    ck["nothing handed over"] = "handed over" not in new and "dos: apm:" not in new
    g.cmd(None, "DIR C:\\RDCU", ["F64K"], "DIR of C: after the refusal")
    g.cmd(None, "COPY C:\\RDCU\\F64K.BIN NUL", ["copied"], "a file read from C: after the refusal")
    g.ending()


def ini_del(text, section, key):
    """an INI file's text with every key= line of [section] taken out (its case not minded)"""
    out, sec = [], None
    for ln in text.replace("\r\n", "\n").split("\n"):
        t = ln.strip()
        if t.startswith("[") and "]" in t:
            sec = t[1:t.index("]")]
        elif sec is not None and sec.lower() == section.lower() and \
                t.split("=", 1)[0].strip().lower() == key.lower() and "=" in t:
            continue
        out.append(ln)
    return "\r\n".join(out)


def ini_set(text, section, key, value):
    """an INI file's text with key=value in [section], the key replaced where it stands
    (its case not minded) or added at the section's end, the section added where none"""
    lines = text.replace("\r\n", "\n").split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    sec, at, end = None, None, None
    for i, ln in enumerate(lines):
        t = ln.strip()
        if t.startswith("[") and "]" in t:
            if sec is not None and sec.lower() == section.lower() and end is None:
                end = i
            sec = t[1:t.index("]")]
            continue
        if sec is not None and sec.lower() == section.lower() and "=" in t and \
                t.split("=", 1)[0].strip().lower() == key.lower():
            at = i
    if at is not None:
        lines[at] = "%s=%s" % (key, value)
    else:
        idx = [i for i, ln in enumerate(lines) if ln.strip().lower().startswith("[%s]" % section.lower())]
        if not idx:
            lines += ["", "[%s]" % section, "%s=%s" % (key, value)]
        else:
            if end is None:
                end = next((i for i in range(idx[0] + 1, len(lines)) if lines[i].strip().startswith("[")), len(lines))
            while end > idx[0] + 1 and not lines[end - 1].strip():
                end -= 1
            lines.insert(end, "%s=%s" % (key, value))
    return "\r\n".join(lines) + "\r\n"


def png_pixels(data):
    """The pixels of an 8-bit RGB or RGBA PNG's bytes (as QEMU's screendump writes it):
    (width, height, rows of bytes)"""
    import zlib
    pos, idat, w, h, ct = 8, b"", 0, 0, 2
    while pos < len(data):
        n, t = struct.unpack(">I4s", data[pos:pos + 8])
        d = data[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, _, ct = struct.unpack(">IIBB", d[:10])
        elif t == b"IDAT":
            idat += d
        pos += 12 + n
    bpp = 4 if ct == 6 else 3
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            c = prev[i - bpp] if i >= bpp else 0
            up = prev[i]
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + up) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + up) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                pr = a if pa <= pb and pa <= pc else (up if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        rows.append(bytes(line))
        prev = line
    return w, h, rows, bpp


def pixels_differ(x, y):
    """the count of pixels that differ between two screendumps, None where their sizes differ"""
    wa, ha, ra, ba = png_pixels(x)
    wb, hb, rb, bb = png_pixels(y)
    if (wa, ha, ba) != (wb, hb, bb):
        return None
    n = 0
    for p, q in zip(ra, rb):
        if p != q:
            n += sum(1 for i in range(0, len(p), ba) if p[i:i + ba] != q[i:i + ba])
    return n


# Notepad's caret blinks: two pictures count as the same where fewer pixels than this
# differ (the caret is 2 by 16 at most), and as changed from this many on (the pointer
# alone is about 100 at each of its two places)
W3_SAME = 48

W3_LINES = "".join("RDCU WHEEL LINE %03d: THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG\r\n" % i for i in range(1, 201))


def whlstale_build(g):
    """WHLSTALE.EXE from whlstale.c by Open Watcom 2's wcc and wlink (--watcom, else WATCOM)"""
    w = g.a.watcom or rdcukit.watcom()
    env = dict(os.environ, WATCOM=w, INCLUDE=os.path.join(w, "h") + os.pathsep + os.path.join(w, "h", "win"))
    env["PATH"] = os.pathsep.join([os.path.join(w, "binnt64"), os.path.join(w, "binnt"), env.get("PATH", "")])
    subprocess.check_call([os.path.join(w, "binnt64", "wcc.exe"), "-q", "-ml", "-zw", "-bt=windows", "-ox", "-s", "-wx",
                           "-fo=whlstale.obj", os.path.join(HERE, "whlstale.c")], cwd=g.dir, env=env)
    subprocess.check_call([os.path.join(w, "binnt64", "wlink.exe"), "system", "windows", "name", "WHLSTALE.EXE",
                           "option", "quiet", "file", "whlstale.obj"], cwd=g.dir, env=env)
    data = open(os.path.join(g.dir, "WHLSTALE.EXE"), "rb").read()
    g.r.setdefault("programs", {})["WHLSTALE.EXE"] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    return data


SPEED_SET = r"(?m)^dos: interface: the pointer speed set to (\d+)\s*$"
SPEED_ANY = r"dos: interface: the pointer speed set"
SPEED_LOW, SPEED_HIGH = 25, 400        # the range the driver's interface accepts (record 0007, section 13)


def speed_scale(a):
    """the driver's pointer speed, in percent, once the helper has sent --saved-speed N; 0 where nothing is sent"""
    if a.saved_speed in (None, "none") or a.no_helper or a.stock_mouse:
        return 0
    n = int(a.saved_speed)
    return n // 2 * 2 if SPEED_LOW <= n <= SPEED_HIGH else 0


def driver_speed(v, pct, r):
    """the driver's mouse_speed (rdcuspd.c) on one count v of an axis, its remainder r kept: (the count it
    passes on, the new remainder); its division of a signed value goes toward zero, as C's does"""
    x = v * pct + r
    q = abs(x) // 100 * (1 if x >= 0 else -1)
    return q, x - q * 100


class SpeedMoves:
    """--saved-speed N: the USB mouse's moves sent so that the pointer goes where it goes at 100 percent.
    The driver scales each report's counts by pct / 100 and keeps the remainders (rdcuspd.c), so a move of
    8 events of (dx, dy) is sent as events whose counts, scaled as the driver scales them, add up to 8 dx and
    8 dy: each event's counts chosen against the driver's remainders, which this object follows from 0 (no
    /SPEED switch: nothing is scaled, nor any remainder kept, before the helper sends the saved speed). Below
    100 percent every total is exact; above it a count of the driver moves by pct / 100, and the position
    after each move is the nearest the driver can give, within half of that, with no drift from one move to
    the next. A move of EDGE counts or more on an axis at 100 percent (the scenario's moves to the corner)
    ends against the screen's edge, which takes up any lag: on that axis it is sent a step longer than at
    100 percent, so that it reaches the edge as surely, and no lag is carried past it. No event's count is
    above 127, so that QEMU sends each event as one report."""
    HID_MAX = 127
    EDGE = 480                      # the height of the screen (VGA, 640 x 480): a move this long ends at an edge

    def __init__(self, pct):
        self.pct = pct
        self.r = [0, 0]             # the driver's remainders (rx, ry)
        self.lag = [0, 0]           # where the pointer is, less where it would be at 100 percent

    def pick(self, k, d):
        """the count for axis k whose scaled count is nearest d (the smaller count where two are as near)"""
        c = int(round((d * 100 - self.r[k]) / self.pct))
        best = None
        for v in range(c - 2, c + 3):
            v = max(-self.HID_MAX, min(self.HID_MAX, v))
            o, r = driver_speed(v, self.pct, self.r[k])
            key = (abs(o - d), abs(v))
            if best is None or key < best[0]:
                best = (key, v, o, r)
        return best[1:]

    def events(self, dx, dy, steps=8):
        """[(ex, ey), ...] the events of a move of steps x (dx, dy) at 100 percent"""
        at100 = [dx * steps, dy * steps]
        edge = [abs(t) >= self.EDGE for t in at100]
        step = -(-self.pct // 100)  # the most one count of the driver's can move
        want = [at100[k] + (step if at100[k] > 0 else -step) if edge[k] else at100[k] - self.lag[k]
                for k in (0, 1)]
        n = max(steps, -(-(max(abs(w) for w in want) * 100 // self.pct + 2) // (self.HID_MAX - 27)))
        got = [0, 0]
        out = []
        for i in range(1, n + 1):
            ev = []
            for k in (0, 1):
                to = (2 * want[k] * i + n) // (2 * n)   # the total due after event i, rounded
                v, o, self.r[k] = self.pick(k, to - got[k])
                got[k] += o
                ev.append(v)
            out.append(tuple(ev))
        self.lag = [0 if edge[k] else got[k] - want[k] for k in (0, 1)]
        return out


def speed_steps(steps, scaled, name):
    """send the named mouse's moves as events whose counts the driver scales back to the move's (SpeedMoves)"""
    if scaled is None:
        return list(steps)
    out = []
    for st in steps:
        if st[0] == "mouse" and st[1] == name:
            st = st[:4] + [scaled.events(st[2], st[3])]
        out.append(st)
    return out


def speed_key_checks(ck, ob, saved, log, helper):
    """saved None: --saved-speed none, no key in WIN.INI: nothing is sent, so no line at all."""
    if saved is None:
        any_line = len(re.findall(SPEED_ANY, log))
        ob["the driver's 'pointer speed set' lines"] = any_line
        ck["no saved speed: no 'pointer speed set' line in the driver's log after Windows started"] = any_line == 0
        return
    return speed_key_checks_n(ck, ob, saved, log, helper)


def speed_key_checks_n(ck, ob, saved, log, helper):
    """--saved-speed N (win3): WIN.INI's [RdcUsbWheel] RdcUsbMouseSpeed=N was there before Windows started, and the driver was
    loaded with no /SPEED switch. The wheel helper (RDCUWHL.EXE) sends the key through the interface's INT 2Fh call before it
    looks for the mouse driver (design record 0024 section 3.1), so the driver's log says "the pointer speed set to M" exactly
    once for a key in the range, and nothing for a key outside it or with no helper (nothing is sent). M is N rounded down to
    an even number: the driver keeps N / 2 and logs twice that (rdcuapid.c, rdcu_api_setopt; record 0007 section 13)."""
    said = re.findall(SPEED_SET, log)
    ob["the driver's 'pointer speed set' lines"] = said
    shown = saved // 2 * 2
    if helper and SPEED_LOW <= saved <= SPEED_HIGH:
        ck["the saved speed %d reached the driver: its log says the pointer speed set to %d, once" % (saved, shown)] = \
            said == [str(shown)] and len(re.findall(SPEED_ANY, log)) == 1
    else:
        ck["the saved speed %d not sent (%s): no 'pointer speed set' line in the driver's log" %
           (saved, "no helper" if not helper else "outside %d to %d" % (SPEED_LOW, SPEED_HIGH))] = \
            not re.findall(SPEED_ANY, log)


def sc_win3(g):
    """Windows 3.1 in standard mode or Windows 3.0 in real or standard mode (--wincmd,
    default WIN /3; WIN /S for standard mode) above RDCUDOS.SYS with this repository's mouse driver RDCUMOUS.DRV
    and its wheel helper RDCUWHL.EXE (design record 0006; roadmap tasks 6.2 and 6.3), on a
    base disk that holds Windows in C:\\WINDOWS: the two files copied into
    C:\\WINDOWS\\SYSTEM (--windrv, the build's out/win), SYSTEM.INI's mouse.drv set to
    rdcumous.drv, WIN.INI's load= the helper (not with --no-helper), MouseSpeed=0 (no
    acceleration, so that a count is a pixel) and run= Notepad with a file of 200 lines.
    A USB keyboard and a USB mouse; Windows typed on the PS/2 keyboard. In Windows, by
    screendumps: Notepad maximized by the USB keyboard; the USB mouse taken to the corner
    and onto Notepad's File menu, a click opening it; the pointer in the text, two notches
    down and two up (the text scrolled by the helper, and, from QEMU's trace, no cursor
    key made by the DOS driver while the helper runs; with --no-helper the notches as
    cursor keys); the PS/2 mouse moved; a line typed on the USB keyboard; Windows left
    by keys and the prompt back, the USB keyboard typing after it. Before Windows a DOS
    program resets the driver's INT 33h provider (MREAD R), and after it the USB mouse
    moved is read there again (record 0006, change M6). --late-mouse: the USB mouse
    plugged in at the prompt, so that SeaBIOS serves QEMU's PS/2 mouse, which the DOS
    driver reads through the BIOS for the Windows driver (change M7): the PS/2 mouse must
    move the pointer. --stale: WHLSTALE.EXE (whlstale.c, built with --watcom or WATCOM)
    loaded after the helper registers a window and destroys it unregistered, as a helper
    that died (change M8): the DOS driver's cursor keys must be back after its silence.
    Change M9: --ctmouse loads that DOS mouse driver before Windows; its pointing
    device's status (C2T Q) and the PICs' masks (C2T I) are read before and after
    Windows, and after it the PS/2 mouse must reach that driver again; with --failbios
    "" --fail-enable FAILBIOS.SYS fails the BIOS's enable while Windows starts (C2T M
    4), so that the taking is rolled back; --hold-ps2 holds the PS/2 mouse's left
    button while Windows is left, and releases it after: the driver's INT 33h provider
    must read no button; --interface runs C2T W (the interface's refusals) first.
    FAILBIOS.SYS's enable failure (mode 4) is for one call, the taking's own."""
    a, ck, ob = g.a, g.ck, g.ob
    cfg = ["DEVICE=C:\\DOS\\HIMEM.SYS", "DOS=HIGH", "FILES=40", "BUFFERS=20", "LASTDRIVE=Z",
           "SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", "DEVICE=C:\\DOS\\SETVER.EXE"]
    if not a.no_driver:
        if a.failbios is not None:      # below the driver in the chain of INT 15h
            cfg.append(("DEVICE=C:\\RDCU\\FAILBIOS.SYS " + a.failbios).rstrip())
        cfg.append("DEVICE=C:\\RDCU\\RDCUDOS.SYS" + (" " + a.switches if a.switches else ""))
    windrv = a.windrv or os.path.join(os.path.dirname(os.path.abspath(a.driver)), "win")
    sysini = H.get_file(a.base, "/WINDOWS/SYSTEM.INI").decode("cp437")
    winini = H.get_file(a.base, "/WINDOWS/WIN.INI").decode("cp437")
    if not a.stock_mouse:               # else Windows' own mouse driver, the measure
        sysini = ini_set(sysini, "boot", "mouse.drv", "rdcumous.drv")
        sysini = ini_set(sysini, "boot.description", "mouse.drv", "RDCUMOUS (reading)")
    load = "" if (a.no_helper or a.stock_mouse) else "rdcuwhl.exe"
    extra = {}
    if a.stale:
        load += " c:\\rdcu\\whlstale.exe"
        extra["/RDCU/WHLSTALE.EXE"] = whlstale_build(g)
    winini = ini_set(winini, "windows", "load", load.strip())
    # --stick: the file Notepad opens is on a USB stick plugged in at the prompt (the driver's
    # first letter, D:), and is saved there from Windows
    winini = ini_set(winini, "windows", "run", "notepad.exe " + ("d:\\lines.txt" if a.stick else "c:\\rdcu\\lines.txt"))
    winini = ini_set(winini, "windows", "MouseSpeed", "0")
    winini = ini_set(winini, "RdcUsbWheel", "RdcUsbWheelLines", "3")
    if a.saved_speed == "none":         # no saved speed: any key the base image has taken out
        winini = ini_del(winini, "RdcUsbWheel", "RdcUsbMouseSpeed")
    elif a.saved_speed is not None:     # the helper sends this saved speed (WIN.INI, before Windows starts)
        winini = ini_set(winini, "RdcUsbWheel", "RdcUsbMouseSpeed", str(int(a.saved_speed)))
    g.prepare(extra={"/CONFIG.SYS": ("\r\n".join(cfg) + "\r\n").encode("ascii"),
                     "/RDCU/LINES.TXT": W3_LINES.encode("ascii"),
                     "/WINDOWS/SYSTEM.INI": sysini.encode("cp437"),
                     "/WINDOWS/WIN.INI": winini.encode("cp437"),
                     "/WINDOWS/SYSTEM/RDCUMOUS.DRV": open(os.path.join(windrv, "RDCUMOUS.DRV"), "rb").read(),
                     "/WINDOWS/SYSTEM/RDCUWHL.EXE": open(os.path.join(windrv, "RDCUWHL.EXE"), "rb").read(),
                     **extra})
    g.r["config"] = cfg
    g.r["system.ini [boot] mouse.drv"] = "rdcumous.drv"
    g.r["win.ini"] = [ln for ln in winini.split("\r\n") if re.match(r"(?i)(load|run|mousespeed|rdcusb)", ln)]
    ctl, ports = layout(a.hc, 3 if a.stick else 2)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0],
                                              "usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1]]
    if a.late_mouse:                    # plugged in at the prompt: SeaBIOS serves the PS/2 mouse
        devs = devs[:-1]
    extra = []
    if a.stick:
        H.make_vol(os.path.join(g.dir, "stick1.img"), 32, False, {"LINES.TXT": W3_LINES.encode("ascii")}, "RDCUWIN3")
        extra = ["-drive", "if=none,id=sd1,format=raw,file=%s" % os.path.join(g.dir, "stick1.img")]
    g.start(devs, extra=extra)
    if a.no_driver:
        txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot")
        ck["prompt after boot, without the driver"] = ok
    elif not g.boot():
        return
    if a.late_mouse and not a.no_driver:
        ck["the USB mouse plugged in after the prompt: attached"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
    if a.stick:
        ls = plug_stick(g, "st1", "sd1", ports[2])
        ob["the stick's letter"] = ls
        ck["the stick plugged in at the prompt: D:"] = ls[:1] == ["D"]
    e9 = g.log()
    m = re.search(r"XMS block of (\d+) KB locked at physical ([0-9A-Fa-f]+)h", e9)
    ob["the driver's XMS block (KB, physical)"] = (int(m.group(1)), m.group(2)) if m else None
    if m and a.ram > 16:
        ck["the driver's XMS block above 16 MB"] = int(m.group(2), 16) >= 0x1000000
    ck["the HID core attached the keyboard and the mouse"] = \
        re.search(H.HIDDEV + "keyboard", e9) is not None and re.search(H.HIDDEV + "mouse", e9) is not None
    m = re.search(r"shell: the interface on INT 2Fh: multiplex id ([0-9A-F]{2})h", e9)
    ob["the interface's multiplex id"] = m.group(1) if m else None
    ck["the interface on INT 2Fh: a multiplex id taken"] = m is not None
    U, M, P = "vga1", "QEMU HID Mouse", "QEMU PS/2 Mouse"
    def c2t(arg, label):
        n0 = len(g.log())
        g.cmd(U, "C:\\RDCU\\C2T " + arg, ["C2T"], label, usb=True)
        lines = [ln.strip() for ln in g.log()[n0:].split("\n") if ln.strip().startswith("C2T ")]
        ob[label] = lines
        return lines[-1] if lines else ""
    if a.interface:
        w = c2t("W", "C2T W: the interface's refusals")
        ck["the interface: an end with no start, a nested start refused; the start and end done"] = \
            re.search(r"a=0001 b=0000 c=0001 d=0000", w) is not None
    if a.ctmouse:
        g.cmd(U, "C:\\RDCU\\CTMOUSE", ["ouse"], "CuteMouse loaded before Windows", usb=True)
    if not a.no_driver:                 # a DOS program resets the INT 33h provider before Windows
        g.mread(U, "DOS before Windows: INT 33h reset", "R", usb=True)
    if a.ctmouse:
        q0 = c2t("Q", "C2T Q before Windows")
        i0 = c2t("I", "C2T I before Windows")
    if a.fail_enable:
        c2t("M 4", "C2T M 4: the BIOS's enable made to fail")
    # the screen cleared on the PS/2 keyboard first, again where keys typed at once after
    # the prompt were lost (read with several guests at once)
    for _ in range(5):
        g.type(None, "CLS\n")
        time.sleep(3)
        if len([r for r in g.text() if r.strip()]) <= 2:
            break
    d2_0 = len(g.trace()[0])
    log_win = len(g.log())              # the speed check reads the log from Windows' start on
    pct = speed_scale(a)
    scaled = SpeedMoves(pct) if pct and pct != 100 else None   # the driver leaves 100 percent as it is

    def usb_moves(steps):
        return speed_steps(steps, scaled, M)

    g.type(None, a.wincmd + "\n")
    steps = [
        ["sleep", a.win_wait], ["shot", "windows started"],
        ["keys", U, "alt+spc"], ["sleep", 2], ["keys", U, "x"], ["sleep", 3], ["shot", "notepad maximized"],
        ["mouse", M, -60, -60], ["shot", "the pointer at the corner"],
        ["mouse", M, 2, 3], ["shot", "the pointer on the file menu"],
        ["button", M, "left"], ["sleep", 2], ["shot", "after a click on the file menu"],
        ["keys", U, "esc"], ["sleep", 1], ["keys", U, "esc"], ["sleep", 1],
        ["mouse", M, 35, 27], ["shot", "the pointer in the text"], ["trace", "before the wheel"],
        ["notch", M, "wheel-down"], ["sleep", 1], ["notch", M, "wheel-down"], ["sleep", 3],
        ["shot", "after two notches down"], ["trace", "after two notches down"],
        ["notch", M, "wheel-up"], ["sleep", 1], ["notch", M, "wheel-up"], ["sleep", 3],
        ["shot", "after two notches up"], ["trace", "after two notches up"],
        ["mouse", P, 15, 8], ["shot", "after the PS2 mouse moved"],
        ["type", U, "USB KEYS IN WINDOWS "], ["sleep", 2], ["shot", "typed in notepad"],
    ]
    pics, counts = run_steps(g, usb_moves(steps))
    ob["bytes written as from the keyboard and the auxiliary device (D2h, D3h), Up and Down strokes"] = counts
    diffs = {}

    def same(x, y):
        if x not in pics or y not in pics:
            return False
        n = pixels_differ(pics[x], pics[y])
        diffs["%s / %s" % (x, y)] = n
        return n is not None and n < W3_SAME
    ck["windows started: the picture changed from the prompt's"] = "windows started" in pics
    ck["the USB mouse moved the pointer to the corner"] = not same("notepad maximized", "the pointer at the corner")
    ck["the USB mouse moved the pointer onto the menu"] = not same("the pointer at the corner",
                                                                   "the pointer on the file menu")
    clicked = not same("the pointer on the file menu", "after a click on the file menu")
    ck["a click of the left button changed the picture (the menu)"] = clicked
    wheel_moved = not same("the pointer in the text", "after two notches down")
    ups = lambda k: counts.get(k, (0, 0, (0, 0)))[2]
    dn = (ups("after two notches down")[1] - ups("before the wheel")[1]) if counts else None
    up = (ups("after two notches up")[0] - ups("after two notches down")[0]) if counts else None
    ob["cursor keys the DOS driver made of the notches (Down, Up)"] = (dn, up)
    if a.no_helper or a.stock_mouse:
        ck["no helper: two notches down made cursor keys (Down strokes)"] = bool(dn)
    elif a.stale:
        ck["a stale window: the DOS driver's cursor keys back after its silence (Down or Up strokes)"] = bool(dn) or bool(up)
    else:
        ck["the helper: two notches down scrolled the text"] = wheel_moved
        ck["the helper: two notches up scrolled it back"] = same("the pointer in the text", "after two notches up")
        ck["the helper: no cursor key made of a notch by the DOS driver"] = dn == 0 and up == 0
    ps2_same = same("after two notches up", "after the PS2 mouse moved")
    ob["the PS/2 mouse moved: the picture unchanged"] = ps2_same
    if a.late_mouse and not a.stock_mouse:
        ck["the PS/2 mouse moved the pointer (through the BIOS, beside the USB mouse)"] = not ps2_same
    ck["text typed on the USB keyboard changed the picture"] = not same("after the PS2 mouse moved", "typed in notepad")
    ob["pixels that differ between two pictures"] = diffs
    def hold():                         # --hold-ps2: the PS/2 mouse's left button pressed and held,
        if a.hold_ps2:                  # once the box that ends Windows is up, before its Enter
            g.choose(P)
            g.q.cmd("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": "left"}}])
            time.sleep(1)
    # Windows left (--exit): on the USB keyboard, Notepad's File, Exit, not saved, and
    # Program Manager's File, Exit Windows, and Enter, Alt held before the letter; or by the
    # USB mouse, where Windows 3.1 in standard mode did not take those keys on these guests,
    # with Windows' own mouse driver as well
    EX = None if a.exit_ps2 else U      # --exit-ps2: Windows left on the PS/2 keyboard

    def alt(key):                       # Alt held first, the key in a report of its own
        g.down(EX, "alt")
        time.sleep(0.3)
        g.press(EX, key)
        time.sleep(0.2)
        g.up(EX, "alt")
        time.sleep(2)
    if a.stick:                         # Notepad's File, Save: the file written back to the stick
        alt("f")
        run_steps(g, [["keys", EX or "", "s"], ["sleep", 6], ["shot", "saved to the stick"]])
    if a.exit == "mouse":
        # by the USB mouse (MouseSpeed=0: a count a pixel): Notepad's File menu clicked, its
        # Exit clicked, not saved; Program Manager's control-menu box at (80, 61), where
        # Windows 3.1 puts the window on these guests, double-clicked, and Enter
        def dclick():
            for down in (True, False, True, False):
                g.q.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}])
                time.sleep(0.06)
        run_steps(g, usb_moves([["mouse", M, -60, -60], ["mouse", M, 2, 3], ["button", M, "left"], ["sleep", 2],
                      ["mouse", M, 2, 19], ["button", M, "left"], ["sleep", 3], ["keys", U, "n"], ["sleep", 4],
                      ["shot", "notepad closed"], ["mouse", M, -60, -60], ["mouse", M, 10, 8]]))
        g.choose(M)
        dclick()
        run_steps(g, [["sleep", 4], ["shot", "the box that asks before ending"], ["keys", U, "ret"], ["sleep", 3]])
    else:
        alt("f")
        # N: not saved; with --stick the file was saved and Notepad asks nothing
        run_steps(g, [["keys", EX or "", "x"], ["sleep", 3]] + ([] if a.stick else [["keys", EX or "", "n"]]) +
                     [["sleep", 4], ["shot", "notepad closed"]])
        alt("f")
        run_steps(g, [["keys", EX or "", "x"], ["sleep", 4], ["shot", "the box that asks before ending"]])
        hold()
        run_steps(g, [["keys", EX or "", "ret"], ["sleep", 3]])

    def prompt(timeout):
        t1 = time.time()
        while time.time() - t1 < timeout:
            if g.prompt_back(g.text()):
                return True
            if g.proc.poll() is not None:
                break
            time.sleep(0.5)
        return False
    back = prompt(60)
    if not back:                        # the box not opened by File, Exit: Alt+F4 and Enter
        png_shot(g, "still in windows")
        alt("f4")
        run_steps(g, [["sleep", 2], ["shot", "the box after alt f4"], ["keys", EX or "", "ret"], ["sleep", 3]])
        back = prompt(60)
    g.shot("after Windows")
    ck["Windows left: the prompt back"] = back
    ob["bytes written as from the keyboard during Windows"] = len(g.trace()[0]) - d2_0
    loads = len(re.findall(r"shell: the interface on INT 2Fh", g.log()))
    ob["the driver's loadings (a restart loads it again)"] = loads
    if not a.no_driver:
        ck["no restart: the driver loaded once"] = loads == 1
    if back:
        g.cmd(U, "ECHO USB.KBD.AFTER.WINDOWS", ["USB.KBD.AFTER.WINDOWS"], "a line typed on the USB keyboard after Windows",
              usb=True)
        if a.hold_ps2:                  # released, and the buttons read before the USB mouse reports again
            g.choose(P)
            g.q.cmd("input-send-event", events=[{"type": "btn", "data": {"down": False, "button": "left"}}])
            time.sleep(1)
            r = g.mread(U, "DOS after Windows: INT 33h, the buttons", "", usb=True)
            ob["INT 33h after Windows: the buttons"] = r.get("b")
            ck["INT 33h after Windows: no PS/2 button left pressed"] = r.get("b") == 0
        if a.fail_enable:
            c2t("M 0", "C2T M 0: the BIOS's enable answered again")
        if a.ctmouse:
            q1 = c2t("Q", "C2T Q after Windows")
            i1 = c2t("I", "C2T I after Windows")
            ck["the pointing device's status after Windows as before it (C2T Q)"] = bool(q0) and q0 == q1
            ck["the PICs' masks after Windows as before it (C2T I)"] = bool(i0) and i0 == i1
            g.mread(U, "DOS after Windows: INT 33h, no reset, before the PS/2 mouse", "", usb=True)
            g.choose(P)
            g.move(10, 0)
            r = g.mread(U, "DOS after Windows: the PS/2 mouse moved", "", usb=True)
            ob["the DOS mouse driver after Windows: the PS/2 mouse's motion counted"] = (r.get("mx"), r.get("my"))
            ck["the PS/2 mouse reaches the DOS mouse driver after Windows"] = bool(r.get("mx"))
        if not a.no_driver:             # the provider reset before Windows reads the mouse again
            g.choose(M)
            g.move(10, 0)
            r = g.mread(U, "DOS after Windows: INT 33h, no reset", "", usb=True)
            ob["INT 33h after Windows: the motion counted"] = (r.get("mx"), r.get("my"))
            ck["INT 33h after Windows: the USB mouse's motion read (the mailbox filled again)"] = bool(r.get("mx"))
    if back and a.stick:
        g.cmd(U, "DIR D:", ["LINES"], "DIR of the stick after Windows", usb=True)
    if a.saved_speed is not None:
        speed_key_checks(ck, ob, None if a.saved_speed == "none" else int(a.saved_speed), g.log()[log_win:], not (a.no_helper or a.stock_mouse))
    g.ending()


def sc_win3_after(g):
    """--stick: the file Notepad saved to the stick in Windows, read on the host"""
    if not g.a.stick:
        return
    try:
        got = H.get_vol(os.path.join(g.dir, "stick1.img"), "LINES.TXT")
    except Exception as e:
        got = None
        g.r["host_error"] = str(e)
    g.ob["host: LINES.TXT on the stick, its first 80 bytes"] = (got or b"")[:80].decode("cp437", "replace")
    g.ck["host: LINES.TXT saved to the stick from Windows holds the line typed there"] = \
        got is not None and b"USB KEYS IN WINDOWS" in got.upper()     # typed without Shift


def win16_build(g, name):
    """NAME.EXE from name.c by Open Watcom 2's wcc and wlink (--watcom, else WATCOM)"""
    w = g.a.watcom or rdcukit.watcom()
    env = dict(os.environ, WATCOM=w, INCLUDE=os.path.join(w, "h", "win") + os.pathsep + os.path.join(w, "h"))
    env["PATH"] = os.pathsep.join([os.path.join(w, "binnt64"), os.path.join(w, "binnt"), env.get("PATH", "")])
    subprocess.check_call([os.path.join(w, "binnt64", "wcc.exe"), "-q", "-ml", "-zw", "-bt=windows", "-ox", "-s", "-wx",
                           "-fo=%s.obj" % name, os.path.join(HERE, name + ".c")], cwd=g.dir, env=env)
    exe = name.upper() + ".EXE"
    subprocess.check_call([os.path.join(w, "binnt64", "wlink.exe"), "system", "windows", "name", exe,
                           "option", "quiet", "file", name + ".obj"], cwd=g.dir, env=env)
    data = open(os.path.join(g.dir, exe), "rb").read()
    g.r.setdefault("programs", {})[exe] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    return data


def tree_files(img, top):
    """every file under the folder top of a base image's FAT volume (only read): {path: bytes},
    and the folders"""
    files, dirs = {}, []
    fs = H.PyFatFS(img, offset=H.part_offset(img), read_only=True)
    try:
        dirs = list(fs.walk.dirs(top))
        for f in fs.walk.files(top):
            with fs.openbin(f, "r") as h:
                files[f] = h.read()
    finally:
        fs.close()
    return files, [top] + sorted(dirs)


def win_setup(g, U):
    """Windows' own Setup run from the DOS prompt (C:\\WINDOWS\\SETUP.EXE, in text mode), every key
    from the USB keyboard: the mouse's line chosen, "Other" taken, the folder C:\\RDCU\\OEM given for
    the manufacturer's disk, the mouse it names taken, the changes accepted. Returns the names it listed"""
    ck, ob = g.ck, g.ob

    def wait(pattern, label, timeout=60):
        t0 = time.time()
        while time.time() - t0 < timeout:
            txt = g.text()
            if any(re.search(pattern, r) for r in txt):
                time.sleep(1)
                return g.shot(label)
            time.sleep(0.5)
        g.shot(label + "-timeout")
        ck["Setup: " + label] = False
        return None
    g.type(U, "CD \\WINDOWS\n")
    time.sleep(1)
    g.type(U, "SETUP\n")
    txt = wait(r"^\W*Mouse:", "the list of the system's parts")
    if txt is None:
        return None
    row = next(i for i, r in enumerate(txt) if re.match(r"\W*Mouse:", r))
    ob["Setup: the mouse's line before"] = txt[row].strip()
    # the bar stands on the line below the list of parts: up once for each line from the mouse's on but it
    ups = len([r for r in txt[row:] if re.match(r"\W*[A-Z][A-Za-z ()]+: +\S", r)]) - 1
    for _ in range(ups):
        g.press(U, "up")
        time.sleep(0.4)
    g.shot("the mouse's line")
    g.press(U, "ret")
    if wait(r"(?i)No mouse or other|Microsoft, or IBM PS/2", "the list of mice") is None:
        return None
    for _ in range(14):                 # the list's end: "Other"
        g.press(U, "down")
        time.sleep(0.3)
    txt = g.shot("the list's end")
    ck["Setup: the list's last line offers a manufacturer's disk"] = any(re.search(r"(?i)^\W*Other", r) for r in txt)
    g.press(U, "ret")
    if wait(r"(?i)[A-B]:\\", "the disk asked for") is None:
        return None
    for _ in range(8):
        g.press(U, "backspace")
    g.type(U, "C:\\RDCU\\OEM")
    g.shot("the folder typed")
    g.press(U, "ret")
    txt = wait(r"\(RDC\)", "the manufacturer's mice")
    if txt is None:
        return None
    names = [re.sub(r"[^ -~]|[|*]", " ", r).strip() for r in txt if "(RDC)" in r]
    ob["Setup: the mouse as its list names it"] = names
    g.press(U, "ret")
    time.sleep(3)

    def ask():                          # Windows 3.0's Setup asks for the disk by the name [disks] gives it
        if not any("insert the: " in r for r in g.text()):
            return
        g.shot("the disk asked for by name")
        ob["Setup: the disk asked for by name"] = ob.get("Setup: the disk asked for by name", 0) + 1
        for _ in range(16):
            g.press(U, "backspace")
        g.type(U, "C:\\RDCU\\OEM")
        g.shot("the folder typed again")
        g.press(U, "ret")
        time.sleep(4)
    ask()
    txt = wait(r"^\W*Mouse:", "the list with the new mouse")
    if txt is None:
        return names
    ob["Setup: the mouse's line after"] = next(r.strip() for r in txt if re.match(r"\W*Mouse:", r))
    ck["Setup: the mouse's line names it"] = "(RDC)" in ob["Setup: the mouse's line after"]
    g.press(U, "ret")
    t0 = time.time()
    while time.time() - t0 < 120:       # files copied; a question answered by Enter, its screen kept
        txt = g.text()
        if g.prompt_back(txt):
            break
        g.shot("after the changes were accepted")
        ask()
        g.press(U, "ret")
        time.sleep(4)
    ck["Setup: the prompt back"] = g.prompt_back(g.text())
    g.type(U, "CD \\\n")
    time.sleep(1)
    return names


W3_TAB = ((0x4000, 0x2000), (0, 0), (0x7FFF, 0x7FFF), (0x7FFF, 0), (0x2000, 0x6000))


def sc_win3in(g):
    """Windows 3.1 in standard mode or 3.0 in real or standard mode (--wincmd) with RDCUMOUS.DRV, the
    positions, buttons and keys read by a Windows program instead of from pictures (design record
    0006, section 11; roadmap task 6.2): W3LOG.EXE (w3log.c, built with --watcom or WATCOM), started by
    WIN.INI's run=, writes a line for each button and key it gets. --setup: the driver installed by
    Windows' own Setup at the DOS prompt, from a folder that holds OEMSETUP.INF and RDCUMOUS.DRV,
    SYSTEM.INI not touched by the script; without it SYSTEM.INI written as in win3. In Windows: the
    USB mouse taken to the corner and moved by a known count, its left and right buttons; the fourth
    and fifth buttons (Alt+Left, Alt+Right); a tablet plugged in, or with --tablet-first from boot, its
    left button at five places; the mouse again from where the tablet left it; with --setup Windows'
    own Setup started over it, for its picture; Q ends Windows.
    --no-driver: the measure, Windows as it is with no USB driver, started and Q alone typed.
    --windows-from IMG: C:\\WINDOWS copied from that base image into the run's disk (FreeDOS)."""
    a, ck, ob = g.a, g.ck, g.ob
    windrv = a.windrv or os.path.join(os.path.dirname(os.path.abspath(a.driver)), "win")
    src = a.windows_from or a.base
    sysini = H.get_file(src, "/WINDOWS/SYSTEM.INI").decode("cp437")
    winini = H.get_file(src, "/WINDOWS/WIN.INI").decode("cp437")
    drv = open(os.path.join(windrv, "RDCUMOUS.DRV"), "rb").read()
    put, dirs = tree_files(src, "/WINDOWS") if a.windows_from else ({}, [])
    if a.no_driver:                     # the measure: Windows as it is, no USB driver
        pass
    elif a.setup:
        dirs = dirs + ["/RDCU/OEM"]
        put["/RDCU/OEM/RDCUMOUS.DRV"] = drv
        put["/RDCU/OEM/OEMSETUP.INF"] = open(os.path.join(windrv, "OEMSETUP.INF"), "rb").read()
    else:
        sysini = ini_set(sysini, "boot", "mouse.drv", "rdcumous.drv")
        sysini = ini_set(sysini, "boot.description", "mouse.drv", "RDCUMOUS (reading)")
        put["/WINDOWS/SYSTEM/RDCUMOUS.DRV"] = drv
        put["/WINDOWS/SYSTEM.INI"] = sysini.encode("cp437")
    winini = ini_set(winini, "windows", "load", "" if a.no_helper or a.no_driver else "rdcuwhl.exe")
    winini = ini_set(winini, "windows", "run", "c:\\rdcu\\w3log.exe")
    winini = ini_set(winini, "windows", "MouseSpeed", "0")
    put["/WINDOWS/WIN.INI"] = winini.encode("cp437")
    put["/WINDOWS/SYSTEM/RDCUWHL.EXE"] = open(os.path.join(windrv, "RDCUWHL.EXE"), "rb").read()
    first = {"/RDCU/W3LOG.EXE": win16_build(g, "w3log")}
    if a.system == "msdos622":
        cfg = ["DEVICE=C:\\DOS\\HIMEM.SYS", "DOS=HIGH", "FILES=40", "BUFFERS=20", "LASTDRIVE=Z",
               "SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P", "DEVICE=C:\\DOS\\SETVER.EXE"] + \
              ([] if a.no_driver else ["DEVICE=C:\\RDCU\\RDCUDOS.SYS"])
        first["/CONFIG.SYS"] = ("\r\n".join(cfg) + "\r\n").encode("ascii")
    g.prepare(extra=first, driver=not a.no_driver)      # makes C:\RDCU
    if a.system == "msdos622":
        g.r["config"] = cfg
    view, fs = H._overlay_fs(g.disk, False)
    try:
        for d in dirs:
            if not fs.exists(d):
                fs.makedir(d)
        for k, v in put.items():
            H.writable(fs, k)
            with fs.openbin(k, "w") as f:
                f.write(v)
    finally:
        fs.close()
    view.commit(os.path.dirname(os.path.abspath(g.disk)))
    ctl, ports = layout(a.hc, 3)
    devs = ["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]]
    if not a.late_mouse:
        devs += ["usb-mouse,id=ptr,bus=hc0.0,port=%s" % ports[1]]
    if a.tablet_first:
        devs += ["usb-tablet,id=tab,bus=hc0.0,port=%s" % ports[2]]
    g.start(devs)
    if a.no_driver:                     # keys on the PS/2 keyboard; Windows started and Q, no more
        _, ck["prompt after boot, without the driver"] = g.wait_screen(re.escape(H.MARK), 300, "boot")
        g.type(None, a.wincmd + "\n")
        time.sleep(a.win_wait)
        png_shot(g, "windows started")
        g.press(None, "q", hold=0.15)
        time.sleep(15)
        g.shot("after Windows")
        return
    if not g.boot():
        return
    if a.late_mouse:
        ck["the USB mouse plugged in after the prompt: attached"] = g.plug(
            H.HIDDEV + "mouse", driver="usb-mouse", id="ptr", bus="hc0.0", port=ports[1])
    U, M, T = "vga1", "QEMU HID Mouse", "QEMU HID Tablet"
    if a.setup and not win_setup(g, U):
        g.ending()
        return
    for _ in range(5):
        g.type(U, "CLS\n")
        time.sleep(3)
        if len([r for r in g.text() if r.strip()]) <= 2:
            break
    g.type(U, a.wincmd + "\n")
    time.sleep(a.win_wait)
    png_shot(g, "windows started")

    def click(button):
        g.button(button, True)
        g.button(button, False)
        time.sleep(1)
    # each step makes one line of W3LOG.TXT, read in this order by sc_win3in_after
    g.choose(M)
    g.move(-60, -60, 16)
    click("left")
    g.move(20, 10)
    click("right")
    click("side")
    click("extra")
    if not a.tablet_first:
        g.q.cmd("device_add", driver="usb-tablet", id="tab", bus="hc0.0", port=ports[2])
        time.sleep(8)
    for x, y in W3_TAB:
        g.choose(T)
        g.place(x, y)
        click("left")
    g.choose(M)
    g.move(5, -3)
    click("left")
    g.press(U, "x", hold=0.15)
    time.sleep(1)
    if a.setup:                         # Windows' own Setup in Windows: the name it shows, by eye
        g.press(U, "s", hold=0.15)
        time.sleep(12)
        png_shot(g, "Setup in Windows")
        g.press(U, "alt", "f4", hold=0.15)
        time.sleep(4)
    png_shot(g, "before the end")
    g.press(U, "q", hold=0.15)
    t0, back = time.time(), False
    while time.time() - t0 < 60 and not back:
        back = g.prompt_back(g.text())
        time.sleep(0.5)
    g.shot("after Windows")
    ck["Windows left: the prompt back"] = back
    ck["no restart: the driver loaded once"] = len(re.findall(r"shell: the interface on INT 2Fh", g.log())) == 1
    if back:
        g.cmd(U, "ECHO USB.KBD.AFTER.WINDOWS", ["USB.KBD.AFTER.WINDOWS"],
              "a line typed on the USB keyboard after Windows", usb=True)
    g.ending()


def sc_win3in_after(g):
    """W3LOG.TXT and SYSTEM.INI read on the host"""
    ck, ob = g.ck, g.ob
    try:
        log = (H.get_file(g.disk, "/RDCU/W3LOG.TXT") or b"").decode("cp437").split("\r\n")
        ini = (H.get_file(g.disk, "/WINDOWS/SYSTEM.INI") or b"").decode("cp437").split("\r\n")
        drv = H.get_file(g.disk, "/WINDOWS/SYSTEM/RDCUMOUS.DRV")
    except Exception as e:
        g.r["host_error"] = str(e)
        ck["host: the run's disk read"] = False
        return
    lines = [ln for ln in log if ln]
    ob["W3LOG.TXT"] = lines
    ob["SYSTEM.INI: the mouse's lines"] = [ln for ln in ini if re.match(r"(?i)\s*mouse", ln)]
    windrv = g.a.windrv or os.path.join(os.path.dirname(os.path.abspath(g.a.driver)), "win")
    if g.a.setup:
        ck["Setup: the driver copied, the build's bytes"] = \
            drv == open(os.path.join(windrv, "RDCUMOUS.DRV"), "rb").read()
        ck["Setup: SYSTEM.INI's [boot] mouse.drv"] = any(re.match(r"(?i)mouse\.drv=rdcumous\.drv$", ln.strip()) for ln in ini)
        ck["Setup: SYSTEM.INI's [386Enh] mouse"] = any(re.match(r"(?i)mouse=\*vmd$", ln.strip()) for ln in ini)
    m = re.match(r"SCREEN (\d+) (\d+) ([ESR]) (\d+)\.(\d+)", lines[0]) if lines else None
    ck["W3LOG.EXE ran"] = m is not None
    if not m:
        return
    ob["the mode Windows runs in"] = m.group(3)
    ob["Windows' version"] = m.group(4) + "." + m.group(5)
    w30 = m.group(4) + "." + m.group(5) < "3.10"
    if g.a.no_driver:
        return
    cx, cy = int(m.group(1)), int(m.group(2))
    want = [("LB", 0, 0), ("RB", 160, 80), ("SYS", 0x25), ("SYS", 0x27)]
    want += [("LB", x * (cx - 1) // 0x7FFF, y * (cy - 1) // 0x7FFF) for x, y in W3_TAB]
    want += [("LB", want[-1][1] + 40, want[-1][2] - 24), ("KEY", 0x58)] + ([("KEY", 0x53)] if g.a.setup else []) + [("KEY", 0x51)]
    names = ["the mouse's left button at the corner", "the mouse's right button 160 right, 80 down",
             "the fourth button: Alt+Left", "the fifth button: Alt+Right"] + \
            ["the tablet's left button, place %d" % i for i in range(1, 6)] + \
            ["the mouse again from the tablet's place", "X from the USB keyboard"] + \
            (["S from the USB keyboard"] if g.a.setup else []) + ["Q from the USB keyboard"]
    if w30:                             # Windows 3.0's USER has no keybd_event (issue 0010): no line
        want, names = want[:2] + want[4:], names[:2] + names[4:]
        ck["the fourth and fifth buttons: no key on Windows 3.0 (issue 0010)"] = \
            not [ln for ln in lines if ln.startswith("SYS ")]
    # Alt itself is a line of its own (virtual key 12h), left out of the order
    got = [ln.split() for ln in lines[1:] if not re.match(r"(SYS|KEY) 12 ", ln)]
    ob["lines beyond those expected"] = len(got) - len(want)
    ck["as many lines as steps"] = len(got) == len(want)
    for i, (w, n) in enumerate(zip(want, names)):
        ok = False
        if i < len(got) and got[i][0] == w[0]:
            if len(w) == 2:
                ok = int(got[i][1], 16) == w[1]
            else:                       # a pixel each way for the rounding of a tablet's place
                tol = 0 if "mouse's" in n else 1
                ok = abs(int(got[i][1]) - w[1]) <= tol and abs(int(got[i][2]) - w[2]) <= tol
        ck[n] = ok
        if not ok:
            ob["expected: " + n] = list(w)


def config32(g, slot, at, write=None):
    """a dword of the configuration space of function 0 of a device on bus 0, the guest
    stopped for it and its own address in port CF8h put back"""
    g.q.cmd("stop")
    try:
        old = int(g.hmp("i/w 0xcf8").split("=")[1], 16)
        g.hmp("o/w 0xcf8 0x%08x" % (0x80000000 | slot << 11 | at))
        if write is not None:
            g.hmp("o/w 0xcfc 0x%08x" % write)
        v = int(g.hmp("i/w 0xcfc").split("=")[1], 16)
        g.hmp("o/w 0xcf8 0x%08x" % old)
    finally:
        g.q.cmd("cont")
    return v


def silence(g, slot, rom_slot):
    """every register of the controller reads all ones from here on and no write reaches it. Its
    decode is turned off; a UHCI's ports then read so by themselves, where QEMU's memory that no
    device answers reads zeros: over its place goes the expansion ROM, all ones, of another device."""
    cmd = config32(g, slot, 4) & 0xFFFF
    config32(g, slot, 4, cmd & ~3)
    if rom_slot:
        config32(g, rom_slot, 0x30, (config32(g, slot, 0x10) & 0xFFFFF000) | 1)
        config32(g, rom_slot, 4, (config32(g, rom_slot, 4) & 0xFFFF) | 2)
    return cmd


def windows_box(g):
    """--wincmd typed with COMMAND.COM behind it, so that Windows starts with a DOS box on the
    whole screen: 1 once its prompt is there"""
    g.type(None, "CLS\n")
    time.sleep(1)
    g.q.cmd("query-status")
    g.r["resets before Windows"] = len(g.q.reset_times)
    g.type(None, g.a.wincmd + " C:\\COMMAND.COM\n")
    t0, up = time.time(), False
    while time.time() - t0 < 180 and not up:
        time.sleep(1)
        rows = [x for x in g.text() if x.strip()]
        up = any("MS-DOS(R) Version" in x for x in rows) and g.prompt_back(rows)
    g.ck["a DOS box in Windows"] = up
    g.one_by_one = "/S" in g.a.wincmd.upper()
    if not up:
        png_shot(g, "no DOS box")
    time.sleep(5)
    return up


def windows_left(g):
    """the DOS box closed, Windows left by Alt+F4 and Enter: 1 once DOS's prompt is back"""
    g.type(None, "EXIT\n")
    g.one_by_one = False
    time.sleep(6)
    png_shot(g, "Windows")
    g.press(None, "alt", "f4")
    time.sleep(3)
    g.press(None, "ret")
    t0, back = time.time(), False
    while time.time() - t0 < 120 and not back:
        time.sleep(0.5)
        back = g.prompt_back(g.text())
    g.shot("after Windows")
    g.q.cmd("query-status")                     # reads the events before its answer
    g.ck["Windows left: the prompt back"] = back and len(g.q.reset_times) == g.r["resets before Windows"]
    if not back:
        png_shot(g, "no prompt")
    return back


def with_windows_image(g, extra):
    """the enhanced mode part that --switches names by /WINVXD:, put where the driver looks"""
    image = re.search(r"/WINVXD:(30|31)", g.a.switches.upper())
    if image:
        name = {"30": "RDCUW30.386", "31": "RDCUENH.386"}[image.group(1)]
        folder = g.a.windrv or os.path.join(os.path.dirname(os.path.abspath(g.a.driver)), "win")
        with open(os.path.join(folder, name), "rb") as f:
            extra["/RDCU/" + name] = f.read()
    return extra


def other_copy(g, L, tag, k="A"):
    """bytes no earlier step wrote, to a new file on drive L, compared there"""
    g.cmd(None, "COPY C:\\RDCU\\G64K%s.BIN %s:\\NEW%s.BIN" % (k, L, k), ["copied|=>>"], "%s: 64 KB written to %s:" % (tag, L))
    g.cmd(None, "FC /B C:\\RDCU\\G64K%s.BIN %s:\\NEW%s.BIN" % (k, L, k), ["no differences"], "%s: 64 KB compared on %s:" % (tag, L), 120)


def sc_gone(g):
    """A controller whose registers all read ones from some moment on, as one that stops answering
    (design record 0064): --hc with a USB keyboard and a stick, another controller with a second
    stick, at the prompt, or with --wincmd given in a DOS box of Windows. Read: bus mastering of
    the first turned off and kept off, the second stick read and written on, a drive letter of the
    first answered with an error and no hang, and a warm restart that starts both again."""
    a, ck, ob = g.a, g.ck, g.ob
    extra = with_windows_image(g, {"/RDCU/F1K.BIN": H.gen_data(1024, 11), "/RDCU/F64K.BIN": H.gen_data(65536, 12)})
    g.prepare(extra=extra)
    H.put_files(g.disk, {"/RDCU/G64KA.BIN": H.gen_data(65536, 21), "/RDCU/G64KB.BIN": H.gen_data(65536, 22)})
    model = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci", "xhci": "qemu-xhci", "nec": "nec-usb-xhci"}
    other = "ohci" if a.hc == "uhci" else "uhci"
    rom = os.path.join(g.dir, "ones.rom")
    with open(rom, "xb") as f:
        f.write(b"\xff" * (0x4000 if a.hc in ("xhci", "nec") else 0x1000))
    sticks = [os.path.join(g.dir, "stick%d.img" % n) for n in (1, 2)]
    for n, s in enumerate(sticks):
        H.make_vol(s, 32, False, {"FIRST.TXT": b"RDCU stick %d\r\n" % (n + 1)}, "RDCUGONE%d" % (n + 1))
    devs = ["secondary-vga,id=vga1", model[a.hc] + ",id=hc0,addr=5", model[other] + ",id=hc1,addr=6",
            "pci-testdev,addr=7,romfile=%s" % rom.replace(",", ",,"),
            "usb-kbd,id=kbd,bus=hc0.0,port=1,display=vga1"]
    g.start(devs, extra=[x for n in (1, 2) for x in ("-drive", "if=none,id=sd%d,format=raw,file=%s" % (n, sticks[n - 1]))])
    if not g.boot():
        return
    P, win = None, a.wincmd
    n0 = len(letters_since(g, 0))
    for n, port in ((1, "2"), (2, "1")):
        g.q.cmd("device_add", driver="usb-storage", id="st%d" % n, drive="sd%d" % n, bus="hc%d.0" % (n - 1), port=port)
        t0 = time.time()
        while time.time() - t0 < 40 and len(letters_since(g, n0)) < n:
            time.sleep(0.3)
    time.sleep(3)
    ls = ob["letters given"] = letters_since(g, n0)
    ck["a letter for each stick"] = len(ls) == 2
    if len(ls) != 2:
        return
    L1, L2 = ls
    stor_copy(g, L1, "before, the first controller")
    stor_copy(g, L2, "before, the other controller")

    if win:
        if not windows_box(g):
            return
        stor_copy(g, L1, "in Windows, the first controller", " /Y")
        stor_copy(g, L2, "in Windows, the other controller", " /Y")
    bm = lambda: bool(config32(g, 5, 4) & 4)
    ck["bus mastering on before"] = bm()
    mark = len(g.log())
    ob["the command register before"] = "%04x" % silence(g, 5, 0 if a.hc == "uhci" else 7)
    if a.hc != "uhci":
        at = config32(g, 5, 0x10) & 0xFFFFF000
        ob["the first registers now"] = g.hmp("xp/4xw 0x%x" % at).strip()
        ck["the registers read all ones"] = ob["the first registers now"].count("0xffffffff") == 4
    t0 = time.time()
    while time.time() - t0 < 60 and bm():
        time.sleep(0.3)
    ck["bus mastering turned off"] = not bm()
    ob["seconds until then, at most"] = round(time.time() - t0, 1)
    g.press("vga1", "shift")                    # a report that cannot come any more
    other_copy(g, L2, "after, the other controller")
    g.cmd(P, "ECHO STILL.HERE", ["STILL.HERE"], "the PS/2 keyboard after")
    g.type(P, "CLS\n")
    time.sleep(1)
    kind, rows = dir_kind(g, P, L1, "DIR of the first controller's stick after")
    ob["DIR of the first controller's stick after"] = [kind, rows]
    ck["the silent controller's letter answered with an error"] = kind in ("invalid", "critical")
    time.sleep(10)
    ck["bus mastering still off"] = not bm()
    ob["the driver's lines"] = [x.strip() for x in g.log()[mark:].split("\n")
                                if x.strip() and "figures" not in x and "blk: read" not in x][:30]
    if win:
        if not windows_left(g):
            return
        ob["the screen after Windows"] = [x for x in g.text() if x.strip()][-6:]
        time.sleep(8)
        # the driver writes the saved Command register back as it starts afresh, and that turns the
        # decode on again here: the controller answers and is started, else it stays cut off
        back = config32(g, 5, 4) & 3
        ob["the first controller answers again after Windows"] = bool(back)
        ck["after Windows: started again, or still cut off"] = bm() == bool(back)
        other_copy(g, L2, "after Windows, the other controller", "B")
        g.r["gone_win"] = True
    e9 = g.log()
    ck["no exception"] = "EXCEPTION" not in e9
    ck["the PC did not restart by itself"] = e9.count(H.BANNER4) == 1
    g.press(P, "ctrl", "alt", "delete")
    time.sleep(3)
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot2")
    ck["Ctrl+Alt+Del: the prompt again"] = ok and g.log().count(H.BANNER4) == 2
    if ok:
        time.sleep(5)
        ck["bus mastering on after the restart"] = bm()
        g.cmd("vga1", "ECHO USB.AGAIN", ["USB.AGAIN"], "the USB keyboard after the restart")
        for name in ("F64K.BIN",):              # both sticks, by the letters they have now
            for n, L in enumerate("DE", 1):
                g.cmd(P, "FC /B C:\\RDCU\\%s %s:\\W64K.BIN" % (name, L), ["no differences"], "after the restart, stick %d: compared" % n, 120)


def sc_gone_after(g):
    """what the other controller's stick holds, on the host"""
    s = os.path.join(g.dir, "stick2.img")
    for name, want in [("W1K.BIN", H.gen_data(1024, 11)), ("W64K.BIN", H.gen_data(65536, 12)), ("NEWA.BIN", H.gen_data(65536, 21))] + \
            ([("NEWB.BIN", H.gen_data(65536, 22))] if g.r.get("gone_win") else []):
        try:
            got = H.get_vol(s, name)
        except Exception as e:
            got = None
            g.r.setdefault("host_errors", {})[name] = str(e)
        g.ck["host: the other controller's stick: %s holds its bytes" % name] = got == want


def burst(g, dev, text, rate):
    """text typed on one keyboard as a scanner sends it: rate keys a second, each down for half its time"""
    t0 = last = time.perf_counter()
    for i, ch in enumerate(text):
        for j, down in enumerate((True, False)):
            left = t0 + (i + j / 2) / rate - time.perf_counter()
            if left > 0:
                time.sleep(left)
            g.q.cmd("input-send-event", device=dev, events=[kev(qcodes(ch)[0], down)])
            now = time.perf_counter()
            g.r["longest gap"] = max(g.r.get("longest gap", 0), round((now - last) * 1000, 1))
            last = now
    return round(len(text) / (time.perf_counter() - t0), 1)


def sc_burst(g):
    """Keys that come as from a barcode scanner, --key-rate a second, on a USB keyboard (design record
    0003): codes of 13, 20, 40 and 100 characters at the prompt, codes with Enter in MS-DOS EDIT, that
    editor's menu by Alt+F twenty times, and Ctrl+Alt+Del right behind a burst."""
    a, ck, ob = g.a, g.ck, g.ob
    ctl, ports = layout(a.hc, 1)
    g.prepare()
    g.start(["secondary-vga,id=vga1"] + ctl + ["usb-kbd,id=kbd,bus=hc0.0,port=%s,display=vga1" % ports[0]])
    U = "vga1"
    if not g.boot():
        return
    g.cmd(U, "ECHO USB", ["USB"], "the USB keyboard")
    chars = "0123456789abcdefghijklmnopqrstuvwxyz"
    arrived, rates = {}, []

    def line(after):
        t = "".join(x.ljust(80) for x in g.text())
        i = t.lower().rfind(after)
        return "" if i < 0 else t[i + len(after):].split(" ")[0].lower()

    for n in (13, 20, 40, 100):
        for k in range(1 if n == 100 else 5):
            want = "".join(chars[(i * 7 + k) % 36] for i in range(n))
            g.type(None, "CLS\n")
            time.sleep(1)
            g.type(None, "REM ")
            time.sleep(0.5)
            rates.append(burst(g, U, want, a.key_rate))
            time.sleep(4)
            got = line(">rem ")
            arrived.setdefault(str(n), []).append("whole" if got == want else "%d: %s" % (len(got), got))
            g.type(None, "\n")
            time.sleep(1)
    ob["codes at the prompt"], ob["keys a second, as sent"] = arrived, [min(rates), max(rates)]
    for n, v in arrived.items():
        ck["at the prompt: every code of %s characters whole" % n] = set(v) == {"whole"}
    g.shot("prompt")
    if a.system == "msdos622":
        g.type(None, "CLS\n")
        g.type(None, "EDIT C:\\RDCU\\CODES.TXT\n")
        g.wait_screen(r"File\s+Edit\s+Search", 40, "EDIT")
        time.sleep(3)
        codes = ["".join(chars[(i * 5 + k * 3) % 36] for i in range((13, 20, 40)[k % 3])) for k in range(9)]
        for c in codes:
            rates.append(burst(g, U, c, a.key_rate))
            time.sleep(1.0 / a.key_rate)
            g.press(U, "ret", hold=0.01)
            time.sleep(1.5)
        time.sleep(3)
        rows = [x.replace("\xb3", " ").strip(" |.?").lower() for x in g.shot("codes in EDIT")]
        rows = [re.sub(r"[^0-9a-z]+$|^[^0-9a-z]+", "", x) for x in rows]
        at = next((i for i, x in enumerate(rows) if x == codes[0]), 0)
        hit = [c for i, c in enumerate(codes) if rows[at + i:at + i + 1] == [c]]    # each a line of its own, in their order
        ob["codes whole in EDIT"] = "%d of %d" % (len(hit), len(codes))
        ck["in EDIT: every code whole"] = len(hit) == len(codes)
        opened = 0
        for k in range(20):
            g.press(U, "alt", "f")
            time.sleep(1.2)
            opened += any(re.search(r"Save As", x) for x in g.text())
            g.press(U, "esc")
            time.sleep(0.6)
            g.press(U, "esc")
            time.sleep(0.6)
        ob["Alt+F opened the menu"] = "%d of 20" % opened
        ck["in EDIT: Alt+F opened the menu each time"] = opened == 20
        g.press(None, "alt", "f")
        time.sleep(1)
        g.press(None, "x")
        time.sleep(2)
        g.press(None, "n")
        time.sleep(3)
    n = g.log().count(H.BANNER4)
    rates.append(burst(g, U, "0123456789" * 4, a.key_rate))
    ck["the keys sent at the rate asked for"] = min(rates) >= 0.97 * a.key_rate
    ob["the longest wait between two key events sent, ms"] = g.r["longest gap"]
    ck["no pause of 40 ms or more within a burst"] = g.r["longest gap"] < 40
    g.press(U, "ctrl", "alt", "delete")
    time.sleep(3)
    txt, ok = g.wait_screen(re.escape(H.MARK), 300, "boot2")
    ck["Ctrl+Alt+Del behind a burst: restarted"] = ok and g.log().count(H.BANNER4) == n + 1
    g.ending()


SCENARIOS = {"ps2": (sc_ps2, sc_ps2_after), "kbd2": (sc_kbd2, sc_kbd2_after), "wheel": (sc_wheel, None),
             "both": (sc_both, None), "touch": (sc_touch, None), "usbboot": (sc_usbboot, sc_usbboot_after), "win": (sc_win, sc_win_after),
             "bootpath": (sc_bootpath, sc_bootpath_after),
             "above4g": (sc_above4g, None), "speed": (sc_speed, None), "nokbc": (sc_nokbc, sc_nokbc_after),
             "nohid": (sc_nohid, None), "nomsc": (sc_nomsc, None), "hctype": (sc_hctype, None), "stor": (sc_stor, sc_stor_after), "fdisk": (sc_fdisk, sc_fdisk_after),
             "empty": (sc_empty, None), "log": (sc_log, None),
             "unplugw": (sc_unplugw, sc_unplugw_after),
             "brk": (sc_brk, None),
             "c2log": (sc_c2log, None),
             "c2fix": (sc_c2fix, None),
             "sysrq": (sc_sysrq, None),
             "typematic": (sc_typematic, None),
             "dpmi": (sc_dpmi, sc_dpmi_after),
             "handover": (sc_handover, sc_handover_after),
             "win95": (sc_win95, None),
             "w95ios": (sc_w95ios, sc_w95ios_after),
             "dosmode": (sc_dosmode, sc_dosmode_after),
             "v86guard": (sc_v86guard, None),
             "winrefuse": (sc_winrefuse, None),
             "win3": (sc_win3, sc_win3_after),
             "win3in": (sc_win3in, sc_win3in_after),
             "media": (sc_media, sc_media_after), "gone": (sc_gone, sc_gone_after),
             "burst": (sc_burst, None)}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--scenario", required=True, choices=sorted([*SCENARIOS, "ini", "xhcirules"]))
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=sorted(list(H.SYSTEMS) + ["win95", "win98"]),
                    help="win95: the win95 scenario's Windows 95 disk, whose own CONFIG.SYS is kept")
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi", "high"])
    ap.add_argument("--no-dos-high", action="store_true", help="usbboot: keep DOS in conventional memory")
    ap.add_argument("--marks", action="store_true", help="usbboot: load MARK1.SYS and MARK2.SYS around RDCUDOS.SYS")
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--port", type=int, default=4910)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci", "nec"])
    ap.add_argument("--ctmouse", default="", help="a DOS mouse driver's file (CuteMouse) to copy in and load")
    ap.add_argument("--switches", default="", help="text after RDCUDOS.SYS on its CONFIG.SYS line")
    ap.add_argument("--ini", type=Path, metavar="FILE", help="copy FILE beside the DOS driver as RDCUSBD.INI")
    ap.add_argument("--usb2", action="store_true", help="usbboot on xHCI: the disk on a USB 2.0 port (high speed)")
    ap.add_argument("--disk-tb", type=int, default=0, help="usbboot: the start disk made this many TB large")
    ap.add_argument("--stacks0", action="store_true",
                    help="STACKS=0,0 in CONFIG.SYS: MS-DOS's own stacks on no interrupt (design record 0019, question 543)")
    ap.add_argument("--beside", default="none", choices=["none", "usb", "ide", "clone"],
                    help="usbboot: a second disk from boot (design record 0051, section 4.2)")
    ap.add_argument("--no-driver", action="store_true", help="ps2, win, w95ios: the measure without RDCUDOS.SYS")
    ap.add_argument("--expect-pct", type=int, default=100, help="speed: the percentage the switch must give")
    ap.add_argument("--no-boot-stick", action="store_true", help="nomsc, empty, w95ios: no stick present at boot")
    ap.add_argument("--variant", default="ext", choices=["ext", "ports", "ro", "same", "other", "4k", "gpt", "big", "eject", "flush", "fat12", "fat12sf", "blank", "fs", "fsboot", "tb3", "tb3m", "tb34k", "past"],
                    help="stor: which reading; unplugw: the stick plugged in afterwards")
    ap.add_argument("--at-start", action="store_true", help="stor tb3, tb3m, tb34k, past: the disk there from the start")
    ap.add_argument("--with-uhci", action="store_true", help="above4g: a UHCI with a USB keyboard beside the xHCI")
    ap.add_argument("--no-barhi", action="store_true", help="above4g: the measure, BARHI.SYS not loaded")
    ap.add_argument("--win", default="2", choices=["1", "2"], help="win: Windows 1.0x or 2.x on the base disk")
    ap.add_argument("--ram", type=int, default=32, help="the guest's memory, MB")
    ap.add_argument("--boot-wait", type=int, default=600, help="usbboot, bootpath: seconds to wait for the first prompt")
    ap.add_argument("--boot-path", default="own", choices=["own", "nowhere", "none"],
                    help="bootpath: the EDD 3.0 device path FAILBIOS.SYS gives disk 80h: the boot disk's controller, "
                         "a location with no controller, or none (SeaBIOS's own answer)")
    ap.add_argument("--boot-group", action="store_true",
                    help="bootpath: the boot disk on ICH9's EHCI with its three UHCI companions, in place of a lone EHCI")
    ap.add_argument("--boot-overflow", action="store_true",
                    help="bootpath: add 31 PCI OHCI functions beside EHCI and xHCI to exceed the 32-entry DOS table")
    ap.add_argument("--unread-fake", action="store_true",
                    help="bootpath: FAILBIOS.SYS fails the read of sector 0 of disk 80h")
    ap.add_argument("--sticks-only", action="store_true", help="win: no USB keyboard and no USB mouse")
    ap.add_argument("--mread-first", action="store_true", help="win: INT 33h reset at the prompt before Windows")
    ap.add_argument("--late-mouse", action="store_true", help="win, win3: the USB mouse plugged in after the prompt")
    ap.add_argument("--dos-low", action="store_true", help="win: CONFIG.SYS without DOS=HIGH")
    ap.add_argument("--bare", action="store_true", help="win, with --no-driver: no USB controller in the machine")
    ap.add_argument("--steps", default="", help="win: a JSON file of steps in place of the built-in ones")
    ap.add_argument("--trace", action="append", default=[], help="one more of QEMU's trace events (a pattern), repeatable")
    ap.add_argument("--no-xms", action="store_true", help="log: CONFIG.SYS without the XMS driver, for an error")
    ap.add_argument("--unplug-read", action="store_true", help="log: the stick unplugged while a file is read from it")
    ap.add_argument("--unplug-after", type=float, default=1.5, help="log: seconds from typing the copy to the unplug")
    ap.add_argument("--reset-first", action="store_true",
                    help="speed, with --ctmouse: INT 33h reset of the driver's provider before the DOS mouse driver is loaded")
    ap.add_argument("--hand-start", action="store_true", help="win, with --steps: WIN is typed by the steps")
    ap.add_argument("--qemu-arg",action="append", default=[], help="one more argument for QEMU, repeatable (--qemu-arg=-d)")
    ap.add_argument("--smm", default="auto", choices=["auto", "on", "off"],
                    help="QEMU's system management mode: auto, off for an xHCI with a USB keyboard, mouse or "
                         "tablet from boot (hostrun.py's smm_rule); on, the machine as it is; off, never")
    ap.add_argument("--gone-commands", type=int, default=4,
                    help="unplugw: commands typed while the stick is out, before a stick is plugged in")
    ap.add_argument("--copy-mb",type=int, default=8, help="unplugw: the size of the file written, MB")
    ap.add_argument("--answer", default="F", choices=["F", "R"], help="unplugw: the answer to the write's critical errors")
    ap.add_argument("--smartdrv", action="store_true", help="unplugw: SMARTDRV with write caching on the stick's drive")
    ap.add_argument("--replug-at-error", action="store_true",
                    help="unplugw: the stick (--variant) plugged in at the write's first critical error, "
                         "before it is answered; give --gone-commands 0")
    ap.add_argument("--inject", action="store_true", help="c2fix irq12: MLOG W P, the USB mouse alone")
    ap.add_argument("--expect-kept", action="store_true", help="c2fix dmakept: the build forces USB_ERR_DMAKEPT")
    ap.add_argument("--check", default="bh2", choices=["irq12", "nobios", "nest", "flood", "bh2", "status", "dmakept"],
                    help="c2fix: which reading")
    ap.add_argument("--failbios", default=None, help="FAILBIOS.SYS loaded before the driver with this text")
    ap.add_argument("--flood-s", type=float, default=30, help="c2fix irq12: seconds of the two mice moved in turn")
    ap.add_argument("--flood-n", type=int, default=40, help="c2fix flood: reports of far motion sent")
    ap.add_argument("--drain-s", type=float, default=240, help="c2fix flood: seconds at most for the queue to drain")
    ap.add_argument("--hold-s", type=float, default=3.0, help="sysrq, typematic: seconds a key is held")
    ap.add_argument("--expect-fixed", action="store_true",
                    help="sysrq, typematic: the build before, with WINUSB's Print Screen and the fixed repeat")
    ap.add_argument("--host", default="dos4gw", choices=sorted(DPMI_HOSTS),
                    help="dpmi: the DPMI host or DOS extender the program runs under")
    ap.add_argument("--spin", type=int, default=20, help="dpmi: seconds the program spends in protected mode")
    ap.add_argument("--watcom", default="", help="dpmi: Open Watcom 2's tree, else WATCOM")
    ap.add_argument("--dos4gw", default="", help="dpmi: DOS4GW.EXE to copy in (--host dos4gw)")
    ap.add_argument("--cwsdpmi", default="", help="dpmi: CWSDPMI.EXE to copy in (--host cwsdpmi)")
    ap.add_argument("--hdpmi32", default="", help="dpmi: HDPMI32.EXE to copy in (--host hdpmi32)")
    ap.add_argument("--djgpp-exe", default="", help="dpmi: DPMIDJ.EXE, dpmidj.c built by DJGPP's gcc (--host djgpp)")
    ap.add_argument("--hxrt", default="", help="dpmi: HX's BIN folder, for DPMILD32.EXE, DPMILD32.EXE and its DLLs (--host hxpe)")
    ap.add_argument("--nasm", default="")
    ap.add_argument("--serial", action="store_true", help="handover: read an FTDI port before and after Windows")
    ap.add_argument("--wincmd", default=r"C:\WINDOWS\WIN /3", help="handover: the command that starts Windows")
    ap.add_argument("--win-wait", type=int, default=90, help="handover, win95, w95ios: seconds left to Windows before a screendump")
    ap.add_argument("--ios-safe", default="", help="w95ios: a line put first in IOS.INI's [SafeList] (RDCUDOS.SYS)")
    ap.add_argument("--key-scale", type=float, default=1.0, help="a key's hold and the gap after it multiplied by this (a guest slowed by -icount)")
    ap.add_argument("--key-rate", type=float, default=60, help="burst: keys a second")
    ap.add_argument("--peek", default="", help="dosmode: four hex digits, the offset in RDCUDOS.SYS of a byte VECS.COM prints (in13: from NASM's listing)")
    ap.add_argument("--gui-boot", action="store_true", help="dosmode: MSDOS.SYS's BootGUI kept 1, Windows started by the start itself")
    ap.add_argument("--cdrom", default="", help="dosmode: an install CD's image (a copy, only read) attached as a CD-ROM")
    ap.add_argument("--pif", default="",
                    help="dosmode: a PIF (MS-DOS mode, its own CONFIG.SYS loading the driver, running C:\\RDCU\\PIFRUN.BAT) "
                         "run from Start, Run instead of Restart in MS-DOS mode; implies --batch and --gui-boot")
    ap.add_argument("--batch", action="store_true",
                    help="dosmode: MS-DOS mode's commands run by DOSSTART.BAT, none typed (a guest that loses typed keys)")
    ap.add_argument("--guard", default="load", choices=["load", "novcpi"], help="v86guard: which state")
    ap.add_argument("--windrv", default="", help="win3: the folder of RDCUMOUS.DRV and RDCUWHL.EXE (default: win beside --driver)")
    ap.add_argument("--no-helper", action="store_true", help="win3: the wheel helper not started (WIN.INI load= empty)")
    ap.add_argument("--exit", default="keys", choices=["keys", "mouse"],
                    help="win3: Windows left by keys (Alt+F, X), or by the USB mouse (Windows 3.1's Program Manager)")
    ap.add_argument("--fail-enable", action="store_true", help="win3, with --failbios \"\": the BIOS's enable fails while Windows starts")
    ap.add_argument("--hold-ps2", action="store_true", help="win3: the PS/2 mouse's left button held from the box that ends Windows on, released after it")
    ap.add_argument("--interface", action="store_true", help="win3: C2T W, the interface's refusals, before Windows")
    ap.add_argument("--stale", action="store_true", help="win3: WHLSTALE.EXE leaves the mouse driver a window that is gone")
    ap.add_argument("--stick", action="store_true", help="win3: Notepad's file on a USB stick plugged in at the prompt, saved there from Windows")
    ap.add_argument("--exit-ps2", action="store_true", help="win3: the keys that save and leave Windows typed on the PS/2 keyboard")
    ap.add_argument("--floppy", default="", help="--system msdos80: the start floppy's image (copied; only read)")
    ap.add_argument("--removable", action="store_true",
                    help="stor --variant eject: the stick a removable medium (usb-storage removable=on)")
    ap.add_argument("--expect-before", action="store_true",
                    help="media: the build before section 4.29, which polls no card reader")
    ap.add_argument("--setup", action="store_true", help="win3in: the mouse driver installed by Windows' own Setup at the DOS prompt")
    ap.add_argument("--tablet-first", action="store_true", help="win3in: the tablet there from boot, else plugged in while Windows runs")
    ap.add_argument("--windows-from", default="", help="win3in: a base image whose C:\\WINDOWS is copied into the run's disk (FreeDOS)")
    ap.add_argument("--stock-mouse", action="store_true", help="win3: SYSTEM.INI's mouse driver left as it is, no helper (the measure)")
    ap.add_argument("--saved-speed", default=None, metavar="N|none",
                    help="win3: WIN.INI [RdcUsbWheel] RdcUsbMouseSpeed=N written before Windows starts (the helper sends it to the driver; "
                         "the log must say the pointer speed set to N, rounded down to an even number, once, or nothing for N "
                         "outside 25 to 400; none: the key taken out of WIN.INI, and no line; the USB mouse's moves are sent "
                         "scaled back against the driver's speed (SpeedMoves); --wincmd /S or /R; no /SPEED in --switches; "
                         "with --no-helper or --stock-mouse nothing is sent and no line is expected)")
    a = ap.parse_args()
    if a.no_dos_high and a.scenario != "usbboot":
        ap.error("--no-dos-high requires --scenario usbboot")
    if a.marks and (a.scenario != "usbboot" or a.no_driver):
        ap.error("--marks requires --scenario usbboot with RDCUDOS.SYS loaded")
    if a.beside != "none" and (a.scenario != "usbboot" or a.no_driver):
        ap.error("--beside requires --scenario usbboot with RDCUDOS.SYS loaded")
    if a.serial and (a.scenario != "handover" or a.system != "msdos622"):
        ap.error("--serial requires the MS-DOS 6.22 handover scenario")
    if a.serial and a.trace:
        ap.error("--serial reads without raw traces")
    if a.boot_overflow and (a.scenario != "bootpath" or not a.unread_fake or a.boot_path != "own" or a.boot_group):
        ap.error("--boot-overflow needs --scenario bootpath --unread-fake --boot-path own, without --boot-group")
    if a.saved_speed is not None:
        if a.scenario != "win3":
            ap.error("--saved-speed is read by the win3 scenario only")
        if a.saved_speed != "none" and not re.fullmatch(r"-?\d+", a.saved_speed):
            ap.error("--saved-speed takes a number or none")
        if re.search(r"[/-]SPEED", (a.switches or "").upper()):
            ap.error("--saved-speed: the driver loaded with no /SPEED switch, so that only the helper sets the speed")
        mode = [t for t in a.wincmd.upper().split() if t.startswith("/")]
        if "/3" in mode or not ("/S" in mode or "/R" in mode):
            ap.error("--saved-speed: the driver answers the helper only in real or standard mode (--wincmd ... /S or /R)")
    H.dos_switches(ap, "--switches", a.switches)
    if a.scenario in ("gone", "stor") and "--wincmd" not in " ".join(sys.argv):
        a.wincmd = ""                           # at the prompt
    if a.scenario == "ini":
        if a.ini or a.switches or a.no_driver or a.failbios is not None:
            ap.error("ini supplies its own driver settings and boot files")
        if a.system not in ("msdos622", "fd14", "msdos71"):
            ap.error("ini needs --system msdos622, fd14 or msdos71")
        return run_ini(a)
    if a.scenario == "xhcirules":
        if a.ini or a.switches or a.no_driver or a.failbios is not None:
            ap.error("xhcirules supplies its own driver settings and boot files")
        if a.system not in ("msdos622", "fd14", "msdos71") or a.hc not in ("xhci", "nec"):
            ap.error("xhcirules needs --system msdos622, fd14 or msdos71 and --hc xhci or nec")
        return run_xhcirules(a)
    if a.ini:
        if a.no_driver:
            ap.error("--ini requires the DOS driver")
        try:
            a.ini_data = a.ini.read_bytes()
        except OSError as e:
            ap.error(str(e))
    g = Guest(a)
    body, after = SCENARIOS[a.scenario]
    try:
        body(g)
    finally:
        g.stop()
        try:
            if after:
                after(g)
        finally:
            g.finish()
    print(json.dumps({"checks": g.ck, "observed": g.ob}, indent=1))
    H.print_failed_to_run(g.r)
    return 0 if all(g.ck.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
