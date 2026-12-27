#!/usr/bin/env python3
"""Read the DOS worker and audio binding edges, including altered copies."""
import argparse
import subprocess
from pathlib import Path


def function(text, head):
    at = text.index(head)
    return text[at:text.index("\n}\n", at) + 3]


def binding_text(dos):
    return (dos.parent / "adapt" / "rdcuaubd.inc").read_text(encoding="ascii")


def curve_check(args, work, binding):
    """The base's level curve against the engine's, every 1/100 dB; a copy that
    is one step too loud must fail."""
    engine = (args.classes / "src/class/audio/rdcuauen.c").read_text(encoding="ascii")
    ours = function(binding, "static u32 audio_linear(u32 cdb)")
    step = "n = cdb % 602 % 10"
    if ours.count(step) != 1:
        raise ValueError("curve alteration")
    test = """#include <stdio.h>
typedef unsigned long u32;
typedef unsigned __int64 u64;
%s%s
int main(void)
{
    u32 cdb, v, got;
    for (cdb = 0; cdb <= 13000; cdb++) {
        v = audio_linear(cdb);
        got = aeng_att_cdb(v);
        /* never louder; at most one mixer step (one linear value) below the
           loudest one that is not, or 0.2 dB where the linear steps are finer;
           below the last value the floor, -96 dB */
        if ((got < cdb && v > 1) ||
            (got > cdb + 20 && aeng_att_cdb(v + 2) >= cdb)) {
            printf("curve: %%lu gives %%lu (value %%lu)\\n", cdb, got, v);
            return 1;
        }
    }
    return 0;
}
"""
    curve = work / ("audcurve.exe" if args.target == "nt" else "audcurve")
    for label, body, want in (("curve", ours, 0), ("curve one step too loud", ours.replace(step, "n = 0"), 1)):
        source = test % (function(engine, "u32 aeng_att_cdb(u32 v)"), body)
        (work / "audcurve.c").write_bytes(source.replace("\n", "\r\n").encode("ascii"))
        subprocess.run(["wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx", "-we",
                        f"-fo={work}/", f"-fe={curve}", str(work / "audcurve.c")], cwd=work, check=True)
        result = subprocess.run([str(curve)], cwd=work, capture_output=True, text=True)
        print(label, result.returncode, result.stdout.strip())
        if result.returncode != want:
            return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--class", dest="classes", type=Path, required=True)
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--target", choices=("nt", "linux"), default="nt")
    args = parser.parse_args()
    dos = args.root / "src" / "dos"
    worker = (dos / "rdcuusbc.c").read_text(encoding="ascii")
    binding = (dos / "rdcuclb.c").read_text(encoding="ascii")
    shared = (args.root / "src/adapt/rdcuaubd.inc").read_text(encoding="ascii")
    binding = binding.replace('#include "rdcuaubd.inc"\n', shared)
    api = (dos / "rdcuapid.c").read_text(encoding="ascii")
    stop = worker[worker.index("static void apm_stop(void)\n{"):]
    cases = (
        ("Windows and APM stop before controller stop",
         stop[:stop.index("rdcu_hcc_stop_all(")], "rdcu_audio_quiesce();"),
        ("audio row registration", binding, "RdcuClCbRegister(&AudioRow)"),
        ("streaming interfaces claimed", binding, "RdcuClAcClaimInterfaces(dev, mask)"),
        ("class attach", binding, "RdcuAuClass.Attach("),
        ("class detach", binding, "RdcuAuClass.Detach("),
        ("bridge attach", binding, "RdcuAuBrAttach("),
        ("bridge detach", binding, "RdcuAuBrDetach("),
        ("bridge service", binding, "RdcuAuBrWork("),
        ("return uses retained identity", binding, "audio_same(&audio_slots[i].key, &key)"),
        ("mixer applied at arrival", binding, "rdcu_audio_restore(number);"),
        ("levels kept, then saved records, then the mute off", binding,
         "            audio_level_keep(slot, number);\n            if (a != NULL) a->mute = 0;\n"
         "            rdcu_audio_restore(number);\n            audio_unmute(slot, number);"),
        ("records set applied on the worker", api, "    if (api_on_worker) audio_restore_present();"),
        ("worker flag set around the worker's requests", api,
         "    api_on_worker = 1;\n#endif\n#if RDCU_API_V09\n    if (sh != NULL && sh->req.state == RDCU_RQ_TAKEN) serve(0);"),
        ("bridge charged to class pool", binding, "RdcuClMemAlloc(sizeof(*bridge))"),
    )
    failed = False
    for label, source, edge in cases:
        if source.count(edge) != 1 or edge in source.replace(edge, ""):
            print("audclass: FAIL " + label)
            failed = True
    if failed:
        return 1

    root = args.root.resolve()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    api = (dos / "rdcuapid.c").read_text(encoding="ascii")
    restore = api[api.index("static u32 audio_key"):api.index("void rdcu_audio_forget")]
    code = binding[binding.index("/* the binding's hooks"):binding.rindex("#endif")]
    start = api.index("void (*rdcu_audio_open_idle)")
    end = api.index("    } else if (r->fn == RDCU_FN_AUD_CTL)", start)
    code += api[start:end] + "    }\n    return RDCU_E_BADFN;\n}\n"
    bridge = (args.classes / "src/class/audio/rdcuaumb.c").read_text(encoding="ascii")
    adapter = (root / "src/adapt/rdcuclad.c").read_text(encoding="ascii")
    declarations = adapter[adapter.index("/* Record 0035, section 4."):adapter.index("RDCU_STATUS RdcuClAcIsoInfo")]
    observation = adapter[adapter.index("void RdcuClAcIsoTiming"):adapter.index("/* The core's callback of a part")]
    begin = adapter.index("    if (r == RDCU_OK && p->IsoRefillOwed)")
    refill = adapter[begin:adapter.index("    if (r == RDCU_E_FRAME", begin)]
    timing = declarations + observation + ("static void fixture_refill(RDCUCL_PIPE *p)\n{\n"
                                           "    RDCU_STATUS r = RDCU_OK;\n" + refill + "}\n")
    variants = (
        ("normal", "", ""),
        ("estimate label", 'RdcuClAcIsoEstimated ? "estimate" : "measured"', '"measured"'),
        ("measured label", 'RdcuClAcIsoEstimated ? "estimate" : "measured"', '"estimate"'),
        ("last completion", "late > RdcuClAcIsoLateMax", "TRUE"),
        ("last pass sample", "late > RdcuClAcIsoPassLate", "TRUE"),
        ("last refill", "elapsed > AdIsoRefill", "TRUE"),
        ("split cap", "queue.LimitMs = 128;", "queue.LimitMs = 150;"),
        ("raise queue", "/* Admit against", "plan->Queue++;\n    /* Admit against"),
        ("raise maximum", "/* Admit against", "plan->QueueMax++;\n    /* Admit against"),
        ("every retry logs", "if (slot->refused[dir] != reason)", "if (TRUE)"),
        ("different reason stays silent", "if (slot->refused[dir] != reason)",
         "if (!slot->refused[dir])"),
        ("latch stores only a flag", "slot->refused[dir] = reason;", "slot->refused[dir] = 1;"),
        ("shared direction latch", "    held = (plan->SpanUs",
         "    dir = 0;\n    held = (plan->SpanUs"),
        ("shared device latch", "struct audio_slot *slot = ctx;",
         "struct audio_slot *slot = ctx ? &audio_slots[0] : NULL;"),
        ("success leaves latch armed", "    slot->refused[dir] = 0;\n    return RDCUCL_OK;",
         "    return RDCUCL_OK;"),
        ("attach leaves output armed", "slot->refused[0] = slot->refused[1] = 0;\n        /* EHCI",
         "slot->refused[1] = 0;\n        /* EHCI"),
        ("attach leaves input armed", "slot->refused[0] = slot->refused[1] = 0;\n        /* EHCI",
         "slot->refused[0] = 0;\n        /* EHCI"),
        ("detach leaves both armed", "        slot->refused[0] = slot->refused[1] = 0;\n        slot->host",
         "        slot->host"),
        ("idle open leaves latch armed", "if (idle) rdcu_audio_open_idle(dev, dir);", "(void)idle;"),
        ("idle open clears both directions", "        slot->refused[dir] = 0;\n            return;",
         "        slot->refused[dir] = slot->refused[dir ^ 1] = 0;\n            return;"),
        ("busy open clears latch", "a && !aeng_busy(a, dir)", "a && (aeng_busy(a, dir), 1)"),
        ("failed open clears latch", "status = rdcu_api_call(r, ring);",
         "status = rdcu_api_call(r, ring); if (idle) rdcu_audio_open_idle(dev, dir);"),
        ("growth cap", "if (plan->QueueMax > fits) plan->QueueMax = fits;", ""),
        ("no page charge", "growth += (plan->TransferBytes - 1) / RDCU_PAGE_SIZE;", "growth += 0;"),
        ("queue past the grant", "if (plan->Queue > fits)", "if (FALSE)"),
        ("packet capacity", "plan->Capacity > info.MaxPacketBytes", "FALSE"),
        ("measured lateness refuses", "if (late > AUD_LATE_MS) late = AUD_LATE_MS;", ""),
        ("measured refill refuses", "if (refill > AUD_REFILL_MS) refill = AUD_REFILL_MS;", ""),
        ("strict timing bound", "held - restart - refill <= late", "held - restart - refill < late"),
        ("identity", "audio_same(&audio_slots[i].key, &key)", "fail_allocate"),
        ("port", "if (a->ports[i] != b->ports[i]) return 0;", "(void)i;"),
        ("claims", "&& d[6] == 2", ""),
        ("restore", "rdcu_audio_restore(number);", "(void)number;"),
        ("saved mute kept in the mix", "    if ((rec.mute != 0) != before) rdcu_audio_mute(number, rec.mute != 0);", "    (void)before;"),
        ("restore always writes the device", "    if ((rec.mute != 0) != before) rdcu_audio_mute", "    rdcu_audio_mute"),
        ("device mute never set", "(void)RdcuAuClMixer(slot->bridge->Audio, 0, RDCUAU_CL_MUTE, -1, 1, &value, NULL);",
         "(void)value;"),
        ("0 dB written at arrival", "slot->bridge->VolumeOwed[dir] = FALSE;", "(void)0;"),
        ("louder channel taken", "if (!channel || one < level) level = one;", "if (!channel || one > level) level = one;"),
        ("level not shown", "a->vol[dir ? MX_INGAIN : MX_MASTER] = value;", "(void)value;"),
        ("capture never unmuted", "(void)RdcuAuClMixer(slot->bridge->Audio, 1, RDCUAU_CL_MUTE, -1, 1, &off, NULL);", "(void)off;"),
        ("never unmuted", "if (a != NULL && !a->mute)", "if (a != NULL && a->mute == 2)"),
        ("saved mute unmuted", "if (a != NULL && !a->mute)", "if (a != NULL)"),
        ("device mute inverted", "LONG value = mute ? 1 : 0;", "LONG value = mute ? 0 : 1;"),
        ("records set not applied", "        if (a != NULL && !a->gone) rdcu_audio_restore(i);", "        (void)a;"),
        ("device mute on any device", "            slot->bridge->Glue.Dev.index != dev) continue;",
         "            (slot->bridge->Glue.Dev.index != dev && 0)) continue;"),
        ("gone", "rdcu_audio_forget(slot->bridge->Glue.Dev.index);", ""),
        ("allocation", "RdcuClMemAlloc(sizeof(*bridge))", "RdcuClMemAlloc(sizeof(*bridge) + 4096)"),
        ("midi registration", "(void)RdcuClCbRegister(&MidiRow);", "(void)&MidiRow;"),
        ("midi work", "delay = RdcuAuMbWork(slot->bridge);", "delay = 0xFFFFFFFFUL;"),
        ("midi retry", "RdcuClTimerAt(slot->host, delay);", "(void)delay;"),
        ("midi retention", "audio_same(&midi_slots[i].key, &key)", "!audio_same(&midi_slots[i].key, &key)"),
        ("midi whole message", "return 1;\n    for (i = 0; i < n; i++)", "return 0;\n    for (i = 0; i < n; i++)"),
        ("midi oversized message", "len > RDCU_AUMB_QUEUE)\n        return 2;",
         "len > RDCU_AUMB_QUEUE)\n        return 1;"),
        ("midi partial write", "p->Queue[i] = p->Queue[i + used];", "p->Queue[i] = p->Queue[i];"),
        ("midi detach", "RdcuAuMbDetach(slot->bridge);", "(void)slot->bridge;"),
        ("midi input", "p->InWanted = (BOOLEAN)(cmd == 1);", "p->InWanted = FALSE;"),
    )
    exe = work / ("audclass.exe" if args.target == "nt" else "audclass")
    assertions = {
        "raise queue": "DOS admission leaves the queue and growth limit unchanged",
        "raise maximum": "DOS admission leaves the queue and growth limit unchanged",
        "every retry logs": "the retry of a refused start is refused silently",
        "shared direction latch": "input has its own refusal latch",
        "shared device latch": "another device has its own refusal latch",
        "success leaves latch armed": "input failure logs again after success",
        "attach leaves output armed": "reattach clears the output latch",
        "attach leaves input armed": "reattach clears the input latch",
        "detach leaves both armed": "detach clears both refusal latches",
        "idle open leaves latch armed": "idle reopen logs another refusal",
        "idle open clears both directions": "reopen leaves the other direction armed",
        "busy open clears latch": "another owner keeps the latch armed",
        "no page charge": "xHCI counts a page crossing against the grant",
        "saved mute kept in the mix": "records set apply to a present device and its own mute",
        "restore always writes the device": "a record the engine already holds leaves the device",
        "device mute never set": "a mute the user sets reaches the device's own control",
        "device mute inverted": "a mute the user sets reaches the device's own control",
        "device mute on any device": "a mute for another device leaves this one",
        "0 dB written at arrival": "the device's volume is not written at arrival",
        "level not shown": "the engine shows the device's level",
        "least level left": "a device at its least is set 20 dB below full",
        "never unmuted": "a device without a saved mute is unmuted",
        "saved mute unmuted": "a muted record leaves the device muted",
        "records set not applied": "records set apply to a present device and its own mute",
        "failed open clears latch": "failed open leaves the latch armed",
        "estimate label": "growth refusal logs estimated timing",
        "measured label": "timing refusal logs measured timing",
        "measured lateness refuses": "a measured lateness does not refuse a later start",
        "measured refill refuses": "a start after a long idle time is admitted",
        "last completion": "late maximum survives a faster completion",
        "last pass sample": "pass lateness retains its peak after a faster completion",
        "last refill": "refill maximum survives a faster refill",
    }
    if curve_check(args, work, binding_text(dos)):
        return 1
    for label, old, new in variants:
        if old and code.count(old) + bridge.count(old) + timing.count(old) + restore.count(old) != 1:
            raise ValueError(label)
        timing_copy = timing.replace(old, new) if old else timing
        (work / "audtiming.inc").write_bytes(timing_copy.replace("\n", "\r\n").encode("ascii"))
        variant = code.replace(old, new) if old else code
        (work / "rdcuaumb.c").write_bytes(
            (bridge.replace(old, new) if old else bridge).replace("\n", "\r\n").encode("ascii"))
        restored = restore.replace(old, new) if old else restore
        (work / "audclass.inc").write_bytes((variant + restored).replace("\n", "\r\n").encode("ascii"))
        includes = [work, root / "src/include", root / "src/common", root / "src/adapt",
                    args.core.resolve() / "src/include"]
        includes += [args.classes.resolve() / "src" / part for part in ("include", "common", "class/audio", "class/midi")]
        subprocess.run([
            "wcl386", "-q", f"-bt={args.target}", f"-l={args.target}", "-wx", "-we",
            *(f"-I{path}" for path in includes), f"-fo={work}/", f"-fe={exe}",
            str(work / "rdcuaumb.c"),
            str(root / "tests/dos-host/audclass.c"), str(root / "src/common/rdcuini.c"),
        ], cwd=work, check=True)
        result = subprocess.run([str(exe)], cwd=work, capture_output=True, text=True)
        print(label, result.returncode, result.stdout.strip())
        if (result.returncode != int(bool(old)) or
                (label in assertions and assertions[label] not in result.stdout.splitlines())):
            print(result.stderr)
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
