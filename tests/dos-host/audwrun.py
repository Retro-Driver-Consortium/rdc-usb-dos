#!/usr/bin/env python3
r"""Run the Windows 3.x audio legs on a fresh overlay.

Build the probe in a scratch directory with WATCOM set and its binnt64 on PATH:
  wcc -q -ml -zw -bt=windows -ox -s -wx -we -I"%WATCOM%\h\win" "%REPO%\tests\wintools\wavetest.c"
  wlink system windows option quiet,stack=8192 file wavetest.obj name WAVETEST.EXE

Put WAVETEST.EXE beside the installation files in --driver. Use a Windows
3.0 base with the Multimedia Extensions for standard mode. --base accepts
a raw disk image from either the stock or u baseline. --base-root supplies
the directory containing the baseline folders when --base is omitted.
"""
import argparse
import os
from io import BytesIO
import json
from pathlib import Path
import re
import subprocess
import time

import audrun
import audwav


KINDS = ("B1", "B2", "B3", "B4")
SYSTEMS = ("w30", "w31")
OUT = "/RT/OUT/"
AUDIO_DEVICE = dict(driver="usb-audio", id="probe", bus="hc0.0", port="1", audiodev="snd0")


def dos_text(*lines):
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def boot_text(kind):
    config = dos_text(r"DEVICE=C:\DOS\HIMEM.SYS", "DOS=HIGH", "FILES=40",
                      "BUFFERS=20", "LASTDRIVE=Z", r"SHELL=C:\COMMAND.COM C:\ /E:1024 /P")
    auto = dos_text("@ECHO OFF", r"PATH C:\DOS;C:\WINDOWS", r"SET TEMP=C:\RT",
                    r"CALL C:\RT\RUN.BAT")
    batch = [
        "@ECHO OFF", r"IF EXIST C:\RT\OUT\INST.OK GOTO WINDOWS",
        r"CD \RT\PKG",
        r"RDCUINS.EXE C:\RDCU /STD /W:C:\WINDOWS /O /RTC /D < NUL > C:\RT\OUT\INSTALL.TXT",
        "IF ERRORLEVEL 1 GOTO BAD", r"ECHO OK>C:\RT\OUT\INST.OK",
        "ECHO @@AUDIO-INSTALLED", "GOTO END", ":BAD", "ECHO @@AUDIO-INSTALL-FAILED",
        "GOTO END", ":WINDOWS", r"CD \WINDOWS",
    ]
    if kind == "B4":
        batch += [r"IF EXIST C:\RT\OUT\MIX1.TXT GOTO RESTART"]
    batch += ["ECHO @@AUDIO-WIN", "WIN /R" if kind == "B3" else "WIN /S"]
    if kind == "B4":
        batch += [r"IF NOT EXIST C:\RT\OUT\MIX1.TXT GOTO BAD",
                  "ECHO @@AUDIO-MIX-SAVED", "GOTO END", ":RESTART",
                  "ECHO @@AUDIO-WIN2", "WIN /S", r"IF NOT EXIST C:\RT\OUT\MIX2.TXT GOTO BAD"]
    batch += ["ECHO @@AUDIO-DONE", ":END"]
    return config, auto, dos_text(*batch)


def win_ini(original, kind, device):
    updates = {"windows": {"run": r"C:\RT\WAVETEST.EXE", "load": ""},
               "wavetest": {"Mode": kind[1:], "Device": str(device)}}
    if kind == "B3":
        updates["sounds"] = {"SystemDefault": r"C:\RT\BEEP.WAV"}

    lines = []
    seen = set()
    section = ""
    for line in original.decode("latin-1").splitlines():
        match = re.fullmatch(r"\s*\[([^]]+)\]\s*", line)
        if match:
            section = match[1].lower()
            lines.append(line)
            if section in updates and section not in seen:
                lines.extend(key + "=" + value for key, value in updates[section].items())
                seen.add(section)
            continue
        key, sep, _ = line.partition("=")
        if not sep or key.strip().lower() not in {k.lower() for k in updates.get(section, {})}:
            lines.append(line)
    for section in updates:
        if section in seen:
            continue
        lines.append("[" + section + "]")
        lines.extend(key + "=" + value for key, value in updates[section].items())
    return ("\r\n".join(lines) + "\r\n").encode("latin-1")



