#!/usr/bin/env python3
"""Run the Windows 3.x communications legs of design record 0016 section 14.9 in QEMU.

One run is one boot of one base (MS-DOS 6.22 with Windows 3.0 or 3.1) with a
role: "stock" boots with a UART COM1 wired to a loopback peer and Windows'
own COMM.DRV; "rdc" boots with no UART, one emulated FT232 wired to the same
kind of peer, the DOS driver loaded, and RDCUCOMM.DRV with RDCUCSV.EXE set
up by RDCUINS /COMM. Both roles use the same logical COM number, and the
answer files STOCK.TXT and RDC.TXT go to commcmp.py.

  commrun.py --leg cmp --role stock --mode 30rm --stage KIT --base B --run DIR --qemu Q --port N
  commrun.py --compare STOCKRUN RDCRUN --leg cmp --mode 30rm
  commrun.py --self-test --work DIR

Each run judges what its own captures show. The cmp and lpt legs also need a
stock and an RDC run of the same mode: --compare reads both run folders and
compares the RDC answers with the stock ones through commcmp.py and its
allowances, and for lpt the bytes each run left at LPT1.

The rig needs no desktop window. The APM and open-byte legs still need
guest probes and are refused by name.
"""
import argparse
import hashlib
from io import StringIO
import json
from pathlib import Path
import re
import socket
import subprocess
import sys
from threading import Event, Thread, Timer
import time

import commcmp
from serrun import TX as SERTEST_TX, round_trip

# mode: (base folder name, base SHA-256, WIN switch, QEMU memory MB)
BASES = {
    "30rm": ("w30", "c392e6ff735373b9462fb5fac9d512bfd1648b2346b14c92c2bb77a897ae180b", "/R", 32),
    "30sm": ("w30", "c392e6ff735373b9462fb5fac9d512bfd1648b2346b14c92c2bb77a897ae180b", "/S", 16),
    "31sm": ("w31", "fbd528a8c7d89f527bb859485d2034537adf94c2aae84db0cc5256a7b907a869", "/S", 32),
}
KIT = {
    "stock": ("RDCUCMT.EXE", "SERTEST.COM"),
    "rdc": ("RDCUDOS.SYS", "RDCUCORE.BIN", "RDCUINS.EXE", "RDCUUNI.EXE",
            "RDCUSBD.INI", "RDCUCOMM.DRV", "RDCUCSV.EXE", "RDCUCMT.EXE",
            "SERTEST.COM"),
}
LEGS = {   # leg: (roles, answer files, what the leg reads)
    "cmp": (("stock", "rdc"), ("STOCK.TXT", "RDC.TXT"), "RDCUCMT on COM1"),
    "lpt": (("stock", "rdc"), ("STOCK.TXT", "RDC.TXT"), "RDCUCMT on LPT1, bytes at the parallel port"),
    "dosba": (("rdc",), ("BEFORE.TXT", "AFTER.TXT"), "SERTEST BIOS and FOSSIL at the prompt before and after Windows"),
    "instl": (("rdc",), ("INSTALL.TXT", "REMOVE.TXT", "SYSINI1.INI", "COMMDRV1.BIN", "INSTWIN.TXT",
                         "SYSINI2.INI", "COMMDRV2.BIN", "REMWIN.TXT"),
              "/COMM install, Windows on it, removal, Windows again"),
    # the merge-blocking probes of RDCUCMT's words (docs/testing/comm-test-program.md)
    "switch": (("rdc", "stock"), ("SWITCH.TXT", "DBOX.TXT"), "a real full-screen DOS box with the USB port open"),
    "exitopen": (("rdc", "stock"), ("EXITOPEN.TXT", "AFTER.TXT"), "Windows ended with a USB and an LPT port still open"),
    "drain": (("rdc",), ("DRAIN.TXT",), "queued output delivered at close, then a reopen"),
    "two": (("rdc",), ("TWOA.TXT", "TWOB.TXT"), "two tasks opening at once"),
    # a control: start a DOS box and open no port, with or without our driver
    "dbox": (("rdc", "stock"), ("DBOX-A.TXT",), "a DOS box started with no port open"),
    # Windows 3.0 standard mode refuses USB COMM (no DPMI 0300h): one open, answered IE_HARDWARE
    "refuse": (("rdc",), ("DRAIN.TXT",), "the clean refusal of a USB port on Windows 3.0"),
}
REFUSE_MODES = ("30sm",)
PROBE_WORDS = {"switch": "SWITCH", "exitopen": "EXITOPEN", "drain": "DRAIN", "two": "TWO", "refuse": "DRAIN", "dbox": "DBOX"}
# INT 14h DX for the first USB slot with no UART and /COM:1.
USB_DOS_PORT = 0
NEEDS_SERTEST = ("dosba", "switch", "exitopen")
NEEDS_PARALLEL = ("lpt", "exitopen", "two", "instl")
# Files the host keeps of the disk as staged, before the guest starts.
HOST_FILES = {"instl": ("SYSTEM.PRE", "COMMDRV.PRE")}
CAPTURE_FILE = {"stock": "STOCK.TXT", "rdc": "RDC.TXT"}
DRIVER_FILE = {"stock": "COMM.DRV", "rdc": "RDCUCOMM.DRV"}
# What qemu_args puts behind COM1: the PC's UART, or QEMU's usb-serial, an FTDI adapter.
DEVICE = {"stock": "uart", "rdc": "ftdi"}
# The instl leg's LPT1 comparison captures, with RDCUCOMM.DRV installed and after its removal.
INSTL_CAPTURES = {"INSTWIN.TXT": "rdc", "REMWIN.TXT": "stock"}
# Offset of the first byte the probe reads back from the peer.
EXIT_BYTES = b"RDCU EXITOPEN COM1\r\n"
ECHO_AFTER = {"dosba": 0, "switch": 0, "drain": 768, "exitopen": len(EXIT_BYTES)}
DRAIN_PAUSE_AFTER = 512
DRAIN_SENT = bytes(65 + i % 26 for i in range(768)) + b"!"
SWITCH_PROMPT_SECONDS = 45
FINAL_BOX_SECONDS = 360
NOT_READY = ("apm", "openbyte")
TX_PEER = b"loopback"
DONE = "RDCUCOMM-RUN-DONE"
FAILED = "RDCUCOMM-RUN-FAILED"
START = "RDCUCOMM-RUN-START"
WINSTART = "RDCUCOMM-WIN-START"
WINEND = "RDCUCOMM-WIN-END"


def set_shell(data, exe):
    text = data.decode("ascii")
    boot = re.search(r"(?ims)^\[boot\][ \t]*\r?\n(.*?)(?=^\[|\Z)", text)
    if boot is None:
        raise ValueError("SYSTEM.INI lacks [boot]")
    section, count = re.subn(r"(?im)^shell[ \t]*=[^\r\n]*", lambda _: "shell=" + exe, boot[1])
    if count != 1:
        raise ValueError("SYSTEM.INI needs one [boot] shell entry")
    return (text[:boot.start(1)] + section + text[boot.end(1):]).encode("ascii")


def cmt_arg(leg, role, mode, answer=None):
    """CMT.ARG: port, answer file, SAFE for 3.1 standard mode, NOBADID for the stock
    comparison there (its driver faults on INICOM with a bad id), NOMODEM for a socket
    peer, PEERLOG so each operator request reaches the rig through the debug console"""
    port = "LPT1" if leg in ("lpt", "instl") else "COM1"
    answer = answer or CAPTURE_FILE[role]
    words = [port, "C:\\RDCU\\" + answer]
    if leg == "dosba":
        words.append("DRAIN")       # a probe that needs no operator; the reading is DOS's view around it
    elif leg in PROBE_WORDS:
        words.append(PROBE_WORDS[leg])
    elif mode == "31sm":
        words.append("SAFE")
    if leg == "cmp" and role == "stock" and mode == "31sm":
        words.append("NOBADID")
    if leg == "cmp":
        words += ["NOMODEM", "PEERLOG"]
    return (" ".join(words) + "\r\n\x1a").encode("ascii")


def announce(marker):
    return [f"ECHO {marker}>>C:\\RDCU\\STAGES.TXT", f"ECHO {marker}"]


def exit_record(program, report):
    """the program's exit status appended to its report: ERRORLEVEL 0, or 1 OR MORE"""
    path = "C:\\RDCU\\" + report
    return [f"IF ERRORLEVEL 1 ECHO {program} ERRORLEVEL 1 OR MORE>>{path}",
            f"IF NOT ERRORLEVEL 1 ECHO {program} ERRORLEVEL 0>>{path}"]


def windows(win):
    return [r"CD \WINDOWS", *announce(WINSTART), "WIN " + win, *announce(WINEND)]


def serial_batch(args, report):
    path = "C:\\RDCU\\" + report
    return [f"C:\\RDCU\\SERTEST {args} > {path}", "IF ERRORLEVEL 1 GOTO FAIL",
            f"C:\\RDCU\\SERTEST E {path}", "IF ERRORLEVEL 1 GOTO FAIL"]


def batch(leg, role, mode):
    """AUTOEXEC.BAT's tail after the driver is loaded; one marker per stage"""
    if leg not in LEGS or role not in LEGS[leg][0]:
        raise ValueError(f"leg {leg} has no role {role}")
    win = BASES[mode][2]
    lines = ["@ECHO OFF", "SET TEMP=C:\\RDCU", "VER > C:\\RDCU\\DOSVER.TXT", *announce(START)]
    if leg == "dosba":
        lines += serial_batch(f"B {USB_DOS_PORT}", "BEFORE.TXT")
        lines += serial_batch(f"F {USB_DOS_PORT}", "FOSSILB.TXT")
        lines += [r"TYPE C:\RDCU\FOSSILB.TXT >> C:\RDCU\BEFORE.TXT"]
    if role == "rdc":
        report = "INSTALL.TXT" if leg == "instl" else "SETUP.TXT"
        lines += [r"C:\RDCU\RDCUINS C:\RDCU /W:C:\WINDOWS /COMM" + (" /STD" if win == "/S" else "") +
                  " < C:\\RDCU\\NO.TXT > C:\\RDCU\\" + report]
        if leg == "instl":
            lines += exit_record("RDCUINS", report)
        lines += ["IF ERRORLEVEL 1 GOTO FAIL"]
    if leg in ("cmp", "lpt", "dosba", *PROBE_WORDS):
        lines += windows(win)
    if leg == "dosba" or (leg == "exitopen" and role == "rdc"):
        lines += serial_batch(f"B {USB_DOS_PORT}", "AFTER.TXT")
    if leg == "dosba":
        lines += serial_batch(f"F {USB_DOS_PORT}", "FOSSILA.TXT")
        lines += [r"TYPE C:\RDCU\FOSSILA.TXT >> C:\RDCU\AFTER.TXT"]
    if leg == "instl":
        # TYPE stops at a Ctrl-Z: the byte copies are the reading, the typed text is for people.
        # Windows starts on the installed driver and again after the removal, each time
        # with the LPT1 comparison as its shell, whose header names the COMM module loaded.
        lines += [r"DIR C:\WINDOWS\SYSTEM\RDCU*.* >> C:\RDCU\INSTALL.TXT",
                  r"TYPE C:\WINDOWS\SYSTEM.INI >> C:\RDCU\INSTALL.TXT",
                  r"COPY /B C:\WINDOWS\SYSTEM.INI C:\RDCU\SYSINI1.INI",
                  r"COPY /B C:\WINDOWS\SYSTEM\COMM.DRV C:\RDCU\COMMDRV1.BIN",
                  *windows(win),
                  r"C:\RDCU\RDCUUNI < C:\RDCU\YES.TXT > C:\RDCU\REMOVE.TXT",
                  *exit_record("RDCUUNI", "REMOVE.TXT"),
                  r"DIR C:\WINDOWS\SYSTEM\RDCU*.* >> C:\RDCU\REMOVE.TXT",
                  r"TYPE C:\WINDOWS\SYSTEM.INI >> C:\RDCU\REMOVE.TXT",
                  r"COPY /B C:\WINDOWS\SYSTEM.INI C:\RDCU\SYSINI2.INI",
                  r"COPY /B C:\WINDOWS\SYSTEM\COMM.DRV C:\RDCU\COMMDRV2.BIN",
                  r"COPY /B C:\RDCU\CMT2.ARG C:\RDCU\CMT.ARG",
                  *windows(win)]
    lines += [*announce(DONE), "GOTO END", ":FAIL", *announce(FAILED), ":END", "PAUSE"]
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def config(role, system="msdos622"):
    # imported late: the self-test needs no disk library
    import hostrun as H
    text = H.config_sys(system, "xms", driver=role == "rdc").rstrip("\r\n")
    return ((text + f" /COM:{USB_DOS_PORT + 1}") if role == "rdc" else text).encode("ascii") + b"\r\n"


def instl_ini(ini):
    """the instl leg's SYSTEM.INI: the comparison as the shell, and a Ctrl-Z at the end that
    Setup and the uninstaller must keep"""
    data = set_shell(ini, r"C:\RDCU\RDCUCMT.EXE")
    return data if data.endswith(b"\x1a") else data + b"\x1a"


def windows_tree(image):
    """C:\\WINDOWS of a base image, only read: (directories, parents first; files)"""
    import hostrun as H
    from pyfatfs.PyFatFS import PyFatFS
    fs = PyFatFS(str(image), offset=H.part_offset(str(image)), read_only=True)
    try:
        directories, files = ["/WINDOWS"], {}
        for directory in directories:        # grows as it is walked
            for name in fs.listdir(directory):
                path = directory + "/" + name
                if fs.getinfo(path).is_dir:
                    directories.append(path)
                else:
                    files[path] = fs.readbytes(path)
        return directories, files
    finally:
        fs.close()


def stage_files(args, role, leg, ini):
    stage = args.stage
    files = {}
    for name in KIT[role]:
        path = stage / name
        if not path.is_file():
            if name == "SERTEST.COM":
                continue            # required only by NEEDS_SERTEST
            raise FileNotFoundError(path)
        files["/RDCU/" + name] = path.read_bytes()
    if leg in NEEDS_SERTEST and "/RDCU/SERTEST.COM" not in files:
        raise FileNotFoundError(stage / "SERTEST.COM")
    arg = cmt_arg(leg, role, args.mode, "INSTWIN.TXT" if leg == "instl" else None)
    files.update({
        "/RDCU/CMT.ARG": arg, "/RDCU/STAGES.TXT": b"", "/RDCU/DOSVER.TXT": b"",
        "/RDCU/NO.TXT": b"N\r\nN\r\nN\r\n", "/RDCU/YES.TXT": b"Y\r\nY\r\nY\r\n",
        "/FDCONFIG.SYS" if args.freedos else "/CONFIG.SYS": config(role, "fd14" if args.freedos else "msdos622"),
        "/FDAUTO.BAT" if args.freedos else "/AUTOEXEC.BAT": batch(leg, role, args.mode),
        "/WINDOWS/SYSTEM.INI": instl_ini(ini) if leg == "instl" else set_shell(ini, r"C:\RDCU\RDCUCMT.EXE"),
    })
    if leg == "instl":
        files["/RDCU/CMT2.ARG"] = cmt_arg(leg, role, args.mode, "REMWIN.TXT")
    if leg in ("switch", "dbox"):
        files["/RDCU/DBOX.PIF"] = dos_box_pif()
    return files


