/*
 * rdcuheld.c - Setup's part of a change that RDCUDOX.SYS finishes at the next start (rdcuheld.h;
 * design record 0053, section 12.8). A new file waits as NAME.$$1 while the run may still write it
 * again, and as NAME.$$$, the name RDCUDOX.SYS looks for, once the run is done. RDCUDOX.$$$, the
 * note, names each before it is made, so that a run cut short leaves nothing without an owner.
 */
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "rdcuheld.h"

#define NOTE    "\\RDCUDOX.$$$"
#define NOTESIG "RDCUHELD"
#define HEAD    offsetof(struct fp_plan, ent)
#define IMGMAX  0xF000U
#define FP_LINES 16             /* the driver's lines in one startup file */

char held_what[FP_PATH];

static struct fp_plan pn;       /* the plan of this run, or the one of an earlier run looked at */
static struct fp_state ss;
static int on;
static int cfg_held;            /* the startup file's new text waits, */
static unsigned long osize, ocrc, nsize, ncrc;  /* made from this one, and as it is itself */
static int last;                /* the files have their last names */
static char *wk;                /* FP_BUF bytes */

static int bad(const char *path)
{
    strncpy(held_what, path, FP_PATH - 1);
    return -1;
}

static int room(void)
{
    if (!wk)
        wk = malloc(FP_BUF);
    return wk ? 0 : bad("");
}

static void roomless(void)
{
    free(wk);
    wk = NULL;
}

int held_on(void)
{
    return on;
}

/* the n bytes of path before its file's name are folder and sub */
static int in(const char *path, unsigned n, const char *folder, const char *sub)
{
    unsigned k = strlen(folder);

    return k + strlen(sub) == n && !strnicmp(path, folder, k) && !strnicmp(path + k, sub, n - k);
}

/* path as an entry: 1; 2 for the startup file; 0 for a file of another name or folder */
static int entry_of(const char *path, struct fp_ent *e)
{
    const char *b = strrchr(path, '\\');
    char cfg[FP_PATH];
    unsigned n;
    int i, k = -1;

    memset(e, 0, sizeof(*e));
    if (!b)
        return 0;
    fp_cfg_path(&pn, 0, cfg);
    if (!stricmp(path, cfg))
        return 2;
    n = (unsigned)(b++ - path);
    if (n == 2)
        k = (path[0] & ~0x20) == pn.boot ? fp_find(b, FK_ROOT) : -1;
    else if (in(path, n, pn.dir, ""))
        k = fp_find(b, FK_DIR);
    else if (in(path, n, pn.dir, "\\MANUALS"))
        k = fp_find(b, FK_MAN);
    for (i = 0; k < 0 && n > 2 && i < FP_WINS && pn.win[i][0]; i++) {
        e->win = (unsigned char)i;
        if (in(path, n, pn.win[i], ""))
            k = fp_find(b, FK_WIN);
        else if (in(path, n, pn.win[i], "\\SYSTEM"))
            k = fp_find(b, FK_SYS);
    }
    if (k < 0)
        return 0;
    e->name = (unsigned char)k;
    return 1;
}

static int find(const struct fp_ent *e)
{
    int i, kind = fp_names[e->name].kind;

    for (i = 0; i < pn.n; i++)
        if (pn.ent[i].name == e->name && pn.ent[i].act != FA_GROUP &&
            ((kind != FK_WIN && kind != FK_SYS) || pn.ent[i].win == e->win))
            return i;
    return -1;
}

/* e's file, or for NULL the startup file: which as for fp_path */
static void path_of(const struct fp_ent *e, int which, char *out)
{
    if (e)
        fp_path(&pn, e, which, out);
    else
        fp_cfg_path(&pn, which, out);
}

/* the name it waits under */
static void waits(const struct fp_ent *e, char *out)
{
    path_of(e, 1, out);
    out[strlen(out) - 1] = '1';
}

/* size and CRC-32 of path: 0, 1 where it is not there, -1 where it cannot be read */
static int print(const char *path, unsigned long *size, unsigned long *crc)
{
    unsigned long sz, c = 0;
    int h, n, r = fd_stat(path, &sz);

    *size = FP_NONE;
    *crc = 0;
    if (r != FD_YES)
        return r == FD_NO ? 1 : bad(path);
    if ((h = fd_open(path, 0)) < 0)
        return bad(path);
    *size = sz;
    while ((n = fd_read(h, wk, FP_BUF)) > 0) {
        c = fp_crc(c, wk, n);
        sz -= n;
    }
    if (fd_close(h) || n < 0 || sz)
        return bad(path);
    *crc = c;
    return 0;
}

