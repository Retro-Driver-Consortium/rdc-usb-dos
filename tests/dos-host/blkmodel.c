/* blkmodel.c - the body's block layer (src/common/rdcublk.c, WINUSB's blk.c
   arrived) against disks of 512- and 4,096-byte blocks, MBR and GPT tables,
   and volumes above 2 GB and beyond 2 TB (design record 0002, section 4.25;
   roadmap tasks 3.3 and 3.4); blk_flush_all over the disks registered (section
   4.28); and the file systems named, the sectors read for them and the placeholders
   (section 4.37; roadmap task 3.9).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build.

   What blk.c asks of its host (rdcublk.h) is this file's: a control block in
   memory, kprintf into a buffer the cases read, plat_rm a table of buffers. A
   disk is a fake of its own: its blocks kept only where written (so that a
   disk of terabytes costs nothing), every rw call checked to be within the
   disk and within the largest transfer. Each case makes a disk, registers it
   as a stick plugged in after loading, checks the units it got and the DOS
   requests on them, and unregisters it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcucpu.h"

void *rdcu_memcpy(void *d, const void *s, u32 n) { return memcpy(d, s, n); }
void *rdcu_memset(void *d, int c, u32 n) { return memset(d, c, n); }
int rdcu_memcmp(const void *a, const void *b, u32 n) { return memcmp(a, b, n); }

#include "rdcublk.h"
#include "rdcuq64.c"

static unsigned checks, failures;
static char logbuf[8192];
static int loglen;
int rdcu_blk_debug = 1;
static u8 cbmem[WIN_CBTOTAL + 64];
struct wincb *cb;

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (loglen < (int)sizeof(logbuf) - 256) loglen += vsprintf(logbuf + loglen, fmt, ap);
    va_end(ap);
}

u32 crc32(u32 crc, const void *p, u32 n)
{
    const u8 *b = p;                        /* any that tells two sectors apart */
    crc += n;
    while (n--) crc = crc * 31 + *b++;
    return crc;
}

static int kmalloc_fail;        /* the Nth allocation from now fails; 0 none */

void *kmalloc_align(u32 size, u32 align)
{
    (void)align;
    if (kmalloc_fail && !--kmalloc_fail) return NULL;
    return malloc(size);
}

static u8 *rm[8];
void *plat_rm(u32 segoff) { return rm[segoff & 7]; }
void plat_unit_changed(int unit) { (void)unit; }
static char lost[16];           /* the letters said as not written, in order */
static int nlost, no_text;      /* no_text: the screen shows graphics */
int plat_lost_say(int letter)
{
    if (no_text) return 0;
    if (nlost < 15) lost[nlost++] = (char)letter;
    lost[nlost] = 0;
    return 1;
}
static unsigned matches;         /* disks offered to the BIOS match */
void rdcu_bios_match(struct blkdev *d) { (void)d; matches++; }

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("blkmodel: FAIL %s\n", what);
    }
}

/* ---- a fake disk: blocks kept where written ---- */

struct blk { u64 lba; struct blk *next; u8 data[1]; };
struct fdisk {
    struct blkdev b;
    struct blk *list[64];
    u32 calls, bad;
    u64 lastlba;
    u64 hi;                                 /* the end of the highest read */
    u64 fail0, fail1;                       /* reads of blocks fail0 to fail1 - 1 fail */
    u32 skip;                               /* that many of them still done first */
    u32 writes;
    int wfail;                              /* what the next writes answer, 0 done */
};

static u8 *blockp(struct fdisk *f, u64 lba, int make)
{
    struct blk **h = &f->list[(u32)lba & 63], *x;
    for (x = *h; x; x = x->next)
        if (x->lba == lba) return x->data;
    if (!make) return NULL;
    x = calloc(1, sizeof(*x) + f->b.ssize);
    x->lba = lba;
    x->next = *h;
    *h = x;
    return x->data;
}

static int frw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr)
{
    struct fdisk *f = (struct fdisk *)d->priv;
    u8 *b = buf;
    u32 i;
    f->calls++;
    if (cnt == 0 || cnt > d->maxxfer || lba + cnt > d->sectors) {
        f->bad++;
        return -1;
    }
    f->lastlba = lba;
    if (wr) f->writes++;
    if (wr && f->wfail) return f->wfail;
    if (!wr && lba + cnt > f->hi) f->hi = lba + cnt;
    if (!wr && lba < f->fail1 && lba + cnt > f->fail0) {
        if (!f->skip) return -1;
        f->skip--;
    }
    for (i = 0; i < cnt; i++, b += d->ssize) {
        u8 *p = blockp(f, lba + i, wr);
        if (wr) memcpy(p, b, d->ssize);
        else if (p) memcpy(b, p, d->ssize);
        else memset(b, 0, d->ssize);
    }
    return 0;
}

static struct blkops fops = { frw, NULL, NULL };

static void fd_make(struct fdisk *f, u32 ssize, u64 sectors, u32 key)
{
    u32 i;
    for (i = 0; i < 64; i++) {
        while (f->list[i]) {
            struct blk *x = f->list[i];
            f->list[i] = x->next;
            free(x);
        }
    }
    memset(f, 0, sizeof(*f));
    f->b.ops = &fops;
    f->b.priv = f;
    f->b.key = key;
    f->b.ssize = ssize;
    f->b.sectors = sectors;
    f->b.maxxfer = BOUNCE_SIZE / ssize;
    f->b.kind = DK_USB;
    f->b.removable = 1;
    f->b.present = 1;
    strcpy(f->b.model, "MODEL");
}

/* bytes at a 512-byte sector of the disk, whatever its block size */
static void put512(struct fdisk *f, u64 s512, const u8 *data, u32 len)
{
    u32 spd = f->b.ssize / 512;
    while (len) {
        u8 *p = blockp(f, s512 / spd, 1) + (u32)(s512 % spd) * 512;
        memcpy(p, data, 512);
        data += 512;
        len -= 512;
        s512++;
    }
}

static int get512(struct fdisk *f, u64 s512, u8 *out)
{
    u32 spd = f->b.ssize / 512;
    u8 *p = blockp(f, s512 / spd, 0);
    if (p == NULL) {
        memset(out, 0, 512);
        return 0;
    }
    memcpy(out, p + (u32)(s512 % spd) * 512, 512);
    return 1;
}

static void le16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void le32(u8 *p, u32 v) { le16(p, v & 0xFFFF); le16(p + 2, v >> 16); }
static void le64(u8 *p, u64 v) { le32(p, (u32)v); le32(p + 4, (u32)(v >> 32)); }

/* volume boot sectors with 512-byte sectors in their BPB (bps another size where asked) */
static void fat16_bs(u8 *b, u32 total, u32 hidden, const char *label, u32 bps)
{
    memset(b, 0, 512);
    b[0] = 0xEB; b[1] = 0x3C; b[2] = 0x90;
    memcpy(b + 3, "MSDOS5.0", 8);
    le16(b + 11, bps);
    b[13] = 4;                              /* sectors per cluster */
    le16(b + 14, 1);                        /* reserved */
    b[16] = 2;                              /* FATs */
    le16(b + 17, 512);                      /* root entries */
    if (total < 65536) le16(b + 19, total);
    else le32(b + 32, total);
    b[21] = 0xF8;
    le16(b + 22, 64);                       /* sectors per FAT */
    le16(b + 24, 63);
    le16(b + 26, 255);
    le32(b + 28, hidden);
    b[38] = 0x29;
    le32(b + 39, 0x12345678UL);
    memcpy(b + 43, label, 11);
    memcpy(b + 54, "FAT16   ", 8);
    b[510] = 0x55; b[511] = 0xAA;
}

static void fat32_bs(u8 *b, u32 total, u32 hidden, const char *label)
{
    memset(b, 0, 512);
    b[0] = 0xEB; b[1] = 0x58; b[2] = 0x90;
    memcpy(b + 3, "MSWIN4.1", 8);
    le16(b + 11, 512);
    b[13] = 8;
    le16(b + 14, 32);
    b[16] = 2;
    b[21] = 0xF8;
    le16(b + 24, 63);
    le16(b + 26, 255);
    le32(b + 28, hidden);
    le32(b + 32, total);
    le32(b + 36, total / 8 / 128 + 1);      /* sectors per FAT */
    le32(b + 44, 2);                        /* the root directory's cluster */
    b[66] = 0x29;
    le32(b + 67, 0x9ABCDEF0UL);
    memcpy(b + 71, label, 11);
    memcpy(b + 82, "FAT32   ", 8);
    b[510] = 0x55; b[511] = 0xAA;
}

/* an MBR of up to four entries: type, start and size in the disk's own blocks */
static void mbr(u8 *b, int n, const u8 *type, const u32 *start, const u32 *size)
{
    int i;
    memset(b, 0, 512);
    for (i = 0; i < n; i++) {
        u8 *e = b + 446 + i * 16;
        e[4] = type[i];
        le32(e + 8, start[i]);
        le32(e + 12, size[i]);
    }
    b[510] = 0x55; b[511] = 0xAA;
}

/* a GPT: the protective MBR, the header at block 1, the entries from block 2 (128 bytes
   each); first and last blocks in the disk's own blocks, a type GUID that is not zero */
static void gpt(struct fdisk *f, int n, const u64 *first, const u64 *last)
{
    u32 spd = f->b.ssize / 512;
    u8 b[512], e[512];
    u8 t = 0xEE;
    u32 one = 1, all = 0xFFFFFFFFUL;
    int i;
    mbr(b, 1, &t, &one, &all);
    put512(f, 0, b, 512);
    memset(b, 0, 512);
    memcpy(b, "EFI PART", 8);
    le32(b + 8, 0x00010000UL);
    le32(b + 12, 92);
    le64(b + 24, 1);
    le64(b + 72, 2);                        /* the entries' first block */
    le32(b + 80, 128);
    le32(b + 84, 128);
    put512(f, spd, b, 512);
    memset(e, 0, 512);
    for (i = 0; i < n; i++) {
        u8 *x = e + (i % 4) * 128;
        memset(x, 0xA2, 16);                /* a type GUID */
        memset(x + 16, 0x11 + i, 16);       /* the partition's own GUID */
        le64(x + 32, first[i]);
        le64(x + 40, last[i]);
        if (i % 4 == 3 || i == n - 1) {
            put512(f, 2 * spd + i / 4, e, 512);
            memset(e, 0, 512);
        }
    }
}

/* ---- DOS's requests ---- */

static u8 pkt[32];
static u8 io[128 * 1024];

static u16 status(void) { return (u16)(pkt[3] | (pkt[4] << 8)); }

static u16 req(u8 unit, u8 cmd)
{
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x1E;
    pkt[1] = unit;
    pkt[2] = cmd;
    blk_dos_request(pkt);
    return status();
}

/* a read or write of n sectors from start of the unit; start of 65,535 and more by the
   32-bit field (DOS 4 and later: FFFFh in the 16-bit one) */
static u16 rw(u8 unit, int wr, u32 start, u16 n, u8 *buf)
{
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x1E;
    pkt[1] = unit;
    pkt[2] = (u8)(wr ? 0x08 : 0x04);
    rm[1] = buf;
    le32(pkt + 0x0E, 1);
    le16(pkt + 0x12, n);
    if (start >= 0xFFFF) {
        le16(pkt + 0x14, 0xFFFF);
        le32(pkt + 0x1A, start);
    } else {
        le16(pkt + 0x14, start);
    }
    blk_dos_request(pkt);
    return status();
}

/* the media check and the build BPB DOS makes before its first access */
static void mount(u8 unit)
{
    req(unit, 0x01);
    req(unit, 0x02);
}

static int logged(const char *s) { return strstr(logbuf, s) != NULL; }

static struct fdisk fd;

static void plug(void)
{
    loglen = 0;
    logbuf[0] = 0;
    blk_register(&fd.b);
}

static void unplug(void)
{
    blk_unregister(&fd.b);
}

static struct winunit *U(int i) { return &cb->units[i]; }

static void fill(u8 *p, u32 n, u32 seed)
{
    u32 i;
    for (i = 0; i < n; i++) p[i] = (u8)((i * 7 + seed) ^ (i >> 9));
}

/* ---- the cases ---- */

