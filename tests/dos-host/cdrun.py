#!/usr/bin/env python3
"""cdrun.py - readings of RDCUCD.SYS, the CD device for MSCDEX, over RDCUDOS.SYS's
CD link and MSCDEX half in QEMU (design record 0011, section 11; roadmap task 3.6).

Test code, not a driver of this project. It uses readrun.py's Guest and hostrun.py's
helpers beside it: the run's disk a qcow2 overlay of the base image (only read), the
commands typed on the PS/2 keyboard, the screen read from text memory, the driver's
log from port E9h. The CD is an ISO 9660 image written here (pycdlib), on the
controller of --hc, either as QEMU's usb-storage with media=cdrom (--cd storage) or
as a scsi-cd behind usb-bot (--cd bot). MSCDEX.EXE (MS-DOS) or SHSUCDX.COM (FreeDOS)
loads from AUTOEXEC.BAT with /D:RDCUCD01.

    python cdrun.py --scenario NAME --base DISK.IMG --system msdos622|fd14
        --driver OUTDIR --run RUNDIR [--port N] [--hc uhci|ohci|ehci|xhci] [--cd storage|bot]
        [--mem raw|vcpi|high] [--switches TEXT] [--nasm NASM] [--qemu EXE]

--scenario:
basic    the CD present at boot: RDCUCD.SYS's lines at loading, the letter MSCDEX
         gives, DIR, a file typed, one of 8 MB copied off, compared by FC /B in the
         guest and on the host after the run, the time of the copy; CDT.COM's IOCTL
         input 6, 8, 9, 10, 11, 12 and 15 and PLAY, STOP and RESUME AUDIO, as QEMU
         answers them
change   the medium changed through QMP (eject, blockdev-change-medium), DIR of the
         new disc's files
hotplug  no CD at boot: DIR of the CD's letter (DOS's critical error, Fail); the
         drive plugged in, DIR; unplugged during a copy (critical error, Fail) and
         plugged in again into the same unit; then DIR typed with no drive and the
         drive plugged in at the critical error's prompt, Retry answered
both     a USB stick and a CD together (--switches "/R:2"): the stick's letter and
         the CD's, a file copied from the CD to the stick and compared
lock     the tray locked by IOCTL output 1, the eject refused, QMP's eject refused by
         QEMU while the guest holds the tray locked, unlocked, the eject done, the
         device status, the tray closed through QMP, DIR again
"""
import argparse
import io
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import readrun as R          # noqa: E402

H = R.H
P = None                     # the PS/2 keyboard
CDEX = {"msdos622": "C:\\DOS\\MSCDEX.EXE /D:RDCUCD01", "fd14": "C:\\FREEDOS\\BIN\\SHSUCDX.COM /D:RDCUCD01"}
LINK = r"cd: slot \d+ is unit \d+"
GONE = r"cd: unit \d+ \(slot \d+\): the drive is gone"


def mkiso(path, files, label):
    import pycdlib
    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=1, vol_ident=label)
    for name in sorted(files):
        iso.add_fp(io.BytesIO(files[name]), len(files[name]), "/%s;1" % name)
    iso.write(path)
    iso.close()


BIG = H.gen_data(8 * 1024 * 1024, 31)
ISO1 = {"README.TXT": b"RDCU CD: the first disc\r\n", "BIG.BIN": BIG}
ISO2 = {"NEWDISC.TXT": b"RDCU CD: the second disc\r\n", "SMALL.BIN": H.gen_data(65536, 32)}


