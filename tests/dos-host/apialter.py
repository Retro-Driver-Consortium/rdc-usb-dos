#!/usr/bin/env python3
"""Build altered rdcuapi.c copies for the API model (record 0045, slice 1)."""

import argparse
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar


ALTERATIONS = (
    ("0.11 published with the flag on", "in.version = RDCU_API_VERSION;", "in.version = 11;"),
    ("0.8 published with the flag on", "in.version = RDCU_API_VERSION;", "in.version = 8;"),
    ("segment wrap", "len > 0x10000UL - offset", "len > 0x10000UL"),
    ("below the BIOS data area", "*first < 0x500 || end > 0x100000UL", "end > 0x100000UL"),
    ("above 1 MB", "*first < 0x500 || end > 0x100000UL", "*first < 0x500"),
    ("excluded address class", "kind == RDCU_API_ADDRESS_UMB", "kind != RDCU_API_ADDRESS_CONVENTIONAL"),
    ("allocated UMB refused", "kind == RDCU_API_ADDRESS_UMB", "kind == RDCU_API_ADDRESS_CONVENTIONAL"),
    ("aliased request overlap", "payload < request + RDCU_REQ_BYTES", "r->buf == mem->request"),
    ("reserved request word", "if (r->rsv) return 0;", "if (0) return 0;"),
    ("tree ID high word", "r->arg0 >= RDCU_ID_HC", "(r->arg0 & 0xFFFFUL) >= RDCU_ID_HC"),
    ("handle marker", "else if (!(r->arg0 & RDCU_USB_HANDLE_BIT))", "else if (!r->arg0)"),
    ("endpoint zero", "(ep & 0x0F) != 0", "ep != 0"),
    ("endpoint reserved bits", "(ep & ~0x8FUL) == 0", "(ep & ~0xFFUL) == 0"),
    ("CLOSE unused argument", "return !r->arg1 && !r->arg2 && !r->buf && !r->buflen;",
     "return !r->arg2 && !r->buf && !r->buflen;"),
    ("capacity without buffer", "!!r->buf == !!r->buflen", "!r->buf || r->buflen"),
    ("CONTROL ceiling", "r->buflen <= RDCU_USB_CONTROL_MAX", "r->buflen <= 65535UL"),
    ("READQ direction", "usb_ep(r->arg1) && (r->arg1 & 0x80)", "usb_ep(r->arg1)"),
    ("POLL reserved flag", "!(r->arg2 & ~((unsigned long)RDCU_USB_POLL_LARGE))", "1"),
    ("CANCEL zero ticket", "return r->arg1 && !r->arg2", "return !r->arg2"),
    ("BENCH reserved field", "bench == NULL || bench->reserved", "bench == NULL"),
    ("BENCH count bound", "bench->count > 65535UL", "bench->count > 65536UL"),
    ("BENCH timeout bound", "bench->timeout_ms > RDCU_USB_TIMEOUT_MAX", "bench->timeout_ms > 65535UL"),
    ("BENCH depth bound", "bench->depth > 8", "bench->depth > 9"),
    ("bounded start admitted", "if (mem->bounded)", "if (0)"),
    ("bounded start loses detail", "            r->retlen = 5;", "            r->retlen = 0;"),
    ("ticket poll sent to cancel", "return rdcu_xfer_poll(r, buf, mem->bounded);",
     "return rdcu_xfer_cancel(r);"),
    ("reserved word of any function", "if (used >= 0 && (r->rsv ||", "if (used >= 0 && (0 ||"),
    ("unused arg0", "(!(used & 1) && r->arg0)", "0"),
    ("unused arg1", "(!(used & 2) && r->arg1)", "0"),
    ("unused arg2", "(!(used & 4) && r->arg2)", "0"),
    ("needed size", "r->retlen = need;\n", "r->retlen = 0;\n"),
)

