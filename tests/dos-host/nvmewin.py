#!/usr/bin/env python3
"""nvmewin.py - one reading of a dock's NVMe disk under Windows 3.1 in 386 enhanced mode
(design record 0010, section 25), or of a drive that stops answering.

Test code, not a driver of this project. nvmerun.py's rig: the disk is behind a USB4 device
router of the emulator (usb4-emu's models), so the driver sees a tunnel's port and needs no
test switch. --base is an installed MS-DOS 6.22 with Windows 3.1 (only read).

    python nvmewin.py --base W31.IMG --driver OUTDIR --vxd DIR --run RUNDIR
        --scenario win|winstd|winoff|doshang|winhang|unplug [--qemu EXE] [--bios DIR] [--port N]

win:      Windows 3.1 enhanced; in a DOS box files copied from the disk and to it; Windows
          left; the disk read and compared in DOS, a restart, compared again; then, with QEMU
          ended, the files read from the images and no sector changed but theirs.
winstd:   the same files under WIN /S, where no other driver takes the controller.
winoff:   the same without /NVME: no letter, not one access of the controller.
doshang:  in DOS the drive stops answering during a write: the write is told as failed and the
          controller is reset; once the drive answers again it is read, and a further write is
          refused (record 0052, section 10.1).
winhang:  the same from a DOS box of Windows.
unplug:   in DOS the device is taken out during a write: the write is told as failed, DOS
          goes on, and nothing outside the partition has changed.

The drive is made to stop answering with QEMU's I/O throttle; a controller reset drains the
held request. Not read here: a write still in a drive's own cache when its power goes.
"""

import argparse
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nvmerun as N  # noqa: E402
from hostrun import CRITICAL as ASKED, autoexec, config_sys, gen_data, get_file, make_disk, put_files, type_text  # noqa: E402

# DOS writes "Abort, Retry, Ignore, Fail?" with capitals, and this rig's matcher minds them
CRITICAL = "(?i)" + ASKED
DONE, READY = "RDCULEGDONE", "RDCUREADY"
STOPPED = {"bps": 0, "bps_rd": 0, "bps_wr": 100, "iops": 0, "iops_rd": 0, "iops_wr": 0}


def leg_bat(hang):
    """the DOS box's work: %1 the disk's letter"""
    lines = ["@ECHO OFF", "C:", "CD \\RDCU"]
    for t, _, _ in N.SIZES:
        lines.append("COPY /B %%1:\\N%s.BIN R%s.BIN >NUL" % (t, t))
    if hang:
        # the write that does not end, then one more, which the drive is not to take
        # the box cleared after each pause, so that a line waited for is this stage's
        lines += ["ECHO " + READY, "PAUSE", "CLS", "COPY /B F8M.BIN %1:\\H8M.BIN", "ECHO " + READY, "PAUSE",
                  "CLS", "COPY /B F1K.BIN %1:\\W1K.BIN"]
    for t, _, _ in [] if hang else N.SIZES:
        lines.append("COPY /B F%s.BIN %%1:\\W%s.BIN >NUL" % (t, t))
    lines += ["ECHO " + DONE, "PAUSE"]
    return "".join(x + "\r\n" for x in lines).encode("ascii")