class CdGuest(R.Guest):
    def cd_prepare(self, extra=None):
        a = self.a
        cfg = H.config_sys(a.system, a.mem, True)
        if a.switches:
            cfg = cfg.replace("RDCUDOS.SYS", "RDCUDOS.SYS " + a.switches)
        cfg += ("DEVICEHIGH=" if a.mem == "high" else "DEVICE=") + "C:\\RDCU\\RDCUCD.SYS" + \
            ((" " + a.cdsw) if a.cdsw else "") + "\r\n"
        auto = H.autoexec(a.system).split("\r\n")
        i = next(k for k, ln in enumerate(auto) if ln.startswith("ECHO " + H.MARK))
        auto.insert(i, ("LH " if a.mem == "high" else "") + CDEX[a.system])
        files = {"/" + H.SYSTEMS[a.system]["config"]: cfg.encode("ascii"),
                 "/" + H.SYSTEMS[a.system]["autoexec"]: "\r\n".join(auto).encode("ascii"),
                 "/RDCU/RDCUCD.SYS": open(os.path.join(a.driver, "RDCUCD.SYS"), "rb").read(),
                 "/RDCU/CDT.COM": self.nasm("cdtest.asm", "CDT.COM")}
        files.update(extra or {})
        self.prepare(extra=files)
        self.r["config"] = cfg.split("\r\n")
        self.r["autoexec"] = auto

    def cd_boot(self, timeout=300):
        """the boot, the screen polled for RDCUCD.SYS's lines and the CD extension's"""
        seen, t0, ok = [], time.time(), False
        while time.time() - t0 < timeout:
            txt = self.text()
            for r in txt:
                if re.search(r"RDCUCD|Drive [A-Z]:|MSCDEX|SHSUCDX", r) and r.strip() not in seen:
                    seen.append(r.strip())
            if any(H.MARK in r for r in txt):
                ok = True
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.4)
        self.shot("boot")
        self.ck["prompt after boot"] = ok
        self.ob["the lines at loading"] = seen
        # MSCDEX: "Drive D: = Driver RDCUCD01 unit 0"; SHSUCDX: "D:   RDCUCD01   0"
        m = [re.search(r"Drive ([A-Z]):|^([A-Z]):\s+RDCUCD01", r) for r in seen]
        letters = [x.group(1) or x.group(2) for x in m if x]
        fd = re.search(r"first drive ([A-Z]):, units asked (\d+)", self.log())
        self.ob["RDCUDOS.SYS: its first drive, units asked"] = list(fd.groups()) if fd else None
        self.r["cd_letter"] = letters[0] if letters else None
        self.ck["the CD extension gave the device a letter"] = bool(letters)
        time.sleep(2)
        return ok

    def cdt(self, args, label, want=None):
        """CDT.COM's one request; its status word and control block"""
        self.cmd(P, "C:\\RDCU\\CDT %s %s" % (self.r["cd_letter"], args), ["CDT "], label)
        out = {}
        for r in self.r["screens"][label]:
            m = re.search(r"CDT (\w) ST=([0-9A-F]{4})(?: CB=((?:[0-9A-F]{2} ?){11}))?", r)
            if m:
                out = {"st": int(m.group(2), 16), "cb": [int(x, 16) for x in (m.group(3) or "").split()]}
        self.r.setdefault("cdt", {})[label] = out
        if want is not None:
            self.ck[label + ": status %04X" % want] = out.get("st") == want
        return out


def cd_devices(a, port, drive_id, dev_id):
    if a.cd == "storage":
        return ["usb-storage,id=%s,drive=%s,bus=hc0.0,port=%s" % (dev_id, drive_id, port)]
    return ["usb-bot,id=%s,bus=hc0.0,port=%s" % (dev_id, port),
            "scsi-cd,id=%sx,drive=%s,bus=%s.0,scsi-id=0,lun=0" % (dev_id, drive_id, dev_id)]


def cd_drive(drive_id, iso):
    return "if=none,id=%s,media=cdrom,readonly=on,file=%s" % (drive_id, iso)


def ports_of(a):
    if a.hc == "xhci":
        return ["qemu-xhci,id=hc0,p2=6,p3=4"], ["5", "6"]
    return R.layout(a.hc, 2)


