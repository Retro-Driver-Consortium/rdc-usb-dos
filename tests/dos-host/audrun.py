#!/usr/bin/env python3
"""Read the DOS USB audio and WINAUDIO legs on an overlay of an installed DOS disk.

A1 plays a 440 Hz tone, then a 697 Hz WAV. A2 removes the USB audio device
during a 20-second tone and waits for the batch to report its return from
playback before reconnecting it. A3 sends short MIDI with RDCUATST MIDI,
then sends a 300-byte SysEx message through RDCU_FN_AUD_MIDI and reads
MIDI input with RDCUATST MIDIIN.
Build the test-only sender from the repository root, using the A3 kit as OUT:

    nasm -f bin -I src/include/ -o OUT/RDCUMIDI.COM tests/dos-host/rdcumidi.asm

--self-test --run OUT also assembles the sender there without starting a guest.
The batch saves the sender's hexadecimal status and retry count in SYSEX.TXT.

C0 is the reference: USBWIN and WINAUDIO alone, without RDCUDOS. C1 puts RDCUDOS
in USBWIN's place and accepts --usbsb to select WINAUDIO's explicit USB mode.
There is no emulated PCI or ISA sound card to carry the Sound Blaster output.

C2 and C3 test the two orders of RDCUDOS and USBWIN without WINAUDIO, because
WINAUDIO's V86 monitor makes RDCUDOS stand aside (it was not loaded under that
server) and a once-a-second probe needs time that a CONFIG.SYS does not give.
They give USBWIN the --hc controller with the USB audio device on port 1 and
RDCUDOS a bare controller of another type (--hc2); each driver disables the
other controller type. C2 loads USBWIN first: RDCUDOS must log that it gives
no answer and must keep its own services. C3 loads RDCUDOS first: after three
seconds of the batch's own waiting RDCUDOS must have logged that its answer is
withdrawn. With WINAUDIO after USBWIN, C0 shows that WINAUDIO bridges to USBWIN.

A3 requires --qemu-midi. A1 with --hc ehci attaches full-speed USB audio
to the first UHCI companion. Add --model uac and --qemu-midi to read
high-speed playback on bare EHCI, which needs the deep isochronous queue. On
xHCI the same device's plan is longer than the core's grant, and the leg
expects each start refused with one line. --stick adds a USB stick on port 2
that holds the WAV of A1, so that the stick is read while its sound plays.
--hub (A1, --hc ehci, --model uac) puts a full-speed sound device with a
stereo microphone behind a USB 2.0 hub with one translator, with a keyboard and
a mouse on the same hub, and records after it has played; keys are pressed
while it records and the driver's count of them is read. The playback is over
before the recording starts, and the keyboard asks for 10 ms. The emulator runs a
split transfer whole at its frame: no timing inside a real hub is shown.
"""

import argparse
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import subprocess
import time
import wave

import audwav


ADMISSION_FIGURES = re.compile(
    r"(?m)^dos: USB audio start refused \([^()\r\n]+\)\. Queue [0-9]+ ms, "
    r"restart lead [0-9]+ ms, refill [0-9]+ ms, service lateness [0-9]+ ms "
    r"\((?:estimate|measured)\)\.\r?$")
LATENESS_FIGURES = re.compile(
    r"(?m)^dos: USB audio (?:closed|over budget)\. Engine pass [0-9]+ ticks, maximum [0-9]+ ticks\. "
    r"Service lateness [0-9]+ ms, maximum [0-9]+ ms\.\r?$")

KINDS = ("A1", "A2", "A3", "C0", "C1", "C2", "C3", "C9")
HC = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci", "xhci": "qemu-xhci"}
XMS = {"msdos622": r"C:\DOS\HIMEM.SYS", "fd14": r"C:\FREEDOS\BIN\HIMEMX.EXE"}
EMM = {"msdos622": r"C:\DOS\EMM386.EXE", "fd14": r"C:\FREEDOS\BIN\JEMM386.EXE"}
POOL_FIGURES = re.compile(
    r"heap [0-9]+, of ([0-9]+), peak ([0-9]+),[^\r\n]* DMA pages [0-9]+, of ([0-9]+), peak ([0-9]+)")
DONE = "AUD-RUN-DONE"
# After the batch, the most an A1 run waits for the driver's next figures line.
POOL_WAIT_S = 40
STICK_WAV = r"D:\KNOWN.WAV"
BRIDGE = "USB Audio of WINUSB (sound bridge)"
CLASH = "WINUSB-compatible answer not given: another program answers"
WITHDRAW = "WINUSB-compatible answer withdrawn: another program now answers"
# Playback is registered before the MIDIStreaming port on this fixture.
MIDI_DEVICE = 1
MIDI_SECONDS = 5
SHORT = bytes.fromhex("90 3C 64")
LAST_SHORT = bytes.fromhex("B9 78 00")  # RDCUATST MIDI ends with All Sound Off.
MIDI_IN = bytes.fromhex("90 3C 64 90 40 64 80 3C 00 80 40 00 B0 07 64 C0 05 "
                        "E0 00 40 F0 7E 7F 09 01 F7 F8")
MIDI_PACKET = re.compile(r"uac: midi ([0-9a-fA-F]{2}(?: [0-9a-fA-F]{2}){3})")
MIDI_IN_LINE = re.compile(r"  ([0-9A-F]{2}(?: [0-9A-F]{2}){0,15})")
SYSEX_LENGTH = 300
SYSEX = b"\xf0\x7d" + bytes(i & 0x7f for i in range(1, SYSEX_LENGTH - 2)) + b"\xf7"
LIST_ROW = re.compile(r"^(\d+): .+ \[USB Audio\] [0-9A-F]{4}:[0-9A-F]{4}, \d+ Hz(.*)$", re.M)
NO_AUDIO = "No USB sound device is present."


