/* The start, the stop and the fence of record 0010, sections 22.1 to 22.6, on
   the pinned helpers themselves: their executor, clock, VMM, PCI and heap
   units run on the core's own fake VMM. Only the controller cores are fakes. */
#define rdcv_log helper_log             /* the image has its own (rdcuvexe.c) */
#include "vxdfake/all.h"
#undef rdcv_log
#undef CHECK
#include "rdcuvsvc.h"
#include "rdcuvdsk.h"
#include "rdcuvirq.h"
#include "rdcuclcb.h"
#include "rdcuclac.h"
#ifndef DISK_MODEL
#include "rdcuclch.h"
#include "rdcuhdsg.h"
#include "rdcuvnvm.h"
const struct rdcu_vnvm_part *rdcu_vnvm;     /* rdcuvxfr.c's; 0: no NVMe part */
#endif

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define PAGES 24
#ifndef HEAP_DWORDS
#define HEAP_DWORDS 4096
#endif

u32 sf_flags(void) { return cpu_flags(); }
u32 sf_save_cli(void) { return cpu_save_cli(); }
void sf_restore(u32 flags) { cpu_restore(flags); }
static u8 slave_mask = 0xFF;    /* the second PIC's mask register */
void sf_tsc(u32 *t) { cpu_tsc(t); }
/* The PC's timer, at a period of 20 ms: it counts down, latched by a write to port 43h. */
#define TIMER_COUNTS 23864UL
static u32 timer_latch;
static int timer_byte;
u8 sf_inb(u16 port)
{
    if (port == 0x40)
        return (u8)(timer_latch >> (timer_byte++ & 1) * 8);
    return port == 0xA1 ? slave_mask : inb(port);
}
u16 sf_inw(u16 port) { return inw(port); }
u32 sf_inl(u16 port) { return inl(port); }
void sf_outb(u16 port, u8 value)
{
    if (port == 0x43) {
        CHECK(!value && !(cpu_flags() & 0x200));
        timer_latch = TIMER_COUNTS - (u32)(fake_reference_us() * 1.193182) % TIMER_COUNTS;
        timer_byte = 0;
    } else if (port == 0xA1)
        slave_mask = value;
    else
        outb(port, value);
}
void sf_outw(u16 port, u16 value) { outw(port, value); }
void sf_outl(u16 port, u32 value) { outl(port, value); }

struct RdcuCore { int marker; };
const RDCU_CORE RdcuCoreUhci = {0}, RdcuCoreOhci = {1}, RdcuCoreEhci = {2}, RdcuCoreXhci = {3};
struct RdcuCtl {
    RDCU_HOST *host;
    unsigned step;          /* 1 started, 2 idle seen, 3 stopped, 5 closed, 6 released, 7 destroyed */
    void *ring;
    RDCU_DEVADDR ring_phys;
    int halts, works;
    RDCU_U32 delivery;      /* as RdcuCtlDelivery left it */
    int asserting, claimed;
} ctls[2];
static unsigned created, order[8], ordered;
static const char *mode;
static u32 resident;
static RDHO_BLOCK block;
RDHO_TABLES rdcu_offered;
static RDCU_EVENT port_event;
static u32 signal_at;
static int transfer_done, unbound, sleeping, halt_seen;

static int is(const char *name) { return !strcmp(mode, name); }

/* Record 0034, section 4.5: row 0, slot 1, is the hot plug's in every "dock"
   scenario; "planar-pulled" leaves it unmarked. */
static int dock(void) { return !strncmp(mode, "dock-", 5); }
static void pull(void);
static int dock_fails_start(void)
{
    return is("dock-start-fails") || is("dock-pulled-in-start") || is("dock-start-unfenced");
}

/* The /IRQ scenarios: both controllers on IRQ 11, exclusive (section 22.11). */
#define IRQ_HANDLE 0x4BUL
#define IRQ_BIT (1 << (11 - 8))
static int irq_virtual, irq_eois, irq_unmasks, storming;
static int with_irq(void) { return !strncmp(mode, "irq", 3); }

u32 __cdecl rdcu_vpicd_virtualize(u32 irq)
{
    CHECK(with_irq() && irq == 11 && !irq_virtual && (cpu_flags() & 0x200) && rdcv_on_work_stack());
    if (is("irq-refused"))
        return 0;
    irq_virtual = 1;
    slave_mask &= ~IRQ_BIT;
    return IRQ_HANDLE;
}
void __cdecl rdcu_vpicd_mask(u32 handle)
{
    CHECK(irq_virtual && handle == IRQ_HANDLE);
    if (!is("irq-never-masked") && !(is("irq-stays-open") && rdcu_stop_running()))
        slave_mask |= IRQ_BIT;
}
void __cdecl rdcu_vpicd_unmask(u32 handle)
{
    CHECK(irq_virtual && handle == IRQ_HANDLE);
    slave_mask &= ~IRQ_BIT;
    ++irq_unmasks;
}
void __cdecl rdcu_vpicd_eoi(u32 handle) { CHECK(irq_virtual && handle == IRQ_HANDLE); ++irq_eois; }

/* The hardware's side: the line's interrupt while a controller asserts it. */
static int raise_line(void)
{
    u32 flags = cpu_save_cli();
    int taken = !(slave_mask & IRQ_BIT) && (ctls[0].asserting || ctls[1].asserting);

    if (taken)
        CHECK(rdcu_irq_dispatch(IRQ_HANDLE) == 1 && !(cpu_flags() & 0x200));
    cpu_restore(flags);
    return taken;
}

#if RDCU_VMM_TARGET == 0x0300
#define VMM_VERSION 0x0300
#define LIMIT_SLACK (RDCU_STOP_MS / 20)     /* the counter's rate is taken high */
#define PERIOD_US 55000UL
/* Windows 3.0's Get_System_Time under src/win386/rdcuvtim.c: with interrupts held off
   the timer's periods are not counted, so that the count goes back at each, and one
   may be caught up later (core record 0035, section 13). */
extern u32 __cdecl windows_30_time(void);
static int periods_held;
static u32 period_seen, periods_lost;
u32 __cdecl rdcu_vmm_time(void)
{
    u32 us;

    fake_advance(fake_read_us);
    us = fake_clock_us();
    if (periods_held)
        periods_lost += us / PERIOD_US - period_seen;
    period_seen = us / PERIOD_US;
    return us / 1000 - periods_lost * (PERIOD_US / 1000);
}
static u32 system_time_30(void) { return windows_30_time(); }
#else
#define VMM_VERSION 0x030A
#define LIMIT_SLACK 100
#endif

static RDCU_STATUS command(RDCU_HOST *host, u16 value)
{
    RDCU_U32 moved;
    return RdcuSvcPciWrite(host, 4, &value, 2, &moved);
}

RDCU_STATUS RdcuCtlCreate(RDCU_HOST *host, const RDCU_PCI_ID *id, RDCU_CTL **out)
{
    CHECK(created < 2 && id->Class == (!host->slot ? RDCU_PCI_CLASS_EHCI :
                                       is("xhci") ? RDCU_PCI_CLASS_XHCI : RDCU_PCI_CLASS_OHCI));
    *out = &ctls[created++];
    (*out)->host = host;
    return RDCU_OK;
}