class Win(N.Nvme):
    # Windows 3.1 does not come up in 386 enhanced mode from a disk on q35's AHCI controller
    boot_ide = True

    def __init__(self, a):
        self.kind = a.scenario
        # what nvmerun's judge and body go by
        a.scenario = "nonvme" if self.kind == "winoff" else "main"
        a.system, a.mem, a.cpu = "msdos622", "raw", a.cpu
        super().__init__(a)
        self.res["scenario"] = self.kind

    def throttle(self, on):
        values = STOPPED if on else dict.fromkeys(STOPPED, 0)
        self.q.cmd("block_set_io_throttle", device="nvd", **values)
        self.event("the drive " + ("stops answering" if on else "answers again"))

    def starts(self):
        """how often the emulator has seen the controller enabled: a release VxD logs nothing"""
        with open(self.trace, encoding="ascii", errors="replace") as f:
            return sum("pci_nvme_mmio_start_success" in ln for ln in f)

    def answer(self, want, tries=12):
        """Fail answered each time DOS asks (the file's closing writes are refused too), until
        want is on the screen"""
        for _ in range(tries):
            if self.wait_screen(want, 10):
                return True
            if self.wait_screen(CRITICAL, 1):
                type_text(self.q, "F")
        return False

    def fail_the_write(self, before):
        """the held write: wait for DOS's error, answer Fail, let the drive go on"""
        ok = self.wait_screen(CRITICAL, 180)
        self.screen("hung-write")
        self.check(ok, "the write on a drive that does not answer is told as failed")
        self.throttle(False)
        if ok:
            type_text(self.q, "F")
        self.check(self.starts() > before, "the controller was reset and enabled again")

    def body(self):
        if not self.boot("boot"):
            return
        letters = re.findall(N.LETTER, self.log())
        self.res["letters"] = letters
        if self.kind == "winoff":
            self.check(not letters, "without /NVME: no letter given")
            letter = "D"
        else:
            self.check(letters, "the NVMe disk has a letter")
            if not letters:
                return
            letter = letters[0]
        if self.kind == "doshang":
            self.cmd("CLS", "cls", 30)
            self.throttle(True)
            before = self.starts()      # before the write is let go
            type_text(self.q, "COPY /B C:\\RDCU\\F8M.BIN %s:\\H8M.BIN\n" % letter)
            self.fail_the_write(before)
            self.check(self.answer(r">\s*$"), "DOS has its prompt again")
            self.refused_write(letter)
            self.same("C:\\RDCU\\N64K.BIN", "%s:\\N64K.BIN" % letter, "still read")
            return
        if self.kind == "unplug":
            self.cmd("CLS", "cls", 30)
            self.throttle(True)
            type_text(self.q, "COPY /B C:\\RDCU\\F8M.BIN %s:\\H8M.BIN\n" % letter)
            time.sleep(3)
            self.q.cmd("device_del", id="enc0")
            self.event("the device taken out during the write")
            ok = self.wait_screen(CRITICAL, 180)
            self.screen("unplugged")
            self.check(ok, "the write is told as failed")
            if ok:
                type_text(self.q, "F")
            self.check(self.answer(r">\s*$"), "DOS has its prompt again")
            return
        if self.kind == "winoff":
            type_text(self.q, "C:\\WINDOWS\\WIN\n")
            time.sleep(60)
            self.screen("windows")
            self.check("Windows ended" not in self.log(), "Windows was still up after a minute")
            self.leave_windows()
            return
        in_dos = self.starts()
        # winstd: standard mode, in which the DOS driver goes on serving the disk
        mode = "/S " if self.kind == "winstd" else ""
        type_text(self.q, "C:\\WINDOWS\\WIN %sC:\\RDCU\\LEG.BAT %s\n" % (mode, letter))
        if self.kind == "winhang":
            if not self.wait_screen(READY, 600):
                self.screen("no-ready")
                self.fail("the DOS box did not get to its writes")
                return
            self.throttle(True)
            before = self.starts()
            type_text(self.q, "\n")
            self.fail_the_write(before)
            self.check(self.answer(READY, 18), "the DOS box goes on")
            type_text(self.q, "\n")
            ok = self.wait_screen(CRITICAL, 180)
            self.screen("refused-write")
            self.check(ok, "a later write on that drive is refused")
            if ok:
                type_text(self.q, "F")
        ok = self.answer(DONE, 30) if self.kind == "winhang" else self.wait_screen(DONE, 1800)
        self.screen("dos-box")
        self.check(ok, "the DOS box ended its copies")
        if not ok:
            return
        if self.kind == "winstd":
            self.check(self.starts() == in_dos, "no other driver started the controller")
        else:
            self.check(self.starts() > in_dos, "Windows' driver started the controller")
        if self.kind == "winhang":
            type_text(self.q, "\n")
            time.sleep(10)
            self.leave_windows()
            return
        for t, n, s in N.SIZES:
            self.written["W%s.BIN" % t] = (n, s)
        type_text(self.q, "\n")         # the box closes
        time.sleep(10)
        self.leave_windows()
        self.same("C:\\RDCU\\F8M.BIN", "%s:\\W8M.BIN" % letter, "after Windows")
        count = len(re.findall(N.LETTER, self.log()))
        if not self.restart():
            return
        again = re.findall(N.LETTER, self.log())[count:]
        self.same("C:\\RDCU\\F8M.BIN", "%s:\\W8M.BIN" % (again[0] if again else letter), "after the restart")

    def leave_windows(self):
        self.q.keys("alt", "f4")
        time.sleep(3)
        self.screen("exit-box")
        self.q.keys("ret")
        self.check(self.wait_screen(r">\s*$", 300), "Windows left, DOS has its prompt")
        time.sleep(5)

    def refused_write(self, letter):
        """the drive answers again, and still takes no write"""
        type_text(self.q, "COPY /B C:\\RDCU\\F1K.BIN %s:\\W1K.BIN\n" % letter)
        ok = self.wait_screen(CRITICAL, 180)
        self.screen("refused-write")
        self.check(ok, "a later write on that drive is refused")
        if ok:
            type_text(self.q, "F")
        self.check(self.answer(r">\s*$"), "DOS has its prompt again after it")

    def judge(self):
        if self.kind in ("win", "winstd", "winoff"):
            super().judge()
        else:
            # a failed write may leave its clusters and entry as DOS left them
            diff = N.changed(self.before, self.img)
            self.check(not [s for s in diff if s < N.PART or s >= self.end], "no sector outside the partition changed")
            for name, (n, s) in self.written.items():
                self.check(N.get_vol(self.img, name) == gen_data(n, s), "%s read back on the host" % name)
        if self.kind in ("win", "winstd"):
            for t, n, s in N.SIZES:
                self.check(get_file(self.disk, "/RDCU/R%s.BIN" % t) == gen_data(n, s + N.THERE),
                           "R%s.BIN as read from the disk under Windows" % t)

    def go(self):
        a = self.a
        make_disk(a.base, self.disk, a.qemu)
        self.image()
        switches = ("" if self.kind == "winoff" else " /NVME") + " /WINVXD:31"
        text = config_sys(a.system, a.mem).replace("RDCUDOS.SYS", "RDCUDOS.SYS" + switches)
        # WIN.COM finds KRNL386.EXE by the PATH
        auto = autoexec(a.system).replace("PATH ", "PATH C:\\WINDOWS;")
        files = {"/CONFIG.SYS": text.encode("ascii"), "/AUTOEXEC.BAT": auto.encode("ascii"),
                 "/RDCU/LEG.BAT": leg_bat(self.kind == "winhang")}
        for t, n, s in N.SIZES:
            files["/RDCU/F%s.BIN" % t] = gen_data(n, s)
            files["/RDCU/N%s.BIN" % t] = gen_data(n, s + N.THERE)
        for folder, names, at in ((a.driver, ("RDCUDOS.SYS", "RDCUCORE.BIN"), ("/RDCU/",)),
                                  (a.vxd, ("RDCUENH.386",), ("/RDCU/", "/WINDOWS/SYSTEM/"))):
            for name in names:
                with open(os.path.join(folder, name), "rb") as f:
                    data = f.read()
                for where in at:
                    files[where + name] = data
        put_files(self.disk, files)
        self.start()
        try:
            self.body()
        except Exception as e:
            self.fail("stopped by %r" % e)
        finally:
            self.stop()
            log = self.log()
            self.check("RDC USB Driver for DOS " in log, "the driver loaded")
            self.judge()
            self.res["nvme log"] = [ln for ln in log.splitlines() if "nvme" in ln.lower()]
            with open(os.path.join(self.dir, "result.json"), "w") as f:
                N.json.dump(self.res, f, indent=1)
            if not a.keep:
                os.remove(self.before)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    for name in ("base", "driver", "vxd", "run"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--scenario", required=True, choices=["win", "winstd", "winoff", "doshang", "winhang", "unplug"])
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--bios", default="")
    ap.add_argument("--port", type=int, default=4870)
    ap.add_argument("--cpu", default="pentium3")
    ap.add_argument("--keep", action="store_true")
    r = Win(ap.parse_args())
    r.go()
    print(N.json.dumps({"checks": r.res.get("checks"), "failures": r.res["failures"]}, indent=1))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
