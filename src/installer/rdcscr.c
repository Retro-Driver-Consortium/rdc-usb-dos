/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The screens of rdcscr.h. Portable C: the DOS side hands in the two calls
   that show the cells and read a key, so that the host test reads the cells
   and types the keys. */
#include <stdarg.h>
#include <string.h>
#include "rdcscr.h"

#define TEXT_COL   5
#define TEXT_W     73
#define OUT_MAX    1200                 /* one printf of the program */
#define LIST_ROWS  11                   /* rows of a list shown at once */

static const struct scr_ops *ops;
static char *lg;
static unsigned lgsize, lgn;
static unsigned long lgbase;            /* characters that left the buffer */
static const char *title;
static unsigned short cv[SCR_COLS * SCR_ROWS];
static unsigned char a_body, a_title, a_status, a_sel, a_dim;

void scr_open(const struct scr_ops *o, char *log, unsigned logsize, int mono, const char *t)
{
    ops = o;
    lg = log;
    lgsize = logsize;
    lgn = 0;
    lgbase = 0;
    title = t;
    a_body = mono ? 0x07 : 0x1f;
    a_title = mono ? 0x0f : 0x1f;
    a_status = 0x70;
    a_sel = 0x70;
    a_dim = mono ? 0x07 : 0x17;
}

void scr_close(void)
{
    ops = 0;
}

int scr_active(void)
{
    return ops != 0;
}

/* ---------------------------------------------------------------- the captured output */

static void log_add(const char *s)
{
    for (; *s; s++) {
        if (*s == '\r')
            continue;
        if (lgn == lgsize) {
            /* the oldest lines go, a quarter of the buffer at a time */
            unsigned cut = lgsize / 4;
            while (cut < lgn && lg[cut - 1] != '\n')
                cut++;
            memmove(lg, lg + cut, lgn - cut);
            lgn -= cut;
            lgbase += cut;
        }
        lg[lgn++] = *s;
    }
}

/* A line break inside one warning: a break on the screen and at DOS, and no
   end of the line for scr_replay_end. */
#define SOFT '\001'

static int capture(const char *fmt, va_list ap)
{
    static char out[OUT_MAX];
    char *p;
#ifdef __WATCOMC__
    _vbprintf(out, sizeof(out), fmt, ap);
#else
    vsprintf(out, fmt, ap);
#endif
    if (!strncmp(out, "  WARNING:", 10))
        for (p = out; *p; p++)
            if (*p == '\n' && p[1])
                *p = SOFT;
    log_add(out);
    return (int)strlen(out);
}

int scr_vprintf(const char *fmt, va_list ap)
{
    return ops ? capture(fmt, ap) : vprintf(fmt, ap);
}

int scr_printf(const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = ops ? capture(fmt, ap) : vprintf(fmt, ap);
    va_end(ap);
    return n;
}

int scr_fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = ops && f == stdout ? capture(fmt, ap) : vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

unsigned long scr_mark(void)
{
    return lgbase + lgn;
}

void scr_replay(unsigned long from, FILE *f)
{
    unsigned i = from <= lgbase ? 0 : (unsigned)(from - lgbase);
    for (; i < lgn; i++)
        fputc(lg[i] == SOFT ? '\n' : lg[i], f);
}

/* What stays on the DOS screen after the full screens: each warning and the
   last two lines that are not blank. */
void scr_replay_end(FILE *f)
{
    unsigned i, e, from = lgn;
    int left = 2;
    for (i = lgn; i && left > 0; ) {
        for (e = i; i && lg[i - 1] != '\n' && lg[i - 1] != SOFT; i--)
            ;
        if (e > i) {
            from = i;
            left--;
        }
        if (i)
            i--;
    }
    /* a warning is printed whole or not at all: back to where its line starts */
    while (from && from < lgn && lg[from - 1] != '\n')
        from--;
    for (i = 0; i < lgn; i = e + 1) {
        unsigned w;
        for (e = i; e < lgn && lg[e] != '\n'; e++)
            ;
        for (w = i; w + 8 <= e && memcmp(lg + w, "WARNING:", 8); w++)
            ;
        if (e > i && (i >= from || w + 8 <= e)) {
            for (w = i; w < e; w++)
                fputc(lg[w] == SOFT ? '\n' : lg[w], f);
            fputc('\n', f);
        }
    }
}

