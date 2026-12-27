#!/usr/bin/env python3
"""Exercise the DOS worker and its sound request slot with an instrumented engine."""

import argparse
import subprocess
from pathlib import Path


def section(source, start, end):
    first = source.index(start)
    return source[first:source.index(end, first)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    parser.add_argument("--api", type=Path, required=True)
    parser.add_argument("--class", dest="classes", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--target", choices=("nt", "linux"), default="nt")
    args = parser.parse_args()

    root = Path(__file__).resolve().parents[2]
    worker = args.worker.read_text(encoding="ascii")
    api = args.api.read_text(encoding="ascii")
    abi = (root / "src/dos/rdcutest.h").read_text(encoding="ascii")
    slot = section(abi, "struct rdcu_req {", "#define RDCU_RQ_DONE")
    slot += abi[abi.index("#define RDCU_RQ_DONE"):].splitlines()[0] + "\n"
    # the switch the dispatch asks about where sound is left out (/NOSND)
    slot += next(line for line in abi.splitlines() if line.startswith("#define RDCU_SW_NOSND ")) + "\n"
    # Only the shell block and its layout checks belong in the audio harness.
    slot_end = "static struct rdcu_apish *sh;\n"
    slot += section(api, "struct rdcu_apish {", slot_end) + slot_end
    dispatch = "#ifdef RDCU_DOS_AUDIO\n" + section(api, "static int aud_engine_call", "static u32 audio_key")
    dispatch += section(api, "/* Record 0035, section 14.7: the bridge's host side. */", "void rdcu_api_serve(void)")
    first = api.index("void rdcu_api_serve(void)")
    # the flag the serve sets, declared beside the records set (rdcu_api_volset)
    dispatch += "static int api_on_worker;\n" + api[first:api.index("\n}", first) + 3]
    work_body = section(worker, "void rdcu_usb_pass(void)", "/* ---- PCI Express hot plug")
    work_body += section(worker, "void __cdecl rdcu_work_body(void)", "static void work_fresh")

    variants = (
        ("normal", "", "", ""),
        ("init", "    rdcu_audio_start();", "",
         "worker init before controller start"),
        ("request", "        rdcu_api_serve();               /* the interface's call",
         "        /* the interface's call",
         "worker serves the request, then the controllers, then audio"),
        ("poll", "    rdcu_audio_poll();", "",
         "worker polls the engine in its pass"),
        ("ticks", "if (audio_pass_ticks > w.budget_ticks) audio_step_overruns++;", "",
         "worker measures and charges the audio pass"),
        ("shutdown", "if (audio_stop) {\n            rdcu_audio_stop();",
         "if (audio_stop) {",
         "worker closes stream before engine shutdown and release"),
        ("outside", "if (aud_engine_call(r->fn)) {\n                r->status",
         "if (aud_engine_call(r->fn)) {\n                aeng_poll();\n                r->status",
         "engine entered on worker"),
        ("direct", "if (aud_engine_call(r->fn)) {\n                r->status",
         "if (0) {\n                r->status",
         "direct request refused without dispatch"),
        ("nested", "static struct winring *aud_ring(u32 addr)\n{\n    unsigned i;",
         "static struct winring *aud_ring(u32 addr)\n{\n    unsigned i;\n    (void)aeng_ctl(1, 0, 0);",
         "engine calls do not overlap"),
        ("ring", "return aud_ring_check(&aud_pending, 0);", "return NULL;",
         "engine open resolves the validated ring"),
        ("nosnd", "if ((rdcu_own & RDCU_SW_NOSND) && ", "if (0 && ",
         "sound left out is refused without dispatch"),
    )
    for name, old, new, assertion in variants:
        directory = args.work.resolve() / name
        directory.mkdir(parents=True, exist_ok=True)
        if old and (dispatch.count(old) + work_body.count(old) != 1):
            raise ValueError("expected one alteration for " + name)
        for file, source in (("audslot.inc", slot), ("audapi.inc", dispatch), ("audwork.inc", work_body)):
            if old:
                source = source.replace(old, new)
            (directory / file).write_bytes(source.replace("\n", "\r\n").encode("ascii"))
        exe = directory / ("audworker.exe" if args.target == "nt" else "audworker")
        subprocess.run([
            "wcl386", "-q", f"-bt={args.target}", f"-l={args.target}",
            "-DRDCU_DOS_AUDIO", "-DRDCU_API_V09=1", f"-I{root / 'src/include'}", f"-I{root / 'src/common'}",
            f"-I{args.classes.resolve() / 'src/class/audio'}",
            f"-I{directory}", f"-fe={exe}", str(Path(__file__).with_name("audworker.c")),
        ], cwd=directory, check=True)
        run = subprocess.run([str(exe)], cwd=directory, capture_output=True, text=True)
        if run.returncode != bool(assertion) or (
                assertion and "audworker: FAIL " + assertion not in run.stdout.splitlines()):
            print(name, run.returncode, run.stdout, run.stderr)
            return 1
        print(name, run.returncode, assertion)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
