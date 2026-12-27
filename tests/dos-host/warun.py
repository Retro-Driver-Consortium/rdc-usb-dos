#!/usr/bin/env python3
"""Read USB keyboard, mouse and stick in DOS with WINAUDIO installed beside the driver.

One run boots an overlay of an installed DOS disk with RDCUDOS.SYS and the sound
driver of --sound-dir (the public project's WINAUDIO.SYS, or AUDIOWIN.SYS as its
later version names it; a third party's binary, with its default settings unless
--sound-switches is given), in the order of --order, a PCI AC'97 device for the
sound driver, and a USB keyboard, mouse and stick. The batch then asks, in this
order: a key on the USB keyboard (PAUSE), motion of the USB mouse (WMOUSE.COM,
built from wmouse.asm), a file read from the stick. The keyboard comes first: the
two later steps would stop at DOS's own questions, which only a working keyboard
answers.

--order none is the control without a sound driver. --switches adds switches to the
driver's line, and --mem vcpi loads the system's EMM386 or JEMM386 before both.

The stick file is read to the hard disk and another written to the stick, both compared
by SHA-256 on the host afterwards. --sound adds the sound driver's own AUDTEST: a tone on
its first device and its Sound Blaster test, read back from QEMU's WAV files; with
--usbaudio a USB Audio device as well, for the emulation with /USBSB. --windows then
starts Windows 3.1 in enhanced mode from the base (or, with --windows-base, copied from
that image), the driver's RDCUENH.386 and RDCUMOUS.DRV and the sound driver's Windows
files installed: its start sound is read from the WAV, the USB mouse is moved, a stick
file is copied in a DOS box started from the keyboard, and Windows is left again.
"""

import argparse
import hashlib
import json
import subprocess
import time
from pathlib import Path
import random
import re
from io import BytesIO

import audwav
import hostrun as host

SYSTEMS = ("msdos622", "fd14")
ASIDE = "the driver stands aside"
SOUND = (("AUDIOWIN.SYS", "AUDWCORE.BIN"), ("WINAUDIO.SYS", "WINACORE.BIN"))
READ_DATA = random.Random(1).randbytes(300 * 1024)
WRITE_DATA = random.Random(2).randbytes(200 * 1024)
WIN_TONE = 697


def digest(data):
    return None if data is None else hashlib.sha256(data).hexdigest()


def ini_set(text, section, key, value, add=False):
    """The key of the section set, the section and the key added where they are missing.
    add: one more line of a key that repeats, as [386Enh]'s device=."""
    lines = text.split("\r\n")
    heads = [i for i, line in enumerate(lines) if line.strip().lower() == "[%s]" % section.lower()]
    if not heads:
        return "\r\n".join(lines + ["[%s]" % section, "%s=%s" % (key, value), ""])
    i = heads[0] + 1
    while i < len(lines) and not lines[i].strip().startswith("["):
        name = lines[i].split("=", 1)[0].strip().lower()
        if name == key.lower() and not add:
            del lines[i]
            continue
        i += 1
    lines.insert(heads[0] + 1, "%s=%s" % (key, value))
    return "\r\n".join(lines)


def sound_files(a):
    for names in SOUND:
        if (a.sound_dir / names[0]).is_file():
            return names
    raise ValueError("no sound driver in " + str(a.sound_dir))


