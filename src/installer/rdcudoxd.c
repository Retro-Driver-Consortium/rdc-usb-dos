/*
 * rdcudoxd.c - the DOS calls of RDCUDOX.SYS (rdcudox.h; design record 0053, section 12). They are
 * made while DOS reads CONFIG.SYS, where file calls work (read in QEMU on MS-DOS 6.22 and FreeDOS
 * 1.4). A critical error fails the call it comes in, that one alone.
 */
#include "rdcudox.h"

extern unsigned d_ax, d_bx, d_cx, d_dx, d_di;   /* rdcudoxa.asm */
extern volatile unsigned char d_err;            /* set by its INT 24h handler */
extern int d_int21(void);                       /* the carry flag; AX in d_ax */
extern void d_putc(int c);
extern int d_getkey(void);                      /* 0 where none waits */
extern unsigned d_ticks(void);

static int call(unsigned ax, unsigned bx, unsigned cx, const void *dx)
{
    d_ax = ax;
    d_bx = bx;
    d_cx = cx;
    d_dx = (unsigned)dx;
    d_err = 0;
    return d_int21() || d_err ? -1 : 0;
}

int fd_stat(const char *path, unsigned long *size)
{
    int h, r;

    *size = 0;
    if (call(0x4300, 0, 0, path))
        return !d_err && (d_ax == 2 || d_ax == 3) ? FD_NO : FD_ERR;
    if (d_cx & 0x18)            /* a folder or a volume label */
        return FD_ERR;
    if ((h = fd_open(path, 0)) < 0)
        return FD_ERR;
    r = call(0x4202, h, 0, 0);
    *size = (unsigned long)d_dx << 16 | d_ax;
    return fd_close(h) || r ? FD_ERR : FD_YES;
}

int fd_attr(const char *path, unsigned attr)
{
    return call(0x4301, 0, attr & 0x27, path);
}

int fd_open(const char *path, int write)
{
    return call(write ? 0x3D02 : 0x3D00, 0, 0, path) ? -1 : (int)d_ax;
}

int fd_read(int h, void *buf, unsigned n)
{
    return call(0x3F00, h, n, buf) ? -1 : (int)d_ax;
}

int fd_write(int h, const void *buf, unsigned n)
{
    return call(0x4000, h, n, buf) || d_ax != n ? -1 : 0;
}

int fd_seek(int h, unsigned long at)
{
    return call(0x4200, h, (unsigned)(at >> 16), (const void *)(unsigned)at);
}

int fd_close(int h)
{
    return call(0x3E00, h, 0, 0);
}

int fd_rename(const char *from, const char *to)
{
    d_di = (unsigned)to;
    return call(0x5600, 0, 0, from);
}

int fd_del(const char *path)
{
    return call(0x4100, 0, 0, path);
}

void fd_rmdir(const char *path)
{
    call(0x3A00, 0, 0, path);
}

int fd_flush(void)
{
    call(0x0D00, 0, 0, 0);      /* it gives no carry flag: only a critical error tells */
    return d_err ? -1 : 0;
}

void fd_rest(int secs)
{
    unsigned t, was = d_ticks(), left = secs * 18;
    unsigned long idle = 0;

    while (left && ++idle < 40000000UL)  /* nor held by a clock that stands still */
        if ((t = d_ticks()) != was) {
            was = t;
            left--;
            idle = 0;
        }
}

void fd_say(const char *s)
{
    while (*s)
        d_putc(*s++);
}

int fd_key(int secs)
{
    unsigned t, was, left = secs * 18;
    unsigned long idle = 0;
    int k;

    for (k = 0; k < 64 && d_getkey(); k++)      /* keys struck before the question */
        ;
    was = d_ticks();
    while (left) {
        if ((k = d_getkey()) != 0)
            return k;
        if ((t = d_ticks()) != was) {
            was = t;
            left--;
            idle = 0;
        } else if (++idle > 4000000UL)
            break;              /* a clock that stands still must not hold the start */
    }
    return 0;
}
