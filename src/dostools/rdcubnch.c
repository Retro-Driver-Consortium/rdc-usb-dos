/*
 * rdcubnch.c - RDCUBNCH.EXE, the disk read benchmark of RDCUDOS.SYS (design record 0020):
 * sequential reads of a DOS drive, of a disk of the driver read raw through its
 * programming interface, and the writing and reading back of a file. A 16-bit
 * real-mode DOS program, large model, line output only; the run itself, its command
 * line and its result lines are rdcubrun.c's. From WINUSB 1.2's src/tools/dskbench.c
 * (commit 931b07f), its lines placed by scripts/arrival/dos-ranges.json, with record
 * 0020's edits B1 to B9.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include "rdcuapi.h"
#include "rdcubnch.h"
#include "rdcucall.h"
#include "../installer/rdcuver.h"

static unsigned char __far *buf;
static struct rdcu_apireq req;
static struct { unsigned long sector; unsigned count; void __far *buffer; } pkt;
static unsigned char mplex;

/* exit codes (record 0020, section 4, question 584) */
#define EX_OK       0
#define EX_USAGE    1       /* the usage, not enough memory, or the driver not found */
#define EX_AWAY     2       /* the driver away (Windows has the controllers, or it stands aside) or busy */
#define EX_NODEV    3       /* no such disk or drive, no medium, a read or write failed, or the file */

static unsigned long ticks(void)
{
    /* the high word read again: the timer's interrupt may carry into it between the two
       word reads of a 16-bit program */
    volatile unsigned __far *w = (volatile unsigned __far *)MK_FP(0x40, 0x6C);
    unsigned hi, lo;
    do {
        hi = w[1];
        lo = w[0];
    } while (hi != w[1]);
    return ((unsigned long)hi << 16) | lo;
}

/* INT 25h, large partition form; returns 0 on success */
static int absread(int drive, unsigned long sector, unsigned count, void __far *dst)
{
    unsigned err = 0;
    void __far *p = &pkt;
    unsigned ps = FP_SEG(p), po = FP_OFF(p);
    pkt.sector = sector;
    pkt.count = count;
    pkt.buffer = dst;
    _asm {
        push ds
        push bp
        push si
        push di
        mov al, byte ptr drive
        mov cx, 0FFFFh
        mov bx, po
        mov ds, ps
        int 25h
        jc failed
        xor ax, ax
    failed:
        popf
        pop di
        pop si
        pop bp
        pop ds
        mov err, ax
    }
    return err;
}

/* INT 21h 7305h, the FAT32 drive's read of DOS 7.10 and FreeDOS, with INT 25h's packet;
   returns 0 on success (record 0020, B6, question 582). The carry is set before the call:
   a DOS without the function returns with AL 0 and the carry as it found it */
static int absread32(int drive, unsigned long sector, unsigned count, void __far *dst)
{
    unsigned err = 0;
    void __far *p = &pkt;
    unsigned ps = FP_SEG(p), po = FP_OFF(p);
    unsigned char unit = (unsigned char)(drive + 1);
    pkt.sector = sector;
    pkt.count = count;
    pkt.buffer = dst;
    _asm {
        push ds
        push bp
        push si
        push di
        mov dl, unit
        mov ax, 7305h
        mov cx, 0FFFFh
        xor si, si
        mov bx, po
        mov ds, ps
        stc
        int 21h
        jc failed32
        xor ax, ax
    failed32:
        pop di
        pop si
        pop bp
        pop ds
        mov err, ax
    }
    return err;
}

/* INT 2Fh AL 01h with ES:BX at the request block q, for rc_call: the AX it gave */
static unsigned call_api(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS sr;
    (void)ctx;
    segread(&sr);
    r.h.ah = mplex;
    r.h.al = 0x01;
    sr.es = FP_SEG((void __far *)q);
    r.x.bx = FP_OFF((void __far *)q);
    int86x(0x2F, &r, &r, &sr);
    return r.x.ax;
}

/* one tick of the BIOS's clock */
static void tick_wait(void *ctx)
{
    unsigned long t = ticks();
    (void)ctx;
    while (ticks() == t)
        ;
}

