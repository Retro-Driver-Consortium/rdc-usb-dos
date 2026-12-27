/* rdcusrg.c - the DOS image's side of the serial area (record 0016).
   Written new in rdc-usb-dos. */
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcuclut.h"
#include "rdcusrg.h"
#include "rdcuclcb.h"
#include "rdcusrac.h"
#include "rdcusrch.h"
#include "rdcusrmd.h"
#include "rdcusrif.h"
#if RDCU_API_V09
#include "rdcusrpt.h"
#include "rdcuclac.h"
#endif
#include <stddef.h>
/* Use the DOS API statuses after the core headers. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapic.h"
#ifdef RDCV_WIN3
RDCU_UPTR __cdecl rdcu_vmm_dos_base(void);
#endif

/* A header with appended fields must declare the size of the base table.
   A partial layout or an undeclared extension fails this compilation. */
#define SER_CALLBACK_BASE (offsetof(UCIF_CALLBACKS, Gone) + sizeof(((UCIF_CALLBACKS *)0)->Gone))
typedef void (*ser_associated_fn)(void *, unsigned long, unsigned long, unsigned short);
typedef unsigned long (*ser_span_fn)(void *, unsigned long, const unsigned char *,
                                     unsigned long, unsigned long, unsigned long, unsigned short);
#ifdef UCIF_CALLBACKS_BASE_SIZE
typedef char ser_callback_layout[
    UCIF_CALLBACKS_BASE_SIZE == SER_CALLBACK_BASE &&
    offsetof(UCIF_CALLBACKS, RxAssociatedState) == SER_CALLBACK_BASE &&
    offsetof(UCIF_CALLBACKS, RxDataSpan) == SER_CALLBACK_BASE + sizeof(ser_associated_fn) &&
    sizeof(UCIF_CALLBACKS) == SER_CALLBACK_BASE + sizeof(ser_associated_fn) + sizeof(ser_span_fn) ? 1 : -1];
#else
typedef char ser_callback_layout[sizeof(UCIF_CALLBACKS) == SER_CALLBACK_BASE ? 1 : -1];
#endif

#if RDCU_API_V09 && (defined(UCIF_CALLBACKS_BASE_SIZE) || defined(RDCU_SER_MODEL))
#define SER_ASSOCIATED 1
#endif

/* The controller's PCI location, part of what a COM number is kept by. Each side answers it
   from its own host structure: the DOS driver's and the Windows driver's differ, so no code
   shared by the two reads a host's fields. */
u32 rdcu_ser_bdf(const RDCU_HOST *host);

extern const RDCUSR_MODULE RdcuSrFtdi, RdcuSrPl2303, RdcuSrCp210x, RdcuSrCh34x;
const RDCUSR_MODULE *const RdcuSrModules[] = {
    &RdcuSrFtdi, &RdcuSrPl2303, &RdcuSrCp210x, &RdcuSrCh34x, NULL
};
extern const RDCUCL_CLASS RdcuSrClass;
void rdcu_logf(u32 level, const char *fmt, ...);

#ifdef RDCU_SER_MODEL
void rdcu_ser_copy(unsigned transmit);
void rdcu_ser_settings_kick(unsigned flags);
long rdcu_ser_model_open(RDCUSR_PORT *port, const UCIF_CALLBACKS *cb);
#define SER_OPEN rdcu_ser_model_open
#if RDCU_API_V09
void rdcu_ser_model_span(unsigned long id, unsigned long offset, unsigned long len);
void rdcu_ser_model_rx_published(unsigned int port, u16 before, u16 after);
#define SER_RX_PUBLISHED(before, after) rdcu_ser_model_rx_published(s - ports, before, after)
#else
#define SER_RX_PUBLISHED(before, after) ((void)0)
#endif
#define SER_COPY(tx) rdcu_ser_copy(tx)
#define SER_SETTINGS_KICK(flags) rdcu_ser_settings_kick(flags)
#else
#define SER_OPEN RdcuSrOpen
#define SER_RX_PUBLISHED(before, after) ((void)0)
#define SER_COPY(tx) ((void)0)
#define SER_SETTINGS_KICK(flags) ((void)0)
#endif

struct ser_settings {
    AC_DCB dcb;
    u16 seq, tx_purge_end;
#if RDCU_API_V09
    u16 reset;
#endif
    u8 modem, brk, flow, purge_tx, purge_rx;
};

/* USB 2.0 section 9.6.7: the descriptor's byte length is even and
   includes the two-byte header. Keep the whole UTF-16LE payload. */
#define SER_STRING_MAX 252
/* USB 2.0 section 4.1: seven tiers, including the root hub. */
#define SER_PORT_TIERS 6
struct ser_identity {
    u32 controller;
    u8 depth, path[SER_PORT_TIERS];
    u8 length, text[SER_STRING_MAX];
};

struct ser_port {
    RDCU_HOST *host;
    RDCUCL_HOST *bound;
    RDCU_DEV *dev;
    RDCUSR_PORT *port;
    u16 vendor, product;
    struct ser_identity identity;
    u8 iface, remembered, opened, close_owed, rx_blocked, lost;
    u8 stage, purge_tx, purge_rx, flow_in_flight, tx_gated;
    u8 configured, last_modem, last_brk, last_flow, tx_watching, rx_gated;
    u8 line_refused;            /* the device does not have dcb's line settings */
    u16 state, tx_in_flight;
    u32 tx_since;
#if RDCU_API_V09
    u32 rate_override;
    u16 rate_gen;
    u8 rate_due, kind, reset_wait, settings_wait, close_reset, close_wait;
    u8 resume_only, settings_failed, manual_hold, stopping;
    u8 modem_mask, modem_value, comm_flow, rx_throttle;
    u16 modem_line;
    u32 resume_since, discovery_since;
    u8 discovering;
#endif
    struct ser_settings next;
    AC_DCB dcb;
    AC_FLOW flow;
};

static struct ser_port ports[RDCU_SER_PORTS];
static struct rdcu_ser_area *area;
static struct rdcu_req *request, *serving_request;
static u8 disabled;
#if RDCU_API_V09
static volatile u32 *ser_poll;
static u32 ser_turn;
static u8 serving;

int rdcu_ser_serving(void)
{
    return serving;
}

void rdcu_ser_poll(volatile u32 *poll)
{
    ser_poll = poll;
    ser_turn++;
    if (poll && (*poll & 0x00FF0000UL)) rdcu_work_wake = 1;
}
#endif

#ifdef RDCU_SER_MODEL
unsigned rdcu_ser_model_gates(unsigned i)
{
    return ports[i].rx_gated | (ports[i].tx_gated << 1);
}
#if RDCU_API_V09
/* Seeds an XOFF the old session sent, for the ownership reset cases. */
void rdcu_ser_model_xoff(unsigned i)
{
    ports[i].flow.Status |= AC_fXoffSent;
}
#endif
#endif

void rdcu_ser_area(u32 lin)
{
    area = (struct rdcu_ser_area *)lin;
#ifdef SER_ASSOCIATED
    if (area) area->flags |= RDCU_SER_STATUS_CAP;
#endif
}
void rdcu_ser_request(u32 lin) { request = (struct rdcu_req *)lin; }
void rdcu_ser_disable(void) { disabled = 1; }

u32 rdcu_ser_area_bytes(void) { return sizeof(struct rdcu_ser_area); }

int rdcu_ser_area_fits(u32 lin)
{
    const volatile struct rdcu_ser_area *a = (const volatile struct rdcu_ser_area *)lin;
    unsigned i;

    for (i = 0; i < RDCU_SER_PORTS; i++)
        if (a->ports[i].rx_off != offsetof(struct rdcu_ser_area, rings) + i * (RDCU_SER_RX + RDCU_SER_TX) ||
            a->ports[i].tx_off != a->ports[i].rx_off + RDCU_SER_RX)
            return 0;
    return 1;
}

/* A stop with no detach: every port is told gone, so that nothing reads its rings. */
void rdcu_ser_lost(void)
{
    unsigned i;

    for (i = 0; area && i < RDCU_SER_PORTS; i++) {
        volatile struct rdcu_ser_block *b = &((volatile struct rdcu_ser_area *)area)->ports[i];
        if (!b->present) continue;
        b->present = 0;
        ++b->gen;
        b->tx_busy = 0;
        b->msr = 0;
#if RDCU_API_V09
        area->owners[i].ready = 0;
        area->owners[i].removal = 1;
#endif
    }
}

#ifdef RDCU_SER_MODEL
/* As the worker of another system starts on the same area. */
void rdcu_ser_model_fresh(void)
{
    unsigned char *b = (unsigned char *)ports;
    unsigned i;

    for (i = 0; i < sizeof(ports); i++) b[i] = 0;
}
#endif

static volatile struct rdcu_ser_block *block(const struct ser_port *s)
{
    return &area->ports[s - ports];
}

#if RDCU_API_V09
/* The image and the INT 14h line writer both enter with IF clear. The
   API, the worker and the callbacks serialize in the same image. */
u16 rdcu_ser_tree_id(const RDCU_HOST *host, const RDCU_DEV *dev);

static u32 ser_target(const struct ser_port *s, const volatile struct rdcu_ser_block *b)
{
    if (s->rate_override && s->rate_gen == b->line_gen) return s->rate_override;
    return b->baud;
}