def plug_cd(g, port, drive_id, dev_id, iso, wait=40):
    n0 = len(re.findall(LINK, g.log()))
    g.hmp("drive_add 0 " + cd_drive(drive_id, iso))
    devs = cd_devices(g.a, port, drive_id, dev_id)
    for d in devs:
        kv = d.split(",")
        args = {"driver": kv[0]}
        for x in kv[1:]:
            k, v = x.split("=", 1)
            args[k] = int(v) if k in ("scsi-id", "lun") else v
        g.q.cmd("device_add", **args)
    ok = g.wait_log(LINK, n0 + 1, wait)
    time.sleep(2.5)
    return ok


def unplug_cd(g, dev_id):
    n0 = len(re.findall(GONE, g.log()))
    g.q.cmd("device_del", id=dev_id)
    ok = g.wait_log(GONE, n0 + 1, 30)
    time.sleep(2)
    return ok


def dir_cd(g, want, label, timeout=60):
    return g.cmd(P, "DIR %s:" % g.r["cd_letter"], [want], label, timeout)


def copy_big(g, label):
    L = g.r["cd_letter"]
    g.cmd(P, "COPY %s:\\BIG.BIN C:\\RDCU\\BIG.BIN" % L, ["file(s) copied|=>>"], label, 900)
    t = g.r.get("times", {}).get(label)
    if t:
        g.ob["8 MB copied off the CD: seconds (from the command typed to the prompt), KB/s"] = [t, round(8192 / t)]
    g.cmd(P, "FC /B %s:\\BIG.BIN C:\\RDCU\\BIG.BIN" % L, ["no differences"], "FC /B of the copy and the CD", 900)


def sc_basic(g):
    a = g.a
    iso = os.path.join(g.dir, "cd1.iso")
    mkiso(iso, ISO1, "RDCUCD1")
    g.cd_prepare()
    ctl, ports = ports_of(a)
    g.start(ctl + cd_devices(a, ports[0], "cd_d", "cd0"), extra=["-drive", cd_drive("cd_d", iso)])
    if not g.cd_boot():
        return
    ck = g.ck
    ck["RDCUCD.SYS: one drive found, one unit"] = any("1 USB CD/DVD drive" in r for r in g.ob["the lines at loading"]) and \
        any("1 unit(s)" in r for r in g.ob["the lines at loading"])
    dir_cd(g, "README", "DIR of the CD")
    g.cmd(P, "TYPE %s:\\README.TXT" % g.r["cd_letter"], ["the first disc"], "a file typed from the CD")
    copy_big(g, "8 MB copied off the CD")
    for args, label in (("I 06", "IOCTL input 6, device status"), ("I 08", "IOCTL input 8, volume size"),
                        ("I 09", "IOCTL input 9, media changed"), ("I 0A", "IOCTL input 10, disc info"),
                        ("I 0B 01", "IOCTL input 11, track 1"), ("I 0B 02", "IOCTL input 11, track 2"),
                        ("I 0C", "IOCTL input 12, Q-channel"), ("I 0F", "IOCTL input 15, audio status"),
                        ("P 00000000 00000096", "PLAY AUDIO, 150 sectors from 0"), ("I 0F", "IOCTL input 15 after it"),
                        ("S", "STOP AUDIO"), ("R", "RESUME AUDIO"), ("I 01 00", "IOCTL input 1, the head")):
        g.cdt(args, label)
    c = g.r["cdt"]
    ck["IOCTL input 8: the volume's sectors"] = c.get("IOCTL input 8, volume size", {}).get("st") == 0x0100
    ck["IOCTL input 10: the disc info"] = c.get("IOCTL input 10, disc info", {}).get("st") == 0x0100
    g.ending()


