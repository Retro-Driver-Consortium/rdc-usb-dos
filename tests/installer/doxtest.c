/*
 * doxtest.c - RDCUDOX.SYS's steps (src/installer/rdcudox.c, rdcudoxp.c) and Setup's part before them
 * (rdcuheld.c) on a model of a disk; test code (design record 0053, section 12).
 *
 * The model keeps two disks: what programs see, and what is on the platter. A write, a name, a
 * size or an attribute is on the platter only after fd_flush, as with a write-back cache. The
 * power can be cut before any of them and in the flush, and of what was not flushed then all, nothing, the last
 * alone or all but the first is on the platter. Any call can fail. After a cut the PC is started
 * again as DOS would: from the CONFIG.SYS that is there. The rule read everywhere: the driver
 * loads only where the whole old or the whole new version is there.
 *
 *     doxtest [-v | -1]     -1: stop at the first failure (doxalter.py)
 */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuedit.h"
#include "rdcudox.h"
#include "rdcuheld.h"

static int checks, bad_n, verbose, first_only;
static char what[240];

static void ck(int ok, const char *s)
{
    checks++;
    if (!ok) {
        bad_n++;
        if (bad_n < 40)
            printf("FAILED: %s [%s]\n", s, what);
        if (first_only)
            exit(1);
    }
}

/* ---------------------------------------------------------------- the disk */
#define NF   110
#define FMAX 17000
struct file {
    char path[FP_PATH];
    char *d;
    unsigned size;
    int there;
    unsigned attr;
};
struct disk { struct file fl[NF]; int n; };
static struct disk now, plat;           /* as seen, and on the platter */
#define f now.fl

enum { O_NEW, O_DATA, O_CUT, O_NAME, O_DEL, O_ATTR };
#define QMAX 800
static struct op { int kind, i; unsigned at, n, pool; char path[FP_PATH]; } q[QMAX];
static int qn;
static char pool[60000];
static unsigned pooln;

static struct { int used, i, wr, wrote; unsigned at, attr; } hd[4];
static int fdos_close;          /* a close gives the file the attributes it was opened with, as FreeDOS */
static long steps, cut_at, calls, fail_at, wrong_at, puts_n;
static int cut_kind;            /* of what is not flushed: 0 all, 1 nothing, 2 the last, 3 all but the first */
static int fail_on;             /* 1 the call alone, 2 it and every one after it, 3 only writing ones after it */
static jmp_buf cut;
static int key, asked, autos;
static int lose_cfg, lose_all, lie_at, ren_n;   /* the rename that says it is done and is not */
static long opens, meddle_at;    /* the open before which another program writes CONFIG.SYS */
static int short_at;            /* the rename after which the file is a byte shorter */
static int resting, rests, early;        /* another write than CONFIG.SYS's came first after the pause */
static int twin;                /* two files got one name */

static struct file *in_disk(struct disk *d, const char *p)
{
    int i;
    for (i = 0; i < d->n; i++)
        if (d->fl[i].there && !strcmp(d->fl[i].path, p))
            return &d->fl[i];
    return NULL;
}

/* a file that is there, or NULL */
static struct file *look(const char *p)
{
    return in_disk(&now, p);
}

static void copy_disk(struct disk *to, const struct disk *from)
{
    int i;
    to->n = from->n;
    for (i = 0; i < from->n; i++) {
        char *d = to->fl[i].d;
        to->fl[i] = from->fl[i];
        to->fl[i].d = d ? d : malloc(FMAX);
        if (!to->fl[i].d)
            exit(2);
        if (from->fl[i].there)
            memcpy(to->fl[i].d, from->fl[i].d, from->fl[i].size);
    }
}

static void do_op(struct disk *d, const struct op *o)
{
    struct file *x = &d->fl[o->i];

    if (o->i >= d->n) {
        for (; d->n <= o->i; d->n++) {
            char *b = d->fl[d->n].d;
            memset(&d->fl[d->n], 0, sizeof(struct file));
            d->fl[d->n].d = b ? b : malloc(FMAX);
            memset(d->fl[d->n].d, 0, FMAX);
        }
    }
    switch (o->kind) {
    case O_NEW:
        twin |= in_disk(d, o->path) != NULL;
        strcpy(x->path, o->path);
        x->there = 1;
        x->size = 0;
        x->attr = 0x20;
        break;
    case O_DATA:
        memcpy(x->d + o->at, pool + o->pool, o->n);
        if (o->at + o->n > x->size)
            x->size = o->at + o->n;
        break;
    case O_NAME:
        twin |= in_disk(d, o->path) != NULL;
        strcpy(x->path, o->path);
        break;
    case O_DEL:
        x->there = 0;
        break;
    case O_ATTR:
        x->attr = o->n;
        break;
    }
}

static void flushed(void)
{
    int i;
    for (i = 0; i < qn; i++)
        do_op(&plat, &q[i]);
    qn = 0;
    pooln = 0;
}

/* a place where the power can go: before a change of the disk, and in a flush of more than one */
static void here(void)
{
    int k;

    if (++steps != cut_at)
        return;
    for (k = 0; k < qn; k++)
        if (cut_kind == 0 || (cut_kind == 2 && k == qn - 1) || (cut_kind == 3 && k))
            do_op(&plat, &q[k]);
    qn = 0;
    pooln = 0;
    copy_disk(&now, &plat);
    longjmp(cut, 1);
}

/* one change of the disk */
static void step(int kind, int i, unsigned at, const void *b, unsigned n, const char *path)
{
    struct op *o;

    here();
    if (resting) {
        resting = 0;
        early |= i >= now.n || strcmp(f[i].path, "C:\\CONFIG.SYS");
    }
    if (qn == QMAX || pooln + n > sizeof pool) { puts("the model's cache is full"); exit(2); }
    o = &q[qn++];
    o->kind = kind;
    o->i = i;
    o->at = at;
    o->n = n;
    o->pool = pooln;
    if (kind == O_DATA) {
        memcpy(pool + pooln, b, n);
        pooln += n;
    }
    strcpy(o->path, path ? path : "");
    do_op(&now, o);
}

/* a file put there before a run */
static struct file *mk(const char *p, const void *d, unsigned n)
{
    struct file *x = look(p);
    struct op o;
    if (!x) {
        for (o.i = 0; o.i < now.n && now.fl[o.i].there; o.i++) ;
        if (o.i == NF) { puts("too many files"); exit(2); }
        o.kind = O_NEW;
        strcpy(o.path, p);
        do_op(&now, &o);
        x = &now.fl[o.i];
    }
    memcpy(x->d, d, n);
    x->size = n;
    x->attr = 0x20;
    return x;
}

/* the disk as it is now, on the platter too */
static void settle(void)
{
    int i;
    copy_disk(&plat, &now);
    qn = 0;
    pooln = 0;
    for (i = 0; i < 4; i++)
        hd[i].used = 0;
}

static void load_disk(const struct disk *d)
{
    copy_disk(&now, d);
    twin = 0;
    settle();
}

static int failing(int writes)
{
    calls++;
    if (fail_on == 1)
        return calls == fail_at;
    if (fail_on == 2)
        return fail_at && calls >= fail_at;
    if (fail_on == 3)
        return fail_at && calls >= fail_at && writes;
    return 0;
}

int fd_stat(const char *p, unsigned long *size)
{
    struct file *x = look(p);
    *size = 0;
    if (failing(0))
        return FD_ERR;
    if (!x)
        return FD_NO;
    *size = x->size;
    return FD_YES;
}

int fd_attr(const char *p, unsigned a)
{
    struct file *x = look(p);
    if (failing(1) || !x)
        return -1;
    step(O_ATTR, (int)(x - f), 0, NULL, a, NULL);
    return 0;
}

int fd_getattr(const char *p, unsigned *a)
{
    struct file *x = look(p);
    if (failing(0) || !x)
        return -1;
    *a = x->attr;
    return 0;
}

int fd_open(const char *p, int wr)
{
    struct file *x = look(p);
    int i;

    if (++opens == meddle_at) {
        struct file *c = look("C:\\CONFIG.SYS");
        memmove(c->d + 10, c->d, c->size);
        memcpy(c->d, "FILES=40\r\n", 10);
        c->size += 10;
        flushed();
        copy_disk(&plat, &now);
    }
    if (failing(0) || !x || (wr && (x->attr & 1)))
        return -1;
    for (i = 0; i < 4 && hd[i].used; i++) ;
    if (i == 4) { ck(0, "handles left open"); return -1; }
    hd[i].used = 1;
    hd[i].i = (int)(x - f);
    hd[i].wr = wr;
    hd[i].wrote = 0;
    hd[i].attr = x->attr;
    hd[i].at = 0;
    return i;
}

int fd_make(const char *p)
{
    int i;
    if (failing(1) || look(p))
        return -1;
    /* a slot nothing in the cache speaks of */
    for (i = 0; i < now.n; i++) {
        int k;
        for (k = 0; k < qn && q[k].i != i; k++) ;
        if (!now.fl[i].there && k == qn)
            break;
    }
    if (i == NF) { puts("too many files"); exit(2); }
    step(O_NEW, i, 0, NULL, 0, p);
    return fd_open(p, 1);
}

int fd_read(int h, void *b, unsigned n)
{
    struct file *x = &f[hd[h].i];
    if (failing(0))
        return -1;
    if (hd[h].at >= x->size)
        return 0;
    if (n > x->size - hd[h].at)
        n = x->size - hd[h].at;
    memcpy(b, x->d + hd[h].at, n);
    hd[h].at += n;
    return n;
}

int fd_write(int h, const void *b, unsigned n)
{
    const char *s = b;
    if (!hd[h].wr)
        ck(0, "a write to a file open for reading");
    if (failing(1))
        return -1;
    hd[h].wrote = 1;
    while (n) {
        unsigned k = 512 - hd[h].at % 512;
        if (k > n)
            k = n;
        step(O_DATA, hd[h].i, hd[h].at, s, k, NULL);
        if (++puts_n == wrong_at) {
            f[hd[h].i].d[hd[h].at] ^= 'B' ^ 'D';
            pool[q[qn - 1].pool] ^= 'B' ^ 'D';
        }
        hd[h].at += k;
        s += k;
        n -= k;
    }
    return 0;
}

int fd_seek(int h, unsigned long at)
{
    if (failing(0))
        return -1;
    hd[h].at = (unsigned)at;
    return 0;
}

int fd_close(int h)
{
    int r = failing(hd[h].wr);
    hd[h].used = 0;
    if (fdos_close && hd[h].wrote && f[hd[h].i].attr != hd[h].attr)
        step(O_ATTR, hd[h].i, 0, NULL, hd[h].attr, NULL);
    return r ? -1 : 0;
}

int fd_rename(const char *a, const char *b)
{
    struct file *x = look(a);
    if (failing(1) || !x || look(b))
        return -1;
    if (++ren_n == lie_at)
        return 0;
    step(O_NAME, (int)(x - f), 0, NULL, 0, b);
    x->size -= ren_n == short_at;
    return 0;
}

int fd_del(const char *p)
{
    struct file *x = look(p);
    if (failing(1) || !x || (x->attr & 1))
        return -1;
    step(O_DEL, (int)(x - f), 0, NULL, 0, NULL);
    return 0;
}

void fd_rmdir(const char *p) { (void)p; }

int fd_flush(void)
{
    if (failing(1))
        return -1;
    if (qn > 1)
        here();
    flushed();
    return 0;
}

static char said[9000];
void fd_say(const char *s)
{
    if (strlen(said) + strlen(s) < sizeof said)
        strcat(said, s);
}
/* the drive is left alone: everything is on it, and the next write is CONFIG.SYS's */
void fd_rest(int secs)
{
    early = secs < 3 || qn;
    resting = 1;
    rests++;
}
int fd_key(int secs) { asked++; (void)secs; return key; }

/* ---------------------------------------------------------------- the installation */

#define D "C:\\RDCUSB"
#define W "C:\\WINDOWS"
#define CFG "C:\\CONFIG.SYS"
#define SELF D "\\RDCUDOX.SYS"
#define TMPL 8100
#define PLAN_AT 1000
static struct fp_plan plan;
static char oldcfg[4000], newcfg[4000], reqcfg[4000];
static char buf[FP_BUF];

static struct { const char *name; int kind; int o, n; int flags; } set[] = {
    { "RDCUDOS.SYS", FK_DIR, 700, 1300, 0 }, { "RDCUCORE.BIN", FK_DIR, 2000, 1500, 0 },
    { "RDCUENH.386", FK_DIR, 0, 900, 0 }, { "RDCUSBD.INI", FK_DIR, 400, 500, FF_TEXT },
    { "RDCUMOUS.DRV", FK_SYS, 600, 600, 0 }, { "SYSTEM.INI", FK_WIN, 1100, 1200, FF_TEXT },
    { "AUTOEXEC.BAT", FK_ROOT, 300, 200, FF_TEXT }, { "INDEX.TXT", FK_MAN, 100, 120, 0 },
    { "RDCUSB.TXT", FK_DIR, 140, 0, 0 },
    { "AUTOEXEC.RDU", FK_ROOT, 90, 0, 0 }
};
#define NSET (int)(sizeof set / sizeof set[0])

