#!/usr/bin/env python3
"""Run the DOS sound bridge's host model and require each altered copy to fail."""
import argparse
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--class", dest="classes", type=Path, required=True)
    parser.add_argument("--target", choices=("nt", "linux"), default="nt")
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    root = here.parent.parent
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    driver = (root / "src/dos/rdcuapid.c").read_text(encoding="ascii")
    helpers = driver[driver.index("static u32 aud_linear(u32 addr)"):driver.index("static int aud_outside_ems")]
    bridge = driver[driver.index("/* Record 0035, section 14.7: the bridge's host side. */"):
                    driver.index("/* End of the bridge's host side. */")]
    code = helpers + bridge
    model = here / "audbridge.c"
    variants = (
        ("normal", "", "", None),
        ("peer address", "first = aud_linear(peer);", "first = peer;",
         "stand-in producer's block found through the peer field"),
        ("conventional top", "if (first >= top || 32 + p->size > top - first) return NULL;",
         "if (first >= 0x100000UL) return NULL;", "ring above conventional memory is refused"),
        ("mapped extent", "have = want < top - first ? want : top - first;", "have = top - first;",
         "mapped extent is the ring and its queues"),
        ("high ring refused", "ring = plat_mmio(first, want);", "ring = NULL;",
         "high ring bytes read through its mapping"),
        ("high extent", "ring = plat_mmio(first, want);", "ring = plat_mmio(first, 32 + p->size);",
         "high ring maps the requested extent"),
        ("moved ring", "ring = plat_mmio(first, want);", "ring = plat_mmio(0x15CC000UL, want);",
         "a moved high ring is mapped again"),
        ("HMA", "if (first >= 0x110000UL) {", "if (first >= 0x100000UL) {",
         "ring in the HMA is refused before mapping"),
        ("wrap", "if (want > 0xFFFFFFFFUL - first) return NULL;", "",
         "a wrapping high ring is refused before mapping"),
        ("XMS start", "first + want > sh->xms_lo", "first >= sh->xms_lo",
         "a high ring crossing into the locked XMS block is refused before mapping"),
        ("XMS end", "first < sh->xms_hi", "first < sh->xms_lo",
         "a high ring starting in the locked XMS block is refused before mapping"),
        ("window full", "if (!ring) return NULL;", "",
         "a high ring without window space is refused"),
        ("shell", "(first + size <= sh->shell_lo || first >= sh->shell_hi) &&", "",
         "ring over the shell is refused"),
        ("own block", "(!own || first + size <= own || first >= own + WCB_BYTES)", "(!own || own)",
         "ring over the block is refused"),
        ("answer gate", "sh != NULL && sh->wcb_st == 1 && sh->wcb_lin", "sh != NULL && sh->wcb_lin",
         "no bridge without the answer"),
        ("peer cleared", "b[WCB_BRIDGE + i] = b[WCB_PEER + i] = 0;", "b[WCB_BRIDGE + i] = 0;",
         "withdrawn block cleared"),
        ("option cleared", "b[WCB_OPTS] &= (u8)~1;", "", "withdrawn block cleared"),
        ("logged once", "if (sh == NULL || wcb_said == sh->wcb_st) return;", "if (sh == NULL) return;",
         "step-back logged once"),
        ("beat offset", "b[WCB_BEAT + i] = (u8)(own->beat >> (i * 8));",
         "b[WCB_BEAT + 4 + i] = (u8)(own->beat >> (i * 8));", "reports written at beat, state and outs"),
    )
    for name, old, new, assertion in variants:
        if old and code.count(old) != 1:
            raise ValueError(name)
        variant = code.replace(old, new) if old else code
        (work / "audbridge.inc").write_bytes(variant.replace("\n", "\r\n").encode("ascii"))
        exe = work / ("audbridge.exe" if args.target == "nt" else "audbridge")
        subprocess.run([
            "wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx", "-we",
            f"-I{root / 'src/include'}", f"-I{args.classes.resolve() / 'src/class/audio'}",
            f"-I{work}", f"-fo={work / 'audbridge.obj'}", f"-fe={exe}", str(model),
        ], cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True)
        if (result.returncode != int(bool(old)) or
                (old and assertion not in result.stdout.splitlines())):
            print(name, result.returncode, result.stdout, result.stderr)
            return 1
        print(name, result.returncode, result.stdout.strip())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
