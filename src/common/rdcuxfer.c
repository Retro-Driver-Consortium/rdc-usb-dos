/* rdcuxfer.c - generic USB device ownership and tickets (design record 0045).
   Written new in rdc-usb-dos. */
#include <stddef.h>
#include "rdcuapic.h"
#include "rdcuxfer.h"

#if !defined(RDCU_ON_CONTRACT) || RDCU_API_V09

enum open_state { FREE, OWNED, DRAINING, DETACHED };

#define DATA_PIPES 8
#define PIPE_COUNT (DATA_PIPES + 1)
#define PAGE_BYTES 4096UL
#define POOL_PAGES 64
#define QUEUE_DEPTH 8
#define BULK_LIMIT 4
#define PERIODIC_LIMIT 2

struct bench_run {
    /* All slots are reserved together. Only the head has a public ticket. */
    struct ticket *head;
    struct rdcu_usbbench_result result;
    unsigned long started, remaining;
};

struct pipe {
    void *core;
    const void *domain;
    unsigned long sg_max, stall_after;
    struct bench_run bench;
    unsigned short halt_status;
    unsigned char used, ep, limit, charged, queue_ok, halted, draining, active, kept, cancel_all;
};

struct owner {
    unsigned long id, generation, handle, deadline, lease_ms;
    enum open_state state;
    unsigned char gone;
    struct pipe pipes[PIPE_COUNT];
};

static const struct rdcu_xfer_ops *ops;
static struct owner owners[RDCU_XFER_OPENS];
static unsigned long last_handle;

enum ticket_kind { CONTROL, SINGLE, RESET, READQ, BENCH };

struct ticket {
    struct owner *owner;
    struct pipe *pipe;
    unsigned char *other_configurations;
    const void *domain;
    unsigned long number, deadline, length, actual;
    unsigned short status, forced;
    unsigned char first, pages, kind, in;
    unsigned char ready, active, submitted, consumed, kept, cancel_sent, cancel_requested;
    unsigned char setup[8];
};

static const struct rdcu_xfer_io *io;
static struct ticket tickets[RDCU_XFER_SLOTS];
static unsigned long last_ticket, pool_phys;
static unsigned char *pool;
static unsigned pool_pages;
static unsigned char used_pages[POOL_PAGES];
static void (*copy_yield)(void);
typedef char ticket_overhead[sizeof(struct ticket) <= 64 ? 1 : -1];

static void release(struct ticket *t);
static void detach(struct owner *o);
static int withdraw(struct owner *o);
static void advance(struct owner *o, unsigned long now);

#ifdef RDCU_XFER_MODEL
void rdcu_xfer_model_seed(unsigned long used)
{
    last_handle = used;
}
#endif

void rdcu_api_xfer_ops(const struct rdcu_xfer_ops *host)
{
    ops = host;
}

static void device(unsigned long id, struct rdcu_xfer_dev *info)
{
    info->present = 0;
    if (ops != NULL) ops->dev_info(id, info);
}

static int expired(const struct owner *o, unsigned long now)
{
    return (now - o->deadline) < RDCU_USB_HANDLE_BIT;
}

static void expire(struct owner *o, unsigned long now)
{
    if (o->state == OWNED && expired(o, now)) o->state = DRAINING;
}

static int retire(struct owner *o)
{
    if (io != NULL && !withdraw(o)) return 0;
    if (ops->withdraw_complete != NULL && !ops->withdraw_complete(o->id, o->generation))
        return 0;
    o->state = FREE;
    return 1;
}

static struct owner *owner_of(unsigned long id, unsigned long generation)
{
    unsigned i;
    for (i = 0; i < RDCU_XFER_OPENS; i++) {
        struct owner *o = &owners[i];
        if ((o->state == OWNED || o->state == DRAINING) &&
            o->id == id && o->generation == generation)
            return o;
    }
    return NULL;
}

unsigned short rdcu_xfer_ident(struct rdcu_apireq *r, void *buf)
{
    struct rdcu_xfer_dev info;
    struct rdcu_usbident *out = buf;
    struct owner *o;

    device(r->arg0, &info);
    if (!info.present) return RDCU_E_NODEV;
    if (r->buflen < RDCU_USBIDENT_BYTES) {
        r->retlen = RDCU_USBIDENT_BYTES;
        return RDCU_E_SMALL;
    }
    if (out == NULL) return RDCU_E_BADARG;
    o = owner_of(r->arg0, info.generation);
    out->generation = info.generation;
    out->max_transfer = info.max_transfer > RDCU_USB_DATA_MAX ? RDCU_USB_DATA_MAX : info.max_transfer;
    out->max_control = (unsigned short)(info.max_control > RDCU_USB_CONTROL_MAX ?
                                        RDCU_USB_CONTROL_MAX : info.max_control);
    out->flags = 0;
    if (info.eligible && info.generation && o == NULL) out->flags |= RDCU_USB_IDENT_ELIGIBLE;
    if (info.queue_ok) out->flags |= RDCU_USB_IDENT_QUEUEOK;
    if (o != NULL) out->flags |= RDCU_USB_IDENT_OWNED;
    out->vid = info.vid;
    out->pid = info.pid;
    r->retlen = RDCU_USBIDENT_BYTES;
    return RDCU_E_OK;
}

