#!/usr/bin/env python3
"""bootdmodel.py - the host test of RDCUDOS.SYS's check of the disk DOS started from
(src/dos/rdcuinit.inc, rdcu_bootdisk and bd_bootusb; design record 0002, section 4.12
and its option (b), built with design record 0008, section 10.10; roadmap task 1.11).

Test code, not a driver of this project; written new in rdc-usb-dos. The lines of
src/dos/rdcuinit.inc from BD0_NONE to the routine after bd_bootusb are written to a
work folder and assembled by NASM with stubs for the block's given and boot fields,
the shell's quiet byte and /WIN inputs, and print. The bytes are run by
tests/boot/rm386.py's interpreter of the 386's real mode. INT 21h 3305h answers the
drive DOS started from. Each case sets the state of sector 0 of disk 80h and the
device path INT 13h 48h left, calls rdcu_bootdisk, and checks the carry, the block's
flag and the lines. Each altered copy must fail.

    python bootdmodel.py --nasm EXE --work DIR

Python 3, standard library only; exit code 1 on any failure.
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOS = os.path.normpath(os.path.join(HERE, "..", "..", "src", "dos"))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "boot")))
sys.path.insert(0, os.path.dirname(HERE))
import altpar  # noqa: E402
import rm386  # noqa: E402

AX, CX, DX, BX, SP, BP, SI, DI = range(8)
ES, CS, SS, DS, FS, GS = range(6)

LOW = 0x1000                        # the code's segment, loaded low
HIGH = 0xC800                       # and loaded above A000h
SSEG = 0x3000
RDCU_HCSW_BOOT = 8
SW_WIN = 8
BD0_NONE, BD0_NOQUERY, BD0_UNREAD, BD0_READ = range(4)

MSG_D0 = "RDCUDOS: the BIOS did not name the disk DOS started from (80h): the USB controllers are left to the BIOS\r\n"
MSG_D1 = ("RDCUDOS: the BIOS did not read the disk DOS started from (80h) into the driver's memory: "
          "the USB controllers are left to the BIOS\r\n")
MSG_D2 = "RDCUDOS: load the driver with DEVICE= in place of DEVICEHIGH= to have it take them\r\n"
MSG_D3 = ("RDCUDOS: the BIOS did not read the disk DOS started from (80h) into the driver's memory: "
          "the BIOS names its controller by EDD 3.0\r\n")

NAMES = ["rdcu_bootdisk", "bd_bootusb", "bd_bootother", "bd0_state", "hw_given", "hw_boot", "quiet", "p_own", "ho_bootdl", "stop"]

STUB = """; written by tests/dos-host/bootdmodel.py; not tracked
        bits 16
        cpu 386
        org 0
%define DRVNAME         'RDCUDOS'
RDCU_HCSW_BOOT  equ 8
SW_WIN          equ 8
RDCU_E_TIMER    equ 2

        dw rdcu_bootdisk, bd_bootusb, bd_bootother, bd0_state, hw_given, hw_boot, quiet, p_own, ho_bootdl, stop

quiet           db 0
ho_bootdl       db 0
                align 4
p_own           dd 0
hw_given        dd 0
hw_boot         times 68 db 0
print:          int 0F1h
                ret
rdcu_timed:     int 0F2h
                ret
