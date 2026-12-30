/*
 * rdcudox.c - the steps of RDCUDOX.SYS (rdcudox.h; design record 0053, section 12): check, decide,
 * swap, CONFIG.SYS, restart. Written so that it can be cut off after any write of the disk and
 * run again from the start. Of CONFIG.SYS it writes single bytes, each in its place, and no old
 * file is deleted before every new one is in. No DOS call here.
 */
#include "rdcudox.h"
#include "rdcugrpf.h"

/* every name this program touches; Setup's plan holds numbers into it, never a name: once a
   release has this program, a change of the list raises FP_VER */
const struct fp_name fp_names[] = {
    { "RDCUDOS.SYS", FK_DIR }, { "RDCUCORE.BIN", FK_DIR }, { "RDCUCD.SYS", FK_DIR },
    { "RDCUMOUS.DRV", FK_DIR }, { "RDCUWHL.EXE", FK_DIR }, { "RDCUSND.DRV", FK_DIR },
    { "RDCUBEEP.DRV", FK_DIR }, { "RDCUMIX.EXE", FK_DIR }, { "RDCUATST.EXE", FK_DIR },
    { "RDCUCAM.EXE", FK_DIR }, { "RDCUSND.VOL", FK_DIR }, { "RDCUTRDO.EXE", FK_DIR },
    { "RDCUBNCH.EXE", FK_DIR }, { "RDCUXFER.EXE", FK_DIR }, { "RDCUSERP.EXE", FK_DIR },
    { "RDCUGRP.EXE", FK_DIR }, { "RDCUTR16.EXE", FK_DIR }, { "RDCUTR12.EXE", FK_DIR },
    { "RDCUTRFS.EXE", FK_DIR }, { "OEMSETUP.INF", FK_DIR }, { "RDCUMKB.EXE", FK_DIR },
    { "RDCUBOOT.BIN", FK_DIR }, { "RDCUINS.EXE", FK_DIR }, { "RDCUUNI.EXE", FK_DIR },
    { "RDCUWAPI.COM", FK_DIR }, { "RDCUSBD.INI", FK_DIR }, { "RDCUSBD.RDU", FK_DIR },
    { "RDCUSBD.CRC", FK_DIR }, { "RDCUENH.386", FK_DIR }, { "RDCUW30.386", FK_DIR },
    { "RDCUENHB.386", FK_DIR }, { "RDCUW30B.386", FK_DIR }, { "RDCUBTB.386", FK_DIR },
    { "RDCUSB.TXT", FK_DIR }, { "RDCUINS.INI", FK_DIR }, { "RDCUINS.LOG", FK_DIR },
    { "RDCUCOMM.DRV", FK_DIR }, { "RDCUCSV.EXE", FK_DIR },
    { "RDCULAP.SYS", FK_DIR }, { "RDCULAP.BIN", FK_DIR }, { "RDCULAPI.MOD", FK_DIR },
    { "RDCULAPC.EXE", FK_DIR }, { "PLATDRV.SYS", FK_DIR }, { "PLATCORE.BIN", FK_DIR }, { "PLAT.386", FK_DIR },
    { "RDCULAP.386", FK_DIR },
    { "RDCULAP.INI", FK_DIR }, { "RDCULAP.NEW", FK_DIR }, { "RDCULAP.ANS", FK_DIR },
    { "RDCULAP.AN$", FK_DIR },
    { "INDEX.TXT", FK_MAN }, { "INSTALL.TXT", FK_MAN }, { "SWITCHES.TXT", FK_MAN },
    { "DOS.TXT", FK_MAN }, { "BOOT.TXT", FK_MAN }, { "WINDOWS.TXT", FK_MAN },
    { "SOUND.TXT", FK_MAN }, { "CAMERA.TXT", FK_MAN }, { "SERIAL.TXT", FK_MAN },
    { "DOCKS.TXT", FK_MAN }, { "LIMITS.TXT", FK_MAN },
    { "SYSTEM.INI", FK_WIN }, { "SYSTEM.RDU", FK_WIN }, { "WIN.INI", FK_WIN }, { "WIN.RDU", FK_WIN },
    { "PROGMAN.INI", FK_WIN }, { "PROGMAN.RDU", FK_WIN },
    { "RDCUSB.GRP", FK_WIN }, { "RDCUSB0.GRP", FK_WIN }, { "RDCUSB1.GRP", FK_WIN },
    { "RDCUSB2.GRP", FK_WIN }, { "RDCUSB3.GRP", FK_WIN }, { "RDCUSB4.GRP", FK_WIN },
    { "RDCUSB5.GRP", FK_WIN }, { "RDCUSB6.GRP", FK_WIN }, { "RDCUSB7.GRP", FK_WIN },
    { "RDCUSB8.GRP", FK_WIN }, { "RDCUSB9.GRP", FK_WIN },
    { "RDCUMOUS.DRV", FK_SYS }, { "RDCUSND.DRV", FK_SYS }, { "RDCUBEEP.DRV", FK_SYS },
    { "RDCUCOMM.DRV", FK_SYS }, { "RDCUCSV.EXE", FK_SYS },
    { "AUTOEXEC.BAT", FK_ROOT }, { "AUTOEXEC.RDU", FK_ROOT }, { "FDAUTO.BAT", FK_ROOT },
    { "FDAUTO.RDU", FK_ROOT }, { "CONFIG.RDU", FK_ROOT }, { "FDCONFIG.RDU", FK_ROOT }
};
const int fp_nnames = sizeof(fp_names) / sizeof(fp_names[0]);

/* ---------------------------------------------------------------- text */

