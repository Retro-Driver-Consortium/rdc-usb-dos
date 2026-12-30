/*
 * rdcuinfo.c - RDCUTRDO.EXE, the DOS tool of RDCUDOS.SYS: its status, the USB tree, a
 * device's descriptors, safe removal, the controllers, the input devices, the disks,
 * drive letters and partitions, the driver's log (design record 0012), and the
 * Thunderbolt and USB4 view (design record 0034, section 7.1). A 16-bit
 * real-mode DOS program, large model, line output only; it calls the driver through
 * INT 2Fh as design record 0007 gives the interface. From WINUSB 1.2's
 * src/tools/wininfo.c (commit 931b07f), its lines placed by
 * scripts/arrival/dos-ranges.json, with record 0012's edits T1 to T10.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <i86.h>
#include <malloc.h>
#include "rdcufmt.h"
#include "rdcufs.h"
#include "rdcudesc.h"
#include "rdcucall.h"
#include "rdculxf.h"
#include "rdcucamt.h"
#include "../installer/rdcuver.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))

static struct rdcu_apireq req;
static unsigned char __far *big;
/* Keep both startup heaps small. argv and the standard streams use only
   a fraction of a chunk each. Main disables further runtime heap growth. */
#define RDCUTRDO_HEAP_CHUNK 2048U
unsigned _WCDATA _amblksiz = RDCUTRDO_HEAP_CHUNK;

/* The one application DOS allocation. The build reads this bound. */
#define RDCUTRDO_DOS_ALLOC 40960U
#define BIGSZ 32768U
#define TEXTSZ (RDCUTRDO_DOS_ALLOC - BIGSZ)
typedef char fswork_fits[sizeof(struct fswork) <= BIGSZ ? 1 : -1];
static char stdout_buffer[BUFSIZ];
/* These replies are decoded one at a time before another view uses them. */
static union {
    struct rdcu_info info;
    struct rdcu_biosmap biosmap;
    struct rdcu_input input;
} reply;
/* the driver's public block (record 0007, section 3.2), in place of WINUSB's control
   block, which this tool does not read (record 0012, T3) */
static unsigned char __far *pb;
static unsigned char mplex;

/* exit codes (record 0012, section 4, question 189) */
#define EX_OK       0
#define EX_USAGE    1       /* the usage, not enough memory, or the driver not found */
#define EX_AWAY     2       /* the driver away (Windows has the controllers, or it stands aside) or busy */
#define EX_NODEV    3       /* no such device, not storage, or its flush failed */
#define EX_REFUSED  4       /* a removal refused */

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

/* one tick of the BIOS's clock, about 55 ms */
static void tick_wait(void *ctx)
{
    volatile unsigned long __far *ticks = (volatile unsigned long __far *)MK_FP(0x40, 0x6C);
    unsigned long t = *ticks;
    (void)ctx;
    while (*ticks == t)
        ;
}

/* the call, its status from AX and RDCU_E_BUSY tried again up to 18 times one tick apart
   (rdcucall.c; record 0012, section 5; record 0007, section 3.3) */
static int call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2, void __far *buf, unsigned len)
{
    return rc_call(&req, fn, a0, a1, a2, buf ? ((unsigned long)FP_SEG(buf) << 16) | FP_OFF(buf) : 0, len,
                   call_api, tick_wait, NULL);
}

/* the answer of the installation check at multiplex id id: the public block, or NULL
   (record 0007, section 3.1) */
static unsigned char __far *detect(unsigned char id)
{
    union REGS r;
    struct SREGS sr;
    segread(&sr);
    r.h.ah = id;
    r.h.al = 0;
    r.x.bx = 0;
    r.x.cx = 0;
    int86x(0x2F, &r, &r, &sr);
    if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX) return NULL;
    return MK_FP(sr.es, r.x.di);
}

/* the major version of a driver that answered with another one; -1 none */
static int other_major = -1;

/* the driver found among the ids C0h to FFh: its public block with the signature RDCB and
   this tool's major version (record 0012, T2; record 0007, sections 3.1 and 3.2) */
static unsigned char __far *find(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        unsigned char __far *b = detect((unsigned char)id);
        if (!b || _fmemcmp(b + RDCU_PB_SIG, "RDCB", 4)) continue;
        if (b[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) {
            other_major = b[RDCU_PB_VERSION + 1];
            continue;
        }
        mplex = (unsigned char)id;
        return b;
    }
    return NULL;
}