static unsigned short busy(struct rdcu_apireq *r, unsigned reason)
{
    r->retlen = reason;
    return RDCU_E_BUSY;
}

unsigned short rdcu_xfer_open(struct rdcu_apireq *r)
{
    struct rdcu_xfer_dev info;
    struct owner *o;
    unsigned long lease = r->arg2 >> RDCU_USB_OPEN_LEASE_SHIFT;
    unsigned long now;
    unsigned i;

    if ((r->arg2 & RDCU_USB_OPEN_FLAGS_MASK) ||
        (lease && (lease < RDCU_USB_LEASE_MIN || lease > RDCU_USB_LEASE_MAX))) return RDCU_E_BADARG;
    device(r->arg0, &info);
    if (!info.present || r->arg1 != info.generation) return RDCU_E_NODEV;
    if (!info.generation) return busy(r, 3);
    now = ops->now_ms();
    o = owner_of(r->arg0, info.generation);
    if (o != NULL) {
        expire(o, now);
        return busy(r, o->state == DRAINING ? 2 : 1);
    }
    if (!info.eligible) return RDCU_E_DENIED;
    for (i = 0; i < RDCU_XFER_OPENS && owners[i].state != FREE; i++) {}
    if (i == RDCU_XFER_OPENS || last_handle == RDCU_USB_HANDLE_BIT - 1UL) return busy(r, 3);
    o = &owners[i];
    o->id = r->arg0;
    o->generation = info.generation;
    o->handle = RDCU_USB_HANDLE_BIT | ++last_handle;
    o->lease_ms = (lease ? lease : RDCU_USB_LEASE_DEFAULT) * 1000UL;
    o->deadline = now + o->lease_ms;
    o->gone = 0;
    o->state = OWNED;
    r->retlen = o->handle;
    return RDCU_E_OK;
}

static struct owner *live_owner(unsigned long handle)
{
    unsigned i;
    for (i = 0; i < RDCU_XFER_OPENS; i++) {
        struct owner *o = &owners[i];
        struct rdcu_xfer_dev info;
        unsigned long now;
        if (o->state != OWNED || o->handle != handle) continue;
        now = ops->now_ms();
        expire(o, now);
        if (o->state != OWNED) return NULL;
        device(o->id, &info);
        if (!info.present || info.generation != o->generation) {
            detach(o);
            return NULL;
        }
        if (!info.eligible) {
            o->state = DRAINING;
            return NULL;
        }
        return o;
    }
    return NULL;
}

unsigned short rdcu_xfer_close(unsigned long handle)
{
    struct owner *o = live_owner(handle);
    unsigned i;

    if (o == NULL) {
        for (i = 0; i < RDCU_XFER_OPENS; i++) {
            o = &owners[i];
            if (o->state == DETACHED && o->handle == handle && !expired(o, ops->now_ms())) break;
        }
        if (i == RDCU_XFER_OPENS) return RDCU_E_NODEV;
    }
    o->state = DRAINING;
    return RDCU_E_OK;
}

#ifdef RDCU_XFER_MODEL
unsigned short rdcu_xfer_model_live(unsigned long handle)
{
    return live_owner(handle) != NULL ? RDCU_E_OK : RDCU_E_NODEV;
}
#endif

void rdcu_xfer_absent(unsigned long id)
{
    unsigned i;
    for (i = 0; i < RDCU_XFER_OPENS; i++)
        if ((owners[i].state == OWNED || owners[i].state == DRAINING) && owners[i].id == id)
            detach(&owners[i]);
}

void rdcu_xfer_reset_begin(unsigned long id)
{
    struct rdcu_xfer_dev info;
    struct owner *o;
    unsigned i;

    device(id, &info);
    if (!info.present) return;
    o = owner_of(id, info.generation);
    if (o == NULL) return;
    o->state = DRAINING;
    /* The reset closes any pipe the host does not reclaim in Restore. */
    for (i = 0; i < PIPE_COUNT; i++) o->pipes[i].core = NULL;
}

void rdcu_xfer_stop(void)
{
    unsigned i;
    for (i = 0; i < RDCU_XFER_OPENS; i++)
        if (owners[i].state == OWNED || owners[i].state == DETACHED) owners[i].state = DRAINING;
}

void rdcu_xfer_tick(void)
{
    unsigned i;
    unsigned long now;

    if (ops == NULL) return;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->owner == NULL && t->pages && !t->kept) release(t);
    }
    for (i = 0; i < RDCU_XFER_OPENS; i++) {
        struct owner *o = &owners[i];
        now = ops->now_ms();
        expire(o, now);
        if (o->state == DETACHED && expired(o, now)) o->state = DRAINING;
        if (o->state == DRAINING || o->state == DETACHED) (void)retire(o);
        else if (io != NULL && o->state == OWNED && live_owner(o->handle) != NULL) advance(o, now);
    }
}

int rdcu_xfer_refunction(unsigned long id)
{
    struct rdcu_xfer_dev info;
    struct owner *o;

    device(id, &info);
    if (!info.present) return 1;
    o = owner_of(id, info.generation);
    if (o == NULL) return 1;
    o->state = DRAINING;
    /* The upcall can withdraw an unused owner immediately. Jobs already
       admitted or pipes opened are left to the worker. */
    if (io != NULL) {
        unsigned i;
        for (i = 0; i < PIPE_COUNT; i++)
            if (o->pipes[i].used) return 0;
    }
    return retire(o);
}