AUDIO_ALTERATIONS = (
    ("audio list query", "if (out == NULL) return RDCU_E_OK;", "if (out == NULL) return RDCU_E_NODEV;"),
    ("audio short list", "if (r->buflen < r->retlen) return RDCU_E_SMALL;",
     "if (r->buflen < r->retlen) return RDCU_E_OK;"),
    ("audio device number", "out->id = (unsigned char)i;", "out->id = 0;"),
    ("audio gone state", "out->gone = a->gone;", "out->gone = 0;"),
    ("audio capture rate", "a->out.rate ? a->out.rate : a->in.rate", "a->out.rate"),
    ("audio open direction", "(r->arg0 >> 8) & 1,", "0,"),
    ("audio control value", "aeng_ctl(r->arg0, r->arg1, r->arg2)", "aeng_ctl(r->arg0, r->arg1, 0)"),
    ("audio mixer rejects reserved selector bits without saving", "r->arg1 & ~RDCU_AUD_SET", "r->arg1 & 0xFFFF"),
    ("audio mixer save", "if (status == WINE_OK && set) rdcu_api_audsave", "if (status == WINE_OK && !set) rdcu_api_audsave"),
    ("audio device mute", "rdcu_audio_mute((int)dev, r->arg2 != 0);", "(void)dev;"),
    ("audio device mute inverted", "rdcu_audio_mute((int)dev, r->arg2 != 0);", "rdcu_audio_mute((int)dev, r->arg2 == 0);"),
    ("audio device mute on any control", "set && (r->arg1 & ~RDCU_AUD_SET) == RDCU_MX_MUTE)", "set)"),
    ("audio device mute on a read", "set && (r->arg1 & ~RDCU_AUD_SET) == RDCU_MX_MUTE)", "(r->arg1 & ~RDCU_AUD_SET) == RDCU_MX_MUTE)"),
    ("audio MIDI length", "(msg[0] & 0xE0) == 0xC0", "(msg[0] & 0xE0) == 0xE0"),
    ("MIDI buffer requirement", "if (len > 0xFFFFUL || (len && b == NULL)) return RDCU_E_BADARG;",
     "if (len > 0xFFFFUL) return RDCU_E_BADARG; if (!b) len = 0;"),
    ("MIDI queue refusal", "return (unsigned short)aeng_dev_midi((int)(r->arg0 & 0xFF), b, (int)len);",
     "return (unsigned short)(aeng_dev_midi((int)(r->arg0 & 0xFF), b, (int)len) & ~4);"),
    ("sound bad arguments stay bad functions", "return status == WINE_BADFN ? RDCU_E_BADARG : status;",
     "return status;"),
    ("audio MIDI count", "r->retlen = (unsigned long)n;", "r->retlen = 0;"),
)


FLAG_OFF_ALTERATIONS = (
    ("0.9 published with the flag off", "in.version = RDCU_API_VERSION;", "in.version = 9;"),
    ("generic family enabled", "return RDCU_API_V09 ? usb_stub", "return 1 ? usb_stub"),
    ("reserved code accepted", "    default:\n        return RDCU_E_BADFN;\n    }\n}",
     "    default:\n        return r->fn == RDCU_USB_RESERVED_LAST ? RDCU_E_OK : RDCU_E_BADFN;\n    }\n}"),
    ("return length kept for generic family", "    r->retlen = 0;",
     "    if (r->fn < RDCU_FN_USB_OPEN || r->fn > RDCU_USB_RESERVED_LAST) r->retlen = 0;"),
)


