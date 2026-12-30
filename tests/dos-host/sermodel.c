/* sermodel.c - the DOS serial glue and the pinned serial engine over the
   actual class binding and adapter, with a model below rdcuhost.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcusrg.h"
#include "rdcuirq.h"
#include "rdcuhcc.h"
#include "rdcuclac.h"
#include "rdcuclcb.h"
#include "rdcusrpt.h"
#include "serlayout.h"
/* Use the DOS API statuses after the core headers. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapic.h"

extern const RDCUCL_CLASS RdcuSrClass;
u32 OsGetConfig(const char *name, u32 fallback);
void __cdecl rdcu_switch(u32 *save, u32 sp);

#define EP_OUT 0x02
#define EP_IN  0x81
#define EP_INT 0x83
#define MAX_PENDING 4

struct RdcuPipe {
    unsigned addr, count, cancel;
    RDCU_XFER *queued[MAX_PENDING];
};
struct RdcuDev {
    const u8 *serial, *config;
    unsigned config_len, serial_read;
    u16 vendor, product, release;
    const u8 *alt_in, *alt_out;
    unsigned alt_selected, alt_opens;
    RDCU_DEV *parent;
    u32 port, route;
    struct RdcuPipe ep0, bulk_in, bulk_out, notify, other_in, other_out;
};

static struct RdcuHost host, other_host;
static struct RdcuDev devs[3];
static struct rdcu_ser_area area;
#if RDCU_API_V09
/* The pinned engine still takes the base table. This producer exercises the
   append-only callback contract until the engine implements it. */
static struct rdcu_ser_model_callbacks model_rx;
static u8 rx_slots[RDCU_SER_PORTS][RDCU_SER_RX];
static RDCUSR_PORT *span_port;
static UC_XFER *span_transfer;
static unsigned long occurrence, expected_id, expected_offset, expected_length;
static unsigned short span_status;
static unsigned span_calls, expecting_span, associated_pending;
static const char *publish_data;
static unsigned publish_port, publish_status, publications;

static unsigned long attributed_data(void *ctx, unsigned long run,
                                     const unsigned char *data, unsigned long len);
static void attributed_state(void *ctx, unsigned long run, unsigned short state);

volatile u8 *rdcu_ser_model_status(u16 segment)
{
    return segment == 0x3300 ? rx_slots[0] : NULL;
}
#endif
static struct rdcu_req slot;
static struct rdcu_ser_rq rq;
static u32 now, waited, checks, failures, allocs, copies, cancels, log_lines;
static u32 worker_sp, deferred_sp, deferred_stack[4096];
static int copy_port, check_copy, suspend_copy, finish_copy, in_deferred;
static u16 copy_count;
static unsigned save_close, save_detach;
static struct RdcuPipe *control, *drain, *deferred_pipe;
static char last_log[256];
static RDCUCL_DEV *storage;
static unsigned work_copies[2], deferred_copies[2], parked_completions;
static void tick(void);
#if RDCU_API_V09
static unsigned long rate_on_park;
static unsigned watch_first_rx;
static void request_tx_purge(struct rdcu_ser_block *b);
static unsigned serial_rate(unsigned long index, unsigned long rate, unsigned long *answer);
#endif
static u8 requests[32][8], payloads[32][7], coding[7];
static unsigned request_lengths[32];
static unsigned nreq, submits, settings_kicks;
static int refuse_in;
static int publish_on_park, timeout_line, held_reset, param_open;
#if RDCU_API_V09
static int retake_on_park, defer_old_in_cancel;
static RDCUSR_PORT *rx_purge_on_park;
#endif
static unsigned line_timeouts;
static u32 line_started, line_elapsed;
static long open_status;
unsigned rdcu_ser_model_gates(unsigned i);
#if RDCU_API_V09
void rdcu_ser_model_xoff(unsigned i);
#endif

long rdcu_ser_model_open(RDCUSR_PORT *port, const UCIF_CALLBACKS *cb)
{
    UCIF_CALLBACKS invalid = *cb;
#if RDCU_API_V09
#ifdef UCIF_CALLBACKS_BASE_SIZE
    if (area.rx_status_seg && cb->Size == sizeof(UCIF_CALLBACKS)) {
        model_rx.base = *cb;
        model_rx.associated = cb->RxAssociatedState;
        model_rx.span = cb->RxDataSpan;
#else
    if (area.rx_status_seg && cb->Size == sizeof(model_rx)) {
        model_rx = *(const struct rdcu_ser_model_callbacks *)cb;
#endif
        span_port = port;
        occurrence = span_status = associated_pending = 0;
        span_transfer = NULL;
        invalid.Size = sizeof(UCIF_CALLBACKS);
        invalid.RxData = attributed_data;
        invalid.SerialState = attributed_state;
        cb = &invalid;
    } else {
        span_port = NULL;
    }
#endif
    if (param_open) {
        invalid.Size = 0;
        cb = &invalid;
    }
    open_status = RdcuSrOpen(port, cb);
    return open_status;
}

void rdcu_ser_settings_kick(unsigned flags)
{
    settings_kicks |= flags;
}
static int watch_open, hold_line, take_on_park, stall_line, refuse_out;
static unsigned out_resets, pipe_opens, refuse_reset;
static int long_settings_park, fail_bridge_init;
static int lose_on_reset;
static void absent_during_reset(RDCU_DEV *d);
static u32 detach_ticket;
static RDCUSR_PORT *sleep_on_pull;
static void take_request(unsigned port);
volatile u32 rdcu_work_wake;
u32 rdcu_opts, rdcu_own;
struct rdcu_irq_state rdcu_irq;

static const u8 config[] = {
    9, 2, 67, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 2, 2, 1, 0,
    5, 0x24, 0, 0x10, 1,
    5, 0x24, 1, 0, 1,
    4, 0x24, 2, 6,
    5, 0x24, 6, 0, 1,
    7, 5, EP_INT, 3, 16, 0, 8,
    9, 4, 1, 0, 2, 0x0A, 0, 0, 0,
    7, 5, EP_IN, 2, 64, 0, 0,
    7, 5, EP_OUT, 2, 64, 0, 0
};
static const u8 storage_iface[] = {
    9, 4, 1, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x84, 2, 64, 0, 0,
    7, 5, 0x05, 2, 64, 0, 0
};
static const u8 serials[][6] = {
    { 6, 3, 'A', 0, '1', 0 }, { 6, 3, 'A', 0, '1', 1 }, { 6, 3, 'C', 0, '1', 0 }
};
static u8 reattached_serials[2][6];
static const u8 device[] = {
    18, 1, 0, 2, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0, 1, 0, 0, 0, 1
};

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
        /* Out of a pipe the line would be lost if what runs after a broken
           invariant crashes: an altered copy is held by the check it fails. */
        fflush(stdout);
    }
}

static void complete(struct RdcuPipe *pipe, const void *bytes, unsigned n, RDCU_STATUS status)
{
    RDCU_XFER *x;
    unsigned i;
    int prior = in_deferred;
    if (!pipe->count) {
        check(0, "completion has a queued transfer");
        return;
    }
#if RDCU_API_V09
    /* The pinned class retires Held when it consumes or purges the span.
       A later completion may reuse that transfer for unrelated bytes. */
    if (status == RDCU_OK && pipe == &devs[2].bulk_in && span_port && span_transfer && !span_transfer->Held)
        span_transfer = NULL;
#endif
    x = pipe->queued[0];
    --pipe->count;
    for (i = 0; i < pipe->count; i++) pipe->queued[i] = pipe->queued[i + 1];
    if (bytes && n && n <= x->Length) memcpy(x->Buffer, bytes, n);
    x->Actual = n;
    x->Status = status;
    in_deferred = 1;
    x->Complete(x);
    in_deferred = prior;
}

/* A controller ends a bulk IN transfer at its request's length. The pinned
   class asks for one endpoint packet a request on CDC ACM and, on this host,
   on every bridge but the FTDI (its record 0013, section 21), so bytes longer
   than a request arrive as one completion a request, as on the bus. */
static void complete_rx(struct RdcuPipe *pipe, const u8 *bytes, unsigned n)
{
    while (n) {
        unsigned k;
        if (!pipe->count) {
            check(0, "a receive request is queued for the next packet");
            return;
        }
        k = pipe->queued[0]->Length < n ? (unsigned)pipe->queued[0]->Length : n;
        complete(pipe, bytes, k, RDCU_OK);
        bytes += k;
        n -= k;
    }
}

/* The real DOS wait reaches this scheduler boundary with no lock held. */
u32 rdcu_ms(void) { return now; }
int rdcu_on_work_stack(void) { return !in_deferred; }
int rdcu_budget_spent(void) { return 1; }
void rdcu_inline_poll(void) {}
/* Scenarios jump the clock to exercise wrap and long idle intervals. */
static void time_guard(void)
{
    if (waited > 75000) {
        puts("FAIL wait cannot complete");
        exit(1);
    }
}
void rdcu_udelay(u32 us)
{
    u32 ms = (us + 999) / 1000;
    now += ms;
    waited += ms;
    time_guard();
}
void rdcu_park(u32 end, void *ev)
{
    (void)ev;
    check(!rdcu_lock_depth && !in_deferred, "park is on work with no lock");
    /* Bridge control completions arrive before the next modem poll. */
    if (control == &devs[2].ep0 && devs[2].vendor && end - now > 1)
        end = now + 1;
    waited += end - now;
    now = end;
#if RDCU_API_V09
    if (rx_purge_on_park) {
        RDCUSR_PORT *p = rx_purge_on_park;
        struct rdcu_ser_block *b = &area.ports[1];
        const u8 incoming = 0x61;
        u16 before = b->rx_wr;

        rx_purge_on_park = NULL;
        b->rx_rd = before;
        b->purge_rx++;
        b->seq++;
        in_deferred = 1;
        check(!p->Cb.RxData(p->Cb.Context, RDCUSR_RUN_DEFERRED, &incoming, 1) &&
              b->rx_wr == before,
              "callback resumed before RX purge snapshot publishes no bytes");
        in_deferred = 0;
    }
    if (retake_on_park) {
        struct rdcu_ser_block *b = &area.ports[1];

        retake_on_park = 0;
        b->fe = RDCU_SER_OPEN | RDCU_SER_OWNED;
        b->reset++;
        b->seq++;
        b->purge_tx++;
        b->purge_rx++;
        b->tx_purge_end = ++b->tx_wr;
        ++b->tx_wr;
    }
#endif
    if (finish_copy) {
        /* Used only by the cross-context core stress case. */
        finish_copy = 0;
        rdcu_switch(&worker_sp, deferred_sp);
    } else {
        if (control) {
            struct RdcuPipe *p = control;
            if (take_on_park) {
                if (take_on_park == 2) {
                    check(rdcu_ser_take(1) == 0 && slot.state == RDCU_RQ_DONE &&
                          rq.status == 0xFFFF, "timer refuses the request while class service is parked");
                    slot.state = RDCU_RQ_FREE;
                }
                take_on_park = 0;
                take_request(1);
            }
            if (timeout_line && p == &devs[1].ep0 && p->queued[0]->Setup[1] == 0x20) {
                tick();
                check(!devs[1].bulk_in.count, "initial timeout keeps bulk IN held during the wait");
                return;
            }
            if (publish_on_park) {
                area.ports[0].seq++;
                area.ports[1].seq++;
            }
            if (watch_open) {
                unsigned req = p->queued[0]->Setup[1];
                if (req == 0x20 && hold_line) {
                    hold_line = 0;
                    tick();
                    if (watch_open == 1)
                        check(!devs[1].bulk_in.count, "first RX waits through a deferred tick with line coding pending");
                    check(!devs[1].bulk_out.count && area.ports[1].tx_rd != area.ports[1].tx_wr,
                          watch_open == 1 ? "first TX waits through a deferred tick with line coding pending" :
                              "open port TX waits through a deferred tick with new line coding pending");
                    return;
                }
                if (req == 0x22) {
                    tick();
                    check(!devs[1].bulk_out.count && area.ports[1].tx_rd != area.ports[1].tx_wr,
                          watch_open == 1 ? "first TX waits through a deferred tick with modem control pending" :
                              "open port TX waits through a deferred tick with new modem control pending");
                    watch_open = 0;
                }
            }
            if (long_settings_park) {
                long_settings_park = 0;
                now += 6000;
                tick();
                check(!(area.ports[1].tx_busy & RDCU_SER_TX_HALTED),
                      "parked settings do not time out TX");
            }
#if RDCU_API_V09
            if (rate_on_park && p->queued[0]->Setup[1] == 0x20) {
                unsigned long rate = rate_on_park, answer;
                rate_on_park = 0;
                check(serial_rate(1, rate, &answer) == RDCU_E_OK && answer == rate,
                      "RATE accepts the newer target while settings are parked");
            }
#endif
            control = NULL;
            if (stall_line && p->queued[0]->Setup[1] == 0x20) {
                stall_line = 0;
                complete(p, NULL, 0, RDCU_E_STALL);
            } else if (p == &devs[2].ep0 && devs[2].vendor == 0x10C4 &&
                       p->queued[0]->Setup[0] == 0xC0 && p->queued[0]->Setup[1] == 0xFF) {
                static const u8 cp2105_part = 5;
                complete(p, &cp2105_part, 1, RDCU_OK);
            } else if (fail_bridge_init && p == &devs[2].ep0) {
                complete(p, NULL, 0, RDCU_E_STALL);
            } else if (p == &devs[2].ep0 && devs[2].vendor == 0x1A86 &&
                       p->queued[0]->Setup[0] == 0xC0 && p->queued[0]->Setup[1] == 0x5F) {
                static const u8 ch340_version[] = { 0x30, 0 };
                complete(p, ch340_version, sizeof(ch340_version), RDCU_OK);
            } else {
                complete(p, NULL, p->queued[0]->Length, RDCU_OK);
            }
            parked_completions++;
        } else if (drain) {
            while (drain->count) {
                complete(drain, NULL, 0, RDCU_E_CANCELLED);
                parked_completions++;
            }
            drain = NULL;
        }
        tick();
    }
    time_guard();
}

void __cdecl rdcu_ctx_body(void *ctx) { (void)ctx; abort(); }
void __cdecl rdcu_work_body(void) { abort(); }
static void __cdecl deferred_body(void)
{
    u8 byte = 19;
    in_deferred = 1;
    complete(deferred_pipe, &byte, 1, RDCU_OK);
    RdcuClCbTick();
    in_deferred = 0;
    rdcu_switch(&deferred_sp, worker_sp);
    abort();
}
static void defer_copy(void)
{
    u32 *sp = deferred_stack + sizeof(deferred_stack) / sizeof(*sp);
    *--sp = (u32)deferred_body;
    *--sp = 0;  /* EBP */
    *--sp = 0;  /* EBX */
    *--sp = 0;  /* ESI */
    *--sp = 0;  /* EDI */
    *--sp = 2;  /* EFLAGS */
    rdcu_switch(&worker_sp, (u32)sp);
}

void rdcu_ser_copy(unsigned tx)
{
    struct rdcu_ser_block *b = &area.ports[copy_port];
    copies++;
    if (in_deferred) deferred_copies[tx]++;
    else work_copies[tx]++;
    if (check_copy) {
        check((tx ? b->tx_rd : b->rx_wr) == copy_count,
              tx ? "TX read count follows bytes" : "RX write count follows bytes");
        check_copy = 0;
    }
    if (tx && sleep_on_pull) {
        UcPortSuspend(sleep_on_pull);
        sleep_on_pull = NULL;
    }
    if (suspend_copy) {
        suspend_copy = 0;
        finish_copy = 1;
        in_deferred = 0;
        rdcu_switch(&deferred_sp, worker_sp);
        in_deferred = 1;
    }
}

void rdcu_log(const char *s)
{
    if (strncmp(s, "dos: serial: ", 13) == 0) {
        log_lines++;
        strcpy(last_log, s);
    }
}
void rdcu_logu(u32 n) { (void)n; }
void rdcu_logx(u32 n) { (void)n; }
u32 rdcu_irq_built(const struct rdcu_irq_state *s) { (void)s; return 0; }
u32 rdcu_hc_leave(u32 opts) { (void)opts; return 0; }
u32 rdcu_hc_left(u32 leave, u32 type) { (void)leave; (void)type; return 0; }
void *plat_mmio(u32 phys, u32 len) { (void)len; return (void *)phys; }

void *RdcuSvcMemAlloc(RDCU_SIZE n)
{
    void *p = rdcu_heap_alloc(n);
    if (p) allocs++;
    return p;
}
void RdcuSvcMemFree(void *p) { if (p) { allocs--; rdcu_heap_free(p); } }
void *RdcuSvcDmaAlloc(RDCU_HOST *h, RDCU_SIZE n, RDCU_SIZE align, RDCU_SIZE boundary,
                      RDCU_DEVADDR *addr)
{
    u8 *p;
    u32 a = boundary > align ? boundary : align;
    (void)h;
    /* The fake controller's DMA buffers should not consume the DOS heap. */
    p = calloc(1, n + a + sizeof(void *));
    if (p) {
        void **aligned = (void **)(((u32)p + sizeof(void *) + a - 1) & ~(a - 1));
        aligned[-1] = p;
        allocs++;
        *addr = (u32)aligned;
        return aligned;
    }
    return NULL;
}
void RdcuSvcDmaFree(RDCU_HOST *h, void *p, RDCU_SIZE n)
{
    (void)h; (void)n;
    if (p) {
        allocs--;
        free(((void **)p)[-1]);
    }
}
RDCU_TOKEN RdcuSvcCtlLock(RDCU_HOST *h) { (void)h; return rdcu_lock_depth++; }
void RdcuSvcCtlUnlock(RDCU_HOST *h, RDCU_TOKEN t) { (void)h; rdcu_lock_depth = t; }
RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 value)
{ u32 old = *p; *p = value; return old; }

RDCU_U32 RdcuSvcClockMs(void) { return rdcu_ms(); }
void RdcuSvcStall(RDCU_U32 us) { rdcu_udelay(us); }
void RdcuSvcWakeWork(RDCU_HOST *h) { (void)h; rdcu_work_wake = 1; }
RDCU_U32 RdcuSvcWaitCancelled(RDCU_HOST *h) { return h->cancel; }
RDCU_U32 RdcuSvcSleep(RDCU_HOST *h, RDCU_U32 ms)
{
    return rdcu_wait_until(now + ms + 1, NULL, &h->cancel) == 2 ?
        RDCU_WAIT_CANCELLED : RDCU_WAIT_ELAPSED;
}
void RdcuSvcEventInit(RDCU_HOST *h, RDCU_EVENT *ev, RDCU_U32 kind)
{ (void)h; (void)kind; *(u32 *)ev = 0; }
void RdcuSvcEventSet(RDCU_HOST *h, RDCU_EVENT *ev) { (void)h; *(u32 *)ev = 1; }
void RdcuSvcEventReset(RDCU_HOST *h, RDCU_EVENT *ev) { (void)h; *(u32 *)ev = 0; }
RDCU_U32 RdcuSvcEventWait(RDCU_HOST *h, RDCU_EVENT *ev, RDCU_U32 ms)
{
    int r = rdcu_wait_until(now + ms, ev, &h->cancel);
    return r == 1 ? RDCU_WAIT_SIGNALLED : r == 2 ? RDCU_WAIT_CANCELLED : RDCU_WAIT_TIMED_OUT;
}
RDCU_BOOL RdcuSvcLogLine(const char *s) { rdcu_log(s); return RDCU_TRUE; }
void RdcuSvcXferKept(RDCU_HOST *h, RDCU_XFER *x) { (void)h; (void)x; abort(); }
RDCU_STATUS RdcuSvcDevResetRestore(RDCU_HOST *h, RDCU_DEV *d)
{ (void)h; (void)d; return RDCU_E_NOT_SUPPLIED; }

