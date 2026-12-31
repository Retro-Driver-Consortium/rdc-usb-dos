/* rdcublk.c - the body's block layer: disk registry, partition scanning, DOS
   units and DOS device requests (design record 0002, section 4.5).

   Adapted from WINUSB 1.2's src/core/blk.c (https://github.com/ages2001/WINUSB,
   commit 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of
   its own; arrived on the author's grant as docs/legal-provenance.md records it
   (D3, D23). Every line of blk.c is placed by scripts/arrival/dos-ranges.json,
   kept here or left out with its class and place, and dosranges.py holds what
   is kept to WINUSB's by C tokens, comments aside. The edits it pins: the
   include (rdcublk.h, this host's, in place of WINUSB's core.h); the 64-bit
   arithmetic written with the image's helpers, since no C library is linked;
   match_bios, which is the take-over's match of record 0002, section 4.5, in
   place of WINUSB's first sector alone. Left out: WINDISK's report, the VxD's
   adoption and rebinding of units, and the letter query. blk_flush_all arrived
   for the flush when the controllers stop (record 0002, section 4.28). */
#include "rdcublk.h"

#define MAXDISKS 32
static struct blkdev *disks[MAXDISKS];
static int ndisks;
static u8 why[MAXDISKS];       /* blk_scan_fixed: why a fixed disk got no drive letter */
u8 *bounce;
static u8 *secbuf;              /* 8K scratch for partition/boot sector reads */
static int scanned;             /* fixed units assigned */
static u32 kept_units;          /* blk_keep_units */

/* request header offsets */
#define RH_UNIT     1
#define RH_CMD      2
#define RH_STATUS   3
#define RH_MEDIA    13

#define ST_DONE     0x0100
#define ST_BUSY     0x0200
#define ST_ERR      0x8000
#define E_WP        0x00
#define E_UNIT      0x01
#define E_NOTREADY  0x02
#define E_BADCMD    0x03
#define E_SEEK      0x06
#define E_NOTFOUND  0x08
#define E_WRITE     0x0A
#define E_READ      0x0B
#define E_GENERAL   0x0C
#define E_BADCHG    0x0F

void blk_init(void)
{
    /* one allocation for both: there is no free, so half of them must not stay taken */
    if (!bounce) bounce = kmalloc_align(BOUNCE_SIZE + 8192 + 8192, 4096);
    if (bounce) secbuf = bounce + BOUNCE_SIZE + 8192;
}

int blk_count(void) { return ndisks; }
struct blkdev *blk_get(int i) { return (i >= 0 && i < ndisks) ? disks[i] : NULL; }

/* ---- 512-byte sector view over any device sector size ---- */
static int dev_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr)
{
    int r = -1, tries;
    if (!d->present) return -2;
    for (tries = 0; tries < 3; tries++) {
        r = d->ops->rw(d, lba, cnt, buf, wr);
        if (r == 0) break;
        if (r == -2 || r == -3 || r == BLK_WRITE_UNCERTAIN) break;
    }
    if (lba == 0 && cnt) {
        if (r == 0) d->crc0 = crc32(0, buf, 512);
        else if (wr) d->crc0 = 0;
    }
    if (r) d->errors++;
    else if (wr) d->writes += cnt;
    else d->reads += cnt;
    return r;
}

/* read cnt512 512-byte sectors into buf (any address) */
int blk_read_abs(struct blkdev *d, u64 lba512, u32 cnt512, void *buf)
{
    u32 spd = d->ssize / 512;   /* 512-sectors per device sector */
    u8 *out = buf;
    if (spd <= 1) {
        while (cnt512) {
            u32 n = MIN(cnt512, MIN(d->maxxfer, BOUNCE_SIZE / 512));
            if (dev_rw(d, lba512, n, bounce, 0)) return -1;
            memcpy(out, bounce, n * 512);
            out += n * 512; lba512 += n; cnt512 -= n;
        }
        return 0;
    }
    while (cnt512) {
        u64 dl = rdcu_divq64(lba512, spd);
        u32 off = rdcu_mod64(lba512, spd);
        u32 dn = (off + cnt512 + spd - 1) / spd;
        u32 take;
        dn = MIN(dn, MIN(d->maxxfer, BOUNCE_SIZE / d->ssize));
        if (dev_rw(d, dl, dn, bounce, 0)) return -1;
        take = MIN(cnt512, dn * spd - off);
        memcpy(out, bounce + off * 512, take * 512);
        out += take * 512; lba512 += take; cnt512 -= take;
    }
    return 0;
}

static int write_abs(struct blkdev *d, u64 lba512, u32 cnt512, const void *buf)
{
    u32 spd = d->ssize / 512;
    const u8 *in = buf;
    int r;
    if (d->wprot) return -3;
    if (spd <= 1) {
        while (cnt512) {
            u32 n = MIN(cnt512, MIN(d->maxxfer, BOUNCE_SIZE / 512));
            memcpy(bounce, in, n * 512);
            r = dev_rw(d, lba512, n, bounce, 1);
            if (r) return r == -3 ? -3 : -1;
            in += n * 512; lba512 += n; cnt512 -= n;
        }
        return 0;
    }
    while (cnt512) {
        u64 dl = rdcu_divq64(lba512, spd);
        u32 off = rdcu_mod64(lba512, spd);
        u32 dn = (off + cnt512 + spd - 1) / spd;
        u32 take;
        dn = MIN(dn, MIN(d->maxxfer, BOUNCE_SIZE / d->ssize));
        take = MIN(cnt512, dn * spd - off);
        /* read-modify-write for partial device sectors */
        if (off || (take % spd)) {
            r = dev_rw(d, dl, dn, bounce, 0);
            if (r) return r == -3 ? -3 : -1;
        }
        memcpy(bounce + off * 512, in, take * 512);
        r = dev_rw(d, dl, dn, bounce, 1);
        if (r) return r == -3 ? -3 : -1;
        in += take * 512; lba512 += take; cnt512 -= take;
    }
    return 0;
}

#include "rdculost.c"             /* what a disk may lack (section 4.55) */

int blk_write_abs(struct blkdev *d, u64 lba512, u32 cnt512, const void *buf)
{
    int r = write_abs(d, lba512, cnt512, buf);
    /* a write to a disk known write-protected leaves nothing waiting, and its caller knows */
    if ((r != -3 || !d->wprot) && cnt512) blk_lost_note(d, lba512, lba512 + cnt512, r != 0);
    return r;
}

static u64 dev_sectors512(struct blkdev *d)
{
    return rdcu_mul64(d->sectors, d->ssize / 512);
}

/* partition start of a unit, 512-byte sectors */
static u64 unit_lba(const struct winunit *u)
{
    return u->lba | rdcu_shl64(u->lba_hi, 32);
}

/* ---- BPB handling ---- */
static int fat32_dos(void);
static int fat32_bs(const u8 *bs);

static int bpb_valid(const u8 *bs)
{
    u16 bps = bs[11] | (bs[12] << 8);
    u8 spc = bs[13];
    if (fat32_dos() && fat32_bs(bs) && ((bs[510] == 0x55 && bs[511] == 0xAA) || bs[0] == 0xEB || bs[0] == 0xE9))
        return 1;
    if (bs[510] != 0x55 || bs[511] != 0xAA) {
        /* some formatters omit the signature, accept a sane BPB anyway */
        if (bs[0] != 0xEB && bs[0] != 0xE9) return 0;
    }
    if (bps != 512) return 0;
    if (!spc || (spc & (spc - 1))) return 0;
    if (!(bs[14] | bs[15])) return 0;
    if (bs[16] < 1 || bs[16] > 2) return 0;
    if (!(bs[22] | bs[23])) return 0;       /* FAT12/16 only: sectors per FAT16 */
    return 1;
}

