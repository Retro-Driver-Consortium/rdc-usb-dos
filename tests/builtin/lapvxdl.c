/* SPDX-License-Identifier: GPL-2.0-or-later */
/* lapvxdl.c - the few routines of the platform's winlib.c that the pad code calls, for
   lapvxd.c's host build. Test code; written new in rdc-usb-dos. */
#include <stdio.h>
#include <stdarg.h>

unsigned long dbg_level;

void strlcpy(char *d, const char *s, unsigned n)
{
    if (!n) return;
    while (--n && *s) *d++ = *s++;
    *d = 0;
}

int ksnprintf(char *d, unsigned n, const char *f, ...)
{
    va_list a;
    int r;

    va_start(a, f);
    r = vsnprintf(d, n, f, a);
    va_end(a);
    return r;
}
