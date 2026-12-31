/* The stop of the enhanced mode host, record 0010, sections 22.1 and 22.3. */
#include "rdcuvsvc.h"
#include "rdcuvirq.h"
#include "rdcvtime.h"
#include "rdcvcpu.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuclac.h"
#endif
#include "rdcuvdsk.h"
#include "rdcuvnvm.h"
#ifdef RDCU_TEST_TRANSFER
#include "rdcuvfig.h"
#ifdef RDCU_TEST_HOLD
#include "rdcuvexe.h"
#endif
#endif

typedef struct {
    RDCU_HOST *host;
    RDCU_CTL *ctl;
    int clean, busy;    /* busy: a start or the stop is inside the core */
    int dropping;       /* stopped and closed, its release owed */
    unsigned tries;
} STOP_ROW;
#define DROP_WORK_MS 2000UL
#define DROP_TRIES   1000U

static STOP_ROW rows[RDCU_VXD_CONTROLLERS];
static volatile RDHO_BLOCK *offer;
static u32 generation, offer_generation;
static volatile unsigned pending, running, ended, terminal, failed;
static RDCU_STATUS reason;

int rdcu_stop_pending(void)
{
    return pending != 0;
}

int rdcu_stop_running(void)
{
    return running != 0;
}

int rdcu_stop_terminal(void)
{
    return terminal != 0;
}

/* Init_Complete, after the arm and before Running is published. */
int rdcu_stop_open(volatile RDHO_BLOCK *block, u32 block_generation)
{
    if (generation || !block || !block_generation || !rdcv_contain_generation())
        return 0;
    offer = block;
    offer_generation = block_generation;
    generation = rdcv_contain_generation();
    return 1;
}

/* Interrupts are off, before the first hardware access of the row. */
int rdcu_stop_track(RDCU_HOST *host, RDCU_CTL *ctl)
{
    STOP_ROW *row = &rows[host->slot];

    if (pending || terminal || row->host || !generation || !ctl ||
        generation != host->contain_generation || offer != host->offer ||
        offer_generation != host->offer_generation ||
        !rdcu_transfer_pin(offer, offer_generation))
        return 0;
    row->host = host;
    row->ctl = ctl;
    row->busy = 1;
    return 1;
}

void rdcu_stop_started(const RDCU_HOST *host)
{
    rows[host->slot].busy = 0;
}

static int offer_is_ours(void)
{
    return offer->header.state == RDHO_OFFERED &&
           offer->header.generation == offer_generation &&
           offer->result.generation == offer_generation &&
           offer->result.phase == RDHO_RUNNING;
}

static void publish(unsigned safe, RDCU_STATUS status)
{
    offer->result.v86_entry.offset = 0;
    offer->result.v86_entry.segment = 0;
    offer->result.reason = status;
    offer->result.terminal = safe ? RDHO_EXIT_SAFE : RDHO_EXIT_RETAIN;
    offer->result.phase = RDHO_EXIT;
    rdcu_vdisk_close();
}

/* The one failure path. Memory access goes first and is read back by
 * rdcv_pci_bm_off; only that answer makes a row Fenced. */
static void retain(RDCU_STATUS status, int halt)
{
    u32 flags = cpu_save_cli();
    unsigned i;
    int ours;

    if (!generation || terminal) {
        cpu_restore(flags);
        return;
    }
    pending = terminal = 1;
    running = 0;
    cpu_restore(flags);
    ours = offer_is_ours();
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i) {
        RDCU_HOST *host = rows[i].host;

        if (!host || rows[i].clean)
            continue;
        host->gone = host->cancel = RDCU_CANCEL_GONE;
#ifdef RDCU_TEST_HOLD
        /* The controller runs on, as one does that neither the halt nor the fence stops. */
        if (rdcu_test_hold == 8)
            host->fenced = halt = 0;
        else
#endif
        host->fenced = RdcuSvcBusMasterOff(host) == RDCU_OK;
        /* Not beside the controller's own start or stop (rdcuhost.h). It
         * proves nothing here: the fence above does. */
        if (halt && !rows[i].busy)
            (void)RdcuCtlHalt(rows[i].ctl);
        if (ours)
            offer->result.pci[host->row] = host->fenced ? RDHO_FENCED : RDHO_UNFENCED;
        rdcv_log(host->fenced ? "USB controller cut off from memory\n" :
                                "USB controller NOT cut off from memory\n");
    }
    if (rdcu_vnvm)
        rdcu_vnvm->fence();
    rdcu_irq_settle();
    if (ours)
        publish(0, status);
    (void)rdcv_stop();
}

