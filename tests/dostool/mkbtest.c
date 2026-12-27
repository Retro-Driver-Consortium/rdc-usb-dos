/* mkbtest.c - the host test of RDCUMKB.EXE's sector and order of writes (src/dostools/rdcumkbs.c;
   design record 0017, sections 9 and 10.7): the BPBs read and refused or taken, the sector
   merged over BPBs of DOS 3.0, DOS 3.31, DOS 4 (whole and short) and DOS 7, the primary
   partition found in a BIOS disk's sector 0, the refusals, and the runs of the maker and of
   its undo over a fake disk that records every call in order and fails where it is told.

   Written new in rdc-usb-dos; test code, not a driver of this project.

   Built for the build host (wcl386, or gcc) and run by both builds. With a path, the boot
   sector as built (RDCUBS.BIN) is also merged and checked as the maker carries it; without,
   a sector of the same shape stands in for it.

   Usage: mkbtest [RDCUBS.BIN]. Exit 0 when every check passes, 1 otherwise. */
#include <stdio.h>
#include <string.h>
#include "rdcumkbs.h"

static int checks, fails;

static void check(int cond, const char *what, int line)
{
    checks++;
    if (!cond) {
        fails++;
        printf("FAIL mkbtest.c:%d: %s\n", line, what);
    }
}
#define CHECK(c, w) check((c) != 0, (w), __LINE__)

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)(v & 0xFFFF));
    put16(p + 2, (unsigned)(v >> 16));
}

static unsigned long get32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* the BPB's kinds: DOS 3.0 to 3.2 (ends at the hidden sectors' low word, code after it),
   DOS 3.31 (32-bit hidden and count, code from 24h), DOS 4 with 29h, DOS 4's short form 28h,
   DOS 7's FAT32 */
enum { K30, K331, K4, K4S, K7 };

static unsigned char code[MKB_SEC];

static void bpb(unsigned char *s, int kind, unsigned spc, unsigned rsvd, unsigned nfats, unsigned roots,
                unsigned long total, unsigned spf, unsigned long hidden)
{
    unsigned i;
    for (i = 0; i < MKB_SEC; i++)
        s[i] = (unsigned char)(0xC0 + i % 31);      /* another system's boot code */
    s[0] = 0xEB;
    s[1] = 0x58;
    s[2] = 0x90;
    memcpy(s + 3, "MSDOS5.0", 8);
    put16(s + 0x0B, 512);
    s[0x0D] = (unsigned char)spc;
    put16(s + 0x0E, rsvd);
    s[0x10] = (unsigned char)nfats;
    put16(s + 0x11, roots);
    put16(s + 0x13, total < 65536UL ? (unsigned)total : 0);
    s[0x15] = 0xF8;
    put16(s + 0x16, spf);
    put16(s + 0x18, 63);
    put16(s + 0x1A, 255);
    put16(s + 0x1C, (unsigned)(hidden & 0xFFFF));
    if (kind != K30) {
        put16(s + 0x1E, (unsigned)(hidden >> 16));
        put32(s + 0x20, total < 65536UL ? 0 : total);
    }
    if (kind == K4 || kind == K4S) {
        s[0x24] = 0x80;
        s[0x25] = 0;
        s[0x26] = kind == K4 ? 0x29 : 0x28;
        put32(s + 0x27, 0x12345678UL);
        if (kind == K4) {
            memcpy(s + 0x2B, "MY LABEL   ", 11);
            memcpy(s + 0x36, "FAT12   ", 8);    /* wrong for a FAT16 disk: the maker writes it */
        }
    }
    if (kind == K7) {
        put16(s + 0x11, 0);
        put16(s + 0x16, 0);
        put32(s + 0x24, spf ? spf : 1000);
        s[0x42] = 0x29;
    }
    s[510] = 0x55;
    s[511] = 0xAA;
}

static void floppy144(unsigned char *s, int kind)
{
    bpb(s, kind, 1, 1, 2, 224, 2880, 9, 0);
    s[0x15] = 0xF0;
    s[0x18] = 18;
    s[0x19] = 0;
    s[0x1A] = 2;
    s[0x1B] = 0;
}

static void fat16part(unsigned char *s, int kind)
{
    bpb(s, kind, 4, 1, 2, 512, 100000UL, 98, 63);
}

static void make_code(void)
{
    unsigned i;
    for (i = 0; i < MKB_SEC; i++)
        code[i] = (unsigned char)(0x30 + i % 17);
    code[0] = 0xEB;
    code[1] = 0x3C;
    code[2] = 0x90;
    memcpy(code + 3, "RDCUBOOT", 8);
    memcpy(code + 0x1A0, "RDCUBOOTBIN", 11);
    code[510] = 0x55;
    code[511] = 0xAA;
}

/* ---- the BPB ---- */

