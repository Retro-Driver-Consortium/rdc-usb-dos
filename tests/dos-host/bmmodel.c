/* bmmodel.c - the take-over's match of a disk to a BIOS disk (src/dos/rdcubm.c;
   design record 0002, sections 4.5 and 4.34; roadmap question 300, issue 0009),
   a disk that was away (design record 0015; issue 0012) and the drives MS-DOS has of
   a disk (issue 0013).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build. scripts/bmalter.py builds altered copies of
   rdcubm.c against it, each of which must fail.

   What rdcubm.c reads of rdcustor.c is this file's: the storage core's slots
   as disks of a size and with a sector 0 (every other sector all zero),
   blk_read_abs reading them, kprintf into a buffer, CRC-32, the shell's
   INT 13h map and its bios_in block. Each case is a machine: its BIOS disks
   read as the shell reads them at INIT (rdcu_stor_bios on each sector it
   names, the 48h count or none, the CHS product, the EDD 3.0 device path
   the BIOS gave or none), its USB disks, then
   match_all; what is checked is which BIOS disk each disk serves, which BIOS
   numbers the INT 13h map takes and each BIOS disk's state. For issue 0013 a disk has
   a layout (S_FAT and on), each sector made by gen() for the BIOS and the disk alike,
   with bytes patched where a case asks, and the control block has MS-DOS's drives.
   For design record 0017's step 3 (section 10.3), RDCUBOOT.BIN's mode 2: boot_pick
   over the disks registered, with no BIOS disk read: which disk is drive 80h, the
   INT 13h map, BIOS disk 0's state, and no unit made (section 11 of main). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcucpu.h"

void *rdcu_memcpy(void *d, const void *s, u32 n) { return memcpy(d, s, n); }
void *rdcu_memset(void *d, int c, u32 n) { return memset(d, c, n); }
int rdcu_memcmp(const void *a, const void *b, u32 n) { return memcmp(a, b, n); }

#include "rdcublk.h"
#include "rdcutest.h"
#include "rdcuq64.c"

#define SCSI_MAX_SLOTS  8
#define UsbMemSet(d, c, n) memset((d), (c), (n))

static unsigned checks, failures;
u32 rdcu_mode = RDCU_MODE_DOS;          /* rdcutest.c's; section 12 sets mode 2 */
static char logbuf[16384];
static int loglen;

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (loglen < (int)sizeof(logbuf) - 512) loglen += vsprintf(logbuf + loglen, fmt, ap);
    va_end(ap);
}

u32 crc32(u32 crc, const void *p, u32 n)
{
    const u8 *b = (const u8 *)p;
    u32 i, k;
    crc = ~crc;
    for (i = 0; i < n; i++) {
        crc ^= b[i];
        for (k = 0; k < 8; k++) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320UL : crc >> 1;
    }
    return ~crc;
}

/* rdcustor.c's disk, the fields rdcubm.c reads */
struct sdisk {
    struct blkdev b;
    int slot;
    u32 gen;
    u32 reg;
    int bios;
    u32 said, used, lost, spent, lostgen;
};
static struct sdisk sd[SCSI_MAX_SLOTS];
static u8 sec0[SCSI_MAX_SLOTS][512];    /* each slot's sector 0 */
#define IMG     1400
static u8 img[SCSI_MAX_SLOTS][IMG][512];    /* the sectors after it; the rest read as zero */
static struct wincb cbm;
struct wincb *cb = &cbm;
static u32 departed;
static int sees;                         /* the next read shows a medium changed, as sd_rw counts it */
static u32 fail_lba = 0xFFFFFFFFUL;     /* a sector that cannot be read */
static void (*on_read)(void);            /* section 16: run at a sector's read */
static u32 read_ms, now_ms;             /* section 16: the time a sector's read takes; the time */
static int fail_slot = -1;              /* of that slot alone; -1 of every slot */
static u8 bouncemem[BOUNCE_SIZE + 8192];
u8 *bounce = bouncemem;
static struct rdcu_i13disks i13cache;
#define i13mem i13cache.disk
static u8 *i13map = i13mem;
static struct rdcu_biosin bin;
static struct rdcu_biosin *bios_in = &bin;
static unsigned reads;

static u64 secs512(struct sdisk *s)
{
    return s->b.sectors;
}

int blk_read_abs(struct blkdev *d, u64 lba512, u32 cnt512, void *buf)
{
    struct sdisk *s = (struct sdisk *)d->priv;
    u32 i, l;
    int bad = 0;
    reads++;
    now_ms += read_ms;
    if (on_read) on_read();
    if (sees > 0 && --sees == 0) departed++;
    for (i = 0; i < cnt512; i++) {
        l = (u32)lba512 + i;
        if (l >= d->sectors) return -1;
        if (l == 0) memcpy((u8 *)buf + i * 512, sec0[s->slot], 512);
        else if (l < IMG) memcpy((u8 *)buf + i * 512, img[s->slot][l], 512);
        else memset((u8 *)buf + i * 512, 0, 512);
        if (l == fail_lba && (fail_slot < 0 || fail_slot == s->slot)) bad = -1;   /* the bytes moved, the read failed */
    }
    return bad;
}

/* ---- the storage core's slots, as rdcumsco.c gives them: a device takes the slot its
   identity had, else the first free one, each attach another medium generation ---- */
typedef unsigned char UCHAR;
typedef unsigned long ULONG;
typedef struct { int msc; int slot; } SDEV;     /* msc: offered a storage interface */
typedef struct {
    UCHAR Present, DeviceType, MediaReady, WriteProtect, Lun, DevIndex;
    ULONG BlockSize, LastLba, LastLbaLow, LastLbaHigh, Identity, MediaGen;
    UCHAR Inquiry[36];
    int kind, used;
} SCSI_SLOT_INFO;
static SCSI_SLOT_INFO slots[SCSI_MAX_SLOTS];
static ULONG UsbScsiSlotCount = SCSI_MAX_SLOTS;
static u32 stor_on = 1;
static struct { u32 registered, unregistered; } st;
static struct blkops sd_ops;
static int size_served(u32 bs) { return bs == 512 || bs == 4096; }
static void copy_text(char *o, const u8 *in, int n) { (void)in; (void)n; o[0] = 0; }
static void UsbFormat(char *o, unsigned long n, const char *f, ...) { (void)n; (void)f; o[0] = 0; }
/* LastLba of FFFFFFFFh: the last block's full address is last48's (rdcumsco.c, SlotSetLast) */
static struct { ULONG low, high; } last48[SCSI_MAX_SLOTS];
static void UsbScsiGetSlot(int i, SCSI_SLOT_INFO *si)
{
    *si = slots[i];
    si->LastLbaLow = si->LastLba == 0xFFFFFFFFUL ? last48[i].low : si->LastLba;
    si->LastLbaHigh = si->LastLba == 0xFFFFFFFFUL ? last48[i].high : 0;
}
static void last_is(int i, u64 last)
{
    last48[i].low = (ULONG)last;
    last48[i].high = (ULONG)(last >> 32);
    slots[i].LastLba = last48[i].high ? 0xFFFFFFFFUL : last48[i].low;
}
/* the core's record of losses (rdcumssl.c, RDCUMS_TAKE_LOST): known: told by nobody yet;
   dirty: writes not flushed, a loss once the disk is served no more. ctlink has the real one */
static u8 core_known[SCSI_MAX_SLOTS], core_dirty[SCSI_MAX_SLOTS];
static int UsbScsiTakeLost(int i, int leaving)
{
    int lost = core_known[i] || (leaving && core_dirty[i]);
    core_known[i] = 0;
    if (leaving) core_dirty[i] = 0;
    return lost;
}
static int RdcuMsSlotUnflushed(int i) { return core_dirty[i]; }
void rdcu_cd_watch(void) { }
void blk_unregister(struct blkdev *d) { (void)d; }
static void sector0(int slot, int kind);
int blk_register(struct blkdev *d);
static void MscDetach(SDEV *Dev)
{
    if (Dev->slot >= 0) {
        slots[Dev->slot].Present = slots[Dev->slot].MediaReady = 0;
        slots[Dev->slot].DevIndex = 0xFF;       /* as the core's slot with no device */
    }
}

/* rdcuhold.c's part of the slots' watch (record 0002, section 4.42): nothing is held
   here; tests/dos-host/holdmodel.c reads it */
static int hold_slot(struct sdisk *s, const SCSI_SLOT_INFO *si)
{
    (void)s;
    (void)si;
    return 0;
}

/* rdcuusb.c's rdcu_hc_runs: the controllers the image runs, bus << 8 | dev << 3 | fn, plus 1
   (design record 0017, section 10.4.1; section 13 of main) */
static u32 runs[4];
int rdcu_hc_runs(u32 bdf)
{
    int i;
    for (i = 0; i < 4; i++)
        if (runs[i] == bdf + 1) return 1;
    return 0;
}

/* rdcuusbc.c's rdcu_dev_bdf: the controller of each device id, bdf plus 1, 0 not known
   (design record 0051, section 4.2; section 14 of main) */
static u32 dev_ctl[SCSI_MAX_SLOTS + 1];
u32 rdcu_dev_bdf(u32 id)
{
    return id <= SCSI_MAX_SLOTS ? dev_ctl[id] : 0;
}

#include "rdculost.c"
#include "rdcubm.c"
/* the marks' part of a hand-over's tables (rdcuho.h, whose host header is not this model's) */
#define RDHO_LOST_MAX   8
#define RDHO_MARK_FLUSHED 0x80000000UL
#define RDHO_MARK_HIGH  16
typedef struct { u32 key, key2, last, ssize; } RDHO_MARK;
typedef struct { u8 word, unnamed[3]; RDHO_MARK marks[RDHO_LOST_MAX]; } RDHO_LOST;
#include "rdculho.h"

/* the link's storage side (record 0051, sections 5.1 and 6; section 15 of main): the
   time, and rdcuwbc.c's answer whether a device is where a BIOS disk's was */
static int same_place = 1;
unsigned long OsTimeMs(void) { return now_ms; }
int rdcu_wb_same_place(u32 k, u32 dev) { (void)k; (void)dev; return same_place; }
static u32 place_port = 1, place_route;  /* section 16: rdcuapid.c's rdcu_slot_place */
static int place_known = 1;
int rdcu_slot_place(int slot, u32 *port, u32 *route)
{
    *port = place_port + (u32)slot;
    *route = place_route;
    return place_known;
}
#include "rdcuwbs.c"
/* a device's absence as the image's storage row tells it on rdc-usb-core's host contract
   (src/dos/rdcuclb.c, record 0002, section 4.47.3): a device that was offered a storage
   interface, taken by the glue or not, counted once by rdcubm.c's rdcu_stor_departed
   (record 0015); then the glue's own detach */
static void stor_detach(SDEV *Dev)
{
    if (Dev->msc) rdcu_stor_departed();
    MscDetach(Dev);
}

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

/* the sector 0 kinds */
enum { S_BLANK, S_MBR, S_NOSIG, S_MBR2, S_FAT, S_F32, S_EXT, S_TWO };
static u32 patch_lba;                   /* with patch_n: bytes of a sector made other, for the BIOS and the disk */
static int patch_n, patch_at[16];
static u8 patch_v[16];
static void patched(u32 lba, int at, u8 v)
{
    patch_lba = lba;
    patch_at[patch_n] = at;
    patch_v[patch_n++] = v;
}
static void gen(u8 *b, int kind, u32 lba);


static void fill0(u8 *b, int kind)
{
    memset(b, 0, 512);
    if (kind == S_NOSIG) {
        int i;
        for (i = 0; i < 512; i++) b[i] = (u8)(i * 7 + 3);
        b[510] = 0x12;                  /* written, but no signature */
        b[511] = 0x34;
    } else if (kind >= S_FAT) {
        gen(b, kind, 0);
    } else if (kind == S_MBR || kind == S_MBR2) {
        /* an MBR whose one entry is of a type with no FAT read after it: sector 0 alone */
        b[446 + 4] = 0x83;
        b[446 + 8] = 0x3F;
        b[446 + 12] = 0x10;
        if (kind == S_MBR2) b[0] = 0xFA;
        b[510] = 0x55;
        b[511] = 0xAA;
    }
}

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static void entry(u8 *b, int i, u8 type, u32 start, u32 size)
{
    u8 *e = b + 446 + i * 16;
    e[4] = type;
    put32(e + 8, start);
    put32(e + 12, size);
    b[510] = 0x55;
    b[511] = 0xAA;
}

/* the layouts: S_FAT, one primary at 63; S_F32, one of type 0Ch; S_EXT, one primary at 63,
   an extended one at 100 with two logical drives (tables at 100 and 600, volumes at 163
   and 663); S_TWO, primaries at 63 and 700 */
static void gen0(u8 *b, int kind, u32 lba)
{
    memset(b, 0, 512);
    if (lba == 0) {
        entry(b, 0, kind == S_F32 ? 0x0C : 0x06, 63, 30);
        if (kind == S_EXT) entry(b, 1, 0x0F, 100, 1000);
        if (kind == S_TWO) entry(b, 2, 0x04, 700, 300);
    } else if (kind == S_EXT && lba == 100) {
        entry(b, 0, 0x01, 63, 300);
        entry(b, 1, 0x05, 500, 400);
    } else if (kind == S_EXT && lba == 101) {
        b[510] = 0x55;                  /* an empty table, for a link back */
        b[511] = 0xAA;
    } else if (kind == S_EXT && lba == 600) {
        entry(b, 0, 0x06, 63, 300);
    }
}

