/* rwmodel.c - a disk's reads and writes and the INT 13h transfers of a BIOS disk the
   take-over serves (src/dos/rdcurw.c), with the match and the slots' watch
   (src/dos/rdcubm.c) and the block layer (src/common/rdcublk.c) as the image has them:
   a departure a served disk's own command meets (design record 0015).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built for the
   build host with Open Watcom 2 and run by scripts\build.ps1 -Target src; a failure
   stops the build. tests/dos-host/rwalter.py builds altered copies of rdcurw.c and
   rdcubm.c against it, each of which must fail.

   What rdcurw.c and rdcubm.c read of rdcustor.c and of the storage core is this file's:
   the storage core's slots, each with a medium of its own whose every sector names the
   medium and the sector; UsbScsiExecute answering READ(10) and WRITE(10) from the medium
   the slot holds now, or with a response a case puts before it (a sense key and code,
   or the device gone), counting every command each slot is sent; the shell's INT 13h
   request block and its buffers. Each case is a machine: two sticks the BIOS numbered
   80h and 81h, matched and served, then the medium of one taken for another under the
   same medium generation, the storage core saying nothing of it, and the departure the
   next command meets. What is checked: that no command after the departure reaches the
   slot, that the old BIOS number stays answered "not ready" while the slot holds the
   other medium and after the slots' watch, and that the other stick is served still. */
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
static char logbuf[16384];
static int loglen;
int rdcu_blk_debug = 1;
static u8 cbmem[WIN_CBTOTAL + 64];
struct wincb *cb;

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

void *kmalloc_align(u32 size, u32 align)
{
    (void)align;
    return malloc(size);
}

static u8 rmbuf[4][4096];
void *plat_rm(u32 segoff) { return rmbuf[segoff & 3]; }
void plat_unit_changed(int unit) { (void)unit; }
int plat_lost_say(int letter) { (void)letter; return 1; }

/* ---- the storage core, as rdcumssc.h declares what rdcurw.c and rdcubm.c use ---- */
typedef unsigned char UCHAR;
typedef unsigned long ULONG;
#define SRBST_SUCCESS           0x01
#define SRBST_ERROR             0x04
#define SRBST_NO_DEVICE         0x08
#define SRBST_SELECTION_TIMEOUT 0x0A
#define SRBST_AUTOSENSE_VALID   0x80
#define SCSI_DIR_IN             1
#define SCSI_DIR_OUT            2
typedef struct _SCSI_REQ SCSI_REQ;
struct _SCSI_REQ {
    UCHAR Target, Lun, CdbLength, Direction, SrbStatus, ScsiStatus, SenseLength;
    UCHAR Cdb[16];
    UCHAR Sense[18];
    void *Data;
    ULONG DataLength, Transferred;
    void (*Complete)(SCSI_REQ *r);
};
typedef struct { int set; } OS_EVENT;
static void OsEventInit(OS_EVENT *e) { e->set = 0; }
static int OsEventWait(OS_EVENT *e, ULONG ms) { (void)ms; return e->set; }
static void OsEventSet(OS_EVENT *e) { e->set = 1; }
typedef struct {
    UCHAR Present, DeviceType, MediaReady, WriteProtect, Lun, DevIndex;
    ULONG BlockSize, LastLba, LastLbaLow, LastLbaHigh, Identity, MediaGen;
    UCHAR Inquiry[36];
} SCSI_SLOT_INFO;
static SCSI_SLOT_INFO slots[SCSI_MAX_SLOTS];
static ULONG UsbScsiSlotCount = SCSI_MAX_SLOTS;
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
/* the core's record of a loss (rdcumssl.c), taken once; ctlink has the real one */
static int core_lost[SCSI_MAX_SLOTS];
static int RdcuMsSlotUnflushed(int i) { (void)i; return 0; }
static int UsbScsiTakeLost(int i, int leaving) { int was = core_lost[i]; (void)leaving; core_lost[i] = 0; return was; }
static int UsbScsiSlotPresent(int i) { return slots[i].Present; }