def boot_lines(kind, hc, hc2, usbsb, nov86=False):
    ours = r"DEVICE=C:\RDCU\RDCUDOS.SYS /D"
    if kind.startswith("A"):
        ours += " /RTC"
    wa = r"DEVICE=C:\WA\WINAUDIO.SYS" + (" /USBSB" if usbsb else "") + (" /NOV86" if nov86 else "")
    if kind == "C1":
        return [ours, wa]
    if kind == "C0":
        return [r"DEVICE=C:\UW\USBWIN.SYS /USB /NO" + hc2.upper(), wa]
    if kind == "C9":
        return [r"DEVICE=C:\UW\USBWIN.SYS /USB /NO" + hc2.upper()]
    if kind in ("C2", "C3"):
        ours += " /NO" + hc.upper()
        usb = r"DEVICE=C:\UW\USBWIN.SYS /USB /NO" + hc2.upper()
        return [usb, ours] if kind == "C2" else [ours, usb]
    return [ours]


def refused(a):
    """The high-speed model's 125 us stream does not fit an xHCI grant."""
    return a.model == "uac" and a.hc == "xhci"


def api_code(name):
    """An error code from src/include/rdcuapi.h, as RDCUATST prints it."""
    text = (Path(__file__).resolve().parents[2] / "src/include/rdcuapi.h").read_text(encoding="ascii")
    return int(re.search(r"(?m)^#define\s+" + name + r"\s+([0-9]+)", text)[1])


def unmuted(a):
    # QEMU's usb-uac starts with its own mute on, as some devices do, and the
    # driver keeps a device's own mute: the run unmutes it as a user would.
    return a.model == "uac" and not refused(a)


REC_KEYS = 20
REC_STEP = ("REC", r"C:\RDCU\RDCUATST.EXE REC C:\RDCU\REC.WAV 6 0 48000")


def steps(kind, stick=False, refuse=False, unmute=False, hub=False):
    # A marker precedes each redirected command. PAUSE lets the host finish a
    # capture or a hotplug operation before the batch starts the next command.
    listing = ("LIST", r"C:\RDCU\RDCUATST.EXE")
    sb = ("SB", r"C:\WA\AUDTEST.EXE SB")
    if kind == "A1":
        play = ("PLAY", r"C:\RDCU\RDCUATST.EXE PLAY " + (STICK_WAV if stick else r"C:\RDCU\KNOWN.WAV"))
        tone = ("TONE", r"C:\RDCU\RDCUATST.EXE TONE 440")
        if refuse:
            # The driver's log after each start ties each refusal to its command.
            return (listing, tone, ("TLOG", r"C:\RDCU\RDCUATST.EXE LOG"),
                    play, ("PLOG", r"C:\RDCU\RDCUATST.EXE LOG"))
        if unmute:
            return (listing, ("UNMUTE", r"C:\RDCU\RDCUATST.EXE MIX 0 MUTE 0"), tone, play) + ((REC_STEP,) if hub else ())
        return (listing, tone, play)
    if kind == "A2":
        return (listing, ("LONG", r"C:\RDCU\RDCUATST.EXE TONE 440 0 20"),
                ("RETURN", listing[1]), ("REPLAY", r"C:\RDCU\RDCUATST.EXE TONE 440 0 2"))
    if kind == "A3":
        return (listing, ("MIDI", r"C:\RDCU\RDCUATST.EXE MIDI %d" % MIDI_DEVICE),
                ("SYSEX", r"C:\RDCU\RDCUMIDI.COM %d %d" % (MIDI_DEVICE, SYSEX_LENGTH)),
                ("MIDIIN", r"C:\RDCU\RDCUATST.EXE MIDIIN %d %d" % (MIDI_DEVICE, MIDI_SECONDS)))
    if kind == "C2":
        return (listing, ("LOG", r"C:\RDCU\RDCUATST.EXE LOG"))
    if kind == "C3":
        return (("HOLD", None), ("LOG", r"C:\RDCU\RDCUATST.EXE LOG"))
    # The Sound Blaster test, then a plain tone on WINAUDIO's first device (the bridge)
    # to tell a bridge fault from a fault of the emulation.
    if kind == "C9":
        # USBWIN's own sound path alone: no WINAUDIO and no ring in between.
        return (("UTONE", r"C:\UW\AUDTEST.EXE /USB TONE 440"),)
    if kind == "C1":
        # The driver's own list and log afterwards: they answer only without WINAUDIO's V86 monitor.
        return (sb, ("SBSCREEN", r"C:\WA\AUDTEST.EXE SB"), ("TONE", r"C:\WA\AUDTEST.EXE TONE 440"),
                listing, ("LOG", r"C:\RDCU\RDCUATST.EXE LOG"))
    return (sb, ("SBSCREEN", r"C:\WA\AUDTEST.EXE SB"), ("TONE", r"C:\WA\AUDTEST.EXE TONE 440"))


def boot_text(kind, system, hc, hc2, usbsb=False, mem="raw", nov86=False, stick=False, refuse=False,
              unmute=False, hub=False):
    shell, path = ((r"C:\COMMAND.COM C:\ /E:1024 /P", r"C:\DOS") if system == "msdos622"
                   else (r"C:\FREEDOS\BIN\COMMAND.COM C:\FREEDOS\BIN /E:1024 /P=C:\FDAUTO.BAT",
                         r"C:\FREEDOS\BIN"))
    config = ["DEVICE=" + XMS[system]]
    if mem == "vcpi":
        config += ["DEVICE=" + EMM[system] + " NOEMS", "DOS=HIGH,UMB"]
    else:
        config += ["DOS=HIGH"]
    config += ["FILES=30", "BUFFERS=20", "LASTDRIVE=Z", "SHELL=" + shell]
    config += boot_lines(kind, hc, hc2, usbsb, nov86)
    batch = ["@ECHO OFF", "PATH " + path, "C:", r"CD \RDCU"]
    if kind in ("C0", "C1"):
        batch += ["SET BLASTER=A220 I5 D1 H5 P330 T6"]
    for name, command in steps(kind, stick, refuse, unmute, hub):
        if name in ("PLAY", "RETURN", "HOLD"):
            batch += ["ECHO AUD-WAIT-" + name, "PAUSE > NUL"]
        if command is None:
            continue
        batch += ["ECHO AUD-STEP-" + name]
        batch += [command + ("" if name == "SBSCREEN" else " > " + name + ".TXT"), "IF ERRORLEVEL 1 GOTO E" + name,
                  "ECHO " + name + " OK>>STATUS.TXT", "GOTO D" + name,
                  ":E" + name, "ECHO " + name + " FAIL>>STATUS.TXT", ":D" + name]
    batch += ["ECHO " + DONE]
    return tuple("\r\n".join(lines) + "\r\n" for lines in (config, batch))


