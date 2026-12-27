/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of src/installer/rdcscr.c: the restart question and what stays
   on the DOS screen after the full screens (design record 0056). */
#include <stdio.h>
#include <string.h>
#include "rdcscr.h"

static int fails;
#define CHECK(c, what) do { if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)

static const int *keys;
static int nkey, kpos;
static char logbuf[4096], out[512];

static char drawn[SCR_COLS * SCR_ROWS + 1];    /* the last quit question drawn */

static void t_show(const unsigned short *cells)
{
    int i;
    static char now[SCR_COLS * SCR_ROWS + 1];
    for (i = 0; i < SCR_COLS * SCR_ROWS; i++)
        now[i] = (char)(cells[i] & 0xff);
    if (strstr(now, "Quit Setup"))
        strcpy(drawn, now);
}

/* past the typed keys, Enter: a screen that needs more of them ends too */
static int t_key(void)
{
    kpos++;
    return kpos <= nkey ? keys[kpos - 1] : 13;
}

static const struct scr_ops ops = { t_show, t_key };

static int finish(const int *k, int n, int def)
{
    keys = k;
    nkey = n;
    kpos = 0;
    return scr_finish("Setup is complete.", SCR_TAIL, "Restart the computer now?",
                      "Restart now", "Restart later", def);
}

static const char *stays(void)
{
    FILE *f = tmpfile();
    size_t n;
    if (!f)
        return "";
    scr_replay_end(f);
    rewind(f);
    n = fread(out, 1, sizeof(out) - 1, f);
    out[n] = 0;
    fclose(f);
    return out;
}

int main(void)
{
    static const int enter[] = { 13 }, esc[] = { 27 }, later[] = { SK_DOWN, 13 };
    const char *s;
    int i;

    scr_open(&ops, logbuf, sizeof(logbuf), 0, "T");
    CHECK(finish(enter, 1, 0) == 0, "Enter takes the preselected restart");
    CHECK(finish(later, 2, 0) == 1, "the other choice");
    CHECK(finish(esc, 1, 0) == 1, "Esc never restarts");

    CHECK(!strcmp(stays(), ""), "nothing said, nothing left");
    scr_printf("one\n");
    CHECK(!strcmp(stays(), "one\n"), "one line");
    scr_printf("two\n  WARNING: keep me\nthree\n\nfour\nfive\n\n");
    s = stays();
    CHECK(!strcmp(s, "  WARNING: keep me\nfour\nfive\n"), "the warnings and the last two lines");
    scr_printf("  WARNING: A and B are not there: in 386 enhanced\n  mode there is no USB.\n");
    scr_printf("  WARNING: no full stop");
    scr_printf("\n  create C:\\X\nend one\nend two\n");
    s = stays();
    CHECK(strstr(s, "enhanced\n  mode there is no USB.\n  WARNING: no full stop\n") != 0 && !strstr(s, "create"),
          "a warning of two lines stays whole, and nothing of the lines after one");
    scr_printf("  indented before\n");
    scr_printf("  WARNING: the last thing said runs\n  over two lines.\n");
    s = stays();
    CHECK(strstr(s, "runs\n  over two lines.\n") != 0 && !strstr(s, "indented before"),
          "a warning of two lines at the end is the last two lines");
    for (i = 0; i < 1000; i++)
        scr_printf("line %d\n", i);
    scr_printf("last");
    CHECK(!strcmp(stays(), "line 999\nlast\n"), "after the buffer turned over, no line break at the end");
    {
        static const int quit[] = { 27, 'y' };
        static const char *const hello[] = { "Welcome." };
        keys = quit;
        nkey = 2;
        kpos = 0;
        CHECK(!scr_welcome(hello, 1) && strstr(drawn, "without changing anything?") != 0, "the quit question");
        scr_put_back();
        kpos = 0;
        CHECK(!scr_welcome(hello, 1) && strstr(drawn, "Quit Setup now? What was put back stays.") != 0,
              "the quit question after files were put back");
    }
    scr_close();
    printf("%s\n", fails ? "scrtest: FAILED" : "scrtest: passed");
    return fails ? 1 : 0;
}
