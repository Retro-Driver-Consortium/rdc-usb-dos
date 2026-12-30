/* rdcuclb.c - RDCUCORE.BIN on rdc-usb-core's host contract: the class side's
   binding, rdc-usb-function-drivers' glues reached through this host's table of
   upcalls (design record 0002, section 4.47.3; rdc-usb-function-drivers' record
   0008, sections 18 and 19, "What rdc-usb-dos's steps 10 and 11 call").

   Written new in rdc-usb-dos; not from WINUSB. What it gives
   rdcusvc.c's upcalls (struct rdcu_hcc_bind, rdcuhcc.h; question 817): a
   device presented to the class binding (RdcuClCbPresentReport), its absence and
   the absence's ticket (RdcuClCbAbsent, RdcuClCbAbsentDone), the port
   reset's three upcalls and a kept transfer to the adapter (RdcuClAcReset*,
   RdcuClAcXferKept), the rows' service on the worker's pass and their tick
   from the timer entry (RdcuClCbService, RdcuClCbTick); no refunction entry,
   which rdcusvc.c answers RDCU_OK, since of rdc-usb-core's cores only
   xHCI98's engine asks it and the image links the interim xHCI core. The
   twin's settings are read through rdcuos.c's answer to a name
   (OsGetConfig, the seam's, whose answers the settings check reads
   there), the class log's level is this host's. The rows
   themselves (the storage glue's through rdcustor.c, the HID glue's
   through rdcuhid.c) are registered by those files, before the first
   controller starts.

   And the storage side's parts that the class binding and the slot layer
   call (questions 987 and 988): the storage glue's row with its Attach and
   Leaving this host's, which note a device offered a storage interface,
   taken or not, and count its departure at its absence (rdcubm.c, record
   0015), as the seam's class row's detach counted it; and the slot layer's
   four hooks, the host's on the contract (rdc-usb-function-drivers' question
   901): the queue's lock a depth of this host's count of every lock held,
   as the seam's one lock was, so that a wait inside it is served inline;
   the wake the worker's; and a device's number its place in this host's
   table of devices (rdcuhcc.h), which the interface's id of a device is
   plus 1 (rdcuapid.c), 0xFF where it is not there. */
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuhcc.h"
#include "rdcuclcb.h"
#include "rdcuclut.h"
#include "rdcuosn.h"

#ifdef RDCU_DOS_AUDIO
static int audio_register(void);
#endif

/* rdc-usb-function-drivers' storage glue (its rdcumssn.h and rdcumssc.h, not
   included here beside the HID side's names) and the slot layer's hooks */
RDCUCL_STATUS MscAttach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End);
void MscLeft(RDCU_DEV *Dev);
void MscService(void);
void MscTick(void);
void *RdcuMsSlLock(void);
void RdcuMsSlUnlock(void *Token);
void RdcuMsSlWake(void);
UCHAR RdcuMsSlDevice(RDCUCL_HOST *Host);
void rdcu_stor_departed(void);          /* rdcubm.c: a device with a storage interface left */

/* rdcuos.c's answer to a setting by its name, declared by its type so that
   its one definition stays the settings check's to read (scripts/check-settings.py) */
typedef u32 rdcu_cfg_fn(const char *name, u32 dflt);
rdcu_cfg_fn OsGetConfig;

static const struct rdcu_hcc_bind cls_bind = {
    RdcuClCbPresentReport, RdcuClCbAbsent, RdcuClCbAbsentDone, RDCU_NULL, RdcuClAcResetBegin, RdcuClAcResetRestore,
    RdcuClAcResetEnd, RdcuClAcXferKept, RdcuClCbService, RdcuClCbTick
};

void rdcu_cls_ctl(RDCU_HOST *host, RDCU_CTL *ctl)
{
    (void)RdcuClAcSetCtl(host, ctl);
}

/* the worker, before the first controller starts and before the rows are
   registered */
void rdcu_cls_bind(void)
{
    RdcuClChConfig(OsGetConfig);
    RdcuClUtLevel = rdcu_log_level;
    rdcu_hcc_bind = &cls_bind;
#ifdef RDCU_DOS_AUDIO
    if (rdcu_mode == RDCU_MODE_DOS) (void)audio_register();
#endif
}

/* the storage glue's attach, which a host test gives its own in place of */
RDCUCL_STATUS (*rdcu_cls_msc_attach)(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End) = MscAttach;
static RDCU_DEV *msc_dev[RDCU_HCC_DEVS];  /* the devices offered a storage interface, not yet gone */

static RDCUCL_STATUS cls_stor_attach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End)
{
    u32 i, free = RDCU_HCC_DEVS;
    for (i = 0; i < RDCU_HCC_DEVS; i++) {
        if (msc_dev[i] == Dev) break;
        if (msc_dev[i] == RDCU_NULL && free == RDCU_HCC_DEVS) free = i;
    }
    if (i == RDCU_HCC_DEVS && free < RDCU_HCC_DEVS) msc_dev[free] = Dev;
    return rdcu_cls_msc_attach(Host, Dev, If, End);
}

