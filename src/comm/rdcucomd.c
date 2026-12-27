/* rdcucomd.c - portable COMM dispatch (design record 0016, step 7e).
   Written new in rdc-usb-dos. IBMSETUP.ASM supplies the discovery and
   task-switch rules. CCOM.ASM and IBMCOM.ASM give the export results. */
#include "rdcucomd.h"
#include "rdcucsv.h"
/* The Windows client uses the staging declarations in either DOS build profile. */
#if defined(RDCU_API_V09)
#undef RDCU_API_V09
#endif
#define RDCU_API_V09 1
#include "../include/rdcuapi.h"

#define COMD_STALLED_MS 30000UL  /* IBMCOM.INC, Timeout */
/* Windows 3.1 DDK, 286/COMM/IBMLPT.ASM and INC/WINDOWS.H. */
#define COMD_CE_PTO 0x0200u
#define COMD_CE_IOE 0x0400u
#define COMD_CE_DNS 0x0800u
#define COMD_CE_OOP 0x1000u
#define COMD_USB_LEASE_TURNS 3
#define COMD_USB_RELEASE_TRIES 4
#define COMD_USB_LEASE_MS 110UL
#define COMD_USB_CALL_MS 55UL
#define COMD_USB_FAILED 1
#define COMD_USB_RETAKE 2
#define COMD_USB_RETAKE_PENDING 3
#define COMD_USB_HOLD_CONFIRMED 1
#define COMD_USB_HOLD_UNCERTAIN 2
#define COMD_USB_INIT_RETRY 2
#define COMD_USB_INIT_CONFLICT 3
#define COMD_LPT_DRAIN_MS 2000UL
#define COMD_LPT_RETRY_MS 55UL
#define COMD_LPT_TURN_MS (2 * COMD_LPT_RETRY_MS)
#define COMD_LPT_MORE 2
#define COMD_LPT_ERROR 4
#define COMD_PRINTER_RESERVED 1
#define COMD_PRINTER_RETIRED 2
#define COMD_IF 0x200u
#define COMD_CHUNK 16u
#define COMD_NO_ADDRESS 0xFFFFFFFFUL
#define COMD_BIOS_DAY_TICKS 0x1800B0UL
/* Cover a call spanning the longest deadline (COMD_STALLED_MS). */
#define COMD_BIOS_WRAP_TICKS 1024UL

/* Queue operations are shared. The per-kind table owns discovery and
   operations that touch the UART, USB rings, or printer BIOS. */
struct comd_ops {
    struct rdcu_comd_port *(*port)(struct rdcu_comd *, unsigned);
    int (*open)(struct rdcu_comd *, struct rdcu_comd_port *, unsigned,
                const struct rdcu_cq_dcb RDCU_CQ_FAR *);
    int (*close)(struct rdcu_comd *, struct rdcu_comd_port *);
    int (*setdcb)(struct rdcu_comd *, struct rdcu_comd_port *, const struct rdcu_cq_dcb *,
                  unsigned);
    void (*kick)(struct rdcu_comd_port *, unsigned long);
    int (*ext)(struct rdcu_comd *, struct rdcu_comd_port *, int, unsigned);
    int (*brk)(struct rdcu_comd *, struct rdcu_comd_port *, int, unsigned);
    int (*flush)(struct rdcu_comd *, struct rdcu_comd_port *, int, unsigned);
    void (*timer)(struct rdcu_comd *);
    int (*assignment)(struct rdcu_comd *, unsigned);
};

#define COMD_USB_MAX_COM RDCU_COMD_COMS
#define COMD_LPT_TASK_BIT(id) (1u << (COMD_USB_MAX_COM + (id) - RDCU_COMD_LPT_FIRST))
#define COMD_USB_OPEN_MS 2000UL
#define COMD_USB_PORT_BYTES (RDCU_SERXFER_SLOTS * RDCU_SERPORT_BYTES)

/* Nonnegative PORTS results are slot indices. */
enum comd_usb_result {
    COMD_USB_UNAVAILABLE = -1,
    COMD_USB_STOPPED = -2,
    COMD_USB_REFUSED = -3,
    COMD_USB_BUSY = -4,
    COMD_USB_AWAY = -5,
    COMD_USB_NODEV = -6,
    COMD_USB_INVALID = -7,
    COMD_USB_EMPTY = -8,
    COMD_USB_NO_MATCH = -9
};

static void usb_open_trace(struct rdcu_comd *d, unsigned reason);
static unsigned comd_enter(struct rdcu_comd *d);
static void comd_leave(struct rdcu_comd *d, unsigned flags);
static void usb_shutdown(struct rdcu_comd *d);
static int comd_reactivate_uarts(struct rdcu_comd *d);
static int comd_task_start(struct rdcu_comd *d);
static void comd_task_stop(struct rdcu_comd *d, int stop);
static int comd_task_matches(struct rdcu_comd *d, unsigned window, unsigned long serial);
static void comd_task_retire_idle(struct rdcu_comd *d);
static void comd_task_wake(struct rdcu_comd *d);
static unsigned lpt_drain(struct rdcu_comd *d, unsigned ports, unsigned flags,
                          unsigned long deadline, int *stopped);
static void lpt_new_run(struct rdcu_comd *d, struct rdcu_comd_port *p);

static struct rdcu_comd_port *usb_record(struct rdcu_comd *d, unsigned id)
{
    return id < RDCU_COMD_UARTS ? &d->uart[id] : &d->usb_extra[id - RDCU_COMD_UARTS];
}

static int usb_has_tokens(struct rdcu_comd *d)
{
    unsigned id;

    for (id = 0; id < COMD_USB_MAX_COM; id++)
        if (usb_record(d, id)->usb_token)
            return 1;
    return 0;
}

static void usb_end_port(struct rdcu_comd_port *p)
{
    p->usb_ended = COMD_USB_FAILED;
    p->usb_retries = 0;
    (void)rdcu_cq_flush(&p->cq, 0);
    p->cq.txim = 0;
    p->cq.xoff_held = p->cq.xoff_char = 0;
    p->usb_remote_tx = p->usb_tx_active = 0;
    p->cq.err |= RDCU_CQ_CE_MODE;
}

/* A changed installation or staging segment cannot answer for an old owner. */
static void usb_new_epoch(struct rdcu_comd *d)
{
    unsigned id, flags = comd_enter(d);

    for (id = 0; id < COMD_USB_MAX_COM; id++) {
        struct rdcu_comd_port *p = usb_record(d, id);

        if (p->usb_token) {
            p->usb_token = 0;
            p->closing = p->usb_held = p->usb_retries = 0;
            if (p->open)
                usb_end_port(p);
        }
    }
    comd_leave(d, flags);
}

static void comd_usb_unmap(struct rdcu_comd *d, int failed)
{
    struct rdcu_comd_usb *usb = &d->usb;
    unsigned selector = usb->selector;

    if (failed && usb->segment)
        usb->failed_mapping = 1;
    usb->selector = usb->segment = 0;
    if (selector)
        (void)d->host.usb_descriptor(d->host.io.ctx, 1, selector, 0);
}

static int comd_usb_interrupt(struct rdcu_comd *d)
{
    return d->host.usb_interrupt(d->host.io.ctx,
                                d->host.mode == RDCU_COMD_STANDARD,
                                &d->usb.regs);
}

static struct rdcu_comd_rm *comd_usb_regs(struct rdcu_comd *d, unsigned ax)
{
    struct rdcu_comd_rm *r = &d->usb.regs;
    unsigned char *bytes = (unsigned char *)r;
    unsigned i;

    for (i = 0; i < sizeof(*r); i++)
        bytes[i] = 0;
    r->ax = (unsigned short)ax;
    return r;
}

static int comd_usb_signature(const struct rdcu_comd_rm *r)
{
    return (r->ax & 255u) == 255u && r->bx == RDCU_MX_BX && r->cx == RDCU_MX_CX;
}

/* RDCB through its state byte. DPMI 0002h provides a shared alias
   to inspect; COMM owns and configures only the staging selector. */
static int comd_usb_public(struct rdcu_comd *d, const struct rdcu_comd_rm *r)
{
    const unsigned char RDCU_CQ_FAR *p;
    unsigned address = r->es;
    void *ctx = d->host.io.ctx;

    if (r->di > 0xffffu - RDCU_PB_STATE ||
        ((unsigned long)address << 4) + r->di + RDCU_PB_STATE >= 0x100000UL)
        return COMD_USB_INVALID;
    if (d->host.mode == RDCU_COMD_STANDARD) {
        address = d->host.usb_descriptor(ctx, 2, address, 0);
        if (!address)
            return COMD_USB_UNAVAILABLE;
    }
    p = d->host.usb_memory(ctx, address) + r->di;
    if (p[0] != 'R' || p[1] != 'D' || p[2] != 'C' || p[3] != 'B' ||
        (p[RDCU_PB_VERSION] | (unsigned)p[RDCU_PB_VERSION + 1] << 8) != r->dx ||
        (p[RDCU_PB_SIZE] | (unsigned)p[RDCU_PB_SIZE + 1] << 8) <= RDCU_PB_STATE)
        return COMD_USB_INVALID;
    return p[RDCU_PB_STATE] == RDCU_ST_SERVING ? 0 : COMD_USB_STOPPED;
}

static void comd_usb_identity(struct rdcu_comd *d, unsigned id,
                              unsigned version, unsigned long installation)
{
    struct rdcu_comd_usb *usb = &d->usb;

    if (usb->installation != installation || usb->version != version || usb->id != id) {
        comd_usb_unmap(d, 0);
        usb->assignments = 0;
        usb_new_epoch(d);
        usb->installation = installation;
        usb->version = version;
        usb->id = id;
    }
}

static int comd_usb_map(struct rdcu_comd *d, unsigned segment)
{
    struct rdcu_comd_usb *usb = &d->usb;
    void *ctx = d->host.io.ctx;

    if (usb->segment != segment) {
        if (usb->segment)
            usb_new_epoch(d);
        comd_usb_unmap(d, 0);
    }

    if (d->host.mode == RDCU_COMD_STANDARD && !usb->selector) {
        usb->selector = d->host.usb_descriptor(ctx, 0, 0, 1);
        if (!usb->selector ||
            !d->host.usb_descriptor(ctx, 7, usb->selector, (unsigned long)segment << 4) ||
            !d->host.usb_descriptor(ctx, 8, usb->selector, RDCU_SERXFER_STAGE_BYTES - 1))
            return 0;
    }
    usb->segment = segment;
    return 1;
}

static int comd_usb_row_count(unsigned long length)
{
    if (length > COMD_USB_PORT_BYTES || length % RDCU_SERPORT_BYTES)
        return -1;
    return (int)(length / RDCU_SERPORT_BYTES);
}

static int comd_usb_ports(struct rdcu_comd *d, unsigned id)
{
    struct rdcu_comd_usb *usb = &d->usb;
    struct rdcu_comd_rm *r;
    unsigned char RDCU_CQ_FAR *req = d->host.usb_memory(d->host.io.ctx,
                                       usb->selector ? usb->selector : usb->segment);
    const unsigned char RDCU_CQ_FAR *row;
    unsigned i, indices = 0, coms = 0;
    unsigned long length = 0;
    int count, match = COMD_USB_NO_MATCH;

    for (i = 0; i < RDCU_REQ_BYTES; i++)
        req[i] = 0;
    req[RDCU_REQ_FN] = RDCU_FN_SER_PORTS;
    req[RDCU_REQ_STATUS] = 0xff;    /* Require a completed request as well as AX. */
    req[RDCU_REQ_BUFLEN] = COMD_USB_PORT_BYTES;
    req[RDCU_REQ_BUF] = RDCU_SERXFER_STAGE_RESULT;
    req[RDCU_REQ_BUF + 2] = (unsigned char)usb->segment;
    req[RDCU_REQ_BUF + 3] = (unsigned char)(usb->segment >> 8);
    r = comd_usb_regs(d, (usb->id << 8) | RDCU_AL_CALL);
    r->es = (unsigned short)usb->segment;
    r->bx = RDCU_SERXFER_STAGE_REQ;
    if (!comd_usb_interrupt(d))
        return COMD_USB_REFUSED;
    switch (r->ax) {
    case RDCU_E_BUSY: return COMD_USB_BUSY;
    case RDCU_E_AWAY: return COMD_USB_AWAY;
    case RDCU_E_NODEV: return COMD_USB_NODEV;
    case RDCU_E_OK: break;
    default: return COMD_USB_REFUSED;
    }
    if (req[RDCU_REQ_STATUS] || req[RDCU_REQ_STATUS + 1])
        return COMD_USB_INVALID;

    for (i = 4; i != 0; i--)
        length = (length << 8) | req[RDCU_REQ_RETLEN + i - 1];
    count = comd_usb_row_count(length);
    if (count < 0)
        return COMD_USB_INVALID;

    row = req + RDCU_SERXFER_STAGE_RESULT;
    for (; count; count--, row += RDCU_SERPORT_BYTES) {
        unsigned com = row[RDCU_SERPORT_COM];
        unsigned index = row[RDCU_SERPORT_INDEX];
        unsigned com_bit, index_bit;

        /* DOS assigns COM1 through COM9. An empty assigned slot counts. */
        if (!com || com > COMD_USB_MAX_COM || index >= RDCU_SERXFER_SLOTS)
            return COMD_USB_INVALID;
        com_bit = 1u << com;
        index_bit = 1u << index;
        if ((coms & com_bit) || (indices & index_bit))
            return COMD_USB_INVALID;
        coms |= com_bit;
        indices |= index_bit;
        if (com == id + 1)
            match = (int)index;
    }
    usb->assignments = coms;
    return length ? match : COMD_USB_EMPTY;
}

enum rdcu_comd_usb_limit rdcu_comd_usb_limit(const struct rdcu_comd_host *host)
{
    if (host->mode == RDCU_COMD_STANDARD && !host->win31)
        return RDCU_COMD_USB_NO_DPMI;
    return RDCU_COMD_USB_AVAILABLE;
}

/* Export calls are serialized in task context. The IRQ and SYSTEM timer
   never use this frame or the staging block. PORTS success also establishes
   that the DOS shell admitted access to its running core. */
static int comd_usb_refresh(struct rdcu_comd *d, unsigned id)
{
    struct rdcu_comd_usb *usb = &d->usb;
    struct rdcu_comd_rm *r;
    unsigned mx;
    int outcome = COMD_USB_UNAVAILABLE;

    if (rdcu_comd_usb_limit(&d->host) ||
        d->host.mode == RDCU_COMD_ENHANCED || id >= COMD_USB_MAX_COM || usb->busy ||
        !d->host.usb_interrupt || !d->host.usb_memory ||
        (d->host.mode == RDCU_COMD_STANDARD && !d->host.usb_descriptor))
        return COMD_USB_UNAVAILABLE;

    {
        unsigned flags = comd_enter(d);

        if (!(flags & COMD_IF)) {
            comd_leave(d, flags);
            return COMD_USB_REFUSED;
        }
        usb->busy = 1;
        comd_leave(d, flags);
    }
    for (mx = RDCU_MX_FIRST; mx <= 255; mx++) {
        r = comd_usb_regs(d, (mx << 8) | RDCU_AL_CHECK);
        if (!comd_usb_interrupt(d))
            goto done;
        if (comd_usb_signature(r) && r->es &&
            (r->dx >> 8) == RDCU_API_MAJOR && r->dx >= RDCU_API_VERSION_12) {
            outcome = comd_usb_public(d, r);
            if (outcome == COMD_USB_UNAVAILABLE)
                goto done;
            if (outcome != COMD_USB_INVALID)
                break;
        }
    }
    if (mx > 255) {
        comd_usb_identity(d, 0, 0, 0);
        outcome = COMD_USB_UNAVAILABLE;
        goto done;
    }

    comd_usb_identity(d, mx, r->dx, ((unsigned long)r->es << 16) | r->di);
    if (outcome == COMD_USB_STOPPED)
        goto done;

    outcome = COMD_USB_UNAVAILABLE;
    r = comd_usb_regs(d, (mx << 8) | RDCU_AL_SER_STAGE);
    if (!comd_usb_interrupt(d) || !comd_usb_signature(r) || !r->dx)
        goto done;
    if ((unsigned long)r->dx * 16 + RDCU_SERXFER_STAGE_BYTES > 0x100000UL ||
        !comd_usb_map(d, r->dx))
        goto done;
    if (usb->failed_mapping) {
        usb->failed_mapping = 0;
        usb_open_trace(d, 'm');
    }

    outcome = comd_usb_ports(d, id);
done:
    if (outcome < 0 && !usb_has_tokens(d))
        comd_usb_unmap(d, 1);
    {
        unsigned flags = comd_enter(d);

        usb->busy = 0;
        comd_leave(d, flags);
    }
    return outcome;
}

static unsigned comd_enter(struct rdcu_comd *d)
{
    return d->host.enter(d->host.io.ctx);
}

static void comd_leave(struct rdcu_comd *d, unsigned flags)
{
    d->host.leave(d->host.io.ctx, flags);
}

static unsigned long comd_now(struct rdcu_comd *d)
{
    return d->host.now(d->host.io.ctx);
}

/* The BIOS Data Area count returns to zero at midnight (INT 1Ah/AH=00h). */
static unsigned long rdcu_comd_bios_elapsed(unsigned long last, unsigned long tick)
{
    unsigned long elapsed;

    if (tick >= last)
        elapsed = tick - last;
    else if (last < COMD_BIOS_DAY_TICKS &&
             COMD_BIOS_DAY_TICKS - last + tick <= COMD_BIOS_WRAP_TICKS)
        elapsed = COMD_BIOS_DAY_TICKS - last + tick;
    else
        return 0;  /* The caller rebases without advancing deadlines. */

    /* Each tick is about 55 ms. Shifts avoid a 16-bit runtime helper. */
    return (((elapsed << 3) - elapsed) << 3) - elapsed;
}

unsigned long rdcu_comd_clock_update(struct rdcu_comd_clock *clock,
                                     unsigned long tick)
{
    unsigned long elapsed = rdcu_comd_bios_elapsed(clock->tick, tick);

    clock->ms += elapsed;
    clock->tick = tick;
    return clock->ms;
}

static void comd_events(struct rdcu_comd_port *p)
{
    /* SETQUE can run before a port reopens. Keep the close snapshot. */
    if (p->closed)
        return;
    p->events.word = (unsigned short)p->cq.evt;
    p->events.modem = p->ur.modem;
}

/* Collect before a task operation can rearm a trigger and clear its cause. */
static unsigned comd_collect(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    if (!p->usb_opened && p->cq.dcb.Id < RDCU_COMD_LPT_FIRST &&
        p->window && d->host.notify && !p->closing && !d->suspended)
        return (unsigned)(d->host.task_notify ? rdcu_cq_notify_begin(&p->cq) :
                                                rdcu_cq_notify(&p->cq));
    return 0;
}

