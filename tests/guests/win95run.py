"""One run of a USB check on an installed Windows 95 guest in QEMU.

  win95run.py --base DISK --controller CTL --kind S|L|H|N --bin DIR
              --work DIR --port N [--winusb DIR] [--ram 32] [--timeout S]
              [--answer "SECONDS:KEY KEY ..." ...] [--no-restart]

DISK is an installed guest's disk image (with or without WINUSB); it is
copied into WORK and never written. CTL: a controller of dosvm.CONTROLLERS.
DIR of --bin holds DELAY.COM; --winusb, when given, the built WINUSB files,
of which WININFO.EXE is put into C:\\RT (used only where WINUSB is
installed).

Windows runs in graphics mode, so the guest's markers come over COM1:
C:\\RT\\CHK.BAT, started by WIN.INI's run= once Windows is up, writes them
with ECHO @@NAME>COM1 and QEMU writes COM1 to WORK\\com1.txt, which this
script follows. The kinds of run:

  S  the sticks of baseline.py's S run present from power on (a FAT16 stick
     on root port 1, a hub on root port 2 with a FAT16 and a FAT32 stick
     behind it; on a bare EHCI the three sticks on root ports 1 to 3);
  L  the same sticks plugged in by device_add once Windows has started
     (@@PLUG), so that SeaBIOS never sees them;
  H  a USB keyboard and a USB mouse plugged in once Windows has started
     (@@PLUG; a keyboard or mouse SeaBIOS sees at boot makes Windows 95's
     MS-DOS sessions refuse to run, as WINUSB's manual says of QEMU); the
     keyboard types into COPY CON in the MS-DOS session (@@KBD), the mouse
     is moved and the screen compared before and after (@@MOUSE);
  N  the controller alone, nothing plugged in.

In every kind CHK.BAT exports HKEY_LOCAL_MACHINE\\Enum and HKEY_DYN_DATA's
Config Manager branch with REGEDIT /E (what Device Manager shows, its
problem codes included), writes VER and, where WINUSB is installed, WININFO.
In S and L it then reads and writes each stick as baseline.py's STICK.BAT
does, plugs in a stick (@@HOTPLUG), waits for its letter, unplugs it
(@@UNPLUG), and exports the registry again. Then it asks Windows to shut
down (RUNDLL USER.EXE,ExitWindows; @@SHUTDOWN). Unless --no-restart, the
machine is then reset and boots once more: the second CHK.BAT (BOOT2)
finds the first stick, lists it, exports the registry and shuts down.

Windows asks before ending the MS-DOS session that asked it to shut down;
12 seconds after @@SHUTDOWN the script answers OK (Enter). Windows then
turns the machine off through APM; QEMU runs with -no-shutdown, so its
status becomes "shutdown", and the script resets it for the second boot.

Windows 95 OSR2 shows its Update Device Driver Wizard (Next, then Finish)
for every new device, and New Hardware Found boxes: the script sends
Enter every 10 seconds all through S, L and N runs (keys in the MS-DOS
session are not read there), and in H runs only until 200 seconds after
@@PLUG, before the keyboard is read. In H runs the keys go to the USB
keyboard (QEMU sends keys to the keyboard added last), so they reach
Windows only through a USB driver. While the screen is in text mode before
Windows starts, the startup menu is answered with 1 (Normal) and a "Press
a key to continue" (a device file missing) with Enter. A CD image is put
into QEMU's IDE CD-ROM drive (D:), so that a look at D: finds a medium.
If CHK.BAT has not started --start-timeout seconds after power on (or the
reset), the run ends there.

The machine runs with -icount shift=2 (--icount): at full speed Windows 95
stops at its start with "While initializing device IOS: Windows protection
error"; at shift 0 it still does. A second QMP port, N+1, takes the
screendumps (dosvm.shot_once).

--answer SECONDS:KEYS sends QEMU key names that many seconds after power
on; several may be given. Screendumps every 20 seconds and at each marker
are kept in WORK. The guest's C:\\RT\\OUT is read back after QEMU stops,
and the sticks compared with what was written, into WORK\\result.json.
--collect does only that, for a run whose QEMU was stopped by hand, with
the markers taken from COM1's file and --note added to its notes.
"""
import argparse
import json
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import baseline  # noqa: E402
import dosvm  # noqa: E402
import fatimg  # noqa: E402