static void body(char *b, int i, int gen, int n)
{
    int k;
    for (k = 0; k < n; k++)
        b[k] = (char)('A' + (i * 7 + gen * 3 + k / 5) % 26);
}

static unsigned long crcs(const void *p, unsigned n) { return fp_crc(0, p, n); }

/* the program as the build makes it */
static void kit_image(char *t)
{
    int i;
    for (i = 0; i < TMPL; i++)
        t[i] = (char)(i * 31 + i / 256);
    memset(t + PLAN_AT, 0, sizeof(struct fp_plan) + 2);
    memcpy(t + PLAN_AT, FP_SIG, 8);
}

/* every copy of a in s made b, of one length */
static void all(char *s, const char *a, const char *b)
{
    while ((s = strstr(s, a)) != NULL)
        memcpy(s, b, strlen(b));
}

/* a group file of Program Manager's: Setup's items, and with one a user's */
static int group_file(char *b, int one)
{
    static const char *const cmd[] = { D "\\RDCUGRP.EXE /U " D "\\RDCUUNI.EXE", D "\\RDCUMIX.EXE", "C:\\OTHER.EXE" };
    int i, n = 2 + one, at = 34 + 2 * n;

    memset(b, 0, 400);
    memcpy(b, "PMCC", 4);
#define W16(o, v) (b[o] = (char)((v) & 255), b[(o) + 1] = (char)((v) >> 8))
    W16(22, at);
    W16(32, n);
    strcpy(b + at, "RDC USB");
    at += 8;
    for (i = 0; i < n; i++) {
        W16(34 + 2 * i, at);
        W16(at + 20, at + 24);
        strcpy(b + at + 24, cmd[i]);
        at += 25 + strlen(cmd[i]);
    }
    return at;
}

static int own_last = 1;        /* LASTDRIVE=Z is Setup's */
static int mode, nlines, menu;  /* 0 update, 1 removal; the driver's lines */
static const char *group_line = "Group2=C:\\WINDOWS\\RDCUSB.GRP";
static int switching;           /* the update changes a line of the built-in part's */
#define PART_ON  "DEVICE=" D "\\RDCULAP.SYS\r\n"
#define PART_NEW ";EVICE=" D "\\RDCULAP.SYS /SERIAL:COM2,elo\r\n"

/* one of the two ways a line of the part's stands, in place */
static void swap_first(char *cfg, const char *rest, char c)
{
    char *p = strstr(cfg, rest);

    if (p)
        p[-1] = c;
}

/* CONFIG.SYS as it was, as it is asked, and as it is to be */
static void configs(int pad)
{
    int k;

    /* where Setup writes LASTDRIVE=Z: before the first menu block */
    strcpy(oldcfg, menu ? "lastdrive = z\r\n[MENU]\r\nMENUITEM=ONE\r\nMENUITEM=TWO\r\n[ONE]\r\n" : "DEVICE=C:\\DOS\\HIMEM.SYS\r\n");
    for (k = 0; k < nlines; k++) {
        if (!k)
            strcat(oldcfg, "DEVICE=" D "\\PLATDRV.SYS /M:RDCULAPI\r\nDEVICE=" D "\\RDCULAP.SYS\r\n");
        strcat(oldcfg, k ? " devicehigh=" D "\\rdcudos.sys /Q\r\n" : "DEVICE=" D "\\RDCUDOS.SYS\r\n");
        strcat(oldcfg, "DEVICE=" D "\\RDCUCD.SYS /D:RDCUCD01\r\n");
        if (menu)
            strcat(oldcfg, k + 1 < nlines ? "[TWO]\r\n" : "[COMMON]\r\n");
    }
    strcat(oldcfg, menu ? "REM D:\\RDCUDOX.SYS\r\n" : "lastdrive = z\r\nREM D:\\RDCUDOX.SYS\r\n");
    while ((int)strlen(oldcfg) < pad)
        strcat(oldcfg, "REM a line of the user's own\r\n");
    /* the line that comes stands switched off beside the one that goes, as Setup writes them */
    if (switching && !mode) {
        char *p = strstr(oldcfg, PART_ON);

        memmove(p + strlen(PART_NEW), p, strlen(p) + 1);
        memcpy(p, PART_NEW, strlen(PART_NEW));
    }
    strcpy(reqcfg, oldcfg);
    all(reqcfg, D "\\RDCUDOS.SYS", D "\\RDCUDOX.SYS");
    all(reqcfg, D "\\rdcudos.sys", D "\\rdcudox.sys");
    strcpy(newcfg, mode ? reqcfg : oldcfg);
    if (switching && !mode) {
        swap_first(newcfg, "EVICE=" D "\\RDCULAP.SYS\r\n", ';');
        swap_first(newcfg, "EVICE=" D "\\RDCULAP.SYS /SERIAL", 'D');
    }
    if (mode) {
        all(newcfg, "DEVICE=" D, ";EVICE=" D);
        all(newcfg, " devicehigh=" D, " ;evicehigh=" D);
        if (own_last)
            all(newcfg, "lastdrive", ";astdrive");
    }
}

/* the old version, no request */
static void installed(int m, int lines, int pad)
{
    static char b[FMAX];
    char p[FP_PATH];
    int i, k;

    mode = m;
    nlines = lines;
    now.n = 0;
    twin = 0;
    memset(&plan, 0, sizeof plan);
    configs(pad);
    plan.boot = 'C';
    plan.off = (unsigned char)m;
    plan.lastd = (unsigned char)(m && own_last);
    plan.rmdir = (unsigned char)(m ? 3 : 0);
    plan.cattr = 0x21;
    if (switching && !m) {
        static const char *const rest[2] = { "EVICE=" D "\\RDCULAP.SYS",
                                             "EVICE=" D "\\RDCULAP.SYS /SERIAL:COM2,elo" };

        for (k = 0; k < 2; k++) {
            plan.flip[k].crc = fp_crc(0, rest[k], (unsigned)strlen(rest[k]));
            plan.flip[k].first = 'D';
            plan.flip[k].on = (unsigned char)k;
            plan.flip[k].lines = 1;
        }
        plan.nflip = 2;
    }
    strcpy(plan.dir, D);
    strcpy(plan.win[2], W);
    for (i = 0; i < NSET; i++) {
        struct fp_ent *e;
        int text = set[i].kind == FK_WIN || set[i].kind == FK_ROOT;

        if (m && !text && !set[i].o)
            continue;
        e = &plan.ent[plan.n++];
        k = fp_find(set[i].name, set[i].kind);
        ck(k >= 0, "a name of the set is in the list");
        e->name = (unsigned char)k;
        e->win = 2;
        e->act = (unsigned char)((m && !text) || !set[i].n ? FA_DEL : FA_PUT);
        e->flags = (unsigned char)set[i].flags;
        e->attr = (unsigned char)(i == 5 ? 0x21 : 0x20);
        body(b, i, 1, set[i].n);
        e->nsize = e->act == FA_PUT ? set[i].n : FP_NONE;
        e->ncrc = e->act == FA_PUT ? crcs(b, set[i].n) : 0;
        body(b, i, 0, set[i].o);
        e->osize = set[i].o ? set[i].o : FP_NONE;
        e->ocrc = crcs(b, set[i].o);
        fp_path(&plan, e, 0, p);
        if (set[i].o)
            mk(p, b, set[i].o)->attr = e->attr;
    }
    if (m) {
        struct fp_ent *e = &plan.ent[plan.n++];
        e->name = (unsigned char)fp_find("PROGMAN.INI", FK_WIN);
        e->win = 2;
        e->act = FA_GROUP;
        e->attr = 0x20;
        e->arg = (unsigned char)fp_find("RDCUSB.GRP", FK_WIN);
        sprintf(b, "[Settings]\r\nOrder= 1 2\r\nGroup9=C:\\WINDOWS\\RDCUSB.GRP\r\n[Groups]\r\nGroup1=C:\\WINDOWS\\MAIN.GRP\r\n"
                "%s\r\nGroup3=C:\\WINDOWS\\XRDCUSB.GRP\r\n", group_line);
        mk(W "\\PROGMAN.INI", b, strlen(b));
        e = &plan.ent[plan.n++];
        e->name = (unsigned char)fp_find("RDCUSB.GRP", FK_WIN);
        e->win = 2;
        e->act = FA_DEL;
        e->flags = FF_GRP;
        e->nsize = FP_NONE;
        e->osize = i = group_file(b, 0);
        e->ocrc = crcs(b, i);
        mk(W "\\RDCUSB.GRP", b, i);
    }
    mk(CFG, oldcfg, strlen(oldcfg))->attr = 0x21;
}

/* and Setup's part done: the staged files, the program with the plan, the request */
static void make(int m, int lines, int pad)
{
    static char b[FMAX];
    char p[FP_PATH];
    int i, k = 0;

    installed(m, lines, pad);
    for (i = 0; i < NSET; i++) {
        if (m && !set[i].o)
            continue;
        if (plan.ent[k].act == FA_PUT) {
            body(b, i, 1, set[i].n);
            fp_path(&plan, &plan.ent[k], 1, p);
            mk(p, b, set[i].n);
        }
        k++;
    }
    kit_image(b);
    ck(fp_put(b, TMPL, &plan) == 0, "the plan is put in");
    mk(SELF, b, TMPL);
    memcpy(look(CFG)->d, reqcfg, strlen(reqcfg));
    settle();
}

/* the old (0) or the new (1) version whole: every live file, and with cfg CONFIG.SYS */
static int skip = -1;           /* an entry the test itself changed */

static int version(int v, int cfg)
{
    static char b[FMAX];
    char p[FP_PATH];
    int i, k = 0;
    struct file *x;
    const char *t = v ? newcfg : oldcfg;

    if (twin)
        return 0;
    for (i = 0; i < NSET; i++) {
        struct fp_ent *e = &plan.ent[k];
        int n;

        if (mode && !set[i].o)
            continue;
        n = v ? (e->act == FA_DEL ? 0 : set[i].n) : set[i].o;
        if (k++ == skip)
            continue;
        fp_path(&plan, e, 0, p);
        x = look(p);
        if (!n) {
            if (x)
                return 0;
            continue;
        }
        body(b, i, v, n);
        if (!x || (int)x->size != n || memcmp(x->d, b, n) || x->attr != e->attr)
            return 0;
    }
    if (!cfg)
        return 1;
    x = look(CFG);
    return x && x->size == strlen(t) && !memcmp(x->d, t, x->size);
}

/* how many files of ours are beside the live ones; the program itself is not counted */
static int beside(void)
{
    int i, n = 0;
    for (i = 0; i < now.n; i++)
        n += f[i].there && (strstr(f[i].path, "$$") || strstr(f[i].path, "RD$"));
    return n;
}

/* ---------------------------------------------------------------- the PC */
enum { S_DRIVER, S_NODRV, S_NOLINE, S_CUT, S_LOOP, S_BROKEN };
static int line_no;             /* which of the driver's lines the start takes */

static int start(void)
{
    static struct disk kept;
    int boots, k;

    autos = 0;
    if (lose_all)
        copy_disk(&kept, &now);
    for (boots = 0; boots < 8; boots++) {
        struct file *c, *x;
        static char text[FMAX + 1], img[FMAX], keepcfg[FMAX];
        char *t, *l = NULL, *any = NULL;
        unsigned kn;
        int n = 0, r;

        if (lose_all)
            copy_disk(&now, &kept);
        settle();
        if ((c = look(CFG)) == NULL)
            return S_BROKEN;
        memcpy(text, c->d, c->size);
        text[c->size] = 0;
        if (switching) {
            const char *p;
            int on = 0;

            for (p = text; (p = strstr(p, "DEVICE=" D "\\RDCULAP.SYS")) != NULL; p++)
                on++;
            ck(on <= 1, "never two of the part's drivers");
        }
        for (t = strtok(strupr(text), "\r\n"); t; t = strtok(NULL, "\r\n")) {
            t += strspn(t, " \t,=;?!0123456789") * (t[strspn(t, " \t")] != ';');
            if (!strncmp(t, "DEVICE", 6) && strchr(t, '\\') &&
                (!strncmp(strchr(t, '\\'), "\\RDCUSB\\RDCUDO", 14))) {
                any = any ? any : t;
                if (n == line_no)
                    l = t;
            }
            /* a line that is turned off still counts for the menu */
            n += strstr(t, "RDCUSB\\RDCUDO") != NULL && strncmp(t, "REM", 3);
        }
        if (!l)
            l = n > line_no ? NULL : any;
        if (!l)
            return S_NOLINE;
        if (strstr(l, "RDCUDOS.SYS"))
            return S_DRIVER;
        x = look(SELF);
        if (!x || x->size != TMPL)
            return S_BROKEN;
        memcpy(img, x->d, x->size);
        kn = c->size;
        memcpy(keepcfg, c->d, kn);
        said[0] = 0;
        if (setjmp(cut)) {
            cut_at = 0;
            settle();
            return S_CUT;
        }
        r = fp_run((struct fp_plan *)(img + PLAN_AT),
                   (struct fp_state *)(img + PLAN_AT + sizeof(struct fp_plan)), buf);
        for (k = 0; k < 4; k++)
            ck(!hd[k].used, "no file left open");
        flushed();
        if (lose_cfg && (c = look(CFG)) != NULL) {
            memcpy(c->d, keepcfg, kn);
            c->size = kn;
            if (!look(SELF)) {
                static char none[1];
                for (k = 0; k < now.n && strcmp(f[k].path, SELF); k++) ;
                (void)none;
                f[k].there = 1;
            }
            settle();
        }
        if (r != FR_RESTART)
            return S_NODRV;
        if (!strstr(said, "Press a key to restart"))
            autos++;
    }
    return S_LOOP;
}