/* the call, its status from AX and RDCU_E_BUSY tried again up to 18 times one tick apart,
   as RDCUTRDO.EXE does (rdcucall.c; record 0012, section 5; record 0007, section 3.3) */
static int call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, void __far *b, unsigned len)
{
    return rc_call(&req, fn, a0, a1, a2, b ? ((unsigned long)FP_SEG(b) << 16) | FP_OFF(b) : 0, len,
                   call_api, tick_wait, NULL);
}

/* the driver found among the ids C0h to FFh: its public block with the signature RDCB and
   this program's major version (record 0007, sections 3.1 and 3.2; as RDCUTRDO.EXE's
   find, record 0012, T2); NULL, and *other the major of a driver of another, where none */
static unsigned char __far *find(int *other)
{
    unsigned id;
    *other = -1;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        union REGS r;
        struct SREGS sr;
        unsigned char __far *b;
        segread(&sr);
        r.h.ah = (unsigned char)id;
        r.h.al = 0;
        r.x.bx = 0;
        r.x.cx = 0;
        int86x(0x2F, &r, &r, &sr);
        if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX) continue;
        b = MK_FP(sr.es, r.x.di);
        if (_fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) {
            *other = b[RDCU_PB_VERSION + 1];
            continue;
        }
        mplex = (unsigned char)id;
        return b;
    }
    return NULL;
}

/* a refusal of the driver said, and its exit code (as RDCUTRDO.EXE's, record 0012,
   section 9) */
static int failed(int r, unsigned char __far *pb)
{
    switch (r) {
    case RDCU_E_AWAY:
        if (pb[RDCU_PB_STATE] == RDCU_ST_ASIDE)
            printf("The driver stands aside under a memory manager started after it.\n");
        else
            printf("Windows has the USB controllers.\n");
        return EX_AWAY;
    case RDCU_E_NOCORE:
        printf("The driver's image did not start; see its log at loading.\n");
        return EX_AWAY;
    case RDCU_E_BUSY:
        printf("The driver is busy; try again.\n");
        return EX_AWAY;
    case RDCU_E_NODEV:
        printf("No such disk, or no medium in it.\n");
        return EX_NODEV;
    }
    printf("The driver refused the call (error %d).\n", r);
    return EX_NODEV;
}

/* ---- the transfers of a run (rdcubrun.c's bn_go) ---- */

struct target {
    int drive;              /* the DOS drive */
    int fat32;              /* the drive read by INT 21h 7305h */
    unsigned long ssize;    /* the drive's sector */
    unsigned disk;          /* the driver's disk */
    int only;               /* /N */
    int handle;             /* the file */
    int closed_bad;         /* its close failed */
};

static unsigned long clock_of(void *ctx)
{
    (void)ctx;
    return ticks();
}

static int xfer_drive(void *ctx, unsigned long lba, unsigned cnt, unsigned long *got)
{
    struct target *t = ctx;
    int rc = t->fat32 ? absread32(t->drive, lba, cnt, buf) : absread(t->drive, lba, cnt, buf);
    *got = rc ? 0 : (unsigned long)cnt * t->ssize;
    return rc;
}

static int xfer_disk(void *ctx, unsigned long lba, unsigned cnt, unsigned long *got)
{
    struct target *t = ctx;
    int rc;
    if (t->only)
        rc = call(RDCU_FN_RAWREAD, t->disk, lba, cnt | 0x80000000UL, NULL, 0);
    else
        rc = call(RDCU_FN_RAWREAD, t->disk, lba, cnt, buf, BN_BUFSZ);
    *got = rc == RDCU_E_OK ? req.retlen : 0;
    return rc;
}

static int xfer_write(void *ctx, unsigned long lba, unsigned cnt, unsigned long *got)
{
    struct target *t = ctx;
    unsigned n = 0;
    (void)lba;
    if (_dos_write(t->handle, buf, cnt * 512U, &n)) n = 0;
    *got = n;
    return n ? 0 : 1;
}

static int xfer_read(void *ctx, unsigned long lba, unsigned cnt, unsigned long *got)
{
    struct target *t = ctx;
    unsigned n = 0;
    (void)lba;
    if (_dos_read(t->handle, buf, cnt * 512U, &n)) n = 0;
    *got = n;
    return n ? 0 : 1;
}