RDCU_STATUS RdcuDevInfo(RDCU_DEV *d, RDCU_DEV_INFO *info)
{
    memset(info, 0, sizeof(*info));
    memcpy(info->Device, device, sizeof(device));
    if (d->vendor) {
        info->Device[8] = (u8)d->vendor;
        info->Device[9] = (u8)(d->vendor >> 8);
        info->Device[10] = (u8)d->product;
        info->Device[11] = (u8)(d->product >> 8);
        info->Device[12] = (u8)d->release;
        info->Device[13] = (u8)(d->release >> 8);
    }
    info->Device[16] = d->serial ? 1 : 0;
    info->Serial = d->serial;
    info->SerialLength = d->serial_read ? d->serial_read : d->serial ? d->serial[0] : 0;
    info->Config = d->config ? d->config : config;
    info->ConfigLength = d->config ? d->config_len : sizeof(config);
    info->Parent = d->parent;
    info->Port = d->port;
    info->Route = d->route;
    info->Speed = RDCU_SPEED_FULL;
    info->MaxTransfer = info->MaxControl = 65536;
    info->QueueOk = RDCU_TRUE;
    return RDCU_OK;
}
RDCU_PIPE *RdcuDevPipe0(RDCU_DEV *d) { return &d->ep0; }
RDCU_STATUS RdcuPipeOpen(RDCU_DEV *d, const RDCU_U8 *ep, RDCU_PIPE **p)
{
    if (d->alt_in && (ep[2] == EP_IN || ep[2] == EP_OUT)) {
        const u8 *original = ep[2] == EP_IN ? d->alt_in : d->alt_out;
        if (!d->alt_selected || ep != original) return RDCU_E_PARAM;
        d->alt_opens |= ep[2] == EP_IN ? 1u : 2u;
    }
    switch (ep[2]) {
    case 0x86:
    case EP_IN:  *p = &d->bulk_in; break;
    case 0x07:
    case EP_OUT: *p = &d->bulk_out; break;
    case 0x84:   *p = &d->other_in; break;
    case 0x05:   *p = &d->other_out; break;
    case EP_INT: *p = &d->notify; break;
    default: return RDCU_E_PARAM;
    }
    pipe_opens++;
    (*p)->addr = ep[2];
    return RDCU_OK;
}
RDCU_STATUS RdcuXferSubmit(RDCU_PIPE *p, RDCU_XFER *x)
{
    submits++;
#if RDCU_API_V09
    if (watch_first_rx == 1 && p == &devs[1].bulk_in) {
        watch_first_rx = 2;
        check(nreq && coding[0] == 0 && coding[1] == 0xC2 && coding[2] == 1 &&
              !devs[1].ep0.count,
              "first CDC bulk IN starts after the 115200 line request completes");
    }
#endif
    if (refuse_in && (p->addr & 0x80)) return RDCU_E_REFUSED;
    if (refuse_out && p->addr == EP_OUT) {
        refuse_out = 0;
        return RDCU_E_REFUSED;
    }
    if (p->count == MAX_PENDING) return RDCU_E_NOMEM;
    p->queued[p->count++] = x;
    if (!p->addr) {
        if (nreq < 32) {
            memcpy(requests[nreq], x->Setup, 8);
            request_lengths[nreq] = x->Length;
            if (!(x->Setup[0] & 0x80) && x->Length && x->Length <= sizeof(payloads[0]))
                memcpy(payloads[nreq], x->Buffer, x->Length);
            nreq++;
        }
        if (x->Setup[1] == 0x20 && x->Length == sizeof(coding)) {
            if (timeout_line && p == &devs[1].ep0) line_started = now;
            memcpy(coding, x->Buffer, sizeof(coding));
        }
        control = p;
    }
    return RDCU_OK;
}
RDCU_U32 RdcuXferCancelRequest(RDCU_PIPE *p)
{
    cancels++;
    p->cancel = p->count;
    return p->count;
}
RDCU_STATUS RdcuXferCancel(RDCU_PIPE *p)
{
    if (timeout_line && p == control && p == &devs[1].ep0 && p->count) {
        timeout_line = 0;
        line_timeouts++;
        line_elapsed = now - line_started;
        control = NULL;
        complete(p, NULL, 0, RDCU_E_CANCELLED);
        return RDCU_E_CANCELLED;
    }
    p->cancel = 0;
    if (p->count) {
        drain = p;
        rdcu_wait_until(now + 1, NULL, NULL);
    }
    return RDCU_OK;
}
RDCU_STATUS RdcuPipeClose(RDCU_PIPE *p) { return RdcuXferCancel(p); }
/* no serial device has bulk streams */
RDCU_STATUS RdcuPipeStreamsQuery(RDCU_PIPE *p, RDCU_U32 *count, RDCU_U32 *answer)
{ (void)p; (void)count; (void)answer; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeStreamsOpen(RDCU_PIPE *p, RDCU_U32 count, RDCU_U32 declaration,
                                RDCU_PIPE **streams, RDCU_U32 *answer)
{ (void)p; (void)count; (void)declaration; (void)streams; (void)answer; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeStreamsClose(RDCU_PIPE *p) { (void)p; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeReset(RDCU_PIPE *p)
{
    if (p->addr == EP_OUT) {
        out_resets++;
        if (refuse_reset) {
            refuse_reset--;
            return RDCU_E_STALL;
        }
    }
    return RDCU_OK;
}
RDCU_STATUS RdcuDevSelectAlt(RDCU_DEV *d, RDCU_U32 ifn, RDCU_U32 alt)
{
    if (ifn != 1 || alt != (d->alt_in ? 1u : 0u)) return RDCU_E_PARAM;
    d->alt_selected = 1;
    return RDCU_OK;
}
RDCU_STATUS RdcuCtlFrame(RDCU_CTL *c, RDCU_FRAME *f)
{ (void)c; (void)f; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuPipeIsoInfo(RDCU_PIPE *p, RDCU_ISO_INFO *i)
{ (void)p; (void)i; return RDCU_E_NOT_SUPPLIED; }
RDCU_STATUS RdcuDevReset(RDCU_DEV *d, RDCU_U32 k)
{
    if (held_reset && k == RDCU_RESET_PORT) {
        RDCU_STATUS status;
        RdcuClAcResetBegin(d);
        RdcuXferCancel(&d->bulk_in);
        RdcuXferCancel(&d->bulk_out);
        RdcuXferCancel(&d->notify);
        status = RdcuClAcResetRestore(d);
        RdcuClAcResetEnd(d, status);
        return status;
    }
    if (!lose_on_reset || k != RDCU_RESET_CYCLE) return RDCU_E_NOT_SUPPLIED;
    /* The core closes the pipes before reporting absence from a cycle. */
    RdcuXferCancel(&d->bulk_in);
    RdcuXferCancel(&d->bulk_out);
    RdcuXferCancel(&d->notify);
    absent_during_reset(d);
    return RDCU_OK;
}
RDCU_U32 RdcuDevControl(RDCU_DEV *d, const RDCU_U8 *s, RDCU_U32 n, RDCU_U32 p, RDCU_U32 *b)
{ (void)d; (void)s; (void)n; (void)p; (void)b; return RDCU_CTL_NOT_SENT; }
RDCU_U32 RdcuDevControlData(RDCU_DEV *d, void *b, RDCU_U32 n)
{ (void)d; (void)b; (void)n; return 0; }

static int plug(unsigned i)
{
    unsigned taken = 0, uncertain = 0;
    RDCU_STATUS status;
#if RDCU_API_V09
    rdcu_ser_present(&host, &devs[i], 0);
#endif
    status = RdcuClCbPresentReport(&host, &devs[i], &taken, &uncertain);
#if RDCU_API_V09
    if (status == RDCU_OK && !uncertain) rdcu_ser_present(&host, &devs[i], 1);
#endif
    return status == RDCU_OK && taken == 1 && !uncertain;
}

static void unplug(unsigned i)
{
    u32 ticket = RdcuClCbAbsent(&host, &devs[i]);
    RdcuClCbService();
    check(RdcuClCbAbsentDone(&host, ticket), "class detach completed");
}

static RDCUSR_PORT *port_of(unsigned i)
{
    RDCUCL_HOST *h = NULL;
    while ((h = RdcuClChNext(&RdcuSrClass, h)) != NULL) {
        RDCUSR_PORT_INFO p;
        if (RdcuClChDev(h) == &devs[i] && RdcuSrPortInfo(RdcuClChInst(h), 0, &p) == RDCUCL_OK)
            return p.Port;
    }
    return NULL;
}

static void decline(unsigned i, const char *what)
{
    unsigned taken, uncertain, opens = pipe_opens, lines = log_lines;
    RDCU_STATUS status = RdcuClCbPresentReport(&host, &devs[i], &taken, &uncertain);

    /* The DOS host uses this same report to publish generic USB eligibility. */
    check(status == RDCU_OK && !taken && !uncertain && !port_of(i), what);
    check(pipe_opens == opens, "declining serial never opens a pipe");
    check(log_lines == lines + 1, "declining serial logs the function once");
}

static void cancel_poll(struct RdcuPipe *p)
{
    while (p->cancel && p->count) {
        p->cancel--;
        complete(p, NULL, 0, RDCU_E_CANCELLED);
    }
    p->cancel = 0;
}

static void tick(void)
{
    unsigned i;
    int prior = in_deferred;
    in_deferred = 1;
    for (i = 0; i < 3; i++) {
#if RDCU_API_V09
        if (!(defer_old_in_cancel && i == 1))
#endif
            cancel_poll(&devs[i].bulk_in);
        cancel_poll(&devs[i].bulk_out);
        cancel_poll(&devs[i].notify);
        cancel_poll(&devs[i].other_in);
        cancel_poll(&devs[i].other_out);
    }
    ++now;
    RdcuClCbTick();
    in_deferred = prior;
}

static void pass(void)
{
    tick();
    RdcuClCbService();
}

static void take_request(unsigned port)
{
    rq.op = RDCU_SER_PASS;
    rq.status = 0xFFFF;
    rq.port = (u8)port;
    rq.area = (u32)&area;
    slot.lin = (u32)&rq;
    slot.state = RDCU_RQ_NEW;
    check(rdcu_ser_take(0) && slot.state == RDCU_RQ_TAKEN, "timer takes the serial request");
}

static void finish_request(void)
{
    pass();
    check(slot.state == RDCU_RQ_DONE && rq.status == 0, "worker answers the serial request");
    slot.state = RDCU_RQ_FREE;
}

static void one_pass(unsigned port)
{
    take_request(port);
    finish_request();
}

static void note(unsigned state)
{
    u8 packet[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0, 0 };
    packet[8] = (u8)state;
    complete(&devs[1].notify, packet, sizeof(packet), RDCU_OK);
    tick();
    RdcuClCbService();
}

static void init_area(void)
{
    unsigned i;
    area.nports = RDCU_SER_PORTS;
    area.bytes = sizeof(area);
    area.rx_size = RDCU_SER_RX;
    area.tx_size = RDCU_SER_TX;
    memcpy(area.magic, "RSER", 4);
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        struct rdcu_ser_block *b = &area.ports[i];
        b->com = (u8)(i + 1);
        b->baud = 9600;
        b->data = 8;
        b->rx_off = (u16)(offsetof(struct rdcu_ser_area, rings) +
                          i * (RDCU_SER_RX + RDCU_SER_TX));
        b->tx_off = b->rx_off + RDCU_SER_RX;
    }
}

#if RDCU_API_V09
u32 rdcu_ser_bdf(const RDCU_HOST *h)
{
    return h->bdf;
}

u16 rdcu_ser_tree_id(const RDCU_HOST *h, const RDCU_DEV *d)
{
    return h == &host && d == &devs[1] ? 42 : 0;
}

static enum rdcu_api_address_class conventional(void *ctx, unsigned long first, unsigned long end)
{
    (void)ctx;
    return end <= 0xA0000 && !(first < 0x22000 && end > 0x20000) ?
           RDCU_API_ADDRESS_CONVENTIONAL : RDCU_API_ADDRESS_EXCLUDED;
}

static const struct rdcu_api_memory serial_memory = { 0x10000100, conventional, NULL, 0 };

static unsigned serial_rate(unsigned long index, unsigned long rate, unsigned long *answer)
{
    struct rdcu_apireq r = { 0 };

    r.fn = RDCU_FN_SER_RATE;
    r.arg0 = index;
    r.arg1 = rate;
    r.status = rdcu_api_call_at(&r, NULL, &serial_memory);
    *answer = r.retlen;
    return r.status;
}

typedef char serial_api_version[(RDCU_API_VERSION >= RDCU_API_VERSION_12) ? 1 : -1];
typedef char serial_xfer_size[(sizeof(struct rdcu_serxfer) == 96) ? 1 : -1];
typedef char serial_xfer_offsets[
    offsetof(struct rdcu_serxfer, tx_off) == 24 &&
    offsetof(struct rdcu_serxfer, rx_room) == 34 &&
    offsetof(struct rdcu_serxfer, flags) == 40 &&
    offsetof(struct rdcu_serxfer, out_token) == 52 &&
    offsetof(struct rdcu_serxfer, lifecycle) == 58 &&
    offsetof(struct rdcu_serxfer, settings_published) == 84 &&
    offsetof(struct rdcu_serxfer, tail_rsv) == 92 ? 1 : -1];

static void serial_rows(struct rdcu_ser_area *view, int present)
{
    struct rdcu_apireq r = { 0 };
    u8 rows[68], want[68];
    unsigned i;

    r.fn = RDCU_FN_SER_PORTS;
    r.buf = 0x10000200;
    r.buflen = sizeof(rows);
    memset(rows, 0xA5, sizeof(rows));
    memset(want, 0xA5, sizeof(want));
    for (i = 0; i < 2; i++) {
        const struct rdcu_ser_block *b = &view->ports[i];
        unsigned off = ((u32)view & 15) + 16 + i * 64;
        u8 *row = want + i * 32;

        memset(row, 0, 32);
        row[0] = (u8)i;
        row[1] = (u8)(8 + i);
        row[12] = 0x80;
        row[13] = 0x25;
        row[16] = (u8)((u32)view >> 4);
        row[17] = (u8)((u32)view >> 12);
        row[18] = (u8)off;
        if (present) {
            row[2] = 3;
            row[3] = 1;
            row[4] = b->present && i ? 42 : 0;
            row[6] = 0x34;
            row[7] = 0x12;
            row[8] = 0x78;
            row[9] = 0x56;
            memcpy(row + 20, "CDC ACM", 7);
        }
    }
    view->ports[0].com = 8;
    view->ports[1].com = 9;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_OK &&
          r.retlen == 64 && !memcmp(rows, want, sizeof(rows)), "PORTS returns two whole wire rows and preserves the guard");
    view->ports[0].com = 5;
    view->ports[1].com = 6;
    want[1] = 5;
    want[33] = 6;
    r.buflen = 64;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_OK &&
          r.retlen == 64 && !memcmp(rows, want, sizeof(rows)), "PORTS returns COM5 and COM6 in an exact-sized span");
    memset(rows, 0xA5, sizeof(rows));
    memset(want, 0xA5, sizeof(want));
    r.buflen--;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_SMALL &&
          r.retlen == 64 && !memcmp(rows, want, sizeof(rows)), "PORTS SMALL names the size and writes no bytes");
    r.buf = 0;
    check(rdcu_api_call_at(&r, NULL, &serial_memory) == RDCU_E_SMALL && r.retlen == 64,
          "PORTS with no buffer is SMALL when assigned");
    r.buflen = 64;
    r.buf = serial_memory.request;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_BADARG && !r.retlen,
          "PORTS rejects overlap with the request");
    r.buf = 0x20000000;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_BADARG && !r.retlen,
          "PORTS rejects the resident shell");
    r.buf = 0x1000FFE0;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_BADARG && !r.retlen,
          "PORTS rejects segment wrap");
    r.buf = 0x10000200;
    r.arg1 = 1;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_BADARG && !r.retlen,
          "PORTS rejects unused arguments");
    view->ports[0].com = 0;
    r.arg1 = 0;
    r.buflen = 32;
    check(rdcu_api_call_at(&r, rows, &serial_memory) == RDCU_E_OK && r.retlen == 32 &&
          rows[0] == 1 && rows[1] == 6, "PORTS compacts a single later slot without renumbering it");
    view->ports[1].com = 0;
    r.buf = 0;
    r.buflen = 0;
    check(rdcu_api_call_at(&r, NULL, &serial_memory) == RDCU_E_OK && !r.retlen,
          "PORTS returns no rows when neither slot is assigned");
    view->ports[0].com = 1;
    view->ports[1].com = 2;
}

static void serial_calls(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    unsigned long answer, baud = b->baud;
    u16 seq = b->seq;
    u8 modem = b->mcr, fe = b->fe, brk = b->brk, flow = b->flow;

    check(serial_rate(0x10000UL, 0, &answer) == RDCU_E_BADARG && !answer,
          "RATE validates the complete dword slot");
    rdcu_work_wake = 0;
    check(serial_rate(1, 57600, &answer) == RDCU_E_OK && answer == 57600 &&
          rdcu_work_wake && b->seq == seq && b->baud == baud,
          "RATE wakes without writing handler fields");
    check(serial_rate(1, 23456, &answer) == RDCU_E_BADARG && !answer &&
          serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 57600,
          "RATE rejects unsupported rates with the target intact");
    rate_on_park = 115200;
    pass();
    check(!rate_on_park, "the class pass parked on the rate change");
    pass();
    check(coding[0] == 0 && coding[1] == 0xC2 && coding[2] == 1,
          "newer rate survives a parked settings pass");
    b->mcr ^= 1;
    b->seq++;
    pass();
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 115200,
          "modem changes preserve the override");
    /* Publish what INT 14h 04h publishes for an open session. */
    b->fe |= RDCU_SER_FOSSIL;
    b->mcr |= 1;
    b->flow = b->brk = 0;
    request_tx_purge(b);
    b->purge_rx++;
    b->seq++;
    pass();
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 115200 &&
          port_of(1)->Dcb.BaudRate == 115200,
          "FOSSIL initialization preserves the override");
    b->flow = 2;
    b->seq++;
    pass();
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 115200 &&
          port_of(1)->Dcb.BaudRate == 115200 && port_of(1)->SentFlow.Value == 3,
          "flow change preserves the override");
    request_tx_purge(b);
    b->purge_rx++;
    b->seq++;
    one_pass(1);
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 115200 &&
          port_of(1)->Dcb.BaudRate == 115200 && b->done_seq == b->seq,
          "purge preserves the override");
    /* Model a second handler publishing even a same-line set. */
    if (b->line_gen == b->line_ack) b->line_gen++;
    b->seq++;
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == baud,
          "a line writer cancels the override before a worker pass");
    check(b->line_gen != b->line_ack &&
          serial_rate(1, 57600, &answer) == RDCU_E_OK && answer == 57600,
          "RATE accepts a published line generation before worker acknowledgement");
    if (b->line_gen == b->line_ack) b->line_gen++;
    b->seq++;
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == b->baud,
          "a line set after RATE cancels the override before the worker");
    pass();
    check(port_of(1)->Dcb.BaudRate == b->baud &&
          coding[0] == (u8)b->baud && coding[1] == (u8)(b->baud >> 8),
          "the worker applies the line set after RATE");

    /* With no later line set, RATE wins over the pending initialization. */
    if (b->line_gen == b->line_ack) b->line_gen++;
    b->seq++;
    check(serial_rate(1, 57600, &answer) == RDCU_E_OK && answer == 57600,
          "RATE accepts the next pending line generation");
    pass();
    check(b->line_gen == b->line_ack && serial_rate(1, 0, &answer) == RDCU_E_OK &&
          answer == 57600 && port_of(1)->Dcb.BaudRate == 57600,
          "RATE on a published generation survives the worker");
    b->line_gen++;
    b->mcr = modem;
    b->fe = fe;
    b->brk = brk;
    b->flow = flow;
    b->seq++;
    pass();
    check(b->line_gen == b->line_ack && coding[0] == (u8)baud && coding[1] == (u8)(baud >> 8),
          "worker acknowledges the line generation and restores line coding");
}

static void serial_empty(int disabled)
{
    struct rdcu_apireq r = { 0 };
    unsigned long answer;

    r.fn = RDCU_FN_SER_PORTS;
    rdcu_ser_area(disabled ? (u32)&area : 0);
    check(rdcu_api_call_at(&r, NULL, &serial_memory) == RDCU_E_OK && !r.retlen,
          "PORTS returns an empty list without an active area");
    check(serial_rate(0, 9600, &answer) == RDCU_E_NODEV && !answer,
          "RATE rejects sets without an active area");
    if (!disabled) {
        u8 bytes[sizeof(area) + 19];
        struct rdcu_ser_area *view = (struct rdcu_ser_area *)((((u32)bytes + 15) & ~15UL) + 4);

        *view = area;
        rdcu_ser_area((u32)view);
        serial_rows(view, 0);
        check(serial_rate(0, 0, &answer) == RDCU_E_OK && answer == 9600 &&
              serial_rate(0, 115200, &answer) == RDCU_E_NODEV && !answer,
              "assigned empty slot answers queries and rejects sets");
        rdcu_ser_area(0);
    }
}
#endif

