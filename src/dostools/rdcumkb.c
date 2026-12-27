/*
 * rdcumkb.c - RDCUMKB.EXE, the program that makes a FAT12 floppy, or a primary FAT12 or FAT16
 * partition of a BIOS hard disk, start RDCUBOOT.BIN, the loader that starts DOS from a USB disk
 * the BIOS cannot start, and with /U undoes it (design record 0017, sections 9 and 10.7; roadmap
 * task 15.5). A 16-bit real-mode DOS program, large model. Its sector and order of writes are
 * rdcumkbs.c's; this file is DOS's side: the drive's facts, INT 25h and 26h, the BIOS disks'
 * sector 0 through INT 13h, the files, the question. The boot sector, RDCUBS.BIN as built from
 * src/boot/rdcubs.asm, is carried inside the program (rdcubsec.h, written by the build).
 *
 * Written new in rdc-usb-dos.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include "rdcumkbs.h"
#include "rdcubsec.h"
#include "rdcucall.h"

#define PMAX 80

static char own[PMAX];                  /* the program's folder, with its last backslash */
static int drive;                       /* 0 for A: */
static int nbios;                       /* the BIOS's hard disks, 40:75h */
static int npri = -1;                   /* the primary entries found for the drive, -1 not looked for */
static int pri_type;
static int pri_disk;                    /* the BIOS disk of the last, 80h on */
static unsigned char buf1[8192], buf2[8192];

/* ---- the drive's boot sector: INT 25h and 26h, the large form of DOS 4 and later first */

#pragma pack(push, 1)
struct absio {
    unsigned long sector;
    unsigned short count;
    void __far *buf;
};
struct eddpkt {
    unsigned char size, rsv;
    unsigned short count;
    void __far *buf;
    unsigned long lba, lba_hi;
};
#pragma pack(pop)

/* INT 25h (read) or 26h (write) with AL the drive, CX the count or FFFFh, DX the sector and
   DS:BX the buffer or packet; nonzero on error. Both leave the flags on the stack, and may
   change every register but the segment registers. */
extern unsigned abs25(unsigned char d, unsigned cx, unsigned dx, unsigned seg, unsigned off);
#pragma aux abs25 = \
    "push ds" \
    "push bp" \
    "push si" \
    "push di" \
    "mov ds, si" \
    "int 25h" \
    "pop bx" \
    "sbb ax, ax" \
    "pop di" \
    "pop si" \
    "pop bp" \
    "pop ds" \
    parm [al] [cx] [dx] [si] [bx] \
    value [ax] \
    modify [ax bx cx dx si di es];
extern unsigned abs26(unsigned char d, unsigned cx, unsigned dx, unsigned seg, unsigned off);
#pragma aux abs26 = \
    "push ds" \
    "push bp" \
    "push si" \
    "push di" \
    "mov ds, si" \
    "int 26h" \
    "pop bx" \
    "sbb ax, ax" \
    "pop di" \
    "pop si" \
    "pop bp" \
    "pop ds" \
    parm [al] [cx] [dx] [si] [bx] \
    value [ax] \
    modify [ax bx cx dx si di es];

static int sec_io(int wr, unsigned char *sec)
{
    static struct absio pk;
    union REGS r;
    struct SREGS s;
    void __far *pp = (void __far *)&pk;
    void __far *sp = (void __far *)sec;
    pk.sector = 0;
    pk.count = 1;
    pk.buf = sp;
    /* each called by name: a pragma's code is put in place and has no address */
    if (wr ? !abs26((unsigned char)drive, 0xFFFF, 0, FP_SEG(pp), FP_OFF(pp))
           : !abs25((unsigned char)drive, 0xFFFF, 0, FP_SEG(pp), FP_OFF(pp)))
        return 0;
    if (wr ? !abs26((unsigned char)drive, 1, 0, FP_SEG(sp), FP_OFF(sp))
           : !abs25((unsigned char)drive, 1, 0, FP_SEG(sp), FP_OFF(sp)))
        return 0;
    if (wr)
        return -1;
    /* DOS 7.1 reads a FAT32 drive only so; its sector then says FAT32, which is refused */
    segread(&s);
    r.x.ax = 0x7305;
    r.x.cx = 0xFFFF;
    r.h.dl = (unsigned char)(drive + 1);
    r.x.si = 0;
    s.ds = FP_SEG(pp);
    r.x.bx = FP_OFF(pp);
    intdosx(&r, &r, &s);
    return r.x.cflag ? -1 : 0;
}