void rdcu_stop_retain(RDCU_STATUS status)
{
    retain(status, 1);
}

/* From the core or a failed start, perhaps with its lock held. The end of
 * the same pump pass acts on it. */
void rdcu_stop_request(RDCU_STATUS why)
{
    u32 flags = cpu_save_cli();

    if (generation && !terminal && !failed) {
        failed = 1;
        reason = why;
        if (!running)
            pending = 1;
        rdcv_kick();
    }
    cpu_restore(flags);
}

void rdcu_stop_poll(void)
{
    if (failed && !running && !terminal)
        rdcu_stop_retain(reason);
}

void rdcu_stop_dropped(const RDCU_HOST *host)
{
    STOP_ROW *row = &rows[host->slot];

    if (row->host == host) {
        row->busy = 0;
        row->clean = 1;
    }
}

/* A controller taken out while Windows runs (record 0034, section 4.5): a dock
 * pulled, or a controller the hot plug added that failed. Present, it loses
 * memory access first; absent, it can start none. It is stopped as gone, so
 * that its devices are reported absent. The row ends clean whatever is kept of
 * it. 1 done, 0 to be asked again, -1 its memory access is not proven ended. */
static int drop(STOP_ROW *row)
{
    RDCU_HOST *host = row->host;
    RDCU_CTL *ctl = row->ctl;
    RDCU_U32 next = 0, began;

    if (!row->dropping) {
        if (RdcuSvcBusMasterOff(host) != RDCU_OK)
            return -1;
        RdcuSvcWaitCancel(host, RDCU_CANCEL_GONE);
        (void)rdcu_sync_cancel(host);
        began = rdcv_ms();
        for (;;) {
            if (RdcuCtlWork(ctl, &next) == RDCU_WORK_IDLE)
                break;
            if (rdcv_ms() - began >= DROP_WORK_MS) {
                /* never entered again, and all of it kept */
                if (!rdcu_exec_detach(host->slot))
                    return 0;
                row->clean = 1;
                rdcv_log("USB controller gone, its memory kept\n");
                return 1;
            }
            (void)rdcu_exec_wait(NULL, 0, 1, NULL);
        }
        host->stop_wait = 1;
        (void)RdcuCtlStop(ctl, RDCU_TRUE);
        rdcu_exec_end_poll(host->slot);
        if (host->irq_mode)
            (void)RdcuCtlDelivery(ctl, RDCU_IRQ_NONE);
        (void)rdcu_irq_disconnect(host);
        RdcuCtlClose(ctl);
        row->dropping = 1;
    }
    if (!rdcu_exec_detach(host->slot))
        return 0;
#ifdef RDCU_POLL_CLASSES
    if (RdcuClAcSetCtl(host, NULL) != RDCUCL_OK && ++row->tries < DROP_TRIES)
        return 0;
    if (row->tries >= DROP_TRIES) {
        row->clean = 1;
        rdcv_log("USB controller gone, its memory kept\n");
        return 1;
    }
#endif
    RdcuCtlRelease(ctl);
    rdcu_sync_reap(host);
    if (!(host->request || host->kept || host->dma_kept) && host->kept_done)
        RdcuCtlDestroy(ctl);
    host->stop_wait = 0;
    row->clean = 1;
    rdcv_log("USB controller gone\n");
    return 1;
}

static int drop_all(STOP_ROW *row)
{
    int result;

    while (!(result = drop(row)))
        (void)rdcu_exec_wait(NULL, 0, 1, NULL);
    return result > 0;
}

