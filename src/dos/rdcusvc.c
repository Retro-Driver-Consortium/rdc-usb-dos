/* rdcusvc.c - RDCUCORE.BIN on rdc-usb-core's host contract: the services
   of its src/include/rdcuhost.h (RdcuSvc*) on the DOS host, over the heap,
   the DMA pages, the waits and configuration space of rdcuos.c (design
   record 0002, section 4.47; rdc-usb-core record 0056, step 10).

   Written new in rdc-usb-dos; not from WINUSB. The model of a host was
   rdc-usb-core's fake host (its tests/host/fakehost.c), read for the
   services' order of answers, not copied.

   Every service runs inside a call into the image: 32-bit, ring 0, flat,
   one processor, interrupts off. A controller's interrupt reaches the image
   only as a call of its own (record 0004's stage 4, question 893), which the
   shell never makes while another call into the image runs: RdcuSvcIrqSync
   calls its function directly, and the addition is a plain read and write.

   One set of services in the image (design record 0034, section 11.2;
   question 919): the handles of rdc-usb-core's rdcutbt.h, the Thunderbolt
   and USB4 connection managers' and the hot plug's, are rdcutsv.c's. Each
   of the eleven services those handles call with a handle gives such a
   handle, told by rdcu_tsv_is from its first four bytes, to rdcutsv.c's
   own name before it reads anything of a controller's record, whose first
   member is its own magic (rdcuhcc.h); the nine they call with none are
   this file's for every caller, the fine count and the exchange
   rdcutsv.c's. */

#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcuini2.h"
#include "rdcutest.h"
#include "rdcuhcc.h"
#include "rdcusrg.h"
#include "rdcutsv.h"
#include "rdcuxfer.h"

RDCU_C_ASSERT(HccMagicFirst, RDCU_OFFSET(struct RdcuHost, magic) == 0);
RDCU_C_ASSERT(HccMagicNotTsv, RDCU_HCC_MAGIC != RDCU_TSV_MAGIC);

/* the event in RDCU_EVENT's storage: rdcuos.c's flag first, so that its
   wait and the timer's look at a parked wait read it */
typedef struct {
    volatile u32 signaled;
    u32 kind;                   /* RDCU_EVENT_SYNCHRONIZATION or _NOTIFICATION */
} SVC_EV;
RDCU_C_ASSERT(SvcEventFits, sizeof(SVC_EV) <= sizeof(RDCU_EVENT));
#define SEV(e) ((SVC_EV *)(void *)(e))

u32 rdcu_svc_lock_held;
const struct rdcu_hcc_bind *rdcu_hcc_bind;

/* ---- memory ---- */
void *RdcuSvcMemAlloc(RDCU_SIZE size)
{
    return rdcu_heap_alloc((u32)size);
}

void RdcuSvcMemFree(void *p)
{
    rdcu_heap_free(p);
}

static int pow2(RDCU_SIZE v)
{
    return v != 0 && (v & (v - 1)) == 0;
}

/* Whole pages from the pool: an alignment above a page taken as asked; a
   boundary kept as asked, the block's physical pages not across a multiple
   of it (record 0002, section 4.47; design record 0037, step 3) */
void *RdcuSvcDmaAlloc(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary,
                      RDCU_DEVADDR *devaddr)
{
    RDCU_SIZE a = align < 4096 ? 4096 : align;
    u32 phys;
    void *p;
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_dma_alloc(host, size, align, boundary, devaddr);
    *devaddr = 0;
    if (size == 0 || (align != 0 && !pow2(align)) || (boundary != 0 && (!pow2(boundary) || size > boundary)))
        return RDCU_NULL;
    p = rdcu_dma_take_within((u32)size, (u32)a, (u32)boundary, &phys);
    if (p != RDCU_NULL) *devaddr = phys;
    return p;
}

/* A controller whose memory is kept never gives a page back (record 0002,
   section 2: memory a controller may still reach is never handed out again) */
void RdcuSvcDmaFree(RDCU_HOST *host, void *p, RDCU_SIZE size)
{
    if (rdcu_tsv_is(host)) {
        rdcu_tsv_svc_dma_free(host, p, size);
        return;
    }
    if (host->dma_kept) return;
    rdcu_dma_give(p, (u32)size);
}

void RdcuSvcDmaKeep(RDCU_HOST *host)
{
    if (rdcu_tsv_is(host)) {
        rdcu_tsv_svc_dma_keep(host);
        return;
    }
    if (!host->dma_kept) rdcu_log("dos: a controller's memory kept for the run: its halt was not proven\n");
    host->dma_kept = 1;
#if RDCU_API_V09
    rdcu_xfer_keep_domain(host);
#endif
}

/* the PCI Command register's Bus Master Enable (bit 2; PCI Local Bus
   Specification 3.0, section 6.2.2) cleared, the other bits kept, and read
   back, as the seam's OsPciBusMasterOff did, three times where it reads
   back set. A function the hot plug told gone, and a place where another one
   or none answers, is not written: what is gone masters nothing. That none
   answers is not taken from one look: it is looked at again 2 ms later. The core's word that a controller
   is gone (RDCU_CANCEL_GONE) comes from its registers and is not that: one
   whose registers alone stopped answering is written (design record 0064) */