static void case_mbr512(void)
{
    u8 b[512], t = 0x06;
    u32 s = 63, n = 200000;
    fd_make(&fd, 512, 262144, 0x1001);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n, 63, "STICK512   ", 512);
    put512(&fd, 63, b, 512);
    cb->dosver = 0x0616;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 63 && U(0)->sectors == n, "512: one FAT16 unit at 63");
    mount(0);
    check(rw(0, 0, 0, 1, io) == 0x0100 && memcmp(io, b, 512) == 0, "512: the unit's sector 0 is the boot sector");
    fd.calls = 0;
    check(rw(0, 0, 0xFFFFFFF0UL, 32, io) == 0x8108 && fd.calls == 0,
          "512: a read from sector FFFFFFF0h of 32 sectors (its end wrapping past 2^32): not found, nothing read");
    check(rw(0, 1, 0xFFFFFFF0UL, 32, io) == 0x8108 && fd.calls == 0, "512: the same write: not found, nothing written");
    check(rw(0, 0, n - 1, 2, io) == 0x8108 && rw(0, 0, n - 2, 2, io) == 0x0100,
          "512: two sectors from the last but one read, from the last not found");
    {
        u8 *ip = io + 512;              /* read track (IOCTL 0Dh 61h): a sector near 2^32 by its CHS */
        memset(pkt, 0, sizeof(pkt));
        pkt[0] = 0x17;
        pkt[1] = 0;
        pkt[2] = 0x13;
        pkt[0x0D] = 0x08;
        pkt[0x0E] = 0x61;
        rm[2] = ip;
        rm[3] = io;
        le32(pkt + 0x13, 2);
        memset(ip, 0, 16);
        le16(ip + 1, 254);              /* head */
        le16(ip + 3, 65535);            /* cylinder: 65535 x 255 x 63 + 254 x 63 + sector */
        le16(ip + 5, 50);               /* sector */
        le16(ip + 7, 32);               /* count */
        le32(ip + 9, 3);
        fd.calls = 0;
        blk_dos_request(pkt);
        check(status() == 0x8108 && fd.calls == 0, "512: read track beyond the volume: not found, nothing read");
        /* write track (41h): an NVMe disk's made at its own sector, or not at all */
        fd.b.kind = DK_NVME;
        memset(io, 0xA5, 512);
        ip = io + 1024;
        rm[2] = ip;
        rm[3] = io;
        memset(ip, 0, 16);
        pkt[0x0E] = 0x41;
        le16(ip + 1, 1);                /* head 1, sector 0: LBA 63, the volume's first */
        le16(ip + 7, 1);
        le32(ip + 9, 3);
        fd.calls = fd.writes = 0;
        U(0)->state |= US_CHANGED;
        blk_dos_request(pkt);
        check(status() == 0x810F && fd.calls == 0, "512: write track to a unit DOS has not mounted anew: refused, nothing written");
        U(0)->state &= ~US_CHANGED;
        le16(ip + 1, 0);
        le16(ip + 5, 62);               /* LBA 62: before the volume */
        blk_dos_request(pkt);
        check(status() == 0x8108 && fd.calls == 0, "512: write track before the volume: not found, nothing written");
        fd.b.kind = DK_USB;             /* a USB disk's: as WINUSB has it */
        fd.writes = 0;
        blk_dos_request(pkt);
        check(status() == 0x0100 && fd.writes == 1,
              "512: a USB disk's write track below the hidden sectors: taken as the volume's own sector");
        fd.b.kind = DK_NVME;
        fd.calls = fd.writes = 0;
        {
            u8 g[8];
            memcpy(g, U(0)->bpb + 13, 8);
            le16(U(0)->bpb + 13, 4);        /* 4 sectors, 32768 heads, no hidden sectors */
            le16(U(0)->bpb + 15, 32768);
            le32(U(0)->bpb + 17, 0);
            le16(ip + 3, 32768);
            le16(ip + 5, 0);
            blk_dos_request(pkt);
            check(status() == 0x8108 && fd.calls == 0, "512: write track whose address passes 32 bits: not found, nothing written");
            memcpy(U(0)->bpb + 13, g, 8);
        }
        le16(ip + 1, 1);
        le16(ip + 3, 0);
        le16(ip + 5, 5);
        blk_dos_request(pkt);
        check(status() == 0x0100 && fd.writes == 1 && rw(0, 0, 5, 1, io + 2048) == 0x0100 && !memcmp(io, io + 2048, 512),
              "512: write track within the volume: at its own sector");
    }
    unplug();
    check(!(U(0)->state & US_PRESENT), "512: the unit empty after the disk went");
}

/* the CRC-32 the disk's record keeps of its first 512 bytes (record 0010, section 9) */
static void case_first(u32 bs)
{
    u8 b[512], t = 0x06;
    u32 s = 64, n = 80000;
    fd_make(&fd, bs, 40000, 0x1077);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    check(fd.b.crc0 == 0, "first sector: not known before a read");
    plug();
    check(fd.b.crc0 == crc32(0, b, 512), "first sector: known once registered");
    check(blk_read_abs(&fd.b, 1000, 8, io) == 0 && fd.b.crc0 == crc32(0, b, 512), "first sector: another read leaves it");
    b[440] ^= 0x55;
    memcpy(io, b, 512);
    fill(io + 512, 1024, 5);
    check(blk_write_abs(&fd.b, 0, 3, io) == 0 && fd.b.crc0 == crc32(0, b, 512), "first sector: a write over it is seen");
    fd.wfail = -3;
    check(blk_write_abs(&fd.b, 1000, 8, io) != 0 && fd.b.crc0 == crc32(0, b, 512), "first sector: a failed write elsewhere leaves it");
    check(blk_write_abs(&fd.b, 0, 8, io) != 0 && fd.b.crc0 == 0, "first sector: not known after a write that failed");
    fd.wfail = 0;
    unplug();
}

/* record 0002, section 4.55: what may not be on the disk, told once */
#define TAKE()  blk_lost_take(fd.b.key, fd.b.key2, fd.b.sectors, fd.b.ssize)
#define HAS()   blk_lost_has(fd.b.key, fd.b.key2, fd.b.sectors, fd.b.ssize)

static void case_unwritten(u32 bs)
{
    u8 b[512], t = 0x06;
    u32 s = 64, n = 32768;
    fd_make(&fd, bs, 40000, 0x1078);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n * (bs / 512), s * (bs / 512), "STICKLOST  ", 512);
    put512(&fd, s * (bs / 512), b, 512);
    plug();
    fill(io, 8 * 512, 9);
    check(blk_write_abs(&fd.b, 1000, 8, io) == 0 && !TAKE(), "lost: a write made leaves nothing");
    fd.wfail = -1;
    check(blk_write_abs(&fd.b, 1000, 8, io) != 0, "lost: a write fails");
    check(TAKE(), "lost: a failed write is kept");
    check(!TAKE(), "lost: told once");
    blk_write_abs(&fd.b, 1000, 8, io);
    blk_write_abs(&fd.b, 1000, 8, io);
    fd.wfail = 0;
    check(blk_write_abs(&fd.b, 1000, 8, io) == 0 && !TAKE(), "lost: made at a retry, nothing kept");
    fd.wfail = -1;
    blk_write_abs(&fd.b, 1000, 8, io);
    fd.wfail = 0;
    blk_write_abs(&fd.b, 1008, 8, io);
    check(TAKE(), "lost: a write beside it does not cover it");
    fd.wfail = -1;
    blk_write_abs(&fd.b, 1000, 8, io);
    fd.wfail = 0;
    blk_write_abs(&fd.b, 1002, 4, io);
    check(TAKE(), "lost: a write inside it does not cover it");
    fd.wfail = -1;
    blk_write_abs(&fd.b, 1000, 8, io);
    fd.wfail = 0;
    blk_write_abs(&fd.b, 996, 8, io);
    blk_write_abs(&fd.b, 1004, 8, io);
    check(!TAKE(), "lost: covered from both its ends");
    fd.wfail = -1;
    blk_write_abs(&fd.b, 1000, 8, io);
    blk_write_abs(&fd.b, 2000, 8, io);
    blk_write_abs(&fd.b, 3000, 8, io);
    fd.wfail = 0;
    blk_write_abs(&fd.b, 1000, 8, io);
    blk_write_abs(&fd.b, 3000, 8, io);
    check(TAKE(), "lost: three failures, the one not made again kept");
    fd.wfail = -1;
    blk_write_abs(&fd.b, 1000, 8, io);
    blk_write_abs(&fd.b, 2000, 8, io);
    blk_write_abs(&fd.b, 3000, 8, io);
    fd.wfail = 0;
    blk_write_abs(&fd.b, 3000, 8, io);
    blk_write_abs(&fd.b, 1000, 8, io);
    blk_write_abs(&fd.b, 2000, 8, io);
    check(!TAKE(), "lost: three failures, all made again");
    fd.wfail = -1;
    for (s = 0; s < 5; s++) blk_write_abs(&fd.b, 1000 + 100 * s, 8, io);
    fd.wfail = 0;
    for (s = 0; s < 4; s++) blk_write_abs(&fd.b, 1000 + 100 * s, 8, io);
    check(TAKE(), "lost: past the places, the fifth not made again kept");
    fd.wfail = -3;
    check(blk_write_abs(&fd.b, 1000, 8, io) != 0 && TAKE(), "lost: a protection refusal by a disk not known protected is kept");
    fd.wfail = 0;
    fd.b.wprot = 1;
    check(blk_write_abs(&fd.b, 1000, 8, io) != 0 && !TAKE(), "lost: a write to a protected disk is not kept");
    fd.b.wprot = 0;
    /* a write request never made (the enhanced mode driver's): kept as a failed one */
    mount(0);
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x1E;
    pkt[2] = 0x08;
    rm[1] = io;
    le32(pkt + 0x0E, 1);
    le16(pkt + 0x12, 4);
    le16(pkt + 0x14, 100);
    check(blk_dos_dropped(pkt) && HAS() && HAS(), "lost: a dropped write is kept, and asked without forgetting");
    blk_dos_request(pkt);
    check(status() == 0x0100 && !TAKE(), "lost: DOS's retry of it made, nothing kept");
    /* an NVMe disk keeps its own marks: none here, for a dropped write neither */
    fd.b.kind = DK_NVME;
    fd.wfail = -1;
    check(blk_write_abs(&fd.b, 1000, 8, io) != 0 && !HAS(), "lost: an NVMe disk's failed write makes no mark here");
    fd.wfail = 0;
    s = fd.writes;
    check(blk_dos_dropped(pkt) && fd.writes == s && !HAS(), "lost: an NVMe disk's dropped write marks nothing");
    s = 64;
    TAKE();
    if (bs > 512) {
        /* part of a sector whose read fails: no write sent, nothing told or marked here */
        fd.fail0 = 0;
        fd.fail1 = fd.b.sectors;
        s = fd.writes;
        check(blk_write_abs(&fd.b, 1001, 1, io) != 0 && fd.writes == s && !HAS(),
              "lost: an NVMe disk's partial write whose read failed: nothing marked here");
        fd.fail1 = 0;
        s = 64;
    }
    fd.b.kind = DK_USB;
    fd.b.wprot = 1;
    check(!blk_dos_dropped(pkt) && !HAS(), "lost: a disk protected since its mount drops nothing");
    fd.b.wprot = 0;
    pkt[2] = 0x04;
    check(!blk_dos_dropped(pkt) && !HAS(), "lost: a dropped read is nothing");
    pkt[2] = 0x08;
    le16(pkt + 0x14, 0xFFFF);
    le32(pkt + 0x1A, U(0)->sectors - 2);       /* its last two sectors and two past them */
    check(!blk_dos_dropped(pkt) && !HAS(), "lost: a dropped write past the volume would not have been made");
    le16(pkt + 0x14, 100);
    U(0)->state |= US_WPROT;
    check(!blk_dos_dropped(pkt) && !HAS(), "lost: nor one to a unit write-protected");
    U(0)->state &= ~US_WPROT;
    U(0)->state |= US_FOREIGN;
    check(!blk_dos_dropped(pkt) && !HAS(), "lost: nor one to a volume DOS cannot mount");
    U(0)->state &= ~US_FOREIGN;
    unplug();
}

static void case_mbr4k(void)
{
    u8 b[512], t = 0x06, dev[4096], w[8192], r[8192];
    u32 s = 256, n = 32768, i;     /* in 4 KB blocks: 1 MB in, 128 MB */
    int ok;
    fd_make(&fd, 4096, 65536, 0x1002);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n * 8, 2048, "STICK4K    ", 512);
    put512(&fd, 2048, b, 512);
    for (i = 1; i < 16; i++) {           /* the rest of blocks 256 and 257, known bytes */
        u8 x[512];
        fill(x, 512, i);
        put512(&fd, 2048 + i, x, 512);
    }
    cb->dosver = 0x0616;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 2048 && U(0)->sectors == n * 8,
          "4K: the table's blocks read as 4 KB: the unit at 512-byte sector 2048, eight times the size");
    check(logged("disk") && !logged("no volume"), "4K: the volume is DOS's");
    mount(0);
    check(rw(0, 0, 0, 1, io) == 0x0100 && memcmp(io, b, 512) == 0, "4K: the unit's sector 0 is the boot sector");
    /* one 512-byte sector inside a block: read, changed, written whole */
    fill(w, 512, 99);
    fd.bad = 0;
    check(rw(0, 1, 3, 1, w) == 0x0100, "4K: a write of one sector inside a block done");
    memcpy(dev, blockp(&fd, 256, 0), 4096);
    ok = memcmp(dev, b, 512) == 0 && memcmp(dev + 1536, w, 512) == 0;
    for (i = 1; i < 8 && ok; i++) {
        u8 x[512];
        if (i == 3) continue;
        fill(x, 512, i);
        ok = memcmp(dev + i * 512, x, 512) == 0;
    }
    check(ok, "4K: the write changed its 512 bytes of the block, and nothing else");
    /* five sectors across two blocks */
    fill(w, 5 * 512, 7);
    check(rw(0, 1, 6, 5, w) == 0x0100, "4K: a write across two blocks done");
    check(rw(0, 0, 6, 5, r) == 0x0100 && memcmp(r, w, 5 * 512) == 0, "4K: read back across two blocks");
    get512(&fd, 2048 + 3, r);
    fill(w, 512, 99);
    check(memcmp(r, w, 512) == 0, "4K: the earlier sector of the first block kept");
    {
        u8 x[512];
        get512(&fd, 2048 + 11, r);
        fill(x, 512, 11);
        check(memcmp(r, x, 512) == 0, "4K: the second block's sectors after the write kept");
    }
    /* 200 sectors from an odd sector: more than one 64 KB transfer, each within the largest */
    fill(io, 200 * 512, 3);
    check(rw(0, 1, 1001, 200, io) == 0x0100, "4K: 100 KB written from an odd sector");
    memset(io, 0, 200 * 512);
    check(rw(0, 0, 1001, 200, io) == 0x0100, "4K: 100 KB read back");
    {
        u8 *cmp = malloc(200 * 512);
        fill(cmp, 200 * 512, 3);
        check(memcmp(io, cmp, 200 * 512) == 0, "4K: the 100 KB as written");
        free(cmp);
    }
    check(fd.bad == 0, "4K: every transfer within the disk and within 16 blocks");
    unplug();
}

static void case_4k_bps(void)
{
    u8 b[512], t = 0x06;
    u32 s = 256, n = 32768;
    fd_make(&fd, 4096, 65536, 0x1003);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n, 256, "NATIVE4K   ", 4096);
    put512(&fd, 2048, b, 512);
    plug();
    check((U(0)->state & US_FOREIGN) && memcmp(U(0)->label, "UNKNOWN    ", 11) == 0 && !(U(1)->state & US_PRESENT),
          "4K: a FAT volume of 4 KB sectors, which this DOS cannot mount, a placeholder, UNKNOWN");
    unplug();
}