# The apimodel assertion each altered copy must fail; a label not listed
# names its own assertion.
ASSERTIONS = {
    "0.11 published with the flag on": "INFO: the version word at +0 matches the flag",
    "0.8 published with the flag on": "INFO: the version word at +0 matches the flag",
    "segment wrap": "range wraps segment",
    "below the BIOS data area": "range BDA",
    "above 1 MB": "range crosses 1 MB",
    "excluded address class": "range EMS",
    "allocated UMB refused": "range allocated UMB",
    "aliased request overlap": "range aliased request overlap",
    "reserved request word": "request reserved word",
    "tree ID high word": "IDENT high-word ID",
    "handle marker": "CLOSE unmarked handle",
    "endpoint zero": "XFER EP0",
    "endpoint reserved bits": "XFER endpoint reserved bit",
    "CLOSE unused argument": "CLOSE arg1 unused",
    "capacity without buffer": "CONTROL OUT missing pointer",
    "CONTROL ceiling": "CONTROL oversized",
    "READQ direction": "READQ OUT",
    "POLL reserved flag": "invalid POLL flag precedes revoked handle",
    "CANCEL zero ticket": "zero CANCEL ticket precedes revoked handle",
    "BENCH reserved field": "BENCH reserved word",
    "BENCH count bound": "BENCH count above word",
    "BENCH timeout bound": "BENCH timeout",
    "BENCH depth bound": "BENCH depth above eight",
    "bounded start admitted": "a bounded start needs the worker",
    "bounded start loses detail": "a bounded start needs the worker",
    "ticket poll sent to cancel": "ticket-zero POLL renews",
    "reserved word of any function": "function 0030h with rsv not 0: RDCU_E_BADARG, nothing done",
    "unused arg0": "function 0030h with arg0 not 0: RDCU_E_BADARG, nothing done",
    "unused arg1": "function 0030h with arg1 not 0: RDCU_E_BADARG, nothing done",
    "unused arg2": "function 0030h with arg2 not 0: RDCU_E_BADARG, nothing done",
    "needed size": "INFO with no buffer: RDCU_E_SMALL, retlen the bytes needed",
    "sound bad arguments stay bad functions": "audio mixer rejects reserved selector bits without saving",
    "audio list query": "audio device size query",
    "audio short list": "audio short list is atomic",
    "audio device number": "audio whole device list",
    "audio gone state": "audio list retains the removed device and reports every field",
    "audio capture rate": "audio list retains the removed device and reports every field",
    "audio open direction": "audio open returns stream number",
    "audio control value": "audio control forwards stream and value",
    "audio mixer save": "audio mixer returns value",
    "audio device mute": "an unmute reaches the device's own mute",
    "audio device mute inverted": "an unmute reaches the device's own mute",
    "audio device mute on any control": "a volume leaves the device's own mute",
    "audio device mute on a read": "reading the mute leaves the device's own",
    "audio MIDI length": "audio short MIDI to synthesizer",
    "MIDI buffer requirement": "audio MIDI length requires a buffer",
    "MIDI queue refusal": "audio full MIDI queue returns busy",
    "audio MIDI count": "audio MIDI input returns bytes",
    "0.9 published with the flag off": "INFO: the version word at +0 matches the flag",
    "generic family enabled": "0.8 refuses generic function",
    "reserved code accepted": "0.8 refuses generic function",
    "return length kept for generic family": "0.8 refuses generic function",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(parser)
    parser.add_argument("--audio", action="store_true")
    parser.add_argument("--flag-off", action="store_true", help="test the 0.8 comparison dispatch")
    parser.add_argument("--src", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("cmd", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.cmd[1:] if args.cmd[:1] == ["--"] else args.cmd
    if not command:
        parser.error("a compile command is required")
    work = args.work.resolve()
    original = args.src.read_text(encoding="ascii")
    alterations = AUDIO_ALTERATIONS if args.audio else FLAG_OFF_ALTERATIONS if args.flag_off else ALTERATIONS

    def one(item):
        number, (label, old, new) = item
        if old not in original:
            print("apialter: missing source for " + label)
            return 1
        directory = work / ("%02d" % number)
        directory.mkdir(parents=True, exist_ok=True)
        src = directory / "rdcuapi.c"
        exe = directory / ("apimodel.exe" if os.name == "nt" else "apimodel")
        src.write_bytes(original.replace(old, new).encode("ascii"))
        cmd = [part.format(src=src, exe=exe, dir=directory) for part in command]
        built = altpar.run(cmd, cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if built.returncode:
            print("apialter: %s failed to build\n%s" % (label, built.stdout.decode("ascii", "replace")))
            return 1
        run = altpar.run([str(exe)], cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        expected = ASSERTIONS.get(label, label)
        failure = ("apimodel: FAIL " + expected).encode("ascii")
        if run.returncode != 1 or failure not in run.stdout.splitlines():
            print("apialter: %s did not fail %s (exit %d)" % (label, expected, run.returncode))
            print(run.stdout.decode("ascii", "replace"))
            return 1
        return 0

    results = altpar.run_ordered(one, list(enumerate(alterations, 1)), altpar.jobs_from(args))
    if results is None:
        return 130
    bad = sum(bool(result) for result in results)
    print("apialter: %d altered copies, %d missed" % (len(alterations), bad))
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main())
