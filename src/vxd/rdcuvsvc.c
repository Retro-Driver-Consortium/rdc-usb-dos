/* Win386 polling host for the controller contract, record 0010, section 22. */
#include "rdcuvsvc.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuvapi.h"
#endif
#include "rdcuvirq.h"
#include "rdcuvrow.h"
#include "rdcvtime.h"
#include "rdcvcpu.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuclcb.h"
#endif
#ifdef RDCU_TEST_TRANSFER
#include "rdcuvfig.h"
#endif

const RDCU_CORE *const RdcuCoreList[] = {
    &RdcuCoreUhci, &RdcuCoreOhci, &RdcuCoreEhci, &RdcuCoreXhci, RDCU_NULL
};

int rdcu_host_gone(const RDCU_HOST *host)
{
    return rdcu_row_gone(&rdcu_offered.pci[host->row]);
}

int rdcu_host_droppable(const RDCU_HOST *host)
{
    return (rdcu_offered.pci[host->row].reserved[1] & RDHO_ROW_PLUGGED) ||
        rdcu_row_absent(&rdcu_offered.pci[host->row]);
}

int rdcu_poll_current(const RDCU_HOST *host)
{
    const volatile RDHO_BLOCK *offer = host->offer;

    return host->contain_generation &&
           rdcv_contain_generation() == host->contain_generation &&
           host->slot < RDCU_VXD_CONTROLLERS && host->row < RDHO_PCI_MAX &&
           offer && host->row < offer->header.pci_count &&
           host->resident_generation && host->offer_generation &&
           *host->resident_generation == host->offer_generation &&
           offer->header.state == RDHO_OFFERED &&
           offer->header.generation == host->offer_generation &&
           offer->result.generation == host->offer_generation &&
           offer->result.phase == RDHO_RUNNING &&
           rdcu_offered.pci[host->row].bdf == host->bdf;
}

int rdcu_poll_client_ready(const RDCU_HOST *host)
{
    return rdcu_poll_current(host) && !rdcu_stop_pending() &&
           host->offer->result.pci[host->row] == RDHO_STARTED;
}

static int start_matches(const RDCU_HOST *host, const RDCU_START *start)
{
    const RDHO_PCI *row = &rdcu_offered.pci[host->row];
    const RDCU_WINDOW *window = &start->Windows[0];

    if (start->Id.Vendor != row->vendor || start->Id.Device != row->device ||
        start->Id.Class != RDHO_PCI_CLASS(row->type) || start->Id.Revision != row->revision ||
        !rdcu_row_matches(row))
        return 0;
    if (row->type == 0)
        return window->Kind == RDCU_WINDOW_IO && window->Port &&
               window->Port == (row->bar[4] & ~3UL) && window->Length == 32;
    return window->Kind == RDCU_WINDOW_MEMORY && window->Base && window->Length &&
           window->Base == rdcv_map(row->bar[0] & ~15UL, (u32)window->Length);
}

static RDCU_STATUS command_decode(RDCU_HOST *host, unsigned int kind)
{
    RDCU_U16 command;
    RDCU_U32 moved;
    RDCU_STATUS status = RdcuSvcPciRead(host, 4, &command, 2, &moved);

    if (status != RDCU_OK)
        return status;
    if (command == 0xFFFF)
        return RDCU_E_GONE;
    /* PCI Local Bus Specification 3.0, section 6.2.2. Bus Master Enable stays
       as found: clear after DOS's stop, set where the firmware has the
       controller and the core's start takes it over. */
    command |= kind == RDCU_WINDOW_IO ? 1 : 2;
    return RdcuSvcPciWrite(host, 4, &command, 2, &moved);
}

/* Owed /IRQ transitions run in work context, serialized with the work entry. */
static RDCU_U32 work_controller(RDCU_CTL *ctl, RDCU_U32 *next)
{
    rdcu_irq_reconcile();
    return RdcuCtlWork(ctl, next);
}