static void gen(u8 *b, int kind, u32 lba)
{
    int i;
    gen0(b, kind, lba);
    for (i = 0; i < patch_n; i++)
        if (lba == patch_lba) b[patch_at[i]] = patch_v[i];
}

/* the EDD 3.0 device path a BIOS gives (section 4.34) */
enum { I_NONE, I_USB, I_ATA, I_BADSUM, I_BADKEY, I_USBX, I_SHORT, I_USB30, I_BADLEN, I_REFUSED };
/* its host bus and interface path (record 0017, section 10.4.1): PCI at edd_loc, bus << 8 |
   dev << 3 | fn, or with edd_isa the host bus ISA */
static u32 edd_loc;
static int edd_isa;
static int p48_bad;                     /* given, and said not to be valid */
static u32 p48_cyl, p48_heads, p48_spt;  /* its CHS fields (record 0051, section 4.4); 0: left 0 */

static void fill_edd(u8 *e, int iface)
{
    u32 i;
    u8 sum = 0;
    memset(e, 0, 68);
    if (iface == I_NONE) return;
    e[0] = 0x42;
    if (iface == I_SHORT) e[0] = 0x1A;      /* 26 bytes: the path's fields not the BIOS's */
    if (iface == I_USB30) e[0] = 0x1E;      /* EDD 3.0's own returned size, the path filled */
    e[0x1E] = 0xDD;
    e[0x1F] = 0xBE;
    if (iface == I_BADKEY) e[0x1F] = 0xBF;
    e[0x20] = 0x24;
    if (iface == I_BADLEN) e[0x20] = 0x2C;
    memcpy(e + 0x24, edd_isa ? "ISA " : "PCI ", 4);
    e[0x30] = (u8)(edd_loc >> 8);
    e[0x31] = (u8)((edd_loc >> 3) & 31);
    e[0x32] = (u8)(edd_loc & 7);
    memcpy(e + 0x28, iface == I_ATA ? "ATA     " : iface == I_USBX ? "USBX    " : "USB     ", 8);
    e[2] = (u8)(p48_spt != 0 && !p48_bad ? 2 : 0);     /* the information flags: the CHS fields valid */
    put32(e + 4, p48_cyl);
    put32(e + 8, p48_heads);
    put32(e + 12, p48_spt);
    for (i = 0x1E; i < 0x41; i++) sum = (u8)(sum + e[i]);
    e[0x41] = (u8)(0 - sum);
    if (iface == I_BADSUM) e[0x41]++;
    if (iface == I_REFUSED) e[0] = e[1] = 0;   /* written, then refused: the shell's size word 0 */
}

static void machine(void)
{
    memset(bd, 0, sizeof(bd));
    nbd = 0;
    memset(tb, 0, sizeof(tb));
    ntb = 0;
    memset(runs, 0, sizeof(runs));
    memset(dev_ctl, 0, sizeof(dev_ctl));
    edd_loc = 0;
    edd_isa = 0;
    memset(sd, 0, sizeof(sd));
    { int q; for (q = 0; q < SCSI_MAX_SLOTS; q++) sd[q].bios = -1; }
    memset(sec0, 0, sizeof(sec0));
    memset(img, 0, sizeof(img));
    memset(&cbm, 0, sizeof(cbm));
    cbm.bds_whole = 1;
    cbm.dosver = 0x0616;
    fail_lba = 0xFFFFFFFFUL;
    fail_slot = -1;
    memset(&i13cache, 0, sizeof(i13cache));
    memset(slots, 0, sizeof(slots));
    departed = 0;
    sees = 0;
    loglen = 0;
    logbuf[0] = 0;
}

/* a BIOS disk as the shell reads it: sector 0 handed over, then each sector named;
   secs 0 for a BIOS with no 48h; ok 0 for a BIOS that failed sector 0 */
static void bios_disk(u32 drive, u32 secs, u32 chs, int kind, int ok, int iface)
{
    static u8 buf[512];
    fill0(buf, kind);
    memset(&bin, 0, sizeof(bin));
    bin.drive = drive;
    bin.secs_lo = secs;
    bin.chs = chs;
    bin.lba = 0;
    bin.ok = (u32)ok;
    bin.buf = (u32)buf;
    fill_edd(bin.edd, iface);
    for (;;) {
        rdcu_stor_bios();
        if (bin.next == 0xFFFFFFFFUL) break;
        bin.lba = bin.next;
        if (kind >= S_FAT) gen(buf, kind, bin.lba);
        else memset(buf, 0, 512);
    }
}

static void usb_disk(int slot, u32 secs, int kind)
{
    struct sdisk *s = &sd[slot];
    s->slot = slot;
    s->reg = 1;
    s->gen = 1;
    s->bios = -1;
    s->b.priv = s;
    s->b.sectors = secs;
    s->b.ssize = 512;
    s->b.key = 0x1000 + (u32)slot;
    sprintf(s->b.model, "STICK %d", slot);
    fill0(sec0[slot], kind);
    if (kind >= S_FAT) {
        u32 l;
        for (l = 1; l < IMG; l++) gen(img[slot][l], kind, l);
    }
}

/* the sector 0 of what a slot holds, for a disk the watch registered */
static void sector0(int slot, int kind)
{
    fill0(sec0[slot], kind);
}

int blk_register(struct blkdev *d)
{
    sector0(((struct sdisk *)d->priv)->slot, slots[((struct sdisk *)d->priv)->slot].kind);
    rdcu_bios_match(d);
    return 0;
}

/* a storage device comes; one with none of the core's classes; a device leaves */

static SDEV arrive(ULONG id, u32 secs, int kind)
{
    SDEV v;
    int i;
    v.msc = 1;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) if (!slots[i].Present && slots[i].used && slots[i].Identity == id) break;
    if (i == SCSI_MAX_SLOTS) for (i = 0; i < SCSI_MAX_SLOTS; i++) if (!slots[i].Present) break;
    slots[i].Present = slots[i].MediaReady = 1;
    slots[i].used = 1;
    slots[i].DevIndex = 0;
    slots[i].BlockSize = 512;
    slots[i].LastLba = secs - 1;
    slots[i].Identity = id;
    slots[i].MediaGen++;
    slots[i].kind = kind;
    v.slot = i;
    return v;
}

#define IDE     520192UL                /* a 254 MB IDE disk */
#define STICK   131072UL                /* a 64 MB stick */

/* issue 0013: MS-DOS's drives of 81h at the sectors given, -1 the end; match_all */
static int vol = S_EXT;
static int nm;

static void dosd(int a, int b, int c)
{
    int v[3], i;
    v[0] = a;
    v[1] = b;
    v[2] = c;
    machine();
    for (i = nm = 0; i < 3 && v[i] >= 0; i++, nm++) {
        cbm.mounted[i].biosdrv = 0x81;
        cbm.mounted[i].pad[0] = (u8)(3 + i);
        cbm.mounted[i].start = (u32)v[i];
    }
    cbm.nmounted = (u8)nm;
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, vol, 1, I_USB);
    usb_disk(0, STICK, vol);
}

static int at(u32 a, u32 b, u32 c)
{
    u32 v[3];
    int i;
    v[0] = a;
    v[1] = b;
    v[2] = c;
    if (bd[1].state != BS_SERVED || cbm.nmounted != nm) return 0;
    for (i = 0; i < nm; i++) if (cbm.mounted[i].start != v[i]) return 0;
    return 1;
}

/* every FAT partition taken as DOS's, the disk served all the same */
static int closed(void)
{
    patch_n = 0;
    fail_lba = 0xFFFFFFFFUL;
    return bd[1].state == BS_SERVED && sd[0].bios == 1 && cbm.nmounted == 0xFF && strstr(logbuf, "not all known") != NULL;
}

/* section 13: a mode 2 machine with the disk chosen (boot_pick), its lines captured */
static char saybuf[4096];
static int saylen;
static void say_cap(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (saylen < (int)sizeof(saybuf) - 512) saylen += vsprintf(saybuf + saylen, fmt, ap);
    va_end(ap);
}

static void boot_machine(void)
{
    machine();
    rdcu_mode = RDCU_MODE_BOOT;
    saylen = 0;
    saybuf[0] = 0;
}

static int outcome(const u8 *to, const char *want)
{
    u32 k, n = (u32)strlen(want);
    if (ntb != n) return 0;
    for (k = 0; k < n; k++)
        if (to[k] != (u8)(want[k] == 'o' ? RDCU_TO_OUT : want[k] == 'n' ? RDCU_TO_NOTREADY : RDCU_TO_KEPT)) return 0;
    return 1;
}

#define XHCI    ((0u << 8) | (20u << 3) | 0u)   /* 00:14.0 */
#define EHCI    ((0u << 8) | (29u << 3) | 7u)   /* 00:1d.7 */

static void takeout_tests(void)
{
    u8 to[CB_MAXBIOS + 1];
    u32 n;

    /* no hard disk of the BIOS */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    check(boot_pick(0) == 1 && boot_takeout(to) == 0, "13: no BIOS disk: none read, none taken out");
    /* one IDE disk, its path ATA: kept */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    memset(to, 0xEE, sizeof(to));
    n = boot_takeout(to);
    check(n == 1 && outcome(to, "k") && bd[0].state == BS_SERVED && i13mem[0] == 1 && i13mem[1] == 0,
          "13: one IDE disk: kept, the map as boot_pick left it");
    /* the stick the BIOS numbered, before, between and after two IDE disks, by its path (USB at
       the PCI location of a controller the image runs) */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    runs[0] = XHCI + 1;
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    bios_disk(1, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(2, IDE + 2, IDE + 2, S_TWO, 1, I_ATA);
    check(boot_takeout(to) == 3 && outcome(to, "okk") && tb[0].pci == XHCI + 1 && tb[1].pci == 0,
          "13: a stick before two IDE disks, its path a running xHCI's: taken out");
    boot_takeout_say(say_cap);
    check(strstr(saybuf, "the BIOS's drive 80h is a USB disk of a controller taken here") != NULL &&
          strstr(saybuf, "81h") == NULL, "13: its line, none for the IDE disks");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    runs[1] = EHCI + 1;
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    edd_loc = EHCI;
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    bios_disk(2, IDE + 2, IDE + 2, S_TWO, 1, I_ATA);
    check(boot_takeout(to) == 3 && outcome(to, "kok"), "13: a stick between two IDE disks: taken out");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, IDE + 2, IDE + 2, S_TWO, 1, I_ATA);
    bios_disk(2, STICK, STICK, S_MBR, 1, I_NONE);
    check(boot_takeout(to) == 3 && outcome(to, "kko") && tb[2].own,
          "13: a stick after two IDE disks, no path: taken out by the match, the disk chosen");
    /* the disk chosen is the BIOS's own 80h, by the match: its line */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    bios_disk(1, IDE, IDE, S_MBR2, 1, I_NONE);
    check(boot_takeout(to) == 2 && outcome(to, "ok") && tb[0].own, "13: the disk chosen is the BIOS's 80h");
    boot_takeout_say(say_cap);
    check(strstr(saybuf, "the USB disk is the BIOS's own drive 80h") != NULL, "13: the BIOS's own 80h said");
    /* another stick the BIOS numbered, not the one chosen, matched: taken out, not said as its own */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR2);
    boot_pick(0);
    bios_disk(0, STICK, STICK, S_MBR2, 1, I_NONE);
    check(boot_takeout(to) == 1 && outcome(to, "o") && !tb[0].own && bd[0].s == &sd[0],
          "13: a stick not the one chosen, matched: taken out");
    /* a stick on a controller left to the BIOS: its path's controller not run here, kept, even
       where a disk registered here holds the same (question 798) */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    runs[0] = XHCI + 1;
    edd_loc = EHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    check(boot_takeout(to) == 1 && outcome(to, "k"), "13: a stick of a controller left to the BIOS: kept");
    /* a path of another interface keeps a disk a disk registered here matches (a copy) */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, STICK, STICK, S_MBR, 1, I_ATA);
    check(boot_takeout(to) == 1 && outcome(to, "k") && tb[0].other, "13: an ATA path, the same sectors: kept");
    /* a USB path with no PCI location (its host bus ISA): the match decides; one matched by
       none kept and said */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    edd_isa = 1;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    bios_disk(1, STICK * 2, STICK * 2, S_MBR2, 1, I_USB);
    edd_isa = 0;
    check(boot_takeout(to) == 2 && outcome(to, "ok") && tb[0].usb && tb[0].pci == 0,
          "13: a USB path with no PCI location: the match takes it out, the other kept");
    boot_takeout_say(say_cap);
    check(strstr(saybuf, "the BIOS's drive 81h is a USB disk whose controller the BIOS does not name") != NULL &&
          strstr(saybuf, "drive 80h is a USB disk whose") == NULL, "13: the one kept said");
    /* the path's location of a controller found and not running (/NOXHCI): kept */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    check(boot_takeout(to) == 1 && outcome(to, "k"), "13: its controller not run here: kept");
    /* ambiguous: two disks match one BIOS disk; one disk matches two BIOS disks */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    check(boot_takeout(to) == 1 && outcome(to, "n"), "13: two disks match it: answered \"not ready\"");
    boot_takeout_say(say_cap);
    check(strstr(saybuf, "the BIOS's drive 80h cannot be told from a USB disk") != NULL, "13: the ambiguous one said");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_NONE);
    check(boot_takeout(to) == 2 && outcome(to, "nn"), "13: one disk matches two BIOS disks: both \"not ready\"");
    /* a BIOS disk with no boot signature: matched only under section 4.34's conditions */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK * 2, S_NOSIG);
    boot_pick(0);
    edd_isa = 1;
    bios_disk(0, STICK * 2, STICK * 2, S_NOSIG, 1, I_USB);
    edd_isa = 0;
    check(boot_takeout(to) == 1 && outcome(to, "o"), "13: no signature, a USB path, its count alone: taken out");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK * 2, S_NOSIG);
    boot_pick(0);
    bios_disk(0, STICK * 2, STICK * 2, S_NOSIG, 1, I_NONE);
    check(boot_takeout(to) == 1 && outcome(to, "k"), "13: no signature and no path: kept");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK * 2, S_NOSIG);
    usb_disk(2, STICK * 2, S_NOSIG);
    boot_pick(0);
    edd_isa = 1;
    bios_disk(0, STICK * 2, STICK * 2, S_NOSIG, 1, I_USB);
    edd_isa = 0;
    check(boot_takeout(to) == 1 && outcome(to, "k"), "13: no signature, two disks match it: kept, not \"not ready\"");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK * 2, S_NOSIG);
    boot_pick(0);
    edd_isa = 1;
    bios_disk(0, STICK * 2, STICK * 2, S_NOSIG, 1, I_USB);
    edd_isa = 0;
    bios_disk(1, STICK * 2, 0, S_MBR2, 1, I_ATA);
    check(boot_takeout(to) == 2 && outcome(to, "kk"), "13: no signature, another BIOS disk of its count: kept");
    /* sector 0 the BIOS did not read; a disk lost by its own command; none matches */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    bios_disk(0, STICK, STICK, S_MBR, 0, I_NONE);
    check(boot_takeout(to) == 1 && outcome(to, "k"), "13: its sector 0 not read by the BIOS: kept");
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR2);
    boot_pick(0);
    sd[1].lost = 1;
    bios_disk(0, STICK, STICK, S_MBR2, 1, I_NONE);
    check(boot_takeout(to) == 1 && outcome(to, "k"), "13: its disk lost by its own command: kept");
    /* eight disks read; a ninth not read; the outcome by the BIOS's own number */
    boot_machine();
    usb_disk(0, STICK, S_MBR);
    boot_pick(0);
    for (n = 0; n < 9; n++)
        bios_disk(n, n == 6 ? STICK : IDE + n, n == 6 ? STICK : IDE + n, n == 6 ? S_MBR : S_MBR2, 1, I_NONE);
    memset(to, 0xEE, sizeof(to));
    check(boot_takeout(to) == 8 && outcome(to, "kkkkkkok") && to[8] == 0xEE, "13: eight read, the seventh taken out");
    /* mode 1 reads into bd as before, mode 2's table untouched */
    rdcu_mode = RDCU_MODE_DOS;
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    check(nbd == 1 && ntb == 0 && bd[0].n == 2 && tb[0].n == 0,"13: mode 1: the BIOS disk read into bd, not mode 2's");
    rdcu_mode = RDCU_MODE_DOS;
}

