#!/usr/bin/env python3
"""treealter.py - altered copies of the Tree model that treetest or tvtest must fail.

Written new in rdc-usb-dos; test code (design record 0024, section 8; roadmap task 6.4).
Each alteration undoes one rule of the USB Tree's list or its texts; the copy is written
into a folder of its own, treetest.c is built with it in place of rdcutrls.c and run, and
it must fail. With --views the copy is of rdcutrvw.c and the test is tvtest.c.
Each alteration's text must occur exactly once in the selected source file.

    python treealter.py --src rdcutrls.c --work DIR -- <the compile command>
    python treealter.py --views --src rdcutrvw.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy and {exe} for the program to
build; the test's scratch folder is the copy's folder.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("the boot drive's interrupt not made taken as made",
     "    if (!intr(0x21, 0x3305, 0, 0, &dl)) return -1;      /* not made: not known */",
     "    intr(0x21, 0x3305, 0, 0, &dl);"),
    ("the stop sent whatever the flushes answered",
     "    return rc ? rc : eject(dev);",
     "    return eject(dev);"),
    ("the commit before the disk reset",
     "    int reset = intr(0x21, 0x0D00, 0, 0, NULL);         /* DOS: disk reset, writes its buffers */\r\n    int commit = intr(0x2F, 0x4A10, 0x0001, 0, NULL);   /* SMARTDRV: commit, after it (question 194) */",
     "    int commit = intr(0x2F, 0x4A10, 0x0001, 0, NULL);\r\n    int reset = intr(0x21, 0x0D00, 0, 0, NULL);"),
    ("the report's failed write not looked at",
     "    int w = ferror(f) != 0;",
     "    int w = 0;"),
    ("the device stopped though a flush was not made",
     "    if (reset_made && commit_made) return 0;",
     "    if (1) return 0;"),
    ("the report said saved though writing it failed",
     "    if (write_failed || close_failed)",
     "    if (0)"),
    ("a port keyed by its place in the answer",
     "    if (n->type == RDCU_UN_PORT) return 0x1000000UL | ((unsigned long)n->parent << 8) | n->port;",
     "    if (n->type == RDCU_UN_PORT) return n->id;"),
    ("the change check by some fields only (WINUSB's sum, U1)",
     "if (memcmp(&last[i], &nodes[i], sizeof(nodes[i]))) same = 0;",
     "if (last[i].id != nodes[i].id || last[i].driver != nodes[i].driver) same = 0;"),
    ("the change check never forgetting",
     "    nlast = -1;\r\n}",
     "    ;\r\n}"),
    ("every port listed",
     "    return (n->portstatus & 1) || ((n->portstatus >> 24) & 0x7F) != 0;",
     "    return 1;"),
    ("no tree line below a child with a sibling",
     "                    vlines[i] |= 1U << l;",
     "                    vlines[i] |= 0;"),
    ("the whole tree listed while away",
     "    if (!away) {",
     "    if (1) {"),
    ("the disks' entry always listed",
     "        if (disks) vis[nvis++] = V_DISKS;",
     "        vis[nvis++] = V_DISKS;"),
    ("the stopped mark left out of the label",
     "    if (n->portstatus & RDCU_PS_SAFE) sb_printf(&s, \" - safe to remove\");",
     "    ;"),
    ("the product string read past its array",
     "sb_printf(&s, \"%u: %.40s\", n->port, n->product);",
     "sb_printf(&s, \"%u: %s\", n->port, n->product);"),
    ("storage coloured as a hub",
     "    case RDCU_UD_BOT: case RDCU_UD_UAS: return RGB(0, 128, 0);",
     "    case RDCU_UD_BOT: case RDCU_UD_UAS: return RGB(128, 128, 128);"),
    ("a stopped stick offered for removal again",
     "           !(n->portstatus & RDCU_PS_SAFE);",
     "           1;"),
    ("an interrupt line of 0 shown as IRQ 0 (WINUSB 1.2's /T)",
     "    if (n->irq == 0 || n->irq > 15) sb_printf",
     "    if (n->irq > 15) sb_printf"),
    ("the descriptors' cut mark left out",
     "    tr_text_mark_cut(&t);",
     "    ;"),
    ("a descriptor length past the answer believed",
     "            n = total - o;\r\n        }",
     "        }"),
    ("the log's LF left alone",
     "        if (d[(unsigned)i] == '\\n') out[o++] = '\\r';",
     "        ;"),
    ("the log's CR kept",
     "        if (d[(unsigned)i] == '\\r') continue;",
     "        ;"),
    ("the report's column at a text file's tab stop",
     "            do fputc(' ', f); while (++col < 18);",
     "            do fputc(' ', f); while (++col < 8);"),
    ("a device gone said as no such device",
     "        if (was_disk) sb_printf",
     "        if (0) sb_printf"),
    ("a removal made said as not removable",
     "removed safely.\", dev);\r\n        return 1;",
     "removed safely.\", dev);\r\n        return 0;"),
    ("a flush failure said as made",
     "    case RDCU_E_IO:\r\n",
     "    case RDCU_E_IO:\r\n        sb_printf(&s, \"Device %u can now be removed safely.\", dev);\r\n        return 1;\r\n"),
]


VIEW_ALTERATIONS = [
    ("the speed query allowed on the old interface",
     "if (!tv_has_setopt() ||",
     "if ("),
    ("the opening speed set to the default instead of queried",
     "RDCU_OPT_SPEED, RDCU_OPT_ASK, 0, &value",
     "RDCU_OPT_SPEED, SPEED_DEFAULT, 0, &value"),
    ("the slider defers applying speed",
     "return speed_write(speed, pct) ? 1 : -1;",
     "speed->current = pct; return 1;"),
    ("Cancel keeps the new speed",
     "accept ? speed->current : speed->opening",
     "speed->current"),
    ("OK restores the opening speed",
     "accept ? speed->current : speed->opening",
     "speed->opening"),
    ("the timer started without an available driver",
     "if (checked && tv_auto_available())",
     "if (checked)"),
    ("the wrong timer interval",
     "active || start(2000)",
     "active || start(1000)"),
    ("the timer left running when unchecked",
     "    if (active) stop();",
     "    ;"),
    ("the tree polled during confirmation",
     "if (!active || confirming) return 0;",
     "if (!active) return 0;"),
    ("the tree redrawn on every poll",
     "    return tv_fetch();",
     "    tv_fetch(); return 1;"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--views", action="store_true")
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    alterations = VIEW_ALTERATIONS if a.views else ALTERATIONS
    test = "tvtest" if a.views else "treetest"
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("treealter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("treealter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, os.path.basename(a.src))
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, test + (".exe" if os.name == "nt" else ""))
        c = [x.replace("{src}", src).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("treealter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe, d], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("treealter: %d (%s): %s passed the altered copy" % (n, what, test))
            return 1
        if not fails:
            print("treealter: %d (%s): %s exited without a failed assertion (%d)" % (n, what, test, r.returncode))
            return 1
        print("treealter: %d (%s): failed as it must, %s" % (n, what, fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(alterations, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("treealter: %d altered copies, %d not failed as they must" % (len(alterations), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
