/* rdcuini.c - RDCUSND.VOL read as INI text (design record 0035, section 5;
   roadmap question 834): one section for each device, its key in eight
   hexadecimal digits after the dot, and the keys of the table below.

   The parser is written new; no line of it is WINUSB's. It calls no C runtime
   and no operating system, so that the image, which links none, and the sound
   test program, which may, run the same code (record 0035, section 7). What a
   value out of range becomes (the nearer bound), what a key the parser does
   not know does (logged through the caller's function, and passed over) and
   what a line too long does (the same) are record 0035, section 5's.

   The form the parser reads, each line ended by a LF or a CRLF:
     - a blank line, and a line whose first character is ';' or '#' (a comment);
     - [RdcUsbMixer.XXXXXXXX], the eight digits hexadecimal and of either case,
       with spaces or tabs about the name; a section of any other form is
       logged and passed over;
     - Key=Value, the key and the value trimmed of spaces and tabs. A volume
       key takes two decimal numbers, the left and the right channel, 0 to
       65535, separated by a comma (one number sets both); a value out of range
       is the nearer bound. RdcUsbMixerMute takes 0 or 1. RdcUsbMixerSource
       takes MIC, LINE, CD, AUX, MIX or NONE. RdcUsbMixerName is read and
       passed over. The keys are matched in either case, as Windows reads an
       INI file's. A value that is not one of these is logged, and its key is
       passed over; the other keys are read.
   A section's records are made in the file's order, the oldest first; a second
   section of the same key takes the first one's record, and a seventeenth key
   replaces the oldest. */
#include "rdcuini.h"

/* the keys, one row each: scripts/check-settings.py reads these rows as the
   settings a driver reads (a fourth kind), each documented and listed */
enum {
    IK_NAME, IK_MASTER, IK_WAVE, IK_SYNTH, IK_INPUT, IK_CD, IK_LINE, IK_MUTE, IK_SOURCE,
    IK_COUNT
};

static const struct ini_key {
    const char *name;
    unsigned char id;
} rdcu_ini_keys[IK_COUNT] = {
    /* one key a row: scripts/check-settings.py reads the rows of this table */
    { "RdcUsbMixerName", IK_NAME },
    { "RdcUsbMixerMaster", IK_MASTER },
    { "RdcUsbMixerWave", IK_WAVE },
    { "RdcUsbMixerSynth", IK_SYNTH },
    { "RdcUsbMixerInput", IK_INPUT },
    { "RdcUsbMixerCd", IK_CD },
    { "RdcUsbMixerLine", IK_LINE },
    { "RdcUsbMixerMute", IK_MUTE },
    { "RdcUsbMixerSource", IK_SOURCE }
};

/* the volume keys' places in the record, WINUSB's MX_ order */
static const unsigned char ini_vol[IK_COUNT] = {
    0xFF, RDCU_MX_MASTER, RDCU_MX_WAVE, RDCU_MX_SYNTH, RDCU_MX_INPUT, RDCU_MX_CD, RDCU_MX_LINE, 0xFF, 0xFF
};

/* the words a source key takes, and WINUSB's AS_ values */
static const struct ini_src {
    const char *word;
    unsigned char as;
} rdcu_ini_src[6] = {
    { "NONE", RDCU_AS_NONE },
    { "MIC", RDCU_AS_MIC },
    { "LINE", RDCU_AS_LINE },
    { "CD", RDCU_AS_CD },
    { "AUX", RDCU_AS_AUX },
    { "MIX", RDCU_AS_MIX }
};

/* one line's parse: the records being made, and the section they are made in */
struct parse {
    struct rdcu_volrec *recs;
    int max, n;
    int cur;                            /* the section's record, -1 outside one */
    void (*log)(const char *line);
};

/* ---- no C runtime's helpers ---- */

static void zzero(void *d, unsigned long n)
{
    unsigned char *a = (unsigned char *)d;
    while (n--) *a++ = 0;
}

static int spacech(char c)
{
    return c == ' ' || c == '\t';
}

