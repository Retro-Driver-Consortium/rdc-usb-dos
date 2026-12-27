/* xfertest.c - RDCUXFER against a model of the native interface (record 0045).
   Each trace describes calls, waits and file operations in their expected order.
   Written new in rdc-usb-dos. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuxfr.h"

#define HANDLE 0x80003456UL
#define GENERATION 0x10203040UL
#define FIRST_TICKET 0x10100UL

#define DEV "Device 3 VID 1234 PID BEEF\n"
#define IN DEV "Endpoint 81h\n"
#define OUT DEV "Endpoint 02h\n"
#define OLD "RDCUDOS interface 0.9 is required\n"
#define PRE "iIDO"
#define CANCELLED "Transfer cancelled\n"
#define CLOSE_WARNING "USB CLOSE not acknowledged. The handle lease is 60 seconds.\n"
#define QUEUE_COUNTS "1 bytes transferred\n2 bytes transferred\n" \
                     "0 bytes transferred\n4 bytes transferred\n5 bytes transferred\n12 bytes transferred\n"

struct fixture {
    const char *name;
    int argc;
    char *argv[13];
    int rc;
    const char *trace, *output;
    unsigned long arg1, arg2, size;
    unsigned depth, count;
};

static const struct fixture cases[] = {
    {"no arguments", 1, {"x"}, 1, "",
     "RDCUXFER - Generic USB transfers (RDC)\n"
     "Usage: RDCUXFER /operation [arguments] [/TIME:ms] [/FILE:path]\n"
     "/? Show this help.\n"
     "/LIST List devices available for transfers.\n"
     "/CTRL id type request value index length Send a control request.\n"
     "/IN id ep length Read from a bulk or interrupt endpoint.\n"
     "/OUT id ep file Send data from the named file.\n"
     "/CLEAR id ep Clear an endpoint halt.\n"
     "/QUEUE id ep length depth count [/FILE:path] Read with queued requests.\n"
     "/BENCH id ep length depth count Measure a bulk endpoint.\n"
     "/TIME:ms Set the transfer or benchmark timeout in milliseconds.\n"
     "/FILE:path Name the control OUT input file or the IN or QUEUE output file.\n", 0, 0, 0, 0, 0},
    {"list", 2, {"x", "/LiSt"}, 0, "iTIII", DEV, 0, 0, 0, 0, 0},
    {"control in", 9, {"x", "/TIME:150", "/ctrl", "03h", "0xC1", "0AH", "1234h", "0x5A", "18"},
     0, PRE "Sp.pC", DEV "00 81 A2 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F\n10\n17 bytes transferred\n",
     0x12340AC1UL, 0x0096005AUL, 18, 0, 0},
    {"control out", 9, {"x", "/ctrl", "3", "40h", "7", "0102h", "44", "4", "/File:send.bin"},
     0, PRE "rSp.pC", DEV "4 bytes transferred\n", 0x01020740UL, 44, 4, 0, 0},
    {"control no data", 8, {"x", "/ctrl", "3", "40h", "7", "0102h", "44", "0"},
     0, PRE "Sp.pC", DEV "0 bytes transferred\n", 0x01020740UL, 44, 0, 0, 0},
    {"full segment read", 6, {"x", "/IN", "3", "0x81", "65536", "/FILE:recv.bin"},
     0, PRE "Xp.pwC", IN "65536 bytes transferred\n", 0x81, 0, 65536UL, 0, 0},
    {"named output data", 6, {"x", "/OUT", "3", "02h", "send.bin", "/TIME:60000"},
     0, PRE "rXp.pC", OUT "4 bytes transferred\n", 2, 60000UL, 4, 0, 0},
    {"clear", 4, {"x", "/CLEAR", "3", "81h"},
     0, PRE "Hp.pC", IN "Endpoint halt cleared\n", 0x81, 0, 0, 0, 0},
    {"queue refill", 8, {"x", "/QUEUE", "3", "81h", "513", "3", "5", "/TIME:250"},
     0, PRE "RRRp.pR.pR.p.p.pC", IN "20\n1 bytes transferred\n30 81\n2 bytes transferred\n"
         "0 bytes transferred\n50 81 A2 03\n4 bytes transferred\n60 81 A2 03 04\n5 bytes transferred\n12 bytes transferred\n",
     0x81, 250, 513, 3, 5},
    {"in-driver benchmark", 8, {"x", "-BENCH", "3", "81h", "512", "4", "9", "/TIME:30000"},
     0, PRE "Bp.pC", IN "9 transfers, 4098 bytes, 4 ms, peak depth 3\n1024500 bytes/s\n",
     0x81, 30000, 512, 4, 9},
    {"benchmark out", 7, {"x", "/BENCH", "3", "2", "512", "1", "1"},
     0, PRE "Bp.pC", OUT "1 transfers, 512 bytes, 0 ms, peak depth 1\n"
         "Elapsed time below clock resolution\n", 2, 0, 512, 1, 1},
    {"one queued read", 7, {"x", "/QUEUE", "3", "81h", "1", "8", "1"},
     0, PRE "Rp.pC", IN "20\n1 bytes transferred\n1 bytes transferred\n", 0x81, 0, 1, 8, 1},
    {"short control read to file", 9, {"x", "/CTRL", "3", "80h", "6", "100h", "0", "2", "/FILE:recv.bin"},
     0, PRE "Sp.pwC", DEV "1 bytes transferred\n", 0x01000680UL, 0, 2, 0, 0},
    {"depth eight wraps", 7, {"x", "/QUEUE", "3", "81h", "512", "8", "10"},
     0, PRE "RRRRRRRRp.pR.pR.p.p.p.p.p.p.p.pC", IN "20\n1 bytes transferred\n30 81\n2 bytes transferred\n"
         "0 bytes transferred\n50 81 A2 03\n4 bytes transferred\n60 81 A2 03 04\n5 bytes transferred\n"
         "70 81 A2 03 04 05\n6 bytes transferred\n80 81 A2 03 04 05 06\n7 bytes transferred\n"
         "90 81 A2 03 04 05 06 07\n8 bytes transferred\nA0 81 A2 03 04 05 06 07 08\n9 bytes transferred\n"
         "B0 81 A2 03 04 05 06 07 08 09\n10 bytes transferred\n52 bytes transferred\n",
     0x81, 0, 512, 8, 10},
    {"queue appends in order", 9, {"x", "/QUEUE", "3", "81h", "513", "3", "5", "/TIME:250", "/FILE:recv.bin"},
     0, PRE "RRRp.pwR.pwR.pw.pw.pwC", IN QUEUE_COUNTS, 0x81, 250, 513, 3, 5}
};

struct faults {
    char reply_on, stop_on;
    unsigned invocation, stop_at, reply, version, public_version, close_busy;
    int close_unacknowledged;
    unsigned long detail, file_length;
    enum xf_file_status read_status, write_status;
    int no_driver, ax_only, bench_status, detached, inconsistent, empty, small, no_buffer;
};

struct fake_ticket {
    unsigned long id, request;
    unsigned fn;
    int in;
};

struct fake {
    const struct fixture *f;
    struct faults fault;
    const char *trace;
    char output[1200];
    unsigned stop_count, fault_count;
    unsigned tick, last_poll, polls, started, finished;
    unsigned seen, count, cancelled_tickets, close_attempts, writes;
    unsigned long handle;
    struct fake_ticket ticket[8];
    int cancelled;
};

static unsigned checks;
static unsigned char data[65536UL];

static void need(const struct fake *m, int ok, const char *what)
{
    checks++;
    if (!ok) {
        printf("FAIL %s: %s (trace remaining '%s')\n", m->f->name, what, m->trace);
        exit(1);
    }
}

static void event(struct fake *m, char actual)
{
    char message[60];
    sprintf(message, "expected event '%c', got '%c'", *m->trace ? *m->trace : '$', actual);
    need(m, *m->trace == actual, message);
    m->trace++;
    if (actual == m->fault.stop_on && ++m->stop_count == m->fault.stop_at)
        m->cancelled = 1;
}

static unsigned reply(struct rdcu_apireq *q, unsigned status, unsigned long detail)
{
    q->status = status;
    q->retlen = detail;
    return status;
}

static unsigned char pattern(unsigned long i)
{
    return i == 1 ? 0x81 : i == 2 ? 0xA2 : (unsigned char)i;
}

static unsigned poll(struct fake *m, struct rdcu_apireq *q, void *buf)
{
    struct fake_ticket *t = &m->ticket[0];
    unsigned long actual = 0, needed = 0;
    unsigned long i;
    unsigned fn = t->fn;

    need(m, !m->polls || m->tick > m->last_poll, "polls separated by a tick");
    m->last_poll = m->tick;
    m->polls++;
    need(m, m->count != 0, "poll has a live ticket");
    if (q->arg1 != t->id) return reply(q, RDCU_E_BADARG, t->id);
    if (fn == RDCU_FN_USB_BENCH) needed = sizeof(struct rdcu_usbbench_result);
    else if (t->in) needed = t->request;
    need(m, q->buflen == needed && !!buf == !!needed, "poll payload capacity/direction");
    need(m, q->arg2 == (needed > 512 ? 1UL : 0UL), "poll copy bound");
    if (m->polls == 1) return reply(q, RDCU_E_PENDING, 0);

    if (fn == RDCU_FN_USB_BENCH) {
        struct rdcu_usbbench_result *res = buf;
        res->bytes_moved = m->f->count == 1 ? 512 : 4098;
        res->elapsed_ms = m->f->count == 1 ? 0 : 4;
        res->completed = m->f->count;
        res->peak_active = m->f->count == 1 ? 1 : 3;
        res->status = m->fault.bench_status;
        if (res->status == RDCU_E_BUSY) {
            res->bytes_moved = res->elapsed_ms = res->completed = 0;
            res->peak_active = 0;
        }
        actual = sizeof(*res);
    } else if (fn == RDCU_FN_USB_READQ) {
        actual = m->finished == 2 ? 0 : m->finished + 1;
    } else if (t->in) {
        actual = t->request == 65536UL ? t->request : t->request - (t->request != 0);
    } else actual = t->request;
    if (t->in)
        for (i = 0; i < actual; i++)
            ((unsigned char *)buf)[i] = fn == RDCU_FN_USB_READQ && i == 0 ?
                                        (unsigned char)(0x20 + m->finished * 16) : pattern(i);

    m->finished++;
    m->count--;
    memmove(t, t + 1, m->count * sizeof(*t));
    if (m->fault.detached && !m->count) m->handle = 0;
    return reply(q, RDCU_E_OK, actual);
}

static unsigned start_ticket(struct fake *m, struct rdcu_apireq *q, void *buf)
{
    struct fake_ticket *t;
    unsigned long n;
    int in = (q->arg1 & 0x80) != 0;
    unsigned fn = q->fn;

    need(m, q->arg1 == m->f->arg1, "setup or endpoint");
    need(m, q->arg2 == (fn == RDCU_FN_USB_BENCH ? 0 : m->f->arg2), "index/timeout word");
    need(m, m->count < 8, "at most eight outstanding tickets");
    if (fn == RDCU_FN_USB_RESETEP) {
        need(m, !buf && !q->buflen, "reset has no payload");
    } else if (fn == RDCU_FN_USB_BENCH) {
        struct rdcu_usbbench *b = buf;
        need(m, buf && q->buflen == sizeof(*b), "benchmark settings buffer");
        need(m, b->count == m->f->count && b->depth == m->f->depth && b->reserved == 0 &&
                b->timeout_ms == m->f->arg2 && b->bytes_per_transfer == m->f->size,
             "benchmark settings");
    } else {
        unsigned long length = m->fault.empty ? 0 : m->f->size;
        need(m, q->buflen == length, "start length");
        need(m, !!buf == (!in && length != 0), "start buffer direction");
        if (buf)
            for (n = 0; n < length; n++) need(m, ((unsigned char *)buf)[n] == pattern(n), "OUT byte");
    }
    t = &m->ticket[m->count++];
    t->id = FIRST_TICKET + m->started++;
    t->request = q->buflen;
    t->fn = fn;
    t->in = in && fn != RDCU_FN_USB_RESETEP && fn != RDCU_FN_USB_BENCH;
    return reply(q, RDCU_E_OK, t->id);
}

static unsigned driver(void *ctx, struct rdcu_apireq *q, void *buf)
{
    struct fake *m = ctx;
    char kind;
    unsigned i;
    unsigned char *desc;
    struct rdcu_info *info;
    struct rdcu_usbident *ident;
    struct rdcu_usbnode *nodes;

    switch (q->fn) {
    case RDCU_FN_INFO: kind = 'i'; break;
    case RDCU_FN_USBTREE: kind = 'T'; break;
    case RDCU_FN_USBDESC: kind = 'D'; break;
    case RDCU_FN_USB_IDENT: kind = 'I'; break;
    case RDCU_FN_USB_OPEN: kind = 'O'; break;
    case RDCU_FN_USB_CLOSE: kind = 'C'; break;
    case RDCU_FN_USB_CONTROL: kind = 'S'; break;
    case RDCU_FN_USB_XFER: kind = 'X'; break;
    case RDCU_FN_USB_RESETEP: kind = 'H'; break;
    case RDCU_FN_USB_BENCH: kind = 'B'; break;
    case RDCU_FN_USB_READQ: kind = 'R'; break;
    case RDCU_FN_USB_POLL: kind = 'p'; break;
    case RDCU_FN_USB_CANCEL: kind = 'K'; break;
    default: need(m, 0, "unexpected function"); return RDCU_E_BADFN;
    }
    need(m, !m->cancelled || kind == 'C' || kind == 'K', "only cancel/close after Ctrl+C");
    event(m, kind);
    need(m, q->rsv == 0 && q->buf == 0 && q->retlen == 0, "fresh request");
    need(m, q->status == 0xFFFFU, "unwritten status sentinel");
    if (kind == 'C' && ++m->close_attempts <= m->fault.close_busy) {
        if (m->close_attempts & 1) return RDCU_E_BUSY; /* untouched reentry sentinel */
        return reply(q, RDCU_E_BUSY, 5);
    }
    if (kind == m->fault.reply_on &&
        (++m->fault_count == m->fault.invocation || !m->fault.invocation)) {
        if (m->fault.ax_only) return m->fault.reply;
        if (kind == 'C' && m->fault.reply == RDCU_E_AWAY) {
            m->handle = 0;
            m->count = 0;
        }
        return reply(q, m->fault.reply, m->fault.detail);
    }
    if (kind == 'i' || kind == 'T' || kind == 'D' || kind == 'I')
        need(m, !q->arg1 && !q->arg2, "reserved inputs zero");

    switch (kind) {
    case 'i':
        info = buf;
        need(m, !q->arg0 && buf && q->buflen == sizeof(*info), "INFO request");
        memset(info, 0, sizeof(*info));
        info->version = m->fault.version ? m->fault.version : 9;
        return reply(q, RDCU_E_OK, sizeof(*info));
    case 'T':
        nodes = buf;
        need(m, !q->arg0 && buf && q->buflen >= 5 * sizeof(*nodes), "tree capacity");
        memset(nodes, 0, 5 * sizeof(*nodes));
        nodes[0].type = RDCU_UN_HC;
        nodes[0].id = RDCU_ID_HC;
        nodes[1].type = RDCU_UN_PORT;
        nodes[1].id = RDCU_ID_PORT;
        for (i = 2; i < 5; i++) {
            nodes[i].type = RDCU_UN_DEV;
            nodes[i].id = i + 1;
        }
        return reply(q, RDCU_E_OK, 5 * sizeof(*nodes));
    case 'I':
        ident = buf;
        i = 3 + m->seen++;
        need(m, q->arg0 == i && buf, "IDENT id and buffer");
        if (q->buflen < sizeof(*ident)) return reply(q, RDCU_E_SMALL, sizeof(*ident));
        if (i == 5) return reply(q, RDCU_E_NODEV, 0);
        ident->generation = GENERATION;
        ident->vid = 0x1234;
        ident->pid = 0xBEEF;
        ident->flags = i == 3 ? RDCU_USB_IDENT_ELIGIBLE : RDCU_USB_IDENT_QUEUEOK;
        ident->max_control = 4096;
        ident->max_transfer = m->fault.small ? 512 : 65536UL;
        return reply(q, RDCU_E_OK, sizeof(*ident));
    case 'D':
        desc = buf;
        need(m, q->arg0 == 3 && buf && q->buflen >= 24, "descriptor request");
        memset(desc, 0, 24);
        desc[0] = desc[2] = 18;
        desc[3] = 1;
        desc[10] = 0x34;
        desc[11] = 0x12;
        desc[12] = 0xEF;
        desc[13] = m->fault.inconsistent ? 0xAA : 0xBE;
        return reply(q, RDCU_E_OK, 24);
    case 'O':
        need(m, !m->handle && q->arg0 == 3 && q->arg1 == GENERATION &&
                !q->arg2 && !buf && !q->buflen, "open with generation and default lease");
        m->handle = HANDLE;
        return reply(q, RDCU_E_OK, m->handle);
    case 'C':
        need(m, q->arg0 == HANDLE && !q->arg1 && !q->arg2 && !buf && !q->buflen,
             "close arguments");
        if (!m->handle) return reply(q, RDCU_E_NODEV, 0);
        m->handle = 0;
        m->count = 0;
        return reply(q, RDCU_E_OK, 0);
    }
    need(m, m->handle && q->arg0 == m->handle, "use live handle, not the device id");
    if (kind == 'K') {
        need(m, m->cancelled_tickets < m->count &&
                q->arg1 == m->ticket[m->cancelled_tickets].id &&
                !q->arg2 && !buf && !q->buflen, "cancel the live tickets in order");
        m->cancelled_tickets++;
        return reply(q, RDCU_E_OK, 0);
    }
    if (kind == 'p') return poll(m, q, buf);
    return start_ticket(m, q, buf);
}

