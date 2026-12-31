/* rdcustor.c - RDCUCORE.BIN, the fourth milestone: the host side of
   rdc-usb-function-drivers' storage core and of the body's block layer on DOS.

   Written new in rdc-usb-dos (design record 0002, section 4.5); not from WINUSB.
   What is here: the storage core's registration and its upcall
   (OsScsiMediaChange); a disk of the block layer (rdcublk.c, WINUSB's blk.c)
   for each slot of the storage core that holds a medium, its reads and writes
   SCSI commands through UsbScsiExecute; what blk.c asks of its host (rdcublk.h);
   the requests the shell hands over (a DOS device request, an INT 13h transfer)
   taken in the timer entry and served by the worker; the BIOS disks' sectors read
   at INIT before the take-over, and the take-over's match of a disk to a BIOS
   disk, by the sector count and four sectors, an ambiguous match refused
   (rdcubm.c; since section 4.34, a BIOS disk with no boot signature matched
   on its count and sector 0 where nothing else could be taken for it).
   Since record 0002, section 4.25: blocks of 512 to 4,096 bytes, which blk.c
   shows DOS as 512-byte sectors; and a device stopped for its removal, its
   cache flushed first (rdcuej.c), which the test build also answers to DOS's
   own eject call. Since section 4.28: every present disk's cache flushed before
   the controllers stop (rdcu_stor_flush, by blk.c's blk_flush_all, each disk's
   flush rdcufl.c's, the stop's bound asked before each).
   Since record 0002, section 4.29: removable units polled by the storage core
   every 1,500 ms (UsbScsiPollMs), as WINUSB's msc_tick polls them, so that a
   card put into a reader, changed or taken out is seen with nothing sent to
   it; a disk whose medium changed refused, and the one unit attention a new
   medium's first command may meet sent once more.

   The enhanced mode VxD builds this file too (RDCU_POLL_CLASSES; design record
   0010, section 9): the disks, their commands and the slots' watch, with
   src/vxd/rdcuvsto.c in place of the DOS image's requests, holds and boot match.

   Every function here runs inside a call into the image, interrupts off; those
   that make SCSI commands run on the work stack, where the commands' waits park
   (sections 4.2 to 4.4). */
/* on the contract (record 0002, section 4.47.3): the slot layer's contract form
   (rdcumssc.h, which includes rdcumssn.h), the storage glue's row given to the
   class binding through this host's own, and this host's names for the rest
   of the seam's it keeps (rdcuosn.h) */
#include "rdcuhost.h"
#include "rdcumssc.h"
#include "rdcumssg.h"
#include "rdcucpu.h"
#include "rdcuosn.h"
#ifndef RDCU_POLL_CLASSES
#include "rdcuhcc.h"
extern const RDCUCL_CB_ROW rdcu_cls_stor_row;     /* rdcuclb.c */
#endif
#include "rdcutest.h"
#include "rdcublk.h"
#include "rdcucdl.h"
#include "rdcuclac.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuvdsk.h"
#endif

/* The write watch keys on the original DOS buffer. The storage core
   must send a DOS block request in one UAS command. */
#if BOUNCE_SIZE > RDCUCL_AC_MAX_TRANSFER
#error DOS block transfer exceeds the UAS command limit
#endif

struct wincb *cb;
int rdcu_blk_debug = 1;
#ifndef RDCU_POLL_CLASSES
static u32 test_eject;          /* the test build's RdcUsbTestEject (record 0002, section 4.25) */
#endif

/* WINUSB's interval for its removable units (msc.c 510, msc_tick), given to the
   storage core as UsbScsiPollMs (rdc-usb-function-drivers' record 0009, change S1;
   record 0002, section 4.29) */
#define STOR_POLL_MS    1500
#ifndef RDCU_POLL_CLASSES
extern u32 rdcu_test_build;     /* rdcuos.c: 1 in the test build */

static struct rdcu_req *req_dos, *req_i13;
static struct rdcu_hand *boot_hand;     /* mode 2: the loader's hand-over block (record 0017, section 10.5) */
static u8 *i13map;
static struct rdcu_biosin *bios_in;
static u32 stor_on;

