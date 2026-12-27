/* rdcuxfr.c - command line, call sequences and output of RDCUXFER.EXE.
   Written new in rdc-usb-dos. The wording is the maintainers' approved
   wording of design record 0045, section 7.1. */
#include <stdio.h>
#include <string.h>
#include "rdcuxfr.h"

#define XF_LEGACY_CAP 65535UL
#define XF_CONTEXT_BUSY 5UL
#define XF_NO_REPLY 0xFFFFU

static const struct {
    const char *name, *help;
    unsigned operands;
} operations[] = {
    {"?", "/? Show this help.", 0},
    {"LIST", "/LIST List devices available for transfers.", 0},
    {"CTRL", "/CTRL id type request value index length Send a control request.", 6},
    {"IN", "/IN id ep length Read from a bulk or interrupt endpoint.", 3},
    {"OUT", "/OUT id ep file Send data from the named file.", 3},
    {"CLEAR", "/CLEAR id ep Clear an endpoint halt.", 2},
    {"QUEUE", "/QUEUE id ep length depth count [/FILE:path] Read with queued requests.", 5},
    {"BENCH", "/BENCH id ep length depth count Measure a bulk endpoint.", 5}
};

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int prefix(const char *s, const char *key)
{
    while (*key)
        if (upper(*s++) != *key++) return 0;
    return 1;
}

static int number(const char *s, unsigned long *value)
{
    unsigned radix = 10;
    unsigned long n = 0;
    const char *end = s + strlen(s);

    if (prefix(s, "0X")) {
        s += 2;
        radix = 16;
    } else if (end > s && upper(end[-1]) == 'H') {
        end--;
        radix = 16;
    }
    if (s == end) return 0;
    for (; s < end; s++) {
        int c = upper(*s);
        unsigned digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return 0;
        if (digit >= radix || n > (0xFFFFFFFFUL - digit) / radix) return 0;
        n = n * radix + digit;
    }
    *value = n;
    return 1;
}

static int parse(int argc, char **argv, struct xf_args *a)
{
    int i, have_op = 0;
    const char *file = NULL;
    unsigned op;
    unsigned long n[6];

    memset(a, 0, sizeof(*a));
    for (i = 1; i < argc; i++) {
        const char *s = argv[i];
        unsigned k, count;
        if (*s != '/' && *s != '-') return XF_USAGE;
        s++;
        if (prefix(s, "TIME:")) {
            if (a->timeout || !number(s + 5, &a->timeout) ||
                !a->timeout || a->timeout > RDCU_USB_TIMEOUT_MAX) return XF_USAGE;
            continue;
        }
        if (prefix(s, "FILE:")) {
            if (file || !s[5]) return XF_USAGE;
            file = s + 5;
            continue;
        }
        if (have_op) return XF_USAGE;
        for (op = XF_HELP; op <= XF_BENCH; op++)
            if (prefix(s, operations[op].name) && strlen(s) == strlen(operations[op].name))
                break;
        if (op > XF_BENCH) return XF_USAGE;
        a->op = op;
        have_op = 1;

        count = operations[op].operands;
        if (count >= (unsigned)(argc - i)) return XF_USAGE;
        for (k = 0; k < count; k++) {
            const char *arg = argv[++i];
            if (op == XF_OUT && k == 2) {
                if (!*arg || *arg == '/' || *arg == '-') return XF_USAGE;
                a->file = arg;
            } else if (!number(arg, &n[k])) return XF_USAGE;
        }
        if (!count) continue;
        if (!n[0] || n[0] >= RDCU_ID_HC) return XF_USAGE;
        a->id = (unsigned)n[0];
        if (op == XF_CTRL) {
            if (n[1] > 255 || n[2] > 255 || n[3] > 65535UL || n[4] > 65535UL ||
                n[5] > RDCU_USB_CONTROL_MAX) return XF_USAGE;
            a->type = (unsigned)n[1];
            a->request = (unsigned)n[2];
            a->value = (unsigned)n[3];
            a->index = (unsigned)n[4];
            a->length = n[5];
            continue;
        }
        if (n[1] > 255 || (n[1] & 0x70) || !(n[1] & 0x0F)) return XF_USAGE;
        a->ep = (unsigned)n[1];
        if ((op == XF_OUT && (a->ep & 0x80)) ||
            ((op == XF_IN || op == XF_QUEUE) && !(a->ep & 0x80))) return XF_USAGE;
        if (op == XF_IN || op == XF_QUEUE || op == XF_BENCH) {
            if (!n[2] || n[2] > RDCU_USB_DATA_MAX) return XF_USAGE;
            a->length = n[2];
        }
        if (op == XF_QUEUE || op == XF_BENCH) {
            if (!n[3] || n[3] > XF_DEPTH || !n[4] || n[4] > XF_COUNT) return XF_USAGE;
            a->depth = (unsigned)n[3];
            a->count = n[4];
        }
    }
    if (a->timeout && (a->op < XF_CTRL || a->op == XF_CLEAR)) return XF_USAGE;
    if (file && a->op != XF_CTRL && a->op != XF_IN && a->op != XF_QUEUE) return XF_USAGE;
    if (a->op == XF_CTRL && !(a->type & 0x80) && a->length && !file) return XF_USAGE;
    if (file) a->file = file;
    return XF_OK;
}

