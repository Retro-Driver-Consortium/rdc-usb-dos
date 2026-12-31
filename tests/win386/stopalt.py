"""Run the start, stop and fence model on the pinned helpers, and its altered copies."""

import argparse
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
VXD = ROOT / "src/vxd"
MODEL = Path(__file__).with_name("stopmod.c")
FAKE = MODEL.with_name("stopfake.h")
UNITS = ("rdcuvexe.c", "rdcuvstp.c", "rdcuvirq.c", "rdcuvsvc.c", "rdcuvsyn.c", "rdcuvrun.c", "rdcuvpol.c")
CLASS_HOST = "rdcuclch.c"
SCENARIOS = ("clean", "early-exit", "exit-in-start", "no-tsc", "timer-held", "parked", "stuck",
             "suspended-start", "core-fails", "core-gone", "core-keeps", "core-keeps-page", "start-fails", "kept", "halt-unproved", "unfenced",
             "fatal", "late", "waits", "changed", "bind-refused", "sync", "sync-refused", "sync-timeout",
             "sync-at-exit", "moved",
             "dock-clean", "dock-pulled", "dock-moved", "planar-pulled", "dock-core-fails", "dock-core-gone", "dock-gone-before-start",
             "dock-pulled-in-start", "dock-start-fails", "dock-pulled-in-stop", "dock-pulled-at-exit",
             "dock-pulled-unflushed", "stick-pulled-unflushed", "dock-pulled-other-unflushed", "nvme-only", "dock-silent", "dock-start-unfenced", "dock-no-memory", "xhci", "route-owed", "bios-owned", "swapped", "hurry", "unflushed", "caught-up", "timed-work")
# /IRQ is Windows 3.1x's alone.
IRQ_SCENARIOS = ("irq", "irq-refused", "irq-storm", "irq-fatal", "irq-mask-owed", "irq-stays-open", "irq-opened-late",
                 "irq-never-masked")
# Windows 3.0 alone: its clock's unit and the count of milliseconds made for the cores.
WIN30_CLOCK = "rdcuvtim.c"
WIN30_SCENARIOS = ("clock", "clock-no-tsc", "slow-timer")
WIN30_ALTERATIONS = {
    "the-system-time-for-the-cores": ("rdcuvsvc.c", "    if (rdcv_tsc_per_ms()) {", "    if (0) {",
                                      "(fake_us - began) / 1000", "clock"),
    "a-clock-that-goes-back": (WIN30_CLOCK, "    if ((s32)(now - last) > 0)", "    if (now != last)",
                               "(s32)(ms - last) >= 0", "clock-no-tsc"),
    "a-sleep-that-counts-a-period-caught-up-on-30": ("rdcuvexe.c", "    if (ms && !rdcv_tsc_per_ms())", "    if (0)",
                                                     "fake_us - before >= asked[i] * 1000", "caught-up"),
    "a-late-pump-for-nothing": ("rdcuvexe.c", "took > piece + 1 ? took - 1 : piece;", "took > piece + 1 ? piece : piece;",
                                "fake_us - before < 560000UL", "slow-timer"),
    "too-fine-a-resolution": ("rdcuvsvc.c", "return rdcv_tsc_per_ms() ? 2 : 16;", "return rdcv_tsc_per_ms() ? 2 : 1;",
                              "start->ClockResolutionMs ==", "no-tsc"),
}