static void lifecycle(void)
{
    static const u8 unrelated[] = { 8, 3, 'C', 0, '1', 0, '2', 0 };
#if RDCU_API_V09
    unsigned long answer;
#endif

    decline(0, "no serial area leaves ownership positively unclaimed");
    check(!strcmp(last_log, "dos: serial: CDC ACM 1234:5678 port 0\n"),
          "attach without an assigned COM port uses the draft log format");
    slot.lin = (u32)&rq;
    slot.state = RDCU_RQ_NEW;
    check(!rdcu_ser_take(0) && slot.state == RDCU_RQ_NEW, "zero area leaves the request NEW");
    rq.status = 0;
    check(!rdcu_ser_take(1) && slot.state == RDCU_RQ_DONE && rq.status == 0xFFFF,
          "no worker publishes serial failure even without an area");
    rq.status = 0;
    slot.state = RDCU_RQ_TAKEN;
    check(!rdcu_ser_take(1) && slot.state == RDCU_RQ_DONE && rq.status == 0xFFFF,
          "no worker completes a serial request already taken");
    slot.state = RDCU_RQ_FREE;
    check(!area.ports[0].present && !devs[0].bulk_in.count,
          "zero area leaves rings and session alone");
    unplug(0);
    rdcu_ser_area((u32)&area);
    /* INT 14h 03h opens the session and raises both lines without a request. */
    area.ports[0].fe = area.ports[1].fe = RDCU_SER_OPEN;
    area.ports[0].mcr = area.ports[1].mcr = 3;
    area.ports[0].seq++;
    area.ports[1].seq++;
    check(plug(0) && area.ports[0].present && area.ports[0].gen == 1,
          "first ACM gets the first block after both numbers are probed");
    if (!area.ports[0].present) return;
    nreq = 0;
    pass();
    check(slot.state == RDCU_RQ_FREE && nreq >= 2 && requests[1][1] == 0x22 &&
          requests[1][2] == 3 && requests[1][3] == 0,
          "first worker pass sends DTR and RTS without a request");
    tick();
    check(port_of(0)->Open && area.ports[0].fe == RDCU_SER_OPEN &&
          devs[0].bulk_in.count, "first ACM starts receiving in the open session");
    complete(&devs[0].bulk_in, "A", 1, RDCU_OK);
    tick();
    check(area.ports[0].rx_wr == 1 && ((u8 *)&area)[area.ports[0].rx_off] == 'A',
          "the probed session receives the first byte");
    area.ports[0].rx_rd = area.ports[0].rx_wr;
    check(!strcmp(last_log, "dos: serial: CDC ACM 1234:5678 port 0 (COM1)\n"),
          "log has the VID, PID, interface and assigned COM port");
    check(plug(1) && area.ports[1].present && area.ports[1].gen == 1,
          "second ACM gets the second block");
#if RDCU_API_V09
    serial_rows(&area, 1);
#endif
    decline(2, "two live serial ports leave the third device positively unclaimed");
    unplug(2);
    pass();
    check(port_of(0)->Open && port_of(1)->Open &&
          port_of(0)->RxSize == port_of(0)->Func.InMax &&
          port_of(1)->RxSize == port_of(1)->Func.InMax,
          "one worker pass opens both ports with the fixed RX size");
#if RDCU_API_V09
    check(serial_rate(1, 57600, &answer) == RDCU_E_OK, "live port accepts a target before detaching");
    area.ports[1].fe = 0;
    check(serial_rate(1, 115200, &answer) == RDCU_E_NODEV && !answer,
          "RATE refuses a slot with a close pending");
    area.ports[1].fe = RDCU_SER_OPEN;
#endif
    unplug(0);
    unplug(1);
#if RDCU_API_V09
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 57600,
          "detached slot still reports the override");
#endif
    devs[2].serial = unrelated;
    decline(2, "unrelated ACM cannot take an open DOS session");
    check(!area.ports[0].present && !area.ports[1].present,
          "a decline leaves both remembered sessions absent");
    unplug(2);
    devs[2].serial = serials[2];
    area.ports[0].fe = area.ports[1].fe = 0;
    /* The descriptor storage belongs to one enumeration only. */
    memcpy(reattached_serials, serials, sizeof(reattached_serials));
    devs[0].serial = reattached_serials[0];
    devs[1].serial = reattached_serials[1];
    check(plug(1) && !area.ports[0].present && area.ports[1].present &&
          area.ports[1].gen == 3, "remembered identity wins over first free block");
#if RDCU_API_V09
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 57600,
          "reattachment retains the slot override");
    check(serial_rate(1, 115200, &answer) == RDCU_E_OK && answer == 115200 &&
          !port_of(1)->Open && area.ports[1].mcr == 3,
          "RATE on an unopened device preserves its session and modem settings");
    {
        struct rdcu_ser_block *b = &area.ports[1];

        watch_first_rx = 1;
        nreq = 0;
        b->fe = RDCU_SER_OPEN;
        pass();
        tick();
        check(watch_first_rx == 2 && devs[1].bulk_in.count,
              "opening with a rate override starts receiving");
        watch_first_rx = 0;
        b->fe = 0;
        pass();
    }
    area.ports[1].line_gen++;
    area.ports[1].seq++;
    pass();
    check(area.ports[1].line_ack == area.ports[1].line_gen &&
          serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 9600,
          "a closed slot acknowledges line changes and abandons its override");
#endif
    check(plug(0) && area.ports[0].present && area.ports[0].gen == 3,
          "first serial string returns to its own block in reverse order");
    unplug(0);
}

static RDCUCL_STATUS storage_attach(RDCU_HOST *h, RDCU_DEV *d, const UCHAR *iface, const UCHAR *end)
{
    return RdcuClAcBind(h, d, iface, end, 0, &storage);
}

static void storage_leaving(RDCU_DEV *d)
{
    (void)d;
    if (storage) RdcuClAcUnbind(storage);
    storage = NULL;
}

static const RDCUCL_CB_ROW storage_row = { "storage", 8, 6, storage_attach, storage_leaving };

static void composite(void)
{
    u8 cfg[sizeof(config) + sizeof(storage_iface)];
    unsigned first, mode, taken, uncertain;
    struct RdcuDev *d = &devs[2];

    check(RdcuClCbRegister(&storage_row) == RDCUCL_OK, "register a storage row");
    for (mode = 0; mode < 4; mode++) {
        unsigned split = mode == 1, combined = mode == 3, good = split || combined;
        unsigned skip = split ? 0 : combined ? 9 : 23;
        for (first = 0; first <= 1; first++) {
            u8 *comm = cfg + 9 + (first ? sizeof(storage_iface) : 0);
            u8 *msc = cfg + (first ? 9 : sizeof(config) - skip);
            RDCUSR_PORT *p;
            memcpy(cfg, config, 9);
            memcpy(comm, config + 9, sizeof(config) - 9 - (split ? 0 : 23));
            memcpy(msc, storage_iface, sizeof(storage_iface));
            if (split) {
                /* Call Management still points at storage, interface 1. */
                comm[9 + 5 + 5 + 4 + 4] = 2; /* Union */
                comm[sizeof(config) - 9 - 23 + 2] = 2;
            } else if (combined) {
                comm[4] = 3;
                memcpy(comm + sizeof(config) - 9 - 23, config + sizeof(config) - 14, 14);
            }
            if (mode == 0 || combined) {
                /* Without a Union or Call Management, the foreign pair is adjacent. */
                comm[9 + 5 + 2] = 0xFF;
                comm[9 + 5 + 5 + 4 + 2] = 0xFF;
            } /* In mode 2 the Union names the foreign interface explicitly. */
            cfg[2] = (u8)(sizeof(cfg) - skip);
            cfg[4] = (u8)(split ? 3 : 2);
            d->config = cfg;
            d->config_len = cfg[2];
            check(RdcuClCbPresentReport(&host, d, &taken, &uncertain) == RDCU_OK &&
                  uncertain == !good && storage && taken == good + 1 && !!port_of(2) == good,
                  combined ? "combined ACM binds beside storage in either descriptor order" :
                  split ? "Union beats Call Management naming storage in either descriptor order" :
                  mode == 0 ? "adjacent storage keeps its interface in either descriptor order" :
                              "a Union cannot claim storage in either descriptor order");
            p = port_of(2);
            if (combined) {
                RDCUCL_DEV_INFO info;
                check(p && p->Func.DataIf == p->Func.CommIf &&
                      d->bulk_in.addr == EP_IN && d->bulk_out.addr == EP_OUT,
                      "combined ACM opens its own bulk pair");
                check(storage && RdcuClDevInfo(storage, &info) == RDCUCL_OK &&
                      info.Config == cfg && info.InterfaceMask[0] == 2 &&
                      !memcmp(msc, storage_iface, sizeof(storage_iface)),
                      "storage keeps its original descriptors and claim");
            }
            unplug(2);
        }
    }
    memcpy(cfg, config, sizeof(config));
    cfg[9 + 9 + 5 + 2] = 0xFF;
    cfg[9 + 9 + 5 + 5 + 4 + 2] = 0xFF;
    d->config_len = sizeof(config);
    check(plug(2) && port_of(2), "adjacent CDC Data binds without a Union");
    unplug(2);

    /* Call Management names interface 2 without a Union. Without its
       own bulk pair the ACM still has no eligible data path. */
    cfg[9 + 9 + 5 + 2] = 1;
    cfg[9 + 9 + 5 + 4] = 2;
    cfg[sizeof(config) - 23 + 2] = 2;
    check(!plug(2) && !port_of(2), "nonadjacent CDC Data needs a Union");
    unplug(2);

    /* Give the ACM its own pair and leave the nonadjacent target intact. */
    memmove(cfg + sizeof(config) - 23 + 14, cfg + sizeof(config) - 23, 23);
    memcpy(cfg + sizeof(config) - 23, config + sizeof(config) - 14, 14);
    cfg[9 + 4] = 3;
    d->config_len = cfg[2] = sizeof(config) + 14;
    {
        RDCUSR_PORT *p;
        int attached = plug(2);
        p = port_of(2);
        check(attached && p && p->Func.DataIf == 0 &&
              p->Func.BulkIn == EP_IN && p->Func.BulkOut == EP_OUT,
              "combined ACM falls back when Call Management names nonadjacent CDC Data");
    }
    unplug(2);
    d->config = NULL;
}

static void alternate_companion(void)
{
    static const u8 alt_zero[] = { 9, 4, 1, 0, 0, 0x0A, 0, 0, 0 };
    static const u8 foreign[] = {
        9, 4, 3, 0, 1, 0xFF, 0, 0, 0,
        7, 5, 0x84, 2, 64, 0, 0
    };
    u8 cfg[sizeof(config) + sizeof(alt_zero) + sizeof(foreign)];
    unsigned data = sizeof(config) - 23;
    struct RdcuDev *d = &devs[2];
    RDCUSR_PORT *p;
    int attached;

    memcpy(cfg, config, data);
    memcpy(cfg + data, alt_zero, sizeof(alt_zero));
    memcpy(cfg + data + sizeof(alt_zero), config + data, 23);
    cfg[data + sizeof(alt_zero) + 3] = 1;
    /* The foreign bulk endpoint forces the DOS row to use a view. */
    memcpy(cfg + sizeof(config) + sizeof(alt_zero), foreign, sizeof(foreign));
    cfg[2] = sizeof(cfg);
    cfg[4] = 3;
    d->config = cfg;
    d->config_len = sizeof(cfg);
    d->alt_in = cfg + data + sizeof(alt_zero) + 9;
    d->alt_out = d->alt_in + 7;
    d->alt_selected = d->alt_opens = 0;
    attached = plug(2);
    p = port_of(2);
    check(attached && p && p->Func.DataIf == 1 && p->Func.DataAlt == 1 &&
          d->alt_selected && d->alt_opens == 3,
          "alternate 1 selects before opening both original bulk descriptors");
    unplug(2);
    d->alt_in = d->alt_out = d->config = NULL;
}

static void two_acm(void)
{
    static const u8 combined[] = {
        9, 4, 0, 0, 2, 2, 2, 1, 0,
        7, 5, EP_IN, 2, 64, 0, 0,
        7, 5, EP_OUT, 2, 64, 0, 0
    };
    static const u8 split[] = {
        9, 4, 2, 0, 0, 2, 2, 1, 0,
        5, 0x24, 6, 2, 1,
        9, 4, 1, 0, 2, 0x0A, 0, 0, 0,
        7, 5, 0x84, 2, 64, 0, 0,
        7, 5, 0x05, 2, 64, 0, 0
    };
    u8 cfg[9 + sizeof(combined) + sizeof(split)];
    struct RdcuDev *d = &devs[2];
    unsigned first, taken, uncertain;

    for (first = 0; first <= 1; first++) {
        RDCUCL_HOST *h = NULL;
        unsigned matched = 0;
        memcpy(cfg, config, 9);
        memcpy(cfg + 9 + (first ? sizeof(split) : 0), combined, sizeof(combined));
        memcpy(cfg + 9 + (first ? 0 : sizeof(combined)), split, sizeof(split));
        cfg[2] = sizeof(cfg);
        cfg[4] = 3;
        d->config = cfg;
        d->config_len = sizeof(cfg);
        check(RdcuClCbPresentReport(&host, d, &taken, &uncertain) == RDCU_OK &&
              taken == 2 && !uncertain,
              first ? "Union reservation binds both ACMs with the split ACM first" :
                      "Union reservation binds both ACMs with the combined ACM first");
        while ((h = RdcuClChNext(&RdcuSrClass, h)) != NULL) {
            RDCUSR_PORT_INFO p;
            if (RdcuSrPortInfo(RdcuClChInst(h), 0, &p) != RDCUCL_OK) continue;
            if (p.Interface == 0 && p.Port->Func.DataIf == 0 &&
                p.Port->Func.BulkIn == EP_IN && p.Port->Func.BulkOut == EP_OUT) matched |= 1;
            if (p.Interface == 2 && p.Port->Func.DataIf == 1 &&
                p.Port->Func.BulkIn == 0x84 && p.Port->Func.BulkOut == 0x05) matched |= 2;
        }
        check(matched == 3, "each ACM has its own bulk pair");
        unplug(2);
    }
    d->config = NULL;
}

static void other_cdc_union(void)
{
    static const u8 combined[] = {
        9, 4, 1, 0, 2, 2, 2, 1, 0,
        7, 5, EP_IN, 2, 64, 0, 0,
        7, 5, EP_OUT, 2, 64, 0, 0
    };
    static const u8 other[] = {
        9, 4, 0, 0, 0, 2, 6, 0, 0,
        6, 0x24, 6, 0, 3, 2,
        9, 4, 2, 0, 2, 0x0A, 0, 0, 0,
        7, 5, 0x84, 2, 64, 0, 0,
        7, 5, 0x05, 2, 64, 0, 0
    };
    u8 cfg[9 + sizeof(combined) + sizeof(other)];
    struct RdcuDev *d = &devs[2];
    const u8 *saved = d->config;
    unsigned saved_len = d->config_len, first;
    u8 *desc;

    for (first = 0; first < 4; first++) {
        RDCUCL_HOST *h;
        RDCUSR_PORT_INFO p;
        memcpy(cfg, config, 9);
        memcpy(cfg + 9 + (first & 1 ? sizeof(other) : 0), combined, sizeof(combined));
        desc = cfg + 9 + (first & 1 ? 0 : sizeof(combined));
        memcpy(desc, other, sizeof(other));
        if (first & 2) {               /* swapped master and second subordinate */
            desc[9 + 3] = 2;
            desc[9 + 5] = 0;
        }
        cfg[2] = sizeof(cfg);
        cfg[4] = 3;
        d->config = cfg;
        d->config_len = sizeof(cfg);
        plug(2);
        h = RdcuClChNext(&RdcuSrClass, NULL);
        check(h && RdcuSrPortInfo(RdcuClChInst(h), 0, &p) == RDCUCL_OK &&
              p.Interface == 1 && p.Port->Func.DataIf == 1 &&
              p.Port->Func.BulkIn == EP_IN && p.Port->Func.BulkOut == EP_OUT,
              first & 1 ? "other CDC subclass keeps its Union target with the control first" :
                      "other CDC subclass keeps its Union target with the ACM first");
        unplug(2);
    }
    d->config = saved;
    d->config_len = saved_len;
}

static void prebound_companion(void)
{
    RDCUCL_DEV *owner = NULL;
    RDCUCL_DEV_INFO info;

    check(RdcuClAcBind(&host, &devs[2], config + sizeof(config) - 23, NULL, 0, &owner) ==
          RDCUCL_OK && owner, "prebind the data interface to another function");
    check(!plug(2) && !port_of(2), "serial attach refuses a prebound companion");
    check(RdcuClDevInfo(owner, &info) == RDCUCL_OK && info.InterfaceMask[0] == 2 &&
          info.InterfaceCount == 1, "serial attach preserves the first function's claim");
    RdcuClAcUnbind(owner);
}

static void route_identity(void)
{
    struct RdcuDev hub_a = { 0 }, hub_b = { 0 };
    struct RdcuDev *a = &devs[0], *b = &devs[1];
    unsigned taken, uncertain;

    a->serial = b->serial = NULL;
    a->parent = &hub_a;
    b->parent = &hub_b;
    a->port = b->port = 17;
    a->route = b->route = 15;
    hub_a.port = 1;
    hub_b.port = 3;
    other_host.bdf = 1;
    check(plug(0) && plug(1), "attach two serial-less adapters behind different root ports");
    unplug(0);
    unplug(1);
    check(plug(1) && area.ports[1].present && !area.ports[0].present,
          "serial-less identity includes the root port");
    unplug(1);
    hub_a.port = hub_b.port;
    a->port = 16;
    check(plug(0) && area.ports[0].present, "ports sharing a route nibble claim different blocks");
    unplug(0);
    check(plug(1) && area.ports[1].present, "ports sharing a route nibble keep distinct identities");
    unplug(1);
    check(RdcuClCbPresentReport(&other_host, b, &taken, &uncertain) == RDCU_OK &&
          taken == 1 && !uncertain && area.ports[0].present,
          "attach the same route on another controller");
    unplug(1);
    check(plug(1) && area.ports[1].present, "serial-less identity includes the controller");
    unplug(1);
}

static void truncated_serial_identity(void)
{
    struct RdcuDev *a = &devs[0], *b = &devs[1];
    u8 desc[2][132] = { { 132, 3 }, { 132, 3 } };
    unsigned i;

    for (i = 2; i < sizeof(desc[0]); i += 2)
        desc[0][i] = desc[1][i] = 'A';
    desc[1][128] = 'B';
    a->serial = desc[0];
    b->serial = desc[1];
    a->serial_read = b->serial_read = 128;
    a->parent = b->parent = NULL;
    a->port = 30;
    b->port = 31;
    check(plug(0) && plug(1) && area.ports[0].present && area.ports[1].present,
          "two adapters with truncated serials attach on different routes");
    unplug(0);
    unplug(1);
    check(plug(1) && !area.ports[0].present && area.ports[1].present,
          "matching truncated prefixes use distinct routes");
    unplug(1);
    check(plug(0) && area.ports[0].present, "long serial returns on the remembered route");
    area.ports[0].fe = RDCU_SER_OPEN;
    pass();
    unplug(0);
    a->port = 32;
    check(plug(0) && !area.ports[0].present && area.ports[1].present,
          "moving a truncated serial leaves its open block reserved on the old route");
    unplug(0);
    area.ports[0].fe = 0;
    a->serial = b->serial = NULL;
    a->serial_read = b->serial_read = 0;
}

#if RDCU_API_V09
void rdcu_ser_model_fresh(void);

/* The worker of Windows' driver starts fresh on the area DOS's worker left, and
   DOS's takes it back: each adapter keeps its number whichever is found first. */
static void fresh_worker_keeps_numbers(void)
{
    struct RdcuDev *a = &devs[0];
    unsigned port = a->port;

    rdcu_ser_model_fresh();
    area.ids[0] = area.ids[1] = 0;
    check(plug(0) && area.ports[0].present && plug(1) && area.ports[1].present,
          "two adapters before a hand-over");
    unplug(0);
    unplug(1);
    rdcu_ser_model_fresh();
    check(plug(1) && area.ports[1].present && !area.ports[0].present,
          "the second adapter found first keeps the second number");
    check(plug(0) && area.ports[0].present, "the first adapter keeps the first number");
    unplug(0);
    unplug(1);
    area.owners[0].planned = 1;
    area.owners[0].ready = area.owners[0].removal = 0;
    rdcu_ser_model_fresh();
    check(plug(0) && area.owners[0].ready && !area.owners[0].removal,
          "a stopped owner's adapter is ready again for a fresh worker");
    unplug(0);
    /* Another adapter found first goes past the number a stopped owner waits at. */
    area.owners[0].planned = 1;
    area.owners[0].ready = area.owners[0].removal = 0;
    area.owners[1].planned = area.owners[1].removal = 0;
    area.ids[1] ^= 2;
    a->port = port + 7;
    rdcu_ser_model_fresh();
    check(plug(0) && !area.ports[0].present && area.ports[1].present && !area.owners[0].removal,
          "another adapter leaves a stopped owner its number");
    unplug(0);
    /* Where no other number is left, it takes the number and ends the ownership. */
    area.owners[1].planned = 1;
    area.ids[0] ^= 2;
    area.ids[1] ^= 2;                  /* no number is this adapter's */
    rdcu_ser_model_fresh();
    check(plug(0) && area.ports[0].present && !area.owners[0].ready && area.owners[0].removal,
          "another adapter at a stopped owner's number ends that ownership");
    unplug(0);
    a->port = port;
    area.owners[0].planned = area.owners[0].removal = 0;
    area.owners[1].planned = area.owners[1].removal = 0;
    rdcu_ser_model_fresh();
}
#endif