static unsigned len(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

static char *add(char *to, const char *s)
{
    while (*s)
        *to++ = *s++;
    *to = 0;
    return to;
}

static char up(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

/* n characters of a and b alike, case aside; b is upper case */
static int same(const char *a, const char *b, unsigned n)
{
    while (n && up(*a) == *b) {
        a++;
        b++;
        n--;
    }
    return !n;
}

int fp_find(const char *name, int kind)
{
    int i;
    unsigned n = len(name);

    for (i = 0; i < fp_nnames; i++)
        if (fp_names[i].kind == kind && len(fp_names[i].name) == n && same(name, fp_names[i].name, n))
            return i;
    return -1;
}

/* ---------------------------------------------------------------- the plan */

/* a drive and plain names of eight and three characters, upper case, no slash at the end; the
   root is not one. It must end within the buffer, with room for the longest name behind it */
static int folder_ok(const char *d)
{
    int i, part = 0, ext = -1;

    if (d[0] < 'A' || d[0] > 'Z' || d[1] != ':' || d[2] != '\\')
        return 0;
    for (i = 3; i < FP_DIR && d[i]; i++) {
        char c = d[i];
        if (c == '\\') {
            if (!part || !ext)
                return 0;
            part = 0;
            ext = -1;
        } else if (c == '.') {
            if (!part || ext >= 0)
                return 0;
            ext = 0;
        } else if (c <= ' ' || c == '*' || c == '?' || c == ':' || c == '/' || c == '"' || c == '<' ||
                   c == '>' || c == '|' || c == '=' || c == ',' || c == ';' || c == '+' || (unsigned char)c > 126 ||
                   c != up(c)) {
            return 0;
        } else if (ext >= 0 ? ++ext > 3 : ++part > 8)
            return 0;
    }
    return i < FP_DIR && part && ext;
}

int fp_ok(const struct fp_plan *p)
{
    int i;

    for (i = 0; i < 8; i++)
        if (p->sig[i] != FP_SIG[i])
            return 0;
    if (p->ver != FP_VER || p->n > FP_ENTS || p->nflip > FP_FLIPS ||
        fp_crc(0, p, (unsigned)((const char *)&p->crc - (const char *)p)) != p->crc)
        return 0;
    if (p->boot < 'A' || p->boot > 'Z' || !folder_ok(p->dir))
        return 0;
    for (i = 0; i < p->n; i++) {
        const struct fp_ent *e = &p->ent[i];
        int k;

        if (e->name >= fp_nnames || e->act < FA_PUT || e->act > FA_GROUP)
            return 0;
        k = fp_names[e->name].kind;
        if ((k == FK_WIN || k == FK_SYS) && (e->win >= FP_WINS || !folder_ok(p->win[e->win])))
            return 0;
        if (e->act == FA_PUT && e->nsize == FP_NONE)
            return 0;
        if ((e->act == FA_DEL && e->osize == FP_NONE) || ((e->flags & FF_GRP) && e->act != FA_DEL))
            return 0;
        if (e->act == FA_GROUP && (e->name != fp_find("PROGMAN.INI", FK_WIN) ||
                                   e->arg < fp_find("RDCUSB.GRP", FK_WIN) || e->arg > fp_find("RDCUSB9.GRP", FK_WIN)))
            return 0;
    }
    return 1;
}

/* the name's staged or rollback form, as f_stage derives them (rdcuedit.c): the extension's first
   letter behind a name of fewer than eight characters, then $$$ or RD$. No two names of one folder
   have one form: a plan can hold any of them together */
static void derive(char *to, const char *name, int which)
{
    int n = 0;

    if (!which) {
        add(to, name);
        return;
    }
    while (name[n] && name[n] != '.') {
        to[n] = name[n];
        n++;
    }
    if (same(name, "FDCONFIG.RDU", 13) || same(name, "AUTOEXEC.RDU", 13))
        to[n - 1] = 'R';
    else if (n < 8 && name[n] && name[n + 1]) {
        to[n] = name[n + 1];
        n++;
    }
    if (same(name, "RDCULAP.INI", 12))
        to[n - 1] = 'J';                /* RDCULAPI.MOD has the I */
    if (same(name, "RDCULAP.AN$", 12))
        to[n - 1] = 'Q';                /* RDCULAP.ANS has the A */
    to = add(to + n, which == 1 ? ".$$$" : which == 2 ? ".RD$" : ".U$");
    if (which > 2) {
        to[0] = (char)('0' + which - 3);
        to[1] = 0;
    }
}

static char *root(const struct fp_plan *p, char *out)
{
    out[0] = p->boot;
    return add(out + 1, ":\\");
}

void fp_path(const struct fp_plan *p, const struct fp_ent *e, int which, char *out)
{
    int k = fp_names[e->name].kind;

    if (k == FK_ROOT)
        out = root(p, out);
    else {
        out = add(out, k == FK_WIN || k == FK_SYS ? p->win[e->win] : p->dir);
        out = add(out, k == FK_MAN ? "\\MANUALS\\" : k == FK_SYS ? "\\SYSTEM\\" : "\\");
    }
    derive(out, fp_names[e->name].name, which);
}

void fp_cfg_path(const struct fp_plan *p, int which, char *out)
{
    derive(root(p, out), p->fdos ? "FDCONFIG.SYS" : "CONFIG.SYS", which);
}

void fp_self(const struct fp_plan *p, char *out)
{
    add(add(out, p->dir), "\\" FP_FILE);
}

/* ---------------------------------------------------------------- files */

/* each with a value: the program's file holds all of its data, so that DOS gives it room
   for all of it (the build checks that _BSS is empty) */
static struct fp_plan *pl = 0;
static struct fp_state *ps = 0;
static char *fb = 0;            /* FP_BUF bytes */
char fp_bad[FP_PATH] = { 0 };   /* the file a step could not do */
#define bad fp_bad

static int fail(const char *path)
{
    add(bad, path);
    return -1;
}

/* 1 where path is size bytes with this CRC, 0 where not (not there included), -1 where it cannot be read */
static int is(const char *path, unsigned long size, unsigned long crc)
{
    unsigned long sz, c = 0;
    int h, n, r = fd_stat(path, &sz);

    if (r != FD_YES)
        return r;
    if (sz != size)
        return 0;
    if ((h = fd_open(path, 0)) < 0)
        return -1;
    while ((n = fd_read(h, fb, FP_BUF)) > 0) {
        c = fp_crc(c, fb, n);
        sz -= n;
    }
    if (fd_close(h) || n < 0 || sz)
        return -1;
    return c == crc;
}

/* CONFIG.SYS's own attributes, given back while the file is open and before the write that takes the
   file from this program, since no later start would do it */
static int seal = 0;

/* the byte at at of path, on the disk when it returns 0 and read back */
static int put_at(const char *path, unsigned long at, char c)
{
    char b = 0;
    int h = fd_open(path, 1), r;

    if (h < 0)
        return -1;
    r = (seal && fd_attr(path, pl->cattr)) || fd_seek(h, at) || fd_write(h, &c, 1);
    if (fd_close(h) || r || fd_flush() || (h = fd_open(path, 0)) < 0)
        return -1;
    r = fd_seek(h, at) || fd_read(h, &b, 1) != 1 || b != c;
    return fd_close(h) || r ? -1 : 0;
}

/* a byte of the state behind the plan */
static int mark(char *in, char v)
{
    char self[FP_PATH];

    *in = v;
    fp_self(pl, self);
    return put_at(self, pl->at + sizeof(*pl) + (in - &ps->begun), v);
}

/* the program's own file is whole and holds this plan: DOS has read all of it into memory, and a
   damaged one must stop here */
static int whole(void)
{
    char self[FP_PATH];
    unsigned long sz, at = 0, c = 0, pc = 0, end = pl->at + sizeof(*pl) + sizeof(*ps), k;
    int h, n = 0, i;

    fp_self(pl, self);
    if (fd_stat(self, &sz) != FD_YES || sz != pl->isize || (h = fd_open(self, 0)) < 0)
        return 0;
    while ((n = fd_read(h, fb, FP_BUF)) > 0) {
        i = 0;
        if (at < pl->at) {
            k = pl->at - at;
            i = k < (unsigned long)n ? (int)k : n;
            c = fp_crc(c, fb, i);
        }
        if (at + i < end && i < n) {
            k = end - at - i;
            if (k > (unsigned long)(n - i))
                k = n - i;
            if (at + i + k > end - sizeof(*ps)) {       /* less the state */
                unsigned long q = end - sizeof(*ps);
                pc = fp_crc(pc, fb + i, at + i < q ? (unsigned)(q - at - i) : 0);
            } else
                pc = fp_crc(pc, fb + i, (unsigned)k);
            i += (int)k;
        }
        c = fp_crc(c, fb + i, n - i);
        at += n;
    }
    if (fd_close(h) || n < 0 || at != pl->isize)
        return 0;
    return c == pl->icrc && pc == fp_crc(0, pl, sizeof(*pl));
}

/* ---------------------------------------------------------------- CONFIG.SYS */

static unsigned cn = 0;         /* the bytes of CONFIG.SYS in fb */

/* The whole lines of CONFIG.SYS that fit into fb, from at: 1 where more follows, 0 for the last,
   -1 where it cannot be read or a line is longer than fb.  Setup asks for nothing where the file
   is longer than fb, but one that the user has made longer since must still be settled */
static int cfg_window(const char *path, unsigned long at)
{
    unsigned long sz;
    unsigned want;
    int h, n;

    if (fd_stat(path, &sz) != FD_YES || at > sz || (h = fd_open(path, 0)) < 0)
        return -1;
    want = sz - at > FP_BUF ? FP_BUF : (unsigned)(sz - at);
    n = fd_seek(h, at) ? -1 : fd_read(h, fb, want);
    if (fd_close(h) || n != (int)want)
        return -1;
    cn = want;
    if (at + want == sz)
        return 0;
    while (cn && fb[cn - 1] != '\n')
        cn--;
    return cn ? 1 : -1;
}

/* what DOS takes between the words of a line */
static int gap(char c)
{
    return c == ' ' || c == '\t' || c == '=' || c == ',' || c == ';';
}

static const char OWN[] = "\\" FP_FILE, DRIVER[] = "\\RDCUDOS.SYS", CD[] = "\\RDCUCD.SYS",
                  LAP[] = "\\RDCULAP.SYS", PLAT[] = "\\PLATDRV.SYS";

/* the length of the path at fb[k], before e, where it is file in the installation folder: with or
   without the start drive, in any case and with either slash; 0 where it is another file */
static unsigned cfg_path(unsigned k, unsigned e, const char *file)
{
    unsigned from = k;
    const char *p = pl->dir + 3;

    if (e - k > 2 && fb[k + 1] == ':') {
        if (up(fb[k]) != pl->dir[0])
            return 0;
        k += 2;
    } else if (pl->dir[0] != pl->boot)
        return 0;
    if (k < e && (fb[k] == '\\' || fb[k] == '/'))
        k++;
    for (; *p || *file; k++) {
        char c = *p ? *p++ : *file++;

        if (k == e || (up(fb[k]) != c && !(c == '\\' && fb[k] == '/')))
            return 0;
    }
    return k == e || gap(fb[k]) || fb[k] == '/' || fb[k] == '"' ? k - from : 0;
}

static unsigned head = 0;       /* the first character of the line cfg_line found */

/* from i on, the next line that loads file: where its path ends, or 0. DEVICE or DEVICEHIGH, with
   their switches, FreeDOS's menu numbers and ? before or behind. file NULL: LASTDRIVE=Z */
static unsigned cfg_line(unsigned i, const char *file)
{
    unsigned k, e, n, high;

    for (; i < cn; i = e + 1) {
        for (e = i; e < cn && fb[e] != '\r' && fb[e] != '\n'; e++)
            ;
        for (k = i; k < e && (fb[k] == ' ' || fb[k] == '\t'); k++)
            ;
        head = k;
        if (k < e && fb[k] == ';')
            continue;           /* turned off */
        for (; k < e && (gap(fb[k]) || fb[k] == '?' || fb[k] == '!' || (fb[k] >= '0' && fb[k] <= '9')); k++)
            ;
        if (!file) {
            if (e - k < 11 || !same(fb + k, "LASTDRIVE", 9) || !gap(fb[k + 9]))
                continue;
            for (k += 9; k < e && gap(fb[k]); k++)
                ;
            if (k < e && up(fb[k]) == 'Z' && (k + 1 == e || gap(fb[k + 1]) || fb[k + 1] == ':'))
                return e;
            continue;
        }
        if (e - k < 7 || !same(fb + k, "DEVICE", 6))
            continue;
        k += 6;
        high = e - k > 4 && same(fb + k, "HIGH", 4);
        k += high * 4;
        if (fb[k] == '?')
            k++;
        if (k == e || !gap(fb[k]))
            continue;
        for (;;) {
            while (k < e && gap(fb[k]))
                k++;
            if (!high || k == e || fb[k] != '/')
                break;
            while (k < e && fb[k] != ' ' && fb[k] != '\t' && fb[k] != '=')
                k++;            /* a switch of DEVICEHIGH, its own commas and semicolons too */
        }
        if (k < e && fb[k] == '"')
            k++;
        if (k < e && (n = cfg_path(k, e, file)) != 0)
            return k + n;
    }
    return 0;
}

#define LETTER 5                /* RDCUDO[S].SYS or RDCUDO[X].SYS, from the end of the path */
#define OFF    ';'

/* 1 where the line that goes on from i holds the module's name: a PLATDRV.SYS line of the built-in
   part's, and not one the user added with another */
static int ours_plat(unsigned i)
{
    for (; i + 8 <= cn && fb[i] != '\r' && fb[i] != '\n'; i++)
        if (same(fb + i, "RDCULAPI", 8))
            return 1;
    return 0;
}

/* 1 where a menu block begins before i */
static int in_block(unsigned i)
{
    unsigned k;
    int start = 1;

    for (k = 0; k < i; k++) {
        if (start && fb[k] == '[')
            return 1;
        start = fb[k] == '\n' || (start && (fb[k] == ' ' || fb[k] == '\t'));
    }
    return 0;
}

/* every line that loads file changed by one byte: its letter to c, S or X, the case kept; or, for
   OFF, its first character, which makes a comment of the line. c 0: only counted.  For file NULL,
   LASTDRIVE=Z, only the one Setup writes: the first, before any menu block.  How many there
   were, or -1 */
static int cfg_set(const char *path, const char *file, char c)
{
    unsigned long from = 0;
    unsigned i, at;
    int n = 0, r, more;
    char v;

    do {
        if ((more = cfg_window(path, from)) < 0)
            return -1;
        for (i = 0; (i = cfg_line(i, file)) != 0;) {
            if ((file == PLAT && !ours_plat(i)) || (!file && (from || in_block(head))))
                continue;
            n++;
            if (c) {
                at = c == OFF ? head : i - LETTER;
                v = (char)(c == OFF ? c : c | (fb[at] & 0x20));
                seal = c != 'X';
                r = fd_attr(path, 0) || put_at(path, from + at, v) || (seal && fd_attr(path, pl->cattr));
                seal = 0;
                if (r)
                    return -1;
                fb[at] = v;
            }
            if (!file)
                return n;
        }
        from += cn;
    } while (more);
    return n;
}

/* The built-in part's lines. act 0: 0 where each has a line in CONFIG.SYS, on or off, else -1.
   act 1: each is made as the change leaves it, one byte a line; those that go are switched off
   before any that comes is switched on, so that no start has a driver of the part twice. 0 or -1.
   A line that the user has changed since is not one of them */
static int flips(const char *path, int act)
{
    unsigned long from;
    unsigned i, e, h;
    int k, on, more, seen[FP_FLIPS];
    char c, want;

    if (!pl->nflip)
        return 0;
    for (k = 0; k < pl->nflip; k++)
        seen[k] = 0;
    /* one look, or the lines that go and then those that come, each pass through the whole file */
    for (on = 0; on < (act ? 2 : 1); on++) {
        from = 0;
        do {
            if ((more = cfg_window(path, from)) < 0)
                return -1;
            for (i = 0; i < cn; i = e + 1) {
                for (e = i; e < cn && fb[e] != '\r' && fb[e] != '\n'; e++)
                    ;
                for (h = i; h < e && (fb[h] == ' ' || fb[h] == '\t'); h++)
                    ;
                for (k = 0; h < e && k < pl->nflip; k++) {
                    const struct fp_flip *f = &pl->flip[k];

                    if (!act) {
                        seen[k] += (fb[h] == OFF || (unsigned char)fb[h] == f->first) &&
                                   fp_crc(0, fb + h + 1, e - h - 1) == f->crc;
                        continue;
                    }
                    c = on ? OFF : (char)f->first;
                    want = on ? (char)f->first : OFF;
                    if (f->on != on || fb[h] != c || fp_crc(0, fb + h + 1, e - h - 1) != f->crc)
                        continue;
                    seal = 1;
                    c = (char)(fd_attr(path, 0) || put_at(path, from + h, want) || fd_attr(path, pl->cattr));
                    seal = 0;
                    if (c)
                        return -1;
                    fb[h] = want;
                    break;
                }
            }
            from += cn;
        } while (more);
    }
    /* more or fewer of them than Setup wrote: one was edited, added or taken out */
    for (k = 0; !act && k < pl->nflip; k++)
        if (seen[k] != pl->flip[k].lines)
            return -1;
    return 0;
}

#ifndef __SMALL__
/* for Setup, which reads the lines as this program will; the small model is RDCUDOX.SYS's alone */
unsigned fp_line(struct fp_plan *p, char *b, unsigned n, unsigned from)
{
    unsigned i;

    pl = p;
    fb = b;
    cn = n;
    i = cfg_line(from, OWN);
    return i ? i - LETTER : 0;
}
#endif

/* ---------------------------------------------------------------- the steps */

static const char NL[] = "\r\n";

static void say2(const char *a, const char *path, const char *b)
{
    fd_say(a);
    fd_say(path);
    fd_say(b);
}

static int no_driver(void)
{
    fd_say("Press a key to go on to DOS.\r\n");
    fd_key(60);
    return FR_DOS;
}

/* CONFIG.SYS is right: were it, or this program's end, not kept by the disk, a later run for this
   plan would find this note and not restart by itself */
static void note_restart(void)
{
    if (ps->again != 'R' && !mark(&ps->again, 'R'))
        ps->again = 0;          /* this run may */
}

/* the restart: at most once by itself for one plan. Were the disk to lose what was written, the
   program would run and restart again and again */
static int restart(int asked)
{
    int k;

    if (ps->again == 'R' || !asked) {
        fd_say("Press a key to restart the computer, or Esc to go on to DOS.\r\n");
        k = fd_key(60);
        /* with no key it restarts by itself, but not a second time */
        return k == 27 || (!k && ps->again == 'R') ? FR_DOS : FR_RESTART;
    }
    fd_say("The computer restarts now. Press Esc to go on to DOS.\r\n");
    return fd_key(5) == 27 ? FR_DOS : FR_RESTART;
}

/* a step failed that must be made good before anything loads the driver */
static int stuck(void)
{
    fd_say(NL);
    say2("Cannot finish: ", bad, ". USB does not work now.\r\n"
         "Restart the computer to try again. If this comes back, run RDCUINS\r\n"
         "from the USB DOS download.\r\n");
    return no_driver();
}

/* the staged files go, each only where it is Setup's. A text that is there under no other name gets
   its own: nobody has another copy of it */
static void unstage(void)
{
    char f[FP_PATH], live[FP_PATH];
    unsigned long sz;
    int i;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act != FA_PUT)
            continue;
        fp_path(pl, e, 1, f);
        if (is(f, e->nsize, e->ncrc) != 1)
            continue;
        fd_attr(f, 0);
        fp_path(pl, e, 0, live);
        if ((e->flags & FF_TEXT) && e->osize != FP_NONE && fd_stat(live, &sz) != FD_YES)
            fd_rename(f, live);
        else
            fd_del(f);
    }
}

