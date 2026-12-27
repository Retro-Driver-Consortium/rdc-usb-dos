/*
 * rdcutrui.c - the full-screen USB Tree's layout, with no DOS call in it (design record
 * 0043, section 5). Shared by RDCUTRFS.EXE, RDCUTR12.EXE and the host test
 * (tests/dostool/tuitest.c).
 *
 * Written new in rdc-usb-dos.
 */
#include <limits.h>
#include <string.h>
#include "rdcutrui.h"

int tu_layout(struct tu_lay *L, int rows, int cols)
{
    if (cols < 40) return -1;
    if (rows < 25) rows = 25;
    if (rows > 60) rows = 60;
    if (cols > 132) cols = 132;
    L->rows = rows;
    L->cols = cols;
    /* the title on the first row, the keys on the last, the panes between; the tree two
       fifths of the width, as RDCUTR16's window has it (record 0024, section 4) */
    L->top = 1;
    L->height = rows - 2;
    L->status_y = rows - 1;
    L->list_x = 0;
    L->list_w = cols * 2 / 5;
    L->sep_x = L->list_w;
    L->det_x = L->sep_x + 1;
    L->det_w = cols - L->det_x;
    return 0;
}

unsigned tu_prefix(char *out, unsigned size, int depth, unsigned more)
{
    int l;
    unsigned n = 0;
    if (!size) return 0;
    for (l = 0; l < depth && l < (int)(sizeof(more) * CHAR_BIT) && n + TU_PREFIX_W < size; l++) {
        const char *p = l == depth - 1 ? ((more & (1U << l)) ? "+- " : "`- ")
                                       : ((more & (1U << l)) ? "|  " : "   ");
        memcpy(out + n, p, TU_PREFIX_W);
        n += TU_PREFIX_W;
    }
    out[n] = 0;
    return n;
}

int tu_folded(const struct tu_fold *f, unsigned long key)
{
    int i;
    for (i = 0; i < f->n; i++)
        if (f->key[i] == key) return 1;
    return 0;
}

int tu_fold_toggle(struct tu_fold *f, unsigned long key)
{
    int i;
    for (i = 0; i < f->n; i++) {
        if (f->key[i] == key) {
            f->key[i] = f->key[--f->n];
            return 0;
        }
    }
    if (f->n >= TU_MAXFOLD) return -1;
    f->key[f->n++] = key;
    return 0;
}

int tu_has_kids(const int *depth, int n, int i)
{
    return i >= 0 && i + 1 < n && depth[i + 1] > depth[i];
}

int tu_shown(int *shown, const int *depth, const unsigned long *key, int n, const struct tu_fold *f)
{
    int i, c = 0, hide = -1;        /* hide: the depth of the folded entry being skipped, or -1 */
    for (i = 0; i < n; i++) {
        if (hide >= 0) {
            if (depth[i] > hide) continue;
            hide = -1;
        }
        shown[c++] = i;
        if (tu_has_kids(depth, n, i) && tu_folded(f, key[i])) hide = depth[i];
    }
    return c;
}

int tu_find_shown(const int *shown, const unsigned long *keys, int n, unsigned long key)
{
    int i;
    for (i = 0; i < n; i++)
        if (keys[shown[i]] == key) return i;
    return -1;
}

int tu_scroll(int top, int sel, int height, int count)
{
    if (height < 1) height = 1;
    if (sel < top) top = sel;
    if (sel >= top + height) top = sel - height + 1;
    if (top > count - height) top = count - height;
    if (top < 0) top = 0;
    return top;
}

/* Treat the segment-sized limit as a terminator so advancing past the last
   supported byte cannot wrap a 16-bit text offset. */
#define TEXT_AT(t, p) ((p) < TU_TEXT_LIMIT ? (t)[p] : '\0')

/* one line of text from p: rendered into out where out is not NULL (width characters and
   a 0); the next line's start into *next and whether it continues a wrapped line into
   *ncont */