/* USER can call back into COMM, so restore the flags before posting. */
static void comd_finish(struct rdcu_comd *d, struct rdcu_comd_port *p,
                        unsigned id, unsigned flags, unsigned cause)
{
    unsigned window = p->window;
    int posted;

    comd_events(p);
    p->task_busy = 0;
    cause |= comd_collect(d, p);
    comd_leave(d, flags);
    if (cause) {
        posted = d->host.notify(d->host.io.ctx, id, window, cause);
        if (d->host.task_notify) {
            flags = comd_enter(d);
            rdcu_cq_notify_finish(&p->cq, posted);
            comd_leave(d, flags);
        }
    }
}

static void comd_dcb(struct rdcu_cq_dcb *dest,
                     const struct rdcu_cq_dcb RDCU_CQ_FAR *src,
                     unsigned id)
{
    unsigned i;
    unsigned char *out = (unsigned char *)dest;
    const unsigned char RDCU_CQ_FAR *in =
        (const unsigned char RDCU_CQ_FAR *)src;

    for (i = 0; i < sizeof(*dest); i++)
        out[i] = in[i];
    dest->Id = (unsigned char)id;
}

void rdcu_comd_init(struct rdcu_comd *d, const struct rdcu_comd_host *host)
{
    unsigned i;
    unsigned char *bytes = (unsigned char *)d;
    unsigned char *config = (unsigned char *)&d->host;
    const unsigned char *input = (const unsigned char *)host;

    for (i = 0; i < sizeof(*d); i++)
        bytes[i] = 0;
    for (i = 0; i < sizeof(*host); i++)
        config[i] = input[i];
    for (i = 0; i < RDCU_COMD_UARTS; i++) {
        d->uart[i].cq.dcb.Id = (unsigned char)i;
        d->uart[i].ur.io = host->io;
        d->uart[i].ur.cq = &d->uart[i].cq;
    }
    for (i = 0; i < sizeof(d->lpt) / sizeof(d->lpt[0]); i++)
        d->lpt[i].cq.dcb.Id = (unsigned char)(RDCU_COMD_LPT_FIRST + i);
}

static int comd_setting(struct rdcu_comd *d, const char *name)
{
    return d->host.setting && d->host.setting(d->host.io.ctx, name, &d->setting);
}

/* IBMSETUP.ASM, FindCOMPort (question 853). A configured IRQ of zero
   is a refusal, whereas an empty BIOS base allows the fallback. */
static unsigned long comd_baseirq(struct rdcu_comd *d, unsigned id)
{
    static const unsigned char default_irq[] = {4, 3, 4, 3};
    static const char base_key[][9] = {"COM1Base", "COM2Base", "COM3Base", "COM4Base"};
    static const char irq_key[][8] = {"COM1Irq", "COM2Irq", "COM3Irq", "COM4Irq"};
    unsigned bios = d->host.bios_base(d->host.io.ctx, id);
    unsigned base = bios;
    unsigned irq;

    if (!base && comd_setting(d, base_key[id]))
        base = d->setting;
    if (!base && id == 2)
        base = 0x3E8;
    if (comd_setting(d, irq_key[id])) {
        irq = d->setting;
    } else {
        irq = default_irq[id];
        if ((id == 0 && bios == 0x2F8) || (id == 2 && d->host.ps2))
            irq = 3;
    }
    if (!base || base > 0xFFF8u || !irq || irq > 15)
        return COMD_NO_ADDRESS;
    return ((unsigned long)irq << 16) | base;
}

static int comd_fifo(struct rdcu_comd *d, unsigned id)
{
    static const char key[][9] = {"COM1FIFO", "COM2FIFO", "COM3FIFO", "COM4FIFO"};

    /* IBMSETUP.ASM, GetPortFIFO: zero disables; absent or above one
       leaves detection to open. The host supplies the Windows version. */
    return !d->host.win31 || !comd_setting(d, key[id]) || d->setting != 0;
}

static int comd_line_ok(struct rdcu_comd *d, unsigned irq)
{
    unsigned i;

    if (!d->host.line_ok)
        return 1;
    for (i = 0; i < RDCU_COMD_UARTS; i++)
        if (d->uart[i].hooked && d->uart[i].ur.irq == irq)
            return 1;
    return d->host.line_ok(d->host.io.ctx, irq);
}

static int comd_vector(struct rdcu_comd *d, struct rdcu_comd_port *p, int install,
                       unsigned probe_mask)
{
    return d->host.vector(d->host.io.ctx, install,
                          d->host.mode == RDCU_COMD_STANDARD, &p->ur, probe_mask);
}

/* Poll the 8259A's IRR (OCW3) without consuming any request. The still
   installed vector must handle the OUT2 edge, even with an idle IIR.
   A shared peer can use the same delivery. */
static int comd_pending(struct rdcu_comd *d, unsigned irq)
{
    unsigned pic = irq < 8 ? 0x20 : 0xA0;

    d->host.io.outb(d->host.io.ctx, pic, 0x0A);
    return (d->host.io.inb(d->host.io.ctx, pic) & (1u << (irq & 7))) != 0;
}

/* Enter and return excluded. Even at the deadline, give the installed
   handler one interrupt window to take an immediately deliverable edge. */
static int uart_gate(struct rdcu_comd *d, struct rdcu_comd_port *p,
                     int drop, unsigned flags, unsigned long started)
{
    rdcu_ur_pause(&p->ur, drop);
    p->paused = 1;
    while (comd_pending(d, p->ur.irq)) {
        if (!(flags & 0x200))
            return 0;
        comd_leave(d, flags);
        (void)comd_enter(d);
        if (comd_now(d) - started >= COMD_STALLED_MS)
            return !comd_pending(d, p->ur.irq);
    }
    return 1;
}

static void uart_ungate(struct rdcu_comd_port *p, unsigned long now)
{
    if (p->paused) {
        rdcu_ur_unpause(&p->ur);
        p->paused = 0;
    }
    rdcu_ur_tx_quiet(&p->ur, 0);
    rdcu_ur_kick(&p->ur, now);
}

static int uart_probe(struct rdcu_ur *ur, unsigned pic, unsigned char bit)
{
    unsigned char mask = ur->io.inb(ur->io.ctx, pic);

    ur->io.outb(ur->io.ctx, pic, (unsigned char)(mask | bit));
    if (!rdcu_ur_idle(ur) || rdcu_ur_probe(ur) == RDCU_UR_NONE) {
        ur->io.outb(ur->io.ctx, pic, mask);
        return -1;
    }
    /* OUT2 can latch a request with no UART cause. Keep the line masked
       until our vector is installed. */
    return mask | RDCU_COMD_PROBE_HELD;
}

static int uart_open(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned id,
                     const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb)
{
    unsigned long address;
    unsigned flags, i, pic;
    unsigned char bit, mask;
    int result, fifo, line_unmasked, probe_mask;

    if (p->open)
        return RDCU_CQ_IE_OPEN;
    if (d->suspended)
        return RDCU_CQ_IE_HARDWARE;
    if (p->hooked) {
        if (!comd_vector(d, p, 0, 0))
            return RDCU_CQ_IE_HARDWARE;
        p->hooked = 0;
    }
    address = comd_baseirq(d, id);
    if (address == COMD_NO_ADDRESS)
        return RDCU_CQ_IE_HARDWARE;
    if (d->host.uart_available &&
        !d->host.uart_available(d->host.io.ctx, id, (unsigned short)address))
        return RDCU_CQ_IE_HARDWARE;
    for (i = 0; i < RDCU_COMD_UARTS; i++)
        if (d->uart[i].open && d->uart[i].ur.base == (unsigned short)address)
            return RDCU_CQ_IE_HARDWARE;
    if (!p->cq.rx || !p->cq.tx || !p->cq.rxsize || !p->cq.txsize)
        return RDCU_CQ_IE_MEMORY;
    if (!dcb)
        return RDCU_CQ_IE_DEFAULT;
    comd_dcb(&d->settings, dcb, id);
    p->ur.win30 = !d->host.win31;
    result = rdcu_ur_dcbcheck(&p->ur, &d->settings);
    if (result)
        return result;
    fifo = comd_fifo(d, id);

    flags = comd_enter(d);
    p->ur.base = (unsigned short)address;
    p->ur.irq = (unsigned)(address >> 16);
    pic = p->ur.irq < 8 ? 0x21 : 0xA1;
    bit = (unsigned char)(1u << (p->ur.irq & 7));
    line_unmasked = d->host.line_ok && !(p->ur.io.inb(p->ur.io.ctx, pic) & bit);
    if (line_unmasked) {
        comd_leave(d, flags);
        if (!comd_line_ok(d, p->ur.irq))
            return RDCU_CQ_IE_HARDWARE;
        flags = comd_enter(d);
    }
    probe_mask = uart_probe(&p->ur, pic, bit);
    comd_leave(d, flags);
    if (probe_mask < 0)
        return RDCU_CQ_IE_HARDWARE;
    result = (line_unmasked || comd_line_ok(d, p->ur.irq)) &&
             comd_vector(d, p, 1, (unsigned)probe_mask);

    flags = comd_enter(d);
    /* A successful hook needs an unmasked line while it owns the UART. */
    mask = (unsigned char)(p->ur.io.inb(p->ur.io.ctx, pic) & ~bit);
    if (!result)
        mask |= (unsigned char)probe_mask & bit;
    p->ur.io.outb(p->ur.io.ctx, pic, mask);
    if (!result) {
        comd_leave(d, flags);
        return RDCU_CQ_IE_HARDWARE;
    }

    p->hooked = 1;
    result = rdcu_ur_open(&p->ur, &d->settings, fifo, comd_now(d));
    if (!result) {
        p->cq.txim = 0;
        p->closed = 0;
        p->open = 1;
        comd_events(p);
    }
    comd_leave(d, flags);
    if (result && comd_vector(d, p, 0, 0)) {
        flags = comd_enter(d);
        p->hooked = 0;
        comd_leave(d, flags);
    }
    return result;
}

static int uart_close(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    unsigned flags;
    unsigned long pending, previous;
    unsigned long now, progressed;
    int owned, quiet = 1, result = 0;

    flags = comd_enter(d);
    owned = p->hooked && !p->paused;
    p->closing = 1;
    p->cq.discard_rx = 1;
    if (owned)
        rdcu_cq_rx_drain(&p->cq, &d->receive_flow);
    progressed = comd_now(d);
    previous = (unsigned long)p->cq.txcount + (p->cq.txim != 0) + (p->cq.flow != 0);
    for (;;) {
        now = comd_now(d);
        if (owned)
            rdcu_ur_tick(&p->ur, now);
        pending = (unsigned long)p->cq.txcount + (p->cq.txim != 0) + (p->cq.flow != 0);
        if (pending < previous)
            progressed = now;
        previous = pending;
        if (!pending && (!owned || rdcu_ur_tx_empty(&p->ur)))
            break;
        if (!owned || !(flags & 0x200) || p->cq.timed ||
            now - progressed >= COMD_STALLED_MS) {
            result = RDCU_COMD_CLOSE_TIMEOUT;
            break;
        }
        /* DOS/Windows time and incoming modem IRQs must be able to run. */
        comd_leave(d, flags);
        flags = comd_enter(d);
    }
    /* A transmit timeout, including a DCB modem timeout, ends the wait. */
    if (owned)
        quiet = uart_gate(d, p, 1, flags,
                          result ? now - COMD_STALLED_MS : progressed);
    comd_leave(d, flags);

    if (!quiet || (p->hooked && !comd_vector(d, p, 0, 0))) {
        flags = comd_enter(d);
        p->cq.discard_rx = 0;
        if (owned) {
            rdcu_cq_rx_restore(&p->cq, &d->receive_flow);
            uart_ungate(p, comd_now(d));
        }
        p->closing = 0;
        comd_leave(d, flags);
        return (int)RDCU_COMD_INVALID;
    }

    flags = comd_enter(d);
    p->hooked = p->paused = 0;
    /* When suspended, DOS already owns the UART registers. */
    if (owned)
        rdcu_ur_close_drop(&p->ur);
    else {
        if (p->retaken)
            (void)rdcu_ur_swap_ier(&p->ur, p->dos_ier);
        p->ur.opened = 0;
    }
    p->retaken = 0;
    /* Keep the resident event block readable after resetting the port. */
    comd_events(p);
    comd_dcb(&d->settings, &p->cq.dcb, p->cq.dcb.Id);
    rdcu_cq_init(&p->cq);
    comd_dcb(&p->cq.dcb, &d->settings, d->settings.Id);
    p->ur.modem = 0;
    p->window = 0;
    p->open = p->closing = 0;
    p->closed = 1;
    comd_leave(d, flags);
    return result;
}

/* Keep the shared BIOS frame and queue instance pinned until the call
   returns. Reactivation must not make the retired reservation live again. */
static void lpt_retire(struct rdcu_comd *d)
{
    if (d->printer_active)
        d->printer_active = COMD_PRINTER_RETIRED;
}

void rdcu_comd_shutdown(struct rdcu_comd *d, int system_exit)
{
    unsigned i, ports = 0, flags = comd_enter(d);

    /* What a program left queued on an open printer, one drain for all, two
       seconds at most of each printer's own turns and the shared waits. The
       helper may have ended first, which no printer need suffer for here. */
    for (i = 0; i < sizeof(d->lpt) / sizeof(d->lpt[0]); i++)
        if (!d->lpt[i].closing) {
            d->lpt[i].printer_failed = 0;
            ports |= 1u << i;
        }
    if (!d->printer_active)
        flags = lpt_drain(d, ports, flags, comd_now(d) + COMD_LPT_DRAIN_MS, 0);
    d->suspended = 1;
    lpt_retire(d);
    for (i = 0; i < sizeof(d->lpt) / sizeof(d->lpt[0]); i++) {
        struct rdcu_comd_port *p = &d->lpt[i];

        if (p->closing && (p->cq.txcount || p->cq.txim))
            p->printer_unsent = 1;
        rdcu_cq_init(&p->cq);
        p->window = 0;
        p->open = 0;
    }
    for (i = 0; i < RDCU_COMD_UARTS; i++) {
        struct rdcu_comd_port *p = &d->uart[i];

        p->window = 0;
        if (p->open && p->hooked && !p->paused)
            rdcu_ur_pause(&p->ur, 1);
        if (!p->usb_opened && !p->usb_token)
            p->paused = p->closing = 1;
    }
    comd_leave(d, flags);

    if (d->task_window)
        comd_task_stop(d, system_exit ? RDCU_CSV_STOP_NONE : RDCU_CSV_STOP_UNLOAD);

    /* Restore each installed vector even if normal per-port removal
       would reject or the PIC has a request that cannot be delivered. */
    d->host.detach_uarts(d->host.io.ctx);
    usb_shutdown(d);

    flags = comd_enter(d);
    for (i = 0; i < RDCU_COMD_UARTS; i++) {
        struct rdcu_comd_port *p = &d->uart[i];

        if (p->retaken)
            (void)rdcu_ur_swap_ier(&p->ur, p->dos_ier);
        else if (p->hooked)
            rdcu_ur_close_drop(&p->ur);
        p->ur.opened = 0;
        p->open = p->hooked = p->paused = p->retaken = 0;
    }
    comd_leave(d, flags);
}

static int uart_setdcb(struct rdcu_comd *d, struct rdcu_comd_port *p, const struct rdcu_cq_dcb *dcb,
                       unsigned flags)
{
    (void)flags;
    return rdcu_ur_setdcb(&p->ur, dcb, comd_now(d));
}

static void uart_kick(struct rdcu_comd_port *p, unsigned long now)
{
    rdcu_ur_kick(&p->ur, now);
}

static int uart_ext(struct rdcu_comd *d, struct rdcu_comd_port *p, int fcn, unsigned flags)
{
    (void)flags;
    /* RESETDEV does nothing to a UART (IBMCOM.ASM, ExtCom_FN7). */
    if (fcn == RDCU_COMD_RESETDEV)
        return (int)p->cq.err;
    return rdcu_ur_ext(&p->ur, fcn, comd_now(d));
}

static int uart_break(struct rdcu_comd *d, struct rdcu_comd_port *p, int on, unsigned flags)
{
    (void)flags;
    return rdcu_ur_break(&p->ur, on, comd_now(d));
}

static int uart_flush(struct rdcu_comd *d, struct rdcu_comd_port *p, int queue, unsigned flags)
{
    int result = rdcu_cq_flush(&p->cq, queue);

    (void)flags;
    rdcu_ur_kick(&p->ur, comd_now(d));
    return result;
}

static struct rdcu_comd_port *uart_port(struct rdcu_comd *d, unsigned id)
{
    return &d->uart[id];
}

static void uart_timer(struct rdcu_comd *d)
{
    unsigned id, flags;

    for (id = 0; id < RDCU_COMD_UARTS; id++) {
        struct rdcu_comd_port *p = &d->uart[id];

        flags = comd_enter(d);
        if (p->open && p->hooked && !p->closing && !p->paused) {
            rdcu_ur_tick(&p->ur, comd_now(d));
            comd_events(p);
        }
        comd_leave(d, flags);
    }
}

static struct rdcu_comd_port *lpt_port(struct rdcu_comd *d, unsigned id)
{
    if (!d->host.printer_bios || d->host.mode == RDCU_COMD_ENHANCED)
        return 0;
    return &d->lpt[id - RDCU_COMD_LPT_FIRST];
}

static int lpt_bios(struct rdcu_comd *d, unsigned id, unsigned fn, unsigned byte,
                   const unsigned long *deadline)
{
    return d->host.printer_bios(d->host.io.ctx, fn, byte,
                               id - RDCU_COMD_LPT_FIRST, deadline);
}

static unsigned lpt_errors(int status)
{
    unsigned errors = 0;

    if (status < 0)
        return COMD_CE_IOE;
    if (status & 0x01)
        errors |= COMD_CE_PTO;
    if (status & 0x08)
        errors |= COMD_CE_IOE;
    if (!(status & 0x10))
        errors |= COMD_CE_DNS;
    if (status & 0x20)
        errors |= COMD_CE_OOP;
    return errors;
}

static void lpt_reserve(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    /* The BIOS can reflect through DPMI and use a shared register frame. */
    d->printer_active = COMD_PRINTER_RESERVED;
    p->printer_busy = 1;
}

static int lpt_reserved(const struct rdcu_comd *d, const struct rdcu_comd_port *p)
{
    return d->printer_active == COMD_PRINTER_RESERVED &&
           p->printer_busy && !d->suspended;
}

static int rdcu_comd_printer_reserved(const struct rdcu_comd *d, unsigned dx)
{
    /* A retired reservation pins this port until its owner releases it.
       Reactivation cannot replace it with a new reservation. */
    return lpt_reserved(d, &d->lpt[dx]);
}

static void lpt_release(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    d->printer_active = p->printer_busy = 0;
}

static int queue_span(rdcu_cq_ptr buffer, unsigned size)
{
#if defined(__I86__) || defined(RDCU_COMD_TEST_QUEUE_SPAN)
    return buffer && size &&
           (unsigned long)(unsigned short)(unsigned long)buffer + size <= 0x10000UL;
#else
    return buffer && size;
#endif
}

