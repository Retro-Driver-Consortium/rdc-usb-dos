/*
 * rdcuedit.c - the installer's editing of CONFIG.SYS, SYSTEM.INI and WIN.INI as lines
 * of text, and the safe replacement of a file, with no DOS call, so that the host test
 * runs it on the build host (design record 0009, section 2). From WINUSB 1.2's src/tools/winsetup.c
 * (commit 931b07f), its lines placed by scripts/arrival/dos-ranges.json.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef __LINUX__
#include <unistd.h>
#else
#include <io.h>
#endif
#if defined(__DOS__) || (defined(__WINDOWS__) && defined(__I86__))
#include <dos.h>                    /* _dos_creatnew, in Windows too */
#endif
#include "rdcuedit.h"
#include "rdcugrpf.h"
#include "rdcuver.h"
#include "rdcupkg.h"
#include "../dos/rdcuikey.h"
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

#ifndef O_BINARY
#define O_BINARY 0
#endif
#ifndef S_IREAD
#define S_IREAD  S_IRUSR
#define S_IWRITE S_IWUSR
#endif

#ifdef __DOS__
#define EDIT_FAR __far
#else
#define EDIT_FAR
#endif

#define SP(c) isspace((unsigned char)(c))

/* every look at a file by its name goes to where the run keeps its new content */
const struct ed_hold *ed_hold;
#define SEEN(p) (ed_hold ? ed_hold->seen(p) : (p))
#define fopen(p, m) fopen(SEEN(p), m)
#define stat(p, b)  stat(SEEN(p), b)

/* ---------------------------------------------------------------- strings */

char *skipws(const char *s)
{
    while (*s && SP(*s))
        s++;
    return (char *)s;
}

void rtrim(char *s)
{
    int n = strlen(s);
    while (n && SP(s[n - 1]))
        s[--n] = 0;
}

/* dir and name joined into out, a PMAX buffer: 1, or 0 with out left empty where they do
   not fit, so that a long PATH component or directory cannot overrun the buffer */
int path_join(char *out, const char *dir, const char *name)
{
    int n = strlen(dir);
    int sep = !(n && dir[n - 1] == '\\');
    out[0] = 0;
    if ((unsigned)n + sep + strlen(name) >= PMAX)
        return 0;
    sprintf(out, sep ? "%s\\%s" : "%s%s", dir, name);
    return 1;
}

const char *base(const char *p)
{
    const char *b = p;
    for (; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    return b;
}
void dir_of(char *out, const char *path)
{
    int n;
    strcpy(out, path);
    n = base(out) - out;
    out[n] = 0;
    if (n > 3 && out[n - 1] == '\\')
        out[n - 1] = 0;
}
/* ---------------------------------------------------------------- text files */

TEXT *t_new(void)
{
    TEXT *t = calloc(1, sizeof(TEXT));
    if (!t) {
        printf("Out of memory.\n");
        exit(3);
    }
    return t;
}

/* room for need lines */
void t_room(TEXT *t, int need)
{
    int cap = (need + 63) & ~63;

    if (need <= t->cap)
        return;
    t->l = realloc(t->l, cap * sizeof(char *));
    t->eol = realloc(t->eol, cap);
    if (!t->l || !t->eol) {
        printf("Out of memory.\n");
        exit(3);
    }
    /* zero, CR LF, as a new text's endings are */
    memset(t->l + t->cap, 0, (cap - t->cap) * sizeof(char *));
    memset(t->eol + t->cap, 0, cap - t->cap);
    t->cap = cap;
}

void t_free(TEXT *t)
{
    int i;
    for (i = 0; i < t->n; i++)
        free(t->l[i]);
    free(t->l);
    free(t->eol);
    free(t);
}

static char *dupstr(const char *s)
{
    char *p = malloc(strlen(s) + 1);
    if (!p) {
        printf("Out of memory.\n");
        exit(3);
    }
    return strcpy(p, s);
}

enum { EOL_CRLF, EOL_LF, EOL_CR, EOL_NONE };
static const char *const endings[] = { "\r\n", "\n", "\r", "" };

static const char *t_ending(TEXT *t, int at)
{
    int eol = t->eol[at];

    /* A formerly final line needs a separator if an edit adds a line after it. */
    return endings[eol == EOL_NONE && at + 1 < t->n ? EOL_CRLF : eol];
}

static int t_ins(TEXT *t, int at, const char *s)
{
    if (t->n >= MAXL)
        return -1;
    t_room(t, t->n + 1);
    memmove(&t->l[at + 1], &t->l[at], (t->n - at) * sizeof(char *));
    memmove(&t->eol[at + 1], &t->eol[at], t->n - at);
    t->l[at] = dupstr(s);
    t->eol[at] = EOL_CRLF;
    t->n++;
    return 0;
}

static void t_del(TEXT *t, int at)
{
    free(t->l[at]);
    memmove(&t->l[at], &t->l[at + 1], (t->n - at - 1) * sizeof(char *));
    memmove(&t->eol[at], &t->eol[at + 1], t->n - at - 1);
    t->n--;
}

static void t_set(TEXT *t, int at, const char *s)
{
    free(t->l[at]);
    t->l[at] = dupstr(s);
}

int (*ed_fault)(int op);

static int fault(int op)
{
    return ed_fault && ed_fault(op);
}

/* 0 = loaded, 1 = file does not exist, -1 = error. CR LF, LF and CR alone each end a
   line; a read error is an error, not the end of the file, so that a file read in part
   is never edited and written back (design record 0009, section 4.5). LOAD_TEXT stops at
   a Ctrl-Z; LOAD_MARKED and LOAD_STRICT keep one that ends the file for t_write and give
   INI_NOT_TEXT for a file with bytes after it, which is then left as it was; LOAD_STRICT
   also refuses control characters in a line */
enum { LOAD_TEXT, LOAD_MARKED, LOAD_STRICT };

int ed_dox;

static void dox_lines(TEXT *t)
{
    static const char name[] = "RDCUDOX.SYS";
    char *p;
    int i;

    for (i = 0; i < t->n; i++)
        if (dev_line(t->l[i], name, NULL, NULL))
            for (p = t->l[i]; *p; p++)
                if (!strnicmp(p, name, sizeof(name) - 1))
                    p[6] = (char)((p[6] & 0x20) | 'S');
}

static int text_load(TEXT *t, const char *path, int mode)
{
    static char line[LMAX];
    FILE *f;
    int c, n = 0, z = 0;

    f = fopen(path, "rb");
    if (!f)
        return errno == ENOENT ? 1 : -1;
    t->marked = (unsigned char)(mode != LOAD_TEXT);
    for (;;) {
        int eol = EOL_NONE;

        c = getc(f);
        if (c == '\r') {
            c = getc(f);
            eol = c == '\n' ? EOL_CRLF : EOL_CR;
            if (c != '\n' && c != EOF)
                ungetc(c, f);
        } else if (c == '\n') {
            eol = EOL_LF;
        }
        if (c == EOF && (ferror(f) || fault(ED_READ))) {
            fclose(f);
            return -1;
        }
        if (eol != EOL_NONE || c == EOF || c == 0x1A) {
            if (eol != EOL_NONE || n) {
                line[n] = 0;
                if (t_ins(t, t->n, line)) {
                    fclose(f);
                    return -1;
                }
                t->eol[t->n - 1] = (unsigned char)eol;
            }
            n = 0;
            if (mode != LOAD_TEXT && eol == EOL_NONE && c == 0x1A) {
                t->ctrl_z = 1;
                c = getc(f);
                if (c != EOF || ferror(f)) {
                    int result = ferror(f) ? -1 : INI_NOT_TEXT;
                    fclose(f);
                    return result;
                }
            }
            if (eol == EOL_NONE || c == EOF)
                break;
        } else {
            /* a NUL would cut the rest of its line at the next edit; after a Ctrl+Z it
               is padding that no editor reads */
            if (c == 0x1A)
                z = 1;
            if (n >= LMAX - 1 || (mode == LOAD_STRICT && ((c < 32 && c != '\t') || c == 127)) ||
                (!c && !z)) {
                fclose(f);
                return mode == LOAD_STRICT ? INI_NOT_TEXT : -1;
            }
            line[n++] = (char)c;
        }
    }
    fclose(f);
    if (ed_dox)
        dox_lines(t);
    return 0;
}

int t_load(TEXT *t, const char *path)
{
    return text_load(t, path, LOAD_TEXT);
}

int t_load_marked(TEXT *t, const char *path)
{
    return text_load(t, path, LOAD_MARKED);
}

int ini_load(TEXT *t, const char *path)
{
    return text_load(t, path, LOAD_STRICT);
}

/* 0, or -1 when the text could not be written */
int t_write(TEXT *t, FILE *f)
{
    int i, bad = 0;
    for (i = 0; i < t->n; i++)
        if (fputs(t->l[i], f) == EOF || fputs(t_ending(t, i), f) == EOF)
            bad = 1;
    if (t->ctrl_z && fputc(0x1A, f) == EOF)
        bad = 1;
    return bad ? -1 : 0;
}

/* 1 if the two texts have the same lines (the uninstaller's test for putting the kept
   original back, design record 0009, section 5) */
int t_same(TEXT *a, TEXT *b)
{
    int i;
    if (a->n != b->n)
        return 0;
    for (i = 0; i < a->n; i++)
        if (strcmp(a->l[i], b->l[i]))
            return 0;
    return 1;
}

TEXT *t_copy(TEXT *t)
{
    TEXT *c = t_new();
    int i;
    t_room(c, t->n);
    for (i = 0; i < t->n; i++)
        c->l[i] = dupstr(t->l[i]);
    if (t->n)                   /* an empty text has no arrays */
        memcpy(c->eol, t->eol, t->n);
    c->n = t->n;
    return c;
}

/* the lines of b moved into a, whose own are freed */
static void t_take(TEXT *a, TEXT *b)
{
    int i;
    for (i = 0; i < a->n; i++)
        free(a->l[i]);
    /* b's arrays become a's: the edit is whole already, and taking it asks for no memory */
    free(a->l);
    free(a->eol);
    a->l = b->l;
    a->eol = b->eol;
    a->n = b->n;
    a->cap = b->cap;
    free(b);
}

/* ---------------------------------------------------------------- replacing a file
   (design record 0009, section 4.4). A file is replaced through two names derived from
   its own, never read from anywhere: the staged replacement PATH.$$$ and the rollback
   copy PATH.RD$, each by f_stage, so that two files sharing a base name keep distinct
   names. Before the first rename a journal names the live files only, each with
   the size and CRC-32 of its replacement and of its original, behind a header and a
   trailer (END, the count, the CRC-32 of the lines before it); the swaps begin only once
   the journal is written, flushed and closed. Recovery touches a staged or rollback copy
   only where its size and CRC-32 are the journal's for that role, and keeps the journal
   until every step has succeeded; a journal that is not whole is never deleted, and from
   it only a rollback copy whose live file is gone is renamed back */

/* recovery's checks made with nothing acted on, for RDCUINS /SHOW (design record 0048,
   section 10.3): while tx_look is set no file is renamed, deleted or given its attributes
   and nothing of recovery is printed; tx_acts is set where recovery would act */
static int tx_look, tx_acts;
int ed_moved;       /* a file was renamed to a live name since the caller last cleared it */

static int tx_print(const char *fmt, ...)
{
    va_list ap;
    int n;

    if (tx_look)
        return 0;
    va_start(ap, fmt);
    n = vprintf(fmt, ap);
    va_end(ap);
    return n;
}
#undef printf
#define printf tx_print

void (*ed_flush)(void);

static void flush(void)
{
    if (ed_flush)
        ed_flush();
}

/* 1 where path is there, 0 where it is confirmed not there (DOS's errors 2 and 3, file or
   path not found), -1 on any other error (access, sharing, the disk), which is never
   taken for absence */
static int f_state(const char *path)
{
    struct stat st;
    if (fault(ED_STAT))
        return -1;
    if (!stat(path, &st))
        return 1;
    return errno == ENOENT ? 0 : -1;
}

/* the name beside path with extension ext */
void f_aside(char *out, const char *path, const char *ext)
{
    char *dot;
    strcpy(out, path);
    dot = strrchr(out, '.');
    if (!dot || dot < base(out))
        dot = out + strlen(out);
    sprintf(dot, ".%s", ext);
}

/* the staged (.$$$) and rollback (.RD$) name beside a file, derived from its own name:
   the marker in the extension, and the base name's last character given to the original
   extension's first letter where the base has room (fewer than eight characters), so that
   two files that share a base name, such as RDCUSND.DRV and RDCUSND.VOL, keep distinct
   staged and rollback names (design record 0009, section 4.4) */
void f_stage(char *out, const char *path, const char *ext)
{
    char b[9];
    const char *p = base(path);
    const char *dot = strrchr(p, '.');
    int n = dot && dot > p ? (int)(dot - p) : (int)strlen(p);

    if (ed_hold && !stricmp(p, "RDCULAP.INI")) {
        /* RDCULAPI.MOD's files wait beside its own in a run for the next start */
        sprintf(out, "%.*sRDCULAPJ.%s", (int)(p - path), path, ext);
    } else if (ed_hold && !stricmp(p, LAPTMP)) {
        sprintf(out, "%.*sRDCULAPQ.%s", (int)(p - path), path, ext);     /* LAPANS has the A */
    } else if (dot && dot > p && dot[1] && n < 8) {
        memcpy(b, p, n);
        b[n] = (char)toupper((unsigned char)dot[1]);
        b[n + 1] = 0;
        sprintf(out, "%.*s%s.%s", (int)(p - path), path, b, ext);
    } else if (!stricmp(p, "FDCONFIG.RDU")) {
        sprintf(out, "%.*sFDCONFIR.%s", (int)(p - path), path, ext);
    } else if (ed_hold && !stricmp(p, "AUTOEXEC.RDU")) {
        /* its files wait side by side with AUTOEXEC.BAT's, where any other run takes one after
           the other */
        sprintf(out, "%.*sAUTOEXER.%s", (int)(p - path), path, ext);
    } else {
        f_aside(out, path, ext);
    }
}

/* every staged and rollback name a run may make beside path, and, where the program keeps
   path's original as PATH.RDU (kept), those of that kept original too, which is staged and
   swapped in the same way: each name once into out, their count (at most four). A run
   that finds any of them there does not start (design record 0009, section 4.4), since
   none is its own */
int f_derived(char (*out)[PMAX + 4], const char *path, int kept)
{
    static const char *const ext[] = { "$$$", "RD$" };
    char bak[PMAX + 4], n[PMAX + 4];
    int i, k, c = 0;

    f_aside(bak, path, "RDU");
    for (i = 0; i < (kept ? 4 : 2); i++) {
        f_stage(n, i < 2 ? path : bak, ext[i & 1]);
        for (k = 0; k < c && stricmp(out[k], n); k++) ;
        if (k == c)
            strcpy(out[c++], n);
    }
    return c;
}

/* the staged or rollback name of path in the scheme of a journal or note of version ver:
   1, an earlier installer's, the beside name (f_aside); 2 and 3 use f_stage. Each
   journal and note is settled in its own version's names alone, never the other's, so that
   a name of the other scheme that was there before the run is never taken for the run's.
   ver 0, with no journal: either scheme's name, this version's first, where it is there
   (only a rollback copy whose live file is gone is acted on then, by a rename, which cannot
   lose anything). out holds the name looked at; f_state's 1/0/-1 for it */
static int stg_at(char *out, const char *path, const char *ext, int ver)
{
    int s;
    if (ver == 1)
        f_aside(out, path, ext);
    else
        f_stage(out, path, ext);
    s = f_state(out);
    /* FDCONFIG.SYS owns the shared legacy name. */
    if (ver || s || !stricmp(base(path), "FDCONFIG.RDU"))
        return s;
    f_aside(out, path, ext);
    s = f_state(out);
    if (s)
        return s;
    f_stage(out, path, ext);
    return 0;
}

/* 0 when path is confirmed not there after the call */
static int f_gone(const char *path)
{
    int k;

    if (tx_look) {
        if (f_state(path))
            tx_acts = 1;
        return 0;
    }
    /* held: gone for this run, the file itself at the next start */
    if (ed_hold && (k = ed_hold->drop(path)) != 0)
        return k < 0 ? -1 : 0;
    if (!fault(ED_REMOVE))
        remove(path);
    return f_state(path) == 0 ? 0 : -1;
}

static int f_move(const char *from, const char *to)
{
    if (tx_look) {
        tx_acts = 1;
        return 0;
    }
    if (fault(ED_RENAME) || (ed_hold && (ed_hold->own(from) || ed_hold->own(to))))
        return -1;
    if (rename(from, to))
        return -1;
    /* a staged, rollback or put-aside name has a '$' after the folder */
    if (!strchr(base(to), '$'))
        ed_moved = 1;
    return 0;
}

/* a staged file made new in one step, so that a file that is there, or appears, is never
   written over: in DOS by create-new (INT 21h AH=5Bh, _dos_creatnew), since Open Watcom's
   open with O_EXCL opens and then creates; on the build host by open with O_EXCL */
FILE *f_create(const char *path)
{
    FILE *f;
    int h;
    fault(ED_CREATE);
#if defined(__DOS__) || (defined(__WINDOWS__) && defined(__I86__))
    /* the handle of create-new is DOS's own, which the C library's streams do not take:
       it is closed and the file, now this run's and empty, opened again without O_CREAT */
    if (_dos_creatnew(path, _A_NORMAL, &h))
        return NULL;
    _dos_close(h);
    h = open(path, O_WRONLY | O_BINARY);
    if (h < 0) {
        remove(path);
        return NULL;
    }
#else
    h = open(path, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, S_IREAD | S_IWRITE);
    if (h < 0)
        return NULL;
#endif
    f = fdopen(h, "wb");
    if (!f)
        close(h);
    return f;
}

static unsigned long crc_add(unsigned long c, const unsigned char *p, unsigned n)
{
    int k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1)));
    }
    return c;
}

/* the size and CRC-32 of a file: 0, 1 where it is confirmed not there, -1 on an error */
static int f_print(const char *path, long *size, unsigned long *crc)
{
    static unsigned char b[512];
    FILE *f;
    size_t n;
    unsigned long c = 0xFFFFFFFFUL;
    long s = 0;
    int st = f_state(path);
    if (st <= 0)
        return st < 0 ? -1 : 1;
    f = fopen(path, "rb");
    if (!f)
        return -1;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) {
        c = crc_add(c, b, (unsigned)n);
        s += (long)n;
    }
    if (ferror(f) || fault(ED_READ)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    *size = s;
    *crc = c ^ 0xFFFFFFFFUL;
    return 0;
}

/* 1 where the file is there with that size and CRC-32 */
static int f_match(const char *path, long size, unsigned long crc)
{
    long s;
    unsigned long c;
    return size >= 0 && f_print(path, &s, &c) == 0 && s == size && c == crc;
}

int f_changed(const char *path, long size, unsigned long crc)
{
    return size >= 0 && !f_match(path, size, crc);
}

int f_sum(const char *path, long *size, unsigned long *crc)
{
    return f_print(path, size, crc);
}

/* the files one journal holds, and the staged and rollback names of one, each made where it
   is used: the programs' data has no room for all of them */
static char spb[PMAX + 4], rpb[PMAX + 4];
/* The journal or note read whole, outside DGROUP in the 16-bit programs. */
#define JREC  (PMAX + 50)
#define JBUF  (TXMAX * JREC + 64)
#ifdef __I86__
static char __far jbuf[JBUF];
#else
static char jbuf[JBUF];
#endif
typedef char jbuf_holds_the_longest[JBUF >= 18 + TXMAX * (2 + PMAX - 1 + 5 + 2 * 11 + 2 * 8 + 5 + 1) + 16 + 3 ? 1 : -1];

static char *sp_of(const char *path)
{
    f_stage(spb, path, "$$$");
    return spb;
}

static char *rp_of(const char *path)
{
    f_stage(rpb, path, "RD$");
    return rpb;
}

/* the journal written whole, under another name until it is (RDCUTX.$$$), so that one under
   its own name was never cut short as it was written: a header, one line a file, the trailer; 0, or -1 with no
   journal left */
enum tx_mode { TX_NORMAL, TX_GROUP, TX_COMM };

static int tx_write(const char *jn, int n, const char *const *path, const long *ss,
                    const unsigned long *sc, const long *rs, const unsigned long *rc,
                    const long *attrs, enum tx_mode mode)
{
    static char ln[PMAX + 80];
    unsigned long c = 0xFFFFFFFFUL;
    char tn[PMAX + 4];
    FILE *f;
    int i, bad = 0;

    f_aside(tn, jn, "$$$");
    f = f_create(tn);
    if (!f)
        return -1;
    for (i = -1; i <= n; i++) {
        if (i < 0)
            sprintf(ln, "RDCUTX %d %08lX\n", mode == TX_COMM ? 5 : mode == TX_GROUP ? 4 : attrs ? 3 : 2, (unsigned long)time(NULL));
        else if (i < n && attrs)
            sprintf(ln, "F\t%s\t%ld\t%08lX\t%ld\t%08lX\t%ld\n", path[i], ss[i], sc[i], rs[i], rc[i], attrs[i]);
        else if (i < n)
            sprintf(ln, "F\t%s\t%ld\t%08lX\t%ld\t%08lX\n", path[i], ss[i], sc[i], rs[i], rc[i]);
        else
            sprintf(ln, "END\t%d\t%08lX\n", n, c ^ 0xFFFFFFFFUL);
        if (i < n)
            c = crc_add(c, (const unsigned char *)ln, strlen(ln));
        if (fault(ED_WRITE) || fputs(ln, f) == EOF)
            bad = 1;
    }
    if (fflush(f) || ferror(f))
        bad = 1;
    if (fclose(f))
        bad = 1;
    flush();
    if (bad || fault(ED_STEP) || rename(tn, jn)) {
        printf("  Cannot write the journal %s: nothing replaced\n", jn);
        f_gone(tn);
        return -1;
    }
    flush();
    return 0;
}

/* path replaced by PATH.$$$, already written and closed */
int f_replace(const char *jn, const char *path)
{
    return f_replace_all(jn, 1, &path);
}

/* src copied into path's staged name by copy, then swapped in by swap (f_replace, with
   whatever the program does around it): 0, or -1. Neither step's staged file is deleted
   here: copy makes it new or fails without touching a name that is there (deleting only
   what it made itself), and swap deletes the staged file it took, or keeps it for the
   journal, on every way it fails. So a staged name already there is never deleted, and a
   staged file the journal names is never taken from the next run's recovery */
int f_put(const char *src, const char *path, int (*copy)(const char *src, const char *dst),
          int (*swap)(const char *path))
{
    char stg[PMAX + 4];
    f_stage(stg, path, "$$$");
    if (copy(src, stg))
        return -1;
    return swap(path) ? -1 : 0;
}

/* Restore attributes only to a live file whose contents the journal identifies. */
static int tx_attrs(const char *path, long attr, long ss, unsigned long sc,
                    long rs, unsigned long rc)
{
    if (attr < 0 || tx_look)
        return 0;
    if (ed_restore && (f_match(path, ss, sc) || f_match(path, rs, rc)) &&
        !ed_restore(path, (unsigned)attr))
        return 0;
    printf("  Cannot restore the attributes of %s\n", path);
    return -1;
}

/* On this result every replacement is live and recovery still owns the journal. */
#define COMM_ATTR_PENDING 1
#define COMM_CLEANUP_PENDING 2

/* n files replaced one after another, each by two adjacent renames, path to PATH.RD$ and
   PATH.$$$ to path, with nothing between them, so that a power loss leaves at most that
   one file under its rollback name, which tx_recover puts back at the next run. Where a
   step fails, the files already replaced are put back, last first, each replacement
   renamed aside before its original comes back and deleted only once it has. The
   rollback copies, then the journal, are deleted only when every file is in; a step that
   fails keeps the journal for the next run */
static int replace_all(const char *jn, int n, const char *const *path, int save_attrs, enum tx_mode mode)
{
    long ss[TXMAX], rs[TXMAX], attrs[TXMAX];
    unsigned long sc[TXMAX], rc[TXMAX];
    char had[TXMAX];
    int i, k, st, bad = 0, keep = 0;
    unsigned attr;

    if (ed_hold) {
        if (!ed_hold->take(n, path))
            return 0;
        printf("  Cannot keep the new files for the next start\n");
        return -1;
    }
    if (n > TXMAX)
        return -1;
    for (i = 0; i < n; i++) {
        if (f_print(sp_of(path[i]), &ss[i], &sc[i])) {
            printf("  Cannot read %s: nothing replaced\n", sp_of(path[i]));
            bad = 1;
        }
        if (f_state(rp_of(path[i]))) {
            printf("  %s is there, or cannot be looked at: nothing replaced\n", rp_of(path[i]));
            bad = 1;
        }
        st = f_state(path[i]);
        had[i] = (char)(st == 1);
        rs[i] = -1;
        rc[i] = 0;
        attrs[i] = -1;
        if (save_attrs && had[i]) {
            if (!ed_restore || ed_attrs(path[i], &attr) || (unsigned long)attr > 65535UL) {
                printf("  Cannot read the attributes of %s: nothing replaced\n", path[i]);
                bad = 1;
            } else
                attrs[i] = (long)attr;
        }
        if (st < 0 || (had[i] && f_print(path[i], &rs[i], &rc[i]))) {
            printf("  Cannot read %s: nothing replaced\n", path[i]);
            bad = 1;
        }
    }
    if (bad || tx_write(jn, n, path, ss, sc, rs, rc, save_attrs || mode != TX_NORMAL ? attrs : NULL, mode)) {
        if (mode != TX_COMM)
            for (i = 0; i < n; i++)
                f_gone(sp_of(path[i]));
        return -1;
    }
    for (i = 0; i < n; i++) {
        if (had[i] && ((attrs[i] >= 0 && ed_restore(path[i], 0)) ||
                       f_move(path[i], rp_of(path[i])))) {
            bad = 1;
            break;
        }
        if (f_move(sp_of(path[i]), path[i])) {
            if (had[i] && f_move(rp_of(path[i]), path[i])) {
                printf("  Cannot put %s back; it is in %s\n", path[i], rp_of(path[i]));
                keep = 1;
            }
            bad = 1;
            break;
        }
        flush();
    }
    if (bad) {
        for (k = i - 1; k >= 0; k--) {
            if (f_move(path[k], sp_of(path[k]))) {
                keep = 1;
                continue;
            }
            if (had[k] && f_move(rp_of(path[k]), path[k])) {
                /* the original cannot come back: the replacement stays */
                rename(sp_of(path[k]), path[k]);
                keep = 1;
                continue;
            }
            if (f_gone(sp_of(path[k])))          /* its original is back: the replacement goes */
                keep = 1;
        }
        for (k = i; k < n; k++)
            if (f_gone(sp_of(path[k])))          /* never swapped in; file i is as it was */
                keep = 1;
        for (k = 0; k <= i; k++)
            if (tx_attrs(path[k], attrs[k], ss[k], sc[k], rs[k], rc[k]))
                keep = 1;
        flush();
        if (!keep && f_gone(jn))
            keep = 1;
        if (keep)
            printf("  The journal %s is kept for the next run\n", jn);
        flush();
        return -1;
    }
    for (k = 0; k < n; k++)
        if (tx_attrs(path[k], attrs[k], ss[k], sc[k], rs[k], rc[k]))
            keep = 1;
    if (keep)
        return COMM_ATTR_PENDING;
    flush();
    for (k = 0; k < n; k++)
        if (f_gone(rp_of(path[k]))) {
            printf("  Cannot delete %s\n", rp_of(path[k]));
            keep = 1;
        }
    if (keep || f_gone(jn)) {
        printf("  The journal %s is kept for the next run\n", jn);
        return keep || mode == TX_COMM ? COMM_CLEANUP_PENDING : 0;
    }
    flush();
    return 0;
}

int f_replace_all(const char *jn, int n, const char *const *path)
{
    return replace_all(jn, n, path, 0, TX_NORMAL) ? -1 : 0;
}

/* 1 for a name this installer writes, canonical (an upper-case full path of 8.3 names
   with its drive): CONFIG.SYS, AUTOEXEC.BAT, CONFIG.RDU and AUTOEXEC.RDU at a drive's
   root; SYSTEM.INI,
   WIN.INI, PROGMAN.INI, SYSTEM.RDU, WIN.RDU, PROGMAN.RDU, IOS.INI and IOS.RDU in a folder; the
   package's files in a folder */
/* the names a transaction may record in any folder; doxtest.c holds rdcudox.c's list against it */
const char *const tx_any[] = {
    "SYSTEM.INI", "WIN.INI", "SYSTEM.RDU", "WIN.RDU", "IOS.INI", "IOS.RDU", "RDCUDOS.SYS", "RDCUCORE.BIN",
    "RDCUCD.SYS", "RDCUMOUS.DRV", "RDCUWHL.EXE", "RDCUTRDO.EXE", "RDCUBNCH.EXE", "RDCUXFER.EXE",
    DOSINI, "RDCUSBD.RDU", DOSINILOG,
    "RDCUSERP.EXE",
    "RDCUINS.EXE", "RDCUUNI.EXE", "RDCUMKB.EXE", "RDCUBOOT.BIN",
    "RDCUSND.DRV", "RDCUBEEP.DRV", "RDCUMIX.EXE", "RDCUATST.EXE", "RDCUCAM.EXE", "RDCUSND.VOL",
    "PROGMAN.INI", "PROGMAN.RDU", GRPEXE, MANUAL, COMMDRV, COMMHELP,
    "RDCULAP.SYS", "RDCULAP.BIN", "RDCULAPI.MOD",     /* the built-in part, record 0058 */
    "RDCULAPC.EXE", "PLATDRV.SYS", "PLATCORE.BIN", "PLAT.386", "RDCULAP.386", "RDCULAP.INI", "RDCULAP.NEW", LAPANS, LAPTMP,
    TREE16, "RDCUTR12.EXE", "RDCUTRFS.EXE", "OEMSETUP.INF", WAPICOM,
#if PKG_HAS_ENH
    PKG_IMG_ENH,
#endif
#if PKG_HAS_W30
    PKG_IMG_W30,
#endif
#if PKG_HAS_ENH
    "RDCUENHB.386",
#endif
#if PKG_HAS_W30
    "RDCUW30B.386",
#endif
#if PKG_HAS_BT
    PKG_BT_VXD,
#endif
    STFILE, STLOG,
    NULL
};

int tx_name_ok(const char *path)
{
    static const char *const root[] = {
        "CONFIG.SYS", "AUTOEXEC.BAT", "CONFIG.RDU", "AUTOEXEC.RDU",
        "FDCONFIG.SYS", "FDCONFIG.RDU", "FDAUTO.BAT", "FDAUTO.RDU", NULL
    };
    const char *p, *b = base(path), *dot;
    int i, n;

    if (!isupper((unsigned char)path[0]) || path[1] != ':' || path[2] != '\\')
        return 0;
    for (p = path + 3; *p; p += n + (p[n] == '\\')) {
        n = strcspn(p, "\\");
        dot = memchr(p, '.', n);
        if (!n || (dot ? dot - p : n) > 8 || (dot && (n - (dot - p) - 1 > 3 || memchr(dot + 1, '.', n - (dot - p) - 1))))
            return 0;
        for (i = 0; i < n; i++)
            if (islower((unsigned char)p[i]) || strchr("/:*?\"<>| ", p[i]))
                return 0;
    }
    for (i = 0; root[i]; i++)
        if (!strcmp(b, root[i]))
            return b == path + 3;
    /* the manual's pages, in the folder MANUALS only */
    for (i = 0; i < PKG_MANUALS; i++)
        if (!strcmp(b, pkg_manual(i)))
            return b - path > 11 && !strncmp(b - 9, "\\" PKG_MANDIR "\\", 9);
    for (i = 0; tx_any[i]; i++)
        if (!strcmp(b, tx_any[i]))
            return 1;
    return 0;
}

/* a field of digits, the whole field: 0 with its value, -1 where it is empty, has
   anything else in it, or is larger than max */
static int num_dec(const char *s, long *v, int neg_one)
{
    unsigned long x = 0;
    if (neg_one && !strcmp(s, "-1")) {
        *v = -1;
        return 0;
    }
    if (!*s)
        return -1;
    for (; *s; s++) {
        if (!isdigit((unsigned char)*s) || x > (0x7FFFFFFFUL - (unsigned)(*s - '0')) / 10)
            return -1;
        x = x * 10 + (unsigned)(*s - '0');
    }
    *v = (long)x;
    return 0;
}

/* eight hexadecimal digits, upper case, as the journal writes them */
static int num_hex(const char *s, unsigned long *v)
{
    int i;
    unsigned long x = 0;
    for (i = 0; i < 8; i++) {
        if (!isxdigit((unsigned char)s[i]) || islower((unsigned char)s[i]))
            return -1;
        x = (x << 4) | (unsigned long)(isdigit((unsigned char)s[i]) ? s[i] - '0' : s[i] - 'A' + 10);
    }
    if (s[8])
        return -1;
    *v = x;
    return 0;
}

/* a rollback copy whose live file is confirmed gone renamed back: nothing can be lost by
   it. 0, or -1 where something was left (reported) */
static int put_back_roll(const char *live, int ver)
{
    static char rp[PMAX + 4];
    int sl, sr;
    sr = stg_at(rp, live, "RD$", ver);
    if (sr == 0)
        return 0;
    sl = f_state(live);
    if (sr < 0 || sl < 0) {
        printf("  %s or %s cannot be looked at\n", live, rp);
        return -1;
    }
    if (sl == 1) {
        printf("  %s is there beside %s: left\n", rp, live);
        return -1;
    }
    if (f_move(rp, live)) {
        printf("  Cannot put %s back from %s\n", live, rp);
        return -1;
    }
    printf("  %s put back from %s\n", live, rp);
    flush();
    return 0;
}

static int tx_comm_path(const char *path, const char *ini, const char *name)
{
    int prefix = base(ini) - ini;
    const char *file = base(path), *sys;

    if (file - path != prefix + 7 || stricmp(file, name) || strnicmp(ini, path, prefix))
        return 0;
    sys = path + prefix;
    return !strnicmp(sys, "SYSTEM", 6) && (sys[6] == '\\' || sys[6] == '/');
}

/* COMM publishes SYSTEM.INI last. Use each verified stage as the place
   to put a replacement aside before ordinary recovery restores its original. */
static int tx_comm_rollback(int n, char *const *path, int ver,
                            const long *ss, const unsigned long *sc,
                            const long *rs, const unsigned long *rc)
{
    char stage[PMAX + 4], roll[PMAX + 4];
    const char *ini = path[n - 1];
    int i, live, backed, staged, published, ini_backed;

    if (stricmp(base(ini), "SYSTEM.INI") || !tx_comm_path(path[0], ini, COMMDRV) ||
        (n >= 3 && !tx_comm_path(path[1], ini, COMMHELP)))
        return 0;
    if (n == 4) {
        f_aside(stage, ini, "RDU");
        if (stricmp(path[2], stage))
            return 0;
    }
    i = n - 1;
    live = f_state(ini);
    backed = stg_at(roll, ini, "RD$", ver);
    staged = stg_at(stage, ini, "$$$", ver);
    if (live < 0 || backed < 0 || staged < 0 ||
        (backed && !f_match(roll, rs[i], rc[i])) ||
        (staged && !f_match(stage, ss[i], sc[i])))
        return -1;
    published = live && !staged && f_match(ini, ss[i], sc[i]);
    ini_backed = backed;
    /* The INI may have identical old and new bytes. If its rollback copy
       is gone, verify the live pair before treating such an INI as published. */
    if (published && !ini_backed && f_match(ini, rs[i], rc[i])) {
        for (i = 0; i < n - 1; i++) {
            if (!f_match(path[i], ss[i], sc[i])) {
                published = 0;
                break;
            }
        }
    }
    i = n - 1;
    if (!published && (live ? backed || !f_match(ini, rs[i], rc[i]) : !backed))
        return -1;

    for (i = 0; i < n - 1; i++) {
        live = f_state(path[i]);
        backed = stg_at(roll, path[i], "RD$", ver);
        staged = stg_at(stage, path[i], "$$$", ver);
        if (live < 0 || backed < 0 || staged < 0 ||
            (backed && !f_match(roll, rs[i], rc[i])) ||
            (staged && !f_match(stage, ss[i], sc[i])))
            return -1;
        if (published) {
            if (live && f_match(path[i], ss[i], sc[i]))
                continue;
            /* An INI rollback copy proves an edit went live, even on repeat setup. */
            if (live || !ini_backed || !staged || f_move(stage, path[i]))
                return -1;
        } else {
            if (!live || (!backed && f_match(path[i], rs[i], rc[i])))
                continue;
            if (staged || (rs[i] >= 0 && !backed) || !f_match(path[i], ss[i], sc[i]) ||
                f_move(path[i], stage))
                return -1;
            ed_moved = 1;           /* a published file taken back */
        }
        flush();
    }
    return 0;
}

/* Where publication stopped partway, put every original back. Verify
   the entire set first. Each rename or deletion can itself be retried. */
static int tx_group_rollback(int n, char *const *path, const long *ss,
                             const unsigned long *sc, const long *rs,
                             const unsigned long *rc, const long *attrs)
{
    char stage[PMAX + 4], roll[PMAX + 4];
    int i, live, old, backed, staged;

    for (i = 0; i < n && f_match(path[i], ss[i], sc[i]); i++)
        ;
    if (i == n)
        return 0;   /* All replacements are live. Finish cleaning up the committed group. */

    for (i = 0; i < n; i++) {
        live = f_state(path[i]);
        backed = stg_at(roll, path[i], "RD$", 4);
        staged = stg_at(stage, path[i], "$$$", 4);
        old = live == 1 && rs[i] >= 0 && f_match(path[i], rs[i], rc[i]);
        if (live < 0 || backed < 0 || staged < 0 ||
            (backed && !f_match(roll, rs[i], rc[i])) ||
            (staged && !f_match(stage, ss[i], sc[i])) ||
            (live && !old && !f_match(path[i], ss[i], sc[i])) ||
            (rs[i] >= 0 && !old && !backed))
            return -1;
    }
    for (i = n - 1; i >= 0; i--) {
        f_stage(roll, path[i], "RD$");
        f_stage(stage, path[i], "$$$");
        old = rs[i] >= 0 && f_match(path[i], rs[i], rc[i]);
        if (!old && rs[i] < 0 && f_state(path[i]) == 1)     /* newly made by the run, taken away */
            ed_moved = 1;
        if (!old && (f_gone(path[i]) || (rs[i] >= 0 && f_move(roll, path[i]))))
            return -1;
        if (tx_attrs(path[i], attrs[i], ss[i], sc[i], rs[i], rc[i]) ||
            f_gone(roll) || f_gone(stage))
            return -1;
        flush();
    }
    return 1;
}

/* the journal of an interrupted run read and acted on, and the rollback copies of the
   fixed names (CONFIG.SYS at the boot drive's root and its kin) looked for: 0 where there
   is no journal and nothing was left, or the journal was whole and every file is in its
   place; -1 where something is left (reported) and the journal, if any, kept. A journal
   that is not whole (no valid trailer: cut short, or damaged after its renames) is never
   deleted, and from it only a rollback copy whose live file is gone is renamed back; one
   with a line that is not the journal's form, or names this installer does not write,
   or one name twice, changes nothing. ok says whether a recorded name is one this
   installer writes */