def sc_change(g):
    a = g.a
    iso1, iso2 = os.path.join(g.dir, "cd1.iso"), os.path.join(g.dir, "cd2.iso")
    mkiso(iso1, ISO1, "RDCUCD1")
    mkiso(iso2, ISO2, "RDCUCD2")
    g.cd_prepare()
    ctl, ports = ports_of(a)
    g.start(ctl + cd_devices(a, ports[0], "cd_d", "cd0"), extra=["-drive", cd_drive("cd_d", iso1)])
    if not g.cd_boot():
        return
    dir_cd(g, "README", "DIR of the first disc")
    try:
        g.q.cmd("eject", device="cd_d", force=True)
        time.sleep(3)
        g.cdt("I 06", "IOCTL input 6 with the tray open")
        g.q.cmd("blockdev-change-medium", device="cd_d", filename=iso2, format="raw", **{"read-only-mode": "read-only"})
        g.ob["QMP: eject and blockdev-change-medium"] = "accepted"
    except RuntimeError as e:
        g.ob["QMP: eject and blockdev-change-medium"] = str(e)
    time.sleep(4)
    dir_cd(g, "NEWDISC", "DIR after the medium change: the second disc's files")
    g.cmd(P, "TYPE %s:\\NEWDISC.TXT" % g.r["cd_letter"], ["the second disc"], "a file of the second disc typed")
    g.ending()


def sc_hotplug(g):
    a = g.a
    fd = a.system == "fd14"      # FreeDOS with SHSUCDX behaves differently after an unplug
    iso = os.path.join(g.dir, "cd1.iso")
    mkiso(iso, ISO1, "RDCUCD1")
    g.cd_prepare()
    ctl, ports = ports_of(a)
    g.start(ctl)
    if not g.cd_boot():
        return
    ck, ob = g.ck, g.ob
    ck["RDCUCD.SYS: no drive found, one unit"] = any("0 USB CD/DVD drive" in r for r in ob["the lines at loading"]) and \
        any("1 unit(s)" in r for r in ob["the lines at loading"])
    ob["DIR with no drive"] = R.dir_kind(g, P, g.r["cd_letter"], "DIR with no drive")
    ck["DIR with no drive: DOS's critical error"] = ob["DIR with no drive"][0] == "critical"
    ck["the drive plugged in after loading: the link made it unit 0"] = plug_cd(g, ports[0], "cdh1", "cdh1", iso)
    ob["the link's line"] = re.findall(LINK + r".*", g.log())[-1:]
    dir_cd(g, "README", "DIR after the drive was plugged in")
    # unplugged during a copy: the critical error answered F
    L = g.r["cd_letter"]
    g.type(P, "CLS\n")
    time.sleep(1)
    g.type(P, "COPY %s:\\BIG.BIN C:\\RDCU\\HALF.BIN\n" % L)
    time.sleep(3)
    ck["unplugged during the copy: the drive ended"] = unplug_cd(g, "cdh1")
    crit, t0 = 0, time.time()
    while time.time() - t0 < 120:
        txt = g.text()
        rows = [r for r in txt if r.strip()]
        if rows and re.search(R.CRIT_OPEN, rows[-1], re.I):
            crit += 1
            g.shot("copy critical %d" % crit)
            g.type(P, "F")
            time.sleep(2)
            if crit > 6:
                break
            continue
        if g.prompt_back(txt) and len(rows) > 1 and time.time() - t0 > 4:
            break
        time.sleep(0.4)
    g.shot("after the copy")
    ob["the copy: critical errors answered F"] = crit
    if fd:
        # FreeDOS's COPY ends with its own message and no critical error
        ck["the copy: FreeDOS's 'Unable to read', no critical error"] = crit == 0 and             any(re.search(r"Unable to read", r, re.I) for r in g.text())
    else:
        ck["the copy: DOS's critical error"] = crit >= 1
    ck["plugged in again: the same unit"] = plug_cd(g, ports[0], "cdh2", "cdh2", iso) and \
        re.findall(r"cd: slot \d+ is unit (\d+)", g.log())[-1] == "0"
    dir_cd(g, "README", "DIR after the drive was plugged in again")
    # DIR with no drive. MS-DOS: plugged in at the critical error's prompt, Retry.
    # FreeDOS: SHSUCDX lists from its own cache, no prompt comes
    unplug_cd(g, "cdh2")
    g.type(P, "CLS\n")
    time.sleep(1)
    g.type(P, "DIR %s:\n" % L)
    t0, at, rows = time.time(), False, []
    while time.time() - t0 < 60:
        txt = g.text()
        rows = [r for r in txt if r.strip()]
        if rows and re.search(R.CRIT_OPEN, rows[-1], re.I):
            at = True
            break
        if fd and g.prompt_back(txt) and len(rows) > 1 and time.time() - t0 > 3:
            break
        time.sleep(0.4)
    g.shot("the critical error's prompt, no drive")
    if fd:
        ck["DIR with no drive: no prompt, the cached listing"] = (not at) and any("README" in r for r in rows)
        plugged = plug_cd(g, ports[0], "cdh3", "cdh3", iso)
        ck["plugged in again: the drive reads correctly"] = plugged
        dir_cd(g, "README", "DIR after the drive was plugged in the last time")
        g.cmd(P, "TYPE %s:\\README.TXT" % L, ["the first disc"], "a file typed after the last plug")
        g.ending()
        return
    ck["DIR with no drive: the prompt"] = at
    plugged = plug_cd(g, ports[0], "cdh3", "cdh3", iso)
    g.type(P, "R")
    t0, listed = time.time(), False
    while time.time() - t0 < 60:
        txt = g.text()
        rows = [r for r in txt if r.strip()]
        if rows and re.search(R.CRIT_OPEN, rows[-1], re.I):
            g.shot("Retry: the prompt again")
            break
        if g.prompt_back(txt) and any("README" in r for r in rows):
            listed = True
            break
        time.sleep(0.4)
    g.shot("after Retry")
    ck["plugged in at the prompt, Retry: the directory listed (question 183)"] = plugged and listed
    g.ending()


