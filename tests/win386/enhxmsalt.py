"""Build and run the XMS hand-over fixture and its altered copies."""

import argparse
import os
from pathlib import Path
import subprocess


MODEL = Path(__file__).resolve().with_name("enhxmsmodel.c")

ALTERATIONS = (
    ("drop-chain", "    dos->offer.previous_chain = dos->prior_chain;",
     "    dos->offer.previous_chain = 0;", "offer links prior startup chain"),
    ("stale-generation", "active == dos->offer.generation && active == generation",
     "active == dos->offer.generation && generation != 0",
     "stale generation cannot release the DMA reservation"),
    ("release-retained", "            if (proof[i] == RETAINED)",
     "            if (proof[i] == UNKNOWN)",
     "explicit retention keeps the XMS lock"),
    ("skip-lock", "    if (!lock_dma(dos, input))",
     "    if (!input->lock_ok && !lock_dma(dos, input))",
     "offer holds separate DMA with DOS stopped"),
    ("free-live", "            if (proof[i] == UNKNOWN)\n                return;",
     "            if (proof[i] == UNKNOWN)\n                break;",
     "DMA release requires proof for every controller"),
    ("leave-running", "    dos_stop(dos);",
     "    if (dos->decline == NO_DECLINE)\n        dos_stop(dos);",
     "decline stops DOS controllers and keeps USB off in Windows"),
    ("high-base", "base < DMA_LIMIT && bytes <= DMA_LIMIT - base",
     "bytes <= DMA_LIMIT - base", "base above 4 GB rejected"),
    ("wrap-range", "base < DMA_LIMIT && bytes <= DMA_LIMIT - base",
     "base < DMA_LIMIT", "wrapping range rejected"),
    ("empty-size", "bytes != 0 && bytes <= UINT32_MAX",
     "bytes <= UINT32_MAX", "zero size rejected"),
    ("unaligned-base", " && base % PAGE == 0", "", "unaligned base rejected"),
    ("unaligned-length", " && bytes % PAGE == 0", "", "unaligned length rejected"),
    ("address-mismatch", "base != input->physical_base || ", "",
     "preflight records internal decline"),
    ("skip-rung", "if (!input->rung_fits)", "if (!input->rung_fits && !input->alloc_ok)",
     "preflight records internal decline"),
    ("wrong-target", "if (!input->target_matches)",
     "if (!input->target_matches && !input->alloc_ok)",
     "preflight records internal decline"),
    ("trust-missing-proof", "        if (!trustworthy)",
     "        if (!trustworthy && proof[0] == UNKNOWN)",
     "DMA release requires proof for every controller"),
    ("restart-fenced", "            if (proof[i] == FENCED)",
     "            if (proof[i] == UNKNOWN)",
     "DMA release requires proof for every controller"),
    ("restart-win", "    if (!dos->win_only) {", "    if (1) {",
     "decline return starts DOS afresh unless WIN"),
)


def run_model(cc, work, source, expected=None, watcom=False):
    exe = work / (MODEL.stem + (".exe" if watcom else ""))
    env = dict(os.environ, TMPDIR=str(work), TEMP=str(work), TMP=str(work))
    if watcom:
        command = [cc, "-q", "-bt=nt", "-l=nt", "-wx", "-we", "-za99",
                   "-fe=" + str(exe), str(source)]
    else:
        command = [cc, *["-m32"], "-std=c99", "-pedantic", "-Wall", "-Wextra", "-Werror",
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
        source.write_text(original.replace(old, new), encoding="ascii", newline="\r\n")
        run_model(args.cc, folder, source, expected, watcom=args.watcom)
    print(f"enhxmsalt: {len(ALTERATIONS)} altered copies rejected")


if __name__ == "__main__":
    main()