int xf_args(int argc, char **argv, struct xf_args *a, const struct xf_io *io)
{
    int rc = parse(argc, argv, a);
    if (rc != XF_OK) io->line(io->ctx, "Invalid arguments. Use RDCUXFER /? for help.", NULL);
    return rc;
}

struct xf_run {
    const struct xf_io *io;
    struct rdcu_apireq req;
    unsigned long handle;
    unsigned long ticket[XF_DEPTH];
    unsigned head, used;
    int polled;
};

static void line(const struct xf_run *r, const char *s)
{
    r->io->line(r->io->ctx, s, NULL);
}

static int stopped(const struct xf_run *r)
{
    return r->io->cancelled(r->io->ctx);
}

static int error(const struct xf_run *r, unsigned status, unsigned long detail)
{
    char text[70];
    if (stopped(r)) return XF_FAILED;
    if (status == RDCU_E_XFERCANCEL) line(r, "Transfer cancelled");
    else {
        sprintf(text, "USB request failed (status %u, detail %lu)", status, detail);
        line(r, text);
    }
    return XF_FAILED;
}

static unsigned call(struct xf_run *r, unsigned fn, unsigned long a0,
                     unsigned long a1, unsigned long a2, void *buffer, unsigned long length)
{
    unsigned status, tries = 0;
    unsigned retries = fn == RDCU_FN_USB_CLOSE ? 90 : RC_TRIES; /* about five seconds for CLOSE */
    int cleanup = fn == RDCU_FN_USB_CANCEL || fn == RDCU_FN_USB_CLOSE;
    for (;;) {
        memset(&r->req, 0, sizeof(r->req));
        if (!cleanup && stopped(r))
            return RDCU_E_XFERCANCEL;
        r->req.fn = fn;
        r->req.status = XF_NO_REPLY;
        r->req.arg0 = a0;
        r->req.arg1 = a1;
        r->req.arg2 = a2;
        r->req.buflen = length;
        status = r->io->call(r->io->ctx, &r->req, buffer);
        /* Only reentry and a deferred context promise that retry can help.
           A resource refusal must reach the caller with its reason intact. */
        if (status != RDCU_E_BUSY || tries == retries ||
            (r->req.status != XF_NO_REPLY && r->req.retlen != XF_CONTEXT_BUSY))
            return status;
        if (!cleanup && stopped(r))
            return RDCU_E_XFERCANCEL;
        tries++;
        r->io->wait(r->io->ctx);
    }
}

static void device(const struct xf_run *r, unsigned id, const struct rdcu_usbident *ident)
{
    char text[40];
    sprintf(text, "Device %u VID %04X PID %04X", id, (unsigned)ident->vid, (unsigned)ident->pid);
    line(r, text);
}

static unsigned identify(struct xf_run *r, unsigned id, struct rdcu_usbident *ident)
{
    unsigned status = call(r, RDCU_FN_USB_IDENT, id, 0, 0, ident, sizeof(*ident));
    if (!status && r->req.retlen != sizeof(*ident)) return RDCU_E_IO;
    return status;
}