static void test_fat(void)
{
    unsigned char s[MKB_SEC];
    unsigned long n;

    bpb(s, K4, 2, 1, 2, 112, 1440, 3, 0);
    CHECK(mkb_fat(s, &n) == 12 && n == 713, "720 KB, DOS 4: FAT12 of 713 clusters");
    floppy144(s, K4);
    CHECK(mkb_fat(s, &n) == 12 && n == 2847, "1.44 MB: FAT12 of 2,847 clusters");
    floppy144(s, K30);
    CHECK(mkb_fat(s, &n) == 12 && n == 2847, "1.44 MB with a BPB of DOS 3.0: the same");
    fat16part(s, K331);
    CHECK(mkb_total(s) == 100000UL && mkb_hidden(s) == 63, "DOS 3.31: the 32-bit count and hidden sectors");
    CHECK(mkb_fat(s, &n) == 16 && n == 24942, "a partition of 100,000 sectors: FAT16 of 24,942 clusters");
    fat16part(s, K4);
    CHECK(mkb_fat(s, NULL) == 16, "the same with DOS 4's BPB");
    bpb(s, K7, 8, 32, 2, 0, 4000000UL, 3900, 63);
    CHECK(mkb_fat(s, NULL) == -MKB_E_FAT32, "DOS 7's FAT32 BPB refused as FAT32");
    floppy144(s, K4);
    put16(s + 0x11, 0);
    CHECK(mkb_fat(s, NULL) == -MKB_E_FAT32, "no root directory entries: FAT32");
    floppy144(s, K4);
    put16(s + 0x0B, 1024);
    CHECK(mkb_fat(s, NULL) == -MKB_E_BPS, "1,024-byte sectors refused");
    floppy144(s, K4);
    put16(s + 0x0B, 2048);
    CHECK(mkb_fat(s, NULL) == -MKB_E_BPS, "2,048-byte sectors refused");
    floppy144(s, K4);
    s[511] = 0;
    CHECK(mkb_fat(s, NULL) == -MKB_E_SIG, "no boot signature refused");
    floppy144(s, K4);
    s[0x0D] = 0;
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "0 sectors a cluster refused");
    floppy144(s, K4);
    s[0x0D] = 3;
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "3 sectors a cluster refused");
    floppy144(s, K4);
    put16(s + 0x0E, 0);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "no reserved sector refused");
    floppy144(s, K4);
    s[0x10] = 0;
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "no FAT refused");
    floppy144(s, K4);
    put16(s + 0x16, 1);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "a FAT too small for its clusters refused");
    floppy144(s, K4);
    put16(s + 0x13, 30);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "a count that ends inside the root directory refused");
    floppy144(s, K4);
    put16(s + 0x13, 33);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "a count that ends at the data area: refused");
    bpb(s, K4, 4, 1, 2, 16, 7, 1, 0);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "three sectors of data and four a cluster: no cluster, refused");
    /* the root directory's count: a multiple of 16, at most 65,520 (the boot sector's 16 bits) */
    bpb(s, K4, 4, 1, 2, 65520U, 100000UL, 98, 63);
    CHECK(mkb_fat(s, NULL) == 16, "65,520 root directory entries: taken");
    bpb(s, K4, 4, 1, 2, 65535U, 100000UL, 98, 63);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "65,535 root directory entries: refused (the boot sector's sum wraps)");
    bpb(s, K4, 4, 1, 2, 65521U, 100000UL, 98, 63);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "65,521 root directory entries: refused");
    bpb(s, K4, 4, 1, 2, 100, 100000UL, 98, 63);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "100 root directory entries, not a multiple of 16: refused");
    /* the counts that tell the FATs apart: 1 + 2 FATs + 32 root sectors + n */
    bpb(s, K4, 1, 1, 2, 512, 4084UL + 1 + 24 + 32, 12, 0);
    CHECK(mkb_fat(s, &n) == 12 && n == 4084, "4,084 clusters: FAT12");
    bpb(s, K4, 1, 1, 2, 512, 4085UL + 1 + 32 + 32, 16, 0);
    CHECK(mkb_fat(s, &n) == 16 && n == 4085, "4,085 clusters: FAT16");
    bpb(s, K4, 1, 1, 2, 512, 4085UL + 1 + 24 + 32, 12, 0);
    CHECK(mkb_fat(s, NULL) == -MKB_E_LAYOUT, "4,085 clusters with a FAT12-sized FAT: refused");
    bpb(s, K4, 1, 1, 2, 512, 65524UL + 1 + 512 + 32, 256, 0);
    CHECK(mkb_fat(s, &n) == 16 && n == 65524, "65,524 clusters: FAT16");
    bpb(s, K4, 1, 1, 2, 512, 65525UL + 1 + 512 + 32, 256, 0);
    CHECK(mkb_fat(s, NULL) == -MKB_E_FAT32, "65,525 clusters: past FAT16, refused as FAT32");
}

/* ---- the sector merged ---- */

