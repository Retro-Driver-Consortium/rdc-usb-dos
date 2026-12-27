#!/usr/bin/env python3
r"""Read the Windows 3.1 camera and its DOS setup in a QEMU overlay.

    python -B wincamrun.py --scenario live|install --base DISK.IMG
        --system msdos622 --driver OUTDIR --run RUNDIR
        [--hc uhci|ohci|ehci|xhci] [--qemu EXE] [--port N] [--nasm EXE]

OUTDIR is the build's out directory. The live run needs dos/RDCUDOS.SYS,
dos/RDCUCORE.BIN and win/RDCUCAM.EXE. The install run also needs
dos/RDCUINS.EXE, dos/RDCUUNI.EXE and win/RDCUGRP.EXE. The base must have
MS-DOS 6.22 and Windows 3.1 with Program Manager in C:\WINDOWS. Use
QEMU with usb-uvc and its companion qemu-img, and Python with pyfatfs.
--nasm is accepted for runner compatibility; no guest helper is assembled.
--self-test runs the host checks with synthetic data and no QEMU.
"""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import struct
import time


CAMERA = "/win/RDCUCAM.EXE"
CORE = ("/dos/RDCUDOS.SYS", "/dos/RDCUCORE.BIN")
INSTALL_FILES = ("/dos/RDCUINS.EXE", "/dos/RDCUUNI.EXE", "/dos/RDCUSBD.INI", "/win/RDCUGRP.EXE")
WIN_INI = "/WINDOWS/WIN.INI"
PHOTO = "/CAMSHOT/PHOTO001.BMP"
CAM_COMMAND = r"C:\RDCU\RDCUCAM.EXE"
GROUP_CAMERA = r"C:\RDCUSB\RDCUCAM.EXE"
GROUP_HELPER = r"C:\RDCUSB\RDCUGRP.EXE"

BOOT = "DOS reached the boot marker"
STOP = "QEMU stopped cleanly"
DRIVER = "DOS driver banner"
PREVIEW = "Camera preview shows a picture"
EXISTS = "Photo exists in the configured folder"
BMP = "Photo is a complete 24-bit BMP"
PIXELS = "Photo pixels are non-uniform"
SETUP = "DOS installer returned success"
COPIED = "Installed camera matches the package"
CONFIG = "Installed CONFIG.SYS loads RDCUDOS.SYS"
ITEM = "RDC USB group request contains the Camera item"
HELPER = "WIN.INI schedules the RDC USB group helper"
UNDO = "DOS uninstaller returned success"
REMOVED = "Uninstaller removed the installed camera"
CHECKS = {
    "live": (BOOT, DRIVER, PREVIEW, EXISTS, BMP, PIXELS, STOP),
    "install": (BOOT, SETUP, COPIED, CONFIG, ITEM, HELPER, UNDO, REMOVED, STOP),
}



def pool_max_kb():
    """/POOL:n's most in KB, from the key table src/dos/rdcuikey.inc (no figure of it is kept in a test)."""
    inc = Path(__file__).resolve().parents[2] / "src" / "dos" / "rdcuikey.inc"
    m = re.search(r"^RDCU_INI_DOSPOOLKB_MAX\s+equ\s+(\d+)", inc.read_text(encoding="ascii"), re.M)
    if not m:
        raise SystemExit("no RDCU_INI_DOSPOOLKB_MAX in " + str(inc))
    return int(m.group(1))

def bmp_info(data):
    """Read the uncompressed, bottom-up BITMAPINFOHEADER from photo_open."""
    if len(data) < 54:
        raise ValueError("short BMP header")
    magic, size, reserved, offset = struct.unpack_from("<2sIII", data)
    dib, w, h, planes, depth, compression, image = struct.unpack_from("<IiiHHII", data, 14)
    if (magic, reserved, offset, dib, planes, depth, compression) != (b"BM", 0, 54, 40, 1, 24, 0):
        raise ValueError("unexpected BMP header")
    if w <= 0 or h <= 0:
        raise ValueError("invalid BMP dimensions")
    stride = (w * 3 + 3) & ~3
    if size != len(data) or image != stride * h or size != offset + image:
        raise ValueError("incomplete or inconsistent BMP pixel array")
    first = data[offset:offset + 3]
    # Ignore stride padding and compare entire BGR pixels. A solid red
    # image has varied channel bytes but only one pixel value.
    varied = any(data[y:y + w * 3] != first * w for y in range(offset, size, stride))
    return w, h, varied