RDCU_STATUS RdcuSvcBusMasterOff(RDCU_HOST *host)
{
    u32 cmd, id, i, wrote = 0, none = 0;
    if (host->pulled) return RDCU_OK;
    for (i = 0; i < 8; i++) {
        id = rdcu_pci_found(host->bdf, 0);
        if (id != (((u32)host->id.Device << 16) | host->id.Vendor)) {
            if (id != 0xFFFFFFFFUL || none++) return RDCU_OK;
            RdcuSvcStall(2000);
            continue;
        }
        none = 0;
        cmd = rdcu_pci_found(host->bdf, 4) & 0xFFFF;
        if (cmd == 0xFFFF) continue;            /* its identity answers and this does not: no proof */
        if (!(cmd & 4)) return RDCU_OK;
        if (wrote++ == 3) break;
        rdcu_pci_put(host->bdf, 4, cmd & ~4UL, 2);
    }
    return RDCU_E_FAILED;
}

/* ---- the locks: a depth for each, and their sum, which rdcuos.c's wait reads
   (a wait parks only with none held) ---- */
static RDCU_TOKEN take(u32 *depth)
{
    (*depth)++;
    rdcu_lock_depth++;
    if (rdcu_lock_depth > rdcu_os.lock_max) rdcu_os.lock_max = rdcu_lock_depth;
    return 0;
}

static void give(u32 *depth)
{
    if (*depth) {
        (*depth)--;
        if (rdcu_lock_depth) rdcu_lock_depth--;
    }
}

RDCU_TOKEN RdcuSvcCtlLock(RDCU_HOST *host) { return take(&host->lock_depth); }
void RdcuSvcCtlUnlock(RDCU_HOST *host, RDCU_TOKEN token) { (void)token; give(&host->lock_depth); }
RDCU_TOKEN RdcuSvcPollLock(RDCU_HOST *host) { return take(&host->poll_depth); }
void RdcuSvcPollUnlock(RDCU_HOST *host, RDCU_TOKEN token) { (void)token; give(&host->poll_depth); }
RDCU_TOKEN RdcuSvcStageLock(RDCU_HOST *host) { return take(&host->stage_depth); }
void RdcuSvcStageUnlock(RDCU_HOST *host, RDCU_TOKEN token) { (void)token; give(&host->stage_depth); }
/* the timer lock, innermost (contract 0.13), which rdc-usb-core's src/xhci takes
   around its table of logical timers (design record 0037, gap T): a depth
   counted in the sum like the others, so that no wait parks with it held */
RDCU_TOKEN RdcuSvcTimerLock(RDCU_HOST *host) { return take(&host->timer_depth); }
void RdcuSvcTimerUnlock(RDCU_HOST *host, RDCU_TOKEN token) { (void)token; give(&host->timer_depth); }

/* this host names no device by its serial number: unique, no lock */
RDCU_BOOL RdcuSvcSerialHold(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host;
    (void)dev;
    return RDCU_TRUE;
}

void RdcuSvcSerialUnhold(RDCU_HOST *host)
{
    (void)host;
}

/* one processor, interrupts off in every call into the image: indivisible as written */
RDCU_U32 RdcuSvcAtomicAdd(volatile RDCU_U32 *p, RDCU_I32 delta)
{
    *p += (RDCU_U32)delta;
    return *p;
}

/* the 386's XCHG with a memory operand, a full barrier (question 919) */
RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 value)
{
    return rdcu_tsv_xchg(p, value);
}

RDCU_U32 RdcuSvcIrqSync(RDCU_HOST *host, RDCU_IRQ_FN fn, void *context)
{
    (void)host;
    return fn(context);
}

void RdcuSvcDeliveryPolled(RDCU_HOST *host)
{
    host->polled_told++;
}

/* ---- time ---- */
void RdcuSvcStall(RDCU_U32 us)
{
    rdcu_udelay(us);
}

RDCU_U32 RdcuSvcSleep(RDCU_HOST *host, RDCU_U32 ms)
{
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_sleep(host, ms);
    /* the clock counts whole milliseconds: a start part way into one would end the minimum early,
       so a sleep's end is one step of the clock past ms (rdcuhost.h, RdcuSvcClockMs) */
    return rdcu_wait_until(rdcu_ms() + ms + (ms != 0 ? 1 : 0), RDCU_NULL, &host->cancel) == 2 ? RDCU_WAIT_CANCELLED : RDCU_WAIT_ELAPSED;
}

RDCU_U32 RdcuSvcClockMs(void)
{
    return rdcu_ms();
}

/* The time base made 64 bits by counting its wraps (question 919): the
   connection managers state a FineRate of it; the controllers still state
   none (RDCU_START.FineRate 0) */
static struct rdcu_tsv_fine fine;