void rdcu_xfer_pool(const struct rdcu_xfer_io *host, void *linear,
                    unsigned long physical, unsigned long size)
{
    io = host;
    pool = linear;
    pool_phys = physical;
    pool_pages = linear != NULL && size <= POOL_PAGES * PAGE_BYTES ?
                 (unsigned)(size / PAGE_BYTES) : 0;
}

static int reserve(struct ticket *t, unsigned long length)
{
    unsigned first, n;
    /* Charge room for both software and contract bookkeeping. A page
       aligned payload also gives legacy TD builders a packet-aligned start. */
    unsigned pages = (unsigned)((length + RDCU_XFER_OVERHEAD + PAGE_BYTES - 1) / PAGE_BYTES);

    for (first = 0; first + pages <= pool_pages; first++) {
        unsigned long dma = pool_phys + first * PAGE_BYTES;
        if (length > 0x10000UL - (dma & 0xFFFFUL)) continue;
        for (n = 0; n < pages && !used_pages[first + n]; n++) {}
        if (n != pages) {
            first += n;
            continue;
        }
        for (n = 0; n < pages; n++) used_pages[first + n] = 1;
        t->first = (unsigned char)first;
        t->pages = (unsigned char)pages;
        return 1;
    }
    return 0;
}

static void release(struct ticket *t)
{
    unsigned n;
    if (!t->consumed || t->active) return;
    if (t->kind == BENCH && t->pipe != NULL && t->pipe->active) return;
    t->owner = NULL;
    t->pipe = NULL;
    if (t->kept) return;
    for (n = 0; n < t->pages; n++) used_pages[t->first + n] = 0;
    t->pages = 0;
    t->submitted = 0;
}

static unsigned char *bounce(const struct ticket *t)
{
    return pool + t->first * PAGE_BYTES;
}

/* DOS leaves the configuration and each alternate at enumeration's
   selection. Validate descriptors before following them (USB 2.0 9.6). */
static const unsigned char *selection(const struct rdcu_xfer_config *c,
                                      unsigned desc, unsigned number)
{
    const unsigned char *p = c->data;
    unsigned long left = c->length;
    int active = 0;

    while (p != NULL && left >= 2 && p[0] >= 2 && p[0] <= left) {
        if (p[1] == 4) {
            active = p[0] >= 9 && p[3] == 0;
            if (active && desc == 4 && p[2] == number) return p;
        } else if (active && desc == 5 && p[1] == 5 && p[0] >= 7 && p[2] == number) {
            return p;
        }
        left -= p[0];
        p += p[0];
    }
    return NULL;
}

static int recipient(const struct rdcu_xfer_config *c, unsigned kind, unsigned index)
{
    switch (kind) {
    case 0: return 1;
    case 1: return selection(c, 4, index) != NULL;
    case 2: return (index & ~0x8Fu) == 0 &&
                   (!(index & 15) || selection(c, 5, index) != NULL);
    default: return 0;
    }
}

static unsigned short control(const struct rdcu_apireq *r, const struct rdcu_xfer_config *c)
{
    unsigned type = (unsigned)r->arg1 & 255;
    unsigned request = (unsigned)(r->arg1 >> 8) & 255;
    unsigned value = (unsigned)(r->arg1 >> 16);
    unsigned index = (unsigned)r->arg2 & 0xFFFFu;
    unsigned kind = type & 31, desc = value >> 8, ordinal = value & 255;
    int ok;

    if (type & 0x60)
        return recipient(c, kind, index & 255) ? RDCU_E_OK : RDCU_E_BADARG;

    switch (request) {
    case 0: /* GET_STATUS, USB 2.0 9.4.5 */
        ok = !value && r->buflen == 2 && index <= 255 &&
             (kind || !index) && recipient(c, kind, index);
        break;
    case 6: /* GET_DESCRIPTOR, USB 2.0 9.4.3 and 9.6 */
        ok = 0;
        if (kind) break;
        switch (desc) {
        case 1: ok = !ordinal && !index; break;
        case 2: ok = ordinal < c->configurations && !index; break;
        case 3: ok = ordinal ? index != 0 : index == 0; break;
        case 6: ok = c->qualifier && !ordinal && !index; break;
        case 7: ok = c->qualifier && ordinal < *c->other_configurations && !index; break;
        }
        break;
    case 8: /* GET_CONFIGURATION, USB 2.0 9.4.2 */
        ok = !kind && !value && !index && r->buflen == 1;
        break;
    case 10: /* GET_INTERFACE, USB 2.0 9.4.4 */
        ok = kind == 1 && !value && index <= 255 && r->buflen == 1 && recipient(c, kind, index);
        break;
    default:
        return RDCU_E_DENIED;
    }
    return (type & 128) && ok ? RDCU_E_OK : RDCU_E_BADARG;
}

static struct ticket *first_ticket(const struct pipe *p, int queued)
{
    struct ticket *first = NULL;
    unsigned i;

    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->pipe == p && t->number && !t->consumed && (!queued || (!t->active && !t->ready)) &&
            (first == NULL || t->number < first->number)) first = t;
    }
    return first;
}

