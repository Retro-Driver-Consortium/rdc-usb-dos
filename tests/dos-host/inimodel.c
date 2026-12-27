/* inimodel.c - src/common/rdcuini.c, the mixer settings file RDCUSND.VOL read
   as INI text, against record 0035, section 5 (roadmap question 834).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src and scripts/build.sh; a failure stops the build. Each altered copy of
   rdcuini.c that tests/dos-host/inialter.py makes must fail it.

   The cases: a good file with every key, CRLF and LF alone and mixed, a last
   line with no line end, blank, space and TAB lines, and both comment forms; a
   key outside a section; an unknown key and an unknown section, each logged
   and passed over; a malformed section (no ']', seven or nine digits, a
   digit that is not hexadecimal, text after the ']'); a section named twice;
   sixteen sections and a seventeenth, the oldest replaced; the volume keys'
   two numbers and one, spaces about the comma, 0 and 65535, and values past
   either bound taken as the nearer one; a volume, mute or source value that is
   not read, the key passed over, the other keys read; the source's six words
   in either case; the name read and passed over; a line too long, and a line
   of 20 KB, passed over with the next line read; a line with no '=' and one
   with no key; a section of this file's name in either case with spaces about
   it; the records held to the caller's maximum; the host's own state (the
   path, the records got, set and found) and a path longer than the answer. */
#include <stdio.h>
#include <string.h>
#include "rdcuini.h"

static unsigned checks, failures;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok) {
        failures++;
        printf("inimodel: FAIL %s\n", what);
    }
}

/* the log the parser is given: its lines joined, and how many there were */
static char logbuf[8192];
static unsigned logn, logcount;
static void putlog(const char *s)
{
    unsigned n = (unsigned)strlen(s);
    if (logn + n + 1 < sizeof(logbuf)) {
        memcpy(logbuf + logn, s, n);
        logn += n;
        logbuf[logn] = 0;
    }
    logcount++;
}

static struct rdcu_volrec recs[RDCU_VOLS_MAX];
static int maxrec = RDCU_VOLS_MAX;

/* the text parsed into recs, with the log reset first; the records made */
static int parse(const char *text)
{
    memset(recs, 0xAA, sizeof(recs));
    logbuf[0] = 0;
    logn = logcount = 0;
    return rdcu_ini_parse(text, (unsigned long)strlen(text), recs, maxrec, putlog);
}

/* a log line holding needle */
static int logged(const char *needle)
{
    return strstr(logbuf, needle) != NULL;
}

static void good_cases(void)
{
    static const char crlf[] =
        "[RdcUsbMixer.00112233]\r\n"
        "RdcUsbMixerName=Headset 7, USB\r\n"
        "RdcUsbMixerMaster=65535,32768\r\n"
        "RdcUsbMixerWave=1000,2000\r\n"
        "RdcUsbMixerSynth=0,0\r\n"
        "RdcUsbMixerInput=1\r\n"
        "RdcUsbMixerCd=65535,65535\r\n"
        "RdcUsbMixerLine= 42 , 43 \r\n"
        "RdcUsbMixerMute=1\r\n"
        "RdcUsbMixerSource=MIC\r\n"
        "\r\n"
        "; a comment\r\n"
        "   \t \r\n"
        "# another comment\r\n"
        "[RdcUsbMixer.aAbBcCdD]\r\n"
        "RdcUsbMixerWave=7,8\r\n";
    static const char lf[] =
        "[RdcUsbMixer.00112233]\n"
        "RdcUsbMixerMaster=65535,32768\n"
        "RdcUsbMixerWave=1000,2000\n"
        "RdcUsbMixerSource=MIC\n"
        "RdcUsbMixerMute=1\n";
    static const char mixed[] =
        "[RdcUsbMixer.00112233]\r\n"
        "RdcUsbMixerWave=1000,2000\n"
        "RdcUsbMixerMute=1\r\n";
    static const char tail[] =
        "[RdcUsbMixer.00112233]\r\n"
        "RdcUsbMixerWave=3,4";
    int n;
    n = parse(crlf);
    check("good CRLF: two records", n == 2);
    check("good CRLF: the first key", recs[0].key == 0x00112233UL);
    check("good CRLF: master", recs[0].vol[RDCU_MX_MASTER] == (65535UL | (32768UL << 16)));
    check("good CRLF: wave", recs[0].vol[RDCU_MX_WAVE] == (1000UL | (2000UL << 16)));
    check("good CRLF: synth", recs[0].vol[RDCU_MX_SYNTH] == 0);
    check("good CRLF: input, one number for both", recs[0].vol[RDCU_MX_INPUT] == (1UL | (1UL << 16)));
    check("good CRLF: cd", recs[0].vol[RDCU_MX_CD] == (65535UL | (65535UL << 16)));
    check("good CRLF: line, spaces about the comma", recs[0].vol[RDCU_MX_LINE] == (42UL | (43UL << 16)));
    check("good CRLF: mute", recs[0].mute == 1);
    check("good CRLF: source MIC", recs[0].insrc == RDCU_AS_MIC);
    check("good CRLF: the second key", recs[1].key == 0xAABBCCDDUL);
    check("good CRLF: the second's wave", recs[1].vol[RDCU_MX_WAVE] == (7UL | (8UL << 16)));
    check("good CRLF: the second's master left 0", recs[1].vol[RDCU_MX_MASTER] == 0);
    check("good CRLF: nothing logged", logcount == 0);
    n = parse(lf);
    check("LF alone: a record", n == 1 && recs[0].key == 0x00112233UL);
    check("LF alone: master", n == 1 && recs[0].vol[RDCU_MX_MASTER] == (65535UL | (32768UL << 16)));
    check("LF alone: source", n == 1 && recs[0].insrc == RDCU_AS_MIC);
    check("LF alone: nothing logged", logcount == 0);
    n = parse(mixed);
    check("CRLF and LF mixed: a record and its keys", n == 1 && recs[0].vol[RDCU_MX_WAVE] == (1000UL | (2000UL << 16)) &&
          recs[0].mute == 1);
    n = parse(tail);
    check("a last line with no line end: read", n == 1 && recs[0].vol[RDCU_MX_WAVE] == (3UL | (4UL << 16)));
}

