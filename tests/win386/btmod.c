/* btmod.c - the bridge of src/vxd/rdcuvbt.c (design record 0054) over a model
   of its host operations and of the client. Each check names what it holds;
   btalt.py also builds it over altered copies that it must reject.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RDBT_DEVS 2
#include "rdcuvbt.c"

#define CHECK(what, ok) check((ok) != 0, what, __LINE__)
static int failures, checks;

static void check(int ok, const char *what, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL %s (btmod.c:%d)\n", what, line);
    }
}

/* ---- the host ---------------------------------------------------------- */

static const unsigned char bt_config[] = {
    9, 2, 64, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 3, 0xE0, 1, 1, 0,
    7, 5, 0x81, 3, 16, 0, 1,
    7, 5, 0x82, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0,
    9, 4, 1, 0, 0, 0xE0, 1, 1, 0,
    9, 4, 1, 1, 2, 0xE0, 1, 1, 0,
    7, 5, 0x83, 1, 9, 0, 1,
    7, 5, 0x03, 1, 9, 0, 1
};
static const unsigned char other_config[] = {
    9, 2, 18, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 0, 3, 1, 1, 0
};

struct mdev {
    const unsigned char *config;
    unsigned len;
    unsigned char descriptor[18];
};
static struct mdev bt_dev, bt_dev2, other_dev;

static struct mpipe { int open, ep; } mpipes[64];
static int npipes, pipes_closed, resets;

#define MAXSUB 256
static struct sub {
    struct rdbt_xf *x;
    void *pipe;
    int live, cancelled;
} subs[MAXSUB];
static int nsub;
static int busy_control;        /* the default pipe takes one at a time */
static int may_wait_now, stopping;
static unsigned long now;
static int buffers_out, cancels;
static int wait_status;         /* what a waited-for transfer ends with */
static unsigned char wait_in[4096];
static unsigned wait_in_len;
static int wait_never;          /* the core keeps it */
static unsigned char arena[2][RDBT_BUF_BYTES];
static int arena_used[2];

static int m_info(void *dev, struct rdbt_info *out)
{
    struct mdev *d = dev;

    memcpy(out->device, d->descriptor, 18);
    out->config = d->config;
    out->config_len = d->len;
    out->speed = 1;
    out->port = 3;
    return 1;
}

static void *m_buffers(void *dev, unsigned long bytes, unsigned long *phys)
{
    int i = arena_used[0] ? 1 : 0;

    (void)dev;
    if (arena_used[i] || bytes > sizeof(arena[0]))
        return 0;
    arena_used[i] = 1;
    ++buffers_out;
    *phys = 0x100000UL * (i + 1);
    return arena[i];
}

static void (*during_open)(void);
static int close_fails;
static int m_pipe_open(void *dev, unsigned long offset, void **pipe)
{
    const struct mdev *d = dev;
    const unsigned char *ep = d->config + offset;

    CHECK("an endpoint is opened by its place in the configuration",
          offset + 7 <= d->len && ep[0] == 7 && ep[1] == 5);
    if (during_open) {
        void (*f)(void) = during_open;

        during_open = 0;
        f();
    }
    mpipes[npipes].open = 1;
    mpipes[npipes].ep = ep[2];
    *pipe = &mpipes[npipes++];
    return RDBT_OK;
}

static void end_sub(int i, int status, const void *data, unsigned long actual)
{
    struct rdbt_xf *x = subs[i].x;

    subs[i].live = 0;
    if (data && x->in)
        memcpy(x->buf, data, actual);
    rdbt_completed(x, status, actual);
}

static int m_pipe_close(void *pipe)
{
    int i;

    if (close_fails)
        return RDBT_ERROR;
    ((struct mpipe *)pipe)->open = 0;
    ++pipes_closed;
    for (i = 0; i < nsub; ++i)
        if (subs[i].live && subs[i].pipe == pipe)
            end_sub(i, RDBT_CANCEL, 0, 0);
    return RDBT_OK;
}

static void (*during_reset)(void);      /* what gets in while the core waits */
static int m_pipe_reset(void *pipe)
{
    (void)pipe;
    ++resets;
    if (during_reset)
        during_reset();
    return RDBT_OK;
}

static unsigned long submit_takes;      /* the next submission takes this long */
static int m_submit(void *dev, void *pipe, struct rdbt_xf *x)
{
    int i;

    (void)dev;
    CHECK("no transfer is given to a closed pipe", !pipe || ((struct mpipe *)pipe)->open);
    CHECK("the buffer and its device address agree",
          x->phys == 0x100000UL + (unsigned long)(x->buf - arena[0]) ||
          x->phys == 0x200000UL + (unsigned long)(x->buf - arena[1]));
    if (!pipe && busy_control)
        for (i = 0; i < nsub; ++i)
            if (subs[i].live && !subs[i].pipe)
                return RDBT_TIMEOUT;
    for (i = 0; i < nsub; ++i)
        CHECK("one buffer serves one transfer at a time",
              !(subs[i].live && subs[i].x->buf == x->buf));
    subs[nsub].x = x;
    subs[nsub].pipe = pipe;
    subs[nsub].live = 1;
    subs[nsub].cancelled = 0;
    ++nsub;
    now += submit_takes;
    submit_takes = 0;
    return RDBT_PENDING;
}