static void wait_tick(void *ctx)
{
    struct fake *m = ctx;
    event(m, '.');
    m->tick++;
}

static int stopped(void *ctx)
{
    return ((struct fake *)ctx)->cancelled;
}

static enum xf_file_status read_file(void *ctx, const char *path, unsigned char *buffer,
                                    unsigned long limit, unsigned long *length)
{
    struct fake *m = ctx;
    unsigned long i;
    event(m, 'r');
    need(m, !strcmp(path, "send.bin") && buffer == data, "read named file");
    need(m, limit == (m->f->arg1 == 2 ? 65536UL : m->f->size), "input byte cap");
    *length = m->fault.empty ? 0 : m->fault.file_length ? m->fault.file_length : 4;
    if (*length > limit) return XF_FILE_SIZE;
    for (i = 0; i < *length; i++) buffer[i] = pattern(i);
    return m->fault.read_status;
}

static enum xf_file_status write_file(void *ctx, const char *path, const unsigned char *buffer,
                                     unsigned long length, int append)
{
    struct fake *m = ctx;
    unsigned long i;
    event(m, 'w');
    need(m, !strcmp(path, "recv.bin") && buffer == data, "write named file");
    need(m, append == (m->f->depth != 0), "append only for queued reads");
    if (append) {
        m->writes++;
        need(m, m->writes == m->finished, "one append per read, in request order");
        need(m, length == (m->writes == 3 ? 0 : m->writes), "queued output actual size");
    } else {
        need(m, length == (m->f->size == 65536UL ? 65536UL : m->f->size - 1), "output actual size");
    }
    for (i = 0; i < length; i++)
        need(m, buffer[i] == (append && !i ? 0x20 + (m->writes - 1) * 16 : pattern(i)), "saved IN byte");
    return m->fault.write_status;
}