static int size_of(const char *p)
{
    struct file *x = look(p);
    return x ? (int)x->size : -1;
}

static void clear(void)
{
    steps = calls = cut_at = fail_at = wrong_at = puts_n = 0;
    opens = meddle_at = 0;
    fail_on = key = lose_cfg = lose_all = line_no = lie_at = short_at = ren_n = cut_kind = 0;
    asked = 0;
}

static int okend(int s) { return mode ? s == S_NOLINE : s == S_DRIVER; }

/* ---------------------------------------------------------------- the tests */

static const char *const mname[] = { "update", "removal" };

/* every line of the menu started until each has had its turn. The end: 1 the new version, whole and
   with its CONFIG.SYS, 0 the old one, -1 neither */
static int ends(void)
{
    int k, s;

    for (k = 0; k < nlines; k++) {
        clear();
        line_no = k;
        s = start();
        if (s == S_LOOP || s == S_BROKEN || autos > 1)
            return -1;
    }
    clear();
    s = start();
    return okend(s) && version(1, 1) ? 1 : s == S_DRIVER && version(0, 1) ? 0 : -1;
}

static void uncut(void)
{
    int s;

    rests = 0;
    s = start();
    ck(okend(s) && version(1, 1), "an uncut run ends with the new version");
    ck(!beside() && !look(SELF), "and leaves nothing beside it");
    ck(rests == 1 && !early, "it leaves the drive alone before CONFIG.SYS");
    ck(autos == 1 && asked == 1, "with one restart by itself");
    ck(look(CFG)->attr == 0x21, "CONFIG.SYS is read-only as it was");
    if (mode) {
        struct file *g = look(W "\\PROGMAN.INI");
        char t[600];
        memcpy(t, g->d, g->size);
        t[g->size] = 0;
        ck(!strstr(t, "roup2") && strstr(t, "Group1=C:\\WINDOWS\\MAIN.GRP\r\n") &&
           strstr(t, "Group3=C:\\WINDOWS\\XRDCUSB.GRP\r\n") && strstr(t, "Group9=") && !look(W "\\RDCUSB.GRP"),
           "the group and its line are gone, the others stay");
    }
}

/* on the platter after a cut: what any start then finds */
static void any_line(const struct disk *one)
{
    int k, s;

    for (k = 0; k < nlines; k++) {
        load_disk(one);
        clear();
        line_no = k;
        s = start();
        ck(s == S_DRIVER || okend(s), "each line of the menu gets there");
        if (s == S_DRIVER)
            ck(version(0, 0) || version(1, 0), "a line that loads the driver finds one whole version");
    }
}

/* twice: a second cut too, at every write of the run after the first */
static void cuts(int m, int lines, int pad, int twice)
{
    static struct disk saved, one;
    long n, i, j, n2;
    int s, c, c2;

    make(m, lines, pad);
    copy_disk(&saved, &now);
    clear();
    sprintf(what, "%s, %d lines, %d bytes", mname[m], lines, pad);
    uncut();
    n = steps;
    if (verbose)
        printf("%s: %ld writes\n", what, n);
    for (i = 1; i <= n; i++)
        for (c = 0; c < 4; c++) {
            load_disk(&saved);
            clear();
            cut_at = i;
            cut_kind = c;
            s = start();
            sprintf(what, "%s, %d lines, %d bytes, cut %ld of %ld, %d", mname[m], lines, pad, i, n, c);
            ck(!twin, "no two files of one name");
            if (s != S_CUT)     /* the run of the start after it */
                continue;
            copy_disk(&one, &now);
            any_line(&one);
            load_disk(&one);
            ck(ends() >= 0, "the next starts finish it or take it back");
            ck(fdos_close || look(CFG)->attr == 0x21, "and CONFIG.SYS is read-only as it was");
            ck(!beside(), "and tidy up");
            load_disk(&one);
            clear();
            start();
            n2 = twice ? steps : 0;
            /* the two ends: all of the cache kept, or nothing */
            for (j = 1; j <= n2 && c < 2; j++)
                for (c2 = 0; c2 < 2; c2++) {
                    load_disk(&one);
                    clear();
                    cut_at = j;
                    cut_kind = c2;
                    start();
                    sprintf(what, "%s, %d lines, %d bytes, cut %ld %d then %ld %d", mname[m], lines, pad, i, c, j, c2);
                    ck(!twin, "no two files of one name");
                    ck(ends() >= 0, "a second cut is made good too");
                }
        }
}

static void failures(int m, int lines, int pad)
{
    static struct disk saved;
    long n, i;
    int s, on, kept = 0;

    make(m, lines, pad);
    copy_disk(&saved, &now);
    clear();
    start();
    n = calls;
    for (on = 1; on <= 3; on++)
        for (i = 1; i <= n; i++) {
            load_disk(&saved);
            clear();
            fail_on = on;
            fail_at = i;
            s = start();
            sprintf(what, "%s, call %ld of %ld fails, %s", mname[m], i, n, on == 1 ? "once" : on == 2 ? "and all after" :
                    "and all writes after");
            ck(s != S_LOOP && autos <= 1, "no endless restart");
            if (s == S_DRIVER)
                ck(version(0, 0) || version(1, 0), "the driver loads from one whole version");
            else
                ck(s == S_NODRV || (m && s == S_NOLINE && version(1, 0)), "or DOS goes on without it");
            if (s == S_NODRV)
                ck(strstr(said, "Press") != NULL, "after a message");
            if (on == 1 && okend(s) && version(1, 0) && beside()) {
                kept++;
                ck(look(SELF) != NULL, "the plan stays with an old copy that stayed");
            }
            settle();
            clear();
            key = ' ';
            s = start();
            ck(s == S_DRIVER || s == S_NOLINE, "with the disk well again the next start goes through");
            line_no = lines - 1;
            start();
            line_no = 0;
            ck(version(0, 1) || version(1, 1), "then all is one whole version");
        }
    sprintf(what, "%s, calls that fail once", mname[m]);
    ck(kept > 0, "an old copy that cannot be deleted is among them");
}

/* a call that fails once, and then a cut */
static void both(int m)
{
    static struct disk saved;
    long i, j, n;
    int c;

    make(m, 1, 100);
    copy_disk(&saved, &now);
    clear();
    start();
    n = calls;
    for (i = 1; i <= n; i++)
        for (j = 1; j < 400; j++) {
            int s = S_CUT;
            for (c = 0; c < 2; c++) {
                load_disk(&saved);
                clear();
                fail_on = 1;
                fail_at = i;
                cut_at = j;
                cut_kind = c;
                if (start() != S_CUT) {
                    j = 400;
                    break;
                }
                sprintf(what, "%s, call %ld fails, then cut %ld %d", mname[m], i, j, c);
                clear();
                key = ' ';
                s = start();
                ck((s == S_DRIVER && version(0, 1)) || (okend(s) && version(1, 1)), "one whole version");
            }
        }
}

static void set_byte(const char *p, unsigned at) { look(p)->d[at] ^= 1; }

/* the check before the change is decided: nothing changes, the reason is said */
static void back(const char *name, const char *reason)
{
    static struct disk saved;
    int s;

    strcpy(what, name);
    clear();
    key = ' ';
    copy_disk(&saved, &now);
    rests = 0;
    s = start();
    ck(rests == 1 && !early, "the drive is left alone before CONFIG.SYS");
    ck(s == S_DRIVER, "the old driver starts");
    ck(!look(SELF), "the program is gone");
    ck(!strstr(look(CFG)->d, D "\\RDCUDOX") && !strstr(look(CFG)->d, D "\\rdcudox"), "every line names the driver");
    load_disk(&saved);
    clear();
    key = 27;
    s = start();
    ck(s == S_NODRV && strstr(said, "not changed") && strstr(said, reason), "the reason is said, and Esc goes to DOS");
    /* no key: it restarts by itself, once */
    load_disk(&saved);
    clear();
    s = start();
    ck(s == S_DRIVER, "with no key too");
}

static void checks3(void)
{
    static const int which[] = { 0, 4, 5, 5 };
    char p[FP_PATH], *c;
    struct file *x;
    int i;

    for (i = 0; i < 4; i++) {
        make(i & 1, 2, 700);
        fp_path(&plan, &plan.ent[which[i]], 1, p);
        if (i == 0)
            ck(!strcmp(p, D "\\RDCUDOSS.$$$"), "the staged name");
        set_byte(p, 50);
        back("a staged file with a wrong byte", "not whole");
        ck(version(0, 1) && beside() == 1, "the old version, whole");
        make(i & 1, 2, 700);
        look(p)->there = 0;
        back("a staged file gone", "not whole");
        ck(version(0, 1) && !beside(), "the old version, whole");
        make(i & 1, 2, 700);
        look(p)->size--;
        back("a staged file cut short", "not whole");
        ck(version(0, 1), "the old version, whole");
    }
    for (i = 0; i < 2; i++) {
        static const char *const n[] = { W "\\SYSTEM.INI", D "\\RDCUCORE.BIN" };
        make(i, 1, 700);
        x = look(n[i]);
        x->d[9] = '#';
        back("a file changed since Setup", "was changed");
        ck(!version(0, 1) && look(n[i]) && look(n[i])->d[9] == '#', "stays as it is");
    }
    make(0, 1, 300);
    look(D "\\RDCUDOS.SYS")->there = 0;
    back("a live file gone", "was changed");
    make(0, 1, 300);
    mk(D "\\RDCUENH.386", "x", 1);
    back("a live file come", "was changed");
    ck(look(D "\\RDCUENH.386") != NULL, "stays");
    for (i = 0; i < 2; i++) {
        make(0, 1, 300);
        mk(i ? D "\\RDCUSBT.RD$" : D "\\RDCUDOSS.RD$", "the user's", 10);
        back("a rollback name taken", "not Setup's");
        ck(beside() == 1, "and it stays");
    }
    /* CONFIG.SYS edited after the request: the text stays, and the change goes on */
    for (i = 0; i < 6; i++) {
        make(i & 1, 2, 700);
        x = look(CFG);
        if (i < 2) {
            memmove(x->d + 10, x->d, x->size);
            memcpy(x->d, "FILES=40\r\n", 10);
            x->size += 10;
        } else if (i < 4)
            x->size = (unsigned)(strstr(x->d, "REM a") - x->d);
        else {                  /* the driver's second line put back by hand */
            c = strstr(x->d, "rdcudox");
            c[6] = 's';
        }
        x->attr = 0x20;
        clear();
        strcpy(what, "CONFIG.SYS edited while the change waits");
        ck(okend(start()) && version(1, 0), "the change goes on");
        x = look(CFG);
        x->d[x->size] = 0;
        ck(i < 2 ? !strncmp(x->d, "FILES=40", 8) && x->size == strlen(newcfg) + 10 && !strcmp(x->d + 10, newcfg) :
           i < 4 ? !strncmp(x->d, newcfg, x->size) : !strcmp(x->d, newcfg), "and the edit stays");
    }
    /* its line taken out, but for one that is not the driver's */
    make(0, 1, 300);
    clear();
    key = 27;
    strcpy(what, "Esc at the end");
    ck(start() == S_NODRV && version(1, 1) && start() == S_DRIVER, "goes to DOS, then the new version");
}

/* the program or its plan damaged: nothing is touched, DOS goes on */
static void damage(void)
{
    static const unsigned at[] = { 5, 999, 1000, 1009, 1012, 1050, 5000, PLAN_AT + FP_PLANSZ - 1, 7900, TMPL - 1 };
    unsigned i;

    for (i = 0; i < sizeof at / sizeof at[0]; i++) {
        make(0, 1, 700);
        sprintf(what, "byte %u of the program wrong", at[i]);
        set_byte(SELF, at[i]);
        clear();
        if (at[i] >= PLAN_AT && at[i] < PLAN_AT + sizeof plan)
            ck(!fp_ok((struct fp_plan *)(look(SELF)->d + PLAN_AT)), "the plan is refused");
        ck(start() == S_NODRV && steps == 0, "nothing is written");
        ck(strstr(said, "is damaged") && strstr(said, "Press a key"), "and it is said");
    }
}