static unsigned routed;                 /* rdcu_vpsw_bind */

RDCU_STATUS RdcuCtlStart(RDCU_CTL *ctl, const RDCU_START *start, RDCU_STARTED *started)
{
    CHECK(block.result.pci[ctl->host->row] == RDHO_STARTING);
    CHECK(start->Settings[RDCU_SET_DEBUG_LEVEL].Value == 3);
    /* no more isochronous queue than the camera part counts on (record 0036),
       but for xHCI, whose full-speed ring must hold the sound's 150 ms */
    CHECK(start->Settings[RDCU_SET_ISO_QUEUE_MS].Value ==
          (start->Id.Class == RDCU_PCI_CLASS_XHCI ? 320UL : RDCU_VXD_ISO_QUEUE_MS));
    CHECK(start->ClockResolutionMs == (VMM_VERSION == 0x0300 && !fake_tsc_present ? 16UL : 2UL));
    CHECK(!(start->PciCommand & 4) == !is("bios-owned"));
    CHECK(start->Id.Class != RDCU_PCI_CLASS_XHCI || routed == 1);
    /* The xHCI core refuses a clear Bus Master Enable without the grant. */
    if (start->Id.Class == RDCU_PCI_CLASS_XHCI && !(start->Caps & RDCU_CAP_XHCI_RESTORE_BME))
        return RDCU_E_REFUSED;
    /* A start that enables its line is behind the mask. */
    CHECK(start->IrqMode == (with_irq() && !is("irq-refused") && !is("irq-never-masked") ? RDCU_IRQ_LINE : RDCU_IRQ_NONE));
    CHECK(is("irq-never-masked") || (slave_mask & IRQ_BIT));
    ctl->delivery = start->IrqMode;
    ctl->ring = RdcuSvcDmaAlloc(ctl->host, 8192, 4096, 0, &ctl->ring_phys);
    CHECK(ctl->ring && !*(u32 *)ctl->ring);
    memset(ctl->ring, 0xA5, 8192);
    if (is("suspended-start") && ctl->host->slot) {
        sleeping = 1;
        (void)RdcuSvcSleep(ctl->host, 60000);
        CHECK(!"a fenced start ran again");
    }
    if (dock_fails_start() && ctl->host->slot) {
        CHECK(command(ctl->host, 6) == RDCU_OK);
        if (is("dock-start-unfenced")) {
            RdcuSvcDmaKeep(ctl->host);
            fake_cfg_readonly = 1;
        }
        if (!is("dock-pulled-in-start"))
            return RDCU_E_FAILED;
        pull();
        return RDCU_E_GONE;
    }
    if (is("swapped") && ctl->host->slot) {
        /* Another function at the address: nothing of ours is written to it. */
        fake_fn[0].cfg[0] = 0x12345678UL;
        CHECK(command(ctl->host, 6) == RDCU_E_GONE);
        return RDCU_E_GONE;
    }
    CHECK(command(ctl->host, 6) == RDCU_OK);
    CHECK(RdcuSvcSleep(ctl->host, 20) == RDCU_WAIT_ELAPSED);
    if (is("start-fails") && ctl->host->slot)
        return RDCU_E_FAILED;
    ctl->step = 1;
    memset(started, 0, sizeof(*started));
    started->WorkPeriodMs = 50;
    return RDCU_OK;
}

struct RdcuPipe { int marker; };
static RDCU_XFER *pending;
static u32 xfer_at;
static unsigned looks;
static unsigned cancels;

static void settle(RDCU_STATUS status)
{
    RDCU_XFER *xfer = pending;

    pending = NULL;
    xfer_at = 0;
    memset(xfer->Buffer, 0x33, 8);
    xfer->Actual = 8;
    xfer->Status = status;
    xfer->Complete(xfer);
}

RDCU_BOOL RdcuCtlInterrupt(RDCU_CTL *ctl)
{
    CHECK(!rdcu_stop_terminal() && ctl->step < 5);
    /* Beside a handler the call excludes it. */
    CHECK(ctl->delivery == RDCU_IRQ_NONE || !(cpu_flags() & 0x200));
    if (!ctl->asserting)
        return RDCU_FALSE;
    ctl->asserting = storming;
    ++ctl->claimed;
    RdcuSvcKick(ctl->host);
    return RDCU_TRUE;
}
void RdcuCtlDeferred(RDCU_CTL *ctl)
{
    CHECK(ctl->step < 5);
    ++looks;
    if (signal_at && (s32)(rdcv_ms() - signal_at) >= 0) {
        signal_at = 0;
        RdcuSvcEventSet(ctl->host, &port_event);
    }
    if (pending && xfer_at && (s32)(rdcv_ms() - xfer_at) >= 0)
        settle(cancels ? RDCU_E_CANCELLED : RDCU_OK);
    if ((is("core-fails") || is("dock-core-fails")) && ctl->works > 1 && ctl->host->slot)
        RdcuSvcReportFailed(ctl->host, 7, NULL);
    /* a UHCI, OHCI or EHCI core whose status register reads all ones (record 0064) */
    if ((is("core-gone") || is("dock-core-gone")) && ctl->works > 1 && ctl->host->slot)
        RdcuSvcWaitCancel(ctl->host, RDCU_CANCEL_GONE);
    /* an xHCI core whose own fence gave no proof, and one that keeps a page and runs on */
    if (is("core-keeps") && ctl->works > 1 && ctl->host->slot && !ctl->host->dma_kept) {
        CHECK(command(ctl->host, 0x0003) == RDCU_OK);
        fake_fn[0].cfg[1] |= 4;
        fake_fn[1].cfg[1] |= 4;
        RdcuSvcDmaKeep(ctl->host);
    }
    if (is("core-keeps-page") && ctl->works > 1 && ctl->host->slot)
        RdcuSvcDmaKeep(ctl->host);
}

/* The clock one timer period behind the time, which it catches up us from now. */
static void behind(u32 us)
{
    fake_held_quiet = 1;
    fake_held_us = 54930;
    fake_advance(60000);        /* past what it answered before the period was held */
    fake_serve_at = fake_us + us;
}

static u32 wait_began;
static unsigned waits_kept;
static int timed;
static int long_pass;

RDCU_U32 RdcuCtlWork(RDCU_CTL *ctl, RDCU_U32 *next)
{
    CHECK(ctl->step == 1 || (ctl->step == 2 && rdcu_stop_running()));
    /* a controller taken out is entered only as gone */
    if (ctl->host->cancel == RDCU_CANCEL_GONE && !rdcu_stop_terminal()) {
        ++ctl->works;
        return RDCU_WORK_IDLE;
    }
    ++ctl->works;
    if (long_pass && !ctl->host->slot) {
        /* A pass of 9 ms with one section of 4 ms under the core's lock, once. */
        RDCU_TOKEN token = RdcuSvcCtlLock(ctl->host);

        long_pass = 0;
        fake_advance(4000);
        RdcuSvcCtlUnlock(ctl->host, token);
        fake_advance(5000);
        return RDCU_WORK_IDLE;
    }
    if (timed && !ctl->host->slot) {
        /* A sequence of the core's that waits 50 ms each time, with no wake. */
        if (wait_began) {
            CHECK(fake_us - wait_began >= 50000);
            ++waits_kept;
        }
        behind(5000 * (waits_kept % 9));
        wait_began = fake_us;
        *next = RdcuSvcClockMs() + 50;
        return RDCU_WORK_PARKED;
    }
    if (is("parked") && !ctl->host->slot && ctl->works == 2) {
        sleeping = 1;
        CHECK(RdcuSvcSleep(ctl->host, 60000) == RDCU_WAIT_CANCELLED);
        sleeping = 0;
        *next = RdcuSvcClockMs();
        return RDCU_WORK_PASS_DONE;
    }
    if (rdcu_stop_running() && ctl->step == 1 && !ctl->host->cancel)
        CHECK(!"the stop set no cancel word");
    if (rdcu_stop_running())
        ctl->step = 2;
    return RDCU_WORK_IDLE;
}