/* what each slot holds and answers: its medium, the responses put before it, the
   commands it was sent and those the medium answered */
#define STICK   131072UL
static u32 size = STICK;         /* the sticks' sectors: section 8 takes others */
static struct {
    u32 medium;                 /* the medium in the slot now */
    int inj, srb, key, asc;     /* inj responses still to give: srb, or a check condition with key/asc */
    unsigned cmds, served, written;
    u32 lba, high, n, op;       /* the last command the medium answered */
} dev[SCSI_MAX_SLOTS];

static void medium_sector(u32 medium, u64 at, u8 *b)
{
    u32 lba = (u32)at;
    memset(b, 0, 512);
    b[8] = (u8)(at >> 32);
    b[0] = (u8)medium;
    b[1] = (u8)(medium >> 8);
    b[4] = (u8)lba;
    b[5] = (u8)(lba >> 8);
    b[6] = (u8)(lba >> 16);
    b[7] = (u8)(lba >> 24);
    b[510] = 0x55;
    b[511] = 0xAA;
}

static int UsbScsiExecute(SCSI_REQ *r)
{
    int t = r->Target;
    u32 lba = ((u32)r->Cdb[2] << 24) | ((u32)r->Cdb[3] << 16) | ((u32)r->Cdb[4] << 8) | r->Cdb[5];
    u32 n = ((u32)r->Cdb[7] << 8) | r->Cdb[8], i, high = 0;
    if (r->Cdb[0] == 0x88 || r->Cdb[0] == 0x8A) {       /* SBC-3, 5.13 and 5.36: ten bytes of address, four of count */
        high = lba;
        lba = ((u32)r->Cdb[6] << 24) | ((u32)r->Cdb[7] << 16) | ((u32)r->Cdb[8] << 8) | r->Cdb[9];
        n = ((u32)r->Cdb[10] << 24) | ((u32)r->Cdb[11] << 16) | ((u32)r->Cdb[12] << 8) | r->Cdb[13];
    }
    if (r->CdbLength != (r->Cdb[0] & 0x80 ? 16 : 10) || r->DataLength != n * slots[t].BlockSize) n = 0;
    dev[t].cmds++;
    r->Transferred = 0;
    r->ScsiStatus = 0;
    if (dev[t].inj > 0) {
        dev[t].inj--;
        if (dev[t].srb != 0) {
            r->SrbStatus = (UCHAR)dev[t].srb;
        } else {
            r->SrbStatus = SRBST_ERROR | SRBST_AUTOSENSE_VALID;
            r->ScsiStatus = 2;
            memset(r->Sense, 0, sizeof(r->Sense));
            r->SenseLength = sizeof(r->Sense);
            r->Sense[0] = 0x70;
            r->Sense[7] = 10;
            r->Sense[2] = (UCHAR)dev[t].key;
            r->Sense[12] = (UCHAR)dev[t].asc;
        }
        return 1;
    }
    if (!slots[t].Present) {
        r->SrbStatus = SRBST_SELECTION_TIMEOUT;
        return 1;
    }
    dev[t].served++;
    dev[t].lba = lba;
    dev[t].high = high;
    dev[t].n = n;
    dev[t].op = (r->Cdb[0] & 0x7F) == 0x2A - (r->Cdb[0] >> 7) * 0x20 && r->Direction != SCSI_DIR_OUT ? 0 : r->Cdb[0];
    if (r->Cdb[0] == 0x28 || r->Cdb[0] == 0x88) {
        for (i = 0; i < n; i++) medium_sector(dev[t].medium, (((u64)high << 32) | lba) + i, (u8 *)r->Data + i * 512);
    } else {
        dev[t].written++;
    }
    r->Transferred = r->DataLength;
    r->SrbStatus = SRBST_SUCCESS;
    return 1;
}