def sha(data):
    return hashlib.sha256(data).hexdigest()


def stage(a, host, disk, result):
    config, batch = boot_text(a.kind, a.system, a.hc, a.hc2, a.usbsb, a.mem, a.nov86, a.stick, refused(a),
                              unmuted(a), a.hub)
    system = host.SYSTEMS[a.system]
    files = {"/" + system["config"]: config.encode("ascii"),
             "/" + system["autoexec"]: batch.encode("ascii")}
    inputs = {"/RDCU/" + name: a.driver / name for name in ("RDCUDOS.SYS", "RDCUCORE.BIN")}
    if any(name in ("LIST", "LOG") for name, _ in steps(a.kind)):
        inputs["/RDCU/RDCUATST.EXE"] = a.driver / "RDCUATST.EXE"
    if a.kind in ("C0", "C1"):
        inputs.update({"/WA/" + name: a.third / "winaudio" / "DOS" / name
                       for name in ("WINAUDIO.SYS", "WINACORE.BIN", "AUDTEST.EXE")})
    if a.kind in ("C0", "C2", "C3", "C9"):
        inputs.update({"/UW/" + name: a.third / "usbwin" / "DOS" / name
                       for name in ("USBWIN.SYS", "USBWCORE.BIN")})
    if a.kind == "C9":
        inputs["/UW/AUDTEST.EXE"] = a.third / "usbwin" / "DOS" / "AUDTEST.EXE"
    if a.kind == "A1":
        wav = BytesIO()
        audwav.write_tone(wav, 697, 22050, 2)
        if a.stick:
            host.make_vol(str(disk.parent / "stick.img"), 32, False, {"KNOWN.WAV": wav.getvalue()}, "AUDSTICK")
        else:
            files["/RDCU/KNOWN.WAV"] = wav.getvalue()
    if a.kind == "A3":
        inputs["/RDCU/RDCUMIDI.COM"] = a.driver / "RDCUMIDI.COM"
    for guest, source in inputs.items():
        files[guest] = source.read_bytes()
        result["file_hashes"][guest] = sha(files[guest])
    base_files = [XMS[a.system], system["shell"].split()[0].split("=", 1)[1]]
    if a.mem == "vcpi":
        base_files.append(EMM[a.system])
    for name in base_files:
        guest = name[2:].replace("\\", "/")
        content = host.get_file(str(disk), guest)
        if content is None:
            raise ValueError("missing boot file in base: " + guest)
        result["file_hashes"][guest] = sha(content)
    dirs = [path for path in ("/WA", "/UW") if any(guest.startswith(path + "/") for guest in inputs)]
    host.put_files(str(disk), files, overlay_dirs=dirs)


def qemu_binary(a):
    return a.qemu_midi if a.kind == "A3" or a.model == "uac" else a.qemu


def qemu_command(a, run, disk):
    companion = a.kind in ("A1", "A3") and a.hc == "ehci" and a.model != "uac"
    machine = "pc,usb=off" + (",smm=off" if "xhci" in (a.hc, a.hc2) else "")
    cmd = [qemu_binary(a), "-machine", machine] + (["-accel", a.accel] if getattr(a, "accel", None) else []) + (["-global", "mc146818rtc.lost_tick_policy=" + a.lost_tick] if getattr(a, "lost_tick", None) else []) + (["-L", a.bios_dir] if getattr(a, "bios_dir", None) else []) + (["-icount", a.icount] if getattr(a, "icount", None) else []) + ["-cpu", a.cpu, "-m", "32", "-S", "-vga", "std", "-display", "none",
           "-net", "none", "-serial", "none", "-parallel", "none",
           "-drive", "file=%s,format=qcow2,if=ide,index=0" % disk,
           "-debugcon", "file:%s" % (run / "e9.log"),
           "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
           "-device", ("ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on"
                       if companion else HC[a.hc] + ",id=hc0" + (",x-split=on" if getattr(a, "hub", False) else ""))]
    if companion:
        for index in range(3):
            cmd += ["-device", "ich9-usb-uhci%d,masterbus=hc0.0,firstport=%d,addr=1d.%d,multifunction=on"
                    % (index + 1, 2 * index, index)]
    if a.kind in ("C0", "C2", "C3", "C9"):
        cmd += ["-device", HC[a.hc2] + ",id=hc1"]
    if a.kind == "A3":
        device = "usb-uac,uac=1,hs=off,midi=on,midiin=on,capture=off,debug=1"
    elif a.model == "uac":
        device = ("usb-uac,uac=1,hs=off,capture=on,ratemask=2" if getattr(a, "hub", False) else
                  "usb-uac,uac=2,hs=on,capture=off")
    else:
        device = "usb-audio"
    cmd += ["-audiodev", "wav,id=snd0,path=%s" % (run / "audio.wav"),
            "-device", device + ",id=probe,bus=hc0.0,port=%s,audiodev=snd0" % ("1.1" if getattr(a, "hub", False) else "1")]
    if getattr(a, "hub", False):
        cmd[cmd.index("-audiodev"):cmd.index("-audiodev")] = [
            "-device", "usb-hub,tt=single,id=hub,bus=hc0.0,port=1",
            "-device", "usb-kbd,usb_version=1,id=kbd,bus=hc0.0,port=1.2", "-device", "usb-mouse,usb_version=1,id=mouse,bus=hc0.0,port=1.3"]
    if getattr(a, "stick", False):
        cmd += ["-drive", "file=%s,format=raw,if=none,id=stick0" % (run / "stick.img"),
                "-device", "usb-storage,id=stick,drive=stick0,bus=hc0.0,port=2"]
    return cmd


def read_text(path):
    return path.read_bytes().decode("cp437") if path.exists() else ""


def file_size(path):
    return path.stat().st_size if path.exists() else 0