/* ---------------------------------------------------------------- wrapping */

/* The next line of at most w columns of text[*pos..len): its start and
   length. A longer line breaks after the last blank that fits. */
static int wrap(const char *text, unsigned len, unsigned *pos, unsigned w,
                unsigned *start, unsigned *n)
{
    unsigned p = *pos, e, cut;
    if (p >= len)
        return 0;
    for (e = p; e < len && text[e] != '\n' && text[e] != SOFT && e - p < w; e++)
        ;
    *start = p;
    if (e >= len || text[e] == '\n' || text[e] == SOFT) {
        *n = e - p;
        *pos = e + 1;
        return 1;
    }
    for (cut = e; cut > p && text[cut] != ' '; cut--)
        ;
    if (cut == p) {
        *n = e - p;
        *pos = e;
    } else {
        *n = cut - p;
        *pos = cut + 1;
    }
    return 1;
}

/* ---------------------------------------------------------------- drawing */

static void cell(int col, int row, int ch, unsigned char attr)
{
    if (col >= 0 && col < SCR_COLS && row >= 0 && row < SCR_ROWS)
        cv[row * SCR_COLS + col] = (unsigned short)((attr << 8) | (ch & 0xff));
}

static void textn(int col, int row, const char *s, unsigned n, unsigned char attr)
{
    unsigned i;
    for (i = 0; i < n && s[i]; i++)
        cell(col + (int)i, row, (unsigned char)s[i], attr);
}

static void text(int col, int row, const char *s, unsigned char attr)
{
    textn(col, row, s, SCR_COLS, attr);
}

static void fill(int col, int row, int w, int ch, unsigned char attr)
{
    int i;
    for (i = 0; i < w; i++)
        cell(col + i, row, ch, attr);
}

/* Wrapped text from row, at most max lines; the lines used. */
static int para(int col, int row, const char *s, int w, int max, unsigned char attr)
{
    unsigned pos = 0, st, n, len = (unsigned)strlen(s);
    int used = 0;
    while (used < max && wrap(s, len, &pos, (unsigned)w, &st, &n))
        textn(col, row + used++, s + st, n, attr);
    return used;
}

static void frame(const char *status)
{
    int r;
    for (r = 0; r < SCR_ROWS; r++)
        fill(0, r, SCR_COLS, ' ', a_body);
    text(1, 0, title, a_title);
    fill(0, 1, (int)strlen(title) + 2, 0xcd, a_body);
    fill(0, SCR_ROWS - 1, SCR_COLS, ' ', a_status);
    text(1, SCR_ROWS - 1, status, a_status);
}

static void box(int col, int row, int w, int h)
{
    int r;
    for (r = 0; r < h; r++) {
        fill(col, row + r, w, r == 0 || r == h - 1 ? 0xcd : ' ', a_body);
        cell(col, row + r, r == 0 ? 0xc9 : r == h - 1 ? 0xc8 : 0xba, a_body);
        cell(col + w - 1, row + r, r == 0 ? 0xbb : r == h - 1 ? 0xbc : 0xba, a_body);
    }
}

static void choice_line(int col, int row, const char *s, int marked)
{
    int w = (int)strlen(s) + 4;
    fill(col, row, w, ' ', marked ? a_sel : a_body);
    text(col + 2, row, s, marked ? a_sel : a_body);
}

static int getkey(void)
{
    int k;
    ops->show(cv);
    k = ops->key();
    return k == 3 ? 27 : k;
}