/* the full BPB of a unit (the one DOS gets): FAT32 needs 53 bytes */
static u8 *ubpbx(struct winunit *u)
{
    return (u8 *)cb + WIN_BPBXOFF + (u32)(u - cb->units) * WIN_BPBXSIZE;
}

/* FAT32 drives: MS-DOS 7.10 and later (FreeDOS with FAT32 reports 7.10 too) */
static int fat32_dos(void)
{
    return cb->dosver >= 0x070A && plat_mode == PM_DOS;
}

static int fat32_bs(const u8 *bs)
{
    return !(bs[22] | bs[23]) && !(bs[17] | bs[18]) && (bs[36] | bs[37] | bs[38] | bs[39]) &&
           bs[11] == 0 && bs[12] == 2 && bs[13] && !(bs[13] & (bs[13] - 1)) && (bs[16] == 1 || bs[16] == 2);
}

static void unit_fill_bpb(struct winunit *u, const u8 *bs)
{
    u32 spt = bs[24] | ((u32)bs[25] << 8), heads = bs[26] | ((u32)bs[27] << 8);
    memcpy(u->bpb, bs + 11, 25);
    memset(ubpbx(u), 0, WIN_BPBXSIZE);
    memcpy(ubpbx(u), bs + 11, fat32_bs(bs) ? 53 : 25);
    /* Not WINUSB's (design record 0063, section 2.3): a volume whose start no 16-bit cylinder reaches:
       DOS's track calls count from the volume's own start, for which its hidden sectors are 0 */
    if (u->lba_hi || u->lba / ((spt ? spt : 63) * (heads ? heads : 255)) > 0xFFFF) {       /* as geom has them */
        memset(u->bpb + 17, 0, 4);
        memset(ubpbx(u) + 17, 0, 4);
    }
    if (fat32_bs(bs)) {
        u->media = bs[21];
        if (bs[66] == 0x29) {
            u->serial = bs[67] | ((u32)bs[68] << 8) | ((u32)bs[69] << 16) | ((u32)bs[70] << 24);
            memcpy(u->label, bs + 71, 11);
        } else {
            u->serial = 0;
            memcpy(u->label, "NO NAME    ", 11);
        }
        return;
    }
    u->media = bs[21];
    if (bs[38] == 0x29) {
        u->serial = bs[39] | ((u32)bs[40] << 8) | ((u32)bs[41] << 16) | ((u32)bs[42] << 24);
        memcpy(u->label, bs + 43, 11);
    } else {
        u->serial = 0;
        memcpy(u->label, "NO NAME    ", 11);
    }
}

/* default BPB for empty slots: 1.44M-like geometry is useless for big sticks, use a 32 MB FAT16 shape */
static const u8 default_bpb[25] = {
    0x00, 0x02, 0x04, 0x01, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0xF8, 0x40, 0x00,
    0x3F, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00
};

int blk_dosunits = 1;            /* 0: Windows 95/98/ME Plug and Play, the I/O Supervisor gives the letters */
static int fat32_too;            /* blk_has_bpb: every volume (BIOS drive matching) */

/* file systems of the volumes (pent.fs) */
#define FS_NONE     0
#define FS_FAT      1           /* FAT12/16, FAT32 from MS-DOS 7.10: DOS mounts it */
#define FS_FAT32    2           /* FAT32 on an older DOS */
#define FS_NTFS     3
#define FS_EXFAT    4
#define FS_HPFS     5
#define FS_EXT      6
#define FS_HFS      7
/* The file systems named beyond WINUSB 1.2's six (design record 0002, section 4.37; roadmap
   task 3.9): WINUSB 1.4-pre's numbers and labels. */
#define FS_REFS     8
#define FS_BITLK    9
#define FS_XFS      10
#define FS_LUKS     11
#define FS_BTRFS    12
#define FS_F2FS     13
#define FS_HFSCL    14
#define FS_UDF      15
#define FS_ISO      16
#define FS_SWAP     17
#define FS_APFS     18
#define FS_JFS      19
#define FS_REISER   20
#define FS_UFS      21
#define FS_UNKNOWN  22          /* a partition whose boot sector was read, with no signature known here */
static const char *const fsname[] = { "", "", "FAT32", "NTFS", "EXFAT", "HPFS", "LINUX", "HFS+",
    "REFS", "BITLOCKER", "XFS", "LUKS", "BTRFS", "F2FS", "HFS", "UDF", "ISO9660", "LINUX SWAP",
    "APFS", "JFS", "REISERFS", "UFS", "UNKNOWN" };

/* partition table entries that are not volumes */
static int is_ext_type(u8 t)
{
    return t == 0x05 || t == 0x0F || t == 0x85;
}

static int is_fat_type(u8 t)
{
    return t == 0x01 || t == 0x04 || t == 0x06 || t == 0x0E || t == 0x0B || t == 0x0C;
}

/* Not WINUSB's (design record 0002, section 4.37): sector n of a volume of size 512-byte sectors
   (0: not known) into secbuf; no sector at or past the volume's end, or the disk's, is read */
static int vol_read(struct blkdev *d, u64 start, u32 size, u32 n)
{
    u64 end = dev_sectors512(d);
    if (size && n >= size) return -1;
    if (end && start + n >= end) return -1;
    return blk_read_abs(d, start + n, 1, secbuf);
}

/* Not WINUSB's (section 4.37): a partition table's block, by the number in the table, its 512-byte
   sector n, into secbuf; none at or past the disk's end is asked for, whatever number the table has */
static int tab_read(struct blkdev *d, u64 lba, u32 n)
{
    u32 f = d->ssize / 512;
    if (d->sectors && lba >= d->sectors) return -1;
    return vol_read(d, rdcu_mul64(lba, f), 0, n);
}

/* The signatures looked for after the boot sector's, in this order: the 512-byte sector of the
   volume, the offset in it and the bytes (their specifications: section 4.37's table). len 0: the
   volume recognition sequence. */
static const struct fssig {
    u8 fs, sector, len;
    u16 off;
    u8 sig[12];
} fssigs[] = {
    { FS_XFS,    0,   4,  0,   "XFSB" },
    { FS_LUKS,   0,   6,  0,   "LUKS\xBA\xBE" },
    { FS_APFS,   0,   4,  32,  "NXSB" },
    { FS_EXT,    2,   2,  56,  "\x53\xEF" },
    { FS_F2FS,   2,   4,  0,   "\x10\x20\xF5\xF2" },
    { FS_HFS,    2,   2,  0,   "H+" },
    { FS_HFS,    2,   2,  0,   "HX" },
    { FS_HFSCL,  2,   2,  0,   "BD" },
    { FS_SWAP,   7,   10, 502, "SWAPSPACE2" },
    { FS_SWAP,   7,   10, 502, "SWAP-SPACE" },
    { FS_HPFS,   16,  4,  0,   "\x49\xE8\x95\xF9" },
    { FS_UFS,    18,  4,  348, "\x54\x19\x01" },          /* UFS1: 00011954h, the fourth byte 0 */
    { FS_UFS,    18,  4,  348, "\x19\x01\x54\x19" },      /* UFS2: 19540119h, where makefs puts it */
    { FS_JFS,    64,  4,  0,   "JFS1" },
    { FS_ISO,    64,  0,  0,   "" },                       /* ISO 9660 or UDF: vol_recog */
    { FS_BTRFS,  128, 8,  64,  "_BHRfS_M" },
    { FS_REISER, 128, 8,  52,  "ReIsErFs" },
    { FS_REISER, 128, 9,  52,  "ReIsEr2Fs" },
    { FS_REISER, 128, 9,  52,  "ReIsEr3Fs" },
    { FS_UFS,    130, 4,  348, "\x19\x01\x54\x19" },      /* UFS2, where newfs puts it */
    { 0,         0,   0,  0,   "" }
};

/* The volume recognition sequence at 32 KB, a descriptor each 2,048 bytes (ECMA-167, part 2,
   section 8): UDF where it names ECMA-167 (NSR02, NSR03) after its extended area's beginning,
   ISO 9660 where it has that standard's descriptors alone, 0 where there is none */
