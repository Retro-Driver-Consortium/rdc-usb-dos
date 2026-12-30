/*
 * rdcupkg.c - the download's release set and the other rdc packages, as Setup reads them
 * (design record 0048, sections 10.4 and 10.5). Written new in rdc-usb-dos. No DOS call;
 * the files are read through stdio in pieces, since an enhanced mode image is larger than
 * a 16-bit program would hold at once.
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "rdcupkg.h"
#ifdef RDC_SCREENS
/* With the full screens the output is shown on them (rdcscr.h). */
#include "rdcscr.h"
#define printf scr_printf
#define fprintf scr_fprintf
#define vprintf scr_vprintf
#endif
#ifdef RDCU_WINSETUP
/* In SETUP.EXE (design record 0053, section 11) what is printed is kept for the window. */
#include "rdcuwrun.h"
#define printf w_printf
#define fprintf w_fprintf
#define vprintf w_vprintf
#endif

unsigned long pkg_crc(unsigned long c, const void *p, unsigned n)
{
    const unsigned char *b = (const unsigned char *)p;
    int k;
    while (n--) {
        c ^= *b++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1)));
    }
    return c;
}

/* a decimal number of digits only, no leading zero but "0" itself, at most 10 digits;
   *p moved past it: 0, or -1 */
static int dec(const char **p, const char *end, unsigned long *v)
{
    const char *s = *p;
    unsigned long n = 0;
    int k = 0;
    if (s >= end || !isdigit((unsigned char)*s) || (*s == '0' && s + 1 < end && isdigit((unsigned char)s[1])))
        return -1;
    while (s < end && isdigit((unsigned char)*s)) {
        if (++k > 10 || n > (0xFFFFFFFFUL - (unsigned long)(*s - '0')) / 10)
            return -1;
        n = n * 10 + (unsigned long)(*s++ - '0');
    }
    *v = n;
    *p = s;
    return 0;
}

/* eight upper-case hex digits: 0, or -1 */
static int hex8(const char **p, const char *end, unsigned long *v)
{
    const char *s = *p;
    unsigned long n = 0;
    int k;
    if (end - s < 8)
        return -1;
    for (k = 0; k < 8; k++, s++) {
        if (*s >= '0' && *s <= '9')
            n = (n << 4) | (unsigned long)(*s - '0');
        else if (*s >= 'A' && *s <= 'F')
            n = (n << 4) | (unsigned long)(*s - 'A' + 10);
        else
            return -1;
    }
    *v = n;
    *p = s;
    return 0;
}

/* an 8.3 upper-case name of letters, digits, '-' and '_' */
static int name83(const char **p, const char *end, char *out)
{
    const char *s = *p;
    int base = 0, ext = -1, n = 0;
    while (s < end && *s != ' ' && *s != '\r') {
        char c = *s++;
        if (c == '.') {
            if (ext >= 0 || base == 0)
                return -1;
            ext = 0;
        } else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            if (ext >= 0) {
                if (++ext > 3)
                    return -1;
            } else if (++base > 8)
                return -1;
        } else
            return -1;
        out[n++] = c;
    }
    if (base == 0 || ext == 0)
        return -1;
    out[n] = 0;
    *p = s;
    return 0;
}

static int lit(const char **p, const char *end, const char *s)
{
    size_t n = strlen(s);
    if ((size_t)(end - *p) < n || memcmp(*p, s, n))
        return -1;
    *p += n;
    return 0;
}

