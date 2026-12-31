#!/usr/bin/env python3
r"""Read the DOS tool's camera listing and saved frames in QEMU (task 9.2-R).

    python camrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        [--hc uhci|ohci|ehci|xhci] [--mem raw|vcpi] [--qemu EXE] [--port N]
        [--nasm EXE] [--cpu MODEL] [--bulk]

Use QEMU with usb-uvc. Run without --bulk for isochronous transfers and
in a new directory with --bulk for bulk transfers. Guest evidence is read
from C:\CAMRUN in the qcow2 overlay. Python 3 with pyfatfs and Pillow.
--self-test uses only Pillow and no guest. No programs need assembling.
"""

import argparse
import io
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import time


DONE = "CAM-RUN-DONE"
PROBE_DIR = "/CAMRUN"
PROBE_CWD = r"C:\CAMRUN"
HC = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci", "xhci": "qemu-xhci"}
DRIVER_FILES = ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUTRDO.EXE")
# The video core names cameras by VID:PID (usb-uvc is 46f4:0103).
CAMERA = "USB Camera 46f4:0103"
MODE = re.compile(r"  Mode (\d+): (YUY2|MJPEG) (\d+) x (\d+), (\d+) bytes( \(not offered\))?")
# usb-uvc advertises three YUY2 sizes followed by two MJPEG sizes.
MODES = {
    0: ("YUY2", 160, 120),
    1: ("YUY2", 320, 240),
    2: ("YUY2", 640, 480),
    3: ("MJPEG", 320, 240),
    4: ("MJPEG", 640, 480),
}
SMALL = {index: MODES[index] for index in (0, 3)}
CAPTURES = (
    ("YUY2", 0, "YUY2.BMP"),
    ("YUY2_AGN", 0, "YUY2AG.BMP"),
    ("MJPEG", 3, "MJPEG.JPG"),
    ("MJPG_AGN", 3, "MJPGAG.JPG"),
)
STEPS = [("CLIST", "/C")] + [
    (step, rf"/C {mode} {PROBE_CWD}\{file}") for step, mode, file in CAPTURES
] + [("LOG", "/L")]
REFUSALS = ("dos: camera mode does not fit the service timing; see /RTC",
            "dos: camera mode needs ",
            "dos: camera mode does not fit the pool")
# The two timing refusals (src/common/rdcucmsg.h RDCU_CAM_LOG_TIMING and RDCU_CAM_LOG_TIME) and the pool's,
# with the largest pool: each is required in the log where a capture is refused for its reason, and allowed
# only there.
POOL_DEFAULT, POOL_MAX = 3840, 6592
REASONS = {
    "timing": re.compile(r"dos: camera mode (?:does not fit the service timing|"
                         r"needs \d+ ms of queue, the controller granted \d+ ms); see /RTC\s*$"),
    "pool": re.compile(rf"dos: camera mode does not fit the pool; build maximum /POOL:{POOL_MAX}\s*$"),
    # In the largest pool there is no size to ask for.
    "most": re.compile(r"dos: camera mode does not fit the pool, which is at its build maximum\s*$"),
}
# Full speed (UHCI and OHCI): an isochronous endpoint carries at most 1,023 bytes in each 1 ms frame,
# 1,023,000 bytes a second. An uncompressed frame has an exact size, so its rate is known. The driver
# takes the shortest frame interval of the camera's list that fits (src/common/rdcucamg.c, rate_short):
# usb-uvc's YUY2 160 x 120, 38,400 bytes a frame, does not fit at 30 frames a second and is captured at
# 15. No interval of its YUY2 640 x 480 fits: the listing marks it (not offered), the capture ends with
# exit code 3 and the tool's message, and the log carries the timing line. A Motion-JPEG frame size is a
# bound, not a rate, and usb-uvc's payload at full speed fits its 1,023-byte alternate, so the MJPEG
# modes are captured. Bulk transfers have no such ceiling and take the capture path.
FULL_SPEED = ("uhci", "ohci")
FULL_SPEED_REFUSED = {2}
# RDCUTRDO's message for a mode the driver refuses to start (src/dostools/rdcucamt.c CT_MODE).
REFUSED = "Camera mode is not offered. See the driver's log."
# At high speed YUY2 640 x 480 plans 29 transfers of 21 packets, 76 ms against the 98 ms the timing
# wants, and is not offered in any pool. MJPEG 640 x 480 plans 29 of 32 and fits the largest pool but not
# the default (tests/dos-host/camgmod.c, shipped_pool). By the admission's accounting, with the
# keyboard and the controller in the pool, it fits from about this many KB; readings stay clear of it.
# A start goes by what the camera asks in the probe (record 0036, section 11.8). usb-uvc's payload for
# YUY2 640 x 480, 2,896 bytes, takes the 3,072-byte alternate, whose buffers no pool holds: the pool's
# line, before the pipe's timing is looked at. For MJPEG 640 x 480 it asks 63 bytes, which take the
# 128-byte alternate and fit every pool, so the capture is made where the listing leaves the mode out.
MJPEG640_POOL = 5504


