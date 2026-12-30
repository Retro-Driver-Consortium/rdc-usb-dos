/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The full-screen text interface of the DOS installers (rdc-winhid record
   0043): screens drawn into 80 by 25 cells, and the captured output of the
   program. No DOS call here; rdcscrd.c is the DOS side. Taken from
   rdc-winhid. */
#ifndef RDCSCR_H
#define RDCSCR_H

#include <stdarg.h>
#include <stdio.h>

#define SCR_COLS 80
#define SCR_ROWS 25
#define SCR_MAX_ROWS 16                 /* rows of one list */

/* Keys: characters as they are (13 Enter, 27 Esc, 32 Space, 3 Ctrl+C,
   8 Backspace), the others above 255. */
enum { SK_UP = 0x100, SK_DOWN, SK_PGUP, SK_PGDN, SK_F1 };

struct scr_ops {
    void (*show)(const unsigned short *cells);  /* character in the low byte */
    int (*key)(void);                           /* waits */
};

struct scr_row {
    char mark;                  /* 'x', ' ', '-', '*' as the plain lists show it */
    const char *label;
    const char *desc;           /* shown at the bottom while the row is marked */
};

/* Results of scr_menu besides a row number. */
#define SCR_NEXT  (-1)
#define SCR_QUIT  (-2)

/* log holds the captured output; the screens stay up until scr_close. */
void scr_open(const struct scr_ops *ops, char *log, unsigned logsize, int mono, const char *title);
void scr_close(void);
int scr_active(void);

/* printf and fprintf of the program: without screens they are vprintf and
   vfprintf; with screens, stdout is captured. */
int scr_printf(const char *fmt, ...);
int scr_fprintf(FILE *f, const char *fmt, ...);
int scr_vprintf(const char *fmt, va_list ap);

/* A position in the captured output, and the output from one, plain. */
unsigned long scr_mark(void);
void scr_replay(unsigned long from, FILE *f);
void scr_put_back(void);                /* the quit question says so from now on */
void scr_replay_end(FILE *f);           /* the warnings and the last two lines */
#define SCR_TAIL 0xffffffffUL          /* show the end of the output */

/* The first screen: 1 go on, 0 quit. */
int scr_welcome(const char *const *lines, int n);
/* The output from a mark and a yes or no question: 1, 0, or -1 quit.
   heading may be NULL. */
int scr_question(const char *heading, const char *question, int def, unsigned long from);
/* The same without the quit question of Esc, two choices of any text:
   the number chosen. */
int scr_finish(const char *heading, unsigned long from, const char *question,
               const char *first, const char *second, int def);
/* The output from a mark and "Press ENTER to leave Setup." */
void scr_notice(const char *heading, unsigned long from);
/* A list: a row number for Space on a row that is not '-' or '*', SCR_NEXT,
   or SCR_QUIT after the user confirmed. cur keeps the bar. footer is a line
   under the rows, msg a message of the program; both may be NULL. */
int scr_menu(const char *heading, const char *above, const struct scr_row *rows, int n, int *cur,
             const char *footer, const char *msg);
/* A line of what is being done, or with line NULL the output from a mark,
   and a bar; no key. */
void scr_progress(const char *heading, const char *line, unsigned long from, int done, int total);
/* A question that a timed key answers, drawn with the seconds left; no key is read. */
void scr_wait(const char *heading, const char *text, int left, int total);
/* A line typed by the user: 1, or 0 for Esc. */
int scr_input(const char *heading, const char *prompt, const char *below, char *buf, int max);

#endif
