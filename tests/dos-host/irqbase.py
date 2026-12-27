#!/usr/bin/env python3
"""irqbase.py - one reading of the polled DOS driver's latency and throughput
in QEMU: the baseline of design record 0004 (the controller's interrupt in
DOS), and the same reading again once a driver takes interrupts.

Test code, not a driver of this project. It uses hostrun.py's helpers (beside
this file): a qcow2 overlay over an installed DOS guest's disk image (a raw
image, never written; qemu-img beside the QEMU of --qemu) is made
in the run's folder, RDCUDOS.SYS, RDCUCORE.BIN, KWAIT.COM (assembled from
kwait.asm beside this file) and a 16 MB file are written into the overlay,
and QEMU is started on it, headless, with one USB controller, a usb-kbd on it that QMP's key events
go to, port E9h captured, and QEMU's trace of the keyboard controller's ports
with the host's time on each line. Every path is an argument; nothing here
names a machine. Python 3 with pyfatfs.

    python irqbase.py --base DISK.IMG --system msdos622|fd14 --mem raw|vcpi|high
        --driver OUTDIR --run RUNDIR --hc ehci|xhci|uhci|ohci|none [--port N]
        [--qemu EXE] [--cpu MODEL] [--nasm EXE] [--samples N] [--share DEV]
        [--config-extra TEXT] [--ps2] [--restart] [--restarts N] [--take]
        [--drift S] [--win s|3] [--winsim] [--stop] [--mask2] [--brief]
        [--keep-disks] [--share-case passive|active|handoff|prompt|runaway] [--shell-symbols FILE]

What it reads:

- The key latency, in three states of the guest: at DOS's prompt (DOS inside
  its line input, the driver polled from INT 28h); in KWAIT W (a program
  inside INT 16h function 00h); in KWAIT B (a program that calls neither DOS
  nor the BIOS, the driver polled from INT 08h only). For each sample a key
  is pressed through QMP (input-send-event) after a pause of a random length,
  and the latency is the host's time from just before that command to the
  trace line of the key's make code written to the keyboard controller after
  command D2h, which is where the driver hands it over. It therefore holds
  QMP's own delay, the keyboard's interrupt endpoint and the driver's pacing.
- The rate of the driver's timer calls in KWAIT B: the shell's count of them
  in two of the image's figure lines, over the host's time between the two
  lines' arrival in the capture of port E9h.
- The time of three copies of a 16 MB file with a stick plugged in after the
  driver loaded, at high speed: stick to NUL, stick to C:, C: to stick; the
  host's seconds from Enter to the prompt back under the copy's own line,
  the screen read about every 0.05 s.
  The two files written are compared with their bytes on the host afterwards.
- What QEMU's monitor says of the PCI devices' interrupt lines (info pci) and
  of the interrupt controller (info pic, info irq), before and after.

- With the faster poll (record 0004, stage 2; --config-extra /RTC): between the
  same two figure lines, the faster polls made and held by the allowance and
  the milliseconds spent in calls into the image, by the shell's counter, a
  second of the host's time; and RTCCHK.COM (rtcchk.asm beside this file), a
  program that uses the BIOS's clock services: the clock's time by INT 1Ah
  against the host's, the ticks over a 2 s wait by INT 15h function 86h and
  over a 1 s event wait by function 8300h; and DOS's own TIME and DATE
  against the host's at the end of the run.

--ps2 binds the USB keyboard to a second display, so that every key of the
run goes to the PS/2 keyboard while the USB keyboard is there and polled; the
latencies are then not read. --restart ends the run with Ctrl+Alt+Del and a
line typed after the second boot. --restarts N then restarts N times more by
Ctrl+Alt+Del and reads, from the shell's lines on port E9h at each loading,
the RTC's registers A and B, line 8's mask and INT 70h as the driver found
them (design record 0004, section 5.10): each must be as at the first loading;
a boot that does not reach the prompt in 120 s is counted and the guest reset.
--take runs RTCTAKE.COM (rtctake.asm), a program that takes the RTC's periodic
interrupt and turns it off when it ends, and reads the key latency in a
program again after it. --drift S stays S seconds in KWAIT B and reads DOS's
TIME against the host's before and after, to the hundredth. --win s or 3
starts Windows from the WINDOWS folder of C: in standard or 386 enhanced mode (the disk
image must hold it), leaves it by Alt+F4 and Enter, and reads the faster
polls a second in a program again after it. With --check-irq it reads the
EHCI handoff across that session, sends USB input while KWAIT B is running
after exit, and reads a USB stick. --winsim runs WINSIM.COM
(winsim.asm), which makes Windows' two broadcasts for 386 enhanced mode (INT
2Fh 1605h and, 3 s later, 1606h) and nothing else, and reads the shell's lines
and the faster polls after it.

--stop runs the ways the driver puts the RTC back, each read by the shell's
lines (design record 0004, section 5.10): WINSIM.COM; RTCSTOP W (rtcstop.asm),
Windows' start broadcast while the BIOS's event wait (INT 15h function 8300h)
runs, the wait to end; RTCSTOP K, a Ctrl+Alt+Del that the BIOS's keyboard
intercept sees and that is not made; and, after a restart by Ctrl+Alt+Del,
RTCSTOP B, INT 19h. Line 2's mask (the cascade) as put back is compared with
the mask the driver found. --mask2 loads MASK2.SYS (mask2.asm) before the
driver, which masks line 2, so that the driver finds it masked. --brief
leaves out the three latencies, RTCCHK's first reading, the stick, the copies
and DOS's clock. The run's overlay and stick are deleted when result.json is
written, unless --keep-disks.

--hc none starts QEMU with no USB controller, keyboard or stick, so that the
driver's load fails (no controller started), and reads that failed load alone:
the shell's lines on port E9h, whether its line that the XMS block is kept
(record 0002, section 4.13) is there, and MEM's line of extended memory (XMS)
at the prompt, whose free figure tells a block kept from a block freed; --brief
is implied.

--share DEV adds one more PCI device (QEMU's -device text), to put a second
device on the controller's interrupt line. --config-extra TEXT is appended to
the driver's line in CONFIG.SYS (a switch).

--handover released|halt with --hc mixed reads the Phase 7 offer using
the RDCU_TEST_HO19 shell, core and WINSIM. The candidate and win-novxd
legs use the /WIN path with additional RDCU_TEST_HO21 diagnostics. The media-served and
media-clear legs use the same mixed rig with the RDCU_TEST_HO20 shell and
WINSIM and a companion file on the mounted USB stick or the boot disk.
"""

import argparse
import datetime
import hashlib
import io
import json
import os
import random
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from contextlib import redirect_stderr
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ho19  # noqa: E402
import rdcukit  # noqa: E402
import hostrun as H  # noqa: E402

MB16 = 16 * 1024 * 1024
SEED_C, SEED_S = 21, 22
MAKE_A = 0x1E
SECTOR = 512


IRQ_LINE = 11
PEER_DEVICE = "pci-serial,id=peer,bus=pci.0,addr=0x7,chardev=peer0"
IRQ_SLAVE_BIT = 1 << (IRQ_LINE % 8)
IRQ_LINE_OFFSET = 16 + IRQ_LINE * 32
SHARED_HOLD_MAGICS = tuple(int.from_bytes(magic, "little") for magic in (b"UIR4", b"UIR5"))
LEGACY_SHARED_MAGIC = int.from_bytes(b"UIR3", "little")
HELD, LIVE, GIVENUP = 6, 3, 4
PCI_STATUS_IRQ = 0x80000
PCI_COMMAND_GATE = 0x400
PEER_MARK = b"PEERMB1!"
CTL_MARK = b"PEERCTL1"
SHELL_OFFSETS = ("irq_blk", "req_dos", "irq11_req_cmp", "irq11_iret", "pd_phys")
IRQ11_STUB = re.compile(rb"\x9c\x53\xbb" + re.escape(struct.pack("<H", IRQ_LINE)) +
                        rb"\xe8..\x5b\x72\x02\x9d(\xcf)\x9d\x2e\xff\x2e(..)", re.S)


def shared_stub(shell):
    matches = list(IRQ11_STUB.finditer(shell))
    if len(matches) != 1:
        raise ValueError("Cannot identify the shared IRQ 11 stub in the staged SYS")
    match = matches[0]
    return match.start(), match.start(1), int.from_bytes(match[2], "little")


def shell_symbols(path):
    with open(path, encoding="ascii") as f:
        symbols = json.load(f)
    if not isinstance(symbols, dict):
        raise ValueError("Shell symbols must be a JSON object")
    for name in SHELL_OFFSETS + (("st_irq0",) if "st_irq0" in symbols else ()):
        value = symbols.get(name)
        if isinstance(value, str):
            value = int(value, 0)
        if type(value) is not int or not 0 <= value <= 0xffff:
            raise ValueError("Invalid shell offset for " + name)
        symbols[name] = value
    digest = symbols.get("sha256")
    if not isinstance(digest, str) or not re.fullmatch(r"[a-fA-F0-9]{64}", digest):
        raise ValueError("Shell symbols require the staged SYS sha256")
    if len({symbols[name] for name in SHELL_OFFSETS}) != len(SHELL_OFFSETS):
        raise ValueError("Shell offsets must be distinct")
    return symbols


def assemble_peer(nasm, directory, passive=False, *, prompt=False):
    result = {}
    for name, source in (("PEERIRQ.SYS", "peerirq.asm"), ("PEERCTL.COM", "peerctl.asm")):
        out = Path(directory, name)
        cmd = [nasm, "-f", "bin", "-o", str(out)]
        if passive and name == "PEERIRQ.SYS":
            cmd.append("-DPASSIVE=1")
        subprocess.check_call(cmd + [str(Path(__file__).with_name(source))])
        result[name] = out.read_bytes()
    if prompt:
        result["P.BAT"] = b"PEERCTL\r\n"
    return result


class Debugger:
    """QEMU remote packets with verified hardware breakpoints and IF state."""

    def __init__(self, rig, label):
        self.rig, self.label = rig, label
        self.sock = socket.create_connection(("127.0.0.1", rig.a.port + 1), timeout=12)
        self.stream = self.sock.makefile("rb")

    def __enter__(self):
        return self

    def __exit__(self, kind, value, trace):
        try:
            if kind is None:
                self.expect("D")
            else:
                self.rig.q.cmd("stop")
        finally:
            self.stream.close()
            self.sock.close()

    def send(self, command):
        self.rig.res["gdb"].append([self.label, "send", command])
        self.rig.gdb_send(self.sock, command)

    def reply(self):
        result = self.rig.gdb_reply(self.sock, self.stream)
        self.rig.res["gdb"].append([self.label, "reply", result.decode("ascii", "replace")])
        return result

    def expect(self, command):
        self.send(command)
        if self.reply() != b"OK":
            raise ValueError("QEMU rejected GDB command " + command)

    def point(self, address, install=True):
        self.expect("%s1,%x,1" % ("Z" if install else "z", address))

    def watch(self, address, width, install=True):
        self.expect("%s2,%x,%d" % ("Z" if install else "z", address, width))

    def watched(self, address, width):
        reply = self.reply()
        match = re.search(rb"(?:^|;)watch:([a-fA-F0-9]+);", reply[3:])
        if not reply.startswith(b"T05") or not match or int(match[1], 16) != address:
            raise ValueError("QEMU did not report the IRQ watchpoint at %#x: %r" % (address, reply))
        registers = self.rig.hmp("info registers")
        self.rig.res["gdb"].append([self.label, "registers", registers])
        flags = re.search(r"\bEFL=([0-9a-fA-F]+)", registers)
        if not flags or int(flags[1], 16) & 0x200:
            raise ValueError("Watchpoint did not stop with IF clear")
        self.watch(address, width, False)

    def write(self, address, data):
        self.expect("M%x,%x:%s" % (address, len(data), data.hex()))

    def hit(self, address, if_clear=False, restore=None):
        reply = self.reply()
        if restore is not None:
            self.write(*restore)
        if not reply.startswith((b"S05", b"T05")):
            raise ValueError("QEMU did not report a hardware breakpoint")
        registers = self.rig.hmp("info registers")
        self.rig.res["gdb"].append([self.label, "registers", registers])
        ip = re.search(r"\b[ER]IP=([0-9a-fA-F]+)", registers)
        cs = re.search(r"\bCS\s*=\s*[0-9a-fA-F]+\s+([0-9a-fA-F]+)", registers)
        flags = re.search(r"\bEFL=([0-9a-fA-F]+)", registers)
        if not ip or not cs or int(cs[1], 16) + int(ip[1], 16) != address:
            raise ValueError("QEMU did not stop at linear address %#x" % address)
        if if_clear and not flags:
            raise ValueError("Cannot read EFLAGS at breakpoint %#x" % address)
        if if_clear and int(flags[1], 16) & 0x200:
            raise ValueError("IF is set at breakpoint %#x" % address)
        self.point(address, False)