static struct pipe *find_pipe(struct owner *o, unsigned ep)
{
    unsigned i;
    struct pipe *free_pipe = NULL;

    if (!ep) return &o->pipes[0];
    for (i = 1; i < PIPE_COUNT; i++) {
        struct pipe *p = &o->pipes[i];
        if (p->used && p->ep == ep) return p;
        if (!p->used && free_pipe == NULL) free_pipe = p;
    }
    return free_pipe;
}

static int pipe_room(const void *domain, unsigned limit)
{
    unsigned i, j, count = 0;
    for (i = 0; i < RDCU_XFER_OPENS; i++)
        for (j = 1; j < PIPE_COUNT; j++) {
            const struct pipe *p = &owners[i].pipes[j];
            if (p->charged && p->limit == limit && p->domain == domain) count++;
        }
    return count < limit;
}

void rdcu_xfer_copy_yield(void (*cooperate)(void))
{
    copy_yield = cooperate;
}

static void copy_bytes(void *dst, const void *src, unsigned long length)
{
    unsigned char *d = dst;
    const unsigned char *s = src;

    while (length > 512) {
        unsigned n = 512;
        while (n--) *d++ = *s++;
        length -= 512;
        if (copy_yield != NULL) copy_yield();
    }
    while (length--) *d++ = *s++;
}

static int read_room(const struct owner *o)
{
    unsigned i, count = 0;
    for (i = 0; i < RDCU_XFER_SLOTS; i++)
        if (tickets[i].owner == o && tickets[i].kind == READQ) count++;
    return count < QUEUE_DEPTH;
}

static unsigned short reserve_slots(struct ticket **slots, unsigned depth, unsigned long length)
{
    unsigned i, n = 0;
    unsigned short reason = 3;

    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->pages) continue;
        if (!reserve(t, length)) {
            reason = 4;
            break;
        }
        slots[n++] = t;
        if (n == depth) return 0;
    }
    while (n) {
        struct ticket *t = slots[--n];
        t->consumed = 1;
        release(t);
    }
    return reason;
}

static void zero_slots(struct ticket **slots, unsigned depth, unsigned long length)
{
    static const unsigned char zeros[512];
    unsigned i;

    for (i = 0; i < depth; i++) {
        unsigned long offset = 0;
        while (offset < length) {
            unsigned long n = length - offset;
            if (n > sizeof(zeros)) n = sizeof(zeros);
            copy_bytes(bounce(slots[i]) + offset, zeros, n);
            offset += n;
            if (copy_yield != NULL) copy_yield();
        }
    }
}