LET = baseline.LETTERS
WAIT30 = "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30"


def chk_bat(kind, winfo):
    w = "C:\\RT\\WININFO" if winfo else None
    L = ["@ECHO OFF",
         "IF EXIST C:\\RT\\OUT\\BOOT1.TXT GOTO SECOND",
         "ECHO BOOT1> C:\\RT\\OUT\\BOOT1.TXT",
         "ECHO @@START>COM1",
         "VER > C:\\RT\\OUT\\VER.TXT"]
    if kind in ("L", "H"):
        L += ["ECHO @@PLUG>COM1"]
    if kind == "L":
        # each stick gets 8 x 30 waits of a second (guest time) for its
        # letter: under -icount Windows installs each new device slowly
        L += ["SET P=",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "SET P=",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWNHUB.TXT",
              "SET P=",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "FOR %I IN (" + WAIT30 + ") DO CALL C:\\RT\\WAITF KNOWN32.TXT",
              "C:\\RT\\DELAY 20"]
    if kind == "H":
        L += ["C:\\RT\\DELAY 150",
              "ECHO @@KBD>COM1",
              "COPY CON C:\\RT\\OUT\\KBD.TXT",
              "ECHO @@MOUSE>COM1",
              "C:\\RT\\DELAY 15"]
    if kind == "N":
        L += ["C:\\RT\\DELAY 10"]
    L += ["ECHO @@REG1>COM1",
          "START /W REGEDIT /E C:\\RT\\OUT\\ENUM1.REG HKEY_LOCAL_MACHINE\\Enum",
          "START /W REGEDIT /E C:\\RT\\OUT\\DYN1.REG \"HKEY_DYN_DATA\\Config Manager\""]
    if w:
        L += ["%s > C:\\RT\\OUT\\WININFO.TXT" % w, "%s /T > C:\\RT\\OUT\\TREE.TXT" % w]
    if kind in ("S", "L"):
        L += ["ECHO @@STICKS>COM1",
              "FOR %%L IN (E F G H I J) DO IF EXIST %%L:\\NUL CALL C:\\RT\\DIR1 %%L",
              "CALL C:\\RT\\STICK KNOWN16 16",
              "CALL C:\\RT\\STICK KNOWNHUB HB",
              "CALL C:\\RT\\STICK KNOWN32 32",
              "ECHO @@HOTPLUG>COM1",
              "SET P=",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "FOR %%I IN (" + WAIT30 + ") DO CALL C:\\RT\\HPW",
              "ECHO HP LETTER=%P%> C:\\RT\\OUT\\HP.TXT",
              "IF NOT \"%P%\"==\"\" DIR %P%: >> C:\\RT\\OUT\\HP.TXT",
              "IF NOT \"%P%\"==\"\" TYPE %P%:\\HOTPLUG.TXT >> C:\\RT\\OUT\\HP.TXT",
              "ECHO @@UNPLUG>COM1",
              "C:\\RT\\DELAY 15",
              "IF NOT \"%P%\"==\"\" IF EXIST %P%:\\HOTPLUG.TXT ECHO STILL THERE> C:\\RT\\OUT\\HPGONE.TXT",
              "IF NOT EXIST C:\\RT\\OUT\\HPGONE.TXT ECHO GONE> C:\\RT\\OUT\\HPGONE.TXT",
              "START /W REGEDIT /E C:\\RT\\OUT\\ENUM2.REG HKEY_LOCAL_MACHINE\\Enum"]
        if w:
            L += ["%s > C:\\RT\\OUT\\WIUNPLUG.TXT" % w]
    if w:
        L += ["%s /LU > C:\\RT\\OUT\\LOG1.TXT" % w]
    L += ["ECHO @@SHUTDOWN>COM1",
          "START RUNDLL USER.EXE,ExitWindows",
          "GOTO END",
          ":SECOND",
          "ECHO BOOT2> C:\\RT\\OUT\\BOOT2.TXT",
          "ECHO @@START2>COM1",
          "C:\\RT\\DELAY 10",
          "CALL C:\\RT\\FINDL KNOWN16.TXT",
          "ECHO LETTER=%L%> C:\\RT\\OUT\\L2.TXT",
          "IF NOT \"%L%\"==\"\" DIR %L%: > C:\\RT\\OUT\\DIR2.TXT",
          "START /W REGEDIT /E C:\\RT\\OUT\\ENUM3.REG HKEY_LOCAL_MACHINE\\Enum",
          "START /W REGEDIT /E C:\\RT\\OUT\\DYN3.REG \"HKEY_DYN_DATA\\Config Manager\""]
    if w:
        L += ["%s > C:\\RT\\OUT\\WI2.TXT" % w, "%s /LU > C:\\RT\\OUT\\LOG2.TXT" % w]
    L += ["ECHO @@SHUTDOWN2>COM1",
          "START RUNDLL USER.EXE,ExitWindows",
          ":END"]
    return "\r\n".join(L) + "\r\n"