/* Work stack, before each pass: one look at each controller's configuration. */
void rdcu_stop_watch(void)
{
    unsigned i;

    /* a stop of the whole, asked or running, has every row */
    if (!generation || terminal || pending || failed)
        return;
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i) {
        STOP_ROW *row = &rows[i];

        if (!row->host || row->clean || row->busy)
            continue;
        /* The core has called it gone by its registers (UHCI, OHCI, EHCI) while its
         * place still answers: it alone is cut off from memory and taken out (record 0064).
         * The disks on the others go on. One whose core keeps its memory and could not
         * prove that bus mastering went off (the xHCI core says no more) has failed. */
        if (row->host->gone == RDCU_CANCEL_GONE)
            row->host->lost = 1;
        else if (row->host->dma_kept && row->host->bme_off && !row->host->lost) {
            RdcuSvcReportFailed(row->host, 0, NULL);
            if (!row->host->lost)
                return;                 /* USB as a whole stops */
        }
        if (row->dropping || row->host->lost || rdcu_host_gone(row->host)) {
            int result;

            row->busy = 1;
            result = drop(row);
            row->busy = 0;
            if (result < 0) {
                /* its memory access could not be ended */
                rdcu_stop_request(RDCU_E_FAILED);
                return;
            }
        }
    }
}

/* A cancelled answer is not a failure here: the release settles or keeps
 * every transfer, and says so. */
static int stop_one(STOP_ROW *row)
{
    RDCU_HOST *host = row->host;
    RDCU_CTL *ctl = row->ctl;
    RDCU_U32 next = 0;
    RDCU_STATUS status;
    int halted;

    if (row->dropping || host->lost || rdcu_host_gone(host))
        return drop_all(row);
    if (host->cancel == RDCU_CANCEL_NONE)
        host->cancel = RDCU_CANCEL_STOPPING;
    status = rdcu_sync_cancel(host);
    if (status != RDCU_OK && status != RDCU_E_CANCELLED)
        return 0;
    while (RdcuCtlWork(ctl, &next) != RDCU_WORK_IDLE) {
        if (rdcu_exec_wait(NULL, 0, 1, &host->gone) == RDCU_WAIT_CANCELLED)
            return 0;
    }
    host->stop_wait = 1;
    halted = RdcuCtlStop(ctl, RDCU_FALSE) == RDCU_TRUE;
    rdcu_exec_end_poll(host->slot);
    /* A controller started polled has no delivery to withdraw, and the xHCI
     * core answers busy once it has stopped (rdcuhost.h). */
    status = RDCU_OK;
    if (host->irq_mode != RDCU_IRQ_NONE)
        status = RdcuCtlDelivery(ctl, RDCU_IRQ_NONE);
    if (status == RDCU_OK)
        status = rdcu_irq_disconnect(host);
    if ((!halted || status != RDCU_OK) && rdcu_host_gone(host)) {
        /* pulled during the stop */
        RdcuCtlClose(ctl);
        row->dropping = 1;
        return drop_all(row);
    }
    if (!halted || status != RDCU_OK) {
        rdcv_log(halted ? "USB stop: the interrupt was not withdrawn\n" :
                          "USB stop: no proof of a halt\n");
        return 0;
    }
    RdcuCtlClose(ctl);
    if (!rdcu_exec_detach(host->slot))
        return 0;
#ifdef RDCU_POLL_CLASSES
    if (RdcuClAcSetCtl(host, NULL) != RDCUCL_OK)
        return 0;
#endif
    RdcuCtlRelease(ctl);
    rdcu_sync_reap(host);
    if (host->request || host->dma_kept || host->kept || !host->kept_done) {
        rdcv_log("USB stop: memory or a transfer was kept\n");
        return 0;
    }
    /* Not safe for DOS: it would take the routing left here for the firmware's. */
    if (rdcu_vpsw_owed(host)) {
        rdcv_log("USB stop: port routing was not restored\n");
        return 0;
    }
    RdcuCtlDestroy(ctl);
    host->stop_wait = 0;
    return 1;
}

/* The worker leaves ordinary work for this once a stop runs. Controllers
 * stop in the reverse of their start order. One that fails does not keep
 * the others from stopping. Nothing runs on this stack afterwards. */