/* the dirty DOS buffers and a SMARTDRV cache written out */
static void flush_disks(void)
{
    union REGS r;
    r.x.ax = 0x4A10;
    r.x.bx = 0x0001;
    int86(0x2F, &r, &r);
    r.h.ah = 0x0D;
    intdos(&r, &r);
}

static int op_read(void *c, unsigned char *sec)
{
    (void)c;
    return sec_io(0, sec);
}

static int op_write(void *c, const unsigned char *sec)
{
    int r;
    (void)c;
    r = sec_io(1, (unsigned char *)sec);
    flush_disks();
    return r;
}

/* ---- the BIOS's hard disks: sector 0 and the partition's first sector through INT 13h */

static int bios_read(int disk, unsigned long lba, unsigned char *sec)
{
    static struct eddpkt pk;
    union REGS r;
    struct SREGS s;
    void __far *sp = (void __far *)sec;
    void __far *pp = (void __far *)&pk;
    unsigned spt, heads, cyl, try;

    segread(&s);
    r.h.ah = 0x41;
    r.x.bx = 0x55AA;
    r.h.dl = (unsigned char)disk;
    int86(0x13, &r, &r);
    if (!r.x.cflag && r.x.bx == 0xAA55 && (r.x.cx & 1)) {
        for (try = 0; try < 3; try++) {
            pk.size = 16;
            pk.rsv = 0;
            pk.count = 1;
            pk.buf = sp;
            pk.lba = lba;
            pk.lba_hi = 0;
            r.h.ah = 0x42;
            r.h.dl = (unsigned char)disk;
            s.ds = FP_SEG(pp);
            r.x.si = FP_OFF(pp);
            int86x(0x13, &r, &r, &s);
            if (!r.x.cflag)
                return 0;
        }
        return -1;
    }
    r.h.ah = 0x08;
    r.h.dl = (unsigned char)disk;
    s.es = 0;
    r.x.di = 0;
    int86x(0x13, &r, &r, &s);
    if (r.x.cflag || !(r.h.cl & 0x3F))
        return -1;
    spt = r.h.cl & 0x3F;
    heads = (unsigned)r.h.dh + 1;
    if (lba / spt / heads > 1023)
        return -1;
    cyl = (unsigned)(lba / spt / heads);
    for (try = 0; try < 3; try++) {
        r.x.ax = 0x0201;
        r.h.ch = (unsigned char)cyl;
        r.h.cl = (unsigned char)(((cyl >> 2) & 0xC0) | (lba % spt + 1));
        r.h.dh = (unsigned char)(lba / spt % heads);
        r.h.dl = (unsigned char)disk;
        s.es = FP_SEG(sp);
        r.x.bx = FP_OFF(sp);
        int86x(0x13, &r, &r, &s);
        if (!r.x.cflag)
            return 0;
        r.h.ah = 0x00;
        r.h.dl = (unsigned char)disk;
        int86(0x13, &r, &r);
    }
    return -1;
}

/* the primary FAT12 or FAT16 entries, on every BIOS hard disk, that start where the drive's
   BPB says and whose first sector is the drive's boot sector (record 0017, question 755) */
static void find_primary(const unsigned char *sec)
{
    static unsigned char mbr[MKB_SEC], first[MKB_SEC];
    int k, t;
    npri = 0;
    for (k = 0; k < nbios && k < 8; k++) {
        if (bios_read(0x80 + k, 0, mbr))
            continue;
        if (!mkb_mbr_find(mbr, mkb_hidden(sec), mkb_total(sec), &t))
            continue;
        if (bios_read(0x80 + k, mkb_hidden(sec), first) || memcmp(first, sec, MKB_SEC))
            continue;
        npri += mkb_mbr_find(mbr, mkb_hidden(sec), mkb_total(sec), &t);
        pri_type = t;
        pri_disk = 0x80 + k;
    }
}

