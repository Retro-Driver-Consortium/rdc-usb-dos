"""input-held and input-held-refused of enhancedrun.py: the right mouse button of the USB mouse held
while the pointer changes owner, between Windows and a full-screen DOS box, each way.

WINCALL.EXE B tells of the button as Windows has it, twice a second and at each change. MREAD.COM
asks INT 33h in the DOS box at each step. The pointer's owner is looked at with each report of the
mouse, so each change is followed by a small motion, but for the last: there the box has to have
forgotten the button by itself, with no report of the USB mouse or the USB keyboard on the way: the keys are the PS/2 keyboard's. The log is judged from Windows' start to its end, with no part between
two steps left out, and each change that a callback gave is held to its step. A step ends when Windows' state has
settled, a minute at most. A change in the few milliseconds between the end of one step and what is done
in the next is taken for the next one's: the rig cannot tell the two apart.
The log is looked at right before the Tab of each Alt+Tab: a change given between that and the moment the
pointer changes owner, a few milliseconds for the look and what Windows takes to act on the key, is taken for the switch's.
The same look is made right before each change of the real button. The driver writes its line as the callback has
returned: one given so shortly before a look that its line is not there yet is taken for a later one.
A mark of the program in the log that other lines broke apart is put together, or fails the reading; readrun.py's
broken() says which three breaks in one mark can hide it, as they can hide that the button was given anew.
Windows' state is looked at each 55 ms. A change that comes and goes between two looks shows in the
callbacks alone, and one that no callback gave may be missed.
The two owners are told apart by the size of the screen, so Windows has to run at 640 by 480, as the
rig's disks do; another size fails a check of its own.
Both need the --test-hold images, which tell each change of the buttons that a callback gives
Windows. In input-held-refused (hold 9, src/vxd/rdcuvexe.h) each release owed to
Windows is refused its switch to protected mode three times, and the pointer changes owner as the first callback with
the button has come back to the driver, which has not ended its call of it yet (src/win386/rdcuvinb.c), so that its
release is owed as that call ends. That the change is made there is so by the image's source; the log shows that
no program of Windows ran on between the callback's return and the change, and no more. The
driver has one release owed at a time, a flag (rdcuvmou.c), so the lines of an attempt need no number: those
between one press and its release are that release's.

Each function that needs enhancedrun.py's own helpers takes that module as E."""

import re
import time
from unittest.mock import Mock, patch

import enhprobe as P
import readrun as R

READINGS = {"input-held": "", "input-held-refused": ""}
HOLDS = {"input-held": P.PROBE, "input-held-refused": 9}
PROGRAMS = dict.fromkeys(READINGS, {"MREAD.COM": "m33read.asm", "WINCALL.EXE": None})
REFUSED, OWNER = "RDCU TEST HOLD 9 REFUSED", "RDCU TEST HOLD 9 OWNER"
ELIGIBLE = "RDCU TEST HOLD 9 ELIGIBLE"          # the input event finds a release waiting, the later signal
REFUSALS = 3
SWITCHES, PRESSES = 6, 6                # Alt+Tab, and the changes of the real button
EARLY = "no change of the button was given between the begin of a step and its Tab or its change of the real button"
BOX_STEPS = 5
BOX_BUTTONS = [0, 2, 0, 2, 0, 0]        # INT 33h's bit 1 is the right button; the first is after its reset
SETTLE = 5                              # seconds for each step, and half a second more up to WAITS times
WAITS = 110
ROWS = "INT 33h in the DOS box has the button held into it and pressed there, and none that was let go elsewhere"
BEFORE, AFTER = "before the steps", "after the steps"

# What is done, and Windows' state of the button when it has settled. In input-held-refused the first
# press is followed by the release owed from inside its callback, and the next motion gives the button back.
STEPS = (("nothing pressed", 0), ("pressed in Windows", 1), ("moved in Windows", 1), ("held into the DOS box", 0),
         ("let go in the DOS box", 0), ("pressed in the DOS box", 0), ("held into Windows", 1),
         ("let go in Windows", 0), ("back in the DOS box", 0), ("pressed in Windows again", 1), ("let go again", 0))
