"""A write to a USB stick step by step, for diagnosing a write failure.

  diagwrite.py --base DISK --system msdos622|fd14 --controller CTL
               --winusb DIR --work DIR --port N [--opts "/SWITCHES"]
               [--late] [--sizes 1,4,64,300]

Boots a copy of DISK with WINUSB (CONFIG.SYS as baseline.py writes it, mem
x) and one FAT16 stick on root port 1 (plugged in after boot with --late),
then types each step at the prompt through the PS/2 keyboard and keeps the
screen after it: the stick's letter from WININFO, DIR, a one-line file
written with ECHO and typed back, then files of each size in KiB (made on C:
by the guest's COPY of a known file) copied to the stick and compared with
FC /B, then WININFO /LU. Every screen is written to WORK\\steps.txt.
"""
import argparse
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import baseline  # noqa: E402
import dosvm  # noqa: E402
import fatimg  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True)
    ap.add_argument("--controller", required=True)
    ap.add_argument("--winusb", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--opts", default="")
    ap.add_argument("--late", action="store_true")
    ap.add_argument("--sizes", default="1,4,64,300")
    a = ap.parse_args()
    work = os.path.abspath(a.work)
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    disk = os.path.join(work, "disk.img")
    shutil.copyfile(a.base, disk)
    s = baseline.SYSTEMS[a.system]
    for fn in ("WINUSB.SYS", "WINUCORE.BIN", "WININFO.EXE"):
        fatimg.put(disk, "/RT/" + fn, open(os.path.join(a.winusb, fn), "rb").read())
    sizes = [int(x) for x in a.sizes.split(",")]
    for k in sizes:
        fatimg.put(disk, "/RT/F%d.BIN" % k, fatimg.known_files("BIGWRITE")["BIGWRITE.BIN"][:k * 1024]
                   if k <= 300 else b"\xa5" * (k * 1024))
    fatimg.put(disk, "/" + s["config"], baseline.config_sys(a.system, "x", "C:\\RT", a.opts).encode())
    fatimg.put(disk, "/" + s["autoexec"], ("@ECHO OFF\r\nPROMPT $P$G\r\nPATH %s;C:\\RT\r\n" % s["dos"]).encode())
    stick = os.path.join(work, "stick.img")
    fatimg.mkstick(stick, 40, 16, "DIAG", ["KNOWN16"])
    dev = [dict(kind="stick", id="st", port="1", file=stick)]
    cmd = dosvm.qemu_command(disk, a.port, controller=a.controller,
                             devices=[] if a.late else dev,
                             serial=os.path.join(work, "serial.txt"))
    p = dosvm.start(cmd, os.path.join(work, "qemu"))
    out = open(os.path.join(work, "steps.txt"), "w")
    try:
        q = dosvm.Qmp(a.port)
        time.sleep(20)
        if a.late:
            q.hmp("drive_add 0 if=none,id=st_d,format=raw,file=%s" % stick.replace("\\", "/"))
            q.cmd("device_add", driver="usb-storage", id="st", drive="st_d", bus="usb.0", port="1")
            time.sleep(8)

        def step(line, wait=6):
            q.type("CLS\n")
            time.sleep(1)
            q.type(line + "\n", 0.08)
            time.sleep(wait)
            rows = q.text(os.path.join(work, "vga.bin"))
            if any("Abort" in r or "(F)ail" in r for r in rows):
                q.type("f")
                time.sleep(3)
                rows += ["--- answered F ---"] + q.text(os.path.join(work, "vga.bin"))
            out.write("=== %s\n%s\n" % (line, "\n".join(r for r in rows if r.strip())))
            out.flush()
            return rows

        rows = step("WININFO")
        letter = None
        for r in rows:
            if "slot   disk0" in r:
                letter = r.split(":")[0].strip()
        if letter is None:
            for r in rows:
                if "(also BIOS disk)" in r:
                    letter = "D"
        letter = letter or "D"
        step("DIR %s:" % letter)
        step("ECHO ONE LINE> %s:\\SMALL.TXT" % letter)
        step("TYPE %s:\\SMALL.TXT" % letter)
        for k in sizes:
            step("COPY C:\\RT\\F%d.BIN %s:\\" % (k, letter), 15)
            step("FC /B C:\\RT\\F%d.BIN %s:\\F%d.BIN" % (k, letter, k), 15)
        step("WININFO /LU", 6)
        q.shot(os.path.join(work, "last.png"))
        try:
            q.cmd("quit")
        except (RuntimeError, OSError):
            pass
    finally:
        out.close()
        time.sleep(1)
        dosvm.kill(p)


if __name__ == "__main__":
    main()