class SharedIrq:
    """Observe the two PCI functions and the PIC independently."""

    def __init__(self, rig):
        self.rig, self.a, self.res = rig, rig.a, rig.res
        self.detail = self.res.setdefault("shared", {})
        self.detail["trials"] = {}
        self.res["gdb"] = []
        self.checks = self.res["checks"]
        self.serial = None

    def check(self, label, value, fatal=False):
        self.checks["shared IRQ: " + label] = bool(value)
        if fatal and not value:
            raise ValueError("Shared IRQ fixture: " + label)

    def wait(self, describe, read, timeout=10):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            value = read()
            if value:
                return value
            time.sleep(0.02)
        raise ValueError("Timed out waiting for " + describe)

    def memory(self, address, length):
        path = Path(self.rig.dir, "peer-memory.bin")
        self.rig.q.cmd("pmemsave", val=address, size=length, filename=str(path))
        try:
            data = path.read_bytes()
        finally:
            path.unlink()
        if len(data) != length:
            raise ValueError("Short QEMU physical memory snapshot")
        return data

    def ctl(self):
        fields = ("command", "phase", "win_cx", "xhci_cs", "peer_cs", "xhci_il",
                  "peer_il", "pirq", "elcr", "masks", "event", "wait_cf")
        return dict(zip(fields, struct.unpack("<BBHIIHHIHHBB", self.memory(self.mailbox, 26))))

    def peer(self):
        fields = ("old_vector", "vector", "count", "bar", "last", "ready")
        return dict(zip(fields, struct.unpack("<IIIHBB", self.memory(self.peer_addr, 16))))

    @staticmethod
    def asserts(command_status):
        return command_status & (PCI_STATUS_IRQ | PCI_COMMAND_GATE) == PCI_STATUS_IRQ

    def io(self, port, suffix="b"):
        result = self.rig.hmp("i /%s %#x" % (suffix, port))
        match = re.fullmatch(r"\s*port[bwl]\[0x[0-9a-f]+\] = (0x[0-9a-f]+)\s*", result, re.I)
        if not match:
            raise ValueError("QEMU I/O port read failed: " + result)
        return int(match[1], 16)

    def pci_commands(self):
        return self.pci_registers((("xhci_cs", 0x80001804), ("peer_cs", 0x80003804)))

    def pci_registers(self, registers):
        # Only while QEMU is stopped. Restore the exact configuration address.
        saved = self.io(0xcf8, "w")
        values = {}
        try:
            for name, address in registers:
                self.select_pci(address)
                values[name] = self.io(0xcfc, "w")
        finally:
            self.select_pci(saved)
        return values

    def select_pci(self, address):
        # HMP spells a 32-bit access /w but labels the readback portl.
        result = self.rig.hmp("o /w 0xcf8 %#x" % address)
        if result.strip() or self.io(0xcf8, "w") != address:
            raise ValueError("QEMU could not select PCI configuration address: " + result)

    def counts(self):
        line = self.memory(self.block + IRQ_LINE_OFFSET, 32)
        state, held, _, vector, old, taken, _, chained = struct.unpack_from("<BBBBIIII", line)
        holds, _, started = struct.unpack_from("<III", line, 20)
        owners = {"hold_gates": self.memory(self.block + 596 + IRQ_LINE, 1)[0]} if self.stage7 else {}
        return dict(state=state, held=held, int_vector=vector, old_vector=old, taken=taken,
                    chained=chained, claimed=struct.unpack("<I", self.memory(self.claims, 4))[0],
                    holds=holds, started=started, **owners)

    def snapshot(self):
        pic = self.rig.hmp("info pic")
        masks = [self.rig.irq_mask(pic, line) for line in (2, IRQ_LINE)]
        slave = dict(re.findall(r"\b(irr|isr)=([a-f0-9]{2})", next(
            (row for row in pic.splitlines() if row.startswith("pic1:")), ""), re.I))
        peer = self.peer()
        # IIR reads can acknowledge THRE. The active fixture enables RX only.
        self.check("UART IIR sample is safe with RX-only interrupts",
                   self.io(peer["bar"] + 3) & 0x80 == 0 and self.io(peer["bar"] + 1) == 1,
                   fatal=True)
        return dict(self.pci_commands(), pic=pic, masks=masks, irq_vector=self.rig.irq_vector(IRQ_LINE),
                    slave_irr=int(slave["irr"], 16) if "irr" in slave else None,
                    slave_isr=int(slave["isr"], 16) if "isr" in slave else None,
                    rdc=self.counts(), peer=peer,
                    uart_iir=self.io(peer["bar"] + 2))

    def fixture(self, log_start=0):
        q = self.rig.q
        if self.a.share_case == "passive":
            H.type_text(q, "C:\\RDCU\\PEERCTL\n")
        boot = self.wait("PEERIRQ and PEERCTL addresses", lambda: self.addresses(self.rig.log()[log_start:]))
        self.peer_addr, ctl_base = boot
        com = self.rig.peer_files["PEERCTL.COM"]
        offsets = struct.unpack_from("<HHHH", com, com.index(CTL_MARK) + len(CTL_MARK))
        self.mailbox, self.idle, self.gated, self.done = (ctl_base + ip for ip in offsets)
        ctl = self.wait("foreground fixture", lambda: self.finished())
        buses = q.cmd("query-pci")
        by_id = {d["qdev_id"]: d for bus in buses for d in bus["devices"]}
        devices = {name: by_id.get(name, {}) for name in ("hc0", "peer")}
        peer = self.peer()
        vector = self.rig.irq_vector(IRQ_LINE)
        pic = self.rig.hmp("info pic")
        fixture = self.detail["restart_fixture" if log_start else "fixture"] = dict(pci=buses, guest=ctl, peer=peer, vector=vector, pic=pic,
                                      peer_mailbox=self.peer_addr, foreground_mailbox=self.mailbox,
                                      foreground_idle=self.idle, foreground_gate=self.gated)
        for name, slot in (("hc0", 3), ("peer", 7)):
            device = devices[name]
            self.check(name + " BDF and PCI line", (
                tuple(device.get(k) for k in ("bus", "slot", "function", "irq")) == (0, slot, 0, IRQ_LINE)),
                fatal=True)
        self.check("both pins INTA and both PCI lines 11", ctl["xhci_il"] == ctl["peer_il"] == (1 << 8 | IRQ_LINE), fatal=True)
        # PC/i440FX routes INTA as (slot - 1) mod 4: PIRQ C for both slots.
        pirq = (ctl["pirq"] >> 16) & 0xff
        fixture["pirq_c"] = pirq
        elcr = re.search(r"\bpic1:[^\n]*\belcr=([a-f0-9]{2})", pic, re.I)
        self.check("PIRQ C routes to IRQ 11 with ELCR bit 11 set", pirq == IRQ_LINE
                   and ctl["elcr"] & (1 << IRQ_LINE) and elcr and int(elcr[1], 16) & IRQ_SLAVE_BIT, fatal=True)
        self.check("peer initialization passed", peer["ready"] == 1, fatal=True)
        if self.a.share_case == "passive":
            seg = self.shell_segment_from_log(log_start)
            shell = Path(self.a.driver, "RDCUDOS.SYS").read_bytes()
            stub_ip, _, _ = shared_stub(shell)
            stub_vector = (seg << 16) | stub_ip
            fixture["rdc_stub_vector"] = stub_vector
            # DOS can wrap the slave vectors after the probe runs. Its live IVT
            # entry need not equal the one the probe saw during CONFIG.SYS.
            self.check("passive peer saved a predecessor and did not hook INT 73h",
                       peer["old_vector"] not in (0, stub_vector)
                       and peer["vector"] == peer["count"] == peer["bar"] == peer["last"] == 0,
                       fatal=True)
            log = self.rig.log()[log_start:]
            self.check("polling installed no RDC INT 73h handler",
                       vector not in (None, 0, stub_vector)
                       and "interrupts off: no line is hooked, every controller is polled" in log
                       and "dos: irq: line unmasked, delivered:" not in log, fatal=True)
            return
        region = devices["peer"].get("regions", [])
        self.check("peer UART is enabled at the actual BAR0", any(
            r["bar"] == 0 and r["type"] == "io" and r["address"] == peer["bar"] and r["size"] == 8
            for r in region) and (ctl["peer_cs"] & 0x401) == 1 and peer["vector"] != peer["old_vector"], fatal=True)
        self.check("IRQ 11 and cascade open at boot",
                   [self.rig.irq_mask(pic, line) for line in (2, IRQ_LINE)] == [0, 0], fatal=True)
        if self.serial is None:
            self.serial = socket.create_connection(("127.0.0.1", self.a.port + 2), timeout=10)
        self.symbols(log_start)

    def peer_address(self, log):
        irq = re.search(r"^PEERIRQ ([0-9A-F]{4})\r?$", log, re.M)
        if irq:
            marker = self.rig.peer_files["PEERIRQ.SYS"].index(PEER_MARK)
            return int(irq[1], 16) * 16 + marker + len(PEER_MARK)
        return None

    def addresses(self, log):
        peer = self.peer_address(log)
        ctl = re.search(r"^PEERCTL ([0-9A-F]{4})\r?$", log, re.M)
        return (peer, int(ctl[1], 16) * 16) if peer and ctl else None

    def shell_segment_from_log(self, start):
        segment = self.wait("RDCU shell load segment", lambda: re.search(
            r"RDCUDOS: at segment ([0-9a-fA-F]{4})h,", self.rig.log()[start:]))
        return int(segment[1], 16)

    def symbols(self, log_start):
        offsets = self.a.symbols
        shell = Path(self.a.driver, "RDCUDOS.SYS").read_bytes()
        self.check("shell symbol digest matches staged SYS",
                   hashlib.sha256(shell).hexdigest() == offsets["sha256"].lower(), fatal=True)
        seg = self.shell_segment = self.shell_segment_from_log(log_start)
        base = seg * 16
        self.block = base + offsets["irq_blk"]
        self.req = base + offsets["req_dos"]
        self.compare = base + offsets["irq11_req_cmp"]
        self.iret = base + offsets["irq11_iret"]
        self.line_state = self.block + IRQ_LINE_OFFSET
        self.irq0 = base + offsets["st_irq0"] if "st_irq0" in offsets else None
        stub_ip, expected_iret, saved_pointer = shared_stub(shell)
        self.stub = base + stub_ip
        cmp_ip = offsets["irq11_req_cmp"]
        iret_ip = offsets["irq11_iret"]
        cmp_bytes = shell[cmp_ip:cmp_ip + 7]
        detail = self.detail["restart_symbols" if log_start else "symbols"] = dict(offsets=offsets, segment=seg, compare=cmp_bytes.hex(),
                                      req=self.req, irq_block=self.block, stub=self.stub, iret=self.iret)
        self.check("staged comparison and IRET instructions",
                   cmp_ip >= 2 and shell[cmp_ip - 2:cmp_ip] == b"\xb2\x01"
                   and len(cmp_bytes) == 7 and cmp_bytes[:2] in (b"\x2e\x66", b"\x66\x2e")
                   and cmp_bytes[2:] == b"\x83\x3e" + struct.pack("<H", offsets["req_dos"]) + b"\0"
                   and iret_ip == expected_iret
                   and saved_pointer == offsets["irq_blk"] + IRQ_LINE_OFFSET + 4, fatal=True)
        block = self.memory(self.block, IRQ_LINE_OFFSET + 32)
        magic, _, _, shared = struct.unpack_from("<IIII", block)
        old = struct.unpack_from("<I", block, IRQ_LINE_OFFSET + 4)[0]
        self.stage7 = magic in SHARED_HOLD_MAGICS
        if self.a.share_case in ("prompt", "runaway"):
            self.check("stage 7 fixture uses a shared hold block", self.stage7, fatal=True)
        if self.a.share_case == "active":
            self.check("stage 6 fallback fixture uses the UIR3 block", magic == LEGACY_SHARED_MAGIC, fatal=True)
        stub_bytes = shell[stub_ip:iret_ip + 7]  # IRET followed by POPF and the indirect far jump.
        self.check("live opcodes, shared IRQ block and saved peer vector",
                   self.memory(self.compare, 7) == cmp_bytes
                   and self.memory(self.stub, len(stub_bytes)) == stub_bytes
                   and (magic == LEGACY_SHARED_MAGIC or self.stage7)
                   and shared & (1 << IRQ_LINE) and old == self.peer()["vector"], fatal=True)
        # The core's IRQ state is the unique aligned {b, on, adm[0], ...}
        # instance in the loaded RDCI image. Its b is the shell's linear
        # IRQ block address (rdcuirq.h and rdcu_irq_plan).
        pd = struct.unpack("<I", self.memory(base + offsets["pd_phys"], 4))[0]
        header = Path(self.a.driver, "RDCUCORE.BIN").read_bytes()[:64]
        total = struct.unpack_from("<I", header, 12)[0] - 0x80004000
        self.check("loaded core image range", header[:4] == b"RDCI" and 0 < total < 0x7fc000
                   and 0x100000 <= pd < 0x2000000 and pd % 4096 == 0
                   and pd + 0x4000 + total <= 0x2000000, fatal=True)
        image = self.memory(pd + 0x4000, total)
        prefix = struct.pack("<III", self.block, 1, 3 << 3)
        hits = [m.start() for m in re.finditer(re.escape(prefix), image) if m.start() % 4 == 0]
        detail.update(core_phys=pd + 0x4000, core_total=total, state_offsets=hits)
        self.check("unique live core IRQ state", image[:16] == header[:16] and len(hits) == 1
                   and hits[0] + 44 + 4 * 64 <= total
                   and struct.unpack_from("<I", image, hits[0] + 40)[0] == 1, fatal=True)
        # 44 bytes before three 16-u32 arrays (claims, unclaimed, calls),
        # then claimed[11]. See rdcuirq.h, struct rdcu_irq_state.
        self.claims = pd + 0x4000 + hits[0] + 44 + 3 * 64 + IRQ_LINE * 4
        detail["claimed_phys"] = self.claims
        if self.stage7:
            # Two 16-byte vectors (owed and why) follow claimed[]. The next
            # 16 dwords name the hold generation last attempted on each line.
            self.tried_hold = self.claims + 64 + 32
            self.hold_attempts = self.tried_hold + 2 * 64
            detail["tried_hold_phys"] = self.tried_hold
            detail["hold_attempts_phys"] = self.hold_attempts

    def finished(self):
        ctl = self.ctl()
        if ctl["phase"] == 3:
            self.detail["timed_out_mailbox"] = ctl
            raise ValueError("Foreground timed out waiting for PCI assertions")
        return ctl if ctl["phase"] == 2 else None

    def enter(self, gdb):
        gdb.point(self.idle)
        gdb.send("c")
        gdb.hit(self.idle)

    def command(self, gdb, value):
        # The CPU is stopped at foreground idle. The first byte is the
        # operation, the second clears the previous completion.
        gdb.write(self.mailbox, bytes((value, 0)))
        gdb.send("c")

    def sample(self):
        self.rig.q.cmd("stop")
        try:
            return self.snapshot()
        finally:
            self.rig.q.cmd("cont")

    def action(self, label, action):
        self.rig.q.cmd("stop")
        held = self.stage7 and action in (4, 6)
        with Debugger(self.rig, label) as gdb:
            if held:
                original, _ = self.begin_forced_hold(gdb, label + " from HELD")
            self.enter(gdb)
            gdb.point(self.done)
            self.command(gdb, action)
            gdb.hit(self.done)
            self.detail[label] = dict(self.snapshot(), ctl=self.ctl())
            if held:
                gdb.write(self.req, original)
        if held:
            self.rig.key("a", False)
        return self.detail[label]

    def send_serial(self, label, value):
        self.serial.sendall(bytes((value,)))
        self.detail.setdefault("serial_tx", []).append(dict(trial=label, value=value))

    def trial(self, label, sources, value=0, force=False, live=True):
        data = self.detail["trials"][label] = {}
        key = bool(sources & 2)
        peer = bool(sources & 1)
        self.rig.q.cmd("stop")
        makes = len(trace_makes(self.rig.trace))
        with Debugger(self.rig, label) as gdb:
            self.enter(gdb)
            before = data["before"] = self.snapshot()
            self.check(label + " starts with both functions quiet and masks open",
                       not self.asserts(before["xhci_cs"]) and not self.asserts(before["peer_cs"])
                       and before["masks"] == [0, 0], fatal=True)
            if live:
                self.check(label + " starts with a live RDC line", before["rdc"]["state"] == 3
                           and not before["xhci_cs"] & PCI_COMMAND_GATE, fatal=True)
            gdb.point(self.gated)
            self.command(gdb, sources)
            self.wait(label + " gate armed", lambda: self.ctl()["phase"] == 1)
            if peer:
                self.send_serial(label, value)
            if key:
                self.rig.key("a", True)
            gdb.hit(self.gated, if_clear=True)
            pending = data["pending"] = self.snapshot()
            data["gated_mailbox"] = self.ctl()
            self.check(label + " selected PCI pins pending with IF clear",
                       self.asserts(pending["peer_cs"]) == peer and self.asserts(pending["xhci_cs"]) == key
                       and pending["slave_irr"] is not None and pending["slave_irr"] & IRQ_SLAVE_BIT
                       and pending["peer"]["count"] == before["peer"]["count"], fatal=True)
            if force:
                gdb.point(self.compare)
                gdb.send("c")
                gdb.hit(self.compare, if_clear=True)
                entry = data["request_comparison"] = self.snapshot()
                original = self.memory(self.req, 4)
                data["request_original"] = original.hex()
                self.check(label + " owned RDC assertion at request comparison",
                           self.asserts(entry["xhci_cs"]) and self.asserts(entry["peer_cs"])
                           and original == bytes(4), fatal=True)
                gdb.point(self.iret)
                gdb.write(self.req, struct.pack("<I", 1))
            elif key:
                gdb.point(self.iret)
            peer_vector = before["peer"]["vector"]
            peer_entry = (peer_vector >> 16) * 16 + (peer_vector & 0xffff)
            if not key:
                gdb.point(peer_entry)
            gdb.send("c")
            if key:
                # Restore as soon as QEMU stops, before checking the return
                # address or permitting any more guest execution.
                gdb.hit(self.iret, if_clear=True, restore=(self.req, original) if force else None)
                if force:
                    data["request_restored"] = self.memory(self.req, 4).hex()
                first = data["rdc_iret"] = self.snapshot()
                self.check(label + " RDC returned before the peer serviced RX",
                           first["peer"]["count"] == before["peer"]["count"]
                           and self.asserts(first["peer_cs"]) == peer
                           and ((first["uart_iir"] & 15) == 4) == peer)
                self.check(label + " RDC claimed at first return" if not force else label + " gate closed at first return",
                           (first["rdc"]["claimed"] > before["rdc"]["claimed"])
                           if not force else self.giveup(before, first, data))
                gdb.point(peer_entry if peer else self.done)
                gdb.send("c")
            if peer:
                gdb.hit(peer_entry)
                delivery = data["peer_handler_entry"] = self.snapshot()
                self.check(label + " peer received the next delivery with its byte pending",
                           delivery["peer"]["count"] == before["peer"]["count"]
                           and self.asserts(delivery["peer_cs"]) and delivery["uart_iir"] & 15 == 4
                           and delivery["slave_isr"] is not None and delivery["slave_isr"] & IRQ_SLAVE_BIT)
                gdb.point(self.done)
                gdb.send("c")
            gdb.hit(self.done)
            data["foreground_return"] = self.ctl()
        if peer:
            self.wait(label + " serial receive", lambda: self.peer()["count"] > before["peer"]["count"])
        if key:
            self.wait(label + " HID make", lambda: len(trace_makes(self.rig.trace)) > makes)
        after = data["after"] = self.sample()
        if key:
            self.rig.key("a", False)
            time.sleep(0.35)  # finish the release before taking another baseline
        self.check(label + " expected byte and exact peer count",
                   after["peer"]["count"] == before["peer"]["count"] + peer
                   and (not peer or after["peer"]["last"] == value))
        self.check(label + " peer INTx cleared and both masks stayed open",
                   not self.asserts(after["peer_cs"]) and after["masks"] == [0, 0]
                   and (after["peer_cs"] & 0xffff) == (before["peer_cs"] & 0xffff))
        if peer:
            self.check(label + " shared IRQ deasserted after peer service",
                       after["slave_irr"] is not None and not (after["slave_irr"] & 8))
        if live:
            rd0, rd1 = before["rdc"], after["rdc"]
            self.check(label + " expected RDC deltas", rd1["taken"] > rd0["taken"]
                       and rd1["chained"] == rd0["chained"] + peer
                       and (rd1["claimed"] > rd0["claimed"] if key and not force else rd1["claimed"] == rd0["claimed"]))
        return after

    def giveup(self, before, first, data):
        gated_command = (before["xhci_cs"] & 0xffff) | PCI_COMMAND_GATE
        return ((first["xhci_cs"] & 0xffff) == gated_command
                and first["rdc"]["state"] == 4 and first["rdc"]["held"] == 1
                and first["rdc"]["claimed"] == before["rdc"]["claimed"]
                and first["peer_cs"] & 0xffff == before["peer_cs"] & 0xffff
                and first["masks"] == [0, 0] and first["slave_irr"] is not None and first["slave_irr"] & 8
                and data["request_restored"] == data["request_original"])

    def hold_snapshot(self, label, gdb, reason):
        gdb.hit(self.iret, if_clear=True)
        held = self.detail[label] = self.snapshot()
        self.check(label + " published HELD with its gate closed and the PIC open",
                   held["rdc"]["state"] == HELD and held["rdc"]["held"] == reason
                   and held["xhci_cs"] & PCI_COMMAND_GATE and held["masks"] == [0, 0]
                   and held["slave_isr"] is not None and not (held["slave_isr"] & IRQ_SLAVE_BIT), fatal=True)
        return held

    def peer_pending(self, label, gdb, baseline, value):
        vector = baseline["peer"]["vector"]
        entry = (vector >> 16) * 16 + (vector & 0xffff)
        gdb.point(entry)
        self.send_serial(label, value)
        gdb.send("c")
        gdb.hit(entry)
        pending = self.detail[label] = self.snapshot()
        self.check(label + " reached the peer handler while the hold remained in force",
                   pending["rdc"]["state"] == HELD and pending["rdc"]["holds"] == baseline["rdc"]["holds"]
                   and pending["xhci_cs"] & PCI_COMMAND_GATE and pending["masks"] == [0, 0]
                   and pending["peer"]["count"] == baseline["peer"]["count"] and pending["uart_iir"] & 15 == 4,
                   fatal=True)

    @staticmethod
    def peer_received(peer, count, value):
        return peer["count"] == count + 1 and peer["last"] == value

    def serial_after(self, label, count, value, state):
        self.send_serial(label, value)
        self.wait(label, lambda: self.peer()["count"] >= count + 1)
        after = self.detail[label] = self.sample()
        self.check(label + " delivered exactly the selected byte with the PIC open",
                   self.peer_received(after["peer"], count, value)
                   and after["masks"] == [0, 0] and after["rdc"]["state"] == state)
        return after

    def prompt(self):
        def at_prompt():
            return next((r for r in reversed(self.rig.screen()) if r.strip()), "").rstrip().endswith(">")
        self.wait("COMMAND.COM at its prompt", at_prompt)
        self.peer_addr = self.wait("PEERIRQ resident address", lambda: self.peer_address(self.rig.log()))
        self.symbols(0)
        self.serial = socket.create_connection(("127.0.0.1", self.a.port + 2), timeout=10)
        make_p = 0x19
        makes = len(trace_makes(self.rig.trace, make_p))
        self.rig.q.cmd("stop")
        with Debugger(self.rig, "prompt hold and release") as gdb:
            route = self.detail["prompt_routing"] = self.pci_registers((
                ("xhci_il", 0x8000183C), ("peer_il", 0x8000383C), ("pirq", 0x80000860)))
            self.check("prompt fixture uses INTA, PIRQ C and level IRQ 11",
                       route["xhci_il"] & 0xffff == route["peer_il"] & 0xffff == 0x010B
                       and (route["pirq"] >> 16) & 0xff == IRQ_LINE
                       and self.io(0x4D1) & IRQ_SLAVE_BIT, fatal=True)
            before = self.detail["prompt_before"] = self.snapshot()
            peer = before["peer"]
            self.check("PEERIRQ is resident, hooked and its UART is ready for receive",
                       peer["ready"] == 1 and peer["vector"] not in (0, peer["old_vector"])
                       and peer["bar"] != 0 and self.io(peer["bar"] + 1) == 1, fatal=True)
            attempts = struct.unpack("<I", self.memory(self.hold_attempts, 4))[0]
            self.check("prompt starts with shared RDC delivery LIVE",
                       before["rdc"]["state"] == LIVE and before["masks"] == [0, 0]
                       and not (before["xhci_cs"] & PCI_COMMAND_GATE), fatal=True)
            gdb.point(self.compare)
            gdb.send("c")
            self.rig.hmp("sendkey p")
            gdb.hit(self.compare, if_clear=True)
            cause = self.detail["prompt_cause"] = self.snapshot()
            self.check("the USB keyboard raised xHCI INTx", self.asserts(cause["xhci_cs"]), fatal=True)
            gdb.point(self.iret)
            gdb.send("c")
            held = self.hold_snapshot("prompt stub return", gdb, 2)
            self.peer_pending("serial during prompt hold", gdb, held, 0x61)
            gdb.watch(self.line_state, 1)
            gdb.send("c")
            gdb.watched(self.line_state, 1)
            after = self.detail["worker release"] = self.snapshot()
            attempt = struct.unpack("<I", self.memory(self.tried_hold, 4))[0]
            total = struct.unpack("<I", self.memory(self.hold_attempts, 4))[0]
            self.check("prompt returned to LIVE after one recovery attempt without an IRQ claim",
                       after["rdc"]["state"] == LIVE and after["rdc"]["claimed"] == held["rdc"]["claimed"]
                       and attempt == held["rdc"]["holds"] and total - attempts == 1
                       and not (after["xhci_cs"] & PCI_COMMAND_GATE)
                       and after["masks"] == [0, 0]
                       and self.peer_received(after["peer"], held["peer"]["count"], 0x61), fatal=True)
        self.wait("USB injection at the prompt", lambda: len(trace_makes(self.rig.trace, make_p)) > makes)
        self.serial_after("serial after prompt rearm", held["peer"]["count"] + 1, 0x62, LIVE)
        self.prompt_trial(attempts, before["rdc"]["holds"])

    def prompt_trial(self, attempts, starting_holds):
        # The key that provoked the hold already typed the name of P.BAT.
        self.rig.hmp("sendkey ret")
        time.sleep(0.16)

        def command_rows():
            rows = [row.strip() for row in self.rig.screen()]
            return rows if any(re.search(r">\s*p$", row, re.I) for row in rows) else None

        self.detail["prompt command screen"] = self.wait("p typed at the DOS prompt", command_rows)
        # PEERCTL announces its segment on E9h, which fixture() checks.
        self.fixture()
        prompt_attempts = struct.unpack("<I", self.memory(self.hold_attempts, 4))[0]
        prompt_holds = self.counts()["holds"] - starting_holds
        self.detail["prompt hold attempts"] = dict(start=attempts, before_trial=prompt_attempts)
        # The eighth hold gives up without another release attempt.
        self.check("prompt typing stayed within the seven-release budget",
                   prompt_attempts - attempts <= 7 and prompt_holds <= 7, fatal=True)
        self.trial("RDC IRQ claim after leaving the prompt", 2)

    def begin_forced_hold(self, gdb, label):
        self.enter(gdb)
        gdb.point(self.gated)
        self.command(gdb, 2)
        self.wait(label + " gate armed", lambda: self.ctl()["phase"] == 1)
        self.rig.key("a", True)
        gdb.hit(self.gated, if_clear=True)
        gdb.point(self.compare)
        gdb.send("c")
        gdb.hit(self.compare, if_clear=True)
        original = self.memory(self.req, 4)
        self.check(label + " starts with a clear request", original == bytes(4), fatal=True)
        gdb.point(self.iret)
        gdb.write(self.req, struct.pack("<I", 1))
        gdb.send("c")
        return original, self.hold_snapshot(label, gdb, 1)

    def runaway(self):
        n0 = len(self.rig.log())
        self.rig.q.cmd("stop")
        with Debugger(self.rig, "runaway hold") as gdb:
            original, held = self.begin_forced_hold(gdb, "runaway stub return")
            self.peer_pending("serial during runaway hold", gdb, held, 0x63)
            current = struct.unpack("<I", self.memory(self.irq0, 4))[0]
            age = (current - held["rdc"]["started"]) & 0xffffffff
            for tick in range(age + 1, 18):
                gdb.watch(self.irq0, 4)
                gdb.send("c")
                gdb.watched(self.irq0, 4)
                current = struct.unpack("<I", self.memory(self.irq0, 4))[0]
                self.check("runaway remains HELD before age 18",
                           (current - held["rdc"]["started"]) & 0xffffffff == tick
                           and self.counts()["state"] == HELD, fatal=True)
            gdb.watch(self.line_state, 1)
            gdb.send("c")
            gdb.watched(self.line_state, 1)
            expired = self.detail["runaway expiry"] = self.snapshot()
            tick = struct.unpack("<I", self.memory(self.irq0, 4))[0]
            self.check("runaway expires at IRQ0 age 18 with RDC gated and the peer open",
                       (tick - held["rdc"]["started"]) & 0xffffffff == 18 and expired["rdc"]["state"] == GIVENUP
                       and expired["xhci_cs"] & PCI_COMMAND_GATE and expired["masks"] == [0, 0]
                       and expired["rdc"]["claimed"] == held["rdc"]["claimed"]
                       and expired["peer"]["count"] == held["peer"]["count"] + 1 and expired["peer"]["last"] == 0x63)
            gdb.write(self.req, original)
            self.check("runaway restored the exact request", self.memory(self.req, 4) == original)
        self.rig.key("a", False)
        self.wait("runaway worker move to polling", lambda: re.search(
            r"irq: line given up, PIC open, its controllers polled: line 11, why 4, count 1"
            r"[\s\S]*?irq: moved to polling", self.rig.log()[n0:]))
        after = self.serial_after("serial after expiry", expired["peer"]["count"], 0x64, GIVENUP)
        makes = len(trace_makes(self.rig.trace))
        self.rig.key("a", True)
        self.wait("post-expiry USB polling input", lambda: len(trace_makes(self.rig.trace)) > makes)
        self.rig.key("a", False)
        polled = self.detail["post-expiry polling"] = self.sample()
        self.check("safe hooks leave the line given up, gated and polled",
                   polled["rdc"]["state"] == GIVENUP and polled["xhci_cs"] & PCI_COMMAND_GATE
                   and polled["rdc"]["claimed"] == after["rdc"]["claimed"] == expired["rdc"]["claimed"])
        self.leave_foreground()

    def active(self):
        self.trial("peer only", 1, 0x41)
        self.trial("USB only", 2)
        self.trial("both", 3, 0x42)
        n0 = len(self.rig.log())
        self.trial("forced request fallback", 3, 0x43, force=True)
        self.wait("worker move to polling", lambda: re.search(
            r"irq: moved to polling\b", self.rig.log()[n0:]))
        log = self.rig.log()[n0:]
        self.check("worker logged shared give-up and controller polling",
                   "dos: irq: line given up, PIC open, its controllers polled" in log
                   and "irq: moved to polling" in log)
        after = self.trial("peer after fallback", 1, 0x44, live=False)
        self.check("xHCI remains gated during post-fallback serial receive",
                   after["xhci_cs"] & PCI_COMMAND_GATE)
        before = len(trace_makes(self.rig.trace))
        self.rig.key("a", True)
        self.wait("post-fallback polled HID make", lambda: len(trace_makes(self.rig.trace)) > before)
        self.rig.key("a", False)
        self.detail["polling_hid"] = self.sample()
        self.check("USB HID delivered in polling without an RDC claim",
                   self.detail["polling_hid"]["rdc"]["claimed"] == after["rdc"]["claimed"]
                   and self.detail["polling_hid"]["xhci_cs"] & PCI_COMMAND_GATE)

    def polling_storage(self):
        after = self.detail["polling_storage"] = self.sample()
        self.check("stick copies ran in polling without an RDC claim",
                   after["xhci_cs"] & PCI_COMMAND_GATE and after["rdc"]["claimed"] ==
                   self.detail["polling_hid"]["rdc"]["claimed"])

    def leave_foreground(self):
        # Termination does not return to the mailbox loop.
        self.rig.q.cmd("stop")
        with Debugger(self.rig, "leave foreground") as gdb:
            self.enter(gdb)
            gdb.write(self.mailbox, b"\x08\x00")
        self.wait("foreground exit to DOS", lambda: "PEERCTL END" in self.rig.log())

    def handoff_quiet(self, snapshot):
        if self.stage7:
            return not snapshot["rdc"]["hold_gates"] and not self.asserts(snapshot["xhci_cs"])
        return bool(snapshot["xhci_cs"] & PCI_COMMAND_GATE)

    def handoff(self):
        self.trial("USB before handoff", 2)
        n0 = len(self.rig.log())
        handed = self.action("1605h", 4)
        self.check("1605h accepted with the cascade and peer line open",
                   handed["ctl"]["win_cx"] == 0 and handed["masks"] == [0, 0]
                   and handed["rdc"]["state"] == 5 and self.handoff_quiet(handed))
        self.trial("peer after 1605h", 1, 0x51, live=False)
        self.wait("BIOS event wait after 1605h", lambda: self.ctl()["event"] & 0x80, timeout=35)
        self.check("BIOS event wait completed with carry clear", self.ctl()["wait_cf"] == 0)
        self.action("1606h", 5)
        self.wait("retake delivery", lambda: re.search(
            r"dos: irq: line unmasked, delivered: line 11\b", self.rig.log()[n0:]))
        self.trial("peer after 1606h", 1, 0x52)
        # IRQ delivery can be retaken before the restarted keyboard is bound.
        self.wait("USB keyboard after 1606h", lambda: re.search(
            r"hid [0-9A-Fa-f:]+ interface [0-9]+: keyboard\b", self.rig.log()[n0:]))
        self.trial("USB after 1606h", 2)
        log = self.rig.log()[n0:]
        self.check("shared handoff and retake logged in order", re.search(
            r"dos: irq: lines let go, shared lines left open, handed over[^\n]*\n"
            r"[\s\S]*?dos: irq: lines taken again[^\n]*\n"
            r"[\s\S]*?dos: irq: line unmasked, delivered: line 11\b", log))
        self.restart_cases()

    def restart_vector(self, label, before, after):
        wanted = after["peer"]["vector"] if before["irq_vector"] == self.stub_vector() else before["irq_vector"]
        self.check(label + " respects IVT ownership and preserves the peer chain",
                   before["irq_vector"] is not None and after["irq_vector"] == wanted
                   and after["rdc"]["old_vector"] == after["peer"]["vector"]
                   and after["masks"] == [0, 0] and self.handoff_quiet(after))

    def stub_vector(self):
        return (self.shell_segment << 16) | (self.stub - self.shell_segment * 16)

    def restart_cases(self):
        before = self.sample()
        start = len(self.rig.log())
        kbd = self.action("RTCSTOP K intercept", 6)
        self.restart_vector("keyboard restart", before, kbd)
        self.check("keyboard intercept reached the closed restart gate", re.search(
            r"shell: restart: stopping for a restart[\s\S]*?shell: restart: stopped; the gate closed",
            self.rig.log()[start:]) is not None)
        self.trial("peer after keyboard restart", 1, 0x53, live=False)
        # A fresh boot makes INT 19h exercise its own live stop, rather than
        # arriving with the keyboard intercept's gate already closed.
        self.detail["first_boot"] = dict(peer_mailbox=self.peer_addr, shell_segment=self.shell_segment)
        self.serial.close()
        self.serial = None
        start = len(self.rig.log())
        self.rig.q.cmd("system_reset")
        self.wait("fresh shell after keyboard restart",
                  lambda: "dos: worker: started, on the host contract" in self.rig.log()[start:], timeout=120)
        self.check("fresh DOS startup marker for INT 19h", self.rig.wait_rows(H.MARK, 180), fatal=True)

        self.fixture(start)
        self.trial("peer before INT 19h", 1, 0x54)
        before = self.sample()
        entry, chain = self.rig.int19_addresses(self.shell_segment)
        self.rig.q.cmd("stop")
        with Debugger(self.rig, "RTCSTOP B INT 19h") as gdb:
            if self.stage7:
                original, _ = self.begin_forced_hold(gdb, "INT 19h from HELD")
            self.enter(gdb)
            gdb.point(entry)
            gdb.point(chain)
            self.command(gdb, 7)
            gdb.hit(entry)
            self.detail["int19_entry"] = self.snapshot()
            gdb.send("c")
            gdb.hit(chain)
            stopped = self.detail["int19_before_bios"] = self.snapshot()
            if self.stage7:
                gdb.write(self.req, original)
            self.restart_vector("INT 19h", self.detail["int19_entry"], stopped)
            self.check("peer byte remained recorded up to the BIOS chain",
                       stopped["peer"]["count"] == before["peer"]["count"] and stopped["peer"]["last"] == 0x54)
            log = self.rig.log()[start:]
            self.check("INT 19h stopped before BIOS restart", re.search(
                r"shell: restart: INT 19h:[\s\S]*?shell: restart: stopped; the gate closed", log))

    def run(self):
        try:
            if self.a.share_case == "prompt":
                self.prompt()
                self.leave_foreground()
                return
            self.fixture()
            if self.a.share_case == "runaway":
                self.runaway()
            elif self.a.share_case == "active":
                self.active()
                self.leave_foreground()
            elif self.a.share_case == "handoff":
                self.handoff()
            else:
                before = len(trace_makes(self.rig.trace))
                self.rig.key("a", True)
                self.wait("passive polled HID make", lambda: len(trace_makes(self.rig.trace)) > before)
                self.rig.key("a", False)
                self.check("passive control delivered HID by polling", True)
        except (OSError, ValueError, RuntimeError, EOFError):
            if hasattr(self, "mailbox"):
                try:
                    self.detail["mailbox_at_failure"] = self.ctl()
                except (OSError, ValueError, RuntimeError, EOFError):
                    pass
            raise
        finally:
            if self.serial is not None:
                self.serial.close()