RDCU_BOOL RdcuCtlStop(RDCU_CTL *ctl, RDCU_BOOL gone)
{
    if (gone) {
        /* as the xHCI core: the halt of what is gone is not proven, its memory kept */
        CHECK(is("core-gone") || ((dock() || is("planar-pulled")) && ctl->host->slot && ctl->step < 3));
        order[ordered++] = ctl->host->slot;
        ctl->step = 3;
        RdcuSvcDmaKeep(ctl->host);
        return RDCU_FALSE;
    }
    CHECK(ctl->step == 2);
    order[ordered++] = ctl->host->slot;
    if (is("dock-pulled-in-stop") && ctl->host->slot) {
        pull();
        ctl->step = 3;
        RdcuSvcDmaKeep(ctl->host);
        return RDCU_FALSE;
    }
    if (is("stuck") && !ctl->host->slot) {
        while (RdcuSvcSleep(ctl->host, 1000) != RDCU_WAIT_CANCELLED)
            ;
        return RDCU_FALSE;
    }
    if (pending && !ctl->host->slot) {
        CHECK(cancels == 2);
        settle(RDCU_E_CANCELLED);
    }
    RdcuSvcEventInit(ctl->host, &port_event, RDCU_EVENT_SYNCHRONIZATION);
    signal_at = rdcv_ms() + 40;
    /* Stopping does not end the waits of a stop. */
    CHECK(ctl->host->cancel == RDCU_CANCEL_STOPPING);
    CHECK(RdcuSvcEventWait(ctl->host, &port_event, 500) == RDCU_WAIT_SIGNALLED);
    CHECK(command(ctl->host, 6) == RDCU_E_REFUSED && command(ctl->host, 2) == RDCU_OK);
    ctl->step = 3;
    return !(is("halt-unproved") && ctl->host->slot);
}

RDCU_BOOL RdcuCtlHalt(RDCU_CTL *ctl)
{
    u32 bdf = ctl->host->bdf;
    CHECK(!is("unfenced") && !is("dock-start-unfenced") && !is("dock-silent")
          ? !(rdcv_pci_raw(bdf >> 8, (bdf >> 3) & 31, bdf & 7, 4) & 4) : 1);
    ++ctl->halts;
    ++halt_seen;
    return RDCU_TRUE;
}

RDCU_STATUS RdcuCtlDelivery(RDCU_CTL *ctl, RDCU_U32 irq)
{
    /* As the xHCI core: a stopped controller has nothing to move. */
    if (is("xhci") && ctl->host->slot)
        return RDCU_E_BUSY;
    CHECK(rdcv_on_work_stack() && (cpu_flags() & 0x200));
    if (is("irq-mask-owed") && rdcu_stop_running() && ctl->host->slot)
        return RDCU_E_FAILED;
    ctl->delivery = irq;
    return RDCU_OK;
}
void RdcuCtlClose(RDCU_CTL *ctl)
{
    if (is("start-fails") || !ctl->step)
        return;
    CHECK(!dock_fails_start() || !ctl->host->slot || !"a failed start closed twice");
    CHECK(ctl->step == 3 && ctl->delivery == RDCU_IRQ_NONE);
    /* The last handler is gone before Close. */
    CHECK(!with_irq() || ctl->host->slot || is("irq-mask-owed") || (slave_mask & IRQ_BIT));
    ctl->step = 5;
}
void RdcuCtlRelease(RDCU_CTL *ctl)
{
    if (is("start-fails") || !ctl->step)
        return;
    CHECK(ctl->step == 5 && unbound);
    ctl->step = 6;
    if (is("kept") && ctl->host->slot)
        RdcuSvcDmaKeep(ctl->host);
    RdcuSvcKeptDone(ctl->host);
    RdcuSvcDmaFree(ctl->host, ctl->ring, 8192);
}
void RdcuCtlDestroy(RDCU_CTL *ctl)
{
    CHECK(ctl->step == 6 && !ctl->host->dma_kept);
    ctl->step = 7;
    if (is("irq-opened-late") && !ctl->host->slot)
        slave_mask &= ~IRQ_BIT;
}