/* Publish a purge just as INT 14h does, before counting the settings change. */
static void request_tx_purge(struct rdcu_ser_block *b)
{
    b->tx_purge_end = b->tx_wr;
    b->purge_tx++;
}

static void delayed_tx_purge(RDCUSR_PORT *p, int full)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuDev *d = &devs[1];
    u8 *tx = (u8 *)&area + b->tx_off;
    UCIF_OP op = { UCOP_FLOW, 0, { 0 } };
    unsigned i;

    /* FLOW takes a queue slot without a USB control transfer on CDC ACM. */
    for (i = 0; i < UC_OPS && RdcuSrControl(p, &op) == RDCUCL_OK; i++)
        ;
    check(p->OpCount >= UC_OPS - UC_OPS_RESERVED, "core control queue is full");
    b->tx_wr = 0xFFFF;
    b->tx_rd = b->tx_wr - (full ? RDCU_SER_TX : 1);
    memset(tx, 0x41, RDCU_SER_TX);
    b->mcr ^= 1;                         /* a changed control must wait for the full queue */
    request_tx_purge(b);
    b->seq++;
    take_request(1);
    pass();
    check(slot.state == RDCU_RQ_TAKEN && rq.status == 0xFFFF &&
          b->done_seq != b->seq && !d->bulk_out.count && rdcu_work_wake,
          "purge request waits for room in the full control queue");
    if (full && slot.state == RDCU_RQ_TAKEN) finish_request();
    /* Like 0Bh, put the byte only if the next ring slot is free. */
    i = (u16)(b->tx_wr - b->tx_rd) < RDCU_SER_TX;
    if (i) {
        tx[b->tx_wr & (RDCU_SER_TX - 1)] = 0x42;
        b->tx_wr++;
    }
    if (full) {
        check(i, "nonblocking write immediately after a full-ring purge succeeds");
        pass();
        tick();
    } else {
        finish_request();
        tick();
    }
    check(!p->OpCount, "control queue drains after the delayed purge");
    check(b->done_seq == b->seq && b->tx_rd == 0xFFFF && d->bulk_out.count == 1 &&
          d->bulk_out.queued[0]->Length == 1 && *(u8 *)d->bulk_out.queued[0]->Buffer == 0x42,
          "delayed TX purge preserves the byte accepted after the request");
    if (d->bulk_out.count) complete(&d->bulk_out, NULL, 1, RDCU_OK);
    pass();
}

static void flow_purges(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuDev *d = &devs[1];
    u8 input[RDCU_SER_RX], *raw = (u8 *)&area;
    unsigned rx;
    u16 rd;

    b->flow = 9;                         /* both directions of XON/XOFF */
    b->seq++;
    one_pass(1);
    memset(input, 0x41, sizeof(input));
    for (rx = 0; rx <= 1; rx++) {
        input[0] = 0x13;
        complete_rx(&d->bulk_in, input, sizeof(input));
        pass();
        tick();
        check(d->bulk_out.count && d->bulk_out.queued[0]->Length == 1 &&
              *(u8 *)d->bulk_out.queued[0]->Buffer == 0x13, "near-full RX sends XOFF");
        rd = b->tx_rd;
        if (d->bulk_out.count) complete(&d->bulk_out, NULL, 1, RDCU_OK);
        check(b->tx_rd == rd, "flow-only transfer does not advance the payload count");
        pass();

        if (rx) b->purge_rx++;
        else request_tx_purge(b);
        b->seq++;
        one_pass(1);
        if (!rx) {
            check(!d->bulk_out.count && b->rx_wr != b->rx_rd, "TX purge leaves RX full");
            b->rx_rd = b->rx_wr;
            one_pass(1);
        }
        tick();
        check(b->rx_wr == b->rx_rd && d->bulk_out.count &&
              d->bulk_out.queued[0]->Length == 1 &&
              *(u8 *)d->bulk_out.queued[0]->Buffer == 0x11,
              rx ? "RX purge sends XON after sent XOFF" : "TX purge preserves receive throttle");
        if (!rx) {
            u32 before = cancels;
            request_tx_purge(b);
            b->seq++;
            one_pass(1);
            check(cancels == before + 1, "TX purge cancels a queued XON");
            pass();
            check(d->bulk_out.count && d->bulk_out.queued[0]->Length == 1 &&
                  *(u8 *)d->bulk_out.queued[0]->Buffer == 0x11,
                  "TX purge retries undelivered XON");
        }
        if (d->bulk_out.count) complete(&d->bulk_out, NULL, 1, RDCU_OK);
        pass();
        raw[b->tx_off + (b->tx_wr & (RDCU_SER_TX - 1))] = 0x42;
        b->tx_wr++;
        one_pass(1);
        check(!d->bulk_out.count && b->tx_wr != b->tx_rd,
              rx ? "RX purge preserves peer transmit hold" : "TX purge preserves peer transmit hold");
        if (d->bulk_out.count) complete(&d->bulk_out, NULL, 1, RDCU_OK);
        pass();
        input[0] = 0x11;
        complete(&d->bulk_in, input, 1, RDCU_OK);
        pass();
        check((u16)(b->tx_wr - b->tx_rd) == 1 && d->bulk_out.count, "peer XON releases held TX");
        if (d->bulk_out.count) complete(&d->bulk_out, NULL, d->bulk_out.queued[0]->Length, RDCU_OK);
        pass();
    }
}

static void flow_on_fossil_exit(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuDev *d = &devs[1];
    u8 *raw = (u8 *)&area;
    u8 xoff = 0x13;

    b->fe = RDCU_SER_OPEN | 2;         /* FOSSIL 0Fh and 1Ah */
    b->flow = 1;
    b->brk = 1;
    b->seq++;
    one_pass(1);
    complete(&d->bulk_in, &xoff, 1, RDCU_OK);
    pass();
    raw[b->tx_off + (b->tx_wr & (RDCU_SER_TX - 1))] = 0x42;
    b->tx_wr++;

    b->fe = RDCU_SER_OPEN;             /* FOSSIL 05h ends only the break */
    b->brk = 0;
    b->seq++;
    nreq = 0;
    one_pass(1);
    tick();
    check(nreq == 1 && requests[0][1] == 0x23 && requests[0][2] == 0 &&
          requests[0][3] == 0, "FOSSIL exit sends only the end of break");
    check(!d->bulk_out.count && b->tx_wr != b->tx_rd, "FOSSIL exit preserves peer transmit hold");

    b->flow = 0;                       /* BIOS 00h clears flow with the new line */
    b->baud = 9600;
    b->seq++;
    one_pass(1);
    tick();
    check((u16)(b->tx_wr - b->tx_rd) == 1 && d->bulk_out.count && d->bulk_out.queued[0]->Length == 1 &&
          *(u8 *)d->bulk_out.queued[0]->Buffer == 0x42, "BIOS initialisation releases the held byte");
    if (d->bulk_out.count) complete(&d->bulk_out, NULL, 1, RDCU_OK);
    pass();
}

static void session_and_data(RDCUSR_PORT *p)
{
    struct rdcu_ser_block *b = &area.ports[1];
    u8 *raw = (u8 *)&area, input[530], output[5] = { 7, 9, 11, 13, 15 };
    unsigned i, before;
    int tx_pending;

    b->fe = RDCU_SER_OPEN;
    b->baud = 19200;
    b->data = 7;
    b->parity = 2;
    b->stop = 2;
    b->mcr = 3;
    b->brk = 1;
    b->flow = 2;
    b->seq++;
    nreq = 0;
    raw[b->tx_off] = 0x5A;
    b->tx_wr = 1;
    watch_open = hold_line = take_on_park = 1;
    pass();
    check(!watch_open && !hold_line && !take_on_park, "opening parked on both CDC control requests");
    check(slot.state == RDCU_RQ_TAKEN && rq.status == 0xFFFF,
          "request taken during class service is still pending");
    finish_request();
    tick();
    check(devs[1].bulk_out.count == 1 && devs[1].bulk_out.queued[0]->Length == 1 &&
          *(u8 *)devs[1].bulk_out.queued[0]->Buffer == 0x5A,
          "first queued byte goes out after modem control");
    if (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, 1, RDCU_OK);
    pass();
    check(p->Open && b->done_seq == b->seq && devs[1].bulk_in.count == 1 && p->In[0].Busy && p->In[1].Busy &&
          devs[1].bulk_in.queued[0]->Length == 64 && p->RxSize == p->Func.InMax,
          "request opens and configures the core");
    check(nreq == 3 && requests[0][1] == 0x20 && requests[1][1] == 0x22 &&
          requests[1][2] == 3 && requests[2][1] == 0x23 && requests[2][2] == 0xFF &&
          requests[2][3] == 0xFF && p->HaveFlow && p->SentFlow.Value == 3,
          "line, modem, break and flow sent in order");
    check(coding[0] == 0 && coding[1] == 75 && coding[2] == 0 && coding[3] == 0 &&
          coding[4] == 2 && coding[5] == 2 && coding[6] == 7, "line coding bytes");

    b->tx_wr = b->tx_rd = 0xFFFD;
    for (i = 0; i < sizeof(output); i++) raw[b->tx_off + ((b->tx_wr + i) & 255)] = output[i];
    b->tx_wr += sizeof(output);
    copy_port = 1;
    check_copy = 1;
    copy_count = 0xFFFD;
    before = work_copies[1];
    RdcuClWakeWork(p->Host);
    pass();
    check(work_copies[1] > before, "UcPortWork publishes TX");
    tx_pending = !check_copy && b->tx_rd == 0xFFFD && b->tx_busy == RDCU_SER_TX_BUSY &&
                 devs[1].bulk_out.count == 1;
    check(tx_pending, "TX keeps the read count while wrapped bytes are in flight");
    /* The later session cases require an intact transmit ring. */
    if (!tx_pending) exit(1);
    if (devs[1].bulk_out.count)
        check(devs[1].bulk_out.queued[0]->Length == sizeof(output) &&
              !memcmp(devs[1].bulk_out.queued[0]->Buffer, output, sizeof(output)),
              "TX bytes wrap in order");
    complete(&devs[1].bulk_out, NULL, sizeof(output), RDCU_OK);
    pass();
    check(b->tx_rd == 2 && !b->tx_busy, "TX completion advances the read count across wrap");

    for (i = 0; i < sizeof(input); i++) input[i] = (u8)(i ^ 0xA5);
    b->rx_rd = b->rx_wr = 0xFFFE;
    check_copy = 1;
    copy_count = b->rx_wr;
    before = deferred_copies[0];
    complete_rx(&devs[1].bulk_in, input, sizeof(input));
    pass();
    check(deferred_copies[0] > before, "deferred completion publishes RX");
    check(!check_copy && b->rx_wr == 510 && p->RxFull && p->RxCount == 1,
          "RX wraps and core holds the rest of a full transfer");
    for (i = 0; i < RDCU_SER_RX; i++)
        check(raw[b->rx_off + ((0xFFFE + i) & 511)] == input[i], "RX ring byte");
    rdcu_work_wake = 0;
    tick();
    check(!rdcu_work_wake, "full RX ring does not wake the worker");
    b->rx_rd += 32;
    before = deferred_copies[0];
    copy_count = b->rx_wr;
    check_copy = 1;
#if RDCU_API_V09
    {
        u32 held = RDCU_SER_POLL_HELD;
        rdcu_ser_poll(&held);
        tick();
        check(!rdcu_work_wake, "a held poll's tick does no serial work");
        rdcu_ser_poll(NULL);
    }
#endif
    tick();
    check(rdcu_work_wake && slot.state == RDCU_RQ_FREE, "room in blocked RX wakes the worker without a request");
    check(b->rx_wr == copy_count && p->RxFull, "wake leaves the RX kick to the worker");
    if (rdcu_work_wake) RdcuClCbService();
    tick();
    check(deferred_copies[0] > before && !check_copy, "deferred completion publishes resumed RX");
    check(b->rx_wr == 528 && !p->RxFull && !p->RxCount, "room kicks RX and releases held bytes");
    for (i = 0; i < sizeof(input) - RDCU_SER_RX; i++)
        check(raw[b->rx_off + ((510 + i) & 511)] == input[RDCU_SER_RX + i], "resumed RX byte");

    /* Refill the ring so a request can exercise the work path with held bytes. */
    b->rx_rd = b->rx_wr;
    complete_rx(&devs[1].bulk_in, input, sizeof(input));
    tick();
    check((u16)(b->rx_wr - b->rx_rd) == RDCU_SER_RX && p->RxFull,
          "RX holds bytes for the worker path");
    b->rx_rd += 32;
    before = work_copies[0];
    copy_count = b->rx_wr;
    check_copy = 1;
    RdcuClWakeWork(p->Host);
    one_pass(1);
    check(work_copies[0] > before && !check_copy, "UcPortWork publishes resumed RX");
    check(b->rx_wr == copy_count + sizeof(input) - RDCU_SER_RX && !p->RxFull && !p->RxCount,
          "worker pass releases the held bytes");

    b->tx_wr++;
    pass();
    tick();
    i = (unsigned)cancels;
    request_tx_purge(b);
    b->purge_rx++;
    b->seq++;
    one_pass(1);
    tick();
    check(b->tx_rd == b->tx_wr && b->rx_wr == b->rx_rd &&
          cancels > i && !p->RxCount, "purges flush both rings and cancel in-flight TX");
}

static void change_open_line(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    u8 *raw = (u8 *)&area, output[] = { 7, 9, 11, 13, 15 };
    unsigned i;

    for (i = 0; i < sizeof(output); i++) raw[b->tx_off + ((b->tx_wr + i) & 255)] = output[i];
    b->tx_wr += sizeof(output);
    b->baud = 38400;
    b->mcr = 1;
    b->seq++;
    nreq = 0;
    watch_open = 2;
    hold_line = 1;
    pass();
    tick();
    check(!watch_open && !hold_line && nreq >= 2 && requests[0][1] == 0x20 &&
          coding[0] == 0 && coding[1] == 150 && requests[1][1] == 0x22 &&
          requests[1][2] == 1, "open port changes both line coding and modem control");
    check((u16)(b->tx_wr - b->tx_rd) == sizeof(output) && devs[1].bulk_out.count == 1 &&
          devs[1].bulk_out.queued[0]->Length == sizeof(output) &&
          !memcmp(devs[1].bulk_out.queued[0]->Buffer, output, sizeof(output)),
          "open port sends all queued bytes after the changes");
    if (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, sizeof(output), RDCU_OK);
    pass();

}

static void stalled_line_coding(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuPipe *out = &devs[1].bulk_out;

    b->baud = 19200;
    b->seq++;
    ((u8 *)&area)[b->tx_off + (b->tx_wr & (RDCU_SER_TX - 1))] = 0x73;
    b->tx_wr++;
    stall_line = 1;
    nreq = 0;
    one_pass(1);
    tick();
    check(!stall_line && nreq == 1 && requests[0][1] == 0x20 &&
          out->count && *(u8 *)out->queued[0]->Buffer == 0x73,
          "ended stalled line coding opens the TX gate");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
}

static void tx_completion(RDCUSR_PORT *p)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuPipe *out = &devs[1].bulk_out;
    u8 *tx = (u8 *)&area + b->tx_off;
    u16 rd = b->tx_rd;
    unsigned resets = out_resets;

    memset(tx, 0x4A, RDCU_SER_TX);
    b->tx_wr = rd + RDCU_SER_TX;
    refuse_out = 1;
    rdcu_work_wake = 0;
    RdcuSrKick(p, UCK_TX);
    UcPortWork(p);
    check(!refuse_out && !out->count && b->tx_rd == rd && !b->tx_busy && rdcu_work_wake,
          "refused OUT leaves payload queued and wakes the worker");
    pass();
    check(out_resets == resets + 1 && out->count && b->tx_busy == RDCU_SER_TX_BUSY &&
          (u16)(b->tx_wr - b->tx_rd) == RDCU_SER_TX,
          "ring stays full until the transfer completes");
    if (out->count) complete(out, NULL, 1, RDCU_E_STALL);
    check(!out->count && b->tx_rd == rd && !b->tx_busy, "failed OUT retires no bytes");
    pass();
    check(out_resets == resets + 2 && out->count && b->tx_rd == rd &&
          *(u8 *)out->queued[0]->Buffer == 0x4A, "pipe reset retries the failed payload");
    if (out->count) complete(out, NULL, RDCU_SER_TX, RDCU_OK);
    check(b->tx_rd == b->tx_wr && !b->tx_busy, "successful completion frees the full ring");

    rd = b->tx_rd;
    b->tx_wr++;
    sleep_on_pull = p;
    RdcuSrKick(p, UCK_TX);
    UcPortWork(p);
    check(!sleep_on_pull && p->Suspended && !out->count &&
          b->tx_rd == rd && !b->tx_busy, "suspend between pull and submit retires no bytes");
    UcPortResume(p);
    pass();
    check(out->count && b->tx_rd == rd, "resume retries payload pulled before suspend");
    if (out->count) complete(out, NULL, 1, RDCU_OK);

    b->tx_wr++;
    one_pass(1);
    tick();
    check(out->count && b->tx_busy == RDCU_SER_TX_BUSY, "purge starts while a byte is in flight");
    request_tx_purge(b);
    rd = b->tx_purge_end;
    tx[b->tx_wr++ & (RDCU_SER_TX - 1)] = 0x42;
    b->seq++;
    one_pass(1);
    /* Completion can win the cancellation race after the worker publishes the boundary. */
    if (out->count) complete(out, NULL, 1, RDCU_OK);
    tick();
    check(b->tx_rd == rd && out->count && *(u8 *)out->queued[0]->Buffer == 0x42,
          "purged completion does not retire the later byte");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
}

/* Service at exact clock values, independent of the fixture's tick increment. */
static void tx_boundary(RDCUSR_PORT *p, const char *early)
{
    struct rdcu_ser_block *b = &area.ports[1];

    now += 4999;
    p->TxWant = FALSE;
    RdcuClCbService();
    check(p->TxWant, "each pass asks the halted core to pull");
    check(!(b->tx_busy & RDCU_SER_TX_HALTED), early);
    ++now;
    RdcuClCbService();
    check(b->tx_busy == RDCU_SER_TX_HALTED, "TX stops at 5000 ms without a pull");
}

static void tx_reopen(RDCUSR_PORT *p)
{
    struct rdcu_ser_block *b = &area.ports[1];

    request_tx_purge(b);
    ++b->seq;
    pass();
    check(b->tx_rd == b->tx_wr && b->tx_busy == RDCU_SER_TX_HALTED,
          "TX purge leaves the stopped bit set");
    b->fe = 0;
    pass();
    b->fe = RDCU_SER_OPEN;
    ++b->seq;
    pass();
    check(p->Open && !p->TxHalted && !b->tx_busy, "opening a new session clears the stopped bit");
}

static void tx_stop(RDCUSR_PORT *p, int refused, int wrap)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuPipe *out = &devs[1].bulk_out;
    unsigned i, resets = out_resets;
    u32 before_wrap;

    ++b->tx_wr;
    pass();
    tick();
    refuse_reset = refused ? UC_RESET_TRIES : 0;
    for (i = 0; i < UC_RESET_TRIES; i++) {
        if (out->count) complete(out, NULL, 0, RDCU_E_STALL);
        RdcuClCbService();
        check(out_resets == resets + i + 1 && p->TxResets == i + 1 &&
              (refused ? p->TxHalted && !out->count : !p->TxHalted && out->count),
              "each of the three reset attempts ran");
    }
    if (out->count) complete(out, NULL, 0, RDCU_E_STALL);
    check(p->TxHalted && !out->count && !b->tx_busy && b->tx_rd != b->tx_wr,
          "exhausted OUT pipe has bytes owed and no transfer");
    before_wrap = now;
    if (wrap) now = (u32)-2500;
    RdcuClCbService();
    tx_boundary(p, refused ? "refused resets do not stop TX at 4999 ms" :
                            "accepted resets do not stop TX at 4999 ms");
    if (wrap) {
        check(now == 2500, "TX watchdog crossed the 32-bit clock wrap");
        now = before_wrap;
    }
    tx_reopen(p);
}