RDCU_STATUS rdcu_poll_start(RDCU_HOST *host, RDCU_CTL *ctl,
                           const RDCU_START *start)
{
    RDCU_STARTED started;
    RDCU_STATUS status;
    u32 flags;
    int running = 0;

    if (!host || !rdcv_on_work_stack() ||
        !ctl || !start || start->Size < sizeof(*start) ||
        start->Version != RDCU_CONTRACT_VERSION || start->IrqMode != RDCU_IRQ_NONE ||
        host->slot >= RDCU_VXD_CONTROLLERS)
        return RDCU_E_REFUSED;
    flags = cpu_save_cli();
    if (!rdcu_poll_current(host) || !start_matches(host, start) || rdcu_stop_pending() ||
        host->offer->result.pci[host->row] != RDHO_UNTOUCHED ||
        (rdcu_offered.pci[host->row].disposition != RDHO_RELEASED &&
         rdcu_offered.pci[host->row].disposition != RDHO_CANDIDATE)) {
        cpu_restore(flags);
        return RDCU_E_REFUSED;
    }
    if (!rdcu_stop_track(host, ctl)) {
        cpu_restore(flags);
        return RDCU_E_REFUSED;
    }
    host->offer->result.pci[host->row] = RDHO_STARTING;
    cpu_restore(flags);

#ifdef RDCU_POLL_CLASSES
    status = rdcu_poll_bind_classes(host, ctl) ? RDCU_OK : RDCU_E_REFUSED;
    if (status == RDCU_OK)
#endif
        status = command_decode(host, start->Windows[0].Kind);
    if (status == RDCU_OK) {
        RDCU_START mode = *start;

        host->irq_mode = mode.IrqMode = rdcu_irq_start_mode(host, ctl);
        status = RdcuCtlStart(ctl, &mode, &started);
        rdcu_irq_started(host, status);
        running = status == RDCU_OK;
        if (status != RDCU_OK) {
            /* The failed-start handshake already unwinds the halt and
               delivery. No poll job was attached. Close and release once. */
            RdcuCtlClose(ctl);
#ifdef RDCU_POLL_CLASSES
            (void)RdcuClAcSetCtl(host, NULL);
#endif
            RdcuCtlRelease(ctl);
        } else if (rdcu_exec_attach(host->slot, ctl, &started,
                                    work_controller, rdcu_irq_poll)) {
            flags = cpu_save_cli();
            /* A stop asked for meanwhile finds a started controller. */
            if (rdcu_poll_current(host)) {
                host->offer->result.pci[host->row] = RDHO_STARTED;
                cpu_restore(flags);
                rdcu_stop_started(host);
                rdcu_irq_attach(host, ctl);
                rdcu_exec_wake(host->slot);
                return RDCU_OK;
            }
            cpu_restore(flags);
            status = RDCU_E_CANCELLED;
        } else {
            status = RDCU_E_FAILED;
        }
    }
    rdcu_stop_started(host);
    if (rdcu_host_droppable(host)) {
        if (running) {
            host->lost = 1;     /* the worker takes it out */
            return status;
        }
        /* A failed start may have left memory the core could not take back: its
           access ends first, or USB stops as a whole. */
        if (RdcuSvcBusMasterOff(host) == RDCU_OK) {
            rdcu_stop_dropped(host);
            return status;
        }
    }
    rdcu_stop_request(status);
    return status;
}

void *RdcuSvcMemAlloc(RDCU_SIZE size) { return rdcv_alloc((u32)size); }
void RdcuSvcMemFree(void *p) { rdcv_free(p); }

void *RdcuSvcDmaAlloc(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align,
                      RDCU_SIZE boundary, RDCU_DEVADDR *address)
{
    u32 phys = 0;
    void *p;

    *address = 0;
    if ((align && (align & (align - 1))) ||
        (boundary && ((boundary & (boundary - 1)) || size > boundary)))
        return NULL;
    p = host->dma_kept ? NULL :
        rdcu_run_dma((u32)size, align < 4096 ? 4096 : (u32)align,
                     boundary < 4096 ? 0 : (u32)boundary, &phys,
                     rdcu_offered.pci[host->row].reserved[1] & RDHO_ROW_PLUGGED);
    *address = p ? phys : 0;
    return p;
}