stop:           hlt
"""


def sources():
    with open(os.path.join(DOS, "rdcuinit.inc"), encoding="ascii", newline="") as f:
        lines = f.read().replace("\r\n", "\n").split("\n")
    a = next(i for i, l in enumerate(lines) if l.startswith("BD0_NONE"))
    b = next(i for i, l in enumerate(lines) if i > a and l.startswith("bd_bootusb:"))
    e = next(i for i, l in enumerate(lines) if i > b and l.startswith("; sector bi_lba"))
    return "\n".join(lines[a:e])


def build(text, nasm, work, name):
    asm = os.path.join(work, name + ".asm")
    out = os.path.join(work, name + ".bin")
    with open(asm, "w", encoding="ascii", newline="\r\n") as f:
        f.write("\n".join([STUB, text, ""]))
    altpar.run([nasm, "-f", "bin", "-o", out, asm], cwd=work, check=True)
    with open(out, "rb") as f:
        return f.read()


def alter(text, old, new):
    assert text.count(old) == 1, (old, text.count(old))
    return text.replace(old, new)


def altered(text):
    return [
        ("/WIN checks for a USB boot disk even below drive C:",
         alter(text, "        cmp byte [ho_bootdl], 3\n        jb .ok\n", "")),
        ("/WIN skips the USB boot disk check from drive C: onward",
         alter(text, "        cmp byte [ho_bootdl], 3\n        jb .ok\n",
               "        cmp byte [ho_bootdl], 3\n        jmp .ok\n")),
        ("a disk read still asked for its path",
         alter(text, ".read:  cmp byte [bd0_state], BD0_READ\n        je .ok\n", ".read:\n")),
        ("DOS started from a floppy not let through",
         alter(text, "        cmp dl, 3\n        jb .ok\n", "")),
        ("the path not asked: every unread disk fails INIT",
         alter(text, "        call bd_bootusb                 ; option (b): a device path names the disk's USB controller\n"
                     "        jnc .hide\n", "")),
        ("the flag not set",
         alter(text, ".hide:  or byte [hw_given], RDCU_HCSW_BOOT   ; the image leaves its controller and its group\n",
               ".hide:\n")),
        ("the flag written over the block's other bits",
         alter(text, ".hide:  or byte [hw_given], RDCU_HCSW_BOOT ", ".hide:  mov byte [hw_given], RDCU_HCSW_BOOT ")),
        ("the path's line not printed",
         alter(text, "        mov dx, msg_bootd3\n        call print\n", "")),
        ("the path's size not checked",
         alter(text, "        cmp word [hw_boot], 1Eh\n        jb .no\n", "")),
        ("the path's key not checked",
         alter(text, "        cmp word [hw_boot+1Eh], 0BEDDh\n        jne .no\n", "")),
        ("the path's length not checked",
         alter(text, "        cmp byte [hw_boot+20h], 24h\n        jne .no\n", "")),
        ("the host bus not checked",
         alter(text, "        cmp word [hw_boot+24h], 'PC'\n        jne .no\n", "")),
        ("the host bus's third letter not checked",
         alter(text, "        cmp byte [hw_boot+26h], 'I'\n        jne .no\n", "")),
        ("the interface not checked",
         alter(text, "        cmp word [hw_boot+28h], 'US'\n        jne .no\n", "")),
        ("the interface's third letter not checked",
         alter(text, "        cmp byte [hw_boot+2Ah], 'B'\n        jne .no\n", "")),
        ("the checksum not checked",
         alter(text, "        test al, al\n        pop cx\n        pop si\n        jnz .no\n",
               "        test al, al\n        pop cx\n        pop si\n")),
        ("the checksum one byte short",
         alter(text, "        mov cx, 24h\n", "        mov cx, 23h\n")),
        ("a path refused answered as one that names the controller",
         alter(text, "        jne .no\n        clc\n        ret\n.no:    stc\n        ret\n\n; CF clear where hw_boot holds a whole path",
               "        jne .no\n        clc\n        ret\n.no:    clc\n        ret\n\n; CF clear where hw_boot holds a whole path")),
        ("an unread disk with no path let through",
         alter(text, ".low:   stc\n        ret\n", ".low:   clc\n        ret\n")),
        ("/WIN offers where the BIOS uses USB and names no path",
         alter(text, "        je .read\n        mov byte [quiet], 0\n", "        jmp .read\n        mov byte [quiet], 0\n")),
        ("/WIN refuses where the BIOS uses no USB controller",
         alter(text, "        pop eax\n        je .read\n", "        pop eax\n")),
        ("any answer but in use taken for no use",
         alter(text, "        cmp eax, RDCU_TR_BIOSUSB_NONE\n        pop ebx\n        pop eax\n        je .read\n",
               "        cmp eax, RDCU_TR_BIOSUSB_NONE + 1\n        pop ebx\n        pop eax\n        jne .read\n")),
        ("a path that is not USB not believed",
         alter(text, ".nousb: call bd_bootother\n        jnc .read\n", ".nousb:\n")),
        ("a USB interface read as not USB",
         alter(text, "        cmp byte [hw_boot+2Ah], 'B'\n        je .no\n.yes:", ".yes:")),
        ("an empty interface read as a path",
         alter(text, "        cmp byte [hw_boot+28h], ' '\n        jbe .no\n", "")),
        ("another interface believed with no whole path",
         alter(text, "        call bd_pathok\n        jc .no\n        cmp byte [hw_boot+28h], ' '\n",
               "        cmp byte [hw_boot+28h], ' '\n")),
        ("/WIN's line not on the screen with /Q",
         alter(text, "        je .read\n        mov byte [quiet], 0\n", "        je .read\n")),
        ("the hint to load low printed where the driver is low",
         alter(text, "        cmp ax, 0A000h\n        jb .low\n", "")),
    ]


def path(bus=0, dev=0x1d, fn=7, size=0x42, key=0xBEDD, length=0x24, host=b"PCI ", iface=b"USB     ", sum_ok=True):
    """INT 13h 48h's 66 bytes with EDD 3.0's device path, as tests/dos-host/hidemodel.c's edd_put."""
    e = bytearray(68)
    e[0:2] = size.to_bytes(2, "little")
    e[0x1E:0x20] = key.to_bytes(2, "little")
    e[0x20] = length
    e[0x24:0x28] = host
    e[0x28:0x30] = iface
    e[0x30], e[0x31], e[0x32] = bus, dev, fn
    e[0x41] = (-sum(e[0x1E:0x41])) & 0xFF
    if not sum_ok:
        e[0x41] ^= 0x10
    return bytes(e)