static void help(const char *const *lines, int n)
{
    static unsigned short save[SCR_COLS * SCR_ROWS];
    int i;
    memcpy(save, cv, sizeof(cv));
    box(5, 5, 70, n + 6);
    text(8, 6, "Help", a_body);
    for (i = 0; i < n; i++)
        text(8, 8 + i, lines[i], a_body);
    text(8, 9 + n, "Press any key to close.", a_body);
    fill(0, SCR_ROWS - 1, SCR_COLS, ' ', a_status);
    text(1, SCR_ROWS - 1, "Press any key.", a_status);
    getkey();
    memcpy(cv, save, sizeof(cv));
}

static int put_back;            /* an interrupted run was put back: quitting keeps that */

void scr_put_back(void)
{
    put_back = 1;
}

/* 1 when the user quits. */
static int quit_asked(void)
{
    static unsigned short save[SCR_COLS * SCR_ROWS];
    int sel = 1, k;
    memcpy(save, cv, sizeof(cv));
    for (;;) {
        box(10, 8, 52, 7);
        text(13, 9, put_back ? "Quit Setup now? What was put back stays." :
             "Quit Setup without changing anything?", a_body);
        choice_line(17, 11, "Yes", sel == 0);
        choice_line(17, 12, "No", sel == 1);
        fill(0, SCR_ROWS - 1, SCR_COLS, ' ', a_status);
        text(1, SCR_ROWS - 1, "UP/DOWN=Change   ENTER=Choose   ESC=Go back", a_status);
        k = getkey();
        if (k == SK_UP || k == SK_DOWN)
            sel = !sel;
        else if (k == 'y' || k == 'Y')
            return 1;
        else if (k == 13 && !sel)
            return 1;
        else if (k == 13 || k == 27 || k == 'n' || k == 'N') {
            memcpy(cv, save, sizeof(cv));
            return 0;
        }
    }
}

/* ---------------------------------------------------------------- screens */

int scr_welcome(const char *const *lines, int n)
{
    static const char *const h[] = { "ENTER goes on. ESC asks whether to quit Setup.",
                                     "",
                                     "Start Setup with /PLAIN for plain text without these screens." };
    int i, k;
    for (;;) {
        frame("ENTER=Next   ESC=Quit   F1=Help");
        for (i = 0; i < n; i++)
            text(3, 3 + i, lines[i], a_body);
        k = getkey();
        if (k == 13)
            return 1;
        if (k == SK_F1)
            help(h, 3);
        else if (k == 27 && quit_asked())
            return 0;
    }
}

/* The output in rows y to y + h - 1 from line top. */
static void show_log(int y, int h, int top)
{
    unsigned pos = 0, st, n;
    int line = 0;
    while (line < top + h && wrap(lg, lgn, &pos, TEXT_W, &st, &n)) {
        if (line >= top)
            textn(TEXT_COL, y + line - top, lg + st, n, a_body);
        line++;
    }
}

/* The lines of the output, and the line holding the position from. */
static int log_lines(unsigned long from, int *first)
{
    unsigned pos = 0, st, n;
    int line = 0;
    *first = -1;
    while (wrap(lg, lgn, &pos, TEXT_W, &st, &n)) {
        if (*first < 0 && from != SCR_TAIL && lgbase + st >= from)
            *first = line;
        line++;
    }
    return line;
}