static void test_merge(const unsigned char *c, const char *which)
{
    unsigned char d[MKB_SEC], m[MKB_SEC];
    char what[160];
    int i, ok;

#define W(t) (sprintf(what, "%s: %s", which, t), what)
    /* DOS 4, whole: every byte of the BPB and its extended part kept, the type written */
    floppy144(d, K4);
    mkb_merge(m, d, c, 12, 1);
    CHECK(!memcmp(m, c, 3), W("the jump is the boot sector's"));
    CHECK(!memcmp(m + 3, d + 3, 0x36 - 3), W("DOS 4: the OEM name, the BPB, drive, serial and label kept"));
    CHECK(!memcmp(m + 0x36, "FAT12   ", 8), W("DOS 4: the type FAT12"));
    CHECK(!memcmp(m + MKB_CODE_AT, c + MKB_CODE_AT, MKB_SEC - MKB_CODE_AT), W("the boot code from 3Eh on, signature included"));
    CHECK(mkb_ours(m) && !mkb_ours(d), W("the merged sector is this package's, the disk's was not"));
    CHECK(mkb_fat(m, NULL) == 12, W("the merged sector's BPB reads as before"));
    /* the label corrected for FAT16 */
    fat16part(d, K4);
    mkb_merge(m, d, c, 16, 0);
    CHECK(!memcmp(m + 0x36, "FAT16   ", 8), W("a FAT16 disk labelled FAT12: FAT16 written"));
    CHECK(!memcmp(m + 0x1C, d + 0x1C, 0x36 - 0x1C), W("DOS 4 partition: hidden sectors, count, drive, serial, label kept"));
    /* DOS 4's short form: the serial kept, the label and type made */
    fat16part(d, K4S);
    mkb_merge(m, d, c, 16, 0);
    CHECK(m[0x26] == 0x29 && get32(m + 0x27) == 0x12345678UL && m[0x24] == 0x80, W("DOS 4 short form: 29h, the serial and drive kept"));
    CHECK(!memcmp(m + 0x2B, "NO NAME    ", 11) && !memcmp(m + 0x36, "FAT16   ", 8), W("DOS 4 short form: NO NAME, FAT16"));
    /* DOS 3.31: from 24h on code; its hidden sectors and 32-bit count kept */
    fat16part(d, K331);
    mkb_merge(m, d, c, 16, 0);
    CHECK(!memcmp(m + 3, d + 3, 0x24 - 3), W("DOS 3.31 partition: the BPB to 23h kept"));
    CHECK(m[0x24] == 0x80 && m[0x25] == 0 && m[0x26] == 0x29 && get32(m + 0x27) == 0, W("DOS 3.31 partition: drive 80h, 29h, serial 0"));
    CHECK(!memcmp(m + 0x2B, "NO NAME    ", 11) && !memcmp(m + 0x36, "FAT16   ", 8), W("DOS 3.31 partition: NO NAME, FAT16"));
    CHECK(mkb_total(m) == 100000UL && mkb_hidden(m) == 63, W("DOS 3.31 partition: count and hidden sectors as read"));
    /* DOS 3.0: code from 1Eh on; a floppy's hidden sectors and a 16-bit count's 32-bit field made 0 (B20) */
    floppy144(d, K30);
    CHECK(get32(d + 0x1C) != 0 && get32(d + 0x20) != 0, W("DOS 3.0 floppy: code where DOS 4 has hidden sectors and count"));
    mkb_merge(m, d, c, 12, 1);
    CHECK(get32(m + 0x1C) == 0 && get32(m + 0x20) == 0, W("DOS 3.0 floppy: hidden sectors and 32-bit count made 0 (B20)"));
    CHECK(m[0x24] == 0x00 && m[0x26] == 0x29 && !memcmp(m + 0x2B, "NO NAME    ", 11), W("DOS 3.0 floppy: drive 00h, 29h, NO NAME"));
    CHECK(!memcmp(m + 3, d + 3, 0x1E - 3), W("DOS 3.0 floppy: the BPB to 1Dh kept"));
    CHECK(mkb_fat(m, NULL) == 12 && mkb_total(m) == 2880, W("DOS 3.0 floppy: the same file system after"));
    /* a DOS 3.0 BPB of a partition: the high word is not touched */
    bpb(d, K30, 4, 1, 2, 512, 60000UL, 60, 63);
    mkb_merge(m, d, c, 16, 0);
    CHECK(!memcmp(m + 0x1E, d + 0x1E, 2) && get32(m + 0x20) == 0, W("DOS 3.0 partition: hidden high word as found, 32-bit count 0"));
    /* the merge is idempotent: a second run over its own sector gives it again */
    floppy144(d, K30);
    mkb_merge(m, d, c, 12, 1);
    memcpy(d, m, MKB_SEC);
    mkb_merge(m, d, c, 12, 1);
    CHECK(!memcmp(m, d, MKB_SEC), W("a second merge over the merged sector changes nothing"));
    /* every byte from 3 to 35h kept for DOS 4, every byte from 3Eh the code's */
    floppy144(d, K4);
    mkb_merge(m, d, c, 12, 1);
    ok = 1;
    for (i = 0; i < MKB_SEC; i++) {
        int want = i < 3 || i >= MKB_CODE_AT ? c[i] : i >= 0x36 ? (unsigned char)"FAT12   "[i - 0x36] : d[i];
        if (m[i] != want)
            ok = 0;
    }
    CHECK(ok, W("DOS 4 floppy: byte by byte"));
#undef W
}

static void test_ours(void)
{
    unsigned char s[MKB_SEC];
    memcpy(s, code, MKB_SEC);
    CHECK(mkb_ours(s), "the boot sector is this package's");
    s[1] = 0x58;
    CHECK(!mkb_ours(s), "another jump: not this package's");
    memcpy(s, code, MKB_SEC);
    s[0x1A0] = 'X';
    CHECK(!mkb_ours(s), "no RDCUBOOTBIN in the code: not this package's");
    memcpy(s, code, MKB_SEC);
    memset(s + 0x1A0, 0, 11);
    memcpy(s + 0x20, "RDCUBOOTBIN", 11);
    CHECK(!mkb_ours(s), "the name in the BPB's place does not count");
    memcpy(s, code, MKB_SEC);
    memset(s + 0x1A0, 0, 11);
    memcpy(s + 510 - 11, "RDCUBOOTBIN", 11);
    CHECK(mkb_ours(s), "the name just before the signature counts");
}

/* ---- the partition table ---- */

static void entry(unsigned char *mbr, int i, int status, int type, unsigned long lba, unsigned long len)
{
    unsigned char *e = mbr + 0x1BE + 16 * i;
    e[0] = (unsigned char)status;
    e[4] = (unsigned char)type;
    put32(e + 8, lba);
    put32(e + 12, len);
}

