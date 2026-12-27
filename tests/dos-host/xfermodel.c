/* xfermodel.c - host model of generic USB ownership, record 0045. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuapic.h"
#include "rdcuxfer.h"

static struct rdcu_xfer_dev devices[5];
static unsigned long now, last_id, last_generation;
static unsigned drains;
static int drained = 1;

static void check(const char *name, int ok)
{
    if (ok) return;
    printf("xfermodel: FAIL %s\n", name);
    exit(1);
}

static unsigned long clock_ms(void) { return now; }

static void dev_info(unsigned long id, struct rdcu_xfer_dev *out)
{
    if (id && id <= sizeof(devices) / sizeof(devices[0])) *out = devices[id - 1];
}

static int complete(unsigned long id, unsigned long generation)
{
    last_id = id;
    last_generation = generation;
    drains++;
    return drained;
}

static const struct rdcu_xfer_ops fake = { clock_ms, dev_info, complete };
static const struct rdcu_xfer_ops no_drain_hook = { clock_ms, dev_info, NULL };

static struct rdcu_apireq req;

static int open_dev(unsigned long id, unsigned long generation, unsigned long options)
{
    req.arg0 = id;
    req.arg1 = generation;
    req.arg2 = options;
    req.retlen = 0;
    return rdcu_xfer_open(&req);
}

static unsigned long take(const char *name, unsigned id, unsigned long options)
{
    check(name, open_dev(id, devices[id - 1].generation, options) == RDCU_E_OK);
    check("handle marker", (req.retlen & RDCU_USB_HANDLE_BIT) != 0);
    return req.retlen;
}

static void ident_cases(void)
{
    struct {
        struct rdcu_usbident ident;
        unsigned char guard;
    } out;
    unsigned char saved[sizeof(out)];

    memset(&out, 0xA5, sizeof(out));
    memcpy(saved, &out, sizeof(out));
    req.arg0 = 1;
    req.buflen = 0;
    check("IDENT size query", rdcu_xfer_ident(&req, NULL) == RDCU_E_SMALL && req.retlen == 16);
    req.buflen = 15;
    check("IDENT undersize", rdcu_xfer_ident(&req, &out) == RDCU_E_SMALL && req.retlen == 16);
    check("IDENT undersize leaves buffer", memcmp(&out, saved, sizeof(out)) == 0);
    req.buflen = 16;
    check("IDENT exact", rdcu_xfer_ident(&req, &out) == RDCU_E_OK && req.retlen == 16 && out.guard == 0xA5);
    check("IDENT unowned", out.ident.generation == 1 && out.ident.flags == 3);
    check("IDENT limits and IDs", out.ident.max_transfer == 65536UL && out.ident.max_control == 4096 &&
          out.ident.vid == 0x1234 && out.ident.pid == 0x5678);
    check("IDENT no mapped buffer", rdcu_xfer_ident(&req, NULL) == RDCU_E_BADARG);
    req.arg0 = 6;
    check("IDENT missing device", rdcu_xfer_ident(&req, &out) == RDCU_E_NODEV);
}

static void admission_cases(void)
{
    struct rdcu_usbident ident;
    unsigned long handles[4], h;
    unsigned i;

    check("OPEN reserved flags", open_dev(1, 1, 1) == RDCU_E_BADARG);
    check("OPEN lease below minimum", open_dev(1, 1, 59UL << 16) == RDCU_E_BADARG);
    check("OPEN lease above maximum", open_dev(1, 1, 601UL << 16) == RDCU_E_BADARG);
    check("OPEN missing device", open_dev(6, 1, 0) == RDCU_E_NODEV);
    check("OPEN stale generation", open_dev(1, 99, 0) == RDCU_E_NODEV);
    devices[0].eligible = 0;
    check("OPEN ineligible", open_dev(1, 1, 0) == RDCU_E_DENIED);
    devices[0].eligible = 1;
    devices[0].generation = 0;
    check("OPEN generation exhaustion", open_dev(1, 0, 0) == RDCU_E_BUSY && req.retlen == 3);
    req.buflen = 16;
    check("IDENT exhausted", rdcu_xfer_ident(&req, &ident) == RDCU_E_OK &&
          ident.generation == 0 && ident.flags == 2);
    devices[0].generation = 7;
    for (i = 0; i < 4; i++) handles[i] = take("four opens", i + 1, 60UL << 16);
    check("OPEN another owner", open_dev(1, 7, 0) == RDCU_E_BUSY && req.retlen == 1);
    check("OPEN capacity", open_dev(5, 5, 0) == RDCU_E_BUSY && req.retlen == 3);
    check("CLOSE unknown handle", rdcu_xfer_close(0xFFFFFFFFUL) == RDCU_E_NODEV);
    check("CLOSE owner", rdcu_xfer_close(handles[0]) == RDCU_E_OK && drains == 0);
    check("CLOSE already revoked", rdcu_xfer_close(handles[0]) == RDCU_E_NODEV);
    check("revoked handle", rdcu_xfer_model_live(handles[0]) == RDCU_E_NODEV);
    check("OPEN draining before capacity", open_dev(1, 7, 0) == RDCU_E_BUSY && req.retlen == 2);
    check("IDENT draining", rdcu_xfer_ident(&req, &ident) == RDCU_E_OK && ident.flags == 6);
    drained = 0;
    rdcu_xfer_tick();
    check("withdraw hook identity", drains == 1 && last_id == 1 && last_generation == 7);
    check("incomplete drain", open_dev(1, 7, 0) == RDCU_E_BUSY && req.retlen == 2);
    drained = 1;
    rdcu_xfer_tick();
    h = take("OPEN after drain", 1, 0);
    check("handle never reissued", h > handles[3]);
    rdcu_xfer_stop();
    for (i = 1; i < 4; i++) check("stop revokes every owner", rdcu_xfer_model_live(handles[i]) == RDCU_E_NODEV);
    check("stop revokes newest owner", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    rdcu_xfer_tick();
}

static int lease_poll(unsigned long h)
{
    struct rdcu_apireq r = { 0 };
    r.arg0 = h;
    return rdcu_xfer_poll(&r, NULL, 1);
}

static void lease_cases(void)
{
    unsigned long h, b;

    now = 0xFFFFFF00UL;
    h = take("default lease across wrap", 1, 0);
    check("wrapped deadline is live before clock wrap", rdcu_xfer_model_live(h) == RDCU_E_OK);
    now += 59999UL;
    check("before wrapped deadline", rdcu_xfer_model_live(h) == RDCU_E_OK);
    now++;
    check("expires at wrapped deadline without worker", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    rdcu_xfer_tick();
    h = take("maximum lease", 1, 600UL << 16);
    b = take("default lease expires in worker", 2, 0);
    now += 59999UL;
    check("POLL zero renews", lease_poll(b) == RDCU_E_OK);
    now += 59999UL;
    rdcu_xfer_tick();
    check("renewal extends from current time", rdcu_xfer_model_live(b) == RDCU_E_OK);
    now++;
    rdcu_xfer_tick();
    check("worker expiry releases slot", open_dev(2, 2, 0) == RDCU_E_OK);
    check("worker expiry revokes old handle", rdcu_xfer_model_live(b) == RDCU_E_NODEV);
    now += 480000UL;
    check("long lease still live", rdcu_xfer_model_live(h) == RDCU_E_OK);
    now++;
    check("long lease does expire", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    rdcu_xfer_stop();
    rdcu_xfer_tick();

    h = take("open can detect expiry before tick", 1, 0);
    now += 60000UL;
    check("OPEN sees expired owner draining", open_dev(1, 7, 0) == RDCU_E_BUSY && req.retlen == 2);
    check("expired owner is revoked", rdcu_xfer_close(h) == RDCU_E_NODEV);
    rdcu_xfer_tick();
}

static void withdrawal_cases(void)
{
    unsigned long h, other, new_handle;
    unsigned before;

    other = take("unrelated open", 2, 0);
    h = take("open before absence", 1, 0);
    rdcu_xfer_absent(1);
    check("absence immediately revokes", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    devices[0].present = 0;
    check("absent device", open_dev(1, 7, 0) == RDCU_E_NODEV);
    devices[0].present = 1;
    devices[0].generation = 8;
    check("old generation will not reopen new presentation", open_dev(1, 7, 0) == RDCU_E_NODEV);
    new_handle = take("detached state does not own replug", 1, 0);
    before = drains;
    rdcu_xfer_tick();
    check("absence drains old generation only", drains == before + 1 && last_id == 1 && last_generation == 7 &&
          rdcu_xfer_model_live(new_handle) == RDCU_E_OK && rdcu_xfer_model_live(other) == RDCU_E_OK);

    drained = 0;
    check("refunction waits for drain", !rdcu_xfer_refunction(1));
    check("refunction revokes before drain", rdcu_xfer_model_live(new_handle) == RDCU_E_NODEV);
    check("refunction blocks new owner", open_dev(1, 8, 0) == RDCU_E_BUSY && req.retlen == 2);
    drained = 1;
    check("refunction can continue after drain", rdcu_xfer_refunction(1));
    check("refunction with no owner", rdcu_xfer_refunction(1));
    check("refunction leaves unrelated owner", rdcu_xfer_model_live(other) == RDCU_E_OK);

    h = take("open before missed notice", 1, 0);
    devices[0].generation = 9;
    check("handle checks presentation", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    h = take("open before eligibility changes", 1, 0);
    devices[0].eligible = 0;
    check("handle checks eligibility", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    devices[0].eligible = 1;
    rdcu_xfer_stop();
    rdcu_xfer_tick();
}

static unsigned char xfer_pool[256 * 1024];
static const unsigned char descriptors[] = {
    9, 2, 83, 0, 1, 1, 0, 0x80, 25,
    9, 4, 3, 0, 7, 0xff, 0, 0, 0,
    7, 5, 0x81, 2, 64, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0,
    7, 5, 0x83, 1, 64, 0, 0,
    7, 5, 0x84, 3, 64, 0, 1,
    7, 5, 0x85, 2, 64, 0, 0,
    7, 5, 0x86, 2, 64, 0, 0,
    7, 5, 0x87, 2, 64, 0, 0,
    9, 4, 3, 1, 1, 0xff, 0, 0, 0,
    7, 5, 0x88, 2, 64, 0, 0
};
static unsigned char fake_domain[2], fake_pipes[256];
static unsigned last_slot, opens, resets, closes, submits, cancels, pipe_cancels, copy_pauses;
static unsigned char other_configs[5];
static unsigned short open_status;
static unsigned long open_delay, reset_delay, revoke_handle, cancel_on_open;
static void *invalid_pipe;
static int cancel(unsigned long h, unsigned long t);
static int limit_bulk, split_domain, refuse_submit, cancel_one_ok = 1;
static int track, check_zero;
static unsigned attempts, accepted, accept_limit, active_count;
static unsigned accepted_slots[32], attempted_slots[32];
static unsigned char active_slots[RDCU_XFER_SLOTS];
static unsigned marked_slot;
static void notice(unsigned n, unsigned short status, unsigned long actual, int kept);
static unsigned char *accepted_data[32];
static unsigned short submit_error, reset_error;
static unsigned char *submitted_buf;
static unsigned long submitted_dma, submitted_length;
static unsigned char setup_seen[8];

static void copy_pause(void) { copy_pauses++; }

static int config(unsigned long id, unsigned long generation, struct rdcu_xfer_config *c)
{
    c->data = descriptors;
    c->length = sizeof(descriptors);
    c->sg_max = 0;
    c->domain = &fake_domain[(limit_bulk || split_domain) && id == 2];
    c->configurations = 2;
    c->qualifier = 1;
    c->other_configurations = &other_configs[id - 1];
    c->limited_bulk = (unsigned char)limit_bulk;
    c->queue_ok = devices[id - 1].queue_ok;
    return devices[id - 1].generation == generation;
}

static unsigned short pipe_open(unsigned long id, unsigned long generation,
                                const unsigned char *ep, void **pipe)
{
    (void)id;
    (void)generation;
    opens++;
    now += open_delay;
    open_delay = 0;
    if (cancel_on_open) check("cancel inside open", cancel(revoke_handle, cancel_on_open) == RDCU_E_OK);
    else if (revoke_handle) check("close inside open", rdcu_xfer_close(revoke_handle) == RDCU_E_OK);
    cancel_on_open = revoke_handle = 0;
    if (open_status) return open_status;
    *pipe = &fake_pipes[ep ? ep[2] : 0];
    return RDCU_E_OK;
}

static unsigned short pipe_reset(void *pipe, const void *domain)
{
    (void)domain;
    check("reset uses data pipe", pipe != &fake_pipes[0]);
    resets++;
    now += reset_delay;
    reset_delay = 0;
    return reset_error;
}

static int pipe_close(void *pipe, const void *domain)
{
    (void)domain;
    check("close uses live data pipe", pipe != &fake_pipes[0] && pipe != invalid_pipe);
    closes++;
    return 1;
}

static unsigned short submit(void *pipe, unsigned slot, const void *domain,
                             void *data, unsigned long dma, unsigned long n, unsigned long sg_max, int in,
                             const unsigned char *setup)
{
    (void)domain;
    (void)sg_max;
    check("default pipe uses setup only", (pipe == &fake_pipes[0]) == (setup != NULL));
    if (setup) {
        memcpy(setup_seen, setup, 8);
        check("setup agrees with direction", !!(setup[0] & 128) == in);
    }
    check("bounce fits DMA boundary", !(dma & 4095) && (dma & 65535UL) + n <= 65536UL);
    check("DMA mapping is from reservation", !n || (unsigned char *)data == xfer_pool + dma - 0x110000UL);
    submits++;
    if (track) {
        const unsigned char *bytes = data;
        unsigned long i;
        check("tracked attempt fits log", attempts < 32);
        attempted_slots[attempts++] = slot;
        if (submit_error) return submit_error;
        if (active_count == accept_limit) return RDCU_E_BUSY;
        check("only a free fake slot can be accepted", !active_slots[slot] && accepted < 32);
        if (check_zero) {
            check("benchmark OUT direction", !in);
            for (i = 0; i < n; i++) check("benchmark OUT slot is zero", bytes[i] == 0);
        }
        active_slots[slot] = 1;
        active_count++;
        accepted_slots[accepted] = slot;
        accepted_data[accepted++] = data;
    }
    if (refuse_submit) return RDCU_E_BUSY;
    last_slot = slot;
    submitted_buf = data;
    submitted_dma = dma;
    submitted_length = n;
    return RDCU_E_OK;
}

static int cancel_one(void *pipe, unsigned slot)
{
    (void)pipe;
    cancels++;
    if (track && cancel_one_ok) {
        check("cancel-one targets an accepted slot", active_slots[slot]);
        marked_slot = slot;
    }
    return cancel_one_ok;
}

static void cancel_pipe(void *pipe)
{
    (void)pipe;
    pipe_cancels++;
}

static const struct rdcu_xfer_io fake_io = {
    config, pipe_open, pipe_reset, pipe_close, submit, cancel_one, cancel_pipe
};

static int start(unsigned fn, unsigned long h, unsigned long a, unsigned long b,
                 unsigned long n, const void *data)
{
    req.fn = (unsigned short)fn;
    req.arg0 = h;
    req.arg1 = a;
    req.arg2 = b;
    req.buflen = n;
    req.retlen = 0;
    return rdcu_xfer_start(&req, data);
}

static unsigned long begin(unsigned fn, unsigned long h, unsigned long a,
                           unsigned long b, unsigned long n, const void *data)
{
    int status = start(fn, h, a, b, n, data);
    if (status != RDCU_E_OK)
        printf("start: fn=%x handle=%lx arg1=%lx size=%lu status=%d retlen=%lu\n",
               fn, h, a, n, status, req.retlen);
    check("start admits ticket", status == RDCU_E_OK && req.retlen);
    return req.retlen;
}

static int poll(unsigned long h, unsigned long t, unsigned long len, void *data,
                int large, int bounded)
{
    req.arg0 = h;
    req.arg1 = t;
    req.arg2 = large ? RDCU_USB_POLL_LARGE : 0;
    req.buflen = len;
    req.retlen = 0;
    return rdcu_xfer_poll(&req, data, bounded);
}

static int cancel(unsigned long h, unsigned long t)
{
    req.arg0 = h;
    req.arg1 = t;
    return rdcu_xfer_cancel(&req);
}

static void ctl_bad(unsigned long h, unsigned long a, unsigned b, unsigned n)
{
    check("malformed control setup", start(RDCU_FN_USB_CONTROL, h, a, b, n, xfer_pool) == RDCU_E_BADARG);
}

static void transfer_cases(void)
{
    static const struct {
        unsigned long setup;
        unsigned index, length;
    } allowed[] = {
        {0x0080, 0, 2}, {0x0081, 3, 2}, {0x0082, 0x81, 2},
        {0x02010680UL, 0, 9}, {0x03000680UL, 0, 4}, {0x03010680UL, 0x409, 32},
        {0x06000680UL, 0, 10},
        {0x0880, 0, 1}, {0x0a81, 3, 1},
    };
    unsigned long h, t, s, ready, pending, dma;
    unsigned char data[700];
    unsigned i, before;

    rdcu_xfer_copy_yield(copy_pause);
    rdcu_xfer_pool(&fake_io, NULL, 0, 0);
    h = take("transfer owner", 1, 0);
    check("unavailable reservation", start(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 4);
    rdcu_xfer_pool(&fake_io, xfer_pool, 0x110000UL, sizeof(xfer_pool));
    check("other alternate is inactive", start(RDCU_FN_USB_XFER, h, 0x88, 0, 1, NULL) == RDCU_E_BADARG);
    check("missing endpoint", start(RDCU_FN_USB_XFER, h, 0x89, 0, 1, NULL) == RDCU_E_BADARG);
    check("isochronous XFER", start(RDCU_FN_USB_XFER, h, 0x83, 0, 1, NULL) == RDCU_E_UNSUPPORTED);
    check("isochronous READQ", start(RDCU_FN_USB_READQ, h, 0x83, 0, 1, NULL) == RDCU_E_UNSUPPORTED);
    check("isochronous RESET", start(RDCU_FN_USB_RESETEP, h, 0x83, 0, 0, NULL) == RDCU_E_UNSUPPORTED);
    check("isochronous BENCH", start(RDCU_FN_USB_BENCH, h, 0x83, 0, 0, NULL) == RDCU_E_UNSUPPORTED);

    ctl_bad(h, 0x0080, 0, 1);
    ctl_bad(h, 0x0080, 1, 2);
    ctl_bad(h, 0x00010080UL, 0, 2);
    ctl_bad(h, 0x0082, 0x183, 2);
    ctl_bad(h, 0x0081, 4, 2);
    ctl_bad(h, 0x0081, 0x103, 2);
    ctl_bad(h, 0x01010680UL, 0, 18);
    ctl_bad(h, 0x01000680UL, 1, 18);
    ctl_bad(h, 0x02020680UL, 0, 18);
    ctl_bad(h, 0x02000680UL, 1, 18);
    ctl_bad(h, 0x03000680UL, 0x409, 18);
    ctl_bad(h, 0x03010680UL, 0, 18);
    ctl_bad(h, 0x06010680UL, 0, 18);
    ctl_bad(h, 0x07020680UL, 0, 18);
    ctl_bad(h, 0x00010880UL, 0, 1);
    ctl_bad(h, 0x0881, 3, 1);
    ctl_bad(h, 0x0880, 1, 1);
    ctl_bad(h, 0x0880, 0, 2);
    ctl_bad(h, 0x0a81, 0x103, 1);
    ctl_bad(h, 0x0a80, 0, 1);
    ctl_bad(h, 0x0a81, 3, 2);
    ctl_bad(h, 0x0a01, 3, 1);
    check("standard configuration writes denied", start(RDCU_FN_USB_CONTROL, h, 0x0900, 0, 0, NULL) == RDCU_E_DENIED);

    t = begin(RDCU_FN_USB_CONTROL, h, 0x01000680UL, 0, 18, NULL);
    check("control capacity", start(RDCU_FN_USB_CONTROL, h, 0x0880, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 3);
    check("before worker pending", poll(h, t, 0, NULL, 0, 0) == RDCU_E_PENDING);
    check("nothing opened at start", opens == 0);
    refuse_submit = 1;
    rdcu_xfer_tick();
    check("core refusal stays pending", poll(h, t, 0, NULL, 0, 0) == RDCU_E_PENDING);
    refuse_submit = 0;
    rdcu_xfer_tick();
    check("setup bytes", setup_seen[0] == 0x80 && setup_seen[1] == 6 &&
          setup_seen[2] == 0 && setup_seen[3] == 1 && setup_seen[6] == 18);
    memset(submitted_buf, 0xa1, 7);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 7, 0);
    check("completion survives cancellation", cancel(h, t) == RDCU_E_OK);
    check("short SMALL preserves", poll(h, t, 6, data, 0, 1) == RDCU_E_SMALL && req.retlen == 7);
    check("short copy", poll(h, t, sizeof(data), data, 0, 1) == RDCU_E_OK &&
          req.retlen == 7 && data[6] == 0xa1);
    check("ticket consumed once", poll(h, t, sizeof(data), data, 0, 0) == RDCU_E_BADARG);
    for (i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++) {
        s = begin(RDCU_FN_USB_CONTROL, h, allowed[i].setup, allowed[i].index, allowed[i].length, NULL);
        rdcu_xfer_tick();
        check("allowed standard setup reached EP0", setup_seen[4] == (unsigned char)allowed[i].index &&
              setup_seen[6] == allowed[i].length);
        rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
        check("allowed standard result", poll(h, s, 0, NULL, 0, 1) == RDCU_E_OK);
    }
    s = begin(RDCU_FN_USB_CONTROL, h, 0x0880, 0, 1, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_IO, 1, 0);
    check("core failure carries no count", poll(h, s, 0, NULL, 0, 1) == RDCU_E_IO && req.retlen == 0);

    memset(data, 0x85, sizeof(data));
    s = begin(RDCU_FN_USB_CONTROL, h, 0x32125521UL, 0x1203, 16, data);
    check("tickets never reissued", s > t);
    memset(data, 0, sizeof(data));
    rdcu_xfer_tick();
    check("class OUT copied at admission", submitted_buf[15] == 0x85 &&
          setup_seen[4] == 3 && setup_seen[5] == 0x12);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 16, 0);
    check("OUT moves bytes without poll buffer", poll(h, s, 0, NULL, 0, 1) == RDCU_E_OK && req.retlen == 16);

    t = begin(RDCU_FN_USB_CONTROL, h, 0x56c2, 0x81, 1, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("zero control IN", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK && req.retlen == 0);

    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 700, NULL);
    rdcu_xfer_tick();
    memset(submitted_buf, 0x76, 700);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 700, 0);
    check("SMALL precedes bounded copy", poll(h, t, 699, data, 0, 1) == RDCU_E_SMALL && req.retlen == 700);
    check("large requires opt-in", poll(h, t, 700, data, 0, 0) == RDCU_E_BUSY && req.retlen == 5);
    check("opt-in needs worker context", poll(h, t, 700, data, 1, 1) == RDCU_E_BUSY && req.retlen == 5);
    check("opt-in large result", poll(h, t, 700, data, 1, 0) == RDCU_E_OK &&
          req.retlen == 700 && data[699] == 0x76 && copy_pauses == 1);
    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 512, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 512, 0);
    check("bounded 512 exactly", poll(h, t, 512, data, 0, 1) == RDCU_E_OK && req.retlen == 512 && copy_pauses == 1);

    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    check("outstanding blocks reset", start(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL) == RDCU_E_BUSY && req.retlen == 3);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_USBSTALL, 1, 0);
    check("STALL returns no data", poll(h, t, 0, NULL, 0, 0) == RDCU_E_USBSTALL && req.retlen == 0);
    check("halt prohibits next transfer", start(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL) == RDCU_E_USBSTALL);
    t = begin(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL);
    check("reset waits for worker", resets == 0);
    rdcu_xfer_tick();
    check("reset completes in worker", resets == 1 && poll(h, t, 0, NULL, 0, 0) == RDCU_E_OK);

    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    before = submits;
    check("cancel software", cancel(h, t) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("cancel software result", poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL && submits == before);

    now = 0xfffffffeUL;
    t = begin(RDCU_FN_USB_XFER, h, 0x81, 3, 1, NULL);
    rdcu_xfer_tick();
    now = 0;
    rdcu_xfer_tick();
    check("deadline wraps", poll(h, t, 0, NULL, 0, 1) == RDCU_E_PENDING);
    now = 1;
    rdcu_xfer_tick();
    i = last_slot;
    check("timeout arranged single cancellation", cancels == 1 &&
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);
    check("collected timeout still charges pipe", start(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 2);
    rdcu_xfer_complete(i, RDCU_E_OK, 1, 0);
    rdcu_xfer_tick();
    t = begin(RDCU_FN_USB_XFER, h, 0x81, 1, 1, NULL);
    rdcu_xfer_tick();
    now = 2;
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    rdcu_xfer_tick();
    check("published completion beats deadline", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);

    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    rdcu_xfer_tick();
    cancel_one_ok = 0;
    now += 4999;
    rdcu_xfer_tick();
    check("default transfer deadline still running", poll(h, t, 0, NULL, 0, 1) == RDCU_E_PENDING);
    now++;
    rdcu_xfer_tick();
    check("default deadline falls back to pipe cancel", pipe_cancels == 1 &&
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);
    rdcu_xfer_complete(last_slot, RDCU_E_XFERCANCEL, 0, 0);
    rdcu_xfer_tick();
    cancel_one_ok = 1;
    t = begin(RDCU_FN_USB_XFER, h, 0x86, 1, 4, NULL);
    rdcu_xfer_tick();
    now++;
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 1, 1);
    check("uncollected kept timeout becomes IO", poll(h, t, 0, NULL, 0, 1) == RDCU_E_IO);
    t = begin(RDCU_FN_USB_XFER, h, 0x85, 1, 4, NULL);
    rdcu_xfer_tick();
    now++;
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 1, 0);
    check("ordinary callback preserves published timeout", poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);
    t = begin(RDCU_FN_USB_XFER, h, 0x85, 0, 4, NULL);
    rdcu_xfer_tick();
    check("request cancellation of an active ticket", cancel(h, t) == RDCU_E_OK);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 1, 0);
    check("late successful callback preserves arranged cancellation", poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);

    ready = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    rdcu_xfer_tick();
    *submitted_buf = 17;
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 1, 0);
    t = begin(RDCU_FN_USB_XFER, h, 2, 0, 0, NULL);
    rdcu_xfer_tick();
    check("zero OUT has no DMA payload", !submitted_buf && !submitted_length);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    pending = begin(RDCU_FN_USB_XFER, h, 0x85, 0, 1, NULL);
    rdcu_xfer_tick();
    i = last_slot;
    rdcu_xfer_absent(1);
    devices[0].generation++;
    s = take("new presentation independent", 1, 0);
    rdcu_xfer_complete(i, RDCU_E_OK, 1, 0);
    check("unplug discards pending", poll(h, pending, 0, NULL, 0, 1) == RDCU_E_NODEV);
    check("unplug discards ready OUT", poll(h, t, 0, NULL, 0, 1) == RDCU_E_NODEV);
    check("unplug lease cannot renew", poll(h, 0, 0, NULL, 0, 1) == RDCU_E_NODEV);
    check("detached SMALL preserved", poll(h, ready, 0, NULL, 0, 1) == RDCU_E_SMALL && req.retlen == 1);
    check("detached copy", poll(h, ready, 1, data, 0, 1) == RDCU_E_OK && data[0] == 17);
    check("detached final ticket gone", poll(h, ready, 1, data, 0, 1) == RDCU_E_NODEV);
    rdcu_xfer_tick();

    t = begin(RDCU_FN_USB_XFER, s, 0x81, 0, 512, NULL);
    rdcu_xfer_tick();
    dma = submitted_dma;
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 512, 1);
    check("kept result is IO", poll(s, t, 0, NULL, 0, 1) == RDCU_E_IO && req.retlen == 0);
    check("kept pipe cannot be reused", start(RDCU_FN_USB_RESETEP, s, 0x81, 0, 0, NULL) == RDCU_E_BUSY && req.retlen == 2);
    t = begin(RDCU_FN_USB_XFER, s, 0x85, 0, 512, NULL);
    rdcu_xfer_tick();
    check("kept DMA cannot be reused", submitted_dma != dma);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("zero data IN success", poll(s, t, 0, NULL, 0, 1) == RDCU_E_OK && req.retlen == 0);
    rdcu_xfer_stop();
    rdcu_xfer_tick();

    for (i = 0; i < 2; i++) {
        h = take("open for detached lease and close", 1, 0);
        t = begin(RDCU_FN_USB_XFER, h, 0x86, 0, 1, NULL);
        rdcu_xfer_tick();
        rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
        rdcu_xfer_absent(1);
        devices[0].generation++;
        if (i == 0) check("detached can close", rdcu_xfer_close(h) == RDCU_E_OK);
        else now += 60000UL;
        check("detached close or lease revokes result", poll(h, t, 0, NULL, 0, 1) == RDCU_E_NODEV);
        rdcu_xfer_tick();
    }
    rdcu_xfer_copy_yield(NULL);
}

static void wait_cases(void)
{
    unsigned long h, other, t;
    unsigned before;

    h = take("open that parks before submission", 1, 0);
    before = submits;
    open_delay = 2;
    t = begin(RDCU_FN_USB_XFER, h, 2, 1, 0, NULL);
    rdcu_xfer_tick();
    check("pipe open cannot submit after deadline", submits == before &&
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);

    revoke_handle = h;
    cancel_on_open = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    t = cancel_on_open;
    rdcu_xfer_tick();
    check("pipe open cannot submit cancelled ticket", submits == before &&
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);

    before = resets;
    revoke_handle = h;
    (void)begin(RDCU_FN_USB_RESETEP, h, 0x85, 0, 0, NULL);
    rdcu_xfer_tick();
    check("pipe open cannot reset revoked owner", resets == before);
    before = closes;
    rdcu_xfer_tick();
    check("successful open during revocation still drains", closes == before + 3);

    h = take("reopen after withdrawal", 1, 0);
    reset_delay = 2;
    t = begin(RDCU_FN_USB_RESETEP, h, 2, 1, 0, NULL);
    rdcu_xfer_tick();
    check("reset wait resamples deadline", poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);

    other = take("later owner in same pass", 2, 0);
    t = begin(RDCU_FN_USB_RESETEP, other, 0x81, 0, 0, NULL);
    rdcu_xfer_tick();
    check("later owner has a pipe ready for immediate submission", poll(other, t, 0, NULL, 0, 1) == RDCU_E_OK);
    open_delay = 2;
    (void)begin(RDCU_FN_USB_RESETEP, h, 0x85, 0, 0, NULL);
    t = begin(RDCU_FN_USB_XFER, other, 0x81, 1, 1, NULL);
    before = submits;
    rdcu_xfer_tick();
    check("earlier owner wait cannot age later owner past deadline", submits == before &&
          poll(other, t, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);
    rdcu_xfer_stop();
    rdcu_xfer_tick();
}

static void reset_and_qualifier_cases(void)
{
    unsigned long h, t;
    unsigned before;
    unsigned char data[10];
    static const unsigned char qualifier[] = {10, 6, 0, 2, 0, 0, 0, 64, 3, 0};

    h = take("port reset owner", 1, 0);
    ctl_bad(h, 0x07000680UL, 0, 9);
    t = begin(RDCU_FN_USB_CONTROL, h, 0x06000680UL, 0, 10, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_USBSTALL, 0, 0);
    check("qualifier refused by device", poll(h, t, 0, NULL, 0, 1) == RDCU_E_USBSTALL);
    ctl_bad(h, 0x07000680UL, 0, 9);
    t = begin(RDCU_FN_USB_CONTROL, h, 0x06000680UL, 0, 10, NULL);
    rdcu_xfer_tick();
    memcpy(submitted_buf, qualifier, sizeof(qualifier));
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 9, 0);
    check("short qualifier delivered", poll(h, t, 10, data, 0, 1) == RDCU_E_OK);
    ctl_bad(h, 0x07000680UL, 0, 9);
    t = begin(RDCU_FN_USB_CONTROL, h, 0x06000680UL, 0, 10, NULL);
    rdcu_xfer_tick();
    memcpy(submitted_buf, qualifier, sizeof(qualifier));
    submitted_buf[1] = 7;
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 10, 0);
    check("malformed qualifier delivered without updating cache", poll(h, t, 10, data, 0, 1) == RDCU_E_OK);
    ctl_bad(h, 0x07000680UL, 0, 9);
    t = begin(RDCU_FN_USB_CONTROL, h, 0x06000680UL, 0, 10, NULL);
    rdcu_xfer_tick();
    memcpy(submitted_buf, qualifier, sizeof(qualifier));
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 10, 0);
    check("full qualifier delivered", poll(h, t, 10, data, 0, 1) == RDCU_E_OK);
    ctl_bad(h, 0x07030680UL, 0, 9);
    t = begin(RDCU_FN_USB_CONTROL, h, 0x07020680UL, 0, 9, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("other-speed count exceeds current-speed count", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);

    (void)begin(RDCU_FN_USB_XFER, h, 2, 0, 0, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_reset_begin(1);
    check("reset Begin revokes old handle", rdcu_xfer_model_live(h) == RDCU_E_NODEV);
    rdcu_xfer_complete(last_slot, RDCU_E_XFERCANCEL, 0, 0);
    invalid_pipe = &fake_pipes[2];        /* the core closed it before Restore */
    rdcu_xfer_tick();
    invalid_pipe = NULL;
    h = take("fresh owner after reset End", 1, 0);
    before = opens;
    t = begin(RDCU_FN_USB_XFER, h, 2, 0, 0, NULL);
    rdcu_xfer_tick();
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("new owner reopens on demand", opens == before + 1 && poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    rdcu_xfer_stop();
    rdcu_xfer_tick();
}

