/* bnchtest.c - the host test of the disk read benchmark's run (src/dostools/rdcubrun.c;
   design record 0020, section 7): its command line, the sectors of a block, the BIOS's
   clock over midnight, the run against fake disks and the lines of its result.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host (wcl386, or any C compiler with a 64-bit long long) and as a
   16-bit DOS program (BNCHTEST.EXE, wcc -ml) for the QEMU guest, where int is 16 bits as
   in the program. The fake disk answers each transfer as a driver may: all it was asked,
   at most a cap of sectors (the most of a driver's one transfer), a count of bytes that is
   not whole sectors, more than asked, nothing, or an error at a sector; it checks that every
   transfer begins where the last one's sectors ended. The measure: WINUSB 1.2's raw read
   loop (its src/tools/dskbench.c, 131-140), modelled here, run against the capped disk,
   skips sectors where bn_go reads every one.

   Usage: bnchtest. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <string.h>
#include "rdcubnch.h"

static int checks, fails;

static void check(int cond, const char *what, int line)
{
    checks++;
    if (!cond) {
        fails++;
        printf("FAIL bnchtest.c:%d: %s\n", line, what);
    }
}
#define CHECK(c, w) check((c) != 0, (w), __LINE__)

/* ---- the command line ---- */

static int args(const char *line, struct bn_args *a, const char **bad)
{
    static char text[160];
    static char *argv[16];
    int argc = 1;
    char *p;
    strcpy(text, line);
    argv[0] = "RDCUBNCH";
    for (p = strtok(text, " "); p && argc < 16; p = strtok(NULL, " ")) argv[argc++] = p;
    return bn_args(argc, argv, a, bad);
}

static void test_args(void)
{
    struct bn_args a;
    const char *bad;
    CHECK(args("", &a, &bad) == BN_USAGE, "nothing to read: the usage");
    CHECK(args("/?", &a, &bad) == BN_USAGE, "/?: the usage");
    CHECK(args("c: /?", &a, &bad) == BN_USAGE, "/? after a drive: the usage");
    CHECK(args("c:", &a, &bad) == BN_OK && a.drive == 2 && a.disk == -1 && !a.file, "c: the drive C:");
    CHECK(a.mb == 32 && a.start == 0 && a.chunk == 0 && !a.only, "the defaults: 32 MB from sector 0, the default block");
    CHECK(args("Z:", &a, &bad) == BN_OK && a.drive == 25, "Z:");
    CHECK(args("/D:e", &a, &bad) == BN_OK && a.drive == 4, "/D:e");
    CHECK(args("/d:E:", &a, &bad) == BN_OK && a.drive == 4, "/d:E: with its colon");
    CHECK(args("-U:0", &a, &bad) == BN_OK && a.disk == 0 && a.drive == -1, "-U:0, the dash form");
    CHECK(args("/U:255 /N", &a, &bad) == BN_OK && a.disk == 255 && a.only, "/U:255 /N");
    CHECK(args("/U:256", &a, &bad) == BN_BAD && bad && !strcmp(bad, "/U:256"), "/U:256 refused, named");
    CHECK(args("/U:", &a, &bad) == BN_BAD, "/U: with no number");
    CHECK(args("/U:1x", &a, &bad) == BN_BAD, "/U:1x");
    CHECK(args("c: /M:4095 /S:63 /B:127", &a, &bad) == BN_OK && a.mb == 4095 && a.start == 63 && a.chunk == 127,
          "/M:4095 /S:63 /B:127");
    CHECK(args("c: /M:0", &a, &bad) == BN_BAD, "/M:0 refused");
    CHECK(args("c: /M:4096", &a, &bad) == BN_BAD, "/M:4096 refused: past 32 bits of bytes");
    CHECK(args("c: /B:0", &a, &bad) == BN_BAD, "/B:0 refused");
    CHECK(args("c: /B:65536", &a, &bad) == BN_BAD, "/B:65536 refused");
    CHECK(args("c: /S:999999999", &a, &bad) == BN_OK && a.start == 999999999UL, "/S of nine digits");
    CHECK(args("c: /S:1234567890", &a, &bad) == BN_BAD, "/S of ten digits refused");
    CHECK(args("/F:C:\\BENCH.TMP /M:4", &a, &bad) == BN_OK && a.file && !strcmp(a.file, "C:\\BENCH.TMP") && a.mb == 4,
          "/F:file /M:4");
    CHECK(args("/F:", &a, &bad) == BN_BAD, "/F: with no file");
    CHECK(args("c: /N", &a, &bad) == BN_BAD && bad == NULL, "/N with a drive refused");
    CHECK(args("/F:X.TMP /S:5", &a, &bad) == BN_BAD && bad == NULL, "/S with /F refused");
    CHECK(args("/F:X.TMP /S:0", &a, &bad) == BN_BAD && bad == NULL, "/S:0 with /F refused too");
    CHECK(args("c: d:", &a, &bad) == BN_BAD && bad == NULL, "two drives refused");
    CHECK(args("c: /U:0", &a, &bad) == BN_BAD, "a drive and a disk refused");
    CHECK(args("c: /W", &a, &bad) == BN_BAD && bad && !strcmp(bad, "/W"), "/W, WINUSB 1.4's raw write, not known");
    CHECK(args("/R:0", &a, &bad) == BN_BAD && bad && !strcmp(bad, "/R:0"), "/R, WINDISK's disk, not known");
    CHECK(args("c: /X:1", &a, &bad) == BN_BAD, "/X:1 not known");
    CHECK(args("cc:", &a, &bad) == BN_BAD, "cc: not a drive");
    CHECK(args("1:", &a, &bad) == BN_BAD, "1: not a drive");
    CHECK(args("c: /", &a, &bad) == BN_BAD, "a lone slash");
}

