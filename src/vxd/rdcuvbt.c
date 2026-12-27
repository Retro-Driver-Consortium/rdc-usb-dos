/* rdcuvbt.c - the bridge for a client VxD (design record 0054, sections 5 to 7):
   the Bluetooth controllers it holds, the client's requests carried by buffers
   of the DMA pool, and its keyboard and mouse reports. What the services mean is
   USBWIN 1.3's (src/inc/wdmbr.h, src/core/usbwdm.c); written here.

   Everything but rdbt_completed and rdbt_tick runs in VMM's single thread of
   events and on the work stack. A call that waits lets completions, ticks and
   other calls in, so nothing is assumed to have stayed across a wait.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcuvbt.h"

#define SLOTS (RDBT_IN_BUFS + RDBT_OUT_BUFS + 1)
#define BIG (SLOTS - 1)
#define RING (RDBT_DEVS * SLOTS)

enum { S_FREE, S_WAIT, S_FLIGHT, S_DONE, S_KEPT };

struct slot {
    struct rdbt_xf x;                   /* first: rdbt_completed finds the slot */
    struct rdbt_req *r;                 /* none: a posted or waited-for transfer, or dropped */
    unsigned char state, sync, dev, revoked;
    int pipe;                           /* index, -1 the default control pipe */
    unsigned long seq;
    int cancelled;
    unsigned long began, limit;         /* a waited-for one: not submitted after */
};

struct pipe {
    void *h;
    unsigned char used, ep, type, ifnum;    /* used 2: closed in vain, never used again */
};

struct dev {
    void *handle;                       /* the core's; 0 once it left */
    unsigned char gen, held, claimed, closing;
    struct rdbt_info info;              /* info.config is config below */
    unsigned char config[RDBT_CONFIG];
    unsigned short vid, pid;
    unsigned char nif, ifnum[RDBT_IFS], cls[RDBT_IFS], sub[RDBT_IFS], proto[RDBT_IFS];
    struct pipe pipe[RDBT_PIPES];
    unsigned char *bufs;
    unsigned long bufs_phys;
    struct slot slot[SLOTS];
};

struct hid {
    unsigned char kind;                 /* 0 free, 1 keyboard, 2 mouse */
    unsigned char leaving;
    unsigned char prev[8];
    unsigned char repeat;               /* usage repeating, 0 none */
    unsigned long repeat_at;
    unsigned char over_len, over[8];    /* the newest report a full ring had no room for */
};

struct report {
    unsigned char id, len, data[8];
};

#define stopped() (rdbt_host.stopping())
#define ops_ms() (rdbt_host.ms())
#define ops_may_wait() (rdbt_host.may_wait())
#define ops_lock() (rdbt_host.lock())
#define ops_unlock(t) (rdbt_host.unlock(t))
/* a keyboard's keys under its own number, so that each holds its own */
#define key_of(h, usage, up) rdbt_host.key((unsigned)((h) - hids), usage, up)

static struct rdbt_client client;
static int attached, changed;
static struct dev devs[RDBT_DEVS];
static struct rdbt_req *pend, *pend_tail;
static struct slot *ring[RING];
static unsigned ring_head, ring_count;
static unsigned long seq;
static struct hid hids[RDBT_HIDS];
static struct report reports[RDBT_REPORTS];
static unsigned report_head, report_count;
/* The request whose pipe operation is under way: a release gives it back and
   marks it dropped, so that it is not touched after the operation's wait. */
static struct rdbt_req *working;
static int dropped;
static unsigned long registration;      /* counts the client's attaches and detaches */
/* its selection, the client's copy left alone: the first RDBT_SEL_IFS of it */
static struct {
    unsigned char cfgval, nif, rsv[2];
    struct rdbt_if ifc[RDBT_SEL_IFS];
} staged;

static void copy(void *to, const void *from, unsigned long n)
{
    unsigned char *t = to;
    const unsigned char *f = from;

    while (n--)
        *t++ = *f++;
}

static void clear(void *p, unsigned long n)
{
    unsigned char *t = p;

    while (n--)
        *t++ = 0;
}

void rdbt_reset(void)
{
    clear(&client, sizeof(client));
    clear(devs, sizeof(devs));
    clear(hids, sizeof(hids));
    attached = changed = 0;
    pend = pend_tail = 0;
    ring_head = ring_count = 0;
    report_head = report_count = 0;
    seq = 0;
    working = 0;
    dropped = 0;
}

/* ---- which interface (the classes and ids of Linux's btusb_table, as USBWIN
   1.3's src/core/btusbid.h lists them) -------------------------------------- */

static const unsigned short vendor_if[] = {
    0x05AC, 0x105B, 0x0BB4, 0x0489, 0x04CA, 0x0A5C, 0x0B05, 0x050D, 0x13D3, 0x413C, 0x0930
};

static const unsigned short by_id[][2] = {
    { 0x0E8D, 0x763F }, { 0x0A5C, 0x21E1 }, { 0x05AC, 0x8213 }, { 0x05AC, 0x8215 },
    { 0x05AC, 0x8218 }, { 0x05AC, 0x821B }, { 0x05AC, 0x821F }, { 0x05AC, 0x821A },
    { 0x05AC, 0x8281 }, { 0x057C, 0x3800 }, { 0x04BF, 0x030A }, { 0x044E, 0x3001 },
    { 0x044E, 0x3002 }, { 0x0BDB, 0x1002 }, { 0x0C10, 0x0000 }, { 0x19FF, 0x0239 }
};

