"""Runs DOS commands once on a copy of a guest disk, headless, and keeps the
disk as they left it.

  guestrun.py --disk IN --out OUT --port N --work DIR
              [--put HOSTFILE=GUESTPATH ...] [--putdir HOSTDIR=GUESTDIR ...]
              [--cmd "LINE" ...] [--keys "K1 K2 ..."] [--timeout S]

The files are copied in first; AUTOEXEC.BAT gets the command lines at its
end, run once, each one's screen kept (the screen is read every second and
every line seen is written to WORK\\screen.txt), then the marker @@CMDEXIT.
--keys: QEMU key names sent, one every 2 seconds, once the guest has run
for --keys-after seconds (20 by default; for a program that waits for a
key, or to leave Windows). After the marker the
guest is stopped and the added lines are taken out of AUTOEXEC.BAT again.
--hold: after the marker AUTOEXEC.BAT waits at PAUSE, so that the guest is
stopped before anything after it runs: on Windows 95, which starts itself
when AUTOEXEC.BAT ends, a stop while Windows loads leaves its "did not
finish loading" mark, and the next start offers Safe mode.
"""
import argparse
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402
import fatimg  # noqa: E402

MARK = b"\r\nREM @@GUESTRUN\r\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--disk", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--put", action="append", default=[])
    ap.add_argument("--putdir", action="append", default=[])
    ap.add_argument("--cmd", action="append", default=[])
    ap.add_argument("--keys", default="")
    ap.add_argument("--keys-after", type=float, default=20)
    ap.add_argument("--autoexec", default="AUTOEXEC.BAT")
    ap.add_argument("--hold", action="store_true")
    ap.add_argument("--timeout", type=float, default=600)
    ap.add_argument("--ram", type=int, default=32)
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    if os.path.abspath(a.disk) != os.path.abspath(a.out):
        shutil.copyfile(a.disk, a.out)
    fs = fatimg.open_fs(a.out)
    for spec in a.put:
        h, g = spec.split("=", 1)
        g = g.replace("\\", "/")
        fs.makedirs(os.path.dirname(g) or "/", recreate=True)
        fs.writebytes(g, open(h, "rb").read())
    for spec in a.putdir:
        h, g = spec.split("=", 1)
        g = g.replace("\\", "/").rstrip("/")
        fs.makedirs(g, recreate=True)
        for fn in sorted(os.listdir(h)):
            if os.path.isfile(os.path.join(h, fn)):
                fs.writebytes(g + "/" + fn.upper(), open(os.path.join(h, fn), "rb").read())
    auto_path = "/" + a.autoexec
    auto = fs.readbytes(auto_path)
    if MARK in auto:  # left by a run that did not finish
        auto = auto[:auto.find(MARK)] + b"\r\n"
    add = MARK + b"\r\n".join(c.encode() for c in a.cmd) + b"\r\nECHO @@CMDEXIT\r\n" + \
        (b"PAUSE\r\n" if a.hold else b"")
    fs.writebytes(auto_path, auto + add)
    fs.close()

    cmd = dosvm.qemu_command(a.out, a.port, mem=a.ram)
    p = dosvm.start(cmd, os.path.join(a.work, "qemu"))
    ok = False
    try:
        q = dosvm.Qmp(a.port)
        scr = dosvm.Screen(q, os.path.join(a.work, "vga.bin"))
        t0 = time.time()
        keys = a.keys.split()
        n = 0
        while time.time() - t0 < a.timeout:
            time.sleep(1)
            rows = scr.poll()
            if any("@@CMDEXIT" in r for r in rows):
                ok = True
                break
            if keys and time.time() - t0 > a.keys_after:
                q.key(keys.pop(0), 2)
            if time.time() - t0 > 30 * (n + 1):
                n += 1
                q.shot(os.path.join(a.work, "s%03d.png" % n))
        q.shot(os.path.join(a.work, "last.png"))
        open(os.path.join(a.work, "screen.txt"), "w").write("\n".join(scr.seen) + "\n")
        time.sleep(3)
        try:
            q.cmd("quit")
        except (RuntimeError, OSError):
            pass
    finally:
        time.sleep(1)
        dosvm.kill(p)
    fs = fatimg.open_fs(a.out)
    auto = fs.readbytes(auto_path)
    i = auto.find(MARK)
    if i >= 0:
        fs.writebytes(auto_path, auto[:i] + b"\r\n")
    fs.close()
    print("commands ran to the end" if ok else "timeout; see the screendumps")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