/* mode 2, RDCUBOOT.BIN (design record 0017, sections 3 and 10.3): the control block is the
   image's own, so that the block layer has one, with no unit, no BPB and no DOS; the disk the
   loader starts is chosen at the boot wait's end (rdcubm.c, boot_pick) */
static struct wincb boot_cb;
static u32 boot_disk, boot_wait_ms;
#else
static u32 stor_on;
#endif

static struct {
    u32 media_changes, unit_changes, registered, unregistered;
    u32 dos_reqs, i13_reqs, i13_errors, rw_errors, reads, writes;
    u32 nested, attentions;
} st;

/* ---- what blk.c asks of its host (rdcublk.h) ---- */

void *rdcu_memcpy(void *d, const void *s, u32 n)
{
    UsbMemCpy(d, s, n);
    return d;
}

void *rdcu_memset(void *d, int c, u32 n)
{
    UsbMemSet(d, c, n);
    return d;
}

int rdcu_memcmp(const void *a, const void *b, u32 n)
{
    return UsbMemCmp(a, b, n);
}

/* WINUSB's kprintf: here the log, port E9h, inside the call */
void kprintf(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    UsbVFormat(line, sizeof(line), fmt, ap);
    va_end(ap);
    rdcu_log("dos: blk: ");
    rdcu_log(line);
}

/* CRC-32 (the polynomial of IEEE 802.3, as zlib's), bit by bit: no table */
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

/* the heap: blk.c's bounce and sector buffers are not given to a controller */
void *kmalloc_align(u32 size, u32 align)
{
    (void)align;
    return OsAlloc(size);
}

/* plat_rm is WINUSB's, arrived in rdcuplat.c: a real-mode segment:offset as a
   linear address, which page table 0 maps as the caller sees it: one to one in
   real mode, the VCPI server's table in V86 mode (record 0002, section 4.5) */

#ifndef RDCU_POLL_CLASSES
void plat_unit_changed(int unit)
{
    (void)unit;
    st.unit_changes++;
}
#endif

/* ---- 64-bit arithmetic in 32-bit halves (rdcublk.h): in a file of its own, which
   the host test of design record 0005, section 4, builds alone ---- */
#include "rdcuq64.c"

/* ---- the storage core: its class row and its upcall ---- */

/* the storage glue's row with this host's Attach and Leaving, which count the
   departures (rdcuclb.c; record 0015) */

/* (on the contract the slot layer's four hooks are rdcuclb.c's) */

void OsScsiMediaChange(int Slot)
{
    (void)Slot;
    st.media_changes++;
}

/* ---- a disk of the block layer for each slot holding a medium ---- */

struct sdisk {
    struct blkdev b;
    int slot;
    u32 gen;                    /* the slot's medium generation when registered */
    u32 reg;                    /* registered with blk.c */
    int bios;                   /* the BIOS disk it serves, -1 none */
    u32 said;                   /* the medium generation whose block size was said not served, plus one */
    u32 used;                   /* a command of this disk's has been sent since it was registered */
    u32 lost;                   /* a departure met by its own command: nothing more is sent (record 0015) */
    u32 spent;                  /* a removal was refused for a kept loss of it (section 4.55) */
    u32 lostgen;                /* the medium generation of a disk lost so, plus one; 0 none */
    u32 held;                   /* held across a suspend (record 0002, section 4.42): rdcuhold.c */
    u32 hcrc;                   /* the CRC-32 of its sectors read at the stop */
    u32 hgone;                  /* its hold ended: the slots' watch takes it out */
};
static struct sdisk sd[SCSI_MAX_SLOTS];
static SCSI_REQ sreq;
static OS_EVENT sreq_ev;

static void sreq_done(SCSI_REQ *r)
{
    (void)r;
    OsEventSet(&sreq_ev);
}

/* the block sizes served (record 0002, section 4.25): 512 to 4,096 bytes, a power of
   two. blk.c shows DOS 512-byte sectors over any of them, a write of part of a block
   read, changed and written whole (its blk_write_abs) */