static unsigned ticks, input_ticks, services;
void rdcu_vpsw_bind(RDCU_HOST *host, RDCU_CTL *ctl)
{
    /* before the start, and for an xHCI alone */
    CHECK(host == ctl->host && block.result.pci[host->row] == RDHO_UNTOUCHED && is("xhci") && host->slot);
    ++routed;
}
int rdcu_vpsw_owed(const RDCU_HOST *host) { return is("route-owed") && host->slot; }
int rdcu_poll_bind_classes(RDCU_HOST *host, RDCU_CTL *ctl)
{
    CHECK(host == ctl->host && (is("bios-owned") || !(fake_fn[host->row].cfg[1] & 4)));
    return !(is("bind-refused") && host->slot);
}
RDCUCL_STATUS RdcuClAcSetCtl(RDCU_HOST *host, RDCU_CTL *ctl) { (void)host; CHECK(!ctl); ++unbound; return RDCUCL_OK; }
RDCU_BOOL RdcuClAcXferKept(RDCU_XFER *xfer) { (void)xfer; return RDCU_FALSE; }
void RdcuClAcResetBegin(RDCU_DEV *dev) { (void)dev; }
RDCU_STATUS RdcuClAcResetRestore(RDCU_DEV *dev) { (void)dev; return RDCU_OK; }
void RdcuClAcResetEnd(RDCU_DEV *dev, RDCU_STATUS status) { (void)dev; (void)status; }
#ifndef DISK_MODEL
void RdcuClCbService(void) { CHECK(!rdcu_stop_pending()); ++services; }
static unsigned flushes, closes;
void rdcu_vdisk_service(void) { CHECK(!rdcu_stop_pending() && rdcv_on_work_stack()); }
/* the tree's table (rdcuvids.c, under test in tests/dos-host/idmodel.c) */
void rdcu_vapi_present(RDCU_HOST *host, RDCU_DEV *dev) { (void)host; (void)dev; }
void rdcu_vapi_absent(RDCU_DEV *dev) { (void)dev; }
int rdcu_vdisk_pending(void) { return 0; }
int rdcu_vdisk_flush(void)
{
    CHECK(!rdcu_stop_pending() && (!created || !ctls[0].host->cancel));
    ++flushes;
    /* the disks missed are gone (2), or a cache of another disk not written (0) */
    if (is("dock-pulled-unflushed") || is("stick-pulled-unflushed")) return 2;
    return !is("unflushed") && !is("dock-pulled-other-unflushed");
}
void rdcu_vdisk_close(void) { ++closes; }
#endif
void RdcuClCbTick(void) { CHECK(!rdcu_stop_terminal()); ++ticks; }
RDCU_STATUS RdcuClCbPresent(RDCU_HOST *host, RDCU_DEV *dev) { (void)host; (void)dev; return RDCU_OK; }
RDCU_U32 RdcuClCbAbsent(RDCU_HOST *host, RDCU_DEV *dev) { (void)host; (void)dev; return 0; }
RDCU_BOOL RdcuClCbAbsentDone(RDCU_HOST *host, RDCU_U32 ticket) { (void)host; (void)ticket; return RDCU_TRUE; }
void rdcu_vinput_class_tick(void) { CHECK(!rdcu_stop_pending()); CHECK(++input_ticks <= ticks); }
RDCU_STATUS RdcuXferSubmit(RDCU_PIPE *pipe, RDCU_XFER *xfer)
{
    (void)pipe;
    CHECK(sync_held && !pending && (xfer->DevAddr & 4095) == 0);
    CHECK(xfer->Direction == RDCU_DIR_IN || ((u8 *)xfer->Buffer)[7] == 0x49);
    if (is("sync-refused"))
        return RDCU_E_BUSY;
    pending = xfer;
    cancels = 0;
    xfer_at = is("sync") ? rdcv_ms() + 5 : 0;
    return RDCU_OK;
}
RDCU_STATUS RdcuXferCancel(RDCU_PIPE *pipe)
{
    (void)pipe;
    CHECK(rdcu_stop_running() && pending);
    ++cancels;
    return RDCU_E_CANCELLED;    /* stopping is set: nothing is proved drained */
}
RDCU_BOOL RdcuXferCancelOne(RDCU_PIPE *pipe, RDCU_XFER *xfer)
{
    (void)pipe;
    CHECK(sync_held && xfer == pending);
    ++cancels;
    return RDCU_TRUE;
}

/* A caller's synchronous request through the real pump. */
static void requests(void)
{
    RDCU_HOST *host = ctls[0].host;
    RDCU_PIPE pipe;
    char caller[8];
    RDCU_SIZE actual = 99;
    u32 used = rdcv_stats.allocs - rdcv_stats.frees;

    host->client_bytes = 8;
    host->client_timeout_ms = 100;
    memset(caller, 0x49, sizeof(caller));
    CHECK(rdcu_sync_transfer(host, &pipe, caller, 9, RDCU_DIR_IN, 50, &actual) == RDCU_E_REFUSED);
    if (is("sync") || is("sync-refused")) {
        CHECK(rdcu_sync_transfer(host, &pipe, caller, 8, RDCU_DIR_OUT, 50, &actual) ==
              (is("sync") ? RDCU_OK : RDCU_E_BUSY));
        if (is("sync")) {
            CHECK(actual == 8 && caller[7] == 0x49);
            CHECK(rdcu_sync_transfer(host, &pipe, caller, 8, RDCU_DIR_IN, 50, &actual) == RDCU_OK);
            CHECK(actual == 8 && caller[0] == 0x33 && caller[7] == 0x33);
        }
        CHECK(!sync_held && !host->request && rdcv_stats.allocs - rdcv_stats.frees == used);
        return;
    }
    CHECK(rdcu_sync_transfer(host, &pipe, caller, 8, RDCU_DIR_IN, 50, &actual) == RDCU_E_CANCELLED);
    CHECK(cancels == 1 && actual == 0 && !sync_held && host->request && pending);
    /* The device still owns the request: no second one, and nothing of the caller's. */
    CHECK(rdcu_sync_transfer(host, &pipe, caller, 8, RDCU_DIR_IN, 50, &actual) == RDCU_E_REFUSED);
    if (is("sync-at-exit"))
        return;                 /* the stop settles it */
    xfer_at = rdcv_ms();
    fake_run_ms(20);
    CHECK(!pending && caller[0] == 0x49 && caller[7] == 0x49);
    CHECK(rdcu_sync_transfer(host, &pipe, caller, 9, RDCU_DIR_IN, 50, &actual) == RDCU_E_REFUSED);
}

static int pinned;
int rdcu_transfer_pin(const volatile RDHO_BLOCK *b, u32 generation)
{
    CHECK(b == &block && generation == 3);
    pinned = 1;
    return 1;
}
void rdcu_transfer_finish(const volatile RDHO_BLOCK *b, u32 generation)
{
    CHECK(b == &block && generation == 3 && b->result.terminal == RDHO_EXIT_SAFE);
    transfer_done = 1;
}

static void pull(void) { fake_fn[0].cfg[0] = 0xFFFFFFFFUL; }

static void row(unsigned i, unsigned type, unsigned dev, u32 bar)
{
    rdcu_offered.pci[i].bdf = (RDCU_U16)(dev << 3);
    rdcu_offered.pci[i].type = (RDCU_U8)type;
    rdcu_offered.pci[i].disposition = RDHO_RELEASED;
    rdcu_offered.pci[i].bar[0] = bar;
    if (with_irq()) {
        rdcu_offered.pci[i].irq_owner = RDHO_IRQ_EXCLUSIVE;
        rdcu_offered.pci[i].irq_line = 11;
    }
    fake_fn[i].dev = dev;
    fake_fn[i].cfg[0] = 0;
    fake_fn[i].cfg[1] = is("bios-owned") ? 6 : 2;
    fake_fn[i].cfg[2] = (u32)RDHO_PCI_CLASS(type) << 8;
    fake_fn[i].cfg[4] = bar;
    fake_nfn = i + 1;
}

static u32 cancel_at;
static void cancel_in_a_wait(void)
{
    if (cancel_at && (s32)(fake_us - cancel_at) >= 0) {
        ctls[0].host->cancel = RDCU_CANCEL_GONE;
        cancel_at = 0;
    }
}