/* ---- rdcustor.c's, what rdcurw.c and rdcubm.c read of it ---- */
struct sdisk {
    struct blkdev b;
    int slot;
    u32 gen, reg;
    int bios;
    u32 said, used, lost, spent, lostgen;
};
static struct sdisk sd[SCSI_MAX_SLOTS];
static SCSI_REQ sreq;
static OS_EVENT sreq_ev;
static void sreq_done(SCSI_REQ *r) { (void)r; OsEventSet(&sreq_ev); }
static struct rdcu_i13disks i13cache;   /* the shell's whole map: rdcubm.c writes its record 0051 fields */
#define i13mem i13cache.disk
static u8 *i13map = i13mem;
static struct rdcu_biosin bin;
static struct rdcu_biosin *bios_in = &bin;
static u32 stor_on = 1;
static struct {
    u32 registered, unregistered, reads, writes, attentions, rw_errors, i13_reqs, i13_errors;
} st;
static int sd_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr);
static struct blkops sd_ops = { sd_rw, NULL, NULL };
static int serve4k;
static int size_served(u32 bs) { return bs == 512 || (serve4k && bs == 4096); }
static void copy_text(char *o, const u8 *in, int n) { (void)in; (void)n; o[0] = 0; }
static void UsbFormat(char *o, unsigned long n, const char *f, ...) { (void)n; (void)f; o[0] = 0; }
void rdcu_cd_watch(void) { }

static u64 secs512(struct sdisk *s)
{
    return rdcu_mul64(s->b.sectors, s->b.ssize / 512);
}

static u32 slot_gen(int slot)
{
    SCSI_SLOT_INFO si;
    UsbScsiGetSlot(slot, &si);
    return si.MediaGen;
}

/* rdcuhold.c's part of the slots' watch (record 0002, section 4.42): nothing is held
   here; tests/dos-host/holdmodel.c reads it */
static int hold_slot(struct sdisk *s, const SCSI_SLOT_INFO *si)
{
    (void)s;
    (void)si;
    return 0;
}

u32 rdcu_mode = RDCU_MODE_DOS;          /* rdcutest.c's: the driver's mode (design record 0017, section 3) */
int rdcu_hc_runs(u32 bdf)               /* rdcuusb.c's: no controller the image runs here (the take-out is bmmodel.c's) */
{
    (void)bdf;
    return 0;
}
u32 rdcu_dev_bdf(u32 id)                /* rdcuusb.c's: no device's controller known (the rejection is bmmodel.c's) */
{
    (void)id;
    return 0;
}
#include "rdcubm.c"
#define SRBST_TIMEOUT 0x09
#define MscExecuteWrite(req, uncertain) UsbScsiExecute(req)
#include "rdcurw.c"

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static char msg[256];
static const char *say(const char *what, const char *s)
{
    sprintf(msg, "%s%s", what, s);
    return msg;
}

static void stick(int slot, u32 medium, u32 id)
{
    slots[slot].Present = slots[slot].MediaReady = 1;
    slots[slot].BlockSize = 512;
    slots[slot].LastLba = size - 1;
    slots[slot].Identity = id;
    slots[slot].MediaGen = 1;
    dev[slot].medium = medium;
}

/* a BIOS disk as the shell reads it at INIT, from the medium given */
static void bios_disk(u32 drive, u32 medium)
{
    static u8 buf[512];
    memset(&bin, 0, sizeof(bin));
    bin.drive = drive;
    bin.secs_lo = size;
    bin.chs = STICK;
    bin.ok = 1;
    bin.buf = (u32)buf;
    for (;;) {
        medium_sector(medium, bin.lba, buf);
        rdcu_stor_bios();
        if (bin.next == 0xFFFFFFFFUL) break;
        bin.lba = bin.next;
    }
}