int dist_parse(const char *buf, unsigned long len, struct dist *d)
{
    const char *p, *end, *v;
    unsigned long count, crc, want;
    int n = 0, i;

    memset(d, 0, sizeof(*d));
    /* the list of at most DIST_MAX short lines: far below one 16-bit segment, so that no
       pointer below is formed past the end of the caller's buffer's segment */
    if (len == 0 || len > DIST_BYTES)
        return -1;
    p = buf;
    end = buf + (unsigned)len;
    if (lit(&p, end, "RDCUDIST 1 "))
        goto bad;
    v = p;
    while (p < end && *p != '\r')
        p++;
    if (p - v < 7 || p - v >= (long)sizeof(d->version) || lit(&p, end, "\r\n"))
        goto bad;
    {
        /* four decimal numbers with a dot between each, as RDCU_PKG_VERSION is written */
        const char *q = v, *qe = p - 2;
        unsigned long part;
        for (i = 0; i < 4; i++) {
            if (dec(&q, qe, &part) || part > 65535UL || (i < 3 && lit(&q, qe, ".")))
                goto bad;
        }
        if (q != qe)
            goto bad;
    }
    memcpy(d->version, v, p - 2 - v);
    d->version[p - 2 - v] = 0;
    for (;;) {
        struct dist_entry *e;
        const char *line = p;
        if (!lit(&p, end, "END ")) {
            crc = pkg_crc(0xFFFFFFFFUL, buf, (unsigned)(line - buf)) ^ 0xFFFFFFFFUL;
            if (dec(&p, end, &count) || lit(&p, end, " ") ||
                hex8(&p, end, &want) || lit(&p, end, "\r\n") || p != end)
                goto bad;
            if (count != (unsigned long)n || crc != want || n == 0)
                goto bad;
            d->n = n;
            return 0;
        }
        if (n >= DIST_MAX)
            goto bad;
        e = &d->e[n];
        if (!lit(&p, end, "DOS "))
            e->folder = DIST_DOS;
        else if (!lit(&p, end, "MANUALS "))
            e->folder = DIST_MAN;
        else if (!lit(&p, end, "WIN1-3 "))
            e->folder = DIST_WIN13;
        else
            goto bad;
        if (name83(&p, end, e->name) || lit(&p, end, " ") || dec(&p, end, &e->size) ||
            lit(&p, end, " ") || hex8(&p, end, &e->crc) || lit(&p, end, "\r\n"))
            goto bad;
        if (n > 0) {
            const struct dist_entry *q = &d->e[n - 1];
            /* sorted by folder (DOS, MANUALS, WIN1-3), then by name: a repeat or a disorder
               is refused. The folders' letters sort as their names do */
            if (q->folder > e->folder ||
                (q->folder == e->folder && strcmp(q->name, e->name) >= 0))
                goto bad;
        }
        n++;
    }
bad:
    memset(d, 0, sizeof(*d));
    return -1;
}

const struct dist_entry *dist_find(const struct dist *d, char folder, const char *name)
{
    int i;
    for (i = 0; i < d->n; i++)
        if (d->e[i].folder == folder && !stricmp(d->e[i].name, name))
            return &d->e[i];
    return NULL;
}

int dist_file_matches(FILE *f, const struct dist_entry *e)
{
    static unsigned char b[1024];
    unsigned long c = 0xFFFFFFFFUL, size = 0;
    size_t n;
    if (fseek(f, 0, SEEK_SET))
        return -1;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) {
        c = pkg_crc(c, b, (unsigned)n);
        size += n;
    }
    if (ferror(f))
        return -1;
    return size == e->size && (c ^ 0xFFFFFFFFUL) == e->crc ? 0 : 1;
}

/* the number of times pat (m bytes, m < 128) occurs in f, overlaps included, counting at
   most to 2; where at is given, the offset just past the first occurrence. -1 unreadable */
static int occurs(FILE *f, const unsigned char *pat, int m, long *at)
{
    static unsigned char b[1024 + 128];
    long base = 0;
    size_t keep = 0, n, i;
    int count = 0;
    if (fseek(f, 0, SEEK_SET))
        return -1;
    while ((n = fread(b + keep, 1, 1024, f)) > 0) {
        n += keep;
        for (i = 0; i + (size_t)m <= n; i++)
            if (b[i] == pat[0] && !memcmp(b + i, pat, m)) {
                if (count == 0 && at)
                    *at = base + (long)i + m;
                if (++count > 1)
                    return count;
            }
        keep = n < (size_t)m - 1 ? n : (size_t)m - 1;
        memmove(b, b + n - keep, keep);
        base += (long)(n - keep);
    }
    return ferror(f) ? -1 : count;
}