static int matches(const char *path, unsigned long size, unsigned long crc)
{
    unsigned long s, c;

    return !print(path, &s, &c) && s == size && c == crc;
}

/* path deleted: 0 where it is confirmed gone */
static int gone(const char *path)
{
    unsigned long s;

    if (fd_stat(path, &s) == FD_NO)
        return 0;
    fd_attr(path, 0);
    return fd_del(path) || fd_stat(path, &s) != FD_NO ? bad(path) : 0;
}

static void drop_match(const char *path, unsigned long size, unsigned long crc)
{
    unsigned long s;

    if (fd_stat(path, &s) == FD_YES && matches(path, size, crc))
        gone(path);
}

/* e's staged or waiting file f goes, where it is as e has it. The new form of a file that is there
   under no other name is its last copy, and gets its name */
static int drop_staged(const struct fp_ent *e, const char *f)
{
    char live[FP_PATH], old[FP_PATH];
    unsigned long s;

    fp_path(&pn, e, 0, live);
    fp_path(&pn, e, 2, old);
    if (fd_stat(f, &s) != FD_YES || !matches(f, e->nsize, e->ncrc))
        return 0;
    if (e->osize == FP_NONE && ss.begun != 'D')
        return gone(f);                 /* there was no such file */
    if (!ss.begun && !(e->flags & FF_TEXT))
        return gone(f);                 /* one new program among old ones is worse than none */
    if (fd_stat(live, &s) == FD_YES)
        return gone(f);
    if (fd_stat(live, &s) != FD_NO || fd_stat(old, &s) != FD_NO)
        return 0;                       /* its old copy is there, or it cannot be told */
    if (fd_attr(f, 0) || fd_rename(f, live) || fd_flush())
        return bad(f);
    fd_say(live);
    fd_say(": the new file is in its place.\r\n");
    return 0;
}

static void note_path(char *out)
{
    strcat(strcpy(out, pn.dir), NOTE);
}

/* n bytes put behind the note's end, on the disk when it returns 0 */
static int note_add(const void *b, unsigned n)
{
    char f[FP_PATH];
    unsigned long at;
    int h, r;

    note_path(f);
    if (fd_stat(f, &at) != FD_YES || (h = fd_open(f, 1)) < 0)
        return bad(f);
    r = fd_seek(h, at) || fd_write(h, b, n);
    return fd_close(h) || r || fd_flush() ? bad(f) : 0;
}

int held_start(char boot, int fdos, const char *dir, const char *const *win, int nwin)
{
    char f[FP_PATH];
    int h, i, r;

    held_what[0] = 0;
    memset(&pn, 0, sizeof(pn));
    memset(&ss, 0, sizeof(ss));
    cfg_held = last = on = 0;
    nsize = 0;
    if (strlen(dir) >= FP_DIR || nwin > FP_WINS)
        return bad(dir);
    memcpy(pn.sig, NOTESIG, 8);
    pn.boot = boot;
    pn.fdos = (unsigned char)(fdos != 0);
    strcpy(pn.dir, dir);
    for (i = 0; i < nwin; i++) {
        if (strlen(win[i]) >= FP_DIR)
            return bad(win[i]);
        strcpy(pn.win[i], win[i]);
    }
    if (room())
        return -1;
    note_path(f);
    if ((h = fd_make(f)) < 0) {
        roomless();
        return bad(f);
    }
    r = fd_write(h, &pn, HEAD);
    if (fd_close(h) || r || fd_flush()) {
        bad(f);
        fd_del(f);
        roomless();
        return -1;
    }
    on = 1;
    return 0;
}

const char *held_seen(const char *path)
{
    static char name[4][FP_PATH];
    static int turn;
    struct fp_ent e;
    int i = -1, k;

    if (!on || last || (k = entry_of(path, &e)) == 0)
        return path;
    if (k == 2 ? !cfg_held : (i = find(&e)) < 0)
        return path;
    turn = (turn + 1) & 3;
    /* of a file to be deleted there is no such name, so that it is seen as gone */
    waits(k == 2 ? NULL : &pn.ent[i], name[turn]);
    return name[turn];
}

int held_own(const char *path)
{
    struct fp_ent e;

    return on && entry_of(path, &e) != 0;
}

/* a text that the user, Windows or a DOS box may write before the next start */
static int text_of(const struct fp_ent *e)
{
    const char *n = fp_names[e->name].name, *dot = strrchr(n, '.');
    int kind = fp_names[e->name].kind;

    return (kind == FK_WIN && !strcmp(dot, ".INI")) || !strcmp(dot, ".BAT") ||
           (kind == FK_DIR && !strcmp(n, "RDCUSBD.INI"));
}