/* a disk that does not keep what is written */
static void loops(void)
{
    int m, s;

    for (m = 0; m < 2; m++) {
        make(m, 1, 700);
        clear();
        lose_cfg = 1;
        sprintf(what, "%s, CONFIG.SYS and the names do not stay changed", mname[m]);
        s = start();
        ck(s == S_NODRV && autos == 1, "one restart by itself, then the question");
        make(m, 1, 700);
        look(SELF)->d[PLAN_AT + sizeof plan + 1] = 'R';
        clear();
        sprintf(what, "%s, run again after its restart", mname[m]);
        s = start();
        ck(s == S_NODRV && !autos && strstr(said, "Press a key to restart"), "it asks, and with no key goes on to DOS");
        make(m, 1, 700);
        set_byte(W "\\SYSTEM.INI", 3);
        look(SELF)->d[PLAN_AT + sizeof plan + 1] = 'R';
        clear();
        s = start();
        ck(s == S_NODRV && !autos, "going back too");
    }
    /* the note says that the swap is done, and it is not */
    make(0, 1, 700);
    look(SELF)->d[PLAN_AT + sizeof plan] = 'D';
    clear();
    strcpy(what, "a swap noted as done that is not");
    ck(start() == S_DRIVER && version(0, 1) && !beside(), "is taken back");
    /* nothing at all is kept, not the note either: every start is the first. Esc gets out of it */
    make(0, 1, 300);
    clear();
    lose_all = 1;
    key = 27;
    strcpy(what, "a disk that forgets everything");
    ck(start() == S_NODRV, "Esc stops it");
    clear();
}

/* stuck: the way out of it is RDCUINS, which sets the names free and writes every file anew */
static int way_out(int s)
{
    static const char *const w[] = { W };
    int i;

    if (s != S_NODRV)
        return 1;
    if (!strstr(said, "run RDCUINS") || held_order('C', D, w, 1))
        return 0;
    for (i = 0; i < now.n; i++)
        if (f[i].there && (strstr(f[i].path, "$$$") || strstr(f[i].path, "$$1") || strstr(f[i].path, "RD$")))
            return 0;
    return !held_loose('C', D, w, 1);
}

/* files that the user or another program changes, makes or deletes between a cut and the next start */
static void late(void)
{
    static struct disk saved;
    static const char *const who[] = { W "\\SYSTEM.INI", D "\\RDCUCORE.BIN", CFG, "C:\\AUTOEXEC.BAT", D "\\RDCUSB.TXT" };
    static const int nth[] = { 5, 1, -1, 6, 8 };
    long i, n;
    int k, how, m0;

    for (m0 = 0; m0 < 2; m0++) {
        make(m0, 1, 700);
        copy_disk(&saved, &now);
        clear();
        start();
        n = steps;
        for (k = 0; k < 5; k++)
            for (how = 0; how < 3; how++)       /* edited, deleted, made anew */
                for (i = 1; i <= n; i++) {
                    struct file *x;
                    int s, m, found = 0;

                    load_disk(&saved);
                    clear();
                    cut_at = i;
                    if (start() != S_CUT)
                        continue;
                    x = look(who[k]);
                    if (how == 2 ? k == 2 || x != NULL : x == NULL || (how == 1 && k == 2))
                        continue;
                    if (how == 0)
                        x->d[k == 2 ? x->size - 5 : 0] = '#';
                    else if (how == 1)
                        x->there = 0;
                    else
                        mk(who[k], "# the user's", 12);
                    clear();
                    key = ' ';
                    sprintf(what, "%s, %s %s after cut %ld", mname[m0], who[k], how ? how == 1 ? "deleted" : "made" : "edited", i);
                    s = start();
                    ck(s == S_DRIVER || okend(s) || (s == S_NODRV && strstr(said, "Cannot finish")),
                       "the start goes through or stops in words");
                    skip = k == 2 ? -1 : nth[k] - (m0 && nth[k] > 2);
                    ck(s != S_DRIVER || version(0, 0) || version(1, 0), "every other file is of one version");
                    skip = -1;
                    ck(way_out(s), "and there is a way out");
                    for (m = 0; m < now.n; m++)
                        found |= f[m].there && (f[m].d[0] == '#' || (k == 2 && f[m].size > 5 && f[m].d[f[m].size - 5] == '#'));
                    ck(how == 1 || found, "what was changed is not lost");
                }
    }
}

#define C_AUTO "C:\\AUTOEXEC.BAT"
static const char *const one_w[] = { W };

/* SYSTEM.INI cut between its two renames, or the note's end lost: no last copy goes */
static void last_copies(void)
{
    static struct disk ini, all_in;
    static const char *const w1[] = { W };
    struct file *x;
    long i;
    int s, k, st = PLAN_AT + sizeof plan;

    make(0, 1, 700);
    copy_disk(&ini, &now);
    copy_disk(&all_in, &now);
    for (i = 1;; i++) {
        load_disk(&all_in);
        clear();
        cut_at = i;
        if (start() != S_CUT || (!look(W "\\SYSTEM.INI") && look(W "\\SYSTEMI.RD$")))
            break;
    }
    strcpy(what, "SYSTEM.INI between its renames, its old copy lost");
    x = look(W "\\SYSTEMI.RD$");
    ck(x && look(W "\\SYSTEMI.$$$"), "the cut is where it should be");
    x->there = 0;
    copy_disk(&ini, &now);
    clear();
    ck(okend(start()) && version(1, 1) && !beside(), "the new version goes in");
    for (k = 0; k < 4; k++) {
        load_disk(&ini);
        clear();
        key = 27;
        sprintf(what, "SYSTEM.INI's staged form the last copy, %d", k);
        if (k == 0) {                           /* and nothing whole: RDCUINS */
            look(D "\\RDCUDOSS.RD$")->there = 0;
            look(D "\\RDCUDOS.SYS")->there = 0;
            s = start();
            ck(s == S_NODRV && size_of(W "\\SYSTEMI.$$$") == 1200, "the start stops, and it stays");
            ck(!held_order('C', D, w1, 1), "the names are set free");
        } else if (k == 1) {                    /* the plan damaged */
            set_byte(SELF, PLAN_AT + 60);
            ck(held_state(D) == HL_BROKEN && !held_order('C', D, w1, 1), "the names are set free");
        } else if (k == 2) {                    /* the note says done, and no line is there */
            look(SELF)->d[st] = 'D';
            held_clear(D);
        } else {                                /* nothing begun, and the file taken away since */
            look(SELF)->d[st] = 0;
            for (i = 0; i < now.n; i++)
                if (f[i].there && strstr(f[i].path, "RD$"))
                    break;
            held_clear(D);
        }
        ck(size_of(W "\\SYSTEM.INI") == 1200 && !look(W "\\SYSTEMI.$$$"), "it has its own name");
    }
    make(0, 1, 700);
    look(D "\\RDCUCORE.BIN")->there = 0;
    strcpy(what, "a program taken away while the change waits, and no line");
    ck(!held_clear(D) && !look(D "\\RDCUCORE.BIN") && !beside(), "no new one goes among the old ones");
    make(0, 1, 700);
    look(C_AUTO)->there = 0;
    set_byte(SELF, PLAN_AT + 60);
    strcpy(what, "AUTOEXEC.BAT staged alone, with a damaged plan");
    ck(!held_order('C', D, w1, 1) && !look(C_AUTO) && size_of("C:\\AUTOEXEC.U$0") == 200 &&
       strstr(said, "is now C:\\AUTOEXEC.U$0"), "is kept, and not run");
    make(0, 1, 700);
    look(W "\\SYSTEM.INI")->there = 0;
    clear();
    strcpy(what, "SYSTEM.INI taken away while the change waits");
    ck(start() == S_DRIVER && size_of(W "\\SYSTEM.INI") == 1200 && size_of(D "\\RDCUDOS.SYS") == 700,
       "the change is not made, and the last text is SYSTEM.INI again");
    /* all in, but the note still says that the swap goes on, and an old copy is gone */
    for (i = 1;; i++) {
        load_disk(&all_in);
        clear();
        cut_at = i;
        if (start() != S_CUT || (version(1, 0) && look(D "\\RDCUDOSS.RD$") && look(SELF)->d[st] == 'B'))
            break;
    }
    strcpy(what, "every new file in, one old copy lost");
    x = look(D "\\RDCUDOSS.RD$");
    ck(x != NULL, "the cut is where it should be");
    x->there = 0;
    x = look(C_AUTO);
    x->d[0] = '#';                              /* and a text edited since */
    x->size--;
    clear();
    s = start();
    skip = 6;
    ck(okend(s) && version(1, 1) && look(C_AUTO)->d[0] == '#' && !beside(), "the new version stays, and the edit");
    skip = -1;
}

/* the swap of a removal done, and a new text gone: taken back whole; and with no copy left, said */
/* the built-in part's record, asked and not seen made: the run that makes the change says done,
   one that takes it back leaves it */
static void lap_asked(void)
{
    static const char rec[] = "Part=1\r\nDone=2\r\nSwitches=\r\nEnd\r\n";
    char p[FP_PATH];
    struct file *x;
    int back_out, unwritten;
    char was[sizeof(rec)];

    for (unwritten = 0; unwritten < 2; unwritten++)
    for (back_out = 0; back_out < 2; back_out++) {
        strcpy(was, rec);
        if (unwritten)
            strstr(was, "Done=2")[5] = '0';     /* an answer Setup could write no line for */
        make(0, 1, 100);
        mk(D "\\RDCULAP.ANS", was, sizeof(rec) - 1);
        if (back_out) {
            fp_path(&plan, &plan.ent[0], 1, p);
            set_byte(p, 0);
        }
        settle();
        clear();
        sprintf(what, "the record of an asked change, %s", back_out ? "taken back" : "made");
        ck(start() == S_DRIVER, "the driver starts");
        x = look(D "\\RDCULAP.ANS");
        ck(x && x->size == sizeof(rec) - 1 && !memcmp(x->d, back_out || unwritten ? was :
           "Part=1\r\nDone=1\r\nSwitches=\r\nEnd\r\n", sizeof(rec) - 1), "as it has to read");
        ck(version(!back_out, 1), "and the version with it");
    }
}

/* the built-in part's lines, switched by the run that makes the change */
static void part_lines(void)
{
    static const char *const edit[] = { "/SERIAL:COM2,elo", "RDCULAP.SYS\r\nDEVICE=" D "\\RDCUDOX" };
    int i;

    switching = 1;
    cuts(0, 1, 100, 1);
    cuts(0, 2, 700, 0);
    failures(0, 2, 700);
    fdos_close = 1;
    cuts(0, 1, 100, 0);
    fdos_close = 0;
    /* a line the user changed before the restart: nothing is switched, the change is taken back */
    for (i = 0; i < 2; i++) {
        struct file *c;
        char *p;

        make(0, 1, 700);
        c = look(CFG);
        c->d[c->size] = 0;
        p = strstr(c->d, edit[i]);
        ck(p != NULL, "the line to edit");
        p[i ? 1 : 2] ^= 1;
        settle();
        clear();
        key = ' ';
        sprintf(what, "a part's line edited, %d", i);
        ck(start() == S_DRIVER, "the old driver starts");
        ck(strstr(said, "CONFIG.SYS was changed") != NULL, "and it is said");
        c = look(CFG);
        c->d[c->size] = 0;
        ck(strstr(c->d, PART_NEW) != NULL || strstr(c->d, "DEVICE=" D "\\RDCULAP.SYS /S") == NULL,
           "the new line stays off");
        ck(version(0, 0), "with the old files");
    }
    switching = 0;
}

static void add_cfg(const char *more)
{
    struct file *c = look(CFG);

    memcpy(c->d + c->size, more, strlen(more));
    c->size += (unsigned)strlen(more);
    c->d[c->size] = 0;
}

/* CONFIG.SYS made longer than the program reads at once, after the request: the change is still
   made, or taken back, and no start is left with the request standing */
static void long_cfg(void)
{
    int flip, back;

    for (flip = 0; flip < 2; flip++)
        for (back = 0; back < 2; back++) {
            static char pad[16501];
            struct file *c;
            unsigned had, i;

            switching = flip;
            make(0, 1, 100);
            sprintf(what, "CONFIG.SYS longer than a window, %d %d", flip, back);
            c = look(CFG);
            had = c->size;
            for (i = 0; i + 100 < sizeof(pad) && had + i + 100 < FMAX - 200; i += 100)
                sprintf(pad + i, "REM %*s\r\n", 94, "x");
            /* in front, so that the lines to change lie behind the first window */
            memmove(c->d + i, c->d, had);
            memcpy(c->d, pad, i);
            c->size = had + i;
            c->d[c->size] = 0;
            ck(c->size > 16384, "longer than the window");
            if (back) {
                char p[FP_PATH];

                fp_path(&plan, &plan.ent[0], 1, p);
                set_byte(p, 0);
            }
            settle();
            clear();
            key = ' ';
            ck(start() == S_DRIVER, "the driver starts");
            ck(!look(SELF) && version(back ? 0 : 1, 0), "the change is made or taken back");
            switching = 0;
        }
}