static int lpt_setque(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned id,
                       rdcu_cq_ptr tx, unsigned size)
{
    if (!tx || !size) {
        tx = d->lpt_tx[id - RDCU_COMD_LPT_FIRST];
        size = COMD_LPT_TURN_BYTES;
    }
    lpt_new_run(d, p);
    return rdcu_cq_setque(&p->cq, 0, 0, tx, size);
}

static int lpt_open(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned id,
                    const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb)
{
    unsigned flags, queue_version;
    int result, status, service;

    if (!p)
        return RDCU_CQ_IE_HARDWARE;
    flags = comd_enter(d);
    queue_version = p->queue_version;
    if (p->open || p->printer_busy || p->closing)
        result = RDCU_CQ_IE_OPEN;
    else if (!(flags & COMD_IF) || d->suspended || d->printer_active)
        result = RDCU_CQ_IE_HARDWARE;
    else if (!dcb)
        result = RDCU_CQ_IE_DEFAULT;
    else {
        if (!p->cq.tx)
            (void)lpt_setque(d, p, id, 0, 0);
        d->printer_opening++;
        if (d->host.task_printer) {
            comd_leave(d, flags);
            service = comd_task_start(d);
            flags = comd_enter(d);
            if (!service || !d->task_window || d->suspended || d->printer_active ||
                !p->cq.tx) {
                result = RDCU_CQ_IE_HARDWARE;
                goto opened;
            }
            if (p->open) {
                result = RDCU_CQ_IE_OPEN;
                goto opened;
            }
        }
        lpt_reserve(d, p);
        comd_leave(d, flags);
        status = lpt_bios(d, id, 2, 0, 0);
        flags = comd_enter(d);
        if (!lpt_reserved(d, p) || status < 0 ||
            (d->host.task_printer && !d->task_window))
            result = RDCU_CQ_IE_HARDWARE;
        else {
            /* Offline printers can be opened and then reset or brought online. */
            comd_dcb(&p->cq.dcb, dcb, id);
            /* Printer readiness comes from INT 17h, never modem holds. */
            p->cq.low = RDCU_CQ_LINE_CTS | RDCU_CQ_LINE_DSR | RDCU_CQ_LINE_RLSD;
            p->cq.err = 0;
            p->cq.evt = p->events.word = 0;
            rdcu_cq_printer_error(&p->cq, lpt_errors(status));
            comd_events(p);
            p->printer_unsent = p->printer_failed = 0;
            lpt_new_run(d, p);
            p->closed = 0;
            p->open = 1;
            result = 0;
        }
        lpt_release(d, p);
opened:
        d->printer_opening--;
    }
    if (result && !p->open && !p->printer_busy && !p->closing &&
        p->queue_version == queue_version)
        (void)rdcu_cq_setque(&p->cq, 0, 0, 0, 0);
    comd_leave(d, flags);
    if (result && d->host.task_printer)
        comd_task_retire_idle(d);
    return result;
}

static int lpt_setdcb(struct rdcu_comd *d, struct rdcu_comd_port *p, const struct rdcu_cq_dcb *dcb,
                      unsigned flags)
{
    (void)d;
    (void)flags;
    /* LPT uses only the transmit timeout. Serial framing and holds do
       not apply to an INT 17h device. */
    comd_dcb(&p->cq.dcb, dcb, p->cq.dcb.Id);
    return 0;
}

static void lpt_kick(struct rdcu_comd_port *p, unsigned long now)
{
    (void)p;
    (void)now;
    /* The task entry kicks after dropping the queue lock. */
}

static int lpt_ext(struct rdcu_comd *d, struct rdcu_comd_port *p, int fcn, unsigned flags)
{
    (void)fcn;
    (void)d;
    (void)flags;
    return (int)p->cq.err;
}

static int lpt_break(struct rdcu_comd *d, struct rdcu_comd_port *p, int on, unsigned flags)
{
    (void)on;
    (void)d;
    (void)flags;
    /* $CLRBRK (IBMCOM.ASM) ignores break for an LPT port: the error word. */
    return (int)p->cq.err;
}

static int lpt_flush(struct rdcu_comd *d, struct rdcu_comd_port *p, int queue, unsigned flags)
{
    (void)flags;
    lpt_new_run(d, p);
    if (!queue)
        p->cq.txim = 0;
    return rdcu_cq_flush(&p->cq, queue);
}

static int rdcu_comd_printer_expired(unsigned long now, unsigned long deadline)
{
    unsigned long remaining = deadline - now;

    /* Reserve a nominal BIOS tick for the unknown phase. Unsigned
       subtraction handles clock wrap and underflows past the deadline. */
    return remaining < COMD_LPT_RETRY_MS || remaining > COMD_LPT_DRAIN_MS;
}

int rdcu_comd_printer_admit(struct rdcu_comd *d, unsigned flags, unsigned dx,
                            const unsigned long *deadline)
{
    return (flags & COMD_IF) && rdcu_comd_printer_reserved(d, dx) &&
           (!deadline || !rdcu_comd_printer_expired(comd_now(d), *deadline));
}

/* The reserved prefix stays in USER's queue until BIOS reports the result.
   An unsuccessful status query never consumes a byte. COMD_LPT_ERROR in
   the result says the turn latched a printer error. */
static int lpt_turn(struct rdcu_comd *d, struct rdcu_comd_port *p,
                    const unsigned long *deadline, unsigned task_bit,
                    unsigned long turn_start)
{
    unsigned flags = comd_enter(d);
    unsigned id, byte, errors = 0, left = task_bit ? COMD_LPT_TURN_BYTES : 1;
    unsigned timeout = p->cq.dcb.CtsTimeout;
    unsigned char committed;
    unsigned long until, since = 0, now, ready_until;
    const unsigned long *write_deadline;
    int status, advanced = 0;

    if (!(flags & COMD_IF) || !p->open || d->suspended || d->printer_active ||
        p->printer_failed || (task_bit && !(d->task_mask & task_bit)) ||
        (p->closing && !deadline) ||
        (deadline && rdcu_comd_printer_expired(comd_now(d), *deadline))) {
        comd_leave(d, flags);
        return 0;
    }
    if (!p->cq.txim && !p->cq.txcount) {
        /* The program printed the rest before the helper's turn came. */
        if (task_bit)
            lpt_new_run(d, p);
        comd_leave(d, flags);
        return 0;
    }
    id = p->cq.dcb.Id;
    if (task_bit) {
        until = turn_start + COMD_LPT_TURN_MS;
        deadline = &until;
        since = comd_now(d);
        if (rdcu_comd_printer_expired(since, until)) {
            comd_leave(d, flags);
            return COMD_LPT_MORE;
        }
        if (timeout == RDCU_CQ_INFINITE)
            timeout = 0;
    }
    lpt_reserve(d, p);
    comd_leave(d, flags);

    status = lpt_bios(d, id, 2, 0, deadline);
    flags = comd_enter(d);
    if (!lpt_reserved(d, p) || !p->open)
        goto done;
    errors = status == RDCU_COMD_BIOS_SKIPPED ? 0 : lpt_errors(status);
    rdcu_cq_printer_error(&p->cq, errors);
    if (errors)
        advanced |= COMD_LPT_ERROR;
    while ((flags & COMD_IF) && !errors && !p->printer_failed &&
           (p->cq.txim || p->cq.txcount)) {
        int skipped = status == RDCU_COMD_BIOS_SKIPPED;
        int ready = !skipped && (status & 0x80);

        write_deadline = deadline;
        if (task_bit) {
            int turn_expired;

            now = comd_now(d);
            turn_expired = rdcu_comd_printer_expired(now, until);
            if (advanced && (ready || skipped) && (turn_expired || !left)) {
                advanced |= COMD_LPT_MORE;
                break;
            }
            if (timeout && now - since >= timeout) {
                rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);
                advanced |= COMD_LPT_ERROR;
                break;
            }
            if (turn_expired && (ready || skipped)) {
                advanced |= COMD_LPT_MORE;
                break;
            }
            if (timeout) {
                /* Admission reserves a tick for the turn limit. Offset that
                   reserve for readiness, which uses elapsed clock time. */
                ready_until = since + timeout + COMD_LPT_RETRY_MS - 1;
                if (ready_until - now < until - now)
                    write_deadline = &ready_until;
            }
        }
        if (!ready || !left)
            break;
        byte = p->cq.txim ? p->cq.tximc : (unsigned char)p->cq.tx[p->cq.txget];
        comd_leave(d, flags);
        status = lpt_bios(d, id, 0, byte, write_deadline);
        flags = comd_enter(d);
        if (!p->printer_busy || !p->open)
            goto done;
        if (status == RDCU_COMD_BIOS_SKIPPED) {
            if (!lpt_reserved(d, p))
                break;
            continue;
        }
        left--;
        /* Suspend leaves this instance pinned. Its in-flight write is
           ambiguous after the handoff, so do not send that byte again. */
        errors = lpt_reserved(d, p) ? lpt_errors(status) : COMD_CE_PTO;
        rdcu_cq_printer_error(&p->cq, errors);
        if (errors)
            advanced |= COMD_LPT_ERROR;
        if (!errors || (errors & COMD_CE_PTO)) {
            /* A timed-out handshake may already have printed the byte. */
            advanced |= rdcu_cq_take(&p->cq, &committed);
            if (errors & COMD_CE_PTO)
                p->printer_unsent = 1;
            else if (task_bit)
                since = comd_now(d);
        }
    }
    if (task_bit)
        lpt_new_run(d, p);
    comd_events(p);
done:
    lpt_release(d, p);
    comd_leave(d, flags);
    return advanced;
}

/* The clock outside the lock. */
static unsigned long usb_time(struct rdcu_comd *d)
{
    unsigned flags = comd_enter(d);
    unsigned long now = comd_now(d);

    comd_leave(d, flags);
    return now;
}

/* The foreground turn prints as $SNDCOM's DoLPT does before the call
   returns. It answers 1 where the turn met a printer error or sent nothing in
   its time, and 2 where it sent a byte that used its time up. */
static int lpt_foreground(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned id,
                          unsigned long start)
{
    unsigned flags;
    unsigned long deadline = start + COMD_LPT_DRAIN_MS;
    int result;

    if (id < RDCU_COMD_LPT_FIRST)
        return 0;
    result = lpt_turn(d, p, &deadline, 0, 0);
    if (rdcu_comd_printer_expired(usb_time(d), deadline)) {
        /* The time since start leaves no room for another call: a time-out. */
        flags = comd_enter(d);
        rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);
        comd_leave(d, flags);
        return result && !(result & COMD_LPT_ERROR) ? 2 : 1;
    }
    return (result & COMD_LPT_ERROR) != 0;
}

/* Prints what is queued on the printers of ports, a bit for each, a byte
   from each in turn. A close or an exit tries until the deadline. WriteComm,
   which passes stopped, ends at a printer error, said there, and where the
   printer takes nothing for one BIOS tick, so that an offline printer holds
   no caller; the helper has the rest. A printer's calls are taken from its
   own time, the waits from everyone's. Entered and left with the queue
   locked. */
static unsigned lpt_drain(struct rdcu_comd *d, unsigned ports, unsigned flags,
                          unsigned long deadline, int *stopped)
{
    unsigned i, k;
    unsigned long since, spent, due[sizeof(d->lpt) / sizeof(d->lpt[0])];
    int result, waits, moved, idle = 0;

    for (i = 0; i < sizeof(due) / sizeof(due[0]); i++)
        due[i] = deadline;
    for (;;) {
        waits = moved = 0;
        for (i = 0; i < sizeof(d->lpt) / sizeof(d->lpt[0]); i++) {
            struct rdcu_comd_port *p = &d->lpt[i];

            if (!(ports & (1u << i)) || !p->open || !(p->cq.txcount || p->cq.txim) ||
                p->printer_failed || !(flags & COMD_IF) || d->suspended ||
                rdcu_comd_printer_expired(comd_now(d), due[i]))
                continue;
            waits = 1;
            deadline = due[i];
            since = comd_now(d);
            comd_leave(d, flags);
            result = lpt_turn(d, p, &due[i], 0, 0);
            flags = comd_enter(d);
            spent = comd_now(d) - since;
            for (k = 0; k < sizeof(due) / sizeof(due[0]); k++)
                if (k != i)
                    due[k] += spent;
            /* The BIOS's call is not cut short. One that ran past WriteComm's
               time is its last, and a time-out. */
            if (stopped && comd_now(d) - deadline <= 0x7fffffffUL) {
                rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);
                result |= COMD_LPT_ERROR;
            }
            /* A write that timed out may have printed its byte, and is an
               error all the same. */
            if (stopped && (result & COMD_LPT_ERROR)) {
                *stopped = 1;
                return flags;
            }
            /* A turn that only latched an error made no progress. */
            if (result & ~COMD_LPT_ERROR)
                moved = 1;
        }
        if (!waits)
            return flags;
        if (moved) {
            idle = 0;
            continue;
        }
        if (stopped && idle++)
            return flags;
        since = comd_now(d);
        /* Give the printers time to change status with IRQs enabled. */
        while ((flags & COMD_IF) && !d->suspended &&
               !rdcu_comd_printer_expired(comd_now(d), deadline) &&
               comd_now(d) - since < COMD_LPT_RETRY_MS) {
            comd_leave(d, flags);
            flags = comd_enter(d);
        }
    }
}

/* Prints for a run of SNDCOM calls, as WriteComm does for its string, within
   the run's two seconds. The run is over where that leaves anything queued:
   a printer error, one still busy after a tick, or the time used up, which is
   a time-out. Entered and left with the queue locked. */
static unsigned lpt_run(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned flags)
{
    unsigned long until = p->printer_start + COMD_LPT_DRAIN_MS;
    int stopped = 0;

    if (p->printer_ended)
        return flags;
    flags = lpt_drain(d, 1u << (p - d->lpt), flags, until, &stopped);
    if (p->open && !p->printer_failed && p->cq.txcount &&
        rdcu_comd_printer_expired(comd_now(d), until))
        rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);
    if (stopped || p->cq.txcount)
        p->printer_ended = 1;
    return flags;
}

/* The next SNDCOM starts a run: another call came between, or the helper has
   had its turn, which it has only between two calls of the program. */
static void lpt_new_run(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    p->printer_end = comd_now(d) - COMD_LPT_TURN_MS;
}

/* Hands what a write left queued to the helper. Entered with the queue
   locked and left without. */
static void lpt_rest(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned id, unsigned flags)
{
    int wake = p->open && p->cq.txcount && (flags & COMD_IF) && d->host.task_printer;

    if (wake)
        d->task_printer_kick |= COMD_LPT_TASK_BIT(id);
    comd_leave(d, flags);
    if (wake)
        comd_task_wake(d);
}

/* A printer turn posts no notification: stock COMM.DRV raises no
   CN_TRANSMIT or CN_EVENT for an LPT port. */
int rdcu_comd_printer_turn(struct rdcu_comd *d, unsigned ports, unsigned long start)
{
    unsigned id;
    struct rdcu_comd_port *p;
    int more = 0;

    for (id = RDCU_COMD_LPT_FIRST; id <= RDCU_COMD_LPT_LAST; id++) {
        if (!(ports & (1u << (id - RDCU_COMD_LPT_FIRST))))
            continue;
        p = lpt_port(d, id);
        if (!p)
            break;
        /* Earlier BIOS calls can yield while a later port is retired. */
        more |= lpt_turn(d, p, 0, d->task_running ? COMD_LPT_TASK_BIT(id) : 0, start);
    }
    return (more & COMD_LPT_MORE) != 0;
}

static int lpt_close(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    unsigned flags = comd_enter(d), id, errors;
    unsigned long deadline, budget;
    int result = 0;

    if (p->printer_busy || p->closing || d->printer_active) {
        comd_leave(d, flags);
        return (int)RDCU_COMD_INVALID;
    }
    p->closing = 1;
    id = p->cq.dcb.Id;
    d->task_mask &= (unsigned)~COMD_LPT_TASK_BIT(id);
    d->task_printer_kick &= (unsigned)~COMD_LPT_TASK_BIT(id);
    budget = p->cq.dcb.CtsTimeout;
    if (!budget || budget > COMD_LPT_DRAIN_MS)
        budget = COMD_LPT_DRAIN_MS;
    deadline = comd_now(d) + budget;
    /* A helper that ended first is no fault of the printer. */
    p->printer_failed = 0;
    flags = lpt_drain(d, 1u << (p - d->lpt), flags, deadline, 0);
    if (p->cq.txcount || p->cq.txim || p->printer_unsent) {
        rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);
        result = RDCU_COMD_CLOSE_TIMEOUT;
    }
    comd_events(p);
    errors = p->cq.err;
    rdcu_cq_init(&p->cq);
    p->cq.dcb.Id = (unsigned char)id;
    /* The close result says bytes were lost. Preserve the cause for STACOM. */
    p->cq.err = errors;
    p->closed = 1;
    p->window = 0;
    p->open = p->closing = p->printer_unsent = p->printer_failed = 0;
    comd_leave(d, flags);
    if (d->host.task_printer)
        comd_task_retire_idle(d);
    return result;
}

static int lpt_reset(struct rdcu_comd *d, struct rdcu_comd_port *p,
                     unsigned id, unsigned flags)
{
    unsigned errors, result;

    if (p->printer_failed) {
        comd_leave(d, flags);
        return RDCU_CQ_CE_MODE;
    }
    if (!(flags & COMD_IF) || d->printer_active) {
        comd_leave(d, flags);
        return (int)RDCU_COMD_INVALID;
    }
    lpt_reserve(d, p);
    comd_leave(d, flags);
    errors = lpt_errors(lpt_bios(d, id, 1, 0, 0));
    flags = comd_enter(d);
    result = RDCU_COMD_INVALID;
    if (lpt_reserved(d, p) && p->open) {
        rdcu_cq_printer_error(&p->cq, errors);
        result = p->cq.err;
    }
    lpt_release(d, p);
    comd_finish(d, p, id, flags, 0);
    return (int)result;
}

/* The staging buffer and port stay reserved across each unlocked call.
   Only task entries request the buffer. The timer has no USB DOS path. */
static int usb_reserve(struct rdcu_comd *d, unsigned flags)
{
    if (!(flags & COMD_IF) || d->usb.busy || !d->usb.segment)
        return 0;
    d->usb.busy = 1;
    return 1;
}

static void usb_drop_mapping(struct rdcu_comd *d, int failed)
{
    if (!usb_has_tokens(d))
        comd_usb_unmap(d, failed);
}

static int usb_before(struct rdcu_comd *d, unsigned long start, unsigned long limit)
{
    return usb_time(d) - start < limit;
}