/* 14. design record 0051, sections 4.1, 4.2 and 4.4: the numbers the shell's hold keeps
   (held), the BIOS's own 48h CHS fields, the uniqueness rule (two candidates, or one that
   another BIOS disk matches too: none, the number answered "not ready"), the EDD 3.0 path
   used only to reject a disk on another controller (an EHCI and its companions one device),
   a USB disk of a controller taken that was not matched, and the shell's own answers: a
   number the BIOS still reads never matched, one it reads no more still marked */
static void boot51_tests(void)
{
    struct rdcu_i13disks *map = &i13cache;
    int v;

    /* held: a USB path and no path are held, a valid ATA path passes; 48h's CHS kept */
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    bios_disk(2, IDE + 2, IDE + 2, S_TWO, 1, I_NONE);
    bios_disk(3, IDE + 4, IDE + 4, S_MBR2, 1, I_BADSUM);
    check(map->held[0] == 0 && map->held[1] == 1 && map->held[2] == 1 && map->held[3] == 1,
          "14: held: ATA passed, USB, none and an invalid path held");
    check(map->p48s[1] == 0, "14: no CHS fields in the BIOS's answer: none kept");
    machine();
    p48_cyl = 16383;
    p48_heads = 16;
    p48_spt = 63;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    p48_cyl = p48_heads = p48_spt = 0;
    check(map->p48c[0] == 16383 && map->p48h[0] == 16 && map->p48s[0] == 63, "14: the BIOS's 48h CHS kept");
    machine();
    p48_cyl = 1000;
    p48_heads = 16;
    p48_spt = 63;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_SHORT);
    p48_cyl = p48_heads = p48_spt = 0;
    check(map->p48c[0] == 1000 && map->p48s[0] == 63, "14: a 26-byte answer's CHS kept");
    machine();
    p48_cyl = 1000;
    p48_heads = 16;
    p48_spt = 63;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_REFUSED);
    p48_cyl = p48_heads = p48_spt = 0;
    check(map->p48s[0] == 0, "14: a 48h refused: nothing kept");
    machine();
    p48_cyl = 16383;
    p48_heads = 16;
    p48_spt = 63;
    p48_bad = 1;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    p48_bad = 0;
    p48_cyl = p48_heads = p48_spt = 0;
    check(map->p48s[0] == 0, "14: a CHS the BIOS says is not valid: not kept");

    /* one match: done, nothing failed */
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(map->done == 1 && map->amb == 0 && map->none == 0 && bd[1].state == BS_SERVED, "14: one match: done, no failure");

    /* two candidates (cloned media): none matched, the number failed */
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    match_all();
    check(map->done == 1 && map->amb == 1 && bd[0].state != BS_SERVED && sd[0].bios == -1 && sd[1].bios == -1,
          "14: two candidates of 80h: none matched");
    check(strstr(logbuf, "matches 2 disks: ambiguous, its INT 13h calls are answered \"not ready\"") != NULL,
          "14: its log line");
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    match_all();
    check(map->done == 1 && map->amb == 2 && sd[0].bios == -1 && sd[1].bios == -1,
          "14: two candidates of 81h: none matched");
    /* two of the BIOS's disks that one disk matches: whose it is is a guess, whatever their order */
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(map->done == 1 && map->amb == 3 && sd[0].bios == -1 && bd[0].state == BS_AMBIGUOUS &&
          bd[1].state == BS_AMBIGUOUS, "14: one disk for two numbers: neither served");
    check(strstr(logbuf, "81h matches slot 0, which another BIOS disk matches too: ambiguous") != NULL, "14: its line");
    /* cloned media on two controllers, each named by its path: each its own */
    machine();
    runs[0] = XHCI + 1;
    runs[1] = EHCI + 1;
    edd_loc = EHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = XHCI;
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    sd[0].b.owner = 1;
    sd[1].b.owner = 2;
    dev_ctl[1] = XHCI + 1;
    dev_ctl[2] = EHCI + 1;
    match_all();
    check(map->done == 1 && map->amb == 0 && sd[0].bios == 1 && sd[1].bios == 0, "14: clones on two controllers told apart");
    /* a USB copy of the disk the BIOS's path puts on ATA: the ATA disk stays the BIOS's */
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_ATA);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(map->done == 1 && sd[0].bios == -1 && bd[0].state == BS_NONE && i13mem[0] == 0 && map->none == 0,
          "14: a USB copy of an ATA disk does not serve it");
    machine();
    edd_isa = 1;
    bios_disk(0, STICK, STICK, S_BLANK, 1, I_USB);
    edd_isa = 0;
    usb_disk(0, STICK, S_BLANK);
    usb_disk(1, STICK, S_BLANK);
    match_all();
    check(map->amb == 0 && map->none == 1 && map->done == 1 && i13mem[0] == 0,
          "14: two candidates of a blank disk: answered not ready");

    /* the path rejects a disk on another controller, and so leaves one candidate */
    machine();
    runs[0] = XHCI + 1;
    runs[1] = EHCI + 1;
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    sd[0].b.owner = 1;
    sd[1].b.owner = 2;
    dev_ctl[1] = EHCI + 1;
    dev_ctl[2] = XHCI + 1;
    match_all();
    check(map->amb == 0 && map->none == 0 && bd[0].state == BS_SERVED && sd[1].bios == 0 && sd[0].bios == -1,
          "14: the path rejects the disk on another controller: the one on its own served");
    check(strstr(logbuf, "slot 0 is on another controller than its EDD 3.0 device path names") != NULL,
          "14: the rejection's log line");
    /* a companion of the EHCI the path names is not another controller */
    machine();
    runs[0] = EHCI + 1;
    edd_loc = EHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    usb_disk(0, STICK, S_MBR);
    sd[0].b.owner = 1;
    dev_ctl[1] = (EHCI & ~7u) + 1;      /* 00:1d.0, its UHCI companion */
    match_all();
    check(bd[0].state == BS_SERVED && map->none == 0, "14: a disk on the EHCI's companion is not rejected");
    /* a controller not known rejects nothing */
    machine();
    runs[0] = XHCI + 1;
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(bd[0].state == BS_SERVED, "14: a disk whose controller is not known: not rejected");
    /* the only candidate on another controller: rejected, and the USB disk unmatched fails */
    machine();
    runs[0] = XHCI + 1;
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    usb_disk(0, STICK, S_MBR);
    sd[0].b.owner = 1;
    dev_ctl[1] = EHCI + 1;
    match_all();
    check(bd[0].state != BS_SERVED && map->none == 1 && map->amb == 0, "14: rejected, nothing else: the number failed");
    check(strstr(logbuf, "a USB disk by its EDD 3.0 device path, its controller taken here, and not matched") != NULL,
          "14: the unmatched line");

    /* a USB disk nothing matched: failed where its controller is taken here, not where it is the BIOS's */
    machine();
    runs[0] = XHCI + 1;
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    match_all();
    check(map->none == 1 && map->done == 1, "14: a USB disk of a controller taken, unmatched: held");
    machine();
    edd_loc = XHCI;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    edd_loc = 0;
    match_all();
    check(map->none == 0 && map->done == 1, "14: its controller left to the BIOS: zero matches expected");
    machine();
    edd_isa = 1;
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    edd_isa = 0;
    match_all();
    check(map->none == 2 && map->done == 1, "14: a USB path naming no PCI controller, unmatched: held");
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, IDE + 2, IDE + 2, S_TWO, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(map->none == 0 && map->amb == 0 && map->done == 1, "14: ATA and unknown numbers unmatched: no failure");
    /* a match made after INIT: a disk the BIOS still reads (held 0) is left to it, whatever copy of it is
       there; one the shell found lost (none) stays so where nothing matches it, and is served where one does */
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    bios_disk(1, IDE + 2, IDE + 2, S_TWO, 1, I_NONE);
    bios_disk(2, IDE + 4, IDE + 4, S_MBR2, 1, I_NONE);
    map->held[0] = 0;
    map->none = 6;
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, IDE + 4, S_MBR2);
    match_all();
    check(bd[0].state == BS_NONE && sd[0].bios == -1 && i13mem[0] == 0, "14: a disk the BIOS still reads is not matched");
    check(map->none == 2 && bd[2].state == BS_SERVED && map->done == 1,
          "14: a disk found lost: served where matched, else still marked");
    /* two candidates of a number whose path names a controller taken here: the BIOS is not
       asked of it; no path: it is */
    for (v = 0; v < 2; v++) {
        machine();
        runs[0] = XHCI + 1;
        edd_loc = XHCI;
        bios_disk(0, STICK, STICK, S_MBR, 1, v ? I_NONE : I_USB);
        edd_loc = 0;
        usb_disk(0, STICK, S_MBR);
        usb_disk(1, STICK, S_MBR);
        dev_ctl[1] = dev_ctl[2] = 0;
        match_all();
        check(bd[0].state == BS_AMBIGUOUS && map->amb == 1 && map->none == (v ? 0 : 1),
              "14: an ambiguous number: lost for certain only by its path");
        check(strstr(logbuf, "not matched: its INT 13h") == NULL, "14: its line written once");
    }
    /* a disk that departed (record 0015): answered "not ready", and marked so that DOS is
       not left to run from it */
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    usb_disk(0, STICK, S_MBR);
    departed = 1;
    match_all();
    check(bd[0].state == BS_AWAY && map->none == 0 && map->amb == 1, "14: a departure: away, not unmatched");
    /* mode 2 writes nothing of the shell's hold */
    machine();
    rdcu_mode = RDCU_MODE_BOOT;
    bios_disk(0, STICK, STICK, S_MBR, 1, I_USB);
    rdcu_mode = RDCU_MODE_DOS;
    check(map->held[0] == 0 && map->done == 0, "14: mode 2: the map's hold fields untouched");
}

/* 15. a BIOS disk found again after Windows (record 0051, section 6): what Windows writes
   to the disk does not lose it, another disk in its place is not served */