void RdcuSvcClockFine(RDCU_U32 *lo, RDCU_U32 *hi, RDCU_U32 *cpu)
{
    RDCU_U32 l, h;
    rdcu_tsv_fine(&fine, rdcu_ticks(), &l, &h);
    if (lo != RDCU_NULL) *lo = l;
    if (hi != RDCU_NULL) *hi = h;
    if (cpu != RDCU_NULL) *cpu = 0;     /* one processor */
}

/* Units of 2^20 x 100 ns (104.8576 ms) since the clock's start, from the
   millisecond clock made 64 bits by counting its wraps (design record 0042,
   question 1079): units = ms x 625 / 2^16, floored once on the whole count,
   so no truncation adds up. The wrap is counted here, read at least once a
   pass of the timer entry by the poll path long before 2^32 ms pass. The
   clock does not run while an APM suspend holds the machine; the retry
   burst that reads these units is not set up on this host (RdcuSvcRetryFacts). */
static u32 units_last_ms, units_wraps;

RDCU_U32 RdcuSvcClockUnits(void)
{
    u32 ms = rdcu_ms();
    if (ms < units_last_ms) units_wraps++;
    units_last_ms = ms;
    return units_wraps * 625UL * 65536UL + (ms >> 16) * 625UL + (((ms & 0xFFFFUL) * 625UL) >> 16);
}

/* The retry burst is not set up on this host: no RdcuXhciRetrySetup, so the
   core keeps it off; and none of its facts holds here, no message signalled
   interrupt, no power state of the controller's own, no Plug and Play start
   (design record 0042, question 1079) */
void RdcuSvcRetryFacts(RDCU_HOST *host, RDCU_RETRY_FACTS *out)
{
    (void)host;
    out->MessageLost = 0;
    out->MessageBarred = 0;
    out->MessageQueryReleased = 0;
    out->MessageRemoval = 0;
    out->Powered = 0;
    out->SuspendedWhilePowered = 0;
    out->Started = 0;
    out->WindowLive = 0;
    out->LifetimeAdmitted = 0;
}

void RdcuSvcKick(RDCU_HOST *host)
{
    host->kick = 1;
}

void RdcuSvcWakeWork(RDCU_HOST *host)
{
    if (rdcu_tsv_is(host)) {
        rdcu_tsv_svc_wake_work(host);
        return;
    }
    host->wake = 1;
    rdcu_work_wake = 1;
}

/* ms from now: the deadline an RdcuSvcClockMs value, the earliest asked kept */
void RdcuSvcDeferAt(RDCU_HOST *host, RDCU_U32 ms)
{
    u32 due = rdcu_ms() + ms;
    if (!host->defer_set || (s32)(due - host->defer_due) < 0) host->defer_due = due;
    host->defer_set = 1;
}

/* the poll path runs every millisecond the timer is called (question 814):
   no finer tick to give */
void RdcuSvcTickWant(RDCU_HOST *host, RDCU_U32 us)
{
    (void)host;
    (void)us;
}

void RdcuSvcEventInit(RDCU_HOST *host, RDCU_EVENT *ev, RDCU_U32 kind)
{
    (void)host;
    SEV(ev)->signaled = 0;
    SEV(ev)->kind = kind;
}

void RdcuSvcEventSet(RDCU_HOST *host, RDCU_EVENT *ev)
{
    (void)host;
    SEV(ev)->signaled = 1;
}

void RdcuSvcEventReset(RDCU_HOST *host, RDCU_EVENT *ev)
{
    (void)host;
    SEV(ev)->signaled = 0;
}

RDCU_U32 RdcuSvcEventWait(RDCU_HOST *host, RDCU_EVENT *ev, RDCU_U32 ms)
{
    int r = rdcu_wait_until(rdcu_ms() + ms, ev, &host->cancel);
    if (r == 2) return RDCU_WAIT_CANCELLED;
    if (r == 0) return RDCU_WAIT_TIMED_OUT;
    if (SEV(ev)->kind == RDCU_EVENT_SYNCHRONIZATION) SEV(ev)->signaled = 0;
    return RDCU_WAIT_SIGNALLED;
}

/* gone replaces stopping, never the other way */
void RdcuSvcWaitCancel(RDCU_HOST *host, RDCU_U32 reason)
{
    if (rdcu_tsv_is(host)) {
        rdcu_tsv_svc_wait_cancel(host, reason);
        return;
    }
    if (reason != RDCU_CANCEL_STOPPING && reason != RDCU_CANCEL_GONE) return;
    if (host->cancel != RDCU_CANCEL_GONE) host->cancel = reason;
}

RDCU_U32 RdcuSvcWaitCancelled(RDCU_HOST *host)
{
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_wait_cancelled(host);
    return host->cancel;
}

/* ---- PCI configuration: mechanism #1, 256 bytes a function (record 0002,
   section 8); a run past them is short, its rest zeroed ---- */
static RDCU_STATUS cfg_read(u32 bdf, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    u8 *b = (u8 *)buffer;
    u32 i;
    *moved = 0;
    for (i = 0; i < length; i++) b[i] = 0;
    for (i = 0; i < length && offset + i < 256 && offset + i >= offset; i++)
        b[i] = (u8)(rdcu_pci_found(bdf, offset + i) >> (((offset + i) & 3) * 8));
    *moved = i;
    if (i == length) return RDCU_OK;
    for (i = 0; i < length; i++) b[i] = 0;
    *moved = 0;
    return RDCU_E_SHORT;
}