static int size_served(u32 bs)
{
    return bs == 512 || bs == 1024 || bs == 2048 || bs == 4096;
}

/* the disk's size in 512-byte sectors, as blk.c and the BIOS count it */
static u64 secs512(struct sdisk *s)
{
    return rdcu_mul64(s->b.sectors, s->b.ssize / 512);
}

/* the slot's medium generation now: another than the disk's when the storage core
   has read a new medium, or no medium, since the disk was registered */
static u32 slot_gen(int slot)
{
    SCSI_SLOT_INFO si;
    UsbScsiGetSlot(slot, &si);
    return si.MediaGen;
}

/* one READ(10) or WRITE(10) of the disk's: rdcurw.c, after rdcubm.c */
static int sd_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr);

/* the disk's flush, blk_flush_all's (record 0002, section 4.28): rdcufl.c's,
   the stop's bound asked before each disk */
#include "rdcufl.c"

static int sd_flush(struct blkdev *d)
{
    u32 failed = fl.failed;
    int r = rdcu_slot_flush(((struct sdisk *)d->priv)->slot);
    /* section 4.55: a flush the drive failed is told to no removal by this; one passed
       over sent nothing, and the drive still holds its data */
    if (r == -1 && fl.failed != failed) blk_lost_set(d->key, d->key2, d->sectors, d->ssize);
    return r;
}

#ifdef RDCU_POLL_CLASSES
/* nothing more is sent for a request its caller gave up */
static int vsd_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int wr)
{
    return rdcu_vdisk_given_up() ? -2 : sd_rw(d, lba, cnt, buf, wr);
}
static struct blkops sd_ops = { vsd_rw, sd_flush, NULL };
#else
static struct blkops sd_ops = { sd_rw, sd_flush, NULL };
#endif

static void copy_text(char *out, const u8 *in, int n)
{
    int i, k = 0;
    for (i = 0; i < n; i++) out[k++] = (char)((in[i] >= 0x20 && in[i] < 0x7F) ? in[i] : ' ');
    while (k > 0 && out[k - 1] == ' ') k--;
    out[k] = 0;
}

/* ---- the disks held across a suspend (record 0002, section 4.42; issue 0016): in a
   file of its own, which the host test builds with rdcubm.c ---- */
#ifdef RDCU_POLL_CLASSES
#define hold_slot(s, si) 0              /* the DOS image's, across a suspend */
#else
#include "rdcuhold.c"
#endif

/* ---- the BIOS disks (record 0002, sections 4.5 and 4.34), the departures and the
   slots watched (record 0015): in a file of its own, which the host test builds
   alone ---- */
#include "../include/rdcuho.h"    /* the stopped places: RDHO_STOP */
#define RDCU_STOP_KEEP 1
#include "../common/rdcustop.c"
#include "rdcubm.c"
#ifndef RDCU_POLL_CLASSES
#include "rdcubscr.c"

u32 rdcu_stor_scratch(void)
{
    return bios_in != NULL ? bios_scratch(bios_in, 0, (u32)cb->drvseg << 4) : 0;
}
#endif

/* ---- record 0046, section 9.4: whether a disk of that size may be one the BIOS
   numbers ---- */
#ifndef RDCU_POLL_CLASSES
/* the loader starts from Bulk-Only alone at SuperSpeed, whatever the drive
   offers */
int rdcu_uas_hold_bot(RDCU_DEV *Dev, int HasBot)
{
    RDCU_DEV_INFO info;

    (void)HasBot;
    if (rdcu_mode != RDCU_MODE_BOOT) return 0;
    return RdcuDevInfo(Dev, &info) != RDCU_OK || info.Speed >= RDCU_SPEED_SUPER;
}

/* hi:lo, the sectors of 512 bytes. Every BIOS hard disk but one whose device
   path names another interface than USB is compared; one with no count is a
   yes, and so is the loader, whose disks are not these. */