def refusal(index, hc, bulk, pool=POOL_DEFAULT):
    """The reason the listing leaves a mode out on this controller and pool: "timing", "pool" or None."""
    if bulk:
        return None
    if hc in FULL_SPEED:
        return "timing" if index in FULL_SPEED_REFUSED else None
    if index == 2:
        return "timing"
    return "pool" if index == 4 and pool < MJPEG640_POOL else None


def start_refusal(index, hc, bulk, pool=POOL_DEFAULT):
    """The reason usb-uvc's mode is refused at its start, or None where it is captured."""
    if bulk or hc in FULL_SPEED:
        return refusal(index, hc, bulk)
    return ("most" if pool >= POOL_MAX else "pool") if index == 2 else None


IDLE_SKIP = ("Listing starts no stream. Capture handles Ctrl+Break and calls CAM_STOP "
             "on exit. The batch has no reproducible critical-error abort to leave a "
             "stream running without frame requests.")


def batch(startup):
    lines = ["C:", f"MD {PROBE_CWD}", f"CD {PROBE_CWD}"]
    for step, args in STEPS:
        lines.append(rf"C:\RDCU\RDCUTRDO.EXE {args} > {PROBE_CWD}\{step}.TXT")
        lines += [rf"IF ERRORLEVEL {code} IF NOT ERRORLEVEL {code + 1} ECHO {step} {code}>> {PROBE_CWD}\EL.TXT"
                  for code in range(4)]
        lines.append(rf"IF ERRORLEVEL 4 ECHO {step} 4+>> {PROBE_CWD}\EL.TXT")
    lines += [rf"ECHO {DONE}> {PROBE_CWD}\DONE.TXT", "ECHO " + DONE]
    return startup + "\r\n".join(lines) + "\r\n"


def parse_listing(text):
    cameras = []
    modes = {}
    for line in text.splitlines():
        if line.startswith("Camera "):
            camera = re.fullmatch(r"Camera \d+: (.+)", line)
            cameras.append(camera[1] if camera else line)
        if line.lstrip().startswith("Mode "):
            row = MODE.fullmatch(line)
            if not row or cameras != [CAMERA]:
                raise ValueError("unexpected mode row: " + line)
            index, width, height, size = map(int, (row[1], row[3], row[4], row[5]))
            if index in modes or not width or not height or bool(row[6]) != (size == 0):
                raise ValueError("invalid or duplicate mode row: " + line)
            modes[index] = (row[2], width, height, size)
    if cameras != [CAMERA]:
        raise ValueError(f"expected one {CAMERA}, found {cameras}")
    return modes


def check_frame(data, mode):
    from PIL import Image

    fmt, width, height, max_size = mode
    if not data:
        raise ValueError("frame missing or empty")
    if not max_size:
        raise ValueError("mode is marked (not offered)")
    if fmt == "YUY2":
        stride = (width * 3 + 3) & ~3
        header = (b"BM", len(data), 0, 54, 40, width, height, 1, 24, 0, stride * height)
        if (len(data) != 54 + stride * height or
                struct.unpack_from("<2sIIIIiiHHII", data) != header):
            raise ValueError("BMP header, dimensions or payload size is wrong")
        image_format = "BMP"
    else:
        # JPEG has no total size field. Check the markers and advertised
        # frame bound, then decode the image to check the actual pixels.
        if len(data) > max_size or not data.startswith(b"\xff\xd8") or not data.endswith(b"\xff\xd9"):
            raise ValueError("JPEG size or SOI/EOI markers are wrong")
        image_format = "JPEG"
    with Image.open(io.BytesIO(data), formats=[image_format]) as image:
        if image.size != (width, height):
            raise ValueError(f"frame dimensions {image.size}, expected {(width, height)}")
        if all(low == high for low, high in image.convert("RGB").getextrema()):
            raise ValueError("all frame pixels have the same colour")