static void m_cancel(void *dev, void *pipe, struct rdbt_xf *x)
{
    int i;

    (void)dev; (void)pipe;
    ++cancels;
    for (i = 0; i < nsub; ++i)
        if (subs[i].live && subs[i].x == x)
            subs[i].cancelled = 1;
}

/* The core's deferred run: cancelled transfers end. */
static void run_cancels(void)
{
    int i;

    for (i = 0; i < nsub; ++i)
        if (subs[i].live && subs[i].cancelled)
            end_sub(i, RDBT_CANCEL, 0, 0);
}

static int m_may_wait(void) { return may_wait_now && !stopping; }

static void (*during_wait)(void);
static void m_wait(const volatile int *done, unsigned long ms)
{
    int i;

    now += 1;
    if (during_wait) {
        void (*f)(void) = during_wait;

        during_wait = 0;
        f();
        return;
    }
    run_cancels();
    if (wait_never) {
        now += ms;
        return;
    }
    for (i = 0; i < nsub && !*done; ++i)        /* oldest first */
        if (subs[i].live) {
            struct rdbt_xf *x = subs[i].x;
            unsigned long n = x->len;

            if (x->in && wait_in_len < n)
                n = wait_in_len;
            end_sub(i, wait_status, x->in ? wait_in : 0, wait_status == RDBT_OK ? n : 0);
        }
}

static int wakes;
static void m_wake(void) { ++wakes; }
static unsigned long m_lock(void) { return 0; }
static void m_unlock(unsigned long t) { (void)t; }
static unsigned long m_ms(void) { return now; }

static struct { unsigned char usage, up, kbd; } keys[128];
static int nkeys;
static void m_key(unsigned kbd, unsigned char usage, int up)
{
    keys[nkeys].kbd = (unsigned char)kbd;
    keys[nkeys].usage = usage;
    keys[nkeys].up = (unsigned char)up;
    ++nkeys;
}
static struct { unsigned down, up; int x, y, wheel; } moves[64];
static int nmoves;
static void m_mouse(unsigned down_, unsigned up, int x, int y, int wheel)
{
    moves[nmoves].down = down_;
    moves[nmoves].up = up;
    moves[nmoves].x = x;
    moves[nmoves].y = y;
    moves[nmoves].wheel = wheel;
    ++nmoves;
}
static unsigned long m_leds(void) { return 6; }
static void m_log(const char *line) { (void)line; }
static int m_stopping(void) { return stopping; }

const struct rdbt_ops rdbt_host = {
    m_info, m_buffers, m_pipe_open, m_pipe_close, m_pipe_reset,
    m_submit, m_cancel, m_may_wait, m_wait, m_wake, m_lock, m_unlock, m_ms,
    m_key, m_mouse, m_leds, m_log, m_stopping
};

/* ---- the client -------------------------------------------------------- */

static struct rdbt_req *ended[256];
static int nended;
static void (*on_done)(struct rdbt_req *r);

static void RDBT_STDCALL c_done(void *ctx, struct rdbt_req *r)
{
    (void)ctx;
    ended[nended++] = r;
    if (on_done)
        on_done(r);
}
static void RDBT_STDCALL c_changed(void *ctx) { (void)ctx; }
static struct rdbt_client cl = { sizeof(struct rdbt_client), c_done, c_changed, 0 };

/* ---- helpers ----------------------------------------------------------- */

static unsigned long func, pipe_ev, pipe_in, pipe_out;
static struct rdbt_sel sel;
static struct rdbt_req sel_req;

static void make_dev(struct mdev *d, const unsigned char *config, unsigned len)
{
    memset(d, 0, sizeof(*d));
    d->config = config;
    d->len = len;
    d->descriptor[0] = 18;
    d->descriptor[1] = 1;
    d->descriptor[8] = 0x34;
    d->descriptor[9] = 0x12;
    d->descriptor[10] = 0x78;
    d->descriptor[11] = 0x56;
    d->descriptor[17] = 1;
}

static void fresh(void)
{
    rdbt_reset();
    memset(subs, 0, sizeof(subs));
    nsub = npipes = pipes_closed = resets = cancels = 0;
    nended = nkeys = nmoves = 0;
    busy_control = stopping = wait_never = 0;
    may_wait_now = 0;
    wait_status = RDBT_OK;
    wait_in_len = 0;
    on_done = 0;
    during_reset = 0;
    during_wait = 0;
    during_open = 0;
    close_fails = 0;
    submit_takes = 0;
    buffers_out = 0;
    memset(arena_used, 0, sizeof(arena_used));
    make_dev(&bt_dev, bt_config, sizeof(bt_config));
    make_dev(&bt_dev2, bt_config, sizeof(bt_config));
    make_dev(&other_dev, other_config, sizeof(other_config));
}

static void queue(struct rdbt_req *r, unsigned long op, unsigned long pipe,
                  unsigned char *buf, unsigned long len, unsigned long flags)
{
    memset(r, 0, sizeof(*r));
    r->magic = RDBT_MAGIC;
    r->op = op;
    r->func = func;
    r->pipe = pipe;
    r->buf = buf;
    r->len = len;
    r->flags = flags;
    rdbt_vqueue(r);
}