/* the live file of a new entry as it is now */
static int look(struct fp_ent *e)
{
    char f[FP_PATH];
    unsigned long s, c;
    unsigned a = 0x20;

    fp_path(&pn, e, 0, f);
    if (print(f, &s, &c) < 0 || (s != FP_NONE && fd_getattr(f, &a)))
        return bad(f);
    e->osize = s;
    e->ocrc = c;
    e->attr = (unsigned char)(a & 0x27);
    e->flags = (unsigned char)(text_of(e) ? FF_TEXT : 0);
    return 0;
}

static void out_of_plan(int at)
{
    pn.n--;
    memmove(&pn.ent[at], &pn.ent[at + 1], (pn.n - at) * sizeof(pn.ent[0]));
}

int held_take(int n, const char *const *path)
{
    char s[FP_PATH], h[FP_PATH];
    struct fp_ent e, *t;
    unsigned long size, crc, x;
    int i, k, at;

    for (i = 0; i < n; i++) {
        if ((k = entry_of(path[i], &e)) == 0)
            return bad(path[i]);
        t = NULL;
        if (k == 1) {
            if ((at = find(&e)) < 0) {
                if (pn.n == FP_ENTS)
                    return bad(path[i]);
                if (look(&e))
                    return -1;
                waits(&e, h);
                /* there before this run, or another entry's: a name is never shared */
                if (fd_stat(h, &x) != FD_NO)
                    return bad(h);
                at = pn.n++;
                pn.ent[at] = e;                 /* act 0 until its file has the name */
            }
            t = &pn.ent[at];
        } else if (!cfg_held) {
            fp_cfg_path(&pn, 0, h);
            if (print(h, &osize, &ocrc))
                return bad(h);
            waits(NULL, h);
            if (fd_stat(h, &x) != FD_NO)
                return bad(h);
        }
        path_of(t, 1, s);
        waits(t, h);
        if (print(s, &size, &crc))
            return bad(s);
        if (t) {
            t->nsize = size;
            t->ncrc = crc;
            e = *t;
        } else {
            memset(&e, 0, sizeof(e));
            e.name = 0xFF;                      /* the startup file, in the note alone */
            e.nsize = nsize = size;
            e.ncrc = ncrc = crc;
        }
        /* each on the disk before the next, or two files could have one name */
        if (note_add(&e, sizeof(e)) || gone(h) || fd_flush() || fd_rename(s, h) || fd_flush())
            return bad(h);
        if (t)
            t->act = FA_PUT;
        else
            cfg_held = 1;
    }
    return 0;
}

int held_drop(const char *path)
{
    char f[FP_PATH];
    struct fp_ent e;
    int k = on ? entry_of(path, &e) : 0, at;

    if (!k)
        return 0;
    if (k == 2)
        return bad(path);
    if ((at = find(&e)) >= 0) {
        waits(&pn.ent[at], f);
        if (gone(f))
            return -1;
    } else {
        if (look(&e))
            return -1;
        if (e.osize == FP_NONE)
            return 1;
        if (pn.n == FP_ENTS)
            return bad(path);
        at = pn.n++;
        pn.ent[at] = e;
    }
    pn.ent[at].act = FA_DEL;
    pn.ent[at].nsize = FP_NONE;
    pn.ent[at].ncrc = 0;
    if (pn.ent[at].osize == FP_NONE)            /* made by this run alone */
        out_of_plan(at);
    return 1;
}

void held_flips(const struct fp_flip *f, int n)
{
    pn.nflip = (unsigned char)n;
    memcpy(pn.flip, f, n * sizeof(*f));
}

void held_off(int lastd, int folders)
{
    pn.off = 1;
    pn.lastd = (unsigned char)(lastd != 0);
    pn.rmdir = (unsigned char)(folders ? 3 : 0);
}