RELEASES = {"input-held": (), "input-held-refused": ("pressed in Windows", "held into the DOS box")}


def expected(reading):
    return [(name, 0 if reading == "input-held-refused" and name == "pressed in Windows" else state) for name, state in STEPS]


def guest_files(E):
    lines = ["@ECHO OFF", r"C:\RDCU\MARKS.COM", r"C:\RDCU\MREAD.COM RF"]
    for step in range(1, BOX_STEPS + 1):
        lines += [r"C:\RDCU\MARK%d.COM" % step, "PAUSE", r"C:\RDCU\MREAD.COM F"]
    lines += [r"C:\RDCU\MARKD.COM", "EXIT", ""]
    return {"/RDCU/LEG.BAT": "\r\n".join(lines).encode("ascii"), "/RDCU/M33.TXT": b"",
            "/RDCU/MARKS.COM": E.e9_program("LEG START"), "/RDCU/MARKD.COM": E.e9_program("LEG DONE"),
            **{"/RDCU/MARK%d.COM" % step: E.e9_program("LEG POINTER %d" % step) for step in range(1, BOX_STEPS + 1)}}


def states(text):
    return [int(state) for state in re.findall(r"^LEG RIGHT ([01])\r?$", text, re.M)]


def settled(reading, name, text):
    """Whether the step has come to its end: two reports of its state, after its refusals and the release made then."""
    text = R.mended(text)
    return states(text)[-2:] == [dict(expected(reading))[name]] * 2 and (
        name not in RELEASES[reading] or text.count(ELIGIBLE) >= REFUSALS and
        P.say("BUTTONS", 0, 2) in text[text.rfind(ELIGIBLE):].replace("\r", ""))


def led(parts):
    """Whether each change of Windows' state follows a callback that gave it in the same step: a step ends
    only once Windows shows what its callbacks gave. The driver writes its line as the callback has
    returned, before any program of Windows runs on."""
    now = 0
    for text in parts:
        given = []
        for state, edge in re.findall(r"^(?:LEG RIGHT ([01])|RDCU PROBE BUTTONS ([0-9A-F]{8}) [0-9A-F]{8})\r?$", text, re.M):
            if edge:
                given.append(int(edge, 16) >> 1 & 1)
            elif int(state) != now:
                now = int(state)
                if now not in given:
                    return False
                given = given[given.index(now) + 1:]
    return True


