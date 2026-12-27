/* rdcuxfer.c - the DOS host for RDCUXFER.EXE (record 0045, section 7).
   Written new in rdc-usb-dos. */
#include <dos.h>
#include <i86.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include "rdcuxfr.h"

#define FILE_CHUNK 32768U

static volatile unsigned interrupted;
static unsigned char mplex;

static void __interrupt __far break_handler(void)
{
    interrupted = 1;
}

/* Return the file error to the application so it can close its USB handle. */
static int __far critical_error(unsigned deverr, unsigned errcode, unsigned __far *devhdr)
{
    (void)deverr; (void)errcode; (void)devhdr;
    _hardresume(_HARDERR_FAIL);
    return _HARDERR_FAIL;
}

static int cancelled(void *ctx)
{
    union REGS r;
    (void)ctx;
    if (!interrupted) {
        /* DOS checks Ctrl+C during a console status call without reading input.
           During USB polling there may be no output or file calls for seconds. */
        r.h.ah = 0x0B;
        int86(0x21, &r, &r);
    }
    return interrupted != 0;
}

static unsigned find_driver(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF && !cancelled(NULL); id++) {
        union REGS r;
        struct SREGS sr;
        const unsigned char __far *pub;
        segread(&sr);
        r.h.ah = (unsigned char)id;
        r.h.al = 0;
        r.x.bx = 0;
        r.x.cx = 0;
        int86x(0x2F, &r, &r, &sr);
        if (r.h.al != 0xFF || r.x.bx != RDCU_MX_BX || r.x.cx != RDCU_MX_CX) continue;
        pub = MK_FP(sr.es, r.x.di);
        if (_fmemcmp(pub + RDCU_PB_SIG, "RDCB", 4) ||
            pub[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR) continue;
        mplex = (unsigned char)id;
        return pub[RDCU_PB_VERSION] | (unsigned)pub[RDCU_PB_VERSION + 1] << 8;
    }
    return 0;
}

/* Normalize both ranges so even a full 64 KB payload fits in one segment. */
static unsigned long address(const void __far *p)
{
    unsigned off = FP_OFF(p);
    return (((unsigned long)FP_SEG(p) + (off >> 4)) << 16) | (off & 15);
}

static unsigned request(void *ctx, struct rdcu_apireq *req, void *buffer)
{
    union REGS r;
    struct SREGS sr;
    unsigned long addr = address(req);
    (void)ctx;
    /* Check the flag again immediately before entering the multiplex handler. */
    if (interrupted && req->fn != RDCU_FN_USB_CANCEL && req->fn != RDCU_FN_USB_CLOSE)
        return RDCU_E_XFERCANCEL;
    segread(&sr);
    req->buf = buffer ? address(buffer) : 0;
    r.h.ah = mplex;
    r.h.al = 1;
    sr.es = (unsigned)(addr >> 16);
    r.x.bx = (unsigned)addr;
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

static int regular_file(int handle)
{
    union REGS r;
    r.x.ax = 0x4400;
    r.x.bx = handle;
    int86(0x21, &r, &r);
    return !r.x.cflag && !(r.x.dx & 0x80);
}

static enum xf_file_status read_file(void *ctx, const char *path, unsigned char *data,
                                    unsigned long limit, unsigned long *length)
{
    enum xf_file_status status = XF_FILE_OK;
    int h;
    unsigned n;
    unsigned char extra;
    (void)ctx;
    *length = 0;
    if (_dos_open(path, 0, &h)) return XF_FILE_OPEN;
    if (!regular_file(h)) {
        _dos_close(h);
        return XF_FILE_OPEN;
    }
    while (*length < limit && !cancelled(NULL)) {
        unsigned long left = limit - *length;
        unsigned chunk = left > FILE_CHUNK ? FILE_CHUNK : (unsigned)left;
        if (_dos_read(h, data + (unsigned)*length, chunk, &n)) {
            status = XF_FILE_IO;
            break;
        }
        if (!n) break;
        *length += n;
    }
    if (status == XF_FILE_OK && *length == limit && !cancelled(NULL)) {
        if (_dos_read(h, &extra, 1, &n)) status = XF_FILE_IO;
        else if (n) status = XF_FILE_SIZE;
    }
    if (_dos_close(h)) status = XF_FILE_IO;
    return status;
}

static enum xf_file_status write_file(void *ctx, const char *path, const unsigned char *data,
                                     unsigned long length, int append)
{
    unsigned long done = 0;
    enum xf_file_status status = XF_FILE_OK;
    int h;
    (void)ctx;
    if ((!append || _dos_open(path, 1, &h)) && _dos_creatnew(path, _A_NORMAL, &h))
        return XF_FILE_OPEN;
    if (!regular_file(h) || (append && lseek(h, 0L, SEEK_END) < 0)) {
        _dos_close(h);
        return XF_FILE_OPEN;
    }
    while (done < length && !cancelled(NULL)) {
        unsigned long left = length - done;
        unsigned chunk = left > FILE_CHUNK ? FILE_CHUNK : (unsigned)left, n;
        if (_dos_write(h, (void *)(data + (unsigned)done), chunk, &n) || n != chunk) {
            status = XF_FILE_IO;
            break;
        }
        done += n;
    }
    if (_dos_close(h)) status = XF_FILE_IO;
    if (!append && (status != XF_FILE_OK || cancelled(NULL))) remove(path);
    return status;
}

static void print_line(void *ctx, const char *line, const char *path)
{
    (void)ctx;
    if (path) printf("%s%s\n", line, path);
    else puts(line);
}

int main(int argc, char **argv)
{
    struct xf_args a;
    struct xf_io io;
    unsigned seg = 0;
    int rc;
    void (__interrupt __far *old_break)(void);
    void (__interrupt __far *old_ctrlc)(void);
    void (__interrupt __far *old_critical)(void);

    io.ctx = NULL;
    io.data = NULL;
    io.version = 0;
    io.call = request;
    io.wait = tick_wait;
    io.cancelled = cancelled;
    io.read = read_file;
    io.write = write_file;
    io.line = print_line;
    if (xf_args(argc, argv, &a, &io) != XF_OK) return XF_USAGE;
    if (a.op == XF_HELP) return xf_run(&a, &io);

    old_ctrlc = _dos_getvect(0x23);
    old_break = _dos_getvect(0x1B);
    old_critical = _dos_getvect(0x24);
    _harderr(critical_error);
    _dos_setvect(0x23, break_handler);
    _dos_setvect(0x1B, break_handler);
    io.version = find_driver();
    if (io.version >= RDCU_API_VERSION_09 && !interrupted &&
        !_dos_allocmem((unsigned)(RDCU_USB_DATA_MAX / 16UL), &seg))
        io.data = MK_FP(seg, 0);
    rc = xf_run(&a, &io);
    if (io.data) _dos_freemem(seg);
    _dos_setvect(0x1B, old_break);
    _dos_setvect(0x23, old_ctrlc);
    _dos_setvect(0x24, old_critical);
    return rc;
}
