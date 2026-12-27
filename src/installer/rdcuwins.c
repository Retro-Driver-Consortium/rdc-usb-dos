/*
 * rdcuwins.c - the Windows installations the installer finds: the kind of each from a
 * directory's files and the version of its SYSTEM\USER.EXE, its name, the list of them
 * and the user's choice among them, with no DOS call (design record 0009, sections 4.7
 * and 4.8): built into RDCUINS.EXE and RDCUUNI.EXE beside rdcusetu.c, which reads the
 * files and does the scan, and into the host test (tests/installer/winstest.c). From
 * WINUSB 1.2's src/tools/winsetup.c (commit 931b07f), its lines placed by
 * scripts/arrival/dos-ranges.json.
 */
#include <string.h>
#include <stdlib.h>
#include "rdcuwins.h"

/* the kind of Windows whose files f names, 0 where there is none: WINUSB's win_probe,
   its file tests and the reading of SYSTEM\USER.EXE left to the caller */
int win_kind(const struct winfiles *f, struct winst *w)
{
    unsigned v = f->user_version;

    memset(w, 0, sizeof(*w));
    if (!f->win_ini)
        return 0;
    if (f->system_ini && f->win_com) {
        if (v == 0x0300) {
            w->ver = WV_30;
            w->mme = (char)f->mmsystem;
        } else if (v >= 0x030A && v < 0x0400) {
            w->ver = WV_31;
            w->wfw = (char)f->ifsmgr;
        } else if (v >= 0x0400 && v < 0x040A) {
            w->ver = WV_95;
        } else if (v >= 0x040A && v < 0x045A) {
            w->ver = WV_98;
            w->se = (char)(f->user_build >= 2222);
        } else if (v >= 0x045A && v < 0x0500) {
            w->ver = WV_ME;
        } else {
            return 0;
        }
    } else if (f->win200_bin) {
        w->ver = f->win386_exe ? WV_386 : WV_2X;
    } else if (f->win100_bin) {
        w->ver = WV_1X;
    } else {
        return 0;
    }
    return 1;
}

const char *win_name(const struct winst *w)
{
    switch (w->ver) {
    case WV_1X:  return "Windows 1.0x";
    case WV_2X:  return "Windows 2.x";
    case WV_386: return "Windows/386 2.x";
    case WV_30:  return w->mme ? "Windows 3.0 with Multimedia Extensions" : "Windows 3.0";
    case WV_31:  return w->wfw ? "Windows for Workgroups 3.11" : "Windows 3.1";
    case WV_95:  return "Windows 95";
    case WV_98:  return w->se ? "Windows 98 Second Edition" : "Windows 98";
    case WV_ME:  return "Windows ME";
    }
    return "Windows";
}

/* a character as the upper case it is compared in: DOS's names are ASCII (whatever the
   code page, the letters of a path are) */
static int up_char(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* 1 where two directory names are the same, in any case */
static int same_dir(const char *a, const char *b)
{
    while (*a && *b)
        if (up_char((unsigned char)*a++) != up_char((unsigned char)*b++))
            return 0;
    return *a == 0 && *b == 0;
}

int win_put(struct winst *l, int *n, const struct winst *w)
{
    int i;

    for (i = 0; i < *n; i++)
        if (same_dir(l[i].dir, w->dir))
            return 0;
    if (*n >= MAXWIN)
        return WIN_FULL;
    l[(*n)++] = *w;
    return 1;
}

int win_pick(const char *line, int n, unsigned char *take)
{
    char *p, *e;
    unsigned long k;
    int any = 0;

    memset(take, 0, MAXWIN);
    if (n < 0 || n > MAXWIN)
        return 0;
    for (p = (char *)line; *p; p++) {
        if (*p == ' ' || *p == ',' || *p == ';' || *p == '\t' || *p == '\r' || *p == '\n')
            continue;
        if (*p == 'a' || *p == 'A') {
            memset(take, 1, MAXWIN);
            any = 1;
        } else if (*p >= '0' && *p <= '9') {
            k = strtoul(p, &e, 10);
            p = e - 1;
            if (k == 0) {
                any = 1;
            } else if (k <= (unsigned)n) {
                take[k - 1] = 1;
                any = 1;
            } else {
                return 0;
            }
        } else {
            return 0;
        }
    }
    return any;
}

int win_take(struct winst *l, int *n, const unsigned char *take)
{
    int i, k;

    for (i = k = 0; i < *n; i++)
        if (take[i])
            l[k++] = l[i];
    *n = k;
    return k;
}