static int list_devices(struct xf_run *r)
{
    const struct rdcu_usbnode *node = (const struct rdcu_usbnode *)r->io->data;
    struct rdcu_usbident ident;
    unsigned status;
    unsigned long count;

    status = call(r, RDCU_FN_USBTREE, 0, 0, 0, r->io->data, XF_LEGACY_CAP);
    if (status) return error(r, status, r->req.retlen);
    count = r->req.retlen / sizeof(*node);
    if (r->req.retlen > XF_LEGACY_CAP || r->req.retlen % sizeof(*node))
        return error(r, RDCU_E_IO, r->req.retlen);
    for (; count; count--, node++) {
        if (node->type != RDCU_UN_DEV) continue;
        status = identify(r, node->id, &ident);
        if (status == RDCU_E_NODEV) continue;   /* gone since the tree snapshot */
        if (status) return error(r, status, r->req.retlen);
        if (ident.flags & RDCU_USB_IDENT_ELIGIBLE) device(r, node->id, &ident);
    }
    return XF_OK;
}

static void hex(const struct xf_run *r, unsigned long length)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[48];
    unsigned long i = 0;
    while (i < length && !stopped(r)) {
        unsigned n = 0;
        do {
            unsigned byte = r->io->data[(unsigned)i++];
            text[n++] = digits[byte >> 4];
            text[n++] = digits[byte & 15];
            if (i == length || n == 47) break;
            text[n++] = ' ';
        } while (1);
        text[n] = 0;
        line(r, text);
    }
}

static void bytes(const struct xf_run *r, unsigned long length)
{
    char text[32];
    sprintf(text, "%lu bytes transferred", length);
    line(r, text);
}

static int file_error(const struct xf_run *r, const char *message, const char *path)
{
    r->io->line(r->io->ctx, message, path);
    return XF_FAILED;
}

static int load_file(struct xf_run *r, const struct xf_args *a, unsigned long limit,
                     unsigned long *length)
{
    enum xf_file_status status = r->io->read(r->io->ctx, a->file, r->io->data, limit, length);
    if (stopped(r)) return XF_FAILED;
    if (status == XF_FILE_OPEN) return file_error(r, "Cannot open input file: ", a->file);
    if (status == XF_FILE_IO) return file_error(r, "Cannot read input file: ", a->file);
    if (a->op == XF_CTRL && (status == XF_FILE_SIZE || *length != a->length)) {
        line(r, "Input file length does not match the control request");
        return XF_FAILED;
    }
    if (status == XF_FILE_SIZE) return error(r, RDCU_E_BADARG, 0);
    return XF_OK;
}

static int save_read(struct xf_run *r, const struct xf_args *a, unsigned long length)
{
    enum xf_file_status status;
    if (!a->file) hex(r, length);
    else {
        status = r->io->write(r->io->ctx, a->file, r->io->data, length, a->op == XF_QUEUE);
        if (stopped(r)) return XF_FAILED;
        if (status == XF_FILE_OPEN)
            return file_error(r, a->op == XF_QUEUE ? "Cannot open output file: " :
                              "Cannot create output file: ", a->file);
        if (status != XF_FILE_OK) return file_error(r, "Cannot write output file: ", a->file);
    }
    return XF_OK;
}

static unsigned start(struct xf_run *r, unsigned fn, unsigned long a1,
                      unsigned long a2, void *buffer, unsigned long length)
{
    unsigned status = call(r, fn, r->handle, a1, a2, buffer, length);
    if (!status) {
        if (!r->req.retlen) return RDCU_E_IO;
        r->ticket[(r->head + r->used) % XF_DEPTH] = r->req.retlen;
        r->used++;
    }
    return status;
}

static unsigned collect(struct xf_run *r, void *buffer, unsigned long length)
{
    unsigned status;
    do {
        if (r->polled && !stopped(r)) r->io->wait(r->io->ctx);
        r->polled = 1;
        status = call(r, RDCU_FN_USB_POLL, r->handle, r->ticket[r->head],
                      length > 512 ? RDCU_USB_POLL_LARGE : 0, buffer, length);
    } while (status == RDCU_E_PENDING);

    if (!status) {
        r->head = (r->head + 1) % XF_DEPTH;
        r->used--;
    }
    return status;
}