void RdcuSvcDmaFree(RDCU_HOST *host, void *p, RDCU_SIZE size)
{
    if (!host->dma_kept)
        rdcu_run_dma_free(p, (u32)size);
}

void RdcuSvcDmaKeep(RDCU_HOST *host)
{
    host->dma_kept = 1;
}

RDCU_STATUS RdcuSvcBusMasterOff(RDCU_HOST *host)
{
    const RDHO_PCI *row = &rdcu_offered.pci[host->row];
    unsigned bus = host->bdf >> 8, dev = (host->bdf >> 3) & 31, fn = host->bdf & 7, i, none = 0;
    u32 cmd;

    /* What is not there starts no DMA, and another function at the address
       is not written (record 0034, section 4.5). That it is not there is not
       taken from one read of all ones: looked at again a while later, and the
       slot above it must show no card. Nor is a command register of all ones,
       which the helper takes as gone, a proof that the bit is clear
       (record 0064). */
    for (i = 0; i < 8; ++i) {
        if (!rdcu_row_present(row)) {
            if (!rdcu_row_absent(row)) {
                if (rdcu_row_present(row)) {
                    none = 0;
                    continue;           /* back between the two looks */
                }
                return RDCU_OK;
            }
            if (none++)
                return rdcu_row_slot_full(row) ? RDCU_E_FAILED : RDCU_OK;
            rdcv_udelay(2000);
            continue;
        }
        none = 0;
        if (!rdcv_pci_bm_off(bus, dev, fn))
            continue;
        cmd = rdcv_pci_read(bus, dev, fn, 4, 2);
        if (cmd != 0xFFFFUL && !(cmd & 4))
            return RDCU_OK;
    }
    return RDCU_E_FAILED;
}

RDCU_TOKEN RdcuSvcCtlLock(RDCU_HOST *host) { (void)host; return rdcv_lock(); }
void RdcuSvcCtlUnlock(RDCU_HOST *host, RDCU_TOKEN token)
{
    (void)host;
    rdcv_unlock(token);
}

RDCU_TOKEN RdcuSvcPollLock(RDCU_HOST *host) { return RdcuSvcCtlLock(host); }
void RdcuSvcPollUnlock(RDCU_HOST *host, RDCU_TOKEN token) { RdcuSvcCtlUnlock(host, token); }
RDCU_TOKEN RdcuSvcStageLock(RDCU_HOST *host) { return RdcuSvcCtlLock(host); }
void RdcuSvcStageUnlock(RDCU_HOST *host, RDCU_TOKEN token) { RdcuSvcCtlUnlock(host, token); }
RDCU_TOKEN RdcuSvcTimerLock(RDCU_HOST *host) { return RdcuSvcCtlLock(host); }
void RdcuSvcTimerUnlock(RDCU_HOST *host, RDCU_TOKEN token) { RdcuSvcCtlUnlock(host, token); }

/* Single work stack owns presentation and serial queries. */
RDCU_BOOL RdcuSvcSerialHold(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host; (void)dev;
    return RDCU_TRUE;
}

void RdcuSvcSerialUnhold(RDCU_HOST *host) { (void)host; }

RDCU_U32 RdcuSvcAtomicAdd(volatile RDCU_U32 *p, RDCU_I32 delta)
{
    u32 flags = cpu_save_cli();
    RDCU_U32 result = *p += (RDCU_U32)delta;
    cpu_restore(flags);
    return result;
}

RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 value)
{
    u32 flags = cpu_save_cli();
    RDCU_U32 result = *p;
    *p = value;
    cpu_restore(flags);
    return result;
}