static void line_cases(void)
{
    int n;
    n = parse("RdcUsbMixerWave=1,2\r\n[RdcUsbMixer.00000001]\r\nRdcUsbMixerWave=3,4\r\n");
    check("a key outside a section: passed over, logged", n == 1 && recs[0].vol[RDCU_MX_WAVE] == (3UL | (4UL << 16)) &&
          logged("outside a section") && logcount == 1);
    n = parse("[RdcUsbMixer.00000001]\r\nRdcUsbMixerBogus=1\r\nRdcUsbMixerMute=1\r\n");
    check("an unknown key: passed over, logged, the next key read",
          n == 1 && recs[0].mute == 1 && logged("unknown key 'RdcUsbMixerBogus'") && logcount == 1);
    n = parse("[Foo]\r\nRdcUsbMixerMute=1\r\n");
    check("a section this file does not use: logged, and its keys are outside one",
          n == 0 && logged("section this file does not use") && logged("outside a section"));
    n = parse("[RdcUsbMixer.00000005]\r\nRdcUsbMixerMute=1\r\n[Foo]\r\nRdcUsbMixerWave=1,2\r\n");
    check("a section this file does not use after one of its own: the keys after it are outside one",
          n == 1 && recs[0].mute == 1 && recs[0].vol[RDCU_MX_WAVE] == 0 && logged("outside a section"));
    n = parse("[RdcUsbMixer.00000001\r\n[RdcUsbMixer.0000001]\r\n[RdcUsbMixer.000000001]\r\n"
              "[RdcUsbMixer.0000000G]\r\n[RdcUsbMixer.00000001] junk\r\n");
    check("a malformed section, five ways: none used, each logged",
          n == 0 && logged("section this file does not use"));
    n = parse("[ RdcUsbMixer.00000002 ]\r\nRdcUsbMixerMute=1\r\n");
    check("spaces about the section's name: read", n == 1 && recs[0].key == 2 && recs[0].mute == 1);
    n = parse("[rdcusbmixer.00000003]\r\nrdcusbmixermute=1\r\n");
    check("the section and the keys in lower case: read", n == 1 && recs[0].key == 3 && recs[0].mute == 1 &&
          logcount == 0);
    n = parse("[RdcUsbMixer.00000004]\r\nRdcUsbMixerWave=1,2\r\n[RdcUsbMixer.00000004]\r\nRdcUsbMixerMute=1\r\n");
    check("a section named twice: one record, the later key applied",
          n == 1 && recs[0].vol[RDCU_MX_WAVE] == (1UL | (2UL << 16)) && recs[0].mute == 1);
    n = parse("[RdcUsbMixer.00000001]\r\nRdcUsbMixerMute\r\n=1\r\n");
    check("a line with no '=' and one with no key: both logged, nothing read",
          n == 1 && logcount == 2 && logged("no '='") && logged("no key"));
    n = parse("");
    check("an empty file: no record, nothing logged", n == 0 && logcount == 0);
    n = parse("; only a comment\r\n# and another");
    check("comments only: no record, nothing logged", n == 0 && logcount == 0);
    n = parse("[RdcUsbMixer.00000001]");
    check("a section alone: one record of zeros", n == 1 && recs[0].key == 1 &&
          recs[0].vol[RDCU_MX_MASTER] == 0 && recs[0].insrc == RDCU_AS_NONE && recs[0].mute == 0);
}

