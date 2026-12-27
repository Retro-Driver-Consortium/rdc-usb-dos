"""Build and run the enhanced-mode pool model and its altered copies."""

import argparse
import os
from pathlib import Path
import subprocess


MODEL = Path(__file__).resolve().with_name("enhpoolmodel.c")

ALTERATIONS = (
    ("skip-dos-gate", "    run.dos_gate_open = 0;",
     "    run.dos_gate_open = 1;", "DOS gate stays closed when Prepared is published"),
    ("changed-bar", "saved_bar != current_bar",
     "((void)saved_bar, (void)current_bar, 0)", "changed BAR refuses Prepared"),
    ("exclusive-page-limit", "<= MAX_PHYS_PAGE;", "< MAX_PHYS_PAGE;",
     "highest physical page accepted"),
    ("skip-64k-boundary", "if (req->boundary && start / req->boundary != end / req->boundary)",
     "if (0)", "64 KB crossing skipped"),
    ("skip-4gb-boundary", "(uint64_t)base + (uint64_t)pages * PAGE <= FOUR_GB;",
     "1;", "XMS crossing 4 GB rejected"),
    ("skip-address-limit", "(start & (req->alignment - 1)) || end > req->last_address",
     "(start & (req->alignment - 1))", "address limit constrains last byte"),
    ("ignore-alignment", "(start & (req->alignment - 1)) || end > req->last_address",
     "end > req->last_address", "alignment uses physical base"),
    ("exhaustion-is-invalid", "    return EXHAUSTED;\n}\n\n/* The pinned helper",
     "    return INVALID;\n}\n\n/* The pinned helper",
     "DMA exhaustion preserves cursor and output"),
    ("heap-exceeds-grant", "bytes > pool->heap_bytes - pool->heap_used",
     "bytes > pool->heap_bytes - pool->heap_used + PAGE",
     "heap exhaustion preserves offset"),
    ("accept-unfitting-rung", "trace_fits(rung, set))\n            return rung;",
     "(set->dma_count != 0))\n            return rung;",
     "rung matches capacity and controller trace"),
    ("stop-before-decline", "    run.events[run.count++] = DECLINE;\n"
     "        run.events[run.count++] = DOS_STOP;",
     "    run.events[run.count++] = DOS_STOP;\n"
     "        run.events[run.count++] = DECLINE;",
     "no rung declines before DOS stop and hardware access"),
    ("ignore-short-grant", "vmm_grant < run.rung->vmm_pages ||",
     "vmm_grant == 0 ||", "short Device_Init grant declines before hardware access"),
    ("reuse-freed-dma", "    (void)pool;\n    (void)phys;",
     "    pool->dma_next = (phys - pool->dma_base) / PAGE;",
     "DMA free does not recycle pages"),
    ("forget-keep", "    pool->keep = 1;", "    pool->keep = 0;",
     "keep holds entire XMS block while heap is released"),
)


def run_model(cc, work, source, expected=None, watcom=False):
    exe = work / (MODEL.stem + (".exe" if watcom else ""))
    env = dict(os.environ, TMPDIR=str(work), TEMP=str(work), TMP=str(work))
    if watcom:
        command = [cc, "-q", "-bt=nt", "-l=nt", "-wx", "-we", "-za99",
                   "-fe=" + str(exe), str(source)]
    else:
        command = [cc, *[], "-std=c99", "-pedantic", "-Wall", "-Wextra", "-Werror",
                   source, "-o", exe]
    subprocess.run(command, cwd=work, env=env, check=True, timeout=60)
    result = subprocess.run([exe], cwd=work, capture_output=True, text=True, timeout=10)
    if expected is None:
        if result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        print(result.stdout.strip(), flush=True)
    elif result.returncode != 1 or "FAIL " + expected not in result.stderr.splitlines():
        raise SystemExit(f"{work.name}: expected {expected}, got "
                         f"exit {result.returncode}\n{result.stdout}{result.stderr}")
    else:
        print(f"{work.name} rejected: {expected}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="gcc")
    parser.add_argument("--watcom", action="store_true")
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    run_model(args.cc, work, MODEL, watcom=args.watcom)
    original = MODEL.read_text(encoding="ascii")
    for name, old, new, expected in ALTERATIONS:
        if original.count(old) != 1:
            raise SystemExit(f"{name}: expected one source match")
        folder = work / name
        folder.mkdir(exist_ok=True)
        source = folder / MODEL.name
        source.write_bytes(original.replace(old, new).replace("\n", "\r\n").encode("ascii"))
        run_model(args.cc, folder, source, expected, watcom=args.watcom)
    print(f"enhpoolalt: {len(ALTERATIONS)} altered copies rejected")


if __name__ == "__main__":
    main()