/* two sticks numbered 80h and 81h, in slots 0 and 1, matched; a third in slot 2 the
   BIOS did not number */
static void machine(void)
{
    int i;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) if (sd[i].reg) blk_unregister(&sd[i].b);
    memset(bd, 0, sizeof(bd));
    nbd = 0;
    memset(sd, 0, sizeof(sd));
    memset(slots, 0, sizeof(slots));
    memset(last48, 0, sizeof(last48));
    memset(dev, 0, sizeof(dev));
    memset(&i13cache, 0, sizeof(i13cache));
    memset(cbmem, 0, sizeof(cbmem));
    cb->bds_whole = 1;
    cb->dosver = 0x0616;
    departed = 0;
    loglen = 0;
    logbuf[0] = 0;
    stick(0, 0xA1, 0x111);
    stick(1, 0xB1, 0x222);
    stick(2, 0xC1, 0x333);
    bios_disk(0, 0xA1);
    bios_disk(1, 0xB1);
    rdcu_stor_watch();
    match_all();
    for (i = 0; i < SCSI_MAX_SLOTS; i++) dev[i].cmds = dev[i].served = dev[i].written = 0;   /* the match's reads */
}

/* an INT 13h transfer of n sectors, or of one, as the shell hands it over: its status */
static struct i13req q;
static u16 i13n(u32 disk, u32 lba, u32 n, int wr)
{
    memset(&q, 0, sizeof(q));
    q.status = 0xFFFF;
    q.disk = disk | (wr ? 0x80000000UL : 0);
    q.lba_lo = lba;
    q.buflen = n * 512;
    q.buf = disk & 3;
    serve_i13(&q);
    return q.status;
}
static u16 i13(u32 disk, u32 lba, int wr) { return i13n(disk, lba, 1, wr); }

/* the sector the last read gave: of medium m at lba */
static int gave(u32 disk, u32 m, u32 lba)
{
    u8 b[512];
    medium_sector(m, lba, b);
    return memcmp(rmbuf[disk & 3], b, 512) == 0;
}