static void case_gpt512(u16 dosver)
{
    u8 b[512];
    u64 first[3] = { 2048, 67584, 100352 }, last[3] = { 2048 + 65535, 67584 + 32767, 100352 + 131071 };
    static const u8 msr[16] = { 0x16, 0xE3, 0xC9, 0xE3, 0x5C, 0x0B, 0xB8, 0x4D, 0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE };
    fd_make(&fd, 512, 262144, 0x1004 + dosver);
    gpt(&fd, 3, first, last);
    get512(&fd, 2, b);
    memcpy(b + 128, msr, 16);
    put512(&fd, 2, b, 512);
    fat16_bs(b, 65536, 2048, "GPTFAT16   ", 512);
    put512(&fd, 2048, b, 512);
    fat32_bs(b, 131072, 100352, "GPTFAT32   ");
    put512(&fd, 100352, b, 512);
    cb->dosver = dosver;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 2048 && U(0)->sectors == 65536 && !(U(0)->state & US_FOREIGN),
          dosver < 0x070A ? "GPT, DOS 6.22: the FAT16 entry a unit" : "GPT, DOS 7.10: the FAT16 entry a unit");
    check((U(1)->state & US_PRESENT) && U(1)->lba == 100352 && U(1)->sectors == 131072,
          "GPT: the FAT32 entry the second unit; Microsoft's reserved entry none");
    if (dosver < 0x070A) {
        check((U(1)->state & US_FOREIGN) && memcmp(U(1)->label, "FAT32", 5) == 0,
              "GPT, DOS 6.22: the FAT32 entry WINUSB's placeholder");
    } else {
        u8 *x = (u8 *)cb + WIN_BPBXOFF + WIN_BPBXSIZE;
        mount(1);
        check(!(U(1)->state & US_FOREIGN) && x[0] == 0 && x[1] == 2 && x[25] != 0,
              "GPT, DOS 7.10: the FAT32 entry a FAT32 unit with its 53-byte BPB");
        check(rw(1, 0, 0, 1, io) == 0x0100 && memcmp(io, b, 512) == 0, "GPT, DOS 7.10: the FAT32 unit's boot sector");
    }
    mount(0);
    fat16_bs(b, 65536, 2048, "GPTFAT16   ", 512);
    check(rw(0, 0, 0, 1, io) == 0x0100 && memcmp(io, b, 512) == 0, "GPT: the FAT16 unit's boot sector");
    unplug();
}

static void case_gpt4k(void)
{
    u8 b[512];
    u64 first[1] = { 256 }, last[1] = { 256 + 16383 };
    fd_make(&fd, 4096, 65536, 0x1100);
    gpt(&fd, 1, first, last);
    fat16_bs(b, 16384 * 8, 2048, "GPT4K      ", 512);
    put512(&fd, 2048, b, 512);
    cb->dosver = 0x0616;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 2048 && U(0)->sectors == 131072,
          "GPT, 4K: the header and entries read from 4 KB blocks 1 and 2, the unit at sector 2048");
    mount(0);
    check(rw(0, 0, 0, 1, io) == 0x0100 && memcmp(io, b, 512) == 0, "GPT, 4K: the unit's boot sector");
    unplug();
}

/* 6 GB: a FAT32 volume of 5 GB from sector 63, a FAT16 volume from beyond 4 GB */
static void case_big(u16 dosver)
{
    u8 b[512], b2[512], t[2] = { 0x0C, 0x06 }, x[1024];
    u32 s[2] = { 63, 11000000UL }, n[2] = { 10485760UL - 63, 131072 };
    fd_make(&fd, 512, 12582912UL, 0x1200 + dosver);
    mbr(b, 2, t, s, n);
    put512(&fd, 0, b, 512);
    fat32_bs(b, n[0], 63, "BIG32      ");
    put512(&fd, 63, b, 512);
    fat16_bs(b2, n[1], s[1], "HIGH16     ", 512);
    put512(&fd, s[1], b2, 512);
    cb->dosver = dosver;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->sectors == n[0], "6 GB: the 5 GB volume a unit");
    check((U(1)->state & US_PRESENT) && U(1)->lba == 11000000UL && !(U(1)->state & US_FOREIGN),
          "6 GB: the FAT16 volume beyond 4 GB a unit");
    mount(1);
    check(rw(1, 0, 0, 1, io) == 0x0100 && memcmp(io, b2, 512) == 0 && fd.lastlba == 11000000UL,
          "6 GB: the high volume's boot sector read from sector 11,000,000");
    fill(x, 1024, 5);
    check(rw(1, 1, 70000, 2, x) == 0x0100 && fd.lastlba == 11070000UL, "6 GB: two sectors written at the high volume's 70,000 (32-bit field)");
    memset(io, 0, 1024);
    check(rw(1, 0, 70000, 2, io) == 0x0100 && memcmp(io, x, 1024) == 0, "6 GB: and read back");
    if (dosver >= 0x070A) {
        mount(0);
        check(!(U(0)->state & US_FOREIGN), "6 GB, DOS 7.10: the FAT32 volume DOS's");
        fill(x, 1024, 9);
        check(rw(0, 1, 9999937UL, 2, x) == 0x0100 && fd.lastlba == 10000000UL,
              "6 GB, DOS 7.10: a write at the FAT32 volume's 9,999,937, sector 10,000,000 of the disk");
        get512(&fd, 10000001UL, io);
        check(memcmp(io, x + 512, 512) == 0, "6 GB, DOS 7.10: on the disk where written");
        check(rw(0, 0, n[0] - 1, 1, io) == 0x0100 && rw(0, 0, n[0], 1, io) == 0x8108,
              "6 GB, DOS 7.10: the volume's last sector read, the one after it not found");
    } else {
        check((U(0)->state & US_FOREIGN) != 0, "6 GB, DOS 6.22: the FAT32 volume the placeholder");
    }
    unplug();
}

/* a 4K disk of 3 TB, GPT, a volume whose start is beyond 2^32 512-byte sectors */
static void case_beyond2t(void)
{
    u8 b[512];
    u64 first[1] = { 600000000UL }, last[1] = { 600000000UL + 16383 };
    u64 s512 = (u64)600000000UL * 8;
    fd_make(&fd, 4096, (u64)805306368UL, 0x1300);
    gpt(&fd, 1, first, last);
    fat16_bs(b, 131072, 0, "BEYOND2T   ", 512);
    put512(&fd, s512, b, 512);
    cb->dosver = 0x0616;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba_hi == (u8)(s512 >> 32) && U(0)->lba == (u32)s512,
          "3 TB, 4K: the unit's start beyond 2^32 sectors, its high byte kept");
    mount(0);
    check(rw(0, 0, 0, 1, io) == 0x0100 && memcmp(io, b, 512) == 0 && fd.lastlba == 600000000UL,
          "3 TB, 4K: the boot sector read from block 600,000,000");
    unplug();
}

/* record 0002, section 4.11: a write dropped after a change is said once, with the unit's
   letter; a refusal with nothing dropped after it says nothing */
static void case_lost(void)
{
    u8 b[512], t[2] = { 0x06, 0x06 };
    u32 s[2] = { 63, 100000UL }, n[2] = { 65536, 65536 };
    fd_make(&fd, 512, 262144, 0x1500);
    mbr(b, 2, t, s, n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n[0], s[0], "FIRST      ", 512);
    put512(&fd, s[0], b, 512);
    fat16_bs(b, n[1], s[1], "SECOND     ", 512);
    put512(&fd, s[1], b, 512);
    cb->dosver = 0x0616;
    plug();
    mount(0);
    mount(1);
    fill(io, 512, 1);
    nlost = 0;
    lost[0] = 0;
    check(rw(0, 1, 100, 1, io) == 0x0100 && !nlost, "lost: a write of an unchanged unit says nothing");
    unplug();
    plug();                                 /* the stick back: both units changed */
    fd.writes = 0;
    check(rw(0, 1, 100, 1, io) == 0x810F && !nlost, "lost: the first write refused: nothing dropped, nothing said");
    check(rw(0, 1, 100, 1, io) == 0x0100 && strcmp(lost, "D") == 0, "lost: the write tried again is dropped: D: said");
    check(rw(0, 1, 101, 1, io) == 0x0100 && rw(0, 1, 102, 1, io) == 0x0100 && strcmp(lost, "D") == 0 && !fd.writes,
          "lost: the writes after it say nothing more, and none is made");
    check(rw(1, 1, 100, 1, io) == 0x810F && rw(1, 1, 100, 1, io) == 0x0100 && strcmp(lost, "DE") == 0,
          "lost: the second unit's own drop: E: said");
    mount(0);
    mount(1);
    nlost = 0;
    lost[0] = 0;
    check(rw(0, 1, 100, 1, io) == 0x0100 && fd.writes == 1 && !nlost, "lost: after DOS built the BPB, written and nothing said");
    unplug();
    check(rw(0, 1, 100, 1, io) == 0x8102 && !nlost, "lost: no disk, the first write not ready: nothing said");
    no_text = 1;
    check(rw(0, 1, 100, 1, io) == 0x0100 && !nlost, "lost: a drop while the screen shows graphics: nothing drawn");
    no_text = 0;
    plug();
    check(rw(0, 0, 0, 1, io) == 0x0100 && strcmp(lost, "D") == 0, "lost: said at the next request with a text screen");
    mount(0);
    mount(1);
    nlost = 0;
    lost[0] = 0;
    unplug();
    plug();
    check(rw(0, 1, 100, 1, io) == 0x810F, "lost: a new change: the first write refused");
    mount(0);
    check(rw(0, 1, 100, 1, io) == 0x0100 && !nlost, "lost: the BPB built before a second write: nothing was dropped, nothing said");
    unplug();
}

/* A disk of 512-byte blocks larger than 2 TB that does not give its size (rdcubm.c: 2^32
   blocks), GPT: the partition below the end a unit; the one across it and the one that starts
   beyond it none, and said in the log */
static void case_beyond2t_512(void)
{
    u8 b[512];
    u64 first[3] = { 2048, 0xFFFF0000UL, ((u64)1 << 32) + 0x100000UL };
    u64 last[3] = { 2048 + 65535, ((u64)1 << 32) + 65535, ((u64)1 << 32) + 0x100000UL + 65535 };
    fd_make(&fd, 512, (u64)1 << 32, 0x1301);
    gpt(&fd, 3, first, last);
    fat16_bs(b, 131072, 0xFFFF0000UL, "ACROSS2T   ", 512);
    put512(&fd, 0xFFFF0000UL, b, 512);
    fat16_bs(b, 65536, 2048, "BELOW2T    ", 512);
    put512(&fd, 2048, b, 512);
    cb->dosver = 0x0616;
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 2048 && !(U(1)->state & US_PRESENT),
          "2^32 blocks: one unit, below the end: none for the volume across it");
    check(logged("partition at sector 100100000h past the disk's end: no drive letter") && fd.b.past == 2,
          "2^32 blocks: the partitions left out are in the log and counted");
    unplug();
    /* a volume across the limit that holds no FAT yet gets no letter either: formatted later
       from its letter it would be written across it */
    fd_make(&fd, 512, (u64)1 << 32, 0x1302);
    {
        u64 f1[1] = { 0xFFFF0000UL }, l1[1] = { ((u64)1 << 32) + 65535 };
        gpt(&fd, 1, f1, l1);
    }
    memset(b, 0, 512);
    memcpy(b + 3, "NTFS    ", 8);
    b[12] = 2;
    put512(&fd, 0xFFFF0000UL, b, 512);
    plug();
    check(!(U(0)->state & US_PRESENT), "2^32 blocks: another file system across the end: no letter");
    unplug();
    /* sixteen entries past the limit, then one below it: those left out take no place */
    fd_make(&fd, 512, (u64)1 << 32, 0x1303);
    {
        u64 f1[17], l1[17];
        int i;
        for (i = 0; i < 16; i++) {
            f1[i] = ((u64)1 << 32) + 0x1000UL * i;
            l1[i] = f1[i] + 0xFFF;
        }
        f1[16] = 2048;
        l1[16] = 2048 + 65535;
        gpt(&fd, 17, f1, l1);
    }
    fat16_bs(b, 65536, 2048, "SEVENTEENTH", 512);
    put512(&fd, 2048, b, 512);
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 2048, "2^32 blocks: the seventeenth entry, below the end, a unit");
    unplug();
}

/* ---- design record 0063: volumes past 2 TB, and tables that name blocks the disk has not ---- */

static int named(int unit, const char *label);