def stage(a, host, disk, result):
    config, auto, batch = boot_text(a.kind)
    ini = host.get_file(str(disk), "/WINDOWS/WIN.INI")
    if ini is None:
        raise ValueError("The base needs C:\\WINDOWS\\WIN.INI.")
    files = {"/CONFIG.SYS": config, "/AUTOEXEC.BAT": auto, "/RT/RUN.BAT": batch,
             "/WINDOWS/WIN.INI": win_ini(ini, a.kind, a.device)}
    if a.kind == "B3":
        beep = BytesIO()
        audwav.write_tone(beep, 740, 22050, 0.35)
        files["/RT/BEEP.WAV"] = beep.getvalue()

    multimedia = next((data for guest in ("/WINDOWS/SYSTEM/MMSYSTEM.DLL", "/WINDOWS/MMSYSTEM.DLL")
                       if (data := host.get_file(str(disk), guest)) is not None), None)
    if a.kind in ("B1", "B2") and multimedia is None:
        raise ValueError("Wave playback needs MMSYSTEM. Supply a Windows 3.0 MME image or a Windows 3.1 image.")
    result["multimedia_extensions"] = multimedia is not None
    if multimedia is not None and a.kind != "B3":
        result["file_hashes"]["MMSYSTEM.DLL"] = audrun.sha(multimedia)

    package = ["RDCUINS.EXE", "RDCUUNI.EXE", "RDCUDOS.SYS", "RDCUCORE.BIN"]
    if a.kind != "B3" and multimedia is not None:
        package.append("RDCUSND.DRV")
    if a.system == "w30":
        package.append("RDCUBEEP.DRV")
    if a.kind == "B4":
        package.append("RDCUMIX.EXE")
    inputs = {"/RT/PKG/" + name: a.driver / name for name in package}
    inputs["/RT/WAVETEST.EXE"] = a.driver / "WAVETEST.EXE"
    for guest, source in inputs.items():
        files[guest] = source.read_bytes()
        result["file_hashes"][guest] = audrun.sha(files[guest])
    for guest in ("/DOS/HIMEM.SYS", "/COMMAND.COM", "/WINDOWS/WIN.COM"):
        data = host.get_file(str(disk), guest)
        if data is None:
            raise ValueError("Missing base file " + guest)
        result["file_hashes"][guest] = audrun.sha(data)
    host.put_files(str(disk), files, overlay_dirs=("/RT", "/RT/PKG", OUT.rstrip("/")))


def floppies(a, host, run):
    from pyfatfs.PyFat import PyFat

    images = [("waiting.img", "WAITING")]
    if a.kind == "B2":
        images.append(("unplug.img", "UNPLUG"))
    for name, label in images:
        path = run / name
        size = 1440 * 1024
        with path.open("xb") as f:
            f.truncate(size)
        fat = PyFat()
        fat.mkfs(str(path), PyFat.FAT_TYPE_FAT12, size=size, label=label)
        fat.close()
    if a.kind == "B2":
        host.put_floppy(str(run / "unplug.img"), {"UNPLUG.OK": b"1\r\n"})


def qemu_command(a, run, disk):
    args = [a.qemu, "-machine", "pc,usb=off", "-cpu", "pentium", "-m", "16",
            "-S", "-vga", "std", "-display", "none", "-net", "none", "-serial", "none",
            "-parallel", "none", "-boot", "c",
            "-drive", "file=%s,format=qcow2,if=ide,index=0" % disk,
            "-debugcon", "file:%s" % (run / "e9.log"),
            "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
            "-device", audrun.HC["uhci"] + ",id=hc0",
            "-audiodev", "wav,id=snd0,path=%s" % (run / "audio.wav")]
    if a.kind in ("B2", "B4"):
        args += ["-drive", "file=%s,format=raw,if=floppy,index=0,id=floppy0,cache=writethrough"
                 % (run / "waiting.img")]
    if a.kind != "B2":
        options = [key + "=" + value for key, value in AUDIO_DEVICE.items() if key != "driver"]
        args += ["-device", ",".join([AUDIO_DEVICE["driver"], *options])]
    return args