int pkg_shell_identity(FILE *f, unsigned char id[PKG_ID_LEN])
{
    static const char stamp[] = "RDCU DOS identity";
    long at = 0;
    int r = occurs(f, (const unsigned char *)stamp, sizeof(stamp), &at);   /* with its NUL */
    if (r != 1 || fseek(f, at, SEEK_SET) || fread(id, 1, PKG_ID_LEN, f) != PKG_ID_LEN)
        return -1;
    return 0;
}

int pkg_image_matches(FILE *f, const unsigned char id[PKG_ID_LEN])
{
    unsigned char pins[44];
    int a, b;
    memcpy(pins, id + 4, 40);           /* the pins, then the contract */
    memcpy(pins + 40, id, 4);
    a = occurs(f, id + 44, 32, NULL);
    if (a < 0)
        return -1;
    b = occurs(f, pins, 44, NULL);
    if (b < 0)
        return -1;
    return a == 1 && b == 1 ? 0 : 1;
}

static int rd32(FILE *f, long at, unsigned long *v)
{
    unsigned char b[4];
    if (fseek(f, at, SEEK_SET) || fread(b, 1, 4, f) != 4)
        return -1;
    *v = b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) | ((unsigned long)b[3] << 24);
    return 0;
}

int pkg_image_module(FILE *f, char *out, int max)
{
    unsigned char sig[4];
    unsigned long le, names;
    int n, i;
    if (fseek(f, 0, SEEK_SET) || fread(sig, 1, 2, f) != 2 || sig[0] != 'M' || sig[1] != 'Z')
        return -1;
    if (rd32(f, 0x3CL, &le) || le > 0x7FFFFFFFUL || fseek(f, (long)le, SEEK_SET) ||
        fread(sig, 1, 4, f) != 4 || memcmp(sig, "LE\0\0", 4))
        return -1;
    if (rd32(f, (long)le + 0x58L, &names) || names > 0x7FFFFFFFUL - le ||
        fseek(f, (long)(le + names), SEEK_SET) || (n = fgetc(f)) == EOF || n == 0 || n >= max)
        return -1;
    if (fread(out, 1, (size_t)n, f) != (size_t)n)
        return -1;
    out[n] = 0;
    for (i = n - 1; i >= 0 && out[i] == ' '; i--)
        out[i] = 0;
    /* every byte of the name, up to its padding, printable: a NUL inside is refused */
    for (n = i + 1, i = 0; i < n; i++)
        if ((unsigned char)out[i] < 0x21 || (unsigned char)out[i] > 0x7E)
            return -1;
    return n ? 0 : -1;
}

/* the next line of text into line (CR LF or LF ended, the end not kept): 1, 0 at the end */
static int next_line(const char **p, char *line, int max)
{
    const char *s = *p;
    int n = 0;
    if (!*s)
        return 0;
    while (*s && *s != '\n') {
        if (n < max - 1)
            line[n++] = *s;
        s++;
    }
    if (*s == '\n')
        s++;
    if (n && line[n - 1] == '\r')
        n--;
    line[n] = 0;
    *p = s;
    return 1;
}

static const char *after_key(const char *line, const char *key)
{
    size_t n = strlen(key);
    while (*line == ' ' || *line == '\t')
        line++;
    if (strnicmp(line, key, n))
        return NULL;
    line += n;
    while (*line == ' ' || *line == '\t')
        line++;
    if (*line != '=')
        return NULL;
    line++;
    while (*line == ' ' || *line == '\t')
        line++;
    return line;
}

static const char *leaf(const char *path)
{
    const char *s = path, *r = path;
    for (; *s; s++)
        if (*s == '\\' || *s == '/' || *s == ':')
            r = s + 1;
    return r;
}

