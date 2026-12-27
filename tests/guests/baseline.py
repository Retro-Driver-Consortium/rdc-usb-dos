"""One baseline run of WINUSB on a DOS or Windows 1 to 3 guest in QEMU.

  baseline.py --base DISK --system SYS --controller CTL --kind S|H|T
              --winusb DIR --bin DIR --work DIR --port N
              [--mem x|e|n] [--win none|r|s|3|plain] [--opts "/SWITCHES"]
              [--winusb-path C:\\RT] [--timeout S]

DISK is an installed guest's disk image; it is copied into WORK and never
written. SYS: msdos622 | fd14 (the CONFIG.SYS and AUTOEXEC.BAT this script
writes, and the DOS commands' paths). CTL: a controller of dosvm.CONTROLLERS.

The kinds of run:
  S  storage: a FAT16 stick on root port 1; a hub on root port 2 with a
     second FAT16 stick behind it on its port 1 and a FAT32 stick on its
     port 3 (on a high-speed-only controller the three sticks on root
     ports 1 to 3 and no hub); the driver's banner, MEM, WININFO, each
     stick's letter, a directory listing, a file copied off and compared
     with FC /B, a file written and compared, a text written and typed
     back; then a stick plugged in (device_add) and removed (device_del)
     through QEMU's monitor; then Ctrl+Alt+Del and a second boot.
  H  input: a USB keyboard on root port 1, a USB mouse on root port 2;
     MOUSETST reads INT 33h while the mouse is moved and its left button
     pressed through QMP; then text typed into COPY CON through QMP. QEMU
     sends key events to the keyboard added last, here the USB keyboard,
     not the PS/2 keyboard of the machine. Ctrl+Alt+Del is sent the same
     way.
  T  as H with a USB tablet in place of the mouse.
  L  as S, the sticks plugged in by device_add after the driver loaded
     (so that the BIOS does not offer them as its own disks).
  C  a USB CD (usb-storage with an ISO image of known files) on root port 1
     and a USB sound device (usb-audio, written by QEMU to a WAV file) on
     root port 2: WINUCD.SYS after WINUSB.SYS in CONFIG.SYS, MSCDEX (SHSUCDX
     on FreeDOS) on WINUCD01, the CD listed and a file copied off; then
     AUDTEST /USB (the device list) and AUDTEST /USB TONE 440.

MEM: x = HIMEM (HIMEMX on FreeDOS) and DEVICE=; e = with EMM386 NOEMS
(JEMMEX NOEMS on FreeDOS), DOS=HIGH,UMB and DEVICEHIGH=; n = no WINUSB
(the control); en = as e with no WINUSB (the control of e).
WIN: after the DOS checks, start Windows (r: WIN /R, s: WIN /S, 3: WIN /3,
plain: WIN), with C:\\RT\\WINCHK.BAT (WININFO and the first stick from a DOS
session), File Manager (maximized), C:\\RT\\WINEXIT.EXE (ends Windows after 90
seconds) and, in H and T runs, Notepad in WIN.INI's run=; screendumps, the
mouse moved and keys typed into Notepad in H and T runs. --winexit keys or
keys1 leaves Windows 2 or 1 from the MS-DOS Executive by keys instead;
--winrun replaces the run= list; --no-winchk leaves WINCHK.BAT out.

The guest writes its results to C:\\RT\\OUT; after QEMU stops they are read
back into WORK, with the text of every screen line seen (screen.txt), the
markers met (result.json), screendumps and the stick images.
"""
import argparse
import json
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402
import fatimg  # noqa: E402

LETTERS = "D E F G H I J K L M N"