unsigned short rdcu_xfer_start(struct rdcu_apireq *r, const void *buf)
{
    struct owner *o = live_owner(r->arg0);
    struct rdcu_xfer_config config;
    struct rdcu_xfer_dev info;
    struct pipe *p;
    struct ticket *t, *first, *slots[QUEUE_DEPTH];
    struct rdcu_usbbench bench;
    const unsigned char *endpoint;
    unsigned short status;
    unsigned ep = 0, kind, attributes, i, limit = 0, depth = 1;
    unsigned long length = r->buflen, timeout, deadline;
    int in;

    if (o == NULL) return RDCU_E_NODEV;
    if (io == NULL) return RDCU_E_UNSUPPORTED;
    if (!io->config(o->id, o->generation, &config)) return RDCU_E_NODEV;
    device(o->id, &info);
    switch (r->fn) {
    case RDCU_FN_USB_CONTROL:
        status = control(r, &config);
        if (status != RDCU_E_OK) return status;
        if (r->buflen > info.max_control) return RDCU_E_BADARG;
        kind = CONTROL;
        in = (r->arg1 & 128) != 0;
        timeout = r->arg2 >> 16;
        break;
    default:
        ep = (unsigned)r->arg1;
        endpoint = selection(&config, 5, ep);
        if (endpoint == NULL) return RDCU_E_BADARG;
        attributes = endpoint[3] & 3;
        if (attributes == 0 || attributes == 1) return RDCU_E_UNSUPPORTED;
        in = (ep & 128) != 0;
        timeout = r->arg2;
        limit = attributes == 3 ? PERIODIC_LIMIT :
                (config.limited_bulk ? BULK_LIMIT : 0);
        if (r->fn == RDCU_FN_USB_BENCH) {
            if (attributes != 2 || buf == NULL) return RDCU_E_BADARG;
            bench = *(const struct rdcu_usbbench *)buf;
            length = bench.bytes_per_transfer;
            if (!length || length > RDCU_USB_DATA_MAX || !bench.count ||
                bench.count > 65535UL || !bench.depth || bench.depth > QUEUE_DEPTH ||
                bench.timeout_ms > RDCU_USB_TIMEOUT_MAX || bench.reserved)
                return RDCU_E_BADARG;
            /* The size and count ceilings also bound their product to u32. */
            depth = bench.depth;
            timeout = bench.timeout_ms ? bench.timeout_ms : 30000UL;
            kind = BENCH;
        } else if (r->fn == RDCU_FN_USB_READQ) {
            if (!in) return RDCU_E_BADARG;
            kind = READQ;
        } else {
            kind = r->fn == RDCU_FN_USB_RESETEP ? RESET : SINGLE;
        }
        if (length > info.max_transfer) return RDCU_E_BADARG;
        break;
    }
    if (kind == BENCH) {
        for (i = 0; i < PIPE_COUNT; i++) {
            const struct ticket *head = o->pipes[i].bench.head;
            if (head != NULL) return busy(r, head->consumed ? 2 : 3);
        }
    }
    if (kind != BENCH && !in && length && buf == NULL) return RDCU_E_BADARG;
    p = find_pipe(o, ep);
    if (p != NULL && (p->kept || (p->draining && p->active))) return busy(r, 2);
    if (p == NULL || last_ticket == 0xFFFFFFFFUL) return busy(r, 3);
    if (p->bench.head != NULL && p->bench.head->consumed) return busy(r, 2);
    first = first_ticket(p, 0);
    if (first != NULL && (kind != READQ || first->kind != READQ)) return busy(r, 3);
    if (p->halted && kind != RESET) return p->halt_status;
    if (kind == READQ && !read_room(o)) return busy(r, 3);
    if (!pool_pages) return busy(r, 4);
    if (limit && !p->charged && !pipe_room(config.domain, limit)) return busy(r, 6);
    status = reserve_slots(slots, depth, length);
    if (status) return busy(r, status);

    deadline = ops->now_ms() + (timeout ? timeout : 5000UL);
    for (i = 0; i < depth; i++) {
        t = slots[i];
        t->owner = o;
        t->pipe = p;
        t->other_configurations = NULL;
        t->domain = config.domain;
        t->number = 0;
        t->length = length;
        t->deadline = deadline;
        t->kind = (unsigned char)kind;
        t->in = (unsigned char)in;
        t->forced = 0;
        t->ready = t->active = t->consumed = t->kept = t->cancel_sent = t->cancel_requested = 0;
    }
    t = slots[0];
    t->number = ++last_ticket;
    if (kind == CONTROL) {
        for (i = 0; i < 4; i++) t->setup[i] = (unsigned char)(r->arg1 >> (i * 8));
        t->setup[4] = (unsigned char)r->arg2;
        t->setup[5] = (unsigned char)(r->arg2 >> 8);
        t->setup[6] = (unsigned char)r->buflen;
        t->setup[7] = (unsigned char)(r->buflen >> 8);
        if (t->setup[0] == 0x80 && t->setup[1] == 6 && t->setup[3] == 6)
            t->other_configurations = config.other_configurations;
    }
    if (kind == BENCH) {
        if (!in) zero_slots(slots, depth, length);
    } else if (!in && r->buflen) copy_bytes(bounce(t), buf, r->buflen);
    if (o->state != OWNED || o->handle != r->arg0) {
        for (i = 0; i < depth; i++) {
            slots[i]->consumed = 1;
            release(slots[i]);
        }
        return RDCU_E_NODEV;
    }
    p->used = 1;
    p->ep = (unsigned char)ep;
    p->domain = config.domain;
    p->limit = (unsigned char)limit;
    if (kind == BENCH) {
        static const struct bench_run empty;
        p->bench = empty;
        p->bench.head = t;
        p->bench.remaining = bench.count;
    }
    p->queue_ok = config.queue_ok;
    o->deadline = ops->now_ms() + o->lease_ms;
    r->retlen = t->number;
    return RDCU_E_OK;
}

static struct ticket *ticket_of(const struct owner *o, unsigned long number)
{
    unsigned i;
    for (i = 0; i < RDCU_XFER_SLOTS; i++)
        if (tickets[i].owner == o && tickets[i].number == number && !tickets[i].consumed)
            return &tickets[i];
    return NULL;
}

static int detached_result(const struct ticket *t)
{
    return t->in && t->kind != BENCH && t->ready && t->status == RDCU_E_OK;
}

static void retire_bench(struct pipe *p)
{
    unsigned i;

    if (p->active) return;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->pipe != p || t->kind != BENCH) continue;
        t->consumed = 1;
        release(t);
    }
    p->bench.head = NULL;
}