int rdbt_hci_if(unsigned short vid, unsigned short pid, const unsigned char *d)
{
    unsigned i;

    if (d[3])                           /* alternate setting 0 */
        return 0;
    if (d[5] == 0xE0 && d[6] == 1 && d[7] == 1)
        return 1;
    if (d[5] == 0xFF && d[6] == 1 && d[7] == 1)
        for (i = 0; i < sizeof(vendor_if) / sizeof(vendor_if[0]); ++i)
            if (vendor_if[i] == vid)
                return vid != 0x05AC || d[2] == 0 || d[2] == 2;
    if (d[2] == 0)
        for (i = 0; i < sizeof(by_id) / sizeof(by_id[0]); ++i)
            if (by_id[i][0] == vid && by_id[i][1] == pid)
                return 1;
    return 0;
}

/* The next interface descriptor at alternate 0 after at, or the first. */
static const unsigned char *next_if(const struct rdbt_info *info, const unsigned char *at)
{
    const unsigned char *p = info->config, *end = p + info->config_len;

    if (at)
        p = at + at[0];
    while (p + 2 <= end && p[0] >= 2 && p + p[0] <= end) {
        if (p[1] == 4 && p[0] >= 9 && p[3] == 0)
            return p;
        p += p[0];
    }
    return 0;
}

/* ---- the devices ------------------------------------------------------- */

int rdbt_offer(void *handle)
{
    struct rdbt_info info;
    const unsigned char *i;
    struct dev *d;
    unsigned short vid, pid;
    unsigned n;
    int hci = 0;
    unsigned char gen, *bufs;
    unsigned long bufs_phys;

    if (stopped() || !attached)
        return 0;
    for (n = 0; n < RDBT_DEVS; ++n)
        if (devs[n].held && devs[n].handle == handle)
            return 1;
    clear(&info, sizeof(info));
    if (!rdbt_host.info(handle, &info) || !info.config ||
        info.config_len > RDBT_CONFIG)
        return 0;
    vid = (unsigned short)(info.device[8] | (info.device[9] << 8));
    pid = (unsigned short)(info.device[10] | (info.device[11] << 8));
    for (i = next_if(&info, 0); i; i = next_if(&info, i))
        hci |= rdbt_hci_if(vid, pid, i);
#ifdef RDCU_BT_TEST_ANY
    hci = 1;            /* the test build: any device stands for a controller */
#endif
    if (!hci)
        return 0;
    for (n = 0; n < RDBT_DEVS; ++n)
        if (!devs[n].held && !devs[n].claimed && !devs[n].closing)
            break;
    if (n == RDBT_DEVS)
        return 0;
    d = &devs[n];
    gen = d->gen;
    bufs = d->bufs;             /* the entry's own for good */
    bufs_phys = d->bufs_phys;
    clear(d, sizeof(*d));
    d->bufs = bufs;
    d->bufs_phys = bufs_phys;
    d->gen = (unsigned char)(gen + 1 ? gen + 1 : 1);
    if (!d->gen)
        d->gen = 1;
    d->handle = handle;
    d->held = 1;
    d->info = info;
    copy(d->config, info.config, d->info.config_len);
    d->info.config = d->config;
    info = d->info;
    d->vid = vid;
    d->pid = pid;
    for (i = next_if(&info, 0); i && d->nif < RDBT_IFS; i = next_if(&info, i)) {
        d->ifnum[d->nif] = i[2];
        d->cls[d->nif] = i[5];
        d->sub[d->nif] = i[6];
        d->proto[d->nif] = i[7];
        ++d->nif;
    }
    changed = 1;
    rdbt_host.wake();
    return 1;
}

/* The claimed device a function handle names; with `live` only one still there. */
static struct dev *of_func(unsigned long h, int live)
{
    struct dev *d;
    unsigned n = (unsigned)(h >> 4) & 15, i = (unsigned)h & 15;

    if (stopped() || n >= RDBT_DEVS)
        return 0;
    d = &devs[n];
    if (!d->claimed || d->gen != (unsigned char)(h >> 8) || i >= d->nif ||
        (live && !d->handle))
        return 0;
    return d;
}

static unsigned long func_of(const struct dev *d, unsigned i)
{
    return ((unsigned long)d->gen << 8) | ((unsigned long)(d - devs) << 4) | i;
}

static struct pipe *of_pipe(struct dev *d, unsigned long h)
{
    unsigned n = (unsigned)h & 0xFF;

    if (!n || n > RDBT_PIPES || (unsigned char)(h >> 8) != d->gen || d->pipe[n - 1].used != 1)
        return 0;
    return &d->pipe[n - 1];
}

/* ---- the slots --------------------------------------------------------- */

static struct slot *take(struct dev *d, int in, unsigned long len)
{
    unsigned first = in ? 0 : RDBT_IN_BUFS, last = in ? RDBT_IN_BUFS : BIG, i;
    struct slot *s = 0;

    if (len > RDBT_BIG)
        return 0;
    if (len <= RDBT_BUF)
        for (i = first; i < last; ++i)
            if (d->slot[i].state == S_FREE) {
                s = &d->slot[i];
                break;
            }
    if (!s && len > RDBT_BUF && d->slot[BIG].state == S_FREE)
        s = &d->slot[BIG];
    if (!s)
        return 0;
    i = (unsigned)(s - d->slot);
    clear(s, sizeof(*s));
    s->dev = (unsigned char)(d - devs);
    s->x.buf = d->bufs + i * RDBT_BUF;
    s->x.phys = d->bufs_phys + i * RDBT_BUF;
    s->x.len = len;
    s->x.in = in;
    s->state = S_WAIT;
    s->seq = ++seq;
    return s;
}