def observe(a, host, run, proc, result):
    events = result["seconds"]
    wav = run / "audio.wav"
    baseline_size = 0
    t0 = time.monotonic()
    q = host.Qmp(a.port)
    old = []
    try:
        q.cmd("cont")
        while proc.poll() is None and time.monotonic() - t0 < a.timeout:
            rows = host.screen_text(q, str(run / "screen.vga"))
            text = "\n".join(rows)
            now = round(time.monotonic() - t0, 3)
            if rows != old:
                with (run / "screen.txt").open("a", encoding="utf-8") as f:
                    f.write("[%.3f s]\n%s\n" % (now, text))
                old = rows
            if a.kind == "C3":
                if WITHDRAW in read_text(run / "e9.log"):
                    events.setdefault("withdrawal_seen", now)
                if "AUD-WAIT-HOLD" in rows:
                    events.setdefault("hold_wait", now)
                    if now - events["hold_wait"] >= 3 and "hold_release" not in events:
                        events["hold_release"] = now
                        q.keys("ret")
            if a.hub and "AUD-STEP-REC" in rows and DONE not in rows and time.monotonic() - t0 > events.setdefault("rec", now) + 1:
                if result.setdefault("keys", 0) < REC_KEYS:
                    q.keys("shift", hold_ms=60)
                    result["keys"] += 1
            if a.kind == "A1" and "AUD-WAIT-PLAY" in rows:
                if "play_wait" not in events:
                    events["play_wait"] = now
                if now - events["play_wait"] >= 1.5 and "play_release" not in events:
                    result["play_boundary_bytes"] = file_size(wav)
                    events["play_release"] = now
                    q.keys("ret")
            if a.kind == "A2":
                if "AUD-STEP-LONG" in rows and "tone_start" not in events:
                    events["tone_start"] = now
                    baseline_size = file_size(wav)
                if ("tone_start" in events and "removed" not in events and "AUD-WAIT-RETURN" not in rows
                        and file_size(wav) - baseline_size >= 8192 and now - events["tone_start"] < 15):
                    q.cmd("device_del", id="probe")
                    events["removed"] = now
                if "AUD-WAIT-RETURN" in rows:
                    events.setdefault("return_wait", now)
                    if "removed" in events and "reconnected" not in events:
                        if "probe" not in {entry["name"] for entry in q.cmd("qom-list", path="/machine/peripheral")}:
                            q.cmd("device_add", driver="usb-audio", id="probe", bus="hc0.0",
                                  port="1", audiodev="snd0")
                            events["reconnected"] = now
                    if ("reconnected" in events and "return_release" not in events
                            and now - events["reconnected"] >= 3):
                        events["return_release"] = now
                        q.keys("ret")
            if DONE in rows:
                if "done" not in events:
                    result["log_at_the_end"] = file_size(run / "e9.log")
                events.setdefault("done", now)
                # Let the emulation and the WAV backend drain the last buffers;
                # an A1 run also waits for a figures line after its starts.
                if now - events["done"] >= 2 and (a.kind != "A1" or now - events["done"] >= POOL_WAIT_S
                                                  or pool_after_start(read_text(run / "e9.log"))):
                    break
            time.sleep(0.1)
    finally:
        try:
            q.cmd("quit")
        except (EOFError, OSError, RuntimeError):
            pass
        finally:
            q.f.close()
            q.close()


def measure(a, run, result):
    path = run / "audio.wav"
    if a.kind in ("A3", "C2", "C3"):
        return
    audio = audwav.analyse(str(path))
    result["audio"] = audio
    checks = result["verdicts"]
    if a.kind == "A1":
        with wave.open(audwav._finalised(str(path)), "rb") as wav:
            # The QEMU WAV backend emits a 44-byte PCM header.
            frames = (result.get("play_boundary_bytes", 0) - 44) / (wav.getnchannels() * wav.getsampwidth())
        split = frames / audio["sample_rate"]
        tone = audwav.analyse(str(path), end=split)
        play = audwav.analyse(str(path), start=split)
        result["tone_audio"], result["play_audio"] = tone, play
        checks["tone_440"] = audwav.has_tone(tone, 440) and 1.5 <= tone["non_silent_seconds"] <= 2.6
        checks["played_697_wav"] = audwav.has_tone(play, 697) and 1.5 <= play["non_silent_seconds"] <= 2.6
        checks["wav_sample_rate"] = audio["sample_rate"] in (44100, 48000)
    elif a.kind == "A2":
        checks["tone_captured"] = audwav.has_tone(audio, 440)
    elif a.kind == "C9":
        checks["usbwin_tone_440"] = audwav.has_tone(audio, 440)
    else:
        # AUDTEST SB's 11025 Hz DMA test repeats a 16-sample waveform.
        checks["sb_dma_tone"] = audwav.has_tone(audio, 11025 / 16, tolerance=12)
        checks["bridge_tone_440"] = audwav.has_tone(audio, 440)


def midi_checks(log):
    packets = []
    for line in log.splitlines():
        if line.startswith("uac: midi ") and not line.startswith("uac: midi in sent "):
            match = MIDI_PACKET.fullmatch(line)
            packets.append(bytes.fromhex(match[1]) if match else b"")

    # USB MIDI 1.0 section 4, tables 4-1 and 4-2. Check the cable and CIN
    # before taking the bytes. The SysEx must follow the demo's last short
    # message with every continuation and the terminating event in order.
    chunks, remainder = divmod(len(SYSEX) - 1, 3)
    end_size = remainder + 1
    headers = [LAST_SHORT[0] >> 4] + [4] * chunks + [4 + end_size]
    sizes = [3] * (chunks + 1) + [end_size]
    tail = packets[-len(headers):]
    valid = [packet[0] if packet else None for packet in tail] == headers
    stream = b"".join(packet[1:1 + size] for packet, size in zip(tail, sizes))
    return {"short_message": bytes([SHORT[0] >> 4]) + SHORT in packets,
            "system_exclusive": valid and stream == LAST_SHORT + SYSEX}


def midi_input_matches(output):
    header = "MIDI input of device %d for %d s:" % (MIDI_DEVICE, MIDI_SECONDS)
    lines = output.splitlines()
    if len(lines) < 3 or lines[0] != header:
        return False
    count = re.fullmatch(r"(\d+) bytes received", lines[-1])
    data = bytearray()
    for line in lines[1:-1]:
        match = MIDI_IN_LINE.fullmatch(line)
        if not match:
            return False
        data.extend(bytes.fromhex(match[1]))
    # The read window can close during the last repetition.
    repeats, remainder = divmod(len(data), len(MIDI_IN))
    return (count is not None and int(count[1]) == len(data) and repeats > 0
            and data == MIDI_IN * repeats + MIDI_IN[:remainder])