unsigned short rdcu_ser_list(struct rdcu_apireq *r, void *buf)
{
    static const char names[][12] = { "USB serial", "CDC ACM", "FTDI", "PL2303", "CP210x", "CH34x" };
    struct rdcu_serport rows[RDCU_SER_PORTS];
    unsigned i, j, n = 0;
    unsigned char *out = buf;

    if (!area || disabled) return RDCU_E_OK;
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        const struct ser_port *s = &ports[i];
        const volatile struct rdcu_ser_block *b = block(s);
        struct rdcu_serport *row;
        unsigned char *bytes;

        if (!b->com) continue;
        row = &rows[n++];
        bytes = (unsigned char *)row;
        for (j = 0; j < sizeof(*row); j++) bytes[j] = 0;
        row->index = (u8)i;
        row->com = b->com;
        if (b->fe & RDCU_SER_OPEN) row->state |= RDCU_SER_STATE_OPEN;
        if (b->fe & RDCU_SER_FOSSIL) row->state |= RDCU_SER_STATE_FOSSIL;
        row->rate = ser_target(s, b);
#ifdef RDCV_WIN3
        /* the area as programs address it, not where this driver sees it */
        row->segment = (u16)(((u32)area - (u32)rdcu_vmm_dos_base()) >> 4);
#else
        row->segment = (u16)((u32)area >> 4);
#endif
        row->offset = (u16)(((u32)area & 15) + offsetof(struct rdcu_ser_area, ports) +
                            i * sizeof(struct rdcu_ser_block));
        if (b->present) {
            row->state |= RDCU_SER_STATE_PRESENT;
            row->id = rdcu_ser_tree_id(s->host, s->dev);
            row->vid = s->vendor;
            row->pid = s->product;
            row->kind = s->kind;
            for (j = 0; j < sizeof(row->name); j++) row->name[j] = names[s->kind][j];
        }
    }
    n *= sizeof(rows[0]);
    if (n && (!buf || r->buflen < n)) {
        r->retlen = n;
        return RDCU_E_SMALL;
    }
    for (i = 0; i < n; i++) out[i] = ((const unsigned char *)rows)[i];
    r->retlen = n;
    return RDCU_E_OK;
}

unsigned short rdcu_ser_rate(struct rdcu_apireq *r)
{
    static const u32 rates[] = {
        110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200
    };
    struct ser_port *s = &ports[r->arg0];
    volatile struct rdcu_ser_block *b;
    unsigned i;

    if (!area || disabled) return RDCU_E_NODEV;
    b = block(s);
    if (!b->com) return RDCU_E_NODEV;
    if (r->arg1) {
        if (!b->present || !s->dev || !s->port || s->lost || s->close_owed ||
            (s->opened && !(b->fe & RDCU_SER_OPEN)))
            return RDCU_E_NODEV;
        for (i = 0; i < ARRAY_SIZE(rates) && rates[i] != r->arg1; i++)
            ;
        if (i == ARRAY_SIZE(rates)) return RDCU_E_BADARG;
        s->rate_gen = b->line_gen;
        s->rate_override = r->arg1;
        b->line_ack = s->rate_gen;
        s->rate_due = 1;
        rdcu_work_wake = 1;
    }
    r->retlen = ser_target(s, b);
    return RDCU_E_OK;
}
#endif

static int ser_pending(const struct ser_port *s, const volatile struct rdcu_ser_block *b)
{
#if RDCU_API_V09
    if (s->rate_due || b->line_gen != b->line_ack || b->reset != b->reset_ack ||
        b->purge_tx != b->applied_tx || b->purge_rx != b->applied_rx) return 1;
#else
    (void)s;
#endif
    return b->seq != b->done_seq;
}

static int ser_cts_hold(const struct ser_port *s)
{
#if RDCU_API_V09
    if ((s->comm_flow & 8) && !(s->state & AC_SS_DSR)) return 1;
    if ((s->comm_flow & 16) && !(s->state & AC_SS_DCD)) return 1;
#endif
    return s->last_flow && (s->state & AC_SS_NOCTS);
}

#if RDCU_API_V09
/* USER room is sampled by the exchange. Resident bytes consume part
   of that space until their return to the caller. */
static void ser_user_flow(struct ser_port *s, u16 used, unsigned taken)
{
    const volatile struct rdcu_ser_owner *owner = &area->owners[s - ports];
    unsigned free = owner->user_free, capacity = owner->user_capacity;
    int throttle = (s->flow.Status & AC_fXoffSent) != 0;
    const RDCUSR_PORT *p = s->port;
    unsigned i, held = 0, xon, xoff;

    if (!(owner->control & 1)) return;
    for (i = 0; i < p->RxCount; i++) {
        const UC_XFER *x = &p->In[p->RxOrder[(p->RxHead + i) % UC_IN_MAX]];
        held += x->Length - x->Offset;
    }
    used += held > taken ? held - taken : 0;
    if (free > capacity) free = capacity;
    free = free > used ? free - used : 0;
    /* A replaced USER queue can be smaller than the accepted DCB.
       Keep the release point below the throttle point. */
    xoff = capacity ? capacity - 1 : 0;
    if (xoff > s->dcb.XoffLim) xoff = s->dcb.XoffLim;
    xon = capacity ? capacity - xoff - 1 : 0;
    if (xon > s->dcb.XonLim) xon = s->dcb.XonLim;
    if (s->rx_throttle) s->rx_throttle = !capacity || capacity - free > xon;
    else s->rx_throttle = free <= xoff;
    if (!(s->dcb.BitMask & AC_fInX) || throttle == s->rx_throttle) return;
    s->flow.FlowChar = (u8)(s->rx_throttle ? s->dcb.XoffChar : s->dcb.XonChar);
    s->flow.FlowPending = 1;
    s->flow.Status ^= AC_fXoffSent;
    rdcu_work_wake = 1;
}
#endif

#ifdef SER_ASSOCIATED
static volatile u8 *ser_rx_status(const struct ser_port *s)
{
    u16 segment = ((volatile struct rdcu_ser_area *)area)->rx_status_seg;
    volatile u8 *base;
    if (!segment) return NULL;
#ifdef RDCU_SER_MODEL
    base = rdcu_ser_model_status(segment);
#elif defined(RDCV_WIN3)
    base = (volatile u8 *)(rdcu_vmm_dos_base() + ((u32)segment << 4));
#else
    base = (volatile u8 *)((u32)segment << 4);
#endif
    return base + (s - ports) * RDCU_SER_RX;
}
#endif

static void ser_rx_discard(struct ser_port *s, volatile struct rdcu_ser_block *b)
{
#ifdef SER_ASSOCIATED
    volatile u8 *status = ser_rx_status(s);
    unsigned i;
#else
    (void)s;
#endif
    b->rx_wr = b->rx_rd;
#ifdef SER_ASSOCIATED
    if (status)
        for (i = 0; i < RDCU_SER_RX; i++) status[i] = 0;
#endif
}

static unsigned long ser_rx_put(struct ser_port *s, const unsigned char *data,
                                unsigned long len, u8 status)
{
    volatile struct rdcu_ser_block *b = block(s);
    u16 wr = b->rx_wr;
    AC_UPTR addr = (AC_UPTR)((u8 *)area + b->rx_off);
    AC_U32 size = RDCU_SER_RX, count = (u16)(wr - b->rx_rd);
    AC_U32 before = count, get = 0, put = wr & (RDCU_SER_RX - 1), events = 0, actions = 0, taken;

    AC_QUEUE q;

    q.Addr = &addr;
    q.Size = &size;
    q.Count = &count;
    q.Get = &get;
    q.Put = &put;
    if (!b->present || count > size) return 0;
#if RDCU_API_V09
    if (b->reset != b->reset_ack) return 0;
    /* The previous turn can resume before it captures the purge. */
    if (b->purge_rx != b->applied_rx) {
        s->rx_blocked = 1;
        return 0;
    }
#endif
    SER_COPY(0);
#if RDCU_API_V09
    if (b->fe & RDCU_SER_OWNED) {
        AC_DCB input = s->dcb;
        input.BitMask &= ~AC_fInX;
        taken = AcRxPut(&q, &input, &s->flow, data, len, &events, &actions);
        ser_user_flow(s, (u16)count, taken);
    } else
#endif
        taken = AcRxPut(&q, &s->dcb, &s->flow, data, len, &events, &actions);
#ifdef SER_ASSOCIATED
    {
        volatile u8 *slots = ser_rx_status(s);
        if (slots) {
            u16 end = (u16)(wr + (count - before)), i;
            for (i = wr; i != end; i++) slots[i & (RDCU_SER_RX - 1)] = status;
        }
    }
#else
    (void)status;
#endif
    b->rx_wr = (u16)(wr + (count - before));
    SER_RX_PUBLISHED(wr, b->rx_wr);
    s->rx_blocked = taken < len;
    if ((s->flow.Status & AC_fXoffHold) || (actions & AC_RX_KICK_TX))
        s->tx_watching = 0;
    if (actions & AC_RX_KICK_TX) rdcu_work_wake = 1;
    return taken;
}

static unsigned long ser_rx(void *ctx, unsigned long run,
                            const unsigned char *data, unsigned long len)
{
    (void)run;
    return ser_rx_put(ctx, data, len, 0);
}

static const u8 errors_by_bit[4] = { AC_SS_OVERRUN, AC_SS_PARITY, AC_SS_FRAMING, AC_SS_BREAK };

#ifdef SER_ASSOCIATED
static unsigned long ser_rx_span(void *ctx, unsigned long run, const unsigned char *data,
                                 unsigned long len, unsigned long occurrence_id,
                                 unsigned long span_offset, unsigned short line_status)
{
    u8 status = 0;
    unsigned i;

    /* The producer retains the offset. All bytes admitted by this call
       share the same status, including after AcRxPut filters flow bytes. */
    (void)run;
#ifdef RDCU_SER_MODEL
    rdcu_ser_model_span(occurrence_id, span_offset, len);
#else
    (void)span_offset;
#endif
    if (occurrence_id) {
        status = 0x80;
        for (i = 0; i < 4; i++)
            if (line_status & errors_by_bit[i]) status |= 1u << i;
    }
    return ser_rx_put(ctx, data, len, status);
}
#endif