/* The shared body of the question, the finish and the notice screens. */
static int page(const char *heading, unsigned long from, const char *question,
                const char *first, const char *second, int def, int may_quit)
{
    static const char *const h[] = { "UP and DOWN change the marked choice, ENTER takes it.",
                                     "PAGE UP and PAGE DOWN scroll the text." };
    int y = heading ? 5 : 3, qrow, qlines = 1, count, top, max, mark, sel = def, k, h_text, used;
    const char *status;
    if (question) {
        unsigned pos = 0, st, n, len = (unsigned)strlen(question);
        for (qlines = 0; qlines < 5 && wrap(question, len, &pos, 74, &st, &n); qlines++)
            ;
    }
    qrow = 17 - qlines;
    count = log_lines(from, &mark);
    h_text = (question ? qrow - 1 : 20) - y;
    max = count > h_text ? count - h_text : 0;
    if (from == SCR_TAIL || mark < 0)
        top = max;
    else
        top = mark;
    if (top > max)
        max = top;
    for (;;) {
        if (!question)
            status = max ? "PGUP/PGDN=Scroll   ENTER=Leave" : "ENTER=Leave";
        else if (may_quit)
            status = "UP/DOWN=Change   PGUP/PGDN=Scroll   ENTER=Choose   ESC=Cancel   F1=Help";
        else
            status = max ? "UP/DOWN=Change   PGUP/PGDN=Scroll   ENTER=Choose   F1=Help" :
                           "UP/DOWN=Change   ENTER=Choose   F1=Help";
        frame(status);
        if (heading)
            text(3, 3, heading, a_body);
        show_log(y, h_text, top);
        used = count - top < h_text ? count - top : h_text;
        if (question) {
            int q = y + used + 2 < qrow ? y + used + 2 : qrow;
            para(3, q, question, 74, qlines, a_body);
            choice_line(8, q + qlines + 1, first, sel == 0);
            choice_line(8, q + qlines + 2, second, sel == 1);
        } else {
            int q = y + used + 2 < 20 ? y + used + 2 : 20;
            text(3, q, "Press ENTER to leave Setup.", a_body);
        }
        k = getkey();
        /* Under a heading, text longer than the screen is not agreed to
           unseen: Enter or Y on the first choice (Yes, Restart now) shows its
           next page first. */
        if (heading && question && top < max &&
            ((k == 13 && !sel) || (may_quit && (k == 'y' || k == 'Y'))))
            k = SK_PGDN;
        if (k == SK_PGUP)
            top = top > h_text ? top - h_text : 0;
        else if (k == SK_PGDN)
            top = top + h_text < max ? top + h_text : max;
        else if (!question) {
            if (k == 13 || k == 27)
                return 0;
            if (k == SK_UP && top)
                top--;
            else if (k == SK_DOWN && top < max)
                top++;
        } else if (k == SK_UP || k == SK_DOWN)
            sel = !sel;
        else if (k == 13)
            return sel;
        else if (k == SK_F1)
            help(h, 2);
        else if (may_quit && (k == 'y' || k == 'Y'))
            return 0;
        else if (may_quit && (k == 'n' || k == 'N'))
            return 1;
        else if (k == 27) {
            if (!may_quit)
                return 1;       /* the second choice: No, Restart later */
            if (quit_asked())
                return -1;
        }
    }
}

int scr_question(const char *heading, const char *question, int def, unsigned long from)
{
    int r = page(heading, from, question, "Yes", "No", def ? 0 : 1, 1);
    return r < 0 ? -1 : r == 0;
}

int scr_finish(const char *heading, unsigned long from, const char *question,
               const char *first, const char *second, int def)
{
    return page(heading, from, question, first, second, def, 0);
}

void scr_notice(const char *heading, unsigned long from)
{
    page(heading, from, 0, 0, 0, 0, 0);
}