def boot_text(a, sound):
    s = host.SYSTEMS[a.system]
    ours = [r"DEVICE=C:\RDCU\RDCUDOS.SYS /D" + (" " + a.switches if a.switches else "")]
    wa = [r"DEVICE=C:\WA" + "\\" + sound + (" " + a.sound_switches if a.sound_switches else "")]
    drivers = {"ours": ours + wa, "wa": wa + ours, "none": ours, "alone": wa, "bare": []}[a.order]
    config = ([s["xms"]] + ([s["emm"]] if a.mem == "vcpi" else [])
              + ["DOS=HIGH", "FILES=30", "BUFFERS=20", "LASTDRIVE=Z", s["shell"]] + drivers)
    batch = ["@ECHO OFF", "PATH " + s["path"], "SET BLASTER=A220 I5 D1 H5 P330 T6", "C:", r"CD \RDCU",
             "ECHO WA-KEY", "PAUSE > NUL", "ECHO WA-KEY-OK",
             "ECHO WA-MOUSE", r"C:\RDCU\WMOUSE.COM",
             "ECHO WA-STICK", r"TYPE %s:\STICK.TXT" % a.drive,
             r"COPY /B %s:\R.BIN C:\RDCU\R.CPY > NUL" % a.drive, r"COPY /B C:\RDCU\W.BIN %s:\W.BIN > NUL" % a.drive]
    if a.sound:
        batch += ["ECHO WA-TONE", r"C:\WA\AUDTEST.EXE TONE 440 > C:\RDCU\TONE.TXT",
                  "ECHO WA-SB", r"C:\RDCU\SBTONE.COM"]
    if a.windows:
        batch += [r"CD \WINDOWS", "ECHO WA-WIN", "PAUSE > NUL", r"C:\WINDOWS\WIN.COM " + a.winmode + (" /B" if a.bootlog else ""), "ECHO WA-BACK",
                  "ECHO WA-KEY2", "PAUSE > NUL", "ECHO WA-KEY2-OK", r"TYPE %s:\STICK.TXT > C:\RDCU\AFTER.TXT" % a.drive]
        if a.after_e:       # the driver's own letter, under which the disk is after Windows; before
                            # the old letter is asked, whose "not ready" prompt holds the batch
            at = next(i for i, line in enumerate(batch) if line.endswith("AFTER.TXT"))
            batch[at:at] = [r"COPY /B E:\R.BIN C:\RDCU\E.BIN > NUL", r"COPY /B C:\RDCU\W.BIN E:\W2.BIN > NUL"]
    batch += ["ECHO WA-DONE"]
    if a.aside:
        # the batch ends at the prompt: DOS's own wait for a line calls INT 28h
        batch = batch[:batch.index("ECHO WA-KEY")] + ([] if a.plain else [r"C:\RDCU\GWAIT.COM"])
    return tuple("\r\n".join(lines) + "\r\n" for lines in (config, batch))


def qemu_command(a, run, disk):
    cmd = [a.qemu, "-machine", "pc,usb=off" + (",smm=off" if a.hc == "xhci" and not a.smm else ""), "-cpu", a.cpu,
           "-m", "32", "-S", "-vga", "std", "-display", "none", "-net", "none", "-serial", "none",
           "-parallel", "none", "-drive", "file=%s,format=qcow2,if=ide,index=0" % disk,
           "-debugcon", "file:%s" % (run / "e9.log"),
           "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
           "-audiodev", "wav,id=ac,path=%s" % (run / "ac97.wav"), "-device", "AC97,audiodev=ac",
           "-device", {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "xhci": "qemu-xhci"}[a.hc] + ",id=hc0"]
    if a.hc == "uhci":
        cmd += ["-device", "usb-hub,bus=hc0.0,port=1"]
        ports = ("1.1", "1.2", "1.3")
    else:
        ports = ("1", "2", "3")
    cmd += ["-device", "usb-kbd,bus=hc0.0,port=" + ports[0], "-device", "usb-mouse,bus=hc0.0,port=" + ports[1],
            "-drive", "file=%s,format=raw,if=none,id=stick0%s" % (run / "stick.img", ",readonly=on" if a.wprot else ""),
            "-device", "usb-storage,drive=stick0,bus=hc0.0,port=" + ports[2]]
    if a.usbaudio:
        cmd += ["-audiodev", "wav,id=usb,path=%s" % (run / "usb.wav"),
                "-device", "usb-audio,audiodev=usb,bus=hc0.0,port=" + ("1.4" if a.hc == "uhci" else "4")]
    return cmd


