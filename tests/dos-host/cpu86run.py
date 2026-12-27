#!/usr/bin/env python3
"""cpu86run.py - one reading of RDCUDOS.SYS on a processor it does not support, an 8088 or a
286, in 86Box (design record 0013, section 3.3).

Test code, not a driver of this project. A 360 KB floppy is made in the run's folder from
MS-DOS 6.22's first setup disk (only read): its boot sector with a 360 KB disk's BPB, IO.SYS,
MSDOS.SYS and COMMAND.COM, the driver, and VDUMP.COM (vdump.asm), with CONFIG.SYS loading the
driver and AUTOEXEC.BAT that runs VDUMP, which writes the text screen to SCREEN.BIN, and then
writes DONE.TXT. 86Box is started with a configuration of its own in the run's folder, closed
after --seconds, and the floppy's image read: a run that DOS came through has DONE.TXT, and
SCREEN.BIN holds what the driver printed. --before: the driver as it was, where that is not
expected, is recorded, not judged. Every path is an argument; nothing here names a machine.
Python 3, standard library only.

    python cpu86run.py --disk1 DISK1.IMG --driver RDCUDOS.SYS --nasm EXE --box 86Box.exe
        --cpu 8088|286|386 --run RUNDIR [--roms DIR] [--seconds N] [--before]
"""

import argparse
import json
import os
import re
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))

MACHINES = {
    "8088": dict(machine="ibmxt86", family="8088", speed=4772728, mem=640, nvr=None),
    "8086": dict(machine="ibmxt86", family="8086", speed=8000000, mem=640, nvr=None),
    "286": dict(machine="ibmat", family="286", speed=8000000, mem=512, nvr="ibm5170_111585.nvr"),
}