static void *slot_pipe(const struct slot *s)
{
    return s->pipe < 0 ? 0 : devs[s->dev].pipe[s->pipe].h;
}

static void ring_add(struct slot *s)
{
    unsigned long t = ops_lock();

    if (ring_count < RING)
        ring[(ring_head + ring_count++) % RING] = s;
    ops_unlock(t);
}

/* A slot ended without the core. */
static void end_here(struct slot *s, int status)
{
    s->x.status = status;
    s->x.actual = 0;
    s->state = S_DONE;
    s->x.done = 1;
    if (!s->sync)
        ring_add(s);
}

/* 1: the core has it, or it has ended. 0: no room, try again. */
static int start(struct slot *s)
{
    struct dev *d = &devs[s->dev];
    int r;

    if (!d->handle) {
        end_here(s, RDBT_GONE);
        return 1;
    }
    if (stopped())
        return 0;                       /* nothing is submitted from the stop on */
    if (s->sync && ops_ms() - s->began >= s->limit)
        return 0;                       /* its waiter gives it up */
    s->state = S_FLIGHT;
    r = rdbt_host.submit(d->handle, slot_pipe(s), &s->x);
    if (r == RDBT_PENDING)
        return 1;
    if (r == RDBT_TIMEOUT) {
        s->state = S_WAIT;
        return 0;
    }
    end_here(s, r == RDBT_OK ? RDBT_ERROR : r);
    return 1;
}

/* The oldest slot of the pipe still waiting for room. */
static struct slot *waiting(struct dev *d, int pipe)
{
    struct slot *s = 0;
    unsigned i;

    for (i = 0; i < SLOTS; ++i)
        if (d->slot[i].state == S_WAIT && d->slot[i].pipe == pipe &&
            (!s || d->slot[i].seq < s->seq))
            s = &d->slot[i];
    return s;
}

/* Starts what waits on the pipe, in order. 1: none is left waiting. */
static int flush(struct dev *d, int pipe)
{
    struct slot *s;

    while ((s = waiting(d, pipe)) != 0)
        if (!start(s))
            return 0;
    return 1;
}

void rdbt_completed(struct rdbt_xf *x, int status, unsigned long actual)
{
    struct slot *s = (struct slot *)x;

    if (s->state != S_FLIGHT)
        return;
    x->status = status;
    x->actual = actual > x->len ? x->len : actual;
    s->state = S_DONE;
    x->done = 1;
    if (!s->sync) {
        ring_add(s);
        rdbt_host.wake();
    }
}

static void cancel_slot(struct slot *s)
{
    if (s->state == S_WAIT)
        end_here(s, RDBT_CANCEL);
    else if (s->state == S_FLIGHT && !s->cancelled && devs[s->dev].handle) {
        s->cancelled = 1;
        rdbt_host.cancel(devs[s->dev].handle, slot_pipe(s), &s->x);
    }
}

/* ---- the requests ------------------------------------------------------ */

static void finish(struct rdbt_req *r, int status)
{
    r->status = status;
    if (attached && !stopped() && client.done)
        client.done(client.ctx, r);
}

static void unlink_pend(struct rdbt_req *r)
{
    struct rdbt_req *p, *before = 0;

    for (p = pend; p; before = p, p = p->next)
        if (p == r) {
            if (before)
                before->next = p->next;
            else
                pend = p->next;
            if (pend_tail == p)
                pend_tail = before;
            p->next = 0;
            return;
        }
}

/* RDBT_OK, or why the core may still have the pipe: it then stays unused. */
static int close_pipe(struct pipe *p)
{
    void *h = p->h;

    if (p->used != 1)
        return p->used ? RDBT_ERROR : RDBT_OK;
    p->used = 2;                        /* before the wait: no new transfer */
    if (rdbt_host.pipe_close(h) != RDBT_OK)
        return RDBT_ERROR;
    p->used = 0;
    return RDBT_OK;
}

static int close_interface(struct dev *d, int ifnum)
{
    unsigned i, j;
    int result = RDBT_OK;

    for (i = 0; i < RDBT_PIPES; ++i)
        if (d->pipe[i].used && (ifnum < 0 || d->pipe[i].ifnum == ifnum)) {
            for (j = 0; j < SLOTS; ++j)
                if (d->slot[j].pipe == (int)i && d->slot[j].state == S_WAIT)
                    end_here(&d->slot[j], RDBT_CANCEL);
            if (close_pipe(&d->pipe[i]) != RDBT_OK)
                result = RDBT_ERROR;
        }
    return result;
}

/* 1: the claim an operation started under still stands. */
static int still(const struct dev *d, unsigned char gen)
{
    return !stopped() && d->claimed && d->handle && d->gen == gen;
}

/* The pipes of one interface at alternate 0, into the client's record. Each
   close and open may wait, and the claim may end meanwhile. */