static u32 rnd(void)
{
    static u32 s = 20260001UL;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static u32 written(void)                    /* blocks the disk holds */
{
    struct blk *x;
    u32 i, n = 0;
    for (i = 0; i < 64; i++)
        for (x = fd.list[i]; x; x = x->next) n++;
    return n;
}

/* a FAT32 volume's boot sector at 512-byte sector at, and the blocks where a 32-bit sum would
   land named, so that a wrapped write shows */
static void fat32_at(u64 at, u32 total)
{
    u8 b[512];
    fat32_bs(b, total, (u32)at, "FAR        ");
    put512(&fd, at, b, 512);
}

/* a 3 TB disk of 512-byte blocks: a volume below 2 TB, one across it, two past it, the last to
   the disk's last block, GPT; each written at its ends and around 2^32 */
static void case_past2t(u16 dosver)
{
    static const u64 first[4] = { 2048, 0xFFFF0000UL, 0x100100000UI64, 0x140000000UI64 };
    static const u64 last[4] = { 2048 + 199999, 0x1000EFFFFUI64, 0x13FFFFFFFUI64, 5999999999UI64 };
    u8 c[512];
    int i;
    fd_make(&fd, 512, 6000000000UI64, 0x7000 + dosver);
    gpt(&fd, 4, first, last);
    for (i = 0; i < 4; i++) fat32_at(first[i], (u32)(last[i] - first[i] + 1));
    cb->dosver = dosver;
    plug();
    check(fd.b.past == 0 && !logged("no drive letter"), "3 TB: every partition on the disk");
    for (i = 0; i < 4; i++) {
        u32 n = (u32)(last[i] - first[i] + 1), k;
        u32 at[5];
        at[0] = 1; at[1] = n - 1; at[2] = n - 200;
        at[3] = i == 1 ? 0xFFFFFFFFUL - 0xFFFF0000UL : 70000;       /* i 1: the sector before 2^32 */
        at[4] = n / 2;
        check((U(i)->state & US_PRESENT) && U(i)->lba == (u32)first[i] && U(i)->lba_hi == (u8)(first[i] >> 32) &&
              U(i)->sectors == n, "3 TB: a unit for each, its start whole");
        if (dosver < 0x070A) {
            mount((u8)i);
            check(named(i, "FAT32      ") && rw((u8)i, 1, 1, 1, io) == 0x8100, "3 TB: FAT32 on an older DOS: the placeholder");
            continue;
        }
        mount((u8)i);
        check(!(U(i)->state & US_FOREIGN) && *(u32 *)(U(i)->bpb + 17) == (first[i] >= 65536UI64 * 255 * 63 ? 0 : (u32)first[i]),
              "3 TB: DOS's, its hidden sectors 0 where no cylinder reaches it");
        if (i == 1) {                       /* a boot sector with no geometry: 63 and 255 taken, as for its tracks */
            get512(&fd, first[i], c);
            memset(c + 24, 0, 4);
            put512(&fd, first[i], c, 512);
            mount((u8)i);
            check(*(u32 *)(U(i)->bpb + 17) == 0, "3 TB: no geometry in the boot sector: its hidden sectors 0 too");
        }
        for (k = 0; k < 5; k++) {
            u32 cnt = MIN(n - at[k], 150), had = written(), j;
            fill(io, cnt * 512, rnd());
            check(rw((u8)i, 1, at[k], (u16)cnt, io) == 0x0100, "3 TB: a write");
            check(written() == had + cnt || k == 2, "3 TB: as many blocks written as asked, none elsewhere");
            for (j = 0; j < cnt; j++)
                if (!get512(&fd, first[i] + at[k] + j, c) || memcmp(c, io + j * 512, 512)) break;
            check(j == cnt, "3 TB: each at its own block");
        }
        check(rw((u8)i, 1, n, 1, io) == 0x8108 && rw((u8)i, 1, n - 1, 2, io) == 0x8108 && rw((u8)i, 1, 0xFFFFFFFFUL, 1, io) == 0x8108,
              "3 TB: past the volume: not found");
        get512(&fd, first[i], c);
        check(rw((u8)i, 0, 0, 1, io) == 0x0100 && !memcmp(io, c, 512), "3 TB: the boot sector still its own");
        {   /* the track calls: by the volume's own cylinders where its hidden sectors are 0 */
            u8 *x = io + 512;
            u32 hid = *(u32 *)(U(i)->bpb + 17), rel = 12345, lba = hid + rel;
            memset(pkt, 0, sizeof(pkt));
            pkt[0] = 0x17; pkt[1] = (u8)i; pkt[2] = 0x13; pkt[0x0D] = 0x48; pkt[0x0E] = 0x41;
            rm[2] = x;
            rm[3] = io;
            le32(pkt + 0x13, 2);
            memset(x, 0, 16);
            le16(x + 1, lba / 63 % 255);
            le16(x + 3, lba / 63 / 255);
            le16(x + 5, lba % 63);
            le16(x + 7, 1);
            le32(x + 9, 3);
            fill(io, 512, 77 + i);
            blk_dos_request(pkt);
            check(status() == 0x0100 && get512(&fd, first[i] + rel, c) && !memcmp(c, io, 512), "3 TB: a track call at its place");
        }
    }
    check(fd.bad == 0, "3 TB: no block past the disk asked for");
    unplug();
}

/* 3 TB, an MBR: a primary across 2^32 (its start and size of 32 bits), and a logical drive */
static void case_past2t_mbr(void)
{
    u8 b[512], t[2] = { 0x0C, 0x0F }, lt = 0x0C, c[512];
    u32 s[2] = { 0xF0000000UL, 0xE0000000UL }, n[2] = { 0x40000000UL, 0x10000000UL }, ls = 2048, ln = 0x20000000UL;
    fd_make(&fd, 512, 6000000000UI64, 0x7100);
    mbr(b, 2, t, s, n);
    put512(&fd, 0, b, 512);
    mbr(b, 1, &lt, &ls, &ln);
    put512(&fd, s[1], b, 512);
    fat32_at(s[0], n[0]);
    fat32_at(s[1] + 2048, 0x20000000UL);
    cb->dosver = 0x070A;
    plug();
    mount(0);
    mount(1);
    check(U(0)->lba == s[0] && U(0)->sectors == n[0] && U(1)->lba == s[1] + 2048 && U(1)->sectors == ln &&
          fd.b.past == 0, "3 TB, MBR: a primary and a logical drive across 2^32");
    fill(io, 512, 3);
    check(rw(0, 1, 0x3FFFFFFFUL, 1, io) == 0x0100 && get512(&fd, 0x12FFFFFFFUI64, c) && !memcmp(c, io, 512) &&
          rw(1, 1, 0x1FFFFFFFUL, 1, io) == 0x0100 && get512(&fd, 0x1000007FFUI64, c) && !memcmp(c, io, 512) && fd.bad == 0,
          "3 TB, MBR: the last sector of each written at its place");
    unplug();
}

/* 4 TB, an MBR whose extended partition starts below 2^32: its second table and both drives past it */
static void case_past2t_chain(void)
{
    u8 b[512], t = 0x0F, lt[2] = { 0x0C, 0x05 }, c[512];
    u32 s = 0xFFFF0000UL, n = 0xFFFFFFFFUL, ls[2] = { 0x18000UL, 0x20000000UL }, ln[2] = { 0x10000000UL, 0x20000000UL };
    fd_make(&fd, 512, 8000000000UI64, 0x7110);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    mbr(b, 2, lt, ls, ln);
    put512(&fd, s, b, 512);
    ls[0] = 2048;
    mbr(b, 1, lt, ls, ln);
    put512(&fd, 0x11FFF0000UI64, b, 512);
    fat32_at(0x100008000UI64, ln[0]);
    fat32_at(0x11FFF0800UI64, ln[0]);
    cb->dosver = 0x070A;
    plug();
    mount(0);
    mount(1);
    check(U(0)->lba == 0x8000 && U(0)->lba_hi == 1 && U(1)->lba == 0x1FFF0800UL && U(1)->lba_hi == 1 && fd.b.past == 0,
          "4 TB, MBR: logical drives past 2^32");
    fill(io, 512, 9);
    check(rw(1, 1, 77, 1, io) == 0x0100 && get512(&fd, 0x11FFF084DUI64, c) && !memcmp(c, io, 512) && fd.bad == 0,
          "4 TB, MBR: the second written at its place");
    unplug();
}

/* sixteen entries that start on the disk and end past it, then a good one, in a GPT; and one of
   them with a volume that fits, its table's sector read again after it */
static void case_stale_many(void)
{
    u64 f[19], l[19];
    u8 b[512];
    int i, fits;
    for (fits = 0; fits < 2; fits++) {
        fd_make(&fd, 512, 4000000UL, 0x7350 + fits);
        for (i = 0; i < 16; i++) {
            f[i] = 100000UL + 1000UL * i;
            l[i] = 8000000UL;
        }
        f[16] = 2048; l[16] = 2048 + 65535;
        f[17] = 70000; l[17] = 70000 + 9999;
        f[18] = (u64)1 << 41; l[18] = f[18] + 99;           /* past what a unit reaches too: counted as well */
        gpt(&fd, 19, f, l);
        fat16_bs(b, 65536, 2048, "GOOD       ", 512);
        put512(&fd, 2048, b, 512);
        if (fits) {
            fat16_bs(b, 900, 102000UL, "FITS       ", 512);
            put512(&fd, 102000UL, b, 512);
        }
        plug();
        check((U(fits)->state & US_PRESENT) && U(fits)->lba == 2048 && named(fits + 1, "UNKNOWN    ") && fd.b.past == 17 - fits &&
              (!fits || (U(0)->lba == 102000UL && U(0)->sectors == 4000000UL - 102000UL)) && fd.bad == 0,
              "stale: sixteen that end past the disk hide none after them");
        unplug();
    }
}

/* one past the end after more good ones than the scan keeps: counted all the same, in a GPT and a chain */
static void case_stale_last(void)
{
    u64 f[20], l[20];
    u8 b[512], t = 0x05, lt[2] = { 0x83, 0x05 };
    u32 s = 1000, n = 900000, ls[2] = { 10, 0 }, ln[2] = { 20, 100 };
    int i;
    fd_make(&fd, 512, 4000000UL, 0x7360);
    for (i = 0; i < 20; i++) f[i] = 2048UL + 1000UL * i, l[i] = f[i] + 999;
    f[19] = 5000000UL; l[19] = 5000099UL;
    gpt(&fd, 20, f, l);
    plug();
    check((U(3)->state & US_PRESENT) && fd.b.past == 1 && fd.bad == 0, "stale: the twentieth entry counted");
    unplug();
    fd_make(&fd, 512, 4000000UL, 0x7361);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    for (i = 0; i < 20; i++) {
        ls[0] = i == 19 ? 5000000UL : 10;
        ls[1] = 100UL * (i + 1);
        mbr(b, i == 19 ? 1 : 2, lt, ls, ln);
        put512(&fd, 1000UL + 100UL * i, b, 512);
    }
    plug();
    check((U(3)->state & US_PRESENT) && fd.b.past == 1 && fd.bad == 0, "stale: the twentieth logical drive counted");
    unplug();
}

/* sixteen entries of a kind that holds no volume, past 2^32 blocks, take no place from a FAT volume after them */
static void case_novol_first(void)
{
    static const u8 bios[16] = { 0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6F, 0x6E, 0x74, 0x4E, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49 };
    u64 f[17], l[17];
    u8 b[512];
    int i;
    fd_make(&fd, 512, 6000000000UI64, 0x7365);
    for (i = 0; i < 16; i++) f[i] = 5000000000UI64 + 1000UL * i, l[i] = f[i] + 999;
    f[16] = 2048; l[16] = 2048 + 65535;
    gpt(&fd, 17, f, l);
    for (i = 0; i < 4; i++) {
        int k;
        get512(&fd, 2 + i, b);
        for (k = 0; k < 4; k++) memcpy(b + 128 * k, bios, 16);
        put512(&fd, 2 + i, b, 512);
    }
    fat16_bs(b, 65536, 2048, "GOOD       ", 512);
    put512(&fd, 2048, b, 512);
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 2048 && !U(0)->lba_hi && !(U(1)->state & US_PRESENT) && fd.bad == 0,
          "past 2 TB: sixteen entries with no volume hide none after them");
    unplug();
}

/* a volume whose partition alone passes cylinder 65,535: its tracks counted from the volume are found */
static void case_padded(void)
{
    u64 f = 2048, l = 1999999999UL;
    u8 *x = io + 512, c[512];
    fd_make(&fd, 512, 2000000000UL, 0x7371);
    gpt(&fd, 1, &f, &l);
    fat32_at(f, 1000000UL);
    cb->dosver = 0x070A;
    plug();
    mount(0);
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x17; pkt[2] = 0x13; pkt[0x0D] = 0x48; pkt[0x0E] = 0x41;
    rm[2] = x;
    rm[3] = io;
    le32(pkt + 0x13, 2);
    memset(x, 0, 16);
    le16(x + 1, 0);
    le16(x + 3, 0);
    le16(x + 5, 7);
    le16(x + 7, 1);
    le32(x + 9, 3);
    fill(io, 512, 77);
    blk_dos_request(pkt);
    check(status() == 0x0100 && get512(&fd, 2048 + 7, c) && !memcmp(c, io, 512), "a volume shorter than its partition: a track counted from it is its own");
    unplug();
}

/* a volume that starts in cylinder 65,535 and ends past it: a track call whose cylinder a program cut
   to 16 bits is not found, neither read nor written at the volume's start */
static void case_last_cylinder(void)
{
    u64 f = 65535UI64 * 255 * 63 + 63, l = f + 999999;
    u8 *x = io + 512, c[512];
    u32 k, w;
    fd_make(&fd, 512, 2000000000UL, 0x7370);
    gpt(&fd, 1, &f, &l);
    fat32_at(f, 1000000UL);
    cb->dosver = 0x070A;
    plug();
    mount(0);
    check(*(u32 *)(U(0)->bpb + 17) == (u32)f, "the last cylinder: its hidden sectors kept");
    for (k = 0; k < 3; k++) {
        memset(pkt, 0, sizeof(pkt));
        pkt[0] = 0x17; pkt[2] = 0x13; pkt[0x0D] = 0x48; pkt[0x0E] = 0x41;
        rm[2] = x;
        rm[3] = io;
        le32(pkt + 0x13, 2);
        memset(x, 0, 16);
        le16(x + 1, k == 2 ? 1 : 0);
        le16(x + 3, k == 2 ? 65535 : k);            /* cylinders 65,536 and 65,537 cut; 65,535 */
        le16(x + 7, 1);
        le32(x + 9, 3);
        fill(io, 512, 50 + k);
        w = fd.writes;
        blk_dos_request(pkt);
        if (k < 2) check(status() == 0x8108 && fd.writes == w, "the last cylinder: one cut to 16 bits not found, nothing written");
        else check(status() == 0x0100 && get512(&fd, 65535UI64 * 255 * 63 + 63, c) && !memcmp(c, io, 512), "the last cylinder: itself written at its place");
    }
    unplug();
}