static void line(void *ctx, const char *text, const char *path)
{
    struct fake *m = ctx;
    unsigned long need_space = strlen(m->output) + strlen(text) + (path ? strlen(path) : 0) + 2;
    need(m, need_space <= sizeof(m->output), "output fits test buffer");
    strcat(m->output, text);
    if (path) strcat(m->output, path);
    strcat(m->output, "\n");
}

static void run(struct fixture f, const struct faults *fault)
{
    struct fake m;
    struct xf_io io;
    struct xf_args a;
    int rc;
    memset(&m, 0, sizeof(m));
    m.f = &f;
    m.trace = f.trace;
    if (fault) m.fault = *fault;
    io.ctx = &m;
    io.data = m.fault.no_buffer ? NULL : data;
    io.version = m.fault.no_driver ? 0 : m.fault.public_version ? m.fault.public_version : 9;
    io.call = driver;
    io.wait = wait_tick;
    io.cancelled = stopped;
    io.read = read_file;
    io.write = write_file;
    io.line = line;
    need(&m, xf_args(f.argc, f.argv, &a, &io) == XF_OK, "expected valid arguments");
    rc = xf_run(&a, &io);
    need(&m, rc == f.rc, "exit code");
    need(&m, *m.trace == 0, "entire expected trace");
    if (m.fault.close_unacknowledged)
        need(&m, m.handle == HANDLE, "the lease is still live after unacknowledged CLOSE");
    else
        need(&m, !m.handle && !m.count, "nothing left open");
    if (strcmp(m.output, f.output)) {
        printf("FAIL %s: output was\n%sExpected\n%s", f.name, m.output, f.output);
        exit(1);
    }
    checks++;
}

