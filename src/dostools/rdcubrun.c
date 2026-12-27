/* rdcubrun.c - the run of the disk read benchmark, RDCUBNCH.EXE (design record 0020): its
   command line, the reads in blocks of whole sectors, the BIOS's clock and the lines of
   its answer. No DOS call here: the program (rdcubnch.c) gives the transfers and the
   clock, the host test (tests/dostool/bnchtest.c) gives its own.

   Written new in rdc-usb-dos, in place of WINUSB 1.2's read loops and result line in
   src/tools/dskbench.c (record 0020, section 3, B2 to B5). */
#include <stdio.h>
#include <string.h>
#include "rdcubnch.h"

/* the timer chip's input clock, in Hz, and its 65,536 counts to a BIOS tick */
#define PIT_HZ      1193182UL
#define TICK_COUNTS 65536UL

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* a decimal number of at most 9 digits; 0 where s holds anything else */
static int number(const char *s, unsigned long *v)
{
    unsigned long n = 0;
    int k = 0;
    if (!*s) return 0;
    for (; *s; s++, k++) {
        if (*s < '0' || *s > '9' || k >= 9) return 0;
        n = n * 10 + (unsigned long)(*s - '0');
    }
    *v = n;
    return 1;
}

int bn_args(int argc, char **argv, struct bn_args *a, const char **bad)
{
    int i, targets = 0, with_start = 0;
    unsigned long v;
    a->drive = a->disk = -1;
    a->file = NULL;
    a->mb = 32;
    a->start = 0;
    a->chunk = 0;
    a->only = 0;
    if (bad) *bad = NULL;
    for (i = 1; i < argc; i++) {
        const char *s = argv[i];
        int c, ok = 1;
        if (s[0] != '/' && s[0] != '-') {
            /* a drive: one letter and a colon */
            if (((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) && s[1] == ':' && !s[2]) {
                a->drive = upper(s[0]) - 'A';
                targets++;
                continue;
            }
            ok = 0;
        } else {
            c = upper(s[1]);
            if (c == '?' && !s[2]) return BN_USAGE;
            if (c == 'N' && !s[2]) a->only = 1;
            else if (s[1] == 0 || s[2] != ':') ok = 0;
            else if (c == 'D') {
                if (((s[3] >= 'A' && s[3] <= 'Z') || (s[3] >= 'a' && s[3] <= 'z')) &&
                    (!s[4] || (s[4] == ':' && !s[5]))) {
                    a->drive = upper(s[3]) - 'A';
                    targets++;
                } else ok = 0;
            } else if (c == 'U') {
                if (number(s + 3, &v) && v <= 255) {
                    a->disk = (int)v;
                    targets++;
                } else ok = 0;
            } else if (c == 'F') {
                if (s[3]) {
                    a->file = s + 3;
                    targets++;
                } else ok = 0;
            } else if (c == 'M') {
                if (number(s + 3, &v) && v >= 1 && v <= BN_MAXMB) a->mb = v;
                else ok = 0;
            } else if (c == 'S') {
                if (number(s + 3, &v)) {
                    a->start = v;
                    with_start = 1;
                } else ok = 0;
            } else if (c == 'B') {
                if (number(s + 3, &v) && v >= 1 && v <= 0xFFFFUL) a->chunk = (unsigned)v;
                else ok = 0;
            } else ok = 0;
        }
        if (!ok) {
            if (bad) *bad = s;
            return BN_BAD;
        }
    }
    if (targets == 0) return BN_USAGE;
    if (targets > 1 || (a->only && a->disk < 0) || (a->file && with_start)) {
        if (bad) *bad = NULL;
        return BN_BAD;
    }
    return BN_OK;
}

unsigned bn_chunk(unsigned want, unsigned long ssize)
{
    unsigned long most, n;
    if (ssize == 0 || ssize > BN_BUFSZ) return 0;
    most = BN_BUFSZ / ssize;
    n = want ? want : BN_DEFBYTES / ssize;
    if (n < 1) n = 1;
    if (n > most) n = most;
    return (unsigned)n;
}

unsigned long bn_ticks(unsigned long t0, unsigned long t1)
{
    return t1 >= t0 ? t1 - t0 : t1 + BN_DAY - t0;
}

unsigned long bn_sectors(unsigned long mb, unsigned long ssize)
{
    if (ssize == 0) return 0;
    return (unsigned long)(((unsigned long long)mb << 20) / ssize);
}

void bn_go(struct bn_run *r)
{
    unsigned long lba = r->start, left = r->want, t0, t;
    r->done = 0;
    r->err = 0;
    r->errlba = 0;
    r->atend = 0;
    if (r->end) {
        unsigned long room = r->start < r->end ? r->end - r->start : 0;
        if (left > room) {
            left = room;
            r->atend = 1;
        }
    }
    /* from the edge of a tick, so that the first tick is a whole one */
    t = r->clock(r->ctx);
    while ((t0 = r->clock(r->ctx)) == t)
        ;
    while (left) {
        unsigned n = left < r->chunk ? (unsigned)left : r->chunk;
        unsigned long got = 0, s;
        int rc = r->xfer(r->ctx, lba, n, &got);
        if (rc) {
            r->err = rc;
            r->errlba = lba;
            break;
        }
        /* a driver may move fewer sectors than asked (its one transfer's most): go on
           from the last sector it moved, never past the ones asked */
        s = got / r->ssize;
        if (s > n) s = n;
        if (s == 0) {
            r->err = BN_E_NONE;
            r->errlba = lba;
            break;
        }
        r->done += s;
        lba += s;
        left -= s;
    }
    if (r->finish) r->finish(r->ctx);
    r->ticks = bn_ticks(t0, r->clock(r->ctx));
}

void bn_result(char *out, unsigned len, const char *what, unsigned long sectors, unsigned long ssize,
               unsigned long ticks)
{
    char line[200];
    unsigned long long bytes = (unsigned long long)sectors * ssize, den;
    unsigned long cs, kbs, mbc;
    unsigned long t = ticks ? ticks : 1;
    /* time in hundredths of a second; KB/s; MB/s in hundredths, from the timer's own rate */
    cs = (unsigned long)((unsigned long long)t * TICK_COUNTS * 100 / PIT_HZ);
    den = (unsigned long long)t * TICK_COUNTS;
    kbs = (unsigned long)(bytes * PIT_HZ / (den * 1024));
    mbc = (unsigned long)(bytes * PIT_HZ * 100 / (den * 1048576UL));
    sprintf(line, "%s: %lu KB in %lu.%02lu s = %lu KB/s (%lu.%02lu MB/s)\n", what,
            (unsigned long)(bytes >> 10), cs / 100, cs % 100, kbs, mbc / 100, mbc % 100);
    if (cs < 100)
        strcat(line, "  (under a second: the BIOS clock steps by 55 ms; read more with /M)\n");
    if (len) {
        strncpy(out, line, len - 1);
        out[len - 1] = 0;
    }
}