def held_verdict(reading, parts, m33):
    """parts: the log from Windows' start to its end, cut into the steps by their names, BEFORE and
    AFTER. A step's state is that of its last two lines, and the states of the whole log, one after
    the other, change only where they are to."""
    wanted, checks = expected(reading), {}
    parts = {name: R.mended(text) for name, text in parts.items()}
    whole = list(parts) == [BEFORE, *(name for name, _ in wanted), AFTER]
    for name, state in wanted:
        checks["Windows' button, %s: %s" % (name, "down" if state else "up")] = states(parts.get(name, ""))[-2:] == [state] * 2
    changes = []
    for state in states("".join(parts.values())):
        if changes[-1:] != [state]:
            changes.append(state)
    course, seen = [], []
    for name, state in wanted:
        pulse = name in RELEASES[reading] and name == "pressed in Windows"
        for now in ([1, 0] if pulse else [state]):
            if course[-1:] != [now]:
                course.append(now)
        if seen[-1:] != [state]:
            seen.append(state)
    # The press released from inside its own callback may be too short for the program's looks: then the callbacks alone tell of it.
    checks["it changed at no other time"] = whole and changes == (
        course if 1 in states(parts["pressed in Windows"]) else seen) and "LEG RIGHT AGAIN" not in "".join(parts.values())
    # A line that is not whole is an edge that fits nowhere.
    gave = lambda text: [figures if len(figures) == 2 else [-1, -1] for name, figures in P.events(text) if name == "BUTTONS"]
    edges, in_step, was = gave("".join(parts.values())), gave(parts.get(BEFORE, "") + parts.get(AFTER, "")) == [], 0
    for name, state in wanted:
        pulse = name in RELEASES[reading] and name == "pressed in Windows"
        in_step &= gave(parts.get(name, "")) == ([[2, 0], [0, 2]] if pulse else [[2 * state, 2 * was]] if state != was else [])
        was = state
    states_given = [0] + [now for now, _ in edges]
    checks["the callbacks gave Windows each change of the button once, in its step, and no other"] = whole and in_step and (
        [now for now, _ in edges] == [2 * state for state in course[1:]] and [was for _, was in edges] == states_given[:-1])
    checks["Windows' button changed only after a callback had given the change"] = whole and led(parts.values())
    rows = [int(row[0], 16) & 7 for row in re.findall(
        r"M33 B=([0-9A-F]{4}) X=([0-9A-F]{4}) Y=([0-9A-F]{4}) MX=([0-9A-F]{4}) MY=([0-9A-F]{4})", (m33 or b"").decode("ascii", "replace"))]
    checks[ROWS] = rows == BOX_BUTTONS
    log = "".join(parts.values())
    for name in RELEASES[reading]:
        text = parts.get(name, "")
        # Each refusal is followed by a later eligibility signal, and only then by the next attempt.
        # In the first step the release is owed only from the change of owner on.
        owed = text[max(text.find(OWNER), 0):] if name == "pressed in Windows" else text
        attempts, all_there = (re.findall("%s|%s" % (REFUSED, ELIGIBLE), there) for there in (owed, text))
        after = text[text.rfind(ELIGIBLE):] if ELIGIBLE in text else ""
        checks["%s: the release was refused three times, each time tried again at a later signal, then made" % name] = (
            attempts == all_there == [REFUSED, ELIGIBLE] * REFUSALS and states(after)[-1:] == [0] and
            [figures for event, figures in P.events(after) if event == "BUTTONS"] == [[0, 2]])
    if reading == "input-held-refused":
        checks["no release was refused or tried again at any other time"] = whole and (
            log.count(REFUSED) == log.count(ELIGIBLE) == REFUSALS * len(RELEASES[reading]))
        # A line of a program between the two would show that Windows had run on, the driver's call over.
        checks["the pointer changed owner inside the driver's call of the callback, once"] = log.count(OWNER) == 1 and bool(re.search(
            r"^RDCU PROBE BUTTONS 00000002 00000000\r?\n(?:(?!LEG|%s).*\n)*?%s\r?\n(?:.*\n)*?%s" % (REFUSED, OWNER, REFUSED),
            parts.get("pressed in Windows", ""), re.M))
    return checks


