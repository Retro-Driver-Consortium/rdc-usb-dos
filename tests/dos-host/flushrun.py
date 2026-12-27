#!/usr/bin/env python3
"""flushrun.py - a device's own failed flush at one unit of a device of two units, in QEMU:
its removal by the DOS tool must answer failure (rdc-usb-function-drivers' design record 0004,
section 13; design record 0002, section 4.36).

Test code, not a driver of this project. It is toolrun.py's reading of a usb-bot with two
scsi-hd (its mode unitfail, beside this file) with the device failing the command instead of
the test build's hook: the step of the removal named is held 15 s by the hook
(RdcUsbTestSyncFail 0F00h + the step, rdcuej.c), QEMU's blkdebug is put over that unit's image
meanwhile so that its next flush fails with EIO, with a block written through it (QEMU passes
no flush on to an image with nothing written since the last one), and the step is then made.
QEMU's usb-bot answers REQUEST SENSE on unit 0 with the unit's own sense data (ABORTED COMMAND
00h/06h) and on any other unit with ILLEGAL REQUEST 25h.

    python flushrun.py --base DISK.IMG --system msdos622|fd14 --driver OUTDIR --run RUNDIR
        --image FILE --unit 0|1 --step 2|3|4 [--expect-safe] [--qemu EXE] [--port N] [--cpu MODEL]
        [--hc uhci|ohci|ehci|xhci]

--image is the test image of the step (RDCU_TEST_SYNCFAIL 0F02h to 0F04h): steps 1 and 2 are
the first pass at units 0 and 1, steps 3 and 4 the second, so --unit 0 goes with step 3 and
--unit 1 with step 2 or 4. Read: /E answers exit code 3 with the tool's two lines and nothing
marked; after step 2 and step 3 both letters in use, after step 4 the first unit's letter empty
and the second's in use; the failing unit's file read back and another written; then blkdebug
taken off and /E by the second's letter finishing the removal, the device taken out and every
file on both images read on the host. --expect-safe: the measure, an image from before the
change, where --unit 1 --step 4 is answered as removed safely (the reading stops there).
Python 3 with pyfatfs.
"""

import argparse
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import toolrun as T  # noqa: E402
from hostrun import get_file, get_vol, gen_data, type_text  # noqa: E402

SENSE = {0: "b/6", 1: "5/2500"}


