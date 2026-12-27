/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this file,
   You can obtain one at https://mozilla.org/MPL/2.0/. */

/* rdcuexc.h - what the C examples share: finding the driver and making one
   call. 16-bit Open Watcom. Part of the programmer's guide, GUIDE.TXT. */
#ifndef RDCUEXC_H
#define RDCUEXC_H

#include <i86.h>
#include <stdio.h>
#include <string.h>
#include "rdcuapi.h"

#define EX_TRIES 18                 /* tries while the driver is busy */

static unsigned char ex_id;         /* the driver's multiplex id */
static unsigned short ex_version;   /* the interface's version */

/* The driver answers on one of the INT 2Fh ids C0h to FFh. Returns the public
   block, or NULL where no driver of this header's major version, at its minor
   version or a later one, answers. */
static const unsigned char __far *ex_find(void)
{
    unsigned id;
    for (id = RDCU_MX_FIRST; id <= 0xFF; id++) {
        union REGS in, out;
        struct SREGS sr;
        const unsigned char __far *pb;
        memset(&in, 0, sizeof(in));
        segread(&sr);
        sr.es = 0;
        in.x.ax = (unsigned short)(id << 8);
        int86x(0x2F, &in, &out, &sr);
        if (out.h.al != 0xFF || out.x.bx != RDCU_MX_BX || out.x.cx != RDCU_MX_CX)
            continue;
        pb = (const unsigned char __far *)MK_FP(sr.es, out.x.di);
        if (_fmemcmp(pb + RDCU_PB_SIG, "RDCB", 4) != 0 ||
            (out.x.dx >> 8) != RDCU_API_MAJOR || out.x.dx < RDCU_API_VERSION ||
            pb[RDCU_PB_VERSION + 1] != RDCU_API_MAJOR)
            continue;
        ex_id = (unsigned char)id;
        ex_version = out.x.dx;
        return pb;
    }
    return NULL;
}

/* The far address the request block's buf field takes: segment in the high
   word, offset in the low word. The offset is made small so that a long
   buffer does not run past the end of its segment. */
static unsigned long ex_far(const void __far *p)
{
    unsigned off = FP_OFF(p);
    return ((unsigned long)(FP_SEG(p) + (off >> 4)) << 16) | (off & 15);
}

/* One INT 2Fh call with the request block q. Returns AX, the status. CX must
   not be 5054h here: that value selects the pointer-source calls. */
static unsigned ex_int(struct rdcu_apireq __far *q, unsigned cx)
{
    union REGS in, out;
    struct SREGS sr;
    segread(&sr);
    sr.es = FP_SEG(q);
    in.x.ax = (unsigned short)((ex_id << 8) | RDCU_AL_CALL);
    in.x.bx = FP_OFF(q);
    in.x.cx = (unsigned short)cx;
    int86x(0x2F, &in, &out, &sr);
    return out.x.ax;
}

/* wait for the BIOS's clock to move */
static void ex_tick(void)
{
    volatile unsigned long __far *ticks = (volatile unsigned long __far *)MK_FP(0x40, 0x6C);
    unsigned long first = *ticks;
    while (*ticks == first)
        ;
}

/* Function fn with its arguments. While the driver is busy the block is left
   as it was, so the status is taken from AX. */
static unsigned ex_call(struct rdcu_apireq *q, unsigned fn, unsigned long a0,
                        unsigned long a1, unsigned long a2, void *buf,
                        unsigned long len)
{
    unsigned status, tries;
    for (tries = 0;; tries++) {
        memset(q, 0, sizeof(*q));
        q->fn = (unsigned short)fn;
        q->arg0 = a0;
        q->arg1 = a1;
        q->arg2 = a2;
        q->buflen = len;
        q->buf = buf ? ex_far((void __far *)buf) : 0;
        status = ex_int((struct rdcu_apireq __far *)q, 0);
        /* POLL's BUSY with reason 6 has ended its ticket: not to be asked again */
        if (status != RDCU_E_BUSY || tries >= EX_TRIES ||
            (fn == RDCU_FN_USB_POLL && q->retlen == 6))
            return status;
        ex_tick();
    }
}

#endif
