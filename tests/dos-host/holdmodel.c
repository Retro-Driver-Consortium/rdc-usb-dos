/* holdmodel.c - the disks held across an APM suspend (src/dos/rdcuhold.c, with the
   slots' watch of src/dos/rdcubm.c; design record 0002, section 4.42; issue 0016).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build.

   What rdcuhold.c and rdcubm.c read of rdcustor.c is this file's: the storage
   core's slots, each holding a medium of a size, an identity and sectors that
   can be made other; blk_read_abs reading them, or failing on one sector;
   blk_register and blk_unregister counted, the unit of a disk made present or
   not as the block layer would; the clock (OsTimeMs) and the stop's bound
   (rdcu_stop_fenced) set by each case; kprintf into a buffer; CRC-32. Each case
   is a suspend: the disk registered by the watch, the stop's hold
   (rdcu_stor_hold), the device gone and the watch run, the start's end
   (rdcu_stor_hold_started), then what comes back, the watch run again, and
   whether a DOS request waits (hold_wait), with the clock moved. */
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
#define UsbLog(l, ...) kprintf(__VA_ARGS__)
#undef LOG_INFO
#define LOG_INFO 0

static unsigned checks, failures;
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

/* rdcustor.c's disk, the fields rdcubm.c and rdcuhold.c read */
struct sdisk {
    struct blkdev b;
    int slot;
    u32 gen;
    u32 reg;
    int bios;
    u32 said, used, lost, spent, lostgen;
    u32 held, hcrc, hgone;
};
static struct sdisk sd[SCSI_MAX_SLOTS];
static struct wincb cbm;
struct wincb *cb = &cbm;
static u32 departed;
static u8 bouncemem[BOUNCE_SIZE + 8192];
u8 *bounce = bouncemem;
static struct rdcu_i13disks i13cache;   /* the shell's whole map: rdcubm.c writes its record 0051 fields */
#define i13mem i13cache.disk
static u8 *i13map = i13mem;
static struct rdcu_biosin bin;
static struct rdcu_biosin *bios_in = &bin;

/* each slot's medium: a byte that every sector of it carries, and the sectors it holds */
static u8 fill[SCSI_MAX_SLOTS];
static u32 fail_lba = 0xFFFFFFFFUL;     /* a sector that cannot be read */
static unsigned reads, registers, unregisters;
static u32 read_hi;                     /* bits 32 and up of the last sector read */
static u32 now_ms;
static u32 read_ms;                     /* each read moves the clock by this much: a slow device */
static u32 fenced;

static u64 secs512(struct sdisk *s)
{
    return s->b.sectors;
}

int blk_read_abs(struct blkdev *d, u64 lba512, u32 cnt512, void *buf)
{
    struct sdisk *s = (struct sdisk *)d->priv;
    reads++;
    read_hi = (u32)(lba512 >> 32);
    now_ms += read_ms;
    if (lba512 == fail_lba || lba512 + cnt512 > d->sectors) return -1;
    memset(buf, fill[s->slot] ^ (u8)lba512, cnt512 * 512);
    return 0;
}

typedef unsigned long ULONG;

ULONG OsTimeMs(void)
{
    return now_ms;
}

u32 rdcu_stop_fenced(void)
{
    return fenced;
}