static int open_interface(struct dev *d, struct rdbt_if *w)
{
    const unsigned char *i, *p, *end = d->config + d->info.config_len;
    unsigned char gen = d->gen;
    unsigned n;
    int st;

    for (i = next_if(&d->info, 0); i && i[2] != w->ifnum; i = next_if(&d->info, i))
        ;
    if (!i || w->alt)
        return RDBT_BADPARAM;
    st = close_interface(d, w->ifnum);
    if (!still(d, gen))
        return RDBT_GONE;
    if (st != RDBT_OK)
        return st;
    w->cls = i[5];
    w->sub = i[6];
    w->proto = i[7];
    w->npipes = 0;
    for (p = i + i[0]; p + 2 <= end && p[0] >= 2 && p + p[0] <= end && p[1] != 4; p += p[0]) {
        struct rdbt_pipe *out;
        void *h = 0;

        if (p[1] != 5 || p[0] < 7 || (p[3] & 3) == 1)   /* isochronous: not offered */
            continue;
        for (n = 0; n < RDBT_PIPES && d->pipe[n].used; ++n)
            ;
        if (n == RDBT_PIPES || w->npipes == RDBT_MAXEP)
            return RDBT_NOMEM;
        st = rdbt_host.pipe_open(d->handle, (unsigned long)(p - d->config), &h);
        if (st != RDBT_OK)
            return st;
        d->pipe[n].h = h;
        d->pipe[n].used = 1;
        d->pipe[n].ep = p[2];
        d->pipe[n].type = (unsigned char)(p[3] & 3);
        d->pipe[n].ifnum = w->ifnum;
        if (!still(d, gen)) {           /* recorded first: a close can fail */
            (void)close_pipe(&d->pipe[n]);
            return RDBT_GONE;
        }
        out = &w->pipes[w->npipes++];
        clear(out, sizeof(*out));
        out->handle = ((unsigned long)gen << 8) | (n + 1);
        out->maxpkt = (unsigned short)((p[4] | (p[5] << 8)) & 0x7FF);
        out->ep = p[2];
        out->type = d->pipe[n].type;
        out->interval = p[6];
    }
    return RDBT_OK;
}

/* Cancels every request of the pipe (-2: of every pipe). */
static void abort_pipe(struct dev *d, int pipe)
{
    struct rdbt_req *r;
    unsigned i;

    for (r = pend; r; r = r->next)
        if (r->op == RDBT_OP_XFER && of_func(r->func, 0) == d &&
            (pipe == -2 || (of_pipe(d, r->pipe) == &d->pipe[pipe])))
            r->cancel = 1;
    for (i = 0; i < SLOTS; ++i)
        if (d->slot[i].state != S_FREE && !d->slot[i].sync &&
            (pipe == -2 || d->slot[i].pipe == pipe)) {
            if (d->slot[i].r)
                d->slot[i].r->cancel = 1;
            cancel_slot(&d->slot[i]);
        }
}

/* An operation that is no transfer: carried out here, on the work stack. */
static int operate(struct dev *d, unsigned long op, unsigned long pipe, unsigned long given)
{
    struct pipe *p = 0;
    unsigned i;
    int st;

    switch (op) {
    case RDBT_OP_SELCFG:
    case RDBT_OP_SELIF:
        if (!given || staged.nif > RDBT_SEL_IFS ||
            (op == RDBT_OP_SELCFG &&
             (d->info.config_len < 9 || staged.cfgval != d->info.config[5])))
            return RDBT_BADPARAM;
        for (i = 0; i < staged.nif; ++i) {
            st = open_interface(d, &staged.ifc[i]);
            if (st != RDBT_OK)
                return st;
        }
        return RDBT_OK;
    case RDBT_OP_RESETPIPE:
        p = of_pipe(d, pipe);
        if (!p)
            return RDBT_BADPARAM;
        abort_pipe(d, (int)(p - d->pipe));
        return rdbt_host.pipe_reset(p->h);
    case RDBT_OP_ABORTPIPE:
        if (pipe && !(p = of_pipe(d, pipe)))
            return RDBT_BADPARAM;
        abort_pipe(d, p ? (int)(p - d->pipe) : -2);
        return RDBT_OK;
    case RDBT_OP_UNCONFIG:
        abort_pipe(d, -2);
        return close_interface(d, -1);
    default:                            /* isochronous streams among them */
        return RDBT_BADPARAM;
    }
}

/* One queued request. 1: taken off the queue. 0: it waits for a buffer. */
static int run(struct rdbt_req *r)
{
    struct dev *d = of_func(r->func, 0);
    struct pipe *p = 0;
    struct slot *s;
    int in, st;

    if (!d || !d->handle) {
        unlink_pend(r);
        finish(r, RDBT_GONE);
        return 1;
    }
    if (r->cancel) {
        unlink_pend(r);
        finish(r, RDBT_CANCEL);
        return 1;
    }
    if (r->op != RDBT_OP_XFER) {
        unsigned long given = 0;        /* bytes of the client's selection */

        unlink_pend(r);
        if ((r->op == RDBT_OP_SELCFG || r->op == RDBT_OP_SELIF) && r->buf &&
            r->len >= 4) {
            unsigned nif = r->buf[1] < RDBT_SEL_IFS ? r->buf[1] : RDBT_SEL_IFS;

            /* only a selection that lies whole in the client's buffer */
            if (r->len >= 4 + nif * sizeof(struct rdbt_if)) {
                given = 4 + nif * sizeof(struct rdbt_if);
                copy(&staged, r->buf, given);
            }
        }
        working = r;
        dropped = 0;
        st = operate(d, r->op, r->pipe, given);
        working = 0;
        if (!dropped) {
            if (given)
                copy(r->buf, &staged, given);
            finish(r, st);
        }
        return 1;
    }
    p = of_pipe(d, r->pipe);
    if (!p || r->len > RDBT_BIG || (r->len && !r->buf)) {
        /* the default pipe is service 19's: the client queues nothing on it */
        unlink_pend(r);
        finish(r, RDBT_BADPARAM);
        return 1;
    }
    in = (p->ep & 0x80) != 0;
    s = take(d, in, r->len);
    if (!s)
        return 0;
    unlink_pend(r);
    s->r = r;
    s->pipe = (int)(p - d->pipe);
    if (!in)
        copy(s->x.buf, r->buf, r->len);
    flush(d, s->pipe);
    return 1;
}

