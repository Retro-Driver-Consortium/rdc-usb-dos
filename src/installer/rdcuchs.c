/*
 * rdcuchs.c - the file of choices between SETUP.EXE and RDCUINS.EXE (rdcuchs.h; design record
 * 0053, section 3). chs_path_ok is from rdc-winhid's src/dos/win/win16com.c (w16_dos_path),
 * GPL-2.0-or-later; docs/legal-provenance.md names the commit.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuchs.h"
#include "rdcupkg.h"            /* pkg_crc */

int chs_path_ok(const char *p)
{
    int part = 0, ext = -1;

    if (strlen(p) >= PMAX - 16 ||
        !((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) || p[1] != ':' || p[2] != '\\')
        return 0;
    if (!p[3])
        return 1;
    for (p += 3; *p; p++) {
        if (*p == '\\') {
            if (!part || ext == 0)
                return 0;
            part = 0;
            ext = -1;
        } else if (*p == '.') {
            if (ext >= 0 || !part)
                return 0;
            ext = 0;
        } else if (*p <= ' ' || *p > '~' || strchr("\"*+,/:;<=>?[]|", *p)) {
            return 0;
        } else if (ext >= 0 ? ++ext > 3 : ++part > 8) {
            return 0;
        }
    }
    return part && ext != 0;
}

char chs_kind(const struct winst *w)
{
    return (char)(w->mme ? 'M' : w->wfw ? 'W' : w->se ? 'S' : '-');
}

int chs_same_kind(const struct winst *a, const struct winst *b)
{
    return a->ver == b->ver && chs_kind(a) == chs_kind(b);
}

int chs_std_for(const struct winst *w, int n)
{
    int i;

    for (i = 0; i < n; i++)
        if (w[i].ver >= WV_30 && !IS9X(&w[i]) && !w[i].wfw)
            return 1;
    return 0;
}

int chs_std_state(const struct winst *w, int n)
{
    return !n ? CHS_STD_NONE : chs_std_for(w, n) ? CHS_STD_OPEN : CHS_STD_ONLY386;
}

/* a version: four numbers of at most five digits */
static int ver_ok(const char *s)
{
    int part, d;

    for (part = 0; part < 4; part++) {
        for (d = 0; *s >= '0' && *s <= '9'; s++)
            d++;
        if (d < 1 || d > 5)
            return 0;
        if (part < 3 && *s++ != '.')
            return 0;
    }
    return *s == 0;
}

/* ALL, NONE, either with ,LAP, or parts of SER,SND,CAM,TB,XFER,BT,LAP with commas between
   them; or nothing */
static int parts_ok(const char *s)
{
    static const char *const word[] = { "SER", "SND", "CAM", "TB", "XFER", "BT", "LAP" };
    int i, n;

    if (!*s || !strcmp(s, "ALL") || !strcmp(s, "NONE") || !strcmp(s, "ALL,LAP") ||
        !strcmp(s, "NONE,LAP"))
        return 1;
    for (;;) {
        n = strcspn(s, ",");
        for (i = 0; i < 7 && (n != (int)strlen(word[i]) || strncmp(s, word[i], n)); i++)
            ;
        if (i == 7)
            return 0;
        if (!s[n])
            return 1;
        s += n + 1;
    }
}

static int ok(const struct choices *c)
{
    int i;

    if (!parts_ok(c->parts))
        return 0;

    if (!ver_ok(c->ver) || !chs_path_ok(c->source) || !chs_path_ok(c->dir) ||
        !c->dir[3] || strlen(c->dir) > CHS_DIR || !chs_path_ok(c->at) || c->n < 0 || c->n > MAXWIN)
        return 0;
    if (strcmp(c->inst, CHS_NONE) && strcmp(c->inst, CHS_OLD) && !ver_ok(c->inst))
        return 0;
    for (i = 0; i < c->n; i++)
        if (!chs_path_ok(c->win[i].dir))
            return 0;
    return 1;
}

unsigned chs_text(const struct choices *c, char *buf, unsigned max)
{
    unsigned n;
    int i;

    /* every value is at most PMAX long, so the head and each line fit in 512 bytes */
    if (!ok(c) || max < 1024)
        return 0;
    n = sprintf(buf, "RDCUSET 1 %s\r\nSource=%s\r\nFolder=%s\r\nInstalled=%s\r\nFound=%s\r\nReturn=%s\r\n"
                "Std=%d\r\nComm=%d\r\nWapi=%d\r\nDos=%d\r\n",
                c->ver, c->source, c->dir, c->inst, c->at, c->to_win ? "Windows" : "Prompt",
                !!c->std, !!c->comm, !!c->wapi, !!c->dos);
    if (c->parts[0])
        n += sprintf(buf + n, "Parts=%s\r\n", c->parts);
    if (c->snd30)
        n += sprintf(buf + n, "Sound30=1\r\n");
    if (c->ser[0])
        n += sprintf(buf + n, "Serial=%s\r\n", c->ser);
    for (i = 0; i < c->n; i++) {
        if (n + PMAX + 64 > max)
            return 0;
        n += sprintf(buf + n, "Windows=%04X%c %s\r\n", c->win[i].ver, chs_kind(&c->win[i]),
                     c->win[i].dir);
    }
    n += sprintf(buf + n, "END %d %08lX\r\n", c->n, ~pkg_crc(0xFFFFFFFFUL, buf, n) & 0xFFFFFFFFUL);
    return n;
}

/* the value of the next line, which begins with key: copied into out, or NULL */
static char *line(char *p, const char *key, char *out, int max)
{
    int n = strlen(key), k = 0;

    if (!p || strncmp(p, key, n))
        return NULL;
    for (p += n; *p && *p != '\r' && *p != '\n'; p++) {
        if (k >= max - 1)
            return NULL;
        out[k++] = *p;
    }
    out[k] = 0;
    return p[0] == '\r' && p[1] == '\n' ? p + 2 : NULL;
}

static char *flag(char *p, const char *key, int *v)
{
    char s[4];

    p = line(p, key, s, sizeof(s));
    if (!p || (strcmp(s, "0") && strcmp(s, "1")))
        return NULL;
    *v = s[0] == '1';
    return p;
}

int chs_parse(char *buf, unsigned len, struct choices *c)
{
    static const char hex[] = "0123456789ABCDEF";
    char s[PMAX + 6], *p = buf, *again, *q;     /* a Windows= value: six characters, then a dir */
    const char *h;
    struct winst *w;
    unsigned end;
    int i;

    memset(c, 0, sizeof(*c));
    if (!len || len > CHS_BYTES)
        return -1;
    buf[len] = 0;
    p = line(p, "RDCUSET 1 ", c->ver, sizeof(c->ver));
    p = line(p, "Source=", c->source, sizeof(c->source));
    p = line(p, "Folder=", c->dir, sizeof(c->dir));
    p = line(p, "Installed=", c->inst, sizeof(c->inst));
    p = line(p, "Found=", c->at, sizeof(c->at));
    p = line(p, "Return=", s, sizeof(s));
    if (!p || (strcmp(s, "Windows") && strcmp(s, "Prompt")))
        goto bad;
    c->to_win = s[0] == 'W';
    p = flag(p, "Std=", &c->std);
    p = flag(p, "Comm=", &c->comm);
    p = flag(p, "Wapi=", &c->wapi);
    p = flag(p, "Dos=", &c->dos);
    if (p && !strncmp(p, "Parts=", 6)) {
        p = line(p, "Parts=", c->parts, sizeof(c->parts));
        if (p && !c->parts[0])
            goto bad;
    }
    if (p && !strncmp(p, "Sound30=", 8))
        p = flag(p, "Sound30=", &c->snd30);
    if (p && !strncmp(p, "Serial=", 7)) {
        p = line(p, "Serial=", c->ser, sizeof(c->ser));
        if (p && !c->ser[0])
            goto bad;
    }
    while (p && !strncmp(p, "Windows=", 8)) {
        if (c->n == MAXWIN || (p = line(p, "Windows=", s, sizeof(s))) == NULL || strlen(s) < 7 ||
            s[5] != ' ')
            goto bad;
        w = &c->win[c->n];
        for (i = 0; i < 4; i++) {
            if ((h = strchr(hex, s[i])) == NULL)
                goto bad;
            w->ver = w->ver << 4 | (unsigned)(h - hex);
        }
        w->mme = s[4] == 'M';
        w->wfw = s[4] == 'W';
        w->se = s[4] == 'S';
        if (chs_kind(w) != s[4])
            goto bad;
        strcpy(w->dir, s + 6);
        c->n++;
    }
    if (!p || !ok(c))
        goto bad;
    /* the last line is the one this list and these bytes give, and nothing follows it */
    end = (unsigned)(p - buf);
    q = line(p, "END ", s, sizeof(s));
    if (!q || (unsigned)(q - buf) != len)
        goto bad;
    again = p + 4;
    sprintf(s, "%d %08lX\r\n", c->n, ~pkg_crc(0xFFFFFFFFUL, buf, end) & 0xFFFFFFFFUL);
    if (strcmp(again, s))
        goto bad;
    return 0;

bad:
    memset(c, 0, sizeof(*c));
    return -1;
}

int chs_ours(const char *head, unsigned n)
{
    return !n || (n >= 7 && !memcmp(head, "RDCUSET 1 ", n < 10 ? n : 10));
}

void chs_refusal(char *text, const char *p, int other)
{
    sprintf(text, other ? "%s is not a file of this Setup, so nothing was changed. Move or rename that "
            "file, then run Setup again." :
            "Setup cannot write %s, so nothing was changed. Check that the disk is not full "
            "and that the file is not read-only.", p);
}