def judge(files, frames, hc="ehci", bulk=False, expected_modes=SMALL, captures=None, pool=POOL_DEFAULT):
    captures = captures or CAPTURES
    checks = {}
    codes = {}
    for line in files.get("EL", "").splitlines():
        row = re.fullmatch(r"(\w+) (\d+\+?)\s*", line)
        if row:
            codes.setdefault(row[1], []).append(row[2])

    def record(name, errors):
        checks[name] = {"status": "FAIL" if errors else "PASS", "details": errors}

    def step_errors(name):
        errors = []
        if name not in files:
            errors.append(f"{name}.TXT missing")
        if codes.get(name) != ["0"]:
            errors.append(f"{name} exit code {codes.get(name)}, expected one zero")
        return errors

    done = files.get("DONE", "").strip() == DONE
    record("batch_completed", [] if done else ["completion marker missing from overlay"])
    errors = step_errors("CLIST")
    modes = {}
    try:
        modes = parse_listing(files.get("CLIST", ""))
        for index, expected in expected_modes.items():
            row = modes.get(index)
            offered = refusal(index, hc, bulk, pool) is None
            if not row or row[:3] != expected or bool(row[3]) != offered:
                errors.append(f"mode {index}: expected {expected} {'offered' if offered else '(not offered)'}, "
                              f"found {row}")
    except ValueError as exc:
        errors.append(str(exc))
    record("camera_listing", errors)

    reasons = []
    for step, index, name in captures:
        reason = start_refusal(index, hc, bulk, pool)
        if reason:
            reasons.append(reason)
            errors = []
            mode = modes.get(index)
            if not mode or mode[:3] != expected_modes[index] or mode[3]:
                errors.append(f"expected mode {index} missing from the listing or offered")
            if name in frames:
                errors.append(f"{name}: a frame arrived for a mode the driver refuses ({reason})")
            if codes.get(step) != ["3"]:
                errors.append(f"{step} exit code {codes.get(step)}, expected the refusal's 3")
            if REFUSED not in files.get(step, ""):
                errors.append(f"{step}: the refusal is not in its output")
            record(step, errors)
            continue
        errors = step_errors(step)
        mode = modes.get(index)
        if not mode or mode[:3] != expected_modes[index]:
            errors.append(f"expected mode {index} missing from the listing")
        else:
            # A mode the listing leaves out by its estimate has no size there: usb-uvc's, 2 bytes a pixel.
            if not mode[3] and refusal(index, hc, bulk, pool):
                mode = (*mode[:3], mode[1] * mode[2] * 2)
            try:
                check_frame(frames.get(name), mode)
            except (OSError, ValueError) as exc:
                errors.append(f"{name}: {exc}")
        record(step, errors)

    errors = step_errors("LOG")
    log = files.get("LOG", "")
    if not any(line.strip() and not re.fullmatch(r"RDC USB Driver Status \d+(\.\d+){3}", line)
               for line in log.splitlines()):
        errors.append("driver log has no entries")
    errors.extend(line for line in log.splitlines() if any(needle in line for needle in REFUSALS)
                  and not any(REASONS[reason].search(line) for reason in reasons))
    # The driver logs its reason at each refused start.
    for reason in sorted(set(reasons)):
        lines = sum(bool(REASONS[reason].search(line)) for line in log.splitlines())
        if lines != reasons.count(reason):
            errors.append(f"the log gives the reason {reason} {lines} times for {reasons.count(reason)} refused captures")
    record("camera_refusals", errors)
    checks["idle_stop"] = {"status": "SKIP", "details": [IDLE_SKIP]}
    return checks