static void deliver(void)
{
    while (ring_count && !stopped()) {
        unsigned long t = ops_lock(), actual;
        struct slot *s = ring[ring_head];
        struct rdbt_req *r;
        int status;

        ring_head = (ring_head + 1) % RING;
        --ring_count;
        ops_unlock(t);
        if (s->state != S_DONE || s->sync)
            continue;
        r = s->r;
        status = s->x.status;
        actual = s->x.actual;
        if (r) {
            if (!devs[s->dev].handle && status != RDBT_OK)
                status = RDBT_GONE;
            if (status == RDBT_ERROR && r->cancel)
                status = RDBT_CANCEL;
            if (s->x.in && actual)
                copy(r->buf, s->x.buf, actual);
            if (status == RDBT_OK && s->x.in && actual < r->len && !(r->flags & RDBT_F_SHORTOK))
                status = RDBT_SHORT;
            r->actual = actual;
        }
        s->state = S_FREE;              /* before the call: it may queue again */
        s->r = 0;
        if (r)
            finish(r, status);
    }
}

/* Closes what a released or departed device left. The entry is free for the next
   once the core holds none of its transfers. Its buffers stay the entry's: a
   controller whose unlink was not proven could still reach them. */
static void closing(struct dev *d)
{
    unsigned i;

    close_interface(d, -1);
    for (i = 0; i < SLOTS; ++i) {
        if (d->slot[i].state == S_DONE && !d->slot[i].sync && !d->slot[i].r)
            continue;                   /* delivered and freed by deliver */
        if (d->slot[i].state != S_FREE)
            return;                     /* the core still has it */
    }
    if (!d->claimed)
        d->closing = 0;
}

void rdbt_service(void)
{
    struct rdbt_req *r, *next;
    struct { unsigned long func, pipe; } held[RDBT_DEVS * RDBT_PIPES + RDBT_DEVS];
    unsigned long nheld = 0, i, n;

    if (stopped())
        return;
    deliver();
    if (stopped())                      /* begun inside a callback */
        return;
    for (n = 0; n < RDBT_DEVS; ++n) {
        struct dev *d = &devs[n];
        int k;

        for (i = 0; i < SLOTS; ++i)
            if (d->slot[i].r && d->slot[i].r->cancel)
                cancel_slot(&d->slot[i]);
        for (k = -1; k < RDBT_PIPES; ++k)
            (void)flush(d, k);
    }
    /* In order; once one of a pipe waits for a buffer, the later ones of it wait too.
       A callback may queue or release, so the walk starts again after each. */
    for (r = pend; r && !stopped(); r = next) {
        next = r->next;
        for (i = 0; i < nheld; ++i)
            if (held[i].func == r->func && held[i].pipe == r->pipe)
                break;
        /* an abort, a reset or a cancelled request does not wait for a buffer */
        if (i < nheld && !r->cancel && r->op == RDBT_OP_XFER)
            continue;
        if (!run(r)) {
            if (nheld == sizeof(held) / sizeof(held[0]))
                break;
            held[nheld].func = r->func;
            held[nheld++].pipe = r->pipe;
        } else
            next = pend;
    }
    deliver();
    for (n = 0; n < RDBT_DEVS; ++n)
        if (devs[n].closing)
            closing(&devs[n]);
    if (changed && attached && !stopped() && client.changed) {
        changed = 0;
        client.changed(client.ctx);
    }
}

void rdbt_leaving(void *handle)
{
    unsigned n, i;

    for (n = 0; n < RDBT_DEVS; ++n) {
        struct dev *d = &devs[n];

        if (!d->held || d->handle != handle)
            continue;
        d->held = 0;                    /* nothing new from here, before any wait */
        d->handle = 0;
        d->info.config_len = 0;
        for (i = 0; i < SLOTS; ++i)
            if (d->slot[i].state == S_WAIT)
                end_here(&d->slot[i], RDBT_GONE);
        close_interface(d, -1);         /* waits; the core's completions come */
        changed = 1;
        if (!stopped())
            rdbt_host.wake();
    }
}

/* ---- the services ------------------------------------------------------ */

unsigned long RDBT_CDECL rdbt_version(void)
{
    return stopped() ? 0 : RDBT_VERSION;
}

int RDBT_CDECL rdbt_desc(unsigned long func, int type, int index, void *buf, int len)
{
    struct dev *d = of_func(func, 1);
    int n;

    if (!d || len < 0)
        return -1;
    if (type == 1) {
        n = len < 18 ? len : 18;
        copy(buf, d->info.device, (unsigned long)n);
        return n;
    }
    if (type == 2 && index == 0 && d->info.config) {
        n = (unsigned long)len < d->info.config_len ? len : (int)d->info.config_len;
        copy(buf, d->info.config, (unsigned long)n);
        return n;
    }
    return -1;
}

unsigned long RDBT_CDECL rdbt_vattach(struct rdbt_client *c)
{
    unsigned n;

    if (stopped())
        return 0;
    if (!c) {
        for (n = 0; n < RDBT_DEVS; ++n)
            if (devs[n].claimed) {
                attached = 0;           /* no done() any more */
                rdbt_release(func_of(&devs[n], 0));
            }
        attached = 0;
        ++registration;
        return RDBT_WDMBR_VERSION;
    }
    if (c->size < sizeof(client))
        return 0;
    client = *c;
    attached = 1;
    ++registration;
    return RDBT_WDMBR_VERSION;
}