/* A claimed, configured controller. */
static void up(void)
{
    fresh();
    rdbt_vattach(&cl);
    rdbt_offer(&bt_dev);
    func = rdbt_claim(0);
    memset(&sel, 0, sizeof(sel));
    sel.cfgval = 1;
    sel.nif = 1;
    queue(&sel_req, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, sizeof(sel), 0);
    rdbt_service();
    pipe_ev = sel.ifc[0].pipes[0].handle;
    pipe_in = sel.ifc[0].pipes[1].handle;
    pipe_out = sel.ifc[0].pipes[2].handle;
    nended = 0;
}

static int live(void)
{
    int i, n = 0;

    for (i = 0; i < nsub; ++i)
        n += subs[i].live;
    return n;
}

/* The index of the n-th transfer still with the core. */
static int nth(int n)
{
    int i;

    for (i = 0; i < nsub; ++i)
        if (subs[i].live && !n--)
            return i;
    return -1;
}

/* ---- the checks -------------------------------------------------------- */

static void which_interface(void)
{
    static const unsigned char e0[] = { 9, 4, 0, 0, 3, 0xE0, 1, 1, 0 };
    static const unsigned char alt[] = { 9, 4, 0, 1, 3, 0xE0, 1, 1, 0 };
    static const unsigned char ff[] = { 9, 4, 0, 0, 3, 0xFF, 1, 1, 0 };
    static const unsigned char ff1[] = { 9, 4, 1, 0, 3, 0xFF, 1, 1, 0 };
    static const unsigned char any[] = { 9, 4, 0, 0, 3, 0xFF, 0xFF, 0xFF, 0 };

    CHECK("E0/01/01 is a controller", rdbt_hci_if(1, 2, e0));
    CHECK("an alternate setting is not", !rdbt_hci_if(1, 2, alt));
    CHECK("Broadcom's vendor class is", rdbt_hci_if(0x0A5C, 2, ff));
    CHECK("another maker's is not", !rdbt_hci_if(0x1234, 2, ff));
    CHECK("Apple's on interface 1 is not", !rdbt_hci_if(0x05AC, 2, ff1));
    CHECK("a listed device is, whatever its class", rdbt_hci_if(0x0E8D, 0x763F, any));
}

static void claiming(void)
{
    struct rdbt_func f[8];
    unsigned char d[64];
    unsigned long h;

    fresh();
    CHECK("version has the client, device and bulk bits",
          rdbt_version() == RDBT_VERSION && (RDBT_VERSION & (RDBT_VER_SERIAL | RDBT_VER_ISO)) == 0);
    CHECK("no client: a controller is not kept", !rdbt_offer(&bt_dev));
    CHECK("attach answers the bridge version", rdbt_vattach(&cl) == RDBT_WDMBR_VERSION);
    CHECK("nothing to claim yet", !rdbt_claim(0));
    CHECK("a device that is no controller is declined", !rdbt_offer(&other_dev));
    CHECK("a controller is kept", rdbt_offer(&bt_dev));
    CHECK("its second interface gets the same answer", rdbt_offer(&bt_dev));
    CHECK("a devnode is not ours to claim", !rdbt_claim(0x1234));
    h = rdbt_claim(0);
    CHECK("claimed", h != 0);
    CHECK("claimed once", !rdbt_claim(0));
    CHECK("two interfaces listed", rdbt_vlist(f, 8) == 2);
    CHECK("the first handle is the claim's", f[0].handle == h && f[1].handle != h);
    CHECK("ids and classes", f[0].vid == 0x1234 && f[0].pid == 0x5678 && f[0].iface == 0 &&
          f[1].iface == 1 && f[0].cls == 0xE0);
    CHECK("one instance name for both", !strcmp(f[0].inst, f[1].inst));
    CHECK("device descriptor", rdbt_desc(h, 1, 0, d, 64) == 18 && d[8] == 0x34);
    CHECK("configuration", rdbt_desc(h, 2, 0, d, 64) == 64 && d[1] == 2);
    CHECK("no other descriptor", rdbt_desc(h, 2, 1, d, 64) == -1);
    CHECK("a second controller is kept too", rdbt_offer(&bt_dev2));
    CHECK("and claimed with another handle", (h = rdbt_claim(0)) != 0 && h != f[0].handle);
}

static void configure(void)
{
    up();
    CHECK("configured", sel_req.status == RDBT_OK);
    CHECK("three pipes, no isochronous one", sel.ifc[0].npipes == 3);
    CHECK("interrupt in first", sel.ifc[0].pipes[0].ep == 0x81 && sel.ifc[0].pipes[0].type == 3);
    CHECK("bulk in and out", sel.ifc[0].pipes[1].ep == 0x82 && sel.ifc[0].pipes[2].ep == 2 &&
          sel.ifc[0].pipes[2].maxpkt == 64);
}

