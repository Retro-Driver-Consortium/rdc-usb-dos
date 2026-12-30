/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCULAPT_H
#define RDCULAPT_H

/* A serial touch screen on a 16550A: its setting, and the port's claim and release (design record
   0062, section 8; rdc-winhid's record 0038, sections 2 to 5). It keeps no statics and calls
   nothing but what the caller hands it. */
#include "twcore.h"

struct twport_setting {
    unsigned char com;          /* 1 to 4 */
    unsigned char irq;
    unsigned char proto;        /* TW_SER_*, never AUTO */
    unsigned long baud;
};

struct twport_io {
    void *ctx;
    unsigned (*in)(void *ctx, unsigned port);
    void (*out)(void *ctx, unsigned port, unsigned value);
    /* Nonzero when the line is closed, so that no program or driver has it. */
    int (*line_free)(void *ctx, unsigned irq);
    /* Puts the handler on the line and opens it; nonzero on refusal. */
    int (*line_open)(void *ctx, unsigned irq, unsigned base);
    /* Closes the line and gives back what line_open changed. */
    void (*line_close)(void *ctx, unsigned irq);
    /* Nonzero once the handler has run since line_open and found a cause in
     * this port (twport_service returned nonzero). */
    int (*line_fired)(void *ctx);
    unsigned long (*ms)(void *ctx);
};

struct twport {
    unsigned base;
    unsigned char irq, open, lcr, mcr, scratch, fifo;
    unsigned char set_lcr, set_mcr, set_ier;
    unsigned short divisor, set_divisor;
};

enum twport_result {
    TWPORT_OK, TWPORT_ABSENT, TWPORT_SHARED, TWPORT_DLAB, TWPORT_IN_USE,
    TWPORT_NOT_16550, TWPORT_NO_IRQ
};

/* Record 0038 section 3, steps 1 to 8 without the BIOS table entry, which the
 * caller zeroes and restores. bios is the table at 40:00; debug_port is the
 * base of the debug copy's port, or 0. A refusal leaves the port as it was,
 * but for received bytes lost at step 6. */
int twport_claim(struct twport *, const struct twport_io *, const struct twport_setting *,
                 const unsigned short bios[4], unsigned debug_port);
/* The port as it was; nothing when it is not open or another program has it.
 * The caller holds interrupts off here and around twport_lost: both set DLAB
 * for a moment. */
void twport_release(struct twport *, const struct twport_io *);
/* Another program has set the port: the caller stops using it and writes
 * nothing to it (the object is closed here). */
int twport_lost(struct twport *, const struct twport_io *);

struct twfeed {
    struct tw_ser ser;
    unsigned long last_byte;
    unsigned long since;        /* the last report, or the burst's start */
    unsigned char owed;         /* good reports still owed after a fault */
    unsigned char down;
};

/* A position to deliver: 0 to 65535, before calibration. */
struct twfeed_out {
    unsigned short x, y;
    unsigned char down;
};

void twfeed_init(struct twfeed *, int proto);
/* Each returns 1 when *out is to be delivered. A fault releases a held button
 * once; the caller also calls twfeed_fault for a full ring. */
int twfeed_byte(struct twfeed *, unsigned char byte, int line_error, unsigned long now,
                struct twfeed_out *out);
int twfeed_tick(struct twfeed *, unsigned long now, struct twfeed_out *out);
int twfeed_fault(struct twfeed *, struct twfeed_out *out);

#endif