int held_group(const char *win, const char *grp)
{
    struct fp_ent g, e;
    char ini[FP_PATH];
    unsigned long s;
    int at;

    if (!on || strlen(win) + sizeof("\\PROGMAN.INI") > FP_PATH || entry_of(grp, &g) != 1 ||
        fp_names[g.name].kind != FK_WIN || fp_find("RDCUSB.GRP", FK_WIN) > g.name ||
        fp_find("RDCUSB9.GRP", FK_WIN) < g.name)
        return bad(grp);
    strcat(strcpy(ini, win), "\\PROGMAN.INI");
    if (entry_of(ini, &e) != 1 || pn.n == FP_ENTS)
        return bad(ini);
    if (fd_stat(ini, &s) != FD_YES || look(&e))
        return bad(ini);
    e.act = FA_GROUP;
    e.arg = g.name;
    e.flags = 0;
    pn.ent[pn.n++] = e;
    if (find(&g) >= 0)
        return 0;
    if (held_drop(grp) < 0)
        return -1;
    at = find(&g);
    if (at >= 0)
        pn.ent[at].flags = FF_GRP;
    return 0;
}

/* ---------------------------------------------------------------- the end of the run */

void held_abort(void)
{
    char f[FP_PATH], what[FP_PATH];
    int i;

    if (!on)
        return;
    memcpy(what, held_what, sizeof(what));
    for (i = 0; i <= pn.n; i++) {
        struct fp_ent *e = i < pn.n ? &pn.ent[i] : NULL;

        if (e ? e->act == FA_DEL || e->act == FA_GROUP : !cfg_held && !nsize)
            continue;
        waits(e, f);
        if (e ? e->act == FA_PUT : cfg_held)
            gone(f);
        path_of(e, 1, f);
        drop_match(f, e ? e->nsize : nsize, e ? e->ncrc : ncrc);
    }
    fp_self(&pn, f);
    gone(f);
    note_path(f);
    gone(f);
    fd_flush();
    on = 0;
    roomless();
    memcpy(held_what, what, sizeof(what));
}

/* each new file as the disk gives it back; what is as it was leaves the plan */
static int same_out(void)
{
    char f[FP_PATH];
    int i;

    for (i = 0; i < pn.n; i++) {
        struct fp_ent *e = &pn.ent[i];

        if (e->act != FA_PUT)
            continue;
        waits(e, f);
        if (!matches(f, e->nsize, e->ncrc))
            return bad(f);
        if (e->osize != e->nsize || e->ocrc != e->ncrc)
            continue;
        if (gone(f))
            return -1;
        out_of_plan(i--);
    }
    if (cfg_held) {
        waits(NULL, f);
        if (!matches(f, nsize, ncrc))
            return bad(f);
        if (osize == nsize && ocrc == ncrc) {
            if (gone(f))
                return -1;
            cfg_held = 0;
        }
    }
    return 0;
}

/* a startup file read into wk: its bytes, or -1 */
static int cfg_load(const char *f)
{
    unsigned long s;
    int h, n;

    if (fd_stat(f, &s) != FD_YES || s > FP_BUF || (h = fd_open(f, 0)) < 0)
        return bad(f);
    n = fd_read(h, wk, FP_BUF);
    return fd_close(h) || n != (int)s ? bad(f) : n;
}

/* a letter of a startup file, was before, on the disk: 0 where it is read back so. The byte is
   looked at in the same moment, since a DOS box beside Setup may have written the file. was 0: whatever is there */
static int letter(const char *f, unsigned at, char was, char c)
{
    char b = 0;
    int h = fd_open(f, 1), r;

    if (h < 0)
        return -1;
    r = fd_seek(h, at) || fd_read(h, &b, 1) != 1 || (was && b != was && b != c) || fd_seek(h, at) ||
        fd_write(h, &c, 1);
    if (fd_close(h) || r || fd_flush() || (h = fd_open(f, 0)) < 0)
        return -1;
    r = fd_seek(h, at) || fd_read(h, &b, 1) != 1 || b != c;
    return fd_close(h) || r ? -1 : 0;
}

static unsigned let[FP_LINES];  /* the letter's place in each line of the driver */
static int nlet;

/* the driver's lines in f found as RDCUDOX.SYS will find them: 0 where there are nlines */
static int cfg_letters(const char *f, int nlines)
{
    static const char file[] = "RDCUDOS.SYS";
    unsigned i, n;
    int r = cfg_load(f);

    if (r < 0)
        return -1;
    n = r;
    for (i = 0; i + sizeof(file) - 1 <= n; i++)
        if (!strnicmp(wk + i, file, sizeof(file) - 1))
            wk[i + 6] = (char)((wk[i + 6] & 0x20) | 'X');
    nlet = 0;
    for (i = 0; (i = fp_line(&pn, wk, n, i)) != 0; i++) {
        if (nlet == FP_LINES)
            return bad(f);
        let[nlet++] = i;
    }
    return nlet && nlet == nlines ? 0 : bad(f);
}

