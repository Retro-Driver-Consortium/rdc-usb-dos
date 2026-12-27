"""Drives a text-mode Setup (MS-DOS 6.22, FreeDOS, Windows 1 to 3.x's DOS part)
by reading VGA text memory and answering each screen it knows.

  textsetup.py --port N --work DIR --answers NAME [--floppies F1,F2,...]
               [--timeout S]

ANSWERS[NAME] is a list of (text on the screen, action). The first rule whose
text is on the screen is applied once per change of screen. An action is a
list of steps: "key:NAME" (sendkey), "type:TEXT", "floppy:N" (the Nth floppy
of --floppies, 1-based), "eject", "wait:S", "done" (stop: success).
The guest must already run (dosvm.py starts it). Each new screen is saved
as text in WORK; a screen no rule answers for TIMEOUT seconds stops the
script with its text and a PNG.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dosvm  # noqa: E402

ANSWERS = {
    "msdos622": [
        ("Welcome to Setup", ["key:ret"]),
        ("Configure unallocated disk space", ["key:ret"]),
        ("Setup will restart your computer", ["key:ret"]),
        ("Remove disks from all floppy", ["eject", "key:ret", "done"]),
        ("Insert the following disk", None),  # handled by number below
        ("The settings are correct", ["key:ret"]),
        ("Setup will place your MS-DOS files", ["key:ret"]),
        ("C:\\DOS", None),
    ],
}


def run(q, work, rules, floppies, timeout):
    scr = os.path.join(work, "screen.bin")
    last = None
    since = time.time()
    n = 0
    while True:
        rows = q.text(scr)
        text = "\n".join(rows)
        if text != last:
            n += 1
            with open(os.path.join(work, "screen%03d.txt" % n), "w") as f:
                f.write(text + "\n")
            last = text
            since = time.time()
            acted = False
            # Floppy requests by number: "Disk 2", "Disk #2", "Disk 3"...
            if "insert" in text.lower() and floppies:
                for i in range(len(floppies), 1, -1):
                    if ("Disk %d" % i in text or "Disk #%d" % i in text
                            or "disk %d" % i in text or "Disk  %d" % i in text):
                        q.floppy(floppies[i - 1])
                        q.key("ret")
                        acted = True
                        break
            if not acted:
                for needle, action in rules:
                    if needle in text and action:
                        for step in action:
                            if step == "done":
                                return True
                            if step == "eject":
                                q.floppy(None)
                            elif step.startswith("key:"):
                                q.key(step[4:], 0.3)
                            elif step.startswith("type:"):
                                q.type(step[5:])
                            elif step.startswith("floppy:"):
                                q.floppy(floppies[int(step[7:]) - 1])
                            elif step.startswith("wait:"):
                                time.sleep(float(step[5:]))
                        break
        elif time.time() - since > timeout:
            q.shot(os.path.join(work, "stuck.png"))
            print("no answer for this screen:\n" + text)
            return False
        time.sleep(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--answers", required=True)
    ap.add_argument("--floppies", default="")
    ap.add_argument("--timeout", type=float, default=300)
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    floppies = [f for f in a.floppies.split(",") if f]
    q = dosvm.Qmp(a.port)
    ok = run(q, a.work, ANSWERS[a.answers], floppies, a.timeout)
    q.close()
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