static void waits(void)
{
    static const u32 asked[] = { 0, 1, 9, 10, 11, 25, 137, 400 };
    unsigned i;
    u32 before;
    RDCU_EVENT event;

    if (!rdcv_on_work_stack())
        return;
#if RDCU_VMM_TARGET == 0x0300
    if (is("slow-timer")) {
        before = fake_us;
        CHECK(RdcuSvcSleep(ctls[0].host, 400) == RDCU_WAIT_ELAPSED);
        CHECK(fake_us - before >= 400000UL);
        CHECK(fake_us - before < 560000UL);
        return;
    }
#endif
    for (i = 0; i < sizeof(asked) / sizeof(asked[0]); ++i) {
        before = fake_us;
        CHECK(RdcuSvcSleep(ctls[0].host, asked[i]) == RDCU_WAIT_ELAPSED);
        CHECK(fake_us - before >= asked[i] * 1000);
        CHECK(fake_us - before < asked[i] * 1300 + 12000);
    }
    RdcuSvcEventInit(ctls[0].host, &event, RDCU_EVENT_SYNCHRONIZATION);
    RdcuSvcEventSet(ctls[0].host, &event);
    CHECK(RdcuSvcEventWait(ctls[0].host, &event, 30) == RDCU_WAIT_SIGNALLED);
    CHECK(RdcuSvcEventWait(ctls[0].host, &event, 30) == RDCU_WAIT_TIMED_OUT);
    before = fake_us;
    ctls[0].host->cancel = RDCU_CANCEL_STOPPING;
    CHECK(RdcuSvcSleep(ctls[0].host, 1000) == RDCU_WAIT_CANCELLED && fake_us - before < 1000);
    ctls[0].host->cancel = RDCU_CANCEL_NONE;
    /* The word set inside the last piece, with nothing signalled. */
    cancel_at = fake_us + 2000;
    fake_irq_hook = cancel_in_a_wait;
    CHECK(RdcuSvcSleep(ctls[0].host, 5) == RDCU_WAIT_CANCELLED);
    fake_irq_hook = NULL;
    CHECK(!cancel_at);
    ctls[0].host->cancel = RDCU_CANCEL_NONE;
}