def stage(a, run, disk, result):
    names = sound_files(a) if a.order not in ("none", "bare") else ()
    config, batch = boot_text(a, names[0] if names else "")
    s = host.SYSTEMS[a.system]
    files = {"/" + s["config"]: config.encode("ascii"), "/" + s["autoexec"]: batch.encode("ascii")}
    inputs = {"/RDCU/" + n: a.driver / n for n in ("RDCUDOS.SYS", "RDCUCORE.BIN")}
    inputs.update({"/WA/" + n: a.sound_dir / n for n in names})
    for guest, source in inputs.items():
        files[guest] = source.read_bytes()
        result["file_hashes"][guest] = hashlib.sha256(files[guest]).hexdigest()
    files["/RDCU/W.BIN"] = WRITE_DATA
    if a.sound:
        sbtone = run / "SBTONE.COM"
        subprocess.check_call([a.nasm, "-f", "bin", "-o", str(sbtone), str(Path(__file__).with_name("sbtone.asm"))])
        files["/RDCU/SBTONE.COM"] = sbtone.read_bytes()
    overlay = ["/WA"] if names else []
    if a.sound:
        files["/WA/AUDTEST.EXE"] = (a.sound_dir / "AUDTEST.EXE").read_bytes()
    if a.windows:
        overlay += windows_files(a, run, disk, files)
    if a.aside:
        gwait = run / "GWAIT.COM"
        subprocess.check_call([a.nasm, "-f", "bin", "-o", str(gwait), str(Path(__file__).with_name("gwait.asm"))])
        files["/RDCU/GWAIT.COM"] = gwait.read_bytes()
    com = run / "WMOUSE.COM"
    subprocess.check_call([a.nasm, "-f", "bin", "-o", str(com), str(Path(__file__).with_name("wmouse.asm"))])
    files["/RDCU/WMOUSE.COM"] = com.read_bytes()
    host.make_vol(str(run / "stick.img"), 32, False,
                  {"STICK.TXT": b"STICK-READ-OK\r\n", "R.BIN": READ_DATA}, "WASTICK")
    host.put_files(str(disk), files, overlay_dirs=overlay)


def windows_files(a, run, disk, files):
    """Windows' files and settings for the start in enhanced mode; the folders they need."""
    have = {}
    if a.windows_base:
        source = host.PyFatFS(a.windows_base, offset=host.part_offset(a.windows_base), read_only=True)
        try:
            have = {path.upper(): source.readbytes(path) for path in source.walk.files("/WINDOWS")}
        finally:
            source.close()
        files.update(have)

    def read(path):
        data = have.get(path) or host.get_file(str(disk), path[1:])
        if data is None:
            raise ValueError("missing in the Windows installation: " + path)
        return data.decode("cp437")

    system = read("/WINDOWS/SYSTEM.INI")
    if a.mouse_driver:
        system = ini_set(system, "boot", "mouse.drv", "rdcumous.drv")
        files["/WINDOWS/SYSTEM/RDCUMOUS.DRV"] = a.mouse_driver.read_bytes()
    if a.order not in ("none", "bare"):
        if not a.quiet:
            for key in ("wave", "midi", "aux"):
                system = ini_set(system, "drivers", key, "winsound.drv")
            files["/WINDOWS/SYSTEM/WINSOUND.DRV"] = (a.sound_dir / "WINSOUND.DRV").read_bytes()
        files["/WA/" + a.vxd_name] = (a.sound_dir / a.vxd_name).read_bytes()
    files["/WINDOWS/SYSTEM.INI"] = system.encode("cp437")
    win = ini_set(read("/WINDOWS/WIN.INI"), "sounds", "SystemStart", "C:\\RDCU\\TONE.WAV,Start")
    win = ini_set(ini_set(win, "windows", "load", ""), "windows", "run", "")
    if a.quiet:
        win = ini_set(win, "sounds", "SystemStart", ",")
    if a.autocopy:
        files["/RDCU/AUTO.BAT"] = (b"@ECHO OFF\r\n"
                                   b"C:\\DOS\\CHOICE /C:YN /T:Y,25 WAIT > NUL\r\n"
                                   b"COPY /B D:\\R.BIN C:\\RDCU\\AUTOD.BIN > C:\\RDCU\\AUTOD.TXT\r\n"
                                   b"COPY /B E:\\R.BIN C:\\RDCU\\AUTOE.BIN > C:\\RDCU\\AUTOE.TXT\r\n")
        win = ini_set(win, "windows", "run", "C:\\RDCU\\AUTO.BAT")
    files["/WINDOWS/WIN.INI"] = win.encode("cp437")
    wav = BytesIO()
    audwav.write_tone(wav, WIN_TONE, 22050, 2)
    files["/RDCU/TONE.WAV"] = wav.getvalue()
    if a.vxd:
        files["/RDCU/" + a.vxd.name] = a.vxd.read_bytes()   # beside RDCUDOS.SYS, which offers it (/WINVXD)
    directories = set()
    for path in have:
        parts = path.split("/")[1:-1]
        directories.update("/" + "/".join(parts[:n]) for n in range(1, len(parts) + 1))
    return sorted(directories)