static int cfg_plan(int nlines)
{
    char f[FP_PATH];
    unsigned long s, c;
    unsigned a;
    int i;

    fp_cfg_path(&pn, 0, f);
    if (fd_getattr(f, &a) || print(f, &s, &c))
        return bad(f);
    pn.cattr = (unsigned char)(a & 0x27);
    if (!cfg_held) {
        osize = s;
        ocrc = c;
        return cfg_letters(f, nlines);
    }
    /* that the text is still the one the new one was made from, request() looks at last */
    /* the new text asks for the change as it comes in */
    waits(NULL, f);
    if (cfg_letters(f, nlines))
        return -1;
    for (i = 0; i < nlet; i++)
        if (letter(f, let[i], (char)((wk[let[i]] & 0x20) | 'S'), wk[let[i]]))
            return bad(f);
    return print(f, &nsize, &ncrc) ? -1 : 0;
}

/* the files get the names RDCUDOX.SYS looks for */
static int last_names(void)
{
    char f[FP_PATH], s[FP_PATH];
    unsigned long x;
    int i;

    last = 1;
    for (i = 0; i <= pn.n; i++) {
        struct fp_ent *e = i < pn.n ? &pn.ent[i] : NULL;

        if (e ? e->act != FA_PUT : !cfg_held)
            continue;
        path_of(e, 2, s);
        if (e && fd_stat(s, &x) != FD_NO)
            return bad(s);
        waits(e, f);
        path_of(e, 1, s);
        if (fd_stat(s, &x) != FD_NO || fd_rename(f, s))
            return bad(s);
    }
    return 0;
}

/* the n bytes at b read from, or written to, an open file, FP_BUF at a time */
static int whole(int h, char *b, unsigned n, int write)
{
    unsigned k;

    for (; n; n -= k, b += k) {
        k = n > FP_BUF ? FP_BUF : n;
        if (write ? fd_write(h, b, k) : fd_read(h, b, k) != (int)k)
            return -1;
    }
    return 0;
}

/* a file of up to IMGMAX bytes in memory, or NULL */
static char *file_in(const char *path, unsigned *n)
{
    unsigned long sz;
    char *b;
    int h, r;

    if (fd_stat(path, &sz) != FD_YES || !sz || sz > IMGMAX || (b = malloc((unsigned)sz)) == NULL)
        return NULL;
    *n = (unsigned)sz;
    r = (h = fd_open(path, 0)) < 0 || whole(h, b, *n, 0);
    if ((h >= 0 && fd_close(h)) || r) {
        free(b);
        return NULL;
    }
    return b;
}

/* the program with the plan in it */
static int program(const char *kit)
{
    char f[FP_PATH];
    unsigned n;
    char *img = file_in(kit, &n);
    int h, r;

    if (!img || fp_put(img, n, &pn)) {
        free(img);
        return bad(kit);
    }
    fp_self(&pn, f);
    if ((h = fd_make(f)) < 0) {
        free(img);
        return bad(f);
    }
    r = whole(h, img, n, 1);
    r = fd_close(h) || r || fd_flush() || !matches(f, n, fp_crc(0, img, n));
    free(img);
    return r ? bad(f) : 0;
}

/* the startup file has a line that runs RDCUDOX.SYS, or it cannot be told */
static int asked_for(const char *f)
{
    int n = cfg_load(f);

    return n < 0 || fp_line(&pn, wk, n, 0) != 0;
}

/* f is the text in wk but for the letters: what else is at a letter's place is a write of this run
   that the disk took wrong, and no other program's */
static int but_letters(const char *f)
{
    char b[64];
    unsigned long s;
    unsigned at = 0;
    int h, n, i, k, r = 0;

    if (fd_stat(f, &s) != FD_YES || s != osize || (h = fd_open(f, 0)) < 0)
        return 0;
    while (!r && (n = fd_read(h, b, sizeof(b))) > 0) {
        for (i = 0; i < n && !r; i++, at++)
            if (b[i] != wk[at]) {
                for (k = 0; k < nlet && let[k] != at; k++)
                    ;
                r = k == nlet;
            }
    }
    return !(fd_close(h) || r || at != (unsigned)osize);
}

