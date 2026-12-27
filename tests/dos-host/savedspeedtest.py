#!/usr/bin/env python3
"""savedspeedtest.py - the host test of readrun.py's --saved-speed option (win3 scenario; design record 0024 section 3.1,
roadmap task 6.4; the guest jobs w31s-speed200, w30r-speed200 and w31s-nokey of the branch that built RDCUWHL.EXE's call).

Test code, not a driver of this project; written new in rdc-usb-dos. No guest is started. It holds:
  - the option is there (readrun.py --help names it), and main accepts the speeds and refuses their misuse before
    a guest starts;
  - the win3 scenario writes WIN.INI's [RdcUsbWheel] RdcUsbMouseSpeed from it, before Windows starts (the scenario's source,
    and ini_set's result on a WIN.INI with and without the key);
  - speed_key_checks's verdict on made-up driver logs: a key in 25 to 400 with the helper needs the line "the pointer speed
    set to M" exactly once, M being N rounded down to an even number (the driver keeps N / 2); a key outside the range, or
    no helper, needs no such line;
  - SpeedMoves, the scenario's USB mouse moves sent against the driver's speed: for every saved speed 25 to 400, the
    scenario's moves through QEMU's reports and the driver's arithmetic (rdcuspd.c, written here again) put the
    pointer where it is at 100 percent, exactly below 100 percent and within half a count's step above it;
  - only the USB mouse moves get SpeedMoves events, in the order the scenario sends them;
  - altered copies of readrun.py, each of which must fail this test.

    python savedspeedtest.py [--work DIR]

Python 3, standard library (readrun.py itself imports hostrun, which needs pyfatfs). Exit code 1 on any failure."""
import argparse
from contextlib import redirect_stderr
import importlib.util
import io
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "readrun.py")
sys.path.insert(0, HERE)


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


LINE = "dos: interface: the pointer speed set to %d"


def verdict(mod, saved, log, helper=True):
    ck, ob = {}, {}
    mod.speed_key_checks(ck, ob, saved, log, helper)
    return all(ck.values()) and len(ck) == 1


def parser_checks(m, ok):
    class _GuestReached(Exception):
        pass

    class GuestStub:
        def __init__(self, a):
            raise _GuestReached(a)

    def parse(speed, scenario="win3", wincmd="WIN /S", extra=()):
        sys.argv = ["readrun.py", "--scenario", scenario, "--base", "x", "--system", "msdos622",
                    "--driver", "x", "--run", "x", "--wincmd", wincmd, "--saved-speed", speed, *extra]
        with redirect_stderr(io.StringIO()):
            try:
                return m.main()
            except (_GuestReached, SystemExit) as e:
                return e

    def refused(result):
        return isinstance(result, SystemExit) and result.code not in (None, 0)

    argv, guest_class = sys.argv, m.Guest
    m.Guest = GuestStub
    try:
        bad = []
        for speed in [str(n) for n in range(25, 401)] + ["24", "401", "500", "none"]:
            result = parse(speed)
            if not isinstance(result, _GuestReached) or result.args[0].saved_speed != speed:
                bad.append(speed)
        ok("main passes 25 to 400, 24, 401, 500 and none to Guest as given" +
           (" (first failure: %s)" % bad[0] if bad else ""), not bad)
        ok("main refuses a saved speed that is not a number or none", refused(parse("fast")))
        for switch in ("/SPEED:100", "-SPEED:100", "/speed:100", "-speed:100"):
            ok("main refuses --saved-speed with %s" % switch,
               refused(parse("200", extra=["--switches=" + switch])))
        for switch, wincmd in (("/V", "WIN /S"), ("/nomsc", "win /s"), ("/v", "win /r")):
            result = parse("200", wincmd=wincmd, extra=["--switches=" + switch])
            ok("main accepts --saved-speed with %s and %s" % (switch, wincmd),
               isinstance(result, _GuestReached) and result.args[0].saved_speed == "200"
               and result.args[0].switches == switch and result.args[0].wincmd == wincmd)
        for wincmd in ("WIN /3", "WIN"):
            ok("main refuses --saved-speed with %s" % wincmd, refused(parse("200", wincmd=wincmd)))
        ok("main refuses --saved-speed in the win3in scenario", refused(parse("200", scenario="win3in")))
    finally:
        sys.argv, m.Guest = argv, guest_class