/* partitions of 2^32 blocks and more: NTFS the placeholder, a FAT32 volume in one DOS's */
static void case_huge(void)
{
    static const u64 first[2] = { 2048, 6000000000UI64 }, last[2] = { 5999999999UI64, 11999999999UI64 };
    u8 b[512];
    fd_make(&fd, 512, 12000000000UI64, 0x7200);
    gpt(&fd, 2, first, last);
    memset(b, 0, 512);
    memcpy(b + 3, "NTFS    ", 8);
    b[12] = 2;
    put512(&fd, 2048, b, 512);
    fat32_at(first[1], 0xFFFFFFF0UL);
    cb->dosver = 0x070A;
    plug();
    check(named(0, "NTFS       ") && rw(0, 1, 1, 1, io) != 0x0100, "6 TB: NTFS of 3 TB the placeholder");
    mount(1);
    check((U(1)->state & US_PRESENT) && !(U(1)->state & US_FOREIGN) && U(1)->sectors == 0xFFFFFFFFUL && fd.b.past == 0 &&
          rw(1, 1, 0xFFFFFFEFUL, 1, io) == 0x0100 && fd.lastlba == first[1] + 0xFFFFFFEFUL && fd.bad == 0,
          "6 TB: a FAT32 volume of 2 TB in a larger partition, written to its last sector");
    unplug();
}

/* design record 0063, section 2.1: a table that names blocks the disk does not have */
static void case_stale(u32 ssize)
{
    u32 f = ssize / 512, blocks = 409600, k;
    u8 b[512], t[4] = { 0x06, 0x06, 0x06, 0x06 };
    u32 s[4], n[4], ls[2], ln[2];
    u8 lt[2] = { 0x06, 0x05 };
    cb->dosver = 0x0616;
    /* starts at the end; past it; ends past it with a volume that does too; and one good one */
    fd_make(&fd, ssize, blocks, 0x7300 + ssize);
    s[0] = blocks; n[0] = 1000;
    s[1] = 0xF0000000UL; n[1] = 0x20000000UL;
    s[2] = 200000; n[2] = 300000;
    s[3] = 2048; n[3] = 60000;
    mbr(b, 4, t, s, n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, 300000, s[2] * f, "STALE      ", 512);
    if (f > 1) le32(b + 32, 300000UL * f);
    put512(&fd, s[2] * f, b, 512);
    fat16_bs(b, n[3] * f, s[3] * f, "GOOD       ", 512);
    put512(&fd, s[3] * f, b, 512);
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == s[3] * f && !(U(1)->state & US_PRESENT) && fd.b.past == 3,
          "stale: the good partition alone, three counted");
    check(logged("past the disk's end: no drive letter") && fd.bad == 0, "stale: said in the log, no block past the end asked for");
    unplug();
    /* a disk with stale partitions alone */
    s[3] = blocks - 1; n[3] = 2;
    mbr(b, 4, t, s, n);
    put512(&fd, 0, b, 512);
    plug();
    check(!(U(0)->state & US_PRESENT) && fd.b.past == 4 && fd.bad == 0, "stale: no unit at all");
    unplug();
    /* the entry runs over the end, the volume in it does not: a letter, held to the disk's end */
    for (k = 0; k < 2; k++) {
        u32 tot = (blocks - 200000) * f + k;            /* k 1: one sector more than there is */
        fd_make(&fd, ssize, blocks, 0x7310 + ssize + k);
        mbr(b, 1, t, s + 2, n + 2);
        put512(&fd, 0, b, 512);
        fat16_bs(b, tot, s[2] * f, "OVER       ", 512);
        put512(&fd, s[2] * f, b, 512);
        plug();
        if (k) {
            check(!(U(0)->state & US_PRESENT) && fd.b.past == 1, "over: a volume one sector past the disk: none");
        } else {
            mount(0);
            check((U(0)->state & US_PRESENT) && U(0)->sectors == tot && fd.b.past == 0 && rw(0, 1, tot - 1, 1, io) == 0x0100 &&
                  rw(0, 1, tot, 1, io) == 0x8108 && rw(0, 1, tot - 1, 2, io) == 0x8108 && fd.bad == 0,
                  "over: a volume that ends with the disk: its unit cut there, nothing past it asked for");
        }
        unplug();
    }
    /* what is no partition is not counted: a boot program's bytes, a protective entry */
    fd_make(&fd, ssize, blocks, 0x7318 + ssize);
    mbr(b, 4, t, s, n);
    b[446] = 0x33;
    put512(&fd, 0, b, 512);
    plug();
    check(!(U(0)->state & US_PRESENT) && fd.b.past == 0 && fd.bad == 0, "past the end by a boot program's bytes: none, nothing said");
    unplug();
    t[1] = 0xEE;
    n[0] = 60000; s[0] = 2048; s[1] = 1; n[1] = 0xFFFFFFFFUL;
    mbr(b, 2, t, s, n);
    put512(&fd, 0, b, 512);
    plug();
    check((U(0)->state & US_PRESENT) && fd.b.past == 0, "a protective entry past the end, not the first: nothing said");
    unplug();
    t[1] = 0x06;
    /* the last block exactly */
    fd_make(&fd, ssize, blocks, 0x7320 + ssize);
    s[0] = 2048; n[0] = blocks - 2048;
    mbr(b, 1, t, s, n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n[0] * f, s[0] * f, "WHOLE      ", 512);
    put512(&fd, s[0] * f, b, 512);
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->sectors == n[0] * f && fd.b.past == 0, "a partition to the last block: a unit");
    unplug();
    /* logical drives: one good, one over the end; an extended partition past the end */
    fd_make(&fd, ssize, blocks, 0x7330 + ssize);
    t[0] = 0x05;
    s[0] = 100000; n[0] = 900000;
    mbr(b, 1, t, s, n);
    put512(&fd, 0, b, 512);
    ls[0] = 64; ln[0] = 60000; ls[1] = 200000; ln[1] = 500000;
    mbr(b, 2, lt, ls, ln);
    put512(&fd, 100000UL * f, b, 512);
    ls[0] = 64; ln[0] = 400000; ls[1] = 400000; ln[1] = 100;
    mbr(b, 2, lt, ls, ln);
    put512(&fd, 300000UL * f, b, 512);
    fat16_bs(b, 60000 * f, 64, "LOGICAL    ", 512);
    put512(&fd, 100064UL * f, b, 512);
    fat16_bs(b, 400000, 64, "LOGICAL2   ", 512);
    le32(b + 32, 400000UL * f);
    put512(&fd, 300064UL * f, b, 512);
    plug();
    check((U(0)->state & US_PRESENT) && U(0)->lba == 100064UL * f && !(U(1)->state & US_PRESENT) && fd.b.past == 2 && fd.bad == 0,
          "stale: the logical drive on the disk alone, the next and the chain's end past it counted");
    unplug();
    /* a logical drive whose start wraps 32 bits to a volume of another's */
    fd_make(&fd, ssize, blocks, 0x7338 + ssize);
    mbr(b, 1, t, s, n);
    put512(&fd, 0, b, 512);
    ls[0] = 0xFFFFFFFFUL - s[0] + 1 + 2048; ln[0] = 60000;
    mbr(b, 1, lt, ls, ln);
    put512(&fd, 100000UL * f, b, 512);
    fat16_bs(b, 60000 * f, 64, "WRAPPED    ", 512);
    put512(&fd, 2048UL * f, b, 512);
    plug();
    check(!(U(0)->state & US_PRESENT) && fd.bad == 0, "a logical drive whose start wraps 32 bits to a FAT volume: none");
    unplug();
    t[0] = 0x06;
    /* a table written in 512-byte sectors, the disk's blocks 4,096 bytes */
    if (f > 1) {
        fd_make(&fd, ssize, blocks, 0x7340);
        s[0] = 2048; n[0] = blocks * 8 - 2048;
        mbr(b, 1, t, s, n);
        put512(&fd, 0, b, 512);
        fat16_bs(b, n[0], 2048, "SMALLSECTOR", 512);
        put512(&fd, 2048, b, 512);
        put512(&fd, 2048 * 8, b, 512);
        plug();
        check(!(U(0)->state & US_PRESENT) && fd.b.past == 1, "stale: a table in 512-byte sectors on 4,096-byte blocks: none");
        unplug();
    }
}

/* Disks, tables and volumes at random, 512- and 4,096-byte blocks, below and past 2 TB, some
   partitions past the end: the test's own arithmetic, in whole 64-bit sectors, says which
   partition is a unit and where each sector of it lies; each write lands there and nowhere
   else, and no partition past the disk has a unit */
static void case_random(void)
{
    u32 r, i, wrong = 0, units = 0, none = 0, high = 0;
    u8 c[512];
    for (r = 0; r < 600; r++) {
        u32 ssize = r & 1 ? 4096 : 512, f = ssize / 512, np = 0, u;
        int isgpt = (r & 6) != 0;
        u64 blocks = r % 5 == 0 ? 500000 + rnd() % 60000000 : (u64)(1 + rnd() % 5) * 1500000000UL + rnd() % 100000;
        u64 first[4], last[4], at = 64 + rnd() % 5000, start[4];
        u32 total[4];
        fd_make(&fd, ssize, blocks, 0x8000 + r);
        for (i = 0; i < 4; i++) {
            u64 left = blocks > at ? blocks - at : 0;
            u32 size = 20000 + rnd() % 0x1FFFFFFFUL / f;
            if (rnd() % 3 == 0 && left > size) at += left - size + (rnd() % 3) * (rnd() % 50000);   /* near the end, or over it */
            if (!isgpt && at > 0xFFFFFFFFUL) break;
            first[i] = at;
            last[i] = at + size - 1;
            total[i] = size * f - (rnd() & 3);
            at += size + rnd() % 100000 + (rnd() % 2 == 0 ? (u64)rnd() : 0);
            np++;
        }
        if (isgpt) {
            gpt(&fd, (int)np, first, last);
        } else {
            u8 t[4] = { 0x0C, 0x0C, 0x0C, 0x0C };
            u32 s[4], n[4];
            for (i = 0; i < np; i++) s[i] = (u32)first[i], n[i] = (u32)(last[i] - first[i] + 1);
            mbr(c, (int)np, t, s, n);
            put512(&fd, 0, c, 512);
        }
        for (i = 0; i < np; i++) if (first[i] < blocks) fat32_at(first[i] * f, total[i]);
        cb->dosver = 0x070A;
        plug();
        for (i = u = 0; i < np; i++) {
            if (first[i] * f + total[i] > blocks * f) { none++; continue; }
            if (!(U(u)->state & US_PRESENT) || U(u)->part != u) { wrong++; break; }
            start[u] = first[i] * f;
            total[u] = total[i];
            u++;
        }
        if (u < 4 && (U(u)->state & US_PRESENT)) wrong++;
        if (fd.b.past != np - u) wrong++;
        for (i = 0; i < u; i++) {
            u32 k, j, cnt, rel, had, blk;
            mount((u8)i);
            units++;
            if (start[i] >> 32) high++;
            for (k = 0; k < 6; k++) {
                cnt = 1 + rnd() % 200;
                rel = k == 0 ? total[i] - cnt : 1 + rnd() % (total[i] - cnt - 1);
                fill(io, cnt * 512, rnd());
                for (had = 0, blk = 0; blk < (u32)((start[i] + rel + cnt - 1) / f - (start[i] + rel) / f + 1); blk++)
                    if (!blockp(&fd, (start[i] + rel) / f + blk, 0)) had++;
                had += written();
                if (rw((u8)i, 1, rel, (u16)cnt, io) != 0x0100 || written() != had) { wrong++; break; }
                for (j = 0; j < cnt; j++)
                    if (!get512(&fd, start[i] + rel + j, c) || memcmp(c, io + j * 512, 512)) break;
                memset(io, 0, cnt * 512);
                if (j != cnt || rw((u8)i, 0, rel, (u16)cnt, io) != 0x0100 || memcmp(io + (cnt - 1) * 512, c, 512)) { wrong++; break; }
            }
        }
        if (fd.bad) wrong++;
        unplug();
    }
    check(wrong == 0, "at random: each unit's writes at their places, none for a partition past the end");
    check(units > 500 && none > 200 && high > 100, "at random: units, partitions past the end and starts past 2 TB enough");
}

/* record 0002, section 4.28: blk_flush_all, WINUSB's lines, calls the flush of every
   registered disk that is present and has one, once each, in the registry's order;
   a disk gone, a disk with no flush and a disk unregistered are passed over, and a
   flush's failure does not stop the next */
static char flushed[16];
static int nflushed;
static int fflush_ok(struct blkdev *d)
{
    if (nflushed < 15) flushed[nflushed++] = (char)('0' + d->key);
    return 0;
}
static int fflush_bad(struct blkdev *d)
{
    fflush_ok(d);
    return -1;
}
static struct blkops fops_ok = { frw, fflush_ok, NULL };
static struct blkops fops_bad = { frw, fflush_bad, NULL };

static void case_flush(void)
{
    static struct fdisk f[5];
    int i;
    for (i = 0; i < 5; i++) {
        fd_make(&f[i], 512, 65536, (u32)(i + 1));
        f[i].b.ops = i == 3 ? &fops : i == 1 ? &fops_bad : &fops_ok;
        blk_register(&f[i].b);
    }
    check(blk_count() == 5, "flush: five disks registered");
    nflushed = 0;
    blk_flush_all();
    flushed[nflushed] = 0;
    check(strcmp(flushed, "1235") == 0, "flush: each disk with a flush once, in order, the one without none, "
          "the failure of the second not stopping the rest");
    f[2].b.present = 0;
    blk_unregister(&f[4].b);
    nflushed = 0;
    blk_flush_all();
    flushed[nflushed] = 0;
    check(strcmp(flushed, "12") == 0, "flush: a disk not present and a disk unregistered passed over");
    for (i = 0; i < 4; i++) blk_unregister(&f[i].b);
    nflushed = 0;
    blk_flush_all();
    check(nflushed == 0 && blk_count() == 0, "flush: no disk, nothing called");
}

/* ---- the file systems named (record 0002, section 4.37) ---- */