/* ---- blocks, the clock, sectors ---- */

static void test_numbers(void)
{
    CHECK(bn_chunk(0, 512) == 64, "the default block of 512-byte sectors: 64, WINUSB's");
    CHECK(bn_chunk(127, 512) == 127 && bn_chunk(128, 512) == 127 && bn_chunk(1000, 512) == 127,
          "512-byte sectors: at most 127, the buffer's whole sectors");
    CHECK(bn_chunk(1, 512) == 1, "one sector");
    CHECK(bn_chunk(0, 2048) == 16 && bn_chunk(64, 2048) == 31, "2,048-byte sectors: 16 by default, at most 31");
    CHECK(bn_chunk(0, 4096) == 8 && bn_chunk(64, 4096) == 15, "4,096-byte sectors: 8 by default, at most 15");
    CHECK(bn_chunk(0, 65535) == 1 && bn_chunk(0, 65536) == 0, "a sector of 65,535 bytes fits once; of 65,536 not");
    CHECK(bn_chunk(0, 0) == 0 && bn_chunk(5, 0) == 0, "no sector size: nothing");
    CHECK(bn_ticks(5, 10) == 5 && bn_ticks(7, 7) == 0, "ticks within a day");
    CHECK(bn_ticks(BN_DAY - 3, 2) == 5, "ticks over midnight");
    CHECK(bn_ticks(BN_DAY - 1, 0) == 1, "the last tick of the day");
    CHECK(bn_sectors(32, 512) == 65536UL && bn_sectors(32, 4096) == 8192UL && bn_sectors(4095, 512) == 8386560UL,
          "the sectors of 32 MB and of 4,095 MB");
    CHECK(bn_sectors(1, 0) == 0, "no sector size: no sectors");
}

/* ---- the run against a fake disk ---- */

struct fake {
    unsigned long clock;        /* the BIOS's count, one tick on at each reading */
    unsigned long step;         /* the ticks a transfer takes */
    unsigned long ssize;
    unsigned cap;               /* the most sectors of one transfer; 0 none */
    unsigned long bytes;        /* where not 0, the bytes every transfer answers */
    unsigned long errat;        /* the transfer that covers this sector fails */
    int errcode;
    int haserr;
    unsigned long next;         /* where the next transfer must begin */
    int gaps;                   /* transfers that did not */
    unsigned long calls, moved; /* transfers, and the sectors they moved */
    int finished;               /* the finish called */
    unsigned long clock_at_finish;
};