def dos_box_pif():
    """A Windows 3.x PIF (369 bytes) for C:\\COMMAND.COM /C C:\\RDCU\\DBOX.BAT with the DOS port index;
    in real and standard mode a DOS program always takes the full screen"""
    data = bytearray(0x171)
    data[2:0x20] = b"RDC COMM DOS BOX".ljust(30)
    data[0x20:0x22] = (640).to_bytes(2, "little")
    data[0x22:0x24] = (128).to_bytes(2, "little")
    data[0x24:0x63] = b"C:\\COMMAND.COM".ljust(63, b"\0")
    data[0x63] = 0x10                                 # close window on exit
    data[0x65:0xA5] = b"C:\\RDCU".ljust(64, b"\0")
    command = f"/C C:\\RDCU\\DBOX.BAT {USB_DOS_PORT}"
    data[0xA5:0xE5] = command.encode("ascii").ljust(64, b"\0")
    # Basic display and interrupt defaults in the retail Windows 2.03 EDITOR.PIF.
    data[0xE5:0xED] = bytes((0x7F, 1, 0, 0xFF, 25, 80, 0, 0))
    data[1] = sum(data[2:]) & 0xFF
    return bytes(data)


def stage_markers(text):
    return {line.strip() for line in text.splitlines()}


def terminal(text):
    seen = stage_markers(text)
    return FAILED if FAILED in seen else DONE if DONE in seen else None


PEER_LINE = re.compile(r"RDCUPEER ([^|\r\n]*)\|([^\r\n]*)")
PEER_ACTIONS = {
    "serial-ready": ("Isolate the target. Set the peer to 9600 8N1, "
                     "flow control off, and stop sending. Click OK when ready.", b""),
    "replace-old": ("Peer: send ASCII O once, then click OK.", b"O"),
    "replace-new": ("Peer: send ASCII N once, then click OK.", b"N"),
    "dcb-data": ("Peer: send ASCII Q once, then click OK. Leave RX idle through the sweep.", b"Q"),
    "rx-fill": ("Peer: send 16 ASCII F bytes at 9600 8N1, then click OK.", b"F" * 16),
    "rx-overflow": ("Peer: send 4 ASCII X bytes, then click OK.", b"X" * 4),
    "suspend-retained": ("Peer: send ASCII S once, then click OK.", b"S"),
    "suspend-overrun": ("While suspended, send 32 ASCII X bytes, then click OK.", b"X" * 32),
    "receive": ("Peer: send ASCII R once, then click OK.", b"R"),
    "receive-rearm": ("Peer: send ASCII R once, then click OK.", b"R"),
}


class Peer:
    """Collect the serial wire and send only the selected leg's replies."""

    def __init__(self, connection, echo_after=None, receipt=None, pause_after=None):
        self.connection, self.wire, self.failed, self.ended = connection, bytearray(), False, False
        self.stopping = Event()
        self.pause_after = pause_after
        self.connection.settimeout(0.5)
        self.echo_after = echo_after
        self.receipt = receipt
        self.thread = Thread(target=self.run)

    def run(self):
        try:
            while not self.stopping.is_set():
                offset = len(self.wire)
                size = 256
                if self.pause_after is not None and offset < self.pause_after:
                    size = min(size, self.pause_after - offset)
                try:
                    chunk = self.connection.recv(size)
                except TimeoutError:
                    continue
                if not chunk:
                    self.failed = True      # end() is called before QEMU's exit ends the stream
                    return
                self.wire.extend(chunk)
                if self.receipt and offset < len(self.receipt) <= len(self.wire):
                    if self.wire.startswith(self.receipt):
                        self.send(b"!")
                if self.echo_after is not None and len(self.wire) > self.echo_after:
                    self.send(chunk[max(0, self.echo_after - offset):])
                if len(self.wire) == self.pause_after:
                    self.stopping.wait(1.0)
        except OSError:
            self.failed = True

    def send(self, data):
        self.connection.sendall(data)

    def end(self):
        """Stop reading while QEMU still runs, take what is waiting, and see whether the
        port's connection is still there."""
        if self.ended:
            return
        self.ended = True
        self.stopping.set()
        self.thread.join(timeout=5)
        if self.thread.is_alive():
            self.failed = True
            return
        try:
            self.connection.setblocking(False)
            while True:
                chunk = self.connection.recv(4096)
                if not chunk:
                    self.failed = True
                    return
                self.wire.extend(chunk)
        except BlockingIOError:
            pass
        except OSError:
            self.failed = True

    def finish(self):
        self.end()
        try:
            self.connection.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.connection.close()
        return not self.failed


class PeerRequests:
    def __init__(self):
        self.offset = 0
        self.log = []

    def serve(self, e9, peer, q, deadline):
        data = e9.read_bytes() if e9.is_file() else b""
        lines = data[self.offset:].split(b"\n")[:-1]
        for line in lines:
            if time.monotonic() >= deadline:
                break
            self.offset += len(line) + 1
            found = PEER_LINE.fullmatch(line.decode("ascii", "replace"))
            if not found:
                if line.startswith(b"RDCUPEER"):
                    self.log.append({"phase": None, "bytes": None, "entered": False})
                continue
            phase, instruction = found.groups()
            expected, action = PEER_ACTIONS.get(phase, (None, None))
            if instruction != expected or any(item["phase"] == phase for item in self.log):
                action = None
            request = {"phase": phase, "bytes": None, "entered": False}
            self.log.append(request)
            if action is None:
                continue
            if action:
                peer.send(action)
            request["bytes"] = action.decode("ascii")
            if action:
                time.sleep(min(1, max(0, deadline - time.monotonic())))
            if time.monotonic() >= deadline:
                return
            # The guest emits the request from the active message box.
            q.keys("ret")
            request["entered"] = True


DIALOG_PNG_BYTES = 3000    # a blank desktop screendump is about 2,100 bytes, a message box 4,000 or more


def dialog_png(size):
    """Whether a screendump of this many bytes shows more than the empty desktop"""
    return size > DIALOG_PNG_BYTES


def dialog_on_screen(q, path):
    """Take a screendump (kept as the record) and say whether a dialog is showing"""
    q.cmd("screendump", filename=str(path), format="png")
    for _ in range(20):
        if path.is_file() and path.stat().st_size:
            break
        time.sleep(0.1)
    return path.is_file() and dialog_png(path.stat().st_size)


def peer_phases(leg, capture):
    if leg != "cmp":
        return []
    phases = list(PEER_ACTIONS)[:6]
    table = rows(capture.decode("ascii", "replace"))
    if any(row[:2] == ["SuspendOpenCommPorts", "one-open-port"] for row in table):
        phases += ["suspend-retained", "suspend-overrun"]
    if any(row[:2] in (["EnableCommNotification", "delivery,rx=1,tx=1"],
                        ["EnableNotification", "delivery,rx=1,tx=1"]) for row in table):
        phases += ["receive", "receive-rearm"]
    return phases


def accel_args(args):
    """The default is the slow deterministic TCG the legs were written for; whpx is for a control"""
    if getattr(args, "accel", "tcg") == "whpx":
        return ["-accel", "whpx,kernel-irqchip=off", "-accel", "tcg"]
    return ["-accel", "tcg", "-icount", "shift=7,sleep=off"]


def qemu_args(args, role, leg, disk, listener):
    cmd = [str(args.qemu), "-S", "-machine", "pc,usb=off", "-cpu", "qemu64" if getattr(args, "accel", "tcg") == "whpx" else "pentium", "-m", str(BASES[args.mode][3]),
           "-vga", "std", "-display", "none", "-net", "none",
           "-drive", f"file={disk},format=qcow2,if=ide,index=0", "-boot", "c",
           "-qmp", f"tcp:127.0.0.1:{args.port},server=on,wait=off",
           "-parallel", f"file:{args.run / 'parallel.bin'}" if leg in NEEDS_PARALLEL else "none",
           *accel_args(args), "-no-reboot",
           "-debugcon", "file:" + str(args.run / "e9.log"),
           "-d", "cpu_reset,guest_errors", "-D", str(args.run / "debug.log")]
    chardev = ["-chardev", f"socket,id=bridge,host=127.0.0.1,port={listener.getsockname()[1]},server=off"]
    if role == "stock":
        cmd += chardev + ["-serial", "chardev:bridge"]
    else:
        cmd += ["-serial", "none", "-device", "piix3-usb-uhci,id=hc0"] + chardev + [
            "-device", "usb-serial,id=ft232,bus=hc0.0,port=2,chardev=bridge"]
    return cmd


def close_qmp(q):
    error = None
    try:
        q.cmd("quit")
    except EOFError:
        # QEMU can close a clean quit before sending its reply.
        pass
    except (OSError, RuntimeError) as exc:
        error = str(exc)
    for close in (q.f.close, q.close):
        try:
            close()
        except OSError as exc:
            if error is None:
                error = str(exc)
    return error


def run_guest(args, role, leg):
    import hostrun as H
    base = args.base
    name, digest = BASES[args.mode][:2]
    with base.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
            raise ValueError("base image hash differs from the COMM fixture")
    args.run.mkdir(parents=True)
    disk = str(args.run / "comm.qcow2")
    # --freedos: the disk is the FreeDOS base, with the Windows of --base copied in
    H.make_disk(str(args.freedos or base), disk, str(args.qemu))
    directories, tree = windows_tree(base) if args.freedos else ((), {})
    if args.freedos:
        H.put_files(disk, tree, overlay_dirs=directories)
    ini = H.get_file(disk, "/WINDOWS/SYSTEM.INI")
    stock_driver = H.get_file(disk, "/WINDOWS/SYSTEM/COMM.DRV")
    staged = stage_files(args, role, leg, ini)
    H.put_files(disk, staged)
    if leg == "instl":
        (args.run / "SYSTEM.PRE").write_bytes(staged["/WINDOWS/SYSTEM.INI"])
        if stock_driver is not None:
            (args.run / "COMMDRV.PRE").write_bytes(stock_driver)
    # The port's device and RDC's file, which the compare step needs and no capture names.
    result = {"leg": leg, "role": role, "mode": args.mode, "device": DEVICE[role], "checks": {}}
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(min(60, args.timeout))
        cmd = qemu_args(args, role, leg, disk, listener)
        H.smm_rule(cmd)
        (args.run / "qemu.cmd.txt").write_text(subprocess.list2cmdline(cmd) + "\n", encoding="ascii")
        peer = q = None
        with (args.run / "qemu.log").open("wb") as out:
            proc = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
            deadline = time.monotonic() + args.timeout
            requests = PeerRequests()
            seen = ""
            watchdog = Timer(args.timeout, proc.kill)
            watchdog.start()
            try:
                connection, _ = listener.accept()
                peer = Peer(connection, echo_after=ECHO_AFTER.get(leg),
                            receipt=EXIT_BYTES if leg == "exitopen" else None,
                            pause_after=DRAIN_PAUSE_AFTER if leg == "drain" else None)
                peer.thread.start()
                q = H.Qmp(args.port, timeout=min(10, args.timeout))
                q.cmd("cont")
                last_screen = last_shot = 0.0
                started = time.monotonic()
                last_dialog_look = 0.0
                # Leave time to see the DOS marker after dismissing a final box.
                final_box_at = min(started + FINAL_BOX_SECONDS,
                                   started + 0.9 * (deadline - started))
                switch_prompt_pending = leg == "switch"
                while time.monotonic() < deadline and proc.poll() is None:
                    requests.serve(args.run / "e9.log", peer, q, deadline)
                    if any(request["bytes"] is None for request in requests.log):
                        break
                    now = time.monotonic()
                    final_box_due = final_box_at is not None and final_box_at <= now
                    if final_box_due or now - last_screen >= 15:
                        last_screen = now
                        seen = "\n".join(H.screen_text(q, str(args.run / "poll.vga")))
                        if terminal(seen):
                            break
                    now = time.monotonic()
                    if final_box_due and now < deadline:
                        if dialog_on_screen(q, args.run / "before-final-enter.png"):
                            q.keys("ret")
                            result["final_box_enter"] = True
                            final_box_at = None
                            switch_prompt_pending = False
                        else:
                            final_box_at = now + 5      # no box yet: look again
                    elif (switch_prompt_pending and started + SWITCH_PROMPT_SECONDS <= now < deadline
                          and now - last_dialog_look >= 5):
                        # WINOLDAP defaults to Yes when starting DOS with COM1 open.
                        last_dialog_look = now
                        if dialog_on_screen(q, args.run / "before-switch-enter.png"):
                            q.keys("ret")
                            result["switch_prompt_enter"] = True
                            switch_prompt_pending = False
                    if time.monotonic() - last_shot >= 90:
                        # A picture of the screen for a reading that stalls in Windows.
                        last_shot = time.monotonic()
                        try:
                            q.cmd("screendump", filename=str(args.run / "last.png"), format="png")
                        except ConnectionError:
                            raise
                        except (OSError, RuntimeError):
                            pass
                    time.sleep(min(0.2, max(0, deadline - time.monotonic())))
            except (OSError, EOFError, RuntimeError) as error:
                result["run_error"] = str(error)
            finally:
                result["checks"]["run reached its end marker"] = terminal(seen) == DONE
                result["checks"]["host watchdog stayed within budget"] = time.monotonic() < deadline
                result["checks"]["guest transport completed"] = "run_error" not in result
                result["peer_requests"] = requests.log
                (args.run / "screen.txt").write_text(seen, encoding="ascii", errors="replace")
                if peer:
                    peer.end()               # before QEMU's exit resets the socket
                if q:
                    qmp_error = close_qmp(q)
                    result["checks"]["QMP quit completed"] = qmp_error is None
                    if qmp_error is not None:
                        result["qmp_quit_error"] = qmp_error
                try:
                    result["qemu_exit"] = proc.wait(timeout=15)
                    result["checks"]["QEMU stopped cleanly"] = result["qemu_exit"] == 0
                except subprocess.TimeoutExpired:
                    result["checks"]["QEMU stopped cleanly"] = False
                    proc.kill()
                    proc.wait(timeout=15)
                watchdog.cancel()
                watchdog.join()
                if peer:
                    result["checks"]["peer socket stayed up"] = peer.finish()
    for answer in LEGS[leg][1]:
        data = H.get_file(disk, "/RDCU/" + answer)
        if data is not None:
            (args.run / answer).write_bytes(data)
        if leg == "exitopen" and role == "stock" and answer == "AFTER.TXT":
            continue                # no DOS round trip follows on the UART
        if leg in ("dosba", "instl") or leg in PROBE_WORDS or answer == ("STOCK.TXT" if role == "stock" else "RDC.TXT"):
            result["checks"][f"{answer} read back"] = bool(data)
    for extra in ("STAGES.TXT", "DOSVER.TXT", "SETUP.TXT"):
        data = H.get_file(disk, "/RDCU/" + extra)
        if data is not None:
            (args.run / extra).write_bytes(data)
    wire = bytes(peer.wire) if peer else b""
    (args.run / "peer.bin").write_bytes(wire)
    parallel = (args.run / "parallel.bin").read_bytes() if (args.run / "parallel.bin").is_file() else b""
    found = {}
    for name in (*LEGS[leg][1], *HOST_FILES.get(leg, ())):
        if (args.run / name).is_file():
            found[name] = (args.run / name).read_bytes()
    capture = found.get(CAPTURE_FILE[role], b"")
    # Of the bytes given to the guest: the kit's folder can be rebuilt meanwhile.
    kit = fnv1a(staged["/RDCU/" + DRIVER_FILE["rdc"]]) if role == "rdc" else None
    result["checks"]["every peer instruction was recognized"] = all(
        request["bytes"] is not None for request in requests.log)
    result["checks"]["every expected peer phase was served"] = (
        [request["phase"] for request in requests.log] == peer_phases(leg, capture)
        and all(request["entered"] for request in requests.log))
    result["kit"] = kit
    result["checks"].update(judge(leg, found, wire, parallel, role, args.mode, kit))
    (args.run / "result.json").write_text(json.dumps(result, indent=1) + "\n", encoding="ascii")
    return print_checks(result["checks"])