static int queue(struct xf_run *r, const struct xf_args *a)
{
    unsigned long collected = 0, total = 0;
    while (collected < a->count) {
        unsigned status;
        while (r->used < a->depth && r->used < a->count - collected) {
            status = start(r, RDCU_FN_USB_READQ, a->ep, a->timeout, NULL, a->length);
            if (status) return error(r, status, r->req.retlen);
        }
        status = collect(r, r->io->data, a->length);
        if (stopped(r)) return XF_FAILED;
        if (status) return error(r, status, r->req.retlen);
        if (r->req.retlen > a->length) return error(r, RDCU_E_IO, r->req.retlen);
        if (save_read(r, a, r->req.retlen) != XF_OK) return XF_FAILED;
        total += r->req.retlen;
        bytes(r, r->req.retlen);
        collected++;
    }
    bytes(r, total);
    return XF_OK;
}

static int benchmark(struct xf_run *r, const struct xf_args *a)
{
    struct rdcu_usbbench settings;
    struct rdcu_usbbench_result result;
    char text[80];
    unsigned status;
    unsigned long long rate;

    settings.bytes_per_transfer = a->length;
    settings.count = a->count;
    settings.timeout_ms = a->timeout;
    settings.depth = a->depth;
    settings.reserved = 0;
    status = start(r, RDCU_FN_USB_BENCH, a->ep, 0, &settings, sizeof(settings));
    if (!status) status = collect(r, &result, sizeof(result));
    if (stopped(r)) return XF_FAILED;
    if (status) return error(r, status, r->req.retlen);
    if (r->req.retlen != sizeof(result)) return error(r, RDCU_E_IO, r->req.retlen);
    sprintf(text, "%lu transfers, %lu bytes, %lu ms, peak depth %u",
            result.completed, result.bytes_moved, result.elapsed_ms, (unsigned)result.peak_active);
    line(r, text);
    if (!result.elapsed_ms) line(r, "Elapsed time below clock resolution");
    else {
        rate = (unsigned long long)result.bytes_moved * 1000 / result.elapsed_ms;
        if (rate > 0xFFFFFFFFUL) rate = 0xFFFFFFFFUL;
        sprintf(text, "%lu bytes/s", (unsigned long)rate);
        line(r, text);
    }
    if (result.status) return error(r, result.status, result.status == RDCU_E_BUSY ? 6 : 0);
    return XF_OK;
}

static int single(struct xf_run *r, const struct xf_args *a, unsigned long limit)
{
    unsigned fn = RDCU_FN_USB_XFER, status;
    unsigned long setup = a->ep, time = a->timeout, length = a->length;
    int in = a->op == XF_IN || (a->op == XF_CTRL && (a->type & 0x80));
    void *buffer = NULL;

    if (a->op == XF_CTRL) {
        fn = RDCU_FN_USB_CONTROL;
        setup = a->type | ((unsigned long)a->request << 8) | ((unsigned long)a->value << 16);
        time = a->index | (a->timeout << 16);
        if (!in) limit = a->length;
    } else if (a->op == XF_CLEAR) fn = RDCU_FN_USB_RESETEP;

    if (!in && a->file) {
        int rc = load_file(r, a, limit, &length);
        if (rc) return rc;
        if (length) buffer = r->io->data;
    }
    status = start(r, fn, setup, time, buffer, length);
    if (!status) status = collect(r, in && length ? r->io->data : NULL, in ? length : 0);
    if (stopped(r)) return XF_FAILED;
    if (status) return error(r, status, r->req.retlen);
    if (r->req.retlen > length) return error(r, RDCU_E_IO, r->req.retlen);
    if (a->op == XF_CLEAR) line(r, "Endpoint halt cleared");
    else {
        if (in && save_read(r, a, r->req.retlen)) return XF_FAILED;
        bytes(r, r->req.retlen);
    }
    return XF_OK;
}

