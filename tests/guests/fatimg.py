"""FAT disk images for the guests: the test sticks, and files put into and read
back from a guest's disk while QEMU is not running.

  fatimg.py stick FILE MB 16|32 LABEL NAME [NAME ...]
        a stick image: an MBR with one partition at sector 63, formatted
        FAT16 or FAT32, holding the known files NAME.TXT and NAME.BIN
        (known_files below)
  fatimg.py put IMAGE GUESTPATH HOSTFILE    copies a file in (dirs made)
  fatimg.py get IMAGE GUESTPATH HOSTFILE    copies a file out
  fatimg.py ls IMAGE [GUESTDIR]             lists a directory

IMAGE is a whole disk (the first partition of its MBR is used) or a
partitionless FAT image. Uses pyfatfs (pip install pyfatfs).
"""
import hashlib
import os
import random
import struct
import sys
import tempfile
import warnings
import zlib

warnings.filterwarnings("ignore")
from pyfatfs.PyFat import PyFat  # noqa: E402
from pyfatfs.PyFatFS import PyFatFS  # noqa: E402

START = 63  # first sector of the partition, as DOS FDISK places it


def known_files(name):
    """The known content of NAME.TXT and NAME.BIN: a line of text, and
    300 KiB of bytes from a generator seeded with the name."""
    txt = ("KNOWN FILE %s - RDC USB DOS BASELINE\r\n" % name).encode("ascii") * 20
    r = random.Random(name)
    binb = bytes(r.getrandbits(8) for _ in range(300 * 1024))
    return {name + ".TXT": txt, name + ".BIN": binb}


def part_offset(img):
    with open(img, "rb") as f:
        b = f.read(512)
    if b[510:512] == b"\x55\xaa" and b[0x36:0x3B] != b"FAT12" and b[0x36:0x3B] != b"FAT16" \
            and b[0x52:0x57] != b"FAT32":
        for i in range(4):
            e = b[446 + 16 * i:462 + 16 * i]
            if e[4] in (0x01, 0x04, 0x06, 0x0B, 0x0C, 0x0E):
                return struct.unpack("<I", e[8:12])[0] * 512
    return 0


def open_fs(img, read_only=False):
    return PyFatFS(img, offset=part_offset(img), read_only=read_only)


def chs(lba, heads=16, spt=63):
    """The CHS bytes of an MBR entry, in the geometry SeaBIOS gave these
    sticks (16 heads, 63 sectors, as FreeDOS's kernel reported it), with the
    cylinder held at 1023 beyond its reach."""
    c, r = divmod(lba, heads * spt)
    h, s = divmod(r, spt)
    if c > 1023:
        c, h, s = 1023, heads - 1, spt - 1
    return bytes([h, ((c >> 2) & 0xC0) | (s + 1), c & 0xFF])


def mkstick(path, mb, fat, label, names, extra=None):
    total = mb * 2048
    psize = total - START
    fd, tmp = tempfile.mkstemp(suffix=".img")
    os.close(fd)
    try:
        with open(tmp, "wb") as f:
            f.truncate(psize * 512)
        pf = PyFat()
        ft = PyFat.FAT_TYPE_FAT32 if fat == 32 else PyFat.FAT_TYPE_FAT16
        pf.mkfs(tmp, ft, size=psize * 512, label=label)
        pf.close()
        with open(tmp, "r+b") as f:
            f.seek(0x1C)
            f.write(struct.pack("<I", START))  # hidden sectors
        fs = PyFatFS(tmp)
        for n in names:
            for fn, data in known_files(n).items():
                fs.writebytes("/" + fn, data)
        for fn, data in (extra or {}).items():
            fs.writebytes("/" + fn, data)
        fs.close()
        ptype = 0x0C if fat == 32 else (0x06 if total >= 65536 else 0x04)
        mbr = bytearray(512)
        e = bytes([0x00]) + chs(START) + bytes([ptype]) + chs(total - 1) + struct.pack("<II", START, psize)
        mbr[446:462] = e
        mbr[440:444] = struct.pack("<I", zlib.crc32(label.encode()))  # disk signature, one per stick
        mbr[510:512] = b"\x55\xaa"
        with open(path, "wb") as out, open(tmp, "rb") as src:
            out.write(mbr)
            out.write(b"\0" * (START - 1) * 512)
            while True:
                chunk = src.read(1 << 20)
                if not chunk:
                    break
                out.write(chunk)
    finally:
        os.remove(tmp)


def put(img, guestpath, data):
    fs = open_fs(img)
    d = os.path.dirname(guestpath.replace("\\", "/"))
    if d and d != "/":
        fs.makedirs(d, recreate=True)
    fs.writebytes(guestpath.replace("\\", "/"), data)
    fs.close()


def get(img, guestpath):
    fs = open_fs(img, read_only=True)
    try:
        return fs.readbytes(guestpath.replace("\\", "/"))
    finally:
        fs.close()


def ls(img, d="/"):
    fs = open_fs(img, read_only=True)
    try:
        return sorted(fs.listdir(d.replace("\\", "/")))
    finally:
        fs.close()


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    a = sys.argv[1:]
    if a and a[0] == "stick":
        mkstick(a[1], int(a[2]), int(a[3]), a[4], a[5:])
    elif a and a[0] == "put":
        put(a[1], a[2], open(a[3], "rb").read())
    elif a and a[0] == "get":
        open(a[3], "wb").write(get(a[1], a[2]))
    elif a and a[0] == "ls":
        print("\n".join(ls(a[1], a[2] if len(a) > 2 else "/")))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
