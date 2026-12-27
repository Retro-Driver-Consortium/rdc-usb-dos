"""Run the /IRQ model on src/vxd/rdcuvirq.c and altered copies that it must reject.

Record 0010, sections 20.3, 22.4 and 22.11. Each alteration's text must occur
exactly once. The copy is written into its own folder, which comes first on
the include path, so the model's include of rdcuvirq.c takes the copy.
"""

import argparse
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
VXD = ROOT / "src/vxd"
MODEL = Path(__file__).with_name("irqmod.c")
FAKE = MODEL.with_name("vxdfake.h")

ALTERATIONS = {
    "switch-before-handler": ((
        ("    rdcu_vpicd_unmask(l->handle);\n    for (s = 0;", "    for (s = 0;"),
        ("            to_polling(l, s);\n        }\n    }\n}\n",
         "            to_polling(l, s);\n        }\n    }\n    rdcu_vpicd_unmask(l->handle);\n}\n"),
    ), "the line is virtualized, its handlers published and unmasked before LINE"),
    "connect-before-all-started": ((
        ("l->state == LINE_VIRTUAL && l->attached == l->rows", "l->state == LINE_VIRTUAL && l->attached"),
    ), "a line connects only after all its controllers start"),
    "virtualize-twice": ((
        ("    if (l->state == LINE_PLANNED) {\n        handle",
         "    if (l->state == LINE_PLANNED || l->state == LINE_VIRTUAL) {\n        handle"),
    ), "each line is virtualized once"),
    "credit-poll-as-irq": ((
        ("        if (!(l->live & (1UL << s)))\n            (void)RdcuCtlInterrupt(ctl);",
         "        (void)RdcuCtlInterrupt(ctl);"),
    ), "a live controller's interrupt entry is not polled"),
    "suppress-polling-deadline": ((
        ("    RdcuCtlDeferred(ctl);\n}", "    if (s == RDCU_VXD_CONTROLLERS)\n        RdcuCtlDeferred(ctl);\n}"),
    ), "deferred service continues under LINE"),
    "poll-without-exclusion": ((
        ("        u32 flags = rdcv_lock();", "        u32 flags = cpu_save_cli();"),
        ("        rdcv_unlock(flags);", "        cpu_restore(flags);"),
    ), "a polled controller's entry is polled under the handler's exclusion"),
    "drop-handler-with-mask-owed": ((
        ("    if (RdcuCtlDelivery(slot_ctl[slot], RDCU_IRQ_NONE) != RDCU_OK)\n        return;",
         "    (void)RdcuCtlDelivery(slot_ctl[slot], RDCU_IRQ_NONE);"),
    ), "a refused LINE asks NONE and keeps the handler until NONE proves the masks"),
    "ack-foreign-dispatch": ((
        ("    if (!l)\n        return 0;", "    if (!l) {\n        ++depth;\n        rdcu_vpicd_eoi(handle);\n        --depth;\n"
         "        return 0;\n    }"),
    ), "a foreign dispatch gets no EOI and touches no controller"),
    "eoi-before-mask": ((
        ("    /* Before the EOI, so that", "    rdcu_vpicd_eoi(l->handle);\n    /* Before the EOI, so that"),
        ("    }\n    rdcu_vpicd_eoi(l->handle);\n    --depth;", "    }\n    --depth;"),
    ), "a refused dispatch touches no controller and masks before the EOI"),
    "touch-hardware-on-refusal": ((
        ("for (s = 0; !refused && s < RDCU_VXD_CONTROLLERS; ++s)", "for (s = 0; s < RDCU_VXD_CONTROLLERS; ++s)"),
    ), "a line masked by a dispatch at its unmask switches no controller on"),
    "trust-vpicd's-mask-in-the-handler": ((
        ("        if (!pic_masked(line))\n            pic_close(line);\n",
         "        if (!l->handle)\n            pic_close(line);\n"),
    ), "a line VPICD left open is closed at the PIC before the EOI"),
    "eoi-on-an-open-line": ((
        ("            rdcu_stop_request(RDCU_E_FAILED);\n            --depth;\n            return 1;\n",
         "            rdcu_stop_request(RDCU_E_FAILED);\n"),
    ), "a line that no mask closes gets no EOI, and USB is ended"),
    "leave-the-interrupt-in-service-after-the-stop": ((
        ("    mask_line(l);\n    end_owed(l);\n", "    mask_line(l);\n"),
    ), "the stop ends the interrupt of a line that no mask closed"),
    "leave-the-interrupt-in-service-after-the-fence": ((
        ("            end_owed(&lines[line]);\n", ""),
    ), "the fence ends the interrupt of a line that no mask closed"),
    "end-the-interrupt-again": ((
        ("        l->eoi_owed = 0;\n", ""),
    ), "the interrupt kept in service is ended once"),
    "open-line-without-an-end": ((
        ("            rdcu_stop_request(RDCU_E_FAILED);\n", ""),
    ), "a line that no mask closes gets no EOI, and USB is ended"),
    "owe-nothing-for-a-polled-start": ((
        ("        if (lines[line].handle && (lines[line].rows", "        if (slot_line[host->slot] && lines[line].handle && (lines[line].rows"),
    ), "a line VPICD gave owes its mask where its controllers are polled too"),
    "leak-interrupt-depth": ((
        ("    rdcu_vpicd_eoi(l->handle);\n    --depth;", "    rdcu_vpicd_eoi(l->handle);\n    if (!refused)\n        --depth;"),
    ), "delivery moves in clean control"),
    "no-interrupt-depth": ((
        ("    ++depth;\n    refused", "    refused"),
        ("    rdcu_vpicd_eoi(l->handle);\n    --depth;\n", "    rdcu_vpicd_eoi(l->handle);\n"),
    ), "the end of interrupt comes with the handler still counted"),
    "dos-unclaimed-limit": ((
        ("++l->unclaimed >= RDCU_IRQ_UNCLAIMED", "++l->unclaimed >= 2000UL"),
    ), "a storm nobody claims masks the line within 8 dispatches"),
    "no-unclaimed-limit": ((
        ("++l->unclaimed >= RDCU_IRQ_UNCLAIMED", "++l->unclaimed >= 0xFFFFFFFFUL"),
    ), "a storm nobody claims masks the line within 8 dispatches"),
    "count-claims-as-unclaimed": ((
        ("        ++l->claims;\n        l->unclaimed = 0;", "        ++l->claims;"),
    ), "unclaimed dispatches below the limit keep the line"),
    "no-burst-limit": ((
        (" || ++l->burst >= RDCU_IRQ_BURST;", ";"),
    ), "a line masked by a dispatch at its unmask switches no controller on"),
    "never-start-the-burst-again": ((
        ("        l->burst = 0;\n", ""),
    ), "a busy line that lets the pump run stays"),
    "serve-after-the-end": ((
        (" || rdcu_stop_terminal()", ""),
    ), "a dispatch once USB has ended touches no controller"),
    "settle-in-clean-control-only": ((
        ("        if (lines[line].handle) {\n            mask_line", "        if (lines[line].handle && clean_control()) {\n            mask_line"),
    ), "settle masks the line in any context"),
    "settle-an-unowned-line": ((
        ("        if (lines[line].handle) {\n            mask_line", "        if (lines[line].rows) {\n            mask_line"),
    ), "settle leaves a line that was never virtualized alone"),
    "move-delivery-while-stopping": ((
        ("    if (!clean_control() || rdcu_stop_pending())\n        return;\n    for", "    if (!clean_control())\n        return;\n    for"),
    ), "no line connects once a stop is pending"),
    "trust-vpicd's-record": ((
        ("!l->handler && pic_masked((unsigned)(l - lines));", "!l->handler;"),
    ), "a line VPICD gave owes its mask where its controllers are polled too"),
    "disconnect-one-masks-line": ((
        ("    if (remaining)\n        return RDCU_OK;\n", "    (void)remaining;\n"),
    ), "the first controller's disconnect succeeds"),
    "proof-without-none": ((
        ("l->state == LINE_MASKED && !l->handler && pic_masked", "l->state == LINE_MASKED && pic_masked"),
    ), "settle masks without claiming the NONE proof"),
    "virtualize-unknown-owner": ((
        ("            if (row->irq_owner != RDHO_IRQ_EXCLUSIVE)\n                continue;",
         "            if (row->irq_owner > RDHO_IRQ_EXCLUSIVE)\n                continue;"),
    ), "a line of unknown or foreign real-mode ownership stays polled"),
    "virtualize-xhci-line": ((
        ("            if (row->type == TYPE_XHCI ||\n                (row->disposition",
         "            if ((row->disposition"),
    ), "a line with an xHCI stays polled"),
    "share-with-unowned-function": ((
        ("(row->disposition != RDHO_RELEASED && row->disposition != RDHO_CANDIDATE))",
         "row->disposition == RDHO_EXCLUDED)"),
    ), "a line shared with a function Windows does not own stays polled"),
    "touch-foreign-vxd-line": ((
        ("        if (!handle) {", "        if (!handle && (handle = 0x4B, 0)) {"),
    ), "a foreign VxD's line stays polled and untouched"),
    "start-line-unmasked": ((
        ("    rdcu_vpicd_mask(l->handle);\n    bit = 1UL << host->slot;", "    bit = 1UL << host->slot;"),
    ), "a controller on the line starts with LINE behind a masked line and a published handler"),
    "start-without-mask-proof": ((
        ("    if (l->state != LINE_VIRTUAL || !pic_masked(line)) {", "    if (l->state != LINE_VIRTUAL || pic_masked(line) > 1) {"),
    ), "a start behind an unverified mask is polled"),
    "keep-handler-after-failed-start": ((
        ("    if (status != RDCU_OK) {\n        flags = cpu_save_cli();\n        l->handler &= ~bit;\n",
         "    if (status != RDCU_OK) {\n        flags = cpu_save_cli();\n"),
    ), "a failed start leaves the handler before Close"),
    "skip-none-after-start": ((
        ("    status = RdcuCtlDelivery(slot_ctl[host->slot], RDCU_IRQ_NONE);", "    status = RDCU_OK;"),
    ), "each controller stays polled until the line connects"),
    "switch-on-unproved-start": ((
        ("    if (status != RDCU_OK)\n        l->polled |= bit;\n", ""),
    ), "a start whose NONE failed is never switched on and stays polled"),
    "keep-live-after-failed-none": ((
        ("    l->live &= ~bit;\n    if (status != RDCU_OK)\n        l->polled |= bit;",
         "    if (status == RDCU_OK)\n        l->live &= ~bit;\n    if (status != RDCU_OK)\n        l->polled |= bit;"),
    ), "a start whose NONE fails is polled at once"),
    "switch-on-masked-line": ((
        ("        if (l->state != LINE_CONNECTED) {\n            cpu_restore(flags);\n            break;\n        }\n", ""),
    ), "a line masked by a dispatch at its unmask switches no controller on"),
    "leave-source-on-behind-mask": ((
        ("        } else if (l->state != LINE_CONNECTED) {", "        } else if (l->state != LINE_CONNECTED && !l->handle) {"),
    ), "a source switched on behind a line just masked is switched off at once"),
    "forget-refused-line": ((
        ("            l->live &= ~bit;\n            l->polled |= bit;\n", "            l->live &= ~bit;\n"),
    ), "a refused LINE's NONE is asked again"),
    "keep-live-behind-a-mask": ((
        ("    l->state = LINE_MASKED;\n    l->live = 0;\n", "    l->state = LINE_MASKED;\n"),
    ), "a stop polls the entries of a line a dispatch masked"),
    "say-it-each-time": ((
        ("            l->told = 1;\n", ""),
    ), "a line given up is logged once"),
}