class DiskView:
    """The run's disk as a file for pyfatfs: the base image's bytes (a raw
    image, never written), under what the run's qcow2 overlay holds (from
    qemu-img map, read once), under what is written here, kept in memory until
    commit() writes it into the overlay with qemu-img. So the base image is not
    copied: the run's disk is the overlay."""

    def __init__(self, base, overlay, qemu_img):
        self.name = overlay
        self.overlay, self.qemu_img = overlay, qemu_img
        self.base = open(base, "rb")
        self.size = os.path.getsize(base)
        self.ov = open(overlay, "rb")
        self.ext = []
        for e in json.loads(subprocess.check_output([qemu_img, "map", "--output=json", overlay])):
            if e.get("depth", 0) == 0:
                self.ext.append((e["start"], e["length"], e.get("offset") if e.get("data") else None))
        self.dirty = {}
        self.pos = 0

    def readable(self):
        return True

    def writable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, off, whence=0):
        self.pos = off if whence == 0 else self.pos + off if whence == 1 else self.size + off
        return self.pos

    def truncate(self, n=None):
        return self.size

    def flush(self):
        pass

    def close(self):
        # what was written stays in self.dirty for commit(); the files are let go,
        # so that the run can delete the overlay
        self.ov.close()
        self.base.close()

    def _under(self, off, n):
        """n bytes at off as the overlay and the base hold them"""
        buf = bytearray(n)
        self.base.seek(off)
        b = self.base.read(n)
        buf[:len(b)] = b
        for s, ln, hoff in self.ext:
            lo, hi = max(s, off), min(s + ln, off + n)
            if lo >= hi:
                continue
            if hoff is None:
                buf[lo - off:hi - off] = bytes(hi - lo)
            else:
                self.ov.seek(hoff + lo - s)
                buf[lo - off:hi - off] = self.ov.read(hi - lo)
        return buf

    def read(self, n=-1):
        if n is None or n < 0:
            n = self.size - self.pos
        n = max(0, min(n, self.size - self.pos))
        buf = self._under(self.pos, n)
        if self.dirty:
            for sec in range(self.pos // SECTOR, (self.pos + n + SECTOR - 1) // SECTOR):
                d = self.dirty.get(sec)
                if d is None:
                    continue
                lo, hi = max(sec * SECTOR, self.pos), min(sec * SECTOR + SECTOR, self.pos + n)
                buf[lo - self.pos:hi - self.pos] = d[lo - sec * SECTOR:hi - sec * SECTOR]
        self.pos += n
        return bytes(buf)

    def write(self, data):
        data = bytes(data)
        off, i = self.pos, 0
        while i < len(data):
            sec = (off + i) // SECTOR
            within = (off + i) % SECTOR
            take = min(SECTOR - within, len(data) - i)
            cur = self.dirty.get(sec)
            if cur is None:
                cur = bytearray(self._under(sec * SECTOR, SECTOR)) if take < SECTOR else bytearray(SECTOR)
            cur[within:within + take] = data[i:i + take]
            self.dirty[sec] = cur
            i += take
        self.pos += len(data)
        return len(data)

    def commit(self, tmpdir):
        """the sectors written here, in runs, into the overlay"""
        runs, secs = [], sorted(self.dirty)
        for s in secs:
            if runs and runs[-1][0] + len(runs[-1][1]) == s:
                runs[-1][1].append(s)
            else:
                runs.append((s, [s]))
        self.ov.close()
        self.base.close()
        # each run through a raw window of the overlay (qemu-img convert -n): qemu-io's
        # write -s reads its file in text mode on Windows and stops at a byte 1Ah
        p = os.path.join(tmpdir, "run.bin")
        for s, ss in runs:
            with open(p, "wb") as f:
                for x in ss:
                    f.write(self.dirty[x])
            subprocess.check_call([self.qemu_img, "convert", "-n", "-f", "raw", p, "--target-image-opts",
                                   "driver=raw,offset=%d,size=%d,file.driver=qcow2,file.file.filename=%s"
                                   % (s * SECTOR, len(ss) * SECTOR, self.overlay)])
        os.remove(p)
        self.dirty = {}


def fat_on(view, read_only=False):
    """pyfatfs on a DiskView: its PyFat is given the view as its file"""
    from pyfatfs.PyFat import PyFat
    from pyfatfs.PyFatFS import PyFatFS
    view.seek(0)
    mbr = view.read(SECTOR)
    offset = int.from_bytes(mbr[446 + 8:446 + 12], "little") * SECTOR
    orig = PyFat.open

    def op(self, filename, read_only=False):
        r = self.set_fp(view)
        self.is_read_only = read_only
        return r
    PyFat.open = op
    try:
        return PyFatFS(view.name, offset=offset, read_only=read_only)
    finally:
        PyFat.open = orig


def trace_makes(path, make=MAKE_A):
    """the host's time (seconds since the epoch) of each selected make byte written
    to the keyboard controller right after command D2h"""
    out = []
    try:
        with open(path, "r", errors="replace") as f:
            lines = f.read().splitlines()
    except OSError:
        return out
    d2 = False
    for ln in lines:
        m = re.match(r"(\S+)Z (\S+) 0x([0-9a-f]+)", ln)
        if not m:
            continue
        ev, val = m.group(2), int(m.group(3), 16)
        if ev == "pckbd_kbd_write_command":
            d2 = val == 0xD2
        elif ev == "pckbd_kbd_write_data":
            if d2 and val == make:
                t = datetime.datetime.strptime(m.group(1), "%Y-%m-%dT%H:%M:%S.%f")
                out.append(t.replace(tzinfo=datetime.timezone.utc).timestamp())
            d2 = False
    return out


def stats(xs):
    if not xs:
        return None
    s = sorted(xs)
    n = len(s)
    return dict(n=n, min=round(s[0], 1), median=round(s[n // 2], 1), mean=round(sum(s) / n, 1),
                p90=round(s[min(n - 1, int(n * 0.9))], 1), max=round(s[-1], 1))


class Tail(threading.Thread):
    """the capture of port E9h read as it grows: each whole line with the
    host's time at which it was first seen"""

    def __init__(self, path):
        super().__init__(daemon=True)
        self.path = path
        self.lines = []
        self.stop = False

    def run(self):
        pos, buf = 0, b""
        while not self.stop:
            try:
                with open(self.path, "rb") as f:
                    f.seek(pos)
                    b = f.read()
            except OSError:
                b = b""
            now = time.time()
            if b:
                pos += len(b)
                buf += b
                while b"\n" in buf:
                    ln, buf = buf.split(b"\n", 1)
                    self.lines.append((now, ln.decode("ascii", "replace").rstrip()))
            time.sleep(0.02)


def boot_batch(system, share_case):
    batch = H.autoexec(system)
    if share_case in ("active", "handoff", "runaway"):
        # Typing the command through USB can interrupt DOS during line editing.
        batch += "C:\\RDCU\\PEERCTL\r\n"
    elif share_case == "prompt":
        batch += "PATH C:\\RDCU;" + H.SYSTEMS[system]["path"] + "\r\n"
    return batch


def windows_irq_lifecycle(mode, line, running, after):
    """Judge the two parts of a real Windows session on either side of Alt+F4."""
    mask = "%08x" % (1 << line)
    letgo = "dos: irq: lines let go, masked as found, handed over: lines " + mask
    retake = "dos: irq: lines taken again, unmasked at the next pass: lines " + mask
    live = "dos: irq: line unmasked, delivered: line %d, controllers switched on 1" % line
    during, ended = running.splitlines(), after.splitlines()
    if mode == "s":
        changes = ("dos: irq: lines let go", "dos: irq: lines taken again", live)
        return {"controller IRQ kept across Windows": not any(
            row.startswith(changes) for row in during + ended)}
    return {
        "controller IRQ released before exit": letgo in during and retake not in during and live not in during,
        "controller IRQ retaken and delivered after exit": letgo not in ended and
        bool(re.search(r"^" + re.escape(retake) + r"$[\s\S]*?^" + re.escape(live) + r"$",
                       "\n".join(ended), re.M)),
    }


def irq_line_figures(log, line):
    figures = re.findall(
        r"irq: line %d, state 3, taken (\d+), spurious \d+, chained \d+, "
        r"held (\d+), refused \d+, calls (\d+), claimed (\d+)\r?\n" % line, log)
    if not figures:
        return None
    return dict(zip(("taken", "held", "calls", "claimed"), map(int, figures[-1])))


def new_irq_claim(before, after):
    return before is not None and after is not None and all(
        after[key] > before[key] for key in ("taken", "calls", "claimed"))


def pic_irq_count(info, line):
    pic = info.partition("IRQ statistics for isa-i8259:")[2].split("IRQ statistics for", 1)[0]
    count = re.search(r"^\s*%d:\s+(\d+)\s*$" % line, pic, re.M)
    return int(count.group(1)) if count else 0


class Base:
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.run)
        os.makedirs(self.dir, exist_ok=True)
        self.disk = os.path.join(self.dir, "disk.qcow2")
        self.stick = os.path.join(self.dir, "stick.img")
        self.e9 = os.path.join(self.dir, "e9.log")
        self.trace = os.path.join(self.dir, "kbc.trace")
        self.res = dict(system=a.system, mem=a.mem, hc=a.hc, cpu=a.cpu, share=a.share,
                        config_extra=a.config_extra, ps2=a.ps2, checks={}, latency={}, copies={})
        self.sent = {}

    def log(self):
        try:
            with open(self.e9, "rb") as f:
                return f.read().decode("ascii", "replace")
        except OSError:
            return ""

    def screen(self):
        return H.screen_text(self.q, os.path.join(self.dir, "poll.vga"))

    def keep(self, label):
        txt = self.screen()
        if self.a.check_irq:
            self.q.cmd("screendump", filename=os.path.join(self.dir, label + ".png"), format="png")
        with open(os.path.join(self.dir, label + ".txt"), "w", newline="\r\n", encoding="ascii",
                  errors="replace") as f:
            f.write("\n".join(txt) + "\n")
        return txt

    def hmp(self, line):
        return self.q.cmd("human-monitor-command", **{"command-line": line})

    def wait_rows(self, want, timeout):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if any(want in r for r in self.screen()):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.3)
        return False

    def key(self, qcode, down, display=None):
        target = {"device": display} if display else {}
        self.q.cmd("input-send-event", events=[{"type": "key", "data": {
            "down": down, "key": {"type": "qcode", "data": qcode}}}], **target)

    def clock_checks(self):
        """RTCCHK.COM's line against the host's clock and the waits' lengths"""
        c = self.res["checks"]
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "C:\\RDCU\\RTCCHK\n")
        line, t0 = None, time.time()
        while time.time() - t0 < 45 and not line:
            for r in self.screen():
                m = re.search(r"RTC=(\d\d)(\d\d)(\d\d) C=(\d) W86=([0-9A-F]{4}) C=(\d) W83=([0-9A-F]{4}) F=([0-9A-F]{2})"
                              r" ALM=([0-9A-F]{4}) C=(\d)", r)
                if m:
                    line = m
            time.sleep(0.2)
        now = time.gmtime()
        self.keep("rtcchk")
        if not line:
            c["RTCCHK: its line"] = False
            return
        g = line.groups()
        rtc = int(g[0]) * 3600 + int(g[1]) * 60 + int(g[2])
        host = now.tm_hour * 3600 + now.tm_min * 60 + now.tm_sec
        late = (host - rtc) % 86400
        w86, w83 = int(g[4], 16), int(g[6], 16)
        alm = int(g[8], 16)
        self.res["rtcchk"] = dict(line=line.group(0), host_minus_rtc_s=late, w86_ticks=w86, w83_ticks=w83,
                                  alarm_ticks=alm)
        # the line is seen 6 to 9 s after INT 1Ah was called (the two waits and the alarm)
        c["RTCCHK: the clock by INT 1Ah within 14 s of the host's"] = g[3] == "0" and late <= 14
        c["RTCCHK: the alarm of INT 1Ah 06h came after 2 to 4 s or a little more (36 to 110 ticks)"] = \
            g[9] == "0" and 36 <= alm <= 110
        # not shorter than asked; QEMU's RTC under TCG gives fewer than 1,024
        # interrupts a second, so the BIOS's count runs long there, with the
        # driver's faster poll or without it: the two are compared in the record
        c["RTCCHK: INT 15h 86h waited 2 s or more (35 to 64 ticks), carry clear"] = g[5] == "0" and 35 <= w86 <= 64
        c["RTCCHK: INT 15h 8300h set its flag after 1 s or more (17 to 32 ticks)"] = 17 <= w83 <= 32 and g[7] == "80"

    def busy_rate(self, tag, stay=31):
        """KWAIT B for stay seconds: the faster polls and the time in the image
        a second between two of the image's figure lines; presses meanwhile"""
        c = self.res["checks"]
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "C:\\RDCU\\KWAIT B\n")
        c["%s: KWAIT B begun" % tag] = self.wait_rows("KWAIT BEGUN", 20)
        time.sleep(1)
        tb0 = time.time()
        self.samples(tag)
        while time.time() - tb0 < stay:
            time.sleep(0.5)
        tb1 = time.time()
        self.q.keys("esc")
        c["%s: KWAIT B ended" % tag] = self.wait_rows("KWAIT ENDED", 20)
        time.sleep(1)
        fp = [(t, [int(x) for x in m.groups()]) for t, ln in self.tail.lines
              for m in [re.search(r"the faster poll \w+: made (\d+), held by the allowance (\d+); in calls into "
                                  r"the image (\d+) ms in all, (\d+) ms of it in faster polls", ln)]
              if m and tb0 + 2 < t < tb1]
        if len(fp) >= 2:
            dt = fp[-1][0] - fp[0][0]
            dv = [b - a for a, b in zip(fp[0][1], fp[-1][1])]
            self.res["driver_time_" + tag] = dict(seconds=round(dt, 2), faster_polls_per_second=round(dv[0] / dt, 1),
                                                  held_per_second=round(dv[1] / dt, 1),
                                                  ms_in_the_image_per_second=round(dv[2] / dt, 1))

    def dos_time(self):
        """the host's clock minus DOS's TIME, seconds to the hundredth, modulo
        the hour (the hour's form differs between systems)"""
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "TIME")
        time.sleep(0.5)
        self.q.keys("ret")
        m, t0 = None, time.time()
        while time.time() - t0 < 15 and not m:
            now = time.time()
            for r in self.screen():
                m = m or re.search(r"(\d{1,2})[:.](\d\d)[:.](\d\d)[.,](\d\d)", r)
            time.sleep(0.03)
        time.sleep(0.5)
        self.q.keys("ret")
        time.sleep(1)
        if not m:
            return None
        g = int(m.group(2)) * 60 + int(m.group(3)) + int(m.group(4)) / 100.0
        d = ((now % 3600) - g) % 3600
        return round(d - 3600 if d > 1800 else d, 2)

    def windows(self, mode):
        """Windows started from C:\\WINDOWS and left again; the shell's lines on
        port E9h meanwhile"""
        c = self.res["checks"]
        n0 = len(self.log())
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "C:\\WINDOWS\\WIN /%s\n" % mode.upper())
        time.sleep(100)
        try:
            self.q.cmd("screendump", filename=os.path.join(self.dir, "windows-%s.png" % mode), format="png")
        except RuntimeError:
            pass
        observation = None
        if self.a.check_irq:
            registers = []
            for _ in range(5):
                registers.append(self.hmp("info registers"))
                time.sleep(0.2)
            cr0 = [int(v, 16) for v in re.findall(r"\bCR0=([0-9a-f]+)", "\n".join(registers), re.I)]
            # With the raw DOS boot, only Windows puts the CPU in protected mode
            # here. Standard mode can also have paging on.
            required = 0x80000001 if mode == "3" else 1
            c["Windows /%s: CPU in the selected mode before exit" % mode.upper()] = any(
                (v & required) == required for v in cr0)
            observation = dict(registers=registers, pic_running=self.hmp("info pic"))
            self.res["windows_irq"] = observation
        text_rows = [r for r in self.screen() if r.strip()]
        self.res["windows_%s_text_rows_while_running" % mode] = text_rows[-3:]
        before_exit = self.log()
        self.q.keys("alt", "f4")
        time.sleep(3)
        self.q.keys("ret")
        back, t0 = False, time.time()
        while time.time() - t0 < 90 and not back:
            rows = [r for r in self.screen() if r.strip()]
            back = bool(rows) and rows[-1].rstrip().endswith(">")
            time.sleep(0.5)
        if back and observation is not None:
            # A protected-mode screen may leave DOS text in B8000h. Demand fresh
            # output from the command interpreter after the exit keystrokes.
            H.type_text(self.q, "ECHO RDCU-WIN-EXIT\n")
            deadline = time.monotonic() + 15
            back = False
            while time.monotonic() < deadline:
                if any(r.strip().upper() == "RDCU-WIN-EXIT" for r in self.screen()):
                    back = True
                    break
                time.sleep(0.3)
        self.keep("windows-%s-after" % mode)
        c["Windows /%s: the prompt back after Alt+F4" % mode.upper()] = back
        log = self.log()
        new = [ln for ln in log[n0:].splitlines() if "shell: rtc" in ln]
        self.res["windows_%s_rtc_lines" % mode] = new
        if mode == "3":
            running = before_exit[n0:] if observation is not None else log[n0:]
            after = log[len(before_exit):] if observation is not None else log[n0:]
            c["Windows /3: the RTC put back at its start"] = "shell: rtc put back" in running
            c["Windows /3: the RTC taken again at its end"] = "shell: rtc taken again" in after
        else:
            c["Windows /S: the RTC kept"] = not new
        if observation is not None:
            self.real_windows_irq(mode, n0, before_exit, back, observation)
        elif back:
            self.busy_rate("after_windows_" + mode)
            self.clock_checks()

    def windows_irq_probe(self, line, observation):
        c = self.res["checks"]
        # COMMAND.COM's prompt waits inside DOS. KWAIT B leaves InDOS clear
        # while the USB keyboard on the secondary display makes completions.
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "C:\\RDCU\\KWAIT B\n")
        begun = self.wait_rows("KWAIT BEGUN", 20)
        c["Windows IRQ: KWAIT B begun"] = begun
        if not begun:
            return False

        # Wait for a fresh live-line sample after exit. The worker prints
        # figures every 128 passes, roughly 13 seconds apart.
        since = len(self.log())
        before = None
        deadline = time.monotonic() + 30
        while before is None and time.monotonic() < deadline:
            before = irq_line_figures(self.log()[since:], line)
            time.sleep(0.3)
        irq_before = self.hmp("info irq")
        since = len(self.log())
        for _ in range(8):
            self.key("a", True, display="vga1")
            time.sleep(0.06)
            self.key("a", False, display="vga1")
            time.sleep(0.4)

        after = None
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            after = irq_line_figures(self.log()[since:], line)
            if new_irq_claim(before, after):
                break
            time.sleep(0.3)
        irq_after = self.hmp("info irq")
        observation.update(irq_before_workload=irq_before, irq_after_workload=irq_after,
                           figures_before_workload=before, figures_after_workload=after,
                           direct_delivery=new_irq_claim(before, after))
        c["Windows IRQ: PIC and core counted new interrupts after exit"] = (
            pic_irq_count(irq_after, line) > pic_irq_count(irq_before, line) and
            observation["direct_delivery"])
        self.q.keys("esc")
        ended = self.wait_rows("KWAIT ENDED", 20)
        c["Windows IRQ: KWAIT B ended"] = ended
        return ended

    def real_windows_irq(self, mode, start, before_exit, back, observation):
        c = self.res["checks"]
        found = self.irq_found(before_exit[:start])
        c["Windows IRQ: initial EHCI line identified"] = bool(found)
        self.res["info_irq_under_load"] = self.hmp("info irq")
        if not found:
            return
        line, original_mask = map(int, found.groups()[:2])
        running = before_exit[start:]
        observation["line"] = line
        observation["pic_mask_as_found"] = original_mask
        mask = self.irq_mask(observation["pic_running"], line)
        if mask is not None:
            c["Windows IRQ: PIC mask while Windows runs"] = mask == (original_mask if mode == "3" else 0)
        c["Windows IRQ: PIC and core counted new interrupts after exit"] = False
        letter = None
        copied = False
        if back and self.windows_irq_probe(line, observation):
            before_work = len(self.log())
            self.q.cmd("device_add", driver="usb-storage", id="devsp",
                       drive="sp", bus="hc0.0", port=self.sport)
            deadline = time.monotonic() + 40
            while time.monotonic() < deadline:
                part = re.search(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log()[before_work:])
                if part:
                    letter = part.group(1)
                    break
                time.sleep(0.3)
            if letter:
                copied = self.copy("Windows exit stick read", "COPY /B %s:\\S16M.BIN NUL" % letter, timeout=120)
        log = self.log()
        after = log[len(before_exit):]
        self.res["info_irq_under_load"] = self.hmp("info irq")
        observation["pic_after"] = self.hmp("info pic")
        observation["stick_letter"] = letter
        observation["lines_before_exit"] = [row for row in running.splitlines() if "irq:" in row or "shell: rtc" in row]
        observation["lines_after_exit"] = [row for row in after.splitlines() if "irq:" in row or "shell: rtc" in row]
        c.update(("Windows IRQ: " + key, ok) for key, ok in windows_irq_lifecycle(mode, line, running, after).items())
        c["Windows IRQ: PIC line open after exit"] = self.irq_mask(observation["pic_after"], line) == 0
        c["Windows IRQ: USB stick read after exit"] = copied

    def guest(self, cmd, want, label, timeout=60, prompt=None):
        """a command typed at the prompt; the screen's rows and the shell's RTC
        lines after it"""
        n0 = len(self.log())
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        before = self.screen()
        H.type_text(self.q, cmd + "\n")
        t0 = time.time()
        while time.time() - t0 < timeout:
            if H.command_matches(self.screen(), before, cmd.lower(), prompt=prompt, pattern=want):
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.3)
        rows = self.keep(label)
        ok = H.command_matches(rows, before, cmd.lower(), prompt=prompt, pattern=want, label=label)
        time.sleep(1)
        lines = [ln for ln in self.log()[n0:].splitlines() if "shell: rtc" in ln]
        self.res["stops"][label] = dict(seen=ok, rows=[r.strip() for r in rows if "STOP" in r or "SIM" in r],
                                        rtc_lines=lines)
        return ok, rows, lines

    def irq_mask(self, pic, line):
        masks = dict(re.findall(r"pic([01]):[^\n]*?imr=([0-9a-fA-F]{2})", pic))
        chip = str(line // 8)
        if chip in masks:
            return (int(masks[chip], 16) >> (line % 8)) & 1
        return None

    def irq_vector(self, line):
        i = 8 + line if line < 8 else 0x70 + line - 8
        read = self.hmp("xp /1wx %#x" % (4 * i))
        m = re.search(r": 0x([0-9a-fA-F]{8})\b", read)
        return int(m.group(1), 16) if m else None

    def irq_stub(self, line, segment):
        # IRQSTUB in rdcuirqs.inc: pushf, push bx, mov bx, line, call irq_common, pop bx,
        # jc .chain, popf, iret; .chain: popf, jmp far [cs:old]. The stub starts at the pushf.
        with open(os.path.join(self.a.driver, "RDCUDOS.SYS"), "rb") as f:
            shell = f.read()
        stub = (rb"\x9c\x53\xbb" + re.escape(bytes((line, 0)))
                + rb"\xe8..\x5b\x72\x02\x9d\xcf\x9d\x2e\xff\x2e..")
        matches = list(re.finditer(stub, shell, re.S))
        if len(matches) == 1:
            return (segment << 16) | matches[0].start()
        return None

    def int19_addresses(self, segment):
        # Inspect the IVT at entry and at the far jump to the predecessor.
        # DOS and the BIOS can change the vectors once the chain runs.
        with open(os.path.join(self.a.driver, "RDCUDOS.SYS"), "rb") as f:
            shell = f.read()
        stop = rb"\x56\xbe..\x2e\xc6\x06..\x02\xe8..\x5e"
        chain = rb"\x2e\xff\x2e.."
        # since the contain-and-chain form: the late stop fenced, the owed inputs masked, the
        # vectors put back, then the chain
        contained = (stop + rb"\x2e\x80\x3e..\x00\x74\x08\x56\xbe..\xe8..\x5e\x2e\x80\x3e..\x00\x74\x03"
                     + rb"\xe8..\x2e\xc6\x06..\x00\xe8..\xe8.." + chain)
        hook = (rb"\xe8..\xe8.." + stop + rb"\xe8.." + chain + b"|" +
                stop + rb"\xe8..\x72.\xe8..\xe8.." + chain + b"|" + contained)
        matches = list(re.finditer(hook, shell, re.S))
        if len(matches) != 1:
            raise ValueError("Cannot locate the INT 19h hook in RDCUDOS.SYS")
        entry, end = matches[0].span()
        return segment * 16 + entry, segment * 16 + end - 5

    def irq_int19(self, line, segment):
        addresses = self.int19_addresses(segment)
        self.q.cmd("stop")
        with socket.create_connection(("127.0.0.1", self.a.port + 1), timeout=20) as sock:
            with sock.makefile("rb") as stream:
                for address in addresses:
                    self.gdb_send(sock, "Z1,%x,1" % address)
                    if self.gdb_reply(sock, stream) != b"OK":
                        raise ValueError("QEMU rejected an INT 19h breakpoint")
                self.gdb_send(sock, "c")
                deadline = time.monotonic() + 5
                while not self.q.cmd("query-status")["running"]:
                    if time.monotonic() >= deadline:
                        raise ValueError("QEMU did not resume for RTCSTOP B")
                    time.sleep(0.05)
                H.type_text(self.q, "C:\\RDCU\\RTCSTOP B\n")
                snapshots = []
                for address in addresses:
                    if not self.gdb_reply(sock, stream).startswith((b"S05", b"T05")):
                        raise ValueError("QEMU did not stop at the INT 19h hook")
                    registers = self.hmp("info registers")
                    ip = re.search(r"\bEIP=([0-9a-fA-F]+)", registers)
                    cs = re.search(r"\bCS\s*=\s*([0-9a-fA-F]+)", registers)
                    if not ip or not cs or int(cs.group(1), 16) * 16 + int(ip.group(1), 16) != address:
                        raise ValueError("QEMU stopped outside the expected INT 19h instruction")
                    snapshots.append((self.irq_mask(self.hmp("info pic"), line), self.irq_vector(line)))
                    self.gdb_send(sock, "z1,%x,1" % address)
                    if self.gdb_reply(sock, stream) != b"OK":
                        raise ValueError("QEMU could not remove an INT 19h breakpoint")
                    if address != addresses[-1]:
                        self.gdb_send(sock, "c")
                self.gdb_send(sock, "D")
                if self.gdb_reply(sock, stream) != b"OK":
                    raise ValueError("QEMU did not resume the BIOS chain")
        return snapshots

    @staticmethod
    def gdb_send(sock, command):
        data = command.encode("ascii")
        sock.sendall(b"$" + data + b"#%02x" % (sum(data) & 255))

    @staticmethod
    def gdb_reply(sock, stream):
        first = stream.read(1)
        while first == b"+":
            first = stream.read(1)
        if first != b"$":
            raise ValueError("Unexpected QEMU debugger packet")
        data = bytearray()
        part = stream.read(1)
        while part and part != b"#":
            data.extend(part)
            part = stream.read(1)
        if part != b"#" or int(stream.read(2), 16) != sum(data) & 255:
            raise ValueError("Incomplete QEMU debugger packet")
        sock.sendall(b"+")
        return bytes(data)

    def irq_found(self, log):
        return re.search(r"dos: irq: EHCI at \w+: pin \d+, line (\d+), level \d+, "
                         r"masked ([01]), vector ([0-9a-fA-F]{8})", log)

    def irq_checks(self, log):
        c = self.res["checks"]
        live = r"dos: irq: line unmasked, delivered: line (\d+), controllers switched on 1"
        plan = r"dos: irq: line wanted: line (\d+), controllers admitted 1"
        boots = log.split("dos: worker: started, on the host contract")[1:]
        c["IRQ: stack high-water figures"] = bool(boots) and all(
            re.search(r"request stack used \d+, IRQ stack used \d+, of 1024", boot) for boot in boots)
        if "/POLL" in self.a.config_extra.upper().split():
            c["IRQ control: polling only at each loading"] = bool(boots) and all(
                "interrupts off: no line is hooked, every controller is polled" in boot and
                not re.search(plan + "|" + live + r"|irq: line \d+, state", boot) for boot in boots)
            return
        first = re.search(live, boots[0]) if boots else None
        if self.a.mask_owed:
            # a test core that never proves the UHCI interrupt mask (record 0004, section 17): the line
            # is planned and never delivered, the retries end, and the controller is contained at the
            # host with no BIOS hand-back; the keyboard and the workload still work (the checks above)
            c["IRQ mask owed: line planned and never delivered"] = bool(boots) and all(
                re.search(plan, boot) and not re.search(live, boot) for boot in boots)
            c["IRQ mask owed: the handler kept, the retries bounded"] = bool(boots) and all(
                "dos: irq: interrupt mask owed, handler kept" in boot and
                1 <= len(re.findall(r"irq: move to polling not proven", boot)) <= 64 for boot in boots)
            c["IRQ mask owed: contained at the host, no BIOS hand-back"] = bool(boots) and all(
                "its interrupt mask is still not proven: contained at the host, no BIOS hand-back" in boot and
                re.search(r"dos: irq: controller \S+ on IRQ \d+: interrupt mask unproven, contained at the host, "
                          r"no BIOS hand-back", boot) for boot in boots)
            c["IRQ mask owed: the line never given up or moved by watchdog"] = not re.search(
                r"line given up|moved to polling by the core's watchdog|by the watchdog [1-9]", log)
            return
        c["IRQ: line planned and delivered at each loading"] = bool(first) and all(
            re.search(plan, boot) and re.search(live, boot) for boot in boots)
        c["IRQ: line never given up or moved by watchdog"] = not re.search(
            r"line given up|moved to polling by the core's watchdog|by the watchdog [1-9]", log)
        if first:
            line = int(first.group(1))
            # A DOS prompt can hold an exclusive input until the foreground program runs.
            if "info_pic_under_load" in self.res:
                c["IRQ: line open during foreground workload"] = self.irq_mask(self.res["info_pic_under_load"], line) == 0
            else:
                c["IRQ: line open at first prompt in the PIC"] = self.irq_mask(self.res["info_pic_before"], line) == 0
            c["IRQ: PIC counted interrupts on the line"] = bool(re.search(
                r"^\s*%d: [1-9]\d*" % line,
                self.res["info_irq_under_load"].partition("IRQ statistics for isa-i8259:")[2], re.M))
            if self.a.win:
                direct = self.res.get("windows_irq", {}).get("direct_delivery", False)
            else:
                figures = re.findall(
                    r"irq: line %d, state 3, taken (\d+),[^\n]*?claimed (\d+)" % line, boots[0])
                direct = any(int(t) and int(n) for t, n in figures)
            c["IRQ: stub took and core claimed interrupts"] = direct
        if self.a.restart or self.a.stop:
            c["IRQ: a second loading after Ctrl+Alt+Del"] = len(boots) >= 2

    def shared_log_checks(self, log):
        c = self.res["checks"]
        if self.a.share_case == "passive":
            c["IRQ control: polling only and no RDC delivery"] = (
                "interrupts off: no line is hooked, every controller is polled" in log
                and not re.search(r"dos: irq: line (?:wanted|unmasked, delivered)", log))
        else:
            for phrase in ("line wanted", "line unmasked, delivered"):
                c["IRQ: " + phrase + " on line 11"] = bool(re.search(
                    r"dos: irq: " + phrase + r": line 11\b", log))

    def irq_windows(self, log, line):
        mask = "%08x" % (1 << line)
        letgo = r"irq: lines let go, masked as found, handed over: lines " + mask
        retake = r"irq: lines taken again, unmasked at the next pass: lines " + mask
        live = r"line unmasked, delivered: line %d\b" % line
        self.res["checks"]["IRQ: Windows broadcast released and then retook the line"] = bool(
            re.search(letgo + r"[\s\S]*?" + retake + r"[\s\S]*?" + live, log))
        self.res["stops"]["winsim"]["irq_lines"] = [ln for ln in log.splitlines() if "irq:" in ln]

    def irq_restart(self, label, snapshot, found, before, loaded, since, expected):
        """At handoff, a proven stop lets the shell restore its IRQ vector."""
        detail = self.res["stops"][label]
        c = self.res["checks"]
        segment = re.search(r"RDCUDOS: at segment ([0-9a-fA-F]{4})h,", loaded)
        if snapshot and found and segment:
            line = int(found.group(1))
            mask, vector = snapshot
            original = int(found.group(3), 16)
            installed = int(segment.group(1), 16)
            detail.update(irq_line=line, irq_mask=mask, irq_vector=vector,
                          irq_live_vector=before, irq_original_vector=original, shell_segment=installed)
            stub = self.irq_stub(line, installed)
            detail["irq_stub"] = stub
            c[label + ": a live vector and the exact driver stub were identified"] = (
                stub is not None and before is not None and before != original)
            if before == stub:
                c[label + ": the driver's IRQ vector restored to the original handler"] = vector == original
            else:
                # DOS may have wrapped the vector after CONFIG.SYS. Record 0004
                # requires leaving it in place if it still owns the vector.
                c[label + ": a later IRQ vector was left in place"] = before is not None and vector == before
            c[label + ": the controller line masked at the PIC"] = mask == 1
        else:
            c[label + ": IRQ mask and vector were read"] = False
        c[label + ": the restart hook stopped before BIOS restart"] = bool(
            re.search(expected + r"[^\n]*[\s\S]*?shell: restart: stopped; the gate closed", since))

    def stops(self):
        """The ways the driver puts the RTC back (record 0004, section 5.10),
        each read by the shell's lines: Windows' broadcasts alone (WINSIM), the
        same while the BIOS's event wait runs (RTCSTOP W: the wait must end),
        a restart seen and not made (RTCSTOP K), and, after a restart by
        Ctrl+Alt+Del, INT 19h (RTCSTOP B). Line 2's mask put back is compared
        with the mask the driver found at the first loading (--mask2 makes it
        masked)."""
        c = self.res["checks"]
        self.res["stops"] = {}
        found = re.findall(r"shell: rtc as found: .* line 2 mask=(\d)", self.log())
        m2 = found[0] if found else None

        def l2(ln):
            m = re.search(r"line 2 mask=(\d)", ln)
            return m.group(1) if m else None
        found_irq = self.irq_found(self.log()) if self.a.check_irq else None
        line = int(found_irq.group(1)) if found_irq else None
        n0 = len(self.log())
        ok, rows, lines = self.guest("C:\\RDCU\\WINSIM", "SIM END", "winsim")
        back = [ln for ln in lines if "put back:" in ln]
        again = [ln for ln in lines if "taken again" in ln]
        c["stop, 1605h: put back, line 2 as found"] = ok and bool(back) and l2(back[0]) == m2
        c["stop, 1606h: taken again, line 2 open"] = bool(again) and l2(again[0]) == "0"
        if self.a.check_irq:
            c["IRQ: Windows start broadcast accepted"] = any("SIM START C=0000" in row for row in rows)
            if line is not None:
                live = r"line unmasked, delivered: line %d\b" % line
                deadline = time.time() + 15
                while time.time() < deadline and not re.search(live, self.log()[n0:]):
                    time.sleep(0.2)
                self.irq_windows(self.log()[n0:], line)
            else:
                c["IRQ: initial EHCI IRQ found"] = False
        ok, rows, lines = self.guest("C:\\RDCU\\RTCSTOP W", "STOP END", "stop-w", 120)
        m = None
        for r in rows:
            m = m or re.search(r"STOP W C=([0-9A-F]{4}) F=([0-9A-F]{2}) T=([0-9A-F]{4}) M=([0-9A-F]{2}) S=([0-9A-F]{2})", r)
        if m:
            self.res["stops"]["stop-w"].update(cx=m.group(1), flag=m.group(2), ticks=int(m.group(3), 16),
                                               m21=m.group(4), ma1=m.group(5))
        c["stop, 1605h in the BIOS's wait: the wait ended (flag 80h, not given up)"] = \
            bool(m) and m.group(2) == "80" and m.group(3) != "FFFF"
        c["stop, 1605h in the BIOS's wait: put back but for the wait"] = any("but for" in ln for ln in lines)
        n0 = len(self.log())
        live_vector = self.irq_vector(line) if line is not None else None
        ok, rows, lines = self.guest("C:\\RDCU\\RTCSTOP K", "STOP END", "stop-k")
        m = None
        for r in rows:
            m = m or re.search(r"STOP K M=([0-9A-F]{2}) S=([0-9A-F]{2})", r)
        back = [ln for ln in lines if "put back:" in ln]
        if m:
            self.res["stops"]["stop-k"].update(m21=m.group(1), ma1=m.group(2))
        c["stop, a restart seen and not made: put back, line 2 as found"] = \
            bool(back) and l2(back[0]) == m2 and bool(m) and str((int(m.group(1), 16) >> 2) & 1) == m2
        if self.a.check_irq:
            mask = None
            if line is not None and m:
                mask = (int(m.group(1 + line // 8), 16) >> (line % 8)) & 1
            snapshot = (mask, self.irq_vector(line)) if line is not None else None
            self.irq_restart("stop-k", snapshot, found_irq, live_vector, self.log()[:n0], self.log()[n0:],
                             r"shell: restart: stopping for a restart")
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        self.q.keys("ctrl", "alt", "delete")
        time.sleep(3)
        c["stop: prompt after Ctrl+Alt+Del"] = self.wait_rows(H.MARK, 300)
        time.sleep(4)
        n0 = len(self.log())
        found_irq = self.irq_found(self.log().rsplit("dos: worker: started,", 1)[-1]) if self.a.check_irq else None
        line = int(found_irq.group(1)) if found_irq else None
        loaded = self.log()[:n0].rsplit("RDC USB Driver for DOS ", 1)[-1]
        segment = re.search(r"RDCUDOS: at segment ([0-9a-fA-F]{4})h,", loaded)
        prompt_vector = self.irq_vector(line) if line is not None else None
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        snapshot, entry, live_vector, debugger_error = None, None, None, None
        if line is not None and segment:
            try:
                entry, snapshot = self.irq_int19(line, int(segment.group(1), 16))
                live_vector = entry[1]
            except (OSError, ValueError, RuntimeError) as error:
                debugger_error = str(error)
                self.q.cmd("cont")
                if "shell: restart: INT 19h" not in self.log()[n0:]:
                    H.type_text(self.q, "C:\\RDCU\\RTCSTOP B\n")
        else:
            H.type_text(self.q, "C:\\RDCU\\RTCSTOP B\n")
        time.sleep(5)
        after_chain = self.irq_vector(line) if line is not None else None
        # recorded, not a check: the start INT 19h makes reaches no prompt on FreeDOS 1.4
        # even without the driver, nor on MS-DOS 6.22 with its stacks on, whose handlers
        # chain to the driver's (docs/testing/dos-host-restart-stop.md, "The measure")
        back = self.wait_rows(H.MARK, 300)
        time.sleep(4)
        lines = [ln for ln in self.log()[n0:].splitlines() if "shell: rtc" in ln]
        self.res["stops"]["stop-b"] = dict(rtc_lines=lines, prompt_after=back)
        put = [ln for ln in lines if "put back" in ln]
        c["stop, INT 19h: put back, line 2 as found"] = bool(put) and l2(put[0]) == m2
        before_boot = self.log()[n0:].split("dos: worker: started,")[0]
        if self.a.check_irq:
            self.res["stops"]["stop-b"].update(irq_prompt_vector=prompt_vector,
                                               irq_entry_mask=entry[0] if entry else None,
                                               irq_after_chain_vector=after_chain,
                                               irq_after_chain_registers=self.hmp("info registers"),
                                               irq_debugger_error=debugger_error)
            self.irq_restart("stop-b", snapshot, found_irq, live_vector, loaded, before_boot,
                             r"shell: restart: INT 19h:")

    def irq_exercise(self):
        """Exercise the direct IRQ path while DOS is idle in a test program."""
        c = self.res["checks"]
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "C:\\RDCU\\KWAIT B\n")
        c["IRQ workload: KWAIT B begun"] = self.wait_rows("KWAIT BEGUN", 20)
        self.samples("busy")
        self.res["info_pic_under_load"] = self.hmp("info pic")
        self.res["info_irq_under_load"] = self.hmp("info irq")
        time.sleep(13)
        self.q.keys("esc")
        c["IRQ workload: KWAIT B ended"] = self.wait_rows("KWAIT ENDED", 20)
        self.keep("irq-workload")

    def dos_clock(self):
        """DOS's TIME against the host's, as it was at the first prompt (the
        clock has neither lost nor gained since), and DATE's digits"""
        c = self.res["checks"]
        d = self.dos_time()
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "DATE\n")
        time.sleep(1.5)
        rows = self.keep("dos-clock")
        self.q.keys("ret")
        time.sleep(1)
        d0 = getattr(self, "d_boot", None)
        self.res["dos_time_host_minus_guest_s"] = d
        if d is not None and d0 is not None:
            self.res["dos_time_lost_since_boot_s"] = round(d - d0, 2)
        c["DOS's TIME moved with the host's since the first prompt, within 2 s"] = \
            d is not None and d0 is not None and abs(d - d0) <= 2
        now = time.gmtime()
        want = "%02d-%02d-%04d" % (now.tm_mon, now.tm_mday, now.tm_year)
        c["DOS's DATE the host's"] = any(want in r or want.replace("-", "/") in r for r in rows)

    def failed_load(self):
        """--hc none: the driver's failed load, by the shell's lines and MEM"""
        c = self.res["checks"]
        log = self.log()
        c["the driver not installed"] = "RDCUDOS: not installed" in log
        self.res["xms_block_kept_line"] = [ln for ln in log.splitlines() if "XMS block is kept" in ln]
        self.res["shut_down_lines"] = [ln for ln in log.splitlines()
                                       if re.search(r"shut down|not installed|no USB controller|XMS block", ln)]
        H.type_text(self.q, "CLS\n")
        time.sleep(1)
        H.type_text(self.q, "MEM\n")
        time.sleep(4)
        rows = self.keep("mem")
        xms = None
        for r in rows:
            m = re.search(r"Extended \(XMS\)\s+([\d,]+)K\s+([\d,]+)K\s+([\d,]+)K", r)
            if m:
                xms = [int(x.replace(",", "")) for x in m.groups()]
        self.res["mem_xms_total_used_free_kb"] = xms
        c["MEM's line of extended memory (XMS) read"] = xms is not None

    def samples(self, state):
        """a.samples presses of A, each after a pause of 350 to 460 ms (two
        periods of the BIOS tick's 55 ms apart at its ends), released 60 ms
        later; the host's time before each press kept"""
        ts = []
        for _ in range(0 if self.a.ps2 else self.a.samples):
            time.sleep(0.35 + random.random() * 0.11)
            t0 = time.time()
            self.key("a", True)
            t1 = time.time()
            ts.append((t0, t1))
            time.sleep(0.06)
            self.key("a", False)
        time.sleep(0.5)
        self.sent[state] = ts

    def start(self):
        a = self.a
        ctl = {"mixed": "", "ehci": "usb-ehci,id=hc0", "xhci": "qemu-xhci,id=hc0,p2=6,p3=4",
               "uhci": "piix3-usb-uhci,id=hc0", "ohci": "pci-ohci,id=hc0", "none": ""}[a.hc]
        self.kport, self.sport = ("2", "5") if a.hc == "xhci" else ("1", "2")
        cmd = [a.qemu, "-machine", "pc,usb=off", "-cpu", a.cpu, "-m", "32", "-vga", "std",
               "-display", "none", "-net", "none", "-serial", "none", "-parallel", "none",
               "-drive", "file=%s,format=qcow2,if=none,id=hd0" % self.disk,
               "-device", "ide-hd,drive=hd0,bus=ide.0,unit=0,bootindex=0", "-boot", "c",
               "-debugcon", "file:%s" % self.e9,
               "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % a.port,
               "-trace", "pckbd_kbd_write_command", "-trace", "pckbd_kbd_write_data",
               "-D", self.trace, "-msg", "timestamp=on"]
        if a.share_case:
            ctl = "qemu-xhci,id=hc0,bus=pci.0,addr=0x3,p2=6,p3=4"
            cmd += ["-chardev", "socket,id=peer0,host=127.0.0.1,port=%d,server=on,wait=off" % (a.port + 2),
                    "-trace", "pci_cfg_write", "-trace", "pic_set_irq"]
            self.res["qemu_version"] = subprocess.check_output(
                [a.qemu, "--version"], text=True).splitlines()[0]
        if (a.check_irq and a.stop) or a.share_case in ("active", "handoff", "runaway", "prompt"):
            cmd += ["-gdb", "tcp:127.0.0.1:%d" % (a.port + 1)]
        if a.handover:
            self.res["qemu_version"] = subprocess.check_output(
                [a.qemu, "--version"], text=True).splitlines()[0]
            for device in ho19.devices():
                cmd += ["-device", device]
        if ctl:
            cmd += ["-device", ctl]
        if a.share:
            cmd += ["-device", a.share]
        if ctl or a.handover == "media-served":
            cmd += ["-drive", "if=none,id=sp,format=raw,file=%s" % self.stick]
        if ctl:
            if a.ps2:
                cmd += ["-device", "secondary-vga,id=vga1",
                        "-device", "usb-kbd,id=kbd0,bus=hc0.0,port=%s,display=vga1" % self.kport]
            else:
                cmd += ["-device", "usb-kbd,id=kbd0,bus=hc0.0,port=%s" % self.kport]
        H.smm_rule(cmd, a.smm)
        with open(os.path.join(self.dir, "qemu.cmd.txt"), "w") as f:
            f.write(" ".join(cmd) + "\n")
        with open(os.path.join(self.dir, "qemu.out.txt"), "wb") as output:
            self.proc = subprocess.Popen(cmd, stdout=output, stderr=subprocess.STDOUT)
        with open(os.path.join(self.dir, "qemu.pid"), "w") as f:
            f.write(str(self.proc.pid))
        self.res["qemu_pid"] = self.proc.pid
        self.q = H.Qmp(a.port)

    def stop(self):
        try:
            self.q.cmd("quit")
        except Exception:
            pass
        if hasattr(self, "q"):
            self.q.f.close()
            self.q.close()
        if hasattr(self, "proc"):
            try:
                self.proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=15)

    def copy(self, label, text, timeout=900):
        if getattr(self, "copy_stuck", False):
            # an earlier copy found DOS busy: nothing more is typed into it
            self.res["copies"][label] = dict(seconds=None, ok=False, kb_per_s=None, not_typed=True)
            return False
        H.type_text(self.q, "CLS\n")
        # the screen cleared to the prompt alone before the command is typed: the keys reach
        # DOS late through the driver, and the last copy's lines and prompt still on the
        # screen were read as this copy's end (a copy then typed into a busy DOS)
        t1 = time.time()
        while time.time() - t1 < 30:
            rows = [r for r in self.screen() if r.strip()]
            if len(rows) == 1 and rows[0].rstrip().endswith(">"):
                break
            time.sleep(0.2)
        else:
            # DOS still busy after 30 s: this copy and the ones after it are not typed, and fail
            self.copy_stuck = True
            self.keep(label.replace(" ", "-"))
            self.res["copies"][label] = dict(seconds=None, ok=False, kb_per_s=None, cls_timeout=True)
            return False
        time.sleep(0.5)
        H.type_text(self.q, text)
        time.sleep(0.5)
        t0 = time.time()
        self.q.keys("ret")
        dt = None
        while time.time() - t0 < timeout:
            # MS-DOS writes "1 file(s) copied" when it is done; FreeDOS writes
            # "FROM =>> TO" when it begins and nothing more; either below this command's
            # own line, with the prompt after it (rows: the screen before it, the prompt alone)
            if H.copied(H.command_output(self.screen(), rows, text.lower())):
                dt = time.time() - t0
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.03)
        txt = self.keep(label.replace(" ", "-"))
        ok = dt is not None
        sec = round(dt, 2) if dt is not None else None
        self.res["copies"][label] = dict(seconds=sec, ok=ok,
                                         kb_per_s=round(MB16 / 1024 / sec) if ok and sec else None)
        return ok

    def handover(self, companion):
        a = self.a
        c = self.res["checks"]
        served = a.handover == "media-served"
        win_only = a.handover in ho19.WIN_ONLY_LEGS
        self.res["pci_config_qmp"] = self.q.cmd("query-pci")
        self.res["stops"] = {}
        if served:
            before = len(self.log())
            self.q.cmd("device_add", driver="usb-storage", id="devsp", drive="sp", bus="ho6.0", port="1")
            deadline = time.monotonic() + 40
            letter = None
            while time.monotonic() < deadline:
                match = re.search(r"dos: blk: disk\d+ part \d+ -> ([D-Z]):", self.log()[before:])
                if match:
                    letter = match[1]
                    break
                time.sleep(0.3)
            self.res["companion_drive"] = letter
            c["the USB companion stick got a DOS letter"] = letter is not None
            if letter is None:
                return
            current, _, _ = self.guest(letter + ":", None, "media-drive", prompt=letter + ":\\>")
            c["DOS made the USB letter current"] = current
            if not current:
                return
        elif companion is not None:
            self.res["companion_drive"] = "C"

        if companion is not None:
            c["DOS copied the companion before 1605h"] = self.copy_companion("HOBEFORE.BIN")
            if not c["DOS copied the companion before 1605h"]:
                return
        before = 0 if win_only else len(self.log())
        ended, rows, _ = self.guest("C:\\RDCU\\WINSIM", "SIM END", "winsim")
        cx = "0001" if served else "0000"
        verdict = "refused" if served else "chained" if a.handover == "win-novxd" else "accepted"
        c[f"WINSIM {verdict} 1605h and returned from 1606h"] = ended and any(
            row.strip() == "SIM START C=" + cx for row in rows)
        if served and ended:
            c["DOS copied the USB companion after 1605h and 1606h"] = self.copy_companion("HOAFTER.BIN")
        try:
            c.update(ho19.check(self.log()[before:], self.res["pci_config_qmp"],
                                a.handover, self.offer_count))
        except (ValueError, TypeError, KeyError) as error:
            self.res["handover_error"] = str(error)
            c["handover evidence parsed"] = False

    def copy_companion(self, target):
        return self.copy(target, "COPY /B \\%s C:\\RDCU\\%s" % (ho19.MEDIA_IMAGE, target), timeout=30)

    def check_companion_copies(self, companion):
        c = self.res["checks"]
        targets = ["HOBEFORE.BIN"]
        if self.a.handover == "media-served":
            targets.append("HOAFTER.BIN")
        fs = fat_on(DiskView(self.a.base, self.disk, self.qemu_img), read_only=True)
        try:
            for target in targets:
                path = "/RDCU/" + target
                key = target + " matches staged companion bytes"
                c[key] = False
                if fs.exists(path):
                    with fs.openbin(path, "r") as f:
                        c[key] = f.read() == companion
        finally:
            fs.close()

    def go(self):
        a = self.a
        c = self.res["checks"]
        qdir = os.path.dirname(shutil.which(a.qemu) or a.qemu)
        self.qemu_img = os.path.join(qdir, "qemu-img")
        if os.path.exists(self.disk):
            os.remove(self.disk)
        subprocess.check_call([self.qemu_img, "create", "-q", "-f", "qcow2", "-b", os.path.abspath(a.base),
                               "-F", "raw", self.disk])
        com = os.path.join(self.dir, "KWAIT.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", com,
                               os.path.join(os.path.dirname(os.path.abspath(__file__)), "kwait.asm")])
        rtc = os.path.join(self.dir, "RTCCHK.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", rtc,
                               os.path.join(os.path.dirname(os.path.abspath(__file__)), "rtcchk.asm")])
        sim = os.path.join(self.dir, "WINSIM.COM")
        sim_options = []
        if a.handover:
            here = Path(__file__).resolve().parent
            include = here if (here / "rdcuho.inc").is_file() else here.parents[1] / "src" / "include"
            header = (Path(a.driver) / "RDCUCORE.BIN").read_bytes()[:48]
            contract = int.from_bytes(header[44:48], "little")
            shell = (Path(a.driver) / "RDCUDOS.SYS").read_bytes()
            self.offer_count = ho19.offer_count(shell, contract)
            sim_options = ["-DRDCU_TEST_HO19", f"-DRDHO_CORE_SETTING_COUNT={self.offer_count}",
                           f"-DRDCU_CONTRACT={contract}", f"-I{include.as_posix()}/"]
        if a.handover in ("media-served", "media-clear"):
            sim_options.append("-DRDCU_TEST_HO20")
        elif a.handover in ho19.WIN_ONLY_LEGS:
            sim_options.append("-DRDCU_TEST_HO21")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", *sim_options, "-o", sim,
                               os.path.join(os.path.dirname(os.path.abspath(__file__)), "winsim.asm")])
        take = os.path.join(self.dir, "RTCTAKE.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", take,
                               os.path.join(os.path.dirname(os.path.abspath(__file__)), "rtctake.asm")])
        stop = os.path.join(self.dir, "RTCSTOP.COM")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", stop,
                               os.path.join(os.path.dirname(os.path.abspath(__file__)), "rtcstop.asm")])
        mask = os.path.join(self.dir, "MASK2.SYS")
        subprocess.check_call([a.nasm or rdcukit.nasm(), "-f", "bin", "-o", mask,
                               os.path.join(os.path.dirname(os.path.abspath(__file__)), "mask2.asm")])
        config = H.config_sys(a.system, a.mem)
        if a.config_extra:
            config = config.replace("RDCUDOS.SYS", "RDCUDOS.SYS " + a.config_extra)
        if a.mask2:
            config = config.replace("DEVICE=C:\\RDCU\\RDCUDOS.SYS", "DEVICE=C:\\RDCU\\MASK2.SYS\r\nDEVICE=C:\\RDCU\\RDCUDOS.SYS")
        files = {
            "/RDCU/RDCUDOS.SYS": open(os.path.join(a.driver, "RDCUDOS.SYS"), "rb").read(),
            "/RDCU/RDCUCORE.BIN": open(os.path.join(a.driver, "RDCUCORE.BIN"), "rb").read(),
            "/RDCU/KWAIT.COM": open(com, "rb").read(),
            "/RDCU/RTCCHK.COM": open(rtc, "rb").read(),
            "/RDCU/RTCTAKE.COM": open(take, "rb").read(),
            "/RDCU/WINSIM.COM": open(sim, "rb").read(),
            "/RDCU/RTCSTOP.COM": open(stop, "rb").read(),
            "/RDCU/MASK2.SYS": open(mask, "rb").read(),
            "/" + H.SYSTEMS[a.system]["config"]: config.encode("ascii"),
            "/" + H.SYSTEMS[a.system]["autoexec"]: boot_batch(a.system, a.share_case).encode("ascii")}
        if a.share_case:
            self.res["share_case"] = a.share_case
            self.peer_files = assemble_peer(a.nasm or rdcukit.nasm(), self.dir, a.share_case == "passive",
                                            prompt=a.share_case == "prompt")
            files.update({"/RDCU/" + name: data for name, data in self.peer_files.items()})
            path = "/" + H.SYSTEMS[a.system]["config"]
            config = config.replace("DEVICE=C:\\RDCU\\RDCUDOS.SYS",
                                    "DEVICE=C:\\RDCU\\PEERIRQ.SYS\r\nDEVICE=C:\\RDCU\\RDCUDOS.SYS")
            files[path] = config.encode("ascii")
        companion = None
        if a.handover in ("media-served", "media-clear"):
            companion = (Path(a.driver) / ho19.MEDIA_IMAGE).read_bytes()
            if a.handover == "media-clear":
                files["/" + ho19.MEDIA_IMAGE] = companion
        if not a.brief:
            files["/RDCU/F16M.BIN"] = H.gen_data(MB16, SEED_C)
        view = DiskView(a.base, self.disk, self.qemu_img)
        fs = fat_on(view)
        try:
            if not fs.exists("/RDCU"):
                fs.makedir("/RDCU")
            for guest, data in files.items():
                with fs.openbin(guest, "w") as f:
                    f.write(data)
        finally:
            fs.close()
        view.commit(self.dir)
        if a.handover == "media-served":
            H.make_vol(self.stick, 64, False, {ho19.MEDIA_IMAGE: companion}, "RDCUMEDIA")
        elif a.hc != "none" and not a.handover:
            H.make_vol(self.stick, 64, False, {"S16M.BIN": H.gen_data(MB16, SEED_S)}, "RDCUPLUG")
        tail = Tail(self.e9)
        self.tail = tail
        tail.start()
        try:
            self.start()
            label = ("DOS startup marker before foreground fixture"
                     if a.share_case in ("active", "handoff", "runaway") else "prompt after boot")
            c[label] = self.wait_rows(H.MARK, 300)
            time.sleep(4)
            self.keep("boot")
            self.res["info_pci"] = self.hmp("info pci")
            self.res["info_pic_before"] = self.hmp("info pic")
            self.res["info_irq_before"] = self.hmp("info irq")
            if a.hc == "none":
                self.failed_load()
            elif not a.handover:
                c["the keyboard attached"] = ("keyboard" in self.log() if not a.check_irq else bool(
                    re.search(r"hid: [1-9]\d* keyboard\(s\)", self.log())))
            if a.share_case:
                shared = SharedIrq(self)
                shared.run()
                c["shared IRQ: case completed"] = True
                self.res["info_irq_under_load"] = self.hmp("info irq")
            if not a.brief and not a.share_case:
                # DOS's clock against the host's at the first prompt: what later readings
                # of it are compared with (a guest's clock may start off the host's)
                self.d_boot = self.dos_time()
                self.res["dos_time_host_minus_guest_at_boot_s"] = self.d_boot

                # 1. at the prompt
                self.samples("prompt")
                self.q.keys("esc")
                time.sleep(0.5)
                self.q.keys("ret")
                time.sleep(1)

                # 2. inside INT 16h
                H.type_text(self.q, "C:\\RDCU\\KWAIT W\n")
                c["KWAIT W begun"] = self.wait_rows("KWAIT BEGUN", 20)
                time.sleep(1)
                self.samples("int16")
                self.q.keys("esc")
                c["KWAIT W ended"] = self.wait_rows("KWAIT ENDED", 20)
                time.sleep(1)

                # 3. a program that calls neither DOS nor the BIOS; held long enough
                # for two figure lines of the image (one every 128 passes of 100 ms)
                H.type_text(self.q, "CLS\n")
                time.sleep(1)
                H.type_text(self.q, "C:\\RDCU\\KWAIT B\n")
                c["KWAIT B begun"] = self.wait_rows("KWAIT BEGUN", 20)
                time.sleep(1)
                tb0 = time.time()
                self.samples("busy")
                while time.time() - tb0 < 42:
                    time.sleep(0.5)
                tb1 = time.time()
                self.q.keys("esc")
                c["KWAIT B ended"] = self.wait_rows("KWAIT ENDED", 20)
                time.sleep(1)
                fig = [(t, int(m.group(1))) for t, ln in tail.lines
                       for m in [re.search(r"the shell's timer calls (\d+)", ln)] if m and tb0 + 2 < t < tb1]
                if len(fig) >= 2:
                    dt, dn = fig[-1][0] - fig[0][0], fig[-1][1] - fig[0][1]
                    self.res["busy_timer_calls"] = dict(calls=dn, seconds=round(dt, 2), per_second=round(dn / dt, 2),
                                                        period_ms=round(1000 * dt / dn, 1) if dn else None)
                fp = [(t, [int(x) for x in m.groups()]) for t, ln in tail.lines
                      for m in [re.search(r"the faster poll \w+: made (\d+), held by the allowance (\d+); in calls into "
                                          r"the image (\d+) ms in all, (\d+) ms of it in faster polls", ln)]
                      if m and tb0 + 2 < t < tb1]
                if len(fp) >= 2:
                    dt = fp[-1][0] - fp[0][0]
                    dv = [b - a for a, b in zip(fp[0][1], fp[-1][1])]
                    self.res["busy_driver_time"] = dict(seconds=round(dt, 2), faster_polls_per_second=round(dv[0] / dt, 1),
                                                        held_per_second=round(dv[1] / dt, 1),
                                                        ms_in_the_image_per_second=round(dv[2] / dt, 1),
                                                        ms_in_faster_polls_per_second=round(dv[3] / dt, 1))
                self.clock_checks()
            if a.take:
                H.type_text(self.q, "CLS\n")
                time.sleep(1)
                H.type_text(self.q, "C:\\RDCU\\RTCTAKE\n")
                tk, t0 = None, time.time()
                while time.time() - t0 < 20 and not tk:
                    for r in self.screen():
                        tk = tk or re.search(r"TAKE N=([0-9A-F]{4})", r)
                    time.sleep(0.3)
                c["RTCTAKE: its line"] = bool(tk)
                self.res["rtctake_interrupts"] = int(tk.group(1), 16) if tk else None
                time.sleep(1)
                self.busy_rate("after_take")
                self.clock_checks()
            if a.drift:
                d0 = self.dos_time()
                self.busy_rate("drift", a.drift)
                d1 = self.dos_time()
                self.res["dos_time_drift"] = dict(stay_s=a.drift, host_minus_dos_before_s=d0, after_s=d1,
                                                  dos_lost_s=round(d1 - d0, 2) if d0 is not None and d1 is not None
                                                  else None)
                c["DOS's TIME read before and after the stay"] = d0 is not None and d1 is not None
            if a.win:
                self.windows(a.win)
            if a.handover and c[label]:
                self.handover(companion)
            if a.winsim:
                n0 = len(self.log())
                H.type_text(self.q, "CLS\n")
                time.sleep(1)
                H.type_text(self.q, "C:\\RDCU\\WINSIM\n")
                c["WINSIM: ended"] = self.wait_rows("SIM END", 30)
                rows = self.keep("winsim")
                self.res["winsim_screen"] = [r for r in rows if "SIM" in r]
                time.sleep(1)
                new = [ln for ln in self.log()[n0:].splitlines() if "shell: rtc" in ln]
                self.res["winsim_rtc_lines"] = new
                c["WINSIM: the RTC put back at 1605h"] = any("put back" in ln for ln in new)
                c["WINSIM: the RTC taken again at 1606h"] = any("taken again" in ln for ln in new)
                self.busy_rate("after_winsim")
                self.clock_checks()
            if a.check_irq and a.brief and not (a.share_case or a.win):
                self.irq_exercise()
            if a.stop:
                self.stops()

            if not a.brief and not (a.win and a.check_irq):
                # 4. the stick, plugged in after loading, and the copies
                before = len(self.log())
                self.q.cmd("device_add", driver="usb-storage", id="devsp", drive="sp", bus="hc0.0", port=self.sport)
                letter, t0 = None, time.time()
                while time.time() - t0 < 40 and not letter:
                    m = re.findall(r"dos: blk: disk\d+ part \d+ -> ([A-Z]):", self.log()[before:])
                    letter = m[0] if m else None
                    time.sleep(0.3)
                c["the plugged stick got a letter"] = bool(letter)
                self.res["letter"] = letter
                sp = re.findall(r"dos: device.*", self.log()[before:])
                self.res["stick_lines"] = sp[:4]
                if letter:
                    time.sleep(2)
                    c["read to NUL"] = self.copy("stick to NUL", "COPY /B %s:\\S16M.BIN NUL" % letter)
                    c["read to C:"] = self.copy("stick to C", "COPY /B %s:\\S16M.BIN C:\\RDCU\\R16M.BIN" % letter)
                    c["write from C:"] = self.copy("C to stick", "COPY /B C:\\RDCU\\F16M.BIN %s:\\W16M.BIN" % letter)
                    time.sleep(2)
                if a.share_case == "active":
                    shared.polling_storage()
                if a.check_irq:
                    # The first prompt can precede the first storage interrupt.
                    self.res["info_irq_under_load"] = self.hmp("info irq")
                if not a.share_case:
                    self.dos_clock()
            if a.restart:
                H.type_text(self.q, "CLS\n")
                time.sleep(1)
                self.q.keys("ctrl", "alt", "delete")
                time.sleep(3)
                c["prompt after Ctrl+Alt+Del"] = self.wait_rows(H.MARK, 300)
                time.sleep(4)
                H.type_text(self.q, "ECHO AGAIN-OK\n")
                time.sleep(2)
                c["a line typed after the restart"] = sum("AGAIN-OK" in r.upper() for r in self.keep("restart")) >= 2
                stops = 0
                for i in range(a.restarts):
                    n_found = self.log().count("shell: rtc as found")
                    H.type_text(self.q, "CLS\n")
                    time.sleep(1)
                    self.q.keys("ctrl", "alt", "delete")
                    time.sleep(3)
                    if not self.wait_rows(H.MARK, 120):
                        stops += 1
                        self.keep("restart-stopped-%d" % (i + 1))
                        self.q.cmd("system_reset")
                        time.sleep(3)
                        self.wait_rows(H.MARK, 300)
                    time.sleep(3)
                if a.restarts:
                    self.res["restarts"] = dict(asked=a.restarts, stopped_and_reset=stops)
                    H.type_text(self.q, "ECHO LOOP-OK\n")
                    time.sleep(2)
                    c["a line typed after the restarts"] = sum("LOOP-OK" in r.upper() for r in self.keep("restarts")) >= 2
            self.res["info_pic_after"] = self.hmp("info pic")
            self.res["info_irq_after"] = self.hmp("info irq")
            self.keep("end")
        except (OSError, ValueError, RuntimeError, EOFError, subprocess.CalledProcessError) as error:
            if not a.share_case:
                raise
            self.res["shared_error"] = str(error)
            c["shared IRQ: case completed"] = False
        finally:
            tail.stop = True
            self.stop()
        if companion is not None:
            self.check_companion_copies(companion)
        log = self.log()
        c["no exception"] = "exception" not in log.lower()
        self.res["figures"] = [ln for _, ln in tail.lines if "figures" in ln][-14:]
        self.res["controller_lines"] = [ln for ln in log.splitlines() if re.search(r"irq|IRQ", ln)][:12]
        found = re.findall(r"shell: rtc as found: (A=\w\w B=\w\w line 8 mask=\d(?: line 2 mask=\d)? INT 70h=\w{4}:\w{4})",
                           log)
        back = [ln for ln in log.splitlines() if "shell: rtc put back" in ln]
        if found:
            self.res["rtc_as_found"] = dict(loadings=len(found), first=found[0], distinct=sorted(set(found)),
                                            put_back_lines=len(back),
                                            put_back_with_the_vector=sum("INT 70h too" in ln for ln in back))
            if a.restart:
                c["the RTC as found the same at every loading, its periodic interrupt off"] = \
                    len(set(found)) == 1 and not (int(re.search(r"B=(\w\w)", found[0]).group(1), 16) & 0x40)
        makes = trace_makes(self.trace)
        for state, ts in self.sent.items():
            lat, over, lost = [], [], 0
            for i, (t0, t1) in enumerate(ts):
                end = ts[i + 1][0] if i + 1 < len(ts) else t0 + 1.0
                # 5 ms before the press are taken too: the two clocks (this
                # script's and the trace's) are read with about 1 ms between
                # their steps, and at the prompt the make follows at once
                hit = [m for m in makes if t0 - 0.005 <= m < end - 0.005]
                if hit:
                    lat.append((hit[0] - t0) * 1000)
                    over.append((t1 - t0) * 1000)
                else:
                    lost += 1
            self.res["latency"][state] = dict(ms=stats(lat), qmp_ms=stats(over), not_found=lost,
                                              all_ms=[round(x, 1) for x in lat])
        if self.res.get("letter"):
            try:
                c["host: W16M.BIN on the stick equal"] = H.get_vol(self.stick, "W16M.BIN") == H.gen_data(MB16, SEED_C)
                fs = fat_on(DiskView(self.a.base, self.disk, self.qemu_img), read_only=True)
                try:
                    with fs.openbin("/RDCU/R16M.BIN", "r") as f:
                        got = f.read()
                finally:
                    fs.close()
                c["host: R16M.BIN on C: equal"] = got == H.gen_data(MB16, SEED_S)
            except Exception as e:      # a damaged volume is a failure, reported
                self.res["host_compare_error"] = str(e)
        if a.share_case:
            self.shared_log_checks(log)
        elif a.check_irq:
            self.irq_checks(log)
        self.res["passed"] = all(c.values())
        with open(os.path.join(self.dir, "result.json"), "w", newline="\r\n") as f:
            json.dump(self.res, f, indent=1)
        for k in ("latency", "busy_timer_calls", "busy_driver_time", "rtcchk", "dos_time_host_minus_guest_at_boot_s",
                  "dos_time_lost_since_boot_s", "rtctake_interrupts", "driver_time_after_take", "dos_time_drift", "driver_time_drift",
                  "winsim_rtc_lines", "driver_time_after_winsim", "windows_s_rtc_lines", "windows_3_rtc_lines", "driver_time_after_windows_s",
                  "driver_time_after_windows_3", "rtc_as_found", "restarts", "stops", "copies", "checks"):
            v = self.res.get(k)
            if k == "latency":
                v = {s: dict(ms=d["ms"], not_found=d["not_found"]) for s, d in v.items()}
            print(k, json.dumps(v))
        if not self.a.keep_disks:
            # the run's disk is the overlay (the base image is not copied) and the
            # stick: both deleted once result.json is written
            for p in (self.disk, self.stick):
                try:
                    os.remove(p)
                except OSError:
                    pass
        return 0 if self.res["passed"] else 1