/* the version there was is in place: it goes on */
static int go_back(const char *why)
{
    char cfg[FP_PATH], f[FP_PATH];

    unstage();
    fd_flush();
    fd_rest(FP_REST);
    fp_cfg_path(pl, 0, cfg);
    if (cfg_set(cfg, OWN, 'S') < 1) {
        fail(cfg);
        return stuck();
    }
    fd_say(NL);
    say2("USB DOS was not changed: ", bad, why);
    fd_say("Run Setup again.\r\n");
    note_restart();
    fp_self(pl, f);
    fd_del(f);
    fd_flush();
    /* time to read the message; with no key it restarts all the same, the first time */
    return restart(0);
}

/* before the change is decided: every file Setup prepared, and every file it started from */
static int check(const char **why)
{
    char f[FP_PATH];
    unsigned long sz;
    int i, r;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        fd_say(".");
        if (e->act == FA_GROUP)
            continue;
        if (e->act == FA_PUT) {
            *why = " cannot be read or is not whole.\r\n";
            fp_path(pl, e, 1, f);
            if (is(f, e->nsize, e->ncrc) != 1)
                return fail(f);
        }
        *why = " is there and is not Setup's.\r\n";
        fp_path(pl, e, 2, f);
        if (fd_stat(f, &sz) != FD_NO)
            return fail(f);
        *why = " was changed after Setup.\r\n";
        fp_path(pl, e, 0, f);
        r = fd_stat(f, &sz);
        if (r == FD_ERR)
            return fail(f);
        if (!(e->flags & FF_GRP) && ((r == FD_YES) != (e->osize != FP_NONE) ||
                                     (r == FD_YES && is(f, e->osize, e->ocrc) != 1)))
            return fail(f);
    }
    fp_cfg_path(pl, 0, f);
    *why = " cannot be written.\r\n";
    /* each line of the driver runs this program from now on, whichever the user chooses */
    if (cfg_set(f, DRIVER, 'X') < 0)
        return fail(f);
    *why = " has a line of the driver that is not understood.\r\n";
    if (cfg_set(f, OWN, 0) < 1)
        return fail(f);
    *why = " was changed after Setup.\r\n";
    if (flips(f, 0))
        return fail(f);
    return 0;
}