RDCU_STATUS RdcuSvcPciRead(RDCU_HOST *host, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    u32 i;
    u8 *b = (u8 *)buffer;
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_pci_read(host, offset, buffer, length, moved);
    if (host->cancel == RDCU_CANCEL_GONE) {
        for (i = 0; i < length; i++) b[i] = 0;
        *moved = 0;
        return RDCU_E_GONE;
    }
    return cfg_read(host->bdf, offset, buffer, length, moved);
}

RDCU_STATUS RdcuSvcPciWrite(RDCU_HOST *host, RDCU_U32 offset, const void *buffer, RDCU_U32 length,
                            RDCU_U32 *moved)
{
    const u8 *b = (const u8 *)buffer;
    u32 i;
    u32 v, bme;
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_pci_write(host, offset, buffer, length, moved);
    *moved = 0;
    if (host->cancel == RDCU_CANCEL_GONE) return RDCU_E_GONE;
    if (offset >= 256 || length > 256 - offset) return RDCU_E_PARAM;
#ifdef RDCU_TEST_MASKOWED
    /* a reading's own build, never in the release: the PCI configuration service refuses the
       write that clears UHCI's LEGSUP PIRQ enable, so the core owes its mask for good */
    if (host->type == HCC_UHCI && offset == 0xC0 && length == 2 && !(b[1] & 0x20))
    {
        host->pci_mask_refused = 1;
        return RDCU_E_FAILED;
    }
#endif
    /* after the fence at a stop's bound, until the start afresh, no write turns
       Bus Master Enable (bit 2 of the Command register's low byte, offset 4)
       on again: a start parked when the fence came ends with its controller
       cut off from memory (record 0002, section 4.47.1; question 897). Nor for one
       cut off by itself, or still to be: its core's recovery would (record 0064) */
    bme = (rdcu_hcc_fenced || host->cut || host->cut_why != RDCU_NULL) && offset <= 4 && offset + length > 4;
    if (offset <= 4 && offset + length > 4) host->bme_off = !(b[4 - offset] & 4);
    if ((length == 2 || length == 4) && (offset & (length - 1)) == 0) {
        /* aligned: a run that holds offset 4 starts there */
        v = length == 2 ? (u32)b[0] | (u32)b[1] << 8 : (u32)b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24;
        rdcu_pci_put(host->bdf, offset, bme ? v & ~4UL : v, length);
    } else {
        for (i = 0; i < length; i++)
            rdcu_pci_put(host->bdf, offset + i, offset + i == 4 && bme ? b[i] & ~4u : b[i], 1);
    }
    *moved = length;
    if (host->type == HCC_UHCI && offset == 0xC0 && length == 2) {
        /* UHCI 1.1, section 5.2.1: LEGSUP PIRQ enable is writable.
           Read back that bit alone, leaving the core to prove its mask. */
        u32 leg = rdcu_pci_found(host->bdf, offset) & 0xFFFF;
        if (!(b[1] & 0x20))
            host->pci_mask_refused = leg != 0xFFFF && (leg & 0x2000) != 0;
        if (leg == 0xFFFF || ((leg ^ ((u32)b[1] << 8)) & 0x2000)) {
            *moved = 0;
            return leg == 0xFFFF ? RDCU_E_GONE : RDCU_E_FAILED;
        }
    }
    return RDCU_OK;
}

RDCU_STATUS RdcuSvcPciReadAt(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset,
                             void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    u8 *b = (u8 *)buffer;
    u32 i;
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_pci_read_at(host, bus, device, function, offset, buffer, length, moved);
    if (bus > rdcu_os_pci_last() || device > 31 || function > 7) {
        for (i = 0; i < length; i++) b[i] = 0;
        *moved = 0;
        return RDCU_E_PARAM;
    }
    return cfg_read(bus << 8 | device << 3 | function, offset, buffer, length, moved);
}

/* the hot plug's handle (rdc-usb-core record 0059) is rdcutsv.c's; a
   controller has no route to write another function */
RDCU_STATUS RdcuSvcPciWriteAt(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset,
                              const void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    if (rdcu_tsv_is(host)) return rdcu_tsv_svc_pci_write_at(host, bus, device, function, offset, buffer, length, moved);
    (void)bus;
    (void)device;
    (void)function;
    (void)offset;
    (void)buffer;
    (void)length;
    *moved = 0;
    return RDCU_E_NOT_SUPPLIED;
}

/* the core window maps any physical address below 4 GB (plat_mmio) */
RDCU_STATUS RdcuSvcPhysMap(RDCU_HOST *host, RDCU_U32 address, RDCU_SIZE length, volatile void **va)
{
    (void)host;
    *va = plat_mmio(address, (u32)length);
    return *va != RDCU_NULL ? RDCU_OK : RDCU_E_FAILED;
}