/* the text of n bytes trimmed of spaces and tabs, its start and length */
static void trim(const char **s, unsigned long *n)
{
    while (*n && spacech(**s)) {
        (*s)++;
        (*n)--;
    }
    while (*n && spacech((*s)[*n - 1])) (*n)--;
}

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

/* n bytes of a and the zero-terminated b equal, either case */
static int eqi(const char *a, unsigned long n, const char *b)
{
    unsigned long i;
    for (i = 0; i < n; i++)
        if (!b[i] || upper(a[i]) != upper(b[i])) return 0;
    return b[n] == 0;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* the caller's log, with the pieces joined into one line */
static void note(void (*log)(const char *line), const char *a, const char *b, unsigned long bn, const char *c)
{
    char m[256];
    unsigned long i = 0;
    if (log == 0) return;
    while (*a && i + 2 < sizeof(m)) m[i++] = *a++;
    while (bn-- && i + 2 < sizeof(m)) m[i++] = *b++;
    while (*c && i + 2 < sizeof(m)) m[i++] = *c++;
    m[i++] = '\n';
    m[i] = 0;
    log(m);
}

/* one decimal number, an optional sign included, held to at most hi: 0 where
   it is not a number, else 1 and *v; a negative number is 0, the nearer bound */
static int dec(const char *s, unsigned long n, unsigned long hi, unsigned long *v)
{
    unsigned long i = 0, val = 0, d;
    int neg = 0, digits = 0;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    for (; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
        digits = 1;
        d = (unsigned long)(s[i] - '0');
        /* the value held at hi as soon as a digit would pass it */
        if (val > hi / 10 || (val == hi / 10 && d > hi % 10)) val = hi;
        else val = val * 10 + d;
    }
    if (!digits) return 0;
    *v = neg ? 0 : val;
    return 1;
}

/* the two channels a volume key gives: left | right << 16, one number for both */
static int volume(const char *s, unsigned long n, unsigned long *pair)
{
    const char *l = s, *r, *comma = 0;
    unsigned long ln = n, rn, left, right, i;
    for (i = 0; i < n; i++)
        if (s[i] == ',') {
            if (comma) return 0;
            comma = s + i;
        }
    if (comma == 0) {
        trim(&l, &ln);
        if (!dec(l, ln, 0xFFFFUL, &left)) return 0;
        *pair = left | (left << 16);
        return 1;
    }
    ln = (unsigned long)(comma - s);
    trim(&l, &ln);
    r = comma + 1;
    rn = n - (unsigned long)(comma + 1 - s);
    trim(&r, &rn);
    if (!dec(l, ln, 0xFFFFUL, &left) || !dec(r, rn, 0xFFFFUL, &right)) return 0;
    *pair = left | (right << 16);
    return 1;
}

/* the record a section's key is, made where the file has not named it, the
   oldest replaced where the array is full */
static int rec_of(struct parse *p, unsigned long key)
{
    int i;
    for (i = 0; i < p->n; i++)
        if (p->recs[i].key == key) return i;
    if (p->max <= 0) return -1;
    if (p->n < p->max) i = p->n++;
    else {
        for (i = 1; i < p->n; i++) p->recs[i - 1] = p->recs[i];
        i = p->n - 1;
    }
    zzero(&p->recs[i], sizeof(p->recs[i]));
    p->recs[i].key = key;
    return i;
}

/* a section line: 1 with *key where it is one of this file's, 0 where it is no
   section line, -1 where it is a section line this file does not use */
static int section(const char *l, unsigned long n, unsigned long *key)
{
    const char *s;
    unsigned long m, i, k;
    int prefix = 0;
    trim(&l, &n);
    if (n == 0 || l[0] != '[') return 0;
    for (i = n; i > 1; i--)
        if (l[i - 1] == ']') break;
    if (i <= 1) return -1;                          /* no ']' */
    for (m = i; m < n; m++)
        if (!spacech(l[m])) return -1;              /* after the ']' */
    s = l + 1;
    m = i - 2;                                      /* between the brackets */
    trim(&s, &m);
    for (i = 0; i < sizeof(RDCU_INI_SECTION) - 1; i++)
        if (i >= m || upper(s[i]) != upper(RDCU_INI_SECTION[i])) return -1;
    prefix = (int)(sizeof(RDCU_INI_SECTION) - 1);
    if (m != (unsigned long)prefix + 8) return -1;
    *key = 0;
    for (i = 0; i < 8; i++) {
        k = (unsigned long)hexval(s[prefix + (int)i]);
        if (k > 15) return -1;
        *key = (*key << 4) | k;
    }
    return 1;
}

/* a key=value line, within the section p->cur */
static void keyline(struct parse *p, const char *l, unsigned long n)
{
    const char *key = l, *val;
    unsigned long kn = n, vn, i, v;
    unsigned long *volp = 0;
    int k;
    for (i = 0; i < n; i++)
        if (l[i] == '=') break;
    if (i == n) {
        trim(&key, &kn);
        note(p->log, "RDCUSND.VOL: no '=' in a line, passed over: ", key, kn > RDCU_INI_KEYMAX ? RDCU_INI_KEYMAX : kn, "");
        return;
    }
    kn = i;
    val = l + i + 1;
    vn = n - i - 1;
    trim(&key, &kn);
    trim(&val, &vn);
    if (kn == 0) {
        note(p->log, "RDCUSND.VOL: a line with no key, passed over", "", 0, "");
        return;
    }
    if (p->cur < 0) {
        note(p->log, "RDCUSND.VOL: key '", key, kn > RDCU_INI_KEYMAX ? RDCU_INI_KEYMAX : kn,
             "' outside a section, passed over");
        return;
    }
    if (kn > RDCU_INI_KEYMAX || vn > RDCU_INI_VALMAX) {
        note(p->log, "RDCUSND.VOL: line too long, passed over: ", key, kn > RDCU_INI_KEYMAX ? RDCU_INI_KEYMAX : kn, "");
        return;
    }
    for (k = 0; k < IK_COUNT; k++)
        if (eqi(key, kn, rdcu_ini_keys[k].name)) break;
    if (k == IK_COUNT) {
        note(p->log, "RDCUSND.VOL: unknown key '", key, kn, "', passed over");
        return;
    }
    volp = rdcu_ini_keys[k].id >= IK_MASTER && rdcu_ini_keys[k].id <= IK_LINE ?
           &p->recs[p->cur].vol[ini_vol[rdcu_ini_keys[k].id]] : 0;
    switch (rdcu_ini_keys[k].id) {
    case IK_NAME:
        return;                                 /* for a reader, not used */
    case IK_MUTE:
        if (!dec(val, vn, 1, &v)) break;
        p->recs[p->cur].mute = (unsigned char)v;
        return;
    case IK_SOURCE:
        for (i = 0; i < 6; i++)
            if (eqi(val, vn, rdcu_ini_src[i].word)) {
                p->recs[p->cur].insrc = rdcu_ini_src[i].as;
                return;
            }
        break;
    default:
        if (volp != 0) {
            if (!volume(val, vn, &v)) break;
            *volp = v;
            return;
        }
        break;
    }
    note(p->log, "RDCUSND.VOL: value of '", key, kn, "' not read, the key passed over");
}

static void line(struct parse *p, const char *l, unsigned long n)
{
    const char *s = l;
    unsigned long m = n, key;
    int r;
    trim(&s, &m);
    if (m == 0) return;
    if (s[0] == ';' || s[0] == '#') return;
    if (s[0] == '[') {
        r = section(s, m, &key);
        if (r > 0) p->cur = rec_of(p, key);
        else {
            note(p->log, "RDCUSND.VOL: a section this file does not use, passed over: ", s,
                 m > RDCU_INI_KEYMAX ? RDCU_INI_KEYMAX : m, "");
            p->cur = -1;
        }
        return;
    }
    keyline(p, s, m);
}

int rdcu_ini_parse(const char *text, unsigned long len, struct rdcu_volrec *recs, int max,
                   void (*log)(const char *line))
{
    struct parse p;
    const char *s = text;
    unsigned long left = len;
    if (text == 0 || recs == 0 || max < 0) return 0;
    if (max > RDCU_INI_MAXREC) max = RDCU_INI_MAXREC;
    p.recs = recs;
    p.max = max;
    p.n = 0;
    p.cur = -1;
    p.log = log;
    while (left) {
        unsigned long n = 0, m;
        while (n < left && s[n] != '\n') n++;
        m = n;
        if (m && s[m - 1] == '\r') m--;
        line(&p, s, m);
        if (n < left) {
            s += n + 1;
            left -= n + 1;
        } else {
            s += n;
            left = 0;
        }
    }
    return p.n;
}

/* ---- the host's own state ---- */

static struct rdcu_volrec vol_recs[RDCU_INI_MAXREC];
static int vol_n;
static char vol_path[RDCU_VOLS_PATHMAX];
static void (*vol_log)(const char *line);

void rdcu_ini_logger(void (*log)(const char *line))
{
    vol_log = log;
}

void rdcu_ini_reset(void)
{
    vol_n = 0;
    vol_path[0] = 0;
    zzero(vol_recs, sizeof(vol_recs));
}

int rdcu_ini_read(const char *text, unsigned long len, const char *path)
{
    rdcu_ini_reset();
    if (path != 0) {
        unsigned long i;
        for (i = 0; i + 1 < RDCU_VOLS_PATHMAX && path[i]; i++) vol_path[i] = path[i];
        vol_path[i] = 0;
    }
    if (text == 0 || len == 0) return 0;
    vol_n = rdcu_ini_parse(text, len, vol_recs, RDCU_INI_MAXREC, vol_log);
    return vol_n;
}

int rdcu_ini_count(void)
{
    return vol_n;
}

int rdcu_ini_get(struct rdcu_volrec *out, int max)
{
    int i, n = vol_n;
    if (out == 0 || max <= 0) return 0;
    if (n > max) n = max;
    for (i = 0; i < n; i++) out[i] = vol_recs[i];
    return n;
}

int rdcu_ini_set(const struct rdcu_volrec *in, int n)
{
    int i;
    if (in == 0 || n < 0) return 0;
    if (n > RDCU_INI_MAXREC) n = RDCU_INI_MAXREC;
    vol_n = n;
    for (i = 0; i < n; i++) vol_recs[i] = in[i];
    return n;
}

int rdcu_ini_find(unsigned long key, struct rdcu_volrec *out)
{
    int i;
    for (i = 0; i < vol_n; i++)
        if (vol_recs[i].key == key) {
            if (out != 0) *out = vol_recs[i];
            return 1;
        }
    return 0;
}

const char *rdcu_ini_keyname(unsigned i)
{
    return i < (unsigned)IK_COUNT ? rdcu_ini_keys[i].name : 0;
}

unsigned long rdcu_ini_path(char *out, unsigned long max)
{
    unsigned long i;
    if (out == 0 || max == 0) return 0;
    for (i = 0; i + 1 < max && vol_path[i]; i++) out[i] = vol_path[i];
    out[i] = 0;
    return i + 1;
}

/* WINUSB's crc32: the reflected CRC-32, the seed taken as the running value; its
   u32 is the 32 bits the device's key is, whatever the width of a long here */
unsigned long rdcu_ini_crc(unsigned long crc, const unsigned char *p, unsigned n)
{
    unsigned long c = (~crc) & 0xFFFFFFFFUL;
    int i;
    while (n--) {
        c ^= (unsigned long)*p++;
        for (i = 0; i < 8; i++)
            c = (c & 1UL) ? (0xEDB88320UL ^ (c >> 1)) : (c >> 1);
    }
    return (~c) & 0xFFFFFFFFUL;
}

void rdcu_ini_store(const struct rdcu_volrec *rec)
{
    int i;
    for (i = 0; i < vol_n; i++)
        if (vol_recs[i].key == rec->key) break;
    if (i == RDCU_INI_MAXREC) {
        for (i = 1; i < vol_n; i++) vol_recs[i - 1] = vol_recs[i];
        i = --vol_n;
    }
    vol_recs[i] = *rec;
    if (i == vol_n) vol_n++;
}