def arguments(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--base")
    ap.add_argument("--system", choices=sorted(H.SYSTEMS))
    ap.add_argument("--mem", choices=["raw", "vcpi", "high"])
    ap.add_argument("--driver")
    ap.add_argument("--run")
    ap.add_argument("--hc", choices=["ehci", "xhci", "uhci", "ohci", "none", "mixed"])
    ap.add_argument("--handover", choices=sorted(ho19.SWITCHES))
    ap.add_argument("--port", type=int, default=4871)
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--nasm", default="")
    ap.add_argument("--samples", type=int, default=40)
    ap.add_argument("--share", default="")
    ap.add_argument("--share-case", choices=["passive", "active", "handoff", "prompt", "runaway"])
    ap.add_argument("--shell-symbols")
    ap.add_argument("--selfcheck", action="store_true", help="validate and assemble both peer fixtures without QEMU")
    ap.add_argument("--config-extra", default="")
    ap.add_argument("--ps2", action="store_true")
    ap.add_argument("--restart", action="store_true")
    ap.add_argument("--restarts", type=int, default=0)
    ap.add_argument("--take", action="store_true")
    ap.add_argument("--drift", type=int, default=0)
    ap.add_argument("--win", default="", choices=["", "s", "3"])
    ap.add_argument("--winsim", action="store_true")
    ap.add_argument("--stop", action="store_true")
    ap.add_argument("--check-irq", action="store_true")
    ap.add_argument("--mask-owed", action="store_true")
    ap.add_argument("--mask2", action="store_true")
    ap.add_argument("--brief", action="store_true")
    ap.add_argument("--keep-disks", action="store_true")
    ap.add_argument("--smm", default="auto", choices=["auto", "on", "off"],
                    help="as hostrun.py: smm=off for an xHCI with a USB keyboard at boot")
    a = ap.parse_args(argv)
    if a.selfcheck:
        if a.shell_symbols:
            try:
                a.symbols = shell_symbols(a.shell_symbols)
            except (OSError, ValueError) as error:
                ap.error(str(error))
        return a
    for name in ("base", "system", "mem", "driver", "run", "hc"):
        if not getattr(a, name):
            ap.error("--" + name + " is required")
    if a.handover:
        if a.hc != "mixed" or a.mem != "raw" or any((
            a.config_extra, a.win, a.winsim, a.check_irq, a.share, a.share_case,
            a.restart, a.restarts, a.stop, a.take, a.drift, a.mask2, a.ps2,
        )):
            ap.error("--handover requires its own mixed-controller raw DOS workload")
        a.config_extra = ho19.SWITCHES[a.handover]
        a.brief = True
    elif a.hc == "mixed":
        ap.error("mixed requires --handover")
    if a.share_case:
        switches = set(a.config_extra.upper().split())
        if not a.share or a.hc != "xhci" or a.mem == "high" or a.ps2 or not a.check_irq:
            ap.error("--share-case requires --share DEV, xhci, raw or vcpi, and --check-irq")
        if not 1 <= a.port <= 65533:
            ap.error("--share-case needs three consecutive TCP ports")
        if any((a.stop, a.winsim, a.restart, a.restarts, a.take, a.drift, a.win, a.mask2)):
            ap.error("--share-case has its own workload and stop sequence")
        if a.share_case == "passive":
            if "/POLL" not in switches or a.shell_symbols:
                ap.error("passive requires /POLL and uses no shell symbols")
            a.brief = True
        else:
            if "/IRQ" not in switches or not a.shell_symbols:
                ap.error("active shared cases require /IRQ and --shell-symbols")
            if a.share_case == "active" and a.brief:
                ap.error("active requires the post-fallback stick copies")
            if a.share_case == "handoff" and "/RTC" not in switches:
                ap.error("handoff requires /RTC")
            if a.share_case != "active":
                a.brief = True
            try:
                a.symbols = shell_symbols(a.shell_symbols)
            except (OSError, ValueError) as error:
                ap.error(str(error))
            if a.share_case == "runaway" and "st_irq0" not in a.symbols:
                ap.error("runaway needs the st_irq0 shell symbol")
    elif a.shell_symbols:
        ap.error("--shell-symbols requires an active shared case")
    if a.win and a.check_irq:
        if (a.hc != "ehci" or a.mem != "raw" or not a.ps2 or a.stop or a.winsim or
                not {"/IRQ", "/RTC"}.issubset(a.config_extra.upper().split())):
            ap.error("Windows IRQ checks need EHCI, raw DOS, --ps2, /RTC /IRQ, and just the real start")
    if a.hc == "none":
        a.brief = True
    return a


def selfcheck(a):
    letgo = "dos: irq: lines let go, masked as found, handed over: lines 00000400\n"
    retake = "dos: irq: lines taken again, unmasked at the next pass: lines 00000400\n"
    live = "dos: irq: line unmasked, delivered: line 10, controllers switched on 1\n"
    for running, after, expected in (
        (letgo, retake + live, True),
        ("", retake + live, False),
        (letgo, live, False),
        (letgo, retake, False),
        (letgo + retake, live, False),
        (letgo, live + retake, False),
        ("", letgo + retake + live, False),
    ):
        assert all(windows_irq_lifecycle("3", 10, running, after).values()) == expected
    assert all(windows_irq_lifecycle("s", 10, "", "").values())
    assert not all(windows_irq_lifecycle("s", 10, letgo, retake + live).values())
    assert pic_irq_count("IRQ statistics for isa-i8259:\n 10: 41\nIRQ statistics for other:\n 10: 42\n", 10) == 41
    print("OK: real Windows IRQ checks reject missing or mistimed handoff and check standard-mode retention")
    commands = iter((
        ("i /w 0xcf8", "portl[0x0cf8] = 0x80000000\r\n"),
        ("o /w 0xcf8 0x80001804", ""),
        ("i /w 0xcf8", "portl[0x0cf8] = 0x80001804"),
        ("i /w 0xcfc", "portl[0x0cfc] = 0x10000400"),
        ("o /w 0xcf8 0x80003804", ""),
        ("i /w 0xcf8", "portl[0x0cf8] = 0x80003804"),
        ("i /w 0xcfc", "portl[0x0cfc] = 0x10000001"),
        ("o /w 0xcf8 0x80000000", ""),
        ("i /w 0xcf8", "portl[0x0cf8] = 0x80000000"),
    ))

    def hmp(command):
        expected, reply = next(commands)
        if command != expected:
            return "unsupported HMP I/O command: " + command
        return reply

    probe = SharedIrq.__new__(SharedIrq)
    probe.rig = argparse.Namespace(hmp=hmp)
    assert probe.pci_commands() == {"xhci_cs": 0x10000400, "peer_cs": 0x10000001}
    assert next(commands, None) is None
    print("OK: HMP 32-bit PCI configuration reads, writes and address restoration")
    assert SharedIrq.peer_received({"count": 5, "last": 0x61}, 4, 0x61)
    assert not SharedIrq.peer_received({"count": 4, "last": 0x61}, 4, 0x61)
    assert not SharedIrq.peer_received({"count": 5, "last": 0x62}, 4, 0x61)
    print("OK: prompt peer receive check rejects unchanged counts and wrong bytes")
    from unittest.mock import Mock, patch

    class FixtureAddressWait(Exception):
        pass

    def stop_at_addresses(*_):
        raise FixtureAddressWait

    for system in ("msdos622", "fd14"):
        stock = H.autoexec(system)
        for case in (None, "passive", "active", "handoff", "prompt", "runaway"):
            expected = []
            if case in ("active", "handoff", "runaway"):
                expected = ["C:\\RDCU\\PEERCTL"]
            elif case == "prompt":
                expected = ["PATH C:\\RDCU;" + H.SYSTEMS[system]["path"]]
            batch = boot_batch(system, case)
            assert batch == stock + "".join(line + "\r\n" for line in expected)

    for case in ("passive", "active", "handoff", "prompt", "runaway"):
        probe = SharedIrq.__new__(SharedIrq)
        probe.a = argparse.Namespace(share_case=case)
        probe.rig = argparse.Namespace(q=object())
        probe.wait = stop_at_addresses
        with patch.object(H, "type_text") as type_text:
            try:
                probe.fixture()
            except FixtureAddressWait:
                pass
            else:
                raise AssertionError("fixture did not wait for the guest addresses")
            if case == "passive":
                type_text.assert_called_once_with(probe.rig.q, "C:\\RDCU\\PEERCTL\n")
            else:
                type_text.assert_not_called()
    print("OK: foreground cases start PEERCTL from AUTOEXEC, prompt case leaves DOS at its prompt")

    for attempts, holds in ((7, 7), (8, 7), (7, 8)):
        probe = SharedIrq.__new__(SharedIrq)
        probe.rig = argparse.Namespace(hmp=Mock(), screen=Mock())
        probe.detail, probe.checks = {}, {}
        probe.hold_attempts = 0
        probe.memory = Mock(return_value=struct.pack("<I", 10 + attempts))
        probe.counts = Mock(return_value={"holds": 20 + holds})
        probe.fixture, probe.trial = Mock(), Mock()

        def read_prompt(_, read):
            probe.rig.screen.return_value = ["C:\\>peerctl"]
            assert read() is None
            probe.rig.screen.return_value = [" C:\\>p  "]
            return read()

        probe.wait = read_prompt
        try:
            probe.prompt_trial(10, 20)
        except ValueError as error:
            assert max(attempts, holds) > 7
            assert "seven-release budget" in str(error)
            probe.trial.assert_not_called()
        else:
            assert max(attempts, holds) == 7
            probe.trial.assert_called_once_with("RDC IRQ claim after leaving the prompt", 2)
        probe.rig.hmp.assert_called_once_with("sendkey ret")
        probe.fixture.assert_called_once_with()
        assert probe.detail["prompt command screen"] == ["C:\\>p"]
    print("OK: prompt accepts p, sends only Return to finish, and stops on a budget overrun")
    with tempfile.TemporaryDirectory(dir=Path.cwd(), prefix="peer-selfcheck-") as directory:
        symbols = Path(directory, "shell-symbols.json")
        offsets = {name: "0x%04x" % (0x1200 + 16 * i) for i, name in enumerate(SHELL_OFFSETS)}
        symbols.write_text(json.dumps(dict(offsets, sha256="12" * 32)), encoding="ascii")
        flags = ["--base", "disk.img", "--system", "msdos622", "--mem", "raw", "--driver", "dos",
                 "--run", "run", "--hc", "xhci", "--check-irq"]
        assert arguments(flags + ["--share", "other"]).share_case is None
        share = flags + ["--share", PEER_DEVICE, "--share-case"]
        assert arguments(share + ["passive", "--config-extra=/POLL"]).brief
        active = ["active", "--shell-symbols", str(symbols), "--config-extra=/IRQ"]
        assert arguments(share + active).symbols["irq_blk"] == 0x1200
        handoff = ["handoff", "--shell-symbols", str(symbols), "--config-extra=/IRQ /RTC"]
        assert arguments(share + handoff).brief
        assert arguments(share + ["prompt", *active[1:]]).brief
        symbols.write_text(json.dumps(dict(offsets, st_irq0="0x2000", sha256="12" * 32)), encoding="ascii")
        assert arguments(share + ["runaway", *active[1:]]).symbols["st_irq0"] == 0x2000
        for bad in (share + ["active"], share + active + ["--brief"],
                    share + ["passive", "--config-extra=/IRQ"], share + ["passive"],
                    share + active + ["--port", "65534"]):
            with redirect_stderr(io.StringIO()):
                try:
                    arguments(bad)
                except SystemExit as error:
                    assert error.code == 2
                else:
                    raise AssertionError("CLI accepted an invalid shared case")
        for case in ("active", "passive", "prompt"):
            bins = assemble_peer(a.nasm or rdcukit.nasm(), directory, case == "passive",
                                 prompt=case == "prompt")
            assert bins.get("P.BAT") == (b"PEERCTL\r\n" if case == "prompt" else None)
            assert bins["PEERIRQ.SYS"].count(PEER_MARK) == 1
            probe = SharedIrq.__new__(SharedIrq)
            probe.rig = argparse.Namespace(peer_files=bins)
            address = 0x12340 + bins["PEERIRQ.SYS"].index(PEER_MARK) + len(PEER_MARK)
            assert probe.addresses("PEERIRQ 1234\nPEERCTL 2345\n") == (address, 0x23450)
            assert probe.addresses("PEERIRQ 1234\r\nPEERCTL 2345\r\n") == (address, 0x23450)
            assert probe.addresses("PEERIRQ 1234\r\nPEERCTL FOO\r\n") is None
            bounds = bins["PEERCTL.COM"]
            offset = bounds.index(CTL_MARK) + len(CTL_MARK)
            assert all(0x100 <= value < 0x100 + len(bounds)
                       for value in struct.unpack_from("<HHHH", bounds, offset))
        if a.shell_symbols and a.driver:
            shell = Path(a.driver, "RDCUDOS.SYS").read_bytes()
            assert hashlib.sha256(shell).hexdigest() == a.symbols["sha256"].lower()
            _, iret, pointer = shared_stub(shell)
            assert iret == a.symbols["irq11_iret"]
            assert pointer == a.symbols["irq_blk"] + IRQ_LINE_OFFSET + 4
        if a.driver:
            probe = Base.__new__(Base)
            probe.a = a
            starts = [probe.irq_stub(line, 0x1000) for line in range(16)]
            assert None not in starts, "irq_stub does not find every stub of the staged SYS"
            assert len(set(starts)) == 16
            print("OK: the 16 IRQ stubs of the staged SYS found one by one")
        print("OK: exclusive and shared arguments, shell symbols, PEERIRQ.SYS, PEERCTL.COM and P.BAT")
    return 0


def main():
    a = arguments()
    sys.exit(selfcheck(a) if a.selfcheck else Base(a).go())


if __name__ == "__main__":
    main()