static int op_primary(void *c, const unsigned char *sec, int *type)
{
    (void)c;
    if (npri < 0)
        find_primary(sec);
    *type = pri_type;
    return npri;
}

/* ---- the files: from the program's folder to the drive's root */

static void src_path(char *out, const char *name)
{
    strcpy(out, own);
    strcat(out, name);
}

static void dst_path(char *out, const char *name)
{
    out[0] = (char)('A' + drive);
    out[1] = ':';
    out[2] = '\\';
    strcpy(out + 3, name);
}

static int exists(const char *path)
{
    unsigned a;
    return _dos_getfileattr(path, &a) == 0 && !(a & _A_SUBDIR);
}

static int op_have(void *c, const char *name)
{
    char p[PMAX];
    (void)c;
    src_path(p, name);
    return exists(p);
}

static int copy_to(const char *from, const char *to)
{
    FILE *in, *out;
    size_t n;
    int bad = 0;
    if (exists(to))
        _dos_setfileattr(to, _A_NORMAL);
    in = fopen(from, "rb");
    if (!in)
        return -1;
    out = fopen(to, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf1, 1, sizeof(buf1), in)) > 0)
        if (fwrite(buf1, 1, n, out) != n) {
            bad = 1;
            break;
        }
    if (ferror(in))
        bad = 1;
    fclose(in);
    if (fclose(out))
        bad = 1;
    if (bad)
        remove(to);
    return bad ? -1 : 0;
}

static int op_copy(void *c, const char *name)
{
    char from[PMAX], to[PMAX];
    (void)c;
    src_path(from, name);
    dst_path(to, name);
    return copy_to(from, to);
}

/* 0 the same bytes, 1 not, -1 either unread */
static int same_file(const char *a, const char *b)
{
    FILE *fa, *fb;
    size_t na, nb;
    int r = 0;
    fa = fopen(a, "rb");
    if (!fa)
        return -1;
    fb = fopen(b, "rb");
    if (!fb) {
        fclose(fa);
        return -1;
    }
    do {
        na = fread(buf1, 1, sizeof(buf1), fa);
        nb = fread(buf2, 1, sizeof(buf2), fb);
        if (ferror(fa) || ferror(fb)) {
            r = -1;
            break;
        }
        if (na != nb || memcmp(buf1, buf2, na)) {
            r = 1;
            break;
        }
    } while (na);
    fclose(fa);
    fclose(fb);
    return r;
}

static int op_compare(void *c, const char *name)
{
    char a[PMAX], b[PMAX];
    (void)c;
    flush_disks();
    src_path(a, name);
    dst_path(b, name);
    return same_file(a, b);
}

static int op_saved(void *c, unsigned char *sec)
{
    char p[PMAX];
    FILE *f;
    int r;
    (void)c;
    dst_path(p, MKB_SAVE);
    if (!exists(p))
        return 1;
    f = fopen(p, "rb");
    if (!f)
        return -1;
    r = fread(sec, 1, MKB_SEC, f) == MKB_SEC && fgetc(f) == EOF ? 0 : -1;
    fclose(f);
    return r;
}

/* written, read back and made read-only, so that a DEL of the root's files keeps it */
static int op_save(void *c, const unsigned char *sec)
{
    static unsigned char chk[MKB_SEC];
    char p[PMAX];
    FILE *f;
    int bad;
    (void)c;
    dst_path(p, MKB_SAVE);
    if (exists(p))
        _dos_setfileattr(p, _A_NORMAL);
    f = fopen(p, "wb");
    if (!f)
        return -1;
    bad = fwrite(sec, 1, MKB_SEC, f) != MKB_SEC;
    if (fclose(f))
        bad = 1;
    flush_disks();
    if (bad || op_saved(c, chk) || memcmp(chk, sec, MKB_SEC)) {
        remove(p);
        return -1;
    }
    _dos_setfileattr(p, _A_RDONLY);
    return 0;
}

