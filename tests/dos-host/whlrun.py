#!/usr/bin/env python3
"""whlrun.py - the wheel helper's autoscroll in Windows 3.x (design record 0014, section
1): readrun.py's scenario win3, with its arguments, and after its line typed in Notepad
the wheel clicked over the text, the USB mouse moved down, the left button clicked. The
checks added: after four rounds of it the text scrolls while autoscroll runs, the click ends it, and Windows goes
on (the scenario's own checks of the way out follow). Test code; QEMU only.

    python tests/dos-host/whlrun.py --scenario win3 --base W30-DISK --system msdos622
        --driver out/dos --run RUN --hc uhci --wincmd "C:/WINDOWS/WIN /R"
"""
import sys

import readrun as R

M = "QEMU HID Mouse"
plain = R.run_steps
body, after = R.SCENARIOS["win3"]


def run_steps(g, steps):
    if ["shot", "typed in notepad"] not in steps:
        return plain(g, steps)
    rounds = []
    for k in range(4):                  # the mark's window shown again each time
        rounds += [["button", M, "middle"], ["sleep", 3], ["shot", "round %d started" % (k + 1)],
                   ["button", M, "left"], ["sleep", 3]]
    out = plain(g, steps + rounds + [
        ["button", M, "middle"], ["sleep", 3], ["shot", "autoscroll started"],
        ["mouse", M, 0, 8], ["sleep", 5], ["shot", "autoscroll running"],
        ["button", M, "left"], ["sleep", 3], ["shot", "autoscroll ended"],
        ["sleep", 5], ["shot", "five seconds later"]])
    p = out[0]

    def n(x, y):
        return R.pixels_differ(p[x], p[y])
    g.ob["autoscroll: pixels, started to running, ended to five seconds later"] = \
        (n("autoscroll started", "autoscroll running"), n("autoscroll ended", "five seconds later"))
    g.ck["autoscroll: the text scrolled"] = (n("autoscroll started", "autoscroll running") or 0) >= 1000
    g.ck["autoscroll: ended by the click"] = (n("autoscroll ended", "five seconds later") or 0) < R.W3_SAME
    return out


class Guest(R.Guest):
    def prepare(self, extra=None, driver=True):
        """FreeDOS: the scenario's MS-DOS CONFIG.SYS left out, FDCONFIG.SYS as hostrun.py writes it;
        the base is a copy of FreeDOS's image with C:/WINDOWS copied in"""
        if self.a.system != "msdos622":
            extra = {k: v for k, v in (extra or {}).items() if k != "/CONFIG.SYS"}
        return super().prepare(extra=extra, driver=driver)


R.Guest = Guest
R.run_steps = run_steps
if __name__ == "__main__":
    sys.exit(R.main())
