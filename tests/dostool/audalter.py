#!/usr/bin/env python3
"""audalter.py - altered copies of src/dostools/rdcuawav.c and rdcuacfg.c that
tests/dostool/audtest.c must fail.

Written new in rdc-usb-dos; test code (roadmap task 8.7; questions 858 to 860). Each
alteration undoes one rule of the WAV reader or writer, of the test tone or of the mixer
settings file; the copy is written into a folder of its own, audtest.c is built with it and
run, and it must fail. A test that passes an altered copy proves nothing about that rule.
Each alteration's text must occur exactly once in its source, so that an edit of the file
that moves the text stops this script rather than leaving the alteration a no-op.

    python audalter.py --src rdcuawav.c --work DIR -- <the compile command>
    python audalter.py --src rdcuacfg.c --work DIR -- <the compile command>

In the compile command, {src} stands for the altered copy, {inc} for its folder and {exe}
for the program to build; the command is run with the environment as given, then {exe} is
run with the folder of the copy as its arguments. An altered copy may leave code
unreachable or a variable unused, so the command should not make warnings errors.
"""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

N = "\r\n"

AWAV = [
    # the RIFF header
    ("a file that is not RIFF taken as one",
     'if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))',
     'if (fread(h, 1, 12, f) != 12 || memcmp(h + 8, "WAVE", 4))'),
    ("a file that is not WAVE taken as one",
     ' || memcmp(h + 8, "WAVE", 4))', ')'),
    # the chunks
    ("a data chunk before the fmt chunk taken",
     "            if (!havefmt) return AUW_ENOFMT;" + N, ""),
    ("a data chunk taken past the RIFF's end",
     "            if (n > left || pad > left - n) return AUW_EIO;" + N, ""),
    ("a data chunk's pad allowed past the RIFF's end",
     "            if (n > left || pad > left - n) return AUW_EIO;",
     "            if (n > left) return AUW_EIO;"),
    ("a chunk not known taken past the RIFF's end",
     "            if (n > left || pad > left - n || skip(f, n + pad)) return AUW_EIO;",
     "            if (skip(f, n + pad)) return AUW_EIO;"),
    ("a chunk not known skipped without its pad byte",
     "skip(f, n + pad)", "skip(f, n)"),
    ("a fmt chunk's pad byte not read",
     "skip(f, n - r + pad)", "skip(f, n - r)"),
    ("the extensible format's subformat not read",
     "            if (fm->tag == 0xFFFE && n >= 40 && le16(b + 16) >= 22 &&" + N +
     "                !memcmp(b + 24, auw_pcm_guid, sizeof(auw_pcm_guid)))" + N +
     "                fm->tag = 1;" + N, ""),
    ("the extensible format's subformat read by its first word alone",
     "            if (fm->tag == 0xFFFE && n >= 40 && le16(b + 16) >= 22 &&" + N +
     "                !memcmp(b + 24, auw_pcm_guid, sizeof(auw_pcm_guid)))" + N +
     "                fm->tag = 1;",
     "            if (fm->tag == 0xFFFE && r >= 26) fm->tag = le16(b + 24);"),
    ("an extensible fmt's extension length short of the GUID's taken",
     "le16(b + 16) >= 22", "1"),
    # the fmt chunk's fields
    ("a tag other than PCM taken",
     "    if (fm->tag != 1) return AUW_ETAG;" + N, ""),
    ("bits other than 8 or 16 taken",
     "    if (fm->bits != 8 && fm->bits != 16) return AUW_EBITS;" + N, ""),
    ("channels other than one or two taken",
     "    if (fm->ch != 1 && fm->ch != 2) return AUW_ECH;" + N, ""),
    ("a rate of 0 taken",
     "    if (!fm->rate || fm->align != fm->bits / 8 * fm->ch) return AUW_EFMT;",
     "    if (fm->align != fm->bits / 8 * fm->ch) return AUW_EFMT;"),
    ("a block align that disagrees taken",
     "if (!fm->rate || fm->align != fm->bits / 8 * fm->ch)", "if (!fm->rate)"),
    ("a byte rate that disagrees taken",
     "    if (fm->bps != fm->rate * (unsigned long)fm->align) return AUW_EFMT;" + N, ""),
    # the writer's header
    ("the RIFF size of the data alone",
     "    put32(h + 4, 36 + len + (len & 1));", "    put32(h + 4, len);"),
    ("the RIFF size without a data chunk's pad byte",
     "    put32(h + 4, 36 + len + (len & 1));", "    put32(h + 4, 36 + len);"),
    ("the byte rate of the block align alone",
     "    put32(h + 28, bps);", "    put32(h + 28, (unsigned long)align);"),
    ("the block align of the sample size alone",
     "    put16(h + 32, (unsigned)align);", "    put16(h + 32, bits / 8);"),
    ("a data length of 0 in every header",
     "    put32(h + 40, len);", "    put32(h + 40, 0);"),
    ("a length past the RIFF size field taken",
     "    if (len > 0xFFFFFFFFUL - 36 - (len & 1)) return AUW_EFMT;" + N, ""),
    ("a byte rate past 32 bits taken",
     "    if (bps / align != rate) return AUW_EFMT;" + N, ""),
    ("a rate of 0 written",
     " || !rate) return AUW_EFMT;", ") return AUW_EFMT;"),
    ("24 bits a sample written",
     "if ((bits != 8 && bits != 16) ||", "if ((bits != 8 && bits != 16 && bits != 24) ||"),
    ("three channels written",
     "(ch != 1 && ch != 2)", "(ch != 1 && ch != 2 && ch != 3)"),
    # the tone
    ("the sine's second half at the first half's sign",
     "(short)((ph & 0x8000) ? -y : y)", "(short)y"),
    ("the sine's centre a phase early",
     "- 16384;", "- 16383;"),
    ("the sine's curve twice as steep",
     "(x * x) / 8192L", "(x * x) / 4096L"),
    ("the tone at half the amplitude",
     "auw_sine(t->ph) / 4", "auw_sine(t->ph) / 2"),
    ("the right channel silent every other second the other way",
     "(t->done / t->rate) & 1 ? 0 : v", "(t->done / t->rate) & 1 ? v : 0"),
    ("the phase not carried to the next frame",
     "        t->ph = (unsigned)((t->ph + t->step) & 0xFFFFUL);" + N, ""),
    ("the frames not counted",
     "        t->done++;" + N, ""),
    ("a tone past 65535 capped at 32767",
     "if (hz > 0xFFFFUL) hz = 0xFFFFUL;", "if (hz > 0x7FFFUL) hz = 0x7FFFUL;"),
    ("the step not held to 16 bits",
     "((hz << 16) / rate) & 0xFFFFUL", "((hz << 16) / rate)"),
]