def read(E, g, usb):
    if not g.boot(timeout=90):
        return
    if not g.cmd(usb, "ECHO USB.KEYS.1", ["USB.KEYS.1"], "USB keyboard in DOS before Windows", usb=True):
        return
    if g.a.reading in HOLDS:
        g.type(None, "C:\\RDCU\\HOLD.COM\n")
        time.sleep(1)
    mark = len(g.log())
    g.type(None, "CLS\n")
    time.sleep(1)
    g.type(None, "C:\\WINDOWS\\WIN /3\n")
    if not g.wait_log(R.HO_GIVE, 1, 120):
        g.ck["stopped DOS USB"] = False
        return
    E.wait_windows(g, mark)
    g.ck["USB running in Windows"] = g.wait_log("USB controller started", 1, 60)
    g.ck["QEMU sends motion to the USB mouse"] = g.choose(E.QEMU_USB_MOUSE)
    g.ck["Windows' desktop is 640 by 480, by which it is told from the DOS box"] = E.windowed(g, "held-desktop")
    P.run(g, r"C:\RDCU\WINCALL.EXE B")
    g.ck["the program that tells of the button ran"] = g.wait_log("LEG RIGHT 0", 1, 60)
    P.run(g, r"C:\RDCU\LEG.BAT")
    g.ck["the DOS box ran"] = g.wait_log("LEG POINTER 1", 1, 120)
    if not (g.ck["the program that tells of the button ran"] and g.ck["the DOS box ran"]):
        E.screen(g, "held-not-begun")
        return
    time.sleep(3)
    g.parts, asked = {}, [0]

    at, early = [mark], []

    def look_early():
        """Whether the button changed for Windows since the step began; inside a mark that a program is writing too."""
        for _ in range(200):                    # a line still being written is waited for
            text = g.log()[at[0]:]
            if not text or text.endswith("\n"):
                break
            time.sleep(0.005)
        else:
            g.ob["to be looked at"] = "a line of the log was not ended within a second, so that what it says of the button was not known in time"
        early.append(bool(text and not text.endswith("\n") or re.search("RDCU PROBE BUTTONS|%s|%s|%s" % (REFUSED, ELIGIBLE, OWNER), text)))

    def switch(to_box, keyboard=usb):
        E.tap_with(g, keyboard, "alt", "tab", before=look_early)
        there = g.ck["Alt+Tab %d goes to %s" % (len(g.parts), "the DOS box" if to_box else "Windows")] = (
            any(E.windowed(g, "held-%d" % len(g.parts)) is not to_box for _ in range(5)))       # five looks, one after the other
        if not there and "to be looked at" not in g.ob:
            g.ob["to be looked at"] = ("the pointer's owner was not seen to change: a fault, unless Alt+Tab took longer than "
                                       "the three seconds and the five looks at the screen that the rig gives it")

    def ask(keyboard=usb):
        """INT 33h asked in the DOS box, a second after what was done last, for the mouse's report to be read."""
        time.sleep(1)
        asked[0] += 1
        g.press(keyboard, "spc")
        # The mark that follows MREAD.COM's row: without it the row may be of a later moment.
        g.ck["the DOS box asked INT 33h, time %d, before the next step" % asked[0]] = g.wait_log(
            "LEG POINTER %d" % (asked[0] + 1) if asked[0] < BOX_STEPS else "LEG DONE", 1, 60)

    def nudge():
        g.hmp("mouse_move 2 0")
        time.sleep(0.5)

    def into_box():
        switch(True)
        nudge()
        ask()

    def press(down):
        look_early()
        g.button("right", down)

    def box_button(down):
        press(down)
        ask()

    def into_windows():
        switch(False)
        nudge()

    def last_look():
        switch(True, None)
        ask(None)

    def again():
        into_windows()
        press(True)

    acts = (lambda: None, lambda: press(True), nudge, into_box, lambda: box_button(False), lambda: box_button(True), into_windows,
            lambda: press(False), last_look, again, lambda: press(False))
    switch(False)
    assert len(acts) == len(STEPS)

    def cut():
        """The log's whole lines since the last cut."""
        for _ in range(20):                     # not inside a mark that is still being written
            text = g.log()[at[0]:]
            text = text[:text.rfind("\n") + 1]
            if not R.broken(text):
                break
            time.sleep(0.05)
        return text

    def keep(name):
        g.parts[name] = cut()
        at[0] += len(g.parts[name])

    keep(BEFORE)
    for (name, _), act in zip(STEPS, acts):
        act()
        time.sleep(SETTLE)
        for _ in range(WAITS):
            if settled(g.a.reading, name, cut()):
                break
            time.sleep(0.5)
        keep(name)
    switch(True)                                # the box ends here, and gives the screen back
    ask()
    time.sleep(3)
    E.screen(g, "held-end")
    log = g.log()[mark:]
    g.ck["no failure logged inside Windows"] = not re.search(r"cut off|did not start|ran out|served late", log)
    g.ck[EARLY] = early == [False] * (SWITCHES + PRESSES)
    g.ck["the DOS box finished"] = "LEG DONE" in R.mended(log)
    exit_mark = len(g.log())
    g.press(usb, "alt", "f4")
    time.sleep(3)
    E.screen(g, "held-exit")
    g.press(usb, "ret")
    g.ck["returned to DOS"] = bool(E.wait_prompt(g, R.HO_TAKE, exit_mark))
    P.note_exit(g)
    g.ck["USB stopped cleanly"] = "USB stopped" in g.log()[exit_mark:]
    g.ck["DOS controller restarted"] = g.wait_log(E.RESTART, 1, 40)
    keep(AFTER)
    g.ending()