static unsigned long ser_tx(void *ctx, unsigned long run, unsigned char *out,
                            unsigned long max)
{
    struct ser_port *s = ctx;
    volatile struct rdcu_ser_block *b = block(s);
    u16 rd = b->tx_rd;
    AC_UPTR addr = (AC_UPTR)((u8 *)area + b->tx_off);
    AC_U32 size = RDCU_SER_TX, count = (u16)(b->tx_wr - rd);
    AC_U32 before = count, get = rd & (RDCU_SER_TX - 1), put = 0, sent;
    u8 pending;
    AC_QUEUE q;

    q.Addr = &addr;
    q.Size = &size;
    q.Count = &count;
    q.Get = &get;
    q.Put = &put;

    (void)run;
#if RDCU_API_V09
    if (b->present && s->resume_only && s->flow.FlowPending && max) {
        *out = s->flow.FlowChar;
        s->flow.FlowPending = 0;
        s->flow_in_flight = 1;
        b->tx_busy = RDCU_SER_TX_BUSY;
        return 1;
    }
#endif
    if (!b->present || s->tx_gated || s->stage || ser_pending(s, b) || count > size) return 0;
    if (ser_cts_hold(s)) return 0;
    SER_COPY(1);
    pending = s->flow.FlowPending;
#if RDCU_API_V09
    if (s->manual_hold) {
        if (!pending || !max) return 0;
        max = 1;
    }
#endif
    sent = AcTxPull(&q, &s->flow, out, max);
    if (sent) {
        s->flow_in_flight = pending;
        s->tx_watching = 0;
        b->tx_busy = RDCU_SER_TX_BUSY;
        s->tx_in_flight = (u16)(before - count);
    }
    return sent;
}

static void ser_tx_done(void *ctx, unsigned long run, unsigned long sent, unsigned long idle)
{
    struct ser_port *s = ctx;
    volatile struct rdcu_ser_block *b = block(s);
    (void)run;
    /* The shell may reuse these slots only after the device has taken them. */
    if (sent > s->flow_in_flight) {
        sent -= s->flow_in_flight;
        if (sent > s->tx_in_flight) sent = s->tx_in_flight;
        b->tx_rd = (u16)(b->tx_rd + sent);
    } else if (!sent && (s->tx_in_flight || s->flow_in_flight)) {
        rdcu_work_wake = 1;
    }
    s->tx_in_flight = 0;
#if RDCU_API_V09
    if (s->resume_only && s->flow_in_flight) {
        if (!sent) s->flow.FlowPending = 1;
        rdcu_work_wake = 1;
    }
#endif
    /* AcTxPull puts flow control first. A canceled transfer can lose
       that byte, so retry the current throttle unless a newer byte is owed. */
    if (s->flow_in_flight && !sent && !s->flow.FlowPending
#if RDCU_API_V09
        && b->reset == b->reset_ack
#endif
    ) {
        s->flow.FlowChar = (u8)(s->flow.Status & AC_fXoffSent ? s->dcb.XoffChar : s->dcb.XonChar);
        s->flow.FlowPending = 1;
    }
    s->flow_in_flight = 0;
    b->tx_busy = (b->tx_busy & RDCU_SER_TX_HALTED) |
        (b->present && !idle ? RDCU_SER_TX_BUSY : 0);
}

static void ser_channel(volatile u8 *channel, u8 ack)
{
    if (*channel == ack) ++*channel;
}

static void ser_line_state(struct ser_port *s, volatile struct rdcu_ser_block *b,
                           unsigned short state)
{
    volatile u8 *count = b->lsr_count, *ack = b->lsr_ack;
    unsigned i;

#if RDCU_API_V09
    if (b->fe & RDCU_SER_OWNED) {
        volatile struct rdcu_ser_owner *owner = &area->owners[s - ports];
        count = owner->channels;
        ack = owner->mirror;
    }
#else
    (void)s;
#endif
    for (i = 0; i < 4; i++)
        if (state & errors_by_bit[i]) ser_channel(&count[i], ack[i]);
}

#ifdef SER_ASSOCIATED
static void ser_associated_state(void *ctx, unsigned long run, unsigned long occurrence_id,
                                 unsigned short line_status)
{
    struct ser_port *s = ctx;
    volatile struct rdcu_ser_block *b = block(s);

    (void)run;
    /* The class reports an occurrence only at production, before its
       first span. A span retry must never report the event again. */
    if (occurrence_id && b->present && b->reset == b->reset_ack)
        ser_line_state(s, b, line_status);
}
#endif

static void ser_state(void *ctx, unsigned long run, unsigned short state)
{
    struct ser_port *s = ctx;
    volatile struct rdcu_ser_block *b = block(s);
    volatile u8 *count = b->msr_count, *ack = b->msr_ack;
    AC_U32 events = 0, errors = 0;
    u8 msr = AcStateToMsr(s->state, state, &events, &errors);
    unsigned i;

    (void)run;
    if (!b->present) return;
    s->state = state;
    if (ser_cts_hold(s)) s->tx_watching = 0;
    b->msr = msr & 0xF0;
#if RDCU_API_V09
    /* Levels stay current. Events before the boundary belong to the old session. */
    if (b->reset != b->reset_ack) return;
    if (b->fe & RDCU_SER_OWNED) {
        volatile struct rdcu_ser_owner *owner = &area->owners[s - ports];
        count = owner->channels + 4;
        ack = owner->mirror + 4;
    }
#endif
    ser_line_state(s, b, state);
    for (i = 0; i < 4; i++)
        if (msr & (1u << i)) ser_channel(&count[i], ack[i]);
}

static void ser_absent(struct ser_port *s)
{
    volatile struct rdcu_ser_block *b = block(s);

    ser_rx_discard(s, b);
    s->tx_in_flight = s->flow_in_flight = 0;
    if (b->present) {
#if RDCU_API_V09
        volatile struct rdcu_ser_owner *owner = &area->owners[s - ports];
#endif
        b->present = 0;
        ++b->gen;
#if RDCU_API_V09
        owner->ready = 0;
        if (s->stopping) owner->planned = 1;
        else owner->removal = 1;
#endif
    }
    b->tx_busy = 0;
    b->msr = 0;
}

static void ser_gone(void *ctx, unsigned long run)
{
    struct ser_port *s = ctx;
    (void)run;
    ser_absent(s);
    /* Detach owns the current run. The worker can release the session's
       reference after it returns, even after the class instance is gone. */
    s->close_owed = 1;
    rdcu_work_wake = 1;
}

static void ser_identity(struct ser_identity *key, const RDCU_HOST *host,
                         const RDCU_DEV_INFO *di)
{
    RDCU_DEV_INFO parent;
    unsigned i, n;

    key->controller = rdcu_ser_bdf(host);
    if (di->Serial && di->SerialLength >= 4) {
        n = di->Serial[0];
        /* The common enumerator can return only the first 128 bytes.
           A prefix can be shared by different serial numbers. */
        if (n > di->SerialLength) n = 0;
        if (di->Serial[1] == 3 && n >= 4 && !(n & 1)) {
            key->length = (u8)(n - 2);
            for (i = 0; i < key->length; i++) key->text[i] = di->Serial[i + 2];
        }
    }
    /* The core's route nibbles saturate at 15. Keep each actual port,
       walking from the device up to the controller's root port. */
    for (i = 0; i < SER_PORT_TIERS; i++) {
        if (!di->Port || di->Port > 255) return;
        key->path[i] = (u8)di->Port;
        if (!di->Parent) {
            key->depth = (u8)(i + 1);
            return;
        }
        if (RdcuDevInfo(di->Parent, &parent) != RDCU_OK) return;
        di = &parent;
    }
}

static int ser_same_path(const struct ser_identity *a, const struct ser_identity *b)
{
    unsigned i;

    if (!a->depth || a->depth != b->depth || a->controller != b->controller) return 0;
    for (i = 0; i < a->depth; i++)
        if (a->path[i] != b->path[i]) return 0;
    return 1;
}

static int ser_same_identity(const struct ser_identity *a, const struct ser_identity *b)
{
    unsigned i;

    if (a->length != b->length) return 0;
    if (!a->length) return ser_same_path(a, b);
    for (i = 0; i < a->length; i++)
        if (a->text[i] != b->text[i]) return 0;
    return 1;
}

#if RDCU_API_V09
static void ser_departed(unsigned i)
{
    ports[i].stopping = 0;
    ports[i].discovering = 0;
    area->owners[i].removal = 1;
}

/* Called both before class selection and after a conclusive presentation.
   The second call also covers a matching device with no usable serial port. */
void rdcu_ser_present(RDCU_HOST *host, RDCU_DEV *dev, int complete)
{
    RDCU_DEV_INFO di;
    struct ser_identity key = { 0 };
    unsigned i;
    int have_key = 0;

    for (i = 0; area && i < RDCU_SER_PORTS; i++) {
        const struct ser_port *s = &ports[i];
        if (!s->stopping || s->identity.controller != rdcu_ser_bdf(host)) continue;
        if (!have_key) {
            if (RdcuDevInfo(dev, &di) != RDCU_OK) return;
            ser_identity(&key, host, &di);
            have_key = 1;
        }
        if (!ser_same_path(&s->identity, &key)) continue;
        if (complete || s->vendor != (di.Device[8] | ((unsigned)di.Device[9] << 8)) ||
            s->product != (di.Device[10] | ((unsigned)di.Device[11] << 8)) ||
            !ser_same_identity(&s->identity, &key)) ser_departed(i);
    }
}

