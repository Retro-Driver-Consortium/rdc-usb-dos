/* rdcucall.h - the call of the driver's programming interface as the DOS programs make it
   (INT 2Fh, AL 01h; design record 0007, section 3.3): the request block filled, the call
   made, its status read from AX, and RDCU_E_BUSY tried again (design record 0012, section
   5; record 0020, B3). Kept apart from DOS in rdcucall.c so that the host test
   (tests/dostool/tooltest.c) runs the same code as RDCUTRDO.EXE and RDCUBNCH.EXE.

   Written new in rdc-usb-dos. */
#ifndef RDCUCALL_H
#define RDCUCALL_H

#include "rdcuapi.h"

#define RC_TRIES    18              /* the tries after the first while the driver is busy */

/* the call made with the request block at q (ES:BX in a DOS program): the AX it gave */
typedef unsigned (*rc_intr)(struct rdcu_apireq *q, void *ctx);
/* the wait between two tries: one tick of the BIOS's clock in a DOS program */
typedef void (*rc_wait)(void *ctx);

/* A wait on the BIOS's tick count at 0:046Ch, counted from its changes (design record 0002,
   section 4.46): the BIOS sets that count back to 0 at midnight, after 1800B0h ticks, so
   that a wait taken as the difference from its first reading ends at once across midnight.
   rc_tick_start takes the first reading; rc_tick_past adds the change since the last one,
   or one tick where the count went back (midnight, or a program), and gives the ticks
   counted. */
struct rc_ticks {
    unsigned long last;         /* the count as last read */
    unsigned long n;            /* the ticks counted */
};
void rc_tick_start(struct rc_ticks *t, unsigned long now);
unsigned long rc_tick_past(struct rc_ticks *t, unsigned long now);

/* One request, for a caller with a function-specific retry rule. */
int rc_once(struct rdcu_apireq *q, unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2,
            unsigned long buf, unsigned len, rc_intr intr, void *ctx);

/* the call of function fn: q filled (buf a real-mode segment:offset, or 0), made by intr,
   and made again after wait while it answers RDCU_E_BUSY, up to RC_TRIES times; the status
   of its last answer, as AX gave it */
int rc_call(struct rdcu_apireq *q, unsigned fn, unsigned long a0, unsigned long a1, unsigned long a2,
            unsigned long buf, unsigned len, rc_intr intr, rc_wait wait, void *ctx);

#endif