int tx_recover(const char *jn, int (*ok)(const char *path), const char *const *fixed)
{
    char *const j = jbuf;
    static char *EDIT_FAR fp[TXMAX];
    static long EDIT_FAR ss[TXMAX], EDIT_FAR rs[TXMAX], EDIT_FAR attrs[TXMAX];
    static unsigned long EDIT_FAR sc[TXMAX], EDIT_FAR rc[TXMAX];
    static char sp[PMAX + 4], rp[PMAX + 4], a2[PMAX + 4], b2[PMAX + 4];
    FILE *f;
    char *l, *e, *q[7];
    size_t len;
    unsigned long c = 0xFFFFFFFFUL, tc, tn;
    long v;
    int n = 0, i, k, whole = 0, form = 1, bad = 0, st, ver = 0;
    void (*nm)(char *out, const char *path, const char *ext);

    st = f_state(jn);
    if (st < 0) {
        printf("Cannot look at the journal %s\n", jn);
        return -1;
    }
    if (st == 0) {
        /* no journal: a rollback copy of a fixed name whose live file is gone, from a run
           whose journal was lost, is put back all the same */
        for (i = 0; fixed && fixed[i]; i++)
            if (put_back_roll(fixed[i], 0))
                bad = 1;
        return bad ? -1 : 0;
    }
    f = fopen(jn, "rb");
    if (!f) {
        printf("Cannot read the journal %s; it is kept\n", jn);
        return -1;
    }
    len = fread(j, 1, sizeof(jbuf) - 1, f);
    if (ferror(f) || fault(ED_READ) || len >= sizeof(jbuf) - 2) {
        fclose(f);
        printf("Cannot read the journal %s; it is kept\n", jn);
        return -1;
    }
    fclose(f);
    j[len] = 0;
    printf("Recovering the files of an interrupted run (%s)\n", jn);
    if (strlen(j) != len)
        form = 0;                       /* a NUL inside: not the journal's form */
    /* the lines: the header, the files, the trailer written last */
    for (l = j; form && *l; l = e + 1) {
        e = strchr(l, '\n');
        if (!e)
            break;                      /* a last line cut short: no trailer */
        if (l == j) {
            if ((strncmp(l, "RDCUTX 1 ", 9) && strncmp(l, "RDCUTX 2 ", 9) &&
                 strncmp(l, "RDCUTX 3 ", 9) && strncmp(l, "RDCUTX 4 ", 9) &&
                 strncmp(l, "RDCUTX 5 ", 9)) || e - l != 17) {
                form = 0;
                break;
            }
            ver = l[7] - '0';
            *e = 0;
            if (num_hex(l + 9, &tc)) {
                form = 0;
                break;
            }
            *e = '\n';
            c = crc_add(c, (const unsigned char *)l, (unsigned)(e - l + 1));
            continue;
        }
        if (!strncmp(l, "END\t", 4)) {
            *e = 0;
            q[1] = strchr(l + 4, '\t');
            if (!q[1] || e[1]) {
                break;                  /* not a trailer that ends the journal */
            }
            *q[1]++ = 0;
            if (num_dec(l + 4, &v, 0) || num_hex(q[1], &tc))
                break;
            tn = (unsigned long)v;
            whole = tn == (unsigned long)n && tc == (c ^ 0xFFFFFFFFUL);
            break;
        }
        c = crc_add(c, (const unsigned char *)l, (unsigned)(e - l + 1));
        *e = 0;
        if (l[0] != 'F' || l[1] != '\t' || n == TXMAX) {
            form = 0;
            break;
        }
        q[0] = l + 2;
        for (k = 1; k < 7; k++) {
            q[k] = strchr(q[k - 1], '\t');
            if (!q[k])
                break;
            *q[k]++ = 0;
        }
        attrs[n] = -1;
        if (k != (ver >= 3 ? 6 : 5) || !*q[0] || strlen(q[0]) > PMAX - 1 ||
            num_dec(q[1], &ss[n], 0) || num_hex(q[2], &sc[n]) ||
            num_dec(q[3], &rs[n], 1) || num_hex(q[4], &rc[n]) ||
            (ver >= 3 && (num_dec(q[5], &attrs[n], 1) || attrs[n] > 65535L ||
                          (attrs[n] >= 0 && rs[n] < 0)))) {
            form = 0;
            break;
        }
        fp[n++] = q[0];
    }
    /* every name one this installer writes, none twice, no two sharing a staged or
       rollback name, in the journal's own version's names */
    nm = ver == 1 ? f_aside : f_stage;
    for (i = 0; form && i < n; i++) {
        if (!ok(fp[i])) {
            printf("  The journal names %s, which this installer does not write\n", fp[i]);
            form = 0;
        }
        nm(sp, fp[i], "$$$");
        for (k = 0; form && k < i; k++) {
            nm(a2, fp[k], "$$$");
            nm(b2, fp[k], "RD$");
            nm(rp, fp[i], "RD$");
            if (!stricmp(fp[i], fp[k]) || !stricmp(sp, a2) || !stricmp(rp, b2)) {
                printf("  The journal names %s and %s, which share a name\n", fp[k], fp[i]);
                form = 0;
            }
        }
    }
    if (!form) {
        printf("  The journal %s is not in its form: nothing done, the journal kept\n", jn);
        return -1;
    }
    if (!whole) {
        /* no valid trailer: cut short before its renames, or damaged after them; only a
           rollback copy whose live file is gone is put back, of the journal's names and of
           the fixed ones, and the journal is kept */
        printf("  The journal %s has no valid end: only files that are gone are put back\n", jn);
        for (i = 0; i < n; i++)
            put_back_roll(fp[i], ver);
        for (i = 0; fixed && fixed[i]; i++)
            put_back_roll(fixed[i], ver);
        printf("  The journal %s is kept: look at the files named above, then delete it\n", jn);
        return -1;
    }
    if (ver == 4) {
        st = tx_group_rollback(n, fp, ss, sc, rs, rc, attrs);
        if (st) {
            if (st < 0 || f_gone(jn)) {
                printf("  Cannot settle the boot configuration; the journal %s is kept\n", jn);
                return -1;
            }
            flush();
            return 0;
        }
    }
    if (ver != 4 && n >= 2 && n <= 4 && tx_comm_rollback(n, fp, ver, ss, sc, rs, rc)) {
        printf("  Cannot settle the communications files and SYSTEM.INI; the journal %s is kept\n", jn);
        return -1;
    }
    for (i = 0; i < n; i++) {
        int sl, sr, ssg;
        sl = f_state(fp[i]);
        sr = stg_at(rp, fp[i], "RD$", ver);
        ssg = stg_at(sp, fp[i], "$$$", ver);
        if (sl < 0 || sr < 0 || ssg < 0) {
            printf("  %s or its copies cannot be looked at\n", fp[i]);
            bad = 1;
            continue;
        }
        if (!sl) {
            if (sr) {
                if (!f_match(rp, rs[i], rc[i]) || f_move(rp, fp[i])) {
                    printf("  %s left: it is not the journal's original of %s, or cannot be renamed\n", rp, fp[i]);
                    bad = 1;
                    continue;
                }
                printf("  %s put back from %s\n", fp[i], rp);
                flush();
            } else if (rs[i] >= 0) {
                printf("  %s is missing and %s is not there\n", fp[i], rp);
                bad = 1;
                continue;
            }
        }
        if (tx_attrs(fp[i], attrs[i], ss[i], sc[i], rs[i], rc[i])) {
            bad = 1;
            continue;
        }
        if (attrs[i] >= 0)
            flush();
        if (sl && sr) {
            /* the swap of this file was done: the original's copy goes */
            if (!f_match(fp[i], ss[i], sc[i]) || !f_match(rp, rs[i], rc[i]) || f_gone(rp)) {
                printf("  %s left: it is not the journal's\n", rp);
                bad = 1;
            }
        }
        if (ssg && (!f_match(sp, ss[i], sc[i]) || f_gone(sp))) {
            printf("  %s left: it is not the journal's\n", sp);
            bad = 1;
        }
    }
    if (!bad && f_gone(jn))
        bad = 1;
    if (bad)
        printf("  The journal %s is kept\n", jn);
    flush();
    return bad ? -1 : 0;
}

/* ---- the uninstaller's files, all of them replaced or none (design record 0009, section
   5.3). Planning, un_file says what becomes of a file and lists it. Then a note beside the
   journal, RDCUTX.STG, names every file to be staged, with the size and CRC-32 of what is
   to be staged, before the first is; the files are staged; f_replace_all swaps them under
   its journal; and the note goes last. So a run cut short at any step leaves a note, a
   journal or both, from which the next run takes the staged files away or settles them */

int un_plan, un_changes;
int (*ed_copy)(const char *src, const char *dst);
unsigned (*ed_clear)(const char *path);
int (*ed_attrs)(const char *path, unsigned *attr);
int (*ed_restore)(const char *path, unsigned attr);

struct un_stage_entry {
    char path[PMAX];
    char back, made;
    char staged;                /* the live file's staged name made by this run */
    char bstaged;               /* the kept original's staged name made by this run */
    char ours;                  /* Setup took the original, and the file is as recorded */
    long size;
    unsigned long crc;
};
/* Outside DGROUP in the 16-bit programs, like jbuf. */
#ifdef __I86__
static struct un_stage_entry __far un[TXMAX];
#else
static struct un_stage_entry un[TXMAX];
#endif
static int nun;

static int drv_names;                   /* the drivers any SYSTEM.INI sys_remove read still names: 1, 2, 4 */
static int sav_bad;                     /* a saved value the reversal would put back is not valid */
static int st_whole(const char *path, const char *bak);
static int st_ours(const char *path);
static int st_written(const char *path, long size, unsigned long crc);
static int sav_check(const char *win, int slot, const char *sec, const char *key, const char *v,
                     const char *instead);
static const char *const *un_names;     /* the package's files the uninstaller may delete (un_watch) */
static unsigned long un_refs[2];        /* those a line of a file it edits still names, by bit */
#define UN_MOST 64
static int names_file(const char *v, const char *f);

void un_watch(const char *const *names)
{
    un_names = names;
    un_refs[0] = un_refs[1] = 0;
}

int un_ref(const char *file)
{
    int k;
    for (k = 0; un_names && un_names[k] && k < UN_MOST; k++)
        if (!stricmp(un_names[k], file))
            return (int)((un_refs[k >> 5] >> (k & 31)) & 1);
    return 0;
}

/* every line of the text a file of the uninstaller's will hold, comments included, looked at
   for each watched file's name (names_file, read wide): a file still named is kept */
static void un_scan(TEXT *t)
{
    int i, k;
    for (k = 0; un_names && un_names[k] && k < UN_MOST; k++)
        for (i = 0; i < t->n; i++)
            if (names_file(t->l[i], un_names[k])) {
                un_refs[k >> 5] |= 1UL << (k & 31);
                break;
            }
}

void un_reset(void)
{
    nun = un_plan = un_changes = 0;
    drv_names = 0;
    un_refs[0] = un_refs[1] = 0;
}

/* a file that is not the run's own renamed aside, nothing of it lost */
static int f_keep(const char *path)
{
    static char kp[PMAX + 4];
    char ext[4];
    int i;
    strcpy(ext, "U$0");
    for (i = 0; i < 10; i++) {
        ext[2] = (char)('0' + i);
        f_aside(kp, path, ext);
        if (f_state(kp) == 0 && !f_move(path, kp)) {
            printf("  %s is not this program's: now %s\n", path, kp);
            return 0;
        }
    }
    return -1;
}

/* the size and CRC-32 of the text as t_write writes it */
static void t_print(TEXT *t, long *size, unsigned long *crc)
{
    unsigned long c = 0xFFFFFFFFUL;
    int i, n;
    *size = 0;
    for (i = 0; i < t->n; i++) {
        n = strlen(t->l[i]);
        c = crc_add(c, (const unsigned char *)t->l[i], n);
        *size += n;
        n = strlen(t_ending(t, i));
        c = crc_add(c, (const unsigned char *)t_ending(t, i), n);
        *size += n;
    }
    if (t->ctrl_z) {
        c = crc_add(c, (const unsigned char *)"\032", 1);
        *size += 1;
    }
    *crc = c ^ 0xFFFFFFFFUL;
}

static int t_same_endings(TEXT *a, TEXT *b)
{
    int i;

    for (i = 0; i < a->n; i++)
        if (strcmp(t_ending(a, i), t_ending(b, i)))
            return 0;
    return 1;
}

static int un_stage(const char *jn, TEXT *t, const char *path, int changed, int keep_original)
{
    char bak[PMAX + 4], tmp[PMAX + 4], bst[PMAX + 4];
    TEXT *o;
    FILE *f;
    int have, same = 0, equal = 0, bad, k;

    un_scan(t);

    f_aside(bak, path, "RDU");
    f_stage(tmp, path, "$$$");
    have = f_state(bak);
    if (have < 0) {
        printf("  Cannot read %s\n", bak);
        return -1;
    }
    if (have) {
        /* the kept original read as the text was: a text that keeps its trailing Ctrl-Z
           is the original only with the same mark, so that putting the original back
           never adds or drops one */
        o = t_new();
        same = (t->marked ? t_load_marked(o, bak) : t_load(o, bak)) == 0 && t_same(o, t) &&
               o->ctrl_z == t->ctrl_z;
        if (same && !stricmp(base(path), "SYSTEM.INI"))
            same = t_same_endings(o, t);
        t_free(o);
        equal = same;
        /* a whole original back only where all three tests hold (record 0048, 10.3); the
           first and third are said whatever the second gives */
        if (!st_whole(path, bak))
            same = 0;
    }
    sav_bad = 0;
    /* a text that already reads as the original is not said to differ from it */
    if (!equal && have)
        printf("  %s differs from the original kept in %s, which is left\n", path, bak);
    if (!same && !changed)
        return 0;
    for (k = 0; k < nun && stricmp(un[k].path, path); k++) ;
    if (un_plan) {
        if (nun == TXMAX || k < nun)
            return -1;
        strcpy(un[k].path, path);
        un[k].back = (char)same;
        un[k].made = un[k].staged = un[k].bstaged = 0;
        un[k].ours = (char)(!same && st_ours(path));
        if (!same)
            t_print(t, &un[k].size, &un[k].crc);
        else if (f_print(bak, &un[k].size, &un[k].crc)) {
            printf("  Cannot read %s\n", bak);
            return -1;
        }
        nun++;
        if (same)
            printf("  %s to be put back from %s\n", path, bak);
        else
            printf("  %s to be changed\n", path);
        un_changes++;
        return 0;
    }
    if (k == nun || un[k].back != same)
        return -1;
    /* Setup never edits PROGMAN.INI. Its transaction rollback copy is enough
       when removing the group, and any preexisting backup is still honored. */
    if (!same && !have && keep_original) {
        /* a mark left without its .RDU goes before the copy is made, so that this copy, of
           a file with later changes, is never read as one Setup took (section 10.3) */
        if (st_unset(st_cur, STS_ORIGINALS, path) && st_keep(jn)) {
            printf("  Cannot write backup %s\n", bak);
            return -1;
        }
        /* the kept original is staged under the backup's own staged name, not the live
           file's, so that f_replace below reads it where ed_copy wrote it */
        f_stage(bst, bak, "$$$");
        if (ed_copy(path, bst)) {
            printf("  Cannot write backup %s\n", bak);
            return -1;
        }
        un[k].bstaged = 1;
        /* a journal that stays names this file's staged name too, so nothing is staged
           under it before the next run has settled that journal */
        if (fault(ED_STEP) || f_replace(jn, bak) || f_state(jn)) {
            printf("  Cannot write backup %s\n", bak);
            return -1;
        }
        un[k].bstaged = 0;
        un[k].made = 1;
    }
    if (same) {
        bad = ed_copy(bak, tmp);
        un[k].staged = (char)!bad;
    } else {
        f = f_create(tmp);
        bad = !f;
        un[k].staged = (char)!bad;
        if (f) {
            bad = t_write(t, f);
            if (fclose(f))
                bad = 1;
        }
    }
    if (bad || fault(ED_STEP)) {
        printf("  Cannot write %s (disk full?)\n", tmp);
        return -1;
    }
    return 0;
}

int un_file(const char *jn, TEXT *t, const char *path, int changed)
{
    return un_stage(jn, t, path, changed, 1);
}

int un_group_file(const char *jn, TEXT *t, const char *path, int changed)
{
    return un_stage(jn, t, path, changed, 0);
}

/* the note written beside the journal with extension ext (STG, or SSG for the state file's
   own stage), under its name with '$' last until it is whole: 0, or -1 with none left. With
   no file to stage there is none */
static int stage_note(const char *jn, const char *ext, const struct un_stage_entry *items, int n,
                      int ver)
{
    static char nt[PMAX + 4], tmp[PMAX + 4], ln[PMAX + 40];
    char te[4];
    unsigned long c = 0xFFFFFFFFUL;
    FILE *f;
    int i, bad = 0;

    if (!n)
        return 0;
    strcpy(te, ext);
    te[2] = '$';
    f_aside(nt, jn, ext);
    f_aside(tmp, jn, te);
    if (f_state(nt))
        return -1;
    f = f_create(tmp);
    if (!f) {
        printf("  Cannot write %s (disk full?)\n", tmp);
        return -1;
    }
    for (i = -1; i <= n; i++) {
        if (i < 0)
            sprintf(ln, "RDCUST %d %08lX\n", ver, (unsigned long)time(NULL));
        else if (i < n)
            sprintf(ln, "S\t%s\t%ld\t%08lX\n", items[i].path, items[i].size, items[i].crc);
        else
            sprintf(ln, "END\t%d\t%08lX\n", n, c ^ 0xFFFFFFFFUL);
        if (i < n)
            c = crc_add(c, (const unsigned char *)ln, strlen(ln));
        if (fault(ED_WRITE) || fputs(ln, f) == EOF)
            bad = 1;
    }
    if (fflush(f) || ferror(f))
        bad = 1;
    if (fclose(f))
        bad = 1;
    flush();
    if (bad || fault(ED_STEP) || (ver == 3 ? rename(tmp, nt) : f_move(tmp, nt))) {
        printf("  Cannot write %s (disk full?)\n", tmp);
        f_gone(tmp);
        return -1;
    }
    flush();
    return 0;
}

int pk_note(const char *jn, int n, const char *const *path)
{
    struct un_stage_entry *it;
    int i, r = 0;

    if (!n)
        return 0;
    it = calloc(n, sizeof(*it));
    if (!it)
        return -1;
    for (i = 0; i < n; i++)
        if (strlen(path[i]) >= sizeof(it[i].path))
            r = -1;
        else
            strcpy(it[i].path, path[i]);
    if (!r)
        r = stage_note(jn, "PSG", it, n, 3);
    free(it);
    return r;
}

void pk_note_gone(const char *jn)
{
    char f[PMAX + 4];

    f_aside(f, jn, "PSG");
    if (f_state(f) && f_gone(f))
        warn("cannot delete %s", f);
}

int un_begin(const char *jn)
{
    return stage_note(jn, "STG", un, nun, 2);
}

/* what this run staged and copied taken away again: 0, or -1 with the note, or the journal
   and the note, kept for the next run */
int un_undo(const char *jn)
{
    char f[PMAX + 4], g[PMAX + 4];
    int k, bad = 0;

    if (f_state(jn))
        return -1;
    for (k = 0; k < nun; k++) {
        f_stage(f, un[k].path, "$$$");
        if (un[k].staged && f_gone(f))
            bad = 1;
        /* a kept original being made is staged under its own name, not the live file's */
        f_aside(g, un[k].path, "RDU");
        if (un[k].made && f_gone(g))
            bad = 1;
        f_stage(f, g, "$$$");
        if (un[k].bstaged && f_gone(f))
            bad = 1;
    }
    f_aside(f, jn, "STG");
    if (!bad && f_gone(f))
        bad = 1;
    flush();
    return bad ? -1 : 0;
}

/* every staged file swapped in under one journal, undone together where one cannot be; then
   the note and the kept originals put back are deleted: 0, or -1, un_undo's to settle */
int un_swap(const char *jn)
{
    static const char *p[TXMAX];
    char f[PMAX + 4];
    int k, r, n = 0, gone = 0;

    /* CONFIG.SYS and PROGMAN.INI were in the preview, and with ed_hold get no new text */
    for (k = 0; k < nun; k++)
        if (!ed_hold || un[k].staged)
            p[n++] = un[k].path;
    r = n ? replace_all(jn, n, p, ed_attrs != NULL, TX_NORMAL) : 0;
    if (r) {
        printf("  Cannot replace the files\n");
        return -1;
    }
    f_aside(f, jn, "STG");
    if (f_gone(f))
        warn("cannot delete %s", f);
    for (k = 0; k < nun; k++) {
        if (ed_hold && !un[k].staged)
            continue;
        f_aside(f, un[k].path, "RDU");
        lg(un[k].back ? "put back %s" : "edited %s", un[k].path);
        if (!un[k].back) {
            if (f_state(f) == 1)
                say("  %s updated (original: %s)\n", un[k].path, f);
            else
                say("  %s updated\n", un[k].path);
            /* the removal's own edit is recorded as Setup's was, so that a later edit of this
               run that leaves the original's text can still give it back (section 10.3) */
            if (un[k].ours && !st_written(un[k].path, un[k].size, un[k].crc))
                gone = 1;
            continue;
        }
        if (ed_clear && !ed_hold)
            ed_clear(f);
        if (f_gone(f))
            warn("cannot delete %s", f);
        else if (st_unset(st_cur, STS_ORIGINALS, un[k].path) |
                 st_unset(st_cur, STS_WRITTEN, un[k].path))
            gone = 1;
        printf("  %s put back from %s\n", un[k].path, f);
    }
    nun = 0;
    /* the .RDU first, its keys after it: a mark left by a reset counts as none */
    if (gone && st_keep(jn))
        warn("cannot write %s", st_curpath);
    return 0;
}

/* 1 where the file is a whole journal or note, from its header to its trailer, by the
   trailer's count and CRC-32; 0 where it is not, or cannot be read */
static int j_whole(const char *path)
{
    unsigned long c = 0xFFFFFFFFUL, tc;
    char *l, *e, *q;
    long v;
    int n = -1, ok = 0;
    size_t len;
    FILE *f = fopen(path, "rb");

    if (!f)
        return 0;
    len = fread(jbuf, 1, sizeof(jbuf) - 1, f);
    if (ferror(f) || len >= sizeof(jbuf) - 2)
        len = 0;
    fclose(f);
    jbuf[len] = 0;
    if (strlen(jbuf) != len)
        return 0;
    for (l = jbuf; *l && (e = strchr(l, '\n')) != NULL; l = e + 1) {
        if (n >= 0 && !strncmp(l, "END\t", 4)) {
            *e = 0;
            q = strchr(l + 4, '\t');
            if (q && !e[1]) {
                *q++ = 0;
                ok = !num_dec(l + 4, &v, 0) && v == n && !num_hex(q, &tc) && tc == (c ^ 0xFFFFFFFFUL);
            }
            break;
        }
        c = crc_add(c, (const unsigned char *)l, (unsigned)(e - l + 1));
        if (n < 0) {
            *e = 0;
            if ((strncmp(l, "RDCUTX 1 ", 9) && strncmp(l, "RDCUTX 2 ", 9) &&
                 strncmp(l, "RDCUTX 3 ", 9) && strncmp(l, "RDCUTX 4 ", 9) &&
                 strncmp(l, "RDCUTX 5 ", 9) && strncmp(l, "RDCUST 1 ", 9) && strncmp(l, "RDCUST 2 ", 9) &&
                 strncmp(l, "RDCUST 3 ", 9)) || num_hex(l + 9, &tc))
                break;
        }
        n++;
    }
    return ok;
}

/* a journal or note still under the name it is written by, so that nothing was done from
   it: deleted only where it is whole; anything else, an empty file or a part of one that
   may be another's, is put aside */
static int tmp_gone(const char *path)
{
    int st = f_state(path);
    if (st <= 0)
        return st;
    return j_whole(path) ? f_gone(path) : f_keep(path);
}

/* set while a run takes its own staging note away: no earlier run to report */
static int un_own;

/* an interrupted run's note (ext STG, or SSG) acted on, after tx_recover has settled its
   journal: each staged file that is empty, or is what was to be staged, or is a copy of its
   file (a kept original being made) is deleted, any other put aside. 0 where nothing is left;
   -1 with the note kept, also where the note is not in its form or names another file */
static int note_recover(const char *jn, const char *ext, int (*ok)(const char *path))
{
    static char sp[PMAX + 4], nt[PMAX + 4];
    char bk[PMAX + 4];
    char *l, *e, *q[3], *nm[TXMAX];
    long v, sz[TXMAX], s;
    unsigned long c = 0xFFFFFFFFUL, tc, cr[TXMAX], x;
    size_t len;
    FILE *f;
    int i, n = 0, st, whole = 0, head = 0, bad = 0, ver = 0;

    f_aside(nt, jn, ext);
    st = f_state(nt);
    if (st == 0)
        return 0;
    f = st < 0 ? NULL : fopen(nt, "rb");
    if (!f) {
        printf("Cannot read the journal %s; it is kept\n", nt);
        return -1;
    }
    len = fread(jbuf, 1, sizeof(jbuf) - 1, f);
    if (ferror(f) || len >= sizeof(jbuf) - 2) {
        fclose(f);
        printf("Cannot read the journal %s; it is kept\n", nt);
        return -1;
    }
    fclose(f);
    jbuf[len] = 0;
    if (!un_own)
        printf("Recovering the files of an interrupted run (%s)\n", nt);
    /* a NUL inside is not the note's form */
    for (l = strlen(jbuf) == len ? jbuf : jbuf + len; *l; l = e + 1) {
        e = strchr(l, '\n');
        if (!e)
            break;
        if (!strncmp(l, "END\t", 4)) {
            *e = 0;
            q[0] = strchr(l + 4, '\t');
            if (q[0] && !e[1]) {
                *q[0]++ = 0;
                whole = head && !num_dec(l + 4, &v, 0) && v == n && !num_hex(q[0], &tc) && tc == (c ^ 0xFFFFFFFFUL);
            }
            break;
        }
        c = crc_add(c, (const unsigned char *)l, (unsigned)(e - l + 1));
        *e = 0;
        if (l == jbuf) {
            if ((strncmp(l, "RDCUST 1 ", 9) && strncmp(l, "RDCUST 2 ", 9) &&
                 strncmp(l, "RDCUST 3 ", 9)) || num_hex(l + 9, &tc))
                break;
            head = 1;
            ver = l[7] - '0';
            continue;
        }
        if (n == TXMAX || l[0] != 'S' || l[1] != '\t' || (q[0] = strchr(l + 2, '\t')) == NULL)
            break;
        *q[0]++ = 0;
        if ((q[1] = strchr(q[0], '\t')) == NULL)
            break;
        *q[1]++ = 0;
        if (strlen(l + 2) > PMAX - 1 || num_dec(q[0], &sz[n], 0) || num_hex(q[1], &cr[n]))
            break;
        nm[n++] = l + 2;
    }
    for (i = 0; whole && i < n; i++)
        if (!ok(nm[i]))
            whole = 0;
    if (!whole) {
        printf("  The journal %s is not in its form: nothing done, the journal kept\n", nt);
        return -1;
    }
    for (i = 0; i < n; i++) {
        st = stg_at(sp, nm[i], "$$$", ver);
        if (st == 0)
            continue;
        if (st < 0 || f_print(sp, &s, &x)) {
            printf("  %s or its copies cannot be looked at\n", nm[i]);
            bad = 1;
            continue;
        }
        /* a package copy (PSG) is the run's own by its name, whole or cut short */
        if (!strcmp(ext, "PSG") || s == 0 || (s == sz[i] && x == cr[i]) ||
            (ver < 3 && f_match(nm[i], s, x)))
            st = f_gone(sp);
        else
            st = f_keep(sp);
        if (st) {
            printf("  %s left: it cannot be deleted\n", sp);
            bad = 1;
        }
    }
    /* a kept original's staged name, left by a backup made but not yet swapped in: its
       content is the file's own, so it is deleted where that matches and put aside else */
    for (i = 0; ver < 3 && i < n; i++) {
        f_aside(bk, nm[i], "RDU");
        st = stg_at(sp, bk, "$$$", ver);
        if (st == 0)
            continue;
        if (st < 0 || f_print(sp, &s, &x)) {
            printf("  %s or its copies cannot be looked at\n", nm[i]);
            bad = 1;
            continue;
        }
        if (s == 0 || f_match(nm[i], s, x))
            st = f_gone(sp);
        else
            st = f_keep(sp);
        if (st) {
            printf("  %s left: it cannot be deleted\n", sp);
            bad = 1;
        }
    }
    if (!bad && f_gone(nt))
        bad = 1;
    if (bad)
        printf("  The journal %s is kept\n", nt);
    flush();
    return bad ? -1 : 0;
}

/* the notes under the names they are written by, then the uninstaller's and the
   communications publication's note (STG), then the state file's (SSG): its stage is written
   only once the note names it, so that a stage cut short before its journal is the note's to
   settle (record 0048, section 10.1) */
int un_recover(const char *jn, int (*ok)(const char *path))
{
    static const char *const tmp[] = { "$$$", "ST$", "SS$", "PS$" };
    char sp[PMAX + 4];
    int i;

    for (i = 0; i < 4; i++) {
        f_aside(sp, jn, tmp[i]);
        if (tmp_gone(sp)) {
            printf("%s cannot be deleted\n", sp);
            return -1;
        }
    }
    return note_recover(jn, "STG", ok) || note_recover(jn, "SSG", ok) ||
           note_recover(jn, "PSG", ok) ? -1 : 0;
}
#undef printf
#ifdef RDCU_WINSETUP
#define printf w_printf
#endif

int tx_state(const char *jn, int (*ok)(const char *path), const char *const *fixed)
{
    int r;

    tx_look = 1;
    tx_acts = 0;
    r = tx_recover(jn, ok, fixed) || un_recover(jn, ok);
    tx_look = 0;
    return r ? TXS_REFUSE : tx_acts ? TXS_SETTLE : TXS_NONE;
}

/* ---------------------------------------------------------------- CONFIG.SYS */

/* Ignore FreeDOS menu and confirmation prefixes when looking for conflicts. */
static const char *cfg_prefix(const char *p)
{
    const char *digits;

    p = skipws(p);
    for (;;) {
        digits = p;
        while (*p >= '0' && *p <= '9')
            p++;
        if (*p == '?' || (p == digits && *p == '!'))
            p = skipws(p + 1);
        else
            return digits;
    }
}

/* A slash can attach a switch after an 8.3 driver or program filename. */
static int cfg_driver_name(const char *file, const char *end)
{
    static const char invalid[] = " .\"*+,/:;<=>?[\\]|";
    const char *dot;

    if (end > file && end[-1] == '"')
        end--;
    dot = memchr(file, '.', end - file);
    return dot && dot > file && dot - file <= 8 && end - dot == 4 &&
           strcspn(file, invalid) == (size_t)(dot - file) &&
           (!strnicmp(dot, ".SYS", 4) || !strnicmp(dot, ".EXE", 4));
}

static int cfg_slash_path(const char *p, const char *end)
{
    const char *file = p + 1;

    for (p = file; p < end && *p != ';'; p++)
        if (*p == '/' || *p == '\\') {
            if (cfg_driver_name(file, p))
                return 1;
            file = p + 1;
        }
    return cfg_driver_name(file, p);
}

/* The first argument of a driver command, after any DEVICEHIGH options. */
static const char *load_arg(const char *ln, int *chain, const char **end, int partial)
{
    char key[16];
    const char *p = chain ? cfg_prefix(ln) : skipws(ln);
    const char *s, *eq, *slash;
    int k = 0;

    while (*p && *p != '=' && !SP(*p) && k < 15)
        key[k++] = (char)toupper((unsigned char)*p++);
    key[k] = 0;
    if (k && key[k - 1] == '?')
        key[--k] = 0;
    if (chain)
        *chain = !strcmp(key, "CHAIN");
    if (strcmp(key, "DEVICE") && strcmp(key, "DEVICEHIGH") &&
        (!chain || (!*chain && strcmp(key, "INSTALL") && strcmp(key, "INSTALLHIGH"))))
        return NULL;
    p = skipws(p);
    /* MemMaker's DEVICEHIGH /L:1,9072 =path: the switches before the '=' */
    while (*p == '/' && (!chain || !strcmp(key, "DEVICEHIGH"))) {
        if (chain && cfg_slash_path(p, p + strcspn(p, " \t")))
            break;
        while (*p && *p != '=' && !SP(*p))
            p++;
        p = skipws(p);
    }
    if (*p == '=')
        p++;
    else if (!chain)
        return NULL;
    for (;;) {
        p = skipws(p);
        if (!*p)
            return NULL;
        s = p;
        if (chain && *s == '"') {
            p = strchr(s + 1, '"');
            if (!p) {
                if (!partial || !*chain)
                    return NULL;
                p = s + strlen(s);
            }
            if (*p && p[1] && !SP(p[1]) && p[1] != '/' && p[1] != ';')
                return NULL;
            *end = p;
            return s;
        }
        while (*p && !SP(*p))
            p++;
        eq = memchr(s, '=', p - s);
        slash = chain ? memchr(s, '/', p - s) : NULL;
        if ((*s == '/' && (!chain || (!*chain && !cfg_slash_path(s, p)))) ||
            (eq && (!slash || eq < slash)))
            continue;       /* DEVICEHIGH /L:... or SIZE=... */
        *end = p;
        return s;
    }
}

/*
 * 1 if the line loads driver 'name' with DEVICE= or DEVICEHIGH=. The path of
 * the driver and the options after it are returned when the buffers are given.
 */
/* the forms DOS takes for a line of our own drivers: a path in quotes, and a switch or a
   comment attached to the name. s to *end is the argument as load_arg reads it: the file's
   path into s and end */
static const char *own_arg(const char *s, const char **end, const char *name)
{
    size_t n = strlen(name);
    const char *p, *q;

    if (*s == '"') {
        q = strchr(s + 1, '"');
        if (q) {
            *end = q;
            return s + 1;
        }
    }
    for (p = s; p + n <= *end; p++)
        if (!strnicmp(p, name, n) && (p == s || p[-1] == '\\' || p[-1] == '/' || p[-1] == ':') &&
            (p[n] == '/' || p[n] == ';')) {
            *end = p + n;
            break;
        }
    return s;
}

static int own_name(const char *name)
{
    /* and the mouse drivers lap_mouse asks for, which take a switch the same way */
    return !strnicmp(name, "RDCU", 4) || !stricmp(name, "PLATDRV.SYS") ||
           strstr(name, "MOUSE") != NULL;
}

const char *dev_tail(const char *ln, const char *name, char *path)
{
    char tok[PMAX];
    const char *p, *s = load_arg(ln, NULL, &p, 0);
    int n, k, quoted = 0;

    if (s && name && own_name(name)) {
        const char *a = own_arg(s, &p, name);

        quoted = a != s;
        s = a;
    }
    if (!s || p - s >= PMAX)
        return 0;
    n = p - s;
    memcpy(tok, s, n);
    tok[n] = 0;
    if (name && stricmp(base(tok), name))
        return 0;
    if (path) {
        for (k = 0; k < n; k++)
            if (tok[k] == '/')
                tok[k] = '\\';
        strcpy(path, tok);
    }
    return skipws(p + quoted);
}

int dev_line(const char *ln, const char *name, char *path, char *opts)
{
    const char *tail = dev_tail(ln, name, path);
    if (!tail)
        return 0;
    if (opts) {
        strncpy(opts, tail, 255);
        opts[255] = 0;
        rtrim(opts);
    }
    return 1;
}

static int span_equal(const char *p, size_t n, const char *name)
{
    return n == strlen(name) && !strnicmp(p, name, n);
}

/* 1 if a line with a number, ! or ? of FreeDOS's menu loads driver name, with or
   without the '=' */
static int menu_file(const char *ln, const char *name, char *path)
{
    const char *p, *end, *file, *start;
    int chain, quoted;

    /* DEVICE and DEVICEHIGH alone: INSTALL runs a program, not a driver */
    if (cfg_prefix(ln) == skipws(ln) || strnicmp(cfg_prefix(ln), "DEVICE", 6))
        return 0;
    p = load_arg(ln, &chain, &end, 0);
    if (!p || chain)
        return 0;
    quoted = *p == '"';
    if (quoted)
        p++;
    for (start = file = p; p < end; p++) {
        if (!quoted && (*p == ';' || (cfg_driver_name(file, p) && *p == '/')))
            break;
        if (*p == '\\' || *p == '/' || *p == ':')
            file = p + 1;
    }
    if (!span_equal(file, p - file, name))
        return 0;
    if (path) {
        /* a path too long to hold is told as none to a caller that wants it */
        if (p - start >= PMAX)
            return 0;
        memcpy(path, start, p - start);
        path[p - start] = 0;
    }
    return 1;
}

int menu_loads(const char *ln, const char *name)
{
    return menu_file(ln, name, NULL);
}

/* 1 where ln loads driver 'name' in any form Setup counts, FreeDOS's menu form
   with or without the '=' too; path gets the file it names */
int driver_line(const char *ln, const char *name, char *path)
{
    return dev_line(ln, name, path, NULL) || menu_file(ln, name, path);
}

/* Known DOS USB drivers and their disk/CD companions that Setup refuses; USBWIN 1.3's
   driver and CD device are WINUSB's renamed (record 0048, section 1.1, task 4.25). */
static const char *const usb_drivers[] = {
    "WINUSB.SYS", "USBWIN.SYS", "USBWCD.SYS", "USBASPI.SYS", "DI1000DD.SYS", "ASPIUHCI.SYS",
    "ASPIOHCI.SYS", "ASPIEHCI.SYS", "USBCD.SYS", "USBDRV.SYS", NULL
};

static const char *cfg_usb_driver(const char *line, const char **target, size_t *target_len,
                                  int partial)
{
    const char *p, *end, *file;
    int k, quoted, chain;

    p = load_arg(line, &chain, &end, partial);
    if (!p)
        return NULL;
    quoted = *p == '"';
    if (quoted)
        p++;
    file = p;
    if (chain) {
        if (!quoted) {
            const char *comment = memchr(p, ';', end - p);
            if (comment)
                end = comment;
        }
        *target = p;
        *target_len = end - p;
        return NULL;
    }
    while (p < end) {
        if (!quoted && (*p == ';' || (*p == '/' && cfg_driver_name(file, p))))
            break;
        if (*p == '\\' || *p == ':' || *p == '/')
            file = p + 1;
        p++;
    }
    if (!quoted && p > file && p[-1] == '"')
        p--;
    for (k = 0; usb_drivers[k]; k++)
        if (span_equal(file, p - file, usb_drivers[k]))
            return usb_drivers[k];
    return NULL;
}

static int is_section(const char *ln)
{
    return *skipws(ln) == '[';
}

/* drivers that RDCUDOS.SYS must follow: XMS and memory managers */
static int is_anchor(const char *ln)
{
    static const char *const after[] = {
        "HIMEM.SYS", "HIMEMX.EXE", "HIMEMX.SYS", "EMM386.EXE", "JEMM386.EXE",
        "JEMMEX.EXE", "QEMM386.SYS", "386MAX.SYS",
        NULL
    };
    int i;
    for (i = 0; after[i]; i++)
        if (dev_line(ln, after[i], NULL, NULL))
            return 1;
    return 0;
}

/* ---- the configurations of a multi-configuration CONFIG.SYS (MS-DOS 6): the lines DOS
   runs for each, in the order it runs them (design record 0009, section 4.2). What the
   installer cannot read whole (more menu items or commands than these, a block name
   longer than MS-DOS's 70 characters, INCLUDE= nested deeper or in a cycle) sets cfg_err,
   and then nothing is written */

#define MAXCFG  16
#define MAXSEQ  (MAXL + 64)
#define MAXNAME 70
#define MAXINC  8