void rdcu_ser_restarted(RDCU_HOST *host, int usable)
{
    unsigned i;

    for (i = 0; area && i < RDCU_SER_PORTS; i++) {
        struct ser_port *s = &ports[i];
        if (!s->stopping || s->identity.controller != rdcu_ser_bdf(host)) continue;
        if (!usable) {
            ser_departed(i);
            continue;
        }
        s->discovery_since = rdcu_ms();
        s->discovering = 1;
    }
}

void rdcu_ser_discovery(unsigned window_ms)
{
    unsigned i;
    u32 now = rdcu_ms();

    for (i = 0; area && i < RDCU_SER_PORTS; i++)
        if (ports[i].stopping && ports[i].discovering &&
            now - ports[i].discovery_since >= window_ms) ser_departed(i);
}
#endif

#if RDCU_API_V09
/* What a number is kept for, in the resident area, where a worker that starts
   fresh finds it: the Windows 3.x driver's, and back again. FNV-1a, never 0. */
static u32 ser_id(const RDCUSR_PORT_INFO *info, const struct ser_identity *key)
{
    u32 h = 2166136261UL;
    unsigned i;

    h = (h ^ (info->Vendor | ((u32)info->Product << 16))) * 16777619UL;
    h = (h ^ info->Interface) * 16777619UL;
    if (key->length)
        for (i = 0; i < key->length; i++) h = (h ^ key->text[i]) * 16777619UL;
    else {
        h = (h ^ key->controller) * 16777619UL;
        for (i = 0; i < key->depth; i++) h = (h ^ key->path[i]) * 16777619UL;
    }
    return h | 1;
}
#endif

static int ser_slot(const RDCUSR_PORT_INFO *info, const struct ser_identity *key)
{
    int i, free_slot = -1, unused = -1;
#if RDCU_API_V09
    int rank, best = 3;
#endif

    if (!area) return -1;
#if RDCU_API_V09
    /* A different device discovered at the stopped attachment's place
       is departure evidence even if that device uses another slot. */
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        struct ser_port *s = &ports[i];
        if (!s->stopping || !ser_same_path(&s->identity, key)) continue;
        if (s->vendor == info->Vendor && s->product == info->Product &&
            (s->iface != info->Interface || ser_same_identity(&s->identity, key)))
            continue;
        ser_departed((unsigned)i);
    }
#endif
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        const struct ser_port *s = &ports[i];
        if (s->lost || s->port || !area->ports[i].com) continue;
        if (s->remembered && s->vendor == info->Vendor && s->product == info->Product &&
            s->iface == info->Interface && ser_same_identity(&s->identity, key))
            return i;
        /* An empty session has no identity to reserve its port for. */
#if RDCU_API_V09
        if (s->stopping && (area->owners[i].live ||
            (area->owners[i].ended && area->owners[i].reason == RDCU_SERXFER_LIFE_AWAY)))
            continue;
#endif
        if (s->remembered && (area->ports[i].fe & RDCU_SER_OPEN)) continue;
#if RDCU_API_V09
        if (!s->remembered && area->ids[i] == ser_id(info, key)) return i;
        if (free_slot < 0) free_slot = i;
        /* a number no adapter had comes first, then one another had, and last one
           where a stopped owner waits for its own adapter */
        rank = area->owners[i].planned ? 2 : area->ids[i] != 0;
        if (!s->remembered && rank < best) {
            best = rank;
            unused = i;
        }
#else
        if (free_slot < 0) free_slot = i;
        if (!s->remembered && unused < 0) unused = i;
#endif
    }
    return unused >= 0 ? unused : free_slot;
}

static void ser_arrival(struct ser_port *s, RDCU_HOST *host, RDCUCL_HOST *bound,
                        RDCU_DEV *dev, const RDCUSR_PORT_INFO *info,
                        const struct ser_identity *key, u8 kind)
{
    volatile struct rdcu_ser_block *b = block(s);
    unsigned i;

#if RDCU_API_V09
    volatile struct rdcu_ser_owner *owner = &area->owners[s - ports];

    if (s->stopping) {
        owner->ready = s->vendor == info->Vendor && s->product == info->Product &&
            s->iface == info->Interface && ser_same_identity(&s->identity, key);
        if (!owner->ready) ser_departed((unsigned)(s - ports));
        s->stopping = 0;
        s->discovering = 0;
    } else if (!s->remembered && owner->planned) {
        /* stopped by the worker before this one: the same adapter or not */
        owner->ready = area->ids[s - ports] == ser_id(info, key);
        if (!owner->ready) owner->removal = 1;
    }
    area->ids[s - ports] = ser_id(info, key);
#endif
    s->host = host;
    s->bound = bound;
    s->dev = dev;
    s->port = info->Port;
    s->vendor = (u16)info->Vendor;
    s->product = (u16)info->Product;
#if RDCU_API_V09
    s->kind = kind;
#else
    (void)kind;
#endif
    s->identity = *key;
    s->iface = (u8)info->Interface;
    s->remembered = 1;
    s->rx_blocked = 0;
    /* The CDC core assumes CTS until a module reports it low. A CDC
       function may never send a status notification. */
    s->state = 0;
    b->msr = AC_MSR_CTS;
    /* Discard bytes and pending events from the former attachment using
       only fields the image owns. Publish presence last. */
    b->tx_rd = b->tx_wr;
    ser_rx_discard(s, b);
    s->purge_tx = b->purge_tx;
    s->purge_rx = b->purge_rx;
#if RDCU_API_V09
    b->taken_tx = b->applied_tx = b->purge_tx;
    b->taken_rx = b->applied_rx = b->purge_rx;
    s->reset_wait = s->settings_wait = s->close_reset = s->close_wait = 0;
    s->resume_only = 0;
    area->owners[s - ports].gates = 0;
#endif
    for (i = 0; i < 4; i++) {
        b->lsr_count[i] = b->lsr_ack[i];
        b->msr_count[i] = b->msr_ack[i];
    }
    ++b->gen;
    b->present = 1;
}

static int ser_adjacent(unsigned comm, unsigned data)
{
    return data == comm + 1;
}

/* USB 2.0 sections 9.6.5 and 9.6.6; CDC 1.2 sections 4.1-4.5,
   5.2.3 (class-specific types) and 5.2.3.2 (Union). */
#define USB_DT_INTERFACE  4
#define USB_DT_ENDPOINT   5
#define USB_EP_TYPE_MASK  3
#define USB_EP_BULK       2
#define CDC_CLASS_COMM    2
#define CDC_CLASS_DATA    0x0A
#define CDC_SUBCLASS_ACM  2
#define CDC_CS_INTERFACE  0x24
#define CDC_FD_UNION      6

/* The pinned engine accepts any bulk pair. Only claim its selected
   alternate if it is CDC Data, named by a Union or adjacent by number. */
static int ser_companion(const AC_FUNC *f, const u8 *desc, const u8 *end)
{
    int base = 0, selected = 0;

    if (!(f->Flags & AC_F_UNION) && !ser_adjacent(f->CommIf, f->DataIf))
        return 0;
    while ((desc = RdcuClUtNextDesc(desc, end)) != NULL) {
        if (desc[1] != USB_DT_INTERFACE || desc[0] < 9 || desc[2] != f->DataIf) continue;
        if (desc[3] == 0) base = desc[5] == CDC_CLASS_DATA;
        if (desc[3] == f->DataAlt) selected = desc[5] == CDC_CLASS_DATA;
    }
    return base && selected;
}

/* The pinned parser tries a companion's bulk pair before the ACM's
   own and walks ACM functions in descriptor order. Keep the Union's
   pair available to its owner regardless of that order. All edits
   preserve offsets and affect only the parser's view. */
static RDCUCL_STATUS ser_config(const RDCU_DEV_INFO *di, const u8 *iface, u8 **view)
{
    const u8 *cfg = di->Config, *end = cfg + di->ConfigLength, *d;
    enum { SEEN = 1, DATA_BASE = 2, RESERVED = 4, OWN_UNION = 8 };
    u8 interfaces[256] = { 0 };
    int comm = -1, usable = 0;

    *view = NULL;
    for (d = RdcuClUtNextDesc(cfg, end); d; d = RdcuClUtNextDesc(d, end)) {
        if (d[1] == USB_DT_INTERFACE) {
            comm = -1;
            if (d[0] < 9) continue;
            if (d[5] == CDC_CLASS_COMM && !(interfaces[d[2]] & SEEN))
                comm = d[2];
            interfaces[d[2]] |= SEEN;
            if (d[3] == 0 && d[5] == CDC_CLASS_DATA) interfaces[d[2]] |= DATA_BASE;
        } else if (comm >= 0 && d[1] == CDC_CS_INTERFACE && d[0] >= 5 && d[2] == CDC_FD_UNION) {
            if (comm == iface[2]) {
                /* Match the pinned parser's first Union and its swapped form. */
                int target = d[3] == comm ? d[4] : d[4] == comm ? d[3] : -1;
                if (target >= 0) interfaces[target] |= OWN_UNION;
                comm = -1;
            } else {
                unsigned i;
                for (i = 3; i < d[0]; i++) interfaces[d[i]] |= RESERVED;
            }
        }
    }
    for (d = RdcuClUtNextDesc(cfg, end); d; d = RdcuClUtNextDesc(d, end)) {
        unsigned hide = 0;
        if (d[1] == USB_DT_INTERFACE) {
            usable = 0;
            if (d[0] < 9) continue;
            if (d[2] == iface[2]) usable = 1;
            else if (d[5] == CDC_CLASS_DATA) {
                u8 flags = interfaces[d[2]];
                /* Hide an ineligible Call Management target before parsing,
                   so a combined ACM can still use its own bulk pair. */
                usable = (flags & DATA_BASE) &&
                    ((flags & OWN_UNION) || (!(flags & RESERVED) && ser_adjacent(iface[2], d[2])));
            } else if (d[5] == CDC_CLASS_COMM && d[6] == CDC_SUBCLASS_ACM) {
                hide = 6;  /* the other ACM must not claim a pair in this view */
            }
        } else if (!usable && d[1] == USB_DT_ENDPOINT && d[0] >= 7 && (d[3] & USB_EP_TYPE_MASK) == USB_EP_BULK) {
            hide = 1;
        }
        if (!hide) continue;
        if (!*view) {
            ULONG i;
            *view = RdcuClMemAlloc(di->ConfigLength);
            if (!*view) return RDCUCL_E_NOMEM;
            for (i = 0; i < di->ConfigLength; i++) (*view)[i] = cfg[i];
        }
        (*view)[d - cfg + hide] = 0xFF;
    }
    return RDCUCL_OK;
}

