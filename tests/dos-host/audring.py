#!/usr/bin/env python3
"""Run the DOS audio arena model and require each altered copy to fail."""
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
    ring = driver[driver.index("static struct aud_ring_slot {"):driver.index("static u32 audio_key")]
    model = here / "audring.c"
    variants = (
        ("normal", "", ""),
        ("budget equality", "ticks > budget_ticks", "ticks >= budget_ticks"),
        ("repeat engine warning", "causes & ~slot->warned", "causes"),
        ("missing lateness warning", "late > budget_ms", "late > budget_ms + 1"),
        ("stale warning flags", "aud_pending.warned = 0;", "aud_pending.warned = slot->warned;"),
        ("missing explicit close log", "if (r->arg1 == RDCU_AC_CLOSE) aud_closed(i);",
         "if (r->arg1 == RDCU_AC_CLOSE) aud_rings[i].addr = 0;"),
        ("missing forced close log", "    aud_closed(i);", "    aud_rings[i].addr = 0;"),
        ("owner", "owner != slot->owner", "0"),
        ("chain", "if (end > top || sig == 'Z') break;", "if (end > top) break;"),
        ("umb", "if (!upper && umb && end == umb) {", "if (!upper && umb && end == umb && !first) {"),
        ("ems", "aud_outside_ems(first, end) &&", ""),
        ("shrink", "r->size <= limit - first - RDCU_RING_BYTES &&", ""),
        ("read-cursor", "(rd % size) % frame != 0 || ", ""),
        ("write-cursor", "(wr % size) % frame != 0 ||", "0 ||"),
        ("backlog", "wr - rd > size) return 0;", "0) return 0;"),
        ("wrap-unsafe", "wr - rd > size) return 0;", "wr < rd || wr - rd > size) return 0;"),
        ("difference-only", "(rd % size) % frame != 0 || (wr % size) % frame != 0 ||",
         "(wr - rd) % frame != 0 ||"),
        ("wrap-guard", "return !(frame & (frame - 1)) || wr <= 0xFFFFFFFFUL - size;", "return 1;"),
        ("zero-counter", "return !(frame & (frame - 1)) || wr <= 0xFFFFFFFFUL - size;",
         "return !(frame & (frame - 1)) || (u32)(0UL - wr) > size;"),
        ("size", "r->size == slot->size &&", ""),
        ("magic", "if (r->magic != RDCU_RING_MAGIC) return NULL;", ""),
        ("segment", "size <= 0x10000UL - (addr & 0xFFFF)", "1"),
        ("ceiling", "if (end <= top && first + size <= end) {", "if (first + size <= end) {"),
        ("handover", "if (gone && r) r->flags |= RDCU_RF_GONE;", "(void)gone; (void)r;"),
        ("gone-control", "aud_rings[i].gone && r->arg1 == RDCU_AC_START", "0"),
        ("stale-handle", "handle != aud_rings[i].handle", "0"),
    )
    assertions = {
        "budget equality": "equality is within budget",
        "repeat engine warning": "engine overrun is reported once",
        "missing lateness warning": "lateness has its own warning",
        "stale warning flags": "coincident overruns share one line on a new stream",
        "missing explicit close log": "explicit close logs all figures",
        "missing forced close log": "forced close logs once",
        "owner": "reused by another owner",
        "umb": "upper ring through the restored UMB link",
        "ems": "ring data crossing into the EMS page frame is refused",
        "chain": "stale MCB no longer linked",
        "shrink": "shrunk below the ring",
        "size": "changed data size",
        "magic": "changed magic",
        "segment": "segment wrap",
        "ceiling": "arena end outside conventional memory",
        "handover": "handover closes the stream and sets gone",
        "gone-control": "unplugged device returns NODEV and marks its ring",
        "stale-handle": "stale handle cannot close the replacement",
        "read-cursor": "unaligned read cursor",
        "write-cursor": "unaligned write cursor",
        "backlog": "wrapped backlog",
        "wrap-unsafe": "four-byte frame across the counter wrap",
        "difference-only": "six-byte frame across the counter wrap is refused",
        "wrap-guard": "six-byte frame within a ring of the counter wrap closes",
        "zero-counter": "six-byte ring opened at counter zero",
    }
    for name, old, new in variants:
        if old and ring.count(old) != 1:
            raise ValueError(name)
        variant = ring.replace(old, new) if old else ring
        (work / "audring.inc").write_bytes(variant.replace("\n", "\r\n").encode("ascii"))
        exe = work / ("audring.exe" if args.target == "nt" else "audring")
        subprocess.run([
            "wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx", "-we",
            f"-I{root / 'src/include'}", f"-I{args.classes.resolve() / 'src/class/audio'}",
            f"-I{work}", f"-fo={work / 'audring.obj'}", f"-fe={exe}", str(model),
        ], cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True)
        if (result.returncode != int(bool(old)) or
                (old and assertions[name] not in result.stdout.splitlines())):
            print(name, result.returncode, result.stdout, result.stderr)
            return 1
        print(name, result.returncode, result.stdout.strip())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
