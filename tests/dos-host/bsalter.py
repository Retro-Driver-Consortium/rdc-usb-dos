#!/usr/bin/env python3
"""Build altered INIT buffer selection rules that bsmodel must reject."""
import argparse
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar

ALTERATIONS = (
    ("signature", 'if (mark != \'M\' && mark != \'Z\') return scratch_bad("bad mark", at);', ""),
    ("non-increasing link", 'if (next <= at) return scratch_bad("not increasing", at);', ""),
    ("upper bound", 'if (mark == \'Z\') return scratch_bad("past top", at);', ""),
    ("reject UMB link", 'if (mark == \'Z\') return scratch_bad("past top", at);',
     'return scratch_bad("past top", at);'),
    ("record free UMB link", "            return 1;\n        }", "            if (scratch_word(mcb + 1)) return 1;\n        }"),
    ("MCB count", "#define SCRATCH_BLOCKS  512u", "#define SCRATCH_BLOCKS  513u"),
    ("free owner", "!b->owner && end >=", "end >="),
    ("stack", "if (stack >= first && stack < ceiling) ceiling = stack;\n    else stack = 0;", ""),
    ("return CS", "if (ret >= first && ret < ceiling) ceiling = ret;", ""),
    ("packet", "if (packet >= first && packet < ceiling) ceiling = packet;", ""),
    ("low stack", "stack >= first && ", ""),
    ("low return", "ret >= first && ", ""),
    ("low packet", "packet >= first && ", ""),
    ("stack SP ignored", "if (stack < first) stack += sp >> 4;", ""),
    ("stack SP used above first", "if (stack < first) stack +=", "stack +="),
    ("return offset ignored", " +\n          (scratch_word(low + frame + (u16)(sp + 2)) >> 4)", ""),
    ("packet offset ignored", " + (scratch_word(request) >> 4)", ""),
    ("loader guard", "ceiling -= SCRATCH_GUARD;", ""),
    ("free block guard", "b->header + 1u + SCRATCH_GUARD + SCRATCH_SECTOR",
     "b->header + 1u + SCRATCH_SECTOR"),
    ("vector 255", "unsigned n;\n    for (n = 0; n < 256;", "unsigned n;\n    for (n = 0; n < 255;"),
    ("scan CP/M slots for ceiling", "spans both slots. */\n        if (n == 0x30 || n == 0x31) continue;",
     "spans both slots. */"),
    ("scan CP/M slots for tail gap", "unsigned seg, off, para, reach;\n        if (n == 0x30 || n == 0x31) continue;",
     "unsigned seg, off, para, reach;"),
    ("owned payload", "!scratch_owned(para)", "1"),
    ("old vector rule", "para >= first &&", "(seg || scratch_word(entry)) &&"),
    ("first MCB boundary", "para >= first", "para > first"),
    ("low vector segment", "para >= first &&", "seg >= first &&"),
    ("owned vector segment", "!scratch_owned(para)", "!scratch_owned(seg)"),
    ("vector ceiling at target paragraph", "seg < first ? first : seg", "para"),
    ("saved first MCB", "scratch_blocks[0].header, ceiling, tail, ceiling, 0) < ceiling",
     "in->scratch_first, ceiling, tail, ceiling, 0) < ceiling"),
    ("live vector", "scratch_vectors(low, scratch_blocks[0].header, ceiling, tail, ceiling, 0) < ceiling", "0"),
    ("no tail fallback", "!scratch_loader_owner(scratch_blocks[0].owner, first, ss)", "1"),
    ("multiple DOS blocks allowed", "scratch_count != 1", "!scratch_count"),
    ("old DOS owner 0008h", "ss >= first && owner && owner <= ss &&\n"
     "           ss - owner <= SCRATCH_GUARD", "owner == 0x0008u"),
    ("always accept tail owner", "ss >= first && owner && owner <= ss &&\n"
     "           ss - owner <= SCRATCH_GUARD", "1"),
    ("tail vectors treated as owned", "(tail && para >= candidate", "(0 && tail && para >= candidate"),
    ("old tail pull-down", "candidate = end - SCRATCH_SECTOR;", "candidate = 0;"),
    ("skip tail vectors in bottom guard", "para > tail->header && para < tail->end",
     "para >= tail->header + 1u + SCRATCH_GUARD && para < tail->end"),
    ("no low tail vector exclusion", "if (reach > candidate) return 0;", ""),
    ("no tail gap recheck", "(tail && !scratch_tail_gap(low, tail, scratch_segment, ceiling, 0))", "0"),
    ("mapping refusal", 'scratch_own("VCPI mapping")', '0'),
    ("read refusal", 'scratch_own("borrowed read failed")', '0'),
)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--src", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=0)
    parser.add_argument("build", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    source = args.src.read_text(encoding="ascii")
    build = args.build[1:] if args.build[:1] == ["--"] else args.build
    work = args.work.resolve()

    def altered(item):
        n, (name, old, new) = item
        assert source.count(old) == 1, name
        folder = work / ("%02d" % n)
        folder.mkdir(parents=True, exist_ok=True)
        (folder / args.src.name).write_bytes(source.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        exe = folder / ("bsmodel.exe" if sys.platform == "win32" else "bsmodel")
        altpar.run([part.format(dir=folder, exe=exe) for part in build], cwd=folder, check=True)
        result = altpar.run([str(exe)], cwd=folder, stdout=subprocess.PIPE, text=True)
        expected = {
            "scan CP/M slots for ceiling": "CP/M slots leave the free candidate unchanged",
            "scan CP/M slots for tail gap": "CP/M slots leave the tail candidate unchanged",
            "no tail fallback": "MS-DOS 6.22 tail stays above the low handler",
            "tail vectors treated as owned": "loader vector lowers ceiling to handler segment",
            "old tail pull-down": "MS-DOS 6.22 tail stays above the low handler",
            "multiple DOS blocks allowed": "two owned blocks refuse tail fallback",
            "old DOS owner 0008h": "MS-DOS 6.22 tail stays above the low handler",
            "always accept tail owner": "owner more than 100h below INIT SS refuses tail",
            "no low tail vector exclusion": "low vector within 64 KB refuses the tail",
            "no tail gap recheck": "new vector in the sector retires the candidate",
        }.get(name, "")
        if result.returncode != 1 or "FAIL: " + expected not in result.stdout:
            print("bsalter: %s returned %d\n%s" % (name, result.returncode, result.stdout))
            return 1
        print("bsalter: rejected %s" % name)
        return 0

    results = altpar.run_ordered(altered, enumerate(ALTERATIONS), args.jobs, suite="bsalter")
    return int(any(results))


if __name__ == "__main__":
    sys.exit(main())
