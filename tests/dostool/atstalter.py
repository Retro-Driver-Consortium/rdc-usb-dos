#!/usr/bin/env python3
"""Run atsttest in isolated fixtures, with optional altered copies of the program."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import altpar  # noqa: E402

ALTERATIONS = [
    ("tone accepts half the rate", "        if (2UL * a->hz >= a->rate) return 0;",
     "        if (2UL * a->hz > a->rate) return 0;"),
    ("case-sensitive log command", 'equal(argv[1], "LOG")', '!strcmp(argv[1], "LOG")'),
    ("MIDI device 256 accepted", "a->dev = 255;\r\n        ARG(2, 0, 255, dev);",
     "a->dev = 255;\r\n        ARG(2, 0, 256, dev);"),
    ("recording beyond the WAV file limit", "0x7FFFFFFFUL - 44", "0xFFFFFFFFUL"),
    ("empty filename allowed", "return !a->file || *a->file;", "return 1;"),
    ("volume only in the left channel", "v | (v << 16)", "v"),
    ("wrong source bit", "1UL << i", "2UL << i"),
    ("mute accepts any value", "if (!number(argv[4], 0, 1, &v)) return 0;", "if (!number(argv[4], 0, 9, &v)) return 0;"),
    ("mute sets the master", "a->control = RDCU_MX_MUTE;", "a->control = RDCU_MX_MASTER;"),
    ("mute inverted", "                a->value = v;\r\n            } else {", "                a->value = !v;\r\n            } else {"),
    ("NODEV reported as an error", "if (status == RDCU_E_NODEV) return 0;", ""),
    ("partial device record taken", "bytes % RDCU_AUDDEV_BYTES || ", ""),
    ("oversized device reply taken", " || bytes / RDCU_AUDDEV_BYTES > max", ""),
    ("ring offsets do not wrap", "cursor & (AT_RINGDATA - 1UL)", "cursor"),
    ("ring use not bounded", "used > AT_RINGDATA ? AT_RINGDATA : (unsigned)used", "(unsigned)used"),
    ("read beyond the requested length", "if (left < n) n = (unsigned)left;", ""),
    ("partial frame transferred", "return n - n % align;", "return n;"),
    ("mixer percentage truncated", " + 32767", ""),
    ("MIDI bytes transposed", "((unsigned long)b << 8) | ((unsigned long)c << 16)",
     "((unsigned long)c << 8) | ((unsigned long)b << 16)"),
    ("drive-relative path lost", " || *path == ':'", ""),
    ("decimal range checked after 32-bit accumulation",
     "        if (digit > 9 || n > hi / 10 || (n == hi / 10 && digit > hi % 10)) return 0;\r\n"
     "        n = n * 10 + digit;\r\n    }\r\n    if (n < lo) return 0;",
     "        if (digit > 9) return 0;\r\n"
     "        n = (n * 10 + digit) & 0xFFFFFFFFUL;\r\n    }\r\n"
     "    if (n < lo || n > hi) return 0;"),
]
ECHO_CONTROLS = (
    "    while (owed[0] || owed[1]) {\r\n"
    "        for (group = 0; group < 2; group++) {\r\n"
    "            for (i = 0; i < 16; i++) {\r\n"
    "                unsigned channel = 1U << i;\r\n"
    "                if (!(owed[group] & channel)) continue;\r\n"
    "                if (rc_tick_past(limit, ticks()) >= ECHO_OUTPUT_TICKS)\r\n"
    "                    return st ? st : RDCU_E_BUSY;\r\n"
    "                stop = echo_once(RDCU_FN_AUD_MIDI, 0xFF,\r\n"
    "                                 at_midi((unsigned char)(0xB0 + i), controls[group], 0));\r\n"
    "                if (stop == RDCU_E_BUSY) continue;\r\n"
    "                owed[group] &= ~channel;\r\n"
    "                if (stop && (!st || st == RDCU_E_BUSY)) st = stop;\r\n"
    "            }\r\n"
    "        }\r\n"
    "        if (owed[0] || owed[1]) echo_wait(limit);\r\n"
    "    }\r\n"
)
ECHO_NOTES = (
    "    for (i = 0; i < 16; i++) {\r\n"
    "        if (!(notes->channels & (1U << i))) continue;\r\n"
    "        for (note = 0; note < 128; note++) {\r\n"
    "            if (!(notes->started[i][note / 8] & (1U << (note % 8)))) continue;\r\n"
    "            for (;;) {\r\n"
    "                if (rc_tick_past(limit, ticks()) >= ECHO_OUTPUT_TICKS)\r\n"
    "                    return st ? st : RDCU_E_BUSY;\r\n"
    "                stop = echo_once(RDCU_FN_AUD_MIDI, 0xFF,\r\n"
    "                                 at_midi((unsigned char)(0x80 + i), (unsigned char)note, 0));\r\n"
    "                if (stop != RDCU_E_BUSY) {\r\n"
    "                    if (stop && (!st || st == RDCU_E_BUSY)) st = stop;\r\n"
    "                    break;\r\n"
    "                }\r\n"
    "                echo_wait(limit);\r\n"
    "            }\r\n"
    "        }\r\n"
    "    }\r\n"
)
ALTER_DOS = [
    ("MIDI echo keeps running status across System Reset",
     "        if (byte >= 0xF8 && byte != 0xFF) continue;",
     "        if (byte >= 0xF8) continue;"),
    ("successful System Reset leaves the tracked pedals and notes held",
     "            if (byte == 0xFF && sent) {",
     "            if (byte == 0xFF && 0) {"),
    ("failed System Reset clears the tracked pedals and notes",
     "            if (byte == 0xFF && sent) {",
     "            if (byte == 0xFF) {"),
    ("MIDI echo clears all tracking at the end of a send containing System Reset",
     "            echo_track(&notes, b, len, !st);",
     "            echo_track(&notes, b, len, !st);\r\n"
     "            if (!st && memchr(b, 0xFF, len)) memset(&notes, 0, sizeof(notes));"),
    ("MIDI control cleanup keeps the first error even if busy",
     "                owed[group] &= ~channel;\r\n"
     "                if (stop && (!st || st == RDCU_E_BUSY)) st = stop;",
     "                owed[group] &= ~channel;\r\n"
     "                if (stop && !st) st = stop;"),
    ("MIDI Note Off cleanup keeps the first error even if busy",
     "                    if (stop && (!st || st == RDCU_E_BUSY)) st = stop;",
     "                    if (stop && !st) st = stop;"),
    ("busy MIDI output hides an input close I/O error",
     "    if (echo && st == RDCU_E_BUSY && close && close != RDCU_E_BUSY) st = 0;", ""),
    ("MIDI echo marks every channel status for All Sound Off",
     "            notes->status = byte == 0xFF ? 0 : byte;\r\n            notes->pending = 0;",
     "            notes->status = byte == 0xFF ? 0 : byte;\r\n            notes->pending = 0;\r\n"
     "            if (byte < 0xF0) notes->channels |= 1U << (byte & 15);"),
    ("MIDI cleanup reports a transient Note Off busy reply",
     "                if (stop != RDCU_E_BUSY) {\r\n"
     "                    if (stop && (!st || st == RDCU_E_BUSY)) st = stop;",
     "                if (!st) st = stop;\r\n                if (stop != RDCU_E_BUSY) {"),
    ("MIDI output cleanup leaves no time for close retries",
     "#define ECHO_OUTPUT_TICKS (ECHO_STOP_TICKS - 2U)",
     "#define ECHO_OUTPUT_TICKS ECHO_STOP_TICKS"),
    ("MIDI cleanup uses a 19-tick limit",
     "#define ECHO_STOP_TICKS 18U", "#define ECHO_STOP_TICKS 19U"),
    ("MIDI cleanup skips the wait between control rounds",
     "        if (owed[0] || owed[1]) echo_wait(limit);", ""),
    ("MIDI echo clears a held pedal even after a failed send",
     "                else if (sent) notes->sustain &= ~channel;",
     "                else notes->sustain &= ~channel;"),
    ("MIDI cleanup gives each Note Off its own timeout", ECHO_NOTES,
     ECHO_NOTES[:ECHO_NOTES.index("            for (;;)")] +
     "            stop = call_api(RDCU_FN_AUD_MIDI, 0xFF,\r\n"
     "                            at_midi((unsigned char)(0x80 + i), (unsigned char)note, 0),\r\n"
     "                            0, NULL, 0);\r\n"
     "            if (stop && (!st || st == RDCU_E_BUSY)) st = stop;\r\n"
     "        }\r\n"
     "    }\r\n"),
    ("MIDI cleanup tries Note Off before All Sound Off",
     ECHO_CONTROLS + ECHO_NOTES, ECHO_NOTES + ECHO_CONTROLS),
    ("MIDI cleanup gives up on busy controls after the first round",
     "        if (owed[0] || owed[1]) echo_wait(limit);",
     "        if (owed[0] || owed[1]) return st ? st : RDCU_E_BUSY;"),
    ("MIDI cleanup reports a passing busy reply as an error",
     "                if (stop == RDCU_E_BUSY) continue;",
     "                if (!st) st = stop;\r\n"
     "                if (stop == RDCU_E_BUSY) continue;"),
    ("REC skips restoring the previous recording on failed publication",
     "        if (old && rename(backup, name)) {", "        if (old) {"),
    ("MIX calls an inaccessible or non-file backup previous settings",
     "    if (backup_state < 0) return error(backup, RDCU_E_IO);", ""),
    ("REC deletes the new WAV after rollback fails",
     '            printf("RDCUATST: new recording kept in %s\\n", stage);',
     '            printf("RDCUATST: new recording kept in %s\\n", stage);\r\n'
     '            remove(stage);'),
    ("MIDI echo leaves sustain on",
     "    owed[0] = notes->sustain;",
     "    owed[0] = 0;"),
    ("MIDI echo ignores Reset All Controllers",
     "(notes->first == 64 || notes->first == 121)", "(notes->first == 64)"),
    ("REC counts bytes before their write and flush",
     "        if (fwrite(buf, 1, n, f) != n || fflush(f) || ferror(f)) return RDCU_E_IO;\r\n"
     "        *got += n;",
     "        *got += n;\r\n"
     "        if (fwrite(buf, 1, n, f) != n || fflush(f) || ferror(f)) return RDCU_E_IO;"),
    ("request uses the wrong multiplex subfunction", "    r.h.al = 0x01;", "    r.h.al = 0x02;"),
    ("request uses the wrong ES:BX", "    r.x.bx = FP_OFF((void __far *)q);",
     "    r.x.bx = FP_OFF((void __far *)q) + 2;"),
    ("playback cursor published before the copies",
     "    _fmemcpy(rdata() + off, p, k);\r\n"
     "    if (k < n) _fmemcpy(rdata(), p + k, n - k);\r\n"
     "    publish(&ring->wr, wr + n);",
     "    publish(&ring->wr, wr + n);\r\n    _fmemcpy(rdata() + off, p, k);\r\n"
     "    if (k < n) _fmemcpy(rdata(), p + k, n - k);"),
    ("record cursor published before the copies",
     "    _fmemcpy(buf, rdata() + off, k);\r\n"
     "    if (k < n) _fmemcpy(buf + k, rdata(), n - k);\r\n"
     "    publish(&ring->rd, rd + n);",
     "    publish(&ring->rd, rd + n);\r\n    _fmemcpy(buf, rdata() + off, k);\r\n"
     "    if (k < n) _fmemcpy(buf + k, rdata(), n - k);"),
    ("two-word publication unguarded",
     "    unsigned flags = irqsave();", "    unsigned flags = 1;"),
    ("single read of the peer cursor",
     "    } while (a != b);", "    } while (0);"),
    ("first close result survives a successful retry",
     "        close = ctl(sid, RDCU_AC_CLOSE, 0);",
     "        if (!ctl(sid, RDCU_AC_CLOSE, 0)) {\r\n"
     "            _dos_freemem(ringseg);\r\n"
     "            return st ? st : close;\r\n        }"),
    ("echo leaves MIDI notes held",
     "    owed[1] = notes->channels;",
     "    owed[1] = 0;"),
    ("BIOS tick read can tear at low-word rollover",
     "    return whole(p);", "    return load_long(p);"),
    ("drain times out before sampling progress",
     "        next = whole(&ring->pos);\r\n"
     "        /* Give progress observed at the deadline a fresh interval. */\r\n"
     "        if (next != pos) rc_tick_start(&elapsed, now);\r\n"
     "        else if (rc_tick_past(&elapsed, now) >= STALL_TICKS) return RDCU_E_XFERTIMEOUT;",
     "        if (rc_tick_past(&elapsed, now) >= STALL_TICKS) return RDCU_E_XFERTIMEOUT;\r\n"
     "        next = whole(&ring->pos);\r\n"
     "        if (next != pos) rc_tick_start(&elapsed, now);"),
    ("echo skips individual Note Off messages",
     "            if (!(notes->started[i][note / 8] & (1U << (note % 8)))) continue;",
     "            continue;"),
    ("echo uses soft release for percussion",
     "static const unsigned char controls[] = { 64, 120 };",
     "static const unsigned char controls[] = { 64, 123 };"),
    ("LOG ignores per-byte write errors",
     "if (logbuf[i] != '\\r' && putchar(logbuf[i]) == EOF) return error(\"log\", RDCU_E_IO);",
     "if (logbuf[i] != '\\r') putchar(logbuf[i]);"),
    ("mixer writes directly to the live file",
     "    if (auc_write(stage, out, n)) goto failed;",
     "    if (auc_write(path, out, n)) goto failed;"),
    ("mixer fails to restore the backup after a failed publish",
     "        if (had_old && rename(backup, path)) kept = backup;",
     "        if (had_old) kept = backup;"),
    ("LOG never checks final stdout status",
     '    if (fflush(stdout) == EOF || ferror(stdout)) return error("log", RDCU_E_IO);', ""),
    ("MIX never restores its settings file",
     "    if ((a.cmd == AT_MIX || a.cmd == AT_SET) && restore_vols()) return 1;", ""),
    ("default selection ignores device direction",
     "            if (!devs[i].gone && (!cap || (devs[i].caps & cap))) break;",
     "            if (!devs[i].gone) break;"),
    ("playback samples ring space before the clock",
     "        now = ticks();\r\n"
     "        n = at_chunk(len, ring_free(), sizeof(buf.bytes), align);",
     "        n = at_chunk(len, ring_free(), sizeof(buf.bytes), align);\r\n"
     "        now = ticks();"),
    ("recording samples available frames before the clock",
     "        now = ticks();\r\n"
     "        n = at_chunk(want - *got, at_used(whole(&ring->wr), rd), sizeof(buf), 4);",
     "        n = at_chunk(want - *got, at_used(whole(&ring->wr), rd), sizeof(buf), 4);\r\n"
     "        now = ticks();"),
    ("MIDI test uses soft release for drums",
     "st = call_api(RDCU_FN_AUD_MIDI, dev, at_midi((unsigned char)(0xB0 + i), 120, 0)",
     "st = call_api(RDCU_FN_AUD_MIDI, dev, at_midi((unsigned char)(0xB0 + i), 123, 0)"),
    ("MIDI test sends another drum note before checking for cancellation",
     "            if (midi_status || keyhit()) goto out;\r\n            midi(0x99, 42, 70);",
     "            midi(0x99, 42, 70);"),
    ("cancelled playback reads its position after reset",
     "        *pos = whole(&ring->pos);\r\n        stopped = ctl(sid, RDCU_AC_RESET, 0);",
     "        stopped = ctl(sid, RDCU_AC_RESET, 0);\r\n        *pos = whole(&ring->pos);"),
    ("AUD_OPEN sends the opposite direction",
     "((unsigned long)dir << 8)", "((unsigned long)(dir ^ 1) << 8)"),
    ("AUD_OPEN sends the wrong rate",
     "((unsigned long)dir << 8), rate,", "((unsigned long)dir << 8), 48000,"),
    ("AUD_OPEN sends stereo 16-bit for every format",
     "(unsigned long)bits | ((unsigned long)ch << 8)", "0x210UL"),
    ("LIST rejects a successful zero-length reply",
     "    return at_devcount(st, req.retlen, sizeof(devs) / sizeof(devs[0]), &ndev);",
     "    if (!st && !req.retlen) return RDCU_E_IO;\r\n"
     "    return at_devcount(st, req.retlen, sizeof(devs) / sizeof(devs[0]), &ndev);"),
    ("MIX ignores the staging-handle close result",
     "    if (_dos_close(handle)) goto failed;", "    _dos_close(handle);"),
    ("drain cancellation leaves queued playback running",
     "        if (keyhit()) {\r\n"
     "            /* The caller samples the position before the reset discards queued data. */\r\n"
     "            *reset = 1;\r\n"
     "            return 0;\r\n"
     "        }",
     "        if (keyhit()) break;"),
    ("recording truncates its destination before START",
     "    /* START may succeed before the engine can deliver any frames. */",
     '    f = fopen(name, "wb");\r\n'
     "    if (f) fclose(f);"),
    ("recording replaces the sample bytes with zero",
     "        get(buf, rd, n);\r\n"
     "        if (fwrite",
     "        get(buf, rd, n);\r\n"
     "        memset(buf, 0, n);\r\n"
     "        if (fwrite"),
    ("recording trusts buffered payload writes",
     "        if (fwrite(buf, 1, n, f) != n || fflush(f) || ferror(f)) return RDCU_E_IO;",
     "        if (fwrite(buf, 1, n, f) != n) return RDCU_E_IO;"),
    ("recording skips verification before publishing",
     "    if (!st && got) st = verify_recording(stage, rate, got);", ""),
    ("MIX discards a backup when a live file exists",
     "    if (backup_state) {",
     "    if (backup_state && (vol_exists(path) != 1 || remove(backup))) {"),
    ("MIX leaves the backup without naming it",
     "        kept = backup;\r\n        goto previous;", "        goto previous;"),
    ("MIX replaces a stage left by another save",
     "    /* Reserve the stage before touching either settings file. */",
     "    if (vol_exists(stage) == 1) remove(stage);"),
    ("MIX uses the current directory when the driver gives an empty path",
     "    if (!*dir) {\r\n        *path = 0;\r\n        return 0;\r\n    }\r\n", ""),
    ("MIDI sends test messages to the synthesizer instead of the selected device",
     "    mdev = dev;", "    mdev = 0xFF;"),
    ("MIDI sends cleanup to the synthesizer instead of the selected device",
     "st = call_api(RDCU_FN_AUD_MIDI, dev, at_midi((unsigned char)(0xB0 + i), 120, 0)",
     "st = call_api(RDCU_FN_AUD_MIDI, 0xFF, at_midi((unsigned char)(0xB0 + i), 120, 0)"),
    ("REC leaves the stream open after a file-open failure",
     "        close_stream(sid, 0, 0, &flags, &pos);\r\n"
     "        return error(name, RDCU_E_IO);",
     "        return error(name, RDCU_E_IO);"),
    ("LOG requires interface 0.6",
     "    st = detect(a.cmd == AT_LOG ? 3 : 6);", "    st = detect(6);"),
    ("sound commands accept interface 0.3",
     "    st = detect(a.cmd == AT_LOG ? 3 : 6);", "    st = detect(3);"),
    ("the final drum hit waits out a keypress",
     "        while (rc_tick_past(&elapsed, ticks()) < 30 && !keyhit())",
     "        while (rc_tick_past(&elapsed, ticks()) < 30)"),
    ("PCM stall timeout shortened by a tick",
     "#define STALL_TICKS 55U", "#define STALL_TICKS 54U"),
    ("AUD_OPEN publishes zero magic",
     "    ring->magic = RDCU_RING_MAGIC;", "    ring->magic = 0;"),
    ("AUD_OPEN allocates only the header",
     "_dos_allocmem((AT_RINGDATA + RDCU_RING_BYTES + 15U) / 16U, &ringseg)",
     "_dos_allocmem(2, &ringseg)"),
    ("MIDI echo replaces input bytes with zero",
     "            st = call_api(RDCU_FN_AUD_MIDI, 0xFF, 0, 0, b, len);",
     "            memset(b, 0, len);\r\n"
     "            st = call_api(RDCU_FN_AUD_MIDI, 0xFF, 0, 0, b, len);"),
    ("playback reset erases a pending underrun",
     "        *flags = whole(&ring->flags);", ""),
    ("installation probe looks for the wrong public-block signature",
     '        if (_fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;',
     '        if (_fmemcmp(b + RDCU_PB_SIG, "RDCX", 4)) continue;'),
    ("PLAY ignores a short sample read",
     "            if (fread(buf.bytes, 1, n, f) != n) return RDCU_E_IO;",
     "            (void)fread(buf.bytes, 1, n, f);"),
    ("MIX does not show the mute",
     "    st = call_api(RDCU_FN_AUD_MIX, dev, RDCU_MX_MUTE, 0, NULL, 0);", "    st = 1;"),
    ("MIX shows the mute reversed", 'req.retlen ? "on" : "off"', 'req.retlen ? "off" : "on"'),
    ("MIX always shows the mute on", 'req.retlen ? "on" : "off"', '"on"'),
    ("MIX reads the mute and prints nothing",
     '        printf("  mute    %s\\n", req.retlen ? "on" : "off");\r\n', ""),
    ("MIX saves a rejected recording source",
     "    if (a->control == RDCU_MX_SRC && req.retlen != a->value)\r\n"
     '        return error("record source", RDCU_E_UNSUPPORTED);', ""),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    altpar.add_arguments(parser)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--run", type=Path, help="run the unaltered host executable")
    mode.add_argument("--src", type=Path, help="build and run altered copies")
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("cmd", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    cmd = args.cmd[1:] if args.cmd and args.cmd[0] == "--" else args.cmd
    work = args.work.resolve()
    if args.run:
        if cmd:
            parser.error("--run takes no compile command")
        # The model writes fixed DOS filenames, so even a repeated build needs a fresh directory.
        with tempfile.TemporaryDirectory(prefix="fixtures-", dir=work) as fixture:
            return subprocess.call([str(args.run.resolve())], cwd=fixture)
    if not cmd:
        parser.error("supply a compile command after --")
    dos = args.src.with_name("rdcuatst.c")
    cfg = args.src.with_name("rdcuacfg.c")
    originals = {p: p.read_bytes().decode("ascii") for p in (args.src, dos, cfg)}
    alterations = [(args.src, a) for a in ALTERATIONS] + [(dos, a) for a in ALTER_DOS]
    alterations.append((cfg, ("MIX writer ignores the final fclose result",
                              "    if (fclose(f)) return AUC_EIO;", "    fclose(f);")))
    slots = altpar.fresh_model_slots()

    def one(item):
        num, (path, (name, old, new)) = item
        original = originals[path]
        if original.count(old) != 1:
            print("atstalter: %02d (%s): expected one replacement site" % (num, name))
            return 1
        folder = work / ("a%02d" % num)
        folder.mkdir(parents=True, exist_ok=True)
        src = folder / args.src.name
        # Refresh all three files because a prior run may have altered a different one.
        for source_path, source in originals.items():
            body = source.replace(old, new) if source_path == path else source
            (folder / source_path.name).write_bytes(body.encode("ascii"))
        exe = folder / ("atsttest.exe" if sys.platform == "win32" else "atsttest")
        command = [arg.replace("{src}", str(src)).replace("{inc}", str(folder))
                   .replace("{exe}", str(exe)) for arg in cmd]
        built = altpar.run(command, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if built.returncode:
            print("atstalter: %02d (%s): build failed\n%s" %
                  (num, name, built.stdout.decode("ascii", "replace")))
            return 1
        with tempfile.TemporaryDirectory(prefix="fixtures-", dir=folder) as fixture:
            result = altpar.run_fresh_model(str(exe), fixture, slots)
        output = result.stdout.decode("ascii", "replace").splitlines()
        failures = [line for line in output if line.startswith("FAIL ")]
        if result.returncode != 1 or not failures:
            print("atstalter: %02d (%s): no failed assertion (exit %d)" % (num, name, result.returncode))
            return 1
        print("atstalter: %02d (%s): %s" % (num, name, "; ".join(failures)))
        return 0

    results = altpar.run_ordered(one, list(enumerate(alterations, 1)), altpar.jobs_from(args))
    if results is None:
        return 130
    bad = sum(results)
    print("atstalter: %d altered copies, %d not failed as they must" % (len(results), bad))
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main())