static int vol_recog(struct blkdev *d, u64 start, u32 size)
{
    int iso = 0, bea = 0;
    u32 n;
    for (n = 64; n < 128 && !vol_read(d, start, size, n); n += 4) {
        if (!memcmp(secbuf + 1, "CD001", 5)) iso = 1;
        else if (!memcmp(secbuf + 1, "BEA01", 5)) bea = 1;
        else if (bea && (!memcmp(secbuf + 1, "NSR02", 5) || !memcmp(secbuf + 1, "NSR03", 5))) return FS_UDF;
        else if (memcmp(secbuf + 1, "BOOT2", 5) && memcmp(secbuf + 1, "CDW02", 5) && memcmp(secbuf + 1, "TEA01", 5)) break;
    }
    if (iso) return FS_ISO;
    return bea ? FS_UDF : 0;
}

/* the file system of a volume whose boot sector, in secbuf, is none of DOS's */
static int fs_signature(struct blkdev *d, u64 start, u32 size)
{
    const struct fssig *g;
    u32 at = 0;
    int have = 1, v;
    for (g = fssigs; g->fs; g++) {
        if (!g->len) {
            v = vol_recog(d, start, size);
            if (v) return v;
            continue;
        }
        if (g->sector != at) {
            at = g->sector;
            have = !vol_read(d, start, size, at);
        }
        if (have && !memcmp(secbuf + g->off, g->sig, g->len)) return g->fs;
    }
    return FS_UNKNOWN;
}

/* Not WINUSB's (section 4.37): a GPT entry that holds no volume by its type, Microsoft's reserved
   partition (E3C9E316-0B5C-4DB8-817D-F92DF00215AE) and GRUB's BIOS boot partition
   (21686148-6449-6E6F-744E-656564454649) */
static int gpt_novol(const u8 *e)
{
    static const u8 msr[16] = { 0x16, 0xE3, 0xC9, 0xE3, 0x5C, 0x0B, 0xB8, 0x4D, 0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE };
    static const u8 bios[16] = { 0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6F, 0x6E, 0x74, 0x4E, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49 };
    return !memcmp(e, msr, 16) || !memcmp(e, bios, 16);
}

/* Not WINUSB's (section 4.37): 1 if each entry's status byte is one a partition table has, 00h or
   80h; a boot program with no table there (a whole-disk volume of a kind not known) mostly has
   others */
static int mbr_table(const u8 *m)
{
    int i;
    for (i = 0; i < 4; i++)
        if (m[446 + i * 16] & 0x7F) return 0;
    return 1;
}

/* Not WINUSB's (section 4.37): 1 if n bytes are zero */
static int zeros(const u8 *p, u32 n)
{
    while (n--)
        if (*p++) return 0;
    return 1;
}

/* Not WINUSB's (section 4.37): the file system a boot sector names where FAT has its OEM name, which
   a FAT volume may carry too, with a field no FAT volume has beside it; FS_NONE: none of these.
   NTFS and BitLocker: sectors of 256 to 4,096 bytes, and the reserved sectors, the FATs and the root
   entries 0; exFAT: the old BPB (bytes 11 to 63) 0; ReFS: FSRS at 16 */
static int boot_fs(const u8 *b)
{
    if (!memcmp(b + 3, "EXFAT   ", 8)) return zeros(b + 11, 53) ? FS_EXFAT : FS_NONE;
    if (!memcmp(b + 3, "ReFS\0\0\0", 8)) return memcmp(b + 16, "FSRS", 4) ? FS_NONE : FS_REFS;
    if (b[11] || !b[12] || b[12] > 16 || (b[12] & (b[12] - 1)) || !zeros(b + 14, 5)) return FS_NONE;
    if (!memcmp(b + 3, "NTFS    ", 8)) return FS_NTFS;
    if (!memcmp(b + 3, "-FVE-FS-", 8)) return FS_BITLK;
    return FS_NONE;
}

/* the file system of the volume at 512-byte sector start, size sectors (0: not known); reads secbuf */
static int classify(struct blkdev *d, u64 start, u32 size)
{
    int b;
    if (vol_read(d, start, size, 0)) return FS_NONE;
    b = boot_fs(secbuf);
    if (b) return b;
    if (fat32_bs(secbuf) && ((secbuf[510] == 0x55 && secbuf[511] == 0xAA) || secbuf[0] == 0xEB || secbuf[0] == 0xE9))
        return fat32_dos() ? FS_FAT : FS_FAT32;
    if (bpb_valid(secbuf)) return FS_FAT;
    return fs_signature(d, start, size);
}

static int disk_index(struct blkdev *d)
{
    int i;
    for (i = 0; i < ndisks; i++) if (disks[i] == d) return i;
    return -1;
}

/* is this partition already served by DOS through INT 13h? */
static int bios_mounted(struct blkdev *d, u64 start)
{
    int i;
    if (!d->shared) return 0;
    if (rdcu_shr64(start, 32)) return 0;    /* DOS's own disk drivers count 32 bits of 512-byte sectors */
    if (cb->nmounted == 0xFF) return 1;     /* FreeDOS: its own drives, list unknown */
    for (i = 0; i < cb->nmounted && i < 16; i++) {
        if (cb->mounted[i].biosdrv - 0x80 == (int)d->shared - 1 && cb->mounted[i].start == start) return 1;
    }
    return 0;
}

struct pent { u8 type; u8 fs; u8 novol; u64 start; u32 size; };   /* 512-byte sectors (after scan_parts); novol: an entry that gets no letter as UNKNOWN */

/* collect the volumes of a disk: primaries first, then logical drives */
static int scan_parts_raw(struct blkdev *d, struct pent *pe, int max);

/* Not WINUSB's (design record 0063, section 2.1): an entry that names blocks the disk does not have,
   from another disk's table or a table written for another block size. No letter; said in the log,
   and at the start on the screen by the count */
static void no_letter(struct blkdev *d, u64 start)
{
    if (d->past < 0xFF) d->past++;
    kprintf("  partition at sector %lx%08lxh past the disk's end: no drive letter\n", (u32)rdcu_shr64(start, 32), (u32)start);
}

/* 1 where the 512-byte sector start, on the disk, begins a FAT volume that ends on it too; reads secbuf */
static int volume_fits(struct blkdev *d, u64 start)
{
    int fs = classify(d, start, 0);
    u32 n;
    if (fs != FS_FAT && fs != FS_FAT32) return 0;
    n = secbuf[0x13] | ((u32)secbuf[0x14] << 8);
    if (!n) n = *(u32 *)(secbuf + 0x20);
    return n && n <= dev_sectors512(d) - start;
}

/* An entry's first and last block, by the table, against the disk's (design record 0063, section 2.1):
   the entry's count of blocks, at most 2^32 - 1, which holds any FAT volume; or 0, no letter and no place
   in the list. One that starts on the disk and ends past it is kept for a FAT volume that ends on the
   disk, and cut there. A disk that does not give its size past 2^32 blocks ends there. novol: nothing is
   said of an entry that is no partition (a boot program's bytes, a protective one). Reads secbuf (1 in
   *read) where the entry ends past the disk */
static u32 on_disk(struct blkdev *d, u64 first, u64 last, int novol, int *read)
{
    *read = 0;
    if (last >= d->sectors) {
        u64 start = rdcu_mul64(first, d->ssize / 512);
        last = d->sectors - 1;
        *read = first <= last;
        if (first > last || !volume_fits(d, start)) {
            if (!novol) no_letter(d, start);
            return 0;
        }
    }
    return (u32)MIN(last - first, 0xFFFFFFFEUL) + 1;
}

/* partition tables are written in device sectors: convert to 512-byte units, then find the
   file system of every partition. foreign: file systems DOS cannot mount stay in the list
   (they get a drive letter of their own on removable disks) */
