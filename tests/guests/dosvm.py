"""Start a DOS or Windows 1 to 3 guest in QEMU, headless, and drive it over QMP.

Library for the other scripts here, and a command line of its own:

  dosvm.py newdisk FILE MB            an empty raw disk image of MB megabytes
  dosvm.py --port N shot FILE.png     screendump, PNG
  dosvm.py --port N text SCRATCH      VGA text memory (text mode only)
  dosvm.py --port N keys K1 K2 ...    QEMU key names (sendkey), one by one
  dosvm.py --port N type TEXT         types TEXT (\\n is Enter)
  dosvm.py --port N floppy FILE       changes the floppy in drive A:
  dosvm.py --port N hmp 'LINE'        any monitor command
  dosvm.py --port N quit              stops QEMU

QMP is on TCP 127.0.0.1:N, so that it works on a Windows host. QEMU serves
one QMP client at a time; a script holds its connection for its whole run.

The machine (MACHINE below): QEMU's "pc" (i440FX, PIIX3, SeaBIOS), a Pentium
(it has the time stamp counter WINUSB's manual asks for), standard VGA, no
network, the IDE disk as C:. The USB controller and the devices on it are
chosen per run (CONTROLLERS, usb_args).
"""
import argparse
import json
import os
import socket
import subprocess
import sys
import time

KEYMAP = {
    " ": "spc", "\n": "ret", "\t": "tab", "\\": "backslash", "/": "slash",
    ".": "dot", ",": "comma", "-": "minus", "=": "equal", ";": "semicolon",
    "'": "apostrophe", "[": "bracket_left", "]": "bracket_right",
    "`": "grave_accent", ":": "shift-semicolon", "_": "shift-minus",
    "\"": "shift-apostrophe", "*": "shift-8", ">": "shift-dot",
    "<": "shift-comma", "?": "shift-slash", "|": "shift-backslash",
    "!": "shift-1", "@": "shift-2", "#": "shift-3", "$": "shift-4",
    "%": "shift-5", "&": "shift-7", "(": "shift-9", ")": "shift-0",
    "+": "shift-equal",
}

MACHINE = ["-machine", "pc,usb=off", "-cpu", "pentium", "-vga", "std",
           "-rtc", "base=localtime", "-net", "none", "-display", "none"]

# The controller of a run, by short name: the -device lines, and the bus the
# devices go on. "ehcic": EHCI with three UHCI companions in one PCI slot, as
# ICH9 has them; low- and full-speed devices go to a companion.
CONTROLLERS = {
    "uhci": ["-device", "piix3-usb-uhci,id=usb"],
    "uhci4": ["-device", "piix4-usb-uhci,id=usb"],
    "ohci": ["-device", "pci-ohci,id=usb"],
    "ehci": ["-device", "usb-ehci,id=usb"],
    "ehcic": ["-device", "ich9-usb-ehci1,id=usb,addr=1d.7,multifunction=on",
              "-device", "ich9-usb-uhci1,masterbus=usb.0,firstport=0,addr=1d.0,multifunction=on",
              "-device", "ich9-usb-uhci2,masterbus=usb.0,firstport=2,addr=1d.1,multifunction=on",
              "-device", "ich9-usb-uhci3,masterbus=usb.0,firstport=4,addr=1d.2,multifunction=on"],
    "xhci": ["-device", "qemu-xhci,id=usb"],
    "nec": ["-device", "nec-usb-xhci,id=usb"],
}

# Controllers that take only high-speed devices: QEMU refuses a full-speed
# device (keyboard, mouse, tablet, hub, audio) on a bare EHCI port.
HIGH_SPEED_ONLY = {"ehci"}


def usb_args(devices):
    """-drive/-device lines for a list of devices, each a dict:
    kind: stick | cd | kbd | mouse | tablet | hub | audio
    port: QEMU port path ("1", "2.1"); file: the image for stick and cd;
    id: the device id."""
    a = []
    for d in devices:
        dev_id = d["id"]
        port = ",bus=usb.0,port=%s" % d["port"] if d.get("port") else ",bus=usb.0"
        k = d["kind"]
        if k == "stick":
            a += ["-drive", "if=none,id=%s_d,format=raw,file=%s" % (dev_id, d["file"]),
                  "-device", "usb-storage,id=%s,drive=%s_d%s" % (dev_id, dev_id, port)]
        elif k == "cd":
            a += ["-drive", "if=none,id=%s_d,media=cdrom,readonly=on,file=%s" % (dev_id, d["file"]),
                  "-device", "usb-storage,id=%s,drive=%s_d%s" % (dev_id, dev_id, port)]
        elif k == "hub":
            a += ["-device", "usb-hub,id=%s%s" % (dev_id, port)]
        elif k == "audio":
            a += ["-audiodev", "wav,id=snd0,path=%s" % d["file"],
                  "-device", "usb-audio,id=%s,audiodev=snd0%s" % (dev_id, port)]
        else:
            a += ["-device", "usb-%s,id=%s%s" % (k, dev_id, port)]
    return a