static unsigned long fclock(void *ctx)
{
    struct fake *f = ctx;
    return f->clock++ % BN_DAY;
}

static int fxfer(void *ctx, unsigned long lba, unsigned cnt, unsigned long *got)
{
    struct fake *f = ctx;
    unsigned long n = cnt;
    f->calls++;
    if (lba != f->next) f->gaps++;
    if (f->haserr && f->errat >= lba && f->errat < lba + cnt) {
        *got = 0;
        return f->errcode;
    }
    if (f->cap && n > f->cap) n = f->cap;
    *got = f->bytes ? f->bytes : n * f->ssize;
    f->moved += *got / f->ssize;
    f->next = lba + (f->bytes ? (f->bytes / f->ssize < cnt ? f->bytes / f->ssize : cnt) : n);
    f->clock += f->step;
    return 0;
}

static void ffinish(void *ctx)
{
    struct fake *f = ctx;
    f->finished++;
    f->clock_at_finish = f->clock;
}

static void setup(struct bn_run *r, struct fake *f, unsigned long ssize, unsigned long start, unsigned long want,
                  unsigned long end, unsigned chunk)
{
    memset(r, 0, sizeof(*r));
    memset(f, 0, sizeof(*f));
    f->ssize = ssize;
    f->step = 1;
    f->next = start;
    r->xfer = fxfer;
    r->clock = fclock;
    r->ctx = f;
    r->ssize = ssize;
    r->start = start;
    r->want = want;
    r->end = end;
    r->chunk = chunk;
}

/* WINUSB 1.2's raw read loop (dskbench.c 131-140): bytes counted from retlen, the sector
   moved on by the block asked */
static unsigned long winusb_loop(struct fake *f, unsigned long start, unsigned long total, unsigned chunk)
{
    unsigned long bytes = 0, lba = start, got;
    while (bytes < total * 512UL) {
        if (fxfer(f, lba, chunk, &got) || !got) break;
        bytes += got;
        lba += chunk;
    }
    return bytes;
}

static void test_run(void)
{
    struct bn_run r;
    struct fake f;

    setup(&r, &f, 512, 0, 65536UL, 0, 64);
    bn_go(&r);
    CHECK(r.done == 65536UL && !r.err && !r.atend && f.gaps == 0 && f.calls == 1024, "32 MB in 1,024 blocks of 64");
    CHECK(r.ticks == 1024 + 1, "the ticks: one a transfer and the clock's own reading");

    setup(&r, &f, 512, 10, 100, 0, 64);
    bn_go(&r);
    CHECK(r.done == 100 && f.calls == 2 && f.gaps == 0, "a last block shorter: 64 then 36");

    /* a 4,096-byte disk whose driver moves at most 16 sectors (64 KB) a transfer */
    setup(&r, &f, 4096, 0, 8192, 0, 15);
    f.cap = 4;
    bn_go(&r);
    CHECK(r.done == 8192 && f.gaps == 0 && f.moved == 8192, "a driver that moves fewer: every sector read once");
    CHECK(f.calls == 2048, "a driver that moves 4 of 15: 2,048 transfers");

    /* the measure: WINUSB 1.2's loop on a driver that moves 16 of 64 sectors */
    setup(&r, &f, 512, 0, 0, 0, 0);
    f.cap = 16;
    CHECK(winusb_loop(&f, 0, 1024, 64) == 1024UL * 512 && f.gaps > 0 && f.moved == 1024,
          "the measure: WINUSB 1.2's loop counts the bytes it was given but skips 48 sectors of each 64");
    CHECK(f.next == 4096 - 48, "the measure: its last sector read is 4,047, four times past the 1,024 counted");

    /* a count of bytes that is not whole sectors: WINUSB's 65,535 of a 4,096-byte disk */
    setup(&r, &f, 4096, 0, 30, 0, 15);
    f.bytes = 65535UL;
    bn_go(&r);
    CHECK(r.done == 30 && f.gaps == 0 && f.calls == 2, "65,535 bytes of 4,096-byte sectors: 15 counted");

    /* more than asked */
    setup(&r, &f, 512, 0, 100, 0, 10);
    f.bytes = 64UL * 512;
    bn_go(&r);
    CHECK(r.done == 100 && f.calls == 10 && f.gaps == 0, "more bytes than asked: the sectors asked counted");

    /* the disk's end */
    setup(&r, &f, 512, 990, 100, 1000, 64);
    bn_go(&r);
    CHECK(r.done == 10 && r.atend && !r.err && f.calls == 1, "the disk's end: its last 10 sectors, said");
    setup(&r, &f, 512, 1000, 100, 1000, 64);
    bn_go(&r);
    CHECK(r.done == 0 && r.atend && f.calls == 0, "a start at the end: nothing read");
    setup(&r, &f, 512, 0, 1000, 1000, 64);
    bn_go(&r);
    CHECK(r.done == 1000 && !r.atend, "a run that ends at the disk's end exactly");

    /* an error */
    setup(&r, &f, 512, 0, 1000, 0, 100);
    f.haserr = 1;
    f.errat = 550;
    f.errcode = 3;
    bn_go(&r);
    CHECK(r.err == 3 && r.errlba == 500 && r.done == 500, "an error at sector 550: the block from 500 named");

    /* nothing moved */
    setup(&r, &f, 512, 0, 1000, 0, 100);
    f.bytes = 100;
    bn_go(&r);
    CHECK(r.err == BN_E_NONE && r.errlba == 0 && r.done == 0 && f.calls == 1, "a transfer of no whole sector: stopped");

    /* the clock over midnight */
    setup(&r, &f, 512, 0, 640, 0, 64);
    f.clock = BN_DAY - 4;
    bn_go(&r);
    CHECK(r.done == 640 && r.ticks == 11, "a run over midnight: 11 ticks, not a day less");

    /* the finish, before the last reading of the clock */
    setup(&r, &f, 512, 0, 64, 0, 64);
    r.finish = ffinish;
    f.step = 5;
    bn_go(&r);
    CHECK(f.finished == 1 && f.clock_at_finish == f.clock - 1 && r.ticks == 6, "the finish once, inside the time");
}