/* 1 if a block device driver with this name (7 characters after the unit count) is in the
   DOS device chain */
static int in_chain(const char *name)
{
    union REGS r;
    struct SREGS sr;
    unsigned char __far *h;
    unsigned n;
    segread(&sr);
    r.h.ah = 0x52;
    int86x(0x21, &r, &r, &sr);
    h = (unsigned char __far *)MK_FP(sr.es, r.x.bx + 0x22);   /* the NUL device */
    for (n = 0; n < 256; n++) {
        if (!(*(unsigned __far *)(h + 4) & 0x8000) && !_fmemcmp(h + 11, name, 7)) return 1;
        if (*(unsigned __far *)h == 0xFFFF) break;
        h = (unsigned char __far *)MK_FP(*(unsigned __far *)(h + 2), *(unsigned __far *)h);
    }
    return 0;
}

/* The driver answers on INT 2Fh. When a program put back an INT 2Fh vector it had saved
   before the driver hooked it (a driver loaded with DEVLOAD), the driver hooks it again
   within a few seconds: wait for that when its device header is there. */
static void detect_all(void)
{
    unsigned long __far *ticks = (unsigned long __far *)MK_FP(0x40, 0x6C);
    struct rc_ticks tk;
    int wait;
    rc_tick_start(&tk, *ticks);
    for (;;) {
        wait = 0;
        if (!pb) pb = find();
        if (!pb && other_major < 0 && in_chain("RDCUSB ")) wait = 1;
        if (!wait || rc_tick_past(&tk, *ticks) > 110) break;    /* 6 seconds, midnight counted (rdcucall.h) */
    }
}

/* Windows in this DOS session, only to choose the tool's words (record 0012, section 3):
   0 none seen, 3 Windows 3.x in 386 enhanced mode, 4 Windows 95 or later, 2 Windows in
   real or standard mode */
static int windows(void)
{
    union REGS r;
    r.x.ax = 0x1600;
    int86(0x2F, &r, &r);
    if (r.h.al != 0x00 && r.h.al != 0x80) return r.h.al >= 4 && r.h.al != 0xFF ? 4 : 3;
    r.x.ax = 0x4680;
    int86(0x2F, &r, &r);
    if (r.x.ax == 0) return 2;
    return 0;
}

/* WINUSB answering on its own id D4h (record 0012, section 9, question 193): 1; 2 where
   it is RDCUWAPI.COM, which answers CX RDCU_WAPI_CX where WINUSB gives CX back as it came
   (record 0007, section 14, question 704) */
static int winusb_loaded(void)
{
    union REGS r;
    r.x.ax = 0xD400;
    r.x.bx = 0;
    r.x.cx = 0;
    int86(0x2F, &r, &r);
    if (r.h.al != 0xFF || r.x.bx != 0x3357) return 0;
    return r.x.cx == RDCU_WAPI_CX ? 2 : 1;
}

static void put_text(void *ctx, const char *p, size_t n)
{
    size_t i;
    (void)ctx;
    for (i = 0; i < n; i++) if (p[i] != '\r') putchar(p[i]);
}

/* Stream each formatter fragment so the full reply can stay in the workspace. */
static struct sbuf console = { NULL, 0, 0, put_text };

/* a call's refusal said, and its exit code (record 0012, section 9) */
static int failed(int r)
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
        printf("No such device.\n");
        return EX_NODEV;
    }
    printf("The driver refused the call (error %d).\n", r);
    return EX_NODEV;
}

/* ---- the disks and the units, read through the interface (record 0012, T3) ---- */

static struct rdcu_diskinfo dk[TOOL_MAXDISKS];
static int ndk;
static struct rdcu_unit units[TOOL_MAXUNITS];
static int nunits, firstdrive;