def read_pcm(path, offset):
    if audrun.file_size(path) <= offset:
        return False, offset
    with path.open("rb") as f:
        f.seek(offset)
        chunk = f.read(65536)
    return any(chunk), offset + len(chunk)


def observe(a, host, run, proc, result):
    q = host.Qmp(a.port)
    events = result["seconds"]
    started = time.monotonic()
    wav = run / "audio.wav"
    pcm_offset = 44
    try:
        q.cmd("cont")
        with (run / "screen.txt").open("w", encoding="utf-8") as trace:
            next_screen = 0
            next_key = 0
            while proc.poll() is None:
                now = time.monotonic() - started
                if now >= a.timeout:
                    break
                if now >= next_screen:
                    next_screen = now + 0.35
                    rows = [row.strip() for row in host.screen_text(q, str(run / "vga.bin"))]
                    for row in rows:
                        if row.startswith("@@AUDIO-") and row not in events:
                            events[row] = now
                            print(row, file=trace, flush=True)
                            if row in ("@@AUDIO-INSTALLED", "@@AUDIO-MIX-SAVED"):
                                q.cmd("screendump", filename=str(run / (row[8:].lower() + ".ppm")))
                                q.cmd("system_reset")
                                break
                    if "@@AUDIO-DONE" in events or "@@AUDIO-INSTALL-FAILED" in events:
                        q.cmd("screendump", filename=str(run / "last.ppm"))
                        break
                win = events.get("@@AUDIO-WIN")
                if win is not None and now - win >= 12 and "windows_capture" not in events:
                    q.cmd("screendump", filename=str(run / "windows.ppm"))
                    events["windows_capture"] = now
                if (a.kind in ("B2", "B4") and win is not None and "probe_ready" not in events
                        and b"WAVETEST-READY-FOR-QMP" in (run / "waiting.img").read_bytes()):
                    events["probe_ready"] = now
                    q.cmd("screendump", filename=str(run / "probe-ready.ppm"))
                    if a.kind == "B2":
                        pcm_offset = max(44, audrun.file_size(wav))
                        q.cmd("device_add", **AUDIO_DEVICE)
                        events["added"] = now
                if "added" in events and "removed" not in events:
                    audible, pcm_offset = read_pcm(wav, pcm_offset)
                else:
                    audible = False
                if audible:
                    q.cmd("device_del", id=AUDIO_DEVICE["id"])
                    events["removed"] = now
                    q.cmd("blockdev-change-medium", device="floppy0", filename=str(run / "unplug.img"),
                          format="raw", **{"read-only-mode": "read-only"})
                    events["marker_inserted"] = time.monotonic() - started
                    q.cmd("screendump", filename=str(run / "removed.ppm"))
                if (a.kind == "B4" and "probe_ready" in events
                        and "@@AUDIO-MIX-SAVED" not in events and now >= next_key):
                    q.keys("pgdn", hold_ms=80)
                    events.setdefault("first_mixer_key", now)
                    next_key = now + 1
                time.sleep(0.05)
    finally:
        try:
            q.cmd("quit")
        except (OSError, EOFError, RuntimeError):
            pass
        finally:
            q.f.close()
            q.close()


def numbers(data):
    return {(key, int(i)): int(n) for key, i, n in re.findall(r"(?m)^([A-Z]+) (\d+) (\d+)\s*$", data)}