/* A first interface with an isochronous endpoint among its own. */
static void isochronous(void)
{
    static const unsigned char config[] = {
        9, 2, 46, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 4, 0xE0, 1, 1, 0,
        7, 5, 0x81, 3, 16, 0, 1,
        7, 5, 0x84, 1, 9, 0, 1,
        7, 5, 0x82, 2, 64, 0, 0,
        7, 5, 0x02, 2, 64, 0, 0
    };

    fresh();
    make_dev(&bt_dev, config, sizeof(config));
    rdbt_vattach(&cl);
    rdbt_offer(&bt_dev);
    func = rdbt_claim(0);
    memset(&sel, 0, sizeof(sel));
    sel.cfgval = 1;
    sel.nif = 1;
    queue(&sel_req, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, sizeof(sel), 0);
    rdbt_service();
    CHECK("an isochronous pipe is left out", sel_req.status == RDBT_OK &&
          sel.ifc[0].npipes == 3 && sel.ifc[0].pipes[1].ep == 0x82);
}

static void incoming(void)
{
    static unsigned char buf[10][1100], data[1100];
    static struct rdbt_req r[10];
    int i;

    up();
    for (i = 0; i < 1100; ++i)
        data[i] = (unsigned char)(i * 7);
    for (i = 0; i < 10; ++i)
        queue(&r[i], RDBT_OP_XFER, i < 4 ? pipe_ev : pipe_in, buf[i], i < 4 ? 260 : 1100,
              RDBT_F_IN | (i == 3 ? 0 : RDBT_F_SHORTOK));
    rdbt_service();
    CHECK("eight IN buffers, eight transfers", live() == 8);
    end_sub(nth(5), RDBT_OK, data, 100);        /* the sixth */
    end_sub(nth(0), RDBT_OK, data, 6);
    CHECK("no callback from the completion itself", nended == 0);
    rdbt_service();
    CHECK("callbacks in the order of completion", nended == 2 && ended[0] == &r[5] && ended[1] == &r[0]);
    CHECK("data copied", r[5].actual == 100 && !memcmp(buf[5], data, 100) && r[5].status == RDBT_OK);
    CHECK("the waiting requests take the buffers", live() == 8);
    end_sub(nth(2), RDBT_OK, data, 5);          /* r[3]: no SHORTOK */
    rdbt_service();
    CHECK("short without SHORTOK", ended[2] == &r[3] && r[3].status == RDBT_SHORT);
    end_sub(nth(0), RDBT_STALL, 0, 0);
    rdbt_service();
    CHECK("stall", r[1].status == RDBT_STALL);
}

static void order_per_pipe(void)
{
    static unsigned char buf[20][64];
    static struct rdbt_req r[20];
    int i, k = 0, seq_ok = 1;

    up();
    for (i = 0; i < 16; ++i) {
        buf[i][0] = (unsigned char)i;
        queue(&r[i], RDBT_OP_XFER, pipe_out, buf[i], 64, 0);
    }
    rdbt_service();
    CHECK("eight OUT buffers", live() == 8);
    while (live()) {
        int at = nth(0);

        seq_ok &= subs[at].x->buf[0] == k++;
        end_sub(at, RDBT_OK, 0, 64);
        rdbt_service();
    }
    CHECK("sent in the order queued", seq_ok && k == 16);
    CHECK("all ended", nended == 16 && r[15].status == RDBT_OK && r[15].actual == 64);
    {
        static unsigned char large[2][2000];
        static struct rdbt_req w[3];

        /* A short one behind a long one that waits for the one long buffer. */
        up();
        queue(&w[0], RDBT_OP_XFER, pipe_out, large[0], 2000, 0);
        queue(&w[1], RDBT_OP_XFER, pipe_out, large[1], 2000, 0);
        queue(&w[2], RDBT_OP_XFER, pipe_out, buf[0], 64, 0);
        rdbt_service();
        CHECK("sent in the order queued", live() == 1);
    }
}

static struct rdbt_req nested_req;
static unsigned char nested_buf[64];
static int nested_result;

static void nested(struct rdbt_req *r)
{
    static const unsigned char reset[8] = { 0x20, 0, 0, 0, 0, 0, 3, 0 };
    static unsigned char cmd[3] = { 3, 12, 0 };

    if (r == &nested_req)
        return;
    nested_result = rdbt_vcontrol(func, reset, cmd, 3, 100);
    queue(&nested_req, RDBT_OP_XFER, pipe_ev, nested_buf, 64, RDBT_F_IN | RDBT_F_SHORTOK);
}