static RDCUCL_STATUS ser_attach(RDCU_HOST *host, RDCU_DEV *dev,
                               const UCHAR *iface, const UCHAR *end)
{
    RDCU_DEV_INFO di;
    struct ser_identity key = { 0 };
    AC_FUNC funcs[AC_MAX_FUNCS];
    RDCUCL_HOST *bound;
    RDCUSR_PORT_INFO info = { 0 };
    RDCUCL_STATUS status;
    int i, n, slot;
    ULONG flags = 0;
    u8 *view;
    const u8 *cfg;

    if (RdcuDevInfo(dev, &di) != RDCU_OK || !di.Config) return RDCUCL_E_NOT_SUPPLIED;
    info.Vendor = di.Device[8] | ((unsigned)di.Device[9] << 8);
    info.Product = di.Device[10] | ((unsigned)di.Device[11] << 8);
    if (AcChipFamily(info.Vendor, info.Product) != AC_FAM_CDC)
        return RDCUCL_CB_DECLINED;
    info.Interface = iface[2];
    if (area) ser_identity(&key, host, &di);
    slot = ser_slot(&info, &key);
    if (slot < 0) {
        rdcu_logf(2, "dos: serial: CDC ACM %04x:%04x port %u\n",
                  info.Vendor, info.Product, info.Interface);
        return RDCUCL_CB_DECLINED;
    }
    status = ser_config(&di, iface, &view);
    if (status != RDCUCL_OK) return status;
    cfg = view ? view : di.Config;
    n = AcFindFunctions(cfg, di.ConfigLength, 0, funcs, AC_MAX_FUNCS);
    for (i = 0; i < n && funcs[i].CommIf != iface[2]; i++)
        ;
    if (i == n || n < 0 ||
        (funcs[i].DataIf != funcs[i].CommIf &&
         !ser_companion(&funcs[i], cfg, cfg + di.ConfigLength))) {
        RdcuClMemFree(view);
        return RDCUCL_E_NOT_SUPPLIED;
    }
    if (funcs[i].DataIf != funcs[i].CommIf)
        flags = RDCUCL_AC_CLAIMS_COMPANION(funcs[i].DataIf);
    status = RdcuClChAttachView(&RdcuSrClass, flags, host, dev, iface, end, view, &bound);
    if (status != RDCUCL_OK) return status;
    /* The pinned class binds only this ACM and its companion in the view,
       and declines an attachment with no port. */
    RdcuSrPortInfo(RdcuClChInst(bound), 0, &info);
    ser_arrival(&ports[slot], host, bound, dev, &info, &key, RDCU_SER_KIND_ACM);
    rdcu_logf(2, "dos: serial: CDC ACM %04x:%04x port %u (COM%u)\n",
              info.Vendor, info.Product, info.Interface, (unsigned)area->ports[slot].com);
    return RDCUCL_OK;
}

/* The PL2303 walk can lend interface 0's interrupt pipe to a port.
   Claim it only if it has no bulk pair and is outside the other classes. */
static ULONG ser_notify_claim(const AC_FUNC *f, const u8 *iface,
                              const u8 *cfg, const u8 *end)
{
    const u8 *d;
    unsigned bulk = 0;

    if (!f->NotifyEp || f->CommIf == 0) return 0;
    for (d = RdcuClUtNextDesc(iface, end); d && d[1] != USB_DT_INTERFACE;
         d = RdcuClUtNextDesc(d, end))
        if (d[1] == USB_DT_ENDPOINT && d[0] >= 7 && d[2] == f->NotifyEp)
            return 0;
    for (d = RdcuClUtNextDesc(cfg, end); d; d = RdcuClUtNextDesc(d, end)) {
        if (d[1] == USB_DT_INTERFACE && d[0] >= 9 && d[2] == 0 && d[3] == 0)
            break;
    }
    if (!d || d[5] != 0xFF) return 0;
    for (d = RdcuClUtNextDesc(d, end); d && d[1] != USB_DT_INTERFACE;
         d = RdcuClUtNextDesc(d, end))
        if (d[1] == USB_DT_ENDPOINT && d[0] >= 7 && (d[3] & USB_EP_TYPE_MASK) == USB_EP_BULK)
            bulk |= d[2] & 0x80 ? 1 : 2;
    return bulk == 3 ? 0 : RDCUCL_AC_CLAIMS_COMPANION(0);
}

static RDCUCL_STATUS ser_bridge_attach(RDCU_HOST *host, RDCU_DEV *dev,
                                       const UCHAR *iface, const UCHAR *end)
{
    static const u8 kinds[] = { RDCU_SER_KIND_ACM, RDCU_SER_KIND_FTDI, RDCU_SER_KIND_PL2303,
                                 RDCU_SER_KIND_CP210X, RDCU_SER_KIND_CH34X };
    static const char *const names[] = { "CDC ACM", "FTDI", "PL2303", "CP210x", "CH34x" };
    RDCU_DEV_INFO di;
    struct ser_identity key = { 0 };
    AC_FUNC funcs[AC_MAX_FUNCS];
    RDCUCL_HOST *bound;
    RDCUSR_PORT_INFO info = { 0 };
    RDCUCL_STATUS status;
    int family, i, n, slot;
    ULONG flags;

    if (RdcuDevInfo(dev, &di) != RDCU_OK || !di.Config) return RDCUCL_E_NOT_SUPPLIED;
    info.Vendor = di.Device[8] | ((unsigned)di.Device[9] << 8);
    info.Product = di.Device[10] | ((unsigned)di.Device[11] << 8);
    family = AcChipFamily(info.Vendor, info.Product);
    if (family == AC_FAM_CDC) return RDCUCL_CB_DECLINED;

    info.Interface = iface[2];
    n = AcChipFindPorts(family, (AC_U16)info.Product, di.Config, di.ConfigLength, funcs, AC_MAX_FUNCS);
    for (i = 0; i < n && (funcs[i].CommIf != iface[2] || funcs[i].DataIf != iface[2]); i++)
        ;
    if (i >= n) return RDCUCL_CB_DECLINED;

    if (area) ser_identity(&key, host, &di);
    slot = ser_slot(&info, &key);
    if (slot < 0) {
        rdcu_logf(2, "dos: serial: %s %04x:%04x port %u\n",
                  names[family], info.Vendor, info.Product, info.Interface);
        return RDCUCL_CB_DECLINED;
    }
    flags = ser_notify_claim(&funcs[i], iface, di.Config, di.Config + di.ConfigLength);
    if (flags) flags |= RDCUCL_AC_TRY_COMPANION;
    status = RdcuClChAttachView(&RdcuSrClass, flags, host, dev, iface, end, NULL, &bound);
    if (status == RDCUCL_AC_COMPANION_OWNED)
        status = RdcuClChAttachView(&RdcuSrClass, 0, host, dev, iface, end, NULL, &bound);
    if (status != RDCUCL_OK) {
        rdcu_logf(2, "dos: serial: %s %04x:%04x port %u attach failed\n",
                  names[family], info.Vendor, info.Product, info.Interface);
        return status;
    }
    RdcuSrPortInfo(RdcuClChInst(bound), 0, &info);
    ser_arrival(&ports[slot], host, bound, dev, &info, &key, kinds[family]);
    rdcu_logf(2, "dos: serial: %s %04x:%04x port %u (COM%u)\n",
              names[family], info.Vendor, info.Product, info.Interface,
              (unsigned)area->ports[slot].com);
    return RDCUCL_OK;
}

static void ser_release_rx(struct ser_port *s)
{
    if (s->rx_gated && s->bound) RdcuClChHoldBulkIn(s->bound, FALSE);
    s->rx_gated = 0;
}

#if RDCU_API_V09
/* Called at the controller stop boundary, after the final Work turn. */
void rdcu_ser_stopping(RDCU_HOST *host, int gone)
{
    unsigned i;

    for (i = 0; area && i < RDCU_SER_PORTS; i++) {
        struct ser_port *s = &ports[i];
        if (s->host != host && (!s->stopping || s->identity.controller != rdcu_ser_bdf(host)))
            continue;
        s->discovering = 0;
        if (gone) ser_departed(i);
        else if (s->host == host) s->stopping = 1;
    }
}
#endif

void rdcu_ser_lost_host(RDCU_HOST *host)
{
    unsigned i;
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        struct ser_port *s = &ports[i];
        if (s->host != host) continue;
        RdcuClChQuiesce(s->bound);
        ser_release_rx(s);
        s->tx_gated = 0;
#if RDCU_API_V09
        s->stopping = 0;
#endif
        ser_absent(s);
        s->lost = 1;
    }
}