class First(Exception):
    pass


class Suite:
    def __init__(self, binary, first=False):
        self.binary = binary
        self.first = first
        self.off = {n: binary[2 * i] | binary[2 * i + 1] << 8 for i, n in enumerate(NAMES)}
        self.checks = 0
        self.fails = []

    def chk(self, ok, what):
        self.checks += 1
        if not ok:
            self.fails.append(what)
            if self.first:
                raise First()

    def case(self, what, state, boot, drive, cf, flag, lines, base=LOW, given=0, quiet=1, *, win=False, bootdl=0,
             dos_query=None, used=None, answer=None):
        c = rm386.CPU()
        c.limit = 100000
        b = base * 16
        c.mem[b:b + len(self.binary)] = self.binary
        c.mem[b + self.off["bd0_state"]] = state
        c.mem[b + self.off["quiet"]] = quiet
        c.mem[b + self.off["p_own"]] = SW_WIN if win else 0
        c.mem[b + self.off["ho_bootdl"]] = bootdl
        c.mem[b + self.off["hw_given"]] = given
        c.mem[b + self.off["hw_boot"]:b + self.off["hw_boot"] + 68] = boot
        text, dos = [], []

        def hprint(c):
            a = c.s[DS] * 16 + c.get(DX, 16)
            text.append(bytes(c.mem[a:c.mem.index(0x24, a)]).decode("ascii"))
        c.ints[0xF1] = hprint
        probed = []

        def probe(c):
            probed.append((c.get(AX, 32), c.get(BX, 32)))
            c.put(AX, 32, answer if answer is not None else 83 if used else 82)
        c.ints[0xF2] = probe

        def hdos(c):
            dos.append(c.get(AX, 16))
            c.put(DX, 16, (c.get(DX, 16) & 0xFF00) | drive)
        c.ints[0x21] = hdos
        c.s = [0x5555, base, SSEG, base, 0, 0]
        c.put(SP, 16, 0x0800)
        c.put(SI, 16, 0x1357)
        c.put(CX, 16, 0x2468)
        c.put(BX, 16, 0x9ABC)
        c.put(DI, 16, 0xDEF0)
        c.push(self.off["stop"], 16)
        c.ip = self.off["rdcu_bootdisk"]
        c.stops = {(base, self.off["stop"]): "returned"}
        err = None
        try:
            c.run()
        except rm386.Stop as e:
            if e.why != "returned":
                err = "stopped: %s" % e.why
        except (rm386.Unsupported, rm386.Halt, IndexError, ValueError, KeyError) as e:
            err = "stopped: %r" % e
        self.chk(err is None, "%s: %s" % (what, err))
        if err is not None:
            return
        self.chk(c.get(SP, 16) == 0x0800 and c.s[ES] == 0x5555 and c.s[DS] == base and c.get(SI, 16) == 0x1357 and
                 c.get(CX, 16) == 0x2468 and c.get(BX, 16) == 0x9ABC and c.get(DI, 16) == 0xDEF0,
                 "%s: the stack, a segment or a register not as it was" % what)
        self.chk(c.cf == cf, "%s: CF %d" % (what, c.cf))
        self.chk(probed == ([] if used is None and answer is None else [(2, 29)]), "%s: the BIOS's use asked %r" % (what, probed))
        g = c.mem[b + self.off["hw_given"]]
        self.chk(g == (given | (RDCU_HCSW_BOOT if flag else 0)), "%s: given %02X" % (what, g))
        self.chk(text == lines, "%s: the lines %r" % (what, text))
        self.chk(bytes(c.mem[b + self.off["hw_boot"]:b + self.off["hw_boot"] + 68]) == bytes(boot),
                 "%s: the path written" % what)
        # an error is on the screen with /Q as well; a path that names the controller is no error
        q = c.mem[b + self.off["quiet"]]
        self.chk(q == (0 if cf else quiet), "%s: quiet %d" % (what, q))
        if dos_query is None:
            dos_query = state != BD0_READ
        self.chk(dos == ([0x3305] if dos_query else []), "%s: DOS asked %r" % (what, dos))

    def run(self):
        none = bytes(68)
        usb = path()
        try:
            # read: nothing asked, whatever the path
            self.case("read", BD0_READ, none, 3, 0, 0, [])
            self.case("read, a path there", BD0_READ, usb, 3, 0, 0, [])
            # DOS started from a floppy: the hard disk's state does not matter
            for st in (BD0_NONE, BD0_NOQUERY, BD0_UNREAD):
                self.case("floppy A:, state %d" % st, st, none, 1, 0, 0, [])
                self.case("floppy B:, state %d, a path" % st, st, usb, 2, 0, 0, [])
            # /WIN uses the saved boot drive before the ordinary DOS guard.
            self.case("/WIN, floppy bypasses the guard", BD0_UNREAD, usb, 3, 0, 0, [],
                      win=True, bootdl=2, dos_query=False)
            self.case("/WIN, USB path on C:", BD0_READ, usb, 1, 0, 1, [],
                      win=True, bootdl=3, dos_query=False, given=5)
            self.case("/WIN, USB path on D:", BD0_UNREAD, usb, 1, 0, 1, [],
                      win=True, bootdl=4, dos_query=False)
            self.case("/WIN, missing path falls back to the guard", BD0_UNREAD, none, 3, 1, 0, [MSG_D1],
                      win=True, bootdl=3, dos_query=True, used=False)
            # record 0010, section 19.8: no path, and the BIOS's use of USB decides
            ata = path(iface=b"ATA     ", host=b"ISA ")
            self.case("/WIN, no path, BIOS uses no USB", BD0_READ, none, 3, 0, 0, [], win=True, bootdl=3, used=False,
                      dos_query=False)
            self.case("/WIN, no path, BIOS uses USB", BD0_READ, none, 3, 1, 0, [MSG_D0], win=True, bootdl=3, used=True,
                      dos_query=False)
            self.case("/WIN, no path, BIOS uses USB, high", BD0_UNREAD, none, 3, 1, 0, [MSG_D0], win=True, bootdl=3,
                      used=True, dos_query=False, base=HIGH, quiet=0)
            self.case("/WIN, no path, the image gives no answer", BD0_READ, none, 3, 1, 0, [MSG_D0], win=True,
                      bootdl=3, answer=0xFFFFFFFF, dos_query=False)
            for what, e in (("ATA", ata), ("SATA", path(iface=b"SATA    ")), ("SCSI", path(iface=b"SCSI    ")),
                            ("ATAPI", path(iface=b"ATAPI   ")), ("USX", path(iface=b"USX     "))):
                self.case("/WIN, a path not USB: " + what, BD0_READ, e, 3, 0, 0, [], win=True, bootdl=3, dos_query=False)
            for what, e in (("a bad checksum", path(iface=b"ATA     ", sum_ok=False)),
                            ("a bad key", path(iface=b"ATA     ", key=0xBEDC)),
                            ("another length", path(iface=b"ATA     ", length=0x2C)),
                            ("26 bytes", path(iface=b"ATA     ", size=26)),
                            ("no interface", path(iface=bytes(8))), ("a blank interface", path(iface=b" " * 8)),
                            ("USB on no PCI bus", path(host=b"ISA "))):
                self.case("/WIN, a wrong path: " + what, BD0_READ, e, 3, 1, 0, [MSG_D0], win=True, bootdl=3, used=True,
                          dos_query=False)
            # not read, no path: section 4.12's lines, the hint only where loaded high
            self.case("unread, no path, low", BD0_UNREAD, none, 3, 1, 0, [MSG_D1])
            self.case("unread, no path, high", BD0_UNREAD, none, 3, 1, 0, [MSG_D1, MSG_D2], base=HIGH)
            self.case("unread, no path, quiet off", BD0_UNREAD, none, 3, 1, 0, [MSG_D1], quiet=0)
            self.case("not asked, no path", BD0_NONE, none, 3, 1, 0, [MSG_D0])
            self.case("no query, no path", BD0_NOQUERY, none, 3, 1, 0, [MSG_D0], base=HIGH)
            # a BIOS that answers 26 or 30 bytes and no path, as SeaBIOS for a USB disk
            for size in (26, 30):
                e = bytearray(68)
                e[0:2] = size.to_bytes(2, "little")
                self.case("unread, %d bytes and no path" % size, BD0_UNREAD, bytes(e), 3, 1, 0, [MSG_D1, MSG_D2],
                          base=HIGH)
            # the path of a USB disk on PCI: the flag, its line, INIT goes on
            self.case("unread, a USB path, high", BD0_UNREAD, usb, 3, 0, 1, [MSG_D3], base=HIGH)
            self.case("unread, a USB path, low", BD0_UNREAD, usb, 3, 0, 1, [MSG_D3])
            self.case("unread, a USB path, D:", BD0_UNREAD, usb, 4, 0, 1, [MSG_D3])
            self.case("unread, a USB path, other bits kept", BD0_UNREAD, usb, 3, 0, 1, [MSG_D3], given=5)
            self.case("unread, a USB path, quiet off", BD0_UNREAD, usb, 3, 0, 1, [MSG_D3], quiet=0)
            self.case("unread, a USB path elsewhere", BD0_UNREAD, path(2, 0x1f, 3), 3, 0, 1, [MSG_D3])
            self.case("unread, a USB path, PCI and a zero", BD0_UNREAD, path(host=b"PCI\0"), 3, 0, 1, [MSG_D3])
            self.case("unread, a USB path, 74 bytes said", BD0_UNREAD, path(size=0x4A), 3, 0, 1, [MSG_D3])
            # a path that is not one of a USB disk on PCI: section 4.12's lines
            for what, e in (("the size 1Dh", path(size=0x1D)), ("the key", path(key=0xBEDE)),
                            ("the key's low byte", path(key=0xBEDC)), ("the length", path(length=0x2C)),
                            ("the checksum", path(sum_ok=False)), ("ISA", path(host=b"ISA ")),
                            ("PCX", path(host=b"PCX ")), ("XCI", path(host=b"XCI ")),
                            ("ATA", path(iface=b"ATA     ")), ("SATA", path(iface=b"SATA    ")),
                            ("USX", path(iface=b"USX     ")), ("SCSI", path(iface=b"SCSI    ")),
                            ("XSB", path(iface=b"XSB     "))):
                self.case("unread, not a USB path: " + what, BD0_UNREAD, e, 3, 1, 0, [MSG_D1])
        except First:
            return
        except (IndexError, KeyError, AssertionError) as e:
            self.fails.append("stopped: %r" % e)