#ifndef DISK_MODEL              /* which links none of the class adapter */
/* The class adapter's units that this model does not link. */
const RDCUCL_CLASS RdcuHidClass = {0};
void HidSourceDone(RDCUCL_HOST *host) { (void)host; }
RDCUCL_STATUS RdcuClAcBindView(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end,
                               ULONG class_flags, UCHAR *view, RDCUCL_DEV **out)
{
    (void)host; (void)dev; (void)iface; (void)end; (void)class_flags; (void)view;
    *out = NULL;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuClAcBindCollected(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface,
                                    const RDCU_DEV_INFO *snapshot, RDCUCL_DEV **out)
{
    (void)host; (void)dev; (void)iface; (void)snapshot; (void)out;
    return RDCUCL_E_PARAM;
}
void RdcuClAcUnbind(RDCUCL_DEV *dev) { (void)dev; }
RDCUCL_STATUS RdcuClAcSetReset(RDCUCL_DEV *dev, const RDCUCL_AC_RESET_OPS *ops, PVOID ctx)
{
    (void)dev; (void)ops; (void)ctx;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuClAcDetachBegin(RDCUCL_DEV *dev) { (void)dev; return RDCUCL_OK; }
void RdcuClAcAbsentBegin(RDCU_DEV *dev) { (void)dev; }
void RdcuClAcAbsentEnd(RDCU_DEV *dev) { (void)dev; }
void RdcuClAcHoldBulkIn(RDCUCL_DEV *dev, BOOLEAN hold) { (void)dev; (void)hold; }
void RdcuClAcDeferred(void) { }
RDCUCL_STATUS RdcuClDevReset(RDCUCL_DEV *dev, ULONG kind) { (void)dev; (void)kind; return RDCUCL_E_IO; }

static RDCUCL_STATUS class_waits(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG number, RDCUCL_INST **inst)
{
    static const u32 asked[] = { 1, 10, 20, 50, 137 };
    RDCUCL_EVENT event;
    u32 before, after;
    unsigned i;

    (void)dev; (void)number; (void)inst;
    RdcuClEventInit(host, &event, RDCUCL_EVENT_NOTIFICATION);
    for (i = 0; i < sizeof(asked) / sizeof(asked[0]); ++i)
        for (after = 500; after < asked[i] * 1000; after += 7000) {
            behind(after);
            before = fake_us;
            CHECK(RdcuClSleep(host, asked[i]) == RDCUCL_WAIT_ELAPSED && !fake_held_us);
            CHECK(fake_us - before >= asked[i] * 1000);
            behind(after);
            before = fake_us;
            CHECK(RdcuClEventWait(host, &event, asked[i]) == RDCUCL_WAIT_TIMED_OUT && !fake_held_us);
            CHECK(fake_us - before >= asked[i] * 1000);
        }
    return RDCUCL_E_IO;
}
static void class_detach(RDCUCL_INST *inst) { (void)inst; }
static ULONG class_work(RDCUCL_INST *inst, ULONG *not_before) { (void)inst; (void)not_before; return 0; }

/* No time stamp counter: a minimum wait holds over a timer period caught up inside it. */
static void caught_up(void)
{
    static const u32 asked[] = { 1, 9, 10, 11, 20, 50, 137 }, stalls[] = { 1, 50, 1000, 3000 };
    static const UCHAR iface[9];
    RDCUCL_CLASS cls;
    u32 before, after;
    unsigned i;

    if (!rdcv_on_work_stack())
        return;
    CHECK(!rdcv_tsc_per_ms());
    for (i = 0; i < sizeof(asked) / sizeof(asked[0]); ++i)
        for (after = 500; after < asked[i] * 1000; after += 3000) {
            behind(after);
            before = fake_us;
            CHECK(RdcuSvcSleep(ctls[0].host, asked[i]) == RDCU_WAIT_ELAPSED && !fake_held_us);
            CHECK(fake_us - before >= asked[i] * 1000);
            CHECK(fake_us - before < asked[i] * 1300 + 90000);
        }
    for (i = 0; i < sizeof(stalls) / sizeof(stalls[0]); ++i)
        for (after = 0; after < stalls[i]; after += stalls[i] / 5 + 1) {
            behind(after);
            before = fake_us;
            RdcuSvcStall(stalls[i]);
            CHECK(fake_us - before >= stalls[i]);
        }
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = class_waits;
    cls.Detach = class_detach;
    cls.Work = class_work;
    CHECK(RdcuClChAttach(&cls, 0, ctls[0].host, (RDCU_DEV *)&cls, iface, iface + 9, NULL) == RDCUCL_E_IO);
}
#else
#define caught_up waits
#endif

static int waits_done;
static void waits_body(void)
{
    if (is("caught-up"))
        caught_up();
    else
        waits();
    waits_done = 1;
    rdcv_work_end();
}

#if RDCU_VMM_TARGET == 0x0300
/* The contract's count against the time, over periods lost with interrupts off and
   caught up later. */
static void clock_30(void)
{
    u32 began, first, ms, last, units, i;
    int counter = is("clock");

    CHECK((rdcv_tsc_per_ms() != 0) == counter && rdcv_clock_kind() == RDCV_CLK_SYSTIME);
    first = last = RdcuSvcClockMs();
    units = RdcuSvcClockUnits();
    began = fake_us;
    for (i = 0; i < 40; ++i) {
        if (i == 5) {
            fake_eflags &= ~0x200UL;
            (void)rdcu_vmm_time();
            periods_held = 1;
        }
        if (i == 20) {
            periods_held = 0;
            fake_eflags |= 0x200UL;
        }
        if (i == 30) {
            CHECK(periods_lost >= 2);
            periods_lost = 0;
        }
        fake_advance(10000);
        (void)rdcu_vmm_time();
        ms = RdcuSvcClockMs();
        CHECK((s32)(ms - last) >= 0);
        last = ms;
        if (counter) {
            CHECK(ms - first <= (fake_us - began) / 1000 + 1);
            CHECK(ms - first + 2 >= (fake_us - began) / 1000 * 94 / 100);
        }
    }
    CHECK(RdcuSvcClockUnits() - units >= 3 && RdcuSvcClockUnits() - units <= 4);
}
#endif

static u32 lines(const char *text);
static u32 figure_of(const char *name)
{
    const char *p = strstr(fake_e9, name);
    CHECK(p);
    return strtoul(p + strlen(name), NULL, 16);
}

/* The line of the longest times: no less than what passed, and little more. On 3.0 with no
   counter its clock has whole milliseconds, and stands with interrupts off. */
static void times(void)
{
    u32 slack = VMM_VERSION == 0x0300 && !fake_tsc_present ? 1000 : 0;

    CHECK(lines("USB times: timer counts ") == 1);
    CHECK(figure_of("timer counts") <= TIMER_COUNTS && figure_of("timer counts") + 1300 > TIMER_COUNTS);
    CHECK(figure_of("pass us") + slack + 500 >= 9000 && figure_of("pass us") < 10500);
    if (!slack)
        CHECK(figure_of("interrupts off us") + 250 >= 4000 && figure_of("interrupts off us") < 4500);
}

static u32 lines(const char *text)
{
    const char *p = fake_e9;
    u32 n = 0;
    while ((p = strstr(p, text)) != NULL) {
        ++n;
        ++p;
    }
    return n;
}

extern void rdcu_exec_dma_range(u32 linear, u32 phys, u32 bytes);

/* As Device_Init leaves it. */
static void prepare(void)
{
    static u32 heap[HEAP_DWORDS];
    static unsigned char memory[(PAGES + 1) * 4096];
    u32 linear = ((u32)memory + 4095) & ~4095UL;
    unsigned i;

    vxd_reset();
    fake_ver = VMM_VERSION;
#if RDCU_VMM_TARGET == 0x0300
    fake_sys_fn = system_time_30;
#endif
    fake_tsc_present = !is("no-tsc") && !is("clock-no-tsc") && !is("caught-up") &&
                       !is("timed-work") && !is("late-flush");
    /* the fence's second look waits on the counter, which must then advance */
    if (dock() || is("planar-pulled"))
        fake_tsc_read_us = 1;
    row(0, is("xhci") ? 3 : 1, 3, 0x02000000UL);
    row(1, 2, 4, 0x02010000UL);
    if (dock())
        rdcu_offered.pci[0].reserved[1] = is("dock-no-memory") ? RDHO_ROW_PLUGGED | 0x80 : RDHO_ROW_PLUGGED;
    block.header.state = RDHO_OFFERED;
    block.header.target = RDHO_WIN31;
    rdcu_offered.settings.ownership = with_irq() ? RDHO_SW_IRQ : 0;
    block.header.generation = block.result.generation = resident = 3;
    block.header.pci_count = 2;
    for (i = 0; i < RDCU_SET_COUNT; ++i)
        rdcu_offered.settings.entries[i].id = i;
    rdcu_offered.settings.entries[RDCU_SET_DEBUG_LEVEL].value = 3;
    rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value = 320;
    block.dma_phys = 0x01000000UL;
    block.dma_bytes = PAGES * 4096UL;
    memset(memory, 0x5A, sizeof(memory));

    rdcu_exec_init();
    CHECK(rdcv_map_ahead(0x02000000UL, 4096) && rdcv_map_ahead(0x02010000UL, 1024));
    CHECK(rdcv_prepare() == RDCV_OK && !rdcv_clock_opted_in());
    /* As rdcuvxfr.c does: the helpers' own one-page pool leaves no heap. */
    CHECK(!rdcv_alloc(16));
    rdcu_exec_dma_range(linear, block.dma_phys, block.dma_bytes);
    CHECK(rdcv_dma_init((u32)heap, sizeof(heap)) && rdcv_alloc(16));
    /* a dock's NVMe drive with no USB controller of it or of the computer */
    if (is("nvme-only"))
        rdcu_offered.pci[0].disposition = rdcu_offered.pci[1].disposition = RDHO_EXCLUDED;
    if (is("dock-silent")) {
        /* the dock's controller behind a port that goes on showing a card */
        rdcu_offered.pci[0].bdf |= 0x100;
        fake_fn[0].bus = 1;
        fake_fn[2].bus = 0;
        fake_fn[2].dev = 9;
        fake_fn[2].fn = 0;
        memset(fake_fn[2].cfg, 0, sizeof(fake_fn[2].cfg));
        fake_fn[2].cfg[0] = 0x15D38086UL;
        fake_fn[2].cfg[1] = 0x00100000UL;
        fake_fn[2].cfg[3] = 0x00010000UL;
        fake_fn[2].cfg[6] = 0x00010100UL;
        fake_fn[2].cfg[13] = 0x60;
        fake_fn[2].cfg[0x60 / 4] = 0x01420010UL;
        fake_fn[2].cfg[0x78 / 4] = 0x00400000UL;       /* presence detect */
        fake_nfn = 3;
    }
    CHECK(rdcu_run_prepare(&block, &resident, linear));
    CHECK(!created && fake_fn[0].cfg[1] == fake_fn[1].cfg[1] &&
          fake_fn[1].cfg[1] == (is("bios-owned") ? 6UL : 2UL));
    if (is("nvme-only"))
        rdcu_run_nvme(1);
    block.result.phase = RDHO_PREPARED;
}

#ifndef DISK_MODEL
/* What the ordinary path makes of the helpers' IRQ span, on the pinned helpers
   themselves: without a clock profile it always refuses, and the work context
   says yes with interrupts off. Were a later pin to change one, look again at
   section 22.4. */
static void helpers_irq_span(void)
{
    RDCV_RESERVATION r;
    u32 flags = cpu_save_cli();

    r.Slot = 0;
    CHECK(!rdcv_clock_opted_in() && rdcv_state() == RDCV_S_ARMED);
    CHECK(rdcv_irq_span_begin(0, &r) == RDCV_ERR_CLOCK && !r.Slot);
    CHECK(rdcv_clock_work_context());
    cpu_restore(flags);
}

static void interrupts(void)
{
    unsigned i;
    u32 before;

    helpers_irq_span();
    if (is("irq-refused")) {
        CHECK(!irq_virtual && !irq_unmasks && (slave_mask & IRQ_BIT));
        ctls[1].asserting = 1;
        fake_run_ms(20);
        CHECK(ctls[1].claimed == 1);
        return;
    }
    if (is("irq-never-masked")) {
        /* VPICD gave the line, its mask does not reach the PIC: polled, and the line is owed. */
        CHECK(irq_virtual && !irq_unmasks && !(slave_mask & IRQ_BIT));
        return;
    }
    CHECK(irq_unmasks == 1 && !(slave_mask & IRQ_BIT) && lines("USB interrupts on IRQ 11\n") == 1);
    for (i = 0; i < 2; ++i) {
        CHECK(ctls[i].delivery == RDCU_IRQ_LINE);
        /* The pump comes for it, not at the next heartbeat. */
        fake_run_ms(3);
        before = fake_us;
        looks = 0;
        ctls[i].asserting = 1;
        CHECK(raise_line() && ctls[i].claimed == 1 && irq_eois == (int)i + 1 && !looks);
        fake_run_events();
        CHECK(looks && fake_us - before < 1000 && !raise_line());
    }
    if (is("irq-storm")) {
        /* The pump does not come: the line is given up, and USB goes on. */
        ctls[0].asserting = storming = 1;
        for (before = 0; raise_line(); ++before)
            CHECK(before < 2 * RDCU_IRQ_BURST);
        CHECK(before >= RDCU_IRQ_BURST - 10 && (slave_mask & IRQ_BIT));
        storming = 0;
        i = ctls[0].claimed;
        fake_run_ms(300);
        CHECK(ctls[0].delivery == RDCU_IRQ_NONE && ctls[1].delivery == RDCU_IRQ_NONE);
        CHECK(!rdcu_stop_pending() && lines("given up, polling, IRQ 11\n") == 1);
        CHECK(ctls[0].claimed == (int)i + 1 && irq_unmasks == 1);
    }
}

int main(int argc, char **argv)
{
    u32 before;
    unsigned i;

    mode = argc > 1 ? argv[1] : "clean";
    prepare();
#if RDCU_VMM_TARGET == 0x0300
    if (is("clock") || is("clock-no-tsc")) {
        clock_30();
        return 0;
    }
    if (is("slow-timer")) {
        /* Time-outs that VMM serves once in a timer period of 55 ms. */
        ((RDCV_HOST *)rdcv_host)->work_body = waits_body;
        CHECK(rdcv_arm() == RDCV_OK);
        ctls[0].host = (RDCU_HOST *)calloc(1, sizeof(RDCU_HOST));
        for (i = 0; i < 60 && !waits_done; ++i) {
            fake_advance(PERIOD_US);
            fake_fire_timers();
            fake_run_events();
        }
        CHECK(waits_done);
        return 0;
    }
#endif
    if (is("waits") || is("caught-up")) {
        ((RDCV_HOST *)rdcv_host)->work_body = waits_body;
        CHECK(rdcv_arm() == RDCV_OK);
        ctls[0].host = (RDCU_HOST *)calloc(1, sizeof(RDCU_HOST));
        for (i = 0; i < (is("waits") ? 15U : 600U) && !waits_done; ++i)
            fake_run_ms(100);
        CHECK(waits_done);
        /* A line is ended once, whether or not the caller ended it. */
        CHECK(RdcuSvcLogLine("no end") && RdcuSvcLogLine("an end\n") && RdcuSvcLogLine("next"));
        CHECK(lines("no end\nan end\nnext\n") == 1);
        return 0;
    }
    if (is("changed"))
        rdcu_offered.pci[1].device = 0x1234;
    if (is("moved"))
        fake_fn[1].cfg[4] = 0x02020000UL;
    fake_cfc_outs = 0;
    if (is("dock-gone-before-start"))
        pull();
    rdcu_run_open();
    CHECK(block.result.phase == RDHO_RUNNING);
    if (is("nvme-only")) {
        fake_run_ms(100);
        CHECK(!created);
        rdcu_poll_exit();
        CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && !halt_seen);
        return 0;
    }
    fake_run_ms(is("early-exit") ? 0 : is("exit-in-start") ? 3 : 400);
    if (is("changed") || is("moved")) {
        /* The offer no longer names this controller, or its window moved. */
        CHECK(created == 1 && !ctls[0].step && block.result.pci[1] == RDHO_UNTOUCHED);
        CHECK(!fake_cfc_outs && block.result.terminal == RDHO_EXIT_RETAIN);
        return 0;
    }
    if (is("dock-start-unfenced")) {
        /* Its memory access cannot be ended: USB stops as a whole. */
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done);
        return 0;
    }
    if (is("dock-gone-before-start") || is("dock-no-memory") || dock_fails_start()) {
        /* The computer's own goes on; the dock's is never touched again. */
        CHECK(block.result.phase == RDHO_RUNNING && !rdcu_stop_pending() && !halt_seen);
        CHECK(created == (dock_fails_start() ? 2U : 1U) && ctls[0].step == 1);
        rdcu_poll_exit();
        CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && ordered == 1 && !order[0]);
        CHECK(block.result.pci[0] == (RDHO_CLEAN | RDHO_IRQ_PROVED) &&
              block.result.pci[1] == (RDHO_CLEAN | RDHO_IRQ_PROVED));
        return 0;
    }
    if (is("core-keeps-page")) {
        fake_run_ms(300);
        CHECK(block.result.phase == RDHO_RUNNING && !rdcu_stop_pending() && !ordered && !lines("USB controller gone\n"));
        return 0;
    }
    if (is("dock-pulled") || (is("dock-core-fails") || is("dock-core-gone")) || is("planar-pulled") || is("dock-moved") || is("core-gone")) {
        CHECK(created == 2);
        if (is("core-gone")) {
            /* one of the computer's own: it is taken out alone, and USB as a whole goes on */
            fake_run_ms(300);
            CHECK(block.result.phase == RDHO_RUNNING && !rdcu_stop_pending() && !halt_seen);
            CHECK(ordered == 1 && order[0] == 1 && ctls[1].step == 6 && ctls[0].step == 1 && unbound == 1);
            CHECK((fake_fn[0].cfg[1] & 4) != (fake_fn[1].cfg[1] & 4));
            CHECK(lines("USB controller gone\n") == 1);
            rdcu_poll_exit();
            CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && ctls[0].step == 7);
            return 0;
        }
        if (is("dock-moved"))
            fake_fn[0].cfg[4] = 0;
        else if (!(is("dock-core-fails") || is("dock-core-gone")))
            pull();
        fake_cfc_outs = 0;
        fake_run_ms(300);
        /* It alone is stopped, as gone, and released; its memory stays kept. */
        CHECK(block.result.phase == RDHO_RUNNING && !rdcu_stop_pending() && !halt_seen);
        CHECK(ordered == 1 && order[0] == 1 && ctls[1].step == 6 && ctls[0].step == 1 && unbound == 1);
        /* Nothing is written to what is gone; one still there loses its memory access. */
        CHECK((is("dock-core-fails") || is("dock-core-gone")) || is("dock-moved") ? !(fake_fn[0].cfg[1] & 4) : !fake_cfc_outs);
        CHECK(lines("USB controller gone\n") == 1);
        looks = 0;
        fake_run_ms(300);
        CHECK(looks && ordered == 1);
        rdcu_poll_exit();
        CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && ctls[0].step == 7);
        CHECK(block.result.pci[0] == (RDHO_CLEAN | RDHO_IRQ_PROVED) &&
              block.result.pci[1] == (RDHO_CLEAN | RDHO_IRQ_PROVED));
        return 0;
    }
    if (is("start-fails") || is("core-fails") || is("core-keeps") || is("bind-refused") || is("swapped")) {
        CHECK(block.result.phase == RDHO_EXIT && block.result.terminal == RDHO_EXIT_RETAIN);
        CHECK(block.result.pci[0] == RDHO_FENCED && block.result.pci[1] == RDHO_FENCED);
        CHECK(!(fake_fn[0].cfg[1] & 4) && !(fake_fn[1].cfg[1] & 4) && halt_seen == 2);
        CHECK(!is("bind-refused") || !ctls[1].step);
        rdcu_poll_exit();
        rdcu_stop_fatal();
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done && !ordered);
        CHECK(rdcv_state() == RDCV_S_STOPPED && !timer_handle && !event_handle);
        return 0;
    }
    if (is("early-exit") || is("exit-in-start")) {
        /* Before the worker ran at all, and while the first start waits. */
        CHECK(created == (unsigned)is("exit-in-start") && !ctls[0].step);
        rdcu_poll_exit();
        CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && !halt_seen);
        CHECK(ctls[0].step == (is("exit-in-start") ? 7U : 0U) && !ctls[1].step);
        CHECK(block.result.pci[0] == (RDHO_CLEAN | RDHO_IRQ_PROVED) &&
              block.result.pci[1] == (RDHO_CLEAN | RDHO_IRQ_PROVED));
        return 0;
    }
    CHECK(created == 2 && ctls[0].step == 1 && block.result.pci[1] == RDHO_STARTED);
    if (is("suspended-start")) {
        CHECK(sleeping && block.result.pci[0] == RDHO_STARTING);
    } else {
        CHECK(ctls[1].step == 1 && block.result.pci[0] == RDHO_STARTED);
        CHECK((fake_fn[0].cfg[1] & 4) && (fake_fn[1].cfg[1] & 4));
    }
    if (is("parked"))
        CHECK(sleeping);
    CHECK(is("parked") || is("suspended-start") || (services && input_ticks));
    if (!strncmp(mode, "sync", 4))
        requests();
    if (is("timed-work")) {
        timed = 1;
        fake_run_ms(3000);
        CHECK(waits_kept >= 9);
        return 0;
    }
    if (with_irq())
        interrupts();
    if (is("hurry")) {
        looks = 0;
        fake_run_ms(100);
        CHECK(looks >= 8 && looks <= 30);
        rdcu_exec_hurry(1);
        looks = 0;
        fake_run_ms(100);
        CHECK(looks >= 100);
        rdcu_exec_hurry(0);
    }
    if (is("late")) {
        for (i = 0; i < 2; ++i) {
            fake_advance(1500000);
            fake_run_ms(50);
        }
        CHECK(lines("served late") == 1 && !rdcu_stop_pending());
    }
    if (is("clean") || is("no-tsc")) {
        long_pass = 1;
        fake_run_ms(200);
        CHECK(!long_pass);
    }
    if (is("timer-held")) {
        fake_held_us = 1000;
        fake_serve_at = fake_us + 40000;
    }
    if (is("unfenced"))
        fake_cfg_readonly = 1;
    if (is("fatal") || is("unfenced") || is("irq-fatal")) {
        fake_eflags &= ~0x200UL;
        rdcu_stop_fatal();
        CHECK(!halt_seen && !ordered && block.result.terminal == RDHO_EXIT_RETAIN);
        for (i = 0; i < 2; ++i)
            CHECK(block.result.pci[i] == (is("unfenced") ? RDHO_UNFENCED : RDHO_FENCED));
        CHECK(slave_mask & IRQ_BIT);
        CHECK(rdcv_state() == RDCV_S_STOPPED && !transfer_done);
        return 0;
    }
    before = fake_us;
    if (is("dock-pulled-at-exit") || is("dock-pulled-unflushed") || is("dock-pulled-other-unflushed") ||
        is("dock-silent"))
        pull();
    rdcu_poll_exit();
    if (is("dock-silent")) {
        /* one read of all ones with its slot still full proves nothing: DOS does not take USB back */
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done);
        return 0;
    }
    if (is("dock-pulled-other-unflushed")) {
        /* the pulled dock does not excuse another disk's cache */
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done);
        return 0;
    }
    if (dock()) {
        CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && !halt_seen);
        CHECK(ctls[0].step == 7 && ctls[1].step == (is("dock-clean") ? 7U : 6U) && ordered == 2);
        CHECK(block.result.pci[0] == (RDHO_CLEAN | RDHO_IRQ_PROVED) &&
              block.result.pci[1] == (RDHO_CLEAN | RDHO_IRQ_PROVED));
        return 0;
    }
    CHECK(pinned && block.result.phase == RDHO_EXIT && !timer_handle && !event_handle && !defer_handle);
    if (is("stuck") || is("suspended-start")) {
        CHECK(fake_us - before >= RDCU_STOP_MS * 1000UL &&
              fake_us - before < (RDCU_STOP_MS + LIMIT_SLACK) * 1000UL);
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done);
        CHECK(!(fake_fn[0].cfg[1] & 4) && !(fake_fn[1].cfg[1] & 4));
        CHECK(!ctls[is("stuck") ? 0 : 1].halts);
        /* What the parked start or stop would write next is refused. */
        CHECK(command(ctls[is("stuck") ? 0 : 1].host, 6) == RDCU_E_REFUSED);
        CHECK(command(ctls[0].host, 2) == RDCU_E_REFUSED);
        return 0;
    }
    if (is("unflushed")) {
        /* Every controller stopped, and still DOS does not take USB back. */
        CHECK(ctls[0].step == 7 && ctls[1].step == 7 && !halt_seen && flushes == 1);
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done && closes == 1);
        return 0;
    }
    if (is("irq-stays-open") || is("irq-opened-late") || is("irq-never-masked")) {
        CHECK(ctls[0].step == (is("irq-opened-late") ? 7U : 3U));
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done && ordered == 2);
        return 0;
    }
    if (is("kept") || is("halt-unproved") || is("irq-mask-owed") || is("route-owed")) {
        CHECK(block.result.terminal == RDHO_EXIT_RETAIN && !transfer_done && ordered == 2);
        /* The other controller still stopped cleanly. */
        CHECK(ctls[0].step == 7 && ctls[1].step < 7 && block.result.pci[0] == RDHO_FENCED);
        return 0;
    }
    CHECK(block.result.terminal == RDHO_EXIT_SAFE && transfer_done && unbound == 2);
    CHECK(block.result.pci[0] == (RDHO_CLEAN | RDHO_IRQ_PROVED));
    CHECK(block.result.pci[1] == (RDHO_CLEAN | RDHO_IRQ_PROVED));
    CHECK(ctls[0].step == 7 && ctls[1].step == 7 && !halt_seen);
    CHECK(ordered == 2 && order[0] == 1 && order[1] == 0);
    CHECK(slave_mask & IRQ_BIT);
    CHECK(!is("irq") || lines("USB interrupts served, ended: 2\n") == 1);
    CHECK(rdcv_worker_state() == RDCV_W_DEAD && rdcv_state() == RDCV_S_STOPPED);
    CHECK(fake_us - before < 2000000UL);
    CHECK(lines(VMM_VERSION == 0x0300 ? "USB clock 00000001 counter" : "USB clock 00000000 counter") == 1);
    if (is("clean") || is("no-tsc"))
        times();
    CHECK((lines("counter 00000000") == 1) == is("no-tsc") && !lines(" passes 00000000"));
    rdcu_stop_fatal();
    rdcu_poll_exit();
    CHECK(block.result.terminal == RDHO_EXIT_SAFE && !halt_seen);
    CHECK(closes == 1 && flushes == 1);
    return 0;
}
#endif