def dump(q, path):
    q.cmd("screendump", filename=str(path))
    for _ in range(50):
        if path.exists() and path.stat().st_size > 1000:
            time.sleep(0.2)
            return path.read_bytes()
        time.sleep(0.1)
    return b""


def size_of(path):
    return path.stat().st_size if path.exists() else 0


def move(q, x, y, times):
    for _ in range(times):
        q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": x}},
                                          {"type": "rel", "data": {"axis": "y", "value": y}}])
        time.sleep(0.05)


def driver_base(run):
    """The driver's segment, from its own line about its control block."""
    log = (run / "e9.log").read_bytes().decode("latin1")
    m = re.search(r"control block at linear ([0-9A-Fa-f]+) \(segment ([0-9a-f]+), offset ([0-9a-f]+)\)", log)
    return int(m.group(2), 16) * 16 if m else None


def probe(q, result, when):
    """What the emulated machine says: the PIC and the UHCI controller's own registers."""
    seen = result.setdefault("probe", {})
    lines = ["info pic"] + result.get("peek", []) + ["i /h 0x%x" % (0xC500 + at) for at in (0, 2, 4, 6, 16, 18)]
    for n in range(2):
        seen["%s%d" % (when, n)] = [q.cmd("human-monitor-command", **{"command-line": line}) for line in lines]
        time.sleep(0.3)


def in_windows(a, q, run, result):
    """Wait for the graphics screen, move the mouse, copy from the stick, leave."""
    checks = result["verdicts"]
    end = time.monotonic() + 90
    shot = b""
    while time.monotonic() < end:
        time.sleep(3)
        shot = dump(q, run / "win.ppm")
        if shot.split()[1:3] == [b"640", b"480"]:
            break
    checks["windows_up"] = shot.split()[1:3] == [b"640", b"480"]
    time.sleep(a.settle)
    before = dump(q, run / "win.ppm")
    base = driver_base(run)
    if a.peek and base is not None:     # the hand-over result, ho_on and ho_n of the driver
        result["peek"] = ["xp /%dxb 0x%x" % (n, base + at) for at, n in
                          zip((int(x, 16) for x in a.peek.split(",")), (80, 1, 4))]
    probe(q, result, "idle")
    if not checks["windows_up"]:
        return
    move(q, 9, 6, 20)
    probe(q, result, "moved")
    time.sleep(1)
    after = dump(q, run / "win-mouse.ppm")
    checks["windows_mouse"] = before != after
    q.keys("alt", "f")
    time.sleep(1)
    q.keys("r")
    time.sleep(2)
    host.type_text(q, "command.com /c copy /b %s:\\r.bin c:\\rdcu\\win.bin" % a.drive.lower())
    dump(q, run / "win-run.ppm")
    q.keys("ret")
    time.sleep(a.settle)
    dump(q, run / "win-after.ppm")
    # The box is full screen (the base disk's _DEFAULT.PIF), so its text is in VGA memory.
    if a.wprot:     # a write from a DOS box: its critical error box, then Fail
        q.keys("alt", "f")
        time.sleep(1)
        q.keys("r")
        time.sleep(2)
        host.type_text(q, "command.com /c copy /b c:\\rdcu\\w.bin %s:\\w3.bin" % a.drive.lower())
        q.keys("ret")
        time.sleep(a.settle)
        rows = "\n".join(host.screen_text(q, str(run / "screen.vga")))
        (run / "screen-box.txt").write_text(rows + "\n", encoding="utf-8")
        dump(q, run / "win-wprot.ppm")
        checks["box_write_protect_said"] = "Write protect error" in rows
        q.keys("f")
        time.sleep(5)
    q.keys("alt", "f4")
    time.sleep(2)
    q.keys("ret")