static void test_mbr(void)
{
    unsigned char m[MKB_SEC];
    int t = 0;
    memset(m, 0, MKB_SEC);
    m[510] = 0x55;
    m[511] = 0xAA;
    entry(m, 0, 0x80, 0x06, 63, 100000UL);
    entry(m, 1, 0x00, 0x05, 100063UL, 50000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 1 && t == 0x06, "a primary FAT16 entry at 63 found");
    CHECK(mkb_mbr_find(m, 63, 99999UL, &t) == 1, "a file system shorter than its partition found");
    CHECK(mkb_mbr_find(m, 63, 100001UL, &t) == 0, "a file system longer than its partition: not");
    CHECK(mkb_mbr_find(m, 64, 100000UL, &t) == 0, "another start: not");
    CHECK(mkb_mbr_find(m, 100063UL, 100UL, &t) == 0, "the extended partition's start: not");
    entry(m, 0, 0x80, 0x0B, 63, 100000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 0, "a FAT32 entry: not");
    entry(m, 0, 0x80, 0x07, 63, 100000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 0, "an NTFS entry: not");
    entry(m, 0, 0x00, 0x01, 63, 100000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 1 && t == 0x01, "a FAT12 entry, not active: found");
    entry(m, 0, 0x00, 0x04, 63, 100000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 1 && t == 0x04, "a FAT16 entry below 32 MB: found");
    entry(m, 0, 0x00, 0x0E, 63, 100000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 1 && t == 0x0E, "a FAT16 LBA entry: found");
    entry(m, 2, 0x00, 0x06, 63, 100000UL);
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 2, "two entries at one start: both counted");
    entry(m, 2, 0x00, 0x00, 0, 0);
    m[0x1BE + 16 * 3] = 0x12;
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 0, "a status byte neither 00h nor 80h: no partition table");
    m[0x1BE + 16 * 3] = 0;
    m[511] = 0;
    CHECK(mkb_mbr_find(m, 63, 100000UL, &t) == 0, "no signature: no partition table");
    m[511] = 0xAA;
    entry(m, 0, 0x00, 0x06, 0, 100000UL);
    CHECK(mkb_mbr_find(m, 0, 100000UL, &t) == 0, "an entry at sector 0: not");
    CHECK(mkb_fat_type(0x01) && mkb_fat_type(0x04) && mkb_fat_type(0x06) && mkb_fat_type(0x0E), "the four FAT12 and FAT16 types");
    CHECK(!mkb_fat_type(0x0B) && !mkb_fat_type(0x0C) && !mkb_fat_type(0x05) && !mkb_fat_type(0x16), "FAT32, extended and hidden types not");
}

/* ---- the refusals ---- */

static void test_check(void)
{
    struct mkb_drive d;
    unsigned char s[MKB_SEC];
    int f = 0;

    memset(&d, 0, sizeof(d));
    d.floppy = 1;
    floppy144(s, K4);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_OK && f == 12, "a 1.44 MB floppy taken");
    d.boot = 1;
    CHECK(mkb_check(&d, s, 0, &f) == MKB_OK, "a floppy DOS started from taken (it is saved first)");
    d.boot = 0;
    d.remote = 1;
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_REMOTE, "a remote or SUBST drive refused");
    d.remote = 0;
    d.served = 1;
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_SERVED, "a drive of the driver refused");
    d.served = 0;
    bpb(s, K4, 2, 1, 2, 112, 720, 2, 0);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_SMALL, "a 360 KB floppy refused");
    bpb(s, K4, 2, 1, 2, 112, 1440, 3, 0);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_OK, "a 720 KB floppy taken");
    bpb(s, K4, 1, 1, 2, 224, 5760, 32, 0);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_FLOPPYFS, "a floppy of FAT16 refused");
    floppy144(s, K4);
    put32(s + 0x1C, 1);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_HIDDEN, "a floppy with hidden sectors refused");
    floppy144(s, K30);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_OK, "a DOS 3.0 floppy taken: only the low word is its hidden sectors");
    put16(s + 0x1C, 1);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_HIDDEN, "a DOS 3.0 floppy with hidden sectors refused");
    floppy144(s, K4);
    put16(s + 0x0B, 1024);
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_BPS, "a floppy of 1,024-byte sectors refused");

    memset(&d, 0, sizeof(d));
    d.letter = 3;
    fat16part(s, K4);
    CHECK(mkb_check(&d, s, 1, &f) == MKB_OK && f == 16, "a primary FAT16 partition taken");
    CHECK(mkb_check(&d, s, 0, &f) == MKB_E_PRIMARY, "no primary entry: refused (a logical drive)");
    CHECK(mkb_check(&d, s, 2, &f) == MKB_E_AMBIG, "two primary entries: refused");
    d.boot = 1;
    CHECK(mkb_check(&d, s, 1, &f) == MKB_E_BOOT, "the drive DOS started from refused");
    d.boot = 0;
    bpb(s, K7, 8, 32, 2, 0, 4000000UL, 3900, 63);
    CHECK(mkb_check(&d, s, 1, &f) == MKB_E_FAT32, "a FAT32 partition refused");
    fat16part(s, K331);
    CHECK(mkb_check(&d, s, 1, &f) == MKB_OK, "a DOS 3.31 partition taken");
}

/* ---- the runs, over a fake disk ---- */

