#!/usr/bin/env python3
"""mixalter.py - altered copies of src/dostools/rdcusvol.c and
src/wintools/rdcumixc.c that tests/wintools/mixtest.c must fail.

Written new in rdc-usb-dos; test code (design record 0035, section 9). Each
alteration undoes one rule of the settings file RDCUSND.VOL or of the mixer's
controls; the copy is written into a folder of its own with the other file as it
stands, mixtest.c is built with them and run, and it must fail. Each
alteration's text must occur exactly once in its file.

    python mixalter.py --cfg rdcusvol.c --mixc rdcumixc.c --work DIR -- <the compile command>

In the compile command, {cfg} and {mixc} stand for the two copies in the altered
copy's folder, {inc} for that folder and {exe} for the program to build.
"""
import argparse
import os
import re
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("cfg", "an empty settings path passes a save with no text",
     "    if (!io || !path || !*path || !io->open",
     "    if (!io || !path || !io->open"),
    ("cfg", "the device's key without its ids",
     "    return rdcu_ini_crc(((unsigned long)vid << 16) | (unsigned long)pid,",
     "    return rdcu_ini_crc((unsigned long)pid,"),
    ("cfg", "the formatter's section name",
     '        svl_puts(&o, "[" RDCU_INI_SECTION);',
     '        svl_puts(&o, "[RdcMixer.");'),
    ("cfg", "the formatter's two sides exchanged",
     "            svl_putu(&o, l);\n            svl_puts(&o, \",\");\n            svl_putu(&o, r);",
     "            svl_putu(&o, r);\n            svl_puts(&o, \",\");\n            svl_putu(&o, l);"),
    ("cfg", "the formatter's mute inverted",
     "        svl_putu(&o, recs[i].mute ? 1UL : 0UL);",
     "        svl_putu(&o, recs[i].mute ? 0UL : 1UL);"),
    ("cfg", "the formatter's first source taken for a higher one",
     '    if (bits & RDCU_AS_MIC) return "MIC";',
     '    if (bits & RDCU_AS_MIC) return "NONE";'),
    ("cfg", "the formatter's line with a bare LF",
     '        svl_puts(&o, "]\\r\\n");',
     '        svl_puts(&o, "]\\n");'),
    ("cfg", "the formatter's name looked up for the first record only",
     "        svl_putn(&o, svl_nameof(names, nnames, recs[i].key), SVL_NAMELEN - 1);",
     "        svl_putn(&o, svl_nameof(names, nnames, recs[0].key), SVL_NAMELEN - 1);"),
    ("cfg", "a value past 65535 taken as zero",
     "        if (x > 65535UL) x = 65535UL;",
     "        if (x > 65535UL) x = 0;"),
    ("cfg", "the seventeenth record not replacing the oldest",
     "        for (i = 1; i < *n; i++) recs[i - 1] = recs[i];",
     "        for (i = 1; i < *n; i++) recs[i - 1] = recs[i - 1];"),
    ("cfg", "the section's name compared with a letter's case",
     "            if (t - s > sizeof(pre) - 1 && svl_ieq(text + s, pre, sizeof(pre) - 1)) {",
     "            if (t - s > sizeof(pre) - 1 && !memcmp(text + s, pre, sizeof(pre) - 1)) {"),
    ("cfg", "NONE not clearing the source",
     '                else if (!svl_is(text + vs, ve - vs, "NONE")) continue;',
     "                else if (1) continue;"),
    ("cfg", "a mute past 1 kept as it is",
     "                if (!svl_dec(text + vs, ve - vs, &v)) recs[cur].mute = (unsigned char)(v > 1 ? 1 : v);",
     "                if (!svl_dec(text + vs, ve - vs, &v)) recs[cur].mute = (unsigned char)v;"),
    ("mixc", "the bar's position without WINUSB's rounding",
     "    return MIX_RANGE - (int)((l * (unsigned long)MIX_RANGE + 32767UL) / 65535UL);",
     "    return MIX_RANGE - (int)((l * (unsigned long)MIX_RANGE) / 65535UL);"),
    ("mixc", "a position outside the range not brought to its end",
     "static int mix_clamp(int pos)\n{\n    if (pos < 0) return 0;\n"
     "    if (pos > MIX_RANGE) return MIX_RANGE;\n    return pos;\n}",
     "static int mix_clamp(int pos)\n{\n    return pos;\n}"),
    ("mixc", "the balance not kept",
     "    if (!lock) {",
     "    if (0) {"),
    ("mixc", "the bar's position from the left side alone",
     "    if (r > l) l = r;",
     "    (void)r;"),
    ("mixc", "a step taken from the bar's place, not the driver's value",
     "    if (step) pos = mix_pos(now) + step;",
     "    if (step) pos = pos + step;"),
    ("mixc", "the balance scaled from the bar's place, not the driver's value",
     "    return mix_set(now, pos, lock);",
     "    return mix_set(mix_level(pos), pos, lock);"),
    ("mixc", "a move outside the bar not brought to its end",
     "    pos = mix_clamp(pos);\n    *at = pos;",
     "    *at = pos;"),
    ("mixc", "the percentage off by one step",
     "    return (MIX_RANGE - mix_clamp(pos)) * 100 / MIX_RANGE;",
     "    return (MIX_RANGE - mix_clamp(pos)) * 99 / MIX_RANGE;"),
    ("mixc", "a device gone not said",
     "    if (gone)",
     "    if (0)"),
    ("mixc", "the device's name not cut at the interface's bound",
     "    for (k = 0; name[k] && k < 47 && o + 1 < size; k++) out[o++] = name[k];",
     "    for (k = 0; name[k] && o + 1 < size; k++) out[o++] = name[k];"),
    ("cfg", "the text never written",
     "    if (io->write(text, 1UL, (unsigned long)len, f)) {",
     "    if (0) {"),
    ("cfg", "a failed replacement not putting the old file back",
     "        if (moved && io->rename(bak, path) != 0) return -1;",
     "        if (0) return -1;"),
    ("cfg", "the new file deleted where the old cannot be put back",
     "        if (moved && io->rename(bak, path) != 0) return -1;\n        io->remove(tmp);",
     "        if (moved) io->rename(bak, path);\n        io->remove(tmp);"),
    ("cfg", "a backup dropped where it cannot be put back",
     "            if (io->rename(bak, path) != 0 || io->exists(path) != 1) goto give_up;",
     "            if (io->rename(bak, path) != 0) io->remove(bak);"),
    ("cfg", "an error asking for the file taken for its absence",
     "    if (vol < 0) goto give_up;",
     "    if (vol < 0) vol = 0;"),
    ("cfg", "an error asking for the backup taken for its absence",
     "    default:\n        goto give_up;",
     "    default:\n        break;"),
    ("cfg", "a stale backup's failed drop not stopping the save",
     "            if (io->remove(bak) != 0 || io->exists(bak) != 0) goto give_up;",
     "            io->remove(bak);"),
    ("mixc", "a source read that failed not asked again",
     "    return !ok;",
     "    return 0;"),
    ("mixc", "a source read that failed leaving the selector usable",
     "    s->ok = (unsigned char)(ok != 0);",
     "    s->ok = 1;"),
    ("mixc", "a source read's answer not taken",
     "    if (ok) s->cur = (unsigned char)v;",
     "    (void)v;"),
    ("mixc", "an accepted source change not kept",
     "        s->cur = (unsigned char)bit;",
     "        (void)bit;"),
    ("cfg", "a device's name written as it is",
     "        svl_putc(o, (char)(c < 0x20 || c >= 0x7F ? '?' : c));",
     "        svl_putc(o, (char)c);"),
    ("mixc", "the mixer save accepts an empty path when the formatter gives no text",
     "    if (len < 0) return -1;\n    /* The writer checks",
     "    if (len <= 0) return len;\n    /* The writer checks"),
    ("mixc", "a failed save not kept pending",
     "    s->pending = 1;\n    if (s->said) return 0;",
     "    if (s->said) return 0;"),
    ("mixc", "a failed save never told",
     "    s->said = 1;\n    return 1;\n}",
     "    s->said = 1;\n    return 0;\n}"),
    ("mixc", "a save that went through not clearing the told failure",
     "        s->pending = s->said = 0;",
     "        s->pending = 0;"),
    ("mixc", "a refused source change taken",
     "    if (ok) {\n        s->cur = (unsigned char)bit;",
     "    if (1) {\n        s->cur = (unsigned char)bit;"),
]