RDCU_U32 RdcuSvcIrqSync(RDCU_HOST *host, RDCU_IRQ_FN fn, void *context)
{
    RDCU_TOKEN flags = RdcuSvcCtlLock(host);
    RDCU_U32 result = fn(context);
    RdcuSvcCtlUnlock(host, flags);
    return result;
}

void RdcuSvcDeliveryPolled(RDCU_HOST *host) { rdcu_irq_polled(host); }
void RdcuSvcStall(RDCU_U32 us) { rdcv_udelay(us); }

typedef struct {
    RDCV_EVENT event;
    RDCU_U32 kind;
} SVC_EVENT;

RDCU_C_ASSERT(VxdEventFits, sizeof(SVC_EVENT) <= sizeof(RDCU_EVENT));

static RDCU_U32 wait_for(RDCU_HOST *host, SVC_EVENT *event, RDCU_U32 ms)
{
    const volatile u32 *cancel = host->stop_wait && rdcv_on_work_stack() ?
                                &host->gone : &host->cancel;
    return rdcu_exec_wait(event ? &event->event : NULL,
                          event && event->kind == RDCU_EVENT_SYNCHRONIZATION, ms, cancel);
}

RDCU_U32 RdcuSvcSleep(RDCU_HOST *host, RDCU_U32 ms)
{
    return wait_for(host, NULL, ms) == RDCU_WAIT_CANCELLED ? RDCU_WAIT_CANCELLED : RDCU_WAIT_ELAPSED;
}

/* Windows 3.0's Get_System_Time loses the timer's periods that pass with interrupts
   off, and may catch one up later, which the contract does not allow. The time stamp
   counter, where there is one, at the rate the helpers took, slow rather than fast. */
RDCU_U32 RdcuSvcClockMs(void)
{
#if RDCU_VMM_TARGET == 0x0300
    static u32 stamp[2], rest, total;   /* the count begins anywhere */
    u32 flags, now;

    if (rdcv_tsc_per_ms()) {
        flags = cpu_save_cli();
        total += rdcv_tsc_ms(stamp, &rest);
        now = total;
        cpu_restore(flags);
        return now;
    }
#endif
    return rdcv_ms();
}

RDCU_U32 rdcu_clock_resolution(void)
{
#if RDCU_VMM_TARGET == 0x0300
    return rdcv_tsc_per_ms() ? 2 : 16;      /* 16 is the contract's largest */
#else
    return 2;
#endif
}

/* 2^20 x 100 ns equals 2^16 / 625 milliseconds. The wrap of the 32-bit
 * count, once in 49 days, is counted here. The heartbeat reads it far more often. */
RDCU_U32 RdcuSvcClockUnits(void)
{
    static u32 last, high;
    u32 flags = cpu_save_cli(), ms = RdcuSvcClockMs(), units;

    if (ms < last)
        ++high;
    last = ms;
    units = high * (625UL << 16) + (ms >> 16) * 625UL + (((ms & 0xFFFFUL) * 625UL) >> 16);
    cpu_restore(flags);
    return units;
}

void RdcuSvcClockFine(RDCU_U32 *lo, RDCU_U32 *hi, RDCU_U32 *cpu)
{
    if (lo) *lo = 0;
    if (hi) *hi = 0;
    if (cpu) *cpu = 0;
}

void RdcuSvcRetryFacts(RDCU_HOST *host, RDCU_RETRY_FACTS *out)
{
    RDCU_RETRY_FACTS empty = {0};
    (void)host;
    *out = empty;
}

void RdcuSvcKick(RDCU_HOST *host) { rdcu_exec_kick(host->slot); }
void RdcuSvcWakeWork(RDCU_HOST *host) { rdcu_exec_wake(host->slot); }
void RdcuSvcDeferAt(RDCU_HOST *host, RDCU_U32 ms) { rdcu_exec_defer(host->slot, ms); }