enum { W_NONE, W_FILES, W_STAMP, W_MBR, W_SERIAL, W_SECOND, W_KEY, W_SIZE, W_LUN, W_PLACE, W_BAD, W_LATE, W_N };
static void refind_case(int what, int kind, int found)
{
    struct rdcu_i13disks *map = (struct rdcu_i13disks *)i13map;
    static const char *const names[] = { "nothing changed", "a file written", "Windows 9x's bytes of sector 0",
        "another partition table", "another volume", "another second volume", "another identity", "another size", "another logical unit",
        "another port", "a sector not read", "past the bound" };
    char line[96];
    u32 crc, crc2, start = kind == S_TWO ? 63 : 0;
    sprintf(line, "15: layout %d, %s: %s", kind, names[what], found ? "served again" : "not served");
    machine();
    bios_disk(0, STICK, STICK, kind == S_TWO ? S_TWO : S_MBR, 1, I_NONE);
    usb_disk(0, STICK, kind == S_TWO ? S_TWO : S_MBR);
    match_all();
    check(bd[0].state == BS_SERVED && map->done == 1, line);
    if (kind == S_BLANK) {                  /* a FAT boot sector in sector 0, its code where a table is */
        sec0[0][11] = 0;
        sec0[0][12] = 2;
        sec0[0][16] = 2;
        sec0[0][446] = 0x80;
        sec0[0][450] = 6;
        put32(sec0[0] + 454, 1);
    }
    check(rdcu_wb_disk_crc(0, 2, &crc) == 1, line);
    now_ms = 5000;
    same_place = 1;
    rdcu_wb_refind(0);
    bios_gone(&sd[0]);
    check(bd[0].state == BS_AWAY && rdcu_wb_i13_wait(0) == 1, line);
    switch (what) {
    case W_FILES:                           /* the FAT and the directory */
        img[0][1][0] ^= 0xFF;
        img[0][start + 1][3] ^= 0xFF;
        break;
    case W_STAMP: sec0[0][0xDA] ^= 0x80; sec0[0][0xDF] ^= 5; break;
    case W_MBR: sec0[0][0xE0] ^= 1; break;
    case W_SERIAL: img[0][63][0x27] ^= 1; break;
    case W_SECOND: img[0][700][0x27] ^= 1; break;
    case W_KEY: sd[0].b.key++; break;
    case W_SIZE: sd[0].b.sectors++; break;
    case W_LUN: sd[0].b.key2++; break;
    case W_PLACE: same_place = 0; break;
    case W_BAD: fail_lba = start; break;
    case W_LATE:
        now_ms += WB_REFIND_MS;
        check(rdcu_wb_i13_wait(0) == 0, line);
        break;
    }
    rdcu_bios_match(&sd[0].b);
    check(found ? bd[0].state == BS_SERVED && sd[0].bios == 0 && sd[0].b.shared == 1 && bd[0].s == &sd[0]
                : bd[0].state == BS_AWAY && sd[0].bios == -1 && bd[0].s == NULL, line);
    if (what == W_FILES)
        check(found && rdcu_wb_disk_crc(0, 2, &crc2) == 1 && crc2 != crc, "15: the block's CRC-32 does change");
    if (found) check(rdcu_wb_i13_wait(0) == 0, line);
    wb_refind = NULL;
    memset(wbd, 0, sizeof(wbd));
}

/* 16. a BIOS disk found again after Windows 3.x in enhanced mode (record 0015): only
   what the VxD kept, and only the same disk in the same place */
enum { V_NONE, V_FILES, V_NOT_KEPT, V_OTHER_KEPT, V_GONE_KEPT, V_MBR, V_SERIAL, V_SECOND, V_KEY, V_SIZE, V_BLOCK,
       V_LUN, V_PORT, V_ROUTE, V_NO_PLACE, V_BAD, V_LATE, V_SUSPEND, V_SLOW, V_SLOW_NOTE, V_STAMP, V_N };
/* slot 0 as the storage core has usb_disk's stick */
static void slot_up(void)
{
    slots[0].Present = slots[0].MediaReady = 1;
    slots[0].MediaGen = 1;
    slots[0].Identity = sd[0].b.key;
}

static void win_case(int what, int found)
{
    static const char *const names[] = { "nothing changed", "a file written in Windows",
        "pulled in Windows, changed elsewhere, put back: not kept", "another disk kept, not this one",
        "not served when Windows started", "another partition table", "another volume", "another second volume",
        "another identity", "another size", "another block size", "another logical unit", "another port",
        "another route", "its place not known", "a sector not read", "past the bound", "another stop before it was back",
        "its sectors read past the bound", "its sectors read too long before the stop", "the bytes Windows 9x keeps" };
    char line[128];
    u8 kept;
    sprintf(line, "16: %s: %s", names[what], found ? "served again" : "not served");
    machine();
    bios_disk(0, STICK, STICK, S_TWO, 1, I_NONE);
    usb_disk(0, STICK, S_TWO);
    match_all();
    check(bd[0].state == BS_SERVED, line);
    now_ms = 5000;
    same_place = 0;                         /* the 9x link's place plays no part */
    place_port = 1;
    place_route = 0;
    place_known = 1;
    slot_up();
    kept = rdcu_bios_kept();
    check(kept == 1, line);
    if (what == V_GONE_KEPT) bios_gone(&sd[0]);
    if (what == V_SLOW_NOTE) read_ms = WIN_NOTE_MS;
    rdcu_wb_win_note();
    read_ms = 0;
    if (what != V_GONE_KEPT) bios_gone(&sd[0]);
    check(bd[0].state == BS_AWAY, line);
    if (what == V_NOT_KEPT) kept = 0;
    if (what == V_OTHER_KEPT) kept = 2;
    switch (what) {
    case V_FILES: case V_NOT_KEPT:          /* the FAT and the directory */
        img[0][1][0] ^= 0xFF;
        img[0][64][3] ^= 0xFF;
        break;
    case V_MBR: sec0[0][0xE0] ^= 1; break;
    case V_STAMP: sec0[0][0xDC] ^= 1; break;
    case V_SERIAL: img[0][63][0x27] ^= 1; break;
    case V_SECOND: img[0][700][0x27] ^= 1; break;
    case V_KEY: sd[0].b.key++; break;
    case V_SIZE: sd[0].b.sectors++; break;
    case V_BLOCK: sd[0].b.ssize = 4096; break;
    case V_LUN: sd[0].b.key2++; break;
    case V_PORT: place_port = 9; break;
    case V_ROUTE: place_route = 1; break;
    case V_NO_PLACE: place_known = 0; break;
    case V_BAD: fail_lba = 63; break;
    }
    rdcu_wb_win_back(kept);
    if (what == V_LATE) now_ms += WB_REFIND_MS;
    if (what == V_SUSPEND) rdcu_wb_win_forget();
    if (what == V_SLOW) read_ms = WB_REFIND_MS;
    rdcu_bios_match(&sd[0].b);
    check(found ? bd[0].state == BS_SERVED && sd[0].bios == 0 && sd[0].b.shared == 1 && bd[0].s == &sd[0]
                : bd[0].state == BS_AWAY && sd[0].bios == -1 && bd[0].s == NULL, line);
    wb_refind = NULL;
    read_ms = 0;
    same_place = 1;
    memset(wbd, 0, sizeof(wbd));
}

/* what rdcu_bios_kept says of a served disk as its slot and state are */
#define LOGICAL_AT 663                  /* S_EXT's second logical drive */
/* a logical drive formatted anew while the table that names it stays */
static void logical_case(int change)          /* 1: the volume anew; 2: the second table alone */
{
    machine();
    bios_disk(0, STICK, STICK, S_EXT, 1, I_NONE);
    usb_disk(0, STICK, S_EXT);
    match_all();
    check(bd[0].state == BS_SERVED, "16: logical drives: served");
    now_ms = 5000;
    place_known = 1;
    place_port = 1;
    place_route = 0;
    slot_up();
    rdcu_wb_win_note();
    bios_gone(&sd[0]);
    if (change == 1) img[0][LOGICAL_AT][0x27] ^= 1;
    if (change == 2) img[0][600][446 + 12] ^= 1;       /* the second logical drive's size */
    rdcu_wb_win_back(1);
    rdcu_bios_match(&sd[0].b);
    check((bd[0].state == BS_SERVED) == !change,
          change == 1 ? "16: a logical drive made anew: not served" :
          change ? "16: a logical drive's table changed: not served" : "16: logical drives unchanged: served again");
    wb_refind = NULL;
    memset(wbd, 0, sizeof(wbd));
}

/* a whole-disk volume has no table to walk: the bound is asked after its last read */
static void slow_whole_case(void)
{
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    match_all();
    sec0[0][11] = 0;
    sec0[0][12] = 2;
    sec0[0][16] = 2;
    now_ms = 5000;
    place_known = 1;
    slot_up();
    read_ms = WIN_NOTE_MS / 4 + 1;       /* only the last of its four reads is late */
    rdcu_wb_win_note();
    read_ms = 0;
    check(wbd[0].noted == 0, "16: a whole-disk volume read too long: not noted");
    rdcu_wb_win_note();
    check(wbd[0].noted == 1, "16: the same read in time: noted");
    memset(wbd, 0, sizeof(wbd));
}

/* a call waits while its disk's sectors are read; a table whose boot code looks like a
   volume's BPB is still walked */
static u32 waited;
static void peek_wait(void)
{
    waited = (u32)rdcu_wb_i13_wait(0);
}

static void lookalike_case(int change)
{
    machine();
    bios_disk(0, STICK, STICK, S_TWO, 1, I_NONE);
    usb_disk(0, STICK, S_TWO);
    match_all();
    sec0[0][12] = 2;                        /* boot code with a BPB's three bytes */
    sec0[0][16] = 2;
    now_ms = 5000;
    place_known = 1;
    place_port = 1;
    place_route = 0;
    slot_up();
    rdcu_wb_win_note();
    check(wbd[0].noted == 1, "16: look-alike table: noted");
    bios_gone(&sd[0]);
    if (change) img[0][700][0x27] ^= 1;
    rdcu_wb_win_back(1);
    waited = 9;
    on_read = peek_wait;
    rdcu_bios_match(&sd[0].b);
    on_read = 0;
    check(waited == 1, "16: a call waits while the sectors are read");
    check(rdcu_wb_i13_wait(0) == 0, "16: no wait once judged");
    check((bd[0].state == BS_SERVED) == !change, "16: look-alike table: its volumes compared");
    wb_refind = NULL;
    memset(wbd, 0, sizeof(wbd));
}

/* a disk whose later extended boot record cannot be read, its sector 0 looking like a
   volume's: not noted */
static void partial_case(void)
{
    machine();
    bios_disk(0, STICK, STICK, S_EXT, 1, I_NONE);
    usb_disk(0, STICK, S_EXT);
    match_all();
    sec0[0][0] = 0xEB;
    sec0[0][12] = 2;
    sec0[0][13] = 4;
    sec0[0][14] = 1;
    sec0[0][16] = 2;
    sec0[0][19] = 1;
    sec0[0][21] = 0xF8;
    now_ms = 5000;
    place_known = 1;
    slot_up();
    fail_lba = 600;
    rdcu_wb_win_note();
    check(wbd[0].noted == 0, "16: a partition table read in part: not noted");
    fail_lba = 0xFFFFFFFFUL;
    memset(wbd, 0, sizeof(wbd));
}

/* bytes where a table would be that are no entry, as a whole-disk volume's boot code can
   have: the sector they point at is not compared */
static void code_bytes_case(int nosig)
{
    machine();
    bios_disk(0, STICK, STICK, S_TWO, 1, I_NONE);
    usb_disk(0, STICK, S_TWO);
    match_all();
    sec0[0][0] = 0xEB;
    sec0[0][12] = 2;
    sec0[0][13] = 4;
    sec0[0][14] = 1;
    sec0[0][16] = 2;
    sec0[0][19] = 1;
    sec0[0][21] = 0xF8;
    sec0[0][446] = sec0[0][446 + 2 * 16] = 0x13;       /* no entry's status byte */
    if (nosig) sec0[0][510] = sec0[0][511] = 0;
    now_ms = 5000;
    place_known = 1;
    place_port = 1;
    place_route = 0;
    slot_up();
    rdcu_wb_win_note();
    check(wbd[0].noted == 1, "16: bytes that are no entry: noted");
    bios_gone(&sd[0]);
    img[0][700][5] ^= 1;
    rdcu_wb_win_back(1);
    rdcu_bios_match(&sd[0].b);
    check(bd[0].state == BS_SERVED, "16: the sector they point at written: served again");
    wb_refind = NULL;
    memset(wbd, 0, sizeof(wbd));
}

/* another stop while the returning disk is read: the number is not given back */
static void forget_case(void)
{
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    match_all();
    now_ms = 5000;
    place_known = 1;
    place_port = 1;
    place_route = 0;
    slot_up();
    rdcu_wb_win_note();
    bios_gone(&sd[0]);
    rdcu_wb_win_back(1);
    on_read = rdcu_wb_win_forget;
    rdcu_bios_match(&sd[0].b);
    on_read = NULL;
    check(bd[0].state == BS_AWAY, "16: a stop while the disk is read: not served");
    wb_refind = NULL;
    memset(wbd, 0, sizeof(wbd));
}

/* the walk of the tables stops reading once the marks' time is up */
static void walk_case(void)
{
    machine();
    bios_disk(0, STICK, STICK, S_EXT, 1, I_NONE);
    usb_disk(0, STICK, S_EXT);
    match_all();
    place_known = 1;
    slot_up();
    reads = 0;
    read_ms = WIN_NOTE_MS / 5;
    rdcu_wb_win_note();
    read_ms = 0;
    check(wbd[0].noted == 0 && reads == 5, "16: no extended table read past the marks' time");
    reads = 0;
    read_ms = WIN_NOTE_MS;
    rdcu_wb_win_note();
    read_ms = 0;
    check(wbd[0].noted == 0 && reads == 1, "16: no partition's sector read past the marks' time");
    reads = 0;
    read_ms = WIN_NOTE_MS / 3;          /* up with wb_mark's third and last read */
    rdcu_wb_win_note();
    read_ms = 0;
    check(wbd[0].noted == 0 && reads == 3, "16: sector 0 not read again past the marks' time");
    memset(wbd, 0, sizeof(wbd));
}

