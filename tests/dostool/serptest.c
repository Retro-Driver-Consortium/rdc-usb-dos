/* The RDCUSERP command against a fake installation and INT 2Fh answers.
   Written new in rdc-usb-dos. */
#include <stdlib.h>
#include <string.h>
#include "rdcuserp.h"

static struct rdcu_serport model[SER_ROWS], rows[SER_ROWS];
static unsigned version = 10, port_status, rate_status, finds, ports, rates, waits;
static unsigned long length = sizeof(model), target = 115200, sent;
static unsigned slot;
static int installed = 1;
static unsigned failures;
static FILE *out, *err;
static const char *out_path, *err_path;

static void check(int ok, const char *name)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        failures++;
    }
}

static int find(void *ctx, unsigned *v)
{
    (void)ctx;
    finds++;
    *v = version;
    return installed;
}

static unsigned call(struct rdcu_apireq *q, void *ctx)
{
    (void)ctx;
    check(!q->status && !q->retlen && !q->arg2, "request reset");
    if (q->fn == RDCU_FN_SER_PORTS) {
        ports++;
        check(!q->arg0 && !q->arg1 && q->buf == 0x12340000UL &&
              q->buflen == sizeof(rows), "PORTS request");
        if (!port_status) {
            memcpy(rows, model, sizeof(rows));
            q->retlen = length;
        }
        return port_status;
    }
    check(q->fn == RDCU_FN_SER_RATE && !q->buf && !q->buflen, "RATE request");
    rates++;
    slot = (unsigned)q->arg0;
    sent = q->arg1;
    if (!rate_status) q->retlen = target;
    return rate_status;
}

static void wait_tick(void *ctx)
{
    (void)ctx;
    waits++;
}

static void output(FILE *file, const char *expected, const char *name)
{
    char buf[600];
    size_t n;
    rewind(file);
    n = fread(buf, 1, sizeof(buf) - 1, file);
    buf[n] = 0;
    check(!strcmp(buf, expected), name);
}

static void run(const char *name, int argc, char **argv, int code,
                const char *stdout_text, const char *stderr_text)
{
    const struct ser_io io = { find, call, wait_tick, NULL, 0x12340000UL };
    finds = ports = rates = waits = 0;
    out = fopen(out_path, "w+b");
    err = fopen(err_path, "w+b");
    if (!out || !err) exit(2);
    check(ser_run(argc, argv, &io, rows, out, err) == code, name);
    output(out, stdout_text, name);
    output(err, stderr_text, name);
    fclose(out);
    fclose(err);
}