static int names3(const struct fp_ent *e, char *live, char *stg, char *old, int *l, int *s, int *o)
{
    unsigned long sz;

    fp_path(pl, e, 0, live);
    fp_path(pl, e, 1, stg);
    fp_path(pl, e, 2, old);
    *l = fd_stat(live, &sz);
    *s = e->act == FA_PUT ? fd_stat(stg, &sz) : FD_NO;
    *o = fd_stat(old, &sz);
    return *l == FD_ERR || *s == FD_ERR || *o == FD_ERR ? fail(live) : 0;
}

static int move(const char *from, const char *to)
{
    return fd_rename(from, to) || fd_flush() ? fail(from) : 0;
}

static int grp_read(void *h, unsigned at, void *b, unsigned n)
{
    return fd_seek(*(int *)h, at) || fd_read(*(int *)h, b, n) != (int)n ? -1 : 0;
}

/* the group file f holds Setup's items alone: Program Manager may have saved another since */
static int grp_ours(const char *f)
{
    int h = fd_open(f, 0), r;

    if (h < 0)
        return 0;
    r = grpf_kind(grp_read, &h, FP_GRP) == GRPF_OURS;
    return !fd_close(h) && r;
}

/* one file into its place, or out of it. All were looked at in this run (check): a run that was cut
   short is taken back, not gone on with */