ACFG = [
    ("all open failures reported as missing files",
     "    if (!f) return errno == ENOENT ? AUC_ENOENT : AUC_EIO;",
     "    if (!f) return AUC_ENOENT;"),
    ("missing files reported as I/O errors",
     "    if (!f) return errno == ENOENT ? AUC_ENOENT : AUC_EIO;",
     "    if (!f) return AUC_EIO;"),
    # the header
    ("a file of another magic taken",
     "    if (memcmp(h, AUC_MAGIC, 8)) {", "    if (0) {"),
    ("a file of another version taken",
     "    if (le16(h + 8) != AUC_VERSION || le16(h + 10) != AUC_REC || le16(h + 14) != 0) {",
     "    if (le16(h + 10) != AUC_REC || le16(h + 14) != 0) {"),
    ("a file of another record size taken",
     "    if (le16(h + 8) != AUC_VERSION || le16(h + 10) != AUC_REC || le16(h + 14) != 0) {",
     "    if (le16(h + 8) != AUC_VERSION || le16(h + 14) != 0) {"),
    ("a header byte of its own taken",
     " || le16(h + 14) != 0) {", ") {"),
    ("a file whose length is not its count's taken",
     "    if (sz != (long)AUC_HDR + (long)AUC_REC * cnt) {", "    if (0) {"),
    ("more records kept than the caller's array",
     "    if (max < 0 || cnt > max || cnt > AUC_MAX) {", "    if (max < 0 || cnt > AUC_MAX) {"),
    # the records
    ("a record byte of its own taken",
     "        if (le16(r + 30) != 0) {", "        if (0) {"),
    ("a record's high volume half not read",
     " |" + N + "                             ((unsigned long)le16(r + 6 + 4 * j) << 16);",
     " |" + N + "                             0UL;"),
    ("a record's source not read",
     "        recs[i].src = r[28];", "        recs[i].src = 0;"),
    ("a record's key written in its low half alone",
     "        put32(r, recs[i].key);",
     "        put16(r, (unsigned)(recs[i].key & 0xFFFFUL));" + N + "        put16(r + 2, 0);"),
    ("a record's volume halves written the other way",
     "            put16(r + 4 + 4 * j, (unsigned)(recs[i].vol[j] & 0xFFFFUL));" + N +
     "            put16(r + 6 + 4 * j, (unsigned)((recs[i].vol[j] >> 16) & 0xFFFFUL));",
     "            put16(r + 6 + 4 * j, (unsigned)(recs[i].vol[j] & 0xFFFFUL));" + N +
     "            put16(r + 4 + 4 * j, (unsigned)((recs[i].vol[j] >> 16) & 0xFFFFUL));"),
    ("a record's source and mute written the other way",
     "        r[28] = recs[i].src;" + N + "        r[29] = recs[i].mute;",
     "        r[28] = recs[i].mute;" + N + "        r[29] = recs[i].src;"),
    ("a count of records' bytes written for their number",
     "    put16(h + 12, (unsigned)n);", "    put16(h + 12, (unsigned)(n * AUC_REC));"),
    # the name and the finding
    ("a folder's separator not put",
     "    if (n && out[n - 1] != '\\\\' && out[n - 1] != ':') {", "    if (0) {"),
    ("a name that does not fit taken",
     "    if (n + sizeof(AUC_NAME) > size) {", "    if (0) {"),
    ("a record found by its first volume",
     "        if (recs[i].key == key) return i;", "        if (recs[i].vol[0] == key) return i;"),
    ("the first record not the one whose key matches",
     "        if (recs[i].key == key) return i;", "        if (recs[i].key != key) return i;"),
]


def alterations(src):
    b = os.path.basename(src).lower()
    if b == "rdcuawav.c":
        return AWAV
    if b == "rdcuacfg.c":
        return ACFG
    sys.exit("audalter: not a source of this test: %s" % src)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("audalter: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    alts = alterations(a.src)
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("audalter: %d (%s): its text occurs %d times in %s" % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, os.path.basename(a.src))
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "audtest.exe" if os.name == "nt" else "audtest")
        c = [x.replace("{src}", src).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("audalter: %d (%s): the build failed:\n%s" % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe, d], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode == 0:
            print("audalter: %d (%s): audtest passed the altered copy" % (n, what))
            return 1
        else:
            print("audalter: %d (%s): failed as it must, %s" % (n, what, fails[0] if fails else "exit %d" % r.returncode))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(alts, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("audalter: %d altered copies, %d not failed as they must" % (len(alts), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