/* a removal turns off only what Setup wrote */
static void removal_own(void)
{
    struct file *c;

    make(1, 1, 100);
    sprintf(what, "a removal beside the user's own lines");
    add_cfg("[x]\r\nLASTDRIVE=Z\r\nDEVICE=" D "\\PLATDRV.SYS /M:OTHER\r\n");
    settle();
    clear();
    key = ' ';
    start();
    c = look(CFG);
    c->d[c->size] = 0;
    ck(strstr(c->d, "[x]\r\nLASTDRIVE=Z\r\nDEVICE=" D "\\PLATDRV.SYS /M:OTHER") != NULL,
       "the second LASTDRIVE and the user's platform line stay");
    /* Setup's own line taken out by the user: the one in a menu block is not taken for it */
    make(1, 1, 300);
    sprintf(what, "a removal with a LASTDRIVE=Z in a menu block alone");
    c = look(CFG);
    c->d[c->size] = 0;
    memcpy(strstr(c->d, "lastdrive"), "rem drive", 9);
    add_cfg("[x]\r\nLASTDRIVE=Z\r\n");
    settle();
    clear();
    key = ' ';
    start();
    c = look(CFG);
    c->d[c->size] = 0;
    ck(strstr(c->d, "[x]\r\nLASTDRIVE=Z") != NULL, "it stays");
}

static void text_gone(void)
{
    static struct disk d;
    int m, last;
    long i;

    for (m = 0; m < 2; m++)
        for (last = 0; last < 2; last++) {
            make(m, 1, 700);
            copy_disk(&d, &now);
            for (i = 1;; i++) {
                load_disk(&d);
                clear();
                cut_at = i;
                if (start() != S_CUT || (look(SELF)->d[PLAN_AT + sizeof plan] == 'D' && (!last || !look(W "\\SYSTEMI.RD$"))))
                    break;
            }
            sprintf(what, "%s, SYSTEM.INI gone after the swap, %s", mname[m], last ? "no copy" : "its old copy there");
            ck(look(W "\\SYSTEM.INI") != NULL, "the cut is where it should be");
            look(W "\\SYSTEM.INI")->there = 0;
            clear();
            key = ' ';
            i = start();
            if (last) {
                skip = 5 - m;
                ck(okend((int)i) && version(1, 1) && strstr(said, "SYSTEM.INI is missing"), "the rest is done, and it is said");
                skip = -1;
            } else if (m)
                ck(i == S_DRIVER && version(0, 1) && !strstr(said, "Done"), "the removal is taken back");
            else
                ck(i == S_DRIVER && size_of(W "\\SYSTEM.INI") == 1100, "it has its old copy");
        }
}

/* a swap cut, its way back cut in the pause, and then the texts edited: the way back is gone on with */
static void edited_since(void)
{
    static struct disk d;
    int m, e, s;
    long i;

    for (m = 0; m < 2; m++)
        for (e = 0; e < 2; e++) {
            make(m, 1, 700);
            copy_disk(&d, &now);
            for (i = 1;; i++) {
                load_disk(&d);
                clear();
                cut_at = i;
                if (start() != S_CUT || look(D "\\RDCUCORE.RD$") || (m && !look(D "\\RDCUDOS.SYS")))
                    break;
            }
            copy_disk(&d, &now);
            for (i = 1;; i++) {
                load_disk(&d);
                clear();
                cut_at = i;
                if (start() != S_CUT || (look(SELF)->d[PLAN_AT + sizeof plan] == 'U' && !beside() && version(0, 0)))
                    break;
            }
            sprintf(what, "%s taken back, then cut, and %s edited", mname[m], e ? "both texts" : "SYSTEM.INI");
            ck(version(0, 0) && !beside(), "the cut is where it should be");
            look(W "\\SYSTEM.INI")->d[0] = '#';
            if (e)
                look(C_AUTO)->d[0] = '#';
            clear();
            s = start();
            ck(s == S_DRIVER && !strstr(said, "Done") && look(D "\\RDCUDOS.SYS") && look(W "\\SYSTEM\\RDCUMOUS.DRV"),
               "no driver goes");
            ck(look(W "\\SYSTEM.INI")->d[0] == '#' && (!e || look(C_AUTO)->d[0] == '#') && !beside(), "the edits stay");
        }
}

/* the swap done and every old copy there but an edited text's: that text is the new one, so the old
   version is not whole, and a damaged program is not a reason to put the rest of it back */
static void edited_new(void)
{
    static struct disk d;
    long i;

    make(0, 1, 700);
    copy_disk(&d, &now);
    for (i = 1;; i++) {
        load_disk(&d);
        clear();
        cut_at = i;
        if (start() != S_CUT || look(SELF)->d[PLAN_AT + sizeof plan] == 'D')
            break;
    }
    strcpy(what, "a new text edited, its old copy gone, and a program damaged");
    ck(look(D "\\RDCUDOSS.RD$") && look(W "\\SYSTEMI.RD$"), "the cut is where it should be");
    look(W "\\SYSTEMI.RD$")->there = 0;
    look(W "\\SYSTEM.INI")->d[0] = '#';
    set_byte(D "\\RDCUCORE.BIN", 40);
    clear();
    key = ' ';
    i = start();
    ck(i == S_NODRV && !strstr(said, "Done") && size_of(D "\\RDCUDOS.SYS") == 1300, "stops in words, and nothing goes back");
    ck(look(D "\\RDCUDOSS.RD$") && look(W "\\SYSTEM.INI")->d[0] == '#' && way_out((int)i), "no copy goes, and there is a way out");
}

/* the note says that the swap is done, and one text is not in: a disk may write the two in any order */
static void text_waits(void)
{
    static struct disk d;
    long i;
    int m;

    for (m = 0; m < 2; m++) {
        make(m, 1, 700);
        copy_disk(&d, &now);
        for (i = 1;; i++) {
            load_disk(&d);
            clear();
            cut_at = i;
            if (start() != S_CUT || look(SELF)->d[PLAN_AT + sizeof plan] == 'D')
                break;
        }
        sprintf(what, "%s, the note is written and SYSTEM.INI is not in", mname[m]);
        ck(look(W "\\SYSTEMI.RD$") && !look(W "\\SYSTEMI.$$$"), "the cut is where it should be");
        strcpy(look(W "\\SYSTEM.INI")->path, W "\\SYSTEMI.$$$");
        strcpy(look(W "\\SYSTEMI.RD$")->path, W "\\SYSTEM.INI");
        clear();
        key = ' ';
        i = start();
        ck(i == S_DRIVER && version(0, 1) && !beside() && !strstr(said, "Done"), "all is taken back");
    }
}

/* an item of the user's put into the group after Setup */
static void group_kept(void)
{
    static char b[FMAX];
    int n = group_file(b, 1), m;

    for (m = 0; m < 2; m++) {
        make(1, 1, 700);
        if (m)
            n = 300;                            /* a file that cannot be read through */
        mk(W "\\RDCUSB.GRP", b, m ? 30 : n);
        clear();
        strcpy(what, m ? "a group file cut short" : "an item put into the group since");
        ck(start() == S_NOLINE && version(1, 1) && !beside(), "the rest is done");
        ck(size_of(W "\\RDCUSB.GRP") == (m ? 30 : n) && strstr(look(W "\\PROGMAN.INI")->d, "roup2=C:") &&
           strstr(said, "RDCUSB.GRP is kept"), "the group and its line stay, and it is said");
    }
}

/* files that come, go or lie after the change was decided */

static void after(void)
{
    static struct disk mid, saved;
    struct file *x;
    int s, m;
    long i, n;

    make(0, 1, 700);
    copy_disk(&saved, &now);
    /* cut where the note is on the disk and no file is touched */
    for (i = 1;; i++) {
        load_disk(&saved);
        clear();
        cut_at = i;
        start();
        if (look(SELF)->d[PLAN_AT + sizeof plan] == 'B')
            break;
    }
    ck(version(0, 0), "the cut is where it should be");
    copy_disk(&mid, &now);
    strcpy(what, "a file at the name of a new one");
    mk(D "\\RDCUENH.386", "the user's", 10);
    clear();
    key = ' ';
    s = start();
    skip = 2;
    ck(s == S_DRIVER && version(0, 1) && !beside(), "the old version is back");
    skip = -1;
    ck(size_of(D "\\RDCUENH.386") == 10, "and the file stays");
    load_disk(&mid);
    strcpy(what, "a staged text lost");
    look(W "\\SYSTEMI.$$$")->there = 0;
    clear();
    key = ' ';
    s = start();
    ck(s == S_DRIVER && version(0, 1) && strstr(said, "Done") == NULL, "brings the old version back");
    load_disk(&mid);
    strcpy(what, "a live program lost");
    look(D "\\RDCUCORE.BIN")->there = 0;
    clear();
    key = ' ';
    s = start();
    ck(okend(s) && version(1, 1) && !beside(), "the new version is whole, and goes in");
    load_disk(&mid);
    strcpy(what, "a live program and a staged one lost");
    look(D "\\RDCUCORE.BIN")->there = 0;
    look(D "\\RDCUDOSS.$$$")->there = 0;
    clear();
    key = ' ';
    s = start();
    ck(s == S_NODRV && way_out(s), "stops in words, and RDCUINS gets out of it");
    /* where the first files are in: one damaged, one made by the user while all three names are there */
    for (i = 1;; i++) {
        load_disk(&saved);
        clear();
        cut_at = i;
        if (start() != S_CUT || look(D "\\RDCUCORE.RD$"))
            break;
    }
    ck(look(D "\\RDCUDOSS.RD$") && look(D "\\RDCUDOS.SYS") && !look(D "\\RDCUCORE.BIN"), "the cut is where it should be");
    copy_disk(&mid, &now);
    strcpy(what, "a new file damaged once it is in");
    set_byte(D "\\RDCUDOS.SYS", 40);
    clear();
    key = 27;
    s = start();
    ck(s == S_NODRV && version(0, 1) && size_of(D "\\RDCUDOSS.U$0") == 1300 && strstr(said, "is now " D "\\RDCUDOSS.U$0"),
       "gets another name, and the old version is back");
    load_disk(&mid);
    strcpy(what, "all three names there");
    mk(D "\\RDCUCORE.BIN", "the user's", 10);
    mk(D "\\RDCUCORE.U$0", "x", 1);
    clear();
    key = ' ';
    s = start();
    ck(s == S_DRIVER && version(0, 1) && size_of(D "\\RDCUCORE.U$1") == 10 && size_of(D "\\RDCUCORE.U$0") == 1,
       "the unknown one gets a free name, and the old version is back");
    load_disk(&mid);
    strcpy(what, "an old copy lost");
    look(D "\\RDCUDOSS.RD$")->there = 0;
    clear();
    key = ' ';
    s = start();
    ck(okend(s) && version(1, 1) && !beside(), "the new version is whole, and goes in");
    load_disk(&mid);
    strcpy(what, "an old copy lost, and a new file");
    look(D "\\RDCUDOSS.RD$")->there = 0;
    look(D "\\RDCUENH3.$$$")->there = 0;
    clear();
    key = ' ';
    s = start();
    ck(s == S_NODRV && strstr(said, "Cannot finish: " D "\\RDCUDOS.SYS") && way_out(s), "stops in words, and RDCUINS gets out of it");
    load_disk(&mid);
    strcpy(what, "an old copy lost, and the staged form of a text");
    look(D "\\RDCUDOSS.RD$")->there = 0;
    look(W "\\SYSTEMI.$$$")->there = 0;
    clear();
    key = ' ';
    s = start();
    ck(s == S_NODRV && way_out(s), "is not the new version");
    load_disk(&mid);
    strcpy(what, "a file of the user's under a staged name");
    mk(D "\\RDCUENH3.$$$", "the user's", 10);
    ck(held_order('C', D, one_w, 1) == 0 && !beside() && size_of(D "\\RDCUENH3.U$0") == 10, "is not taken for Setup's");
    /* no line runs the program: the next Setup takes the way back from the plan */
    load_disk(&mid);
    strcpy(what, "the line taken out after a cut");
    ck(held_state(D) == HL_CUT && held_clear(D) < 0 && look(SELF) && look(D "\\RDCUDOSS.RD$"),
       "no plan is deleted while an old copy is there");
    ck(held_back(D) == 0 && version(0, 0) && !beside() && !look(SELF), "the old version is back");
    /* the program damaged after a cut */
    load_disk(&mid);
    strcpy(what, "the program damaged after a cut");
    set_byte(SELF, PLAN_AT + 60);
    clear();
    s = start();
    ck(s == S_NODRV && steps == 0 && strstr(said, "damaged") && strstr(said, "Run RDCUINS"), "nothing is touched");
    mk(D "\\RDCUDOSS.U$0", "x", 1);
    ck(held_state(D) == HL_BROKEN && held_loose('C', D, one_w, 1), "the next Setup sees it");
    ck(held_order('C', D, one_w, 1) == 0 && !beside() && look(D "\\RDCUCORE.BIN") && size_of(D "\\RDCUCORE.BIN") == 2000 &&
       size_of(D "\\RDCUDOS.SYS") == 1300 && size_of(D "\\RDCUDOSS.U$1") == 700 && size_of(D "\\RDCUDOSS.U$0") == 1, "and sets every name free");
    ck(strstr(look(CFG)->d, D "\\RDCUDOX.SYS") != NULL, "with no line changed before every file is written anew");
    /* Setup cut off after it wrote every file anew, with the old plan still there */
    load_disk(&mid);
    strcpy(what, "every file written anew, the old plan left");
    held_order('C', D, one_w, 1);
    {
        static char b[FMAX];
        char live[FP_PATH];

        for (m = 0; m < plan.n; m++) {
            fp_path(&plan, &plan.ent[m], 0, live);
            if (plan.ent[m].act == FA_PUT) {
                body(b, m, 1, set[m].n);
                mk(live, b, set[m].n);
            }
        }
    }
    memcpy(look(CFG)->d, oldcfg, strlen(oldcfg));
    settle();
    clear();
    ck(held_state(D) == HL_CUT && held_back(D) < 0 && look(SELF), "the way back does not pass for done");
    ck(held_order('C', D, one_w, 1) == 0 && !beside(), "and every name is free once more");
    /* a rename that says it is done and is not */
    for (m = 0; m < 2; m++) {
        make(m, 1, 700);
        copy_disk(&saved, &now);
        clear();
        start();
        n = ren_n;
        for (i = 1; i <= n; i++) {
            load_disk(&saved);
            clear();
            lie_at = (int)i;
            key = ' ';
            s = start();
            sprintf(what, "%s, rename %ld says it is done and is not", mname[m], i);
            ck((s == S_DRIVER && version(0, 1)) || (okend(s) && version(1, 1)) || s == S_NODRV, "nothing mixed loads");
            ck(ends() >= 0, "and it is made good");
        }
    }
    /* the old copies stay where a new file is gone */
    make(0, 1, 700);
    copy_disk(&saved, &now);
    for (i = 1;; i++) {
        load_disk(&saved);
        clear();
        cut_at = i;
        if (start() != S_CUT || (look(SELF) && look(SELF)->d[PLAN_AT + sizeof plan] == 'D'))
            break;
    }
    for (x = f; x < f + now.n; x++)
        if (x->there && strstr(x->path, "RD$"))
            break;
    strcpy(what, "a new file gone after the swap");
    ck(x < f + now.n && look(SELF)->d[PLAN_AT + sizeof plan] == 'D', "the cut is where it should be");
    copy_disk(&mid, &now);
    for (i = 0; i < plan.n; i++) {
        char live[FP_PATH], old[FP_PATH];

        load_disk(&mid);
        fp_path(&plan, &plan.ent[i], 0, live);
        fp_path(&plan, &plan.ent[i], 2, old);
        if (!look(old) || !look(live))
            continue;
        look(live)->there = 0;
        /* before a Setup clears up by the plan: the only copy stays */
        copy_disk(&saved, &now);
        ck(held_clear(D) < 0 && look(old) && look(SELF), "the next Setup does not delete the only copy");
        load_disk(&saved);
        clear();
        key = ' ';
        s = start();
        if (mode ? 0 : plan.ent[i].flags & FF_TEXT) {
            skip = (int)i;
            ck(s == S_DRIVER && version(1, 1) && look(live) && look(live)->size == plan.ent[i].osize &&
               strstr(said, "the old file is back"), "a text has its old copy again, and the rest is new");
            skip = -1;
            continue;
        }
        ck(s == S_DRIVER && version(0, 1) && !strstr(said, "Done") && strstr(said, "is missing or damaged"), "the old version is back");
        /* and where that is not whole either */
        load_disk(&saved);
        for (m = 0; m < plan.n; m++)
            if (m != i && plan.ent[m].act == FA_PUT && !(plan.ent[m].flags & FF_TEXT)) {
                fp_path(&plan, &plan.ent[m], 2, old);
                if (look(old))
                    break;
            }
        look(old)->there = 0;
        clear();
        key = ' ';
        s = start();
        ck(s == S_NODRV && !strstr(said, "Done") && way_out(s), "it stops in words");
        /* RDCUINS set the names free and wrote no file: the line still runs the program */
        settle();
        clear();
        key = ' ';
        s = start();
        ck(s == S_NODRV || (s == S_DRIVER && (version(0, 0) || version(1, 0))), "no mixed set loads after it either");
        /* there, and damaged */
        load_disk(&saved);
        mk(live, "", 0);
        clear();
        key = ' ';
        s = start();
        ck(s == S_DRIVER && version(0, 1) && !strstr(said, "Done"), "a file cut short is none");
        load_disk(&saved);
        mk(live, "", 0);
        fp_path(&plan, &plan.ent[i], 2, old);
        ck(held_clear(D) < 0 && look(old) && look(SELF), "nor for the next Setup");
    }
}

