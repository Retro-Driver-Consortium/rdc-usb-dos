/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCULAPC.EXE, the calibration of touch screens (design record 0062, section 6): the logic and
   what it needs of the machine. */
#ifndef RDCULAPC_H
#define RDCULAPC_H

#include "calib.h"

#define CAL_FILE_MAX 1024

struct cal_io {
    unsigned cols, rows;                /* of the text screen */
    /* the settings payload and the calibration places of the peer block */
    unsigned char (*get)(unsigned at);
    void (*put)(unsigned at, unsigned char value);
    /* names (48 bytes) and records (256 bytes) in one step, their count even after it */
    void (*fits)(const unsigned char *names, const unsigned char *records);
    void (*read_fits)(unsigned char *names, unsigned char *records);
    unsigned long (*ticks)(void);       /* 18.2 a second, never back */
    int (*key)(void);                   /* 0: none; 27 and 3 stop */
    void (*idle)(void);
    void (*clear)(void);
    void (*text)(unsigned row, unsigned col, const char *text);
    void (*say)(const char *text);      /* a line after the program's screen has gone */
    /* files in RDCULAP.SYS's folder; nonzero where it went well. write: a new file, or over an
       old one, and read back */
    int (*write)(const char *name, const char *text, unsigned length);
    int (*exists)(const char *name);
    int (*erase)(const char *name);
    int (*rename)(const char *from, const char *to);
};

enum { CAL_OK, CAL_NONE, CAL_STOPPED, CAL_FAILED };     /* the exit codes */

int cal_run(const struct cal_io *io, int reset);

#endif
