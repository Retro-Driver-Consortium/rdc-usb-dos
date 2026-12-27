"""Windows 95 Setup on an empty disk, headless, by Setup's batch mode.

  win95setup.py --src FOLDER --bootimg BOOT.IMG --sys SYS.COM --mbr DISK
                --keys KEYS.CSV --image NAME --work DIR --port N
                [--mb 500] [--mem 32] [--timeout S] [--resets 3] [--no-key]
                [--extra "QEMU ARGS"] [--resume]

FOLDER holds the files of the CD's WIN95 folder (extracted beforehand, read
only). BOOT.IMG is a Windows 95 boot floppy and SYS.COM the SYS program of
the same MS-DOS 7: a copy of the floppy is made, its CONFIG.SYS and
AUTOEXEC.BAT replaced, and it boots the machine once (QEMU -boot
once=a,order=c) to run SYS C:. Setup cannot be run from a floppy boot (it
stops with SU-0013, unable to write to the startup drive), so the machine
is then restarted from C:, whose AUTOEXEC.BAT runs
C:\\WIN95\\SETUP A:\\MSBATCH.INF /IS once.

The disk (WORK\\disk.img): an MBR whose boot code is taken from the first
440 bytes of DISK (any disk that MS-DOS FDISK partitioned), one FAT16
partition at sector 63 in the geometry QEMU gives a disk below 504 MB (16
heads, 63 sectors), the files of FOLDER in C:\\WIN95, C:\\HIMEM.SYS from the
floppy, and that CONFIG.SYS and AUTOEXEC.BAT.

The product key. KEYS.CSV is the user's own file; the row whose "image"
column is NAME is read inside this process and its key put into the
[Setup] section of MSBATCH.INF as ProductID, written straight into the copy
of the floppy image. The key is never printed, logged or written to any
other file. At the first restart Setup makes (QMP's RESET event: Setup has
copied its files and read the batch file) the floppy is ejected and its
image deleted, and the deletion written to WORK\\setup.log. --no-key leaves
ProductID out, so that Setup stops on the screen asking for it (to read
which form it asks for); no key is then read at all.

The machine is dosvm.MACHINE with no USB controller. A second QMP port
(N+1) is opened for driving the guest by hand (dosvm.py --port N+1). The
script ends after --resets restarts made by the guest, when WORK\\stop
exists, or at the timeout, and leaves QEMU running; its PID is in
WORK\\setup.pid. A screendump every 30 seconds goes to WORK\\shots, of which
only the last 6 are kept. --resume starts QEMU again on WORK\\disk.img as
it is (no floppy, boot from C:), to go on after a stop.

Windows 95 stops with "While initializing device IOS: Windows protection
error" on QEMU's TCG at full speed (its timing loop overflows on a fast
processor); --extra "-icount shift=2" makes the guest's clock count 4 ns
per instruction, about a 250 MHz processor, and Setup goes on.
"""
import argparse
import csv
import glob
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402
import fatimg  # noqa: E402
from pyfatfs.PyFat import PyFat  # noqa: E402
from pyfatfs.PyFatFS import PyFatFS  # noqa: E402

FLOPPY_DROP = ["EBD.CAB", "ASPI2DOS.SYS", "ASPI4DOS.SYS", "ASPI8DOS.SYS", "ASPI8U2.SYS",
               "ASPICD.SYS", "BTCDROM.SYS", "BTDOSM.SYS", "FLASHPT.SYS", "OAKCDROM.SYS",
               "README.TXT", "SETRAMD.BAT", "FINDRAMD.EXE", "RAMDRIVE.SYS", "EBD.SYS"]

# Setup's batch file; @KEY@ becomes the ProductID line, or is left out.
BATCH = [
    "[Setup]",
    "Express=1",
    "InstallDir=\"C:\\WINDOWS\"",
    "InstallType=1",
    "EBD=0",
    "ChangeDir=0",
    "OptionalComponents=1",
    "Network=0",
    "CCP=0",
    "CleanBoot=0",
    "Display=0",
    "PenWinWarning=0",
    "Uninstall=0",
    "VRC=0",
    "NoPrompt2Boot=1",
    "TimeZone=\"Greenwich\"",
    "@KEY@",
    "",
    "[NameAndOrg]",
    "Name=\"RDC\"",
    "Org=\"RDC\"",
    "Display=0",
    "",
    "[Network]",
    "Display=0",
    "",
]