unsigned short rdcu_xfer_poll(struct rdcu_apireq *r, void *buf, int bounded)
{
    struct owner *o = live_owner(r->arg0);
    struct ticket *t, *first;
    unsigned short status;
    unsigned i;

    if (o == NULL) {
        if (!r->arg1) return RDCU_E_NODEV;
        for (i = 0; i < RDCU_XFER_OPENS; i++) {
            o = &owners[i];
            if (o->state == DETACHED && o->handle == r->arg0 && !expired(o, ops->now_ms())) break;
        }
        if (i == RDCU_XFER_OPENS) return RDCU_E_NODEV;
    }
    if (!r->arg1) {
        o->deadline = ops->now_ms() + o->lease_ms;
        return RDCU_E_OK;
    }
    t = ticket_of(o, r->arg1);
    if (t == NULL) return o->state == DETACHED ? RDCU_E_NODEV : RDCU_E_BADARG;
    first = first_ticket(t->pipe, 0);
    if (first != t) {
        r->retlen = first->number;
        return RDCU_E_BADARG;
    }
    if (o->state == OWNED) o->deadline = ops->now_ms() + o->lease_ms;
    if (!t->ready) return RDCU_E_PENDING;
    if (t->kind == BENCH) {
        r->retlen = RDCU_USBBENCH_RESULT_BYTES;
        if (r->buflen < RDCU_USBBENCH_RESULT_BYTES) return RDCU_E_SMALL;
        if (buf == NULL) {
            r->retlen = 0;
            return RDCU_E_BADARG;
        }
        *(struct rdcu_usbbench_result *)buf = t->pipe->bench.result;
        t->consumed = 1;
        retire_bench(t->pipe);
        return RDCU_E_OK;
    }
    status = t->status;
    if (status == RDCU_E_OK && t->in) {
        if (r->buflen < t->actual) {
            r->retlen = t->actual;
            return RDCU_E_SMALL;
        }
        if (t->actual > 512 && (bounded || !(r->arg2 & RDCU_USB_POLL_LARGE))) return busy(r, 5);
        if (t->actual && buf == NULL) return RDCU_E_BADARG;
        if (t->actual) copy_bytes(buf, bounce(t), t->actual);
    }
    if (status == RDCU_E_OK || status == RDCU_E_BUSY) r->retlen = t->actual;
    t->consumed = 1;
    release(t);
    if (o->state == DETACHED) {
        for (i = 0; i < RDCU_XFER_SLOTS; i++)
            if (tickets[i].owner == o && !tickets[i].consumed) return status;
        o->state = DRAINING;
        if (ops->withdraw_complete == NULL) {
            /* The gone pipes belong to the core. Leave only their DMA
               charges and transfer slots pinned until the late notices. */
            for (i = 0; i < RDCU_XFER_SLOTS; i++) {
                struct ticket *left = &tickets[i];
                if (left->owner != o) continue;
                release(left);
                if (left->active) left->pipe->active--;
                left->owner = NULL;
                left->pipe = NULL;
            }
            (void)withdraw(o);
            o->state = FREE;
        }
    }
    return status;
}

unsigned short rdcu_xfer_cancel(struct rdcu_apireq *r)
{
    struct owner *o = live_owner(r->arg0);
    struct ticket *t;
    if (o == NULL) return RDCU_E_NODEV;
    t = ticket_of(o, r->arg1);
    if (t == NULL) return RDCU_E_BADARG;
    if (!t->ready) t->cancel_requested = 1;
    o->deadline = ops->now_ms() + o->lease_ms;
    return RDCU_E_OK;
}

static void publish(struct ticket *t, unsigned short status, unsigned long actual)
{
    if (t->ready || t->consumed) return;
    t->status = status;
    t->actual = status == RDCU_E_OK || status == RDCU_E_BUSY ? actual : 0;
    t->ready = 1;
}

static void bench_finish(struct bench_run *b, unsigned short status, unsigned long now)
{
    if (b->head->ready || b->head->consumed) return;
    b->result.status = status;
    if (b->result.peak_active) b->result.elapsed_ms = now - b->started;
    b->head->ready = 1;
}

static void bench_complete(struct pipe *p, unsigned short status, unsigned long actual)
{
    struct bench_run *b = &p->bench;

    if (b->head->ready || b->head->consumed) return;
    if (status == RDCU_E_OK) {
        b->result.bytes_moved += actual;
        b->result.completed++;
        if (b->remaining || p->active) return;
    }
    bench_finish(b, status, ops->now_ms());
}

static void halt_pipe(const struct ticket *stalled, unsigned short status)
{
    struct pipe *p = stalled->pipe;
    unsigned i;

    if (!p->halted || stalled->number < p->stall_after) {
        p->stall_after = stalled->number;
        p->halt_status = status;
    }
    p->halted = 1;
    /* Another notice can arrive before the worker asks the core to cancel. */
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->pipe != p || t->kind != READQ || t->number <= stalled->number ||
            t->ready || t->forced || t->consumed)
            continue;
        if (t->active) t->forced = RDCU_E_XFERCANCEL;
        else publish(t, RDCU_E_XFERCANCEL, 0);
    }
}

static void keep(struct ticket *t)
{
    struct pipe *p = t->pipe;
    unsigned i;

    t->kept = 1;
    if (p != NULL && !p->kept) {
        p->kept = 1;
        /* Unsubmitted reads cannot get a completion from the core. */
        for (i = 0; i < RDCU_XFER_SLOTS; i++) {
            struct ticket *waiting = &tickets[i];
            if (waiting->pipe == p && waiting->kind == READQ && !waiting->submitted)
                publish(waiting, RDCU_E_IO, 0);
        }
    }
    if (t->ready && !t->consumed) {
        t->status = RDCU_E_IO;
        t->actual = 0;
        if (t->owner->state == DETACHED) t->consumed = 1;
    }
}

void rdcu_xfer_keep_domain(const void *domain)
{
    unsigned i;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        /* Stop can deliver the terminal callback before reporting an
           unproven halt. Keep submitted charges that still exist. */
        if (t->pages && t->domain == domain && t->submitted) keep(t);
    }
}