static struct rdcu_serxfer RDCU_CQ_FAR *usb_prepare(struct rdcu_comd *d,
                                                   unsigned slot, unsigned op)
{
    struct rdcu_comd_usb *usb = &d->usb;
    unsigned char RDCU_CQ_FAR *req = d->host.usb_memory(d->host.io.ctx,
                                  usb->selector ? usb->selector : usb->segment);
    unsigned i;

    for (i = 0; i < RDCU_SERXFER_STAGE_RESULT + RDCU_SERXFER_BYTES; i++)
        req[i] = 0;
    req[RDCU_REQ_FN] = RDCU_FN_SER_XFER;
    req[RDCU_REQ_STATUS] = 0xff;
    req[RDCU_REQ_ARG0] = (unsigned char)slot;
    req[RDCU_REQ_ARG1] = (unsigned char)op;
    req[RDCU_REQ_BUFLEN] = RDCU_SERXFER_BYTES;
    req[RDCU_REQ_BUF] = RDCU_SERXFER_STAGE_RESULT;
    req[RDCU_REQ_BUF + 2] = (unsigned char)usb->segment;
    req[RDCU_REQ_BUF + 3] = (unsigned char)(usb->segment >> 8);
    return (struct rdcu_serxfer RDCU_CQ_FAR *)(req + RDCU_SERXFER_STAGE_RESULT);
}

static int usb_exchange(struct rdcu_comd *d, struct rdcu_serxfer RDCU_CQ_FAR *x)
{
    struct rdcu_comd_rm *r = comd_usb_regs(d, (d->usb.id << 8) | RDCU_AL_CALL);
    const unsigned char RDCU_CQ_FAR *req =
        (const unsigned char RDCU_CQ_FAR *)x - RDCU_SERXFER_STAGE_RESULT;
    unsigned status;

    d->usb.ax_busy = 0;
    r->es = (unsigned short)d->usb.segment;
    r->bx = RDCU_SERXFER_STAGE_REQ;
    if (!comd_usb_interrupt(d)) {
        r->ax = 0xffffu;  /* No interface status was returned. */
        return COMD_USB_REFUSED;
    }
    status = r->ax;
    if (req[RDCU_REQ_STATUS] == 0xff) {
        if (status == RDCU_E_BUSY)
            d->usb.ax_busy = 1;
        return COMD_USB_REFUSED;
    }
    if (req[RDCU_REQ_STATUS] != status || req[RDCU_REQ_STATUS + 1] ||
        req[RDCU_REQ_RETLEN] != RDCU_SERXFER_BYTES ||
        req[RDCU_REQ_RETLEN + 1] || req[RDCU_REQ_RETLEN + 2] ||
        req[RDCU_REQ_RETLEN + 3])
        return COMD_USB_INVALID;
    if ((status == RDCU_E_OK || status == RDCU_E_BUSY) &&
        (!x->present || x->lifecycle != RDCU_SERXFER_LIFE_PRESENT))
        return COMD_USB_INVALID;
    if ((status == RDCU_E_AWAY && x->lifecycle != RDCU_SERXFER_LIFE_AWAY) ||
        (status == RDCU_E_NODEV && x->lifecycle != RDCU_SERXFER_LIFE_ABSENT))
        return COMD_USB_INVALID;
    return (int)status;
}

/* A short successful TAKE can attest to its token, but cannot open.
   usb_exchange has already rejected a failed interrupt or an AX-only reply. */
static unsigned long usb_short_take_token(struct rdcu_comd *d,
                             const struct rdcu_serxfer RDCU_CQ_FAR *x)
{
    const unsigned char RDCU_CQ_FAR *req =
        (const unsigned char RDCU_CQ_FAR *)x - RDCU_SERXFER_STAGE_RESULT;

    if (d->usb.regs.ax != RDCU_E_OK || req[RDCU_REQ_STATUS] != RDCU_E_OK ||
        req[RDCU_REQ_STATUS + 1] || req[RDCU_REQ_RETLEN + 1] ||
        req[RDCU_REQ_RETLEN + 2] || req[RDCU_REQ_RETLEN + 3] ||
        req[RDCU_REQ_RETLEN] <= RDCU_SERXFER_LIFECYCLE ||
        req[RDCU_REQ_RETLEN] >= RDCU_SERXFER_BYTES ||
        x->present != 1 || x->lifecycle != RDCU_SERXFER_LIFE_PRESENT ||
        !(x->out_token >> 8) || x->generation != (unsigned char)x->out_token)
        return 0;
    return x->out_token;
}

static int usb_terminal(int status, const struct rdcu_serxfer RDCU_CQ_FAR *x)
{
    return status == RDCU_E_AWAY || status == RDCU_E_NODEV ||
           (status == RDCU_E_BUSY && (x->work & RDCU_SERXFER_WORK_MISMATCH));
}

static int usb_reply_matches(int status, const struct rdcu_serxfer RDCU_CQ_FAR *x,
                             unsigned long token, unsigned tx, unsigned rx)
{
    return status == RDCU_E_OK && x->present == 1 && x->out_token == token &&
           x->generation == (unsigned char)token &&
           !(x->work & RDCU_SERXFER_WORK_MISMATCH) &&
           x->tx_taken <= tx && x->rx_returned <= rx;
}

static int usb_reply_ended(int status, const struct rdcu_serxfer RDCU_CQ_FAR *x)
{
    return usb_terminal(status, x) && !x->out_token &&
           !x->tx_taken && !x->rx_returned;
}

static void usb_observe_end(struct rdcu_comd_port *p, int status)
{
    usb_end_port(p);
    p->usb_held = 0;
    if (status == RDCU_E_AWAY)
        p->usb_ended = COMD_USB_RETAKE;
}

/* The port and frame are reserved, and the lease never carries a span. */
static int usb_lease(struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned op)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x = usb_prepare(d, p->usb_slot, RDCU_SERXFER_OP_LEASE);
    unsigned char RDCU_CQ_FAR *req = (unsigned char RDCU_CQ_FAR *)x - RDCU_SERXFER_STAGE_RESULT;
    unsigned flags;
    int status, accepted;

    req[RDCU_REQ_ARG2] = (unsigned char)op;
    x->token = p->usb_token;
    status = usb_exchange(d, x);
    accepted = usb_reply_matches(status, x, p->usb_token, 0, 0);
    flags = comd_enter(d);
    if (accepted) {
        p->usb_held = op == RDCU_SERXFER_LEASE_HOLD ? COMD_USB_HOLD_CONFIRMED : 0;
        p->usb_retries = 0;
    } else if (usb_reply_ended(status, x)) {
        usb_observe_end(p, status);
        accepted = 1;
    } else if (op == RDCU_SERXFER_LEASE_HOLD &&
               !(status == COMD_USB_REFUSED && d->usb.ax_busy))
        p->usb_held = COMD_USB_HOLD_UNCERTAIN;
    comd_leave(d, flags);
    return accepted;
}

static int usb_release(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x;
    int status;

    if (!p->usb_token)
        return 1;
    x = usb_prepare(d, p->usb_slot, RDCU_SERXFER_OP_RELEASE);
    x->token = p->usb_token;
    x->flags = RDCU_SERXFER_F_RING_ONLY;
    status = usb_exchange(d, x);
    if ((status != RDCU_E_OK || x->out_token || x->tx_taken || x->rx_returned) &&
        !usb_reply_ended(status, x))
        return 0;
    p->usb_token = 0;
    p->usb_held = 0;
    return 1;
}

/* The frame remains reserved and the caller leaves interrupts enabled
   so a transient admission refusal can clear between ring-only attempts. */
static int usb_release_pending(struct rdcu_comd *d, struct rdcu_comd_port *p,
                               unsigned long start)
{
    unsigned tries = COMD_USB_RELEASE_TRIES;

    do {
        if (usb_release(d, p))
            return 1;
    } while (--tries && d->usb.ax_busy &&
             usb_before(d, start, COMD_USB_OPEN_MS - COMD_USB_CALL_MS));
    return 0;
}

/* The CBR values in the Windows 3.1 DDK WINDOWS.H name literal rates
   for USB. The UART uses its own indexed divisor table. */
static unsigned long usb_baud(unsigned rate)
{
    static const unsigned short indexed[] = {
        110, 300, 600, 1200, 2400, 4800, 9600, 14400,
        19200, 0, 0, 38400, 0, 0, 0, 56000
    };

    return rate < 0xff10u ? rate : indexed[rate - 0xff10u];
}

static void usb_settings(struct rdcu_serxfer RDCU_CQ_FAR *x,
                          const struct rdcu_cq_dcb *dcb, unsigned count)
{
    x->baud = usb_baud(dcb->BaudRate);
    x->data_bits = dcb->ByteSize;
    x->parity = dcb->Parity;
    x->stop_code = dcb->StopBits;
    x->parity_check = (unsigned char)dcb->fParity;
    x->settings_count = (unsigned short)count;
    x->flow = (unsigned short)(dcb->fOutX | (dcb->fInX << 1) |
        (dcb->fOutxCtsFlow << 2) | (dcb->fOutxDsrFlow << 3) |
        ((dcb->RlsTimeout != 0) << 4) | (dcb->fRtsflow << 5) |
        (dcb->fDtrflow << 6));
    x->xon = (unsigned char)dcb->XonChar;
    x->xoff = (unsigned char)dcb->XoffChar;
    x->xon_lim = dcb->XonLim;
    x->xoff_lim = dcb->XoffLim;
}

static unsigned usb_modem_flags(const struct rdcu_cq_dcb *dcb)
{
    return (dcb->fDtrDisable ? 0 : RDCU_SERXFER_F_DTR) |
           (dcb->fRtsDisable ? 0 : RDCU_SERXFER_F_RTS);
}

static struct rdcu_serxfer RDCU_CQ_FAR *usb_control_frame(
    struct rdcu_comd *d, struct rdcu_comd_port *p, unsigned flags)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x =
        usb_prepare(d, p->usb_slot, RDCU_SERXFER_OP_TRANSFER);

    x->token = p->usb_token;
    x->flags = (unsigned short)flags;
    x->user_rx_capacity = (unsigned short)p->cq.rxsize;
    x->user_rx_free = (unsigned short)(p->cq.rxsize - p->cq.rxcount);
    return x;
}

static void usb_ack(struct rdcu_serxfer RDCU_CQ_FAR *x,
                    const struct rdcu_comd_port *p)
{
    unsigned i;
    unsigned char RDCU_CQ_FAR *line = &x->ack_overrun;
    unsigned char RDCU_CQ_FAR *modem = &x->ack_cts;

    for (i = 0; i < 4; i++) {
        line[i] = p->usb_channels[i];
        modem[i] = p->usb_channels[i + 4];
    }
}

static int usb_tx_empty(const struct rdcu_cq *q,
                        const struct rdcu_serxfer RDCU_CQ_FAR *x)
{
    return !q->txcount && !q->txim && !x->tx_core && !x->tx_inflight && !x->tx_ring &&
           (x->flow_state & (RDCU_SERXFER_FLOW_BRIDGE_IDLE | RDCU_SERXFER_FLOW_TX_HALTED)) ==
                           RDCU_SERXFER_FLOW_BRIDGE_IDLE &&
           (x->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED) &&
           x->tx_purge_published == x->tx_purge_applied;
}

/* STATUS can report a channel before a TRANSFER sends its acknowledgement.
   Remember which values have reached USER so a repeated snapshot stays quiet. */
static void usb_snapshot(struct rdcu_comd_port *p,
                         const struct rdcu_serxfer RDCU_CQ_FAR *x,
                         unsigned long now)
{
    struct rdcu_cq *q = &p->cq;
    const unsigned char RDCU_CQ_FAR *channels = &x->overrun;
    unsigned events = (x->line_events & 15u) | ((x->modem_deltas & 15u) << 4);
    unsigned i, mask, changed = 0;
    unsigned long tx_level;

    for (i = 0, mask = 1; i < 8; i++, mask <<= 1) {
        if ((events & mask) &&
            (!(p->usb_seen & mask) || p->usb_channels[i] != channels[i]))
            changed |= mask;
        p->usb_channels[i] = channels[i];
    }
    p->usb_seen = 0xff;
    rdcu_cq_rx_status(q, (changed & 15u) << 1);
    changed >>= 4;
    if ((x->modem & 0x40) && (!(p->ur.modem & 0x40) || (changed & 4)))
        rdcu_cq_event(q, RDCU_CQ_EV_RING);
    if (changed & 4)
        rdcu_cq_event(q, RDCU_CQ_EV_RINGTE);
    p->ur.modem = (x->modem & 0xf0) | changed;
    rdcu_cq_modem_status(q, ((x->modem >> 4) & 3u) | ((x->modem >> 5) & 4u),
                         (changed & 3u) | ((changed >> 1) & 4u), now);
    q->xoff_held = (x->flow_state & RDCU_SERXFER_FLOW_REMOTE_HOLD ? RDCU_CQ_HELD_RX : 0) |
                   (x->flow_state & RDCU_SERXFER_FLOW_MANUAL_HOLD ? RDCU_CQ_HELD_APP : 0);
    q->xoff_char = (x->flow_state & RDCU_SERXFER_FLOW_XOFF_SENT) != 0;
    rdcu_cq_tick(q, now);
    p->usb_remote_tx = (unsigned long)x->tx_core + x->tx_inflight + x->tx_ring;
    tx_level = (unsigned long)q->txcount + q->txim + p->usb_remote_tx;
    /* An admitted foreground write can pass through the queue in one
       exchange. Count the largest occupancy we know it reached. */
    if (x->tx_taken > tx_level)
        rdcu_cq_tx_level(q, x->tx_taken);
    rdcu_cq_tx_level(q, tx_level);
    if (q->txcount || q->txim || x->tx_taken || x->tx_core || x->tx_inflight || x->tx_ring)
        p->usb_tx_active = 1;
    if (p->usb_tx_active && usb_tx_empty(q, x)) {
        rdcu_cq_event(q, RDCU_CQ_EV_TXEMPTY);
        p->usb_tx_active = 0;
    }
}

/* No input flow control: the far end is never asked to wait, so what the
   USER queue cannot take is lost as on a UART. */
static int usb_rx_unpaced(const struct rdcu_cq *q)
{
    return !q->dcb.fInX && !q->dcb.fRtsflow && !q->dcb.fDtrflow;
}

/* An open refusal reports a fixed stage through the switch trace writer. */
static void usb_open_trace(struct rdcu_comd *d, unsigned reason)
{
    if (d->host.switch_trace)
        d->host.switch_trace('o', reason);
}

static int usb_init_refusal(struct rdcu_comd *d, unsigned long ended, unsigned reason)
{
    if (!ended)
        usb_open_trace(d, reason);
    return 0;
}

/* Take records the independent purge boundaries before any DCB can stage.
   Passing an ended token selects conditional take and saved DCB replay. */
static int usb_initialize(struct rdcu_comd *d, struct rdcu_comd_port *p,
                          const struct rdcu_cq_dcb *dcb, unsigned long start,
                          unsigned long ended)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x;
    unsigned tx, rx, i, published = 0;
    const unsigned char RDCU_CQ_FAR *channels;
    unsigned settings = RDCU_SERXFER_F_SETTINGS | usb_modem_flags(dcb);
    int status, staged = 0;
    struct rdcu_comd_settings_trace sent = { 0 };

    if (ended)
        settings = RDCU_SERXFER_F_SETTINGS | RDCU_SERXFER_F_REPLAY |
                   (p->cq.dtr ? RDCU_SERXFER_F_DTR : 0) |
                   (p->cq.rts ? RDCU_SERXFER_F_RTS : 0);
    do {
        x = usb_prepare(d, p->usb_slot, RDCU_SERXFER_OP_TAKE);
        x->token = ended;
        x->flags = ended ? RDCU_SERXFER_F_RETAKE : 0;
        x->root_psp = (unsigned short)d->usb.root_psp;
        status = usb_exchange(d, x);
        /* A complete BUSY without a competing owner can come from arena
           admission. An AX-only refusal never answers for the request. */
    } while (!ended && status == RDCU_E_BUSY && !usb_terminal(status, x) &&
             usb_before(d, start, COMD_USB_OPEN_MS));
    /* Without a new identity, only the request's old token can be released. */
    if (status == COMD_USB_INVALID || status == COMD_USB_REFUSED) {
        unsigned long token = status == COMD_USB_INVALID ? usb_short_take_token(d, x) : 0;

        p->usb_token = token ? token : ended;
        return ended && status == COMD_USB_REFUSED && d->usb.ax_busy ?
               COMD_USB_INIT_RETRY : usb_init_refusal(d, ended, 'H');
    }
    if (ended && status == RDCU_E_BUSY && usb_reply_ended(status, x))
        return COMD_USB_INIT_CONFLICT;
    if (ended && ((status == RDCU_E_AWAY && usb_reply_ended(status, x)) ||
                  (status == RDCU_E_BUSY && !usb_terminal(status, x))))
        return COMD_USB_INIT_RETRY;
    if (status != RDCU_E_OK)
        return usb_init_refusal(d, ended, 'I');
    if (!(x->out_token >> 8) || x->out_token == ended ||
        x->generation != (unsigned char)x->out_token) {
        p->usb_token = ended;
        return usb_init_refusal(d, ended, 'J');
    }
    p->usb_token = x->out_token;
    if (x->tx_taken || x->rx_returned)
        return usb_init_refusal(d, ended, 'K');
    p->usb_seen = 0xff;
    p->usb_tx_active = p->usb_remote_tx = 0;
    channels = &x->overrun;
    for (i = 0; i < sizeof(p->usb_channels); i++)
        p->usb_channels[i] = channels[i];
    if ((x->gates & (RDCU_SERXFER_GATE_TX_PURGED | RDCU_SERXFER_GATE_RX_PURGED)) !=
                    (RDCU_SERXFER_GATE_TX_PURGED | RDCU_SERXFER_GATE_RX_PURGED))
        return usb_init_refusal(d, ended, 'L');
    tx = x->tx_purge_published;
    rx = x->rx_purge_published;
    if (!ended)
        p->usb_count = x->settings_published;
    p->usb_count = (p->usb_count + 1u) & 0xffffu;
    p->cq.external_flow = 1;

    while (usb_before(d, start, COMD_USB_OPEN_MS -
                      (ended ? COMD_USB_CALL_MS : 0))) {
        int matches;

        x = usb_control_frame(d, p, staged ? 0 : settings);
        usb_ack(x, p);
        if (!staged) {
            usb_settings(x, dcb, p->usb_count);
            if (!ended && d->host.settings_trace) {
                sent.baud100 = x->baud / 100UL;
                sent.bits = x->data_bits;
                sent.parity = x->parity;
                sent.stop = x->stop_code;
                sent.flow = x->flow;
                sent.modem = x->flags & (RDCU_SERXFER_F_DTR | RDCU_SERXFER_F_RTS);
            }
        }
        status = usb_exchange(d, x);
        if (status == COMD_USB_REFUSED && d->usb.ax_busy)
            return usb_init_refusal(d, ended, 'M');
        matches = usb_reply_matches(status, x, p->usb_token, 0, 0);
        if (matches && !staged && (x->work & RDCU_SERXFER_WORK_STAGED) &&
            x->settings_count == p->usb_count) {
            published = x->settings_published;
            staged = 1;
        }
        /* A hard class-open refusal settles the reset before any DCB: the shell
         stages the settings in the exchange that carries the first failure
         gate, or the gate shows on the next poll. */
        if (!matches || ((x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED) &&
                         x->settings_applied == (staged ? published : x->settings_published))) {
            if (!ended && d->host.switch_trace) {
                unsigned detail;

                if (status != RDCU_E_OK)
                    detail = d->usb.regs.ax <= RDCU_E_UNSUPPORTED ? d->usb.regs.ax : 0x0f;
                else if (!matches)
                    detail = 0x10;
                else
                    detail = 0x20;
                usb_open_trace(d, 'N');
                d->host.switch_trace('N', detail);
                if (detail == 0x20 && d->host.settings_trace)
                    d->host.settings_trace(&sent);
            }
            return 0;
        }
        if (!usb_before(d, start, COMD_USB_OPEN_MS))
            return usb_init_refusal(d, ended, 'O');
        {
            unsigned held = comd_enter(d);

            usb_snapshot(p, x, comd_now(d));
            comd_leave(d, held);
        }
        if (staged && x->settings_applied == published &&
            x->tx_purge_applied == tx && x->rx_purge_applied == rx &&
            (x->gates & RDCU_SERXFER_GATE_INITIAL_RELEASED)) {
            p->usb_break_pending = p->usb_break_applied = 0;
            return 1;
        }
    }
    return usb_init_refusal(d, ended, 'P');
}