def set_run(disk, line):
    """WIN.INI's run= gets LINE (after what is there)."""
    ini = fatimg.get(disk, "/WINDOWS/WIN.INI").decode("latin-1")
    out, done = [], False
    for x in ini.split("\r\n"):
        if x.lower().startswith("run="):
            x = (x.rstrip() + " " + line).replace("= ", "=")
            done = True
        out.append(x)
    if not done:
        i = [y.strip().lower() for y in out].index("[windows]")
        out.insert(i + 1, "run=" + line)
    fatimg.put(disk, "/WINDOWS/WIN.INI", "\r\n".join(out).encode("latin-1"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--controller", required=True, choices=sorted(dosvm.CONTROLLERS))
    ap.add_argument("--kind", required=True, choices=["S", "L", "H", "N"])
    ap.add_argument("--bin", required=True)
    ap.add_argument("--winusb")
    ap.add_argument("--work", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--ram", type=int, default=32)
    ap.add_argument("--timeout", type=float, default=1200)
    ap.add_argument("--answer", action="append", default=[])
    ap.add_argument("--no-restart", action="store_true")
    ap.add_argument("--icount", type=int, default=2)
    ap.add_argument("--collect", action="store_true",
                    help="only read back the results of WORK, left by a run stopped by hand")
    ap.add_argument("--note", default="")
    ap.add_argument("--start-timeout", type=float, default=1500,
                    help="seconds after power on (or the reset) by which CHK.BAT must have started")
    ap.add_argument("--no-auto-enter", dest="auto_enter", action="store_false")
    a = ap.parse_args()

    work = os.path.abspath(a.work)
    if a.collect:
        # a run whose script ended before reading back (QEMU stopped by
        # hand): its markers from COM1, then the read-back
        com1 = os.path.join(work, "com1.txt")
        text = open(com1, "rb").read().decode("latin-1") if os.path.exists(com1) else ""
        res = dict(base=a.base, controller=a.controller, kind=a.kind, notes=[
            "collected after QEMU was stopped by hand"] + ([a.note] if a.note else []),
            markers=[[m, None] for m in text.split() if m.startswith("@@")])
        readback(work, os.path.join(work, "disk.img"), res,
                 fatimg.known_files("BIGWRITE")["BIGWRITE.BIN"])
        return
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    disk = os.path.join(work, "disk.img")
    shutil.copyfile(a.base, disk)
    hs_only = a.controller in dosvm.HIGH_SPEED_ONLY
    res = dict(base=a.base, controller=a.controller, kind=a.kind, markers=[], notes=[])
    if hs_only and a.kind == "H":
        res["notes"].append("no full-speed device on a bare EHCI: not run")
        json.dump(res, open(os.path.join(work, "result.json"), "w"), indent=1)
        return

    files = {"RT/DELAY.COM": open(os.path.join(a.bin, "DELAY.COM"), "rb").read(),
             "RT/BIG.BIN": fatimg.known_files("BIGWRITE")["BIGWRITE.BIN"],
             "RT/STICK.BAT": baseline.STICK_BAT.replace("\n", "\r\n").encode(),
             "RT/HPW.BAT": baseline.HPW_BAT.replace("\n", "\r\n").encode(),
             "RT/WAITF.BAT": baseline.WAITF_BAT.replace("\n", "\r\n").encode(),
             "RT/FINDL.BAT": baseline.FINDL_BAT.replace("\n", "\r\n").encode(),
             "RT/DIR1.BAT": b"DIR %1: > C:\\RT\\OUT\\DA%1.TXT\r\n",
             "RT/OUT/README.TXT": b"results\r\n"}
    winfo = bool(a.winusb)
    if winfo:
        files["RT/WININFO.EXE"] = open(os.path.join(a.winusb, "WININFO.EXE"), "rb").read()
    files["RT/CHK.BAT"] = chk_bat(a.kind, winfo).encode()
    for p, b in files.items():
        fatimg.put(disk, "/" + p, b)
    set_run(disk, "C:\\RT\\CHK.BAT")

    devs = baseline.devices_for(a.kind, a.controller, work, hs_only) if a.kind != "N" else []
    if a.kind == "H":
        for x in devs:
            x["late"] = True
    if a.kind in ("S", "L"):
        fatimg.mkstick(os.path.join(work, "shp.img"), 20, 16, "HOTPLUG", [],
                       extra={"HOTPLUG.TXT": b"HOT PLUGGED STICK\r\n"})
    com1 = os.path.join(work, "com1.txt")
    # a CD in QEMU's IDE CD-ROM drive (D:), so that a look at D: finds a
    # medium instead of asking Abort, Retry, Fail
    baseline.mkiso(os.path.join(work, "cd.iso"))
    cmd = dosvm.qemu_command(disk, a.port, mem=a.ram, controller=a.controller,
                             cdrom=os.path.join(work, "cd.iso"),
                             devices=[x for x in devs if not x.get("late")], serial=com1,
                             extra=["-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % (a.port + 1),
                                    "-no-shutdown", "-icount", "shift=%d" % a.icount])
    res["qemu"] = " ".join(cmd)
    answers = []
    for s in a.answer:
        t, k = s.split(":", 1)
        answers.append([float(t), k.split()])
    p = dosvm.start(cmd, os.path.join(work, "qemu"))
    res["pid"] = p.pid
    shots = 0
    try:
        q = dosvm.Qmp(a.port)
        t0 = time.time()
        end = t0 + a.timeout
        seen = set()
        mark_t = {}
        last_shot = 0
        last_text = 0
        last_enter = 0
        scr = dosvm.Screen(q, os.path.join(work, "vga.bin"))

        def shot(name):
            nonlocal shots
            shots += 1
            dosvm.shot_once(a.port + 1, os.path.join(work, "%03d-%s.png" % (shots, name)))

        def mark(m):
            if m in seen:
                return False
            seen.add(m)
            mark_t[m] = time.time()
            res["markers"].append([m, round(time.time() - t0, 1)])
            return True

        shut_at = None
        while time.time() < end:
            now = time.time() - t0
            st = q.status()
            if st == "shutdown":
                # Windows turned the machine off (APM); -no-shutdown keeps QEMU
                if mark("off1" if "reset" not in seen else "off2"):
                    shot("off")
                if "reset" in seen or a.no_restart:
                    break
                mark("reset")
                q.cmd("system_reset")
                q.cmd("cont")
                continue
            text = open(com1, "rb").read().decode("latin-1") if os.path.exists(com1) else ""
            booting = ("@@START" not in text) if "reset" not in seen else ("@@START2" not in text)
            if booting and now - last_text >= 2:
                # text mode before Windows: the startup menu, a missing
                # device file
                last_text = now
                try:
                    rows = scr.poll()
                except RuntimeError:
                    rows = []
                if any("Press a key to continue" in r for r in rows):
                    if mark("devfile-missing" + ("-2" if "reset" in seen else "")):
                        res["notes"].append("before Windows: " + " / ".join(
                            r.strip() for r in rows if r.strip())[-200:])
                    q.key("ret", 1)
                if any("Startup Menu" in r for r in rows):
                    mark("startup-menu" + ("-2" if "reset" in seen else ""))
                    q.key("1", 0.5)
                    q.key("ret", 1)
            # Windows 95 OSR2 asks about each new device with its Update
            # Device Driver Wizard (Next, then Finish) and New Hardware
            # Found boxes: Enter while they are expected (before @@START,
            # and for a while after each plug-in), every 15 seconds
            if a.auto_enter and now - last_enter >= 10:
                # not once Windows is asked to shut down: Enter in the
                # closing MS-DOS session holds the shutdown up
                win = (a.kind != "H" and "@@SHUTDOWN" not in seen) or booting or (
                    "@@PLUG" in mark_t and time.time() - mark_t["@@PLUG"] < 200)
                if a.kind == "H" and "@@PLUG" in mark_t and time.time() - mark_t["@@PLUG"] > 200:
                    win = False
                if win and "@@KBD" not in seen:
                    last_enter = now
                    q.key("ret", 0.3)
                    res["enters"] = res.get("enters", 0) + 1
            for t_k in answers:
                if t_k[1] and now >= t_k[0]:
                    for k in t_k[1]:
                        q.key(k, 1.0)
                    res["notes"].append("keys at %d s: %s" % (t_k[0], " ".join(t_k[1])))
                    t_k[1] = []
            if now - last_shot >= 20:
                last_shot = now
                shot("t%04d" % now)
            if "@@START" in text and mark("@@START"):
                shot("start")
            if "@@PLUG" in text and mark("@@PLUG"):
                time.sleep(2)
                for x in devs:
                    if x["kind"] == "hub":
                        q.cmd("device_add", driver="usb-hub", id=x["id"], bus="usb.0", port=x["port"])
                    elif x["kind"] == "stick":
                        q.hmp("drive_add 0 if=none,id=%s_d,format=raw,file=%s"
                              % (x["id"], x["file"].replace("\\", "/")))
                        q.cmd("device_add", driver="usb-storage", id=x["id"], drive=x["id"] + "_d",
                              bus="usb.0", port=x["port"])
                    elif x["kind"] in ("kbd", "mouse"):
                        q.cmd("device_add", driver="usb-" + x["kind"], id=x["id"], bus="usb.0",
                              port=x["port"])
                    time.sleep(2)
                res["notes"].append("devices plugged in by device_add after Windows started")
            if "@@KBD" in text and mark("@@KBD"):
                time.sleep(3)
                shot("before-keys")
                # slowly: under -icount the guest runs slower than the host
                q.type("USB KEYS 123 abc\n", 1.0)
                q.key("ctrl-z", 1.5)
                q.key("ret", 1.5)
                time.sleep(2)
                shot("after-keys")
            if "@@MOUSE" in text and mark("@@MOUSE"):
                time.sleep(2)
                shot("before-mouse")
                for _ in range(10):
                    q.mouse_move(20, 10)
                    time.sleep(0.2)
                time.sleep(2)
                shot("after-mouse")
            if "@@HOTPLUG" in text and mark("@@HOTPLUG"):
                shot("before-hotplug")
                time.sleep(2)
                hp = os.path.join(work, "shp.img").replace("\\", "/")
                q.hmp("drive_add 0 if=none,id=hp_d,format=raw,file=%s" % hp)
                q.cmd("device_add", driver="usb-storage", id="hp", drive="hp_d", bus="usb.0",
                      port=baseline.hotplug_port(a.controller, hs_only))
                res["notes"].append("hot plug on port %s" % baseline.hotplug_port(a.controller, hs_only))
            if "@@UNPLUG" in text and mark("@@UNPLUG"):
                shot("plugged")
                try:
                    q.cmd("device_del", id="hp")
                except RuntimeError as e:
                    res["notes"].append("device_del failed: %s" % e)
                time.sleep(4)
                shot("unplugged")
            for m in ("@@REG1", "@@STICKS", "@@START2"):
                if m in text and mark(m):
                    shot(m[2:].lower())
            if "@@SHUTDOWN" in text and "ok1" not in seen and                     time.time() - mark_t.get("@@SHUTDOWN", 1e18) > 12:
                # Windows asks to end the MS-DOS session that asked it to
                # shut down: OK
                mark("ok1")
                shot("quit-box")
                q.key("ret", 1)
            if "@@SHUTDOWN2" in text and "ok2" not in seen and                     time.time() - mark_t.get("@@SHUTDOWN2", 1e18) > 12:
                mark("ok2")
                shot("quit-box2")
                q.key("ret", 1)
            if "@@SHUTDOWN2" in text:
                if mark("@@SHUTDOWN2"):
                    shut_at = time.time()
                if time.time() - shut_at > 300:
                    shot("not-off2")
                    break
            elif "@@SHUTDOWN" in text:
                if mark("@@SHUTDOWN"):
                    shut_at = time.time()
                if time.time() - shut_at > 300 and "reset" not in seen:
                    # not turned off: reset by hand
                    shot("not-off")
                    if a.no_restart:
                        break
                    mark("reset")
                    q.cmd("system_reset")
            if booting and "reset" not in seen and now > a.start_timeout:
                mark("no-start")
                shot("no-start")
                break
            if booting and "reset" in seen and time.time() - mark_t["reset"] > a.start_timeout:
                mark("no-start2")
                shot("no-start2")
                break
            time.sleep(0.5)
        else:
            res["notes"].append("timeout")
        shot("last")
        try:
            q.cmd("quit")
        except (RuntimeError, OSError):
            pass
        q.close()
    finally:
        time.sleep(1)
        dosvm.kill(p)

    readback(work, disk, res, files["RT/BIG.BIN"])


def readback(work, disk, res, big):
    """C:\\RT\\OUT of the guest's disk and the sticks, into WORK\\result.json."""
    out = os.path.join(work, "out")
    os.makedirs(out, exist_ok=True)
    try:
        for fn in fatimg.ls(disk, "/RT/OUT"):
            open(os.path.join(out, fn), "wb").write(fatimg.get(disk, "/RT/OUT/" + fn))
    except Exception as e:  # noqa: BLE001
        res["notes"].append("reading C:\\RT\\OUT failed: %s" % e)
    checks = {}
    for tag, name in (("16", "KNOWN16"), ("HB", "KNOWNHUB"), ("32", "KNOWN32")):
        kb = os.path.join(out, "K%s.BIN" % tag)
        if os.path.exists(kb):
            checks["copy_off_" + tag] = open(kb, "rb").read() == fatimg.known_files(name)[name + ".BIN"]
    for tag, img in (("16", "s16.img"), ("HB", "shub.img"), ("32", "s32.img")):
        pth = os.path.join(work, img)
        if os.path.exists(pth):
            try:
                names = fatimg.ls(pth)
                checks["stick_files_" + tag] = names
                if "WRITE.BIN" in names:
                    checks["write_bin_" + tag] = fatimg.get(pth, "/WRITE.BIN") == big
                if "WRITE.TXT" in names:
                    checks["write_txt_" + tag] = fatimg.get(pth, "/WRITE.TXT").decode("latin-1").strip()
            except Exception as e:  # noqa: BLE001
                checks["stick_" + tag] = "unreadable: %s" % e
    res["checks"] = checks
    json.dump(res, open(os.path.join(work, "result.json"), "w"), indent=1)
    print(json.dumps(res["markers"]))



if __name__ == "__main__":
    main()