CONFIG = b"DEVICE=C:\\HIMEM.SYS\r\nFILES=40\r\nBUFFERS=20\r\n"
AUTOEXEC = (b"@ECHO OFF\r\nIF EXIST C:\\WINDOWS\\WIN.COM GOTO DONE\r\n"
            b"C:\\WIN95\\SETUP A:\\MSBATCH.INF /IS\r\n:DONE\r\n")


def make_disk(path, mb, src, mbrfrom, files):
    # whole cylinders: QEMU takes the geometry from where the partition ends
    total = mb * 2048 // (16 * 63) * (16 * 63)
    start = fatimg.START
    psize = total - start
    tmp = path + ".part"
    with open(tmp, "wb") as f:
        f.truncate(psize * 512)
    pf = PyFat()
    pf.mkfs(tmp, PyFat.FAT_TYPE_FAT16, size=psize * 512, label="WIN95")
    pf.close()
    with open(tmp, "r+b") as f:
        bs = bytearray(f.read(512))
        bs[0x15] = 0xF8                                    # fixed disk
        struct.pack_into("<HHI", bs, 0x18, 63, 16, start)  # sectors per track, heads, hidden
        bs[0x24] = 0x80                                    # BIOS drive number
        f.seek(0)
        f.write(bs)
    fs = PyFatFS(tmp)
    fs.makedirs("/WIN95", recreate=True)
    for p in sorted(glob.glob(os.path.join(src, "*"))):
        if os.path.isfile(p):
            fs.writebytes("/WIN95/" + os.path.basename(p).upper(), open(p, "rb").read())
    for n, data in files.items():
        fs.writebytes(n, data)
    fs.close()
    with open(mbrfrom, "rb") as f:
        mbr = bytearray(f.read(512))
    mbr[440:510] = bytes(70)
    mbr[446:462] = bytes([0x80]) + fatimg.chs(start) + bytes([0x06]) + fatimg.chs(total - 1) + \
        struct.pack("<II", start, psize)
    mbr[440:444] = b"RDC9"
    mbr[510:512] = b"\x55\xaa"
    with open(path, "wb") as out, open(tmp, "rb") as s:
        out.write(mbr)
        out.write(b"\0" * (start - 1) * 512)
        shutil.copyfileobj(s, out, 1 << 20)
        out.truncate(total * 512)
    os.remove(tmp)


TIPS_REG = (b"REGEDIT4\r\n\r\n"
            b"[HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Tips]\r\n"
            b"\"Show\"=hex:00,00,00,00\r\n")


def finish(disk):
    """After Setup: AUTOEXEC.BAT without the line that ran Setup, C:\\HIMEM.SYS
    removed (IO.SYS loads Windows' own), Logo=0 in MSDOS.SYS (so that what
    AUTOEXEC.BAT prints stays readable in text memory), and C:\\RT\\TIPS.REG,
    which turns the Welcome box off when imported by the real-mode REGEDIT
    (guestrun.py --cmd "C:\\WINDOWS\\REGEDIT C:\\RT\\TIPS.REG")."""
    fs = fatimg.open_fs(disk)
    fs.writebytes("/AUTOEXEC.BAT", b"@ECHO OFF\r\n")
    if fs.exists("/HIMEM.SYS"):
        fs.remove("/HIMEM.SYS")
    m = fs.readbytes("/MSDOS.SYS")
    fs.makedirs("/RT", recreate=True)
    fs.writebytes("/RT/TIPS.REG", TIPS_REG)
    fs.close()
    if b"Logo=" not in m:
        # MSDOS.SYS is read-only (pyfatfs refuses to write it, and empties
        # it in refusing): its attribute is cleared in the root directory
        # for the write and put back after
        m = m.replace(b"[Options]\r\n", b"[Options]\r\nLogo=0\r\n")
        off = fatimg.part_offset(disk)
        with open(disk, "r+b") as f:
            f.seek(off)
            bs = f.read(512)
            bps, spc, res, nfat, nroot = struct.unpack_from("<HBHBH", bs, 11)
            root = off + (res + nfat * struct.unpack_from("<H", bs, 22)[0]) * bps
            f.seek(root)
            i = f.read(nroot * 32).find(b"MSDOS   SYS")
            f.seek(root + i + 11)
            attr = f.read(1)[0]
            f.seek(root + i + 11)
            f.write(bytes([attr & 0xFE]))
        fs = fatimg.open_fs(disk)
        fs.writebytes("/MSDOS.SYS", m)
        fs.close()
        with open(disk, "r+b") as f:
            f.seek(root + i + 11)
            f.write(bytes([attr]))