/* what the program cannot do: it says so, and nothing of the user's is lost */
static void cannot(void)
{
    static struct disk saved;
    static char big[FMAX];
    struct file *x;
    int i, n, s;

    for (i = 0; i < 2; i++) {
        make(i, 1, 300);
        x = look(CFG);
        strcpy(strstr(x->d, "DEVICE=" D), "DEVICE=E:\\RDCUSB\\RDCUDOX.SYS\r\n");
        x->size = strlen(x->d);
        settle();
        clear();
        strcpy(what, "a line that is not understood");
        s = start();
        ck(s == S_NODRV && version(0, 0) && look(SELF) && !autos && strstr(said, "Cannot finish: " CFG),
           "nothing changes, and it is said");
        ck(!held_clear(D) && !beside() && !look(SELF), "the next Setup takes the rest away");
        make(i, 1, 300);
        x = look(CFG);
        memset(x->d + x->size, ' ', FMAX - x->size);
        x->size = FP_BUF + 1;
        settle();
        clear();
        strcpy(what, "a CONFIG.SYS longer than is read at once");
        s = start();
        ck(!look(SELF) && version(1, 0), "the change is made");
    }
    make(1, 1, 300);
    x = look(W "\\PROGMAN.INI");
    memset(big, ' ', sizeof big);
    memcpy(big, x->d, x->size);
    n = x->size;
    mk(W "\\PROGMAN.INI", big, FP_BUF + 1);
    settle();
    clear();
    key = 27;
    strcpy(what, "a PROGMAN.INI that is too long");
    ck(start() == S_NODRV && version(1, 1) && strstr(said, "delete the group RDC USB by hand"), "the rest is done, and it is said");
    ck(size_of(W "\\PROGMAN.INI") == FP_BUF + 1 && !memcmp(look(W "\\PROGMAN.INI")->d, big, FP_BUF + 1) && n < FP_BUF,
       "and the file stays as it is");
    /* a new file that is shorter once it has its name */
    make(0, 1, 300);
    copy_disk(&saved, &now);
    clear();
    start();
    n = ren_n;
    for (i = 1; i <= n; i++) {
        load_disk(&saved);
        clear();
        short_at = i;
        key = ' ';
        sprintf(what, "rename %d leaves a byte out", i);
        s = start();
        for (x = f; x < f + now.n; x++)
            if (x->there && strstr(x->path, ".U$0"))
                break;
        /* where there was no such file before, it is taken for the user's */
        if (s == S_DRIVER && x == f + now.n && size_of(D "\\RDCUENH.386") == set[2].n - 1)
            skip = 2;
        ck((s == S_DRIVER && version(0, 1) && (skip == 2 || x < f + now.n)) || (okend(s) && version(1, 1)), "the old version is back");
        skip = -1;
    }
}

/* a write that the disk took wrong and called good */
static void wrong(void)
{
    static struct disk saved;
    long i, n;
    int m, s;

    for (m = 0; m < 2; m++) {
        make(m, 1, 700);
        copy_disk(&saved, &now);
        clear();
        start();
        n = puts_n;
        for (i = 1; i <= n; i++) {
            load_disk(&saved);
            clear();
            wrong_at = i;
            s = start();
            sprintf(what, "%s, write %ld of %ld goes wrong", mname[m], i, n);
            ck(version(1, 1) || (s == S_DRIVER && version(0, 1)) || (strstr(said, "Press") && !strstr(said, "Done.")),
               "it is seen and said");
        }
    }
}

/* which lines of CONFIG.SYS are the driver's */
static void lines(void)
{
    static const char *const in[] = { "DEVICE=C:\\OTHER.SYS /LOG=C:\\RDCUDOX.SYS", "REM DEVICE=C:\\RDCUSB\\RDCUDOX.SYS",
        "INSTALL=C:\\RDCUSB\\RDCUDOX.SYS", "DEVICE=C:\\RDCUSB\\XRDCUDOX.SYS", "DEVICE=C:\\RDCUDOX.SYS\\A.SYS",
        "DEVICEFOO=C:\\RDCUSB\\RDCUDOX.SYS", "DEVICE=C:\\OTHER\\RDCUDOX.SYS", "DEVICE=D:\\RDCUSB\\RDCUDOX.SYS",
        "DEVICE=C:\\RDCUSB\\RDCUDOX.SYSX", " ;DEVICE=C:\\RDCUSB\\RDCUDOX.SYS",
        "1?DEVICE=C:\\RDCUSB\\RDCUDOX.SYS /Q", " devicehigh /L:1,9072;2,3 = c:\\rdcusb\\rdcudox.sys",
        "DEVICE?=\\RDCUSB\\RDCUDOX.SYS", "device\tc:/rdcusb/rdcudox.sys/q",
        "DEVICE = ,;\t C:\\RDCUSB\\RDCUDOX.SYS,/Q", "DEVICE;C:\\RDCUSB\\RDCUDOX.SYS;", "DEVICE=RDCUSB\\RDCUDOX.SYS",
        "DEVICE=\"C:\\RDCUSB\\RDCUDOX.SYS\"" };
    int i, m, end;

    for (m = 0; m < 2; m++)
        for (i = 0; i < (int)(sizeof in / sizeof in[0]); i++)
            for (end = 0; end < 2; end++) {
                struct file *c;
                char *t, want[100];
                unsigned base;

                make(m, 1, 300);
                c = look(CFG);
                base = c->size;
                strcpy(c->d + base, in[i]);
                if (!end)
                    strcat(c->d + base, "\r\n");
                c->size = base + strlen(c->d + base);
                settle();
                clear();
                sprintf(what, "%s, %s", mname[m], in[i]);
                ck(okend(start()) && version(1, 0), "the change is made");
                c = look(CFG);
                c->d[c->size] = 0;
                strcpy(want, in[i]);
                if (i > 9) {
                    if (m)
                        want[in[i][0] == ' '] = ';';
                    else {
                        t = strstr(want, "DOX.");
                        t ? (t[2] = 'S') : (strstr(want, "dox.")[2] = 's');
                    }
                }
                ck(!strncmp(c->d + base, want, strlen(want)) && strlen(c->d + base) == strlen(want) + 2 * !end,
                   i > 9 ? "gets its byte, and that alone" : "stays as it was");
            }
    own_last = 0;
    make(1, 1, 300);
    clear();
    strcpy(what, "the user's own LASTDRIVE=Z");
    ck(start() == S_NOLINE && version(1, 1), "stays");
    own_last = 1;
    /* LASTDRIVE: Z alone, and only in a removal that says Setup added it */
    for (i = 0; i < 5; i++) {
        static const char *const l[] = { "LASTDRIVE=Y", "LASTDRIVE=ZZ", "XLASTDRIVE=Z", "LASTDRIVEZ", "LASTDRIVE=Z:" };
        struct file *c;
        make(1, 1, 300);
        c = look(CFG);
        /* Setup's own out of the way: the one to be looked at is the first */
        c->d[c->size] = 0;
        memcpy(strstr(c->d, "lastdrive"), "rem drive", 9);
        strcpy(c->d + c->size, l[i]);
        c->size += strlen(l[i]);
        settle();
        clear();
        strcpy(what, l[i]);
        ck(start() == S_NOLINE && look(CFG)->d[strlen(oldcfg)] == (i == 4 ? ';' : l[i][0]), "only Z is turned off");
    }
}

static void names(void)
{
    static const struct ed_hold held = { 0 };
    int i, w, k;
    char p[FP_PATH], s[PMAX + 4], l[PMAX];
    struct fp_ent e;

    ed_hold = &held;            /* the staged names are those of a run for the next start */
    make(0, 1, 700);
    memset(&e, 0, sizeof e);
    e.win = 2;
    for (i = 0; i < fp_nnames; i++)
        for (k = 0; k < i; k++)
            if (fp_names[i].kind == fp_names[k].kind) {
                e.name = (unsigned char)i;
                fp_path(&plan, &e, 2, p);
                e.name = (unsigned char)k;
                fp_path(&plan, &e, 2, l);
                sprintf(what, "%s", p);
                ck(strcmp(p, l) != 0, "no two files of a folder have one rollback name");
            }
    for (i = 0; i < fp_nnames; i++) {
        e.name = (unsigned char)i;
        fp_path(&plan, &e, 0, l);
        sprintf(what, "%s", l);
        ck(strlen(l) < FP_PATH, "the path fits");
        /* the installer's journal knows each name but the group files and Setup's pages */
        if (!strstr(l, ".GRP") && !strstr(l, "MANUALS"))
            ck(tx_name_ok(l), "is a name of the installer's");
        for (w = 1; w < 3; w++) {
            fp_path(&plan, &e, w, p);
            f_stage(s, l, w == 1 ? "$$$" : "RD$");
            ck(!strcmp(p, s), "the staged and rollback names are the installer's");
        }
        ck(fp_find(fp_names[i].name, fp_names[i].kind) == i, "is in the list once");
    }
    /* every name a transaction may record, but IOS.INI's, which only Windows 95 and later have */
    for (i = 0; tx_any[i]; i++)
        if (strncmp(tx_any[i], "IOS.", 4)) {
            sprintf(what, "%s", tx_any[i]);
            ck(fp_find(tx_any[i], FK_DIR) >= 0 || fp_find(tx_any[i], FK_WIN) >= 0 || fp_find(tx_any[i], FK_SYS) >= 0,
               "is in the list");
        }
    for (i = 0; i < 2; i++) {
        plan.fdos = (unsigned char)i;
        fp_cfg_path(&plan, 1, p);
        f_stage(s, i ? "C:\\FDCONFIG.SYS" : CFG, "$$$");
        ck(!strcmp(p, s), "the startup file's staged name");
    }
    ed_hold = NULL;
}

