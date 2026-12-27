/* Host test of the DOS Tree's text layout and input (design record 0043, section 7). */
#include <stdio.h>
#include <string.h>
#include "rdcutrui.h"

static int checks, fails;

static void ck(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

static void layout(void)
{
    struct tu_lay l;
    int row = -1;
    ck(tu_layout(&l, 25, 80) == 0 && l.rows == 25 && l.cols == 80 &&
       l.top == 1 && l.height == 23 && l.status_y == 24, "80x25 rows");
    ck(l.list_x == 0 && l.list_w == 32 && l.sep_x == 32 && l.det_x == 33 && l.det_w == 47,
       "80x25 columns");
    ck(tu_layout(&l, 50, 80) == 0 && l.height == 48 && l.status_y == 49, "80x50");
    ck(tu_layout(&l, 25, 40) == 0 && l.list_w == 16 && l.det_w == 23, "40x25");
    ck(tu_layout(&l, 60, 39) == -1 && l.rows == 25 && l.cols == 40 && l.status_y == 24,
       "39 columns refused without changing the old layout");
    ck(tu_layout(&l, 25, 132) == 0 && l.list_w == 52 && l.det_w == 79, "132 columns");
    ck(tu_hit(&l, 0, 0, NULL) == TU_HIT_NONE, "title");
    ck(tu_hit(&l, 1, 51, &row) == TU_HIT_LIST && row == 0, "first entry");
    ck(tu_hit(&l, 23, 0, &row) == TU_HIT_LIST && row == 22, "last usable row");
    ck(tu_hit(&l, 1, 52, NULL) == TU_HIT_NONE, "divider");
    ck(tu_hit(&l, 1, 53, NULL) == TU_HIT_DET, "details");
    ck(tu_hit(&l, 24, 131, NULL) == TU_HIT_STATUS, "status");
    ck(tu_hit(&l, 24, 132, NULL) == TU_HIT_NONE, "past status");
    ck(tu_hit(&l, 25, 50, NULL) == TU_HIT_NONE, "below screen");
    ck(tu_hit(&l, 4, -1, NULL) == TU_HIT_NONE, "left of screen");
    ck(tu_line_room(80, 132, 22) == 58 && tu_line_room(l.cols, 132, 22) == 109,
       "report prompt fits both the status row and the buffer");
    ck(tu_line_room(40, 10, 22) == 0 && tu_line_room(40, 0, 22) == 0,
       "no room after a prompt wider than the buffer");
}

static void boxes(void)
{
    struct tu_lay l;
    int x, y, h, prev_x, prev_y, prev_h;
    tu_layout(&l, 25, 80);
    prev_h = tu_box(&l, 64, 9, 0, &prev_y, &prev_x);
    ck(prev_h == 9 && prev_y == 8 && prev_x == 8, "centred question box");
    h = tu_box(&l, 64, 6, prev_h, &y, &x);
    ck(h == prev_h && y == prev_y && x == prev_x, "short answer covers question box");
    h = tu_box(&l, 64, 10, prev_h, &y, &x);
    ck(h == 10 && x == prev_x && y <= prev_y && y + h >= prev_y + prev_h,
       "long answer covers question box");
    h = tu_box(&l, -100, -50, -10, &y, &x);
    ck(h == 0 && x == 40 && y == 12, "negative box sizes are clipped to zero");
}

static void tree(void)
{
    static const int depth[] = {0, 1, 2, 3, 2, 1, 0, 1};
    static const unsigned long key[] = {1, 2, 3, 4, 5, 6, 7, 8};
    struct tu_fold f = {0};
    int shown[8], n, i;
    char line[64];
    ck(tu_prefix(line, sizeof(line), 0, 0) == 0 && !line[0], "root prefix");
    ck(tu_prefix(line, sizeof(line), 3, 5) == 9 && !strcmp(line, "|     +- "), "continuing prefix");
    ck(tu_prefix(line, sizeof(line), 2, 1) == 6 && !strcmp(line, "|  `- "), "last child prefix");
    ck(tu_prefix(line, 6, 2, 1) == 3 && !strcmp(line, "|  "), "short prefix buffer");
    ck(tu_prefix(line, 0, 2, 1) == 0 && !strcmp(line, "|  "), "zero prefix buffer");
    ck(!tu_has_kids(depth, 8, -1) && !tu_has_kids(depth, 8, 7), "leaf outside or at end");
    ck(tu_has_kids(depth, 8, 1) && !tu_has_kids(depth, 8, 3), "hub and leaf");
    ck(tu_fold_toggle(&f, 3) == 0 && tu_folded(&f, 3), "fold inner hub");
    n = tu_shown(shown, depth, key, 8, &f);
    ck(n == 7 && shown[2] == 2 && shown[3] == 4 && shown[6] == 7, "inner fold hides only descendants");
    ck(tu_fold_toggle(&f, 2) == 0, "fold outer hub");
    n = tu_shown(shown, depth, key, 8, &f);
    ck(n == 5 && shown[1] == 1 && shown[2] == 5 && shown[3] == 6 && shown[4] == 7,
       "outer fold keeps sibling and second controller");
    ck(tu_fold_toggle(&f, 2) == 0 && !tu_folded(&f, 2) &&
       tu_shown(shown, depth, key, 8, &f) == 7, "unfold outer hub keeps nested fold");
    ck(tu_fold_toggle(&f, 3) == 0 && tu_shown(shown, depth, key, 8, &f) == 8, "unfold all");
    for (i = 0; i < TU_MAXFOLD; i++)
        if (tu_fold_toggle(&f, (unsigned long)i)) break;
    ck(i == TU_MAXFOLD && tu_fold_toggle(&f, TU_MAXFOLD) == -1 && f.n == TU_MAXFOLD, "fold list full");
    ck(tu_fold_toggle(&f, 0) == 0 && tu_fold_toggle(&f, TU_MAXFOLD) == 0, "unfold from full list");
    {
        static const int visible[] = {1, 2};
        static const unsigned long keys[] = {1, 0xFFFEUL, 7};
        ck(tu_find_shown(visible, keys, 2, 0xFFFEUL) == 0, "driver entry has a real selection key");
        ck(tu_find_shown(visible, keys, 2, 0xFFFFFFFFUL) == -1 &&
           tu_find_shown(visible, keys, 2, 1) == -1, "absent and hidden keys do not match");
    }
    ck(tu_scroll(8, 8, 4, 20) == 8 && tu_scroll(8, 8, 4, 9) == 5,
       "retain details scroll on refresh or clamp to the new end");
    ck(tu_scroll(2, 1, 4, 9) == 1, "scroll up");
    ck(tu_scroll(0, 4, 4, 9) == 1, "scroll down");
    ck(tu_scroll(0, 8, 4, 9) == 5, "scroll to end");
    ck(tu_scroll(5, 0, 4, 9) == 0, "scroll to start");
    ck(tu_scroll(3, 2, 4, 3) == 0 && tu_scroll(3, 0, 4, 0) == 0, "short and empty list");
}

static void wrapped(const char *text, int width, int tabcol, const char *const *expected, int n)
{
    unsigned start[12];
    unsigned char cont[12];
    char line[32];
    int got = tu_index(text, width, tabcol, start, cont, 12), i;
    ck(got == n, "line count");
    for (i = 0; i < got && i < n; i++) {
        tu_line(text, start[i], cont[i], width, tabcol, line);
        if (strcmp(line, expected[i])) printf("  got [%s], expected [%s]\n", line, expected[i]);
        ck(!strcmp(line, expected[i]), "rendered line");
    }
}

static void text(void)
{
    static const char *const breaks[] = {"A   ", "B   ", "C   ", "    ", "D   "};
    static const char *const word[] = {"abcdef  ", "ghi     ", "j       "};
    static const char *const wide[] = {"abcd", "efgh", "ij  "};
    static const char *const tab[] = {"a   b     ", "abcd e    "};
    static const char *const indented[] = {"a   bcdefg", "    hijk  ", "m         "};
    static const char *const margin[] = {"abcd", "ef  ", "gh  "};
    static const char *const far_tab[] = {"a   ", "b   "};
    static const char *const negative_tab[] = {"a bc", "defg", "h   "};
    static char long_text[TU_TEXT_LIMIT + 3UL];
    unsigned start[2];
    unsigned char cont[2];
    char line[11];
    wrapped("A\r\nB\nC\r\r\nD\r\n", 4, 0, breaks, 5);
    wrapped("abcdef ghi\nj", 8, 0, word, 3);
    wrapped("abcdefghij", 4, 0, wide, 3);
    wrapped("a\tb\nabcd\te", 10, 4, tab, 2);
    wrapped("a\tbcdefghijk\rm", 10, 4, indented, 3);
    wrapped("abcd  ef\r\ngh", 4, 0, margin, 3);
    wrapped("a\tb", 4, 24, far_tab, 2);
    wrapped("a\tbcdefgh", 4, -8, negative_tab, 3);
    ck(tu_index("", 5, 0, start, cont, 2) == 0, "empty input");
    ck(tu_index("a\nb\nc", 5, 0, start, cont, 2) == 2 && start[1] == 2, "max lines");
    ck(tu_index("a", 0, 0, start, cont, 2) == 0, "zero width");
    ck(tu_index_tail("a\nb\nc", 5, 0, start, cont, 2) == 2 && start[0] == 2 && start[1] == 4,
       "tail retains newest lines");
    ck(tu_index_tail("a\tbcdefghijk\rm", 10, 4, start, cont, 2) == 2 && cont[0] && !cont[1],
       "tail preserves continuation");
    tu_line("a\tbcdefghijk\rm", start[0], cont[0], 10, 4, line);
    ck(!strcmp(line, "    hijk  "), "tail continuation renders");
    ck(tu_index_tail("", 10, 4, start, cont, 2) == 0, "empty tail");
    memset(long_text, '\n', TU_TEXT_LIMIT - 2);
    memcpy(long_text + TU_TEXT_LIMIT - 2, "a\r\nX", 5);
    ck(tu_index_tail(long_text, 4, 0, start, cont, 2) == 2 &&
       start[0] == TU_TEXT_LIMIT - 3 && start[1] == TU_TEXT_LIMIT - 2,
       "tail stops at the 16-bit text limit even in a larger host buffer");
    tu_line(long_text, start[1], cont[1], 4, 0, line);
    ck(!strcmp(line, "a   "), "render the last visible line at the text limit");
    tu_line(long_text, TU_TEXT_LIMIT, 0, 4, 0, line);
    ck(!strcmp(line, "    "), "an offset at the limit reads as end of text");
    memcpy(long_text + TU_TEXT_LIMIT - 5, "abcd X", 7);
    ck(tu_index_tail(long_text, 4, 0, start, cont, 1) == 1 &&
       start[0] == TU_TEXT_LIMIT - 5, "skip spaces at the right margin without crossing the limit");
}

static void input(void)
{
    static const struct { unsigned k; int cmd; } keys[] = {
        {0x4800, TU_UP}, {0x50E0, TU_DOWN}, {0x4900, TU_PGUP}, {0x5100, TU_PGDN},
        {0x4700, TU_HOME}, {0x4F00, TU_END}, {0x4B00, TU_FOLD}, {0x4D00, TU_UNFOLD},
        {0x5300, TU_EJECT}, {0x3B00, TU_HELP}, {0x3F00, TU_REFRESH}, {0x3C00, TU_NONE},
        {'\r', TU_TOGGLE}, {' ', TU_TOGGLE}, {'\t', TU_PANE}, {'-', TU_FOLD}, {'+', TU_UNFOLD},
        {'r', TU_REFRESH}, {'E', TU_EJECT}, {'l', TU_LOG}, {'S', TU_SAVE}, {'a', TU_AUTO},
        {'?', TU_HELP}, {'Q', TU_QUIT}, {27, TU_QUIT}, {'X', TU_NONE}
    };
    unsigned i;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        ck(tu_key(keys[i].k, 0) == keys[i].cmd, "command key");
    ck(tu_key('y', 1) == TU_YES, "confirm Y");
    ck(tu_key('\r', 1) == TU_YES, "confirm Enter");
    ck(tu_key('N', 1) == TU_NO, "confirm N");
    ck(tu_key(27, 1) == TU_NO, "confirm Escape");
    ck(tu_key('Q', 1) == TU_NONE && tu_key(0x5300, 1) == TU_NONE, "other confirmation keys");
}

static void attributes(void)
{
    unsigned long i;
    ck(tu_attr(TU_A_TEXT, 0) == 0x17 && tu_attr(TU_A_SEL, 0) == 0x30 &&
       tu_attr(TU_A_BOX, 0) == 0x4F, "colour roles");
    ck(tu_attr(TU_A_TEXT, 1) == 0x07 && tu_attr(TU_A_SEL, 1) == 0x70 &&
       tu_attr(TU_A_TITLE, 1) == 0x0F, "monochrome roles");
    ck(tu_attr(-1, 0) == tu_attr(TU_A_TEXT, 0), "invalid role");
    for (i = 0; i < 0x1000000UL; i += 0x111111UL) {
        unsigned a = tu_mark_attr(i, 0);
        ck((a & 0xF0) == 0x10 && (a & 0x0F) > 1, "mark contrasts with blue");
    }
    ck(tu_mark_attr(0xAA00UL, 0) == 0x12, "green mark");
    ck(tu_mark_attr(0, 1) == 0x0F, "bright monochrome mark");
}

int main(void)
{
    layout();
    boxes();
    tree();
    text();
    input();
    attributes();
    printf("tuitest: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