def pool_after_start(e9):
    # The pool figures logged after the last sound start ended or was
    # refused, so that its peaks hold every start of the run: the driver also
    # logs them at the end of its boot wait and between starts, and its peaks
    # only grow.
    last = max((m.end() for pattern in (ADMISSION_FIGURES, LATENESS_FIGURES) for m in pattern.finditer(e9)),
               default=None)
    return [] if last is None else POOL_FIGURES.findall(e9, last)


def judge(a, run, result, files):
    checks = result["verdicts"]
    times = result["seconds"]
    status = files.get("STATUS", "").splitlines()
    e9 = read_text(run / "e9.log")
    checks["batch_finished"] = "done" in times
    for name, command in steps(a.kind, a.stick, refused(a), unmuted(a), a.hub):
        if command is None or (a.kind == "C1" and name in ("LIST", "LOG")):
            continue
        want = "FAIL" if name == "LONG" or (refused(a) and name in ("TONE", "PLAY")) else "OK"
        checks["exit_" + name.lower()] = (
            [line.strip() for line in status if line.startswith(name + " ")] == [name + " " + want])
    found = LIST_ROW.findall(files.get("LIST", ""))
    if a.kind == "A1":
        checks["usb_audio_listed"] = any(", play" in caps and ", REMOVED" not in caps for _, caps in found)
        if a.hub:
            counts = re.findall(r"hid: ([0-9]+) keyboard\(s\), ([0-9]+) pointer\(s\); key events ([0-9]+) down, ([0-9]+) up", e9)
            result["hid"] = counts[-1:]
            checks["keyboard_and_mouse"] = bool(counts) and counts[-1][:2] == ("1", "1")
            # behind the hub's translator, as the sound device is
            checks["hub_devices_full_speed"] = len(re.findall(r"(?m)^dos: screen: .* on EHCI port 1\.[123], full speed", e9)) == 3
            checks["every_key_counted"] = bool(counts) and counts[-1][2:] == (str(REC_KEYS + 1),) * 2     # and the Enter of the PAUSE
            # a figures line written while it recorded has most of them: not all given afterwards
            during = re.findall(r"key events ([0-9]+) down", e9[:result.get("log_at_the_end", 0)])
            result["keys_while_recording"] = during[-1:]
            checks["keys_come_while_it_records"] = bool(during) and int(during[-1]) > REC_KEYS // 4
            checks["no_refused_pipe"] = "no periodic bandwidth" not in e9
            rec = run / "rec.wav"
            result["recorded"] = audwav.analyse(str(rec)) if rec.exists() else None
            checks["recorded"] = rec.exists() and result["recorded"]["non_silent_seconds"] >= 5
        else:
            result["recording"] = "Skipped: this fixture has no configured USB audio input."
        # The refusal line belongs to a start the admission refused: present then, absent after a start that ran.
        lines = ADMISSION_FIGURES.findall(e9)
        # TONE and PLAY each open the idle direction once, and a refused start logs one line.
        checks["admission_figures"] = (len(lines) == 2 and all("(queue growth)" in line for line in lines)
                                       if refused(a) else not lines)
        figures = pool_after_start(e9)
        if figures:
            result["pool"] = dict(zip(("heap", "heap_peak", "dma_pages", "dma_peak"), map(int, figures[-1])))
        checks["pool_figures"] = bool(figures)
        if refused(a):
            code = api_code("RDCU_E_XFERTIMEOUT")
            for name, log, before in (("TONE", "TLOG", 0), ("PLAY", "PLOG", 1)):
                ended = re.search(r"(?m)^RDCUATST: \w+: [^\r\n]* \(([0-9]+)\)\r?$", files.get(name, ""))
                # The start's own refusal: its code, and one more refusal line in the log after it.
                checks["refused_" + name.lower()] = (
                    ended is not None and int(ended[1]) == code
                    and len(ADMISSION_FIGURES.findall(files.get(log, ""))) == before + 1)
            return
        checks["lateness_figures"] = bool(LATENESS_FIGURES.search(e9))
        if a.hc == "xhci":
            checks["xhci_interrupt_rate"] = bool(re.search(r"(?im)^.*xhci.*(?:irq|interrupt).*(?:rate|/s|Hz)", e9))
    if a.kind == "A2":
        checks["removed_during_tone"] = ("removed" in times and "return_wait" in times
                                         and 0 <= times["return_wait"] - times["removed"] <= 8)
        checks["unplug_error"] = bool(re.search(r"(?im)^RDCUATST: tone: no device \(2\)\s*$", files.get("LONG", "")))
        checks["reconnected"] = "return_release" in times
        after = LIST_ROW.findall(files.get("RETURN", ""))
        checks["same_device_number"] = (len(found) == len(after) == 1 and found == after
                                        and ", REMOVED" not in after[0][1])
    if a.kind == "A3":
        listing = files.get("LIST", "")
        checks["usb_midi_listed"] = bool(re.search(
            r"(?m)^%d: .* \[USB Audio\] .*?, MIDI out\r?\n   MIDI in\r?$" % MIDI_DEVICE, listing))
        checks.update(midi_checks(read_text(run / "qemu.stderr.txt")))
        checks["midi_input_sequence"] = midi_input_matches(files.get("MIDIIN", ""))
    if a.kind in ("C0", "C1"):
        screen = (run / "screen.txt").read_text(encoding="utf-8")
        checks["bridge_start_message"] = BRIDGE in screen and "WINAUDIO" in screen
        checks["sb_test"] = "Sound Blaster emulation works." in files.get("SB", "")
        checks["sb_test_on_screen"] = "Sound Blaster emulation works." in screen
    if a.kind == "C2":
        checks["compat_answer_not_given"] = CLASH in e9
        # The line is logged at the first pass, after the batch's own calls, so the E9 log holds it
        # and the services are shown by the two answered calls.
        checks["own_services"] = NO_AUDIO in files.get("LIST", "") and "dos: log:" in files.get("LOG", "")
    if a.kind == "C3":
        checks["compat_answer_withdrawn"] = WITHDRAW in e9 and WITHDRAW in files.get("LOG", "")
        checks["withdrawn_after_the_wait"] = (
            "withdrawal_seen" in times and "hold_release" in times
            and times["withdrawal_seen"] <= times["hold_release"] + 1)
    measure(a, run, result)