def fat12_read(d, name):
    """a file of a FAT12 1.44 MB image's root directory"""
    spf, rsv, nfat, nroot, spc = struct.unpack_from("<H", d, 22)[0], struct.unpack_from("<H", d, 14)[0], d[16], \
        struct.unpack_from("<H", d, 17)[0], d[13]
    root = (rsv + nfat * spf) * 512
    data = root + nroot * 32
    fat = d[rsv * 512:(rsv + spf) * 512]
    for i in range(nroot):
        e = d[root + i * 32:root + i * 32 + 32]
        if e[:11] == name:
            c, size = struct.unpack_from("<HI", e, 26)
            out = b""
            while c < 0xFF8:
                out += d[data + (c - 2) * spc * 512:data + (c - 1) * spc * 512]
                v = fat[c * 3 // 2] | fat[c * 3 // 2 + 1] << 8
                c = v >> 4 if c & 1 else v & 0xFFF
            return out[:size], e[11]
    raise SystemExit("no %s on the disk" % name)


def floppy360(boot, files):
    """files: [(11-byte name, bytes, attribute)], contiguous, in order"""
    spc, nroot, spf = 2, 112, 2
    img = bytearray(720 * 512)
    bs = bytearray(boot)
    struct.pack_into("<HBHBHHBHHHI", bs, 11, 512, spc, 1, 2, nroot, 720, 0xFD, spf, 9, 2, 0)
    img[0:512] = bs
    fat = [0xFFD, 0xFFF]
    root = (1 + 2 * spf) * 512
    data = root + nroot * 32
    for i, (name, b, attr) in enumerate(files):
        n = (len(b) + spc * 512 - 1) // (spc * 512)
        c = len(fat)
        fat += [c + k + 1 for k in range(n - 1)] + ([0xFFF] if n else [])
        struct.pack_into("<11sB10sHHHI", img, root + i * 32, name, attr, b"", 0, 0x21, c if n else 0, len(b))
        at = data + (c - 2) * spc * 512
        if at + len(b) > len(img):
            raise SystemExit("the floppy is full")
        img[at:at + len(b)] = b
    f = bytearray(spf * 512)
    for c, v in enumerate(fat):
        o = c * 3 // 2
        if c & 1:
            f[o] = f[o] & 0x0F | (v & 0xF) << 4
            f[o + 1] = v >> 4
        else:
            f[o] = v & 0xFF
            f[o + 1] = f[o + 1] & 0xF0 | v >> 8
    for k in range(2):
        img[(1 + k * spf) * 512:(1 + (k + 1) * spf) * 512] = f
    return bytes(img)


def floppy360_read(d, name):
    root = 5 * 512
    for i in range(112):
        e = d[root + i * 32:root + i * 32 + 32]
        if e[:11] == name:
            c, size = struct.unpack_from("<HI", e, 26)
            out = b""
            while 2 <= c < 0xFF8:
                out += d[root + 112 * 32 + (c - 2) * 1024:root + 112 * 32 + (c - 1) * 1024]
                o = 512 + c * 3 // 2
                v = d[o] | d[o + 1] << 8
                c = v >> 4 if c & 1 else v & 0xFFF
            return out[:size]
    return None


def cmos():
    """an AT's CMOS: one 360 KB drive, no hard disk, 512 KB and no extended memory, CGA 80 columns"""
    b = bytearray(64)
    b[0x00:0x0A] = bytes([0, 0, 0, 0, 0, 0, 1, 1, 1, 0x80])
    b[0x0A], b[0x0B], b[0x0D] = 0x26, 0x02, 0x80
    b[0x10] = 0x10
    b[0x14] = 0x21
    b[0x15], b[0x16] = 0x00, 0x02
    b[0x32] = 0x19
    s = sum(b[0x10:0x2E])
    b[0x2E], b[0x2F] = s >> 8 & 0xFF, s & 0xFF
    return bytes(b)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--disk1", required=True)
    ap.add_argument("--driver", required=True)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--box", required=True)
    ap.add_argument("--roms", default="")
    ap.add_argument("--cpu", required=True, choices=sorted(MACHINES))
    ap.add_argument("--run", required=True)
    ap.add_argument("--seconds", type=int, default=180)
    ap.add_argument("--before", action="store_true")
    a = ap.parse_args()
    run = os.path.abspath(a.run)
    os.makedirs(os.path.join(run, "nvr"), exist_ok=True)
    com = os.path.join(run, "VDUMP.COM")
    subprocess.check_call([a.nasm, "-f", "bin", "-o", com, os.path.join(HERE, "vdump.asm")])
    with open(a.disk1, "rb") as f:
        d1 = f.read()
    with open(a.driver, "rb") as f:
        drv = f.read()
    with open(com, "rb") as f:
        vd = f.read()
    sysf = [(n,) + fat12_read(d1, n) for n in (b"IO      SYS", b"MSDOS   SYS", b"COMMAND COM")]
    cfg = b"DEVICE=A:\\RDCUDOS.SYS\r\nLASTDRIVE=Z\r\n"
    auto = b"@ECHO OFF\r\nVDUMP\r\nMEM /C > MEMC.TXT\r\nECHO done> DONE.TXT\r\n"
    files = [(n, b, at) for n, b, at in sysf] + [
        (b"CONFIG  SYS", cfg, 0x20), (b"AUTOEXECBAT", auto, 0x20),
        (b"VDUMP   COM", vd, 0x20), (b"RDCUDOS SYS", drv, 0x20)]
    img = os.path.join(run, "floppy.img")
    with open(img, "wb") as f:
        f.write(floppy360(d1[:512], files))
    m = MACHINES[a.cpu]
    with open(os.path.join(run, "86box.cfg"), "w") as f:
        f.write("[Machine]\nmachine = %s\ncpu_family = %s\ncpu_speed = %d\ncpu_multi = 1\ncpu_use_dynarec = 0\n"
                "fpu_type = none\nmem_size = %d\n\n[Video]\ngfxcard = cga\n\n[Floppy and CD-ROM drives]\n"
                "fdd_01_type = 525_2dd\nfdd_01_fn = floppy.img\nfdd_02_type = none\n\n[General]\nconfirm_exit = 0\n"
                "vid_renderer = qt_software\n\n[Input devices]\nmouse_type = none\n"
                % (m["machine"], m["family"], m["speed"], m["mem"]))
    if m["nvr"]:
        with open(os.path.join(run, "nvr", m["nvr"]), "wb") as f:
            f.write(cmos())
    cmd = [a.box, "-P", run] + (["-R", a.roms] if a.roms else [])
    p = subprocess.Popen(cmd, cwd=run)
    t = time.time()
    done = None
    try:
        while time.time() - t < a.seconds and p.poll() is None:
            time.sleep(3)
            with open(img, "rb") as f:
                d = f.read()
            done = floppy360_read(d, b"DONE    TXT")
            if done:
                time.sleep(3)
                break
    finally:
        p.terminate()
        p.wait(30)
    with open(img, "rb") as f:
        d = f.read()
    scr = floppy360_read(d, b"SCREEN  BIN")
    rows = []
    if scr:
        for i in range(25):
            rows.append("".join(chr(x) if 32 <= x < 127 else " " for x in scr[i * 160:i * 160 + 160:2]).rstrip())
        rows = [r for r in rows if r]
    res = {"cpu": a.cpu, "machine": m["machine"], "seconds": round(time.time() - t),
           "DOS came through": bool(done), "screen": rows,
           "processor test of vdump": next((r for r in rows if r.startswith("VDUMP")), None)}
    said = any(re.search(r"RDCUDOS: 386 or later required", r) for r in rows)
    res["the message"] = said
    ok = bool(done) and said
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(res, f, indent=1)
    print(json.dumps(res, indent=1))
    sys.exit(0 if ok or a.before else 1)


if __name__ == "__main__":
    main()