def guest(a, run, res, hostrun):
    cmd = [a.qemu, "-machine", "pc,usb=off" + (",smm=off" if a.hc == "xhci" else ""),
           "-cpu", a.cpu, "-m", "32", "-vga", "std", "-display", "none",
           "-net", "none", "-serial", "none", "-parallel", "none",
           "-drive", f"file={run / 'disk.qcow2'},format=qcow2,if=none,id=hd0",
           "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0",
           "-debugcon", f"file:{run / 'e9.log'}",
           "-qmp", f"tcp:127.0.0.1:{a.port},server=on,wait=off",
           "-device", HC[a.hc] + ",id=hc0",
           "-device", "usb-kbd,id=kbd,bus=hc0.0,port=1",
           "-device", "usb-uvc,id=cam,bus=hc0.0,port=2,bulk=" + ("on" if a.bulk else "off")]
    res["qemu_cmd"] = cmd
    q = None
    with (run / "qemu.out.txt").open("wb") as out:
        proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT)
        try:
            q = hostrun.Qmp(a.port)
            deadline = time.monotonic() + a.wait
            while time.monotonic() < deadline and proc.poll() is None:
                time.sleep(1)
                res["screen"] = hostrun.screen_text(q, str(run / "s.vga"))
                if any(row.strip() == DONE for row in res["screen"]):
                    break
        finally:
            if q:
                try:
                    q.cmd("quit")
                except (EOFError, OSError, RuntimeError):
                    pass
                q.close()
            elif proc.poll() is None:
                proc.terminate()
            try:
                proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=15)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--base")
    ap.add_argument("--system", choices=["msdos622", "fd14"])
    ap.add_argument("--driver", help="directory containing " + ", ".join(DRIVER_FILES))
    ap.add_argument("--run")
    ap.add_argument("--hc", default="uhci", choices=sorted(HC))
    ap.add_argument("--mem", default="raw", choices=["raw", "vcpi"])
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4860)
    ap.add_argument("--nasm", help="accepted for compatibility; no guest helpers are assembled")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--wait", type=int, default=600)
    ap.add_argument("--bulk", action="store_true")
    ap.add_argument("--pool", type=int, help="the driver's /POOL:n, in KB (default: the driver's)")
    ap.add_argument("--switch", action="append", default=[], help="a switch added to the driver's line, e.g. /RTC")
    ap.add_argument("--big", metavar="YUY2,MJPEG",
                    help="capture and verify two modes (2,4 for 640 x 480) and report the driver's pool figures")
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if not (a.base and a.system and a.driver and a.run):
        ap.error("--base, --system, --driver and --run are required")

    import hostrun
    from PIL import Image  # noqa: F401 - check the decoder is available before booting

    expected_modes = SMALL
    if a.big:
        global CAPTURES, STEPS
        if not re.fullmatch(r"[0-2],[3-4]", a.big):
            ap.error("--big needs a YUY2 index (0-2) and an MJPEG index (3-4)")
        ymode, jmode = (int(index) for index in a.big.split(","))
        expected_modes = {index: MODES[index] for index in (ymode, jmode)}
        CAPTURES = (("BIGY", ymode, "BIGY.BMP"), ("BIGJ", jmode, "BIGJ.JPG"))
        STEPS = [("CLIST", "/C")] + [
            (step, rf"/C {mode} {PROBE_CWD}\{file}") for step, mode, file in CAPTURES
        ] + [("LOG", "/L")]
    staged = {"/RDCU/" + name: (Path(a.driver) / name).read_bytes() for name in DRIVER_FILES}
    system = hostrun.SYSTEMS[a.system]
    config = hostrun.config_sys(a.system, a.mem)
    extra = ([f"/POOL:{a.pool}"] if a.pool else []) + a.switch
    if extra:
        config = config.replace("RDCUDOS.SYS", "RDCUDOS.SYS " + " ".join(extra))
    staged["/" + system["config"]] = config.encode("ascii")
    staged["/" + system["autoexec"]] = batch(hostrun.autoexec(a.system)).encode("ascii")
    run = Path(hostrun.fresh_run_dir(a.run, [a.base, a.driver]))
    disk = str(run / "disk.qcow2")
    res = {"system": a.system, "mem": a.mem, "hc": a.hc, "bulk": a.bulk, "failures": [], "files": {}}
    files = res["files"]
    frames = {}
    try:
        hostrun.make_disk(a.base, disk, a.qemu)
        _, fs = hostrun._overlay_fs(disk, True)
        try:
            if fs.exists(PROBE_DIR):
                raise ValueError(f"probe directory already exists: {PROBE_CWD}")
        finally:
            fs.close()
        hostrun.put_files(disk, staged)
        guest(a, run, res, hostrun)
        for step in [step for step, _ in STEPS] + ["EL", "DONE"]:
            data = hostrun.get_file(disk, f"{PROBE_DIR}/{step}.TXT")
            if data is not None:
                files[step] = data.decode("cp437")
        for _, _, name in CAPTURES:
            data = hostrun.get_file(disk, f"{PROBE_DIR}/{name}")
            if data is not None:
                frames[name] = data
                (run / name).write_bytes(data)
    except Exception as exc:
        res["failures"].append(f"{type(exc).__name__}: {exc}")

    log = run / "e9.log"
    res["log"] = log.read_bytes().decode("ascii", "replace") if log.exists() else ""
    if a.big:
        big_report(a, res, files, frames)
    res["checks"] = judge(files, frames, a.hc, a.bulk, expected_modes, pool=a.pool or POOL_DEFAULT)
    res["frames"] = {name: len(data) for name, data in frames.items()}
    for failure in res["failures"]:
        print("camrun: " + failure)
    for name, check in res["checks"].items():
        print(f"{check['status']} {name}")
        for detail in check["details"]:
            print("  " + detail)
            if check["status"] == "FAIL":
                res["failures"].append(f"{name}: {detail}")
    passed = not res["failures"]
    with (run / "result.json").open("w", encoding="ascii") as out:
        json.dump(res, out, indent=1)
    transport = "bulk" if a.bulk else "isochronous"
    print(f"camrun: {a.system} {a.mem} {a.hc} {transport}: {'PASS' if passed else 'FAIL'}")
    return 0 if passed else 1