static int swap(const struct fp_ent *e)
{
    char live[FP_PATH], stg[FP_PATH], old[FP_PATH];
    int l, s, o;

    if (names3(e, live, stg, old, &l, &s, &o))
        return -1;
    if (l == FD_YES && (e->flags & FF_GRP) && !grp_ours(live)) {
        fd_say(NL);
        say2("", live, " is kept: it holds other items.\r\n");
        return 0;
    }
    if (l == FD_YES && (fd_attr(live, 0) || move(live, old)))
        return fail(live);
    if (e->act == FA_DEL)
        return 0;
    if (move(stg, live))
        return -1;
    return fd_attr(live, e->attr) ? fail(live) : 0;
}

/* a file that is not Setup's keeps its content under a free name, which is said */
static int aside(const struct fp_ent *e, const char *f)
{
    char to[FP_PATH];
    unsigned long sz;
    int i;

    for (i = 0; i < FP_ASIDE; i++) {
        fp_path(pl, e, 3 + i, to);
        if (fd_stat(to, &sz) != FD_NO)
            continue;
        if (fd_attr(f, 0) || move(f, to))
            break;
        fd_say("\r\n");
        fd_say(f);
        fd_say(" was changed after Setup. It is now ");
        fd_say(to);
        fd_say(".\r\n");
        return 0;
    }
    return fail(f);
}