def qemu_command(disk, port, mem=32, controller=None, devices=(), floppy=None,
                 cdrom=None, boot="c", serial=None, extra=()):
    machine = list(MACHINE)
    if controller in ("xhci", "nec") and any(d["kind"] in ("kbd", "mouse", "tablet") for d in devices):
        # SeaBIOS polls a USB keyboard or mouse on an xHCI through system management
        # mode at every timer tick, and QEMU emulating the processor itself can stop
        # there, with any driver or none (docs/testing/test-plan.md, "Emulators";
        # roadmap question 88): such a machine is started without that mode
        machine[1] += ",smm=off"
    cmd = ["qemu-system-i386"] + machine + [
        "-m", str(mem),
        "-qmp", "tcp:127.0.0.1:%d,server=on,wait=off" % port,
        "-drive", "file=%s,format=raw,if=ide,index=0" % disk,
        "-boot", boot]
    if floppy:
        cmd += ["-drive", "file=%s,format=raw,if=floppy,index=0" % floppy]
    else:
        cmd += ["-drive", "if=floppy,index=0"]
    if cdrom:
        cmd += ["-drive", "file=%s,media=cdrom,if=ide,index=2,readonly=on" % cdrom]
    if controller:
        cmd += CONTROLLERS[controller] + usb_args(devices)
    cmd += ["-serial", "file:%s" % serial] if serial else ["-serial", "none"]
    return cmd + list(extra)


def start(cmd, logbase):
    """Starts QEMU detached; returns the Popen. Its output goes to LOGBASE.qemu.log."""
    out = open(logbase + ".qemu.log", "wb")
    flags = 0
    if os.name == "nt":
        flags = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP
    p = subprocess.Popen(cmd, stdout=out, stderr=subprocess.STDOUT,
                         stdin=subprocess.DEVNULL, creationflags=flags)
    with open(logbase + ".cmd.txt", "w") as f:
        f.write(" ".join(cmd) + "\n")
    with open(logbase + ".pid", "w") as f:
        f.write(str(p.pid))
    return p


def kill(p):
    """Stops the QEMU this script started, by its own PID only."""
    if p.poll() is None:
        try:
            p.kill()
        except OSError:
            pass
        try:
            p.wait(10)
        except subprocess.TimeoutExpired:
            pass


class Qmp:
    def __init__(self, port, timeout=30):
        end = time.time() + timeout
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), 5)
                self.s.settimeout(5)
                self.f = self.s.makefile("rwb")
                if self.f.readline():
                    break
                self.s.close()
            except OSError:
                try:
                    self.s.close()
                except (OSError, AttributeError):
                    pass
            if time.time() > end:
                raise OSError("no QMP greeting on port %d" % port)
            time.sleep(0.5)
        self.s.settimeout(120)
        self.events = []
        self.cmd("qmp_capabilities")

    def cmd(self, name, **args):
        self.f.write((json.dumps({"execute": name, "arguments": args}) + "\n").encode())
        self.f.flush()
        while True:
            line = self.f.readline()
            if not line:
                raise RuntimeError("QMP closed")
            r = json.loads(line)
            if "event" in r:
                self.events.append(r)
                continue
            if "error" in r:
                raise RuntimeError("%s: %s" % (name, r["error"]))
            if "return" in r:
                return r["return"]

    def hmp(self, line):
        return self.cmd("human-monitor-command", **{"command-line": line})

    def close(self):
        try:
            self.s.close()
        except OSError:
            pass

    def status(self):
        return self.cmd("query-status")["status"]

    def shot(self, path):
        self.cmd("screendump", filename=os.path.abspath(path), format="png")
        return path

    def text(self, scratch, rows=25):
        """Rows of VGA text memory, 80 columns (text mode only)."""
        f = os.path.abspath(scratch)
        self.cmd("pmemsave", val=0xB8000, size=80 * rows * 2, filename=f)
        for _ in range(20):
            if os.path.exists(f) and os.path.getsize(f) == 80 * rows * 2:
                break
            time.sleep(0.05)
        b = open(f, "rb").read()
        out = []
        for r in range(rows):
            line = b[r * 160:(r + 1) * 160]
            out.append("".join(chr(c) if 32 <= c < 127 else " " for c in line[0::2]).rstrip())
        return out

    def key(self, k, wait=0.15):
        self.hmp("sendkey %s" % k)
        time.sleep(wait)

    def type(self, text, wait=0.12):
        for ch in text:
            if ch in KEYMAP:
                k = KEYMAP[ch]
            elif ch.isupper():
                k = "shift-" + ch.lower()
            else:
                k = ch
            self.key(k, wait)

    def floppy(self, img):
        if img:
            self.hmp("change floppy0 %s raw" % os.path.abspath(img).replace("\\", "/"))
        else:
            self.hmp("eject -f floppy0")
        time.sleep(0.5)

    def mouse_move(self, dx, dy):
        self.cmd("input-send-event", events=[
            {"type": "rel", "data": {"axis": "x", "value": dx}},
            {"type": "rel", "data": {"axis": "y", "value": dy}}])

    def mouse_abs(self, x, y):
        """Absolute position, 0 to 0x7fff on each axis (usb-tablet)."""
        self.cmd("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x", "value": x}},
            {"type": "abs", "data": {"axis": "y", "value": y}}])

    def mouse_button(self, button, down):
        self.cmd("input-send-event", events=[
            {"type": "btn", "data": {"down": down, "button": button}}])