def print_checks(checks):
    print("%d of %d checks" % (sum(bool(v) for v in checks.values()), len(checks)))
    for label, ok in checks.items():
        if not ok:
            if label.startswith("INCONCLUSIVE "):
                print(label.replace("INCONCLUSIVE if ", "INCONCLUSIVE: ", 1))
            else:
                print("FAILED: " + label)
    return 0 if checks and all(checks.values()) else 1


def rows(text):
    return [line.split("\t") for line in text.splitlines() if line.strip()]


def value_row(call, args, value):
    return (call, args, str(value), "-", "-")


def serial_rows(tx):
    return [value_row("OpenComm", f"port=COM1,rx=64,tx={tx}", 0),
            value_row("SetCommState", "COM1,9600-8N1", 0)]


def echo_rows(phase, payload):
    return [("ReadComm", phase, str(len(payload)), "-", payload.hex().upper()),
            ("GetCommError", phase, "0", "0000", r"status=[0-9A-F]{2},in=0,out=[0-9]{1,5}")]


DONE_ROW = value_row("Done", "-", 1)
LPT_OPEN = value_row("OpenComm", "port=LPT1,rx=0,tx=64", 128)
BOTH_OPEN = value_row("Prerequisite", "both-open", 1)
ONE_BROKER = value_row("BrokerWindows", "-", 1)
BEFORE_BYTES = b"RDCU BEFORE\r\n"
AFTER_BYTES = b"RDCU AFTER\r\n"
PROBE_SCHEMAS = {
    "SWITCH.TXT": [
        value_row("Prerequisite", "batch-ready", 1), *serial_rows(64),
        value_row("WriteComm", "COM1,before,13", 13),
        *echo_rows("COM1,before", BEFORE_BYTES),
        value_row("WinExec", "DBOX.PIF", "handle"),
        value_row("Prerequisite", "dos-done", 1), value_row("WriteComm", "COM1,after,12", 12),
        *echo_rows("COM1,after", AFTER_BYTES), value_row("CloseComm", "COM1", 0), DONE_ROW,
    ],
    "EXITOPEN.TXT": [
        *serial_rows(64), LPT_OPEN,
        value_row("WriteComm", "COM1,20", 20), value_row("WriteComm", "LPT1,20", 20),
        ("GetCommError", "LPT1,after-write", "0", "0000", r"status=[0-9A-F]{2},in=0,out=0"),
        *echo_rows("COM1,exit-ack", b"!"), DONE_ROW,
    ],
    "DRAIN.TXT": [
        *serial_rows(1024), value_row("WriteComm", "COM1,768", 768),
        ("GetCommError", "COM1,write-loop", "(?:0|256)", "(?:0000|0100)", "-"),
        ("GetCommError", "COM1,pre-close", "0", "0000", r"status=[0-9A-F]{2},in=[0-9]{1,5},out=[0-9]{1,5}"),
        value_row("CloseComm", "COM1,drain", 0), *serial_rows(64),
        value_row("WriteComm", "COM1,reopen,1", 1),
        ("GetCommError", "COM1,reopen,pre-read", "0", "0000",
         r"status=[0-9A-F]{2},in=[0-9]{1,5},out=[0-9]{1,5}"),
        *echo_rows("COM1,reopen", b"!"),
        value_row("CloseComm", "COM1,reopen", 0), DONE_ROW,
    ],
    "TWOA.TXT": [
        value_row("Prerequisite", "rendezvous-reset", 1),
        value_row("WinExec", "TWOB", "handle"),
        value_row("Prerequisite", "child-ready", 1), value_row("Prerequisite", "go", 1),
        *serial_rows(64), BOTH_OPEN, ONE_BROKER, value_row("WriteComm", "COM1,11", 11),
        value_row("Prerequisite", "child-finished", 1), value_row("CloseComm", "COM1", 0), DONE_ROW,
    ],
    "TWOB.TXT": [
        value_row("Prerequisite", "go", 1), LPT_OPEN,
        value_row("Prerequisite", "open-overlap", "[01]"), BOTH_OPEN, ONE_BROKER,
        value_row("OpenComm", "port=COM1,duplicate,rx=64,tx=64", r"-[1-9][0-9]{0,4}"),
        value_row("WriteComm", "LPT1,11", 11), value_row("CloseComm", "LPT1", 0), DONE_ROW,
    ],
}
STATUS = re.compile(r"status=[0-9A-F]{2},in=(\d+),out=(\d+)")


def row_matches(row, expected):
    if len(row) != 5 or tuple(row[:2]) != expected[:2] or not re.fullmatch(expected[3], row[3]):
        return False
    if row[0] == "WinExec":
        return bool(re.fullmatch(r"[1-9]\d{1,4}", row[2]) and 32 <= int(row[2]) <= 65535
                    and row[4] == "-")
    if not (re.fullmatch(expected[2], row[2]) and re.fullmatch(expected[4], row[4])):
        return False
    if row[0] == "OpenComm" and row[2].startswith("-") and int(row[2]) < -32768:
        return False
    if row[:2] == ["GetCommError", "COM1,write-loop"]:
        return int(row[2]) == int(row[3], 16)
    if row[0] == "reccom" and row[2] != "unavailable":
        return -32768 <= int(row[2]) <= 32767
    status = STATUS.fullmatch(row[4])
    return not status or all(0 <= int(n) <= 65535 for n in status.groups())


def probe_row(table, call, args):
    return next((row for row in table if len(row) == 5 and row[:2] == [call, args]), [])


def owned_replies(lines):
    requests = [(0x00E3, 0x8008), (0x015A, 0x8008), (0x025A, 0x805A),
                (0x035A, 0x8008), (0x045A, 0x045A)]
    expected = [(request, reply, flags) for request, reply in requests for flags in (0x0203, 0x0202)]
    if len(lines) != len(expected):
        return False
    for line, (request, reply, input_flags) in zip(lines, expected):
        match = re.fullmatch(rb"INT14 ((?:[0-9A-F]{4} ){7})([0-9A-F]{4})", line)
        if not match:
            return False
        ax_in, flags_in, ax, bx, cx, dx, flags = (int(n, 16) for n in match[1].split())
        ticks = int(match[2], 16)
        if ((ax_in, ax, bx, cx, dx) != (request, reply, 0xA55A, 0x5AA5, USB_DOS_PORT) or
                flags != flags_in or flags_in & 0x0FD7 != input_flags or ticks > 1):
            return False
    return True


def fnv1a(data):
    """the FNV-1a hash RDCUCMT's capture header gives of the COMM module's file"""
    value = 2166136261
    for byte in data:
        value = (value ^ byte) * 16777619 & 0xFFFFFFFF
    return "%08X" % value


def windows_of(mode):
    """the Windows version and mode a capture header names for a base"""
    folder, _, win, _ = BASES[mode]
    return ("3.00" if folder == "w30" else "3.10"), ("real" if win == "/R" else "standard")


def missing(checks, what):
    """data a check needs is not in the run: the check is not made, this is said instead"""
    checks["captured: " + what] = False


def read_capture(data):
    """a comparison capture's rows and commcmp's (setup, driver, skipped), or the reason
    it is not a whole capture"""
    try:
        answers = commcmp.read_answers(StringIO(data.decode("ascii"), newline=""))
        return answers, commcmp.validate_capture(answers), None
    except ValueError as error:
        return None, None, str(error)


def capture_checks(checks, name, data, port, role, mode, fingerprint):
    """what one comparison capture shows alone: every case of the probe in order, taken in
    the base's Windows and mode on the port, with the role's COMM module loaded and, where
    known, the file whose FNV-1a is fingerprint (RDC's always needs it). Its rows, or None"""
    if not data:
        missing(checks, name)
        return None
    answers, parsed, error = read_capture(data)
    checks[f"{name} holds every case of the probe in order" + (f" ({error})" if error else "")] = not error
    if error:
        return None
    setup, driver, skipped = parsed
    version, windows_mode = windows_of(mode)
    if port.startswith("COM"):
        asked = cmt_arg("cmp", role, mode).decode("ascii").split()
        for option, what, cases in (("NOBADID", "INICOM with a bad id", (commcmp.SKIPPED_BAD_ID,)),
                                    ("SAFE", "INICOM without queues", (commcmp.SKIPPED_NO_QUEUES,)),
                                    ("NOMODEM", "the modem line cases", commcmp.SKIPPED_MODEM.values())):
            checks[f"{name} skips {what} exactly when CMT.ARG says {option}"] = (
                any(case in skipped for case in cases) == (option in asked))
    checks[f"{name} was taken in Windows {version} {windows_mode} mode on {port}"] = (
        setup == (version, windows_mode, port))
    checks[f"{name} was taken with {DRIVER_FILE[role]} loaded"] = driver[0] == DRIVER_FILE[role]
    if fingerprint is not None:
        checks[f"{name}'s {DRIVER_FILE[role]} is the file with FNV-1a {fingerprint}"] = driver[1] == fingerprint
    elif role == "rdc":
        missing(checks, "the kit's " + DRIVER_FILE[role] + " for its fingerprint")
    return answers


def accepted_bytes(answers):
    """what a capture says its driver took for the port: the count of A bytes WriteComm and
    CommWriteString accepted, and TransmitCommChar's characters with return 0 in order, each
    required for the open target, optional for the closed target and the bad ids, for which
    a stock driver returns 0 with or without sending. WriteComm returns the count negated
    where the driver set an error, as on a short write; on a port that is not open its
    -1 is no count, and neither is more than was asked"""
    count, chars = 0, []
    for call, args, result, _, _ in (a for a in answers if len(a) == 5):
        asked = re.search(r",count=([0-9]+),data=41-repeat$", args)
        if call in ("WriteComm", "CommWriteString") and asked and re.fullmatch(r"-?[0-9]{1,5}", result):
            took = int(result)
            if took < 0 and call == "WriteComm" and args.startswith("target,"):
                took = -took
            if 0 < took <= int(asked[1]):
                count += took
        elif call == "TransmitCommChar" and result == "0":
            chars.append((int(args.rsplit("=", 1)[1]), args.startswith("target,")))
    return count, chars


def target_bytes(answers):
    """how many bytes a capture's driver accepted for the open target: its A bytes
    and its TransmitCommChar characters with return 0"""
    count, chars = accepted_bytes(a for a in answers if a[1].startswith("target,"))
    return count + len(chars)


def phase_matches(answers, phase, data):
    """whether data is exactly what the capture's writes in one phase account for: its A
    bytes and its TransmitCommChar characters with return 0, each one required, nothing else"""
    count, chars = accepted_bytes(a for a in answers if a[1].startswith(phase + ","))
    return (len(data) == count + len(chars)
            and bytes_match(data, count, [(char, True) for char, _ in chars]))


def bytes_match(data, count, chars):
    """the port's A bytes number count and its 80h and FFh bytes are chars in order, an
    optional one present or not; TransmitCommChar may pass queued A bytes"""
    sent = [byte for byte in data if byte in (0x80, 0xFF)]
    ends = {0}
    for value, required in chars:
        ends = {i + 1 for i in ends if i < len(sent) and sent[i] == value} | (set() if required else ends)
    return data.count(b"A") == count and len(sent) in ends


def judge_port(leg, role, mode, files, wire, parallel, kit):
    """a cmp or lpt run alone: its capture, and the bytes the capture says reached the port"""
    checks = {}
    name, port = CAPTURE_FILE[role], "LPT1" if leg == "lpt" else "COM1"
    answers = capture_checks(checks, name, files.get(name), port, role, mode, kit if role == "rdc" else None)
    data = parallel if leg == "lpt" else wire
    if data is None:
        missing(checks, "parallel.bin" if leg == "lpt" else "peer.bin")
    elif answers is not None:
        count, chars = accepted_bytes(answers)
        checks[f"{port} received the {count} A bytes and the characters {name} accepted"] = (
            bytes_match(data, count, chars))
    if leg == "lpt":
        if data is not None:
            checks["LPT1 received only the probe's A, 80h and FFh bytes"] = set(data) <= {0x41, 0x80, 0xFF}
        if wire is None:
            missing(checks, "peer.bin")
        else:
            checks["nothing reached the serial peer"] = wire == b""
    elif data is not None:
        if answers is not None:
            checks[f"COM1 received no more of a direct byte than {name}'s driver took"] = all(
                data.count(byte) <= took for byte, took in direct_sends(answers).items())
            checks["COM1 received the probe's direct bytes first, the notification phases' T last of them"] = (
                direct_bytes(data, answers) is not None)
        checks["COM1 received only bytes the probe writes"] = set(data) <= {0x41, 0x80, 0xFF} | set(DIRECT_BYTES)
    return checks