static void kept_cases(void)
{
    int i;
    for (i = 0; i < 7; i++) {
        machine();
        bios_disk(0, STICK, STICK, S_MBR, 1, I_NONE);
        usb_disk(0, STICK, S_MBR);
        match_all();
        slot_up();
        switch (i) {
        case 1: slots[0].Present = 0; break;
        case 2: slots[0].MediaReady = 0; break;
        case 3: slots[0].MediaGen++; break;
        case 4: slots[0].Identity++; break;
        case 5: sd[0].lost = 1; break;
        case 6: bios_gone(&sd[0]); break;
        }
        check(rdcu_bios_kept() == (i == 0), "16: kept: only a served disk whose slot holds it still");
    }
}

static void refind_cases(void)
{
    int w;
    for (w = W_NONE; w < W_N; w++) refind_case(w, S_TWO, w <= W_STAMP);
    refind_case(W_FILES, S_BLANK, 1);
    for (w = V_NONE; w < V_N; w++) win_case(w, w <= V_FILES);
    kept_cases();
    logical_case(0);
    logical_case(1);
    logical_case(2);
    slow_whole_case();
    lookalike_case(0);
    lookalike_case(1);
    partial_case();
    walk_case();
    forget_case();
    code_bytes_case(0);
    code_bytes_case(1);        /* a volume without 55 AA is one too */
}

/* design record 0052, section 13, point 0: the PCI location of every valid
   EDD 3.0 path kept, whatever its interface, for the NVMe survey */
static void path_tests(void)
{
    u32 pci = 0x55;
    machine();
    edd_loc = 0x0310;
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    edd_loc = 0x0420;
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    edd_loc = 0x0500;
    bios_disk(2, IDE, IDE, S_MBR, 1, I_BADSUM);
    edd_loc = 0;
    check(rdcu_bios_path(0, &pci) && pci == 0x0310 + 1, "path: an ATA disk's PCI location kept");
    check(rdcu_bios_path(1, &pci) && pci == 0x0420 + 1, "path: a USB disk's PCI location kept");
    check(rdcu_bios_path(2, &pci) && pci == 0, "path: a path not valid gives none");
    check(!rdcu_bios_path(3, &pci) && !rdcu_bios_path(CB_MAXBIOS, &pci), "path: a disk not read is not");
    edd_isa = 1;
    bios_disk(3, IDE, IDE, S_MBR, 1, I_ATA);
    edd_isa = 0;
    check(rdcu_bios_path(3, &pci) && pci == 0, "path: a host bus that is not PCI gives none");
    bios_disk(4, IDE, IDE, S_MBR, 1, I_NONE);
    check(!rdcu_bios_path(4, &pci), "path: a disk whose EDD answer was not read is not read");
    bin.n08 = 9;
    bin.n08_ok = 1;
    check(rdcu_bios_count(&pci) && pci == 9, "count: INT 13h 08h's count before the shell's clamp");
    bin.n08_ok = 0;
    check(!rdcu_bios_count(&pci), "count: a failed 08h gives none");
    bin.n08_ok = 1;
    rdcu_mode = RDCU_MODE_BOOT;
    check(!rdcu_bios_count(&pci), "count: none in mode 2");
    rdcu_mode = RDCU_MODE_DOS;
}

/* design record 0002, section 4.55: what may not be on a disk, walked over the slots. The
   table is rdculost.c's and the slots' questions and watch are rdcubm.c's */
static void lost_new(void)
{
    machine();
    memset(sd, 0, sizeof(sd));
    memset(marks, 0, sizeof(marks));
    memset(core_known, 0, sizeof(core_known));
    memset(core_dirty, 0, sizeof(core_dirty));
    unnamed = 0;
}

/* a write to the slot's disk, made or failed */
static void wrote(int slot, int failed) { blk_lost_note(&sd[slot].b, 8, 16, failed); }

/* the disk marked in one slot comes back in another: what: 0 a higher slot, 1 a lower one,
   2 a lower one within one pass of the watch, 3 asked before the new slot has its disk */
static void moved_case(int what)
{
    SDEV a, b, c;
    lost_new();
    b = arrive(0x222, STICK, S_MBR);
    a = arrive(0x111, STICK, S_MBR2);
    if (what == 0) {                        /* a in the lower slot, b above it */
        SDEV x = a;
        a = b;
        b = x;
        slots[a.slot].Identity = 0x111;
        slots[b.slot].Identity = 0x222;
    }
    rdcu_stor_watch();
    wrote(a.slot, 1);
    stor_detach(&b);
    if (what != 2) {
        stor_detach(&a);
        rdcu_stor_watch();
    }
    if (what != 2) {
        c = arrive(0x333, STICK, S_MBR);    /* another drive in the slot a left */
        if (c.slot == a.slot) {
            rdcu_stor_watch();
            check(!rdcu_slot_lost(c.slot), "4.55: another drive in the slot takes nothing");
        }
        slots[c.slot].Present = 0;
    }
    slots[a.slot].Present = 0;
    c = b;                                  /* the slot b left, and a comes to it */
    slots[c.slot].Present = slots[c.slot].MediaReady = 1;
    slots[c.slot].Identity = 0x111;
    slots[c.slot].LastLba = STICK - 1;
    slots[c.slot].MediaGen++;
    check(c.slot != a.slot && (what == 0 ? c.slot > a.slot : c.slot < a.slot), "4.55: the case's slots");
    if (what != 3) rdcu_stor_watch();
    check(rdcu_slot_lost(c.slot), "4.55: the disk's mark is asked for where it is now");
    check(!rdcu_slot_lost(c.slot) && !blk_lost_has(0x111, 0, (u64)STICK, 512), "4.55: told once, nowhere else");
}

static void size_case(void)
{
    SDEV a;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    wrote(a.slot, 1);
    slots[a.slot].LastLba++;                /* a disk of another size, the same identity */
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    check(!rdcu_slot_lost(a.slot), "4.55: a disk of another size takes nothing");
    wrote(a.slot, 1);
    slots[a.slot].MediaReady = 0;           /* no medium: the size it last had */
    rdcu_stor_watch();
    check(rdcu_slot_lost(a.slot), "4.55: with no medium, the last disk's");
    check(blk_lost_has(0x111, 0, (u64)STICK, 512), "4.55: and no other size's");
    slots[a.slot].MediaReady = 1;
    slots[a.slot].LastLba--;
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    check(rdcu_slot_lost(a.slot), "4.55: the first disk back hears its own");
}

/* a disk of as many sectors of another size; and a slot that never had a medium */
static void ssize_case(void)
{
    SDEV a, b;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    wrote(a.slot, 1);
    slots[a.slot].BlockSize = 4096;
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    check(!rdcu_slot_lost(a.slot), "4.55: a disk of another sector size takes nothing");
    b = arrive(0x222, STICK, S_MBR);
    slots[b.slot].Identity = 0x111;         /* the marked disk's identity, no medium read */
    slots[b.slot].MediaReady = 0;
    rdcu_stor_watch();
    check(!rdcu_slot_lost(b.slot), "4.55: a slot that never had a medium takes no mark");
    blk_lost_unheard();
    check(!rdcu_slot_lost(b.slot) && blk_lost_has(0x111, 0, (u64)STICK, 512), "4.55: nor makes one");
    {
        u32 k, k2, ss, n, held = 0;
        u64 sec;
        for (n = 0; n < BLK_MARKS; n++) held += blk_lost_row(n, &k, &k2, &sec, &ss);
        check(held == 1, "4.55: the marked disk's is the only one");
    }
    slots[a.slot].BlockSize = 512;
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    check(rdcu_slot_lost(a.slot), "4.55: the marked disk hears it");
}

static u32 marks_held(void)
{
    u32 k, k2, ss, n, held = 0;
    u64 sec;
    for (n = 0; n < BLK_MARKS; n++) held += blk_lost_row(n, &k, &k2, &sec, &ss);
    return held;
}

/* a slot used again: the last disk's size is forgotten with its device */
static void reused_case(int what)
{
    SDEV a;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    wrote(a.slot, 1);
    stor_detach(&a);
    rdcu_stor_watch();
    /* another device, or the same one again: an empty reader in that slot */
    slots[a.slot].Present = 1;
    slots[a.slot].DevIndex = 0;
    slots[a.slot].MediaReady = 0;
    slots[a.slot].MediaGen++;
    if (what) slots[a.slot].Identity = 0x222;
    rdcu_stor_watch();
    unnamed = 0xFFFFFF;
    check(!rdcu_slot_lost(a.slot), what ? "4.55: an empty one of another identity takes nothing, the flag included"
                                        : "4.55: a device come anew with no medium takes nothing, the flag included");
    check(marks_held() == 1 && unnamed == 0xFFFFFF, "4.55: the mark and the flag are still there");
    unnamed = 0;
    blk_lost_unheard();
    check(marks_held() == 1 && !unnamed && blk_lost_has(0x111, 0, (u64)STICK, 512), "4.55: and nothing is made of it");
}

/* a unit stopped for its removal is not present and still its device's: the size stands */
static void stopped_case(void)
{
    SDEV a;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    wrote(a.slot, 1);
    slots[a.slot].Present = slots[a.slot].MediaReady = 0;
    rdcu_stor_watch();
    check(rdcu_slot_lost(a.slot), "4.55: a stopped unit's mark is still asked for");
}

/* record 0051, section 6: the units given up while the boot group is offered to Windows.
   What the storage core knows of each disk is marked by that disk, never told of the next */
static void units_off_case(void)
{
    SDEV a, b;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    core_dirty[a.slot] = 1;
    rdcu_wb_units_off();
    check(!sd[a.slot].reg && blk_lost_has(0x111, 0, (u64)STICK, 512) && !core_dirty[a.slot],
          "4.55: a unit given up for Windows: its loss marked first");
    stor_detach(&a);
    rdcu_wb_units_on();
    b = arrive(0x222, STICK, S_MBR);
    rdcu_stor_watch();
    check(b.slot == a.slot && sd[b.slot].reg && !rdcu_slot_lost(b.slot) && blk_lost_has(0x111, 0, (u64)STICK, 512),
          "4.55: another disk in the slot after: not told the first one's loss");
}

/* what the storage core knows was lost goes into the marks, by the disk that had it */
static void core_case(void)
{
    SDEV a, b;
    u32 i;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    b = arrive(0x222, STICK, S_MBR);
    rdcu_stor_watch();
    core_dirty[a.slot] = 1;
    rdcu_stor_watch();
    check(!marks_held() && core_dirty[a.slot], "4.55: writes not flushed of a disk still served are no loss");
    core_known[a.slot] = 1;
    rdcu_stor_watch();
    check(blk_lost_has(0x111, 0, (u64)STICK, 512) && marks_held() == 1, "4.55: a loss known by now is marked while the disk stays");
    check(rdcu_slot_lost(a.slot) && !rdcu_slot_lost(a.slot), "4.55: and told once");
    core_known[a.slot] = 1;
    check(rdcu_slot_lost(a.slot) && !rdcu_slot_lost(a.slot), "4.55: known since the last pass: told by the question itself");

    /* another device has the slot by the next pass, with the same index and present */
    core_dirty[a.slot] = 1;
    slots[a.slot].Identity = 0x333;
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    check(blk_lost_has(0x111, 0, (u64)STICK, 512) && !blk_lost_has(0x333, 0, (u64)STICK, 512) && marks_held() == 1,
          "4.55: another device in the slot by the next pass: the loss is the first one's");
    check(!rdcu_slot_lost(a.slot), "4.55: and not told of the other");

    /* a slot with no disk of ours is not asked: its record stays */
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    b = arrive(0x222, STICK, S_MBR);
    rdcu_stor_watch();
    stor_detach(&b);
    rdcu_stor_watch();
    core_known[b.slot] = 1;
    rdcu_stor_watch();
    rdcu_stor_losses();
    check(!marks_held() && core_known[b.slot], "4.55: a slot with no disk served makes no mark");
    core_known[b.slot] = 0;

    /* every disk before a hand-over: nothing is watched for it */
    b = arrive(0x222, STICK, S_MBR);
    rdcu_stor_watch();
    core_dirty[a.slot] = core_known[b.slot] = 1;
    rdcu_stor_losses();
    check(blk_lost_has(0x111, 0, (u64)STICK, 512) && blk_lost_has(0x222, 0, (u64)STICK, 512), "4.55: every disk's loss before a hand-over");

    /* a removal that failed has told it, the core's record included */
    core_known[a.slot] = core_dirty[a.slot] = 1;
    rdcu_slot_failed(a.slot);
    check(blk_lost_has(0x111, 0, (u64)STICK, 512), "4.55: a failed removal: marked before anybody is answered");
    rdcu_slot_told();
    check(!blk_lost_has(0x111, 0, (u64)STICK, 512) && !core_known[a.slot] && !core_dirty[a.slot] &&
          blk_lost_has(0x222, 0, (u64)STICK, 512), "4.55: told by a failed removal: this disk's alone, whole");
    /* another disk in the slot before the answer: the failed one's mark is told, not its own */
    core_dirty[a.slot] = 1;
    rdcu_slot_failed(a.slot);
    slots[a.slot].LastLba = 2 * STICK - 1;
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    check(sd[a.slot].reg && sd[a.slot].b.sectors == 2 * (u64)STICK, "4.55: another card in the slot");
    wrote(a.slot, 1);
    rdcu_slot_told();
    check(!blk_lost_has(0x111, 0, (u64)STICK, 512) && blk_lost_has(0x111, 0, 2 * (u64)STICK, 512), "4.55: the answer tells the failed disk's loss, not the new one's");
    check(rdcu_slot_lost(a.slot) && !rdcu_slot_lost(a.slot), "4.55: whose own is told by its removal");
    /* it goes before the answer: owed to its next removal */
    core_dirty[a.slot] = 1;
    rdcu_slot_failed(a.slot);
    stor_detach(&a);
    rdcu_stor_watch();
    check(blk_lost_has(0x111, 0, 2 * (u64)STICK, 512), "4.55: it went before the answer: still owed");
    blk_lost_take(0x111, 0, 2 * (u64)STICK, 512);
    for (i = 0; i < SCSI_MAX_SLOTS; i++) sd[i].b.sectors = 0;
    rdcu_slot_failed(a.slot);
    rdcu_slot_told();
    check(marks_held() == 1, "4.55: a slot that had no disk has nothing told");

    /* a flush tells a mark once, and leaves it to the removal */
    check(!blk_lost_flush(0x111, 0, (u64)STICK, 512) && marks_held() == 1, "4.55: a flush of a disk with no mark");
    check(blk_lost_flush(0x222, 0, (u64)STICK, 512) && !blk_lost_flush(0x222, 0, (u64)STICK, 512), "4.55: a flush tells it once");
    blk_lost_set(0x222, 0, (u64)STICK, 512);
    check(blk_lost_flush(0x222, 0, (u64)STICK, 512), "4.55: and a newer loss again");
    wrote(b.slot, 0);
    check(!blk_lost_flush(0x222, 0, (u64)STICK, 512), "4.55: a write made is no loss");
    sd[b.slot].b.sectors = STICK;
    wrote(b.slot, 1);
    check(blk_lost_flush(0x222, 0, (u64)STICK, 512), "4.55: a failed write is");
    check(blk_lost_take(0x222, 0, (u64)STICK, 512) && !marks_held(), "4.55: the removal tells it all the same");
}