static void variant(unsigned base, const char *name, int rc, const char *trace,
                    const char *output, const struct faults *fault)
{
    struct fixture f = cases[base];
    f.name = name;
    f.rc = rc;
    f.trace = trace;
    f.output = output;
    run(f, fault);
}

static void failure_vectors(void)
{
    struct faults f;
    memset(&f, 0, sizeof(f));
    f.version = 8;
    variant(1, "old INFO", 2, "i", OLD, &f);
    f.version = 9;
    f.public_version = 8;
    variant(1, "old public block", 2, "i", OLD, &f);
    f.no_driver = 1;
    variant(1, "no driver", 2, "", OLD, &f);

    memset(&f, 0, sizeof(f));
    f.no_buffer = 1;
    variant(1, "conventional buffer unavailable", 2, "i", "USB request failed (status 3, detail 0)\n", &f);

    memset(&f, 0, sizeof(f));
    f.reply_on = 'O';
    f.reply = RDCU_E_BUSY;
    f.detail = 2;
    variant(4, "open draining", 2, "iIDO", "USB request failed (status 5, detail 2)\n", &f);
    f.invocation = 1;
    f.detail = 5;
    variant(4, "open deferred", 0, "iIDO.OSp.pC", cases[4].output, &f);
    f.ax_only = 1;
    f.reply_on = 'C';
    variant(4, "close shell reentry", 0, PRE "Sp.pC.C", cases[4].output, &f);

    memset(&f, 0, sizeof(f));
    f.inconsistent = 1;
    variant(4, "descriptor changed", 2, "iID", "USB request failed (status 2, detail 0)\n", &f);
    f.inconsistent = 0;
    f.small = 1;
    variant(8, "advertised data ceiling", 2, PRE "C", IN "USB request failed (status 9, detail 0)\n", &f);

    memset(&f, 0, sizeof(f));
    f.reply_on = 'p';
    f.invocation = 2;
    f.reply = RDCU_E_SMALL;
    f.detail = 65536UL;
    variant(5, "short completion buffer", 2, PRE "Xp.pC", IN "USB request failed (status 4, detail 65536)\n", &f);
    f.reply = RDCU_E_USBSTALL;
    f.detail = 0;
    variant(8, "queue stalls on oldest", 2, PRE "RRRp.pC", IN "USB request failed (status 11, detail 0)\n", &f);
    f.reply = RDCU_E_NODEV;
    variant(5, "read loses its device", 2, PRE "Xp.pC", IN "USB request failed (status 2, detail 0)\n", &f);
    f.reply = RDCU_E_XFERCANCEL;
    variant(5, "driver reports cancellation", 2, PRE "Xp.pC", IN CANCELLED, &f);
    f.reply_on = 'R';
    f.reply = RDCU_E_BUSY;
    f.detail = 4;
    variant(8, "queue allocation refused", 2, PRE "RRC", IN "USB request failed (status 5, detail 4)\n", &f);

    memset(&f, 0, sizeof(f));
    f.reply_on = 'H';
    f.reply = RDCU_E_USBSTALL;
    variant(7, "request refused before ticket", 2, PRE "HC", IN "USB request failed (status 11, detail 0)\n", &f);
    memset(&f, 0, sizeof(f));
    f.reply_on = 'C';
    f.reply = RDCU_E_AWAY;
    variant(7, "DOS gate withdraws at close", 2, cases[7].trace,
            IN "Endpoint halt cleared\n" CLOSE_WARNING, &f);
    memset(&f, 0, sizeof(f));
    f.detached = 1;
    variant(5, "last detached read retires handle", 0, cases[5].trace, cases[5].output, &f);
    f.detached = 0;
    f.bench_status = RDCU_E_USBSTALL;
    variant(9, "benchmark terminal stall", 2, cases[9].trace,
            IN "9 transfers, 4098 bytes, 4 ms, peak depth 3\n1024500 bytes/s\n"
            "USB request failed (status 11, detail 0)\n", &f);
    f.bench_status = RDCU_E_BUSY;
    variant(9, "benchmark terminal quota refusal", 2, cases[9].trace,
            IN "0 transfers, 0 bytes, 0 ms, peak depth 0\nElapsed time below clock resolution\n"
            "USB request failed (status 5, detail 6)\n", &f);

    memset(&f, 0, sizeof(f));
    f.file_length = 3;
    variant(3, "control source short", 2, PRE "rC",
            DEV "Input file length does not match the control request\n", &f);
    f.file_length = 5;
    variant(3, "control source long", 2, PRE "rC",
            DEV "Input file length does not match the control request\n", &f);
    f.file_length = 0;
    f.read_status = XF_FILE_OPEN;
    variant(6, "cannot open source file", 2, PRE "rC", OUT "Cannot open input file: send.bin\n", &f);
    f.read_status = XF_FILE_IO;
    variant(6, "critical input error returns to CLOSE", 2, PRE "rC", OUT "Cannot read input file: send.bin\n", &f);
    f.read_status = XF_FILE_SIZE;
    variant(6, "oversize OUT file", 2, PRE "rC", OUT "USB request failed (status 9, detail 0)\n", &f);
    f.read_status = XF_FILE_OK;
    f.empty = 1;
    variant(6, "empty OUT file", 0, cases[6].trace, OUT "0 bytes transferred\n", &f);
    f.empty = 0;
    f.write_status = XF_FILE_OPEN;
    variant(5, "cannot create destination", 2, cases[5].trace, IN "Cannot create output file: recv.bin\n", &f);
    f.write_status = XF_FILE_IO;
    variant(5, "critical output error returns to CLOSE", 2, cases[5].trace, IN "Cannot write output file: recv.bin\n", &f);
    variant(14, "queued output file error still closes", 2, PRE "RRRp.pwC",
            IN "Cannot write output file: recv.bin\n", &f);
}