def compare(E, g):
    import hostrun as H
    m33 = H.get_file(g.disk, "/RDCU/M33.TXT")
    g.ob["M33.TXT"] = m33.decode("ascii", "replace") if m33 is not None else None
    parts = getattr(g, "parts", {})
    g.ob["the button in Windows by step"] = {name: states(text) for name, text in parts.items()}
    checks = held_verdict(g.a.reading, parts, m33)
    for text in parts.values():
        P.note_torn(g, text)
    g.ck.update(checks)
    if not checks[ROWS] and "to be looked at" not in g.ob:       # a switch that was not seen comes first
        g.ob["to be looked at"] = ("a row of INT 33h in the DOS box is another than the step's: a fault, unless the mouse's report "
                                   "took more than the second that the rig gives it before it asks")


def good_parts(reading):
    parts, was = {BEFORE: "LEG RIGHT 0\r\n"}, 0
    for name, state in expected(reading):
        parts[name] = (P.say("BUTTONS", 2 * state, 2 * was) if state != was else "") + "LEG RIGHT %d\r\n" % state * 5
        was = state
    if reading == "input-held-refused":
        refused = (REFUSED + "\n" + ELIGIBLE + "\n") * REFUSALS + P.say("BUTTONS", 0, 2)
        parts["pressed in Windows"] = (P.say("BUTTONS", 2, 0) + OWNER + "\n" + refused + "LEG RIGHT 1\r\n" + "LEG RIGHT 0\r\n" * 5)
        parts["held into the DOS box"] = "LEG RIGHT 1\r\n" + refused + "LEG RIGHT 0\r\n" * 5
    parts[AFTER] = "LEG RIGHT 0\r\n" * 9
    return parts