def observe(a, run, proc, result):
    checks = result["verdicts"]
    q = host.Qmp(a.port)
    t0 = time.monotonic()
    seen, old, history = {}, [], []
    tries, sent = 0, 0.0
    try:
        q.cmd("cont")
        while proc.poll() is None and time.monotonic() - t0 < a.timeout:
            rows = host.screen_text(q, str(run / "screen.vga"))
            now = time.monotonic() - t0
            if rows != old:
                history.append("[%.3f s]\n%s\n" % (now, "\n".join(rows)))
                (run / "screen.txt").write_text("".join(history), encoding="utf-8")
                old = rows
            for mark in ("WA-TONE", "WA-SB", "WA-WIN", "WA-BACK", "WA-KEY2", "WA-KEY2-OK", "WA-KEY", "WA-KEY-OK", "WA-MOUSE", "WA-STICK", "WA-DONE", "STICK-READ-OK",
                         "MOUSE-MOVED", "MOUSE-NONE", "MOUSE-ABSENT", "SB-IRQ", "SB-NOIRQ", "SB-NODSP"):
                if mark in rows:
                    seen.setdefault(mark, now)
            if "WA-KEY" in seen and "WA-KEY-OK" not in seen:
                # the USB keyboard answers PAUSE; several presses, then give up
                if now - seen["WA-KEY"] >= 3 and now - sent >= 2:
                    if tries >= 6:
                        break
                    sent, tries = now, tries + 1
                    q.keys("spc")
            if "WA-MOUSE" in seen and "WA-STICK" not in seen:
                q.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": 7}},
                                                  {"type": "rel", "data": {"axis": "y", "value": 5}}])
            if "WA-SB" in seen and "ac97_before_sb" not in result:
                result["ac97_before_sb"] = size_of(run / "ac97.wav")
            if "WA-WIN" in seen and "windows" not in seen:
                seen["windows"] = now
                result["ac97_before_windows"] = size_of(run / "ac97.wav")
                result["usb_before_windows"] = size_of(run / "usb.wav")
                time.sleep(1)
                q.keys("spc")                   # the batch waits here, so that the mark is seen
                in_windows(a, q, run, result)
                continue
            if "WA-KEY2" in seen and "WA-KEY2-OK" not in seen and now - sent >= 2:
                sent = now
                q.keys("spc")
            if a.aside:
                if a.plain and rows and "RDCUDOS: USB stopped. Restart the PC." in rows:
                    seen.setdefault("BUSY-CLEAN", now)
                if a.plain and now > 60:
                    break
                if "BUSY-CLEAN" in rows:
                    seen.setdefault("BUSY-CLEAN", now)
                if "BUSY-CLEAN" in seen and now - seen["BUSY-CLEAN"] > 10:
                    break
            if "WA-DONE" in seen:
                time.sleep(3)
                break
            if "windows" in seen and "WA-BACK" not in seen and now - seen["windows"] > a.settle * 2 + 150:
                break
            if "WA-STICK" in seen and now - seen["WA-STICK"] > 40 and not (a.sound or a.windows):
                break
            if "Abort, Retry" in "\n".join(rows):
                if not a.wprot:
                    break
                # answered once; the question stays on the screen after it, also when Windows gives
                # the DOS screen back, so a later stop ends the run by the time limit
                if "wprot" not in seen:
                    seen["wprot"] = now
                    checks["write_protect_said"] = any("Write protect error" in row for row in rows)
                    q.keys("f")
            time.sleep(0.2)
        rows = host.screen_text(q, str(run / "screen.vga"))
        (run / "screen-last.txt").write_text("\n".join(rows) + "\n", encoding="utf-8")
    finally:
        try:
            q.cmd("quit")
        except (EOFError, OSError, RuntimeError):
            pass
    result["seconds"] = {k: round(v, 3) for k, v in seen.items()}
    if a.aside:
        history = (run / "screen.txt").read_text(encoding="utf-8")
        said = "RDCUDOS: USB stopped. Restart the PC."
        rows = (run / "screen-last.txt").read_text(encoding="utf-8").split("\n")
        if a.plain:                     # the batch ends at the prompt with nothing in between
            checks["said_at_the_prompt"] = said in rows
            checks["prompt_reached"] = any(row.startswith("C:\\") for row in rows)
        else:
            checks["nothing_in_graphics"] = "GW-CLEAN" in history
            checks["nothing_while_running"] = "BUSY-CLEAN" in history
            checks["said_at_the_prompt"] = (said in rows and "BUSY-CLEAN" in rows
                                            and rows.index(said) > rows.index("BUSY-CLEAN"))
        checks["said_once"] = rows.count(said) == 1
        # a driver that does not stand aside says nothing
        if not (a.sound_switches.upper() == "/NOVCPI" and a.order == "ours"):
            checks["said_at_the_prompt"] = said not in history
            del checks["said_once"]
        return
    checks["booted_to_batch"] = "WA-KEY" in seen
    checks["usb_keyboard"] = "WA-KEY-OK" in seen
    checks["usb_mouse"] = "MOUSE-MOVED" in seen
    checks["usb_stick"] = "STICK-READ-OK" in seen
    if a.windows:
        checks["windows_left"] = "WA-BACK" in seen
        checks["keyboard_after_windows"] = "WA-KEY2-OK" in seen