static int load_disks(void)
{
    int r, note;
    ndk = 0;
    r = call(RDCU_FN_DISKS, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return r;
    ndk = win_count(req.retlen, BIGSZ, sizeof(struct rdcu_diskinfo), TOOL_MAXDISKS, &note);
    _fmemcpy(dk, big, ndk * sizeof(struct rdcu_diskinfo));
    win_note(&console, "disks", note);
    return RDCU_E_OK;
}

static int load_units(void)
{
    int r, note;
    nunits = 0;
    r = call(RDCU_FN_UNITS, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return r;
    firstdrive = UNITS_FIRST(req.retlen);
    nunits = win_count(UNITS_BYTES(req.retlen), BIGSZ, sizeof(struct rdcu_unit), TOOL_MAXUNITS, &note);
    _fmemcpy(units, big, nunits * sizeof(struct rdcu_unit));
    win_note(&console, "units", note);
    return RDCU_E_OK;
}

static int show_units(void)
{
    int r = load_units();
    if (r != RDCU_E_OK) return failed(r);
    win_units(&console, units, nunits, firstdrive);
    return EX_OK;
}

static unsigned long rd_ssize;

static int rd_sect(void *ctx, unsigned long lba, unsigned cnt, unsigned char *buf, unsigned size)
{
    unsigned long n = (unsigned long)cnt * rd_ssize;
    if (n > size || n > BIGSZ) return -1;
    if (call(RDCU_FN_RAWREAD, *(unsigned char *)ctx, lba, cnt, buf, size) != RDCU_E_OK || req.retlen < n) return -1;
    return 0;
}

/* partitions and file systems of every disk of the current driver */
static int show_partitions(void)
{
    struct fsdisk fd;
    int i, r;
    if ((r = load_disks()) != RDCU_E_OK || (r = load_units()) != RDCU_E_OK) return failed(r);
    for (i = 0; i < ndk; i++) {
        char sz[24];
        win_size(sz, dk[i].sectors_lo, dk[i].sectors_hi, dk[i].ssize);
        printf("\ndisk%u: %s, %s\n", dk[i].index, dk[i].model, sz);
        if (!dk[i].present) {
            printf("  no medium\n");
            continue;
        }
        rd_ssize = dk[i].ssize;
        fd.work = (struct fswork *)big;
        fd.read = rd_sect;
        fd.ctx = &dk[i].index;
        fd.ssize = dk[i].ssize;
        fd.sectors = dk[i].sectors_hi ? 0xFFFFFFFFUL : dk[i].sectors_lo;
        fd.index = dk[i].index;
        fd.units = units;
        fd.nunits = nunits;
        fd.firstdrive = firstdrive;
        win_partitions(&console, &fd);
    }
    return EX_OK;
}

/* DOS's buffers, then a disk cache, written before a removal: DOS's disk reset first, so
   that what it writes reaches a write-behind cache before the cache's commit (record
   0012, section 6, question 194; WINUSB commits first) */
static void flush_caches(void)
{
    union REGS r;
    r.h.ah = 0x0D;              /* DOS: disk reset, writes dirty buffers */
    int86(0x21, &r, &r);
    r.x.ax = 0x4A10;            /* SMARTDRV: commit cache */
    r.x.bx = 0x0001;
    int86(0x2F, &r, &r);
}

static void usage(void)
{
    printf("RDCUTRDO [/T] [/D id] [/E id | /E d:] [/L] [/X] [/P] [/U] [/H] [/I] [/B] [/C [mode file]] [/?]\n"
           "  (none)  status, controllers, disks, drive letters, USB tree\n"
           "  /T      USB tree with all ports\n"
           "  /D id   descriptors of USB device <id>\n"
           "  /E id   safe removal of USB storage device <id>, or of the one with drive d:\n"
           "  /L      the driver's log\n"
           "  /X      the driver's log export: every line kept, and its counts\n"
           "  /P      partitions and file systems of all disks\n"
           "  /U      drive letters only\n"
           "  /H      USB controllers on PCI, and the BIOS disks this driver serves\n"
           "  /I      USB keyboards, mice and tablets\n"
           "  /B      Thunderbolt and USB4: host interfaces, routers, adapters, tunnels\n"
           "  /C [mode file]  List USB cameras or save one frame\n");
}

static int show_tree(int allports)
{
    int n, i, r, note;
    struct rdcu_usbnode __far *nd = (struct rdcu_usbnode __far *)big;
    r = call(RDCU_FN_USBTREE, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    n = win_count(req.retlen, BIGSZ, sizeof(struct rdcu_usbnode), BIGSZ / sizeof(struct rdcu_usbnode), &note);
    printf("USB tree (device id in brackets)\n");
    for (i = 0; i < n; i++) {
        struct rdcu_usbnode node;
        _fmemcpy(&node, &nd[i], sizeof(node));
        if (node.type == RDCU_UN_PORT && !allports && !(node.portstatus & 1)) continue;
        if (node.type == RDCU_UN_DEV) printf("[%3u] ", node.id); else printf("      ");
        win_node_line(&console, &node);
        printf("\n");
    }
    return EX_OK;
}

/* ---- the views written new (record 0012, section 4, T6) ---- */

/* the Thunderbolt and USB4 view (design record 0034, section 7.1; question 956):
   WINUSB's show_tbt, its text made by rdcufmt.c's win_tbt. With verbose (/B) every
   lane, and why there is no view; without it (the status) the summary as WINUSB's
   main gives it, and nothing where no host interface is served or the driver has
   no view (an interface before 0.7 answers RDCU_E_BADFN) */
static int show_tbt(int verbose)
{
    int r, n, note;
    r = call(RDCU_FN_TBTREE, 0, 0, 0, big, BIGSZ);
    if (r == RDCU_E_NODEV || r == RDCU_E_BADFN) {
        if (!verbose) return EX_OK;
        if (r == RDCU_E_NODEV) printf("No Thunderbolt or USB4 host interface is served (none found, or /NOTB).\n");
        else printf("This driver has no Thunderbolt and USB4 view.\n");
        return EX_NODEV;
    }
    if (r != RDCU_E_OK) return verbose ? failed(r) : EX_OK;
    n = win_count(req.retlen, BIGSZ, sizeof(struct rdcu_tbnode), BIGSZ / sizeof(struct rdcu_tbnode), &note);
    if (!verbose) printf("\n");
    win_tbt(&console, (const struct rdcu_tbnode *)big, n, verbose);
    if (note & (CNT_PASTBUF | CNT_PART)) printf("(the answer's length is not whole nodes; read up to the last whole one)\n");
    return EX_OK;
}

/* the controllers; quiet where the driver is away and quiet is set */
static int show_hcs(int quiet)
{
    int r, n, note;
    r = call(RDCU_FN_HCS, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return quiet && r == RDCU_E_AWAY ? EX_AWAY : failed(r);
    n = win_count(req.retlen, BIGSZ, sizeof(struct rdcu_hc), RDCU_HC_MAX, &note);
    win_hcs(&console, (const struct rdcu_hc *)big, n);
    return EX_OK;
}

static int show_biosmap(void)
{
    unsigned len;
    int r = call(RDCU_FN_BIOSMAP, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    len = (unsigned)MIN(req.retlen, (unsigned long)sizeof(reply.biosmap));
    memset(&reply.biosmap, 0, sizeof(reply.biosmap));
    _fmemcpy(&reply.biosmap, big, len);
    win_biosmap(&console, &reply.biosmap, len,
                pb[RDCU_PB_VERSION] | (unsigned)pb[RDCU_PB_VERSION + 1] << 8);
    return EX_OK;
}

static int show_input(void)
{
    unsigned len;
    int r = call(RDCU_FN_INPUT, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    len = (unsigned)MIN(req.retlen, (unsigned long)sizeof(reply.input));
    memset(&reply.input, 0, sizeof(reply.input));
    _fmemcpy(&reply.input, big, len);
    win_input(&console, &reply.input, len);
    return EX_OK;
}

static unsigned w16(const unsigned char __far *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

/* a device's descriptors from RDCU_FN_USBDESC's answer: the device descriptor, the
   configuration and the BOS, each after its 16-bit length, decoded from the whole answer
   (record 0012, T10 and D1) */
static int show_descriptors(unsigned long id)
{
    TR_TEXT t;
    unsigned long total, o, n;
    int r = call(RDCU_FN_USBDESC, id, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    total = MIN(req.retlen, (unsigned long)BIGSZ);
    tr_text_init(&t, (char *)big + BIGSZ, TEXTSZ);
    t.Sink = put_text;
    for (o = 0, r = 0; r < 3; r++) {
        if (o + 2 > total) {
            tr_printf(&t, "(the answer ends at byte %lu)\n", o);
            break;
        }
        n = w16(big + (unsigned)o);
        o += 2;
        if (n > total - o) {
            tr_printf(&t, "(%lu bytes said, %lu in the answer)\n", n, total - o);
            n = total - o;
        }
        tr_put(&t, "\n");
        if (r == 0) tr_dec_device(&t, big + (unsigned)o, (size_t)n);
        else if (r == 1) tr_dec_config(&t, big + (unsigned)o, (size_t)n);
        else if (n) tr_dec_bos(&t, big + (unsigned)o, (size_t)n);
        else tr_put(&t, "No BOS descriptor read by the driver.\n");
        o += n;
    }
    tr_text_flush(&t);
    return EX_OK;
}

static int show_log(void)
{
    unsigned long k, n;
    int r = call(RDCU_FN_LOG, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    n = MIN(req.retlen, (unsigned long)BIGSZ);
    for (k = 0; k < n; k++) if (big[(unsigned)k] != '\r') putchar(big[(unsigned)k]);
    return EX_OK;
}

/* RDCU_FN_LOGX (design record 0007, section 16): the export from the oldest line
   kept, its text made by rdculxf.c */
static int show_logx(void)
{
    int r = call(RDCU_FN_LOGX, RDCU_LOGX_OLDEST, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    lx_show(big, MIN(req.retlen, (unsigned long)BIGSZ), put_text, 0);
    return EX_OK;
}

/* the drive DOS started from, 0 for A:, by INT 21h 3305h (DOS 4.0 on); -1 where it
   gives none */
static int boot_drive(void)
{
    union REGS r;
    r.x.ax = 0x3305;
    r.h.dl = 0;
    int86(0x21, &r, &r);
    if (r.h.dl < 1 || r.h.dl > 26) return -1;
    return r.h.dl - 1;
}

/* a device id argument: decimal digits and nothing else, at most 65535. Anything else is
   refused rather than read as far as it goes, since /E stops the device it names */
static int device_id(const char *s, unsigned *id)
{
    unsigned long n = 0;
    if (!*s) return 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return 0;
        n = n * 10 + (unsigned long)(*s - '0');
        if (n > 0xFFFFUL) return 0;
    }
    *id = (unsigned)n;
    return 1;
}

/* /E's argument: a drive letter with its colon, or a device id */
static int eject_arg(const char *s)
{
    unsigned id;
    return (s[0] && s[1] == ':' && !s[2]) || device_id(s, &id);
}

/* safe removal of a storage device, by its id or by a drive letter of it (record 0012,
   section 6) */
static int eject(const char *arg)
{
    unsigned dev, bmlen = 0;
    int r, g, i, letter = -1;
    if ((r = load_disks()) != RDCU_E_OK || (r = load_units()) != RDCU_E_OK) {
        if (r == RDCU_E_AWAY) return failed(r);
        printf("The device asked for cannot be found: the driver refused its disks or its units (error %d).\n", r);
        return EX_NODEV;
    }
    if (arg[0] && arg[1] == ':' && !arg[2]) {
        letter = (arg[0] & 0xDF) - 'A';
        i = (letter >= 0 && letter < 26) ? win_disk_of_letter(dk, ndk, letter) : -1;
        if (i < 0) {
            printf("%c: is not a drive of this driver.\n", arg[0]);
            return EX_NODEV;
        }
        if (dk[i].kind == 2) {
            printf("%c: is on an NVMe disk, which /E does not stop: turn the computer off before\n"
                   "the disk is removed.\n", arg[0]);
            return EX_REFUSED;
        }
        dev = dk[i].usbdev;
    } else {
        if (!device_id(arg, &dev)) { usage(); return EX_USAGE; }
    }
    r = call(RDCU_FN_BIOSMAP, 0, 0, 0, big, BIGSZ);
    if (r == RDCU_E_OK) {
        bmlen = (unsigned)MIN(req.retlen, (unsigned long)sizeof(reply.biosmap));
        memset(&reply.biosmap, 0, sizeof(reply.biosmap));
        _fmemcpy(&reply.biosmap, big, bmlen);
    }
    g = win_guard(boot_drive(), dk, ndk, r == RDCU_E_OK ? &reply.biosmap : NULL, bmlen,
                  pb[RDCU_PB_VERSION] | (unsigned)pb[RDCU_PB_VERSION + 1] << 8, dev);
    if (g != GUARD_PASS) {
        printf("Device %u is not stopped: %s.\n", dev, win_guard_text(g));
        return EX_REFUSED;
    }
    flush_caches();
    switch (r = call(RDCU_FN_USBEJECT, dev, 0, 0, NULL, 0)) {
    case RDCU_E_OK: printf("Device %u can be removed safely.\n", dev); return EX_OK;
    case RDCU_E_NODEV:
        for (i = 0; i < ndk; i++)
            if (dk[i].usbdev == dev && dk[i].kind != 2) {
                printf("Device %u went before it was stopped; data not yet on it may be lost.\n", dev);
                return EX_NODEV;
            }
        printf("No such device.\n");
        return EX_NODEV;
    case RDCU_E_BADFN: printf("Device %u is not a storage device.\n", dev); return EX_NODEV;
    case RDCU_E_DENIED:
        printf("Device %u is not stopped: %s.\n", dev, win_eject_why((unsigned)req.retlen));
        return EX_REFUSED;
    case RDCU_E_IO:
        printf("Flush failed; the device may still have unwritten data.\n"
               "Do not remove it. Try /E again.\n");
        return EX_NODEV;
    }
    return failed(r);
}

/* /D id, /E id and /E d:, the switch at argv[i]. Apart from main, whose entry is held to
   a shape (scripts/check-dos-tool.py) that a local of its own for the id would change */
static int id_switch(int argc, char **argv, int i)
{
    const char *a = argv[i];
    unsigned dev;
    if ((a[1] | 0x20) == 'd') {
        if (i + 1 >= argc || !device_id(argv[i + 1], &dev)) { usage(); return EX_USAGE; }
        return show_descriptors((unsigned long)dev);
    }
    /* a stop takes /E and its one argument, nothing before, joined to it or after */
    if (a[2] || argc != 3 || !eject_arg(argv[2])) { usage(); return EX_USAGE; }
    return eject(argv[2]);
}

/* the status: the driver, the controllers, the disks, the drive letters, the tree with
   the ports in use (record 0012, section 4) */
static int show_driver(void)
{
    unsigned len;
    int r, st;
    r = call(RDCU_FN_INFO, 0, 0, 0, big, BIGSZ);
    if (r != RDCU_E_OK) return failed(r);
    len = (unsigned)MIN(req.retlen, (unsigned long)sizeof(reply.info));
    memset(&reply.info, 0, sizeof(reply.info));
    _fmemcpy(&reply.info, big, len);
    win_info(&console, &reply.info, len);
    printf("\n");
    show_hcs(1);
    st = pb[RDCU_PB_STATE];
    if (st == RDCU_ST_ASIDE) return failed(RDCU_E_AWAY);
    /* in 386 enhanced mode Windows' driver answers for the tree, where it serves one */
    if (st == RDCU_ST_WINDOWS && call(RDCU_FN_USBTREE, 0, 0, 0, big, BIGSZ) == RDCU_E_AWAY)
        return failed(RDCU_E_AWAY);
    if (st == RDCU_ST_NOHC) return EX_OK;
    if ((r = load_disks()) != RDCU_E_OK) return failed(r);
    if (ndk) {
        printf("\n");
        win_disks(&console, dk, ndk, firstdrive);
    }
    if ((r = load_units()) != RDCU_E_OK) return failed(r);
    if (nunits) {
        printf("\n");
        win_units(&console, units, nunits, firstdrive);
    }
    printf("\n");
    if ((r = show_tree(0)) != EX_OK) return r;
    return show_tbt(0);
}

/* These handlers defer cleanup until DOS is callable again. */
static volatile unsigned cam_interrupted;
static volatile struct ct_critical_state cam_crit;

static void __interrupt __far cam_break(void)
{
    cam_interrupted = 1;
}

static int __far cam_critical(unsigned deverr, unsigned errcode, unsigned __far *devhdr)
{
    unsigned reply = ct_critical(deverr >> 8, &cam_crit);
    (void)errcode;
    (void)devhdr;
    _hardresume(reply);
    return reply;
}

static int cam_status(void *ctx)
{
    union REGS r;
    (void)ctx;
    if (!cam_interrupted && !cam_crit.failed) {
        /* DOS checks Ctrl+C here even while the command has nothing to print. */
        cam_crit.retries = 0;
        r.h.ah = 0x0B;
        int86(0x21, &r, &r);
    }
    return cam_interrupted ? CT_CANCEL : cam_crit.failed ? CT_FILE : 0;
}

static int cam_call(void *ctx, unsigned fn, unsigned id, unsigned long arg,
                    unsigned char *buf, unsigned cap, unsigned long *used)
{
    int r;
    (void)ctx;
    if (fn == RDCU_FN_CAM_FRAME || fn == RDCU_FN_CAM_STOP) {
        /* Capture owns the frame and stop retry counts. */
        unsigned long addr = ((unsigned long)FP_SEG(buf) << 16) | FP_OFF(buf);
        r = rc_once(&req, fn, id, arg, 0, addr, cap, call_api, NULL);
    } else {
        r = call(fn, id, arg, 0, buf, cap);
    }
    *used = req.retlen;
    return r;
}

struct cam_file {
    int handle;
    char temp[FILENAME_MAX];
};

static int cam_new(char *temp, const char *file, int *handle)
{
    const char *base = file, *p;
    unsigned prefix, n, err;
    int candidate;
    temp[0] = 0;
    for (p = file; *p; p++)
        if (*p == ':' || *p == '/' || *p == '\\') base = p + 1;
    prefix = (unsigned)(base - file);
    if (!*base || prefix + sizeof("RDCU0000.TMP") > sizeof(((struct cam_file *)0)->temp))
        return CT_FILE;
    memcpy(temp, file, prefix);
    /* Keep the generated 8.3 name distinct even if the destination is absent. */
    while (*base == ' ') base++;
    for (n = 0; n < 256; n++) {
        sprintf(temp + prefix, "RDCU%04X.TMP", n);
        if (!strnicmp(temp + prefix, base, 8)) continue;
        cam_crit.retries = cam_crit.occurred = 0;
        err = _dos_creatnew(temp, _A_NORMAL, &candidate);
        /* An ignored error can make either the path or the returned handle
           unreliable. Keep the name for a probe without claiming the handle. */
        if (cam_crit.occurred) return CT_UNCERTAIN;
        if (!err) {
            *handle = candidate;
            return 0;
        }
        if (err != 80) break;   /* DOS: file already exists */
    }
    temp[0] = 0;
    return CT_FILE;
}

static int cam_open(void *ctx, const char *file)
{
    struct cam_file *f = ctx;
    return cam_new(f->temp, file, &f->handle);
}

static int cam_write(void *ctx, const unsigned char *buf, unsigned len)
{
    struct cam_file *f = ctx;
    unsigned n;
    cam_crit.retries = 0;
    return _dos_write(f->handle, buf, len, &n) || n != len;
}

static int cam_seek(void *ctx, unsigned long off)
{
    struct cam_file *f = ctx;
    union REGS r;
    cam_crit.retries = 0;
    r.x.ax = 0x4200;
    r.x.bx = f->handle;
    r.x.cx = (unsigned)(off >> 16);
    r.x.dx = (unsigned)off;
    int86(0x21, &r, &r);
    return r.x.cflag;
}

static int cam_close(void *ctx)
{
    struct cam_file *f = ctx;
    cam_crit.retries = 0;
    return _dos_close(f->handle);
}

static int cam_destination(void *ctx, const char *file)
{
    unsigned attr, err;
    (void)ctx;
    cam_crit.retries = cam_crit.occurred = 0;
    err = _dos_getfileattr(file, &attr);
    if (cam_crit.occurred) return -1;
    if (err == 2) return 0;      /* DOS: file not found */
    return err || (attr & (_A_SUBDIR | _A_VOLID | _A_RDONLY)) ? -1 : 1;
}

static int cam_rename(void *ctx, const char *from, const char *to)
{
    int r;
    (void)ctx;
    cam_crit.retries = cam_crit.occurred = 0;
    r = rename(from, to);
    return cam_crit.occurred ? CT_UNCERTAIN : r ? CT_FILE : 0;
}

static int cam_remove(void *ctx, const char *path, unsigned *critical)
{
    int r;
    (void)ctx;
    cam_crit.retries = cam_crit.occurred = 0;
    r = remove(path);
    /* IGNORE can turn a failed delete into apparent success. */
    *critical = cam_crit.occurred;
    return r;
}

static int cam_reserve(void *ctx, const char *file, char *backup)
{
    int handle, r;
    (void)ctx;
    r = cam_new(backup, file, &handle);
    if (r) return r;
    cam_crit.retries = 0;
    return _dos_close(handle) ? CT_FILE : RDCU_E_OK;
}

static int cameras(int argc, char **argv)
{
    struct ct_io io;
    void (__interrupt __far *old_ctrlc)(void);
    void (__interrupt __far *old_critical)(void);
    unsigned long mode = 0;
    const char *file = NULL, *message;
    struct cam_file target;
    char backup[FILENAME_MAX];
    int r, stop, result;

    /* DOS restores INT 23h and INT 24h even when it terminates the tool.
       Keep the BIOS INT 1Bh handler so no vector can outlive the program. */
    old_ctrlc = _dos_getvect(0x23);
    old_critical = _dos_getvect(0x24);
    _dos_setvect(0x23, cam_break);
    _harderr(cam_critical);

    if (argc) {
        if (argc != 2 || !argv[0][0] || argv[0][strspn(argv[0], "0123456789")] || !argv[1][0]
            || (mode = strtoul(argv[0], NULL, 10)) > 65535UL) {
            usage();
            result = EX_USAGE;
            goto flush;
        }
        file = argv[1];
    }
    io.ctx = &target;
    io.buf = big;
    io.capacity = BIGSZ;
    io.call = cam_call;
    io.wait = tick_wait;
    io.interrupted = cam_status;
    io.open = cam_open;
    io.write = cam_write;
    io.seek = cam_seek;
    io.close = cam_close;
    io.temp = target.temp;
    io.backup = backup;
    io.destination = cam_destination;
    io.reserve = cam_reserve;
    io.rename = cam_rename;
    io.remove = cam_remove;
    io.out = stdout;
    r = ct_run(&io, (unsigned)mode, file, &stop);
    if (r == RDCU_E_OK && cam_crit.failed) r = CT_FILE;
    message = ct_message(r);
    if (message) puts(message);
    if (stop != RDCU_E_OK) printf("Could not stop the camera (driver status %d).\n", stop);
    if (r == RDCU_E_OK) result = EX_OK;
    else if (r == CT_TIMEOUT) result = EX_AWAY;
    else if (r == CT_NOMEM) result = EX_USAGE;
    else result = EX_NODEV;
    if (r > RDCU_E_OK) result = failed(r);

flush:
    cam_crit.retries = 0;
    /* Redirected diagnostics need the same protection as listing output.
       A short write can precede the flush, and IGNORE can mask a flush error. */
    if ((fflush(stdout) || ferror(stdout) || cam_crit.failed) && result == EX_OK) result = EX_NODEV;

    _dos_setvect(0x24, old_critical);
    _dos_setvect(0x23, old_ctrlc);
    return result;
}

int main(int argc, char **argv)
{
    int i, win;
    unsigned seg;
    char *a = NULL;
    _heapenable(0);
    setvbuf(stdout, stdout_buffer, _IOLBF, sizeof(stdout_buffer));
    printf("RDC USB Driver Status " RDCU_PKG_VERSION "\n");
    for (i = 1; i < argc; i++)
        if (argv[i][0] == '/' || argv[i][0] == '-') {
            a = argv[i];
            break;
        }
    if (a && a[1] == '?') {
        usage();
        return EX_USAGE;
    }
    if (_dos_allocmem(RDCUTRDO_DOS_ALLOC / 16, &seg)) {
        printf("not enough memory\n");
        return EX_USAGE;
    }
    big = MK_FP(seg, 0);
    detect_all();
    win = windows();
    switch (winusb_loaded()) {
    case 1: printf("WINUSB is loaded.\n"); break;
    case 2: printf("RDCUWAPI.COM answers WINUSB's programming interface.\n"); break;
    }
    if (!pb) {
        if (other_major >= 0)
            printf("This RDCUTRDO reads interface version %u; the driver has %d.\n", RDCU_API_MAJOR, other_major);
        else if (in_chain("RDCUSB "))
            printf("RDCUDOS.SYS is loaded but its interface does not answer: a program has put back INT 2Fh.\n");
        else {
            printf("RDCUDOS.SYS is not loaded.\n");
            if (win == 4) printf("Windows' own drivers serve USB in this DOS session.\n");
        }
        return EX_USAGE;
    }
    if (!a) return show_driver();
    switch (a[1] | 0x20) {
    case 'd':
    case 'e':
        return id_switch(argc, argv, i);
    case 'l':
        return show_log();
    case 'x':
        return show_logx();
    case 'u':
        return show_units();
    case 'p':
        return show_partitions();
    case 't':
        return show_tree(1);
    case 'h':
        if ((i = show_hcs(0)) != EX_OK) return i;
        printf("\n");
        return show_biosmap();
    case 'i':
        return show_input();
    case 'c':
        if (!a[2]) return cameras(argc - i - 1, argv + i + 1);
        break;
    case 'b':
        return show_tbt(1);
    }
    usage();
    return EX_USAGE;
}