POOL_FIGURES = re.compile(r"heap (\d+), of (\d+), peak (\d+), allocations (\d+), frees (\d+), DMA pages (\d+), of (\d+)")


def pool_use(log):
    """The most heap and DMA pages the driver's figures lines show, and the pool's own sizes."""
    rows = [tuple(int(x) for x in m.groups()) for m in POOL_FIGURES.finditer(log)]
    if not rows:
        return None
    return {"heap_peak": max(r[2] for r in rows), "heap_size": rows[-1][1],
            "dma_pages_most": max(r[5] for r in rows), "dma_pages": rows[-1][6],
            "streaming": len(rows) > 1}


def big_report(a, res, files, frames):
    codes = {}
    for line in files.get("EL", "").splitlines():
        row = re.fullmatch(r"(\w+) (\d+\+?)\s*", line)
        if row:
            codes.setdefault(row[1], []).append(row[2])
    use = pool_use(res["log"])
    res["big"] = {"exit_codes": codes, "frames": {name: len(data) for name, data in frames.items()}, "pool": use, "pool_kb": a.pool}
    print("camrun big:", json.dumps(res["big"]))
    if use:
        total = use["heap_size"] + use["dma_pages"] * 4096
        used = use["heap_peak"] + use["dma_pages_most"] * 4096
        print(f"camrun big: heap peak {use['heap_peak']} of {use['heap_size']} bytes, DMA pages most "
              f"{use['dma_pages_most']} of {use['dma_pages']}; in use at most {used} of {total} bytes "
              f"({used // 1024} of {total // 1024} KB)")
        if not use["streaming"]:
            print("camrun big: these figures are from before the captures, not a camera's use")
    else:
        res["failures"].append("pool figures missing from the driver log")
    for step in ("CLIST", "BIGY", "BIGJ"):
        print(f"--- {step}\n{files.get(step, '').rstrip()}")