def main():
    ap = argparse.ArgumentParser()
    altpar.add_arguments(ap)
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--work", required=True)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    if os.path.isfile(a.nasm):
        a.nasm = os.path.abspath(a.nasm)
    jobs = altpar.jobs_from(a)
    os.makedirs(a.work, exist_ok=True)
    text = sources()
    s = Suite(build(text, a.nasm, a.work, "bootdmodel"))
    s.run()
    for f in s.fails[:30]:
        print("FAIL " + f)
    print("bootdmodel: %d checks, %d failures" % (s.checks, len(s.fails)))
    bad = len(s.fails)
    alts = altered(text)
    def one(item):
        i, (what, t) = item
        work = os.path.join(a.work, "copy-%03d" % i)
        os.makedirs(work, exist_ok=True)
        x = Suite(build(t, a.nasm, work, "altered"), True)
        x.run()
        if not x.fails:
            print("FAIL an altered copy passed: " + what)
            return 1
        return 0

    rcs = altpar.run_ordered(one, enumerate(alts, 1), jobs, suite="bootdmodel",
                             name=lambda item: item[1][0])
    if rcs is None:
        return 130
    bad += sum(rcs)
    print("bootdmodel: %d altered copies, each refused" % len(alts) if not bad else "bootdmodel: failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
