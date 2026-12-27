#!/usr/bin/env python3
"""poolrun.py - one reading of the DOS driver's pool, its longest calls and
DOS's clock in QEMU (roadmap tasks 1.14 and 1.15; design record 0002,
sections 2 and 9; roadmap questions 30, 31, 44 and 48).

Test code, not a driver of this project. It uses hostrun.py's and irqbase.py's
helpers (beside this file): a qcow2 overlay over an installed DOS guest's disk
image (the base image only read), RDCUDOS.SYS, RDCUCORE.BIN, two batch files
and a 1 MB file written into the overlay, QEMU started headless with the
controllers and devices of --layout, port E9h captured with the host's time on
each line, the checks typed at the prompt through QMP. Every path is an
argument; nothing here names a machine. Python 3 with pyfatfs.

    python poolrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR
        --run RUNDIR --layout SPEC [--pool N] [--slots N] [--extra TEXT]
        [--mem raw|vcpi] [--cpu MODEL] [--port N] [--qemu EXE] [--copies]
        [--soak S] [--no-driver] [--keep-disks] [--com1] [--ps2keys]

--layout: controllers separated by ';', each TYPE or TYPE:DEVICES, TYPE one of
uhci (piix3-usb-uhci, 2 ports), ohci (pci-ohci, 3 ports), ehci (usb-ehci, 6
ports), ich9 (ICH9's EHCI with its three UHCI companions, 6 ports; one at
most), xhci (qemu-xhci) or nec (nec-usb-xhci), each xHCI with 4 USB 3.0 ports
(QEMU's 1 to 4) and 6 USB 2.0 ports (5 to 10). DEVICES, separated by ',':
kbd, mouse, stick, or hub[DEVICES] (a usb-hub with those devices behind it).
Each device takes the controller's next free port; on an xHCI a stick takes a
USB 3.0 port while one is free and the other devices take USB 2.0 ports. The
keyboards and mice are present from boot (the first keyboard bound to a second
display, so that the keys of QMP go to the PS/2 keyboard); every stick is
plugged in after the prompt, one at a time, each a 16 MB FAT16 image holding
F1M.BIN (1 MB), so that each gets a drive letter of the driver's.

What it reads:

- The pool: the image's line "dos: USB: heap N bytes, M DMA pages" and its
  figure lines (the heap in use, its peak, the DMA pages in use), after the
  boot wait, after the sticks are plugged and after the copies; every line
  saying the heap or the DMA pages ran out; the driver's line in CONFIG.SYS
  with --pool N (/POOL:N) and --slots N (/R:N).
- The longest calls: the figure lines' longest work stretch, longest poll,
  the image's timer calls (longest, of 1 ms or longer, of 5 ms or longer) and,
  with a time stamp counter, the shell's timer calls by its own counter, at
  each of those points; and the shell's lines "longest call so far" with the
  host's time and the phase they came in.
- --com1: the driver's line has /COM1 and QEMU's first serial port is a file of
  the run (com1.log): the image's log, which /COM1 sends there and not to port
  E9h, is read from that file, with the host's time on each line, in place of
  port E9h's (the checks "the log is on the serial port" and "none of the
  image's lines on port E9h" say so). The serial transfer of the long cases.
- --ps2keys: while each long case runs (a copy, a soak round) one key a second
  of "abcdefghij" is typed on the PS/2 keyboard through QMP (the keyboard bound
  to no display); the keys wait in the BIOS's buffer and DOS echoes them when
  the batch file ends, and what is on the prompt's line is compared with what
  was sent (a key lost or doubled is a failed check); then ESC clears the line.
- --copies: each stick's F1M.BIN copied to C: and C:'s copied to the stick,
  every copy compared on the host after QEMU has closed the images.
- --soak S: DOS's TIME read to the hundredth against the host's clock, then
  SOAK.BAT (each stick's F1M.BIN read to NUL eight times and written once) run
  again and again for S seconds, then TIME again: the difference of the two
  differences is what DOS's clock lost (positive) or gained in S seconds while
  the driver served the copies. --no-driver: the same with no RDCUDOS.SYS and
  SOAK.BAT on C:, the emulator's own measure.

The run's overlay and sticks are deleted when result.json is written, unless
--keep-disks.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hostrun as H  # noqa: E402
import irqbase as I  # noqa: E402

MB1 = 1024 * 1024
SEED_F = 31
PORTS = {"uhci": 2, "ohci": 3, "ehci": 6, "ich9": 6}
QDEV = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci",
        "xhci": "qemu-xhci", "nec": "nec-usb-xhci"}

SOAK_BAT = (b"@ECHO OFF\r\n"
            b"FOR %%A IN (1 2 3 4 5 6 7 8) DO COPY /B %1:\\F1M.BIN NUL >NUL\r\n"
            b"COPY /B C:\\F1M.BIN %1:\\SOAK.BIN >NUL\r\n"
            b"IF NOT \"%2\"==\"\" C:\\RDCU\\SOAK %2 %3 %4 %5 %6 %7 %8 %9\r\n"
            b"ECHO SOAK-DONE\r\n")
CP_BAT = (b"@ECHO OFF\r\n"
          b"COPY /B %1 %2 >NUL\r\n"
          b"ECHO CP-DONE-%3\r\n")


def parse_devs(s):
    """'kbd,hub[mouse,stick],stick' -> ['kbd', ('hub', ['mouse', 'stick']), 'stick']"""
    out, i = [], 0
    while i < len(s):
        j = i
        while j < len(s) and s[j] not in ",[":
            j += 1
        name = s[i:j].strip()
        if j < len(s) and s[j] == "[":
            depth, k = 1, j + 1
            while depth:
                depth += {"[": 1, "]": -1}.get(s[k], 0)
                k += 1
            if name != "hub":
                raise SystemExit("poolrun.py: only a hub takes devices behind it: %s" % name)
            out.append(("hub", parse_devs(s[j + 1:k - 1])))
            j = k
        elif name:
            if name not in ("kbd", "mouse", "stick"):
                raise SystemExit("poolrun.py: no device %s" % name)
            out.append(name)
        i = j + 1
    return out


def layout(spec):
    """the -device strings present from boot, the sticks to plug in later, and
    what the layout holds, by controller"""
    ctl, boot, sticks, summary = [], [], [], []
    bound = [False]
    for n, part in enumerate(x for x in spec.split(";") if x.strip()):
        typ, _, devs = part.partition(":")
        typ = typ.strip()
        cid = "c%d" % n
        if typ == "ich9":
            ctl += ["ich9-usb-ehci1,id=%s,addr=1d.7,multifunction=on" % cid,
                    "ich9-usb-uhci1,masterbus=%s.0,firstport=0,addr=1d.0,multifunction=on" % cid,
                    "ich9-usb-uhci2,masterbus=%s.0,firstport=2,addr=1d.1,multifunction=on" % cid,
                    "ich9-usb-uhci3,masterbus=%s.0,firstport=4,addr=1d.2,multifunction=on" % cid]
            free = [str(p) for p in range(1, 7)]
            free3 = []
        elif typ in ("xhci", "nec"):
            ctl.append("%s,id=%s,p2=6,p3=4" % (QDEV[typ], cid))
            free3 = ["1", "2", "3", "4"]
            free = [str(p) for p in range(5, 11)]
        elif typ in PORTS:
            ctl.append("%s,id=%s" % (QDEV[typ], cid))
            free = [str(p) for p in range(1, PORTS[typ] + 1)]
            free3 = []
        else:
            raise SystemExit("poolrun.py: no controller %s" % typ)
        counts = {}

        def place(items, ports, ports3):
            for it in items:
                name = it[0] if isinstance(it, tuple) else it
                counts[name] = counts.get(name, 0) + 1
                if name == "stick" and ports3:
                    port = ports3.pop(0)
                elif ports:
                    port = ports.pop(0)
                else:
                    raise SystemExit("poolrun.py: no port left on %s for %s" % (typ, name))
                did = "%s%s%d" % (cid, name, counts[name])
                bus = "%s.0" % cid
                if name == "hub":
                    boot.append("usb-hub,id=%s,bus=%s,port=%s" % (did, bus, port))
                    place(it[1], ["%s.%d" % (port, k) for k in range(1, 9)], [])
                elif name == "stick":
                    sticks.append(dict(id=did, drive="d" + did, bus=bus, port=port, ctl=typ))
                else:
                    q = "usb-%s,id=%s,bus=%s,port=%s" % (name, did, bus, port)
                    if name == "kbd" and not bound[0]:
                        q += ",display=vga1"
                        bound[0] = True
                    boot.append(q)

        place(parse_devs(devs), free, free3)
        summary.append(dict(type=typ, devices=counts))
    return dict(controllers=ctl, boot=boot, sticks=sticks, summary=summary, bound=bound[0])


FIG = {
    "pool": r"figures ([^:]*): heap (\d+) of (\d+) bytes \(peak (\d+), (\d+) allocations, (\d+) frees\), "
            r"DMA pages (\d+) of (\d+)",
    "stretch": r"figures ([^:]*): work stack used (\d+) of \d+ bytes, core stack used (\d+); "
               r"longest work stretch (\d+) us, longest poll (\d+) us",
    "image": r"figures ([^:]*): the image's timer calls (\d+), longest (\d+) us, of 1 ms or longer (\d+), "
             r"of 5 ms or longer (\d+)",
    "shell": r"figures ([^:]*): the shell's timer calls (\d+), longest (\d+) us, of 1 ms or longer (\d+), "
             r"of 5 ms or longer (\d+)",
    "rtc": r"figures ([^:]*): RTC windows (\d+), ahead (\d+), behind (\d+), a faster rate (\d+), off (\d+); "
           r"the check's longest call (\d+) us",
}
FIG_KEYS = {
    "pool": ("heap_used", "heap_size", "heap_peak", "allocs", "frees", "dma_used", "dma_pages"),
    "stretch": ("work_stack", "core_stack", "work_stretch_us", "poll_us"),
    "image": ("calls", "longest_us", "of_1ms", "of_5ms"),
    "shell": ("calls", "longest_us", "of_1ms", "of_5ms"),
    "rtc": ("windows", "ahead", "behind", "fast", "off", "check_us"),
}


def figures(lines):
    """the last figure line of each kind among lines"""
    out = {}
    for kind, rx in FIG.items():
        for ln in lines:
            m = re.search(rx, ln)
            if m:
                out[kind] = dict(zip(("when",) + FIG_KEYS[kind], [m.group(1)] + [int(x) for x in m.groups()[1:]]))
    return out


class Pool:
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.run)
        os.makedirs(self.dir, exist_ok=True)
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.dbg = os.path.join(self.dir, "e9.log")
        self.com1 = os.path.join(self.dir, "com1.log")
        # the image's log is on port E9h, or with --com1 on the serial port's file
        self.e9 = self.com1 if a.com1 else self.dbg
        self.keys_sent = []
        self.lay = layout(a.layout) if not a.no_driver else dict(controllers=[], boot=[], sticks=[],
                                                                 summary=[], bound=False)
        self.res = dict(system=a.system, mem=a.mem, cpu=a.cpu, layout=a.layout, pool=a.pool, slots=a.slots,
                        extra=a.extra, com1=a.com1, ps2keys=a.ps2keys, driver=not a.no_driver, summary=self.lay["summary"], checks={},
                        phases={}, letters={})
        self.phase = "boot"
        self.marks = []

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def screen(self):
        return H.screen_text(self.q, os.path.join(self.dir, "poll.vga"))

    def keep(self, label):
        txt = self.screen()
        with open(os.path.join(self.dir, label + ".txt"), "w", newline="\r\n", encoding="ascii",
                  errors="replace") as f:
            f.write("\n".join(txt) + "\n")
        return txt

    def wait_rows(self, want, timeout):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if any(want.upper() in r.upper() for r in self.screen()):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.3)
        return False

    def start(self):
        a = self.a
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0", "-boot", "c",
               "-debugcon", "file:%s" % self.dbg,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
        if a.com1:                          # the first serial port into a file of the run
            cmd += ["-chardev", "file,id=com1,path=%s" % self.com1, "-device", "isa-serial,chardev=com1"]
        else:
            cmd += ["-serial", "none"]
        if self.lay["bound"]:
            cmd += ["-device", "secondary-vga,id=vga1"]
        for c in self.lay["controllers"]:
            cmd += ["-device", c]
        for s in self.lay["sticks"]:
            cmd += ["-drive", "if=none,id=%s,format=raw,file=%s" % (s["drive"], s["img"])]
        for d in self.lay["boot"]:
            cmd += ["-device", d]
        H.smm_rule(cmd, "auto")
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_cmd"] = cmd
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

    def snapshot(self, label, wait=16):
        """the figures as of the next line of them (every 128 passes, about 13 s)"""
        n0 = len(self.tail.lines)
        t0 = time.time()
        while time.time() - t0 < wait:
            if any("figures every 128 passes: heap" in ln for _, ln in self.tail.lines[n0:]):
                break
            time.sleep(0.3)
        time.sleep(1.5)
        self.res["phases"][label] = figures([ln for _, ln in self.tail.lines])
        self.marks.append((time.time(), label))

    def dos_time(self):
        """the host's clock minus DOS's TIME, seconds to the hundredth, modulo the
        hour, as irqbase.py reads it"""
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "TIME")
        time.sleep(0.5)
        self.q.keys("ret")
        m, now, t0 = None, None, time.time()
        while time.time() - t0 < 15 and not m:
            now = time.time()
            for r in self.screen():
                m = m or re.search(r"(\d{1,2})[:.](\d\d)[:.](\d\d)[.,](\d\d)", r)
            time.sleep(0.03)
        time.sleep(0.5)
        self.q.keys("ret")
        time.sleep(1)
        if not m:
            return None
        g = int(m.group(2)) * 60 + int(m.group(3)) + int(m.group(4)) / 100.0
        d = ((now % 3600) - g) % 3600
        return round(d - 3600 if d > 1800 else d, 2)

    def batch(self, text, mark, timeout):
        H.type_text(self.q, "CLS\n")
        time.sleep(0.8)
        H.type_text(self.q, text + "\n")
        if not self.a.ps2keys:
            return self.wait_rows(mark, timeout)
        # the PS/2 keys typed while the batch file runs: one a second, at most ten
        sent = ""
        t0, done = time.time(), False
        while time.time() - t0 < timeout and not done:
            done = any(mark.upper() in r.upper() for r in self.screen())
            if not done and len(sent) < 10:
                k = "abcdefghij"[len(sent)]
                self.q.keys(k)
                sent += k
            if self.proc.poll() is not None:
                break
            if not done:
                time.sleep(0.7)
        if done:
            time.sleep(1.5)
            rows = [r.rstrip() for r in self.screen()]
            prompt = [r for r in rows if re.search(r">[a-j]*$", r) and ("C:" in r or ">" in r)]
            echoed = re.search(r">([a-j]*)$", prompt[-1]).group(1) if prompt else None
            self.keys_sent.append(dict(case=text, sent=sent, echoed=echoed))
            self.q.keys("esc")
            time.sleep(0.5)
        return done

    def plug(self):
        c = self.res["checks"]
        for s in self.lay["sticks"]:
            n0 = len(self.log())
            self.q.cmd("device_add", driver="usb-storage", id=s["id"], drive=s["drive"], bus=s["bus"], port=s["port"])
            letter, t0 = None, time.time()
            while time.time() - t0 < 40 and not letter:
                m = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log()[n0:])
                letter = m[0] if m else None
                time.sleep(0.3)
            s["letter"] = letter
            self.res["letters"][s["id"]] = letter
            c["stick %s (%s port %s) given a letter" % (s["id"], s["ctl"], s["port"])] = bool(letter)
            time.sleep(1)

    def copies(self):
        c = self.res["checks"]
        for s in self.lay["sticks"]:
            L = s.get("letter")
            if not L:
                continue
            c["%s: read to C:" % s["id"]] = self.batch("C:\\RDCU\\CP %s:\\F1M.BIN C:\\RDCU\\R%s.BIN %s" % (L, L, L),
                                                       "CP-DONE-" + L, 300)
            c["%s: written from C:" % s["id"]] = self.batch("C:\\RDCU\\CP C:\\F1M.BIN %s:\\W1M.BIN %s" % (L, L),
                                                            "CP-DONE-" + L, 300)

    def soak(self):
        c = self.res["checks"]
        letters = [s["letter"] for s in self.lay["sticks"] if s.get("letter")] or ["C"]
        if len(letters) > 9:
            letters = letters[:9]
        d0 = self.dos_time()
        t0 = time.time()
        rounds = done = 0
        while time.time() - t0 < self.a.soak:
            rounds += 1
            done += self.batch("C:\\RDCU\\SOAK " + " ".join(letters), "SOAK-DONE", 900)
        t1 = time.time()
        d1 = self.dos_time()
        self.res["soak"] = dict(seconds=round(t1 - t0, 1), rounds=rounds, rounds_done=done, letters=letters,
                                host_minus_dos_before_s=d0, after_s=d1,
                                dos_lost_s=round(d1 - d0, 2) if d0 is not None and d1 is not None else None)
        c["soak: every round ended"] = done == rounds
        c["soak: DOS's TIME read before and after"] = d0 is not None and d1 is not None

    def go(self):
        a = self.a
        c = self.res["checks"]
        qdir = os.path.dirname(shutil.which(a.qemu) or a.qemu)
        qemu_img = os.path.join(qdir, "qemu-img")
        H.make_disk(a.base, self.disk, a.qemu)
        for s in self.lay["sticks"]:
            s["img"] = os.path.join(self.dir, s["id"] + ".img")
            H.make_vol(s["img"], 16, False, {"F1M.BIN": H.gen_data(MB1, SEED_F)}, "RDCUPOOL")
        line = "C:\\RDCU\\RDCUDOS.SYS"
        if a.pool is not None:
            line += " /POOL:%s" % a.pool
        if a.slots:
            line += " /R:%d" % a.slots
        if a.com1:
            line += " /COM1"
        if a.extra:
            line += " " + a.extra
        config = H.config_sys(a.system, a.mem, not a.no_driver).replace("C:\\RDCU\\RDCUDOS.SYS", line)
        self.res["config"] = config.split("\r\n")
        files = {"/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
                 "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
                 "/RDCU/SOAK.BAT": SOAK_BAT, "/RDCU/CP.BAT": CP_BAT, "/F1M.BIN": H.gen_data(MB1, SEED_F),
                 "/" + H.SYSTEMS[a.system]["config"]: config.encode("ascii"),
                 "/" + H.SYSTEMS[a.system]["autoexec"]: H.autoexec(a.system).encode("ascii")}
        H.put_files(self.disk, files)
        self.start()
        self.tail = I.Tail(self.e9)
        self.tail.start()
        try:
            c["prompt after boot"] = self.wait_rows(H.MARK, 240)
            log = self.log()
            self.res["pool_line"] = re.findall(r"dos: USB: heap \d+ bytes, \d+ DMA pages[^\n]*", log)
            self.res["selftest_pool"] = re.findall(r"; pool \d+[^\n]*", log)[:1]
            self.res["load_lines"] = [ln.strip() for ln in log.splitlines()
                                      if re.search(r"RDCUDOS: |dos: screen: |its pool need", ln)][:40]
            self.keep("boot")
            if c["prompt after boot"] and not a.no_driver:
                self.snapshot("after the boot wait")
                self.phase = "plug"
                self.plug()
                self.snapshot("after the sticks were plugged")
                if a.copies:
                    self.phase = "copies"
                    self.copies()
                    self.snapshot("after the copies")
            if c["prompt after boot"] and a.soak:
                self.phase = "soak"
                self.soak()
                if not a.no_driver:
                    self.snapshot("after the soak")
            self.keep("end")
            if a.ps2keys:
                self.res["ps2keys"] = self.keys_sent
                c["PS/2 keys typed during the long cases: each case's keys echoed in full and in order"] = (
                    bool(self.keys_sent) and all(k["sent"] and k["echoed"] == k["sent"] for k in self.keys_sent))
        finally:
            self.tail.stop = True
            self.stop()
        log = self.log()
        c["no exception"] = "exception" not in log.lower()
        if a.com1 and not a.no_driver:
            dbg = ""
            try:
                dbg = open(self.dbg, "rb").read().decode("ascii", "replace")
            except OSError:
                pass
            c["/COM1: the image's log is on the serial port"] = "usbnt: " in log and "dos: log: /COM1" in log
            c["/COM1: none of the image's lines on port E9h"] = "usbnt: " not in dbg
            self.res["serial"] = dict(lines=log.count(chr(10)), bytes=len(log))
        self.res["ran_out"] = [ln.strip() for ln in log.splitlines()
                               if re.search(r"heap is full|no pages left|not started|failed to start", ln)][:20]
        # the shell's longest timer calls as they grew, with the phase each came in
        t_marks = self.marks
        grew = []
        for t, ln in self.tail.lines:
            m = re.search(r"shell: entry (\d+): longest call so far (\d+) ticks(?:, (\d+) us)?", ln)
            if m:
                ph = "boot"
                for tm, lab in t_marks:
                    if t > tm:
                        ph = "after " + lab
                grew.append(dict(entry=int(m.group(1)), ticks=int(m.group(2)),
                                 us=int(m.group(3)) if m.group(3) else None, phase=ph))
        self.res["longest_grew"] = grew
        self.res["figure_lines"] = [ln for _, ln in self.tail.lines if "dos: figures" in ln][-24:]
        for s in self.lay["sticks"]:
            L = s.get("letter")
            if L and a.copies:
                # a file missing or unreadable is a failed check, not only an error noted
                key = "host: %s W1M.BIN equal" % s["id"]
                try:
                    c[key] = H.get_vol(s["img"], "W1M.BIN") == H.gen_data(MB1, SEED_F)
                except Exception as e:
                    c[key] = False
                    self.res.setdefault("host_errors", []).append("%s: %s" % (key, e))
        if a.copies and any(s.get("letter") for s in self.lay["sticks"]):
            keys = ["host: C:\\RDCU\\R%s.BIN equal" % s["letter"] for s in self.lay["sticks"] if s.get("letter")]
            try:
                fs = I.fat_on(I.DiskView(a.base, self.disk, qemu_img), read_only=True)
            except Exception as e:
                fs = None
                for key in keys:
                    c[key] = False
                self.res.setdefault("host_errors", []).append("C: not readable: %s" % e)
            if fs is not None:
                try:
                    for s in self.lay["sticks"]:
                        L = s.get("letter")
                        if not L:
                            continue
                        key = "host: C:\\RDCU\\R%s.BIN equal" % L
                        try:
                            with fs.openbin("/RDCU/R%s.BIN" % L, "r") as f:
                                c[key] = f.read() == H.gen_data(MB1, SEED_F)
                        except Exception as e:
                            c[key] = False
                            self.res.setdefault("host_errors", []).append("%s: %s" % (key, e))
                finally:
                    fs.close()
        self.res["passed"] = all(c.values())
        with open(os.path.join(self.dir, "result.json"), "w", newline="\r\n") as f:
            json.dump(self.res, f, indent=1)
        for k in ("pool_line", "selftest_pool", "phases", "soak", "ran_out", "checks", "passed"):
            print(k, json.dumps(self.res.get(k)))
        if not a.keep_disks:
            for p in [self.disk] + [s["img"] for s in self.lay["sticks"]]:
                try:
                    os.remove(p)
                except OSError:
                    pass
        return 0 if self.res["passed"] else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--layout", default="")
    ap.add_argument("--pool", default=None)
    ap.add_argument("--slots", type=int, default=0)
    ap.add_argument("--extra", default="")
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi"])
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--port", type=int, default=4881)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--copies", action="store_true")
    ap.add_argument("--soak", type=int, default=0)
    ap.add_argument("--no-driver", action="store_true")
    ap.add_argument("--keep-disks", action="store_true")
    ap.add_argument("--com1", action="store_true", help="/COM1 in the driver's line, the serial port into a file")
    ap.add_argument("--ps2keys", action="store_true", help="PS/2 keys typed during each long case")
    a = ap.parse_args()
    if not a.layout and not a.no_driver:
        ap.error("--layout is needed with the driver")
    sys.exit(Pool(a).go())


if __name__ == "__main__":
    main()