static void ser_leaving(RDCU_DEV *dev)
{
    unsigned i;
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        struct ser_port *s = &ports[i];
        if (s->dev != dev) continue;
        ser_absent(s);
        s->host = NULL;
        s->bound = NULL;
        s->dev = NULL;
        if (!s->opened) s->port = NULL;
    }
}

static void ser_close(struct ser_port *s)
{
    RdcuSrClose(s->port, RDCUSR_RUN_NONE);
    ser_release_rx(s);
#ifdef SER_ASSOCIATED
    if (ser_rx_status(s)) ser_rx_discard(s, block(s));
#endif
    block(s)->tx_busy &= RDCU_SER_TX_HALTED;
    s->tx_in_flight = s->flow_in_flight = 0;
    s->opened = s->close_owed = s->stage = s->rx_blocked = s->tx_gated = 0;
#if RDCU_API_V09
    s->reset_wait = s->settings_wait = s->resume_only = 0;
#endif
    if (!s->dev) s->port = NULL;
}

static int ser_open(struct ser_port *s)
{
    long status;
#if defined(SER_ASSOCIATED) && defined(RDCU_SER_MODEL) && !defined(UCIF_CALLBACKS_BASE_SIZE)
    struct rdcu_ser_model_callbacks table;
    UCIF_CALLBACKS *cb = &table.base;
#else
    UCIF_CALLBACKS table;
    UCIF_CALLBACKS *cb = &table;
#endif

    {
        unsigned i;
        for (i = 0; i < sizeof(table); i++) ((u8 *)&table)[i] = 0;
    }
    cb->Size = SER_CALLBACK_BASE;
    cb->Context = s;
    cb->RxData = ser_rx;
    cb->TxPull = ser_tx;
    cb->TxDone = ser_tx_done;
    cb->SerialState = ser_state;
    cb->Gone = ser_gone;
#if defined(SER_ASSOCIATED) && defined(RDCU_SER_MODEL) && !defined(UCIF_CALLBACKS_BASE_SIZE)
    if (ser_rx_status(s)) {
        cb->Size = sizeof(table);
        table.associated = ser_associated_state;
        table.span = ser_rx_span;
    }
#elif defined(UCIF_CALLBACKS_BASE_SIZE)
    /* Typed nulls check the declaration even in the compatibility profile. */
    cb->RxAssociatedState = (ser_associated_fn)0;
    cb->RxDataSpan = (ser_span_fn)0;
#ifdef SER_ASSOCIATED
    if (ser_rx_status(s)) {
        cb->Size = sizeof(table);
        cb->RxAssociatedState = ser_associated_state;
        cb->RxDataSpan = ser_rx_span;
    }
#endif
#endif
    /* Open pumps CDC reads before it accepts any line settings. */
    RdcuClChHoldBulkIn(s->bound, TRUE);
    s->rx_gated = s->tx_gated = 1;
    status = SER_OPEN(s->port, cb);
    if (status != RDCUCL_OK) {
        ser_release_rx(s);
        s->tx_gated = 0;
        /* The previous session can still be retiring its cancels. */
        if (status == RDCUSR_E_BUSY || status == RDCUCL_E_BUSY)
            rdcu_work_wake = 1;
#if RDCU_API_V09
        else if (block(s)->fe & RDCU_SER_OWNED) {
            volatile struct rdcu_ser_block *b = block(s);

            /* This reset has a terminal outcome even without an open port. */
            area->owners[s - ports].gates = RDCU_SERXFER_GATE_SETTINGS_FAILED;
            b->done_seq = b->seq;
            b->reset_ack = b->reset;
        }
#endif
        return 0;
    }
    AcDefaultDcb(&s->dcb, RDCU_SER_RX);
    s->flow.Status = s->flow.FlowPending = s->configured = 0;
    s->tx_watching = 0;
    block(s)->tx_busy = 0;
    s->opened = 1;
    return 1;
}

static void ser_snapshot(struct ser_port *s, volatile struct rdcu_ser_block *b)
{
    struct ser_settings *v = &s->next;

#if RDCU_API_V09
    volatile struct rdcu_ser_owner *owner = &area->owners[s - ports];
#endif

    v->dcb = s->dcb;
    v->seq = b->seq;
#if RDCU_API_V09
    v->reset = b->reset;
    if (v->reset != b->reset_ack) {
        owner->tx_core = owner->tx_flight = owner->tx_end = 0;
        owner->flow = 0;
        s->manual_hold = s->modem_mask = s->comm_flow = s->rx_throttle = 0;
        owner->gates = 0;
        AcDefaultDcb(&v->dcb, RDCU_SER_RX);
        if (b->fe & RDCU_SER_OWNED) v->dcb.XonLim = v->dcb.XoffLim = 0;
    }
    s->settings_failed = 0;
    owner->reset_taken = v->reset;
    v->dcb.BaudRate = ser_target(s, b);
    s->rate_due = 0;                     /* a parked completion owns only this snapshot */
#else
    v->dcb.BaudRate = b->baud;
#endif
    v->dcb.ByteSize = b->data;
    v->dcb.Parity = b->parity;
    v->dcb.StopBits = b->stop;
    v->modem = b->mcr & 3;
    v->brk = b->brk;
    v->flow = b->flow;
#if RDCU_API_V09
    if ((b->fe & RDCU_SER_OWNED) && (owner->control & 1)) {
        unsigned flow = owner->dcb_flow;
        if (!(owner->control & 8)) owner->gates &= ~RDCU_SERXFER_GATE_INITIAL_RELEASED;
        s->comm_flow = (u8)flow;
        v->flow = (flow & 1) | ((flow & 2) << 2) | ((flow & 4) >> 1);
        v->dcb.XonChar = owner->xon;
        v->dcb.XoffChar = owner->xoff;
        v->dcb.XonLim = owner->xon_lim;
        v->dcb.XoffLim = owner->xoff_lim;
        if (owner->control & 4) v->dcb.BitMask |= AC_fParity;
        else v->dcb.BitMask &= ~AC_fParity;
    }
    if (s->modem_line != b->line_gen) {
        s->modem_mask = 0;
        s->modem_line = b->line_gen;
    }
    if ((b->fe & RDCU_SER_OWNED) && v->seq != b->done_seq &&
        v->reset == b->reset_ack) {
        unsigned manual = owner->manual;
        if (manual == RDCU_SERXFER_MANUAL_SETXOFF) s->manual_hold = 1;
        else if (manual == RDCU_SERXFER_MANUAL_SETXON) {
            /* As COMM.DRV's one hold flag: an XOFF the peer sent goes too. */
            s->manual_hold = 0;
            s->flow.Status &= ~AC_fXoffHold;
        }
        else if (manual >= RDCU_SERXFER_MANUAL_SETRTS) {
            unsigned bit = manual < RDCU_SERXFER_MANUAL_SETDTR ? 2 : 1;
            s->modem_mask |= bit;
            if (manual & 1) s->modem_value |= bit;
            else s->modem_value &= ~bit;
        }
    }
    v->modem = (v->modem & ~s->modem_mask) | (s->modem_value & s->modem_mask);
#endif
    v->purge_tx = b->purge_tx;
    v->tx_purge_end = b->tx_purge_end;
    v->purge_rx = b->purge_rx;
#if RDCU_API_V09
    b->taken_tx = v->purge_tx;
    b->taken_rx = v->purge_rx;
#endif
    s->tx_watching = 0;
    s->tx_gated = s->stage = 1;
}

#if RDCU_API_V09
/* Bulk IN submitted before the boundary completes as cancelled in the
   adapter, so neither its bytes nor its in-band status reach the class.
   One that completed first is held in the class for the purge. */
static void ser_fence_rx(struct ser_port *s, int reset)
{
    RdcuClChHoldBulkIn(s->bound, TRUE);
    s->rx_gated = 1;
    RdcuClAcFenceInput(s->port->InPipe);
    if (reset) {
        RDCUCL_TOKEN t = RdcuClLock(s->port->Host);
        ULONG i;

        /* Queued states keep their line levels; their errors were the old session's. */
        for (i = 0; i < s->port->StCount; i++)
            s->port->States[(s->port->StHead + i) % UC_STATES] &=
                (AC_U16)~(AC_SS_BREAK | AC_SS_FRAMING | AC_SS_PARITY | AC_SS_OVERRUN);
        RdcuClUnlock(s->port->Host, t);
    }
}

static void ser_reset_flow(struct ser_port *s, volatile struct rdcu_ser_block *b)
{
    u8 xon = (u8)s->dcb.XonChar;

    s->resume_only = (s->flow.Status & AC_fXoffSent) ||
        ((s->flow.FlowPending || s->flow_in_flight) && s->flow.FlowChar == xon);
    s->flow.Status = 0;
    s->flow.FlowPending = s->resume_only;
    s->flow.FlowChar = xon;
    s->flow_in_flight = 0;
    s->resume_since = rdcu_ms();
    b->tx_busy &= ~RDCU_SER_TX_HALTED;
}

static int ser_resume_peer(struct ser_port *s)
{
    if (!s->resume_only) return 1;
    /* A device that never takes the character must not hold the boundary. */
    if ((s->flow.FlowPending || s->flow_in_flight) && rdcu_ms() - s->resume_since < 2000) {
        RdcuSrKick(s->port, UCK_TX);
        return 0;
    }
    s->resume_only = 0;
    s->flow.FlowPending = 0;
    return 1;
}
#endif