static int scan_parts(struct blkdev *d, struct pent *pe, int max, int foreign)
{
    int n = scan_parts_raw(d, pe, max), i, k;
    u32 f = d->ssize / 512;
    if (n > 0 && f > 1) {
        for (i = 0; i < n; i++) {
            if (pe[i].start == 0 && pe[i].size == (u32)MIN(dev_sectors512(d), 0xFFFFFFFFUL)) continue;
            pe[i].start = rdcu_mul64(pe[i].start, f);
            /* a FAT volume has fewer than 2^32 512-byte sectors */
            pe[i].size = rdcu_mul64(pe[i].size, f) > 0xFFFFFFFFUL ? 0xFFFFFFFFUL : pe[i].size * f;
        }
    }
    for (i = k = 0; i < n; i++) {
        pe[i].fs = (u8)classify(d, pe[i].start, pe[i].size);
        if (pe[i].fs == FS_UNKNOWN && pe[i].novol) continue;
        if (pe[i].fs == FS_NONE || (pe[i].fs != FS_FAT && !foreign && !fat32_too)) continue;
        pe[k++] = pe[i];
    }
    return n < 0 ? n : k;
}

static int scan_parts_raw(struct blkdev *d, struct pent *pe, int max)
{
    int n = 0, i, guard, read, novol;
    u32 size, ext = 0, total = (u32)MIN(dev_sectors512(d), 0xFFFFFFFFUL);
    static u8 mbr[512];
    d->past = 0;
    if (blk_read_abs(d, 0, 1, secbuf)) return -1;
    memcpy(mbr, secbuf, 512);
    /* superfloppy: a volume boot sector at LBA 0 (FAT, NTFS, exFAT) */
    if (boot_fs(mbr) ||
        ((bpb_valid(mbr) || fat32_bs(mbr)) && (mbr[0] == 0xEB || mbr[0] == 0xE9))) {
        u8 t = mbr[0x1C2];
        u32 s = mbr[0x1C6] | ((u32)mbr[0x1C7] << 8) | ((u32)mbr[0x1C8] << 16) | ((u32)mbr[0x1C9] << 24);
        if (!(mbr[510] == 0x55 && mbr[511] == 0xAA && is_fat_type(t) && s && s < total)) {
            pe[0].type = 0x06; pe[0].novol = 0; pe[0].start = 0; pe[0].size = total;
            return 1;
        }
    }
    if (mbr[510] != 0x55 || mbr[511] != 0xAA) return 0;
    if (mbr[0x1C2] == 0xEE) {
        /* GPT protective MBR: every partition entry, anywhere on the disk (beyond 2 TB too);
           LBAs are in device sectors */
        u64 entlba;
        u32 nent, esz, k;
        int again = 0;
        if (tab_read(d, 1, 0)) return n;
        if (memcmp(secbuf, "EFI PART", 8)) return n;
        entlba = *(u32 *)(secbuf + 72) | rdcu_shl64(*(u32 *)(secbuf + 76), 32);
        nent = *(u32 *)(secbuf + 80);
        esz = *(u32 *)(secbuf + 84);
        if (esz < 128 || esz > 512) return n;
        for (k = 0; k < nent && k < 128; k++) {
            u32 off = (k * esz) % 512;
            u8 *e;
            u64 first, last;
            if ((off == 0 || again) && tab_read(d, entlba, (k * esz) / 512)) break;
            again = 0;                      /* 1: the table's sector was read over */
            e = secbuf + off;
            if (!(*(u32 *)e | *(u32 *)(e + 4) | *(u32 *)(e + 8) | *(u32 *)(e + 12))) continue;   /* unused */
            first = *(u32 *)(e + 32) | rdcu_shl64(*(u32 *)(e + 36), 32);
            last = *(u32 *)(e + 40) | rdcu_shl64(*(u32 *)(e + 44), 32);
            if (last < first) continue;
            novol = gpt_novol(e);
            size = on_disk(d, first, last, novol, &again);
            if (!size || n >= max || rdcu_shr64(first, 32) >= 256 / (d->ssize / 512)) continue;     /* beyond 512 TB */
            if (novol) {                    /* a kind that holds no volume as a rule: no place taken for one without */
                u32 f = d->ssize / 512;
                int fs = classify(d, rdcu_mul64(first, f), size > 0xFFFFFFFFUL / f ? 0xFFFFFFFFUL : size * f);
                again = 1;
                if (fs == FS_NONE || fs == FS_UNKNOWN) continue;
            }
            pe[n].type = 0x0E; pe[n].novol = (u8)novol; pe[n].start = first; pe[n].size = size;
            n++;
        }
        return n;
    }
    for (i = 0; i < 4; i++) {               /* max is 16 or more */
        u8 *e = mbr + 446 + i * 16;
        u32 s = *(u32 *)(e + 8), sz = *(u32 *)(e + 12);
        if (!e[4] || !sz) continue;
        if (is_ext_type(e[4])) {
            if (!ext) ext = s;
            continue;
        }
        novol = e[4] == 0xEE || !mbr_table(mbr);
        size = on_disk(d, s, (u64)s + (sz - 1), novol, &read);
        if (!size) continue;
        pe[n].type = e[4]; pe[n].novol = (u8)novol; pe[n].start = s; pe[n].size = size; n++;
    }
    if (ext) {
        u64 cur = ext;                      /* past 32 bits too: the sums of a chain on a large disk */
        for (guard = 0; guard < 64; guard++) {
            u8 *e1, e2[16];
            if (cur >= d->sectors) {
                if (mbr_table(mbr)) no_letter(d, rdcu_mul64(cur, d->ssize / 512));     /* its drives' places are not known */
                break;
            }
            if (tab_read(d, cur, 0)) break;
            if (secbuf[510] != 0x55 || secbuf[511] != 0xAA) break;
            e1 = secbuf + 446;
            memcpy(e2, secbuf + 462, 16);
            if (e1[4] && !is_ext_type(e1[4]) && *(u32 *)(e1 + 12)) {
                u64 first = cur + *(u32 *)(e1 + 8);
                u8 type = e1[4];
                novol = !mbr_table(mbr);
                size = on_disk(d, first, first + (*(u32 *)(e1 + 12) - 1), novol, &read);
                if (size && n < max) {
                    pe[n].type = type; pe[n].novol = (u8)novol;
                    pe[n].start = first;
                    pe[n].size = size;
                    n++;
                }
            }
            if (is_ext_type(e2[4])) {
                u64 nx = (u64)ext + *(u32 *)(e2 + 8);
                if (nx == cur || !*(u32 *)(e2 + 8)) break;
                cur = nx;
            } else {
                break;
            }
        }
    }
    return n;
}

/* 1 if a FAT volume of d (FAT32 included) has the boot sector BPB of a DOS drive: bpb is the
   25-byte BPB of the DOS block device (bytes per sector .. total sectors), compared without
   the geometry and hidden sectors fields, which DOS may have adjusted */
/* a DOS drive (its BPB from IO.SYS) is on disk d: a partition with the same boot sector
   BPB, or a partition without a FAT boot sector (a drive DOS calls unformatted: UDF, a new
   partition) at the place or of the size the BPB names */