static void controls(void)
{
    static const unsigned char out[8] = { 0x20, 0, 0, 0, 0, 0, 3, 0 };
    static const unsigned char in[8] = { 0xC0, 1, 0, 0, 0, 0, 16, 0 };
    static unsigned char cmd[3] = { 1, 2, 3 }, got[64], buf[64];
    static struct rdbt_req r;
    int i;

    up();
    may_wait_now = 1;
    CHECK("an OUT waited for answers its length", rdbt_vcontrol(func, out, cmd, 3, 100) == 3);
    CHECK("it ended before the call returned", nsub == 1 && live() == 0);
    if (failures)
        exit(1);                        /* the rest would use a buffer still in flight */
    memset(wait_in, 0x5A, sizeof(wait_in));
    wait_in_len = 9;
    CHECK("an IN answers the bytes moved", rdbt_vcontrol(func, in, got, 16, 100) == 9 &&
          got[8] == 0x5A && got[9] == 0);
    wait_status = RDBT_STALL;
    CHECK("a stall is answered", rdbt_vcontrol(func, out, cmd, 3, 100) == RDBT_STALL);
    wait_status = RDBT_OK;

    may_wait_now = 0;
    CHECK("off the work stack an IN is refused",
          rdbt_vcontrol(func, in, got, 16, 100) == RDBT_BADPARAM && live() == 0);
    CHECK("an OUT is queued and answered", rdbt_vcontrol(func, out, cmd, 3, 100) == 3);
    CHECK("the event submits nothing itself", live() == 0);
    cmd[0] = 9;
    rdbt_service();
    CHECK("its data was copied", subs[nth(0)].x->buf[0] == 1);
    end_sub(nth(0), RDBT_OK, 0, 3);
    rdbt_service();
    CHECK("its end calls no callback", nended == 0);

    /* Queued ones keep their order on a pipe that takes one at a time, and a
       waited-for one comes after them. */
    busy_control = 1;
    for (i = 0; i < 3; ++i) {
        cmd[0] = (unsigned char)(10 + i);
        rdbt_vcontrol(func, out, cmd, 3, 100);
    }
    rdbt_service();
    CHECK("one at a time", live() == 1);
    may_wait_now = 1;
    cmd[0] = 13;
    i = nsub;
    CHECK("the fourth waits for the three", rdbt_vcontrol(func, out, cmd, 3, 100) == 3);
    CHECK("in order", nsub == i + 3 && subs[nsub - 3].x->buf[0] != 13);
    rdbt_service();
    busy_control = 0;
    CHECK("nothing left", live() == 0);

    /* From inside a callback: waited for, and the client may queue again. */
    queue(&r, RDBT_OP_XFER, pipe_ev, buf, 64, RDBT_F_IN | RDBT_F_SHORTOK);
    rdbt_service();
    on_done = nested;
    nested_result = 0;
    end_sub(nth(0), RDBT_OK, cmd, 3);
    rdbt_service();
    CHECK("a call inside a callback is carried out", nested_result == 3);
    CHECK("and a request queued there is started", nended == 1 && live() == 1);

    on_done = 0;
    wait_never = 1;
    CHECK("a transfer the core keeps times out", rdbt_vcontrol(func, out, cmd, 3, 100) == RDBT_TIMEOUT);
    wait_never = 0;
}

static void bulk_now(void)
{
    static unsigned char data[10000];
    int before, i;

    up();
    may_wait_now = 1;
    for (i = 0; i < 10000; ++i)
        data[i] = (unsigned char)i;
    before = nsub;
    CHECK("a long transfer in pieces", rdbt_vbulk(func, pipe_out, data, 10000, 500) == 10000);
    CHECK("three pieces", nsub - before == 3);
    CHECK("an empty one", rdbt_vbulk(func, pipe_out, data, 0, 500) == 0 && nsub - before == 4);
    may_wait_now = 0;
    CHECK("off the work stack refused", rdbt_vbulk(func, pipe_out, data, 4, 500) == RDBT_BADPARAM);
}

static void cancelling(void)
{
    static unsigned char buf[10][64];
    static struct rdbt_req r[10];
    int i;

    up();
    for (i = 0; i < 9; ++i)
        queue(&r[i], RDBT_OP_XFER, pipe_in, buf[i], 64, RDBT_F_IN | RDBT_F_SHORTOK);
    rdbt_service();
    rdbt_cancel(&r[8]);                 /* still queued */
    rdbt_cancel(&r[0]);                 /* with the core */
    rdbt_service();
    rdbt_cancel(&r[0]);                 /* asked again before the core ends it */
    rdbt_service();
    CHECK("the queued one ends cancelled", r[8].status == RDBT_CANCEL);
    CHECK("the core was asked to cancel once", cancels == 1);
    run_cancels();
    rdbt_service();
    CHECK("and it ends cancelled", r[0].status == RDBT_CANCEL && nended == 2);
    queue(&r[0], RDBT_OP_ABORTPIPE, pipe_in, 0, 0, 0);
    rdbt_service();
    run_cancels();
    rdbt_service();
    for (i = 1; i < 8; ++i)
        CHECK("abort ends every request of the pipe", r[i].status == RDBT_CANCEL);
    CHECK("the abort itself succeeds", r[0].status == RDBT_OK);
    queue(&r[0], RDBT_OP_RESETPIPE, pipe_in, 0, 0, 0);
    rdbt_service();
    CHECK("reset reaches the core", resets == 1 && r[0].status == RDBT_OK);
}

/* With every IN buffer taken and a ninth read waiting, an abort still runs. */
static void abort_when_full(void)
{
    static unsigned char buf[9][64];
    static struct rdbt_req r[9], a;
    int i;

    up();
    for (i = 0; i < 9; ++i)
        queue(&r[i], RDBT_OP_XFER, pipe_in, buf[i], 64, RDBT_F_IN);
    rdbt_service();
    queue(&a, RDBT_OP_ABORTPIPE, pipe_in, 0, 0, 0);
    rdbt_service();
    run_cancels();
    rdbt_service();
    CHECK("an abort passes a read waiting for a buffer",
          a.status == RDBT_OK && r[0].status == RDBT_CANCEL && r[8].status == RDBT_CANCEL);
}