unsigned long RDBT_CDECL rdbt_claim(unsigned long devnode)
{
    unsigned n;

    if (stopped() || !attached || devnode)
        return 0;
    for (n = 0; n < RDBT_DEVS; ++n) {
        struct dev *d = &devs[n];

        if (!d->held || d->claimed || d->closing)
            continue;
        if (!d->bufs)
            d->bufs = rdbt_host.buffers(d->handle, RDBT_BUF_BYTES, &d->bufs_phys);
        if (!d->bufs) {
            rdbt_host.log("Bluetooth: no memory for the transfers\n");
            return 0;
        }
        d->claimed = 1;
        return func_of(d, 0);
    }
    return 0;
}

void RDBT_CDECL rdbt_release(unsigned long func)
{
    struct dev *d = of_func(func, 0);
    struct rdbt_req *r, *next, *out = 0, **tail = &out;
    unsigned long mine;
    unsigned i;

    if (!d)
        return;
    for (r = pend; r; r = next) {       /* while the handle still names it */
        next = r->next;
        if (of_func(r->func, 0) == d) {
            unlink_pend(r);
            *tail = r;
            tail = &r->next;
        }
    }
    if (working && of_func(working->func, 0) == d) {
        dropped = 1;                    /* and not looked at again */
        *tail = working;
        tail = &working->next;
        working->next = 0;
        working = 0;
    }
    for (i = 0; i < SLOTS; ++i) {
        struct slot *s = &d->slot[i];

        if (s->state == S_FREE)
            continue;
        if (s->sync) {                  /* its waiter answers gone and frees it */
            s->revoked = 1;
            cancel_slot(s);
            continue;
        }
        if (s->state == S_KEPT)
            continue;
        if (s->r) {                     /* the client has its request back now */
            *tail = s->r;
            tail = &s->r->next;
            s->r->next = 0;
            s->r = 0;
        }
        if (s->state == S_WAIT)
            s->state = S_FREE;
        else
            cancel_slot(s);
    }
    d->claimed = 0;
    ++d->gen;
    if (!d->gen)
        d->gen = 1;
    d->closing = 1;
    rdbt_host.wake();
    mine = registration;
    while (out && registration == mine) {   /* looked at before the request is */
        r = out;
        out = r->next;
        r->next = 0;
        r->actual = 0;
        finish(r, RDBT_CANCEL);         /* it may detach: the rest are not owed */
    }
}

int RDBT_CDECL rdbt_vlist(struct rdbt_func *out, int max)
{
    int count = 0;
    unsigned n, i, k;

    if (stopped())
        return 0;
    for (n = 0; n < RDBT_DEVS; ++n) {
        struct dev *d = &devs[n];

        if (!d->claimed || !d->handle)
            continue;
        for (i = 0; i < d->nif && count < max; ++i, ++count) {
            struct rdbt_func *f = &out[count];

            clear(f, sizeof(*f));
            f->handle = func_of(d, i);
            f->vid = d->vid;
            f->pid = d->pid;
            f->bcdusb = (unsigned short)(d->info.device[2] | (d->info.device[3] << 8));
            f->bcd = (unsigned short)(d->info.device[12] | (d->info.device[13] << 8));
            f->cls = d->cls[i];
            f->sub = d->sub[i];
            f->proto = d->proto[i];
            f->iface = d->ifnum[i];
            f->speed = d->info.speed;
            f->port = d->info.port;
            f->ncfg = d->info.device[17];
            /* one name for every interface of one device */
            f->inst[0] = 'D';
            f->inst[1] = (char)('0' + n);
            for (k = 0; k < 2; ++k)
                f->inst[2 + k] = "0123456789ABCDEF"[(d->info.port >> (4 - 4 * k)) & 15];
        }
    }
    return count;
}

void RDBT_CDECL rdbt_vqueue(struct rdbt_req *r)
{
    if (stopped() || !attached || !r || r->magic != RDBT_MAGIC)
        return;
    r->next = 0;
    r->status = RDBT_PENDING;
    r->actual = 0;
    r->cancel = 0;
    if (pend_tail)
        pend_tail->next = r;
    else
        pend = r;
    pend_tail = r;
    rdbt_host.wake();
}

void RDBT_CDECL rdbt_cancel(struct rdbt_req *r)
{
    if (stopped() || !r || r->magic != RDBT_MAGIC)
        return;
    r->cancel = 1;
    rdbt_host.wake();
}

/* Waits for the slot the caller owns (sync) until limit ms after began; frees
   it, or leaves it to the service where the core still has it. Bytes, or
   RDBT_* below 0; an IN result is copied to buf. */
static int wait_for(struct slot *s, void *buf, unsigned long began, unsigned long limit)
{
    static const volatile int never;
    unsigned long spent;
    int result;

    while (s->state == S_WAIT && !stopped() && ops_ms() - began < limit) {
        flush(&devs[s->dev], s->pipe);
        if (s->state == S_WAIT)
            rdbt_host.wait(&never, 1);
    }
    spent = ops_ms() - began;
    if (s->state == S_FLIGHT && !stopped() && spent < limit)
        rdbt_host.wait(&s->x.done, limit - spent);
    if (s->state == S_KEPT) {
        s->sync = 0;
        return s->revoked || stopped() ? RDBT_GONE : RDBT_TIMEOUT;
    }
    if (!s->x.done) {
        cancel_slot(s);
        if (!s->x.done && !stopped())
            rdbt_host.wait(&s->x.done, 100);
        if (s->state == S_KEPT) {
            s->sync = 0;
            return s->revoked || stopped() ? RDBT_GONE : RDBT_TIMEOUT;
        }
        s->sync = 0;                    /* the service's from here */
        if (s->x.done)
            s->state = S_FREE;
        return s->revoked || stopped() ? RDBT_GONE : RDBT_TIMEOUT;
    }
    if (s->revoked || stopped())
        result = RDBT_GONE;
    else if (s->x.status == RDBT_OK) {
        result = (int)s->x.actual;
        if (s->x.in && s->x.actual)
            copy(buf, s->x.buf, s->x.actual);
    } else
        result = s->x.status;
    s->state = S_FREE;
    s->sync = 0;
    return result;
}

