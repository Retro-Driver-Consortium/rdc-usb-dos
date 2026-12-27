/* xfertst.c - real-mode guest readings of record 0045's native calls.
   Test code for QEMU usb-xfertest. */
#include <bios.h>
#include <conio.h>
#include <dos.h>
#include <errno.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcucall.h"

#define VID 0x46F4
#define PID 0x00B6
#define BULK_IN 0x81
#define BULK_OUT 0x02
#define INT_IN 0x83
#define DEPTH 8
#define TREE_NODES 128

static struct rdcu_apireq req;
static struct rdcu_usbnode tree[TREE_NODES];
static unsigned nodes, mplex, ok_count, fail_count, no_unplug, nohid;
static unsigned status;
static unsigned long handle;
static unsigned char __far *data;
static const char *phase;

static unsigned long ticks(void)
{
    const volatile unsigned __far *clock = MK_FP(0x40, 0x6C);
    unsigned hi, lo;
    do {
        hi = clock[1];
        lo = clock[0];
    } while (hi != clock[1]);
    return ((unsigned long)hi << 16) | lo;
}

static void wait_ticks(unsigned long count)
{
    struct rc_ticks timer;
    rc_tick_start(&timer, ticks());
    while (rc_tick_past(&timer, ticks()) < count) {}
}

static void wait_tick(void *ctx)
{
    (void)ctx;
    wait_ticks(1);
}

static unsigned long address(const void __far *p)
{
    unsigned off = FP_OFF(p);
    return (((unsigned long)FP_SEG(p) + (off >> 4)) << 16) | (off & 15);
}

static unsigned interrupt_call(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS sr;
    unsigned long addr = address(q);
    (void)ctx;
    segread(&sr);
    sr.es = (unsigned)(addr >> 16);
    r.x.bx = (unsigned)addr;
    r.h.ah = (unsigned char)mplex;
    r.h.al = 1;
    /* rc_call clears the block on each retry. Preserve a distinct AX-only BUSY. */
    q->status = 0xFFFF;
    int86x(0x2F, &r, &r, &sr);
    return r.x.ax;
}

static unsigned version(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        union REGS r;
        struct SREGS sr;
        const unsigned char __far *pub;
        segread(&sr);
        r.x.ax = id << 8;
        r.x.bx = r.x.cx = 0;
        int86x(0x2F, &r, &r, &sr);
        if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX) continue;
        pub = MK_FP(sr.es, r.x.di);
        if (_fmemcmp(pub + RDCU_PB_SIG, "RDCB", 4) ||
            pub[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) continue;
        mplex = id;
        return pub[RDCU_PB_VERSION] | (unsigned)pub[RDCU_PB_VERSION + 1] << 8;
    }
    return 0;
}

static unsigned call(unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2,
                     void __far *buf, unsigned long size)
{
    unsigned long addr = buf ? address(buf) : 0;
    phase = "call";
    if (size <= 0xFFFFUL) {
        status = rc_call(&req, fn, a0, a1, a2, addr, (unsigned)size,
                         interrupt_call, wait_tick, NULL);
    } else {
        unsigned tries;
        /* rc_call's length is 16 bits. The native block has a 32-bit length. */
        for (tries = 0;; tries++) {
            memset(&req, 0, sizeof(req));
            req.fn = fn;
            req.arg0 = a0;
            req.arg1 = a1;
            req.arg2 = a2;
            req.buf = addr;
            req.buflen = size;
            status = interrupt_call(&req, NULL);
            if (status != RDCU_E_BUSY || tries == RC_TRIES) break;
            wait_tick(NULL);
        }
    }
    return status;
}

static int check(const char *name, int pass)
{
    if (pass) {
        printf("OK %s\n", name);
        ok_count++;
    } else {
        printf("FAIL %s: %s fn=%04X AX=%u status=%u retlen=%lu\n",
               name, phase, (unsigned)req.fn, status, (unsigned)req.status, req.retlen);
        fail_count++;
    }
    fflush(stdout);
    return pass;
}

static int reply(unsigned expected)
{
    return status == expected && req.status == expected;
}

static unsigned long ticket(void)
{
    return reply(RDCU_E_OK) ? req.retlen : 0;
}

static unsigned poll(unsigned long t, void __far *buf, unsigned long size)
{
    return call(RDCU_FN_USB_POLL, handle, t, size > 512 ? RDCU_USB_POLL_LARGE : 0, buf, size);
}

static unsigned collect(unsigned long t, void __far *buf, unsigned long size)
{
    struct rc_ticks timer;
    if (!t) {
        phase = "start";
        return status;
    }
    rc_tick_start(&timer, ticks());
    do {
        poll(t, buf, size);
        if (status != RDCU_E_PENDING) break;
        wait_tick(NULL);
    } while (rc_tick_past(&timer, ticks()) < 1250);
    phase = "poll";
    return status;
}

static int completed(unsigned long t, void __far *buf, unsigned long space, unsigned long expected)
{
    collect(t, buf, space);
    return t && reply(RDCU_E_OK) && req.retlen == expected;
}