#if RDCU_API_V09
static void ser_log_refusal(unsigned stage, long result, const struct ser_settings *v)
{
    static const char *const steps[] = { "set-state", "control", "break", "flow" };
    static u32 last;
    static u8 logged;
    u32 now = rdcu_ms();

    /* Share the budget across ports so simultaneous refusals cannot flood E9. */
    if (logged && now - last < 1000) return;
    last = now;
    logged = 1;
    rdcu_logf(2, "dos: serial: settings refused: step %s result %ld baud %lu bits %lu parity %lu stop %lu modem %02lx flow %02lx\n",
              steps[stage - 1], result, (unsigned long)v->dcb.BaudRate,
              (unsigned long)v->dcb.ByteSize, (unsigned long)v->dcb.Parity,
              (unsigned long)v->dcb.StopBits, (unsigned long)v->modem, (unsigned long)v->flow);
}
#endif

static void ser_changes(struct ser_port *s, volatile struct rdcu_ser_block *b)
{
    const struct ser_settings *v = &s->next;
    UCIF_OP op = { 0, 0, { 0 } };
    unsigned kick = 0;
    long result;

    if (s->stage == 1) {
#if RDCU_API_V09
        if (v->reset != b->reset_ack || s->purge_rx != v->purge_rx)
            ser_fence_rx(s, v->reset != b->reset_ack);
#endif
        if (!s->configured || s->line_refused || s->dcb.BaudRate != v->dcb.BaudRate ||
            s->dcb.ByteSize != v->dcb.ByteSize || s->dcb.Parity != v->dcb.Parity ||
            s->dcb.StopBits != v->dcb.StopBits) {
            result = RdcuSrSetState(s->port, &v->dcb,
                                   AC_mBaudRate | AC_mByteSize | AC_mParity | AC_mStopBits);
            s->line_refused = result != RDCUCL_OK;
#if RDCU_API_V09
            if (result != RDCUCL_OK) {
                s->settings_failed = 1;
                ser_log_refusal(s->stage, result, v);
            }
#endif
        }
#if RDCU_API_V09
        if (v->reset == b->reset_ack)
#endif
            s->dcb = v->dcb;
        s->stage++;
    }
    /* The engine can fill its control queue. Resume at the refused
       operation so the ones already accepted are not queued twice. */
    for (; s->stage <= 4; s->stage++) {
        u8 value, *last;

        if (s->stage == 2) {
            op.Op = UCOP_CONTROL;
            op.Value = value = v->modem;
            last = &s->last_modem;
        } else if (s->stage == 3) {
            op.Op = UCOP_BREAK;
            value = v->brk != 0;
            op.Value = value ? 0xFFFF : 0;
            last = &s->last_brk;
        } else {
            op.Op = UCOP_FLOW;
            value = v->flow & 2;
            op.Value = value ? UCIF_FLOW_CTS | UCIF_FLOW_RTS : 0;
            last = &s->last_flow;
        }
        if (s->configured && *last == value) continue;
        result = RdcuSrControl(s->port, &op);
        if (result == RDCUSR_E_FULL) return;
#if RDCU_API_V09
        if (result != RDCUCL_OK) {
            s->settings_failed = 1;
            ser_log_refusal(s->stage, result, v);
            continue;
        }
#endif
        *last = value;
    }
    s->configured = 1;
#if RDCU_API_V09
    if (v->reset != b->reset_ack) {
        ser_reset_flow(s, b);
        s->dcb = v->dcb;
        s->reset_wait = 1;
    }
#endif
    s->dcb.BitMask &= ~(AC_fOutX | AC_fInX);
    if (v->flow & 1) s->dcb.BitMask |= AC_fOutX;
    else s->flow.Status &= ~AC_fXoffHold;
    if (v->flow & 8) s->dcb.BitMask |= AC_fInX;
    if (s->purge_tx != v->purge_tx) {
        kick |= UCK_PURGE_TX;
        /* A deferred completion can already have passed the boundary. */
        s->tx_in_flight = 0;
        if ((u16)(v->tx_purge_end - b->tx_rd) <= (u16)(b->tx_wr - b->tx_rd))
            b->tx_rd = v->tx_purge_end;
        s->purge_tx = v->purge_tx;
    }
    if (s->purge_rx != v->purge_rx) {
        kick |= UCK_PURGE_RX;
        ser_rx_discard(s, b);
        s->rx_blocked = 0;
        s->purge_rx = v->purge_rx;
    }
    SER_SETTINGS_KICK(kick);
    if (kick) RdcuSrKick(s->port, kick);
#if RDCU_API_V09
    s->settings_wait = 1;
#else
    b->done_seq = v->seq;
#endif
    s->stage = 0;
}

static void ser_rx_resume(struct ser_port *s, u16 used)
{
    if ((s->flow.Status & AC_fXoffSent) &&
        (!(s->dcb.BitMask & AC_fInX) || used < s->dcb.XonLim || !used)) {
        s->flow.FlowChar = (u8)s->dcb.XonChar;
        s->flow.FlowPending = 1;
        s->flow.Status &= ~AC_fXoffSent;
    }
}

/* A live port's wake retires only after reaching its serial work.
   Snapshot work that parks is checked again after class service. */
static int ser_pass(struct ser_port *s)
{
    volatile struct rdcu_ser_block *b = block(s);
    unsigned kick = 0;
    int serviced = 1;
    u16 used;

#if RDCU_API_V09
    if (b->line_gen != b->line_ack) {
        if (s->rate_gen != b->line_gen) s->rate_override = 0;
        b->line_ack = b->line_gen;
        s->rate_due = 1;
    }
#endif
    if (s->lost || s->close_owed || !s->port || !s->dev || !b->present) return 0;
#if RDCU_API_V09
    /* Arrival can run in the same worker turn as restart. The shell
       must retire the old COMM attachment before another open. */
    if (area->owners[s - ports].live && area->owners[s - ports].gen != b->gen) return 0;
    if (s->close_wait) return 0;
    if (s->close_reset || (!(b->fe & RDCU_SER_OPEN) && b->reset != b->reset_ack)) {
        const struct ser_settings *v = &s->next;

        if (!s->close_reset) {
            ser_snapshot(s, b);
            s->close_reset = 1;
            if (s->opened) {
                ser_fence_rx(s, 1);
                ser_reset_flow(s, b);
                s->tx_in_flight = 0;
                RdcuSrKick(s->port, UCK_PURGE_TX | UCK_PURGE_RX);
            }
        }
        if (s->opened) {
            if (!ser_resume_peer(s)) return 0;
            ser_close(s);
        }
        AcDefaultDcb(&s->dcb, RDCU_SER_RX);
        b->tx_busy = 0;
        if ((u16)(v->tx_purge_end - b->tx_rd) <= (u16)(b->tx_wr - b->tx_rd))
            b->tx_rd = v->tx_purge_end;
        ser_rx_discard(s, b);
        s->purge_tx = v->purge_tx;
        s->purge_rx = v->purge_rx;
        s->stage = s->close_reset = s->tx_gated = 0;
        s->close_wait = 1;
        return 1;
    }
#endif
    if (!(b->fe & RDCU_SER_OPEN)) {
        if (s->opened) ser_close(s);
        return 1;
    }
    if (!s->opened) {
#if RDCU_API_V09
        if ((b->fe & RDCU_SER_OWNED) && b->reset == b->reset_ack &&
            area->owners[s - ports].gates & RDCU_SERXFER_GATE_SETTINGS_FAILED) {
            b->done_seq = b->seq;
            return 0;
        }
#endif
        if (!ser_open(s)) return 0;
        ser_snapshot(s, b);
    } else if (!s->stage &&
#if RDCU_API_V09
               !s->settings_wait &&
#endif
               ser_pending(s, b)) {
        ser_snapshot(s, b);
    }
    if (s->stage) ser_changes(s, b);
#if RDCU_API_V09
    if (s->settings_wait) {
        if (!s->reset_wait && !(b->fe & RDCU_SER_OWNED))
            ser_rx_resume(s, (u16)(b->rx_wr - b->rx_rd));
        return 1;
    }
#endif
    if (s->stage || ser_pending(s, b)) {
        if (b->tx_wr != b->tx_rd) RdcuSrKick(s->port, UCK_TX);
        return 1;
    }
    used = (u16)(b->rx_wr - b->rx_rd);
#if RDCU_API_V09
    if (b->fe & RDCU_SER_OWNED) {
        UCIF_OP modem = { UCOP_CONTROL, 0, { 0 } };
        ser_user_flow(s, used, 0);
        modem.Value = (b->mcr & ~s->modem_mask) | (s->modem_value & s->modem_mask);
        if (s->rx_throttle) modem.Value &= ~((s->comm_flow >> 5 & 1) * 2 | (s->comm_flow >> 6 & 1));
        if (modem.Value != s->last_modem) {
            long result = RdcuSrControl(s->port, &modem);
            if (result == RDCUCL_OK) s->last_modem = (u8)modem.Value;
            else if (result == RDCUSR_E_FULL) {
                rdcu_work_wake = 1;
                serviced = 0;
            }
        }
    } else
#endif
        ser_rx_resume(s, used);
    if (b->tx_wr != b->tx_rd || s->flow.FlowPending) kick |= UCK_TX;
    if (s->rx_blocked && used < RDCU_SER_RX) {
        s->rx_blocked = 0;
        kick |= UCK_RX;
    }
    if (kick) RdcuSrKick(s->port, kick);
    return serviced;
}

/* The pinned core can give up without a distinct completion. Start
   the interval only after the pass has given it a chance to pull. */