static int cfg_err;

/* the name of a block's header line [name] into name (MAXNAME + 1 characters): 1, or 0
   when it is no header */
static int blk_name(const char *ln, char *name)
{
    const char *p = skipws(ln), *q;
    int n;
    if (*p != '[')
        return 0;
    p = skipws(p + 1);
    q = strchr(p, ']');
    n = q ? (int)(q - p) : 0;
    if (n > MAXNAME) {
        cfg_err = 1;
        n = MAXNAME;
    }
    memcpy(name, p, n);
    name[n] = 0;
    rtrim(name);
    return 1;
}

/* KEY=value: 1 with the value up to a comma into val, when the key is key */
static int key_val(const char *ln, const char *key, char *val)
{
    const char *p = skipws(ln);
    int n = strlen(key);
    if (strnicmp(p, key, n))
        return 0;
    p = skipws(p + n);
    if (*p != '=')
        return 0;
    p = skipws(p + 1);
    for (n = 0; p[n] && p[n] != ','; n++) {
        if (n == MAXNAME) {
            cfg_err = 1;
            break;
        }
        val[n] = p[n];
    }
    val[n] = 0;
    rtrim(val);
    return 1;
}

/* the header line of block name, -1 when there is none */
static int blk_find(TEXT *t, const char *name)
{
    char b[MAXNAME + 1];
    int i;
    for (i = 0; i < t->n; i++)
        if (blk_name(t->l[i], b) && !stricmp(b, name))
            return i;
    return -1;
}

/* the configurations: the menu items of [MENU] and of the submenus it names, or one, "",
   where there is no [MENU] block; their number */
static int cfg_names(TEXT *t, char names[MAXCFG][MAXNAME + 1])
{
    char menus[MAXCFG][MAXNAME + 1], b[MAXNAME + 1], v[MAXNAME + 1];
    int nm = 0, nc = 0, k, i, h;

    if (blk_find(t, "MENU") < 0) {
        names[0][0] = 0;
        return 1;
    }
    strcpy(menus[nm++], "MENU");
    for (k = 0; k < nm; k++) {
        h = blk_find(t, menus[k]);
        for (i = h + 1; h >= 0 && i < t->n && !blk_name(t->l[i], b); i++) {
            if (key_val(t->l[i], "MENUITEM", v) && v[0]) {
                if (nc == MAXCFG)
                    cfg_err = 1;
                else
                    strcpy(names[nc++], v);
            } else if (key_val(t->l[i], "SUBMENU", v) && v[0]) {
                if (nm == MAXCFG)
                    cfg_err = 1;
                else
                    strcpy(menus[nm++], v);
            }
        }
    }
    return nc;
}

static int seq_add(int *seq, int n, int v)
{
    if (n < MAXSEQ)
        seq[n++] = v;
    else
        cfg_err = 1;
    return n;
}

/* the lines of block h run for configuration cfg, INCLUDE= blocks in their place, each
   INCLUDE= line itself after the lines it brings; stack holds the blocks being included,
   so that a block that includes itself, at any depth, is a cycle */
static int seq_blk(TEXT *t, int h, int *seq, int n, int *stack, int depth)
{
    char b[MAXNAME + 1], v[MAXNAME + 1];
    int i, g, k;
    for (i = h + 1; i < t->n && !blk_name(t->l[i], b); i++) {
        if (key_val(t->l[i], "INCLUDE", v)) {
            g = blk_find(t, v);
            for (k = 0; k < depth; k++)
                if (stack[k] == g)
                    cfg_err = 1;
            if (g == h || depth >= MAXINC)
                cfg_err = 1;
            if (g >= 0 && !cfg_err) {
                stack[depth] = h;
                n = seq_blk(t, g, seq, n, stack, depth + 1);
            }
        }
        n = seq_add(seq, n, i);
    }
    return n;
}

/* the lines DOS runs for configuration cfg: those before the first block and each
   [COMMON] block where they stand, the block named cfg (its header too, as a mark of where
   the block begins) with its INCLUDE= blocks; never a menu block */
static int cfg_seq(TEXT *t, const char *cfg, int *seq)
{
    char b[MAXNAME + 1];
    int stack[MAXINC + 1];
    int i, n = 0, run = 1;
    for (i = 0; i < t->n; i++) {
        if (blk_name(t->l[i], b)) {
            run = 0;
            if (!stricmp(b, "COMMON") || (cfg[0] && !stricmp(b, cfg))) {
                if (cfg[0] && !stricmp(b, cfg))
                    n = seq_add(seq, n, i);
                n = seq_blk(t, i, seq, n, stack, 0);
            }
            continue;
        }
        if (run)
            n = seq_add(seq, n, i);
    }
    return n;
}

/* drivers that give XMS memory: a configuration without one gets no RDCUDOS.SYS line
   (roadmap question 137); the memory managers that need an XMS driver
   order the line but give none */
static int is_xms(const char *ln)
{
    static const char *const xms[] = {
        "HIMEM.SYS", "HIMEMX.EXE", "HIMEMX.SYS", "JEMMEX.EXE", "QEMM386.SYS", "386MAX.SYS", NULL
    };
    int i;
    for (i = 0; xms[i]; i++)
        if (dev_line(ln, xms[i], NULL, NULL))
            return 1;
    return 0;
}

/* WINAUDIO.SYS, or AUDIOWIN.SYS as it may be named, which stays loaded on a PC whose only
   sound is USB audio only where the driver stands before it: ours goes in front of it, and
   the DEVICE lines from it on follow ours */
static int is_winaudio(const char *ln)
{
    return dev_line(ln, "WINAUDIO.SYS", NULL, NULL) || dev_line(ln, "AUDIOWIN.SYS", NULL, NULL);
}

/* 1 where the configuration walked, as the file was read, has ours in front of
   WINAUDIO.SYS: that order stays, whatever disk driver stands behind */
static int ours_ahead;

/* ours_ahead of the lines seq (NULL: of t) of one configuration */
static int stands_ahead(TEXT *t, const int *seq, int n)
{
    int k, ours = 0;
    for (k = 0; k < n; k++) {
        const char *p = cfg_prefix(t->l[seq ? seq[k] : k]);
        if (is_winaudio(p))
            return ours;
        if (dev_line(p, SYSFILE, NULL, NULL))
            ours = 1;
    }
    return 0;
}

/* 1 where the walk ends at line k of the n of seq (NULL: of t): a WINAUDIO.SYS line with
   nothing behind it that ours has to follow, a bus driver of another rdc package or a disk
   driver, whose drive letters would move */
static int winaudio_ends(TEXT *t, const int *seq, int k, int n)
{
    static const char *const first[] = {
        "PLATDRV.SYS", "RDCHDRV.SYS", "RAMDRIVE.SYS", "RAMDISK.SYS", "XMSDSK.EXE", "VDISK.SYS", "DRVSPACE.SYS",
        "DBLSPACE.SYS", "ASPIDISK.SYS", "DRIVER.SYS", NULL
    };
    int i;

    if (!is_winaudio(cfg_prefix(t->l[seq ? seq[k] : k])))
        return 0;
    for (k++; k < n; k++) {
        const char *p = cfg_prefix(t->l[seq ? seq[k] : k]);
        for (i = 0; first[i]; i++)
            /* a disk driver that stood behind ours already takes no letter from it */
            if ((i < 2 || !ours_ahead) && dev_line(p, first[i], NULL, NULL))
                return 0;
    }
    return 1;
}

int cfg_disk_line(TEXT *t)
{
    static const char *const disk[] = {
        "RAMDRIVE.SYS", "RAMDISK.SYS", "XMSDSK.EXE", "VDISK.SYS", "DRVSPACE.SYS", "DBLSPACE.SYS",
        "ASPIDISK.SYS", "DRIVER.SYS", "STACKER.COM", "STACHIGH.SYS", "SSWAP.COM", "SSTORDRV.SYS", "DEVSWAP.COM", NULL
    };
    int i, k;

    for (k = 0; k < t->n; k++)
        for (i = 0; disk[i]; i++)
            if (dev_line(cfg_prefix(t->l[k]), disk[i], NULL, NULL))
                return 1;
    return 0;
}

/* the position in seq after which the driver goes for that configuration: its last XMS
   driver or memory manager, then the last DEVICE line after it but RDCUCD.SYS,
   which comes after the driver, and short of WINAUDIO.SYS; -1 where the configuration loads no XMS driver */
static int cfg_point(TEXT *t, int *seq, int n)
{
    int k, a = -1, x = 0;
    for (k = 0; k < n; k++) {
        if (is_xms(t->l[seq[k]]))
            x = 1;
        if (is_anchor(t->l[seq[k]]))
            a = k;
    }
    if (!x)
        return -1;
    for (k = a + 1; k < n && !winaudio_ends(t, seq, k, n); k++)
        if (dev_line(t->l[seq[k]], NULL, NULL, NULL) && !dev_line(t->l[seq[k]], CDSYS, NULL, NULL))
            a = k;
    return a;
}

static int *seq_buf(void)
{
    int *p = malloc(MAXSEQ * sizeof(int));
    if (!p) {
        printf("Out of memory.\n");
        exit(3);
    }
    return p;
}

static int cfg_check2(TEXT *t, int *seq, unsigned skip);

/* 0 when every configuration that loads an XMS driver loads RDCUDOS.SYS once, after its
   XMS driver and memory managers, and after every other
   DEVICE line but RDCUCD.SYS. A configuration without an XMS driver does not load it.
   Returns -1 for an unsafe layout or a file that cannot be read whole. */
int cfg_check(TEXT *t)
{
    int *seq = seq_buf(), r = cfg_check2(t, seq, 0);
    free(seq);
    return r;
}

/* skip: the configurations (bit j) that cfg_add leaves without a line, as section 10.5 has it
   for one with no place after the other packages' lines */
static int cfg_check2(TEXT *t, int *seq, unsigned skip)
{
    char names[MAXCFG][MAXNAME + 1];
    int nc, c, n, k, d, cnt, a, x;

    cfg_err = 0;
    nc = cfg_names(t, names);
    for (c = 0; c < nc && !cfg_err; c++) {
        n = cfg_seq(t, names[c], seq);
        cnt = 0;
        d = -1;
        a = -1;
        x = 0;
        for (k = 0; k < n; k++) {
            if (dev_line(t->l[seq[k]], SYSFILE, NULL, NULL)) {
                cnt++;
                d = k;
            } else {
                if (is_anchor(t->l[seq[k]]))
                    a = k;
                if (is_xms(t->l[seq[k]]))
                    x = 1;
            }
        }
        if (!x || (skip >> c & 1)) {
            if (cnt)
                return -1;
            continue;
        }
        if (cnt != 1 || d < a)
            return -1;
        ours_ahead = 1;         /* a WINAUDIO.SYS line this walk meets stands behind ours */
        for (k = d + 1; k < n && !winaudio_ends(t, seq, k, n); k++)
            if (dev_line(t->l[seq[k]], NULL, NULL, NULL) && !dev_line(t->l[seq[k]], CDSYS, NULL, NULL))
                return -1;
    }
    return cfg_err ? -1 : 0;
}

/* the driver's line into CONFIG.SYS: once for each configuration that loads an XMS
   driver, at its point, in the configuration's own block where the configurations' points
   differ. Each line carries the /WINVXD: selector of the configuration's own earlier line
   (record 0048, section 10.4), and none from the switches given; configurations whose
   selectors differ get lines of their own. A menu configuration whose own block has no place
   after the lines of the other rdc packages (PLATDRV.SYS, RDCHDRV.SYS) gets no line, with a
   warning (section 10.5). Returns the number of the driver's earlier lines it replaced, or
   CFG_NOROOM, CFG_NOXMS, CFG_NOPLACE or CFG_LIMIT with the text as it was */
#define SELMAX 48
static int cfg_add2(TEXT *t, const char *dir, const char *uopts, int *seq, char (*sel)[SELMAX]);
int cfg_quiet;
int cfg_sel_add;

/* the run's own selector for a configuration with none (record 0010, section 19.1): never
   beside the user's /NOVXD, which keeps the image out */
static void sel_add(char *sel, const char *base)
{
    if (cfg_sel_add && !sel[0] && !pkg_has_switch(base, "NOVXD"))
        sprintf(sel, " /WINVXD:%d", cfg_sel_add);
}

const char *cfg_name = "CONFIG.SYS";
int cfg_fdos;
static char vxd_carry[SELMAX];  /* the selector of an earlier driver line in an unread CONFIG.SYS */
static int vxd_over;            /* it is longer than a line's selector may be */

/* FreeDOS's FDCONFIG.SYS: a menu there picks lines by a number before them
   ("34?DEVICE=..."), and a line with none is run for every choice (the kernel's
   CONFIG.TXT). No line there is changed: ours goes in, plain, after the last line
   that loads an XMS driver or memory manager and after every DEVICE line behind it */
static int fd_place(TEXT *t, const char *line)
{
    const char *p;
    int i, a = -1, x = 0;

    for (i = 0; i < t->n; i++) {
        p = cfg_prefix(t->l[i]);
        if (is_section(t->l[i])) {
            if (!cfg_quiet)
                warn("%s has [menu] sections, which FreeDOS does not use: nothing written; add the line yourself", cfg_name);
            return CFG_NOPLACE;
        }
        if (menu_loads(t->l[i], SYSFILE)) {
            if (!cfg_quiet)
                warn("%s already loads RDCUDOS.SYS from a line that begins with a menu number, ! or ?: nothing written; change that line yourself", cfg_name);
            return CFG_NOPLACE;
        }
        if (is_xms(p))
            x = 1;
        if (is_anchor(p))
            a = i;
    }
    if (!x) {
        if (!cfg_quiet)
            warn("no XMS driver is loaded in %s: nothing written; load HIMEM.SYS there and run the installer again", cfg_name);
        return CFG_NOXMS;
    }
    for (i = a + 1; i < t->n && !winaudio_ends(t, NULL, i, t->n); i++) {
        p = cfg_prefix(t->l[i]);
        if (dev_line(p, NULL, NULL, NULL) && !dev_line(p, CDSYS, NULL, NULL))
            a = i;
    }
    if (t_ins(t, a + 1, line)) {
        if (!cfg_quiet)
            printf("  %s is too long\n", cfg_name);
        return CFG_NOROOM;
    }
    return 0;
}

int cfg_tail(TEXT *t, char *tail)
{
    const char *old;
    int i;

    for (i = 0; i < t->n; i++) {
        old = dev_tail(t->l[i], SYSFILE, NULL);
        if (old) {
            strcpy(tail, old);
            return 1;
        }
    }
    return 0;
}

int driver_line(const char *ln, const char *name, char *path);

static const char *lap_named(const char *ln, const char *name);
/* A line of ours that was switched off by writing ';' in the place of its first character: what
   follows reads as a DEVICE line once a 'D' stands there, or as one of FreeDOS's menu numbers once
   a digit does, and loads name from dir. Text behind ';' that is a line by itself is the user's. */
static int dead_line(const char *l, const char *name, const char *dir)
{
    static char EDIT_FAR b[LMAX];
    static char at[LMAX];
    char path[PMAX], d[PMAX];
    const char *p = skipws(l), *q;
    int h = (int)(p - l);

    if (*p != ';' || strlen(l) >= sizeof(b))
        return 0;
    for (q = p + 1; *q >= '0' && *q <= '9'; q++)
        ;
    if (*q != '?' && p[1] != 'e' && p[1] != 'E')
        return 0;
    _fstrcpy(b, l);
    b[h] = (char)(*q == '?' ? '1' : 'D');
    _fstrcpy(at, b);
    if (!driver_line(at, name, path))
        return 0;
    dir_of(d, path);
    return !stricmp(d, dir) || (d[0] == '\\' && dir[0] && !stricmp(d, dir + 2));
}

/* the lines that a removal in the window turned off by their first character (design record 0053,
   section 12.3) go as new ones come */
static void cfg_dead(TEXT *t, const char *dir)
{
    char b[32];
    char *p;
    int i, n = 0;

    for (i = 0; i < t->n;) {
        p = skipws(t->l[i]);
        if (*p == ';' && (dead_line(t->l[i], "RDCUDOX.SYS", dir) || dead_line(t->l[i], CDSYS, dir) ||
                          dead_line(t->l[i], "RDCULAP.SYS", dir) ||
                          (dead_line(t->l[i], "PLATDRV.SYS", dir) && lap_named(t->l[i], "RDCULAPI")))) {
            say("  removing: %s\n", t->l[i]);
            t_del(t, i);
            n++;
        } else
            i++;
    }
    /* the LASTDRIVE=Z that was turned off with them: Setup's one, before any menu block */
    for (i = 0; n && i < t->n && !is_section(t->l[i]); i++) {
        p = skipws(t->l[i]);
        if (*p != ';' || strlen(p) >= sizeof(b))
            continue;
        strcpy(b, p);
        b[0] = 'L';
        rtrim(b);
        if (!stricmp(b, "LASTDRIVE=Z")) {
            say("  removing: %s\n", t->l[i]);
            t_del(t, i);
            break;
        }
    }
}

/* design record 0058, section 8: the built-in part's lines. Ours are any line that loads
   RDCULAP.SYS and a PLATDRV.SYS line that loads its I2C module */
#define LAPSYS  "RDCULAP.SYS"
#define PLATSYS "PLATDRV.SYS"
#define LAPPLAT "/NOPS2 /NOTP /NOKBC /NOSMB /NORELOC /M:RDCULAPI"

/* where name stands in ln as a file's name, NULL where it does not */
static const char *lap_named(const char *ln, const char *name)
{
    size_t n = strlen(name);
    const char *p;

    for (p = ln; *p; p++)
        if (!strnicmp(p, name, n) && p > ln && strchr("\\/:= \t\"", p[-1]) &&
            (!p[n] || strchr(" \t/\";", p[n])))
            return p;
    return NULL;
}

/* the switches of a line that loads name, into o of 256 bytes */
static void lap_tail(const char *ln, const char *name, char *o)
{
    const char *p = lap_named(ln, name);

    o[0] = 0;
    if (!p)
        return;
    p += strlen(name);
    if (*p == '"')
        p++;
    strncpy(o, skipws(p), 255);
    o[255] = 0;
    rtrim(o);
}

static int lap_plat(const char *ln)
{
    char up[256];

    if (!driver_line(ln, PLATSYS, NULL))
        return 0;
    lap_tail(ln, PLATSYS, up);
    strupr(up);
    return strstr(up, "/M:RDCULAPI") != NULL;
}

/* 1 where line ln of the startup file t will stand below the part's lines, which go before
   the driver's as cfg_add places it: in every configuration that runs ln */
static int lap_below(const TEXT *t, const char *ln)
{
    static char names[MAXCFG][MAXNAME + 1];
    TEXT *x = t_copy((TEXT *)t);
    int quiet = cfg_quiet, n, c, nc = 1, i, k, driver, at = -1, below = 0;
    int *seq;

    cfg_quiet = 1;
    n = cfg_add(x, "C:\\RDCUSB", NULL);
    cfg_quiet = quiet;
    for (i = 0; i < x->n && at < 0; i++)
        if (!strcmp(x->l[i], ln))
            at = i;
    if (at >= 0 && n >= 0 && n != CFG_NOXMS && n != CFG_NOPLACE && n != CFG_LIMIT) {
        seq = seq_buf();
        names[0][0] = 0;
        if (!cfg_fdos)
            nc = cfg_names(x, names);
        below = 1;
        for (c = 0; below && c < nc; c++) {
            if (cfg_fdos)
                for (n = 0; n < x->n && n < MAXSEQ; n++)
                    seq[n] = n;
            else
                n = cfg_seq(x, names[c], seq);
            for (k = 0, driver = 0; k < n; k++) {
                if (seq[k] == at) {
                    below = driver;
                    break;
                }
                driver |= driver_line(x->l[seq[k]], SYSFILE, NULL);
            }
        }
        free(seq);
    }
    t_free(x);
    return below;
}

/* a mouse driver that AUTOEXEC.BAT or an INSTALL line loads comes after ours and serves the
   pad through it. One that a DEVICE line loads before ours takes the device first */
const char *lap_mouse(const TEXT *t)
{
    static const char *const known[] = {
        "CTMOUSE", "CUTEMOUS", "MOUSE", "GMOUSE", "AMOUSE", "IMOUSE", "LMOUSE", NULL
    };
    int i, k;

    for (i = 0; i < t->n; i++) {
        const char *p = cfg_prefix(t->l[i]);

        if (strnicmp(p, "DEVICE", 6))
            continue;
        for (k = 0; known[k]; k++) {
            char name[16];
            static const char *const ext[] = { ".COM", ".EXE", ".SYS", NULL };
            int e;

            for (e = 0; ext[e]; e++) {
                sprintf(name, "%s%s", known[k], ext[e]);
                if (driver_line(t->l[i], name, NULL) && !lap_below(t, t->l[i]))
                    return known[k];
            }
        }
    }
    return NULL;
}

/* as src/builtin/dos/rdculapu.c parses it: the port, then in any order the controller, a
   rate from 300 to 38400 that divides 115200, and IRQn */
int lap_serial_ok(const char *s)
{
    static const char *const kind[] = {
        "elo", "elo4b", "elo3b", "elo6b", "mtouch", "penmount", "penmount6000", "penmount3000",
        "egalax", NULL
    };
    char word[16];
    unsigned long value;
    int part, n, k, proto = 0, rate = 0;

    if (strlen(s) >= LAP_SERMAX)
        return 0;
    for (part = 0; ; part++) {
        for (n = 0; *s && *s != ','; s++) {
            if (n == sizeof(word) - 1 || *s == ' ' || *s == '\t' || *s == '/')
                return 0;
            word[n++] = *s;
        }
        word[n] = 0;
        for (value = 0, n = 0; word[n] >= '0' && word[n] <= '9' && n < 6; n++)
            value = value * 10 + (unsigned)(word[n] - '0');
        if (!part) {
            if (strnicmp(word, "COM", 3) || word[3] < '1' || word[3] > '4' || word[4])
                return 0;
        } else if (n && !word[n]) {
            if (rate || value < 300 || value > 38400UL || 115200UL % value)
                return 0;
            rate = 1;
        } else if (!strnicmp(word, "IRQ", 3)) {
            for (value = 0, n = 3; word[n] >= '0' && word[n] <= '9' && n < 5; n++)
                value = value * 10 + (unsigned)(word[n] - '0');
            if (n == 3 || word[n] || value < 3 || value > 11 || (value >= 6 && value <= 8))
                return 0;
        } else {
            for (k = 0; kind[k] && stricmp(word, kind[k]); k++)
                ;
            if (!kind[k] || proto)
                return 0;
            proto = 1;
        }
        if (*s != ',')
            break;
        s++;
    }
    return proto;
}

/* "/SERIAL:" or "-SERIAL:" at p, as the driver finds it */
static int at_serial(const char *p)
{
    return (*p == '/' || *p == '-') && !strnicmp(p + 1, "SERIAL:", 7);
}

int lap_none(const char *s)
{
    return !stricmp(s, "none");
}

int lap_serial_take(char *opts, char *out)
{
    char *p, *e;
    size_t n;

    out[0] = 0;
    for (p = opts; *p; p++)
        if (at_serial(p)) {
            for (e = p + 8; *e && *e != ' ' && *e != '\t' && *e != '/'; e++)
                ;
            n = (size_t)(e - p - 8);
            if (n >= LAP_SERMAX)
                n = LAP_SERMAX - 1;
            memcpy(out, p + 8, n);
            out[n] = 0;
            memmove(p, skipws(e), strlen(skipws(e)) + 1);
            rtrim(opts);
            return 1;
        }
    return 0;
}

const char *cfg_lap_keys;

/* a record's answer agrees with the switches it holds */
void lap_keys_agree(struct lapans *a)
{
    char o[sizeof(a->opts)], digits[5];

    strcpy(o, a->opts);
    if (lap_keys_take(o, digits))
        a->keys = LAP_KEYS_ON;
}

int lap_keys_word(const char *s)
{
    return !stricmp(s, "on") ? KEYS_ON : !stricmp(s, "off") ? KEYS_OFF :
           !stricmp(s, "ask") ? KEYS_ASK : 0;
}

void lap_opts_keep(char *to, size_t size, const char *from)
{
    const char *p, *e;
    size_t n, len;
    int pass;

    if (strlen(from) < size) {
        strcpy(to, from);
        return;
    }
    to[0] = 0;
    /* the keyboard's and the serial screen's first, then the others, each whole or not at all */
    for (pass = 0; pass < 2; pass++)
        for (p = skipws(from); *p; p = skipws(e)) {
            for (e = p + 1; *e && *e != ' ' && *e != '\t' && *e != '/'; e++)
                ;
            if ((!strnicmp(p + 1, "I2CKBD", 6) || !strnicmp(p + 1, "SERIAL:", 7)) != !pass)
                continue;
            n = (size_t)(e - p);
            len = strlen(to);
            if (len + (len != 0) + n >= size)
                continue;
            if (len)
                to[len++] = ' ';
            memcpy(to + len, p, n);
            to[len + n] = 0;
        }
}

/* the next of t's lines from i that loads name, or t->n */
static int lap_next(const TEXT *t, const char *name, int i)
{
    while (i < t->n && !driver_line(t->l[i], name, NULL))
        i++;
    return i;
}

int lap_lines_same(const TEXT *a, const TEXT *b)
{
    static const char *const names[] = { LAPSYS, PLATSYS };
    int k, i, j;

    for (k = 0; k < 2; k++)
        for (i = j = 0; ; i++, j++) {
            i = lap_next(a, names[k], i);
            j = lap_next(b, names[k], j);
            if (i == a->n || j == b->n) {
                if (i != a->n || j != b->n)
                    return 0;
                break;
            }
            if (strcmp(a->l[i], b->l[j]))
                return 0;
        }
    return 1;
}

static int lap_head(const char *l)
{
    return (int)(skipws(l) - l);
}

/* a line of the built-in part's drivers, ours of the platform's */
static int lap_of_part(const char *l)
{
    return driver_line(l, LAPSYS, NULL) || lap_plat(l);
}

/* how many of t's lines before i are line */
static int lap_nth(const TEXT *t, int i, const char *line)
{
    int k, n = 0;

    for (k = 0; k < i; k++)
        n += !strcmp(t->l[k], line);
    return n;
}

int lap_pending(TEXT *is, const TEXT *was, struct lapflip *f, int max, const char *dir)
{
    static char EDIT_FAR line[LMAX];
    int i, j, k, at, n = 0, gone = 0, came = 0;
    char *stays = calloc(was->n + 1, 1), *kept;

    if (!stays)
        return -1;
    /* switched-off lines of an earlier change go: the next start could not tell them from its own */
    for (i = 0; i < is->n; i++)
        if (dead_line(is->l[i], LAPSYS, dir) || (dead_line(is->l[i], PLATSYS, dir) && lap_named(is->l[i], "RDCULAPI")))
            t_del(is, i--);
    kept = calloc(is->n + 1, 1);
    if (!kept) {
        free(stays);
        return -1;
    }
    for (i = 0; i < is->n; i++) {
        if (!lap_of_part(is->l[i]))
            continue;
        for (j = 0; j < was->n && (stays[j] || strcmp(is->l[i], was->l[j])); j++)
            ;
        if (j < was->n)
            stays[j] = kept[i] = 1;
        else
            came++;
    }
    for (j = 0; j < was->n; j++)
        gone += !stays[j] && lap_of_part(was->l[j]);
    if (!gone && !came)
        goto done;
    /* a line that goes and one that comes or stays that differ in their first character alone
       could not be told apart */
    for (j = 0; j < was->n; j++) {
        if (stays[j] || !lap_of_part(was->l[j]))
            continue;
        for (i = 0; i < is->n; i++)
            if (lap_of_part(is->l[i]) &&
                !strcmp(is->l[i] + lap_head(is->l[i]) + 1, was->l[j] + lap_head(was->l[j]) + 1)) {
                n = -1;
                goto done;
            }
    }
    /* the lines that come are switched off, each keeping the character it had */
    for (i = 0; i < is->n; i++) {
        int h;
        char first;

        if (kept[i] || !lap_of_part(is->l[i]))
            continue;
        h = lap_head(is->l[i]);
        first = is->l[i][h];
        /* one that begins with '!' or '?' would read switched off as the user's comment */
        if (first == '!' || first == '?' || n == max || strlen(is->l[i]) >= LMAX) {
            n = -1;
            goto done;
        }
        _fstrcpy(line, is->l[i]);
        line[h] = ';';
        t_set(is, i, line);
        f[n].rest = is->l[i] + h + 1;
        f[n].first = first;
        f[n++].on = 1;
    }
    /* each that goes stands where it stood: before the next line that was there and still is */
    for (j = 0; j < was->n; j++) {
        if (stays[j] || !lap_of_part(was->l[j]))
            continue;
        for (k = j + 1; k < was->n && lap_of_part(was->l[k]) && !stays[k]; k++)
            ;
        at = is->n;
        if (k < was->n) {
            int nth = lap_nth(was, k, was->l[k]);

            for (at = 0; at < is->n; at++)
                if (!strcmp(is->l[at], was->l[k]) && !nth--)
                    break;
            if (at == is->n) {
                n = -1;
                goto done;
            }
        }
        _fstrcpy(line, was->l[j]);
        if (t_ins(is, at, line)) {
            n = -1;
            goto done;
        }
    }
    /* what the next start switches, the texts as they now stand */
    for (j = 0; j < was->n; j++) {
        if (stays[j] || !lap_of_part(was->l[j]))
            continue;
        if (n == max) {
            n = -1;
            goto done;
        }
        k = lap_head(was->l[j]);
        if (was->l[j][k] == '!' || was->l[j][k] == '?') {
            n = -1;
            goto done;
        }
        f[n].rest = was->l[j] + k + 1;
        f[n].first = was->l[j][k];
        f[n++].on = 0;
    }
    /* how many lines have each text, on or off.  One that comes may share it with no line that is
       not switched on with it, and with its first character: the start could not give each its own */
    for (j = 0; j < n; j++) {
        int same = 0, off = 0;

        f[j].lines = 0;
        for (i = 0; i < is->n; i++) {
            k = lap_head(is->l[i]);
            if (!is->l[i][k] || strcmp(is->l[i] + k + 1, f[j].rest))
                continue;
            f[j].lines += is->l[i][k] == ';' || is->l[i][k] == f[j].first;
            off += is->l[i][k] == ';';
        }
        for (i = 0; i < n; i++)
            if (f[i].on && f[j].on && !strcmp(f[i].rest, f[j].rest)) {
                if (f[i].first != f[j].first) {
                    n = -1;
                    goto done;
                }
                same++;
            }
        if (f[j].lines > 255 || (f[j].on && off != same)) {
            n = -1;
            goto done;
        }
    }
done:
    free(stays);
    free(kept);
    return n;
}

/* 1 where the two files are byte for byte one */
static int same_file(const char *a, const char *b)
{
    static char x[512], y[512];
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    size_t n = 1;
    int same = f && g;

    while (same && n) {
        n = fread(x, 1, sizeof(x), f);
        same = fread(y, 1, sizeof(y), g) == n && !memcmp(x, y, n) && !ferror(f) && !ferror(g);
    }
    if (f)
        fclose(f);
    if (g)
        fclose(g);
    return same;
}

/* 1 where root\COMMAND.COM is there and every SHELL= line of t names a file that is byte for byte
   that one, on the drive drv: a start without the startup file then runs the same command
   processor.  root is the drive's name, and a folder in the host test. */
int shell_same(const TEXT *t, char drv, const char *root)
{
    char com[PMAX], path[PMAX];
    const char *p;
    int i, n;

    if (strlen(root) + 14 >= sizeof(com))
        return 0;
    sprintf(com, "%s\\COMMAND.COM", root);
    if (!same_file(com, com))
        return 0;
    for (i = 0; i < t->n; i++) {
        /* what DOS and FreeDOS allow before the word: menu numbers, '?' and '!' */
        for (p = t->l[i]; *p && strchr(" \t0123456789?!", *p); p++)
            ;
        if (strnicmp(p, "SHELL", 5))
            continue;
        p += 5;
        if (!strnicmp(p, "HIGH", 4))
            p += 4;
        if (*p != '=' && *p != ' ' && *p != '\t')
            return 0;
        while (*p == '=' || *p == ' ' || *p == '\t')
            p++;
        if (p[0] && p[1] == ':') {
            if (toupper((unsigned char)p[0]) != toupper((unsigned char)drv))
                return 0;
            p += 2;
        }
        /* a full name from the root, of characters a name has, and nothing to be read otherwise */
        if (*p != '\\')
            return 0;
        for (n = 0; p[n] && (isalnum((unsigned char)p[n]) || strchr("\\._-$~#&@^{}()'`%!", p[n])); n++)
            ;
        if ((p[n] && !strchr(" \t/", p[n])) || strlen(root) + n >= sizeof(path) || !memchr(p, '.', n))
            return 0;
        sprintf(path, "%s%.*s", root, n, p);
        if (!same_file(path, com))
            return 0;
    }
    return 1;
}

int lap_keys_take(char *opts, char *out)
{
    char *p, *e, *d;
    int n, found = 0;

    out[0] = 0;
    for (p = opts; *p; )
        if ((*p == '/' || *p == '-') && !strnicmp(p + 1, "I2CKBD", 6) &&
            (!p[7] || strchr(": \t/", p[7]))) {
            e = p + 7;
            if (*e == ':')
                for (d = ++e, n = 0; *e && !strchr(" \t/", *e); e++)
                    if (n < 4) {
                        out[n++] = *d++;
                        out[n] = 0;
                    }
            memmove(p, skipws(e), strlen(skipws(e)) + 1);
            rtrim(opts);
            found = 1;
        } else
            p++;
    return found;
}

/* the switches of a line with cfg_lap_keys, in o of size bytes */
static void lap_keys_set(char *o, size_t size, const char *gap)
{
    char was[5];

    if (!cfg_lap_keys)
        return;
    lap_keys_take(o, was);
    if (*cfg_lap_keys && strlen(o) + strlen(cfg_lap_keys) + 2 <= size)
        sprintf(o + strlen(o), "%s%s", gap ? gap : o[0] ? " " : "", cfg_lap_keys);
}

int cfg_lap_ours(const char *ln)
{
    return lap_plat(ln);
}

int cfg_lap_look(const TEXT *t)
{
    int i, r = 0;

    for (i = 0; i < t->n; i++)
        if (driver_line(t->l[i], LAPSYS, NULL)) {
            char up[256];

            lap_tail(t->l[i], LAPSYS, up);
            strupr(up);
            r |= LAP_LINE | (strstr(up, "/SERIAL:") || strstr(up, "-SERIAL:") ? LAP_SERIAL : 0);
            r |= strstr(up, "/I2CKBD") || strstr(up, "-I2CKBD") ? LAP_KEYS : 0;
        }
        else if (lap_plat(t->l[i]))
            r |= LAP_I2C;
        else if (driver_line(t->l[i], PLATSYS, NULL))
            r |= LAP_PLAT_OTHER;
        else if (driver_line(t->l[i], "RDCHDRV.SYS", NULL))
            r |= LAP_WINHID;
    return r;
}

int cfg_lap_differ, cfg_lap_plat;
char cfg_lap_popts[256];

int cfg_lap_take(TEXT *t, char *opts, int tell)
{
    char o[256], first[256], up[256], keys[16], digits[5];
    int i = 0, n = 0, lines = 0, screen = 0;

    keys[0] = 0;
    cfg_lap_differ = cfg_lap_plat = 0;
    cfg_lap_popts[0] = 0;
    first[0] = 0;
    if (opts)
        opts[0] = 0;
    while (i < t->n) {
        if (driver_line(t->l[i], LAPSYS, NULL)) {
            lap_tail(t->l[i], LAPSYS, o);
            /* one set stands for them all: the first line's that names a serial screen,
               else the first that has any */
            strcpy(up, o);
            strupr(up);
            if (opts && !screen && (strstr(up, "/SERIAL:") || strstr(up, "-SERIAL:"))) {
                screen = 1;
                strcpy(opts, o);
            } else if (opts && !opts[0])
                strcpy(opts, o);
            strcpy(up, o);
            if (!keys[0] && lap_keys_take(up, digits))
                sprintf(keys, digits[0] ? "/I2CKBD:%s" : "/I2CKBD", digits);
            if (lines++ && stricmp(first, o))
                cfg_lap_differ = 1;
            else
                strcpy(first, o);
        } else if (!lap_plat(t->l[i])) {
            i++;
            continue;
        } else if (!cfg_lap_plat++)
            lap_tail(t->l[i], PLATSYS, cfg_lap_popts);
        if (tell)
            say("  removing: %s\n", t->l[i]);
        n++;
        t_del(t, i);
    }
    /* a keyboard typed in one configuration is typed by what stands for all of them; in front,
       where a shorter record does not cut it */
    if (opts && keys[0]) {
        strcpy(up, opts);
        lap_keys_take(up, digits);      /* from wherever it stood */
        if (strlen(keys) + strlen(up) + 2 <= sizeof(up)) {
            strcpy(o, up);
            sprintf(opts, "%s%s%s", keys, o[0] ? " " : "", o);
        }
    }
    return n;
}

/* the platform's switches: those the line had, with each one it needs */
static void lap_popts(char *out, const char *had)
{
    static const char *const need[] = {
        "/NOPS2", "/NOTP", "/NOKBC", "/NOSMB", "/NORELOC", "/M:RDCULAPI", NULL
    };
    char up[256];
    int i;

    strcpy(out, had);
    for (i = 0; need[i]; i++) {
        strcpy(up, out);
        strupr(up);
        if (!strstr(up, need[i]) && strlen(out) + strlen(need[i]) + 2 < sizeof(up)) {
            if (out[0])
                strcat(out, " ");
            strcat(out, need[i]);
        }
    }
}

/* our line: what goes in front of its DEVICE, the file in dir and its switches, with a
   serial screen named (serial), dropped ("") or left (NULL) */
static int lap_line_text(char *line, const char *from, const char *dir, const char *name,
                         const char *opts, const char *serial)
{
    char o[256], was[LAP_SERMAX];
    int n = (int)(cfg_prefix(from) - from);

    if (strlen(opts) >= sizeof(o))
        return CFG_NOROOM;
    strcpy(o, opts);
    if (serial) {
        lap_serial_take(o, was);
        if (*serial && strlen(o) + strlen(serial) + 10 < sizeof(o))
            sprintf(o + strlen(o), "%s/SERIAL:%s", o[0] ? " " : "", serial);
    }
    if (!stricmp(name, LAPSYS))
        lap_keys_set(o, sizeof(o), NULL);
    if (n + strlen(dir) + strlen(name) + strlen(o) + 16 > LMAX)
        return CFG_NOROOM;
    sprintf(line, "%.*sDEVICE=%s\\%s%s%s", n, from, dir, name, *o ? " " : "", o);
    return 0;
}

/* a line that is there, at i of t, with our file in dir: its command, its own switches and
   the rest of it stay; serial as above, and add the platform's switches that are missing.
   0, or CFG_NOROOM */