int rdcu_uas_bios_may_be(ULONG lo, ULONG hi)
{
    u32 k;

    if (rdcu_mode == RDCU_MODE_BOOT) return 1;
    for (k = 0; k < nbd; k++) {
        if (bd[k].other) continue;
        if (!bd[k].secs_lo && !bd[k].secs_hi) return 1;
        if (bd[k].secs_lo == lo && bd[k].secs_hi == hi) return 1;
        /* 2^32 blocks or more on the drive: any disk that large */
        if (lo == 0xFFFFFFFFUL && hi == 0xFFFFFFFFUL && bd[k].secs_hi) return 1;
    }
    return 0;
}
#endif

/* ---- a disk's reads and writes, and the INT 13h transfers served (record 0015): in a
   file of its own, which the host test builds with rdcubm.c and blk.c ---- */
#include "rdcurw.c"

/* ---- a device stopped for its removal (record 0002, section 4.25) ---- */
int rdcu_slot_bios(int slot)
{
    return slot >= 0 && slot < SCSI_MAX_SLOTS && sd[slot].reg && sd[slot].bios >= 0;
}

#include "rdcuej.c"

#ifdef RDCU_POLL_CLASSES
#include "rdcuvsto.c"
#else

/* ---- the requests the shell hands over ---- */

/* the timer entry: a request block's new request taken, the worker woken */
u32 rdcu_stor_take(u32 arg)
{
    struct rdcu_req *r = arg == RDCU_TA_DOS ? req_dos : arg == RDCU_TA_I13 ? req_i13 : NULL;
    if (r == NULL) return 0;
    if (r->state == RDCU_RQ_NEW) {
        r->state = RDCU_RQ_TAKEN;
        rdcu_work_wake = 1;
        if (r == req_dos) hold_arrival();   /* section 4.42: a wait's bound runs from here */
    }
    return r->state;
}

u32 rdcu_stor_present(void)
{
    u32 i, mask = 0;
    if (!stor_on) return 0;
    for (i = 0; i < cb->nunits && i < 32; i++)
        if (cb->units[i].state & US_PRESENT) mask |= 1UL << i;
    return mask;
}

/* ---- the link to the Windows 9x boot VxD (record 0051, sections 5.1 and 6): the BIOS
   disks it names, the units given no disk, a BIOS disk found again ---- */
#include "rdcuwbs.c"

/* The test build only (RdcUsbTestEject): DOS's own eject call, INT 21h 440Dh with CL
   49h, on one of this driver's units stops the unit's USB device by rdcu_stor_eject, as
   record 0012's RDCU_FN_USBEJECT will, so that a reading can make the removal before
   the DOS tool exists. A device of which any slot serves a BIOS disk is refused by
   rdcu_stor_eject (DOS has drives of it through the BIOS, whose buffers this cannot
   see). The release build passes the call to blk.c, which answers "unknown command"
   as before. 1: answered here. */
static int eject_call(u8 *pkt)
{
    struct winunit *u;
    struct blkdev *d = NULL;
    struct sdisk *s;
    SCSI_SLOT_INFO si;
    u16 status;
    int r;
    if (!test_eject || pkt[2] != 0x13 || (pkt[0x0D] != 0x08 && pkt[0x0D] != 0x48) || pkt[0x0E] != 0x49 ||
        pkt[1] >= cb->nunits)
        return 0;
    u = &cb->units[pkt[1]];
    if ((u->state & US_PRESENT) && u->disk != 0xFF) d = blk_get(u->disk);
    if (d == NULL || d->ops != &sd_ops) {
        status = 0x8102;                /* error, done, not ready */
    } else {
        s = (struct sdisk *)d->priv;
        UsbScsiGetSlot(s->slot, &si);
        kprintf("%c: the eject call (the test build): device %u\n", 'A' + cb->firstdrive + pkt[1], si.DevIndex);
        r = rdcu_stor_eject(si.DevIndex);
        /* done; not ready; general failure (refused); write fault */
        status = (u16)(r == USB_OK ? 0x0100 : r == USB_ERR_NODEV ? 0x8102 : r == USB_ERR_BUSY ? 0x810C : 0x810A);
    }
    *(u16 *)(pkt + 3) = status;
    return 1;
}

