/* rdcuserp.c - the DOS USB serial port view (record 0047).
   Written new in rdc-usb-dos. The console wording is DRAFT. */
#include <string.h>
#include "rdcuserp.h"

static struct rdcu_apireq req;

static void usage(FILE *out)
{
    fputs("Usage: RDCUSERP\n"
          "       RDCUSERP /RATE port bps\n"
          "       RDCUSERP /?\n"
          "Use 0 bps to show the configured rate.\n"
          "A program that calls INT 14h function 00h (most terminal programs)\n"
          "cancels the rate override.\n", out);
}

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

static int switch_is(const char *s, const char *key)
{
    return prefix(s, key) && !s[strlen(key)];
}

static int decimal(const char *s, unsigned long *value)
{
    unsigned long n = 0;
    if (!*s) return 0;
    while (*s) {
        unsigned digit = (unsigned)(*s++ - '0');
        if (digit > 9 || n > (0xFFFFFFFFUL - digit) / 10) return 0;
        n = n * 10 + digit;
    }
    *value = n;
    return 1;
}

static int valid_rate(unsigned long rate)
{
    static const unsigned long rates[] = {
        110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200
    };
    unsigned i;

    for (i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
        if (rate == rates[i]) return 1;
    return 0;
}

static int parse(int argc, char **argv, unsigned *com, unsigned long *bps)
{
    const char *port;
    if (argc == 1) return 0;
    if (argc == 2 && argv[1][0] == '/' && argv[1][1] == '?' && !argv[1][2]) return 1;
    if (argc != 4 || argv[1][0] != '/' || !switch_is(argv[1] + 1, "RATE")) return -1;
    port = argv[2];
    if (prefix(port, "COM")) port += 3;
    if (*port < '1' || *port > '9' || port[1] || !decimal(argv[3], bps)) return -1;
    *com = (unsigned)(*port - '0');
    return !*bps || valid_rate(*bps) ? 0 : -1;
}

static int valid_rows(const struct rdcu_serport *rows, unsigned long bytes)
{
    unsigned i, slots = 0, ports = 0;
    if (bytes > SER_ROWS * RDCU_SERPORT_BYTES || bytes % RDCU_SERPORT_BYTES) return 0;
    for (i = 0; i < bytes / RDCU_SERPORT_BYTES; i++) {
        unsigned slot = rows[i].index, com = rows[i].com;
        if (slot >= SER_ROWS || com < 1 || com > 9) return 0;
        if ((slots & (1U << slot)) || (ports & (1U << com))) return 0;
        slots |= 1U << slot;
        ports |= 1U << com;
    }
    return 1;
}

static void list(FILE *out, const struct rdcu_serport *rows, unsigned count)
{
    unsigned i;
    if (!count) {
        fputs("No USB serial ports assigned.\n", out);
        return;
    }
    fputs("Port  State              Mode    Rate (bps)  VID:PID    Device\n", out);
    for (i = 0; i < count; i++) {
        const struct rdcu_serport *r = &rows[i];
        unsigned j;
        int present = r->state & RDCU_SER_STATE_PRESENT;
        char state[20], name[sizeof(r->name) + 1], id[10];
        sprintf(state, "%s, %s", present ? "present" : "empty",
                r->state & RDCU_SER_STATE_OPEN ? "open" : "closed");
        strcpy(id, "----:----");
        if (present) sprintf(id, "%04X:%04X", (unsigned)r->vid, (unsigned)r->pid);
        for (j = 0; j < sizeof(r->name) && r->name[j]; j++) {
            unsigned char c = (unsigned char)r->name[j];
            name[j] = (char)(c >= 0x20 && c <= 0x7E ? c : '?');
        }
        name[j] = 0;
        fprintf(out, "COM%u  %-19s%-8s%9lu  %s  %s\n", (unsigned)r->com, state,
                r->state & RDCU_SER_STATE_FOSSIL ? "FOSSIL" : "BIOS",
                r->rate, id, present ? name : "-");
    }
}

static int call_error(FILE *err, unsigned status, unsigned com)
{
    switch (status) {
    case RDCU_E_AWAY:   fputs("The DOS USB driver is away.\n", err); return 2;
    case RDCU_E_BUSY:   fputs("The DOS USB driver is busy.\n", err); return 2;
    case RDCU_E_NOCORE: fputs("The DOS USB core is unavailable.\n", err); return 2;
    case RDCU_E_NODEV:
        if (com) {
            fprintf(err, "No USB serial device on COM%u.\n", com);
            return 3;
        }
        break;
    }
    fprintf(err, "Serial function failed (status %u).\n", status);
    return 3;
}

int ser_run(int argc, char **argv, const struct ser_io *io,
            struct rdcu_serport *rows, FILE *out, FILE *err)
{
    unsigned com = 0, version, count, i;
    unsigned long bps = 0;
    int op = parse(argc, argv, &com, &bps), status;
    if (op) {
        usage(op > 0 ? out : err);
        return op < 0;
    }
    if (!io->find(io->ctx, &version)) {
        fputs("RDCUDOS.SYS is not loaded.\n", err);
        return 1;
    }
    if ((version >> 8) != RDCU_API_MAJOR || version < RDCU_API_VERSION_10) {
        fputs("RDCUSERP requires interface 0.10 or later in major 0.\n", err);
        return 1;
    }
    if (!io->reply_address) return call_error(err, RDCU_E_BADARG, 0);
    status = rc_call(&req, RDCU_FN_SER_PORTS, 0, 0, 0, io->reply_address,
                     SER_ROWS * RDCU_SERPORT_BYTES, io->call, io->wait, io->ctx);
    if (status) return call_error(err, status, 0);
    if (!valid_rows(rows, req.retlen)) {
        fputs("Invalid port list from the DOS USB driver.\n", err);
        return 3;
    }
    count = (unsigned)(req.retlen / RDCU_SERPORT_BYTES);
    if (!com) {
        list(out, rows, count);
        return 0;
    }
    for (i = 0; i < count; i++)
        if (rows[i].com == com) break;
    if (i == count) {
        fprintf(err, "COM%u is not an assigned USB port.\n", com);
        return 3;
    }
    status = rc_call(&req, RDCU_FN_SER_RATE, rows[i].index, bps, 0, 0, 0,
                     io->call, io->wait, io->ctx);
    if (status) return call_error(err, status, bps ? com : 0);
    if (!valid_rate(req.retlen) || (bps && req.retlen != bps))
        return call_error(err, RDCU_E_BADARG, 0);
    fprintf(out, "COM%u configured rate: %lu bps%s.\n", com, req.retlen,
            bps ? " (takes effect when the port is next updated)" : "");
    return 0;
}

#ifndef RDCU_SERP_MODEL
#include <dos.h>
#include <i86.h>
#include <malloc.h>

static struct rdcu_serport reply[SER_ROWS];
static unsigned char mplex;

static int span(unsigned seg, unsigned off, unsigned size)
{
    return (unsigned long)off + size <= 0x10000UL &&
           (unsigned long)seg * 16 + off + size <= 0x100000UL;
}

static int find_driver(void *ctx, unsigned *version)
{
    unsigned id;
    (void)ctx;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        union REGS r;
        struct SREGS sr;
        const unsigned char __far *pub;
        segread(&sr);
        r.x.ax = id << 8;
        r.x.bx = r.x.cx = 0;
        int86x(0x2F, &r, &r, &sr);
        if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX ||
            !span(sr.es, r.x.di, RDCU_PB_BYTES)) continue;
        pub = MK_FP(sr.es, r.x.di);
        if (_fmemcmp(pub + RDCU_PB_SIG, "RDCB", 4) ||
            (pub[RDCU_PB_SIZE] | ((unsigned)pub[RDCU_PB_SIZE + 1] << 8)) < RDCU_PB_BYTES)
            continue;
        mplex = (unsigned char)id;
        *version = pub[RDCU_PB_VERSION] | ((unsigned)pub[RDCU_PB_VERSION + 1] << 8);
        return 1;
    }
    return 0;
}

static unsigned call_api(struct rdcu_apireq *q, void *ctx)
{
    union REGS r;
    struct SREGS sr;
    (void)ctx;
    segread(&sr);
    r.h.ah = mplex;
    r.h.al = 1;
    sr.es = FP_SEG((void __far *)q);
    r.x.bx = FP_OFF((void __far *)q);
    int86x(0x2F, &r, &r, &sr);
    return r.x.ax;
}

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

static void tick_wait(void *ctx)
{
    struct rc_ticks clock;
    (void)ctx;
    rc_tick_start(&clock, ticks());
    while (!rc_tick_past(&clock, ticks()))
        ;
}

int main(int argc, char **argv)
{
    struct ser_io io;
    void __far *p = reply;
    unsigned seg = FP_SEG(p), off = FP_OFF(p);
    _heapenable(0);
    io.find = find_driver;
    io.call = call_api;
    io.wait = tick_wait;
    io.ctx = NULL;
    io.reply_address = span(seg, off, sizeof(reply)) ? ((unsigned long)seg << 16) | off : 0;
    return ser_run(argc, argv, &io, reply, stdout, stderr);
}
#endif