int blk_has_bpb(struct blkdev *d, const u8 *bpb)
{
    struct pent pe[24];
    int n, i;
    u32 hidden = bpb[17] | ((u32)bpb[18] << 8) | ((u32)bpb[19] << 16) | ((u32)bpb[20] << 24);
    u32 total = bpb[8] | ((u32)bpb[9] << 8);
    if (!total) total = bpb[21] | ((u32)bpb[22] << 8) | ((u32)bpb[23] << 16) | ((u32)bpb[24] << 24);
    fat32_too = 1;
    n = scan_parts(d, pe, 24, 1);
    fat32_too = 0;
    for (i = 0; i < n; i++) {
        u32 btot;
        if (blk_read_abs(d, pe[i].start, 1, secbuf)) continue;
        btot = secbuf[0x13] | ((u32)secbuf[0x14] << 8);
        if (!btot) btot = *(u32 *)(secbuf + 0x20);
        /* the same BPB (DOS may keep the total sectors in the other field) */
        if (secbuf[510] == 0x55 && secbuf[511] == 0xAA && !memcmp(secbuf + 0x0B, bpb, 8) &&
            !memcmp(secbuf + 0x15, bpb + 10, 3) && btot == total)
            return 1;
        if (!bpb_valid(secbuf) && !(secbuf[0x26] == 0x29 && secbuf[0x52] == 'F') &&
            (hidden == pe[i].start || (total && total == pe[i].size)))
            return 1;
    }
    return 0;
}

/* a volume DOS cannot mount (NTFS, exFAT, FAT32 before MS-DOS 7.10, ...) still gets its
   drive letter: DOS sees a tiny write-protected FAT12 volume labelled with the name of the
   file system, with nothing on it */
#define SYN_SECTORS 8
static void syn_mount(struct winunit *u, int fs)
{
    u8 *b = u->bpb;
    const char *nm = fsname[fs];
    int i;
    memset(b, 0, 25);
    b[1] = 2;                           /* 512 bytes per sector */
    b[2] = 1;                           /* 1 sector per cluster */
    b[3] = 1;                           /* 1 reserved sector */
    b[5] = 1;                           /* 1 FAT */
    b[6] = 16;                          /* 16 root directory entries */
    b[8] = SYN_SECTORS;
    b[10] = 0xF8;
    b[11] = 1;                          /* sectors per FAT */
    b[13] = 63;
    b[15] = 255;
    *(u32 *)(b + 17) = u->lba;
    memset(ubpbx(u), 0, WIN_BPBXSIZE);
    memcpy(ubpbx(u), b, 25);
    u->media = 0xF8;
    u->serial = u->lba ^ u->key;
    for (i = 0; i < 11; i++) u->label[i] = *nm ? *nm++ : ' ';
    u->state |= US_FOREIGN;
}

/* sector n of the volume of syn_mount */
static void syn_sector(struct winunit *u, u32 n, u8 *p)
{
    memset(p, 0, 512);
    if (n == 0) {
        p[0] = 0xEB; p[1] = 0x3C; p[2] = 0x90;
        memcpy(p + 3, "WINDRV  ", 8);
        memcpy(p + 11, u->bpb, 25);
        p[38] = 0x29;
        *(u32 *)(p + 39) = u->serial;
        memcpy(p + 43, u->label, 11);
        memcpy(p + 54, "FAT12   ", 8);
        p[510] = 0x55; p[511] = 0xAA;
    } else if (n == 1) {
        p[0] = 0xF8; p[1] = 0xFF; p[2] = 0xFF;
    } else if (n == 2) {
        memcpy(p, u->label, 11);        /* the volume label entry */
        p[11] = 0x08;
    }
}

/* read the boot sector of a unit and update its BPB/state */
/* found: the file system the scan found, the unit being given this disk's partition; FS_NONE: DOS
   builds the BPB again. Not WINUSB's (section 4.37): a unit DOS has had as a FAT volume is not
   made a placeholder because its boot sector is no longer one, and a placeholder whose boot sector
   cannot be read stays one */
static int unit_mount(struct winunit *u, struct blkdev *d, int found)
{
    int fs = found ? found : classify(d, unit_lba(u), u->sectors);
    if (!found && fs == FS_NONE && (u->state & US_FOREIGN)) return 0;
    if (!found && fs == FS_UNKNOWN && !(u->state & US_FOREIGN)) fs = FS_NONE;
    u->state &= ~US_FOREIGN;
    if (fs == FS_FAT && !blk_read_abs(d, unit_lba(u), 1, secbuf)) {
        unit_fill_bpb(u, secbuf);
        return 0;
    }
    if (fs != FS_NONE && fs != FS_FAT && u->type == UT_SLOT) {
        syn_mount(u, fs);
        return 0;
    }
    memcpy(u->bpb, default_bpb, 25);
    memset(ubpbx(u), 0, WIN_BPBXSIZE);
    memcpy(ubpbx(u), default_bpb, 25);
    u->media = 0xF8;
    memcpy(u->label, "NO NAME    ", 11);
    return 1;
}

static u32 disk_key2(struct blkdev *d)
{
    return d->key2;
}

static int add_unit(int type, struct blkdev *d, struct pent *p, int partno)
{
    struct winunit *u;
    if (cb->nunits >= WIN_MAXUNITS) return -1;
    if (cb->firstdrive + cb->nunits >= 26) return -1;
    u = &cb->units[cb->nunits];
    memset(u, 0, sizeof(*u));
    u->type = (u8)type;
    u->disk = 0xFF;
    if (d) {
        u->disk = (u8)disk_index(d);
        u->key = d->key;
        u->key2 = disk_key2(d);
        u->part = (u8)partno;
        u->lba = (u32)p->start;
        u->lba_hi = (u8)rdcu_shr64(p->start, 32);
        u->sectors = p->size;
        u->ptype = p->type;
        u->state = US_PRESENT;
        if (d->wprot) u->state |= US_WPROT;
        unit_mount(u, d, p->fs);
    } else {
        memcpy(u->bpb, default_bpb, 25);
        memset(ubpbx(u), 0, WIN_BPBXSIZE);
        memcpy(ubpbx(u), default_bpb, 25);
        u->media = 0xF8;
    }
    return cb->nunits++;
}

/* DOS core init: create fixed units for every disk known now, then empty slots */
void blk_scan_fixed(void)
{
    struct pent pe[16];
    int i, j, n, nslots;
    if (scanned) return;
    scanned = 1;
    cb->nunits = 0;
    if (cb->opts2 & OPT2_NODISK) {
        kprintf("no DOS drive letters (MS-DOS 7: Windows owns the disks, /DOSDISK for DOS)\n");
        cb->nfixed = cb->nslots = 0;
        return;
    }
    for (i = 0; i < ndisks; i++) {
        struct blkdev *d = disks[i];
        if (d->removable || d->cdrom) continue;
        if (d->kind == DK_IDE && d->shared) {
            /* the IDE channel belongs to the BIOS (and to WDCTRL in Windows) */
            kprintf("disk%d: %s on a BIOS IDE channel, skipped\n", i, d->model);
            why[i] = 1;
            continue;
        }
        n = scan_parts(d, pe, 16, 0);
        why[i] = n <= 0 ? 2 : 3;
        kprintf("disk%d: %s, %d FAT partition(s)%s\n", i, d->model, n < 0 ? 0 : n,
                d->shared ? " (BIOS disk)" : "");
        for (j = 0; j < n; j++) {
            if (bios_mounted(d, pe[j].start) && !(cb->opts & OPT_ALL)) {
                kprintf("  part %d @%lu already mounted by DOS, skipped\n", j, (u32)pe[j].start);
                continue;
            }
            if (add_unit(UT_FIXED, d, &pe[j], j) < 0) break;
            why[i] = 0;
        }
    }
    cb->nfixed = cb->nunits;
    nslots = cb->slotreq & 0x7F;
    if (cb->slotreq & 0x80) {
        /* no /R:n: at least the default, more when the removable disks found at the start
           have more partitions (each gets a letter), and one to spare */
        int need = 0;
        for (i = 0; i < ndisks; i++) {
            if (!disks[i]->removable || disks[i]->cdrom || !disks[i]->present) continue;
            n = scan_parts(disks[i], pe, 16, 1);
            if (n > 0) need += n;
        }
        if (need && need + 1 > nslots) nslots = need + 1;
    }
    if (nslots > WIN_MAXUNITS - cb->nunits) nslots = WIN_MAXUNITS - cb->nunits;
    if (nslots > 26 - cb->firstdrive - cb->nunits) nslots = 26 - cb->firstdrive - cb->nunits;
    if (nslots < 0) nslots = 0;
    for (i = 0; i < nslots; i++)
        if (add_unit(UT_SLOT, NULL, NULL, 0) < 0) break;
    cb->nslots = (u8)(cb->nunits - cb->nfixed);
    /* removable disks known at init (USB in DOS mode) go into slots */
    for (i = 0; i < ndisks; i++)
        if (disks[i]->removable) blk_register(disks[i]);
}