static void releasing(void)
{
    static unsigned char buf[12][64];
    static struct rdbt_req r[12];
    unsigned long old;
    int i;

    up();
    old = func;
    for (i = 0; i < 12; ++i)
        queue(&r[i], RDBT_OP_XFER, pipe_in, buf[i], 64, RDBT_F_IN);
    rdbt_service();
    rdbt_release(func);
    CHECK("every request is back before release returns", nended == 12);
    for (i = 0; i < 12; ++i)
        CHECK("cancelled", r[i].status == RDBT_CANCEL);
    CHECK("the handle is dead", rdbt_desc(old, 1, 0, buf[0], 18) == -1);
    CHECK("not claimable while its pipes are open", !rdbt_claim(0));
    nended = 0;
    run_cancels();
    rdbt_service();
    CHECK("no second callback", nended == 0);
    CHECK("pipes closed, the block kept", pipes_closed == 3 && buffers_out == 1);
    func = rdbt_claim(0);
    CHECK("claimed again with a new handle", func != 0 && func != old);
}

static void unplugging(void)
{
    static unsigned char buf[12][64];
    static struct rdbt_req r[12];
    static const unsigned char out[8] = { 0x20 };
    unsigned long old;
    int i;

    up();
    old = func;
    for (i = 0; i < 10; ++i)
        queue(&r[i], RDBT_OP_XFER, pipe_in, buf[i], 64, RDBT_F_IN);
    rdbt_service();
    rdbt_leaving(&bt_dev);
    CHECK("no callback inside the departure", nended == 0);
    CHECK("its pipes are closed there", pipes_closed == 3 && live() == 0);
    rdbt_service();
    CHECK("every request ends", nended == 10);
    for (i = 0; i < 10; ++i)
        CHECK("gone", r[i].status == RDBT_GONE);
    CHECK("a call after it answers gone", rdbt_vcontrol(old, out, buf[0], 0, 10) == RDBT_GONE);
    queue(&r[0], RDBT_OP_XFER, pipe_in, buf[0], 64, RDBT_F_IN);
    rdbt_service();
    CHECK("a later request ends gone", r[0].status == RDBT_GONE);
    rdbt_release(old);
    rdbt_service();
    CHECK("released: the block is kept", buffers_out == 1);
    CHECK("a replugged one is kept", rdbt_offer(&bt_dev2));
    func = rdbt_claim(0);
    CHECK("and claimed with a new handle", func != 0 && func != old);
}

static void ending(void)
{
    static unsigned char buf[2][64];
    static struct rdbt_req r[2];
    static const unsigned char out[8] = { 0x20 };

    up();
    queue(&r[0], RDBT_OP_XFER, pipe_in, buf[0], 64, RDBT_F_IN);
    rdbt_service();
    rdbt_vattach(0);
    CHECK("detached: no callback", nended == 0);
    run_cancels();
    rdbt_service();
    CHECK("detached: still none", nended == 0 && live() == 0);

    up();
    queue(&r[0], RDBT_OP_XFER, pipe_in, buf[0], 64, RDBT_F_IN);
    rdbt_service();
    stopping = 1;
    end_sub(nth(0), RDBT_CANCEL, 0, 0);
    rdbt_service();
    rdbt_tick();
    CHECK("stopping: no callback", nended == 0);
    CHECK("stopping: version 0", !rdbt_version());
    CHECK("stopping: nothing claimed or answered",
          !rdbt_claim(0) && rdbt_vcontrol(func, out, buf[0], 0, 10) == RDBT_GONE &&
          rdbt_vattach(&cl) == 0);
    stopping = 0;
}

static struct rdbt_req kept_req;

static void release_now(void) { rdbt_release(func); }
static void detach_in_done(struct rdbt_req *r)
{
    (void)r;
    on_done = 0;
    rdbt_vattach(0);
}
static void stop_now(void) { stopping = 1; }
static void release_and_fail(void)
{
    close_fails = 1;
    rdbt_release(func);
}
static void succeed_and_stop(void)
{
    end_sub(nth(0), RDBT_OK, wait_in, 8);
    stopping = 1;
}
static void keep_and_release(void)
{
    rdbt_kept(subs[nth(0)].x);
    subs[nth(0)].live = 0;
    rdbt_release(func);
}

