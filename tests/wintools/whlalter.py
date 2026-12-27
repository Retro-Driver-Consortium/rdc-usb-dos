#!/usr/bin/env python3
"""whlalter.py - altered copies of src/wintools/rdcuwspd.h and rdcuwhl.c that tests/wintools/whltest.c must fail.

Written new in rdc-usb-dos; test code (design record 0024, section 3, question 803; roadmap
task 6.4). Each alteration undoes one rule of the wheel helper's saved pointer speed: which
speeds are sent, how the driver is found, what the call holds, how a busy or refusing driver
is met, and the one line of rdcuwhl.c that reads the key. The copies are written into a folder
of their own, whltest.c is built with the altered header in front of src/wintools in the
include path, and run with the altered rdcuwhl.c's path; it must fail. Each alteration's text
must occur exactly once in its file.

    python whlalter.py --header rdcuwspd.h --source rdcuwhl.c --work DIR -- <the compile command>

In the compile command, {hdr} stands for the folder of the altered header (give it as -I
before the source folder) and {exe} for the program to build.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

H = "h"
C = "c"

ALTERATIONS = [
    # which speeds are sent
    (H, "a speed below 25 sent",
     "if (pct < RDCU_OPT_SPEEDMIN || pct > RDCU_OPT_SPEEDMAX) return WS_NOSPEED;",
     "if (pct < 0 || pct > RDCU_OPT_SPEEDMAX) return WS_NOSPEED;"),
    (H, "a speed above 400 sent",
     "if (pct < RDCU_OPT_SPEEDMIN || pct > RDCU_OPT_SPEEDMAX) return WS_NOSPEED;",
     "if (pct < RDCU_OPT_SPEEDMIN || pct > 1000) return WS_NOSPEED;"),
    (H, "25 refused as below the least",
     "if (pct < RDCU_OPT_SPEEDMIN ||",
     "if (pct <= RDCU_OPT_SPEEDMIN ||"),
    (H, "400 refused as above the greatest",
     "pct > RDCU_OPT_SPEEDMAX) return WS_NOSPEED;",
     "pct >= RDCU_OPT_SPEEDMAX) return WS_NOSPEED;"),
    # how the driver is found
    (H, "the ids asked from C1",
     "for (i = RDCU_MX_FIRST; i <= 0xFF; i++) {",
     "for (i = RDCU_MX_FIRST + 1; i <= 0xFF; i++) {"),
    (H, "the last id not asked",
     "for (i = RDCU_MX_FIRST; i <= 0xFF; i++) {",
     "for (i = RDCU_MX_FIRST; i < 0xFF; i++) {"),
    (H, "the ids asked from below C0",
     "for (i = RDCU_MX_FIRST; i <= 0xFF; i++) {",
     "for (i = RDCU_MX_FIRST - 1; i <= 0xFF; i++) {"),
    (H, "an answer taken whatever AL holds",
     "if ((r.ax & 0xFF) != 0xFF || r.bx != RDCU_MX_BX || r.cx != RDCU_MX_CX) continue;",
     "if (r.bx != RDCU_MX_BX || r.cx != RDCU_MX_CX) continue;"),
    (H, "an answer taken whatever BX holds",
     "if ((r.ax & 0xFF) != 0xFF || r.bx != RDCU_MX_BX || r.cx != RDCU_MX_CX) continue;",
     "if ((r.ax & 0xFF) != 0xFF || r.cx != RDCU_MX_CX) continue;"),
    (H, "an answer taken whatever CX holds",
     "if ((r.ax & 0xFF) != 0xFF || r.bx != RDCU_MX_BX || r.cx != RDCU_MX_CX) continue;",
     "if ((r.ax & 0xFF) != 0xFF || r.bx != RDCU_MX_BX) continue;"),
    (H, "the block's signature not looked at",
     "        if (b[RDCU_PB_SIG] != 'R' || b[RDCU_PB_SIG + 1] != 'D' || b[RDCU_PB_SIG + 2] != 'C' ||\n"
     "            b[RDCU_PB_SIG + 3] != 'B')\n"
     "            continue;\n",
     ""),
    (H, "the block's signature read to its first letters only",
     "b[RDCU_PB_SIG + 2] != 'C' ||\n            b[RDCU_PB_SIG + 3] != 'B')",
     "b[RDCU_PB_SIG + 2] != 'C' ||\n            0)"),
    (H, "the block's major version not looked at",
     "        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) continue;\n",
     ""),
    (H, "a block that cannot be read taken for one",
     "        if (!b) continue;\n",
     ""),
    (H, "an interrupt that could not be made taken as made while looking",
     "        if (!io->int2f(&r)) continue;\n        if ((r.ax",
     "        io->int2f(&r);\n        if ((r.ax"),
    # what the interface's version allows
    (H, "an interface older than 0.4 sent the option",
     "if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) < WS_SETOPT_MINOR) return WS_OLD;",
     "if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) < 0) return WS_OLD;"),
    (H, "0.4 taken as too old",
     "if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) < WS_SETOPT_MINOR) return WS_OLD;",
     "if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) <= WS_SETOPT_MINOR) return WS_OLD;"),
    (H, "0.5 taken as too old",
     "if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) < WS_SETOPT_MINOR) return WS_OLD;",
     "if ((b[RDCU_PB_VERSION] | (unsigned)b[RDCU_PB_VERSION + 1] << 8) != WS_SETOPT_MINOR) return WS_OLD;"),
    # what the call holds
    (H, "the wrong option",
     "req->arg0 = RDCU_OPT_SPEED;",
     "req->arg0 = RDCU_OPT_DEBUG;"),
    (H, "the wrong function",
     "req->fn = RDCU_FN_SETOPT;",
     "req->fn = RDCU_FN_FLUSH;"),
    (H, "the value only asked for",
     "req->arg1 = (unsigned long)pct;",
     "req->arg1 = RDCU_OPT_ASK;"),
    (H, "the value one too many",
     "req->arg1 = (unsigned long)pct;",
     "req->arg1 = (unsigned long)pct + 1;"),
    (H, "a buffer offered",
     "req->buflen = 0;",
     "req->buflen = 64;"),
    (H, "the buffer's address left from the request's memory",
     "        req->buf = 0;\n",
     ""),
    (H, "the request's segment not given",
     "r.es = reqseg;",
     "r.es = 0;"),
    (H, "the request's offset not 0",
     "        r.es = reqseg;\n",
     "        r.es = reqseg;\n        r.bx = 2;\n"),
    (H, "the call to no id",
     "r.ax = ((unsigned)id << 8) | RDCU_AL_CALL;",
     "r.ax = RDCU_AL_CALL;"),
    (H, "the call sent as the installation check",
     "r.ax = ((unsigned)id << 8) | RDCU_AL_CALL;",
     "r.ax = ((unsigned)id << 8) | RDCU_AL_CHECK;"),
    (H, "the call to the first id",
     "r.ax = ((unsigned)id << 8) | RDCU_AL_CALL;",
     "r.ax = (RDCU_MX_FIRST << 8) | RDCU_AL_CALL;"),
    (H, "a call that could not be made said as sent",
     "if (!io->int2f(&r)) return WS_NOCALL;",
     "io->int2f(&r);"),
    # a busy or refusing driver
    (H, "a busy driver not asked again",
     "if (status != RDCU_E_BUSY || tries >= WS_BUSY_TRIES) break;",
     "if (1) break;"),
    (H, "a busy driver asked without end",
     "if (status != RDCU_E_BUSY || tries >= WS_BUSY_TRIES) break;",
     "if (status != RDCU_E_BUSY || tries >= 100000U) break;"),
    (H, "a busy driver asked once less",
     "tries >= WS_BUSY_TRIES) break;",
     "tries >= WS_BUSY_TRIES - 1) break;"),
    (H, "a busy driver asked at once, with no wait",
     "        io->pause();\n",
     ""),
    (H, "a refusal said as taken",
     "return status == RDCU_E_OK ? WS_SENT : WS_REFUSED;",
     "return WS_SENT;"),
    (H, "a refusal said as sent when it is not busy",
     "return status == RDCU_E_OK ? WS_SENT : WS_REFUSED;",
     "return status == RDCU_E_BUSY ? WS_REFUSED : WS_SENT;"),
    (H, "the status read from the request, not from AX",
     "status = (int)(short)r.ax;",
     "status = (int)req->status;"),
    (H, "the busy answer's wait skipped when the driver refuses",
     "if (status != RDCU_E_BUSY || tries >= WS_BUSY_TRIES) break;",
     "if (status == RDCU_E_OK || tries >= WS_BUSY_TRIES) break;"),
    # the program
    (C, "the saved speed not sent",
     "    set_speed(GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0));\n",
     ""),
    (C, "WINUSB's key read in its place",
     "GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0)",
     "GetProfileInt(\"RdcUsbWheel\", \"MouseSpeed\", 0)"),
    (C, "the key read with 100 as its default, so that a speed is sent where none was saved",
     "GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0)",
     "GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 100)"),
    (C, "the key read from another section",
     "GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0)",
     "GetProfileInt(\"RdcUsb\", \"RdcUsbMouseSpeed\", 0)"),
    (C, "the speed sent after the mouse driver is looked for",
     "    set_speed(GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0));\n"
     "    hm = GetModuleHandle(\"MOUSE\");\n",
     "    hm = GetModuleHandle(\"MOUSE\");\n"
     "    set_speed(GetProfileInt(\"RdcUsbWheel\", \"RdcUsbMouseSpeed\", 0));\n"),
    (C, "the call left out of set_speed",
     "    ws_set_speed(&io, (struct rdcu_apireq far *)MK_FP(LOWORD(mem), 0), HIWORD(mem), pct);\n",
     "    (void)io;\n"),
    (C, "the request's memory not freed",
     "    GlobalDosFree(LOWORD(mem));\n}\n\nint PASCAL WinMain",
     "}\n\nint PASCAL WinMain"),
    (C, "the request in the program's own memory, out of the driver's reach",
     "    mem = GlobalDosAlloc(sizeof(struct rdcu_apireq));",
     "    mem = (DWORD)GlobalAlloc(GMEM_FIXED, sizeof(struct rdcu_apireq));"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--header", required=True)
    ap.add_argument("--source", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("whlalter: no compile command")
    text = {}
    for k, p in ((H, a.header), (C, a.source)):
        with open(p, "rb") as f:
            text[k] = f.read().decode("ascii").replace("\r\n", "\n")
    def one(item):
        n, (which, what, old, new) = item
        if text[which].count(old) != 1:
            print("whlalter: %d (%s): its text occurs %d times in %s"
                  % (n, what, text[which].count(old), a.header if which == H else a.source))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        files = dict(text)
        files[which] = text[which].replace(old, new)
        hdr = os.path.join(d, "rdcuwspd.h")
        src = os.path.join(d, "rdcuwhl.c")
        with open(hdr, "wb") as f:
            f.write(files[H].encode("ascii"))
        with open(src, "wb") as f:
            f.write(files[C].encode("ascii"))
        exe = os.path.join(d, "whltest.exe" if os.name == "nt" else "whltest")
        c = [x.replace("{hdr}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("whlalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe, src], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("whlalter: %d (%s): whltest passed the altered copy" % (n, what))
            return 1
        else:
            print("whlalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("whlalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