# What the probe sends through COMM.DRV's own entries (sndcom T and V, ctx ! and ?).
DIRECT_BYTES = b"TV!?"


def direct_bytes(wire, answers):
    """the peer's bytes of the probe's direct calls before its notification phases, or None
    where one comes after an ordinary byte (A, 80h or FFh, which bytes_match judges) or the
    T of each phase's accepted sndcom does not end them: the probe has drained all of them
    before its ordinary writes. The stock Windows 3.0 driver has no notification entry, so the
    probe skips those phases on it (commcmp.allow.json) and they differ by design"""
    sent = wire[:len(wire) - len(wire.lstrip(DIRECT_BYTES))]
    notified = sum(a[0] == "sndcom" and a[1].startswith("transmit") and a[2] == "0" for a in answers)
    if any(byte in DIRECT_BYTES for byte in wire[len(sent):]) or not sent.endswith(b"T" * notified):
        return None
    return sent[:len(sent) - notified]


def direct_sends(answers):
    """how many of each direct byte the capture says its driver took: sndcom's V for the new
    queues and T otherwise, ctx's ! (33) and ? (63)"""
    took = dict.fromkeys(DIRECT_BYTES, 0)
    for call, args, result, _, _ in (a for a in answers if len(a) == 5):
        if result == "0" and call == "sndcom":
            took[ord("V" if args == "replace-new-tx" else "T")] += 1
        elif result == "0" and call == "ctx" and args.startswith("held,byte="):
            took[int(args.rsplit("=", 1)[1])] += 1
    return took


def judge_pair(leg, stock_files, rdc_files, stock_parallel=None, rdc_parallel=None, allow=None, device=None,
               wires=None):
    """a stock and an RDC run of one cmp or lpt leg and mode: commcmp.py's comparison of the
    two captures under commcmp.allow.json, with the device behind RDC's COM port, and for
    lpt the bytes at LPT1. For cmp, wires is what the peer received from the stock and the RDC
    run: the probe's direct bytes must be the same. The checks, and the comparison's report lines"""
    checks, report, parsed = {}, [], {}
    for role, files in (("stock", stock_files), ("rdc", rdc_files)):
        name = CAPTURE_FILE[role]
        if not files.get(name):
            missing(checks, f"the {role} run's {name}")
            continue
        answers, setup, error = read_capture(files[name])
        checks[f"the {role} run's {name} holds every case of the probe in order"] = not error
        if error:
            report.append(f"{role} {name}: {error}")
        else:
            parsed[role] = answers, setup
    if len(parsed) == 2:
        try:
            commcmp.validate_pair(parsed["stock"][1], parsed["rdc"][1])
            error = None
        except ValueError as exc:
            error = str(exc)
            report.append("pair: " + error)
        checks["both captures name one Windows, mode and port, agree on skipped cases, "
               "and name COMM.DRV then RDCUCOMM.DRV"] = not error
        with (allow or commcmp.ALLOW).open(encoding="ascii") as stream:
            allowed = commcmp.read_allowances(stream)
        out = StringIO()
        unexpected = commcmp.compare(parsed["stock"][0][1:], parsed["rdc"][0][1:], allowed, out,
                                     parsed["stock"][1][0], device)
        report += out.getvalue().splitlines()
        checks["RDC's answers differ from the stock driver's only where commcmp.allow.json allows"] = (
            unexpected == 0)
    if leg == "cmp" and wires:
        if None in wires:
            missing(checks, "peer.bin of both runs")
        elif len(parsed) == 2:
            sent = [direct_bytes(wire, parsed[role][0]) for role, wire in zip(("stock", "rdc"), wires)]
            checks["RDC sent the peer the probe's direct bytes the stock driver sent"] = (
                None not in sent and sent[0] == sent[1])
            if None not in sent and sent[0] != sent[1]:
                report.append("COM1 direct bytes: stock %d (%s), RDC %d (%s)" % (
                    len(sent[0]), runs_of(sent[0]), len(sent[1]), runs_of(sent[1])))
    if leg == "lpt":
        if stock_parallel is None or rdc_parallel is None:
            missing(checks, "parallel.bin of both runs")
        else:
            # Stock Windows 3.1 prints on a closed LPT handle, a bug RDC does not copy:
            # RDC's bytes are the stock bytes its open target accepted. Stock's later
            # bytes must be there on Windows 3.1, as many and as the stock capture's
            # writes on the closed handle say it accepted. Windows 3.0 returns 0 for a
            # closed handle's characters without sending them, and takes no A bytes there.
            stock_rows, stock_setup = parsed.get("stock", (None, None))
            target = target_bytes(stock_rows) if stock_rows else len(stock_parallel)
            suffix = stock_parallel[target:]
            opened = stock_rows is not None and phase_matches(stock_rows, "target", stock_parallel[:target])
            if stock_rows is None:
                closed = False
            elif stock_setup[0][0] == "3.10":
                closed = phase_matches(stock_rows, "closed-target", suffix)
            else:
                closed = not suffix and not accepted_bytes(
                    a for a in stock_rows if a[1].startswith("closed-target,"))[0]
            same = rdc_parallel == stock_parallel[:target]
            checks["the stock driver's LPT1 bytes hold everything its capture's open target accepted"] = opened
            checks["RDC's LPT1 bytes equal the stock driver's for the open target"] = same
            checks["stock's LPT1 bytes after the open target's are the Windows 3.1 closed-handle"
                   " writes its capture accounts for"] = closed
            if same and opened and closed and suffix:
                report.append("Allowed: stock printed %d more bytes on a closed LPT handle (%s)" % (
                    len(suffix), runs_of(suffix)))
            if not closed:
                report.append("LPT1 bytes after the open target: stock printed %d (%s) that its"
                              " capture's closed-handle writes do not account for" % (
                                  len(suffix), runs_of(suffix)))
            if not same:
                report.append("LPT1 bytes: stock %d (%s), RDC %d (%s)" % (
                    len(stock_parallel), runs_of(stock_parallel), len(rdc_parallel), runs_of(rdc_parallel)))
    return checks, report


def runs_of(data):
    """bytes as runs, 41hx73 80h FFh"""
    out, i = [], 0
    while i < len(data):
        j = i
        while j < len(data) and data[j] == data[i]:
            j += 1
        out.append("%02Xh" % data[i] + ("x%d" % (j - i) if j - i > 1 else ""))
        i = j
    return " ".join(out)


def dos_reports(data):
    """SERTEST's BIOS report and the FOSSIL report typed after it, three lines each"""
    lines = (data or b"").splitlines(keepends=True)
    return [b"".join(lines[:3]), b"".join(lines[3:])] if len(lines) == 6 else None


def judge_dosba(files, wire, mode):
    """the owned DOS COM1 at the prompt before and after Windows: BIOS and FOSSIL round trips
    each time, and the peer sees those four writes around the DRAIN probe's bytes, which
    Windows 3.0 standard mode refuses to send"""
    checks = {}
    for name in ("BEFORE.TXT", "AFTER.TXT"):
        if name not in files:
            missing(checks, name)
            continue
        reports = dos_reports(files[name])
        for i, (word, kind) in enumerate((("B", "BIOS"), ("F", "FOSSIL"))):
            checks[f"{name}: SERTEST {word} {USB_DOS_PORT} made a {kind} round trip"] = bool(
                reports and round_trip(reports[i], SERTEST_TX, SERTEST_TX))
    if wire is None:
        missing(checks, "peer.bin")
    else:
        middle = b"" if mode in REFUSE_MODES else DRAIN_SENT
        checks["the peer saw the two DOS writes, " + ("nothing from Windows" if not middle else
               "the DRAIN probe's bytes") + ", then the two DOS writes after Windows"] = (
            wire == SERTEST_TX * 2 + middle + SERTEST_TX * 2)
    return checks


def ini_sections(data):
    """an INI file's lines with their endings as (section, lines), the section's name
    lowercased and stripped and its header line first, None before the first header"""
    out = [(None, [])]
    for line in data.splitlines(keepends=True):
        header = re.match(rb"[ \t]*\[([^\]\r\n]*)\]", line)
        if header:
            out.append((header[1].strip().lower().decode("ascii", "replace"), [line]))
        else:
            out[-1][1].append(line)
    return out


COMM_LINE = re.compile(rb"(?i)[ \t]*comm\.drv[ \t]*=")


def boot_comm_lines(data):
    return [line for name, lines in ini_sections(data) if name == "boot" for line in lines
            if COMM_LINE.match(line)]


def undo_install(installed, original):
    """the installed SYSTEM.INI with its [RdcUsbComm] section taken out and [boot]'s
    comm.drv=RDCUCOMM.DRV line given back as the original's line, byte for byte; None
    where [boot] has no such line"""
    marker = installed.endswith(b"\x1a")
    body = installed[:-1] if marker else installed
    old = boot_comm_lines(original)
    out, done = [], False
    for name, lines in ini_sections(body):
        if name == "rdcusbcomm":
            continue
        for line in lines:
            if name == "boot" and not done and re.fullmatch(rb"(?i)comm\.drv=RDCUCOMM\.DRV(?:\r\n|\n|\r)?", line):
                done = True
                out += old[:1]
                continue
            out.append(line)
    return b"".join(out) + (b"\x1a" if marker else b"") if done else None


def first_difference(got, want):
    """where two INI files part: the section and the two lines"""
    a, b = got.splitlines(keepends=True), want.splitlines(keepends=True)
    section = None
    for i in range(max(len(a), len(b))):
        line = a[i] if i < len(a) else None
        if line and re.match(rb"[ \t]*\[", line):
            section = line.strip().decode("ascii", "replace")
        if (a[i] if i < len(a) else None) != (b[i] if i < len(b) else None):
            return f"line {i + 1} in {section or 'the preamble'}: {a[i] if i < len(a) else 'end'!r} for {b[i] if i < len(b) else 'end'!r}"
    return "the same"


def typed_ini(report):
    """the SYSTEM.INI that TYPE appended to an instl report, after the DIR listing of SYSTEM,
    from the first section header on; TYPE stops at a Ctrl-Z. FreeDOS's DIR writes no heading
    where it finds no file, after a removal: the text then follows the program's exit record"""
    tail = report.rsplit(b" Directory of ", 1)
    if len(tail) != 2:
        tail = report.rsplit(b"ERRORLEVEL ", 1)
    if len(tail) != 2:
        return None
    lines = tail[1].splitlines(keepends=True)[1:]
    first = next((i for i, line in enumerate(lines) if line.startswith(b"[")), None)
    return None if first is None else b"".join(lines[first:])


def judge_install(files, parallel=None, mode=None, kit=None):
    """the /COMM install and removal: each program's exit status, the files in SYSTEM, the
    staged SYSTEM.INI changed only by the [RdcUsbComm] section and the [boot] comm.drv line
    and then given back byte for byte (a trailing Ctrl-Z included), Windows' COMM.DRV
    untouched, and Windows started on RDCUCOMM.DRV and then on COMM.DRV"""
    checks = {}
    text = {name: files.get(name, b"").decode("ascii", "replace") for name in ("INSTALL.TXT", "REMOVE.TXT")}
    first, second = text["INSTALL.TXT"], text["REMOVE.TXT"]
    # The removal report ends with the directory listing and SYSTEM.INI that follow the uninstaller.
    tail = second.rsplit("Continue (Y/N)?", 1)[-1]
    for name in ("INSTALL.TXT", "REMOVE.TXT"):
        if not files.get(name):
            missing(checks, name)
    for program, name, step in (("RDCUINS", "INSTALL.TXT", "install"), ("RDCUUNI", "REMOVE.TXT", "remove")):
        status = re.findall(rf"(?m)^{program} ERRORLEVEL ([^\r\n]*?)[ \t]*\r?$", text[name])
        if status:
            checks[f"{step}: {program} exited with 0"] = status == ["0"]
        elif files.get(name):
            missing(checks, f"{program}'s ERRORLEVEL line in {name}")
    if files.get("INSTALL.TXT"):
        checks["install: RDCUCOMM.DRV and RDCUCSV.EXE are in SYSTEM"] = bool(
            re.search(r"(?m)^RDCUCOMM\s+DRV\s", first) and re.search(r"(?m)^RDCUCSV\s+EXE\s", first))
        checks["install: setup reported success"] = "RDCUSB is installed." in first
        checks["install: no interrupted run was reported"] = "Recovering the files" not in first
    if files.get("REMOVE.TXT"):
        checks["remove: the uninstaller asked and went on"] = "Continue (Y/N)?" in second
        checks["remove: the uninstaller reported success"] = "RDCUSB is uninstalled." in second
        checks["remove: both files are gone"] = not re.search(r"(?m)^RDCUCOMM\s+DRV|^RDCUCSV\s+EXE", tail)
    pre = files.get("SYSTEM.PRE")
    if pre is None:
        missing(checks, "SYSTEM.PRE, the SYSTEM.INI staged before Setup")
    else:
        # TYPE's text up to a Ctrl-Z, a reading kept beside the byte copies
        shown = pre.split(b"\x1a", 1)[0]
        for name, step, expected in (("INSTALL.TXT", "install", None), ("REMOVE.TXT", "remove", shown)):
            if files.get(name):
                typed = typed_ini(files[name])
                if expected is None:
                    ok = typed is not None and undo_install(typed, shown) == shown and bool(
                        [s for s in ini_sections(typed) if s[0] == "rdcusbcomm"])
                    label = ("install: the typed SYSTEM.INI is the staged one with [RdcUsbComm] added "
                             "and [boot] comm.drv=RDCUCOMM.DRV in place of its line")
                else:
                    ok = typed == expected
                    label = "remove: the typed SYSTEM.INI is the staged one"
                checks[label] = ok
        installed, removed = files.get("SYSINI1.INI"), files.get("SYSINI2.INI")
        if installed is None:
            missing(checks, "SYSINI1.INI, the byte copy of SYSTEM.INI after Setup")
        else:
            checks["install: SYSTEM.INI is the staged file with [RdcUsbComm] added and [boot] "
                   "comm.drv=RDCUCOMM.DRV in place of its line, byte for byte"] = (
                undo_install(installed, pre) == pre
                and bool([s for s in ini_sections(installed) if s[0] == "rdcusbcomm"]))
            if pre.endswith(b"\x1a"):
                checks["install: SYSTEM.INI keeps its one Ctrl-Z at the end"] = (
                    installed.endswith(b"\x1a") and installed.count(b"\x1a") == 1)
        if removed is None:
            missing(checks, "SYSINI2.INI, the byte copy of SYSTEM.INI after the uninstaller")
        else:
            label = "remove: SYSTEM.INI is the staged file byte for byte"
            checks[label if removed == pre else label + " (" + first_difference(removed, pre) + ")"] = removed == pre
    driver = files.get("COMMDRV.PRE")
    if driver is None:
        missing(checks, "COMMDRV.PRE, Windows' COMM.DRV before Setup")
    for name, step in (("COMMDRV1.BIN", "install"), ("COMMDRV2.BIN", "remove")):
        if name not in files:
            missing(checks, f"{name}, the copy of Windows' COMM.DRV after the {step}")
        elif driver is not None:
            checks[f"{step}: Windows' COMM.DRV is unchanged"] = files[name] == driver
    if mode not in BASES:
        raise ValueError("the instl judge needs the mode")
    count, chars = 0, []
    for name, role in INSTL_CAPTURES.items():
        expected = kit if role == "rdc" else (fnv1a(driver) if driver is not None else None)
        answers = capture_checks(checks, name, files.get(name), "LPT1", role, mode, expected)
        if answers is None:
            count = None
        elif count is not None:
            sent, more = accepted_bytes(answers)
            count, chars = count + sent, chars + more
    if parallel is None:
        missing(checks, "parallel.bin")
    elif count is not None:
        checks["LPT1 received the A bytes and the characters both captures accepted"] = (
            bytes_match(parallel, count, chars) and set(parallel) <= {0x41, 0x80, 0xFF})
    return checks


