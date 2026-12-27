/* rdcusvol.c - the sound mixer's settings file RDCUSND.VOL (design record 0035,
   section 5; question 834): its text form written and read, the device's key
   and the finding of a record. No interface call and no file call is here; the
   programs do the calling, the writing is svl_write_file below through the
   operations the caller gives, and the host test (tests/wintools/mixtest.c)
   runs this file as it is. Written new in rdc-usb-dos; the fields and the key
   are WINUSB 1.4-pre's (its src/core.aeng.c vol_key and its src/core/winlib.c
   crc32). */
#include <string.h>
#include "rdcusvol.h"
#include "rdcuini.h"

/* the keys' names are the parser's table's (src/common/rdcuini.c), asked by their
   place in it: the name 0, the six volumes 1 to 6 in the order of RDCU_MX_*, the
   mute 7 and the source 8; scripts/check-settings.py refuses a name written here */
#define SVL_K_NAME      0
#define SVL_K_VOL       1
#define SVL_K_MUTE      7
#define SVL_K_SOURCE    8
#define svl_kname(i)    rdcu_ini_keyname(i)

/* ---- the device's key ---- */

unsigned long svl_key(unsigned short vid, unsigned short pid, const char *name)
{
    return rdcu_ini_crc(((unsigned long)vid << 16) | (unsigned long)pid,
                   (const unsigned char *)name, (unsigned)strlen(name));
}

int svl_find(const struct rdcu_volrec *recs, int n, unsigned long key)
{
    int i;
    for (i = 0; i < n; i++)
        if (recs[i].key == key) return i;
    return -1;
}

/* ---- the form written ---- */

struct aucout {
    char *p;
    unsigned size, pos;
    int over;
};

static void svl_putc(struct aucout *o, char c)
{
    if (o->pos + 1 >= o->size) {
        o->over = 1;
        return;
    }
    o->p[o->pos++] = c;
}

static void svl_puts(struct aucout *o, const char *s)
{
    while (*s && !o->over) svl_putc(o, *s++);
}

/* at most max characters, so that a name not zero-ended in its array stops there */
/* an informational text (a device's name) put whole on its own line: a control byte or
   a byte past ASCII becomes '?', so that no name can end its line, open a section of its
   own, or break the file's ASCII */
static void svl_putn(struct aucout *o, const char *s, unsigned max)
{
    unsigned k = 0;
    while (k < max && s[k] && !o->over) {
        unsigned char c = (unsigned char)s[k++];
        svl_putc(o, (char)(c < 0x20 || c >= 0x7F ? '?' : c));
    }
}