/* two sticks that cannot be told apart share the mark */
static void equal_case(void)
{
    SDEV a, b;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    b = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    wrote(a.slot, 1);
    check(rdcu_slot_lost(b.slot) && !rdcu_slot_lost(a.slot), "4.55: equal disks: one refusal, whichever is asked");
    blk_lost_unheard();
    check(rdcu_slot_lost(a.slot), "4.55: an answer nobody got is told again");
    blk_lost_heard();
    blk_lost_unheard();
    check(!rdcu_slot_lost(a.slot) && !rdcu_slot_lost(b.slot), "4.55: one that was heard is not");
}

/* record 0002, section 4.55's table: the rows a slot's disk goes through */
static void table_case(void)
{
    SDEV a;
    RDHO_LOST t;
    u32 i;
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    check(!rdcu_slot_spent(a.slot), "4.55: nothing told: a failed flush is news");
    wrote(a.slot, 1);
    core_dirty[a.slot] = 1;
    check(rdcu_slot_lost(a.slot) && rdcu_slot_spent(a.slot) && !core_dirty[a.slot], "4.55: told, with what was not flushed: a failed flush is no news");
    core_dirty[a.slot] = 1;
    check(!rdcu_slot_spent(a.slot), "4.55: written since, by any way: it is");
    core_dirty[a.slot] = 0;
    stor_detach(&a);
    rdcu_stor_watch();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    check(!rdcu_slot_spent(a.slot), "4.55: a disk come anew starts again");

    /* the card is changed between a failure and the word that nobody got it */
    lost_new();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    blk_lost_heard();
    core_dirty[a.slot] = 1;
    rdcu_slot_failed(a.slot);
    rdcu_slot_told();
    slots[a.slot].LastLba = 2 * STICK - 1;
    slots[a.slot].MediaGen++;
    rdcu_stor_watch();
    blk_lost_unheard();
    check(!rdcu_slot_lost(a.slot) && blk_lost_has(0x111, 0, (u64)STICK, 512), "4.55: nobody got it: owed to the card that failed, not to the new one");
    /* an answer waits for its hearer: a place told gives way, and only when no other is free */
    lost_new();
    blk_lost_set(1, 0, 100, 512);
    blk_lost_take(1, 0, 100, 512);
    for (i = 2; i < 2 + BLK_MARKS - 1; i++) blk_lost_set(i, 0, 100, 512);
    blk_lost_unheard();
    check(blk_lost_has(1, 0, 100, 512) && marks_held() == BLK_MARKS && !unnamed, "4.55: a free place before one told");
    blk_lost_take(1, 0, 100, 512);
    blk_lost_set(99, 0, 100, 512);
    check(marks_held() == BLK_MARKS && !unnamed, "4.55: one told before a loss past the table");
    blk_lost_set(98, 0, 100, 512);
    check(unnamed && blk_lost_take(98, 0, 100, 512) && !unnamed, "4.55: past the table, told");
    blk_lost_unheard();
    check(unnamed && blk_lost_take(98, 0, 100, 512), "4.55: and owed again");
    blk_lost_heard();
    blk_lost_unheard();
    check(!unnamed, "4.55: heard: not");
    lost_new();
    blk_lost_set(1, 0, 0, 512);
    check(!marks_held() && !unnamed, "4.55: no mark of a disk whose size is not known");

    /* through Windows and back: a mark a flush has told is told by no other flush */
    lost_new();
    blk_lost_set(1, 0, 100, 512);
    blk_lost_set(2, 0, 100, 4096);
    blk_lost_flush(2, 0, 100, 4096);
    blk_lost_set(3, 0, 100, 512);
    blk_lost_take(3, 0, 100, 512);
    {   /* design record 0063, section 2.4: disks past 2^32 blocks, whose last blocks agree in their low 32 bits */
        static const u64 big[4] = { (u64)1 << 32, 6000000000UI64, 6000000000UI64 + ((u64)1 << 32), (u64)1 << 40 };
        int k, ok = 1;
        for (k = 0; k < 4; k++) blk_lost_set(4, 0, big[k], k == 3 ? 4096 : 512);
        blk_lost_flush(4, 0, big[2], 512);
        for (k = 0; k < 2; k++) {
            lost_to_tables(&t);
            blk_lost_reset(0);
            lost_from_tables(&t);
        }
        ok = !blk_lost_has(4, 0, 6000000000UI64 - ((u64)1 << 32), 512) && !blk_lost_flush(4, 0, big[2], 512) &&
             blk_lost_flush(4, 0, big[1], 512);
        for (k = 0; k < 4; k++) ok &= blk_lost_take(4, 0, big[k], k == 3 ? 4096 : 512);
        check(ok, "4.55: the hand-over keeps the marks of disks past 2^32 blocks apart");
    }
    for (i = 0; i < 2; i++) {
        lost_to_tables(&t);
        blk_lost_reset(0);
        lost_from_tables(&t);
    }
    check(marks_held() == 2 && !blk_lost_flush(2, 0, 100, 4096) && blk_lost_flush(1, 0, 100, 512) &&
          blk_lost_take(2, 0, 100, 4096) && blk_lost_take(1, 0, 100, 512), "4.55: the hand-over keeps who was told");
    blk_lost_heard();
}

static void full_case(void)
{
    SDEV a, b;
    u32 i;
    int held = 1;
    lost_new();
    for (i = 0; i < BLK_MARKS; i++) blk_lost_set(0x1000 + i, 0, 100, 512);
    a = arrive(0x111, STICK, S_MBR2);
    b = arrive(0x222, STICK, S_MBR);
    rdcu_stor_watch();
    wrote(b.slot, 0);
    check(!rdcu_slot_lost(b.slot), "4.55: a full table: nothing said while nothing more is lost");
    wrote(a.slot, 1);
    for (i = 0; i < BLK_MARKS; i++) held &= blk_lost_has(0x1000 + i, 0, 100, 512);
    check(held, "4.55: no mark is given up for room");
    stor_detach(&a);
    stor_detach(&b);
    rdcu_stor_watch();
    a = arrive(0x333, STICK, S_MBR);
    rdcu_stor_watch();
    check(!rdcu_slot_lost(a.slot), "4.55: the loss past the table is not told of another disk");
    wrote(a.slot, 0);
    check(!rdcu_slot_lost(a.slot), "4.55: nor once that one is written");
    stor_detach(&a);
    rdcu_stor_watch();
    a = arrive(0x111, STICK, S_MBR2);
    rdcu_stor_watch();
    check(rdcu_slot_lost(a.slot) && !rdcu_slot_lost(a.slot), "4.55: the disk past the table hears it, once");
    /* two past the table, of two bits */
    blk_lost_set(0x111, 0, (u64)STICK, 512);
    blk_lost_set(0x222, 0, (u64)STICK, 512);
    check(blk_lost_take(0x222, 0, (u64)STICK, 512) && blk_lost_take(0x111, 0, (u64)STICK, 512) &&
          !blk_lost_take(0x222, 0, (u64)STICK, 512) && !blk_lost_take(0x111, 0, (u64)STICK, 512),
          "4.55: two disks past the table, each told once");
    /* every place in the word that goes over a hand-over is used, and no other */
    unnamed = 0;
    for (i = 0; i < 4096; i++) blk_lost_set(0x1234567 * i, i, (u64)i + 1, 512);
    check(unnamed == 0xFFFFFF, "4.55: the losses past the table take 24 bits");
}

static int synced;
static void sync_hook(void)
{
    synced++;
    blk_lost_set(0x555, 0, 100, 512);
}

/* a hand-over's word is taken before the marks are read or made */
static void word_case(void)
{
    lost_new();
    blk_lost_sync = sync_hook;
    synced = 0;
    check(blk_lost_take(0x555, 0, 100, 512) && synced == 1, "4.55: the host's word taken first, once");
    blk_lost_sync = 0;
}

/* design record 0063, section 2.2: a disk past 2^32 blocks the BIOS numbers with the same count
   and sectors: not matched, and the BIOS disk "not ready" as before its size was known */
static void past_case(void)
{
    u64 n = 6000000000UI64;
    int i;
    machine();
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    bd[1].secs_lo = (u32)n;
    bd[1].secs_hi = (u32)(n >> 32);
    arrive(0x7001, STICK, S_MBR);
    last_is(0, n - 1);
    rdcu_stor_watch();
    check(sd[0].reg && sd[0].b.sectors == n, "past 2 TB: registered with all its blocks");
    match_all();
    check(bd[1].state != BS_SERVED && sd[0].bios == -1 && sd[0].b.shared == 0, "past 2 TB: serves no BIOS disk");
    blk_unregister(&sd[0].b);
    /* a smaller disk with the same first sectors beside it is not taken for the BIOS's: both match */
    machine();
    bios_disk(1, 0, STICK, S_MBR, 1, I_USB);
    arrive(0x7001, STICK, S_MBR);
    last_is(0, n - 1);
    arrive(0x7002, STICK, S_MBR);
    rdcu_stor_watch();
    match_all();
    check(bd[1].state != BS_SERVED && sd[1].bios == -1 && i13mem[1] == 2, "past 2 TB: a smaller look-alike does not serve its BIOS disk");
    blk_unregister(&sd[0].b);
    blk_unregister(&sd[1].b);
    /* a BIOS whose count stops at 32 bits, and a disk of just that count beside the larger one */
    for (i = 0; i < 2; i++) {
        machine();
        bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
        bd[1].secs_lo = i ? 0xFFFFFFFFUL : 0;
        bd[1].secs_hi = i ? 0 : 1;
        arrive(0x7001, STICK, S_MBR);
        last_is(0, n - 1);
        arrive(0x7002, STICK, S_MBR);
        last_is(1, i ? 0xFFFFFFFEUL : 0xFFFFFFFFUL);
        rdcu_stor_watch();
        match_all();
        check(bd[1].state != BS_SERVED && sd[1].bios == -1 && i13mem[1] == 2,
              "past 2 TB, the BIOS's count cut: a disk of just that count does not serve it");
        blk_unregister(&sd[0].b);
        blk_unregister(&sd[1].b);
    }
    /* RDCUBOOT, whose count of the larger disk stops there: the disk DOS started from is served */
    machine();
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    bd[1].secs_lo = 0;
    bd[1].secs_hi = 1;
    arrive(0x7001, STICK, S_MBR);
    last_is(0, n - 1);
    rdcu_stor_watch();
    match_all();
    check(bd[1].state == BS_SERVED && sd[0].bios == 1, "past 2 TB, the count cut: the one disk that matches serves it");
    blk_unregister(&sd[0].b);
    /* a BIOS that gives no count: not matched either; and 2^32 blocks exactly, matched as ever */
    for (i = 0; i < 2; i++) {
        machine();
        bios_disk(1, i ? STICK : 0, STICK, S_MBR, 1, I_USB);
        if (i) bd[1].secs_lo = 0, bd[1].secs_hi = 1;
        arrive(0x7001, STICK, S_MBR);
        last_is(0, i ? 0xFFFFFFFFUL : n - 1);
        rdcu_stor_watch();
        match_all();
        check((bd[1].state == BS_SERVED) == i, i ? "2^32 blocks: serves its BIOS disk" : "past 2 TB, the BIOS's count not known: serves no BIOS disk");
        blk_unregister(&sd[0].b);
    }
}