class Flush(T.Tool):
    def __init__(self, a):
        T.Tool.__init__(self, a)
        self.units = True
        self.first = False
        self.hold = 0
        self.res.update({"unit": a.unit, "step": a.step, "expect-safe": a.expect_safe})

    def body_fail(self):
        a = self.a
        if not self.plug_units():
            return
        for n, x in ((1, self.letter), (2, self.letter2)):
            if not self.cmd("COPY C:\\RDCU\\F64K.BIN %s:\\F64K.BIN" % x, "copy%d" % n, 120):
                return
        ident, lun = (("st2", "lun0"), ("st3", "lun1"))[a.unit]
        node = [b["inserted"]["node-name"] for b in self.q.cmd("query-block") if b["device"] == ident][0]
        self.event("typed: C:\\RDCU\\F1")
        type_text(self.q, "C:\\RDCU\\F1 %s %s\n" % (self.letter, self.letter2))
        held = r"test: device \d+: step %d \(slot \d+\) held 15 s" % a.step
        t = time.time()
        while time.time() - t < 60 and not re.search(held, self.log()):
            time.sleep(0.2)
        if not re.search(held, self.log()):
            self.fail("no step held")
            return
        self.event("blkdebug put over unit %d's image, and a block written through it by QEMU" % a.unit)
        self.q.cmd("blockdev-add", **{"node-name": "flushdbg", "driver": "blkdebug", "image": node, "inject-error": [
            {"event": "none", "iotype": "flush", "errno": 5, "once": False, "immediately": True}]})
        self.q.cmd("qom-set", path="/machine/peripheral/" + lun, property="drive", value="flushdbg")
        self.q.cmd("human-monitor-command",
                   **{"command-line": 'qemu-io -d /machine/peripheral/%s "write -P 0 10240 512"' % lun})
        if "made after the hold" in self.log():
            self.fail("the hold ended before the block was written")
        if not self.wait_screen("F1 done", 300):
            self.fail("F1 did not finish")
            return
        time.sleep(1)
        self.screen("f1")
        if a.expect_safe:
            return
        self.q.cmd("qom-set", path="/machine/peripheral/" + lun, property="drive", value=node)
        if not self.cmd("C:\\RDCU\\STEP2 %s" % self.letter2, "step2", 300, done="STEP2 done"):
            return
        self.event("the device removed through QMP")
        self.q.cmd("device_del", id="bot")
        time.sleep(5)
        self.cmd("C:\\RDCU\\STEP3", "step3", 300, done="STEP3 done")
        time.sleep(2)

    def f1(self):
        out = ["C:\\RDCU\\RDCUTRDO /E %1:> C:\\RDCU\\EF.TXT"] + T.errorlevel_lines("EF") + \
              ["C:\\RDCU\\RDCUTRDO /T> C:\\RDCU\\TF.TXT", "C:\\RDCU\\RDCUTRDO /U> C:\\RDCU\\UF.TXT"]
        if not self.a.expect_safe:
            d = "%%%d" % (self.a.unit + 1)
            out += ["COPY %s:\\F64K.BIN C:\\RDCU\\BACK.BIN" % d, "COPY C:\\RDCU\\F32K.BIN %s:\\F32K.BIN" % d]
            if self.a.step == 4:
                out += ["IF EXIST %1:\\F64K.BIN ECHO seen> C:\\RDCU\\VIS.TXT"]
        return out + ["ECHO F1 done"]

    def judge_fail(self):
        a = self.a
        log = self.log()
        self.res["test lines"] = [ln.rstrip() for ln in log.split("\n") if re.search(
            r"test: device|flush(ed)? its cache|was not stopped|removed safely|it can be removed|SYNCHRONIZE CACHE", ln)]
        ef, tf, uf = self.text("EF"), self.text("TF"), self.text("UF")
        if a.expect_safe:
            self.exit_codes({"EF": 0})
            self.want("EF", ef, [r"^Device \d+ can be removed safely\.$"])
            return
        self.exit_codes({"EF": 3, "ES": 0})
        self.want("EF", ef, [r"^Flush failed; the device may still have unwritten data\.$",
                             r"^Do not remove it: part of it may be stopped\. /E again stops the rest\.$"])
        if any("safely" in ln for ln in ef):
            self.fail("EF.TXT: can be removed safely, after a removal that failed")
        if not tf or any("safe to remove" in ln for ln in tf):
            self.fail("TF.TXT: absent, or a node marked safe to remove")
        one, two = self.letter, self.letter2
        used = (one, two)[a.unit]
        es = self.text("ES")
        self.want("ES", es, [r"^Device \d+ can be removed safely\.$"])
        m = [x for x in [re.match(r"^Device (\d+) can be removed", ln) for ln in es] if x]
        id2 = m[0].group(1) if m else "?"
        mark = r"^\[ *%s\] +Port \d+: \[Mass storage \(BOT\)\] .*\((FS|HS|SS)\)" % id2
        empty = r"^  %s:  slot +empty$"
        self.want("TF", tf, [mark + " -> " + ("%s:$" % two if a.step == 4 else "%s: %s:$" % (one, two))])
        for x in ([two] if a.step == 4 else [one, two]):
            if not any(re.match(r"^  %s:  " % x, ln) for ln in uf) or any(re.match(empty % x, ln) for ln in uf):
                self.fail("UF.TXT: %s: is not in use" % x)
        if a.step == 4:
            self.want("UF", uf, [empty % one])
            if any(ln.strip() for ln in self.text("VIS")):
                self.fail("VIS.TXT: the stopped unit's file is seen through %s:" % one)
        self.want("TS", self.text("TS"), [mark + r" \[safe to remove\]$"])
        self.want("US", self.text("US"), [empty % one, empty % two])
        tr = self.text("TR")
        if not tr or any(re.match(r"^\[ *%s\]" % id2, ln) for ln in tr):
            self.fail("TR.TXT: absent, or the removed device still in the tree")
        data, data2 = gen_data(65536, 12), gen_data(32768, 13)
        if get_file(self.disk, "/RDCU/BACK.BIN") != data:
            self.fail("the file read back through %s: after the failed removal is not the one copied" % used)
        # the units stopped before the failed step, the device's sense data, and the step's end
        said = r"slot (\d+) did not flush its cache \(-2\): nothing stopped" if a.step == 2 else r"slot (\d+) was not stopped \(-2\)"
        before, after = log, re.search(said, log)
        if not after:
            self.fail("the log: the failed step is absent")
        else:
            before = log[:after.start()]
        if len(re.findall(r"slot \d+: removed safely", before)) != (1 if a.step == 4 else 0):
            self.fail("the log: the units stopped before the failed step")
        if not re.search(r"slot \d+: SYNCHRONIZE CACHE failed, sense %s\b" % SENSE[a.unit], before):
            self.fail("the log: no failed flush with sense %s" % SENSE[a.unit])
        imgs = {"stick2.img": ["F64K.BIN"], "stick3.img": ["F64K.BIN"]}
        imgs[("stick2.img", "stick3.img")[a.unit]].append("F32K.BIN")
        for img, names in sorted(imgs.items()):
            for n in names:
                if get_vol(os.path.join(self.dir, img), n) != (data if n == "F64K.BIN" else data2):
                    self.fail("%s on %s read on the host is not the one copied" % (n, img))
        self.res["files read on the host"] = imgs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--system", required=True, choices=["msdos622", "fd14"])
    ap.add_argument("--driver", required=True)
    ap.add_argument("--run", required=True)
    ap.add_argument("--image", required=True)
    ap.add_argument("--unit", type=int, required=True, choices=[0, 1])
    ap.add_argument("--step", type=int, required=True, choices=[2, 3, 4])
    ap.add_argument("--expect-safe", action="store_true")
    ap.add_argument("--expected", default="")
    ap.add_argument("--qemu", default="qemu-system-i386")
    ap.add_argument("--port", type=int, default=4847)
    ap.add_argument("--cpu", default="pentium")
    ap.add_argument("--hc", default="uhci", choices=["uhci", "ohci", "ehci", "xhci"])
    a = ap.parse_args()
    if (a.unit == 0) != (a.step == 3):
        raise SystemExit("--unit 0 goes with --step 3, --unit 1 with --step 2 or 4")
    if a.expect_safe and a.step != 4:
        raise SystemExit("--expect-safe goes with --unit 1 --step 4")
    # what toolrun.py's reading reads of its own arguments
    a.mode, a.cache, a.switches, a.winexit, a.no_smart_step = "unitfail", "none", "", "", False
    a.no_irq = False
    r = Flush(a)
    r.go()
    print("flushrun: %d failures" % len(r.res["failures"]))
    sys.exit(1 if r.res["failures"] else 0)


if __name__ == "__main__":
    main()
