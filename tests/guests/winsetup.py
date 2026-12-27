"""Sets up Windows 3.1, 3.11 or Windows for Workgroups 3.11 on a copy of an
installed MS-DOS disk, by Setup's batch mode (SETUP /H:), headless.

  winsetup.py --dos DISK --out DISK --src DIR --shh FILE --port N --work DIR

DIR holds the files of every Setup floppy, extracted into one folder (the
way Setup runs from a network share); they are copied to C:\\WINSRC with the
SHH file as C:\\WINSRC\\RDC.SHH. AUTOEXEC.BAT runs
SETUP /H:C:\\WINSRC\\RDC.SHH once; the script waits for Setup to leave to DOS
(the SHH says endopt = exit) and takes a screendump every 30 seconds.
CONFIG.SYS and AUTOEXEC.BAT as Setup changed them are kept; the source
folder is left on the disk.
"""
import argparse
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402
import fatimg  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dos", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--shh", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--timeout", type=float, default=1800)
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    shutil.copyfile(a.dos, a.out)
    fs = fatimg.open_fs(a.out)
    fs.makedirs("/WINSRC", recreate=True)
    for fn in sorted(os.listdir(a.src)):
        p = os.path.join(a.src, fn)
        if os.path.isfile(p):
            fs.writebytes("/WINSRC/" + fn.upper(), open(p, "rb").read())
    fs.writebytes("/WINSRC/RDC.SHH", open(a.shh, "rb").read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
    auto = fs.readbytes("/AUTOEXEC.BAT")
    fs.writebytes("/AUTOEXEC.ORG", auto)
    fs.writebytes("/AUTOEXEC.BAT", auto + b"\r\nIF EXIST C:\\WINSRC\\DONE.TXT GOTO END\r\n"
                  b"ECHO X> C:\\WINSRC\\DONE.TXT\r\nCD \\WINSRC\r\nSETUP /H:C:\\WINSRC\\RDC.SHH\r\n"
                  b"CD \\\r\nECHO @@SETUPEXIT\r\n:END\r\n")
    fs.close()
    cmd = dosvm.qemu_command(a.out, a.port, mem=32)
    p = dosvm.start(cmd, os.path.join(a.work, "qemu"))
    ok = False
    try:
        q = dosvm.Qmp(a.port)
        t0 = time.time()
        n = 0
        while time.time() - t0 < a.timeout:
            time.sleep(10)
            rows = q.text(os.path.join(a.work, "vga.bin"))
            if any("@@SETUPEXIT" in r for r in rows):
                ok = True
                q.shot(os.path.join(a.work, "exit.png"))
                open(os.path.join(a.work, "exit.txt"), "w").write("\n".join(rows) + "\n")
                break
            if time.time() - t0 > 30 * (n + 1):
                n += 1
                q.shot(os.path.join(a.work, "s%03d.png" % n))
        try:
            q.cmd("quit")
        except (RuntimeError, OSError):
            pass
    finally:
        time.sleep(1)
        dosvm.kill(p)
    if ok:
        # AUTOEXEC.BAT as Setup left it, without the lines added above.
        fs = fatimg.open_fs(a.out)
        auto = fs.readbytes("/AUTOEXEC.BAT")
        i = auto.find(b"\r\nIF EXIST C:\\WINSRC\\DONE.TXT")
        if i >= 0:
            fs.writebytes("/AUTOEXEC.BAT", auto[:i] + b"\r\n")
        fs.close()
    print("setup left to DOS" if ok else "setup did not finish; see the screendumps")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