/* ---- the result's lines ---- */

static void test_result(void)
{
    char out[200];
    bn_result(out, sizeof(out), "Raw disk", 65536UL, 512, 182);
    CHECK(!strcmp(out, "Raw disk: 32768 KB in 9.99 s = 3277 KB/s (3.20 MB/s)\n"), "32 MB in 182 ticks");
    bn_result(out, sizeof(out), "DOS drive", 65536UL, 512, 0);
    CHECK(!strcmp(out, "DOS drive: 32768 KB in 0.05 s = 596591 KB/s (582.60 MB/s)\n"
                       "  (under a second: the BIOS clock steps by 55 ms; read more with /M)\n"),
          "no tick counted as one, with the note");
    bn_result(out, sizeof(out), "File read", 8386560UL, 512, 1);
    CHECK(!strcmp(out, "File read: 4193280 KB in 0.05 s = 76345004 KB/s (74555.66 MB/s)\n"
                       "  (under a second: the BIOS clock steps by 55 ms; read more with /M)\n"),
          "4,095 MB in one tick: no overflow");
    bn_result(out, sizeof(out), "Raw disk", 8192UL, 4096, BN_DAY - 1);
    CHECK(!strcmp(out, "Raw disk: 32768 KB in 86399.79 s = 0 KB/s (0.00 MB/s)\n"), "a whole day");
    bn_result(out, sizeof(out), "File write", 3, 512, 17);
    CHECK(!strcmp(out, "File write: 1 KB in 0.93 s = 1 KB/s (0.00 MB/s)\n"
                       "  (under a second: the BIOS clock steps by 55 ms; read more with /M)\n"),
          "17 ticks: under a second");
    bn_result(out, sizeof(out), "Raw disk", 0, 512, 19);
    CHECK(!strcmp(out, "Raw disk: 0 KB in 1.04 s = 0 KB/s (0.00 MB/s)\n"), "19 ticks: a second, no note");
    bn_result(out, 10, "Raw disk", 0, 512, 19);
    CHECK(!strcmp(out, "Raw disk:"), "held to the length given, with its zero");
}

int main(void)
{
    test_args();
    test_numbers();
    test_run();
    test_result();
    printf("bnchtest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