int scr_menu(const char *heading, const char *above, const struct scr_row *rows, int n, int *cur,
             const char *footer, const char *msg)
{
    static const char *const h[] = { "UP and DOWN move the bar. SPACE selects or clears the marked",
                                     "row. ENTER goes on. ESC cancels Setup.",
                                     "The line at the bottom describes the marked row.",
                                     "",
                                     "Start Setup with /PLAIN for plain text without this screen." };
    char m[5];
    int i, k, y, top, shown;
    if (n > SCR_MAX_ROWS)
        n = SCR_MAX_ROWS;
    if (*cur < 0 || *cur >= n)
        *cur = 0;
    for (;;) {
        frame("UP/DOWN=Move   SPACE=Select   ENTER=Next   ESC=Cancel   F1=Help");
        text(3, 3, heading, a_body);
        y = 4;
        if (above) {
            text(3, 5, above, a_body);
            y = 6;
        }
        if (above || n < LIST_ROWS)
            y++;
        shown = n < LIST_ROWS ? n : LIST_ROWS;
        top = *cur < shown ? 0 : *cur - shown + 1;
        for (i = top; i < top + shown; i++) {
            unsigned char a = i == *cur ? a_sel : rows[i].mark == '-' ? a_dim : a_body;
            m[0] = '[';
            m[1] = rows[i].mark;
            m[2] = ']';
            m[3] = ' ';
            m[4] = 0;
            if (i == *cur)
                fill(2, y + i - top, 66, ' ', a);
            text(3, y + i - top, m, a);
            text(7, y + i - top, rows[i].label, a);
        }
        y += shown + 1;
        if (footer)
            y += para(3, y, footer, 76, 2, a_body) + 1;
        if (msg)
            para(3, y, msg, 74, 20 - y, a_body);
        if (rows[*cur].desc)
            para(3, 21, rows[*cur].desc, 74, 3, a_body);
        k = getkey();
        if (k == SK_UP)
            *cur = *cur ? *cur - 1 : n - 1;
        else if (k == SK_DOWN)
            *cur = *cur + 1 < n ? *cur + 1 : 0;
        else if (k == ' ' && rows[*cur].mark != '-' && rows[*cur].mark != '*')
            return *cur;
        else if (k == 13)
            return SCR_NEXT;
        else if (k == SK_F1)
            help(h, 5);
        else if (k == 27 && quit_asked())
            return SCR_QUIT;
    }
}

void scr_progress(const char *heading, const char *line, unsigned long from, int done, int total)
{
    char num[32];
    int i, fillw, count, first;
    frame("Please wait.");
    text(3, 3, heading, a_body);
    if (line) {
        textn(TEXT_COL, 6, line, TEXT_W, a_body);
    } else {
        /* the last lines of what was said since the work began */
        count = log_lines(from, &first);
        if (first < 0)
            first = count;
        if (count - first > 14)
            first = count - 14;
        show_log(5, count - first, first);
    }
    if (total > 0) {
        int y = line ? 8 : 21;
        if (done > total)
            done = total;
        fillw = (int)(48L * done / total);
        text(TEXT_COL, y, "[", a_body);
        for (i = 0; i < 48; i++)
            cell(TEXT_COL + 1 + i, y, i < fillw ? '#' : '.', a_body);
        text(TEXT_COL + 49, y, "]", a_body);
        sprintf(num, "%d of %d", done, total);
        text(TEXT_COL + 53, y, num, a_body);
    }
    ops->show(cv);
}

void scr_wait(const char *heading, const char *s, int left, int total)
{
    char num[32];

    frame("");
    text(3, 3, heading, a_body);
    para(3, 5, s, 74, 8, a_body);
    sprintf(num, "%d of %d seconds left ", left, total);
    text(3, 15, num, a_body);
    ops->show(cv);
}

int scr_input(const char *heading, const char *prompt, const char *below, char *buf, int max)
{
    int n = 0, k;
    buf[0] = 0;
    for (;;) {
        frame("ENTER=Next   ESC=Leave it");
        if (heading)
            text(3, 3, heading, a_body);
        para(3, heading ? 5 : 3, prompt, 74, 2, a_body);
        fill(8, 8, max + 1, ' ', a_sel);
        text(8, 8, buf, a_sel);
        cell(8 + n, 8, '_', a_sel);
        if (below)
            para(3, 10, below, 74, 4, a_body);
        k = getkey();
        if (k == 13)
            return 1;
        if (k == 27) {
            buf[0] = 0;
            return 0;
        }
        if (k == 8 && n)
            buf[--n] = 0;
        else if (k > 32 && k < 127 && n + 1 < max) {
            buf[n++] = (char)k;
            buf[n] = 0;
        }
    }
}