static void full_cases(void)
{
    static char text[24000];
    int n, i, p;
    n = 0;
    for (i = 0; i <= 16; i++) n += sprintf(text + n, "[RdcUsbMixer.%08lX]\r\nRdcUsbMixerMute=%d\r\n", 0x100UL + i, i & 1);
    n = parse(text);
    check("seventeen sections: sixteen records", n == RDCU_VOLS_MAX);
    check("seventeen sections: the first (key 100h) replaced by the seventeenth",
          recs[0].key == 0x101 && recs[RDCU_VOLS_MAX - 1].key == 0x110);
    check("seventeen sections: the keys kept in the file's order",
          recs[1].key == 0x102 && recs[RDCU_VOLS_MAX - 2].key == 0x10F);
    /* sixteen records of every documented key: more than 4 KB, so that the whole file is
       read and the last device is not dropped (the shell's read holds it all, SETT_MAX) */
    n = 0;
    for (i = 0; i < 16; i++) {
        n += sprintf(text + n, "[RdcUsbMixer.%08lX]\r\nRdcUsbMixerName=Device %d\r\n", 0x200UL + i, i);
        n += sprintf(text + n, "RdcUsbMixerMaster=65535,32768\r\nRdcUsbMixerWave=1000,2000\r\n");
        n += sprintf(text + n, "RdcUsbMixerSynth=0,0\r\nRdcUsbMixerInput=1,2\r\nRdcUsbMixerCd=3,4\r\n");
        n += sprintf(text + n, "RdcUsbMixerLine=5,6\r\nRdcUsbMixerMute=%d\r\nRdcUsbMixerSource=MIC\r\n", i & 1);
    }
    p = parse(text);
    check("sixteen full records: all read, the last device not dropped",
          p == 16 && recs[0].key == 0x200 && recs[15].key == 0x20F &&
          recs[15].vol[RDCU_MX_MASTER] == (65535UL | (32768UL << 16)) && recs[15].mute == 1);
    maxrec = 2;
    n = parse("[RdcUsbMixer.00000001]\r\n[RdcUsbMixer.00000002]\r\n[RdcUsbMixer.00000003]\r\n");
    check("a caller's maximum of 2: the third section replaces the oldest", n == 2 && recs[0].key == 2 && recs[1].key == 3);
    maxrec = RDCU_VOLS_MAX;
    /* a line too long, and one of 20 KB, each passed over and the next line read */
    n = sprintf(text, "[RdcUsbMixer.00000001]\r\nRdcUsbMixerName=");
    for (i = 0; i < 200; i++) text[n++] = 'x';
    n += sprintf(text + n, "\r\nRdcUsbMixerMute=1\r\n");
    text[n] = 0;
    p = parse(text);
    check("a value too long: logged, passed over, the next key read", p == 1 && recs[0].mute == 1 &&
          logged("line too long"));
    n = sprintf(text, "[RdcUsbMixer.00000002]\r\nRdcUsbMixerBogus=");
    for (i = 0; i < 20000; i++) text[n++] = 'y';
    n += sprintf(text + n, "\r\nRdcUsbMixerMute=1\r\n");
    text[n] = 0;
    p = parse(text);
    check("a line of 20 KB: no overflow, logged, the next key read", p == 1 && recs[0].mute == 1 &&
          logged("line too long") && logcount == 1);
}