/* The heartbeat is the fixed polling cadence. */
void RdcuSvcTickWant(RDCU_HOST *host, RDCU_U32 us) { (void)host; (void)us; }

void RdcuSvcEventInit(RDCU_HOST *host, RDCU_EVENT *ev, RDCU_U32 kind)
{
    SVC_EVENT *event = (SVC_EVENT *)(void *)ev;
    (void)host;
    event->kind = kind;
    rdcv_event_init(&event->event);
}

void RdcuSvcEventSet(RDCU_HOST *host, RDCU_EVENT *ev)
{
    (void)host;
    rdcv_event_set(&((SVC_EVENT *)(void *)ev)->event);
}

void RdcuSvcEventReset(RDCU_HOST *host, RDCU_EVENT *ev)
{
    (void)host;
    rdcv_event_reset(&((SVC_EVENT *)(void *)ev)->event);
}

RDCU_U32 RdcuSvcEventWait(RDCU_HOST *host, RDCU_EVENT *ev, RDCU_U32 ms)
{
    return wait_for(host, (SVC_EVENT *)(void *)ev, ms);
}

void RdcuSvcWaitCancel(RDCU_HOST *host, RDCU_U32 reason)
{
    u32 flags = cpu_save_cli();
    if (reason == RDCU_CANCEL_GONE) {
        host->gone = reason;
        host->cancel = reason;
    } else if (reason == RDCU_CANCEL_STOPPING && host->cancel == RDCU_CANCEL_NONE) {
        host->cancel = reason;
    }
    cpu_restore(flags);
    rdcu_exec_wake(host->slot);
}

RDCU_U32 RdcuSvcWaitCancelled(RDCU_HOST *host) { return host->cancel; }

RDCU_STATUS RdcuSvcPciReadAt(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 dev,
                             RDCU_U32 fn, RDCU_U32 offset, void *buffer,
                             RDCU_U32 length, RDCU_U32 *moved)
{
    RDCU_U8 *bytes = buffer;
    RDCU_U32 i;

    *moved = 0;
    if (host->cancel == RDCU_CANCEL_GONE)
        return RDCU_E_GONE;
    if (bus > 255 || dev > 31 || fn > 7 || offset >= 256 || length > 256 - offset)
        return RDCU_E_PARAM;
    for (i = 0; i < length; ++i)
        bytes[i] = (RDCU_U8)rdcv_pci_read(bus, dev, fn, offset + i, 1);
    *moved = length;
    return RDCU_OK;
}

RDCU_STATUS RdcuSvcPciRead(RDCU_HOST *host, RDCU_U32 offset, void *buffer,
                           RDCU_U32 length, RDCU_U32 *moved)
{
    return RdcuSvcPciReadAt(host, host->bdf >> 8, (host->bdf >> 3) & 31, host->bdf & 7,
                           offset, buffer, length, moved);
}

RDCU_STATUS RdcuSvcPciWrite(RDCU_HOST *host, RDCU_U32 offset, const void *buffer,
                            RDCU_U32 length, RDCU_U32 *moved)
{
    const RDCU_U8 *bytes = buffer;
    u32 flags;
    RDCU_U32 i, value = 0;

    *moved = 0;
    /* The controller cores use one native PCI configuration access.
       Refuse requests that would extend this exclusion or split a write. */
    if ((length != 1 && length != 2 && length != 4) ||
        offset >= 256 || length > 256 - offset || (offset & (length - 1)))
        return RDCU_E_PARAM;
    flags = cpu_save_cli();
    /* Once the controller stops nothing turns bus mastering on, and after a
       fence nothing is written at all, also by a start or stop that was
       suspended. */
    if (!rdcu_poll_current(host) || host->cancel == RDCU_CANCEL_GONE ||
        (host->offer->result.pci[host->row] != RDHO_STARTING &&
         host->offer->result.pci[host->row] != RDHO_STARTED) ||
        (host->cancel != RDCU_CANCEL_NONE && offset <= 4 && length > 4 - offset && (bytes[4 - offset] & 4))) {
        cpu_restore(flags);
        return RDCU_E_REFUSED;
    }
    if (!rdcu_row_present(&rdcu_offered.pci[host->row])) {
        cpu_restore(flags);
        return RDCU_E_GONE;
    }
    for (i = 0; i < length; ++i)
        value |= (RDCU_U32)bytes[i] << (8 * i);
    rdcv_pci_write(host->bdf >> 8, (host->bdf >> 3) & 31, host->bdf & 7,
                   offset, value, length);
    if (offset <= 4 && length > 4 - offset)
        host->bme_off = !(bytes[4 - offset] & 4);
    cpu_restore(flags);
    *moved = length;
    return RDCU_OK;
}