static int lap_edit(TEXT *t, int i, const char *dir, const char *name, const char *serial,
                    int plat)
{
    static char EDIT_FAR line[LMAX];
    char tail[256], was[LAP_SERMAX], with[256];
    const char *ln = t->l[i], *f = lap_named(ln, name), *start, *rest;
    size_t n;

    if (!f) {
        warn("%s: the line is left as it is", ln);
        return 0;
    }
    for (start = f; start > ln && !strchr("= \t\"", start[-1]); start--)
        ;
    /* inside quotes a blank is the path's: from the quote that opens them */
    {
        const char *q, *open = NULL;

        for (q = ln; q < f; q++)
            if (*q == '"')
                open = open ? NULL : q + 1;
        if (open)
            start = open;
    }
    rest = f + strlen(name);
    n = (size_t)(start - ln);
    if (n + strlen(dir) + strlen(name) + strlen(rest) + 200 > LMAX || strlen(rest) >= sizeof(tail))
        return CFG_NOROOM;
    strcpy(tail, rest);
    if (serial) {
        lap_serial_take(tail, was);
        if (*serial && strlen(tail) + strlen(serial) + 10 < sizeof(tail))
            sprintf(tail + strlen(tail), " /SERIAL:%s", serial);
    }
    if (!plat)
        lap_keys_set(tail, sizeof(tail), " ");
    if (plat) {
        lap_popts(with, tail);
        if (strlen(with) >= sizeof(tail))
            return CFG_NOROOM;
        strcpy(tail, with);
    }
    sprintf(line, "%.*s%s\\%s%s", (int)n, ln, dir, name, tail);
    if (stricmp(line, ln)) {
        if (!cfg_quiet)
            say("  %s\n", line);
        t_set(t, i, line);
    }
    return 0;
}

/* FreeDOS's menu numbers: 1 where two lines can run in one menu choice */
static int lap_same_menu(const char *a, const char *b)
{
    const char *p = skipws(a), *pe = cfg_prefix(a), *q = skipws(b), *qe = cfg_prefix(b), *x, *y;

    if (p == pe || q == qe)
        return 1;
    for (x = p; x < pe; x++)
        for (y = q; y < qe; y++)
            if (isdigit((unsigned char)*x) && *x == *y)
                return 1;
    return 0;
}

/* the block a line stands in, "" above the first */
static void lap_in_block(TEXT *t, int at, char *name)
{
    int i;

    for (i = at; i >= 0; i--)
        if (blk_name(t->l[i], name))
            return;
    name[0] = 0;
}

/* a line of ours that stands after the driver's in its own block goes before it */
static void lap_raise(TEXT *t)
{
    char a[MAXNAME + 1], b[MAXNAME + 1];
    int i, j;

    for (i = 0; i < t->n; i++) {
        if (!driver_line(t->l[i], SYSFILE, NULL))
            continue;
        lap_in_block(t, i, a);
        for (j = i + 1; j < t->n && !blk_name(t->l[j], b); j++) {
            static char EDIT_FAR line[LMAX];
            int plat = lap_plat(t->l[j]);

            if ((!plat && !driver_line(t->l[j], LAPSYS, NULL)) || !lap_same_menu(t->l[i], t->l[j]))
                continue;
            _fstrcpy(line, t->l[j]);
            if (!cfg_quiet)
                say("  moved before %s's line: %s\n", SYSFILE, t->l[j]);
            t_del(t, j);
            t_ins(t, i, line);
            i++;
        }
    }
}

/* 1 where every configuration that runs our line and the driver's runs ours first */
static int lap_in_order(TEXT *t)
{
    static char names[MAXCFG][MAXNAME + 1];
    int *seq = seq_buf();
    int c, nc = 1, n, i, j, ok = 1;

    names[0][0] = 0;
    if (!cfg_fdos)
        nc = cfg_names(t, names);
    for (c = 0; ok && c < nc; c++) {
        if (cfg_fdos)
            for (n = 0; n < t->n && n < MAXSEQ; n++)
                seq[n] = n;
        else
            n = cfg_seq(t, names[c], seq);
        for (i = 0; ok && i < n; i++) {
            const char *ln = t->l[seq[i]];

            if (!driver_line(ln, LAPSYS, NULL) && !lap_plat(ln))
                continue;
            /* an earlier driver line of the same menu choice */
            for (j = 0; j < i; j++)
                if (driver_line(t->l[seq[j]], SYSFILE, NULL) && lap_same_menu(t->l[seq[j]], ln))
                    ok = 0;
        }
    }
    free(seq);
    return ok;
}

const char *cfg_lap_missing(TEXT *t)
{
    static char names[MAXCFG][MAXNAME + 1];
    int *seq = seq_buf();
    const char *found = NULL;
    int c, nc, n, i, ours, drv;

    names[0][0] = 0;
    nc = cfg_fdos ? 1 : cfg_names(t, names);
    for (c = 0; !found && c < nc; c++) {
        if (cfg_fdos)
            for (n = 0; n < t->n && n < MAXSEQ; n++)
                seq[n] = n;
        else
            n = cfg_seq(t, names[c], seq);
        for (i = 0, ours = drv = 0; i < n; i++) {
            ours |= driver_line(t->l[seq[i]], LAPSYS, NULL);
            drv |= driver_line(t->l[seq[i]], SYSFILE, NULL);
        }
        if (drv && !ours)
            found = names[c];
    }
    free(seq);
    return found;
}

static int lap_put(TEXT *t, const char *dir, const char *opts, int i2c, const char *serial)
{
    static char EDIT_FAR line[LMAX];
    char po[256];
    int i, had = 0;

    for (i = 0; i < t->n; i++)
        had |= driver_line(t->l[i], LAPSYS, NULL);
    /* a platform line left without ours would be a second one: it goes, and comes back before
       ours with the switches it had */
    for (i = 0; !had && i < t->n; i++)
        if (lap_plat(t->l[i])) {
            lap_tail(t->l[i], PLATSYS, cfg_lap_popts);
            if (!i2c)
                i2c = 1;
            if (!cfg_quiet)
                say("  removing: %s\n", t->l[i]);
            t_del(t, i--);
        }
    for (i = 0; i < t->n; i++) {
        if (had && driver_line(t->l[i], LAPSYS, NULL)) {
            if (lap_edit(t, i, dir, LAPSYS, serial, 0))
                return CFG_NOROOM;
        } else if (had && lap_plat(t->l[i])) {
            if (i2c < 0) {
                if (!cfg_quiet)
                    say("  removing: %s\n", t->l[i]);
                t_del(t, i--);
            } else if (lap_edit(t, i, dir, PLATSYS, NULL, 1))
                return CFG_NOROOM;
        } else if (!had && driver_line(t->l[i], SYSFILE, NULL)) {
            if (i2c > 0) {
                lap_popts(po, cfg_lap_popts);
                if (lap_line_text(line, t->l[i], dir, PLATSYS, po, NULL) || t_ins(t, i, line))
                    return CFG_NOROOM;
                if (!cfg_quiet)
                    say("  %s\n", line);
                i++;
            }
            if (lap_line_text(line, t->l[i], dir, LAPSYS, opts, serial) || t_ins(t, i, line))
                return CFG_NOROOM;
            if (!cfg_quiet)
                say("  %s\n", line);
            i++;
        }
    }
    lap_raise(t);
    return lap_in_order(t) ? 0 : CFG_NOPLACE;
}

int cfg_lap_put(TEXT *t, const char *dir, const char *opts, int i2c, const char *serial)
{
    TEXT *w = t_copy(t);        /* all the lines or none */
    int r = lap_put(w, dir, opts, i2c, serial);

    if (r)
        t_free(w);
    else
        t_take(t, w);
    return r;
}

/* The answer about the built-in part, in a file of Setup's own beside the driver (record
   0058, section 8): written before the first change and again, as done, once the startup
   file shows it */
int lap_ans_read(const char *dir, struct lapans *a)
{
    char p[PMAX];
    TEXT *t;
    int i, seen = 0;

    memset(a, 0, sizeof(*a));
    if (!path_join(p, dir, LAPANS))
        return 0;
    /* a write cut between its two steps leaves the new file under its second name */
    {
        FILE *f = fopen(p, "rb");

        if (f)
            fclose(f);
        else if (!path_join(p, dir, LAPTMP))
            return 0;
    }
    t = t_new();
    if (!t_load(t, p))
        for (i = 0; i < t->n; i++) {
            const char *l = t->l[i];

            if (!strncmp(l, "Part=", 5))
                a->part = l[5] == '1', seen |= 1;
            else if (!strncmp(l, "Done=", 5))
                a->done = l[5] == '2' ? 2 : l[5] == '1', seen |= 2;
            else if (!strncmp(l, "Screen=", 7) && strlen(l + 7) < sizeof(a->screen))
                strcpy(a->screen, l + 7);
            else if (!strncmp(l, "Keys=", 5))
                a->keys = l[5] == '1' ? LAP_KEYS_ON : l[5] == '0' ? LAP_KEYS_OFF : 0;
            else if (!strncmp(l, "KeysMark=", 9)) {
                const char *d;

                for (d = l + 9; isxdigit((unsigned char)*d); d++)
                    a->mark = a->mark * 16 + (unsigned)(isdigit((unsigned char)*d) ? *d - '0' :
                                                        (*d | 32) - 'a' + 10);
            }
            else if (!strncmp(l, "Plat=", 5))
                a->plat = l[5] == '1';
            else if (!strncmp(l, "PlatSwitches=", 13) && strlen(l + 13) < sizeof(a->popts))
                strcpy(a->popts, l + 13);
            else if (!strncmp(l, "Switches=", 9) && strlen(l + 9) < sizeof(a->opts))
                strcpy(a->opts, l + 9);
            else if (!strcmp(l, "End"))
                seen |= 4;
        }
    t_free(t);
    return seen == 7;
}

int lap_ans_write(const char *dir, const struct lapans *a)
{
    char p[PMAX], tmp[PMAX], keys[32];
    FILE *f;
    int bad;

    keys[0] = 0;
    if (a->keys == LAP_KEYS_ON)
        strcpy(keys, "Keys=1\r\n");
    else if (a->keys == LAP_KEYS_OFF)
        sprintf(keys, "Keys=0\r\nKeysMark=%04X\r\n", a->mark & 0xFFFFu);
    if (!path_join(p, dir, LAPANS) || !path_join(tmp, dir, LAPTMP) || (f = fopen(tmp, "wb")) == NULL)
        return -1;
    bad = fprintf(f, "Part=%d\r\nDone=%d\r\nScreen=%s\r\nSwitches=%s\r\nPlat=%d\r\n"
                  "PlatSwitches=%s\r\n%sEnd\r\n", !!a->part, a->done == 2 ? 2 : !!a->done, a->screen, a->opts,
                  !!a->plat, a->popts, keys) < 0;
    bad |= fclose(f) != 0;
    if (bad) {
        remove(tmp);
        return -1;
    }
    remove(p);
    return rename(tmp, p) ? -1 : 0;
}

/* whether the record, and not the lines, says what the user wants: a change begun and not
   finished, or an installation that no startup line loads */
int lap_recorded(const struct lapans *a, int driver)
{
    return a && (!a->done || !driver);
}

/* the box: the record where it decides; else a line there ticks it, whatever else is
   loaded; else, where the user was never asked, what was found */
/* a change asked for in the window is not seen made: where no line shows the part, it is the
   record's to say, so that one taken back does not lose the answer */
int lap_decides(const struct lapans *a, int line, int driver)
{
    return lap_recorded(a, driver) || (a && a->done == 2 && !line);
}

int lap_box(const struct lapans *a, int line, int driver, int found)
{
    return lap_decides(a, line, driver) ? a->part : line || (!a && found);
}

/* with no question: the same, but a part is added only to a new installation */
int lap_unasked(const struct lapans *a, int line, int driver, int found, int fresh)
{
    return lap_decides(a, line, driver) ? a->part : line || (!a && fresh && found);
}

int cfg_add(TEXT *t, const char *dir, const char *uopts)
{
    int *seq, r;
    char (*sel)[SELMAX] = malloc(MAXCFG * SELMAX);
    if (!sel) {
        printf("Out of memory.\n");
        exit(3);
    }
    cfg_dead(t, dir);
    seq = seq_buf();
    r = cfg_add2(t, dir, uopts, seq, sel);
    free(sel);
    free(seq);
    return r;
}

static int is_other(const char *ln)
{
    return dev_line(ln, "PLATDRV.SYS", NULL, NULL) || dev_line(ln, "RDCHDRV.SYS", NULL, NULL);
}

static int cfg_line(char *line, const char *dir, const char *base, const char *sel)
{
    if (strlen(dir) + strlen(SYSFILE) + strlen(sel) + strlen(base) + sizeof("DEVICE=\\ ") > LMAX)
        return CFG_NOROOM;
    sprintf(line, "DEVICE=%s\\%s%s%s%s", dir, SYSFILE, sel, *base ? " " : "", base);
    return 0;
}

static int cfg_add2(TEXT *t, const char *dir, const char *uopts, int *seq, char (*sel)[SELMAX])
{
    char names[MAXCFG][MAXNAME + 1];
    char novxd[MAXCFG];
    char opts[256] = "";
    char o[256];
    static char EDIT_FAR line[LMAX];
    static char EDIT_FAR base[LMAX];
    int at[MAXCFG];
    char ahead[MAXCFG];
    int i, j, k, n, nc, na, old = 0, same, tries;
    unsigned skip = 0;
    TEXT *w;

    /* each configuration's selector, from the first line of the driver it runs */
    cfg_err = 0;
    nc = cfg_names(t, names);
    for (j = 0; j < nc; j++) {
        sel[j][0] = 0;
        novxd[j] = 0;
        n = cfg_seq(t, names[j], seq);
        ahead[j] = (char)stands_ahead(t, seq, n);
        for (k = 0; k < n; k++)
            if (dev_line(t->l[seq[k]], SYSFILE, NULL, o)) {
                if (pkg_vxd_words(o, sel[j], SELMAX, NULL) < 0)
                    return CFG_NOROOM;
                novxd[j] = (char)pkg_has_switch(o, "NOVXD");
                break;
            }
    }
    /* FreeDOS has no blocks: the file's own order (cfg_fdos below) */
    ours_ahead = stands_ahead(t, NULL, t->n);
    w = t_copy(t);
    for (i = 0; i < w->n;) {
        if (dev_line(w->l[i], SYSFILE, NULL, o)) {
            if (!old)
                strcpy(opts, o);
            old++;
            t_del(w, i);
        } else
            i++;
    }
    if (strlen(uopts ? uopts : opts) >= LMAX) {
        t_free(w);
        return CFG_NOROOM;
    }
    strcpy(base, uopts ? uopts : opts);
    pkg_vxd_strip(base);
    rtrim(base);
    memmove(base, skipws(base), strlen(skipws(base)) + 1);
    for (j = 0; j < (nc > 0 ? nc : 1); j++) {
        /* a configuration's own /NOVXD stays where the first line's switches lack it */
        if (j < nc && novxd[j] && !pkg_has_switch(base, "NOVXD") && strlen(sel[j]) + 8 <= SELMAX)
            strcat(sel[j], " /NOVXD");
        sel_add(sel[j], base);
    }
    if (cfg_line(line, dir, base, "")) {
        t_free(w);
        return CFG_NOROOM;
    }

    if (cfg_fdos) {
        /* one line for every menu choice, with the selector of the file's own first line of
           the driver, else that of the CONFIG.SYS FreeDOS leaves unread */
        if (nc < 1 || !old)
            strcpy(sel[0], old ? "" : vxd_carry);
        sel_add(sel[0], base);
        n = (!old && vxd_over) || cfg_line(line, dir, base, sel[0]) ? CFG_NOROOM : fd_place(w, line);
        if (n) {
            t_free(w);
            return n;
        }
        t_take(t, w);
        if (cfg_quiet)
            return old;
        if (old)
            say("  replacing the existing %s line%s\n", SYSFILE, old > 1 ? "s" : "");
        say("  %s\n", line);
        return old;
    }
    cfg_err = 0;
    nc = cfg_names(w, names);
    /* one line, else each in its own block (the odd tries); each with every configuration's
       working order kept, and where that finds no place, without it (the last two) */
    for (tries = 0; tries < 4 && !cfg_err; tries++) {
        TEXT *x = t_copy(w);
        na = 0;
        same = 1;
        skip = 0;
        for (j = 0; j < nc; j++) {
            n = cfg_seq(x, names[j], seq);
            ours_ahead = tries < 2 ? ahead[j] : 0;
            k = cfg_point(x, seq, n);
            at[j] = -1;
            if (k < 0)
                continue;
            at[j] = seq[k];
            if ((tries & 1) && names[j][0]) {
                /* the first line of the configuration's own block at or after its point:
                   the line goes after it, in no other configuration's way */
                int h = blk_find(x, names[j]), e = h + 1, q;
                char b[MAXNAME + 1];
                while (h >= 0 && e < x->n && !blk_name(x->l[e], b))
                    e++;
                at[j] = -2;
                for (q = k; q < n; q++)
                    if (seq[q] >= h && seq[q] < e) {
                        at[j] = seq[q];
                        break;
                    }
                /* no place there follows an other package's line after the block */
                for (q = 0; at[j] == -2 && q <= k; q++)
                    if (seq[q] >= e && is_other(x->l[seq[q]])) {
                        at[j] = -1;
                        skip |= 1u << j;
                    }
            }
            for (i = 0; i < j; i++)
                if (at[i] >= 0 && at[i] != at[j])
                    same = 0;
            na++;
        }
        if (cfg_err) {
            t_free(x);
            break;
        }
        if (!na) {
            t_free(x);
            t_free(w);
            if (!cfg_quiet)
                warn("no XMS driver is loaded in %s: nothing written; load HIMEM.SYS there and run the installer again", cfg_name);
            return CFG_NOXMS;
        }
        if (!(tries & 1) && !same) {
            t_free(x);
            continue;
        }
        for (j = 0; j < nc; j++)
            if (at[j] == -2)
                break;
        if (j == nc) {
            /* each place once, from the last, so that the earlier ones keep their lines */
            for (;;) {
                int m = -1, f = -1;
                for (j = 0; j < nc; j++)
                    if (at[j] >= 0 && at[j] > m)
                        m = at[j];
                if (m < 0)
                    break;
                for (j = 0; j < nc; j++)
                    if (at[j] == m) {
                        if (f < 0)
                            f = j;
                        else if (strcmp(sel[f], sel[j]))
                            break;      /* one place, two selectors: each in its own block */
                        at[j] = -1;
                    }
                if (j < nc)
                    break;
                if (cfg_line(line, dir, base, sel[f]) || t_ins(x, m + 1, line)) {
                    t_free(x);
                    t_free(w);
                    if (!cfg_quiet)
                        printf("  %s is too long\n", cfg_name);
                    return CFG_NOROOM;
                }
            }
            if (j == nc && cfg_check2(x, seq, skip) == 0) {
                t_free(w);
                t_take(t, x);
                if (cfg_quiet)
                    return old;
                if (old)
                    say("  replacing the existing %s line%s\n", SYSFILE, old > 1 ? "s" : "");
                for (i = 0; i < t->n; i++)
                    if (dev_line(t->l[i], SYSFILE, NULL, NULL))
                        say("  %s\n", t->l[i]);
                for (j = 0; j < nc; j++)
                    if (skip >> j & 1)
                        warn("no place in the configuration %s follows the lines of the other rdc packages: no line is written there", names[j]);
                return old;
            }
        }
        t_free(x);
    }
    t_free(w);
    if (cfg_quiet)
        return cfg_err ? CFG_LIMIT : CFG_NOPLACE;
    if (cfg_err) {
        warn("%s has more menu items or commands, a longer block name or deeper or circular INCLUDE= lines than the installer reads: nothing written; add the line yourself", cfg_name);
        return CFG_LIMIT;
    }
    warn("no one place in %s loads RDCUDOS.SYS once after the memory managers in every configuration: nothing written; add the line yourself", cfg_name);
    return CFG_NOPLACE;
}

/* the selectors after the run (section 10.4): the driver's lines of CONFIG.SYS t as cfg_add's
   plan leaves them (edit 1; the text as it is, 0), the text itself not changed: 1 where one
   carries a selector of its own that selects an image, plus 2 where one carries none */
int cfg_vxd(TEXT *t, const char *dir, int edit)
{
    char o[256];
    int i, on, r = 0;
    TEXT *x = t_copy(t);

    if (edit) {
        cfg_quiet = 1;
        cfg_add(x, dir, "");
        cfg_quiet = 0;
    }
    for (i = 0; i < x->n; i++)
        if (dev_line(x->l[i], SYSFILE, NULL, o))
            r |= pkg_vxd_words(o, NULL, 0, &on) > 0 ? on : 2;
    t_free(x);
    return r;
}

/* the image a line's selectors name, as the driver reads them: the last one (1 the 3.1x, 2 the
   3.0), 0 where one of them is not :30 or :31 (the driver then refuses), 4 with none. The driver
   reads no word written with a hyphen */
int cfg_sel_image(const char *opts)
{
    char sel[SELMAX];
    const char *p, *w;
    int on, one = 4;

    if (pkg_vxd_words(opts, sel, SELMAX, &on) <= 0)
        return 4;
    for (p = strchr(sel, ':'); p; p = strchr(p + 1, ':')) {
        for (w = p; w > sel && w[-1] != ' '; w--)
            ;
        if (*w == '-')
            continue;
        if (strcspn(p + 1, " ") != 2 || p[1] != '3' || (p[2] != '0' && p[2] != '1'))
            return 0;
        one = p[2] == '1' ? 1 : 2;
    }
    return one;
}

int cfg_targets(TEXT *t, const char *dir, const char *uopts)
{
    char o[256];
    int i, r = 0;
    TEXT *x = t_copy(t);

    cfg_quiet = 1;
    cfg_add(x, dir, uopts);
    cfg_quiet = 0;
    for (i = 0; i < x->n; i++)
        if (dev_line(x->l[i], SYSFILE, NULL, o) && !pkg_has_switch(o, "NOVXD"))
            r |= cfg_sel_image(o);
    t_free(x);
    return r;
}

/* each configuration of t that loads the driver (section 10.6): fn given its name ("" with
   no menu) and the switches of the first line of the driver it runs; their count */
int cfg_each(TEXT *t, void (*fn)(void *arg, const char *name, const char *opts), void *arg)
{
    char names[MAXCFG][MAXNAME + 1];
    char o[256];
    int *seq = seq_buf();
    int j, k, n, nc, count = 0;

    cfg_err = 0;
    nc = cfg_names(t, names);
    for (j = 0; j < nc; j++) {
        n = cfg_seq(t, names[j], seq);
        for (k = 0; k < n; k++)
            if (dev_line(t->l[seq[k]], SYSFILE, NULL, o)) {
                fn(arg, names[j], o);
                count++;
                break;
            }
    }
    free(seq);
    return count;
}

struct served { unsigned long setting; int bad; };

/* one more in bad for a configuration whose line leaves Windows without the enhanced mode
   driver: /NOVXD, a selector the driver refuses, or none where the settings file gives none
   or /NOINI keeps it out */
static void unserved(void *arg, const char *name, const char *opts)
{
    struct served *s = arg;
    int image = cfg_sel_image(opts);

    (void)name;
    s->bad += pkg_has_switch(opts, "NOVXD") || !image ||
              (image == 4 && (pkg_has_switch(opts, "NOINI") || (s->setting != 30 && s->setting != 31)));
}

/* 1 where a start can be without its XMS driver: a line DEVICE?=, which asks, or every XMS
   driver's line behind a FreeDOS menu number */
static int some_xms(TEXT *t)
{
    int i, all = 0, some = 0;

    for (i = 0; i < t->n; i++) {
        const char *p = cfg_prefix(t->l[i]);
        if (is_xms(p)) {
            const char *ask = strchr(p, '?'), *eq = strchr(p, '=');
            if (ask && eq && ask < eq)
                return 1;
            if (p == skipws(t->l[i]))
                all = 1;
            else
                some = 1;
        }
    }
    return some && !all;
}

/* 1 where, with the lines as this run writes them, a configuration can start Windows without
   the enhanced mode driver: one with no line of the driver, or one as unserved says */
int cfg_unserved(TEXT *t, const char *dir, const char *uopts, unsigned long setting)
{
    char names[MAXCFG][MAXNAME + 1];
    TEXT *x = t_copy(t);
    struct served s;
    int served;

    s.setting = setting;
    s.bad = some_xms(t);
    cfg_quiet = 1;
    cfg_add(x, dir, uopts);
    cfg_quiet = 0;
    served = cfg_each(x, unserved, &s);
    s.bad |= served < cfg_names(x, names);
    s.bad |= cfg_err;        /* choices beyond what is read count as without it */
    t_free(x);
    return s.bad != 0;
}
int cfg_nodir;
char cfg_far[PMAX];

/* a path of a CONFIG.SYS line as DOS reads it there, with the boot drive where it has none
   and from the root: an empty string where it does not fit, or is not a path of a drive of
   this machine (a network's, \\SERVER\SHARE, or any other with two separators first) */
void boot_path(char *out, const char *path, char drv)
{
    out[0] = 0;
    if (path[0] && path[1] == ':') {
        drv = (char)toupper((unsigned char)path[0]);
        path += 2;
    }
    if (!isalpha((unsigned char)drv))
        return;
    if (*path == '\\' || *path == '/')
        path++;
    if (*path == '\\' || *path == '/')
        return;
    if (strlen(path) + 4 <= PMAX)
        sprintf(out, "%c:\\%s", drv, path);
}

/* 1 where full, what DOS's TRUENAME makes of dir, is on dir's own drive: not where the drive
   is a substituted, joined or network one now, which it was not when CONFIG.SYS was read */
int dir_local(const char *dir, const char *full)
{
    return isalpha((unsigned char)full[0]) && full[1] == ':' && full[2] == '\\' &&
           toupper((unsigned char)full[0]) == toupper((unsigned char)dir[0]) && dir[1] == ':';
}

/* 1 where a line of the text holds name, in upper or lower case, whatever the line is */
int t_names(TEXT *t, const char *name)
{
    int i, n = strlen(name);
    const char *p;
    for (i = 0; i < t->n; i++)
        for (p = t->l[i]; *p; p++)
            if (!strnicmp(p, name, n))
                return 1;
    return 0;
}

/* the folder whose files the uninstaller deletes (design record 0009, section 5.1): the one
   CONFIG.SYS names, in dir; else the installer's own, def, where the driver is there, no
   start file names it in another way, and it is not the folder the program was started from,
   own, which may be the installation source or a backup; else none, dir left empty */
void uni_dir(char *dir, const char *own, const char *def, int there, int named)
{
    if (!dir[0] && there && !named && stricmp(def, own))
        strcpy(dir, def);
}

int ed_quiet;