static void cls_stor_leaving(RDCU_DEV *Dev)
{
    u32 i;
    for (i = 0; i < RDCU_HCC_DEVS; i++) {
        if (msc_dev[i] == Dev) {
            msc_dev[i] = RDCU_NULL;
            rdcu_stor_departed();
        }
    }
}

/* every mass storage interface (class 08h, every subclass), as the glue's own
   MscRow, its other entries the glue's */
const RDCUCL_CB_ROW rdcu_cls_stor_row = {
    "storage", 0x08, RDCUCL_CB_ANY, cls_stor_attach, cls_stor_leaving, MscLeft, MscService, MscTick, TRUE
};

/* Record 0046's streamless model: round the resident class heap up
   to 36 KB, include the binding's 64 KB command buffer and its heap
   overhead (65 KB), and reserve room
   for native storage. The per-pipe allocations still test contiguity
   and leave controller-specific costs to the core allocator. */
/* streams: 0 before a UAS binding without them, 1 with them (their rings and
   staging counted), 2 after one with them: a Bulk-Only drive's room left,
   whatever the core's layout took */
int rdcu_uas_pool_room(int streams)
{
    if (streams == 2)
        return rdcu_os.heap_size - rdcu_os.heap_used >= 8 * 1024UL &&
               rdcu_os.dma_pages - rdcu_os.dma_used >= 17;
    return rdcu_os.heap_size - rdcu_os.heap_used >= (36 + 65 + 8) * 1024UL &&
           rdcu_os.dma_pages - rdcu_os.dma_used >= 35 + 17 + (streams ? 12U : 0U);
}

/* The DOS request stays on the worker's stack across a park, including
   its mapping of the caller's bytes. Use the same budget as XFER copies. */
void rdcu_uas_copy(void *Dst, const void *Src, ULONG Bytes)
{
    UCHAR *dst = (UCHAR *)Dst;
    const UCHAR *src = (const UCHAR *)Src;
    ULONG step;

    while (Bytes != 0) {
        step = Bytes < 512 ? Bytes : 512;
        RdcuClUtCopy(dst, src, step);
        dst += step;
        src += step;
        Bytes -= step;
        if (Bytes != 0 && rdcu_on_work_stack() && rdcu_budget_spent()) {
            rdcu_park(rdcu_ms(), NULL);
        }
    }
}

void *RdcuMsSlLock(void)
{
    rdcu_lock_depth++;
    if (rdcu_lock_depth > rdcu_os.lock_max) rdcu_os.lock_max = rdcu_lock_depth;
    return RDCU_NULL;
}

void RdcuMsSlUnlock(void *Token)
{
    (void)Token;
    if (rdcu_lock_depth) rdcu_lock_depth--;
}

void RdcuMsSlWake(void)
{
    rdcu_work_wake = 1;
}

/* a device's place in the host's table, 0xFF where it is not there */
UCHAR rdcu_cls_dev_place(RDCU_DEV *d)
{
    u32 i;
    for (i = 0; d != RDCU_NULL && i < RDCU_HCC_DEVS; i++)
        if (rdcu_hcc_devs[i].dev == d) return (UCHAR)i;
    return 0xFF;
}

UCHAR RdcuMsSlDevice(RDCUCL_HOST *Host)
{
    return rdcu_cls_dev_place(Host != RDCU_NULL ? RdcuClChDev(Host) : RDCU_NULL);
}

#ifdef RDCU_DOS_AUDIO
#include "rdcuaubr.h"
#include "rdcuaumb.h"
#include "rdcuaudv.h"
#include "rdcuaud3.h"

/* the binding's hooks, this host's (rdcuaubd.inc) */
static void aud_refused(const char *what, ULONG held, ULONG restart, ULONG refill, ULONG late)
{
    rdcu_logf(0, "dos: USB audio start refused (%s). Queue %lu ms, restart lead %lu ms, "
              "refill %lu ms, service lateness %lu ms (%s).\n",
              what, held, restart, refill, late, RdcuClAcIsoEstimated ? "estimate" : "measured");
}

static void aud_row_refused(void)
{
    rdcu_log("dos: audio: class row unavailable\n");
}

static int aud_split(RDCU_DEV *d, const RDCU_DEV_INFO *di)
{
    u8 place = rdcu_cls_dev_place(d);

    (void)di;
    return place != 0xFF && rdcu_hcc_devs[place].host->type == HCC_EHCI;
}

static int aud_bdf(RDCU_DEV *d, u32 *bdf)
{
    u8 place = rdcu_cls_dev_place(d);

    if (place == 0xFF) return 0;
    *bdf = rdcu_hcc_devs[place].host->bdf;
    return 1;
}

static u32 aud_ticks(void)
{
    return rdcu_ticks();
}

static int aud_left_out(const char *line)
{
    if (!(rdcu_own & RDCU_SW_NOSND)) return 0;
    rdcu_log(line);
    return 1;
}

#include "rdcuaubd.inc"
#endif
