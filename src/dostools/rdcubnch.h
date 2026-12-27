/* rdcubnch.h - the run of the disk read benchmark, RDCUBNCH.EXE (design record 0020): its
   command line, the reads in blocks of whole sectors, the clock of the BIOS and the lines
   of its answer, kept apart from DOS in rdcubrun.c so that the host test
   (tests/dostool/bnchtest.c) runs the same code as the program.

   Written new in rdc-usb-dos. */
#ifndef RDCUBNCH_H
#define RDCUBNCH_H

#define BN_BUFSZ    65535U          /* the bytes one read may fill: one segment, from offset 0 */
#define BN_MAXMB    4095UL          /* the most megabytes asked: their bytes counted in 32 bits */
#define BN_DEFBYTES 32768UL         /* a block's bytes by default: WINUSB's 64 sectors of 512 */
#define BN_DAY      0x1800B0UL      /* the BIOS's ticks in a day; its count is 0 again at midnight */

/* what bn_args finds */
#define BN_OK       0
#define BN_USAGE    1               /* /? or nothing to read: the usage */
#define BN_BAD      2               /* a switch not known, a value out of range, or two targets */

struct bn_args {
    int drive;                      /* 0 for A: to 25 for Z:, or -1 */
    int disk;                       /* /U:n, the driver's disk n, or -1 */
    const char *file;               /* /F:file, or NULL */
    unsigned long mb;               /* /M:mb, 1 to BN_MAXMB; 32 by default */
    unsigned long start;            /* /S:sector, the first sector read */
    unsigned chunk;                 /* /B:sectors as given; 0 the default */
    int only;                       /* /N: the device read, nothing copied to DOS's memory */
};

/* argv[1] to argv[argc - 1] read into *a; BN_OK, BN_USAGE or BN_BAD, *bad (where not NULL)
   the argument at fault for BN_BAD */
int bn_args(int argc, char **argv, struct bn_args *a, const char **bad);

/* the sectors of a block: want sectors (0 the default of BN_DEFBYTES) of ssize bytes, at
   least 1 and as many whole sectors as fit in BN_BUFSZ; 0 where no sector of ssize fits */
unsigned bn_chunk(unsigned want, unsigned long ssize);

/* the ticks from t0 to t1 of the BIOS's count, over one midnight */
unsigned long bn_ticks(unsigned long t0, unsigned long t1);

/* one transfer: cnt sectors from lba; *got the bytes moved; 0, or the error's code */
typedef int (*bn_xferfn)(void *ctx, unsigned long lba, unsigned cnt, unsigned long *got);
/* the BIOS's count of ticks */
typedef unsigned long (*bn_clockfn)(void *ctx);

#define BN_E_NONE   (-1)            /* a transfer answered with no whole sector */

struct bn_run {
    bn_xferfn xfer;
    bn_clockfn clock;
    void (*finish)(void *ctx);      /* where not NULL, called after the last transfer and
                                       before the clock is read: a file's close */
    void *ctx;
    unsigned long ssize;            /* the sector's bytes */
    unsigned long start;            /* the first sector */
    unsigned long want;             /* the sectors asked */
    unsigned long end;              /* the disk's sectors; 0 not known */
    unsigned chunk;                 /* the sectors of one transfer */
    /* the answer */
    unsigned long done;             /* the sectors moved */
    unsigned long ticks;            /* the ticks they took */
    int err;                        /* 0, BN_E_NONE or the transfer's code */
    unsigned long errlba;           /* the sector of the transfer that failed */
    int atend;                      /* stopped at the disk's end before the sectors asked */
};

/* the sectors of mb megabytes in sectors of ssize bytes */
unsigned long bn_sectors(unsigned long mb, unsigned long ssize);

/* the run: from the first tick's edge, transfers of chunk sectors (fewer at the end) from
   start, each going on from the last sector it moved, until want sectors are moved, the
   disk's end is reached or a transfer fails */
void bn_go(struct bn_run *r);

/* the line of a result, "what: n KB in s.ss s = n KB/s (n.nn MB/s)", from the timer's
   rate of 1,193,182 Hz and 65,536 counts to a tick, no tick counted as one; with a second
   line where the run took under a second; at most len bytes with its zero */
void bn_result(char *out, unsigned len, const char *what, unsigned long sectors, unsigned long ssize,
               unsigned long ticks);

#endif