static int put_dir(const char *d, int win)
{
    static char img[TMPL];
    make(0, 1, 300);
    memset(win ? plan.win[2] : plan.dir, 0, FP_DIR);
    strncpy(win ? plan.win[2] : plan.dir, d, FP_DIR);
    kit_image(img);
    return fp_put(img, TMPL, &plan);
}

static void plans(void)
{
    static const char *const no[] = { "", "C:", "C:\\", "C:RDCUSB", "\\RDCUSB", "c:\\RDCUSB", "C:\\RDCUSB\\", "C:\\A\\..\\B",
        "C:\\*", "C:\\A?", "C:\\A B", "C:\\NINELETTR", "C:\\A.LONG", "C:\\A.", "C:\\.A", "C:\\A\\\\B", "C:\\A/B", "C:\\A.B.C",
        "1:\\A", "C:\\A\x82", "C:\\A=B", "C:\\Rdcusb",
        "C:\\AAAAAAAA\\AAAAAAAA\\AAAAAAAA\\AAAAAAAA\\AAAAAAAA\\AAAAAAAA\\AAAAAAAAA" };
    unsigned i;
    static char img[TMPL];

    for (i = 0; i < sizeof no / sizeof no[0]; i++) {
        sprintf(what, "folder '%s'", no[i]);
        ck(put_dir(no[i], 0) && put_dir(no[i], 1), "is refused");
    }
    strcpy(what, "folders");
    ck(!put_dir("D:\\A.B\\USB", 0) && !put_dir("D:\\WIN31.OLD", 1), "plain ones are taken");
#define NO(set, s) make(0, 1, 700); set; kit_image(img); ck(fp_put(img, TMPL, &plan) != 0, s)
    NO(plan.n = FP_ENTS + 1, "too many files");
    NO(plan.boot = 'c', "a drive's letter");
    NO(plan.ent[1].name = (unsigned char)fp_nnames, "a name past the list");
    NO(plan.ent[1].act = 9, "an act past the list");
    NO(plan.ent[1].nsize = FP_NONE, "a new file that is none");
    NO(plan.ent[8].osize = FP_NONE, "a file to delete that is not there");
    NO(plan.ent[1].flags = FF_GRP, "a new file taken for a group's");
    NO(plan.ent[4].win = FP_WINS, "a Windows past the list");
    NO(plan.ent[4].win = 3, "a Windows with no folder");
    NO(plan.ent[7] = plan.ent[6], "one file twice");
    NO(strcpy(plan.win[2], "C:\\W"); strcpy(plan.dir, "C:\\W\\SYSTEM"); plan.ent[0].name = (unsigned char)
       fp_find("RDCUMOUS.DRV", FK_DIR), "the installation folder a SYSTEM folder");
    NO(plan.ent[6].act = FA_GROUP; plan.ent[6].win = 255; plan.ent[6].arg = (unsigned char)fp_find("RDCUSB.GRP", FK_WIN),
       "a group's line in another file");
    NO(plan.ent[5].act = FA_GROUP; plan.ent[5].arg = (unsigned char)fp_find("SYSTEM.INI", FK_WIN), "a group that is none");
    make(0, 1, 700);
    memset(img, 1, sizeof img);
    ck(fp_put(img, TMPL, &plan) != 0, "no place for the plan");
    kit_image(img);
    memcpy(img + 7900, FP_SIG "\0\0", 10);
    ck(fp_put(img, TMPL, &plan) == 0, "a mark with no room behind it is none");
}

/* rdcuedit.c's warnings; the names' test alone uses that file */
void warn(const char *msg, const char *arg) { printf(msg, arg); }

/* ---------------------------------------------------------------- the run of Setup before it */

#define KIT "C:\\DL\\KIT.SYS"
static const char *const one_win[] = { W };
static int with_text;           /* the run makes a new CONFIG.SYS */
static int left_1;              /* the cut left a waiting file */

static void before_m(int m, int lines, int pad)
{
    static char t[TMPL];

    installed(m, lines, pad);
    kit_image(t);
    mk(KIT, t, TMPL);
    settle();
}

static void before(int lines, int pad) { before_m(0, lines, pad); }

/* path's new text staged as Setup does it, then taken */
static int staged(const char *live, const char *stg, const char *b, unsigned n)
{
    int h = fd_make(stg), r;

    if (h < 0)
        return -1;
    r = fd_write(h, b, n);
    if (fd_close(h) || r || memcmp(look(stg)->d, b, n)) {
        fd_del(stg);            /* Setup reads each back as it writes it */
        return -1;
    }
    return held_take(1, &live);
}

/* Setup's own swap of CONFIG.SYS, by two renames with what it does where the second fails */
static int publish(const char *path)
{
    if (fd_flush() || fd_attr(path, 0) || fd_rename(path, "C:\\CONFIGS.RD$"))
        return -1;
    if (fd_flush() || fd_rename("C:\\CONFIGS.$$$", path)) {
        fd_rename("C:\\CONFIGS.RD$", path);
        fd_flush();
        return -1;
    }
    fd_flush();
    fd_attr(path, 0x21);
    fd_del("C:\\CONFIGS.RD$");
    fd_flush();
    return 0;
}

static int seen_right;
static struct { TEXT *was, *config; } joining;
static int same_files;          /* Setup's files are the ones there are */

static int setup(void)
{
    static char b[FMAX];
    char live[FP_PATH], stg[FP_PATH];
    int i, k = 0, r = 0;

    if (held_start('C', 0, D, one_win, 1))
        return -1;
    if (mode) {
        r = held_group(W, W "\\RDCUSB.GRP");
        held_off(1, 1);
    }
    for (i = 0; i < NSET && !r; i++) {
        struct file *x;

        if (mode && !set[i].o)
            continue;
        fp_path(&plan, &plan.ent[k], 0, live);
        fp_path(&plan, &plan.ent[k], 1, stg);
        if (same_files && plan.ent[k].act == FA_DEL) {
            k++;
            continue;
        }
        if (plan.ent[k++].act == FA_DEL) {
            r = held_drop(live) != 1;
            if (!r)
                seen_right &= !look(held_seen(live));
            continue;
        }
        if (i == 5) {           /* a text written twice in one run */
            body(b, i, 5, 1000);
            r = staged(live, stg, b, 1000);
        }
        if (same_files) {
            x = look(live);
            if (x)
                r = staged(live, stg, x->d, x->size);
            continue;
        }
        body(b, i, 1, set[i].n);
        r = r || staged(live, stg, b, set[i].n);
        if (!r) {
            x = look(held_seen(live));
            seen_right &= x && x->size == (unsigned)set[i].n && !memcmp(x->d, b, x->size);
        }
    }
    if (joining.was) {
        TEXT *want = NULL;
        FILE *g = fopen("part.txt", "wb");

        /* the text to save, as setup_ini has it from the join */
        joining.config = held_lap(joining.was, joining.config, &want, D);
        ck(g && !t_write(joining.config, g), "the joined text written");
        if (g)
            fclose(g);
        g = fopen("part.txt", "rb");
        if (g) {
            newcfg[fread(newcfg, 1, sizeof(newcfg) - 1, g)] = 0;
            fclose(g);
        }
        if (want)
            t_free(want);
        t_free(joining.config);
    }
    if (with_text)
        r = r || staged(CFG, "C:\\CONFIGS.$$$", newcfg, strlen(newcfg));
    if (r) {
        held_abort();
        return -1;
    }
    return held_commit(KIT, nlines, publish);
}

/* a new program: rdcuheld.c's own data as at a start, the disk as it is */
static void anew(void)
{
    static struct disk d;

    copy_disk(&d, &now);
    settle();
    clear();
    held_abort();
    load_disk(&d);
    clear();
}

/* the disk after Setup, whatever became of it */
static void after_setup(int asked_for)
{
    static struct disk d;
    int s;

    if (!look(CFG)) {           /* between the two renames of a new text: the next Setup's to settle */
        ck(with_text && look("C:\\CONFIGS.RD$"), "CONFIG.SYS is there, or its old copy");
        strcpy(look("C:\\CONFIGS.RD$")->path, CFG);
        look(CFG)->attr = 0x21;
        settle();
    }
    copy_disk(&d, &now);
    s = start();
    ck(s == S_DRIVER || okend(s), "the driver loads, or is gone");
    if (version(1, 0) && !look(SELF)) {
        ck((ends() == 1), "the new version is in");
        ck(beside() <= with_text, "nothing is left beside it");
        return;
    }
    load_disk(&d);
    ck(!asked_for, "what was asked for is done");
    ck(version(0, 1), "or the old version is there whole");
    ck(held_clear(D) == 0, "the next Setup takes the rest away");
    ck(!look(SELF), "the program too");
    /* one that Setup was writing is its own notes' (rdcuedit.c) */
    ck(beside() <= 1, "all of it");
    if (left_1) {
        int w;
        for (w = 0; w < now.n; w++)
            ck(!f[w].there || !strstr(f[w].path, "$$1"), "each waiting file has its owner");
    }
    ck(version(0, 1), "and leaves the old version");
}

static TEXT *text_in(const char *s)
{
    FILE *g = fopen("part.txt", "wb");
    TEXT *t = t_new();

    ck(g != NULL, "a text for the join");
    if (g) {
        fputs(s, g);
        fclose(g);
        ck(!t_load(t, "part.txt"), "and read");
    }
    return t;
}

static int count_of(const char *s, const char *what)
{
    int n = 0;

    for (; (s = strstr(s, what)) != NULL; s++)
        n++;
    return n;
}

/* Setup's own join of the two texts to the plan: a part's line that stands in two menu blocks,
   behind blanks, changes its switch; the start makes it, or takes the change back where one of
   the two was edited */
static void part_joined(void)
{
#define PART_WAS "DEVICE=" D "\\RDCULAP.SYS /SERIAL:COM1,elo\r\n"
    static const char old[] = "[a]\r\n  " PART_WAS "[b]\r\n  " PART_WAS;
    static const char new_[] = "[a]\r\n  DEVICE=" D "\\RDCULAP.SYS /NOTP\r\n[b]\r\n  DEVICE=" D
                               "\\RDCULAP.SYS /NOTP\r\n";
    int edited;

    for (edited = 0; edited < 2; edited++) {
        TEXT *was, *config;
        struct file *c;

        with_text = 1;
        seen_right = 1;
        before(1, 100);
        sprintf(what, "a part's line in two blocks, edited %d", edited);
        c = look(CFG);
        memcpy(c->d + c->size, old, strlen(old));
        c->size += (unsigned)strlen(old);
        settle();
        clear();
        c->d[c->size] = 0;
        was = text_in(c->d);
        strcat(newcfg, new_);
        config = text_in(newcfg);
        /* the plan of the run that follows, its flips from the join */
        joining.was = was;
        joining.config = config;
        ck(setup() == 0, "Setup asks for the next start");
        joining.was = NULL;
        c = look(CFG);
        c->d[c->size] = 0;
        ck(count_of(c->d, "  " PART_WAS) == 2 && count_of(c->d, "  ;EVICE=" D "\\RDCULAP.SYS /NOTP") == 2,
           "the new lines wait beside the old");
        if (edited) {
            char *p = strstr(c->d, "  " PART_WAS);

            p[2 + strlen(PART_WAS) - 4] ^= 1;    /* one of the two old lines */
        }
        settle();
        clear();
        key = ' ';
        ck(start() == S_DRIVER, "the driver starts");
        c = look(CFG);
        c->d[c->size] = 0;
        if (!edited)
            ck(count_of(c->d, "  DEVICE=" D "\\RDCULAP.SYS /NOTP") == 2 &&
               count_of(c->d, "  ;EVICE=" D "\\RDCULAP.SYS /SERIAL:COM1,elo\r\n") == 2 && version(1, 0), "both are switched");
        else
            ck(count_of(c->d, "  ;EVICE=" D "\\RDCULAP.SYS /NOTP") == 2 && version(0, 0), "nothing is switched");
        t_free(was);
    }
    /* the part taken out and no file different: the lines that go still make a change */
    {
        TEXT *was, *config;
        struct file *c;

        with_text = 1;
        same_files = 1;
        before(1, 100);
        sprintf(what, "only lines of the part's go, and no file differs");
        c = look(CFG);
        memcpy(c->d + c->size, old, strlen(old));
        c->size += (unsigned)strlen(old);
        settle();
        clear();
        c->d[c->size] = 0;
        was = text_in(c->d);
        strcpy(newcfg, c->d);
        *strstr(newcfg, "[a]\r\n") = 0;
        strcat(newcfg, "[a]\r\n[b]\r\n");
        config = text_in(newcfg);
        joining.was = was;
        joining.config = config;
        ck(setup() == 0, "Setup asks for the next start");
        joining.was = NULL;
        settle();
        clear();
        key = ' ';
        ck(start() == S_DRIVER, "the driver starts");
        c = look(CFG);
        c->d[c->size] = 0;
        ck(count_of(c->d, "  ;EVICE=" D "\\RDCULAP.SYS /SERIAL:COM1,elo") == 2 && !count_of(c->d, "  " PART_WAS),
           "both lines are switched off");
        same_files = 0;
        t_free(was);
    }
    with_text = 0;
    remove("part.txt");
}