def shot_once(port, path, timeout=15):
    """A screendump over a connection of its own, given up after TIMEOUT
    seconds. Under -icount a screendump sometimes never answers; on its own
    connection (a second -qmp port) it holds up nothing else. True if done."""
    s = None
    try:
        s = socket.create_connection(("127.0.0.1", port), 5)
        s.settimeout(timeout)
        f = s.makefile("rwb")
        f.readline()
        for c in ({"execute": "qmp_capabilities"},
                  {"execute": "screendump", "arguments": {"filename": os.path.abspath(path),
                                                         "format": "png"}}):
            f.write((json.dumps(c) + "\n").encode())
            f.flush()
            while True:
                r = json.loads(f.readline())
                if "return" in r or "error" in r:
                    break
        return True
    except (OSError, ValueError):
        return False
    finally:
        if s is not None:
            try:
                s.close()
            except OSError:
                pass


class Screen:
    """Follows VGA text memory, keeping every line that appeared, in order."""

    def __init__(self, q, scratch):
        self.q = q
        self.scratch = scratch
        self.seen = []
        self.last = []

    def poll(self):
        rows = self.q.text(self.scratch)

        def trim(x):
            x = list(x)
            while x and not x[-1]:
                x.pop()
            return x

        # Lines new since the last poll. The old screen, without its blank
        # tail, is found in the new one moved up by s rows (s = 0: lines
        # added below; s > 0: scrolled); its last row may have grown (a
        # line being written). What follows it is new. Otherwise the screen
        # was redrawn and each changed line is taken.
        old, new = trim(self.last), trim(rows)
        m = len(old)
        found = None
        for s in range(0, m + 1):
            n = m - s
            if n == 0:
                break
            head, tail = old[s:m - 1], old[m - 1]
            if new[:n - 1] == head and len(new) >= n and new[n - 1].startswith(tail):
                found = n
                break
        if found is not None:
            if new[found - 1] != old[m - 1]:
                if self.seen and self.seen[-1] == old[m - 1]:
                    self.seen[-1] = new[found - 1]
                else:
                    self.seen.append(new[found - 1])
            self.seen += [r for r in new[found:] if r]
        else:
            for i, r in enumerate(new):
                if r and (i >= len(old) or old[i] != r):
                    self.seen.append(r)
        self.last = rows
        return rows

    def wait(self, needle, timeout, every=0.3):
        end = time.time() + timeout
        while time.time() < end:
            rows = self.poll()
            if any(needle in r for r in rows):
                return rows
            time.sleep(every)
        return None


def main():
    if len(sys.argv) >= 2 and sys.argv[1] == "newdisk":
        if len(sys.argv) != 4:
            sys.exit("usage: dosvm.py newdisk FILE MB")
        with open(sys.argv[2], "wb") as f:
            f.truncate(int(sys.argv[3]) * 1024 * 1024)
        return
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("what")
    ap.add_argument("rest", nargs="*")
    a = ap.parse_args()
    q = Qmp(a.port)
    if a.what == "shot":
        q.shot(a.rest[0])
    elif a.what == "text":
        print("\n".join(q.text(a.rest[0])))
    elif a.what == "keys":
        for k in a.rest:
            q.key(k, 0.3)
    elif a.what == "type":
        q.type(" ".join(a.rest).replace("\\n", "\n"))
    elif a.what == "floppy":
        q.floppy(a.rest[0] if a.rest else None)
    elif a.what == "hmp":
        print(q.hmp(" ".join(a.rest)))
    elif a.what == "quit":
        try:
            q.cmd("quit")
        except RuntimeError:
            pass
    q.close()


if __name__ == "__main__":
    main()