/* 0 the lines run RDCUDOX.SYS, or one may that cannot be taken back; -1 none does */
static int request(int (*publish)(const char *path))
{
    char f[FP_PATH];
    int i, k, ours, r = 0;

    fp_cfg_path(&pn, 0, f);
    if (cfg_load(f) != (int)osize || fp_crc(0, wk, (unsigned)osize) != ocrc)
        return bad(f);
    if (cfg_held) {
        r = publish(f);
        cfg_held = 0;           /* its staged file is publish's to settle now */
        return r && !asked_for(f) ? bad(f) : 0;
    }
    if ((pn.cattr & 1) && fd_attr(f, 0))
        return bad(f);
    for (i = 0; i < nlet && !r; i++)
        r = letter(f, let[i], wk[let[i]], (char)((wk[let[i]] & 0x20) | 'X'));
    if (!r)
        return 0;
    ours = but_letters(f);
    for (k = 0, r = 0; k < i; k++)
        r |= letter(f, let[k], ours ? 0 : (char)((wk[let[k]] & 0x20) | 'X'), wk[let[k]]);
    if (r && asked_for(f))
        return 0;               /* the plan is whole on the disk: either letter is right */
    if (pn.cattr & 1)
        fd_attr(f, pn.cattr);
    return bad(f);
}

int held_texts(void)
{
    int i;

    for (i = 0; i < pn.n; i++)
        if (pn.ent[i].act != FA_GROUP && fp_names[pn.ent[i].name].kind == FK_WIN && (pn.ent[i].flags & FF_TEXT))
            return 1;
    return 0;
}

int held_commit(const char *kit, int nlines, int (*publish)(const char *path))
{
    char f[FP_PATH];

    if (!on)
        return bad("");
    held_what[0] = 0;
    if (fd_flush() || same_out()) {
        held_abort();
        return -1;
    }
    /* a line of the built-in part's that only goes leaves the text as it is: its switch is the change */
    if (!pn.n && !cfg_held && !pn.off && !pn.nflip) {
        held_abort();
        return 1;
    }
    note_path(f);
    if (cfg_plan(nlines) || last_names() || fd_flush() || program(kit) || gone(f) || fd_flush() ||
        (fd_rest(HL_REST), request(publish))) {
        held_abort();
        return -1;
    }
    on = 0;
    roomless();
    return 0;
}

/* ---------------------------------------------------------------- an earlier run's */

/* the plan in RDCUDOX.SYS in dir, with its state: 1, 0 where there is none that is whole */
static int plan_load(const char *dir)
{
    char f[FP_PATH];
    char *img;
    unsigned n, c;
    int r = 0;

    strcpy(pn.dir, dir);
    fp_self(&pn, f);
    if ((img = file_in(f, &n)) == NULL)
        return 0;
    for (c = 0; !r && c + sizeof(pn) + sizeof(ss) <= n; c++)
        if (img[c] == FP_SIG[0] && !memcmp(img + c, FP_SIG, 8)) {
            memcpy(&pn, img + c, sizeof(pn));
            memcpy(&ss, img + c + sizeof(pn), sizeof(ss));
            r = pn.at == c && fp_ok(&pn) && !stricmp(pn.dir, dir);
        }
    free(img);
    return r;
}

/* the startup file's new text, whichever of its lines had the new letter already */
static void drop_text(const char *path, unsigned long size, unsigned long crc)
{
    unsigned long s;
    unsigned i, n;

    if (fd_stat(path, &s) != FD_YES || s != size || cfg_load(path) < 0)
        return;
    n = (unsigned)size;
    for (i = 0; (i = fp_line(&pn, wk, n, i)) != 0; i++)
        wk[i] = (char)((wk[i] & 0x20) | 'S');
    if (fp_crc(0, wk, n) == crc)
        gone(path);
}

/* the waiting and staged files that are the note's */
static void note_clear(const char *dir)
{
    char f[FP_PATH], g[FP_PATH];
    struct fp_ent e;
    unsigned long sz, at;
    int h, r, i;

    strcpy(pn.dir, dir);
    memset(&ss, 0, sizeof(ss));
    note_path(f);
    if (fd_stat(f, &sz) != FD_YES || sz < HEAD || (h = fd_open(f, 0)) < 0)
        return;
    r = fd_read(h, &pn, HEAD) != HEAD;
    if (fd_close(h) || r)
        return;
    pn.dir[FP_DIR - 1] = 0;
    for (i = 0; i < FP_WINS; i++)
        pn.win[i][FP_DIR - 1] = 0;
    if (memcmp(pn.sig, NOTESIG, 8) || stricmp(pn.dir, dir) || pn.boot < 'A' || pn.boot > 'Z')
        return;
    for (at = HEAD; at + sizeof(e) <= sz; at += sizeof(e)) {
        struct fp_ent *p = &e;

        if ((h = fd_open(f, 0)) < 0)
            return;
        r = fd_seek(h, at) || fd_read(h, &e, sizeof(e)) != sizeof(e);
        if (fd_close(h) || r)
            return;
        if (e.name == 0xFF)
            p = NULL;
        else if (e.name >= fp_nnames || e.win >= FP_WINS)
            continue;
        waits(p, g);
        p ? (void)drop_staged(p, g) : drop_text(g, e.nsize, e.ncrc);
        path_of(p, 1, g);
        p ? (void)drop_staged(p, g) : drop_text(g, e.nsize, e.ncrc);
    }
}