SYSTEMS = {
    "msdos622": dict(cdex="C:\\DOS\\MSCDEX.EXE /D:WINUCD01", dos="C:\\DOS", himem="C:\\DOS\\HIMEM.SYS",
                     emm="C:\\DOS\\EMM386.EXE NOEMS", shell="SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P",
                     config="CONFIG.SYS", autoexec="AUTOEXEC.BAT", combined_emm=False),
    "fd14": dict(cdex="C:\\FREEDOS\\BIN\\SHSUCDX.COM /D:WINUCD01", dos="C:\\FREEDOS\\BIN", himem="C:\\FREEDOS\\BIN\\HIMEMX.EXE",
                 emm="C:\\FREEDOS\\BIN\\JEMMEX.EXE NOEMS",
                 shell="SHELL=C:\\FREEDOS\\BIN\\COMMAND.COM C:\\FREEDOS\\BIN /E:1024 /P=C:\\FDAUTO.BAT",
                 config="FDCONFIG.SYS", autoexec="FDAUTO.BAT", combined_emm=True),
}


def config_sys(sysname, mem, wpath, opts, keep=(), after=()):
    s = SYSTEMS[sysname]
    lines = []
    if mem in ("e", "en"):
        if s["combined_emm"]:
            lines += ["DEVICE=" + s["emm"]]
        else:
            lines += ["DEVICE=" + s["himem"], "DEVICE=" + s["emm"]]
        lines += ["DOS=HIGH,UMB"]
    else:
        lines += ["DEVICE=" + s["himem"], "DOS=HIGH"]
    lines += ["FILES=40", "BUFFERS=20", "LASTDRIVE=Z", s["shell"]]
    lines += list(keep)
    if mem not in ("n", "en"):
        dev = "DEVICEHIGH=" if mem == "e" else "DEVICE="
        lines += [dev + wpath + "\\WINUSB.SYS" + (" " + opts if opts else "")]
        lines += list(after)
    return "\r\n".join(lines) + "\r\n"


def autoexec(sysname, extra_path=""):
    s = SYSTEMS[sysname]
    p = s["dos"] + ";C:\\RT" + (";" + extra_path if extra_path else "")
    lines = ["@ECHO OFF", "PROMPT $P$G", "PATH " + p, "SET TEMP=C:\\RT",
             "CALL C:\\RT\\RUN.BAT"]
    return "\r\n".join(lines) + "\r\n"


STICK_BAT = r"""@ECHO OFF
REM STICK NAME TAG: finds the letter holding NAME.TXT and reads and writes it
SET L=
FOR %%L IN ({letters}) DO IF EXIST %%L:\%1.TXT SET L=%%L
ECHO %1 LETTER=%L%> C:\RT\OUT\L%2.TXT
IF "%L%"=="" GOTO END
DIR %L%: > C:\RT\OUT\DIR%2.TXT
COPY %L%:\%1.BIN C:\RT\OUT\K%2.BIN > C:\RT\OUT\CP%2.TXT
FC /B %L%:\%1.BIN C:\RT\OUT\K%2.BIN > C:\RT\OUT\FC%2.TXT
COPY C:\RT\BIG.BIN %L%:\WRITE.BIN > C:\RT\OUT\WR%2.TXT
FC /B C:\RT\BIG.BIN %L%:\WRITE.BIN > C:\RT\OUT\FW%2.TXT
ECHO WRITTEN BY THE GUEST TO %1> %L%:\WRITE.TXT
TYPE %L%:\WRITE.TXT > C:\RT\OUT\RB%2.TXT
:END
""".replace("{letters}", LETTERS)

HPW_BAT = r"""IF NOT "%P%"=="" GOTO END
FOR %%L IN ({letters}) DO IF EXIST %%L:\HOTPLUG.TXT SET P=%%L
IF "%P%"=="" C:\RT\DELAY 1
:END
""".replace("{letters}", LETTERS)

WAITF_BAT = r"""IF NOT "%P%"=="" GOTO END
FOR %%L IN ({letters}) DO IF EXIST %%L:\%1 SET P=%%L
IF "%P%"=="" C:\RT\DELAY 1
:END
""".replace("{letters}", LETTERS)

FINDL_BAT = r"""SET L=
FOR %%L IN ({letters}) DO IF EXIST %%L:\%1 SET L=%%L
""".replace("{letters}", LETTERS)