RDCU_STATUS RdcuSvcXbufMap(RDCU_HOST *host, RDCU_XFER *xfer, RDCU_SIZE offset,
                           RDCU_SIZE length, void **va)
{
    (void)host; (void)xfer; (void)offset; (void)length;
    *va = NULL;
    return RDCU_E_NOT_SUPPLIED;
}

void RdcuSvcXbufUnmap(RDCU_HOST *host, RDCU_XFER *xfer, void *va)
{
    (void)host; (void)xfer; (void)va;
}

void RdcuSvcReportFailed(RDCU_HOST *host, RDCU_U32 reason, const RDCU_FAIL_PLACE *place)
{
    (void)place;
    host->fail_reason = reason;
    if (rdcu_host_droppable(host)) {
        host->lost = 1;
        rdcu_exec_wake(host->slot);
        return;
    }
    rdcu_stop_request(RDCU_E_FAILED);
}

#ifdef RDCU_WIN386_BT
void rdbt_xfer_kept(const RDCU_XFER *xfer);     /* rdcuvbtg.c, design record 0054 */
#endif

void RdcuSvcXferKept(RDCU_HOST *host, RDCU_XFER *xfer)
{
#ifdef RDCU_POLL_CLASSES
    (void)RdcuClAcXferKept(xfer);
#endif
#ifdef RDCU_WIN386_BT
    rdbt_xfer_kept(xfer);
#endif
    rdcu_sync_kept(host, xfer);
    ++host->kept;
    RdcuSvcDmaKeep(host);
}

void RdcuSvcKeptDone(RDCU_HOST *host) { host->kept_done = 1; }

RDCU_STATUS RdcuSvcCtlStep(RDCU_HOST *host, RDCU_U32 step)
{
    if (step == RDCU_STEP_HALTED)
        return RDCU_OK;
    return rdcu_poll_current(host) && host->cancel == RDCU_CANCEL_NONE &&
           host->offer->result.pci[host->row] == RDHO_STARTING ? RDCU_OK : RDCU_E_REFUSED;
}

RDCU_STATUS RdcuSvcDevPresent(RDCU_HOST *host, RDCU_DEV *dev)
{
#ifdef RDCU_POLL_CLASSES
    if (rdcu_poll_client_ready(host)) {
        /* Class pipes need their own close and cancellation enumeration. */
        host->class_activity = 1;
        rdcu_vapi_present(host, dev);       /* the tree's table (record 0010, section 24.3) */
        return RdcuClCbPresent(host, dev);
    }
#endif
    (void)host; (void)dev;
    return RDCU_PRESENT_DEFERRED;
}

RDCU_U32 RdcuSvcDevAbsent(RDCU_HOST *host, RDCU_DEV *dev)
{
#ifdef RDCU_POLL_CLASSES
    rdcu_vapi_absent(dev);
    return RdcuClCbAbsent(host, dev);
#else
    (void)host; (void)dev;
    return 0;
#endif
}
RDCU_BOOL RdcuSvcDevAbsentDone(RDCU_HOST *host, RDCU_U32 ticket)
{
#ifdef RDCU_POLL_CLASSES
    return RdcuClCbAbsentDone(host, ticket);
#else
    (void)host; (void)ticket;
    return RDCU_TRUE;
#endif
}
/* Class queues do not publish their state under the controller lock. */
RDCU_U32 RdcuSvcDevClientState(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host; (void)dev;
    return RDCU_DEV_CLIENT_BUSY;
}