/* one file as it was. Whatever names are there: an unknown file never stops it */
static int unswap(const struct fp_ent *e)
{
    char live[FP_PATH], stg[FP_PATH], old[FP_PATH];
    int l, s, o, ours;

    if (names3(e, live, stg, old, &l, &s, &o))
        return -1;
    if (l == FD_YES && (o == FD_YES || e->osize == FP_NONE)) {
        ours = e->act == FA_PUT ? is(live, e->nsize, e->ncrc) : 0;
        if (ours < 0)
            return fail(live);
        if (ours && s == FD_NO) {
            if (fd_attr(live, 0) || move(live, stg))
                return fail(live);
            l = FD_NO;
        } else if (o == FD_YES) {
            if (aside(e, live))
                return -1;
            l = FD_NO;
        } else
            return 0;           /* there was no such file: this one is the user's */
    }
    if (o == FD_YES) {
        if (move(old, live))
            return -1;
        l = FD_YES;
    } else if (l == FD_YES && e->act == FA_PUT && s == FD_NO && e->osize != FP_NONE && is(live, e->osize, e->ocrc) != 1 &&
               (!(e->flags & FF_TEXT) || is(live, e->nsize, e->ncrc)))
        return fail(live);      /* the new one is in and the old one lost; an edited text is the user's */
    if (l != FD_YES)
        return 0;               /* back_all sees whether it should be there */
    return fd_attr(live, e->attr) ? fail(live) : 0;
}

/* the group's line of PROGMAN.INI made blank where it stands: Program Manager writes the file as
   Windows ends, so no text of it can be prepared */
static int ungroup(const struct fp_ent *e)
{
    char ini[FP_PATH], f[FP_PATH];
    struct fp_ent g = *e;
    unsigned long sz, sz2;
    unsigned i, a, d, n, k, full, nm;
    const char *v;
    int h, r, r2, in = 0;

    fp_path(pl, e, 0, ini);
    g.name = e->arg;
    fp_path(pl, &g, 0, f);
    full = len(f);
    nm = len(fp_names[e->arg].name);
    if ((r = fd_stat(ini, &sz)) == FD_NO)
        return 0;
    if (r != FD_YES || (h = fd_open(ini, 0)) < 0)
        return fail(ini);
    r = fd_read(h, fb, FP_BUF);
    if (fd_close(h) || r < 0)
        return fail(ini);
    if (fd_stat(f, &sz2) == FD_YES)
        return 0;               /* the group was kept */
    if (sz > FP_BUF) {          /* no Program Manager's: a line of it may be cut in two here */
        fd_say(NL);
        say2("", ini, " is too long to edit: delete the group RDC USB by hand.\r\n");
        return 0;
    }
    for (i = 0; r > 0 && i < (unsigned)r; i = a + n + 1) {
        a = i;
        for (n = 0; a + n < (unsigned)r && fb[a + n] != '\r' && fb[a + n] != '\n'; n++)
            ;
        for (k = 0; k < n && (fb[a + k] == ' ' || fb[a + k] == '\t'); k++)
            ;
        if (k < n && fb[a + k] == '[')
            in = n - k >= 8 && same(fb + a + k, "[GROUPS]", 8);
        if (!in || n - k < 7 || !same(fb + a + k, "GROUP", 5))
            continue;
        for (d = k += 5; k < n && fb[a + k] >= '0' && fb[a + k] <= '9'; k++)
            ;
        if (k == d)
            continue;
        while (k < n && (fb[a + k] == ' ' || fb[a + k] == '\t'))
            k++;
        if (k == n || fb[a + k] != '=')
            continue;
        for (k++; k < n && (fb[a + k] == ' ' || fb[a + k] == '\t' || fb[a + k] == '"'); k++)
            ;
        v = fb + a + k;
        for (d = n - k; d && (v[d - 1] == ' ' || v[d - 1] == '\t' || v[d - 1] == '"'); d--)
            ;
        if (!(d == full && same(v, f, full)) && !(d == nm && same(v, fp_names[e->arg].name, nm)))
            continue;
        for (k = 0; k < n; k++)
            fb[a + k] = ' ';
        if (fd_attr(ini, 0) || (h = fd_open(ini, 1)) < 0)
            return fail(ini);
        r2 = fd_seek(h, a) || fd_write(h, fb + a, n);
        if (fd_close(h) || r2)
            return fail(ini);
    }
    return fd_attr(ini, e->attr) ? fail(ini) : 0;
}