# name: (unit, text, replacement, the check that must fail, scenario)
ALTERATIONS = {
    "xhci-s-queue-held-down": ("rdcuvrun.c", "slot->type == 3 ? settings : settings_held;", "settings_held;",
                               "start->Settings[RDCU_SET_ISO_QUEUE_MS].Value ==", "xhci"),
    "no-port-routing": ("rdcuvrun.c", "            rdcu_vpsw_bind(&slot->host, ctl);\n", "            ;\n",
                        "routed == 1", "xhci"),
    "route-owed-ignored": ("rdcuvstp.c", "if (rdcu_vpsw_owed(host)) {", "if (0) {",
                           "block.result.terminal == RDHO_EXIT_RETAIN", "route-owed"),
    "a-dock-that-ends-usb-when-it-fails": ("rdcuvsvc.c", "    if (rdcu_host_droppable(host)) {\n        host->lost = 1;",
                                           "    if (0) {\n        host->lost = 1;",
                                           "block.result.phase == RDHO_RUNNING", "dock-core-fails"),
    "no-look-before-the-pass": ("rdcuvstp.c", "            result = drop(row);", "            result = 1;",
                                "ordered == 1 && order[0] == 1", "dock-pulled"),
    "one-that-keeps-its-memory-left-on": ("rdcuvstp.c", "row->host->dma_kept && row->host->bme_off && ", "0 && ",
                                          "block.result.phase == RDHO_EXIT", "core-keeps"),
    "one-that-keeps-a-page-taken-out": ("rdcuvstp.c", "row->host->dma_kept && row->host->bme_off && ", "row->host->dma_kept && ",
                                        "block.result.phase == RDHO_RUNNING", "core-keeps-page"),
    "one-gone-by-its-registers-left-on": ("rdcuvstp.c", "        if (row->host->gone == RDCU_CANCEL_GONE)", "        if (0)",
                                          "ordered == 1 && order[0] == 1", "core-gone"),
    "a-dock-gone-by-its-registers-left-on": ("rdcuvstp.c", "        if (row->host->gone == RDCU_CANCEL_GONE)", "        if (0)",
                                             "ordered == 1 && order[0] == 1", "dock-core-gone"),
    "a-moved-window-not-looked-at": ("rdcuvsvc.c", "    return rdcu_row_gone(&rdcu_offered.pci[host->row]);",
                                     "    return !rdcu_row_present(&rdcu_offered.pci[host->row]);",
                                     "ordered == 1 && order[0] == 1", "dock-moved"),
    "a-failed-dock-left-on-memory": ("rdcuvstp.c", "        if (RdcuSvcBusMasterOff(host) != RDCU_OK)\n            return -1;",
                                     "", '!(fake_fn[0].cfg[1] & 4)', "dock-core-fails"),
    "a-failed-dock-start-not-fenced": ("rdcuvsvc.c", "        if (RdcuSvcBusMasterOff(host) == RDCU_OK) {\n",
                                       "        if (1) {\n", "block.result.terminal == RDHO_EXIT_RETAIN",
                                       "dock-start-unfenced"),
    "all-ones-with-the-slot-full-taken-as-gone": ("rdcuvsvc.c", "rdcu_row_slot_full(row) ? RDCU_E_FAILED : RDCU_OK", "RDCU_OK",
                                                  "block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done",
                                                  "dock-silent"),
    "nvme-only-never-run": ("rdcuvrun.c", "(!slot_count && !nvme_taken)", "!slot_count",
                            "block.result.phase == RDHO_RUNNING", "nvme-only"),
    "another-disk-s-cache-excused-by-the-dock": ("rdcuvstp.c", "failed || !flushed || !offer_is_ours()",
                                                 "failed || !offer_is_ours()",
                                                 "block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done",
                                                 "dock-pulled-other-unflushed"),
    "a-dock-s-cache-that-ends-usb": ("rdcuvstp.c", "failed || !flushed ||", "failed || flushed != 1 ||",
                                     "block.result.terminal == RDHO_EXIT_SAFE", "dock-pulled-unflushed"),
    "a-pulled-stick-s-cache-that-ends-usb": ("rdcuvstp.c", "failed || !flushed ||", "failed || flushed != 1 ||",
                                             "block.result.terminal == RDHO_EXIT_SAFE", "stick-pulled-unflushed"),
    "a-sleep-that-counts-a-period-caught-up": ("rdcuvexe.c", "    if (ms && !rdcv_tsc_per_ms())", "    if (0)",
                                               "fake_us - before >= asked[i] * 1000", "caught-up"),
    "a-class-sleep-that-counts-a-period-caught-up": (CLASS_HOST, "    ms = rdcu_clock_span(ms);\n    for (;;) {\n        if (ChCancelled(host))",
                                                     "    for (;;) {\n        if (ChCancelled(host))",
                                                     "fake_us - before >= asked[i] * 1000", "caught-up"),
    "a-class-wait-that-counts-a-period-caught-up": (CLASS_HOST, "    ms = rdcu_clock_span(ms);\n    for (;;) {\n        /*",
                                                    "    for (;;) {\n        /*",
                                                    "fake_us - before >= asked[i] * 1000", "caught-up"),
    "timed-work-that-counts-a-period-caught-up": ("rdcuvexe.c", "job->not_before += rdcu_clock_span(1) - 1;", ";",
                                                  "fake_us - wait_began >= 50000", "timed-work"),
    "a-lock-left-out-of-the-times": ("rdcuvexe.c", "    u32 flags = rdcv_lock();\n\n    if (flags & INTERRUPTS_ENABLED)\n        span_begin(&if_off);", "    u32 flags = rdcv_lock();\n",
                                     'figure_of("interrupts off us") + 250 >= 4000', "clean"),
    "a-pass-without-its-end": ("rdcuvexe.c", "        span_end(&slice, &longest_slice);", "        slice.unit = 0;", 'figure_of("pass us")', "clean"),
    "a-timer-read-high-byte-first": ("rdcuvexe.c", "    count = inb(0x40);\n    count |= (u32)inb(0x40) << 8;", "    count = (u32)inb(0x40) << 8;\n    count |= inb(0x40);",
                                     'figure_of("timer counts")', "clean"),
    "the-shortest-timer-count": ("rdcuvexe.c", "    if (count > longest_timer)", "    if (!longest_timer || count < longest_timer)",
                                 'figure_of("timer counts") + 1300 > TIMER_COUNTS', "clean"),
    "a-stall-on-the-clock": ("rdcuvsvc.c", "{ rdcv_udelay(us); }",
                             "{ u32 t = rdcv_ms(); while (rdcv_ms() - t < us / 1000 + 1) ; }",
                             "fake_us - before >= stalls[i]", "caught-up"),
    "forget-the-flush": ("rdcuvstp.c", "        flushed = rdcu_vdisk_flush();", "        flushed = 1;",
                         "closes == 1 && flushes == 1", "clean"),
    "flush-while-stopping": ("rdcuvstp.c", "    pending = running = 1;", "    pending = running = 1;\n    flushed = rdcu_vdisk_flush();",
                             "!rdcu_stop_pending() && (!created || !ctls[0].host->cancel)", "clean"),
    "clean-without-the-flush": ("rdcuvstp.c", "failed || !flushed || !offer_is_ours()",
                                "failed || !offer_is_ours()",
                                "block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done && closes == 1", "unflushed"),
    "accept-a-moved-window": ("rdcuvsvc.c", "        !rdcu_row_matches(row))", "        0)",
                              '(dock() || is("planar-pulled"))', "moved"),
    "no-bus-master-grant": ("rdcuvrun.c", "start.Caps |= RDCU_CAP_XHCI_RESTORE_BME;", ";",
                            "block.result.pci[1] == RDHO_STARTED", "xhci"),
    "refuse-a-firmware-controller": ("rdcuvsvc.c", "    command |= kind == RDCU_WINDOW_IO ? 1 : 2;",
                                     "    if (command & 4)\n        return RDCU_E_REFUSED;\n    command |= kind == RDCU_WINDOW_IO ? 1 : 2;",
                                     "block.result.pci[1] == RDHO_STARTED", "bios-owned"),
    "write-to-a-swapped-function": ("rdcuvsvc.c", "if (!rdcu_row_present(&rdcu_offered.pci[host->row])) {", "if (0) {",
                                    "command(ctl->host, 6) == RDCU_E_GONE", "swapped"),
    "cancel-lost-in-the-last-piece": ("rdcuvexe.c", "return cancel && *cancel ? RDCU_WAIT_CANCELLED : RDCU_WAIT_TIMED_OUT;",
                                      "return RDCU_WAIT_TIMED_OUT;",
                                      "RdcuSvcSleep(ctls[0].host, 5) == RDCU_WAIT_CANCELLED", "waits"),
    "ignore-class-refusal": ("rdcuvsvc.c", "status = rdcu_poll_bind_classes(host, ctl) ? RDCU_OK : RDCU_E_REFUSED;",
                             "(void)rdcu_poll_bind_classes(host, ctl);\n    status = RDCU_OK;",
                             "block.result.phase == RDHO_EXIT", "bind-refused"),
    "input-after-the-stop": ("rdcuvexe.c", "    if (!rdcu_stop_pending())\n        rdcu_vinput_class_tick();", "    rdcu_vinput_class_tick();",
                             "!rdcu_stop_pending()", "clean"),
    "reuse-a-pending-request": ("rdcuvsyn.c", "if (host->request || host->dma_kept ||", "if (host->dma_kept ||",
                                "sync_held && !pending", "sync-timeout"),
    "copy-after-a-time-out": ("rdcuvsyn.c", "result == 1 && request->outcome == REQUEST_DONE", "(result | 1)",
                              "== RDCU_E_CANCELLED", "sync-timeout"),
    "leak-the-guard": ("rdcuvsyn.c", "end_guard:\n    (void)rdcv_sync_end();", "end_guard:",
                       "sync_held", "sync-refused"),
    "fail-on-a-cancelled-cancel": ("rdcuvstp.c", "status != RDCU_OK && status != RDCU_E_CANCELLED", "status != RDCU_OK",
                                   "block.result.terminal == RDHO_EXIT_SAFE", "sync-at-exit"),
    "no-limit": ("rdcuvstp.c", "rdcu_clock_span(RDCU_STOP_MS)", "10 * RDCU_STOP_MS",
                 "fake_us - before >= RDCU_STOP_MS", "stuck"),
    "safe-after-time-out": ("rdcuvstp.c", "    if (result != 1) {", "    if (result != 1) {\n        failed = 0;\n        publish(1, RDCU_OK);",
                            "block.result.terminal == RDHO_EXIT_RETAIN", "stuck"),
    "skip-drain": ("rdcuvstp.c", "while (RdcuCtlWork(ctl, &next) != RDCU_WORK_IDLE) {", "while (0) {",
                   "ctl->step == 2", "clean"),
    "move-a-polled-controller": ("rdcuvstp.c", "if (host->irq_mode != RDCU_IRQ_NONE)", "if (1)",
                                 "block.result.terminal == RDHO_EXIT_SAFE", "xhci"),
    "accept-an-unproved-halt": ("rdcuvstp.c", "halted = RdcuCtlStop(ctl, RDCU_FALSE) == RDCU_TRUE;",
                                "(void)RdcuCtlStop(ctl, RDCU_FALSE);\n    halted = 1;",
                                "block.result.terminal == RDHO_EXIT_RETAIN", "halt-unproved"),
    "free-kept": ("rdcuvstp.c", "host->request || host->dma_kept || host->kept", "host->request || host->kept",
                  "ctl->step == 6 && !ctl->host->dma_kept", "kept"),
    "halt-taken-as-proved": ("rdcuvstp.c", "if (!halted || status != RDCU_OK)", "(void)halted;\n    if (status != RDCU_OK)",
                             "block.result.terminal == RDHO_EXIT_RETAIN", "halt-unproved"),
    "give-up-the-others": ("rdcuvstp.c", "        else\n            failed = 1;\n        rows[i].busy = 0;",
                           "        else {\n            failed = 1;\n            break;\n        }\n        rows[i].busy = 0;",
                           "block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done && ordered == 2", "kept"),
    "fence-by-the-empty-list": ("rdcuvstp.c", "host->fenced = RdcuSvcBusMasterOff(host) == RDCU_OK;",
                                "host->fenced = rdcv_contain(generation, NULL) == RDCV_OK;",
                                "!(rdcv_pci_raw(bdf >> 8, (bdf >> 3) & 31, bdf & 7, 4) & 4)", "core-fails"),
    "fence-not-read-back": ("rdcuvstp.c", "host->fenced = RdcuSvcBusMasterOff(host) == RDCU_OK;",
                            "(void)RdcuSvcBusMasterOff(host);\n        host->fenced = 1;",
                            "block.result.pci[i] == (is(\"unfenced\") ? RDHO_UNFENCED : RDHO_FENCED)", "unfenced"),
    "fence-one-only": ("rdcuvstp.c", "        if (!host || rows[i].clean)\n            continue;\n        host->gone",
                       "        if (!host || rows[i].clean || i)\n            continue;\n        host->gone",
                       "block.result.pci[0] == RDHO_FENCED", "core-fails"),
    "halt-beside-the-stop": ("rdcuvstp.c", "if (halt && !rows[i].busy)", "if (halt)",
                             "!ctls[is(\"stuck\") ? 0 : 1].halts", "stuck"),
    "halt-at-a-fatal-exit": ("rdcuvstp.c", "retain(RDCU_E_FAILED, 0);", "retain(RDCU_E_FAILED, 1);",
                             "!halt_seen && !ordered", "fatal"),
    "fail-an-early-exit": ("rdcuvstp.c", "rows[i].host && !rows[i].busy && rows[i].host->cancel", "rows[i].host && rows[i].host->cancel",
                           "RdcuSvcSleep(ctl->host, 20) == RDCU_WAIT_ELAPSED", "exit-in-start"),
    "start-while-stopping": ("rdcuvrun.c", "i < slot_count && !rdcu_stop_pending(); ++i", "i < slot_count; ++i",
                             "block.result.terminal == RDHO_EXIT_SAFE", "exit-in-start"),
    "bus-master-while-stopping": ("rdcuvsvc.c", "(host->cancel != RDCU_CANCEL_NONE && offset <= 4", "(0 && offset <= 4",
                                  "command(ctl->host, 6) == RDCU_E_REFUSED", "clean"),
    "stop-on-a-late-pass": ("rdcuvexe.c", "        late_logged = 1;", "        late_logged = 1;\n        rdcu_stop_request(RDCU_E_FAILED);",
                            "lines(\"served late\") == 1 && !rdcu_stop_pending()", "late"),
    "log-each-late-pass": ("rdcuvexe.c", " && !late_logged)", ")", "lines(\"served late\") == 1", "late"),
    "wait-a-heartbeat-each-step": ("rdcuvexe.c", "(hurry ? 1 : job->defer_period", "(job->defer_period",
                                    "looks >= 100", "hurry"),
    "short-wait": ("rdcuvexe.c", "        ms -= piece < ms ? piece : ms;", "        ms -= ms > 100 ? 2 * piece : piece < ms ? piece : ms;",
                   "fake_us - before >= asked[i] * 1000", "waits"),
    "leave-a-line-open": ("rdcuvsvc.c", "    if (end == text || end[-1] != '\\n')\n        rdcv_log(\"\\n\");\n", "",
                          "an end", "waits"),
    "end-a-line-twice": ("rdcuvsvc.c", "    if (end == text || end[-1] != '\\n')\n", "", "an end", "waits"),
    "deaf-wait": ("rdcuvexe.c", "    if (!rdcv_on_work_stack() ||", "    cancel = NULL;\n    if (!rdcv_on_work_stack() ||",
                  "RdcuSvcSleep(ctls[0].host, 1000) == RDCU_WAIT_CANCELLED", "waits"),
    "trust-the-helpers'-span": ("rdcuvirq.c", "    for (s = 0; !refused && s < RDCU_VXD_CONTROLLERS; ++s)\n",
                                "    {\n#include \"rdcvtime.h\"\n        RDCV_RESERVATION r;\n"
                                "        refused |= rdcv_irq_span_begin(0, &r) != RDCV_OK;\n    }\n"
                                "    for (s = 0; !refused && s < RDCU_VXD_CONTROLLERS; ++s)\n",
                                "ctls[i].claimed == 1", "irq"),
    "forget-to-plan": ("rdcuvrun.c", "    (void)rdcu_irq_plan(block);\n", "", "start->IrqMode ==", "irq"),
    "keep-the-handler-past-close": ("rdcuvstp.c", "        status = rdcu_irq_disconnect(host);", "        status = RDCU_OK;",
                                    "!with_irq() || ctl->host->slot ||", "irq"),
    "disconnect-with-a-mask-owed": ("rdcuvstp.c", "        status = RdcuCtlDelivery(ctl, RDCU_IRQ_NONE);",
                                    "        (void)RdcuCtlDelivery(ctl, RDCU_IRQ_NONE);",
                                    "ctl->delivery == RDCU_IRQ_NONE", "irq-mask-owed"),
    "leave-the-line-open-at-a-fatal-end": ("rdcuvstp.c", "    rdcu_irq_settle();\n", "", "slave_mask & IRQ_BIT", "irq-fatal"),
    "safe-with-an-open-line": ("rdcuvstp.c", "        if (rows[i].host && !rdcu_irq_proved(rows[i].host)) {", "        if (0) {",
                               "block.result.terminal == RDHO_EXIT_RETAIN", "irq-opened-late"),
    "owe-no-mask-for-a-polled-start": ("rdcuvirq.c", "        if (lines[line].handle && (lines[line].rows",
                                       "        if (slot_line[host->slot] && lines[line].handle && (lines[line].rows",
                                       "!with_irq() || ctl->host->slot ||", "irq-never-masked"),
    "dirty-pages": ("rdcuvpol.c", "        ptr[i] = 0;", "        ptr[i] = ptr[i];", "ctl->ring && !*(u32 *)ctl->ring", "clean"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", required=True)
    parser.add_argument("--host", required=True, choices=("nt", "linux"))
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--class-tree", type=Path, required=True)
    parser.add_argument("--switch", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    for target, scenarios, alterations in (("0x030A", SCENARIOS + IRQ_SCENARIOS, ALTERATIONS),
                                           ("0x0300", SCENARIOS + WIN30_SCENARIOS, WIN30_ALTERATIONS)):
        check(args, target, scenarios, alterations)


def check(args, target, scenarios, alterations):
    base = args.work.resolve() / target
    units = {unit: VXD / unit for unit in UNITS}
    units[CLASS_HOST] = ROOT / "src/adapt" / CLASS_HOST
    if target == "0x0300":
        units[WIN30_CLOCK] = ROOT / "src/win386" / WIN30_CLOCK
    suffix = ".exe" if args.host == "nt" else ""
    wcc = Path(args.wcl).with_name("wcc386" + Path(args.wcl).suffix)
    folders = [VXD, ROOT / "src/include", args.core / "src/include", args.core / "hostlib/vxd",
               args.core / "tests/host", *(ROOT / "src" / name for name in ("adapt", "common", "dos", "win386")),
               *(args.class_tree / name for name in
                 ("src/include", "src/common", "src/basic/hid", "src/basic/storage"))]
    options = ["-q", "-bt=" + args.host, "-dRDCU_TEST_TRANSFER", "-dRDCU_POLL_CLASSES",
               "-dRDCU_WIN386_INPUT", "-dRDCU_VMM_TARGET=" + target, *("-i=" + str(folder) for folder in folders)]
    base.mkdir(parents=True, exist_ok=True)

    def compile_unit(source, out, warnings=("-we", "-wx")):
        renamed = ["-dvmm_system_time=windows_30_time", "-dvtd_real_time=no_vtd_time"] if source.name == WIN30_CLOCK else []
        subprocess.run([str(wcc), *options, *renamed, "-s", *warnings, "-dRDCV_WIN3", "-fi=" + str(FAKE),
                        "-fo=" + str(out), str(source)], cwd=out.parent, check=True, timeout=60)

    # The model keeps the core's fakes out of the warnings of this repository's rules.
    subprocess.run([str(wcc), *options, *(["-s"] if args.host == "linux" else []), "-od",
                    "-fo=" + str(base / "stopmod.obj"), str(MODEL)], cwd=base, check=True, timeout=60,
                   stdout=subprocess.DEVNULL)
    for unit, source in units.items():
        compile_unit(source, base / (unit[:-2] + ".obj"))

    def link(folder, altered=None):
        exe = folder / ("stopmod" + suffix)
        objects = [altered if altered and altered.stem == unit[:-2] else base / (unit[:-2] + ".obj")
                   for unit in units]
        subprocess.run([str(args.wcl), "-q", "-bt=" + args.host, "-l=" + args.host, "-fe=" + str(exe),
                        str(base / "stopmod.obj"), *map(str, objects), str(args.switch.resolve())],
                       cwd=folder, check=True, timeout=60)
        return exe

    exe = link(base)
    for scenario in scenarios:
        subprocess.run([str(exe), scenario], check=True, timeout=60)
    print(f"stop model on the pinned helpers ({target}): {len(scenarios)} scenarios passed", flush=True)
    for name, (unit, old, new, expected, scenario) in alterations.items():
        folder = base / name
        folder.mkdir(exist_ok=True)
        text = units[unit].read_text(encoding="ascii")
        if text.count(old) != 1:
            raise SystemExit(f"{name}: expected one place to alter in {unit}")
        (folder / unit).write_text(text.replace(old, new), encoding="ascii")
        compile_unit(folder / unit, folder / (unit[:-2] + ".obj"), ("-w0",))
        copy = link(folder, folder / (unit[:-2] + ".obj"))
        result = subprocess.run([str(copy), scenario], capture_output=True, text=True, timeout=60)
        if result.returncode != 1 or expected not in result.stderr:
            raise SystemExit(f"{name}: expected {expected}: exit {result.returncode} {result.stderr}")
        print(f"{name}: rejected by {result.stderr.strip()}", flush=True)


if __name__ == "__main__":
    main()
