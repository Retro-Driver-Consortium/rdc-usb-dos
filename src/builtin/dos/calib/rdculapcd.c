/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCULAPC.EXE on the machine: RDCULAP.SYS by its INT 2Fh answer and its device header, the text
   screen, the BIOS's keyboard and clock, the file. A real-mode program; what runs is in
   rdculapc.c. The clock's reading is adapted from rdc-winhid's src/dos/calib/cfgdos.c
   (docs/legal-provenance.md). */
#include <dos.h>
#include <fcntl.h>
#include <i86.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include "rdculapc.h"
#include "../rdculaps.h"
#include "rdchpeer.h"

#define BDA_BYTE(at) (*(volatile unsigned char __far *)MK_FP(0x40, at))
#define BDA_WORD(at) (*(volatile unsigned __far *)MK_FP(0x40, at))
#define BDA_LONG(at) (*(volatile unsigned long __far *)MK_FP(0x40, at))

/* The driver's device header (rdculap.asm) */
#define HDR_NAME        10
#define HDR_MARK        18
#define HDR_PEER        28

static volatile unsigned char __far *block;     /* the peer block */
static unsigned short __far *screen;
static unsigned cols, rows;
static volatile unsigned char broken;           /* Ctrl+C, Ctrl+Break */
#define PATH_MAX_ (LAP_PATH_SIZE + 16)
static char folder[LAP_PATH_SIZE + 4];

static int find_driver(void)
{
    union REGS r;
    struct SREGS s;
    unsigned id, at;
    unsigned char __far *header;

    for (id = 0xC0; id <= 0xFF; ++id) {
        memset(&r, 0, sizeof(r));
        segread(&s);
        r.w.ax = id << 8;
        int86x(0x2F, &r, &r, &s);
        if (r.h.al != 0xFF || r.w.bx != 0x4452 || r.w.cx != 0x504C) continue;   /* 'RD', 'LP' */
        header = MK_FP(s.es, 0);
        if (_fmemcmp(header + HDR_NAME, "RDCULAP$", 8) || _fmemcmp(header + HDR_MARK, "LP01", 4))
            return 0;
        at = *(unsigned __far *)(header + HDR_PEER);
        block = header + at;
        return *(unsigned long __far *)block == RDCH_PEER_SIGNATURE &&
               *(unsigned __far *)(block + RDCH_PEER_VERSION_OFF) == RDCH_PEER_VERSION &&
               *(unsigned __far *)(block + RDCH_PEER_SIZE_OFF) == RDCH_PEER_BLOCK_SIZE;
    }
    return 0;
}

static unsigned char get(unsigned at)
{
    return block[RDCH_PEER_SETTINGS_DATA_OFF + at];
}

static void put(unsigned at, unsigned char value)
{
    block[RDCH_PEER_SETTINGS_DATA_OFF + at] = value;
}

static void read_fits(unsigned char *names, unsigned char *records)
{
    unsigned i;
    for (i = 0; i < LAP_SCREENS * LAP_NAME_SIZE; ++i) names[i] = get(LAP_FIT_NAMES + i);
    for (i = 0; i < RDCH_PEER_CALIB_SIZE; ++i) records[i] = block[RDCH_PEER_CALIB_OFF + i];
}

/* With interrupts off, and the count even whatever it was: the module, which reads this from an
   interrupt, starts no device while it is odd. */
static void fits(const unsigned char *names, const unsigned char *records)
{
    volatile unsigned __far *seq = (volatile unsigned __far *)(block + RDCH_PEER_SETTINGS_SEQ_OFF);
    unsigned i;

    _disable();
    for (i = 0; i < LAP_SCREENS * LAP_NAME_SIZE; ++i) put(LAP_FIT_NAMES + i, names[i]);
    for (i = 0; i < RDCH_PEER_CALIB_SIZE; ++i) block[RDCH_PEER_CALIB_OFF + i] = records[i];
    *seq = (*seq | 1) + 1;
    _enable();
}

/* The BIOS's ticks, on over midnight. */
static unsigned long ticks(void)
{
    static unsigned long last, days;
    unsigned long now;

    do now = BDA_LONG(0x6C); while (now != BDA_LONG(0x6C));
    if (now < last) days += 0x1800B0UL;
    last = now;
    return days + now;
}

static int key(void)
{
    unsigned short zero = 1, code = 0;

    if (broken) return 3;
    _asm {
        mov ah, 1
        int 16h
        jz none
        xor ax, ax
        int 16h
        mov code, ax
        mov zero, 0
    none:
    }
    if (zero) return 0;
    return code ? code & 0xFF ? code & 0xFF : 1 : 3;    /* Ctrl+Break leaves a zero word */
}

static void idle(void)
{
    _asm {
        int 28h
        mov ax, 1680h
        int 2Fh
    }
}

static void cursor(unsigned row, unsigned shape)
{
    union REGS r;

    r.h.ah = 2;
    r.h.bh = BDA_BYTE(0x62);
    r.h.dh = (unsigned char)row;
    r.h.dl = 0;
    int86(0x10, &r, &r);
    r.h.ah = 1;
    r.w.cx = shape;
    int86(0x10, &r, &r);
}

static void clear(void)
{
    unsigned i;
    for (i = 0; i < cols * rows; ++i) screen[i] = 0x0720;
}

static void text(unsigned row, unsigned col, const char *s)
{
    while (*s) screen[row * cols + col++] = (unsigned short)((*s == '+' ? 0x0F00 : 0x0700) | *s), ++s;
}

static unsigned shape;