static int snapshot(void)
{
    call(RDCU_FN_USBTREE, 0, 0, 0, tree, sizeof(tree));
    nodes = 0;
    if (!reply(RDCU_E_OK) || req.retlen > sizeof(tree) || req.retlen % sizeof(tree[0])) return 0;
    nodes = (unsigned)(req.retlen / sizeof(tree[0]));
    return 1;
}

static unsigned target(const struct rdcu_usbnode *node)
{
    return node->type == RDCU_UN_DEV && node->vid == VID && node->pid == PID;
}

static const struct rdcu_usbnode *find_target(void)
{
    unsigned i;
    if (snapshot())
        for (i = 0; i < nodes; i++)
            if (target(&tree[i])) return &tree[i];
    return NULL;
}

static int identify(unsigned id, struct rdcu_usbident *ident)
{
    call(RDCU_FN_USB_IDENT, id, 0, 0, ident, sizeof(*ident));
    return reply(RDCU_E_OK) && req.retlen == sizeof(*ident);
}

static int open_id(unsigned id, unsigned long generation, unsigned seconds)
{
    call(RDCU_FN_USB_OPEN, id, generation, (unsigned long)seconds << 16, NULL, 0);
    if (!reply(RDCU_E_OK) || !(req.retlen & RDCU_USB_HANDLE_BIT)) return 0;
    handle = req.retlen;
    return 1;
}

static int open_target(unsigned seconds)
{
    const struct rdcu_usbnode *node = find_target();
    struct rdcu_usbident ident;
    return node && identify(node->id, &ident) && open_id(node->id, ident.generation, seconds);
}

static unsigned close_handle(void)
{
    unsigned st = call(RDCU_FN_USB_CLOSE, handle, 0, 0, NULL, 0);
    handle = 0;
    return st;
}

static unsigned long control(unsigned type, unsigned brequest, unsigned value,
                             unsigned index, unsigned timeout, unsigned len)
{
    call(RDCU_FN_USB_CONTROL, handle, type | ((unsigned long)brequest << 8) |
         ((unsigned long)value << 16), index | ((unsigned long)timeout << 16),
         len && !(type & 0x80) ? data : NULL, len);
    return ticket();
}

static int vendor(unsigned brequest, unsigned value)
{
    return completed(control(0x40, brequest, value, 0, 0, 0), NULL, 0, 0);
}

static int reset_stream(void)
{
    /* Request 08 resets the counters, but the fixture keeps inlen. */
    return vendor(0x08, 0) && vendor(0x02, 0);
}