def judge_refuse(files, wire):
    rows = [line.split("\t") for line in files.get("DRAIN.TXT", b"").decode("ascii", "replace").splitlines()]
    return {
        "the USB port open is refused with IE_HARDWARE": bool(rows) and rows[0][:3] == ["OpenComm", "port=COM1,rx=64,tx=1024", "-10"],
        "nothing else is attempted": len(rows) == 2 and rows[1][:1] == ["Done"],
        "no byte reached the peer": wire == b"",
    }


def judge_dbox(files):
    rows = [line.split("\t") for line in files.get("DBOX-A.TXT", b"").decode("ascii", "replace").splitlines()]
    return {
        "the DOS box started and finished": len(rows) == 4 and [r[:2] for r in rows[:3]] == [
            ["Prerequisite", "batch-ready"], ["WinExec", "DBOX.PIF"], ["Prerequisite", "dos-done"]]
        and rows[2][2] == "1" and rows[3][:3] == ["Done", "-", "1"],
    }


def judge(leg, files, wire, parallel, role=None, mode=None, kit=None):
    """one run's checks from its own captures; kit is the FNV-1a of the kit's RDCUCOMM.DRV"""
    if leg in ("cmp", "lpt", "dosba", "instl") and mode not in BASES:
        raise ValueError(f"the {leg} judge needs the mode")
    if leg in ("cmp", "lpt"):
        if role not in CAPTURE_FILE:
            raise ValueError(f"the {leg} judge needs the role")
        return judge_port(leg, role, mode, files, wire, parallel, kit)
    if leg == "dosba":
        return judge_dosba(files, wire, mode)
    if leg == "dbox":
        return judge_dbox(files)
    if leg == "instl":
        return judge_install(files, parallel, mode, kit)
    if leg == "refuse":
        return judge_refuse(files, wire)
    if leg not in PROBE_WORDS:
        return {}
    tables = {name: [line.split("\t") for line in files.get(name, b"").decode("ascii", "replace").splitlines()]
              for name in LEGS[leg][1] if name in PROBE_SCHEMAS}
    checks = {}
    empty_at_close = False
    if leg == "drain":
        sample = probe_row(tables["DRAIN.TXT"], "GetCommError", "COM1,pre-close")
        status = STATUS.fullmatch(sample[4]) if sample else None
        empty_at_close = bool(status and status[2] == "0")
    for name, table in tables.items():
        schema = PROBE_SCHEMAS[name]
        if name == "DRAIN.TXT":
            read = ["ReadComm", "COM1,reopen", "0", "-", "-"]
            if read in table:
                # Judge the diagnostic row too, while still requiring ReadComm's byte.
                after_read = schema.index(echo_rows("COM1,reopen", b"!")[0]) + 1
                direct = value_row("reccom", "COM1,reopen", r"(?:-?[0-9]{1,5}|unavailable)")
                schema = schema[:after_read] + [direct] + schema[after_read:]
        for i, expected in enumerate(schema):
            label = f"{name} row {i + 1} {expected[0]} {expected[1]}"
            if expected == DONE_ROW and empty_at_close:
                # The guest completes the reopen but fails the empty sample.
                expected = value_row("Done", "-", "[01]")
            checks[label] = i < len(table) and row_matches(table[i], expected)
        checks[f"{name} has exactly {len(schema)} rows"] = len(table) == len(schema)
    if leg == "switch":
        before, marker, after = files.get("DBOX.TXT", b"").partition(b"WAIT DONE\r\n")
        port = f"DOS COM{USB_DOS_PORT + 1}"
        checks[f"owned {port} INT 14h replies before the DOS wait"] = owned_replies(before.splitlines())
        checks[f"owned {port} INT 14h replies after the DOS wait"] = bool(marker) and owned_replies(
            after.splitlines())
        checks["the peer saw just the two Windows writes across the switch"] = wire == BEFORE_BYTES + AFTER_BYTES
    elif leg == "exitopen":
        # The stock run is the control for the bytes at LPT1; its COM1 is a UART, which
        # the USB port's DOS services do not serve.
        if role != "stock":
            checks[f"DOS COM{USB_DOS_PORT + 1} made a BIOS round trip after Windows exited"] = round_trip(
                files.get("AFTER.TXT"), SERTEST_TX, SERTEST_TX)
        checks["the COM1 bytes and the subsequent DOS write reached the peer"] = wire == EXIT_BYTES + (
            b"" if role == "stock" else SERTEST_TX)
        checks["the LPT1 bytes reached the port, left open at Windows exit"] = parallel == b"RDCU EXITOPEN LPT1\r\n"
    elif leg == "drain":
        if empty_at_close:
            checks["INCONCLUSIVE if no output was observed queued at close"] = False
        sent = bytes(65 + i % 26 for i in range(768)) + b"!"
        checks["every drain byte and the reopen byte reached the peer"] = wire == sent
    elif leg == "two":
        overlap = probe_row(tables["TWOB.TXT"], "Prerequisite", "open-overlap")
        if overlap and overlap[2] == "0":
            checks["INCONCLUSIVE if B saw no pending A open marker"] = False
        checks["task A's bytes reached the peer"] = wire == b"RDCU TWOA\r\n"
        checks["task B's bytes reached the parallel port"] = parallel == b"RDCU TWOB\r\n"
    return checks


def load_run(run, leg):
    """a saved run folder's judge inputs: its answer and host files, the serial peer's and
    LPT1's bytes (None where the file is not there) and its result.json"""
    files = {name: (run / name).read_bytes() for name in (*LEGS[leg][1], *HOST_FILES.get(leg, ()))
             if (run / name).is_file()}
    wire, parallel = ((run / name).read_bytes() if (run / name).is_file() else None
                      for name in ("peer.bin", "parallel.bin"))
    result = run / "result.json"
    saved = json.loads(result.read_text(encoding="ascii")) if result.is_file() else {}
    return files, wire, parallel, saved if isinstance(saved, dict) else {}


# What every run records of its own execution, which its saved files do not show.
EXECUTION = ("run reached its end marker", "host watchdog stayed within budget", "guest transport completed",
             "QMP quit completed", "QEMU stopped cleanly", "peer socket stayed up",
             "every peer instruction was recognized", "every expected peer phase was served")


def compare_runs(stock_run, rdc_run, leg, mode, allow=None):
    """judge_pair over a stock and an RDC run folder, each named in its result.json as this
    leg, role and mode, recorded there as run to its end, and judged again alone: its
    capture's Windows, mode, port and driver, and its port's bytes"""
    checks, inputs, device = {}, {}, None
    for role, run in (("stock", stock_run), ("rdc", rdc_run)):
        files, wire, parallel, result = load_run(run, leg)
        checks[f"the {role} run is leg {leg}, role {role}, mode {mode}"] = (
            [result.get(key) for key in ("leg", "role", "mode")] == [leg, role, mode])
        ran = result.get("checks") if isinstance(result.get("checks"), dict) else {}
        for label in EXECUTION:
            checks[f"the {role} run: {label}"] = ran.get(label) is True
        for label, ok in judge(leg, files, wire, parallel, role, mode, result.get("kit")).items():
            checks[f"the {role} run: {label}"] = ok
        inputs[role] = files, parallel, wire
        device = result.get("device") if isinstance(result.get("device"), str) else None
    pair, report = judge_pair(leg, inputs["stock"][0], inputs["rdc"][0],
                              inputs["stock"][1], inputs["rdc"][1], allow, device,
                              (inputs["stock"][2], inputs["rdc"][2]))
    checks.update(pair)
    return checks, report


def failing(checks):
    return [label for label, ok in checks.items() if not ok]