int pkg_rdchown_claims(const char *text, const char *file, char *version, int max)
{
    char line[256], ver[64];
    const char *p = text, *v;
    int in = 0, owner = 0, path = 0;

    ver[0] = 0;
    for (;;) {
        int more = next_line(&p, line, sizeof(line));
        if (!more || line[0] == '[') {
            if (in && owner && path) {
                strncpy(version, ver, max - 1);
                version[max - 1] = 0;
                return 1;
            }
            if (!more)
                return 0;
            in = 1;
            owner = path = 0;
            ver[0] = 0;
            continue;
        }
        if (!in)
            continue;
        if ((v = after_key(line, "Owner")) != NULL)
            owner = !stricmp(v, "rdchid");
        else if ((v = after_key(line, "Path")) != NULL)
            path = !stricmp(leaf(v), file);
        else if ((v = after_key(line, "Version")) != NULL) {
            strncpy(ver, v, sizeof(ver) - 1);
            ver[sizeof(ver) - 1] = 0;
        }
    }
}

int pkg_platown_lists(const char *text, int kind, const char *windir)
{
    char line[256], *by;
    const char *p = text;
    size_t n = strlen(windir);
    while (n > 3 && (windir[n - 1] == '\\' || windir[n - 1] == '/'))
        n--;
    while (next_line(&p, line, sizeof(line))) {
        if (line[0] != (char)('0' + kind) || line[1] != ' ')
            continue;
        by = strrchr(line + 2, ' ');
        if (by && !strncmp(by, " by=", 4))
            *by = 0;
        if (strlen(line + 2) == n && !strnicmp(line + 2, windir, n))
            return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- section 10.4: the selector */

/* the next switch word of opts at *p, up to a ';': its length (0 at the end), *w its start */
static int sw_next(const char **p, const char **w)
{
    const char *s = *p;
    int n;
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s || *s == ';')
        return 0;
    n = 1 + (int)strcspn(s + 1, " /\t\r\n;");
    *w = s;
    *p = s + n;
    return n;
}

/* whether the word of n bytes is the switch key (with its ':' where it takes a value; exact
   where it takes none) */
static int sw_is(const char *w, int n, const char *key)
{
    int k = (int)strlen(key);
    if ((*w != '/' && *w != '-') || n < k + 1 || strnicmp(w + 1, key, k))
        return 0;
    return key[k - 1] == ':' || n == k + 1;
}

int pkg_vxd_words(const char *opts, char *sel, int max, int *on)
{
    const char *p = opts, *w;
    int n, count = 0, used = 0;
    if (sel)
        sel[0] = 0;
    if (on)
        *on = 0;
    while ((n = sw_next(&p, &w)) > 0) {
        if (!sw_is(w, n, "WINVXD:"))
            continue;
        if (on && !(n == 9 && w[8] == '0'))
            *on = 1;
        if (sel) {
            if (used + n + 2 > max)
                return -1;
            sel[used++] = ' ';
            memcpy(sel + used, w, n);
            used += n;
            sel[used] = 0;
        }
        count++;
    }
    return count;
}

int pkg_has_switch(const char *opts, const char *name)
{
    const char *p = opts, *w;
    int n;

    while ((n = sw_next(&p, &w)) > 0)
        if (sw_is(w, n, name))
            return 1;
    return 0;
}

void pkg_vxd_strip(char *opts)
{
    char *out = opts;
    const char *p = opts, *before, *w;
    int n;
    for (;;) {
        before = p;
        n = sw_next(&p, &w);
        if (!n) {
            memmove(out, before, strlen(before) + 1);
            return;
        }
        if (sw_is(w, n, "WINVXD:"))
            continue;
        memmove(out, before, (size_t)(p - before));
        out += p - before;
    }
}

/* ---------------------------------------------------------------- section 10.4: the sources */

/* dir and name joined, with the separator dir uses (a slash only where it has no backslash,
   as on the build host): 0 where it does not fit */
static int pjoin(char *out, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    if (n + strlen(name) + 2 > PKG_PATH)
        return 0;
    strcpy(out, dir);
    if (n && out[n - 1] != '\\' && out[n - 1] != '/' && out[n - 1] != ':')
        strcat(out, strchr(dir, '/') && !strchr(dir, '\\') ? "/" : "\\");
    strcat(out, name);
    return 1;
}

static int there(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

int pkg_image(const char *name)
{
    return !stricmp(name, PKG_IMG_ENH) || !stricmp(name, PKG_IMG_W30) ||
           !stricmp(name, PKG_IMG_ENHB) || !stricmp(name, PKG_IMG_W30B) ||
           (PKG_HAS_BT && !stricmp(name, PKG_BT_VXD));
}

#ifndef RDCU_GATE_ENH
#define RDCU_GATE_ENH 0
#endif
#ifndef RDCU_GATE_W30
#define RDCU_GATE_W30 0
#endif
int pkg_gate_31 = RDCU_GATE_ENH, pkg_gate_30 = RDCU_GATE_W30;
#ifdef RDCU_GATE_TRIAL
/* a build for guest trials with the gate forced: the release check refuses it by these words */
const char pkg_gate_mark[] = "RDCU TRIAL GATE";
#endif

int pkg_admitted(const char *name)
{
    if (!stricmp(name, PKG_BT_VXD))
        return pkg_gate_31 || pkg_gate_30;
    return !stricmp(name, PKG_IMG_ENH) || !stricmp(name, PKG_IMG_ENHB) ? pkg_gate_31 :
           !stricmp(name, PKG_IMG_W30) || !stricmp(name, PKG_IMG_W30B) ? pkg_gate_30 : 1;
}

int pkg_copied(const char *name, const char *src, const char *img, const char *dir)
{
    if (pkg_image(name))
        return pkg_admitted(name) && img[0] && stricmp(img, dir);
    return stricmp(src, dir) != 0;
}

/* the two plain images, then the two with the bridge, which carry the same module names */
#define IMAGES 4
static const char *image_name(int i)
{
    return i == 0 ? PKG_IMG_ENH : i == 1 ? PKG_IMG_W30 : i == 2 ? PKG_IMG_ENHB : PKG_IMG_W30B;
}
static const char *const modules[2] = { "RDCUENH", "RDCUW30" };

/* the download's sibling folder WIN1-3 beside src's own folder: 0, or -1 where src is a root */
static int sibling(char *out, const char *src)
{
    char d[PKG_PATH];
    size_t n = strlen(src);
    if (n >= sizeof(d))
        return -1;
    strcpy(d, src);
    while (n > 0 && (d[n - 1] == '\\' || d[n - 1] == '/'))
        d[--n] = 0;
    while (n > 0 && d[n - 1] != '\\' && d[n - 1] != '/' && d[n - 1] != ':')
        n--;
    if (n == 0 || d[n - 1] == ':' || !d[n])
        return -1;
    d[n] = 0;
    return pjoin(out, d, "WIN1-3") ? 0 : -1;
}

static const char *const manuals[PKG_MANUALS] = {
    "INDEX.TXT", "INSTALL.TXT", "SWITCHES.TXT", "DOS.TXT", "BOOT.TXT", "WINDOWS.TXT",
    "SOUND.TXT", "CAMERA.TXT", "SERIAL.TXT", "DOCKS.TXT", "LIMITS.TXT"
};

const char *pkg_manual(int i)
{
    return manuals[i];
}

/* the folder name beside src's own folder: 0, or -1 where src is a root */
static int beside(char *out, const char *src, const char *name)
{
    char d[PKG_PATH];
    size_t n = strlen(src);
    if (n >= sizeof(d))
        return -1;
    strcpy(d, src);
    while (n > 0 && (d[n - 1] == '\\' || d[n - 1] == '/'))
        d[--n] = 0;
    while (n > 0 && d[n - 1] != '\\' && d[n - 1] != '/' && d[n - 1] != ':')
        n--;
    if (n == 0 || d[n - 1] == ':' || !d[n])
        return -1;
    d[n] = 0;
    return pjoin(out, d, name) ? 0 : -1;
}

void pkg_manuals_dir(char *out, const char *src)
{
    char path[PKG_PATH];

    if (!beside(out, src, PKG_MANDIR) && pjoin(path, out, manuals[0]) && there(path))
        return;
    if (pjoin(out, src, PKG_MANDIR) && pjoin(path, out, manuals[0]) && there(path))
        return;
    out[0] = 0;
}

/* a file of the download held to its entry: 0 as listed, else said under the heading */
static int listed(FILE *out, int *said, const char *path, const struct dist_entry *e)
{
    FILE *f;
    int r;
    const char *why = "is not in RDCUDIST.TXT";
    if (e) {
        f = fopen(path, "rb");
        if (!f) {
            why = "is missing";
        } else {
            r = dist_file_matches(f, e);
            fclose(f);
            if (!r)
                return 0;
            why = r < 0 ? "cannot be read" : "differs from RDCUDIST.TXT";
        }
    }
    if (!*said)
        fprintf(out, "The download's files are not as its RDCUDIST.TXT lists them:\n");
    *said = 1;
    fprintf(out, "  %s %s\n", path, why);
    return 1;
}

/* the settings file in Setup's own folder where that is an installation too, as its state file
   says: Setup or the user has edited it since, and it is not the download's any more */
static int own_settings(const char *src, const char *name)
{
    char path[PKG_PATH];

    return !stricmp(name, "RDCUSBD.INI") && pjoin(path, src, name) && there(path) &&
           pjoin(path, src, "RDCUINS.INI") && there(path);
}

/* the download: its list read and its needed files held to it; 0, or 1 said */
static int dist_check(FILE *out, const char *src, const char *lpath, FILE *lf, int need, char *img)
{
    char path[PKG_PATH], win[PKG_PATH];
    char *buf = (char *)malloc((size_t)DIST_BYTES + 1);
    struct dist *d = (struct dist *)malloc(sizeof(struct dist));
    unsigned long n;
    int i, said = 0, bad = 1;
    if (!buf || !d)
        goto done;
    n = (unsigned long)fread(buf, 1, (size_t)DIST_BYTES + 1, lf);
    if (n > DIST_BYTES || dist_parse(buf, n, d)) {
        fprintf(out, "%s cannot be read.\n", lpath);
        said = 1;
        goto done;
    }
    bad = 0;
    for (i = 0; i < d->n; i++)
        if (d->e[i].folder == DIST_DOS && !own_settings(src, d->e[i].name))
            bad |= !pjoin(path, src, d->e[i].name) || listed(out, &said, path, &d->e[i]);
    /* the manual's pages, which may be left out: those that are there held to the list */
    pkg_manuals_dir(win, src);
    for (i = 0; win[0] && i < d->n; i++)
        if (d->e[i].folder == DIST_MAN && pjoin(path, win, d->e[i].name) && there(path))
            bad |= listed(out, &said, path, &d->e[i]);
    if (need && (PKG_HAS_ENH || PKG_HAS_W30)) {
        if (sibling(win, src))
            strcpy(win, "WIN1-3");
        for (i = 0, n = 0; i < 2; i++)
            n += image_name(i)[0] && pjoin(path, win, image_name(i)) && there(path);
        if (!n) {
            if (!said)
                fprintf(out, "The download's files are not as its RDCUDIST.TXT lists them:\n");
            fprintf(out, "  the folder %s is missing\n", win);
            said = 1;
            bad = 1;
        } else {
            for (i = 0; i < 2; i++) {
                if (!image_name(i)[0])
                    continue;
                pjoin(path, win, image_name(i));
                bad |= listed(out, &said, path, dist_find(d, DIST_WIN13, image_name(i)));
            }
            /* the bridge's files: held to the list where it names them or they are there */
            for (i = 2; i <= IMAGES && PKG_HAS_BT; i++) {
                const char *name = i < IMAGES ? image_name(i) : PKG_BT_VXD;
                if (name[0] && pjoin(path, win, name) && (dist_find(d, DIST_WIN13, name) || there(path)))
                    bad |= listed(out, &said, path, dist_find(d, DIST_WIN13, name));
            }
        }
        strcpy(img, bad ? "" : win);
    }
done:
    if (!buf || !d)
        fprintf(out, "Out of memory.\n");
    else if (said)
        fprintf(out, "Extract the whole archive again, with its folders, then run Setup again.\n");
    free(buf);
    free(d);
    return bad || !d || !buf;
}

/* an image held to the shell's identity and its own module name: 0, or 1 said */
static int img_check(FILE *out, int *said, const char *path, int k, const unsigned char *id)
{
    char m[16];
    const char *why = NULL;
    FILE *f = fopen(path, "rb");
    if (!f)
        why = "cannot be read";
    else if (pkg_image_module(f, m, sizeof(m)) || strcmp(m, modules[k & 1]))
        why = k & 1 ? "is not the Windows 3.0 image" : "is not the Windows 3.1 image";
    else if (!id || pkg_image_matches(f, id))
        why = "is not of the same build as " "RDCUDOS.SYS";
    if (f)
        fclose(f);
    if (!why)
        return 0;
    if (!*said)
        fprintf(out, "RDCUDOS.SYS and the enhanced mode images are not one set:\n");
    *said = 1;
    fprintf(out, "  %s %s\n", path, why);
    return 1;
}

int pkg_release(const char *src, const char *dir, int need, char *img, FILE *out)
{
    char path[PKG_PATH], had[PKG_PATH];
    unsigned char id[PKG_ID_LEN];
    int i, r = 0, said = 0, have_id = 0, checked = 0;
    FILE *f;

    img[0] = 0;
    for (i = 0; i < 2; i++)
        if (image_name(i)[0] && pjoin(path, dir, image_name(i)) && there(path))
            need |= 4;              /* the installation folder holds an image already */
#if !PKG_HAS_ENH && !PKG_HAS_W30
    if (need & PKG_NEED_SEL) {
        fprintf(out, "This Setup carries no enhanced mode driver, and a /WINVXD selector\n"
                     "is set: nothing changed.\n");
        return 1;
    }
#endif
    if (!pjoin(path, src, "RDCUDIST.TXT"))
        return 1;
    f = fopen(path, "rb");
    if (f) {
        r = dist_check(out, src, path, f, need, img);
        fclose(f);
        if (r)
            return 1;
    } else if (PKG_HAS_ENH || PKG_HAS_W30) {
        for (i = 0, checked = 0; i < 2; i++)
            checked += image_name(i)[0] && !(pjoin(path, src, image_name(i)) && there(path));
        if (!checked) {
            strcpy(img, src);
        } else if (need & PKG_NEED_SEL) {
            fprintf(out, "%s and %s are not in %s, and a /WINVXD selector\n"
                         "is set: nothing changed.\n", image_name(0), image_name(1), src);
            return 1;
        } else {
            fprintf(out, "  WARNING: %s and %s are not in %s: Windows in 386 enhanced\n"
                         "  mode will have no USB from this package.\n", image_name(0), image_name(1), src);
            r = PKG_WARNED;
        }
    }
    /* every image copied, or left in the installation folder, of the shell's build */
    if (!pjoin(path, src, "RDCUDOS.SYS"))
        return 1;
    for (i = 0, checked = 0; i < IMAGES; i++) {
        if (!image_name(i)[0])
            continue;
        if (!(img[0] ? pjoin(had, img, image_name(i)) : pjoin(had, dir, image_name(i)) && there(had)))
            continue;
        /* an image with the bridge the source does not bring: the one that stays in the
           installation folder, which the driver would name, is checked as the others are */
        if (i >= 2 && !there(had) && !(pjoin(had, dir, image_name(i)) && there(had)))
            continue;
        if (!checked++) {
            f = fopen(path, "rb");
            have_id = f && !pkg_shell_identity(f, id);
            if (f)
                fclose(f);
            if (!have_id) {
                fprintf(out, "RDCUDOS.SYS and the enhanced mode images are not one set:\n"
                             "  %s carries no package identity\n", path);
                said = 1;
            }
        }
        if (have_id && img_check(out, &said, had, i, id))
            r = 1;
    }
    if (said) {
        fprintf(out, "Use the files of one download or one build: nothing changed.\n");
        return 1;
    }
    return r;
}

/* ---------------------------------------------------------------- section 10.5 */

void pkg_other(FILE *out, int which, const char *owner)
{
    char ver[32];
    char *text;
    FILE *f;
    size_t n;

    ver[0] = 0;
    if (which == PKG_HID && owner[0] && (f = fopen(owner, "rb")) != NULL) {
        text = (char *)malloc(8193);
        n = text ? fread(text, 1, 8193, f) : 8193;
        if (n <= 8192) {
            text[n] = 0;
            if (pkg_rdchown_claims(text, "RDCHDRV.SYS", ver, sizeof(ver)) != 1)
                ver[0] = 0;
        }
        free(text);
        fclose(f);
    }
    fprintf(out, "  %s, %s%s\n", which == PKG_HID ? "rdc-winhid" : "rdc-platform-drivers",
            ver[0] ? "version " : "version unknown", ver);
}

/* ---------------------------------------------------------------- section 10.6 */

long pkg_core_xms(FILE *f)
{
    unsigned long end;
    /* an end below the base wraps past the bound */
    if (rd32(f, 12L, &end) || end - 0x80004000UL > 0x00FFFFFFUL)
        return -1;
    end -= 0x80004000UL;
    return (long)((end + 0x4000UL + 4095UL) / 4096UL * 4096UL);
}

unsigned pkg_resident(const char *opts, int f_noser, int f_irq, int f_win,
                      unsigned res_def, unsigned res_noser, unsigned res_irq)
{
    const char *p = opts, *w;
    int n, irq = 0, poll = 0;
    while ((n = sw_next(&p, &w)) > 0) {
        f_win |= sw_is(w, n, "WIN");
        irq |= *w == '/' && sw_is(w, n, "IRQ");     /* the driver's slash alone */
        poll |= sw_is(w, n, "POLL");
        f_noser |= sw_is(w, n, "NOSER");
    }
    /* the line's /POLL wins, then its /IRQ, then the file */
    f_irq = !poll && (irq || f_irq);
    if (f_win)
        return res_noser;
    if (f_irq)
        return res_irq;
    return f_noser ? res_noser : res_def;
}

unsigned long pkg_pool_default(int nosnd, int nocam, int notb, unsigned nxhci)
{
    if (!nosnd || !nocam)
        return PKG_POOL_DEF;
    if (!notb)
        nxhci++;
    return nxhci == 0 ? PKG_POOL_MIN : nxhci == 1 ? 2560UL : PKG_POOL_DEF;
}

unsigned long pkg_pool(const char *opts, int have, unsigned long file, unsigned long def)
{
    const char *p = opts, *w;
    unsigned long v = have ? file : def;
    int n, i;
    while ((n = sw_next(&p, &w)) > 0) {
        if (!sw_is(w, n, "POOL:") || n < 7 || n > 12)
            continue;
        for (i = 6; i < n && w[i] >= '0' && w[i] <= '9'; i++)
            ;
        if (i == n)
            v = strtoul(w + 6, NULL, 10);
    }
    return v < PKG_POOL_MIN ? PKG_POOL_MIN : v > PKG_POOL_MAX ? PKG_POOL_MAX : v;
}