static void kept_and_late(void)
{
    static unsigned char buf[64];
    static const unsigned char out[8] = { 0x20 };
    static const unsigned char in[8] = { 0xC0, 1, 0, 0, 0, 0, 8, 0 };
    static struct rdbt_req r, c;
    unsigned long old;
    int i, at;

    /* A transfer the core keeps: the client has its request back once, and the
       buffer is never used or freed again. */
    up();
    queue(&kept_req, RDBT_OP_XFER, pipe_in, buf, 64, RDBT_F_IN);
    rdbt_service();
    at = nth(0);
    rdbt_cancel(&kept_req);
    rdbt_service();
    rdbt_kept(subs[at].x);
    rdbt_kept(&r);                      /* not ours: ignored */
    rdbt_service();
    CHECK("a kept transfer's request comes back", nended == 1 && ended[0] == &kept_req &&
          kept_req.status == RDBT_CANCEL);
    queue(&r, RDBT_OP_XFER, pipe_in, buf, 64, RDBT_F_IN);
    rdbt_service();
    CHECK("its buffer is not taken again", subs[nsub - 1].x->buf != subs[at].x->buf);
    rdbt_release(func);
    run_cancels();
    rdbt_service();
    CHECK("its entry is not claimed again", !rdbt_claim(0));

    /* A release while a pipe operation waits. */
    up();
    old = func;
    during_reset = release_now;
    queue(&r, RDBT_OP_RESETPIPE, pipe_in, 0, 0, 0);
    rdbt_service();
    CHECK("the request under way comes back with the release, once",
          nended == 1 && ended[0] == &r && r.status == RDBT_CANCEL);
    CHECK("released meanwhile", rdbt_desc(old, 1, 0, buf, 18) == -1);

    /* The default pipe is service 19's alone. */
    up();
    queue(&c, RDBT_OP_XFER, 0, buf, 8, 0);
    rdbt_service();
    CHECK("a transfer queued on the default pipe is refused",
          c.status == RDBT_BADPARAM && live() == 0);

    /* The first callback of a release detaches: no other request is looked at. */
    up();
    queue(&r, RDBT_OP_XFER, pipe_in, buf, 8, RDBT_F_IN);
    queue(&c, RDBT_OP_XFER, pipe_in, buf, 8, RDBT_F_IN);
    rdbt_service();
    c.actual = 77;
    on_done = detach_in_done;
    rdbt_release(func);
    CHECK("the rest are left alone", nended == 1 && c.actual == 77);

    /* A stop while a call waits for a transfer that succeeds. */
    up();
    may_wait_now = 1;
    memset(buf, 0, sizeof(buf));
    memset(wait_in, 0x5A, sizeof(wait_in));
    during_wait = succeed_and_stop;
    CHECK("the stop comes before the result",
          rdbt_vcontrol(func, in, buf, 8, 100) == RDBT_GONE && buf[0] == 0);
    stopping = 0;

    /* Kept, then released, while the caller waits. */
    up();
    may_wait_now = 1;
    during_wait = keep_and_release;
    CHECK("a kept transfer of a released claim answers gone",
          rdbt_vcontrol(func, in, buf, 8, 100) == RDBT_GONE);

    /* What waits behind an older write is not submitted once its time is over. */
    up();
    rdbt_vcontrol(func, out, buf, 0, 100);
    may_wait_now = 1;
    submit_takes = 200;                 /* the older write's submission */
    i = nsub;
    CHECK("late: answered so", rdbt_vcontrol(func, out, buf, 0, 100) == RDBT_TIMEOUT);
    CHECK("and never submitted", nsub == i + 1);

    /* A release while a service 19 call waits. */
    up();
    may_wait_now = 1;
    memset(buf, 0, sizeof(buf));
    memset(wait_in, 0x5A, sizeof(wait_in));
    wait_in_len = 8;
    during_wait = release_now;
    CHECK("the waiting call answers gone",
          rdbt_vcontrol(func, in, buf, 8, 100) == RDBT_GONE && buf[0] == 0);
    rdbt_service();
    CHECK("and the core has none left", live() == 0);
    func = rdbt_claim(0);
    CHECK("the same block again", func != 0 && buffers_out == 1);

    /* A release while a pipe is being opened. */
    up();
    during_open = release_now;
    queue(&r, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, sizeof(sel), 0);
    i = npipes;
    rdbt_service();
    CHECK("no pipe is opened after the release", npipes == i + 1 && !mpipes[i].open);
    CHECK("the selection comes back once", nended == 1 && r.status == RDBT_CANCEL);
    up();
    during_open = release_and_fail;
    queue(&r, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, sizeof(sel), 0);
    rdbt_service();
    rdbt_service();
    func = rdbt_claim(0);
    queue(&c, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, sizeof(sel), 0);
    close_fails = 0;
    rdbt_service();
    CHECK("a late pipe that would not close blocks a new selection", c.status == RDBT_ERROR);

    /* A selection that does not lie whole in the client's buffer. */
    up();
    queue(&r, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, 3, 0);
    rdbt_service();
    CHECK("a selection with no whole header is refused", r.status == RDBT_BADPARAM);
    queue(&r, RDBT_OP_SELCFG, 0, (unsigned char *)&sel,
          4 + sizeof(struct rdbt_if) - 1, 0);
    rdbt_service();
    CHECK("a selection cut short is refused", r.status == RDBT_BADPARAM);

    /* A configuration longer than the bridge keeps. */
    {
        static unsigned char longer[RDBT_CONFIG + 1];
        static struct mdev long_dev;

        fresh();
        memcpy(longer, bt_config, sizeof(bt_config));
        make_dev(&long_dev, longer, sizeof(longer));
        rdbt_vattach(&cl);
        CHECK("such a controller is not kept", !rdbt_offer(&long_dev));
    }

    /* A close that fails leaves the pipe unused. */
    up();
    close_fails = 1;
    queue(&r, RDBT_OP_UNCONFIG, 0, 0, 0, 0);
    rdbt_service();
    queue(&c, RDBT_OP_XFER, pipe_in, buf, 8, RDBT_F_IN);
    rdbt_service();
    CHECK("the failed close is answered", r.status == RDBT_ERROR);
    CHECK("a pipe not closed takes nothing more", c.status == RDBT_BADPARAM);
    queue(&r, RDBT_OP_SELCFG, 0, (unsigned char *)&sel, sizeof(sel), 0);
    rdbt_service();
    CHECK("and no selection over it", r.status == RDBT_ERROR);

    /* The stop begins inside a wait: the call ends at once. */
    up();
    may_wait_now = 1;
    during_wait = stop_now;
    now = 100;
    CHECK("a stop ends the wait", rdbt_vcontrol(func, out, buf, 0, 5000) == RDBT_GONE && now < 110);
    stopping = 0;
}