static void close_file(void *ctx)
{
    struct target *t = ctx;
    if (_dos_close(t->handle)) t->closed_bad = 1;
}

static char line[200];

static void say(const char *what, struct bn_run *run)
{
    bn_result(line, sizeof(line), what, run->done, run->ssize, run->ticks);
    printf("%s", line);
}

/* a DOS drive, by INT 25h or, where the drive refuses it, INT 21h 7305h (B6) */
static int bench_drive(struct bn_args *a, struct bn_run *run, struct target *t)
{
    union REGS r;
    r.h.ah = 0x36;
    r.h.dl = (unsigned char)(a->drive + 1);
    int86(0x21, &r, &r);
    if (r.x.ax == 0xFFFF) {
        printf("No drive %c:.\n", 'A' + a->drive);
        return EX_NODEV;
    }
    t->drive = a->drive;
    t->ssize = run->ssize = r.x.cx;
    run->chunk = bn_chunk(a->chunk, run->ssize);
    if (!run->chunk) {
        printf("Sectors of %lu bytes are not read here.\n", run->ssize);
        return EX_NODEV;
    }
    /* the first sector read once before the clock starts, to choose the call */
    if (absread(t->drive, a->start, 1, buf)) {
        if (absread32(t->drive, a->start, 1, buf)) {
            printf("read error at sector %lu\n", a->start);
            return EX_NODEV;
        }
        t->fat32 = 1;
    }
    run->xfer = xfer_drive;
    run->want = bn_sectors(a->mb, run->ssize);
    printf("Reading %lu MB from %c: in %u-sector blocks%s...\n", a->mb, 'A' + a->drive, run->chunk,
           t->fat32 ? " by INT 21h 7305h" : "");
    bn_go(run);
    if (run->err == BN_E_NONE)
        printf("nothing read at sector %lu\n", run->errlba);
    else if (run->err)
        printf("read error %04X at sector %lu\n", run->err, run->errlba);
    say("DOS drive", run);
    return run->err ? EX_NODEV : EX_OK;
}

/* a disk of the driver, read raw by RDCU_FN_RAWREAD (B3, B4) */
static int bench_disk(struct bn_args *a, struct bn_run *run, struct target *t)
{
    static struct rdcu_diskinfo dk;
    unsigned char __far *pb;
    int other, rc;
    unsigned i, n;
    pb = find(&other);
    if (!pb) {
        if (other >= 0)
            printf("This RDCUBNCH reads interface version %u; the driver has %d.\n", RDCU_API_MAJOR, other);
        else
            printf("RDCUDOS.SYS is not loaded.\n");
        return EX_USAGE;
    }
    rc = call(RDCU_FN_DISKS, 0, 0, 0, buf, BN_BUFSZ);
    if (rc != RDCU_E_OK) return failed(rc, pb);
    n = (unsigned)(req.retlen / sizeof(dk));
    for (i = 0; i < n; i++) {
        _fmemcpy(&dk, buf + i * sizeof(dk), sizeof(dk));
        if (dk.index == (unsigned)a->disk) break;
    }
    if (i == n) {
        printf("No disk %d; RDCUTRDO /P lists the disks.\n", a->disk);
        return EX_NODEV;
    }
    dk.model[sizeof(dk.model) - 1] = 0;
    if (!dk.present) {
        printf("disk%d: %s, no medium\n", a->disk, dk.model);
        return EX_NODEV;
    }
    t->disk = (unsigned)a->disk;
    t->only = a->only;
    run->ssize = dk.ssize;
    run->chunk = bn_chunk(a->chunk, run->ssize);
    if (!run->chunk) {
        printf("Sectors of %lu bytes are not read here.\n", run->ssize);
        return EX_NODEV;
    }
    /* past 32 bits of sectors, the sector numbers' own end */
    run->end = dk.sectors_hi ? 0xFFFFFFFFUL : dk.sectors_lo;
    if (a->start >= run->end) {
        printf("Sector %lu is past the disk's end (%lu sectors).\n", a->start, run->end);
        return EX_NODEV;
    }
    run->xfer = xfer_disk;
    run->want = bn_sectors(a->mb, run->ssize);
    printf("Reading %lu MB from disk%d (%s) in %u-sector blocks%s...\n", a->mb, a->disk, dk.model, run->chunk,
           a->only ? " (device only)" : "");
    bn_go(run);
    if (run->err == BN_E_NONE)
        printf("raw read gave nothing at sector %lu\n", run->errlba);
    else if (run->err)
        printf("raw read failed (%d) at sector %lu\n", run->err, run->errlba);
    else if (run->atend)
        printf("The disk ends at sector %lu.\n", run->end);
    say("Raw disk", run);
    if (run->err > 0) return failed(run->err, pb);
    return run->err ? EX_NODEV : EX_OK;
}