int main(int argc, char **argv)
{
    static const char usage[] =
        "Usage: RDCUSERP\n       RDCUSERP /RATE port bps\n       RDCUSERP /?\n"
        "Use 0 bps to show the configured rate.\n"
        "A program that calls INT 14h function 00h (most terminal programs)\n"
        "cancels the rate override.\n";
    static const char table[] =
        "Port  State              Mode    Rate (bps)  VID:PID    Device\n"
        "COM2  present, open      BIOS         9600  0403:6001  FTDI\n"
        "COM9  empty, closed      FOSSIL       9600  ----:----  -\n";
    static const char bounded[] =
        "Port  State              Mode    Rate (bps)  VID:PID    Device\n"
        "COM2  present, open      BIOS         9600  0403:6001  1234567890??\n";
    static const char invalid[] = "Invalid port list from the DOS USB driver.\n";
    static char *args[] = { "RDCUSERP", "/rAtE", "cOm9", "115200", "extra" };
    static char *help[] = { "RDCUSERP", "/?" };
    static char *bad[] = { "+110", "-110", "110x", "4294967406", "4294967296", "111", "" };
    unsigned i;
    if (argc != 3) {
        fprintf(stderr, "Usage: serptest stdout-file stderr-file\n");
        return 2;
    }
    out_path = argv[1];
    err_path = argv[2];
    model[0].com = 2;
    model[0].state = RDCU_SER_STATE_PRESENT | RDCU_SER_STATE_OPEN;
    model[0].vid = 0x403;
    model[0].pid = 0x6001;
    model[0].rate = model[1].rate = 9600;
    strcpy(model[0].name, "FTDI");
    model[1].index = 1;
    model[1].com = 9;
    model[1].state = RDCU_SER_STATE_FOSSIL;
    run("help", 2, help, 0, usage, "");
    check(!finds && !ports, "help does not probe");
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        args[3] = bad[i];
        run("invalid decimal or unsupported rate", 4, args, 1, "", usage);
        check(!finds && !ports, "invalid arguments do not probe");
    }
    args[3] = "115200";
    run("extra argument", 5, args, 1, "", usage);
    run("incomplete rate command", 3, args, 1, "", usage);
    run("list formatting", 1, args, 0, table, "");
    check(ports == 1 && !rates, "list calls PORTS once");
    run("set COM9", 4, args, 0,
        "COM9 configured rate: 115200 bps (takes effect when the port is next updated).\n", "");
    check(ports == 1 && rates == 1 && slot == 1 && sent == 115200, "map COM9 to slot 1");
    args[2] = "9";
    args[3] = "0";
    run("query COM9", 4, args, 0, "COM9 configured rate: 115200 bps.\n", "");
    check(ports == 1 && rates == 1 && slot == 1 && !sent, "query sends zero");
    target = 0;
    run("RATE rejects zero target", 4, args, 3, "", "Serial function failed (status 9).\n");
    target = 115201;
    run("RATE rejects unsupported target", 4, args, 3, "", "Serial function failed (status 9).\n");
    target = 57600;
    args[3] = "115200";
    run("RATE rejects mismatched set echo", 4, args, 3, "", "Serial function failed (status 9).\n");
    target = 115200;
    args[2] = "COM1";
    run("missing COM", 4, args, 3, "", "COM1 is not an assigned USB port.\n");
    check(!rates, "missing COM sends no RATE");
    args[2] = "COM9";
    args[3] = "57600";
    rate_status = RDCU_E_NODEV;
    run("lost device", 4, args, 3, "", "No USB serial device on COM9.\n");
    rate_status = 0;
    model[1].index = 0;
    run("duplicate slot", 4, args, 3, "", invalid);
    check(!rates, "invalid reply sends no RATE");
    model[1].index = 1;
    model[1].com = 2;
    run("duplicate COM", 1, args, 3, "", invalid);
    model[1].com = 10;
    run("invalid COM", 1, args, 3, "", invalid);
    model[1].com = 9;
    model[1].index = 2;
    run("invalid slot", 1, args, 3, "", invalid);
    model[1].index = 1;
    length = 33;
    run("unaligned length", 1, args, 3, "", invalid);
    length = 96;
    run("excess rows", 1, args, 3, "", invalid);
    length = 32;
    memcpy(model[0].name, "1234567890\001\177", sizeof(model[0].name));
    run("bounded sanitized name", 1, args, 0, bounded, "");
    length = 0;
    run("no ports", 1, args, 0, "No USB serial ports assigned.\n", "");
    port_status = RDCU_E_SMALL;
    run("SMALL", 4, args, 3, "", "Serial function failed (status 4).\n");
    check(!rates, "SMALL sends no RATE");
    port_status = RDCU_E_BUSY;
    run("AX-only BUSY", 1, args, 2, "", "The DOS USB driver is busy.\n");
    check(waits == RC_TRIES && ports == RC_TRIES + 1, "bounded BUSY retries");
    port_status = RDCU_E_AWAY;
    run("AWAY", 1, args, 2, "", "The DOS USB driver is away.\n");
    port_status = RDCU_E_NOCORE;
    run("NOCORE", 1, args, 2, "", "The DOS USB core is unavailable.\n");
    version = 9;
    run("old driver", 1, args, 1, "", "RDCUSERP requires interface 0.10 or later in major 0.\n");
    check(!ports, "old driver receives no serial call");
    version = 0x010A;
    run("wrong major", 1, args, 1, "", "RDCUSERP requires interface 0.10 or later in major 0.\n");
    version = 11;
    port_status = 0;
    run("later minor", 1, args, 0, "No USB serial ports assigned.\n", "");
    installed = 0;
    run("absent driver", 1, args, 1, "", "RDCUDOS.SYS is not loaded.\n");
    check(!ports, "absent driver receives no serial call");
    printf("serptest: %u failures\n", failures);
    return failures ? 1 : 0;
}