def run_leg(a):
    import hostrun as host

    qemu = qemu_binary(a)
    run = Path(host.fresh_run_dir(str(a.run), [a.base, a.driver, a.third, qemu]))
    e9 = run / "e9.log"
    screen = run / "screen.txt"
    disk = run / "dos.qcow2"
    result = dict(kind=a.kind, system=a.system, hc=a.hc, hc2=a.hc2, usbsb=a.usbsb, model=a.model, stick=a.stick,
                  verdicts={}, file_hashes={}, seconds={}, class_commit=None, errors=[])
    try:
        screen.touch()
        commit = next((a.driver / name for name in ("class.commit.built", "class.commit")
                       if (a.driver / name).is_file()), None)
        if commit:
            result["class_commit"] = commit.read_bytes().decode("ascii")
        result["verdicts"]["class_commit_recorded"] = bool(
            re.search(r"(?m)^[0-9a-fA-F]{40}\s*$", result["class_commit"] or ""))
        if qemu == a.qemu_midi:
            result["file_hashes"]["qemu-system-x86_64.exe"] = sha(Path(qemu).read_bytes())
        host.make_disk(str(a.base), str(disk), qemu)
        stage(a, host, disk, result)
        cmd = qemu_command(a, run, disk)
        result["qemu_command"] = cmd
        with (run / "qemu.out.txt").open("wb") as output, (run / "qemu.stderr.txt").open("wb") as errors:
            proc = subprocess.Popen(cmd, stdout=output, stderr=errors)
            try:
                observe(a, host, run, proc, result)
            finally:
                try:
                    result["qemu_exit"] = proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    result["qemu_exit"] = proc.wait(timeout=10)
        result["verdicts"]["qemu_clean_exit"] = result["qemu_exit"] == 0
        files = {}
        for name in [name for name, _ in steps(a.kind, a.stick, refused(a), unmuted(a), a.hub)] + ["STATUS"]:
            content = host.get_file(str(disk), "/RDCU/" + name + ".TXT")
            if content is not None:
                (run / (name + ".TXT")).write_bytes(content)
                files[name] = content.decode("cp437")
        content = host.get_file(str(disk), "/RDCU/REC.WAV") if a.hub else None
        if content is not None:
            (run / "rec.wav").write_bytes(content)
        judge(a, run, result, files)
    except Exception as error:
        result["errors"].append(str(error))
        result["verdicts"]["rig_completed"] = False
    else:
        result["verdicts"]["rig_completed"] = True
    finally:
        e9.touch(exist_ok=True)
        wav = run / "audio.wav"
        if not wav.exists():
            # Keep a valid empty audio artifact for MIDI-only and startup-failure runs.
            audwav.write_tone(str(wav), 440, 48000, 0)
            result["audio_capture"] = "Empty WAV placeholder. No audio capture was produced."
        (run / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="ascii")
    bad = [name for name, passed in result["verdicts"].items() if not passed]
    print("Failed verdicts: " + ", ".join(bad) if bad else "All verdicts passed")
    return int(bool(bad))