/* a new file written, closed, read back and deleted (B7, question 581) */
static int bench_file(struct bn_args *a, struct bn_run *run, struct target *t)
{
    int h, ex = EX_OK;
    unsigned long wrote;
    run->ssize = 512;
    run->chunk = bn_chunk(a->chunk, 512);
    run->want = bn_sectors(a->mb, 512);
    _fmemset(buf, 0xA5, BN_BUFSZ);
    if (_dos_creatnew(a->file, _A_NORMAL, &h)) {
        printf("Cannot create %s: it is there already, or DOS refused it.\n", a->file);
        return EX_NODEV;
    }
    printf("Writing and reading %lu MB of %s in %u-sector blocks...\n", a->mb, a->file, run->chunk);
    t->handle = h;
    t->closed_bad = 0;
    run->xfer = xfer_write;
    run->finish = close_file;
    bn_go(run);
    if (run->err) {
        printf("write error at %lu KB\n", run->done / 2);
        ex = EX_NODEV;
    }
    if (t->closed_bad) {
        printf("Cannot close %s.\n", a->file);
        ex = EX_NODEV;
    }
    say("File write", run);
    wrote = run->done;
    if (wrote && ex == EX_OK) {
        if (_dos_open(a->file, 0, &h)) {
            printf("Cannot open %s.\n", a->file);
            ex = EX_NODEV;
        } else {
            t->handle = h;
            t->closed_bad = 0;
            run->xfer = xfer_read;
            run->want = wrote;
            bn_go(run);
            if (run->err) {
                printf("read error at %lu KB\n", run->done / 2);
                ex = EX_NODEV;
            }
            if (t->closed_bad) {
                printf("Cannot close %s.\n", a->file);
                ex = EX_NODEV;
            }
            say("File read", run);
        }
    }
    if (remove(a->file)) {
        printf("Cannot delete %s.\n", a->file);
        ex = EX_NODEV;
    }
    return ex;
}

static void usage(void)
{
    printf("usage: RDCUBNCH d: [/M:mb] [/B:sectors] [/S:start]\n"
           "       RDCUBNCH /U:disk [/M:mb] [/B:sectors] [/S:start] [/N]   (a disk of the driver, see RDCUTRDO /P)\n"
           "       RDCUBNCH /F:file [/M:mb] [/B:sectors]   (writes a new file, reads it back, deletes it)\n"
           "  /N  measure the device only, without copying into DOS memory\n");
}

int main(int argc, char **argv)
{
    struct bn_args a;
    static struct bn_run run;
    static struct target t;
    const char *bad;
    int rc;
    unsigned seg;
    printf("RDC USB Disk Read Benchmark " RDCU_PKG_VERSION "\n");
    if (_dos_allocmem(0x1000, &seg)) {
        printf("not enough memory\n");
        return EX_USAGE;
    }
    buf = MK_FP(seg, 0);
    rc = bn_args(argc, argv, &a, &bad);
    if (rc != BN_OK) {
        if (rc == BN_BAD) {
            if (bad)
                printf("Not understood: %s\n", bad);
            else
                printf("One of d:, /U and /F; /N with /U only; /S not with /F.\n");
        }
        usage();
        return EX_USAGE;
    }
    run.clock = clock_of;
    run.ctx = &t;
    run.start = a.start;
    if (a.file) return bench_file(&a, &run, &t);
    if (a.drive >= 0) return bench_drive(&a, &run, &t);
    return bench_disk(&a, &run, &t);
}