def self_test():
    global FULL_SPEED_REFUSED
    from PIL import Image

    def picture(fmt, size, solid=False):
        image = Image.new("RGB", size)
        if not solid:
            image.paste((255, 255, 255), (0, 0, size[0] // 2, size[1]))
        stream = io.BytesIO()
        image.save(stream, format=fmt)
        return stream.getvalue()

    files = dict.fromkeys((step for step, _ in STEPS), "RDC USB Driver Status 0.1.0.0\n")
    files.update(CLIST=f"Camera 1: {CAMERA}\n  Mode 0: YUY2 160 x 120, 38400 bytes\n"
                       "  Mode 2: YUY2 640 x 480, 0 bytes (not offered)\n"
                       "  Mode 3: MJPEG 320 x 240, 153600 bytes\n",
                 EL="\n".join(step + " 0" for step, _ in STEPS),
                 LOG="dos: host initialized\n", DONE=DONE)
    bmp = picture("BMP", (160, 120))
    jpg = picture("JPEG", (320, 240))
    frames = {"YUY2.BMP": bmp, "YUY2AG.BMP": bmp, "MJPEG.JPG": jpg, "MJPGAG.JPG": jpg}
    cases = [
        ({}, {}, set()),
        ({"DONE": ""}, {}, {"batch_completed"}),
        ({"CLIST": files["CLIST"].replace(CAMERA, "Other camera")}, {}, {
            "camera_listing", "YUY2", "YUY2_AGN", "MJPEG", "MJPG_AGN"}),
        ({"CLIST": files["CLIST"].replace("38400 bytes", "0 bytes (not offered)")}, {},
         {"camera_listing", "YUY2", "YUY2_AGN"}),
        ({"EL": files["EL"].replace("YUY2_AGN 0", "YUY2_AGN 3")}, {}, {"YUY2_AGN"}),
        ({"LOG": REFUSALS[1] + "98 ms of queue, the controller granted 97 ms; see /RTC"},
         {}, {"camera_refusals"}),
        ({"LOG": REFUSALS[2] + "; build maximum /POOL:3392"}, {}, {"camera_refusals"}),
        ({}, {"YUY2AG.BMP": None}, {"YUY2_AGN"}),
        ({}, {"YUY2.BMP": bmp[:-1]}, {"YUY2"}),
        ({}, {"YUY2.BMP": picture("BMP", (160, 120), solid=True)}, {"YUY2"}),
        ({}, {"MJPEG.JPG": jpg[:-2]}, {"MJPEG"}),
        ({}, {"MJPEG.JPG": picture("JPEG", (160, 120))}, {"MJPEG"}),
        ({}, {"MJPGAG.JPG": picture("JPEG", (320, 240), solid=True)}, {"MJPG_AGN"}),
    ]
    wrong = 0
    head = "RDC USB Driver Status 0.1.0.0\n"
    refused = head + REFUSED + "\n"
    # Full speed, a camera whose YUY2 modes have no frame interval that fits: the YUY2 mode (not offered)
    # and refused, the MJPEG mode captured.
    fs_el = files["EL"].replace("YUY2 0", "YUY2 3").replace("YUY2_AGN 0", "YUY2_AGN 3")
    fs_frames = {"MJPEG.JPG": jpg, "MJPGAG.JPG": jpg}
    old_line = "dos: camera mode does not fit the service timing; see /RTC"
    new_line = "dos: camera mode needs 98 ms of queue, the controller granted 16 ms; see /RTC"
    pool_line = "dos: camera mode does not fit the pool; build maximum /POOL:6592"
    most_line = "dos: camera mode does not fit the pool, which is at its build maximum"
    log = files["LOG"]
    fs = {**files, "CLIST": files["CLIST"].replace("38400 bytes", "0 bytes (not offered)"),
          "YUY2": refused, "YUY2_AGN": refused, "EL": fs_el, "LOG": log + (old_line + "\n") * 2}
    yuy2 = {"YUY2", "YUY2_AGN"}
    full_cases = [
        (fs, fs_frames, "uhci", False, set()),
        (fs, fs_frames, "ohci", False, set()),
        ({**fs, "CLIST": files["CLIST"]}, fs_frames, "uhci", False, {"camera_listing"} | yuy2),
        (fs, {**fs_frames, "YUY2.BMP": bmp}, "uhci", False, {"YUY2"}),
        ({**fs, "EL": fs_el.replace("YUY2 3", "YUY2 0")}, fs_frames, "uhci", False, {"YUY2"}),
        ({**fs, "EL": fs_el.replace("YUY2_AGN 3", "YUY2_AGN 2")}, fs_frames, "ohci", False, {"YUY2_AGN"}),
        ({**fs, "YUY2_AGN": head}, fs_frames, "uhci", False, {"YUY2_AGN"}),
        (fs, {"MJPGAG.JPG": jpg}, "uhci", False, {"MJPEG"}),
        ({**fs, "MJPEG": refused, "EL": fs_el.replace("MJPEG 0", "MJPEG 3")}, {"MJPGAG.JPG": jpg},
         "ohci", False, {"MJPEG"}),
        ({**fs, "CLIST": fs["CLIST"].replace("153600 bytes", "0 bytes (not offered)")}, fs_frames, "uhci",
         False, {"camera_listing", "MJPEG", "MJPG_AGN"}),
        ({**fs, "LOG": log}, fs_frames, "uhci", False, {"camera_refusals"}),
        ({**fs, "YUY2": head + "The driver refused the call (error 9).\n"}, fs_frames, "uhci", False, {"YUY2"}),
        ({**fs, "LOG": log + (new_line + "\r\n") * 2}, fs_frames, "ohci", False, set()),
        ({**fs, "LOG": log + old_line + "\n"}, fs_frames, "ohci", False, {"camera_refusals"}),
        ({**fs, "LOG": log + old_line + "\n" + new_line + "\n"}, fs_frames, "uhci", False, set()),
        ({**fs, "LOG": log + "dos: camera mode needs 98 ms of queue; see /RTC\n"}, fs_frames, "uhci", False,
         {"camera_refusals"}),
        ({**fs, "LOG": log + pool_line + "\n"}, fs_frames, "uhci", False, {"camera_refusals"}),
        ({**fs, "LOG": fs["LOG"] + pool_line + "\n"}, fs_frames, "uhci", False, {"camera_refusals"}),
        (files, frames, "ohci", False, {"camera_listing", "camera_refusals"} | yuy2),
        (fs, fs_frames, "ehci", False, {"camera_listing", "camera_refusals"} | yuy2),
        ({**files, "LOG": log + new_line + "\n"}, frames, "xhci", False, {"camera_refusals"}),
        ({**files, "LOG": log + old_line + "\n"}, frames, "ehci", False, {"camera_refusals"}),
        ({**files, "LOG": log + pool_line + "\n"}, frames, "ehci", False, {"camera_refusals"}),
        (files, frames, "uhci", True, set()),
        ({**files, "LOG": log + new_line + "\n"}, frames, "uhci", True, {"camera_refusals"}),
        ({**files, "LOG": log + old_line + "\n"}, frames, "ohci", True, {"camera_refusals"}),
        (fs, fs_frames, "uhci", True, {"camera_listing", "camera_refusals"} | yuy2),
    ]
    # --big 2,4: at high speed the YUY2 mode refused for its buffers, and the MJPEG mode captured in every
    # pool though the listing offers it in the largest alone; at full speed the YUY2 mode refused on the
    # bus's rate and the MJPEG mode offered and captured in either.
    big = (("BIGY", 2, "BIGY.BMP"), ("BIGJ", 4, "BIGJ.JPG"))
    big_modes = {index: MODES[index] for index in (2, 4)}
    small_pool = {"CLIST": f"Camera 1: {CAMERA}\n  Mode 2: YUY2 640 x 480, 0 bytes (not offered)\n"
                           "  Mode 4: MJPEG 640 x 480, 0 bytes (not offered)\n",
                  "BIGY": refused, "BIGJ": head, "EL": "CLIST 0\nBIGY 3\nBIGJ 0\nLOG 0",
                  "LOG": log + pool_line + "\n", "DONE": DONE}
    large_pool = {**small_pool, "CLIST": small_pool["CLIST"].replace(
                      "Mode 4: MJPEG 640 x 480, 0 bytes (not offered)", "Mode 4: MJPEG 640 x 480, 614400 bytes"),
                  "LOG": log + most_line + "\n"}
    slow_bus = {**large_pool, "LOG": log + old_line + "\n"}
    big_jpg = {"BIGJ.JPG": picture("JPEG", (640, 480))}
    big_cases = [
        (small_pool, big_jpg, "ehci", POOL_DEFAULT, set()),
        (small_pool, big_jpg, "xhci", POOL_DEFAULT, set()),
        (large_pool, big_jpg, "ehci", POOL_MAX, set()),
        (large_pool, big_jpg, "xhci", POOL_MAX, set()),
        (slow_bus, big_jpg, "uhci", POOL_MAX, set()),
        (slow_bus, big_jpg, "ohci", POOL_DEFAULT, set()),
        ({**small_pool, "LOG": log}, big_jpg, "ehci", POOL_DEFAULT, {"camera_refusals"}),
        ({**small_pool, "LOG": log + old_line + "\n"}, big_jpg, "ehci", POOL_DEFAULT, {"camera_refusals"}),
        ({**small_pool, "LOG": small_pool["LOG"] + old_line + "\n"}, big_jpg, "ehci", POOL_DEFAULT,
         {"camera_refusals"}),
        ({**small_pool, "LOG": small_pool["LOG"] + pool_line + "\n"}, big_jpg, "ehci", POOL_DEFAULT,
         {"camera_refusals"}),
        ({**small_pool, "LOG": small_pool["LOG"].replace("6592", "6912")}, big_jpg, "ehci", POOL_DEFAULT,
         {"camera_refusals"}),
        ({**small_pool, "BIGY": head}, big_jpg, "xhci", POOL_DEFAULT, {"BIGY"}),
        ({**small_pool, "BIGJ": refused, "EL": "CLIST 0\nBIGY 3\nBIGJ 3\nLOG 0"}, {}, "ehci", POOL_DEFAULT,
         {"BIGJ"}),
        (small_pool, big_jpg, "ehci", POOL_MAX, {"camera_listing", "BIGJ", "camera_refusals"}),
        (large_pool, big_jpg, "ehci", POOL_DEFAULT, {"camera_listing", "camera_refusals"}),
        ({**large_pool, "LOG": small_pool["LOG"]}, big_jpg, "ehci", POOL_MAX, {"camera_refusals"}),
        (large_pool, {}, "xhci", POOL_MAX, {"BIGJ"}),
        (large_pool, big_jpg, "uhci", POOL_MAX, {"camera_refusals"}),
    ]
    for number, (texts, pictures, hc, pool, expected) in enumerate(big_cases, 1):
        checks = judge(texts, pictures, hc, False, big_modes, big, pool)
        failed = {name for name, check in checks.items() if check["status"] == "FAIL"}
        if failed != expected:
            print(f"camrun self-test big case {number}: expected {sorted(expected)}, got {sorted(failed)}")
            wrong += 1
    # usb-uvc's own list at full speed: YUY2 160 x 120 captured, a listing without it wrong.
    own_cases = [
        (files, frames, "uhci", False, set()),
        (files, frames, "ohci", False, set()),
        ({**files, "LOG": log + old_line + "\n"}, frames, "uhci", False, {"camera_refusals"}),
        (fs, fs_frames, "uhci", False, {"camera_listing", "camera_refusals"} | yuy2),
    ]
    for number, (texts, pictures, hc, bulk, expected) in enumerate(own_cases + full_cases, 1):
        FULL_SPEED_REFUSED = {2} if number <= len(own_cases) else {0, 1, 2}
        checks = judge(texts, pictures, hc, bulk)
        failed = {name for name, check in checks.items() if check["status"] == "FAIL"}
        if failed != expected:
            print(f"camrun self-test controller case {number}: expected {sorted(expected)}, got {sorted(failed)}")
            wrong += 1
    FULL_SPEED_REFUSED = {2}
    for number, (texts, pictures, expected) in enumerate(cases, 1):
        checks = judge({**files, **texts}, {**frames, **pictures})
        failed = {name for name, check in checks.items() if check["status"] == "FAIL"}
        if failed != expected or checks["idle_stop"]["status"] != "SKIP":
            print(f"camrun self-test case {number}: expected {sorted(expected)}, got {sorted(failed)}")
            wrong += 1
    use = pool_use("dos: figures: heap 487504, of 1572864, peak 500000, allocations 48, frees 0, DMA pages 59, of 576, reused 0\n"
                   "heap 100, of 1572864, peak 600000, allocations 1, frees 0, DMA pages 70, of 576, reused 0")
    if use != {"heap_peak": 600000, "heap_size": 1572864, "dma_pages_most": 70, "dma_pages": 576, "streaming": True}:
        print("camrun self-test: the pool figures are not read")
        wrong += 1
    print(f"camrun self-test: {len(cases) + len(own_cases) + len(full_cases) + len(big_cases) + 1} cases, {wrong} wrong")
    return int(bool(wrong))


if __name__ == "__main__":
    sys.exit(main())
