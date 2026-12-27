#!/usr/bin/env python3
"""The bridge's test client in Windows 3.x in QEMU (design record 0054, section 9).

A new overlay of an MS-DOS 6.22 base with Windows gets this build's DOS driver,
core and enhanced mode images, RDCUBTB.386 and RDCUBTT.386 by device= in
[386Enh], and an AUTOEXEC.BAT that starts Windows twice and writes a mark to
port E9h after each return. Windows is ended by Alt+F4 and Enter in Program
Manager; a mark that comes before those keys, or not after them, fails.

With usb-serial the client's lines in the first session are held to what the
record states, the bulk bytes are read back from the device's character device,
the device is pulled once the client says it waits for that, and every read the
client has queued has to end exactly once. The second session has to start the
client again with the bridge answering.

--control takes the bridge away (the same DOS driver and images, no device=
lines and no VxD of the two): the two sessions, and no line of the client.

Exit 0: every check passed. Test code.
"""

import argparse
import collections
import json
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dos-host"))
import hostrun as H  # noqa: E402

VXD = {"w30": "RDCUW30.386", "w31": "RDCUENH.386", "wfw311": "RDCUENH.386"}
CONTROLLERS = {"xhci": "qemu-xhci,id=hc", "uhci": "piix3-usb-uhci,id=hc"}
VERSION = 0x00540100        # RDBT_VERSION
GONE, CANCEL = 0xFFFFFFF9, 0xFFFFFFFB
READ0, STRIDE, READS = 0xD8, 0x48, 9    # btguest.asm's requests after sel_req
ABORT, RESET = 0x48, 0x90
BOOT, UP, MARK1, MARK2 = "BTRUN BOOT", "BTRUN UP", "BTRUN DOS1", "BTRUN DOS2"
SETTLE = 40                 # seconds Windows gets before the keys that end it


def read(path):
    if not os.path.exists(path):
        return ""
    with open(path, "rb") as f:
        return f.read().decode("latin-1")


def lines(log):
    """The client's complete lines as (name, value), and the marks as (mark, None)."""
    found = []
    for line in log.split("\n")[:-1]:       # the last piece has no line end yet
        line = line.rstrip("\r")
        m = re.fullmatch(r"BTT (\S+) ([0-9A-F]{8})", line)
        if m:
            found.append((m.group(1), int(m.group(2), 16)))
        elif line in (BOOT, UP, MARK1, MARK2):
            found.append((line, None))
        elif line.startswith(("BTT", "BTRUN")):
            found.append(("broken", None))
    return found


def e9_program(text):
    """A .COM that writes a line to port E9h."""
    return b"".join(bytes((0xB0, c, 0xE6, 0xE9)) for c in (text + "\n").encode("ascii")) + b"\xCD\x20"


def completions(seen):
    """(request, status) of every done callback, in order; (None, None) for lines out of order."""
    done, request = [], None
    for name, value in seen:
        if name == "done-request":
            if request is not None:
                done.append((None, None))
            request = value
        elif name == "done-status":
            done.append((None, None) if request is None else (request, value))
            request = None
    if request is not None:
        done.append((None, None))       # no status followed
    return done


def first_session(seen):
    end = next((i for i, (n, _) in enumerate(seen) if n == MARK1), len(seen))
    return seen[:end]