int main(void)
{
    path_tests();
    {
        int w;
        for (w = 0; w < 4; w++) moved_case(w);
    }
    size_case();
    past_case();
    ssize_case();
    reused_case(0);
    reused_case(1);
    stopped_case();
    core_case();
    units_off_case();
    equal_case();
    table_case();
    full_case();
    word_case();
    /* 1. a blank stick the BIOS numbered: matched on its count and its all-zero sector */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].nosig == 1 && bd[1].n == 1, "1: the blank BIOS disk recorded by sector 0 alone, no signature");
    check(bd[1].state == BS_SERVED && sd[0].bios == 1 && i13mem[1] == 2, "1: the blank stick serves BIOS disk 81h");
    check(sd[0].b.shared == 2, "1: the disk knows it is 81h");
    check(bd[0].state == BS_NONE && i13mem[0] == 0, "1: the IDE disk left to the BIOS");
    check(strstr(logbuf, "BIOS disk 81h is slot 0") != NULL, "1: the log says 81h is served");
    {
        u32 low = 0, high = 0;
        sd[0].b.present = 1;
        i13cache.sectors[1] = 0xFEDCBA98UL;
        i13cache.sectors_hi[1] = 0x12345678UL;
        check(rdcu_stor_bios_disk(1, &low, &high) == &sd[0].b &&
              low == 0xFEDCBA98UL && high == 0x12345678UL,
              "hand-over reads both resident INT 13h capacity dwords");
        check(rdcu_stor_bios_disk(0, &low, &high) == NULL &&
              rdcu_stor_bios_disk(CB_MAXBIOS, &low, &high) == NULL,
              "hand-over excludes BIOS-owned and out-of-range numbers");
        bd[1].state = BS_AMBIGUOUS;
        check(rdcu_stor_bios_disk(1, &low, &high) == NULL,
              "hand-over excludes reserved ambiguous numbers");
        bd[1].state = BS_SERVED;
        bios_gone(&sd[0]);
        check(i13mem[1] == 2 && rdcu_stor_bios_disk(1, &low, &high) == NULL,
              "hand-over excludes a reserved number after its disk departs");
    }

    /* 1b. the blank BIOS disk matched among two disks, the other one written */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_NOSIG);
    usb_disk(3, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_SERVED && sd[3].bios == 1 && sd[0].bios == -1, "1b: the blank stick, not the written one, serves 81h");

    /* 1c. a written first sector with no signature: matched by its own CRC-32 */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_NOSIG, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    usb_disk(1, STICK, S_NOSIG);
    match_all();
    check(bd[1].state == BS_SERVED && sd[1].bios == 1 && sd[0].bios == -1, "1c: the stick with that sector serves 81h");

    /* 2. two equal blank sticks, both numbered by the BIOS: neither served */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    bios_disk(2, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    usb_disk(1, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_NONE && bd[2].state == BS_NONE, "2: neither blank BIOS disk matched");
    check(i13mem[1] == 0 && i13mem[2] == 0, "2: neither BIOS number taken by the INT 13h map");
    check(sd[0].bios == -1 && sd[1].bios == -1, "2: neither stick serves a BIOS disk");
    check(strstr(logbuf, "BIOS disk 81h: no boot signature, and another BIOS disk") != NULL, "2: the log says why");

    /* 2b. one numbered by the BIOS, two equal blank disks attached: not served, not ambiguous */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    usb_disk(1, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_NONE && i13mem[1] == 0, "2b: two candidates: left to the BIOS, the map untouched");
    check(sd[0].bios == -1 && sd[1].bios == -1, "2b: neither stick serves 81h");
    check(strstr(logbuf, "2 disks match it") != NULL, "2b: the log says two disks match");

    /* 3. an IDE disk with the stick's count: the blank stick refused */
    machine();
    bios_disk(0, STICK, STICK, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_NONE && i13mem[1] == 0 && sd[0].bios == -1, "3: an IDE disk of the same count: 81h not matched");

    /* 3b. a blank IDE disk and a blank stick of one count: neither taken for the other */
    machine();
    bios_disk(0, STICK, STICK, S_BLANK, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[0].state == BS_NONE && bd[1].state == BS_NONE && sd[0].bios == -1, "3b: two blank BIOS disks of one count: neither matched");

    /* 3c. an IDE disk with no 48h count whose CHS fits within the stick's count */
    machine();
    bios_disk(0, 0, STICK - 1008, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_NONE && sd[0].bios == -1, "3c: another BIOS disk whose count cannot be told: 81h not matched");

    /* 3d. the same, the CHS larger than the stick: it cannot be the stick's count */
    machine();
    bios_disk(0, 0, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_SERVED && sd[0].bios == 1, "3d: the other disk's CHS beyond the count: 81h matched");

    /* 3e. a BIOS disk whose sector 0 the BIOS failed still counts */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 0, I_USB);
    bios_disk(2, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].bad && bd[1].state == BS_NONE, "3e: the BIOS disk not read is not matched");
    check(bd[2].state == BS_NONE && sd[0].bios == -1, "3e: a BIOS disk not read, of the same count: 82h not matched");

    /* 4. a signed disk: matched as before, whatever the other counts */
    machine();
    bios_disk(0, STICK, STICK, S_MBR2, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(bd[1].nosig == 0 && bd[1].state == BS_SERVED && sd[0].bios == 1 && i13mem[1] == 2,
          "4: a signed stick serves 81h beside an IDE disk of its count");
    check(strstr(logbuf, "no boot signature") == NULL, "4: nothing said of a signature");

    /* 4b. a signed disk with no 48h count, matched by its CHS as before */
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, 0, STICK - 1008, S_MBR, 1, I_USB);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(bd[1].state == BS_SERVED && sd[0].bios == 1, "4b: a signed stick with no 48h count served by its CHS");

    /* 4c. two signed clones: ambiguous, answered "not ready", as before */
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_USB);
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    match_all();
    check(bd[1].state == BS_AMBIGUOUS && i13mem[1] == 2 && sd[0].bios == -1 && sd[1].bios == -1,
          "4c: two signed clones: ambiguous, the map takes 81h");

    /* 4d. a signed stick and a blank stick, both numbered: each served by its own */
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_ATA);
    bios_disk(1, 65536UL, 65536UL, S_MBR, 1, I_USB);
    bios_disk(2, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    usb_disk(1, 65536UL, S_MBR);
    match_all();
    check(bd[1].state == BS_SERVED && sd[1].bios == 1, "4d: the signed stick serves 81h");
    check(bd[2].state == BS_SERVED && sd[0].bios == 2, "4d: the blank stick serves 82h");

    /* 5. a blank BIOS disk with no 48h count: refused */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, 0, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].state == BS_NONE && sd[0].bios == -1 && i13mem[1] == 0, "5: no count from the BIOS: 81h not matched");

    /* 6. a blank BIOS disk and a blank stick of another count: not matched */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB);
    usb_disk(0, STICK * 2, S_BLANK);
    match_all();
    check(bd[1].state == BS_NONE && sd[0].bios == -1, "6: another count: 81h not matched");

    /* 7. the stick served at boot unplugged and plugged again (question 407): not served,
       whatever it holds, the number's calls kept; nor the next one, nor at a second look */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_MBR2, 1, I_USB);
    usb_disk(0, STICK, S_MBR2);
    match_all();
    check(bd[1].state == BS_SERVED && sd[0].bios == 1, "7: served");
    bios_gone(&sd[0]);
    check(bd[1].s == NULL && bd[1].state == BS_AWAY && sd[0].bios == -1 && i13mem[1] == 2, "7: the disk gone, its number kept");
    usb_disk(2, STICK, S_MBR2);
    sd[2].b.key = 0x1000;
    rdcu_bios_match(&sd[2].b);
    check(bd[1].s == NULL && sd[2].bios == -1 && sd[2].b.shared == 0, "7: plugged again as it was: letters of its own");
    check(strstr(logbuf, "letters of its own") != NULL, "7: the log says so");
    loglen = 0;
    logbuf[0] = 0;
    usb_disk(3, STICK, S_MBR2);
    sd[3].b.key = 0x2000;
    rdcu_bios_match(&sd[3].b);
    check(bd[1].s == NULL && sd[3].bios == -1 && loglen == 0, "7: another disk: nothing said");
    sd[2].bios = -1;
    bios_gone(&sd[2]);
    check(bd[1].state == BS_AWAY, "7: away still");
    bios_gone(&sd[0]);
    check(bd[1].state == BS_AWAY && bd[0].state == BS_NONE, "7: a disk that serves none changes nothing");

    /* 7b. through the slots' watch: registered once, the match made, the disk out and in */
    {
        SDEV a, b, c;
        int n;
        for (n = 0; n < 20; n++) {
            char what[96];
            int away = n != 0 && n != 7 && n != 8 && n != 9 && n != 18, slot = -1, i;
            machine();
            bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
            bios_disk(1, STICK, STICK, S_MBR2, 1, I_USB);
            a = arrive(0x111, STICK, S_MBR2);
            if (n != 6) rdcu_stor_watch();
            switch (n) {
            case 1:                             /* out and in */
            case 6:                             /* the same, never registered between */
                stor_detach(&a);
                a = arrive(0x111, STICK, S_MBR2);
                break;
            case 2:                             /* out, seen out, in */
                stor_detach(&a);
                rdcu_stor_watch();
                a = arrive(0x111, STICK, S_MBR2);
                break;
            case 3:                             /* out, an identical stick takes its slot, in in another */
                stor_detach(&a);
                rdcu_stor_watch();
                b = arrive(0x111, STICK, S_MBR);
                rdcu_stor_watch();
                a = arrive(0x111, STICK, S_MBR2);
                check(b.slot == 0 && a.slot == 1, "7b: the disk returns in another slot");
                break;
            case 4:                             /* out, another stick takes its slot */
                stor_detach(&a);
                b = arrive(0x222, STICK, S_MBR);
                a = arrive(0x111, STICK, S_MBR2);
                check(b.slot == 0 && a.slot == 1, "7b: and with another identity");
                break;
            case 5:                             /* another storage device out, this one in all the time */
                b = arrive(0x222, STICK, S_MBR);
                rdcu_stor_watch();
                stor_detach(&b);
                break;
            case 7:                             /* a device whose configuration was not read: on rdc-usb-core's
                                                   host contract never presented, so nothing is told */
                break;
            case 8:                             /* a keyboard out */
                c.msc = 0;
                c.slot = -1;
                stor_detach(&c);
                break;
            case 9:                             /* another stick in */
                b = arrive(0x222, STICK, S_MBR);
                break;
            case 10:                            /* another medium in the slot */
                slots[0].MediaGen++;
                break;
            case 12:                            /* the medium taken out of its reader, seen; a second reader with it */
            case 13:                            /* the same, not seen by the watch, by the core alone */
            case 14:                            /* the same, the medium's loss seen without a new generation */
                slots[0].MediaReady = 0;
                if (n != 14) slots[0].MediaGen++;
                if (n != 13) rdcu_stor_watch();
                a = arrive(0x222, STICK, S_MBR2);
                check(a.slot == 1 && slots[1].MediaGen == 1, "7b: the second reader's first medium");
                break;
            case 15:                            /* an empty reader's medium came and went before any disk of it */
                b = arrive(0x222, STICK, S_MBR);
                slots[1].MediaReady = 0;
                rdcu_stor_watch();
                slots[1].MediaGen += 2;
                break;
            case 16:                            /* the match's own read shows a change */
                sees = 1;
                break;
            case 17:                            /* and the last of them */
                sees = 2;
                break;
            case 18:                            /* a CD drive's medium changed */
                b = arrive(0x222, STICK, S_MBR);
                slots[1].DeviceType = 5;
                slots[1].MediaGen = 7;
                break;
            case 19:                            /* the watch's last pass came before the core's new generation */
                slots[0].MediaGen++;
                break;
            case 11:                            /* a storage device out that was never given a slot */
                c.msc = 1;
                c.slot = -1;
                stor_detach(&c);
                break;
            }
            if (n != 19) rdcu_stor_watch();
            match_all();
            for (i = 0; i < SCSI_MAX_SLOTS; i++) if (sd[i].bios == 1) slot = i;
            sprintf(what, "7b: case %d: %s", n, away ? "not served, its number answered" : "served");
            check((away ? bd[1].state == BS_AWAY && slot == -1 && i13mem[1] == 2 && bd[1].s == NULL
                   : bd[1].state == BS_SERVED && bd[1].s == &sd[a.slot] && sd[a.slot].bios == 1), what);
            if (away) {
                for (i = 0; i < SCSI_MAX_SLOTS; i++) if (sd[i].b.shared) slot = 99;
                check(slot != 99 && strstr(logbuf, "departure(s) of a storage device or a medium") != NULL, "7b: no disk of it, the log says why");
                loglen = 0;
                logbuf[0] = 0;
                rdcu_bios_match(&sd[a.slot].b);
                check(strstr(logbuf, "letters of its own") != NULL, "7b: and of its identity");
            } else {                            /* and after the match */
                stor_detach(&a);
                a = arrive(0x111, STICK, S_MBR2);
                rdcu_stor_watch();
                check(bd[1].state == BS_AWAY && sd[a.slot].b.shared == 0 && strstr(logbuf, "letters of its own"),
                      "7b: out and in between two looks: away");
            }
        }
    }

    /* 8. question 340: a blank IDE disk and a blank USB stick of its count that the BIOS
       did not number: the IDE disk's number is not served from the stick */
    machine();
    bios_disk(0, STICK, STICK, S_BLANK, 1, I_NONE);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[0].nosig && bd[0].usb == 0, "8: the blank IDE disk recorded, not USB");
    check(bd[0].state == BS_NONE && sd[0].bios == -1 && i13mem[0] == 0, "8: the blank IDE disk not served from the unnumbered stick");
    check(strstr(logbuf, "does not say it is a USB disk") != NULL, "8: the log says why");

    /* 8b. the same with no device path from the BIOS, and with each invalid one */
    {
        static const int bad[] = { I_NONE, I_BADSUM, I_BADKEY, I_USBX, I_SHORT, I_BADLEN };
        static const char *const name[] = { "none", "a bad checksum", "a bad key", "interface USBX", "a short buffer",
                                            "a bad length" };
        char what[96];
        int i;
        for (i = 0; i < 6; i++) {
            machine();
            bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
            bios_disk(1, STICK, STICK, S_BLANK, 1, bad[i]);
            usb_disk(0, STICK, S_BLANK);
            match_all();
            sprintf(what, "8b: a blank BIOS disk whose device path is %s: not matched", name[i]);
            check(bd[1].usb == 0 && bd[1].state == BS_NONE && sd[0].bios == -1, what);
        }
    }

    /* 8d. a valid USB path whose returned size is EDD 3.0's 30 bytes: matched */
    machine();
    bios_disk(0, IDE, IDE, S_MBR, 1, I_ATA);
    bios_disk(1, STICK, STICK, S_BLANK, 1, I_USB30);
    usb_disk(0, STICK, S_BLANK);
    match_all();
    check(bd[1].usb == 1 && bd[1].state == BS_SERVED && sd[0].bios == 1, "8d: a USB path returned with size 30: 81h matched");

    /* 8c. a signed stick needs no device path, as before */
    machine();
    bios_disk(0, IDE, IDE, S_MBR2, 1, I_NONE);
    bios_disk(1, STICK, STICK, S_MBR, 1, I_NONE);
    usb_disk(0, STICK, S_MBR);
    match_all();
    check(bd[1].state == BS_SERVED && sd[0].bios == 1, "8c: a signed stick with no device path served");

    /* ---- issue 0013: the drives MS-DOS has of a disk ---- */

    /* 9. as MS-DOS 6.22 gives them: 63 for each logical drive */
    dosd(63, 63, 63);
    match_all();
    check(at(63, 163, 663), "9: a primary and two logical drives, each 63");
    dosd(63, 163, 663);
    match_all();
    check(at(63, 163, 663), "9: by the sector of the disk");
    dosd(663, 63, 163);
    match_all();
    check(at(663, 63, 163), "9: in another order");
    vol = S_TWO;
    dosd(63, 700, -1);
    match_all();
    check(at(63, 700, 0), "9: two primaries");
    dosd(63, -1, -1);
    match_all();
    check(at(63, 0, 0), "9: one drive of two primaries: the other has none");
    vol = S_FAT;
    dosd(-1, -1, -1);
    fail_lba = 0;
    bd[1].n = 0;
    cbm.mounted[0].biosdrv = 0x80;
    cbm.mounted[0].start = 63;
    cbm.nmounted = 1;
    nm = 1;
    fail_lba = 0xFFFFFFFFUL;
    bd[1].n = 1;
    match_all();
    check(at(63, 0, 0), "9: the drives of another BIOS disk left alone");

    vol = S_EXT;
    patched(0, 446 + 16 + 11, 1);
    dosd(63, -1, -1);
    cbm.mounted[0].biosdrv = 0x80;
    match_all();
    check(at(63, 0, 0), "9: no drive of this disk: its tables not asked");
    patch_n = 0;

    /* 10. not all known: every FAT partition taken as DOS's */
    vol = S_EXT;
    dosd(63, 63, -1);
    match_all();
    check(closed(), "10: one drive for two logical drives of 63");
    dosd(63, -1, -1);
    match_all();
    check(closed(), "10: a drive put to the primary that may be a logical one's");
    dosd(63, 63, 64);
    match_all();
    check(closed(), "10: a drive at no volume");
    dosd(63, 63, 63);
    cbm.bds_whole = 0;
    match_all();
    check(closed(), "10: MS-DOS's list not whole");
    dosd(-1, -1, -1);
    cbm.bds_whole = 0;
    match_all();
    check(closed(), "10: MS-DOS's list not whole, and none of this disk in it");
    dosd(63, 63, 63);
    cbm.nmounted = 17;
    match_all();
    check(closed(), "10: more than 16");
    dosd(63, 63, 63);
    fail_lba = 600;
    match_all();
    check(closed(), "10: a logical drive's table not read");
    dosd(63, 63, 63);
    fail_lba = 0;
    bd[1].n = 0;                        /* the match made by other sectors than 0 */
    bd[1].lba[0] = 1;
    bd[1].crc[0] = crc32(0, img[0][1], 512);
    bd[1].n = 1;
    match_all();
    check(closed(), "10: sector 0 not read");
    patched(600, 511, 0);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: a logical drive's table with no signature");
    patched(100, 446 + 32 + 4, 0x05); patched(100, 446 + 32 + 8, 0xF4); patched(100, 446 + 32 + 9, 1);
    patched(100, 446 + 32 + 12, 1);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: two links");
    patched(100, 446 + 32 + 4, 0x83);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: two drives in one table");
    patched(600, 446 + 16 + 4, 0x05); patched(600, 446 + 16 + 8, 1); patched(600, 446 + 16 + 12, 1);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: a link back");
    patched(0, 446 + 32 + 4, 0x05); patched(0, 446 + 32 + 8, 100); patched(0, 446 + 32 + 12, 0xE8);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: two extended partitions");
    patched(0, 446 + 16 + 11, 1);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: an extended partition outside the disk");
    patched(100, 446 + 15, 1);
    dosd(63, 63, 63);
    match_all();
    check(closed(), "10: a logical drive past the disk's end");
    dosd(63, 63, 63);
    sd[0].b.ssize = 4096;
    match_all();
    check(closed(), "10: blocks of 4,096 bytes");
    vol = S_F32;
    dosd(63, -1, -1);
    match_all();
    check(closed(), "10: a FAT32 partition is no drive of MS-DOS 6.22's");
    dosd(63, -1, -1);
    cbm.dosver = 0x070A;
    match_all();
    check(at(63, 0, 0), "10: and is one of MS-DOS 7.1's");
    vol = S_EXT;
    patched(0, 446 + 4, 0x0B);
    dosd(63, 63, -1);
    match_all();
    check(at(163, 663, 0), "10: a FAT32 primary at 63 and two logical drives on MS-DOS 6.22");
    patch_n = 0;
    dosd(63, 63, 63);
    cbm.nmounted = 0xFF;
    match_all();
    check(cbm.nmounted == 0xFF && strstr(logbuf, "not all known") == NULL, "10: FreeDOS, no list, nothing read");

    /* 11. design record 0017, section 10.3: RDCUBOOT.BIN's mode 2, the disk chosen with no
       BIOS disk read (boot_pick), served as drive 80h; no unit made */
    patch_n = 0;
    machine();
    usb_disk(0, STICK, S_NOSIG);
    usb_disk(1, STICK, S_MBR);
    usb_disk(2, STICK, S_MBR2);
    check(boot_pick(0) == 1 && sd[1].bios == 0 && sd[0].bios == -1 && sd[2].bios == -1 && bd[0].state == BS_SERVED &&
          bd[0].s == &sd[1] && bd[0].key == sd[1].b.key && sd[1].b.shared == 1 && i13mem[0] == 1 && i13mem[1] == 0 &&
          nbd == 1 && cbm.nunits == 0, "11: the first disk with a boot signature is drive 80h, the one before it passed over");
    sector0(0, S_MBR2);
    check(boot_pick(0) == 1 && bd[0].s == &sd[1] && sd[0].bios == -1 && sd[2].bios == -1,
          "11: once taken, asked again with a signed disk before it: the same");
    machine();
    usb_disk(0, STICK, S_NOSIG);
    usb_disk(1, STICK, S_MBR);
    check(boot_pick(1) == 1 && bd[0].s == &sd[0] && sd[0].bios == 0 && i13mem[0] == 1,
          "11: /DISK:1, the first disk counted, with no boot signature");
    machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_NOSIG);
    usb_disk(2, STICK, S_MBR2);
    sd[0].b.ssize = 4096;
    check(boot_pick(2) == 1 && bd[0].s == &sd[2], "11: /DISK:2, a disk of 4,096-byte blocks not counted");
    machine();
    usb_disk(0, STICK, S_MBR);
    sd[0].b.ssize = 4096;
    usb_disk(1, STICK, S_MBR2);
    check(boot_pick(0) == 1 && bd[0].s == &sd[1], "11: a disk of 4,096-byte blocks with a boot signature passed over");
    machine();
    usb_disk(0, STICK, S_NOSIG);
    usb_disk(1, STICK, S_BLANK);
    check(boot_pick(0) == 0 && bd[0].state == BS_NONE && i13mem[0] == 0 && sd[0].bios == -1 && sd[1].bios == -1 &&
          nbd == 0, "11: no disk with a boot signature: none taken, the map as it was");
    machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR);
    check(boot_pick(3) == 0 && i13mem[0] == 0 && bd[0].state == BS_NONE, "11: /DISK:3 of two disks: none taken");
    machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR2);
    fail_lba = 0;
    fail_slot = 0;
    check(boot_pick(0) == 1 && bd[0].s == &sd[1], "11: a disk whose sector 0 is not read passed over");
    machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR2);
    fail_lba = 0;
    fail_slot = 0;
    check(boot_pick(1) == 0 && i13mem[0] == 0, "11: /DISK:1, its sector 0 not read: none taken");
    machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR2);
    sd[0].reg = 0;
    check(boot_pick(1) == 1 && bd[0].s == &sd[1], "11: a slot with no disk registered not counted");
    machine();
    usb_disk(0, STICK, S_MBR);
    usb_disk(1, STICK, S_MBR2);
    sd[0].lost = 1;
    check(boot_pick(0) == 1 && bd[0].s == &sd[1], "11: a disk lost by its own command passed over");

    /* 12. design record 0017, section 10.5 (question 791): drive 80h's disk away (its
       device gone, or the controllers stopped and started again for RDCUDOS.SYS) and
       back: in mode 2 served again by its identity, of 512-byte sectors, no other in its
       place; in mode 1 a BIOS disk away stays away (record 0015) */
    {
        SDEV a, b;
        int m, sl;
        for (m = 1; m <= 2; m++) {
            char what[96];
            machine();
            rdcu_mode = (u32)m;
            a = arrive(0x111, STICK, S_MBR);
            rdcu_stor_watch();
            check(boot_pick(0) == 1 && bd[0].s == &sd[a.slot] && bd[0].key == 0x111, "12: the disk taken");
            sl = a.slot;
            stor_detach(&a);
            rdcu_stor_watch();
            sprintf(what, "12: mode %d: its device gone, drive 80h away", m);
            check(bd[0].state == BS_AWAY && bd[0].s == NULL && sd[sl].bios == -1, what);
            b = arrive(0x222, STICK, S_MBR);
            rdcu_stor_watch();
            sprintf(what, "12: mode %d: a disk of another identity not taken in its place", m);
            check(bd[0].state == BS_AWAY && sd[b.slot].bios == -1 && i13mem[0] == 1, what);
            a = arrive(0x111, STICK, S_MBR);
            rdcu_stor_watch();
            sprintf(what, "12: mode %d: the disk of its identity back", m);
            if (m == 2)
                check(bd[0].state == BS_SERVED && bd[0].s == &sd[a.slot] && sd[a.slot].bios == 0 &&
                      sd[a.slot].b.shared == 1 && i13mem[0] == 1 && strstr(logbuf, "is drive 80h again") != NULL,
                      what);
            else
                check(bd[0].state == BS_AWAY && sd[a.slot].bios == -1, what);
        }
        machine();
        rdcu_mode = RDCU_MODE_BOOT;
        a = arrive(0x111, STICK, S_MBR);
        rdcu_stor_watch();
        check(boot_pick(0) == 1, "12: taken");
        stor_detach(&a);
        rdcu_stor_watch();
        a = arrive(0x111, STICK, S_MBR);
        slots[a.slot].BlockSize = 4096;
        slots[a.slot].LastLba = STICK / 8 - 1;
        rdcu_stor_watch();
        check(bd[0].state == BS_AWAY && sd[a.slot].reg && sd[a.slot].bios == -1,
              "12: back with blocks of 4,096 bytes: not served");
        machine();
        rdcu_mode = RDCU_MODE_BOOT;
        a = arrive(0x111, STICK, S_MBR);
        rdcu_stor_watch();
        check(boot_pick(0) == 1 && bd[0].s == &sd[a.slot], "12: the disk taken, once more");
        b = arrive(0x111, STICK, S_MBR);
        rdcu_stor_watch();
        check(b.slot != a.slot && sd[b.slot].reg && sd[b.slot].bios == -1 && bd[0].s == &sd[a.slot],
              "12: a second disk of its identity while it is served: not taken");
        rdcu_mode = RDCU_MODE_DOS;
    }

    /* 13. design record 0017, section 10.4.1 (questions 422 and 797 to 799): in mode 2 the
       hard disks of the BIOS the loader read, by the BIOS's own numbers, against the disks
       registered and the controllers the image runs: each kept, taken out, or kept and
       answered "not ready" (boot_takeout), and the lines (boot_takeout_say) */
    takeout_tests();

    /* 14. design record 0051, sections 4.1, 4.2 and 4.4 */
    boot51_tests();

    /* 15. design record 0051, section 6: the BIOS disk found again after Windows */
    refind_cases();

    printf("bmmodel: %u checks, %u failed\n", checks, failures);
    if (failures) printf("%s", logbuf);
    return failures ? 1 : 0;
}
