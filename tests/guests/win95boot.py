"""Starts an installed Windows 95 guest once and shuts it down cleanly.

  win95boot.py --disk DISK --port N --work DIR [--wait S] [--ram 32]
               [--icount 2] [--answer "SECONDS:KEY KEY ..." ...] [--no-off]

DISK is written (use a copy). If the startup menu shows (Windows did not
finish loading the previous time, and offers Safe mode), 1 (Normal) is
chosen. --wait seconds after power on (240 by default) the Start menu's
Shut Down is chosen by keys (Ctrl+Esc, U, Enter) and the script waits for
Windows to turn the machine off (APM; QEMU runs with -no-shutdown, so its
status becomes "shutdown"). --answer sends keys at a time, for a box
Windows shows on the way. --no-off leaves the guest running for driving by
hand (dosvm.py --port N+1), only answers the menu, and returns when QEMU
ends. Screendumps every 20
seconds go to WORK.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--disk", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--wait", type=float, default=240)
    ap.add_argument("--ram", type=int, default=32)
    ap.add_argument("--icount", type=int, default=2)
    ap.add_argument("--answer", action="append", default=[])
    ap.add_argument("--no-off", action="store_true")
    ap.add_argument("--extra", default="")
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    cmd = dosvm.qemu_command(a.disk, a.port, mem=a.ram, extra=[
        "-no-shutdown", "-icount", "shift=%d" % a.icount,
        "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % (a.port + 1)] + a.extra.split())
    p = dosvm.start(cmd, os.path.join(a.work, "boot"))
    answers = []
    for s in a.answer:
        t, k = s.split(":", 1)
        answers.append([float(t), k.split()])
    q = dosvm.Qmp(a.port)
    scr = dosvm.Screen(q, os.path.join(a.work, "vga.bin"))
    t0 = time.time()
    menu = sent = off = pressed = False
    n = 0
    try:
        while time.time() - t0 < a.wait + 300:
            now = time.time() - t0
            if q.status() == "shutdown":
                off = True
                break
            if now < 400:
                try:
                    rows = scr.poll()
                except RuntimeError:
                    rows = []
                if any("Startup Menu" in r for r in rows):
                    q.key("1", 0.5)
                    q.key("ret", 0.5)
                    menu = True
                if any("Press a key to continue" in r for r in rows):
                    # "Cannot find a device file": WIN4G.VXD, which
                    # INSTUSB names in SYSTEM.INI and this build has not
                    if not pressed:
                        print("missing device file: " + " ".join(r.strip() for r in rows if r.strip())[-60:])
                    pressed = True
                    q.key("ret", 0.5)
            for t_k in answers:
                if t_k[1] and now >= t_k[0]:
                    for k in t_k[1]:
                        q.key(k, 1.0)
                    t_k[1] = []
            if now >= 20 * n:
                n += 1
                dosvm.shot_once(a.port + 1, os.path.join(a.work, "b%04d.png" % now))
            if a.no_off and now > 400:
                # stay until QEMU ends, so that it is not stopped with this
                # script's process group
                q.close()
                while p.poll() is None:
                    time.sleep(5)
                return
            if not a.no_off and not sent and now >= a.wait:
                q.key("ctrl-esc", 2)
                q.key("u", 2)
                q.key("ret", 2)
                sent = True
            time.sleep(1)
        dosvm.shot_once(a.port + 1, os.path.join(a.work, "last.png"))
        if off:
            q.cmd("quit")
    finally:
        q.close()
        if not a.no_off:
            time.sleep(1)
            dosvm.kill(p)
    print("menu answered" if menu else "no menu", "; turned off" if off else "; not turned off")
    sys.exit(0 if off or a.no_off else 1)


if __name__ == "__main__":
    main()