static int op_remove(void *c, const char *name)
{
    char p[PMAX];
    (void)c;
    dst_path(p, name);
    if (!exists(p))
        return 1;
    _dos_setfileattr(p, _A_NORMAL);
    return remove(p) ? -1 : 0;
}

/* Y or N from the console; its end (input redirected) is no */
static int op_ask(void *c)
{
    char line[16];
    (void)c;
    for (;;) {
        printf("Continue (Y/N)? ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            return 0;
        }
        if (line[0] == 'Y' || line[0] == 'y')
            return 1;
        if (line[0] == 'N' || line[0] == 'n')
            return 0;
        printf("Please answer Y or N.\n");
    }
}

static void op_say(void *c, const char *line, const char *arg)
{
    (void)c;
    if (arg)
        printf(line, arg);
    else
        fputs(line, stdout);
    printf("\n");
}

static const struct mkb_ops dos_ops = {
    op_read, op_write, op_primary, op_have, op_copy, op_compare, op_saved, op_save, op_remove,
    op_ask, op_say
};

/* ---- the drive's facts */

/* INT 2Fh 1600h and 4680h: Windows in 386 enhanced, standard or real mode */
static int windows_running(void)
{
    union REGS r;
    r.x.ax = 0x1600;
    int86(0x2F, &r, &r);
    if (r.h.al != 0x00 && r.h.al != 0x80)
        return 1;
    r.x.ax = 0x4680;
    int86(0x2F, &r, &r);
    return r.x.ax == 0;
}

/* the drive is a network drive, SUBST, or not a drive (IOCTL 4409h) */
static int remote_drive(int d)
{
    union REGS r;
    r.x.ax = 0x4409;
    r.h.bl = (unsigned char)(d + 1);
    intdos(&r, &r);
    return r.x.cflag || (r.x.dx & 0x9000) != 0;
}

static int boot_drive(void)
{
    union REGS r;
    r.x.ax = 0x3305;
    intdos(&r, &r);
    return r.h.dl >= 1 && r.h.dl <= 26 ? r.h.dl - 1 : -1;
}

/* the driver's interface (record 0007, section 3.1): its id, or 0 */
static unsigned char api_id(void)
{
    union REGS r;
    struct SREGS s;
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        unsigned char __far *b;
        segread(&s);
        r.h.ah = (unsigned char)id;
        r.h.al = 0;
        r.x.bx = 0;
        r.x.cx = 0;
        int86x(0x2F, &r, &r, &s);
        if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX)
            continue;
        b = MK_FP(s.es, r.x.di);
        if (_fmemcmp(b + RDCU_PB_SIG, "RDCB", 4) || b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR)
            continue;
        return (unsigned char)id;
    }
    return 0;
}

static unsigned char mplex;

/* INT 2Fh AL 01h with ES:BX at the request block q, for rc_call: the AX it gave */
static unsigned call_api(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS s;
    (void)ctx;
    segread(&s);
    r.h.ah = mplex;
    r.h.al = 0x01;
    s.es = FP_SEG((void __far *)q);
    r.x.bx = FP_OFF((void __far *)q);
    int86x(0x2F, &r, &r, &s);
    return r.x.ax;
}

/* one tick of the BIOS's clock, about 55 ms */
static void tick_wait(void *ctx)
{
    volatile unsigned long __far *ticks = (volatile unsigned long __far *)MK_FP(0x40, 0x6C);
    unsigned long t = *ticks;
    (void)ctx;
    while (*ticks == t)
        ;
}

static int api_call(unsigned fn, void *out, unsigned len, unsigned long *ret)
{
    static struct rdcu_apireq q;
    void __far *op = (void __far *)out;
    int st = rc_call(&q, fn, 0, 0, 0, ((unsigned long)FP_SEG(op) << 16) | FP_OFF(op), len, call_api, tick_wait, NULL);
    *ret = q.retlen;
    return st;
}