static unsigned word(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static int transfer(struct xf_run *r, const struct xf_args *a)
{
    struct rdcu_usbident ident;
    unsigned long limit;
    unsigned status;
    char text[20];
    const unsigned char *desc = r->io->data;

    status = identify(r, a->id, &ident);
    if (status) return error(r, status, r->req.retlen);
    status = call(r, RDCU_FN_USBDESC, a->id, 0, 0, r->io->data, XF_LEGACY_CAP);
    if (status) return error(r, status, r->req.retlen);
    /* The blob starts with a length word and the 18-byte device descriptor.
       OPEN checks the same presentation generation again after inspection. */
    if (r->req.retlen < 20 || word(desc) != 18 || desc[2] != 18 || desc[3] != 1)
        return error(r, RDCU_E_IO, r->req.retlen);
    if (word(desc + 10) != ident.vid || word(desc + 12) != ident.pid)
        return error(r, RDCU_E_NODEV, 0);

    status = call(r, RDCU_FN_USB_OPEN, a->id, ident.generation, 0, NULL, 0);
    if (status) return error(r, status, r->req.retlen);
    if (!(r->req.retlen & RDCU_USB_HANDLE_BIT)) return error(r, RDCU_E_IO, r->req.retlen);
    r->handle = r->req.retlen;
    if (stopped(r)) return XF_FAILED;
    device(r, a->id, &ident);
    if (a->op != XF_CTRL) {
        sprintf(text, "Endpoint %02Xh", a->ep);
        line(r, text);
    }

    limit = a->op == XF_CTRL ? ident.max_control : ident.max_transfer;
    if (limit > RDCU_USB_DATA_MAX) limit = RDCU_USB_DATA_MAX;
    if (a->length > limit) return error(r, RDCU_E_BADARG, 0);
    if (a->op == XF_QUEUE) return queue(r, a);
    if (a->op == XF_BENCH) return benchmark(r, a);
    return single(r, a, limit);
}

static int run(struct xf_run *r, const struct xf_args *a)
{
    struct rdcu_info info;
    unsigned status, i;
    if (a->op == XF_HELP) {
        line(r, "RDCUXFER - Generic USB transfers (RDC)");
        line(r, "Usage: RDCUXFER /operation [arguments] [/TIME:ms] [/FILE:path]");
        for (i = XF_HELP; i <= XF_BENCH; i++) line(r, operations[i].help);
        line(r, "/TIME:ms Set the transfer or benchmark timeout in milliseconds.");
        line(r, "/FILE:path Name the control OUT input file or the IN or QUEUE output file.");
        return XF_USAGE;
    }
    if (stopped(r)) return XF_FAILED;
    if (!r->io->version) goto version;
    status = call(r, RDCU_FN_INFO, 0, 0, 0, &info, sizeof(info));
    if (stopped(r)) return XF_FAILED;
    if (r->io->version < RDCU_API_VERSION_09) goto version;
    if (status) return error(r, status, r->req.retlen);
    if (r->req.retlen < sizeof(info.version) || info.version < RDCU_API_VERSION_09)
        goto version;
    if (!r->io->data) return error(r, RDCU_E_IO, 0);
    return a->op == XF_LIST ? list_devices(r) : transfer(r, a);

version:
    line(r, "RDCUDOS interface 0.9 is required");
    return XF_FAILED;
}

int xf_run(const struct xf_args *a, const struct xf_io *io)
{
    struct xf_run r;
    unsigned i, status;
    int rc, cancelled;

    memset(&r, 0, sizeof(r));
    r.io = io;
    rc = run(&r, a);
    cancelled = stopped(&r);
    if (r.handle) {
        if (cancelled) {
            for (i = 0; i < r.used; i++)
                call(&r, RDCU_FN_USB_CANCEL, r.handle, r.ticket[(r.head + i) % XF_DEPTH], 0, NULL, 0);
        }
        status = call(&r, RDCU_FN_USB_CLOSE, r.handle, 0, 0, NULL, 0);
        /* NODEV also acknowledges that this handle is no longer live. */
        if (status != RDCU_E_OK && status != RDCU_E_NODEV) {
            char warning[96];
            sprintf(warning, "USB CLOSE not acknowledged. The handle lease is %u seconds.",
                    (unsigned)RDCU_USB_LEASE_DEFAULT); /* record 0045 section 7.1 */
            line(&r, warning);
            rc = XF_FAILED;
        }
    }
    if (stopped(&r)) {
        line(&r, "Transfer cancelled");
        return XF_FAILED;
    }
    return rc;
}
