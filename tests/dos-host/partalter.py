#!/usr/bin/env python3
"""partalter.py - altered copies of rdcusndbb.c and rdcucambb.c, each of which
partmodel.c must fail.

    python partalter.py --src src/dos --work DIR -- COMPILE... {dir} {exe} {src1} {src2}

Written new in rdc-usb-dos; test code. Python 3, standard library only."""
import argparse
import subprocess
import sys
from pathlib import Path

COPIES = (("rdcusndbb.c", "the sound part read though left out", "if (!(own & RDCU_SW_SNDOUT)) {", "if (own | 1) {"),
          ("rdcusndbb.c", "the sound part never read", "if (!(own & RDCU_SW_SNDOUT)) {", "if (!(own | 1)) {"),
          ("rdcusndbb.c", "a stream opened with no part", "return WINE_BADFN;", "return WINE_OK;"),
          ("rdcusndbb.c", "the class tables not taken", "rdcu_snd_auclass = sndp.auclass;", ""),
          ("rdcusndbb.c", "memory not filled with no part", "while (n--) *d++ = (unsigned char)c;", "(void)d; (void)c; (void)n;"),
          ("rdcucambb.c", "the cameras' bit taken for sound's", "if (!(own & RDCU_SW_CAMOUT)) {", "if (!(own & RDCU_SW_SNDOUT)) {"),
          ("rdcucambb.c", "a camera call answered with no part", "return RDCU_E_NODEV;", "return RDCU_E_OK;"))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--src", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("compile", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    command = a.compile[1:] if a.compile[:1] == ["--"] else a.compile
    texts = {n: (a.src / n).read_bytes().decode("ascii") for n in ("rdcusndbb.c", "rdcucambb.c")}
    passed = []
    for number, (name, what, old, new) in enumerate(COPIES):
        if texts[name].count(old) != 1:
            sys.exit("partalter: %s: the text to alter is not there once" % what)
        work = a.work / str(number)
        work.mkdir(parents=True, exist_ok=True)
        files = {}
        for n, text in texts.items():
            files[n] = work / n
            files[n].write_bytes((text.replace(old, new) if n == name else text).encode("ascii"))
        exe = work / "partmodel.exe"
        line = [x.replace("{dir}", str(work)).replace("{exe}", str(exe)).replace("{src1}", str(files["rdcusndbb.c"]))
                .replace("{src2}", str(files["rdcucambb.c"])) for x in command]
        built = subprocess.run(line, cwd=work, capture_output=True, text=True)
        if built.returncode:
            sys.exit("partalter: %s: does not compile\n%s" % (what, built.stdout[-2000:]))
        try:
            ran = subprocess.run([str(exe)], cwd=work, capture_output=True, timeout=60).returncode
        except subprocess.TimeoutExpired:
            ran = -1
        if not ran:
            passed.append(what)
    if passed:
        print("partalter: altered copies not refused: " + ", ".join(passed))
        return 1
    print("partalter: %d altered copies refused" % len(COPIES))
    return 0


if __name__ == "__main__":
    sys.exit(main())
