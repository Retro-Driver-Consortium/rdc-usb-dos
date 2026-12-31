#!/usr/bin/env python3
"""bootrun.py - one reading in QEMU of the loader's boot sector and FAT reader (src/boot;
design record 0017, section 10.1).

Test code, not a driver of this project. It uses hostrun.py's helpers (tests/dos-host). A copy
of a floppy or of a hard disk (both only read) is made in the run folder; its FAT12 or FAT16
file system's boot sector is given the code of RDCUBS.BIN around its own BPB, as the maker is
to do (record 0017, section 9), and its root directory RDCUBOOT.BIN, the test's program
btpay.asm beside this file padded to --pay bytes with its length in its last four, and
RDCUCORE.BIN, --core bytes of a seeded pattern (files of the copy are deleted, largest first,
where the room is short). QEMU starts from it with SeaBIOS; the program writes its lines to
COM1 (a file here), and the reading passes when its own length and CRC-32, the BPB's
acceptance, RDCUCORE.BIN's length and CRC-32 and a name on no disk not found are as written.

--case nofile: the copy without RDCUBOOT.BIN, and behind it as the second boot device a qcow2
overlay of --next (a DOS's disk, only read): the boot sector's line read from the screen, a key
sent, and SeaBIOS's log must then say that it starts from the hard disk (record 0017, B5).

--case loader (record 0017, section 10.2, step 2): the floppy's RDCUBOOT.BIN is --loader (the
build's, its CRC-32 written) and its RDCUCORE.BIN --core-file (the build's), else a stand-in
with a header the loader accepts; the hard disk is a qcow2 overlay of --next, a DOS of
--system (msdos622 or fd14) given a CONFIG.SYS with its XMS driver (HIMEM.SYS, HIMEMX.EXE) and
an AUTOEXEC.BAT that adds MEM /C's lines to MEMC.TXT in C:'s RDCU folder. The loader's line
of the memory kept is read from the screen, DOS's prompt waited for, and MEMC.TXT read from
the overlay after QEMU has closed it. --case measure: the same disk started by itself, with no floppy, for what
the XMS driver reports without the loader. What MEM reports is kept for the test record, not
judged here.

--case core (record 0017, section 10.3, step 3): as --case loader with the build's
RDCUCORE.BIN (--core-file, required) and, with --cfg, an RDCUBOOT.CFG of that text; a USB
stick, a qcow2 overlay of --stick, on a controller of --hc (uhci, ohci, ehci, xhci), present
from power on (--plug boot) or plugged by device_add once the loader's banner is on the screen
(--plug after, WINUSB's way, record 0017, section 10); --cpu gives QEMU's processor (486 for
one without a time stamp counter). Passes when the image's line of the disk it chose, the
line of its stop and the memory kept are shown and the hard disk's DOS reaches its prompt.
Not trialled.

--case serve (record 0017, section 10.4, step 4): the start floppy as --case core gives it, the
USB stick a qcow2 overlay of --stick (a DOS of --system, msdos622 or fd14, with a boot
signature), and --ide FAT16 disks made here on IDE (1 by default, 0 to 2), each with a mark
file; no hard disk of the DOS beside it. The loader serves the stick as drive 80h and DOS
starts from it; its AUTOEXEC.BAT counts the start, writes DIR, copies a 64 KB file on the
stick, reads each IDE disk's file to the stick and writes the 64 KB file to it (D: as 81h, E:
as 82h), then the mark. Passes when the loader's banner, the image's line of drive 80h and
the loader's line of its start are shown, no failure line of the loader, the mark reached
and every file read back on the host equal to what it is to be.
--case handover (section 10.5, step 5): the same with --driver as RDCUDOS.SYS in C:'s RDCU
folder, --core-file beside it, loaded by CONFIG.SYS, and CHKDSK C: in AUTOEXEC.BAT: the
driver's line of the take-over, then Ctrl+Alt+Del and the whole reading again (two starts),
the take-over in each (record 0017, section 10.5.1). With --undo
(--driver the test build's RDCUDOSF.SYS, whose INIT fails after the loader's stop): the
driver's lines of the take-over, of the failure, of drive 80h not served and served by
RDCUBOOT again, and not installed, in that order, DOS going on from the loader, one start.
With --mem 10 (QEMU's -m; 32 by default): the driver refused its extended memory before it
asks the loader, the loader serving on. --expect gives what is to be shown where --undo and
--mem do not say it. With --v86 (emm386 on msdos622, jemm on fd14; --case handover only; task
15.6) the USB disk's CONFIG.SYS loads the V86 memory manager before RDCUDOS.SYS: HIMEM.SYS and
EMM386.EXE RAM (VCPI is on unless NOVCPI turns it off) on MS-DOS 6.22, JEMMEX.EXE
alone (XMS and V86 manager in one) on FreeDOS 1.4, then DOS=HIGH,UMB; the loader serves drive 80h
in V86 mode through the manager's VCPI server until the driver takes it over, and the reading
passes as --case handover does and when the driver's report says that it was loaded in V86 mode
by VCPI (v86_config_sys, DRV_V86; the files of the manager are looked for on the USB disk before
QEMU starts).  The driver's lines are judged on port E9h's log as well as the screen
(the driver writes every line there); the loader's on the screen. disk_verdict holds the
checks, tests/boot/rigtest.py its self-test. Not trialled.

--bios stock-floppy-first (record 0017, section 10, way iii, and section 10.4.1): QEMU with its
stock SeaBIOS, the floppy first in the boot order and the sticks present from power on, so that
the BIOS numbers them itself. The reading then also checks the image's lines of the BIOS's hard
disks (the boot stick taken out of the numbers, no disk answered "not ready", no USB disk whose
controller the BIOS does not name), and, through tests/boot/bti13.asm run in the guest, INT 13h
08h's count and every kept disk's own number in every start (each start's probe is required and
judged). --stick2 HC gives a second USB stick, a FAT16 volume made here, on a controller of that
type other than --hc's (on one taken controller the image could choose either stick as drive
80h), present from boot and left to the BIOS with /NOXHCI, which --cfg must give, as the loader
reads it (its first 4,096 bytes, whole switches outside ';' comments), and must not give the
boot stick's own switch: its file is read through the number the loader kept it at. Each IDE
disk is a FAT16 volume made here with a mark file and a mark sector at LBA 2; the guest reads
that sector and writes a mark of its own at LBA 1, and the host finds both on the image after
the run. --cfg writes RDCUBOOT.CFG on the start floppy, as --case core does.

    python bootrun.py --image IMG --kind floppy|hd --bs RDCUBS.BIN --run RUNDIR
        [--case load|nofile] [--next DISK.IMG] [--qemu EXE] [--nasm EXE] [--port N]
        [--pay BYTES] [--core BYTES] [--make720|--make1440]
    python bootrun.py --case loader --image IMG --bs RDCUBS.BIN --loader RDCUBOOT.BIN
        [--core-file RDCUCORE.BIN] --next DISK.IMG --system msdos622|fd14 --run RUNDIR ...
    python bootrun.py --case measure --bs RDCUBS.BIN --next DISK.IMG --system msdos622|fd14
        --run RUNDIR ...
    python bootrun.py --case core --image IMG --bs RDCUBS.BIN --loader RDCUBOOT.BIN
        --core-file RDCUCORE.BIN --stick DISK.IMG --hc uhci|ohci|ehci|xhci [--plug boot|after]
        [--cpu MODEL] [--cfg TEXT] --next DISK.IMG --system msdos622|fd14 --run RUNDIR ...
    python bootrun.py --case serve|handover --image IMG|--make720|--make1440 --bs RDCUBS.BIN
        --loader RDCUBOOT.BIN --core-file RDCUCORE.BIN --stick DISK.IMG --hc uhci|ohci|ehci|xhci
        --system msdos622|fd14 [--driver RDCUDOS.SYS] [--undo] [--mem MB] [--ide N]
        [--bios stock-floppy-first] [--stick2 uhci|ohci|ehci|xhci] [--cfg TEXT]
        [--expect serve|taken|back|refused] [--plug boot|after] [--cpu MODEL]
        [--v86 emm386|jemm] --run RUNDIR ...
--make720: no --image; a 720 KB floppy made here by boottest.py's builder. --make1440: the same,
1.44 MB, for an RDCUCORE.BIN larger than a 720 KB floppy holds (885,248 bytes at rdc-usb-core
d3d0edf6, design record 0042).

The host integrity check (--case serve and handover): after the run the overlay's first MBR
partition is checked with fsck.fat -n in WSL. A leg PASSES (exit 0) only when every check is
true, the host fsck included. --host-fsck-deferred lets a host without the checker go on: the
check then reads "DEFERRED" (not true), result.json has ok false and incomplete true, an
"INCOMPLETE:" line is printed and the exit is 3. The run records the SHA-256 of its overlay, of
the overlay's base image and of the first partition it extracted. fsckover.py beside this file
later checks the saved overlay against that run's result.json (check_saved) and writes the
verdict into it; only then can the leg PASS.
Every path is an argument; nothing here names a machine. Python 3 with pyfatfs.
"""

import argparse
import hashlib
import json
import os
import random
import re
import struct
import subprocess
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dos-host"))
import rdcukit
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "dos-host"))
sys.path.insert(0, HERE)
from hostrun import Qmp, screen_text, fresh_run_dir, make_disk, part_offset, copy_new, PyFatFS  # noqa: E402
import hostrun  # noqa: E402
import boottest  # noqa: E402


def pattern(n, seed):
    r = random.Random(seed)
    return bytes(r.getrandbits(8) for _ in range(n))


def fat_kind(bs):
    """FAT12 or FAT16 by the cluster count of the BPB (refused otherwise)"""
    bps, spc, rsvd, nfats, roots, t16, _, spf = struct.unpack_from("<HBHBHHBH", bs, 11)
    t32 = struct.unpack_from("<I", bs, 32)[0]
    if bps != 512 or spc == 0 or spf == 0:
        return None
    total = t16 or t32
    data = total - rsvd - nfats * spf - (roots * 32 + 511) // 512
    n = data // spc
    return "FAT12" if n < 4085 else ("FAT16" if n < 65525 else None)