static unsigned long wait_limit(unsigned long ms)
{
    return ms && ms < RDBT_WAIT_MS ? ms : RDBT_WAIT_MS;
}

int RDBT_CDECL rdbt_vcontrol(unsigned long func, const unsigned char *setup, void *buf,
                             unsigned long len, unsigned long timeout_ms)
{
    struct dev *d = of_func(func, 1);
    struct slot *s;
    int in = (setup[0] & 0x80) != 0, may = d && ops_may_wait();
    unsigned long began = ops_ms();

    if (!d)
        return RDBT_GONE;
    if (len > RDBT_BIG || (len && !buf))
        return RDBT_BADPARAM;
    if (!may && in) {
        rdbt_host.log("Bluetooth: a control read that cannot be waited for is refused\n");
        return RDBT_BADPARAM;
    }
    /* A read takes the large buffer: the client's queued reads hold the others. */
    s = take(d, in, in && len <= RDBT_BUF ? RDBT_BUF + 1 : len);
    if (!s && !in && d->slot[BIG].state == S_FREE)
        s = take(d, 0, RDBT_BUF + 1);
    if (!s)
        return RDBT_NOMEM;
    s->x.len = len;
    s->pipe = -1;
    copy(s->x.setup, setup, 8);
    if (!in)
        copy(s->x.buf, buf, len);
    if (!may) {
        rdbt_host.wake();               /* the service submits it, and frees it */
        return (int)len;
    }
    s->sync = 1;
    s->began = began;
    s->limit = wait_limit(timeout_ms);
    return wait_for(s, buf, began, s->limit);
}

int RDBT_CDECL rdbt_vbulk(unsigned long func, unsigned long pipe, void *buf,
                          unsigned long len, unsigned long timeout_ms)
{
    struct dev *d = of_func(func, 1);
    unsigned long done = 0, began, limit = wait_limit(timeout_ms);
    int n;

    if (!d)
        return RDBT_GONE;
    if (!ops_may_wait())
        return RDBT_BADPARAM;
    began = ops_ms();                   /* one time limit for the whole call */
    do {
        struct pipe *p = of_pipe(d, pipe);
        unsigned long piece = len - done < RDBT_BIG ? len - done : RDBT_BIG;
        struct slot *s;
        int in;

        if (!p || (p->type != 2 && p->type != 3))
            return RDBT_BADPARAM;
        if (stopped() || ops_ms() - began >= limit)
            return RDBT_TIMEOUT;
        in = (p->ep & 0x80) != 0;
        s = take(d, in, RDBT_BUF + 1);
        if (!s)
            return RDBT_NOMEM;
        s->x.len = piece;
        s->pipe = (int)(p - d->pipe);
        if (!in)
            copy(s->x.buf, (unsigned char *)buf + done, piece);
        s->sync = 1;
        s->began = began;
        s->limit = limit;
        n = wait_for(s, (unsigned char *)buf + done, began, limit);
        if (n < 0)
            return n;
        done += (unsigned long)n;
        if ((unsigned long)n < piece)
            break;
        d = of_func(func, 1);           /* the wait let others in */
        if (!d)
            return RDBT_GONE;
    } while (done < len);
    return (int)done;
}

void rdbt_kept(void *context)
{
    struct slot *s = 0;
    struct rdbt_req *r;
    unsigned n, i;

    for (n = 0; n < RDBT_DEVS; ++n)
        for (i = 0; i < SLOTS; ++i)
            if ((void *)&devs[n].slot[i] == context && devs[n].slot[i].state == S_FLIGHT)
                s = &devs[n].slot[i];
    if (!s)
        return;
    s->state = S_KEPT;                  /* the buffer and the transfer stay the core's */
    s->x.status = RDBT_TIMEOUT;
    s->x.done = 1;                      /* a waiter stays marked, for a release */
    r = s->r;
    s->r = 0;
    if (r && !stopped()) {              /* the client has its request back, once */
        r->cancel = 1;
        r->next = 0;
        if (pend_tail)
            pend_tail->next = r;
        else
            pend = r;
        pend_tail = r;
        rdbt_host.wake();
    }
}

/* ---- keyboards and mice ------------------------------------------------ */

static void post_report(int id, const unsigned char *data, unsigned long len)
{
    struct hid *h = &hids[id - 1];
    unsigned long t = ops_lock();
    unsigned n = len > 8 ? 8 : (unsigned)len;

    if (report_count < RDBT_REPORTS && !h->over_len) {
        struct report *q = &reports[(report_head + report_count++) % RDBT_REPORTS];

        clear(q, sizeof(*q));
        q->id = (unsigned char)id;
        q->len = (unsigned char)n;
        copy(q->data, data, n);
    } else {
        /* Full: the newest report of each device is kept apart, so that the state
           it ends in is not lost (boot reports are states, not events). */
        h->over_len = (unsigned char)n;
        copy(h->over, data, n);
    }
    ops_unlock(t);
}