WINCHK_BAT = r"""@ECHO OFF
C:\RT\WININFO > C:\RT\OUT\WINWI.TXT
CALL C:\RT\FINDL KNOWN16.TXT
IF NOT "%L%"=="" DIR %L%: > C:\RT\OUT\WINDIR.TXT
MEM > C:\RT\OUT\WINMEM.TXT
"""


def run_bat(kind, win, wpath, cdex=""):
    w = wpath + "\\WININFO"
    L = ["@ECHO OFF",
         "IF EXIST C:\\RT\\OUT\\BOOT1.TXT GOTO SECOND",
         "ECHO BOOT1> C:\\RT\\OUT\\BOOT1.TXT",
         "ECHO @@STEP MEM",
         "MEM /C > C:\\RT\\OUT\\MEMC.TXT",
         "MEM > C:\\RT\\OUT\\MEM.TXT",
         "ECHO @@STEP WININFO",
         "%s > C:\\RT\\OUT\\WININFO.TXT" % w,
         "%s /T > C:\\RT\\OUT\\TREE.TXT" % w,
         "%s /P > C:\\RT\\OUT\\PART.TXT" % w]
    if kind == "L":
        # The sticks are plugged in now, after the driver has loaded.
        L += ["ECHO @@PLUG",
              "SET P=",
              "FOR %%I IN (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30) DO CALL C:\\RT\\WAITF KNOWN16.TXT",
              "C:\\RT\\DELAY 3",
              "%s > C:\\RT\\OUT\\WIPL.TXT" % w]
    if kind in ("S", "L"):
        L += ["ECHO @@STEP DIRALL",
              "FOR %%L IN (D E F G H I J) DO CALL C:\\RT\\DIR1 %%L",
              "ECHO @@STEP STICKS",
              "CALL C:\\RT\\STICK KNOWN16 16",
              "CALL C:\\RT\\STICK KNOWNHUB HB",
              "CALL C:\\RT\\STICK KNOWN32 32",
              "ECHO @@HOTPLUG",
              "SET P=",
              "FOR %%I IN (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30) DO CALL C:\\RT\\HPW",
              "ECHO HP LETTER=%P%> C:\\RT\\OUT\\HP.TXT",
              "IF NOT \"%P%\"==\"\" DIR %P%: >> C:\\RT\\OUT\\HP.TXT",
              "IF NOT \"%P%\"==\"\" TYPE %P%:\\HOTPLUG.TXT >> C:\\RT\\OUT\\HP.TXT",
              "%s > C:\\RT\\OUT\\WIPLUG.TXT" % w,
              "ECHO @@UNPLUG",
              "C:\\RT\\DELAY 8",
              "%s > C:\\RT\\OUT\\WIUNPLUG.TXT" % w,
              "ECHO @@STEP GONE",
              "IF NOT \"%P%\"==\"\" DIR %P%: > C:\\RT\\OUT\\HPGONE.TXT",
              "ECHO @@STEP GONEDONE"]
    elif kind == "C":
        L += ["ECHO @@STEP CD",
              "%s > C:\\RT\\OUT\\CDEX.TXT" % cdex,
              "C:\\RT\\DELAY 3",
              "CALL C:\\RT\\FINDL CDKNOWN.TXT",
              "ECHO CD LETTER=%L%> C:\\RT\\OUT\\LCD.TXT",
              "IF NOT \"%L%\"==\"\" DIR %L%: > C:\\RT\\OUT\\DIRCD.TXT",
              "IF NOT \"%L%\"==\"\" COPY %L%:\\CDKNOWN.BIN C:\\RT\\OUT\\KCD.BIN > C:\\RT\\OUT\\CPCD.TXT",
              "ECHO @@STEP AUDIO",
              "C:\\RT\\AUDTEST /USB > C:\\RT\\OUT\\AUD.TXT",
              "ECHO @@TONE",
              "C:\\RT\\AUDTEST /USB TONE 440 > C:\\RT\\OUT\\TONE.TXT",
              "ECHO @@STEP TONEDONE"]
    else:
        L += ["ECHO @@MOUSE",
              "C:\\RT\\MOUSETST 12 > C:\\RT\\OUT\\MOUSE.TXT",
              "ECHO @@KBD",
              "COPY CON C:\\RT\\OUT\\KBD.TXT",
              "ECHO @@STEP KBDDONE"]
    if win:
        L += ["%s /LU > C:\\RT\\OUT\\LOG1.TXT" % w,
              "ECHO @@WIN",
              "C:\\RT\\DELAY 2",
              "CD \\WINDOWS",
              "WIN%s" % {"r": " /R", "s": " /S", "3": " /3", "plain": ""}[win],
              "CD \\",
              "ECHO @@WINEXIT",
              "%s > C:\\RT\\OUT\\AFTERWIN.TXT" % w,
              "CALL C:\\RT\\FINDL KNOWN16.TXT",
              "IF NOT \"%L%\"==\"\" DIR %L%: > C:\\RT\\OUT\\AWDIR.TXT",
              "ECHO @@STEP AFTERWIN2",
              "C:\\RT\\DELAY 10",
              "%s > C:\\RT\\OUT\\AFTERWI2.TXT" % w,
              "CALL C:\\RT\\FINDL KNOWN16.TXT",
              "IF NOT \"%L%\"==\"\" DIR %L%: > C:\\RT\\OUT\\AWDIR2.TXT"]
    L += ["%s /LU > C:\\RT\\OUT\\LOG.TXT" % w,
          "ECHO @@DONE1",
          "GOTO END",
          ":SECOND",
          "ECHO BOOT2> C:\\RT\\OUT\\BOOT2.TXT",
          "%s > C:\\RT\\OUT\\WI2.TXT" % w,
          "CALL C:\\RT\\FINDL KNOWN16.TXT",
          "IF NOT \"%L%\"==\"\" DIR %L%: > C:\\RT\\OUT\\DIR2.TXT",
          "ECHO @@DONE2",
          ":END"]
    return "\r\n".join(L) + "\r\n"