/* the worker: the requests taken, each run to its end, waits parked */
void rdcu_stor_serve(void)
{
    if (!stor_on) return;
    /* section 4.42: while a disk is held across a suspend, a DOS request waits, the
       shell's calls running the worker meanwhile */
    if (req_dos != NULL && req_dos->state == RDCU_RQ_TAKEN && !hold_wait()) {
        st.dos_reqs++;
        if (!eject_call((u8 *)req_dos->lin)) blk_dos_request((u8 *)req_dos->lin);
        req_dos->state = RDCU_RQ_DONE;
    }
    /* record 0051, section 6: a call for a BIOS disk to be found again after Windows waits */
    if (req_i13 != NULL && req_i13->state == RDCU_RQ_TAKEN &&
        !rdcu_wb_i13_wait(((struct i13req *)req_i13->lin)->disk & 0x7FFFFFFFUL)) {
        serve_i13((struct i13req *)req_i13->lin);
        req_i13->state = RDCU_RQ_DONE;
    }
}

/* Record 0002, section 4.28 (question 201): every present disk's cache flushed
   before the controllers stop, at Windows' start and before an APM suspend (the
   stop of section 4.15, rdcuusb.c's apm_stop). Work context: the commands park. */
void rdcu_stor_flush(const char *why)
{
    u32 n0, e0, p0;
    if (!stor_on) return;
    n0 = fl.flushes;
    e0 = fl.failed;
    p0 = fl.passed;
    blk_flush_all();
    kprintf("%s: %lu disk(s) flushed, %lu not, %lu passed over at the bound\n", why,
            fl.flushes - n0 - (fl.failed - e0), fl.failed - e0, fl.passed - p0);
}

/* ---- set up, boot, figures ---- */

static const u8 default_bpb[25] = {     /* blk.c's default: a 32 MB FAT16 shape */
    0x00, 0x02, 0x04, 0x01, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0xF8, 0x40, 0x00,
    0x3F, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00
};

/* the init entry: the shell's blocks by their linear addresses; every unit's BPB
   the default and its pointer set, so that a count the shell reports before the
   boot wait ends still gives DOS valid BPBs */
void rdcu_stor_init(const struct rdcu_params *p)
{
    u32 i, off;
    OS_ASSERT(RdcuCbUnits, (u32)&((struct wincb *)0)->units == 212);
    OS_ASSERT(RdcuCbMounted, (u32)&((struct wincb *)0)->mounted == 84);
    OS_ASSERT(RdcuUnitSize, sizeof(struct winunit) == 64);
    if (rdcu_mode == RDCU_MODE_BOOT) {
        /* no DOS: no device request, no unit (design record 0017, section 3); the INT 13h
           map and its request block are the loader's; the BIOS's hard disks the loader
           reads are matched for its numbers alone, not served (section 10.4.1) */
        cb = &boot_cb;
        req_i13 = (struct rdcu_req *)p->req_i13_lin;
        i13map = (u8 *)p->i13map_lin;
        bios_in = (struct rdcu_biosin *)p->bios_lin;  /* the BIOS's hard disks, for the take-out (section 10.4.1) */
        boot_hand = (struct rdcu_hand *)p->hand_lin;
        if (boot_hand != NULL && boot_hand->magic != RDCU_HAND_MAGIC) boot_hand = NULL;
        boot_disk = p->boot_disk;
        boot_wait_ms = p->boot_wait * 1000UL;
        if (boot_disk)
            kprintf("mode 2: no units; the USB disk started is the %lu-th of 512-byte sectors, waited for %lu s\n",
                    boot_disk, p->boot_wait);
        else
            kprintf("mode 2: no units; the USB disk started is the first of 512-byte sectors with a boot signature, "
                    "waited for %lu s\n", p->boot_wait);
        return;
    }
    if (p->cb_lin == 0) return;
    cb = (struct wincb *)p->cb_lin;
    req_dos = (struct rdcu_req *)p->req_dos_lin;
    req_i13 = (struct rdcu_req *)p->req_i13_lin;
    i13map = (u8 *)p->i13map_lin;
    bios_in = (struct rdcu_biosin *)p->bios_lin;
    if (bios_in != NULL && cb->drvseg < 0xA000)
        kprintf("BIOS sector buffer own (low load)\n");
    off = cb->cb_lin - (u32)cb->drvseg * 16;
    for (i = 0; i < WIN_MAXUNITS; i++) {
        u8 *x = (u8 *)cb + WIN_BPBXOFF + i * WIN_BPBXSIZE;
        UsbMemSet(x, 0, WIN_BPBXSIZE);
        UsbMemCpy(x, default_bpb, 25);
        cb->bpbptr[i] = (u16)(off + WIN_BPBXOFF + i * WIN_BPBXSIZE);
    }
    kprintf("the control block at linear %08lx (segment %04x, offset %04lx), DOS %u.%02u, first drive %c:, "
            "units asked %u%s\n", cb->cb_lin, cb->drvseg, off, cb->dosver >> 8, cb->dosver & 0xFF,
            'A' + cb->firstdrive, cb->slotreq & 0x7F, (cb->slotreq & 0x80) ? " (the default, growing)" : "");
}