def self_test(work):
    work.mkdir(parents=True, exist_ok=True)
    ini = b"[boot]\r\nshell=progman.exe\r\ndisplay.drv=vga.drv\r\n[386Enh]\r\nx=1\r\n"
    out = set_shell(ini, r"C:\RDCU\RDCUCMT.EXE")
    assert out == ini.replace(b"progman.exe", b"C:\\RDCU\\RDCUCMT.EXE")
    for bad in (b"[386Enh]\r\n", b"[boot]\r\nshell=a\r\nshell=b\r\n"):
        try:
            set_shell(bad, "x")
        except ValueError:
            pass
        else:
            raise AssertionError("bad SYSTEM.INI accepted")
    assert cmt_arg("cmp", "stock", "30rm") == b"COM1 C:\\RDCU\\STOCK.TXT NOMODEM PEERLOG\r\n\x1a"
    assert cmt_arg("cmp", "rdc", "31sm") == b"COM1 C:\\RDCU\\RDC.TXT SAFE NOMODEM PEERLOG\r\n\x1a"
    assert cmt_arg("lpt", "rdc", "30sm") == b"LPT1 C:\\RDCU\\RDC.TXT\r\n\x1a"
    assert cmt_arg("cmp", "stock", "31sm") == (
        b"COM1 C:\\RDCU\\STOCK.TXT SAFE NOBADID NOMODEM PEERLOG\r\n\x1a")
    assert cmt_arg("lpt", "stock", "31sm") == b"LPT1 C:\\RDCU\\STOCK.TXT SAFE\r\n\x1a"
    assert b"NOBADID" not in cmt_arg("cmp", "stock", "30sm") + cmt_arg("two", "stock", "31sm")
    for mode, (folder, digest, win, mem) in BASES.items():
        assert re.fullmatch("[0-9a-f]{64}", digest) and win in ("/R", "/S") and mem in (16, 32), mode
    for leg, (roles, files, _) in LEGS.items():
        for role in roles:
            for mode in BASES:
                text = batch(leg, role, mode).decode("ascii")
                assert text.endswith("\r\n") and all(32 <= ord(c) < 127 or c in "\r\n" for c in text)
                assert (START in text and DONE in text and FAILED in text) and (":FAIL" in text)
                assert ("/COMM" in text) == (role == "rdc"), (leg, role)
                assert "WIN " + BASES[mode][2] in text
                assert ("/STD" in text) == (role == "rdc" and BASES[mode][2] == "/S")
        for role in ("bad",):
            try:
                batch(leg, role, "30rm")
            except ValueError:
                pass
            else:
                raise AssertionError("bad role accepted")
    text = batch("dosba", "rdc", "30rm").decode("ascii")
    assert text.index(r"SERTEST B 0 > C:\RDCU\BEFORE.TXT") < text.index("WIN /R")
    assert text.index("WIN /R") < text.index(r"SERTEST B 0 > C:\RDCU\AFTER.TXT")
    assert text.index(r"SERTEST F 0 > C:\RDCU\FOSSILB.TXT") < text.index("WIN /R")
    assert text.index("WIN /R") < text.index(r"SERTEST F 0 > C:\RDCU\FOSSILA.TXT")
    assert "AFTER.TXT" in LEGS["exitopen"][1] and "exitopen" in NEEDS_SERTEST
    for mode, (_, _, win, _) in BASES.items():
        text = batch("exitopen", "rdc", mode).decode("ascii")
        assert text.index("WIN " + win) < text.index(r"SERTEST B 0 > C:\RDCU\AFTER.TXT")
        assert "SERTEST F" not in text
        assert b"SERTEST" not in batch("exitopen", "stock", mode)
    assert terminal(f"x\n{START}\n{DONE}\n") == DONE and terminal(f"{FAILED}\n{DONE}") == FAILED
    assert terminal(f"{DONE} extra\n{START}") is None
    a, b = socket.socketpair()
    peer = Peer(a)
    peer.thread.start()
    b.sendall(b"abc\x00\xff")
    peer.send(b"Z")
    b.settimeout(5)
    assert b.recv(5) == b"Z"           # nothing is echoed
    time.sleep(0.3)
    assert bytes(peer.wire) == b"abc\x00\xff"
    peer.end()
    b.close()
    assert peer.finish()
    # The port lost before the run ends it, seen by the reader or not yet, bytes waiting or not.
    for seen, waiting in ((True, b""), (False, b""), (False, b"xyz")):
        c, d = socket.socketpair()
        peer = Peer(c)
        if not seen:
            peer.stopping.set()        # the reader ends without reading
        peer.thread.start()
        if waiting:
            d.sendall(waiting)
        d.close()
        peer.thread.join(timeout=5)
        assert not peer.finish() and bytes(peer.wire) == waiting, (seen, waiting)
    a, b = socket.socketpair()
    peer = Peer(a, echo_after=3)
    peer.thread.start()
    b.sendall(b"AB")
    b.sendall(b"C!")
    b.settimeout(5)
    assert b.recv(8) == b"!"
    peer.end()
    b.close()
    assert peer.finish()
    assert bytes(peer.wire) == b"ABC!"
    a, b = socket.socketpair()
    with a, b:
        peer = Peer(a, echo_after=512, pause_after=512)
        payload = bytes(range(256)) * 3 + b"!"
        b.settimeout(5)
        peer.thread.start()
        try:
            with b.makefile("rb") as stream:
                start = time.monotonic()
                b.sendall(payload)
                assert stream.read(len(payload) - 512) == payload[512:]
                assert time.monotonic() - start >= 0.9
        finally:
            assert peer.finish()
        assert bytes(peer.wire) == payload
    sent, keys = [], []

    class FakePeer:
        def send(self, data):
            sent.append(data)

    class FakeQ:
        def keys(self, *k):
            keys.append(k)
            if len(keys) == 2:
                raise TimeoutError

    e9 = work / "e9-test.log"
    ready = PEER_ACTIONS["serial-ready"][0]
    fill = PEER_ACTIONS["rx-fill"][0]
    e9.write_bytes((f"x\nRDCUPEER serial-ready|{ready}\nRDCUPEER rx-fill|{fill}\n"
                    "RDCUPEER unknown|send ASCII Z\nRDCUPEER part").encode("ascii"))
    requests = PeerRequests()
    try:
        requests.serve(e9, FakePeer(), FakeQ(), time.monotonic() + 5)
    except TimeoutError:
        pass
    else:
        raise AssertionError("expected Enter timeout")
    requests.serve(e9, FakePeer(), FakeQ(), time.monotonic() + 5)
    assert sent == [b"F" * 16] and keys == [("ret",), ("ret",)]

    class ResetQ:
        def __init__(self, quit_error, close_at):
            self.quit_error = quit_error
            self.close_at = close_at
            self.f = self
            self.closed = 0

        def cmd(self, name):
            assert name == "quit"
            if self.quit_error:
                raise self.quit_error

        def close(self):
            self.closed += 1
            if self.closed == self.close_at:
                raise ConnectionResetError("reset on close")

    for quit_error, close_at, expected in (
            (EOFError(), None, None),
            (ConnectionResetError("reset on quit"), None, "reset on quit"),
            (None, 1, "reset on close"),
            (None, 2, "reset on close")):
        q = ResetQ(quit_error, close_at)
        assert close_qmp(q) == expected and q.closed == 2
    assert [r["phase"] for r in requests.log] == ["serial-ready", "rx-fill", "unknown"]
    assert [r["entered"] for r in requests.log] == [True, False, False]
    assert [r["bytes"] for r in requests.log] == ["", "F" * 16, None]
    assert peer_phases("cmp", b"") and not peer_phases("switch", b"")
    a, b = socket.socketpair()
    peer = Peer(a, echo_after=len(EXIT_BYTES), receipt=EXIT_BYTES)
    peer.thread.start()
    b.settimeout(5)
    b.sendall(EXIT_BYTES[:-1])
    b.sendall(EXIT_BYTES[-1:])
    assert b.recv(1) == b"!"
    b.sendall(b"DOS")
    with b.makefile("rb") as stream:
        assert stream.read(3) == b"DOS"
    assert peer.finish() and bytes(peer.wire) == EXIT_BYTES + b"DOS"
    b.close()
    for leg in NOT_READY:
        assert leg not in LEGS
    assert not dialog_png(2068) and dialog_png(4415) and dialog_png(6988)
    good = b"Prerequisite\tbatch-ready\t1\t-\t-\nWinExec\tDBOX.PIF\t300\t-\t-\nPrerequisite\tdos-done\t1\t-\t-\nDone\t-\t1\t-\t-\n"
    assert all(judge("dbox", {"DBOX-A.TXT": good}, b"", b"").values())
    for bad in (good.replace(b"dos-done\t1", b"dos-done\t0"), good.replace(b"Done\t-\t1", b"Done\t-\t0"), good.rsplit(b"Done", 1)[0]):
        assert not all(judge("dbox", {"DBOX-A.TXT": bad}, b"", b"").values())
    refused = {"DRAIN.TXT": b"OpenComm\tport=COM1,rx=64,tx=1024\t-10\t-\t-\nDone\t-\t0\t-\t-\n"}
    assert all(judge("refuse", refused, b"", b"").values())
    for bad in (refused["DRAIN.TXT"].replace(b"-10", b"0"), refused["DRAIN.TXT"] + b"CloseComm\tx\t0\t-\t-\n"):
        assert not all(judge("refuse", {"DRAIN.TXT": bad}, b"", b"").values())
    assert not all(judge("refuse", refused, b"A", b"").values())
    pif = dos_box_pif()
    assert len(pif) == 0x171 and pif[1] == sum(pif[2:]) & 0xFF and b"DBOX.BAT" in pif
    assert pif[0xE5:0xED] == b"\x7f\x01\x00\xff\x19\x50\x00\x00"

    assert pif[0x24:0x63].rstrip(b"\0") == b"C:\\COMMAND.COM"
    assert pif[0xA5:0xE5].rstrip(b"\0") == b"/C C:\\RDCU\\DBOX.BAT 0"

    def answer(records):
        return records.strip().replace(" ", "\t").replace("\n", "\r\n").encode("ascii") + b"\r\n"

    held = b"".join(
        f"INT14 {request} {flags} {reply} A55A 5AA5 0000 {flags} 0000\r\n".encode("ascii")
        for request, reply in (("00E3", "8008"), ("015A", "8008"), ("025A", "805A"),
                               ("035A", "8008"), ("045A", "045A"))
        for flags in ("0203", "0202")
    )
    unused = b"TX \r\nRX \r\nTIMEOUT AH=00 CF=1\r\n"
    free = b"TX 524443552054580A\r\nRX 524443552054580A\r\nOK AH=60 CF=0\r\n"
    switch = answer("""
Prerequisite batch-ready 1 - -
OpenComm port=COM1,rx=64,tx=64 0 - -
SetCommState COM1,9600-8N1 0 - -
WriteComm COM1,before,13 13 - -
ReadComm COM1,before 13 - 52444355204245464F52450D0A
GetCommError COM1,before 0 0000 status=00,in=0,out=0
WinExec DBOX.PIF 64 - -
Prerequisite dos-done 1 - -
WriteComm COM1,after,12 12 - -
ReadComm COM1,after 12 - 524443552041465445520D0A
GetCommError COM1,after 0 0000 status=00,in=0,out=0
CloseComm COM1 0 - -
Done - 1 - -
""")
    exitopen = answer("""
OpenComm port=COM1,rx=64,tx=64 0 - -
SetCommState COM1,9600-8N1 0 - -
OpenComm port=LPT1,rx=0,tx=64 128 - -
WriteComm COM1,20 20 - -
WriteComm LPT1,20 20 - -
GetCommError LPT1,after-write 0 0000 status=00,in=0,out=0
ReadComm COM1,exit-ack 1 - 21
GetCommError COM1,exit-ack 0 0000 status=00,in=0,out=0
Done - 1 - -
""")
    drain = answer("""
OpenComm port=COM1,rx=64,tx=1024 0 - -
SetCommState COM1,9600-8N1 0 - -
WriteComm COM1,768 768 - -
GetCommError COM1,write-loop 256 0100 -
GetCommError COM1,pre-close 0 0000 status=00,in=64,out=16
CloseComm COM1,drain 0 - -
OpenComm port=COM1,rx=64,tx=64 0 - -
SetCommState COM1,9600-8N1 0 - -
WriteComm COM1,reopen,1 1 - -
GetCommError COM1,reopen,pre-read 0 0000 status=00,in=1,out=0
ReadComm COM1,reopen 1 - 21
GetCommError COM1,reopen 0 0000 status=00,in=0,out=0
CloseComm COM1,reopen 0 - -
Done - 1 - -
""")
    twoa = answer("""
Prerequisite rendezvous-reset 1 - -
WinExec TWOB 64 - -
Prerequisite child-ready 1 - -
Prerequisite go 1 - -
OpenComm port=COM1,rx=64,tx=64 0 - -
SetCommState COM1,9600-8N1 0 - -
Prerequisite both-open 1 - -
BrokerWindows - 1 - -
WriteComm COM1,11 11 - -
Prerequisite child-finished 1 - -
CloseComm COM1 0 - -
Done - 1 - -
""")
    twob = answer("""
Prerequisite go 1 - -
OpenComm port=LPT1,rx=0,tx=64 128 - -
Prerequisite open-overlap 1 - -
Prerequisite both-open 1 - -
BrokerWindows - 1 - -
OpenComm port=COM1,duplicate,rx=64,tx=64 -2 - -
WriteComm LPT1,11 11 - -
CloseComm LPT1 0 - -
Done - 1 - -
""")
    good = {
        "switch": ({"SWITCH.TXT": switch, "DBOX.TXT": held + b"WAIT DONE\r\n" + held},
                   BEFORE_BYTES + AFTER_BYTES, b""),
        "exitopen": ({"EXITOPEN.TXT": exitopen, "AFTER.TXT": free},
                     EXIT_BYTES + SERTEST_TX, b"RDCU EXITOPEN LPT1\r\n"),
        "drain": ({"DRAIN.TXT": drain}, bytes(65 + i % 26 for i in range(768)) + b"!", b""),
        "two": ({"TWOA.TXT": twoa, "TWOB.TXT": twob}, b"RDCU TWOA\r\n", b"RDCU TWOB\r\n"),
    }
    for leg, (files, wire, par) in good.items():
        checks = judge(leg, files, wire, par)
        assert checks and all(checks.values()), (leg, {k: v for k, v in checks.items() if not v})
        assert not all(judge(leg, files, wire[:-1], par).values()), leg
        assert not all(judge(leg, {}, wire, par).values()), leg
        if par:
            assert not all(judge(leg, files, wire, par[:-1]).values()), leg
        for name, data in files.items():
            if name in PROBE_SCHEMAS:
                for changed in (data.replace(b"Done\t-\t1\t-\t-", b"Done\t-\t1"),
                                b"WriteComm\tother\t1\t-\t-\r\n" * (len(data.splitlines()) - 1)
                                + b"Done\t-\t1\t-\t-\r\n"):
                    assert not all(judge(leg, dict(files, **{name: changed}), wire, par).values()), name

    def altered(leg, name, old, new):
        files, wire, par = good[leg]
        assert old in files[name]
        changed = dict(files, **{name: files[name].replace(old, new, 1)})
        checks = judge(leg, changed, wire, par)
        failed = [label for label, ok in checks.items() if not ok]
        assert failed, (leg, name, old)
        return failed

    altered("switch", "DBOX.TXT", held, b"TX \r\nRX \r\nTIMEOUT AH=80 CF=0\r\n")
    altered("switch", "DBOX.TXT", b"00E3 0203 8008", b"00E3 0203 80FF")
    altered("switch", "DBOX.TXT", b"WAIT DONE\r\n" + held,
            b"WAIT DONE\r\n" + held.replace(b"045A 0203 045A", b"045A 0203 1954"))
    altered("switch", "DBOX.TXT", b"0203 0000", b"0202 0000")
    altered("switch", "DBOX.TXT", b"0203 0000", b"0203 0002")
    altered("switch", "DBOX.TXT", held, held.replace(b" 0000 0203 ", b" 0001 0203 ", 1))
    altered("switch", "DBOX.TXT", b"0000 0202 0000", b"0000 0203 0000")
    altered("switch", "DBOX.TXT", held, b"".join(
        line for line in held.splitlines(keepends=True) if line.split()[2] == b"0203"))
    files, _, par = good["exitopen"]
    stock_exit = {"EXITOPEN.TXT": files["EXITOPEN.TXT"]}
    assert all(judge("exitopen", stock_exit, EXIT_BYTES, par, "stock").values())
    assert not all(judge("exitopen", stock_exit, EXIT_BYTES, par[:-1], "stock").values())
    assert not all(judge("exitopen", stock_exit, EXIT_BYTES, par, "rdc").values())
    altered("exitopen", "EXITOPEN.TXT", b"out=0", b"out=1")
    altered("exitopen", "EXITOPEN.TXT", b"1\t-\t21", b"0\t-\t-")
    altered("exitopen", "AFTER.TXT", free, unused)
    files, wire, par = good["drain"]
    clean_loop = drain.replace(b"write-loop\t256\t0100", b"write-loop\t0\t0000")
    assert all(judge("drain", dict(files, **{"DRAIN.TXT": clean_loop}), wire, par).values())
    for error in (b"16\t0010", b"272\t0110", b"0\t0100", b"256\t0000"):
        altered("drain", "DRAIN.TXT", b"write-loop\t256\t0100", b"write-loop\t" + error)
    altered("drain", "DRAIN.TXT", b"GetCommError\tCOM1,write-loop\t256\t0100\t-\r\n", b"")
    altered("drain", "DRAIN.TXT", b"pre-close\t0\t0000", b"pre-close\t256\t0100")
    altered("drain", "DRAIN.TXT", b"ReadComm\tCOM1,reopen\t1\t-\t21", b"ReadComm\tCOM1,reopen\t0\t-\t-")
    altered("drain", "DRAIN.TXT", b"ReadComm\tCOM1,reopen\t1\t-\t21\r\n", b"")
    altered("drain", "DRAIN.TXT",
            b"GetCommError\tCOM1,reopen,pre-read\t0\t0000\tstatus=00,in=1,out=0\r\n", b"")
    altered("drain", "DRAIN.TXT", b"pre-read\t0\t0000", b"pre-read\t16\t0010")
    read = b"ReadComm\tCOM1,reopen\t1\t-\t21\r\n"
    direct = b"reccom\tCOM1,reopen\t33\t-\t-\r\n"
    altered("drain", "DRAIN.TXT", read, read + direct)
    failed_read = b"ReadComm\tCOM1,reopen\t0\t-\t-\r\n"
    assert altered("drain", "DRAIN.TXT", read, failed_read + direct) == [
        "DRAIN.TXT row 11 ReadComm COM1,reopen"]
    assert altered("drain", "DRAIN.TXT", read, failed_read + direct * 2) != [
        "DRAIN.TXT row 11 ReadComm COM1,reopen"]
    altered("drain", "DRAIN.TXT", b"CloseComm\tCOM1,drain\t0", b"CloseComm\tCOM1,drain\t-2")
    assert altered("drain", "DRAIN.TXT", b"out=16", b"out=0") == [
        "INCONCLUSIVE if no output was observed queued at close"]
    _, wire, par = good["drain"]
    empty = drain.replace(b"out=16", b"out=0").replace(b"Done\t-\t1", b"Done\t-\t0")
    assert [label for label, ok in judge("drain", {"DRAIN.TXT": empty}, wire, par).items()
            if not ok] == ["INCONCLUSIVE if no output was observed queued at close"]
    assert altered("two", "TWOB.TXT", b"open-overlap\t1", b"open-overlap\t0") == [
        "INCONCLUSIVE if B saw no pending A open marker"]
    altered("two", "TWOB.TXT", b"duplicate,rx=64,tx=64\t-2", b"duplicate,rx=64,tx=64\t1")
    assert cmt_arg("switch", "rdc", "31sm") == b"COM1 C:\\RDCU\\RDC.TXT SWITCH\r\n\x1a"
    for leg in PROBE_WORDS:
        text = batch(leg, "rdc", "30sm").decode()
        assert "/COMM" in text and "WIN /S" in text, leg
    class A:
        pass
    arg = A()
    arg.mode, arg.qemu, arg.port, arg.run = "30rm", Path("qemu-system-i386"), 4461, Path(work)
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        stock = qemu_args(arg, "stock", "cmp", "d.qcow2", listener)
        rdc = qemu_args(arg, "rdc", "lpt", "d.qcow2", listener)
    assert "chardev:bridge" in stock and "usb-serial" not in " ".join(stock)
    assert "none" == rdc[rdc.index("-serial") + 1] and "usb-serial,id=ft232,bus=hc0.0,port=2,chardev=bridge" in rdc
    assert any(x.startswith("file:") and x.endswith("parallel.bin") for x in rdc)
    judge_self_test(work)
    print("commrun: batches, arguments, markers, the loopback peer and the judges pass for 8 legs and 3 modes")
    return 0