def sc_both(g):
    a = g.a
    iso = os.path.join(g.dir, "cd1.iso")
    stick = os.path.join(g.dir, "stick.img")
    mkiso(iso, ISO1, "RDCUCD1")
    H.make_vol(stick, 32, False, {"STICK.TXT": b"RDCU stick beside a CD\r\n"}, "RDCUSTICK")
    g.cd_prepare()
    ctl, ports = ports_of(a)
    # the stick plugged in after loading, so that the BIOS does not number it and the
    # driver gives it a letter of its own
    g.start(ctl + cd_devices(a, ports[0], "cd_d", "cd0"),
            extra=["-drive", cd_drive("cd_d", iso), "-drive", "if=none,id=sd0,format=raw,file=%s" % stick])
    if not g.cd_boot():
        return
    sl = R.plug_stick(g, "st0", "sd0", ports[1])
    g.ob["the stick's letter, the CD's"] = [sl, g.r["cd_letter"]]
    g.ck["a letter each, not the same"] = bool(sl) and g.r["cd_letter"] is not None and sl[0] != g.r["cd_letter"]
    if not sl:
        return
    S, L = sl[0], g.r["cd_letter"]
    g.cmd(P, "DIR %s:" % S, ["STICK    TXT|STICK.TXT"], "DIR of the stick")
    dir_cd(g, "README", "DIR of the CD beside the stick")
    g.cmd(P, "COPY %s:\\README.TXT %s:\\FROMCD.TXT" % (L, S), ["file(s) copied|=>>"], "a file copied from the CD to the stick")
    g.cmd(P, "FC /B %s:\\README.TXT %s:\\FROMCD.TXT" % (L, S), ["no differences"], "FC /B of it")
    g.ending()


