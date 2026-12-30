"""ldrtest.py - the host test of the loader RDCUBOOT.BIN as record 0017's steps 2 to 5 build it
(src/boot/rdcuboot.asm; design record 0017, sections 10.2 to 10.5).

Written new in rdc-usb-dos; test code, not a driver of this project. Each case runs the loader
on rm386.py's interpreter with the vector table in use (rm386's ivt): at 0800:0000 with the
boot disk's BPB at 0:7C0Bh, or (the chain cases) from src/boot/rdcubs.asm at 0:7C00h over a
1.44 MB floppy made by boottest.py's FS. The fake BIOS behind the vectors answers INT 10h's
teletype, INT 13h over the floppy (drive 00h) and a hard disk (80h), INT 15h from the case's
memory map (E820h, E801h, 88h, each present or not), INT 15h 87h over an extended memory of
its own (the image moved into the block), INT 1Ah B101h (a PCI BIOS, or none), INT 16h and
INT 18h; INT 08h's vector points at the fake BIOS and is never called; 40:13h and 40:75h are
set by the case.

Step 3 (section 10.3): the loader's callcore, found by the map NASM writes, is run by a model of
the image in place of the switch to protected mode, which the interpreter does not run. The
model checks nothing itself: at the init entry it keeps the parameters, the INT 08h vector and
the loader's variables of the call as they are then; the timer entry with RDCU_TA_BOOT answers
"ran" twice and then "booted", having written its lines and drive 80h of the INT 13h map as the
image's mode 2 does (rdcustor.c, rdcubm.c), or as the case asks (no disk, USB not started, the
boot wait never ending); RDCU_TA_STOP answers "stopped" at its second call, or never. Each call
moves the BIOS tick on by one, set back to 0 at midnight (1800B0h) as the BIOS does; two cases
start just before it. The checks after the run hold all of that to record 0017, section 10.3:
the parameters of mode 2, the image in the block with its BSS zeroed and its page tables, the
entries and the stack taken from its header, INT 08h hooked for the IRQ0s on a processor with no
counter and given back, the calls made in order, the lines shown.

Section 10.4.1 (the take-out of section 6): the fake BIOS has up to nine hard disks from 80h,
each with its geometry (08h), the extensions (41h) and INT 13h 48h, which answers 26 bytes, or
30 and 66 with an EDD 3.0 device path (USB or ATA, its host bus PCI with a location or ISA), or
refuses 66; the model of the image answers RDCU_TA_BIOS, keeping what the loader handed it (the
drive, the sector, the bytes read, the count, the geometry's product, the path) and naming
sector 63 after sector 0, and at its boot wait's end writes the outcome the case gives for each
disk into the hand-over's block. The checks hold the reads to the BIOS's disks and the
numbers the loader then gives (81h on through its table, "not ready", no disk, unchanged) to
that outcome.

Section 7 (task 15.6): the switch in real mode is cc_raw, which the model answers as above; in a
V86 case (v86), once the loader has started, rm386's SMSW answers PE set, as in V86 mode under a
memory manager, and a fake VCPI server answers INT 67h: DE00h, DE01h (its page table 0, the
first megabyte as it is but upper memory blocks, the EMS page frame, which a case maps afresh,
the HMA wrapped to 0, and the page given to it, all elsewhere), DE06h, and DE0Ch, at which it
checks the switch's structure, the GDT, the IDT, the page directory's first entry, page table 0
and the TSS not marked busy, as the processor and the server would take them, marks the TSS
busy, lets the image answer as at cc_raw and synthesizes the return to the loader's vcpi_ret as the
frame pm32 builds would give it (pm32's 32-bit code, its frame's building included, is not run). INT 15h 87h in V86 mode is answered as the
BIOS's, the memory manager standing for it. Every INT 13h check then runs in V86 mode; the
checks hold the server asked once and its table taken again at each transfer, the page
directory written once, every call of the image made through the server, the page frame mapped
afresh seen at the next transfer, real mode again with the table of real mode put back before
the raw switch, and V86 mode after it asking afresh; and, with the server absent or refusing at the first call, drive 80h "not ready",
nothing kept, and the next call asking again.

A case that starts ends at 0:7C00h with DL 80h and the hard disk's sector 0 there; then
40:13h, the INT 15h vector and the resident part are checked, and INT 15h is called through
the vector the loader set, from a stub at 0:0500h: E820h walked to its end, E801h, 88h,
E881h, DA88h, 8Ah and C0h. Its answers must be those of a model written here from record
0017, section 10.2 (the entry at 1 MB, joined parts, the top below 4 GB, the block 64 KB
aligned at 2 MB or above for the image, the 3,840 KB pool and the core window's second page
table after it (design record 0042, section 3.3), each usable entry the hidden
ranges overlap split in its place), and must show no byte of the block or the resident part
as free. A case that must fail before the image runs ends with its line, a key and INT 18h,
the vectors and 40:13h as they were; one that fails after the image has run ends the same
way with the memory hidden (question 752).

Usage (python 3, standard library only):
    python ldrtest.py run BS.BIN RDCUBOOT.BIN --map RDCUBOOT.MAP --contract N
        every case; the map is NASM's ([map symbols], given by --before), N the core
        contract's version the loader was built with (RDCU_CONTRACT)
    python ldrtest.py alter --nasm NASM --repo ROOT --work DIR --contract N [--jobs N | --serial]
        each altered copy of rdcuboot.asm below assembled, given its CRC-32 and run until its
        first failing case: each must fail at least one check, and the file as it is must pass all;
        the copies run over N worker processes (DOSJ takes precedence, default 4; --serial or --jobs 1 one by
        one), their output in the copies' order, the same output and exit code either way
The exit code is 0 when every check passes.
"""

import argparse
import contextlib
import io
import os
import tempfile
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "scripts")))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..")))
import rm386  # noqa: E402
import boottest  # noqa: E402
import bootcrc  # noqa: E402
import altpar  # noqa: E402

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
CS, DS = rm386.CS, rm386.DS
SMAP = 0x534D4150
MB = 0x100000
KB = 1024
TOP = 0xFFFFF000
LINK = 0x80004000
POOL = 3840 * KB
WINDOW = 8 * MB                 # the core window, two page tables (design record 0042, section 3.3)
MAXBIOS = 60                    # the table's 64 entries less four for the splits
CORE_CONTRACT = 0x00000028       # the current DOS core pin's contract, for the stand-in
CORE_FILE = 233264              # RDCUCORE.BIN's size and its size with BSS and stack, as the
CORE_TOTAL = 327472             # record 0017 and build figures give them
STUB = 0x0500
BUF = 0x0600
PARAMS_MAGIC = 0x32504452        # the header's +52: 'RDP2' (rdcutest.h)
MODES = 0x4D440006              # the header's +48: 'MD', modes 1 and 2 (rdcutest.h)
SUMLIN = 0x23000                # the image's lines (rdcuboot.asm, SUMSEG)
CFG = b"RDCUBOOTCFG"
# OPT_ bits (rdcutest.h, WINUSB's)
OPT_DEBUG, OPT_NOHID, OPT_COM1, OPT_NOKBC = 0x20, 0x80, 0x200, 0x400
OPT_SCREEN, OPT_NOXHCI, OPT_NOEHCI, OPT_NOOHCI, OPT_NOUHCI = 0x10000, 0x40000, 0x80000, 0x100000, 0x200000
OPT_NOROUTE = 0x400000
VEC08 = (0xF000, 0x0020)        # the fake BIOS's INT 08h
PCI_LAST = 3
DISK_LINE = "RDCUBOOT: the USB disk FAKE STICK, 64 MB, is drive 80h"
MIDNIGHT = 0x1800B0             # the BIOS's ticks in a day, 40:6Ch set back to 0 there


class Ctx:
    """the build under test: its symbols (NASM's map) and the contract it was built with"""
    syms = {}
    contract = CORE_CONTRACT


# ---------------------------------------------------------------- the image's header
def core_image(size=CORE_FILE, total=CORE_TOTAL, magic=b"RDCI", nent=4, stack=None,
               contract=None, modes=MODES, extra=0, params_magic=PARAMS_MAGIC):
    h = bytearray(64)
    h[0:4] = magic
    struct.pack_into("<13I", h, 4, LINK, LINK + size, LINK + total,
                     LINK + 64, LINK + 80, LINK + 96, LINK + 112,
                     LINK + total - 16 if stack is None else stack, nent, LINK + size + 16,
                     Ctx.contract if contract is None else contract, modes, params_magic)
    return bytes(h) + boottest.blob(size - 64 + extra, 7)


def res_kb():
    return (Ctx.syms["res_end"] - Ctx.syms["res_start"] + KB - 1) // KB


def vpt_kb(conv):
    """the page for a VCPI server's page table 0 (record 0017, section 7): 4 KB aligned, its end
    at or below the old 40:13h"""
    return (conv - 4) & ~3


def res_low(conv):
    """the lowered 40:13h: the resident part just below the page"""
    return vpt_kb(conv) - res_kb()


# ---------------------------------------------------------------- the machine
class Map:
    """The BIOS's memory answers of a case: e820 a list of (base, length, type) or None,
    e801 (AX, BX, CX, DX) or None, e88 AX or None; cf_end: E820h's last entry answered with
    EBX not 0 and the call after it with CF set, as some BIOSes end it."""

    def __init__(self, e820=None, e801=None, e88=None, cf_end=False):
        self.e820, self.e801, self.e88, self.cf_end = e820, e801, e88, cf_end


class Core:
    """the image's answers (step 3): boot "disk", "nodisk", "nousb" or "never"; stop "ok" or
    "never"; init "ok" or "fail" (callcore's -1); tick0, the BIOS tick at the start.
    Steps 4 and 5: sec0 the USB disk's sector 0 "mbr" (a partition table and the boot
    signature), "nosig" or "unread" (its read answered 04h); out, the controllers its stop
    lists as left off (struct rdcu_hand's out); back, the calls of the timer entry after
    RDCU_TA_START until the disk is served again (None: never). Section 10.4.1: to, the
    outcome it gives each hard disk of the BIOS (struct rdcu_hand's bios), "k" kept, "o" taken
    out, "n" kept and answered "not ready"; every disk past the string kept"""

    def __init__(self, boot="disk", stop="ok", init="ok", tick0=0, sec0="mbr", out=(), back=3, to=""):
        self.boot, self.stop, self.init, self.tick0 = boot, stop, init, tick0
        self.sec0, self.out, self.back = sec0, list(out), back
        self.to = to            # section 10.4.1: each BIOS disk's outcome, k kept, o out, n "not ready"


USB_SECS = 131072               # the USB disk of the model: 64 MB
# the sectors 0 a disk is served with, and the heads and sectors per track they give: one
# partition that ends at head 15, sector 63; one that ends at head 7, sector 17; one that ends
# at head 255, and no table and a BPB of 256 heads, both passed over, since MS-DOS does not
# start with 256 heads
SERVED = {"mbr": (16, 63), "end8": (8, 17), "end256": (16, 63), "bpb256": (16, 63)}
USB_KEY = 0x5157A11D            # its identity, as the storage core gives one
I13_GONE = 0x80                 # rdcurw.c: the status of a BIOS disk that is not there
HAND_AH, HAND_SIG, HAND_ANS, HAND_MAGIC = 0xF7, 0x55434452, 0x544F4F42, 0x444E4852
# record 0017, section 7 (task 15.6): the fake VCPI server
VPT_PHYS = 0x777000             # where its page table maps the page the loader gives DE01h
VCPI_DESC = b"VCPI-CS0VCPI-DS1VCPI-DS2"     # the three descriptors DE01h writes
VCPI_ENTRY = 0x1234             # its entry's offset (DE01h's EBX)
FLAT_CODE = b"\xff\xff\x00\x00\x00\x9a\xcf\x00"
FLAT_DATA = b"\xff\xff\x00\x00\x00\x92\xcf\x00"


def usb_disk(kind="mbr"):
    """the USB disk the image serves: sector 0 with one partition from 63 ending at head 15,
    sector 63 (so 16 heads and 63 sectors, WINUSB's disk_geom), every other sector patterned"""
    d = boottest.Disk(USB_SECS, 63, 16, 0x80, True)
    s = bytearray(boottest.blob(512, 23))
    s[446:510] = bytes(64)
    # status, start CHS (head 1, sector 1, cylinder 0), type, end CHS (head 15, sector 63,
    # cylinder 3FFh), the first sector and the count
    s[446:462] = bytes([0x80, 1, 1, 0, 0x06, 15, 0xFF, 0xFF]) + struct.pack("<II", 63, USB_SECS - 63)
    if kind == "end8":
        s[451:454] = bytes([7, 17 | 0xC0, 0xFF])
    elif kind == "end256":      # cylinder 29, head 255, sector 17: 30 cylinders of 4,352 sectors
        s[451:462] = bytes([255, 17, 29]) + struct.pack("<II", 63, 30 * 4352 - 63)
    elif kind == "bpb256":
        s[446:462] = bytes(16)
        struct.pack_into("<H", s, 11, 512)
        struct.pack_into("<HH", s, 24, 17, 256)
    s[510:512] = b"\x00\x00" if kind == "nosig" else b"\x55\xaa"
    d.put(0, bytes(s))
    for i in range(1, 400):
        d.put(i, boottest.blob(512, 1000 + i))
    return d