def last_cluster(bs):
    """the number of the volume's last data cluster by its BPB; a FAT's sectors may hold more
    entries than the volume has clusters (a 1.44 MB floppy: 3,072 entries, clusters 2 to 2,848)"""
    bps, spc, rsvd, nfats, roots, t16, _, spf = struct.unpack_from("<HBHBHHBH", bs, 11)
    total = t16 or struct.unpack_from("<I", bs, 32)[0]
    return (total - rsvd - nfats * spf - (roots * 32 + 511) // 512) // spc + 1


# RDCUBOOT.CFG's switches, as the loader's table has them (src/boot/rdcuboot.asm, cfg_tab): a
# name ending ':' takes a number after it, the others must be matched whole
CFG_TAB = ("/DISK:", "/WAIT:", "/S", "/D", "/COM1", "/NOXHCI", "/NOEHCI", "/NOOHCI",
           "/NOUHCI", "/NOROUTE", "/NOHIDE")
CFG_NO = {"uhci": "/NOUHCI", "ohci": "/NOOHCI", "ehci": "/NOEHCI", "xhci": "/NOXHCI"}


def cfg_options(text):
    """the switches in effect in RDCUBOOT.CFG as the loader reads it (src/boot/rdcuboot.asm,
    read_cfg): its first 4,096 bytes and none after the first NUL; each letter upper case; text
    from a ';' to the end of its line a comment (the ';' and the bytes after it made spaces, the
    line's LF kept); a switch its table entry matched whole, followed by the end of the text, a
    byte <= ' ' or '/', or its number where the entry ends ':'. None where there is no file.
    A pure function of the text."""
    if text is None:
        return set()
    b = bytearray(text.encode("ascii")[:4096].split(b"\x00")[0].upper())
    i = 0
    while i < len(b):
        if b[i] != ord(";"):
            i += 1
            continue
        while i < len(b) and b[i] != 0x0A:
            b[i] = 0x20
            i += 1
    out = set()
    i = 0
    while i < len(b):
        if b[i] == ord("/"):
            for name in CFG_TAB:
                nb = name.encode("ascii")
                if b.startswith(nb, i):
                    nxt = b[i + len(nb)] if i + len(nb) < len(b) else 0
                    if nb[-1] == ord(":") or nxt <= 0x20 or nxt == ord("/"):
                        out.add(name)
                        break
        i += 1
    return out


def stick2_refusal(hc, stick2, cfg):
    """what --stick2 on controller stick2 with --cfg may not do (None where it may): the
    loader's own reading of the configuration (cfg_options) must give the second stick's
    controller's /NO switch and not the boot stick's, so that the image can run only the boot
    stick's controller"""
    no2, no1 = CFG_NO[stick2], CFG_NO[hc]
    opts = cfg_options(cfg + "\r\n" if cfg else None)   # the file start_floppy writes
    if no2 in opts and no1 not in opts:
        return None
    return ("--stick2 needs %s in --cfg and not %s as the loader reads it (its first 4,096 "
            "bytes, a switch matched whole, text after ';' a comment): the image must run the "
            "boot stick's controller and leave the second stick's to the BIOS" % (no2, no1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image")
    ap.add_argument("--kind", choices=["floppy", "hd"], default="floppy")
    ap.add_argument("--make720", action="store_true")
    ap.add_argument("--make1440", action="store_true")
    ap.add_argument("--bs", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--case", choices=["load", "nofile", "loader", "measure", "core", "serve", "handover"],
                    default="load")
    ap.add_argument("--stick")
    ap.add_argument("--stick-tb", type=int, default=0, help="serve, handover: the USB disk made this many TB large")
    ap.add_argument("--uas-model", help="attach the boot disk through this high-speed USB SCSI bridge")
    ap.add_argument("--probe-edd", action="store_true", help="read drive 80h LBA 0 with INT 13h AH=42h")
    ap.add_argument("--host-fsck-deferred", action="store_true",
                    help="allow an unavailable host checker and save the overlays for checking elsewhere")
    ap.add_argument("--hc", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--plug", choices=["boot", "after"])
    ap.add_argument("--bios", choices=["stock-floppy-first"])
    ap.add_argument("--stick2", choices=["uhci", "ohci", "ehci", "xhci"])
    ap.add_argument("--cpu")
    ap.add_argument("--cfg")
    ap.add_argument("--loader")
    ap.add_argument("--core-file")
    ap.add_argument("--system", choices=["msdos622", "fd14"])
    ap.add_argument("--next")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--nasm", default=rdcukit.nasm())
    ap.add_argument("--port", type=int, default=4455)
    ap.add_argument("--pay", type=int, default=20603)
    ap.add_argument("--core", type=int, default=200 * 1024 + 77)
    ap.add_argument("--timeout", type=int)
    ap.add_argument("--mem", type=int, default=32)
    ap.add_argument("--driver")
    ap.add_argument("--undo", action="store_true")
    ap.add_argument("--expect", choices=["serve", "taken", "back", "refused"])
    ap.add_argument("--ide", type=int, default=1)
    ap.add_argument("--v86", choices=sorted(V86_SYSTEM))
    a = ap.parse_args()
    if a.uas_model and (a.case not in ("serve", "handover") or a.hc not in ("ehci", "xhci")):
        ap.error("--uas-model needs serve or handover on EHCI or xHCI")
    if a.probe_edd and not a.uas_model:
        ap.error("--probe-edd needs --uas-model")
    if a.host_fsck_deferred and a.case not in ("serve", "handover"):
        ap.error("--host-fsck-deferred needs serve or handover")
    a.make720 = 1440 if a.make1440 else 720 if a.make720 else 0     # the floppy made here, in KB
    if a.plug is None:
        a.plug = "boot" if (a.bios or a.stick2) else "after"
    if a.bios and a.case not in ("serve", "handover"):
        raise SystemExit("bootrun.py: --bios stock-floppy-first is for --case serve and handover")
    if a.stick2 and a.case not in ("serve", "handover"):
        raise SystemExit("bootrun.py: --stick2 is for --case serve and handover")
    if (a.bios or a.stick2) and a.plug == "after":
        raise SystemExit("bootrun.py: --bios and --stick2 need the disks present from power on: "
                         "no --plug after")
    if a.stick2 and not a.hc:
        raise SystemExit("bootrun.py: --stick2 needs --hc")
    if a.stick2 and a.stick2 == a.hc:
        raise SystemExit("bootrun.py: --stick2 needs a controller other than --hc: on one taken "
                         "controller the image could choose either stick as drive 80h")
    if a.stick2:
        why = stick2_refusal(a.hc, a.stick2, a.cfg)
        if why:
            raise SystemExit("bootrun.py: " + why)
    why = v86_refusal(a.v86, a.case, a.system)
    if why:
        raise SystemExit("bootrun.py: " + why)
    if a.timeout is None:
        a.timeout = 900 if a.case in ("serve", "handover") else 180
    if a.case in ("serve", "handover"):
        return run_disk(a)
    if a.case in ("loader", "measure", "core"):
        return run_loader(a)
    if a.case == "nofile" and (a.kind != "floppy" or not a.next):
        raise SystemExit("bootrun.py: --case nofile needs --kind floppy and --next")
    if not a.make720 and not a.image:
        raise SystemExit("bootrun.py: --image or --make720")
    run = fresh_run_dir(a.run, [a.image, a.bs, a.next])
    res = {"image": a.image, "kind": a.kind, "case": a.case, "checks": {}, "ok": False}
    img = os.path.join(run, "disk.img")
    if a.make720:
        d, fs = boottest.floppy(a.make720)
        fs.write(b"\xeb\x3c\x90" + bytes(507) + b"\x55\xaa")      # a jump and the signature, as pyfatfs asks
        with open(img, "xb") as f:
            for lba in range(d.total):
                f.write(d.get(lba))
        res["image"] = "made by boottest.py's builder, %d KB" % a.make720
    else:
        copy_new(a.image, img)
    size0 = os.path.getsize(img)
    off = part_offset(img) if a.kind == "hd" else 0
    res["fs_offset"] = off
    with open(img, "rb") as f:
        f.seek(off)
        old = f.read(512)
    kind = fat_kind(old)
    res["fat"] = kind
    if kind is None:
        raise SystemExit("bootrun.py: not FAT12 or FAT16 at offset %d" % off)
    res["bpb_before"] = old[0x0B:0x3E].hex()

    # the program and the core's stand-in, room made, the files written
    paybin = os.path.join(run, "btpay.bin")
    subprocess.check_call([a.nasm, "-f", "bin", "-I", os.path.join(HERE, "..", "..", "src", "boot") + os.sep,
                           "-DTAIL_AT=%d" % (a.pay - 4), "-o", paybin, os.path.join(HERE, "btpay.asm")])
    prog = open(paybin, "rb").read()
    if len(prog) > a.pay - 4:
        raise SystemExit("bootrun.py: the program is %d bytes, more than --pay less 4" % len(prog))
    pay = prog + pattern(a.pay - 4 - len(prog), 7) + struct.pack("<I", a.pay)
    core = pattern(a.core, 8)
    res["pay"] = {"bytes": len(pay), "crc32": "%08X" % zlib.crc32(pay[:-4])}
    res["core"] = {"bytes": len(core), "crc32": "%08X" % zlib.crc32(core)}
    fs = PyFatFS(img, offset=off)
    deleted = []
    try:
        for n in ("/RDCUBOOT.BIN", "/RDCUCORE.BIN"):
            if fs.exists(n):
                fs.remove(n)
        need = len(core) + (len(pay) if a.case == "load" else 0) + 16384
        files = sorted(((fs.getinfo("/" + n, namespaces=["details"]).size or 0, n)
                        for n in fs.listdir("/") if fs.isfile("/" + n)), reverse=True)
        while free_bytes(fs, last_cluster(old)) < need and files:
            size, n = files.pop(0)
            if n.upper() in ("IO.SYS", "MSDOS.SYS", "KERNEL.SYS", "COMMAND.COM"):
                continue
            fs.remove("/" + n)
            deleted.append(n)
        if free_bytes(fs, last_cluster(old)) < need:
            raise SystemExit("bootrun.py: no room for the files on the copy")
        if a.case == "load":
            with fs.openbin("/RDCUBOOT.BIN", "w") as f:
                f.write(pay)
        with fs.openbin("/RDCUCORE.BIN", "w") as f:
            f.write(core)
    finally:
        fs.close()
    res["deleted"] = deleted
    grown(img, size0)
    bs = open(a.bs, "rb").read()
    with open(img, "r+b") as f:
        f.seek(off)
        cur = f.read(512)
        if cur[0x0B:0x3E] != old[0x0B:0x3E]:
            raise SystemExit("bootrun.py: the BPB changed while the files were written")
        new = bs[:0x0B] + cur[0x0B:0x3E] + bs[0x3E:]
        f.seek(off)
        f.write(new)
    res["boot_sector"] = new.hex()

    # QEMU
    com1 = os.path.join(run, "com1.txt")
    sbios = os.path.join(run, "seabios.log")
    cmd = [a.qemu, "-machine", "pc", "-m", "32", "-vga", "std", "-display", "none", "-net", "none",
           "-serial", "file:%s" % com1, "-parallel", "none",
           "-chardev", "file,id=sbios,path=%s" % sbios, "-device", "isa-debugcon,iobase=0x402,chardev=sbios",
           "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
    if a.kind == "floppy":
        cmd += ["-drive", "if=floppy,index=0,format=raw,file=%s" % img]
    else:
        cmd += ["-drive", "if=ide,index=0,format=raw,file=%s" % img]
    if a.case == "nofile":
        nxt = os.path.join(run, "next.qcow2")
        make_disk(a.next, nxt, a.qemu)
        cmd += ["-drive", "if=ide,index=0,format=qcow2,file=%s" % nxt, "-boot", "order=ac"]
        res["next"] = a.next
    else:
        cmd += ["-boot", "order=%s" % ("a" if a.kind == "floppy" else "c")]
    with open(os.path.join(run, "qemu.cmd.txt"), "w") as f:
        f.write(" ".join(cmd) + "\n")
    proc = subprocess.Popen(cmd, stdout=open(os.path.join(run, "qemu.out.txt"), "wb"), stderr=subprocess.STDOUT)
    res["qemu_pid"] = proc.pid
    q = None
    try:
        q = Qmp(a.port)
        t0 = time.time()
        if a.case == "load":
            while time.time() - t0 < a.timeout and "RDCU-BOOT end" not in read(com1):
                time.sleep(1)
            res["seconds"] = round(time.time() - t0, 1)
            res["screen"] = screen_text(q, os.path.join(run, "screen.vga"))
            text = read(com1)
            res["com1"] = text
            lines = dict((ln.split(" ", 2)[1], ln.split(" ", 2)[2].strip() if ln.count(" ") > 1 else "")
                         for ln in text.splitlines() if ln.startswith("RDCU-BOOT "))
            ck = res["checks"]
            ck["start"] = lines.get("start") == "dl=%02X" % (0 if a.kind == "floppy" else 0x80)
            ck["self"] = lines.get("self") == "%08X %s" % (len(pay), res["pay"]["crc32"])
            ck["bpb"] = (lines.get("bpb") or "").startswith("ok ")
            res["reader"] = lines.get("bpb")
            ck["fat type"] = (lines.get("bpb") or "").endswith("fat16=%02X" % (kind == "FAT16"))
            ck["core"] = lines.get("core") == "%08X %s" % (len(core), res["core"]["crc32"])
            ck["nofile"] = lines.get("nofile") == "ok"
            ck["end"] = "end" in lines
        else:
            seen = None
            while time.time() - t0 < a.timeout:
                scr = screen_text(q, os.path.join(run, "screen.vga"))
                if any("No RDCUBOOT.BIN" in r for r in scr):
                    seen = scr
                    break
                time.sleep(1)
            ck = res["checks"]
            ck["line"] = seen is not None
            res["screen_line"] = seen
            time.sleep(2)
            log1 = read(sbios)
            ck["waits for a key"] = "Booting from Hard Disk" not in log1
            q.keys("ret")
            t1 = time.time()
            while time.time() - t1 < 60 and "Booting from Hard Disk" not in read(sbios):
                time.sleep(1)
            log2 = read(sbios)
            ck["next device"] = "Booting from Hard Disk" in log2 and \
                log2.find("Booting from Floppy") < log2.find("Booting from Hard Disk")
            time.sleep(10)
            res["screen_after"] = screen_text(q, os.path.join(run, "screen2.vga"))
        try:
            q.cmd("screendump", filename=os.path.join(run, "screen.png"), format="png")
        except RuntimeError:
            pass
    finally:
        if q:
            try:
                q.cmd("quit")
            except Exception:
                pass
            q.close()
        try:
            proc.wait(20)
        except subprocess.TimeoutExpired:
            proc.kill()
    res["seabios_log"] = read(sbios)[-3000:]
    res["ok"] = bool(res["checks"]) and all(res["checks"].values())
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(res, f, indent=1)
    print("bootrun: %s %s: %s %s" % (a.case, res["image"], "PASS" if res["ok"] else "FAIL",
                                     json.dumps(res["checks"])))
    return 0 if res["ok"] else 1


def boot_storage(a):
    """Controller and ordered QEMU device properties for the primary boot disk."""
    model = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci", "xhci": "qemu-xhci"}[a.hc]
    controller = model + ",id=hc0"
    if not getattr(a, "uas_model", None):
        return controller, [dict(driver="usb-storage", id="st0", drive="stick", bus="hc0.0")]
    if a.hc == "xhci":
        controller += ",p2=6,p3=4"
    disk = dict(id="st0", drive="stick", port="5" if a.hc == "xhci" else "1")
    hostrun.scsi_stick(disk, a.uas_model, 1)
    return controller, hostrun.storage_devices(disk)


def hotplug_boot_storage(q, devices):
    hostrun.add_storage_devices(q, devices)


def device_options(devices):
    return [arg for d in devices for arg in ("-device", d["driver"] + "," +
            ",".join("%s=%s" % (k, v) for k, v in d.items() if k != "driver"))]


def run_loader(a):
    """--case loader and --case measure (record 0017, section 10.2), --case core (10.3)"""
    if a.case == "core" and not (a.core_file and a.stick and a.hc):
        raise SystemExit("bootrun.py: --case core needs --core-file, --stick and --hc")
    loads = a.case in ("loader", "core")
    if not a.next or not a.system or (a.case == "loader" and not (a.loader and (a.image or a.make720))):
        raise SystemExit("bootrun.py: --case loader needs --image or --make720, --loader, --next "
                         "and --system; --case measure --next and --system")
    run = fresh_run_dir(a.run, [a.image, a.bs, a.next, a.loader, a.core_file, a.stick])
    res = {"case": a.case, "system": a.system, "next": a.next, "checks": {}, "ok": False,
           "hc": a.hc, "plug": a.plug, "cpu": a.cpu, "cfg": a.cfg, "stick": a.stick}
    cmd = [a.qemu, "-machine", "pc", "-m", "32", "-vga", "std", "-display", "none", "-net", "none",
           "-serial", "none", "-parallel", "none",
           "-chardev", "file,id=sbios,path=%s" % os.path.join(run, "seabios.log"),
           "-device", "isa-debugcon,iobase=0x402,chardev=sbios",
           "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
    if a.cpu:
        cmd += ["-cpu", a.cpu]
    if loads:
        img = start_floppy(a, run, res)
        cmd += ["-drive", "if=floppy,index=0,format=raw,file=%s" % img]
    hd = os.path.join(run, "disk.qcow2")
    make_disk(a.next, hd, a.qemu)
    s = hostrun.SYSTEMS[a.system]
    hostrun.put_files(hd, {"/" + s["config"]: hostrun.config_sys(a.system, "none", driver=False).encode("ascii"),
                           "/" + s["autoexec"]: hostrun.autoexec(a.system).encode("ascii"),
                           "/RDCU/MEMC.TXT": b""})       # this start's report alone
    cmd += ["-drive", "if=ide,index=0,format=qcow2,file=%s" % hd,
            "-boot", "order=%s" % ("ac" if loads else "c")]
    stick_devs = []
    if a.case == "core":
        st = os.path.join(run, "stick.qcow2")
        make_disk(a.stick, st, a.qemu)
        controller, stick_devs = boot_storage(a)
        cmd += ["-device", controller, "-drive", "if=none,id=stick,format=qcow2,file=%s" % st]
        if a.plug == "boot":
            cmd += device_options(stick_devs)
    with open(os.path.join(run, "qemu.cmd.txt"), "w") as f:
        f.write(" ".join(cmd) + "\n")
    proc = subprocess.Popen(cmd, stdout=open(os.path.join(run, "qemu.out.txt"), "wb"), stderr=subprocess.STDOUT)
    res["qemu_pid"] = proc.pid
    q = None
    ck = res["checks"]
    scr = []
    try:
        q = Qmp(a.port)
        t0 = time.time()
        kept = None
        prompt = False
        plugged = a.case != "core" or a.plug == "boot"
        seen = {}
        while time.time() - t0 < a.timeout:
            scr = screen_text(q, os.path.join(run, "screen.vga"))
            if not plugged and any("RDC USB Boot " in r for r in scr):
                hotplug_boot_storage(q, stick_devs)
                plugged = True
                res["plugged_at"] = round(time.time() - t0, 1)
            for r in scr:
                if kept is None and "extended memory kept:" in r:
                    kept = r.strip()
                for k in ("RDCUBOOT: the USB disk", "RDCUBOOT: no USB disk", "the USB core stopped",
                          "the USB core did not", "RDCUDOS: "):
                    if k in r and k not in seen:
                        seen[k] = r.strip()
            if any(hostrun.MARK in r for r in scr):
                prompt = True
                break
            if any("RDCUBOOT stopped" in r for r in scr):
                break
            time.sleep(0.5)
        res["seconds"] = round(time.time() - t0, 1)
        res["screen"] = scr
        res["kept_line"] = kept
        if loads:
            ck["the memory kept shown"] = kept is not None
        if a.case == "core":
            res["lines"] = seen
            ck["the image's disk shown"] = "RDCUBOOT: the USB disk" in seen
            ck["the image's stop shown"] = "the USB core stopped" in seen
        ck["DOS at its prompt"] = prompt
        try:
            q.cmd("screendump", filename=os.path.join(run, "screen.png"), format="png")
        except RuntimeError:
            pass
    finally:
        if q:
            try:
                q.cmd("quit")
            except Exception:
                pass
            q.close()
        try:
            proc.wait(20)
        except subprocess.TimeoutExpired:
            proc.kill()
    memc = hostrun.get_file(hd, "/RDCU/MEMC.TXT")
    res["memc"] = memc.decode("cp437", "replace") if memc else None
    ck["MEM written"] = bool(memc)
    if memc:
        with open(os.path.join(run, "memc.txt"), "wb") as f:
            f.write(memc)
    res["seabios_log"] = read(os.path.join(run, "seabios.log"))[-3000:]
    res["ok"] = bool(ck) and all(ck.values())
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(res, f, indent=1)
    print("bootrun: %s %s %s: %s %s" % (a.case, a.system, a.hc or "", "PASS" if res["ok"] else "FAIL", json.dumps(ck)))
    return 0 if res["ok"] else 1


# The lines of record 0017, sections 10.4 and 10.5, as the source writes them: the loader's
# (src/boot/rdcuboot.asm, msg_banner, msg_serve and its failures), the image's in mode 2
# (src/dos/rdcustor.c, rdcu_stor_boot) and the driver's (src/dos/rdcuinit.inc, msg_ldr to
# msg_ldrlost and msg_tfail of the test build's RDCUDOSF.SYS; src/dos/rdcudos.asm, msg_noemb;
# rdcuinit.inc, msg_notinst). DRVNAME is RDCUDOS.
with open(os.path.join(rdcukit.REPO, "src", "installer", "rdcuver.h"), encoding="ascii") as _f:
    LDR_BANNER = ("RDC USB Boot " + re.search(r'^#define RDCU_PKG_VERSION "([^"]+)"', _f.read(), re.M).group(1)
                  + " - starts DOS from a USB disk the BIOS cannot start")
IMG_DISK = ("RDCUBOOT: the USB disk ", ", is drive 80h")
LDR_SERVE = "starting the USB disk as drive 80h; the BIOS's other hard disks from 81h"
LDR_FAILS = ("RDCUBOOT stopped. Press a key to start from the next device.",
             "RDCUBOOT.BIN: CORE EXCEPTION", "no USB disk to start",
             "the USB disk's first sector could not be read as a start sector",
             "the USB core did not start", "RDCUBOOT: no USB disk")
DRV_TAKEN = "RDCUDOS: drive 80h is served by RDCUBOOT: taken over"
# the start of the driver's banner (rdcudos.asm, BANNER), printed before its image starts:
# what port E9h's log holds before it is the loader's
DRV_BANNER = "RDC USB Driver for DOS "
DRV_NOSTOP = "RDCUDOS: RDCUBOOT did not say that its USB controllers stopped"
DRV_REFUSED = "RDCUDOS: RDCUBOOT refused to stop"
DRV_NOTSERVED = "RDCUDOS: the USB disk DOS started from is not served by this driver"
DRV_BACK = "RDCUDOS: drive 80h is served by RDCUBOOT again"
DRV_LOST = "RDCUDOS: the USB disk DOS started from could not be taken back: restart the computer"
DRV_TFAIL = "RDCUDOS: test build: INIT made to fail"
DRV_NOEMB = "RDCUDOS: cannot allocate extended memory"
DRV_NOTINST = "RDCUDOS: not installed"
# The image's lines of the BIOS's own hard disks (record 0017, section 10.4.1; src/dos/rdcubm.c,
# boot_takeout_say): the disk chosen as the BIOS's own 80h, a disk taken out of its number, one
# it cannot tell from a USB disk, and one whose path names no PCI location (drafts, question 425)
TO_SELF = ("RDCUBOOT: the USB disk is the BIOS's own drive 80h: the computer can start it "
           "without RDCUBOOT")
TO_OUT = "RDCUBOOT: the BIOS's drive %02Xh is a USB disk of a controller taken here: it has no number now"
TO_NOTREADY = "RDCUBOOT: the BIOS's drive %02Xh cannot be told from a USB disk: answered \"not ready\""
TO_NOPATH = ("RDCUBOOT: the BIOS's drive %02Xh is a USB disk whose controller the BIOS does not "
             "name: kept; the BIOS fails it where its controller is taken here")
# what the guest program writes at LBA 1 of each kept disk (tests/boot/bti13.asm)
WROTE = "RDCU-WROTE-"
I13_SECTOR80 = re.compile(r"^I13 SECTOR 80 CF=0 AH=00 ([0-9a-fA-F]{1024})$", re.M)
# the driver's report of the switch it was entered by (src/dos/rdcuinit.inc, msg_vcpi1 and
# msg_vcpi2, the version as rp_bcd writes it) and the line of the other switch (msg_raw1)
DRV_V86 = r"RDCUDOS: V86 mode, VCPI version [0-9A-Fa-f]+\.[0-9A-Fa-f]+: the VCPI switch"
DRV_RAW = "RDCUDOS: real mode: the raw switch"
# --v86: the memory manager of each DOS, its lines in CONFIG.SYS before DOS=HIGH,UMB and the
# files it needs on the USB disk. MS-DOS 6.22: HIMEM.SYS and EMM386.EXE RAM (VCPI is on unless
# NOVCPI turns it off); FreeDOS 1.4: JEMMEX.EXE alone (XMS host and V86
# manager, VCPI on by default)
V86_SYSTEM = {"emm386": "msdos622", "jemm": "fd14"}
V86_LINES = {"emm386": ["DEVICE=C:\\DOS\\HIMEM.SYS", "DEVICE=C:\\DOS\\EMM386.EXE RAM"],
             "jemm": ["DEVICE=C:\\FREEDOS\\BIN\\JEMMEX.EXE"]}
V86_FILES = {"emm386": ["/DOS/HIMEM.SYS", "/DOS/EMM386.EXE"], "jemm": ["/FREEDOS/BIN/JEMMEX.EXE"]}
# CHKDSK's report: the words of one that found something, or of a command that did not run
# (COMMAND.COM's own lines). Only MS-DOS 6.22's CHKDSK is read in the guest: its whole report
# is read, line by line from "bytes total disk space" to the closing lines on SCANDISK, so that
# a report cut short fails. FreeDOS 1.4's CHKDSK 0.9.2 does not support FAT32 ("FAT32 not
# currently supported", the USB disk's C: being FAT32), so FreeDOS's disk is judged by the
# available host fsck.fat after the run, as MS-DOS's is as well
CHKDSK_BAD = ("lost", "error", "cross-linked", "invalid", "bad sector", "cannot", "bad command",
              "not found", "usage", "syntax")
CHKDSK_MS_REPORT = (r"volume .+ created .+", r"volume serial number is [0-9a-f]{4}-[0-9a-f]{4}",
                    r"[0-9][0-9,]* bytes total disk space", r"[0-9][0-9,]* bytes in [0-9][0-9,]* hidden files?",
                    r"[0-9][0-9,]* bytes in [0-9][0-9,]* directories|[0-9][0-9,]* bytes in 1 directory",
                    r"[0-9][0-9,]* bytes in [0-9][0-9,]* user files?", r"[0-9][0-9,]* bytes available on disk",
                    r"[0-9][0-9,]* bytes in each allocation unit", r"[0-9][0-9,]* total allocation units on disk",
                    r"[0-9][0-9,]* available allocation units on disk", r"[0-9][0-9,]* total bytes memory",
                    r"[0-9][0-9,]* bytes free",
                    r"instead of using chkdsk, try using scandisk\. scandisk can reliably detect",
                    r"and fix a much wider range of disk problems\. for more information,",
                    r"type help scandisk from the command prompt\.")
CHKDSK_IN_GUEST = ("msdos622",)


def v86_refusal(v86, case, system):
    """why --v86 is refused (None where it is not given or fits): the other cases do not read
    it, and a manager of another DOS has no file on the USB disk"""
    if not v86:
        return None
    if case != "handover" or system != V86_SYSTEM[v86]:
        return "--v86 %s needs --case handover and --system %s" % (v86, V86_SYSTEM[v86])
    return None


def v86_config_sys(v86, driver):
    """the USB disk's CONFIG.SYS of --v86: the memory manager's lines, DOS=HIGH,UMB, the same
    FILES, BUFFERS, LASTDRIVE and SHELL as hostrun.config_sys, and with driver RDCUDOS.SYS last"""
    s = hostrun.SYSTEMS[V86_SYSTEM[v86]]
    lines = V86_LINES[v86] + ["DOS=HIGH,UMB", "FILES=30", "BUFFERS=20", "LASTDRIVE=Z", s["shell"]]
    if driver:
        lines.append("DEVICE=C:\\RDCU\\RDCUDOS.SYS")
    return "\r\n".join(lines) + "\r\n"


def chkdsk_ok(system, text):
    """MS-DOS's CHKDSK report whole and nothing found: its lines (blank lines left out, the
    spaces of a line made one) are exactly those of CHKDSK_MS_REPORT, each matching its
    pattern in order, the last the closing line, none before, between or after; no other
    system's report is read"""
    if system not in CHKDSK_IN_GUEST:
        return False
    got = [" ".join(ln.lower().split()) for ln in text.splitlines()]
    got = [ln for ln in got if ln]
    if len(got) != len(CHKDSK_MS_REPORT):
        return False
    if not all(re.fullmatch(pat, ln) for pat, ln in zip(CHKDSK_MS_REPORT, got)):
        return False
    return not any(w in " ".join(got) for w in CHKDSK_BAD)


HOST_FSCK_CHECK = "host fsck.fat -n"
FSCK_DEFERRED = "DEFERRED: host fsck.fat to be run on the saved overlays"
# the value of HOST_FSCK_CHECK in a deferred reading: not true, so that no deferred leg passes
FSCK_DEFERRED_VALUE = "DEFERRED"
# a leg's state and the process's exit for it: INCOMPLETE is a reading whose every check is
# true but the deferred host fsck, until check_saved has checked its saved overlay
LEG_EXIT = {"PASS": 0, "FAIL": 1, "INCOMPLETE": 3}
# the systems on which fsck.fat's "Free cluster summary wrong" is accepted as a hint: FreeDOS
# 1.4 leaves FSInfo's free count stale on its FAT32 disk; on MS-DOS 6.22's disk it is a finding
FSINFO_HINT_SYSTEMS = ("fd14",)


def fsck_verdict(fs, deferred=False, system=None):
    """ok, fail, incomplete (no checker) or deferred (no checker, --host-fsck-deferred) for
    host_fsck's (exit, output); the FSInfo free-count hint is accepted only on a system of
    FSINFO_HINT_SYSTEMS"""
    rc, detail = fs
    if rc is None:
        return "deferred" if deferred else "incomplete"
    lines = []
    for line in detail.splitlines():
        t = line.strip()
        if not t or re.fullmatch(r"fsck\.fat [0-9]+(?:\.[0-9]+)+(?: \([^()]+\))?", t):
            continue
        if re.fullmatch(r".+: [0-9]+ files, [0-9]+/[0-9]+ clusters", t):
            continue
        lines.append(t)
    hints = [t for t in lines if re.fullmatch(r"Free cluster summary wrong \([0-9]+ vs\. really [0-9]+\)", t)]
    allowed = ("Auto-correcting.", "Leaving filesystem unchanged.")
    if rc == 1 and hints and system in FSINFO_HINT_SYSTEMS and all(t in hints or t in allowed for t in lines):
        return "ok"
    if rc == 0 and all(t == "Leaving filesystem unchanged." for t in lines):
        return "ok"
    return "fail"


def fsck_check_value(fs, deferred=False, system=None):
    """the value of HOST_FSCK_CHECK: true only for a clean check, FSCK_DEFERRED_VALUE for a
    deferred one, false otherwise"""
    v = fsck_verdict(fs, deferred, system)
    return True if v == "ok" else FSCK_DEFERRED_VALUE if v == "deferred" else False


def leg_state(checks):
    """PASS where every check is true; INCOMPLETE where every check is true but the host fsck,
    which reads FSCK_DEFERRED_VALUE; FAIL otherwise, and where there is no check"""
    if not checks:
        return "FAIL"
    if all(v is True for v in checks.values()):
        return "PASS"
    if checks.get(HOST_FSCK_CHECK) == FSCK_DEFERRED_VALUE and \
            all(v is True for k, v in checks.items() if k != HOST_FSCK_CHECK):
        return "INCOMPLETE"
    return "FAIL"


def report_host_fsck(res, fs, deferred, system=None):
    status = res["host_fsck"] = fsck_verdict(fs, deferred, system)
    rc, detail = fs
    if rc is None:
        res["fsck"] = {"status": "NOT RUN", "reason": detail, "exit": None}
        print(FSCK_DEFERRED if deferred else "INCOMPLETE: " + HOST_FSCK_CHECK)
        if deferred:
            print("INCOMPLETE: %s deferred; the leg does not pass until fsckover.py has checked "
                  "its saved overlay" % HOST_FSCK_CHECK)
        print("bootrun: host fsck NOT RUN: %s" % detail)
    elif rc == -1:
        res["fsck"] = {"status": "FAIL", "reason": detail, "exit": None}
        print("bootrun: host fsck FAIL: %s" % detail)
    else:
        res["fsck"] = {"status": "PASS" if status == "ok" else "FAIL", "exit": rc, "output": detail}
        print("bootrun: host fsck %s (exit %d): %s" % (res["fsck"]["status"], rc, detail))
    print(json.dumps({"host_fsck": status}))


def host_fsck(img, qemu, run, info=None):
    """Check the first partition of the stopped overlay. Return (exit code, output),
    (None, reason) if the checker was unavailable, or (-1, reason) for a failed conversion,
    invalid partition evidence or an access failure. info, where given, gets the first
    partition's LBA, sector count and SHA-256 (partition_lba, partition_sectors,
    partition_sha256) once it is extracted."""
    if info is None:
        info = {}
    raw = os.path.join(run, "stick.raw")
    part = os.path.join(run, "part.img")
    step = "converting the USB overlay"
    try:
        subprocess.run([hostrun.QEMU_IMG, "convert", "-O", "raw", img, raw],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=True)
        step = "extracting the USB partition"
        with open(raw, "rb") as f:
            mbr = f.read(512)
            if len(mbr) != 512 or mbr[510:] != b"\x55\xAA":
                return -1, "converted USB image has no valid MBR"
            off, n = struct.unpack_from("<II", mbr, 454)
            if not off or not n or not mbr[450]:
                return -1, "converted USB image has no valid first MBR partition"
            f.seek(0, os.SEEK_END)
            if (off + n) * 512 > f.tell():
                return -1, "USB partition extends beyond the converted image"
            f.seek(off * 512)
            left = n * 512
            h = hashlib.sha256()
            with open(part, "wb") as g:
                while left > 0:
                    b = f.read(min(left, 1 << 22))
                    if not b:
                        return -1, "USB partition extends beyond the converted image"
                    h.update(b)
                    g.write(b)
                    left -= len(b)
            info.update(partition_lba=off, partition_sectors=n, partition_sha256=h.hexdigest())
        step = "starting WSL"
        d, rest = os.path.splitdrive(os.path.abspath(part))
        wp = "/mnt/" + d[:1].lower() + rest.replace(chr(92), "/")
        # WSL launch errors and checker exit codes can overlap. Mark the output
        # after checking the executable and extracted partition inside WSL.
        marker = "bootrun fsck.fat started"
        unavailable = "fsck.fat is missing or not executable in WSL"
        r = subprocess.run(
            ["wsl", "-e", "/bin/sh", "-c",
             'test -r "$1" || { echo "USB partition is unreadable in WSL: $1"; exit 1; }; '
             'test -x /usr/sbin/fsck.fat || { echo "%s"; exit 1; }; '
             'echo "%s"; exec /usr/sbin/fsck.fat -n "$1"' % (unavailable, marker),
             "sh", wp], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
        out = r.stdout.decode("utf-16-le" if bytes(1) in r.stdout[:8] else "ascii", "replace")
        lines = out.splitlines()
        if marker not in lines:
            reason = out.strip()[-2000:] or "WSL did not start fsck.fat (exit %d)" % r.returncode
            no_distro = any(line.startswith(("No WSL distribution",
                                               "Windows Subsystem for Linux has no installed distributions."))
                            or "Windows Subsystem for Linux is not installed" in line
                            or "WSL_E_DISTRO_NOT_FOUND" in line
                            or "WSL_E_WSL_OPTIONAL_COMPONENT_REQUIRED" in line for line in lines)
            return (None if unavailable in lines or no_distro else -1), reason
        detail = "\n".join(lines[lines.index(marker) + 1:])
        # The shell reserves these statuses for an exec failure.
        if r.returncode in (126, 127):
            return None, detail or "WSL could not execute fsck.fat (exit %d)" % r.returncode
        return r.returncode, detail
    except subprocess.TimeoutExpired as exc:
        if step == "starting WSL" and marker.encode("ascii") in (exc.output or b"").splitlines():
            return 124, "fsck.fat timed out"
        return -1, "%s timed out" % step
    except (OSError, subprocess.SubprocessError, struct.error) as exc:
        output = getattr(exc, "output", None) or b""
        reason = "%s: %s" % (step, exc)
        if output:
            reason += "\n" + output.decode("ascii", "replace").strip()
        missing_wsl = step == "starting WSL" and isinstance(exc, FileNotFoundError)
        return (None if missing_wsl else -1), reason
    finally:
        for p in (raw, part):
            try:
                os.remove(p)
            except OSError:
                pass


def file_sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 22), b""):
            h.update(b)
    return h.hexdigest()


def saved_link_refusal(res, chain, base_sha256, log_text=None):
    """why a saved overlay is not to be checked for the run of result res (None where it is):
    the run must have deferred its host fsck; chain, qemu-img's --backing-chain information of
    the overlay, must be one qcow2 over one raw base; base_sha256, the SHA-256 of that base
    file now, must be the one the run recorded (res["overlay"]["base_sha256"]) and, with
    log_text (the run's log), one of the log's "sha256 HASH NAME" lines"""
    if res.get("host_fsck") != "deferred":
        return "the run's host fsck was not deferred (host_fsck %r)" % res.get("host_fsck")
    if res.get("system") not in hostrun.SYSTEMS:
        return "the run's result names no known system"
    want = (res.get("overlay") or {}).get("base_sha256")
    if not want:
        return "the run's result records no base image SHA-256"
    if len(chain) != 2 or chain[0].get("format") != "qcow2" or chain[1].get("format") != "raw":
        return "the overlay is not a qcow2 over one raw base image"
    if base_sha256 != want:
        return "the overlay's base image SHA-256 %s is not the run's %s" % (base_sha256, want)
    if log_text is not None and not re.search(r"(?m)^sha256 %s \S" % re.escape(want), log_text):
        return "the run's log has no sha256 line of the base image %s" % want
    return None


def apply_saved_fsck(res, fs, info, saved):
    """the host fsck of a saved overlay (host_fsck's result fs and info) written into the run's
    result res, with saved (the overlay, base and their SHA-256) as res["fsck_saved"]. Returns
    (state, None), or (None, reason) with res unchanged where the checker was unavailable or the
    extracted partition's SHA-256 is not the one the run recorded"""
    rc, detail = fs
    if rc is None:
        return None, "host fsck NOT RUN: %s" % detail
    want = (res.get("overlay") or {}).get("partition_sha256")
    if want and rc != -1 and info.get("partition_sha256") != want:
        return None, "the extracted partition's SHA-256 %s is not the run's %s" % (info.get("partition_sha256"), want)
    v = fsck_verdict(fs, False, res.get("system"))
    res["host_fsck"] = v
    res["fsck"] = {"status": "PASS" if v == "ok" else "FAIL", "exit": None if rc == -1 else rc,
                   ("reason" if rc == -1 else "output"): detail, "checked": "saved overlay"}
    res.setdefault("checks", {})[HOST_FSCK_CHECK] = v == "ok"
    res["fsck_saved"] = dict(saved, link="partition SHA-256" if want else "base image SHA-256", **info)
    state = leg_state(res["checks"])
    res["state"], res["ok"], res["incomplete"] = state, state == "PASS", state == "INCOMPLETE"
    return state, None


def check_saved(result_path, overlay, qemu_img, log_path=None):
    """fsckover.py's work: the host fsck of a deferred leg's saved overlay, against that run's
    result.json, the verdict written into it and the checker's output into fsck.txt beside it.
    Exit 0 PASS, 1 FAIL, 3 still INCOMPLETE (no checker), 2 refused (not the run's overlay)"""
    with open(result_path, "rb") as f:
        res = json.loads(f.read().decode("ascii"))
    chain = json.loads(subprocess.check_output([qemu_img, "info", "--output=json", "--backing-chain", overlay]))
    base = chain[-1].get("filename") if len(chain) == 2 else None
    base_sha = file_sha256(base) if base else None
    log_text = None
    if log_path:
        with open(log_path, "rb") as f:
            log_text = f.read().decode("ascii", "replace")
    why = saved_link_refusal(res, chain, base_sha, log_text)
    if why:
        print("bootrun: saved overlay refused: " + why)
        return 2
    hostrun.QEMU_IMG = qemu_img
    work = os.path.dirname(os.path.abspath(result_path))
    info = {}
    fs = host_fsck(overlay, None, work, info)
    run_overlay = (res.get("overlay") or {}).get("overlay_sha256")
    saved = {"overlay": os.path.abspath(overlay), "overlay_sha256": file_sha256(overlay),
             "run_overlay_sha256": run_overlay, "base": base, "base_sha256": base_sha}
    state, why = apply_saved_fsck(res, fs, info, saved)
    if state is None:
        print(("INCOMPLETE: " if fs[0] is None else "bootrun: saved overlay refused: ") + why)
        return LEG_EXIT["INCOMPLETE"] if fs[0] is None else 2
    with open(os.path.join(work, "fsck.txt"), "wb") as f:
        f.write(("fsck.fat -n exit %s\r\n%s\r\n" % (fs[0], fs[1].replace("\n", "\r\n"))).encode("ascii", "replace"))
    tmp = result_path + ".new"
    with open(tmp, "w") as f:
        json.dump(res, f, indent=1)
    os.replace(tmp, result_path)
    print("bootrun: saved overlay %s sha256 %s, base %s sha256 %s, partition sha256 %s"
          % (saved["overlay"], saved["overlay_sha256"], base, base_sha, info.get("partition_sha256")))
    print("bootrun: host fsck %s (exit %s): %s" % (res["fsck"]["status"], fs[0], fs[1]))
    print("bootrun: %s %s: %s" % (res.get("case"), res.get("system"), state))
    return LEG_EXIT[state]


def logical_lines(rows):
    """the lines of one screen: a row of 80 characters is continued by the next row, as a
    line longer than the screen wraps"""
    out, cur = [], ""
    for r in rows:
        cur += r
        if len(r) < 80:
            out.append(cur)
            cur = ""
    if cur:
        out.append(cur)
    return [ln.strip() for ln in out if ln.strip()]


def disk_expect(case, undo, mem):
    """what a reading of --case serve or handover is to show: serve (the loader alone),
    taken (the driver takes drive 80h over, a restart by Ctrl+Alt+Del after it), back (the
    test build's driver fails INIT after the stop and the loader serves again), refused
    (memory enough for the loader and too short for the driver, which stops before it asks
    the loader: 7 to 10 MB, by the arithmetic of the sizes with the 3,840 KB pool and the
    core window's two page tables of design record 0042, section 3.3, as docs/using/
    dos-boot.md gives it, where record 0017, section 10.5.1 had 5 MB with the 1,536 KB
    pool; below 7 MB the loader itself stops, which no case reads)"""
    if case == "serve":
        return "serve"
    if undo:
        return "back"
    return "refused" if mem <= 10 else "taken"


def takeout_outcomes(lines):
    """the image's lines of the BIOS's hard disks (record 0017, section 10.4.1): (how often the
    disk chosen was said to be the BIOS's own drive 80h, the BIOS numbers taken out of the
    numbers, those answered "not ready", those whose controller the BIOS does not name), each
    number by the BIOS's own numbering; a pure function of the screen's lines"""
    own, out, ready, nopath = 0, [], [], []
    for ln in lines:
        if TO_SELF in ln:
            own += 1
        for n in range(0x80, 0x88):
            if TO_OUT % n in ln:
                out.append(n)
            if TO_NOTREADY % n in ln:
                ready.append(n)
            if TO_NOPATH % n in ln:
                nopath.append(n)
    return own, out, ready, nopath


I13_08 = r"I13 08 ([0-9A-F]{2}) CF=([01]) AH=([0-9A-F]{2}) DL=([0-9A-F]{2})"
I13_READ = r"I13 READ ([0-9A-F]{2}) CF=([01]) AH=([0-9A-F]{2})(?: (.*))?"
I13_WRITE = r"I13 WRITE ([0-9A-F]{2}) CF=([01]) AH=([0-9A-F]{2})"


def i13_calls(text):
    """the INT 13h calls tests/boot/bti13.asm made in the guest, its lines read: {"08": {drive:
    (CF, AH, DL)}, "read": {drive: (CF, AH, the first bytes read)}, "write": {drive: (CF, AH)}};
    a pure function of the guest's text"""
    out = {"08": {}, "read": {}, "write": {}}
    for ln in text.splitlines():
        m = re.fullmatch(I13_08, ln.strip())
        if m:
            out["08"][int(m.group(1), 16)] = (int(m.group(2)), int(m.group(3), 16), int(m.group(4), 16))
            continue
        m = re.fullmatch(I13_READ, ln.strip())
        if m:
            out["read"][int(m.group(1), 16)] = (int(m.group(2)), int(m.group(3), 16), m.group(4) or "")
            continue
        m = re.fullmatch(I13_WRITE, ln.strip())
        if m:
            out["write"][int(m.group(1), 16)] = (int(m.group(2)), int(m.group(3), 16))
    return out


def wrote_sector(num):
    """the sector tests/boot/bti13.asm writes at LBA 1 of a kept disk numbered num: its mark of
    the number and zeros to the end of the sector"""
    return WROTE.encode("ascii") + b"%02X" % num + bytes(512 - len(WROTE) - 2)


def uas_boot_verdict(expect, ev, ck, starts):
    location = re.escape(ev["uas_location"])
    probe = re.compile(r"^dos: storage: probe " + location +
                       r" device [0-9a-f]{4}:[0-9a-f]{4} speed (\d+) descriptors (\d+) (.+)$", re.M)
    descriptor = re.compile(r"^dos: storage: descriptor " + location +
                            r" if (\d+) alt (\d+) subclass ([0-9a-f]{2})"
                            r" protocol ([0-9a-f]{2}) endpoints (\d+)$", re.M)
    logs = ev.get("boot_logs") or []
    probes = ev.get("i13") or []
    expected = ev.get("sector80") or b""

    def high_speed_uas(log):
        log = log.replace("\r\n", "\n")
        matches = list(probe.finditer(log))
        if len(matches) != 1:
            return False
        match = matches[0]
        speed, count, outcome = match.groups()
        binding = re.fullmatch(r"bound (\d+)/(\d+)/62", outcome)
        rows = descriptor.findall(log[:match.start()])
        return (speed == "2" and binding is not None and
                len(rows) == int(count) == len({row[:2] for row in rows}) and
                (*binding.groups(), "06", "62", "4") in rows)

    for s in starts:
        log = logs[s - 1] if s <= len(logs) else ""
        loader, handover, driver = log.partition(DRV_BANNER)
        tag = "start %d: " % s
        ck[tag + "the loader bound the boot device at high speed with UAS"] = high_speed_uas(loader)
        if expect == "taken":
            ck[tag + "the DOS driver bound the boot device at high speed with UAS"] = \
                bool(handover) and high_speed_uas(driver)
        output = probes[s - 1] if s <= len(probes) else ""
        sectors = I13_SECTOR80.findall(output.replace("\r\n", "\n"))
        ck[tag + "INT 13h read of drive 80h matched sector 0 of the boot image"] = \
            len(expected) == 512 and len(sectors) == 1 and bytes.fromhex(sectors[0]) == expected


def disk_verdict(expect, ev):
    """the checks of a reading, a pure function of what was read (tests/boot/rigtest.py holds
    it): ev["boots"] a list, one entry a start of the machine, of the screen's lines seen in
    it; ev["e9"] port E9h's text (the driver writes every line there); ev["marks"] how often
    DOS reached the end of its AUTOEXEC.BAT; ev["files"] the files read from the disks after
    QEMU closed them, ev["src"] the 64 KB file put on the USB disk and ev["ide"] each IDE
    disk's mark (its file, by the index of the disk); with --bios stock-floppy-first also
    ev["kept"] each kept BIOS disk (its number, name, mark sector and the sector written),
    ev["i13"] each start's guest INT 13h lines (an entry a start, every one required) and
    ev["stick2"] the second stick's file mark. With --uas-model, ev["uas_location"] is
    the target controller and port, ev["sector80"] the expected sector zero and
    ev["boot_logs"] the E9h text of each start, with or without --uas-model."""
    boots = ev["boots"]
    seen = [ln for b in boots for ln in b]
    e9 = ev.get("e9") or ""
    files = ev["files"]
    want = 2 if expect == "taken" else 1

    def shown(s):
        return any(s in ln for ln in seen) or s in e9

    def in_boots(s):
        return sum(1 for b in boots if any(s in ln for ln in b))

    def in_start(i, s):
        logs = ev.get("boot_logs") or []
        return (i < len(boots) and any(s in ln for ln in boots[i])) or (i < len(logs) and s in logs[i])

    def image_disk(b):
        return any(ln.startswith(IMG_DISK[0]) and ln.endswith(IMG_DISK[1]) for ln in b)

    ck = {}
    ck["the machine started %d time(s)" % want] = len(boots) == want
    ck["the loader's banner in every start"] = len(boots) > 0 and all(any(LDR_BANNER in ln for ln in b) for b in boots)
    ck["the image's USB disk named drive 80h in every start"] = len(boots) > 0 and all(image_disk(b) for b in boots)
    ck["the loader serving it as drive 80h in every start"] = len(boots) > 0 and in_boots(LDR_SERVE) == len(boots)
    ck["no failure line of the loader"] = not any(f in ln for f in LDR_FAILS for ln in seen)
    ck["DOS at the end of its AUTOEXEC.BAT %d time(s)" % want] = ev["marks"] == want
    btxt = (files.get("BOOTS.TXT") or b"").decode("ascii", "replace")
    ck["BOOTS.TXT counts %d start(s)" % want] = btxt.count("boot") == want
    starts = range(1, want + 1)
    ck["DIR of C:\\RDCU written in every start"] = all(b"SRC64" in (files.get("DIR%d.TXT" % s) or b"").upper()
                                                     for s in starts)
    ck["the 64 KB copy on the USB disk equal to its source in every start"] = \
        all(files.get("CPY%d.BIN" % s) == ev["src"] for s in starts)
    for n, mark in enumerate(ev["ide"]):
        num = 0x81 + n
        ck["IDE disk %d read as %02Xh: its file on the USB disk in every start" % (n + 1, num)] = \
            all(files.get("ID%d%d.TXT" % (n + 1, s)) == mark for s in starts)
        ck["IDE disk %d written as %02Xh: the 64 KB file on its image in every start" % (n + 1, num)] = \
            all(files.get("IDE%d:RDCUW%d.BIN" % (n + 1, s)) == ev["src"] for s in starts)
    if ev.get("stick2") is not None:
        num = 0x81 + len(ev["ide"])
        ck["the second stick read as %02Xh: its file on the USB disk in every start" % num] = \
            all(files.get("ST%d.TXT" % s) == ev["stick2"] for s in starts)
    ck[HOST_FSCK_CHECK] = fsck_check_value(ev["fsck"], ev.get("host_fsck_deferred", False), ev.get("system"))
    if ev.get("bios"):
        outcomes = [takeout_outcomes(b) for b in boots]
        ck["the BIOS's USB disk taken out of its numbers"] = \
            len(boots) > 0 and all(o[0] + len(o[1]) == 1 for o in outcomes)
        ck["no BIOS disk answered \"not ready\""] = not any(o[2] for o in outcomes)
        ck["no USB disk whose controller the BIOS does not name"] = not any(o[3] for o in outcomes)
        kept = ev.get("kept") or []
        probes = ev.get("i13") or []
        ck["the guest's INT 13h probe read in every start"] = len(probes) == want and all(probes)
        for s in starts:
            tag = "start %d: " % s
            calls = i13_calls(probes[s - 1]) if s <= len(probes) else i13_calls("")
            n80 = calls["08"].get(0x80)
            ck[tag + "INT 13h 08h on 80h: the kept disks and the USB disk"] = \
                n80 is not None and n80[0] == 0 and n80[2] == len(kept) + 1
            nxt = 0x80 + len(kept) + 1
            call = calls["08"].get(nxt)
            ck[tag + "INT 13h 08h on %02Xh: no disk" % nxt] = call is not None and call[0] == 1 and call[1] == 1
            for k in kept:
                num = k["num"]
                rd = calls["read"].get(num)
                wr = calls["write"].get(num)
                ck[tag + "%s read as %02Xh: its mark sector" % (k["what"], num)] = \
                    rd is not None and rd[0] == 0 and rd[2] == k["mark"]
                ck[tag + "%s written as %02Xh: the write said" % (k["what"], num)] = wr is not None and wr[0] == 0
        for k in kept:
            num = k["num"]
            ck["%s written as %02Xh: the mark sector on its image" % (k["what"], num)] = \
                k["written"] == wrote_sector(num)
            ck["%s's mark sector on its image after the run" % k["what"]] = k["sector"][:len(k["mark"])] == k["mark"].encode("ascii")
    if ev.get("uas_location"):
        uas_boot_verdict(expect, ev, ck, starts)
    if expect == "serve":
        ck["no line of the driver"] = not any(shown(m) for m in (DRV_BANNER, DRV_TAKEN, DRV_NOSTOP, DRV_REFUSED, DRV_NOTSERVED, DRV_BACK, DRV_LOST, DRV_TFAIL, DRV_NOEMB, DRV_NOTINST))
        return ck
    if ev.get("system") in CHKDSK_IN_GUEST:
        ck["CHKDSK of C: whole, nothing found, in every start"] = \
            all(chkdsk_ok(ev.get("system"), (files.get("CHK%d.TXT" % s) or b"").decode("cp437", "replace")) for s in starts)
    ck["no refusal of the stop"] = not shown(DRV_REFUSED) and not shown(DRV_NOSTOP)
    ck["no terminal line"] = not shown(DRV_LOST)
    if expect == "taken":
        # once a start: seen in each, and port E9h's log never holds more, in a slice or in all
        ck["the driver took drive 80h over in every start"] = \
            all(in_start(i, DRV_TAKEN) for i in range(want)) and e9.count(DRV_TAKEN) <= want and \
            all(log.count(DRV_TAKEN) <= 1 for log in ev.get("boot_logs") or [])
        ck["the driver installed"] = not shown(DRV_NOTINST) and not shown(DRV_NOTSERVED)
        if ev.get("v86"):
            pat = re.compile(DRV_V86)
            ck["the driver loaded in V86 mode by VCPI in every start"] = \
                max(len(pat.findall(e9)), sum(1 for b in boots if any(pat.search(ln) for ln in b))) == want
            ck["no real-mode line of the driver"] = not shown(DRV_RAW)
    elif expect == "back":
        ck["no take-over said where INIT fails"] = not shown(DRV_TAKEN)
        ck["the test build's failure after the stop"] = shown(DRV_TFAIL)
        ck["drive 80h not served by the driver"] = shown(DRV_NOTSERVED)
        ck["drive 80h served by the loader again"] = shown(DRV_BACK)
        ck["the driver not installed"] = shown(DRV_NOTINST)
        ck["the lines in their order"] = order(e9, (DRV_TFAIL, DRV_NOTSERVED, DRV_BACK, DRV_NOTINST))
    else:
        ck["the driver refused its memory"] = shown(DRV_NOEMB)
        ck["the loader never asked"] = not shown(DRV_TAKEN) and not shown(DRV_BACK)
    return ck


def next_start(boots, up, have):
    """a new start of the machine: the mark of the start before was on the screen (up) and is
    gone (the screen cleared); the new start's list opened before the snapshot that shows it is
    kept, so that its lines are not given to the start before. (boots, up)"""
    if up and not have:
        return boots + [[]], False
    return boots, up


def order(text, lines):
    """the lines in text, each after the one before it"""
    at = -1
    for s in lines:
        at = text.find(s, at + 1)
        if at < 0:
            return False
    return True


def disk_batch(sysname, expect, nide, bios=False, stick2=False, uas=False):
    """the USB disk's AUTOEXEC.BAT: the start counted and its number in S (1, or 2 where a
    start was counted before), then into files of that start's own names, so that a second
    start overwrites nothing of the first: DIR, the 64 KB copy, each IDE disk's file read to C:
    and the 64 KB file written to it, a second stick's file read, CHKDSK where the driver is
    loaded, and the guest's INT 13h calls with --bios or --uas-model (tests/boot/bti13.asm);
    each target deleted first (COPY asks before it overwrites on some DOSes), the mark last"""
    s = hostrun.SYSTEMS[sysname]
    L = ["@ECHO OFF", "PROMPT $P$G", "PATH " + s["path"], "SET TEMP=C:\\RDCU",
         "IF EXIST C:\\RDCU\\BOOTS.TXT SET S=2", "IF NOT EXIST C:\\RDCU\\BOOTS.TXT SET S=1",
         "ECHO boot>> C:\\RDCU\\BOOTS.TXT", "DIR C:\\RDCU > C:\\RDCU\\DIR%S%.TXT"]
    targets = ["C:\\RDCU\\CPY%S%.BIN"] + ["C:\\RDCU\\ID%d%%S%%.TXT" % (n + 1) for n in range(nide)] + \
              ["%s:\\RDCUW%%S%%.BIN" % chr(ord("D") + n) for n in range(nide)]
    if stick2:
        targets.append("C:\\RDCU\\ST%S%.TXT")
    for t in targets:
        L.append("IF EXIST %s DEL %s" % (t, t))
    L.append("COPY C:\\RDCU\\SRC64.BIN C:\\RDCU\\CPY%S%.BIN > C:\\RDCU\\COPY%S%.TXT")
    for n in range(nide):
        d = chr(ord("D") + n)
        L.append("COPY %s:\\RDCUIDE.TXT C:\\RDCU\\ID%d%%S%%.TXT >> C:\\RDCU\\COPY%%S%%.TXT" % (d, n + 1))
        L.append("COPY C:\\RDCU\\SRC64.BIN %s:\\RDCUW%%S%%.BIN >> C:\\RDCU\\COPY%%S%%.TXT" % d)
    if stick2:
        # the second stick is the last of the kept disks, after the IDE disks
        d = chr(ord("D") + nide)
        L.append("COPY %s:\\RDCUS2.TXT C:\\RDCU\\ST%%S%%.TXT >> C:\\RDCU\\COPY%%S%%.TXT" % d)
    if expect != "serve" and sysname in CHKDSK_IN_GUEST:
        L.append("CHKDSK C: > C:\\RDCU\\CHK%S%.TXT")
    if bios or uas:
        L.append("C:\\RDCU\\BTI13.COM > C:\\RDCU\\I13%S%.TXT")
    L.append("ECHO " + hostrun.MARK)
    return "\r\n".join(L) + "\r\n"


def assemble_probe(nasm, com, probe80, probe_edd, bios):
    defines = ["-DPROBE_BOOT"] if probe80 else []
    if probe_edd:
        defines.append("-DPROBE_EDD")
    if not bios:
        defines.append("-DBOOT_ONLY")
    subprocess.check_call([nasm, "-f", "bin", *defines, "-o", com, os.path.join(HERE, "bti13.asm")])


def run_disk(a):
    """--case serve (record 0017, section 10.4, step 4) and --case handover (section 10.5,
    step 5): DOS of --system started from the USB disk, a qcow2 overlay of --stick on a
    controller of --hc, by the loader from the start floppy; --ide IDE disks beside it, each
    a FAT16 disk made here with a mark file and, with --bios, a mark sector, numbered 81h and up
    by the loader; --stick2 a second USB stick on a controller of another type, present from boot;
    --bios stock-floppy-first the stock SeaBIOS with the floppy first and the sticks present
    from power on (record 0017, section 10, way iii), its take-out lines judged as well.
    handover puts
    --driver as C:\\RDCU\\RDCUDOS.SYS with --core-file beside it and loads it from CONFIG.SYS;
    --undo (the test build's RDCUDOSF.SYS as --driver) reads the undo, --mem 10 the driver
    refused before it asks the loader; otherwise Ctrl+Alt+Del once DOS is up, and the whole
    reading again"""
    if not (a.loader and (a.image or a.make720) and a.core_file and a.stick and a.hc and a.system):
        raise SystemExit("bootrun.py: --case %s needs --image or --make720, --loader, --core-file, --stick, "
                         "--hc and --system" % a.case)
    if a.case == "handover" and not a.driver:
        raise SystemExit("bootrun.py: --case handover needs --driver")
    if a.ide not in (0, 1, 2):
        raise SystemExit("bootrun.py: --ide 0, 1 or 2")
    expect = a.expect or disk_expect(a.case, a.undo, a.mem)
    probe80 = bool(a.uas_model)
    probe_disk = a.bios or probe80
    sector80 = get_sector(a.stick, 0) if probe80 else None
    run = fresh_run_dir(a.run, [a.image, a.bs, a.loader, a.core_file, a.stick, a.driver])
    res = {"case": a.case, "expect": expect, "system": a.system, "hc": a.hc, "plug": a.plug, "mem": a.mem,
           "cpu": a.cpu, "cfg": a.cfg, "stick": a.stick, "driver": a.driver, "ide": a.ide, "v86": a.v86,
           "bios": a.bios, "stick2": a.stick2, "uas_model": a.uas_model, "checks": {}, "ok": False}
    flop = start_floppy(a, run, res)
    st = os.path.join(run, "stick.qcow2")
    make_disk(a.stick, st, a.qemu)
    s = hostrun.SYSTEMS[a.system]
    src = hostrun.gen_data(65536, 12)
    put = {"/" + s["config"]: hostrun.config_sys(a.system, "none", driver=a.case == "handover").encode("ascii"),
           "/" + s["autoexec"]: disk_batch(a.system, expect, a.ide, bios=bool(a.bios),
                                           stick2=bool(a.stick2), uas=probe80).encode("ascii"),
           "/RDCU/SRC64.BIN": src}
    if a.case == "handover":
        put["/RDCU/RDCUDOS.SYS"] = open(a.driver, "rb").read()
        put["/RDCU/RDCUCORE.BIN"] = open(a.core_file, "rb").read()
        res["driver_crc32"] = "%08X" % zlib.crc32(put["/RDCU/RDCUDOS.SYS"])
    if probe_disk:
        com = os.path.join(run, "bti13.com")
        assemble_probe(a.nasm, com, probe80, a.probe_edd, a.bios)
        res["int13_boot_read"] = ("edd" if a.probe_edd else "chs") if probe80 else None
        put["/RDCU/BTI13.COM"] = open(com, "rb").read()
    if a.v86:
        put["/" + s["config"]] = v86_config_sys(a.v86, True).encode("ascii")
        res["config_sys"] = put["/" + s["config"]].decode("ascii")
        for f in V86_FILES[a.v86]:
            if not hostrun.get_file(st, f):
                raise SystemExit("bootrun.py: --v86 %s: %s is not on the USB disk" % (a.v86, f))
    hostrun.put_files(st, put)
    marks, ides, kept = [], [], []
    for n in range(a.ide):
        mark = ("RDCU IDE disk %d, read as %02Xh through RDCUBOOT\r\n" % (n + 1, 0x81 + n)).encode("ascii")
        p = os.path.join(run, "ide%d.img" % (n + 1))
        hostrun.make_vol(p, 16, False, {"RDCUIDE.TXT": mark}, "RDCUIDE%d" % (n + 1))
        if a.bios:
            put_mark_sector(p, ("RDCU-MARK-IDE%d" % (n + 1)).encode("ascii"))
            kept.append({"num": 0x81 + n, "what": "IDE disk %d" % (n + 1),
                         "mark": "RDCU-MARK-IDE%d" % (n + 1), "path": p})
        marks.append(mark)
        ides.append(p)
    stick2 = None
    stick2_img = None
    if a.stick2:
        # the second stick is the last of the kept disks, after the IDE disks
        n = 0x81 + a.ide
        stick2 = ("RDCU second stick, read as %02Xh through RDCUBOOT\r\n" % n).encode("ascii")
        stick2_img = os.path.join(run, "stick2.img")
        hostrun.make_vol(stick2_img, 16, False, {"RDCUS2.TXT": stick2}, "RDCUSTK2")
        if a.bios:
            put_mark_sector(stick2_img, b"RDCU-MARK-ST2")
            kept.append({"num": n, "what": "the second stick", "mark": "RDCU-MARK-ST2", "path": stick2_img})
    e9 = os.path.join(run, "e9.log")
    cmd = [a.qemu, "-machine", "pc", "-m", str(a.mem), "-vga", "std", "-display", "none", "-net", "none",
           "-serial", "none", "-parallel", "none",
           "-chardev", "file,id=sbios,path=%s" % os.path.join(run, "seabios.log"),
           "-device", "isa-debugcon,iobase=0x402,chardev=sbios",
           "-chardev", "file,id=e9,path=%s" % e9, "-device", "isa-debugcon,iobase=0xe9,chardev=e9",
           "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port]
    if a.cpu:
        cmd += ["-cpu", a.cpu]
    cmd += ["-drive", "if=floppy,index=0,format=raw,file=%s" % flop]
    for n, p in enumerate(ides):
        cmd += ["-drive", "if=ide,index=%d,format=raw,file=%s" % (n, p)]
    controller, stick_devs = boot_storage(a)
    cmd += ["-boot", "order=a", "-device", controller,
            "-drive", "if=none,id=stick,format=qcow2,file=%s" % st]
    if a.plug == "boot":
        cmd += device_options(stick_devs)
    if a.stick2:
        # a second controller of that type, its stick present from boot so that the BIOS numbers
        # it; with /NOXHCI the image leaves it to the BIOS (record 0017, section 10.4.1)
        hc2 = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci", "xhci": "qemu-xhci"}[a.stick2]
        cmd += ["-device", "%s,id=hc1" % hc2,
                "-drive", "if=none,id=stick2,format=raw,file=%s" % stick2_img,
                "-device", "usb-storage,id=st1,drive=stick2,bus=hc1.0"]
    with open(os.path.join(run, "qemu.cmd.txt"), "w") as f:
        f.write(" ".join(cmd) + "\n")
    if a.stick_tb:                      # the same volume at the start of a larger disk
        subprocess.check_call([hostrun.QEMU_IMG, "resize", "-q", st, "%dT" % a.stick_tb])
    proc = subprocess.Popen(cmd, stdout=open(os.path.join(run, "qemu.out.txt"), "wb"), stderr=subprocess.STDOUT)
    res["qemu_pid"] = proc.pid
    q = None
    boots = [[]]
    log_cuts = [0]
    nmarks = 0
    want = 2 if expect == "taken" else 1
    try:
        q = Qmp(a.port)
        t0 = time.time()
        plugged = a.plug == "boot"
        up = False                      # the mark on the screen in this start
        while time.time() - t0 < a.timeout:
            scr = screen_text(q, os.path.join(run, "screen.vga"))
            lines = logical_lines(scr)
            have = any(hostrun.MARK in ln for ln in lines)
            boots, up = next_start(boots, up, have)
            for ln in lines:
                if ln not in boots[-1]:
                    boots[-1].append(ln)
            if not plugged and any(LDR_BANNER in ln for ln in lines):
                hotplug_boot_storage(q, stick_devs)
                plugged = True
                res["plugged_at"] = round(time.time() - t0, 1)
            if have and not up:
                up = True
                nmarks += 1
                res.setdefault("mark_at", []).append(round(time.time() - t0, 1))
                if nmarks >= want:
                    break
                time.sleep(2)
                q.cmd("screendump", filename=os.path.join(run, "screen-%d.png" % nmarks), format="png")
                log_cuts.append(len(read(e9)))
                q.keys("ctrl", "alt", "delete")
                res["restart_at"] = round(time.time() - t0, 1)
            if any(f in ln for f in LDR_FAILS[:2] for ln in lines):
                break
            time.sleep(0.5)
        res["seconds"] = round(time.time() - t0, 1)
        time.sleep(3)                   # DOS's last writes
        try:
            q.cmd("screendump", filename=os.path.join(run, "screen.png"), format="png")
        except RuntimeError:
            pass
    finally:
        if q:
            try:
                q.cmd("quit")
            except Exception:
                pass
            q.close()
        try:
            proc.wait(20)
        except subprocess.TimeoutExpired:
            proc.kill()
    if a.stick_tb:                      # its own size again for the host's checks
        size = os.path.getsize(a.stick)
        past = [e for e in json.loads(subprocess.check_output([hostrun.QEMU_IMG, "map", "--output=json", st]))
                if e.get("data") and e["start"] + e["length"] > size + (1 << 16)]
        res["written_past_the_volume"] = past[:4]
        res["stick_tb"] = a.stick_tb
        subprocess.check_call([hostrun.QEMU_IMG, "resize", "-q", "--shrink", st, str(size)])
    # the overlay tied to this run: its SHA-256, its base's and the checked partition's
    link = {"overlay": os.path.abspath(st), "overlay_sha256": file_sha256(st),
            "base": os.path.abspath(a.stick), "base_sha256": file_sha256(a.stick)}
    fsck = host_fsck(st, a.qemu, run, link)
    res["overlay"] = link
    print("bootrun: overlay sha256 %s, base %s sha256 %s, partition sha256 %s"
          % (link["overlay_sha256"], link["base"], link["base_sha256"], link.get("partition_sha256")))
    report_host_fsck(res, fsck, a.host_fsck_deferred, a.system)
    if res.get("written_past_the_volume"):
        res["checks"] = {"nothing written past the volume of the large disk": False}
        return finish_disk_run(a, expect, run, res)
    if fsck[0] == -1:
        # Partition evidence can be too damaged for pyfatfs to open.
        res["checks"] = {HOST_FSCK_CHECK: False}
        return finish_disk_run(a, expect, run, res)
    files = {"BOOTS.TXT": hostrun.get_file(st, "/RDCU/BOOTS.TXT")}
    for s in range(1, want + 1):
        for n in ("DIR%d.TXT", "COPY%d.TXT", "CPY%d.BIN", "CHK%d.TXT"):
            files[n % s] = hostrun.get_file(st, "/RDCU/" + n % s)
        for i, p in enumerate(ides):
            files["ID%d%d.TXT" % (i + 1, s)] = hostrun.get_file(st, "/RDCU/ID%d%d.TXT" % (i + 1, s))
            files["IDE%d:RDCUW%d.BIN" % (i + 1, s)] = hostrun.get_vol(p, "RDCUW%d.BIN" % s)
        if probe_disk:
            files["I13%d.TXT" % s] = hostrun.get_file(st, "/RDCU/I13%d.TXT" % s)
        if a.stick2:
            files["ST%d.TXT" % s] = hostrun.get_file(st, "/RDCU/ST%d.TXT" % s)
    for k in kept:
        k["written"] = get_sector(k["path"], 1)     # the guest's mark, at LBA 1
        k["sector"] = get_sector(k["path"], 2)      # the rig's mark, at LBA 2
    if a.system not in CHKDSK_IN_GUEST:
        res["note"] = "Guest CHKDSK does not support FAT32"
    own, out, ready, nopath = takeout_outcomes([ln for b in boots for ln in b])
    res["takeout"] = {"self80": own, "taken": out, "notready": ready, "nopath": nopath}
    res["kept"] = [{"num": k["num"], "what": k["what"], "written": "%08X" % zlib.crc32(k["written"])}
                   for k in kept]
    probes = []
    if probe_disk:
        # each start's own probe, so that a failed probe after the restart is not the first's
        probes = [(files.get("I13%d.TXT" % s) or b"").decode("cp437", "replace")
                  for s in range(1, want + 1)]
    log = read(e9)
    ev = {"boots": boots, "e9": log, "marks": nmarks, "files": files, "src": src, "ide": marks,
          "system": a.system, "fsck": fsck, "bios": bool(a.bios), "stick2": stick2, "kept": kept,
          "i13": probes, "v86": a.v86, "host_fsck_deferred": a.host_fsck_deferred,
          # port E9h's log cut at each restart, a slice a start
          "boot_logs": [log[first:last] for first, last in zip(log_cuts, log_cuts[1:] + [len(log)])]}
    if probe80:
        # QEMU numbers xHCI USB 2.0 ports after the four SuperSpeed ports.
        port = int(stick_devs[0]["port"])
        location = "c0330/%d/0" % (4 + port) if a.hc == "xhci" else "c0320/%d/0" % port
        ev.update(uas_location=location, sector80=sector80)
    res["checks"] = disk_verdict(expect, ev)
    res["boots"] = boots
    res["e9"] = ev["e9"][-12000:]
    res["files"] = {k: (v.decode("cp437", "replace") if v is not None and k.endswith(".TXT") else
                        (None if v is None else {"bytes": len(v), "crc32": "%08X" % zlib.crc32(v)}))
                    for k, v in files.items()}
    res["seabios_log"] = read(os.path.join(run, "seabios.log"))[-3000:]
    return finish_disk_run(a, expect, run, res)


def finish_disk_run(a, expect, run, res):
    checks = res["checks"]
    state = leg_state(checks)
    res["state"], res["ok"], res["incomplete"] = state, state == "PASS", state == "INCOMPLETE"
    with open(os.path.join(run, "result.json"), "w") as f:
        json.dump(res, f, indent=1)
    print("bootrun: %s %s %s %s: %s %s" % (a.case, expect, a.system, a.hc, state, json.dumps(checks)))
    if state == "INCOMPLETE":
        print("INCOMPLETE: every check true but %s, which is deferred: exit %d"
              % (HOST_FSCK_CHECK, LEG_EXIT[state]))
    return LEG_EXIT[state]


def start_floppy(a, run, res):
    """the start floppy in the run folder, as the maker makes it (record 0017, section 9): a
    copy of --image (or a 720 KB floppy made by boottest.py's builder with --make720), its
    BPB kept under RDCUBS.BIN's code, RDCUBOOT.BIN (--loader), RDCUCORE.BIN (--core-file,
    else a stand-in with ldrtest.py's header) and, with --cfg, RDCUBOOT.CFG; its path"""
    img = os.path.join(run, "floppy.img")
    if a.make720:
        d, fs0 = boottest.floppy(a.make720)
        fs0.write(b"\xeb\x3c\x90" + bytes(507) + b"\x55\xaa")     # a jump and the signature, as pyfatfs asks
        with open(img, "xb") as f:
            for lba in range(d.total):
                f.write(d.get(lba))
        res["image"] = "made by boottest.py's builder, %d KB" % a.make720
    else:
        copy_new(a.image, img)
        res["image"] = a.image
    size0 = os.path.getsize(img)
    with open(img, "rb") as f:
        old = f.read(512)
    if fat_kind(old) is None:
        raise SystemExit("bootrun.py: not FAT12 or FAT16")
    loader = open(a.loader, "rb").read()
    if a.core_file:
        core = open(a.core_file, "rb").read()
    else:
        import ldrtest
        core = ldrtest.core_image(contract=ldrtest.CORE_CONTRACT)
    res["loader"] = {"bytes": len(loader), "crc32": "%08X" % zlib.crc32(loader)}
    res["core"] = {"bytes": len(core), "crc32": "%08X" % zlib.crc32(core),
                   "file": a.core_file or "a stand-in with the header of ldrtest.py"}
    fs = PyFatFS(img, offset=0)
    deleted = []
    try:
        for n in ("/RDCUBOOT.BIN", "/RDCUCORE.BIN", "/RDCUBOOT.CFG"):
            if fs.exists(n):
                fs.remove(n)
        need = len(core) + len(loader) + 16384
        # the floppy's own system is not started (its boot sector is replaced): any file
        # may go, in its folders too, largest first
        files = sorted(((fs.getinfo(p, namespaces=["details"]).size or 0, p)
                        for p in fs.walk.files("/")), reverse=True)
        while free_bytes(fs, last_cluster(old)) < need and files:
            size, p = files.pop(0)
            fs.remove(p)
            deleted.append(p.lstrip("/"))
        if free_bytes(fs, last_cluster(old)) < need:
            raise SystemExit("bootrun.py: no room for the loader and the core on the floppy")
        with fs.openbin("/RDCUBOOT.BIN", "w") as f:
            f.write(loader)
        with fs.openbin("/RDCUCORE.BIN", "w") as f:
            f.write(core)
        if a.cfg:
            with fs.openbin("/RDCUBOOT.CFG", "w") as f:
                f.write(a.cfg.encode("ascii") + b"\r\n")
    finally:
        fs.close()
    res["deleted"] = deleted
    grown(img, size0)
    bs = open(a.bs, "rb").read()
    with open(img, "r+b") as f:
        cur = f.read(512)
        f.seek(0)
        f.write(bs[:0x0B] + cur[0x0B:0x3E] + bs[0x3E:])
    return img


def put_mark_sector(path, text):
    """a known sector at LBA 2 of a raw disk made here, in the gap before its partition (sector
    63): the mark the guest reads and prints (tests/boot/bti13.asm)"""
    with open(path, "r+b") as f:
        f.seek(2 * 512)
        f.write(text + bytes(512 - len(text)))


def get_sector(path, lba):
    """one sector of a raw image, read after QEMU has closed it"""
    with open(path, "rb") as f:
        f.seek(lba * 512)
        return f.read(512)


def free_bytes(fs, last):
    """the free clusters' bytes of a pyfatfs file system, clusters 2 to last alone (pyfatfs
    counts and gives out the FAT's entries past the volume's last cluster as well, and a file
    put there makes the image longer than its volume)"""
    f = fs.fs
    free = sum(1 for c in range(2, min(len(f.fat), last + 1)) if f.fat[c] == 0)
    return free * f.bytes_per_cluster


def grown(img, size0):
    """refused when the image's length changed while the files were written"""
    if os.path.getsize(img) != size0:
        raise SystemExit("bootrun.py: the image grew from %d to %d bytes while the files were "
                         "written" % (size0, os.path.getsize(img)))


def read(p):
    try:
        with open(p, "rb") as f:
            return f.read().decode("ascii", "replace")
    except OSError:
        return ""


if __name__ == "__main__":
    sys.exit(main())
