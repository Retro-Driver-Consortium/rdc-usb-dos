#!/usr/bin/env python3
"""bepalter.py - altered copies of src/sound/rdcubep.c that tests/sound/beepmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0035, section 6, step S6).
Each alteration undoes one rule of the pure parts of RDCUBEEP.DRV; the copy is
written into a folder of its own, beepmodel.c is built with it in place of
rdcubep.c and run, and it must fail. Each alteration's text must occur exactly
once in rdcubep.c.

    python bepalter.py --src rdcubep.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy, {inc} its folder
and {exe} the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the frequency in eighths of a hertz",
     "    unsigned long f = hz * 16;",
     "    unsigned long f = hz * 8;"),
    ("the nearer of the two notes not taken",
     "    if (n < 127 && f - ftab[n] > ftab[n + 1] - f) n++;",
     "    if (0) n++;"),
    ("the bend not stopped at a semitone",
     "    if (cents > 100) cents = 100;",
     "    if (cents > 200) cents = 200;"),
    ("each dot not halving the one before",
     "    for (k = 0; k < cdots; k++) d += (add /= 2);",
     "    for (k = 0; k < cdots; k++) d += add / 2;"),
    ("the note's part by the length",
     "    d = add = whole / length;",
     "    d = add = whole / (length + 1);"),
    ("staccato a third short",
     "    return mode == 1 ? d : mode == 2 ? d * 3 / 4 : d * 7 / 8;",
     "    return mode == 1 ? d : mode == 2 ? d * 2 / 3 : d * 7 / 8;"),
    ("the note a step high",
     "    return (unsigned char)(value ? value + 23 + pitch : 0);",
     "    return (unsigned char)(value ? value + 24 + pitch : 0);"),
    ("a velocity of zero",
     "    return (unsigned char)(vol / 2 ? vol / 2 : 1);",
     "    return (unsigned char)(vol / 2 ? vol / 2 : 0);"),
    ("the noise's periods not stepped",
     "    return source >= 4 ? 38 + (source - 4) : 42 + source * 2;",
     "    return source >= 4 ? 38 + (source - 4) : 42 + source;"),
    ("the sound's tick fifty ms",
     "    return (unsigned short)(duration > 1000 ? 55000U : duration * 55U);",
     "    return (unsigned short)(duration > 1000 ? 55000U : duration * 50U);"),
    ("a word that only starts like none taken as none",
     "&& !v[4]))",
     "))"),
    ("a third channel taken",
     "channels <= 2 &&",
     "channels <= 1 &&"),
    ("the block alignment not held to the frame",
     "           align == channels * (bits / 8);",
     "           align != 0;"),
    ("a sound whose device is gone not over",
     "    if (gone) return 1;",
     "    if (0) return 1;"),
    ("a sound over before all of it was sent",
     "    return sent >= len && (long)(pos - wr) >= 0;",
     "    return (long)(pos - wr) >= 0;"),
    ("a sound over before all of it was played",
     "    return sent >= len && (long)(pos - wr) >= 0;",
     "    return sent >= len;"),
    ("the counters' wrap taken as played",
     "    return sent >= len && (long)(pos - wr) >= 0;",
     "    return sent >= len && pos >= wr;"),
    ("the part block kept",
     "    return len - len % align;",
     "    return len;"),
    ("the chunk's pad byte not bounded",
     "    if (size == 0 || size > left || pad > left - size) return 0;",
     "    if (size == 0 || size > left) return 0;"),
    ("the busy refusal read as an answer",
     "    if (status != 0) return 0;",
     "    if (status != 0 && status != 0xFFFF) return 0;"),
    ("the call's status not looked at",
     "    if (status != 0) return 0;",
     "    if (0) return 0;"),
    ("any device taken for the synthesizer",
     "        if ((list[i + DEV_CAPS] & DEV_SYNTH) && !list[i + DEV_GONE]) return 1;",
     "        if (!list[i + DEV_GONE]) return 1;"),
    ("a device gone taken for the synthesizer",
     "        if ((list[i + DEV_CAPS] & DEV_SYNTH) && !list[i + DEV_GONE]) return 1;",
     "        if (list[i + DEV_CAPS] & DEV_SYNTH) return 1;"),
    ("an entry not whole read",
     "    for (i = 0; i + DEV_BYTES <= bytes; i += DEV_BYTES)",
     "    for (i = 0; i < bytes; i += DEV_BYTES)"),
    ("the ring given up at the deadline without its detach",
     "            l->detach(l->c);\r\n",
     ""),
    ("the ring freed after a close refused for good",
     "                if (l->ms(l->c) - t0 >= most) return BEP_DETACHED;",
     "                if (l->ms(l->c) - t0 >= most) return BEP_CLOSED;"),
    ("the ring detached at the first refusal",
     "        if (l->ms(l->c) - t0 >= most) {",
     "        if (1) {"),
    ("a busy start taken for its answer",
     "    while ((st = k->call(k->c)) == 0xFFFF)",
     "    while ((st = k->call(k->c)) == 0xFFFE)"),
    ("a channel left sounding at Disable",
     "static const unsigned char bep_chans[6] = { 0, 1, 2, 3, 9, 14 };",
     "static const unsigned char bep_chans[6] = { 0, 1, 2, 3, 9, 9 };"),
    ("All Sound Off not sent",
     "(i & 1 ? 123UL : 120UL)",
     "(i & 1 ? 123UL : 123UL)"),
    ("a busy silencing message not asked again",
     "        while (m->send(m->c, bep_quiet(i)) == 0xFFFF)",
     "        if (m->send(m->c, bep_quiet(i)) == 0xFFFF)"),
    ("a full queue dropping the new message, as before",
     "    if (n == q->h) {\r\n        q->h = q->t;\r\n        q->quiet = 1;\r\n        q->qi = 0;\r\n        n = (unsigned char)((q->t + 1) % BEP_QN);\r\n    }\r\n",
     "    if (n == q->h) return;\r\n"),
    ("a full queue owing no silence",
     "        q->quiet = 1;\r\n        q->qi = 0;\r\n        n = (unsigned char)",
     "        q->qi = 0;\r\n        n = (unsigned char)"),
    ("the queue sent before the silence owed",
     "    while (q->quiet) {",
     "    while (q->quiet && q->h == q->t) {"),
    ("a busy queued message dropped",
     "        if (send(c, q->m[q->h]) == 0xFFFF) return 0;",
     "        send(c, q->m[q->h]);"),
    ("a note started at the last entry's bend",
     "    out[n++] = bep_bend(ch, sound ? bend : 8192);",
     "    if (sound) out[n++] = bep_bend(ch, bend);"),
    ("an entry's bend not put back at its end",
     "    out[n++] = bep_bend(ch, 8192);\r\n    return n;\r\n}\r\n\r\nint bep_q_idle",
     "    return n;\r\n}\r\n\r\nint bep_q_idle"),
    ("the queue taken for idle while messages wait",
     "    return q->h == q->t && !q->quiet;",
     "    return !q->quiet;"),
    ("the queue done with its messages still waiting",
     "    return queues_empty && bep_q_idle(q);",
     "    return queues_empty;"),
    ("no close asked after the detach",
     "            while (!l->close(l->c))\r\n                if (l->ms(l->c) - t0 >= most) return BEP_DETACHED;\r\n",
     "            return BEP_DETACHED;\r\n"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("bepalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("bepalter: %d (%s): its text occurs %d times in %s"
                  % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcubep.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "beepmodel.exe" if os.name == "nt" else "beepmodel")
        c = [x.replace("{src}", src).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("bepalter: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("bepalter: %d (%s): beepmodel passed the altered copy" % (n, what))
            return 1
        else:
            print("bepalter: %d (%s): failed as it must, %s"
                  % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("bepalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