def selfcheck(E):
    m33 = lambda buttons: b"M33 RESET AX=FFFF BX=0003\r\n" + b"".join(
        b"M33 B=%04X X=0140 Y=0064 MX=0002 MY=0000\r\n" % button for button in buttons)
    good = m33(BOX_BUTTONS)
    only = P.only
    for reading in READINGS:
        parts = good_parts(reading)
        checks = held_verdict(reading, parts, good)
        only(checks)
        button = lambda name: next(check for check in checks if check.startswith("Windows' button, %s:" % name))
        led_by = "Windows' button changed only after a callback had given the change"
        steady, box = "it changed at no other time", next(check for check in checks if check.startswith("INT 33h"))
        # A button stuck down in Windows as the DOS box takes the pointer, to the end of the step or longer.
        stuck = {**parts, "let go in the DOS box": "LEG RIGHT 1\r\n" * 5}
        only(held_verdict(reading, stuck, good), button("let go in the DOS box"), steady, led_by)
        torn = {name: text.replace("LEG RIGHT 0\r\n" + P.say("BUTTONS", 2, 0), "LEG RIG" + P.say("BUTTONS", 2, 0) + "HT 0\r\n") for name, text in {
            **parts, "pressed in Windows": "LEG RIGHT 0\r\n" + parts["pressed in Windows"]}.items()}
        assert "LEG RIGRDCU" in torn["pressed in Windows"]
        only(held_verdict(reading, torn, good))
        for cut_short in ("RDCU PROBE BUTTONS 00000002\n", P.say("BUTTONS", 2, 0, 0)):
            only(held_verdict(reading, {**parts, AFTER: parts[AFTER] + cut_short}, good),
                 "the callbacks gave Windows each change of the button once, in its step, and no other")
        lost = {**parts, "held into Windows": "LEG RIGHT 0\r\n" * 5}
        given = "the callbacks gave Windows each change of the button once, in its step, and no other"
        only(held_verdict(reading, lost, good), button("held into Windows"), steady, given)
        # An extra release and press between two looks of the program.
        extra = {**parts, "held into Windows": parts["held into Windows"] + P.say("BUTTONS", 0, 2) + P.say("BUTTONS", 2, 0)}
        only(held_verdict(reading, extra, good), given)
        # The same pair as the pointer goes to its first or its last owner, outside every step.
        for name in (BEFORE, AFTER):
            only(held_verdict(reading, {**parts, name: parts[name] + P.say("BUTTONS", 2, 0) + P.say("BUTTONS", 0, 2)}, good), given)
            only(held_verdict(reading, {**parts, name: parts[name] + "LEG RIGHT 1\r\nLEG RIGHT 0\r\n"}, good), steady, led_by)
        only(held_verdict(reading, {**parts, "nothing pressed": ""}, good), button("nothing pressed"))
        only(held_verdict(reading, {**parts, "let go again": P.say("BUTTONS", 0, 2) + "LEG RIGHT 0\r\nLEG RIGHT 1\r\n" + "LEG RIGHT 0\r\n" * 3}, good), steady, led_by)
        # A callback's change that came in the step before, with Windows' states as they should be.
        edge = P.say("BUTTONS", 2, 0)
        early = {**parts, "pressed in the DOS box": parts["pressed in the DOS box"] + edge,
                 "held into Windows": parts["held into Windows"].replace(edge, "")}
        only(held_verdict(reading, early, good), given, led_by)
        again = {**parts, "held into Windows": P.say("BUTTONS", 2, 0) + "LEG RIGHT 1\r\nLEG RIGHT AGAIN\r\n" + "LEG RIGHT 1\r\n" * 3}
        only(held_verdict(reading, again, good), steady)
        for gone in (BEFORE, "held into Windows", AFTER):
            assert not held_verdict(reading, {name: parts[name] for name in parts if name != gone}, good)[steady]
        for name, _ in STEPS:
            assert settled(reading, name, parts[name]) and not settled(reading, name, "LEG RIGHT 0\r\nLEG RIGHT 1\r\n")
        for wrong in ([0, 2, 0, 2, 2, 0], [0, 0, 0, 2, 0, 0], [0, 2, 2, 2, 0, 0], [0, 2, 0, 2, 0, 2], [0, 2, 0, 2, 0], []):
            only(held_verdict(reading, parts, m33(wrong)), box)
        only(held_verdict(reading, parts, None), box)
    parts, checks = good_parts("input-held-refused"), held_verdict("input-held-refused", good_parts("input-held-refused"), good)
    refused = [check for check in checks if "was refused three times" in check]
    owner = next(check for check in checks if "of the callback, once" in check)
    elsewhere = next(check for check in checks if "at any other time" in check)
    short = {**parts, "pressed in Windows": parts["pressed in Windows"].replace("LEG RIGHT 1\r\n", "")}      # not seen by the program
    only(held_verdict("input-held-refused", short, good))
    given = "the callbacks gave Windows each change of the button once, in its step, and no other"
    assert not held_verdict("input-held-refused", {**short, "pressed in Windows": short["pressed in Windows"].replace(
        P.say("BUTTONS", 2, 0), "")}, good)[given]
    # Windows has the button up while its release is still refused, and up it stays.
    soon = {**parts, "held into the DOS box": "LEG RIGHT 1\r\nLEG RIGHT 0\r\n" + parts["held into the DOS box"].replace("LEG RIGHT 1\r\n", "")}
    for first in (parts, short):        # and where the program had missed the first press and release too
        only(held_verdict("input-held-refused", {**soon, "pressed in Windows": first["pressed in Windows"]}, good),
             "Windows' button changed only after a callback had given the change")
    for name, check in zip(RELEASES["input-held-refused"], refused):
        only(held_verdict("input-held-refused", {**parts, name: parts[name].replace(REFUSED + "\n", "", 1)}, good), check, elsewhere)
        assert not settled("input-held-refused", name, parts[name].replace(ELIGIBLE + "\n", "", 1))     # the third is still to come
        assert not settled("input-held-refused", name, parts[name].replace(P.say("BUTTONS", 0, 2), ""))         # nor is it made
    first = parts["pressed in Windows"]
    for wrong in (first.replace(OWNER, "LEG RIGHT 1\n" + OWNER), first.replace(OWNER + "\n", "").replace(P.say("BUTTONS", 2, 0), OWNER + "\n" + P.say("BUTTONS", 2, 0))):
        only(held_verdict("input-held-refused", {**parts, "pressed in Windows": wrong}, good), owner)
    # One of the three refusals before the release was owed.
    pair, call = REFUSED + "\n" + ELIGIBLE + "\n", P.say("BUTTONS", 2, 0)
    only(held_verdict("input-held-refused", {**parts, "pressed in Windows": first.replace(pair, "", 1).replace(call, pair + call)}, good), refused[0])
    for name in (BEFORE, "back in the DOS box", AFTER):
        only(held_verdict("input-held-refused", {**parts, name: REFUSED + "\n" + ELIGIBLE + "\n" + parts[name]}, good), elsewhere)
    # Without the hold's lines, or with images that have none, the reading shows nothing of a refusal.
    loop = {name: text.replace(ELIGIBLE + "\n", "") + ELIGIBLE + "\n" + "LEG RIGHT 0\r\n" if REFUSED in text else text
            for name, text in parts.items()}            # tried again at once, with no signal in between
    only(held_verdict("input-held-refused", loop, good), *refused, elsewhere)
    plain = {name: text.replace(REFUSED + "\n", "").replace(ELIGIBLE + "\n", "").replace(OWNER + "\n", "") for name, text in parts.items()}
    only(held_verdict("input-held-refused", plain, good), *refused, owner, elsewhere)
    # The release never made: Windows keeps the button through the whole step.
    kept = {**parts, "held into the DOS box": (REFUSED + "\n" + ELIGIBLE + "\n") * 3 + "LEG RIGHT 1\r\n" * 5}
    assert not held_verdict("input-held-refused", kept, good)[refused[1]]

    for reading, line in (*((reading, "LEG DONE\r\nUSB stopped\r\n") for reading in READINGS), ("input-held", "LEG DONE\r\nUSB stopped\r\n" + P.say("BUTTONS", 0, 2))):
        guest = Mock(dir="run", ck={}, ob={}, **{"a.reading": reading})
        # It grows each time it is read.
        guest.log.side_effect = lambda: line * guest.log.call_count
        views = iter((True, True, False, True, False, True, False))
        with patch.object(time, "sleep"), patch.multiple(E, wait_windows=Mock(), screen=Mock(), tap_with=Mock(side_effect=lambda *_, before: before()),
                                                         windowed=Mock(side_effect=lambda g, name: next(views)), wait_prompt=Mock(return_value=True)):
            read(E, guest, "vga1")
            assert E.tap_with.call_count == SWITCHES
        only(guest.ck, *[EARLY] * ("BUTTONS" in line))
        assert list(guest.parts) == [BEFORE, *(name for name, _ in STEPS), AFTER]
        whole = line * guest.log.call_count
        assert whole.endswith("".join(guest.parts.values())) and all(guest.parts.values())      # nothing between two parts is lost
        assert [entry.args for entry in guest.button.call_args_list] == [("right", down) for down in (True, False) * 3]
        assert [entry.args for entry in guest.press.call_args_list].count(("vga1", "spc")) == BOX_STEPS - 1
        assert (None, "spc") in [entry.args for entry in guest.press.call_args_list]
        assert "C:\\RDCU\\HOLD.COM\n" in [entry.args[1] for entry in guest.type.call_args_list]
    files = guest_files(E)
    assert files["/RDCU/LEG.BAT"].count(b"MREAD.COM F") == BOX_STEPS and files["/RDCU/M33.TXT"] == b""
