#!/usr/bin/env python3
"""rwalter.py - altered copies of src/dos/rdcurw.c and src/dos/rdcubm.c that tests/dos-host/rwmodel.c must fail.

Written new in rdc-usb-dos; test code (design record 0015). Each alteration undoes
one rule of a disk lost by its own command: the departure not sent again, the BIOS
disk it served latched away and no other, its INT 13h transfers answered "not
ready", the slots' watch taking the disk out and putting nothing in its place until
the storage core has read another medium. The copy is written into a folder of its
own, rwmodel.c is built with that folder first on the include path and run, and it
must fail. A model that passes an altered copy proves nothing about that rule. Each
alteration's text must occur exactly once in its file, so that an edit of the file
that moves the text stops this script rather than leaving the alteration a no-op.

    python rwalter.py --src DIR --work DIR -- <the compile command>

--src is src/dos. In the compile command, {inc} stands for the altered copy's folder
(given as an include path ahead of src/dos) and {exe} for the program to build; the
command is run with the environment as given, then {exe} is run. An altered copy may
leave code unreachable, so the command should not make warnings errors.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("rdcurw.c", "6/3Ah taken as another error and sent again",
     "!uncertain && (sense.Key == 2 || sense.Key == 6) && sense.Asc == 0x3A",
     "!uncertain && sense.Key == 2 && sense.Asc == 0x3A"),
    ("rdcurw.c", "a lost disk's next command sent",
     "    if (s->lost) return -2;\r\n",
     ""),
    ("rdcurw.c", "the BIOS disk of a lost disk not latched away",
     "    bios_gone(s);\r\n    return -2;",
     "    return -2;"),
    ("rdcurw.c", "every BIOS disk latched away with the lost disk's",
     "    bios_gone(s);\r\n    return -2;",
     "    { u32 j; for (j = 0; j < SCSI_MAX_SLOTS; j++) bios_gone(&sd[j]); }\r\n    return -2;"),
    ("rdcurw.c", "6/28h past the first command not a loss",
     "        return sd_lost(s);\r\n    }\r\n    st.rw_errors++;",
     "        return -2;\r\n    }\r\n    st.rw_errors++;"),
    ("rdcurw.c", "a transfer that left its BIOS disk away answered as a read or write error",
     "(r == -2 || bd[k].state != BS_SERVED ? I13_GONE",
     "(r == -2 ? I13_GONE"),
    ("rdcurw.c", "a write protected disk answered as a write fault",
     "r == -3 ? 0x03 : 0xCC", "0xCC"),
    ("rdcurw.c", "a BIOS disk's sector past the end sent",
     "(u64)q->lba_lo + n > t)", "(u64)q->lba_lo + n - 1 > t)"),
    ("rdcurw.c", "a BIOS disk's last sector refused",
     "(u64)q->lba_lo + n > t)", "(u64)q->lba_lo + n >= t)"),
    ("rdcurw.c", "a transfer over a BIOS disk's end sent",
     "(u64)q->lba_lo + n > t)", "q->lba_lo >= t)"),
    ("rdcurw.c", "a BIOS number that reaches past 2^32 blocks", "    if (hi32(t) != 0) t = 0xFFFFFFFFUL;", "    if (hi32(t) != 0) t = rdcu_shl64(1, 32);"),
    ("rdcurw.c", "a command that ends past block FFFFFFFFh by READ(10)", "    wide = hi32(lba + (cnt - 1)) != 0;", "    wide = hi32(lba) != 0;"),
    ("rdcurw.c", "every command by READ(16)", "    wide = hi32(lba + (cnt - 1)) != 0;", "    wide = 1;"),
    ("rdcurw.c", "the address's bits past 32 left out", "wide ? 16 : 10,\r\n                                            hi32(lba), l, cnt)", "wide ? 16 : 10,\r\n                                            0, l, cnt)"),
    ("rdcurw.c", "a block past the disk's last asked for", " || lba >= d->sectors || cnt > d->sectors - lba) return -1;", ") return -1;"),
    ("rdcurw.c", "a transfer over the disk's end sent", " || cnt > d->sectors - lba) return -1;", ") return -1;"),
    ("rdcubm.c", "the disk's blocks past 2^32 not counted", "    u64 last = rdcu_shl64(si->LastLbaHigh, 32) | si->LastLbaLow;", "    u64 last = si->LastLba;"),
    ("rdcubm.c", "a disk past 512 TB taken whole", "    return last < max ? last + 1 : max;", "    return max != 0 ? last + 1 : max;"),
    ("rdcubm.c", "the watch keeps a lost disk",
     " || si.Identity != s->b.key || s->lost)) {",
     " || si.Identity != s->b.key)) {"),
    ("rdcubm.c", "the watch puts a disk in place of a lost one under the same generation",
     "        if (!s->reg && want && s->lostgen == 0) {",
     "        if (!s->reg && want) {"),
    ("rdcubm.c", "the lost generation kept past the core's next one",
     "        if (s->lostgen != 0 && si.MediaGen + 1 != s->lostgen) s->lostgen = 0;\r\n",
     ""),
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
        sys.exit("rwalter: no compile command")
    def one(item):
        n, (name, what, old, new) = item
        path = os.path.join(a.src, name)
        with open(path, "rb") as f:
            text = f.read().decode("ascii")
        if text.count(old) != 1:
            print("rwalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), path))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, name), "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "rwmodel.exe" if os.name == "nt" else "rwmodel")
        c = [x.replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("rwalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("rwalter: %d (%s): rwmodel passed the altered copy" % (n, what))
            return 1
        else:
            print("rwalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("rwalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