static void svl_putu(struct aucout *o, unsigned long v)
{
    char b[10];
    int i = 0;
    do {
        b[i++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v && i < 10);
    while (i > 0 && !o->over) svl_putc(o, b[--i]);
}

static void svl_putkey(struct aucout *o, unsigned long v)
{
    static const char hex[] = "0123456789ABCDEF";
    int i;
    for (i = 28; i >= 0 && !o->over; i -= 4)
        svl_putc(o, hex[(v >> i) & 0xF]);
}

static const char *svl_srcname(unsigned bits)
{
    if (bits & RDCU_AS_MIC) return "MIC";
    if (bits & RDCU_AS_LINE) return "LINE";
    if (bits & RDCU_AS_CD) return "CD";
    if (bits & RDCU_AS_AUX) return "AUX";
    if (bits & RDCU_AS_MIX) return "MIX";
    return "NONE";
}

static const char *svl_nameof(const struct svl_name *names, int nnames, unsigned long key)
{
    int i;
    if (!names) return "";
    for (i = 0; i < nnames; i++)
        if (names[i].key == key) return names[i].name;
    return "";
}

int svl_format(const struct rdcu_volrec *recs, int n, const struct svl_name *names, int nnames,
               char *out, unsigned size)
{
    struct aucout o;
    int i, j;
    if (!out || !size || n < 0 || n > SVL_MAX || (n && !recs)) return -1;
    out[0] = 0;
    o.p = out;
    o.size = size;
    o.pos = 0;
    o.over = 0;
    for (i = 0; i < n && !o.over; i++) {
        unsigned long l, r;
        svl_puts(&o, "[" RDCU_INI_SECTION);
        svl_putkey(&o, recs[i].key);
        svl_puts(&o, "]\r\n");
        svl_puts(&o, svl_kname(SVL_K_NAME));
        svl_puts(&o, "=");
        svl_putn(&o, svl_nameof(names, nnames, recs[i].key), SVL_NAMELEN - 1);
        svl_puts(&o, "\r\n");
        for (j = 0; j < RDCU_MX_COUNT; j++) {
            l = recs[i].vol[j] & 0xFFFFUL;
            r = (recs[i].vol[j] >> 16) & 0xFFFFUL;
            svl_puts(&o, svl_kname(SVL_K_VOL + j));
            svl_puts(&o, "=");
            svl_putu(&o, l);
            svl_puts(&o, ",");
            svl_putu(&o, r);
            svl_puts(&o, "\r\n");
        }
        svl_puts(&o, svl_kname(SVL_K_MUTE));
        svl_puts(&o, "=");
        svl_putu(&o, recs[i].mute ? 1UL : 0UL);
        svl_puts(&o, "\r\n");
        svl_puts(&o, svl_kname(SVL_K_SOURCE));
        svl_puts(&o, "=");
        svl_puts(&o, svl_srcname(recs[i].insrc));
        svl_puts(&o, "\r\n");
    }
    if (o.over) {
        out[0] = 0;
        return -1;
    }
    out[o.pos] = 0;
    return (int)o.pos;
}

/* ---- the form read ---- */

static unsigned svl_len(const char *s)
{
    unsigned n = 0;
    while (s[n]) n++;
    return n;
}

/* n characters of a and of the literal b equal, a letter's case apart (a is not
   zero-ended: it is a slice of the text) */
static int svl_ieq(const char *a, const char *b, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return 1;
}

/* the slice a[0..n) is the literal b, a letter's case apart */
static int svl_is(const char *a, unsigned n, const char *b)
{
    return n == svl_len(b) && svl_ieq(a, b, n);
}

/* a decimal number in a[0..n), 0 and its value in *v, or -1; a number past
   65535 taken as 65535, the nearer bound (record 0035, section 5) */
static int svl_dec(const char *a, unsigned n, unsigned long *v)
{
    unsigned long x = 0;
    unsigned i;
    if (!n) return -1;
    for (i = 0; i < n; i++) {
        if (a[i] < '0' || a[i] > '9') return -1;
        if (x <= 65535UL) x = x * 10 + (unsigned long)(a[i] - '0');
        if (x > 65535UL) x = 65535UL;
    }
    *v = x;
    return 0;
}

/* the section's key: one to eight hexadecimal digits */
static int svl_hex(const char *a, unsigned n, unsigned long *v)
{
    unsigned long x = 0;
    unsigned i, d;
    if (!n || n > 8) return -1;
    for (i = 0; i < n; i++) {
        char c = a[i];
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else return -1;
        x = (x << 4) | (unsigned long)d;
    }
    *v = x;
    return 0;
}

/* one decimal number (both channels) or two joined by a comma, spaces allowed
   about each (each kept to 65535 by svl_dec), as the driver's parser reads a
   volume; the volume left | right << 16 */
static int svl_volpair(const char *a, unsigned n, unsigned long *v)
{
    unsigned i = 0, s;
    unsigned long l, r;
    while (i < n && (a[i] == ' ' || a[i] == '\t')) i++;
    s = i;
    while (i < n && a[i] >= '0' && a[i] <= '9') i++;
    if (i == s || svl_dec(a + s, i - s, &l)) return -1;
    while (i < n && (a[i] == ' ' || a[i] == '\t')) i++;
    if (i == n) {
        *v = l | (l << 16);
        return 0;
    }
    if (a[i] != ',') return -1;
    i++;
    while (i < n && (a[i] == ' ' || a[i] == '\t')) i++;
    s = i;
    while (i < n && a[i] >= '0' && a[i] <= '9') i++;
    if (i == s || svl_dec(a + s, i - s, &r)) return -1;
    while (i < n && (a[i] == ' ' || a[i] == '\t')) i++;
    if (i != n) return -1;
    *v = l | (r << 16);
    return 0;
}

/* the record of key, made or found; a seventeenth replaces the oldest */
static int svl_slot(struct rdcu_volrec *recs, int *n, int max, unsigned long key)
{
    int i, k = svl_find(recs, *n, key);
    if (k >= 0) return k;
    if (max <= 0) return -1;
    if (*n < max) {
        k = (*n)++;
    } else {
        for (i = 1; i < *n; i++) recs[i - 1] = recs[i];
        k = *n - 1;
    }
    memset(&recs[k], 0, sizeof(recs[k]));
    recs[k].key = key;
    return k;
}

int svl_parse(const char *text, unsigned len, struct rdcu_volrec *recs, int max)
{
    static const char pre[] = RDCU_INI_SECTION;
    unsigned i = 0;
    int n = 0, cur = -1;
    if (!recs) max = 0;
    if (max > SVL_MAX) max = SVL_MAX;
    if (max < 0) max = 0;
    while (i < len) {
        unsigned a = i, b, e;
        while (i < len && text[i] != '\r' && text[i] != '\n') i++;
        b = i;
        while (i < len && (text[i] == '\r' || text[i] == '\n')) i++;
        while (a < b && (text[a] == ' ' || text[a] == '\t')) a++;
        while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t')) b--;
        if (a == b || text[a] == ';') continue;
        if (text[a] == '[') {
            unsigned s, t;
            e = a + 1;
            while (e < b && text[e] != ']') e++;
            cur = -1;
            if (e == b) continue;
            s = a + 1;
            t = e;
            while (s < t && (text[s] == ' ' || text[s] == '\t')) s++;
            while (t > s && (text[t - 1] == ' ' || text[t - 1] == '\t')) t--;
            if (t - s > sizeof(pre) - 1 && svl_ieq(text + s, pre, sizeof(pre) - 1)) {
                unsigned long key;
                if (!svl_hex(text + s + sizeof(pre) - 1, t - s - (sizeof(pre) - 1), &key))
                    cur = svl_slot(recs, &n, max, key);
            }
            continue;
        }
        /* key=value, in the section open */
        e = a;
        while (e < b && text[e] != '=') e++;
        if (e == b || cur < 0) continue;
        {
            unsigned ks = a, ke = e, vs = e + 1, ve = b;
            int j;
            while (ke > ks && (text[ke - 1] == ' ' || text[ke - 1] == '\t')) ke--;
            while (vs < ve && (text[vs] == ' ' || text[vs] == '\t')) vs++;
            while (ve > vs && (text[ve - 1] == ' ' || text[ve - 1] == '\t')) ve--;
            for (j = 0; j < RDCU_MX_COUNT; j++) {
                if (!svl_is(text + ks, ke - ks, svl_kname(SVL_K_VOL + j))) continue;
                {
                    unsigned long v;
                    if (!svl_volpair(text + vs, ve - vs, &v)) recs[cur].vol[j] = v;
                }
                break;
            }
            if (j < RDCU_MX_COUNT) continue;
            if (svl_is(text + ks, ke - ks, svl_kname(SVL_K_MUTE))) {
                unsigned long v;
                if (!svl_dec(text + vs, ve - vs, &v)) recs[cur].mute = (unsigned char)(v > 1 ? 1 : v);
            } else if (svl_is(text + ks, ke - ks, svl_kname(SVL_K_SOURCE))) {
                unsigned bits = 0;
                if (svl_is(text + vs, ve - vs, "MIC")) bits = RDCU_AS_MIC;
                else if (svl_is(text + vs, ve - vs, "LINE")) bits = RDCU_AS_LINE;
                else if (svl_is(text + vs, ve - vs, "CD")) bits = RDCU_AS_CD;
                else if (svl_is(text + vs, ve - vs, "AUX")) bits = RDCU_AS_AUX;
                else if (svl_is(text + vs, ve - vs, "MIX")) bits = RDCU_AS_MIX;
                else if (!svl_is(text + vs, ve - vs, "NONE")) continue;
                recs[cur].insrc = (unsigned char)bits;
            }
            /* the name key and a key not known: passed over */
        }
    }
    return n;
}

/* ---- the file written ---- */

/* the sibling name of path for the extension ext: the path's last four bytes, its
   extension, become a dot and ext, the same length, zero-ended into out (size
   bytes); empty where the path is shorter than its extension */
static void svl_side(char *out, unsigned size, const char *path, const char *ext)
{
    unsigned n = 0, i;
    while (path[n] && n + 1 < size) n++;
    if (n < 4) {
        out[0] = 0;
        return;
    }
    n -= 4;
    for (i = 0; i < n; i++) out[i] = path[i];
    out[i++] = '.';
    while (*ext && i + 1 < size) out[i++] = *ext++;
    out[i] = 0;
}

int svl_write_file(const struct svl_io *io, const char *path, const char *text, unsigned len)
{
    char tmp[128], bak[128];    /* the path's bound, record 0035, section 5 */
    void *f;
    int vol, moved;
    if (!io || !path || !*path || !io->open || !io->write || !io->close || !io->remove ||
        !io->rename || !io->exists) return -1;
    if (!text && len) return -1;
    if (!len) return 0;         /* nothing to write */
    svl_side(tmp, sizeof(tmp), path, "TMP");
    svl_side(bak, sizeof(bak), path, "BAK");
    if (!tmp[0] || !bak[0]) return -1;
    /* the new file first, so that a full disk or a failed close leaves the old file
       untouched */
    f = io->open(tmp);
    if (!f) return -1;
    if (io->write(text, 1UL, (unsigned long)len, f)) {
        io->close(f);
        io->remove(tmp);
        return -1;
    }
    if (io->close(f)) {
        io->remove(tmp);
        return -1;
    }
    /* a leftover backup from a save cut short. Which files are there is asked, never
       taken from a failed rename, which may be any error: where the file is confirmed
       gone the backup holds the last valid settings and is put back, and where that
       fails it stays; where the file is there the backup is stale and dropped, so
       that it does not block the put-aside below (a rename refuses an existing
       destination). Anything that cannot be told or done stops the save here, with
       the file and the backup as they were and only the new temporary dropped */
    vol = io->exists(path);
    if (vol < 0) goto give_up;
    switch (io->exists(bak)) {
    case 0:
        break;
    case 1:
        if (vol) {
            if (io->remove(bak) != 0 || io->exists(bak) != 0) goto give_up;
        } else {
            if (io->rename(bak, path) != 0 || io->exists(path) != 1) goto give_up;
            vol = 1;
        }
        break;
    default:
        goto give_up;
    }
    /* the old file put aside, then the new moved into its place; where the move
       fails, the old file is put back, and where even that fails it stays as the
       backup (the next save puts it back) and the new file stays as the temporary:
       neither is deleted */
    moved = 0;
    if (vol) {
        if (io->rename(path, bak) != 0) goto give_up;
        moved = 1;
    }
    if (io->rename(tmp, path) != 0) {
        if (moved && io->rename(bak, path) != 0) return -1;
        io->remove(tmp);
        return -1;
    }
    if (moved) io->remove(bak);         /* a failure leaves a stale backup the next save drops */
    return 0;
give_up:
    io->remove(tmp);
    return -1;
}