static void tx_purge_race(RDCUSR_PORT *p, RDCU_STATUS result)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuPipe *out = &devs[1].bulk_out;
    unsigned i;

    ++b->tx_wr;
    pass();
    tick();
    for (i = 0; i < UC_RESET_TRIES; i++) {
        if (out->count) complete(out, NULL, 0, RDCU_E_STALL);
        pass();
        check(out->count && p->TxResets == i + 1 && !p->TxHalted,
              "purge race uses each accepted reset");
    }
    request_tx_purge(b);
    ++b->seq;
    one_pass(1);
    check(out->count && out->cancel, "purge requested cancellation of the final retry");
    /* The controller can already have collected a stall when asked to cancel. */
    if (out->count) complete(out, NULL, 0, result);
    ++b->tx_wr;
    pass();
    RdcuClCbTick();
    if (result == RDCU_E_STALL) {
        check(p->TxHalted && b->present && p->TxResets == UC_RESET_TRIES && !out->count,
              "stall wins the purge race after the final reset");
        tx_boundary(p, "purge race does not stop TX at 4999 ms");
    } else {
        check(!p->TxHalted && out->count && b->tx_busy == RDCU_SER_TX_BUSY,
              "cancellation wins the purge race and OUT still works");
        if (out->count) complete(out, NULL, 1, RDCU_OK);
    }
}

static void tx_watch_conditions(RDCUSR_PORT *p)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuPipe *out = &devs[1].bulk_out;
    u32 start = now;
    unsigned i;

    now += 6000;
    RdcuClCbService();
    check(!b->tx_busy && b->tx_rd == b->tx_wr, "an empty ring never stops TX");
    ++b->tx_wr;
    RdcuClCbService();
    RdcuClCbTick();
    now += 30000;
    RdcuClCbService();
    now += 30000;
    RdcuClCbService();
    check(out->count && b->tx_busy == RDCU_SER_TX_BUSY, "OUT in flight for a minute never stops TX");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
    now = start;

    b->flow = 3;
    ++b->seq;
    pass();
    tx_purge_race(p, RDCU_E_CANCELLED);

    /* Exhaust the pipe so release of a hold cannot hide an old timer by pulling. */
    ++b->tx_wr;
    pass();
    tick();
    refuse_reset = UC_RESET_TRIES;
    if (out->count) complete(out, NULL, 0, RDCU_E_STALL);
    for (i = 0; i < UC_RESET_TRIES; i++) RdcuClCbService();
    now += 3000;
    complete(&devs[1].bulk_in, "\x13", 1, RDCU_OK);
    tick();
    ++now;
    complete(&devs[1].bulk_in, "\x11", 1, RDCU_OK);
    pass();
    now += 4999;
    RdcuClCbService();
    check(!b->tx_busy, "a hold between passes restarts the interval");
    complete(&devs[1].bulk_in, "\x13", 1, RDCU_OK);
    tick();
    now += 6000;
    RdcuClCbService();
    check(!b->tx_busy, "XOFF holds TX without stopping it");
    complete(&devs[1].bulk_in, "\x11", 1, RDCU_OK);
    pass();
    now += 4999;
    RdcuClCbService();
    check(!b->tx_busy, "release of XOFF starts a fresh interval");

    /* CDC's UART bitmap has no CTS bit. Use the class callback a bridge uses. */
    p->Cb.SerialState(p->Cb.Context, RDCUSR_RUN_DEFERRED, AC_SS_NOCTS);
    now += 6000;
    RdcuClCbService();
    check(!b->tx_busy, "low CTS holds TX without stopping it");
    p->Cb.SerialState(p->Cb.Context, RDCUSR_RUN_DEFERRED, 0);
    RdcuClCbService();
    now += 4999;
    RdcuClCbService();
    check(!b->tx_busy, "release of CTS starts a fresh interval");

    b->baud = 57600;
    ++b->seq;
    long_settings_park = 1;
    pass();
    check(!long_settings_park && !b->tx_busy, "parked settings restart the interval");
    tx_boundary(p, "settings change does not stop TX at 4999 ms");

    /* A resume can restore the pipe without opening another session. */
    UcPortSuspend(p);
    UcPortResume(p);
    pass();
    check(out->count && b->tx_busy == RDCU_SER_TX_BUSY, "a new pull clears the stopped bit");
    if (out->count) complete(out, NULL, 1, RDCU_OK);

    b->flow = 0;
    ++b->seq;
    pass();
    tx_purge_race(p, RDCU_E_STALL);
    tx_reopen(p);
}

static void flow_with_payload(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct RdcuDev *d = &devs[1];
    u8 input[RDCU_SER_RX], *tx = (u8 *)&area + b->tx_off;
    u16 rd = b->tx_rd;

    b->flow = 8;
    b->seq++;
    one_pass(1);
    memset(input, 0x41, sizeof(input));
    /* All but the function's last 64-byte packet arrive first. The last one
       fills the ring, so RX crosses the throttle point before the pending
       payload is pulled. */
    complete_rx(&d->bulk_in, input, sizeof(input) - 64);
    tx[b->tx_wr++ & (RDCU_SER_TX - 1)] = 0x44;
    complete_rx(&d->bulk_in, input + sizeof(input) - 64, 64);
    one_pass(1);
    tick();
    check(d->bulk_out.count && d->bulk_out.queued[0]->Length == 2 &&
          !memcmp(d->bulk_out.queued[0]->Buffer, "\x13\x44", 2) &&
          b->tx_rd == rd, "flow byte leads the in-flight payload");
    if (d->bulk_out.count) complete(&d->bulk_out, NULL, 2, RDCU_OK);
    check(b->tx_rd == (u16)(rd + 1), "completion counts only payload after its flow byte");
    b->rx_rd = b->rx_wr;
    b->flow = 0;
    b->seq++;
    one_pass(1);
    tick();
    if (d->bulk_out.count) complete(&d->bulk_out, NULL, 1, RDCU_OK);
}

static void reused_request(void)
{
    struct rdcu_ser_block *b = &area.ports[1];

    b->baud = 38400;
    b->seq++;
    take_request(1);
    take_on_park = 2;
    pass();
    check(!take_on_park && slot.state == RDCU_RQ_TAKEN && rq.status == 0xFFFF,
          "a refused request cannot complete the next use of its slot");
    finish_request();
}

static void modem(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    unsigned i;
    b->msr_ack[0] = b->msr_count[0];
    for (i = 0; i < 256; i++)
        note(AC_SS_OVERRUN | (i & 1 ? 0 : AC_SS_DCD | AC_SS_DSR | AC_SS_RING));
    check(b->msr == AC_MSR_CTS && b->msr_count[0] == b->msr_ack[0] &&
          b->msr_count[1] == 1 && b->msr_count[2] == 1 && b->msr_count[3] == 1 &&
          b->lsr_count[0] == 1, "256 events stay pending for each channel");
    b->lsr_ack[0] = b->lsr_count[0];
    note(AC_SS_OVERRUN | AC_SS_PARITY | AC_SS_FRAMING | AC_SS_BREAK);
    check(b->lsr_count[0] == 2 && b->lsr_count[1] == 1 &&
          b->lsr_count[2] == 1 && b->lsr_count[3] == 1,
          "acknowledged channel rearms without affecting other errors");
}

static void waiting_close(RDCUSR_PORT *p)
{
    struct rdcu_ser_block *b = &area.ports[1];
    unsigned before = parked_completions, parks = (unsigned)rdcu_os.parks;

    complete(&devs[1].bulk_in, "D", 1, RDCU_OK);
    tick();
    check(!p->RunActive && !in_deferred, "DOS deferred pass finishes before worker close");
    b->fe = 0;
    RdcuClCbService();
    check(!p->Open && parked_completions > before && rdcu_os.parks > parks,
          "DOS close parks until deferred pipe completions finish");
    b->fe = RDCU_SER_OPEN;
    b->seq++;
    one_pass(1);
    check(p->Open, "DOS worker reopens after waiting close");
}

/* Exercise the pinned core's overlapping-callback wait separately. DOS
   never starts its worker with a deferred callback still on the stack. */
static void overlapping_close_core_stress(RDCUSR_PORT *p)
{
    struct rdcu_ser_block *b = &area.ports[1];
    tick();
    b->fe = 0;
    deferred_pipe = &devs[1].bulk_in;
    suspend_copy = 1;
    ++now;
    defer_copy();
    check(finish_copy && p->RunActive, "core stress suspends deferred RX inside its callback");
    if (!finish_copy) return;
    save_close = (unsigned)rdcu_os.parks;
    RdcuClCbService();
    check(!finish_copy && !p->Open && rdcu_os.parks > save_close,
          "core stress close waits until the overlapping callback returns");
    tick();
    b->fe = RDCU_SER_OPEN;
    b->seq++;
    one_pass(1);
    check(p->Open, "core reopens after overlapping callback stress");
}

static void page_backed_view(void)
{
    RDCUCL_DEV *bound;
    RDCUCL_DEV_INFO info;
    u8 *view;
    u32 heap = rdcu_os.heap_used;
    u32 pages = rdcu_os.dma_used;

    /* The binding owns the allocation even when its view uses only the
       descriptor bytes at the start of a larger, page-backed block. */
    view = RdcuClMemAlloc(rdcu_os.heap_size);
    check(view && rdcu_os.dma_used > pages && rdcu_os.big_pages == 1,
          "configuration view uses the class page fallback");
    if (!view) return;
    memcpy(view, config, sizeof(config));
    if (RdcuClAcBindView(&host, &devs[0], config + 9, config + sizeof(config),
                        0, view, &bound) != RDCUCL_OK) {
        check(0, "bind takes the page-backed configuration view");
        RdcuClMemFree(view);
        return;
    }
    check(RdcuClDevInfo(bound, &info) == RDCUCL_OK && info.Config == view,
          "bound function exposes its owned view");
    RdcuClAcUnbind(bound);
    check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages && !rdcu_os.big_pages,
          "unbind returns the page-backed configuration view");
}

static const u8 bridge_bulk[] = {
    9, 4, 0, 0, 2, 0xFF, 0xFF, 0, 0,
    7, 5, EP_IN, 2, 64, 0, 0,
    7, 5, EP_OUT, 2, 64, 0, 0
};
static const u8 bridge_notify[] = { 7, 5, EP_INT, 3, 16, 0, 8 };

enum bridge_shape { SINGLE, DUAL, THREE, OWN_NOTE, BORROW_NOTE, SHARED_NOTE, PORT_ZERO, FIFTH,
                    STORAGE_ZERO, STORAGE_BULK, WITH_CDC, NO_PAIR };

static void bridge_desc(struct RdcuDev *d, u8 *cfg, enum bridge_shape shape)
{
    u8 *p = cfg + 9;
    unsigned i, count = shape == FIFTH ? 5 : (shape == THREE || shape == SHARED_NOTE) ? 3 :
        (shape == SINGLE || shape == OWN_NOTE || shape == NO_PAIR) ? 1 : 2;

    memcpy(cfg, config, 9);
    cfg[4] = (u8)count;
    for (i = 0; i < count; i++) {
        int notify = i == 0 && (shape == OWN_NOTE || shape == BORROW_NOTE || shape == SHARED_NOTE ||
                               shape == PORT_ZERO || shape == STORAGE_ZERO);
        unsigned len = sizeof(bridge_bulk);

        memcpy(p, bridge_bulk, len);
        p[2] = (u8)i;
        if (shape == NO_PAIR || (i == 0 && (shape == BORROW_NOTE || shape == SHARED_NOTE || shape == STORAGE_ZERO))) {
            len = 9;
            p[4] = 0;
        }
        if (i == 0 && (shape == STORAGE_ZERO || shape == STORAGE_BULK)) {
            p[5] = 8;
            p[6] = 6;
            p[7] = 0x50;
        }
        if (i == 1 && shape == WITH_CDC) p[5] = p[6] = 2;
        /* The parser counts the first four bulk pairs, but their class
           keeps them out of the bridge row, leaving both DOS slots free. */
        if (shape == FIFTH && i < 4) p[5] = 0xFE;
        if (i) {
            p[11] = (u8)(0x82 + 2 * i);
            p[18] = (u8)(0x03 + 2 * i);
        }
        if (notify) {
            memcpy(p + len, bridge_notify, sizeof(bridge_notify));
            len += sizeof(bridge_notify);
            p[4]++;
        }
        p += len;
    }
    cfg[2] = (u8)(p - cfg);
    d->config = cfg;
    d->config_len = p - cfg;
}

static int bridge_request(unsigned type, unsigned code)
{
    unsigned i;
    for (i = 0; i < nreq; i++)
        if (requests[i][0] == type && requests[i][1] == code) return 1;
    return 0;
}

static int bridge_setup(unsigned type, unsigned code, unsigned value,
                        unsigned index, unsigned len, const u8 *payload)
{
    unsigned i;
    for (i = 0; i < nreq; i++) {
        const u8 *s = requests[i];
        if (s[0] == type && s[1] == code &&
            (unsigned)(s[2] | (s[3] << 8)) == value &&
            (unsigned)(s[4] | (s[5] << 8)) == index &&
            (unsigned)(s[6] | (s[7] << 8)) == len && request_lengths[i] == len &&
            (!len || !memcmp(payloads[i], payload, len))) return 1;
    }
    return 0;
}

static int bridge_line(const struct RdcuDev *d, unsigned iface)
{
    static const u8 baud[] = { 0x80, 0x25, 0, 0, 0, 0, 8 };
    switch (d->vendor) {
    case 0x0403: {
        unsigned channel = d->release == 0x0400 ? 0 : iface + 1;
        unsigned high_speed = d->release == 0x0800;
        return bridge_setup(0x40, 3, high_speed ? 0x04E2 : 0x4138,
                            (high_speed ? 0x0200 : 0) | channel, 0, NULL) &&
               bridge_setup(0x40, 4, 8, channel, 0, NULL);
    }
    case 0x067B:
        return bridge_setup(0x21, 0x20, 0, 0, 7, baud);
    case 0x10C4:
        return bridge_setup(0x41, 0x1E, 0, iface, 4, baud) &&
               bridge_setup(0x41, 3, 0x0800, iface, 0, NULL);
    default:
        return bridge_setup(0x40, 0x9A, 0x1312, 0xB282, 0, NULL) &&
               bridge_setup(0x40, 0x9A, 0x2518, 0xC3, 0, NULL);
    }
}

#if RDCU_API_V09
static void associated_rx(struct RdcuDev *d);
#endif

static void bridge_data(struct RdcuDev *d, unsigned index, unsigned iface,
                        int notify)
{
    struct rdcu_ser_block *b = &area.ports[index];
    int ftdi = d->vendor == 0x0403;
    int poll = d->vendor == 0x10C4;
    struct RdcuPipe *in = iface == 1 ? &d->other_in : &d->bulk_in;
    struct RdcuPipe *out = iface == 1 ? &d->other_out : &d->bulk_out;
    static const u8 rx[] = { 0x10, 0x60, 'R' };
    static const u8 packet[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x83, 0 };

    if (!b->present) return;
    nreq = 0;
    b->fe = RDCU_SER_OPEN;
    b->baud = 9600;
    b->data = 8;
    b->parity = b->stop = b->brk = b->flow = 0;
    b->seq++;
    one_pass(index);
    tick();
    check(bridge_line(d, iface), "bridge sends the expected 9600 8N1 setup and payload");

    complete(in, ftdi ? rx : rx + 2, ftdi ? sizeof(rx) : 1, RDCU_OK);
    pass();
    check((u16)(b->rx_wr - b->rx_rd) == 1 &&
          ((u8 *)&area)[b->rx_off + (b->rx_rd & (RDCU_SER_RX - 1))] == 'R',
          "bridge RX delivers one payload byte without FTDI status bytes");
    b->rx_rd = b->rx_wr;

    ((u8 *)&area)[b->tx_off + (b->tx_wr & (RDCU_SER_TX - 1))] = 'T';
    b->tx_wr++;
    one_pass(index);
    tick();
    check(out->count && out->queued[0]->Length == 1 &&
          *(u8 *)out->queued[0]->Buffer == 'T', "bridge TX carries one payload byte");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
    check(b->tx_rd == b->tx_wr, "bridge TX retires the completed byte");

    if (notify) {
        check(d->notify.count != 0, "PL2303 can open its notification pipe");
        if (d->notify.count) complete(&d->notify, packet, sizeof(packet), RDCU_OK);
        pass();
        check(b->msr == (AC_MSR_CTS | AC_MSR_DCD | AC_MSR_DSR),
              "PL2303 notification publishes the modem bits for INT 14h 03h AL");
        printf("PL2303 MSR %u %u %u %u %u\n", b->msr,
               (u8)(b->msr_count[0] - b->msr_ack[0]), (u8)(b->msr_count[1] - b->msr_ack[1]),
               (u8)(b->msr_count[2] - b->msr_ack[2]), (u8)(b->msr_count[3] - b->msr_ack[3]));
    } else if (d->vendor == 0x067B) {
        check(b->msr == AC_MSR_CTS && !d->notify.count,
              "PL2303 carries data without borrowing an owned notification pipe");
    }
    if (poll) {
        nreq = 0;
        now += 1000;
        pass();
        check(bridge_request(0xC1, 0x08), "CP210x polls modem status while open");
    }
    b->fe = 0;
    one_pass(index);
    if (poll) {
        nreq = 0;
        now += 1000;
        pass();
        check(!bridge_request(0xC1, 0x08), "CP210x poll stops at close");
    }
}