void RdcuSvcPhysUnmap(RDCU_HOST *host, volatile void *va, RDCU_SIZE length)
{
    (void)host;
    (void)va;
    (void)length;
}

/* staging is not offered: every buffer has its device address */
RDCU_STATUS RdcuSvcXbufMap(RDCU_HOST *host, RDCU_XFER *xfer, RDCU_SIZE offset, RDCU_SIZE length, void **va)
{
    (void)host;
    (void)xfer;
    (void)offset;
    (void)length;
    *va = RDCU_NULL;
    return RDCU_E_NOT_SUPPLIED;
}

void RdcuSvcXbufUnmap(RDCU_HOST *host, RDCU_XFER *xfer, void *va)
{
    (void)host;
    (void)xfer;
    (void)va;
}

/* no store across a load: nothing kept, nothing to read back */
RDCU_U32 RdcuSvcConfigPut(RDCU_HOST *host, RDCU_U32 setting, RDCU_U32 value, RDCU_U32 keep)
{
    (void)host;
    (void)setting;
    (void)value;
    return keep == RDCU_KEEP_PERSISTENT ? RDCU_STORE_NOT_KEPT : RDCU_STORE_FAILED;
}

RDCU_U32 RdcuSvcConfigGet(RDCU_HOST *host, RDCU_U32 setting, RDCU_U32 keep, RDCU_U32 *value)
{
    (void)host;
    (void)setting;
    (void)keep;
    *value = 0;
    return RDCU_STORE_ABSENT;
}

/* ---- notices ---- */
void RdcuSvcReportFailed(RDCU_HOST *host, RDCU_U32 reason, const RDCU_FAIL_PLACE *place)
{
    (void)place;
    if (!host->failed) {
        rdcu_log("dos: a controller declared failed by its core, reason ");
        rdcu_logu(reason);
        rdcu_log("\n");
    }
    host->failed = 1;
    host->fail_reason = reason;
    RdcuSvcWakeWork(host);
}

#if RDCU_API_V09
u32 rdcu_xfer_emb_pinned;
#endif

/* The generic context owns its notice. The class binding takes its own. */
void RdcuSvcXferKept(RDCU_HOST *host, RDCU_XFER *xfer)
{
#if RDCU_API_V09
    if (rdcu_xfd_kept(xfer)) {
        host->kept_xfers++;
        /* The XMS block also holds the transfer and page list. Do not
           reclaim it at unload after an individual kept notice. */
        rdcu_xfer_emb_pinned = 1;
        return;
    }
#endif
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->xfer_kept != RDCU_NULL) rdcu_hcc_bind->xfer_kept(xfer);
    host->kept_xfers++;
}

void RdcuSvcKeptDone(RDCU_HOST *host)
{
    host->kept_done++;
}

/* a start that reaches its reset or its enable after the fence at a stop's
   bound fails there, its unwind the failed start's handshake (question 897) */
RDCU_STATUS RdcuSvcCtlStep(RDCU_HOST *host, RDCU_U32 step)
{
    if (step < 4) host->steps[step]++;
    if (rdcu_hcc_fenced && (step == RDCU_STEP_BEFORE_RESET || step == RDCU_STEP_BEFORE_ENABLE)) return RDCU_E_FAILED;
    return RDCU_OK;
}

/* ---- the devices (question 817) ---- */
#if RDCU_API_V09
static u32 xfer_presents;              /* native generations never wrap */
#endif

u32 rdcu_hcc_dev_add(struct RdcuHost *h, RDCU_DEV *dev)
{
    u32 i;
    for (i = 0; i < RDCU_HCC_DEVS; i++)
        if (rdcu_hcc_devs[i].dev == RDCU_NULL) {
            rdcu_hcc_devs[i].dev = dev;
            rdcu_hcc_devs[i].host = h;
            if (++rdcu_hcc_presents == 0) ++rdcu_hcc_presents;
            rdcu_hcc_devs[i].gen = rdcu_hcc_presents;
#if RDCU_API_V09
            rdcu_hcc_devs[i].xfer_gen = xfer_presents == 0xFFFFFFFFUL ? 0 : ++xfer_presents;
            rdcu_hcc_devs[i].xfer_state = HCC_XFER_PENDING;
            rdcu_hcc_devs[i].xfer_other_configs = 0;
            rdcu_hcc_devs[i].xfer_vid = rdcu_hcc_devs[i].xfer_pid = 0;
            rdcu_hcc_devs[i].xfer_max = rdcu_hcc_devs[i].xfer_control = rdcu_hcc_devs[i].xfer_queue = 0;
#endif
            return 1;
        }
    return 0;
}

void rdcu_hcc_dev_drop(struct RdcuHost *h, RDCU_DEV *dev)
{
    u32 i;
    for (i = 0; i < RDCU_HCC_DEVS; i++)
        if (rdcu_hcc_devs[i].dev == dev && rdcu_hcc_devs[i].host == h) rdcu_hcc_devs[i].dev = RDCU_NULL;
}