static void close_retry_vectors(void)
{
    struct faults f;
    char trace[200];
    unsigned i;

    memset(&f, 0, sizeof(f));
    f.close_busy = 25;
    strcpy(trace, PRE "Hp.p");
    for (i = 0; i < 25; i++) strcat(trace, "C.");
    strcat(trace, "C");
    variant(7, "close succeeds after the ordinary retry budget", 0, trace, cases[7].output, &f);

    f.close_busy = 91;
    f.close_unacknowledged = 1;
    f.read_status = XF_FILE_IO;
    strcpy(trace, PRE "r");
    for (i = 0; i < 90; i++) strcat(trace, "C.");
    strcat(trace, "C");
    variant(6, "unacknowledged close after file error", 2, trace,
            OUT "Cannot read input file: send.bin\n" CLOSE_WARNING, &f);
    f.stop_on = 'r';
    f.stop_at = 1;
    variant(6, "unacknowledged close after Ctrl+C", 2, trace, OUT CLOSE_WARNING CANCELLED, &f);
}

static void cancel_vectors(void)
{
    struct faults f;
    memset(&f, 0, sizeof(f));
    f.stop_at = 1;
    f.stop_on = 'i';
    variant(5, "interrupt during INFO", 2, "i", CANCELLED, &f);
    f.stop_on = 'O';
    variant(5, "interrupt during OPEN", 2, PRE "C", CANCELLED, &f);
    f.stop_on = 'R';
    f.stop_at = 2;
    variant(8, "interrupt during refill", 2, PRE "RRKKC", IN CANCELLED, &f);
    f.stop_on = '.';
    f.stop_at = 1;
    variant(8, "interrupt during wait", 2, PRE "RRRp.KKKC", IN CANCELLED, &f);
    f.stop_on = 'p';
    f.stop_at = 2;
    variant(8, "interrupt during successful poll", 2, PRE "RRRp.pKKC", IN CANCELLED, &f);
    f.stop_on = 'r';
    f.stop_at = 1;
    variant(3, "interrupt during file input", 2, PRE "rC", DEV CANCELLED, &f);
    f.stop_on = 'w';
    variant(5, "interrupt during file output", 2, PRE "Xp.pwC", IN CANCELLED, &f);
    f.stop_on = 'C';
    variant(7, "interrupt during close", 2, cases[7].trace,
            IN "Endpoint halt cleared\n" CANCELLED, &f);
    f.stop_on = 'X';
    f.reply_on = 'X';
    f.reply = RDCU_E_BUSY;
    f.ax_only = 1;
    variant(5, "interrupt during busy call", 2, PRE "XC", IN CANCELLED, &f);
}