int held_state(const char *dir)
{
    char f[FP_PATH];
    unsigned long sz;
    int r;

    if (on || strlen(dir) >= FP_DIR || room())
        return HL_NONE;
    strcpy(pn.dir, dir);
    fp_self(&pn, f);
    if (fd_stat(f, &sz) != FD_YES)
        r = HL_NONE;
    else
        r = !plan_load(dir) ? HL_BROKEN : ss.begun == 'B' || ss.begun == 'U' ? HL_CUT : HL_READY;
    roomless();
    return r;
}

void held_finish(const char *dir)
{
    if (!room() && plan_load(dir))
        fp_run(&pn, &ss, wk);
    roomless();
}

int held_back(const char *dir)
{
    int r;

    if (room() || !plan_load(dir))
        return bad(dir);
    r = fp_undo(&pn, &ss, wk);
    if (r)
        bad(fp_bad);
    roomless();
    return r ? -1 : held_drop_program(dir);
}

int held_drop_program(const char *dir)
{
    char f[FP_PATH];

    strcpy(pn.dir, dir);
    fp_self(&pn, f);
    if (gone(f))
        return -1;
    note_path(f);
    return gone(f) || fd_flush() ? bad(f) : 0;
}

int held_clear(const char *dir)
{
    char f[FP_PATH];
    unsigned long sz;
    int i, left = 0;

    held_what[0] = 0;
    if (on || strlen(dir) >= FP_DIR)
        return 0;
    if (room())
        return -1;
    if (plan_load(dir))
        for (i = 0; i < pn.n; i++) {
            const struct fp_ent *e = &pn.ent[i];

            if (e->act == FA_GROUP)
                continue;
            if (e->act == FA_PUT) {
                fp_path(&pn, e, 1, f);
                if (drop_staged(e, f))
                    left = 1;
            }
            /* an old copy that RDCUDOX.SYS could not delete: never the only one there is */
            fp_path(&pn, e, 0, f);
            if (ss.begun == 'D' && (e->act == FA_DEL || ((e->flags & FF_TEXT) ? fd_stat(f, &sz) == FD_YES :
                                                         matches(f, e->nsize, e->ncrc)))) {
                fp_path(&pn, e, 2, f);
                if (e->flags & FF_GRP)
                    gone(f);
                else
                    drop_match(f, e->osize, e->ocrc);
            }
            fp_path(&pn, e, 2, f);
            if (fd_stat(f, &sz) != FD_NO) {
                bad(f);
                left = 1;
            }
        }
    note_clear(dir);
    roomless();
    return left ? -1 : held_drop_program(dir);
}

/* each name of the list in each folder it can be in, its staged, waiting and rollback form: which
   were there, and, with order, set free */