struct fake {
    unsigned char sec[MKB_SEC];     /* the drive's boot sector */
    unsigned char sav[MKB_SEC];     /* RDCUBOOT.SAV */
    int sav_state;                  /* 0 there, 1 none, -1 unreadable */
    int root[3];                    /* RDCUBOOT.BIN, RDCUCORE.BIN, RDCUBOOT.CFG in the root */
    int have[3];                    /* beside the program */
    int np, ptype;
    int fail_read, fail_write, flip_write, fail_save, fail_copy, fail_cmp, fail_remove, cfg_differs;
    int answer;
    char log[400];                  /* each call's letter, in order */
    int nsay;
    char said[2000];
};

static int fidx(const char *n)
{
    return !strcmp(n, MKB_LOADER) ? 0 : !strcmp(n, MKB_CORE) ? 1 : !strcmp(n, MKB_CFG) ? 2 : 3;
}

static void lg(struct fake *f, const char *s)
{
    if (strlen(f->log) + strlen(s) + 2 < sizeof(f->log)) {
        strcat(f->log, s);
        strcat(f->log, " ");
    }
}

static int f_read(void *c, unsigned char *s)
{
    struct fake *f = c;
    lg(f, "R");
    if (f->fail_read && --f->fail_read == 0)
        return -1;
    memcpy(s, f->sec, MKB_SEC);
    return 0;
}

static int f_write(void *c, const unsigned char *s)
{
    struct fake *f = c;
    lg(f, "W");
    if (f->fail_write)
        return -1;
    memcpy(f->sec, s, MKB_SEC);
    if (f->flip_write)
        f->sec[200] ^= 1;
    return 0;
}

static int f_primary(void *c, const unsigned char *s, int *type)
{
    struct fake *f = c;
    (void)s;
    lg(f, "P");
    *type = f->ptype;
    return f->np;
}

static int f_have(void *c, const char *n)
{
    struct fake *f = c;
    static char t[8];
    sprintf(t, "H%d", fidx(n));
    lg(f, t);
    return f->have[fidx(n)];
}

static int f_copy(void *c, const char *n)
{
    struct fake *f = c;
    static char t[8];
    sprintf(t, "C%d", fidx(n));
    lg(f, t);
    if (f->fail_copy == fidx(n) + 1)
        return -1;
    f->root[fidx(n)] = 1;
    return 0;
}

static int f_compare(void *c, const char *n)
{
    struct fake *f = c;
    static char t[8];
    int i = fidx(n);
    sprintf(t, "K%d", i);
    lg(f, t);
    if (f->fail_cmp == i + 1)
        return 1;
    if (!f->root[i] || !f->have[i])
        return -1;
    return i == 2 && f->cfg_differs ? 1 : 0;
}

static int f_saved(void *c, unsigned char *s)
{
    struct fake *f = c;
    lg(f, "S");
    if (f->sav_state == 0)
        memcpy(s, f->sav, MKB_SEC);
    return f->sav_state;
}

static int f_save(void *c, const unsigned char *s)
{
    struct fake *f = c;
    lg(f, "V");
    if (f->fail_save)
        return -1;
    memcpy(f->sav, s, MKB_SEC);
    f->sav_state = 0;
    return 0;
}

static int f_remove(void *c, const char *n)
{
    struct fake *f = c;
    static char t[8];
    int i = fidx(n);
    sprintf(t, "D%d", i);
    lg(f, t);
    if (f->fail_remove == i + 1)
        return -1;
    if (i == 3) {
        if (f->sav_state == 1)
            return 1;
        f->sav_state = 1;
        return 0;
    }
    if (!f->root[i])
        return 1;
    f->root[i] = 0;
    return 0;
}

static int f_ask(void *c)
{
    struct fake *f = c;
    lg(f, "A");
    return f->answer;
}

static void f_say(void *c, const char *line, const char *arg)
{
    struct fake *f = c;
    char t[300];
    if (arg)
        sprintf(t, line, arg);
    else
        strcpy(t, line);
    f->nsay++;
    if (strlen(f->said) + strlen(t) + 2 < sizeof(f->said)) {
        strcat(f->said, t);
        strcat(f->said, "|");
    }
}

static const struct mkb_ops fops = {
    f_read, f_write, f_primary, f_have, f_copy, f_compare, f_saved, f_save, f_remove, f_ask, f_say
};

static void fresh(struct fake *f, struct mkb_drive *d, int floppy)
{
    memset(f, 0, sizeof(*f));
    memset(d, 0, sizeof(*d));
    if (floppy)
        floppy144(f->sec, K4);
    else
        fat16part(f->sec, K4);
    f->sav_state = 1;
    f->have[0] = f->have[1] = 1;
    f->answer = 1;
    d->floppy = floppy;
    d->letter = floppy ? 0 : 3;
    f->np = 1;
    f->ptype = 6;
}

#define SAID(f, s) (strstr((f)->said, (s)) != NULL)