def prepare(a, disk):
    H.make_disk(a.base, disk, a.qemu)
    dos = H.SYSTEMS["msdos622"]
    win = "WIN" if a.windows == "wfw311" else "WIN /3"
    auto = (H.autoexec("msdos622") + "C:\\RDCU\\BOOT.COM\r\nCD \\WINDOWS\r\n" + win + "\r\nC:\\RDCU\\MARK1.COM\r\n"
            + win + "\r\nC:\\RDCU\\MARK2.COM\r\n")
    files = {"/" + dos["config"]: H.config_sys("msdos622", "raw").encode("ascii"),
             "/" + dos["autoexec"]: auto.encode("ascii"),
             "/RDCU/MARK1.COM": e9_program(MARK1), "/RDCU/MARK2.COM": e9_program(MARK2),
             "/RDCU/BOOT.COM": e9_program(BOOT), "/RDCU/UP.COM": e9_program(UP)}
    for name in ("RDCUDOS.SYS", "RDCUCORE.BIN"):
        with open(os.path.join(a.driver, name), "rb") as f:
            files["/RDCU/" + name] = f.read()
    test = [] if a.control else ["RDCUBTB.386", "RDCUBTT.386"]
    for name in [VXD[a.windows]] + test:
        with open(os.path.join(a.vxd, name), "rb") as f:
            files["/RDCU/" + name] = files["/WINDOWS/SYSTEM/" + name] = f.read()
    raw = H.get_file(disk, "/WINDOWS/SYSTEM.INI")
    if raw is None:
        raise SystemExit("the base has no SYSTEM.INI")
    ini = "".join(l for l in raw.decode("cp437").splitlines(True)
                  if not re.match(r"(?i)\s*device\s*=.*rdcubt[bt]\.386", l))
    if len(re.findall(r"(?im)^\[386enh\]", ini)) != 1:
        raise SystemExit("SYSTEM.INI needs one [386Enh] section")
    if test:
        ini = re.sub(r"(?im)^(\[386enh\][^\r\n]*\r?\n)",
                     lambda m: m.group(1) + "".join("device=%s\r\n" % n.lower() for n in test), ini, count=1)
    files["/WINDOWS/SYSTEM.INI"] = ini.encode("cp437")
    # Windows itself starts UP.COM once its shell is there
    raw = H.get_file(disk, "/WINDOWS/WIN.INI")
    if raw is None:
        raise SystemExit("the base has no WIN.INI")
    win_ini = "".join(l for l in raw.decode("cp437").splitlines(True) if not re.match(r"(?i)\s*run\s*=", l))
    if len(re.findall(r"(?im)^\[windows\]", win_ini)) != 1:
        raise SystemExit("WIN.INI needs one [windows] section")
    files["/WINDOWS/WIN.INI"] = re.sub(r"(?im)^(\[windows\][^\r\n]*\r?\n)",
                                       lambda m: m.group(1) + "run=C:\\RDCU\\UP.COM\r\n",
                                       win_ini, count=1).encode("cp437")
    H.put_files(disk, files)
    for path, data in files.items():
        if H.get_file(disk, path) != data:
            raise SystemExit("not on the disk as written: " + path)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--base", required=True, help="raw MS-DOS 6.22 image with Windows in \\WINDOWS")
    p.add_argument("--qemu", required=True)
    p.add_argument("--driver", required=True, help="folder of RDCUDOS.SYS and RDCUCORE.BIN")
    p.add_argument("--vxd", required=True, help="folder of the images of build-win386.py --bt-any")
    p.add_argument("--windows", required=True, choices=sorted(VXD))
    p.add_argument("--hc", default="xhci", choices=sorted(CONTROLLERS))
    p.add_argument("--control", action="store_true")
    p.add_argument("--run", required=True)
    p.add_argument("--port", type=int, default=int(os.environ.get("GUESTQ_PORTBASE") or 46100))
    a = p.parse_args()

    run = H.fresh_run_dir(a.run, [a.base, a.driver, a.vxd])
    disk, e9, bulk = (os.path.join(run, n) for n in ("disk.qcow2", "e9.log", "bulk.bin"))
    prepare(a, disk)
    cmd = [a.qemu, "-machine", "pc,usb=off", "-m", "16", "-vga", "std", "-display", "none",
           "-no-reboot", "-net", "none", "-serial", "none", "-parallel", "none",
           "-drive", "file=%s,format=qcow2,if=ide,index=0" % disk, "-boot", "c",
           "-debugcon", "file:%s" % e9, "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
           "-device", CONTROLLERS[a.hc], "-chardev", "file,id=c,path=%s" % bulk,
           "-device", "usb-serial,id=ser,bus=hc.0,chardev=c"]
    with open(os.path.join(run, "qemu.cmd.txt"), "w") as f:
        f.write(" ".join(cmd) + "\n")
    output = os.path.join(run, "qemu.out.txt")
    proc = subprocess.Popen(cmd, stdout=open(output, "wb"), stderr=subprocess.STDOUT)
    checks, q = {}, None

    def seen():
        return lines(read(e9))

    def has(name, after=0):
        return any(n == name for n, _ in seen()[after:])

    def wait(test, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if proc.poll() is not None:
                raise SystemExit("QEMU ended: " + read(output)[-800:])
            if test():
                return True
            time.sleep(1)
        return False

    def shot(name):
        q.cmd("screendump", filename=os.path.join(run, name + ".ppm"))

    def count(name):
        return sum(1 for n, _ in seen() if n == name)

    def end_windows(mark, label, session):
        """Windows has started UP.COM, has not ended (no mark yet), and these keys end it."""
        checks[label + ": Windows came up"] = wait(lambda: count(UP) >= session, 90)
        time.sleep(10)
        shot(label)
        checks[label + ": Windows was still up before the keys"] = not has(mark)
        q.keys("alt", "f4")
        time.sleep(3)
        checks[label + ": Windows was still up before Enter"] = not has(mark)
        q.keys("ret")
        checks[label + ": the keys brought DOS back"] = wait(lambda: has(mark), 60)

    try:
        time.sleep(2)
        if proc.poll() is not None:
            raise SystemExit("QEMU ended at once: " + read(output)[-800:])
        q = H.Qmp(a.port)
        if a.control:
            end_windows(MARK1, "first", 1)
            end_windows(MARK2, "second", 2)
            checks["no line of the client"] = all(n in (BOOT, UP, MARK1, MARK2) for n, _ in seen())
        else:
            gone_reads = None
            checks["the client reached its wait for an unplug"] = wait(lambda: has("waiting-for-unplug"), 300)
            time.sleep(5)
            before = len(seen())
            q.cmd("device_del", id="ser")

            def reads_after_wait():
                log = first_session(seen())
                start = next(i for i, (n, _) in enumerate(log) if n == "waiting-for-unplug")
                # the queued lines are printed just before the wait line
                start = max(i for i, (n, _) in enumerate(log[:start]) if n == "claimed-again")
                return [c for c in completions(log[start:])
                        if c[0] is not None and c[0] >= READ0 and (c[0] - READ0) % STRIDE == 0 and (c[0] - READ0) // STRIDE < READS]

            if checks["the client reached its wait for an unplug"]:
                wait(lambda: len(reads_after_wait()) >= READS, 30)
                time.sleep(5)
                ended = reads_after_wait()
                gone_reads = before
                ended_before_keys = sorted(
                    r for r, s in completions(first_session(seen())[before:])
                    if r is not None and s == GONE) == [READ0 + STRIDE * n for n in range(READS)]

            log = first_session(seen())
            first = {}
            for name, value in log:
                first.setdefault(name, value)
            expected = {"version": VERSION, "attach": 0x100, "claimed": None, "pipes": 2,
                        "control-in": 0x12, "control-in-vid": 0x0403, "control-stall": 0xFFFFFFFE,
                        "bulk-now": 6000, "queued-reads": READS, "event-out": 0,
                        "event-in-refused": 0xFFFFFFF7, "dead-handle": 0xFFFFFFFF, "claimed-again": None}
            for name, value in expected.items():
                checks[name] = name in first and (value is None or first[name] == value)
            checks["claim handles differ and are not 0"] = (
                bool(first.get("claimed")) and bool(first.get("claimed-again")) and
                first.get("claimed") != first.get("claimed-again"))
            done = {}
            for request, status in completions(log):
                done.setdefault(request, status)
            checks["the selection succeeded"] = done.get(0) == 0
            checks["the cancelled read ends cancelled"] = (first.get("reads-back-before-cancel") == 0
                                                          and done.get(READ0) == CANCEL)
            checks["the reset succeeds"] = done.get(RESET) == 0
            checks["the abort succeeds"] = done.get(ABORT) == 0
            with open(bulk, "rb") as f:
                data = f.read()
            checks["the bulk bytes reached the device"] = data.startswith(bytes((i + 1) & 0xFF for i in range(6000)))
            end_windows(MARK1, "first", 1)
            if gone_reads is not None:
                # to the end of the first session, so that a later second end counts
                ids = [READ0 + STRIDE * n for n in range(READS)]
                late = [c for c in completions(first_session(seen())[gone_reads:]) if c[0] in ids]
                checks["the nine had ended before the keys"] = ended_before_keys
                checks["each of the 9 reads queued for the unplug ends once, after it"] = (
                    sorted(r for r, _ in reads_after_wait()) == ids and sorted(r for r, _ in late) == ids)
                checks["the reads end gone"] = bool(late) and all(s == GONE for _, s in late)

            def second_session():
                log = seen()
                start = next((i for i, (n, _) in enumerate(log) if n == MARK1), None)
                return None if start is None else dict((n, v) for n, v in log[start:])

            wait(lambda: (second_session() or {}).get("attach") == 0x100, 90)
            again = second_session() or {}
            checks["second session: the client starts and the bridge answers"] = (
                again.get("version") == VERSION and again.get("attach") == 0x100)
            time.sleep(SETTLE)
            end_windows(MARK2, "second", 2)
            # a restart of the machine would start the client once more
            names = [n for n, _ in seen()]
            checks["one start of the client in each session"] = (
                names.count("init") == 2 and MARK1 in names and
                names[:names.index(MARK1)].count("init") == 1)
        time.sleep(5)
        if not a.control:
            # each session by itself, over everything the run wrote
            log = seen()
            cut = next((i for i, (n, _) in enumerate(log) if n == MARK1), len(log))
            end = next((i for i, (n, _) in enumerate(log) if n == MARK2), len(log))
            parts = [completions(part) for part in (log[:cut], log[cut:end], log[end:])]
            checks["every completion is a request and its status"] = all((None, None) not in c for c in parts)
            # each claim: a selection and each read once; the first also one abort
            # and one reset. The second session has no device, so no completion.
            again = next((i for i, (n, _) in enumerate(log[:cut]) if n == "claimed-again"), cut)
            one = collections.Counter([0] + [READ0 + STRIDE * n for n in range(READS)])
            ids = [collections.Counter(r for r, _ in completions(part))
                   for part in (log[:again], log[again:cut], log[cut:])]
            checks["each request ends as often as it was queued"] = (
                ids[0] == one + collections.Counter([ABORT, RESET]) and ids[1] == one and not ids[2])
        checks["the machine booted once, and Windows ended twice"] = (
            count(BOOT) == 1 and count(MARK1) == 1 and count(MARK2) == 1 and count(UP) == 2)
        checks["no broken line"] = count("broken") == 0 and read(e9).endswith("\n")
        checks["QEMU ran until it was told to stop"] = proc.poll() is None
    finally:
        if q:
            try:
                q.cmd("quit")
            except Exception:
                pass
        try:
            proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
    print(json.dumps({"windows": a.windows, "hc": a.hc, "control": a.control, "checks": checks}, indent=1))
    print("\n".join("%s %s" % (n, "" if v is None else "%08X" % v) for n, v in seen()))
    return 0 if checks and all(checks.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