static int loose(char boot, const char *dir, const char *const *win, int nwin, int order)
{
    char live[FP_PATH], f[FP_PATH], to[FP_PATH];
    struct fp_ent e;
    unsigned long sz;
    int i, k, w, u, kind, there = 0;

    memset(&pn, 0, sizeof(pn));
    memset(&e, 0, sizeof(e));
    pn.boot = boot;
    strcpy(pn.dir, dir);
    for (i = 0; i < nwin && i < FP_WINS; i++)
        if (strlen(win[i]) < FP_DIR)
            strcpy(pn.win[i], win[i]);
    /* the rollback forms first: an old copy may go to its place before anything else is moved */
    for (k = 2; k >= 0; k--)
        for (i = 0; i < fp_nnames; i++) {
            kind = fp_names[i].kind;
            for (w = 0; w < (kind == FK_WIN || kind == FK_SYS ? FP_WINS : 1); w++) {
                if ((kind == FK_WIN || kind == FK_SYS) && !pn.win[w][0])
                    break;
                e.name = (unsigned char)i;
                e.win = (unsigned char)w;
                if (k)
                    fp_path(&pn, &e, k, f);
                else
                    waits(&e, f);
                if (fd_stat(f, &sz) == FD_NO)
                    continue;
                there = 1;
                if (!order)
                    return 1;
                fp_path(&pn, &e, 0, live);
                /* two names of the list may share a rollback name: then neither is guessed */
                if (k == 2 && fd_stat(live, &sz) == FD_NO && fp_find(fp_names[i].name, kind) == i &&
                    !strstr(live, ".RDU")) {
                    if (fd_attr(f, 0) || fd_rename(f, live) || fd_flush())
                        return bad(f);
                    fd_say(live);
                    fd_say(": the old file is back.\r\n");
                    continue;
                }
                /* a text of the user's that is there in this form alone. Not AUTOEXEC.BAT: with no
                   plan to tell whose it is, DOS would run it */
                if (k < 2 && text_of(&e) && kind != FK_ROOT && fd_stat(live, &sz) == FD_NO) {
                    if (fd_attr(f, 0) || fd_rename(f, live) || fd_flush())
                        return bad(f);
                    fd_say(live);
                    fd_say(": the new file is in its place.\r\n");
                    continue;
                }
                for (u = 0; u < FP_ASIDE; u++) {
                    fp_path(&pn, &e, 3 + u, to);
                    if (fd_stat(to, &sz) == FD_NO)
                        break;
                }
                if (u == FP_ASIDE || fd_attr(f, 0) || fd_rename(f, to) || fd_flush())
                    return bad(f);
                fd_say(f);
                fd_say(" is now ");
                fd_say(to);
                fd_say(".\r\n");
            }
        }
    return there;
}

int held_loose(char boot, const char *dir, const char *const *win, int nwin)
{
    return strlen(dir) < FP_DIR && loose(boot, dir, win, nwin, 0);
}

int held_order(char boot, const char *dir, const char *const *win, int nwin)
{
    int i, r = 0;

    if (strlen(dir) >= FP_DIR || room())
        return -1;
    /* what is byte for byte a staged file of the plan is Setup's to delete, but for a last copy */
    if (plan_load(dir))
        for (i = 0; i < pn.n && !r; i++) {
            const struct fp_ent *e = &pn.ent[i];
            char live[FP_PATH], f[FP_PATH];
            unsigned long s;

            if (e->act == FA_GROUP)
                continue;
            /* the old copy first, so that the staged one is not the last */
            fp_path(&pn, e, 0, live);
            fp_path(&pn, e, 2, f);
            if (fd_stat(live, &s) == FD_NO && fd_stat(f, &s) == FD_YES) {
                if (fd_attr(f, 0) || fd_rename(f, live) || fd_flush())
                    r = bad(f);
                fd_say(live);
                fd_say(r ? " cannot be put back.\r\n" : ": the old file is back.\r\n");
            }
            fp_path(&pn, e, 1, f);
            if (!r && e->act == FA_PUT)
                r = drop_staged(e, f);
        }
    roomless();
    return r ? -1 : loose(boot, dir, win, nwin, 1) < 0 ? -1 : 0;
}

int held_unask(const char *dir, char boot, int fdos)
{
    char f[FP_PATH];
    unsigned i, n, a;
    int r, k = 0;

    if (strlen(dir) >= FP_DIR)
        return bad(dir);
    strcpy(pn.dir, dir);
    pn.boot = boot;
    pn.fdos = (unsigned char)(fdos != 0);
    if (room())
        return -1;
    fp_cfg_path(&pn, 0, f);
    if ((r = cfg_load(f)) >= 0) {
        n = r;
        r = fd_getattr(f, &a) || fd_attr(f, 0);
        for (i = 0; !r && (i = fp_line(&pn, wk, n, i)) != 0; i++, k++)
            r = letter(f, i, wk[i], (char)((wk[i] & 0x20) | 'S'));
        if (!r)
            fd_attr(f, a & 0x27);
    }
    roomless();
    return r || !k ? bad(f) : 0;
}

TEXT *held_lap(const TEXT *was, TEXT *config, TEXT **want, const char *dir)
{
    struct lapflip f[FP_FLIPS];
    struct fp_flip p[FP_FLIPS];
    TEXT *now = t_copy(config);
    int i, n = lap_pending(config, was, f, FP_FLIPS, dir);

    for (i = 0; i < n; i++) {
        p[i].crc = fp_crc(0, f[i].rest, (unsigned)strlen(f[i].rest));
        p[i].first = (unsigned char)f[i].first;
        p[i].on = (unsigned char)f[i].on;
        p[i].lines = (unsigned char)f[i].lines;
    }
    held_flips(p, n > 0 ? n : 0);
    if (n <= 0) {
        t_free(config);
        return now;
    }
    *want = now;
    return config;
}