void say(const char *fmt, ...)
{
    va_list ap;

    if (ed_quiet) {
#ifdef RDCU_WINSETUP
        /* the window keeps the line for its page of a run that failed */
        va_start(ap, fmt);
        w_done(fmt, ap);
        va_end(ap);
#endif
        return;
    }
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

/* a line of f, the answer to a question of Y or N: the whole line read, so that nothing of
   it answers the next question */
int ans_line(FILE *f)
{
    char b[8];
    int c, n = 0, bad = 0;
    while ((c = getc(f)) != EOF && c != '\n') {
        if (!n && SP(c))
            continue;
        if (n < (int)sizeof(b) - 1 && c)
            b[n++] = (char)c;
        else if (!SP(c))
            bad = 1;
    }
    if (c == EOF && !n && !bad)
        return ANS_END;
    b[n] = 0;
    rtrim(b);
    if (!bad && (!stricmp(b, "Y") || !stricmp(b, "YES")))
        return ANS_YES;
    if (!bad && (!stricmp(b, "N") || !stricmp(b, "NO")))
        return ANS_NO;
    return ANS_OTHER;
}

/* takes out every line that loads the driver or its CD device; the driver's directory
   into dir, drv being the boot drive; the number of lines taken out */
int cfg_del(TEXT *t, char *dir, char drv)
{
    char path[PMAX], full[PMAX];
    int i, n = 0;

    cfg_nodir = 0;
    cfg_far[0] = 0;

    for (i = 0; i < t->n;) {
        if (dev_line(t->l[i], SYSFILE, path, NULL) || dev_line(t->l[i], CDSYS, NULL, NULL)) {
            say("  removing: %s\n", t->l[i]);
            if (!dir[0] && dev_line(t->l[i], SYSFILE, NULL, NULL)) {
                if (!cfg_nodir) {
                    boot_path(full, path, drv);
                    if (full[0])
                        dir_of(dir, full);
                    else {
                        cfg_nodir = 1;
                        dir_of(cfg_far, path);
                    }
                }
            }
            n++;
            t_del(t, i);
        } else
            i++;
    }
    /* an earlier change's switched-off lines name files that are to go */
    if (dir[0])
        cfg_dead(t, dir);
    return n;
}

/* ---------------------------------------------------------------- the CD device */

/* The CD device's lines (design record 0009, section 4.10; roadmap question 180, (b)):
   RDCUCD.SYS right after each line of the driver in CONFIG.SYS, LASTDRIVE=Z where no
   LASTDRIVE line is there, and MSCDEX's line in AUTOEXEC.BAT with /D:RDCUCD01 and /L: past
   the driver's reserved letters, as WINUSB's cd_install and cd_remove write and take out
   theirs */

/* the first word of a batch line without the echo-off '@' before it, and without
   LH/LOADHIGH and their options */
static const char *cmd_word(const char *ln, char *tok)
{
    const char *p = skipws(ln);
    int n;
    while (*p == '@')
        p = skipws(p + 1);
    for (;;) {
        n = 0;
        while (p[n] && !SP(p[n]) && n < PMAX - 1) {
            tok[n] = p[n];
            n++;
        }
        tok[n] = 0;
        if (stricmp(tok, "LH") && stricmp(tok, "LOADHIGH") && tok[0] != '/')
            return p + n;
        p = skipws(p + n);
    }
}

static int is_cmd(const char *ln, const char *name)
{
    char tok[PMAX], b[PMAX], *dot;
    cmd_word(ln, tok);
    strcpy(b, base(tok));
    if ((dot = strchr(b, '.')) != NULL)
        *dot = 0;
    return !stricmp(b, name);
}

static char *find_opt(const char *ln, const char *opt)
{
    const char *p;
    size_t n = strlen(opt);
    for (p = ln; *p; p++)
        if (!strnicmp(p, opt, n) && (!p[n] || SP(p[n])) && (p == ln || SP(p[-1])))
            return (char *)p;
    return NULL;
}

/* the first option of ln that begins with pre, NULL where there is none */
static char *find_opt_prefix(const char *ln, const char *pre)
{
    const char *p = ln;
    size_t n = strlen(pre);
    for (; *p; p++)
        if (!strnicmp(p, pre, n) && (p == ln || SP(p[-1])))
            return (char *)p;
    return NULL;
}

/* the options of a batch line: what follows its program, so that LH's own /L: is not
   read as MSCDEX's */
static char *cmd_opts(const char *ln)
{
    char tok[PMAX];
    return (char *)cmd_word(ln, tok);
}

/* the option at o taken out of its line ln, with the blanks before it, so that an option
   the installer appended leaves the line as it was */
static void opt_cut(char *ln, char *o)
{
    char *e = o;
    while (*e && !SP(*e))
        e++;
    while (o > ln && SP(o[-1]))
        o--;
    memmove(o, e, strlen(e) + 1);
}

static char cd_carry[256];   /* the switches of an earlier CD line in an unread CONFIG.SYS */

void cfg_cd_carry(TEXT *t)
{
    char o[256];
    int i;

    cd_carry[0] = vxd_carry[0] = 0;
    vxd_over = 0;
    for (i = 0; t && i < t->n; i++)
        if (dev_line(t->l[i], SYSFILE, NULL, o)) {
            vxd_over = pkg_vxd_words(o, vxd_carry, SELMAX, NULL) < 0;
            break;
        }
    for (i = 0; t && i < t->n; i++)
        if (dev_line(t->l[i], CDSYS, NULL, o)) {
            strcpy(cd_carry, o);
            break;
        }
}

/* RDCUCD.SYS right after each line of the driver, as WINUSB's cd_install puts its CD
   device, every earlier line of it taken out first; its switches (/N:n) those of the first
   earlier line, where WINUSB's line kept none. The number of earlier lines, or CFG_NOROOM */
int cfg_cd(TEXT *t, const char *dir)
{
    char line[PMAX + 300], o[256], opts[256] = "";
    int i, old = 0;
    TEXT *w = t_copy(t);

    /* a numbered CD line of FreeDOS's menu is the user's: no second one beside it */
    for (i = 0; cfg_fdos && i < w->n; i++)
        if (menu_loads(w->l[i], CDSYS)) {
            t_free(w);
            return 0;
        }
    for (i = 0; i < w->n;) {
        if (dev_line(w->l[i], CDSYS, NULL, o)) {
            if (!old++)
                strcpy(opts, o);
            t_del(w, i);
        } else
            i++;
    }
    if (!old && cfg_fdos)
        strcpy(opts, cd_carry);
    sprintf(line, "DEVICE=%s\\%s%s%s", dir, CDSYS, *opts ? " " : "", opts);
    for (i = 0; i < w->n; i++)
        if (dev_line(w->l[i], SYSFILE, NULL, NULL)) {
            if (t_ins(w, i + 1, line)) {
                t_free(w);
                printf("  %s is too long\n", cfg_name);
                return CFG_NOROOM;
            }
            i++;
        }
    t_take(t, w);
    say("  %s\n", line);
    return old;
}

/* the letter of the last LASTDRIVE (or LASTDRIVEHIGH) line, '?' where its value is no
   letter; 0 where there is none */
static int ld_letter(TEXT *t)
{
    const char *p;
    int i, c = 0, d;
    for (i = 0; i < t->n; i++) {
        p = cfg_prefix(t->l[i]);        /* FreeDOS's !LASTDRIVE */
        if (strnicmp(p, "LASTDRIVE", 9))
            continue;
        p += 9;
        if (!strnicmp(p, "HIGH", 4))
            p += 4;
        p = skipws(p);
        if (*p == '=')
            p = skipws(p + 1);
        d = isalpha((unsigned char)*p) ? toupper((unsigned char)*p) : '?';
        /* FreeDOS: menu choices may have their own lines; the smallest decides */
        if (!cfg_fdos || !c || d < c)
            c = d;
    }
    return c;
}

/* LASTDRIVE=Z where CONFIG.SYS has no LASTDRIVE line, so that MSCDEX finds letters past
   the reserved ones: before the first block, so that every configuration runs it (WINUSB
   put it at the end, in the last block of a multi-configuration file). 0 where written,
   the letter of the line there ('?' where it is no letter), or CFG_NOROOM */
int cfg_lastdrive(TEXT *t)
{
    int i, c = ld_letter(t);
    if (c)
        return c;
    for (i = 0; i < t->n && !is_section(t->l[i]); i++)
        ;
    if (t_ins(t, i, "LASTDRIVE=Z")) {
        printf("  %s is too long\n", cfg_name);
        return CFG_NOROOM;
    }
    say("  LASTDRIVE=Z\n");
    return 0;
}

/* the uninstaller: LASTDRIVE=Z taken out where the kept original has no LASTDRIVE line,
   the installer having written it (WINUSB marked that with a file of its own); nothing
   where no original is kept. The number of lines taken out */
int cfg_lastdrive_del(TEXT *t, TEXT *orig)
{
    char b[16];
    int i, n = 0;
    if (!orig || ld_letter(orig))
        return 0;
    for (i = 0; i < t->n && !n && !is_section(t->l[i]); i++) {
        strncpy(b, skipws(t->l[i]), sizeof(b) - 1);
        b[sizeof(b) - 1] = 0;
        rtrim(b);
        if (!stricmp(b, "LASTDRIVE=Z")) {
            say("  removing: %s\n", t->l[i]);
            t_del(t, i);
            n++;
        }
    }
    return n;
}

/* the units the driver reserves by its switches, read as it reads /R:n: one or two
   digits, 0 passed over, more than 16 taken as 16, the last /R:n given; 0 where none is */
int opt_units(const char *opts)
{
    const char *p;
    int v = 0, n, d;
    for (p = opts; *p; p++) {
        if ((p[0] != '/' && p[0] != '-') || toupper((unsigned char)p[1]) != 'R' || p[2] != ':')
            continue;
        for (n = 0, d = 3; d < 5 && isdigit((unsigned char)p[d]); d++)
            n = n * 10 + p[d] - '0';
        if (n)
            v = n > 16 ? 16 : n;
    }
    return v;
}

/* 1 where an MSCDEX line names the CD device */
int aut_ours(TEXT *t)
{
    int i;
    for (i = 0; i < t->n; i++)
        if (is_cmd(t->l[i], "MSCDEX") && find_opt(t->l[i], CDOPT))
            return 1;
    return 0;
}

/* MSCDEX's line, as WINUSB's cd_install: the first MSCDEX line (LH or LOADHIGH before it
   too) given /D:RDCUCD01 where it lacks it; without one a line of mscdex, the program
   found, before SMARTDRV (which caches the CD drives MSCDEX has when it loads) and WIN, or
   at the end. And /L:letter where the line has no /L: (one there kept, its letter into
   *lhave, else 0); letter 0: none written. 0, AUT_NOPROG where there is no MSCDEX line and
   mscdex is NULL, or CFG_NOROOM, the text then as it was */
int aut_add(TEXT *t, const char *mscdex, int letter, int *lhave)
{
    char line[LMAX], *o;
    int i, at = -1;

    *lhave = 0;
    for (i = 0; i < t->n; i++)
        if (is_cmd(t->l[i], "MSCDEX"))
            break;
    if (i < t->n) {
        if (strlen(t->l[i]) + 20 >= LMAX) {
            printf("  The MSCDEX line is too long\n");
            return CFG_NOROOM;
        }
        strcpy(line, t->l[i]);
        if (!find_opt(line, CDOPT)) {
            rtrim(line);
            strcat(line, " " CDOPT);
        }
        if ((o = find_opt_prefix(cmd_opts(line), "/L:")) != NULL) {
            *lhave = toupper((unsigned char)o[3]);
        } else if (letter) {
            rtrim(line);
            sprintf(line + strlen(line), " /L:%c", letter);
        }
        if (strcmp(line, t->l[i])) {
            t_set(t, i, line);
            say("  %s\n", line);
        }
        return 0;
    }
    if (!mscdex)
        return AUT_NOPROG;
    for (i = 0; i < t->n && at < 0; i++)
        if (is_cmd(t->l[i], "SMARTDRV") || is_cmd(t->l[i], "WIN"))
            at = i;
    sprintf(line, "%s %s", mscdex, CDOPT);
    if (letter)
        sprintf(line + strlen(line), " /L:%c", letter);
    if (t_ins(t, at < 0 ? t->n : at, line)) {
        printf("  AUTOEXEC.BAT is too long\n");
        return CFG_NOROOM;
    }
    say("  %s\n", line);
    return 0;
}

/* the uninstaller, as WINUSB's cd_remove: /D:RDCUCD01 taken out of each MSCDEX line, and a
   line with no /D: left taken out; where a /D: is left, its /L: taken out too where the
   kept original's MSCDEX lines have none, the installer having given it. The number of
   lines changed */
int aut_del(TEXT *t, TEXT *orig)
{
    char *o;
    int i, n = 0, keepl = 1;

    if (orig) {
        keepl = 0;
        for (i = 0; i < orig->n; i++)
            if (is_cmd(orig->l[i], "MSCDEX") && find_opt_prefix(cmd_opts(orig->l[i]), "/L:"))
                keepl = 1;
    }
    for (i = 0; i < t->n;) {
        if (is_cmd(t->l[i], "MSCDEX") && (o = find_opt(t->l[i], CDOPT)) != NULL) {
            opt_cut(t->l[i], o);
            n++;
            if (!find_opt_prefix(cmd_opts(t->l[i]), "/D:")) {
                say("  removing the MSCDEX line\n");
                t_del(t, i);
                continue;
            }
            if (!keepl && (o = find_opt_prefix(cmd_opts(t->l[i]), "/L:")) != NULL)
                opt_cut(t->l[i], o);
            say("  %s\n", t->l[i]);
        }
        i++;
    }
    return n;
}

/* ---------------------------------------------------------------- RDCUWAPI.COM */

/* RDCUWAPI.COM's line (design record 0007, section 15; questions 807 to 810): written new,
   WINUSB's installer having no such program */

/* the program's word of a batch line, as cmd_word gives it but ended at a redirection or a
   pipe as well (RDCUWAPI.COM>NUL); the rest of the line after it */
static const char *wapi_word(const char *ln, char *tok)
{
    const char *e = cmd_word(ln, tok);
    char *r = strpbrk(tok, "<>|");
    if (r) {
        e -= strlen(r);
        *r = 0;
    }
    return e;
}

/* 1 where the line runs RDCUWAPI, with or without its folder and extension */
static int is_wapi(const char *ln)
{
    char tok[PMAX], b[PMAX], *dot;
    wapi_word(ln, tok);
    strcpy(b, base(tok));
    if ((dot = strchr(b, '.')) != NULL)
        *dot = 0;
    return !stricmp(b, "RDCUWAPI");
}

int aut_wapi_has(TEXT *t)
{
    int i;
    for (i = 0; i < t->n; i++)
        if (is_wapi(t->l[i]))
            return 1;
    return 0;
}

/* the folder's program on its own line after the leading ECHO, REM and empty lines, so that
   no WIN, GOTO or program that does not return before it is passed by; where a line runs
   it, that line's program word made the folder's program unless it names that file
   already, with or without its extension (question 810) */
int aut_wapi(TEXT *t, const char *dir)
{
    char prog[PMAX], line[LMAX], tok[PMAX];
    const char *e;
    int i, at;

    if (!path_join(prog, dir, WAPICOM)) {
        printf("  The installation folder's name is too long for AUTOEXEC.BAT\n");
        return CFG_NOROOM;
    }
    for (i = 0; i < t->n; i++)
        if (is_wapi(t->l[i]))
            break;
    if (i < t->n) {
        e = wapi_word(t->l[i], tok);
        at = (int)(e - t->l[i]) - (int)strlen(tok);
        if (!stricmp(tok, prog) || (!strchr(base(tok), '.') && strlen(tok) + 4 == strlen(prog)
                                    && !strnicmp(tok, prog, strlen(tok))))
            return 0;
        if (strlen(t->l[i]) - strlen(tok) + strlen(prog) >= LMAX) {
            printf("  The RDCUWAPI line is too long\n");
            return CFG_NOROOM;
        }
        memcpy(line, t->l[i], at);
        strcpy(line + at, prog);
        strcat(line, e);
        t_set(t, i, line);
        say("  %s\n", line);
        return 0;
    }
    for (i = 0; i < t->n; i++) {
        cmd_word(t->l[i], tok);
        if (tok[0] && stricmp(tok, "ECHO") && stricmp(tok, "REM"))
            break;
    }
    if (t_ins(t, i, prog)) {
        printf("  AUTOEXEC.BAT is too long\n");
        return CFG_NOROOM;
    }
    say("  %s\n", prog);
    return 0;
}

/* the uninstaller: every line that runs RDCUWAPI taken out, its program being deleted with
   the package or, kept with /K, refusing to load without the driver */
int aut_wapi_del(TEXT *t)
{
    int i, n = 0;
    for (i = 0; i < t->n;) {
        if (is_wapi(t->l[i])) {
            say("  removing: %s\n", t->l[i]);
            t_del(t, i);
            n++;
        } else
            i++;
    }
    return n;
}

/* ---------------------------------------------------------------- INI files */

static void ini_header(const char *line, char *name)
{
    const char *p = skipws(line), *q;

    name[0] = 0;
    if (*p != '[')
        return;
    p = skipws(p + 1);
    q = strchr(p, ']');
    if (q && q - p < 64) {
        memcpy(name, p, q - p);
        name[q - p] = 0;
        rtrim(name);
    }
}

/* index of the [sec] header, -1 if missing */
static int ini_next(TEXT *t, const char *sec, int start)
{
    char name[64];
    int i;

    for (i = start; i < t->n; i++) {
        ini_header(t->l[i], name);
        if (name[0] && !stricmp(name, sec))
            return i;
    }
    return -1;
}

int ini_sec(TEXT *t, const char *sec)
{
    return ini_next(t, sec, 0);
}

static int ini_end(TEXT *t, int h)
{
    int e = h + 1;
    while (e < t->n && !is_section(t->l[e]))
        e++;
    return e;
}

/* The value starts after the key, equals sign and any leading whitespace. */
static const char *ini_value(const char *line, const char *key)
{
    const char *p = skipws(line), *eq, *end;
    int n = strlen(key);

    if (*p == ';')
        return NULL;
    eq = strchr(p, '=');
    if (!eq || eq - p > 63)
        return NULL;
    end = eq;
    while (end > p && SP(end[-1]))
        end--;
    return end - p == n && !strnicmp(p, key, n) ? skipws(eq + 1) : NULL;
}


/* INIT trims blanks and separated comments before recognizing a header. */
static const char *setting_start(TEXT *t, int row)
{
    const char *p = t->l[row];
    if (row == 0 && !strncmp(p, "\357\273\277", 3))
        p += 3;
    return skipws(p);
}

static const char *setting_value_end(const char *p)
{
    const char *start = p;
    while (*p && !(p > start && SP(p[-1]) && (*p == ';' || *p == '#')))
        p++;
    while (p > start && SP(p[-1]))
        p--;
    return p;
}

/* 0: not a header, 1: ours, 2: another section. */
static int setting_section(const char *p)
{
    const char *end;
    if (*p != '[')
        return 0;
    end = setting_value_end(p);
    if (end[-1] != ']')
        return 0;
    return span_equal(p, end - p, "[" OWNSEC "]") ? 1 : 2;
}

static int setting_names(const char *p, const char *key)
{
    return ini_value(p, key) || span_equal(p, setting_value_end(p) - p, key);
}

/* Setup's DOS settings can occur in more than one [RdcUsb] section. */
static int setting_line(TEXT *t, const char *key, int *commented)
{
    int i, section = 0, active = -1, header;
    const char *p;

    *commented = -1;
    for (i = 0; i < t->n; i++) {
        p = setting_start(t, i);
        header = setting_section(p);
        if (header)
            section = header;
        else if (section == 1) {
            if (*p == ';' && ini_value(p + 1, key))
                *commented = i;
            else if (setting_names(p, key))
                active = i;
        }
    }
    return active;
}

static const char *template_key(const char *line, char *key)
{
    const char *eq;
    if (*line != ';' || !(eq = strchr(line, '=')) ||
        eq - line < 2 || eq - line > 64)
        return NULL;
    memcpy(key, line + 1, eq - line - 1);
    key[eq - line - 1] = 0;
    if (strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") != strlen(key))
        return NULL;
    return eq + 1;
}

static int setting_insert(TEXT *t, int at, const char *line)
{
    unsigned char eol = EOL_CRLF;
    int i;
    for (i = 0; i < t->n; i++)
        if (t->eol[i] != EOL_NONE) {
            eol = t->eol[i];
            break;
        }
    if (t_ins(t, at, line))
        return -1;
    if (at && t->eol[at - 1] == EOL_NONE)
        t->eol[at - 1] = eol;
    t->eol[at] = eol;
    return 0;
}

static int setting_end(TEXT *t)
{
    int i, start = -1;
    for (i = 0; i < t->n; i++) {
        int section = setting_section(setting_start(t, i));
        if (section == 1)
            start = i;
        else if (section && start >= 0)
            return i;
    }
    if (start < 0 && setting_insert(t, t->n, "[" OWNSEC "]"))
        return -1;
    return t->n;
}

static int setting_position(TEXT *t, TEXT *sample, int row)
{
    char key[64];
    int i, active, commented;

    for (i = row - 1; i >= 0; i--)
        if (template_key(sample->l[i], key)) {
            active = setting_line(t, key, &commented);
            if (active >= 0 || commented >= 0)
                return 1 + (active > commented ? active : commented);
        }
    return setting_end(t);
}

static int setting_number(const char *text, unsigned long *value)
{
    const char *p = skipws(text);
    const char *digits = "0123456789abcdef";
    const char *digit;
    unsigned long n = 0;
    unsigned radix = 10, d;

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        radix = 16;
    }
    if (!*p || !strchr(digits, tolower((unsigned char)*p)))
        return 0;
    while (*p && !SP(*p)) {
        digit = strchr(digits, tolower((unsigned char)*p++));
        if (!digit || (d = digit - digits) >= radix || n > (0xffffffffUL - d) / radix)
            return 0;
        n = n * radix + d;
    }
    if (*skipws(p))
        return 0;
    *value = n;
    return 1;
}

/* A selected key's last assignment wins even if that value is invalid. */
int ini_number_value(TEXT *t, const char *key, unsigned long *value)
{
    char text[256];
    const char *p;
    unsigned len;
    int commented, row = setting_line(t, key, &commented);

    if (row < 0)
        return 0;
    p = ini_value(setting_start(t, row), key);
    if (!p)
        return 0;
    len = setting_value_end(p) - p;
    if (len >= sizeof(text))
        return 0;
    memcpy(text, p, len);
    text[len] = 0;
    return setting_number(text, value);
}

static int setting_equal(const char *a, const char *b)
{
    unsigned long x, y;
    return !strcmp(a, b) || (setting_number(a, &x) && setting_number(b, &y) && x == y);
}

#define DETAIL(lo, hi, fallback, switches, flags, kind) { lo, hi, fallback, kind },
static const struct {
    unsigned long low, high, fallback;
    unsigned kind;
} setting_details[] = { RDCU_INI_DETAILS(DETAIL) };
#undef DETAIL

#define PARSE(name, pass, flags, recipe) { name, recipe, flags },
static const struct {
    const char *name, *recipe;
    unsigned flags;
} setting_keys[] = { RDCU_INI_PARSE_TABLE(PARSE) };
#undef PARSE

static unsigned setting_index(const char *name, unsigned len)
{
    unsigned i;
    for (i = 0; i < RDCU_INI_KEY_COUNT; i++)
        if (strlen(setting_keys[i].name) == len && !strnicmp(setting_keys[i].name, name, len))
            break;
    return i;
}

static int setting_default(const char *key, const char *def, const char *value)
{
    unsigned long n;
    unsigned i = setting_index(key, strlen(key));
#define KEEP_EXPLICIT(name) if (!stricmp(key, name)) return 0;
    RDCU_INI_EXPLICIT_DEFAULTS(KEEP_EXPLICIT)
#undef KEEP_EXPLICIT
    if (i < RDCU_INI_KEY_COUNT && setting_details[i].kind != RDCU_INI_KIND_LIST)
        return setting_number(value, &n) && n == setting_details[i].fallback;
    return def && setting_equal(def, value);
}

int ini_set_key(TEXT *t, TEXT *sample, const char *key, const char *value, int *written)
{
    static char EDIT_FAR line[LMAX];
    char name[64];
    int section = 0, header;
    const char *def = NULL, *old, *p, *suffix;
    int i, row, active, commented, at, prefix, comment, changed = 0, duplicates = 0;

    if (!*key || strlen(key) > 63 ||
        strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") != strlen(key) ||
        strpbrk(value, "\r\n\032") || strlen(value) >= LMAX - 66)
        return -1;
    for (row = 0; row < sample->n; row++) {
        def = template_key(sample->l[row], name);
        if (def && !stricmp(name, key))
            break;
        def = NULL;
    }
    comment = setting_default(key, def, value);
    active = setting_line(t, key, &commented);
    at = active >= 0 ? active : commented;
    if (at < 0) {
        if (row == sample->n)
            row = 0;
        at = setting_position(t, sample, row);
        sprintf(line, "%s%s=%s", comment ? ";" : "", key, value);
        if (at < 0 || setting_insert(t, at, line))
            return -1;
        if (written)
            ++*written;
        return 0;
    }
    old = t->l[at];
    p = skipws(old);
    suffix = ini_value(*p == ';' ? p + 1 : p, key);
    if (!suffix) {
        /* INIT reads a bare key as an empty assignment. Keep its text
           and insert the new assignment after it, so it wins. */
        if (strlen(old) >= LMAX - 1)
            return -1;
        sprintf(line, ";%s", old);
        t_set(t, at, line);
        duplicates++;
        sprintf(line, "%s%s=%s", comment ? ";" : "", key, value);
        if (setting_insert(t, at + 1, line))
            return -1;
        changed = 1;
    } else {
        p = setting_value_end(suffix);
        prefix = suffix - old;
        memcpy(line, suffix, p - suffix);
        line[p - suffix] = 0;
        if (comment != (active < 0) || !setting_equal(line, value)) {
            int add_semi = active >= 0 && comment;
            if ((unsigned)prefix + strlen(value) + strlen(p) + add_semi >= LMAX)
                return -1;
            if (add_semi)
                line[0] = ';';
            memcpy(line + add_semi, old, prefix);
            line[prefix + add_semi] = 0;
            if (active < 0 && !comment) {
                char *semi = strchr(line, ';');
                memmove(semi, semi + 1, strlen(semi));
            }
            strcat(line, value);
            strcat(line, p);
            t_set(t, at, line);
            changed = 1;
        }
    }

    for (i = 0; active >= 0 && i < active; i++) {
        p = setting_start(t, i);
        header = setting_section(p);
        if (header)
            section = header;
        else if (section == 1 && setting_names(p, key)) {
            if (strlen(t->l[i]) >= LMAX - 1)
                return -1;
            sprintf(line, ";%s", t->l[i]);
            t_set(t, i, line);
            duplicates++;
        }
    }
    if (written && (changed || duplicates))
        ++*written;
    return duplicates;
}

int ini_add_blocks(TEXT *t, TEXT *sample)
{
    char key[64];
    int h = ini_sec(sample, OWNSEC), e, start, i, j, at, commented;

    if (h < 0)
        return -1;
    e = ini_end(sample, h);
    for (start = i = h + 1; i < e; i++) {
        if (!template_key(sample->l[i], key))
            continue;
        if (setting_line(t, key, &commented) < 0 && commented < 0) {
            at = setting_position(t, sample, i);
            if (at < 0)
                return -1;
            for (j = start; j <= i; j++)
                if (setting_insert(t, at++, sample->l[j]))
                    return -1;
        }
        start = i + 1;
    }
    return 0;
}

/* Apply each key once so an overridden option cannot activate its default. */
int ini_queue_pair(TEXT *pairs, const char *pair)
{
    const char *eq = strchr(pair, '=');
    size_t len;
    int i;

    if (!eq || eq == pair)
        return -1;
    len = eq - pair + 1;
    for (i = 0; i < pairs->n; i++)
        if (!strnicmp(pairs->l[i], pair, len)) {
            t_set(pairs, i, pair);
            return 0;
        }
    return t_ins(pairs, pairs->n, pair);
}

int ini_apply_pair(TEXT *t, TEXT *sample, const char *pair, int *written)
{
    char key[64];
    const char *eq = strchr(pair, '=');
    if (!eq || eq == pair || eq - pair >= sizeof(key))
        return -1;
    memcpy(key, pair, eq - pair);
    key[eq - pair] = 0;
    return ini_set_key(t, sample, key, eq + 1, written);
}

static int switch_list(const struct ini_switch *m)
{
    return !stricmp(m->name, "HC:") || !stricmp(m->name, "NOHC:");
}

static int pci_list_valid(const char *p)
{
    unsigned count = 0;
    char *end;
    unsigned long dev;
    int n;

    if (strlen(p) > RDCU_INI_DOSCONTROLLERS_MAX)
        return 0;
    do {
        if (++count > 16)
            return 0;
        n = strspn(p, "0123456789abcdefABCDEF");
        if (n < 1 || n > 2 || p[n] != ':')
            return 0;
        p += n + 1;
        n = strspn(p, "0123456789abcdefABCDEF");
        if (n < 1 || n > 2 || p[n] != '.')
            return 0;
        dev = strtoul(p, &end, 16);
        if (end != p + n || dev > 31)
            return 0;
        p += n + 1;
        if (*p < '0' || *p > '7')
            return 0;
        p++;
        if (!*p)
            return 1;
    } while (*p++ == ',');
    return 0;
}

/* Look up the spelling and bounds used by both INIT passes. */
const char *ini_pair_error(const char *pair)
{
#define ANSWERED(name) name,
    static const char *const answered[] = { RDCU_INI_ANSWERED_NAMES(ANSWERED) NULL };
#undef ANSWERED
    const char *eq = strchr(pair, '='), *text, *recipe;
    unsigned i, len;
    unsigned long value;
    char *end;

    if (!eq || eq == pair)
        return "expected Name=value";
    len = eq - pair;
    i = setting_index(pair, len);
    if (i == RDCU_INI_KEY_COUNT) {
        for (i = 0; answered[i]; i++)
            if (strlen(answered[i]) == len && !strnicmp(answered[i], pair, len))
                return "answered by the driver";
        return "unknown setting";
    }
    if (setting_keys[i].flags & RDCU_INI_TEST)
        return "test-only setting";
    text = eq + 1;
    if (strlen(pair) > 255)
        return "setting line exceeds 255 characters";
    if (setting_details[i].kind == RDCU_INI_KIND_LIST)
        return pci_list_valid(text) ? NULL : "expected up to 16 bb:dd.f locations separated by commas (95 characters)";
    if (strpbrk(text, "\r\n\v\f") || !setting_number(text, &value))
        return "expected a decimal or 0x hexadecimal number up to 32 bits";
    if (setting_details[i].kind == RDCU_INI_KIND_FLAG && value != 1)
        return "a flag is set by 1";
    if (value < setting_details[i].low || value > setting_details[i].high)
        return "value out of range";
    if (setting_details[i].kind == RDCU_INI_KIND_ENUM || (setting_keys[i].flags & RDCU_INI_BITS)) {
        unsigned long allowed = 0;
        for (recipe = setting_keys[i].recipe; *recipe; recipe++) {
            unsigned long choice = strtoul(recipe, &end, 10);
            if (setting_details[i].kind == RDCU_INI_KIND_ENUM && choice == value)
                return NULL;
            allowed |= choice;
            recipe = strchr(end, ',');
            if (!recipe)
                break;
        }
        if (setting_details[i].kind == RDCU_INI_KIND_ENUM)
            return "value is not an allowed choice";
        if (value & ~allowed)
            return "unsupported bits";
    }
    return NULL;
}

static int switch_decimal(const char *name, const char *value, char delimiter)
{
    unsigned long n;
    size_t len = strlen(value);

    if (!len || strspn(value, "0123456789") != len ||
        !setting_number(value, &n))
        return 0;
    if (!stricmp(name, "R:"))
        return len <= 2 && n != 0;
    if (!stricmp(name, "COM:"))
        return len == 1 && n >= RDCU_INI_DOSCOMBASE_MIN && n <= RDCU_INI_DOSCOMBASE_MAX;
    if (!stricmp(name, "WINVXD:"))
        return len == 2 && (n == 30 || n == 31);
    if (!stricmp(name, "XHCITO:"))
        return n >= RDCU_INI_XHCICOMMANDTIMEOUTMS_MIN && n <= RDCU_INI_XHCICOMMANDTIMEOUTMS_MAX;
    if (!stricmp(name, "XFERPOOL:"))
        return delimiter != '/';
    return 1;
}

static const struct ini_switch *switch_mapping(const struct ini_switch *m,
                                                const char *word, int n)
{
    int len;
    for (; m->name; m++) {
        if (*word != '/' && *word != '-')
            continue;
        /* the driver reads these two after a slash alone */
        if (*word == '-' && (!strcmp(m->name, "IRQ") || !strncmp(m->name, "RTC", 3)))
            continue;
        len = strlen(m->name);
        if (n == len && m->name[len - 1] == ':' &&
            !strnicmp(word + 1, m->name, len - 1) && switch_list(m))
            return m;       /* bare /HC and /NOHC also append an empty list */
        if (n <= len || strnicmp(word + 1, m->name, len))
            continue;
        if ((!m->value && !m->mask) || n == len + 1)
            return m;
    }
    return m;
}

static int switch_pair(TEXT *pairs, const struct ini_switch *m, const char *word, int n)
{
    char pair[256], value[96];
    const char *prev = NULL, *next, *reason;
    int i, len = strlen(m->name) + 1, count = n - len;

    for (i = 0; i < pairs->n; i++) {
        prev = ini_value(pairs->l[i], m->key);
        if (prev)
            break;
    }
    /* An empty queued value means the whole group must stay on DEVICE. */
    if (prev && !*prev)
        return 0;
    /* INIT can refuse these flags when they come from the file; the selector stays on each
       configuration's own line (design record 0048, section 10.4) */
    if (!stricmp(m->name, "WIN") || !stricmp(m->name, "NOVXD") || !stricmp(m->name, "WINVXD:")) {
        sprintf(pair, "%s=", m->key);
        return ini_queue_pair(pairs, pair);
    }
    if (m->mask)
        sprintf(value, "%u", m->mask | (prev ? (unsigned)strtoul(prev, NULL, 10) : 0));
    else if (m->value)
        strcpy(value, m->value);
    else if (count <= 0 || count >= sizeof(value))
        value[0] = 0;
    else if (switch_list(m)) {
        next = skipws(word + n);
        if ((*next && *next != '/' && *next != '-') ||
            (prev && strlen(prev) + 1 + count >= sizeof(value))) {
            value[0] = 0;
        } else {
            if (prev)
                sprintf(value, "%s,%.*s", prev, count, word + len);
            else
                sprintf(value, "%.*s", count, word + len);
        }
    } else {
        sprintf(value, "%.*s", count, word + len);
        if (!switch_decimal(m->name, value, word[n]))
            value[0] = 0;
    }
    sprintf(pair, "%s=%s", m->key, value);
    reason = *value ? ini_pair_error(pair) : "switch value cannot be moved";
    if (reason) {
        printf("  Keeping %.*s on the DEVICE= line (%s).\n", n, word, reason);
        pair[strlen(m->key) + 1] = 0;
    }
    return ini_queue_pair(pairs, pair);
}

/* Classify the whole group before moving any occurrence of a repeated switch. */
int ini_move_switches(char *tail, const struct ini_switch *map, TEXT *pairs, int replace_at)
{
    const struct ini_switch *m;
    const char *p, *word, *value = NULL;
    char *out = tail;
    int i, n, pass, count = 0, segment = -1, seen = 0;

    for (pass = 0; pass < 2; pass++) {
        for (p = tail; *p; p = word + n) {
            word = skipws(p);
            n = *word ? 1 + strcspn(word + 1, " /\t\r\n") : 0;
            if (*word == ';')
                n = strlen(word);
            m = switch_mapping(map, word, n);
            if (!pass) {
                /* As the driver reads one line, in any order: /POLL wins over /IRQ, and
                   /RTC over /NORTC. The switches from replace_at on still replace the
                   ones before it. */
                if (segment != (word - tail >= replace_at)) {
                    segment = word - tail >= replace_at;
                    seen = 0;
                }
                if (m->name && m->key) {
                    int wins = !strcmp(m->name, "POLL") ? 1 :
                               !strncmp(m->name, "RTC", 3) ? 2 : 0;
                    seen |= wins;
                    if ((!strcmp(m->name, "IRQ") && (seen & 1)) ||
                        (!strcmp(m->name, "NORTC") && (seen & 2)))
                        continue;
                }
                if (m->name && m->key && switch_pair(pairs, m, word, n))
                    return -1;
                continue;
            }
            if (m->name && m->key) {
                for (i = 0; i < pairs->n; i++) {
                    value = ini_value(pairs->l[i], m->key);
                    if (value)
                        break;
                }
                if (*value) {
                    count++;
                    continue;
                }
            } else if (m->name || word - tail < replace_at)
                continue;
            memmove(out, p, word + n - p);
            out += word + n - p;
        }
    }
    *out = 0;
    for (i = pairs->n - 1; i >= 0; i--)
        if (!strchr(pairs->l[i], '=')[1])
            t_del(pairs, i);
    return count;
}

/* Match the entire basename, keeping the extension. WIN.INI lists accept
   the same separators as list_edit; quotes can enclose a path with spaces. */
static int winusb_value(const char *p, const char *name, int list)
{
    const char *file, *end;
    int quoted, match;

    while (*p && *p != ';') {
        if (list && (*p == ',' || SP(*p))) {
            p++;
            continue;
        }
        quoted = *p == '"';
        p += quoted;
        file = p;
        while (*p && (quoted ? *p != '"' :
                      !SP(*p) && *p != ';' && (!list || *p != ','))) {
            if (*p == '\\' || *p == '/' || *p == ':')
                file = p + 1;
            p++;
        }
        if (quoted && *p != '"')
            return 0;
        match = span_equal(file, p - file, name);
        p += quoted;
        if (!list) {
            end = skipws(p);
            return match && (!*end || *end == ';');
        }
        if (!*p || *p == ';' || *p == ',' || SP(*p)) {
            if (match)
                return 1;
        } else {
            while (*p && *p != ';' && *p != ',' && !SP(*p))
                p++;
        }
    }
    return 0;
}

static const struct {
    const char *sec, *key, *file;
} winusb_entries[] = {
    { "boot", "mouse.drv", "WINMOUSE.DRV" },
    { "386Enh", "device", "WINUSB.386" },
    { "windows", "load", "WINWHEEL.EXE" },
    { "windows", "run", "WINWHEEL.EXE" }
};

static const char *winusb_active(const char *line, const char *sec, int system)
{
    int k, first = system ? 0 : 2;
    const char *p;

    for (k = first; k < first + 2; k++) {
        if (stricmp(sec, winusb_entries[k].sec))
            continue;
        p = ini_value(line, winusb_entries[k].key);
        if (p && winusb_value(p, winusb_entries[k].file, !system))
            return winusb_entries[k].file;
    }
    return NULL;
}

#define SCAN_WIDTH 2048
#define SCAN_OVERLAP 16   /* Longer than the longest name, for matches across chunks. */
#define SCAN_CHAINS 32
#define SCAN_CHAIN_PREFIX 260

volatile int setup_critical_seen;

static int scan_contains(const char *line, const char *name)
{
    size_t n = strlen(name);
    while (*line) {
        if (!strnicmp(line, name, n))
            return 1;
        line++;
    }
    return 0;
}

static const char *scan_long(const char *line, int kind)
{
    int k, first = kind == 1 ? 0 : 2;

    if (kind < 0) {
        for (k = 0; usb_drivers[k]; k++)
            if (scan_contains(line, usb_drivers[k]))
                return usb_drivers[k];
    } else {
        for (k = first; k < first + 2; k++)
            if (scan_contains(line, winusb_entries[k].file))
                return winusb_entries[k].file;
    }
    return NULL;
}

/* Root-relative paths use the boot drive even when Setup starts elsewhere. */
static int scan_chain_path(char *out, const char *root, const char *target, size_t len)
{
    size_t prefix = base(root) - root;
    const char *original = target;
    size_t original_len = len;

    if (!len)
        return 0;
    if (len >= 2 && target[1] == ':') {
        out[0] = target[0];
        out[1] = ':';
        out[2] = '\\';
        prefix = 3;
        target += 2;
        len -= 2;
        root = out;
    }
    if (len && (*target == '\\' || *target == '/')) {
        target++;
        len--;
    }
    if (prefix + len >= PMAX) {
        int count = original_len < PMAX + 3 ? (int)original_len : PMAX + 3;

        sprintf(out, "%.*s", count, original);
        return -1;
    }
    if (root != out)
        memcpy(out, root, prefix);
    memcpy(out + prefix, target, len);
    out[prefix + len] = 0;
    return 1;
}

static int scan_config(const char *path, int kind, int chains, const char **part, char *found)
{
    /* A CHAIN target is opened only after the whole line has been scanned. */
    static char line[SCAN_WIDTH + 1];
    char sec[64] = "", next[PMAX + 4];
    const char *target = NULL;
    enum { QUOTE_DONE, QUOTE_OPEN, QUOTE_CLOSED } quote = QUOTE_DONE;
    size_t target_len;
    FILE *f;
    int c, r = 0, n = 0, long_line = 0, chain_path = 0;

    setup_critical_seen = 0;
    if (ed_fault && (c = ed_fault(ED_SCAN_OPEN)) != 0) {
        errno = c;
        f = NULL;
    } else
        f = fopen(path, "rb");
    if (!f) {
        if (errno == ENOENT && !setup_critical_seen)
            return 1;
        strcpy(found, path);
        return -1;
    }
    setup_critical_seen = 0;
    while (!*part) {
        c = getc(f);
        if (c == EOF && (ferror(f) || setup_critical_seen || fault(ED_READ))) {
            strcpy(found, path);
            r = -1;
            break;
        }
        if (c == EOF || c == 0x1A || c == '\r' || c == '\n') {
            line[n] = 0;
            target_len = 0;
            if (long_line) {
                *part = scan_long(line, kind);
            } else if (kind < 0) {
                *part = cfg_usb_driver(line, &target, &target_len, 0);
                if (chains && target_len)
                    chain_path = scan_chain_path(next, path, target, target_len);
            } else if (is_section(line)) {
                ini_header(line, sec);
            } else {
                *part = winusb_active(line, sec, kind);
            }
            if (*part)
                strcpy(found, path);
            else if (chain_path && quote != QUOTE_OPEN) {
                if (chain_path < 0) {
                    strcpy(found, next);
                    r = -1;
                    break;
                }
                chains--;
                if (scan_config(next, kind, 0, part, found) < 0) {
                    r = -1;
                    break;
                }
            }
            if (c == EOF || c == 0x1A)
                break;
            n = long_line = chain_path = 0;
            quote = QUOTE_DONE;
        } else {
            if (n == SCAN_WIDTH) {
                line[n] = 0;
                *part = scan_long(line, kind);
                if (*part)
                    strcpy(found, path);
                if (!long_line && chains && !*part) {
                    target_len = 0;
                    cfg_usb_driver(line, &target, &target_len, 1);
                    if (target_len && target - line < SCAN_CHAIN_PREFIX) {
                        chain_path = scan_chain_path(next, path, target, target_len);
                        /* The first chunk can end in the target or at its closing quote. */
                        if (target[-1] == '"') {
                            if (!target[target_len])
                                quote = QUOTE_OPEN;
                            else if (target + target_len == line + n - 1)
                                quote = QUOTE_CLOSED;
                        }
                    }
                }
                if (!long_line && kind >= 0 && is_section(line))
                    ini_header(line, sec);
                memmove(line, line + n - SCAN_OVERLAP, SCAN_OVERLAP);
                n = SCAN_OVERLAP;
                long_line = 1;
            }
            if (quote == QUOTE_CLOSED) {
                if (c && !SP(c) && c != '/' && c != ';')
                    chain_path = 0;
                quote = QUOTE_DONE;
            } else if (quote == QUOTE_OPEN && c == '"') {
                quote = QUOTE_CLOSED;
            }
            line[n++] = c ? (char)c : ' ';
        }
    }
    fclose(f);
    return r;
}

int setup_scan(const char *path, int kind, const char **part, char *found)
{
    return scan_config(path, kind, kind < 0 ? SCAN_CHAINS : 0, part, found);
}

/* line index of key in [sec] (-1 missing, -2 value too long); value into val if supplied */
int ini_find(TEXT *t, const char *sec, const char *key, char *val)
{
    int h, e, j;
    const char *p;

    h = ini_sec(t, sec);
    if (h < 0)
        return -1;
    e = ini_end(t, h);
    for (j = h + 1; j < e; j++) {
        p = ini_value(t->l[j], key);
        if (!p)
            continue;
        if (strlen(p) >= VMAX)
            return -2;
        if (val) {
            strcpy(val, p);
            rtrim(val);
        }
        return j;
    }
    return -1;
}

/* 0, or -1 when the text has no room for the line (design record 0009, section 4.5) */
static int ini_set(TEXT *t, const char *sec, const char *key, const char *val)
{
    static char line[VMAX + 80];
    int h, e, j;

    sprintf(line, "%s=%s", key, val);
    j = ini_find(t, sec, key, NULL);
    if (j >= 0) {
        t_set(t, j, line);
        return 0;
    }
    h = ini_sec(t, sec);
    if (h < 0) {
        if (t->n + 3 > MAXL)
            return -1;
        /* none before the program group's request: Windows takes that section out again and
           would leave the line */
        if (t->n && *skipws(t->l[t->n - 1]) && stricmp(sec, GRPSEC))
            t_ins(t, t->n, "");
        sprintf(line, "[%s]", sec);
        t_ins(t, t->n, line);
        h = t->n - 1;
        sprintf(line, "%s=%s", key, val);
    }
    e = ini_end(t, h);
    while (e - 1 > h && !*skipws(t->l[e - 1]))
        e--;
    return t_ins(t, e, line);
}

static void ini_del(TEXT *t, const char *sec, const char *key)
{
    int j = ini_find(t, sec, key, NULL);
    if (j >= 0)
        t_del(t, j);
}

static void ini_del_sec(TEXT *t, const char *sec)
{
    int h = ini_sec(t, sec), e;
    if (h < 0)
        return;
    e = ini_end(t, h);
    while (e > h)
        t_del(t, --e);
    if (h > 0 && h == t->n && !*skipws(t->l[h - 1]))
        t_del(t, h - 1);
}


/* checksum of the whole text, to leave files alone that an edit did not change */
unsigned long t_sum(TEXT *t)
{
    unsigned long h = t->n;
    int i;
    const char *p;
    for (i = 0; i < t->n; i++) {
        for (p = t->l[i]; *p; p++) h = h * 31 + (unsigned char)*p;
        h = h * 31 + t->eol[i] + 1;
    }
    return h;
}
/* a WIN.INI program list (load=, run=): removes the entries whose file name (without
   extension) is 'name', then appends 'add'; 1 if changed. Every other entry is kept whole
   (WINUSB cut each at 127 characters) */
static int list_edit(char *val, const char *name, const char *add)
{
    static char out[VMAX + PMAX];
    char bn[PMAX], *dot;
    const char *p = val, *s;
    int n, k, m, changed = 0;

    out[0] = 0;
    for (;;) {
        while (*p && (SP(*p) || *p == ','))
            p++;
        if (!*p)
            break;
        s = p;
        while (*p && !SP(*p) && *p != ',')
            p++;
        n = p - s;
        /* the entry's file name: after its last \, / or : */
        for (k = n; k > 0 && s[k - 1] != '\\' && s[k - 1] != '/' && s[k - 1] != ':'; k--)
            ;
        m = n - k < PMAX ? n - k : PMAX - 1;
        memcpy(bn, s + k, m);
        bn[m] = 0;
        if ((dot = strchr(bn, '.')) != NULL)
            *dot = 0;
        if (!stricmp(bn, name)) {
            changed = 1;
            continue;
        }
        if (out[0])
            strcat(out, " ");
        strncat(out, s, n);
    }
    if (add) {
        if (out[0])
            strcat(out, " ");
        strcat(out, add);
        changed = 1;
    }
    if (strlen(out) >= VMAX)
        return 0;
    if (changed)
        strcpy(val, out);
    return changed;
}
/* ---------------------------------------------------------------- Windows 3.x */

/* the [drivers] keys RDCUSND.DRV takes and the [RdcUsb] keys that keep what stood on
   each for the uninstaller (design record 0035, sections 6 and 7) */
static const char *const sndkeys[] = { "wave", "midi", "aux", NULL };
static const char *const sndolds[] = { "RdcUsbOldWave", "RdcUsbOldMidi", "RdcUsbOldAux", NULL };
#define OLDSND "RdcUsbOldSound"
#define MADESND "RdcUsbMadeDrivers"     /* the section [drivers] is Setup's */
/* the numbered keys snd_beside added, which the removal takes out */
static const char *const sndadds[] = { "RdcUsbAddedWave", "RdcUsbAddedMidi", "RdcUsbAddedAux" };

/* the sound drivers' keys of SYSTEM.INI (design record 0035, sections 6 and 7): the
   [drivers] wave, midi and aux keys given to RDCUSND.DRV where 'w', [boot] sound.drv to
   RDCUBEEP.DRV where 'b', each with what it stood on kept for the uninstaller. Called by
   sys_install, and alone where the sound drivers are set up without the mouse driver */
int snd_install(TEXT *t, const char *snd)
{
    char cur[VMAX];
    int i;

    if (snd && strchr(snd, 'w')) {
        if (ini_sec(t, "drivers") < 0 && ini_set(t, OWNSEC, MADESND, "1"))
            return -1;
        for (i = 0; sndkeys[i]; i++) {
            if (ini_find(t, "drivers", sndkeys[i], cur) < 0)
                cur[0] = 0;
            if (names_file(cur, "WINSOUND.DRV")) {
                say("  [drivers] %s=%s is another program's and is kept\n", sndkeys[i], cur);
                continue;
            }
            if (stricmp(cur, SNDDRV) && ini_set(t, OWNSEC, sndolds[i], cur))
                return -1;
            if (ini_set(t, "drivers", sndkeys[i], SNDDRV))
                return -1;
            say("  [drivers] %s=" SNDDRV "\n", sndkeys[i]);
        }
    }
    if (snd && strchr(snd, 'b')) {
        if (ini_find(t, "boot", "sound.drv", cur) < 0)
            cur[0] = 0;
        if (names_file(cur, "WINBEEP.DRV")) {
            say("  [boot] sound.drv=%s is another program's and is kept\n", cur);
            return 0;
        }
        if (stricmp(cur, BEEPDRV) && ini_set(t, OWNSEC, OLDSND, cur))
            return -1;
        if (ini_set(t, "boot", "sound.drv", BEEPDRV))
            return -1;
        say("  [boot] sound.drv=" BEEPDRV "\n");
    }
    return 0;
}

int snd_beside(TEXT *t, const char *snd, int (*replace)(const char *file))
{
    char cur[VMAX], key[16];
    int i, n, at, free_key, ours;

    if (snd && strchr(snd, 'w')) {
        if (ini_sec(t, "drivers") < 0 && ini_set(t, OWNSEC, MADESND, "1"))
            return -1;
        for (i = 0; sndkeys[i]; i++) {
            /* the key itself and its numbered ones: one already ours, or the first free */
            ours = free_key = 0;
            for (n = 1; n <= 9 && !ours; n++) {
                sprintf(key, "%s%d", sndkeys[i], n);
                /* a key that is there, empty or too long to read too, is not taken: only -1 is absent */
                at = ini_find(t, "drivers", key, cur);
                if (at == -1) {
                    if (!free_key)
                        free_key = n;
                } else if (at >= 0 && !stricmp(cur, SNDDRV)) {
                    ours = 1;
                }
            }
            at = ini_find(t, "drivers", sndkeys[i], cur);
            if (at == -1)
                cur[0] = 0;
            if (ours || at == -2 || !stricmp(cur, SNDDRV))     /* too long to read: left alone */
                continue;
            if (!cur[0]) {
                if (ini_set(t, OWNSEC, sndolds[i], cur) || ini_set(t, "drivers", sndkeys[i], SNDDRV))
                    return -1;
                say("  [drivers] %s=" SNDDRV "\n", sndkeys[i]);
            } else if (!free_key) {
                say("  [drivers] %s=%s is another program's and is kept\n", sndkeys[i], cur);
            } else {
                sprintf(key, "%s%d", sndkeys[i], free_key);
                if (ini_set(t, OWNSEC, sndadds[i], key) || ini_set(t, "drivers", key, SNDDRV))
                    return -1;
                say("  [drivers] %s=" SNDDRV ", added beside %s\n", key, cur);
            }
        }
    }
    if (snd && strchr(snd, 'b')) {
        at = ini_find(t, "boot", "sound.drv", cur);
        if (at == -1)
            cur[0] = 0;
        if (at == -2 || !stricmp(cur, BEEPDRV))
            return 0;
        /* Windows 3.0 takes one sound driver: nobody's is replaced without a yes, and none
           named by a path, which the removal could not give back */
        if (cur[0] && (strpbrk(cur, "\\:") || names_file(cur, "WINBEEP.DRV") || !replace || !replace(cur))) {
            printf("  [boot] sound.drv=%s is kept: no USB sound there\n", cur);      /* said under /Q too */
            return 0;
        }
        if (ini_set(t, OWNSEC, OLDSND, cur) || ini_set(t, "boot", "sound.drv", BEEPDRV))
            return -1;
        say("  [boot] sound.drv=" BEEPDRV "\n");
    }
    return 0;
}

int snd_ours(TEXT *t)
{
    char cur[VMAX], key[16];
    int i, n;

    if (ini_find(t, "boot", "sound.drv", cur) >= 0 && !stricmp(cur, BEEPDRV))
        return 1;
    for (i = 0; sndkeys[i]; i++)
        for (n = 0; n <= 9; n++) {
            if (n)
                sprintf(key, "%s%d", sndkeys[i], n);
            else
                strcpy(key, sndkeys[i]);
            if (ini_find(t, "drivers", key, cur) >= 0 && !stricmp(cur, SNDDRV))
                return 1;
        }
    return 0;
}

#define COMMKEY "comm.drv"
#define OLDCOMM "RdcUsbOldComm"
#define OWNHELP "RdcUsbCommHelper"
#define DEFCOMM "COMM.DRV"

int (*comm_fullpath)(const char *path, char *out);

int comm_enhanced(const char *win, int (*has_file)(const char *dir, const char *name))
{
    return has_file(win, "SYSTEM\\WIN386.EXE") || has_file(win, "WIN386.EXE");
}

/* A repeated key or section makes the selection ambiguous. */
static int comm_key(TEXT *t, const char *sec, const char *key)
{
    int h = ini_sec(t, sec), i, line = -1;

    if (h < 0)
        return -1;
    if (ini_next(t, sec, h + 1) >= 0)
        return -2;
    for (i = h + 1; i < ini_end(t, h); i++) {
        if (!ini_value(t->l[i], key))
            continue;
        if (line >= 0)
            return -2;
        line = i;
    }
    return line;
}

/* Bare names use this Windows' SYSTEM directory. Drive-relative or
   root-relative paths depend on DOS state and cannot identify a selection. */
static int comm_resolve(const char *value, const char *win, char *full)
{
    char path[PMAX], system[PMAX];
    size_t i, n = strlen(value);

    if (!win || !n || n >= sizeof(path) || strpbrk(value, "*?\"<>|; \t"))
        return 0;
    if (base(value) == value) {
        if (!path_join(system, win, "SYSTEM") || !path_join(path, system, value))
            return 0;
    } else {
        if (n < 4 || !isalpha((unsigned char)value[0]) || value[1] != ':' ||
            (value[2] != '\\' && value[2] != '/') || strchr(value + 2, ':'))
            return 0;
        for (i = 0; i <= n; i++)
            path[i] = value[i] == '/' ? '\\' : value[i];
    }
    if (comm_fullpath)
        return comm_fullpath(path, full) == 0;
    strcpy(full, path);
    return 1;
}

static int comm_selects(const char *value, const char *win, const char *name)
{
    char path[PMAX], expected[PMAX];

    if (!stricmp(value, name))
        return 1;
    return comm_resolve(value, win, path) && comm_resolve(name, win, expected) &&
           !stricmp(path, expected);
}

/* '+' records a line. New records put its terminator code before the line.
   '-', '~' and '!' record an absent key, an absent key after an unterminated
   [boot] header, and an absent section, respectively. '!0' also records
   that setup added a separator after an unterminated sectionless preamble. */
static const char *comm_saved(TEXT *t)
{
    int i = comm_key(t, COMMSEC, OLDCOMM);
    const char *p = i < 0 ? NULL : ini_value(t->l[i], OLDCOMM);

    /* one too long for ini_del's value is not in the form Setup writes */
    if (p && strlen(p) < VMAX && ((*p == '+' && (ini_value(p + 1, COMMKEY) ||
                            (p[1] >= '0' && p[1] <= '3' && ini_value(p + 2, COMMKEY)))) ||
              !strcmp(p, "-") || !strcmp(p, "~") || !strcmp(p, "!") || !strcmp(p, "!0")))
        return p;
    return NULL;
}

/* A legacy record owns the driver only. */
static int comm_helper_owned(TEXT *t)
{
    int i = comm_key(t, COMMSEC, OWNHELP);

    if (i < 0)
        return i == -1 ? 0 : -1;
    return strcmp(ini_value(t->l[i], OWNHELP), "1") ? -1 : 1;
}

int comm_install(TEXT *t, const char *win, int destination_exists)
{
    char cur[VMAX], saved[VMAX];
    int line = comm_key(t, "boot", COMMKEY), h, first;
    const char *old = comm_saved(t);

    if (line >= 0 && ini_find(t, "boot", COMMKEY, cur) < 0)
        line = -2;
    if (line == -2 || (line >= 0 && !comm_selects(cur, win, DEFCOMM) &&
                      !(old && comm_selects(cur, win, COMMDRV)))) {
        warn("Windows' own " DEFCOMM " is not the selected communications driver; [boot] " COMMKEY
             " is left in %s", "SYSTEM.INI");
        return 0;
    }
    if (!old && (destination_exists || ini_sec(t, COMMSEC) >= 0)) {
        warn("an existing file or installation record prevents setup of %s", COMMDRV);
        return 0;
    }
    h = ini_sec(t, "boot");
    first = ini_end(t, -1);
    if (!old) {
        if (line >= 0) {
            if (strlen(t->l[line]) + 3 > sizeof(saved)) {
                warn("the [boot] " COMMKEY " line in %s is too long to save; left as it was",
                     "SYSTEM.INI");
                return COMM_PREP_REPORTED;
            }
            saved[0] = '+';
            saved[1] = (char)('0' + t->eol[line]);
            strcpy(saved + 2, t->l[line]);
        } else {
            if (h < 0)
                strcpy(saved, first && first == t->n && t->eol[first - 1] == EOL_NONE ? "!0" : "!");
            else
                strcpy(saved, t->eol[h] == EOL_NONE ? "~" : "-");
        }
        /* Keep the preamble outside the sections and leave the final section in place. */
        if (t_ins(t, first, "[" COMMSEC "]") || ini_set(t, COMMSEC, OLDCOMM, saved))
            return -1;
    }
    if (h < 0 && t_ins(t, first, "[boot]"))
        return -1;
    h = ini_sec(t, "boot");
    if (line < 0)
        return t_ins(t, h + 1, COMMKEY "=" COMMDRV) ? -1 : 1;
    if (ini_set(t, "boot", COMMKEY, COMMDRV))
        return -1;
    return 1;
}

int sys_install(TEXT *t, const char *snd)
{
    char cur[VMAX];

    if (ini_find(t, "boot", "mouse.drv", cur) < 0)
        cur[0] = 0;
    if (stricmp(cur, MOUSEDRV)) {
        /* remember the previous driver for the uninstaller */
        if (ini_set(t, OWNSEC, "RdcUsbOldMouse", cur))
            return -1;
        if (ini_find(t, "boot.description", "mouse.drv", cur) < 0)
            cur[0] = 0;
        if (ini_set(t, OWNSEC, "RdcUsbOldMouseDesc", cur))
            return -1;
    }
    if (ini_set(t, "boot", "mouse.drv", MOUSEDRV) ||
        ini_set(t, "boot.description", "mouse.drv", MOUSEDESC))
        return -1;
    say("  [boot] mouse.drv=" MOUSEDRV "\n");
    return snd_install(t, snd);
}

int win_install(TEXT *t, const char *wheel)
{
    char val[VMAX];
    int r = ini_find(t, "windows", "load", val);
    if (r == -2) {
        warn("the load= line in WIN.INI is too long; add %s to it yourself", wheel);
    } else {
        if (r < 0)
            val[0] = 0;
        if (list_edit(val, WHEELNAME, wheel)) {
            if (ini_set(t, "windows", "load", val))
                return -1;
            say("  [windows] load=%s\n", val);
        } else
            warn("the load= line in WIN.INI is too long; add %s to it yourself", wheel);
    }
    if (ini_find(t, WHEELSEC, "RdcUsbWheelLines", NULL) < 0 &&
        ini_set(t, WHEELSEC, "RdcUsbWheelLines", "3"))
        return -1;
    if (ini_find(t, WHEELSEC, "RdcUsbWheelInvert", NULL) < 0 &&
        ini_set(t, WHEELSEC, "RdcUsbWheelInvert", "0"))
        return -1;
    return 0;
}

int mouse_restored;
char mouse_old[VMAX];
int snd_restored, beep_restored, comm_restored;

int drv_named(const char *file)
{
    /* the driver loads its core image: kept where a line still names the driver. The platform's
       driver loads its own, and offers its Windows part, from its folder, for another product's
       module too */
    return un_ref(file) || (!stricmp(file, "RDCUCORE.BIN") && un_ref("RDCUDOS.SYS")) ||
           ((!stricmp(file, "PLATCORE.BIN") || !stricmp(file, "PLAT.386")) && un_ref("PLATDRV.SYS")) || ((drv_names & 1) && !stricmp(file, "RDCUMOUS.DRV")) || ((drv_names & 2) && !stricmp(file, "RDCUSND.DRV")) ||
           ((drv_names & 4) && !stricmp(file, "RDCUBEEP.DRV"));
}

/* 1 if [sec] is there and holds nothing but empty lines */
static int ini_empty(TEXT *t, const char *sec)
{
    int h = ini_sec(t, sec), e, j;
    if (h < 0)
        return 0;
    e = ini_end(t, h);
    for (j = h + 1; j < e; j++)
        if (*skipws(t->l[j]))
            return 0;
    return 1;
}

/* 1 for a file name of eight and three characters with no path, a base name of at least
   one character and no DOS device's name, as [boot] mouse.drv= names a driver of
   Windows' SYSTEM directory */
static int name_83(const char *s)
{
    static const char *const dev[] = {
        "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "LPT1", "LPT2", "LPT3",
        "CLOCK$", NULL
    };
    const char *dot = strchr(s, '.');
    char b[9];
    int i, n = strlen(s), nb = dot ? (int)(dot - s) : n;
    if (!nb || n > 12 || nb > 8 || (dot && (strlen(dot + 1) > 3 || strchr(dot + 1, '.'))))
        return 0;
    for (i = 0; i < n; i++)
        if (!isalnum((unsigned char)s[i]) && !strchr("._-$~!#%&@^'(){}", s[i]))
            return 0;
    /* a DOS device's name, with an extension or without, names the device, not a file */
    memcpy(b, s, nb);
    b[nb] = 0;
    for (i = 0; dev[i]; i++)
        if (!stricmp(b, dev[i]))
            return 0;
    return 1;
}

/* a character a DOS file name may hold */
static int fn_char(int c)
{
    return isalnum((unsigned char)c) || (c && strchr("_-$~!#%&@^(){}", c));
}

/* 1 where a name ends at q: before what no name holds, a closing bracket, or
   the full stop of a sentence. */
static int name_ends(const char *q)
{
    return *q == '.' ? !fn_char(q[1]) : !fn_char(*q) || *q == ')' || *q == '}';
}

/* 1 where the value v names the driver file f anywhere in it, read wide on purpose, since
   a value that may name the file keeps it: f's base name (RDCUSND) not inside a longer
   name, followed by the end of the name or by f's own extension (.DRV) and then the end
   of the name; whatever stands before it (a drive, folders, a quotation mark, a blank or
   another word) and after it (a quotation mark, arguments, a comment, brackets, a full stop); case not counted.
   So rdcusnd.drv, "rdcusnd.drv", C:\WINDOWS\SYSTEM\RDCUSND.DRV, 'c:/windows/system/rdcusnd'
   and RDCUSND each name RDCUSND.DRV, and RDCUSNDX.DRV and RDCUSND.VOL do not */
static int names_file(const char *v, const char *f)
{
    const char *dot = strchr(f, '.'), *q;
    size_t fb = dot ? (size_t)(dot - f) : strlen(f), fe = dot ? strlen(dot) : 0;

    for (q = v; *q; q++) {
        /* the end of a variable, %DIR%NAME, is no part of the name, nor is an opening bracket */
        if (strnicmp(q, f, fb) ||
            (q > v && fn_char(q[-1]) && q[-1] != '(' && q[-1] != '{' && q[-1] != '%'))
            continue;
        /* the manual's base name is the default folder's: only its whole name names it */
        if (name_ends(q + fb) && !(fe && !stricmp(dot, ".TXT")))
            return 1;
        if (fe && !strnicmp(q + fb, dot, fe) && name_ends(q + fb + fe))
            return 1;
    }
    return 0;
}

/* 1 if any line of the text, in any section and whatever its key, names the driver file
   f (names_file): a numbered alias the installer did not write, such as wave1=rdcusnd.drv
   or wave1=C:\WINDOWS\SYSTEM\RDCUSND.DRV, still names the driver, whose file is then not
   deleted (design record 0035, section 7) */
static int ini_names(TEXT *t, const char *f)
{
    const char *p, *eq;
    int j;

    for (j = 0; j < t->n; j++) {
        p = skipws(t->l[j]);
        if (*p == ';' || *p == '[')
            continue;
        eq = strchr(p, '=');
        if (eq && names_file(eq + 1, f))
            return 1;
    }
    return 0;
}

/* Look across sections and accept quotes, lists and arguments. A path
   that cannot be resolved still keeps the file if it could name the driver. */
static int comm_names(TEXT *t, const char *win, const char *target_win, const char *file)
{
    static const char sep[] = " \t\"',;=";
    char token[PMAX], path[PMAX], expected[PMAX];
    const char *p, *name, *q, *end;
    size_t n, len;
    size_t size = strlen(file);
    int i, known = comm_resolve(file, target_win, expected);

    for (i = 0; i < t->n; i++) {
        p = skipws(t->l[i]);
        /* A comment is read wide, as un_scan reads the files that are edited. */
        q = strchr(p, ';');
        if (q && names_file(q, file))
            return 1;
        if (*p == ';' || *p == '[' || !(p = strchr(p, '=')))
            continue;
        for (p++; *p; p += n) {
            p += strspn(p, sep);
            n = strcspn(p, sep);
            if (!n)
                break;
            if (n < sizeof(token)) {
                memcpy(token, p, n);
                token[n] = 0;
            }
            if (n < sizeof(token) && comm_resolve(token, win, path) && known) {
                if (!stricmp(path, expected) ||
                    (!strchr(base(path), '.') && strlen(path) + 4 == strlen(expected) &&
                     !strnicmp(path, expected, strlen(path))))
                    return 1;
            } else {
                end = p + n;
                name = p;
                for (q = p; q < end; q++)
                    if (*q == '\\' || *q == '/' || *q == ':')
                        name = q + 1;
                while (end > name && end[-1] == '.')
                    end--;
                len = end - name;
                if ((len == size || len == size - 4) && !strnicmp(name, file, len))
                    return 1;
            }
        }
    }
    return 0;
}

int comm_referenced(TEXT *t, const char *win, const char *target_win)
{
    return comm_names(t, win, target_win, COMMDRV) || comm_names(t, win, target_win, COMMHELP);
}

/* Leave adjoining lines alone when removing a section that setup added. */
static void comm_del_header(TEXT *t, const char *sec)
{
    int h = ini_sec(t, sec);
    if (h >= 0 && ini_end(t, h) == h + 1)
        t_del(t, h);
}

static void comm_remove(TEXT *t, const char *win)
{
    char cur[VMAX];
    const char *saved = comm_saved(t);
    int line = comm_key(t, "boot", COMMKEY), helper = comm_helper_owned(t);

    comm_restored = 0;
    if (saved && line != -2 && helper >= 0) {
        if (line >= 0 && ini_find(t, "boot", COMMKEY, cur) >= 0 && comm_selects(cur, win, COMMDRV)) {
            if (*saved == '+') {
                if (saved[1] >= '0' && saved[1] <= '3') {
                    t->eol[line] = (unsigned char)(saved[1] - '0');
                    saved++;
                }
                /* the saved line's driver, valid or Windows' own (record 0048, 10.3) */
                strncpy(cur, ini_value(saved + 1, COMMKEY), VMAX - 1);
                cur[VMAX - 1] = 0;
                cur[strcspn(cur, " \t;")] = 0;
                if (!sav_check(win, 'c', "boot", COMMKEY, cur, "comm.drv"))
                    t_set(t, line, COMMKEY "=comm.drv");
                else {
                    t_set(t, line, saved + 1);
                    printf("  Original [boot] " COMMKEY " line restored\n");
                }
            } else {
                t_del(t, line);
                if (*saved == '!')
                    comm_del_header(t, "boot");
                if (*saved == '~')
                    t->eol[ini_sec(t, "boot")] = EOL_NONE;
                printf("  [boot] " COMMKEY " line removed\n");
            }
        }
        if (!comm_referenced(t, win, win))
            comm_restored = (1 << COMM_DRIVER) | (helper << COMM_HELPER);
    }
}

/* Called only after removal of the owned files or confirmation of their absence. */
int comm_finish(TEXT *t, const char *win)
{
    const char *saved = comm_saved(t);
    int h, restore_eof, helper = comm_helper_owned(t);

    if (saved && helper >= 0 && comm_key(t, "boot", COMMKEY) != -2 && !comm_referenced(t, win, win)) {
        h = ini_sec(t, COMMSEC);
        restore_eof = !strcmp(saved, "!0") && h > 0 && h + 2 + helper == t->n &&
                      ini_end(t, -1) == h;
        ini_del(t, COMMSEC, OWNHELP);
        ini_del(t, COMMSEC, OLDCOMM);
        comm_del_header(t, COMMSEC);
        if (restore_eof)
            t->eol[h - 1] = EOL_NONE;
    }
    return 0;
}

/* A directory or an attribute-query error cannot confirm file absence. */
int comm_file_state(const char *path)
{
#ifdef __DOS__
    unsigned attr, rc;

    if (fault(ED_STAT))
        return -1;
    rc = _dos_getfileattr(SEEN(path), &attr);
    if (rc)
        return rc == 2 || rc == 3 ? 0 : -1;
    return attr & _A_SUBDIR ? -1 : 1;
#else
    struct stat st;

    if (fault(ED_STAT))
        return -1;
    if (stat(path, &st))
        return errno == ENOENT ? 0 : -1;
    return S_ISREG(st.st_mode) ? 1 : -1;
#endif
}

int comm_sources_ready(const char *const *src)
{
    static const char *const names[] = { COMMDRV, COMMHELP };
    int i, state;

    for (i = 0; i < COMM_FILES; i++) {
        state = comm_file_state(src[i]);
        if (state < 0) {
            printf("  Cannot look at %s\n", src[i]);
            return -1;
        }
        if (!state) {
            printf("  /COMM requires %s in the source package.\n", names[i]);
            return -1;
        }
    }
    return 0;
}

int comm_prepare(TEXT *t, const char *win, const char *const *src, const char *const *dst)
{
    const char *old = comm_saved(t);
    int r, state, helper = comm_helper_owned(t);

    if (comm_sources_ready(src))
        return COMM_PREP_REPORTED;
    if (helper < 0) {
        warn("an existing file or installation record prevents setup of %s", COMMHELP);
        return 0;
    }
    state = comm_file_state(dst[COMM_HELPER]);
    if (state < 0) {
        printf("  Cannot look at %s\n", dst[COMM_HELPER]);
        return COMM_PREP_REPORTED;
    }
    if (state && (!old || !helper)) {
        warn("an existing file or installation record prevents setup of %s", COMMHELP);
        return 0;
    }
    state = comm_file_state(dst[COMM_DRIVER]);
    if (state < 0) {
        printf("  Cannot look at %s\n", dst[COMM_DRIVER]);
        return COMM_PREP_REPORTED;
    }
    r = comm_install(t, win, state);
    if (r > 0 && !helper && ini_set(t, COMMSEC, OWNHELP, "1"))
        return -1;
    return r;
}

/* Record every staging name before any file is created. The original
   backup, when needed, joins the transaction before SYSTEM.INI. */
int comm_save(const char *jn, TEXT *t, const char *ini, int fresh,
              const char *const *src, const char *const *dst, int (*ok)(const char *path))
{
    struct un_stage_entry plan[COMM_FILES + 2];
    const char *paths[COMM_FILES + 2], *sources[COMM_FILES + 2];
    char stage[PMAX + 4], backup[PMAX + 4];
    int i, n = COMM_FILES, r = -1, have, take;
    FILE *f;

    (void)fresh;
    f_aside(backup, ini, "RDU");
    have = f_state(backup);
    if (have < 0 || f_state(jn))
        return -1;
    /* the original's mark before anything is staged (record 0048, section 10.3) */
    take = f_state(ini) == 1 ? st_original(jn, ini) : 0;
    if (take < 0)
        return -1;
    for (i = 0; i < COMM_FILES; i++) {
        paths[i] = dst[i];
        sources[i] = src[i];
    }
    if (take) {
        paths[n] = backup;
        sources[n++] = ini;
    }
    paths[n] = ini;
    sources[n++] = NULL;
    for (i = 0; i < n; i++) {
        if (!ok(paths[i]))
            return -1;
        strcpy(plan[i].path, paths[i]);
        if (sources[i]) {
            if (f_print(sources[i], &plan[i].size, &plan[i].crc))
                return -1;
        } else
            t_print(t, &plan[i].size, &plan[i].crc);
        if (f_state(sp_of(paths[i])) || f_state(rp_of(paths[i])))
            return -1;
    }
    if (stage_note(jn, "STG", plan, n, 3))
        return -1;
    /* Prepare the backup and edited text before copying the binaries.
       The journal orders publication independently of staging. */
    for (i = 0; i < n; i++) {
        int k = (i + COMM_FILES) % n;
        int bad;

        f_stage(stage, paths[k], "$$$");
        if (sources[k]) {
            bad = ed_copy(sources[k], stage);
            if (bad)
                printf("  Cannot copy %s to %s\n", sources[k], paths[k]);
        } else {
            f = f_create(stage);
            if (!f)
                break;
            bad = t_write(t, f);
            if (fclose(f))
                bad = 1;
        }
        if (bad || !f_match(stage, plan[k].size, plan[k].crc) || fault(ED_STEP))
            break;
    }
    if (i == n)
        r = replace_all(jn, n, paths, ed_attrs != NULL, TX_COMM);
    if (!r) {
        /* every staged file is swapped in and the journal confirmed gone, or replace_all says that
           recovery is pending: only the note is left */
        f_aside(stage, jn, "STG");
        if (f_gone(stage))
            r = COMM_CLEANUP_PENDING;
    } else if (!f_state(jn)) {
        un_own = 1;         /* the note is this run's: no earlier run to report */
        un_recover(jn, ok);
        un_own = 0;
    }
    if (!r && st_wrote(jn, ini))
        r = -1;
    if (!r)
        say("  %s updated (original: %s)\n", ini, backup);
    return r;
}

const char *comm_swap_notice(int result)
{
    if (result == COMM_ATTR_PENDING)
        return "  %s and communications file replacements are live; attribute recovery is pending. Run setup again.\n";
    if (result == COMM_CLEANUP_PENDING)
        return "  %s and communications file replacements are live; run setup again to finish recovery.\n";
    return "  Cannot replace %s; it is as it was\n";
}

/* This record survives recovery of the CONFIG.SYS transaction itself. */
#define PACKAGE_NOTE "RDCUPKG 1\n"


static int ini_record_matches(const char *note, const char *path);

static int ini_writable(const char *path)
{
    struct stat st;
    FILE *f;
    if (stat(path, &st) || !(st.st_mode & S_IWRITE))
        return 0;
    f = fopen(path, "r+b");
    return f && !fclose(f);
}

static int ini_stage(const char *path, TEXT *t, long size, unsigned long crc)
{
    FILE *f = f_create(path);
    int bad;
    if (!f)
        return -1;
    bad = fault(ED_WRITE) || (t ? t_write(t, f) :
                              fprintf(f, "RDCUINI 1 %ld %08lX\n", size, crc) < 0);
    if (fclose(f))
        bad = 1;
    if (bad)
        f_gone(path);
    return bad ? -1 : 0;
}

static int ini_fits(TEXT *t)
{
    unsigned long size = t->ctrl_z;
    unsigned len;
    int i;
    for (i = 0; i < t->n; i++) {
        len = strlen(t->l[i]);
        if (len > 255 + (i == 0 && !strncmp(t->l[i], "\357\273\277", 3) ? 3 : 0) ||
            (t->eol[i] == EOL_CR && i + 1 < t->n))
            return 0;
        size += len + strlen(t_ending(t, i));
    }
    return size <= 65536UL;
}

/* Stage only files we own, and leave their retirement to the replacement
   journal once publication starts. The boot edits share one commit. */
int ini_save_config(const char *jn, const char *path, TEXT *t, int had,
                    const char *cfg, TEXT *config, int fresh)
{
    char bak[PMAX + 4], note[PMAX + 4], cfgbak[PMAX + 4], stage[5][PMAX + 4];
    const char *paths[5];
    long size;
    unsigned long crc;
    int n = 0, state, cfg_had, take = 0, r;

    (void)fresh;
    /* the original's mark before anything is staged (record 0048, section 10.3) */
    if (config && f_state(cfg) == 1 && (take = st_original(jn, cfg)) < 0)
        return -1;
    if (t) {
        if (!ini_fits(t) || (had && !ini_writable(path)))
            return -1;
        f_stage(stage[n], path, "$$$");
        if (ini_stage(stage[n], t, 0, 0))
            return -1;
        paths[n++] = path;
        if (f_print(stage[0], &size, &crc))
            goto fail;
        if (had && f_match(path, size, crc)) {
            if (f_gone(stage[0]))
                goto fail;
            n = 0;
        } else {
            f_aside(bak, path, "RDU");
            state = f_state(bak);
            if (state < 0)
                goto fail;
            f_aside(note, path, "CRC");
            /* a file still as this package wrote it is no original: kept, it would be put
               back by the uninstall and left behind (record 0048, section 1.7) */
            if (had && !state && !ini_record_matches(note, path)) {
                f_stage(stage[n], bak, "$$$");
                if (!ed_copy || ed_copy(path, stage[n]))
                    goto fail;
                paths[n++] = bak;
            }
            f_stage(stage[n], note, "$$$");
            if (ini_stage(stage[n], NULL, size, crc))
                goto fail;
            paths[n++] = note;
        }
    }
    if (config) {
        cfg_had = f_state(cfg);
        f_aside(cfgbak, cfg, "RDU");
        state = f_state(cfgbak);
        if (cfg_had < 0 || state < 0)
            goto fail;
        if (cfg_had && take && !state) {
            f_stage(stage[n], cfgbak, "$$$");
            if (!ed_copy || ed_copy(cfg, stage[n]))
                goto fail;
            paths[n++] = cfgbak;
        }
        f_stage(stage[n], cfg, "$$$");
        if (ini_stage(stage[n], config, 0, 0))
            goto fail;
        paths[n++] = cfg;
    }
    r = n ? replace_all(jn, n, paths, ed_attrs != NULL, TX_GROUP) : 0;
    /* the written bytes after the edit, in a transaction of their own (section 10.3) */
    if (!r && config && st_wrote(jn, cfg))
        r = -1;
    return r;

fail:
    while (n)
        f_gone(stage[--n]);
    return -1;
}

int ini_save(const char *jn, const char *path, TEXT *t, int had)
{
    return ini_save_config(jn, path, t, had, NULL, NULL, 0);
}

static int ini_record_matches(const char *note, const char *path)
{
    char line[64], *size, *crc, *end;
    long n;
    unsigned long hash;
    FILE *f = fopen(note, "rb");
    int ok;

    if (!f)
        return 0;
    ok = fgets(line, sizeof(line), f) && getc(f) == EOF && !ferror(f);
    fclose(f);
    if (!ok || strncmp(line, "RDCUINI 1 ", 10))
        return 0;
    size = line + 10;
    crc = strchr(size, ' ');
    if (!crc || !(end = strchr(crc + 1, '\n')) || end[1])
        return 0;
    *crc++ = *end = 0;
    return !num_dec(size, &n, 0) && !num_hex(crc, &hash) && f_match(path, n, hash);
}

int ini_restore_pending(const char *path)
{
    char bak[PMAX + 4], note[PMAX + 4];
    int state = f_state(path), saved;

    f_aside(bak, path, "RDU");
    saved = f_state(bak);
    if (state < 0 || saved < 0)
        return -1;
    f_aside(note, path, "CRC");
    return state && saved && ini_record_matches(note, path);
}

/* whether ini_restore without keep deletes the file: it is as written, no original saved */
static int ini_restore_deletes(const char *path)
{
    char bak[PMAX + 4], note[PMAX + 4];

    f_aside(note, path, "CRC");
    f_aside(bak, path, "RDU");
    return f_state(path) > 0 && ini_record_matches(note, path) && !f_state(bak);
}

int ini_restore(const char *jn, const char *path, int keep)
{
    char bak[PMAX + 4], note[PMAX + 4], tmp[PMAX + 4];
    int state = f_state(path), saved;

    f_aside(note, path, "CRC");
    f_aside(bak, path, "RDU");
    if (state < 0)
        return -1;
    if (state && !ini_record_matches(note, path)) {
        printf("  %s kept: it does not match the install journal\n", path);
        return 0;
    }
    if (!state) {
        /* an uninstall stopped between the two removals leaves the note alone */
        if (!keep && f_state(bak) == 0 && f_state(note) == 1 && f_gone(note))
            return -1;
        return 0;
    }
    saved = f_state(bak);
    if (saved < 0)
        return -1;
    if (saved) {
        f_stage(tmp, path, "$$$");
        if (!ed_copy || ed_copy(bak, tmp))
            return -1;
        if (replace_all(jn, 1, &path, ed_attrs != NULL, TX_NORMAL))
            return -1;
        printf("  %s put back from %s\n", path, bak);
    } else if (!keep && f_gone(path))
        return -1;
    else if (keep)
        return 0;
    return (saved && f_gone(bak)) || f_gone(note) ? -1 : 0;
}

static int un_package_note(const char *jn, const char *ext, char *dir)
{
    char path[PMAX + 4], note[sizeof(PACKAGE_NOTE) + PMAX];
    size_t len, head = sizeof(PACKAGE_NOTE) - 1;
    FILE *f;
    int state, bad;

    dir[0] = 0;
    f_aside(path, jn, ext);
    state = f_state(path);
    if (state <= 0)
        return state;
    f = fopen(path, "rb");
    if (!f)
        return -1;
    len = fread(note, 1, sizeof(note), f);
    bad = ferror(f);
    fclose(f);
    if (bad || len <= head + 3 || len == sizeof(note) || note[len - 1] != '\n' ||
        memcmp(note, PACKAGE_NOTE, head))
        return -1;
    note[len - 1] = 0;
    if (strlen(note) != len - 1 || strpbrk(note + head, "\r\n\t") ||
        !dir_local(note + head, note + head))
        return -1;
    strcpy(dir, note + head);
    return 1;
}

int un_package_read(const char *jn, char *dir)
{
    char path[PMAX + 4], final[PMAX], kept[PMAX];
    int state, pending, finishing, keeping;

    f_aside(path, jn, "PK$");
    state = f_state(path);
    if (state < 0 || (state && f_keep(path)))
        return -1;
    pending = un_package_note(jn, "PKG", dir);
    finishing = un_package_note(jn, "FIN", final);
    keeping = un_package_note(jn, "KEP", kept);
    if (pending < 0 || finishing < 0 || keeping < 0 ||
        (pending && finishing && strcmp(dir, final)) ||
        (keeping && ((pending && strcmp(dir, kept)) || (finishing && strcmp(final, kept)))))
        return -1;
    if (keeping) {
        strcpy(dir, kept);
        return UN_PACKAGE_KEEP;
    }
    if (pending)
        return 1;
    if (!finishing)
        return 0;
    strcpy(dir, final);
    return UN_PACKAGE_FINAL;
}

static int un_package_save_note(const char *jn, const char *ext, const char *dir)
{
    char path[PMAX + 4], tmp[PMAX + 4], saved[PMAX];
    FILE *f;
    int state, bad;

    if (ed_hold)
        return 0;               /* no file goes in this run, and one cut short leaves all */
    state = un_package_note(jn, ext, saved);
    if (state)
        return state < 0 || strcmp(saved, dir) ? -1 : 0;
    f_aside(path, jn, ext);
    f_aside(tmp, jn, "PK$");
    f = f_create(tmp);
    if (!f)
        return -1;
    bad = fault(ED_WRITE) || fprintf(f, PACKAGE_NOTE "%s\n", dir) < 0;
    if (fclose(f))
        bad = 1;
    flush();
    if (bad || f_move(tmp, path)) {
        f_gone(tmp);
        return -1;
    }
    flush();
    return 0;
}

static int un_package_save(const char *jn, const char *dir)
{
    char saved[PMAX];
    int state = un_package_read(jn, saved);

    if (state)
        return state < 0 || strcmp(saved, dir) ? -1 : 0;
    return un_package_save_note(jn, "PKG", dir);
}

int un_package_finish(const char *jn, int keep)
{
    static const char *const ext[] = { "PKG", "FIN", "KEP" };
    char note[PMAX + 4];
    int i;

    if (ed_hold)
        return 0;
    /* The keep decision must survive until the deletion records are gone. */
    for (i = keep ? 0 : 1; i < (keep ? 3 : 2); i++) {
        f_aside(note, jn, ext[i]);
        if (f_gone(note))
            return -1;
        flush();
    }
    return 0;
}

int un_apply(const char *jn, const char *cfg, const char *dir, int keep, int defer_cfg,
             int (*edit)(void), int (*edit_cfg)(const char *),
             void (*remove_windows)(void), int (*cleanup)(void),
             int (*remove_pkg)(const char *), int (*remove_last)(const char *, int),
             int (*restore_ini)(const char *))
{
    char note[PMAX + 4];
    char saved[PMAX];
    int removed = 0, kept_before = 0;

    if (defer_cfg) {
        /* Drop the file plan, keeping the references from the full preview. */
        nun = 0;
        un_plan = 1;
        if (edit())
            return -2;
    }
    un_plan = 0;
    if (!defer_cfg && !keep && dir[0] && un_package_save(jn, dir))
        return -1;
    /* A /K decision is written before any cleanup, so a failed write leaves nothing done
       and a later run without /K cannot take the package it meant to keep. */
    if (keep && dir[0]) {
        if (un_package_read(jn, saved) == UN_PACKAGE_KEEP)
            kept_before = 1;
        if (un_package_save_note(jn, "KEP", dir))
            return -1;
    }
    if (un_begin(jn) || edit() || (!defer_cfg && edit_cfg(cfg)) || un_swap(jn)) {
        if (un_undo(jn))
            return -1;
        if (keep && dir[0] && !kept_before) {
            f_aside(note, jn, "KEP");
            if (f_gone(note))
                return -1;
            flush();
        }
        return -2;
    }
    remove_windows();
    if (cleanup())
        return -1;
    if (defer_cfg) {
        if (!keep && dir[0] && un_package_save(jn, dir))
            return -1;
        un_plan = 1;
        if (edit_cfg(cfg))
            return -1;
        un_plan = 0;
        if (un_begin(jn) || edit_cfg(cfg) || un_swap(jn)) {
            un_undo(jn);
            return -1;
        }
    }
    /* the state's list, once every installation's edits are made (record 0048, 10.1) */
    if (un_state && un_state())
        return -1;
    if (dir[0]) {
        if (keep) {
            if (restore_ini && restore_ini(dir))
                return -1;
            /* the note still leads the next run to the state while a file is left */
            return un_left ? -1 : un_package_finish(jn, 1);
        }
        removed = remove_pkg(dir);
        /* Keep the path durable across retirement of the pending record. */
        if (removed >= 0 && un_package_save_note(jn, "FIN", dir))
            return -1;
        f_aside(note, jn, "PKG");
        if (removed < 0 || f_gone(note))
            return -1;
        flush();
        if (remove_last(dir, removed))
            return -1;
        return un_package_finish(jn, 0);
    }
    return 0;
}

int comm_delete(const char *path)
{
    int state = comm_file_state(path), k;
    unsigned attr = 0;

    if (state <= 0)
        return state;
    if (ed_hold && (k = ed_hold->drop(path)) != 0)
        return k < 0 ? -1 : 0;
    if (ed_clear)
        attr = ed_clear(path);
    if (!fault(ED_REMOVE))
        remove(path);
    if (comm_file_state(path) != 0) {
        if (ed_restore)
            ed_restore(path, attr);
        return -1;
    }
    flush();
    return 0;
}

int comm_delete_files(const char *const *dst, int files)
{
    int i;

    for (i = 0; i < COMM_FILES; i++) {
        if ((files & (1 << i)) && comm_delete(dst[i])) {
            warn("cannot remove %s", dst[i]);
            return -1;
        }
    }
    return 0;
}

/* a saved value that is not valid (record 0048, section 10.3): said, and counted against a
   whole original; 1 where it is valid. With no state the host model of the edit alone */
static int sav_check(const char *win, int slot, const char *sec, const char *key, const char *v,
                     const char *instead)
{
    if (!st_cur || sav_valid(win, slot, v))
        return 1;
    sav_bad = 1;
    if (instead)
        printf("  [%s] %s=%s written: the saved %s is not valid\n", sec, key, instead, v);
    else
        printf("  [%s] %s= taken out: the saved %s is not valid\n", sec, key, v);
    return 0;
}

#define OWNBT "RdcUsbBtVxd"     /* the mark that the RDCUBTB.386 line is Setup's */
static void own_drop(TEXT *t, const char *keep);

/* 1 where the file of a device= value, a comment behind it left out, is file */
static int dev_is(const char *v, const char *file)
{
    size_t n = strcspn(v, ";"), k;

    while (n && SP(v[n - 1]))
        n--;
    for (k = n; k && v[k - 1] != '\\' && v[k - 1] != '/' && v[k - 1] != ':'; k--)
        ;
    return n - k == strlen(file) && !strnicmp(v + k, file, n - k);
}

/* the first [386Enh] device= line from line from that loads file, or -1 */
static int bt_dev(TEXT *t, int from, const char *file)
{
    int h = ini_sec(t, "386Enh"), e, j;
    const char *p;

    if (h < 0)
        return -1;
    e = ini_end(t, h);
    for (j = from > h ? from : h + 1; j < e; j++) {
        p = ini_value(t->l[j], "device");
        if (p && dev_is(p, file))
            return j;
    }
    return -1;
}

static int bt_stack(TEXT *t)
{
    return bt_dev(t, 0, "BTWUSB.386") >= 0 || bt_dev(t, 0, "BTWPORT.386") >= 0;
}

int bt_named(TEXT *t)
{
    return bt_dev(t, 0, BTVXD) >= 0 || ini_find(t, OWNSEC, OWNBT, NULL) >= 0;
}

static void bt_lines_out(TEXT *t)
{
    int j;

    while ((j = bt_dev(t, 0, BTVXD)) >= 0)
        t_del(t, j);
    ini_del(t, OWNSEC, OWNBT);
    if (ini_sec(t, OWNSEC) >= 0 && ini_empty(t, OWNSEC))
        ini_del_sec(t, OWNSEC);
}

int bt_install(TEXT *t, const char *vxd)
{
    static char line[VMAX + 80];
    int h, e, j;
    const char *p;

    if (bt_dev(t, 0, "USBWIN.386") >= 0) {
        warn("SYSTEM.INI loads %s: Bridge to Bluetooth App is not set up there", "USBWIN.386");
        bt_lines_out(t);
        return 0;
    }
    if (strlen(vxd) >= VMAX)
        return -1;
    j = bt_dev(t, 0, BTVXD);
    p = j < 0 ? NULL : ini_value(t->l[j], "device");
    if (!p || stricmp(p, vxd) || bt_dev(t, j + 1, BTVXD) >= 0) {
        while ((j = bt_dev(t, 0, BTVXD)) >= 0)
            t_del(t, j);
        h = ini_sec(t, "386Enh");
        if (h < 0) {
            if (ini_set(t, "386Enh", "device", vxd))
                return -1;
        } else {
            e = ini_end(t, h);
            while (e - 1 > h && !*skipws(t->l[e - 1]))
                e--;
            sprintf(line, "device=%s", vxd);
            if (t_ins(t, e, line))
                return -1;
        }
        say("  [386Enh] device=%s\n", vxd);
    }
    return ini_set(t, OWNSEC, OWNBT, BTVXD);
}

int bt_remove(TEXT *t, const char *win)
{
    if (!bt_named(t))
        return 0;
    if (bt_dev(t, 0, BTVXD) >= 0 && bt_stack(t)) {
        warn("SYSTEM.INI in %s still loads a Bluetooth stack, which needs " BTVXD ": its line "
             "is kept. Remove the stack first", win);
        return 0;
    }
    bt_lines_out(t);
    return 0;
}

static int snd_unset(TEXT *t, const char *win)
{
    char cur[VMAX], old[VMAX];
    int i, n, taken = 0;

    /* the sound drivers (design record 0035, sections 6 and 7): what [RdcUsb] keeps is
       put back, and a key that stood on none is taken out again */
    for (i = 0; sndkeys[i]; i++) {
        if (ini_find(t, "drivers", sndkeys[i], cur) < 0 || stricmp(cur, SNDDRV))
            continue;
        if (ini_find(t, OWNSEC, sndolds[i], old) >= 0 && old[0] &&
            sav_check(win, 'd', "drivers", sndkeys[i], old, NULL)) {
            if (ini_set(t, "drivers", sndkeys[i], old))
                return -1;
            printf("  [drivers] %s=%s\n", sndkeys[i], old);
        } else {
            ini_del(t, "drivers", sndkeys[i]);
            taken = 1;
            printf("  [drivers] %s= taken out\n", sndkeys[i]);
        }
    }
    for (i = 0; sndkeys[i]; i++) {
        /* only a numbered key of this kind, and only while it still names the driver */
        n = strlen(sndkeys[i]);
        if (ini_find(t, OWNSEC, sndadds[i], old) < 0 || strnicmp(old, sndkeys[i], n) ||
            old[n] < '1' || old[n] > '9' || old[n + 1] ||
            ini_find(t, "drivers", old, cur) < 0 || stricmp(cur, SNDDRV))
            continue;
        ini_del(t, "drivers", old);
        taken = 1;
        printf("  [drivers] %s= taken out\n", old);
    }
    snd_restored = !ini_names(t, SNDDRV);
    /* the section the installer made for the three keys, where none was */
    if (taken && ini_find(t, OWNSEC, MADESND, old) >= 0 && ini_empty(t, "drivers"))
        ini_del_sec(t, "drivers");
    if (ini_find(t, "boot", "sound.drv", cur) >= 0 && !stricmp(cur, BEEPDRV)) {
        if (ini_find(t, OWNSEC, OLDSND, old) >= 0 && old[0]) {
            if (!sav_check(win, 's', "boot", "sound.drv", old, "sound.drv"))
                strcpy(old, "sound.drv");
            if (ini_set(t, "boot", "sound.drv", old))
                return -1;
            printf("  [boot] sound.drv=%s\n", old);
        } else {
            ini_del(t, "boot", "sound.drv");
            printf("  [boot] sound.drv= taken out\n");
        }
    }
    beep_restored = !ini_names(t, BEEPDRV);
    return 0;
}

int snd_off(TEXT *t, const char *win)
{
    int i;

    if (snd_unset(t, win))
        return -1;
    for (i = 0; sndkeys[i]; i++) {
        ini_del(t, OWNSEC, sndolds[i]);
        ini_del(t, OWNSEC, sndadds[i]);
    }
    ini_del(t, OWNSEC, OLDSND);
    ini_del(t, OWNSEC, MADESND);
    if (ini_sec(t, OWNSEC) >= 0 && ini_empty(t, OWNSEC))
        ini_del_sec(t, OWNSEC);
    return 0;
}

int sys_remove(TEXT *t, const char *win)
{
    char cur[VMAX], desc[VMAX], old[VMAX];
    int ours;

    mouse_restored = 0;
    mouse_old[0] = 0;
    if (ini_find(t, "boot", "mouse.drv", cur) >= 0 && !stricmp(cur, MOUSEDRV)) {
        if (ini_find(t, OWNSEC, "RdcUsbOldMouse", mouse_old) < 0)
            strcpy(mouse_old, DEFMOUSE);
        if (ini_find(t, OWNSEC, "RdcUsbOldMouseDesc", desc) < 0)
            strcpy(desc, DEFDESC);
        if (mouse_old[0] && !name_83(mouse_old)) {
            /* what [RdcUsb] keeps is not a driver's file name: Windows' own put back */
            warn("[RdcUsb] names no mouse driver's file; %s put back", DEFMOUSE);
            strcpy(mouse_old, DEFMOUSE);
            strcpy(desc, DEFDESC);
        }
        if (mouse_old[0] && !sav_check(win, 'm', "boot", "mouse.drv", mouse_old, DEFMOUSE)) {
            strcpy(mouse_old, DEFMOUSE);
            strcpy(desc, DEFDESC);
        }
        if (mouse_old[0]) {
            if (ini_set(t, "boot", "mouse.drv", mouse_old))
                return -1;
            printf("  [boot] mouse.drv=%s\n", mouse_old);
        } else
            ini_del(t, "boot", "mouse.drv");
        /* [boot.description] only while it still holds this package's description */
        ours = ini_find(t, "boot.description", "mouse.drv", cur);
        if (st_cur && (ours < 0 || stricmp(cur, MOUSEDESC))) {
            if (ours >= 0)
                printf("  [boot.description] mouse.drv is left: it was changed since\n");
        } else if (desc[0]) {
            if (ini_set(t, "boot.description", "mouse.drv", desc))
                return -1;
        } else {
            /* the section sys_install made, where there was none */
            ini_del(t, "boot.description", "mouse.drv");
            if (ini_empty(t, "boot.description"))
                ini_del_sec(t, "boot.description");
        }
    } else if (ini_find(t, "boot.description", "mouse.drv", desc) >= 0 && !stricmp(desc, MOUSEDESC)) {
        /* another driver chosen by its [boot] line alone: this package's description goes, for the
           saved one where the driver is the saved one again */
        if (ini_find(t, "boot", "mouse.drv", cur) >= 0 && ini_find(t, OWNSEC, "RdcUsbOldMouse", old) >= 0 &&
            !stricmp(cur, old) && ini_find(t, OWNSEC, "RdcUsbOldMouseDesc", desc) >= 0 && desc[0]) {
            if (ini_set(t, "boot.description", "mouse.drv", desc))
                return -1;
            printf("  [boot.description] mouse.drv=%s\n", desc);
        } else {
            ini_del(t, "boot.description", "mouse.drv");
            if (ini_empty(t, "boot.description"))
                ini_del_sec(t, "boot.description");
            printf("  [boot.description] mouse.drv= taken out\n");
        }
    }
    if (ini_find(t, "boot", "mouse.drv", cur) < 0 || stricmp(cur, MOUSEDRV))
        mouse_restored = 1;
    /* a file another line still names is kept */
    if (ini_names(t, MOUSEDRV))
        mouse_restored = 0;
    if (snd_unset(t, win))
        return -1;
    drv_names |= (mouse_restored ? 0 : 1) | (snd_restored ? 0 : 2) | (beep_restored ? 0 : 4);
    comm_remove(t, win);
    if (bt_remove(t, win))
        return -1;
    /* a line bt_remove had to keep stays marked, so that a later removal takes it: the
       section then keeps the mark alone, and the file does not grow */
    own_drop(t, ini_find(t, OWNSEC, OWNBT, NULL) >= 0 ? OWNBT : NULL);
    return 0;
}

/* The keys Setup keeps in SYSTEM.INI's [RdcUsb] go, but keep (NULL none): a key or a comment of
   the user's stays, and the heading with it */
static void own_drop(TEXT *t, const char *keep)
{
    static const char *const ours[] = {
        "RdcUsbOldMouse", "RdcUsbOldMouseDesc", OLDSND, MADESND, "RdcUsbOldWave", "RdcUsbOldMidi",
        "RdcUsbOldAux", "RdcUsbAddedWave", "RdcUsbAddedMidi", "RdcUsbAddedAux", OWNBT, NULL
    };
    int h = ini_sec(t, OWNSEC), j, k;

    if (h < 0)
        return;
    for (j = ini_end(t, h) - 1; j > h; j--)
        for (k = 0; ours[k]; k++)
            if ((!keep || stricmp(ours[k], keep)) && ini_value(t->l[j], ours[k])) {
                t_del(t, j);
                break;
            }
    if (!keep && ini_empty(t, OWNSEC))
        ini_del_sec(t, OWNSEC);
}

/* The empty keys left of Setup's own: load= where this edit took the wheel helper out of it
   (load 1), and run=, which the group helper can leave empty after its request is gone. Each
   only where the original had none. */
static void win_remove_empty(TEXT *t, TEXT *orig, int load)
{
    static const char *const keys[] = { "load", "run" };
    const char *value;
    int h = ini_sec(t, "windows"), i, line, end;

    if (h < 0)
        return;
    end = ini_end(t, h);
    for (i = load ? 0 : 1; i < 2; i++) {
        if (ini_find(orig, "windows", keys[i], NULL) != -1)
            continue;
        for (line = h + 1; line < end;) {
            value = ini_value(t->l[line], keys[i]);
            if (value && !*value) {
                t_del(t, line);
                end--;
            } else
                line++;
        }
    }
    if (ini_sec(orig, "windows") < 0 && ini_empty(t, "windows"))
        ini_del_sec(t, "windows");
}

static int win_took_load;               /* win_remove took the wheel helper out of load= */

int win_remove(TEXT *t, const char *unused)
{
    char val[VMAX];
    (void)unused;
    win_took_load = 0;
    if (ini_find(t, "windows", "load", val) >= 0 && list_edit(val, WHEELNAME, NULL)) {
        if (ini_set(t, "windows", "load", val))
            return -1;
        win_took_load = 1;
        say("  [windows] load=%s\n", val);
    }
    ini_del_sec(t, WHEELSEC);
    /* the program group's request, where Windows has not been started since (section 4.11) */
    if (ini_find(t, "windows", "run", val) >= 0 && list_edit(val, GRPBASE, NULL)) {
        if (ini_set(t, "windows", "run", val))
            return -1;
        say("  [windows] run=%s\n", val);
    }
    ini_del_sec(t, GRPSEC);
    return 0;
}

void (*ed_win_lines)(TEXT *t, const char *win);

int ini_unedit(TEXT *t, const char *path, int (*fn)(TEXT *, const char *), const char *arg)
{
    int r;

    sav_bad = 0;
    r = fn(t, arg);

    if (r == 0 && fn == win_remove && arg && ed_win_lines)
        ed_win_lines(t, arg);
    if (r == 0 && fn == win_remove) {
        char bak[PMAX + 4];
        TEXT *orig = t_new();

        f_aside(bak, path, "RDU");
        if (t_load(orig, bak) == 0)
            win_remove_empty(t, orig, win_took_load);
        t_free(orig);
    }
    return r;
}

/* IOS.INI's [SafeList] (design record 0009, section 4.2): the driver's file name there, so
   that Windows 95's I/O supervisor does not take RDCUDOS.SYS, which hooks INT 13h and is a
   block device driver, for an unsafe real-mode driver, run every drive in MS-DOS
   compatibility mode and say so in its "Performance Warning" at the desktop. Written new
   here as WINUSB 1.4-pre's ios_install and ios_remove (its src/tools/winsetup.c, sha256
   5142f5350298ef278b8cec40f81f4c6489b04e37fd897794334097da791d1d57) write winusb.sys there:
   one line first in the section, the section first in the file where there is none, and
   the uninstaller takes out that line only. */
static int safe_line(const char *ln)
{
    const char *p = skipws(ln);
    size_t n = strlen(SYSFILE);
    return !strnicmp(p, SYSFILE, n) && (!p[n] || SP(p[n]) || p[n] == ';');
}

int ios_has(TEXT *t)
{
    int h = ini_sec(t, IOSSEC), i;
    if (h < 0)
        return 0;
    for (i = h + 1; i < t->n && !is_section(t->l[i]); i++)
        if (safe_line(t->l[i]))
            return 1;
    return 0;
}

int ios_install(TEXT *t, const char *unused)
{
    int h = ini_sec(t, IOSSEC);
    (void)unused;
    if (ios_has(t))
        return 0;
    if (h < 0) {
        if (t->n + 2 > MAXL || t_ins(t, 0, "[" IOSSEC "]"))
            return -1;
        h = 0;
    }
    if (t_ins(t, h + 1, IOSLINE))
        return -1;
    say("  [" IOSSEC "] " SYSFILE "\n");
    return 0;
}

int ios_remove(TEXT *t, const char *unused)
{
    int h = ini_sec(t, IOSSEC), i;
    (void)unused;
    if (h < 0)
        return 0;
    for (i = h + 1; i < t->n && !is_section(t->l[i]); )
        if (safe_line(t->l[i])) {
            t_del(t, i);
            printf("  [" IOSSEC "] " SYSFILE " taken out\n");
        } else
            i++;
    return 0;
}

/* ---------------------------------------------------------------- the program group
   RDCUINS cannot talk to Program Manager from DOS: the group's items are written into
   WIN.INI [RdcUsbGroup] and RDCUGRP.EXE, started once through run=, makes the group over
   DDE (design record 0009, section 4.11). The uninstaller takes the group out of
   PROGMAN.INI itself and deletes its file. */

int grp_install(TEXT *t, const char *spec)
{
    char val[VMAX];
    const char *exe = spec + strlen(spec) + 1;
    int r;
    if (ini_set(t, GRPSEC, GRPKEY, spec))
        return -1;
    ini_del(t, GRPSEC, GRPSTARTS);      /* a new request has its starts again */
    r = ini_find(t, "windows", "run", val);
    if (r == -2) {
        warn("the run= line in WIN.INI is too long; add %s to it yourself", exe);
        return 0;
    }
    if (r < 0)
        val[0] = 0;
    if (!list_edit(val, GRPBASE, exe)) {
        warn("the run= line in WIN.INI is too long; add %s to it yourself", exe);
        return 0;
    }
    if (ini_set(t, "windows", "run", val))
        return -1;
    say("  [windows] run=%s\n", val);
    return 0;
}

/* [Groups] Group<i> of PROGMAN.INI: its key and value, 0, or -1 where there is none */
int grp_key(TEXT *t, int i, char *key, char *val)
{
    sprintf(key, "Group%d", i);
    return ini_find(t, "Groups", key, val) >= 0 ? 0 : -1;
}

/* key is "Group<n>": its line taken out, and n out of [Settings] Order */
/* one [Groups] key, and its number in [Settings] Order */
static int pm_remove_key(TEXT *t, const char *key)
{
    char order[VMAX], out[VMAX + 1];
    const char *num = key + 5, *p, *s;
    int n, cut = 0;
    ini_del(t, "Groups", key);
    if (ini_find(t, "Settings", "Order", order) < 0)
        return 0;
    out[0] = 0;
    for (p = order;;) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        s = p;
        while (*p && *p != ' ')
            p++;
        n = p - s;
        if (n == (int)strlen(num) && !memcmp(s, num, n)) {
            cut = 1;
            continue;
        }
        strcat(out, " ");
        strncat(out, s, n);
    }
    if (!cut)
        return 0;
    /* Program Manager writes Order with a blank before each number, as kept here */
    return ini_set(t, "Settings", "Order", out);
}