def preview_crop(pixels):
    w, h, rows, bpp = pixels
    # The app starts centered with the preview below its controls and above
    # its status line (place_ctls). Keep the middle of that area even at VGA.
    return [row[w // 4 * bpp:3 * w // 4 * bpp] for row in rows[h // 3:2 * h // 3]], bpp


def preview_stats(crop):
    rows, bpp = crop
    varied_rows = 0
    for row in rows:
        colors = Counter(row[x:x + bpp] for x in range(0, len(row), bpp))
        # At least 10% of a row must depart from its dominant color.
        if colors and 10 * (sum(colors.values()) - max(colors.values())) >= len(row) // bpp:
            varied_rows += 1
    return varied_rows


def read_preview(frames, desktop):
    """Compare same-size central crops, using Program Manager as a control."""
    stats = []
    for rows, bpp in frames:
        base, base_bpp = desktop
        if bpp != base_bpp or len(rows) != len(base) or any(len(a) != len(b) for a, b in zip(rows, base)):
            continue
        varied = preview_stats((rows, bpp))
        changed = sum(a[x:x + bpp] != b[x:x + bpp] for a, b in zip(rows, base)
                      for x in range(0, len(a), bpp))
        total = sum(len(row) // bpp for row in rows)
        # Half the rows must show detail, and at least a tenth of the crop
        # must differ from the desktop. This rejects the app's single-line
        # waiting/error messages, window chrome and a small pointer change.
        stats.append({"varied_rows": varied, "rows": len(rows), "changed_from_desktop": changed,
                      "pixels": total, "picture": bool(total and 2 * varied >= len(rows)
                                                      and 10 * changed >= total)})
    return stats


def camera_requested(items):
    entries = [entry.partition("|") for entry in (items or "").split(";")]
    paths = [command.strip().upper() for title, sep, command in entries
             if sep and title.strip().casefold() == "camera"]
    return paths == [GROUP_CAMERA]


def dos_line(config):
    return bool(re.search(rb"(?im)^[ \t]*DEVICE(?:HIGH)?[ \t]*=[ \t]*C:\\RDCUSB\\RDCUDOS\.SYS"
                          rb"(?=[ \t\r\n]|\Z)", config or b""))


def prepare(g, h, r):
    a = g.a
    h.make_disk(a.base, g.disk, a.qemu)
    flags = a.scenario == "live"
    cfg = h.config_sys(a.system, "raw", driver=flags)
    if flags:
        # Leave room for the frame buffers and the bulk stream in the DOS pool.
        cfg = cfg.replace("RDCUDOS.SYS", "RDCUDOS.SYS /POOL:%d" % pool_max_kb())
    files = {"/CONFIG.SYS": cfg.encode("ascii"), "/AUTOEXEC.BAT": h.autoexec(a.system).encode("ascii")}
    win_ini = h.get_file(g.disk, WIN_INI)
    if not win_ini:
        raise ValueError("the base must contain C:\\WINDOWS\\WIN.INI")
    _, fs = h._overlay_fs(g.disk, True)
    try:
        reserved = ("/CAMSHOT",) if flags else ("/CAMPAK", "/RDCUSB")
        if any(fs.exists(path) for path in reserved):
            raise ValueError("the base already contains a camera test or installation directory")
    finally:
        fs.close()

    inputs = CORE + (CAMERA,)
    if flags:
        dirs = ("/CAMSHOT",)
        pkg = "/RDCU"
        ini = r.ini_set(win_ini.decode("cp437"), "windows", "load", "")
        ini = r.ini_set(ini, "windows", "run", CAM_COMMAND)
        ini = r.ini_set(ini, "RdcUsbCam", "RdcUsbCamFolder", r"C:\CAMSHOT")
        files[WIN_INI] = ini.encode("cp437")
    else:
        dirs = ("/CAMPAK",)
        pkg = "/CAMPAK"
        inputs += INSTALL_FILES
        # Keep the installed bytes and INI edits as DOS copies before removal.
        # Each command's completion marker is emitted only after it returns 0.
        batch = [
            "@ECHO OFF",
            r"C:\CAMPAK\RDCUINS.EXE /ALL /STD > C:\CAMPAK\INSTALL.TXT",
            "IF ERRORLEVEL 1 GOTO DONE",
            r"ECHO OK>C:\CAMPAK\INST.OK",
            r"COPY /B C:\RDCUSB\RDCUCAM.EXE C:\CAMPAK\CAMERA.SAV > NUL",
            r"COPY /B C:\CONFIG.SYS C:\CAMPAK\CONFIG.SAV > NUL",
            r"COPY /B C:\WINDOWS\WIN.INI C:\CAMPAK\WIN.SAV > NUL",
            r"C:\CAMPAK\RDCUUNI.EXE /Y > C:\CAMPAK\REMOVE.TXT",
            "IF ERRORLEVEL 1 GOTO DONE",
            r"ECHO OK>C:\CAMPAK\UNDO.OK",
            ":DONE",
            "ECHO CAMSET DONE",
        ]
        files["/CAMPAK/CAMSET.BAT"] = ("\r\n".join(batch) + "\r\n").encode("ascii")

    for path in inputs:
        source = Path(a.driver, path.lstrip("/"))
        data = source.read_bytes()
        if not data:
            raise ValueError("empty build file: %s" % source)
        files[pkg + "/" + source.name] = data
    h.put_files(g.disk, files, overlay_dirs=dirs)
    return files[pkg + "/RDCUCAM.EXE"]


def live(g, h, r):
    controllers, ports = r.layout(g.a.hc, 3)
    kbd, mouse, cam = ports
    g.start(["secondary-vga,id=vga1"] + controllers + [
        "usb-kbd,id=kbd,bus=hc0.0,port=" + kbd + ",display=vga1",
        "usb-mouse,id=ptr,bus=hc0.0,port=" + mouse,
        "usb-uvc,id=cam,bus=hc0.0,port=" + cam + ",bulk=on",
    ])
    _, g.ck[BOOT] = g.wait_screen(re.escape(h.MARK), 300, "dos-boot")
    g.ck[DRIVER] = h.BANNER4 in g.log()
    if not g.ck[BOOT]:
        return
    g.type(None, g.a.wincmd + "\n")
    time.sleep(g.a.win_wait)

    def capture(label):
        return preview_crop(r.png_pixels(r.png_shot(g, label)))

    frames = []
    for n in range(5):
        frames.append(capture("live-%d" % (n + 1)))
        time.sleep(2)
    # WIN.INI loaded the first instance. Close it before asking Program
    # Manager to start the documented /SNAP command for the next picture.
    g.press(None, "alt", "f4")
    time.sleep(3)
    stats = read_preview(frames, capture("program-manager"))
    g.ob["preview samples"] = stats
    g.ck[PREVIEW] = sum(s["picture"] for s in stats) >= 2
    g.press(None, "alt", "f")
    time.sleep(1)
    g.press(None, "r")
    time.sleep(1)
    r.png_shot(g, "run-dialog")
    g.type(None, CAM_COMMAND + " /SNAP /QUIT")
    g.press(None, "ret")
    time.sleep(g.a.win_wait)
    r.png_shot(g, "after-snap")


def install(g, h):
    g.start([])
    _, g.ck[BOOT] = g.wait_screen(re.escape(h.MARK), 300, "dos-boot")
    if g.ck[BOOT]:
        g.type(None, "C:\\CAMPAK\\CAMSET.BAT\n")
        _, done = g.wait_screen(r"^CAMSET DONE\s*$", 180, "dos-setup")
        if not done:
            g.ob["installer batch"] = "completion marker missing"


def inspect(g, h, package_camera):
    if g.a.scenario == "live":
        data = h.get_file(g.disk, PHOTO)
        g.ck[EXISTS] = data is not None
        if data is not None:
            g.ob["photo bytes"] = len(data)
            try:
                w, height, varied = bmp_info(data)
            except ValueError as exc:
                g.ob["photo error"] = str(exc)
            else:
                g.ck[BMP] = True
                g.ck[PIXELS] = varied
                g.ob["photo dimensions"] = [w, height]
        return

    from instrun import ini_value

    _, fs = h._overlay_fs(g.disk, True)
    try:
        def saved(name):
            path = "/CAMPAK/" + name
            return fs.readbytes(path) if fs.isfile(path) else b""

        g.ck[SETUP] = saved("INST.OK").strip() == b"OK"
        g.ck[COPIED] = saved("CAMERA.SAV") == package_camera
        g.ck[CONFIG] = dos_line(saved("CONFIG.SAV"))
        ini = saved("WIN.SAV")
        items = ini_value(ini, "RdcUsbGroup", "RdcUsbGroupItems")
        run = ini_value(ini, "windows", "run") or ""
        g.ob["group items"] = items
        g.ob["group startup"] = run
        g.ck[ITEM] = camera_requested(items)
        g.ck[HELPER] = GROUP_HELPER in run.upper().split()
        g.ck[UNDO] = saved("UNDO.OK").strip() == b"OK"
        g.ck[REMOVED] = g.ck[COPIED] and g.ck[UNDO] and not fs.exists("/RDCUSB/RDCUCAM.EXE")
        for name in ("INSTALL.TXT", "REMOVE.TXT"):
            g.ob[name] = saved(name).decode("cp437").splitlines()
    finally:
        fs.close()


def self_test():
    def bitmap(pixels):
        row = pixels + b"\xff\xff"
        return (struct.pack("<2sIII", b"BM", 54 + len(row), 0, 54)
                + struct.pack("<IiiHHII16x", 40, 2, 1, 1, 24, 0, len(row)) + row)

    red = b"\x00\x00\xff"
    blue = b"\xff\x00\x00"
    good = bitmap(red + blue)
    assert bmp_info(good) == (2, 1, True)
    assert bmp_info(bitmap(red * 2)) == (2, 1, False)
    for bad in (good[:-1], good[:28] + b"\x20" + good[29:], b"BM"):
        try:
            bmp_info(bad)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid BMP accepted")
    assert camera_requested("Read Me|NOTEPAD;Camera|" + GROUP_CAMERA.lower())
    assert not camera_requested("Camera|" + GROUP_CAMERA + ".OLD")
    assert not camera_requested("Preview|" + GROUP_CAMERA)
    assert not camera_requested(("Camera|" + GROUP_CAMERA + ";") * 2)
    assert dos_line(b"DEVICEHIGH = C:\\RDCUSB\\RDCUDOS.SYS /V\r\n")
    assert not dos_line(b"REM DEVICE=C:\\RDCUSB\\RDCUDOS.SYS\r\n")
    assert not dos_line(b"DEVICE=C:\\RDCUSB\\RDCUDOS.SYS.OLD\r\n")
    solid = (4, 12, [red * 4] * 12, 3)
    bars = (4, 12, [red * 2 + blue * 2] * 12, 3)
    text = (4, 12, [red * 4] * 5 + [red * 2 + blue * 2] + [red * 4] * 6, 3)
    desktop, picture, message = [preview_crop(frame) for frame in (solid, bars, text)]
    stats = read_preview([picture, desktop, message], desktop)
    assert [sample["picture"] for sample in stats] == [True, False, False]
    print("Host checks passed (BMP, preview and installer evidence).")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--scenario", choices=CHECKS)
    ap.add_argument("--base")
    ap.add_argument("--system", choices=["msdos622"])
    ap.add_argument("--driver")
    ap.add_argument("--run")
    ap.add_argument("--hc", choices=("uhci", "ohci", "ehci", "xhci"), default="uhci")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4910)
    ap.add_argument("--nasm")
    ap.add_argument("--wincmd", default=r"C:\WINDOWS\WIN /S")
    ap.add_argument("--win-wait", type=int, default=45, help="seconds for Windows startup and for /SNAP")
    a = ap.parse_args()
    if a.self_test:
        self_test()
        return 0
    for option in ("scenario", "base", "system", "driver", "run"):
        if not getattr(a, option):
            ap.error("--%s is required" % option)
    if a.win_wait < 1:
        ap.error("--win-wait must be positive")
    if a.scenario == "live":
        modes = [part.upper() for part in a.wincmd.split() if part.startswith("/")]
        if modes != ["/S"]:
            ap.error("--wincmd must start Windows with /S")

    import hostrun as H
    import readrun as R

    # Reuse the guest transport without readrun's unrelated test binaries.
    a.mem = "raw"
    a.switches = ""
    a.cpu, a.ram, a.key_scale, a.smm = "pentium", 32, 1.0, "auto"
    a.trace, a.qemu_arg = [], []
    for name in ("cdrom", "ctmouse", "windrv", "dos4gw", "cwsdpmi", "hdpmi32",
                 "djgpp_exe", "hxrt", "floppy"):
        setattr(a, name, None)
    g = R.Guest(a)
    g.ck.update(dict.fromkeys(CHECKS[a.scenario], False))
    try:
        camera = prepare(g, H, R)
        try:
            if a.scenario == "live":
                live(g, H, R)
            else:
                install(g, H)
        finally:
            g.stop()
            g.ck[STOP] = g.r["qemu_stopped_cleanly"]
        inspect(g, H, camera)
    except Exception as exc:
        g.ob["error"] = "%s: %s" % (type(exc).__name__, exc)

    g.r["checks"] = {name: "PASS" if ok else "FAIL" for name, ok in g.ck.items()}
    summary = json.dumps(g.r, indent=2)
    Path(g.dir, "result.json").write_text(summary + "\n", encoding="ascii")
    for name, status in g.r["checks"].items():
        print("%s  %s" % (status, name))
    if "error" in g.ob:
        print(g.ob["error"])
    return 0 if all(g.ck.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