class Machine:
    def __init__(self, image, disk, hd, mp, conv=639, nhd=1, bpb_sector=None, start="direct",
                 pre=None, cpu=None, pci=True, core=None, move_fail=False, hds=None):
        c = self.c = rm386.CPU()
        c.ivt = True
        c.limit = 4000000           # ten times the most a case takes (the run prints it)
        c.mem[0x8000:0xA0000] = b"\xde\xad\xbe\xef" * ((0xA0000 - 0x8000) // 4)
        self.hds = hds if hds is not None else [hd]
        self.disk, self.hd, self.map = disk, self.hds[0], mp
        self.bios = {d.drive: boottest.Bios(c, d) for d in [disk] + self.hds if d is not None}
        self.fail0 = {d.drive: dict(d.fail) for d in self.hds}
        self.biosin = []            # RDCU_TA_BIOS: what the loader handed the image, in order
        self.text = ""
        self.events = []
        self.calls15 = []
        self.ext = {}               # the memory from 1 MB: 64 KB pages, made filled with A5h
        self.moves = 0
        self.move_fail = move_fail
        self.pci = pci
        self.core = core or Core()
        self.usb = usb_disk(self.core.sec0)
        self.served = False         # the image serves the USB disk as its BIOS disk 0
        self.wait = None            # after RDCU_TA_START: calls until the disk is served again
        self.got_in = None          # struct rdcu_hand's in list as the image read it at its start
        self.reqs = []              # each INT 13h request's (sectors, write)
        self.nested = None          # a call of INT 13h made from inside a request (the B2 case)
        self.vcpi = None            # record 0017, section 7: the fake VCPI server's kind, once there
        self.vlog = []              # its calls: "DE00h", "DE01h", "DE06h", "DE0Ch"
        self.raws = 0               # the raw switches (cc_raw) made
        self.v86moves = []          # INT 15h 87h in V86 mode: (destination, bytes)
        self.vgen = 0               # the EMS page frame's mapping, changed by a case
        self.rmoves = []            # INT 15h 87h in real mode, from the case's V86 part on
        struct.pack_into("<I", c.mem, 0x46C, self.core.tick0)
        self.calls = []             # the image's calls: ("init"), ("boot"), ("stop")
        self.at_init = None
        for n, h in ((0x10, self.int10), (0x13, self.int13), (0x15, self.int15),
                     (0x16, self.int16), (0x18, self.int18), (0x19, self.int19),
                     (0x1A, self.int1a)):
            struct.pack_into("<HH", c.mem, n * 4, n * 4, 0xF000)
            c.traps[(0xF000, n * 4)] = h
        struct.pack_into("<HH", c.mem, 8 * 4, VEC08[1], VEC08[0])
        self.ivt0 = bytes(c.mem[0:0x400])
        struct.pack_into("<H", c.mem, 0x413, conv)
        c.mem[0x475] = nhd
        self.nhd = nhd
        self.bda08 = False          # the fake BIOS's 08h counts its hard disks from 40:75h
        self.events13 = []          # each call of the fake BIOS's INT 13h: (AH, DL)
        self.conv = conv
        if cpu == "tsc":
            c.cpuid = {0: (1, 0, 0, 0), 1: (0x543, 0, 0, 0x10)}
        elif cpu == "cpuid":
            c.cpuid = {0: (1, 0, 0, 0), 1: (0x433, 0, 0, 0)}
        # the copy of the loader: its resident part at the lowered 40:13h (rdcuboot.asm, .fresh)
        self.seg = (res_low(conv) << 6) - (Ctx.syms["res_start"] >> 4)
        self.lin = self.seg << 4
        c.calls[(self.seg, Ctx.syms["cc_raw"])] = self.raw
        if start == "direct":
            c.mem[0x7C00:0x7E00] = bpb_sector if bpb_sector is not None else disk.get(disk.boot_lba)
            c.mem[0x8000:0x8000 + len(image)] = image
            c.s = [0, 0x0800, 0, 0, 0, 0]
            c.ip = 0
            c.stops = {(0, 0x7C00): "started"}
        else:
            c.mem[0x7C00:0x7E00] = disk.get(disk.boot_lba)
            c.s = [0] * 6
            c.ip = 0x7C00
            c.stops = {(0x0800, 0): "loaded"}
        if pre:
            pre(c)
        c.put(DX, 8, disk.drive)
        c.put(SP, 16, 0x7C00)

    # the memory above 1 MB
    def page(self, a):
        p = self.ext.get(a >> 16)
        if p is None:
            p = self.ext[a >> 16] = bytearray(b"\xa5" * 0x10000)
        return p

    def rd(self, a, n):
        if a < MB:
            return bytes(self.c.mem[a:a + n])
        out = bytearray()
        while n:
            p = self.page(a)
            k = min(n, 0x10000 - (a & 0xFFFF))
            out += p[a & 0xFFFF:(a & 0xFFFF) + k]
            a += k
            n -= k
        return bytes(out)

    def wr(self, a, data):
        if a < MB:
            self.c.mem[a:a + len(data)] = data
            return
        i = 0
        while i < len(data):
            p = self.page(a)
            k = min(len(data) - i, 0x10000 - (a & 0xFFFF))
            p[a & 0xFFFF:(a & 0xFFFF) + k] = data[i:i + k]
            a += k
            i += k

    def dw(self, a):
        return struct.unpack("<I", self.rd(a, 4))[0]

    # the fake BIOS
    def int10(self, c):
        if c.get(4, 8) != 0x0E:
            raise rm386.Unsupported("INT 10h function %02Xh" % c.get(4, 8))
        self.text += chr(c.get(0, 8))

    def int13(self, c):
        ah, dl = c.get(4, 8), c.get(DX, 8)
        self.events13.append((ah, dl))
        if dl in self.bios and dl >= 0x80 and ah in (0x08, 0x15):
            d = self.bios[dl].d
            if ah == 0x08:              # the BIOS's geometry: DL its count of hard disks, kept
                cyl = d.total // (d.heads * d.spt) - 1     # or, as SeaBIOS's, from 40:75h
                c.put(CX, 16, ((cyl & 0xFF) << 8) | ((cyl >> 2) & 0xC0) | d.spt)
                c.put(DX, 16, ((d.heads - 1) << 8) | (c.mem[0x475] if self.bda08 else self.nhd))
                c.put(4, 8, 0)
            else:                       # 15h: a fixed disk, CX:DX its sectors
                c.put(CX, 16, d.total >> 16)
                c.put(DX, 16, d.total & 0xFFFF)
                c.put(4, 8, 3)
            c.cf = 0
            return
        if dl in self.bios and dl >= 0x80 and ah == 0x48:
            a = c.lin(rm386.DS, c.get(SI, 16))
            out = edd48(self.bios[dl].d, struct.unpack_from("<H", c.mem, a)[0])
            if out is None:
                c.put(4, 8, 0x01)
                c.cf = 1
            else:
                c.mem[a:a + len(out)] = out
                c.put(4, 8, 0)
                c.cf = 0
            return
        b = self.bios.get(dl)
        if b is None:
            c.put(4, 8, 0x01)
            c.cf = 1
            return
        b.int13(c)
        self.events.extend(b.events)
        b.events = []

    def int16(self, c):
        self.events.append("key")
        c.put(AX, 16, 0x1C0D)

    def int18(self, c):
        self.events.append("int18")
        raise rm386.Stop("int18")

    def int19(self, c):
        self.events.append("int19")
        raise rm386.Stop("int19")

    def int1a(self, c):
        if c.get(AX, 16) != 0xB101 or not self.pci:
            c.put(4, 8, 0x81)
            c.cf = 1
            return
        c.put(AX, 16, 0x0001)
        c.put(BX, 16, 0x0210)
        c.put(CX, 8, PCI_LAST)
        c.put(DX, 32, 0x20494350)
        c.cf = 0

    def move(self, c):
        """INT 15h 87h: ES:SI the GDT, CX the words"""
        g = c.lin(rm386.ES, c.get(SI, 16))

        def base(d):
            b = bytes(c.mem[g + d:g + d + 8])
            return b[2] | (b[3] << 8) | (b[4] << 16) | (b[7] << 24)
        n = c.get(CX, 16) * 2
        if c.msw & 1:
            # in V86 mode the memory manager answers it (record 0017, section 7)
            self.v86moves.append((base(0x18), n))
            if self.vcpi == "move":
                c.put(4, 8, 0x03)
                c.cf = 1
                return
        else:
            self.rmoves.append((base(0x18), n))
        mf = self.move_fail         # True: every move fails; ("pt", off): the page table's to the block's off
        if mf is True or (isinstance(mf, tuple) and n == 4096 and base(0x18) == struct.unpack_from(
                "<I", c.mem, self.lin + Ctx.syms["cbase"])[0] + mf[1]):
            c.put(4, 8, 0x03)
            c.cf = 1
            return
        self.wr(base(0x18), self.rd(base(0x10), n))
        self.moves += 1
        c.put(4, 8, 0)
        c.cf = 0

    def int15(self, c):
        m = self.map
        eax = c.get(AX, 32)
        ax, ah = eax & 0xFFFF, (eax >> 8) & 0xFF
        if ah == 0x87:
            return self.move(c)
        self.calls15.append(ax)
        c.cf = 1
        if eax == 0xE820 and m.e820 is not None and c.get(DX, 32) == SMAP:
            i = c.get(BX, 32)
            if i >= len(m.e820) or c.get(CX, 32) < 20:
                c.put(4, 8, 0x86)
                return
            base, ln, ty = m.e820[i]
            struct.pack_into("<QQI", c.mem, c.lin(rm386.ES, c.get(DI, 16)), base, ln, ty)
            nxt = i + 1
            c.put(BX, 32, 0 if nxt == len(m.e820) and not m.cf_end else nxt)
            c.put(AX, 32, SMAP)
            c.put(CX, 32, 20)
            c.cf = 0
        elif ax == 0xE801 and m.e801 is not None:
            for r, v in zip((AX, BX, CX, DX), m.e801):
                c.put(r, 16, v)
            c.cf = 0
        elif ah == 0x88 and m.e88 is not None:
            c.put(AX, 16, m.e88)
            c.cf = 0
        else:
            c.put(4, 8, 0x86)

    # the image (step 3): its answers through callcore
    def tick(self, c):
        # set back to 0 at midnight, 1800B0h ticks, with 40:70h set, as the BIOS does
        t = struct.unpack_from("<I", c.mem, 0x46C)[0] + 1
        if t >= MIDNIGHT:
            t = 0
            c.mem[0x470] = 1
        struct.pack_into("<I", c.mem, 0x46C, t)

    def callcore(self, c):
        fn, arg = c.get(AX, 32), c.get(BX, 32)
        k = self.core
        ret = 0
        if fn == 0:
            self.calls.append("init")
            s = Ctx.syms
            r = self.lin
            self.at_init = {
                "params": struct.unpack_from("<34I", c.mem, arg),
                "plin": arg,
                "vec08": struct.unpack_from("<HH", c.mem, 0x20),
                "entries": struct.unpack_from("<4I", c.mem, r + s["img_entry"]),
                "stack": struct.unpack_from("<I", c.mem, r + s["img_stack"])[0],
                "pd": struct.unpack_from("<I", c.mem, r + s["pd_phys"])[0],
                "drv": struct.unpack_from("<I", c.mem, r + s["drv_lin"])[0],
                "patch": struct.unpack_from("<I", c.mem, r + s["pm32_base"] + 1)[0],
                "core_ok": c.mem[r + s["core_ok"]],
            }
            ret = 0xFFFFFFFF if k.init == "fail" else 0
        elif fn == 2 and arg == 1:
            self.calls.append("boot")
            self.tick(c)
            nb = self.calls.count("boot")
            p = self.at_init["params"]
            if k.boot == "nousb":
                line = b"RDCUDOS: USB not started: no PCI BIOS reporting configuration mechanism #1;\n"
                self.wr(p[6], line + b"\0")
                ret = 8
            elif k.boot == "never" or nb < 3:
                ret = 1
            else:
                if k.boot == "disk":
                    line = (DISK_LINE + "\n").encode("ascii")
                    self.wr(p[13], b"\x01")
                    self.served = True
                    # its size and identity in the hand-over's block (rdcustor.c, mode 2), and
                    # each BIOS disk's outcome (rdcubm.c, boot_takeout)
                    self.wr(p[25] + 76, struct.pack("<III", USB_SECS, 0, USB_KEY))
                    nb = len(set(b[0] for b in self.biosin))
                    to = [{"k": 0, "o": 1, "n": 2}[x] for x in k.to[:nb]]
                    self.wr(p[25] + 88, struct.pack("<I8B", nb, *(to + [0] * (8 - len(to)))))
                else:
                    line = b"RDCUBOOT: no USB disk of 512-byte sectors with a start sector within 15 s\n"
                self.wr(p[6], line + b"\0")
                ret = 4 | 1
        elif fn == 2 and arg == 5:
            self.calls.append("stop")
            self.tick(c)
            if k.boot == "nousb":
                ret = 8
            elif k.stop == "ok" and self.calls.count("stop") % 2 == 0:
                ret = 16
                # its list of the controllers left off (rdcuusb.c, hand_write): the in list
                # as given, then its own
                p = self.at_init["params"]
                n_in = self.dw(p[25] + 4)
                lst = list(struct.unpack("<16H", self.rd(p[25] + 8, 32)))[:min(n_in, 16)]
                for b in k.out:
                    if b not in lst and len(lst) < 16:
                        lst.append(b)
                self.wr(p[25] + 40, struct.pack("<I16H", len(lst), *(lst + [0] * (16 - len(lst)))))
                self.served = False
        elif fn == 2 and arg == 4:
            # RDCU_TA_BIOS (section 10.4.1): what the loader handed over, kept; sector 63 named
            # after a sector 0 read, then none (rdcubm.c names its sectors so, one after another)
            self.calls.append("bios")
            b = self.at_init["params"][14]
            if b == 0:
                self.events.append("RDCU_TA_BIOS with no bios_in")
            else:
                drive, lba, buf, ok = struct.unpack("<IIII", self.rd(b, 16))
                secs, chs = struct.unpack("<QI", self.rd(b + 20, 12))
                self.biosin.append((drive, lba, ok, self.rd(buf, 512) if ok else None, secs, chs,
                                    self.rd(b + 32, 68)))
                self.wr(b + 16, struct.pack("<I", 63 if lba == 0 and ok else 0xFFFFFFFF))
        elif fn == 2 and arg == 3:
            self.calls.append("i13")
            ret = self.i13(c)
        elif fn == 2 and arg == 6:
            self.calls.append("start")
            p = self.at_init["params"]
            n_in = self.dw(p[25] + 4)
            self.got_in = list(struct.unpack("<16H", self.rd(p[25] + 8, 32)))[:min(n_in, 16)]
            self.wait = k.back
        elif fn == 2 and arg == 0:
            self.calls.append("hook")
            self.tick(c)
            if self.wait is not None:
                self.wait -= 1
                if self.wait <= 0:
                    self.served = True
                    self.wait = None
        else:
            self.calls.append("call %d %d" % (fn, arg))
            ret = 0xFFFFFFFF
        c.put(AX, 32, ret)

    def raw(self, c):
        """cc_raw, the switch in real mode, which the interpreter does not run: the image answers"""
        self.raws += 1
        if c.msw & 1:
            self.event("the raw switch made in V86 mode")
        self.callcore(c)

    def event(self, e):
        if e not in self.events:
            self.events.append(e)

    # record 0017, section 7 (task 15.6): V86 mode under a VCPI server
    def vphys(self, p):
        """the fake server's page p: the first megabyte as it is, but its upper memory blocks
        (C8000h to CFFFFh, at 4 MB) and the page the loader gives DE01h (elsewhere, so that
        DE06h's answer and not the page's linear address must be used), the HMA wrapped to 0
        as with A20 off"""
        if p == vpt_kb(self.conv) >> 2:
            return VPT_PHYS
        if 0xC8 <= p <= 0xCF:
            return 0x400000 + ((p - 0xC8) << 12)
        if 256 <= p < 272:
            return (p - 256) << 12
        if 0xE0 <= p <= 0xEF:
            # the EMS page frame, its pages mapped afresh at each vgen (question 935)
            return 0x500000 + ((p - 0xE0) << 12) + (self.vgen << 16)
        return p << 12

    def vfill(self):
        return 256 if self.vcpi == "n256" else 272

    def int67(self, c):
        """the fake VCPI server: DE00h, DE01h, DE06h and DE0Ch; vcpi "novcpi" refuses each
        (an EMS driver with no VCPI), "de01", "de06" and "de0c" refuse that one"""
        ax = c.get(AX, 16)
        self.vlog.append("%04Xh" % ax)
        k = self.vcpi
        if k == "novcpi" or (k, ax) in (("de01", 0xDE01), ("de06", 0xDE06), ("de0c", 0xDE0C)) or \
                (k == "fresh01" and ax == 0xDE01 and self.vlog.count("DE01h") == 2) or \
                (k == "freshdead" and ax == 0xDE01 and self.vlog.count("DE01h") >= 2):
            if k == "novcpi" and ax != 0xDE00:
                self.event("%04Xh asked of a server that refused DE00h" % ax)
            c.put(4, 8, 0x84)
            return
        if not c.msw & 1:
            self.event("INT 67h %04Xh in real mode" % ax)
        r, s = self.lin, Ctx.syms
        if ax == 0xDE00:
            c.put(BX, 16, 0x0100)
            c.put(4, 8, 0)
        elif ax == 0xDE01:
            a = c.lin(rm386.ES, c.get(DI, 16))
            if a != vpt_kb(self.conv) * KB or c.get(DI, 16):
                self.event("DE01h's page table at %05X, not the page at %d KB" % (a, vpt_kb(self.conv)))
            for p in range(self.vfill()):
                struct.pack_into("<I", c.mem, a + 4 * p, self.vphys(p) | 0x67)
            c.put(DI, 16, c.get(DI, 16) + 4 * self.vfill())
            d = c.lin(rm386.DS, c.get(SI, 16))
            if d != r + s["gdt"] + 0x30:
                self.event("DE01h's descriptors at %05X, not the GDT's 30h" % d)
            c.mem[d:d + 24] = VCPI_DESC
            c.put(BX, 32, VCPI_ENTRY)
            c.put(4, 8, 0)
        elif ax == 0xDE06:
            c.put(DX, 32, self.vphys(c.get(CX, 16)))
            c.put(4, 8, 0)
        elif ax == 0xDE0C:
            self.de0c(c)
        else:
            self.event("INT 67h %04Xh" % ax)
            c.put(4, 8, 0x8F)

    def de0c(self, c):
        """DE0Ch from V86 mode: the switch's structure, the GDT, the IDT, the page directory and
        page table 0 checked as the processor and the server would take them; the image answers
        as at cc_raw; then back in V86 mode at vcpi_ret from the frame pm32 builds (its 32-bit
        code is not run here)"""
        r, s = self.lin, Ctx.syms
        bad = []
        esi = c.get(SI, 32)
        if esi != r + s["vcpi_sw"]:
            bad.append("ESI %08X, not the switch's structure" % esi)
        cr3, gd, idt, ldt, tr, eip, cs = struct.unpack("<IIIHHIH", self.rd(esi, 22))
        cbase = self.dw(r + s["pd_phys"])
        if cr3 != cbase:
            bad.append("CR3 %08X, not the page directory %08X" % (cr3, cbase))
        if self.dw(cbase) != VPT_PHYS | 7:
            bad.append("the page directory's first entry %08X, not %08X" % (self.dw(cbase), VPT_PHYS | 7))
        lim, base = struct.unpack("<HI", self.rd(gd, 6))
        if gd != r + s["gdtr"] or lim != 9 * 8 - 1 or base != r + s["gdt"]:
            bad.append("GDTR at %08X: limit %X base %08X" % (gd, lim, base))
        if self.rd(base + 0x30, 24) != VCPI_DESC:
            bad.append("the server's descriptors not at 30h")
        if self.rd(base + 8, 8) != FLAT_CODE:
            bad.append("08h not the flat code segment")
        if self.rd(base + 0x10, 8) != FLAT_DATA:
            bad.append("10h not the flat data segment")
        t = self.rd(base + 0x28, 8)
        tb = r + s["tss"]
        if t[5] & 2:
            bad.append("the TSS marked busy at the switch")
        if t[0:2] != b"\x67\x00" or t[5] & 0xFD != 0x89 or t[6] != 0 or \
                (t[2] | (t[3] << 8) | (t[4] << 16) | (t[7] << 24)) != tb:
            bad.append("28h not the TSS (%s)" % t.hex())
        lim, ibase = struct.unpack("<HI", self.rd(idt, 6))
        if idt != r + s["pm_idtr"] or lim != 0xFF or ibase != r + s["pm_idt"]:
            bad.append("IDTR at %08X: limit %X base %08X" % (idt, lim, ibase))
        if ldt != 0 or tr != 0x28 or cs != 0x08 or eip != r + s["pm32"]:
            bad.append("LDTR %X TR %X CS %X EIP %08X" % (ldt, tr, cs, eip))
        pt = vpt_kb(self.conv) * KB
        for p in range(1024):
            e = struct.unpack_from("<I", c.mem, pt + 4 * p)[0]
            if 256 <= p < 272:
                want = (0x100000 + ((p - 256) << 12)) | (0x67 if p < self.vfill() else 7)
            else:
                want = self.vphys(p) | 0x67 if p < self.vfill() else 0
            if e != want:
                bad.append("page table 0's entry %d %08X, not %08X" % (p, e, want))
                break
        if struct.unpack("<IH", self.rd(r + s["vcpi_pmentry"], 6)) != (VCPI_ENTRY, 0x30):
            bad.append("the server's entry not kept")
        if c.mem[r + s["mode_vcpi"]] != 1:
            bad.append("the switch not marked as the server's")
        if c.rd(rm386.SS, c.get(SP, 16) + 4, 16) & 0x200:
            bad.append("interrupts on at the switch")
        for b in bad:
            self.event("DE0Ch: " + b)
        self.mem_tss_busy(base)
        c.put(AX, 32, self.dw(r + s["call_fn"]))
        c.put(BX, 32, self.dw(r + s["call_arg"]))
        self.callcore(c)
        struct.pack_into("<I", c.mem, r + s["call_ret"], c.get(AX, 32))
        c.mem[r + s["mode_vcpi"]] = 0
        seg = struct.unpack_from("<H", c.mem, r + s["rm_seg"])[0]
        ss = struct.unpack_from("<H", c.mem, r + s["save_ss"])[0]
        sp = self.dw(r + s["save_esp"]) & 0xFFFF
        c.s[rm386.SS] = ss
        c.put(SP, 16, sp - 6)
        c.wr(rm386.SS, sp - 6, 16, s["vcpi_ret"])
        c.wr(rm386.SS, sp - 4, 16, seg)
        c.wr(rm386.SS, sp - 2, 16, 0x3002)
        for g in (rm386.DS, rm386.ES, rm386.FS, rm386.GS):
            c.s[g] = seg

    def v86phys(self, a):
        """in V86 mode the image reaches a buffer through the loader's page table 0 as the server
        gave it (record 0017, section 10.6): the physical address of linear a; in real mode a"""
        if not self.c.msw & 1:
            return a
        e = struct.unpack_from("<I", self.c.mem, vpt_kb(self.conv) * KB + 4 * (a >> 12))[0]
        if not e & 1:
            self.event("a buffer at %05X in a page not present" % a)
        return (e & ~0xFFF) | (a & 0xFFF)

    def mem_tss_busy(self, gdt):
        """as the processor does when the switch loads TR: the TSS's descriptor marked busy"""
        a = (gdt + 0x2D) & 0xFFFFFFFF      # through rd and wr: a GDTR gone wrong may point anywhere
        self.wr(a, bytes([self.rd(a, 1)[0] | 2]))

    def i13(self, c):
        """RDCU_TA_I13 (step 4), as rdcustor.c's rdcu_stor_take and serve_i13: the request block
        new, then taken at one call and served at the next, its BIOS status written"""
        p = self.at_init["params"]
        if p[12] == 0:
            self.events.append("RDCU_TA_I13 with no request block")
            return 0
        state, lin = struct.unpack("<II", self.rd(p[12], 8))
        if state == 1:
            self.wr(p[12], struct.pack("<I", 2))
            return 1
        if state != 2:
            return 0
        fn, status, disk, lo, hi, buflen, done, buf = struct.unpack("<HHIIIIII", self.rd(lin, 28))
        n, wr = buflen // 512, bool(disk & 0x80000000)
        self.reqs.append((n, wr))
        if fn != 0x24 or status != 0xFFFF or (disk & 0x7FFFFFFF) != 0:
            self.events.append("INT 13h request fn %X status %X disk %X" % (fn, status, disk))
        if n > 127:
            self.events.append("a request of %d sectors" % n)
        if not self.served:
            status, done = I13_GONE, 0
        elif n == 0 or hi or lo + n > USB_SECS:
            status, done = 0x04, 0
        elif self.core.sec0 == "unread" and lo == 0 and not wr:
            status, done = 0x04, 0
        else:
            a = ((buf >> 16) << 4) + (buf & 0xFFFF)
            for i in range(n):
                q = self.v86phys(a + i * 512)
                if wr:
                    self.usb.put(lo + i, self.rd(q, 512))
                else:
                    self.wr(q, self.usb.get(lo + i))
            status, done = 0, n * 512
        self.wr(lin + 2, struct.pack("<H", status))
        self.wr(lin + 20, struct.pack("<I", done))
        self.wr(p[12], struct.pack("<I", 3))
        return 1

    def run_crc_loop(self, cache):
        """Replay a previously interpreted selfchk.b loop with exactly the same inputs."""
        # The loop from xor al,[si] through jb .b only reads DS:SI through
        # DS:DX-1. If an alteration changes even one opcode, use the interpreter.
        code = bytes.fromhex("32 04 b9 08 00 66 d1 e8 73 06 66 35 20 83 b8 ed e2 f3 46 39 d6 72 e9")
        c = self.c
        seg = 0x0800
        start = Ctx.syms.get("selfchk.b")
        if start is None:
            return
        end = start + len(code)
        base = seg << 4
        if c.mem[base + start:base + end] != code:
            return
        if any(cs == seg and start <= ip <= end
               for hooks in (c.stops, c.traps, c.calls) for cs, ip in hooks):
            return

        def until(ip):
            c.stops[seg, ip] = "CRC loop"
            try:
                c.run()
            except rm386.Stop as stop:
                if (c.s[CS], c.ip) != (seg, ip) or stop.why != "CRC loop":
                    raise
            finally:
                del c.stops[seg, ip]

        until(start)
        first, last = c.get(SI, 16), c.get(DX, 16)
        if c.s[DS] != seg or first >= last or c.mem[base + start:base + end] != code:
            return
        key = tuple(c.r), c.flags_word(), bytes(c.mem[base + first:base + last])
        result = cache.get(key)
        if result is None:
            steps = c.steps
            until(end)
            cache[key] = (tuple(c.r), c.flags_word(), c.steps - steps)
        else:
            regs, flags, steps = result
            if c.steps + steps <= c.limit:
                c.r[:] = regs
                c.set_flags_word(flags)
                c.steps += steps
                c.ip = end

    def run(self, crc_cache=None):
        c = self.c
        try:
            if crc_cache is not None:
                self.run_crc_loop(crc_cache)
            c.run()
        except rm386.Stop as e:
            return e.why
        except (rm386.Unsupported, rm386.Halt, rm386.DivideError) as e:
            return "error: %s" % e
        return "ran out"

    def call13(self, regs, es=0, ds=0):
        """INT 13h through the vector table from the stub, as call15; the registers, ES and CF"""
        c = self.c
        c.mem[STUB:STUB + 3] = b"\xcd\x13\xf4"
        c.s = [0, 0, 0, 0, 0, 0]
        c.s[rm386.ES] = es
        c.s[rm386.DS] = ds
        c.ip = STUB
        c.put(SP, 16, 0x7000)
        c.iflag = 1
        for r in range(8):
            if r != SP:
                c.put(r, 32, 0)
        for r, v in regs.items():
            c.put(r, 32, v)
        c.stops = {}
        try:
            c.run()
        except rm386.Halt:
            pass
        except (rm386.Stop, rm386.Unsupported, rm386.DivideError) as e:
            self.events.append("INT 13h ran off: %s" % e)
            return {r: 0 for r in range(8)}, 0, 1
        return {r: c.get(r, 32) for r in range(8)}, c.s[rm386.ES], c.cf

    def call15(self, regs):
        """INT 15h through the vector table from the stub; the registers and CF after"""
        c = self.c
        c.mem[STUB:STUB + 3] = b"\xcd\x15\xf4"
        c.s = [0, 0, 0, 0, 0, 0]
        c.ip = STUB
        c.put(SP, 16, 0x7000)
        c.iflag = 1
        for r, v in regs.items():
            c.put(r, 32, v)
        c.stops = {}
        try:
            c.run()
        except rm386.Halt:
            pass
        except (rm386.Stop, rm386.Unsupported, rm386.DivideError) as e:
            # the vector leads elsewhere than an INT 15h service: no answer, CF set
            self.events.append("INT 15h ran off: %s" % e)
            return {r: 0 for r in range(8)}, 1
        return {r: c.get(r, 32) for r in range(8)}, c.cf


# ---------------------------------------------------------------- the model
def model(mp, conv, total=CORE_TOTAL):
    """(None, expected) or (the line, None): what record 0017, section 10.2, has the
    loader do with this map"""
    if mp.e820 is not None and len(mp.e820) > MAXBIOS:
        return "the BIOS memory map has more entries than RDCUBOOT keeps", None
    ext = None
    if mp.e820:
        def end(b, ln):
            return min(b + ln, TOP)
        for b, ln, ty in mp.e820:
            if ty == 1 and b < 1 << 32 and b <= MB and end(b, ln) > MB:
                ext = end(b, ln)
                break
        if ext is None:
            return "the BIOS memory map shows no memory at 1 MB", None
        grown = True
        while grown and ext < TOP:
            grown = False
            for b, ln, ty in mp.e820:
                if ty == 1 and b == ext and end(b, ln) > ext:
                    ext = end(b, ln)
                    grown = True
                    break
    elif mp.e801 is not None:
        a, b_, c_, d_ = mp.e801
        if a == 0:
            a, b_ = c_, d_
        ext = MB + a * KB
        if ext >= 16 * MB:
            ext += b_ << 16
        ext = min(ext, TOP)
    else:
        ext = MB + (mp.e88 or 0) * KB
    ext &= ~0xFFF
    coresize = (total + 0x4000 + 0xFFF) & ~0xFFF
    size = coresize + POOL + 0x1000             # the second page table after the pool
    if ext < size or ((ext - size) & ~0xFFFF) < 2 * MB:
        return "not enough extended memory for the USB core", None
    cbase = (ext - size) & ~0xFFFF
    low = res_low(conv)
    hidden = [(low * KB, conv * KB), (cbase, ext)]
    ents = [list(e) for e in mp.e820] if mp.e820 else []
    for hs, he in hidden:
        out = []
        for b, ln, ty in ents:
            e = b + ln
            if ty != 1 or b >= 1 << 32 or b >= he or e <= hs:
                out.append([b, ln, ty])
                continue
            if b < hs:
                out.append([b, hs - b, 1])
                b = hs
            if e > he:
                out.append([b, he - b, 2])
                out.append([he, e - he, 1])
            else:
                out.append([b, e - b, 2])
        ents = out
    new88 = min((cbase - MB) >> 10, 0xFFFF)
    if cbase >= 16 * MB:
        mode, n801 = 1, (cbase - 16 * MB) >> 16
    else:
        mode, n801 = (3 if ext > 16 * MB else 2), (cbase - MB) >> 10
    return None, {"ext": ext, "cbase": cbase, "coresize": coresize, "low": low,
                  "e820": [tuple(e) for e in ents], "new88": new88, "mode": mode, "n801": n801,
                  "hidden": hidden}


def e801_expect(bios, ex):
    a, b, c, d = bios
    if ex["mode"] == 1:
        n = ex["n801"]
        return a, min(b, n), c, min(d, n)
    if ex["mode"] == 3:
        b = d = 0
    if a == 0:
        a = c
    a = min(a, ex["n801"])
    return a, b, a, d


# ---------------------------------------------------------------- the cases
LOW = [(0, 0x9FC00, 1), (0x9FC00, 0x400, 2), (0xF0000, 0x10000, 2)]


def qmap(*high, **kw):
    return Map(e820=LOW + list(high), **kw)


def floppy_with(image, core=None, core_clusters=None, loader_cut=None, cfg=None):
    d, fs = boottest.floppy(1440)
    cl = fs.add(boottest.NAME, image)
    if loader_cut is not None:
        fs.fat[cl[loader_cut]] = fs.eoc()
    if cfg is not None:
        fs.add(CFG, cfg)
    if core is not None:
        fs.add(boottest.CORE, core, clusters=core_clusters)
    return d, fs


def chain_of(fs, name):
    """the clusters of a root directory file, by its FAT chain"""
    for e in fs.dirents:
        if e[:11] == name:
            c, out = struct.unpack_from("<H", e, 0x1A)[0], []
            while 2 <= c <= fs.n + 1 and c not in out:
                out.append(c)
                c = fs.fat[c]
            return out
    raise KeyError(name)


def hard_disk(sig=True, fail=0, i=0, path=None, edd=True, seed=11):
    """the BIOS's hard disk 80h + i: 20,000 sectors, 16 heads, 63 sectors; path its EDD 3.0
    device path, as edd48 answers it"""
    d = boottest.Disk(20000, 63, 16, 0x80 + i, edd)
    s = bytearray(boottest.blob(512, seed))
    s[510:512] = b"\x55\xaa" if sig else b"\x00\x00"
    d.put(0, bytes(s))
    d.put(63, boottest.blob(512, seed + 500))
    d.path = path
    if fail:
        d.fail[0] = fail
    return d


def hds_of(*paths):
    """the BIOS's hard disks from 80h, one for each path given, each of its own sectors"""
    return lambda: [hard_disk(i=i, path=p, seed=11 + 7 * i) for i, p in enumerate(paths)]


def edd48(d, n):
    """INT 13h 48h of the fake BIOS for disk d with a buffer of n bytes: None where it refuses,
    else the bytes it writes. A disk with no path answers EDD 1.1's 26 bytes; one with a path
    answers 30 bytes (EDD 3.0's size with the DPTE) or, given 66, the device path: Phoenix's
    EDD 3.0, the key BEDDh at 1Eh, the length 24h at 20h, the host bus at 24h, the interface at
    28h, the interface path at 30h (PCI: bus, slot, function), the checksum at 41h. Its paths:
    None; "refuse66" (26 bytes, and 66 refused); ("usb", bdf), ("ata", bdf); ("usb-isa",)."""
    if not d.edd or n < 26:
        return None
    cyl = d.total // (d.heads * d.spt)
    base = struct.pack("<HHIIIQH", 26, 0, cyl, d.heads, d.spt, d.total, 512)
    path = getattr(d, "path", None)
    if path is None or n < 30:
        return base
    if path == "refuse66":
        return None if n >= 66 else base
    if n < 66:
        return struct.pack("<H", 30) + base[2:] + b"\xff\xff\xff\xff"
    e = bytearray(struct.pack("<H", 66) + base[2:] + b"\xff\xff\xff\xff" + bytes(36))
    struct.pack_into("<HB", e, 0x1E, 0xBEDD, 0x24)
    e[0x24:0x28] = b"ISA " if path[0] == "usb-isa" else b"PCI "
    e[0x28:0x30] = b"ATA     " if path[0] == "ata" else b"USB     "
    if path[0] != "usb-isa":
        e[0x30], e[0x31], e[0x32] = path[1] >> 8, (path[1] >> 3) & 31, path[1] & 7
    e[0x41] = (-sum(e[0x1E:0x41])) & 0xFF
    return bytes(e)


class Case:
    def __init__(self, **kw):
        self.__dict__.update(kw)


def cases(image):
    """the cases: each a Case with label, make(bs) giving the Machine, expect ("start", or
    the line of a refusal), after (1: the refusal comes after the image has run), and what
    the checks need: the map, conv, total, the core file, the configuration's results"""
    core = core_image()
    out = []

    def add(label, expect, mp=None, conv=639, nhd=1, hd=None, core_=core, bpb=None,
            start="direct", img=None, loader_cut=None, pre=None, core_clusters=None,
            fix=None, total=CORE_TOTAL, cfg=None, opts=OPT_NOHID | OPT_NOKBC, disk=0, wait=15,
            nohide=False, cpu=None, pci=True, kore=None, after=False, also=(), move_fail=False,
            untouched=False, fatfix=None, hand=None, hds=None, v86=None):
        mp = mp if mp is not None else qmap((MB, 63 * MB, 1))
        kore = kore or Core()

        def make(bs, image=image):
            im = img(image) if img else image
            d, fs = floppy_with(image if start == "chain" else im, core_, core_clusters,
                                loader_cut, cfg)
            if fatfix:
                fatfix(fs)
            fs.write(bs, drive=0)
            d.limit = fs.hidden + fs.total      # a read past the volume is a fault
            if fix:
                fix(d, fs)
            sec = None
            if bpb:
                sec = bytearray(d.get(0))
                sec[0x0B:0x3E] = fs.bpb(**bpb)
            return Machine(im, d, hd if hd is not None else hard_disk(), mp, conv=conv,
                           nhd=nhd, bpb_sector=sec, start=start, pre=pre, cpu=cpu, pci=pci,
                           core=kore, move_fail=move_fail, hds=hds() if hds else None)
        out.append(Case(label=label, make=make, expect=expect, mp=mp, conv=conv, total=total,
                        core=core_, opts=opts, disk=disk, wait=wait, nohide=nohide, cpu=cpu,
                        pci=pci, kore=kore, after=after, also=also, untouched=untouched, hand=hand,
                        v86=v86))

    # the maps of record 0017, section 10, step 2, and the edges of section 10.2
    add("4 MB", "not enough extended memory for the USB core", qmap((MB, 3 * MB, 1)))
    add("6 MB", "not enough extended memory for the USB core", qmap((MB, 5 * MB, 1)))
    add("8 MB", "start", qmap((MB, 7 * MB, 1)))
    add("64 MB", "start", qmap((MB, 63 * MB, 1)))
    add("a hole at 15 MB", "start", qmap((MB, 14 * MB, 1), (15 * MB, MB, 2), (16 * MB, 48 * MB, 1)))
    add("above 4 GB", "start", qmap((MB, 3072 * MB - MB, 1), (0xFEC00000, 0x1000, 2),
                                    (1 << 32, 2048 * MB, 1)))
    add("one entry past 4 GB (B15)", "start", qmap((MB, 5120 * MB, 1)))
    add("one entry to 4 GB exactly (B15)", "start", qmap((MB, (1 << 32) - MB, 1)))
    add("in parts, the block across both (B15)", "start",
        qmap((MB, 2560 * KB, 1), (3584 * KB, 3584 * KB, 1)))
    add("in parts, three, out of order (B15)", "start",
        Map(e820=[(16 * MB, 48 * MB, 1), (0xF0000, 0x10000, 2), (MB, 7 * MB, 1),
                  (0, 0x9FC00, 1), (8 * MB, 8 * MB, 1), (0x9FC00, 0x400, 2)]))
    add("an empty entry where the parts join (B15)", "start",
        qmap((MB, 3 * MB, 1), (4 * MB, 0, 1), (4 * MB, 60 * MB, 1)))
    add("E820h ended by CF", "start", qmap((MB, 63 * MB, 1), cf_end=True))
    add("E801h only", "start", Map(e801=(15360, 768, 15360, 768)))
    add("E801h only, in CX and DX (B18)", "start", Map(e801=(0, 0, 15360, 768)))
    add("E801h only, a hole at 15 MB", "start", Map(e801=(14336, 768, 14336, 768)))
    add("E801h only, below 16 MB", "start", Map(e801=(7168, 0, 7168, 0)))
    add("E801h only, 4 GB (B15)", "start", Map(e801=(15360, 0xFF00, 15360, 0xFF00)))
    add("88h only, 16 MB", "start", Map(e88=15360))
    add("88h only, 64 MB and more", "start", Map(e88=0xFFFF))
    add("no call of the three answered (B16)", "not enough extended memory for the USB core",
        Map())
    many = [(64 * MB + i * 0x10000, 0x8000, 2) for i in range(37)]
    add("forty entries", "start", qmap((MB, 63 * MB, 1), *many))
    add("sixty entries", "start", qmap((MB, 63 * MB, 1), *[(64 * MB + i * 0x10000, 0x8000, 2)
                                                           for i in range(56)]))
    add("sixty-one entries (B17)", "the BIOS memory map has more entries than RDCUBOOT keeps",
        qmap((MB, 63 * MB, 1), *[(64 * MB + i * 0x10000, 0x8000, 2) for i in range(57)]))
    add("no memory at 1 MB (B16)", "the BIOS memory map shows no memory at 1 MB",
        qmap((2 * MB, 62 * MB, 1)))
    add("1 MB reserved (B16)", "the BIOS memory map shows no memory at 1 MB",
        qmap((MB, 63 * MB, 2)))
    add("3 MB", "not enough extended memory for the USB core", qmap((MB, 2 * MB, 1)))
    add("6,272 KB", "start", qmap((MB, 5248 * KB, 1)))
    add("6,208 KB", "not enough extended memory for the USB core", qmap((MB, 5184 * KB, 1)))
    add("640 KB conventional", "start", conv=640)
    add("256 KB conventional", "not enough conventional memory", conv=256)
    # the start, from the floppy by the boot sector
    add("from the boot sector, 64 MB", "start", start="chain")
    # the self-check (question 723)
    short = "RDCUBOOT.BIN was not read whole"

    def cut(n):
        return lambda im: im[:n]
    add("the file cut at 4,096 bytes", short, img=cut(4096))
    add("the file cut at 512 bytes", short, img=cut(512))
    add("a byte changed", short, img=lambda im: im[:3000] + bytes([im[3000] ^ 1]) + im[3001:])
    add("the CRC-32 changed", short, img=lambda im: im[:-1] + bytes([im[-1] ^ 0x80]))
    add("the length a word less", short,
        img=lambda im: im[:10] + struct.pack("<H", len(im) - 2) + im[12:])

    old = image[:2048] + bytes(b ^ 0x5A for b in image[2048:-4]) + image[-4:]

    def older(c):
        # the memory at 8000h holding another build's copy, the same as this one in its
        # first 2,048 bytes and not after them; the chain gives the first 1,024 bytes
        c.mem[0x8000:0x8000 + len(old)] = old
    add("from the boot sector, the chain cut, an older copy in memory", short, start="chain",
        loader_cut=1, pre=older)
    # step 4 (record 0017, section 10.4): the USB disk served and started, the BIOS's hard disks
    # one number up; its first sector not read as a start sector: the memory hidden all the same
    nosig = "the USB disk's first sector could not be read as a start sector"
    add("no hard disk of the BIOS beside the USB disk", "start", nhd=0)
    add("two hard disks of the BIOS", "start", nhd=2)
    add("the USB disk's sector 0 without its signature", nosig, kore=Core(sec0="nosig"), after=True)
    add("the USB disk's sector 0 unreadable", nosig, kore=Core(sec0="unread"), after=True)
    # the disk's geometry from its first sector (section 5)
    add("a USB disk of 8 heads and 17 sectors", "start", kore=Core(sec0="end8"))
    add("a USB disk of 256 heads by its partition", "start", kore=Core(sec0="end256"))
    add("a USB disk of 256 heads by its BPB", "start", kore=Core(sec0="bpb256"))
    # section 10.4.1 (record 0017, section 6): the BIOS's hard disks read, then numbered from 81h
    # by the image's outcome for each: taken out, kept, or kept and "not ready"
    usb = ("usb", 0x00A0)
    ata = ("ata", 0x0008)
    add("the take-out: the BIOS's stick at 80h, an IDE disk at 81h", "start", nhd=2,
        hds=hds_of(usb, ata), kore=Core(to="ok"))
    add("the take-out: a stick between two IDE disks", "start", nhd=3, hds=hds_of(ata, usb, ata),
        kore=Core(to="kok"))
    add("the take-out: a stick after two IDE disks, no paths", "start", nhd=3, hds=hds_of(None, None, None),
        kore=Core(to="kko"))
    add("the take-out: a stick of a controller left to the BIOS, kept", "start", nhd=2,
        hds=hds_of(ata, ("usb", 0x00E8)), kore=Core(to="kk"))
    add("the take-out: an ambiguous disk", "start", nhd=3, hds=hds_of(None, None, ata), kore=Core(to="knk"))
    add("the take-out: a path with no PCI location, the BIOS refusing 66 bytes", "start", nhd=2,
        hds=hds_of(("usb-isa",), "refuse66"), kore=Core(to="ok"))
    add("the take-out: every disk out", "start", nhd=2, hds=hds_of(usb, usb), kore=Core(to="oo"))
    add("the take-out: nine disks, eight read", "start", nhd=9, hds=hds_of(*([None] * 9)),
        kore=Core(to="kkkkkkok"))
    add("the take-out: 40:75h counting a disk the BIOS does not answer", "start", nhd=2,
        hds=hds_of(ata), kore=Core(to="kk"))
    add("the take-out: no extensions, a sector 0 read at the third try", "start", nhd=2,
        hds=lambda: [hard_disk(edd=False, fail=2), hard_disk(i=1, path=usb, seed=30)], kore=Core(to="ko"))
    add("the take-out: a sector 0 never read", "start", nhd=2,
        hds=lambda: [hard_disk(fail=-1), hard_disk(i=1, path=usb, seed=30)], kore=Core(to="ko"))
    add("the take-out and the hand-over", "start", nhd=3, hds=hds_of(ata, usb, ata), hand="ok",
        kore=Core(to="kok"))
    add("the take-out with no disk served: nothing numbered", nosig, nhd=2, hds=hds_of(usb, ata),
        kore=Core(sec0="nosig", to="ok"), after=True)
    # step 5 (record 0017, section 10.5): the hand-over's call, through the loader's INT 13h
    add("the hand-over: stopped and started again", "start", hand="ok")
    add("the hand-over: controllers left off by each side", "start", hand="list",
        kore=Core(out=[0x00E8, 0x0110]))
    add("the hand-over: the disk not back within the wait", "start", hand="lost", kore=Core(back=None))
    add("the hand-over: its stop not said within the bound", "start", hand="never", kore=Core(stop="never"))
    add("the hand-over without a counter", "start", hand="ok", cpu="cpuid")
    # record 0017, section 7 (task 15.6): V86 mode under a VCPI server
    add("V86 mode: every call through the VCPI server", "start", v86="ok")
    add("V86 mode: the server's DE01h filling the first megabyte alone", "start", v86="n256")
    add("V86 mode: no INT 67h at the first call", "start", v86="none")
    add("V86 mode: no VCPI at the first call", "start", v86="novcpi")
    add("V86 mode: DE01h refused at the first call", "start", v86="de01")
    add("V86 mode: DE06h refused at the first call", "start", v86="de06")
    add("V86 mode: INT 15h 87h refused at the first call", "start", v86="move")
    add("V86 mode: the switch refused at the first call", "start", v86="de0c")
    add("V86 mode: DE01h refused when the table is taken again", "start", v86="fresh01")
    add("V86 mode: DE01h refused for good once taken, then real mode", "start", v86="freshdead")
    add("V86 mode: the hand-over", "start", v86="ok", hand="ok")
    add("V86 mode: no counter", "start", v86="ok", cpu="cpuid")
    add("V86 mode: 640 KB conventional", "start", v86="ok", conv=640)
    add("V86 mode: 637 KB conventional", "start", v86="ok", conv=637)
    add("V86 mode: 512 KB conventional", "start", v86="ok", conv=512)
    # RDCUCORE.BIN's header (questions 728 and 750)
    add("no RDCUCORE.BIN", "RDCUCORE.BIN not found on the boot disk", core_=None)
    bad = "RDCUCORE.BIN is not an image of this package"
    add("RDCUCORE.BIN of another magic", bad, core_=core_image(magic=b"W3CI"))
    add("RDCUCORE.BIN of 5 entries", bad, core_=core_image(nent=5))
    add("RDCUCORE.BIN with the old parameter mark", bad, core_=core_image(params_magic=0x4D504452))
    add("RDCUCORE.BIN, the stack past the image", bad, core_=core_image(stack=LINK + CORE_TOTAL + 16))
    add("RDCUCORE.BIN of 40 bytes", bad, core_=core_image()[:40])
    add("RDCUCORE.BIN of 960 KB with its BSS", "start", core_=core_image(total=960 * KB),
        total=960 * KB)
    add("RDCUCORE.BIN of another contract", "RDCUCORE.BIN is built for another version of the USB core",
        core_=core_image(contract=Ctx.contract ^ 1))
    add("RDCUCORE.BIN of mode 1 alone", "RDCUCORE.BIN cannot be started by RDCUBOOT",
        core_=core_image(modes=0x4D440002))
    add("RDCUCORE.BIN with no word of the modes", "RDCUCORE.BIN cannot be started by RDCUBOOT",
        core_=core_image(modes=0x00000006))
    # the core window's 8 MB, two page tables (design record 0042, section 3.3): the tables, the
    # image with its BSS and stack, and the pool
    last = WINDOW - POOL - 0x4000
    add("RDCUCORE.BIN and its pool past the core window",
        "RDCUCORE.BIN and its pool do not fit the core window",
        core_=core_image(total=last + 8 * KB), total=last + 8 * KB)
    add("RDCUCORE.BIN at the core window's end", "start", core_=core_image(total=last),
        total=last)
    add("RDCUCORE.BIN of 200 KB with its BSS: under 4 MB, the second table empty", "start",
        core_=core_image(size=160 * KB, total=200 * KB), total=200 * KB)
    add("RDCUCORE.BIN of 240 KB with its BSS: 4 MB exactly, the second table empty", "start",
        core_=core_image(size=200 * KB, total=240 * KB), total=240 * KB)
    add("RDCUCORE.BIN longer than its header says", bad, core_=core_image(extra=512), untouched=True)
    add("RDCUCORE.BIN longer by one byte", bad, core_=core_image(extra=1), untouched=True)
    add("RDCUCORE.BIN shorter than its header says", bad, core_=core_image()[:-512])

    def deadcore(d, fs):
        d.fail[fs.database + 2000 - 2] = -1
    add("RDCUCORE.BIN, its first cluster unreadable", "read error on the boot disk",
        core_clusters=[2000 + i for i in range((CORE_FILE + 511) // 512)], fix=deadcore)

    def latecore(d, fs):
        d.fail[fs.database + 2000 - 2 + 300] = -1
    add("RDCUCORE.BIN, a cluster of its fifth part unreadable", "read error on the boot disk",
        core_clusters=[2000 + i for i in range((CORE_FILE + 511) // 512)], fix=latecore)
    add("INT 15h 87h failing", "extended memory copy (INT 15h AH=87h) failed", move_fail=True)
    for off, what in ((0x1000, "page table 0"), (0x2000, "the core window's table"),
                      (((CORE_TOTAL + 0x4000 + 0xFFF) & ~0xFFF) + POOL, "the core window's second table"),
                      (0x3000, "the register window's table"), (0, "the page directory")):
        add("INT 15h 87h failing for %s" % what, "extended memory copy (INT 15h AH=87h) failed",
            move_fail=("pt", off))
    # the BPB (question 676)
    add("a BPB of 1024-byte sectors", "the boot disk's BPB is not one RDCUBOOT can read",
        bpb={"bps": 1024})
    add("a BPB of 0 sectors a cluster", "the boot disk's BPB is not one RDCUBOOT can read",
        bpb={"spc": 0})
    # step 3 (record 0017, section 10.3): the processor, RDCUBOOT.CFG, the image's answers
    add("a time stamp counter (question 751)", "start", cpu="tsc")
    add("CPUID without a time stamp counter", "start", cpu="cpuid")
    add("no PCI BIOS", "start", pci=False)
    add("RDCUBOOT.CFG: every switch", "start",
        cfg=b"; the switches\r\n/disk:2 /WAIT:5 ; /NOUHCI\r\n/S /D /COM1\r\n/NOXHCI /NOEHCI /NOOHCI\r\n",
        opts=OPT_NOHID | OPT_NOKBC | OPT_SCREEN | OPT_DEBUG | OPT_COM1 | OPT_NOXHCI | OPT_NOEHCI | OPT_NOOHCI,
        disk=2, wait=5)
    add("RDCUBOOT.CFG: /NOUHCI and a switch of another name", "start", cfg=b"/NOUHCI /SPEED:2 /DISKS\r\n",
        opts=OPT_NOHID | OPT_NOKBC | OPT_NOUHCI)
    add("RDCUBOOT.CFG: /NoRoUtE", "start", cfg=b"/NoRoUtE /NOROUTEX\r\n",
        opts=OPT_NOHID | OPT_NOKBC | OPT_NOROUTE)
    add("RDCUBOOT.CFG: /NOHIDE", "start", cfg=b"/NOHIDE\r\n", nohide=True)
    add("no USB disk (question 752)", "no USB disk to start", kore=Core(boot="nodisk"), after=True,
        also=("RDCUBOOT: no USB disk of 512-byte sectors",))
    add("USB not started", "no USB disk to start", kore=Core(boot="nousb"), after=True,
        also=("RDCUDOS: USB not started",))
    add("the image's wait never ending", "no USB disk to start", kore=Core(boot="never"),
        after=True, also=("the USB core did not end its wait for the disk in time",))
    add("the stop never said", nosig, kore=Core(stop="never", sec0="nosig"), after=True,
        also=("the USB core did not say that the controllers stopped",))
    add("the image's wait never ending, across midnight", "no USB disk to start",
        kore=Core(boot="never", tick0=MIDNIGHT - 20), after=True,
        also=("the USB core did not end its wait for the disk in time",))
    add("the stop never said, across midnight", nosig,
        kore=Core(stop="never", tick0=MIDNIGHT - 5, sec0="nosig"), after=True,
        also=("the USB core did not say that the controllers stopped",))
    add("the init entry refused", "the USB core did not start", kore=Core(init="fail"))

    def nodata(d, fs):
        s = bytearray(d.get(0))
        struct.pack_into("<H", s, 0x13, 20)     # 33 sectors come before the data
        d.put(0, bytes(s))
    add("a BPB whose total ends before the data (B21)",
        "the boot disk's BPB is not one RDCUBOOT can read", fix=nodata)
    # RDCUCORE.BIN's chain damaged (B21, B22): the reader's own line, no read past the volume
    damaged = "the boot disk's FAT is damaged"

    def corefat(i, v):
        def f(fs):
            cl = chain_of(fs, boottest.CORE)
            fs.fat[cl[i]] = v(fs, cl)
        return f
    add("RDCUCORE.BIN, a cluster just past the volume in its chain (B21)", damaged,
        fatfix=corefat(5, lambda fs, cl: fs.n + 2))
    add("RDCUCORE.BIN, a cluster past the volume in the FAT's room (B21)", damaged,
        fatfix=corefat(5, lambda fs, cl: 3000))
    add("RDCUCORE.BIN, cluster 1 in its chain (B21)", damaged, fatfix=corefat(5, lambda fs, cl: 1))
    add("RDCUCORE.BIN, its first cluster past the volume (B21)", damaged,
        fatfix=lambda fs: fs.dirents.__setitem__(-1, fs.dirents[-1][:0x1A] +
                                                  struct.pack("<H", fs.n + 2) +
                                                  fs.dirents[-1][0x1C:]))
    small = core_image(size=20000)
    add("RDCUCORE.BIN of 20,000 bytes", "start", core_=small)
    add("RDCUCORE.BIN of 20,000 bytes, its chain looping back (B22)", damaged, core_=small,
        fatfix=corefat(30, lambda fs, cl: cl[10]))
    add("RDCUCORE.BIN of 20,000 bytes, its last cluster's next the first (B22)", damaged,
        core_=small, fatfix=corefat(-1, lambda fs, cl: cl[0]))
    return out


def init_checks(m, k, ex):
    """the image's view at its init entry, and the calls made (step 3)"""
    bad = []
    a = m.at_init
    s = Ctx.syms
    if a is None:
        return ["the init entry not called (calls %r)" % m.calls]
    p = a["params"]
    cbase, coresize = ex["cbase"], ex["coresize"]
    want = [0x80000000 + coresize, cbase + coresize, POOL, m.lin + s["st_block"], 2,
            2 if k.cpu == "tsc" else 0, SUMLIN, 2048,
            PCI_LAST if k.pci else 0xFFFFFFFF, 1 if k.pci else 0, 0, 0, m.lin + s["i13rq"],
            m.lin + s["i13disk"], m.lin + s["bios_in"], 0, 0, k.opts, 0, 1, 0, 0, 0, k.disk, k.wait,
            m.lin + s["hand"], PARAMS_MAGIC, 0, 0, 0, 0, 0, 0, 0]
    names = ["pool_lin", "pool_phys", "pool_size", "shell_lin", "mode", "flags", "text_lin",
             "text_size", "pci_last", "pci_mech", "cb_lin", "req_dos_lin", "req_i13_lin",
             "i13map_lin", "bios_lin", "kq_lin", "mspeed", "opts", "opts2", "own", "api_lin",
             "hcsw_lin", "irq_lin", "boot_disk", "boot_wait", "hand_lin", "params_magic", "set_lin", "set_len",
             "set_path_lin", "ser_area_lin", "req_ser_lin", "ini_lin", "ini_len"]
    for n, g, w in zip(names, p, want):
        if g != w:
            bad.append("the parameter %s %X, not %X" % (n, g, w))
    if a["plin"] != m.lin + s["params"]:
        bad.append("the parameters at %X, not the loader's" % a["plin"])
    hdr = k.core[:64]
    if list(a["entries"]) != list(struct.unpack_from("<4I", hdr, 16)):
        bad.append("the entries %r, not the header's" % (a["entries"],))
    if a["stack"] != struct.unpack_from("<I", hdr, 32)[0]:
        bad.append("the stack %X, not the header's" % a["stack"])
    if a["pd"] != cbase:
        bad.append("the page directory at %X, not %X" % (a["pd"], cbase))
    if a["drv"] != m.lin or a["patch"] != m.lin:
        bad.append("the loader's linear address %X, patched %X, not %X" % (a["drv"], a["patch"], m.lin))
    if a["core_ok"] != 1:
        bad.append("core_ok not set")
    vec = (a["vec08"][1], a["vec08"][0])
    if k.cpu == "tsc":
        if vec != VEC08:
            bad.append("INT 08h hooked with a counter (%04X:%04X)" % vec)
    elif vec != (m.seg, s["int08"]):
        bad.append("INT 08h at %04X:%04X, not the loader's count of IRQ0s" % vec)
    # the image in the block, its BSS and stack zeroed, the tables (record 0017, section 10.3)
    size = struct.unpack_from("<I", hdr, 8)[0] - LINK
    total = struct.unpack_from("<I", hdr, 12)[0] - LINK
    if m.rd(cbase + 0x4000, size) != k.core[:size]:
        bad.append("the image not in the block")
    if m.rd(cbase + 0x4000 + size, total - size) != bytes(total - size):
        bad.append("the BSS and stack not zeroed")
    pd = struct.unpack("<1024I", m.rd(cbase, 4096))
    wpd = [0] * 1024
    wpd[0], wpd[512], wpd[768] = cbase + 0x1007, cbase + 0x2003, cbase + 0x3003
    wpd[513] = cbase + coresize + POOL + 3
    if list(pd) != wpd:
        bad.append("the page directory differs")
    if list(struct.unpack("<1024I", m.rd(cbase + 0x1000, 4096))) != [i * 4096 | 7 for i in range(1024)]:
        bad.append("page table 0 not 1:1")
    n = min(1024, (coresize + POOL) >> 12)
    wwin = [cbase + i * 4096 | 3 for i in range(n)] + [0] * (1024 - n)
    if list(struct.unpack("<1024I", m.rd(cbase + 0x2000, 4096))) != wwin:
        bad.append("the core window's table differs")
    # the second table, after the pool: the pages past the first 4 MB (design record 0042,
    # section 3.3)
    n2 = max(0, min(1024, ((coresize + POOL) >> 12) - 1024))
    wwin2 = [cbase + (1024 + i) * 4096 | 3 for i in range(n2)] + [0] * (1024 - n2)
    if list(struct.unpack("<1024I", m.rd(cbase + coresize + POOL, 4096))) != wwin2:
        bad.append("the core window's second table differs")
    if m.rd(cbase + 0x3000, 4096) != bytes(4096):
        bad.append("the register window's table not empty")
    # the calls in order: init, the boot loop to its end; with a disk chosen, its sector 0
    # read through the INT 13h service (a request: two calls); unless it is served (step 4),
    # the stop to its end
    nb = {"disk": 3, "nodisk": 3, "nousb": 1, "never": None}[k.kore.boot]
    serve = k.kore.boot == "disk" and k.kore.sec0 in SERVED
    ns = 0 if serve else 1 if k.kore.boot == "nousb" else (2 if k.kore.stop == "ok" else None)
    calls = m.calls
    boots = calls.count("boot")
    stops = calls.count("stop")
    reads = ["i13", "i13"] if k.kore.boot == "disk" else []
    nbios = calls.count("bios")
    if calls != ["init"] + ["bios"] * nbios + ["boot"] * boots + reads + ["stop"] * stops:
        bad.append("the calls %r" % calls[:12])
    bad += bios_checks(m, k)
    # one BIOS tick a call: a wait that never ends takes its bound's calls exactly
    if (nb is not None and boots != nb) or (nb is None and boots != (k.wait + 30) * 18):
        bad.append("%d calls of the boot loop" % boots)
    if (ns is not None and stops != ns) or (ns is None and stops != 182):
        bad.append("%d calls of the stop" % stops)
    for line in (DISK_LINE,) if k.kore.boot == "disk" else ():
        if line not in m.text:
            bad.append("the image's line %r not shown" % line)
    for line in k.also:
        if line not in m.text:
            bad.append("the line %r not shown" % line)
    if ns and k.kore.stop == "ok" and k.kore.boot != "nousb" and "the USB core stopped" not in m.text:
        bad.append("the stop not said")
    if serve and "the USB core stopped" in m.text:
        bad.append("the controllers stopped with the disk served")
    return bad


def check_start(m, k, image):
    """the checks of a case that starts; a list of what is wrong"""
    bad = []
    c = m.c
    mp, conv, total = k.mp, k.conv, k.total
    err, ex = model(mp, conv, total)
    if err:
        return ["the model refuses it: %s" % err]
    if c.s[rm386.CS] != 0 or c.ip != 0x7C00:
        bad.append("ended at %04X:%04X" % (c.s[rm386.CS], c.ip))
    if c.get(DX, 8) != 0x80:
        bad.append("DL %02Xh" % c.get(DX, 8))
    if bytes(c.mem[0x7C00:0x7E00]) != m.usb.get(0):
        bad.append("not the USB disk's sector 0 at 0:7C00h")
    if "starting the USB disk as drive 80h" not in m.text:
        bad.append("the start's line not shown")
    bad += init_checks(m, k, ex)
    bad += hidden_checks(m, k, ex)
    if m.events:
        bad.append("events %r" % m.events)
    if k.v86:
        bad += v86_start(m, k)
    bad += int13_checks(m, k)
    if k.v86:
        bad += v86_end(m, k)
    if m.events:
        bad.append("events %r" % m.events)
    return bad


def hidden_checks(m, k, ex):
    """the memory hidden: 40:13h, INT 15h and the other vectors, the lines, and INT 15h's
    answers through the loader's vector"""
    bad = []
    c = m.c
    mp = k.mp
    low = struct.unpack_from("<H", c.mem, 0x413)[0]
    if low != ex["low"]:
        bad.append("40:13h %d KB, not %d" % (low, ex["low"]))
    off, seg = struct.unpack_from("<HH", c.mem, 0x54)
    rs = Ctx.syms["res_start"]
    if c.mem[low * KB:low * KB + 8] != b"RDCUBOOT":
        bad.append("no mark at the resident part")
    # INT 13h hooked once the image has run (step 4), whatever it found; INT 08h kept for the
    # count of IRQ0s while a disk is served on a processor with no counter (question 421)
    serve = k.kore.boot == "disk" and k.kore.sec0 in SERVED
    o13, s13 = struct.unpack_from("<HH", c.mem, 0x4C)
    if (s13 << 4) + rs != low * KB or o13 != Ctx.syms["int13"]:
        bad.append("INT 13h at %04X:%04X, not the loader's" % (s13, o13))
    o08, s08 = struct.unpack_from("<HH", c.mem, 0x20)
    keep08 = serve and k.cpu != "tsc"
    if keep08 and ((s08 << 4) + rs != low * KB or o08 != Ctx.syms["int08"]):
        bad.append("INT 08h at %04X:%04X, not the loader's count with the disk served" % (s08, o08))
    nhd = struct.unpack_from("<B", c.mem, 0x475)[0]
    if nhd != (len(numbering(m, k)) + 1 if serve else m.nhd):
        bad.append("40:75h %d with %d hard disks of the BIOS, %r" % (nhd, m.nhd, k.kore.to))
    same = [v for v in range(256) if v not in (0x13, 0x15) and not (keep08 and v == 8)]
    if k.nohide:
        same.append(0x15)
    for v in same:
        if c.mem[v * 4:v * 4 + 4] != m.ivt0[v * 4:v * 4 + 4]:
            bad.append("vector %02Xh changed" % v)
    if k.nohide:
        return bad
    if (seg << 4) + rs != low * KB:
        bad.append("INT 15h at %04X:%04X, the resident part not at %d KB" % (seg, off, low))
    if not rs <= off < Ctx.syms["res_end"]:
        bad.append("INT 15h's offset %04X outside the resident part" % off)
    want = "extended memory kept: %d KB at %d KB" % ((ex["ext"] - ex["cbase"]) >> 10,
                                                     ex["cbase"] >> 10)
    if want not in m.text:
        bad.append("the line %r not shown (%r)" % (want, m.text[-160:]))
    # INT 15h through the loader's vector
    m.calls15 = []
    got, i = [], 0
    while True:
        r, cf = m.call15({AX: 0xE820, DX: SMAP, CX: 20, BX: i, DI: BUF})
        if mp.e820 is None or len(mp.e820) == 0:
            if not cf or m.calls15[-1:] != [0xE820]:
                bad.append("E820h with no map: CF %d, the BIOS called %r" % (cf, m.calls15))
            break
        if cf:
            bad.append("E820h entry %d: CF set" % i)
            break
        if r[AX] != SMAP or r[CX] != 20:
            bad.append("E820h entry %d: EAX %08X ECX %d" % (i, r[AX], r[CX]))
            break
        got.append(struct.unpack_from("<QQI", c.mem, BUF))
        i = r[BX]
        if i == 0 or len(got) > 80:
            break
    if mp.e820:
        if got != ex["e820"]:
            bad.append("E820h map differs:\n      got  %s\n      want %s" % (
                [(hex(b), hex(n), t) for b, n, t in got],
                [(hex(b), hex(n), t) for b, n, t in ex["e820"]]))
        if m.calls15:
            bad.append("E820h passed to the BIOS %r" % m.calls15)
        for b, n, t in got:
            for hs, he in ex["hidden"]:
                if t == 1 and b < he and b + n > hs:
                    bad.append("E820h shows %X-%X free" % (max(b, hs), min(b + n, he)))
        r, cf = m.call15({AX: 0xE820, DX: SMAP, CX: 16, BX: 0, DI: BUF})
        if not cf:
            bad.append("E820h with ECX 16 answered")
        r, cf = m.call15({AX: 0xE820, DX: SMAP, CX: 20, BX: len(got), DI: BUF})
        if not cf:
            bad.append("E820h past its end answered")
    if mp.e801 is not None:
        r, cf = m.call15({AX: 0xE801})
        have = tuple(r[k_] & 0xFFFF for k_ in (AX, BX, CX, DX))
        want = e801_expect(mp.e801, ex)
        if cf or have != want:
            bad.append("E801h %r CF %d, not %r" % (have, cf, want))
        a, b, cc, d = have
        for lo, hi in ((a, b), (cc, d)):
            top = MB + lo * KB
            if ex["cbase"] < 16 * MB and top > ex["cbase"]:
                bad.append("E801h shows memory to %X past the block at %X" % (top, ex["cbase"]))
            if hi and 16 * MB + (hi << 16) > ex["cbase"] and ex["cbase"] >= 16 * MB:
                bad.append("E801h shows memory above 16 MB past the block")
            if hi and ex["cbase"] < 16 * MB and ex["mode"] == 3:
                bad.append("E801h shows memory above 16 MB with the block below it")
    if mp.e88 is not None or mp.e801 is None and mp.e820 is None:
        r, cf = m.call15({AX: 0x8800})
        want = min(mp.e88 or 0, ex["new88"])
        if cf or (r[AX] & 0xFFFF) != want or MB + want * KB > ex["cbase"]:
            bad.append("88h %d CF %d, not %d" % (r[AX] & 0xFFFF, cf, want))
    for fn in (0xE881, 0xDA88, 0x8A00):
        m.calls15 = []
        r, cf = m.call15({AX: fn})
        if not cf or (r[AX] >> 8) & 0xFF != 0x86 or m.calls15:
            bad.append("%04Xh: CF %d AH %02Xh, the BIOS called %r" % (fn, cf, (r[AX] >> 8) & 0xFF,
                                                                    m.calls15))
    m.calls15 = []
    r, cf = m.call15({AX: 0xC000})
    if m.calls15 != [0xC000]:
        bad.append("C0h not passed to the BIOS (%r)" % m.calls15)
    return bad


V86_ASKED = {"none": [], "novcpi": ["DE00h"], "de01": ["DE00h", "DE01h"],
             "de06": ["DE00h", "DE01h", "DE06h"], "move": ["DE00h", "DE01h", "DE06h"],
             "de0c": ["DE00h", "DE01h", "DE06h", "DE0Ch"]}


def v86_start(m, k):
    """record 0017, section 10.6 (task 15.6): from here on V86 mode, as under EMM386, JEMM386 or
    QEMM; the case's v86 says what answers INT 67h: "ok" a VCPI server, "n256" one whose
    DE01h fills the first megabyte's 256 entries alone, "fresh01" one refusing DE01h once when
    the table is taken again; "none" no INT 67h, "novcpi" an EMS driver with no VCPI, "de01",
    "de06" and "de0c" a server refusing that call, "move" INT 15h 87h refused in V86 mode: each
    of these at the first call, which must then answer drive 80h "not ready" with nothing kept
    and the image not called, after which the server is mended and the next call asks again;
    "freshdead" one refusing DE01h for good once the table is kept: the next transfer "not
    ready", then a call in real mode by the raw switch with the table of real mode put back,
    then the server mended. Then every INT 13h check of int13_checks runs in V86 mode."""
    bad = []
    c = m.c
    s = Ctx.syms
    c.msw = 1
    kind = k.v86
    m.vcpi = kind
    if kind != "none":
        struct.pack_into("<HH", c.mem, 0x67 * 4, 0x67 * 4, 0xF000)
        c.traps[(0xF000, 0x67 * 4)] = m.int67
    m.raws, m.vlog, m.v86moves, m.rmoves = 0, [], [], []
    cbase = m.dw(m.lin + s["pd_phys"])
    if kind == "freshdead":
        struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0x2000, 3)
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        if cf or m.rd(0x20000, 512) != m.usb.get(3):
            bad.append("V86 mode, freshdead: the first read CF %d" % cf)
        n0 = len(m.calls)
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        st = (c.mem[m.lin + s["vcpi_st"]], c.mem[m.lin + s["pd_srv"]])
        if not cf or (r[AX] >> 8) & 0xFF != 0xAA or len(m.calls) != n0 or st != (0, 1):
            bad.append("V86 mode, freshdead: the second read CF %d AH %02X, the image called %r, state %r" % (
                cf, (r[AX] >> 8) & 0xFF, m.calls[n0:], st))
        # real mode: the table of real mode put back before the raw switch (question 932)
        c.msw = 0
        m.vlog, raws0 = [], m.raws
        struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0x2000, 4)
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        if cf or m.rd(0x20000, 512) != m.usb.get(4) or m.raws == raws0 or m.vlog or \
                m.rmoves != [(cbase, 4)] or m.dw(cbase) != cbase + 0x1007:
            bad.append("V86 mode, freshdead, then real mode: CF %d, raw %d, asked %r, moves %r, PDE %08X" % (
                cf, m.raws - raws0, m.vlog, m.rmoves, m.dw(cbase)))
        c.msw = 1
        m.vcpi = "ok"
        m.raws, m.vlog, m.v86moves, m.rmoves = 0, [], [], []
    elif kind not in ("ok", "n256", "fresh01"):
        n0 = len(m.calls)
        struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0x2000, 0)
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        if not cf or (r[AX] >> 8) & 0xFF != 0xAA or len(m.calls) != n0 or m.raws:
            bad.append("V86 mode, %s: 80h read CF %d AH %02X, the image called %r, %d raw switches" % (
                kind, cf, (r[AX] >> 8) & 0xFF, m.calls[n0:], m.raws))
        if m.vlog != V86_ASKED[kind]:
            bad.append("V86 mode, %s: the server asked %r" % (kind, m.vlog))
        kept = c.mem[m.lin + s["vcpi_st"]]
        pde = m.dw(cbase)
        if kept != 0 or pde != (VPT_PHYS | 7 if kind == "de0c" else cbase + 0x1007):
            bad.append("V86 mode, %s: kept %d, the page directory's first entry %08X" % (kind, kept, pde))
        if kind == "none":
            struct.pack_into("<HH", c.mem, 0x67 * 4, 0x67 * 4, 0xF000)
            c.traps[(0xF000, 0x67 * 4)] = m.int67
        m.vcpi = "ok"
        m.vlog, m.v86moves = [], []
    m.v86calls = len(m.calls)
    return bad


def ems_checks(m, k):
    """question 935: the EMS page frame mapped afresh before each of 42h, 43h, 02h and 03h; each
    transfer through E000:0000 must reach the pages mapped now and not those of before"""
    bad = []
    c = m.c
    for n, fn in enumerate((0x42, 0x43, 0x02, 0x03)):
        old = m.vphys(0xE0)
        m.vgen += 1
        new = m.vphys(0xE0)
        lba = 40 + n
        mark_old, mark_new = boottest.blob(512, 300 + n), boottest.blob(512, 400 + n)
        m.wr(old, mark_old)
        m.wr(new, mark_new)
        n0 = len(m.vlog)
        if fn in (0x42, 0x43):
            struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0xE000, lba)
            r, es, cf = m.call13({AX: fn << 8, DX: 0x80, SI: BUF})
        else:
            # CHS: cylinder 0, head 0, sector lba + 1
            r, es, cf = m.call13({AX: (fn << 8) | 1, CX: lba + 1, DX: 0x80, BX: 0}, es=0xE000)
        if fn in (0x42, 0x02):
            ok = m.rd(new, 512) == m.usb.get(lba) and m.rd(old, 512) == mark_old
        else:
            ok = m.usb.get(lba) == mark_new
        if cf or not ok or m.vlog[n0:n0 + 1] != ["DE01h"]:
            bad.append("V86 mode, %02Xh through the page frame mapped afresh: CF %d, data %s, asked %r" % (
                fn, cf, "right" if ok else "wrong", m.vlog[n0:n0 + 2]))
    return bad


def v86_end(m, k):
    """after int13_checks in V86 mode: the server asked once, its table taken again at each
    transfer, page table 0 written into the page directory once, every call of the image made
    through DE0Ch and none by the raw switch; the EMS page frame's transfers; then real mode
    again: the table of real mode put back and the raw switch; then V86 mode again: the server
    asked afresh (question 932)"""
    bad = []
    c = m.c
    s = Ctx.syms
    cbase = m.dw(m.lin + s["pd_phys"])
    setup = [x for x in m.vlog if x != "DE0Ch"]
    want = {"fresh01": ["DE00h", "DE01h", "DE06h", "DE01h", "DE00h", "DE01h", "DE06h"]}.get(
        k.v86, ["DE00h", "DE01h", "DE06h"])
    # then DE01h again at each transfer (question 935)
    if setup[:len(want)] != want or len(setup) == len(want) or set(setup[len(want):]) != {"DE01h"}:
        bad.append("V86 mode: the server asked %r" % setup)
    if m.v86moves != [(cbase, 4)] * (2 if k.v86 == "fresh01" else 1) or m.rmoves:
        bad.append("V86 mode: INT 15h 87h %r, in real mode %r" % (m.v86moves, m.rmoves))
    sw = m.vlog.count("DE0Ch")
    if m.raws or not sw or sw != len(m.calls) - m.v86calls:
        bad.append("V86 mode: %d switches through the server, %d raw, %d calls of the image" % (
            sw, m.raws, len(m.calls) - m.v86calls))
    if k.hand in (None, "ok"):
        bad += ems_checks(m, k)
        # real mode again (question 932)
        c.msw = 0
        m.vlog = []
        struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0x2000, 7)
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        st = (c.mem[m.lin + s["vcpi_st"]], c.mem[m.lin + s["pd_srv"]])
        if cf or m.rd(0x20000, 512) != m.usb.get(7) or not m.raws or m.vlog or \
                m.rmoves != [(cbase, 4)] or m.dw(cbase) != cbase + 0x1007 or st != (0, 0):
            bad.append("real mode again: CF %d, %d raw switches, asked %r, moves %r, PDE %08X, state %r" % (
                cf, m.raws, m.vlog, m.rmoves, m.dw(cbase), st))
        # V86 mode again: asked afresh, the page directory written again
        c.msw = 1
        m.vlog, m.v86moves = [], []
        struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0x2000, 9)
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        if cf or m.rd(0x20000, 512) != m.usb.get(9) or [x for x in m.vlog if x != "DE0Ch"] != \
                ["DE00h", "DE01h", "DE06h"] or m.v86moves != [(cbase, 4)] or m.dw(cbase) != VPT_PHYS | 7:
            bad.append("V86 mode again: CF %d, asked %r, moves %r, PDE %08X" % (cf, m.vlog, m.v86moves, m.dw(cbase)))
    return bad


def int13_checks(m, k):
    """step 4 (record 0017, section 10.4): INT 13h through the loader's vector, drive 80h the USB
    disk (its geometry by WINUSB's disk_geom over its first sector: SERVED),
    the BIOS's hard disks one number up; then step 5's hand-over where the case asks"""
    bad = []
    c = m.c
    heads, spt = SERVED[k.kore.sec0]
    cyls = min(USB_SECS // (heads * spt), 1024)
    r, es, cf = m.call13({AX: 0x0800, DX: 0x80})
    wcx = (((cyls - 1) & 0xFF) << 8) | (((cyls - 1) >> 2) & 0xC0) | spt
    if cf or r[AX] & 0xFFFF or r[CX] & 0xFFFF != wcx or r[DX] & 0xFFFF != ((heads - 1) << 8) | (len(numbering(m, k)) + 1):
        bad.append("80h 08h: CF %d AX %04X CX %04X DX %04X" % (cf, r[AX] & 0xFFFF, r[CX] & 0xFFFF,
                                                             r[DX] & 0xFFFF))
    r, es, cf = m.call13({AX: 0x1500, DX: 0x80})
    if cf or (r[AX] >> 8) & 0xFF != 3 or ((r[CX] & 0xFFFF) << 16 | (r[DX] & 0xFFFF)) != USB_SECS:
        bad.append("80h 15h: CF %d AX %04X CX:DX %04X:%04X" % (cf, r[AX] & 0xFFFF, r[CX] & 0xFFFF,
                                                             r[DX] & 0xFFFF))
    r, es, cf = m.call13({AX: 0x4100, BX: 0x55AA, DX: 0x80})
    if cf or (r[AX] >> 8) & 0xFF != 0x21 or r[BX] & 0xFFFF != 0xAA55 or r[CX] & 0xFFFF != 1:
        bad.append("80h 41h: CF %d AX %04X BX %04X CX %04X" % (cf, r[AX] & 0xFFFF, r[BX] & 0xFFFF,
                                                             r[CX] & 0xFFFF))
    struct.pack_into("<H", c.mem, BUF, 30)
    r, es, cf = m.call13({AX: 0x4800, DX: 0x80, SI: BUF})
    got = struct.unpack_from("<HHIIIQH", c.mem, BUF)
    if cf or got != (26, 0, cyls, heads, spt, USB_SECS, 512):
        bad.append("80h 48h: CF %d %r" % (cf, got))
    struct.pack_into("<H", c.mem, BUF, 20)
    r, es, cf = m.call13({AX: 0x4800, DX: 0x80, SI: BUF})
    if not cf or (r[AX] >> 8) & 0xFF != 0x01:
        bad.append("80h 48h with 20 bytes: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
    # CHS: cylinder 0, head 3, sector 7, three sectors: LBA 195 on with 63 sectors a track
    r, es, cf = m.call13({AX: 0x0203, CX: 0x0007, DX: 0x0380, BX: 0}, es=0x1000)
    if cf or r[AX] & 0xFFFF != 3 or m.rd(0x10000, 1536) != b"".join(m.usb.get(3 * spt + 6 + i) for i in range(3)):
        bad.append("80h 02h: CF %d AX %04X, or not the sectors" % (cf, r[AX] & 0xFFFF))
    # by EDD, 200 sectors from LBA 5: two requests, of 127 and 73
    struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 200, 0, 0x2000, 5)
    n0 = len(m.reqs)
    r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
    cnt = struct.unpack_from("<H", c.mem, BUF + 2)[0]
    if cf or cnt != 200 or m.rd(0x20000, 200 * 512) != b"".join(m.usb.get(5 + i) for i in range(200)):
        bad.append("80h 42h of 200: CF %d count %d, or not the sectors" % (cf, cnt))
    if m.reqs[n0:] != [(127, False), (73, False)]:
        bad.append("80h 42h of 200: the requests %r" % (m.reqs[n0:],))
    # by EDD, a write of 2 sectors at LBA 300; by CHS, one at sector 10 (LBA 9)
    data = boottest.blob(1024, 77)
    m.wr(0x30000, data)
    struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 2, 0, 0x3000, 300)
    r, es, cf = m.call13({AX: 0x4300, DX: 0x80, SI: BUF})
    if cf or m.usb.get(300) + m.usb.get(301) != data or m.reqs[-1:] != [(2, True)]:
        bad.append("80h 43h: CF %d, or not written" % cf)
    r, es, cf = m.call13({AX: 0x0301, CX: 0x000A, DX: 0x0080, BX: 0x200}, es=0x3000)
    if cf or r[AX] & 0xFF != 1 or m.usb.get(9) != data[512:]:
        bad.append("80h 03h: CF %d AX %04X, or not written" % (cf, r[AX] & 0xFFFF))
    # past the disk's end: 04h, and the status function says it
    struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 2, 0, 0x2000, USB_SECS - 1)
    r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
    r2, es, cf2 = m.call13({AX: 0x0100, DX: 0x80})
    if not cf or (r[AX] >> 8) & 0xFF != 0x04 or not cf2 or (r2[AX] >> 8) & 0xFF != 0x04:
        bad.append("80h past its end: CF %d AH %02X; then 01h CF %d AH %02X" % (
            cf, (r[AX] >> 8) & 0xFF, cf2, (r2[AX] >> 8) & 0xFF))
    # record 0051, section 4.4: a head or a sector past the geometry is refused, no other place
    # of the disk served; the last head and sector are
    for fn in (0x0201, 0x0301):
        n0 = len(m.reqs)
        r, es, cf = m.call13({AX: fn, CX: 0, DX: heads << 8 | 0x80, BX: 0}, es=0x1000)
        if not cf or (r[AX] >> 8) & 0xFF != 0x04 or len(m.reqs) != n0:
            bad.append("80h %04X sector 0 of a head past the last: CF %d AH %02X" % (fn, cf, (r[AX] >> 8) & 0xFF))
        for head, sec in ((heads, 1), (255, 1), (0, spt + 1), (0, 63)):
            if head >= heads or spt < sec < 64:
                r, es, cf = m.call13({AX: fn, CX: sec, DX: head << 8 | 0x80, BX: 0}, es=0x1000)
                if not cf or (r[AX] >> 8) & 0xFF != 0x01 or len(m.reqs) != n0:
                    bad.append("80h %04X head %d sector %d: CF %d AH %02X, %d requests" % (
                        fn, head, sec, cf, (r[AX] >> 8) & 0xFF, len(m.reqs) - n0))
    for i in (0, 1, 2):         # each its own bytes, so that one sector is not another
        m.usb.put(2 * heads * spt - 2 + i, boottest.blob(512, 700 + i))
    r, es, cf = m.call13({AX: 0x0201, CX: 0x0100 | spt, DX: (heads - 1) << 8 | 0x80, BX: 0}, es=0x1000)
    if cf or m.rd(0x10000, 512) != m.usb.get(2 * heads * spt - 1):
        bad.append("80h 02h of cylinder 1's last sector: CF %d, or another sector" % cf)
    if not k.v86:
        bad += a20_checks(m)
    r, es, cf = m.call13({AX: 0x0D00, DX: 0x80})
    r2, es, cf2 = m.call13({AX: 0x9900, DX: 0x80})
    if cf or r[AX] & 0xFF00 or not cf2 or (r2[AX] >> 8) & 0xFF != 0x01:
        bad.append("80h 0Dh CF %d; 99h CF %d AH %02X" % (cf, cf2, (r2[AX] >> 8) & 0xFF))
    bad += moved_checks(m, k)
    if k.hand:
        bad += hand_checks(m, k)
    return bad