void rdcu_xfer_complete(unsigned slot, unsigned short status, unsigned long actual, int kept)
{
    struct ticket *t = &tickets[slot];
    struct pipe *p;
    int queue_error;

    if (!t->active) return;
    p = t->pipe;
    t->active = 0;
    if (kept) keep(t);
    if (p == NULL) return;               /* a slot that outlived its owner */
    p->active--;
    /* A core I/O error can leave the queued successors stopped. */
    queue_error = t->kind == READQ && p->queue_ok && !t->kept && status == RDCU_E_IO;
    if (t->kept || actual > t->length) status = RDCU_E_IO;
    if (t->kind == BENCH) {
        bench_complete(p, status, actual);
        if (status == RDCU_E_USBSTALL) halt_pipe(t, status);
        return;
    }
    /* USB 2.0 9.6.2: cache bNumConfigurations of a successful, complete
       DEVICE_QUALIFIER read for this presentation. */
    if (status == RDCU_E_OK && !t->forced && t->owner->state == OWNED &&
        t->other_configurations != NULL && actual >= 10) {
        const unsigned char *d = bounce(t);
        *t->other_configurations = d[0] == 10 && d[1] == 6 ? d[8] : 0;
    }
    publish(t, t->forced && !t->kept ? t->forced : status, actual);
    if (p->ep && (status == RDCU_E_USBSTALL || queue_error)) halt_pipe(t, status);
    /* The worker frees consumed storage only after the callback returns. */
}

static void stop_pipe(struct pipe *p)
{
    unsigned i;
    if (!p->active || p->cancel_all || p->core == NULL) return;
    p->draining = p->cancel_all = 1;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->pipe != p || t->kind == BENCH || !t->active || t->ready) continue;
        t->cancel_sent = 1;
        if (!t->forced) t->forced = RDCU_E_XFERCANCEL;
    }
    io->cancel_pipe(p->core);
}

static void drain_halted_pipe(struct pipe *p)
{
    unsigned i;
    /* Pipe-wide cancellation would also cancel an older accepted read
       whose completion has yet to arrive. Wait for that read's notice. */
    for (i = 0; i < RDCU_XFER_SLOTS; i++)
        if (tickets[i].pipe == p && tickets[i].active &&
            tickets[i].number < p->stall_after) return;
    stop_pipe(p);
}

static void detach(struct owner *o)
{
    unsigned i;
    int preserve = o->state == OWNED && !expired(o, ops->now_ms());

    if (o->gone) return;
    o->gone = 1;
    if (o->state == OWNED) o->state = DETACHED;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->owner != o) continue;
        t->other_configurations = NULL;
        if (!(preserve && detached_result(t))) t->consumed = 1;
    }
    for (i = 0; i < PIPE_COUNT; i++) o->pipes[i].core = NULL;
}

static int withdraw(struct owner *o)
{
    unsigned i;
    int pending = 0;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->owner != o) continue;
        if (o->state == DRAINING) t->consumed = 1;
        if (o->gone && t->active && t->kept) {
            /* The core still owns the slot and DMA charge. A late notice
               must not touch pipe counters in a reused owner. */
            t->pipe->active--;
            t->pipe = NULL;
            t->owner = NULL;
        }
        release(t);
        if (t->owner != NULL) pending = 1;
    }
    for (i = 0; i < PIPE_COUNT; i++) {
        struct pipe *p = &o->pipes[i];
        if (!p->used) continue;
        if (p->active) {
            if (!o->gone) stop_pipe(p);
            pending = 1;
            continue;
        }
        if (p->core != NULL && p->ep && !io->close(p->core, p->domain)) {
            pending = 1;
            continue;
        }
        p->core = NULL;
        p->used = p->halted = p->draining = p->limit = p->charged = p->kept = p->cancel_all = 0;
        p->halt_status = 0;
        p->bench.head = NULL;
    }
    return !pending;
}

static void cancel_ticket(struct ticket *t, unsigned short status)
{
    if (!t->active) {
        publish(t, status, 0);
        return;
    }
    if (!t->cancel_sent) {
        t->cancel_sent = 1;
        t->forced = status;
        if (!io->cancel_one(t->pipe->core, (unsigned)(t - tickets))) stop_pipe(t->pipe);
    }
    if (status == RDCU_E_XFERTIMEOUT) {
        t->pipe->draining = 1;
        publish(t, t->forced, 0);
    }
}

static int ready_to_issue(struct ticket *t, unsigned long now)
{
    struct owner *o = t->owner;

    expire(o, now);
    if (o->state != OWNED) return 0;
    if ((now - t->deadline) < RDCU_USB_HANDLE_BIT)
        publish(t, RDCU_E_XFERTIMEOUT, 0);
    else if (t->cancel_requested)
        publish(t, RDCU_E_XFERCANCEL, 0);
    return !t->ready;
}

static void submit_error(struct ticket *t, unsigned short status)
{
    if (t->kind == BENCH) bench_complete(t->pipe, status == RDCU_XFER_NOBW ? RDCU_E_BUSY : status, 0);
    else if (status == RDCU_XFER_NOBW) publish(t, RDCU_E_BUSY, 6);
    else publish(t, status, 0);
}