static unsigned word(const unsigned char __far *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static unsigned long dword(const unsigned char __far *p)
{
    return word(p) | ((unsigned long)word(p + 2) << 16);
}

static int stats(void)
{
    return completed(control(0xC0, 0x01, 0, 0, 0, 32), data, 32, 32);
}

static unsigned pattern(unsigned long offset)
{
    return (unsigned char)(offset * 13 + 7);
}

static int payload(unsigned long offset, unsigned long len)
{
    unsigned long i;
    for (i = 0; i < len; i++) {
        if (data[(unsigned)i] != pattern(offset + i)) {
            phase = "stream payload mismatch";
            return 0;
        }
    }
    return 1;
}

static void fill(unsigned long offset, unsigned long len)
{
    unsigned long i;
    for (i = 0; i < len; i++) data[(unsigned)i] = (unsigned char)pattern(offset + i);
}

static unsigned long transfer(unsigned fn, unsigned ep, unsigned long len, unsigned timeout)
{
    call(fn, handle, ep, timeout, len && !(ep & 0x80) ? data : NULL, len);
    return ticket();
}

static int read_bulk(unsigned long len, unsigned long expected, unsigned long offset)
{
    return completed(transfer(RDCU_FN_USB_XFER, BULK_IN, len, 0), data, len, expected) &&
           payload(offset, expected);
}

static int write_bulk(unsigned long len, unsigned long offset)
{
    fill(offset, len);
    return completed(transfer(RDCU_FN_USB_XFER, BULK_OUT, len, 0), NULL, 0, len);
}

static int reset_ep(unsigned ep)
{
    call(RDCU_FN_USB_RESETEP, handle, ep, 0, NULL, 0);
    return completed(ticket(), NULL, 0, 0);
}

static int terminal(unsigned long t, unsigned expected, int in)
{
    collect(t, in ? data : NULL, in ? 64 : 0);
    return t && reply(expected) && !req.retlen;
}

static void ownership(void)
{
    struct rdcu_usbident ident;
    const struct rdcu_usbnode *node = find_target();
    if (!check("find-device", node != NULL)) return;
    printf("DEVICE id %u speed %u depth %u port %u parent %u\n",
           (unsigned)node->id, (unsigned)node->speed, (unsigned)node->depth,
           (unsigned)node->port, (unsigned)node->parent);
    call(RDCU_FN_USB_IDENT, node->id, 0, 0, NULL, 0);
    check("ident-size", reply(RDCU_E_SMALL) && req.retlen == RDCU_USBIDENT_BYTES);
    if (!check("ident-eligible", identify(node->id, &ident) && ident.vid == VID &&
               ident.pid == PID && (ident.flags & RDCU_USB_IDENT_ELIGIBLE))) return;
    call(RDCU_FN_USB_OPEN, node->id, ident.generation ^ 1UL, 0, NULL, 0);
    check("open-stale", reply(RDCU_E_NODEV) && !req.retlen);
    if (!check("open", open_id(node->id, ident.generation, 0))) return;
    call(RDCU_FN_USB_OPEN, node->id, ident.generation, 0, NULL, 0);
    check("open-owned", reply(RDCU_E_BUSY) && req.retlen == 1);
    poll(0, NULL, 0);
    check("renew", reply(RDCU_E_OK) && !req.retlen);
}

static int control_in(unsigned type, unsigned brequest, unsigned value,
                      unsigned index, unsigned timeout, unsigned len, unsigned expected)
{
    return completed(control(type, brequest, value, index, timeout, len), data, len, expected);
}

static int vendor_pattern(unsigned timeout)
{
    unsigned i;
    if (!control_in(0xC0, 0x20, 5, 0, timeout, 64, 64)) return 0;
    for (i = 0; i < 64; i++)
        if (data[i] != (unsigned char)(i * 3 + 5)) return 0;
    return 1;
}

static void controls(void)
{
    unsigned long before;
    int have_stats;
    check("vendor-in", vendor_pattern(0));
    fill(0, 64);
    check("vendor-out", completed(control(0x40, 0x21, 0, 0, 0, 64), NULL, 0, 64));
    _fmemset(data, 0, 64);
    check("vendor-echo", control_in(0xC0, 0x22, 0, 0, 0, 64, 64) && payload(0, 64));
    have_stats = stats();
    before = have_stats ? dword(data + 20) : 0;
    check("control-no-data", vendor(0x23, 0));
    check("control-count", stats() && have_stats && dword(data + 20) == before + 2);
    check("descriptor-device", control_in(0x80, 6, 0x0100, 0, 0, 18, 18) &&
          data[0] == 18 && data[1] == 1 && word(data + 8) == VID && word(data + 10) == PID);
    check("descriptor-config", control_in(0x80, 6, 0x0200, 0, 0, 9, 9) &&
          data[0] == 9 && data[1] == 2 && word(data + 2) == 39 && data[4] == 1 && data[5] == 1);
    check("descriptor-string", control_in(0x80, 6, 0x0301, 0x0409, 0, 32, 10) &&
          data[0] == 10 && data[1] == 3 && word(data + 2) == 'Q' && word(data + 4) == 'E' &&
          word(data + 6) == 'M' && word(data + 8) == 'U');
    check("get-status", control_in(0x80, 0, 0, 0, 0, 2, 2) && word(data) == 1);
    check("get-config", control_in(0x80, 8, 0, 0, 0, 1, 1) && data[0] == 1);
    control(0, 9, 1, 0, 0, 0);
    check("control-forbidden", reply(RDCU_E_DENIED));
    control(0x80, 0, 1, 0, 0, 2);
    check("control-bad-field", reply(RDCU_E_BADARG));
    control(0xC0, 0x20, 5, 0, 0, 4097);
    check("control-too-long", reply(RDCU_E_BADARG));
    check("control-timeout-field", vendor_pattern(2000));
    control(0xC0, 0x20, 5, 0, 60001U, 64);
    check("control-timeout-limit", reply(RDCU_E_BADARG));
}

static void bulk(void)
{
    const struct rdcu_usbnode *node = find_target();
    struct rdcu_usbident ident;
    unsigned long n;

    if (!check("bulk-ident-limit", node && identify(node->id, &ident) &&
               ident.max_transfer)) return;
    n = ident.max_transfer;
    if (n > RDCU_USB_DATA_MAX) n = RDCU_USB_DATA_MAX;
    printf("BULK max_transfer=%lu length=%lu\n", ident.max_transfer, n);

    check("bulk-reset-stream", reset_stream());
    check("bulk-in-100", read_bulk(100, 100, 0));
    check("bulk-short", vendor(2, 37) && read_bulk(100, 37, 100));
    check("bulk-odd", vendor(2, 0) && read_bulk(517, 517, 137));
    check("bulk-out-zero", write_bulk(0, 0));
    check("bulk-out-300", write_bulk(300, 0));
    check("bulk-out-stats", stats() && dword(data + 4) == 300 && !dword(data + 8));
    check("bulk-out-max", write_bulk(n, 300));
    check("bulk-in-max", read_bulk(n, n, 654));
    if (ident.max_transfer < RDCU_USB_DATA_MAX) {
        transfer(RDCU_FN_USB_XFER, BULK_IN, n + 1, 0);
        check("bulk-over-limit", reply(RDCU_E_BADARG) && !req.retlen);
    } else puts("SKIP bulk-over-limit");
    check("bulk-max-stats", stats() && dword(data) == 654UL + n &&
          dword(data + 4) == 300UL + n && !dword(data + 8));
}

static int read_interrupt(void)
{
    return completed(transfer(RDCU_FN_USB_XFER, INT_IN, 8, 0), data, 8, 8) &&
           dword(data + 4) == 0;
}

static int read_interrupt_reports(unsigned len)
{
    unsigned offset;
    unsigned long last, current;

    if (!completed(transfer(RDCU_FN_USB_XFER, INT_IN, len, 0), data, len, len))
        return 0;
    last = dword(data);
    for (offset = 8; offset < len; offset += 8) {
        current = dword(data + offset);
        if (current <= last || current - last != 1) return 0;
        last = current;
    }
    return 1;
}

static void interrupt_reads(void)
{
    unsigned i, st;
    unsigned long last = 0;
    int increasing = reset_stream();
    for (i = 0; i < 5 && increasing; i++) {
        increasing = read_interrupt() && dword(data) > last;
        if (increasing) last = dword(data);
    }
    check("interrupt-five", increasing);
    check("interrupt-nak", vendor(7, 3) && read_interrupt() && dword(data) > last);
    check("interrupt-arm-halt", vendor(6, 1) && read_interrupt());
    check("interrupt-stall", terminal(transfer(RDCU_FN_USB_XFER, INT_IN, 8, 0), RDCU_E_USBSTALL, 1));
    check("interrupt-reset", reset_ep(INT_IN));
    check("interrupt-after-reset", read_interrupt());
    check("interrupt-sixteen", read_interrupt_reports(16));
    check("interrupt-sixty-four", read_interrupt_reports(64));
    st = collect(transfer(RDCU_FN_USB_XFER, INT_IN, 72, 0), data, 72);
    printf("INTLONG72 status %u actual %lu\n", st, req.retlen);
}

static void halt(void)
{
    unsigned long t;
    check("halt-arm-in", reset_stream() && vendor(4, 1));
    check("halt-first-in", read_bulk(32, 32, 0));
    check("halt-stall-in", terminal(transfer(RDCU_FN_USB_XFER, BULK_IN, 32, 0), RDCU_E_USBSTALL, 1));
    check("halt-reset-in", reset_ep(BULK_IN));
    check("halt-read-again", read_bulk(32, 32, 32));
    check("halt-arm-out", vendor(5, 1) && write_bulk(32, 0));
    fill(32, 32);
    check("halt-stall-out", terminal(transfer(RDCU_FN_USB_XFER, BULK_OUT, 32, 0), RDCU_E_USBSTALL, 0));
    check("halt-reset-out", reset_ep(BULK_OUT));
    check("halt-write-again", write_bulk(32, 32));
    t = transfer(RDCU_FN_USB_XFER, BULK_IN, 32, 0);
    call(RDCU_FN_USB_RESETEP, handle, BULK_IN, 0, NULL, 0);
    check("reset-with-ticket", t && reply(RDCU_E_BUSY) && req.retlen == 3);
    check("reset-ticket-collected", completed(t, data, 32, 32) && payload(64, 32));
}

static void timeout_cancel(void)
{
    unsigned long t;
    check("nak-forever", reset_stream() && vendor(3, 65535U));
    t = transfer(RDCU_FN_USB_XFER, BULK_IN, 64, 300);
    if (t) poll(t, data, 64);
    check("timeout-pending", t && reply(RDCU_E_PENDING) && !req.retlen);
    check("timeout-terminal", terminal(t, RDCU_E_XFERTIMEOUT, 1));
    t = transfer(RDCU_FN_USB_XFER, BULK_IN, 64, 0);
    if (t) call(RDCU_FN_USB_CANCEL, handle, t, 0, NULL, 0);
    check("cancel-request", t && reply(RDCU_E_OK));
    check("cancel-terminal", terminal(t, RDCU_E_XFERCANCEL, 1));
    check("timeout-recovery", vendor(3, 0) && read_bulk(64, 64, 0));
}



static int queue_reads(unsigned long *q, unsigned count, unsigned len)
{
    unsigned i;
    for (i = 0; i < count; i++) {
        q[i] = transfer(RDCU_FN_USB_READQ, BULK_IN, len, 0);
        if (!q[i]) return 0;
    }
    return 1;
}

static int queue_payload(unsigned long t, unsigned len, unsigned expected, unsigned long offset)
{
    return completed(t, data, len, expected) && payload(offset, expected);
}

static void read_queue(void)
{
    unsigned long q[DEPTH];
    unsigned i, slot;
    int pass;

    check("readq-reset-stream", reset_stream());
    q[0] = transfer(RDCU_FN_USB_READQ, BULK_IN, 64, 0);
    if (reply(RDCU_E_UNSUPPORTED)) {
        puts("SKIP readq");
        return;
    }
    if (!check("readq-depth-eight", q[0] && queue_reads(q + 1, DEPTH - 1, 64))) return;
    poll(q[1], data, 64);
    check("readq-oldest", reply(RDCU_E_BADARG) && req.retlen == q[0]);

    pass = 1;
    for (i = 0; i < 64 && pass; i++) {
        slot = i % DEPTH;
        pass = queue_payload(q[slot], 64, 64, i * 64UL);
        if (pass && i + DEPTH < 64) {
            q[slot] = transfer(RDCU_FN_USB_READQ, BULK_IN, 64, 0);
            pass = q[slot] != 0;
        }
    }
    if (!check("readq-64-ordered", pass)) return;

    pass = vendor(2, 23) && queue_reads(q, DEPTH, 64);
    for (i = 0; i < DEPTH && pass; i++)
        pass = queue_payload(q[i], 64, 23, 4096UL + i * 23UL);
    if (!check("readq-short", pass)) return;

    /* A halt ends submission on the pipe. Hold the reads so a fast
       controller cannot report STALL before the later calls are accepted. */
    if (!check("readq-arm-halt", vendor(2, 0) && vendor(4, 3) && vendor(3, 65535U) &&
               queue_reads(q, DEPTH, 64) && vendor(3, 0))) return;
    pass = 1;
    for (i = 0; i < 3; i++) {
        if (!queue_payload(q[i], 64, 64, 4280UL + i * 64UL)) pass = 0;
    }
    check("readq-before-halt", pass);
    check("readq-stall", terminal(q[3], RDCU_E_USBSTALL, 1));
    pass = 1;
    for (i = 4; i < DEPTH; i++) {
        if (!terminal(q[i], RDCU_E_XFERCANCEL, 1)) pass = 0;
    }
    check("readq-cancelled-tail", pass);
    transfer(RDCU_FN_USB_READQ, BULK_IN, 64, 0);
    check("readq-after-halt", reply(RDCU_E_USBSTALL) && !req.retlen);
    check("readq-clear-halt", reset_ep(BULK_IN));
    pass = queue_reads(q, DEPTH, 64);
    for (i = 0; i < DEPTH && pass; i++)
        pass = queue_payload(q[i], 64, 64, 4472UL + i * 64UL);
    check("readq-refill", pass);
}

static unsigned benchmark(const char *name, unsigned ep, unsigned depth)
{
    struct rdcu_usbbench settings;
    struct rdcu_usbbench_result result;
    unsigned long t;
    memset(&settings, 0, sizeof(settings));
    settings.bytes_per_transfer = 1024;
    settings.count = 200;
    settings.depth = depth;
    call(RDCU_FN_USB_BENCH, handle, ep, 0, &settings, sizeof(settings));
    if (reply(RDCU_E_UNSUPPORTED)) return RDCU_E_UNSUPPORTED;
    t = ticket();
    if (completed(t, &result, sizeof(result), sizeof(result))) {
        printf("BENCH %s depth %u: %lu transfers, %lu bytes, %lu ms\n",
               ep & 0x80 ? "in" : "out", depth, result.completed, result.bytes_moved, result.elapsed_ms);
        check(name, result.status == RDCU_E_OK && result.completed == 200 &&
              result.bytes_moved == 204800UL && result.elapsed_ms > 0 &&
              result.peak_active >= 1 && result.peak_active <= depth);
    } else {
        check(name, 0);
    }
    return status;
}

static void benchmarks(void)
{
    check("bench-reset-stream", reset_stream());
    if (benchmark("bench-in-depth-1", BULK_IN, 1) == RDCU_E_UNSUPPORTED) {
        puts("SKIP bench");
        return;
    }
    check("bench-in-depth-1-stats", stats() && dword(data) == 204800UL);
    if (benchmark("bench-in-depth-8", BULK_IN, 8) == RDCU_E_UNSUPPORTED)
        check("bench-in-depth-8", 0);
    check("bench-in-depth-8-stats", stats() && dword(data) == 409600UL);
    if (benchmark("bench-out-depth-8", BULK_OUT, 8) == RDCU_E_UNSUPPORTED)
        check("bench-out-depth-8", 0);
    check("bench-out-stats", stats() && dword(data + 4) == 204800UL);
}

static void leases(void)
{
    unsigned long old;
    if (check("lease-default-open", open_target(0))) {
        wait_ticks(1184);         /* At least 65 s at the BIOS tick rate. */
        poll(0, NULL, 0);
        check("lease-default-expired", reply(RDCU_E_NODEV));
        close_handle();
        if (check("lease-reopen", open_target(0))) close_handle();
    }
    if (check("lease-120-open", open_target(120))) {
        wait_ticks(1275);         /* At least 70 s. No driver calls in either wait. */
        poll(0, NULL, 0);
        check("lease-120-alive", reply(RDCU_E_OK));
        old = handle;
        check("lease-close", close_handle() == RDCU_E_OK && reply(RDCU_E_OK));
        call(RDCU_FN_USB_POLL, old, 0, 0, NULL, 0);
        check("lease-closed", reply(RDCU_E_NODEV));
    }
}

static void reopen(void)
{
    unsigned long old = handle;
    check("close", close_handle() == RDCU_E_OK && reply(RDCU_E_OK));
    check("reopen", open_target(0) && handle != old);
    puts("SKIP four-opens");
}

static int key_wait(const char *marker)
{
    struct rc_ticks timer;
    /* Stdout is redirected by the rig. Port E9 has no DOS buffering, and
       INT 16h reads either the PS/2 keyboard or a standalone run's keyboard. */
    while (_bios_keybrd(_KEYBRD_READY)) _bios_keybrd(_KEYBRD_READ);
    puts(marker);
    fflush(stdout);
    _disable();
    outp(0xE9, '\n');
    for (; *marker; marker++) outp(0xE9, *marker);
    outp(0xE9, '\n');
    _enable();
    rc_tick_start(&timer, ticks());
    do {
        if (_bios_keybrd(_KEYBRD_READY)) {
            _bios_keybrd(_KEYBRD_READ);
            return 1;
        }
        wait_tick(NULL);
    } while (rc_tick_past(&timer, ticks()) < 546);
    phase = "no key within 30 seconds";
    return 0;
}

static const struct rdcu_usbnode *wait_attachment(int present)
{
    const struct rdcu_usbnode *node;
    struct rc_ticks timer;
    rc_tick_start(&timer, ticks());
    do {
        node = find_target();
        if ((present && node) || (!present && !node && reply(RDCU_E_OK))) return node;
        wait_tick(NULL);
    } while (rc_tick_past(&timer, ticks()) < 218);
    return node;
}

static int unplug_queue(unsigned long *q)
{
    struct rc_ticks timer;
    if (!reset_stream() || !vendor(2, 32)) return 0;
    q[0] = transfer(RDCU_FN_USB_READQ, BULK_IN, 64, 0);
    if (reply(RDCU_E_UNSUPPORTED)) return -1;
    if (!q[0] || !queue_reads(q + 1, 1, 64)) return 0;

    /* SMALL proves the oldest was published without consuming it. Confirm
       both USB reads have arrived before arming NAK for the third. */
    if (collect(q[0], data, 1) != RDCU_E_SMALL || !reply(RDCU_E_SMALL) || req.retlen != 32)
        return 0;
    rc_tick_start(&timer, ticks());
    while (rc_tick_past(&timer, ticks()) < 54) {
        if (!stats()) return 0;
        if (dword(data) == 64) {
            if (!vendor(3, 65535U)) return 0;
            q[2] = transfer(RDCU_FN_USB_READQ, BULK_IN, 64, 0);
            return q[2] != 0;
        }
        wait_tick(NULL);
    }
    phase = "second read did not reach the device";
    return 0;
}

static int unplug_ready_singles(unsigned long *q)
{
    /* A single result occupies its pipe until collected. Use EP0 and 83h
       for retained reads so 81h can hold the outstanding NAK. */
    q[0] = control(0xC0, 0x20, 5, 0, 0, 32);
    if (!q[0] || collect(q[0], data, 1) != RDCU_E_SMALL || req.retlen != 32) return 0;
    q[1] = transfer(RDCU_FN_USB_XFER, INT_IN, 8, 0);
    if (!q[1] || collect(q[1], data, 1) != RDCU_E_SMALL || req.retlen != 8) return 0;
    return 1;
}

static void unplug(void)
{
    unsigned long q[3], old = handle, generation;
    const struct rdcu_usbnode *node = find_target();
    struct rdcu_usbident ident;
    int ready, queued, absent, first, second;
    unsigned i;

    if (!check("unplug-ident", node && identify(node->id, &ident))) return;
    generation = ident.generation;
    queued = unplug_queue(q);
    ready = queued > 0;
    if (queued < 0) {
        /* Arm EP81 before retaining the EP0 result. */
        ready = vendor(3, 65535U) && unplug_ready_singles(q);
        if (ready) {
            q[2] = transfer(RDCU_FN_USB_XFER, BULK_IN, 64, 0);
            ready = q[2] != 0;
        }
    }
    check("unplug-ready-and-pending", ready);
    if (check("unplug-key", key_wait("UNPLUG-NOW"))) {
        absent = !wait_attachment(0) && reply(RDCU_E_OK);
        check("unplug-absent", absent);
        if (ready) {
            check("unplug-unpublished", terminal(q[2], RDCU_E_NODEV, 1));
            if (queued > 0) {
                first = queue_payload(q[0], 64, 32, 0);
                second = queue_payload(q[1], 64, 32, 32);
            } else {
                first = completed(q[0], data, 32, 32);
                for (i = 0; first && i < 32; i++) first = data[i] == (unsigned char)(i * 3 + 5);
                second = completed(q[1], data, 8, 8) && dword(data) != 0 && !dword(data + 4);
            }
            check("unplug-first-ready", first);
            check("unplug-second-ready", second);
            check("unplug-pending-nodev", terminal(q[2], RDCU_E_NODEV, 1));
            poll(q[2], data, 64);
            check("unplug-retired", reply(RDCU_E_NODEV));
        }
    }
    close_handle();
    if (!check("replug-key", key_wait("REPLUG-NOW"))) return;
    node = wait_attachment(1);
    if (!check("replug-ident", node && identify(node->id, &ident) &&
               ident.generation != generation && ident.vid == VID && ident.pid == PID)) return;
    call(RDCU_FN_USB_POLL, old, 0, 0, NULL, 0);
    check("replug-old-handle", reply(RDCU_E_NODEV));
    if (check("replug-open", open_id(node->id, ident.generation, 0)))
        check("replug-read", read_bulk(64, 64, 0));
}

static int denied(unsigned id)
{
    struct rdcu_usbident ident;
    unsigned long stray;
    if (!identify(id, &ident)) return 0;
    call(RDCU_FN_USB_OPEN, id, ident.generation, 0, NULL, 0);
    if (reply(RDCU_E_DENIED)) return 1;
    if (reply(RDCU_E_OK)) {
        stray = req.retlen;
        call(RDCU_FN_USB_CLOSE, stray, 0, 0, NULL, 0);
        phase = "unexpected open accepted and closed";
    }
    return 0;
}

static int stick_label(char drive)
{
    char path[] = "D:\\*.*";
    struct find_t entry;
    unsigned rc;

    path[0] = drive;
    rc = _dos_findfirst(path, _A_VOLID, &entry);
    printf("COPY drive=%c: find=%u label=%s\n", drive, rc, rc ? "-" : entry.name);
    return !rc && (entry.attrib & _A_VOLID) && !stricmp(entry.name, "XFRSTICK");
}

static int storage_copy(const char *letters)
{
    static unsigned char bytes[512];
    char name[] = "D:\\XFERCOPY.BIN";
    FILE *from = NULL, *to = NULL;
    char drive = '-', candidate;
    unsigned i, n, written;
    unsigned long total = 0, read_total = 0;
    int open_from = -1, open_to = -1, close_from = -1, close_to = -1;
    int open_from_errno = 0, open_to_errno = 0, close_from_errno = 0, close_to_errno = 0;
    int read_error = 0, read_errno = 0, write_errno = 0;

    printf("COPY tree letters=%s\n", *letters ? letters : "-");
    for (i = 0; letters[i]; i++) {
        candidate = letters[i];
        if (candidate >= 'D' && candidate <= 'Z' && stick_label(candidate)) {
            drive = candidate;
            break;
        }
    }
    /* A partition already mounted by DOS can be served through INT 13h. */
    for (candidate = 'D'; drive == '-' && candidate <= 'Z'; candidate++) {
        if (!strchr(letters, candidate) && stick_label(candidate)) drive = candidate;
    }

    errno = 0;
    from = fopen("C:\\RDCU\\XFERCOPY.BIN", "rb");
    open_from_errno = errno;
    open_from = from != NULL;
    if (from && drive != '-') {
        name[0] = drive;
        errno = 0;
        to = fopen(name, "wb");
        open_to_errno = errno;
        open_to = to != NULL;
    }
    if (to) {
        for (;;) {
            errno = 0;
            n = fread(bytes, 1, sizeof(bytes), from);
            read_errno = errno;
            if (!n) break;
            read_total += n;
            errno = 0;
            written = fwrite(bytes, 1, n, to);
            write_errno = errno;
            total += written;
            if (written != n) break;
        }
        read_error = ferror(from);
        errno = 0;
        close_to = fclose(to);
        close_to_errno = errno;
    }
    if (from) {
        errno = 0;
        close_from = fclose(from);
        close_from_errno = errno;
    }
    printf("COPY selected=%c fopen(source)=%d errno=%d fopen(stick)=%d errno=%d "
           "fread error=%d errno=%d fwrite=%lu/%lu errno=%d "
           "fclose(stick)=%d errno=%d fclose(source)=%d errno=%d\n",
           drive, open_from, open_from_errno, open_to, open_to_errno,
           read_error, read_errno, total, read_total, write_errno,
           close_to, close_to_errno, close_from, close_from_errno);
    return open_to == 1 && !read_error && total == read_total && total == 32768UL &&
           close_to == 0 && close_from == 0;
}

static int boot_keyboard(unsigned id)
{
    unsigned pos, len, end;

    call(RDCU_FN_USBDESC, id, 0, 0, data, 512);
    if (!reply(RDCU_E_OK) || req.retlen < 24 || word(data) != 18) return 0;
    pos = 22;
    len = word(data + 20);
    if (len > req.retlen - 24) return 0;
    end = pos + len;
    while (end - pos >= 2) {
        len = data[pos];
        if (len < 2 || len > end - pos) return 0;
        if (len >= 9 && data[pos + 1] == 4 && data[pos + 5] == 3 &&
            data[pos + 6] == 1 && data[pos + 7] == 1) return 1;
        pos += len;
    }
    return 0;
}

static int keyboard_id(unsigned id)
{
    FILE *f = fopen("C:\\RDCU\\KBDID.BAT", "wt");
    int wrote;
    if (!f) return 0;
    wrote = fprintf(f, "@SET KBID=%u\n", id) > 0;
    return fclose(f) == 0 && wrote;
}

static void refusal(void)
{
    unsigned i, disk = 0, input = 0;
    char letters[9] = "";
    unsigned long t;

    if (!check("refusal-tree", snapshot())) return;
    for (i = 0; i < nodes; i++) {
        const struct rdcu_usbnode *node = &tree[i];
        if (node->type != RDCU_UN_DEV || target(node)) continue;
        if (!disk && (node->cls == 8 || node->driver == RDCU_UD_BOT || node->driver == RDCU_UD_UAS)) {
            disk = node->id;
            memcpy(letters, node->letters, sizeof(node->letters));
        }
        if (nohid) {
            if (node->vid == 0x0627 && node->pid == 0x0001 &&
                node->driver == RDCU_UD_NONE && boot_keyboard(node->id)) input = node->id;
        } else if (node->driver == RDCU_UD_KBD || (!input && node->driver == RDCU_UD_HUB))
            input = node->id;
    }
    if (disk) check("storage-denied", denied(disk));
    else puts("SKIP storage-denied");
    if (input) check("class-denied", denied(input));
    else puts("SKIP class-denied");
    if (nohid) {
        phase = "unbound boot keyboard ID from USB tree";
        check("keyboard-id", input && keyboard_id(input));
    }

    if (!check("class-io-open", open_target(0))) return;
    if (!check("class-io-arm", vendor(3, 65535U))) return;
    t = transfer(RDCU_FN_USB_XFER, BULK_IN, 64, 60000U);
    if (t) poll(t, data, 64);
    if (check("class-io-in-flight", t && reply(RDCU_E_PENDING))) {
        phase = "USB stick file copy";
        check("class-io-copy", storage_copy(letters));
        poll(t, data, 64);
        check("class-io-still-pending", reply(RDCU_E_PENDING));
        call(RDCU_FN_USB_CANCEL, handle, t, 0, NULL, 0);
        check("class-io-cancelled", terminal(t, RDCU_E_XFERCANCEL, 1));
    }
    check("class-io-disarm", vendor(3, 0));
}

static int tool_id(void)
{
    const struct rdcu_usbnode *node = find_target();
    FILE *f;
    int wrote;
    if (!node) return 0;
    /* The runner discovers the device again after replug, so no fixed tree
       ID is embedded in its DOS command lines. */
    f = fopen("C:\\RDCU\\XFERID.BAT", "wt");
    if (!f) return 0;
    wrote = fprintf(f, "@SET XTID=%u\n", (unsigned)node->id) > 0;
    return fclose(f) == 0 && wrote;
}

int main(int argc, char **argv)
{
    static void (*const cases[])(void) = {
        ownership, controls, bulk, interrupt_reads, halt, timeout_cancel,
        read_queue, benchmarks, leases, reopen, unplug, refusal
    };
    unsigned i, seg, ver, selected = 0;
    const unsigned all = (1U << (sizeof(cases) / sizeof(cases[0]))) - 1;
    char *end;
    long n;

    for (i = 1; i < (unsigned)argc; i++) {
        if (!stricmp(argv[i], "/NOUNPLUG")) no_unplug = 1;
        else if (!stricmp(argv[i], "/NOHID")) nohid = 1;
        else if (!stricmp(argv[i], "all")) selected = all;
        else {
            n = strtol(argv[i], &end, 10);
            if (*end || n < 1 || n > (long)(sizeof(cases) / sizeof(cases[0]))) {
                puts("XFERTST [all | case-number ...] [/NOUNPLUG] [/NOHID]");
                return 2;
            }
            selected |= 1U << (n - 1);
        }
    }
    if (!selected) selected = all;
    phase = "installation check";
    ver = version();
    if (!check("interface-09", ver >= RDCU_API_VERSION_09)) goto done;
    phase = "DOS allocation for offset-zero buffer";
    if (!check("allocate-64k", !_dos_allocmem(4096, &seg))) goto done;
    data = MK_FP(seg, 0);

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (!(selected & (1U << i))) continue;
        printf("CASE %u\n", i + 1);
        if (i == 10 && no_unplug) puts("SKIP unplug");
        else if (i == 0 || i == 8 || i == 11 || check("case-open", open_target(0)))
            cases[i]();
        if (handle) {
            unsigned st = close_handle();
            check("case-close", st == RDCU_E_OK && reply(RDCU_E_OK));
        }
    }
    if (selected == all && !no_unplug) check("tool-id", tool_id());
    _dos_freemem(seg);
done:
    printf("XFERTST: done %u ok %u fail\n", ok_count, fail_count);
    return fail_count != 0;
}