static void setups(int m, int lines, int pad, int text)
{
    static struct disk disk, ran;
    long n, c, i;
    int r, k;

    with_text = text;
    before_m(m, lines, pad);
    if (text)
        strcat(newcfg, "FILES=30\r\n");
    copy_disk(&disk, &now);
    clear();
    seen_right = 1;
    sprintf(what, "Setup, %s, %d lines, %d bytes, text %d", mname[m], lines, pad, text);
    rests = 0;
    ck(setup() == 0 && rests == 1 && !resting && !early, "Setup asks for the next start, after a pause");
    n = steps;
    c = calls;
    ck(seen_right, "the run reads its new files, and no file it deletes");
    ck(version(0, 0), "nothing is replaced yet");
    ck(!look(D "\\RDCUDOX.$$$"), "the note is gone");
    settle();
    clear();
    if (m) {
        /* Program Manager writes both as Windows ends */
        look(W "\\RDCUSB.GRP")->d[10] = '?';
        look(W "\\PROGMAN.INI")->d[look(W "\\PROGMAN.INI")->size++] = '\n';
    }
    after_setup(1);
    if (verbose)
        printf("%s: %ld writes, %ld calls\n", what, n, c);
    for (i = 1; i <= n; i++)
        for (k = 0; k < 4; k++) {
            int j;

            load_disk(&disk);
            clear();
            sprintf(what, "Setup, %s, %d lines, %d bytes, text %d, cut %ld of %ld, %d", mname[m], lines, pad, text, i, n, k);
            cut_at = i;
            cut_kind = k;
            if (!setjmp(cut))
                setup();
            ck(!twin, "no two files of one name");
            settle();
            {
                int w;
                for (w = 0; w < now.n; w++)
                    if (f[w].there && strstr(f[w].path, "$$1"))
                        break;
                left_1 = w < now.n;
            }
            anew();
            copy_disk(&ran, &now);
            for (j = 0; j < lines; j++) {
                load_disk(&ran);
                clear();
                line_no = j;
                if (look(CFG) && start() == S_DRIVER)
                    ck(version(0, 0) || version(1, 0), "each line of the menu finds one whole version");
            }
            load_disk(&ran);
            clear();
            if (look(CFG) && !version(0, 1)) {
                ck((ends() == 1), "what was asked for is done");
                continue;
            }
            after_setup(0);
        }
    for (k = 1; k <= 3; k++)
        for (i = 1; i <= c; i++) {
            load_disk(&disk);
            clear();
            sprintf(what, "Setup, %s, %d lines, %d bytes, text %d, failure %d at %ld of %ld", mname[m], lines, pad, text, k, i, c);
            fail_on = k;
            fail_at = i;
            r = setup();
            settle();
            anew();
            if (r)
                ck(look(CFG) ? version(0, 0) : text, "a run that failed changed nothing");
            if (look(CFG))
                look(CFG)->attr = 0x21;
            settle();
            if (look(CFG) && !version(0, 1))
                ck((ends() == 1), "what was asked for is done");
            else
                after_setup(0);
        }
    with_text = 0;
}

/* what Setup refuses, and what it finds of others */
static void refusals(void)
{
    static char b[FMAX];
    struct file *x;
    int i;

    strcpy(what, "refusals");
    clear();
    before(1, 100);
    ck(held_start('C', 0, D, one_win, 1) == 0, "a run begins");
    ck(held_own("c:\\rdcusb\\rdcudos.sys") && held_own(CFG) && !held_own("C:\\RDCUTX.LOG") &&
       !held_own("C:\\DL\\DOS\\RDCUDOS.SYS"), "its own files known");
    ck(!strcmp(held_seen(D "\\RDCUDOS.SYS"), D "\\RDCUDOS.SYS"), "a file not taken is read where it is");
    mk("C:\\OTHERF.$$1", "x", 1);
    ck(staged("C:\\OTHER.FIL", "C:\\OTHERF.$$$", "x", 1) < 0, "a file that is not in the list");
    held_abort();
    ck(look("C:\\OTHERF.$$1") != NULL, "no other's file deleted");
    before(1, 100);
    held_start('C', 0, D, one_win, 1);
    body(b, 0, 0, set[0].o);
    ck(!staged(D "\\RDCUDOS.SYS", D "\\RDCUDOSS.$$$", b, set[0].o) && held_commit(KIT, 1, publish) == 1,
       "nothing different, nothing asked");
    ck(version(0, 1) && !beside() && !look(SELF), "and nothing left");
    before(1, 100);
    held_start('C', 0, D, one_win, 1);
    ck(!staged(D "\\RDCUDOS.SYS", D "\\RDCUDOSS.$$$", "new", 3) && held_commit(KIT, 2, publish) < 0 &&
       !strcmp(held_what, CFG), "a line that RDCUDOX.SYS would not find");
    ck(version(0, 1) && !beside() && !look(SELF), "and nothing left");
    /* a file of another program under the waiting, the staged or the rollback name, or the program's */
    for (i = 0; i < 4; i++) {
        static const char *const n[] = { D "\\RDCUDOSS.$$1", D "\\RDCUDOSS.$$$", D "\\RDCUDOSS.RD$", D "\\RDCUDOX.$$$" };
        int r;

        before(1, 100);
        mk(n[i], "theirs", 6);
        r = held_start('C', 0, D, one_win, 1);
        if (!r)
            r = staged(D "\\RDCUDOS.SYS", D "\\RDCUDOSS.$$$", "new", 3) ? -1 : held_commit(KIT, 1, publish);
        if (r)
            held_abort();
        x = look(n[i]);
        ck(r < 0, "another's file stops the run");
        ck(x && !memcmp(x->d, "theirs", 6), "and stays");
        ck(version(0, 1), "nothing changed");
    }
    before_m(1, 1, 100);
    held_start('C', 0, D, one_win, 1);
    ck(held_group(W, W "\\MAIN.GRP") < 0 && held_group("C:\\OTHER", W "\\RDCUSB.GRP") < 0,
       "another group, another Windows");
    held_abort();
    before(1, 100);
    held_start('C', 0, D, one_win, 1);
    staged(D "\\RDCUDOS.SYS", D "\\RDCUDOSS.$$$", "new", 3);
    look(D "\\RDCUDOSS.$$1")->d[1] = '?';
    ck(held_commit(KIT, 1, publish) < 0 && version(0, 1), "a new file that the disk gives back wrong");
    before(1, 100);
    held_start('C', 0, D, one_win, 1);
    staged(D "\\RDCUDOS.SYS", D "\\RDCUDOSS.$$$", "new", 3);
    mk(D "\\RDCUDOSS.$$$", "theirs", 6);
    ck(held_commit(KIT, 1, publish) < 0 && look(D "\\RDCUDOSS.$$$") && version(0, 1) && beside() == 1,
       "another's file that came under the staged name stays");
    before(1, 100);
    held_start('C', 0, D, one_win, 1);
    staged(CFG, "C:\\CONFIGS.$$$", newcfg, strlen(newcfg) - 2);
    look(CFG)->d[2] = 'v';
    ck(held_commit(KIT, 1, publish) < 0 && look(CFG)->d[2] == 'v' && !beside(), "a CONFIG.SYS changed since");
    /* what waits finished, or taken back, by the DOS Setup, and the letters alone */
    before(2, 700);
    setup();
    clear();
    key = 27;
    held_finish(D);
    ck(version(1, 1) && !beside() && !look(SELF), "a change asked for is finished by the next Setup");
    before(2, 700);
    setup();
    clear();
    key = 27;
    look(W "\\SYSTEM.INI")->d[3] = '?';
    held_finish(D);
    skip = 5;
    ck(!beside() && version(0, 1) && look(W "\\SYSTEM.INI")->d[3] == '?', "or taken back");
    skip = -1;
    before(2, 700);
    setup();
    clear();
    look(SELF)->d[1500] ^= 1;
    ck((held_finish(D), 1) && version(0, 0), "a damaged one is not run");
    ck(!held_unask(D, 'C', 0) && version(0, 1), "its lines load the driver again");
    ck(held_unask(D, 'C', 0) < 0, "and none is left");
    /* one that is as the old file is, and is not of this change */
    before(1, 100);
    setup();
    clear();
    mk(D "\\RDCUDOSS.RD$", look(D "\\RDCUDOS.SYS")->d, look(D "\\RDCUDOS.SYS")->size);
    ck(held_clear(D) < 0 && look(D "\\RDCUDOSS.RD$") && look(SELF) && version(0, 0), "another's copy of the old file stays");
    before(1, 100);
    setup();
    clear();
    mk("C:\\OTHER\\RDCUDOX.SYS", look(SELF)->d, look(SELF)->size);
    ck(held_state(D) == HL_READY && held_state("C:\\OTHER") == HL_BROKEN, "a program copied from another folder is not this one's");
    /* a write of Setup's that the disk took wrong and called good */
    {
        static struct disk d;
        long k, n;
        int r;

        before(2, 700);
        copy_disk(&d, &now);
        clear();
        setup();
        n = puts_n;
        for (k = 1; k <= n; k++) {
            load_disk(&d);
            clear();
            wrong_at = k;
            r = setup();
            sprintf(what, "write %ld of Setup goes wrong", k);
            if (r)
                ck(version(0, 1) && !look(SELF), "the run stops, with nothing changed");
            else
                ck(ends() == 1, "or it does not matter");
        }
        /* a DOS box beside Setup writes CONFIG.SYS: no byte of it at a wrong place */
        load_disk(&d);
        clear();
        setup();
        n = opens;
        for (k = 1; k <= n; k++) {
            struct file *c;
            char *t;

            load_disk(&d);
            clear();
            meddle_at = k;
            setup();
            sprintf(what, "CONFIG.SYS written by another before open %ld of Setup", k);
            c = look(CFG);
            for (t = c->d; t < c->d + c->size - 12; t++)
                if (!strnicmp(t, "\\RDCUDOX.SYS", 12) && strncmp(t - 6, "REM D:", 6))
                    t[7] = (char)((t[7] & 0x20) | 'S');
            ck(c->size == strlen(oldcfg) + 10 && !memcmp(c->d + 10, oldcfg, c->size - 10), "is as they wrote it, but for the letters");
        }
    }
    /* old copies that could not be deleted at the end */
    {
        static struct disk whole_, d;
        long k, n;

        before(1, 100);
        setup();
        settle();
        copy_disk(&whole_, &now);
        clear();
        start();
        n = calls;
        for (k = 1; k <= n; k++) {
            load_disk(&whole_);
            clear();
            fail_on = 1;
            fail_at = k;
            start();
            copy_disk(&d, &now);
            sprintf(what, "call %ld fails, then the next Setup", k);
            if (!version(1, 1) || !look(SELF))
                continue;
            clear();
            ck(held_clear(D) == 0 && !beside() && !look(SELF) && version(1, 1), "the old copies left go");
        }
    }
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    setvbuf(stdout, NULL, _IONBF, 0);
    first_only = argc > 1 && !strcmp(argv[1], "-1");
    names();
    plans();
    checks3();
    damage();
    loops();
    last_copies();
    text_gone();
    lap_asked();
    part_lines();
    part_joined();
    long_cfg();
    removal_own();
    edited_since();
    edited_new();
    text_waits();
    group_kept();
    after();
    cannot();
    lines();
    refusals();
    cuts(0, 1, 100, 1);
    cuts(0, 2, 700, 0);
    cuts(1, 1, 100, 1);
    group_line = "Group2 = C:\\WINDOWS\\RDCUSB.GRP ";
    cuts(1, 1, 100, 0);
    group_line = "\t group2\t=\t\"c:\\windows\\rdcusb.grp\"";
    cuts(1, 1, 100, 0);
    group_line = "Group2=RDCUSB.GRP";
    menu = 1;
    cuts(1, 2, 700, 0);
    menu = 0;
    fdos_close = 1;
    cuts(0, 1, 100, 0);
    cuts(1, 1, 100, 0);
    fdos_close = 0;
    failures(0, 2, 700);
    failures(1, 2, 700);
    both(0);
    both(1);
    wrong();
    late();
    setups(0, 1, 100, 0);
    setups(0, 2, 700, 0);
    setups(0, 2, 700, 1);
    setups(1, 2, 700, 0);
    printf("doxtest: %d checks, %d failures\n", checks, bad_n);
    return bad_n != 0;
}