/* a drive of the driver: one of its units, or mounted from a BIOS disk it serves */
static int driver_serves(int d)
{
    static struct rdcu_biosmap bm;
    unsigned long ret;
    unsigned first, n, k;
    mplex = api_id();
    if (!mplex)
        return 0;
    if (api_call(RDCU_FN_UNITS, buf1, sizeof(buf1), &ret) == RDCU_E_OK) {
        first = (unsigned)(ret >> 16);
        n = (unsigned)(ret & 0xFFFF) / RDCU_UNIT_BYTES;
        if (n && (unsigned)d >= first && (unsigned)d < first + n)
            return 1;
    }
    memset(&bm, 0, sizeof(bm));
    if (api_call(RDCU_FN_BIOSMAP, &bm, sizeof(bm), &ret) == RDCU_E_OK)
        for (k = 0; k < 8; k++)
            if (bm.disk[k] && (bm.drives[k] & (1UL << d)))
                return 1;
    return 0;
}

/* RDCUBOOT's resident part, above the conventional memory it lowered 40:13h to, its mark at a
   paragraph: the disk it serves is BIOS disk 80h */
static int loader_resident(void)
{
    unsigned seg = *(unsigned short __far *)MK_FP(0x40, 0x13) * 64U;
    for (; seg < 0xA000U; seg++)
        if (!_fmemcmp(MK_FP(seg, 0), "RDCUBOOT", 8))
            return 1;
    return 0;
}

static void usage(void)
{
    printf("Usage: RDCUMKB d: [/U] [/Y]\n\n"
           "Makes the FAT12 floppy (720 KB and up), or the primary FAT12 or FAT16 partition, d:\n"
           "start DOS from a USB disk the BIOS cannot start: RDCUBOOT.BIN and RDCUCORE.BIN\n"
           "(and RDCUBOOT.CFG where it is beside RDCUMKB.EXE) are copied to its root, its boot\n"
           "sector is saved as RDCUBOOT.SAV and the RDCUBOOT boot sector is written.\n\n"
           "  /U  puts the saved boot sector back and deletes the files\n"
           "  /Y  no questions: changes what it lists without asking\n");
}

int main(int argc, char **argv)
{
    static unsigned char sec[MKB_SEC];
    struct mkb_drive d;
    int i, undo = 0, yes = 0, got = 0, r;
    char *p;

    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if ((a[0] == '/' || a[0] == '-') && (a[1] == 'U' || a[1] == 'u') && !a[2]) {
            undo = 1;
        } else if ((a[0] == '/' || a[0] == '-') && (a[1] == 'Y' || a[1] == 'y') && !a[2]) {
            yes = 1;
        } else if (!got && ((a[0] >= 'A' && a[0] <= 'Z') || (a[0] >= 'a' && a[0] <= 'z')) && a[1] == ':' && !a[2]) {
            drive = (a[0] | 0x20) - 'a';
            got = 1;
        } else {
            usage();
            return a[1] == '?' ? 0 : 1;
        }
    }
    if (!got) {
        usage();
        return 1;
    }
    if (windows_running()) {
        printf("Please exit Windows (or the task switcher) and run RDCUMKB from DOS.\n");
        return 2;
    }
    strcpy(own, argv[0]);
    p = strrchr(own, '\\');
    if (p)
        p[1] = 0;
    else
        own[0] = 0;
    memset(&d, 0, sizeof(d));
    d.letter = drive;
    d.floppy = drive < 2;
    d.remote = remote_drive(drive);
    d.boot = boot_drive() == drive;
    d.samedir = (own[0] | 0x20) == 'a' + drive && own[1] == ':' && own[2] == '\\' && !own[3];
    nbios = *(unsigned char __far *)MK_FP(0x40, 0x75);
    if (!d.remote) {
        d.served = driver_serves(drive);
        /* a partition of the disk RDCUBOOT serves: that disk is BIOS disk 80h */
        if (!d.served && !d.floppy && !op_read(NULL, sec) && mkb_fat(sec, NULL) > 0) {
            find_primary(sec);
            if (npri > 0 && pri_disk == 0x80 && loader_resident())
                d.served = 1;
        }
    }
    r = undo ? mkb_undo(&dos_ops, NULL, &d, yes) : mkb_make(&dos_ops, NULL, &d, rdcu_bootsec, yes);
    flush_disks();
    if (r == MKB_OK)
        return 0;
    return r == MKB_E_WRITE ? 3 : 1;
}