static void step(const char *t, unsigned p, unsigned char cont, int width, int tabcol, char *out,
                 unsigned *next, unsigned char *ncont)
{
    int indent = tabcol >= 0 && tabcol < width - width / 3 ? tabcol : 0;
    int col = cont ? indent : 0, sp_col = -1, tabbed = cont, sp_tabbed = 0;
    unsigned sp_at = 0;
    if (out) memset(out, ' ', width);
    for (;;) {
        char ch = TEXT_AT(t, p);
        if (!ch) {
            *next = p;
            *ncont = 0;
            break;
        }
        if (ch == '\r' || ch == '\n') {
            p++;
            if (ch == '\r' && TEXT_AT(t, p) == '\n') p++;
            *next = p;
            *ncont = 0;
            break;
        }
        if (col == width) {
            if (sp_col >= 0) {
                if (out) memset(out + sp_col, ' ', width - sp_col);
                p = sp_at;
                tabbed = sp_tabbed;
            }
            /* A separator at the margin should not start the next wrapped line. */
            while (TEXT_AT(t, p) == ' ') p++;
            if (TEXT_AT(t, p) == '\t') {
                tabbed = 1;
                p++;
            }
            ch = TEXT_AT(t, p);
            if (ch == '\r' || ch == '\n') {
                p++;
                if (ch == '\r' && TEXT_AT(t, p) == '\n') p++;
                tabbed = 0;
            }
            *next = p;
            *ncont = (unsigned char)tabbed;
            break;
        }
        if (ch == '\t') {
            col = col < tabcol ? tabcol : col + 1;
            if (col > width) col = width;
            tabbed = 1;
            p++;
            continue;
        }
        if (ch == ' ' && col >= width * 2 / 3) {
            sp_col = col;
            sp_at = p;
            sp_tabbed = tabbed;
        }
        if (out) out[col] = (unsigned char)ch < 32 ? '.' : ch;
        col++;
        p++;
    }
    if (out) out[width] = 0;
}

static int index_from(const char *text, int width, int tabcol, unsigned *start, unsigned char *cont,
                      int max, unsigned p, unsigned char c)
{
    unsigned nx;
    unsigned char nc;
    int n = 0;
    if (width < 1) return 0;
    while (n < max && TEXT_AT(text, p)) {
        start[n] = p;
        cont[n] = c;
        n++;
        step(text, p, c, width, tabcol, NULL, &nx, &nc);
        if (nx == p) break;             /* nothing taken: cannot happen with width >= 1 */
        p = nx;
        c = nc;
    }
    return n;
}

int tu_index(const char *text, int width, int tabcol, unsigned *start, unsigned char *cont, int max)
{
    return index_from(text, width, tabcol, start, cont, max, 0, 0);
}

int tu_index_tail(const char *text, int width, int tabcol, unsigned *start, unsigned char *cont, int max)
{
    unsigned end = 0, first = 0;
    unsigned char end_cont = 0, first_cont = 0;
    int n = 0;
    if (width < 1 || max < 1) return 0;
    /* Keep the first offset at most max wrapped lines behind the end. The
       log can have more newlines than fit in the pane's line index. */
    while (TEXT_AT(text, end)) {
        step(text, end, end_cont, width, tabcol, NULL, &end, &end_cont);
        if (n < max) n++;
        else step(text, first, first_cont, width, tabcol, NULL, &first, &first_cont);
    }
    return index_from(text, width, tabcol, start, cont, max, first, first_cont);
}

void tu_line(const char *text, unsigned start, unsigned char cont, int width, int tabcol, char *out)
{
    unsigned nx;
    unsigned char nc;
    if (width > 0) step(text, start, cont, width, tabcol, out, &nx, &nc);
    else out[0] = 0;
}