def a20_checks(m):
    """record 0051, section 4.8: a buffer at or across 1 MB, with A20 on and off"""
    bad = []
    c = m.c
    low = bytes(c.mem[0:0x400])
    for on in (True, False):
        # the segment, the offset, the sectors, the linear address served with A20 on, and off
        for seg, off, n, lin, wrapped in ((0xFFFF, 0x0210, 1, 0x100200, 0x200), (0xFFE0, 0, 2, 0xFFE00, None),
                                          (0xFFFF, 0xFE00, 1, 0x10FDF0, 0xFDF0), (0xFFFF, 0xFE01, 1, None, 0xFDF1),
                                          (0xFFE0, 0, 1, 0xFFE00, 0xFFE00)):
            at = lin if on else wrapped
            for wr in (False, True):
                if wr is False and at == 0x200:
                    continue                    # the vectors: read below, by another sector's bytes
                name = "80h, A20 %s, %s at %04X:%04X, %d" % ("on" if on else "off", "write" if wr else "read", seg, off, n)
                keep = m.rd(at, 512) if at is not None and at < 0x10000 else None
                data = boottest.blob(512 * n, 900 + seg % 7 + off % 11)
                if at is not None:
                    for i in range(n):
                        m.wr(at + 512 * i, data[512 * i:512 * i + 512] if wr else bytes(512))
                if on:
                    c.mem.extend(b"\x5a" * 0x10000)
                    c.a20 = True
                n0 = len(m.reqs)
                struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, n, off, seg, 310)
                r, es, cf = m.call13({AX: 0x4300 if wr else 0x4200, DX: 0x80, SI: BUF})
                cnt = struct.unpack_from("<H", c.mem, BUF + 2)[0]
                if on:
                    c.a20 = False
                    del c.mem[MB:]
                if at is None:
                    if not cf or (r[AX] >> 8) & 0xFF != 0x09 or cnt or len(m.reqs) != n0:
                        bad.append("%s: not refused 09h: CF %d AX %04X, %d" % (name, cf, r[AX] & 0xFFFF, cnt))
                    continue
                want = b"".join(m.usb.get(310 + i) for i in range(n))
                got = data if wr else b"".join(m.rd(at + 512 * i, 512) for i in range(n))
                if cf or cnt != n or got != want:
                    bad.append("%s: CF %d AX %04X, %d, or not the caller's bytes" % (name, cf, r[AX] & 0xFFFF, cnt))
                if keep is not None:
                    m.wr(at, keep)
    if bytes(c.mem[0:0x400]) != low:
        bad.append("80h: the vectors written over")
    return bad


