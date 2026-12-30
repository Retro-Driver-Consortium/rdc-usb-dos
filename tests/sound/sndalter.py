#!/usr/bin/env python3
"""sndalter.py - altered copies of src/sound/rdcusndd.c that tests/sound/sndmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0035, section 6, step S5).
Each alteration undoes one rule of the pure parts of RDCUSND.DRV; the copy is
written into a folder of its own, sndmodel.c is built with it in place of
rdcusndd.c and run, and it must fail. Each alteration's text must occur exactly
once in rdcusndd.c.

    python sndalter.py --src rdcusndd.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy, {inc} its folder
and {exe} the program to build.
"""
import argparse
import os
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the last buffer done when only taken",
     "return more && (long)(taken - qend) >= 0;", "return (long)(taken - qend) >= 0;"),
    ("no buffer done before it is played",
     "return more && (long)(taken - qend) >= 0;", "return more && (long)(pos - qend) >= 0;"),
    ("a standing stream never ended",
     "return ++*idle >= SND_STALL_TICKS;", "return ++*idle >= 2 * SND_STALL_TICKS;"),
    ("a moving stream ended",
     "if (!owed || pos != *last) {", "if (!owed) {"),
    ("float at sixteen bits taken",
     "    if (tag == 3 && bits != 32) return 0;",
     "    if (0) return 0;"),
    ("thirty-two bits refused",
     "    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return 0;",
     "    if (bits != 8 && bits != 16 && bits != 24) return 0;"),
    ("a format that is not PCM or float taken",
     "    if (tag != 1 && tag != 3) return 0;",
     "    if (0) return 0;"),
    ("nine channels taken",
     "    if (!channels || channels > 8) return 0;",
     "    if (!channels || channels > 9) return 0;"),
    ("no channel taken",
     "    if (!channels || channels > 8) return 0;",
     "    if (channels > 8) return 0;"),
    ("a rate past 192 kHz taken",
     "    if (rate < 2000UL || rate > 192000UL) return 0;",
     "    if (rate < 2000UL) return 0;"),
    ("the alignment not held to one frame",
     "    if (align != channels * (bits / 8)) return 0;",
     "    if (!align) return 0;"),
    ("the ring's floor gone",
     "    if (size < 8192UL) size = 8192UL;",
     "    if (0) size = 8192UL;"),
    ("the ring's ceiling raised",
     "    if (size > 61440UL) size = 61440UL;",
     "    if (size > 65535UL) size = 65535UL;"),
    ("the ring cut to no whole frame",
     "    return size - size % align;",
     "    return size;"),
    ("a ring with no frame given the floor",
     "    if (!align) return 0;",
     "    if (!align) return 8192UL;"),
    ("samples counted as bytes",
     "        *value = bytes / align;\r\n        return SND_T_SAMPLES;",
     "        *value = bytes;\r\n        return SND_T_SAMPLES;"),
    ("milliseconds losing their part second",
     "        *value = frame / rate * 1000 + frame % rate * 1000 / rate;",
     "        *value = frame / rate * 1000 + frame % rate / rate * 1000;"),
    ("an unknown position answered as samples",
     "    *value = bytes;\r\n    return SND_T_BYTES;",
     "    *value = bytes;\r\n    return SND_T_SAMPLES;"),
    ("the running status not set",
     "        if (b0 < 0xF0) *status = b0;",
     "        if (b0 < 0xF0) *status = 0;"),
    ("a real-time byte clearing the running status",
     "        else if (b0 < 0xF8) *status = 0;",
     "        else if (b0 < 0xFF) *status = 0;"),
    ("a data byte with no status sent",
     "        if (!*status) return 0;",
     "        if (0) return 0;"),
    ("a data byte sent without its status",
     "        msg = (msg << 8) | *status;",
     "        msg = (msg << 8);"),
    ("All Sound Off and All Notes Off exchanged",
     "(unsigned long)(i & 1 ? 123UL : 120UL)",
     "(unsigned long)(i & 1 ? 120UL : 123UL)"),
    ("the silence's channels not paired",
     "    return 0xB0UL | (unsigned long)(i / 2) |",
     "    return 0xB0UL | (unsigned long)i |"),
    ("the device list not held to its buffer",
     "    if (n > room / 64) n = room / 64;",
     "    if (0) n = room / 64;"),
    ("a part device entry counted",
     "    unsigned long n = retlen / 64;",
     "    unsigned long n = (retlen + 63) / 64;"),
    ("a ring kept after a close refused for good, freed",
     "                if (l->ms(l->c) - t0 >= most) return SND_DETACHED;",
     "                if (l->ms(l->c) - t0 >= most) return SND_CLOSED;"),
    ("the ring not detached at the deadline",
     "            l->detach(l->c);",
     "            ;"),
    ("the deadline never reached",
     "        if (l->ms(l->c) - t0 >= most) {",
     "        if (l->ms(l->c) - t0 >= most * 2) {"),
    ("no close asked after the detach",
     "            while (!l->close(l->c))\r\n                if (l->ms(l->c) - t0 >= most) return SND_DETACHED;\r\n",
     "            return SND_DETACHED;\r\n"),
    ("the timer not kept out of a call",
     "    if (x->depth) return 0;\r\n    x->depth = 1;",
     "    x->depth = 1;"),
    ("the timer's try not marking the gate",
     "    x->depth = 1;\r\n    return 1;",
     "    return 1;"),
    ("a nested call not counted",
     "void snd_xact_begin(struct snd_xact *x)\r\n{\r\n    x->depth++;\r\n}",
     "void snd_xact_begin(struct snd_xact *x)\r\n{\r\n    x->depth = 1;\r\n}"),
    ("the gate never let go",
     "    if (x->depth > 0) x->depth--;",
     "    if (0) x->depth--;"),
    ("RDCU_E_BUSY not asked again",
     "    if (status == 0xFFFFUL || status == 5UL) return SND_AGAIN;",
     "    if (status == 0xFFFFUL) return SND_AGAIN;"),
    ("an undelivered call not asked again",
     "    if (status == 0xFFFFUL || status == 5UL) return SND_AGAIN;",
     "    if (status == 5UL) return SND_AGAIN;"),
    ("the synthesizer sent to its device id",
     "    return ctl == 1 ? 0xFF : id;",
     "    return id;"),
    ("a long message advanced past a refusal",
     "    return snd_result(status) == SND_TAKEN ? done + n : done;",
     "    return done + n;"),
    ("a busy message dropped",
     "        if (r == SND_TAKEN) continue;\r\n        if (r == SND_AGAIN) return SND_AGAIN;",
     "        if (r == SND_TAKEN) continue;\r\n        if (r == SND_AGAIN) return SND_FAILED;"),
    ("a full queue overwritten",
     "    if (q->n >= SND_MQN) return 0;",
     "    if (0) return 0;"),
    ("an ahead message not sent",
     "    while (q->ahead) {",
     "    while (0) {"),
    ("a header the timer answered still sent",
     "    return lh != 0 && done < len;",
     "    return done < len;"),
    ("bytes past a long message's length still sent",
     "    return lh != 0 && done < len;",
     "    return lh != 0;"),
    ("the ring filled while a RESET waits",
     "    return !preset;",
     "    return 1;"),
    ("a refusal for good keeping the controls owed",
     "    if (r == SND_FAILED) {\r\n        s->preset = 0;\r\n        s->pctl = 0;\r\n        return 1;",
     "    if (r == SND_FAILED) {\r\n        return 1;"),
    ("a refusal for good not ending the stream",
     "        s->pctl = 0;\r\n        return 1;\r\n    }\r\n    if (cmd == SND_CTL_RESET) {",
     "        s->pctl = 0;\r\n        return 0;\r\n    }\r\n    if (cmd == SND_CTL_RESET) {"),
    ("a busy RESET not owed",
     "        s->preset = (unsigned char)(r == SND_AGAIN);",
     "        s->preset = 0;"),
    ("a START taken not setting started",
     "        if (r == SND_TAKEN) s->started = 1;",
     "        ;"),
    ("a START taken still owed",
     "        s->pctl = (unsigned char)(r == SND_AGAIN ? SND_CTL_START : 0);",
     "        s->pctl = SND_CTL_START;"),
    ("a PAUSE taken leaving started",
     "        if (r == SND_TAKEN) s->started = 0;\r\n    }\r\n    return 0;",
     "        ;\r\n    }\r\n    return 0;"),
    ("a PAUSE taken still owed",
     "        s->pctl = (unsigned char)(r == SND_AGAIN ? SND_CTL_PAUSE : 0);",
     "        s->pctl = SND_CTL_PAUSE;"),
    ("a START wanted while a RESET is owed asked at once",
     "    if (s->preset) {\r\n        s->pctl = SND_CTL_START;\r\n        return 0;\r\n    }",
     "    if (0) {\r\n        s->pctl = SND_CTL_START;\r\n        return 0;\r\n    }"),
    ("a START wanted while a RESET is owed forgotten",
     "        s->pctl = SND_CTL_START;\r\n        return 0;\r\n    }\r\n    return SND_CTL_START;",
     "        return 0;\r\n    }\r\n    return SND_CTL_START;"),
    ("a START wanted of a running stream asked again",
     "    if (s->started) return 0;\r\n    if (s->preset) {",
     "    if (s->preset) {"),
    ("a PAUSE owed kept when a START is wanted",
     "    if (s->pctl == SND_CTL_PAUSE) s->pctl = 0;\r\n    if (s->started) return 0;",
     "    if (s->started) return 0;"),
    ("a pause not marking the stream paused",
     "    s->paused = 1;\r\n    if (s->started) return SND_CTL_PAUSE;",
     "    if (s->started) return SND_CTL_PAUSE;"),
    ("a pause of a stream not running keeping a START owed",
     "    if (s->pctl == SND_CTL_START) s->pctl = 0;\r\n    return 0;\r\n}\r\n\r\nint snd_w_op",
     "    return 0;\r\n}\r\n\r\nint snd_w_op"),
    ("a RESET asked leaving the controls owed",
     "        s->started = 0;\r\n        s->paused = 0;\r\n        s->pctl = 0;\r\n        cmd = SND_CTL_RESET;",
     "        s->started = 0;\r\n        s->paused = 0;\r\n        cmd = SND_CTL_RESET;"),
    ("a RESET asked leaving the stream paused",
     "        s->started = 0;\r\n        s->paused = 0;\r\n        s->pctl = 0;\r\n        cmd = SND_CTL_RESET;",
     "        s->started = 0;\r\n        s->pctl = 0;\r\n        cmd = SND_CTL_RESET;"),
    ("a RESET asked leaving the stream started",
     "        s->started = 0;\r\n        s->paused = 0;\r\n        s->pctl = 0;\r\n        cmd = SND_CTL_RESET;",
     "        s->paused = 0;\r\n        s->pctl = 0;\r\n        cmd = SND_CTL_RESET;"),
    ("a gone stream asked a control",
     "    } else if (*gone) {\r\n        return SND_NOCALL;",
     "    } else if (0) {\r\n        return SND_NOCALL;"),
    ("data starting a paused stream",
     "        if (!s->paused) cmd = w_want_start(s);",
     "        cmd = w_want_start(s);"),
    ("a restart of a stream not paused asking START",
     "    } else if (op == SND_OP_RESTART) {\r\n        if (s->paused) {",
     "    } else if (op == SND_OP_RESTART) {\r\n        if (1) {"),
    ("a restart leaving the stream paused",
     "            s->paused = 0;\r\n            cmd = w_want_start(s);\r\n        }",
     "            cmd = w_want_start(s);\r\n        }"),
    ("a recording start leaving the stream stopped",
     "        s->paused = 0;\r\n        cmd = w_want_start(s);\r\n    } else if (op == SND_OP_PAUSE",
     "        cmd = w_want_start(s);\r\n    } else if (op == SND_OP_PAUSE"),
    ("a stop not asking the engine to pause",
     "    } else if (op == SND_OP_PAUSE || op == SND_OP_STOP) {",
     "    } else if (op == SND_OP_PAUSE) {"),
    ("the answer not noted",
     "    if (w_answer(s, cmd, r)) *gone = 1;\r\n    return r;",
     "    return r;"),
    ("the answer's refusal for good not setting gone",
     "    if (w_answer(s, cmd, r)) *gone = 1;\r\n    return r;",
     "    w_answer(s, cmd, r);\r\n    return r;"),
    ("the timer asking a control while a RESET is owed",
     "        if (s->preset) return flags;            /* R1: nothing else while it is owed */",
     "        ;"),
    ("the timer not asking the owed RESET",
     "    if (s->preset) {\r\n        r = snd_result(send(c, SND_CTL_RESET));",
     "    if (0) {\r\n        r = snd_result(send(c, SND_CTL_RESET));"),
    ("the timer not telling a RESET was taken",
     "        if (r == SND_TAKEN) flags |= SND_TK_RESET;",
     "        ;"),
    ("the timer not asking the owed control",
     "    cmd = s->pctl;",
     "    cmd = 0;"),
    ("the timer not ending a stream refused for good",
     "        if (w_answer(s, cmd, r)) {\r\n            *gone = 1;\r\n            flags |= SND_TK_FAIL;",
     "        if (w_answer(s, cmd, r)) {\r\n            flags |= SND_TK_FAIL;"),
    ("the timer's RESET refused for good not ending the stream",
     "            *gone = 1;\r\n            return SND_TK_FAIL;",
     "            return SND_TK_FAIL;"),
    ("the timer serving a gone stream",
     "    if (*gone) {\r\n        s->preset = 0;\r\n        s->pctl = 0;\r\n        return 0;\r\n    }",
     "    if (0) {\r\n        return 0;\r\n    }"),
    ("a stream started with no data",
     "!s->preset && !s->pctl && qn)",
     "!s->preset && !s->pctl)"),
    ("a gone stream started of its own accord",
     "    if (!gone && !s->started && !s->paused",
     "    if (!s->started && !s->paused"),
    ("a stream started of its own accord while a RESET is owed",
     "!s->paused && !s->preset && !s->pctl && qn)",
     "!s->paused && !s->pctl && qn)"),
    ("a paused stream started of its own accord",
     "!s->started && !s->paused && !s->preset",
     "!s->started && !s->preset"),
    ("a stream with a control owed started of its own accord",
     "!s->preset && !s->pctl && qn)",
     "!s->preset && qn)"),
    ("a stopped recording taking data",
     "    return gone || (s->started && !s->paused);",
     "    return gone || s->started;"),
    ("a recording not running taking data",
     "    return gone || (s->started && !s->paused);",
     "    return gone || !s->paused;"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", required=True)
    altpar.add_arguments(ap)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("sndalter: no compile command")
    # a compile under WSL takes /mnt paths and its program runs through wsl
    wsl = os.path.basename(cmd[0]).lower() == "wsl"

    def wp(p):
        p = os.path.abspath(p).replace("\\", "/")
        if len(p) > 1 and p[1] == ":":
            return "/mnt/" + p[0].lower() + p[2:]
        return p

    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("sndalter: %d (%s): its text occurs %d times in %s"
                  % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcusndd.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "sndmodel" if wsl or os.name != "nt" else "sndmodel.exe")
        sub = (src, d, exe)
        if wsl:
            sub = tuple(wp(x) for x in sub)
        c = [x.replace("{src}", sub[0]).replace("{inc}", sub[1]).replace("{exe}", sub[2]) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("sndalter: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run((["wsl", sub[2]] if wsl else [exe]), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("sndalter: %d (%s): sndmodel passed the altered copy" % (n, what))
            return 1
        else:
            print("sndalter: %d (%s): failed as it must, %s"
                  % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, enumerate(ALTERATIONS, 1), altpar.jobs_from(a),
                             suite="sndalter", name=lambda item: item[1][0])
    if rcs is None:
        sys.exit(130)
    bad = sum(rcs)
    print("sndalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
