#!/usr/bin/env python3
"""edgerun.py - readings of the DOS driver at its edges, in QEMU (design record 0018,
sections 8 and 9; design record 0002, section 4.39).

Test code, not a driver of this project. It uses fnrun.py's Fn and hostrun.py's helpers
(beside this file): a qcow2 overlay over an installed DOS guest's disk (only read), QEMU
headless with port E9h captured, the test programs assembled here with NASM (--nasm, else
the environment variable NASM), their output redirected to files read back after QEMU has
closed the images. Every path is an argument; nothing here names a machine. Python 3 with
pyfatfs.

    python edgerun.py --scenario query|trace|edge|gone|nest|cost --base DISK.IMG
        --system msdos622|fd14|msdos71 --mem raw|vcpi|high|jemm386|jemmex|jemm386high|jemmexhigh
        --driver OUTDIR --run RUNDIR [--qemu EXE] [--port N] [--nasm EXE] [--cpu MODEL]
        [--no-driver] [--jemm DIR] [--icount N] [--expect-query08] [--hc xhci|uhci|ehci|ohci]

query  a FAT32 stick (FAT16 on MS-DOS 6.22) plugged in after loading; IOCTLQ.COM
       (ioctlq.asm) on its letter and on C:, what each says to the generic IOCTL's query. Judged on the
       driver's letter: both categories the ten functions its generic IOCTL serves, and no
       other (--expect-query08: category 48h none, the driver as it was, the measure).
trace  the same stick; IOCTLTR.COM (ioctltr.asm) resident, then FORMAT, CHKDSK, LABEL and, on
       MS-DOS 7.1, SCANDISK of the stick: the generic IOCTL calls and queries made.
edge   I13EDGE.COM (i13edge.asm) on a stick the BIOS numbers 81h; its image is the same
       bytes after it. --no-driver: the BIOS's own answers, for comparison.
gone   two sticks, the first at boot (BIOS 81h), the second plugged in after loading; the
       first unplugged and I13GONE 81 run; a third plugged into its port and I13GONE run
       again; the second's and the third's images are the same bytes after it, and every
       answer an error.
nest   NEST13.COM (nest13.asm): 2 MB copied from C: to the driver's letter, and from C: to the
       BIOS disk's, while INT 08h and INT 09h (keys sent) call INT 13h of 81h and the
       interface; both copies compared on the host.
cost   CALLCOST.COM (callcost.asm) and MEM /C. With --icount N the guest's clock advances by
       its instructions alone (2^N ns each): a count, not a machine's time.

--mem jemm386 and jemmex take JEMM386.EXE or JEMMEX.EXE from --jemm DIR (a third-party
program, not this repository's); the name with "high" at its end loads the driver high.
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
import fnrun as F  # noqa: E402
import hostrun as H  # noqa: E402
from hostrun import SYSTEMS, MARK, make_disk, put_files, get_file, make_vol, get_vol, gen_data, type_text  # noqa: E402

SERVED = ["40", "41", "42", "46", "47", "60", "61", "62", "66", "67"]
COMS = {"query": ["ioctlq"], "trace": ["ioctltr"], "edge": ["i13edge"], "gone": ["i13gone"], "nest": ["nest13"],
        "cost": ["callcost"]}
KEY = b"known bytes of the stick\r\n"
# the edge cases: name: (CF, AH, AL or None, number or None)
EDGE = {
    "geom": (0, 0, None, None), "edd": (0, 0x21, None, 0xAA55), "params": (0, 0, None, 512),
    "params size 25": (1, 1, None, 25), "type": (0, 3, None, None),
    "read 1": (0, 0, 1, 0xAA55), "sector 0": (1, 4, None, None), "status after": (1, 4, None, None),
    "write sector 0": (1, 4, None, None), "read 1 again": (0, 0, 1, 0xAA55), "status after ok": (0, 0, None, None),
    "count 0": (0, 0, 0, 0x1234), "read 128": (0, 0, 128, 1), "read 4 past FFFF": (0, 0, 4, 1),
    "packet 127": (0, 0, None, 127), "packet FFFFFFFF": (1, 1, None, None),
    "packet size 8": (0, 0, None, 1),
    "packet past end": (1, None, None, 0), "packet over end": (1, None, None, None),
    "packet high lba": (1, None, None, 0), "packet count 0": (0, 0, None, 0),
    "format 05": (1, 1, None, None), "long read 0A": (1, 1, None, None), "long write 0B": (1, 1, None, None),
    "eject 46": (1, 1, None, None), "function F0": (1, 1, None, None),
    "keep 10-12": (0, 0, None, 3), "write 3": (0, 0, 3, None), "read back 3": (0, 0, None, 1),
    "put back 3": (0, 0, None, 3)}


class Edge(F.Fn):
    def com(self, name):
        p = os.path.join(self.dir, name.upper() + ".COM")
        subprocess.check_call([self.a.nasm or rdcukit.nasm(), "-f", "bin", "-w-all",
                               "-I" + HERE + os.sep, "-I" + os.path.join(F.REPO, "src", "include") + os.sep,
                               "-o", p, os.path.join(HERE, name + ".asm")])
        with open(p, "rb") as f:
            return f.read()

    def img(self, n):
        return os.path.join(self.dir, "stick%d.img" % n)

    def start(self):
        a = self.a
        hc = {"xhci": "qemu-xhci,p2=8,p3=0", "uhci": "piix3-usb-uhci", "ehci": "usb-ehci", "ohci": "pci-ohci"}[a.hc]
        m = "pc,usb=off" + (",smm=off" if a.hc == "xhci" else "")
        cmd = [a.qemu, "-machine", m, "-cpu", a.cpu, "-m", "32", "-vga", "std", "-display", "none", "-net", "none",
               "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
               "-debugcon", "file:%s" % self.e9, "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-device", hc + ",id=hc"]
        if a.icount:
            cmd += ["-icount", "shift=%d" % a.icount]
        for i in (1, 2, 3):
            if os.path.exists(self.img(i)):
                cmd += ["-blockdev", "driver=file,node-name=f%d,filename=%s" % (i, self.img(i)),
                        "-blockdev", "driver=raw,node-name=s%d,file=f%d" % (i, i)]
        if self.boot:
            cmd += ["-device", "usb-storage,id=u1,drive=s1,bus=hc.0,port=1,serial=RDCU0001"]
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        self.proc = subprocess.Popen(cmd, stdout=open(os.path.join(self.dir, "qemu.out.txt"), "wb"),
                                     stderr=subprocess.STDOUT)
        self.res["qemu_cmd"] = cmd
        self.t0 = time.time()
        self.q = H.Qmp(a.port)

    def plug(self, n, port):
        """a stick plugged in: its letter, None where it got none within a minute"""
        was = len(re.findall(r"dos: blk: disk\d+ part \d+ -> [A-Z]:", self.log()))
        self.q.cmd("device_add", driver="usb-storage", id="u%d" % n, drive="s%d" % n, bus="hc.0", port=str(port),
                   serial="RDCU000%d" % n)
        t = time.time()
        while time.time() - t < 60:
            got = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log())[was:]
            if got:
                time.sleep(3)
                self.event("stick %d plugged into port %d: %s:" % (n, port, got[0]))
                return got[0]
            time.sleep(0.5)
        self.fail("stick %d was given no letter" % n)
        return None

    def out(self, name):
        b = get_file(self.disk, "/RDCU/" + name)
        s = (b or b"").decode("ascii", "replace").replace("\r\n", "\n").split("\n")
        self.res[name] = s
        return s

    def body(self):
        if not self.wait_screen(MARK, 300):
            self.fail("no prompt after the boot")
            self.screen("boot")
            return
        self.event("prompt")
        time.sleep(4)
        self.screen("boot")
        getattr(self, "sc_" + self.a.scenario)()

    # -- the scenarios: what is typed, and what is judged after QEMU has ended
    def sc_query(self):
        self.letter = self.plug(1, 2)
        self.cmd("C:\\RDCU\\IOCTLQ C > C:\\RDCU\\QC.TXT", "c", 90)
        if self.letter:
            self.cmd("C:\\RDCU\\IOCTLQ %s > C:\\RDCU\\QU.TXT" % self.letter, "unit", 90)

    def j_query(self):
        self.out("QC.TXT")
        s = self.out("QU.TXT")
        got = {m.group(1): m.group(2).split() for m in (re.match(r"^QUERY (\d\d):(.*)$", x) for x in s) if m}
        self.res["query"] = got
        # MS-DOS 7.1 answers 4Ah and 6Ah (lock and unlock) itself; a DOS without FAT32 refuses
        # category 48h's calls itself, and the query must not say otherwise
        got = {k: [x for x in v if self.a.system != "msdos71" or x not in ("4A", "6A")] for k, v in got.items()}
        if got.get("08") != SERVED:
            self.fail("category 08h: %r" % got.get("08"))
        if got.get("48") != ([] if self.a.expect_query08 or self.a.system == "msdos622" else SERVED):
            self.fail("category 48h: %r" % got.get("48"))
        if "IOCTLQ: done" not in s:
            self.fail("no end of IOCTLQ")

    def sc_trace(self):
        L = self.plug(1, 2)
        if not L:
            return
        self.cmd("C:\\RDCU\\IOCTLTR", "resident", 30)
        for text, label, keys in (("CHKDSK %s:" % L, "chkdsk", ""), ("LABEL %s:EDGE" % L, "label", ""),
                                  ("FORMAT %s: /V:EDGE2" % L, "format", "\n"),
                                  ("CHKDSK %s:" % L, "chkdsk2", "")):
            self.mark(label)
            self.event("typed: " + text)
            type_text(self.q, text + "\n")
            t = time.time()
            while time.time() - t < 150:
                time.sleep(1)
                rows = [r for r in H.screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
                last = rows[-1] if rows else ""
                if time.time() - t > 3 and re.match(r"^[A-Z]:\\.*>$", last):
                    break
                if label == "format" and re.search(r"ENTER|\(Y/N\)|\[Y/N\]|YES|another", "\n".join(rows[-4:]), re.I):
                    ans = "N" if re.search("another", "\n".join(rows[-3:]), re.I) else \
                        "YES" if re.search(r"YES", last) else "Y" if re.search(r"Y/N", "\n".join(rows[-3:])) else ""
                    type_text(self.q, ans + "\n")
                    time.sleep(2)
            self.screen(label)
        if self.a.system == "msdos71":
            self.mark("scandisk")
            self.cmd("SCANDISK %s: /CHECKONLY /NOSUMMARY /NOSAVE" % L, "scandisk", 200)
        self.mark("end")

    def mark(self, what):
        self.res.setdefault("marks", []).append([what, len(self.log())])

    def j_trace(self):
        log, marks = self.log(), self.res.get("marks", [])
        self.res["iot"] = {}
        for (w, i), (_, j) in zip(marks, marks[1:]):
            self.res["iot"][w] = sorted(set(re.findall(r"(?:440D|4411) [0-9A-F]{4} [0-9A-F]{4} -> [0-9A-F]{4}", re.sub(r"usbnt:[^\n]*\n", "", log[i:j]))))
        with open(self.img(1), "rb") as f:
            f.seek(63 * 512)
            bs = f.read(512)
        o = 0x43 if bs[0x52:0x57] == b"FAT32" else 0x27
        self.res["boot sector"] = dict(oem=bs[3:11].decode("latin-1"), serial=bs[o:o + 4][::-1].hex().upper(),
                                       label=bs[o + 4:o + 15].decode("latin-1"), kind=bs[o + 15:o + 23].decode("latin-1"))
        if not any(self.res["iot"].values()):
            self.fail("no generic IOCTL seen")

    def sc_edge(self):
        self.cmd("C:\\RDCU\\I13EDGE 81 > C:\\RDCU\\EDGE.TXT", "edge", 180)
        self.cmd("DIR D: > C:\\RDCU\\DIR.TXT", "dir", 60)

    def j_edge(self):
        s = self.out("EDGE.TXT")
        seen = {}
        for x in s:
            m = re.match(r"^(.+): ([01]) ([0-9A-F]{2}) ([0-9A-F]{2}) ([01]) ([01]) ([01]) ([0-9A-F]{4})$", x)
            if m:
                seen[m.group(1)] = (int(m.group(2)), int(m.group(3), 16), int(m.group(4), 16), int(m.group(8), 16)), \
                    m.group(5) + m.group(6) + m.group(7)
        self.res["cases"] = len(seen)
        if not self.a.no_driver:
            for k, want in EDGE.items():
                if k not in seen:
                    self.fail("%s: not read" % k)
                    continue
                got, kept = seen[k]
                if any(w is not None and w != g for w, g in zip(want, got)):
                    self.fail("%s: CF AH AL number %r, not %r" % (k, got, want))
                if kept != "111":
                    self.fail("%s: SP, registers, IF kept: %s" % (k, kept))
        if "I13EDGE: done" not in s:
            self.fail("no end of I13EDGE")
        if not any("KNOWN" in x for x in self.out("DIR.TXT")):
            self.fail("DIR D: does not show the stick's file")
        if open(self.img(1), "rb").read() != self.before[1]:
            self.fail("the stick's image is not the same bytes")

    def sc_gone(self):
        self.letter = self.plug(2, 2)
        self.cmd("DIR D:", "dir", 60)
        self.q.cmd("device_del", id="u1")
        time.sleep(5)
        self.event("the first stick unplugged")
        self.cmd("C:\\RDCU\\I13GONE 81 > C:\\RDCU\\G1.TXT", "gone1", 120)
        self.third = self.plug(3, 1)
        self.cmd("C:\\RDCU\\I13GONE 81 > C:\\RDCU\\G2.TXT", "gone2", 120)

    def j_gone(self):
        for n in ("G1.TXT", "G2.TXT"):
            s = self.out(n)
            rows = [x for x in s if re.match(r"^[0-9A-F]{4}: [01] [0-9A-F]{4}$", x)]
            if len(rows) != 8 or "I13GONE: done" not in s:
                self.fail("%s: %d answers" % (n, len(rows)))
            for x in rows:
                if x.split()[1] != "1":
                    self.fail("%s: served: %s" % (n, x))
        for i in (1, 2, 3):
            if open(self.img(i), "rb").read() != self.before[i]:
                self.fail("stick %d's image is not the same bytes" % i)

    def nest(self, frm, to, name):
        self.event("NEST13 to " + to)
        type_text(self.q, "C:\\RDCU\\NEST13 81 %s %s > C:\\RDCU\\%s\n" % (frm, to, name))
        t, last = time.time(), 0
        while time.time() - t < 400:
            if time.time() - last > 0.15 and time.time() - t > 1:
                for down in (True, False):      # a Shift key: an interrupt, no character
                    self.q.cmd("input-send-event", events=[{"type": "key", "data": {
                        "down": down, "key": {"type": "qcode", "data": "shift"}}}])
                last = time.time()
            if int((time.time() - t) * 10) % 10 == 0:
                rows = [r for r in H.screen_text(self.q, os.path.join(self.dir, "s.vga")) if r.strip()]
                if time.time() - t > 3 and rows and re.match(r"^[A-Z]:\\.*>$", rows[-1]):
                    break
        else:
            self.fail("NEST13 to %s: no prompt" % to)
        self.screen(name)

    def sc_nest(self):
        self.letter = self.plug(2, 2)
        if not self.letter:
            return
        self.nest("C:\\RDCU\\F2M.BIN", self.letter + ":\\N.BIN", "N1.TXT")
        self.nest("C:\\RDCU\\F2M.BIN", "D:\\N.BIN", "N2.TXT")

    def j_nest(self):
        for n in ("N1.TXT", "N2.TXT"):
            s = "\n".join(self.out(n))
            m = re.search(r"COPIED ([0-9A-F]{8})\nCALLS((?: [0-9A-F]{8}){3})\nINT13((?: [0-9A-F]{8}){5})\n"
                          r"API ([0-9A-F]{2})((?: [0-9A-F]{8}){4})\nNEST13: done", s)
            if not m:
                self.fail("%s: not whole" % n)
                continue
            calls, i13, api = ([int(x, 16) for x in m.group(k).split()] for k in (2, 3, 5))
            self.res[n + " numbers"] = dict(zip(("int08", "int09", "indos"), calls)), \
                dict(zip(("served", "AAh", "other error", "other bytes", "last error"), i13)), \
                dict(zip(("served", "busy", "other", "last"), api))
            if int(m.group(1), 16) != 2097152:
                self.fail("%s: %s bytes copied" % (n, m.group(1)))
            if not calls[0] or not calls[1] or not calls[2]:
                self.fail("%s: calls from INT 08h, INT 09h, with InDOS: %r" % (n, calls))
            if i13[2] or i13[3]:
                self.fail("%s: INT 13h: an error other than AAh, or other bytes: %r" % (n, i13))
            if i13[0] + i13[1] == 0 or (n == "N2.TXT" and not i13[1]):
                self.fail("%s: INT 13h: %r" % (n, i13))
            if api[2] or not api[0] + api[1]:
                self.fail("%s: the interface: %r" % (n, api))
        for i in (1, 2):
            if get_vol(self.img(i), "N.BIN") != gen_data(2097152, 77):
                self.fail("stick %d: the file is not the one copied" % i)

    def sc_cost(self):
        self.cmd("C:\\RDCU\\CALLCOST > C:\\RDCU\\COST.TXT", "cost", 300)
        self.cmd("MEM /C > C:\\RDCU\\MEM2.TXT", "mem", 60)
        self.cmd("C:\\RDCU\\CALLCOST > C:\\RDCU\\COST2.TXT", "cost2", 300)

    def j_cost(self):
        for n in ("COST.TXT", "COST2.TXT"):
            s = "\n".join(self.out(n))
            m = re.search(r"LEAST ([0-9A-F]{8})\nSUM ([0-9A-F]{16})", s)
            if not m and n == "COST.TXT":
                self.fail(n + ": no figures")
            elif not m:
                self.res.setdefault("notes", []).append(n + ": no figures")
            else:
                self.res[n + " least, mean"] = [int(m.group(1), 16), int(m.group(2), 16) // 4096]
        self.res["init"] = [x.strip() for x in self.log().split("\n") if "stay" in x or "kHz" in x or "switch" in x][:12]

    def config(self):
        a = self.a
        mem = a.mem
        files = {}
        if mem.startswith("jemm"):
            exe = "JEMMEX.EXE" if mem.startswith("jemmex") else "JEMM386.EXE"
            with open(os.path.join(a.jemm, exe), "rb") as f:
                files["/RDCU/" + exe] = f.read()
            s = SYSTEMS[a.system]
            lines = [] if exe == "JEMMEX.EXE" else [s["xms"]]
            lines += ["DEVICE=C:\\RDCU\\%s NOEMS" % exe, "DOS=HIGH,UMB", "FILES=30", "BUFFERS=20", "LASTDRIVE=Z", s["shell"],
                      ("DEVICEHIGH=" if mem.endswith("high") else "DEVICE=") + "C:\\RDCU\\RDCUDOS.SYS"]
        else:
            lines = H.config_sys(a.system, mem).split("\r\n")[:-1]
        if a.no_driver:
            lines = [x for x in lines if "RDCUDOS" not in x]
        elif a.scenario in ("gone", "nest"):
            lines[-1] += " /R:4"
        return "\r\n".join(lines) + "\r\n", files

    def go(self):
        a = self.a
        self.letter = None
        make_disk(a.base, self.disk, a.qemu)
        text, files = self.config()
        s = SYSTEMS[a.system]
        files.update({"/" + s["config"]: text.encode("ascii"),
                      "/" + s["autoexec"]: H.autoexec(a.system).encode("ascii")})
        for n in COMS[a.scenario]:
            files["/RDCU/" + n.upper() + ".COM"] = self.com(n)
        for n in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
            with open(os.path.join(a.driver, n), "rb") as f:
                files["/RDCU/" + n] = f.read()
        if a.scenario == "nest":
            files["/RDCU/F2M.BIN"] = gen_data(2097152, 77)
        if s.get("msdos_sys"):
            files["/MSDOS.SYS"] = H.msdos_sys_prompt(get_file(self.disk, "/MSDOS.SYS").decode("latin-1")).encode("latin-1")
        put_files(self.disk, files)
        n = {"query": 1, "trace": 1, "edge": 1, "gone": 3, "nest": 2, "cost": 0}[a.scenario]
        self.boot = a.scenario in ("edge", "gone", "nest")
        f32 = a.scenario in ("query", "trace") and a.system != "msdos622"
        for i in range(1, n + 1):
            make_vol(self.img(i), 64, f32, {"KNOWN.TXT": KEY, "K%d.BIN" % i: gen_data(65536, 30 + i)}, "EDGE%d" % i)
        self.before = {i: open(self.img(i), "rb").read() for i in range(1, n + 1)}
        self.start()
        try:
            self.body()
        finally:
            self.stop()
            if ("RDC USB Driver for DOS " in self.log()) == a.no_driver:
                self.fail("the driver loaded: %r" % (not a.no_driver and False))
            getattr(self, "j_" + a.scenario)()
            mem = get_file(self.disk, "/RDCU/MEMC.TXT")
            self.res["memc"] = [x.rstrip() for x in (mem or b"").decode("ascii", "replace").replace("\r\n", "\n").split("\n")
                                if re.search("RDCU|JEMM|EMM386|HIMEM", x.upper())]
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                json.dump(self.res, f, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scenario", required=True, choices=sorted(COMS))
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14", "msdos71"])
    ap.add_argument("--mem", required=True,
                    choices=["raw", "vcpi", "high", "jemm386", "jemmex", "jemm386high", "jemmexhigh"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4890)
    ap.add_argument("--nasm", default="")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--jemm", default="")
    ap.add_argument("--icount", type=int, default=0)
    ap.add_argument("--no-driver", action="store_true")
    ap.add_argument("--expect-query08", action="store_true")
    a = ap.parse_args()
    a.calls = a.aside = False
    r = Edge(a)
    r.go()
    print("edgerun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