def judge(a, run, disk, result):
    checks = result["verdicts"]

    def copied(name):
        return host.get_file(str(disk), "RDCU/" + name)

    checks["stick_read_hash"] = digest(copied("R.CPY")) == digest(READ_DATA)
    if a.wprot:     # nothing may have reached the medium, and the question must have been asked
        checks.setdefault("write_protect_said", False)
        checks["stick_unchanged"] = not host.get_vol(str(run / "stick.img"), "W.BIN")
    else:
        checks["stick_write_hash"] = digest(host.get_vol(str(run / "stick.img"), "W.BIN")) == digest(WRITE_DATA)
    if a.windows:
        checks["windows_stick_hash"] = digest(copied("WIN.BIN")) == digest(READ_DATA)
        # after Windows the disk may be under the driver's own letter and the old one answer "not
        # ready": with --after-e (which reads the new one, below) and with --wprot (which asks
        # about writes), what the old letter gave is recorded and not judged
        old_letter = copied("AFTER.TXT") == b"STICK-READ-OK\r\n"
        if a.after_e or a.wprot:
            result["old_letter_read"] = old_letter
        else:
            checks["stick_after_windows"] = old_letter
        if a.autocopy:
            # D: is the disk inside Windows; E: is an empty reserved unit there, its text kept
            checks["auto_D"] = digest(copied("AUTOD.BIN")) == digest(READ_DATA)
            for name in ("AUTOD", "AUTOE"):
                result[name] = (copied(name + ".TXT") or b"").decode("cp437")
        if a.after_e:
            checks["after_e_read_hash"] = digest(copied("E.BIN")) == digest(READ_DATA)
            checks["after_e_write_hash"] = digest(host.get_vol(str(run / "stick.img"), "W2.BIN")) == digest(WRITE_DATA)
        if a.bootlog:
            log = host.get_file(str(disk), "WINDOWS/BOOTLOG.TXT") or b"no BOOTLOG.TXT"
            (run / "bootlog.txt").write_bytes(log)
            print(log.decode("cp437"))
    if not a.sound:
        return
    result["sound_text"] = {n: (copied(n) or b"").decode("cp437") for n in ("TONE.TXT",)}

    def tone(name, frequency, first=0, last=None, tolerance=12):
        path = run / name
        if size_of(path) <= 44:
            return False
        import wave
        with wave.open(audwav._finalised(str(path)), "rb") as wav:
            width, rate = wav.getnchannels() * wav.getsampwidth(), wav.getframerate()
        part = {"start": max(0, first - 44) / width / rate}
        if last:
            part["end"] = (last - 44) / width / rate
        reading = audwav.analyse(str(path), **part)
        result.setdefault("audio", {})["%s@%d" % (name, frequency)] = reading
        return audwav.has_tone(reading, frequency, tolerance)

    split = result.get("ac97_before_windows")
    # The two tones are 440 Hz (AUDTEST, the first device) and 689 Hz (SBTONE, the emulation:
    # on the card, or with /USBSB on the USB device), each read in its own part of the capture.
    first = result.get("ac97_before_sb")
    checks["dos_sound"] = bool(first) and tone("ac97.wav", 440, last=first)
    checks["sb_interrupt"] = "SB-IRQ" in result["seconds"]
    if "/USBSB" in a.sound_switches.upper():
        # up to Windows' start, whose own tone lies close to SBTONE's
        cut = result.get("usb_before_windows", 0)
        checks["sb_emulation"] = (not a.windows or cut > 44) and tone("usb.wav", 689, last=cut or None)
    else:
        checks["sb_emulation"] = bool(first) and tone("ac97.wav", 689, first=first, last=split)
    if a.windows:
        checks["windows_sound"] = bool(split) and tone("ac97.wav", WIN_TONE, first=split)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--order", choices=("ours", "wa", "none", "alone", "bare"), required=True)
    p.add_argument("--system", choices=SYSTEMS, required=True)
    p.add_argument("--hc", choices=("uhci", "ohci", "xhci"), default="uhci")
    p.add_argument("--mem", choices=("raw", "vcpi"), default="raw")
    p.add_argument("--switches", default="")
    p.add_argument("--sound-switches", default="")
    p.add_argument("--base", required=True)
    p.add_argument("--driver", type=Path, required=True)
    p.add_argument("--sound-dir", type=Path, required=True)
    p.add_argument("--run", type=Path, required=True)
    p.add_argument("--qemu", required=True)
    p.add_argument("--nasm", required=True)
    p.add_argument("--port", type=int, default=4465)
    p.add_argument("--cpu", default="pentium")
    p.add_argument("--timeout", type=int, default=150)
    p.add_argument("--sound", action="store_true")
    p.add_argument("--usbaudio", action="store_true")
    p.add_argument("--windows", action="store_true")
    p.add_argument("--windows-base")
    p.add_argument("--vxd", type=Path)
    p.add_argument("--mouse-driver", type=Path)
    p.add_argument("--aside", action="store_true", help="the screen line: GWAIT.COM before the first wait")
    p.add_argument("--plain", action="store_true", help="with --aside: no GWAIT.COM, which clears the screen")
    p.add_argument("--winmode", default="/3", choices=("/3", "/S"), help="enhanced or standard mode")
    p.add_argument("--peek", default="", help="offsets of ho_result, ho_on, ho_n in this shell (hex, commas)")
    p.add_argument("--autocopy", action="store_true", help="Windows copies from D: and E: by itself at its start")
    p.add_argument("--after-e", action="store_true", help="after Windows, read and write a file on E:")
    p.add_argument("--wprot", action="store_true",
                   help="the stick write protected: each write must be answered \"Write protect error\"")
    p.add_argument("--quiet", action="store_true", help="sound drivers installed, no sound asked for")
    p.add_argument("--bootlog", action="store_true", help="WIN /B; BOOTLOG.TXT is printed")
    p.add_argument("--drive", default="D", help="the drive letter the batch reads and writes the stick by")
    p.add_argument("--smm", action="store_true", help="xHCI: leave the BIOS its system management mode")
    p.add_argument("--settle", type=int, default=25)
    a = p.parse_args()
    # the leg reads both plain DOS and a DOS box; --after-e writes to the stick, which --wprot forbids
    if a.wprot and (not a.windows or a.after_e or a.aside):
        p.error("--wprot needs --windows and excludes --after-e and --aside")
    a.vxd_name = "AUDIOWIN.386" if (a.sound_dir / "AUDIOWIN.386").is_file() else "WINAUDIO.386"
    if a.windows:
        a.timeout = max(a.timeout, 420)
    a.run.mkdir(parents=True)
    run = a.run.resolve()
    disk = run / "dos.qcow2"
    result = {"order": a.order, "system": a.system, "hc": a.hc, "mem": a.mem, "switches": a.switches,
              "sound_switches": a.sound_switches, "file_hashes": {}, "verdicts": {}}
    host.make_disk(a.base, str(disk), a.qemu)
    stage(a, run, disk, result)
    with (run / "qemu.log").open("wb") as out:
        proc = subprocess.Popen(qemu_command(a, run, disk), stdout=out, stderr=subprocess.STDOUT)
        try:
            observe(a, run, proc, result)
        finally:
            try:
                proc.wait(15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
    if not a.aside:
        judge(a, run, disk, result)
    e9 = run / "e9.log"
    log = e9.read_bytes().decode("cp437") if e9.exists() else ""
    result["stood_aside"] = ASIDE in log
    expected = a.aside and a.order == "ours" and a.sound_switches.upper() == "/NOVCPI"
    result["passed"] = all(result["verdicts"].values()) and result["stood_aside"] == expected
    (run / "result.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    keys = ("order", "system", "hc", "mem", "switches", "sound_switches", "verdicts", "stood_aside", "passed")
    print(json.dumps({k: result[k] for k in keys}))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