char (*pm_files)[PMAX];
int pm_nfiles;

#define SLASH(c) ((c) == '\\' || (c) == '/')

int pm_file(const char *win, const char *val, char *file)
{
    char full[PMAX];
    size_t n = strlen(val);

    if (SLASH(val[0])) {
        /* from the root of Windows' own drive; a name that starts with two is a network's */
        int drive = !SLASH(val[1]) && win[0] && win[1] == ':';

        if (n + 2 >= PMAX)
            return 0;
        if (drive) {
            file[0] = win[0];
            file[1] = ':';
        }
        strcpy(file + (drive ? 2 : 0), val);
        return 1;
    }
    if (!strchr(val, ':'))
        return path_join(file, win, val);
    if (n >= PMAX)
        return 0;
    strcpy(file, val);
    /* a drive with no folder from its root: from the drive's current one, as DOS takes it */
    if (val[1] == ':' && !SLASH(val[2]) && comm_fullpath && !comm_fullpath(val, full))
        strcpy(file, full);
    return 1;
}

/* 1 where a [Groups] value names file, by any path DOS takes for it */
static int pm_names(const char *win, const char *val, const char *file)
{
    char named[PMAX], a[PMAX], b[PMAX];

    if (!pm_file(win, val, named))
        return 0;
    if (!stricmp(named, file))
        return 1;
    return comm_fullpath && !comm_fullpath(named, a) && !comm_fullpath(file, b) && !stricmp(a, b);
}