def numbering(m, k):
    """section 10.4.1: the BIOS's number of drive 81h + j, 0 for "not ready", from the outcome the
    case gives each of the first eight BIOS disks; a disk taken out has none"""
    n = min(m.nhd, 8)
    to = (k.kore.to + "k" * 8)[:n]
    return [0 if to[i] == "n" else 0x80 + i for i in range(n) if to[i] != "o"]


def bios_checks(m, k):
    """section 10.4.1: the BIOS's hard disks the loader read and handed the image: the first eight
    40:75h counts, each with its count (48h), the product of its geometry (08h), its EDD 3.0
    path (48h with 66 bytes, its size word 0 where refused), sector 0 by CHS (three tries) and,
    where read, sector 63, which the model names after it"""
    want = []
    for i in range(min(m.nhd, 8)):
        b = m.bios.get(0x80 + i)
        if b is None:
            want.append((i, 0, 0, None, 0, 0, bytes(68)))
            continue
        d = b.d
        e30 = edd48(d, 30)
        e66 = edd48(d, 66) if e30 is not None else None
        edd = (e66 + bytes(68))[:68] if e66 is not None else bytes(68)
        secs = d.total if e30 is not None else 0
        chs = (d.total // (d.heads * d.spt)) * d.heads * d.spt
        f = m.fail0[d.drive].get(0, 0)
        if f == -1 or f >= 3:
            want.append((i, 0, 0, None, secs, chs, edd))
            continue
        want.append((i, 0, 1, d.get(0), secs, chs, edd))
        want.append((i, 63, 1, d.get(63), secs, chs, edd))
    if m.biosin != want:
        got = [(g[0], g[1], g[2], g[3] is not None and g[3][:4].hex(), g[4], g[5], g[6][:2].hex())
               for g in m.biosin]
        exp = [(g[0], g[1], g[2], g[3] is not None and g[3][:4].hex(), g[4], g[5], g[6][:2].hex())
               for g in want]
        path = any(g != w and g[:6] == w[:6] for g, w in zip(m.biosin, want))
        return ["the BIOS's disks read %r, not %r%s" % (got[:10], exp[:10], ", a path differs" if path else "")]
    return []


def moved_checks(m, k):
    """section 10.4.1 (questions 789, 799 and 800): drive 81h + j to the BIOS under its own number
    (numbering), its answers back with the caller's number (08h's count of those numbered and
    the USB disk, 15h's DX the BIOS's), or "not ready" with the BIOS not called; the numbers past
    them up to the BIOS's own count answered as no disk, the BIOS not called; a number past them
    and a floppy's pass unchanged"""
    bad = []
    dmap = numbering(m, k)
    nk = len(dmap)
    for j, b in enumerate(dmap):
        num = 0x81 + j
        m.events13 = []
        r, es, cf = m.call13({AX: 0x0201, CX: 0x0001, DX: num, BX: 0}, es=0x1000)
        if b == 0:
            if not cf or (r[AX] >> 8) & 0xFF != 0xAA or r[DX] & 0xFF != num or m.events13:
                bad.append("%02Xh, not ready: CF %d AH %02X DL %02X, the BIOS called %r" % (
                    num, cf, (r[AX] >> 8) & 0xFF, r[DX] & 0xFF, m.events13))
            continue
        d = m.bios.get(b)
        dead = m.fail0.get(b, {}).get(0) == -1      # its sector 0 never read: the BIOS's error back
        if m.events13 != [(2, b)] or r[DX] & 0xFF != num or (
                d is not None and not dead and (cf or m.rd(0x10000, 512) != d.d.get(0))) or (
                dead and (not cf or (r[AX] >> 8) & 0xFF != 0x80)):
            bad.append("%02Xh 02h: CF %d DL %02X, the BIOS called %r, not %02Xh" % (
                num, cf, r[DX] & 0xFF, m.events13, b))
        if d is None:
            continue
        for bda in (False, True):
            m.bda08 = bda
            r, es, cf = m.call13({AX: 0x0800, DX: num})
            if cf or r[DX] & 0xFF != nk + 1 or (r[DX] >> 8) & 0xFF != d.d.heads - 1:
                bad.append("%02Xh 08h%s: CF %d DX %04X" % (num, ", the BIOS counting from 40:75h" if bda else "",
                                                          cf, r[DX] & 0xFFFF))
        m.bda08 = False
        r, es, cf = m.call13({AX: 0x1500, DX: num})
        if cf or (r[AX] >> 8) & 0xFF != 3 or ((r[CX] & 0xFFFF) << 16 | (r[DX] & 0xFFFF)) != d.d.total:
            bad.append("%02Xh 15h: CF %d CX:DX %04X:%04X" % (num, cf, r[CX] & 0xFFFF, r[DX] & 0xFFFF))
    for num in range(0x81 + nk, 0x81 + m.nhd):
        m.events13 = []
        r, es, cf = m.call13({AX: 0x0201, CX: 0x0001, DX: num, BX: 0}, es=0x1000)
        if not cf or (r[AX] >> 8) & 0xFF != 0x01 or r[DX] & 0xFF != num or m.events13:
            bad.append("%02Xh, no disk: CF %d AH %02X DL %02X, the BIOS called %r" % (
                num, cf, (r[AX] >> 8) & 0xFF, r[DX] & 0xFF, m.events13))
    past = 0x81 + max(m.nhd, nk)
    m.events13 = []
    r, es, cf = m.call13({AX: 0x0201, CX: 0x0001, DX: past, BX: 0}, es=0x1000)
    if not cf or r[DX] & 0xFF != past or m.events13 != [(2, past)]:
        bad.append("%02Xh, past the BIOS's: CF %d DL %02X, the BIOS called %r" % (past, cf, r[DX] & 0xFF,
                                                                                m.events13))
    m.events13 = []
    r, es, cf = m.call13({AX: 0x0201, CX: 0x0001, DX: 0x0000, BX: 0}, es=0x1000)
    if cf or m.events13 != [(2, 0)] or m.rd(0x10000, 512) != m.disk.get(0):
        bad.append("the floppy 00h: CF %d, the BIOS called %r" % (cf, m.events13))
    m.events = [e for e in m.events if not e.startswith("int13 ")]
    return bad


def hand_checks(m, k):
    """step 5 (record 0017, section 10.5; question 787): INT 13h AH F7h, DL 80h, EBX 'RDCU'"""
    bad = []
    c = m.c
    hand = m.lin + Ctx.syms["hand"]
    r, es, cf = m.call13({AX: HAND_AH << 8, BX: HAND_SIG, DX: 0x80})
    if cf or r[BX] != HAND_ANS or r[CX] & 0xFFFF != 1 or r[AX] & 0xFF != 1 or \
            (es << 4) + (r[DI] & 0xFFFF) != hand or m.dw(hand) != HAND_MAGIC:
        bad.append("asked: CF %d EBX %08X CX %04X AL %02X ES:DI %04X:%04X" % (
            cf, r[BX], r[CX] & 0xFFFF, r[AX] & 0xFF, es, r[DI] & 0xFFFF))
    r, es, cf = m.call13({AX: HAND_AH << 8, BX: 0x12345678, DX: 0x80})
    if not cf or (r[AX] >> 8) & 0xFF != 0x01 or r[BX] != 0x12345678:
        bad.append("another signature: CF %d AH %02X EBX %08X" % (cf, (r[AX] >> 8) & 0xFF, r[BX]))
    r, es, cf = m.call13({AX: (HAND_AH << 8) | 7, BX: HAND_SIG, DX: 0x80})
    if not cf or (r[AX] >> 8) & 0xFF != 0x01 or r[BX] != HAND_ANS:
        bad.append("function 7: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
    r, es, cf = m.call13({AX: (HAND_AH << 8) | 2, BX: HAND_SIG, DX: 0x80})
    if not cf or (r[AX] >> 8) & 0xFF != 0x01 or "start" in m.calls:
        bad.append("a start while serving: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
    # the stop: the image's stop back to back, its list in the block
    n0 = len(m.calls)
    r, es, cf = m.call13({AX: (HAND_AH << 8) | 1, BX: HAND_SIG, DX: 0x80})
    said = k.kore.stop == "ok"
    want = ["stop"] * (2 if said else 182)
    if cf or r[BX] != HAND_ANS or r[AX] & 0xFF != (0 if said else 1) or m.calls[n0:] != want:
        bad.append("the stop: CF %d AL %02X, the image called %d times" % (cf, r[AX] & 0xFF, len(m.calls) - n0))
    if said:
        n_out = m.dw(hand + 40)
        out = list(struct.unpack("<16H", m.rd(hand + 44, 32)))[:n_out]
        if out != k.kore.out:
            bad.append("the out list %r, not %r" % (out, k.kore.out))
    n0 = len(m.calls)
    r, es, cf = m.call13({AX: (HAND_AH << 8) | 1, BX: HAND_SIG, DX: 0x80})
    if cf or r[AX] & 0xFF != 0 or len(m.calls) != n0:
        bad.append("a second stop: CF %d AL %02X, the image called" % (cf, r[AX] & 0xFF))
    struct.pack_into("<BBHHHQ", c.mem, BUF, 16, 0, 1, 0, 0x2000, 0)
    nr = len(m.reqs)
    r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
    if not cf or (r[AX] >> 8) & 0xFF != 0xAA or len(m.reqs) != nr:
        bad.append("80h after the stop: CF %d AH %02X, requests %d" % (cf, (r[AX] >> 8) & 0xFF, len(m.reqs) - nr))
    r, es, cf = m.call13({AX: 0x0800, DX: 0x80})
    if not cf or (r[AX] >> 8) & 0xFF != 0xAA:
        bad.append("80h 08h after the stop: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
    bad += ["after the stop: " + b for b in moved_checks(m, k)]
    if k.hand == "never":
        return bad
    # the start again, with RDCUDOS.SYS's list in the block: its own and the loader's
    given = [0x0010] + k.kore.out
    m.wr(hand + 4, struct.pack("<I16H", len(given), *(given + [0] * (16 - len(given)))))
    n0 = len(m.calls)
    r, es, cf = m.call13({AX: (HAND_AH << 8) | 2, BX: HAND_SIG, DX: 0x80})
    calls = m.calls[n0:]
    if m.got_in != given:
        bad.append("the image's start read %r, not %r" % (m.got_in, given))
    if calls[:1] != ["start"]:
        bad.append("the start's calls %r" % calls[:6])
    if k.hand == "lost":
        hooks = calls.count("hook")
        if not cf or (r[AX] >> 8) & 0xFF != 0xAA or hooks != (k.wait + 30) * 18:
            bad.append("not back: CF %d AH %02X after %d calls" % (cf, (r[AX] >> 8) & 0xFF, hooks))
        r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
        if not cf or (r[AX] >> 8) & 0xFF != 0xAA:
            bad.append("80h after it: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
        r, es, cf = m.call13({AX: (HAND_AH << 8) | 2, BX: HAND_SIG, DX: 0x80})
        if not cf or (r[AX] >> 8) & 0xFF != 0x01:
            bad.append("a second start: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
        r, es, cf = m.call13({AX: HAND_AH << 8, BX: HAND_SIG, DX: 0x80})
        if cf or r[AX] & 0xFF != 3:
            bad.append("asked after it: AL %02X" % (r[AX] & 0xFF))
        return bad + ["after it: " + b for b in moved_checks(m, k)]
    if cf or r[AX] & 0xFFFF or calls.count("hook") != k.kore.back:
        bad.append("the start again: CF %d AX %04X, %d calls of the timer" % (cf, r[AX] & 0xFFFF,
                                                                           calls.count("hook")))
    r, es, cf = m.call13({AX: 0x4200, DX: 0x80, SI: BUF})
    if cf or m.rd(0x20000, 512) != m.usb.get(0):
        bad.append("80h after the start again: CF %d AH %02X" % (cf, (r[AX] >> 8) & 0xFF))
    r, es, cf = m.call13({AX: HAND_AH << 8, BX: HAND_SIG, DX: 0x80})
    if cf or r[AX] & 0xFF != 1:
        bad.append("asked after the start again: AL %02X" % (r[AX] & 0xFF))
    return bad


def check_refused(m, k):
    bad = []
    c = m.c
    if k.expect not in m.text:
        bad.append("the line %r not shown (%r)" % (k.expect, m.text[-160:]))
    if m.events[-2:] != ["key", "int18"]:
        bad.append("events %r" % m.events)
    if k.after:
        # after the image has run: the memory hidden all the same (question 752)
        err, ex = model(k.mp, k.conv, k.total)
        if err:
            return bad + ["the model refuses it: %s" % err]
        bad += init_checks(m, k, ex)
        bad += hidden_checks(m, k, ex)
        return bad
    if k.untouched:
        # a file longer than its header says: nothing of it moved past the header's length
        err, ex = model(k.mp, k.conv, k.total)
        size = struct.unpack_from("<I", k.core, 8)[0] - LINK
        if not err and m.rd(ex["cbase"] + 0x4000 + size, 512) != bytes([0xA5]) * 512:
            bad.append("the block written past the header's length")
    if bytes(c.mem[0:0x400]) != m.ivt0:
        bad.append("the vectors changed")
    if struct.unpack_from("<H", c.mem, 0x413)[0] != m.conv:
        bad.append("40:13h changed")
    if m.calls not in ([], ["init"]):
        bad.append("the image called %r" % m.calls[:6])
    if (m.calls == ["init"]) != (k.kore.init == "fail"):
        bad.append("the image's init entry %s" % ("called" if m.calls else "not called"))
    past = [e for e in m.events if e.startswith("a read past the volume")]
    if past:
        bad.append("events %r" % past)
    return bad


def run_all(bs, image, verbose=True, witnesses=None, replay_crc=False):
    """Every case, or stop at the first rejection of an altered copy."""
    fails = checks = steps = 0
    crc_cache = {} if replay_crc else None
    checks_to_run = cases(image)
    if witnesses:
        # Neighboring copies often change the same loader path. Only the
        # order changes, so a surviving copy still has to pass every case.
        ranks = {label: i for i, label in enumerate(witnesses)}
        checks_to_run.sort(key=lambda case: ranks.get(case.label, len(ranks)))
    for k in checks_to_run:
        checks += 1
        m = k.make(bs)
        why = m.run(crc_cache)
        if why == "loaded":
            m.c.stops = {(0, 0x7C00): "started"}
            why = m.run(crc_cache)
        if k.expect == "start":
            bad = [] if why == "started" else ["ended %s, shown %r" % (why, m.text[-200:])]
            if not bad:
                bad = check_start(m, k, image)
        else:
            bad = check_refused(m, k)
            if why != "int18":
                bad.insert(0, "ended %s" % why)
        if bad:
            fails += 1
        steps = max(steps, m.c.steps)
        if verbose or (bad and verbose is not None):
            print("%s %s%s" % ("FAIL" if bad else "ok  ", k.label,
                               "".join("\n      " + b for b in bad)))
        if witnesses is not None and fails:
            if k.label in witnesses:
                witnesses.remove(k.label)
            witnesses.insert(0, k.label)
            del witnesses[8:]
            return fails
    # a second start with the first's resident part in place (question 724)
    # with INT 15h hooked, and with /NOHIDE, where only INT 13h is (nothing else holds the
    # memory then, so the second start is the one thing that keeps the first's)
    for label, want in (("", False), (" with /NOHIDE", True)):
        checks += 1
        k = next(c for c in cases(image) if c.expect == "start" and
                 (not want or c.label == "RDCUBOOT.CFG: /NOHIDE"))
        m = k.make(bs)
        why = m.run(crc_cache)
        bad = []
        if why != "started":
            bad.append("the first start ended %s" % why)
        else:
            c = m.c
            c.mem[0x8000:0x8000 + len(image)] = image
            c.mem[0x7C00:0x7E00] = m.disk.get(0)
            c.s = [0, 0x0800, 0, 0, 0, 0]
            c.ip = 0
            c.put(DX, 8, 0)
            c.put(SP, 16, 0x7C00)
            ivt = bytes(c.mem[0:0x400])
            low = struct.unpack_from("<H", c.mem, 0x413)[0]
            m.text = ""
            m.events = []
            n = len(m.calls)
            why = m.run(crc_cache)
            if why != "int18" or "RDCUBOOT is already in memory" not in m.text:
                bad.append("the second start ended %s, shown %r" % (why, m.text[-160:]))
            if bytes(c.mem[0:0x400]) != ivt or struct.unpack_from("<H", c.mem, 0x413)[0] != low:
                bad.append("the second start changed the vectors or 40:13h")
            if len(m.calls) != n:
                bad.append("the second start called the image")
        if bad:
            fails += 1
        if verbose or (bad and verbose is not None):
            print("%s a second start, the first's resident part in place%s%s" % (
                "FAIL" if bad else "ok  ", label, "".join("\n      " + b for b in bad)))
    if verbose is not None:
        print("ldrtest: %d checks, %d failed; at most %d instructions in a case" % (
            checks, fails, steps))
    return fails


# ---------------------------------------------------------------- the altered copies
ALTER = [
    ("        cmp dword [bx+52], RDCU_PARAMS_MAGIC\n        jne .bad1\n", "",
     "loader accepts an image with the old parameter mark"),
    ("        call selfchk", "        clc", "question 723: the self-check not made"),
    ("        xor eax, 0EDB88320h", "        xor eax, 0EDB88321h", "the CRC-32's polynomial"),
    ("        repe cmpsb\n        je .twice", "        repe cmpsb\n        nop",
     "question 724: a second start not refused"),
    ("        mov bx, 13h*4+2\n        jne .seen", "        mov bx, 13h*4+2\n        nop",
     "question 724: a second start with /NOHIDE not refused (INT 13h not looked at)"),
    ("        jae .many ", "        jae .end ", "B17 undone: the map's rest dropped"),
    ("        cmp ax, MAXE - 4", "        cmp ax, MAXE", "B17: no room left for the splits"),
    ("        jne .nomap", "        mov word [e820n], 0", "B16 undone: E801h used, E820h passed on"),
    ("        call ext_join ", "        nop\n        nop\n        nop ", "B15: the parts not joined"),
    ("        jnz .top", "        jnz .x", "B15: an end past 4 GB taken as its low half"),
    ("        jnc .lo\n", "        jmp .lo\n", "B15: E801h's sum wrapped"),
    ("        jnc .k88", "        jmp .k88", "B16: a failed 88h's AX taken"),
    ("        jbe .n                          ; an empty entry",
     "        jb .n                           ; an empty entry", "B15: an empty part joined"),
    ("        call e820_dup                   ; [base, hs) stays usable here\n        jc .x\n",
     "        jmp .mid\n        jc .x\n", "B15: the part below hs not kept"),
    ("        jnz .ov", "        jnz .n", "B15: an entry past 4 GB not split"),
    ("        sbb edx, 0\n        mov [si+28], eax", "        mov [si+28], eax",
     "B15: the part past he of 32 bits"),
    ("        mov dword [si+16], 2", "        mov dword [si+16], 1", "the overlap left usable"),
    (".m1d:   cmp dx, [cs:new801bx]\n        jbe .ok\n        mov dx, [cs:new801bx]\n",
     ".m1d:\n", "B18 undone: DX not lowered"),
    ("        cmp ax, 0E881h ", "        cmp ax, 0E8FFh ", "B19: E881h passed on"),
    ("        cmp ah, 8Ah", "        cmp ah, 8Fh", "B19: 8Ah passed on"),
    ("        cmp ax, 0DA88h", "        cmp ax, 0DAFFh", "B19: DA88h passed on"),
    ("        mov si, msg_bpb\n        jc fatal", "        mov si, msg_bpb\n        nop\n        nop",
     "question 676: a BPB refused not said"),
    ("        cmp dword [bx+36], RDCU_NENT", "        cmp dword [bx+36], 5",
     "the image's number of entries"),
    ("        call rdcu_hdr_sane", "        clc\n        nop\n        nop", "rdculd.inc's check not made"),
    ("        mov si, msg_kept\n", "        mov si, msg_split\n", "the block's line"),
    ("        and edx, 0FFFF0000h", "        and edx, 0FFFFF000h", "the block not 64 KB aligned"),
    ("        add eax, CORE_POOL\n        add eax, 1000h",
     "        add eax, CORE_POOL / 2\n        add eax, 1000h", "the pool not counted"),
    ("        add eax, 1000h                  ; the core window's second page table, after the pool",
     "        nop", "the second page table not counted in the block"),
    # step 3 (record 0017, section 10.3)
    ("        jne .ver\n", "        nop\n", "question 750: the contract's version not checked"),
    ("        jne .mode\n", "        nop\n", "question 750: mode 2 not asked of the image"),
    ("        and eax, 0FFFF0000h | (1 << RDCU_MODE_BOOT)", "        and eax, 1 << RDCU_MODE_BOOT\n"
     "        or eax, RDCU_HDR_MODES", "question 750: the mark of the modes' word not checked"),
    ("        ja .big\n", "        nop\n", "the core window not checked"),
    ("        cmp eax, [filesize]\n        ja .bad\n", "        cmp eax, [filesize]\n        nop\n",
     "record 0002, section 4.38: a file longer than its header taken"),
    ("        jne .bad\n        ; bss and stack: zeros", "        nop\n        ; bss and stack: zeros",
     "record 0002, section 4.38: a file shorter than its header taken"),
    (".z:     cmp edi, edx\n        jae .zd", ".z:     jmp .zd\n        jae .zd", "the BSS not zeroed"),
    ("        add eax, 1000h\n        loop .i", "        add eax, 2000h\n        loop .i",
     "page table 0 not 1:1"),
    ("        or eax, 3\n        mov edx, [coresize]", "        or eax, 7\n        mov edx, [coresize]",
     "the core window's pages open to ring 3"),
    ("        mov [es:768*4], eax", "        nop", "the register window's table not in the directory"),
    ("        mov [es:513*4], eax", "        nop", "the core window's second table not in the directory"),
    ("        add eax, 400000h + 3", "        add eax, 3", "the second table mapping the first 4 MB again"),
    ("        sub edx, 1024\n        jbe .w2d", "        sub edx, 1025\n        jbe .w2d",
     "the second table one page short"),
    ("        sub edx, 1024\n        jbe .w2d", "        sub edx, 1024\n        je .w2d",
     "a window under 4 MB taken as a full second table"),
    ("        add edi, CORE_POOL\n        call pt_out", "        add edi, CORE_POOL - 1000h\n        call pt_out",
     "the second table in the pool's last page"),
    ("p_mode          dd RDCU_MODE_BOOT", "p_mode          dd 1", "mode 1 given"),
    ("        add eax, [coresize]\n        mov [p_pool_phys], eax", "        mov [p_pool_phys], eax",
     "the pool's physical address"),
    ("        or dword [cfg_opts], OPT_NOROUTE\n", "", "/NOROUTE not passed in startup options"),
    ("        mov eax, [cfg_opts]\n        mov [p_opts], eax", "        mov eax, OPT_NOHID | OPT_NOKBC\n"
     "        mov [p_opts], eax", "RDCUBOOT.CFG's switches not given"),
    ("        movzx eax, byte [cfg_disk]", "        xor eax, eax", "/DISK:n not given"),
    ("        movzx eax, word [cfg_wait]\n        mov [p_boot_wait], eax",
     "        mov eax, 15\n        mov [p_boot_wait], eax", "/WAIT:s not given"),
    ("        rep movsd\n", "        nop\n", "the image's entries not taken"),
    ("        mov [cs:img_stack], eax", "        nop", "the image's stack not taken"),
    ("        mov byte [have_tsc], 1", "        nop", "question 751: the counter not taken from CPUID"),
    ("        jne .x\n        xor ax, ax\n        mov es, ax\n        cli",
     "        jmp .x\n        xor ax, ax\n        mov es, ax\n        cli", "question 421: INT 08h not hooked"),
    ("        mov [es:8*4], eax\n", "        nop\n", "INT 08h not given back"),
    (".stop:  call usb_stop", ".stop:  nop",
     "question 748: the controllers not stopped where no disk is served"),
    ("        test eax, RDCU_TR_BOOTED | RDCU_TR_NOUSB\n        jnz .done",
     "        jmp .done\n        jnz .done", "the boot loop ended at its first call"),
    ("        test eax, RDCU_TR_STOPPED | RDCU_TR_NOUSB\n        jnz .done",
     "        jmp .done\n        jnz .done", "the stop ended at its first call"),
    ("        xor si, si\n        call print\n        pop ds", "        xor si, si\n        nop\n        pop ds",
     "the image's lines not shown"),
    ("        je fatal\n        mov si, msg_nosig", "        nop\n        mov si, msg_nosig",
     "question 752: no disk not refused"),
    ("        mov word [es:15h*4], int15", "        nop", "the memory not hidden by INT 15h"),
    ("        call hide_mem                   ;", "        clc                             ;",
     "question 752: the memory not made ready to hide"),
    ("        cmp byte [cfg_nohide], 0", "        cmp byte [cfg_nohide], 1", "/NOHIDE turned round"),
    ("        mov byte [disk_ok], 1", "        nop", "the disk the image chose not seen"),
    ("        jae .a\n        mov eax, 1 ", "        jmp .a\n        mov eax, 1 ",
     "midnight's count back to 0 not seen"),
    ("        mov byte [pt_bad], 1", "        nop", "a page table not moved taken"),
    ("        mov si, msg_badfat\n", "        mov si, msg_ioerr\n",
     "B21, B22: a damaged FAT said as a read error"),
    # step 4 (record 0017, section 10.4)
    ("        jne .stop\n        mov eax, [hand_secs]", "        jmp .stop\n        mov eax, [hand_secs]",
     "step 4: the disk chosen never served"),
    ("        cmp word [mbrcache+510], 0AA55h\n        jne .bad", "        cmp word [mbrcache+510], 0AA55h\n        nop",
     "step 4: the start sector's signature not checked"),
    ("        mov [dsecs], eax", "        nop", "step 4: the disk's sectors not taken"),
    ("        add eax, i13rq\n        mov [p_req_i13_lin], eax", "        xor eax, eax\n        mov [p_req_i13_lin], eax",
     "step 4: no request block given"),
    ("        add eax, hand\n        mov [p_hand_lin], eax", "        xor eax, eax\n        mov [p_hand_lin], eax",
     "step 5: no hand-over block given"),
    ("        mov byte [serving], 1\n", "        nop\n", "step 4: the service not opened"),
    ("        mov al, [nkept]\n        inc al", "        mov al, [nkept]\n        nop",
     "section 10.4.1: 40:75h not counting the USB disk"),
    (".moved: mov dl, bl", ".moved: dec dl", "section 10.4.1: a kept disk's number one lower, as WINUSB"),
    (".mdl:   mov dl, [bp-2]", ".mdl:   nop",
     "question 789: the caller's number not given back"),
    ("        jnz .mdl\n        mov dl, [cs:nkept]\n        inc dl", "        jnz .mdl\n        nop\n        nop",
     "question 789: 08h's count of a moved disk"),
    ("        jnz .mdl\n        mov dl, [cs:nkept]\n        inc dl", "        jnz .mdl\n        inc dl\n        nop",
     "B23: 08h's count taken from the BIOS's DL"),
    ("        jnz .mdl\n        mov dl, [cs:nkept]\n        inc dl", "        jnz .mdl\n        mov dl, [cs:nbioshd]\n        inc dl",
     "section 10.4.1: 08h's count of a moved disk the BIOS's, not those numbered"),
    ("        cmp byte [bp-3], 15h            ; DX", "        cmp byte [bp-3], 14h            ; DX",
     "question 789: 15h's DX given the caller's"),
    ("        cmp bl, [cs:nkept]\n        jb .kept", "        cmp bl, [cs:nkept]\n        jbe .kept",
     "section 10.4.1: the first number past those kept taken as kept"),
    ("        cmp bl, [cs:nkept]\n        jb .kept", "        cmp bl, [cs:nbioshd]\n        jb .kept",
     "section 10.4.1: every number to the BIOS's count taken as kept"),
    ("        mov dl, [cs:nkept]\n        inc dl\n        mov [bp-16], dx", "        mov dl, [cs:nkept]\n        nop\n        mov [bp-16], dx",
     "step 4: 08h of 80h not counting the USB disk"),
    ("        mov dl, [cs:nkept]\n        inc dl\n        mov [bp-16], dx", "        mov dl, [cs:nbioshd]\n        inc dl\n        mov [bp-16], dx",
     "section 10.4.1: 08h of 80h counting the BIOS's disks, not those numbered"),
    ("        cmp eax, 127\n        jbe .n\n        mov eax, 127", "        cmp eax, 255\n        jbe .n\n        mov eax, 255",
     "step 4: a request of more than 127 sectors"),
    ("        cmp word [bx], 26\n        jb .inval", "        nop\n        nop", "step 4: 48h's short buffer written"),
    # record 0051, sections 4.4 and 4.8, and the geometry of 256 heads
    ("        cmp esi, ebx                    ; is, so that no call is served from another place of the\n        jae .inval",
     "        nop\n        nop", "a head past the geometry served from another place"),
    ("        cmp esi, ebx\n        ja .inval", "        nop\n        nop", "a sector past the track served from another place"),
    ("        cmp esi, ebx\n        ja .inval", "        cmp esi, ebx\n        jae .inval", "the track's last sector refused"),
    ("        cmp edx, 100000h\n        jbe .lp\n        cli", "        jmp .lp\n        cli",
     "a buffer past 1 MB not looked at with A20 off"),
    ("        jnc .on\n        sub edi, 100000h", "        jmp .on\n        sub edi, 100000h", "A20 taken as on"),
    ("        jnc .on\n        sub edi, 100000h", "        nop\n        sub edi, 100000h", "A20 taken as off"),
    ("        jc .far ", "        nop ", "a buffer over 1 MB served with A20 off"),
    (".on:    cmp edx, 10FFF0h\n        jbe .lp", ".on:    jmp .lp", "a buffer past FFFF:FFFF served"),
    (".on:    cmp edx, 10FFF0h\n        jbe .lp", ".on:    cmp edx, 10FFF0h\n        jb .lp", "a buffer that ends at FFFF:FFFF refused"),
    ("        cmp edi, 0FFFF0h\n        jb .low", "        jmp .low", "the high memory area cut to low memory"),
    ("        test cl, 3Fh\n        jz .badsec", "        nop\n        nop", "sector 0 not answered 04h"),
    ("        cmp bx, 255\n        ja .def", "        cmp bx, 256\n        ja .def", "a BPB of 256 heads taken as 0"),
    ("        or eax, 80000000h", "        nop", "step 4: a write asked as a read"),
    # step 5 (record 0017, section 10.5)
    ("        cmp ebx, RDCU_HAND_SIG\n        je hand13", "        cmp ebx, RDCU_HAND_SIG\n        jmp .ours",
     "question 787: the hand-over's call not answered"),
    ("        cmp ebx, RDCU_HAND_SIG\n        je hand13\n        jmp .ours", "        jmp hand13\n        jmp .ours",
     "question 787: the signature not checked"),
    ("        cmp byte [cs:serving], 1\n        jne .nested", "        cmp byte [cs:serving], 1\n        nop",
     "step 5: drive 80h served after the stop"),
    ("        call usb_stop\n        mov [bp-8], al", "        nop\n        mov [bp-8], al",
     "step 5: the stop not made"),
    ("        mov byte [cs:serving], 2", "        nop", "step 5: the stop not kept"),
    ("        cmp byte [cs:serving], 2\n        jne .no", "        cmp byte [cs:serving], 2\n        nop",
     "step 5: a start again while serving"),
    ("        mov ebx, RDCU_TA_START", "        mov ebx, RDCU_TA_HOOK", "step 5: the image's start not asked"),
    ("        call tick_past\n        jb .l\n.lost:", "        call tick_past\n        nop\n.lost:",
     "question 791: the start again not waited for"),
    (".lost:  mov byte [cs:serving], 3", ".lost:  mov byte [cs:serving], 2", "question 791: the lost disk asked again"),
    ("        mov word [bp-36], hand", "        mov word [bp-36], hand_in", "step 5: the block's address"),

    ("        je .say\n", "        nop\n        nop\n", "B21, B22: every read error said as a damaged FAT"),
    # section 10.4.1 (record 0017, section 6): the BIOS's hard disks read, then numbered
    ("        call bios_scan ", "        nop\n        nop\n        nop ", "question 797: the BIOS's disks not read"),
    ("        add eax, bios_in\n        mov [p_bios_lin], eax", "        xor eax, eax\n        mov [p_bios_lin], eax",
     "question 797: no bios_in given"),
    ("        cmp cx, BD_MAX\n        jbe .n\n", "        jmp .n\n        jbe .n\n", "section 6: more than eight disks read"),
    ("        mov [bi_lba], eax\n        jmp .sec", "        nop\n        jmp .next", "the sectors the image names not read"),
    ("        mov word [bi_edd], 66", "        mov word [bi_edd], 30", "the device path asked with 30 bytes"),
    ("        mov word [bi_edd], 0            ; refused", "        nop                             ; refused",
     "a refused path's size word left at 66"),
    ("        mov [bi_secs], eax\n        mov eax, [bd_eddbuf+20]", "        nop\n        mov eax, [bd_eddbuf+20]",
     "the BIOS's count not handed over"),
    ("        and eax, 3FFh\n        inc eax\n        mov [bd_cyls], eax", "        and eax, 3FFh\n        mov [bd_cyls], eax",
     "the cylinders one fewer"),
    ("        mov si, 3\n.try:", "        mov si, 1\n.try:", "question 801: one try"),
    (".ok:    mov dword [bi_ok], 1", ".ok:    nop", "a sector read not said"),
    ("        cmp al, RDCU_TO_OUT\n        je .n", "        cmp al, RDCU_TO_OUT\n        nop",
     "question 422: a disk taken out given a number"),
    ("        xor ah, ah\n.k:", "        nop\n.k:", "question 799: an ambiguous disk served by the BIOS"),
    ("        jb .nodisk", "        nop", "question 800: the numbers past those kept passed to the BIOS"),
    ("        mov ah, 01h\n        jmp .refuse", "        mov ah, 0AAh\n        jmp .refuse",
     "question 800: no disk answered \"not ready\""),
    ("        mov ah, 0AAh                    ; ambiguous", "        mov ah, 01h                     ; ambiguous",
     "question 799: an ambiguous disk answered as no disk"),
    # record 0017, section 7 (task 15.6): V86 mode under a VCPI server
    ("        jnz .v86\n        call pd_real", "        jnz .busy\n        call pd_real",
     "B6: every call refused in V86 mode, as WINUSB"),
    ("        jnz .v86\n        call pd_real", "        nop\n        call pd_real",
     "the raw switch made in V86 mode"),
    ("        and ax, 0FFFCh                  ; section 7", "        nop                             ; section 7",
     "the page not 4 KB aligned"),
    ("        sub ax, 4                       ; the page", "        sub ax, 0                       ; the page",
     "the page not kept below 40:13h"),
    ("        mov [vsw_eip], eax", "        nop", "the switch's entry not set"),
    ("        add eax, gdtr\n        mov [vsw_gdtr], eax", "        add eax, gdt\n        mov [vsw_gdtr], eax",
     "the switch given the GDT for its GDTR"),
    ("        mov [vsw_idtr], eax", "        nop", "the switch's IDTR not set"),
    ("        mov [vsw_cr3], eax", "        nop", "the switch's CR3 not set"),
    ("gdt:            times 9 dq 0", "gdt:            times 6 dq 0", "no room in the GDT for the server's descriptors"),
    ("        mov byte [cs:mode_vcpi], 1\n        and", "        nop\n        and", "the switch not marked as the server's"),
    ("        and byte [cs:gdt+SEL_TSS+5], 0FDh", "        nop", "the TSS left busy for the next switch"),
    ("        mov dword [cs:call_ret], -1\n        jmp common_ret\nvcpi_ret:",
     "        mov dword [cs:call_ret], 0\n        jmp common_ret\nvcpi_ret:", "a switch refused taken as made"),
    ("        mov eax, [cs:call_ret]\n        ret", "        mov eax, [cs:call_ret]\n        popf\n        ret",
     "the flags taken twice on the way back"),
    ("        cmp byte [cs:vcpi_st], 0\n        je .ask", "        cmp byte [cs:vcpi_st], 0\n        jmp .ask",
     "the server asked again at every call"),
    ("        mov byte [cs:vcpi_st], 1", "        nop", "the server's table not kept as taken"),
    ("        cmp dword [es:67h*4], 0\n        je .no", "        nop\n        nop", "INT 67h called with no vector"),
    ("        int 67h\n        test ah, ah\n        jnz .no\n        call vcpi_take",
     "        int 67h\n        test ah, ah\n        nop\n        call vcpi_take", "DE00h's refusal not seen"),
    ("        rep stosd\n        push cs", "        nop\n        push cs", "the page not cleared before DE01h"),
    ("        mov ax, 0DE01h\n        int 67h\n        test ah, ah\n        jnz .no",
     "        mov ax, 0DE01h\n        int 67h\n        test ah, ah\n        nop", "DE01h's refusal not seen"),
    ("        mov [cs:vcpi_pmentry], ebx", "        nop", "the server's entry not kept"),
    ("        and edx, 0FFFh\n        or edx, eax", "        and edx, 0FFFh\n        nop", "the HMA left as the server mapped it"),
    ("        mov [es:di], edx\n        add eax, 1000h", "        nop\n        add eax, 1000h", "the HMA not written"),
    ("        mov ax, 0DE06h\n        int 67h\n        test ah, ah\n        jnz .no",
     "        mov ax, 0DE06h\n        int 67h\n        test ah, ah\n        nop", "DE06h's refusal not seen"),
    ("        and edx, 0FFFFF000h\n        or edx, 7", "        movzx edx, word [cs:vpt_seg]\n        shl edx, 4\n        or edx, 7",
     "the page's linear address taken for its physical"),
    ("        or edx, 7\n        mov [cs:pde0], edx", "        or edx, 6\n        mov [cs:pde0], edx",
     "the page directory's first entry not present"),
    ("        call rmove\n        jc .no\n        mov byte [cs:pd_srv], 1",
     "        call rmove\n        nop\n        mov byte [cs:pd_srv], 1", "INT 15h 87h's refusal not seen"),
    ("        mov cx, 2\n        call rmove\n        jc .no\n        mov byte [cs:pd_srv], 1",
     "        mov cx, 1\n        call rmove\n        jc .no\n        mov byte [cs:pd_srv], 1", "half the entry written"),
    ("        call vcpi_fresh                 ; V86", "        nop                             ; V86",
     "question 935: the table not taken again at a transfer"),
    ("        test al, 1\n        pop ax\n        jz .x", "        test al, 1\n        pop ax\n        nop",
     "question 935: the table taken again in real mode"),
    ("        jnc .x\n        mov byte [cs:vcpi_st], 0", "        jnc .x\n        nop",
     "question 935: a refusal when the table is taken again not seen"),
    ("        mov ecx, 67h\n        mov dx, 0089h", "        mov ecx, 67h\n        mov dx, 0000h",
     "the TSS's descriptor not one"),
    ("        mov dx, 0C092h", "        mov dx, 0C09Ah", "the flat data segment made code"),
    ("        mov byte [cs:mode_vcpi], 0\n        mov byte [cs:vcpi_st], 0",
     "        mov byte [cs:mode_vcpi], 0\n        nop", "question 933: a switch refused keeps the table"),
    ("        call pd_real                    ;", "        clc                             ;",
     "question 932: the server's table left for real mode"),
    ("        jc .no\n        mov byte [cs:pd_srv], 1", "        jc .no\n        nop",
     "question 932: the page directory's entry not marked as the server's"),
    ("        mov byte [cs:pd_srv], 0\n        mov byte [cs:vcpi_st], 0",
     "        mov byte [cs:pd_srv], 0\n        nop", "question 932: the server's table kept after real mode"),
    ("        add eax, 1007h\n        mov [cs:pde0], eax", "        add eax, 1003h\n        mov [cs:pde0], eax",
     "question 932: the table of real mode put back not as it was"),
    ("        mov byte [cs:vcpi_st], 0\n        mov byte [cs:pd_ok], 1", "        mov byte [cs:vcpi_st], 0\n        nop",
     "question 932: the table put back answered as refused"),
]


def assemble(nasm, src, out, incs, defines=(), mapfile=None):
    cmd = [nasm, "-f", "bin", "-o", out]
    for i in incs:
        cmd += ["-I", i.rstrip("/\\") + os.sep]
    for d in defines:
        cmd.append("-D" + d)
    if mapfile:
        cmd += ["--before", "[map symbols %s]" % mapfile]
    cmd.append(src)
    work = os.path.dirname(os.path.abspath(out))
    p = altpar.run(cmd, cwd=work,
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode != 0:
        raise SystemExit("nasm failed for %s:\n%s" % (src, p.stdout.decode("ascii", "replace")))


def read_map(path):
    """NASM's map of symbols: name -> its offset in the file"""
    syms = {}
    with open(path, "rb") as f:
        for line in f.read().decode("ascii", "replace").splitlines():
            p = line.split()
            if len(p) == 3:
                try:
                    syms[p[2]] = int(p[0], 16)
                except ValueError:
                    pass
    for n in ("res_start", "res_end", "callcore", "cc_raw", "vcpi_ret", "vcpi_sw", "vcpi_pmentry",
              "vcpi_st", "pd_srv", "tss", "mode_vcpi", "gdt", "gdtr", "pm_idt", "pm_idtr", "pm32", "call_fn", "call_arg",
              "call_ret", "rm_seg", "save_ss", "save_esp", "params", "st_block", "i13disk", "int08",
              "img_entry", "img_stack", "pd_phys", "drv_lin", "pm32_base", "core_ok", "i13rq", "hand",
              "int13", "bios_in"):
        if n not in syms:
            raise SystemExit("the map %s has no symbol %s" % (path, n))
    return syms


alter_witnesses = []


def alter_one(item):
    """one copy, in a folder of its own (a worker process runs it); returns 1 when it is not as it must be"""
    i, alt, nasm, repo, work_root, contract, bs = item
    Ctx.contract = contract
    # A second invocation can be running this copy number under the same root.
    with tempfile.TemporaryDirectory(prefix="l%02d-" % i, dir=work_root) as work:
        return check_copy(i, alt, nasm, repo, work, bs)


def check_copy(i, alt, nasm, repo, work, bs):
    boot = os.path.join(repo, "src", "boot")
    dos = os.path.join(repo, "src", "dos")
    rc = 0
    src = os.path.join(work, "rdcuboot.asm")
    t = open(os.path.join(boot, "rdcuboot.asm"), "rb").read().decode("ascii").replace("\r\n", "\n")
    what = "as it is"
    if alt:
        old, new, what = alt
        if t.count(old) != 1:
            print("FAIL altered copy %d (%s): %r found %d times" % (i, what, old, t.count(old)))
            return 1
        t = t.replace(old, new)
    open(src, "wb").write(t.encode("ascii"))
    out = os.path.join(work, "RDCUBOOT.BIN")
    mapf = os.path.join(work, "RDCUBOOT.MAP")
    try:
        assemble(nasm, src, out, [boot, dos], ["RDCU_CONTRACT=0x%X" % Ctx.contract], mapf)
    except SystemExit:
        if alt is None:
            raise
        print("ok   altered copy %d (%s): does not assemble" % (i, what))
        return 0
    with contextlib.redirect_stdout(io.StringIO()):
        crc_rc = bootcrc.main([out])
    if crc_rc != 0:
        return 1 if alt is None else 0
    image = open(out, "rb").read()
    Ctx.syms = read_map(mapf)
    fails = run_all(bs, image, verbose=None if alt else False, replay_crc=True,
                    witnesses=alter_witnesses if alt else None)
    if alt is None and fails:
        print("FAIL the file as it is fails %d checks" % fails)
        rc = 1
    elif alt is not None:
        print("%s altered copy %d (%s): %s" % (
            "ok  " if fails else "FAIL", i, what, "a check failed" if fails else "no check failed"))
        if not fails:
            rc = 1
    return rc


def run_alter(args):
    args.repo = os.path.abspath(args.repo)
    args.work = os.path.abspath(args.work)
    if os.path.isfile(args.nasm):
        args.nasm = os.path.abspath(args.nasm)
    boot = os.path.join(args.repo, "src", "boot")
    os.makedirs(args.work, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="sector-", dir=args.work) as work:
        bsbin = os.path.join(work, "bs.bin")
        assemble(args.nasm, os.path.join(boot, "rdcubs.asm"), bsbin, [])
        with open(bsbin, "rb") as f:
            bs = f.read()
    items = [(i, alt, args.nasm, args.repo, args.work, Ctx.contract, bs)
             for i, alt in enumerate([None] + ALTER)]
    # a copy is Python code (the 386 interpreter), so the copies run in worker processes; their
    # output and exit codes come back in the order of the copies
    alter_witnesses.clear()
    rcs = altpar.run_ordered(alter_one, items, altpar.jobs_from(args), processes=True,
                             suite="ldrtest alter",
                             name=lambda item: f"{item[0]:03d} ({item[1][2]})" if item[1] else None)
    if rcs is None:
        return 130
    rc = 1 if any(rcs) else 0
    print("ldrtest alter: %d altered copies, %s" % (len(ALTER), "each failing" if rc == 0 else "FAILED"))
    return rc


def image_entry(path):
    """Run the linked 32-bit init entry up to its first image state write or return."""
    with open(path, "rb") as f:
        image = f.read()
    base = 0x80004000
    offset = struct.unpack_from("<I", image, 16)[0] - base
    assert 56 <= offset < len(image), "init entry outside the image"

    class FlatEntry(rm386.CPU):
        # The entry uses flat addresses for the stack and parameters.
        # Near branches stay within the mapped entry code.
        def lin(self, seg, off):
            return off & 0xFFFFFFFF

        def modrm(self):
            byte = self.f8()
            mod, reg, rm = byte >> 6, byte >> 3 & 7, byte & 7
            if mod == 3:
                return mod, reg, ("r", rm)
            if rm == rm386.SP:
                assert self.f8() == 0x24, "unexpected address form in init entry"
            seg = rm386.DS
            if mod == 0 and rm == rm386.BP:
                off = self.f32()
            else:
                if rm in (rm386.BP, rm386.SP):
                    seg = rm386.SS
                off = self.r[rm]
                if mod == 1:
                    off += rm386.sx(self.f8(), 8)
                elif mod == 2:
                    off += rm386.sx(self.f32(), 32)
            return mod, reg, ("m", seg, off)

        def wr(self, seg, off, bits, value):
            if seg != rm386.SS:
                raise rm386.Stop("first image write")
            super().wr(seg, off, bits, value)

        def step(self):
            op = self.f8()
            if op == 0xC3:
                self.ip = self.pop(32)
            elif op == 0xF3 and self.mem[self.ip] == 0xA5:
                # The parameter copy starts with REP MOVSD. Only its first write is needed.
                self.f8()
                assert self.r[rm386.CX]
                value = self.rd(rm386.DS, self.r[rm386.SI], 32)
                self.wr(rm386.ES, self.r[rm386.DI], 32, value)
            else:
                self.exec(op, 32, None)

    entry, ret, params = 0x200, 0xF000, 0x10000
    code = image[offset:offset + ret - entry]
    old_mark, mark = 0x4D504452, 0x32504452

    def run_entry(code, param_mark):
        cpu = FlatEntry()
        cpu.ip = entry
        cpu.mem[entry:entry + len(code)] = code
        struct.pack_into("<I", cpu.mem, params + 0x68, param_mark)
        cpu.r[rm386.SP] = 0xFF00
        cpu.push(params, 32)
        cpu.push(ret, 32)
        cpu.stops[0, ret] = "returned"
        cpu.limit = 64
        try:
            cpu.run()
        except rm386.Stop as e:
            if e.why == "first image write":
                return e.why
            assert e.why == "returned", e.why
            assert cpu.r[rm386.SP] == 0xFEFC, "init did not restore the stack"
            return cpu.r[rm386.AX]

    assert run_entry(code, old_mark) == 1, "init did not refuse the old parameter mark"
    assert run_entry(code, mark) == "first image write", "init refused the current parameter mark"

    # Skip the linked CMP [ESI+68h], mark and JNE, leaving the rest of the entry in place.
    # The compiler may compare the mark in memory or after loading it into EDX.
    prefix = code[:64]
    forms = (b"\x81\x7e\x68" + struct.pack("<I", mark), b"\x81\xfa" + struct.pack("<I", mark))
    found = [form for form in forms if prefix.count(form) == 1]
    assert len(found) == 1, "cannot locate the linked parameter mark check"
    cmp_mark = found[0]
    check = prefix.index(cmp_mark)
    branch = check + len(cmp_mark)
    if code[branch] == 0x75:
        end = branch + 2
    else:
        assert code[branch:branch + 2] == b"\x0f\x85", "expected a JNE after the mark comparison"
        end = branch + 6
    altered = code[:check] + b"\x90" * (end - check) + code[end:]
    assert run_entry(altered, old_mark) == "first image write", "old mark did not expose the missing check"
    print("ldrtest: linked image init refused the old mark, accepted the current mark, and rejected the altered copy")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    r = sub.add_parser("run")
    r.add_argument("bs")
    r.add_argument("loader")
    r.add_argument("--map", required=True)
    r.add_argument("--contract", required=True)
    r.add_argument("--image-entry", action="append", default=[], metavar="RDCUCORE.BIN")
    a = sub.add_parser("alter")
    a.add_argument("--nasm", required=True)
    a.add_argument("--repo", required=True)
    a.add_argument("--work", required=True)
    a.add_argument("--contract", required=True)
    altpar.add_arguments(a)
    args = ap.parse_args()
    if args.cmd in ("run", "alter"):
        Ctx.contract = int(args.contract, 0)
    if args.cmd == "run":
        bs = open(args.bs, "rb").read()
        image = open(args.loader, "rb").read()
        if len(bs) != 512 or bs[510:] != b"\x55\xaa":
            print("FAIL %s is not a 512-byte sector ending 55AAh" % args.bs)
            return 1
        p = bootcrc.problem(image)
        if p or bootcrc.crc(image) != struct.unpack_from("<I", image, len(image) - 4)[0]:
            print("FAIL %s: %s" % (args.loader, p or "its CRC-32 is not written"))
            return 1
        Ctx.syms = read_map(args.map)
        for path in args.image_entry:
            image_entry(path)
        return 1 if run_all(bs, image) else 0
    if args.cmd == "alter":
        return run_alter(args)
    ap.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())