static void value_cases(void)
{
    static const struct { const char *v; unsigned long want; } vol[] = {
        { "0", 0 }, { "1", 1UL | (1UL << 16) }, { "65535", 65535UL | (65535UL << 16) },
        { "65536", 65535UL | (65535UL << 16) }, { "70000", 65535UL | (65535UL << 16) },
        { "999999999999999999", 65535UL | (65535UL << 16) }, { "-5", 0 },
        { "+7", 7UL | (7UL << 16) }, { "1,2", 1UL | (2UL << 16) }, { "0,65535", 0xFFFF0000UL },
        { "65535,0", 65535UL }, { "  8 , 9  ", 8UL | (9UL << 16) }
    };
    static const char *bad[] = { "abc", "1,", ",2", "1,2,3", "1.5", "0x10", "", "-", "1 2", "1, 2 ,3" };
    static const struct { const char *v; unsigned char want; } mute[] = {
        { "0", 0 }, { "1", 1 }, { "2", 1 }, { "9", 1 }, { "-1", 0 }, { "65536", 1 }
    };
    static const struct { const char *v; unsigned char want; } src[] = {
        { "NONE", RDCU_AS_NONE }, { "MIC", RDCU_AS_MIC }, { "LINE", RDCU_AS_LINE }, { "CD", RDCU_AS_CD },
        { "AUX", RDCU_AS_AUX }, { "MIX", RDCU_AS_MIX }, { "mic", RDCU_AS_MIC }, { "Mix", RDCU_AS_MIX }
    };
    char text[256];
    unsigned k;
    int n;
    for (k = 0; k < sizeof(vol) / sizeof(vol[0]); k++) {
        sprintf(text, "[RdcUsbMixer.00000001]\r\nRdcUsbMixerMaster=%s\r\n", vol[k].v);
        n = parse(text);
        check("a volume value read", n == 1 && recs[0].vol[RDCU_MX_MASTER] == vol[k].want);
        if (n != 1 || recs[0].vol[RDCU_MX_MASTER] != vol[k].want) printf("inimodel:   in \"%s\"\n", vol[k].v);
    }
    for (k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        sprintf(text, "[RdcUsbMixer.00000001]\r\nRdcUsbMixerMaster=%s\r\nRdcUsbMixerLine=1,2\r\n", bad[k]);
        n = parse(text);
        check("a volume value not read: the key passed over, logged, the next key read",
              n == 1 && recs[0].vol[RDCU_MX_MASTER] == 0 && recs[0].vol[RDCU_MX_LINE] == (1UL | (2UL << 16)) &&
              logged("value of 'RdcUsbMixerMaster' not read") && logcount == 1);
        if (!(n == 1 && recs[0].vol[RDCU_MX_MASTER] == 0 && recs[0].vol[RDCU_MX_LINE] == (1UL | (2UL << 16))))
            printf("inimodel:   in \"%s\"\n", bad[k]);
    }
    for (k = 0; k < sizeof(mute) / sizeof(mute[0]); k++) {
        sprintf(text, "[RdcUsbMixer.00000001]\r\nRdcUsbMixerMute=%s\r\n", mute[k].v);
        n = parse(text);
        check("a mute value read, out of range the nearer bound", n == 1 && recs[0].mute == mute[k].want);
        if (n != 1 || recs[0].mute != mute[k].want) printf("inimodel:   in \"%s\"\n", mute[k].v);
    }
    n = parse("[RdcUsbMixer.00000001]\r\nRdcUsbMixerMute=yes\r\n");
    check("a mute value not read: the key passed over, logged", n == 1 && recs[0].mute == 0 &&
          logged("value of 'RdcUsbMixerMute' not read"));
    for (k = 0; k < sizeof(src) / sizeof(src[0]); k++) {
        sprintf(text, "[RdcUsbMixer.00000001]\r\nRdcUsbMixerSource=%s\r\n", src[k].v);
        n = parse(text);
        check("a source word read", n == 1 && recs[0].insrc == src[k].want && logcount == 0);
        if (n != 1 || recs[0].insrc != src[k].want) printf("inimodel:   in \"%s\"\n", src[k].v);
    }
    n = parse("[RdcUsbMixer.00000001]\r\nRdcUsbMixerSource=SPDIF\r\n");
    check("a source word not read: the key passed over, logged", n == 1 && recs[0].insrc == RDCU_AS_NONE &&
          logged("value of 'RdcUsbMixerSource' not read"));
}