/* /WIN has no registered disks and needs only the ordinary empty slots. */
void rdcu_stor_reserve(void)
{
    blk_scan_fixed();
}

/* the worker, before UsbInit: the storage core and its class row. With /NOMSC
   the class row is not registered, so no storage device is bound: WINUSB's
   msc_probe refuses each device at the same switch (its msc.c 368; record 0002,
   section 4.8). The block layer is set up all the same: DOS was given units at
   INIT, and their requests must be answered; they stay empty. */
void rdcu_stor_register(void)
{
    if (cb == NULL) return;
    UsbScsiInit();
    UsbScsiPollMs = STOR_POLL_MS;       /* before the first attach (record 0002, section 4.29) */
    if (rdcu_opts & OPT_NOMSC) {
        rdcu_log("dos: storage: /NOMSC: USB storage is not driven\n");
    } else if (RdcuClCbRegister(&rdcu_cls_stor_row) != RDCUCL_OK) {
        rdcu_log("dos: storage: the class was not registered\n");
        return;
    }
    blk_init();
    if (bounce == NULL) {
        rdcu_log("dos: storage: no heap for the block layer\n");
        return;
    }
    stor_on = 1;
    if (rdcu_test_build) {              /* never asked in the release build */
        test_eject = OsGetConfig("RdcUsbTestEject", 0);
#ifdef RDCU_TEST_BUILD
        rdcu_ej_syncfail = OsGetConfig("RdcUsbTestSyncFail", 0);   /* rdcuej.c */
#endif
    }
    if (!(rdcu_opts & OPT_NOMSC)) kprintf("the storage core: %lu slots\n", UsbScsiSlotCount);
}

/* the worker, at the boot wait's end: the disks found matched with the BIOS disks,
   then the units made (blk.c's blk_scan_fixed, which attaches every disk) */
void rdcu_stor_boot(void)
{
    u32 t0;
    if (!stor_on) return;
    rdcu_stor_watch();
    if (rdcu_mode == RDCU_MODE_BOOT) {
        /* the disk waited for, as WINUSB's find_disk waits for it, the worker's passes
           made meanwhile; no BIOS disk matched and no unit made (design record 0017,
           section 10.3) */
        t0 = OsTimeMs();
        while (!boot_pick(boot_disk) && OsTimeMs() - t0 < boot_wait_ms) {
            UsbWorkerIteration();
            rdcu_stor_watch();
            OsSleepMs(100);
        }
        kprintf("mode 2: %s after %lu ms\n", bd[0].state == BS_SERVED ? "the disk chosen" : "no disk chosen",
                OsTimeMs() - t0);
        /* the disk's size and identity for the loader's INT 13h service and its start again
           (design record 0017, sections 10.4 and 10.5) */
        if (boot_hand != NULL && bd[0].state == BS_SERVED && bd[0].s != NULL) {
            u64 n = secs512(bd[0].s);
            /* INT 13h's transfers reach 2^32 - 1 sectors (rdcurw.c), so it answers for no more */
            if (bd[0].s->b.ssize == 512 && hi32(n) != 0) n = 0xFFFFFFFFUL;
            boot_hand->secs_lo = lo32(n);
            boot_hand->secs_hi = hi32(n);
            boot_hand->key = bd[0].key;
            /* the BIOS's own hard disks: which the loader takes out of its numbers
               (design record 0017, sections 6 and 10.4.1) */
            boot_hand->nbios = boot_takeout(boot_hand->bios);
        }
        return;
    }
    kprintf("%u BIOS disk(s), %u read for the match; %u drive(s) DOS has of them%s\n", cb->nbios, nbd,
            cb->nmounted == 0xFF ? 0 : cb->nmounted, cb->nmounted == 0xFF ? " (FreeDOS: every FAT partition)" : "");
    match_all();
    blk_scan_fixed();
    kprintf("%u unit(s) from %c:, %u disk(s)\n", cb->nunits, 'A' + cb->firstdrive, blk_count());
}