static void keyboard_and_mouse(void)
{
    unsigned char k[8] = { 0 }, m[4] = { 0 };
    int id, mid, i;

    fresh();
    CHECK("no report protocol", !rdbt_hid_add(1, m, 4));
    id = rdbt_hid_add(1, 0, 0);
    mid = rdbt_hid_add(2, 0, 0);
    CHECK("two ids", id && mid && id != mid);
    CHECK("the lock lights", rdbt_hid_leds() == 6);
    now = 1000;
    k[0] = 2;                           /* left shift */
    k[2] = 4;                           /* a */
    rdbt_hid_input(id, k, 8);
    CHECK("nothing before the tick", nkeys == 0);
    rdbt_tick();
    CHECK("shift then a", nkeys == 2 && keys[0].usage == 0xE1 && !keys[0].up &&
          keys[1].usage == 4 && !keys[1].up);
    now = 1499;
    rdbt_tick();
    CHECK("no repeat before 500 ms", nkeys == 2);
    now = 1500;
    rdbt_tick();
    now = 1600;
    rdbt_tick();
    CHECK("then ten a second", nkeys == 4 && keys[2].usage == 4 && !keys[3].up);
    k[2] = 1;
    rdbt_hid_input(id, k, 8);
    rdbt_tick();
    CHECK("rollover changes nothing", nkeys == 4);
    k[2] = 0;
    k[0] = 0;
    rdbt_hid_input(id, k, 8);
    now = 5000;
    rdbt_tick();
    CHECK("released, and no more repeats", nkeys == 6 && keys[4].up && keys[5].up);

    m[0] = 1; m[1] = 5; m[2] = (unsigned char)-3;
    rdbt_hid_input(mid, m, 3);
    m[0] = 0; m[1] = 0; m[2] = 0;
    rdbt_hid_input(mid, m, 3);
    rdbt_tick();
    CHECK("button, motion, release", nmoves == 2 && moves[0].down == 1 && moves[0].x == 5 &&
          moves[0].y == -3 && moves[1].up == 1);

    /* A full ring keeps the state each device ends in. */
    nkeys = 0;
    for (i = 0; i < 40; ++i) {
        k[2] = (unsigned char)(i & 1 ? 0 : 5);
        rdbt_hid_input(id, k, 8);
    }
    k[2] = 0;
    rdbt_hid_input(id, k, 8);
    rdbt_tick();
    CHECK("no key left down", nkeys && keys[nkeys - 1].up);

    k[2] = 6;
    rdbt_hid_input(id, k, 8);
    m[0] = 2;
    rdbt_hid_input(mid, m, 3);
    rdbt_tick();
    nkeys = nmoves = 0;
    rdbt_hid_remove(id);
    rdbt_hid_remove(mid);
    rdbt_tick();
    CHECK("removal releases", nkeys == 1 && keys[0].up && nmoves == 1 && moves[0].up == 2);
    CHECK("the id is free", rdbt_hid_add(1, 0, 0) == id);

    /* Another device fills the ring: a last release and a removal still come. */
    mid = rdbt_hid_add(2, 0, 0);
    k[2] = 7;
    rdbt_hid_input(id, k, 8);
    rdbt_tick();
    nkeys = 0;
    m[0] = 0; m[1] = 1;
    for (i = 0; i < RDBT_REPORTS; ++i)
        rdbt_hid_input(mid, m, 3);
    k[2] = 0;
    rdbt_hid_input(id, k, 8);
    rdbt_tick();
    CHECK("a release behind a full ring", nkeys == 1 && keys[0].up);
    for (i = 0; i < RDBT_REPORTS; ++i)
        rdbt_hid_input(mid, m, 3);
    rdbt_hid_remove(id);
    rdbt_tick();
    CHECK("a removal behind a full ring", rdbt_hid_add(1, 0, 0) == id);
    i = rdbt_hid_add(1, 0, 0);
    nkeys = 0;
    k[2] = 8;
    rdbt_hid_input(id, k, 8);
    rdbt_hid_input(i, k, 8);
    rdbt_tick();
    CHECK("each keyboard under its own number", nkeys == 2 && keys[0].kbd != keys[1].kbd);
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);      /* a FAIL line survives a crash */
    which_interface();
    claiming();
    configure();
    isochronous();
    incoming();
    order_per_pipe();
    controls();
    bulk_now();
    cancelling();
    abort_when_full();
    releasing();
    unplugging();
    ending();
    kept_and_late();
    keyboard_and_mouse();
    printf("btmod: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