static void usb_retire(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    unsigned id = p->cq.dcb.Id;

    rdcu_cq_init(&p->cq);
    p->cq.dcb.Id = (unsigned char)id;
    p->window = 0;
    p->open = p->closed = p->usb_opened = p->usb_ended = 0;
    p->closing = p->usb_token != 0;
    p->usb_retries = p->closing ? COMD_USB_LEASE_TURNS : 0;
    if (p->closing)
        p->usb_retry_start = comd_now(d);
}

static void comd_task_clear(struct rdcu_comd *d)
{
    d->task_window = 0;
    d->task_serial = 0;
    d->task_mask = d->task_posted = d->task_age = d->task_printer_kick = 0;
}

static int comd_task_finish_start(struct rdcu_comd *d, unsigned window,
                                  unsigned long serial)
{
    unsigned id, flags = comd_enter(d);
    int registered = window && serial && !d->suspended;

    if (registered) {
        d->task_window = window;
        d->task_serial = serial;
    } else if (!d->suspended) {
        for (id = 0; id < COMD_USB_MAX_COM; id++) {
            struct rdcu_comd_port *p = usb_record(d, id);

            if (p->usb_opened && !p->usb_ended)
                usb_end_port(p);
        }
    }
    d->task_starting = 0;
    comd_leave(d, flags);
    return registered;
}

/* Startup may switch tasks. Claim without holding the DOS staging frame,
   and let other openers wait for the same registration. */
static int comd_task_start(struct rdcu_comd *d)
{
    unsigned flags, window, tries = 0;
    unsigned long serial, start;

    if (!d->host.task_open)
        return 1;
    start = usb_time(d);
    flags = comd_enter(d);
    while (d->task_starting) {
        comd_leave(d, flags);
        if (!(flags & COMD_IF) || !d->host.task_yield || ++tries == RDCU_CSV_YIELDS ||
            !usb_before(d, start, RDCU_CSV_WAIT_MS))
            return 0;
        d->host.task_yield(d->host.io.ctx);
        flags = comd_enter(d);
    }
    if (tries) {
        int registered = d->task_window && !d->suspended;

        comd_leave(d, flags);
        return registered;
    }
    if (d->suspended || !(flags & COMD_IF)) {
        comd_leave(d, flags);
        return 0;
    }
    d->task_starting = 1;
    window = d->task_window;
    serial = d->task_serial;
    comd_leave(d, flags);
    if (!window || (d->host.task_check &&
        (!d->host.task_check(d->host.io.ctx, window, serial) ||
         !rdcu_comd_task_live(d, window, serial)))) {
        (void)rdcu_comd_task_lost(d, window, serial);
        serial = 0;
        window = d->host.task_open(d->host.io.ctx, &serial);
    }
    return comd_task_finish_start(d, window, serial);
}

static void comd_task_stop(struct rdcu_comd *d, int stop)
{
    unsigned flags = comd_enter(d);
    unsigned window = d->task_window;
    unsigned long serial = d->task_serial;

    comd_task_clear(d);
    comd_leave(d, flags);
    if (window && stop &&
        !d->host.task_post(d->host.io.ctx, window, serial, 0, stop) &&
        stop == RDCU_CSV_STOP_CLOSE && d->host.task_retire)
        d->host.task_retire(d->host.io.ctx, window, serial);
}

static void comd_task_retire_idle(struct rdcu_comd *d)
{
    unsigned id;

    if (!d->task_window)
        return;
    for (id = 0; id < COMD_USB_MAX_COM; id++) {
        const struct rdcu_comd_port *p = usb_record(d, id);

        if (p->usb_opened || p->usb_token)
            return;
    }
    /* An opener can pin the helper before it reserves the BIOS frame. */
    if (d->printer_opening)
        return;
    if (d->host.task_printer)
        for (id = RDCU_COMD_LPT_FIRST; id <= RDCU_COMD_LPT_LAST; id++) {
            const struct rdcu_comd_port *p = lpt_port(d, id);

            if (p->open && !p->printer_failed)
                return;
        }
    comd_task_stop(d, RDCU_CSV_STOP_CLOSE);
}

static int usb_open(struct rdcu_comd *d, struct rdcu_comd_port *p,
                    unsigned id, const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb)
{
    unsigned flags, queue_version;
    unsigned long start;
    int acquired, service, result = RDCU_CQ_IE_HARDWARE;

    if (!p || d->host.mode == RDCU_COMD_ENHANCED) {
        usb_open_trace(d, 'A');
        return result;
    }
    flags = comd_enter(d);
    queue_version = p->queue_version;
    service = p->open || (dcb && d->usb.root_psp &&
              queue_span(p->cq.rx, p->cq.rxsize) &&
              queue_span(p->cq.tx, p->cq.txsize));
    comd_leave(d, flags);
    if (service)
        service = comd_task_start(d);
    flags = comd_enter(d);
    /* Helper startup can yield to a SETQUE for another attempt. */
    if (p->open || p->queue_version != queue_version || d->suspended ||
        !usb_reserve(d, flags)) {
        result = p->open && service ? RDCU_CQ_IE_OPEN : RDCU_CQ_IE_HARDWARE;
        if (result == RDCU_CQ_IE_HARDWARE)
            usb_open_trace(d, d->suspended ? 'B' :
                           p->queue_version != queue_version ? 'C' :
                           p->open ? 'G' : !(flags & COMD_IF) ? 'j' :
                           d->usb.busy ? 'k' : 'l');
        if (!p->open && !p->usb_token && p->queue_version == queue_version)
            rdcu_cq_setque(&p->cq, 0, 0, 0, 0);
        comd_leave(d, flags);
        comd_task_retire_idle(d);
        return result;
    }
    p->closing = 1;
    p->cq.dcb.Id = (unsigned char)id;
    if (!queue_span(p->cq.rx, p->cq.rxsize) ||
        !queue_span(p->cq.tx, p->cq.txsize))
        result = RDCU_CQ_IE_MEMORY;
    else if (!dcb)
        result = RDCU_CQ_IE_DEFAULT;
    else if (service) {
        /* $SETCOM's checks (SetCom300 and SetCom400) of this Windows
           version. XonLim and XoffLim are not checked against the queue:
           the image bounds the effective thresholds by its capacity. */
        comd_dcb(&d->usb.settings, dcb, id);
        result = rdcu_cq_dcbcheck(&d->usb.settings, !d->host.win31);
    } else
        usb_open_trace(d, d->usb.root_psp ? 'G' : 'E');
    comd_leave(d, flags);

    if (result) {
        if (result != RDCU_CQ_IE_HARDWARE)
            usb_open_trace(d, result == RDCU_CQ_IE_MEMORY ? 'W' : 'X');
        goto failed;
    }
    start = usb_time(d);
    result = usb_initialize(d, p, &d->usb.settings, start, 0);
    if (result <= 0) {
        if (result == RDCU_CQ_IE_DEFAULT)
            usb_open_trace(d, 'X');
        goto failed;
    }

    flags = comd_enter(d);
    rdcu_cq_setque(&p->cq, p->cq.rx, p->cq.rxsize, p->cq.tx, p->cq.txsize);
    (void)rdcu_cq_setdcb(&p->cq, &d->usb.settings, comd_now(d), !d->host.win31);
    p->cq.txim = p->cq.brk = 0;
    p->open = p->usb_opened = 1;
    p->closed = p->closing = p->usb_ended = 0;
    d->usb.busy = 0;
    comd_events(p);
    comd_leave(d, flags);
    return 0;

failed:
    acquired = p->usb_token != 0;
    if (acquired)
        (void)usb_release_pending(d, p, usb_time(d));
    usb_drop_mapping(d, 1);
    flags = comd_enter(d);
    usb_retire(d, p);
    d->usb.busy = 0;
    comd_leave(d, flags);
    comd_task_retire_idle(d);
    return result ? result : RDCU_CQ_IE_HARDWARE;
}

static unsigned usb_transfer(struct rdcu_comd *d, struct rdcu_comd_port *p,
                             unsigned flags, const char RDCU_CQ_FAR *offer,
                             unsigned count, int immediate);
static int usb_status(struct rdcu_comd *d, struct rdcu_comd_port *p,
                      unsigned flags);

static int usb_close(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    unsigned flags = comd_enter(d);
    unsigned long start;
    int released, drained;

    if (p->task_busy || d->usb.busy) {
        comd_leave(d, flags);
        return (int)RDCU_COMD_INVALID;
    }
    if (!p->usb_token) {
        d->task_mask &= (unsigned)~(1u << p->cq.dcb.Id);
        usb_retire(d, p);
        comd_leave(d, flags);
        comd_task_retire_idle(d);
        return 0;
    }
    if (!usb_reserve(d, flags)) {
        comd_leave(d, flags);
        return (int)RDCU_COMD_INVALID;
    }
    p->closing = 1;
    d->task_mask &= (unsigned)~(1u << p->cq.dcb.Id);
    start = comd_now(d);
    drained = !p->open || p->usb_ended;
    /* Closing pins the queues across calls. The interrupt lock protects
       the handoff of the shared frame between consecutive calls. */
    while (!drained && !p->usb_ended && !p->usb_held && !d->suspended &&
           !p->cq.timed && comd_now(d) - start < COMD_USB_OPEN_MS - COMD_USB_CALL_MS) {
        d->usb.busy = 0;
        if (p->cq.txcount || p->cq.txim)
            (void)usb_transfer(d, p, flags, 0, 0, 0);
        else
            drained = usb_status(d, p, flags);
        d->usb.busy = 1;
    }
    drained = drained && comd_now(d) - start < COMD_USB_OPEN_MS;
    comd_leave(d, flags);
    /* RELEASE publishes both final ring boundaries under the token guard. */
    released = usb_release(d, p);
    if (!released && d->usb.ax_busy && usb_before(d, start, COMD_USB_OPEN_MS - COMD_USB_CALL_MS))
        released = usb_release(d, p);
    usb_drop_mapping(d, 0);
    flags = comd_enter(d);
    comd_events(p);
    usb_retire(d, p);
    /* Keep the event block readable at its close values, as a UART's. */
    p->closed = 1;
    p->usb_retry_start = start;
    d->usb.busy = 0;
    comd_leave(d, flags);
    comd_task_retire_idle(d);
    return drained && released ? 0 : RDCU_COMD_CLOSE_TIMEOUT;
}

/* A retired open has already given up USER's queues. Keep any
   replacement queues intact while settling the old token. */
static int usb_finish_release(struct rdcu_comd *d, struct rdcu_comd_port *p)
{
    unsigned flags = comd_enter(d);
    int released;

    if (!p->usb_token) {
        comd_leave(d, flags);
        return 1;
    }
    if (p->open || p->task_busy || !usb_reserve(d, flags)) {
        comd_leave(d, flags);
        return 0;
    }
    comd_leave(d, flags);
    released = usb_release_pending(d, p, usb_time(d));
    usb_drop_mapping(d, 0);
    flags = comd_enter(d);
    if (released)
        p->closing = p->usb_retries = 0;
    d->usb.busy = 0;
    comd_leave(d, flags);
    return released;
}

static void usb_shutdown(struct rdcu_comd *d)
{
    unsigned id, flags;

    if (!d->usb.segment)
        return;
    flags = comd_enter(d);

    if (usb_reserve(d, flags)) {
        comd_leave(d, flags);
        for (id = 0; id < COMD_USB_MAX_COM; id++) {
            struct rdcu_comd_port *p = usb_record(d, id);

            if (p->usb_opened || p->usb_token) {
                if (!usb_release(d, p) && p->usb_held)
                    (void)usb_lease(d, p, RDCU_SERXFER_LEASE_RENEW);
                flags = comd_enter(d);
                usb_retire(d, p);
                p->usb_token = 0;
                p->closing = p->usb_held = p->usb_retries = 0;
                comd_leave(d, flags);
            }
        }
        comd_usb_unmap(d, 0);
        d->usb.failed_mapping = 0;
        flags = comd_enter(d);
        d->usb.busy = 0;
    }
    comd_leave(d, flags);
}

static struct rdcu_comd_port *usb_port(struct rdcu_comd *d, unsigned id)
{
    return d->host.usb_interrupt && id < COMD_USB_MAX_COM ? usb_record(d, id) : 0;
}

static void usb_kick(struct rdcu_comd_port *p, unsigned long now)
{
    (void)p;
    (void)now;
}

/* A caller holds exclusion on entry and return. The shared reservation
   pins the USER queues and staging while the DOS call runs with IF set.
   A foreground offer is borrowed for this call only. */
static unsigned usb_transfer(struct rdcu_comd *d, struct rdcu_comd_port *p,
                             unsigned flags, const char RDCU_CQ_FAR *offer,
                             unsigned count, int immediate)
{
    struct rdcu_cq *q = &p->cq;
    struct rdcu_serxfer RDCU_CQ_FAR *x;
    unsigned char RDCU_CQ_FAR *tx;
    unsigned tx_count = 0, room, i, pos, prefix, taken, accepted = 0;
    /* An XOFF, received or the application's, holds the immediate byte
       and the queue (IBMINT.ASM, XmitEmpty's CannotXmit). Nothing is
       offered, so the bytes stay USER's to count, flush or replace. */
    int status, held = q->xoff_held != 0, pending = q->txim && !held;

    d->task_more = 0;
    if (!p->usb_token || p->usb_ended || !usb_reserve(d, flags))
        return 0;
    comd_leave(d, flags);
    x = usb_control_frame(d, p, q->brk ? RDCU_SERXFER_F_BREAK : 0);
    usb_ack(x, p);
    tx = (unsigned char RDCU_CQ_FAR *)x +
         (RDCU_SERXFER_STAGE_TX - RDCU_SERXFER_STAGE_RESULT);
    if (pending)
        tx[tx_count++] = q->tximc;
    else if (immediate && !held)
        tx[tx_count++] = (unsigned char)offer[0];

    pos = q->txget;
    for (i = 0; !held && i < q->txcount && tx_count < 1024; i++) {
        tx[tx_count++] = (unsigned char)q->tx[pos];
        if (++pos == q->txsize)
            pos = 0;
    }
    prefix = tx_count;
    if (!immediate && !held)
        for (i = 0; i < count && tx_count < 1024; i++)
            tx[tx_count++] = (unsigned char)offer[i];

    /* Without input flow control the device's bytes are all taken, and
       those the USER queue has no room for overflow (DataAvail). */
    room = p->closing ? 0 : usb_rx_unpaced(q) ? 1024 : q->rxsize - q->rxcount;
    if (room > 1024)
        room = 1024;
    if (tx_count) {
        x->tx_off = RDCU_SERXFER_STAGE_TX;
        x->tx_seg = (unsigned short)d->usb.segment;
        x->tx_count = (unsigned short)tx_count;
    }
    if (room) {
        x->rx_off = RDCU_SERXFER_STAGE_RX;
        x->rx_seg = (unsigned short)d->usb.segment;
        x->rx_room = (unsigned short)room;
    }

    status = usb_exchange(d, x);
    (void)comd_enter(d);
    if (usb_reply_matches(status, x, p->usb_token, tx_count, room)) {
        const unsigned char RDCU_CQ_FAR *rx = tx +
            (RDCU_SERXFER_STAGE_RX - RDCU_SERXFER_STAGE_TX);

        taken = x->tx_taken;
        if (taken && pending) {
            q->txim = 0;
            taken--;
        } else if (taken && immediate) {
            accepted = 1;
            taken--;
        }
        if (!immediate && x->tx_taken > prefix)
            accepted = x->tx_taken - prefix;
        if (taken > q->txcount)
            taken = q->txcount;
        if (taken)
            rdcu_cq_tx_commit(q, taken);
        for (i = 0; i < x->rx_returned; i++, rx += 2) {
            if (i && !(i % COMD_CHUNK)) {
                comd_leave(d, flags);
                (void)comd_enter(d);
            }
            (void)rdcu_cq_rx_pair(q, rx[0], rx[1]);
        }
        usb_snapshot(p, x, comd_now(d));
        d->task_more = (x->tx_taken && (q->txcount || q->txim)) ||
                       (x->rx_returned && q->rxcount < q->rxsize);
        if (p->usb_break_pending && x->settings_applied == p->usb_break_count) {
            p->usb_break_applied = q->brk;
            p->usb_break_pending = 0;
        }
    } else if (status != COMD_USB_REFUSED || !d->usb.ax_busy) {
        /* DOS may have moved the prefix before writing the result. */
        if (usb_reply_ended(status, x))
            usb_observe_end(p, status);
        else
            usb_end_port(p);
    }
    d->usb.busy = 0;
    return accepted;
}

static int usb_status(struct rdcu_comd *d, struct rdcu_comd_port *p,
                       unsigned flags)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x;
    int status, empty = 0;

    if (!p->usb_token || p->usb_ended || !usb_reserve(d, flags))
        return 0;
    x = usb_prepare(d, p->usb_slot, RDCU_SERXFER_OP_STATUS);
    x->token = p->usb_token;
    comd_leave(d, flags);
    status = usb_exchange(d, x);
    (void)comd_enter(d);
    if (usb_reply_matches(status, x, p->usb_token, 0, 0)) {
        usb_snapshot(p, x, comd_now(d));
        empty = usb_tx_empty(&p->cq, x);
    } else if (usb_reply_ended(status, x))
        usb_observe_end(p, status);
    d->usb.busy = 0;
    return empty;
}

enum usb_control_kind {
    USB_DCB, USB_MANUAL, USB_BREAK, USB_FLUSH
};

/* Called with the common lock held and returns with it held. Once
   published, a control is never submitted again while polling its count. */