static void host_cases(void)
{
    static const char file[] =
        "[RdcUsbMixer.0000000A]\r\nRdcUsbMixerMaster=3,4\r\nRdcUsbMixerMute=1\r\n"
        "[RdcUsbMixer.0000000B]\r\nRdcUsbMixerWave=5,6\r\n";
    static const char sec[] = "[RdcUsbMixer.00000001]\r\n";
    char path[160], got[160];
    struct rdcu_volrec rec;
    int n;
    unsigned long r;
    n = rdcu_ini_read(file, (unsigned long)strlen(file), "C:\\RDCU\\RDCUSND.VOL");
    check("the host's read: two records", n == 2 && rdcu_ini_count() == 2);
    n = rdcu_ini_get(recs, RDCU_VOLS_MAX);
    check("the host's get: both records", n == 2 && recs[0].key == 0x0A && recs[1].key == 0x0B &&
          recs[0].vol[RDCU_MX_MASTER] == (3UL | (4UL << 16)) && recs[0].mute == 1);
    n = rdcu_ini_get(recs, 1);
    check("the host's get, room for one: one record", n == 1 && recs[0].key == 0x0A);
    check("the host's get, no room: none", rdcu_ini_get(recs, 0) == 0);
    r = rdcu_ini_path(got, sizeof(got));
    check("the host's path: the file read from", r == (unsigned long)strlen("C:\\RDCU\\RDCUSND.VOL") + 1 &&
          strcmp(got, "C:\\RDCU\\RDCUSND.VOL") == 0);
    r = rdcu_ini_path(got, 5);
    check("the host's path, 5 bytes: held", r == 5 && strcmp(got, "C:\\R") == 0);
    check("the host's path, no room: 0", rdcu_ini_path(got, 0) == 0);
    check("the host's find: the second", rdcu_ini_find(0x0B, &rec) && rec.vol[RDCU_MX_WAVE] == (5UL | (6UL << 16)));
    check("the host's find: a key not there", !rdcu_ini_find(0x0C, &rec));
    memset(&rec, 0, sizeof(rec));
    rec.key = 0x0C;
    rec.vol[RDCU_MX_LINE] = (9UL | (10UL << 16));
    rec.insrc = RDCU_AS_LINE;
    n = rdcu_ini_set(&rec, 1);
    check("the host's set: one record replaces the two", n == 1 && rdcu_ini_count() == 1 &&
          rdcu_ini_find(0x0C, &rec) && rec.vol[RDCU_MX_LINE] == (9UL | (10UL << 16)) && rec.insrc == RDCU_AS_LINE);
    n = rdcu_ini_set(&rec, 0);
    check("the host's set, none: the records empty", n == 0 && rdcu_ini_count() == 0);
    n = rdcu_ini_read(NULL, 0, "D:\\NOSUCH.VOL");
    check("the host's read of no file: no record, the path still given", n == 0 && rdcu_ini_count() == 0 &&
          rdcu_ini_path(got, sizeof(got)) == (unsigned long)strlen("D:\\NOSUCH.VOL") + 1 &&
          strcmp(got, "D:\\NOSUCH.VOL") == 0);
    memset(path, 'p', sizeof(path));
    path[sizeof(path) - 1] = 0;
    n = rdcu_ini_read(sec, (unsigned long)strlen(sec), path);
    check("the host's read of a 159-byte path: one record", n == 1 && rdcu_ini_count() == 1);
    r = rdcu_ini_path(got, sizeof(got));
    check("a path longer than the answer: held to 127 bytes with its zero", r == RDCU_VOLS_PATHMAX &&
          strlen(got) == RDCU_VOLS_PATHMAX - 1);
    n = rdcu_ini_read(sec, (unsigned long)strlen(sec), "");
    got[0] = 'x';
    r = rdcu_ini_path(got, sizeof(got));
    check("an empty path keeps the records and gives only a zero",
          n == 1 && rdcu_ini_count() == 1 && r == 1 && got[0] == 0);
    rdcu_ini_reset();
    check("the host's reset: nothing kept", rdcu_ini_count() == 0);
    check("the keys' names, for the writers: the first and the last",
          rdcu_ini_keyname(0) != 0 && strcmp(rdcu_ini_keyname(0), "RdcUsbMixerName") == 0 &&
          rdcu_ini_keyname(8) != 0 && strcmp(rdcu_ini_keyname(8), "RdcUsbMixerSource") == 0);
    check("the keys' names past the last: none", rdcu_ini_keyname(9) == 0);
}

int main(void)
{
    good_cases();
    line_cases();
    full_cases();
    value_cases();
    host_cases();
    printf("inimodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