/* A text screen, the BIOS's 80 by 25 where there was another mode. */
static void open_screen(void)
{
    union REGS r;
    unsigned char mode = BDA_BYTE(0x49) & 0x7F;

    if ((mode != 2 && mode != 3 && mode != 7) || BDA_WORD(0x4A) < 80) {
        r.w.ax = 3;
        int86(0x10, &r, &r);
        mode = 3;
    }
    cols = BDA_WORD(0x4A);
    rows = BDA_BYTE(0x84) + 1U;
    if (rows < 25 || rows > 60 || cols > 132) rows = 25;
    if (cols > 132) cols = 80;
    screen = MK_FP(mode == 7 ? 0xB000 : 0xB800, BDA_WORD(0x4E));
    shape = BDA_WORD(0x60);
    cursor(0, 0x2000);
}

static void say(const char *s)
{
    cursor(0, shape);
    puts(s);
}

static char *in_folder(char *path, const char *name)
{
    strcpy(path, folder);
    return strcat(path, name);
}

/* The folder of the driver that is loaded, from the path its DEVICE= line gave: without a drive
   it is on the disk DOS started from, without a backslash in the root there. */
static int find_folder(void)
{
    union REGS r;
    char given[LAP_PATH_SIZE + 1];
    char *p = given;
    unsigned i, end = 0;

    for (i = 0; i < LAP_PATH_SIZE; ++i) given[i] = (char)get(LAP_PATH + i);
    given[i] = 0;
    if (!given[0]) return 0;
    if (given[1] == ':') {
        folder[0] = given[0];
        p += 2;
    } else {
        r.w.ax = 0x3305;                /* DOS 4 and later */
        int86(0x21, &r, &r);
        if (!r.h.dl || r.h.dl > 26) return 0;
        folder[0] = (char)('A' - 1 + r.h.dl);
    }
    strcpy(folder + 1, *p == '\\' ? ":" : ":\\");
    strcat(folder, p);
    for (i = 0; folder[i]; ++i)
        if (folder[i] == '\\') end = i + 1;
    folder[end] = 0;
    return 1;
}

/* What a disk cache holds goes to the disk (SMARTDRV and the like take this call for it), so
   that the old file is not gone from the disk before the new one is there. */
static void settle(void)
{
    union REGS r;
    r.h.ah = 0x0D;
    int86(0x21, &r, &r);
}

static int write_file(const char *name, const char *s, unsigned length)
{
    static char back[CAL_FILE_MAX];
    char path[PATH_MAX_];
    int handle;
    unsigned done, good;

    if (_dos_creat(in_folder(path, name), _A_NORMAL, &handle)) return 0;
    good = !_dos_write(handle, s, length, &done) && done == length;
    good = !_dos_close(handle) && good;
    settle();
    if (!good || _dos_open(path, O_RDONLY, &handle)) return 0;
    good = !_dos_read(handle, back, sizeof(back), &done) && done == length && !memcmp(back, s, length);
    _dos_close(handle);
    return good;
}

static int exists(const char *name)
{
    char path[PATH_MAX_];
    unsigned attributes;
    return !_dos_getfileattr(in_folder(path, name), &attributes);
}

static int erase(const char *name)
{
    char path[PATH_MAX_];
    int good;
    _dos_setfileattr(in_folder(path, name), _A_NORMAL);
    good = !remove(path);
    settle();
    return good;
}

static int rename_file(const char *from, const char *to)
{
    char a[PATH_MAX_], b[PATH_MAX_];
    int good = !rename(in_folder(a, from), in_folder(b, to));
    settle();
    return good;
}

static void __interrupt on_break(void)
{
    broken = 1;
}

static int __far on_error(unsigned device, unsigned code, unsigned __far *header)
{
    (void)device; (void)code; (void)header;
    return _HARDERR_FAIL;
}

int main(int argc, char **argv)
{
    static struct cal_io io;
    union REGS r;
    unsigned i;
    int reset = 0;

    for (i = 1; i < (unsigned)argc; ++i) {
        if (!stricmp(argv[i], "/RESET")) reset = 1;
        else {
            puts("RDCULAPC calibrates a touch screen that RDCULAP.SYS serves.\n\n"
                 "RDCULAPC         touch five marks, one after the other\n"
                 "RDCULAPC /RESET  removes the calibration of a touch screen");
            return strcmp(argv[i], "/?") ? CAL_FAILED : CAL_OK;
        }
    }
    r.w.ax = 0x1600;                    /* Windows in 386 enhanced mode has the hardware */
    int86(0x2F, &r, &r);
    if (r.h.al && r.h.al != 0x80) {
        puts("RDCULAPC: leave Windows first and run RDCULAPC in DOS.");
        return CAL_FAILED;
    }
    if (!find_driver()) {
        puts("RDCULAPC: RDCULAP.SYS is not loaded.");
        return CAL_NONE;
    }
    if (!find_folder()) {
        puts("RDCULAPC: the folder of RDCULAP.SYS is not known.");
        return CAL_FAILED;
    }
    _dos_setvect(0x23, on_break);       /* DOS puts both back at the program's end */
    _harderr(on_error);
    open_screen();
    io.cols = cols;
    io.rows = rows;
    io.get = get;
    io.put = put;
    io.fits = fits;
    io.read_fits = read_fits;
    io.ticks = ticks;
    io.key = key;
    io.idle = idle;
    io.clear = clear;
    io.text = text;
    io.say = say;
    io.write = write_file;
    io.exists = exists;
    io.erase = erase;
    io.rename = rename_file;
    return cal_run(&io, reset);
}