static int usb_control(struct rdcu_comd *d, struct rdcu_comd_port *p,
                       enum usb_control_kind kind, int arg, unsigned flags)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x;
    unsigned wire = 0, published = 0, purge_gate = 0, purge_flag = 0;
    unsigned long start, limit = COMD_USB_OPEN_MS;
    int staged = 0, done = 0, failed = 0;
    int status = COMD_USB_REFUSED;
    int result = kind == USB_DCB ? RDCU_CQ_IE_HARDWARE : (int)RDCU_COMD_INVALID;
    int on = kind == USB_BREAK ? arg : p->cq.brk;

    if (!p->usb_token || p->usb_ended || !usb_reserve(d, flags))
        return result;
    if (kind == USB_DCB || kind == USB_MANUAL)
        p->usb_count = (p->usb_count + 1u) & 0xffffu;
    if (kind == USB_BREAK && on == p->cq.brk) {
        if (!p->usb_break_pending && on == p->usb_break_applied) {
            d->usb.busy = 0;
            return (int)p->cq.err;
        }
        if (p->usb_break_pending) {
            published = p->usb_break_count;
            staged = 1;
        }
    }
    if (kind == USB_FLUSH) {
        if (p->cq.dcb.CtsTimeout && p->cq.dcb.CtsTimeout < limit)
            limit = p->cq.dcb.CtsTimeout;
        purge_flag = arg ? RDCU_SERXFER_F_PURGE_RX : RDCU_SERXFER_F_PURGE_TX;
        purge_gate = arg ? RDCU_SERXFER_GATE_RX_PURGED : RDCU_SERXFER_GATE_TX_PURGED;
    }
    start = comd_now(d);
    comd_leave(d, flags);

    do {
        wire = on ? RDCU_SERXFER_F_BREAK : 0;
        if (!staged) {
            if (kind == USB_DCB)
                wire |= RDCU_SERXFER_F_SETTINGS | usb_modem_flags(&d->usb.settings);
            if (kind == USB_MANUAL)
                wire |= RDCU_SERXFER_F_SETTINGS;
            wire |= purge_flag;
        }
        x = usb_control_frame(d, p, wire);
        usb_ack(x, p);
        if (!staged && kind == USB_DCB)
            usb_settings(x, &d->usb.settings, p->usb_count);
        if (!staged && kind == USB_MANUAL) {
            x->manual = (unsigned char)arg;
            x->settings_count = (unsigned short)p->usb_count;
        }
        status = usb_exchange(d, x);
        if (kind == USB_FLUSH && status == COMD_USB_REFUSED && d->usb.ax_busy)
            continue;
        if (!usb_reply_matches(status, x, p->usb_token, 0, 0))
            break;
        {
            unsigned held = comd_enter(d);

            usb_snapshot(p, x, comd_now(d));
            comd_leave(d, held);
        }
        if (p->usb_break_pending && x->settings_applied == p->usb_break_count) {
            p->usb_break_applied = p->cq.brk;
            p->usb_break_pending = 0;
        }

        if (kind == USB_FLUSH) {
            if (!staged && (x->gates & purge_gate)) {
                unsigned held = comd_enter(d);

                published = arg ? x->rx_purge_published : x->tx_purge_published;
                /* $FLUSH leaves the immediate byte waiting. */
                (void)rdcu_cq_flush(&p->cq, arg);
                staged = 1;
                comd_leave(d, held);
            }
            done = staged && published == (arg ? x->rx_purge_applied : x->tx_purge_applied);
        } else {
            if (!staged && (x->work & RDCU_SERXFER_WORK_STAGED) &&
                (kind == USB_BREAK || x->settings_count == p->usb_count)) {
                published = x->settings_published;
                staged = 1;
            }
            done = staged && published == x->settings_applied;
            /* The image updates the failure gate as it completes a
               snapshot. Until this control's own snapshot completes, a
               set gate still reports the one before it. */
            failed = done && (x->gates & RDCU_SERXFER_GATE_SETTINGS_FAILED);
        }
    } while (!done && usb_before(d, start, limit));
    if (failed)
        done = 0;

    (void)comd_enter(d);
    if (staged && kind == USB_DCB) {
        (void)rdcu_cq_setdcb(&p->cq, &d->usb.settings, comd_now(d), !d->host.win31);
        p->cq.dtr = !d->usb.settings.fDtrDisable;
        p->cq.rts = !d->usb.settings.fRtsDisable;
    }
    if (staged && kind == USB_MANUAL && arg >= RDCU_CQ_SETRTS)
        (void)rdcu_cq_ext(&p->cq, arg);
    if (staged && kind == USB_BREAK) {
        (void)rdcu_cq_break(&p->cq, on);
        p->usb_break_count = published;
        p->usb_break_pending = !done;
        if (done)
            p->usb_break_applied = (unsigned char)on;
    }
    if (done && comd_now(d) - start < limit)
        result = kind == USB_DCB ? 0 : (int)p->cq.err;
    if (usb_reply_ended(status, x))
        usb_observe_end(p, status);
    d->usb.busy = 0;
    return result;
}

static int usb_setdcb(struct rdcu_comd *d, struct rdcu_comd_port *p,
                      const struct rdcu_cq_dcb *dcb, unsigned flags)
{
    int result = rdcu_cq_dcbcheck(dcb, !d->host.win31);

    if (result)
        return result;
    d->usb.settings = *dcb;
    return usb_control(d, p, USB_DCB, 0, flags);
}

static int usb_ext(struct rdcu_comd *d, struct rdcu_comd_port *p,
                   int fcn, unsigned flags)
{
    int result;

    if (fcn == RDCU_COMD_RESETDEV)
        return (int)p->cq.err;
    result = usb_control(d, p, USB_MANUAL, fcn, flags);
    /* SETXON restarts the output at once, as ExtCom_FN2 kicks the
       transmitter: what the hold kept back is offered now. */
    if (fcn == RDCU_CQ_SETXON && !p->cq.xoff_held && (p->cq.txcount || p->cq.txim))
        (void)usb_transfer(d, p, flags, 0, 0, 0);
    return result;
}

static int usb_break(struct rdcu_comd *d, struct rdcu_comd_port *p,
                     int on, unsigned flags)
{
    return usb_control(d, p, USB_BREAK, on, flags);
}

static int usb_flush(struct rdcu_comd *d, struct rdcu_comd_port *p,
                     int queue, unsigned flags)
{
    return usb_control(d, p, USB_FLUSH, queue, flags);
}

static const struct comd_ops comd_uart = {
    uart_port, uart_open, uart_close, uart_setdcb, uart_kick,
    uart_ext, uart_break, uart_flush, uart_timer, 0
};
static const struct comd_ops comd_usb = {
    usb_port, usb_open, usb_close, usb_setdcb, usb_kick,
    usb_ext, usb_break, usb_flush, 0, comd_usb_refresh
};
static const struct comd_ops comd_lpt = {
    lpt_port, lpt_open, lpt_close, lpt_setdcb, lpt_kick,
    lpt_ext, lpt_break, lpt_flush, 0, 0
};

static const struct comd_ops *comd_kind(struct rdcu_comd *d, unsigned id)
{
    if (id >= RDCU_COMD_LPT_FIRST)
        return id <= RDCU_COMD_LPT_LAST ? &comd_lpt : 0;
    if (id < RDCU_COMD_UARTS && d->uart[id].open && !d->uart[id].usb_opened)
        return &comd_uart;
    if (id < COMD_USB_MAX_COM && rdcu_comd_usb_limit(&d->host))
        return id < RDCU_COMD_UARTS ? &comd_uart : 0;
    if (id < COMD_USB_MAX_COM && d->host.mode != RDCU_COMD_ENHANCED &&
        (usb_record(d, id)->usb_opened || usb_record(d, id)->usb_token ||
         (d->usb.assignments & (1u << (id + 1))) ||
         (id >= RDCU_COMD_UARTS && d->host.usb_interrupt)))
        return &comd_usb;
    if (d->host.usb_id && d->host.usb_id(d->host.io.ctx, id))
        return &comd_usb;
    return id < RDCU_COMD_UARTS ? &comd_uart : 0;
}

/* These USER calls forward byte IDs. Leave negative Win16 IDs invalid. */
static unsigned comd_user_id(unsigned id)
{
    return id <= 0x7FFFu ? id & 0xFFu : id;
}

/* GetDEB (IBMCOM1.ASM, IBMSETUP.ASM) finds the DEB of COM1 to COM4 and
   LPT1 to LPT3 whether or not the port is open, and the entries answer
   from it. A record that is not open answers in the same way, whether it
   was closed or never opened, and whichever backend serves the COM
   number. COM5 and above have no DEB in either driver and stay invalid.
   The timer and ISR never change the record's open or closed state. */
static struct rdcu_comd_port *comd_idle(struct rdcu_comd *d,
                                        const struct comd_ops *ops, unsigned id)
{
    struct rdcu_comd_port *p;

    if (!ops)
        return 0;
    if (ops == &comd_lpt)
        p = ops->port(d, id);
    else if (id < RDCU_COMD_UARTS)
        p = &d->uart[id];
    else
        return 0;
    /* A USB record closing with its token held only awaits a release. */
    if (!p || p->open || p->printer_busy || (p->closing && !p->usb_token))
        return 0;
    return p;
}

/* $STACOM's COMSTAT. An LPT port reads no input, with no
   status bit (IBMCOM.ASM, StaCom20). */
static void comd_status(struct rdcu_cq_comstat RDCU_CQ_FAR *out,
                        const struct rdcu_cq_comstat *in, int lpt)
{
    out->status = lpt ? 0 : in->status;
    out->cbInQue = lpt ? 0 : in->cbInQue;
    /* $STACOM shows an LPT port no queue at all, since DoLPT keeps none.
       What a printer has not taken here is said. */
    out->cbOutQue = in->cbOutQue;
}

/* An open port's queue is shared with the IRQ and timer. Task entry
   points use the same lock even when they only inspect the state. */
static struct rdcu_comd_port *comd_access(struct rdcu_comd *d,
                                          const struct comd_ops *ops,
                                          unsigned id, unsigned flags)
{
    struct rdcu_comd_port *p = ops ? ops->port(d, id) : 0;

    if (p && p->open && !p->closing && !p->printer_busy && !d->suspended &&
        !(ops == &comd_usb && (d->usb.busy || p->task_busy || (p->usb_held && !p->usb_ended)))) {
        if (ops == &comd_usb)
            p->task_busy = 1;
        return p;
    }
    comd_leave(d, flags);
    return 0;
}

int rdcu_comd_inicom(struct rdcu_comd *d, unsigned id,
                     const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb)
{
    const struct comd_ops *ops = comd_kind(d, id);
    /* Indexed by the negated comd_usb_result, starting with UNAVAILABLE. */
    static const char refresh_trace[] = "bcadefghi";
    int slot = 0, result;

    if (id < COMD_USB_MAX_COM &&
        (d->usb.busy || (!ops && rdcu_comd_usb_limit(&d->host)))) {
        usb_open_trace(d, d->usb.busy ? 'b' : 'Q');
        return RDCU_CQ_IE_HARDWARE;
    }
    if (id < COMD_USB_MAX_COM && !d->suspended && !rdcu_comd_usb_limit(&d->host)) {
        struct rdcu_comd_port *p = usb_record(d, id);

        if (p->open)
            return ops->open(d, p, id, dcb);
        if (p->usb_token && !usb_finish_release(d, p)) {
            usb_open_trace(d, 'R');
            return RDCU_CQ_IE_HARDWARE;
        }
        slot = comd_usb.assignment(d, id);
        if (slot >= 0) {
            p->usb_slot = (unsigned char)slot;
            return comd_usb.open(d, p, id, dcb);
        }
        comd_task_retire_idle(d);
    }
    ops = comd_kind(d, id);
    if (!ops) {
        usb_open_trace(d, 'o');
        return RDCU_CQ_IE_BADID;
    }
    result = ops == &comd_usb ? RDCU_CQ_IE_HARDWARE :
             ops->open(d, ops->port(d, id), id, dcb);
    if (result == RDCU_CQ_IE_HARDWARE && id < COMD_USB_MAX_COM &&
        (ops == &comd_usb || d->host.usb_interrupt))
        usb_open_trace(d, d->suspended ? 'B' :
                       slot < 0 ? refresh_trace[-slot - 1] : 'T');
    return result;
}

int rdcu_comd_setcom(struct rdcu_comd *d, unsigned id,
                     const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb)
{
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d);
    struct rdcu_comd_port *p = comd_access(d, ops, id, flags);
    unsigned cause;
    int result;

    if (!p)
        return ops ? RDCU_CQ_IE_NOPEN : RDCU_CQ_IE_BADID;
    cause = comd_collect(d, p);
    result = RDCU_CQ_IE_DEFAULT;
    if (dcb) {
        comd_dcb(&d->settings, dcb, id);
        result = ops->setdcb(d, p, &d->settings, flags);
    }
    comd_finish(d, p, id, flags, cause);
    return result;
}

int rdcu_comd_setque(struct rdcu_comd *d, unsigned id,
                     const struct rdcu_comd_queues RDCU_CQ_FAR *queues)
{
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p;
    unsigned flags;
    unsigned cause;
    int result;

    if (!ops) {
        if (id < COMD_USB_MAX_COM && rdcu_comd_usb_limit(&d->host))
            usb_open_trace(d, 'Q');
        return (int)RDCU_COMD_INVALID;
    }
    p = ops->port(d, id);
    if (!p) {
        if (ops == &comd_usb)
            usb_open_trace(d, 'U');
        return RDCU_CQ_IE_HARDWARE;
    }
    if (!queues || (ops != &comd_lpt &&
        (!queues->rx || !queues->tx || !queues->rxsize || !queues->txsize))) {
        if (ops == &comd_usb)
            usb_open_trace(d, 'Y');
        return RDCU_CQ_IE_MEMORY;
    }
    if (ops == &comd_usb && p->closing && p->usb_token && !usb_finish_release(d, p)) {
        usb_open_trace(d, 'V');
        return RDCU_CQ_IE_HARDWARE;
    }
    flags = comd_enter(d);
    if ((ops == &comd_lpt && (p->printer_busy || p->closing)) ||
        (id < COMD_USB_MAX_COM && (d->usb.busy || p->task_busy))) {
        comd_leave(d, flags);
        if (id < COMD_USB_MAX_COM)
            usb_open_trace(d, 'D');
        return (int)RDCU_COMD_INVALID;
    }
    if (ops == &comd_usb) {
        if (!queue_span(queues->rx, queues->rxsize) ||
            !queue_span(queues->tx, queues->txsize)) {
            comd_leave(d, flags);
            usb_open_trace(d, 'Y');
            return RDCU_CQ_IE_MEMORY;
        }
        p->queue_version++;
        d->task_mask &= (unsigned)~(1u << id);
        p->task_busy = 1;
    } else if (ops == &comd_lpt) {
        if (queues->tx && queues->txsize && !queue_span(queues->tx, queues->txsize)) {
            comd_leave(d, flags);
            return RDCU_CQ_IE_MEMORY;
        }
        p->queue_version++;
        d->task_mask &= (unsigned)~COMD_LPT_TASK_BIT(id);
        d->task_printer_kick &= (unsigned)~COMD_LPT_TASK_BIT(id);
    }
    cause = comd_collect(d, p);
    if (ops == &comd_lpt)
        result = lpt_setque(d, p, id, queues->tx, queues->txsize);
    else
        result = rdcu_cq_setque(&p->cq, queues->rx, queues->rxsize,
                               queues->tx, queues->txsize);
    if (p->open && !d->suspended)
        ops->kick(p, comd_now(d));
    comd_finish(d, p, id, flags, cause);
    return result;
}

int rdcu_comd_reccom(struct rdcu_comd *d, unsigned id)
{
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d);
    struct rdcu_comd_port *p = comd_access(d, ops, id, flags);
    unsigned cause;
    int result;

    if (!p)
        return -1;
    if (ops == &comd_usb)
        (void)usb_transfer(d, p, flags, 0, 0, 0);
    cause = comd_collect(d, p);
    if (p->usb_ended)
        result = (int)rdcu_cq_read_queued(&p->cq, (rdcu_cq_ptr)&d->byte, 1);
    else
        result = rdcu_cq_rec(&p->cq, &d->byte);
    ops->kick(p, comd_now(d));
    /* Save the answer before notification can call back into the driver. */
    result = result == 1 ? d->byte : (result ? -1 : -2);
    comd_finish(d, p, id, flags, cause);
    return result;
}

int rdcu_comd_sndcom(struct rdcu_comd *d, unsigned id, unsigned char byte)
{
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d);
    struct rdcu_comd_port *p = comd_access(d, ops, id, flags);
    unsigned cause;
    int result;

    if (!p)
        return (int)RDCU_COMD_INVALID;
    if (ops == &comd_usb) {
        d->byte = byte;
        result = (int)usb_transfer(d, p, flags, (rdcu_cq_ptr)&d->byte, 1, 0);
        if (p->usb_ended)
            result = (int)RDCU_CQ_CE_MODE;
        else if (result)
            result = 0;
        else if (rdcu_cq_tx(&p->cq, byte))
            /* $SNDCOM queues a byte the device has not taken. It follows
               the queue out, and a full queue answers CE_TXFULL. */
            result = (int)p->cq.err;
        comd_finish(d, p, id, flags, 0);
        return result;
    }
    if (p->printer_failed) {
        comd_leave(d, flags);
        return RDCU_CQ_CE_MODE;
    }
    /* The Windows 3.0 WriteComm sends each byte here, one after another, and
       ends at an error. The run has WriteComm's two seconds: past them a byte
       is queued for the helper, and a full queue ends the run. The clock
       goes by BIOS ticks: one may pass between two calls, two may not. */
    if (id >= RDCU_COMD_LPT_FIRST) {
        if (comd_now(d) - p->printer_end >= COMD_LPT_TURN_MS) {
            p->printer_start = comd_now(d);
            p->printer_ended = 0;
        }
        /* A full queue refuses the byte only where the printer takes none. */
        if (p->cq.txcount >= p->cq.txsize)
            flags = lpt_run(d, p, flags);
        if (!p->open || p->printer_failed) {
            comd_leave(d, flags);
            return RDCU_CQ_CE_MODE;
        }
    }
    cause = comd_collect(d, p);
    result = rdcu_cq_tx(&p->cq, byte);
    if (result)
        result = (int)p->cq.err;
    ops->kick(p, comd_now(d));
    comd_finish(d, p, id, flags, cause);
    if (id >= RDCU_COMD_LPT_FIRST) {
        flags = lpt_run(d, p, comd_enter(d));
        p->printer_end = comd_now(d) - (result ? COMD_LPT_TURN_MS : 0);
        lpt_rest(d, p, id, flags);
    }
    return result;
}