/* ---- the storage core's slots, as rdcumsco.c gives them ---- */
typedef unsigned char UCHAR;
typedef struct { int msc; int slot; } SDEV;     /* msc: offered a storage interface */
typedef struct {
    UCHAR Present, DeviceType, MediaReady, WriteProtect, Lun, DevIndex;
    ULONG BlockSize, LastLba, LastLbaLow, LastLbaHigh, Identity, MediaGen;
    UCHAR Inquiry[36];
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
/* the core's record of a loss (rdcumssl.c), taken once; ctlink has the real one */
static int core_lost[SCSI_MAX_SLOTS];
static int RdcuMsSlotUnflushed(int i) { (void)i; return 0; }
static int UsbScsiTakeLost(int i, int leaving) { int was = core_lost[i]; (void)leaving; core_lost[i] = 0; return was; }
void rdcu_cd_watch(void) { }
static void MscDetach(SDEV *Dev) { (void)Dev; }

/* the block layer, as far as these files see it: a disk registered gets unit 0, present;
   unregistered, the unit holds no disk */
int blk_register(struct blkdev *d)
{
    registers++;
    d->index = 0;
    cbm.units[0].disk = 0;
    cbm.units[0].state = US_PRESENT;
    return 0;
}

void blk_unregister(struct blkdev *d)
{
    (void)d;
    unregisters++;
    cbm.units[0].disk = 0xFF;
    cbm.units[0].state = US_CHANGED;
}

#include "rdcuhold.c"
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
#include "rdculost.c"
#include "rdcubm.c"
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

/* a medium in slot 0: identity, its last block, its sectors' byte */
static void medium(ULONG id, ULONG last, u8 f)
{
    slots[0].Present = slots[0].MediaReady = 1;
    slots[0].DeviceType = 0;
    slots[0].BlockSize = 512;
    slots[0].LastLba = last;
    slots[0].Identity = id;
    slots[0].MediaGen++;
    fill[0] = f;
}

/* the device leaves, as UsbShutdown detaches it at the stop */
static void gone(void)
{
    SDEV v;
    v.msc = 1;
    v.slot = 0;
    stor_detach(&v);
    slots[0].Present = slots[0].MediaReady = 0;
}

/* a machine with one stick in slot 0, registered by the watch, its unit at 63 */
static void machine(void)
{
    memset(sd, 0, sizeof(sd));
    memset(slots, 0, sizeof(slots));
    memset(&cbm, 0, sizeof(cbm));
    memset(&hold, 0, sizeof(hold));
    cbm.nunits = 1;
    cbm.units[0].disk = 0xFF;
    cbm.units[0].lba = 63;
    fail_lba = 0xFFFFFFFFUL;
    reads = registers = unregisters = 0;
    now_ms = 1000;
    read_ms = 0;
    fenced = 0;
    loglen = 0;
    logbuf[0] = 0;
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    match_all();                        /* no BIOS disk: the stick serves none */
}

/* the stop, the device gone and the watch at the stop's end, then the start at t */
static void suspend(u32 t)
{
    rdcu_stor_hold();
    gone();
    rdcu_stor_watch();
    now_ms = t;
    rdcu_stor_hold_started();
}

int main(void)
{
    u32 r0;
    int i17;

    /* 1. the stick back after the start: served as before, never unregistered */
    machine();
    check(sd[0].reg == 1 && registers == 1, "1: the stick registered");
    r0 = reads;
    rdcu_stor_hold();
    check(sd[0].held == 1 && hold.n == 1 && reads == r0 + 2, "1: held, sector 0 and the unit's first sector read");
    check(strstr(logbuf, "held across the suspend") != NULL, "1: the log says so");
    gone();
    rdcu_stor_watch();
    check(sd[0].reg == 1 && unregisters == 0 && cbm.units[0].state == US_PRESENT, "1: gone at the stop: still registered, the unit present");
    check(hold_wait() == 1, "1: a request waits before the start");
    now_ms = 2000;
    rdcu_stor_hold_started();
    check(hold_wait() == 1, "1: a request waits after the start, the stick not back");
    rdcu_stor_watch();
    check(sd[0].held == 1, "1: an empty slot: held still");
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    check(sd[0].held == 0 && hold.n == 0 && sd[0].reg == 1 && unregisters == 0 && registers == 1,
          "1: back: served as before, not unregistered nor registered again");
    check(sd[0].gen == slots[0].MediaGen && sd[0].used == 0, "1: its commands go to the medium now there");
    check(hold_wait() == 0, "1: the request served");
    check(strstr(logbuf, "is back: served as before") != NULL && hold.back == 1, "1: said and counted");

    /* 1b. the stop's flush failed, and the stick left with it: marked while held, and the
       mark stands once it is served again (section 4.55) */
    machine();
    rdcu_stor_hold();
    gone();
    core_lost[0] = 1;
    rdcu_stor_watch();
    check(sd[0].held == 1 && !core_lost[0] && blk_lost_has(0x111, 0, 131072, 512), "1b: held with a loss: marked");
    now_ms = 2000;
    rdcu_stor_hold_started();
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    check(sd[0].held == 0 && unregisters == 0 && rdcu_slot_lost(0) && !rdcu_slot_lost(0), "1b: served again: told once");

    /* 2. another medium of the same identity and size: gone, the new one registered */
    machine();
    suspend(2000);
    medium(0x111, 131071, 0x33);
    rdcu_stor_watch();
    check(sd[0].held == 0 && unregisters == 1 && registers == 2, "2: other sectors: gone, the medium there registered");
    check(cbm.units[0].state == US_PRESENT && hold_wait() == 0, "2: the request served, by the disk that came");
    check(strstr(logbuf, "not those read at the stop") != NULL && hold.gone == 1, "2: said and counted");

    /* 3. another size, another identity, another LUN, another block size, the write
       protection other: gone */
    {
        int k;
        for (k = 0; k < 5; k++) {
            char what[80];
            machine();
            suspend(2000);
            medium(k == 1 ? 0x222 : 0x111, k == 0 ? 131070 : 131071, 0x5A);
            if (k == 2) slots[0].Lun = 1;
            if (k == 3) slots[0].BlockSize = 4096;
            if (k == 4) slots[0].WriteProtect = 1;
            rdcu_stor_watch();
            sprintf(what, "3.%d: another medium: gone, unregistered once", k);
            check(sd[0].held == 0 && unregisters == 1 && strstr(logbuf, "another medium, or another size") != NULL, what);
        }
    }

    /* 4. the bound: 5,000 ms after the start's end, the stick not back */
    machine();
    suspend(2000);
    now_ms = 6999;
    rdcu_stor_watch();
    check(sd[0].held == 1 && hold_wait() == 1, "4: 4,999 ms: held, a request waits");
    now_ms = 7000;
    check(hold_wait() == 0 && sd[0].held == 0 && hold.n == 0, "4: 5,000 ms: released, the request served");
    check(strstr(logbuf, "not back within the bound") != NULL, "4: said");
    rdcu_stor_watch();
    check(sd[0].reg == 0 && unregisters == 1, "4: the watch takes the disk out");
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    check(registers == 2 && sd[0].held == 0, "4: the stick coming later is a disk that came");

    /* 4b. released at the bound by the watch, the stick back under the same generation:
       taken out all the same */
    machine();
    suspend(2000);
    now_ms = 7000;
    slots[0].Present = slots[0].MediaReady = 1;     /* back as it was, the generation unchanged */
    rdcu_stor_watch();
    check(unregisters == 1 && registers == 2 && sd[0].held == 0, "4b: past the bound: out and in, though the generation is the same");

    /* 5. a request that comes long after the start, the worker not run meanwhile: its
       bound runs from its arrival */
    machine();
    suspend(2000);
    now_ms = 40000;
    hold_arrival();
    check(hold_wait() == 1, "5: a request 38 s after the start waits");
    now_ms = 44999;
    check(hold_wait() == 1, "5: 4,999 ms after its arrival: waits still");
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    check(hold_wait() == 0 && sd[0].held == 0 && unregisters == 0, "5: back: the request served by the same disk");
    machine();
    suspend(2000);
    now_ms = 40000;
    hold_arrival();
    check(hold_wait() == 1, "5b: waits");
    now_ms = 41000;
    hold_arrival();                     /* the same request taken again: no new bound */
    now_ms = 45000;
    check(hold_wait() == 0, "5b: 5,000 ms after its arrival: served");

    /* 6. a stop that is not a suspend's ends the hold: taken out though the slot shows
       the stick again under the same generation */
    machine();
    suspend(2000);
    rdcu_stor_hold_end("a stop not made for a suspend");
    check(sd[0].held == 0 && hold.n == 0 && hold_wait() == 0, "6: no longer held");
    slots[0].Present = slots[0].MediaReady = 1;
    rdcu_stor_watch();
    check(unregisters == 1 && registers == 2, "6: out and in at the watch");
    rdcu_stor_hold_end("again");
    check(strstr(logbuf, "again") == NULL, "6: nothing held: nothing said");

    /* 7. not held: a disk that serves a BIOS disk, one lost, the bound passed, a sector
       not read, a unit past 2 TB */
    {
        int k;
        static const char *const why[5] = { "it serves BIOS disk 81h", "lost", "the stop's bound has passed",
                                            "its sectors were not read", "its sectors were not read" };
        for (k = 0; k < 5; k++) {
            char what[96];
            machine();
            if (k == 0) sd[0].bios = 1;
            if (k == 1) sd[0].lost = 1;
            if (k == 2) fenced = 1;
            if (k == 3) fail_lba = 63;
            if (k == 4) cbm.units[0].lba_hi = 1;
            rdcu_stor_hold();
            sprintf(what, "7.%d: not held (%s)", k, why[k]);
            check(sd[0].held == 0 && hold.n == 0 && (k == 1 || strstr(logbuf, why[k]) != NULL), what);
            check(hold_wait() == 0, "7: no request waits");
        }
    }

    /* 8. a second suspend before the stick is back: held still, nothing read again */
    machine();
    suspend(2000);
    r0 = reads;
    rdcu_stor_hold();
    check(sd[0].held == 1 && hold.n == 1 && reads == r0 && hold.started == 0, "8: a second stop: held still, no read");
    now_ms = 9000;
    check(hold_wait() == 1, "8: no bound before the second start");
    rdcu_stor_hold_started();
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    check(sd[0].held == 0 && unregisters == 0, "8: back after the second start: as before");

    /* 9. the sectors not read when the stick is back: gone */
    machine();
    suspend(2000);
    medium(0x111, 131071, 0x5A);
    fail_lba = 0;
    rdcu_stor_watch();
    check(sd[0].held == 0 && unregisters == 1, "9: sector 0 not read on its return: gone");

    /* 10. the unit's first sector counts: another volume behind the same sector 0 */
    machine();
    suspend(2000);
    medium(0x111, 131071, 0x5A);
    cbm.units[0].lba = 64;              /* what the unit's sector reads is another's */
    rdcu_stor_watch();
    check(sd[0].held == 0 && unregisters == 1, "10: the unit's first sector other: gone");

    /* 11. nothing held: no request waits, the start changes nothing */
    machine();
    rdcu_stor_hold_started();
    check(hold.started == 0 && hold_wait() == 0, "11: no hold: no wait");

    /* 13. the bound passed while a request waits: the disk taken out before it is served */
    machine();
    suspend(2000);
    hold_arrival();
    check(hold_wait() == 1, "13: waits");
    now_ms = 7000;
    check(hold_wait() == 0 && unregisters == 1 && sd[0].reg == 0 && cbm.units[0].state == US_CHANGED,
          "13: at the bound the disk is out, its unit changed, before the request is served");

    /* 14. the sectors' reads on the return outlast the bound: taken out */
    machine();
    suspend(2000);
    now_ms = 6000;
    medium(0x111, 131071, 0x5A);
    read_ms = 600;                      /* two reads: 7,200 ms */
    rdcu_stor_watch();
    check(sd[0].held == 0 && hold.n == 0 && unregisters == 1 && registers == 2, "14: the bound passed during the reads: out and in");
    check(hold.back == 0, "14: not counted as back");

    /* 15. back under another device number: the tree's id follows it */
    machine();
    sd[0].b.owner = 3;
    suspend(2000);
    medium(0x111, 131071, 0x5A);
    slots[0].DevIndex = 5;
    rdcu_stor_watch();
    check(sd[0].held == 0 && unregisters == 0 && sd[0].b.owner == 6, "15: served as before, its id the device's now");
    machine();
    suspend(2000);
    medium(0x111, 131071, 0x5A);
    slots[0].DevIndex = 0xFF;
    rdcu_stor_watch();
    check(sd[0].b.owner == 0, "15: no device number: none");

    /* 16. what rdcuusb.c asks before it answers another stop: a hold ended counts until
       the watch has taken the disk out */
    machine();
    check(rdcu_stor_held() == 0, "16: nothing held");
    suspend(2000);
    check(rdcu_stor_held() == 1, "16: one held");
    rdcu_stor_hold_end("another stop");
    check(rdcu_stor_held() == 1 && hold.n == 0, "16: ended, not yet out: still counted");
    rdcu_stor_watch();
    check(rdcu_stor_held() == 0 && unregisters == 1, "16: out: none");

    /* 12. the figures */
    machine();
    suspend(2000);
    hold_arrival();
    hold_wait();
    medium(0x111, 131071, 0x5A);
    rdcu_stor_watch();
    hold_figures("at the end");
    check(strstr(logbuf, "disks held across a suspend 1, back 1, gone 0; requests that waited 1") != NULL,
          "12: the figures line");

    /* 17. a disk past 2^32 blocks (design record 0063, section 2.2): held and back; another
       whose last block agrees in its low 32 bits is not it */
    for (i17 = 0; i17 < 2; i17++) {
        machine();
        last_is(0, 5999999999UI64);
        slots[0].MediaGen++;
        rdcu_stor_watch();
        cbm.units[0].disk = sd[0].b.index;
        cbm.units[0].state = US_PRESENT;
        cbm.units[0].lba = 1;
        cbm.units[0].lba_hi = 1;
        suspend(2000);
        check(sd[0].held == 1 && read_hi == 1, "17: 3 TB: held, the first sector of a unit past 2 TB read");
        medium(0x111, 0xFFFFFFFFUL, 0x5A);
        if (i17) last48[0].high++;
        unregisters = 0;
        rdcu_stor_watch();
        check(sd[0].held == 0 && unregisters == (unsigned)i17, i17 ? "17: 2^32 blocks more: another disk" : "17: the same disk back");
        cbm.units[0].lba_hi = 0;
    }

    printf("holdmodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
