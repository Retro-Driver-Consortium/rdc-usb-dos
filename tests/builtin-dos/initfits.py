#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""initfits.py - RDCULAP.SYS loaded into an upper memory block smaller than its file.

The question INIT asks first (init_fits in src/builtin/dos/rdculap.asm; design record 0058,
section 4) is RDCUDOS.SYS's, and so are its cases: tests/dos-host/initfits.py has them and the
memory with a gap, and tells what an answer has to be. Here they are run on this driver as
assembled, which goes on to its processor check wherever the block holds it. The altered
copies must each fail.

    python -I -B tests/builtin-dos/initfits.py --nasm NASM --obj OBJ --define NAME=VALUE ... --include DIR ...

Run by scripts/build-builtin.py. Test code, not a driver of this project; written new in
rdc-usb-dos."""

import argparse
import importlib.util
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "src" / "builtin" / "dos"
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("initfits", HERE.parent / "dos-host" / "initfits.py")
model = importlib.util.module_from_spec(spec)
spec.loader.exec_module(model)
model.TEXT = model.TEXT.replace("RDCUDOS", "RDCULAP")
model.SEG = 0xD800 - 0x3F6                      # 16 KB below the page frame, less the free block's

ROUTES = ("strategy asks", "interrupt asks", "strategy never", "interrupt never",
          "INIT does not ask", "the caller's stack", "the question lies")
ALTERED = [row for row in model.ALTERED if not row[0].startswith(ROUTES)] + [
    ("INIT does not ask", "jmp init_fits   ", "call is386\n        jmp .asked      "),
    ("the caller's stack is kept too high", "rq_ss           dw 0\nrq_sp           dw 0\nrq_onstk        db 0\n", None),
]


def build(a, text, work):
    (work / "f.asm").write_text(text, encoding="ascii")
    done = subprocess.run([a.nasm, "-f", "bin", *("-D" + d for d in a.define), "-I%s/" % SRC,
                           *("-I%s/" % i for i in [a.obj] + a.include), "--before",
                           "[map symbols %s]" % (work / "f.map").as_posix(), "-o", str(work / "f.sys"),
                           str(work / "f.asm")], capture_output=True, text=True)
    if done.returncode:
        raise SystemExit("initfits: " + done.stderr)
    symbols = {}
    for row in (work / "f.map").read_text().splitlines():
        cols = row.split()
        if len(cols) == 3 and cols[0] == cols[1]:
            symbols.setdefault(cols[2], int(cols[0], 16))
    symbols["cpu_init"] = symbols["interrupt.asked"]        # where it goes on
    return (work / "f.sys").read_bytes(), symbols


def goes_on(shell, sym, name, end, more):
    more.pop("link", None)
    c, how, said, before = model.call(shell, sym, end, **more)
    after = bytes(c.mem)
    own = range(more["seg"] * 16, more["seg"] * 16 + sym["irq_stack"])
    changed = [i for i in range(len(before)) if before[i] != after[i] and i not in own
               and i // 16 not in range(model.STACK, model.STACK + 0x81)]
    if how != "cpu_init" or said or changed or c.s[model.ES] != model.REQ or c.get(model.BX, 16):
        return "%s: does not go on: %s, %s, %s" % (name, how, said, changed[:4])
    return None


def failures(shell, sym):
    bad, count = [], 0
    # a wrapped end lies above this driver's start and below its end only where it is this low
    low = ("an end past 1 MB, this driver low", (0xFFFF, 0xFFFF), True, {"seg": 0x880})
    for name, end, on, more in [*model.cases(shell, sym), low]:
        if name.startswith("a page"):           # less than this driver's question needs
            continue
        count += 1
        more = dict(more, seg=more.get("seg", model.SEG))
        bad.append(goes_on(shell, sym, name, end, more) if on else model.case(shell, sym, name, end, False, **more))
    return [b for b in bad if b], count


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--nasm", required=True)
    ap.add_argument("--obj", required=True)
    ap.add_argument("--define", action="append", default=[])
    ap.add_argument("--include", action="append", default=[])
    a = ap.parse_args()
    text = (SRC / "rdculap.asm").read_text(encoding="ascii")
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        shell, sym = build(a, text, work)
        if not sym["irq_stack"] <= sym["init_fits"] < sym["irq_stack_top"]:
            print("initfits: INIT's question is not in the interrupt's stack")
            return 1
        bad, count = failures(shell, sym)
        for line in bad:
            print("initfits: FAILED: " + line)
        for name, old, new in ALTERED:
            assert text.count(old) == 1, (name, text.count(old))
            if new is None:                     # its words behind the stacks again
                copy = text.replace(old, "").replace("irq_stack_top:\n", "irq_stack_top:\n" + old)
            else:
                copy = text.replace(old, new)
            if not failures(*build(a, copy, work))[0]:
                bad.append(name)
                print("initfits: FAILED: the altered copy passes: " + name)
        print("initfits: %d cases, %d altered copies, %d failures; INIT's question ends at %04Xh of %04Xh"
              % (count, len(ALTERED), len(bad), sym["msg_noroom"] + len(model.TEXT), len(shell)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