/* slot assignment for hot-plugged (removable) disks */
/* a removable disk the BIOS also offers through INT 13h (USB or SD boot support):
   its partitions that DOS already has as drives stay with DOS */
static void match_bios(struct blkdev *d)
{
    /* an NVMe disk is never given a BIOS number, and its priv is not the
       storage glue's (design record 0052, section 13, point 1; question 1320 (a)) */
    if (d->kind == DK_NVME) return;
    rdcu_bios_match(d);
}

/* Bit n: unit n held a disk when Windows started, and its letter is looked for again (rdcuback.c,
   until every such unit holds a disk or its bound runs out). A disk that is not proven the same
   as the one a slot held takes a kept slot only where no other is free, so that another disk's
   letter is not taken before that disk is found again. 0: nothing is kept; DOS's next request
   drops it too. */
void blk_keep_units(u32 mask)
{
    kept_units = mask;
}

static int slot_attach(struct blkdev *d)
{
    struct pent pe[16];
    int n, j, i, used = 0;
    if (!blk_dosunits) return 0;     /* no DOS drive letters (Plug and Play: IOS owns the disks) */
    match_bios(d);                   /* a BIOS disk is served by its number with no letter of ours too */
    if (!cb->nunits) return 0;
    n = scan_parts(d, pe, 16, 1);
    if (n <= 0) {
        kprintf("disk%d: no volume DOS can use\n", disk_index(d));
        return 0;
    }
    for (j = 0; j < n; j++) {
        int pick = -1;
        if (bios_mounted(d, pe[j].start)) {
            kprintf("disk%d part %d: already a DOS drive through the BIOS, skipped\n", disk_index(d), j);
            continue;
        }
        /* sticky: same device and partition gets its old slot back, else the first free slot, a
           kept one last */
        for (i = 0; i < cb->nunits; i++) {
            struct winunit *u = &cb->units[i];
            if (u->type == UT_SLOT && !(u->state & (US_PRESENT | US_TAKEN)) && u->key == d->key &&
                u->key2 == d->key2 && u->part == j && u->key) { pick = i; break; }
        }
        if (pick < 0) {
            int last = -1;
            for (i = 0; i < cb->nunits; i++) {
                struct winunit *u = &cb->units[i];
                if (u->type != UT_SLOT || (u->state & (US_PRESENT | US_TAKEN))) continue;
                if (i >= 32 || !(kept_units >> i & 1)) { pick = i; break; }
                if (last < 0) last = i;
            }
            if (pick < 0) pick = last;
        }
        if (pick < 0) {
            kprintf("disk%d: no free drive letter for partition %d (use /R:n)\n", disk_index(d), j);
            break;
        }
        {
            struct winunit *u = &cb->units[pick];
            u->disk = (u8)disk_index(d);
            u->key = d->key;
            u->key2 = d->key2;
            u->part = (u8)j;
            u->lba = (u32)pe[j].start;
            u->lba_hi = (u8)rdcu_shr64(pe[j].start, 32);
            u->sectors = pe[j].size;
            u->ptype = pe[j].type;
            u->state = US_PRESENT | US_CHANGED | (u->state & US_DROPW);
            if (d->wprot) u->state |= US_WPROT;
            u->gen++;
            unit_mount(u, d, pe[j].fs);
            kprintf("disk%d part %d -> %c:%s%s\n", disk_index(d), j, 'A' + cb->firstdrive + pick,
                    pe[j].fs == FS_FAT ? "" : " ", fsname[pe[j].fs]);
            plat_unit_changed(pick);
            used++;
        }
    }
    return used;
}

int blk_register(struct blkdev *d)
{
    int i = disk_index(d);
    if (i < 0) {
        if (ndisks >= MAXDISKS) return -1;
        /* reuse a hole left by an unplugged disk */
        i = ndisks++;
        disks[i] = d;
    }
    d->index = (u8)i;
    if (!d->maxxfer) d->maxxfer = 128;
    if (d->removable && scanned) slot_attach(d);
    else if (!d->removable && scanned) {
        /* VxD side: bind fixed units created by the DOS core */
        int k;
        for (k = 0; k < cb->nunits; k++) {
            struct winunit *u = &cb->units[k];
            if (u->type == UT_FIXED && u->key == d->key && u->key2 == d->key2) u->disk = (u8)i;
        }
    }
    return i;
}

void blk_unregister(struct blkdev *d)
{
    int i = disk_index(d), k;
    if (i < 0) return;
    for (k = 0; k < cb->nunits; k++) {
        struct winunit *u = &cb->units[k];
        if (u->disk == i) {
            u->disk = 0xFF;
            if (u->state & US_PRESENT) {
                kprintf("%c: removed\n", 'A' + cb->firstdrive + k);
                u->state = US_CHANGED | (u->state & US_DROPW);
                u->gen++;
                plat_unit_changed(k);
            }
        }
    }
    /* keep the array dense: move the last disk into the hole and fix unit links */
    ndisks--;
    if (i != ndisks) {
        disks[i] = disks[ndisks];
        disks[i]->index = (u8)i;
        for (k = 0; k < cb->nunits; k++)
            if (cb->units[k].disk == ndisks) cb->units[k].disk = (u8)i;
    }
    disks[ndisks] = NULL;
}

#ifdef RDCU_POLL_CLASSES
/* Not WINUSB's: the units are the DOS driver's, made at CONFIG.SYS time (design record 0010,
   section 9); its state is src/vxd/rdcuvsto.c's */
void blk_adopt_units(void)
{
    scanned = 1;
}

void blk_attach(struct blkdev *d)
{
    slot_attach(d);
}
#endif

void blk_flush_all(void)
{
    int i;
    for (i = 0; i < ndisks; i++)
        if (disks[i]->present && disks[i]->ops->flush) disks[i]->ops->flush(disks[i]);
}


/* ---- DOS request processing ---- */
static void setst(u8 *pkt, u16 st)
{
    *(u16 *)(pkt + RH_STATUS) = st;
}

static struct blkdev *unit_disk(struct winunit *u)
{
    if (u->disk == 0xFF || u->disk >= ndisks) return NULL;
    return disks[u->disk];
}

static u16 io_error(int r, int wr)
{
    if (r == -2) return ST_ERR | ST_DONE | E_NOTREADY;
    if (r == -3) return ST_ERR | ST_DONE | E_WP;
    return ST_ERR | ST_DONE | (wr ? E_WRITE : E_READ);
}

/* offset of a CB field as seen from the driver segment */
static u32 cb_farptr(void *field)
{
    u32 off = (u32)field - (u32)cb + (cb->cb_lin - (u32)cb->drvseg * 16UL);
    return ((u32)cb->drvseg << 16) | (off & 0xFFFF);
}

/* Not WINUSB's (design record 0002, section 4.11): a write to a unit whose disk
   went or came and whose BPB DOS has not built since carries what DOS kept of the
   disk before. The first is refused, as WINUSB refuses it; the next are dropped and
   answered as done, so that a DOS that keeps writing the same buffers after Fail
   comes to its media check, and nothing of the old disk reaches the new one.
   1: this write is dropped. */
/* the units (by bit) whose dropped writes are still to be said on the screen, and those
   said of, or owed, since DOS built their BPB: once for a change, not for every write */
#ifndef RDCU_POLL_CLASSES       /* the DOS driver's: the VxD drops no write (rdcu_vsto_dos) */
static u16 lost_owed, lost_said;
#endif