static void ser_tx_watch(struct ser_port *s, volatile struct rdcu_ser_block *b)
{
    u32 now;

    if (b->tx_wr == b->tx_rd || (b->tx_busy & RDCU_SER_TX_BUSY) ||
        s->tx_gated || s->stage || ser_pending(s, b) ||
        (s->flow.Status & AC_fXoffHold) || ser_cts_hold(s)) {
        s->tx_watching = 0;
        return;
    }
    if (b->tx_busy & RDCU_SER_TX_HALTED) return;
    now = rdcu_ms();
    if (!s->tx_watching) {
        s->tx_since = now;
        s->tx_watching = 1;
    } else if (now - s->tx_since >= 5000) {
        b->tx_busy |= RDCU_SER_TX_HALTED;
    }
}

int rdcu_ser_take(int failed)
{
    if ((!area && !failed) || !request) return 0;
    if (request->state != RDCU_RQ_NEW && !(failed && request->state == RDCU_RQ_TAKEN)) return 0;
    if (failed) {
        struct rdcu_ser_rq *rq = (struct rdcu_ser_rq *)request->lin;
        if (rq) rq->status = 0xFFFF;
        /* A parked pass must not answer a later use of this slot. */
        serving_request = NULL;
        request->state = RDCU_RQ_DONE;
        return 0;
    }
    request->state = RDCU_RQ_TAKEN;
    return 1;
}

static void ser_close_gone(void)
{
    unsigned i;
    for (i = 0; i < RDCU_SER_PORTS; i++)
        if (ports[i].close_owed) ser_close(&ports[i]);
}

static void ser_left(RDCU_DEV *dev)
{
    (void)dev;
    ser_close_gone();
}

static void ser_service(void)
{
    struct rdcu_ser_rq *rq = NULL;
    unsigned i, first = RDCU_SER_PORTS;
    int purge_owed = 0;
#if RDCU_API_V09
    u32 turn = ser_turn;
    unsigned passed = 0;

    if (ser_poll && (*ser_poll & RDCU_SER_POLL_HELD)) return;
    serving = 1;
#endif

    if (request && request->state == RDCU_RQ_TAKEN) {
        serving_request = request;
        rq = (struct rdcu_ser_rq *)request->lin;
        if (area && rq && rq->area == (u32)area && rq->op == RDCU_SER_PASS &&
            rq->port < RDCU_SER_PORTS) {
            struct ser_port *s;
            volatile struct rdcu_ser_block *b;

            first = rq->port;
            s = &ports[first];
            b = block(s);
#if RDCU_API_V09
            if (ser_pass(s)) passed |= 1u << first;
#else
            ser_pass(s);
#endif
            purge_owed = s->purge_tx != b->purge_tx || s->purge_rx != b->purge_rx;
        }
    }
    if (area)
        for (i = 0; i < RDCU_SER_PORTS; i++) {
            if (i == first) continue;
#if RDCU_API_V09
            if (ser_pass(&ports[i])) passed |= 1u << i;
#else
            ser_pass(&ports[i]);
#endif
        }
    RdcuClChService(&RdcuSrClass);
    /* An absence owed behind a class entry can finish in its service. */
    ser_close_gone();
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        struct ser_port *s = &ports[i];
        volatile struct rdcu_ser_block *b;

#if RDCU_API_V09
        volatile struct rdcu_ser_owner *owner;

        if (!area) break;
        b = block(s);
        owner = &area->owners[i];
        if (s->close_wait && b->present && s->port) {
            if (s->port->ClosesLeft || s->port->CtlBusy) {
                rdcu_work_wake = 1;
                continue;
            }
            b->done_seq = s->next.seq;
            b->reset_ack = s->next.reset;
            b->applied_tx = s->next.purge_tx;
            b->applied_rx = s->next.purge_rx;
            s->close_wait = 0;
            if ((b->fe & RDCU_SER_OPEN) || ser_pending(s, b)) rdcu_work_wake = 1;
        }
#endif
        if (!s->opened) continue;
        b = block(s);
        if (!b->present || !(b->fe & RDCU_SER_OPEN)) continue;
#if RDCU_API_V09
        if (s->settings_wait) {
            if (s->port->OpCount || s->port->CtlBusy || s->port->OpenPending ||
                !ser_resume_peer(s)) {
                rdcu_work_wake = 1;
                continue;
            }
            /* The class work for this snapshot has returned. A declined
               control still completes it; a refused one sets the failure. */
            if (s->settings_failed) owner->gates |= RDCU_SERXFER_GATE_SETTINGS_FAILED;
            else owner->gates &= ~RDCU_SERXFER_GATE_SETTINGS_FAILED;
            if (!(s->settings_failed && (b->fe & RDCU_SER_OWNED) &&
                  (s->reset_wait || ((owner->control & 1) && !(owner->control & 8)))))
                s->settings_failed = 0;
            b->applied_tx = s->next.purge_tx;
            b->applied_rx = s->next.purge_rx;
            b->done_seq = s->next.seq;
            if (s->reset_wait) b->reset_ack = s->next.reset;
            s->reset_wait = s->settings_wait = 0;
        }
#endif
        /* An owned initialization that failed leaves the session unusable. */
        if (s->tx_gated && !s->stage
#if RDCU_API_V09
            && !s->settings_failed
#endif
        ) {
            unsigned kick = UCK_TX;
            if (ser_pending(s, b)) {
                rdcu_work_wake = 1;
                continue;
            }
            /* A deferred pull can run while class work is parked on a control transfer. */
            if (s->rx_gated) {
                ser_release_rx(s);
                kick |= UCK_RX;
            }
            s->tx_gated = 0;
            RdcuSrKick(s->port, kick);
#if RDCU_API_V09
            owner->gates |= RDCU_SERXFER_GATE_INITIAL_RELEASED;
#endif
        }
        ser_tx_watch(s, b);
#if RDCU_API_V09
        if (b->reset != b->reset_ack) continue;
        owner->tx_core = s->flow.FlowPending != 0;
        owner->tx_flight = s->tx_in_flight + s->flow_in_flight;
        owner->tx_end = (u16)(b->tx_rd + s->tx_in_flight);
        owner->flow = (s->manual_hold ? RDCU_SERXFER_FLOW_MANUAL_HOLD : 0) |
                      ((s->flow.Status & AC_fXoffHold) ? RDCU_SERXFER_FLOW_REMOTE_HOLD : 0) |
                      ((s->flow.Status & AC_fXoffSent) ? RDCU_SERXFER_FLOW_XOFF_SENT : 0) |
                      ((b->tx_busy & RDCU_SER_TX_HALTED) ? RDCU_SERXFER_FLOW_TX_HALTED : 0) |
                      (!(b->tx_busy & RDCU_SER_TX_BUSY) ? RDCU_SERXFER_FLOW_BRIDGE_IDLE : 0);
#endif
    }
#if RDCU_API_V09
    if (area && ser_poll && turn == ser_turn) {
        for (i = 0; i < RDCU_SER_PORTS; i++) {
            const struct ser_port *s = &ports[i];
            const volatile struct rdcu_ser_block *b = block(s);
            /* A mark can survive the attachment it was published for. */
            if (!b->present)
                passed |= 1u << i;
            else if ((passed & (1u << i)) &&
                     (!b->com || s->lost || s->close_owed || s->stage ||
                      s->settings_wait || s->close_wait || ser_pending(s, b)))
                passed &= ~(1u << i);
        }
        *ser_poll |= ((u32)passed << 24) & (*ser_poll << 8);
    }
#endif
#if RDCU_API_V09
    serving = 0;
#endif
    if (serving_request) {
        struct rdcu_req *served = serving_request;
        serving_request = NULL;
        if (purge_owed) {
            const struct ser_port *s = &ports[first];
            volatile struct rdcu_ser_block *b = block(s);

            /* A full control queue can defer the purge. Keep the caller
               waiting for the space it asked for while the session lives. */
            if (b->present && (b->fe & RDCU_SER_OPEN) && s->opened) {
                rdcu_work_wake = 1;
                return;
            }
        } else if (first != RDCU_SER_PORTS) {
            rq->status = 0;
        }
        served->state = RDCU_RQ_DONE;
    } else if (request && request->state == RDCU_RQ_TAKEN) {
        /* A take during a park can have spent its wake resuming this pass. */
        rdcu_work_wake = 1;
    }
}

static void ser_tick(void)
{
    unsigned i;

#if RDCU_API_V09
    if (ser_poll && (*ser_poll & RDCU_SER_POLL_HELD)) return;
#endif
    RdcuClChTick(&RdcuSrClass);
    if (!area) return;
    /* A reader can make room without asking the worker for a pass. */
    for (i = 0; i < RDCU_SER_PORTS; i++) {
        volatile struct rdcu_ser_block *b = block(&ports[i]);

#if RDCU_API_V09
        if (b->present && b->reset != b->reset_ack) {
            rdcu_work_wake = 1;
            break;
        }
#endif
        if (ports[i].rx_blocked && b->present && (b->fe & RDCU_SER_OPEN) &&
            (u16)(b->rx_wr - b->rx_rd) < RDCU_SER_RX) {
            rdcu_work_wake = 1;
            break;
        }
    }
}

static const RDCUCL_CB_ROW row = {
    "serial", 2, 2, ser_attach, ser_leaving, ser_left, ser_service, ser_tick
};

static const RDCUCL_CB_ROW bridge_row = {
    "serial-bridge", 0xFF, RDCUCL_CB_ANY, ser_bridge_attach, NULL, NULL, NULL, NULL
};

void rdcu_ser_register(void)
{
    if (disabled) return;
    /* Both rows or neither (record 0016, section 13.8). */
    if (RdcuClCbRoom() < 2 || RdcuClCbRegister(&row) != RDCUCL_OK ||
        RdcuClCbRegister(&bridge_row) != RDCUCL_OK)
        rdcu_log("dos: serial: the class was not registered\n");
}
