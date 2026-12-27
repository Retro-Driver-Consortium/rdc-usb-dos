/*
 * mixtest.c - the host test of the mixer program's pure parts (design record 0035,
 * section 6; step S7): src/wintools/rdcumixc.c's controls and list texts and
 * src/dostools/rdcusvol.c's settings file RDCUSND.VOL, its form written and read,
 * its device key and its records. Built for the build host and run; each altered
 * copy (tests/wintools/mixalter.py) must fail. Exit code 0 when every check passes.
 */
#include <stdio.h>
#include <string.h>
#include "rdcumixc.h"
#include "rdcusvol.h"
#include "rdcuini.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void ck_int(long got, long want, const char *what)
{
    checks++;
    if (got != want) {
        fails++;
        printf("FAIL %s\n  got:  %ld\n  want: %ld\n", what, got, want);
    }
}

static void ck_hex(unsigned long got, unsigned long want, const char *what)
{
    checks++;
    if (got != want) {
        fails++;
        printf("FAIL %s\n  got:  %08lX\n  want: %08lX\n", what, got, want);
    }
}

static void ck_str(const char *got, const char *want, const char *what)
{
    checks++;
    if (strcmp(got, want)) {
        fails++;
        printf("FAIL %s\n  got:  [%s]\n  want: [%s]\n", what, got, want);
    }
}

static void volrec(struct rdcu_volrec *r, unsigned long key, unsigned long v0, unsigned long v1,
                   unsigned long v2, unsigned long v3, unsigned long v4, unsigned long v5,
                   unsigned insrc, unsigned mute)
{
    memset(r, 0, sizeof(*r));
    r->key = key;
    r->vol[0] = v0;
    r->vol[1] = v1;
    r->vol[2] = v2;
    r->vol[3] = v3;
    r->vol[4] = v4;
    r->vol[5] = v5;
    r->insrc = (unsigned char)insrc;
    r->mute = (unsigned char)mute;
}

static int same_rec(const struct rdcu_volrec *a, const struct rdcu_volrec *b)
{
    int j;
    if (a->key != b->key || a->insrc != b->insrc || a->mute != b->mute) return 0;
    for (j = 0; j < RDCU_MX_COUNT; j++)
        if (a->vol[j] != b->vol[j]) return 0;
    return 1;
}

/* ---- the controls (rdcumixc.c) ---- */