RDCU_BOOL RdcuSvcDevRequestsIdle(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host; (void)dev;
    return RDCU_FALSE;
}
RDCU_STATUS RdcuSvcDevRefunction(RDCU_HOST *host, RDCU_DEV *dev) { return RdcuSvcDevPresent(host, dev); }
void RdcuSvcDevDormantAll(RDCU_HOST *host) { (void)host; }
void RdcuSvcDevResetBegin(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host; (void)dev;
#ifdef RDCU_POLL_CLASSES
    RdcuClAcResetBegin(dev);
#endif
}
RDCU_STATUS RdcuSvcDevResetRestore(RDCU_HOST *host, RDCU_DEV *dev)
{
    (void)host; (void)dev;
#ifdef RDCU_POLL_CLASSES
    return RdcuClAcResetRestore(dev);
#else
    return RDCU_OK;
#endif
}
void RdcuSvcDevResetEnd(RDCU_HOST *host, RDCU_DEV *dev, RDCU_STATUS status)
{
    (void)host; (void)dev; (void)status;
#ifdef RDCU_POLL_CLASSES
    RdcuClAcResetEnd(dev, status);
#endif
}
/* One finished line: the class drivers give theirs without its end. */
RDCU_BOOL RdcuSvcLogLine(const char *text)
{
    const char *end = text;

    rdcv_log(text);
    while (*end)
        ++end;
    if (end == text || end[-1] != '\n')
        rdcv_log("\n");
    return RDCU_TRUE;
}

RDCU_U8 RdcuSvcRegRead8(volatile void *base, RDCU_U32 offset)
{
    return *((volatile RDCU_U8 *)base + offset);
}
RDCU_U32 RdcuSvcRegRead32(volatile void *base, RDCU_U32 offset)
{
    return *(volatile RDCU_U32 *)((volatile RDCU_U8 *)base + offset);
}
void RdcuSvcRegWrite32(volatile void *base, RDCU_U32 offset, RDCU_U32 value)
{
    *(volatile RDCU_U32 *)((volatile RDCU_U8 *)base + offset) = value;
}
RDCU_U8 RdcuSvcIoIn8(RDCU_U32 port) { return inb((u16)port); }
RDCU_U16 RdcuSvcIoIn16(RDCU_U32 port) { return inw((u16)port); }
RDCU_U32 RdcuSvcIoIn32(RDCU_U32 port) { return inl((u16)port); }
void RdcuSvcIoOut8(RDCU_U32 port, RDCU_U8 value) { outb((u16)port, value); }
void RdcuSvcIoOut16(RDCU_U32 port, RDCU_U16 value) { outw((u16)port, value); }
void RdcuSvcIoOut32(RDCU_U32 port, RDCU_U32 value) { outl((u16)port, value); }

#ifdef RDCU_POLL_CLASSES
/* What the block layer's storage side (src/dos/rdcustor.c) asks of its host
   by the names of src/dos/rdcuosn.h. Work stack. */
void *rdcu_heap_alloc(u32 size) { return rdcv_alloc(size); }
void rdcu_heap_free(void *memory) { rdcv_free(memory); }
void rdcu_log(const char *line) { rdcv_log(line); }
void rdcu_ev_init(void *event) { rdcv_event_init((RDCV_EVENT *)event); }
void rdcu_ev_set(void *event) { rdcv_event_set((RDCV_EVENT *)event); }
int rdcu_ev_wait(void *event, u32 ms)
{
    return rdcu_exec_wait((RDCV_EVENT *)event, 0, ms, NULL) == RDCU_WAIT_SIGNALLED;
}
u32 rdcu_stop_fenced(void) { return rdcu_stop_terminal(); }
#endif