def function_lines(text, name):
    body = re.search(r"^static (?:int|void) " + name + r"\([^\n]*\)\n\{(.*?)^\}", text, re.M | re.S)
    if not body:
        return []
    source = re.sub(r"/\*.*?\*/", "", body[1], flags=re.S)
    return [line.strip() for line in source.splitlines() if line.strip()]


def save_once_writes(text):
    # Follow the path call through the retry wrapper to the request sent on INT 2Fh.
    wrapper = function_lines(text, "mix_call")
    if wrapper[:5] != [
        "int r, tries;",
        "DWORD t;",
        "for (tries = 0;; tries++) {",
        "r = api(fn, a0, a1, a2);",
        "if (r != RDCU_E_BUSY || tries >= 18) return r;",
    ]:
        return False
    api = function_lines(text, "api")
    if api != [
        "struct rmcs rm;",
        "if (!reqsel || !pb) return RDCU_E_NOCORE;",
        "fmemset(rq, 0, sizeof(*rq));",
        "rq->fn = fn;",
        "rq->status = 0xFFFF;",
        "rq->arg0 = a0;",
        "rq->arg1 = a1;",
        "rq->arg2 = a2;",
        "rq->buflen = DOSBUF - 64;",
        "rq->buf = ((DWORD)reqseg << 16) | 64;",
        "fmemset(&rm, 0, sizeof(rm));",
        "rm.eax = ((unsigned long)mplex << 8) | RDCU_AL_CALL;",
        "rm.es = reqseg;",
        "if (rm_int(0x2F, &rm)) return RDCU_E_NOCORE;",
        "return (int)(short)(rm.eax & 0xFFFF);",
    ]:
        return False
    # The request occupies the first 64 bytes of the DOS block.
    code = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    dosbuf = re.findall(r"^#[ \t]*define[ \t]+DOSBUF[ \t]+([1-9][0-9]*)[uU]?[ \t]*$", code, re.M)
    if len(dosbuf) != 1 or int(dosbuf[0]) - 64 < 128:
        return False
    if function_lines(text, "scan")[:1] != ["DWORD r = GlobalDosAlloc(DOSBUF);"]:
        return False
    volpath = re.findall(r"^static char volpath\[([1-9][0-9]*)\];[ \t]*$", code, re.M)
    if len(volpath) != 1 or int(volpath[0]) < 128:
        return False
    lines = function_lines(text, "save_once")
    # Hold the path copy and every statement through the writer to the
    # driver's answer so path rewrites and empty-path fallbacks are caught.
    get_path = "if (!have_path) {"
    if lines.count(get_path) != 1:
        return False
    path_at = lines.index(get_path)
    return not re.search(r"\b(?:volpath|have_path)\b", " ".join(lines[:path_at])) and lines[path_at:] == [
        get_path,
        "if (mix_call(RDCU_FN_AUD_VOLS, RDCU_VOLS_PATH, 0, 0)) return -1;",
        "len = (int)rq->retlen;",
        "if (len >= (int)sizeof(volpath)) len = (int)sizeof(volpath) - 1;",
        "if (len < 0) len = 0;",
        "_fmemcpy(volpath, MK_FP(reqsel, 64), (WORD)len);",
        "volpath[len] = 0;",
        "have_path = 1;",
        "}",
        "for (i = 0; i < ndev; i++) {",
        "names[nn].key = svl_key(devs[i].vid, devs[i].pid, devs[i].name);",
        "lstrcpy(names[nn].name, devs[i].name);",
        "nn++;",
        "}",
        "len = svl_format(recs, n, names, nn, text, sizeof(text));",
        "return mix_write_settings(&std_io, volpath, text, len);",
    ] and [line for line in lines[:path_at] if re.search(r"\breturn\b", line)] == [
        "if (!present) return 0;",
        "if (GetWinFlags() & WF_ENHANCED) return save_ini();",
        "if (mix_call(RDCU_FN_AUD_VOLS, RDCU_VOLS_GET, 0, 0)) return -1;",
    ]