struct fimg { const char *name, *label; u32 sec, off, len; const char *sig; };
static const struct fimg fimgs[] = {
    { "NTFS",        "NTFS       ", 0,   3,   8,  "NTFS    " },
    { "exFAT",       "EXFAT      ", 0,   3,   8,  "EXFAT   " },
    { "ReFS",        "REFS       ", 0,   3,   8,  "ReFS\0\0\0" },
    { "BitLocker",   "BITLOCKER  ", 0,   3,   8,  "-FVE-FS-" },
    { "XFS",         "XFS        ", 0,   0,   4,  "XFSB" },
    { "LUKS",        "LUKS       ", 0,   0,   6,  "LUKS\xBA\xBE" },
    { "APFS",        "APFS       ", 0,   32,  4,  "NXSB" },
    { "ext",         "LINUX      ", 2,   56,  2,  "\x53\xEF" },
    { "F2FS",        "F2FS       ", 2,   0,   4,  "\x10\x20\xF5\xF2" },
    { "HFS+",        "HFS+       ", 2,   0,   2,  "H+" },
    { "HFSX",        "HFS+       ", 2,   0,   2,  "HX" },
    { "HFS",         "HFS        ", 2,   0,   2,  "BD" },
    { "swap",        "LINUX SWAP ", 7,   502, 10, "SWAPSPACE2" },
    { "old swap",    "LINUX SWAP ", 7,   502, 10, "SWAP-SPACE" },
    { "HPFS",        "HPFS       ", 16,  0,   4,  "\x49\xE8\x95\xF9" },
    { "UFS1",        "UFS        ", 18,  348, 4,  "\x54\x19\x01\x00" },
    { "JFS",         "JFS        ", 64,  0,   4,  "JFS1" },
    { "ISO 9660",    "ISO9660    ", 64,  0,   6,  "\x01" "CD001" },
    { "UDF",         "UDF        ", 64,  0,   6,  "\0" "BEA01" },
    { "Btrfs",       "BTRFS      ", 128, 64,  8,  "_BHRfS_M" },
    { "ReiserFS 3.5", "REISERFS   ", 128, 52, 8,  "ReIsErFs" },
    { "ReiserFS 3.6", "REISERFS   ", 128, 52, 9,  "ReIsEr2Fs" },
    { "ReiserFS jr",  "REISERFS   ", 128, 52, 9,  "ReIsEr3Fs" },
    { "UFS2 at 8 KB", "UFS        ", 18,  348, 4,  "\x19\x01\x54\x19" },
    { "UFS2",        "UFS        ", 130, 348, 4,  "\x19\x01\x54\x19" },
    { "none",        "UNKNOWN    ", 3,   0,   4,  "abcd" }
};
#define NFIMG (sizeof(fimgs) / sizeof(fimgs[0]))

/* bytes at a sector and offset, the rest of the sector kept */
static void poke(u64 s512, u32 off, const void *p, u32 len)
{
    u8 b[512];
    get512(&fd, s512, b);
    memcpy(b + off, p, len);
    put512(&fd, s512, b, 512);
}

/* the fields beside a boot sector's name, each file system's own (a 512-byte sector's BPB) */
static void bootname(u64 s512, const char *name)
{
    u8 b[512];
    get512(&fd, s512, b);
    memcpy(b + 3, name, 8);
    if (name[0] == 'N' || name[0] == '-') {
        b[12] = 2;
        b[13] = 8;
        b[21] = 0xF8;
        b[24] = 63;
    } else if (name[0] == 'R') {
        memcpy(b + 16, "FSRS", 4);
    } else {
        b[64] = 1;                              /* exFAT: bytes 11 to 63 zero */
    }
    put512(&fd, s512, b, 512);
}

/* a disk with one MBR partition (type 83h), in its own blocks */
static void onepart(u32 ssize, u32 disk, u32 start, u32 size, u32 key)
{
    u8 b[512], t = 0x83;
    fd_make(&fd, ssize, disk, key);
    mbr(b, 1, &t, &start, &size);
    put512(&fd, 0, b, 512);
}

static void sign(const struct fimg *m)
{
    if (m->sec == 0 && m->off == 3) bootname(2048, m->sig);
    else poke(2048 + m->sec, m->off, m->sig, m->len);
}

static int named(int unit, const char *label)
{
    return (U(unit)->state & (US_PRESENT | US_FOREIGN)) == (US_PRESENT | US_FOREIGN) &&
           memcmp(U(unit)->label, label, 11) == 0;
}

static void say(int ok, const char *a, const char *what)
{
    char s[200];
    sprintf(s, "%s: %s", a, what);
    check(ok, s);
}

static void case_fsnames(u32 ssize)
{
    u32 i, f = ssize / 512, k;
    u8 x[512];
    for (i = 0; i < NFIMG; i++) {
        const struct fimg *m = &fimgs[i];
        /* the volume large enough */
        onepart(ssize, 262144 / f, 2048 / f, 65536 / f, 0x2000 + i);
        sign(m);
        plug();
        say(named(0, m->label), m->name, ssize == 512 ? "named, a placeholder" : "named on 4 KB blocks");
        say(fd.hi * f <= 2048 + 136 || ssize != 512, m->name, "nothing read past the volume's 136th sector");
        mount(0);
        say(rw(0, 0, 0, 1, io) == 0x0100 && memcmp(io + 43, m->label, 11) == 0 && io[510] == 0x55 && io[511] == 0xAA,
            m->name, "the placeholder's boot sector, its label");
        say(rw(0, 0, 2, 1, io) == 0x0100 && memcmp(io, m->label, 11) == 0 && io[11] == 0x08, m->name, "the label's entry");
        say(rw(0, 0, 0, 8, io) == 0x0100 && rw(0, 0, 8, 1, io) == 0x8108, m->name, "eight sectors and no more");
        fd.writes = 0;
        fd.calls = 0;
        say(rw(0, 1, 0, 1, io) == 0x8100 && rw(0, 1, 5, 1, io) == 0x8100 && fd.calls == 0, m->name, "a write refused, nothing sent");
        for (k = 0; k < 2; k++) {                       /* IOCTL write track and read track */
            memset(pkt, 0, sizeof(pkt));
            pkt[0] = 0x17;
            pkt[2] = 0x13;
            pkt[0x0D] = 0x08;
            pkt[0x0E] = (u8)(k ? 0x61 : 0x41);
            rm[2] = x;
            rm[3] = io;
            le32(pkt + 0x13, 2);
            memset(x, 0, 16);
            le16(x + 7, 1);
            le32(x + 9, 3);
            blk_dos_request(pkt);
            say(status() == (u16)(k ? 0x8108 : 0x8100) && fd.calls == 0, m->name, k ? "read track refused" : "write track refused");
        }
        say(fd.writes == 0 && fd.bad == 0, m->name, "no write, no request outside the disk");
        unplug();
        /* the sector of its signature is the volume's last, then one short of it */
        if (ssize != 512) continue;
        onepart(512, 4096, 2048, m->sec + 1, 0x2100 + i);
        sign(m);
        plug();
        say(named(0, m->label), m->name, "the signature in the volume's last sector");
        unplug();
        if (!m->sec) continue;
        onepart(512, 4096, 2048, m->sec, 0x2200 + i);
        sign(m);
        plug();
        say(named(0, "UNKNOWN    ") && fd.hi <= 2048 + m->sec, m->name, "the same bytes past the volume's end not read");
        unplug();
        /* the disk ends before the volume does */
        onepart(512, 2048 + m->sec, 2048, 65536, 0x2300 + i);
        plug();
        say(!(U(0)->state & US_PRESENT) && fd.b.past == 1 && fd.bad == 0 && fd.hi <= 2048 + m->sec, m->name,
            "nothing asked past the disk's end, and no letter");
        unplug();
    }
}

static const u32 shorts[3] = { 1, 2, 16 };
static void case_short(void)
{
    u32 i, n;
    u8 b[512];
    for (i = 0; i < 3; i++) {
        n = shorts[i];
        onepart(512, 2048 + n, 2048, n, 0x2400 + i);
        plug();
        check(named(0, "UNKNOWN    ") && fd.bad == 0 && fd.hi == 2048 + n - (n == 16 ? 8 : n == 2 ? 1 : 0),
              "a volume of 1, 2 or 16 sectors at the disk's end: UNKNOWN, read within it");
        unplug();
        onepart(512, 8192, 2048, n, 0x2410 + i);
        for (b[0] = 0; b[0] < 140; b[0]++)           /* every signature sector past its end */
            if (b[0] >= n) poke(2048 + b[0], 0, "JFS1", 4), poke(2048 + b[0], 56, "\x53\xEF", 2);
        plug();
        check(named(0, "UNKNOWN    ") && fd.hi <= 2048 + n, "a volume of 1, 2 or 16 sectors: its neighbour's bytes not read");
        unplug();
        onepart(512, 8192, 2048, n, 0x2420 + i);
        fat16_bs(b, n, 2048, "SHORT      ", 512);
        put512(&fd, 2048, b, 512);
        plug();
        check((U(0)->state & US_PRESENT) && !(U(0)->state & US_FOREIGN) && fd.hi == 2049, "a FAT volume of as many sectors: DOS's, its boot sector alone read");
        unplug();
    }
    onepart(512, 4096, 4096, 100, 0x2430);
    plug();
    check(!(U(0)->state & US_PRESENT) && fd.bad == 0 && fd.hi == 1, "a partition that begins at the disk's end: no unit, not read");
    unplug();
    onepart(512, 4096, 4095, 100, 0x2431);
    plug();
    check(!(U(0)->state & US_PRESENT) && fd.b.past == 1 && fd.bad == 0, "a partition whose first sector is the disk's last");
    unplug();
}

static const char *const oems[4] = { "NTFS    ", "EXFAT   ", "ReFS\0\0\0", "-FVE-FS-" };

/* a FAT volume whose OEM name is another file system's: DOS's, in a partition and as a whole disk;
   and each name with one of the fields beside it not that file system's: not named */
static void case_oem(u16 dosver)
{
    u32 i, k, n = 0;
    u8 b[512];
    static const struct { int os; u16 off; u8 v; } miss[] = {
        { 0, 11, 1 }, { 0, 12, 0 }, { 0, 12, 3 }, { 0, 12, 32 }, { 0, 14, 1 }, { 0, 15, 1 }, { 0, 16, 2 }, { 0, 17, 1 }, { 0, 18, 1 },
        { 3, 11, 1 }, { 3, 12, 0 }, { 3, 12, 3 }, { 3, 12, 32 }, { 3, 14, 1 }, { 3, 15, 1 }, { 3, 16, 2 }, { 3, 17, 1 }, { 3, 18, 1 },
        { 1, 11, 1 }, { 1, 40, 1 }, { 1, 63, 1 }, { 2, 16, 'G' }, { 2, 19, 'T' }, { 2, 10, 1 }
    };
    cb->dosver = dosver;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 2; k++) {               /* k 0: in a partition, 1: a whole disk */
            if (k) fd_make(&fd, 512, 65536, 0x2A00 + i + dosver);
            else onepart(512, 262144, 2048, 65536, 0x2A10 + i + dosver);
            if (dosver >= 0x070A) fat32_bs(b, 65536, k ? 0 : 2048, "REALFAT    ");
            else fat16_bs(b, 65536, k ? 0 : 2048, "REALFAT    ", 512);
            memcpy(b + 3, oems[i], 8);
            put512(&fd, k ? 0 : 2048, b, 512);
            plug();
            say((U(0)->state & US_PRESENT) && !(U(0)->state & US_FOREIGN) && memcmp(U(0)->label, "REALFAT    ", 11) == 0 &&
                U(0)->lba == (k ? 0 : 2048u) && !(U(1)->state & US_PRESENT),
                oems[i], k ? "the OEM name of a FAT volume, a whole disk: DOS's" : "the OEM name of a FAT volume: DOS's");
            mount(0);
            n += rw(0, 1, 100, 1, io) == 0x0100;
            unplug();
        }
    }
    check(n == 8, "each of them written to");
    for (i = 0; i < sizeof(miss) / sizeof(miss[0]); i++) {
        onepart(512, 262144, 2048, 65536, 0x2A40 + i + dosver);
        bootname(2048, oems[miss[i].os]);
        poke(2048, miss[i].off, &miss[i].v, 1);
        plug();
        say(named(0, "UNKNOWN    "), oems[miss[i].os], "a field beside the name not its own: not named");
        unplug();
    }
    /* BitLocker and NTFS with sectors of 256 to 4,096 bytes */
    for (i = 1; i <= 16; i *= 2) {
        onepart(512, 262144, 2048, 65536, 0x2A80 + i + dosver);
        bootname(2048, i & 5 ? "NTFS    " : "-FVE-FS-");
        b[0] = (u8)i;
        poke(2048, 12, b, 1);
        plug();
        check(named(0, i & 5 ? "NTFS       " : "BITLOCKER  "), "a sector size NTFS has");
        unplug();
    }
}