#if RDCU_API_V09
static u32 xfer_dev_id(RDCU_HOST *host, RDCU_DEV *dev)
{
    u32 i;
    for (i = 0; i < RDCU_HCC_DEVS; i++)
        if (rdcu_hcc_devs[i].dev == dev && rdcu_hcc_devs[i].host == host) return i + 1;
    return 0;
}

static u32 xfer_class(u32 cls)
{
    return cls == 8 ? HCC_XFER_STORAGE : cls == 9 ? HCC_XFER_HUB : 0;
}

static u32 xfer_config(const RDCU_DEV_INFO *di)
{
    const RDCU_U8 *d = di->Config;
    u32 left = di->ConfigLength;
    u32 state = xfer_class(di->Device[4]);

    if (di->HubMtt) state |= HCC_XFER_HUB;
    /* USB 2.0 9.6.3 and 9.6.5. Inspect every alternate, even those
       the class walk does not offer. An incomplete walk proves nothing. */
    if (d == RDCU_NULL || left < 9 || d[0] < 9 || d[1] != 2 ||
        ((u32)d[2] | (u32)d[3] << 8) != left)
        return state | HCC_XFER_UNPROVED;
    while (left) {
        if (left < 2 || d[0] < 2 || d[0] > left) return state | HCC_XFER_UNPROVED;
        if (d[1] == 4) {
            if (d[0] < 9) return state | HCC_XFER_UNPROVED;
            state |= xfer_class(d[5]);
            /* HID 1.11, Appendix B. Generic reads must not expose key reports. */
            if (d[5] == 3 && d[6] == 1 && d[7] == 1) state |= HCC_XFER_UNPROVED;
            if (d[5] == 3 && !rdcu_hid_registered()) state |= HCC_XFER_UNPROVED;
        }
        left -= d[0];
        d += d[0];
    }
    return state;
}
#endif

RDCU_STATUS RdcuSvcDevPresent(RDCU_HOST *host, RDCU_DEV *dev)
{
    RDCU_DEV_INFO di;
    RDCU_STATUS status = RDCU_OK;
    unsigned taken = 0, uncertain = 1;
#if RDCU_API_V09
    struct rdcu_hcc_dev *slot = RDCU_NULL;
    u32 generation = 0, state = HCC_XFER_UNPROVED;
#endif
    if (!rdcu_hcc_dev_add(host, dev)) rdcu_log("dos: a device presented past the host's table: not listed\n");
#if RDCU_API_V09
    else {
        slot = &rdcu_hcc_devs[xfer_dev_id(host, dev) - 1];
        generation = slot->gen;
    }
#endif
    if (RdcuDevInfo(dev, &di) == RDCU_OK) {
#if RDCU_API_V09
        if (slot != RDCU_NULL) {
            state = xfer_config(&di);
            slot->xfer_vid = (u32)di.Device[8] | (u32)di.Device[9] << 8;
            slot->xfer_pid = (u32)di.Device[10] | (u32)di.Device[11] << 8;
            slot->xfer_max = di.MaxTransfer;
            slot->xfer_control = di.MaxControl;
            slot->xfer_queue = di.QueueOk;
            slot->xfer_state |= state;
        }
#endif
        rdcu_log("dos: device ");
        rdcu_logx((u32)di.Device[8] | (u32)di.Device[9] << 8);
        rdcu_log(":");
        rdcu_logx((u32)di.Device[10] | (u32)di.Device[11] << 8);
        rdcu_log(" presented, port ");
        rdcu_logu(di.Port);
        rdcu_log(di.Parent == RDCU_NULL ? " of the root\n" : " of a hub\n");
    }
    rdcu_usb_dev_said(host, dev);       /* its line of the summary (section 4.47.3) */
#if RDCU_API_V09
    rdcu_ser_present(host, dev, 0);
#endif
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->present != RDCU_NULL)
        status = rdcu_hcc_bind->present(host, dev, &taken, &uncertain);
#if RDCU_API_V09
    if (slot != RDCU_NULL && slot->dev == dev && slot->host == host && slot->gen == generation &&
        (slot->xfer_state & HCC_XFER_PENDING)) {
        if (status == RDCU_OK && !uncertain) rdcu_ser_present(host, dev, 1);
        if (rdcu_api_xfer_storage((u32)(slot - rdcu_hcc_devs) + 1, dev)) state |= HCC_XFER_STORAGE;
        if (taken) state |= HCC_XFER_CLAIMED;
        if (uncertain || status != RDCU_OK) state |= HCC_XFER_UNPROVED;
        slot->xfer_state = state | HCC_XFER_READY;
    }
#endif
    return status;
}

RDCU_U32 RdcuSvcDevAbsent(RDCU_HOST *host, RDCU_DEV *dev)
{
    RDCU_U32 t = 0;
#if RDCU_API_V09
    u32 id = xfer_dev_id(host, dev);
    if (id) {
        rdcu_hcc_devs[id - 1].xfer_state = HCC_XFER_UNPROVED;
        /* Generic withdrawal drops the pipe handles here. The core
           drains those pipes itself. The binding's ticket represents
           any host-side class work still owed by this same absence. */
        rdcu_xfer_absent(id);
    }
#endif
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->absent != RDCU_NULL) t = rdcu_hcc_bind->absent(host, dev);
    rdcu_hcc_dev_drop(host, dev);
    return t;
}

