/*
 * rdcuhdos.c - the file calls of rdcudox.h and rdcuheld.h for Setup's programs, in DOS and in
 * Windows 3.x (design record 0053, section 12.8). What RDCUDOX.SYS says goes to Setup's output.
 */
#include <direct.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>
#include "rdcuheld.h"
#ifdef RDCU_WINSETUP
#include "rdcuwrun.h"
#define printf w_printf
#endif
#ifdef RDC_SCREENS
#include "rdcscr.h"
#define printf scr_printf
#endif

/* set by the program's handler of INT 24h: a disk error in the call that was just made */
volatile unsigned char fd_crit;

/* the handles written to: their bytes, size and folder entry go out before they are closed, by the
   one call that tells of an error (INT 21h AH=68h) */
static unsigned long wrote;

/* INT 21h with no pointer: the carry flag, with AX and DX */
static int plain(unsigned ax, unsigned bx, unsigned cx, unsigned *dx, unsigned *out)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = ax;
    r.x.bx = bx;
    r.x.cx = cx;
    r.x.dx = *dx;
    intdos(&r, &r);
    *out = r.x.ax;
    *dx = r.x.dx;
    return r.x.cflag != 0;
}

int fd_stat(const char *path, unsigned long *size)
{
    unsigned a, dx = 0, ax, rc;
    int h, r;

    *size = 0;
    fd_crit = 0;
    rc = _dos_getfileattr(path, &a);
    if (rc || fd_crit)
        return !fd_crit && (rc == 2 || rc == 3) ? FD_NO : FD_ERR;
    if ((a & (_A_SUBDIR | _A_VOLID)) || (h = fd_open(path, 0)) < 0)
        return FD_ERR;
    r = plain(0x4202, h, 0, &dx, &ax);
    *size = (unsigned long)dx << 16 | ax;
    return fd_close(h) || r ? FD_ERR : FD_YES;
}

int fd_getattr(const char *path, unsigned *attr)
{
    return _dos_getfileattr(path, attr) ? -1 : 0;
}

int fd_attr(const char *path, unsigned attr)
{
    return _dos_setfileattr(path, attr & 0x27) ? -1 : 0;
}

int fd_open(const char *path, int write)
{
    int h;

    return _dos_open(path, write ? 2 : 0, &h) ? -1 : h;
}

int fd_make(const char *path)
{
    int h;

    return _dos_creatnew(path, _A_NORMAL, &h) ? -1 : h;
}

int fd_read(int h, void *buf, unsigned n)
{
    unsigned got;

    return _dos_read(h, buf, n, &got) ? -1 : (int)got;
}

int fd_write(int h, const void *buf, unsigned n)
{
    unsigned put;

    if (h < 32)
        wrote |= 1UL << h;
    return _dos_write(h, buf, n, &put) || put != n ? -1 : 0;
}

int fd_seek(int h, unsigned long at)
{
    unsigned dx = (unsigned)at, ax;

    return plain(0x4200, h, (unsigned)(at >> 16), &dx, &ax) ? -1 : 0;
}

int fd_close(int h)
{
    unsigned dx = 0, ax;
    int r = 0;

    if (h < 32 && (wrote >> h & 1)) {
        wrote &= ~(1UL << h);
        fd_crit = 0;
        r = plain(0x6800, h, 0, &dx, &ax) || fd_crit;
    }
    return _dos_close(h) || r ? -1 : 0;
}

int fd_rename(const char *from, const char *to)
{
    return rename(from, to) ? -1 : 0;
}

int fd_del(const char *path)
{
    return remove(path) ? -1 : 0;
}

void fd_rmdir(const char *path)
{
    rmdir(path);
}

/* SMARTDRV's cache and DOS's buffers */
int fd_flush(void)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.x.ax = 0x4A10;
    r.x.bx = 1;
    int86(0x2F, &r, &r);
    fd_crit = 0;
    r.x.ax = 0x0D00;
    intdos(&r, &r);
    return fd_crit ? -1 : 0;
}

void fd_rest(int secs)
{
#ifdef RDCU_WINSETUP
    w_rest(secs);
#else
    sleep(secs);
#endif
}

/* Setup goes on by itself: the questions are not shown, and Esc answers them */
void fd_say(const char *s)
{
    if (strncmp(s, "Press a key", 11) && strncmp(s, "The computer restarts", 21))
        printf("%s", s);
}

int fd_key(int secs)
{
    (void)secs;
    return 27;
}