def devices_for(kind, controller, work, hs_only):
    d = []
    if kind in ("S", "L"):
        fatimg.mkstick(os.path.join(work, "s16.img"), 40, 16, "STICK16", ["KNOWN16"])
        fatimg.mkstick(os.path.join(work, "shub.img"), 40, 16, "STICKHUB", ["KNOWNHUB"])
        fatimg.mkstick(os.path.join(work, "s32.img"), 300, 32, "STICK32", ["KNOWN32"])
        fatimg.mkstick(os.path.join(work, "shp.img"), 20, 16, "HOTPLUG", [],
                       extra={"HOTPLUG.TXT": b"HOT PLUGGED STICK\r\n"})
        d.append(dict(kind="stick", id="s16", port="1", file=os.path.join(work, "s16.img")))
        if hs_only:
            d.append(dict(kind="stick", id="shub", port="2", file=os.path.join(work, "shub.img")))
            d.append(dict(kind="stick", id="s32", port="3", file=os.path.join(work, "s32.img")))
        else:
            d.append(dict(kind="hub", id="hub", port="2"))
            d.append(dict(kind="stick", id="shub", port="2.1", file=os.path.join(work, "shub.img")))
            d.append(dict(kind="stick", id="s32", port="2.3", file=os.path.join(work, "s32.img")))
        if kind == "L":
            # Plugged in by device_add on the guest's @@PLUG.
            for x in d:
                x["late"] = True
    elif kind == "C":
        mkiso(os.path.join(work, "cd.iso"))
        d.append(dict(kind="cd", id="cd", port="1", file=os.path.join(work, "cd.iso")))
        d.append(dict(kind="audio", id="snd", port="2", file=os.path.join(work, "audio.wav")))
    else:
        d.append(dict(kind="kbd", id="kbd", port="1"))
        d.append(dict(kind="mouse" if kind == "H" else "tablet", id="ptr", port="2"))
    return d