def sc_lock(g):
    a = g.a
    iso = os.path.join(g.dir, "cd1.iso")
    mkiso(iso, ISO1, "RDCUCD1")
    g.cd_prepare()
    ctl, ports = ports_of(a)
    g.start(ctl + cd_devices(a, ports[0], "cd_d", "cd0"), extra=["-drive", cd_drive("cd_d", iso)])
    if not g.cd_boot():
        return
    dir_cd(g, "README", "DIR of the CD")
    g.cdt("O 01 01", "IOCTL output 1, lock", 0x0100)
    g.cdt("I 06", "IOCTL input 6, locked")
    g.ck["device status: locked (bit 1 clear)"] = (g.r["cdt"]["IOCTL input 6, locked"].get("cb") or [0, 2])[1] & 2 == 0
    g.cdt("O 00", "IOCTL output 0, eject while locked", 0x8102)
    try:
        g.q.cmd("eject", device="cd_d", force=False)
        g.ob["QMP eject while the guest holds the tray locked"] = "accepted"
    except RuntimeError as e:
        g.ob["QMP eject while the guest holds the tray locked"] = str(e)
    time.sleep(3)
    dir_cd(g, "README", "DIR after QMP's eject: the disc still there")
    g.cdt("O 01 00", "IOCTL output 1, unlock", 0x0100)
    g.cdt("O 00", "IOCTL output 0, eject unlocked", 0x0100)
    g.cdt("I 06", "IOCTL input 6 after the eject")
    st = g.r["cdt"]["IOCTL input 6 after the eject"].get("cb") or [0, 0, 0, 0]
    g.ob["device status after the eject"] = "%02X%02X%02X%02X" % (st[4], st[3], st[2], st[1]) if len(st) > 4 else None
    try:
        g.q.cmd("blockdev-close-tray", device="cd_d")
        g.ob["QMP blockdev-close-tray"] = "accepted"
    except RuntimeError as e:
        g.ob["QMP blockdev-close-tray"] = str(e)
    time.sleep(3)
    g.cdt("I 09", "IOCTL input 9 after the tray closed")
    dir_cd(g, "README", "DIR after the tray closed")
    g.ending()


SCENARIOS = {"basic": sc_basic, "change": sc_change, "hotplug": sc_hotplug, "both": sc_both, "lock": sc_lock}


def after(g):
    if g.a.scenario == "basic":
        try:
            b = H.get_file(g.disk, "/RDCU/BIG.BIN")
            g.ck["the copy read on the host equal to its source"] = b == BIG
        except Exception as e:      # no copy made, or none that can be read: the run fails
            g.ck["the copy read on the host equal to its source"] = False
            g.ob["the copy on the host"] = str(e)
    try:
        g.r["MEMC.TXT"] = H.get_file(g.disk, "/RDCU/MEMC.TXT").decode("cp437").split("\r\n")
    except Exception:
        pass
    e9 = g.log()
    g.r["cd_lines"] = [ln.strip() for ln in e9.split("\n") if re.search(r"cd: |cd\d: |figures .*CD:", ln)][-40:]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--scenario", required=True, choices=sorted(SCENARIOS))
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi", "high"])
    ap.add_argument("--driver", required=True, help="the folder of RDCUDOS.SYS, RDCUCORE.BIN and RDCUCD.SYS")
    ap.add_argument("--run", required=True)
    ap.add_argument("--port", type=int, default=4930)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--ram", type=int, default=32)
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--cd", default="storage", choices=["storage", "bot"])
    ap.add_argument("--switches", default="", help="text after RDCUDOS.SYS on its CONFIG.SYS line")
    ap.add_argument("--cdsw", default="", help="text after RDCUCD.SYS on its CONFIG.SYS line")
    ap.add_argument("--nasm", default="")
    ap.add_argument("--smm", default="auto", choices=["auto", "on", "off"])
    a = ap.parse_args()
    R.H.dos_switches(ap, "--switches", a.switches)
    for k in ("cdrom", "ctmouse", "windrv", "dos4gw", "cwsdpmi", "hdpmi32", "djgpp_exe", "hxrt", "floppy"):
        setattr(a, k, "")
    a.failbios, a.trace, a.qemu_arg, a.key_scale = None, [], [], 1.0
    g = CdGuest(a)
    g.r["cd"] = a.cd
    try:
        SCENARIOS[a.scenario](g)
    finally:
        g.stop()
        try:
            after(g)
        finally:
            g.finish()
    print(json.dumps({"checks": g.ck, "observed": g.ob}, indent=1))
    return 0 if all(g.ck.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