def c_speed(v, pct, r):
    """rdcuspd.c's mouse_speed on one axis, written here again from the C: x = v * pct + r; the count passed
    on x / 100 (C's division, toward zero); the remainder x - count * 100"""
    x = v * pct + r
    q = int(x / 100)
    return q, x - q * 100


def qemu_reports(events):
    """QEMU's USB mouse (hw/input/hid.c): an event's counts above 127 are sent over several reports"""
    out = []
    for ex, ey in events:
        while True:
            rx, ry = max(-127, min(127, ex)), max(-127, min(127, ey))
            out.append((rx, ry))
            ex, ey = ex - rx, ey - ry
            if not (ex or ey):
                break
    return out


def win3_usb_moves(text):
    """the win3 scenario's USB mouse moves, in the order they run"""
    body = text[text.index("def sc_win3(g):"):text.index("def sc_win3_after(g):")]
    return [(int(x), int(y)) for x, y in re.findall(r'\["mouse", M, (-?\d+), (-?\d+)\]', body)]


def scale_checks(m, text, ok):
    """SpeedMoves against the driver's arithmetic, for every speed the helper sends: each saved speed 25 to 400
    (the driver's even percentages 24 to 400), the scenario's moves sent in order through QEMU's reports and the
    driver's remainders, the pointer held to a 640 x 480 screen from its centre as Windows holds it; after each
    move the pointer where it is at 100 percent, exactly below 100 percent and within half of a count's step
    above it; and Guest.move and run_steps sending a move's events as given"""
    moves = win3_usb_moves(text)
    ok("the win3 scenario has its USB mouse moves (%d)" % len(moves), len(moves) >= 6)
    worst = {}
    one_report = True
    for n in range(m.SPEED_LOW, m.SPEED_HIGH + 1):
        pct = m.speed_scale(argparse.Namespace(saved_speed=str(n), no_helper=False, stock_mouse=False))
        if pct == 100:
            continue
        sm = m.SpeedMoves(pct)
        r = [0, 0]
        size = (640, 480)
        pos, at100 = [320, 240], [320, 240]
        for dx, dy in moves:
            evs = sm.events(dx, dy)
            reps = qemu_reports(evs)
            one_report = one_report and len(reps) == len(evs)
            for rep in reps:
                for k in (0, 1):
                    o, r[k] = c_speed(rep[k], pct, r[k])
                    pos[k] = max(0, min(size[k] - 1, pos[k] + o))
            for k, d in ((0, dx), (1, dy)):
                for _ in range(8):
                    at100[k] = max(0, min(size[k] - 1, at100[k] + d))
            off = max(abs(pos[k] - at100[k]) for k in (0, 1))
            worst[pct] = max(worst.get(pct, 0), off)
    bad = [p for p, w in worst.items() if w > (0 if p < 100 else (p + 99) // 100 // 2)]
    ok("saved speeds 25 to 400 (%d driver speeds): each move where it is at 100 percent, exactly below 100 percent "
       "and within half a step above (worst %s)" % (len(worst), max(worst.values()) if worst else None),
       len(worst) == 188 and not bad)
    ok("25 (24 percent) and 399 (398 percent) among them", 24 in worst and 398 in worst)
    ok("every event sent as one report of QEMU's (no count above 127)", one_report)
    ok("the driver's speed below 25 or above 400 sends nothing to scale",
       m.speed_scale(argparse.Namespace(saved_speed="24", no_helper=False, stock_mouse=False)) == 0 and
       m.speed_scale(argparse.Namespace(saved_speed="401", no_helper=False, stock_mouse=False)) == 0)
    # Guest.move and run_steps send the events given, one QEMU event each, a count of 0 left out
    sent = []

    class Q:
        def cmd(self, name, **kw):
            sent.append((name, kw))

    class G:
        q = Q()

        def choose(self, name):
            sent.append(("choose", name))

        def move(self, dx, dy, steps=8):
            m.Guest.move(self, dx, dy, steps)
    nap = m.time.sleep
    m.time.sleep = lambda t: None
    try:
        m.run_steps(G(), [["mouse", "usb", 5, 5, [(3, -4), (0, 7), (0, 0), (-127, 0)]]])
    finally:
        m.time.sleep = nap
    want = [("choose", "usb"),
            ("input-send-event", {"events": [{"type": "rel", "data": {"axis": "x", "value": 3}},
                                             {"type": "rel", "data": {"axis": "y", "value": -4}}]}),
            ("input-send-event", {"events": [{"type": "rel", "data": {"axis": "y", "value": 7}}]}),
            ("input-send-event", {"events": [{"type": "rel", "data": {"axis": "x", "value": -127}}]})]
    ok("run_steps and Guest.move send a move's events as given", sent == want)
    body = text[text.index("def sc_win3(g):"):text.index("def sc_win3_after(g):")]
    ok("sc_win3 uses the same SpeedMoves for its USB mouse in both run_steps calls",
       "scaled = SpeedMoves(pct) if pct and pct != 100 else None" in body and
       "    def usb_moves(steps):\n        return speed_steps(steps, scaled, M)" in "\n".join(body.splitlines()) and
       body.count("run_steps(g, usb_moves(") == 2)


def step_checks(m, ok):
    usb, ps2 = "QEMU HID Mouse", "QEMU PS/2 Mouse"
    other = [["mouse", ps2, 15, 8], ["button", usb, "left"], ["sleep", 2], ["shot", "after a move"]]
    steps = [["mouse", usb, 5, -7], *other, ["mouse", usb, -3, 4]]
    original = [st[:] for st in steps]
    want = m.SpeedMoves(342)
    first, last = original[0], original[-1]
    expected_first = first + [want.events(first[2], first[3])]
    expected_last = last + [want.events(last[2], last[3])]
    got = m.speed_steps(steps, m.SpeedMoves(342), usb)
    ok("speed_steps copies the USB moves and adds their events in order",
       got is not steps and len(got) == len(steps) and got[0] == expected_first and got[-1] == expected_last
       and steps == original)
    ok("speed_steps leaves the PS/2 move, button, sleep and shot untouched",
       got[1:-1] == original[1:-1] and all(st is orig for st, orig in zip(got[1:-1], other)))
    unscaled = m.speed_steps(steps, None, usb)
    ok("speed_steps with no scaling returns equal steps and leaves the input unchanged",
       unscaled == original and steps == original)


def run_checks(path, text):
    """[(what, passed)] for the readrun.py at path (text is its source)."""
    out = []

    def ok(what, cond):
        out.append((what, bool(cond)))
    help_text = subprocess.run([sys.executable, "-B", path, "--help"], capture_output=True, text=True,
                               cwd=os.path.dirname(path), env=dict(os.environ, PYTHONPATH=HERE)).stdout
    ok("--help names --saved-speed", re.search(r"--saved-speed(?![\w-])", help_text) is not None)
    m = load(path, "readrun_under_test")
    parser_checks(m, ok)
    # the scenario's source writes the key from the option, in section [RdcUsbWheel]
    body = text[text.index("def sc_win3(g):"):text.index("def sc_win3_after(g):")]
    ok("sc_win3 sets RdcUsbMouseSpeed in [RdcUsbWheel] from a.saved_speed, only when given",
       re.search(r"elif a\.saved_speed is not None:[^\n]*\n\s*winini = ini_set\(winini, \"RdcUsbWheel\", \"RdcUsbMouseSpeed\", "
                 r"str\(int\(a\.saved_speed\)\)\)", body) is not None)
    ok("sc_win3 takes the key out for --saved-speed none",
       re.search(r"if a\.saved_speed == \"none\":[^\n]*\n\s*winini = ini_del\(winini, \"RdcUsbWheel\", \"RdcUsbMouseSpeed\"\)", body)
       is not None)
    ok("sc_win3 reads the log's verdict after Windows, with the helper's presence",
       "speed_key_checks(ck, ob, None if a.saved_speed == \"none\" else int(a.saved_speed), g.log()[log_win:], not (a.no_helper or a.stock_mouse))" in body
       and "log_win = len(g.log())" in body and body.index("log_win = len(g.log())") < body.index("g.type(None, a.wincmd"))
    ok("ini_del takes the key out, case not minded, other keys kept",
       m.ini_del("[RdcUsbWheel]\r\nRdcUsbWheelLines=3\r\nrdcusbmousespeed=50\r\n", "RdcUsbWheel", "RdcUsbMouseSpeed")
       .replace("\r\n", "\n") == "[RdcUsbWheel]\nRdcUsbWheelLines=3\n")
    ini = "[windows]\r\nload=rdcuwhl.exe\r\n[RdcUsbWheel]\r\nRdcUsbWheelLines=3\r\n"
    w = m.ini_set(ini, "RdcUsbWheel", "RdcUsbMouseSpeed", "200").replace("\r\n", "\n")
    ok("ini_set adds the key at the section's end", "RdcUsbWheelLines=3\nRdcUsbMouseSpeed=200\n" in w)
    w2 = m.ini_set("[RdcUsbWheel]\r\nrdcusbmousespeed=50\r\n", "RdcUsbWheel", "RdcUsbMouseSpeed", "200").replace("\r\n", "\n")
    ok("ini_set replaces a key already there", w2.count("=") == 1 and "200" in w2 and "=50" not in w2)
    ok("ini_set adds the section where none", "[RdcUsbWheel]\nRdcUsbMouseSpeed=400" in
       m.ini_set("[windows]\r\n", "RdcUsbWheel", "RdcUsbMouseSpeed", "400").replace("\r\n", "\n"))
    # the verdict
    noise = "dos: hid: keyboard\nshell: the interface on INT 2Fh: multiplex id D5h\n"
    ok("200, helper, the line once: pass", verdict(m, 200, noise + LINE % 200 + "\n"))
    ok("200, the line twice: fail", not verdict(m, 200, noise + (LINE % 200 + "\n") * 2))
    ok("200, no line: fail", not verdict(m, 200, noise))
    ok("200, the line with another value: fail", not verdict(m, 200, noise + LINE % 100 + "\n"))
    ok("25 and 400, the edges of the range, are sent (25 logged as 24: the driver keeps N / 2)",
       verdict(m, 25, LINE % 24 + "\n") and verdict(m, 400, LINE % 400 + "\n"))
    ok("399 logged as 398: pass", verdict(m, 399, noise + LINE % 398 + "\n"))
    ok("399 logged unrounded as 399: fail", not verdict(m, 399, noise + LINE % 399 + "\n"))
    ok("24 and 401 are outside: nothing may be said", verdict(m, 24, noise) and verdict(m, 401, noise))
    ok("500, no line: pass", verdict(m, 500, noise))
    ok("500, a line: fail", not verdict(m, 500, noise + LINE % 500 + "\n"))
    ok("no helper, no line: pass", verdict(m, 200, noise, helper=False))
    ok("no helper, a line: fail", not verdict(m, 200, noise + LINE % 200 + "\n", helper=False))
    ok("no key (none), no line: pass", verdict(m, None, noise))
    ok("no key (none), a line: fail", not verdict(m, None, noise + LINE % 200 + "\n"))
    ok("200, the line with words after it: fail", not verdict(m, 200, noise + LINE % 200 + " junk\n"))
    ok("200, the line and a malformed second marker: fail", not verdict(m, 200, noise + LINE % 200 + "\n" + LINE % 200 + " extra\n"))
    ok("500, a marker with no number: fail", not verdict(m, 500, noise + "dos: interface: the pointer speed set to\n"))
    scale_checks(m, text, ok)
    step_checks(m, ok)
    help_one = " ".join(help_text.split())
    ok("--help no longer limits the speeds to those dividing 800", "divides 800" not in help_one)
    return out


def altered(text):
    """(name, source with one change) - each must fail run_checks"""
    return [
        ("the option dropped from the parser", text.replace('ap.add_argument("--saved-speed"', 'ap.add_argument("--saved-speedx"', 1)),
        ("the saved-speed conflict exits successfully",
         text.replace('ap.error("--saved-speed: the driver loaded with no /SPEED switch, so that only the helper sets the speed")',
                      'ap.exit(0)', 1)),
        ("the saved speed refused with any driver switch",
         text.replace('if re.search(r"[/-]SPEED", (a.switches or "").upper()):', 'if a.switches:', 1)),
        ("the saved speed restricted to divisors of 800",
         text.replace('        if re.search(r"[/-]SPEED",',
                      '        if (a.saved_speed != "none" and 25 <= int(a.saved_speed) <= 400\r\n'
                      '                and 800 % (int(a.saved_speed) // 2 * 2) != 0):\r\n'
                      '            ap.error("the rounded speed must divide 800")\r\n'
                      '        if re.search(r"[/-]SPEED",', 1)),
        ("the key written to the wrong section", text.replace('ini_set(winini, "RdcUsbWheel", "RdcUsbMouseSpeed"',
                                                              'ini_set(winini, "windows", "RdcUsbMouseSpeed"', 1)),
        ("the key written always", text.replace("elif a.saved_speed is not None:     # the helper",
                                                "elif True:     # the helper", 1)),
        ("the key not taken out for none", text.replace('winini = ini_del(winini, "RdcUsbWheel", "RdcUsbMouseSpeed")',
                                                        'winini = winini', 1)),
        ("the log read from the boot on", text.replace("g.log()[log_win:],", "g.log(),", 1)),
        ("the verdict reads no line as a pass", text.replace("said == [str(shown)]", "said in ([str(shown)], [])", 1)),
        ("the verdict takes two lines", text.replace("said == [str(shown)] and len(re.findall(SPEED_ANY, log)) == 1", "set(said) == {str(shown)}", 1)),
        ("the driver's rounding left out", text.replace("shown = saved // 2 * 2", "shown = saved", 1)),
        ("the range's low edge moved", text.replace("SPEED_LOW, SPEED_HIGH = 25, 400", "SPEED_LOW, SPEED_HIGH = 26, 400", 1)),
        ("the range's high edge moved", text.replace("SPEED_LOW, SPEED_HIGH = 25, 400", "SPEED_LOW, SPEED_HIGH = 25, 500", 1)),
        ("the log line's words changed", text.replace('the pointer speed set to (', 'the pointer speed is (', 1)),
        ("the helper's absence not told", text.replace("not (a.no_helper or a.stock_mouse))", "True)", 1)),
        ("the verdict never asked", text.replace("speed_key_checks(ck, ob, None if", "(lambda *x: 0)(ck, ob, None if", 1)),
        ("the driver's division taken as a floor", text.replace("q = abs(x) // 100 * (1 if x >= 0 else -1)", "q = x // 100", 1)),
        ("the driver's remainder not followed", text.replace("return q, x - q * 100", "return q, 0", 1)),
        ("a move's lag not carried to the next", text.replace("self.lag = [0 if edge[k] else got[k] - want[k] for k in (0, 1)]",
                                                              "self.lag = [0, 0]", 1)),
        ("a lag carried past the screen's edge", text.replace("self.lag = [0 if edge[k] else got[k] - want[k] for k in (0, 1)]",
                                                              "self.lag = [got[k] - want[k] for k in (0, 1)]", 1)),
        ("Guest.move not sending the events given", text.replace("(steps if isinstance(steps, list) else [(dx, dy)] * steps)",
                                                                 "([(dx, dy)] * 8)", 1)),
        ("run_steps not passing the events", text.replace("g.move(st[2], st[3], *st[4:5])", "g.move(st[2], st[3])", 1)),
        ("the USB moves sent unscaled", text.replace("st = st[:4] + [scaled.events(st[2], st[3])]", "st = st[:4]", 1)),
        ("every mouse's moves scaled", text.replace('if st[0] == "mouse" and st[1] == name:',
                                                    'if st[0] == "mouse":', 1)),
        ("no mouse's moves selected", text.replace('if st[0] == "mouse" and st[1] == name:', 'if False:', 1)),
        ("sc_win3 scales the PS/2 mouse's moves", text.replace("return speed_steps(steps, scaled, M)",
                                                              "return speed_steps(steps, scaled, P)", 1)),
        ("events of counts above 127", text.replace("// (self.HID_MAX - 27)))", "// (self.HID_MAX * 4)))", 1)),
        ("the nearest count not looked for", text.replace("for v in range(c - 2, c + 3):", "for v in range(c, c + 1):", 1)),
    ]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", default="")
    a = ap.parse_args()
    text = open(SRC, encoding="utf-8", newline="").read()
    fails = 0
    res = run_checks(SRC, text)
    for what, p in res:
        print("%s  %s" % ("PASS" if p else "FAIL", what))
        fails += not p
    work = a.work or tempfile.mkdtemp(prefix="savedspeed-")
    os.makedirs(work, exist_ok=True)
    bad = 0
    for i, (name, alt) in enumerate(altered(text)):
        if alt == text:
            print("ALTERED COPY NOT MADE: %s" % name)
            bad += 1
            continue
        p = os.path.join(work, "alt%d.py" % i)
        with open(p, "w", encoding="utf-8", newline="") as f:
            f.write(alt)
        try:
            r = run_checks(p, alt)
            refused = not all(x for _, x in r)
        except Exception as e:      # an altered copy that does not even run is refused too
            refused = True
        print("%s  altered copy: %s" % ("refused" if refused else "NOT REFUSED", name))
        bad += not refused
    print("savedspeedtest: %d checks, %d failures" % (len(res), fails))
    print("savedspeedtest: %d altered copies, %s" % (len(altered(text)), "each refused" if not bad else "%d not refused" % bad))
    return 1 if fails or bad else 0


if __name__ == "__main__":
    sys.exit(main())