static void test_controls(void)
{
    char t[80];
    ck_int(mix_pos(0UL), 100, "a zero volume is the bar's bottom");
    ck_int(mix_pos(0xFFFFUL), 0, "a full volume is the bar's top");
    ck_int(mix_pos(0x7FFFUL), 50, "half a volume is the bar's middle");
    ck_int(mix_pos(0x8000UL), 50, "half a volume is the bar's middle, rounded");
    ck_int(mix_pos(0x1999UL), 90, "a tenth of a volume");
    ck_int(mix_pos(0xFFFF0000UL), 0, "a full right side with a silent left is the bar's top");
    ck_int(mix_pos(0x7FFF1999UL), 50, "a louder right side sets the bar");
    ck_int(mix_pos(0x19997FFFUL), 50, "a louder left side sets the bar");
    {
        /* a step up from where the bar stands never lowers either side, the louder side
           either way round */
        static const unsigned long v[] = { 0x7FFF1999UL, 0x19997FFFUL, 0xC0004000UL, 0x0000C000UL };
        unsigned i;
        for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
            unsigned long n = mix_set(v[i], mix_pos(v[i]) - 1, 0);
            ck_int((n & 0xFFFFUL) >= (v[i] & 0xFFFFUL) && (n >> 16) >= (v[i] >> 16), 1,
                   "a step up from the bar's place lowers no side");
        }
    }
    {
        /* two windows: this one drew the bar at 80 percent, another has since set 20; a
           step down from the driver's value lowers the volume, never raises it to 78 */
        int at = -1;
        unsigned long now = 0x33333333UL, v = mix_scroll(now, 2, 0, 1, &at);
        ck_int(at, mix_pos(now) + 2, "a step moves from the driver's value, not the bar's place");
        ck((v & 0xFFFFUL) < 0x3333UL && (v >> 16) < 0x3333UL,
           "a step down from another window's lower value lowers both sides");
        v = mix_scroll(0x40008000UL, 0, 0, 0, &at);
        ck_hex(v, 0x7FFFFFFFUL, "the balance kept is the driver's value's, the louder side full");
        ck_int(at, 0, "a move to the top is the top");
        v = mix_scroll(0x0000FFFFUL, -10, 0, 1, &at);
        ck_int(at, 0, "a step past the top stops at the top");
        ck_hex(v, 0xFFFFFFFFUL, "a step past the top is a full volume");
        v = mix_scroll(0x0000FFFFUL, 0, MIX_RANGE + 50, 1, &at);
        ck_int(at, MIX_RANGE, "a place below the bottom is the bottom");
        ck_hex(v, 0UL, "a place below the bottom is silence");
    }
    ck_hex(mix_level(0), 65535UL, "the bar's top is a full volume");
    ck_hex(mix_level(100), 0UL, "the bar's bottom is zero");
    ck_hex(mix_level(50), 32767UL, "the bar's middle is half a volume");
    ck_hex(mix_level(-5), 65535UL, "a position above the range is its top");
    ck_hex(mix_level(105), 0UL, "a position below the range is its bottom");
    ck_hex(mix_level(25), 49151UL, "a quarter down");
    ck_hex(mix_set(0x8000UL | (0x4000UL << 16), 0, 0), 0x7FFF0000UL | 65535UL,
           "the balance is kept: the louder side is full, the quieter scaled");
    ck_hex(mix_set(0x8000UL | (0x4000UL << 16), 0, 1), 0xFFFFFFFFUL,
           "the lock makes both sides equal");
    ck_hex(mix_set(0xFFFFUL | (0xFFFFUL << 16), 100, 0), 0UL, "the balance at zero");
    ck_hex(mix_set(0UL, 0, 0), 0xFFFFFFFFUL, "two sides at zero both rise");
    ck_int(mix_percent(0), 100, "the top is 100 percent");
    ck_int(mix_percent(50), 50, "the middle is 50 percent");
    ck_int(mix_percent(100), 0, "the bottom is 0 percent");
    ck_int(mix_percent(-3), 100, "a position above the range is 100 percent");
    mix_percent_text(t, sizeof(t), 0);
    ck_str(t, "100%", "the percentage's text");
    mix_percent_text(t, sizeof(t), 50);
    ck_str(t, "50%", "the percentage's text at half");
    mix_percent_text(t, sizeof(t), 100);
    ck_str(t, "0%", "the percentage's text at the bottom");
    mix_percent_text(t, sizeof(t), 93);
    ck_str(t, "7%", "the percentage's text, one digit");
    mix_percent_text(t, 3, 0);
    ck_str(t, "1%", "the percentage's text cut to a digit and its mark");
    mix_percent_text(t, 1, 50);
    ck_str(t, "", "the percentage's text with no room");
    mix_devline(t, sizeof(t), 0, "USB Headset", 0);
    ck_str(t, "0: USB Headset", "a device's line");
    mix_devline(t, sizeof(t), 12, "Mic", 1);
    ck_str(t, "12: Mic - unplugged", "a device's line, gone");
    mix_devline(t, sizeof(t), 123, "", 0);
    ck_str(t, "99: ", "a device's line, the index bounded");
    mix_devline(t, 8, 1, "ABCDEFGHIJ", 0);
    ck_str(t, "1: ABCD", "a device's line cut where it does not fit");
    mix_devline(t, 8, 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", 1);
    ck_str(t, "1: ABCD", "a device's long line cut");
    mix_devline(t, 60, 3, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", 0);
    ck_str(t, "3: ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstu",
           "a device's line cut at the name's bound");
}

/* ---- the settings file (rdcusvol.c) ---- */

static const char golden[] =
    "[RdcUsbMixer.1A2B3C4D]\r\n"
    "RdcUsbMixerName=USB Headset\r\n"
    "RdcUsbMixerMaster=65535,65535\r\n"
    "RdcUsbMixerWave=32768,32768\r\n"
    "RdcUsbMixerSynth=0,0\r\n"
    "RdcUsbMixerInput=4660,22136\r\n"
    "RdcUsbMixerCd=0,0\r\n"
    "RdcUsbMixerLine=2571,3085\r\n"
    "RdcUsbMixerMute=1\r\n"
    "RdcUsbMixerSource=LINE\r\n"
    "[RdcUsbMixer.0000BEEF]\r\n"
    "RdcUsbMixerName=\r\n"
    "RdcUsbMixerMaster=0,0\r\n"
    "RdcUsbMixerWave=0,0\r\n"
    "RdcUsbMixerSynth=0,0\r\n"
    "RdcUsbMixerInput=0,0\r\n"
    "RdcUsbMixerCd=0,0\r\n"
    "RdcUsbMixerLine=0,0\r\n"
    "RdcUsbMixerMute=0\r\n"
    "RdcUsbMixerSource=NONE\r\n";

static void golden_recs(struct rdcu_volrec *recs)
{
    volrec(&recs[0], 0x1A2B3C4DUL, 0xFFFFFFFFUL, 0x80008000UL, 0UL, 0x56781234UL, 0UL,
           0x0C0D0A0BUL, RDCU_AS_LINE, 1);
    volrec(&recs[1], 0x0000BEEFUL, 0UL, 0UL, 0UL, 0UL, 0UL, 0UL, 0, 0);
}

static void test_format(void)
{
    struct rdcu_volrec recs[2];
    struct svl_name names[2];
    struct {
        char b[48];
        unsigned char guard[16];
    } g;
    char out[SVL_MAXTEXT];
    unsigned char *p = (unsigned char *)&g;
    int i, r, clean;

    golden_recs(recs);
    memset(names, 0, sizeof(names));
    names[0].key = 0x1A2B3C4DUL;
    strcpy(names[0].name, "USB Headset");
    names[1].key = 0x11111111UL;
    strcpy(names[1].name, "Another Device");
    r = svl_format(recs, 2, names, 2, out, sizeof(out));
    ck_int(r, (long)(sizeof(golden) - 1), "the form's length");
    ck_str(out, golden, "the form written");
    /* the driver's own reader takes what the formatter wrote: every volume, the mute and
       the source of each record */
    {
        struct rdcu_volrec drv[4];
        int nd, q;
        memset(drv, 0, sizeof(drv));
        nd = rdcu_ini_parse(out, (unsigned long)strlen(out), drv, 4, NULL);
        ck_int(nd, 2, "the form read by the driver's parser: two records");
        for (q = 0; q < 2 && q < nd; q++)
            ck(drv[q].key == recs[q].key && !memcmp(drv[q].vol, recs[q].vol, sizeof(recs[q].vol)) &&
               drv[q].mute == recs[q].mute && drv[q].insrc == recs[q].insrc,
               "the form read by the driver's parser: the volumes, mute and source kept");
    }
    /* a name holding a line end and a section's header, and a byte past ASCII: written as
       '?', so the file reads back to the same records */
    {
        struct rdcu_volrec back[4];
        int nb;
        strcpy(names[0].name, "A\r\n[RdcUsbMixer.DEADBEEF]\x81");
        r = svl_format(recs, 2, names, 2, out, sizeof(out));
        nb = svl_parse(out, (unsigned)strlen(out), back, 4);
        ck(r > 0 && nb == 2 && back[0].key == recs[0].key && back[1].key == recs[1].key &&
           !memcmp(back[0].vol, recs[0].vol, sizeof(recs[0].vol)) && back[0].insrc == recs[0].insrc &&
           strstr(out, "RdcUsbMixerName=A??[RdcUsbMixer.DEADBEEF]?\r\n") != NULL,
           "a name with a line end and a section header: its records read back unchanged");
        strcpy(names[0].name, "USB Headset");
    }
    r = svl_format(recs, 0, names, 2, out, sizeof(out));
    ck_int(r, 0, "no records, no text");
    ck_str(out, "", "no records, the text empty");
    r = svl_format(recs, 2, NULL, 0, out, sizeof(out));
    ck(r > 0, "no names known, the form still written");
    ck(strstr(out, "RdcUsbMixerName=\r\n") != NULL, "no names known, the name empty");
    r = svl_format(recs, RDCU_VOLS_MAX + 1, names, 2, out, sizeof(out));
    ck_int(r, -1, "seventeen records refused");
    r = svl_format(recs, -1, names, 2, out, sizeof(out));
    ck_int(r, -1, "a negative count refused");
    r = svl_format(recs, 1, names, 2, NULL, 0);
    ck_int(r, -1, "no buffer refused");
    r = svl_format(recs, 1, names, 2, out, 0);
    ck_int(r, -1, "a zero size refused");
    r = svl_format(NULL, 1, names, 2, out, sizeof(out));
    ck_int(r, -1, "no records with a count refused");
    r = svl_format(recs, 1, NULL, 2, out, sizeof(out));
    ck(r > 0 && strstr(out, "RdcUsbMixerName=\r\n") != NULL,
       "a name list not given, the name empty");

    /* a buffer too small: refused, nothing written, nothing past its size touched */
    memset(&g, 0xAA, sizeof(g));
    r = svl_format(recs, 1, names, 2, g.b, 16);
    ck_int(r, -1, "a buffer too small refused");
    ck_int((long)(unsigned char)g.b[0], 0, "a buffer too small, the text zeroed");
    clean = 1;
    for (i = 0; i < (int)sizeof(g); i++)
        if (i >= 16 && p[i] != 0xAA) clean = 0;
    ck(clean, "a buffer too small, nothing past its size written");

    /* a record's own fields: the source's lowest bit, the mute as 0 or 1 */
    volrec(&recs[0], 1UL, 1UL, 2UL, 3UL, 4UL, 5UL, 6UL, RDCU_AS_MIC | RDCU_AS_CD, 2);
    r = svl_format(recs, 1, names, 2, out, sizeof(out));
    ck(r > 0, "a record with two sources written");
    ck(strstr(out, "RdcUsbMixerSource=MIC\r\n") != NULL, "the source's lowest bit");
    ck(strstr(out, "RdcUsbMixerMute=1\r\n") != NULL, "the mute taken as 0 or 1");
    volrec(&recs[0], 1UL, 0UL, 0UL, 0UL, 0UL, 0UL, 0UL, 0x40, 0);
    svl_format(recs, 1, names, 2, out, sizeof(out));
    ck(strstr(out, "RdcUsbMixerSource=NONE\r\n") != NULL, "a source not known is NONE");
}

static void test_parse(void)
{
    struct rdcu_volrec recs[16], want[2];
    static const char text[] =
        "; the mixer's settings, a comment\r\n"
        "[rdcusbmixer.abcdef]\r\n"
        "RdcUsbMixerMaster = 100,200\r\n"
        "rdcusbmixersynth=300\t,\t400\r\n"
        "RdcUsbMixerOther=5,5\r\n"
        "[RdcUsbMixer.zzz]\r\n"
        "RdcUsbMixerMaster=1,1\r\n"
        "[Other]\r\n"
        "RdcUsbMixerMaster=9,9\r\n"
        "[ RdcUsbMixer.1 ]\r\n"
        "RdcUsbMixerMute=9\r\n"
        "RdcUsbMixerSource=none\r\n"
        "RdcUsbMixerInput=70000,1\r\n";
    static const char lf[] =
        "[RdcUsbMixer.1]\nRdcUsbMixerMaster=10,20\nRdcUsbMixerSource=MIC";
    static const char mixed[] =
        "[RdcUsbMixer.2]\r\nRdcUsbMixerMaster=12,34\r\nRdcUsbMixerMaster=xx,5\r\n"
        "RdcUsbMixerNonsense=7\r\nRdcUsbMixerMute=\r\n";
    static const char twice[] =
        "[RdcUsbMixer.5]\r\nRdcUsbMixerMaster=1,1\r\n[Other]\r\nRdcUsbMixerMaster=2,2\r\n"
        "[RdcUsbMixer.5]\r\nRdcUsbMixerMaster=3,3\r\n";
    static const char cut[] = "[RdcUsbMixer.7]\r\nRdcUsbMixerMaster=12";
    char many[1024];
    int n, i, len = 0;

    golden_recs(want);
    n = svl_parse(golden, (unsigned)(sizeof(golden) - 1), recs, 16);
    ck_int(n, 2, "the form read: the records");
    ck(same_rec(&recs[0], &want[0]), "the form read: the first record");
    ck(same_rec(&recs[1], &want[1]), "the form read: the second record");

    /* LF alone, a record's line without its newline at the end */
    n = svl_parse(lf, (unsigned)strlen(lf), recs, 16);
    ck_int(n, 1, "an LF text read");
    ck_int((long)recs[0].key, 1, "an LF text, the key");
    ck_hex(recs[0].vol[0], 10UL | (20UL << 16), "an LF text, the volume");
    ck_int(recs[0].insrc, RDCU_AS_MIC, "an LF text, the source");

    n = svl_parse(text, (unsigned)(sizeof(text) - 1), recs, 16);
    ck_int(n, 2, "the mixed text: two records");
    ck_hex(recs[0].key, 0xABCDEFUL, "the mixed text: the first key, a letter's case");
    ck_hex(recs[0].vol[0], 200UL << 16 | 100UL, "the mixed text: spaces about the equals");
    ck_hex(recs[0].vol[2], 400UL << 16 | 300UL, "the mixed text: a tab between the numbers");
    ck_hex(recs[1].key, 1UL, "the mixed text: spaces inside the brackets");
    ck_int(recs[1].mute, 1, "a mute past 1 taken as 1");
    ck_int(recs[1].insrc, 0, "NONE's source");
    ck_hex(recs[1].vol[3], 65535UL | (1UL << 16), "a volume past 65535 taken as 65535");

    /* a value not of the form left as it was, and an unknown key passed over */
    n = svl_parse(mixed, (unsigned)strlen(mixed), recs, 16);
    ck_int(n, 1, "a malformed line: one record");
    ck_hex(recs[0].vol[0], 12UL | (34UL << 16), "a malformed value left as it was");
    ck_int(recs[0].mute, 0, "an empty mute left as it was");

    /* a repeated section updates its record; a section of another kind adds none */
    n = svl_parse(twice, (unsigned)strlen(twice), recs, 16);
    ck_int(n, 1, "a repeated section: one record");
    ck_hex(recs[0].vol[0], 3UL | (3UL << 16), "a repeated section: the later value");

    /* the seventeenth section replaces the oldest */
    for (i = 1; i <= 17; i++)
        len += sprintf(many + len, "[RdcUsbMixer.%X]\r\nRdcUsbMixerMaster=%u,0\r\n",
                       (unsigned)i, (unsigned)i);
    n = svl_parse(many, (unsigned)len, recs, 16);
    ck_int(n, 16, "seventeen sections: sixteen records");
    ck_int((long)recs[0].key, 2, "seventeen sections: the oldest gone");
    ck_int((long)recs[15].key, 17, "seventeen sections: the newest last");
    ck_hex(recs[15].vol[0], 17UL, "seventeen sections: the newest volume");
    n = svl_parse(many, (unsigned)len, recs, 2);
    ck_int(n, 2, "the caller's bound: two records");
    ck_int((long)recs[0].key, 16, "the caller's bound: the oldest of those gone");
    ck_int((long)recs[1].key, 17, "the caller's bound: the newest");
    n = svl_parse(many, (unsigned)len, recs, 0);
    ck_int(n, 0, "no room: no records");

    /* a source set and then NONE, in one section */
    {
        static const char twice_src[] =
            "[RdcUsbMixer.9]\r\nRdcUsbMixerSource=MIC\r\nRdcUsbMixerSource=NONE\r\n";
        n = svl_parse(twice_src, (unsigned)(sizeof(twice_src) - 1), recs, 16);
    }
    ck_int(n, 1, "a source then NONE: one record");
    ck_int(recs[0].insrc, 0, "a source then NONE: none");

    /* an empty text, a record list not given, and a line cut short */
    n = svl_parse("", 0, recs, 16);
    ck_int(n, 0, "an empty text");
    n = svl_parse(twice, (unsigned)strlen(twice), NULL, 16);
    ck_int(n, 0, "a record list not given: no records");
    n = svl_parse(cut, 34, recs, 16);
    ck_int(n, 1, "a text cut short: the section");
    ck_hex(recs[0].vol[0], 0UL, "a text cut short: the line not read");

    ck_int(svl_find(recs, 1, 7UL), 0, "a record found by its key");
    ck_int(svl_find(recs, 1, 8UL), -1, "a record not there");
}

static void test_key(void)
{
    ck_hex(svl_key(0x1234, 0x5678, "USB Headset"), 0xA26931B7UL, "the key of a headset");
    ck_hex(svl_key(0xFFFF, 0x0000, "A"), 0xD326618BUL, "the key of one letter");
    ck_hex(svl_key(0x8086, 0x7020, "USB Audio Device"), 0x6D06871CUL, "the key of an adapter");
    ck_hex(svl_key(0x0000, 0x0000, ""), 0UL, "the key of nothing");
}

/* ---- the file written (svl_write_file) ---- */

/* a file the writer names: 0 the settings file, 1 its backup, 2 the temporary */
static int fio_which(const char *path)
{
    size_t n = strlen(path);
    if (n >= 4 && !strcmp(path + n - 4, ".VOL")) return 0;
    if (n >= 4 && !strcmp(path + n - 4, ".BAK")) return 1;
    if (n >= 4 && !strcmp(path + n - 4, ".TMP")) return 2;
    return -1;
}

struct fio {
    struct svl_io io;
    int opens, writes, closes, removes, renames;
    char open_path[128];
    char rn_old[8][128], rn_new[8][128];
    unsigned wrote;
    char text[SVL_MAXTEXT];
    int have[3];                /* which of the file, its backup and the temporary are there */
    int data[3];                /* what each holds: 1 the old settings, 2 the new, 3 an older backup */
    int fail_write, fail_close;         /* the write or the close fails */
    int fail_tmp_to_vol;                /* the move of the temporary into place fails */
    int fail_bak_to_vol;                /* putting the backup back fails */
    int fail_remove_bak;                /* dropping the backup fails */
    int fail_vol_to_bak;                /* putting the old file aside fails */
    int fail_exists[3];                 /* asking whether a file is there answers an error */
    int exists_asked;
};

static struct fio fg;

static void *fio_open(const char *path);
static int fio_write(const void *p, unsigned long size, unsigned long n, void *f);
static int fio_close(void *f);
static int fio_remove(const char *path);
static int fio_rename(const char *oldp, const char *newp);
static int fio_exists(const char *path);

static void fio_reset(void)
{
    memset(&fg, 0, sizeof(fg));
    fg.io.open = fio_open;
    fg.io.write = fio_write;
    fg.io.close = fio_close;
    fg.io.remove = fio_remove;
    fg.io.rename = fio_rename;
    fg.io.exists = fio_exists;
}

static void *fio_open(const char *path)
{
    int k = fio_which(path);
    fg.opens++;
    strncpy(fg.open_path, path, sizeof(fg.open_path) - 1);
    fg.open_path[sizeof(fg.open_path) - 1] = 0;
    if (k >= 0) {
        fg.have[k] = 1;                 /* the file made (a leftover written over) */
        fg.data[k] = 2;
    }
    return &fg;
}

static int fio_write(const void *p, unsigned long size, unsigned long n, void *f)
{
    unsigned long bytes = size * n;
    (void)f;
    fg.writes++;
    if (fg.fail_write) return -1;
    if (fg.wrote + bytes > sizeof(fg.text)) return -1;
    memcpy(fg.text + fg.wrote, p, (size_t)bytes);
    fg.wrote += bytes;
    return 0;
}

static int fio_close(void *f)
{
    (void)f;
    fg.closes++;
    return fg.fail_close ? -1 : 0;
}

static int fio_remove(const char *path)
{
    int k = fio_which(path);
    fg.removes++;
    if (k < 0 || !fg.have[k]) return -1;        /* not there */
    if (k == 1 && fg.fail_remove_bak) return -1;
    fg.have[k] = 0;
    fg.data[k] = 0;
    return 0;
}

static int fio_rename(const char *oldp, const char *newp)
{
    int o = fio_which(oldp), n = fio_which(newp);
    fg.renames++;
    if (fg.renames <= 8) {
        strncpy(fg.rn_old[fg.renames - 1], oldp, sizeof(fg.rn_old[0]) - 1);
        strncpy(fg.rn_new[fg.renames - 1], newp, sizeof(fg.rn_new[0]) - 1);
    }
    if (o < 0 || n < 0) return -1;
    if (fg.have[n]) return -1;                  /* an existing destination refuses the move */
    if (!fg.have[o]) return -1;                 /* a source not there refuses the move */
    if (o == 2 && n == 0 && fg.fail_tmp_to_vol) return -1;
    if (o == 1 && n == 0 && fg.fail_bak_to_vol) return -1;
    if (o == 0 && n == 1 && fg.fail_vol_to_bak) return -1;
    fg.have[o] = 0;
    fg.have[n] = 1;
    fg.data[n] = fg.data[o];
    fg.data[o] = 0;
    return 0;
}

static int fio_exists(const char *path)
{
    int k = fio_which(path);
    fg.exists_asked++;
    if (k < 0) return 0;
    if (fg.fail_exists[k]) return -1;
    return fg.have[k] ? 1 : 0;
}

static void test_write_file(void)
{
    static const char text[] = "RdcUsbMixerMaster=1,2\r\n";
    int r;

    /* a write in place: the temporary written and closed, the old put aside, the
       new moved in, the old copy dropped */
    fio_reset();
    fg.have[0] = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "the file written");
    ck_str(fg.open_path, "RDCUSND.TMP", "the temporary's name");
    ck_int((long)fg.writes, 1, "one write");
    ck_int((long)fg.wrote, (long)strlen(text), "the whole text written");
    ck(memcmp(fg.text, text, strlen(text)) == 0, "the text written as it is");
    ck_int((long)fg.closes, 1, "one close");
    ck_int((long)fg.have[0], 1, "the file in place");
    ck_int((long)fg.have[1], 0, "no backup left");
    ck_int((long)fg.have[2], 0, "no temporary left");
    ck_int((long)fg.renames, 2, "the old aside, the new in its place");
    ck_str(fg.rn_old[0], "RDCUSND.VOL", "the old file's name");
    ck_str(fg.rn_new[0], "RDCUSND.BAK", "the old file put aside");
    ck_str(fg.rn_old[1], "RDCUSND.TMP", "the new file's name");
    ck_str(fg.rn_new[1], "RDCUSND.VOL", "the new file moved into place");
    ck_int((long)fg.removes, 1, "the old copy dropped");

    /* the first write, no old file: nothing to put aside, nothing to drop */
    fio_reset();
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "a first write in place");
    ck_int((long)fg.have[0], 1, "the file made");
    ck_int((long)fg.have[1], 0, "no backup");
    ck_int((long)fg.have[2], 0, "no temporary");
    ck_int((long)fg.removes, 0, "no old copy to drop");

    /* a short write: refused, the old file left, the temporary dropped */
    fio_reset();
    fg.have[0] = 1;
    fg.fail_write = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "a short write refused");
    ck_int((long)fg.renames, 0, "the old file not touched");
    ck_int((long)fg.closes, 1, "the temporary closed");
    ck_int((long)fg.have[0], 1, "the old file left");
    ck_int((long)fg.have[2], 0, "the temporary dropped");

    /* a failed close: refused, the old file left */
    fio_reset();
    fg.have[0] = 1;
    fg.fail_close = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "a failed close refused");
    ck_int((long)fg.renames, 0, "the old file not touched");
    ck_int((long)fg.have[0], 1, "the old file left");
    ck_int((long)fg.have[2], 0, "the temporary dropped");

    /* the replacement fails after the old file was put aside: the old file put
       back, the temporary dropped */
    fio_reset();
    fg.have[0] = 1;
    fg.fail_tmp_to_vol = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "a failed replacement refused");
    ck_int((long)fg.have[0], 1, "the old file put back");
    ck_int((long)fg.have[1], 0, "no backup left");
    ck_int((long)fg.have[2], 0, "the temporary dropped");

    /* a leftover backup with the file there (a save cut short after the move in):
       the stale backup is dropped and the save goes through */
    fio_reset();
    fg.have[0] = 1;
    fg.have[1] = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "a leftover backup dropped and the file written");
    ck_int((long)fg.have[0], 1, "the file in place");
    ck_int((long)fg.have[1], 0, "the stale backup dropped");
    ck_int((long)fg.have[2], 0, "no temporary left");

    /* a backup with no file (a save cut short after the put-aside): the backup,
       the last valid settings, is put back and the save goes through */
    fio_reset();
    fg.have[1] = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "a leftover backup put back and the file written");
    ck_int((long)fg.have[0], 1, "the file in place");
    ck_int((long)fg.have[1], 0, "no backup left");

    /* the backup could not be dropped: the file is in place all the same, and the
       next save drops the stale backup first */
    fio_reset();
    fg.have[0] = 1;
    fg.fail_remove_bak = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "the file in place though the backup could not be dropped");
    ck_int((long)fg.have[0], 1, "the file in place");
    ck_int((long)fg.have[1], 1, "the stale backup left");
    fg.fail_remove_bak = 0;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "the next save goes through");
    ck_int((long)fg.have[0], 1, "the file in place again");
    ck_int((long)fg.have[1], 0, "the stale backup dropped");

    /* the replacement fails and the old file cannot be put back: the old file's
       copy is kept, and the next save puts it back */
    fio_reset();
    fg.have[0] = 1;
    fg.fail_tmp_to_vol = 1;
    fg.fail_bak_to_vol = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "a failed replacement with the old file not put back");
    ck_int((long)fg.have[0], 0, "the file gone");
    ck_int((long)fg.have[1], 1, "the old file's copy kept");
    ck_int((long)fg.have[2], 1, "the new file kept as the temporary");
    fg.fail_tmp_to_vol = 0;
    fg.fail_bak_to_vol = 0;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "the next save puts the backup back and writes");
    ck_int((long)fg.have[0], 1, "the file in place");
    ck_int((long)fg.have[1], 0, "no backup left");

    /* the review's sequence: a backup with no file, putting it back and the move of the
       new file both failing: refused, the backup (the only settings) kept */
    fio_reset();
    fg.have[1] = 1;
    fg.data[1] = 1;
    fg.fail_bak_to_vol = 1;
    fg.fail_tmp_to_vol = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "a backup that cannot be put back: refused");
    ck_int((long)fg.have[1], 1, "the backup kept");
    ck_int((long)fg.data[1], 1, "the backup's settings as they were");
    ck_int((long)fg.have[0], 0, "no file made");
    ck_int((long)fg.have[2], 0, "the temporary dropped");
    fg.fail_bak_to_vol = 0;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "the backup put back, the move still failing: refused");
    ck_int((long)fg.data[0], 1, "the backup's settings now the file");
    fg.fail_tmp_to_vol = 0;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, 0, "and the next save goes through");
    ck_int((long)fg.data[0], 2, "the new settings in place");

    /* a stale backup that cannot be dropped: refused, the file and the backup left */
    fio_reset();
    fg.have[0] = fg.have[1] = 1;
    fg.data[0] = 1;
    fg.data[1] = 3;
    fg.fail_remove_bak = 1;
    r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
    ck_int(r, -1, "a stale backup that cannot be dropped: refused");
    ck_int((long)fg.data[0], 1, "the file as it was");
    ck_int((long)fg.renames, 0, "nothing renamed");

    /* what is there cannot be told: refused before anything is renamed or dropped */
    {
        int k;
        for (k = 0; k < 2; k++) {
            fio_reset();
            fg.have[1] = 1;
            fg.data[1] = 1;
            fg.fail_exists[k] = 1;
            r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
            ck_int(r, -1, k ? "the backup's presence not told: refused" : "the file's presence not told: refused");
            ck_int((long)fg.renames, 0, "nothing renamed");
            ck_int((long)fg.data[1], 1, "the backup as it was");
        }
    }

    /* every start (the file, the backup, a leftover temporary, each there or not) with
       every set of failures: the last valid settings (the file where it is there, else
       the backup) are never lost. A save that went through leaves the new settings in
       the file; one refused leaves the last valid ones in the file, or, where the file
       is gone, in the backup */
    {
        int st, fl, bad = 0, runs = 0;
        for (st = 0; st < 8; st++)
            for (fl = 0; fl < 256; fl++) {
                int last;
                fio_reset();
                fg.have[0] = st & 1;
                fg.data[0] = st & 1 ? 1 : 0;
                fg.have[1] = (st >> 1) & 1;
                fg.data[1] = (st >> 1) & 1 ? 3 : 0;
                fg.have[2] = (st >> 2) & 1;
                fg.data[2] = (st >> 2) & 1 ? 4 : 0;
                fg.fail_tmp_to_vol = fl & 1;
                fg.fail_bak_to_vol = (fl >> 1) & 1;
                fg.fail_remove_bak = (fl >> 2) & 1;
                fg.fail_vol_to_bak = (fl >> 3) & 1;
                fg.fail_exists[0] = (fl >> 4) & 1;
                fg.fail_exists[1] = (fl >> 5) & 1;
                fg.fail_write = (fl >> 6) & 1;
                fg.fail_close = (fl >> 7) & 1;
                last = fg.have[0] ? fg.data[0] : fg.data[1];
                r = svl_write_file(&fg.io, "RDCUSND.VOL", text, (unsigned)strlen(text));
                runs++;
                if (r == 0 ? !(fg.have[0] && fg.data[0] == 2)
                           : last && !(fg.have[0] ? fg.data[0] == last : fg.have[1] && fg.data[1] == last)) {
                    if (!bad)
                        printf("FAIL the last valid settings lost: start %d, failures %02X, answer %d\n", st, fl, r);
                    bad++;
                }
            }
        ck(bad == 0 && runs == 2048, "every start and every set of failures: the last valid settings kept");
    }

    /* nothing to write, or no writer, or a path too short, refused without a call */
    fio_reset();
    ck_int(svl_write_file(&fg.io, "RDCUSND.VOL", NULL, 0), 0, "no text, nothing written");
    ck_int((long)fg.opens, 0, "no text, the file not opened");
    ck_int(svl_write_file(&fg.io, "", NULL, 0), -1, "empty path refused even with no text");
    ck_int(mix_write_settings(&fg.io, "", "", 0), -1,
           "the mixer save fails with an empty path and no formatted text");
    ck_int(mix_write_settings(&fg.io, "RDCUSND.VOL", "", 0), 0,
           "the mixer save with a path and no formatted text succeeds");
    ck_int(svl_write_file(&fg.io, "", text, (unsigned)strlen(text)), -1,
           "empty path refused with text");
    ck_int((long)fg.opens, 0, "empty path, nothing opened");
    fio_reset();
    ck_int(svl_write_file(NULL, "RDCUSND.VOL", text, (unsigned)strlen(text)), -1,
           "no writer refused");
    fio_reset();
    ck_int(svl_write_file(&fg.io, "X", text, (unsigned)strlen(text)), -1,
           "a path too short refused");
    ck_int((long)fg.opens, 0, "a path too short, nothing opened");
}