def mkiso(path):
    """An ISO 9660 image holding CDKNOWN.TXT and CDKNOWN.BIN (fatimg.known_files)."""
    import io
    import pycdlib
    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=1, vol_ident="RDCCD")
    for fn, data in fatimg.known_files("CDKNOWN").items():
        iso.add_fp(io.BytesIO(data), len(data), "/" + fn + ";1")
    iso.write(path)
    iso.close()


def wav_peak(path):
    """The largest absolute 16-bit sample of a WAV file QEMU wrote, and the
    number of samples; None if it is missing."""
    import struct
    if not os.path.exists(path):
        return None
    b = open(path, "rb").read()
    i = b.find(b"data")
    if i < 0:
        return None
    d = b[i + 8:]
    n = len(d) // 2
    if n == 0:
        return [0, 0]
    v = struct.unpack("<%dh" % n, d[:n * 2])
    return [max(abs(x) for x in v), n]


def hotplug_port(controller, hs_only):
    # A free port: root port 4 on xHCI and on a bare EHCI (6 ports), the
    # hub's port 2 elsewhere (UHCI has two root ports, OHCI three).
    if hs_only:
        return "4"
    if controller in ("xhci", "nec"):
        return "3"
    return "2.2"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=sorted(SYSTEMS))
    ap.add_argument("--controller", required=True, choices=sorted(dosvm.CONTROLLERS))
    ap.add_argument("--kind", required=True, choices=["S", "L", "H", "T", "C"])
    ap.add_argument("--mem", default="x", choices=["x", "e", "n", "en"])
    ap.add_argument("--win", default="none", choices=["none", "r", "s", "3", "plain"])
    ap.add_argument("--winusb", required=True, help="the built WINUSB files (out\\winusb)")
    ap.add_argument("--bin", required=True, help="MOUSETST.COM and DELAY.COM")
    ap.add_argument("--work", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--opts", default="")
    ap.add_argument("--winusb-path", default="C:\\RT",
                    help="where the guest's CONFIG.SYS loads WINUSB.SYS from")
    ap.add_argument("--keep-config", default="",
                    help="extra CONFIG.SYS lines, separated by |")
    ap.add_argument("--ram", type=int, default=32)
    ap.add_argument("--timeout", type=float, default=600)
    ap.add_argument("--no-reboot", action="store_true")
    ap.add_argument("--winexit", default="prog", choices=["prog", "keys", "keys1"],
                    help="prog: WINEXIT.EXE ends Windows after 90 s; keys: File, Exit by keys "
                         "(Windows 2); keys1: Special, End Session by keys (Windows 1)")
    ap.add_argument("--winrun", default=None,
                    help="what WIN.INI's run= gets added (Windows 1 and 2 have no File Manager)")
    ap.add_argument("--qemu-log", action="store_true",
                    help="QEMU logs CPU resets and guest errors to qemu-d.log in WORK")
    ap.add_argument("--no-winchk", action="store_true",
                    help="leave WINCHK.BAT out of run= (Windows 3.0 in 386 enhanced mode keeps "
                         "its finished DOS session open, and then refuses to end)")
    a = ap.parse_args()

    work = os.path.abspath(a.work)
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    disk = os.path.join(work, "disk.img")
    shutil.copyfile(a.base, disk)

    hs_only = a.controller in dosvm.HIGH_SPEED_ONLY
    res = dict(system=a.system, controller=a.controller, kind=a.kind, mem=a.mem,
               win=a.win, opts=a.opts, markers=[], notes=[])
    if hs_only and a.kind not in ("S", "L"):
        res["notes"].append("no full-speed device on a bare EHCI: not run")
        json.dump(res, open(os.path.join(work, "result.json"), "w"), indent=1)
        return

    # The guest's files.
    files = {}
    for fn in ("WINUSB.SYS", "WINUCORE.BIN", "WINUSB.386", "WININFO.EXE", "WINUCD.SYS",
               "DSKBENCH.EXE", "AUDTEST.EXE"):
        files["RT/" + fn] = open(os.path.join(a.winusb, fn), "rb").read()
    for fn in ("MOUSETST.COM", "DELAY.COM", "WINEXIT.EXE"):
        files["RT/" + fn] = open(os.path.join(a.bin, fn), "rb").read()
    files["RT/BIG.BIN"] = fatimg.known_files("BIGWRITE")["BIGWRITE.BIN"]
    files["RT/STICK.BAT"] = STICK_BAT.replace("\n", "\r\n").encode()
    files["RT/HPW.BAT"] = HPW_BAT.replace("\n", "\r\n").encode()
    files["RT/WAITF.BAT"] = WAITF_BAT.replace("\n", "\r\n").encode()
    files["RT/FINDL.BAT"] = FINDL_BAT.replace("\n", "\r\n").encode()
    # DIR1 X: the listing of drive X (errors stay on the screen).
    files["RT/DIR1.BAT"] = b"ECHO @@DIR %1:\r\nDIR %1: > C:\\RT\\OUT\\DA%1.TXT\r\n"
    files["RT/WINCHK.BAT"] = WINCHK_BAT.replace("\n", "\r\n").encode()
    files["RT/RUN.BAT"] = run_bat(a.kind, None if a.win == "none" else a.win,
                                  a.winusb_path, SYSTEMS[a.system]["cdex"]).encode()
    s = SYSTEMS[a.system]
    keep = [x for x in a.keep_config.split("|") if x]
    after = ["DEVICE=C:\\RT\\WINUCD.SYS"] if a.kind == "C" else []
    files[s["config"]] = config_sys(a.system, a.mem, a.winusb_path, a.opts, keep, after).encode()
    files[s["autoexec"]] = autoexec(a.system, "C:\\WINDOWS" if a.win != "none" else "").encode()
    files["RT/OUT/README.TXT"] = b"results\r\n"
    if a.winrun is None:
        a.winrun = "C:\\RT\\WINCHK.BAT WINFILE.EXE C:\\RT\\WINEXIT.EXE"
        if a.kind in ("H", "T"):
            a.winrun += " NOTEPAD.EXE"
        if a.no_winchk:
            a.winrun = a.winrun.replace("C:\\RT\\WINCHK.BAT ", "")
    if a.win != "none":
        # File Manager and the check batch at Windows' start, added to WIN.INI's
        # run= (after what is there, such as INSTUSB's WINGRP.EXE).
        ini = fatimg.get(disk, "/WINDOWS/WIN.INI").decode("latin-1")
        out, done = [], False
        for line in ini.split("\r\n"):
            if line.lower().startswith("run="):
                line = (line.rstrip() + " " + a.winrun).replace("= ", "=")
                done = True
            out.append(line)
        if not done:
            i = [x.lower() for x in out].index("[windows]")
            out.insert(i + 1, "run=" + a.winrun)
        # File Manager opens maximized, so that its drive bar shows.
        try:
            wf = fatimg.get(disk, "/WINDOWS/WINFILE.INI").decode("latin-1")
        except Exception:  # noqa: BLE001
            wf = "[Settings]\r\n"
        wf = "\r\n".join(x for x in wf.split("\r\n") if not x.lower().startswith("window="))
        if "[settings]" not in wf.lower():
            wf = "[Settings]\r\n" + wf
        i = wf.lower().index("[settings]") + len("[settings]")
        wf = wf[:i] + "\r\nWindow=0,0,640,480, , ,1" + wf[i:]
        files["WINDOWS/WINFILE.INI"] = wf.encode("latin-1")
        files["WINDOWS/WIN.INI"] = "\r\n".join(out).encode("latin-1")
    for p, b in files.items():
        fatimg.put(disk, "/" + p, b)

    devs = devices_for(a.kind, a.controller, work, hs_only)
    serial = os.path.join(work, "serial.txt")
    cmd = dosvm.qemu_command(disk, a.port, mem=a.ram, controller=a.controller,
                             devices=[x for x in devs if not x.get("late")], serial=serial,
                             extra=(["-d", "cpu_reset,guest_errors", "-D", os.path.join(work, "qemu-d.log")]
                                    if a.qemu_log else []))
    res["qemu"] = " ".join(cmd)
    p = dosvm.start(cmd, os.path.join(work, "qemu"))
    res["pid"] = p.pid
    shots = 0
    try:
        q = dosvm.Qmp(a.port)
        scr = dosvm.Screen(q, os.path.join(work, "vga.bin"))
        end = time.time() + a.timeout
        state = "boot1"
        seen = set()
        mark_time = {}
        t0 = time.time()

        def shot(name):
            nonlocal shots
            shots += 1
            try:
                q.shot(os.path.join(work, "%02d-%s.png" % (shots, name)))
            except RuntimeError:
                pass

        def mark(m):
            if m not in seen:
                seen.add(m)
                res["markers"].append([m, round(time.time() - t0, 1)])
                mark_time[m] = time.time()
                return True
            return False

        graphics_since = None
        while time.time() < end:
            if q.status() == "shutdown":
                res["notes"].append("guest stopped")
                break
            try:
                rows = scr.poll()
            except RuntimeError:
                rows = []
            text = "\n".join(rows)
            if "CORE EXCEPTION" in text:
                if mark("EXCEPTION"):
                    shot("exception")
            last_row = ([r for r in rows if r.strip()] or [""])[-1]
            if "Abort, Retry" in last_row or "Abort, Ignore" in last_row or "(F)ail?" in last_row:
                if mark("ABORT-RETRY-" + state):
                    shot("abort")
                q.key("f", 0.5)
                time.sleep(1)
            if "@@PLUG" in text and mark("@@PLUG"):
                time.sleep(1)
                for x in devs:
                    if x["kind"] == "hub":
                        q.cmd("device_add", driver="usb-hub", id=x["id"], bus="usb.0", port=x["port"])
                    elif x["kind"] == "stick":
                        q.hmp("drive_add 0 if=none,id=%s_d,format=raw,file=%s"
                              % (x["id"], x["file"].replace("\\", "/")))
                        q.cmd("device_add", driver="usb-storage", id=x["id"], drive=x["id"] + "_d",
                              bus="usb.0", port=x["port"])
                    time.sleep(1)
                res["notes"].append("sticks plugged in by device_add after the driver loaded")
            if "@@HOTPLUG" in text and mark("@@HOTPLUG"):
                shot("before-hotplug")
                time.sleep(2)
                hp = os.path.join(work, "shp.img").replace("\\", "/")
                q.hmp("drive_add 0 if=none,id=hp_d,format=raw,file=%s" % hp)
                q.cmd("device_add", driver="usb-storage", id="hp", drive="hp_d", bus="usb.0",
                      port=hotplug_port(a.controller, hs_only))
                res["notes"].append("device_add usb-storage on port %s" % hotplug_port(a.controller, hs_only))
            if "@@UNPLUG" in text and mark("@@UNPLUG"):
                shot("plugged")
                try:
                    q.cmd("device_del", id="hp")
                    res["notes"].append("device_del hp")
                except RuntimeError as e:
                    res["notes"].append("device_del failed: %s" % e)
                time.sleep(3)
                shot("unplugged")
            if "@@STEP GONEDONE" in text and mark("@@STEP GONEDONE"):
                shot("gone")
            if "@@MOUSE" in text and mark("@@MOUSE"):
                time.sleep(2)
                if a.kind == "H":
                    for _ in range(10):
                        q.mouse_move(20, 10)
                        time.sleep(0.2)
                else:
                    for i in range(10):
                        q.mouse_abs(0x1000 + i * 0x800, 0x2000 + i * 0x400)
                        time.sleep(0.2)
                q.mouse_button("left", True)
                time.sleep(0.6)
                q.mouse_button("left", False)
                time.sleep(0.4)
                q.mouse_button("right", True)
                time.sleep(0.6)
                q.mouse_button("right", False)
            if "@@KBD" in text and mark("@@KBD"):
                time.sleep(2)
                q.type("USB KEYS 123 abc\n", 0.15)
                q.key("ctrl-z", 0.3)
                q.key("ret", 0.3)
            if any(r.strip() == "@@WIN" for r in rows + scr.seen[-5:]) and mark("@@WIN"):
                graphics_since = time.time()
            if graphics_since and "@@WINEXIT" not in text:
                # Windows runs in graphics mode: text memory says nothing.
                el = time.time() - graphics_since
                if el > 30 and mark("win-30s"):
                    shot("windows-30s")
                    if a.kind in ("H", "T"):
                        for i in range(8):
                            if a.kind == "H":
                                q.mouse_move(15, 8)
                            else:
                                q.mouse_abs(0x2000 + i * 0x600, 0x2000 + i * 0x500)
                            time.sleep(0.2)
                        time.sleep(1)
                        shot("windows-mouse-moved")
                if a.kind in ("H", "T") and a.winexit == "prog" and el > 40 and mark("win-typed"):
                    # Notepad, started last by run=, has the focus.
                    q.type("USB KEYS IN WINDOWS", 0.15)
                    time.sleep(2)
                    shot("windows-typed")
                    q.key("alt-f4", 3)
                    q.key("n", 3)
                    shot("windows-notepad-closed")
                if a.winexit in ("keys", "keys1") and el > 75 and mark("win-exit-keys"):
                    # Windows 2: File, Exit of the MS-DOS Executive; Windows
                    # 1: Special, End Session; then Enter on the box that asks.
                    q.key("alt-f" if a.winexit == "keys" else "alt-s", 2)
                    q.key("x" if a.winexit == "keys" else "e", 3)
                    shot("windows-after-exit-1")
                    q.key("ret", 3)
                    shot("windows-after-ret")
                if el > 240 and mark("win-exit-timeout"):
                    shot("windows-stuck")
                    break
            if "@@WINEXIT" in text and mark("@@WINEXIT"):
                graphics_since = None
            if "@@DONE1" in text and mark("@@DONE1"):
                shot("done1")
                if a.no_reboot:
                    break
                time.sleep(2)
                q.key("ctrl-alt-delete", 1)
                state = "boot2"
            if "@@DONE2" in text and mark("@@DONE2"):
                shot("done2")
                time.sleep(2)
                break
            if "@@STEP KBDDONE" in text:
                mark("@@STEP KBDDONE")
            if "@@KBD" in seen and "@@STEP KBDDONE" not in seen and \
                    time.time() - mark_time["@@KBD"] > 40 and mark("kbd-timeout"):
                shot("kbd-timeout")
                break
            if "@@DONE1" in seen and "@@DONE2" not in seen and \
                    time.time() - mark_time["@@DONE1"] > 90 and mark("reboot-timeout"):
                shot("reboot-timeout")
                break
            time.sleep(0.25)
        else:
            res["notes"].append("timeout")
        shot("last")
        with open(os.path.join(work, "screen.txt"), "w") as f:
            f.write("\n".join(scr.seen) + "\n")
        try:
            q.cmd("quit")
        except (RuntimeError, OSError):
            pass
        q.close()
    finally:
        time.sleep(1)
        dosvm.kill(p)

    # Results back from the guest's disk and the sticks.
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
                    checks["write_bin_" + tag] = fatimg.get(pth, "/WRITE.BIN") == files["RT/BIG.BIN"]
                if "WRITE.TXT" in names:
                    checks["write_txt_" + tag] = fatimg.get(pth, "/WRITE.TXT").decode("latin-1").strip()
            except Exception as e:  # noqa: BLE001
                checks["stick_" + tag] = "unreadable: %s" % e
    kcd = os.path.join(out, "KCD.BIN")
    if os.path.exists(kcd):
        checks["copy_off_cd"] = open(kcd, "rb").read() == fatimg.known_files("CDKNOWN")["CDKNOWN.BIN"]
    if a.kind == "C":
        checks["audio_wav_peak_samples"] = wav_peak(os.path.join(work, "audio.wav"))
    res["checks"] = checks
    json.dump(res, open(os.path.join(work, "result.json"), "w"), indent=1)
    print(json.dumps(res["markers"]))


if __name__ == "__main__":
    main()