int pm_in_win(const char *win, const char *file)
{
    char a[PMAX], b[PMAX];
    size_t n;

    if (!comm_fullpath || comm_fullpath(win, a) || comm_fullpath(file, b)) {
        strcpy(a, win);
        strcpy(b, file);
    }
    n = strlen(a);
    if (n && SLASH(a[n - 1]))
        n--;
    return !strnicmp(a, b, n) && SLASH(b[n]) && !strpbrk(b + n + 1, "\\/");
}

int pm_remove(TEXT *t, const char *win)
{
    char val[VMAX], k[16];
    int i, n;

    for (i = 1; i < 100; i++) {
        if (grp_key(t, i, k, val))
            continue;
        for (n = 0; n < pm_nfiles && !(pm_files[n][0] && pm_names(win, val, pm_files[n])); n++)
            ;
        if (n < pm_nfiles && pm_remove_key(t, k))
            return -1;
    }
    return 0;
}

int pm_entry(const char *win, const char *file, char *key)
{
    char path[PMAX], val[VMAX];
    TEXT *t = t_new();
    int k, found = path_join(path, win, "PROGMAN.INI") ? t_load(t, path) : -1;

    if (found > 0)
        found = 0;
    else if (!found)
        for (k = 1; k < 100 && !found; k++)
            found = !grp_key(t, k, key, val) && pm_names(win, val, file);
    t_free(t);
    return found;
}

int grp_named_by(const char *win, const char *file, int was)
{
    char key[16];
    int r = pm_entry(win, file, key);

    return r ? r : was;
}

/* 1 where a group item's command fits Program Manager's [AddItem()] and RDCUGRP's request:
   under 128 characters, and none of the characters [AddItem()] parts its arguments by
   (, ( ) [ ] ") or the request parts its items and their fields by (; |) */
int grp_cmd_ok(const char *command)
{
    return strlen(command) < 128 && !strpbrk(command, ",()[]\";|");
}

static int grp_read(void *ctx, unsigned at, void *b, unsigned n)
{
    return fseek(ctx, (long)at, SEEK_SET) || fread(b, 1, n, ctx) != n ? -1 : 0;
}

int grp_made(const char *file)
{
    FILE *f = fopen(file, "rb");
    int r;

    if (!f)
        return 0;
    r = grpf_kind(grp_read, f, GRPNAME) == GRPF_OURS;
    fclose(f);
    return r;
}

/* a group file: "PMCC", then at 22 the offset of the group's name, ended by a NUL */
int grp_named(const unsigned char *b, unsigned n, const char *name)
{
    unsigned at, k;
    if (n < 34 || memcmp(b, "PMCC", 4))
        return 0;
    at = b[22] | (b[23] << 8);
    if (at < 34)
        return 0;
    for (k = at; k < n && b[k]; k++)
        ;
    if (k >= n || k - at != strlen(name))
        return 0;
    return !memicmp(b + at, name, k - at);
}

/* ---------------------------------------------------------------- Setup's state
   (design record 0048, sections 10.1 and 10.3) */

/* the 16-bit build's code from here on in a segment of its own: one segment holds 64 KB */
#if defined(__WATCOMC__) && defined(__I86__)
#pragma code_seg("rdcust_TEXT", "CODE")
#endif

int (*un_state)(void);

static const char *const st_secs[STS_N] = {
    ST_SETUP, "RdcUsbWritten", "RdcUsbOriginals", "RdcUsbGroupFiles", "RdcUsbTries"
};

int st_vparse(const char *s, unsigned long *v)
{
    unsigned long x;
    int i, d;

    for (i = 0; i < 4; i++) {
        if (!isdigit((unsigned char)*s) || (s[0] == '0' && isdigit((unsigned char)s[1])))
            return -1;
        for (x = 0, d = 0; isdigit((unsigned char)*s); s++, d++) {
            if (d == 10 || x > (0xFFFFFFFFUL - (unsigned long)(*s - '0')) / 10)
                return -1;
            x = x * 10 + (unsigned long)(*s - '0');
        }
        v[i] = x;
        if (i < 3 && *s++ != '.')
            return -1;
    }
    return *s ? -1 : 0;
}

int st_vcmp(const unsigned long *a, const unsigned long *b)
{
    int i;

    for (i = 0; i < 4; i++)
        if (a[i] != b[i])
            return a[i] < b[i] ? -1 : 1;
    return 0;
}

void st_vtext(char *out, const unsigned long *v)
{
    sprintf(out, "%lu.%lu.%lu.%lu", v[0], v[1], v[2], v[3]);
}

int st_path_ok(const char *p)
{
    size_t n = strlen(p), i;

    if (n < 3 || n >= PMAX || !isalpha((unsigned char)p[0]) || p[1] != ':' ||
        (p[2] != '\\' && p[2] != '/'))
        return 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)p[i] < 32 || p[i] == 127 || p[i] == '=')
            return 0;
    return !SP(p[n - 1]);
}

STATE *st_new(void)
{
    STATE *s = calloc(1, sizeof(STATE));
    if (!s) {
        printf("Out of memory.\n");
        exit(3);
    }
    return s;
}

void st_free(STATE *s)
{
    free(s);
}

/* a Windows key's number, 1 to ST_MAXWIN with no leading zero, or 0 */
static int st_win_key(const char *key, size_t n)
{
    size_t k = sizeof(ST_WIN) - 1;
    int v = 0;

    if (n <= k || strncmp(key, ST_WIN, k) || key[k] == '0' || n - k > 2)
        return 0;
    for (; k < n; k++) {
        if (!isdigit((unsigned char)key[k]))
            return 0;
        v = v * 10 + (key[k] - '0');
    }
    return v <= ST_MAXWIN ? v : 0;
}

int st_sizecrc(const char *v, long *size, unsigned long *crc)
{
    unsigned long n = 0, c = 0;
    int d = 0;

    if (!isdigit((unsigned char)*v) || (v[0] == '0' && v[1] != ' '))
        return -1;
    for (; isdigit((unsigned char)*v); v++) {
        if (++d > 9)
            return -1;
        n = n * 10 + (unsigned long)(*v - '0');
    }
    if (*v++ != ' ')
        return -1;
    for (d = 0; d < 8; d++, v++) {
        if (!isdigit((unsigned char)*v) && (*v < 'A' || *v > 'F'))
            return -1;
        c = c << 4 | (unsigned long)(isdigit((unsigned char)*v) ? *v - '0' : *v - 'A' + 10);
    }
    if (*v)
        return -1;
    *size = (long)n;
    *crc = c;
    return 0;
}

/* a value as its section holds it (section 10.1): [RdcUsbWritten] "size crc",
   [RdcUsbOriginals] taken or kept, [RdcUsbGroupFiles] done or "path size crc" */
static int st_val_ok(int sec, const char *v)
{
    char p[PMAX];
    const char *sp;
    long size;
    unsigned long crc;

    if (sec == STS_WRITTEN)
        return !st_sizecrc(v, &size, &crc);
    if (sec == STS_ORIGINALS)
        return !strcmp(v, "taken") || !strcmp(v, "kept");
    if (sec == STS_TRIES)
        return *v >= '1' && *v <= '9' && strspn(v, "0123456789") == strlen(v) && strlen(v) <= 4;
    if (!strcmp(v, "done"))
        return 1;
    sp = strchr(v, ' ');
    if (!sp || (size_t)(sp - v) >= PMAX)
        return 0;
    memcpy(p, v, (size_t)(sp - v));
    p[sp - v] = 0;
    return st_path_ok(p) && !st_sizecrc(sp + 1, &size, &crc);
}

int st_read(const char *path, STATE *s)
{
    TEXT *t = t_new();
    char got[ST_MAXWIN];
    const char *ln, *eq, *v;
    size_t kn;
    int r, i, k, w, sec = -1, seen = 0, have_ver = 0, nwin = 0;

    s->nwin = s->n = 0;
    memset(s->ver, 0, sizeof(s->ver));
    memset(got, 0, sizeof(got));
    r = text_load(t, path, LOAD_STRICT);
    if (r) {
        t_free(t);
        return r == 1 ? 1 : r == INI_NOT_TEXT ? ST_DAMAGED : -1;
    }
    for (i = 0; i < t->n; i++) {
        ln = t->l[i];
        if (!*ln || *ln == ';')
            continue;
        if (*ln == '[') {
            for (k = 0; k < STS_N; k++)
                if (strlen(ln) == strlen(st_secs[k]) + 2 && !strncmp(ln + 1, st_secs[k], strlen(st_secs[k])) &&
                    ln[strlen(ln) - 1] == ']')
                    break;
            if (k == STS_N || (seen >> k) & 1)
                goto damaged;
            seen |= 1 << k;
            sec = k;
            continue;
        }
        eq = strchr(ln, '=');
        if (sec < 0 || !eq || eq == ln || !eq[1] || SP(ln[0]) || SP(eq[-1]) || SP(eq[1]) ||
            SP(ln[strlen(ln) - 1]))
            goto damaged;
        kn = (size_t)(eq - ln);
        v = eq + 1;
        if (sec == STS_SETUP) {
            if (kn == sizeof(ST_VER) - 1 && !strncmp(ln, ST_VER, kn)) {
                if (have_ver || st_vparse(v, s->ver))
                    goto damaged;
                have_ver = 1;
                continue;
            }
            w = st_win_key(ln, kn);
            if (!w || got[w - 1] || !st_path_ok(v))
                goto damaged;
            for (k = 0; k < ST_MAXWIN; k++)
                if (got[k] && !stricmp(s->win[k], v))
                    goto damaged;
            strcpy(s->win[w - 1], v);
            got[w - 1] = 1;
            nwin++;
            continue;
        }
        if (kn >= PMAX || strlen(v) >= sizeof(s->e[0].val) || s->n == ST_MAXE)
            goto damaged;
        memcpy(s->e[s->n].key, ln, kn);
        s->e[s->n].key[kn] = 0;
        if (!st_path_ok(s->e[s->n].key))
            goto damaged;
        for (k = 0; k < s->n; k++)
            if (s->e[k].sec == sec && !stricmp(s->e[k].key, s->e[s->n].key))
                goto damaged;
        if (!st_val_ok(sec, v))
            goto damaged;
        s->e[s->n].sec = (unsigned char)sec;
        strcpy(s->e[s->n].val, v);
        s->n++;
    }
    for (k = 0; k < nwin; k++)
        if (!got[k])
            goto damaged;
    if (!have_ver)
        goto damaged;
    s->nwin = nwin;
    t_free(t);
    return 0;

damaged:
    s->nwin = s->n = 0;
    t_free(t);
    return ST_DAMAGED;
}

int st_text(STATE *s, TEXT *t)
{
    static char EDIT_FAR ln[PMAX + PMAX + 32];
    int i, k;

    sprintf(ln, "[%s]", ST_SETUP);
    if (t_ins(t, t->n, ln))
        return -1;
    strcpy(ln, ST_VER "=");
    st_vtext(ln + strlen(ln), s->ver);
    if (t_ins(t, t->n, ln))
        return -1;
    for (i = 0; i < s->nwin; i++) {
        sprintf(ln, ST_WIN "%d=%s", i + 1, s->win[i]);
        if (t_ins(t, t->n, ln))
            return -1;
    }
    for (k = STS_WRITTEN; k < STS_N; k++) {
        for (i = 0; i < s->n && s->e[i].sec != k; i++)
            ;
        if (i == s->n)
            continue;
        sprintf(ln, "[%s]", st_secs[k]);
        if (t_ins(t, t->n, "") || t_ins(t, t->n, ln))
            return -1;
        for (; i < s->n; i++) {
            if (s->e[i].sec != k)
                continue;
            sprintf(ln, "%s=%s", s->e[i].key, s->e[i].val);
            if (t_ins(t, t->n, ln))
                return -1;
        }
    }
    return 0;
}

/* the state's note (SSG) taken away once its stage is gone, swapped in or deleted: 0, or -1
   where it is left for the next run's recovery */
static int st_note_gone(const char *jn, const char *tmp)
{
    char nt[PMAX + 4];

    if (f_state(tmp))
        return -1;
    f_aside(nt, jn, "SSG");
    if (f_gone(nt)) {
        warn("cannot delete %s", nt);
        return -1;
    }
    flush();
    return 0;
}

int st_save(const char *jn, const char *path, STATE *s)
{
    char tmp[PMAX + 4];
    TEXT *t = t_new(), *o = t_new();
    struct un_stage_entry note;
    FILE *f;
    int i, same, bad = 0;

    if (st_text(s, t)) {
        printf("  Cannot write %s: no room\n", path);
        bad = 1;
        goto done;
    }
    same = ini_load(o, path) == 0 && t_same(o, t) && !o->ctrl_z;
    for (i = 0; same && i < o->n; i++)
        if (o->eol[i] != EOL_CRLF)
            same = 0;
    if (same)
        goto done;
    f_stage(tmp, path, "$$$");
    /* the note names the stage, with what it is to hold, before the stage is made: a reset
       before the journal leaves a stage the next run's recovery settles (record 0048,
       section 10.1), never one it refuses as another's */
    if (strlen(path) >= sizeof(note.path)) {
        bad = 1;
        goto done;
    }
    memset(&note, 0, sizeof(note));
    strcpy(note.path, path);
    t_print(t, &note.size, &note.crc);
    if (f_state(tmp) || stage_note(jn, "SSG", &note, 1, 3)) {
        printf("  Cannot write %s; it is as it was\n", path);
        bad = 1;
        goto done;
    }
    f = f_create(tmp);
    if (!f) {
        printf("  Cannot create %s\n", tmp);
        st_note_gone(jn, tmp);
        bad = 1;
        goto done;
    }
    if (t_write(t, f))
        bad = 1;
    if (fclose(f))
        bad = 1;
    if (bad) {
        f_gone(tmp);
        st_note_gone(jn, tmp);
        printf("  Cannot write %s (disk full?); %s is as it was\n", tmp, path);
        goto done;
    }
    if (f_replace(jn, path)) {
        printf("  Cannot replace %s; it is as it was\n", path);
        bad = 1;
    }
    /* a stage the journal keeps for the next run keeps its note too */
    if (st_note_gone(jn, tmp))
        bad = 1;
done:
    t_free(o);
    t_free(t);
    return bad ? -1 : 0;
}

int st_win(STATE *s, const char *dir)
{
    int i;

    for (i = 0; i < s->nwin; i++)
        if (!stricmp(s->win[i], dir))
            return i;
    return -1;
}

int st_add_win(STATE *s, const char *dir)
{
    if (st_win(s, dir) >= 0)
        return 0;
    if (s->nwin == ST_MAXWIN || !st_path_ok(dir))
        return -1;
    strcpy(s->win[s->nwin++], dir);
    return 1;
}

int st_merge(STATE *s, const STATE *from)
{
    const struct st_entry *e;
    long size;
    unsigned long crc;
    int i, k, take, bad = 0;

    for (i = 0; i < from->nwin; i++) {
        if (st_add_win(s, from->win[i]) < 0)
            bad = -1;
        /* a done mark goes: a Setup of the other may have asked for the group since */
        k = st_find(s, STS_GROUPS, from->win[i]);
        if (k >= 0 && !strcmp(s->e[k].val, "done"))
            st_unset(s, STS_GROUPS, from->win[i]);
    }
    /* of two records of one file s's stays, but for written bytes where from's are the file's:
       either folder can have been the last that Setup installed into. An original that one of
       them took is Setup's own, whatever the other found */
    for (i = 0; i < from->n; i++) {
        e = &from->e[i];
        k = st_find(s, e->sec, e->key);
        take = k < 0;
        if (e->sec == STS_GROUPS && !strcmp(e->val, "done"))
            take = 0;
        else if (e->sec == STS_WRITTEN && !st_sizecrc(e->val, &size, &crc))
            take |= f_match(e->key, size, crc);
        else if (e->sec == STS_ORIGINALS)
            take |= !strcmp(e->val, "taken");
        if (take && st_set(s, e->sec, e->key, e->val))
            bad = -1;
    }
    return bad;
}

int st_del_win(STATE *s, const char *dir)
{
    int i = st_win(s, dir);

    if (i < 0)
        return 0;
    memmove(s->win[i], s->win[i + 1], (size_t)(s->nwin - i - 1) * PMAX);
    s->nwin--;
    return 1;
}

int st_prune(STATE *s, int (*pending)(const char *dir))
{
    int i, n = 0;

    for (i = 0; i < s->nwin; ) {
        if (pending(s->win[i]) == WIN_CLEAN) {
            st_del_win(s, s->win[i]);
            n++;
        } else {
            i++;
        }
    }
    return n;
}

int st_new_count(STATE *s, const char *const *dirs, int n)
{
    int i, k, c = 0;

    for (i = 0; i < n; i++) {
        if (st_win(s, dirs[i]) >= 0)
            continue;
        for (k = 0; k < i && stricmp(dirs[k], dirs[i]); k++)
            ;
        if (k == i)
            c++;
    }
    return c;
}

STATE *st_cur;
char st_curpath[PMAX];

int st_find(STATE *s, int sec, const char *key)
{
    int i;

    for (i = 0; s && i < s->n; i++)
        if (s->e[i].sec == sec && !stricmp(s->e[i].key, key))
            return i;
    return -1;
}

/* room made in a full table: the oldest done mark, or record of an INI file's written bytes or
   original, of a Windows that is not on the list any more. Without them a later removal there
   takes the safe way, key by key, and leaves the original */
static int st_room(STATE *s)
{
    char dir[PMAX];
    int i;

    for (i = 0; i < s->n; i++) {
        if (s->e[i].sec == STS_GROUPS && !strcmp(s->e[i].val, "done"))
            strcpy(dir, s->e[i].key);
        else if ((s->e[i].sec == STS_WRITTEN || s->e[i].sec == STS_ORIGINALS) &&
                 (!stricmp(base(s->e[i].key), "WIN.INI") || !stricmp(base(s->e[i].key), "SYSTEM.INI")))
            dir_of(dir, s->e[i].key);
        else
            continue;
        if (st_win(s, dir) < 0)
            return !st_unset(s, s->e[i].sec, s->e[i].key);
    }
    return -1;
}

int st_set(STATE *s, int sec, const char *key, const char *val)
{
    int i = st_find(s, sec, key);

    if (!st_path_ok(key) || strlen(val) >= sizeof(s->e[0].val) || !st_val_ok(sec, val))
        return -1;
    if (i < 0) {
        if (s->n == ST_MAXE && st_room(s))
            return -1;
        i = s->n++;
        s->e[i].sec = (unsigned char)sec;
        strcpy(s->e[i].key, key);
    }
    strcpy(s->e[i].val, val);
    return 0;
}

int st_unset(STATE *s, int sec, const char *key)
{
    int i = st_find(s, sec, key);

    if (i < 0)
        return 0;
    memmove(&s->e[i], &s->e[i + 1], (size_t)(s->n - i - 1) * sizeof(s->e[0]));
    s->n--;
    return 1;
}

int st_keep(const char *jn)
{
    return st_cur && st_curpath[0] ? st_save(jn, st_curpath, st_cur) : 0;
}

int st_original(const char *jn, const char *path)
{
    char bak[PMAX + 4];
    int have;

    f_aside(bak, path, "RDU");
    have = f_state(bak);
    if (have < 0)
        return -1;
    if (!st_cur)
        return !have;
    if (have) {
        /* one found with no mark is never Setup's own copy, and never replaced */
        if (st_find(st_cur, STS_ORIGINALS, path) >= 0)
            return 0;
        return st_set(st_cur, STS_ORIGINALS, path, "kept") || st_keep(jn) ? -1 : 0;
    }
    /* a mark whose .RDU is missing counts as none: the mark first, the copy after it */
    return st_set(st_cur, STS_ORIGINALS, path, "taken") || st_keep(jn) ? -1 : 1;
}

static int st_written(const char *path, long size, unsigned long crc)
{
    char v[24];

    sprintf(v, "%ld %08lX", size, crc);
    return st_set(st_cur, STS_WRITTEN, path, v);
}

int st_installed(const char *dir)
{
    char f[PMAX];

    return st_cur && path_join(f, dir, "RDCUUNI.EXE") && st_find(st_cur, STS_WRITTEN, f) >= 0;
}

static void ld_key(char *key, const char *cfg)
{
    sprintf(key, "%c:\\LASTDRIVE.Z", cfg[0]);
}

/* a record of no file's bytes, in the form of the others (st_val_ok) */
void st_lastdrive(const char *jn, const char *cfg)
{
    char key[16];

    ld_key(key, cfg);
    if (st_cur && (st_set(st_cur, STS_WRITTEN, key, "0 00000000") || st_keep(jn)))
        warn("cannot write %s", st_curpath);
}

int st_lastdrive_ours(const char *cfg)
{
    char key[16];
    int i = st_cur ? st_find(st_cur, STS_ORIGINALS, cfg) : -1;

    ld_key(key, cfg);
    return i < 0 || !strcmp(st_cur->e[i].val, "taken") || st_find(st_cur, STS_WRITTEN, key) >= 0;
}

int ini_is(const char *path, const char *sec, const char *key, const char *value)
{
    static char val[LMAX];
    TEXT *t = t_new();
    int r = !t_load(t, path) && ini_find(t, sec, key, val) >= 0 && !stricmp(val, value);

    t_free(t);
    return r;
}

int st_wrote(const char *jn, const char *path)
{
    long size;
    unsigned long crc;

    if (!st_cur)
        return 0;
    if (f_print(path, &size, &crc))
        return -1;
    return st_written(path, size, crc) || st_keep(jn) ? -1 : 0;
}

/* 1 where the state marks path's original as Setup's own and path is as recorded */
static int st_ours(const char *path)
{
    long size;
    unsigned long crc;
    int i = st_cur ? st_find(st_cur, STS_ORIGINALS, path) : -1;

    if (i < 0 || strcmp(st_cur->e[i].val, "taken"))
        return 0;
    i = st_find(st_cur, STS_WRITTEN, path);
    return i >= 0 && !st_sizecrc(st_cur->e[i].val, &size, &crc) && f_match(path, size, crc);
}

/* the whole original's first and third tests (section 10.3), with the second made by the
   caller: the mark taken, the live file as recorded, every saved value valid. 1 where they
   hold; 0 with the reason said */