/* ---- the recording source's selector (mix_src) ---- */

static void test_src(void)
{
    struct mix_src s;
    int n, en, sel;

    /* a device offering the microphone, the line and the CD, the line in use */
    s.offered = RDCU_AS_MIC | RDCU_AS_LINE | RDCU_AS_CD;
    s.cur = RDCU_AS_LINE;
    s.ok = 0;
    ck_int(mix_src_read(&s, 1, RDCU_AS_LINE), 0, "a read that took: no retry");
    sel = mix_src_view(&s, &n, &en);
    ck(sel == 1 && n == 3 && en == 1, "the line shown, the selector usable");

    /* an accepted change, then a read that fails: the accepted source is shown, not the
       one before it, the selector disabled and a retry due */
    mix_src_set(&s, 1, RDCU_AS_MIC);
    ck_int(s.cur, RDCU_AS_MIC, "an accepted change is the source now");
    ck_int(mix_src_read(&s, 0, 0), 1, "a read that failed: a retry due");
    sel = mix_src_view(&s, &n, &en);
    ck(sel == 0 && en == 0, "the accepted source shown, the selector disabled");

    /* a refused change, then the volumes read and the source's read failing again: the
       retry stays due whatever the volumes did, the last confirmed source shown */
    mix_src_set(&s, 0, RDCU_AS_CD);
    ck_int(s.cur, RDCU_AS_MIC, "a refused change leaves the confirmed source");
    ck_int(mix_src_read(&s, 0, 0), 1, "the source's read failing: still a retry due");
    sel = mix_src_view(&s, &n, &en);
    ck(sel == 0 && en == 0, "still the confirmed source, still disabled");

    /* the retry takes, with the driver's answer, which another program may have changed */
    ck_int(mix_src_read(&s, 1, RDCU_AS_CD), 0, "the retry took: no retry due");
    sel = mix_src_view(&s, &n, &en);
    ck(sel == 2 && en == 1, "the driver's source shown, the selector usable again");

    /* one source offered: shown, nothing to choose; a source not offered: none shown */
    s.offered = RDCU_AS_MIC;
    s.cur = RDCU_AS_MIC;
    ck_int(mix_src_read(&s, 1, RDCU_AS_MIC), 0, "one source read");
    sel = mix_src_view(&s, &n, &en);
    ck(sel == 0 && n == 1 && en == 0, "one source: shown, the selector not usable");
    ck_int(mix_src_read(&s, 1, RDCU_AS_AUX), 0, "a source not offered read");
    sel = mix_src_view(&s, &n, &en);
    ck(sel == -1, "a source not offered: none selected");
}

/* ---- the save after an accepted change (mix_save) ---- */

static void test_save(void)
{
    struct mix_save s;
    memset(&s, 0, sizeof(s));
    ck_int(mix_save_done(&s, 1), 0, "a save that went through: nothing told");
    ck(!s.pending, "nothing pending");
    /* the driver's records or its path not answered, then the file not written: told once,
       asked again until it goes through */
    ck_int(mix_save_done(&s, 0), 1, "a failed save (the records not answered): told");
    ck(s.pending, "a failed save pending for the timer");
    ck_int(mix_save_done(&s, 0), 0, "failed again (the path not answered): not told again");
    ck(s.pending, "still pending");
    ck_int(mix_save_done(&s, 1), 0, "the timer's save went through: nothing told");
    ck(!s.pending && !s.said, "nothing pending, the next failure told again");
    ck_int(mix_save_done(&s, 0), 1, "a later failure: told again");
}

int main(void)
{
    test_save();
    test_src();
    test_controls();
    test_key();
    test_format();
    test_parse();
    test_write_file();
    printf("mixtest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
