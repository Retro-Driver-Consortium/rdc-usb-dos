/*
 * rdcutrui.h - the full-screen USB Tree's layout, with no DOS call in it (design record
 * 0043, section 5): the panes of an 80x25 or 80x50 text screen, the tree's text lines, the
 * entries shown with their branches folded, the list's scrolling, the details' lines
 * wrapped to their pane, the keys and the mouse's clicks as commands, and the colours in
 * colour and monochrome. Shared by RDCUTRFS.EXE (DOS) and RDCUTR12.EXE (Windows 1.0x and
 * 2.x, the tree's text lines), and by the host test, which runs the same code.
 *
 * Written new in rdc-usb-dos.
 */
#ifndef RDCUTRUI_H
#define RDCUTRUI_H

/* the screen's panes (rows and columns from 0) */
struct tu_lay {
    int rows, cols;
    int list_x, list_w;         /* the tree's pane: columns */
    int det_x, det_w;           /* the details' pane */
    int top, height;            /* both panes: the first row and how many rows */
    int sep_x;                  /* the column between them */
    int status_y;               /* the row of the keys and messages */
};

/* the panes of a screen rows x cols (25 or 50 rows of 80 columns; others held to 25..60
   rows and 40..132 columns); 0, or -1 where the screen is too small for both panes */
int tu_layout(struct tu_lay *L, int rows, int cols);

/* the tree's lines of an entry as text: depth levels, three characters each, "|  " or
   "   " above, "+- " or "`- " at the entry's own level; more is a bit per level, set where
   an entry below at that level follows (rdcutrls.c's vlines). Into out (size bytes); its
   length */
#define TU_PREFIX_W 3
unsigned tu_prefix(char *out, unsigned size, int depth, unsigned more);

/* folding: the keys of the entries whose branch is folded */
#define TU_MAXFOLD 64
struct tu_fold {
    unsigned long key[TU_MAXFOLD];
    int n;
};
int tu_folded(const struct tu_fold *f, unsigned long key);
/* folded, or unfolded where it was; 0, or -1 where the list of folded entries is full */
int tu_fold_toggle(struct tu_fold *f, unsigned long key);
/* the entries shown, from the n entries of depth[i] and key[i] in the list's order: an
   entry is shown unless an entry above it of a lesser depth, on its way up, is folded.
   Their indexes into shown (n at most); how many */
int tu_shown(int *shown, const int *depth, const unsigned long *key, int n, const struct tu_fold *f);
/* 1 where entry i of the n has entries below it (the next is deeper) */
int tu_has_kids(const int *depth, int n, int i);
/* a saved key's position in the shown entries, or -1 if absent */
int tu_find_shown(const int *shown, const unsigned long *keys, int n, unsigned long key);

/* the first entry shown in a pane of height rows, so that sel (0..count-1) is in it,
   moved as little as possible from top */
int tu_scroll(int top, int sel, int height, int count);

/* the details' text in lines of at most width characters: a line breaks at CR LF (LF and
   CR alone too) and wraps at width, at a space where one is in the line's last third; a
   TAB pads to column tabcol, or one space past it, and the wrapped part of a line that had
   a TAB starts at tabcol where that leaves about a third of the width for text. Each line's start, into
   start[] and cont[] (at most max); how many lines. Text must be NUL-terminated
   or have at least TU_TEXT_LIMIT readable bytes within one segment. */
#define TU_TEXT_LIMIT 0xFFFFU
int tu_index(const char *text, int width, int tabcol, unsigned *start, unsigned char *cont, int max);
/* The last max wrapped lines, with their original continuation indentation. */
int tu_index_tail(const char *text, int width, int tabcol, unsigned *start, unsigned char *cont, int max);
/* Line k (from the index's start and cont) rendered into out, width characters padded
   with spaces, and a 0. */
void tu_line(const char *text, unsigned start, unsigned char cont, int width, int tabcol, char *out);

/* the commands */
enum tu_cmd {
    TU_NONE, TU_UP, TU_DOWN, TU_PGUP, TU_PGDN, TU_HOME, TU_END, TU_FOLD, TU_UNFOLD, TU_TOGGLE,
    TU_PANE, TU_REFRESH, TU_EJECT, TU_LOG, TU_SAVE, TU_AUTO, TU_HELP, TU_QUIT, TU_YES, TU_NO
};
/* a key as INT 16h function 00h gives it (scan code in the high byte, the character in
   the low byte) as a command; in a question (ask set) only Y, N, Enter and Escape count */
int tu_key(unsigned k, int ask);

/* where a click at row, col falls: TU_HIT_LIST with the list's row (from 0) in *row_in,
   TU_HIT_DET, TU_HIT_STATUS, or TU_HIT_NONE */
enum { TU_HIT_NONE, TU_HIT_LIST, TU_HIT_DET, TU_HIT_STATUS };
int tu_hit(const struct tu_lay *L, int row, int col, int *row_in);

/* the screen's attributes: colour or monochrome (black and white, bright, underline and
   reverse only, as an MDA shows them) */
enum { TU_A_TEXT, TU_A_TITLE, TU_A_SEL, TU_A_SELDIM, TU_A_SEP, TU_A_STATUS, TU_A_BOX, TU_A_MARK };
unsigned char tu_attr(int role, int mono);
/* an entry's mark (rdcutrls.c's node_color, an RGB) as the text attribute nearest it */
unsigned char tu_mark_attr(unsigned long rgb, int mono);

/* characters available after reserving space for fixed text and its terminator */
unsigned tu_line_room(unsigned width, unsigned size, unsigned reserved);

/* a centred box that covers a previous box of the same width and height prev_h;
   returns the new height and gives the top row and left column */
int tu_box(const struct tu_lay *L, int w, int h, int prev_h, int *y, int *x);

#endif