int tu_key(unsigned k, int ask)
{
    unsigned char ch = (unsigned char)(k & 0xFF), sc = (unsigned char)(k >> 8);
    if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
    if (ask) {
        if (ch == 'Y' || ch == '\r') return TU_YES;
        if (ch == 'N' || ch == 27) return TU_NO;
        return TU_NONE;
    }
    if (ch == 0 || ch == 0xE0) {        /* an extended key: by its scan code */
        switch (sc) {
        case 0x48: return TU_UP;
        case 0x50: return TU_DOWN;
        case 0x49: return TU_PGUP;
        case 0x51: return TU_PGDN;
        case 0x47: return TU_HOME;
        case 0x4F: return TU_END;
        case 0x4B: return TU_FOLD;
        case 0x4D: return TU_UNFOLD;
        case 0x53: return TU_EJECT;     /* Delete */
        case 0x3B: return TU_HELP;      /* F1 */
        case 0x3F: return TU_REFRESH;   /* F5 */
        }
        return TU_NONE;
    }
    switch (ch) {
    case '\r': case ' ': return TU_TOGGLE;
    case '\t': return TU_PANE;
    case '-': return TU_FOLD;
    case '+': return TU_UNFOLD;
    case 'R': return TU_REFRESH;
    case 'E': return TU_EJECT;
    case 'L': return TU_LOG;
    case 'S': return TU_SAVE;
    case 'A': return TU_AUTO;
    case '?': return TU_HELP;
    case 'Q': case 27: return TU_QUIT;
    }
    return TU_NONE;
}

int tu_hit(const struct tu_lay *L, int row, int col, int *row_in)
{
    if (col < 0 || col >= L->cols) return TU_HIT_NONE;
    if (row == L->status_y) return TU_HIT_STATUS;
    if (row < L->top || row >= L->top + L->height) return TU_HIT_NONE;
    if (col >= L->list_x && col < L->list_x + L->list_w) {
        if (row_in) *row_in = row - L->top;
        return TU_HIT_LIST;
    }
    if (col >= L->det_x) return TU_HIT_DET;
    return TU_HIT_NONE;
}

unsigned char tu_attr(int role, int mono)
{
    /* monochrome: 07h normal, 0Fh bright, 70h reverse, 01h underlined (an MDA's four) */
    static const unsigned char colour[] = { 0x17, 0x1F, 0x30, 0x70, 0x13, 0x70, 0x4F, 0x17 };
    static const unsigned char mda[] = { 0x07, 0x0F, 0x70, 0x0F, 0x07, 0x70, 0x70, 0x07 };
    if (role < 0 || role > TU_A_MARK) role = TU_A_TEXT;
    return mono ? mda[role] : colour[role];
}

unsigned char tu_mark_attr(unsigned long rgb, int mono)
{
    /* the sixteen text colours as RGB, the nearest by the sum of squares */
    static const unsigned char pal[16][3] = {
        {0, 0, 0}, {0, 0, 170}, {0, 170, 0}, {0, 170, 170}, {170, 0, 0}, {170, 0, 170}, {170, 85, 0}, {170, 170, 170},
        {85, 85, 85}, {85, 85, 255}, {85, 255, 85}, {85, 255, 255}, {255, 85, 85}, {255, 85, 255}, {255, 255, 85}, {255, 255, 255}
    };
    int r = (int)(rgb & 0xFF), g = (int)((rgb >> 8) & 0xFF), b = (int)((rgb >> 16) & 0xFF), i, best = 15;
    long bd = -1;
    if (mono) return 0x0F;
    for (i = 1; i < 16; i++) {          /* not black: the mark stands on the pane's blue */
        long dr = r - pal[i][0], dg = g - pal[i][1], db = b - pal[i][2];
        long d = dr * dr + dg * dg + db * db;
        if (i == 1) continue;           /* nor the pane's own blue */
        if (bd < 0 || d < bd) {
            bd = d;
            best = i;
        }
    }
    return (unsigned char)(0x10 | best);
}

unsigned tu_line_room(unsigned width, unsigned size, unsigned reserved)
{
    if (width >= size) width = size ? size - 1 : 0;
    return width > reserved ? width - reserved : 0;
}

int tu_box(const struct tu_lay *L, int w, int h, int prev_h, int *y, int *x)
{
    if (w < 0) w = 0;
    if (w > L->cols) w = L->cols;
    if (h < prev_h) h = prev_h;
    if (h < 0) h = 0;
    if (h > L->rows) h = L->rows;
    *y = (L->rows - h) / 2;
    *x = (L->cols - w) / 2;
    return h;
}