int rdcu_comd_ctx(struct rdcu_comd *d, unsigned user_id, unsigned char byte)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d);
    struct rdcu_comd_port *p = comd_idle(d, ops, id);
    unsigned cause;
    int result, late;

    /* $SNDIMM keeps the byte in the DEB's immediate slot. An LPT byte goes
       through $SNDCOM, which cannot print on a closed port: 4000h. */
    if (p) {
        result = ops == &comd_lpt ? 0x4000 : rdcu_cq_ctx(&p->cq, byte);
        comd_leave(d, flags);
        return result;
    }
    p = comd_access(d, ops, id, flags);
    if (!p)
        return (int)RDCU_COMD_INVALID;
    if (ops == &comd_usb) {
        /* $SNDIMM tests the immediate slot first: 4000h while an earlier
           byte still waits, with nothing offered. */
        if (p->cq.txim) {
            comd_finish(d, p, id, flags, 0);
            return 0x4000;
        }
        d->byte = byte;
        result = (int)usb_transfer(d, p, flags, (rdcu_cq_ptr)&d->byte, 1, 1);
        if (p->usb_ended)
            result = (int)RDCU_CQ_CE_MODE;
        else if (result)
            result = 0;
        else
            /* A byte the device has not taken waits in the immediate slot,
               as $SNDIMM's does, and goes before the queue. */
            result = rdcu_cq_ctx(&p->cq, byte);
        comd_finish(d, p, id, flags, 0);
        return result;
    }
    if (p->printer_failed) {
        comd_leave(d, flags);
        return 0x4000;                          /* not queued; stacom has CE_MODE */
    }
    lpt_new_run(d, p);
    cause = comd_collect(d, p);
    /* $SNDIMM sends an LPT byte through $SNDCOM, behind the queued bytes,
       and answers 4000h for any error, including one the printer reports
       before the call returns. */
    if (ops == &comd_lpt)
        result = rdcu_cq_tx(&p->cq, byte) ? 0x4000 : 0;
    else
        result = rdcu_cq_ctx(&p->cq, byte);
    ops->kick(p, comd_now(d));
    comd_finish(d, p, id, flags, cause);
    late = lpt_foreground(d, p, id, usb_time(d));
    if (late) {
        /* What is refused is not printed later: the byte is the queue's last,
           where the turn did not send it. */
        flags = comd_enter(d);
        if (late == 2 && p->open && !p->cq.txcount) {
            comd_leave(d, flags);               /* it was sent */
            return result;
        }
        if (!result && p->open && p->cq.txcount) {
            p->cq.txput = (p->cq.txput ? p->cq.txput : p->cq.txsize) - 1;
            p->cq.txcount--;
        }
        comd_leave(d, flags);
        result = 0x4000;
    }
    return result;
}

int rdcu_comd_trmcom(struct rdcu_comd *d, unsigned id)
{
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p = ops ? ops->port(d, id) : 0;

    if (!p || (!p->open && !(ops == &comd_usb && p->usb_token)))
        return (int)RDCU_COMD_INVALID;
    return ops->close(d, p);
}

unsigned rdcu_comd_stacom(struct rdcu_comd *d, unsigned user_id,
                          struct rdcu_cq_comstat RDCU_CQ_FAR *status)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d), result;
    struct rdcu_comd_port *p = comd_idle(d, ops, id);

    /* $STACOM answers a port that is not open from its DEB. */
    if (p) {
        result = rdcu_cq_status(&p->cq, &d->status);
        if (status)
            comd_status(status, &d->status, ops == &comd_lpt);
        comd_leave(d, flags);
        return result;
    }
    p = comd_access(d, ops, id, flags);
    if (!p)
        return RDCU_COMD_INVALID;
    if (ops == &comd_usb) {
        /* Windows 3.0 USER can consult cbInQue before asking for bytes.
           A full queue without input flow control takes what the device
           holds, so that the excess overflows as DataAvail (IBMINT.ASM)
           drops it. */
        if ((!d->host.win31 && status && p->cq.rxcount < p->cq.rxsize) ||
            (usb_rx_unpaced(&p->cq) && p->cq.rxcount >= p->cq.rxsize))
            (void)usb_transfer(d, p, flags, 0, 0, 0);
        else
            usb_status(d, p, flags);
    }
    result = rdcu_cq_status(&p->cq, status ? &d->status : 0);
    lpt_new_run(d, p);
    if (p->printer_failed)
        result |= RDCU_CQ_CE_MODE;
    if (status) {
        /* QOutCount leaves out the immediate byte. Bytes the device holds
           are still the application's output. */
        if (ops == &comd_usb)
            d->status.cbOutQue = (unsigned short)(p->cq.txcount + p->usb_remote_tx);
        comd_status(status, &d->status, ops == &comd_lpt);
    }
    comd_finish(d, p, id, flags, 0);
    return result;
}

unsigned long rdcu_comd_cextfcn(struct rdcu_comd *d, unsigned user_id, int fcn)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p;
    unsigned flags;
    unsigned cause;
    int result;

    /* An unknown ID answers GetDEB's 8000h in AX on both versions. Retail
       Windows 3.1 leaves 0BFFh in DX there, a residue not copied. */
    if (!ops)
        return RDCU_COMD_INVALID;
    /* Windows 3.1's $EXTCOM (IBMCOM.ASM) serves 8 to 11 on a COM port,
       open or not. It serves only RESETDEV on an LPT port, and Windows
       3.0's (IBMCOM1.ASM) nothing above it: the error word. */
    if (d->host.win31 && ops != &comd_lpt &&
        fcn >= RDCU_COMD_GETMAXLPT && fcn <= 11) {
        if (fcn == RDCU_COMD_GETMAXLPT)
            return RDCU_COMD_LPT_LAST;
        if (fcn == RDCU_COMD_GETMAXCOM)
            return d->host.usb_interrupt && !rdcu_comd_usb_limit(&d->host) ?
                   COMD_USB_MAX_COM - 1 : RDCU_COMD_UARTS - 1;
        return ops == &comd_uart ? comd_baseirq(d, id) : 0;
    }
    /* A port that is not open answers with its error word and is left
       alone. The drivers' line and printer writes there are not copied. */
    p = comd_idle(d, ops, id);
    if (p)
        return p->cq.err;
    flags = comd_enter(d);
    p = comd_access(d, ops, id, flags);
    if (!p)
        return RDCU_COMD_INVALID;
    if (ops == &comd_lpt && fcn == RDCU_COMD_RESETDEV) {
        lpt_new_run(d, p);
        return (unsigned short)lpt_reset(d, p, id, flags);
    }
    cause = comd_collect(d, p);
    if (fcn >= RDCU_CQ_SETXOFF && fcn <= RDCU_COMD_RESETDEV)
        result = ops->ext(d, p, fcn, flags);
    else
        result = (int)p->cq.err;
    comd_finish(d, p, id, flags, cause);
    return (unsigned short)result;
}

int rdcu_comd_cflush(struct rdcu_comd *d, unsigned user_id, int queue)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p = comd_idle(d, ops, id);
    unsigned flags, cause;
    int result;

    /* $FLUSH answers a port that is not open with its error word. */
    if (p)
        return (int)p->cq.err;
    flags = comd_enter(d);
    p = comd_access(d, ops, id, flags);
    if (!p)
        return (int)RDCU_COMD_INVALID;
    cause = comd_collect(d, p);
    result = ops->flush(d, p, queue, flags);
    comd_finish(d, p, id, flags, cause);
    return result;
}

struct rdcu_comd_events RDCU_CQ_FAR *rdcu_comd_cevt(
    struct rdcu_comd *d, unsigned user_id, unsigned mask)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p = comd_idle(d, ops, id);
    unsigned flags;

    /* $EVT gives a COM port its DEB's event word whether or not it is
       open, and an LPT port none. */
    if (p)
        return ops == &comd_lpt ? 0 : &p->events;
    flags = comd_enter(d);
    p = comd_access(d, ops, id, flags);
    if (!p)
        return 0;
    /* An LPT port keeps no event mask: stock raises no printer event. */
    if (ops != &comd_lpt)
        rdcu_cq_cevt(&p->cq, mask);
    comd_finish(d, p, id, flags, 0);
    return ops == &comd_lpt ? 0 : &p->events;
}

unsigned rdcu_comd_cevtget(struct rdcu_comd *d, unsigned user_id, unsigned mask)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d), result;
    struct rdcu_comd_port *p = comd_idle(d, ops, id);

    /* $EVTGET reads a COM port's resident event word whether or not it is
       open, the word $EVT gave, and clears the requested bits. */
    if (p) {
        result = 0;
        if (ops != &comd_lpt) {
            result = p->events.word;
            p->events.word = (unsigned short)(result & ~mask);
        }
        comd_leave(d, flags);
        return result;
    }
    p = comd_access(d, ops, id, flags);
    if (!p)
        return 0;
    /* $EVTGET reads no event word for an LPT port. AH is zero there and
       AL keeps what the entry left in it, so AX zero is answered. */
    result = 0;
    if (ops != &comd_lpt) {
        result = p->cq.evt;
        (void)rdcu_cq_cevtget(&p->cq, mask);
    }
    comd_finish(d, p, id, flags, 0);
    return result;
}

static int comd_break(struct rdcu_comd *d, unsigned user_id, int on)
{
    unsigned id = comd_user_id(user_id);
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p = comd_idle(d, ops, id);
    unsigned flags, cause;
    int result;

    /* $SETBRK and $CLRBRK answer a port that is not open with its error
       word. Their LCR write there is not copied. */
    if (p)
        return (int)p->cq.err;
    flags = comd_enter(d);
    p = comd_access(d, ops, id, flags);
    if (!p)
        return (int)RDCU_COMD_INVALID;
    cause = comd_collect(d, p);
    result = ops->brk(d, p, on, flags);
    comd_finish(d, p, id, flags, cause);
    return result;
}

int rdcu_comd_csetbrk(struct rdcu_comd *d, unsigned id)
{
    return comd_break(d, id, 1);
}

int rdcu_comd_cclrbrk(struct rdcu_comd *d, unsigned id)
{
    return comd_break(d, id, 0);
}

struct rdcu_cq_dcb RDCU_CQ_FAR *rdcu_comd_getdcb(struct rdcu_comd *d, unsigned id)
{
    const struct comd_ops *ops = comd_kind(d, id);
    struct rdcu_comd_port *p = ops ? ops->port(d, id) : 0;

    if (!p)
        return 0;
    return &p->cq.dcb;
}

unsigned rdcu_comd_write(struct rdcu_comd *d, unsigned id,
                         const char RDCU_CQ_FAR *bytes, unsigned count)
{
    const struct comd_ops *ops;
    unsigned flags, cause, done = 0, limit, stop, left;
    int stopped = 0;
    unsigned long deadline;
    struct rdcu_comd_port *p;

    if (!count)
        return 0;
    ops = comd_kind(d, id);
    flags = comd_enter(d);
    p = comd_access(d, ops, id, flags);
    if (!p)
        return 0;
    if (ops == &comd_usb) {
        done = usb_transfer(d, p, flags, bytes, count, 0);
        /* SNDCOMSTR queues what the device has not taken, in the room the
           queue has; it follows the queue out. A full queue answers the
           count queued and latches CE_TXFULL. */
        while (done < count && !p->usb_ended &&
               !rdcu_cq_tx(&p->cq, (unsigned char)bytes[done])) {
            if (!(++done % COMD_CHUNK)) {
                comd_leave(d, flags);
                flags = comd_enter(d);
            }
        }
        comd_finish(d, p, id, flags, 0);
        return done;
    }
    lpt_new_run(d, p);
    cause = comd_collect(d, p);
    /* IBMCOM.ASM, SNDCOMSTR: fill the space that exists at entry, and
       report the count even when a previous error is still pending. */
    limit = p->cq.txsize - p->cq.txcount;
    if (limit > count)
        limit = count;
    while (done < limit && !p->printer_failed) {
        stop = limit - done > COMD_CHUNK ? done + COMD_CHUNK : limit;
        while (done < stop) {
            (void)rdcu_cq_tx(&p->cq, (unsigned char)bytes[done]);
            done++;
        }
        if (done < limit) {
            comd_leave(d, flags);
            flags = comd_enter(d);
            cause |= comd_collect(d, p);
        }
    }
    if (done < count && !p->printer_failed && ops != &comd_lpt)
        p->cq.err |= RDCU_CQ_CE_TXFULL;
    ops->kick(p, comd_now(d));
    comd_finish(d, p, id, flags, cause);
    if (ops == &comd_lpt) {
        /* DoLPT prints before SNDCOMSTR returns, whatever the queue's size,
           so a program that ends without a close has lost nothing. The queue
           is filled again as long as the printer empties it. */
        flags = comd_enter(d);
        deadline = comd_now(d) + COMD_LPT_DRAIN_MS;
        do {
            flags = lpt_drain(d, 1u << (p - d->lpt), flags, deadline, &stopped);
            left = p->cq.txcount;
            if (done == count)
                break;
            while (p->open && !p->printer_failed && done < count && p->cq.txcount < p->cq.txsize) {
                (void)rdcu_cq_tx(&p->cq, (unsigned char)bytes[done]);
                if (!(++done % COMD_CHUNK)) {
                    comd_leave(d, flags);
                    flags = comd_enter(d);
                }
            }
            /* A printer that stopped is waited for once: the queue takes
               what it has room for. */
        } while (p->open && !p->printer_failed && !left && !stopped);
        if (done < count && p->open && !p->printer_failed)
            p->cq.err |= RDCU_CQ_CE_TXFULL;
        /* What is left when the time is used up is a time-out. */
        if (p->open && p->cq.txcount && rdcu_comd_printer_expired(comd_now(d), deadline))
            rdcu_cq_printer_error(&p->cq, COMD_CE_PTO);
        lpt_rest(d, p, id, flags);
    }
    return done;
}

unsigned rdcu_comd_read(struct rdcu_comd *d, unsigned id, rdcu_cq_ptr bytes,
                        unsigned count)
{
    const struct comd_ops *ops;
    unsigned flags, cause, done = 0, limit, chunk, copied;
    struct rdcu_comd_port *p;

    if (!count)
        return 0;
    ops = comd_kind(d, id);
    flags = comd_enter(d);
    p = comd_access(d, ops, id, flags);
    if (!p)
        return 0;
    if (ops == &comd_usb)
        (void)usb_transfer(d, p, flags, 0, 0, 0);
    cause = comd_collect(d, p);
    limit = p->cq.err && !p->usb_ended ? 0 : p->cq.rxcount;
    if (limit > count)
        limit = count;
    while (done < limit) {
        chunk = limit - done > COMD_CHUNK ? COMD_CHUNK : limit - done;
        copied = rdcu_cq_read_queued(&p->cq, bytes + done, chunk);
        done += copied;
        if (copied < chunk)
            break;
        if (done < limit) {
            comd_leave(d, flags);
            flags = comd_enter(d);
            cause |= comd_collect(d, p);
        }
    }
    ops->kick(p, comd_now(d));
    comd_finish(d, p, id, flags, cause);
    return done;
}

int rdcu_comd_enable(struct rdcu_comd *d, unsigned id, unsigned window,
                     unsigned in_trigger, unsigned out_trigger)
{
    const struct comd_ops *ops = comd_kind(d, id);
    unsigned flags = comd_enter(d);
    struct rdcu_comd_port *p = comd_access(d, ops, id, flags);
    int result;

    /* $ENANOTIFY (IBMSETUP.ASM) answers 1 for any ID GetDEB finds. */
    if (!p)
        return comd_idle(d, ops, id) != 0;
    p->window = window;
    result = rdcu_cq_enable(&p->cq, window != 0, in_trigger, out_trigger);
    if (ops == &comd_usb)
        rdcu_cq_tx_level(&p->cq, (unsigned long)p->cq.txcount + p->cq.txim + p->usb_remote_tx);
    comd_finish(d, p, id, flags, 0);
    return result;
}

static int comd_rollback_retake(struct rdcu_comd *d)
{
    unsigned i = RDCU_COMD_UARTS, flags;
    int clean = 1;

    while (i--) {
        struct rdcu_comd_port *p = &d->uart[i];

        /* Restore the DOS IER only after giving up the vector slot. */
        if (p->retaken && comd_vector(d, p, 0, 0)) {
            flags = comd_enter(d);
            p->hooked = p->retaken = 0;
            (void)rdcu_ur_swap_ier(&p->ur, p->dos_ier);
            comd_leave(d, flags);
        }
        if (p->retaken)
            clean = 0;
    }
    return clean;
}

static int comd_suspend_uarts(struct rdcu_comd *d)
{
    unsigned i, flags;
    unsigned long started;
    int result = 1, busy, retakes_released = 1;
    int was_suspended = d->suspended;

    /* A failed reactivation can leave both quiet retakes and live UARTs.
       Quiet retakes need their saved DOS IER restored on removal. */
    if (was_suspended)
        retakes_released = comd_rollback_retake(d);
    flags = comd_enter(d);
    for (i = 0; i < RDCU_COMD_UARTS; i++)
        if (d->uart[i].open && d->uart[i].hooked && !d->uart[i].retaken)
            rdcu_ur_tx_quiet(&d->uart[i].ur, 1);
    started = comd_now(d);
    for (;;) {
        busy = 0;
        for (i = 0; i < RDCU_COMD_UARTS; i++)
            if (d->uart[i].open && d->uart[i].hooked && !d->uart[i].retaken &&
                !rdcu_ur_tx_empty(&d->uart[i].ur))
                busy = 1;
        if (!busy)
            break;
        if (!(flags & 0x200) || comd_now(d) - started >= COMD_STALLED_MS) {
            for (i = 0; i < RDCU_COMD_UARTS; i++)
                if (d->uart[i].open && d->uart[i].hooked && !d->uart[i].retaken)
                    uart_ungate(&d->uart[i], comd_now(d));
            comd_leave(d, flags);
            return 0;
        }
        comd_leave(d, flags);
        flags = comd_enter(d);
    }

    comd_leave(d, flags);
    for (i = 0; result && i < RDCU_COMD_UARTS; i++) {
        struct rdcu_comd_port *p = &d->uart[i];

        if (p->hooked && !p->retaken) {
            flags = comd_enter(d);
            if (p->open)
                result = uart_gate(d, p, 0, flags, started);
            comd_leave(d, flags);
            if (result && comd_vector(d, p, 0, 0)) {
                flags = comd_enter(d);
                p->hooked = 0;
                comd_leave(d, flags);
            } else {
                result = 0;
            }
        }
    }
    flags = comd_enter(d);
    if (!result)
        for (i = 0; i < RDCU_COMD_UARTS; i++)
            if (d->uart[i].open && d->uart[i].hooked && !d->uart[i].retaken)
                uart_ungate(&d->uart[i], comd_now(d));
    /* An unlocked UART call may have let new printer work start. */
    lpt_retire(d);
    d->suspended = 1;
    comd_leave(d, flags);
    if (!result && !was_suspended)
        (void)comd_reactivate_uarts(d);
    return result && retakes_released;
}