static void bridge_cases(int off)
{
    static const struct {
        u16 vid, pid, release;
        enum bridge_shape shape;
        unsigned count, exercise;
        const char *line;
    } cases[] = {
        { 0x0403, 0x6001, 0x0400, SINGLE, 1, 1, "FTDI 0403:6001 port 0 (COM1)" },
        { 0x0403, 0x6010, 0x0500, DUAL, 2, 1, "FTDI 0403:6010 port 1 (COM2)" },
        { 0x0403, 0x6011, 0x0800, THREE, 2, 1, "FTDI 0403:6011 port 2\n" },
        { 0x067B, 0x2303, 0x0300, OWN_NOTE, 1, 1, "PL2303 067b:2303 port 0 (COM1)" },
        { 0x067B, 0x2303, 0x0300, BORROW_NOTE, 1, 1, "PL2303 067b:2303 port 1 (COM1)" },
        { 0x067B, 0x2303, 0x0300, SHARED_NOTE, 2, 1, "PL2303 067b:2303 port 2 (COM2)" },
        { 0x0403, 0x6011, 0x0800, FIFTH, 0, 0, NULL },
        { 0x067B, 0x2303, 0x0300, PORT_ZERO, 2, 1, "PL2303 067b:2303 port 1 (COM2)" },
        { 0x067B, 0x2303, 0x0300, STORAGE_ZERO, 2, 1, "PL2303 067b:2303 port 1 (COM1)" },
        { 0x067B, 0x2303, 0x0300, STORAGE_BULK, 2, 1, "PL2303 067b:2303 port 1 (COM1)" },
        { 0x10C4, 0xEA70, 0x0100, DUAL, 2, 1, "CP210x 10c4:ea70 port 1 (COM2)" },
        { 0x1A86, 0x7523, 0x0264, SINGLE, 1, 1, "CH34x 1a86:7523 port 0 (COM1)" },
        { 0x0403, 0x6001, 0x0400, WITH_CDC, 1, 0, "FTDI 0403:6001 port 0 (COM1)" },
        { 0x0403, 0x6001, 0x0400, NO_PAIR, 0, 0, NULL },
        { 0x1234, 0x5678, 0x0100, SINGLE, 0, 0, NULL }
    };
    struct RdcuDev *d = &devs[2];
    struct RdcuDev saved = *d;
    unsigned i, taken, uncertain;
    u8 cfg[9 + 5 * sizeof(bridge_bulk) + sizeof(bridge_notify)];
    u8 serial[] = { 4, 3, 0, 0 };

    /* Run the vendor non-port with no area, so skipping its pre-check
       would log a refusal before ever entering the class. */
    if (!off) {
        d->vendor = 0x0403;
        d->product = 0x6001;
        bridge_desc(d, cfg, NO_PAIR);
        rdcu_ser_area(0);
        i = log_lines;
        RdcuClCbPresentReport(&host, d, &taken, &uncertain);
        check(!taken && !uncertain && log_lines == i, "non-port declines silently before slot admission");
        bridge_desc(d, cfg, SINGLE);
        {
            unsigned opens = pipe_opens;
            RdcuClCbPresentReport(&host, d, &taken, &uncertain);
            check(!taken && !uncertain && pipe_opens == opens,
                  "bridge without a DOS slot declines before opening a pipe");
            unplug(2);
        }
        rdcu_ser_area((u32)&area);
    }
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        enum bridge_shape shape = cases[i].shape;
        unsigned lines = log_lines;
        unsigned opens = pipe_opens;
        int with_storage = shape == STORAGE_ZERO || shape == STORAGE_BULK;
        unsigned first_iface = shape == BORROW_NOTE || shape == SHARED_NOTE || with_storage;
        RDCUCL_DEV *probe = NULL;

        *d = saved;
        serial[2] = (u8)(i + 1);
        d->serial = serial;
        d->vendor = cases[i].vid;
        d->product = cases[i].pid;
        d->release = cases[i].release;
        bridge_desc(d, cfg, shape);
        area.ports[0].com = 1;
        area.ports[1].com = 2;
        waited = 0;
        nreq = 0;
        RdcuClCbPresentReport(&host, d, &taken, &uncertain);
        if (off) {
            check(!taken && !uncertain && log_lines == lines && pipe_opens == opens,
                  "disabled bridge has no class row");
            break;
        }
        if (shape == FIFTH)
            check(!taken && !uncertain && log_lines == lines && pipe_opens == opens &&
                  !area.ports[0].present && !area.ports[1].present,
                  "fifth hardware port declines with DOS slots still free");
        if (shape == SHARED_NOTE)
            check(!uncertain && taken == 2 && area.ports[1].present,
                  "second PL2303 binds with the notification companion owned");
        check(!uncertain && taken == cases[i].count,
              shape == WITH_CDC ? "CDC row declines a bridge's ACM interface" :
              i == 0 ? "FT232 binds its port" : "bridge has the expected number of claims");
        if (cases[i].line) {
            check(log_lines > lines && strstr(last_log, cases[i].line) != NULL &&
                  area.ports[0].present, "bridge logs its family and assigns COM in configuration order");
        } else {
            check(log_lines == lines && pipe_opens == opens, "unknown ids and non-ports decline silently");
        }
        if (shape == THREE || shape == WITH_CDC || shape == NO_PAIR || !cases[i].count) {
            const u8 *unclaimed = cfg + 9 + (shape == FIFTH ? 4 * sizeof(bridge_bulk) :
                                                shape == THREE ? 2 * sizeof(bridge_bulk) :
                                                shape == WITH_CDC ? sizeof(bridge_bulk) : 0);
            check(RdcuClAcBind(&host, d, unclaimed, NULL, 0, &probe) == RDCUCL_OK,
                  "declined interface can still be claimed");
            if (probe) RdcuClAcUnbind(probe);
        }
        if (shape == BORROW_NOTE) {
            check(RdcuClAcBind(&host, d, cfg + 9, NULL, 0, &probe) != RDCUCL_OK,
                  "PL2303 claims its notification companion");
            if (probe) RdcuClAcUnbind(probe);
        }
        if (shape == STORAGE_BULK) {
            AC_FUNC funcs[AC_MAX_FUNCS];
            int n = AcChipFindPorts(AC_FAM_PL2303, d->product, cfg, d->config_len,
                                    funcs, AC_MAX_FUNCS);
            check(n == 2 && funcs[0].DataIf == 0 && funcs[1].DataIf == 1,
                  "serial parser sees both storage and bridge bulk pairs");
            check(!area.ports[1].present, "only the bridge interface gets a COM port");
        }
        if (with_storage) {
            RDCUCL_DEV_INFO info;
            check(storage && RdcuClDevInfo(storage, &info) == RDCUCL_OK &&
                  info.InterfaceMask[0] == 1, "storage keeps interface zero on a bridge device");
        }
#if RDCU_API_V09
        if (i == 0) associated_rx(d);
#endif
        if (cases[i].exercise) {
            bridge_data(d, 0, first_iface, shape == OWN_NOTE || shape == BORROW_NOTE ||
                        shape == SHARED_NOTE || shape == PORT_ZERO);
            if (shape == DUAL || shape == THREE || shape == PORT_ZERO || shape == SHARED_NOTE)
                bridge_data(d, 1, shape == SHARED_NOTE ? 2 : 1, 0);
        }
        unplug(2);
    }
    if (!off) {
        RDCUCL_DEV *probe = NULL;
        d->vendor = 0x1A86;
        d->product = 0x7523;
        bridge_desc(d, cfg, SINGLE);
        fail_bridge_init = 1;
        RdcuClCbPresentReport(&host, d, &taken, &uncertain);
        fail_bridge_init = 0;
        check(!taken && uncertain && !port_of(2) &&
              strstr(last_log, "CH34x 1a86:7523 port 0 attach failed") != NULL,
              "bridge start failure is logged and leaves ownership uncertain");
        check(RdcuClAcBind(&host, d, cfg + 9, NULL, 0, &probe) == RDCUCL_OK,
              "adapter releases the interface after bridge start fails");
        if (probe) RdcuClAcUnbind(probe);
        unplug(2);
    }
    *d = saved;
}

static void stop_and_start(void)
{
    static const u8 ftdi_rx[] = { 0x10, 0x60, 'F' };
#if RDCU_API_V09
    static const u8 cdc_line[] = { 0x00, 0xC2, 1, 0, 0, 0, 7 };
    unsigned long answer;
    u8 removal;
#else
    static const u8 cdc_line[] = { 0x00, 0x4B, 0, 0, 0, 0, 7 };
#endif
    struct RdcuDev saved = devs[0];
    struct rdcu_ser_block *ftdi = &area.ports[0], *cdc = &area.ports[1];
    u8 cfg[80], gen[2];
    u32 tickets[2];
    UCIF_OP flow = { UCOP_FLOW, 0, { 0 } };
    RDCUSR_PORT *p;
    unsigned i;

    devs[0].vendor = 0x0403;
    devs[0].product = 0x6001;
    devs[0].release = 0x0400;
    bridge_desc(&devs[0], cfg, SINGLE);
    cdc->fe = 0;
    cdc->com = 0;
    check(plug(0), "stop starts with FTDI in the first slot");
    cdc->com = 2;
    ftdi->fe = RDCU_SER_OPEN | 2;       /* SPF_FOSSIL in rdcui14.inc */
    check(plug(1), "stop starts with CDC ACM in the second slot");
    cdc->fe = RDCU_SER_OPEN;
    p = port_of(1);
    if (!p || !port_of(0)) return;
    for (i = 0; i < 2; i++) {
        struct rdcu_ser_block *b = &area.ports[i];
        b->baud = 19200;
        b->data = 7;
        b->parity = b->stop = b->brk = b->flow = 0;
        b->seq++;
        gen[i] = b->gen;
    }
    pass();
    check(port_of(0)->Open && p->Open, "stop starts with both sessions open");
#if RDCU_API_V09
    check(serial_rate(1, 115200, &answer) == RDCU_E_OK, "stop starts with an override");
    pass();
#endif
    complete(&devs[0].bulk_in, ftdi_rx, sizeof(ftdi_rx), RDCU_OK);
    complete(&devs[1].bulk_in, "C", 1, RDCU_OK);
    tick();
    check(ftdi->rx_wr != ftdi->rx_rd && cdc->rx_wr != cdc->rx_rd,
          "stop starts with unread bytes in both sessions");
    for (i = 0; i < UC_OPS && RdcuSrControl(p, &flow) == RDCUCL_OK; i++)
        ;
    for (i = 0; i < 2; i++) {
        struct rdcu_ser_block *b = &area.ports[i];
        ((u8 *)&area)[b->tx_off + (b->tx_wr & (RDCU_SER_TX - 1))] = 'T';
        b->tx_wr++;
    }
    cdc->mcr ^= 1;
    request_tx_purge(cdc);
    cdc->purge_rx++;
    cdc->seq++;
    take_request(1);
    pass();
    check(slot.state == RDCU_RQ_TAKEN && rq.status == 0xFFFF &&
          ftdi->tx_wr != ftdi->tx_rd && cdc->tx_wr != cdc->tx_rd,
          "stop starts with unsent bytes in both sessions and a purge owed");

#if RDCU_API_V09
    area.owners[1].removal = 0;
    removal = 0;
    rdcu_ser_stopping(&host, 0);
#endif
    for (i = 0; i < 2; i++) tickets[i] = RdcuClCbAbsent(&host, &devs[i]);
    pass();
    for (i = 0; i < 2; i++) {
        const struct rdcu_ser_block *b = &area.ports[i];
        check(RdcuClCbAbsentDone(&host, tickets[i]) && !port_of(i),
              "stop detaches the class instance");
        check(!b->present && b->gen == (u8)(gen[i] + 1) && !b->msr &&
              b->rx_wr == b->rx_rd && b->tx_wr != b->tx_rd,
              "stop moves the generation once, drops RX and leaves unsent TX counted");
    }
#if RDCU_API_V09
    check(!area.owners[1].ready && area.owners[1].removal == removal,
          "ordinary stop neither establishes readiness nor marks physical removal");
    check(area.owners[0].planned && area.owners[1].planned,
          "actual detach publishes planned stop evidence before final reply");
    check(serial_rate(1, 0, &answer) == RDCU_E_OK && answer == 115200,
          "stop preserves the configured override");
#endif
    check(slot.state == RDCU_RQ_DONE && rq.status == 0xFFFF, "stop finishes the held purge request");
    slot.state = RDCU_RQ_FREE;

    check(plug(1) && cdc->present && !ftdi->present && plug(0) && ftdi->present,
          "restart in reverse order restores both slots");
    check(ftdi->com == 1 && cdc->com == 2 && ftdi->fe == (RDCU_SER_OPEN | 2) &&
          cdc->fe == RDCU_SER_OPEN && ftdi->gen == (u8)(gen[0] + 2) &&
          cdc->gen == (u8)(gen[1] + 2),
          "restart keeps COM numbers and FOSSIL mode and moves each generation");
    nreq = settings_kicks = 0;
#if RDCU_API_V09
    check(area.owners[0].ready && area.owners[1].ready && area.owners[1].removal == removal,
          "restart establishes readiness for the matching identities");
    watch_first_rx = 1;
#endif
    pass();
    check(!(settings_kicks & (UCK_PURGE_TX | UCK_PURGE_RX)),
          "restart first pass issues neither purge");
    /* The pinned FT232BM module encodes 19200 as divisor 156.25. */
    check(bridge_setup(0x40, 4, 7, 0, 0, NULL) &&
          bridge_setup(0x40, 3, 0x809C, 0, 0, NULL) &&
          bridge_setup(0x21, 0x20, 0, 0, sizeof(cdc_line), cdc_line),
          "restart applies each configured line target");
    check(ftdi->tx_rd == ftdi->tx_wr && cdc->tx_rd == cdc->tx_wr &&
          !devs[0].bulk_out.count && !devs[1].bulk_out.count,
          "restart drops the unsent bytes");
    tick();
#if RDCU_API_V09
    check(watch_first_rx == 2, "restarted CDC session reaches the receive edge");
    watch_first_rx = 0;
#endif
    complete(&devs[1].bulk_in, "N", 1, RDCU_OK);
    pass();
    check((u16)(cdc->rx_wr - cdc->rx_rd) == 1 &&
          ((u8 *)&area)[cdc->rx_off + (cdc->rx_rd & (RDCU_SER_RX - 1))] == 'N',
          "new CDC session receives after the old purge");
    unplug(0);
    unplug(1);
#if RDCU_API_V09
    check(!area.owners[1].ready && area.owners[1].removal == 1,
          "physical removal clears readiness and advances the removal marker");
    area.owners[0].removal = 0;
    ftdi->fe = 0;
    check(plug(0), "replacement case has a starting attachment");
    rdcu_ser_stopping(&host, 0);
    unplug(0);
    devs[0].serial = serials[2];
    devs[0].port += 8;
    check(plug(0) && !area.owners[0].ready && area.owners[0].removal == 1,
          "restart with a changed serial marks loss of identity");
    rdcu_ser_stopping(&host, 0);
    unplug(0);
    area.owners[0].removal = 0;
    devs[0].serial = serials[1];
    check(plug(0) && !area.owners[0].ready && area.owners[0].removal == 1,
          "replacement at the stopped topology marks departure");
    unplug(0);
    {
        static const u8 no_interfaces[] = { 9, 2, 9, 0, 0, 1, 0, 0x80, 50 };
        for (i = 0; i < 2; i++) {
            devs[0] = saved;
            check(plug(0), "device-level restart has a starting attachment");
            rdcu_ser_stopping(&host, 0);
            unplug(0);
            area.owners[0].removal = 0;
            devs[0].config = no_interfaces;
            devs[0].config_len = sizeof(no_interfaces);
            if (i == 0) devs[0].vendor = 0x1234;
            plug(0);
            check(area.owners[0].removal && !area.owners[0].ready,
                  i == 0 ? "nonserial replacement marks departure" :
                           "matching device without a usable interface marks departure");
        }
        devs[0] = saved;
    }
    for (i = 0; i < 3; i++) {
        check(plug(0), "unconfirmed restart has a starting attachment");
        rdcu_ser_stopping(&host, 0);
        unplug(0);
        area.owners[0].removal = 0;
        if (i == 0) {
            rdcu_ser_discovery(5000);
            check(!area.owners[0].removal, "a fenced start lacks a discovery window");
        } else if (i == 1) {
            rdcu_ser_restarted(&host, 1);
            now += 4999;
            rdcu_ser_discovery(5000);
            check(!area.owners[0].removal, "discovery is pending before the deadline");
            ++now;
            rdcu_ser_discovery(5000);
            check(area.owners[0].removal, "discovery deadline invalidates an unconfirmed identity");
        } else {
            rdcu_ser_restarted(&host, 0);
            check(area.owners[0].removal, "a failed restart invalidates an unconfirmed identity");
        }
    }
    check(plug(0), "ownership restart starts with an FTDI attachment");
    area.owners[0].gen = ftdi->gen;
    area.owners[0].live = 0x107;
    ftdi->fe = RDCU_SER_OPEN | RDCU_SER_OWNED;
    pass();
    check(port_of(0) && port_of(0)->Open, "COMM attachment opens before restart");
    rdcu_ser_stopping(&host, 0);
    unplug(0);
    check(plug(0) && area.owners[0].ready, "owned attachment returns with ready evidence");
    pass();
    check(port_of(0) && !port_of(0)->Open, "worker cannot reopen an ended COMM attachment");
    area.owners[0].live = 0;
    ftdi->fe = 0;
    unplug(0);
#endif
    devs[0] = saved;
    ftdi->fe = cdc->fe = 0;
}

static void probe_done(RDCUCL_XFER *x)
{
    unsigned *done = x->Context;
    ++*done;
}

/* Submit directly through the binding so recovery is observable even
   when the serial core has no open session or is no longer scheduled. */
static int bulk_in_released(RDCUSR_PORT *p, struct RdcuPipe *pipe)
{
    RDCUCL_XFER x = { 0 };
    unsigned done = 0;
    u8 buffer[8];

    x.Pipe = p->InPipe;
    x.Buffer = buffer;
    x.Length = sizeof(buffer);
    x.Complete = probe_done;
    x.Context = &done;
    if (RdcuClXferSubmit(&x) != RDCUCL_OK) return 0;
    complete(pipe, buffer, 0, RDCU_OK);
    return done == 1;
}

static void open_held(void)
{
    struct rdcu_ser_block *b = &area.ports[1];

    b->fe = RDCU_SER_OPEN;
    /* Publish a new settings sequence while the first pass is parked. */
    publish_on_park = 1;
    pass();
    publish_on_park = 0;
    check(port_of(1)->Open && rdcu_ser_model_gates(1) == 3 &&
          !devs[1].bulk_in.count, "new settings keep the first open held across passes");
}

#if RDCU_API_V09
static void owned_busy_reopen(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct rdcu_ser_owner *o = &area.owners[1];
    RDCUSR_PORT *p;
    unsigned i;

    check(plug(1), "owned re-open binds CDC");
    p = port_of(1);
    if (!p) return;
    b->baud = 9600;
    b->data = 8;
    b->parity = b->stop = b->flow = b->brk = 0;
    b->mcr = 3;
    b->fe = RDCU_SER_OPEN | RDCU_SER_OWNED;
    o->control = 1;
    b->reset++;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(p->Open && (o->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED) &&
          devs[1].bulk_in.count, "owned open posts an IN transfer");

    defer_old_in_cancel = 1;
    b->fe = b->mcr = 0;
    o->control = 0;
    b->reset++;
    b->seq++;
    for (i = 0; i < 8 && b->reset_ack != b->reset; i++) pass();
    check(b->reset_ack == b->reset && b->done_seq == b->seq &&
          devs[1].bulk_in.count && !o->gates,
          "owned close publishes with cancellation outstanding");

    b->fe = RDCU_SER_OPEN | RDCU_SER_OWNED;
    b->mcr = 3;
    o->control = 1;
    b->reset++;
    b->seq++;
    rdcu_work_wake = 0;
    pass();
    check(open_status == RDCUSR_E_BUSY && b->reset_ack != b->reset,
          "first owned re-open meets the class cancellation");
    check(!o->gates, "busy owned re-open leaves owner gates clear");
    check(rdcu_work_wake, "busy owned re-open wakes the worker");

    defer_old_in_cancel = 0;
    for (i = 0; i < 8; i++) pass();
    check(open_status == RDCUCL_OK && p->Open && b->reset_ack == b->reset &&
          b->done_seq == b->seq && o->gates == RDCU_SERXFER_GATE_INITIAL_RELEASED,
          "owned re-open retries and applies the new snapshot");
    unplug(1);
}
#endif

static void receive_hold_exits(void)
{
    static const long rejected[] = { RDCUSR_E_BUSY, RDCUCL_E_GONE, RDCUCL_E_PARAM };
    struct rdcu_ser_block *b = &area.ports[1];
    RDCUSR_PORT *p;
    unsigned i, opens;

    check(plug(1), "receive hold cases bind the CDC function");
    p = port_of(1);
    if (!p) return;
    b->baud = 9600;
    b->data = 8;
    b->parity = b->stop = b->flow = b->brk = 0;
    b->fe = RDCU_SER_OPEN;
    for (i = 0; i < sizeof(rejected) / sizeof(rejected[0]); i++) {
        /* Exercise the pinned core's own status paths. Invalid callback
           size is injected at the open boundary for the PARAM case. */
#if RDCU_API_V09
        b->fe |= RDCU_SER_OWNED;
        b->reset++;
        b->seq++;
#endif
        p->RunActive = i == 0;
        p->Gone = i == 1;
        param_open = i == 2;
        pass();
        p->RunActive = p->Gone = param_open = 0;
        check(open_status == rejected[i] && !p->Open, "core returns the requested open failure");
        check(!rdcu_ser_model_gates(1) && bulk_in_released(p, &devs[1].bulk_in),
              i == 0 ? "BUSY open clears both gates and the adapter hold" :
              i == 1 ? "GONE open clears both gates and the adapter hold" :
                       "PARAM open clears both gates and the adapter hold");
#if RDCU_API_V09
        if (i) {
            check(b->reset_ack == b->reset && b->done_seq == b->seq &&
                  area.owners[1].gates == RDCU_SERXFER_GATE_SETTINGS_FAILED,
                  "hard class-open refusal settles the reset with the failure gate");
            b->seq++;
            pass();
            check(!p->Open && b->done_seq == b->seq && open_status == rejected[i],
                  "a hard failure stays latched until a new reset");
        }
#endif
    }
    b->fe = RDCU_SER_OPEN;

    open_held();
    b->fe = 0;
    pass();
    check(!p->Open && !rdcu_ser_model_gates(1) && bulk_in_released(p, &devs[1].bulk_in),
          "close before settings release clears both gates and the adapter hold");

    open_held();
    opens = pipe_opens;
    held_reset = 1;
    check(RdcuClChReset(p->Host, RDCUCL_RESET_PORT) == RDCUCL_OK &&
          pipe_opens > opens && p->Open, "in-place reset recreates the held session's pipes");
    held_reset = 0;
    tick();
    check(rdcu_ser_model_gates(1) == 3 && !devs[1].bulk_in.count &&
          !bulk_in_released(p, &devs[1].bulk_in), "reset keeps bulk IN held until settings finish");
    pass();
    tick();
    check(!rdcu_ser_model_gates(1) && devs[1].bulk_in.count,
          "settings release bulk IN after reset");
    b->fe = 0;
    pass();

    open_held();
    unplug(1);
    check(!rdcu_ser_model_gates(1) && !port_of(1), "removal while held clears the local gates");
    check(plug(1), "CDC returns after removal while held");
    p = port_of(1);
    if (!p) return;
    check(bulk_in_released(p, &devs[1].bulk_in), "the replacement binding starts with bulk IN clear");

    timeout_line = 1;
    pass();
    tick();
    check(line_timeouts == 1 && !timeout_line && line_elapsed >= 1000 && !devs[1].ep0.count,
          "first line request reaches its EP0 timeout and is cancelled");
    check(!rdcu_ser_model_gates(1) && devs[1].bulk_in.count,
          "initial control timeout releases both gates and retries bulk IN");
    b->fe = 0;
    pass();
    unplug(1);
}