/* the order of the tests: a FAT volume stays DOS's whatever else its sectors hold */
static void case_order(u16 dosver)
{
    u32 i;
    u8 b[512];
    cb->dosver = dosver;
    for (i = 0; i < NFIMG; i++) {
        const struct fimg *m = &fimgs[i];
        if (!m->sec) continue;
        onepart(512, 262144, 2048, 65536, 0x2500 + i);
        if (dosver >= 0x070A) fat32_bs(b, 65536, 2048, "REALFAT    ");
        else fat16_bs(b, 65536, 2048, "REALFAT    ", 512);
        put512(&fd, 2048, b, 512);
        sign(m);
        plug();
        say((U(0)->state & US_PRESENT) && !(U(0)->state & US_FOREIGN) && memcmp(U(0)->label, "REALFAT    ", 11) == 0 && fd.hi == 2049,
            m->name, "in a FAT volume's data: the volume DOS's");
        unplug();
    }
    cb->dosver = 0x0616;
    /* WINUSB 1.2's own order kept: ext before HPFS; ISO 9660 before Btrfs; a boot signature alone is no FAT */
    onepart(512, 262144, 2048, 65536, 0x2540);
    poke(2048 + 2, 56, "\x53\xEF", 2);
    poke(2048 + 16, 0, "\x49\xE8\x95\xF9", 4);
    poke(2048 + 128, 64, "_BHRfS_M", 8);
    plug();
    check(named(0, "LINUX      "), "ext's super block before HPFS's and Btrfs's");
    unplug();
    onepart(512, 262144, 2048, 65536, 0x2541);
    poke(2048, 510, "\x55\xAA", 2);
    poke(2048 + 2, 56, "\x53\xEF", 2);
    plug();
    check(named(0, "LINUX      "), "a Linux volume with a boot loader's 55 AA in its first sector");
    unplug();
    onepart(512, 262144, 2048, 65536, 0x2542);
    poke(2048 + 128, 52, "ReIsErFs", 8);
    poke(2048 + 128, 64, "_BHRfS_M", 8);
    poke(2048 + 2, 56, "\x53\xEE", 2);
    poke(2048 + 18, 348, "\x54\x19\x01\x01", 4);
    poke(2048 + 7, 500, "SWAPSPACE2", 10);
    plug();
    check(named(0, "BTRFS      "), "near misses of ext, UFS and swap not taken; Btrfs");
    unplug();
    onepart(512, 262144, 2048, 65536, 0x2543);
    poke(2048, 3, "ReFS2000", 8);
    poke(2048, 16, "FSRS", 4);
    plug();
    check(named(0, "UNKNOWN    "), "a name that only begins as ReFS's is none");
    unplug();
    /* ReiserFS's three names and their near misses */
    for (i = 0; i < 6; i++) {
        static const char *const r[6] = { "ReIsErXx", "ReIsErF2", "ReIsEr2Fx", "ReIsEr3Fx", "ReIsEr4Fs", "ReIsErLB" };
        onepart(512, 262144, 2048, 65536, 0x2560 + i);
        poke(2048 + 128, 52, r[i], strlen(r[i]));
        plug();
        say(named(0, "UNKNOWN    "), r[i], "no ReiserFS name");
        unplug();
    }
    case_oem(0x0616);
    case_oem(0x070A);
    cb->dosver = 0x0616;
}

/* the volume recognition sequence: what each descriptor of 2,048 bytes names */
static void case_vrs(void)
{
    static const struct { const char *d[18]; const char *label, *what; } v[] = {
        { { "CD001", "CD001", "BEA01", "NSR02", "TEA01" }, "UDF        ", "ISO 9660 and UDF (a bridge): UDF" },
        { { "CD001", "CD001", "CD001", "BEA01", "BOOT2", "NSR03", "TEA01" }, "UDF        ", "a bridge with Joliet and a boot descriptor: UDF" },
        { { "BEA01", "NSR03", "TEA01" }, "UDF        ", "UDF alone" },
        { { "BEA01", "TEA01" }, "UDF        ", "an extended area with no NSR: UDF, as WINUSB 1.4-pre" },
        { { "CD001", "CD001", "xxxxx", "BEA01", "NSR02" }, "ISO9660    ", "the sequence ends at a sector that is no descriptor" },
        { { "CD001", "NSR02" }, "ISO9660    ", "NSR with no extended area's beginning is none" },
        { { "NSR02" }, "UNKNOWN    ", "NSR first is none" },
        { { "TEA01", "CD001" }, "ISO9660    ", "another descriptor before ISO 9660's" },
        { { "CD001", "CD001", "CD001", "CD001", "CD001", "CD001", "CD001", "CD001", "CD001", "CD001", "CD001", "CD001",
            "CD001", "CD001", "CD001", "CD001", "BEA01", "NSR02" }, "ISO9660    ", "sixteen descriptors read and no more" }
    };
    u32 i, k;
    for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
        onepart(512, 262144, 2048, 65536, 0x2600 + i);
        for (k = 0; k < 18 && v[i].d[k]; k++) poke(2048 + 64 + 4 * k, 1, v[i].d[k], 5);
        plug();
        check(named(0, v[i].label), v[i].what);
        unplug();
    }
    onepart(512, 262144, 2048, 65536, 0x2650);
    poke(2048 + 64, 1, "CD001", 5);
    poke(2048 + 65, 1, "BEA01", 5);
    poke(2048 + 66, 1, "NSR02", 5);
    plug();
    check(named(0, "ISO9660    "), "bytes inside the first descriptor are no descriptors");
    unplug();
    onepart(512, 262144, 2048, 69, 0x2651);
    poke(2048 + 64, 1, "CD001", 5);
    poke(2048 + 68, 1, "BEA01", 5);
    poke(2048 + 72, 1, "NSR02", 5);
    plug();
    check(named(0, "ISO9660    ") && fd.hi <= 2048 + 69, "a sequence cut by the volume's end");
    unplug();
}

/* what is no volume, and whole disks */
static void case_novol(void)
{
    static const u8 bboot[16] = { 0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6F, 0x6E, 0x74, 0x4E, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49 };
    static const u8 msr[16] = { 0x16, 0xE3, 0xC9, 0xE3, 0x5C, 0x0B, 0xB8, 0x4D, 0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE };
    u64 first[4] = { 2048, 4096, 8192, 16384 }, last[4] = { 4095, 8191, 16383, 32767 };
    u8 b[512], t[4] = { 0x83, 0xEE, 0x05, 0x83 };
    u32 s[4] = { 2048, 1, 8192, 16384 }, n[4] = { 2048, 2047, 8192, 4096 };
    fd_make(&fd, 512, 65536, 0x2700);
    gpt(&fd, 4, first, last);
    poke(2, 0, msr, 16);
    poke(2, 128, bboot, 16);
    plug();
    check(named(0, "UNKNOWN    ") && U(0)->lba == 8192 && named(1, "UNKNOWN    ") && U(1)->lba == 16384 && !(U(2)->state & US_PRESENT),
          "GPT: the reserved and the BIOS boot partitions left out, the other two UNKNOWN");
    unplug();
    bootname(2048, "NTFS    ");
    fd.b.key = 0x2701;
    plug();
    check(named(0, "NTFS       ") && U(0)->lba == 2048 && U(1)->lba == 8192, "GPT: a file system found in an entry of the reserved type has its letter");
    unplug();
    fd_make(&fd, 512, 65536, 0x2702);
    mbr(b, 4, t, s, n);
    put512(&fd, 0, b, 512);
    mbr(b, 1, t, s, n);                     /* a logical drive at 8192 + 2048 */
    put512(&fd, 8192, b, 512);
    plug();
    check(named(0, "UNKNOWN    ") && U(0)->lba == 2048 && named(1, "UNKNOWN    ") && U(1)->lba == 16384 &&
          named(2, "UNKNOWN    ") && U(2)->lba == 10240 && !(U(3)->state & US_PRESENT),
          "MBR: two primary partitions and a logical drive UNKNOWN, a GPT's protective entry none");
    unplug();
    fd.b.key = 0x2703;
    poke(0, 446 + 16, "\x80", 1);
    plug();
    check(named(2, "UNKNOWN    "), "MBR: the status byte 80h is a table's");
    unplug();
    fd.b.key = 0x2704;
    poke(0, 446 + 16, "\x20", 1);
    poke(16384, 0, "XFSB", 4);
    plug();
    check(named(0, "XFS        ") && U(0)->lba == 16384 && !(U(1)->state & US_PRESENT),
          "a sector 0 whose status bytes are no table's: UNKNOWN given to none of its entries, a file system found still named");
    unplug();
    fd.b.key = 0x2705;
    poke(0, 446 + 16, "\x80", 1);
    poke(0, 446 + 48, "\x01", 1);
    poke(16384, 0, "\0\0\0\0", 4);
    plug();
    check(!(U(0)->state & US_PRESENT), "the fourth entry's status byte counts");
    unplug();
    /* whole disks: text where a table would be, as a boot program's messages */
    for (s[0] = 0; s[0] < 2; s[0]++) {
        fd_make(&fd, 512, 0x7FFFFFFFUL, 0x2710 + s[0]);
        memset(b, 0, 512);
        b[0] = 0xEB; b[1] = 0x52; b[2] = 0x90;
        memcpy(b + 3, s[0] ? "-FVE-FS-" : "ReFS\0\0\0", 8);
        if (s[0]) b[12] = 2;
        else memcpy(b + 16, "FSRS", 4);
        memset(b + 446, 0x20, 64);
        b[510] = 0x55; b[511] = 0xAA;
        put512(&fd, 0, b, 512);
        plug();
        check(named(0, s[0] ? "BITLOCKER  " : "REFS       ") && U(0)->lba == 0 && !(U(1)->state & US_PRESENT),
              "a whole disk of ReFS or BitLocker: one unit");
        unplug();
    }
    fd_make(&fd, 512, 65536, 0x2720);
    poke(2, 56, "\x53\xEF", 2);
    plug();
    check(!(U(0)->state & US_PRESENT) && logged("no volume DOS can use"), "a whole disk with no boot signature: no unit, as before");
    unplug();
}

/* a unit between its attach and DOS's builds of its BPB */
static void case_remount(void)
{
    u8 b[512], t = 0x06;
    u32 s = 2048, n = 65536;
    fd_make(&fd, 512, 262144, 0x2800);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n, s, "FORMATTED  ", 512);
    put512(&fd, 2048, b, 512);
    plug();
    mount(0);
    memset(io, 0, 512);
    check(rw(0, 1, 0, 1, io) == 0x0100, "a FAT unit's boot sector zeroed through it");
    req(0, 0x02);
    check(!(U(0)->state & US_FOREIGN), "the BPB built again: no placeholder");
    check(rw(0, 1, 0, 1, b) == 0x0100, "the boot sector written back");
    req(0, 0x02);
    check(!(U(0)->state & US_FOREIGN) && memcmp(U(0)->label, "FORMATTED  ", 11) == 0, "and the volume DOS's again");
    memcpy(io, "xxxNTFS    ", 11);
    io[12] = 2;
    rw(0, 1, 0, 1, io);
    req(0, 0x02);
    check(named(0, "NTFS       "), "a file system that is named, put there: the placeholder, as WINUSB");
    unplug();
    /* a placeholder whose sectors cannot be read keeps its write protection */
    onepart(512, 262144, 2048, 65536, 0x2801);
    plug();
    mount(0);
    fd.fail0 = 2048; fd.fail1 = 2049;
    req(0, 0x02);
    fd.writes = 0;
    check(named(0, "UNKNOWN    ") && rw(0, 1, 0, 1, io) == 0x8100 && fd.writes == 0,
          "UNKNOWN, its first sector unreadable: still a placeholder, a write refused");
    fd.fail0 = fd.fail1 = 0;
    unplug();
    onepart(512, 262144, 2048, 65536, 0x2802);
    bootname(2048, "NTFS    ");
    plug();
    mount(0);
    fd.fail0 = 2048; fd.fail1 = 2049;
    req(0, 0x02);
    check(named(0, "NTFS       "), "NTFS, its first sector unreadable: still a placeholder");
    unplug();
    fd.b.key = 0x2803;
    fd.skip = 1;                            /* the scan reads it, nothing after does */
    plug();
    check(named(0, "NTFS       "), "unreadable after the scan: attached as the scan found it");
    unplug();
    fd.skip = 0;
    fd.b.key = 0x2804;
    plug();
    check(!(U(0)->state & US_PRESENT), "a partition whose first sector cannot be read: no unit, as before");
    fd.fail0 = fd.fail1 = 0;
    unplug();
    /* a later sector that cannot be read is passed over */
    onepart(512, 262144, 2048, 65536, 0x2805);
    poke(2048 + 64, 0, "JFS1", 4);
    poke(2048, 56, "\x53\xEF", 2);
    fd.fail0 = 2050; fd.fail1 = 2051;
    plug();
    check(named(0, "JFS        "), "sector 2 unreadable: the sector read before it not taken for it, JFS's still found");
    fd.fail0 = fd.fail1 = 0;
    unplug();
}

/* more partitions than units: the first ones, in the table's order; the rest named in the log */
static void case_runout(void)
{
    u64 first[7], last[7];
    u8 b[512];
    int i;
    fd_make(&fd, 512, 65536, 0x2900);
    for (i = 0; i < 7; i++) {
        first[i] = 2048 + i * 4096;
        last[i] = first[i] + 4095;
    }
    gpt(&fd, 7, first, last);
    fat16_bs(b, 4096, (u32)first[5], "LASTFAT    ", 512);
    put512(&fd, first[5], b, 512);
    plug();
    check(named(0, "UNKNOWN    ") && named(3, "UNKNOWN    ") && U(3)->lba == (u32)first[3], "seven partitions, four units: the first four");
    check(logged("no free drive letter for partition 4 (use /R:n)"), "the log names the first that got none");
    unplug();
    check(!(U(0)->state & US_PRESENT) && !(U(3)->state & US_PRESENT), "the four units empty again");
}