def scrub(disk):
    """After Setup: deletes C:\\WINDOWS\\MSBATCH.INF, the copy of the batch
    file Setup keeps (with its ProductID line), and zeroes every free
    cluster of the FAT16 partition, so that no deleted copy of it stays on
    the disk. Windows itself keeps the product id in its registry
    (SYSTEM.DAT and its backups) and in USER.EXE; those stay."""
    fs = fatimg.open_fs(disk)
    for p in ("/WINDOWS/MSBATCH.INF",):
        if fs.exists(p):
            fs.remove(p)
    # the bytes after each file's end in its last cluster
    slack = []
    bpc = fs.fs.bytes_per_cluster
    for p in fs.walk.files("/"):
        e = fs._get_dir_entry(p)
        if e.filesize and e.filesize % bpc:
            last = list(fs.fs.get_cluster_chain(e.get_cluster()))[-1]
            slack.append((fs.fs.get_data_cluster_address(last) + e.filesize % bpc,
                          bpc - e.filesize % bpc))
    fs.close()
    off = fatimg.part_offset(disk)
    with open(disk, "r+b") as f:
        f.seek(off)
        bs = f.read(512)
        bps, spc, res, nfat, nroot = struct.unpack_from("<HBHBH", bs, 11)
        tot = struct.unpack_from("<H", bs, 19)[0] or struct.unpack_from("<I", bs, 32)[0]
        fatsz = struct.unpack_from("<H", bs, 22)[0]
        f.seek(off + res * bps)
        fat = f.read(fatsz * bps)
        data = off + (res + nfat * fatsz + nroot * 32 // bps) * bps
        nclus = (tot - (data - off) // bps) // spc
        zero = bytes(spc * bps)
        n = 0
        for c in range(2, nclus + 2):
            if struct.unpack_from("<H", fat, c * 2)[0] == 0:
                f.seek(data + (c - 2) * spc * bps)
                f.write(zero)
                n += 1
        for a, ln in slack:
            f.seek(off + a)
            f.write(bytes(ln))
    return n


def read_key(keys, image):
    with open(keys, newline="", encoding="utf-8", errors="replace") as f:
        for row in csv.DictReader(f):
            if row.get("image", "").strip() == image:
                return row.get("key", "").strip()
    raise SystemExit("no row for that image in the key file")


def make_floppy(path, bootimg, syscom, key):
    """The copy of the boot floppy; returns its HIMEM.SYS."""
    shutil.copyfile(bootimg, path)
    os.chmod(path, 0o644)
    fs = PyFatFS(path)
    for n in FLOPPY_DROP:
        if fs.exists("/" + n):
            fs.remove("/" + n)
    fs.writebytes("/CONFIG.SYS", b"DEVICE=A:\\HIMEM.SYS\r\nFILES=40\r\nBUFFERS=20\r\n")
    fs.writebytes("/SYS.COM", open(syscom, "rb").read())
    fs.writebytes("/AUTOEXEC.BAT", b"@ECHO OFF\r\nA:\\SYS.COM C:\r\nECHO @@SYSDONE\r\n")
    himem = fs.readbytes("/HIMEM.SYS")
    lines = [("ProductID=" + key) if (l == "@KEY@" and key) else l
             for l in BATCH if l != "@KEY@" or key]
    fs.writebytes("/MSBATCH.INF", ("\r\n".join(lines) + "\r\n").encode("ascii"))
    fs.close()
    del lines
    return himem


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True)
    ap.add_argument("--bootimg", required=True)
    ap.add_argument("--sys", required=True)
    ap.add_argument("--mbr", required=True)
    ap.add_argument("--keys")
    ap.add_argument("--image")
    ap.add_argument("--no-key", action="store_true")
    ap.add_argument("--work", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--mb", type=int, default=500)
    ap.add_argument("--mem", type=int, default=32)
    ap.add_argument("--timeout", type=int, default=7200)
    ap.add_argument("--resets", type=int, default=3)
    ap.add_argument("--extra", default="")
    ap.add_argument("--resume", action="store_true")
    ap.add_argument("--scrub", action="store_true")
    ap.add_argument("--stop-at-reset", action="store_true",
                    help="pause the machine at the guest's first restart and end")
    a = ap.parse_args()
    if a.scrub:
        finish(os.path.join(a.work, "disk.img"))
        print("%d free clusters zeroed" % scrub(os.path.join(a.work, "disk.img")))
        return
    os.makedirs(os.path.join(a.work, "shots"), exist_ok=True)
    disk = os.path.join(a.work, "disk.img")
    flop = os.path.join(a.work, "setupfd.img")
    extra = ["-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % (a.port + 1)] + a.extra.split()
    if a.resume:
        cmd = dosvm.qemu_command(disk, a.port, mem=a.mem, extra=extra)
    else:
        key = "" if a.no_key else read_key(a.keys, a.image)
        himem = make_floppy(flop, a.bootimg, a.sys, key)
        key = None
        make_disk(disk, a.mb, a.src, a.mbr,
                  {"/HIMEM.SYS": himem, "/CONFIG.SYS": CONFIG, "/AUTOEXEC.BAT": AUTOEXEC})
        cmd = dosvm.qemu_command(disk, a.port, mem=a.mem, floppy=flop, boot="once=a,order=c",
                                 extra=extra)
    p = dosvm.start(cmd, os.path.join(a.work, "setup"))
    q = dosvm.Qmp(a.port)
    t0 = time.time()
    resets = 0
    n = 0
    log = open(os.path.join(a.work, "setup.log"), "a")
    try:
        if a.resume:
            resets = 1
            log.write("resumed from the disk as it is\n")
        else:
            scr = dosvm.Screen(q, os.path.join(a.work, "text.bin"))
            if scr.wait("@@SYSDONE", 300) is None:
                raise SystemExit("SYS C: did not finish")
            log.write("%6d s: system transferred to C:, restart\n" % (time.time() - t0))
            q.cmd("system_reset")
            time.sleep(3)
            q.status()
            q.events = []
        while time.time() - t0 < a.timeout and resets < (1 if a.stop_at_reset else a.resets) \
                and p.poll() is None and not os.path.exists(os.path.join(a.work, "stop")):
            time.sleep(1 if a.stop_at_reset else 5)
            q.status()
            for ev in q.events:
                if ev.get("event") == "RESET":
                    resets += 1
                    log.write("%6d s: restart %d\n" % (time.time() - t0, resets))
                    if resets == 1 and a.stop_at_reset:
                        q.cmd("stop")
                        log.write("machine paused at the first restart\n")
                    if resets == 1 and not a.resume:
                        q.floppy(None)
                        for _ in range(20):
                            try:
                                os.remove(flop)
                                break
                            except OSError:
                                time.sleep(1)
                        log.write("floppy image deleted: %s\n" % (not os.path.exists(flop)))
                    log.flush()
            q.events = []
            if int(time.time() - t0) // 30 >= n:
                n += 1
                if os.path.exists(os.path.join(a.work, "noshots")):
                    continue
                dosvm.shot_once(a.port + 1, os.path.join(a.work, "shots", "s%05d.png" % (time.time() - t0)))
                # by age, not by name: after --resume the new names restart at s00000
                # and would sort before the old ones and be the ones deleted
                for o in sorted(glob.glob(os.path.join(a.work, "shots", "*.png")),
                                key=os.path.getmtime)[:-6]:
                    os.remove(o)
    finally:
        q.close()
        log.write("end after %d s, %d restarts, QEMU %s\n" % (
            time.time() - t0, resets, "running" if p.poll() is None else "stopped"))
        log.close()


if __name__ == "__main__":
    main()