static void absent_during_reset(RDCU_DEV *d)
{
    struct rdcu_ser_block *b = &area.ports[1];

    /* A cycle's absence comes before the class's reset entry returns. */
    detach_ticket = RdcuClCbAbsent(&host, d);
    check(!b->present && detach_ticket && !RdcuClCbAbsentDone(&host, detach_ticket),
          "Leaving publishes absence before the reset allows Gone");
    b->fe = 0;                         /* Only the owed core session now reserves the slot. */
    decline(2, "an owed detach still holds its slot");
    (void)RdcuClCbAbsent(&host, &devs[2]);
}

static void detach_owed(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    RDCUCL_HOST *h = NULL;

    /* Occupy the other slot so a new arrival must try the one left owed. */
    check(plug(1) && plug(0), "detach owed starts with both slots bound");
    b->fe = RDCU_SER_OPEN;
    pass();
    while ((h = RdcuClChNext(&RdcuSrClass, h)) != NULL && RdcuClChDev(h) != &devs[1])
        ;
    lose_on_reset = 1;
    check(h && RdcuClChReset(h, RDCUCL_RESET_CYCLE) == RDCUCL_OK,
          "absence arrived in the class reset");
    lose_on_reset = 0;
    pass();
    check(detach_ticket && RdcuClCbAbsentDone(&host, detach_ticket), "Gone releases the owed detach");
    check(plug(2) && b->present, "the slot is available after Gone");
    unplug(2);
    unplug(0);
}

static void lost_controller(void)
{
    unsigned i, taken, uncertain, before;
    u8 gen[2];
    RDCUSR_PORT *p[2];

    /* Use both ports of one FTDI device to exercise every slot in the walk. */
    u8 cfg[80];
    devs[2].vendor = 0x0403;
    devs[2].product = 0x6010;
    devs[2].release = 0x0500;
    bridge_desc(&devs[2], cfg, DUAL);
    check(RdcuClCbPresentReport(&host, &devs[2], &taken, &uncertain) == RDCU_OK &&
          taken == 2 && !uncertain, "lost controller starts with a dual FTDI device");
    for (i = 0; i < 2; i++) {
        area.ports[i].fe = RDCU_SER_OPEN;
        gen[i] = area.ports[i].gen;
    }
    /* Leave the receive pumps due with no accepted reads. */
    refuse_in = 1;
    pass();
    before = submits;
    tick();
    check(submits > before, "the live serial tick tries the waiting receive pumps");
    refuse_in = 0;
    for (i = 0; i < 2; i++) {
        RDCUCL_HOST *h = RdcuClChNext(&RdcuSrClass, NULL);
        RDCUSR_PORT_INFO info;
        if (i && h) h = RdcuClChNext(&RdcuSrClass, h);
        p[i] = h && RdcuSrPortInfo(RdcuClChInst(h), 0, &info) == RDCUCL_OK ? info.Port : NULL;
        check(p[i] && p[i]->Open, "lost device has an open session on each port");
        /* Leave deferred work due on both instances at the stop. */
        if (h) RdcuClTimerAt(h, 0);
    }
    if (!p[0] || !p[1]) {
        unplug(2);
        return;
    }
    /* Close and reopen, keeping the first settings pass pending on both. */
    for (i = 0; i < 2; i++) area.ports[i].fe = 0;
    pass();
    for (i = 0; i < 2; i++) area.ports[i].fe = RDCU_SER_OPEN;
    publish_on_park = 1;
    pass();
    publish_on_park = 0;
    check(rdcu_ser_model_gates(0) == 3 && rdcu_ser_model_gates(1) == 3,
          "both sessions have an initial hold at the stuck stop");
    host.cancel = RDCU_CANCEL_STOPPING;
    rdcu_ser_lost_host(&host);
    rdcu_ser_lost_host(&host);
    for (i = 0; i < 2; i++) {
        struct rdcu_ser_block *b = &area.ports[i];
        check(!b->present && b->gen == (u8)(gen[i] + 1) && !b->msr,
              "lost device moves each generation once and drops modem status");
        b->mcr ^= 1;
        b->seq++;
        b->purge_rx++;
    }
    before = submits;
    tick();
    check(submits == before, "lost serial tick issues no new lower-edge submits");
    settings_kicks = 0;
    pass();
    for (i = 0; i < 2; i++) {
        struct rdcu_ser_block *b = &area.ports[i];
        check(b->done_seq != b->seq && !settings_kicks && p[i] && p[i]->Open,
              "lost slot gets no pass and keeps its open core session");
        b->fe = 0;
    }
    host.cancel = RDCU_CANCEL_NONE;
    decline(1, "lost slots stay reserved for the run");
    unplug(1);
    for (i = 0; i < 2; i++) {
        struct RdcuPipe *in = p[i]->Func.BulkIn == 0x84 ? &devs[2].other_in : &devs[2].bulk_in;
        check(!rdcu_ser_model_gates(i) && bulk_in_released(p[i], in),
              "quiesce clears both gates and the holds on the retained bindings");
    }
    /* Release the model's resources after checking the keep. */
    unplug(2);
}

struct quiesce_counts {
    unsigned work, deferred;
};

static struct quiesce_counts quiesce_counts[2];
static RDCU_DEV quiesce_devs[2];

static RDCUCL_STATUS quiesce_attach(RDCUCL_HOST *h, RDCUCL_DEV *dev, ULONG iface,
                                    RDCUCL_INST **inst)
{
    (void)dev;
    (void)iface;
    *inst = (RDCUCL_INST *)&quiesce_counts[RdcuClChDev(h) == &quiesce_devs[1]];
    return RDCUCL_OK;
}

static void quiesce_detach(RDCUCL_INST *inst) { (void)inst; }

static ULONG quiesce_work(RDCUCL_INST *inst, ULONG *not_before)
{
    (void)not_before;
    ((struct quiesce_counts *)inst)->work++;
    return RDCUCL_WORK_IDLE;
}

static void quiesce_deferred(RDCUCL_INST *inst)
{
    ((struct quiesce_counts *)inst)->deferred++;
}

static void quiesced_class(void)
{
    static const RDCUCL_CLASS cls = {
        RDCUCL_CONTRACT_VERSION, "quiesce model", NULL, 0, NULL, 0,
        quiesce_attach, quiesce_detach, quiesce_work, quiesce_deferred,
        NULL, NULL, NULL, NULL, NULL
    };
    RDCUCL_HOST *instances[2];
    unsigned i;

    check(host.cancel == RDCU_CANCEL_NONE && other_host.cancel == RDCU_CANCEL_NONE,
          "class quiesce starts with both cancel words clear");
    for (i = 0; i < 2; i++) {
        RDCUCL_STATUS s = RdcuClChAttach(&cls, 0, i ? &other_host : &host,
                                        &quiesce_devs[i], config + 9, config + sizeof(config),
                                        &instances[i]);
        check(s == RDCUCL_OK && instances[i], "attach a class quiesce instance");
        if (instances[i]) RdcuClTimerAt(instances[i], 0);
    }

    if (instances[0]) RdcuClChQuiesce(instances[0]);
    RdcuClChService(&cls);
    check(!quiesce_counts[0].work, "quiesced instance skips Work with cancel clear");
    check(quiesce_counts[1].work == 1, "healthy instance still runs Work");
    RdcuClChTick(&cls);
    check(!quiesce_counts[0].deferred, "quiesced instance skips Deferred with a timer due");
    check(quiesce_counts[1].deferred == 1, "healthy instance still runs Deferred");

    for (i = 0; i < 2; i++) RdcuClChDetach(&cls, &quiesce_devs[i]);
}

#if RDCU_API_V09
extern void rdcu_ser_poll(volatile u32 *poll);

static void replaced_user_room(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct rdcu_ser_owner *o = &area.owners[1];
    struct RdcuPipe *out = &devs[1].bulk_out;
    unsigned i;

    b->fe |= RDCU_SER_OWNED;
    b->rx_rd = b->rx_wr;
    o->control = 1;
    o->dcb_flow = 2;
    o->xon = 0x11;
    o->xoff = 0x13;
    o->xon_lim = o->xoff_lim = 8;
    o->user_capacity = o->user_free = 16;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(b->done_seq == b->seq && !out->count,
          "USER flow begins with a settled empty queue");

    o->user_capacity = o->user_free = 2;
    pass();
    tick();
    check(!out->count, "small empty USER queue does not send XOFF");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
    o->user_free = 1;
    pass();
    tick();
    check(out->count == 1 && *(u8 *)out->queued[0]->Buffer == 0x13,
          "small USER queue throttles when its bounded free limit is reached");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
    pass();
    tick();
    check(!out->count, "small USER queue stays throttled above the bounded release limit");
    if (out->count) complete(out, NULL, 1, RDCU_OK);
    o->user_free = 2;
    pass();
    tick();
    check(out->count == 1 && *(u8 *)out->queued[0]->Buffer == 0x11,
          "draining the small USER queue sends XON");
    if (out->count) complete(out, NULL, 1, RDCU_OK);

    b->fe &= ~RDCU_SER_OWNED;
    o->control = o->dcb_flow = 0;
    o->user_capacity = o->user_free = 0;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
}

static void manual_xon(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct rdcu_ser_owner *o = &area.owners[1];
    struct RdcuPipe *out = &devs[1].bulk_out;
    u8 *ring = (u8 *)&area + b->tx_off;
    unsigned i, both;

    b->fe |= RDCU_SER_OWNED;
    o->control = o->dcb_flow = 1;
    o->xon = 0x11;
    o->xoff = 0x13;
    for (both = 0; both < 2; both++) {
        o->manual = both ? RDCU_SERXFER_MANUAL_SETXOFF : 0;
        b->seq++;
        for (i = 0; i < 8; i++) pass();
        complete(&devs[1].bulk_in, "\x13", 1, RDCU_OK);
        pass();
        ring[b->tx_wr & (RDCU_SER_TX - 1)] = 0x5A;
        ++b->tx_wr;
        for (i = 0; i < 8; i++) pass();
        check(!out->count && b->done_seq == b->seq &&
              o->flow & RDCU_SERXFER_FLOW_REMOTE_HOLD &&
              !(o->flow & RDCU_SERXFER_FLOW_MANUAL_HOLD) == !both,
              "a peer XOFF holds the owned port's output");
        o->manual = RDCU_SERXFER_MANUAL_SETXON;
        b->seq++;
        for (i = 0; i < 8; i++) pass();
        check(out->count == 1 && *(u8 *)out->queued[0]->Buffer == 0x5A &&
              !(o->flow & (RDCU_SERXFER_FLOW_REMOTE_HOLD | RDCU_SERXFER_FLOW_MANUAL_HOLD)),
              "SETXON releases a peer XOFF");
        if (!out->count) complete(&devs[1].bulk_in, "\x11", 1, RDCU_OK);
        for (i = 0; i < 8; i++) pass();
        if (out->count) complete(out, NULL, 1, RDCU_OK);
        for (i = 0; i < 8; i++) pass();
    }
    b->fe &= ~RDCU_SER_OWNED;
    o->control = o->dcb_flow = o->manual = 0;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
}

static void ownership_reset(void)
{
    struct rdcu_ser_block *b = &area.ports[1];
    struct rdcu_ser_owner *o = &area.owners[1];
    RDCUSR_PORT *p = port_of(1);
    u8 *ring = (u8 *)&area + b->tx_off;
    u16 reset, seq, tx_end;
    u8 tx, rx;
    unsigned i, refusal_lines;
    char refusal[160];

    volatile u32 poll = 0x00030000UL;

    const u8 saved_com = area.ports[0].com, saved_present = area.ports[0].present;
    const UCIF_OP op = { UCOP_FLOW, 0, { 0 } };

    rx_purge_on_park = p;
    b->mcr ^= 1;
    b->seq++;
    pass();
    check(!rx_purge_on_park, "RX purge publication interrupts a parked settings turn");
    pass();
    check(b->applied_rx == b->purge_rx, "next settings turn applies the published RX purge");

    area.ports[0].com = 3;
    area.ports[0].present = 1;
    rdcu_ser_poll(&poll);
    tick();
    check(poll == 0x00030000UL, "a tick without a serial pass preserves both wakes");
    pass();
    check((poll & 0xFF000000UL) == 0x02000000UL,
          "the poll echoes the attached port whose serial pass ran");
    rdcu_ser_poll(NULL);
    /* A critical error's idle poll leaves serial work where it is: the
       same port whose pass just echoed is due again and echoes nothing,
       and its queued settings stay unapplied until an ordinary pass. */
    poll = RDCU_SER_POLL_HELD | 0x00020000UL;
    b->seq++;
    rdcu_ser_poll(&poll);
    pass();
    check(poll == (RDCU_SER_POLL_HELD | 0x00020000UL),
          "a held poll runs no serial pass and echoes nothing");
    check(b->done_seq != b->seq, "a held poll leaves queued serial work pending");
    rdcu_ser_poll(NULL);
    pass();
    check(b->done_seq == b->seq, "the next pass takes the work a held poll left");
    area.ports[0].com = saved_com;
    area.ports[0].present = saved_present;

    b->fe |= RDCU_SER_OWNED;
    b->mcr ^= 1;
    for (i = 0; i < UC_OPS && RdcuSrControl(p, &op) == RDCUCL_OK; i++)
        ;
    check(p->OpCount >= UC_OPS - UC_OPS_RESERVED, "modem change starts with a full queue");
    poll = 0x00020000UL;
    rdcu_ser_poll(&poll);
    pass();
    check(poll == 0x00020000UL, "full control queue preserves the deferred modem wake");
    rdcu_ser_poll(NULL);
    b->mcr ^= 1;
    b->fe &= ~RDCU_SER_OWNED;

    /* These turns park on controls, the resume and the close. */
    waited = 0;
    /* Take over a live DOS session that halted its transmitter and still
       owes the peer an XON. A byte written after the boundary waits. */
    b->tx_busy |= RDCU_SER_TX_HALTED;
    rdcu_ser_model_xoff(1);
    b->flow = b->brk = 0;
    b->mcr = 3;
    b->fe = RDCU_SER_OPEN | RDCU_SER_OWNED;
    b->rx_rd = b->rx_wr;
    request_tx_purge(b);
    ring[b->tx_wr & (RDCU_SER_TX - 1)] = 0x55;
    b->tx_wr++;
    b->reset++;
    b->seq++;
    /* Exercise the reset gate before an RX purge also blocks the callback. */
    check(!p->Cb.RxData(p->Cb.Context, RDCUSR_RUN_DEFERRED, (const unsigned char *)"X", 1),
          "ownership reset gates old RX before snapshot");
    b->purge_rx++;
    defer_old_in_cancel = 1;
    pass();
    check(devs[1].bulk_out.count == 1 && devs[1].bulk_out.queued[0]->Length == 1 &&
          *(u8 *)devs[1].bulk_out.queued[0]->Buffer == 0x11,
          "open reset sends only the XON owed to the old peer");
    check(b->reset_ack != b->reset && !(o->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED) &&
          !(b->tx_busy & RDCU_SER_TX_HALTED),
          "open reset waits for the resume and clears the old TX halt");
    if (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, 1, RDCU_OK);
    pass();
    check(devs[1].bulk_in.count != 0 && b->reset_ack == b->reset,
          "reset fixture retains an old IN across acknowledgement");
    if (devs[1].bulk_in.count)
        complete(&devs[1].bulk_in, "X", 1, RDCU_OK);
    defer_old_in_cancel = 0;
    tick();
    check(b->rx_wr == b->rx_rd, "old IN completion cannot enter the new RX ring");
    for (i = 0; i < 8; i++) pass();
    check(b->reset_ack == b->reset && b->done_seq == b->seq &&
          b->applied_tx == b->purge_tx && b->applied_rx == b->purge_rx,
          "ownership reset applies the captured settings and both purges");
    check(o->gates == RDCU_SERXFER_GATE_INITIAL_RELEASED && !rdcu_ser_model_gates(1) &&
          devs[1].bulk_out.count == 1 && *(u8 *)devs[1].bulk_out.queued[0]->Buffer == 0x55,
          "the image publishes the gate release after the class work");
    if (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, 1, RDCU_OK);
    pass();

    {
        u8 dos_error = b->lsr_count[0], dos_cts = b->msr_count[0];
        u8 error = o->mirror[0] = o->channels[0];
        u8 cts = o->mirror[4] = o->channels[4];

        /* SerialState carries aggregate notices independently of RxData. */
        for (i = 0; i < 256; i++)
            p->Cb.SerialState(p->Cb.Context, RDCUSR_RUN_DEFERRED,
                              AC_SS_OVERRUN | (i & 1 ? 0 : AC_SS_NOCTS));
        check(o->channels[0] == (u8)(error + 1) && o->channels[4] == (u8)(cts + 1) &&
              b->lsr_count[0] == dos_error && b->msr_count[0] == dos_cts,
              "256 COMM overruns and CTS changes stay pending in their own bank");
        o->mirror[4] = o->channels[4];
        p->Cb.SerialState(p->Cb.Context, RDCUSR_RUN_DEFERRED, AC_SS_OVERRUN | AC_SS_NOCTS);
        check(o->channels[0] == (u8)(error + 1) && o->channels[4] == (u8)(cts + 2),
              "a COMM CTS acknowledgement rearms only the modem channel");
        p->Cb.SerialState(p->Cb.Context, RDCUSR_RUN_DEFERRED, p->Chip.LastState);
    }

    /* A newer take publishes its reset while the old one is parked on
       its modem control. Each turn retires only its own boundary. The
       halt is the old session's even when no resume is owed. */
    b->tx_busy |= RDCU_SER_TX_HALTED;
    b->mcr = 1;
    request_tx_purge(b);
    b->purge_rx++;
    b->reset++;
    b->seq++;
    reset = b->reset;
    seq = b->seq;
    tx = b->purge_tx;
    rx = b->purge_rx;
    tx_end = b->tx_purge_end;
    retake_on_park = 1;
    pass();
    check(!retake_on_park, "open reset parks on its control");
    check(!(b->tx_busy & RDCU_SER_TX_HALTED), "open reset clears the old TX halt");
    check(b->reset_ack == reset && b->done_seq == seq &&
          b->applied_tx == tx && b->applied_rx == rx,
          "parked open reset retires exactly its captured boundary");
    check(b->reset == (u16)(reset + 1) && b->seq == (u16)(seq + 1) &&
          b->purge_tx == (u8)(tx + 1) && b->purge_rx == (u8)(rx + 1) &&
          rdcu_ser_model_gates(1) && !(o->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED),
          "newer reset keeps both gates held after the older turn");
    for (i = 0; i < 8; i++) pass();
    check(b->reset_ack == b->reset && b->done_seq == b->seq &&
          b->applied_tx == b->purge_tx && b->applied_rx == b->purge_rx &&
          b->tx_rd == (u16)(tx_end + 1) && o->gates == RDCU_SERXFER_GATE_INITIAL_RELEASED,
          "newer reset applies its own boundary and retains post-boundary TX");
    while (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, 1, RDCU_OK);
    pass();

    /* A line coding the device declines still completes the reset. */
    b->baud = 19200;
    b->reset++;
    b->seq++;
    stall_line = 1;
    for (i = 0; i < 8; i++) pass();
    check(!stall_line && b->reset_ack == b->reset && b->done_seq == b->seq &&
          o->gates == RDCU_SERXFER_GATE_INITIAL_RELEASED && !rdcu_ser_model_gates(1),
          "declined line coding completes the reset with the gates released");

    /* A refused line completes with the failure bit and stays gated. */
    now += 1000;
    refusal_lines = log_lines;
    b->data = 4;
    b->reset++;
    b->seq++;
    request_tx_purge(b);
    ring[b->tx_wr & (RDCU_SER_TX - 1)] = 0x66;
    b->tx_wr++;
    for (i = 0; i < 8; i++) pass();
    check(b->reset_ack == b->reset && b->done_seq == b->seq &&
          o->gates == RDCU_SERXFER_GATE_SETTINGS_FAILED && rdcu_ser_model_gates(1),
          "refused initialization completes with the failure bit and keeps the gates");
    check(!devs[1].bulk_out.count && b->tx_rd != b->tx_wr, "refused initialization sends no TX");
    sprintf(refusal, "dos: serial: settings refused: step set-state result %ld baud 19200 bits 4 parity %u stop %u modem %02x flow %02x\n",
            (long)AC_IE_BYTESIZE, (unsigned)b->parity, (unsigned)b->stop,
            (unsigned)b->mcr & 3, (unsigned)b->flow);
    check(log_lines == refusal_lines + 1 && !strcmp(last_log, refusal),
          "one settings refusal line contains the rejected snapshot");
    b->data = 3;
    b->reset++;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(o->gates == RDCU_SERXFER_GATE_SETTINGS_FAILED && log_lines == refusal_lines + 1,
          "another settings refusal within a second leaves the log count unchanged");
    now += 1000;
    b->data = 4;
    b->reset++;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(o->gates == RDCU_SERXFER_GATE_SETTINGS_FAILED && log_lines == refusal_lines + 2 &&
          !strcmp(last_log, refusal), "a new refusal logs again after the interval");
    b->data = 8;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(b->done_seq == b->seq && o->gates == RDCU_SERXFER_GATE_INITIAL_RELEASED &&
          !rdcu_ser_model_gates(1) && devs[1].bulk_out.count == 1 &&
          *(u8 *)devs[1].bulk_out.queued[0]->Buffer == 0x66,
          "valid settings after a failure release the gates");
    while (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, 1, RDCU_OK);
    pass();
    /* A refused snapshot asked again is asked of the device again, and one
       with the settings it still has too. */
    b->data = 4;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(b->done_seq == b->seq && (o->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED),
          "a refused snapshot completes with the failure bit");
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(b->done_seq == b->seq && (o->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED),
          "refused settings asked again without a reset are refused again");
    b->data = 8;
    b->seq++;
    for (i = 0; i < 8; i++) pass();
    check(b->done_seq == b->seq && !(o->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED),
          "the settings the device has clear the failure bit");

    /* Release straight to closed DOS with a halted transmitter and an
       owed XON, while a new take arrives during the parked close. */
    b->tx_busy |= RDCU_SER_TX_HALTED;
    rdcu_ser_model_xoff(1);
    b->fe = 0;
    b->mcr = 0;
    b->rx_rd = b->rx_wr;
    request_tx_purge(b);
    b->purge_rx++;
    b->reset++;
    b->seq++;
    reset = b->reset;
    seq = b->seq;
    tx = b->purge_tx;
    rx = b->purge_rx;
    tx_end = b->tx_purge_end;
    o->tx_core = 1;
    o->tx_flight = 2;
    o->tx_end = 3;
    o->flow = RDCU_SERXFER_FLOW_REMOTE_HOLD | RDCU_SERXFER_FLOW_TX_HALTED;
    pass();
    check(!o->tx_core && !o->tx_flight && !o->tx_end && !o->flow,
          "closed release clears the old TX counts and flow at the reset snapshot");
    /* A purge cancel can end the first copy; the resume is sent again. */
    for (i = 0; i < 4 && !devs[1].bulk_out.count; i++) pass();
    check(p->Open && devs[1].bulk_out.count == 1 && devs[1].bulk_out.queued[0]->Length == 1 &&
          *(u8 *)devs[1].bulk_out.queued[0]->Buffer == 0x11 && b->reset_ack != reset,
          "closed release sends the owed XON before closing");
    retake_on_park = 1;
    if (devs[1].bulk_out.count) complete(&devs[1].bulk_out, NULL, 1, RDCU_OK);
    pass();
    check(!retake_on_park, "release fixture parks the worker");
    check(b->reset_ack == reset && b->done_seq == seq &&
          b->applied_tx == tx && b->applied_rx == rx && b->tx_rd == tx_end,
          "closed release retires exactly its captured boundary");
    check(!(b->tx_busy & RDCU_SER_TX_HALTED), "closed release clears the old TX halt");
    check(b->reset == (u16)(reset + 1) && b->seq == (u16)(seq + 1) &&
          b->purge_tx == (u8)(tx + 1) && b->purge_rx == (u8)(rx + 1) &&
          b->tx_wr == (u16)(tx_end + 2), "replacement publication survives the parked close turn");
    for (i = 0; i < 8; i++) pass();
    check(p->Open && b->reset_ack == b->reset && b->done_seq == b->seq &&
          b->applied_tx == b->purge_tx && b->applied_rx == b->purge_rx &&
          b->tx_rd == (u16)(tx_end + 1), "new open applies its own boundary and retains post-boundary TX");
}
#endif