RDCU_BOOL RdcuSvcDevAbsentDone(RDCU_HOST *host, RDCU_U32 ticket)
{
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->absent_done != RDCU_NULL)
        return rdcu_hcc_bind->absent_done(host, ticket);
    return RDCU_TRUE;
}

RDCU_STATUS RdcuSvcDevRefunction(RDCU_HOST *host, RDCU_DEV *dev)
{
#if RDCU_API_V09
    u32 id = xfer_dev_id(host, dev);
    if (id) {
        rdcu_hcc_devs[id - 1].xfer_state |= HCC_XFER_UNPROVED;
        rdcu_hcc_devs[id - 1].xfer_state &= ~HCC_XFER_PENDING;
        if (!rdcu_xfer_refunction(id)) return RDCU_E_BUSY;
    }
#endif
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->refunction != RDCU_NULL)
        return rdcu_hcc_bind->refunction(host, dev);
    return RDCU_OK;
}

void RdcuSvcDevDormantAll(RDCU_HOST *host)
{
    (void)host;
}

/* What the core reads of a device's clients and requests serves its keep of
   a device across a controller's suspend and resume. This host never
   suspends a controller (it stops and starts them afresh around an APM
   suspend, record 0002, section 4.15), and the class side's adapter keeps a
   queue of its own behind each pipe's owner that it does not publish under
   the controller lock: so each answer is the one that keeps nothing, the
   clients' facts not established (BUSY) and a request taken as queued
   (design record 0042, question 1080) */
RDCU_U32 RdcuSvcDevClientState(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host;
    (void)dev;
    return RDCU_DEV_CLIENT_BUSY;
}

RDCU_BOOL RdcuSvcDevRequestsIdle(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host;
    (void)dev;
    return RDCU_FALSE;
}

/* the device's own reset is the class side's to ask; this host keeps no
   pipes of its own across it, and gives the three steps to the class side's
   adapter */
void RdcuSvcDevResetBegin(RDCU_HOST *host, RDCU_DEV *dev)
{
#if RDCU_API_V09
    u32 id = xfer_dev_id(host, dev);
    if (id) {
        rdcu_hcc_devs[id - 1].xfer_other_configs = 0;
        rdcu_xfer_reset_begin(id);
    }
#else
    (void)host;
#endif
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->reset_begin != RDCU_NULL) rdcu_hcc_bind->reset_begin(dev);
}

RDCU_STATUS RdcuSvcDevResetRestore(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host;
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->reset_restore != RDCU_NULL)
        return rdcu_hcc_bind->reset_restore(dev);
    return RDCU_OK;
}

void RdcuSvcDevResetEnd(RDCU_HOST *host, RDCU_DEV *dev, RDCU_STATUS status)
{
    (void)host;
    if (rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->reset_end != RDCU_NULL) rdcu_hcc_bind->reset_end(dev, status);
}

/* ---- the log: a whole line into the buffered log, drained by the timer entry
   outside the call (record 0002, sections 4.6 and 4.10), or dropped ---- */
RDCU_BOOL RdcuSvcLogLine(const char *text)
{
    return rdcu_log_line(text) ? RDCU_TRUE : RDCU_FALSE;
}

/* ---- registers ---- */
RDCU_U8 RdcuSvcRegRead8(volatile void *base, RDCU_U32 offset) { return *((volatile u8 *)base + offset); }
RDCU_U16 RdcuSvcRegRead16(volatile void *base, RDCU_U32 offset) { return *(volatile u16 *)((volatile u8 *)base + offset); }
RDCU_U32 RdcuSvcRegRead32(volatile void *base, RDCU_U32 offset) { return *(volatile u32 *)((volatile u8 *)base + offset); }
void RdcuSvcRegWrite8(volatile void *base, RDCU_U32 offset, RDCU_U8 value) { *((volatile u8 *)base + offset) = value; }
void RdcuSvcRegWrite16(volatile void *base, RDCU_U32 offset, RDCU_U16 value) { *(volatile u16 *)((volatile u8 *)base + offset) = value; }
void RdcuSvcRegWrite32(volatile void *base, RDCU_U32 offset, RDCU_U32 value) { *(volatile u32 *)((volatile u8 *)base + offset) = value; }
RDCU_U8 RdcuSvcIoIn8(RDCU_U32 port) { return inb((u16)port); }
RDCU_U16 RdcuSvcIoIn16(RDCU_U32 port) { return inw((u16)port); }
RDCU_U32 RdcuSvcIoIn32(RDCU_U32 port) { return inl((u16)port); }
void RdcuSvcIoOut8(RDCU_U32 port, RDCU_U8 value) { outb((u16)port, value); }
void RdcuSvcIoOut16(RDCU_U32 port, RDCU_U16 value) { outw((u16)port, value); }
void RdcuSvcIoOut32(RDCU_U32 port, RDCU_U32 value) { outl((u16)port, value); }