/* tables whose own numbers lead past the disk: nothing asked there, what lies before still found */
static void case_tables(u32 ssize)
{
    u32 f = ssize / 512, i, blocks = 65536 / f;
    u64 first[6], last[6], a;
    u8 b[512], t[2] = { 0x05, 0x83 };
    u32 s[2], n[2];
    for (i = 0; i < 6; i++) {
        first[i] = 2048 / f + i * 256;
        last[i] = first[i] + 255;
    }
    for (i = 0; i < 7; i++) {
        static const u32 hi[7] = { 0, 0, 0xFFFFFFFFUL, 0x20000000UL, 0x80000000UL, 1, 0 };
        fd_make(&fd, ssize, blocks, 0x3000 + i + ssize);
        gpt(&fd, 1, first, last);
        a = i == 0 ? blocks : i == 1 ? blocks + 1 : i == 6 ? 0xFFFFFFFFUL : ((u64)hi[i] << 32) | 2;
        get512(&fd, f, b);
        le64(b + 72, a);                    /* 20000000h: x 8 wraps to block 2's place */
        put512(&fd, f, b, 512);
        plug();
        check(!(U(0)->state & US_PRESENT) && fd.bad == 0 && fd.hi <= blocks, "a GPT whose entries begin at or past the disk's end: none, nothing asked there");
        unplug();
    }
    /* the array runs off the end: the entries of its last sector kept */
    fd_make(&fd, ssize, blocks, 0x3010 + ssize);
    gpt(&fd, 6, first, last);
    get512(&fd, f, b);
    le64(b + 72, blocks - 1);
    put512(&fd, f, b, 512);
    for (i = 0; i < f; i++) {
        get512(&fd, 2 * f + i, b);
        put512(&fd, (u64)(blocks - 1) * f + i, b, 512);
    }
    plug();
    check(named(0, "UNKNOWN    ") && named(3, "UNKNOWN    ") && U(3)->lba == (u32)first[3] * f && fd.bad == 0,
          "a GPT whose entries run off the disk's end: those before it");
    unplug();
    /* a disk of one block with a protective MBR */
    fd_make(&fd, ssize, 1, 0x3011 + ssize);
    t[0] = 0xEE;
    s[0] = 1; n[0] = 0xFFFFFFFFUL;
    mbr(b, 1, t, s, n);
    put512(&fd, 0, b, 512);
    plug();
    check(!(U(0)->state & US_PRESENT) && fd.bad == 0 && fd.hi == 1, "a disk of one block: no GPT header asked for");
    unplug();
    /* extended partitions */
    t[0] = 0x05;
    for (i = 0; i < 3; i++) {
        fd_make(&fd, ssize, blocks, 0x3020 + i + ssize);
        s[0] = i == 0 ? blocks : i == 1 ? 0xFFFFFFFFUL : 0x20000000UL;
        n[0] = 1000;
        s[1] = 2048 / f; n[1] = 256;
        mbr(b, 2, t, s, n);
        put512(&fd, 0, b, 512);
        plug();
        check(named(0, "UNKNOWN    ") && !(U(1)->state & US_PRESENT) && fd.bad == 0, "an extended partition at or past the disk's end: its table not asked for, the primary one kept");
        unplug();
    }
    for (i = 0; i < 4; i++) {               /* the chain's second table, and a logical drive's start */
        u8 lt[2] = { 0x83, 0x05 };
        u32 ls[2], ln[2];
        fd_make(&fd, ssize, blocks, 0x3030 + i + ssize);
        s[0] = 4096 / f; n[0] = 2048;
        mbr(b, 1, t, s, n);
        put512(&fd, 0, b, 512);
        ls[0] = i == 3 ? 0xFFFFFFFFUL - s[0] + 1 + 2048 / f : 8;       /* 3: wraps to 1 MB */
        ln[0] = 256;
        ls[1] = i == 0 ? blocks - s[0] : i == 1 ? 0xFFFFFFFFUL - s[0] : i == 2 ? 0xFFFFFFFFUL - s[0] + 1 + 2048 / f : 0;   /* 2: wraps */
        ln[1] = 256;
        mbr(b, i == 3 ? 1 : 2, lt, ls, ln);
        put512(&fd, s[0] * f, b, 512);
        lt[1] = 0;                          /* where the wrapped chain would lead */
        ls[0] = 64;
        mbr(b, 1, lt, ls, ln);
        put512(&fd, 2048, b, 512);
        plug();
        if (i == 3) check(!(U(0)->state & US_PRESENT) && fd.bad == 0, "a logical drive whose start wraps 32 bits: none");
        else check(named(0, "UNKNOWN    ") && U(0)->lba == (s[0] + 8) * f && !(U(1)->state & US_PRESENT) && fd.bad == 0,
                   "a chain that leads to or past the disk's end, or wraps: ended, the drive before it kept");
        unplug();
    }
    /* as they should be: a chain of two */
    {
        u8 lt[2] = { 0x83, 0x05 };
        u32 ls[2], ln[2];
        fd_make(&fd, ssize, blocks, 0x3040 + ssize);
        s[0] = 4096 / f; n[0] = 2048;
        mbr(b, 1, t, s, n);
        put512(&fd, 0, b, 512);
        ls[0] = 8; ln[0] = 256; ls[1] = blocks - 1 - s[0]; ln[1] = 1;
        mbr(b, 2, lt, ls, ln);
        put512(&fd, s[0] * f, b, 512);
        ls[0] = 0; ln[0] = 1;
        mbr(b, 1, lt, ls, ln);
        put512(&fd, (u64)(blocks - 1) * f, b, 512);
        plug();
        check(named(0, "UNKNOWN    ") && named(1, "UNKNOWN    ") && U(1)->lba == (blocks - 1) * f && fd.bad == 0, "a table in the disk's last block read");
        unplug();
    }
}

/* the generic IOCTL's query against the generic IOCTL itself (design record 0002, section
   4.39): every minor code of every category asked on a unit, and where the query says
   served the call made, which must not be refused as a bad command */
static u16 ioctl_cmd(u8 cmd, u8 cat, u8 fn, u8 *param)
{
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x17;
    pkt[2] = cmd;
    pkt[0x0D] = cat;
    pkt[0x0E] = fn;
    rm[2] = param;
    rm[3] = param + 256;
    le32(pkt + 0x13, 2);
    memset(param, 0, 512);
    le32(param + 9, 3);                 /* a track's buffer; no sectors */
    blk_dos_request(pkt);
    return status();
}

static void case_ioctlq(u16 ver, int fat32)
{
    static const u8 want[] = { 0x40, 0x41, 0x42, 0x46, 0x47, 0x60, 0x61, 0x62, 0x66, 0x67 };
    static const u8 cats[] = { 0x00, 0x07, 0x08, 0x09, 0x18, 0x40, 0x47, 0x48, 0x49, 0x88, 0xC8, 0xFF };
    u8 b[512], t = 0x06, param[1024];
    u32 s = 63, n = 65536, c, f, i, yes, bad = 0, refused = 0;
    fd_make(&fd, 512, 131072, 0x3000 + ver);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n, 63, "IOCTLQ     ", 512);
    put512(&fd, 63, b, 512);
    cb->dosver = ver;
    plug();
    mount(0);
    for (c = 0; c < sizeof(cats); c++) {
        for (f = 0; f < 256; f++) {
            yes = 0;
            if (cats[c] == 0x08 || (cats[c] == 0x48 && fat32))
                for (i = 0; i < sizeof(want); i++) if (want[i] == f) yes = 1;
            if (ioctl_cmd(0x19, cats[c], (u8)f, param) != (u16)(yes ? 0x0100 : 0x8103)) bad++;
            if (yes && ioctl_cmd(0x13, cats[c], (u8)f, param) == 0x8103) refused++;
        }
    }
    check(bad == 0, "IOCTL query: the ten functions of 08h, of 48h where DOS has FAT32, and no other");
    check(refused == 0, "IOCTL query: a function it says is served is served");
    check(ioctl_cmd(0x13, 0x08, 0x68, param) == 0x8103 && ioctl_cmd(0x13, 0x48, 0x48, param) == 0x8103,
          "IOCTL: a function the query refuses is refused");
    unplug();
}

/* no drive letter of ours left (/R:0, or letters to Z taken): a removable disk that
   comes is still offered to the BIOS match, which a BIOS disk's number hangs on */
static void case_nounits(void)
{
    int n = cb->nunits;
    unsigned before = matches;
    fd_make(&fd, 512, 65536, 0x2900);
    cb->nunits = 0;
    plug();
    check(matches == before + 1, "with no unit the disk is still offered to the BIOS match");
    unplug();
    cb->nunits = n;
}

/* blk_keep_units: the letters disks had when Windows started. A disk not proven the same as a
   slot's takes a kept slot only where no other is free; the slot's own disk takes it back, in
   whatever order they come. */
void blk_keep_units(u32 mask);

static void one_volume(struct fdisk *f, u32 key)
{
    u8 b[512], t = 0x06;
    u32 s = 2048, n = 65536;
    fd_make(f, 512, 262144, key);
    mbr(b, 1, &t, &s, &n);
    put512(f, 0, b, 512);
    fat16_bs(b, n, s, "KEPT       ", 512);
    put512(f, 2048, b, 512);
}

static int here(int unit, u32 key)
{
    return (U(unit)->state & US_PRESENT) && U(unit)->key == key;
}

static struct fdisk *polled;            /* a disk the next poll finds */
static void poll_attaches(void)
{
    if (polled) blk_register(&polled->b);
    polled = NULL;
}

static void case_kept(void)
{
    static struct fdisk x, y, z, w, v, p;
    one_volume(&x, 0x3101);
    one_volume(&y, 0x3102);
    one_volume(&z, 0x3103);
    one_volume(&w, 0x3104);
    one_volume(&v, 0x3106);
    one_volume(&p, 0x3107);
    blk_register(&x.b);
    blk_register(&y.b);
    check(here(0, 0x3101) && here(1, 0x3102), "two disks, the first two letters");
    blk_unregister(&x.b);
    blk_unregister(&y.b);
    blk_keep_units(3);
    blk_register(&z.b);                     /* a disk that had no letter comes first */
    check(here(2, 0x3103), "another disk takes the first letter that is not kept");
    blk_register(&y.b);                     /* the two the other way round */
    blk_register(&x.b);
    check(here(0, 0x3101) && here(1, 0x3102), "each kept letter back to its own disk, in any order");
    blk_unregister(&x.b);
    blk_unregister(&y.b);
    blk_unregister(&z.b);
    blk_keep_units(0xF);
    blk_register(&w.b);
    check(here(0, 0x3104), "every letter kept: the first free one, nothing is refused one");
    blk_unregister(&w.b);
    blk_keep_units(1);                      /* a wait nothing ended: DOS asks */
    req(0, 0x01);
    blk_register(&v.b);
    check(here(0, 0x3106), "after a DOS request nothing is kept");
    blk_unregister(&v.b);
    blk_keep_units(1);
    polled = &p;
    blk_poll_hook = poll_attaches;
    req(0, 0x01);                           /* the request's own poll attaches the disk */
    blk_poll_hook = 0;
    check(here(0, 0x3107), "a disk the request's own poll finds: nothing is kept for it either");
    blk_unregister(&p.b);
    blk_keep_units(0);
    blk_register(&y.b);
    blk_register(&z.b);
    check(here(1, 0x3102) && here(2, 0x3103), "nothing kept: a slot's own disk as before");
    blk_unregister(&y.b);
    blk_unregister(&z.b);
    one_volume(&z, 0x3105);
    blk_register(&z.b);
    check(here(0, 0x3105), "nothing kept: a new disk takes the first free letter");
    blk_unregister(&z.b);
}

/* design record 0052, section 13, point 1 (question 1320 (a)): an NVMe disk
   is never offered to the BIOS match, whose priv is the storage glue's; it
   gets its units as a USB disk does */
static void case_nvme(void)
{
    u8 b[512], t = 0x06;
    u32 s = 63, n = 200000;
    fd_make(&fd, 512, 262144, 0x5001);
    mbr(b, 1, &t, &s, &n);
    put512(&fd, 0, b, 512);
    fat16_bs(b, n, 63, "NVME       ", 512);
    put512(&fd, 63, b, 512);
    fd.b.kind = DK_NVME;
    matches = 0;
    plug();
    check(matches == 0, "nvme: not offered to the BIOS match");
    check((U(0)->state & US_PRESENT) && U(0)->lba == 63, "nvme: its unit made as a USB disk's");
    unplug();
    fd.b.kind = DK_USB;
    plug();
    check(matches == 1, "nvme: a USB disk still offered to it");
    unplug();
    fd.b.kind = DK_NVME;
    fd.b.wprot = 1;
    plug();
    U(0)->state &= ~US_CHANGED;
    memset(b, 0x5A, 512);
    check((U(0)->state & US_WPROT) && rw(0, 1, 900, 1, b) == 0x8100, "a write to a disk write protected: refused");
    fd.b.wprot = 0;
    check(rw(0, 1, 900, 1, b) == 0x0100, "its protection cleared since the mount: written");
    unplug();
    fd.b.kind = DK_USB;
    fd.b.wprot = 1;
    plug();
    U(0)->state &= ~US_CHANGED;
    fd.b.wprot = 0;
    check(rw(0, 1, 900, 1, b) == 0x8100, "a USB disk protected at its mount: refused until it is mounted again");
    unplug();
}

int main(void)
{
    cb = (struct wincb *)cbmem;
    cb->firstdrive = 3;
    cb->slotreq = 4;                    /* /R:4 */
    cb->dosver = 0x0616;
    cb->drvseg = 0x1000;
    cb->cb_lin = 0x10000UL;
    check(hi32((u64)3 << 32) == 3 && lo32(((u64)3 << 32) | 5) == 5, "the 64-bit halves");
    /* issue 0007: the two buffers come together or not at all */
    kmalloc_fail = 1;
    blk_init();
    check(bounce == NULL, "no memory: the block layer says it has none");
    blk_init();
    check(bounce != NULL, "with memory back it has both");
    blk_scan_fixed();
    check(cb->nunits == 4 && cb->nslots == 4, "four empty units with /R:4");
    case_mbr512();
    case_unwritten(512);
    case_unwritten(4096);
    case_first(512);
    case_first(4096);
    case_mbr4k();
    case_4k_bps();
    case_gpt512(0x0616);
    case_gpt512(0x070A);
    case_gpt4k();
    case_big(0x0616);
    case_big(0x070A);
    case_beyond2t();
    case_lost();
    case_beyond2t_512();
    case_past2t(0x070A);
    case_past2t(0x0616);
    case_past2t_mbr();
    case_past2t_chain();
    case_stale_many();
    case_stale_last();
    case_last_cylinder();
    case_novol_first();
    case_padded();
    case_huge();
    case_stale(512);
    case_stale(4096);
    case_random();
    case_flush();
    cb->dosver = 0x0616;
    case_tables(512);
    case_tables(4096);
    case_fsnames(512);
    case_fsnames(4096);
    case_short();
    case_order(0x0616);
    case_order(0x070A);
    case_vrs();
    case_novol();
    case_remount();
    case_kept();
    case_runout();
    case_ioctlq(0x0616, 0);
    case_ioctlq(0x0700, 0);
    case_ioctlq(0x070A, 1);
    case_ioctlq(0x0800, 1);
    case_nounits();
    case_nvme();
    printf("blkmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