static void test_make(void)
{
    struct fake f;
    struct mkb_drive d;
    unsigned char orig[MKB_SEC], want[MKB_SEC];
    int r;

    /* a fresh floppy: everything said, asked, then the files, the save, the write */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    mkb_merge(want, orig, code, 12, 1);
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_OK, "a floppy made");
    CHECK(!strcmp(f.log, "R H0 H1 H2 S A C0 K0 C1 K1 V W R "), "the order: read, files there, saved, ask, copy and compare each, save, write, read back");
    CHECK(!memcmp(f.sec, want, MKB_SEC), "the sector written is the merge");
    CHECK(f.sav_state == 0 && !memcmp(f.sav, orig, MKB_SEC), "RDCUBOOT.SAV holds the sector before");
    CHECK(SAID(&f, "A:, a floppy of FAT12") && SAID(&f, "RDCUBOOT.BIN copied") && SAID(&f, "saved as RDCUBOOT.SAV|"), "the plan said");
    CHECK(SAID(&f, "Done. Start the computer from A:"), "the floppy's last line");
    CHECK(!strstr(f.log, "P"), "no partition looked for for a floppy");
    /* with RDCUBOOT.CFG beside the program */
    fresh(&f, &d, 1);
    f.have[2] = 1;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_OK && !strcmp(f.log, "R H0 H1 H2 S A C0 K0 C1 K1 C2 K2 V W R "), "RDCUBOOT.CFG copied and compared before the save");
    /* /Y: no question */
    fresh(&f, &d, 1);
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_OK && !strstr(f.log, "A"), "/Y: not asked");
    /* the answer no: nothing written */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    f.answer = 0;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_NO && !strcmp(f.log, "R H0 H1 H2 S A "), "no: nothing after the question");
    CHECK(!memcmp(f.sec, orig, MKB_SEC) && f.sav_state == 1 && SAID(&f, "Nothing changed."), "no: the sector and the files as they were");
    /* a copy that fails: no save, no write */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    f.fail_copy = 2;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_E_COPY && !strcmp(f.log, "R H0 H1 H2 S C0 K0 C1 "), "RDCUCORE.BIN not copied: stopped there");
    CHECK(!memcmp(f.sec, orig, MKB_SEC) && f.sav_state == 1, "a failed copy leaves the sector and writes no RDCUBOOT.SAV");
    /* a compare that fails */
    fresh(&f, &d, 1);
    f.fail_cmp = 1;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_E_COPY && !strcmp(f.log, "R H0 H1 H2 S C0 K0 "), "RDCUBOOT.BIN not the same once copied: stopped");
    /* the save fails */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    f.fail_save = 1;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_E_SAVE && !strstr(f.log, "W") && !memcmp(f.sec, orig, MKB_SEC), "RDCUBOOT.SAV not written: the sector not written");
    /* the write fails, or reads back otherwise */
    fresh(&f, &d, 1);
    f.fail_write = 1;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_E_WRITE && SAID(&f, "RDCUBOOT.SAV holds the one before"), "the write fails: said, RDCUBOOT.SAV named");
    fresh(&f, &d, 1);
    f.flip_write = 1;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_E_WRITE && !strcmp(f.log, "R H0 H1 H2 S C0 K0 C1 K1 V W R "), "the sector read back otherwise: a failure");
    fresh(&f, &d, 1);
    f.fail_read = 2;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_E_WRITE, "the read back fails: a failure");
    /* the read fails at once */
    fresh(&f, &d, 1);
    f.fail_read = 1;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_READ && !strcmp(f.log, "R "), "the sector not read: nothing else");
    /* a second run: the sector is ours, RDCUBOOT.SAV kept as the first run left it */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    r = mkb_make(&fops, &f, &d, code, 1);
    f.log[0] = 0;
    f.said[0] = 0;
    code[100] ^= 0xFF;          /* a later package's boot code */
    r = mkb_make(&fops, &f, &d, code, 0);
    mkb_merge(want, orig, code, 12, 1);
    code[100] ^= 0xFF;
    CHECK(r == MKB_OK && !strcmp(f.log, "R H0 H1 H2 S A C0 K0 C1 K1 W R "), "a second run: no save");
    CHECK(!memcmp(f.sav, orig, MKB_SEC), "a second run: RDCUBOOT.SAV still the first sector");
    CHECK(!memcmp(f.sec, want, MKB_SEC), "a second run: the later boot code around the same BPB");
    CHECK(SAID(&f, "RDCUBOOT.SAV kept"), "a second run: said that it is kept");
    /* ours without RDCUBOOT.SAV */
    fresh(&f, &d, 1);
    mkb_merge(want, f.sec, code, 12, 1);
    memcpy(f.sec, want, MKB_SEC);
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_OK && !strstr(f.log, "V") && SAID(&f, "cannot be undone"), "ours, no RDCUBOOT.SAV: written, said it cannot be undone");
    /* ours with an unreadable RDCUBOOT.SAV */
    fresh(&f, &d, 1);
    mkb_merge(want, f.sec, code, 12, 1);
    memcpy(f.sec, want, MKB_SEC);
    f.sav_state = -1;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_BADSAVE && !strstr(f.log, "A"), "ours, RDCUBOOT.SAV unreadable: refused before the question");
    /* not ours with an old RDCUBOOT.SAV: replaced */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    f.sav_state = 0;
    memset(f.sav, 0x11, MKB_SEC);
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_OK && !memcmp(f.sav, orig, MKB_SEC) && SAID(&f, "in place of the one there"), "a sector not ours: saved over an old RDCUBOOT.SAV, said");
    /* the files not beside the program */
    fresh(&f, &d, 1);
    f.have[0] = 0;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_FILE && !strcmp(f.log, "R H0 "), "RDCUBOOT.BIN missing: refused before anything");
    fresh(&f, &d, 1);
    f.have[1] = 0;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_FILE && !strstr(f.log, "A"), "RDCUCORE.BIN missing: refused");
    /* run from that root: compared, not copied */
    fresh(&f, &d, 1);
    d.samedir = 1;
    f.root[0] = f.root[1] = 1;
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_OK && !strcmp(f.log, "R H0 H1 H2 S K0 K1 V W R "), "run from the root: no copy");
    /* a partition: found once, its line */
    fresh(&f, &d, 0);
    memcpy(orig, f.sec, MKB_SEC);
    mkb_merge(want, orig, code, 16, 0);
    r = mkb_make(&fops, &f, &d, code, 1);
    CHECK(r == MKB_OK && !strcmp(f.log, "R P H0 H1 H2 S C0 K0 C1 K1 V W R "), "a partition: looked for, then as a floppy");
    CHECK(!memcmp(f.sec, want, MKB_SEC) && !memcmp(f.sec + 0x36, "FAT16   ", 8), "a partition: FAT16 written");
    CHECK(SAID(&f, "D:, a primary partition of FAT16") && SAID(&f, "make it active with FDISK"), "a partition: its lines");
    fresh(&f, &d, 0);
    f.np = 0;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_PRIMARY && !strcmp(f.log, "R P "), "no primary entry: refused before anything else");
    CHECK(SAID(&f, "D: is not a primary FAT12 or FAT16 partition"), "no primary entry: said");
    fresh(&f, &d, 0);
    f.np = 2;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_AMBIG, "two primary entries: refused");
    fresh(&f, &d, 0);
    d.boot = 1;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_BOOT && !strcmp(f.log, "R "), "DOS's drive: refused, no partition looked for");
    fresh(&f, &d, 0);
    d.served = 1;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_SERVED && !strcmp(f.log, "R "), "the driver's drive: refused");
    fresh(&f, &d, 0);
    bpb(f.sec, K7, 8, 32, 2, 0, 4000000UL, 3900, 63);
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_FAT32 && !strcmp(f.log, "R ") && SAID(&f, "FAT32"), "FAT32: refused, no partition looked for");
    fresh(&f, &d, 0);
    d.remote = 1;
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_REMOTE && f.log[0] == 0, "a remote drive: not even read");
    fresh(&f, &d, 1);
    bpb(f.sec, K4, 2, 1, 2, 112, 720, 2, 0);
    r = mkb_make(&fops, &f, &d, code, 0);
    CHECK(r == MKB_E_SMALL && SAID(&f, "A: is smaller than 720 KB"), "a 360 KB floppy: refused, said");
}