/* the way back is not whole, and the new version is: the swap goes on */
static int onward = 0;

/* 1 where every old file can come back. A text that is neither may be the user's since; but behind a
   swap that was done it is the new one, edited, and the old one is not there */
static int old_whole(void)
{
    char live[FP_PATH], stg[FP_PATH], old[FP_PATH];
    int i, l, s, o;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act == FA_GROUP || e->osize == FP_NONE || (e->flags & FF_GRP))
            continue;
        if (names3(e, live, stg, old, &l, &s, &o) ||
            (o != FD_YES && (l != FD_YES || (s != FD_YES && is(live, e->osize, e->ocrc) != 1 &&
              (ps->begun == 'D' || !(e->flags & FF_TEXT) || is(live, e->nsize, e->ncrc))))))
            return 0;
    }
    return 1;
}

/* 1 where every new file is there, staged or in its place; a text there may be the user's since */
static int new_whole(void)
{
    char live[FP_PATH], stg[FP_PATH], old[FP_PATH];
    int i, l, s, o;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act != FA_PUT)
            continue;
        if (names3(e, live, stg, old, &l, &s, &o) ||
            (s == FD_YES ? is(stg, e->nsize, e->ncrc) != 1 :
             l != FD_YES || (is(live, e->nsize, e->ncrc) != 1 &&
                             (!(e->flags & FF_TEXT) || is(live, e->osize, e->ocrc)))))
            return 0;
    }
    return 1;
}

/* one file into its place where some are in already: what is nobody's keeps its content */
static int swap_on(const struct fp_ent *e)
{
    char live[FP_PATH], stg[FP_PATH], old[FP_PATH];
    int l, s, o;

    if (names3(e, live, stg, old, &l, &s, &o))
        return -1;
    if (e->flags & FF_GRP)
        return o == FD_YES ? 0 : swap(e);
    if (l == FD_YES && (e->act == FA_DEL || s == FD_YES)) {
        if (o == FD_YES || is(live, e->osize, e->ocrc) != 1) {
            if (aside(e, live))
                return -1;
        } else if (fd_attr(live, 0) || move(live, old))
            return fail(live);
    }
    if (e->act == FA_DEL)
        return 0;
    if (s == FD_YES && move(stg, live))
        return -1;
    return fd_attr(live, e->attr) ? fail(live) : 0;
}

/* a staged file is still there: the swap is not done, whatever the note behind the plan says */
static int waiting(void)
{
    char f[FP_PATH];
    unsigned long sz;
    int i;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act != FA_PUT)
            continue;
        fp_path(pl, e, 1, f);
        if (fd_stat(f, &sz) != FD_NO && is(f, e->nsize, e->ncrc))
            return 1;
    }
    return 0;
}

/* every file is where the swap was to put it, as the disk now tells */
static int in_place(void)
{
    char f[FP_PATH];
    unsigned long sz;
    int i, r;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act == FA_GROUP)
            continue;
        fp_path(pl, e, 0, f);
        r = fd_stat(f, &sz);
        if (e->act == FA_PUT ? r != FD_YES || (sz != e->nsize && !(onward && (e->flags & FF_TEXT))) :
            r != FD_NO && !((e->flags & FF_GRP) && r == FD_YES && !grp_ours(f)))
            return fail(f);
    }
    return waiting() ? fail(pl->dir) : 0;
}

/* the swap was done, and since then a new file went or was damaged, by the user's hand, a disk or a
   Setup that began to put the old ones back: 1, with it in bad, where the change is not to stand; -1
   where it cannot be told. A text may be the user's since; one that is gone gets its old copy again,
   but for a removal's, whose old copy names drivers that go */
static int gone_since(void)
{
    char live[FP_PATH], stg[FP_PATH], old[FP_PATH];
    int i, l, s, o, r;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act != FA_PUT)
            continue;
        if (names3(e, live, stg, old, &l, &s, &o))
            return -1;
        if (!(e->flags & FF_TEXT)) {
            if ((r = is(live, e->nsize, e->ncrc)) == 1)
                continue;
            fail(live);
            return r ? -1 : 1;
        }
        if (l == FD_YES || e->osize == FP_NONE)
            continue;
        if (pl->off && old_whole())
            return fail(live) ? 1 : 0;
        if (o == FD_YES && (fd_attr(old, 0) || move(old, live) || fd_attr(live, e->attr)))
            return fail(live);
        fd_say(NL);
        say2("", live, o == FD_YES ? ": the old file is back.\r\n" : " is missing.\r\n");
    }
    return 0;
}

/* every new file is in. What is left to do deletes the old ones, and stops for nothing: 1 where
   something stayed */
static int tidy(void)
{
    char f[FP_PATH], live[FP_PATH];
    unsigned long sz;
    int i, left = 0;

    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act == FA_GROUP) {
            left |= ungroup(e) != 0;
            continue;
        }
        fp_path(pl, e, 2, f);
        if (fd_stat(f, &sz) == FD_NO)
            continue;
        fp_path(pl, e, 0, live);
        /* never the last good copy */
        if ((e->act == FA_PUT && fd_stat(live, &sz) != FD_YES) || fd_attr(f, 0) || fd_del(f)) {
            fd_say(NL);
            say2("Not deleted: ", f, NL);
            left = 1;
        }
    }
    if (pl->rmdir & 1) {
        add(add(f, pl->dir), "\\MANUALS");
        fd_rmdir(f);
    }
    fd_flush();
    return left;
}