static int st_whole(const char *path, const char *bak)
{
    long size;
    unsigned long crc;
    int i;

    if (!st_cur)
        return 1;
    i = st_find(st_cur, STS_ORIGINALS, path);
    if (i < 0 || strcmp(st_cur->e[i].val, "taken")) {
        printf("  %s was not taken by this package: it is not given back whole\n", bak);
        return 0;
    }
    i = st_find(st_cur, STS_WRITTEN, path);
    if (i < 0 || st_sizecrc(st_cur->e[i].val, &size, &crc) || !f_match(path, size, crc)) {
        printf("  %s changed since this package wrote it: %s is not given back whole\n", path, bak);
        return 0;
    }
    if (sav_bad) {
        printf("  %s: a saved value is not valid: %s is not given back whole\n", path, bak);
        return 0;
    }
    return 1;
}

/* the owner file's text, NUL ended, or NULL where it is not there or cannot be read */
static char *own_text(const char *path)
{
    FILE *f;
    char *b;
    size_t n;

    if (!path[0] || (f = fopen(path, "rb")) == NULL)
        return NULL;
    b = malloc(8193);
    n = b ? fread(b, 1, 8192, f) : 0;
    if (b && ferror(f)) {
        free(b);
        b = NULL;
    }
    fclose(f);
    if (b)
        b[n] = 0;
    return b;
}

char ed_platown[PMAX], ed_hidown[PMAX];

int sav_valid(const char *win, int slot, const char *v)
{
    static const char *const own[] = { "mouse.drv", "sound.drv", "comm.drv" };
    char sys[PMAX], file[PMAX], ver[24];
    const char *name;
    char *text;
    int ok;

    if (!*v)
        return 1;
    if ((slot == 'm' && !stricmp(v, own[0])) || (slot == 's' && !stricmp(v, own[1])) ||
        (slot == 'c' && !stricmp(v, own[2])))
        return 1;
    /* a path is read as a driver of the SYSTEM folder only where it names that folder */
    name = base(v);
    if (!name_83(name) || !path_join(sys, win, "SYSTEM") || !path_join(file, sys, name))
        return 0;
    if (name != v && (strlen(v) != strlen(file) || stricmp(v, file)))
        return 0;
    if (f_state(file) != 1)
        return 0;
    if (!stricmp(name, "PLATMOU.DRV")) {
        text = own_text(ed_platown);
        ok = text && pkg_platown_lists(text, 3, win);
    } else if (!stricmp(name, "RDCMOU.DRV")) {
        text = own_text(ed_hidown);
        ok = text && pkg_rdchown_claims(text, name, ver, sizeof(ver)) == 1;
    } else {
        /* the rdc prefix is the rdc packages' own (AGENTS.md, names) */
        return strnicmp(name, "RDC", 3) != 0;
    }
    free(text);
    return ok;
}

/* 1 where the group file named by a [Groups] value of PROGMAN.INI in win is the package's
   group, 0 where it is not, -1 where it cannot be read */
static int win_group(const char *win, const char *val)
{
    char file[PMAX];
    unsigned char *b;
    FILE *f;
    unsigned n;
    int r;

    /* the group files the uninstaller's own search takes */
    if (strlen(val) < 5 || stricmp(val + strlen(val) - 4, ".GRP"))
        return 0;
    if (!pm_file(win, val, file))
        return 0;
    r = f_state(file);
    if (r <= 0)
        return r;
    b = malloc(8192);
    if (!b)
        return -1;
    f = fopen(file, "rb");
    if (!f) {
        free(b);
        return -1;
    }
    n = (unsigned)fread(b, 1, 8192, f);
    r = ferror(f) ? -1 : grp_named(b, n, GRPNAME);
    fclose(f);
    free(b);
    /* a group of the name with an item of the user's own is not the package's to remove */
    if (r == 1 && !grp_made(file))
        r = 0;
    return r;
}

/* the package's values the uninstaller takes out: a key of a section that names a file */
static const char *const win_vals[][3] = {
    { "boot", "mouse.drv", MOUSEDRV }, { "boot", "sound.drv", BEEPDRV },
    { "drivers", "wave", SNDDRV }, { "drivers", "midi", SNDDRV },
    { "drivers", "aux", SNDDRV }, { "windows", "load", WHEELNAME },
    { "windows", "run", GRPBASE }, { NULL, NULL, NULL }
};

/* whether value k of the table is one the uninstaller takes out of t, by the test it does it
   by: a driver's bare name in SYSTEM.INI (sys_remove), an entry of the list in WIN.INI's
   [windows] (win_remove) */
static int win_val(TEXT *t, int k, int win_ini)
{
    char val[VMAX];

    if (!strcmp(win_vals[k][0], "windows") != win_ini ||
        ini_find(t, win_vals[k][0], win_vals[k][1], val) < 0)
        return 0;
    return win_ini ? list_edit(val, win_vals[k][2], NULL) : !stricmp(val, win_vals[k][2]);
}

/* the package's drivers the uninstaller deletes from a SYSTEM folder where no line names
   them; the communications pair counts only with its [RdcUsbComm] record */
static const char *const win_drvs[] = { "RDCUMOUS.DRV", "RDCUSND.DRV", "RDCUBEEP.DRV", NULL };
static char win_kept[72];
int (*ed_comm_kept)(const char *win);

static void win_keep(const char *name)
{
    if (strlen(win_kept) + strlen(name) + 2 < sizeof(win_kept)) {
        if (win_kept[0])
            strcat(win_kept, " ");
        strcat(win_kept, name);
    }
}

/* 1 where a line of t, comments included, names f as un_scan reads it */
static int lines_name(TEXT *t, const char *f)
{
    int i;

    for (i = 0; i < t->n; i++)
        if (names_file(t->l[i], f))
            return 1;
    return 0;
}

int comm_wide(TEXT *t)
{
    return lines_name(t, COMMDRV) || lines_name(t, COMMHELP);
}

/* what the communications record [RdcUsbComm] in sys, SYSTEM.INI's text, leaves to clean, by
   the rules the removal goes by (comm_remove, comm_finish, comm_names_in): WIN_LEFT where the
   driver is still selected; WIN_FILES where the files can be deleted, or are gone and the
   record can go; WIN_KEPT where a line names one of them by its path, which keeps
   both, or the record is not in its form; WIN_CLEAN for nothing; -1 not readable */
static int comm_left(const char *win, TEXT *ini, TEXT *sys)
{
    char path[PMAX], cur[VMAX];
    int helper = comm_helper_owned(sys), d, h = 0;
    int whole = comm_saved(sys) && helper >= 0 && comm_key(sys, "boot", COMMKEY) != -2;

    if (whole && ini_find(sys, "boot", COMMKEY, cur) >= 0 && comm_selects(cur, win, COMMDRV))
        return WIN_LEFT;
    if (!path_join(path, win, "SYSTEM\\" COMMDRV) || (d = f_state(path)) < 0)
        return -1;
    if (helper && (!path_join(path, win, "SYSTEM\\" COMMHELP) || (h = f_state(path)) < 0))
        return -1;
    /* the helper is a program, which a line may start by any path or by none */
    whole = whole && !comm_referenced(sys, win, win) && !lines_name(sys, COMMHELP) && !comm_wide(ini) &&
        !comm_names_in(win, "PROGMAN.INI", win, 1) && !comm_names_in(win, "IOS.INI", win, 1) &&
        !(ed_comm_kept && ed_comm_kept(win));
    if (!d && !h)
        return whole ? WIN_FILES : WIN_CLEAN;
    if (whole)
        return WIN_FILES;
    if (d)
        win_keep(COMMDRV);
    if (h)
        win_keep(COMMHELP);
    return WIN_KEPT;
}

const char *win_kept_files(void)
{
    return win_kept;
}

/* the group file the state records for win, 1 with its path, size and CRC-32; 0 none, 2 a
   done mark */
static int grp_rec(const char *win, char *file, long *size, unsigned long *crc)
{
    const char *v, *sp;
    int i = st_find(st_cur, STS_GROUPS, win);

    if (i < 0)
        return 0;
    v = st_cur->e[i].val;
    if (!strcmp(v, "done"))
        return 2;
    sp = strchr(v, ' ');
    memcpy(file, v, (size_t)(sp - v));
    file[sp - v] = 0;
    return st_sizecrc(sp + 1, size, crc) ? 0 : 1;
}

int win_pending(const char *win)
{
    static const char *const ini[] = { "WIN.INI", "SYSTEM.INI", "PROGMAN.INI" };
    /* the sections the uninstaller takes out, by the file it takes them out of */
    static const char *const sec[2][3] = { { WHEELSEC, GRPSEC, NULL }, { OWNSEC, NULL, NULL } };
    char path[PMAX], key[16], val[VMAX];
    TEXT *t[2];
    long size;
    unsigned long crc;
    int i, k, r, left = 0, files = 0, rec, comm = 0, whole = 1, tail = 0, group;

    win_kept[0] = 0;
    if (!path_join(path, win, "WIN.INI"))
        return -1;
    r = f_state(path);
    if (r <= 0)
        return r < 0 ? -1 : WIN_GONE;
    rec = grp_rec(win, path, &size, &crc);
    /* a recorded group file goes by the disposition its removal gives it: the group with its
       entry, only the file, or, where it was changed since or is gone, nothing */
    if (rec == 1) {
        r = grp_settle(win, path);
        if (r < 0)
            return -1;
        left = r == GS_KEEP;
        files = r == GS_GONE;
    }
    group = left;
    t[0] = t_new();
    t[1] = t_new();
    /* each of the three read, whatever the one before it left: one that cannot be edited
       would stop the removal */
    for (i = 0; i < 3 && left >= 0; i++) {
        TEXT *x = i < 2 ? t[i] : t_new();
        /* a file with more than its end mark is one the uninstaller does not edit */
        r = path_join(path, win, ini[i]) ? t_load_marked(x, path) : -1;
        if (r == INI_NOT_TEXT) {
            r = 0;
            if (i < 2)
                whole = 0;
            else
                tail = 1;
        }
        if (r < 0) {
            left = -1;
        } else if (r) {
            x->n = 0;
        } else if (i < 2) {
            for (k = 0; sec[i][k] && !left; k++)
                left = ini_sec(x, sec[i][k]) >= 0;
            comm |= i == 1 && ini_sec(x, COMMSEC) >= 0;
            for (k = 0; win_vals[k][0] && !left; k++)
                left = win_val(x, k, i == 0);
            /* the empty key Setup added (win_remove_empty) */
            if (i == 0 && !left) {
                TEXT *o = t_new();
                char bak[PMAX + 4];

                f_aside(bak, path, "RDU");
                k = x->n;
                if (!t_load(o, bak))
                    win_remove_empty(x, o, 0);
                left = x->n != k;
                t_free(o);
            }
        } else if (!rec) {
            /* after a done mark no group of this installation is the package's, and a record
               was judged above */
            for (k = 1; k < 100 && !group; k++)
                if (!grp_key(x, k, key, val))
                    group = win_group(win, val);
            left = group < 0 ? -1 : left | group;
        }
        if (i == 2)
            t_free(x);
    }
    /* PROGMAN.INI is edited only for the package's group */
    if (tail && group > 0)
        whole = 0;
    /* the package's drivers in the SYSTEM folder: retained where a line still names them */
    for (k = 0; win_drvs[k] && !left; k++) {
        strcpy(key, "SYSTEM\\");
        if (!path_join(path, win, key) || strlen(path) + strlen(win_drvs[k]) >= PMAX) {
            left = -1;
            break;
        }
        strcat(path, win_drvs[k]);
        r = f_state(path);
        if (r < 0) {
            left = -1;
        } else if (r) {
            /* named by its own lines, or by a line the uninstaller keeps a file for
               wherever it is (drv_named: another installation's, read by un_refs_in) */
            if (lines_name(t[0], win_drvs[k]) || lines_name(t[1], win_drvs[k]) ||
                drv_named(win_drvs[k]))
                win_keep(win_drvs[k]);
            else
                files = 1;
        }
    }
    if (comm && !left) {
        r = comm_left(win, t[0], t[1]);
        left = r < 0 ? -1 : r == WIN_LEFT;
        files |= r == WIN_FILES;
    }
    t_free(t[0]);
    t_free(t[1]);
    if (left < 0 || (!whole && (left || files)))
        return -1;
    return left ? WIN_LEFT : files ? WIN_FILES : win_kept[0] ? WIN_KEPT : WIN_CLEAN;
}

int un_choose(const int *state, const unsigned char *rec, const int *tries, int n, int max,
              int *order, int *todo)
{
    int i, k, m, best;
    long at, low;

    *todo = 0;
    for (i = 0; i < n; i++)
        if (WIN_TODO(state[i]))
            ++*todo;
    for (m = 0; m < max && m < *todo; m++) {
        best = -1;
        low = 0;
        for (i = 0; i < n; i++) {
            for (k = 0; k < m && order[k] != i; k++)
                ;
            if (k < m || !WIN_TODO(state[i]))
                continue;
            at = tries[i] * 4L + (state[i] == WIN_LEFT ? 0 : 2) + !rec[i];
            if (best < 0 || at < low) {
                best = i;
                low = at;
            }
        }
        order[m] = best;
    }
    return m;
}

int st_tries(STATE *s, const char *win)
{
    int i = s ? st_find(s, STS_TRIES, win) : -1;

    return i < 0 ? 0 : atoi(s->e[i].val);
}

void st_tried(STATE *s, const char *win, int more)
{
    char v[8];
    int n = st_tries(s, win);

    if (!more) {
        st_unset(s, STS_TRIES, win);
        return;
    }
    sprintf(v, "%d", n < 9999 ? n + 1 : 9999);
    /* with no room for it the order is as without the count */
    st_set(s, STS_TRIES, win, v);
}

void st_tries_out(STATE *s)
{
    int i, k;

    for (i = k = 0; i < s->n; i++)
        if (s->e[i].sec != STS_TRIES)
            s->e[k++] = s->e[i];
    s->n = k;
}

int comm_names_in(const char *win, const char *ini, const char *target_win, int own)
{
    static const char *const all[] = { "SYSTEM.INI", "WIN.INI", "PROGMAN.INI", "IOS.INI" };
    char path[PMAX];
    TEXT *t;
    int i, r, named = 0;

    for (i = 0; i < 4 && !named; i++) {
        if (ini && stricmp(ini, all[i]))
            continue;
        t = t_new();
        r = path_join(path, win, all[i]) ? t_load(t, path) : -1;
        /* what win_remove takes out; SYSTEM.INI's [RdcUsb] counts, for its saved values are put back */
        if (!own && i == 1) {
            ini_del_sec(t, WHEELSEC);
            ini_del_sec(t, GRPSEC);
        }
        /* SYSTEM.INI's driver line is each Windows' own; Setup writes neither name elsewhere */
        named = r < 0 || (!r && (i ? comm_wide(t) :
                                 comm_referenced(t, win, target_win) || lines_name(t, COMMHELP)));
        t_free(t);
    }
    return named;
}

int un_ref_file(const char *path)
{
    TEXT *t = t_new();
    int r = t_load(t, path);

    if (!r)
        un_scan(t);
    t_free(t);
    return r < 0 ? -1 : 0;
}

/* the package's Windows drivers that a line of t names marked as named (un_ref) */
static void drvs_scan(TEXT *t)
{
    int i, k;

    for (i = 0; win_drvs[i]; i++)
        if (lines_name(t, win_drvs[i]))
            for (k = 0; un_names && un_names[k] && k < UN_MOST; k++)
                if (!stricmp(un_names[k], win_drvs[i]))
                    un_refs[k >> 5] |= 1UL << (k & 31);
}

void un_refs_left(const char *win)
{
    static const char *const ini[] = { "SYSTEM.INI", "WIN.INI", "PROGMAN.INI", "IOS.INI" };
    char path[PMAX], val[VMAX];
    TEXT *t;
    int i, k;

    for (i = 0; i < 4; i++) {
        t = t_new();
        if (!path_join(path, win, ini[i]) || t_load(t, path))
            t->n = 0;
        if (!i) {
            /* [RdcUsb] stays in the count: what it keeps is put back */
            for (k = 0; win_vals[k][0]; k++) {
                if (ini_find(t, win_vals[k][0], win_vals[k][1], val) < 0 || stricmp(val, win_vals[k][2]))
                    continue;
                /* named in full: check-settings.py reads what a program takes out of a file */
                switch (k) {
                case 0:  ini_del(t, "boot", "mouse.drv"); break;
                case 1:  ini_del(t, "boot", "sound.drv"); break;
                case 2:  ini_del(t, "drivers", "wave"); break;
                case 3:  ini_del(t, "drivers", "midi"); break;
                case 4:  ini_del(t, "drivers", "aux"); break;
                case 5:  ini_del(t, "windows", "load"); break;
                default: ini_del(t, "windows", "run"); break;
                }
            }
        } else if (i == 1) {
            ini_del_sec(t, WHEELSEC);
            ini_del_sec(t, GRPSEC);
        }
        drvs_scan(t);
        t_free(t);
    }
}

int un_ref_startup(const char *path)
{
    TEXT *t = t_new();
    int r = t_load(t, path);

    if (r < 0)
        un_refs_all();
    if (!r)
        drvs_scan(t);
    r = r < 0 || (!r && comm_wide(t));
    t_free(t);
    return r;
}

int un_refs_startup(const char *root, const char *w9)
{
    static const char *const file[] = { "CONFIG.SYS", "AUTOEXEC.BAT", "FDCONFIG.SYS", "FDAUTO.BAT" };
    char path[PMAX];
    int i, named = 0;

    for (i = 0; i < 4; i++) {
        path_join(path, root, file[i]);
        /* the package's other files a line names count by what the removal leaves there, in
           FreeDOS's own two as in the usual ones (un_file) */
        named |= un_ref_startup(path);
    }
    if (w9 && w9[0] && path_join(path, w9, "IOS.INI"))
        named |= un_ref_startup(path);
    return named;
}

int un_refs_in(const char *win)
{
    static const char *const ini[] = { "WIN.INI", "SYSTEM.INI", "PROGMAN.INI" };
    char path[PMAX];
    TEXT *t;
    int i, r, bad = 0;

    for (i = 0; i < 3; i++)
        if (!path_join(path, win, ini[i]) || un_ref_file(path))
            bad = -1;
    /* IOS.INI without the driver's name on Setup's own line; what is written behind it counts, for
       this run may leave the file as it is */
    t = t_new();
    r = path_join(path, win, "IOS.INI") ? t_load(t, path) : -1;
    for (i = 0; !r && i < t->n; i++)
        if (safe_line(t->l[i])) {
            const char *rest = skipws(t->l[i]) + strlen(SYSFILE);

            memmove(t->l[i], rest, strlen(rest) + 1);
        }
    if (!r)
        un_scan(t);
    t_free(t);
    if (r < 0)
        bad = -1;
    if (bad)
        un_refs_all();
    return bad;
}

void un_refs_all(void)
{
    un_refs[0] = un_refs[1] = 0xFFFFFFFFUL;
}

int grp_settle(const char *win, char *file)
{
    char path[PMAX], key[16], val[VMAX];
    TEXT *t;
    long size;
    unsigned long crc;
    long now;
    unsigned long sum;
    int k, r, entry = 0;

    r = grp_rec(win, file, &size, &crc);
    if (r != 1)
        return r == 2 ? GS_DONE : GS_NONE;
    if (!path_join(path, win, "PROGMAN.INI"))
        return -1;
    t = t_new();
    r = t_load(t, path);
    if (r < 0) {
        t_free(t);
        return -1;
    }
    for (k = 1; !r && k < 100 && !entry; k++)
        entry = !grp_key(t, k, key, val) && pm_names(win, val, file);
    t_free(t);
    /* a file that cannot be read is not one that was changed */
    r = f_state(file);
    if (r < 0 || (r && f_print(file, &now, &sum)))
        return -1;
    r = r && now == size && sum == crc;
    if (entry)
        return r ? GS_KEEP : GS_LEFT;
    return r ? GS_GONE : GS_STAY;
}

int grp_record(const char *jn, const char *win, const char *file)
{
    char v[PMAX + 24];
    long size;
    unsigned long crc;

    /* a state kept in memory only (an installation from before versions were recorded) is
       gone at a reset, so it holds no record that would outlive this run */
    if (!st_cur || !st_curpath[0])
        return 0;
    /* a name with no drive's root, a network's, is not one the state can hold: with no record
       its removal goes on as an unversioned installation's does */
    if (!st_path_ok(file) || strchr(file, ' '))
        return 0;
    if (strlen(file) >= PMAX || f_print(file, &size, &crc))
        return -1;
    sprintf(v, "%s %ld %08lX", file, size, crc);
    return st_set(st_cur, STS_GROUPS, win, v) || st_keep(jn) ? -1 : 0;
}

int grp_unrecord(const char *jn, const char *win, int done)
{
    if (!st_cur)
        return 0;
    if (done ? st_set(st_cur, STS_GROUPS, win, "done") : !st_unset(st_cur, STS_GROUPS, win))
        return done ? -1 : 0;
    return st_keep(jn);
}

int un_left;

int drv_remove(const char *win, const char *name)
{
    char path[PMAX], file[24];
    int state;

    sprintf(file, "SYSTEM\\%.12s", name);
    state = path_join(path, win, file) ? comm_file_state(path) : -1;
    if (!state)
        return 0;
    if (state < 0 || comm_delete(path)) {
        warn("cannot delete %s", state < 0 ? file : path);
        un_left = 1;
        return 1;
    }
    printf("  %s deleted\n", path);
    lg("deleted %s", path);
    return 0;
}

int (*ed_grp_kept)(const char *win, const char *file);

int grp_shared(const char *win, const char *file)
{
    return ed_grp_kept ? ed_grp_kept(win, file) : 0;
}

int grp_fresh(const char *jn, const char *win)
{
    char file[PMAX];
    int k, r = grp_settle(win, file);

    if (r == GS_NONE)
        return 0;
    if (r == GS_GONE) {
        k = grp_shared(win, file);
        if (k || comm_delete(file))
            r = -1;
    }
    if (r < 0) {
        warn("no program group is made for %s: its earlier one cannot be cleaned up", win);
        return 1;
    }
    return grp_unrecord(jn, win, 0);
}

int grp_gone(const char *jn, const char *win, const char *file)
{
    int k = grp_shared(win, file);

    if (k > 0) {
        printf(GRP_SHARED, file);
        return k == GRP_LATER ? 1 : grp_unrecord(jn, win, 1);
    }
    if (k < 0) {
        printf(GRP_UNREAD, file);
        un_left = 1;
        return 1;
    }
    if (comm_delete(file)) {
        warn("cannot delete %s", file);
        un_left = 1;
        return 1;
    }
    printf("  %s deleted\n", file);
    lg("deleted %s", file);
    return grp_unrecord(jn, win, 1);
}

/* one file of the package deleted from dir unless a line still names it: -1 failed */
int un_file_remove(const char *dir, const char *name, int *n)
{
    char f[PMAX];
    int state;

    if (!path_join(f, dir, name))
        return -1;
    state = comm_file_state(f);
    if (!state)
        return 0;
    if (state > 0 && drv_named(name)) {
        printf("  %s kept: a line still names it\n", f);
        return 0;
    }
    if (state < 0 || comm_delete(f)) {
        warn("cannot delete %s", f);
        return -1;
    }
    lg("deleted %s", f);
    (*n)++;
    return 0;
}

/* the i-th file of the package beside names: the one-file manual of an earlier version, then
   the manual's pages */
static const char *un_manual(int i, char *page)
{
    if (!i)
        return MANUAL;
    sprintf(page, PKG_MANDIR "\\%s", pkg_manual(i - 1));
    return page;
}

static int un_going(const char *dir, const char *name)
{
    char f[PMAX];

    return path_join(f, dir, name) && comm_file_state(f) > 0 && !drv_named(name);
}

int un_package_count(const char *dir, const char *const *names, int *log_new)
{
    char path[PMAX], page[32];
    int i, n = 0;

    for (i = 0; names[i]; i++)
        if (stricmp(names[i], DOSINI))
            n += un_going(dir, names[i]);
    for (i = 0; i <= PKG_MANUALS; i++)
        n += un_going(dir, un_manual(i, page));
    n += un_going(dir, STFILE);
    n += un_going(dir, STLOG);
    *log_new = path_join(path, dir, STLOG) && !comm_file_state(path);
    /* a settings file that stays, or gets its original back, is not deleted */
    if (un_going(dir, DOSINI) && path_join(path, dir, DOSINI) && ini_restore_deletes(path))
        n++;
    return n;
}

int un_package_remove(const char *jn, const char *dir, const char *const *names,
                      const char *uni, int log_new)
{
    char path[PMAX], page[32];
    int i, n = 0, bad = 0, made = 0, had;

    for (i = 0; names[i]; i++)
        if (stricmp(names[i], uni) && stricmp(names[i], DOSINI))
            bad |= un_file_remove(dir, names[i], &n);
    for (i = 0; i <= PKG_MANUALS; i++)
        bad |= un_file_remove(dir, un_manual(i, page), &n);
    /* the state and the log go with the package's files (record 0048, section 10.1), but not
       while a file in a Windows folder, or an installation, is left for another run */
    if (!bad && un_left) {
        if (path_join(path, dir, STFILE) && comm_file_state(path) > 0)
            printf("  %s is kept: a Windows installation is not cleaned yet\n", path);
        bad = 1;
    }
    if (!bad) {
        lg_open(NULL);
        bad |= un_file_remove(dir, STLOG, log_new ? &made : &n);
        bad |= un_file_remove(dir, STFILE, &n);
    }
    /* a settings file that a line still names is kept, as Setup's original where it had one */
    i = drv_named(DOSINI);
    if (!bad) {
        if (!path_join(path, dir, DOSINI)) {
            bad = 1;
        } else {
            had = comm_file_state(path) > 0;
            if (ini_restore(jn, path, i))
                bad = 1;
            /* gone is gone, though the cleanup after it failed */
            if (had && !comm_file_state(path))
                n++;
        }
    }
    if (!bad && i) {
        if (comm_file_state(path) > 0)
            printf("  %s kept: a line still names it\n", path);
        if (path_join(path, dir, DOSINILOG) && comm_file_state(path) && comm_delete(path))
            bad = 1;
    }
    if (bad)
        printf("  %d files deleted\n", n);
    return bad ? -1 : n;
}

int st_check(const char *dir, STATE *s, int *legacy)
{
    static const unsigned long mine[4] = { RDCU_PKG_V1, RDCU_PKG_V2, RDCU_PKG_V3, RDCU_PKG_V4 };
    char path[PMAX], have[48];
    int r, c;

    *legacy = 0;
    if (!path_join(path, dir, STFILE)) {
        printf("Directory name too long: %s\n", dir);
        return 1;
    }
    r = st_read(path, s);
    if (r == ST_DAMAGED) {
        printf("%s is damaged: nothing changed.\n"
               "Run " "RDCUINS /SHOW to see the installation, or RDCUUNI to remove it.\n", path);
        return 1;
    }
    if (r < 0) {
        printf("Cannot read %s: nothing changed.\n", path);
        return 1;
    }
    if (r == 1) {
        if (!path_join(path, dir, SYSFILE) || (r = f_state(path)) < 0) {
            printf("Cannot look at %s: nothing changed.\n", dir);
            return 1;
        }
        if (r) {
            *legacy = 1;
            say("Upgrading the installation in %s, made before versions were recorded\n", dir);
        }
        return 0;
    }
    st_vtext(have, s->ver);
    c = st_vcmp(s->ver, mine);
    if (c > 0) {
        printf("Version %s is installed in %s, newer than this Setup's " RDCU_PKG_VERSION
               ": nothing changed.\n", have, dir);
        return ST_REFUSE_NEWER;
    }
    if (c < 0)
        say("Upgrading version %s in %s to " RDCU_PKG_VERSION "\n", have, dir);
    else
        say("Version " RDCU_PKG_VERSION " is installed in %s: installing it again\n", dir);
    return 0;
}

int pkg_keep(const char *name, int there)
{
    return there && !stricmp(name, "RDCUSND.VOL");
}

static char EDIT_FAR lg_path[PMAX];

void lg_open(const char *path)
{
    if (!path || strlen(path) >= PMAX)
        lg_path[0] = 0;
    else
        strcpy(lg_path, path);
}

void lg(const char *fmt, ...)
{
    va_list ap;
    FILE *f;
    int bad;

    if (!lg_path[0])
        return;
    f = fopen(lg_path, "ab");
    if (!f) {
        bad = 1;
    } else {
        va_start(ap, fmt);
        bad = vfprintf(f, fmt, ap) < 0 || fputs("\r\n", f) == EOF || fault(ED_WRITE);
        va_end(ap);
        if (fclose(f))
            bad = 1;
    }
    if (bad) {
        printf("  WARNING: cannot write %s: it lacks lines from here on\n", lg_path);
        lg_path[0] = 0;
    }
}

/* one kept original beside path, with its mark where the state has one */
static void st_show_rdu(FILE *out, STATE *s, const char *path)
{
    char bak[PMAX + 4];
    const char *mark = "Setup has no record of it";
    int i;

    f_aside(bak, path, "RDU");
    if (f_state(bak) != 1)
        return;
    for (i = 0; i < s->n; i++)
        if (s->e[i].sec == STS_ORIGINALS && !stricmp(s->e[i].key, path))
            break;
    if (i < s->n)
        mark = strcmp(s->e[i].val, "taken") ? "was already there" : "made by Setup";
    fprintf(out, "  %s (%s)\n", bak, mark);
}

static void st_show_win(FILE *out, STATE *s, const char *win)
{
    static const char *const ini[] = { "SYSTEM.INI", "WIN.INI", "PROGMAN.INI" };
    char path[PMAX];
    int k;

    for (k = 0; k < 3; k++)
        if (path_join(path, win, ini[k]))
            st_show_rdu(out, s, path);
}

/* the installations st_show probes, recorded and found, for the communications pair's references */
static const STATE *show_st;
static const char *const *show_found;
static int show_n, show_starts;

/* win's references; one that the uninstaller cannot read or edit may name every file (uni_left),
   and so may one with no WIN.INI that has another of the INI files (uni_absent) */
static void show_refs(const char *win)
{
    char path[PMAX];
    int p = win_pending(win);

    un_refs_left(win);
    if (p < 0 || (p == WIN_GONE &&
                  ((path_join(path, win, "SYSTEM.INI") && f_state(path)) ||
                   (path_join(path, win, "PROGMAN.INI") && f_state(path))))) {
        un_refs_all();
        show_starts = 1;
    }
}

static int show_kept(const char *win)
{
    const char *beside;
    int i;

    for (i = 0; !show_starts && i < show_st->nwin + show_n; i++) {
        beside = i < show_st->nwin ? show_st->win[i] : show_found[i - show_st->nwin];
        if (stricmp(beside, win) && comm_names_in(beside, NULL, win, 0))
            return 1;
    }
    return show_starts;
}

void st_show(FILE *out, const char *dir, char boot, const char *w9,
             const char *const *found, int n)
{
    static const char *const how[] = { "nothing of the package is left there",
        "set up", "no Windows installation is there now",
        "retained: only drivers that a line still names are left there",
        "incomplete: only files of the package are left there" };
    char path[PMAX], have[48];
    STATE *s = st_new(), *was = st_cur;
    int r, i, p, any = 0;

    fprintf(out, "This Setup: version " RDCU_PKG_VERSION "\n");
    if (!path_join(path, dir, STFILE))
        path[0] = 0;
    r = path[0] ? st_read(path, s) : -1;
    /* the probe reads the group file records of the state shown */
    st_cur = r == 0 ? s : NULL;
    if (r == 0) {
        st_vtext(have, s->ver);
        fprintf(out, "Installed: version %s\n", have);
    } else if (r == ST_DAMAGED) {
        fprintf(out, "Installed: %s is damaged\n", path);
    } else if (r < 0) {
        fprintf(out, "Installed: cannot read %s\n", path[0] ? path : dir);
    } else {
        fprintf(out, path_join(path, dir, SYSFILE) && f_state(path) == 1 ?
                "Installed: from before versions were recorded\n" :
                "Installed: none\n");
    }
    fprintf(out, "Folder: %s\n", dir);
    /* the probe's answer is the uninstaller's: the same references read (section 10.1) */
    un_watch(win_drvs);
    show_st = s;
    show_found = found;
    show_n = n;
    sprintf(path, "%c:\\", boot);
    show_starts = un_refs_startup(path, w9);
    for (i = 0; i < s->nwin; i++)
        show_refs(s->win[i]);
    for (i = 0; i < n; i++)
        show_refs(found[i]);
    ed_comm_kept = show_kept;
    fprintf(out, "\nWindows recorded as set up:%s\n", s->nwin ? "" : " none");
    for (i = 0; i < s->nwin; i++) {
        p = win_pending(s->win[i]);
        fprintf(out, "  %s: %s\n", s->win[i], p < 0 ? "cannot be read" : how[p]);
    }
    for (i = 0; i < n; i++) {
        if (st_win(s, found[i]) >= 0 || !WIN_TODO(win_pending(found[i])))
            continue;
        if (!any)
            fprintf(out, "Windows found set up and not recorded:\n");
        any = 1;
        fprintf(out, "  %s\n", found[i]);
    }
    fprintf(out, "\nOriginals kept (.RDU):\n");
    sprintf(path, "%c:\\CONFIG.SYS", boot);
    st_show_rdu(out, s, path);
    sprintf(path, "%c:\\AUTOEXEC.BAT", boot);
    st_show_rdu(out, s, path);
    sprintf(path, "%c:\\FDCONFIG.SYS", boot);
    st_show_rdu(out, s, path);
    sprintf(path, "%c:\\FDAUTO.BAT", boot);
    st_show_rdu(out, s, path);
    if (path_join(path, dir, DOSINI))
        st_show_rdu(out, s, path);
    if (w9 && w9[0] && path_join(path, w9, "IOS.INI"))
        st_show_rdu(out, s, path);
    for (i = 0; i < s->nwin; i++)
        st_show_win(out, s, s->win[i]);
    for (i = 0; i < n; i++)
        if (st_win(s, found[i]) < 0)
            st_show_win(out, s, found[i]);
    ed_comm_kept = NULL;
    un_watch(NULL);
    st_cur = was;
    st_free(s);
}

/* design record 0055: the names of /PARTS: and the key that leaves each part out */
static const char *const part_word[PART_COUNT] = { "SER", "SND", "CAM", "TB", "XFER", "BT" };
static const char *const part_key[PART_COUNT] = {
    "RdcUsbDosNoSerial", "RdcUsbDosNoSound", "RdcUsbDosNoCamera",
    "RdcUsbDosNoTb", "RdcUsbDosNoXfer", "RdcUsbDosNoBt"
};

int parts_list(const char *s, unsigned *mask)
{
    unsigned m = 0;
    int i, n;

    if (!stricmp(s, "ALL") || !stricmp(s, "ALL,LAP")) {
        *mask = PART_ALL | (s[3] ? PART_LAP : 0);
        return 0;
    }
    if (!stricmp(s, "NONE") || !stricmp(s, "NONE,LAP")) {
        *mask = s[4] ? PART_LAP : 0;
        return 0;
    }
    for (;;) {
        n = strcspn(s, ",");
        if (n == 3 && !strnicmp(s, "LAP", 3)) {
            m |= PART_LAP;
            if (!s[n])
                break;
            s += n + 1;
            continue;
        }
        for (i = 0; i < PART_COUNT; i++)
            if (n == (int)strlen(part_word[i]) && !strnicmp(s, part_word[i], n))
                break;
        if (i == PART_COUNT)
            return -1;
        m |= 1u << i;
        if (!s[n])
            break;
        s += n + 1;
    }
    *mask = m;
    return 0;
}

void parts_text(unsigned mask, char *out)
{
    int i;
    unsigned lap = mask & PART_LAP;

    mask &= PART_ALL;
    if (mask == PART_ALL || !mask) {
        strcpy(out, mask ? "ALL" : "NONE");
        if (lap)
            strcat(out, ",LAP");
        return;
    }
    out[0] = 0;
    for (i = 0; i < PART_COUNT; i++)
        if (mask & (1u << i)) {
            if (out[0])
                strcat(out, ",");
            strcat(out, part_word[i]);
        }
    if (lap)
        strcat(out, out[0] ? ",LAP" : "LAP");
}

int parts_answer(const char *line, unsigned now, unsigned *mask)
{
    unsigned m = 0;
    const char *p = line;
    int none = 0, all = 0, given = 0;

    for (; *p && *p != '\r' && *p != '\n'; p++) {
        if (*p == ' ' || *p == ',' || *p == '\t')
            continue;
        if (*p == '0')
            none = 1;
        else if (*p == 'a' || *p == 'A')
            all = 1;
        else if (*p >= '1' && *p <= '0' + PART_ROWS)
            m |= 1u << (*p - '1');
        else
            return -1;
        given++;
    }
    if ((none || all) && given != 1)
        return -1;
    *mask = !given ? now : all ? PART_ALL | PART_LAP : m;
    return 0;
}

unsigned parts_ext_kb(unsigned long e801, unsigned kb88, unsigned long pages, unsigned xms)
{
    if (e801)
        return e801 > 0xFFFFUL ? 0xFFFFU : (unsigned)e801;
    if (kb88)
        return kb88;
    if (pages > 256 && pages != 0xFFFFFFFFUL) {
        unsigned long kb = pages * 4 - 1024;
        return kb > 0xFFFFUL ? 0xFFFFU : (unsigned)kb;
    }
    return xms;
}

unsigned parts_new_install(unsigned ext_kb, int tb)
{
    return PART_SER | PART_BT | (ext_kb >= PARTS_BIG_KB ? PART_SND | PART_CAM : 0) |
           (tb ? PART_TB : 0);
}

int parts_small_pc(unsigned ext_kb)
{
    return ext_kb < 5120U;
}

int parts_no_load(unsigned ext_kb, unsigned mask)
{
    return (mask & (PART_SND | PART_CAM)) && ext_kb < 7168U;
}

unsigned parts_implied(unsigned mask, int std, int comm, int wapi)
{
    return mask | (std ? PART_SND : 0) | (comm ? PART_SER : 0) | (wapi ? PART_XFER : 0);
}

unsigned parts_present(TEXT *t)
{
    unsigned m = PART_ALL;
    unsigned long v;
    int i;

    for (i = 0; i < PART_COUNT; i++)
        if (ini_number_value(t, part_key[i], &v) && v)
            m &= ~(1u << i);
    return m;
}

const struct ini_switch part_switches[] = {
    { "NOSER", "RdcUsbDosNoSerial", "1", 0 },
    { "NOSND", "RdcUsbDosNoSound", "1", 0 },
    { "NOCAM", "RdcUsbDosNoCamera", "1", 0 },
    { "NOTB", "RdcUsbDosNoTb", "1", 0 },
    { "NOXFER", "RdcUsbDosNoXfer", "1", 0 },
    { "NOBT", "RdcUsbDosNoBt", "1", 0 },
    { NULL, NULL, NULL, 0 }
};

unsigned parts_current(TEXT *t, const char *tail)
{
    unsigned m = t ? parts_present(t) : PART_ALL;
    int i;

    /* the switches are in the parts' own order */
    for (i = 0; i < PART_COUNT; i++)
        if (pkg_has_switch(tail, part_switches[i].name))
            m &= ~(1u << i);
    return m;
}

int parts_write(TEXT *t, TEXT *sample, unsigned mask, int *written)
{
    int i;

    /* a value that is the default is written commented out: the part is loaded */
    for (i = 0; i < PART_COUNT; i++)
        if (ini_set_key(t, sample, part_key[i], mask & (1u << i) ? "0" : "1", written) < 0)
            return -1;
    return 0;
}