# Read in the Windows 3.0 build: its link must never plan a line.
WIN30_ALTERATIONS = {
    "plan-on-windows-3-0": ((
        ("#if RDCU_VMM_TARGET == 0x030A\n    if (offer && offer", "#if 1\n    if (offer && offer"),
    ), "Windows 3.0 has no live /IRQ link"),
}


def build(args, target, work, source):
    work.mkdir(parents=True, exist_ok=True)
    exe = work / ("irqmod.exe" if args.host == "nt" else "irqmod")
    built = subprocess.run([str(args.wcl), "-q", "-bt=" + args.host, "-l=" + args.host, "-we", "-wx",
                    "-dRDCU_VMM_TARGET=" + target, "-fi=" + str(FAKE), "-i=" + str(source.parent),
                    "-i=" + str(VXD), "-i=" + str(ROOT / "src/include"),
                    "-i=" + str(args.core / "src/include"), "-i=" + str(args.core / "hostlib/vxd"),
                    "-fe=" + exe.name, str(MODEL)], cwd=work, capture_output=True, text=True, timeout=60)
    if built.returncode:
        raise SystemExit(f"{work.name}: build failed: {built.stdout}{built.stderr}")
    return subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=30)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wcl", type=Path, required=True)
    parser.add_argument("--host", required=True, choices=("nt", "linux"))
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    original = (VXD / "rdcuvirq.c").read_bytes().decode("ascii").replace("\r\n", "\n")
    rejected = 0
    for target, alterations in (("0x030A", ALTERATIONS), ("0x0300", WIN30_ALTERATIONS)):
        base = args.work.resolve() / target
        result = build(args, target, base / "baseline", VXD / "rdcuvirq.c")
        if result.returncode:
            raise SystemExit(f"{target} baseline: {result.stdout}{result.stderr}")
        print(f"{target} {result.stdout.strip()}", flush=True)
        for name, (edits, expected) in alterations.items():
            data = original
            for old, new in edits:
                if data.count(old) != 1:
                    raise SystemExit(f"{name}: {data.count(old)} matches for {old[:50]!r}")
                data = data.replace(old, new)
            work = base / name
            work.mkdir(parents=True, exist_ok=True)
            source = work / "copy" / "rdcuvirq.c"
            source.parent.mkdir(exist_ok=True)
            source.write_bytes(data.replace("\n", "\r\n").encode("ascii"))
            result = build(args, target, work, source)
            if result.returncode != 1 or f"FAIL {expected}," not in result.stderr:
                raise SystemExit(f"{target} {name}: expected {expected}, got exit "
                                 f"{result.returncode}: {result.stdout}{result.stderr}")
            print(f"{target} {name} rejected: {result.stderr.strip()}", flush=True)
            shutil.rmtree(work, ignore_errors=True)
            rejected += 1
    print(f"irq model: {rejected} altered copies rejected")


if __name__ == "__main__":
    main()