static int bench_ready(struct pipe *p, unsigned long now)
{
    struct ticket *head = p->bench.head;
    struct owner *o = head->owner;

    expire(o, now);
    if (o->state != OWNED || head->ready || head->consumed) return 0;
    if ((now - head->deadline) < RDCU_USB_HANDLE_BIT)
        bench_finish(&p->bench, RDCU_E_XFERTIMEOUT, head->deadline);
    else if (head->cancel_requested)
        bench_finish(&p->bench, RDCU_E_XFERCANCEL, now);
    return !head->ready;
}

static void submit_ticket(struct ticket *t, unsigned long now)
{
    struct owner *o = t->owner;
    struct pipe *p = t->pipe;
    struct rdcu_xfer_config config;
    const unsigned char *endpoint = NULL;
    void *opened = NULL;
    unsigned short status;

    if (t->kind != BENCH && !ready_to_issue(t, now)) return;
    if (p->core == NULL) {
        if (p->limit && !p->charged && !pipe_room(p->domain, p->limit)) {
            if (t->kind == BENCH) bench_complete(p, RDCU_E_BUSY, 0);
            else publish(t, RDCU_E_BUSY, 6);
            return;
        }
        if (!io->config(o->id, o->generation, &config)) {
            submit_error(t, RDCU_E_NODEV);
            return;
        }
        if (p->ep) {
            endpoint = selection(&config, 5, p->ep);
            if (endpoint == NULL) {
                submit_error(t, RDCU_E_BADARG);
                return;
            }
        }
        status = io->open(o->id, o->generation, endpoint, &opened);
        if (status == RDCU_E_OK && !o->gone) {
            p->core = opened;
            p->sg_max = config.sg_max;
            p->charged = p->limit != 0;
        }
        if (t->kind == BENCH) {
            if (!bench_ready(p, ops->now_ms())) return;
        } else if (!ready_to_issue(t, ops->now_ms())) return;
        if (status == RDCU_E_BUSY) return;
        if (status != RDCU_E_OK) {
            submit_error(t, status);
            return;
        }
    }
    if (t->kind == RESET) {
        status = io->reset(p->core, p->domain);
        if (status == RDCU_E_OK) p->halted = p->halt_status = 0;
        if (!ready_to_issue(t, ops->now_ms()) || status == RDCU_E_BUSY) return;
        publish(t, status, 0);
        return;
    }
    status = io->submit(p->core, (unsigned)(t - tickets), p->domain,
                        t->length ? bounce(t) : NULL,
                        pool_phys + t->first * PAGE_BYTES, t->length, p->sg_max, t->in,
                        t->kind == CONTROL ? t->setup : NULL);
    if (status == RDCU_E_OK) {
        t->active = t->submitted = 1;
        p->active++;
        if (t->kind == BENCH) {
            struct bench_run *b = &p->bench;
            if (!b->result.peak_active) b->started = ops->now_ms();
            if (b->result.peak_active < p->active) b->result.peak_active = p->active;
            b->remaining--;
        }
    } else if (status != RDCU_E_BUSY) {
        submit_error(t, status);
        if (status == RDCU_E_USBSTALL && p->ep) halt_pipe(t, status);
    }
}

static void advance_bench(struct pipe *p, unsigned long now)
{
    unsigned i;

    if (bench_ready(p, now)) {
        for (i = 0; i < RDCU_XFER_SLOTS && p->bench.remaining; i++) {
            struct ticket *t = &tickets[i];
            if (t->pipe != p || t->active) continue;
            if ((p->active && !p->queue_ok) || !bench_ready(p, now)) break;
            submit_ticket(t, now);
            if (!t->active) break;
            now = ops->now_ms();
        }
    }
    if (p->bench.head->ready && p->active) stop_pipe(p);
    if (p->bench.head->consumed) retire_bench(p);
}

static void advance(struct owner *o, unsigned long now)
{
    unsigned i;

    /* Published completions win over deadlines, including at equality. */
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        struct ticket *t = &tickets[i];
        if (t->owner != o || t->kind == BENCH) continue;
        if (!t->ready && !t->consumed && !(t->kind == READQ && t->pipe->halted && t->number > t->pipe->stall_after)) {
            if ((now - t->deadline) < RDCU_USB_HANDLE_BIT) cancel_ticket(t, RDCU_E_XFERTIMEOUT);
            else if (t->cancel_requested) cancel_ticket(t, RDCU_E_XFERCANCEL);
        }
        release(t);
    }
    for (i = 0; i < PIPE_COUNT && o->state == OWNED; i++) {
        struct pipe *p = &o->pipes[i];
        struct ticket *t;

        if (!p->used) continue;
        if (!p->active) p->draining = p->cancel_all = 0;
        if (p->bench.head != NULL) {
            advance_bench(p, now);
            now = ops->now_ms();
            continue;
        }
        if (!p->core && !p->active && first_ticket(p, 0) == NULL) p->used = 0;
        t = first_ticket(p, 1);
        if (p->halted && (t == NULL || t->kind != RESET)) {
            drain_halted_pipe(p);
            continue;
        }
        while (t != NULL && !p->draining && !p->kept && (!p->active || p->queue_ok)) {
            submit_ticket(t, now);
            now = ops->now_ms();
            if (o->state != OWNED || (!t->active && !t->ready) || p->halted || t->kind == RESET) break;
            t = first_ticket(p, 1);
        }
    }
}
#endif