static void test_undo(void)
{
    struct fake f;
    struct mkb_drive d;
    unsigned char orig[MKB_SEC], made[MKB_SEC];
    int r;

    /* made, then undone: the sector back, the files and RDCUBOOT.SAV deleted, that last */
    fresh(&f, &d, 1);
    memcpy(orig, f.sec, MKB_SEC);
    mkb_make(&fops, &f, &d, code, 1);
    memcpy(made, f.sec, MKB_SEC);
    f.log[0] = 0;
    f.said[0] = 0;
    r = mkb_undo(&fops, &f, &d, 0);
    CHECK(r == MKB_OK, "undone");
    CHECK(!strcmp(f.log, "R S K2 A W R D0 D1 D3 "), "the undo's order: read, saved, ask, write, read back, files, RDCUBOOT.SAV last");
    CHECK(!memcmp(f.sec, orig, MKB_SEC), "the sector before is back");
    CHECK(!f.root[0] && !f.root[1] && f.sav_state == 1, "the files and RDCUBOOT.SAV deleted");
    CHECK(SAID(&f, "A: has its own boot sector again."), "said");
    /* RDCUBOOT.CFG the package's: deleted; not the package's: kept */
    fresh(&f, &d, 1);
    f.have[2] = 1;
    mkb_make(&fops, &f, &d, code, 1);
    f.log[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !strcmp(f.log, "R S K2 W R D0 D1 D2 D3 ") && !f.root[2], "RDCUBOOT.CFG as copied: deleted");
    fresh(&f, &d, 1);
    f.have[2] = 1;
    mkb_make(&fops, &f, &d, code, 1);
    f.cfg_differs = 1;
    f.log[0] = 0;
    f.said[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !strcmp(f.log, "R S K2 W R D0 D1 D3 ") && f.root[2] && SAID(&f, "RDCUBOOT.CFG kept"), "RDCUBOOT.CFG changed since: kept, said");
    /* the answer no */
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    memcpy(made, f.sec, MKB_SEC);
    f.answer = 0;
    f.log[0] = 0;
    r = mkb_undo(&fops, &f, &d, 0);
    CHECK(r == MKB_E_NO && !strcmp(f.log, "R S K2 A ") && !memcmp(f.sec, made, MKB_SEC) && f.sav_state == 0, "no: nothing changed");
    /* not ours */
    fresh(&f, &d, 1);
    f.sav_state = 0;
    memcpy(f.sav, f.sec, MKB_SEC);
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_NOTOURS && !strcmp(f.log, "R ") && SAID(&f, "is not RDCUBOOT's"), "a sector not ours: refused");
    /* no RDCUBOOT.SAV, an unreadable one, one of another file system, one that is ours */
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    f.sav_state = 1;
    f.log[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_NOSAVE && !strcmp(f.log, "R S "), "no RDCUBOOT.SAV: refused");
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    f.sav_state = -1;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_BADSAVE, "an unreadable RDCUBOOT.SAV: refused");
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    f.sav[0x0D] = 2;
    memcpy(made, f.sec, MKB_SEC);
    f.log[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_BADSAVE && !strcmp(f.log, "R S ") && !memcmp(f.sec, made, MKB_SEC), "RDCUBOOT.SAV of another file system: refused");
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    memcpy(f.sav, f.sec, MKB_SEC);
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_BADSAVE, "RDCUBOOT.SAV that is itself ours: refused");
    /* a saved partition sector of another 32-bit count, of another hidden sectors' high word,
       or with no signature: refused, nothing written or deleted */
    {
        static const struct { int at; unsigned char v; const char *what; } bad[] = {
            { 0x21, 0x77, "RDCUBOOT.SAV of another 32-bit sector count: refused, nothing written or deleted" },
            { 0x1F, 0x01, "RDCUBOOT.SAV of another hidden sectors' high word: refused, nothing written or deleted" },
            { 511, 0x00, "RDCUBOOT.SAV with no signature: refused, nothing written or deleted" }
        };
        int k;
        for (k = 0; k < 3; k++) {
            fresh(&f, &d, 0);
            bpb(f.sec, K4, 4, 1, 2, 512, 100000UL, 98, 63);
            mkb_make(&fops, &f, &d, code, 1);
            memcpy(made, f.sec, MKB_SEC);
            f.sav[bad[k].at] = bad[k].v;
            f.log[0] = 0;
            r = mkb_undo(&fops, &f, &d, 1);
            CHECK(r == MKB_E_BADSAVE && !strcmp(f.log, "R S ") && !memcmp(f.sec, made, MKB_SEC) && f.sav_state == 0
                  && f.root[0] && f.root[1], bad[k].what);
        }
    }
    /* a label changed since the sector was made: put back all the same */
    fresh(&f, &d, 0);
    memcpy(orig, f.sec, MKB_SEC);
    mkb_make(&fops, &f, &d, code, 1);
    f.sec[0x2B] = 'X';
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !memcmp(f.sec, orig, MKB_SEC), "a label changed since the sector was made: put back");
    /* a DOS 3.0 floppy's saved sector, whose 1Eh to 23h differ from the sector made (B20): taken */
    fresh(&f, &d, 1);
    floppy144(f.sec, K30);
    mkb_make(&fops, &f, &d, code, 1);
    CHECK(memcmp(f.sav + 0x1E, f.sec + 0x1E, 6) != 0 && mkb_undo(&fops, &f, &d, 1) == MKB_OK,
          "a DOS 3.0 floppy's saved sector, B20's bytes not the sector's: put back");
    /* the write fails: RDCUBOOT.SAV and the files kept */
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    f.fail_write = 1;
    f.log[0] = 0;
    f.said[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_WRITE && !strstr(f.log, "D") && f.sav_state == 0 && SAID(&f, "RDCUBOOT.SAV is kept"), "the write fails: nothing deleted");
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    f.flip_write = 1;
    f.log[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_WRITE && !strstr(f.log, "D"), "read back otherwise: nothing deleted");
    /* a delete fails: said, and the rest go on */
    fresh(&f, &d, 1);
    mkb_make(&fops, &f, &d, code, 1);
    f.fail_remove = 1;
    f.log[0] = 0;
    f.said[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !strcmp(f.log, "R S K2 W R D0 D1 D3 ") && SAID(&f, "Cannot delete RDCUBOOT.BIN"), "a delete fails: said, the rest deleted");
    /* run from that root: the files kept */
    fresh(&f, &d, 1);
    d.samedir = 1;
    f.root[0] = f.root[1] = 1;
    mkb_make(&fops, &f, &d, code, 1);
    f.log[0] = 0;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !strcmp(f.log, "R S W R D3 ") && f.root[0] && f.root[1], "run from the root: only RDCUBOOT.SAV deleted");
    /* a drive of the driver, a remote drive, a sector unread */
    fresh(&f, &d, 0);
    d.served = 1;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_SERVED && f.log[0] == 0, "the driver's drive: refused unread");
    fresh(&f, &d, 0);
    d.remote = 1;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_REMOTE && f.log[0] == 0, "a remote drive: refused unread");
    fresh(&f, &d, 1);
    f.fail_read = 1;
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_E_READ, "the sector unread: refused");
    /* a partition made and undone */
    fresh(&f, &d, 0);
    memcpy(orig, f.sec, MKB_SEC);
    mkb_make(&fops, &f, &d, code, 1);
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !memcmp(f.sec, orig, MKB_SEC), "a partition made and undone");
    /* a DOS 3.0 floppy made and undone: its own code bytes back */
    fresh(&f, &d, 1);
    floppy144(f.sec, K30);
    memcpy(orig, f.sec, MKB_SEC);
    mkb_make(&fops, &f, &d, code, 1);
    CHECK(get32(f.sec + 0x1C) == 0, "a DOS 3.0 floppy made: hidden sectors 0");
    r = mkb_undo(&fops, &f, &d, 1);
    CHECK(r == MKB_OK && !memcmp(f.sec, orig, MKB_SEC), "a DOS 3.0 floppy undone: every byte as before");
}

int main(int argc, char **argv)
{
    make_code();
    test_fat();
    test_merge(code, "a stand-in sector");
    test_ours();
    test_mbr();
    test_check();
    test_make();
    test_undo();
    if (argc > 1) {
        static unsigned char built[MKB_SEC + 1];
        FILE *f = fopen(argv[1], "rb");
        size_t n = f ? fread(built, 1, sizeof(built), f) : 0;
        if (f)
            fclose(f);
        CHECK(n == MKB_SEC, "RDCUBS.BIN is 512 bytes");
        if (n == MKB_SEC) {
            CHECK(mkb_ours(built), "RDCUBS.BIN as built is this package's by mkb_ours");
            CHECK(built[510] == 0x55 && built[511] == 0xAA, "RDCUBS.BIN ends in 55h AAh");
            test_merge(built, "RDCUBS.BIN");
            memcpy(code, built, MKB_SEC);
            test_make();
            test_undo();
        }
    }
    printf("mkbtest: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
