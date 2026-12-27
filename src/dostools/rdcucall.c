/* rdcucall.c - the call of the driver's programming interface as RDCUTRDO.EXE and
   RDCUBNCH.EXE make it, and the count of a wait on the BIOS's ticks (rdcucall.h). No DOS
   call here: each program gives the interrupt, the wait and the tick count, the host test
   (tests/dostool/tooltest.c) gives a driver and a count of its own.

   Written new in rdc-usb-dos. */
#include <string.h>
#include "rdcucall.h"

int rc_once(struct rdcu_apireq *q, unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2,
            unsigned long buf, unsigned len, rc_intr intr, void *ctx)
{
    memset(q, 0, sizeof(*q));
    q->fn = (unsigned short)fn;
    q->arg0 = a0;
    q->arg1 = a1;
    q->arg2 = a2;
    q->buflen = len;
    q->buf = buf;
    /* The busy path can answer in AX alone (record 0007, section 3.3). */
    return (int)(intr(q, ctx) & 0xFFFFU);
}

int rc_call(struct rdcu_apireq *q, unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2,
            unsigned long buf, unsigned len, rc_intr intr, rc_wait wait, void *ctx)
{
    int st, tries;
    for (tries = 0;; tries++) {
        st = rc_once(q, fn, a0, a1, a2, buf, len, intr, ctx);
        if (st != RDCU_E_BUSY || tries >= RC_TRIES) return st;
        wait(ctx);
    }
}

void rc_tick_start(struct rc_ticks *t, unsigned long now)
{
    t->last = now;
    t->n = 0;
}

unsigned long rc_tick_past(struct rc_ticks *t, unsigned long now)
{
    t->n += now >= t->last ? now - t->last : 1;
    t->last = now;
    return t->n;
}