def judge_self_test(work):
    """the cmp, lpt, dosba and instl judges and the pair comparison on synthetic captures,
    each deliberately wrong capture failing"""
    def capture(port, driver, fnv, mode, results=None, skip_bad_id=False, exports=(), skip_modem=True,
                skip_queues=None):
        version, windows_mode = windows_of(mode)
        rows_ = commcmp.fixture(port, driver, fnv, exports, results=results, version=version,
                                mode=windows_mode,
                                skip_no_queues=(mode == "31sm" if skip_queues is None else skip_queues)
                                and port.startswith("COM"),
                                skip_bad_id=skip_bad_id,
                                skip_modem=skip_modem and port.startswith("COM"))
        return "".join("\t".join(r) + "\r\n" for r in rows_).encode("ascii")

    write = {("WriteComm", "target,count=64,data=41-repeat"): "64"}
    good_port = b"A" * 64 + b"\x80\xff"
    for leg, port in (("lpt", "LPT1"), ("cmp", "COM1")):
        stock = capture(port, "COMM.DRV", "11111111", "30rm", write)
        rdc = capture(port, "RDCUCOMM.DRV", "22222222", "30rm", write)

        def run(role, data, wire, parallel, mode="30rm", kit="22222222"):
            return judge(leg, {CAPTURE_FILE[role]: data}, wire, parallel, role, mode, kit)

        def good(role, data):
            if leg == "lpt":
                return run(role, data, b"", good_port)
            return run(role, data, b"TT!" + good_port, b"")

        for role, data in (("stock", stock), ("rdc", rdc)):
            checks = good(role, data)
            assert checks and not failing(checks), (leg, role, failing(checks))
        bad = []
        if leg == "lpt":
            bad += [run("stock", stock, b"", good_port[:-1]), run("stock", stock, b"", good_port + b"A"),
                    run("stock", stock, b"", good_port[:-2] + b"\xff\x80"),
                    run("stock", stock, b"", good_port + b"Z"), run("stock", stock, b"x", good_port),
                    run("stock", stock, b"", None)]
            # a stock driver's zero for a closed port may send the characters or not
            assert not failing(run("stock", stock, b"", good_port + b"\x80\xff"))
        else:
            bad += [run("stock", stock, b"TT" + good_port[1:], b""), run("rdc", rdc, b"!" + good_port[:-1], b""),
                    run("stock", stock, None, b"")]
        bad += [run("stock", stock[:-40], b"", good_port), run("stock", b"", b"", good_port),
                run("stock", stock, b"", good_port, mode="31sm"), run("rdc", stock, b"", good_port, kit="11111111"),
                run("rdc", rdc, b"", good_port, kit="33333333"), run("rdc", rdc, b"", good_port, kit=None),
                run("stock", stock.replace(b"Done", b"Gone").replace(b"\tclosed-target", b"\tclosed", 1), b"", good_port)]
        for checks in bad:
            assert failing(checks), leg
        assert "captured: " + CAPTURE_FILE["stock"] in failing(run("stock", b"", b"", good_port))

        # the pair: the same answers pass; a changed answer, a wrong driver, another mode or other bytes fail
        checks, report = judge_pair(leg, {"STOCK.TXT": stock}, {"RDC.TXT": rdc}, good_port, good_port)
        assert not failing(checks) and "No unexpected COMM differences" in report, (leg, failing(checks))
        flushed = capture(port, "RDCUCOMM.DRV", "22222222", "30rm",
                          {**write, ("FlushComm", "target,queue=0"): "-1"})
        checks, report = judge_pair(leg, {"STOCK.TXT": stock}, {"RDC.TXT": flushed}, good_port, good_port)
        assert failing(checks) == ["RDC's answers differ from the stock driver's only where commcmp.allow.json allows"]
        assert "+ candidate:" in "\n".join(report) and "FlushComm\ttarget,queue=0\t-1" in "\n".join(report)
        for pair in (({"STOCK.TXT": stock}, {"RDC.TXT": stock}, good_port, good_port),
                     ({"STOCK.TXT": stock}, {"RDC.TXT": capture(port, "RDCUCOMM.DRV", "22222222", "31sm", write)},
                      good_port, good_port),
                     ({"STOCK.TXT": stock}, {}, good_port, good_port),
                     ({"STOCK.TXT": stock}, {"RDC.TXT": rdc[:-40]}, good_port, good_port)):
            assert failing(judge_pair(leg, *pair)[0]), leg
        lpt_bytes = judge_pair(leg, {"STOCK.TXT": stock}, {"RDC.TXT": rdc}, good_port, good_port[::-1])[0]
        assert failing(lpt_bytes) == (
            ["RDC's LPT1 bytes equal the stock driver's for the open target"] if leg == "lpt" else [])
    # Stock Windows 3.1 prints on a closed LPT handle, as the stock capture's closed-handle
    # writes say (TransmitCommChar 0, CommWriteString the count): RDC refuses them and
    # matches the open target's bytes. Stock's later bytes pass only as those writes
    # account for them, on Windows 3.1.
    exports = (commcmp.OPTIONAL["write"],)
    closed_chars = {("TransmitCommChar", "closed-target,char=%d" % char): "0" for char in (128, 255)}
    printed = {("CommWriteString", "closed-target,count=%d,data=41-repeat" % count): str(count)
               for count in (1, 8, 64)}
    refused = {key: "16384" for key in closed_chars}
    lpt_stock = capture("LPT1", "COMM.DRV", "11111111", "31sm", {**write, **closed_chars, **printed},
                        exports=exports)
    lpt_rdc = capture("LPT1", "RDCUCOMM.DRV", "22222222", "31sm", {**write, **refused}, exports=exports)
    closed = good_port + b"\x80\xff" + b"A" * 73
    whole = "the stock driver's LPT1 bytes hold everything its capture's open target accepted"
    accounted = "stock's LPT1 bytes after the open target's are the Windows 3.1 closed-handle writes" \
                " its capture accounts for"
    checks, report = judge_pair("lpt", {"STOCK.TXT": lpt_stock}, {"RDC.TXT": lpt_rdc}, closed, good_port)
    assert not failing(checks), failing(checks)
    assert "Allowed: stock printed 75 more bytes on a closed LPT handle (80h FFh 41hx73)" in report, report
    for rdc_bytes in (closed, good_port[:-1], good_port[1:] + b"A"):
        checks, report = judge_pair("lpt", {"STOCK.TXT": lpt_stock}, {"RDC.TXT": lpt_rdc}, closed, rdc_bytes)
        assert failing(checks) == ["RDC's LPT1 bytes equal the stock driver's for the open target"]
        assert not any(line.startswith("Allowed: stock printed") for line in report)
    # A suffix the closed-handle writes do not account for fails: other bytes, more or
    # fewer, a stock capture whose closed-handle writes took nothing, or Windows 3.0.
    for stock_rows, stock_bytes in (
            (lpt_stock, closed + b"A"), (lpt_stock, closed[:-1]),
            (lpt_stock, good_port + b"\xff\x80" + b"A" * 73), (lpt_stock, good_port + b"A" * 75),
            (lpt_stock, good_port + b"\x80\xff"),
            (lpt_stock, closed + b"Z"), (lpt_stock, good_port + b"\x80Z" + b"A" * 73),
            (lpt_stock, good_port),
            (capture("LPT1", "COMM.DRV", "11111111", "31sm", {**write, **refused}, exports=exports),
             good_port + b"\x80\xff")):
        checks, report = judge_pair("lpt", {"STOCK.TXT": stock_rows}, {"RDC.TXT": lpt_rdc}, stock_bytes,
                                    good_port)
        assert accounted in failing(checks), (stock_bytes, failing(checks))
        assert not any(line.startswith("Allowed: stock printed") for line in report)
    # Equal files that both lack accepted output fail, whole or truncated.
    for short in (b"", good_port[:-1], good_port[1:]):
        checks, report = judge_pair("lpt", {"STOCK.TXT": lpt_stock}, {"RDC.TXT": lpt_rdc}, short, short)
        assert whole in failing(checks) and accounted in failing(checks), failing(checks)
    w30_stock = capture("LPT1", "COMM.DRV", "11111111", "30sm", {**write, **closed_chars, **printed},
                        exports=exports)
    w30_rdc = capture("LPT1", "RDCUCOMM.DRV", "22222222", "30sm", {**write, **refused}, exports=exports)
    checks, report = judge_pair("lpt", {"STOCK.TXT": w30_stock}, {"RDC.TXT": w30_rdc}, closed, good_port)
    assert accounted in failing(checks), failing(checks)
    # The closed-handle allowances are scoped to Windows 3.1 LPT: on 3.0 they are unexpected.
    assert "RDC's answers differ from the stock driver's only where commcmp.allow.json allows" in (
        failing(checks)) and any("its allowance applies to versions 3.10; ports LPT" in line
                                 for line in report), report
    # An LPT target's initial DCB is not compared, through the pair judge too.
    moved = lpt_rdc.replace(b"target,initial\t0\t-\tid=165", b"target,initial\t0\t-\tid=166")
    assert moved != lpt_rdc
    checks, report = judge_pair("lpt", {"STOCK.TXT": lpt_stock}, {"RDC.TXT": moved}, closed, good_port)
    assert not failing(checks) and any(
        line.startswith("Unmeasured case: the DCB of GetCommState target,initial") for line in report), (
        failing(checks))

    # The stock Windows 3.1 standard-mode comparison skips INICOM with a bad id (NOBADID);
    # RDC's measures it, and only the stock capture may skip it.
    sm_stock = capture("COM1", "COMM.DRV", "11111111", "31sm", write, skip_bad_id=True)
    sm_rdc = capture("COM1", "RDCUCOMM.DRV", "22222222", "31sm", write)
    asked = "STOCK.TXT skips INICOM with a bad id exactly when CMT.ARG says NOBADID"
    wire = b"TT!" + good_port
    assert not failing(judge("cmp", {"STOCK.TXT": sm_stock}, wire, b"", "stock", "31sm"))
    assert not failing(judge("cmp", {"RDC.TXT": sm_rdc}, wire, b"", "rdc", "31sm", "22222222"))
    unskipped = capture("COM1", "COMM.DRV", "11111111", "31sm", write)
    assert failing(judge("cmp", {"STOCK.TXT": unskipped}, wire, b"", "stock", "31sm")) == [asked]
    skipped_rdc = capture("COM1", "RDCUCOMM.DRV", "22222222", "31sm", write, skip_bad_id=True)
    assert failing(judge("cmp", {"RDC.TXT": skipped_rdc}, wire, b"", "rdc", "31sm", "22222222"))
    checks, report = judge_pair("cmp", {"STOCK.TXT": sm_stock}, {"RDC.TXT": sm_rdc})
    assert not failing(checks), failing(checks)
    assert "Unmeasured case: bad-id (NOBADID, the stock driver faults on it)" in report
    assert failing(judge_pair("cmp", {"STOCK.TXT": sm_stock}, {"RDC.TXT": skipped_rdc})[0])
    # Saved runs: each is judged again from its own files, so a capture of another Windows
    # or port, short port bytes and an unnamed driver file fail under a right label.
    runs = work / "pair"

    def saved(leg, stock_data, rdc_data, port_bytes, mode="30rm", kit="22222222", device="ftdi", label="30rm",
              failed=None, ran=None):
        for role, data in (("stock", stock_data), ("rdc", rdc_data)):
            (runs / role).mkdir(parents=True, exist_ok=True)
            (runs / role / CAPTURE_FILE[role]).write_bytes(data)
            (runs / role / "peer.bin").write_bytes(b"" if leg == "lpt" else port_bytes)
            (runs / role / "parallel.bin").write_bytes(port_bytes if leg == "lpt" else b"")
            (runs / role / "result.json").write_text(json.dumps({
                "leg": leg, "role": role, "mode": label, "kit": kit if role == "rdc" else None,
                "device": device if role == "rdc" else "uart",
                "checks": {name: name != failed for name in EXECUTION} if ran is None else ran}), encoding="ascii")
        return failing(compare_runs(runs / "stock", runs / "rdc", leg, mode)[0])

    refusal = {("SetCommState", "target,field=BaudRate,setup=(void)0,value=2"): "-10"}
    for leg, port, data in (("cmp", "COM1", wire), ("lpt", "LPT1", good_port)):
        other = {"COM1": "COM2", "LPT1": "LPT2"}[port]

        def two(mode, port=port, results=None, both=False):
            return (capture(port, "COMM.DRV", "11111111", mode, {**write, **(results if both else {})}),
                    capture(port, "RDCUCOMM.DRV", "22222222", mode, {**write, **(results or {})}))

        assert not saved(leg, *two("30rm"), data), saved(leg, *two("30rm"), data)
        assert not failing(compare_runs(runs / "stock", runs / "rdc", leg, "30rm")[0])
        assert failing(compare_runs(runs / "rdc", runs / "stock", leg, "30rm")[0])
        assert saved(leg, *two("30rm"), data, mode="30sm")
        named = [f"the {role} run: {CAPTURE_FILE[role]} was taken in Windows 3.00 real mode on {port}"
                 for role in ("stock", "rdc")]
        for pair in (two("31sm"), two("30sm"), two("30rm", other)):
            assert set(named) <= set(saved(leg, *pair, data)), leg
        assert saved(leg, *two("30rm"), data[:-2]) and saved(leg, *two("30rm"), b"")
        assert saved(leg, *two("30rm"), data, kit="33333333") and saved(leg, *two("30rm"), data, kit=None)
        # A run that did not end, or whose record of it is lost, is no reading.
        for name in EXECUTION:
            assert saved(leg, *two("30rm"), data, failed=name) == [
                f"the stock run: {name}", f"the rdc run: {name}"]
        assert len(saved(leg, *two("30rm"), data, ran=[])) == len(saved(leg, *two("30rm"), data, ran={})) == (
            2 * len(EXECUTION))
        # A short write on the open port, whose count comes negated, still owes its bytes.
        short = two("30rm", results={("WriteComm", "target,count=64,data=41-repeat"): "-40"}, both=True)
        part = data.replace(b"A" * 64, b"A" * 40)
        assert not saved(leg, *short, part), saved(leg, *short, part)
        # More than was asked is no count.
        none = two("30rm", results={("WriteComm", "target,count=0,data=41-repeat"): "-1"}, both=True)
        assert not saved(leg, *none, data) and saved(leg, *none, data + b"A")
        for lost in (part.replace(b"A" * 40, b""), part.replace(b"A" * 40, b"A" * 39), data):
            assert saved(leg, *short, lost), lost
        if leg == "cmp":
            # At most the sends the capture's driver took: one V, one ! and one ? of the probe.
            for more in (b"VV", b"!!", b"??", b"T" * 30):
                failed = saved(leg, *two("30rm"), more + good_port)
                assert failed == [f"the {role} run: COM1 received no more of a direct byte than"
                                  f" {CAPTURE_FILE[role]}'s driver took" for role in ("stock", "rdc")], failed
            # The skips are the ones the rig asks for, on both sides alike or not.
            for other in ({"skip_queues": True}, {"skip_modem": False}):
                pair = (capture(port, "COMM.DRV", "11111111", "30rm", write, **other),
                        capture(port, "RDCUCOMM.DRV", "22222222", "30rm", write, **other))
                option = "SAFE" if "skip_queues" in other else "NOMODEM"
                failed = saved(leg, *pair, data)
                assert len(failed) == 2 and all(label.endswith("CMT.ARG says " + option) for label in failed), failed
            # Bytes the probe never writes, and its direct bytes on one side only.
            foreign = "COM1 received only bytes the probe writes"
            assert saved(leg, *two("30rm"), data + b"Z") == [f"the {role} run: {foreign}" for role in ("stock", "rdc")]
            (runs / "rdc" / "peer.bin").write_bytes(data)
            assert failing(compare_runs(runs / "stock", runs / "rdc", leg, "30rm")[0]) == [
                f"the stock run: {foreign}"]
            (runs / "stock" / "peer.bin").write_bytes(b"T" + data)
            assert failing(compare_runs(runs / "stock", runs / "rdc", leg, "30rm")[0]) == [
                "RDC sent the peer the probe's direct bytes the stock driver sent"]
            # The notification phases' four bytes, right after the other direct bytes, and only
            # for a capture whose driver took them. The rig's peer has no modem lines (NOMODEM).
            notes = capture(port, "RDCUCOMM.DRV", "22222222", "30rm", {
                **write, ("reccom", "receive"): "82", ("reccom", "receive-rearm"): "82"},
                exports=(commcmp.OPTIONAL["enable"],), skip_modem=True)
            plain = capture(port, "COMM.DRV", "11111111", "30rm", write, skip_modem=True)
            direct = "RDC sent the peer the probe's direct bytes the stock driver sent"
            order = ("the rdc run: COM1 received the probe's direct bytes first, the notification phases'"
                     " T last of them")
            for rdc_wire, wanted in ((b"TT!TTTT" + good_port, []), (b"TT!TTT" + good_port, [order, direct]),
                                     (b"TT!TTTTT" + good_port, [direct]), (b"TTTTTT" + good_port, [direct]),
                                     (b"TT!" + good_port + b"TTTT", [order, direct]),
                                     (b"TT!TTTT" + good_port + b"T", [order, direct]),
                                     (b"TT!TTT" + good_port[:1] + b"T" + good_port[1:], [order, direct])):
                saved(leg, plain, notes, b"TT!" + good_port)
                (runs / "rdc" / "peer.bin").write_bytes(rdc_wire)
                failed = failing(compare_runs(runs / "stock", runs / "rdc", leg, "30rm")[0])
                assert failed == wanted, (rdc_wire, failed)
            # The FTDI adapter's refusals are allowed only where the run names that adapter.
            assert not saved(leg, *two("30rm", results=refusal), data)
            for device in ("uart", None, [], {}):
                assert saved(leg, *two("30rm", results=refusal), data, device=device) == [
                    "RDC's answers differ from the stock driver's only where commcmp.allow.json allows"]

    # dosba: both round trips before and after Windows, the peer bytes around the DRAIN probe
    report = b"TX 524443552054580A\r\nRX 524443552054580A\r\nOK AH=00 CF=0\r\n"
    fossil_fail = b"TX 524443552054580A\r\nRX \r\nTIMEOUT AH=80 CF=1\r\n"
    files = {"BEFORE.TXT": report * 2, "AFTER.TXT": report * 2}
    around = SERTEST_TX * 2 + DRAIN_SENT + SERTEST_TX * 2
    assert not failing(judge("dosba", files, around, b"", mode="30rm"))
    assert not failing(judge("dosba", files, SERTEST_TX * 4, b"", mode="30sm"))
    for changed, wire, mode in (({"AFTER.TXT": report + fossil_fail}, around, "30rm"),
                                ({"BEFORE.TXT": report}, around, "30rm"),
                                ({"AFTER.TXT": report.replace(b"AH=00", b"AH=80") * 2}, around, "31sm"),
                                ({}, SERTEST_TX * 4, "30rm"), ({}, around, "30sm"),
                                ({}, around[:-1], "31sm"), ({"AFTER.TXT": None}, around, "30rm")):
        case = {k: v for k, v in dict(files, **changed).items() if v is not None}
        assert failing(judge("dosba", case, wire, b"", mode=mode)), (changed, mode)

    # instl: exit statuses, byte-exact SYSTEM.INI, COMM.DRV kept, Windows on each driver
    pre = (b"[boot]           \r\nshell=C:\\RDCU\\RDCUCMT.EXE\r\ncomm.drv=comm.drv\r\n"
           b"sound.drv=sound.drv\r\n[386Enh]\r\ncomm.drv=other\r\n\x1a")
    own = b"[RdcUsbComm]\r\nRdcUsbOldComm=+0comm.drv=comm.drv\r\nRdcUsbCommHelper=1\r\n"
    installed = own + pre.replace(b"comm.drv=comm.drv", b"comm.drv=RDCUCOMM.DRV")
    driver = b"MZ stock COMM.DRV"
    assert typed_ini(b"RDCUUNI ERRORLEVEL 0\r\nFile not found\r\n[boot]\r\na=1\r\n") == b"[boot]\r\na=1\r\n"
    assert typed_ini(b"[boot]\r\na=1\r\n") is None
    listing = b" Directory of C:\\WINDOWS\\SYSTEM\r\n\r\n"
    inst = {
        "SYSTEM.PRE": pre, "COMMDRV.PRE": driver,
        "INSTALL.TXT": (b"RDCUSB is installed.\r\nRDCUINS ERRORLEVEL 0\r\n" + listing +
                        b"RDCUCOMM DRV 5\r\nRDCUCSV  EXE 3\r\n  57,078 bytes free\r\n" + installed[:-1]),
        "REMOVE.TXT": (b"Continue (Y/N)? \r\nRDCUSB is uninstalled.\r\nRDCUUNI ERRORLEVEL 0\r\n" +
                       listing + pre[:-1]),
        "SYSINI1.INI": installed, "SYSINI2.INI": pre, "COMMDRV1.BIN": driver, "COMMDRV2.BIN": driver,
        "INSTWIN.TXT": capture("LPT1", "RDCUCOMM.DRV", "22222222", "31sm", write),
        "REMWIN.TXT": capture("LPT1", "COMM.DRV", fnv1a(driver), "31sm", write),
    }
    both = good_port * 2

    def instl(files, parallel=both, kit="22222222"):
        return judge("instl", files, b"", parallel, "rdc", "31sm", kit)

    checks = instl(inst)
    assert checks and not failing(checks), failing(checks)
    unmarked = {name: data.replace(b"\x1a", b"") for name, data in inst.items()}
    assert not failing(instl(unmarked))
    review = (b"Continue (Y/N)? \nFile not found\n[boot]\nshell=C:\\RDCU\\RDCUCMT.EXE\n"
              b"comm.drv=RDCUCOMM.DRV\n[other]\ncomm.drv=comm.drv\n")
    for name, data in (
            ("INSTALL.TXT", inst["INSTALL.TXT"].replace(b"RDCUINS ERRORLEVEL 0", b"RDCUINS ERRORLEVEL 1 OR MORE")),
            ("REMOVE.TXT", inst["REMOVE.TXT"].replace(b"RDCUUNI ERRORLEVEL 0", b"RDCUUNI ERRORLEVEL 1 OR MORE")),
            ("REMOVE.TXT", inst["REMOVE.TXT"].replace(b"RDCUUNI ERRORLEVEL 0\r\n", b"")),
            ("REMOVE.TXT", review), ("SYSINI2.INI", review.split(b"\n", 2)[2]),
            ("SYSINI2.INI", pre.replace(b"comm.drv=comm.drv", b"comm.drv=COMM.DRV")),
            ("SYSINI2.INI", pre[:-1]), ("SYSINI2.INI", pre + b"\r\n"), ("SYSINI2.INI", installed),
            ("SYSINI1.INI", installed[:-1]), ("SYSINI1.INI", installed.replace(b"sound.drv=sound.drv", b"sound.drv=x")),
            ("SYSINI1.INI", pre), ("SYSINI1.INI", own + pre),
            ("SYSINI1.INI", installed.replace(b"[386Enh]\r\ncomm.drv=other", b"[386Enh]\r\ncomm.drv=RDCUCOMM.DRV")),
            ("INSTALL.TXT", inst["INSTALL.TXT"].replace(b"sound.drv=sound.drv", b"sound.drv=x")),
            ("COMMDRV1.BIN", driver + b"!"), ("COMMDRV2.BIN", b""),
            ("INSTWIN.TXT", inst["REMWIN.TXT"]), ("REMWIN.TXT", inst["INSTWIN.TXT"]),
            ("REMWIN.TXT", capture("LPT1", "COMM.DRV", "11111111", "31sm", write)),
            ("INSTWIN.TXT", capture("LPT1", "RDCUCOMM.DRV", "22222222", "30sm", write)),
            ("INSTWIN.TXT", inst["INSTWIN.TXT"][:-40])):
        assert failing(instl(dict(inst, **{name: data}))), (name, data[:40])
    for name in inst:
        dropped = {k: v for k, v in inst.items() if k != name}
        assert any(label.startswith("captured: ") for label in failing(instl(dropped))), name
    assert failing(instl(inst, both[:-1])) and failing(instl(inst, kit="33333333"))
    assert failing(instl(inst, None)) == ["captured: parallel.bin"]
    assert undo_install(installed, pre) == pre and undo_install(pre, pre) is None
    assert instl_ini(b"[boot]\r\nshell=progman.exe\r\n") == b"[boot]\r\nshell=C:\\RDCU\\RDCUCMT.EXE\r\n\x1a"
    assert instl_ini(b"[boot]\r\nshell=progman.exe\r\n\x1a").count(b"\x1a") == 1
    text = batch("instl", "rdc", "31sm").decode("ascii")
    steps = [r"RDCUINS C:\RDCU", "RDCUINS ERRORLEVEL 0", "IF ERRORLEVEL 1 GOTO FAIL", "SYSINI1.INI",
             "COMMDRV1.BIN", "WIN /S", r"RDCUUNI < C:\RDCU\YES.TXT", "RDCUUNI ERRORLEVEL 0", "SYSINI2.INI",
             "COMMDRV2.BIN", r"CMT2.ARG C:\RDCU\CMT.ARG", "WIN /S", DONE]
    at = 0
    for step in steps:
        at = text.index(step, at) + len(step)
    assert text.count("WIN /S") == 2 and text.count(WINSTART) == 4
    assert cmt_arg("instl", "rdc", "31sm", "REMWIN.TXT") == b"LPT1 C:\\RDCU\\REMWIN.TXT SAFE\r\n\x1a"
    assert fnv1a(b"") == "811C9DC5" and fnv1a(b"a") == "E40C292C"


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--self-test", action="store_true")
    p.add_argument("--compare", nargs=2, type=Path, metavar=("STOCKRUN", "RDCRUN"),
                   help="compare a stock and an RDC run folder of one cmp or lpt leg and mode")
    p.add_argument("--work", type=Path)
    p.add_argument("--leg")
    p.add_argument("--role", choices=("stock", "rdc"))
    p.add_argument("--mode", choices=BASES)
    p.add_argument("--stage", type=Path, help="folder with the built kit")
    p.add_argument("--base", type=Path, help="the mode's Windows disk image")
    p.add_argument("--freedos", type=Path, help="a FreeDOS 1.4 image: the run's disk, with the Windows of --base copied in")
    p.add_argument("--run", type=Path)
    p.add_argument("--qemu", type=Path)
    p.add_argument("--port", type=int, default=4470)
    p.add_argument("--timeout", type=int, default=900)
    p.add_argument("--check-inputs", action="store_true")
    p.add_argument("--accel", choices=("tcg", "whpx"), default="tcg", help="emulator acceleration (a control, not a gate)")
    p.add_argument("--diag", action="store_true",
                   help="a diagnostic reading with a kit that does not withhold USB COMM on Windows 3.0")
    args = p.parse_args()
    if args.self_test:
        if args.work is None:
            p.error("--self-test requires --work")
        return self_test(args.work)
    if args.compare:
        if args.leg not in ("cmp", "lpt") or not args.mode:
            p.error("--compare needs --leg cmp or lpt and --mode")
        checks, report = compare_runs(*args.compare, args.leg, args.mode)
        for line in report:
            print(line)
        return print_checks(checks)
    if args.leg in NOT_READY:
        p.error(f"leg {args.leg} needs a probe program that does not exist yet")
    if not (args.leg in LEGS and args.role in LEGS[args.leg][0] and args.mode and args.stage and args.base and args.run and args.qemu):
        p.error("give a supported --leg and --role, --mode, --stage, --base, --run and --qemu")
    if args.role == "rdc" and args.mode in REFUSE_MODES and args.leg not in ("refuse", "instl", "dosba", "lpt", "dbox") and not args.diag:
        p.error(f"Windows 3.0 standard mode refuses USB COMM: run --leg refuse, instl, dosba or lpt in mode {args.mode}")
    if args.leg == "refuse" and args.mode not in REFUSE_MODES:
        p.error("the refuse leg is for Windows 3.0 standard mode (30sm)")
    if args.timeout <= 0:
        p.error("--timeout must be positive")
    for path in (args.qemu, args.base, *([args.freedos] if args.freedos else []),
                 *(args.stage / n for n in KIT[args.role] if n != "SERTEST.COM")):
        if not path.is_file():
            raise FileNotFoundError(path)
    if args.check_inputs:
        return 0
    return run_guest(args, args.role, args.leg)


if __name__ == "__main__":
    sys.exit(main())