static int comd_reactivate_uarts(struct rdcu_comd *d)
{
    unsigned i, flags;

    if (d->host.mode != RDCU_COMD_STANDARD || !d->suspended)
        return 1;
    for (i = 0; i < RDCU_COMD_UARTS; i++) {
        struct rdcu_comd_port *p = &d->uart[i];

        if (p->open && !p->hooked && !p->usb_opened) {
            flags = comd_enter(d);
            p->dos_ier = rdcu_ur_swap_ier(&p->ur, 0);
            comd_leave(d, flags);
            if (!comd_line_ok(d, p->ur.irq) || !comd_vector(d, p, 1, 0)) {
                flags = comd_enter(d);
                (void)rdcu_ur_swap_ier(&p->ur, p->dos_ier);
                comd_leave(d, flags);
                goto rejected;
            }
            flags = comd_enter(d);
            p->hooked = p->retaken = 1;
            comd_leave(d, flags);
        }
    }
    flags = comd_enter(d);
    for (i = 0; i < RDCU_COMD_UARTS; i++) {
        struct rdcu_comd_port *p = &d->uart[i];

        if (p->retaken) {
            rdcu_ur_resume(&p->ur, comd_now(d));
            p->paused = p->retaken = 0;
            uart_ungate(p, comd_now(d));
            if (d->host.win31)
                rdcu_cq_rx_status(&p->cq, RDCU_CQ_CE_OVERRUN);
            comd_events(p);
        }
    }
    d->suspended = 0;
    comd_leave(d, flags);
    return 1;

rejected:
    (void)comd_rollback_retake(d);
    return 0;
}

enum comd_switch_failure {
    COMD_SWITCH_OK,
    COMD_SWITCH_UART,
    COMD_SWITCH_RESERVATION,
    COMD_SWITCH_DEADLINE,
    COMD_SWITCH_REFUSED
};

/* Each sweep visits only ports still waiting for the requested transition.
   Leave one BIOS clock interval for a ring-only call at the deadline. */
static int usb_switch_leases(struct rdcu_comd *d, unsigned op)
{
    unsigned turn, id, flags;
    unsigned long start = usb_time(d);
    int renew = op == RDCU_SERXFER_LEASE_RENEW;
    int pending, complete = 1;

    if (!usb_has_tokens(d))
        return COMD_SWITCH_OK;
    for (turn = 0; turn < COMD_USB_LEASE_TURNS; turn++) {
        pending = 0;
        for (id = 0; id < COMD_USB_MAX_COM; id++) {
            struct rdcu_comd_port *p = usb_record(d, id);

            if (!p->open || p->closing || p->usb_ended || !p->usb_token ||
                (renew ? !p->usb_held : p->usb_held == COMD_USB_HOLD_CONFIRMED))
                continue;
            if (!usb_before(d, start, COMD_USB_LEASE_MS - COMD_USB_CALL_MS))
                return COMD_SWITCH_DEADLINE;
            flags = comd_enter(d);
            /* These task-side switch entries can arrive under CLI. Pin the
               frame before opening the interrupt window for the exchange. */
            if (!usb_reserve(d, flags | COMD_IF)) {
                comd_leave(d, flags);
                return COMD_SWITCH_RESERVATION;
            }
            comd_leave(d, flags | COMD_IF);
            if (renew && p->usb_held == COMD_USB_HOLD_UNCERTAIN) {
                if (usb_release(d, p))
                    usb_drop_mapping(d, 1);
                else
                    complete = 0;
                (void)comd_enter(d);
                usb_end_port(p);
            } else {
                if (!usb_lease(d, p, op))
                    pending = 1;
                (void)comd_enter(d);
            }
            d->usb.busy = 0;
            comd_leave(d, flags);
        }
        if (!pending) {
            if (!usb_before(d, start, COMD_USB_LEASE_MS))
                return COMD_SWITCH_DEADLINE;
            return complete ? COMD_SWITCH_OK : COMD_SWITCH_REFUSED;
        }
    }
    return COMD_SWITCH_REFUSED;
}

static void comd_switch_trace(struct rdcu_comd *d, unsigned event, unsigned value)
{
    if (d->host.switch_trace)
        d->host.switch_trace(event, value);
}

static int comd_switch_begin(struct rdcu_comd *d)
{
    unsigned flags = comd_enter(d);
    int owned = !d->switching;

    if (owned)
        d->switching = 1;
    comd_leave(d, flags);
    return owned;
}

static void comd_switch_end(struct rdcu_comd *d)
{
    unsigned flags = comd_enter(d);

    d->switching = 0;
    comd_leave(d, flags);
}

static int comd_reactivate(struct rdcu_comd *d);

int rdcu_comd_suspend(struct rdcu_comd *d)
{
    unsigned flags;
    int reason;

    if (d->host.mode == RDCU_COMD_ENHANCED)
        return 1;
    if (!comd_switch_begin(d))
        return 0;
    comd_switch_trace(d, 'S', d->host.mode);
    flags = comd_enter(d);
    lpt_retire(d);
    if (d->host.mode == RDCU_COMD_STANDARD) {
        comd_leave(d, flags);
        if (!comd_suspend_uarts(d)) {
            comd_switch_trace(d, 'B', COMD_SWITCH_UART);
            comd_switch_trace(d, 's', 0);
            comd_switch_end(d);
            return 0;
        }
        flags = comd_enter(d);
    }
    d->suspended = 1;
    d->task_mask = d->task_printer_kick = 0;
    comd_leave(d, flags);
    reason = usb_switch_leases(d, RDCU_SERXFER_LEASE_HOLD);
    if (reason) {
        comd_switch_trace(d, 'B', reason);
        (void)comd_reactivate(d);
    }
    comd_switch_trace(d, 's', !reason);
    comd_switch_end(d);
    return !reason;
}

static int comd_reactivate(struct rdcu_comd *d)
{
    unsigned id, flags;
    int reason, uart_ok;

    comd_switch_trace(d, 'R', d->host.mode);
    if (!d->suspended) {
        comd_switch_trace(d, 'r', 1);
        return 1;
    }
    reason = usb_switch_leases(d, RDCU_SERXFER_LEASE_RENEW);
    if (reason)
        comd_switch_trace(d, 'b', reason);
    flags = comd_enter(d);
    for (id = 0; id < COMD_USB_MAX_COM; id++) {
        struct rdcu_comd_port *p = usb_record(d, id);

        if (p->open && p->usb_held) {
            p->usb_retries = COMD_USB_LEASE_TURNS;
            p->usb_retry_start = comd_now(d);
        }
    }
    if (d->host.mode == RDCU_COMD_REAL)
        d->suspended = 0;
    comd_leave(d, flags);
    uart_ok = comd_reactivate_uarts(d);
    if (!uart_ok)
        comd_switch_trace(d, 'b', COMD_SWITCH_UART);
    comd_switch_trace(d, 'r', uart_ok && !reason);
    return uart_ok && !reason;
}

int rdcu_comd_reactivate(struct rdcu_comd *d)
{
    int result;

    if (d->host.mode == RDCU_COMD_ENHANCED)
        return 1;
    if (!comd_switch_begin(d))
        return 0;
    result = comd_reactivate(d);
    comd_switch_end(d);
    return result;
}

static int comd_task_matches(struct rdcu_comd *d, unsigned window,
                             unsigned long serial)
{
    return window && d->task_window == window && d->task_serial == serial;
}

int rdcu_comd_task_live(struct rdcu_comd *d, unsigned window, unsigned long serial)
{
    unsigned flags = comd_enter(d);
    int live = comd_task_matches(d, window, serial);

    comd_leave(d, flags);
    return live;
}

int rdcu_comd_task_lost(struct rdcu_comd *d, unsigned window, unsigned long serial)
{
    unsigned id, flags = comd_enter(d);
    int lost = comd_task_matches(d, window, serial);

    if (lost) {
        comd_task_clear(d);
        for (id = 0; id < sizeof(d->lpt) / sizeof(d->lpt[0]); id++) {
            struct rdcu_comd_port *p = &d->lpt[id];

            if (p->open && !p->printer_failed) {
                if (p->printer_busy)
                    lpt_retire(d);
                p->printer_failed = 1;
                rdcu_cq_printer_error(&p->cq, RDCU_CQ_CE_MODE);
                comd_events(p);
            }
        }
    }
    comd_leave(d, flags);
    return lost;
}

static int comd_task_pending(struct rdcu_comd *d, unsigned window,
                             unsigned long serial, unsigned wake)
{
    return comd_task_matches(d, window, serial) && d->task_posted &&
           d->task_wake == wake;
}

int rdcu_comd_task_ack(struct rdcu_comd *d, unsigned window, unsigned long serial,
                      unsigned wake)
{
    unsigned flags = comd_enter(d);
    int pending = comd_task_pending(d, window, serial, wake);

    if (pending)
        d->task_posted = 0;
    comd_leave(d, flags);
    return pending;
}

static void usb_arm_retry(struct rdcu_comd_port *p, unsigned long now)
{
    p->usb_retries = COMD_USB_LEASE_TURNS;
    p->usb_retry_start = now;
}

static void usb_expire_retry(struct rdcu_comd_port *p, unsigned long now)
{
    if (p->usb_retries && now - p->usb_retry_start < COMD_USB_OPEN_MS - COMD_USB_CALL_MS)
        return;
    p->usb_retries = 0;
    if (p->open && !p->usb_ended && p->usb_held) {
        usb_end_port(p);
        usb_arm_retry(p, now);
    } else if (p->usb_ended == COMD_USB_RETAKE_PENDING)
        usb_end_port(p);
}

static int comd_usb_runnable(struct rdcu_comd_port *p, unsigned long now)
{
    if (p->task_busy || !p->usb_token)
        return 0;
    if (p->closing || p->usb_held || p->usb_ended == COMD_USB_FAILED ||
        p->usb_ended == COMD_USB_RETAKE_PENDING) {
        usb_expire_retry(p, now);
        return p->usb_retries != 0;
    }
    return p->open;
}

/* Poll AWAY with the same ended token. A successful replay is published
   only once the group of task-side re-takes has finished. */
static int usb_retake(struct rdcu_comd *d, struct rdcu_comd_port *p,
                      unsigned long start)
{
    struct rdcu_serxfer RDCU_CQ_FAR *x;
    unsigned long ended = p->usb_token;
    int status, opened;

    if (!usb_before(d, start, COMD_USB_OPEN_MS - COMD_USB_CALL_MS)) {
        usb_end_port(p);
        return 0;
    }
    x = usb_prepare(d, p->usb_slot, RDCU_SERXFER_OP_STATUS);
    x->token = ended;
    status = usb_exchange(d, x);
    if (status == COMD_USB_REFUSED && d->usb.ax_busy)
        return 0;
    if (status != RDCU_E_AWAY || !usb_reply_ended(status, x)) {
        usb_end_port(p);
        return status == RDCU_E_BUSY && usb_reply_ended(status, x) ? -1 : 0;
    }
    if (x->present != 1 || !(x->work & RDCU_SERXFER_WORK_READY))
        return 0;
    if (!usb_before(d, start, COMD_USB_OPEN_MS - COMD_USB_CALL_MS)) {
        usb_end_port(p);
        return 0;
    }
    opened = usb_initialize(d, p, &p->cq.dcb, start, ended);
    if (opened == 1)
        return 1;
    if (opened == COMD_USB_INIT_RETRY) {
        if (p->usb_ended != COMD_USB_RETAKE_PENDING) {
            p->usb_ended = COMD_USB_RETAKE_PENDING;
            usb_arm_retry(p, start);
        }
        return 0;
    }
    usb_end_port(p);
    if (p->usb_token != ended) {
        if (usb_release(d, p))
            usb_drop_mapping(d, 1);
        else
            usb_arm_retry(p, usb_time(d));
    }
    return opened == COMD_USB_INIT_CONFLICT ? -1 : 0;
}

static void comd_task_wake(struct rdcu_comd *d)
{
    unsigned id, mask = 0, window, wake, flags = comd_enter(d);
    unsigned long serial;

    if (d->suspended || d->task_running)
        goto done;
    /* Expire USB retry budgets even when the helper claim is gone or
       there is an outstanding wake. Only the task can issue a DOS call. */
    if (d->usb.segment && !d->usb.busy) {
        unsigned long now = comd_now(d);

        for (id = 0; id < COMD_USB_MAX_COM; id++)
            if (comd_usb_runnable(usb_record(d, id), now))
                mask |= 1u << id;
    }
    if (!d->task_window)
        goto done;
    if (d->task_posted) {
        d->task_mask |= d->task_printer_kick;
        d->task_printer_kick = 0;
        goto done;
    }
    d->task_printer_kick = 0;
    if (d->host.task_printer && !d->printer_active)
        for (id = RDCU_COMD_LPT_FIRST; id <= RDCU_COMD_LPT_LAST; id++) {
            const struct rdcu_comd_port *p = lpt_port(d, id);

            if (p->open && !p->closing && !p->printer_failed && (p->cq.txcount || p->cq.txim))
                mask |= COMD_LPT_TASK_BIT(id);
        }
    if (!mask)
        goto done;
    d->task_mask = mask;
    d->task_age = 0;
    d->task_posted = 1;
    if (d->task_wake == RDCU_CSV_WAKE_MAX)
        d->task_wake = 0;
    wake = ++d->task_wake;
    window = d->task_window;
    serial = d->task_serial;
    comd_leave(d, flags);
    if (!d->host.task_post(d->host.io.ctx, window, serial, wake, RDCU_CSV_STOP_NONE))
        (void)rdcu_comd_task_ack(d, window, serial, wake);
    return;

done:
    comd_leave(d, flags);
}

static void comd_timer_notify_port(struct rdcu_comd *d, struct rdcu_comd_port *p,
                                   unsigned id)
{
    unsigned flags, window, cause = 0;
    int posted;

    if (!p)
        return;
    flags = comd_enter(d);
    window = p->window;
    if (p->open && window && !p->task_busy &&
        !p->closing && !p->paused && !d->suspended &&
        !p->cq.posting && !(p->usb_opened && (d->usb.busy || (p->usb_held && !p->usb_ended)))) {
        if (p->usb_opened)
            rdcu_cq_tick(&p->cq, comd_now(d));
        cause = (unsigned)rdcu_cq_notify_begin(&p->cq);
    }
    comd_leave(d, flags);
    if (cause) {
        /* An IRQ can rearm a cause, but a task cannot replace the window. */
        posted = d->host.notify(d->host.io.ctx, id, window, cause);
        flags = comd_enter(d);
        rdcu_cq_notify_finish(&p->cq, posted);
        comd_leave(d, flags);
    }
}

/* USB COM ports only: an LPT port posts nothing, as on stock. */
static void comd_timer_notify(struct rdcu_comd *d)
{
    unsigned id;

    for (id = 0; id < COMD_USB_MAX_COM; id++)
        comd_timer_notify_port(d, usb_record(d, id), id);
}

int rdcu_comd_task_turn(struct rdcu_comd *d, unsigned window, unsigned long serial,
                       unsigned wake)
{
    unsigned flags = comd_enter(d), id, count, mask;
    int more = 0, cleaned = 0, retake_failed = 0;
    unsigned retaken = 0;
    unsigned long start;

    if (!comd_task_pending(d, window, serial, wake) || d->task_running) {
        comd_leave(d, flags);
        return 0;
    }
    d->task_posted = 0;
    mask = d->task_mask;
    if (!(flags & COMD_IF) || d->suspended || d->usb.busy) {
        comd_leave(d, flags);
        return 1;
    }
    d->task_running = 1;
    start = comd_now(d);
    id = d->task_cursor;
    for (count = 0; count < COMD_USB_MAX_COM; count++) {
        struct rdcu_comd_port *p = usb_record(d, id);

        if ((mask & (1u << id)) && comd_usb_runnable(p, comd_now(d))) {
            p->task_busy = 1;
            if (p->open && !p->usb_ended && !p->usb_held) {
                (void)usb_transfer(d, p, flags, 0, 0, 0);
                more |= d->task_more;
                comd_events(p);
            } else if (usb_reserve(d, flags)) {
                int retake = p->usb_ended == COMD_USB_RETAKE ||
                             p->usb_ended == COMD_USB_RETAKE_PENDING;
                int released = 0, result = 0;
                unsigned long deadline_start = retake && p->usb_retries ?
                                               p->usb_retry_start : start;

                if (p->usb_retries)
                    p->usb_retries--;
                comd_leave(d, flags);
                if (retake)
                    result = usb_retake(d, p, deadline_start);
                else if (p->usb_held && p->open && !p->usb_ended)
                    (void)usb_lease(d, p, RDCU_SERXFER_LEASE_RENEW);
                else
                    released = usb_release(d, p);
                if (released)
                    usb_drop_mapping(d, 1);
                (void)comd_enter(d);
                if (released && !p->open) {
                    usb_retire(d, p);
                    cleaned = 1;
                }
                if (!result)
                    usb_expire_retry(p, comd_now(d));
                if (result > 0)
                    retaken |= 1u << id;
                else if (result < 0)
                    retake_failed = 1;
                d->usb.busy = 0;
            }
            p->task_busy = 0;
        }
        if (++id == COMD_USB_MAX_COM)
            id = 0;
    }
    for (id = 0; retaken && id < COMD_USB_MAX_COM; id++)
        if (retaken & (1u << id)) {
            struct rdcu_comd_port *p = usb_record(d, id);

            if (retake_failed) {
                usb_end_port(p);
                usb_arm_retry(p, comd_now(d));
                d->usb.busy = 1;
                comd_leave(d, flags);
                if (usb_release(d, p))
                    usb_drop_mapping(d, 1);
                (void)comd_enter(d);
                d->usb.busy = 0;
            } else {
                p->usb_ended = p->usb_retries = p->cq.brk = 0;
                comd_events(p);
            }
        }
    if (++d->task_cursor == COMD_USB_MAX_COM)
        d->task_cursor = 0;
    if (mask >> COMD_USB_MAX_COM)
        start = comd_now(d);
    comd_leave(d, flags);
    if (mask >> COMD_USB_MAX_COM)
        more |= d->host.task_printer(d, mask >> COMD_USB_MAX_COM, start);
    flags = comd_enter(d);
    more |= d->task_printer_kick != 0;
    d->task_running = 0;
    comd_leave(d, flags);
    if (cleaned)
        comd_task_retire_idle(d);
    if (more)
        comd_task_wake(d);
    return 1;
}

void rdcu_comd_tick(struct rdcu_comd *d)
{
    unsigned flags;

    if (d->suspended)
        return;
    comd_uart.timer(d);
    if (comd_usb.timer)
        comd_usb.timer(d);
    if (comd_lpt.timer)
        comd_lpt.timer(d);
    if (d->task_window) {
        /* A vanished window or missing entry can drop the acknowledgement.
           Expire the latch without letting a late wake consume its successor. */
        flags = comd_enter(d);
        if (d->task_posted && ++d->task_age >= RDCU_CSV_WAKE_AGE)
            d->task_posted = 0;
        comd_leave(d, flags);
    }
    if (d->task_window || d->usb.segment)
        comd_task_wake(d);
    if (d->host.task_notify)
        comd_timer_notify(d);
}

int rdcu_comd_service(struct rdcu_comd *d, struct rdcu_ur RDCU_CQ_FAR *ur)
{
    unsigned id;

    for (id = 0; id < RDCU_COMD_UARTS; id++) {
        struct rdcu_comd_port *p = &d->uart[id];

        if (&p->ur == ur && p->open && p->hooked && !p->paused) {
            int serviced = rdcu_ur_isr(&p->ur, comd_now(d));

            comd_events(p);
            return serviced;
        }
    }
    return 0;
}
