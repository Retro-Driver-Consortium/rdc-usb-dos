"""Run the COMM timing leg on an overlay using the DOS guest helpers."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import time

import dosvm
import hostrun
import timsum

BASES = {
    "30rm": ("c392e6ff735373b9462fb5fac9d512bfd1648b2346b14c92c2bb77a897ae180b", "/R"),
    "30sm": ("c392e6ff735373b9462fb5fac9d512bfd1648b2346b14c92c2bb77a897ae180b", "/S"),
    "31sm": ("fbd528a8c7d89f527bb859485d2034537adf94c2aae84db0cc5256a7b907a869", "/S"),
}
DOS_START = "RDCUTIM-DOS-START"
DOS_DONE = "RDCUTIM-DOS-DONE"
WIN_START = "RDCUTIM-WIN-START"
DONE = "RDCUTIM-DONE"
FAILED = "RDCUTIM-DOS-FAILED"


def set_shell(data):
    text = data.decode("ascii")
    boot = re.search(r"(?ims)^\[boot\][ \t]*\r?\n(.*?)(?=^\[|\Z)", text)
    if boot is None:
        raise ValueError("SYSTEM.INI lacks [boot]")
    section, count = re.subn(r"(?im)^shell[ \t]*=[^\r\n]*",
                             lambda _: r"shell=C:\RDCU\RDCUTIM.EXE", boot[1])
    if count != 1:
        raise ValueError("SYSTEM.INI needs one [boot] shell entry")
    return (text[:boot.start(1)] + section + text[boot.end(1):]).encode("ascii")


def announce(marker):
    return [
        fr"ECHO {marker}>>C:\RDCU\STAGES.TXT",
        f"ECHO {marker}>COM1",
        f"ECHO {marker}",
    ]


def batch(launch):
    lines = [
        "@ECHO OFF", r"SET TEMP=C:\RDCU", r"VER > C:\RDCU\DOSVER.TXT",
        *announce(DOS_START), r"C:\RDCU\RDCUPT17.EXE /KEEP",
        "IF ERRORLEVEL 1 GOTO FAIL", *announce(DOS_DONE), r"CD \WINDOWS",
        *announce(WIN_START), f"WIN {launch}", *announce(DONE),
        "GOTO END", ":FAIL", *announce(FAILED), ":END", "PAUSE",
    ]
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def stage(args, disk, launch):
    hostrun.make_disk(str(args.base), str(disk), str(args.qemu))
    ini = hostrun.get_file(str(disk), "/WINDOWS/SYSTEM.INI")
    hostrun.put_files(str(disk), {
        "/RDCU/RDCUPT17.EXE": (args.stage / "RDCUPT17.EXE").read_bytes(),
        "/RDCU/RDCUTIM.EXE": (args.stage / "RDCUTIM.EXE").read_bytes(),
        "/RDCU/PT17.TXT": b"",
        "/RDCU/WINTIM.TXT": b"",
        "/RDCU/DOSVER.TXT": b"",
        "/CONFIG.SYS": hostrun.config_sys("msdos622", "xms", driver=False).encode("ascii"),
        "/RDCU/STAGES.TXT": b"",
        "/AUTOEXEC.BAT": batch(launch),
        "/WINDOWS/SYSTEM.INI": set_shell(ini),
    })


def tail(path, size=4096):
    if not path.is_file():
        return ""
    with path.open("rb") as source:
        source.seek(max(0, path.stat().st_size - size))
        return source.read(size).decode("ascii", "backslashreplace").strip()


def markers(output):
    return {line.strip() for line in output.splitlines()}


def terminal_marker(output):
    seen = markers(output)
    if FAILED in seen:
        return FAILED
    if DONE in seen:
        return DONE
    return None


def stalled_stage(output, win):
    seen = markers(output)
    if FAILED in seen:
        return f"DOS printer probe failed before {DOS_DONE}"
    if DOS_START not in seen:
        return f"DOS startup before {DOS_START}"
    if DOS_DONE not in seen:
        return f"DOS printer probe before {DOS_DONE}"
    if WIN_START not in seen:
        return f"DOS launch sequence before {WIN_START}"
    rows = win.splitlines()
    if not rows or not rows[0].startswith("P 1 "):
        return "Windows startup or probe initialization before the WINTIM.TXT header"
    if rows[-1] != "END":
        return f"Windows probe before WINTIM.TXT END (last row: {rows[-1]})"
    return f"Windows shutdown or DOS return before {DONE}"


def guest_command(args, disk):
    # Windows 3.0 standard mode reset locally with 32 MB. Keep the Pentium for TSC.
    memory = 16 if args.mode == "30sm" else 32
    cmd = dosvm.qemu_command(str(disk), args.port, mem=memory,
                            serial=str(args.run / "serial.log"), extra=(
        "-accel", "tcg", "-icount", "shift=7,sleep=off",
        "-parallel", f"file:{args.run / 'parallel.bin'}",
        "-no-reboot", "-d", "cpu_reset,guest_errors", "-D", str(args.run / "debug.log"),
    ))
    cmd[0] = str(args.qemu)
    cmd[cmd.index("-drive") + 1] = f"file={disk},format=qcow2,if=ide,index=0"
    return cmd


def guest(args, disk):
    cmd = guest_command(args, disk)
    (args.run / "qemu.cmd.txt").write_text(subprocess.list2cmdline(cmd) + "\n", encoding="ascii")
    with (args.run / "qemu.log").open("wb") as out:
        process = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT,
                                   stdin=subprocess.DEVNULL,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        qmp = None
        try:
            qmp = dosvm.Qmp(args.port)
            qmp.s.settimeout(10)
            screen = dosvm.Screen(qmp, str(args.run / "vga.bin"))
            deadline = time.monotonic() + 600
            try:
                while time.monotonic() < deadline and process.poll() is None:
                    current = "\n".join(screen.poll())
                    terminal = terminal_marker(tail(args.run / "serial.log") + "\n" + current)
                    if terminal == DONE:
                        return
                    if terminal == FAILED:
                        raise RuntimeError("DOS probe returned an error")
                    time.sleep(1)
                code = process.poll()
                if code is None:
                    raise RuntimeError("guest timed out")
                raise RuntimeError(f"QEMU exited with status {code}")
            finally:
                (args.run / "screen.txt").write_text("\n".join(screen.seen), encoding="utf-8")
                if process.poll() is None:
                    try:
                        qmp.shot(str(args.run / "last.png"))
                    except (OSError, RuntimeError) as exc:
                        print(f"screendump unavailable: {exc}")
        finally:
            try:
                if qmp is not None:
                    qmp.cmd("quit")
            except (OSError, RuntimeError):
                pass
            finally:
                if qmp is not None:
                    qmp.close()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", required=True, choices=BASES)
    for name in ("stage", "base", "run", "qemu"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--check-inputs", action="store_true")
    args = parser.parse_args()
    digest, launch = BASES[args.mode]
    for path in (args.qemu, args.qemu.with_name("qemu-img.exe"), args.base,
                 args.stage / "RDCUPT17.EXE", args.stage / "RDCUTIM.EXE"):
        if not path.is_file():
            raise FileNotFoundError(path)
    with args.base.open("rb") as base:
        if hashlib.file_digest(base, "sha256").hexdigest() != digest:
            raise ValueError("base image hash differs from the COMM fixture")
    if args.check_inputs:
        return 0

    args.run.mkdir(parents=True)
    disk = args.run / "timing.qcow2"
    stage(args, disk, launch)
    error = None
    try:
        guest(args, disk)
    except (OSError, RuntimeError, ValueError) as exc:
        error = exc
    for name in ("DOSVER.TXT", "PT17.TXT", "WINTIM.TXT", "STAGES.TXT"):
        try:
            data = hostrun.get_file(str(disk), f"/RDCU/{name}")
            if data is not None:
                (args.run / name).write_bytes(data)
        except (OSError, RuntimeError, ValueError) as exc:
            if error is None:
                raise
            print(f"Could not extract {name}: {exc}")
    if error:
        serial = tail(args.run / "serial.log")
        screen = tail(args.run / "screen.txt")
        stages = tail(args.run / "STAGES.TXT") + "\n" + serial + "\n" + screen
        stalled = stalled_stage(stages, tail(args.run / "WINTIM.TXT", size=65536))
        for name in ("serial.log", "debug.log", "qemu.log", "screen.txt"):
            print(f"Last {name}:\n{tail(args.run / name) or '(empty or unavailable)'}")
        if (args.run / "last.png").is_file():
            print(f"Last VGA image: {args.run / 'last.png'}")
        raise RuntimeError(f"{error}: {stalled}") from error
    version = (args.run / "DOSVER.TXT").read_text(encoding="ascii").strip()
    if "MS-DOS Version 6.22" not in version:
        raise ValueError(f"unexpected DOS version {version}")
    print(version)
    dos = timsum.dos_summary((args.run / "PT17.TXT").read_text(encoding="ascii"))
    win = timsum.win_summary((args.run / "WINTIM.TXT").read_text(encoding="ascii"), args.mode)
    print("DOS LPT1")
    print("\n".join(dos))
    print("\nWindows LPT1", args.mode)
    print("\n".join(win))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