static void stuck_cases(void)
{
    unsigned long h, t, dma[4];
    unsigned slots[4], i;

    rdcu_xfer_pool(&fake_io, xfer_pool, 0x110000UL, sizeof(xfer_pool));
    for (i = 0; i < 4; i++) {
        h = take("owner on stuck controller", i + 1, 0);
        (void)begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
        rdcu_xfer_tick();
        slots[i] = last_slot;
        dma[i] = submitted_dma;
        rdcu_xfer_absent(i + 1);
    }
    rdcu_xfer_keep_domain(&fake_domain[0]);
    rdcu_xfer_tick();
    limit_bulk = 1;
    h = take("stuck controller leaves owner slots for other controller", 2, 0);
    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    rdcu_xfer_tick();
    for (i = 0; i < 4; i++) {
        check("stuck transfer slot and DMA stay pinned", last_slot != slots[i] && submitted_dma != dma[i]);
        rdcu_xfer_complete(slots[i], RDCU_E_IO, 0, 1);
    }
    check("late kept notice leaves new owner's transfer in flight", poll(h, t, 0, NULL, 0, 1) == RDCU_E_PENDING);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("new owner collects its own ticket", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    rdcu_xfer_stop();
    rdcu_xfer_tick();
    limit_bulk = 0;
}

static void keep_after_completion(void)
{
    unsigned long h, t, replacement, dma, probe, queued_dma;
    unsigned slot;

    split_domain = 1;
    rdcu_xfer_pool(&fake_io, xfer_pool, 0x110000UL, sizeof(xfer_pool));
    h = take("control owner before unproven stop", 1, 0);
    t = begin(RDCU_FN_USB_CONTROL, h, 0x0880, 0, 1, NULL);
    rdcu_xfer_tick();
    slot = last_slot;
    dma = submitted_dma;
    rdcu_xfer_complete(slot, RDCU_E_OK, 1, 0);
    probe = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    rdcu_xfer_tick();
    queued_dma = submitted_dma;
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("a collected transfer releases its DMA charge", poll(h, probe, 0, NULL, 0, 1) == RDCU_E_OK);
    (void)begin(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL);
    rdcu_xfer_keep_domain(&fake_domain[0]);
    check("callback before DMA keep loses its successful result", poll(h, t, 0, NULL, 0, 1) == RDCU_E_IO);
    check("close after DMA keep", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();

    replacement = take("other controller after DMA keep", 2, 0);
    t = begin(RDCU_FN_USB_XFER, replacement, 0x81, 0, 1, NULL);
    rdcu_xfer_tick();
    check("retired callback leaves its slot and bounce pinned", last_slot != slot && submitted_dma != dma);
    check("the new software-only ticket did not keep the prior charge", submitted_dma == queued_dma);
    rdcu_xfer_complete(last_slot, RDCU_E_OK, 0, 0);
    check("other controller remains usable", poll(replacement, t, 0, NULL, 0, 1) == RDCU_E_OK);
    check("other controller owner closes", rdcu_xfer_close(replacement) == RDCU_E_OK);
    rdcu_xfer_tick();
    split_domain = 0;
}

static unsigned long copying_handle, replacement_handle;

static void replace_during_copy(void)
{
    rdcu_xfer_copy_yield(NULL);
    check("yield can revoke the original claim", rdcu_xfer_close(copying_handle) == RDCU_E_OK);
    rdcu_xfer_tick();
    replacement_handle = take("yield can expose a different handle in that slot", 1, 0);
}

static void copy_handle_case(void)
{
    struct rdcu_apireq r = { 0 };
    static unsigned char data[513];

    copying_handle = take("owner before OUT copy", 1, 0);
    r.fn = RDCU_FN_USB_XFER;
    r.arg0 = copying_handle;
    r.arg1 = 2;
    r.buflen = sizeof(data);
    rdcu_xfer_copy_yield(replace_during_copy);
    check("copy must not publish a ticket for a replacement handle",
          rdcu_xfer_start(&r, data) == RDCU_E_NODEV && !r.retlen &&
          replacement_handle != copying_handle);
    check("replacement handle remains valid", rdcu_xfer_close(replacement_handle) == RDCU_E_OK);
    rdcu_xfer_tick();
}

static void capacity_cases(void)
{
    static const unsigned ep[] = {0x81, 0x02, 0x85, 0x86};
    unsigned long h, other, t, waiting, refused[4];
    unsigned i;

    limit_bulk = 1;
    h = take("limited controller owner", 1, 0);
    open_status = RDCU_E_IO;
    for (i = 0; i < 4; i++) {
        refused[i] = begin(RDCU_FN_USB_RESETEP, h, ep[i], 0, 0, NULL);
        rdcu_xfer_tick();
    }
    other = take("owner after four refused opens", 3, 0);
    t = begin(RDCU_FN_USB_RESETEP, other, 0x87, 0, 0, NULL);
    rdcu_xfer_tick();
    check("failed pipe opens leave quota and preserve results",
          poll(other, t, 0, NULL, 0, 1) == RDCU_E_IO);
    for (i = 0; i < 4; i++)
        check("terminal open refusal collectable", poll(h, refused[i], 0, NULL, 0, 1) == RDCU_E_IO);
    check("temporary owner closes", rdcu_xfer_close(other) == RDCU_E_OK);
    rdcu_xfer_tick();
    open_status = RDCU_E_OK;
    for (i = 0; i < 4; i++)
        refused[i] = begin(RDCU_FN_USB_RESETEP, h, ep[i], 0, 0, NULL);
    waiting = begin(RDCU_FN_USB_RESETEP, h, 0x87, 0, 0, NULL);
    rdcu_xfer_tick();
    for (i = 0; i < 4; i++)
        check("bulk pipe retained after completion", poll(h, refused[i], 0, NULL, 0, 0) == RDCU_E_OK);
    check("worker rechecks quota before a fifth queued pipe opens",
          poll(h, waiting, 0, NULL, 0, 1) == RDCU_E_BUSY && req.retlen == 6);
    other = take("second owner same controller", 3, 0);
    check("fifth bulk pipe refused across owners", start(RDCU_FN_USB_XFER, other, 0x87, 0, 5, NULL) == RDCU_E_BUSY && req.retlen == 6);
    check("close defers bulk pipe release", rdcu_xfer_close(h) == RDCU_E_OK &&
          start(RDCU_FN_USB_XFER, other, 0x87, 0, 5, NULL) == RDCU_E_BUSY && req.retlen == 6);
    h = take("fresh controller capacity", 2, 0);
    t = begin(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL);
    rdcu_xfer_tick();
    check("separate controller", poll(h, t, 0, NULL, 0, 0) == RDCU_E_OK);
    t = begin(RDCU_FN_USB_XFER, other, 0x87, 0, 5, NULL);
    check("close returned controller capacity", cancel(other, t) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("queued cancel collects", poll(other, t, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);

    rdcu_xfer_stop();
    rdcu_xfer_tick();
    rdcu_xfer_pool(&fake_io, xfer_pool, 0x110000UL, 192UL * 1024);
    h = take("reserve owner", 1, 0);
    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 65536UL, NULL);
    check("accounting plus physical boundary rejects another 64KB",
          start(RDCU_FN_USB_XFER, h, 0x85, 0, 65536UL, NULL) == RDCU_E_BUSY && req.retlen == 4);
    check("cancel reserved buffer", cancel(h, t) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("completed unread buffer still charged",
          start(RDCU_FN_USB_XFER, h, 0x85, 0, 65536UL, NULL) == RDCU_E_BUSY && req.retlen == 4);
    check("collection returns charge", poll(h, t, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    t = begin(RDCU_FN_USB_XFER, h, 0x85, 0, 65536UL, NULL);
    check("cancel final reservation", cancel(h, t) == RDCU_E_OK);
    rdcu_xfer_stop();
    rdcu_xfer_tick();
    limit_bulk = 0;
    rdcu_xfer_pool(&fake_io, xfer_pool, 0x110000UL, 10UL * 4096);
    h = take("fragmented reservation owner", 1, 0);
    {
        unsigned long held[4];
        static unsigned char out[4096];

        for (i = 0; i < 4; i++)
            held[i] = begin(RDCU_FN_USB_XFER, h, ep[i], 0, sizeof(out), out);
        refuse_submit = 1;
        check("cancel alternating blocks", cancel(h, held[0]) == RDCU_E_OK &&
              cancel(h, held[2]) == RDCU_E_OK);
        rdcu_xfer_tick();
        check("release alternating blocks", poll(h, held[0], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL &&
              poll(h, held[2], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
        check("fragmentation cannot fit contiguous DMA",
              start(RDCU_FN_USB_XFER, h, 0x87, 0, 8192, NULL) == RDCU_E_BUSY && req.retlen == 4);
        check("cancel intervening block", cancel(h, held[1]) == RDCU_E_OK);
        rdcu_xfer_tick();
        check("release intervening block", poll(h, held[1], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
        (void)begin(RDCU_FN_USB_XFER, h, 0x87, 0, 8192, NULL);
        refuse_submit = 0;
    }
    rdcu_xfer_stop();
    rdcu_xfer_tick();
    rdcu_xfer_pool(NULL, NULL, 0, 0);
}


static void tracking(unsigned limit)
{
    check("last fake transfers retired", !active_count);
    attempts = accepted = 0;
    accept_limit = limit;
    track = 1;
}

static void notice(unsigned n, unsigned short status, unsigned long actual, int kept)
{
    unsigned slot = accepted_slots[n];
    check("notice retires exactly one accepted transfer", n < accepted && active_slots[slot]);
    active_slots[slot] = 0;
    active_count--;
    rdcu_xfer_complete(slot, status, actual, kept);
}

static void model_pool(unsigned long bytes)
{
    rdcu_xfer_pool(&fake_io, xfer_pool, 0x110000UL, bytes);
}

static void periodic_cases(void)
{
    unsigned long h, other, third, separate, a, b, c, d;
    unsigned before;

    model_pool(sizeof(xfer_pool));
    split_domain = 1;
    h = take("interrupt owner", 1, 0);
    other = take("second interrupt owner", 3, 0);
    third = take("third interrupt owner", 4, 0);
    separate = take("separate interrupt controller", 2, 0);
    a = begin(RDCU_FN_USB_READQ, h, 0x84, 0, 1, NULL);
    open_status = RDCU_XFER_NOBW;
    before = submits;
    rdcu_xfer_tick();
    check("NOBW is terminal BUSY reason 6", poll(h, a, 0, NULL, 0, 1) == RDCU_E_BUSY && req.retlen == 6);
    check("NOBW never submits", submits == before);
    open_status = RDCU_E_OK;
    tracking(8);
    a = begin(RDCU_FN_USB_READQ, h, 0x84, 0, 1, NULL);
    b = begin(RDCU_FN_USB_READQ, other, 0x84, 0, 1, NULL);
    c = begin(RDCU_FN_USB_READQ, third, 0x84, 0, 1, NULL);
    d = begin(RDCU_FN_USB_READQ, separate, 0x84, 0, 1, NULL);
    rdcu_xfer_tick();
    check("two interrupt pipes per controller", accepted == 3 && active_count == 3);
    check("worker rechecks the periodic quota", poll(third, c, 0, NULL, 0, 1) == RDCU_E_BUSY && req.retlen == 6);
    check("periodic quota holds while owner drains", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("draining interrupt pipe still counts",
          start(RDCU_FN_USB_READQ, third, 0x84, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 6);
    notice(0, RDCU_E_XFERCANCEL, 0, 0);
    rdcu_xfer_tick();
    c = begin(RDCU_FN_USB_READQ, third, 0x84, 0, 1, NULL);
    rdcu_xfer_tick();
    check("retirement makes room for an interrupt pipe", accepted == 4);
    notice(1, RDCU_E_OK, 0, 0);
    notice(2, RDCU_E_OK, 0, 0);
    notice(3, RDCU_E_OK, 0, 0);
    check("interrupt results collected", poll(other, b, 0, NULL, 0, 1) == RDCU_E_OK &&
          poll(third, c, 0, NULL, 0, 1) == RDCU_E_OK &&
          poll(separate, d, 0, NULL, 0, 1) == RDCU_E_OK);
    rdcu_xfer_stop();
    rdcu_xfer_tick();
    track = split_domain = 0;
}

static void readq_cases(void)
{
    unsigned long h, t[8], next, reset;
    unsigned i, before, cancel_before;
    unsigned char data[8];

    model_pool(sizeof(xfer_pool));
    h = take("read queue owner", 1, 0);
    check("READQ rejects an OUT endpoint",
          start(RDCU_FN_USB_READQ, h, 0x02, 0, 8, data) == RDCU_E_BADARG);
    tracking(2);
    for (i = 0; i < 8; i++) t[i] = begin(RDCU_FN_USB_READQ, h, 0x81, i == 4 ? 1 : 0, sizeof(data), NULL);
    check("read demand bound across endpoints",
          start(RDCU_FN_USB_READQ, h, 0x85, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 3);
    check("single and reset must wait behind queued reads",
          start(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 3 &&
          start(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL) == RDCU_E_BUSY && req.retlen == 3);
    rdcu_xfer_tick();
    check("two accepted and next refused", attempts == 3 && accepted == 2);
    notice(1, RDCU_E_OK, 0, 0);
    check("ready later ticket cannot pass pending oldest", poll(h, t[1], 0, NULL, 0, 1) == RDCU_E_BADARG &&
          req.retlen == t[0]);
    check("completed but unread ticket is still occupied",
          start(RDCU_FN_USB_READQ, h, 0x85, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 3);
    rdcu_xfer_tick();
    check("retry only unaccepted read", attempted_slots[3] == attempted_slots[2] && accepted == 3);
    accepted_data[0][0] = 0x6b;
    notice(0, RDCU_E_OK, 1, 0);
    check("short read SMALL preserves the FIFO head", poll(h, t[0], 0, NULL, 0, 1) == RDCU_E_SMALL &&
          req.retlen == 1 && poll(h, t[1], 0, NULL, 0, 1) == RDCU_E_BADARG && req.retlen == t[0]);
    check("short retry copies own bytes", poll(h, t[0], 1, data, 0, 1) == RDCU_E_OK &&
          req.retlen == 1 && data[0] == 0x6b);
    next = begin(RDCU_FN_USB_READQ, h, 0x81, 0, sizeof(data), NULL);
    check("zero read independent of short read", poll(h, t[1], 0, NULL, 0, 1) == RDCU_E_OK && !req.retlen);
    accept_limit = 4;
    rdcu_xfer_tick();
    check("worker refills from FIFO after collection", accepted == 6 && accepted_slots[3] != accepted_slots[0]);
    notice(3, RDCU_E_USBSTALL, 0, 0);
    before = attempts;
    cancel_before = pipe_cancels;
    rdcu_xfer_tick();
    check("halt keeps older accepted reads while their notice is owed", pipe_cancels == cancel_before);
    notice(5, RDCU_E_OK, 0, 0);
    accepted_data[2][0] = 0x3a;
    notice(2, RDCU_E_OK, 1, 0);
    now++;
    rdcu_xfer_tick();
    check("halt does not reissue anything", attempts == before);
    check("halt requests cancellation of the accepted remainder", pipe_cancels == cancel_before + 1);
    notice(4, RDCU_E_XFERCANCEL, 0, 0);
    check("older accepted read keeps its own result after a later stall",
          poll(h, t[2], 1, data, 0, 1) == RDCU_E_OK && req.retlen == 1 && data[0] == 0x3a);
    check("stalled read survives in FIFO", poll(h, t[3], 0, NULL, 0, 1) == RDCU_E_USBSTALL);
    check("halt cancellation survives a later ticket deadline",
          poll(h, t[4], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("later success before pipe cancel is still cancelled", poll(h, t[5], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    for (i = 6; i < 8; i++)
        check("halt cancels software reads", poll(h, t[i], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("halt cancels the replacement", poll(h, next, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("halt blocks new reads", start(RDCU_FN_USB_READQ, h, 0x81, 0, 1, NULL) == RDCU_E_USBSTALL);
    reset = begin(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL);
    rdcu_xfer_tick();
    check("halt recovery ticket", poll(h, reset, 0, NULL, 0, 1) == RDCU_E_OK);
    check("multi model closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();

    devices[0].queue_ok = 0;
    h = take("one-active read owner", 1, 0);
    tracking(8);
    t[0] = begin(RDCU_FN_USB_READQ, h, 0x81, 1, 8, NULL);
    t[1] = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    t[2] = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    check("software read cancellation accepted", cancel(h, t[2]) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("one-active read never tests the core for a second slot", attempts == 1);
    now++;
    notice(0, RDCU_E_OK, 0, 0);
    rdcu_xfer_tick();
    check("same-pass completion beats deadline", poll(h, t[0], 0, NULL, 0, 1) == RDCU_E_OK);
    check("one-active worker fills next read", accepted == 2);
    check("mark accepted read for cancellation", cancel(h, t[1]) == RDCU_E_OK);
    rdcu_xfer_tick();
    notice(1, RDCU_E_OK, 0, 0);
    check("accepted cancellation beats later notice", poll(h, t[1], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("software cancel collected", poll(h, t[2], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("one-active model closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    devices[0].queue_ok = 1;
    track = 0;
}

static void readq_halt_case(unsigned short status, int queue_ok)
{
    unsigned long h, t[4], reset, next;
    unsigned i, before, cancel_before;
    unsigned count = queue_ok ? 4 : 2;

    model_pool(sizeof(xfer_pool));
    devices[0].queue_ok = queue_ok;
    tracking(3);
    h = take("READQ halt owner", 1, 0);
    for (i = 0; i < count; i++) t[i] = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    rdcu_xfer_tick();
    check("halt case initial queue depth", accepted == (queue_ok ? 3 : 1) &&
          attempts == (queue_ok ? 4 : 1));
    before = attempts;
    cancel_before = pipe_cancels;
    notice(0, status, 0, 0);
    rdcu_xfer_tick();
    check("failed read reports its own status", poll(h, t[0], 0, NULL, 0, 1) == status);
    if (queue_ok) {
        check("queued failure stops submissions", attempts == before);
        check("queued failure drains accepted successors", pipe_cancels == cancel_before + 1);
        notice(1, RDCU_E_XFERCANCEL, 0, 0);
        notice(2, RDCU_E_XFERCANCEL, 0, 0);
        rdcu_xfer_tick();
        for (i = 1; i < count; i++)
            check("queued failure cancels every successor",
                  poll(h, t[i], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
        check("drain does not resubmit reads", attempts == before);
        check("new read is refused with the halt status",
              start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == status);
        reset = begin(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL);
        rdcu_xfer_tick();
        check("reset clears queued failure", poll(h, reset, 0, NULL, 0, 1) == RDCU_E_OK);
        next = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    } else {
        check("one-active IO allows next submission", accepted == 2 && attempts == before + 1 &&
              pipe_cancels == cancel_before);
        next = t[1];
    }
    rdcu_xfer_tick();
    check("next read is accepted exactly once", accepted == (queue_ok ? 4 : 2) && attempts == before + 1);
    notice(accepted - 1, RDCU_E_OK, 0, 0);
    check("next read works", poll(h, next, 0, NULL, 0, 1) == RDCU_E_OK);
    check("halt case closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    devices[0].queue_ok = 1;
    track = 0;
}

static void lone_io_cases(void)
{
    unsigned long h, t;

    model_pool(sizeof(xfer_pool));
    devices[0].queue_ok = 1;
    tracking(3);
    h = take("lone IO owner", 1, 0);

    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, 8, NULL);
    rdcu_xfer_tick();
    notice(0, RDCU_E_IO, 0, 0);
    check("SINGLE reports completion IO", poll(h, t, 0, NULL, 0, 1) == RDCU_E_IO);

    submit_error = RDCU_E_IO;
    check("SINGLE completion IO leaves the pipe usable",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == RDCU_E_OK);
    t = req.retlen;
    rdcu_xfer_tick();
    check("submit refusal reports IO without acceptance",
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_IO && accepted == 1);
    submit_error = 0;

    check("submit refusal IO leaves the pipe usable",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == RDCU_E_OK);
    t = req.retlen;
    rdcu_xfer_tick();
    check("one queued read accepted after submit refusal", accepted == 2 && active_count == 1);
    notice(1, RDCU_E_IO, 0, 0);
    check("lone queued read reports IO", poll(h, t, 0, NULL, 0, 1) == RDCU_E_IO);
    check("lone queued completion halts the pipe",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == RDCU_E_IO);

    reset_error = RDCU_E_IO;
    t = begin(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL);
    rdcu_xfer_tick();
    check("failed reset reports IO", poll(h, t, 0, NULL, 0, 1) == RDCU_E_IO);
    check("failed reset preserves the halt",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == RDCU_E_IO);
    reset_error = 0;
    t = begin(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL);
    rdcu_xfer_tick();
    check("successful reset completes", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    t = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    rdcu_xfer_tick();
    notice(2, RDCU_E_OK, 0, 0);
    check("read works after a successful reset", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    check("lone IO case closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    track = 0;
}

static void readq_halt_order_case(int younger_stalls)
{
    unsigned long h, t[3], other;
    unsigned i, before = pipe_cancels;

    model_pool(sizeof(xfer_pool));
    tracking(3);
    h = take("READQ mixed halt owner", 1, 0);
    for (i = 0; i < 3; i++) t[i] = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    rdcu_xfer_tick();
    check("mixed halt starts with three accepted reads", accepted == 3);
    if (younger_stalls) {
        notice(2, RDCU_E_USBSTALL, 0, 0);
        rdcu_xfer_tick();
        check("younger STALL waits for older notice before drain", pipe_cancels == before &&
              poll(h, t[2], 0, NULL, 0, 1) == RDCU_E_BADARG && req.retlen == t[0]);
        notice(0, RDCU_E_IO, 0, 0);
    } else {
        notice(0, RDCU_E_USBSTALL, 0, 0);
        /* The raw IO arrives before the worker requests a whole-pipe cancel. */
        notice(1, RDCU_E_IO, 0, 0);
    }
    other = begin(RDCU_FN_USB_READQ, h, 0x85, 0, 8, NULL);
    rdcu_xfer_tick();
    check("mixed halt drains while another pipe submits", pipe_cancels == before + 1 && accepted == 4);
    notice(3, RDCU_E_OK, 0, 0);
    check("other pipe completes during the halt drain", poll(h, other, 0, NULL, 0, 1) == RDCU_E_OK);
    check("draining pipe refuses admission with BUSY",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == RDCU_E_BUSY && req.retlen == 2);
    notice(younger_stalls ? 1 : 2, RDCU_E_OK, 0, 0);
    check("oldest read reports its own failure", poll(h, t[0], 0, NULL, 0, 1) ==
          (younger_stalls ? RDCU_E_IO : RDCU_E_USBSTALL));
    check("middle read reports forced cancel", poll(h, t[1], 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("last read preserves its published STALL or forced cancel",
          poll(h, t[2], 0, NULL, 0, 1) == (younger_stalls ? RDCU_E_USBSTALL : RDCU_E_XFERCANCEL));
    check(younger_stalls ? "older IO moves the halt boundary and status" : "younger IO leaves the STALL halt",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) ==
          (younger_stalls ? RDCU_E_IO : RDCU_E_USBSTALL));
    check("mixed halt owner closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    track = 0;
}

static void readq_forced_io_case(int timeout)
{
    unsigned long h, first, next;
    unsigned before = cancels;

    model_pool(sizeof(xfer_pool));
    tracking(2);
    h = take("READQ forced IO owner", 1, 0);
    first = begin(RDCU_FN_USB_READQ, h, 0x81, timeout ? 1 : 0, 8, NULL);
    next = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    rdcu_xfer_tick();
    check("forced IO starts with two accepted reads", accepted == 2);
    if (timeout) now++;
    else check("DOS requests cancellation before IO", cancel(h, first) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("cancel-one requested before raw IO", cancels == before + 1 && active_count == 2);
    notice(0, RDCU_E_IO, 0, 0);
    notice(1, RDCU_E_OK, 0, 0);
    check("forced result wins on its own ticket",
          poll(h, first, 0, NULL, 0, 1) == (timeout ? RDCU_E_XFERTIMEOUT : RDCU_E_XFERCANCEL));
    check("raw IO forces the successor to cancel", poll(h, next, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
    check("raw IO still halts the pipe",
          start(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL) == RDCU_E_IO);
    check("forced IO owner closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    track = 0;
}

static void readq_overcount_case(void)
{
    unsigned long h, first, next;
    unsigned before = pipe_cancels;

    model_pool(sizeof(xfer_pool));
    tracking(1);
    h = take("READQ overcount owner", 1, 0);
    first = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    next = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 8, NULL);
    rdcu_xfer_tick();
    check("overcount has a waiting successor", accepted == 1 && attempts == 2);
    notice(0, RDCU_E_OK, 9, 0);
    check("overcount reports IO without bytes", poll(h, first, 0, NULL, 0, 1) == RDCU_E_IO && req.retlen == 0);
    rdcu_xfer_tick();
    check("overcount does not halt the queue", accepted == 2 && pipe_cancels == before);
    notice(1, RDCU_E_OK, 0, 0);
    check("successor completes after overcount", poll(h, next, 0, NULL, 0, 1) == RDCU_E_OK);
    check("overcount owner closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    track = 0;
}

static void readq_busy_case(void)
{
    unsigned long h, t;
    unsigned slot;
    unsigned char *buf;

    model_pool(2UL * 4096);
    tracking(1);
    h = take("READQ completion BUSY owner", 1, 0);
    t = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 4096, NULL);
    rdcu_xfer_tick();
    check("read accepted before BUSY completion", accepted == 1 && attempts == 1);
    slot = accepted_slots[0];
    buf = accepted_data[0];
    notice(0, RDCU_E_BUSY, 0, 0);
    rdcu_xfer_tick();
    check("accepted BUSY is terminal", poll(h, t, 0, NULL, 0, 1) == RDCU_E_BUSY);
    check("accepted BUSY is collected once", poll(h, t, 0, NULL, 0, 1) == RDCU_E_BADARG);
    rdcu_xfer_tick();
    check("accepted BUSY is never retried", attempts == 1);
    t = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 4096, NULL);
    rdcu_xfer_tick();
    check("BUSY releases the ticket and DMA charge", accepted == 2 && attempts == 2 &&
          accepted_slots[1] == slot && accepted_data[1] == buf);
    notice(1, RDCU_E_OK, 0, 0);
    check("read after BUSY completes", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    check("BUSY case closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    track = 0;
}

static void readq_cancel_one_case(unsigned kept_mask)
{
    unsigned long h, t[4], other, reuse[3], deadline = now + 100;
    unsigned i, j, before;
    unsigned cancel_before = cancels, pipe_before = pipe_cancels;

    model_pool(sizeof(xfer_pool));
    tracking(3);
    marked_slot = RDCU_XFER_SLOTS;
    h = take("READQ cancel-one owner", 1, 0);
    for (i = 0; i < (kept_mask ? 4U : 3U); i++)
        t[i] = begin(RDCU_FN_USB_READQ, h, 0x81, 100, 8, NULL);
    rdcu_xfer_tick();
    check("three accepted before cancel-one", accepted == 3 && attempts == (kept_mask ? 4U : 3U));
    check("cancel middle read", cancel(h, t[1]) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("cancel-one marks one request and returns before notices",
          cancels == cancel_before + 1 && pipe_cancels == pipe_before &&
          marked_slot == accepted_slots[1] && active_count == 3);
    check("oldest still pending after cancel-one returns", poll(h, t[0], 0, NULL, 0, 1) == RDCU_E_PENDING);

    if (!kept_mask) {
        notice(1, RDCU_E_XFERCANCEL, 0, 0);
        check("cancel-one leaves the other two active", active_count == 2 &&
              active_slots[accepted_slots[0]] && active_slots[accepted_slots[2]]);
        notice(0, RDCU_E_OK, 0, 0);
        notice(2, RDCU_E_OK, 0, 0);
    } else {
        /* The failed unlink ends ordinary requests before reporting kept pages. */
        for (i = 0; i < 3; i++)
            if (!(kept_mask & (1U << i))) notice(i, RDCU_E_XFERCANCEL, 0, 0);
        check("ordinary notices leave the oldest kept request pending",
              poll(h, t[0], 0, NULL, 0, 1) == RDCU_E_PENDING);
        other = begin(RDCU_FN_USB_READQ, h, 0x85, 100, 8, NULL);
        notice(0, RDCU_E_XFERCANCEL, 0, 1);
        before = attempts;
        rdcu_xfer_tick();
        check("second pipe submits while kept notices are owed",
              accepted == 4 && attempts == before + 1);
        notice(3, RDCU_E_OK, 0, 0);
        check("second pipe completes while kept notices are owed",
              poll(h, other, 0, NULL, 0, 1) == RDCU_E_OK);
        for (i = 1; i < 3; i++)
            if (kept_mask & (1U << i)) notice(i, RDCU_E_XFERCANCEL, 0, 1);
        check("software-only read waits for the oldest",
              poll(h, t[3], 0, NULL, 0, 1) == RDCU_E_BADARG && req.retlen == t[0]);
    }
    for (i = 0; i < 3; i++) {
        unsigned short status = kept_mask & (1U << i) ? RDCU_E_IO :
                                (kept_mask || i == 1 ? RDCU_E_XFERCANCEL : RDCU_E_OK);
        if (i < 2)
            check("last read waits for its predecessor",
                  poll(h, t[2], 0, NULL, 0, 1) == RDCU_E_BADARG && req.retlen == t[i]);
        check("collect cancel-one results in admission order",
              poll(h, t[i], 0, NULL, 0, 1) == status && req.retlen == 0);
    }
    if (kept_mask) {
        check("kept pipe software-only read finishes before its deadline",
              now < deadline && poll(h, t[3], 0, NULL, 0, 1) == RDCU_E_IO && req.retlen == 0);
        check("kept pipe refuses reset",
              start(RDCU_FN_USB_RESETEP, h, 0x81, 0, 0, NULL) == RDCU_E_BUSY && req.retlen == 2);
    }
    rdcu_xfer_tick();
    check("no reads lost or reissued after cancel-one", !active_count &&
          attempts == (kept_mask ? 6U : 3U));
    check("cancel-one case closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();

    if (kept_mask) {
        h = take("owner after failed unlink", 1, 0);
        /* First-fit would choose any of the first three pages if released. */
        for (i = 0; i < 3; i++)
            reuse[i] = begin(RDCU_FN_USB_READQ, h, 0x85, 0, 8, NULL);
        rdcu_xfer_tick();
        check("three reads after failed unlink are accepted", accepted == 7);
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++)
                if (kept_mask & (1U << j))
                    check("retained allocation is never reused", accepted_data[4 + i] != accepted_data[j]);
            notice(4 + i, RDCU_E_OK, 0, 0);
            check("read after failed unlink completes", poll(h, reuse[i], 0, NULL, 0, 1) == RDCU_E_OK);
        }
        check("owner after failed unlink closes", rdcu_xfer_close(h) == RDCU_E_OK);
        rdcu_xfer_tick();
    }
    track = 0;
}

static void readq_fallback_cases(void)
{
    unsigned mode;
    unsigned long h, a, b, c;

    model_pool(sizeof(xfer_pool));
    cancel_one_ok = 0;
    for (mode = 0; mode < 3; mode++) {
        unsigned before = pipe_cancels;
        devices[0].queue_ok = mode != 0;
        tracking(mode ? 2 : 1);
        h = take("READQ fallback owner", 1, 0);
        a = begin(RDCU_FN_USB_READQ, h, 0x81, 2, 1, NULL);
        b = begin(RDCU_FN_USB_READQ, h, 0x81, mode ? 4 : 20, 1, NULL);
        c = begin(RDCU_FN_USB_READQ, h, 0x81, mode ? 20 : 4, 1, NULL);
        rdcu_xfer_tick();
        check("fallback has accepted and software-only reads", accepted == (mode ? 2 : 1));
        now += 2;
        rdcu_xfer_tick();
        check("expired accepted read starts one pipe drain", pipe_cancels == before + 1 &&
              poll(h, a, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);
        check("second read remains pending during the drain", poll(h, b, 0, NULL, 0, 1) == RDCU_E_PENDING);
        if (mode == 1) notice(1, RDCU_E_OK, 0, 0);
        accept_limit = 8;
        now += 2;
        rdcu_xfer_tick();
        check("pipe drain blocks submission even with acceptance capacity", accepted == (mode ? 2 : 1));
        if (mode) {
            check("accepted collateral wins over its own deadline",
                  poll(h, b, 0, NULL, 0, 1) == RDCU_E_XFERCANCEL);
            check("software-only read survives multi-accept fallback",
                  poll(h, c, 0, NULL, 0, 1) == RDCU_E_PENDING);
            if (mode == 2) notice(1, RDCU_E_OK, 0, 0);
        }
        notice(0, RDCU_E_OK, 0, 0);
        rdcu_xfer_tick();
        check("next surviving read submits after retirement", accepted == (mode ? 3 : 2));
        notice(accepted - 1, RDCU_E_OK, 0, 0);
        check("waiting software-only read completes normally",
              poll(h, mode ? c : b, 0, NULL, 0, 1) == RDCU_E_OK);
        if (!mode) check("software-only deadline still runs during drain",
                         poll(h, c, 0, NULL, 0, 1) == RDCU_E_XFERTIMEOUT);
        check("fallback issued only one pipe cancellation", pipe_cancels == before + 1);
        rdcu_xfer_stop();
        rdcu_xfer_tick();
    }
    cancel_one_ok = 1;
    track = 0;
}

static void readq_detach_cases(void)
{
    unsigned i, mode;
    unsigned long h, t[4], fresh;
    unsigned char data[2];

    model_pool(sizeof(xfer_pool));
    rdcu_api_xfer_ops(&no_drain_hook);
    for (mode = 0; mode < 4; mode++) {
        h = take("detaching queue owner", 1, 0);
        tracking(3);
        for (i = 0; i < 4; i++) t[i] = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 2, NULL);
        rdcu_xfer_tick();
        check("unplug fixture has one software-only read", accepted == 3 && attempts == 4);
        accepted_data[0][0] = 0x31;
        accepted_data[2][0] = 0x32;
        notice(2, RDCU_E_OK, 1, 0);
        notice(0, RDCU_E_OK, 1, 0);
        rdcu_xfer_absent(1);
        if (mode != 3) notice(1, RDCU_E_OK, 0, 0);
        devices[0].generation++;
        rdcu_xfer_tick();
        for (i = 0; i < 3; i++) (void)take("fill owners around detached one", i + 2, 0);
        check("uncollected detached owner still occupies slot",
              open_dev(1, devices[0].generation, 0) == RDCU_E_BUSY && req.retlen == 3);
        check("late and software-only reads disappear", poll(h, t[1], 0, NULL, 0, 1) == RDCU_E_NODEV &&
              poll(h, t[3], 0, NULL, 0, 1) == RDCU_E_NODEV);
        if (mode == 0 || mode == 3) {
            check("detached SMALL preserves FIFO", poll(h, t[0], 0, NULL, 0, 1) == RDCU_E_SMALL &&
                  req.retlen == 1 && poll(h, t[2], 1, data, 0, 1) == RDCU_E_BADARG && req.retlen == t[0]);
            check("detached first read copied", poll(h, t[0], 1, data, 0, 1) == RDCU_E_OK &&
                  data[0] == 0x31);
            check("detached later ready read copied", poll(h, t[2], 1, data, 0, 1) == RDCU_E_OK &&
                  data[0] == 0x32);
            check("last detached collection revokes CLOSE immediately", rdcu_xfer_close(h) == RDCU_E_NODEV);
        } else if (mode == 1) {
            check("detached handle closes", rdcu_xfer_close(h) == RDCU_E_OK);
        } else {
            now += 60000UL;
        }
        if (mode == 1 || mode == 2) rdcu_xfer_tick();
        fresh = take("detached slot reusable after collection close or expiry", 1, 0);
        check("new presentation does not revive old queue",
              fresh != h && poll(h, t[0], 1, data, 0, 1) == RDCU_E_NODEV);
        if (mode == 3) {
            unsigned long next = begin(RDCU_FN_USB_READQ, fresh, 0x81, 0, 2, NULL);
            unsigned long refill;

            rdcu_xfer_tick();
            check("new owner cannot reuse detached live DMA or transfer slot", accepted == 4 &&
                  accepted_data[3] != accepted_data[1] && accepted_slots[3] != accepted_slots[1]);
            notice(1, RDCU_E_OK, 0, 0);
            check("late detached callback leaves the new owner's ticket pending",
                  poll(fresh, next, 0, NULL, 0, 1) == RDCU_E_PENDING);
            rdcu_xfer_tick();
            refill = begin(RDCU_FN_USB_READQ, fresh, 0x81, 0, 2, NULL);
            rdcu_xfer_tick();
            check("worker reclaims the orphan slot and DMA after its callback", accepted == 5 &&
                  accepted_data[4] == accepted_data[1] && accepted_slots[4] == accepted_slots[1]);
            notice(3, RDCU_E_OK, 0, 0);
            notice(4, RDCU_E_OK, 0, 0);
            check("new owner collects its own results", poll(fresh, next, 0, NULL, 0, 1) == RDCU_E_OK &&
                  poll(fresh, refill, 0, NULL, 0, 1) == RDCU_E_OK);
        }
        rdcu_xfer_stop();
        rdcu_xfer_tick();
    }
    rdcu_api_xfer_ops(&fake);
    track = 0;
}

static unsigned long begin_bench(unsigned long h, unsigned ep, struct rdcu_usbbench *b)
{
    return begin(RDCU_FN_USB_BENCH, h, ep, 0, sizeof(*b), b);
}

static struct rdcu_usbbench_result bench_result(unsigned long h, unsigned long ticket)
{
    struct rdcu_usbbench_result result;
    check("bench SMALL preserves result", poll(h, ticket, sizeof(result) - 1, &result, 0, 1) ==
          RDCU_E_SMALL && req.retlen == sizeof(result));
    check("bounded bench result", poll(h, ticket, sizeof(result), &result, 0, 1) ==
          RDCU_E_OK && req.retlen == sizeof(result));
    check("bench result collected once", poll(h, ticket, sizeof(result), &result, 0, 1) == RDCU_E_BADARG);
    return result;
}

static void bench_cases(void)
{
    struct rdcu_usbbench b = { 6, 4, 0, 3, 0 };
    struct rdcu_usbbench_result result;
    unsigned long h, t;
    unsigned depth, before;

    model_pool(sizeof(xfer_pool));
    h = take("benchmark owner", 1, 0);
    open_status = RDCU_XFER_NOBW;
    t = begin_bench(h, 0x81, &b);
    rdcu_xfer_tick();
    result = bench_result(h, t);
    check("benchmark maps internal bandwidth refusal to BUSY", result.status == RDCU_E_BUSY &&
          !result.completed && !result.bytes_moved && !result.peak_active);
    open_status = RDCU_E_OK;
    check("benchmark endpoint must be bulk",
          start(RDCU_FN_USB_BENCH, h, 0x84, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.count = 65536UL;
    check("bench count ceiling", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.count = 0;
    check("bench count positive", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.count = 4;
    b.depth = 0;
    check("bench depth positive", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.depth = 9;
    check("bench depth ceiling", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.depth = 3;
    b.bytes_per_transfer = 0;
    check("bench length positive", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.bytes_per_transfer = 65537UL;
    check("bench length ceiling", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.bytes_per_transfer = 6;
    b.reserved = 1;
    check("bench reserved field", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.reserved = 0;
    b.timeout_ms = RDCU_USB_TIMEOUT_MAX + 1UL;
    check("bench timeout ceiling", start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BADARG);
    b.timeout_ms = 0;

    devices[0].queue_ok = 0;
    t = begin_bench(h, 0x81, &b);
    b.count = 99;
    tracking(8);
    now += 5;
    rdcu_xfer_tick();
    for (depth = 0; depth < 4; depth++) {
        check("one-active bench never submits a second slot", accepted == depth + 1 && attempts == accepted);
        now += 3;
        notice(depth, RDCU_E_OK, depth, 0);
        rdcu_xfer_tick();
    }
    result = bench_result(h, t);
    check("one-active copied benchmark counts and time", result.status == RDCU_E_OK &&
          result.bytes_moved == 6 && result.completed == 4 && result.peak_active == 1 &&
          result.elapsed_ms == 12);

    check("close to refresh core queue capability", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    devices[0].queue_ok = 1;
    h = take("multi benchmark owner", 1, 0);
    memset(xfer_pool, 0x5a, sizeof(xfer_pool));
    b.count = 5;
    b.depth = 3;
    check_zero = 1;
    t = begin_bench(h, 0x02, &b);
    tracking(2);
    rdcu_xfer_tick();
    check("benchmark core backpressure", accepted == 2 && attempts == 3);
    now += 2;
    notice(1, RDCU_E_OK, 6, 0);
    rdcu_xfer_tick();
    check("benchmark fills depth after a completion", accepted == 3 && active_count == 2);
    now += 2;
    notice(0, RDCU_E_OK, 6, 0);
    notice(2, RDCU_E_OK, 6, 0);
    accept_limit = 3;
    rdcu_xfer_tick();
    check("only remaining benchmark requests submitted", accepted == 5 && active_count == 2);
    now += 2;
    notice(4, RDCU_E_OK, 6, 0);
    check("benchmark waits for all accepted successes", poll(h, t, 0, NULL, 0, 1) == RDCU_E_PENDING);
    now += 2;
    notice(3, RDCU_E_OK, 6, 0);
    result = bench_result(h, t);
    check("multi benchmark totals and time", result.status == RDCU_E_OK && result.bytes_moved == 30 &&
          result.completed == 5 && result.peak_active == 2 && result.elapsed_ms == 8);
    check_zero = 0;

    model_pool(3UL * 4096);
    b.depth = 4;
    check("full requested bench reserve is required",
          start(RDCU_FN_USB_BENCH, h, 0x81, 0, sizeof(b), &b) == RDCU_E_BUSY && req.retlen == 4);
    b.depth = 3;
    t = begin_bench(h, 0x81, &b);
    {
        struct rdcu_usbbench other = { 1, 1, 0, 1, 0 };
        check("bench excludes a second endpoint before collection",
              start(RDCU_FN_USB_BENCH, h, 0x02, 0, sizeof(other), &other) == RDCU_E_BUSY && req.retlen == 3);
    }
    check("bench excludes another job on its pipe",
          start(RDCU_FN_USB_XFER, h, 0x81, 0, 1, NULL) == RDCU_E_BUSY);
    tracking(8);
    rdcu_xfer_tick();
    check("failed reservation rolled back each slot", accepted == 3);
    now += 10;
    notice(1, RDCU_E_OK, 3, 0);
    now += 7;
    before = pipe_cancels;
    notice(0, RDCU_E_IO, 0, 0);
    now += 2;
    rdcu_xfer_tick();
    result = bench_result(h, t);
    check("bench failure cancels the accepted remainder", pipe_cancels == before + 1);
    check("bench failure freezes earlier successes", result.status == RDCU_E_IO &&
          result.bytes_moved == 3 && result.completed == 1 && result.peak_active == 3 &&
          result.elapsed_ms == 17 && accepted == 3);
    check("bench reservation held through drain after collection",
          start(RDCU_FN_USB_XFER, h, 0x85, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 4);
    {
        struct rdcu_usbbench other = { 1, 1, 0, 1, 0 };
        check("collected failed bench excludes another endpoint during drain",
              start(RDCU_FN_USB_BENCH, h, 0x02, 0, sizeof(other), &other) == RDCU_E_BUSY && req.retlen == 2);
    }
    notice(2, RDCU_E_OK, 6, 0);
    rdcu_xfer_tick();
    tracking(8);
    b.timeout_ms = 3;
    t = begin_bench(h, 0x81, &b);
    now++;
    rdcu_xfer_tick();
    now += 8;
    before = pipe_cancels;
    rdcu_xfer_tick();
    result = bench_result(h, t);
    check("new bench timeout cancels even after earlier drain", pipe_cancels == before + 1);
    check("active deadline measures from first acceptance to deadline",
          result.status == RDCU_E_XFERTIMEOUT && result.elapsed_ms == 2 &&
          result.completed == 0 && result.bytes_moved == 0 && result.peak_active == 3);
    notice(0, RDCU_E_XFERCANCEL, 0, 0);
    notice(1, RDCU_E_XFERCANCEL, 0, 0);
    notice(2, RDCU_E_XFERCANCEL, 0, 0);
    rdcu_xfer_tick();

    b.timeout_ms = 0;
    b.count = 1;
    b.depth = 3;
    t = begin_bench(h, 0x81, &b);
    check("bench reserves depth even when count is smaller",
          start(RDCU_FN_USB_XFER, h, 0x85, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 4);
    tracking(0);
    now += 29999UL;
    rdcu_xfer_tick();
    check("bench default deadline still pending at 29999",
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_PENDING && attempts == 1);
    now++;
    rdcu_xfer_tick();
    result = bench_result(h, t);
    check("unaccepted deadline has zero elapsed and depth",
          result.status == RDCU_E_XFERTIMEOUT && !result.elapsed_ms && !result.completed &&
          !result.peak_active && attempts == 1);
    model_pool(sizeof(xfer_pool));
    b.depth = 8;
    b.count = 8;
    t = begin_bench(h, 0x81, &b);
    tracking(8);
    rdcu_xfer_tick();
    check("bench uses all eight requested slots", active_count == 8 && attempts == 8);
    for (depth = 8; depth; depth--) notice(depth - 1, RDCU_E_OK, 6, 0);
    result = bench_result(h, t);
    check("eight-deep benchmark counts all callbacks", result.status == RDCU_E_OK &&
          result.bytes_moved == 48 && result.completed == 8 && result.peak_active == 8);
    b.depth = 1;
    b.count = 65535UL;
    t = begin_bench(h, 0x81, &b);
    tracking(8);
    rdcu_xfer_tick();
    check("bench depth one accepts one", accepted == 1 && attempts == 1);
    check("bench cancellation", cancel(h, t) == RDCU_E_OK);
    rdcu_xfer_tick();
    result = bench_result(h, t);
    check("bench cancellation returns a result", result.status == RDCU_E_XFERCANCEL &&
          result.peak_active == 1);
    notice(0, RDCU_E_XFERCANCEL, 0, 0);
    rdcu_xfer_tick();
    t = begin_bench(h, 0x81, &b);
    submit_error = RDCU_E_IO;
    rdcu_xfer_tick();
    result = bench_result(h, t);
    check("non-BUSY submission refusal terminates", result.status == RDCU_E_IO && !result.peak_active);
    submit_error = 0;
    rdcu_xfer_stop();
    rdcu_xfer_tick();
    track = 0;
}

static void limited_queue_cases(void)
{
    static const unsigned ep[] = { 0x02, 0x85, 0x86 };
    struct rdcu_usbbench b = { 1, 3, 0, 3, 0 };
    struct rdcu_usbbench_result result;
    unsigned long h, reads[3], resets[3], bench;
    unsigned i, before;
    unsigned char data;

    model_pool(sizeof(xfer_pool));
    limit_bulk = 1;
    devices[0].queue_ok = 1;
    h = take("limited queued bulk owner", 1, 0);
    tracking(2);
    for (i = 0; i < 3; i++)
        reads[i] = begin(RDCU_FN_USB_READQ, h, 0x81, 0, 1, NULL);
    rdcu_xfer_tick();
    check("limited READQ accepts two before core BUSY",
          active_count == 2 && accepted == 2 && attempts == 3);
    check("limited READQ attempts three distinct requests in order",
          accepted_slots[0] == attempted_slots[0] && accepted_slots[1] == attempted_slots[1] &&
          attempted_slots[2] != accepted_slots[0] && attempted_slots[2] != accepted_slots[1]);

    accepted_data[1][0] = 2;
    notice(1, RDCU_E_OK, 1, 0);
    check("limited READQ holds a later result behind the oldest",
          poll(h, reads[1], 1, &data, 0, 1) == RDCU_E_BADARG && req.retlen == reads[0]);

    before = opens;
    for (i = 0; i < 3; i++)
        resets[i] = begin(RDCU_FN_USB_RESETEP, h, ep[i], 0, 0, NULL);
    rdcu_xfer_tick();
    check("limited READQ retries only the unaccepted request",
          attempts == 4 && accepted == 3 && active_count == 2 &&
          attempted_slots[3] == attempted_slots[2] && accepted_slots[2] == attempted_slots[2]);
    check("queued reads leave room for three more bulk pipes", opens == before + 3);
    for (i = 0; i < 3; i++)
        check("other limited bulk pipe ready", poll(h, resets[i], 0, NULL, 0, 1) == RDCU_E_OK);
    check("fifth bulk pipe refused while two reads are active",
          start(RDCU_FN_USB_READQ, h, 0x87, 0, 1, NULL) == RDCU_E_BUSY && req.retlen == 6);

    accepted_data[2][0] = 3;
    notice(2, RDCU_E_OK, 1, 0);
    accepted_data[0][0] = 1;
    notice(0, RDCU_E_OK, 1, 0);
    rdcu_xfer_tick();
    check("limited READQ does not resubmit accepted requests", attempts == 4 && accepted == 3);
    for (i = 0; i < 3; i++)
        check("limited READQ collects its own result in admission order",
              poll(h, reads[i], 1, &data, 0, 1) == RDCU_E_OK && req.retlen == 1 && data == i + 1);

    tracking(2);
    bench = begin_bench(h, 0x81, &b);
    rdcu_xfer_tick();
    check("limited BENCH accepts two before core BUSY",
          active_count == 2 && accepted == 2 && attempts == 3);
    now++;
    notice(1, RDCU_E_OK, 1, 0);
    rdcu_xfer_tick();
    check("limited BENCH refills under the same limit", active_count == 2 && accepted == 3);
    now++;
    notice(0, RDCU_E_OK, 1, 0);
    notice(2, RDCU_E_OK, 1, 0);
    result = bench_result(h, bench);
    check("limited BENCH reports peak depth and totals",
          result.status == RDCU_E_OK && result.peak_active == 2 &&
          result.completed == 3 && result.bytes_moved == 3);

    rdcu_xfer_stop();
    rdcu_xfer_tick();
    track = limit_bulk = 0;
}

static void bench_quota_case(void)
{
    static const unsigned ep[] = { 0x81, 0x02, 0x85, 0x86 };
    struct rdcu_usbbench b = { 1, 1, 0, 1, 0 };
    struct rdcu_usbbench_result result;
    unsigned long h, t, n;
    unsigned i, before;

    model_pool(sizeof(xfer_pool));
    limit_bulk = 1;
    h = take("benchmark quota owner", 1, 0);
    for (i = 0; i < 3; i++) {
        t = begin(RDCU_FN_USB_RESETEP, h, ep[i], 0, 0, NULL);
        rdcu_xfer_tick();
        check("first three bulk pipes open", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    }
    t = begin(RDCU_FN_USB_RESETEP, h, ep[3], 0, 0, NULL);
    n = begin_bench(h, 0x87, &b);
    before = opens;
    rdcu_xfer_tick();
    check("fourth pipe wins quota before benchmark opens",
          poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK && opens == before + 1);
    result = bench_result(h, n);
    check("overtaken benchmark collects a terminal BUSY result",
          result.status == RDCU_E_BUSY && !result.completed && !result.bytes_moved && !result.peak_active);
    check("new benchmark can read the quota reason at admission",
          start(RDCU_FN_USB_BENCH, h, 0x87, 0, sizeof(b), &b) == RDCU_E_BUSY && req.retlen == 6);
    rdcu_xfer_stop();
    rdcu_xfer_tick();
    limit_bulk = 0;
}

static void bench_kept_case(void)
{
    struct rdcu_usbbench b = { 64, 1, 0, 1, 0 };
    struct rdcu_usbbench_result result;
    unsigned long h, t, dma;

    model_pool(sizeof(xfer_pool));
    h = take("kept benchmark owner", 1, 0);
    tracking(8);
    t = begin_bench(h, 0x81, &b);
    rdcu_xfer_tick();
    check("benchmark accepted before kept notice", accepted == 1);
    dma = submitted_dma;
    notice(0, RDCU_E_IO, 0, 1);
    result = bench_result(h, t);
    check("kept benchmark reports IO", result.status == RDCU_E_IO && !result.completed);
    check("kept benchmark owner closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    h = take("owner after kept benchmark", 1, 0);
    t = begin(RDCU_FN_USB_XFER, h, 0x81, 0, b.bytes_per_transfer, NULL);
    rdcu_xfer_tick();
    check("kept benchmark DMA cannot be reused", accepted == 2 && submitted_dma != dma);
    notice(1, RDCU_E_OK, 0, 0);
    check("new owner has a valid read", poll(h, t, 0, NULL, 0, 1) == RDCU_E_OK);
    check("new owner closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    track = 0;
}

int main(void)
{
    unsigned i;
    unsigned long h;

    rdcu_api_xfer_ops(&fake);
    for (i = 0; i < 5; i++) {
        devices[i].generation = i + 1;
        devices[i].max_transfer = 70000UL;
        devices[i].max_control = 5000;
        devices[i].vid = 0x1234;
        devices[i].pid = 0x5678;
        devices[i].present = devices[i].eligible = devices[i].queue_ok = 1;
    }
    ident_cases();
    admission_cases();
    lease_cases();
    withdrawal_cases();

    readq_busy_case();
    bench_cases();
    opens = pipe_cancels = 0;
    transfer_cases();
    wait_cases();
    reset_and_qualifier_cases();
    capacity_cases();
    bench_quota_case();
    limited_queue_cases();
    periodic_cases();
    readq_cases();
    readq_cancel_one_case(0);
    readq_halt_case(RDCU_E_USBSTALL, 1);
    readq_halt_case(RDCU_E_IO, 0);
    readq_fallback_cases();
    readq_detach_cases();
    stuck_cases();
    bench_kept_case();
    keep_after_completion();
    copy_handle_case();
    readq_halt_order_case(0);
    readq_halt_order_case(1);
    readq_forced_io_case(0);
    readq_forced_io_case(1);
    readq_overcount_case();
    readq_cancel_one_case(7);
    readq_cancel_one_case(5);
    readq_halt_case(RDCU_E_IO, 1);
    lone_io_cases();
    devices[0].generation = 9;
    rdcu_xfer_model_seed(RDCU_USB_HANDLE_BIT - 2UL);
    h = take("last handle", 1, 0);
    check("last handle value", h == 0xFFFFFFFFUL);
    check("last handle closes", rdcu_xfer_close(h) == RDCU_E_OK);
    rdcu_xfer_tick();
    check("handle exhaustion", open_dev(1, 9, 0) == RDCU_E_BUSY && req.retlen == 3);
    rdcu_xfer_stop();
    check("stop does not reset exhaustion", open_dev(1, 9, 0) == RDCU_E_BUSY && req.retlen == 3);
    printf("xfermodel: ownership, leases, tickets, withdrawal, DMA, READQ and BENCH OK\n");
    return 0;
}