static void parse_vectors(void)
{
    static struct {
        int argc;
        char *argv[11];
    } rejected[] = {
        {3, {"x", "/LIST", "/?"}},
        {2, {"x", "/LISTING"}},
        {2, {"x", "LIST"}},
        {2, {"x", "/TIME:0"}},
        {3, {"x", "/LIST", "/FILE:x"}},
        {5, {"x", "/IN", "4000h", "81h", "1"}},
        {5, {"x", "/IN", "0", "81h", "1"}},
        {5, {"x", "/IN", "3", "0x", "1"}},
        {5, {"x", "/IN", "3", "h", "1"}},
        {5, {"x", "/IN", "3", "91h", "1"}},
        {5, {"x", "/IN", "3", "181h", "1"}},
        {5, {"x", "/IN", "3", "80h", "1"}},
        {5, {"x", "/IN", "3", "1h", "1"}},
        {5, {"x", "/IN", "3", "81h", "0"}},
        {5, {"x", "/IN", "3", "81h", "65537"}},
        {5, {"x", "/IN", "3", "81h", "4294967297"}},
        {5, {"x", "/IN", "3", "81h", "0x100000001"}},
        {5, {"x", "/IN", "3", "81h", "81z"}},
        {5, {"x", "/IN", "3", "81h", "1A"}},
        {5, {"x", "/IN", "3", "81h", "+1"}},
        {5, {"x", "/IN", "3", "81h", "0x1h"}},
        {6, {"x", "/IN", "3", "81h", "1", "/TIME:60001"}},
        {7, {"x", "/IN", "3", "81h", "1", "/TIME:1", "/TIME:2"}},
        {7, {"x", "/IN", "3", "81h", "1", "/FILE:a", "/FILE:b"}},
        {6, {"x", "/IN", "3", "81h", "1", "/FILE:"}},
        {4, {"x", "/OUT", "3", "02h"}},
        {5, {"x", "/OUT", "3", "02h", "/FILE:a"}},
        {5, {"x", "/OUT", "3", "81h", "a"}},
        {6, {"x", "/OUT", "3", "2", "a", "/FILE:b"}},
        {5, {"x", "/CLEAR", "3", "81h", "/TIME:1"}},
        {7, {"x", "/QUEUE", "3", "1", "1", "1", "1"}},
        {7, {"x", "/QUEUE", "3", "81h", "1", "9", "1"}},
        {7, {"x", "/QUEUE", "3", "81h", "1", "0", "1"}},
        {7, {"x", "/QUEUE", "3", "81h", "1", "1", "0"}},
        {7, {"x", "/BENCH", "3", "81h", "1", "1", "65536"}},
        {8, {"x", "/CTRL", "3", "140h", "1", "0", "0", "0"}},
        {8, {"x", "/CTRL", "3", "40h", "100h", "0", "0", "0"}},
        {8, {"x", "/CTRL", "3", "80h", "1", "10000h", "0", "0"}},
        {8, {"x", "/CTRL", "3", "80h", "1", "0", "10000h", "0"}},
        {8, {"x", "/CTRL", "3", "80h", "1", "0", "0", "4097"}},
        {8, {"x", "/CTRL", "3", "40h", "1", "0", "0", "1"}}
    };
    struct xf_args a;
    struct xf_io io;
    struct fake m;
    unsigned i;
    memset(&m, 0, sizeof(m));
    memset(&io, 0, sizeof(io));
    m.f = &cases[0];
    m.trace = "";
    io.ctx = &m;
    io.line = line;
    for (i = 0; i < sizeof(rejected) / sizeof(rejected[0]); i++) {
        m.output[0] = 0;
        checks++;
        if (xf_args(rejected[i].argc, rejected[i].argv, &a, &io) != XF_USAGE) {
            printf("FAIL invalid argument vector %u was accepted\n", i);
            exit(1);
        }
        need(&m, !strcmp(m.output, "Invalid arguments. Use RDCUXFER /? for help.\n"),
             "invalid argument diagnostic");
    }
}

int main(void)
{
    unsigned i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) run(cases[i], NULL);
    parse_vectors();
    failure_vectors();
    close_retry_vectors();
    cancel_vectors();
    printf("xfertest: %u checks passed\n", checks);
    return 0;
}