int main(void)
{
    static const struct { const char *name; int srb, key, asc; } dep[] = {
        { "6/3Ah, no medium said as an attention", 0, 6, 0x3A },
        { "2/3Ah, no medium", 0, 2, 0x3A },
        { "6/28h past the first command, another medium", 0, 6, 0x28 },
        { "the device gone", SRBST_SELECTION_TIMEOUT, 0, 0 },
    };
    char what[160];
    unsigned c0;
    int n, wr;
    u8 buf[512];

    cb = (struct wincb *)cbmem;
    blk_init();

    /* 1. the machine as matched: each stick serves its BIOS number */
    machine();
    check(bd[0].state == BS_SERVED && bd[0].s == &sd[0] && bd[1].state == BS_SERVED && bd[1].s == &sd[1],
          "1: 80h and 81h served by slots 0 and 1");
    check(bd[2].state == BS_NONE && sd[2].bios == -1, "1: slot 2 serves no BIOS disk");
    check(i13(0, 5, 0) == 0 && gave(0, 0xA1, 5), "1: 80h read from its medium");
    check(i13(1, 5, 0) == 0 && gave(1, 0xB1, 5), "1: 81h read from its medium");

    /* 2. each departure, met by a read and by a write of a served disk: the medium in
       slot 0 taken for another under the same generation, the departure answering the
       next command only */
    for (n = 0; n < (int)(sizeof(dep) / sizeof(dep[0])); n++) {
        for (wr = 0; wr < 2; wr++) {
            machine();
            dev[0].medium = 0xA2;
            dev[0].inj = 1;
            dev[0].srb = dep[n].srb;
            dev[0].key = dep[n].key;
            dev[0].asc = dep[n].asc;
            c0 = dev[0].cmds;
            sprintf(what, "2: %s, a %s: ", dep[n].name, wr ? "write" : "read");
            check(i13(0, 5, wr) == I13_GONE, say(what, "80h answered \"not ready\""));
            check(dev[0].cmds == c0 + 1 && dev[0].served == 0 && dev[0].written == 0,
                  say(what, "one command, nothing sent again"));
            check(bd[0].state == BS_AWAY && bd[0].s == NULL && sd[0].bios == -1 && i13mem[0] == 1,
                  say(what, "80h away, its number kept"));
            check(i13(0, 5, 0) == I13_GONE && i13(0, 6, 1) == I13_GONE && dev[0].cmds == c0 + 1,
                  say(what, "80h's next read and write: \"not ready\", nothing sent"));
            check(blk_read_abs(&sd[0].b, 5, 1, buf) != 0 && dev[0].cmds == c0 + 1,
                  say(what, "the disk's own read: refused, nothing sent"));
            check(bd[1].state == BS_SERVED && bd[1].s == &sd[1] && !sd[1].lost && i13(1, 7, 0) == 0 &&
                  gave(1, 0xB1, 7) && i13(1, 7, 1) == 0 && dev[1].written == 1,
                  say(what, "81h served still"));
            check(i13(2, 0, 0) == I13_GONE && dev[2].cmds == 0, say(what, "82h not served"));
            /* the slots' watch: the lost disk taken out, nothing in its place while the
               generation is the one lost; then the core's new generation, a disk of its own */
            rdcu_stor_watch();
            check(!sd[0].reg && sd[1].reg && sd[2].reg && dev[0].cmds == c0 + 1,
                  say(what, "the watch: slot 0's disk out, nothing in its place"));
            rdcu_stor_watch();
            check(!sd[0].reg && i13(0, 5, 0) == I13_GONE && dev[0].cmds == c0 + 1,
                  say(what, "a second pass: the same"));
            slots[0].MediaGen++;
            rdcu_stor_watch();
            check(sd[0].reg && !sd[0].lost && sd[0].bios == -1 && sd[0].b.shared == 0 && bd[0].state == BS_AWAY,
                  say(what, "the core's new generation: a disk of its own, 80h away"));
            check(i13(0, 5, 0) == I13_GONE && dev[0].cmds == c0 + 1,
                  say(what, "80h \"not ready\" still, nothing sent"));
            check(blk_read_abs(&sd[0].b, 5, 1, rmbuf[0]) == 0 && gave(0, 0xA2, 5),
                  say(what, "the new disk read from the medium there"));
            check(bd[1].state == BS_SERVED && i13(1, 8, 0) == 0 && gave(1, 0xB1, 8),
                  say(what, "81h served after the watch"));
        }
    }

    /* 3. a disk of no BIOS disk: 6/3Ah ends it too, nothing sent again, the served ones
       untouched */
    machine();
    dev[2].medium = 0xC2;
    dev[2].inj = 1;
    dev[2].key = 6;
    dev[2].asc = 0x3A;
    c0 = dev[2].cmds;
    check(blk_read_abs(&sd[2].b, 5, 1, buf) != 0 && dev[2].cmds == c0 + 1 && dev[2].served == 0,
          "3: slot 2's read: one command, refused");
    check(blk_read_abs(&sd[2].b, 5, 1, buf) != 0 && dev[2].cmds == c0 + 1, "3: its next read: nothing sent");
    check(bd[0].state == BS_SERVED && bd[1].state == BS_SERVED && i13(0, 5, 0) == 0 && i13(1, 5, 0) == 0,
          "3: 80h and 81h served still");

    /* 4. an error that is no departure (3/11h): sent again by the block layer, as before,
       and nothing latched */
    machine();
    dev[0].inj = 1;
    dev[0].key = 3;
    dev[0].asc = 0x11;
    c0 = dev[0].cmds;
    check(i13(0, 5, 0) == 0 && gave(0, 0xA1, 5) && dev[0].cmds == c0 + 2, "4: a read error sent again and read");
    check(bd[0].state == BS_SERVED && !sd[0].lost, "4: 80h served still");

    /* 5. 6/3Ah met by the match's own read: nothing served (record 0015) */
    machine();
    blk_unregister(&sd[0].b);
    blk_unregister(&sd[1].b);
    blk_unregister(&sd[2].b);
    memset(bd, 0, sizeof(bd));
    nbd = 0;
    memset(sd, 0, sizeof(sd));
    departed = 0;
    bios_disk(0, 0xA1);
    bios_disk(1, 0xB1);
    rdcu_stor_watch();
    dev[0].inj = 1;
    dev[0].key = 6;
    dev[0].asc = 0x3A;
    match_all();
    check(bd[0].state != BS_SERVED && bd[1].state != BS_SERVED && i13(0, 5, 0) == I13_GONE &&
          i13(1, 5, 0) == I13_GONE, "5: 6/3Ah in the match's read: neither served");

    /* 6. a write protected disk (7/27h): BIOS status 03h after the one command, the disk
       served still; another write error stays CCh */
    machine();
    dev[0].inj = 1;
    dev[0].key = 7;
    dev[0].asc = 0x27;
    c0 = dev[0].cmds;
    check(i13(0, 5, 1) == 0x03 && dev[0].cmds == c0 + 1, "6: a write to a write protected disk: 03h");
    check(bd[0].state == BS_SERVED && !sd[0].lost && i13(0, 5, 0) == 0, "6: 80h served still");
    dev[0].inj = 1;
    check(blk_write_abs(&sd[0].b, 5, 1, buf) == -3, "6: the block layer told of the write protection");
    dev[0].inj = 3;             /* the block layer sends a write error three times */
    dev[0].key = 3;
    dev[0].asc = 0x0C;
    check(i13(0, 5, 1) == 0xCC, "6: another write error: CCh");

    machine();                  /* a part of a 2,048-byte block: read first */
    sd[0].b.ssize = 2048;
    dev[0].inj = 1;
    dev[0].key = 7;
    dev[0].asc = 0x27;
    check(blk_write_abs(&sd[0].b, 5, 1, buf) == -3, "6: the read before a part's write refused as protected");

    /* 7. 2 TB and more, blocks of 512 bytes (record 0002, section 4.11's neighbour): the log
       names no count of 0, and no command crosses block FFFFFFFFh */
    {
        static u8 big[32 * 512];
        machine();
        sd[0].b.sectors = (u64)1 << 32;
        c0 = dev[0].cmds;
        check(blk_read_abs(&sd[0].b, 0xFFFFFFF0UL, 32, big) != 0 && blk_write_abs(&sd[0].b, 0xFFFFFFF0UL, 32, big) != 0 &&
              dev[0].cmds == c0, "7: a transfer across block FFFFFFFFh: refused, nothing sent");
        check(blk_read_abs(&sd[0].b, 0xFFFFFFF8UL, 8, big) == 0 && dev[0].cmds == c0 + 1,
              "7: a transfer that ends at block FFFFFFFFh is sent");
        machine();
        stick(3, 0xD1, 0x444);
        last_is(3, 0xFFFFFFFFUL);       /* a disk that refuses READ CAPACITY(16) */
        loglen = 0;
        logbuf[0] = 0;
        rdcu_stor_watch();
        check(strstr(logbuf, "4294967295 sectors or more of 512 bytes") != NULL && !strstr(logbuf, " 0 sectors") &&
              sd[3].b.sectors == (u64)1 << 32, "7: a disk of 2 TB or more that does not give its size");
    }

    /* 9. past 2^32 blocks (design record 0063, section 2.2): READ(16) and WRITE(16) for a
       command that ends past block FFFFFFFFh alone, the address whole in it, none past the
       disk's last block, and an outcome not known not sent again */
    {
        static u8 big[128 * 512];
        static const struct { u32 high, low, n; } at[] = {
            { 0, 0xFFFFFFF0UL, 16 }, { 0, 0xFFFFFFF0UL, 17 }, { 0, 0xFFFFFFFFUL, 2 }, { 1, 0, 1 },
            { 1, 0, 128 }, { 1, 5, 8 }, { 1, 0x65A0BBFFUL, 1 }, { 1, 0x65A0BB80UL, 128 } };
        u64 end = 6000000000UI64, lba;
        u8 b[512];
        unsigned i;
        machine();
        stick(3, 0xD1, 0x444);
        last_is(3, end - 1);
        loglen = 0;
        logbuf[0] = 0;
        rdcu_stor_watch();
        check(sd[3].reg && sd[3].b.sectors == end && strstr(logbuf, "165a0bc00h sectors of 512 bytes") != NULL,
              "9: a disk of 3 TB: its blocks all counted");
        for (i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
            int wide;
            lba = ((u64)at[i].high << 32) | at[i].low;
            wide = lba + at[i].n > (u64)1 << 32;
            sprintf(what, "9: %u at %lx%08lx: ", at[i].n, at[i].high, at[i].low);
            for (wr = 0; wr < 2; wr++) {
                c0 = dev[3].cmds;
                memset(big, 0, sizeof(big));
                check((wr ? blk_write_abs(&sd[3].b, lba, at[i].n, big) : blk_read_abs(&sd[3].b, lba, at[i].n, big)) == 0 &&
                      dev[3].cmds == c0 + 1 && dev[3].high == at[i].high && dev[3].lba == at[i].low && dev[3].n == at[i].n &&
                      dev[3].op == (wide ? (wr ? 0x8Au : 0x88u) : (wr ? 0x2Au : 0x28u)), say(what, wr ? "written" : "read"));
                if (wr) continue;
                medium_sector(0xD1, lba + at[i].n - 1, b);
                check(memcmp(big + (at[i].n - 1) * 512, b, 512) == 0, say(what, "the last sector's own bytes"));
            }
        }
        c0 = dev[3].cmds;
        check(blk_read_abs(&sd[3].b, end, 1, big) != 0 && blk_write_abs(&sd[3].b, end, 1, big) != 0 &&
              blk_read_abs(&sd[3].b, end - 1, 2, big) != 0 && blk_write_abs(&sd[3].b, end - 1, 2, big) != 0 &&
              blk_write_abs(&sd[3].b, (u64)1 << 40, 1, big) != 0 && dev[3].cmds == c0,
              "9: past the disk's last block: refused, nothing sent");
        dev[3].inj = 1;
        dev[3].srb = SRBST_TIMEOUT;
        check(blk_write_abs(&sd[3].b, (u64)1 << 32, 1, big) != 0 && dev[3].cmds == c0 + 1,
              "9: a write past 2 TB whose outcome is not known: not sent again");
        dev[3].inj = 1;
        dev[3].srb = 0;
        dev[3].key = 3;
        dev[3].asc = 0x11;
        check(blk_read_abs(&sd[3].b, (u64)1 << 32, 1, big) == 0 && dev[3].cmds == c0 + 3 && dev[3].high == 1 && dev[3].lba == 0 &&
              dev[3].op == 0x88, "9: a read past 2 TB that failed: sent again the same");
        /* 4,096-byte blocks: 20 TB in 5,000,000,000 blocks */
        stick(4, 0xE1, 0x555);
        slots[4].BlockSize = 4096;
        last_is(4, 4999999999UI64);
        sd[3].b.ssize = 512;
        serve4k = 1;
        rdcu_stor_watch();
        c0 = dev[4].cmds;
        check(sd[4].reg && sd[4].b.sectors == 5000000000UI64 && blk_write_abs(&sd[4].b, (u64)8 << 32, 8, big) == 0 &&
              dev[4].cmds == c0 + 1 && dev[4].high == 1 && dev[4].lba == 0 && dev[4].n == 1 && dev[4].op == 0x8A,
              "9: a disk of 4,096-byte blocks past block FFFFFFFFh");
        check(blk_write_abs(&sd[4].b, ((u64)1 << 32) + 8, 8, big) == 0 && dev[4].high == 0 && dev[4].lba == 0x20000001UL &&
              dev[4].op == 0x2A, "9: past 2 TB, its block number still of 32 bits: WRITE(10)");
        last_is(4, ((u64)0xFFFFFFFFUL << 32) | 0xFFFFFFFFUL);
        slots[4].MediaGen++;
        rdcu_stor_watch();
        check(sd[4].b.sectors == (u64)1 << 37, "9: a disk said to be larger than 512 TB: 512 TB of it");
        serve4k = 0;
    }

    /* 8. a BIOS disk to its own end (record 0051, section 4.4): the last sector and a
       transfer that ends at it are moved; the sector past the end, and a transfer that
       runs over it, are answered 04h with nothing sent. The shell's CHS service holds no
       cylinder, so this is where the end is held, whatever the BIOS's geometry left out:
       64 MB, a last cylinder that is not whole, 16 GB, 143 GB, 2 TB */
    {
        static const u32 ends[] = { 131072UL, 131077UL, 1UL << 25, 300000000UL, 0xFFFFFFFFUL };
        unsigned i, s0, w0;
        for (i = 0; i < sizeof(ends) / sizeof(ends[0]); i++) {
            size = ends[i];
            machine();
            sprintf(what, "8: %lu sectors: ", size);
            check(bd[0].state == BS_SERVED && bd[1].state == BS_SERVED, say(what, "served"));
            check(i13(0, size - 1, 0) == 0 && q.done == 512 && gave(0, 0xA1, size - 1), say(what, "the last sector read"));
            w0 = dev[0].written;
            check(i13(0, size - 1, 1) == 0 && q.done == 512 && dev[0].written == w0 + 1 && dev[0].lba == size - 1 &&
                  dev[0].n == 1 && dev[0].op == 0x2A, say(what, "the last sector written"));
            for (wr = 0; wr < 2; wr++) {
                s0 = dev[0].cmds;
                check(i13n(0, size - 8, 8, wr) == 0 && q.done == 8 * 512 && dev[0].cmds == s0 + 1 &&
                      dev[0].lba == size - 8 && dev[0].n == 8 && dev[0].op == (wr ? 0x2Au : 0x28u),
                      say(what, "eight sectors that end at the last"));
                s0 = dev[0].cmds;
                check(i13(0, size, wr) == 0x04 && q.done == 0 && dev[0].cmds == s0, say(what, "one past the end refused"));
                check(i13n(0, size - 7, 8, wr) == 0x04 && q.done == 0 && dev[0].cmds == s0,
                      say(what, "a transfer over the end refused whole"));
            }
            check(i13(1, size - 1, 0) == 0 && gave(1, 0xB1, size - 1), say(what, "the other disk's last sector its own"));
        }
        size = STICK;
        /* a number whose disk is larger than 2^32 blocks reaches that far */
        machine();
        sd[0].b.sectors = 6000000000UI64;
        check(i13(0, 0xFFFFFFFEUL, 0) == 0 && q.done == 512 && gave(0, 0xA1, 0xFFFFFFFEUL), "8: past 2 TB: the last sector a number reaches");
        s0 = dev[0].cmds;
        check(i13(0, 0xFFFFFFFFUL, 1) == 0x04 && i13n(0, 0xFFFFFFF0UL, 16, 1) == 0x04 && dev[0].cmds == s0,
              "8: past 2 TB: a write that ends at 2^32 refused whole");
    }

    printf("rwmodel: %u checks, %u failed\n", checks, failures);
    if (failures) printf("%s", logbuf);
    return failures ? 1 : 0;
}