def judge(a, run, result, files):
    checks = result["verdicts"]
    events = result["seconds"]
    wave = numbers(files.get("WAVE.TXT", ""))
    checks["installed"] = "@@AUDIO-INSTALLED" in events and bool(files.get("INST.OK"))
    checks["returned_to_dos"] = "@@AUDIO-DONE" in events
    checks["sound_driver_configured"] = (("sound.drv=rdcubeep.drv" if a.kind == "B3" or not result["multimedia_extensions"]
                                          else "wave=rdcusnd.drv") in
                                         files.get("SYSTEM.INI", "").lower().replace(" ", ""))
    if a.kind == "B4":
        first = numbers(files.get("MIX1.TXT", ""))
        second = numbers(files.get("MIX2.TXT", ""))
        before = first.get(("WAVELEVEL", 0))
        changed = first.get(("WAVELEVEL", 1))
        checks["mixer_changed"] = (before is not None and changed is not None and before != changed
                                   and "first_mixer_key" in events)
        saved = re.findall(r"(?im)^RdcUsbMixerWave\s*=\s*(\d+)\s*,\s*(\d+)\s*$",
                           files.get("RDCUSND.VOL", ""))
        checks["volume_file_written"] = (changed is not None and len(saved) == 1
                                         and 100 - (max(map(int, saved[0])) * 100 + 32767) // 65535 == changed)
        checks["volume_reloaded"] = (changed is not None and second.get(("WAVELEVEL", 0)) == changed
                                     and "@@AUDIO-WIN2" in events)
        return

    checks["program_returned"] = wave.get(("RETURNED", 0)) == 1
    if a.kind == "B3":
        checks["message_beep_called"] = wave.get(("MESSAGEBEEP", 0)) == 1
    else:
        checks["wave_device_opened"] = wave.get(("OPEN", a.device)) == 0 and wave.get(("DEVICES", 0), 0) > a.device
        checks["four_writes"] = all(wave.get(("WRITE", i)) == 0 for i in range(4))
    if a.kind == "B1":
        checks["four_headers_done"] = all(wave.get(("FLAGS", i), 0) & 1 for i in range(4))
        checks["wave_device_closed"] = wave.get(("CLOSE", 0)) == 0
    if a.kind == "B2":
        checks["reserved_device_opened_after_attach"] = (
            wave.get(("BEFORE", a.device), 0) != 0 and wave.get(("DEVICES", 0), 0) >= 2
            and wave.get(("DEVICES", 1)) == wave.get(("DEVICES", 0)) and "added" in events)
        checks["removed_during_playback"] = (
            "removed" in events and "marker_inserted" in events and wave.get(("MARKER", 0)) == 1)
        checks["write_and_close_returned_after_removal"] = ("AFTERWRITE", 4) in wave and ("CLOSE", 0) in wave

    audio = audwav.analyse(str(run / "audio.wav"))
    result["audio"] = audio
    checks["captured_tone"] = audwav.has_tone(audio, 740 if a.kind == "B3" else 440, tolerance=8)
    if a.kind == "B1":
        checks["tone_duration"] = 2.6 <= audio["non_silent_seconds"] <= 3.4
    if a.kind == "B3":
        checks["beep_duration"] = 0.22 <= audio["non_silent_seconds"] <= 0.65


def run_leg(a):
    import hostrun as host

    run = Path(host.fresh_run_dir(str(a.run), [a.base, a.driver, a.qemu]))
    disk = run / "windows.qcow2"
    result = dict(kind=a.kind, system=a.system, device=a.device, base=str(a.base),
                  file_hashes={}, verdicts={}, seconds={}, class_commit=None, errors=[])
    try:
        for name in ("class.commit.built", "class.commit"):
            commit = a.driver / name
            if commit.is_file():
                result["class_commit"] = commit.read_text(encoding="ascii").strip()
                break
        host.make_disk(str(a.base), str(disk), a.qemu)
        stage(a, host, disk, result)
        if a.kind in ("B2", "B4"):
            floppies(a, host, run)
        cmd = qemu_command(a, run, disk)
        result["qemu_command"] = cmd
        with (run / "qemu.out.txt").open("wb") as output:
            proc = subprocess.Popen(cmd, stdout=output, stderr=subprocess.STDOUT)
            try:
                observe(a, host, run, proc, result)
            except (OSError, EOFError, RuntimeError) as error:
                result["errors"].append(str(error))
            finally:
                try:
                    result["qemu_exit"] = proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    result["qemu_exit"] = proc.wait(timeout=10)
        result["verdicts"]["qemu_clean_exit"] = result["qemu_exit"] == 0
        paths = {OUT + name for name in ("INSTALL.TXT", "INST.OK", "WAVE.TXT", "MIX1.TXT", "MIX2.TXT")}
        paths.update(("/WINDOWS/SYSTEM.INI", "/RDCU/RDCUSND.VOL"))
        files = {}
        for guest in sorted(paths):
            data = host.get_file(str(disk), guest)
            if data is not None:
                name = guest.rsplit("/", 1)[-1]
                (run / name).write_bytes(data)
                files[name] = data.decode("cp437")
        judge(a, run, result, files)
    except Exception as error:
        result["errors"].append(str(error))
        result["verdicts"]["rig_completed"] = False
    else:
        result["verdicts"]["rig_completed"] = not result["errors"]
    finally:
        (run / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="ascii")
    bad = [name for name, passed in result["verdicts"].items() if not passed]
    print("Failed verdicts: " + ", ".join(bad) if bad else "All verdicts passed")
    return int(bool(bad))


def self_test():
    audwav.self_test()
    sample = b"[Windows]\r\nrun=old.exe\r\nload=old2.exe\r\n[other]\r\ntest=50%\r\n"
    for kind in KINDS:
        args = argparse.Namespace(kind=kind, qemu="qemu-system-i386", port=4465)
        command = qemu_command(args, Path("run"), Path("windows.qcow2"))
        assert any(arg.startswith("usb-audio,") for arg in command) == (kind != "B2")
        assert any("id=floppy0" in arg for arg in command) == (kind in ("B2", "B4"))
        config, auto, batch = boot_text(kind)
        assert b"RDCUDOS" not in config and b"HIMEM.SYS" in config
        assert br"CALL C:\RT\RUN.BAT" in auto
        assert br"RDCUINS.EXE C:\RDCU /STD /W:C:\WINDOWS /O /RTC /D < NUL" in batch
        assert batch.count(b"WIN /S") == (0 if kind == "B3" else 2 if kind == "B4" else 1)
        assert (b"WIN /R" in batch) == (kind == "B3")
        ini = win_ini(sample, kind, 1)
        assert br"run=C:\RT\WAVETEST.EXE" in ini and b"old.exe" not in ini
        assert b"test=50%" in ini and b"Mode=" + kind[1:].encode("ascii") in ini
        assert (br"SystemDefault=C:\RT\BEEP.WAV" in ini) == (kind == "B3")
        assert all(b"\n" not in data.replace(b"\r\n", b"") for data in (config, auto, batch, ini))
    assert numbers("OPEN 1 0\r\nFLAGS 0 3\r\n") == {("OPEN", 1): 0, ("FLAGS", 0): 3}
    print("audwrun self-test passed")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--kind", choices=KINDS)
    parser.add_argument("--system", choices=SYSTEMS)
    parser.add_argument("--base", type=Path)
    parser.add_argument("--base-root", type=Path)
    parser.add_argument("--variant", choices=("stock", "u"), default="stock")
    parser.add_argument("--driver", type=Path)
    parser.add_argument("--run", type=Path)
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--port", type=int, default=4465)
    parser.add_argument("--device", type=int, choices=range(0, 32), default=0)
    parser.add_argument("--timeout", type=int, default=600)
    a = parser.parse_args()
    if a.self_test:
        return self_test()
    if not all((a.kind, a.system, a.driver, a.run)):
        parser.error("--kind, --system, --driver and --run are required")
    if a.kind == "B3" and a.system != "w30":
        parser.error("B3 requires Windows 3.0 real mode")
    if not a.base:
        root = a.base_root or (os.environ.get("RDCU_BASES") and Path(os.environ["RDCU_BASES"]))
        if not root:
            parser.error("--base, --base-root or RDCU_BASES is required")
        folder = a.system + ("u" if a.variant == "u" else "")
        a.base = root / folder / "disk.img"
    return run_leg(a)


if __name__ == "__main__":
    raise SystemExit(main())