/* ---- the xHCI command timeout from DOS init (record 0002, section 4.47.8) ---- */
static u32 xhci_timeout_ms;

void rdcu_svc_xhci_timeout_init(u32 timeout)
{
    xhci_timeout_ms = 0;
    if (rdcu_mode != RDCU_MODE_DOS) return;
    xhci_timeout_ms = timeout == 0xFFFFUL ? RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT : timeout;
    rdcu_ini_xhci_switch(xhci_timeout_ms);
    if (rdcu_opts & OPT_VERBOSE) {
        rdcu_log("dos: xhci: command timeout ");
        rdcu_logu(xhci_timeout_ms ? xhci_timeout_ms : RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT);
        rdcu_log(" ms\n");
    }
}

/* ---- the table of settings (question 815): every entry the contract's
   version has, with the answers the seam's OsGetConfig gives on this host;
   the rest absent, with the contract's defaults ---- */
void rdcu_svc_settings(RDCU_SETTING *t)
{
    static const RDCU_U32 def[] = {
        RDCU_SET_XHCI_COMMAND_TIMEOUT_DEFAULT, RDCU_SET_OHCI_OUT_PACKETS_DEFAULT, RDCU_SET_DEBUG_LEVEL_DEFAULT,
        RDCU_SET_HUB_MULTI_TT_DEFAULT, RDCU_SET_USB3_HUBS_DEFAULT, RDCU_SET_VENDOR_CONFIG_DEFAULT,
        RDCU_SET_AMD_SMBUS_REV_DEFAULT, RDCU_SET_MAX_PCI_BUS_DEFAULT,
        RDCU_SET_XHCI_EXTENDED_TBC_DEFAULT,
        RDCU_SET_ISO_QUEUE_MS_DEFAULT,
        RDCU_SET_XHCI_PACKET_ALIGN_DEFAULT, RDCU_SET_XHCI_DOORBELL_READBACK_DEFAULT,
        RDCU_SET_ISO_BEFORE_INTERRUPT_DEFAULT,
    };
    typedef char rdcu_def_rows[(sizeof def / sizeof def[0] == RDCU_SET_COUNT) ? 1 : -1];
    u32 i;
    for (i = 0; i < RDCU_SET_COUNT; i++) {
        t[i].Id = i;
        t[i].Value = def[i];
        t[i].State = RDCU_SET_ABSENT;
    }
    if (xhci_timeout_ms) {
        t[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].Value = xhci_timeout_ms;
        t[RDCU_SET_XHCI_COMMAND_TIMEOUT_MS].State = RDCU_SET_FOUND;
    }
    t[RDCU_SET_MAX_PCI_BUS].Value = rdcu_os_pci_last();
    t[RDCU_SET_MAX_PCI_BUS].State = RDCU_SET_FOUND;
    t[RDCU_SET_ISO_QUEUE_MS].Value = RDCU_INI_ISOQUEUEMS_DEFAULT;
    t[RDCU_SET_ISO_QUEUE_MS].State = RDCU_SET_FOUND;
    if (rdcu_log_set) {                         /* RDCU_FN_SETOPT's level (record 0002, section 4.47.3) */
        t[RDCU_SET_DEBUG_LEVEL].Value = rdcu_log_level;
        t[RDCU_SET_DEBUG_LEVEL].State = RDCU_SET_FOUND;
    } else if (rdcu_opts & OPT_DEBUG) {
        t[RDCU_SET_DEBUG_LEVEL].Value = 3;      /* LOG_DBG (record 0002, section 4.10: /D) */
        t[RDCU_SET_DEBUG_LEVEL].State = RDCU_SET_FOUND;
    }
    if (rdcu_own & RDCU_SW_MULTITT) {           /* /MULTITT (section 4.33) */
        t[RDCU_SET_HUB_MULTI_TT].Value = 1;
        t[RDCU_SET_HUB_MULTI_TT].State = RDCU_SET_FOUND;
    }
#ifdef RDCU_TEST_BUILD
    t[RDCU_SET_OHCI_OUT_PACKETS].Value = 32;    /* the test build only: QEMU's OHCI (rdc-usb-core record 0009) */
    t[RDCU_SET_OHCI_OUT_PACKETS].State = RDCU_SET_FOUND;
#endif
    for (i = 0; i < RDCU_SET_COUNT; ++i) {
        const struct rdcu_ini_row *row = rdcu_ini_contract(i);

        unsigned source;

        if (!row || i == RDCU_SET_MAX_PCI_BUS || i == RDCU_SET_AMD_SMBUS_REV)
            continue;
        source = row->source;
        if (i == RDCU_SET_DEBUG_LEVEL && rdcu_log_set)
            source = RDCU_INI_HOST;
        else if (i == RDCU_SET_DEBUG_LEVEL && (rdcu_opts & OPT_DEBUG))
            source = RDCU_INI_SWITCH;
        else {
            t[i].Value = row->value;
            t[i].State = RDCU_SET_FOUND;
        }
        rdcu_ini_log_value(row, t[i].Value, source);
    }
}

