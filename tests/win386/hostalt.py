"""Run the Win386 host model against the linked pump and altered adapter files."""

import argparse
from pathlib import Path
import runpy
import subprocess


ROOT = Path(__file__).resolve().parents[2]
ADAPTER = ROOT / "src/vxd"
MODEL = ROOT / "tests/win386/hostmod.c"
FAKE = MODEL.with_name("vxdfake.h")

ALTERATIONS = (
    ("wait-for-global-event", "rdcvexec.c", "complete = 0;\n        tail = pump_pass",
     "complete = 0;\n        if (!qualified) goto expired;\n        tail = pump_pass",
     "rdcv_pump_until(request_done, NULL, NULL, 0) == 1"),
    ("unchecked-slot", "rdcuvexe.c", "? &work_slots[slot] : NULL",
     "? &work_slots[slot] : &work_slots[0]", "!rdcu_exec_can_power(RDCU_VXD_CONTROLLERS)"),
    ("inclusive-dma-limit", "rdcuvpol.c", "#define MAX_PHYSICAL_PAGE 0x100000UL",
     "#define MAX_PHYSICAL_PAGE 0xFFFFFUL", "highest == 0x100000 && dma_flags == 15"),
    ("lose-wake", "rdcuvexe.c", "    current = NULL;",
     "    current = NULL;\n    job->wake = 0;",
     "rdcv_pump_until(request_done, NULL, NULL, 0) == 1"),
    ("early-timeout", "rdcuvexe.c", "        job->deadline = at;",
     "        job->deadline = at - 1;", "rdcu_exec_can_power(0) && oneshot.delay == 3"),
    ("lose-root-port-deadline", "rdcuvexe.c", "        job->has_deadline = 1;",
     "        job->has_deadline = 0;", "rdcu_exec_can_power(0) && oneshot.delay == 3"),
    ("deadline-on-the-wrong-clock", "rdcuvexe.c", "    return rdcv_ms() + left;",
     "    return left + RdcuSvcClockMs();", "oneshot.delay == 1"),
    ("deadline-by-the-pump-alone", "rdcuvexe.c", " || due(RdcuSvcClockMs(), job->not_before))", " || 1)",
     "RdcuSvcClockMs() - asked"),
    ("free-retained", "rdcuvpol.c", "if (page < 0 || (pool->map[page] & DMA_KEPT))",
     "if (page < 0)", "!rdcu_pool_dma_drop(&pool, second) && handles[1]"),
    ("dock-takes-the-computer-s-share", "rdcuvpol.c", "plugged && share < pool->dma_pages ?", "plugged && share > pool->dma_pages ?",
     "rdcu_pool_dma_for(&dock, &page, &phys, 1) != NULL && phys >= end"),
    ("dock-s-window-s-place-not-carried", "rdcuvpol.c", "page += (int)first;", "page += (int)(first - first);",
     "rdcu_pool_dma_for(&dock, &page, &phys, 1) != NULL && phys >= end"),
    ("ignore-cancel", "rdcuvexe.c", "    if (!rdcv_on_work_stack() ||",
     "    cancel = NULL;\n    if (!rdcv_on_work_stack() ||",
     "waited == RDCU_WAIT_CANCELLED"),
)


def pool_trace(path, args):
    # The DOS host's start, no stream open (tests/dos-host/poolsplit.py).
    split = runpy.run_path(str(ROOT / "tests/dos-host/poolsplit.py"))
    model = split["Model"](str(ROOT), str(args.core_tree), str(args.class_tree), str(args.wcl),
                           args.host, str(path.parent / "poolsizes"))
    rows = ["static const RDCU_VPOOL_BLOCK dos_dma[] = {"]
    rows.extend(f"    {{ {size}, {align}, {boundary}UL }}," for size, align, boundary in model.dma_blocks())
    rows += ["};", "static const RDCU_POOL_NEED dos_trace = {",
             f"    {model.heap_peak()}, ARRAY_SIZE(dos_dma), dos_dma", "};", ""]
    path.write_text("\n".join(rows), encoding="ascii")


def build(wcl, host, target, core, switch, work, trace, altered):
    work.mkdir(parents=True, exist_ok=True)
    exe = work / ("hostmod.exe" if host == "nt" else "hostmod")
    # Watcom's Linux stack check uses the process stack bounds. The pump
    # calls C on its own stacks, so disable the check for this model.
    stack_options = ["-s"] if host == "linux" else []
    executor = work / "rdcvexec.c"
    if not executor.exists():
        executor = core / executor.name
    subprocess.run([
        wcl, "-q", "-bt=" + host, "-l=" + host, *stack_options, "-wx", "-we",
        "-fi=" + str(FAKE), "-dRDCU_VMM_TARGET=" + target,
        "-i=" + str(work), "-i=" + str(ADAPTER),
        "-i=" + str(core), "-i=" + str(trace), "-fe=" + exe.name,
        str(MODEL), str(executor), str(switch),
    ], cwd=work, check=True, timeout=60)
    result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=15)
    if altered is None:
        if result.returncode:
            raise SystemExit(f"{target} model failed: {result.stdout}{result.stderr}")
        print(result.stdout.strip(), flush=True)
    elif result.returncode != 1 or altered not in result.stderr:
        raise SystemExit(f"{target} {work.name}: expected {altered}, got "
                         f"exit {result.returncode}: {result.stdout}{result.stderr}")
    else:
        print(f"{target} {work.name} rejected: {result.stderr.strip()}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", required=True)
    parser.add_argument("--host", choices=("nt", "linux"), required=True)
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--core-tree", type=Path, required=True)
    parser.add_argument("--class-tree", type=Path, required=True)
    parser.add_argument("--switch", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    pool_trace(work / "pooltrace.h", args)
    for target in ("0x0300", "0x030A"):
        folder = work / target
        build(args.wcl, args.host, target, args.core, args.switch, folder, work, None)
        for name, source, old, new, expected in ALTERATIONS:
            folder_source = args.core if source == "rdcvexec.c" else ADAPTER
            altered = (folder_source / source).read_text(encoding="ascii")
            if altered.count(old) != 1:
                raise SystemExit(f"{source}: expected one match for {name}")
            copy = folder / name
            copy.mkdir(exist_ok=True)
            (copy / source).write_text(altered.replace(old, new), encoding="ascii")
            build(args.wcl, args.host, target, args.core, args.switch, copy, work, expected)


if __name__ == "__main__":
    main()