static int stale_write(struct winunit *u)
{
    int letter = 'A' + cb->firstdrive + (int)(u - cb->units);
    if (u->state & US_DROPW) {
#ifndef RDCU_POLL_CLASSES
        u16 bit = (u16)(1 << (u - cb->units));
        lost_owed |= (u16)(bit & ~lost_said);
        lost_said |= bit;
#endif
        kprintf("%c: write to a changed unit dropped\n", letter);
        return 1;
    }
    u->state |= US_DROPW;
    kprintf("%c: write to a changed unit refused\n", letter);
    return 0;
}

static int dos_rw(u8 *pkt, struct winunit *u, int wr)
{
    struct blkdev *d = unit_disk(u);
    u16 cnt = *(u16 *)(pkt + 0x12);
    u32 start = *(u16 *)(pkt + 0x14);
    u8 *buf = plat_rm(*(u32 *)(pkt + 0x0E));
    int r;
    if (start == 0xFFFF && pkt[0] >= 0x1E) start = *(u32 *)(pkt + 0x1A);
    if (!d || !(u->state & US_PRESENT)) {
        if (wr && (u->state & US_CHANGED) && u->type == UT_SLOT && stale_write(u)) {
            setst(pkt, ST_DONE);
            return 0;
        }
        *(u16 *)(pkt + 0x12) = 0;
        setst(pkt, ST_ERR | ST_DONE | E_NOTREADY);
        return 0;
    }
    /* reads of new media are harmless (absolute reads may precede the media check);
       writes must not hit new media with buffers that belong to the previous one */
    if (wr && (u->state & US_CHANGED) && u->type == UT_SLOT) {
        if (stale_write(u)) {
            setst(pkt, ST_DONE);
            return 0;
        }
        *(u16 *)(pkt + 0x12) = 0;
        *(u32 *)(pkt + 0x16) = cb_farptr(u->label);
        setst(pkt, ST_ERR | ST_DONE | E_BADCHG);
        return 0;
    }
    if (u->state & US_FOREIGN) {
        u32 k;
        if (wr || start >= SYN_SECTORS || cnt > SYN_SECTORS - start) {
            *(u16 *)(pkt + 0x12) = 0;
            setst(pkt, ST_ERR | ST_DONE | (wr ? E_WP : E_NOTFOUND));
            return 0;
        }
        for (k = 0; k < cnt; k++) syn_sector(u, start + k, buf + k * 512);
        setst(pkt, ST_DONE);
        return 0;
    }
    if (start > u->sectors || cnt > u->sectors - start) {
        *(u16 *)(pkt + 0x12) = 0;
        setst(pkt, ST_ERR | ST_DONE | E_NOTFOUND);
        return 0;
    }
    /* Not WINUSB's: for an NVMe disk the disk's own state too, which its controller's reset
       may clear after the mount (design record 0052, section 3); the write itself refuses
       the rest */
    if (wr && (u->state & US_WPROT) && (d->kind != DK_NVME || d->wprot)) {
        *(u16 *)(pkt + 0x12) = 0;
        setst(pkt, ST_ERR | ST_DONE | E_WP);
        return 0;
    }
    r = wr ? blk_write_abs(d, unit_lba(u) + start, cnt, buf) : blk_read_abs(d, unit_lba(u) + start, cnt, buf);
    if (r) {
        *(u16 *)(pkt + 0x12) = 0;
        setst(pkt, io_error(r, wr));
        return 0;
    }
    setst(pkt, ST_DONE);
    return 0;
}

/* design record 0002, section 4.55: the enhanced mode driver's, for a request it gave
   up before its worker began it. The sectors of a write that dos_rw would have made are
   kept as a failed write's, so that DOS's Retry that is made forgets them; no generic
   IOCTL's write comes here (rdcuvfwd.c refuses it first) */
int blk_dos_dropped(const u8 *pkt)
{
    struct winunit *u;
    struct blkdev *d;
    u16 cnt;
    u32 start;
    if ((pkt[2] != 0x08 && pkt[2] != 0x09) || pkt[1] >= cb->nunits) return 0;
    u = &cb->units[pkt[1]];
    d = unit_disk(u);
    if (!d || !(u->state & US_PRESENT) || (u->state & (US_CHANGED | US_WPROT | US_FOREIGN)) || d->wprot) return 0;
    cnt = *(const u16 *)(pkt + 0x12);
    start = *(const u16 *)(pkt + 0x14);
    if (start == 0xFFFF && pkt[0] >= 0x1E) start = *(const u32 *)(pkt + 0x1A);
    if (!cnt || start >= u->sectors || cnt > u->sectors - start) return 0;
    blk_lost_note(d, unit_lba(u) + start, unit_lba(u) + start + cnt, 1);
    return 1;
}

static void geom(struct winunit *u, u16 *heads, u16 *spt, u16 *cyl)
{
    u32 c;
    *heads = u->bpb[15] | (u->bpb[16] << 8);
    *spt = u->bpb[13] | (u->bpb[14] << 8);
    if (!*heads) *heads = 255;
    if (!*spt) *spt = 63;
    c = u->sectors / ((u32)*heads * *spt);
    if (c > 65535) c = 65535;
    *cyl = (u16)(c ? c : 1);
}

/* 1 where the volume's last sector, counted from the disk's start, is in no cylinder of 16 bits */
static int past_cylinders(const struct winunit *u, u32 spt, u32 heads)
{
    const u8 *b = u->bpb;
    u32 n = b[8] | ((u32)b[9] << 8);    /* the volume's own count: its partition may be longer */
    if (!n) n = b[21] | ((u32)b[22] << 8) | ((u32)b[23] << 16) | ((u32)b[24] << 24);
    if (!n || n > u->sectors) n = u->sectors;
    return rdcu_divq64(unit_lba(u) + n - 1, spt * heads) > 0xFFFF;
}