void rdcu_stor_summary(void (*say)(const char *fmt, ...))
{
    u32 k, i;
    if (!stor_on) return;
    if (rdcu_mode == RDCU_MODE_BOOT) {
        /* the loader shows these lines (drafts, design record 0017, question 425) */
        if (bd[0].state == BS_SERVED && bd[0].s != NULL) {
            say("RDCUBOOT: the USB disk %s, %lu MB, is drive 80h\n", bd[0].s->b.model,
                lo32(rdcu_shr64(secs512(bd[0].s), 11)));
            boot_takeout_say(say);
        } else if (boot_disk)
            say("RDCUBOOT: no USB disk %lu of 512-byte sectors within %lu s\n", boot_disk, boot_wait_ms / 1000);
        else
            say("RDCUBOOT: no USB disk of 512-byte sectors with a start sector within %lu s\n", boot_wait_ms / 1000);
        return;
    }
    for (k = 0; k < nbd; k++) {
        if (bd[k].state == BS_SERVED && bd[k].s != NULL)
            say("RDCUDOS: BIOS disk %02xh is the USB disk %s: its INT 13h calls are served here\n", 0x80 + k,
                bd[k].s->b.model);
        else if (bd[k].state == BS_AMBIGUOUS)
            say("RDCUDOS: BIOS disk %02xh matches more than one USB disk: not served\n", 0x80 + k);
    }
    for (i = 0; i < cb->nunits; i++) {
        struct winunit *u = &cb->units[i];
        char lab[12];
        if (!(u->state & US_PRESENT)) continue;
        copy_text(lab, u->label, 11);
        say("RDCUDOS: drive %c: a USB disk's partition %u, %lu sectors%s%s\n", 'A' + cb->firstdrive + i, u->part,
            u->sectors, (u->state & US_FOREIGN) ? ", a placeholder: " : "", (u->state & US_FOREIGN) ? lab : "");
    }
    for (i = 0; i < (u32)blk_count(); i++) {
        struct blkdev *d = blk_get((int)i);
        if (d->past)
            say("RDCUDOS: the disk %s: %u partition(s) past its end get no drive letter\n", d->model, d->past);
    }
    rdcu_cd_summary(say);
}

void rdcu_stor_figures(const char *when)
{
    if (!stor_on) return;
    UsbLog(LOG_INFO, "dos: figures %s: storage: disks registered %u, unregistered %u, media changes %u, "
           "unit changes %u, unit attentions %u; device requests %u, INT 13h transfers %u (errors %u); SCSI reads %u, writes %u, "
           "errors %u; flushes %u (failed %u, passed over %u)\n", when, st.registered, st.unregistered,
           st.media_changes, st.unit_changes, st.attentions, st.dos_reqs, st.i13_reqs, st.i13_errors, st.reads, st.writes,
           st.rw_errors, fl.flushes, fl.failed, fl.passed);
    hold_figures(when);
    rdcu_cd_figures(when);
}

#endif /* RDCU_POLL_CLASSES */
