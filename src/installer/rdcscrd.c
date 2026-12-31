/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The DOS side of the screens: the display through the BIOS and its text
   memory, the BIOS keyboard, and the Ctrl+C vector. No instruction above
   the 8086. */
#include <stdlib.h>
#include <malloc.h>
#include <dos.h>
#include <bios.h>
#include <i86.h>
#include "rdcscrd.h"

#define LOG_BYTES   16384
/* The paragraphs free once Setup is loaded and its heap given back, or the run stays plain:
   104 KB, for this log and what the run takes after it (record 0056). The build holds the
   program's size to it (scripts/check-setupmem.py). */
#define SPARE_PARAS 0x1A00

static int up, mode_was, mode_set, page, colmono;
static unsigned cursor_shape;
static int page_was, hooked24;
static unsigned short __far *video;
static void (__interrupt __far *old23)(void);
static void (__interrupt __far *old24)(void);
static char *logbuf;

static void video_int(union REGS *r)
{
    int86(0x10, r, r);
}

static int get_mode(int *cols)
{
    union REGS r;
    r.h.ah = 0x0f;
    video_int(&r);
    *cols = r.h.ah;
    page = r.h.bh;
    return r.h.al & 0x7f;
}

static void set_mode(int m)
{
    union REGS r;
    r.x.ax = (unsigned)m;
    video_int(&r);
}

static int text80(int m, int cols)
{
    return cols == 80 && (m == 2 || m == 3 || m == 7);
}

static void set_cursor(unsigned shape)
{
    union REGS r;
    r.h.ah = 1;
    r.x.cx = shape;
    video_int(&r);
}

/* Every row of the display blank, the cursor at the top. */
static void clear_screen(void)
{
    union REGS r;
    unsigned rows = *(unsigned char __far *)MK_FP(0x40, 0x84);
    r.x.ax = 0x0600;
    r.h.bh = 0x07;
    r.x.cx = 0;
    r.h.dh = (unsigned char)(rows >= 24 ? rows : 24);
    r.h.dl = 79;
    video_int(&r);
    r.h.ah = 2;
    r.h.bh = (unsigned char)page;
    r.x.dx = 0;
    video_int(&r);
}

/* BIOS calls only: this runs from the Ctrl+C vector too. */
static void restore_display(void)
{
    if (!up)
        return;
    up = 0;
    clear_screen();
    if (mode_set) {
        union REGS r;
        set_mode(mode_was);
        r.x.ax = 0x0500 | page_was;
        video_int(&r);
    }
    set_cursor(cursor_shape);
}

static void __interrupt __far on_break(void)
{
    restore_display();
    _chain_intr(old23);
}

/* DOS's own critical error prompt, which the program left in place, gets a
   clean screen; the next screen drawn comes back. */
static void __interrupt __far on_critical(void)
{
    restore_display();
    _chain_intr(old24);
}

static void d_show(const unsigned short *cells)
{
    int i;
    /* put away for a prompt of DOS's, or for Ctrl+C that did not end us */
    scrd_resume();
    for (i = 0; i < SCR_COLS * SCR_ROWS; i++)
        video[i] = cells[i];
}

static int d_key(void)
{
    for (;;) {
        unsigned k = _bios_keybrd(_KEYBRD_READ);
        unsigned c = k & 0xff;
        if (!k)
            return 3;                   /* Ctrl+Break, as Ctrl+C */
        if (c && c != 0xe0)
            return (int)c;
        switch (k >> 8) {
        case 0x48:
            return SK_UP;
        case 0x50:
            return SK_DOWN;
        case 0x49:
            return SK_PGUP;
        case 0x51:
            return SK_PGDN;
        case 0x3b:
            return SK_F1;
        }
    }
}

static const struct scr_ops dos_ops = { d_show, d_key };

void scrd_hook_critical(void)
{
    old24 = _dos_getvect(0x24);
    _dos_setvect(0x24, on_critical);
    hooked24 = 1;
}

void scrd_suspend(void)
{
    restore_display();
}

void scrd_resume(void)
{
    if (up || !scr_active())
        return;
    if (mode_set)
        set_mode(colmono ? 7 : 3);
    clear_screen();
    set_cursor(0x2000);
    up = 1;
}

/* the number of keys thrown away */
static int drain_keys(void)
{
    int n = 0;
    for (; _bios_keybrd(_KEYBRD_READY); n++)
        _bios_keybrd(_KEYBRD_READ);
    return n;
}

void scrd_flush_keys(void)
{
    drain_keys();
}

/* Before the restart question, whose preselected choice restarts: waits until
   no key has come for 1.1 s, so that a key still held down, whose first repeat
   comes within a second, answers nothing. */
void scrd_wait_quiet(void)
{
    int quiet = 0;
    while (quiet < 22) {
        delay(50);
        quiet = drain_keys() ? 0 : quiet + 1;
    }
}

/* Handle h is the console: bit 0 of its device word for input, bit 1 for
   output. */
static int console(int h)
{
    union REGS r;
    r.x.ax = 0x4400;
    r.x.bx = (unsigned)h;
    intdos(&r, &r);
    return !r.x.cflag && (r.h.dl & 0x80) && (r.h.dl & (h ? 2 : 1));
}

static unsigned free_paras(void)
{
    unsigned seg;
    if (!_dos_allocmem(0xffff, &seg)) {
        _dos_freemem(seg);
        return 0xffff;
    }
    return seg;                         /* the largest free block */
}

/* An exit from inside the program leaves the screens and says what was said. */
static void leave_at_exit(void)
{
    if (!scr_active())
        return;
    scrd_stop();
    scr_replay(0, stdout);
    fflush(stdout);
}

int scrd_start(const char *title)
{
    union REGS r;
    int cols, m;
    _heapshrink();                      /* what was read before this and given back is free too */
    if (!console(0) || !console(1) || free_paras() < SPARE_PARAS)
        return 0;
    logbuf = malloc(LOG_BYTES);
    if (!logbuf)
        return 0;
    m = get_mode(&cols);
    mode_was = m;
    page_was = page;
    mode_set = 0;
    if (!text80(m, cols)) {
        int mono;
        int86(0x11, &r, &r);
        mono = (r.x.ax & 0x30) == 0x30;
        set_mode(mono ? 7 : 3);
        m = get_mode(&cols);
        if (!text80(m, cols)) {
            set_mode(mode_was);
            free(logbuf);
            logbuf = 0;
            return 0;
        }
        mode_set = 1;
    }
    colmono = m == 7 || m == 2;
    video = (unsigned short __far *)MK_FP(m == 7 ? 0xb000 : 0xb800,
                                          *(unsigned short __far *)MK_FP(0x40, 0x4e));
    r.h.ah = 3;
    r.h.bh = (unsigned char)page;
    video_int(&r);
    cursor_shape = r.x.cx;
    if (!cursor_shape)
        cursor_shape = m == 7 ? 0x0b0c : 0x0607;
    clear_screen();
    set_cursor(0x2000);                 /* no cursor */
    up = 1;
    old23 = _dos_getvect(0x23);
    _dos_setvect(0x23, on_break);
    scr_open(&dos_ops, logbuf, LOG_BYTES, colmono, title);
    atexit(leave_at_exit);
    return 1;
}

/* The captured output stays readable for scr_replay. */
void scrd_stop(void)
{
    if (!scr_active())
        return;
    restore_display();
    scr_close();
    _dos_setvect(0x23, old23);
    if (hooked24)
        _dos_setvect(0x24, old24);
    hooked24 = 0;
}