def self_test(run, nasm):
    from types import SimpleNamespace

    audwav.self_test()
    if run is not None:
        import rdcukit

        repo = Path(__file__).resolve().parents[2]
        sender = run / "RDCUMIDI.COM"
        subprocess.run([nasm or rdcukit.nasm(), "-f", "bin", "-I", (repo / "src/include").as_posix() + "/",
                        "-o", str(sender), str(repo / "tests/dos-host/rdcumidi.asm")], check=True)
        assert sender.stat().st_size > 1024, "sender must include its 1024-byte message buffer"

    assert len(SYSEX) == 300 and SYSEX[:4] == b"\xf0\x7d\x01\x02" and SYSEX[-1] == 0xf7
    assert SYSEX[128:131] == b"\x7f\x00\x01"
    def packet_log(packets):
        return "\n".join("uac: midi " + packet.hex(" ") for packet in packets)

    short = bytes.fromhex("09 90 3C 64")
    last_short = bytes.fromhex("0B B9 78 00")
    events = [bytes.fromhex("0C C0 00 00"), short, last_short]
    events += [b"\x04" + SYSEX[i:i + 3] for i in range(0, 297, 3)]
    events += [b"\x07" + SYSEX[-3:]]
    assert midi_checks(packet_log(events) + "\nuac: midi in sent 1\n") == {
        "short_message": True, "system_exclusive": True}
    bad_events = (
        events[:-1],
        events[:50] + events[51:],
        events[:50] + events[50:52][::-1] + events[52:],
        events[:50] + events[50:51] + events[50:],
        events[:3] + [bytes.fromhex("14 F0 7D 01")] + events[4:],
        events[:-1] + [b"\x04" + SYSEX[-3:]],
        events[:3] + [short] + events[3:],
        events[:2] + events[3:],
    )
    for bad in bad_events:
        assert midi_checks(packet_log(bad)) == {"short_message": True, "system_exclusive": False}
    assert not midi_checks(packet_log([bytes.fromhex("19 90 3C 64")] + events[2:]))["short_message"]
    assert midi_checks("") == {"short_message": False, "system_exclusive": False}

    header = "MIDI input of device 1 for 5 s:\r\n"
    sequence = ("  90 3C 64\r\n  90 40 64\r\n  80 3C 00\r\n  80 40 00\r\n"
                "  B0 07 64\r\n  C0 05\r\n  E0 00 40\r\n  F0 7E 7F 09 01\r\n  F7\r\n  F8\r\n")
    assert midi_input_matches(header + sequence + "27 bytes received\r\n")
    assert midi_input_matches(header + sequence * 2 + "  90 3C\r\n56 bytes received\r\n")
    assert not midi_input_matches(header + "0 bytes received\r\n")
    assert not midi_input_matches(header + sequence + "26 bytes received\r\n")
    assert not midi_input_matches(header + sequence.replace("90 40 64", "90 41 64") + "27 bytes received\r\n")
    assert not midi_input_matches(header + sequence.replace("  F7", "  F6") + "27 bytes received\r\n")
    assert not midi_input_matches(header + sequence + "  80\r\n28 bytes received\r\n")

    refusal = ("dos: USB audio start refused (timing headroom). Queue 128 ms, "
               "restart lead 8 ms, refill 2 ms, service lateness 118 ms (measured).")
    timing = ("dos: USB audio closed. Engine pass 20 ticks, maximum 22 ticks. "
              "Service lateness 1 ms, maximum 3 ms.")
    assert ADMISSION_FIGURES.search(refusal + "\n")
    assert LATENESS_FIGURES.search(timing + "\n")
    assert LATENESS_FIGURES.search(timing.replace("closed", "over budget") + "\n")
    assert not LATENESS_FIGURES.search(refusal + "\n")
    assert not ADMISSION_FIGURES.search(refusal.replace("118 ms", "118 ticks") + "\n")
    assert not LATENESS_FIGURES.search(timing.replace("22 ticks", "22 ms") + "\n")

    figures = ("dos: figures every 128 passes: lock depth 1, heap 5, of 1572864, peak 595648, "
               "allocations 67, frees 2, DMA pages 45, of 576, peak 109, reused 0")
    assert POOL_FIGURES.findall(figures) == [("1572864", "595648", "576", "109")]
    boot = figures.replace("every 128 passes", "after the boot wait")
    assert pool_after_start(boot + "\n") == []
    assert pool_after_start(boot + "\n" + timing + "\n") == []
    assert pool_after_start(boot + "\n" + timing + "\n" + figures + "\n") == [("1572864", "595648", "576", "109")]
    assert pool_after_start(refusal + "\n" + figures + "\n") == [("1572864", "595648", "576", "109")]
    assert pool_after_start(timing + "\n" + figures + "\n" + timing + "\n") == []
    assert api_code("RDCU_E_XFERTIMEOUT") == 12
    _, batch = boot_text("A1", "fd14", "xhci", None, refuse=True)
    assert [line.split(" > ")[1] for line in batch.splitlines() if line.startswith("C:\\RDCU")] == [
        "LIST.TXT", "TONE.TXT", "TLOG.TXT", "PLAY.TXT", "PLOG.TXT"]
    _, unmuting = boot_text("A1", "msdos622", "ehci", None, unmute=True)
    assert [line.split(" > ")[1] for line in unmuting.splitlines() if line.startswith("C:\\RDCU")] == [
        "LIST.TXT", "UNMUTE.TXT", "TONE.TXT", "PLAY.TXT"]
    assert "C:\\RDCU\\RDCUATST.EXE MIX 0 MUTE 0 > UNMUTE.TXT" in unmuting
    _, batch = boot_text("A1", "fd14", "uhci", None, stick=True)
    assert r"RDCUATST.EXE PLAY D:\KNOWN.WAV > PLAY.TXT" in batch

    args = SimpleNamespace(kind="A1", hc="ehci", hc2=None, qemu="stock", qemu_midi="alternate",
                           model=None, cpu="pentium", port=4465)
    cmd = qemu_command(args, Path("run"), Path("disk"))
    devices = [cmd[i + 1] for i, arg in enumerate(cmd) if arg == "-device"]
    assert devices == [
        "ich9-usb-ehci1,id=hc0,addr=1d.7,multifunction=on",
        "ich9-usb-uhci1,masterbus=hc0.0,firstport=0,addr=1d.0,multifunction=on",
        "ich9-usb-uhci2,masterbus=hc0.0,firstport=2,addr=1d.1,multifunction=on",
        "ich9-usb-uhci3,masterbus=hc0.0,firstport=4,addr=1d.2,multifunction=on",
        "usb-audio,id=probe,bus=hc0.0,port=1,audiodev=snd0",
    ]
    assert cmd[0] == "stock"
    args.model = "uac"
    cmd = qemu_command(args, Path("run"), Path("disk"))
    assert cmd[0] == "alternate"
    assert [cmd[i + 1] for i, arg in enumerate(cmd) if arg == "-device"] == [
        "usb-ehci,id=hc0", "usb-uac,uac=2,hs=on,capture=off,id=probe,bus=hc0.0,port=1,audiodev=snd0"]
    assert cmd[cmd.index("-audiodev") + 1] == "wav,id=snd0,path=%s" % (Path("run") / "audio.wav")
    args.stick = True
    cmd = qemu_command(args, Path("run"), Path("disk"))
    assert cmd[-1] == "usb-storage,id=stick,drive=stick0,bus=hc0.0,port=2"
    args.stick = False
    assert not refused(args)
    args.hc = "xhci"
    assert refused(args)
    args.model = None
    args.kind, args.hc = "A3", "uhci"
    cmd = qemu_command(args, Path("run"), Path("disk"))
    assert cmd[0] == "alternate"
    assert [cmd[i + 1] for i, arg in enumerate(cmd) if arg == "-device"] == [
        "piix3-usb-uhci,id=hc0",
        "usb-uac,uac=1,hs=off,midi=on,midiin=on,capture=off,debug=1,id=probe,bus=hc0.0,port=1,audiodev=snd0"]
    args.kind = "A1"
    args.hc = "xhci"
    cmd = qemu_command(args, Path("run"), Path("disk"))
    assert [cmd[i + 1] for i, arg in enumerate(cmd) if arg == "-device"] == [
        "qemu-xhci,id=hc0", devices[-1]]

    ours = r"DEVICE=C:\RDCU\RDCUDOS.SYS /D"
    wa = r"DEVICE=C:\WA\WINAUDIO.SYS"
    usb = r"DEVICE=C:\UW\USBWIN.SYS /USB /NOEHCI"
    expected_devices = {
        "A1": [ours + " /RTC"], "A2": [ours + " /RTC"], "A3": [ours + " /RTC"],
        "C0": [r"DEVICE=C:\UW\USBWIN.SYS /USB /NOEHCI", wa],
        "C9": [r"DEVICE=C:\UW\USBWIN.SYS /USB /NOEHCI"],
        "C1": [ours, wa], "C2": [usb, ours + " /NOUHCI"],
        "C3": [ours + " /NOUHCI", usb],
    }
    at = r"C:\RDCU\RDCUATST.EXE"
    sb = r"C:\WA\AUDTEST.EXE SB > SB.TXT"
    tone = r"C:\WA\AUDTEST.EXE TONE 440 > TONE.TXT"
    expected_commands = {
        "A1": [at + " > LIST.TXT", at + " TONE 440 > TONE.TXT",
               at + r" PLAY C:\RDCU\KNOWN.WAV > PLAY.TXT"],
        "A2": [at + " > LIST.TXT", at + " TONE 440 0 20 > LONG.TXT",
               at + " > RETURN.TXT", at + " TONE 440 0 2 > REPLAY.TXT"],
        "A3": [at + " > LIST.TXT", at + " MIDI 1 > MIDI.TXT",
               r"C:\RDCU\RDCUMIDI.COM 1 300 > SYSEX.TXT", at + " MIDIIN 1 5 > MIDIIN.TXT"],
        "C0": [sb, r"C:\WA\AUDTEST.EXE SB", tone], "C9": [r"C:\UW\AUDTEST.EXE /USB TONE 440 > UTONE.TXT"], "C1": [sb, r"C:\WA\AUDTEST.EXE SB", tone, at + " > LIST.TXT", at + " LOG > LOG.TXT"],
        "C2": [at + " > LIST.TXT", at + " LOG > LOG.TXT"], "C3": [at + " LOG > LOG.TXT"],
    }
    for system, xms in (("msdos622", r"DEVICE=C:\DOS\HIMEM.SYS"),
                        ("fd14", r"DEVICE=C:\FREEDOS\BIN\HIMEMX.EXE")):
        for kind in KINDS:
            config, batch = boot_text(kind, system, "uhci", "ehci")
            assert [line for line in config.splitlines() if line.startswith("DEVICE=")] == [
                xms, *expected_devices[kind]]
            assert [line for line in batch.splitlines() if line.startswith("C:\\")] == expected_commands[kind]
            assert batch.splitlines()[-1] == "ECHO AUD-RUN-DONE"
            assert ("SET BLASTER=A220 I5 D1 H5 P330 T6\r\n" in batch) == (kind in ("C0", "C1"))
            assert ("ECHO AUD-WAIT-PLAY\r\nPAUSE > NUL\r\n" in batch) == (kind == "A1")
            assert ("ECHO AUD-WAIT-RETURN\r\nPAUSE > NUL\r\n" in batch) == (kind == "A2")
            assert ("ECHO AUD-WAIT-HOLD\r\nPAUSE > NUL\r\n" in batch) == (kind == "C3")
            assert all("\n" not in data.replace("\r\n", "") for data in (config, batch))
        config, _ = boot_text("C1", system, "uhci", None, usbsb=True)
        assert config.endswith(wa + " /USBSB\r\n")
    print("audrun self-test passed")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--kind", choices=KINDS)
    parser.add_argument("--system", choices=tuple(XMS))
    parser.add_argument("--hc", choices=tuple(HC), default="uhci")
    parser.add_argument("--hc2", choices=tuple(HC))
    parser.add_argument("--base", type=Path)
    parser.add_argument("--driver", type=Path)
    parser.add_argument("--third", type=Path)
    parser.add_argument("--run", type=Path)
    parser.add_argument("--nasm", help="assembler for --self-test with --run")
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--qemu-midi", metavar="PATH")
    parser.add_argument("--model", choices=("uac",))
    parser.add_argument("--port", type=int, default=4465)
    parser.add_argument("--cpu", default="pentium")
    parser.add_argument("--icount", help="QEMU -icount value: the guest's clock follows its instruction count")
    parser.add_argument("--nov86", action="store_true", help="C0 and C1 with WINAUDIO.SYS /NOV86 (no V86 monitor)")
    parser.add_argument("--bios-dir", help="QEMU -L folder holding the BIOS files, for a build that lacks its own")
    parser.add_argument("--lost-tick", choices=("discard", "slew"), help="the RTC's policy for periodic ticks the host timer missed")
    parser.add_argument("--accel", help="QEMU -accel value, for example whpx; the default is the emulator")
    parser.add_argument("--mem", choices=("raw", "vcpi"), default="raw")
    parser.add_argument("--usbsb", action="store_true", help="C1 with WINAUDIO.SYS /USBSB")
    parser.add_argument("--stick", action="store_true", help="A1 with its WAV on a USB stick")
    parser.add_argument("--hub", action="store_true", help="A1 with the device, a keyboard and a mouse behind a USB 2.0 hub")
    parser.add_argument("--timeout", type=int, default=120)
    a = parser.parse_args()
    if a.self_test:
        return self_test(a.run, a.nasm)
    if not all((a.kind, a.system, a.base, a.driver, a.run)):
        parser.error("--kind, --system, --base, --driver and --run are required")
    if a.kind.startswith("C") and (a.third is None or a.mem != "raw"):
        parser.error("C legs require --third and --mem raw for WINAUDIO's built-in monitor")
    if a.usbsb and a.kind != "C1":
        parser.error("--usbsb applies to C1")
    if a.kind in ("C0", "C2", "C3", "C9"):
        a.hc2 = a.hc2 or ("ehci" if a.hc != "ehci" else "uhci")
        if a.hc == a.hc2:
            parser.error("the controller types must differ in C0, C2 and C3")
    elif a.hc2:
        parser.error("--hc2 applies to C2 and C3")
    if a.model == "uac" and (a.kind != "A1" or a.hc not in ("ehci", "xhci")):
        parser.error("--model uac requires --kind A1 and --hc ehci or xhci")
    if a.hub and (a.kind != "A1" or a.hc != "ehci" or a.model != "uac"):
        parser.error("--hub requires --kind A1, --hc ehci and --model uac")
    if a.stick and (a.kind != "A1" or refused(a)):
        parser.error("--stick applies to A1 on a controller that plays the device")
    if (a.kind == "A3" or a.model == "uac") and not a.qemu_midi:
        parser.error("--qemu-midi is required for A3 and --model uac")
    return run_leg(a)


if __name__ == "__main__":
    raise SystemExit(main())
