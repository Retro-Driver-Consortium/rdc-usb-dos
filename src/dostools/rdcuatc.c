/* rdcuatc.c - the parts of RDCUATST.EXE that need neither DOS nor the driver.
   From WINUSB 1.4-pre's src/tools/audtest.c, SHA-256
   25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7,
   which carries no notice of its own; placed by scripts/arrival/atst-ranges.json. */
#include <ctype.h>
#include <string.h>
#include "rdcuatc.h"

void at_srcnames(unsigned s, char *out)
{
    static const char *const n[] = { "mic", "line", "cd", "aux", "mix" };
    int i;
    out[0] = 0;
    for (i = 0; i < 5; i++)
        if (s & (1 << i)) {
            if (out[0]) strcat(out, ",");
            strcat(out, n[i]);
        }
    if (!out[0]) strcpy(out, "-");
}

const char *at_error(int st)
{
    static const char *const names[] = {
        "ok", "bad function", "no device", "I/O error", "buffer too small",
        "busy", "core not active", "core unavailable", "denied", "bad argument",
        "pending", "USB stall", "timed out", "cancelled", "unsupported"
    };
    return st >= 0 && (unsigned)st < sizeof(names) / sizeof(names[0]) ? names[st] : "error";
}

/* ---------------------------------------------------------------- mixer */

const char *const at_mxname[] = { "master", "wave", "synth", "input", "cd", "line" };

static int equal(const char *a, const char *b)
{
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
        a++;
        b++;
    }
    return toupper((unsigned char)*a) == toupper((unsigned char)*b);
}

static int number(const char *s, unsigned long lo, unsigned long hi, unsigned long *out)
{
    unsigned long n = 0;
    if (!*s) return 0;
    for (; *s; s++) {
        unsigned digit = (unsigned)(*s - '0');
        if (digit > 9 || n > hi / 10 || (n == hi / 10 && digit > hi % 10)) return 0;
        n = n * 10 + digit;
    }
    if (n < lo) return 0;
    *out = n;
    return 1;
}

#define ARG(i, lo, hi, field) do { \
    if (argc > (i)) { \
        if (!number(argv[i], lo, hi, &v)) return 0; \
        a->field = v; \
    } \
} while (0)

int at_parse(int argc, char **argv, struct at_args *a)
{
    static const char *const srcs[] = { "MIC", "LINE", "CD", "AUX", "MIX" };
    unsigned long v;
    unsigned i;
    memset(a, 0, sizeof(*a));
    a->rate = 44100;
    a->dev = AT_DEFAULT_DEV;
    if (argc == 1) {
        a->cmd = AT_LIST;
    } else if (argc == 2 && equal(argv[1], "/?")) {
        a->cmd = AT_HELP;
    } else if (argc == 2 && equal(argv[1], "LOG")) {
        a->cmd = AT_LOG;
    } else if (argc <= 5 && equal(argv[1], "TONE")) {
        a->cmd = AT_TONE;
        a->hz = 440;
        a->secs = 2;
        ARG(2, 1, 65535UL, hz);
        if (2UL * a->hz >= a->rate) return 0;
        ARG(3, 0, 255, dev);
        ARG(4, 1, 65535UL, secs);
    } else if (argc >= 3 && argc <= 4 && equal(argv[1], "PLAY")) {
        a->cmd = AT_PLAY;
        a->file = argv[2];
        ARG(3, 0, 255, dev);
    } else if (argc >= 3 && argc <= 6 && equal(argv[1], "REC")) {
        a->cmd = AT_REC;
        a->file = argv[2];
        a->secs = 5;
        ARG(3, 1, 65535UL, secs);
        ARG(4, 0, 255, dev);
        ARG(5, 1, 0xFFFFFFFFUL / 4, rate);
    } else if (argc <= 3 && equal(argv[1], "MIDI")) {
        a->cmd = AT_MIDI;
        a->dev = 255;
        ARG(2, 0, 255, dev);
    } else if (argc >= 3 && argc <= 5 && equal(argv[1], "MIDIIN")) {
        a->cmd = AT_MIDIIN;
        a->secs = 10;
        ARG(2, 0, 255, dev);
        ARG(3, 1, 65535UL, secs);
        if (argc == 5) {
            if (!equal(argv[4], "ECHO")) return 0;
            a->echo = 1;
        }
    } else if ((argc <= 3 || argc == 5) && equal(argv[1], "MIX")) {
        a->cmd = argc == 5 ? AT_SET : AT_MIX;
        ARG(2, 0, 255, dev);
        if (a->cmd == AT_SET) {
            if (equal(argv[3], "SRC")) {
                for (i = 0; i < 5 && !equal(argv[4], srcs[i]); i++)
                    ;
                if (i == 5) return 0;
                a->control = RDCU_MX_SRC;
                a->value = 1UL << i;
            } else if (equal(argv[3], "MUTE")) {
                if (!number(argv[4], 0, 1, &v)) return 0;
                a->control = RDCU_MX_MUTE;
                a->value = v;
            } else {
                for (i = 0; i < RDCU_MX_COUNT && !equal(argv[3], at_mxname[i]); i++)
                    ;
                if (i == RDCU_MX_COUNT || !number(argv[4], 0, 100, &v)) return 0;
                a->control = i;
                v = v * 65535UL / 100;
                a->value = v | (v << 16);
            }
        }
    } else {
        return 0;
    }
    if ((a->cmd == AT_REC || a->cmd == AT_TONE) &&
        a->rate > (0x7FFFFFFFUL - 44) / 4 / a->secs) return 0;
    return !a->file || *a->file;
}

unsigned long at_percent(unsigned v)
{
    return (v * 100UL + 32767) / 65535;
}

unsigned long at_midi(unsigned char a, unsigned char b, unsigned char c)
{
    return (unsigned long)a | ((unsigned long)b << 8) | ((unsigned long)c << 16);
}

int at_devcount(int status, unsigned long bytes, unsigned max, int *count)
{
    *count = 0;
    if (status == RDCU_E_NODEV) return 0;
    if (status) return status;
    if (bytes % RDCU_AUDDEV_BYTES || bytes / RDCU_AUDDEV_BYTES > max) return RDCU_E_IO;
    *count = (int)(bytes / RDCU_AUDDEV_BYTES);
    return 0;
}

unsigned at_offset(unsigned long cursor)
{
    return (unsigned)(cursor & (AT_RINGDATA - 1UL));
}

unsigned at_used(unsigned long wr, unsigned long rd)
{
    unsigned long used = (wr - rd) & 0xFFFFFFFFUL;
    return used > AT_RINGDATA ? AT_RINGDATA : (unsigned)used;
}

unsigned at_chunk(unsigned long left, unsigned avail, unsigned cap, unsigned align)
{
    unsigned n = avail < cap ? avail : cap;
    if (left < n) n = (unsigned)left;
    return n - n % align;
}

void at_directory(char *path)
{
    char *base = path;
    for (; *path; path++)
        if (*path == '\\' || *path == ':') base = path + 1;
    *base = '\0';
}

const char *at_wav_error(int status)
{
    static const char *const messages[] = {
        "WAV data length is not a whole number of frames", "not a RIFF WAV file",
        "WAV format chunk missing before data", "WAV data chunk missing", "malformed WAV format",
        "WAV format must be PCM", "WAV samples must be 8 or 16 bit",
        "WAV must have one or two channels", "cannot read WAV file"
    };
    return status <= 0 && status >= -8 ? messages[-status] : messages[8];
}