/* the lines of a removed driver turned off, its own last; or the driver loaded again */
static int cfg_end(const char *path)
{
    /* the driver's letter last: until it is back, a cut start comes here again */
    if (!pl->off)
        return flips(path, 1) || cfg_set(path, OWN, 'S') < 1 ? -1 : 0;
    if (cfg_set(path, PLAT, OFF) < 0 || cfg_set(path, LAP, OFF) < 0 || cfg_set(path, CD, OFF) < 0 || (pl->lastd && cfg_set(path, 0, OFF) < 0))
        return -1;
    return cfg_set(path, OWN, OFF) < 1 ? -1 : 0;
}

/* every file as it was, the last one first; then looked at, as the disk now tells */
static int back_all(void)
{
    char f[FP_PATH];
    unsigned long sz;
    int i;

    for (i = pl->n; i > 0; i--)
        if (pl->ent[i - 1].act != FA_GROUP && unswap(&pl->ent[i - 1]))
            return -1;
    for (i = 0; i < pl->n; i++) {
        const struct fp_ent *e = &pl->ent[i];

        if (e->act == FA_GROUP)
            continue;
        fp_path(pl, e, 2, f);
        if (fd_stat(f, &sz) != FD_NO)
            return fail(f);
        fp_path(pl, e, 0, f);
        if (e->osize != FP_NONE && !(e->flags & FF_GRP) && fd_stat(f, &sz) != FD_YES)
            return fail(f);
    }
    return 0;
}

#ifndef __SMALL__
int fp_undo(struct fp_plan *p, struct fp_state *s, char *buf)
{
    pl = p;
    ps = s;
    fb = buf;
    bad[0] = 0;
    seal = 0;
    if (back_all())
        return -1;
    unstage();
    return fd_flush();
}
#endif

/* Setup's record of the built-in part says an asked change is not seen made (Done=2), written
   before the request: this run has made the change, so it says done (record 0058, section 8).
   Done=0 is an answer Setup could write no line for, and stays. One that cannot be written stays */
static void lap_made(void)
{
    char f[FP_PATH];
    int h, n, i;

    add(add(f, pl->dir), "\\RDCULAP.ANS");
    if ((h = fd_open(f, 0)) < 0)
        return;
    n = fd_read(h, fb, FP_BUF);
    fd_close(h);
    for (i = 0; i + 6 <= n; i++)
        if (same(fb + i, "DONE=2", 6)) {
            put_at(f, i + 5, '1');
            break;
        }
}

int fp_run(struct fp_plan *p, struct fp_state *s, char *buf)
{
    char f[FP_PATH];
    const char *why = "";
    int i, left, cut = 0;

    pl = p;
    ps = s;
    fb = buf;
    bad[0] = 0;
    seal = 0;
    onward = 0;
    fd_say("USB DOS: finishing the change made in Windows. Do not switch off.\r\n");
    if (!fp_ok(p) || !whole()) {
        fd_say(FP_FILE " is damaged, so USB does not work.\r\n"
               "Run RDCUINS from the USB DOS download.\r\n");
        return no_driver();
    }
    if (s->begun != 'B' && s->begun != 'D' && s->begun != 'U') {
        if (check(&why))
            return go_back(why);
        why = "";
        if (mark(&s->begun, 'B')) {
            /* it may be on the disk or not: the next start sees which */
            s->begun = 0;
            fp_self(p, f);
            fd_say(NL);
            say2("Cannot write ", f, ". USB does not work now.\r\n"
                 "Restart the computer to try again.\r\n");
            return no_driver();
        }
    }
    else if (s->begun != 'D' || waiting()) {
        /* the PC went off in the middle: the old version is whole beside the new one, or, where
           a copy of it was lost, the new one is */
        onward = !old_whole() && new_whole();
        bad[0] = 0;
        cut = s->begun != (onward ? 'B' : 'U');
    }
    if (s->begun == 'D' && !cut && (i = gone_since()) != 0) {
        if (i < 0 || !old_whole())
            return stuck();
        why = " is missing or damaged.\r\n";
        cut = 1;
    } else if (!onward && s->begun == 'U')
        why = "the change could not be finished.\r\n";
    else if (cut && !onward)
        why = "the PC was switched off or restarted too early.\r\n";
    if (cut && mark(&s->begun, (char)(onward ? 'B' : 'U'))) {
        fp_self(p, f);
        fail(f);
        return stuck();
    }
    if (s->begun == 'B') {
        for (i = 0; i < p->n; i++) {
            fd_say(".");
            if (p->ent[i].act != FA_GROUP && (onward ? swap_on(&p->ent[i]) : swap(&p->ent[i])))
                break;
        }
        /* one that cannot be put in: all of them out again */
        if (mark(&s->begun, (char)(i < p->n || in_place() ? 'U' : 'D'))) {
            fp_self(p, f);
            fail(f);
            return stuck();
        }
    }
    if (s->begun == 'U') {
        char what[FP_PATH];

        add(what, bad);
        if (back_all())
            return stuck();
        add(bad, what);
        return go_back(*why ? why : *bad ? " could not be put in place.\r\n" :
                       "a file could not be put in place.\r\n");
    }
    left = tidy();
    fd_rest(FP_REST);
    lap_made();             /* before the letter: a cut between them comes here again */
    fp_cfg_path(p, 0, f);
    if (cfg_end(f)) {
        fail(f);
        return stuck();
    }
    note_restart();
    fp_self(p, f);
    /* where something stayed, the next Setup finds it by the plan */
    if (!left)
        fd_del(f);
    if (p->rmdir & 2)
        fd_rmdir(p->dir);
    fd_flush();
    fd_say(NL);
    fd_say("Done. ");
    return restart(1);
}