def check_save_once(path, work):
    with open(path, "rb") as f:
        text = f.read().decode("ascii").replace("\r\n", "\n")
    if not save_once_writes(text):
        print("mixalter: save_once needs an allocated reply buffer and a path destination"
              " of at least 128 bytes and must pass the answer and length to mix_write_settings")
        return 1
    writer = "    return mix_write_settings(&std_io, volpath, text, len);"
    cache = "        have_path = 1;"
    format_records = "    len = svl_format(recs, n, names, nn, text, sizeof(text));"
    alterations = [
        ("early return", writer, "    if (!len) return 0;\n" + writer),
        ("path overwrite", cache, "        volpath[0] = 0;\n" + cache),
        ("path fallback", format_records,
         '    if (!*volpath) lstrcpy(volpath, "RDCUSND.VOL");\n' + format_records),
        ("undersized path reply buffer", "#define DOSBUF  2048U", "#define DOSBUF  191U"),
        ("undersized DOS allocation", "GlobalDosAlloc(DOSBUF)", "GlobalDosAlloc(191U)"),
        ("undersized path destination", "static char volpath[128];", "static char volpath[127];"),
        ("missing path reply buffer",
         "    rq->buflen = DOSBUF - 64;\n    rq->buf = ((DWORD)reqseg << 16) | 64;\n", ""),
    ]
    bad = 0
    for n, (name, old, new) in enumerate(alterations, 1):
        if text.count(old) != 1:
            print("mixalter: save_once %s: expected one replacement site" % name)
            bad += 1
            continue
        altered = text.replace(old, new)
        folder = os.path.join(work, "save-once-%d" % n)
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "rdcumix.c"), "wb") as f:
            f.write(altered.replace("\n", "\r\n").encode("ascii"))
        if save_once_writes(altered):
            print("mixalter: save_once source check passed the %s altered copy" % name)
            bad += 1
    print("mixalter: save_once source check passed, %d altered copies, %d not refused"
          % (len(alterations), bad))
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--cfg", required=True)
    ap.add_argument("--mixc", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("mixalter: no compile command")
    text = {}
    for k, path in (("cfg", a.cfg), ("mixc", a.mixc)):
        with open(path, "rb") as f:
            text[k] = f.read().decode("ascii").replace("\r\n", "\n")
    def one(item):
        n, (which, what, old, new) = item
        source = text[which]
        if source.count(old) != 1:
            print("mixalter: %d (%s): its text occurs %d times in %s"
                  % (n, what, source.count(old), a.cfg if which == "cfg" else a.mixc))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        paths = {}
        for k in ("cfg", "mixc"):
            body = source.replace(old, new) if k == which else text[k]
            paths[k] = os.path.join(d, os.path.basename(a.cfg if k == "cfg" else a.mixc))
            with open(paths[k], "wb") as f:
                f.write(body.encode("ascii"))
        exe = os.path.join(d, "mixtest.exe" if os.name == "nt" else "mixtest")
        c = [x.replace("{cfg}", paths["cfg"]).replace("{mixc}", paths["mixc"])
             .replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("mixalter: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("mixalter: %d (%s): mixtest passed the altered copy" % (n, what))
            return 1
        else:
            print("mixalter: %d (%s): failed as it must, %s"
                  % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("mixalter: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    source_bad = check_save_once(os.path.join(os.path.dirname(a.mixc), "rdcumix.c"), a.work)
    sys.exit(1 if bad or source_bad else 0)


if __name__ == "__main__":
    main()