int RDBT_CDECL rdbt_hid_add(int kind, const unsigned char *rd, int n)
{
    int i;

    (void)n;
    if (stopped() || (kind != 1 && kind != 2) || rd)
        return 0;                       /* the boot protocol alone */
    for (i = 0; i < RDBT_HIDS; ++i)
        if (!hids[i].kind) {
            clear(&hids[i], sizeof(hids[i]));
            hids[i].kind = (unsigned char)kind;
            return i + 1;
        }
    return 0;
}

static struct hid *of_hid(int id)
{
    if (id < 1 || id > RDBT_HIDS || !hids[id - 1].kind)
        return 0;
    return &hids[id - 1];
}

void RDBT_CDECL rdbt_hid_input(int id, const unsigned char *report, unsigned long len)
{
    struct hid *h = of_hid(id);

    if (!stopped() && h && !h->leaving && report && len)
        post_report(id, report, len);
}

void RDBT_CDECL rdbt_hid_remove(int id)
{
    struct hid *h = of_hid(id);

    if (!stopped() && h)
        h->leaving = 1;                 /* the tick releases it, after its reports */
}

unsigned long RDBT_CDECL rdbt_hid_leds(void)
{
    return stopped() ? 0 : rdbt_host.leds() & 7;
}

static int has_key(const unsigned char *r, unsigned char k)
{
    unsigned i;

    for (i = 2; i < 8; ++i)
        if (r[i] == k)
            return 1;
    return 0;
}

static void keyboard(struct hid *h, const unsigned char *now)
{
    unsigned i;

    for (i = 2; i < 8; ++i)
        if (now[i] == 1)                /* ErrorRollOver: keys unknown */
            return;
    for (i = 2; i < 8; ++i)
        if (h->prev[i] > 3 && !has_key(now, h->prev[i])) {
            if (h->repeat == h->prev[i])
                h->repeat = 0;
            key_of(h, h->prev[i], 1);
        }
    for (i = 0; i < 8; ++i)
        if ((h->prev[0] ^ now[0]) & (1 << i))
            key_of(h, (unsigned char)(0xE0 + i), !(now[0] & (1 << i)));
    for (i = 2; i < 8; ++i)
        if (now[i] > 3 && !has_key(h->prev, now[i])) {
            key_of(h, now[i], 0);
            h->repeat = now[i];
            h->repeat_at = ops_ms() + 500;
        }
    copy(h->prev, now, 8);
}

static void mouse(struct hid *h, const unsigned char *r, unsigned len)
{
    unsigned buttons, was = h->prev[0];
    int x, y, wheel;

    if (len < 3)
        return;
    buttons = r[0] & 7;
    x = (signed char)r[1];
    y = (signed char)r[2];
    wheel = len > 3 ? (signed char)r[3] : 0;
    h->prev[0] = (unsigned char)buttons;
    if (buttons != was || x || y || wheel)
        rdbt_host.mouse(buttons & ~was, was & ~buttons, x, y, wheel);
}

static void release_hid(struct hid *h)
{
    static const unsigned char none[8];

    if (h->kind == 1)
        keyboard(h, none);
    else if (h->prev[0])
        rdbt_host.mouse(0, h->prev[0], 0, 0, 0);
    clear(h, sizeof(*h));
}

static void apply(struct hid *h, const unsigned char *data, unsigned len)
{
    if (h->kind == 1 && len == 8)
        keyboard(h, data);
    else if (h->kind == 2)
        mouse(h, data, len);
}

void rdbt_tick(void)
{
    unsigned i;
    unsigned long now;

    if (stopped())
        return;
    while (report_count) {
        unsigned long t = ops_lock();
        struct report q = reports[report_head];
        struct hid *h;

        report_head = (report_head + 1) % RDBT_REPORTS;
        --report_count;
        ops_unlock(t);
        h = of_hid(q.id);
        if (h)
            apply(h, q.data, q.len);
    }
    for (i = 0; i < RDBT_HIDS; ++i) {
        struct hid *h = &hids[i];

        if (!h->kind)
            continue;
        if (h->over_len) {
            apply(h, h->over, h->over_len);
            h->over_len = 0;
        }
        if (h->leaving)
            release_hid(h);
    }
    now = ops_ms();
    for (i = 0; i < RDBT_HIDS; ++i) {
        struct hid *h = &hids[i];

        if (h->kind == 1 && h->repeat && (long)(now - h->repeat_at) >= 0) {
            h->repeat_at = now + 100;
            key_of(h, h->repeat, 0);
        }
    }
}

void *const rdbt_table[RDBT_SERVICES] = {
    (void *)rdbt_version, 0, 0, 0, 0, 0, 0, 0,          /* 0 to 7 */
    (void *)rdbt_desc, 0, (void *)rdbt_cancel, 0, 0, 0, /* 8 to 13 */
    (void *)rdbt_vattach, (void *)rdbt_claim, (void *)rdbt_release,
    (void *)rdbt_vlist, (void *)rdbt_vqueue, (void *)rdbt_vcontrol,   /* 14 to 19 */
    0, 0, 0, 0,                                         /* 20 to 23: serial */
    (void *)rdbt_hid_add, (void *)rdbt_hid_input, (void *)rdbt_hid_remove,
    (void *)rdbt_hid_leds, 0, 0,                        /* 24 to 29 */
    (void *)rdbt_vbulk, 0, 0                            /* 30 to 32 */
};