#if RDCU_API_V09
/* The pinned class supplies the FTDI payload, aggregate event and retry
   offset. Exercise the DOS extension at that callback boundary. */
static void attributed_state(void *ctx, unsigned long run, unsigned short state)
{
    unsigned short errors = state & (AC_SS_OVERRUN | AC_SS_PARITY | AC_SS_FRAMING | AC_SS_BREAK);

    if (associated_pending && errors) {
        struct rdcu_ser_owner *o = &area.owners[0];
        struct rdcu_ser_block *b = &area.ports[0];
        int owned = (b->fe & RDCU_SER_OWNED) != 0;
        u8 before = owned ? o->channels[1] : b->lsr_count[1];
        u8 ack = owned ? o->mirror[1] : b->lsr_ack[1];

        associated_pending = 0;
        ++occurrence;
        span_status = errors;
        span_transfer = &span_port->In[span_port->RxOrder[span_port->RxHead]];
        model_rx.associated(ctx, run, occurrence, errors);
        check((owned ? o->channels[1] : b->lsr_count[1]) == (u8)(before + (before == ack)),
              "associated state latches before any payload admission");
        state &= ~errors;
    }
    model_rx.base.SerialState(ctx, run, state);
}

static unsigned long attributed_data(void *ctx, unsigned long run,
                                     const unsigned char *data, unsigned long len)
{
    unsigned long offset = span_port->RxInUse->Offset;
    check(!associated_pending, "associated state arrives before the class payload");
    if (span_transfer == span_port->RxInUse)
        return model_rx.span(ctx, run, data, len, occurrence, offset, span_status);
    return model_rx.base.RxData(ctx, run, data, len);
}

void rdcu_ser_model_span(unsigned long id, unsigned long offset, unsigned long len)
{
    ++span_calls;
    check(expecting_span && id == expected_id && offset == expected_offset && len == expected_length,
          "span callback gets exact occurrence, offset and length");
    expecting_span = 0;
}

void rdcu_ser_model_rx_published(unsigned int port, u16 before, u16 after)
{
    const struct rdcu_ser_block *b = &area.ports[port];
    unsigned i, n;

    if (!publish_data || before == after) return;
    ++publications;
    n = strlen(publish_data);
    check(port == publish_port && after == b->rx_wr && (u16)(after - before) == n,
          "RXWR publishes exactly the admitted payload");
    for (i = 0; i < n; i++) {
        unsigned slot = (before + i) & (RDCU_SER_RX - 1);
        check(((const u8 *)&area)[b->rx_off + slot] == (u8)publish_data[i] &&
              rx_slots[port][slot] == publish_status,
              "RXWR publishes after the data and status pair");
    }
}

static void expect_span(unsigned long id, unsigned long offset, unsigned long len,
                        const char *data)
{
    expected_id = id;
    expected_offset = offset;
    expected_length = len;
    expecting_span = 1;
    publish_data = data;
    publish_status = 0x86;
    publications = 0;
}

static void finish_span(void)
{
    check(!expecting_span, "the class delivered the expected span");
    check(publications == (publish_data != NULL), "the span publishes only new ring bytes");
    publish_data = NULL;
}

static const u8 attributed_packet[] = { 0x10, 0x0c, 'A', 'B', 'C' };

static void partial_ftdi(struct RdcuDev *d, struct rdcu_ser_block *b, unsigned long id)
{
    b->rx_rd = b->rx_wr - RDCU_SER_RX + 1;
    expect_span(id, 0, 3, "A");
    associated_pending = 1;
    complete(&d->bulk_in, attributed_packet, sizeof(attributed_packet), RDCU_OK);
    tick();
    finish_span();
    check(span_port->RxCount == 1 && span_port->In[span_port->RxOrder[span_port->RxHead]].Offset == 1,
          "the class holds a partially admitted FTDI span");
}

static int slots_clear(unsigned port)
{
    unsigned i;
    for (i = 0; i < RDCU_SER_RX; i++)
        if (rx_slots[port][i]) return 0;
    return 1;
}

static void associated_rx(struct RdcuDev *d)
{
    static const u8 plain[] = { 0x10, 0, 'Z' };
    static const u8 filtered[] = { 0x10, 0x0c, 'D', 0x13, 'F' };
    struct rdcu_ser_block *b = &area.ports[0];
    struct rdcu_ser_owner *o = &area.owners[0];
    RDCUSR_PORT *p = port_of(2);
    unsigned i, prior;
    u8 parity, frame, overrun;

    if (!p || !b->present) return;
    check(area.flags & RDCU_SER_STATUS_CAP, "image advertises the extended callback at INIT");
    b->fe = RDCU_SER_OPEN;
    for (i = 0; i < 8; ++i) pass();
#ifdef UCIF_CALLBACKS_BASE_SIZE
    check(p->Open && !span_port && p->Cb.Size == UCIF_CALLBACKS_BASE_SIZE &&
          !p->Cb.RxAssociatedState && !p->Cb.RxDataSpan,
          "open without a sideband passes the base size and clears both extension pointers");
#else
    check(p->Open && !span_port && p->Cb.Size == sizeof(UCIF_CALLBACKS),
          "open without a sideband passes the base table");
#endif
    b->fe = 0;
    for (i = 0; i < 8; ++i) pass();
    area.rx_status_seg = 0x3300;
    b->fe = RDCU_SER_OPEN;
    for (i = 0; i < 8; ++i) pass();
    check(span_port == p && model_rx.associated && model_rx.span,
          "reserved sideband opts in by callback size");
    if (span_port != p || !model_rx.associated || !model_rx.span) return;

    parity = b->lsr_ack[1] = b->lsr_count[1];
    expect_span(1, 0, 3, "ABC");
    associated_pending = 1;
    complete(&d->bulk_in, attributed_packet, sizeof(attributed_packet), RDCU_OK);
    tick();
    finish_span();
    check(b->lsr_count[1] == (u8)(parity + 1), "FTDI span produces a DOS parity event once");
    b->rx_rd = b->rx_wr;

    b->fe |= RDCU_SER_OWNED;
    parity = o->mirror[1] = o->channels[1];
    frame = o->mirror[2] = o->channels[2];
    b->rx_wr = 0xffff;
    partial_ftdi(d, b, 2);
    check(b->rx_wr == 0 && rx_slots[0][511] == 0x86,
          "partial FTDI admission publishes attributed data at wrap");
    check(o->channels[1] == (u8)(parity + 1) && o->channels[2] == (u8)(frame + 1),
          "COMM counts each FTDI line error once");
    expect_span(2, 1, 2, NULL);
    RdcuSrKick(p, UCK_RX);
    tick();
    finish_span();
    check(p->RxCount == 1 && b->rx_wr == 0, "zero admission leaves the class suffix queued");
    b->rx_rd += 2;
    expect_span(2, 1, 2, "BC");
    RdcuSrKick(p, UCK_RX);
    tick();
    finish_span();
    check(!p->RxCount && o->channels[1] == (u8)(parity + 1) &&
          o->channels[2] == (u8)(frame + 1), "retry does not repeat the associated event");

    /* Queue a line notice independently of bulk IN. Reuse the first attributed slot. */
    overrun = o->mirror[0] = o->channels[0];
    p->States[p->StHead] = AC_SS_OVERRUN;
    p->StCount = 1;
    b->rx_rd = b->rx_wr = 511;
    check(rx_slots[0][511] == 0x86, "plain reuse starts with nonzero attribution");
    publish_data = "Z";
    publish_status = publications = 0;
    complete(&d->bulk_in, plain, sizeof(plain), RDCU_OK);
    tick();
    publish_data = NULL;
    check(publications == 1 && rx_slots[0][511] == 0 && o->channels[0] == (u8)(overrun + 1),
          "independent overrun is counted once and plain payload clears the reused slot");

    b->fe = RDCU_SER_OPEN;
    b->flow = 1;
    b->seq++;
    b->rx_rd = b->rx_wr;
    for (i = 0; i < 8; ++i) pass();
    expect_span(3, 0, 3, "DF");
    associated_pending = 1;
    complete(&d->bulk_in, filtered, sizeof(filtered), RDCU_OK);
    tick();
    finish_span();
    b->flow = 0;
    b->seq++;
    for (i = 0; i < 8; ++i) pass();

    partial_ftdi(d, b, 4);
    prior = span_calls;
    b->purge_rx++;
    b->seq++;
    for (i = 0; i < 8; ++i) pass();
    b->rx_rd = b->rx_wr;
    RdcuSrKick(p, UCK_RX);
    tick();
    check(!p->RxCount && span_transfer && !span_transfer->Held && span_calls == prior,
          "class purge drops the deferred suffix");
    check(slots_clear(0), "purge clears all sideband slots for this port");
    publish_data = "Z";
    publish_status = publications = 0;
    complete(&d->bulk_in, plain, sizeof(plain), RDCU_OK);
    tick();
    publish_data = NULL;
    check(publications == 1 && span_calls == prior, "plain payload after purge has no stale attribution");

    partial_ftdi(d, b, 5);
    b->reset++;
    b->purge_rx++;
    b->seq++;
    prior = span_calls;
    for (i = 0; i < 8; ++i) pass();
    b->rx_rd = b->rx_wr;
    RdcuSrKick(p, UCK_RX);
    tick();
    check(p->Open && b->reset == b->reset_ack && !p->RxCount && span_calls == prior &&
          span_transfer && !span_transfer->Held && slots_clear(0),
          "open ownership reset clears attribution and drops its suffix");

    partial_ftdi(d, b, 6);
    prior = span_calls;
    b->fe = 0;
    for (i = 0; i < 8; ++i) pass();
    check(!p->Open && !p->RxCount && span_transfer && !span_transfer->Held &&
          slots_clear(0) && b->rx_rd == b->rx_wr,
          "ordinary close clears attribution with a suffix pending");
    b->fe = RDCU_SER_OPEN;
    for (i = 0; i < 8; ++i) pass();
    check(p->Open && span_calls == prior && b->rx_rd == b->rx_wr,
          "reopen cannot deliver a closed session's suffix");
    b->fe = 0;
    for (i = 0; i < 8; ++i) pass();
    area.rx_status_seg = 0;
}
#endif

int main(int argc, char **argv)
{
    RDCUSR_PORT *p;
    unsigned i;
    int receive_configured;
    /* Leave room for the largest forced page fallback beside the heap. */
    void *pool = malloc(512 * 1024 + 4095);
    if (!pool) return 2;
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000, 512 * 1024, 0);
    init_area();
    for (i = 0; i < 3; i++) devs[i].serial = serials[i];
    RdcuClChConfig(OsGetConfig);
    if (argc == 2 && !strcmp(argv[1], "--disabled")) {
        rdcu_ser_disable();
#if RDCU_API_V09
        serial_empty(1);
        rdcu_ser_area(0);
#endif
        rdcu_ser_register();
        check(!plug(0) && !log_lines && !allocs, "disabled serial has no class row");
        bridge_cases(1);
    } else {
        u32 heap = rdcu_os.heap_used;
        u32 pages = rdcu_os.dma_used;
        u32 big = rdcu_os.big_pages;

        page_backed_view();
        rdcu_ser_register();
        rdcu_ser_request((u32)&slot);
#if RDCU_API_V09
        serial_empty(0);
#endif
        lifecycle();
        p = port_of(1);
        /* A broken identity match can leave the test port on the wrong
           block, so the remaining session cases could not drive it. */
        if (!p || !area.ports[1].present) return failures ? 1 : 2;
        check(area.ports[1].msr == AC_MSR_CTS &&
              area.ports[1].msr_count[0] == area.ports[1].msr_ack[0],
              "INT 14h status exposes CTS without a notification or an artificial delta");
        /* The data cases drive the two configured receive transfers. */
        receive_configured = p->RxTransfers == 2 && p->RxSize == p->Func.InMax &&
                             OsGetConfig("RdcUsbSerialMinPort", 3) == 3;
        check(receive_configured, "core gets two 1024-byte transfers and default minimum");
        if (!receive_configured) {
            free(pool);
            return 1;
        }
        session_and_data(p);
        reused_request();
        flow_purges();
        delayed_tx_purge(p, 1);
        delayed_tx_purge(p, 0);
        flow_on_fossil_exit();
        change_open_line();
        stalled_line_coding();
#if RDCU_API_V09
        serial_calls();
#endif
        tx_completion(p);
        tx_stop(p, 1, 0);
        tx_stop(p, 0, 1);
        tx_watch_conditions(p);
        flow_with_payload();
        modem();
        waiting_close(p);
        overlapping_close_core_stress(p);
        tick();
        complete(&devs[1].bulk_in, "Z", 1, RDCU_OK);
        pass();
        check(area.ports[1].rx_wr != area.ports[1].rx_rd, "unplug starts with an unread byte");
        area.ports[1].tx_wr++;
        one_pass(1);
        tick();
        check(devs[1].bulk_out.count && area.ports[1].tx_busy == RDCU_SER_TX_BUSY,
              "unplug starts with an OUT transfer in flight");
        save_detach = (unsigned)rdcu_os.parks;
        unplug(1);
        check(area.ports[1].rx_wr == area.ports[1].rx_rd,
              "INT 14h 02h sees an empty RX ring after unplug");
        check(rdcu_os.parks > save_detach, "detach parks the DOS work stack while draining");
        check(!area.ports[1].present && area.ports[1].gen == 4 && !area.ports[1].tx_busy &&
              area.ports[1].fe == RDCU_SER_OPEN, "Gone ends the image session and preserves shell settings");
        /* The large-memory class allocator bypasses the fake service counter. */
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big && !rdcu_os.breaches,
              "all class allocations released without an inline wait");
        check(plug(1) && area.ports[1].gen == 5, "reattach returns the open block");
        RdcuClCbService();
        p = port_of(1);
        check(p && p->Open, "worker reopens remembered session without a request");
        tick();
        check(area.ports[1].tx_wr == area.ports[1].tx_rd && !devs[1].bulk_out.count,
              "reattachment discards bytes from the removed transfer");
#if RDCU_API_V09
        replaced_user_room();
        manual_xon();
        ownership_reset();
        {
            volatile u32 poll = 0x00020000UL;

            unplug(1);
            rdcu_ser_poll(&poll);
            pass();
            check(poll == 0x02020000UL,
                  "removal between mark and pass retires the wake");
            rdcu_ser_poll(NULL);
        }
#else
        unplug(1);
#endif
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big, "no allocation left after second detach");
        request_tx_purge(&area.ports[1]);
        area.ports[1].seq++;
        take_request(1);
        pass();
        check(slot.state == RDCU_RQ_DONE && rq.status == 0xFFFF,
              "purge request is refused when the port is absent");
        slot.state = RDCU_RQ_FREE;
        area.ports[1].fe = 0;
        composite();
        alternate_companion();
        two_acm();
        other_cdc_union();
        prebound_companion();
        route_identity();
        truncated_serial_identity();
        bridge_cases(0);
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big, "composite and topology cases release their bindings");
        stop_and_start();
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big, "stop and restart release their model allocations");
        receive_hold_exits();
#if RDCU_API_V09
        owned_busy_reopen();
#endif
        detach_owed();
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big, "owed detach releases its model allocations");
        lost_controller();
        quiesced_class();
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big, "lost controller cleanup releases its model allocations");
#if RDCU_API_V09
        fresh_worker_keeps_numbers();
        check(!allocs && rdcu_os.heap_used == heap && rdcu_os.dma_used == pages &&
              rdcu_os.big_pages == big, "the hand-over cases release their model allocations");
#endif
    }
    printf("sermodel: %lu checks, %lu failed, %lu copies, %lu parks\n",
           checks, failures, copies, rdcu_os.parks);
    free(pool);
    return failures ? 1 : 0;
}