static int dos_ioctl(u8 *pkt, struct winunit *u)
{
    u8 cat = pkt[0x0D], fn = pkt[0x0E];
    u8 *p = plat_rm(*(u32 *)(pkt + 0x13));
    u16 heads, spt, cyl;
    if (cat != 0x08 && cat != 0x48) {
        setst(pkt, ST_ERR | ST_DONE | E_BADCMD);
        return 0;
    }
    geom(u, &heads, &spt, &cyl);
    switch (fn) {
    case 0x60:  /* get device parameters */
        p[1] = 5;                                   /* hard disk */
        *(u16 *)(p + 2) = (u->type == UT_FIXED) ? 1 : 2;   /* nonremovable / changeline */
        *(u16 *)(p + 4) = cyl;
        p[6] = 0;
        if (cat == 0x48) {
            memcpy(p + 7, ubpbx(u), 53);    /* FAT32 BPB (MS-DOS 7.10) */
        } else {
            memcpy(p + 7, u->bpb, 25);
            memset(p + 7 + 25, 0, 6);
        }
        setst(pkt, ST_DONE);
        return 0;
    case 0x40:  /* set device parameters */
    case 0x42:  /* format track */
    case 0x62:  /* verify track */
    case 0x46:  /* set media id */
    case 0x47:  /* set access flag */
        if (fn == 0x42 || fn == 0x62) p[0] = 0;
        setst(pkt, ST_DONE);
        return 0;
    case 0x67:  /* get access flag */
        p[1] = 1;
        setst(pkt, ST_DONE);
        return 0;
    case 0x66:  /* get media id */
        if (!(u->state & US_PRESENT)) {
            setst(pkt, ST_ERR | ST_DONE | E_NOTREADY);
            return 0;
        }
        *(u16 *)p = 0;
        *(u32 *)(p + 2) = u->serial;
        memcpy(p + 6, u->label, 11);
        {
            u32 tot = u->bpb[8] | (u->bpb[9] << 8);
            u32 spc = u->bpb[2] ? u->bpb[2] : 1;
            if (!tot) tot = *(u32 *)(u->bpb + 21);
            memcpy(p + 17, !(u->bpb[11] | u->bpb[12]) ? "FAT32   " : (tot / spc) < 4085 ? "FAT12   " : "FAT16   ", 8);
        }
        setst(pkt, ST_DONE);
        return 0;
    case 0x41:  /* write track */
    case 0x61:  /* read track */
    {
        struct blkdev *d = unit_disk(u);
        u16 head = *(u16 *)(p + 1), cy = *(u16 *)(p + 3), sec = *(u16 *)(p + 5), n = *(u16 *)(p + 7);
        u8 *buf = plat_rm(*(u32 *)(p + 9));
        u32 hidden = *(u32 *)(u->bpb + 17);
        u32 track = (u32)cy * heads + head, abs = track * spt + sec;
        int r;
        if (!d || !(u->state & US_PRESENT)) {
            /* as the other writes to an emptied slot: refused once, then dropped */
            if (fn == 0x41 && (u->state & US_CHANGED) && u->type == UT_SLOT && stale_write(u)) {
                setst(pkt, ST_DONE);
                return 0;
            }
            setst(pkt, ST_ERR | ST_DONE | E_NOTREADY);
            return 0;
        }
        /* Not WINUSB's: a track write is held to the rule of the other writes (record 0002,
           section 4.11): none reaches a changed medium before DOS has asked */
        if (fn == 0x41 && (u->state & US_CHANGED) && u->type == UT_SLOT) {
            setst(pkt, stale_write(u) ? ST_DONE : ST_ERR | ST_DONE | E_BADCHG);
            return 0;
        }
        if (u->state & US_FOREIGN) {
            setst(pkt, ST_ERR | ST_DONE | (fn == 0x41 ? E_WP : E_NOTFOUND));
            return 0;
        }
        /* Not WINUSB's: a CHS address past 32 bits is not found, never wrapped to a sector of
           the unit (design record 0063, section 2.3); and, on an NVMe disk (design record 0052) and
           in a volume that ends past what a 16-bit cylinder reaches, one before the volume's first
           sector is not found, read or written: there it is a cylinder cut to 16 bits */
        if (track > (0xFFFFFFFFUL - sec) / spt || ((d->kind == DK_NVME || past_cylinders(u, spt, heads)) && abs < hidden)) {
            setst(pkt, ST_ERR | ST_DONE | E_NOTFOUND);
            return 0;
        }
        abs = abs >= hidden ? abs - hidden : abs;
        if (abs > u->sectors || n > u->sectors - abs) {
            setst(pkt, ST_ERR | ST_DONE | E_NOTFOUND);
            return 0;
        }
        r = fn == 0x41 ? blk_write_abs(d, unit_lba(u) + abs, n, buf) : blk_read_abs(d, unit_lba(u) + abs, n, buf);
        setst(pkt, r ? io_error(r, fn == 0x41) : ST_DONE);
        return 0;
    }
    }
    setst(pkt, ST_ERR | ST_DONE | E_BADCMD);
    return 0;
}

/* Not WINUSB's (design record 0002, section 4.39): the generic IOCTLs dos_ioctl serves, for
   DOS's query. Category 48h (the FAT32 form) is asked of a drive only by a DOS that has it:
   an older one refuses its calls itself and answers the query with what the driver says. */
static int ioctl_served(u8 cat, u8 fn)
{
    static const u8 fns[] = { 0x40, 0x41, 0x42, 0x46, 0x47, 0x60, 0x61, 0x62, 0x66, 0x67 };
    u32 i;
    if (cat != 0x08 && (cat != 0x48 || !fat32_dos())) return 0;
    for (i = 0; i < sizeof(fns); i++)
        if (fns[i] == fn) return 1;
    return 0;
}

void (*blk_poll_hook)(void);

static int dos_request(u8 *pkt)
{
    u8 unit = pkt[RH_UNIT], cmd = pkt[RH_CMD];
    struct winunit *u;
    /* DOS asks: the wait after Windows is over, however it ended (a start of Windows that failed,
       a refused call: rdcuback.c is not asked there), so nothing is kept any more; before the
       poll below, which may attach a disk */
    kept_units = 0;
    if ((cmd == 0x01 || cmd == 0x02) && blk_poll_hook) blk_poll_hook();
    if (unit >= cb->nunits) {
        setst(pkt, ST_ERR | ST_DONE | E_UNIT);
        return 0;
    }
    u = &cb->units[unit];
    switch (cmd) {
    case 0x01:  /* media check */
        if (u->type == UT_FIXED) {
            pkt[0x0E] = 1;
        } else if (u->state & US_CHANGED) {
            /* record 0002, section 4.11: "changed" once for a disk that is there; a DOS that
               asks again without having built the BPB holds buffers of the disk before, and
               MS-DOS, told "changed" again, asks for that disk at every command: "don't know"
               lets it write them (dropped, dos_rw) and build the BPB at its next access */
            if ((u->state & (US_PRESENT | US_ASKED)) == (US_PRESENT | US_ASKED)) {
                pkt[0x0E] = 0;
            } else {
                pkt[0x0E] = 0xFF;
                *(u32 *)(pkt + 0x0F) = cb_farptr(u->label);
                if (u->state & US_PRESENT) u->state |= US_ASKED;
            }
        } else if (!(u->state & US_PRESENT)) {
            pkt[0x0E] = 0xFF;
            *(u32 *)(pkt + 0x0F) = cb_farptr(u->label);
        } else {
            pkt[0x0E] = 1;
        }
        setst(pkt, ST_DONE);
        return 0;
    case 0x02:  /* build BPB */
        if (!(u->state & US_PRESENT)) {
            setst(pkt, ST_ERR | ST_DONE | E_NOTREADY);
            return 0;
        }
        if (u->type == UT_SLOT) {
            struct blkdev *d = unit_disk(u);
            if (d) unit_mount(u, d, FS_NONE);
            u->state &= ~(US_CHANGED | US_DROPW | US_ASKED);
#ifndef RDCU_POLL_CLASSES
            lost_said &= (u16)~(1 << unit);
#endif
        }
        *(u32 *)(pkt + 0x12) = cb_farptr(ubpbx(u));
        setst(pkt, ST_DONE);
        return 0;
    case 0x04:
        return dos_rw(pkt, u, 0);
    case 0x08:
    case 0x09:
        return dos_rw(pkt, u, 1);
    case 0x0D:  /* open */
    case 0x0E:  /* close */
        setst(pkt, ST_DONE);
        return 0;
    case 0x0F:  /* removable media */
        setst(pkt, u->type == UT_FIXED ? (ST_DONE | ST_BUSY) : ST_DONE);
        return 0;
    case 0x13:
        return dos_ioctl(pkt, u);
    case 0x17:  /* get logical device */
        pkt[RH_UNIT] = 0;
        setst(pkt, ST_DONE);
        return 0;
    case 0x18:  /* set logical device */
        setst(pkt, ST_DONE);
        return 0;
    case 0x19:  /* ioctl query */
    {
        if (ioctl_served(pkt[0x0D], pkt[0x0E]))
            setst(pkt, ST_DONE);
        else
            setst(pkt, ST_ERR | ST_DONE | E_BADCMD);
        return 0;
    }
    }
    setst(pkt, ST_ERR | ST_DONE | E_BADCMD);
    return 0;
}

/* DOS's request, and after it the message owed for a dropped write: inside a request the
   screen is DOS's; where it shows no text, the next request says it */
int blk_dos_request(u8 *pkt)
{
    int r = dos_request(pkt);
#ifndef RDCU_POLL_CLASSES
    int k;
    for (k = 0; lost_owed >> k; k++)
        if (((lost_owed >> k) & 1) && plat_lost_say('A' + cb->firstdrive + k))
            lost_owed &= (u16)~(1 << k);
#endif
    return r;
}