void rdcu_stop_work(void)
{
    unsigned i = RDCU_VXD_CONTROLLERS;

    if (!running || ended)
        return;
#ifdef RDCU_TEST_HOLD
    if (rdcu_test_hold == 1)
        rdcv_log("RDCU TEST HOLD 1\n");
    while (rdcu_test_hold == 1)
        rdcv_sleep(100);
#endif
    if (rdcu_vnvm && !rdcu_vnvm->stop())
        failed = 1;
    while (i--) {
        if (!rows[i].host || rows[i].clean)
            continue;
        rows[i].busy = 1;
        if (stop_one(&rows[i]))
            rows[i].clean = 1;
        else
            failed = 1;
        rows[i].busy = 0;
    }
    ended = 1;
    rdcv_work_end();
}

static int work_ended(void *context)
{
    (void)context;
    return ended != 0;
}

/* Sys_VM_Terminate: interrupts on, no pump on this stack. */
void rdcu_poll_exit(void)
{
    u32 flags = cpu_save_cli();
    unsigned i;
    int result, flushed = 1;
#ifdef RDCU_TEST_HOLD
    u32 began;
#endif

    if (generation && !terminal && !running && !failed && (flags & 0x200)) {
        /* The disks write their caches while the controllers still run. */
        cpu_restore(flags);
        flushed = rdcu_vdisk_flush();   /* 1, 2 or 0 (rdcuvdsk.h) */
        flags = cpu_save_cli();
    }
    if (!generation || terminal || running) {
        cpu_restore(flags);
        (void)rdcv_stop();
        return;
    }
    if (failed) {
        cpu_restore(flags);
        rdcu_stop_retain(reason);
        return;
    }
    pending = running = 1;
    /* Ends a wait of ordinary work. A start goes on to its end, within the
     * same limit, so that leaving Windows early does not fail it. */
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i)
        if (rows[i].host && !rows[i].busy && rows[i].host->cancel == RDCU_CANCEL_NONE)
            rows[i].host->cancel = RDCU_CANCEL_STOPPING;
    cpu_restore(flags);
    rdcu_exec_wake(0);
    if (!(flags & 0x200) || rdcv_sync_begin() != RDCV_OK) {
        rdcu_stop_retain(RDCU_E_REFUSED);
        return;
    }
#ifdef RDCU_TEST_HOLD
    began = rdcv_ms();
#endif
    result = rdcv_pump_until(work_ended, NULL, NULL, rdcu_clock_span(RDCU_STOP_MS));
    if (result != 1) {
#ifdef RDCU_TEST_HOLD
        if (rdcu_test_hold == 1)
            rdcu_hold_figure("RDCU TEST HOLD 1 gave up after ms", rdcv_ms() - began);
#endif
        rdcv_log("USB stop ran out of time\n");
        rdcu_stop_retain(RDCU_E_FAILED);
        return;
    }
    /* a disk pulled just before, or with its dock, could not write its cache: no fault
       of the stop's (2), and DOS is told of its loss by the marks (record 0002, section
       4.55). Only what was missed on disks that are gone is so: another disk's failed
       flush, or what DOS still held, is not (record 0034, section 4.5) */
    if (rdcv_stop() != RDCV_OK || failed || !flushed || !offer_is_ours()) {
        rdcu_stop_retain(RDCU_E_FAILED);
        return;
    }
    for (i = 0; i < RDCU_VXD_CONTROLLERS; ++i)
        if (rows[i].host && !rdcu_irq_proved(rows[i].host)) {
            rdcu_stop_retain(RDCU_E_FAILED);
            return;
        }
    /* A row whose start had not begun is as DOS left it, stopped. */
    for (i = 0; i < offer->header.pci_count; ++i)
        if (rdcu_offered.pci[i].disposition == RDHO_RELEASED ||
            rdcu_offered.pci[i].disposition == RDHO_CANDIDATE)
            offer->result.pci[i] = RDHO_CLEAN | RDHO_IRQ_PROVED;
    running = 0;
    terminal = 1;
    publish(1, RDCU_OK);
#ifdef RDCU_TEST_TRANSFER
    rdcu_exec_figures();
#endif
    rdcv_log("USB stopped\n");
    rdcu_transfer_finish(offer, offer_generation);
}

/* System_Exit without the ordered stop: a fatal exit. Interrupts may be off
 * and no controller code runs. */
void rdcu_stop_fatal(void)
{
    retain(RDCU_E_FAILED, 0);
}
